// bigmaster-host : charge un plug-in VST3 quelconque (Big Master ou un autre) pour le comparer à armes égales.
//   bigmaster-host --list   plugin.vst3                              paramètres (nom, défaut, plage), latence
//   bigmaster-host --render plugin.vst3 in.wav out.wav [Nom=val …]   traite un WAV (latence compensée), sortie 32 bits flottants
//   bigmaster-host --bench  plugin.vst3 [sr] [bloc] [Nom=val …]      CPU en % d'un cœur (1er cœur, médiane de 3 × 10 s)
// Paramètres : « Nom=texte » (converti par le plug-in, ex. Glue=50) ou « Nom=@0.5 » (valeur normalisée 0..1).
// Outil local de mesure : rien n'est envoyé nulle part.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <iostream>
#include <random>

namespace
{
    std::unique_ptr<juce::AudioPluginInstance> load(const juce::String& path, double sr, int block)
    {
        juce::AudioPluginFormatManager fm;
        juce::addDefaultFormatsToManager(fm);
        juce::OwnedArray<juce::PluginDescription> found;
        for (auto* f : fm.getFormats())
            if (f->fileMightContainThisPluginType(path))
                f->findAllTypesForFile(found, path);
        if (found.isEmpty()) { std::cerr << "Aucun plug-in dans " << path << "\n"; return nullptr; }
        juce::String err;
        auto inst = fm.createPluginInstance(*found[0], sr, block, err);
        if (inst == nullptr) { std::cerr << "Chargement impossible : " << err << "\n"; return nullptr; }
        inst->enableAllBuses();
        inst->setPlayConfigDetails(2, 2, sr, block);
        return inst;
    }

    juce::AudioProcessorParameter* findParam(juce::AudioPluginInstance& p, const juce::String& name)
    {
        for (auto* prm : p.getParameters())
            if (prm->getName(256).equalsIgnoreCase(name)) return prm;
        for (auto* prm : p.getParameters())
            if (prm->getName(256).containsIgnoreCase(name)) return prm;
        return nullptr;
    }

    bool applyParams(juce::AudioPluginInstance& p, const juce::StringArray& args, int from)
    {
        bool ok = true;
        for (int i = from; i < args.size(); ++i)
        {
            if (! args[i].contains("=")) continue;
            const auto name = args[i].upToFirstOccurrenceOf("=", false, false);
            const auto val  = args[i].fromFirstOccurrenceOf("=", false, false);
            auto* prm = findParam(p, name);
            if (prm == nullptr) { std::cerr << "Parametre introuvable : " << name << "\n"; ok = false; continue; }
            const float v = val.startsWith("@") ? val.substring(1).getFloatValue() : prm->getValueForText(val);
            prm->setValueNotifyingHost(juce::jlimit(0.0f, 1.0f, v));
            std::cout << "  " << prm->getName(64) << " = " << prm->getCurrentValueAsText() << " (" << juce::String(prm->getValue(), 4) << ")\n";
        }
        return ok;
    }

    int list(const juce::String& path)
    {
        auto p = load(path, 48000.0, 512);
        if (p == nullptr) return 1;
        p->prepareToPlay(48000.0, 512);
        std::cout << p->getName() << " — " << p->getParameters().size() << " parametres, latence " << p->getLatencySamples() << " ech. a 48 kHz\n";
        for (auto* prm : p->getParameters())
        {
            const float def = prm->getValue();
            auto at = [&](float v) { prm->setValue(v); return prm->getCurrentValueAsText(); };
            const auto t0 = at(0.0f), t5 = at(0.5f), t1 = at(1.0f);
            prm->setValue(def);
            std::cout << "  [" << prm->getParameterIndex() << "] " << prm->getName(64) << " = " << prm->getCurrentValueAsText()
                      << " (" << juce::String(def, 3) << ")   plage " << t0 << " | " << t5 << " | " << t1
                      << (prm->getNumSteps() < 100 ? "   (" + juce::String(prm->getNumSteps()) + " pas)" : juce::String()) << "\n";
        }
        return 0;
    }

