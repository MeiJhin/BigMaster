#pragma once

// ---------------------------------------------------------------------------
// SPECTRAL — démasquage dynamique (EQ dynamique 24 bandes, décision stéréo liée).
//
// Un seul « cerveau » de décision commun aux deux moteurs, pour qu'ils sonnent
// pareil :
//   1. Détection : 24 passe-bandes (40 Hz → 16 kHz, ≈ 3/8 d'octave) sur la somme
//      mono, énergie lissée sur ~30 ms. À Q constant, un bruit rose donne la même
//      énergie dans chaque bande : la référence est un spectre « équilibré ».
//   2. Écart de chaque bande à la moyenne de ses voisines (±4 bandes, triangle) :
//      les bosses locales (résonances, zones trop fortes) dépassent, les creux
//      sont en dessous. La pente générale du mix n'est pas touchée.
//   3. Correction : coupe jusqu'à −4 dB × Amount, remontée jusqu'à +2 dB × Amount
//      (courbes douces en tanh), moitié moins sous 80 Hz (on ne se bat pas avec
//      le kick). Attaque 15 ms, relâchement 120 ms. Décision toutes les 32 éch.
//   4. Les gains voulus sont convertis en gains de cloches en tenant compte du
//      recouvrement des cloches voisines (3 itérations de Jacobi).
//
// Moteurs :
//   LL (Low Latency) : 24 filtres en cloche en série (RBJ), latence nulle.
//   HQ (High Quality) : STFT 1024 points, recouvrement 75 %, fenêtres racine de
//      Hann ; chaque case FFT reçoit exactement la même réponse en amplitude que
//      la chaîne de cloches LL (somme des formes en dB), mais à phase nulle.
//      Latence 1024 échantillons, constante (déclarée au DAW).
// ---------------------------------------------------------------------------

#include "DSPUtils.h"
#include "ClipLimiter.h"   // ModuleFade
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <cmath>
#include <complex>
#include <vector>

namespace bm
{
    struct SpectralBands
    {
        static constexpr int kCount = 24;
        static constexpr double kLowHz = 40.0, kHighHz = 16000.0;
        static double centerHz(int i) noexcept
        {
            return kLowHz * std::pow(kHighHz / kLowHz, static_cast<double>(i) / (kCount - 1));
        }
    };

    class SpectralModule
    {
    public:
        static constexpr int kBands = SpectralBands::kCount;
        static constexpr int kFFTOrder = 10;
        static constexpr int kN = 1 << kFFTOrder;      // 1024
        static constexpr int kHop = kN / 4;            // 256
        static constexpr int kBins = kN / 2 + 1;
        static constexpr int kLatency = kN;            // latence HQ (échantillons)
        static constexpr int kDecim = 32;

