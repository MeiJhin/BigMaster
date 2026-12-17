// Tests unitaires de Big Master. Sortie : 0 si tout passe, 1 sinon.
#include "PluginProcessor.h"
#include "Auto/AutoEngine.h"
#include <juce_dsp/juce_dsp.h>
#include <iostream>
#include <random>
#include <complex>

namespace
{
    int failures = 0;

    void check(bool ok, const juce::String& what)
    {
        std::cout << (ok ? "  [OK]   " : "  [ECHEC] ") << what << "\n";
        if (! ok) ++failures;
    }

    std::unique_ptr<BigMasterAudioProcessor> makeProc(double sr, int block)
    {
        auto p = std::unique_ptr<BigMasterAudioProcessor>(dynamic_cast<BigMasterAudioProcessor*>(createPluginFilter()));
        p->setPlayConfigDetails(2, 2, sr, block);
        p->prepareToPlay(sr, block);
        return p;
    }

    void setP(BigMasterAudioProcessor& p, const char* id, float plain)
    {
        auto* prm = p.getAPVTS().getParameter(id);
        prm->setValueNotifyingHost(prm->convertTo0to1(plain));
    }

    // « Tout à zéro » : modules transparents (Color à 0, Width neutre, LM coupé).
    void setAllNeutral(BigMasterAudioProcessor& p)
    {
        setP(p, BMParamIDs::color, 0.0f);
        setP(p, BMParamIDs::lowMono, 0.0f);
        setP(p, BMParamIDs::lowCut, 0.0f);   // OFF
        setP(p, BMParamIDs::highCut, 6.0f);  // OFF
    }

    // Traite un signal complet par blocs ; renvoie la sortie (2 canaux).
    juce::AudioBuffer<float> run(BigMasterAudioProcessor& p, const juce::AudioBuffer<float>& in, int block)
    {
        juce::AudioBuffer<float> out(in);
        juce::MidiBuffer midi;
        for (int start = 0; start < out.getNumSamples(); start += block)
        {
            const int n = std::min(block, out.getNumSamples() - start);
            juce::AudioBuffer<float> view(out.getArrayOfWritePointers(), 2, start, n);
            p.processBlock(view, midi);
        }
        return out;
    }

