// Génère une maquette PNG de l'interface Big Master, dessinée par le vrai code de l'éditeur,
// avec des réglages et des mètres de démonstration.
//   BigMasterMockup sortie.png [echelle] [meters|auto|auto-ready|auto-capture|auto-analyse]
//   (meters : fenêtre Meters ouverte ; auto : écran AUTO après un vrai AUTO ; auto-* : les autres étapes de l'écran AUTO)
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <iostream>

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    BigMasterAudioProcessor::loadUserDefaultOnCreate = false;
    const juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile(argc > 1 ? argv[1] : "mockup.png");
    const float scale = argc > 2 ? juce::String(argv[2]).getFloatValue() : 1.5f;

    std::unique_ptr<BigMasterAudioProcessor> p(dynamic_cast<BigMasterAudioProcessor*>(createPluginFilter()));
    p->prepareToPlay(48000.0, 512);

    auto set = [&](const char* id, float v)
    {
        auto* prm = p->getAPVTS().getParameter(id);
        prm->setValueNotifyingHost(prm->convertTo0to1(v));
    };
    set(BMParamIDs::inputGain, 2.5f);
    set(BMParamIDs::spectralAmt, 35.0f);
    set(BMParamIDs::glue, 45.0f);
    set(BMParamIDs::detail, 25.0f);
    set(BMParamIDs::compOut, 1.0f);
    set(BMParamIDs::color, 30.0f);
    set(BMParamIDs::width, 62.0f);
    set(BMParamIDs::bass, 2.5f);
    set(BMParamIDs::air, 3.0f);
    set(BMParamIDs::clipGain, 3.0f);
    set(BMParamIDs::limGain, 4.0f);
    set(BMParamIDs::limTP, 1.0f);

    {
        // Nom de preset de démonstration (fichier temporaire, effacé aussitôt)
        const auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("bm_mockup.bmpreset");
        p->getSession().savePresetTo(tmp, "Mon master trap");
        tmp.deleteFile();
    }
    auto& t = p->getTelemetry();
    juce::Random rnd(7);
    long long demoPos = 0;
    float noiseA = 0.0f, noiseB = 0.0f;
    // Historique LUFS de démonstration : intro calme, couplets, refrains (≈ 3 min 20)
    for (int k = 0; k < 200; ++k)
    {
        const float base = k < 20 ? -16.0f + 0.2f * static_cast<float>(k) : ((k / 30) % 2 == 0 ? -10.5f : -8.4f);
        t.lufsHistory[static_cast<size_t>(k)] = base + 0.6f * std::sin(static_cast<float>(k) * 0.9f);
    }
    t.historyCount = 200;
    auto feed = [&]
    {
        t.inPeak[0] = 0.72f; t.inPeak[1] = 0.66f; t.inRms[0] = 0.22f; t.inRms[1] = 0.2f;
        t.glueGrDb[0] = 2.1f; t.glueGrDb[1] = 1.2f; t.glueGrDb[2] = 0.7f; t.detailUpDb = 2.4f;
        t.clipDb = 1.8f; t.limGrDb = 2.6f; t.analogDrive = 0.45f;
        t.stereoWidth = 0.62f; t.correlation = 0.48f;
        const float curve[24] = { 0.4f, 0.8f, 1.0f, 0.3f, -0.8f, -2.4f, -1.6f, -0.4f, 0.6f, 0.9f, 0.4f, -0.3f,
                                  -1.2f, -2.8f, -1.5f, -0.2f, 0.5f, 0.9f, 1.1f, 0.6f, -0.4f, -1.8f, -0.9f, 0.2f };
        for (size_t i = 0; i < 24; ++i) t.spectralCurveDb[i] = curve[i];
        t.lufsShort = -8.6f; t.lufsMomentary = -7.9f; t.lufsIntegrated = -9.4f; t.lra = 5.2f;
        t.peakHoldDb = -1.1f; t.psr = 7.3f; t.meterCorrelation = 0.62f;

        // Signal de démonstration pour le spectre / goniomètre : kick, basse, accords, bruit rosé, image large
        std::array<float, 2048> L {}, R {};
        for (size_t i = 0; i < L.size(); ++i)
        {
            const double tt = static_cast<double>(demoPos++) / 48000.0;
            const double twoPi = 2.0 * juce::MathConstants<double>::pi;
            noiseA += 0.08f * (rnd.nextFloat() * 2.0f - 1.0f - noiseA);
            noiseB += 0.08f * (rnd.nextFloat() * 2.0f - 1.0f - noiseB);
            const float bassV = 0.35f * static_cast<float>(std::sin(twoPi * 55.0 * tt));
            const float chord = 0.08f * static_cast<float>(std::sin(twoPi * 440.0 * tt) + std::sin(twoPi * 554.4 * tt) + std::sin(twoPi * 1318.5 * tt));
            const float hats = 0.05f * (rnd.nextFloat() * 2.0f - 1.0f);
            L[i] = bassV + chord + 0.25f * noiseA + 0.08f * noiseB + hats;
            R[i] = bassV + 0.8f * chord + 0.25f * noiseA - 0.08f * noiseB + 0.7f * hats;
        }
        p->getScopeFifo().push(L.data(), R.data(), static_cast<int>(L.size()));
    };

    const juce::String mode = argc > 3 ? juce::String(argv[3]) : juce::String();
    // Musique synthétique (kick + accords + bruit), avec un couplet plus calme puis un refrain
    auto music = [](double sr, double seconds)
    {
        juce::AudioBuffer<float> cap(2, static_cast<int>(sr * seconds));
        juce::Random noiseRng(3);
        float z = 0.0f;
        for (int i = 0; i < cap.getNumSamples(); ++i)
        {
            const double ts = i / sr, tb = std::fmod(ts, 0.5);
            const double kick = std::sin(2.0 * juce::MathConstants<double>::pi * (50.0 + 120.0 * std::exp(-tb * 30.0)) * tb) * std::exp(-tb * 6.0);
            const double ch = 0.3 * (std::sin(2 * juce::MathConstants<double>::pi * 220.0 * ts) + std::sin(2 * juce::MathConstants<double>::pi * 329.6 * ts));
            z += 0.4f * (noiseRng.nextFloat() * 2.0f - 1.0f - z);
            const float sect = std::fmod(ts, 4.0) < 2.0 ? 0.75f : 1.0f;
            cap.setSample(0, i, sect * (0.2f * static_cast<float>(0.7 * kick + 0.3 * ch) + 0.05f * z));
            cap.setSample(1, i, sect * (0.2f * static_cast<float>(0.7 * kick + 0.25 * ch) + 0.04f * z));
        }
        return cap;
    };
    auto feedLive = [&](double seconds)
    {
        const auto m = music(48000.0, seconds);
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> io(2, 512);
        for (int st = 0; st + 512 <= m.getNumSamples(); st += 512)
        {
            for (int ch = 0; ch < 2; ++ch) io.copyFrom(ch, 0, m, ch, st, 512);
            p->processBlock(io, midi);
        }
    };
    if (mode == "auto-capture")
    {
        p->startAuto();
        feedLive(6.3);
    }
    if (mode == "auto-analyse")
    {
        p->startAuto();
        feedLive(10.5);
        p->runAutoStep();
        for (int k = 0; k < 3000 && p->getAutoProgress() < 0.36f && p->getAutoState() == BigMasterAudioProcessor::AutoState::analysing; ++k)
            juce::Thread::sleep(5);
    }

    if (mode == "auto")
    {
        // Un vrai AUTO sur 10 s de musique synthétique, cible Commerciale
        const double sr = 48000.0;
        const auto cap = music(sr, 10.0);
        p->startAutoFromBuffer(cap, sr);
        for (int k = 0; k < 3000 && p->getAutoState() != BigMasterAudioProcessor::AutoState::done
                                 && p->getAutoState() != BigMasterAudioProcessor::AutoState::failed; ++k)
        {
            p->runAutoStep();
            juce::Thread::sleep(20);
        }
        std::cout << p->getAutoMessage() << "\n";
    }

    std::unique_ptr<BigMasterAudioProcessorEditor> ed(dynamic_cast<BigMasterAudioProcessorEditor*>(p->createEditor()));
    ed->setSize(BigMasterAudioProcessorEditor::kBaseWidth, BigMasterAudioProcessorEditor::kBaseHeight);
    if (mode == "meters") ed->setMetersVisible(true);
    if (mode == "auto-ready") ed->setAutoPanelVisible(true);
    for (int i = 0; i < 40; ++i) { feed(); ed->refreshFromTelemetry(); }

    const auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, scale);
    out.deleteFile();
    juce::FileOutputStream fos(out);
    juce::PNGImageFormat png;
    if (! fos.openedOk() || ! png.writeImageToStream(img, fos)) { std::cerr << "Echec d'ecriture\n"; return 1; }
    std::cout << "Maquette : " << out.getFullPathName() << "\n";
    ed.reset();
    p->cancelAuto();
    return 0;
}
