#pragma once

// Modules CLIP et LIMITER (fin de chaîne).

#include "DSPUtils.h"
#include "SoftClipper.h"
#include <juce_audio_basics/juce_audio_basics.h>

namespace bm
{
    // Fondu d'activation d'un module (évite les clics à l'allumage / extinction).
    struct ModuleFade
    {
        juce::SmoothedValue<float> mix;
        void prepare(double sr, bool on) { mix.reset(sr, 0.02); mix.setCurrentAndTargetValue(on ? 1.0f : 0.0f); }
        void setOn(bool on) noexcept { mix.setTargetValue(on ? 1.0f : 0.0f); }
        bool fullyOff() const noexcept { return ! mix.isSmoothing() && mix.getTargetValue() < 0.5f; }
        bool fullyOn()  const noexcept { return ! mix.isSmoothing() && mix.getTargetValue() > 0.5f; }
    };

    // ---------------------------------------------------------------------------
    // CLIP : gain d'attaque −12…+12 dB → soft-clipper ×4, plafond −0,1 dBFS.
    // ---------------------------------------------------------------------------
    class ClipModule
    {
    public:
        static constexpr float kCeilingDb = -0.1f;
        static constexpr double kKnee = 0.72;    // genou à ≈ −2,9 dB sous le plafond : soft mais serré

        void prepare(double sr, int maxBlock, bool on, float gainDb)
        {
            clipper.prepare(maxBlock, sr);
            clipper.setCurve(dbToGain(kCeilingDb), kKnee);
            gain.reset(sr, 0.03);
            gain.setCurrentAndTargetValue(dbToGain(gainDb));
            fade.prepare(sr, on);
            dry.setSize(2, maxBlock, false, true, false);
        }

        // Renvoie la quantité d'écrêtage du bloc (dB, crête entrée / crête sortie).
        float process(float* L, float* R, int n, bool on, float gainDb) noexcept
        {
            fade.setOn(on);
            gain.setTargetValue(dbToGain(gainDb));
            if (fade.fullyOff())
            {
                gain.skip(n);
                return 0.0f;
            }

            const bool fading = ! fade.fullyOn();
            if (fading)
            {
                dry.copyFrom(0, 0, L, n);
                dry.copyFrom(1, 0, R, n);
            }

            float pkIn = 0.0f;
            for (int i = 0; i < n; ++i)
            {
                const float g = gain.getNextValue();
                L[i] *= g;
                R[i] *= g;
                pkIn = std::max(pkIn, std::max(std::abs(L[i]), std::abs(R[i])));
            }

            clipper.process(L, R, n);

            float pkOut = 0.0f;
            for (int i = 0; i < n; ++i) pkOut = std::max(pkOut, std::max(std::abs(L[i]), std::abs(R[i])));

            if (fading)
            {
                const float* dL = dry.getReadPointer(0);
                const float* dR = dry.getReadPointer(1);
                for (int i = 0; i < n; ++i)
                {
                    const float m = fade.mix.getNextValue();
                    L[i] = dL[i] + m * (L[i] - dL[i]);
                    R[i] = dR[i] + m * (R[i] - dR[i]);
                }
            }
            return (pkIn > pkOut && pkOut > 1.0e-6f) ? gainToDb(pkIn / pkOut) : 0.0f;
        }

    private:
        OversampledClipper clipper;
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> gain;
        ModuleFade fade;
        juce::AudioBuffer<float> dry;
    };

    // ---------------------------------------------------------------------------
    // Détecteur de crête vraie (true peak) : interpolation ×4 par sinc fenêtré
    // (32 points par phase). Renvoie la crête de l'échantillon d'il y a kDelay
    // échantillons et des 3 points intermédiaires qui le suivent.
    // ---------------------------------------------------------------------------
    class TruePeakDetector
    {
    public:
        static constexpr int kTaps = 32;
        static constexpr int kDelay = kTaps / 2;

        TruePeakDetector()
        {
            for (int p = 1; p < 4; ++p)
            {
                double sum = 0.0;
                for (int k = 0; k < kTaps; ++k)
                {
                    const double t = (k - kDelay) + p / 4.0;
                    const double sinc = std::abs(t) < 1.0e-9 ? 1.0 : std::sin(juce::MathConstants<double>::pi * t) / (juce::MathConstants<double>::pi * t);
                    const double w = 0.42 + 0.5 * std::cos(juce::MathConstants<double>::pi * t / kDelay)
                                   + 0.08 * std::cos(2.0 * juce::MathConstants<double>::pi * t / kDelay);
                    h[static_cast<size_t>(p - 1)][static_cast<size_t>(k)] = static_cast<float>(sinc * w);
                    sum += sinc * w;
                }
                for (auto& c : h[static_cast<size_t>(p - 1)]) c = static_cast<float>(c / sum);
            }
        }

        void reset() noexcept { hist.fill(0.0f); pos = 0; }