        void prepare(double sampleRate, int /*maxBlock*/, bool on, float amountPct)
        {
            sr = sampleRate;
            fade.prepare(sr, on);
            amount.reset(sr, 0.1);
            amount.setCurrentAndTargetValue(amountPct * 0.01f);

            const double nyq = 0.45 * sr;
            for (int b = 0; b < kBands; ++b)
            {
                const double f = std::min(SpectralBands::centerHz(b), nyq);
                const double w0 = 2.0 * juce::MathConstants<double>::pi * f / sr;
                cosW[static_cast<size_t>(b)] = std::cos(w0);
                alphaBell[static_cast<size_t>(b)] = std::sin(w0) / (2.0 * kBellQ);
                // Passe-bande de détection (gain 0 dB au centre)
                const double alpha = std::sin(w0) / (2.0 * kDetQ);
                const double a0 = 1.0 + alpha;
                auto& d = det[static_cast<size_t>(b)];
                d.b0 = static_cast<float>(alpha / a0); d.b2 = -d.b0;
                d.a1 = static_cast<float>(-2.0 * std::cos(w0) / a0); d.a2 = static_cast<float>((1.0 - alpha) / a0);
                lowWeight[static_cast<size_t>(b)] = f < 80.0 ? 0.5f : 1.0f;
            }

            // Formes des cloches (+1 dB) : aux centres des bandes (pour la conversion
            // gain voulu → gain de cloche) et sur les cases FFT (pour le moteur HQ).
            shapeBins.assign(static_cast<size_t>(kBands * kBins), 0.0f);
            for (int b = 0; b < kBands; ++b)
            {
                Biquad unit; setBell(unit, b, 1.0f);
                for (int k = 0; k < kBands; ++k)
                    overlap[static_cast<size_t>(k)][static_cast<size_t>(b)] =
                        static_cast<float>(magDb(unit, std::min(SpectralBands::centerHz(k), nyq)));
                for (int k = 0; k < kBins; ++k)
                    shapeBins[static_cast<size_t>(b * kBins + k)] = static_cast<float>(magDb(unit, k * sr / kN));
            }

            auto tc = [this](double sec) { return static_cast<float>(1.0 - std::exp(-1.0 / (sec * sr))); };
            detCoef = tc(0.030);
            const double decimSr = sr / kDecim;
            attCoef = static_cast<float>(1.0 - std::exp(-1.0 / (0.015 * decimSr)));
            relCoef = static_cast<float>(1.0 - std::exp(-1.0 / (0.120 * decimSr)));

            fft = std::make_unique<juce::dsp::FFT>(kFFTOrder);
            for (int i = 0; i < kN; ++i)
                window[static_cast<size_t>(i)] = static_cast<float>(std::sqrt(0.5 - 0.5 * std::cos(2.0 * juce::MathConstants<double>::pi * i / kN)));
            for (auto& d : hqDry) d.prepare(kLatency + 1);
            resetState();
        }

        // Traite en place. `hq` : moteur FFT (latence kLatency, même si le module est éteint).
        void process(float* L, float* R, int n, bool on, float amountPct, bool hq,
                     std::array<float, kBands>& curveOut) noexcept
        {
            if (hq != hqActive) { hqActive = hq; resetState(); }
            fade.setOn(on);
            amount.setTargetValue(amountPct * 0.01f);
            float* io[2] = { L, R };
            const bool llIdle = ! hqActive && fade.fullyOff();

            for (int i = 0; i < n; ++i)
            {
                // --- Détection (toujours active : la courbe est prête dès l'allumage)
                const float m = 0.5f * (L[i] + R[i]);
                for (size_t b = 0; b < kBands; ++b)
                {
                    const float y = det[b].process(m);
                    energy[b] += (y * y - energy[b]) * detCoef;
                }
                const float amt = amount.getNextValue();
                if (++decimCount >= kDecim)
                {
                    decimCount = 0;
                    decide(amt);
                }

                const float mix = fade.mix.getNextValue();
                for (size_t ch = 0; ch < 2; ++ch)
                {
                    const float x = io[ch][i];
                    if (hqActive)
                    {
                        const float dry = hqDry[ch].process(x, kLatency);
                        const float wet = stftSample(ch, x);
                        io[ch][i] = dry + mix * (wet - dry);
                    }
                    else if (llActive && ! llIdle)
                    {
                        float y = x;
                        for (auto& f : bells[ch]) y = f.process(y);
                        io[ch][i] = x + mix * (y - x);
                    }
                }
                if (hqActive && ++hopCount >= kHop)
                {
                    hopCount = 0;
                    processFrames();
                }
            }

            const float shown = fade.mix.getTargetValue();
            for (size_t b = 0; b < kBands; ++b) curveOut[b] = target[b] * shown;
        }

        const std::array<float, kBands>& getCurrentGainsDb() const noexcept { return target; }

    private:
        static constexpr double kBellQ = 2.2, kDetQ = 2.5;

        struct Biquad
        {
            float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, s1 = 0, s2 = 0;
            float process(float x) noexcept
            {
                const float y = b0 * x + s1;
                s1 = b1 * x - a1 * y + s2;
                s2 = b2 * x - a2 * y;
                return y;
            }
        };

