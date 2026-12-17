#pragma once

// ---------------------------------------------------------------------------
// COMP — Glue (compression 3 bandes « opto ») + Detail (compression upward).
// Latence nulle : filtres Linkwitz-Riley 4e ordre (phase minimale), détection
// uniquement sur le passé.
//
// GLUE
//   Bandes : grave < 120 Hz < médium < 6 kHz < aigu. Le grave passe aussi par
//   un passe-tout à 6 kHz pour que la somme des 3 bandes reste plate.
//   Détection RMS par bande (stéréo liée), seuil AUTOMATIQUE placé par rapport
//   au niveau moyen à long terme de la bande (≈3 s) : le réglage marche quel
//   que soit le niveau d'entrée.
//     Glue 0 %  → module transparent (fondu vers le signal sec)
//     Glue 100 % → seuil 3 dB sous la moyenne, ratio 4:1
//   Attaque lente dans le grave (30 ms), plus rapide en haut (12 / 6 ms) : les
//   transitoires passent, le corps du son est tenu (« tight » sans écraser).
//   Relâchement « opto » : rapide (70 ms) après une réduction brève, lent
//   (jusqu'à 0,5 s) quand la réduction dure — pas de pompage.
//   Bandes liées à 25 %. Gain de compensation automatique (115 % de la moyenne lente de
//   la réduction) : le volume perçu reste stable.
//
// DETAIL
//   Niveau court terme (300 ms) comparé à une référence « passages forts »
//   (suit le niveau vers le haut en 1 s, redescend de 1 dB/s seulement).
//   Écart → remontée : 0,5 × Detail × écart, plafonnée à 6 dB × Detail.
//   Garde-fou crête : la remontée ne pousse jamais une crête au-dessus des
//   crêtes des passages forts (coupure en 5 ms) → pas de pompage sur les coups.
//   Rien n'est remonté sous −55 dBFS (silences, bruit de fond).
// ---------------------------------------------------------------------------

#include "DSPUtils.h"
#include "ClipLimiter.h"   // ModuleFade
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <cmath>

namespace bm
{
    class CompModule
    {
    public:
        static constexpr int kBands = 3;

        void prepare(double sampleRate, int maxBlockSize, bool on, float gluePct, float detailPct, float outDb)
        {
            sr = sampleRate;
            juce::dsp::ProcessSpec spec { sr, static_cast<juce::uint32>(maxBlockSize), 2 };
            xLow.prepare(spec);  xLow.setType(juce::dsp::LinkwitzRileyFilterType::lowpass);  xLow.setCutoffFrequency(120.0f);
            xHigh.prepare(spec); xHigh.setType(juce::dsp::LinkwitzRileyFilterType::lowpass); xHigh.setCutoffFrequency(6000.0f);
            apLow.prepare(spec); apLow.setType(juce::dsp::LinkwitzRileyFilterType::allpass); apLow.setCutoffFrequency(6000.0f);
            dry.setSize(2, maxBlockSize, false, true, false);

            fade.prepare(sr, on);
            glue.reset(sr, 0.1);   glue.setCurrentAndTargetValue(gluePct * 0.01f);
            detail.reset(sr, 0.1); detail.setCurrentAndTargetValue(detailPct * 0.01f);
            outGain.reset(sr, 0.05); outGain.setCurrentAndTargetValue(dbToGain(outDb));
            glueFade.reset(sr, 0.03); glueFade.setCurrentAndTargetValue(gluePct > 0.0f ? 1.0f : 0.0f);

            // Détection (RMS, référence, crêtes) à chaque échantillon ; décisions (seuil, enveloppes de gain,
            // Detail) au rythme de contrôle kCtl ≈ 0,17 ms, gain interpolé entre deux décisions.
            // Même comportement qu'en calcul par échantillon, ~8× moins de log/exp.
            ctl = sr <= 50000.0 ? 8 : (sr <= 100000.0 ? 16 : 32);
            auto tc  = [this](double sec) { return static_cast<float>(1.0 - std::exp(-1.0 / (sec * sr))); };
            auto tcK = [this](double sec) { return static_cast<float>(1.0 - std::exp(-static_cast<double>(ctl) / (sec * sr))); };
            const double att[kBands] = { 0.030, 0.012, 0.006 };
            const double rms[kBands] = { 0.040, 0.015, 0.008 };
            for (int b = 0; b < kBands; ++b)
            {
                attCoef[static_cast<size_t>(b)] = tcK(att[b]);
                rmsCoef[static_cast<size_t>(b)] = tc(rms[b]);
            }
            relFast = tcK(0.070);  relSlow = tcK(0.5);
            chargeCoef = tcK(1.5); refCoef = tc(3.0); refUpCoef2 = tc(0.8); makeupCoef = tcK(3.0);
            stCoef = tc(0.3); refUpCoef = tcK(1.0);
            refDownPerSample = static_cast<float>(ctl / sr);   // 1 dB/s (par décision)
            boostUp = tcK(0.4); boostDown = tcK(0.005);
            pkRelMul = static_cast<float>(std::exp(-1.0 / (0.1 * sr)));
            resetState();
        }