        float push(float x) noexcept
        {
            pos = (pos + 1) & (kTaps - 1);
            hist[static_cast<size_t>(pos)] = x;
            // hist[(pos - k) & (kTaps-1)] = x[n - k]
            float m = std::abs(hist[static_cast<size_t>((pos - kDelay) & (kTaps - 1))]);
            for (size_t p = 0; p < 3; ++p)
            {
                float acc = 0.0f;
                for (int k = 0; k < kTaps; ++k)
                    acc += hist[static_cast<size_t>((pos - k) & (kTaps - 1))] * h[p][static_cast<size_t>(k)];
                m = std::max(m, std::abs(acc));
            }
            return m;
        }

    private:
        std::array<std::array<float, kTaps>, 3> h {};
        std::array<float, kTaps> hist {};
        int pos = 0;
    };

    // ---------------------------------------------------------------------------
    // LIMITER
    //  Type 1 (défaut) : latence nulle. Suiveur de crête à attaque courte (≈0,4 ms) et
    //    relâchement adaptatif ; ce qui dépasse est rattrapé par un soft-clip assez bas
    //    (genou 0,80) → punchy, coloré, il « clippe » un peu les transitoires.
    //  Clean (CL) : look-ahead 2 ms (déclaré au DAW). Maintien du minimum + lissage en
    //    boîte de la même longueur : le gain est déjà descendu quand la crête arrive.
    //    Le soft-clip final ne sert que de filet (genou 0,97).
    //  TP : plafond −1 dBTP. Le soft-clip final travaille ×4 → il borne aussi les crêtes
    //    entre échantillons. Sans TP : plafond −0,3 dBFS.
    // ---------------------------------------------------------------------------
    class LimiterModule
    {
    public:
        static constexpr double kLookaheadSeconds = 0.002;

        static int lookaheadSamples(double sr) noexcept { return static_cast<int>(std::lround(kLookaheadSeconds * sr)); }

        void prepare(double sr, int maxBlock, bool on, float gainDb)
        {
            sampleRate = sr;
            clipper.prepare(maxBlock, sr);
            gain.reset(sr, 0.03);
            gain.setCurrentAndTargetValue(dbToGain(gainDb));
            fade.prepare(sr, on);
            dry.setSize(2, maxBlock, false, true, false);

            maxLook = lookaheadSamples(sr) + 2;
            for (auto& d : delay) d.prepare(maxLook + 2);
            for (auto& d : dryDelay) d.prepare(maxLook + 2);
            holdVal.assign(static_cast<size_t>(maxLook + 2), 1.0f);
            holdIdx.assign(static_cast<size_t>(maxLook + 2), 0);
            boxBuf.assign(static_cast<size_t>(maxLook + 2), 1.0f);

            attackCoef = static_cast<float>(1.0 - std::exp(-1.0 / (0.0004 * sr)));
            slowCoef   = static_cast<float>(1.0 - std::exp(-1.0 / (0.6 * sr)));
            resetState(false, false);
        }

        // Renvoie la réduction de gain maximale du bloc (dB, positive).
        float process(float* L, float* R, int n, bool on, float gainDb, bool clean, bool truePeak) noexcept
        {
            if (clean != cleanActive || truePeak != tpActive)
                resetState(clean, truePeak);

            const float ceiling = dbToGain(truePeak ? -1.0f : -0.3f);
            // La détection vise un peu sous le plafond en TP (crêtes entre échantillons).
            const float target = ceiling * (truePeak ? (clean ? 0.985f : 0.96f) : 0.995f);
            // Type 1 + TP : sans anticipation, l'écrêteur final vise ~1 dB plus bas pour
            // absorber les crêtes entre échantillons qu'il crée lui-même (meilleur effort).
            clipper.setCurve(truePeak && ! clean ? ceiling * (sampleRate < 60000.0 ? 0.84f : 0.92f) : ceiling, clean ? 0.97 : 0.80);

            fade.setOn(on);
            gain.setTargetValue(dbToGain(gainDb));
            const int look = clean ? lookaheadSamples(sampleRate) : 0;
            // Fenêtre d'anticipation : le détecteur TP a lui-même kDelay échantillons de retard.
            const int win = windowFor(clean, truePeak);

            relCoef = releaseCoef();   // une fois par bloc (exp coûteuse)
            const bool off = fade.fullyOff();
            const bool fading = ! off && ! fade.fullyOn();
            float minGain = 1.0f;

            for (int i = 0; i < n; ++i)
            {
                const float g = gain.getNextValue();
                const float xl = L[i], xr = R[i];
                // Chemin sec retardé : sert quand le module est éteint ou en fondu (latence constante).
                const float sl = look > 0 ? dryDelay[0].process(xl, look) : xl;
                const float sr = look > 0 ? dryDelay[1].process(xr, look) : xr;

                const float al = xl * g, ar = xr * g;
                float pk = std::max(std::abs(al), std::abs(ar));
                if (truePeak)
                {
                    const float tpk = std::max(tpDet[0].push(al), tpDet[1].push(ar));   // retard kDelay
                    pk = clean ? tpk : std::max(pk, tpk);
                }
                const float req = pk > target ? target / pk : 1.0f;

                float gr;
                if (clean)
                {
                    const float held = holdMin(req, win);
                    env = held < env ? held : env + (held - env) * relCoef;
                    gr = boxAverage(env, win);
                }
                else
                {
                    env += (req - env) * (req < env ? attackCoef : relCoef);
                    gr = env;
                }
                slowGr += (gr - slowGr) * slowCoef;
                minGain = std::min(minGain, gr);

                const float dl = look > 0 ? delay[0].process(al, look) : al;
                const float dr = look > 0 ? delay[1].process(ar, look) : ar;
                if (off) { L[i] = sl; R[i] = sr; continue; }
                L[i] = dl * gr;
                R[i] = dr * gr;
                if (fading) { dry.setSample(0, i, sl); dry.setSample(1, i, sr); }
            }
            if (off)
                return 0.0f;

            float pkBefore = 0.0f;
            for (int i = 0; i < n; ++i) pkBefore = std::max(pkBefore, std::max(std::abs(L[i]), std::abs(R[i])));
            clipper.process(L, R, n);
            float pkAfter = 0.0f;
            for (int i = 0; i < n; ++i) pkAfter = std::max(pkAfter, std::max(std::abs(L[i]), std::abs(R[i])));

            if (fading)
            {
                const float* dL = dry.getReadPointer(0);
                const float* dR = dry.getReadPointer(1);
                for (int i = 0; i < n; ++i)
                {
                    const float m = fade.mix.getNextValue();
                    L[i] = dL[i] + m * (L[i] - dL[i]);
                    R[i] = dR[i] + m * (R[i] - dR[i]);
                }
            }

            const float clipDb = (pkBefore > pkAfter && pkAfter > 1.0e-6f) ? gainToDb(pkBefore / pkAfter) : 0.0f;
            return -gainToDb(minGain) + clipDb;
        }

