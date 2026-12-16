#pragma once

// ---------------------------------------------------------------------------
// AUTO — moteur d'optimisation (thread séparé, jamais le thread audio).
//
// 1. Réglage de départ déduit de l'extrait capturé comparé à la cible
//    (gain d'entrée, Spectral selon la rugosité du spectre, Glue/Detail selon
//    la dynamique, Bass/Air selon l'équilibre grave/aigu, Width selon l'image).
// 2. Itérations hors ligne : une copie cachée du plug-in traite l'extrait avec
//    le réglage, on mesure le résultat, on corrige (volume, grave, air, image),
//    jusqu'à 8 passes ou convergence.
// La chaîne simulée est la vraie (mêmes modules), en Spectral LL (même amplitude
// que HQ) et sans Match ni Monitor (rendu hors ligne).
// ---------------------------------------------------------------------------

#include <juce_audio_formats/juce_audio_formats.h>
#include "AutoAnalysis.h"
#include "../PluginProcessor.h"
#include <map>

namespace bm::autom
{
    using Settings = std::map<juce::String, float>;

    struct Result
    {
        bool ok = false;
        juce::String message;           // explication en cas d'échec
        Settings settings;
        Signature input, output;
        int passes = 0;
    };

    // Processeur caché pour la simulation (sans timer, sans réglage par défaut utilisateur).
    inline std::unique_ptr<BigMasterAudioProcessor> makeOfflineProcessor()
    {
        const bool saved = BigMasterAudioProcessor::loadUserDefaultOnCreate;
        BigMasterAudioProcessor::loadUserDefaultOnCreate = false;
        auto p = std::make_unique<BigMasterAudioProcessor>();
        BigMasterAudioProcessor::loadUserDefaultOnCreate = saved;
        p->prepareForOfflineUse();
        return p;
    }

    inline void applySettings(BigMasterAudioProcessor& p, const Settings& s)
    {
        auto& apvts = p.getAPVTS();
        for (const auto& [id, v] : s)
            if (auto* prm = apvts.getParameter(id))
                prm->setValueNotifyingHost(prm->convertTo0to1(v));
    }

    // Traite l'extrait (pré-roulage de 3 s pour que les modules adaptatifs se calent) et renvoie la sortie.
    inline juce::AudioBuffer<float> simulate(BigMasterAudioProcessor& p, const juce::AudioBuffer<float>& in, double sr,
                                             const Settings& s, const std::atomic<bool>* cancel = nullptr)
    {
        applySettings(p, s);
        constexpr int block = 512;
        p.setNonRealtime(true);
        p.prepareToPlay(sr, block);
        p.updateLatencyNow();
        const int n = in.getNumSamples();
        const int pre = std::min(n, static_cast<int>(sr * 3.0));
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> tmp(2, block);
        for (int start = 0; start < pre; start += block)
        {
            const int len = std::min(block, pre - start);
            for (int ch = 0; ch < 2; ++ch) tmp.copyFrom(ch, 0, in, ch, start, len);
            juce::AudioBuffer<float> view(tmp.getArrayOfWritePointers(), 2, 0, len);
            p.processBlock(view, midi);
        }
        juce::AudioBuffer<float> out(in);
        for (int start = 0; start < n; start += block)
        {
            if (cancel != nullptr && cancel->load()) break;
            juce::AudioBuffer<float> view(out.getArrayOfWritePointers(), 2, start, std::min(block, n - start));
            p.processBlock(view, midi);
        }
        return out;
    }

    inline float rnd1(float v) { return std::round(v * 10.0f) / 10.0f; }

