#pragma once

// ---------------------------------------------------------------------------
// Mesures de sortie (thread audio, sans allocation ni verrou).
//
// LoudnessMeter : ITU-R BS.1770-4 / EBU R128.
//  - Pondération K (pré-filtre + RLB) recalculée pour toute fréquence d'échantillonnage.
//  - Blocs de 100 ms. Momentané = 400 ms, court terme (LUFS S) = 3 s.
//  - Intégré (LUFS I) : blocs de 400 ms (recouvrement 75 %), porte absolue −70 LUFS
//    puis porte relative −10 LU. Histogramme 0,1 dB → mémoire fixe, durée illimitée.
//  - LRA (EBU Tech 3342) : valeurs court terme, portes −70 / −20 LU, 95e − 10e centile.
//
// ScopeFifo : file sans verrou (un écrivain audio, un lecteur UI) d'échantillons
// stéréo pour le spectre, le goniomètre et l'analyseur panoramique.
// ---------------------------------------------------------------------------

#include "DSPUtils.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>

namespace bm
{
    // Pondération K (BS.1770) pour Fs quelconque : pré-filtre (étagère aiguë) + RLB (passe-haut).
    // Formules de libebur128.
    inline void designKWeighting(double sr, BiquadCoeffs& pre, BiquadCoeffs& rlb) noexcept
    {
        {
            const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
            const double K = std::tan(juce::MathConstants<double>::pi * f0 / sr);
            const double Vh = std::pow(10.0, G / 20.0), Vb = std::pow(Vh, 0.4996667741545416);
            const double a0 = 1.0 + K / Q + K * K;
            pre = { (Vh + Vb * K / Q + K * K) / a0, 2.0 * (K * K - Vh) / a0, (Vh - Vb * K / Q + K * K) / a0,
                    2.0 * (K * K - 1.0) / a0, (1.0 - K / Q + K * K) / a0 };
        }
        {
            const double f0 = 38.13547087602444, Q = 0.5003270373238773;
            const double K = std::tan(juce::MathConstants<double>::pi * f0 / sr);
            const double a0 = 1.0 + K / Q + K * K;
            rlb = { 1.0, -2.0, 1.0, 2.0 * (K * K - 1.0) / a0, (1.0 - K / Q + K * K) / a0 };
        }
    }

    class LoudnessMeter
    {
    public:
        static constexpr float kSilence = -100.0f;

        void prepare(double sr)
        {
            sampleRate = sr;
            blockLen = std::max(1, static_cast<int>(std::lround(0.1 * sr)));

            designKWeighting(sr, pre, rlb);
            for (int ch = 0; ch < 2; ++ch)
            {
                f1[ch].c = pre;
                f2[ch].c = rlb;
            }
            reset();
        }

        void reset() noexcept
        {
            for (int ch = 0; ch < 2; ++ch) { f1[ch].reset(); f2[ch].reset(); }
            acc = 0.0;
            count = 0;
            blocks.fill(0.0);
            blockIdx = 0;
            blocksSeen = 0;
            resetIntegrated();
            shortTerm = momentary = kSilence;
        }

        // Remet à zéro LUFS I et LRA (double-clic sur LUFS I).
        void resetIntegrated() noexcept
        {
            intCount.fill(0); intEnergy.fill(0.0);
            stCount.fill(0);  stEnergy.fill(0.0);
            // La mesure repart de zéro : les fenêtres 400 ms / 3 s ne mélangent pas l'avant-reset.
            blocks.fill(0.0);
            blockIdx = 0;
            blocksSeen = 0;
            integrated = kSilence;
            lra = 0.0f;
        }

        void process(const float* L, const float* R, int n) noexcept
        {
            for (int i = 0; i < n; ++i)
            {
                const double l = f2[0].process(f1[0].process(L[i]));
                const double r = f2[1].process(f1[1].process(R[i]));
                acc += l * l + r * r;
                if (++count >= blockLen) finishBlock();
            }
        }

        float getShortTerm() const noexcept  { return shortTerm; }
        float getMomentary() const noexcept  { return momentary; }
        float getIntegrated() const noexcept { return integrated; }
        float getLra() const noexcept        { return lra; }

    private:
        static constexpr int kBlocks = 30;                 // 3 s de blocs de 100 ms
        static constexpr float kHistLo = -70.0f, kHistStep = 0.1f;
        static constexpr int kHistBins = 800;              // −70 … +10 LUFS

        static float toLufs(double ms) noexcept
        {
            return ms > 1.0e-12 ? static_cast<float>(-0.691 + 10.0 * std::log10(ms)) : kSilence;
        }
        static int binOf(float lufs) noexcept
        {
            return std::clamp(static_cast<int>((lufs - kHistLo) / kHistStep), 0, kHistBins - 1);
        }