    private:
        // Relâchement adaptatif : rapide sur les crêtes isolées, plus lent quand
        // la réduction dure (évite le pompage sur les passages denses).
        float releaseCoef() const noexcept
        {
            const float sustainedDb = std::clamp(-gainToDb(std::max(slowGr, 1.0e-3f)) / 6.0f, 0.0f, 1.0f);
            const double base = cleanActive ? 0.060 : 0.035;
            const double t = base * (1.0 + 4.0 * sustainedDb);
            return static_cast<float>(1.0 - std::exp(-1.0 / (t * sampleRate)));
        }

        // Minimum glissant sur look+1 échantillons (file monotone, sans allocation).
        float holdMin(float v, int look) noexcept
        {
            const int cap = static_cast<int>(holdVal.size());
            while (holdCount > 0 && holdVal[static_cast<size_t>((holdHead + holdCount - 1) % cap)] >= v) --holdCount;
            const int pos = (holdHead + holdCount) % cap;
            holdVal[static_cast<size_t>(pos)] = v;
            holdIdx[static_cast<size_t>(pos)] = sampleCounter;
            ++holdCount;
            while (holdIdx[static_cast<size_t>(holdHead)] <= sampleCounter - (look + 1)) { holdHead = (holdHead + 1) % cap; --holdCount; }
            ++sampleCounter;
            return holdVal[static_cast<size_t>(holdHead)];
        }

        // Moyenne glissante sur `look` échantillons (somme en double, sans dérive).
        float boxAverage(float v, int look) noexcept
        {
            if (look <= 0) return v;
            boxSum += static_cast<double>(v) - boxBuf[static_cast<size_t>(boxPos)];
            boxBuf[static_cast<size_t>(boxPos)] = v;
            boxPos = (boxPos + 1) % look;
            return static_cast<float>(boxSum / look);
        }

        int windowFor(bool clean, bool tp) const noexcept
        {
            return clean ? lookaheadSamples(sampleRate) - (tp ? TruePeakDetector::kDelay : 0) : 0;
        }

        void resetState(bool clean, bool tp) noexcept
        {
            cleanActive = clean;
            tpActive = tp;
            for (auto& d : tpDet) d.reset();
            env = 1.0f;
            slowGr = 1.0f;
            holdHead = holdCount = 0;
            sampleCounter = 0;
            std::fill(boxBuf.begin(), boxBuf.end(), 1.0f);
            boxPos = 0;
            boxSum = windowFor(clean, tp);
            for (auto& d : delay) d.reset();
            for (auto& d : dryDelay) d.reset();
            clipper.reset();
        }

        double sampleRate = 48000.0;
        OversampledClipper clipper;
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> gain;
        ModuleFade fade;
        juce::AudioBuffer<float> dry;

        std::array<DelayLine, 2> delay, dryDelay;
        std::array<TruePeakDetector, 2> tpDet;
        std::vector<float> holdVal, boxBuf;
        std::vector<juce::int64> holdIdx;
        int holdHead = 0, holdCount = 0, boxPos = 0, maxLook = 0;
        juce::int64 sampleCounter = 0;
        double boxSum = 0.0;

        float env = 1.0f, slowGr = 1.0f, attackCoef = 0.1f, slowCoef = 0.001f, relCoef = 0.01f;
        bool cleanActive = false, tpActive = false;
    };
}
