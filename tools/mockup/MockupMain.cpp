// Génère une maquette PNG de l'interface Big Master, dessinée par le vrai code de l'éditeur,
// avec des réglages et des mètres de démonstration.
//   BigMasterMockup sortie.png [echelle]
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <iostream>

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInit;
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

    auto& t = p->getTelemetry();
    auto feed = [&]
    {
        t.inPeak[0] = 0.72f; t.inPeak[1] = 0.66f; t.inRms[0] = 0.22f; t.inRms[1] = 0.2f;
        t.glueGrDb[0] = 2.1f; t.glueGrDb[1] = 1.2f; t.glueGrDb[2] = 0.7f;
        t.clipDb = 1.8f; t.limGrDb = 2.6f; t.analogDrive = 0.45f;
        t.stereoWidth = 0.62f; t.correlation = 0.48f;
        const float curve[24] = { 0.4f, 0.8f, 1.0f, 0.3f, -0.8f, -2.4f, -1.6f, -0.4f, 0.6f, 0.9f, 0.4f, -0.3f,
                                  -1.2f, -2.8f, -1.5f, -0.2f, 0.5f, 0.9f, 1.1f, 0.6f, -0.4f, -1.8f, -0.9f, 0.2f };
        for (size_t i = 0; i < 24; ++i) t.spectralCurveDb[i] = curve[i];
        for (size_t i = 0; i < 32; ++i)
            t.miniSpectrumDb[i] = -14.0f - 0.9f * static_cast<float>(i) + 6.0f * std::sin(static_cast<float>(i) * 0.7f);
        t.lufsShort = -8.6f; t.lufsIntegrated = -9.4f; t.peakHoldDb = -1.1f; t.psr = 7.3f; t.meterCorrelation = 0.62f;
    };

    std::unique_ptr<BigMasterAudioProcessorEditor> ed(dynamic_cast<BigMasterAudioProcessorEditor*>(p->createEditor()));
    ed->setSize(BigMasterAudioProcessorEditor::kBaseWidth, BigMasterAudioProcessorEditor::kBaseHeight);
    for (int i = 0; i < 40; ++i) { feed(); ed->refreshFromTelemetry(); }

    const auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, scale);
    out.deleteFile();
    juce::FileOutputStream fos(out);
    juce::PNGImageFormat png;
    if (! fos.openedOk() || ! png.writeImageToStream(img, fos)) { std::cerr << "Echec d'ecriture\n"; return 1; }
    std::cout << "Maquette : " << out.getFullPathName() << "\n";
    ed.reset();
    return 0;
}
