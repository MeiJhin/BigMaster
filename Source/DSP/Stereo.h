#pragma once

// ---------------------------------------------------------------------------
// STEREO : largeur Mid/Side, latence nulle.
//
// Width 0…100 % → gain du côté (Side) 0…2 (50 % = neutre, 0 % = mono).
//  - Pour rétrécir : gain plat sur tout le spectre (0 % = mono strict).
//  - Pour élargir : l'élargissement est « multibande » : il agit pleinement
//    au-dessus de ~300 Hz et seulement à moitié dans le grave / bas-médium
//    (étagère du 1er ordre, sans creux ni bosse) → on élargit l'image sans
//    rendre le bas flou.
// LM (Low Mono, activé par défaut) : le Side passe dans un passe-haut
// Linkwitz-Riley 24 dB/oct à 120 Hz → tout ce qui est sous 120 Hz est mono.
// Le Mid n'est jamais filtré. Width 50 % + LM coupé = strictement transparent.
// ---------------------------------------------------------------------------

#include "DSPUtils.h"
#include "ClipLimiter.h"   // ModuleFade

namespace bm
{
    class StereoModule
    {
    public:
        static constexpr double kMonoHz = 120.0;
        static constexpr double kShelfHz = 300.0;

        void prepare(double sr, bool on, float widthPct, bool lowMono)
        {
            fade.prepare(sr, on);
            sideGain.reset(sr, 0.05);
            sideGain.setCurrentAndTargetValue(widthToGain(widthPct));
            lmMix.reset(sr, 0.03);
            lmMix.setCurrentAndTargetValue(lowMono ? 1.0f : 0.0f);
            const auto hp = rbj::highpass(sr, kMonoHz, juce::MathConstants<double>::sqrt2 * 0.5);
            hp1.c = hp; hp2.c = hp;
            hp1.reset(); hp2.reset();
            shelfK = static_cast<float>(1.0 - std::exp(-2.0 * juce::MathConstants<double>::pi * kShelfHz / sr));
            shelfLp = 0.0f;
        }

        static float widthToGain(float pct) noexcept { return std::clamp(pct, 0.0f, 100.0f) / 50.0f; }

        void process(float* L, float* R, int n, bool on, float widthPct, bool lowMono) noexcept
        {
            fade.setOn(on);
            sideGain.setTargetValue(widthToGain(widthPct));
            lmMix.setTargetValue(lowMono ? 1.0f : 0.0f);
            if (fade.fullyOff())
            {
                sideGain.skip(n);
                lmMix.skip(n);
                hp1.reset(); hp2.reset();
                shelfLp = 0.0f;
                return;
            }

            // Neutre (Width 50 %, LM coupé, module allumé) : sortie = entrée exactement.
            const bool neutral = fade.fullyOn() && ! sideGain.isSmoothing() && ! lmMix.isSmoothing()
                                 && sideGain.getTargetValue() == 1.0f && lmMix.getTargetValue() == 0.0f;
            if (neutral)
            {
                // Les filtres continuent de tourner pour que LM s'enclenche sans à-coup.
                for (int i = 0; i < n; ++i)
                {
                    const float s = 0.5f * (L[i] - R[i]);
                    hp2.process(hp1.process(s));
                    shelfLp += shelfK * (s - shelfLp);
                }
                return;
            }

            const bool fading = ! fade.fullyOn();
            for (int i = 0; i < n; ++i)
            {
                const float g = sideGain.getNextValue();
                const float lm = lmMix.getNextValue();
                const float m = 0.5f * (L[i] + R[i]);
                const float s = 0.5f * (L[i] - R[i]);
                const float sHp = hp2.process(hp1.process(s));
                const float sl = s + lm * (sHp - s);
                shelfLp += shelfK * (sl - shelfLp);

                float so;
                if (g <= 1.0f) so = g * sl;
                else           so = sl + (g - 1.0f) * (sl - 0.5f * shelfLp);

                const float yl = m + so, yr = m - so;
                if (fading)
                {
                    const float f = fade.mix.getNextValue();
                    L[i] += f * (yl - L[i]);
                    R[i] += f * (yr - R[i]);
                }
                else
                {
                    L[i] = yl;
                    R[i] = yr;
                }
            }
        }

    private:
        ModuleFade fade;
        juce::SmoothedValue<float> sideGain, lmMix;
        Biquad hp1, hp2;
        float shelfK = 0.0f, shelfLp = 0.0f;
    };
}
