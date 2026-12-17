#pragma once

// ---------------------------------------------------------------------------
// EQ : Bass et Air (−9…+9 dB), latence nulle.
//
// Bass : principe du « low end trick » (Pultec). Étagère grave à 70 Hz
//   (Q 0,8 → légère bosse juste au-dessus du coin) + en boost, un creux
//   large dans le bas-médium (300 Hz, 30 % du boost) qui garde le grave net.
//   En coupe : étagère seule.
// Air : tilt vers l'extrême aigu appliqué EN PARALLÈLE. La branche traitée
//   = passe-haut du 1er ordre (12 kHz) → compresseur rapide (seuil relatif
//   au niveau moyen de la branche, 4:1, attaque 1 ms, relâchement 60 ms),
//   puis ajoutée au signal. Le 1er ordre garantit une courbe montante sans
//   creux ; le compresseur calme les « s » et les cymbales qui dépassent →
//   brillance douce qui ne siffle pas. En coupe : étagère statique, miroir
//   exact du boost.
// Bass 0 et Air 0 : strictement transparent.
// ---------------------------------------------------------------------------

#include "DSPUtils.h"
#include "ClipLimiter.h"   // ModuleFade

namespace bm
{
    class EqModule
    {
    public:
        static constexpr double kShelfHz = 70.0, kShelfQ = 0.8;
        static constexpr double kDipHz = 300.0, kDipQ = 1.0, kDipRatio = 0.3;
        static constexpr double kAirHz = 12000.0;

        void prepare(double sr, bool on, float bassDb, float airDb)
        {
            sampleRate = sr;
            fade.prepare(sr, on);
            bass.reset(sr, 0.06);
            bass.setCurrentAndTargetValue(bassDb);
            air.reset(sr, 0.06);
            air.setCurrentAndTargetValue(airDb);
            for (auto& f : shelf) f.reset();
            for (auto& f : dip) f.reset();
            designBass(bassDb);

            designAir(airDb);
            atkK  = static_cast<float>(1.0 - std::exp(-1.0 / (0.001 * sr)));
            relK  = static_cast<float>(1.0 - std::exp(-1.0 / (0.060 * sr)));
            slowK = static_cast<float>(1.0 - std::exp(-1.0 / (1.0 * sr)));
            gainK = static_cast<float>(1.0 - std::exp(-1.0 / (0.001 * sr)));
            resetAir();
        }

        // Réponse statique (sans la compression de l'Air), pour la courbe de l'interface.
        static float displayDb(float hz, float bassDb, float airDb) noexcept
        {
            constexpr double sr = 48000.0;
            double db = rbj::lowShelf(sr, kShelfHz, kShelfQ, bassDb).magnitudeDb(sr, hz);
            if (bassDb > 0.0f) db += rbj::bell(sr, kDipHz, kDipQ, -kDipRatio * bassDb).magnitudeDb(sr, hz);
            const auto ab = airBranch(airDb);
            const double a = ab.k, x = hz / ab.hz;
            // 1 + k · jx / (1 + jx)
            const double re = 1.0 + a * x * x / (1.0 + x * x), im = a * x / (1.0 + x * x);
            db += 20.0 * std::log10(std::sqrt(re * re + im * im));
            return static_cast<float>(db);
        }