        void setBell(Biquad& f, int b, float gainDb) const noexcept
        {
            const double A = std::pow(10.0, gainDb / 40.0);
            const double al = alphaBell[static_cast<size_t>(b)], c = cosW[static_cast<size_t>(b)];
            const double a0 = 1.0 + al / A;
            f.b0 = static_cast<float>((1.0 + al * A) / a0);
            f.b1 = static_cast<float>(-2.0 * c / a0);
            f.b2 = static_cast<float>((1.0 - al * A) / a0);
            f.a1 = f.b1;
            f.a2 = static_cast<float>((1.0 - al / A) / a0);
        }

        double magDb(const Biquad& f, double hz) const noexcept
        {
            const double w = 2.0 * juce::MathConstants<double>::pi * hz / sr;
            const std::complex<double> z1 = std::polar(1.0, -w), z2 = z1 * z1;
            const auto num = static_cast<double>(f.b0) + static_cast<double>(f.b1) * z1 + static_cast<double>(f.b2) * z2;
            const auto den = 1.0 + static_cast<double>(f.a1) * z1 + static_cast<double>(f.a2) * z2;
            return 20.0 * std::log10(std::max(1.0e-9, std::abs(num / den)));
        }

        // Décision : écart aux voisines → gains voulus → gains des cloches.
        void decide(float amt) noexcept
        {
            std::array<float, kBands> lvl {};
            for (size_t b = 0; b < kBands; ++b) lvl[b] = 10.0f * std::log10(energy[b] + 1.0e-14f);

            for (int b = 0; b < kBands; ++b)
            {
                float sum = 0.0f, wsum = 0.0f;
                for (int k = std::max(0, b - 4); k <= std::min(kBands - 1, b + 4); ++k)
                {
                    if (k == b) continue;
                    const float w = 5.0f - static_cast<float>(std::abs(k - b));
                    sum += w * lvl[static_cast<size_t>(k)];
                    wsum += w;
                }
                const float d = lvl[static_cast<size_t>(b)] - sum / wsum;
                float want = 0.0f;
                if (lvl[static_cast<size_t>(b)] > -90.0f && amt > 0.0f)
                    want = d > 0.0f ? -4.0f * amt * std::tanh(0.6f * d / 4.0f)
                                    :  2.0f * amt * std::tanh(0.35f * -d / 2.0f);
                want *= lowWeight[static_cast<size_t>(b)];
                float& t = target[static_cast<size_t>(b)];
                t += (want - t) * (std::abs(want) > std::abs(t) ? attCoef : relCoef);
            }

            // Gains de cloches qui donnent la courbe voulue malgré le recouvrement.
            auto& g = bellGain;
            for (int it = 0; it < 3; ++it)
                for (size_t b = 0; b < kBands; ++b)
                {
                    float actual = 0.0f;
                    for (size_t k = 0; k < kBands; ++k) actual += overlap[b][k] * g[k];
                    g[b] = std::clamp(g[b] + 0.5f * (target[b] - actual), -8.0f, 8.0f);
                }

            float maxAbs = 0.0f;
            for (float x : target) maxAbs = std::max(maxAbs, std::abs(x));
            const bool needLL = maxAbs > 1.0e-3f;
            if (! needLL && llActive)
            {
                // Plus rien à corriger : on repasse en transparence exacte.
                llActive = false;
                g.fill(0.0f);
                for (auto& chain : bells) for (auto& f : chain) f = Biquad {};
            }
            else if (needLL)
            {
                llActive = true;
                for (size_t ch = 0; ch < 2; ++ch)
                    for (int b = 0; b < kBands; ++b)
                    {
                        auto& f = bells[ch][static_cast<size_t>(b)];
                        const float s1 = f.s1, s2 = f.s2;
                        setBell(f, b, g[static_cast<size_t>(b)]);
                        f.s1 = s1; f.s2 = s2;
                    }
            }
        }

