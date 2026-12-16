#pragma once

// ---------------------------------------------------------------------------
// ANALOG — saturation « diode germanium », latence nulle (option A).
//
// Courbe de diode asymétrique (exponentielle, pente 1 à l'origine) :
//     f(v) = 1 − e^(−v)            v ≥ 0
//     f(v) = −(1 − e^(a·v)) / a    v < 0   (a = 0,2 : côté négatif plus doux)
// L'asymétrie produit surtout des harmoniques paires (H2 ≈ 6 dB au-dessus de H3).
//
// Comme pour le CLIP, on ne traite que le « résidu » r = h(x) − x (h = courbe
// avec drive), ajouté au signal intact : c'est une saturation en parallèle.
// Le résidu passe par un suréchantillonnage ×2/×4 (IIR polyphasé, phase minimale)
// et un anti-aliasing par antidérivée (ADAA 1er ordre, calcul en double).
// Un gain automatique lent (≈1,5 s, ±3 dB) garde le volume constant.
//
// Quatre caractères au choix (bouton dans le bandeau ANALOG) :
//   WARM  (A) : la courbe seule.
//   BASS  (B) : pré-accentuation des graves (+6 dB sous ~150 Hz) avant la
//                   diode et désaccentuation inverse du résidu → les basses
//                   (808, kick) saturent plus, les aigus restent propres.
//   PUNCH (C) : le point de polarisation suit l'enveloppe du signal →
//                   l'asymétrie (et donc la chaleur) grandit sur les transitoires.
//   ADAPT (D, défaut) : B + C réunis (comme un vrai circuit à diode avec ses
//                   condensateurs), et dosés par une écoute lente du morceau (~4 s) :
//                   - beaucoup de grave dans le mix → moins d'accent sur le grave
//                     (évite la boue), peu de grave → un peu plus ;
//                   - son percussif (facteur de crête élevé) → polarisation
//                     dynamique plus marquée ; son tenu → plus discrète.
//                   L'adaptation suit le style du morceau, pas chaque note.
// ---------------------------------------------------------------------------

#include "DSPUtils.h"
#include "ClipLimiter.h"   // ModuleFade
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <cmath>
#include <memory>
#include <vector>

namespace bm
{
    // Filtre du 1er ordre générique : y = b0·x + b1·x1 − a1·y1
    struct FirstOrder
    {
        float b0 = 1.0f, b1 = 0.0f, a1 = 0.0f;
        float x1 = 0.0f, y1 = 0.0f;
        void reset() noexcept { x1 = y1 = 0.0f; }
        float process(float x) noexcept
        {
            const float y = b0 * x + b1 * x1 - a1 * y1;
            x1 = x; y1 = y;
            return y;
        }
        // Étagère grave : gain G au continu, 1 dans l'aigu (transformée bilinéaire).
        void setLowShelf(double sr, double fc, double G, bool inverse) noexcept
        {
            const double K = std::tan(juce::MathConstants<double>::pi * fc / sr);
            double n0 = 1.0 + G * K, n1 = G * K - 1.0, d0 = 1.0 + K, d1 = K - 1.0;
            if (inverse) { std::swap(n0, d0); std::swap(n1, d1); }
            b0 = static_cast<float>(n0 / d0); b1 = static_cast<float>(n1 / d0); a1 = static_cast<float>(d1 / d0);
        }
    };

    struct DiodeCurve
    {
        static constexpr double a = 0.2;

        static double f(double v) noexcept { return v >= 0.0 ? -std::expm1(-v) : std::expm1(a * v) / a; }
        static double F(double v) noexcept { return v >= 0.0 ? v + std::expm1(-v) : -v / a + std::expm1(a * v) / (a * a); }

        // Courbe avec drive d et polarisation p (dans le domaine « drivé ») :
        //   h(x) = (f(d·x + p) − f(p)) / d      → h(0) = 0
        // Résidu g = h − x et sa primitive G.
        double d = 1.0, p = 0.0, fp = 0.0, Fp = 0.0;
        void set(double drive, double bias) noexcept { d = drive; p = bias; fp = f(p); Fp = F(p); }
        double g(double x) const noexcept { return (f(d * x + p) - fp) / d - x; }
        double G(double x) const noexcept { return (F(d * x + p) - Fp) / (d * d) - fp * x / d - 0.5 * x * x; }
    };

    class AnalogModule
    {
    public:
        enum Model { germanium = 0, grave = 1, dynamique = 2, circuit = 3 };

