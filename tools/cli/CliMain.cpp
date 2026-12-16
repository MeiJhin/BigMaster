// bigmaster-cli : outil de vérification hors DAW.
//
//   bigmaster-cli in.wav out.wav [id=valeur ...]   traite un fichier (latence compensée) et affiche les niveaux
//   bigmaster-cli --bench [sr] [bloc] [id=valeur ...] mesure le CPU (% d'un cœur), chaîne complète
//   bigmaster-cli --auto in.wav [reference.wav|cible.json]  AUTO sur les 10 s les plus fortes, affiche le réglage
//
// Les id sont ceux de Source/Params.h (ex. glue=40 limiterClean=1 color=100).
#include "PluginProcessor.h"
#include "Auto/AutoEngine.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <iostream>
#include <random>

namespace
{
    void applyParams(BigMasterAudioProcessor& p, const juce::StringArray& args, int first)
    {
        for (int i = first; i < args.size(); ++i)
        {
            const auto id = args[i].upToFirstOccurrenceOf("=", false, false);
            const auto v  = args[i].fromFirstOccurrenceOf("=", false, false).getFloatValue();
            if (auto* prm = p.getAPVTS().getParameter(id))
                prm->setValueNotifyingHost(prm->convertTo0to1(v));
            else
                std::cerr << "Parametre inconnu : " << id << "\n";
        }
        p.updateLatencyNow();
    }

    struct Stats { float peak = 0.0f; double sumSq = 0.0; juce::int64 n = 0; };
    void accumulate(Stats& s, const juce::AudioBuffer<float>& b, int start, int num)
    {
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            for (int i = start; i < start + num; ++i)
            {
                const float x = b.getSample(ch, i);
                s.peak = std::max(s.peak, std::abs(x));
                s.sumSq += static_cast<double>(x) * x;
            }
        s.n += static_cast<juce::int64>(num) * b.getNumChannels();
    }
    void print(const char* name, const Stats& s)
    {
        const double rms = s.n > 0 ? std::sqrt(s.sumSq / static_cast<double>(s.n)) : 0.0;
        std::cout << name << " : crete " << juce::String(bm::gainToDb(s.peak), 2)
                  << " dBFS, RMS " << juce::String(bm::gainToDb(static_cast<float>(rms)), 2) << " dBFS\n";
    }