        void finishBlock() noexcept
        {
            blocks[static_cast<size_t>(blockIdx)] = acc / blockLen;
            blockIdx = (blockIdx + 1) % kBlocks;
            ++blocksSeen;
            acc = 0.0;
            count = 0;

            auto meanOfLast = [&](int k)
            {
                k = std::min(k, std::min(blocksSeen, kBlocks));
                double s = 0.0;
                for (int j = 1; j <= k; ++j) s += blocks[static_cast<size_t>((blockIdx - j + kBlocks) % kBlocks)];
                return s / std::max(1, k);
            };
            const double mMs = meanOfLast(4), sMs = meanOfLast(kBlocks);
            momentary = toLufs(mMs);
            shortTerm = toLufs(sMs);

            // Intégré : un bloc de 400 ms toutes les 100 ms
            if (blocksSeen >= 4 && momentary > kHistLo)
            {
                const int b = binOf(momentary);
                ++intCount[static_cast<size_t>(b)];
                intEnergy[static_cast<size_t>(b)] += mMs;
            }
            if (blocksSeen >= kBlocks && shortTerm > kHistLo)
            {
                const int b = binOf(shortTerm);
                ++stCount[static_cast<size_t>(b)];
                stEnergy[static_cast<size_t>(b)] += sMs;
            }
            computeIntegrated();
            computeLra();
        }

        void computeIntegrated() noexcept
        {
            double e = 0.0; long long c = 0;
            for (int b = 0; b < kHistBins; ++b) { e += intEnergy[static_cast<size_t>(b)]; c += intCount[static_cast<size_t>(b)]; }
            if (c == 0) { integrated = kSilence; return; }
            const float rel = toLufs(e / static_cast<double>(c)) - 10.0f;
            e = 0.0; c = 0;
            for (int b = binOf(rel); b < kHistBins; ++b) { e += intEnergy[static_cast<size_t>(b)]; c += intCount[static_cast<size_t>(b)]; }
            integrated = c > 0 ? toLufs(e / static_cast<double>(c)) : kSilence;
        }

        void computeLra() noexcept
        {
            double e = 0.0; long long c = 0;
            for (int b = 0; b < kHistBins; ++b) { e += stEnergy[static_cast<size_t>(b)]; c += stCount[static_cast<size_t>(b)]; }
            if (c < 2) { lra = 0.0f; return; }
            const int start = binOf(toLufs(e / static_cast<double>(c)) - 20.0f);
            long long total = 0;
            for (int b = start; b < kHistBins; ++b) total += stCount[static_cast<size_t>(b)];
            if (total < 2) { lra = 0.0f; return; }
            const long long i10 = static_cast<long long>(0.10 * static_cast<double>(total - 1));
            const long long i95 = static_cast<long long>(0.95 * static_cast<double>(total - 1));
            long long run = 0; int lo = start, hi = start; bool gotLo = false;
            for (int b = start; b < kHistBins; ++b)
            {
                run += stCount[static_cast<size_t>(b)];
                if (! gotLo && run > i10) { lo = b; gotLo = true; }
                if (run > i95) { hi = b; break; }
            }
            lra = static_cast<float>(hi - lo) * kHistStep;
        }

        double sampleRate = 48000.0;
        int blockLen = 4800, count = 0, blockIdx = 0, blocksSeen = 0;
        double acc = 0.0;
        BiquadCoeffs pre, rlb;
        Biquad f1[2], f2[2];
        std::array<double, kBlocks> blocks {};
        std::array<unsigned int, kHistBins> intCount {}, stCount {};
        std::array<double, kHistBins> intEnergy {}, stEnergy {};
        float shortTerm = kSilence, momentary = kSilence, integrated = kSilence, lra = 0.0f;
    };

    // File stéréo sans verrou (audio → UI). Si l'UI ne lit pas, les nouveaux échantillons sont perdus.
    class ScopeFifo
    {
    public:
        static constexpr int kSize = 1 << 15;

        ScopeFifo() : fifo(kSize) { left.fill(0.0f); right.fill(0.0f); }

        void push(const float* L, const float* R, int n) noexcept
        {
            int s1, n1, s2, n2;
            fifo.prepareToWrite(n, s1, n1, s2, n2);
            for (int i = 0; i < n1; ++i) { left[static_cast<size_t>(s1 + i)] = L[i]; right[static_cast<size_t>(s1 + i)] = R[i]; }
            for (int i = 0; i < n2; ++i) { left[static_cast<size_t>(s2 + i)] = L[n1 + i]; right[static_cast<size_t>(s2 + i)] = R[n1 + i]; }
            fifo.finishedWrite(n1 + n2);
        }

        // Lecture côté UI : renvoie le nombre d'échantillons copiés.
        int pull(float* L, float* R, int maxN) noexcept
        {
            int s1, n1, s2, n2;
            fifo.prepareToRead(std::min(maxN, fifo.getNumReady()), s1, n1, s2, n2);
            for (int i = 0; i < n1; ++i) { L[i] = left[static_cast<size_t>(s1 + i)]; R[i] = right[static_cast<size_t>(s1 + i)]; }
            for (int i = 0; i < n2; ++i) { L[n1 + i] = left[static_cast<size_t>(s2 + i)]; R[n1 + i] = right[static_cast<size_t>(s2 + i)]; }
            fifo.finishedRead(n1 + n2);
            return n1 + n2;
        }

    private:
        juce::AbstractFifo fifo;
        std::array<float, kSize> left {}, right {};
    };
}