        void prepare(double sampleRate, int maxBlockSize, bool on, float colorPct)
        {
            sr = sampleRate;
            maxBlock = maxBlockSize;
            // ×2 / ×4 demandés à 44,1–48 kHz ; à 88,2–96 kHz un étage de moins, à 176–192 kHz deux de moins
            // (même fréquence interne ≈ 96–192 kHz, l'ADAA reste actif).
            const int reduce = sr <= 50000.0 ? 0 : (sr <= 100000.0 ? 1 : 2);
            for (int s = 0; s < 2; ++s)
            {
                osStages[static_cast<size_t>(s)] = std::max(0, s + 1 - reduce);
                os[static_cast<size_t>(s)] = std::make_unique<juce::dsp::Oversampling<float>>(
                    2, static_cast<size_t>(osStages[static_cast<size_t>(s)]), juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false);
                os[static_cast<size_t>(s)]->initProcessing(static_cast<size_t>(maxBlock));
            }
            scratch.setSize(2, maxBlock, false, true, false);
            dry.setSize(2, maxBlock, false, true, false);
            driveArr.assign(static_cast<size_t>(maxBlock), 1.0f);
            biasArr.assign(static_cast<size_t>(maxBlock * 2), 0.0f);

            color.reset(sr, 0.05);
            color.setCurrentAndTargetValue(colorPct * 0.01f);
            fade.prepare(sr, on);

            for (int ch = 0; ch < 2; ++ch)
            {
                preShelf[static_cast<size_t>(ch)].setLowShelf(sr, 150.0, 2.0, false);
                postShelf[static_cast<size_t>(ch)].setLowShelf(sr, 150.0, 2.0, true);
            }
            dcR    = static_cast<float>(std::exp(-2.0 * juce::MathConstants<double>::pi * 8.0 / sr));
            hfCoef = static_cast<float>(1.0 - std::exp(-2.0 * juce::MathConstants<double>::pi * 9000.0 / sr));
            envAtt = static_cast<float>(1.0 - std::exp(-1.0 / (0.002 * sr)));
            envRel = static_cast<float>(1.0 - std::exp(-1.0 / (0.080 * sr)));
            msCoef = static_cast<float>(1.0 - std::exp(-1.0 / (1.5 * sr)));
            agCoef = static_cast<float>(1.0 - std::exp(-1.0 / (0.25 * sr)));
            anaCoef = static_cast<float>(1.0 - std::exp(-1.0 / (4.0 * sr)));
            lowCoef = static_cast<float>(1.0 - std::exp(-2.0 * juce::MathConstants<double>::pi * 150.0 / sr));
            auto tc = [this](double sec) { return static_cast<float>(1.0 - std::exp(-1.0 / (sec * sr))); };
            fAtt = tc(0.020); sAtt = tc(0.200);
            shelfK = std::tan(juce::MathConstants<double>::pi * 150.0 / sr);
            resetState();
        }