    int bench(const juce::StringArray& args)
    {
        const double sr  = args.size() > 1 && args[1].containsOnly("0123456789.") ? args[1].getDoubleValue() : 48000.0;
        const int block  = args.size() > 2 && args[2].containsOnly("0123456789") ? args[2].getIntValue() : 128;
        std::unique_ptr<BigMasterAudioProcessor> p(dynamic_cast<BigMasterAudioProcessor*>(createPluginFilter()));
        p->setPlayConfigDetails(2, 2, sr, block);
        p->prepareToPlay(sr, block);
        int firstParam = 1;
        while (firstParam < args.size() && ! args[firstParam].contains("=")) ++firstParam;
        applyParams(*p, args, firstParam);

        juce::AudioBuffer<float> buf(2, block);
        juce::MidiBuffer midi;
        std::mt19937 rng(1);
        std::uniform_real_distribution<float> d(-0.5f, 0.5f);
        // Mesure stable : thread épinglé sur le 1er cœur (cœur « performance » sur les CPU hybrides Intel),
        // priorité haute, médiane de 3 passes de 10 s.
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
        std::cout << "CPU : " << juce::String(runs[1], 2) << " % d'un coeur ("
                  << sr << " Hz, bloc " << block << ", latence " << p->getLatencySamples() << " ech.)\n";
        return 0;
    }
}

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    BigMasterAudioProcessor::loadUserDefaultOnCreate = false;   // résultats indépendants du réglage par défaut perso
    juce::StringArray args;
    for (int i = 1; i < argc; ++i) args.add(juce::String::fromUTF8(argv[i]));

    if (args.size() >= 1 && args[0] == "--bench")
        return bench(args);

    if (args.size() >= 4 && args[0] == "--profile")    // --profile in.wav debut_s duree_s : signature AUTO d'un passage
    {
        juce::AudioFormatManager afm;
        afm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> rd(afm.createReaderFor(juce::File::getCurrentWorkingDirectory().getChildFile(args[1])));
        if (rd == nullptr) return 1;
        const double sr = rd->sampleRate;
        const int st = static_cast<int>(args[2].getDoubleValue() * sr), len = static_cast<int>(args[3].getDoubleValue() * sr);
        juce::AudioBuffer<float> b(2, len);
        rd->read(&b, 0, len, st, true, true);
        const auto g = bm::autom::analyse(b, sr);
        std::cout << "LUFS " << juce::String(g.lufsSMax, 1) << " PSR " << juce::String(g.peakDb - g.lufsSMax, 1) << " SM "
                  << juce::String(g.sideToMidDb, 1) << " | ";
        for (auto v : g.bandsDb) std::cout << juce::String(v, 1) << " ";
        std::cout << "\n";
        return 0;
    }

    if (args.size() >= 2 && args[0] == "--auto")
    {
        juce::AudioFormatManager afm;
        afm.registerBasicFormats();
        const auto inF = juce::File::getCurrentWorkingDirectory().getChildFile(args[1]);
        std::unique_ptr<juce::AudioFormatReader> rd(afm.createReaderFor(inF));
        if (rd == nullptr) { std::cerr << "Impossible de lire " << args[1] << "\n"; return 1; }
        const double sr = rd->sampleRate;
        const int n = static_cast<int>(rd->lengthInSamples);
        juce::AudioBuffer<float> all(2, n);
        rd->read(&all, 0, n, 0, true, true);
        if (rd->numChannels == 1) all.copyFrom(1, 0, all, 0, 0, n);
        auto target = bm::autom::Target::commercial();
        auto character = bm::autom::Character::balanced;
        if (args.contains("clean")) { character = bm::autom::Character::clean; args.removeString("clean"); }
        if (args.contains("punch")) { character = bm::autom::Character::punch; args.removeString("punch"); }
        if (args.size() >= 3)
        {
            const auto tf = juce::File::getCurrentWorkingDirectory().getChildFile(args[2]);
            juce::String err;
            const bool ok = tf.hasFileExtension("json") ? bm::autom::Target::fromJson(tf.loadFileAsString(), target)
                                                        : bm::autom::targetFromReferenceFile(tf, target, err);
            if (! ok) { std::cerr << "Cible illisible : " << err << "\n"; return 1; }
        }
        const int len = std::min(n, static_cast<int>(sr * 10.0));
        const int start = bm::autom::loudestWindowStart(all, sr, 10.0);
        juce::AudioBuffer<float> cap(2, len);
        for (int ch = 0; ch < 2; ++ch) cap.copyFrom(ch, 0, all, ch, start, len);
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const auto r = bm::autom::optimise(cap, sr, target, {}, nullptr, nullptr, nullptr, character);
        const auto secs = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
        auto show = [](const char* what, const bm::autom::Signature& g)
        {
            std::cout << what << " : LUFS S max " << juce::String(g.lufsSMax, 1) << ", crete " << juce::String(g.peakDb, 2)
                      << " dB, PSR " << juce::String(g.peakDb - g.lufsSMax, 1) << ", Side/Mid " << juce::String(g.sideToMidDb, 1)
                      << " dB, grave " << juce::String(g.meanBands(bm::autom::kLowFrom, bm::autom::kLowTo), 1)
                      << " dB, air " << juce::String(g.meanBands(bm::autom::kAirFrom, bm::autom::kAirTo), 1)
                      << " dB, rugosite " << juce::String(g.roughness(), 2) << "\n";
        };
        std::cout << "Cible " << target.name << " : " << juce::String(target.lufsShort, 1) << " LUFS S, Side/Mid "
                  << juce::String(target.sideToMidDb, 1) << " dB, grave " << juce::String(target.meanBands(bm::autom::kLowFrom, bm::autom::kLowTo), 1)
                  << " dB, air " << juce::String(target.meanBands(bm::autom::kAirFrom, bm::autom::kAirTo), 1) << " dB\n";
        std::cout << "Passage analyse : " << juce::String(start / sr, 1) << " s -> " << juce::String((start + len) / sr, 1) << " s\n";
        show("Entree", r.input);
        if (! r.ok) { std::cerr << "Echec : " << r.message << "\n"; return 1; }
        show("Sortie", r.output);
        std::cout << "Reglage (" << r.passes << " passes, " << juce::String(secs, 1) << " s) :";
        for (const auto& [id, v] : r.settings) std::cout << " " << id << "=" << juce::String(v, 1);
        std::cout << "\n";
        return 0;
    }

    if (args.size() < 2)
    {
        std::cout << "Usage : bigmaster-cli in.wav out.wav [id=valeur ...]\n"
                     "        bigmaster-cli --bench [sr] [bloc] [id=valeur ...]\n"
                     "        bigmaster-cli --auto in.wav [reference.wav|cible.json] [clean|punch]\n";
        return 1;
    }

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(juce::File::getCurrentWorkingDirectory().getChildFile(args[0])));
    if (reader == nullptr) { std::cerr << "Impossible de lire " << args[0] << "\n"; return 1; }

    const double sr = reader->sampleRate;
    const int len = static_cast<int>(reader->lengthInSamples);
    juce::AudioBuffer<float> in(2, len);
    reader->read(&in, 0, len, 0, true, true);
    if (reader->numChannels == 1) in.copyFrom(1, 0, in, 0, 0, len);

    std::unique_ptr<BigMasterAudioProcessor> p(dynamic_cast<BigMasterAudioProcessor*>(createPluginFilter()));
    const int block = 512;
    p->setPlayConfigDetails(2, 2, sr, block);
    p->prepareToPlay(sr, block);
    applyParams(*p, args, 2);
    p->prepareToPlay(sr, block);
    const int lat = p->getLatencySamples();

    // On ajoute `lat` échantillons de silence à la fin, puis on retire le début : sortie alignée.
    juce::AudioBuffer<float> work(2, len + lat);
    work.clear();
    for (int ch = 0; ch < 2; ++ch) work.copyFrom(ch, 0, in, ch, 0, len);
    juce::MidiBuffer midi;
    for (int s = 0; s < work.getNumSamples(); s += block)
    {
        juce::AudioBuffer<float> view(work.getArrayOfWritePointers(), 2, s, std::min(block, work.getNumSamples() - s));
        p->processBlock(view, midi);
    }

    Stats si, so;
    accumulate(si, in, 0, len);
    accumulate(so, work, lat, len);
    print("Entree", si);
    print("Sortie", so);
    std::cout << "Latence : " << lat << " ech. (" << juce::String(1000.0 * lat / sr, 2) << " ms)\n";

    juce::File outFile = juce::File::getCurrentWorkingDirectory().getChildFile(args[1]);
    outFile.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os(outFile.createOutputStream().release());
    auto writer = wav.createWriterFor(os, juce::AudioFormatWriterOptions().withSampleRate(sr).withNumChannels(2).withBitsPerSample(24));
    if (writer == nullptr) { std::cerr << "Impossible d'ecrire " << args[1] << "\n"; return 1; }
    writer->writeFromAudioSampleBuffer(work, lat, len);
    return 0;
}