    int render(const juce::StringArray& args)
    {
        juce::AudioFormatManager afm;
        afm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> rd(afm.createReaderFor(juce::File(args[2])));
        if (rd == nullptr) { std::cerr << "Lecture impossible : " << args[2] << "\n"; return 1; }
        const double sr = rd->sampleRate;
        const int block = 512;
        auto p = load(args[1], sr, block);
        if (p == nullptr) return 1;
        p->setNonRealtime(true);
        p->prepareToPlay(sr, block);
        if (! applyParams(*p, args, 4)) return 1;
        // Laisse le plug-in recalculer sa latence (certains la changent selon les réglages)
        { juce::AudioBuffer<float> z(2, block); juce::MidiBuffer m; for (int k = 0; k < 8; ++k) { z.clear(); p->processBlock(z, m); } }
        p->releaseResources();
        p->prepareToPlay(sr, block);
        const int lat = p->getLatencySamples();
        const int len = static_cast<int>(rd->lengthInSamples);
        juce::AudioBuffer<float> in(2, len + lat + block);
        in.clear();
        rd->read(&in, 0, len, 0, true, true);
        juce::MidiBuffer midi;
        for (int st = 0; st < in.getNumSamples(); st += block)
        {
            const int n = std::min(block, in.getNumSamples() - st);
            juce::AudioBuffer<float> v(in.getArrayOfWritePointers(), 2, st, n);
            p->processBlock(v, midi);
        }
        juce::AudioBuffer<float> out(2, len);
        for (int ch = 0; ch < 2; ++ch) out.copyFrom(ch, 0, in, ch, lat, len);
        juce::File of(args[3]);
        of.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(new juce::FileOutputStream(of), sr, 2, 32, {}, 0));
        if (w == nullptr) { std::cerr << "Ecriture impossible : " << args[3] << "\n"; return 1; }
        w->writeFromAudioSampleBuffer(out, 0, len);
        float pk = 0.0f;
        for (int ch = 0; ch < 2; ++ch) pk = std::max(pk, out.getMagnitude(ch, 0, len));
        std::cout << p->getName() << " : latence " << lat << " ech., crete " << juce::String(juce::Decibels::gainToDecibels(pk, -120.0f), 2) << " dBFS -> " << of.getFullPathName() << "\n";
        return 0;
    }

    int bench(const juce::StringArray& args)
    {
        const double sr  = args.size() > 2 && args[2].containsOnly("0123456789.") ? args[2].getDoubleValue() : 48000.0;
        const int block  = args.size() > 3 && args[3].containsOnly("0123456789") ? args[3].getIntValue() : 128;
        auto p = load(args[1], sr, block);
        if (p == nullptr) return 1;
        p->prepareToPlay(sr, block);
        applyParams(*p, args, 2);
        juce::AudioBuffer<float> buf(2, block);
        juce::MidiBuffer midi;
        std::mt19937 rng(1);
        std::uniform_real_distribution<float> d(-0.5f, 0.5f);
        juce::Thread::setCurrentThreadAffinityMask(1);
        juce::Process::setPriority(juce::Process::HighPriority);
        const int seconds = 10;
        const int numBlocks = static_cast<int>(sr * seconds / block);
        std::vector<double> runs;
        for (int run = 0; run < 3; ++run)
        {
            double cpuTime = 0.0;
            for (int b = 0; b < numBlocks; ++b)
            {
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < block; ++i) buf.setSample(ch, i, d(rng));
                const auto t0 = juce::Time::getHighResolutionTicks();
                p->processBlock(buf, midi);
                cpuTime += juce::Time::highResolutionTicksToSeconds(juce::Time::getHighResolutionTicks() - t0);
            }
            runs.push_back(100.0 * cpuTime / seconds);
        }
        std::sort(runs.begin(), runs.end());
        std::cout << p->getName() << " CPU : " << juce::String(runs[1], 2) << " % d'un coeur (" << sr << " Hz, bloc " << block
                  << ", latence " << p->getLatencySamples() << " ech.)\n";
        return 0;
    }
}

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    juce::StringArray args;
    for (int i = 1; i < argc; ++i) args.add(juce::String::fromUTF8(argv[i]));
    if (args.size() >= 2 && args[0] == "--list")   return list(args[1]);
    if (args.size() >= 4 && args[0] == "--render") return render(args);
    if (args.size() >= 2 && args[0] == "--bench")  return bench(args);
    std::cout << "Usage : bigmaster-host --list plugin.vst3\n"
                 "        bigmaster-host --render plugin.vst3 in.wav out.wav [Nom=val ...]\n"
                 "        bigmaster-host --bench plugin.vst3 [sr] [bloc] [Nom=val ...]\n";
    return 1;
}