        // Renvoie la « quantité de saturation » du bloc (0…1) pour le vumètre.
        float process(float* L, float* R, int n, bool on, float colorPct, int osIndex, int model) noexcept
        {
            fade.setOn(on);
            color.setTargetValue(colorPct * 0.01f);
            // Color à 0 (et stable) : module strictement transparent, comme éteint.
            const bool silentColor = ! color.isSmoothing() && color.getTargetValue() <= 0.0f;
            if (fade.fullyOff() || (silentColor && fade.fullyOn()))
            {
                color.skip(n);
                wasOff = true;
                return 0.0f;
            }
            if (wasOff || osIndex != activeOS || model != activeModel)
            {
                activeOS = osIndex;
                activeModel = model;
                resetState();
                wasOff = false;
            }

            float* io[2] = { L, R };
            const int factor = 1 << osStages[static_cast<size_t>(activeOS)];   // ×1, ×2 ou ×4 selon la fréquence
            const bool useShelf = activeModel == grave || activeModel == circuit;
            const bool useBias  = activeModel == dynamique || activeModel == circuit;

            if (activeModel == circuit)
            {
                analyse(L, R, n);
                const float blockCoef = 1.0f - std::exp(-static_cast<float>(n) / (2.0f * static_cast<float>(sr)));
                emphDb  += (targetEmphDb() - emphDb) * blockCoef;
                biasAmt += (targetBias() - biasAmt) * blockCoef;
                const double G = std::pow(10.0, emphDb / 20.0);
                for (size_t ch = 0; ch < 2; ++ch)
                {
                    setShelfCoefs(preShelf[ch], G, false);
                    setShelfCoefs(postShelf[ch], G, true);
                }
            }
            const float biasScale = activeModel == circuit ? biasAmt : 0.6f;

            // 1. Paramètres par échantillon + copie du signal sec + pré-accentuation
            for (int i = 0; i < n; ++i)
            {
                const float c = color.getNextValue();
                driveArr[static_cast<size_t>(i)] = dbToGain(-14.0f + 18.0f * c);
                for (size_t ch = 0; ch < 2; ++ch)
                {
                    const float x = io[ch][i];
                    dry.setSample(static_cast<int>(ch), i, x);
                    float v = x;
                    if (useShelf) v = preShelf[ch].process(x);
                    scratch.setSample(static_cast<int>(ch), i, v);

                    if (useBias)
                    {
                        const float a = std::abs(x);
                        env[ch] += (a - env[ch]) * (a > env[ch] ? envAtt : envRel);
                        biasArr[static_cast<size_t>(i * 2) + ch] = biasScale * std::min(1.0f, env[ch] * driveArr[static_cast<size_t>(i)]);
                    }
                }
                lastColor = c;
            }

            // 2. Résidu de la diode, suréchantillonné, avec ADAA
            auto& osr = *os[static_cast<size_t>(activeOS)];
            juce::dsp::AudioBlock<float> block(scratch.getArrayOfWritePointers(), 2, static_cast<size_t>(n));
            auto up = osr.processSamplesUp(juce::dsp::AudioBlock<const float>(block));
            const int un = static_cast<int>(up.getNumSamples());
            for (size_t ch = 0; ch < 2; ++ch)
            {
                float* u = up.getChannelPointer(ch);
                DiodeCurve curve;
                int lastBase = -1;
                for (int j = 0; j < un; ++j)
                {
                    const int i = j / factor;
                    if (i != lastBase)
                    {
                        const double bias = useBias ? biasArr[static_cast<size_t>(i * 2) + ch] : 0.0;
                        curve.set(driveArr[static_cast<size_t>(i)], bias);
                        lastBase = i;
                    }
                    const double x = u[j];
                    const double x0 = prevX[ch];
                    const double dx = x - x0;
                    const double r = std::abs(dx) > 1.0e-5 ? (curve.G(x) - curve.G(x0)) / dx
                                                           : curve.g(0.5 * (x + x0));
                    prevX[ch] = x;
                    u[j] = static_cast<float>(r);
                }
            }
            osr.processSamplesDown(block);

            // 3. Mélange, arrondi de l'aigu, gain automatique, fondu
            const float w = std::min(1.0f, 2.0f * lastColor);
            const float hfAmt = 0.16f * lastColor;      // ≈ −1,5 dB dans l'extrême aigu à 100 %
            const bool fading = ! fade.fullyOn();
            double resSum = 0.0, inSum = 0.0;
            for (int i = 0; i < n; ++i)
            {
                const float m = fading ? fade.mix.getNextValue() : 1.0f;
                for (size_t ch = 0; ch < 2; ++ch)
                {
                    const float x = dry.getSample(static_cast<int>(ch), i);
                    float r = scratch.getSample(static_cast<int>(ch), i);
                    if (useShelf) r = postShelf[ch].process(r);
                    // Coupe-continu du résidu (l'asymétrie crée du continu)
                    const float rd = r - dcX[ch] + dcR * dcY[ch];
                    dcX[ch] = r; dcY[ch] = rd;

                    float y = x + w * rd;
                    hfLp[ch] += (y - hfLp[ch]) * hfCoef;
                    y -= hfAmt * (y - hfLp[ch]);

                    msIn[ch]  += (x * x - msIn[ch]) * msCoef;
                    msOut[ch] += (y * y - msOut[ch]) * msCoef;
                    resSum += static_cast<double>(rd) * rd * w * w;
                    inSum  += static_cast<double>(x) * x;

                    io[ch][i] = y;
                }
                // Gain automatique commun aux deux canaux (préserve l'image stéréo)
                const float mi = msIn[0] + msIn[1], mo = msOut[0] + msOut[1];
                const float target = (mi > 1.0e-8f && mo > 1.0e-8f) ? std::clamp(std::sqrt(mi / mo), 0.7079f, 1.4125f) : 1.0f;
                autoGain += (target - autoGain) * agCoef;
                for (size_t ch = 0; ch < 2; ++ch)
                {
                    const float y = io[ch][i] * autoGain;
                    const float x = dry.getSample(static_cast<int>(ch), i);
                    io[ch][i] = x + m * (y - x);
                }
            }

            const float ratio = inSum > 1.0e-12 ? static_cast<float>(std::sqrt(resSum / inSum)) : 0.0f;
            return std::clamp(ratio * 4.0f, 0.0f, 1.0f);
        }

        // Valeurs adaptées (variante D), pour les tests et l'affichage.
        float getEmphasisDb() const noexcept { return emphDb; }
        float getBiasAmount() const noexcept { return biasAmt; }
        float getPunchValue() const noexcept { return getPunch(); }