        // Écrit la réduction de gain par bande (dB, max du bloc) et la remontée Detail (dB).
        void process(float* L, float* R, int n, bool on, float gluePct, float detailPct, float outDb,
                     std::array<float, kBands>& grOut, float& upOut) noexcept
        {
            grOut = { 0.0f, 0.0f, 0.0f };
            upOut = 0.0f;
            fade.setOn(on);
            glue.setTargetValue(gluePct * 0.01f);
            detail.setTargetValue(detailPct * 0.01f);
            outGain.setTargetValue(dbToGain(outDb));
            glueFade.setTargetValue(gluePct > 0.0f ? 1.0f : 0.0f);

            if (fade.fullyOff())
            {
                glue.skip(n); detail.skip(n); outGain.skip(n); glueFade.skip(n);
                wasOff = true;
                return;
            }
            if (wasOff) { resetState(); wasOff = false; }

            const bool fading = ! fade.fullyOn();
            if (fading) { dry.copyFrom(0, 0, L, n); dry.copyFrom(1, 0, R, n); }

            float* io[2] = { L, R };
            const bool glueIdle = ! glueFade.isSmoothing() && glueFade.getTargetValue() < 0.5f;

            for (int i = 0; i < n; ++i)
            {
                const float gl = glue.getNextValue();
                const float gf = glueFade.getNextValue();
                const float dt = detail.getNextValue();
                const float og = outGain.getNextValue();
                const bool decide = (ctr == 0);
                if (++ctr >= ctl) ctr = 0;

                // ---------- GLUE ----------
                // Les filtres et la détection tournent toujours (pas de transitoire au
                // réveil) ; le signal n'est modifié que si Glue > 0.
                {
                    std::array<std::array<float, kBands>, 2> band {};
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        float lo, rest, mid, hi;
                        xLow.processSample(ch, io[ch][i], lo, rest);
                        xHigh.processSample(ch, rest, mid, hi);
                        lo = apLow.processSample(ch, lo);
                        band[static_cast<size_t>(ch)] = { lo, mid, hi };
                    }
                    for (size_t b = 0; b < kBands; ++b)
                    {
                        const float e = std::max(band[0][b] * band[0][b], band[1][b] * band[1][b]);
                        ms[b] += (e - ms[b]) * rmsCoef[b];
                        // Référence = niveau moyen de la bande ; démarre sur le premier signal
                        // (pas de sur-compression au départ).
                        if (ref[b] <= 0.0f) ref[b] = ms[b];
                        ref[b] += (ms[b] - ref[b]) * refCoef;
                    }

                    if (decide)
                    {
                        const float thrOffset = kThrAt0 - (kThrAt0 - kThrAt100) * gl;
                        const float slope = 1.0f - 1.0f / (1.5f + (kRatio100 - 1.5f) * gl);
                        std::array<float, kBands> grRaw {};
                        float grMean = 0.0f;
                        for (size_t b = 0; b < kBands; ++b)
                        {
                            const float lvl = 10.0f * std::log10(ms[b] + 1.0e-12f);
                            const float thr = 10.0f * std::log10(ref[b] + 1.0e-12f) + thrOffset;
                            // Genou doux de 6 dB
                            const float over = lvl - thr;
                            float target = 0.0f;
                            if (over > 3.0f)       target = over * slope;
                            else if (over > -3.0f) target = slope * (over + 3.0f) * (over + 3.0f) / 12.0f;
                            if (lvl < -70.0f) target = 0.0f;    // silence : pas de compression

                            float& g = gr[b];
                            if (target > g) g += (target - g) * attCoef[b];
                            else
                            {
                                const float rel = relFast + (relSlow - relFast) * charge[b];
                                g += (target - g) * rel;
                            }
                            charge[b] += (std::min(1.0f, g / 3.0f) - charge[b]) * chargeCoef;
                            grRaw[b] = g;
                            grMean += g;
                        }
                        grMean /= static_cast<float>(kBands);
                        for (size_t b = 0; b < kBands; ++b)
                        {
                            const float g = 0.75f * grRaw[b] + 0.25f * grMean;
                            // Compensation 115 % de la réduction moyenne (le volume perçu est pondéré vers
                            // les passages forts, où la réduction est plus grande) : LUFS stable quand
                            // on tourne Glue, au lieu de baisser de ~1 dB à 100 %.
                            const float mt = kMakeupAmount * g;
                            makeup[b] += (mt - makeup[b]) * (mt > makeup[b] ? makeupCoef : makeupCoef * kMakeupFall);
                            bandStep[b] = (dbToGain(makeup[b] - g) - bandGain[b]) / static_cast<float>(ctl);
                            grOut[b] = std::max(grOut[b], g * gf);
                        }
                    }

                    float y[2] = { 0.0f, 0.0f };
                    for (size_t b = 0; b < kBands; ++b)
                    {
                        bandGain[b] += bandStep[b];
                        y[0] += band[0][b] * bandGain[b];
                        y[1] += band[1][b] * bandGain[b];
                    }
                    if (! glueIdle)
                        for (int ch = 0; ch < 2; ++ch)
                            io[ch][i] += gf * (y[ch] - io[ch][i]);
                }

                // ---------- DETAIL ----------
                {
                    const float l = io[0][i], r = io[1][i];
                    const float e = std::max(l * l, r * r);
                    st += (e - st) * stCoef;
                    const float a = std::max(std::abs(l), std::abs(r));
                    pkEnv = a > pkEnv ? a : pkEnv * pkRelMul;

                    if (decide)
                    {
                        const float stDb = 10.0f * std::log10(st + 1.0e-12f);
                        if (stDb > refDb) refDb += (stDb - refDb) * refUpCoef;
                        else              refDb -= refDownPerSample;

                        const float pkDb = gainToDb(pkEnv, -120.0f);
                        if (pkDb > pkRefDb) pkRefDb = pkDb;
                        else                pkRefDb -= refDownPerSample;

                        float target = 0.0f;
                        if (dt > 0.0f && stDb > -55.0f)
                        {
                            const float deficit = std::clamp(refDb - stDb, 0.0f, 24.0f);
                            target = std::min(6.0f * dt, 0.5f * dt * deficit);
                            target = std::min(target, std::max(0.0f, pkRefDb - pkDb - 0.5f));
                        }
                        boost += (target - boost) * (target > boost ? boostUp : boostDown);
                        if (dt <= 0.0f && boost < 1.0e-4f) boost = 0.0f;
                        upOut = std::max(upOut, boost);
                        detStep = ((boost > 0.0f ? dbToGain(boost) : 1.0f) - detGain) / static_cast<float>(ctl);
                    }
                    detGain += detStep;
                    const float g = detGain * og;
                    io[0][i] = l * g;
                    io[1][i] = r * g;
                }
            }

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
        }