    juce::AudioBuffer<float> noise(int n, float amp, unsigned seed = 1)
    {
        juce::AudioBuffer<float> b(2, n);
        std::mt19937 rng(seed);
        std::uniform_real_distribution<float> d(-amp, amp);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < n; ++i) b.setSample(ch, i, d(rng));
        return b;
    }

    float maxDiff(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, int delay, float gain = 1.0f)
    {
        float m = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = delay; i < a.getNumSamples(); ++i)
                m = std::max(m, std::abs(b.getSample(ch, i) - gain * a.getSample(ch, i - delay)));
        return m;
    }

    float peakOf(const juce::AudioBuffer<float>& b, int from = 0)
    {
        float m = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = from; i < b.getNumSamples(); ++i) m = std::max(m, std::abs(b.getSample(ch, i)));
        return m;
    }

    // Crête vraie (true peak) estimée par suréchantillonnage ×4 FIR à phase linéaire de haute qualité.
    float truePeakOf(const juce::AudioBuffer<float>& b, int from = 0)
    {
        juce::dsp::Oversampling<float> os(2, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
        const int n = b.getNumSamples() - from;
        os.initProcessing(static_cast<size_t>(n));
        juce::AudioBuffer<float> c(2, n);
        for (int ch = 0; ch < 2; ++ch) c.copyFrom(ch, 0, b, ch, from, n);
        juce::dsp::AudioBlock<float> blk(c);
        auto up = os.processSamplesUp(juce::dsp::AudioBlock<const float>(blk));
        float m = 0.0f;
        for (size_t ch = 0; ch < 2; ++ch)
            for (size_t i = 0; i < up.getNumSamples(); ++i) m = std::max(m, std::abs(up.getSample(static_cast<int>(ch), static_cast<int>(i))));
        return m;
    }

    // Musique synthétique « dure » : kick 50 Hz percussif + accords + bruit (crêtes et transitoires).
    // Analyse spectrale d'un canal (FFT 32768 points, fenêtre de Hann) d'un sinus aligné sur une case.
    struct ToneReport { float h2Db, h3Db, aliasDb; };
    ToneReport analyseTone(const juce::AudioBuffer<float>& b, int from, int bin, int maxBin = -1)
    {
        constexpr int order = 15, N = 1 << order;
        juce::dsp::FFT fft(order);
        std::vector<float> data(static_cast<size_t>(2 * N), 0.0f);
        for (int i = 0; i < N; ++i)
        {
            const float w = 0.5f - 0.5f * std::cos(2.0f * juce::MathConstants<float>::pi * i / N);
            data[static_cast<size_t>(i)] = b.getSample(0, from + i) * w;
        }
        fft.performFrequencyOnlyForwardTransform(data.data());
        auto pw = [&](int k) { double s = 0; for (int d = -2; d <= 2; ++d) { const double v = data[static_cast<size_t>(k + d)]; s += v * v; } return s; };
        const double fund = pw(bin);
        std::vector<bool> harmonic(static_cast<size_t>(N / 2 + 1), false);
        for (int h = 1; h * bin < N / 2 - 3; ++h)
            for (int d = -3; d <= 3; ++d) harmonic[static_cast<size_t>(h * bin + d)] = true;
        double alias = 0;
        for (int k = 8; k < (maxBin > 0 ? std::min(maxBin, N / 2) : N / 2); ++k)
            if (! harmonic[static_cast<size_t>(k)]) alias += static_cast<double>(data[static_cast<size_t>(k)]) * data[static_cast<size_t>(k)];
        auto db = [&](double v) { return static_cast<float>(10.0 * std::log10(v / fund + 1e-30)); };
        return { db(pw(2 * bin)), db(pw(3 * bin)), db(alias) };
    }

    juce::AudioBuffer<float> musicLike(double sr, int n, float amp)
    {
        juce::AudioBuffer<float> b(2, n);
        std::mt19937 rng(11);
        std::uniform_real_distribution<float> d(-1.0f, 1.0f);
        const double beat = 0.5 * sr;
        // Bruit filtré (passe-bas ~7 kHz, 2 pôles) : la musique réelle a peu d'énergie près de Nyquist.
        const float lp = static_cast<float>(1.0 - std::exp(-2.0 * juce::MathConstants<double>::pi * 7000.0 / sr));
        float z1 = 0.0f, z2 = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const double t = i / sr;
            const double tb = std::fmod(static_cast<double>(i), beat) / sr;
            const double kick = std::sin(2.0 * juce::MathConstants<double>::pi * (50.0 + 120.0 * std::exp(-tb * 30.0)) * tb) * std::exp(-tb * 6.0);
            const double chord = 0.3 * (std::sin(2 * juce::MathConstants<double>::pi * 220.0 * t) + std::sin(2 * juce::MathConstants<double>::pi * 277.2 * t)
                                        + std::sin(2 * juce::MathConstants<double>::pi * 329.6 * t));
            z1 += lp * (d(rng) - z1);
            z2 += lp * (z1 - z2);
            const float nz = 0.35f * z2;
            b.setSample(0, i, amp * static_cast<float>(0.7 * kick + 0.3 * chord) + amp * nz);
            b.setSample(1, i, amp * static_cast<float>(0.7 * kick + 0.25 * chord) - amp * nz);
        }
        return b;
    }

    int findImpulse(const juce::AudioBuffer<float>& b)
    {
        int best = -1; float mx = 0.0f;
        for (int i = 0; i < b.getNumSamples(); ++i)
            if (std::abs(b.getSample(0, i)) > mx) { mx = std::abs(b.getSample(0, i)); best = i; }
        return best;
    }
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    BigMasterAudioProcessor::loadUserDefaultOnCreate = false;
    std::cout << "Big Master - tests\n";

    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        std::cout << "\n== " << sr << " Hz ==\n";

        // 1. Gain unitaire : tout à zéro, latence nulle -> sortie identique à l'entrée
        {
            auto p = makeProc(sr, 128);
            setAllNeutral(*p);
            p->prepareToPlay(sr, 128);   // comme un hôte qui recharge une session
            // −12 dBFS de bruit blanc : sous le genou du clipper, même entre les échantillons.
            const auto in = noise(static_cast<int>(sr), 0.25f);
            const auto out = run(*p, in, 128);
            check(p->getLatencySamples() == 0, "latence declaree = 0 par defaut");
            check(maxDiff(in, out, 0) < 1.0e-5f, "gain unitaire a zero (ecart max " + juce::String(maxDiff(in, out, 0), 8) + ")");
        }

        // 2. Latence déclarée = latence réelle (HQ, Clean, les deux)
        for (int mode = 1; mode <= 3; ++mode)
        {
            auto p = makeProc(sr, 256);
            setAllNeutral(*p);
            if (mode & 1) setP(*p, BMParamIDs::spectralHQ, 1.0f);
            if (mode & 2) setP(*p, BMParamIDs::limClean, 1.0f);
            p->prepareToPlay(sr, 256);   // filtres d'entrée coupés dès le départ (pas de fondu en cours)
            juce::AudioBuffer<float> imp(2, 4096);
            imp.clear();
            imp.setSample(0, 100, 0.5f);
            imp.setSample(1, 100, 0.5f);
            const auto out = run(*p, imp, 256);
            const int measured = findImpulse(out) - 100;
            const juce::String name = mode == 1 ? "HQ" : mode == 2 ? "Clean" : "HQ+Clean";
            check(measured == p->getLatencySamples(),
                  "latence " + name + " : declaree " + juce::String(p->getLatencySamples()) + ", mesuree " + juce::String(measured));
        }

        // 3. Bypass : le gain Input reste appliqué, aligné sur la latence
        {
            auto p = makeProc(sr, 512);
            setAllNeutral(*p);
            setP(*p, BMParamIDs::inputGain, 6.0f);
            setP(*p, BMParamIDs::bypass, 1.0f);
            setP(*p, BMParamIDs::limClean, 1.0f);
            p->prepareToPlay(sr, 512);  // repart des valeurs cibles (pas de rampe)
            const auto in = noise(static_cast<int>(sr / 2), 0.1f, 7);
            const auto out = run(*p, in, 512);
            check(maxDiff(in, out, p->getLatencySamples(), bm::dbToGain(6.0f)) < 1.0e-5f,
                  "bypass = entree x gain Input, retardee de la latence");
        }

        // 4. Aucun NaN / Inf, même avec des valeurs extrêmes et des blocs irréguliers
        {
            auto p = makeProc(sr, 512);
            setP(*p, BMParamIDs::inputGain, 12.0f);
            setP(*p, BMParamIDs::width, 100.0f);
            setP(*p, BMParamIDs::bass, 9.0f);
            setP(*p, BMParamIDs::air, 9.0f);
            setP(*p, BMParamIDs::highCut, 0.0f);
            auto in = noise(20000, 30.0f, 3);
            for (int i = 0; i < 2000; ++i) { in.setSample(0, i, 0.0f); in.setSample(1, i, 0.0f); }
            juce::MidiBuffer midi;
            bool finite = true;
            int pos = 0;
            for (int n : { 1, 7, 512, 1024, 3, 2048, 999 })
            {
                n = std::min(n, in.getNumSamples() - pos);
                juce::AudioBuffer<float> view(in.getArrayOfWritePointers(), 2, pos, n);
                p->processBlock(view, midi);
                pos += n;
            }
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < pos; ++i) finite = finite && std::isfinite(in.getSample(ch, i));
            check(finite, "aucun NaN/Inf (blocs irreguliers, signal enorme)");
        }
    }

    // 5. CLIP et LIMITER : plafonds respectés, même poussés à fond
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        std::cout << "\n== Plafonds " << sr << " Hz ==\n";
        const auto in = musicLike(sr, static_cast<int>(sr * 4), 1.0f);
        const int skip = static_cast<int>(sr * 0.5);   // on ignore la mise en route

        {   // CLIP seul, +12 dB : plafond −0,1 dBFS
            auto p = makeProc(sr, 256);
            setAllNeutral(*p);
            setP(*p, BMParamIDs::limOn, 0.0f);
            setP(*p, BMParamIDs::clipGain, 12.0f);
            p->prepareToPlay(sr, 256);
            const auto out = run(*p, in, 256);
            const float pk = bm::gainToDb(peakOf(out, skip));
            check(pk <= -0.1f + 0.001f, "CLIP +12 dB : crete " + juce::String(pk, 3) + " dBFS (plafond -0,1)");
        }
        for (int mode = 0; mode < 4; ++mode)
        {
            const bool clean = (mode & 1) != 0, tp = (mode & 2) != 0;
            auto p = makeProc(sr, 256);
            setAllNeutral(*p);
            setP(*p, BMParamIDs::clipOn, 0.0f);
            setP(*p, BMParamIDs::limGain, 12.0f);
            setP(*p, BMParamIDs::limClean, clean ? 1.0f : 0.0f);
            setP(*p, BMParamIDs::limTP, tp ? 1.0f : 0.0f);
            p->prepareToPlay(sr, 256);
            const auto out = run(*p, in, 256);
            const juce::String name = juce::String("LIMITER ") + (clean ? "Clean" : "Type 1") + (tp ? " + TP" : "") + " +12 dB : ";
            if (tp)
            {
                const float tpk = bm::gainToDb(truePeakOf(out, skip));
                check(tpk <= -1.0f + 0.1f, name + "true peak " + juce::String(tpk, 2) + " dBTP (plafond -1,0, tolerance 0,1)");
            }
            else
            {
                const float pk = bm::gainToDb(peakOf(out, skip));
                check(pk <= -0.3f + 0.001f, name + "crete " + juce::String(pk, 3) + " dBFS (plafond -0,3)");
            }
        }
    }

    // 6. ANALOG : volume constant, harmoniques paires, repliement, variantes
    {
        std::cout << "\n== ANALOG ==\n";
        const char* models[] = { "WARM", "BASS", "PUNCH", "ADAPT" };
        for (int model = 0; model < 4; ++model)
            for (int osIdx = 0; osIdx < 2; ++osIdx)
            {
                const double sr = 48000.0;
                auto p = makeProc(sr, 128);
                setAllNeutral(*p);
                setP(*p, BMParamIDs::clipOn, 0.0f);
                setP(*p, BMParamIDs::limOn, 0.0f);
                setP(*p, BMParamIDs::color, 100.0f);
                setP(*p, BMParamIDs::analogModel, static_cast<float>(model));
                setP(*p, BMParamIDs::analogOS, static_cast<float>(osIdx));
                p->prepareToPlay(sr, 128);
                const juce::String tag = juce::String(models[model]) + (osIdx ? " x4" : " x2") + " Color 100 : ";

                // Niveau : musique synthétique à -6 dBFS de crête, sortie comparée à l'entrée (RMS)
                const auto m = musicLike(sr, static_cast<int>(sr * 6), 0.5f);
                const auto mo = run(*p, m, 128);
                const int from = static_cast<int>(sr * 3);
                auto rms = [&](const juce::AudioBuffer<float>& b) { double s = 0; for (int i = from; i < b.getNumSamples(); ++i) s += b.getSample(0, i) * b.getSample(0, i); return std::sqrt(s / (b.getNumSamples() - from)); };
                const float lvl = bm::gainToDb(static_cast<float>(rms(mo) / rms(m)));
                check(std::abs(lvl) < 0.5f, tag + "volume " + juce::String(lvl, 2) + " dB (tolerance 0,5)");

                // Sinus 100 Hz puis 9 kHz à -6 dBFS : harmoniques et repliement
                for (double f0 : { 100.0, 9000.0 })
                {
                    const int N = 1 << 15;
                    const int bin = juce::roundToInt(f0 * N / sr);
                    const double f = bin * sr / N;
                    juce::AudioBuffer<float> s(2, static_cast<int>(sr * 2) + N);
                    for (int i = 0; i < s.getNumSamples(); ++i)
                        for (int ch = 0; ch < 2; ++ch)
                            s.setSample(ch, i, 0.5f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * f * i / sr)));
                    p->prepareToPlay(sr, 128);
                    const auto so = run(*p, s, 128);
                    const auto rep = analyseTone(so, static_cast<int>(sr * 2), bin);
                    if (f0 < 1000.0)
                        check(model == 1 || rep.h2Db > rep.h3Db,
                              tag + "100 Hz : H2 " + juce::String(rep.h2Db, 1) + " dB, H3 " + juce::String(rep.h3Db, 1) + " dB");
                    else
                        check(rep.aliasDb < -60.0f, tag + "9 kHz : repliement " + juce::String(rep.aliasDb, 1) + " dB (< -60)");
                }
            }
    }

    // 6 ter. Suréchantillonnage adapté à la fréquence (≈ 192 kHz interne) : le repliement reste aussi bas qu'à 48 kHz
    {
        std::cout << "\n== Repliement selon la frequence ==\n";
        auto aliasAt = [](double sr, bool clipTest) -> float
        {
            auto p = makeProc(sr, 256);
            setAllNeutral(*p);
            if (clipTest) { setP(*p, BMParamIDs::limOn, 0.0f); setP(*p, BMParamIDs::clipGain, 6.0f); }
            else { setP(*p, BMParamIDs::clipOn, 0.0f); setP(*p, BMParamIDs::limOn, 0.0f); setP(*p, BMParamIDs::color, 100.0f); }
            p->prepareToPlay(sr, 256);
            const int N = 1 << 15;
            const int bin = juce::roundToInt(9000.0 * N / sr);
            const double f = bin * sr / N;
            juce::AudioBuffer<float> sig(2, static_cast<int>(sr * 2) + N);
            for (int i = 0; i < sig.getNumSamples(); ++i)
                for (int ch = 0; ch < 2; ++ch)
                    sig.setSample(ch, i, 0.5f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * f * i / sr)));
            const auto out = run(*p, sig, 256);
            return analyseTone(out, static_cast<int>(sr * 2), bin, juce::roundToInt(20000.0 * N / sr)).aliasDb;   // bande audible
        };
        for (bool clipTest : { false, true })
        {
            const float a48 = aliasAt(48000.0, clipTest), a96 = aliasAt(96000.0, clipTest), a192 = aliasAt(192000.0, clipTest);
            check(a96 < -60.0f && a192 < -60.0f && a96 <= a48 + 6.0f && a192 <= a48 + 6.0f,
                  juce::String(clipTest ? "CLIP +6 dB" : "ANALOG Color 100") + ", 9 kHz : repliement audible (< 20 kHz) 48 kHz " + juce::String(a48, 1)
                  + " dB, 96 kHz " + juce::String(a96, 1) + " dB, 192 kHz " + juce::String(a192, 1) + " dB");
        }
    }

    // 6 bis. ADAPT : l'adaptation suit le style du morceau
    {
        std::cout << "\n== ANALOG ADAPT : adaptation ==\n";
        const double sr = 48000.0;
        const int n = static_cast<int>(sr * 10);
        const double twoPi = 2.0 * juce::MathConstants<double>::pi;
        std::mt19937 rng(5);
        std::uniform_real_distribution<float> d(-1.0f, 1.0f);

        // « Trap » : 808 à 45 Hz qui tient, charleys serrés, caisse claire.
        juce::AudioBuffer<float> trap(2, n);
        for (int i = 0; i < n; ++i)
        {
            const double t = i / sr;
            const double t808 = std::fmod(t, 1.0), tHat = std::fmod(t, 0.125), tSn = std::fmod(t + 0.5, 1.0);
            const double s808 = 0.6 * std::sin(twoPi * 45.0 * t808 + 4.0 * std::exp(-t808 * 40.0)) * std::exp(-t808 * 1.2);
            const float nz = d(rng);
            const double hat = 0.25 * nz * std::exp(-tHat * 300.0);
            const double sn  = 0.35 * nz * std::exp(-tSn * 25.0);
            const float v = static_cast<float>(s808 + hat + sn);
            trap.setSample(0, i, v); trap.setSample(1, i, v);
        }
        // « Acoustique / nappe » : accords tenus, peu de grave, pas de transitoires.
        juce::AudioBuffer<float> pad(2, n);
        for (int i = 0; i < n; ++i)
        {
            const double t = i / sr;
            const double v = 0.15 * (std::sin(twoPi * 220.0 * t) + std::sin(twoPi * 277.2 * t + 1.0)
                                    + std::sin(twoPi * 329.6 * t + 2.0) + std::sin(twoPi * 440.0 * t + 0.5))
                           + 0.05 * std::sin(twoPi * 110.0 * t);
            pad.setSample(0, i, static_cast<float>(v)); pad.setSample(1, i, static_cast<float>(v * 0.98));
        }

        auto runModule = [&](juce::AudioBuffer<float> b, float& emph, float& bias, float& lvlDb, float& punch)
        {
            bm::AnalogModule m;
            m.prepare(sr, 128, true, 60.0f);
            const juce::AudioBuffer<float> in(b);
            for (int start = 0; start < n; start += 128)
                m.process(b.getWritePointer(0) + start, b.getWritePointer(1) + start, std::min(128, n - start), true, 60.0f, 0, bm::AnalogModule::circuit);
            emph = m.getEmphasisDb(); bias = m.getBiasAmount(); punch = m.getPunchValue();
            double si = 0, so = 0; bool finite = true;
            for (int i = n / 2; i < n; ++i) { si += in.getSample(0, i) * in.getSample(0, i); so += b.getSample(0, i) * b.getSample(0, i); finite = finite && std::isfinite(b.getSample(0, i)); }
            lvlDb = finite ? bm::gainToDb(static_cast<float>(std::sqrt(so / si))) : 99.0f;
        };
        float eT, bT, lT, pT, eP, bP, lP, pP;
        runModule(trap, eT, bT, lT, pT);
        runModule(pad, eP, bP, lP, pP);
        std::cout << "  punch trap " << pT << ", nappe " << pP << "\n";
        std::cout << "  trap : accent grave " << eT << " dB, polarisation " << bT << ", volume " << lT << " dB\n";
        std::cout << "  nappe: accent grave " << eP << " dB, polarisation " << bP << ", volume " << lP << " dB\n";
        check(eT + 2.0f < eP, "trap : moins d'accent grave que la nappe (mix deja charge en grave)");
        check(bT > bP + 0.2f, "trap : polarisation dynamique plus marquee (son percussif)");
        check(std::abs(lT) < 0.5f && std::abs(lP) < 0.5f, "volume constant sur les deux styles (Color 60)");
    }

    // 6 ter. COMP : Glue (volume stable, dynamique resserrée) et Detail (remontée des passages calmes)
    {
        std::cout << "\n== COMP ==\n";
        const double sr = 48000.0;
        auto setup = [&](float glueV, float detailV)
        {
            auto p = makeProc(sr, 128);
            setAllNeutral(*p);
            setP(*p, BMParamIDs::clipOn, 0.0f);
            setP(*p, BMParamIDs::limOn, 0.0f);
            setP(*p, BMParamIDs::glue, glueV);
            setP(*p, BMParamIDs::detail, detailV);
            p->prepareToPlay(sr, 128);
            return p;
        };
        auto rmsDb = [](const juce::AudioBuffer<float>& b, int from, int to)
        {
            double s = 0; for (int i = from; i < to; ++i) s += b.getSample(0, i) * b.getSample(0, i);
            return bm::gainToDb(static_cast<float>(std::sqrt(s / (to - from))));
        };
        auto peakDb = [](const juce::AudioBuffer<float>& b, int from, int to)
        {
            float m = 0; for (int i = from; i < to; ++i) m = std::max(m, std::abs(b.getSample(0, i)));
            return bm::gainToDb(m);
        };

        const auto m = musicLike(sr, static_cast<int>(sr * 10), 0.5f);
        const int from = static_cast<int>(sr * 5), to = m.getNumSamples();
        const float crestIn = peakDb(m, from, to) - rmsDb(m, from, to);
        for (float g : { 50.0f, 100.0f })
        {
            auto p = setup(g, 0.0f);
            // Deux moitiés : les vumètres ne comptent que le régime établi.
            juce::AudioBuffer<float> o(m);
            {
                juce::MidiBuffer midi;
                for (int st = 0; st < o.getNumSamples(); st += 128)
                {
                    if (st == from - from % 128) for (auto& x : p->getTelemetry().glueGrDb) x.store(0.0f);
                    juce::AudioBuffer<float> view(o.getArrayOfWritePointers(), 2, st, std::min(128, o.getNumSamples() - st));
                    p->processBlock(view, midi);
                }
            }
            bool finite = true;
            for (int i = 0; i < o.getNumSamples(); ++i) finite = finite && std::isfinite(o.getSample(0, i));
            const float lvl = rmsDb(o, from, to) - rmsDb(m, from, to);
            const float crestOut = peakDb(o, from, to) - rmsDb(o, from, to);
            check(finite && std::abs(lvl) < 1.0f, "Glue " + juce::String(g, 0) + " % : volume " + juce::String(lvl, 2) + " dB (tolerance 1)");
            float grMax = 0.0f;
            for (auto& x : p->getTelemetry().glueGrDb) grMax = std::max(grMax, x.load());
            std::cout << "         (crete/RMS " << crestIn << " -> " << crestOut << " dB : attaques preservees, reduction max " << grMax << " dB)\n";
            check(crestOut > crestIn - 0.5f, "Glue " + juce::String(g, 0) + " % : attaques preservees (crete/RMS " + juce::String(crestOut, 2) + " dB)");

            // « Colle » : sections alternées 0 / -6 dB toutes les 2 s → l'écart doit se réduire.
            juce::AudioBuffer<float> alt = musicLike(sr, static_cast<int>(sr * 20), 0.5f);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < alt.getNumSamples(); ++i)
                    if ((i / static_cast<int>(sr * 2)) % 2 == 1) alt.setSample(ch, i, alt.getSample(ch, i) * 0.5f);
            auto p2 = setup(g, 0.0f);
            const auto ao = run(*p2, alt, 128);
            double gap = 0; int count = 0;
            for (int sec = 4; sec + 4 <= 20; sec += 4)
            {
                const int a0 = static_cast<int>(sr * sec), a1 = static_cast<int>(sr * (sec + 2)), a2 = static_cast<int>(sr * (sec + 4));
                gap += (rmsDb(ao, a0 + 4800, a1) - rmsDb(ao, a1 + 4800, a2)) - (rmsDb(alt, a0 + 4800, a1) - rmsDb(alt, a1 + 4800, a2));
                ++count;
            }
            gap /= count;
            check(gap < -0.4f, "Glue " + juce::String(g, 0) + " % : ecart fort/faible reduit de " + juce::String(-gap, 2) + " dB (son plus soude)");
        }

        // Detail : 5 s fort puis 7 s calme (-18 dB) ; le calme doit remonter, le fort ne pas bouger.
        {
            const int nLoud = static_cast<int>(sr * 5), n = static_cast<int>(sr * 12);
            auto in = musicLike(sr, n, 0.5f);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = nLoud; i < n; ++i) in.setSample(ch, i, in.getSample(ch, i) * bm::dbToGain(-18.0f));
            auto p = setup(0.0f, 100.0f);
            const auto o = run(*p, in, 128);
            const float loud = rmsDb(o, static_cast<int>(sr * 3), nLoud) - rmsDb(in, static_cast<int>(sr * 3), nLoud);
            const float quiet = rmsDb(o, static_cast<int>(sr * 9), n) - rmsDb(in, static_cast<int>(sr * 9), n);
            const float pkQuiet = peakDb(o, static_cast<int>(sr * 9), n), pkLoud = peakDb(o, static_cast<int>(sr * 3), nLoud);
            check(std::abs(loud) < 0.5f, "Detail 100 % : passage fort inchange (" + juce::String(loud, 2) + " dB)");
            check(quiet > 3.0f && quiet < 6.5f, "Detail 100 % : passage calme remonte de " + juce::String(quiet, 2) + " dB (attendu 3 a 6)");
            check(pkQuiet < pkLoud, "Detail 100 % : les cretes du calme restent sous celles du fort");
        }
        // Detail ne remonte pas un quasi-silence (-70 dBFS)
        {
            auto in = noise(static_cast<int>(sr * 4), bm::dbToGain(-70.0f));
            auto p = setup(0.0f, 100.0f);
            const auto o = run(*p, in, 128);
            const float d = rmsDb(o, static_cast<int>(sr * 2), in.getNumSamples()) - rmsDb(in, static_cast<int>(sr * 2), in.getNumSamples());
            check(std::abs(d) < 0.1f, "Detail 100 % : bruit de fond a -70 dBFS non remonte (" + juce::String(d, 2) + " dB)");
        }
    }

    // 6 quater. SPECTRAL : résonance réduite, spectre équilibré peu touché, LL ≈ HQ
    {
        std::cout << "\n== SPECTRAL ==\n";
        const double sr = 48000.0;
        const int n = static_cast<int>(sr * 6);
        const double twoPi = 2.0 * juce::MathConstants<double>::pi;
        // Bruit rose (filtre de Paul Kellet) + résonance à 1 kHz
        auto pinkPlusTone = [&](float toneAmp)
        {
            juce::AudioBuffer<float> b(2, n);
            std::mt19937 rng(3);
            std::uniform_real_distribution<float> d(-1.0f, 1.0f);
            float b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
            for (int i = 0; i < n; ++i)
            {
                const float w = d(rng);
                b0 = 0.99886f * b0 + w * 0.0555179f; b1 = 0.99332f * b1 + w * 0.0750759f;
                b2 = 0.96900f * b2 + w * 0.1538520f; b3 = 0.86650f * b3 + w * 0.3104856f;
                b4 = 0.55000f * b4 + w * 0.5329522f; b5 = -0.7616f * b5 - w * 0.0168980f;
                const float pink = (b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362f) * 0.05f;
                b6 = w * 0.115926f;
                const float v = pink + toneAmp * static_cast<float>(std::sin(twoPi * 1000.0 * i / sr));
                b.setSample(0, i, v); b.setSample(1, i, v);
            }
            return b;
        };
        auto toneDb = [&](const juce::AudioBuffer<float>& b)
        {
            std::complex<double> acc = 0; const int from = n - static_cast<int>(sr * 2);
            for (int i = from; i < n; ++i) acc += static_cast<double>(b.getSample(0, i)) * std::polar(1.0, -twoPi * 1000.0 * i / sr);
            return bm::gainToDb(static_cast<float>(2.0 * std::abs(acc) / (n - from)));
        };
        auto rmsDb = [&](const juce::AudioBuffer<float>& b)
        {
            double s = 0; const int from = n - static_cast<int>(sr * 2);
            for (int i = from; i < n; ++i) s += b.getSample(0, i) * b.getSample(0, i);
            return bm::gainToDb(static_cast<float>(std::sqrt(s / (n - from))));
        };
        auto setup = [&](bool hq)
        {
            auto p = makeProc(sr, 128);
            setAllNeutral(*p);
            setP(*p, BMParamIDs::clipOn, 0.0f);
            setP(*p, BMParamIDs::limOn, 0.0f);
            setP(*p, BMParamIDs::spectralAmt, 100.0f);
            setP(*p, BMParamIDs::spectralHQ, hq ? 1.0f : 0.0f);
            p->prepareToPlay(sr, 128);
            return p;
        };

        const auto in = pinkPlusTone(0.12f);
        float cut[2] = { 0, 0 };
        for (int hq = 0; hq < 2; ++hq)
        {
            auto p = setup(hq == 1);
            const auto o = run(*p, in, 128);
            bool finite = true;
            for (int i = 0; i < n; ++i) finite = finite && std::isfinite(o.getSample(0, i));
            cut[hq] = toneDb(o) - toneDb(in);
            const juce::String tag = hq ? "HQ" : "LL";
            check(finite && cut[hq] < -2.0f, tag + " Amount 100 : resonance 1 kHz reduite de " + juce::String(-cut[hq], 2) + " dB (> 2)");
            const auto po = run(*setup(hq == 1), pinkPlusTone(0.0f), 128);
            const float broad = rmsDb(po) - rmsDb(pinkPlusTone(0.0f));
            check(std::abs(broad) < 1.0f, tag + " Amount 100 : bruit rose (equilibre) quasi intact (" + juce::String(broad, 2) + " dB)");
        }
        check(std::abs(cut[0] - cut[1]) < 0.75f, "LL et HQ font la meme correction (ecart " + juce::String(std::abs(cut[0] - cut[1]), 2) + " dB)");
    }

    // 6d. Filtres d'entrée, STEREO, EQ
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        std::cout << "\n== Filtres / STEREO / EQ " << sr << " Hz ==\n";
        const double twoPi = 2.0 * juce::MathConstants<double>::pi;
        const int n = static_cast<int>(sr * 3);
        const int from = n - static_cast<int>(sr);
        // Signal : somme de sinus, chacun en Mid (L = R) ou en Side (L = −R).
        struct Tone { double hz; float amp; bool side; };
        auto make = [&](std::initializer_list<Tone> tones)
        {
            juce::AudioBuffer<float> b(2, n);
            b.clear();
            for (const auto& t : tones)
                for (int i = 0; i < n; ++i)
                {
                    const float v = t.amp * static_cast<float>(std::sin(twoPi * t.hz * i / sr));
                    b.addSample(0, i, v);
                    b.addSample(1, i, t.side ? -v : v);
                }
            return b;
        };
        // Amplitude d'une fréquence dans le Mid ou le Side (démodulation sur la dernière seconde).
        auto amp = [&](const juce::AudioBuffer<float>& b, double hz, bool side)
        {
            std::complex<double> acc = 0;
            for (int i = from; i < n; ++i)
            {
                const double v = 0.5 * (b.getSample(0, i) + (side ? -1.0 : 1.0) * b.getSample(1, i));
                acc += v * std::polar(1.0, -twoPi * hz * i / sr);
            }
            return 2.0 * std::abs(acc) / (n - from);
        };
        auto gainDb = [&](const juce::AudioBuffer<float>& in, const juce::AudioBuffer<float>& out, double hz, bool side)
        {
            return static_cast<float>(20.0 * std::log10(std::max(1e-12, amp(out, hz, side)) / amp(in, hz, side)));
        };
        auto proc = [&](std::initializer_list<std::pair<const char*, float>> settings)
        {
            auto p = makeProc(sr, 128);
            setAllNeutral(*p);
            setP(*p, BMParamIDs::clipOn, 0.0f);
            setP(*p, BMParamIDs::limOn, 0.0f);
            for (const auto& kv : settings) setP(*p, kv.first, kv.second);
            p->prepareToPlay(sr, 128);
            return p;
        };
        auto fmt = [](float v) { return juce::String(v, 2); };

        // Filtres d'entrée
        {
            const auto in = make({ { 27.0, 0.2f, false }, { 1000.0, 0.2f, false } });
            const auto o = run(*proc({ { BMParamIDs::lowCut, 7.0f } }), in, 128);   // 54 Hz
            const float g27 = gainDb(in, o, 27.0, false), g1k = gainDb(in, o, 1000.0, false);
            check(g27 < -9.0f && std::abs(g1k) < 0.1f, "Low Cut 54 Hz : 27 Hz " + fmt(g27) + " dB, 1 kHz " + fmt(g1k) + " dB");
        }
        {
            const auto in = make({ { 15000.0, 0.2f, false }, { 1000.0, 0.2f, false } });
            const auto o = run(*proc({ { BMParamIDs::highCut, 0.0f } }), in, 128);  // 7,5 kHz
            const float g15 = gainDb(in, o, 15000.0, false), g1k = gainDb(in, o, 1000.0, false);
            check(g15 < -9.0f && std::abs(g1k) < 0.1f, "High Cut 7,5 kHz : 15 kHz " + fmt(g15) + " dB, 1 kHz " + fmt(g1k) + " dB");
        }
        {
            // Réglages par défaut 18 Hz / 28 kHz : quasi transparents dans le spectre utile
            const auto in = make({ { 100.0, 0.2f, false }, { 15000.0, 0.2f, false } });
            const auto o = run(*proc({ { BMParamIDs::lowCut, 2.0f }, { BMParamIDs::highCut, 5.0f } }), in, 128);
            const float g100 = gainDb(in, o, 100.0, false), g15 = gainDb(in, o, 15000.0, false);
            check(std::abs(g100) < 0.25f && std::abs(g15) < 0.6f, "filtres par defaut 18 Hz / 28 kHz : 100 Hz " + fmt(g100) + " dB, 15 kHz " + fmt(g15) + " dB");
        }

        // STEREO
        const auto st = make({ { 50.0, 0.15f, false }, { 1000.0, 0.15f, false }, { 60.0, 0.1f, true }, { 2000.0, 0.1f, true } });
        {
            const auto o = run(*proc({ { BMParamIDs::width, 0.0f } }), st, 128);
            const float s2k = gainDb(st, o, 2000.0, true), m1k = gainDb(st, o, 1000.0, false);
            check(s2k < -60.0f && std::abs(m1k) < 0.05f, "Width 0 % : mono (Side 2 kHz " + fmt(s2k) + " dB, Mid " + fmt(m1k) + " dB)");
        }
        {
            const auto o = run(*proc({ { BMParamIDs::width, 100.0f } }), st, 128);
            const float s2k = gainDb(st, o, 2000.0, true), s60 = gainDb(st, o, 60.0, true), m1k = gainDb(st, o, 1000.0, false);
            check(std::abs(s2k - 6.02f) < 0.3f && s60 > 2.0f && s60 < 4.8f && std::abs(m1k) < 0.05f,
                  "Width 100 % : Side 2 kHz +" + fmt(s2k) + " dB, Side 60 Hz +" + fmt(s60) + " dB (grave moins elargi), Mid " + fmt(m1k) + " dB");
        }
        {
            auto p = proc({ { BMParamIDs::lowMono, 1.0f } });
            const auto o = run(*p, st, 128);
            const float s60 = gainDb(st, o, 60.0, true), s2k = gainDb(st, o, 2000.0, true), m50 = gainDb(st, o, 50.0, false);
            check(s60 < -20.0f && std::abs(s2k) < 0.1f && std::abs(m50) < 0.05f,
                  "LM : Side 60 Hz " + fmt(s60) + " dB (mono), Side 2 kHz " + fmt(s2k) + " dB, Mid 50 Hz " + fmt(m50) + " dB");
        }
        {
            auto p = proc({});
            run(*p, make({ { 440.0, 0.2f, false } }), 128);
            const float cMono = p->getTelemetry().correlation.load();
            const float wMono = p->getTelemetry().stereoWidth.load();
            auto q = proc({});
            run(*q, make({ { 440.0, 0.2f, true } }), 128);
            const float cInv = q->getTelemetry().correlation.load();
            check(cMono > 0.99f && wMono < 0.01f && cInv < -0.99f,
                  "correlation : mono " + fmt(cMono) + ", opposition " + fmt(cInv) + " ; largeur mono " + fmt(wMono));
        }

        // EQ Bass
        const auto eqIn = make({ { 30.0, 0.05f, false }, { 300.0, 0.05f, false }, { 5000.0, 0.05f, false } });
        {
            const auto o = run(*proc({ { BMParamIDs::bass, 9.0f } }), eqIn, 128);
            const float g30 = gainDb(eqIn, o, 30.0, false), g300 = gainDb(eqIn, o, 300.0, false), g5k = gainDb(eqIn, o, 5000.0, false);
            check(g30 > 7.5f && g30 < 10.5f && g300 < -1.0f && std::abs(g5k) < 0.3f,
                  "Bass +9 : 30 Hz +" + fmt(g30) + " dB, creux 300 Hz " + fmt(g300) + " dB, 5 kHz " + fmt(g5k) + " dB");
        }
        {
            const auto o = run(*proc({ { BMParamIDs::bass, -9.0f } }), eqIn, 128);
            const float g30 = gainDb(eqIn, o, 30.0, false), g5k = gainDb(eqIn, o, 5000.0, false);
            check(g30 < -7.0f && g30 > -10.0f && std::abs(g5k) < 0.3f, "Bass -9 : 30 Hz " + fmt(g30) + " dB, 5 kHz " + fmt(g5k) + " dB");
        }

        // EQ Air
        const auto airIn = make({ { 1000.0, 0.05f, false }, { 16000.0, 0.03f, false } });
        float steadyBoost = 0.0f;
        {
            const auto o = run(*proc({ { BMParamIDs::air, 9.0f } }), airIn, 128);
            steadyBoost = gainDb(airIn, o, 16000.0, false);
            const float g1k = gainDb(airIn, o, 1000.0, false);
            check(steadyBoost > 9.0f && steadyBoost < 14.0f && g1k < 0.7f && g1k > -0.05f,   // Air 1,5 × (comparatif 2026-12-17)
                  "Air +9 : 16 kHz +" + fmt(steadyBoost) + " dB, 1 kHz +" + fmt(g1k) + " dB");
        }
        {
            const auto o = run(*proc({ { BMParamIDs::air, -9.0f } }), airIn, 128);
            const float g16 = gainDb(airIn, o, 16000.0, false), g1k = gainDb(airIn, o, 1000.0, false);
            check(g16 < -9.0f && g16 > -14.0f && std::abs(g1k) < 0.8f, "Air -9 : 16 kHz " + fmt(g16) + " dB, 1 kHz " + fmt(g1k) + " dB");
        }
        {
            // Rafales aiguës (« s ») 12 dB au-dessus du fond : la branche Air les remonte moins.
            juce::AudioBuffer<float> b(2, n);
            const int period = static_cast<int>(sr * 0.5), burst = static_cast<int>(sr * 0.05);
            for (int i = 0; i < n; ++i)
            {
                const float a = (i % period) < burst ? 0.12f : 0.03f;
                const float v = a * static_cast<float>(std::sin(twoPi * 16000.0 * i / sr));
                b.setSample(0, i, v); b.setSample(1, i, v);
            }
            const auto o = run(*proc({ { BMParamIDs::air, 9.0f } }), b, 128);
            double ei = 0, eo = 0;
            for (int i = from; i < n; ++i)
            {
                const int ph = i % period;
                if (ph > static_cast<int>(sr * 0.015) && ph < burst)
                {
                    ei += b.getSample(0, i) * b.getSample(0, i);
                    eo += o.getSample(0, i) * o.getSample(0, i);
                }
            }
            const float burstBoost = static_cast<float>(10.0 * std::log10(eo / ei));
            check(burstBoost < steadyBoost - 1.0f,
                  "Air +9 : rafale aigue remontee de " + fmt(burstBoost) + " dB contre " + fmt(steadyBoost) + " dB en continu (ne siffle pas)");
        }
    }

    // 6e. Mètres (BS.1770 / EBU R128) et Monitor
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        std::cout << "\n== Metres / Monitor " << sr << " Hz ==\n";
        const double twoPi = 2.0 * juce::MathConstants<double>::pi;
        auto sine = [&](double seconds, std::initializer_list<std::pair<double, float>> segs, double hz = 1000.0)
        {
            // segs : (durée en s, amplitude) répétés jusqu'à « seconds »
            const int n = static_cast<int>(sr * seconds);
            juce::AudioBuffer<float> b(2, n);
            int i = 0;
            while (i < n)
                for (const auto& sg : segs)
                    for (int k = 0; k < static_cast<int>(sg.first * sr) && i < n; ++k, ++i)
                    {
                        const float v = sg.second * static_cast<float>(std::sin(twoPi * hz * i / sr));
                        b.setSample(0, i, v); b.setSample(1, i, v);
                    }
            return b;
        };
        auto proc = [&]
        {
            auto p = makeProc(sr, 256);
            setAllNeutral(*p);
            setP(*p, BMParamIDs::clipOn, 0.0f);
            setP(*p, BMParamIDs::limOn, 0.0f);
            p->prepareToPlay(sr, 256);
            return p;
        };
        const float a20 = bm::dbToGain(-20.0f);

        {
            auto p = proc();
            run(*p, sine(10.0, { { 1.0, a20 } }), 256);
            const auto& t = p->getTelemetry();
            const float S = t.lufsShort.load(), I = t.lufsIntegrated.load();
            check(std::abs(S + 20.0f) < 0.1f && std::abs(I + 20.0f) < 0.1f,
                  "sinus 1 kHz -20 dBFS stereo : LUFS S " + juce::String(S, 2) + ", I " + juce::String(I, 2) + " (attendu -20,0)");
            const float pk = t.peakHoldDb.load(), psr = t.psr.load();
            check(std::abs(pk + 20.0f) < 0.05f && std::abs(psr - (pk - S)) < 0.01f,
                  "PEAK " + juce::String(pk, 2) + " dB, PSR " + juce::String(psr, 2));
            p->getTelemetry().resetIntegrated.store(true);
            run(*p, sine(1.0, { { 1.0, bm::dbToGain(-30.0f) } }), 256);
            const float I2 = p->getTelemetry().lufsIntegrated.load();
            check(std::abs(I2 + 30.0f) < 0.5f, "remise a zero du LUFS I (double-clic) : puis 1 s a -30 -> I " + juce::String(I2, 2));
        }
        {
            auto p = proc();
            run(*p, sine(20.0, { { 10.0, a20 }, { 10.0, 0.0f } }), 256);
            const float I = p->getTelemetry().lufsIntegrated.load();
            check(std::abs(I + 20.0f) < 0.1f, "porte -70 : 10 s a -20 + 10 s de silence -> I " + juce::String(I, 2));
        }
        if (sr == 48000.0)
        {
            // EBU Tech 3342 : alternance −20 / −30 LUFS → LRA = 10 LU
            auto p = proc();
            run(*p, sine(60.0, { { 20.0, a20 }, { 20.0, bm::dbToGain(-30.0f) } }), 256);
            const float lra = p->getTelemetry().lra.load();
            check(std::abs(lra - 10.0f) < 1.0f, "LRA alternance -20 / -30 : " + juce::String(lra, 2) + " LU (attendu 10 +/- 1)");
            check(p->getTelemetry().historyCount.load() >= 59, "historique LUFS : une valeur par seconde ("
                  + juce::String(p->getTelemetry().historyCount.load()) + " pour 60 s)");
        }
        {
            // Monitor : Mono → L = R ; Smartphone coupe le grave ; jamais appliqué en rendu hors ligne
            juce::AudioBuffer<float> st(2, static_cast<int>(sr * 2));
            for (int i = 0; i < st.getNumSamples(); ++i)
            {
                st.setSample(0, i, 0.2f * static_cast<float>(std::sin(twoPi * 100.0 * i / sr)));
                st.setSample(1, i, 0.2f * static_cast<float>(std::sin(twoPi * 1500.0 * i / sr)));
            }
            auto p = proc();
            setP(*p, BMParamIDs::monitor, 1.0f);   // Mono
            const auto o = run(*p, st, 256);
            float d = 0.0f;
            for (int i = static_cast<int>(sr * 0.1); i < o.getNumSamples(); ++i) d = std::max(d, std::abs(o.getSample(0, i) - o.getSample(1, i)));
            check(d < 1.0e-6f, "Monitor Mono : L = R");

            auto q = proc();
            setP(*q, BMParamIDs::monitor, 4.0f);   // Smartphone
            const auto o2 = run(*q, st, 256);
            auto rmsFrom = [&](const juce::AudioBuffer<float>& b, int ch)
            {
                double e = 0; const int from = static_cast<int>(sr);
                for (int i = from; i < b.getNumSamples(); ++i) e += b.getSample(ch, i) * b.getSample(ch, i);
                return 10.0 * std::log10(e / (b.getNumSamples() - from) + 1e-30);
            };
            // Mélange mono du téléphone : on compare l'énergie totale du grave (100 Hz seul à gauche)
            juce::AudioBuffer<float> low(st); for (int i = 0; i < low.getNumSamples(); ++i) low.setSample(1, i, 0.0f);
            auto q2 = proc(); setP(*q2, BMParamIDs::monitor, 4.0f);
            const auto o3 = run(*q2, low, 256);
            const double att = rmsFrom(o3, 0) - rmsFrom(low, 0);
            check(att < -20.0, "Monitor Smartphone : 100 Hz attenue de " + juce::String(-att, 1) + " dB");
            juce::ignoreUnused(o2);

            auto r = proc();
            setP(*r, BMParamIDs::monitor, 4.0f);
            r->setNonRealtime(true);
            const auto o4 = run(*r, st, 256);
            check(maxDiff(st, o4, 0) < 1.0e-5f, "Monitor jamais imprime en rendu hors ligne (export)");
        }
    }

    // 6f. Étape 8 : Undo/Redo, A/B, presets, état, Match, Auto Input
    {
        std::cout << "\n== Reglages (etape 8) ==\n";
        auto get = [](BigMasterAudioProcessor& p, const char* id) { return p.getAPVTS().getRawParameterValue(id)->load(); };
        auto settle = [](BMSession& s) { for (int i = 0; i < 12; ++i) s.tick(); };

        auto p = makeProc(48000.0, 256);
        auto& ses = p->getSession();
        setP(*p, BMParamIDs::glue, 40.0f); settle(ses);
        setP(*p, BMParamIDs::glue, 70.0f); settle(ses);
        ses.undo();
        const float afterUndo = get(*p, BMParamIDs::glue);
        ses.redo();
        const float afterRedo = get(*p, BMParamIDs::glue);
        ses.undo(); ses.undo();
        const float twice = get(*p, BMParamIDs::glue);
        check(std::abs(afterUndo - 40.0f) < 0.01f && std::abs(afterRedo - 70.0f) < 0.01f && std::abs(twice) < 0.01f,
              "Undo / Redo : 70 -> undo 40 -> redo 70 -> undo x2 = 0 (" + juce::String(afterUndo, 1) + " / " + juce::String(afterRedo, 1) + " / " + juce::String(twice, 1) + ")");
        setP(*p, BMParamIDs::bypass, 1.0f); settle(ses);
        check(ses.canRedo() && std::abs(get(*p, BMParamIDs::glue)) < 0.01f, "Bypass n'entre pas dans l'historique");
        setP(*p, BMParamIDs::bypass, 0.0f);

        setP(*p, BMParamIDs::color, 30.0f);
        ses.selectSlot(1);
        const float bFirst = get(*p, BMParamIDs::color);
        setP(*p, BMParamIDs::color, 80.0f);
        ses.selectSlot(0);
        const float aBack = get(*p, BMParamIDs::color);
        ses.selectSlot(1);
        const float bBack = get(*p, BMParamIDs::color);
        ses.selectSlot(0);
        ses.copyToOther();
        ses.selectSlot(1);
        const float bCopied = get(*p, BMParamIDs::color);
        check(std::abs(bFirst - 30.0f) < 0.01f && std::abs(aBack - 30.0f) < 0.01f && std::abs(bBack - 80.0f) < 0.01f && std::abs(bCopied - 30.0f) < 0.01f,
              "A/B : B copie A au depart, A et B gardent chacun leur reglage, A>B copie");

        // Presets d'usine : le gain d'entrée n'est pas touché ; « modifié » détecté
        setP(*p, BMParamIDs::inputGain, 3.0f);
        const auto& fac = ses.getFactoryPresets();
        int trap = -1;
        for (size_t i = 0; i < fac.size(); ++i) if (fac[i].name == "Trap fort") trap = static_cast<int>(i);
        ses.loadFactoryPreset(trap);
        const bool okPreset = std::abs(get(*p, BMParamIDs::glue) - 45.0f) < 0.01f && std::abs(get(*p, BMParamIDs::inputGain) - 3.0f) < 0.01f
                              && ! ses.isModified() && ses.getPresetName() == "Trap fort";
        setP(*p, BMParamIDs::air, 5.0f);
        check(okPreset && ses.isModified(), "preset d'usine charge (Input conserve), modification detectee");

        // Fichier preset (dossier temporaire, pas tes Documents)
        const auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("bm_test_preset.bmpreset");
        ses.savePresetTo(tmp, "Test");
        ses.loadFactoryPreset(0);
        const bool reset = std::abs(get(*p, BMParamIDs::air)) < 0.01f;
        ses.loadUserPreset(tmp);
        check(reset && std::abs(get(*p, BMParamIDs::air) - 5.0f) < 0.01f && std::abs(get(*p, BMParamIDs::glue) - 45.0f) < 0.01f,
              "preset utilisateur : enregistrement puis rechargement identiques");
        tmp.deleteFile();

        // Session DAW : A/B et nom du preset restaurés
        juce::MemoryBlock mb;
        p->getStateInformation(mb);
        auto q = makeProc(48000.0, 256);
        q->setStateInformation(mb.getData(), static_cast<int>(mb.getSize()));
        q->getSession().selectSlot(0);
        const float qa = get(*q, BMParamIDs::color);
        check(q->getSession().getPresetName() == "bm_test_preset" && std::abs(qa - 30.0f) < 0.01f,
              "session : preset et memoires A/B restaures (" + q->getSession().getPresetName() + ")");
    }
    {
        // Match : +6 dB de traitement → la sortie revient au niveau de l'entrée ; jamais à l'export
        const double sr = 48000.0;
        const auto in = noise(static_cast<int>(sr * 8), 0.05f, 5);
        auto rmsTail = [&](const juce::AudioBuffer<float>& b)
        {
            double e = 0; const int from = b.getNumSamples() - static_cast<int>(sr * 2);
            for (int i = from; i < b.getNumSamples(); ++i) e += b.getSample(0, i) * b.getSample(0, i);
            return 10.0 * std::log10(e / (b.getNumSamples() - from));
        };
        auto mk = [&](bool offline)
        {
            auto p = makeProc(sr, 256);
            setAllNeutral(*p);
            setP(*p, BMParamIDs::clipOn, 0.0f);
            setP(*p, BMParamIDs::limOn, 0.0f);
            setP(*p, BMParamIDs::compOut, 6.0f);
            setP(*p, BMParamIDs::match, 1.0f);
            p->setNonRealtime(offline);
            p->prepareToPlay(sr, 256);
            return p;
        };
        const double gOn = rmsTail(run(*mk(false), in, 256)) - rmsTail(in);
        const double gOff = rmsTail(run(*mk(true), in, 256)) - rmsTail(in);
        check(std::abs(gOn) < 0.5 && std::abs(gOff - 6.0) < 0.2,
              "Match : +6 dB de traitement ramene a " + juce::String(gOn, 2) + " dB ; a l'export reste +" + juce::String(gOff, 2) + " dB");
    }
    {
        // Match en direct : on tourne le Clip pendant la lecture (0 → +12 dB, puis → −12 dB).
        // Le volume doit revenir au niveau du sec en moins d'1 s.
        const double sr = 48000.0;
        const int n = static_cast<int>(sr * 14);
        const auto in = musicLike(sr, n, 0.3f);
        auto p = makeProc(sr, 256);
        setAllNeutral(*p);
        setP(*p, BMParamIDs::limOn, 0.0f);
        setP(*p, BMParamIDs::match, 1.0f);
        p->prepareToPlay(sr, 256);
        juce::AudioBuffer<float> out(in);
        juce::MidiBuffer midi;
        for (int start = 0; start < n; start += 256)
        {
            if (start == static_cast<int>(sr * 5) / 256 * 256) setP(*p, BMParamIDs::clipGain, 12.0f);
            if (start == static_cast<int>(sr * 10) / 256 * 256) setP(*p, BMParamIDs::clipGain, -12.0f);
            juce::AudioBuffer<float> view(out.getArrayOfWritePointers(), 2, start, std::min(256, n - start));
            p->processBlock(view, midi);
        }
        // Écart de niveau sortie / entrée sur 0,5 s commençant t secondes après chaque changement
        auto diffAt = [&](double t0)
        {
            double eo = 0, ei = 0;
            const int a = static_cast<int>(sr * t0), b = a + static_cast<int>(sr * 0.5);
            for (int i = a; i < b; ++i)
                for (int ch = 0; ch < 2; ++ch) { eo += out.getSample(ch, i) * out.getSample(ch, i); ei += in.getSample(ch, i) * in.getSample(ch, i); }
            return static_cast<float>(10.0 * std::log10(eo / ei));
        };
        const float up1 = diffAt(6.0), up3 = diffAt(8.0), dn1 = diffAt(11.0), dn3 = diffAt(13.0);
        check(std::abs(up1) < 1.0f && std::abs(up3) < 0.5f && std::abs(dn1) < 1.0f && std::abs(dn3) < 0.5f,
              "Match en direct : Clip +12 -> ecart " + juce::String(up1, 2) + " dB apres 1 s, " + juce::String(up3, 2)
              + " dB apres 3 s ; Clip -12 -> " + juce::String(dn1, 2) + " / " + juce::String(dn3, 2) + " dB");
    }
    {
        // Match + Bypass : en Bypass on entend le son d'origine intact ; au retour, le traité est
        // tout de suite au bon niveau (Match ne « désapprend » pas pendant le Bypass).
        const double sr = 48000.0;
        const int n = static_cast<int>(sr * 16);
        const auto in = musicLike(sr, n, 0.3f);
        auto p = makeProc(sr, 256);
        setAllNeutral(*p);
        setP(*p, BMParamIDs::clipGain, 10.0f);
        setP(*p, BMParamIDs::limGain, 6.0f);
        setP(*p, BMParamIDs::match, 1.0f);
        p->prepareToPlay(sr, 256);
        juce::AudioBuffer<float> out(in);
        juce::MidiBuffer midi;
        for (int start = 0; start < n; start += 256)
        {
            if (start == static_cast<int>(sr * 6) / 256 * 256)  setP(*p, BMParamIDs::bypass, 1.0f);
            if (start == static_cast<int>(sr * 11) / 256 * 256) setP(*p, BMParamIDs::bypass, 0.0f);
            juce::AudioBuffer<float> view(out.getArrayOfWritePointers(), 2, start, std::min(256, n - start));
            p->processBlock(view, midi);
        }
        float byDiff = 0.0f;
        for (int i = static_cast<int>(sr * 7); i < static_cast<int>(sr * 10); ++i)
            for (int ch = 0; ch < 2; ++ch) byDiff = std::max(byDiff, std::abs(out.getSample(ch, i) - in.getSample(ch, i)));
        double eo = 0, ei = 0;
        for (int i = static_cast<int>(sr * 11.3); i < static_cast<int>(sr * 12.3); ++i)
            for (int ch = 0; ch < 2; ++ch) { eo += out.getSample(ch, i) * out.getSample(ch, i); ei += in.getSample(ch, i) * in.getSample(ch, i); }
        const float back = static_cast<float>(10.0 * std::log10(eo / ei));
        check(byDiff < 1.0e-5f && std::abs(back) < 1.5f,
              "Match + Bypass : Bypass = son d'origine intact ; retour au traite a " + juce::String(back, 2) + " dB du sec (sans rattrapage de 3 s)");
    }
    {
        // Match stable sur un traitement dynamique (Glue + Detail 100 %) : pas de pompage
        const double sr = 48000.0;
        const int n = static_cast<int>(sr * 12);
        auto in = musicLike(sr, n, 0.3f);
        for (int i = 0; i < n; ++i)                       // sections fortes / calmes (2 s)
            if ((i / static_cast<int>(sr * 2)) % 2 == 1) { in.setSample(0, i, in.getSample(0, i) * 0.25f); in.setSample(1, i, in.getSample(1, i) * 0.25f); }
        auto p = makeProc(sr, 256);
        setAllNeutral(*p);
        setP(*p, BMParamIDs::glue, 100.0f);
        setP(*p, BMParamIDs::detail, 100.0f);
        setP(*p, BMParamIDs::match, 1.0f);
        p->prepareToPlay(sr, 256);
        juce::MidiBuffer midi;
        float lo = 100.0f, hi = -100.0f;
        for (int start = 0; start < n; start += 256)
        {
            juce::AudioBuffer<float> view(in.getArrayOfWritePointers(), 2, start, std::min(256, n - start));
            p->processBlock(view, midi);
            if (start > static_cast<int>(sr * 4))
            {
                const float g = p->getTelemetry().matchGainDb.load();
                lo = std::min(lo, g); hi = std::max(hi, g);
            }
        }
        check(hi - lo < 2.5f, "Match stable sur Glue/Detail 100 % (variation du gain " + juce::String(hi - lo, 2) + " dB)");
    }
    {
        // Auto Input : entrée à ≈ −25 LUFS → gain d'entrée réglé pour viser −11 LUFS
        const double sr = 48000.0;
        auto p = makeProc(sr, 256);
        setAllNeutral(*p);
        setP(*p, BMParamIDs::clipOn, 0.0f);
        setP(*p, BMParamIDs::limOn, 0.0f);
        p->prepareToPlay(sr, 256);
        auto in = noise(static_cast<int>(sr * 12), 0.08f, 9);
        p->startAutoInput();
        juce::MidiBuffer midi;
        int sinceTick = 0;
        for (int start = 0; start < in.getNumSamples(); start += 256)
        {
            juce::AudioBuffer<float> view(in.getArrayOfWritePointers(), 2, start, std::min(256, in.getNumSamples() - start));
            p->processBlock(view, midi);
            sinceTick += 256;
            if (sinceTick >= static_cast<int>(sr * 0.05)) { sinceTick = 0; p->runAutoInputStep(); }
        }
        const float S = p->getTelemetry().lufsShort.load();
        const float gIn = p->getAPVTS().getRawParameterValue(BMParamIDs::inputGain)->load();
        check(p->getAutoInputState() == BigMasterAudioProcessor::AutoInputState::idle && std::abs(S + 11.0f) < 0.6f,
              "Auto Input : gain regle a " + juce::String(gIn, 1) + " dB, sortie " + juce::String(S, 2) + " LUFS (cible -11)");
    }

    // 7. Sauvegarde / rechargement de l'état
    {
        std::cout << "\n== Etat ==\n";
        auto a = makeProc(48000.0, 256);
        setP(*a, BMParamIDs::inputGain, -3.5f);
        setP(*a, BMParamIDs::glue, 42.0f);
        setP(*a, BMParamIDs::limTP, 1.0f);
        juce::MemoryBlock mb;
        a->getStateInformation(mb);
        auto b = makeProc(48000.0, 256);
        b->setStateInformation(mb.getData(), static_cast<int>(mb.getSize()));
        auto get = [&](const char* id) { return b->getAPVTS().getRawParameterValue(id)->load(); };
        check(std::abs(get(BMParamIDs::inputGain) + 3.5f) < 0.01f && std::abs(get(BMParamIDs::glue) - 42.0f) < 0.01f
              && get(BMParamIDs::limTP) > 0.5f, "parametres restaures a l'identique");
    }


    // ===================================================================== Étape 9 : AUTO
    std::cout << "\nAUTO\n";
    {
        // Cible JSON : aller-retour
        auto t = bm::autom::Target::commercial();
        t.lufsShort = -10.5f;
        bm::autom::Target u;
        const bool ok = bm::autom::Target::fromJson(t.toJson(), u);
        check(ok && std::abs(u.lufsShort + 10.5f) < 1e-4f && std::abs(u.bandsDb[5] - t.bandsDb[5]) < 0.06f,
              "Cible AUTO : enregistrement JSON puis relecture identiques");
    }
    auto runAuto = [](BigMasterAudioProcessor& p, double& seconds)
    {
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        for (int k = 0; k < 6000; ++k)
        {
            p.runAutoStep();
            const auto st = p.getAutoState();
            if (st == BigMasterAudioProcessor::AutoState::done || st == BigMasterAudioProcessor::AutoState::failed) break;
            juce::Thread::sleep(20);
        }
        seconds = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
        return p.getAutoState();
    };
    auto renderThrough = [](BigMasterAudioProcessor& p, const juce::AudioBuffer<float>& in, double sr)
    {
        p.setNonRealtime(true);
        p.prepareToPlay(sr, 512);
        p.updateLatencyNow();
        juce::AudioBuffer<float> out(in);
        juce::MidiBuffer midi;
        for (int st = 0; st < out.getNumSamples(); st += 512)
        {
            juce::AudioBuffer<float> v(out.getArrayOfWritePointers(), 2, st, std::min(512, out.getNumSamples() - st));
            p.processBlock(v, midi);
        }
        return out;
    };
    for (float amp : { 0.08f, 0.5f })
    {
        // Extrait trop faible ou trop fort : AUTO règle l'entrée, la dynamique et le volume vers la cible
        const double sr = 48000.0;
        const auto cap = musicLike(sr, static_cast<int>(sr * 10), amp);
        auto p = makeProc(sr, 512);
        p->startAutoFromBuffer(cap, sr);
        double secs = 0.0;
        const auto st = runAuto(*p, secs);
        const bool done = st == BigMasterAudioProcessor::AutoState::done;
        const auto out = renderThrough(*p, musicLike(sr, static_cast<int>(sr * 13), amp), sr);
        const auto sig = bm::autom::analyse(out, sr, static_cast<int>(sr * 3));
        auto v = [&](const char* id) { return p->getAPVTS().getRawParameterValue(id)->load(); };
        check(done && std::abs(sig.lufsSMax + 9.0f) < 1.0f && sig.peakDb <= -0.05f,
              "AUTO (entree " + juce::String(amp > 0.1f ? "forte" : "faible") + ") en " + juce::String(secs, 1) + " s : "
              + juce::String(sig.lufsSMax, 1) + " LUFS S, crete " + juce::String(sig.peakDb, 2) + " dB, PSR "
              + juce::String(sig.peakDb - sig.lufsSMax, 1) + " | In " + juce::String(v(BMParamIDs::inputGain), 1)
              + " Spec " + juce::String(v(BMParamIDs::spectralAmt), 0) + " Glue " + juce::String(v(BMParamIDs::glue), 0)
              + " Det " + juce::String(v(BMParamIDs::detail), 0) + " Width " + juce::String(v(BMParamIDs::width), 0)
              + " Bass " + juce::String(v(BMParamIDs::bass), 1) + " Air " + juce::String(v(BMParamIDs::air), 1)
              + " Clip " + juce::String(v(BMParamIDs::clipGain), 1) + " Lim " + juce::String(v(BMParamIDs::limGain), 1)
              + " (" + p->getAutoMessage() + ")");
        if (amp < 0.1f)
        {
            // Écran AUTO : Avant / Après bascule les réglages, « Annuler l'AUTO » revient à l'état d'origine
            const float glueAfter = v(BMParamIDs::glue), inAfter = v(BMParamIDs::inputGain);
            p->setAutoCompareBefore(true);
            const bool beforeOk = std::abs(v(BMParamIDs::glue)) < 0.01f && std::abs(v(BMParamIDs::inputGain)) < 0.01f;
            p->setAutoCompareBefore(false);
            const bool afterOk = std::abs(v(BMParamIDs::glue) - glueAfter) < 0.01f && std::abs(v(BMParamIDs::inputGain) - inAfter) < 0.01f;
            const bool stillDone = p->getAutoState() == BigMasterAudioProcessor::AutoState::done;
            p->setAutoCompareBefore(true);
            p->keepAuto();                                  // « Garder » pendant l'écoute Avant : garde quand même l'AUTO
            const bool keepOk = p->getAutoState() == BigMasterAudioProcessor::AutoState::idle && std::abs(v(BMParamIDs::glue) - glueAfter) < 0.01f;
            check(beforeOk && afterOk && stillDone && keepOk,
                  "Ecran AUTO : Avant (Glue " + juce::String(0.0f, 0) + ") / Apres (Glue " + juce::String(glueAfter, 0)
                  + ") reste en revue ; Garder conserve le reglage");
            auto setP = [&](const char* id, float plain)
            {
                auto* prm = p->getAPVTS().getParameter(id);
                prm->setValueNotifyingHost(prm->convertTo0to1(plain));
            };
            setP(BMParamIDs::glue, 10.0f);                  // l'utilisateur avait retouché à la main
            setP(BMParamIDs::bass, -2.0f);
            p->startAutoFromBuffer(cap, sr);
            double s2 = 0.0;
            runAuto(*p, s2);
            const float glue2 = v(BMParamIDs::glue);
            p->revertAuto();
            check(p->getAutoState() == BigMasterAudioProcessor::AutoState::idle && std::abs(glue2 - 10.0f) > 5.0f
                      && std::abs(v(BMParamIDs::glue) - 10.0f) < 0.01f && std::abs(v(BMParamIDs::bass) + 2.0f) < 0.01f,
                  "Ecran AUTO : Annuler l'AUTO revient aux reglages d'avant (Glue 10 -> AUTO " + juce::String(glue2, 0) + " -> "
                  + juce::String(v(BMParamIDs::glue), 0) + ", Bass " + juce::String(v(BMParamIDs::bass), 1) + ")");
        }
        if (amp > 0.1f)
        {
            // Annulable par Undo
            for (int k = 0; k < 12; ++k) p->getSession().tick();
            const bool undone = p->getSession().canUndo();
            p->getSession().undo();
            check(undone && std::abs(v(BMParamIDs::glue) - 0.0f) < 0.01f, "AUTO annulable en une fois avec Undo (canUndo "
                  + juce::String(undone ? 1 : 0) + ", Glue " + juce::String(v(BMParamIDs::glue), 1) + ")");
        }
    }
    {
        // Caractères : Clean met la poussée sur le limiteur, Punch sur le clipper, même volume final
        const double sr = 48000.0;
        const auto cap = musicLike(sr, static_cast<int>(sr * 10), 0.3f);
        const auto t = bm::autom::Target::commercial();
        const auto rc = bm::autom::optimise(cap, sr, t, {}, nullptr, nullptr, nullptr, bm::autom::Character::clean);
        const auto rp = bm::autom::optimise(cap, sr, t, {}, nullptr, nullptr, nullptr, bm::autom::Character::punch);
        const float cc = rc.settings.at(BMParamIDs::clipGain), cl = rc.settings.at(BMParamIDs::limGain);
        const float pc = rp.settings.at(BMParamIDs::clipGain), pl = rp.settings.at(BMParamIDs::limGain);
        check(rc.ok && rp.ok && pc - cc >= 5.0f && pl < cl && std::abs(rc.output.lufsSMax + 9.0f) < 0.5f && std::abs(rp.output.lufsSMax + 9.0f) < 0.5f,
              "AUTO Clean : Clip " + juce::String(cc, 1) + " / Lim " + juce::String(cl, 1) + " (" + juce::String(rc.output.lufsSMax, 1)
              + " LUFS) ; Punch : Clip " + juce::String(pc, 1) + " / Lim " + juce::String(pl, 1) + " (" + juce::String(rp.output.lufsSMax, 1) + " LUFS)");
    }
    {
        // Silence : échec propre, aucun réglage touché
        const double sr = 48000.0;
        juce::AudioBuffer<float> cap(2, static_cast<int>(sr * 10));
        cap.clear();
        auto p = makeProc(sr, 512);
        p->startAutoFromBuffer(cap, sr);
        double secs = 0.0;
        const auto st = runAuto(*p, secs);
        check(st == BigMasterAudioProcessor::AutoState::failed && p->getAPVTS().getRawParameterValue(BMParamIDs::glue)->load() == 0.0f,
              "AUTO sur du silence : refuse proprement (" + p->getAutoMessage() + ")");
    }
    {
        // Capture en direct : 10 s de signal (les blancs ne comptent pas), puis analyse lancée
        const double sr = 44100.0;
        auto p = makeProc(sr, 256);
        p->startAuto();
        const auto m = musicLike(sr, static_cast<int>(sr * 12), 0.3f);
        juce::AudioBuffer<float> io(2, 256);
        juce::MidiBuffer midi;
        int fedSilence = 0;
        for (int st = 0; st + 256 <= m.getNumSamples(); st += 256)
        {
            if (st == static_cast<int>(sr * 2) / 256 * 256)          // 1 s de blanc au milieu
                for (int k = 0; k < static_cast<int>(sr) / 256; ++k) { io.clear(); p->processBlock(io, midi); ++fedSilence; }
            for (int ch = 0; ch < 2; ++ch) io.copyFrom(ch, 0, m, ch, st, 256);
            p->processBlock(io, midi);
            if (st == static_cast<int>(sr * 5) / 256 * 256)
                check(p->getAutoState() == BigMasterAudioProcessor::AutoState::capturing && p->getAutoProgress() > 0.45f && p->getAutoProgress() < 0.55f,
                      "AUTO capture en direct : 50 % apres 5 s de signal (blanc ignore), progression " + juce::String(p->getAutoProgress(), 2));
        }
        int filled = 0;
        for (int i = 0; i < BigMasterAudioProcessor::kAutoWaveSlices; ++i) filled += p->getAutoWave(i) > 0.01f ? 1 : 0;
        check(filled > BigMasterAudioProcessor::kAutoWaveSlices * 9 / 10,
              "Ecran AUTO : forme d'onde de la capture remplie (" + juce::String(filled) + " / " + juce::String(BigMasterAudioProcessor::kAutoWaveSlices) + " tranches)");
        p->runAutoStep();
        check(p->getAutoState() == BigMasterAudioProcessor::AutoState::analysing, "AUTO capture en direct : 10 s captures -> analyse lancee");
        p->cancelAuto();
        check(p->getAutoState() == BigMasterAudioProcessor::AutoState::idle, "AUTO annulable pendant l'analyse");
    }
    {
        // Morceau de référence : on vise son volume et son équilibre
        const double sr = 44100.0;
        auto ref = musicLike(sr, static_cast<int>(sr * 30), 0.2f);
        for (int i = static_cast<int>(sr * 12); i < static_cast<int>(sr * 22); ++i)      // passage fort de 12 à 22 s
            for (int ch = 0; ch < 2; ++ch) ref.setSample(ch, i, std::tanh(3.0f * ref.getSample(ch, i)) * 0.8f);
        const auto f = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("bm_test_reference.wav");
        f.deleteFile();
        {
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> os(f.createOutputStream().release());
            auto w = wav.createWriterFor(os, juce::AudioFormatWriterOptions().withSampleRate(sr).withNumChannels(2).withBitsPerSample(24));
            if (w != nullptr) w->writeFromAudioSampleBuffer(ref, 0, ref.getNumSamples());
        }
        bm::autom::Target t;
        juce::String err;
        const bool ok = bm::autom::targetFromReferenceFile(f, t, err);
        const auto loud = bm::autom::analyse(ref, sr, static_cast<int>(sr * 12), static_cast<int>(sr * 10));
        check(ok && std::abs(t.lufsShort - loud.lufsSMax) < 0.7f && t.name == juce::String::fromUTF8("Réf : bm_test_reference"),
              "Reference : passage fort trouve, cible " + juce::String(t.lufsShort, 1) + " LUFS (passage fort "
              + juce::String(loud.lufsSMax, 1) + ") " + err);
        const auto cap = musicLike(sr, static_cast<int>(sr * 10), 0.15f);
        const auto r = bm::autom::optimise(cap, sr, t, {});
        check(r.ok && std::abs(r.output.lufsSMax - t.lufsShort) < 1.0f,
              "AUTO sur la reference : " + juce::String(r.output.lufsSMax, 1) + " LUFS S pour " + juce::String(t.lufsShort, 1)
              + " vises (" + juce::String(r.passes) + " passes)");
        f.deleteFile();
    }

    std::cout << "\n" << (failures == 0 ? "TOUS LES TESTS PASSENT" : juce::String(failures) + " ECHEC(S)") << "\n";
    return failures == 0 ? 0 : 1;
}
