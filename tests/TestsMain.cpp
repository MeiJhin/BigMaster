// Tests unitaires de Big Master. Sortie : 0 si tout passe, 1 sinon.
#include "PluginProcessor.h"
#include <iostream>
#include <random>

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
    std::cout << "Big Master - tests\n";

    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        std::cout << "\n== " << sr << " Hz ==\n";

        // 1. Gain unitaire : tout à zéro, latence nulle -> sortie identique à l'entrée
        {
            auto p = makeProc(sr, 128);
            setAllNeutral(*p);
            p->updateLatencyNow();
            const auto in = noise(static_cast<int>(sr), 0.5f);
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
            p->updateLatencyNow();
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
            const auto in = noise(static_cast<int>(sr / 2), 0.2f, 7);
            const auto out = run(*p, in, 512);
            check(maxDiff(in, out, p->getLatencySamples(), bm::dbToGain(6.0f)) < 1.0e-5f,
                  "bypass = entree x gain Input, retardee de la latence");
        }

        // 4. Aucun NaN / Inf, même avec des valeurs extrêmes et des blocs irréguliers
        {
            auto p = makeProc(sr, 512);
            setP(*p, BMParamIDs::inputGain, 12.0f);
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

    // 5. Sauvegarde / rechargement de l'état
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

    std::cout << "\n" << (failures == 0 ? "TOUS LES TESTS PASSENT" : juce::String(failures) + " ECHEC(S)") << "\n";
    return failures == 0 ? 0 : 1;
}