    private:
        void resetState() noexcept
        {
            xLow.reset(); xHigh.reset(); apLow.reset();
            ms = ref = gr = charge = makeup = { 0.0f, 0.0f, 0.0f };
            st = 0.0f; refDb = -100.0f; pkEnv = 0.0f; pkRefDb = -120.0f; boost = 0.0f;
            bandGain = { 1.0f, 1.0f, 1.0f };
            bandStep = { 0.0f, 0.0f, 0.0f };
            detGain = 1.0f; detStep = 0.0f;
            ctr = 0;
        }

        double sr = 48000.0;
        juce::dsp::LinkwitzRileyFilter<float> xLow, xHigh, apLow;
        juce::AudioBuffer<float> dry;
        ModuleFade fade;
        juce::SmoothedValue<float> glue, detail, glueFade;
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> outGain;
        bool wasOff = false;

        std::array<float, kBands> attCoef {}, rmsCoef {};
        static constexpr float kThrAt0 = 6.0f, kThrAt100 = -4.0f, kRatio100 = 4.0f;
        float refUpCoef2 = 0.0f;
        float relFast = 0.0f, relSlow = 0.0f, chargeCoef = 0.0f, refCoef = 0.0f, makeupCoef = 0.0f;
        std::array<float, kBands> ms {}, ref {}, gr {}, charge {}, makeup {};
        static constexpr float kMakeupAmount = 1.15f, kMakeupFall = 1.0f;

        float stCoef = 0.0f, refUpCoef = 0.0f, refDownPerSample = 0.0f, boostUp = 0.0f, boostDown = 0.0f, pkRelMul = 0.0f;
        float st = 0.0f, refDb = -100.0f, pkEnv = 0.0f, pkRefDb = -120.0f, boost = 0.0f;

        // Rythme de contrôle
        int ctl = 8, ctr = 0;
        std::array<float, kBands> bandGain { 1.0f, 1.0f, 1.0f }, bandStep {};
        float detGain = 1.0f, detStep = 0.0f;
    };
}