    private:
        // Écoute lente du morceau (somme mono) : part du grave et facteur de crête.
        void analyse(const float* L, const float* R, int n) noexcept
        {
            for (int i = 0; i < n; ++i)
            {
                const float m = 0.5f * (L[i] + R[i]);
                lp1 += (m - lp1) * lowCoef;
                lp2 += (lp1 - lp2) * lowCoef;
                msLow += (lp2 * lp2 - msLow) * anaCoef;
                msAll += (m * m - msAll) * anaCoef;
                // Attaques : énergie sur 20 ms qui dépasse l'énergie sur 200 ms
                // (moyennes quadratiques symétriques : une note tenue ne compte pas).
                const float e = m * m;
                fastEnv += (e - fastEnv) * fAtt;
                slowEnv += (e - slowEnv) * sAtt;
                const float fs = std::sqrt(fastEnv), ss = std::sqrt(slowEnv);
                punchAvg += (std::max(0.0f, fs - ss) - punchAvg) * anaCoef;
                slowAvg  += (ss - slowAvg) * anaCoef;
            }
        }

        // Accent grave : 7,5 dB pour un mix pauvre en grave → 1,5 dB pour un mix très chargé.
        float targetEmphDb() const noexcept
        {
            if (msAll < 1.0e-7f) return emphDb;   // silence : on garde la valeur
            const float lowShare = std::clamp(msLow / msAll, 0.0f, 1.0f);
            return std::clamp(9.0f - 10.0f * lowShare, 1.5f, 7.5f);
        }

        // « Punch » = part d'attaques dans le signal (0 : son tenu).
        float getPunch() const noexcept { return slowAvg > 1.0e-6f ? punchAvg / slowAvg : 0.0f; }

        // Polarisation dynamique : 0,2 (son tenu) → 0,8 (très percussif).
        float targetBias() const noexcept
        {
            if (msAll < 1.0e-7f) return biasAmt;
            return 0.2f + 0.6f * std::clamp((getPunch() - kPunchLo) / (kPunchHi - kPunchLo), 0.0f, 1.0f);
        }

        void setShelfCoefs(FirstOrder& f, double G, bool inverse) const noexcept
        {
            double n0 = 1.0 + G * shelfK, n1 = G * shelfK - 1.0, d0 = 1.0 + shelfK, d1 = shelfK - 1.0;
            if (inverse) { std::swap(n0, d0); std::swap(n1, d1); }
            f.b0 = static_cast<float>(n0 / d0); f.b1 = static_cast<float>(n1 / d0); f.a1 = static_cast<float>(d1 / d0);
        }

        void resetState() noexcept
        {
            lp1 = lp2 = fastEnv = slowEnv = 0.0f;
            msLow = msAll = punchAvg = slowAvg = 0.0f;
            emphDb = 4.5f; biasAmt = 0.5f;   // départ neutre, puis adaptation douce
            for (auto& o : os) if (o) o->reset();
            for (auto& f : preShelf) f.reset();
            for (auto& f : postShelf) f.reset();
            prevX = { 0.0, 0.0 };
            dcX = dcY = hfLp = env = { 0.0f, 0.0f };
            msIn = msOut = { 0.0f, 0.0f };
            autoGain = 1.0f;
        }

        double sr = 48000.0;
        int maxBlock = 512;
        int activeOS = 0, activeModel = 0;
        bool wasOff = false;

        std::array<std::unique_ptr<juce::dsp::Oversampling<float>>, 2> os;
        std::array<int, 2> osStages { 1, 2 };
        juce::AudioBuffer<float> scratch, dry;
        std::vector<float> driveArr, biasArr;

        juce::SmoothedValue<float> color;
        float lastColor = 0.1f;
        ModuleFade fade;

        std::array<FirstOrder, 2> preShelf, postShelf;
        std::array<double, 2> prevX { 0.0, 0.0 };
        std::array<float, 2> dcX {}, dcY {}, hfLp {}, env {}, msIn {}, msOut {};
        float dcR = 0.999f, hfCoef = 0.5f, envAtt = 0.01f, envRel = 0.001f, msCoef = 1.0e-5f, agCoef = 1.0e-4f;
        float autoGain = 1.0f;

        // Analyse de la variante D
        static constexpr float kPunchLo = 0.02f, kPunchHi = 0.10f;
        float anaCoef = 1.0e-5f, lowCoef = 0.02f, fAtt = 0.002f, sAtt = 0.0002f;
        double shelfK = 0.01;
        float lp1 = 0.0f, lp2 = 0.0f, fastEnv = 0.0f, slowEnv = 0.0f;
        float msLow = 0.0f, msAll = 0.0f, punchAvg = 0.0f, slowAvg = 0.0f;
        float emphDb = 4.5f, biasAmt = 0.5f;
    };
}