    // Optimisation complète. `cap` = entrée BRUTE (avant le gain d'entrée), stéréo.
    // `keep` = réglages de l'utilisateur à conserver tels quels (filtres, Limiter Clean/TP, caractère…).
    // `simProc` : copie cachée créée sur le thread message (makeOfflineProcessor) ; nullptr = créée ici.
    inline Result optimise(const juce::AudioBuffer<float>& cap, double sr, const Target& target, const Settings& keep,
                           const std::atomic<bool>* cancel = nullptr, std::atomic<float>* progress = nullptr,
                           BigMasterAudioProcessor* simProc = nullptr, Character character = Character::balanced)
    {
        Result r;
        r.input = analyse(cap, sr);
        if (! r.input.valid)
        {
            r.message = "Pas assez de signal dans la capture.";
            return r;
        }
        const auto& in = r.input;

        Settings s = keep;
        // Modules tous actifs, écoute neutre
        for (auto* id : { BMParamIDs::spectralOn, BMParamIDs::compOn, BMParamIDs::analogOn, BMParamIDs::stereoOn,
                          BMParamIDs::eqOn, BMParamIDs::clipOn, BMParamIDs::limOn, BMParamIDs::lowMono })
            s[id] = 1.0f;
        s[BMParamIDs::bypass] = 0.0f;
        s[BMParamIDs::match] = 0.0f;
        s[BMParamIDs::monitor] = 0.0f;
        s[BMParamIDs::spectralHQ] = 0.0f;           // simulation en LL (même amplitude) ; on rend la valeur de l'utilisateur à la fin
        s[BMParamIDs::compOut] = 0.0f;

        // --- Réglage de départ ---
        s[BMParamIDs::inputGain] = std::clamp(BigMasterAudioProcessor::kAutoInputTargetLufs - in.lufsI, -12.0f, 12.0f);
        s[BMParamIDs::spectralAmt] = std::clamp(25.0f + 18.0f * in.roughness(), 30.0f, 80.0f);
        const float psrIn = in.peakDb - in.lufsSMax;                 // dynamique du passage fort
        s[BMParamIDs::glue] = std::clamp(35.0f + 4.0f * (psrIn - 10.0f), 25.0f, 70.0f);
        s[BMParamIDs::detail] = std::clamp(55.0f - 3.0f * (psrIn - 12.0f), 35.0f, 80.0f);
        s[BMParamIDs::color] = 40.0f;
        const float dLow = in.meanBands(kLowFrom, kLowTo) - target.meanBands(kLowFrom, kLowTo);
        const float dAir = in.meanBands(kAirFrom, kAirTo) - target.meanBands(kAirFrom, kAirTo);
        auto dead1 = [](float e) { return e > 1.0f ? e - 1.0f : (e < -1.0f ? e + 1.0f : 0.0f); };
        s[BMParamIDs::bass] = std::clamp(-0.7f * dead1(dLow), -4.0f, 4.0f);
        s[BMParamIDs::air]  = std::clamp(-0.7f * dead1(dAir), -4.0f, 5.0f);
        // Image : on élargit un mix trop étroit (jusqu'à 62 %), on ne resserre que si la compatibilité mono est en danger.
        const bool canWiden = in.correlation > 0.3f;
        const float wMin = in.correlation < 0.2f ? 40.0f : 50.0f, wMax = canWiden ? 62.0f : 50.0f;
        float width = 50.0f * std::pow(10.0f, std::clamp(target.sideToMidDb - in.sideToMidDb, -6.0f, 6.0f) / 20.0f);
        s[BMParamIDs::width] = std::clamp(width, wMin, wMax);
        float push = 4.0f;                                           // poussée totale Clip + Limiter (dB)
        // Caractère. La poussée totale (Clip + Limiter) est souvent petite (2–4 dB) une fois l'Input réglé,
        // donc un simple partage ne s'entend pas : chaque caractère décale aussi le Clip d'un écart fixe,
        // compensé par le Limiter (même volume final), et retouche la dynamique.
        //  - Clean  : Clip −2 dB sous sa part, Glue +10, Detail −10, Color −15 → le limiteur fait le travail, son lisse.
        //  - Punch  : Clip +4 dB au-dessus de sa part, Detail +15, Glue −10, Color +10 → crêtes arrondies par le
        //             clipper (plus de densité et d'impact), transitoires des passages calmes remontées.
        const float clipShare = character == Character::clean ? 0.15f : (character == Character::punch ? 0.6f : 0.4f);
        const float clipBias  = character == Character::clean ? -2.0f : (character == Character::punch ? 4.0f : 0.0f);
        const float clipMax   = character == Character::clean ? 2.0f : (character == Character::punch ? 10.0f : 6.0f);
        if (character == Character::punch)
        {
            s[BMParamIDs::detail] = std::min(90.0f, s[BMParamIDs::detail] + 15.0f);
            s[BMParamIDs::glue]   = std::max(15.0f, s[BMParamIDs::glue] - 10.0f);
            s[BMParamIDs::color]  = 50.0f;
        }
        if (character == Character::clean)
        {
            s[BMParamIDs::glue]   = std::min(80.0f, s[BMParamIDs::glue] + 10.0f);
            s[BMParamIDs::detail] = std::max(20.0f, s[BMParamIDs::detail] - 10.0f);
            s[BMParamIDs::color]  = 25.0f;
        }
        auto setPush = [&s, clipShare, clipBias, clipMax](float p)
        {
            const float c = std::clamp(clipShare * p + clipBias, -4.0f, clipMax);
            s[BMParamIDs::clipGain] = c;
            s[BMParamIDs::limGain] = std::clamp(p - c, -12.0f, 12.0f);
        };
        setPush(push);

        // --- Itérations ---
        std::unique_ptr<BigMasterAudioProcessor> owned;
        if (simProc == nullptr) { owned = makeOfflineProcessor(); simProc = owned.get(); }
        auto& sim = *simProc;
        constexpr int maxPasses = 8;
        Settings best = s;
        float bestScore = 1.0e9f;
        Signature bestOut;
        for (int pass = 0; pass < maxPasses; ++pass)
        {
            if (cancel != nullptr && cancel->load()) { r.message = juce::String::fromUTF8("Annulé."); return r; }
            const auto out = analyse(simulate(sim, cap, sr, s, cancel), sr);
            r.passes = pass + 1;
            if (progress != nullptr) progress->store(static_cast<float>(pass + 1) / maxPasses);
            if (! out.valid) break;

            const float eLoud = target.lufsShort - out.lufsSMax;
            // Zone morte de 1 dB : un équilibre déjà proche de la cible n'est pas retouché
            auto dead = [](float e) { return e > 1.0f ? e - 1.0f : (e < -1.0f ? e + 1.0f : 0.0f); };
            const float eLow = dead(out.meanBands(kLowFrom, kLowTo) - target.meanBands(kLowFrom, kLowTo));
            const float eAir = dead(out.meanBands(kAirFrom, kAirTo) - target.meanBands(kAirFrom, kAirTo));
            const float eWide = target.sideToMidDb - out.sideToMidDb;
            const float score = std::abs(eLoud) + 0.5f * std::abs(eLow) + 0.5f * std::abs(eAir)
                              + (canWiden ? 0.2f * std::abs(eWide) : 0.0f);
            if (score < bestScore) { bestScore = score; best = s; bestOut = out; }
            if (std::abs(eLoud) < 0.3f && std::abs(eLow) < 0.3f && std::abs(eAir) < 0.3f) break;

            // Corrections (le volume converge vite : le limiteur est presque linéaire en LUFS une fois saturé)
            push = std::clamp(push + 0.9f * eLoud, -6.0f, 18.0f);
            setPush(push);
            s[BMParamIDs::bass] = std::clamp(s[BMParamIDs::bass] - 0.7f * eLow, -6.0f, 6.0f);
            s[BMParamIDs::air]  = std::clamp(s[BMParamIDs::air]  - 0.7f * eAir, -6.0f, 7.0f);
            if (canWiden)
                s[BMParamIDs::width] = std::clamp(s[BMParamIDs::width] * std::pow(10.0f, std::clamp(0.6f * eWide, -3.0f, 3.0f) / 20.0f),
                                                  wMin, wMax);
        }
        if (bestScore >= 1.0e9f) { r.message = "Simulation impossible."; return r; }

        // Arrondi pour l'affichage et HQ rendu à l'utilisateur
        for (auto* id : { BMParamIDs::inputGain, BMParamIDs::spectralAmt, BMParamIDs::glue, BMParamIDs::detail, BMParamIDs::color,
                          BMParamIDs::width, BMParamIDs::bass, BMParamIDs::air, BMParamIDs::clipGain, BMParamIDs::limGain })
            best[id] = rnd1(best[id]);
        if (auto it = keep.find(BMParamIDs::spectralHQ); it != keep.end()) best[BMParamIDs::spectralHQ] = it->second;
        best.erase(BMParamIDs::bypass);
        best.erase(BMParamIDs::match);
        best.erase(BMParamIDs::monitor);

        r.settings = best;
        r.output = bestOut;
        r.ok = true;
        return r;
    }