        // Renvoie la réduction de la branche Air (dB) pour information.
        float process(float* L, float* R, int n, bool on, float bassDb, float airDb) noexcept
        {
            fade.setOn(on);
            bass.setTargetValue(bassDb);
            air.setTargetValue(airDb);
            if (fade.fullyOff())
            {
                skipAll(n);
                return 0.0f;
            }

            const bool neutral = ! bass.isSmoothing() && ! air.isSmoothing()
                                 && bass.getTargetValue() == 0.0f && air.getTargetValue() == 0.0f;
            if (neutral)
            {
                skipAll(n);
                fade.mix.skip(n);
                return 0.0f;
            }

            const bool fading = ! fade.fullyOn();
            float maxGr = 0.0f;
            for (int start = 0; start < n; start += kSub)
            {
                const int end = std::min(n, start + kSub);
                const int len = end - start;

                // Paramètres du sous-bloc
                float bDb = bass.getCurrentValue();
                if (bass.isSmoothing())
                {
                    bass.skip(len);
                    bDb = bass.getCurrentValue();
                    designBass(bDb);
                }
                air.skip(len);
                const float aDb = air.getCurrentValue();
                if (aDb != airDesigned) designAir(aDb);
                const float a = airK;
                const bool bassActive = bDb != 0.0f;

                // Compression de la branche Air (uniquement en boost)
                float targetG = 1.0f;
                if (aDb > 0.0f && slowMs > 1.0e-10f && fastMs > 1.0e-12f)
                {
                    const float over = 10.0f * std::log10(fastMs / slowMs) - kOverDb;
                    const float gr = std::clamp(over * (1.0f - 1.0f / kRatio), 0.0f, 12.0f);
                    maxGr = std::max(maxGr, gr);
                    targetG = dbToGain(-gr);
                }

                for (int i = start; i < end; ++i)
                {
                    float xl = L[i], xr = R[i];
                    float yl = xl, yr = xr;
                    if (bassActive)
                    {
                        yl = dip[0].process(shelf[0].process(yl));
                        yr = dip[1].process(shelf[1].process(yr));
                    }

                    // Branche Air : passe-haut 1er ordre
                    const float hl = hpB0 * (yl - hpX[0]) - hpA1 * hpY[0];
                    const float hr = hpB0 * (yr - hpX[1]) - hpA1 * hpY[1];
                    hpX[0] = yl; hpX[1] = yr; hpY[0] = hl; hpY[1] = hr;

                    const float e = std::max(hl * hl, hr * hr);
                    fastMs += (e > fastMs ? atkK : relK) * (e - fastMs);
                    if (slowMs == 0.0f) slowMs = e;     // démarrage : pas de fausse réduction
                    slowMs += slowK * (e - slowMs);
                    branchG += gainK * (targetG - branchG);

                    const float k = a * (aDb > 0.0f ? branchG : 1.0f);
                    yl += k * hl;
                    yr += k * hr;

                    if (fading)
                    {
                        const float f = fade.mix.getNextValue();
                        L[i] = xl + f * (yl - xl);
                        R[i] = xr + f * (yr - xr);
                    }
                    else
                    {
                        L[i] = yl;
                        R[i] = yr;
                    }
                }
            }
            return maxGr;
        }

    private:
        static constexpr int kSub = 32;
        static constexpr float kOverDb = 3.0f, kRatio = 4.0f;

        void designBass(float db) noexcept
        {
            const auto s = rbj::lowShelf(sampleRate, kShelfHz, kShelfQ, db);
            const auto d = rbj::bell(sampleRate, kDipHz, kDipQ, -kDipRatio * std::max(0.0f, db));
            shelf[0].c = s; shelf[1].c = s;
            dip[0].c = d; dip[1].c = d;
        }

        // Branche Air : boost = 1 + a·HP(12 kHz), a = 10^(dB/20) − 1. La coupe est l'inverse
        // exact du boost (miroir en dB) : 1 − a/(1+a)·HP(12 kHz / (1+a)).
        struct AirBranch { double k, hz; };
        // kAirScale : la branche est réglée 1,5 × plus fort que l'étiquette, parce que la
        // somme en phase et le compresseur rognent le boost réel (« +6 » ≈ +6,5 dB à 16 kHz
        // sur un bruit rose ; comparatif 2026-12-17 : l'original monte environ deux fois plus).
        static constexpr double kAirScale = 1.5;
        static AirBranch airBranch(float db) noexcept
        {
            const double a = std::pow(10.0, kAirScale * std::abs(db) / 20.0) - 1.0;
            if (db >= 0.0f) return { a, kAirHz };
            return { -a / (1.0 + a), kAirHz / (1.0 + a) };
        }

        void designAir(float db) noexcept
        {
            const auto ab = airBranch(db);
            const double wc = std::tan(juce::MathConstants<double>::pi * std::min(ab.hz, 0.4 * sampleRate) / sampleRate);
            hpB0 = static_cast<float>(1.0 / (1.0 + wc));
            hpA1 = static_cast<float>((wc - 1.0) / (1.0 + wc));
            airK = static_cast<float>(ab.k);
            airDesigned = db;
        }

        void resetAir() noexcept
        {
            hpX[0] = hpX[1] = hpY[0] = hpY[1] = 0.0f;
            fastMs = slowMs = 0.0f;
            branchG = 1.0f;
        }

        void skipAll(int n) noexcept
        {
            bass.skip(n);
            air.skip(n);
            designBass(bass.getCurrentValue());
            for (auto& f : shelf) f.reset();
            for (auto& f : dip) f.reset();
            resetAir();
        }

        double sampleRate = 48000.0;
        ModuleFade fade;
        juce::SmoothedValue<float> bass, air;
        Biquad shelf[2], dip[2];
        float hpB0 = 1.0f, hpA1 = 0.0f, airK = 0.0f, airDesigned = 0.0f;
        float hpX[2] {}, hpY[2] {};
        float atkK = 0.0f, relK = 0.0f, slowK = 0.0f, gainK = 0.0f;
        float fastMs = 0.0f, slowMs = 0.0f, branchG = 1.0f;
    };
}
