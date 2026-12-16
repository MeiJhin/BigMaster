#pragma once

// ---------------------------------------------------------------------------
// Filtres d'entrée (Low Cut / High Cut), en tout début de chaîne.
//
// 2e ordre (12 dB/oct), Q 0,85 → petite bosse de résonance (~+0,4 dB) juste
// avant la coupure, façon filtre de console de mastering. Latence nulle.
// Changement de position : la fréquence glisse (≈ 50 ms, en échelle log) ;
// OFF ↔ actif : fondu 20 ms. Un High Cut au-dessus de 0,45 × Fs (ex. 28 kHz
// à 44,1 / 48 kHz) n'a pas de sens : il est alors considéré comme OFF.
// ---------------------------------------------------------------------------

#include "DSPUtils.h"
#include "ClipLimiter.h"   // ModuleFade
#include "../Params.h"

namespace bm
{
    class InputFilters
    {
    public:
        static constexpr double kQ = 0.85;

        void prepare(double sr, int lcIndex, int hcIndex)
        {
            sampleRate = sr;
            glide = 1.0 - std::exp(-static_cast<double>(kSub) / (0.05 * sr));
            for (auto* s : { &lc, &hc })
            {
                s->curHz = 0.0;
                for (auto& f : s->f) f.reset();
            }
            lc.highPass = true;
            hc.highPass = false;
            const double l = lcHz(lcIndex), h = hcHz(hcIndex);
            lc.fade.prepare(sr, l > 0.0);
            hc.fade.prepare(sr, h > 0.0);
            setTarget(lc, l, true);
            setTarget(hc, h, true);
        }

        void process(float* L, float* R, int n, int lcIndex, int hcIndex) noexcept
        {
            processStage(lc, L, R, n, lcHz(lcIndex));
            processStage(hc, L, R, n, hcHz(hcIndex));
        }

    private:
        static constexpr int kSub = 32;

        struct Stage
        {
            ModuleFade fade;
            Biquad f[2];
            double curHz = 0.0, targetHz = 0.0;
            bool highPass = true;
        };

        double lcHz(int i) const noexcept
        {
            i = std::clamp(i, 0, BMChoices::lowCut.size() - 1);
            return BMChoices::lowCutHz[i];
        }
        double hcHz(int i) const noexcept
        {
            i = std::clamp(i, 0, BMChoices::highCut.size() - 1);
            const double hz = BMChoices::highCutHz[i];
            return (hz > 0.0 && hz < 0.45 * sampleRate) ? hz : 0.0;
        }

        void design(Stage& s) noexcept
        {
            const auto c = s.highPass ? rbj::highpass(sampleRate, s.curHz, kQ) : rbj::lowpass(sampleRate, s.curHz, kQ);
            s.f[0].c = c;
            s.f[1].c = c;
        }

        void setTarget(Stage& s, double hz, bool immediate) noexcept
        {
            if (hz <= 0.0) return;            // OFF : on garde la dernière fréquence pendant le fondu
            s.targetHz = hz;
            if (immediate || s.curHz <= 0.0)
            {
                s.curHz = hz;
                design(s);
            }
        }

        void processStage(Stage& s, float* L, float* R, int n, double hz) noexcept
        {
            s.fade.setOn(hz > 0.0);
            setTarget(s, hz, false);
            if (s.fade.fullyOff())
            {
                if (s.curHz > 0.0)
                {
                    s.curHz = 0.0;            // la prochaine activation repart directement à la bonne fréquence
                    for (auto& f : s.f) f.reset();
                }
                return;
            }

            const bool fading = ! s.fade.fullyOn();
            for (int start = 0; start < n; start += kSub)
            {
                if (s.curHz != s.targetHz)
                {
                    s.curHz *= std::pow(s.targetHz / s.curHz, glide);
                    if (std::abs(s.curHz / s.targetHz - 1.0) < 1.0e-3) s.curHz = s.targetHz;
                    design(s);
                }

                const int end = std::min(n, start + kSub);
                if (fading)
                {
                    for (int i = start; i < end; ++i)
                    {
                        const float m = s.fade.mix.getNextValue();
                        L[i] += m * (s.f[0].process(L[i]) - L[i]);
                        R[i] += m * (s.f[1].process(R[i]) - R[i]);
                    }
                }
                else
                {
                    for (int i = start; i < end; ++i)
                    {
                        L[i] = s.f[0].process(L[i]);
                        R[i] = s.f[1].process(R[i]);
                    }
                }
            }
        }

        double sampleRate = 48000.0, glide = 0.0;
        Stage lc, hc;
    };
}