        // --- Moteur HQ (STFT) ---
        float stftSample(size_t ch, float x) noexcept
        {
            inFifo[ch][static_cast<size_t>(kN - kHop + hopCount)] = x;
            return outFifo[ch][static_cast<size_t>(hopCount)];
        }

        void processFrames() noexcept
        {
            // Réponse par case FFT = somme des formes des cloches (en dB), à phase nulle.
            for (int k = 0; k < kBins; ++k)
            {
                float db = 0.0f;
                for (int b = 0; b < kBands; ++b) db += bellGain[static_cast<size_t>(b)] * shapeBins[static_cast<size_t>(b * kBins + k)];
                binGain[static_cast<size_t>(k)] = db == 0.0f ? 1.0f : std::pow(10.0f, db * 0.05f);
            }
            for (size_t ch = 0; ch < 2; ++ch)
            {
                auto& buf = fftBuf;
                for (int i = 0; i < kN; ++i) buf[static_cast<size_t>(i)] = inFifo[ch][static_cast<size_t>(i)] * window[static_cast<size_t>(i)];
                std::fill(buf.begin() + kN, buf.end(), 0.0f);
                fft->performRealOnlyForwardTransform(buf.data(), true);
                for (int k = 0; k < kBins; ++k)
                {
                    buf[static_cast<size_t>(2 * k)]     *= binGain[static_cast<size_t>(k)];
                    buf[static_cast<size_t>(2 * k + 1)] *= binGain[static_cast<size_t>(k)];
                }
                fft->performRealOnlyInverseTransform(buf.data());

                auto& acc = outAcc[ch];
                for (int i = 0; i < kN; ++i)
                    acc[static_cast<size_t>(i)] += buf[static_cast<size_t>(i)] * window[static_cast<size_t>(i)] * 0.5f;   // Σ Hann (75 %) = 2
                std::copy(acc.begin(), acc.begin() + kHop, outFifo[ch].begin());
                std::copy(acc.begin() + kHop, acc.end(), acc.begin());
                std::fill(acc.end() - kHop, acc.end(), 0.0f);
                std::copy(inFifo[ch].begin() + kHop, inFifo[ch].end(), inFifo[ch].begin());
            }
        }

        void resetState() noexcept
        {
            for (auto& e : energy) e = 0.0f;
            target.fill(0.0f);
            bellGain.fill(0.0f);
            for (auto& chain : bells) for (auto& f : chain) f = Biquad {};
            for (auto& d : det) { d.s1 = d.s2 = 0.0f; }
            llActive = false;
            decimCount = 0; hopCount = 0;
            for (auto& a : inFifo) a.fill(0.0f);
            for (auto& a : outFifo) a.fill(0.0f);
            for (auto& a : outAcc) a.fill(0.0f);
            for (auto& d : hqDry) d.reset();
        }

        double sr = 48000.0;
        ModuleFade fade;
        juce::SmoothedValue<float> amount;
        bool hqActive = false, llActive = false;

        std::array<double, kBands> cosW {}, alphaBell {};
        std::array<Biquad, kBands> det {};
        std::array<float, kBands> energy {}, target {}, bellGain {}, lowWeight {};
        std::array<std::array<float, kBands>, kBands> overlap {};
        std::array<std::array<Biquad, kBands>, 2> bells {};
        float detCoef = 0.0f, attCoef = 0.0f, relCoef = 0.0f;
        int decimCount = 0;

        std::unique_ptr<juce::dsp::FFT> fft;
        std::vector<float> shapeBins;
        std::array<float, kN> window {};
        std::array<float, kBins> binGain {};
        std::array<float, 2 * kN> fftBuf {};
        std::array<std::array<float, kN>, 2> inFifo {}, outFifo {}, outAcc {};
        std::array<DelayLine, 2> hqDry;
        int hopCount = 0;
    };
}
