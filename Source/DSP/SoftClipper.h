#pragma once

// ---------------------------------------------------------------------------
// Soft-clipper à genou serré, latence nulle (option A).
//
// Courbe : linéaire jusqu'au genou k, puis tangente hyperbolique qui tend vers le
// plafond c (pente continue au genou → pas de cassure audible). Plus k est proche
// de c, plus on se rapproche d'un hard clip.
//
// Astuce « résiduel » : on ne traite que la partie écrêtée e = f(x) − x.
//   y = x + bas(g(haut(x)))      avec g(x) = f(x) − x
// Sous le genou g = 0 → sortie STRICTEMENT identique à l'entrée (aucun déphasage,
// aucune latence). Au-dessus, seule la correction passe par le suréchantillonnage
// ×4 (filtres IIR polyphasés à phase minimale) et l'anti-aliasing par antidérivée
// (ADAA du 1er ordre). Un plafond dur final garantit le niveau maximal.
// ---------------------------------------------------------------------------

#include <juce_dsp/juce_dsp.h>
#include <array>
#include <cmath>

namespace bm
{
    struct ClipCurve
    {
        double k = 0.75;   // genou (linéaire)
        double c = 1.0;    // plafond
        double w = 0.25;   // c − k

        void set(double ceiling, double kneeRatio) noexcept
        {
            c = ceiling;
            k = ceiling * kneeRatio;
            w = std::max(1.0e-6, c - k);
        }

        // Résiduel g(x) = f(x) − x  (impair)
        double residual(double x) const noexcept
        {
            const double a = std::abs(x);
            if (a <= k) return 0.0;
            const double u = (a - k) / w;
            const double r = w * (std::tanh(u) - u);
            return x < 0.0 ? -r : r;
        }

        // Primitive G(x) du résiduel (paire)
        double residualAntiderivative(double x) const noexcept
        {
            const double a = std::abs(x);
            if (a <= k) return 0.0;
            const double u = (a - k) / w;
            const double lncosh = u + std::log1p(std::exp(-2.0 * u)) - 0.6931471805599453;
            return w * w * (lncosh - 0.5 * u * u);
        }
    };

    class OversampledClipper
    {
    public:
        // Suréchantillonnage visant ≈ 192 kHz : ×4 à 44,1/48 kHz, ×2 à 88,2/96 kHz, ×1 au-delà
        // (l'ADAA suffit alors). Au-dessus, le coût double sans gain audible.
        static int stagesFor(double sr) noexcept { return sr <= 50000.0 ? 2 : (sr <= 100000.0 ? 1 : 0); }

        void prepare(int maxBlock, double sr = 48000.0)
        {
            os = std::make_unique<juce::dsp::Oversampling<float>>(
                2, static_cast<size_t>(stagesFor(sr)), juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false);
            os->initProcessing(static_cast<size_t>(maxBlock));
            scratch.setSize(2, maxBlock, false, true, false);
            reset();
        }

        void reset() noexcept
        {
            if (os) os->reset();
            prevX = { 0.0, 0.0 };
            prevG = { 0.0, 0.0 };
        }

        void setCurve(double ceiling, double kneeRatio) noexcept { curve.set(ceiling, kneeRatio); }
        double getCeiling() const noexcept { return curve.c; }

        // Traite en place. Renvoie vrai si de l'écrêtage a eu lieu dans le bloc.
        bool process(float* L, float* R, int n) noexcept
        {
            float* io[2] = { L, R };
            for (int ch = 0; ch < 2; ++ch)
                juce::FloatVectorOperations::copy(scratch.getWritePointer(ch), io[ch], n);

            // Le suréchantillonnage tourne toujours (ses filtres gardent l'historique du signal).
            juce::dsp::AudioBlock<float> block(scratch.getArrayOfWritePointers(), 2, static_cast<size_t>(n));
            auto up = os->processSamplesUp(juce::dsp::AudioBlock<const float>(block));
            const size_t un = up.getNumSamples();

            // Rien au-dessus du genou, même entre les échantillons → sortie = entrée, exactement.
            if (! tailActive)
            {
                float pk = 0.0f;
                for (size_t ch = 0; ch < 2; ++ch)
                {
                    const float* d = up.getChannelPointer(ch);
                    for (size_t i = 0; i < un; ++i) pk = std::max(pk, std::abs(d[i]));
                }
                if (pk <= static_cast<float>(curve.k))
                {
                    for (size_t ch = 0; ch < 2; ++ch) { prevX[ch] = up.getChannelPointer(ch)[un - 1]; prevG[ch] = 0.0; }
                    return false;
                }
            }

            bool any = false;
            for (size_t ch = 0; ch < 2; ++ch)
            {
                float* d = up.getChannelPointer(ch);
                double x0 = prevX[ch];
                double G0 = prevG[ch];
                for (size_t i = 0; i < un; ++i)
                {
                    const double x1 = d[i];
                    double y;
                    if (std::abs(x1) <= curve.k && std::abs(x0) <= curve.k)
                    {
                        y = 0.0;
                        x0 = x1;
                        G0 = 0.0;
                    }
                    else
                    {
                        const double G1 = curve.residualAntiderivative(x1);
                        const double dx = x1 - x0;
                        y = std::abs(dx) > 1.0e-6 ? (G1 - G0) / dx : curve.residual(0.5 * (x0 + x1));
                        x0 = x1;
                        G0 = G1;
                        any = true;
                    }
                    d[i] = static_cast<float>(y);
                }
                prevX[ch] = x0;
                prevG[ch] = G0;
            }

            os->processSamplesDown(block);   // block contient maintenant le résiduel au rythme normal

            const float c = static_cast<float>(curve.c);
            for (int ch = 0; ch < 2; ++ch)
            {
                const float* e = scratch.getReadPointer(ch);
                for (int i = 0; i < n; ++i)
                    io[ch][i] = std::clamp(io[ch][i] + e[i], -c, c);   // plafond garanti
            }
            // Les filtres de rééchantillonnage ont une petite traîne : on continue un bloc de plus.
            tailActive = any;
            return any;
        }

    private:
        ClipCurve curve;
        std::unique_ptr<juce::dsp::Oversampling<float>> os;
        juce::AudioBuffer<float> scratch;
        std::array<double, 2> prevX { 0.0, 0.0 }, prevG { 0.0, 0.0 };
        bool tailActive = false;
    };
}