    // -----------------------------------------------------------------------
    // Morceau de référence : on cherche les 10 s les plus fortes, on en tire une cible.
    // -----------------------------------------------------------------------
    inline bool targetFromReferenceFile(const juce::File& f, Target& t, juce::String& err, const std::atomic<bool>* cancel = nullptr)
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(f));
        if (rd == nullptr) { err = "Format non reconnu (WAV, AIFF, FLAC, MP3)."; return false; }
        const double sr = rd->sampleRate;
        const auto total = rd->lengthInSamples;
        if (sr < 8000.0 || total < static_cast<juce::int64>(sr * 5)) { err = "Fichier trop court (5 s minimum)."; return false; }

        // 1er passage : LUFS court terme chaque seconde
        LoudnessMeter m;
        m.prepare(sr);
        const int hop = static_cast<int>(sr);
        juce::AudioBuffer<float> buf(2, hop);
        std::vector<float> st;
        for (juce::int64 pos = 0; pos < total; pos += hop)
        {
            if (cancel != nullptr && cancel->load()) { err = juce::String::fromUTF8("Annulé."); return false; }
            const int len = static_cast<int>(std::min<juce::int64>(hop, total - pos));
            buf.clear();
            rd->read(&buf, 0, len, pos, true, true);
            if (rd->numChannels == 1) buf.copyFrom(1, 0, buf, 0, 0, len);
            m.process(buf.getReadPointer(0), buf.getReadPointer(1), len);
            st.push_back(m.getShortTerm());
        }
        // Fenêtre de 10 s la plus forte (moyenne des valeurs court terme)
        const int win = std::min(10, static_cast<int>(st.size()));
        int bestEnd = win - 1;
        float bestMean = -1.0e9f;
        for (int e = std::max(3, win - 1); e < static_cast<int>(st.size()); ++e)
        {
            float sum = 0.0f;
            const int from = std::max(0, e - win + 1);
            for (int k = from; k <= e; ++k) sum += st[static_cast<size_t>(k)];
            const float mean = sum / static_cast<float>(e - from + 1);
            if (mean > bestMean) { bestMean = mean; bestEnd = e; }
        }
        const juce::int64 start = std::max<juce::int64>(0, static_cast<juce::int64>(bestEnd + 1 - win) * hop);
        const int len = static_cast<int>(std::min<juce::int64>(static_cast<juce::int64>(win) * hop, total - start));
        juce::AudioBuffer<float> seg(2, len);
        seg.clear();
        rd->read(&seg, 0, len, start, true, true);
        if (rd->numChannels == 1) seg.copyFrom(1, 0, seg, 0, 0, len);
        const auto sig = analyse(seg, sr);
        if (! sig.valid) { err = "Le morceau est silencieux."; return false; }
        t = Target::fromSignature(sig, juce::String::fromUTF8("Réf : ") + f.getFileNameWithoutExtension());
        return true;
    }

    // Début (en échantillons) de la fenêtre de `seconds` la plus forte d'un tampon (LUFS court terme par seconde).
    inline int loudestWindowStart(const juce::AudioBuffer<float>& b, double sr, double seconds)
    {
        const int n = b.getNumSamples(), hop = static_cast<int>(sr), win = static_cast<int>(seconds);
        if (n <= static_cast<int>(sr * seconds)) return 0;
        LoudnessMeter m;
        m.prepare(sr);
        std::vector<float> st;
        for (int pos = 0; pos + hop <= n; pos += hop)
        {
            m.process(b.getReadPointer(0, pos), b.getReadPointer(1, pos), hop);
            st.push_back(m.getShortTerm());
        }
        int bestEnd = win - 1;
        float bestMean = -1.0e9f;
        for (int e = win - 1; e < static_cast<int>(st.size()); ++e)
        {
            float sum = 0.0f;
            for (int k = e - win + 1; k <= e; ++k) sum += st[static_cast<size_t>(k)];
            if (sum > bestMean) { bestMean = sum; bestEnd = e; }
        }
        return std::clamp((bestEnd + 1 - win) * hop, 0, n - static_cast<int>(sr * seconds));
    }

    // Dossier des cibles JSON (Documents/Big Master/Cibles)
    inline juce::File targetsFolder()
    {
        return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(JucePlugin_Name).getChildFile("Cibles");
    }
}
