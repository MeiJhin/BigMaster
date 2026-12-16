#pragma once

// ---------------------------------------------------------------------------
// AUTO — analyse et cible (hors thread audio).
//
// Signature d'un extrait : LUFS intégré et court terme max (BS.1770), crête,
// PSR (crête − LUFS), rapport Side/Mid, corrélation, et équilibre spectral
// sur 31 bandes d'1/3 d'octave (20 Hz – 20 kHz), normalisé sur le médium
// (moyenne 250 Hz – 4 kHz = 0 dB) pour ne comparer que la FORME du spectre.
//
// Cible : fichier JSON modifiable (Documents/Big Master/Cibles/*.json).
// La cible « Commerciale » par défaut est une approximation documentée de
// masters modernes (rap / pop) : on n'a pas la base de données de l'original.
// ---------------------------------------------------------------------------

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include "../DSP/Meters.h"
#include <array>

namespace bm::autom
{
    inline constexpr int kBands = 31;
    inline constexpr std::array<float, kBands> kBandHz { 20, 25, 31.5f, 40, 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630,
                                                         800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000, 10000,
                                                         12500, 16000, 20000 };
    // Repères dans la grille : grave 40–100 Hz, médium de référence 250 Hz–4 kHz, air 8–16 kHz
    // Caractère de l'AUTO : comment la poussée de volume se répartit entre Clip et Limiter.
    enum class Character { balanced = 0, clean = 1, punch = 2 };
    inline juce::String characterName(Character c)
    {
        return c == Character::clean ? juce::String("Clean") : (c == Character::punch ? juce::String("Punch") : juce::String::fromUTF8("Équilibré"));
    }

    inline constexpr int kLowFrom = 3, kLowTo = 7, kMidFrom = 11, kMidTo = 23, kAirFrom = 26, kAirTo = 29;

    struct Signature
    {
        bool  valid = false;
        float lufsI = -100.0f, lufsSMax = -100.0f, peakDb = -100.0f, psr = 0.0f;
        float sideToMidDb = -100.0f, correlation = 1.0f;
        std::array<float, kBands> bandsDb {};

        float meanBands(int from, int to) const
        {
            float s = 0.0f;
            for (int i = from; i <= to; ++i) s += bandsDb[static_cast<size_t>(i)];
            return s / static_cast<float>(to - from + 1);
        }
        // Rugosité : écart RMS du spectre à sa version lissée (±2 bandes), 63 Hz – 10 kHz.
        float roughness() const
        {
            double e = 0.0; int n = 0;
            for (int i = 5; i <= 27; ++i)
            {
                float sm = 0.0f;
                for (int d = -2; d <= 2; ++d) sm += bandsDb[static_cast<size_t>(i + d)];
                const float dev = bandsDb[static_cast<size_t>(i)] - sm / 5.0f;
                e += dev * dev; ++n;
            }
            return static_cast<float>(std::sqrt(e / n));
        }
    };

    // Analyse [start, start + len) d'un tampon stéréo.
    inline Signature analyse(const juce::AudioBuffer<float>& b, double sr, int start = 0, int len = -1)
    {
        Signature s;
        if (b.getNumChannels() < 2) return s;
        if (len < 0) len = b.getNumSamples() - start;
        len = std::min(len, b.getNumSamples() - start);
        if (len < static_cast<int>(sr * 0.5)) return s;
        const float* L = b.getReadPointer(0, start);
        const float* R = b.getReadPointer(1, start);

        // Volume
        LoudnessMeter m;
        m.prepare(sr);
        for (int i = 0; i < len; i += 512)
        {
            const int n = std::min(512, len - i);
            m.process(L + i, R + i, n);
            if (i >= static_cast<int>(sr * 2.9)) s.lufsSMax = std::max(s.lufsSMax, m.getShortTerm());
        }
        s.lufsI = m.getIntegrated();
        if (s.lufsSMax < -99.0f) s.lufsSMax = m.getShortTerm();

        // Crête, Mid/Side, corrélation
        double em = 0, es = 0, lr = 0, ll = 0, rr = 0;
        float pk = 0.0f;
        for (int i = 0; i < len; ++i)
        {
            const double l = L[i], r = R[i];
            pk = std::max(pk, static_cast<float>(std::max(std::abs(l), std::abs(r))));
            em += 0.25 * (l + r) * (l + r);
            es += 0.25 * (l - r) * (l - r);
            lr += l * r; ll += l * l; rr += r * r;
        }
        s.peakDb = gainToDb(pk, -100.0f);
        s.psr = s.lufsI > -70.0f ? s.peakDb - s.lufsI : 0.0f;
        s.sideToMidDb = em > 1e-12 ? static_cast<float>(10.0 * std::log10((es + 1e-12) / em)) : -100.0f;
        s.correlation = (ll > 1e-12 && rr > 1e-12) ? static_cast<float>(lr / std::sqrt(ll * rr)) : 1.0f;

        // Spectre moyen : FFT 8192, fenêtre de Hann, recouvrement 50 %, puissance L + R
        constexpr int order = 13, N = 1 << order;
        juce::dsp::FFT fft(order);
        std::vector<float> win(N), buf(2 * N);
        for (int i = 0; i < N; ++i) win[static_cast<size_t>(i)] = 0.5f - 0.5f * std::cos(2.0f * juce::MathConstants<float>::pi * i / N);
        std::vector<double> power(N / 2 + 1, 0.0);
        int frames = 0;
        for (int pos = 0; pos + N <= len; pos += N / 2)
        {
            for (const float* ch : { L, R })
            {
                for (int i = 0; i < N; ++i) buf[static_cast<size_t>(i)] = ch[pos + i] * win[static_cast<size_t>(i)];
                std::fill(buf.begin() + N, buf.end(), 0.0f);
                fft.performFrequencyOnlyForwardTransform(buf.data());
                for (int k = 0; k <= N / 2; ++k) power[static_cast<size_t>(k)] += static_cast<double>(buf[static_cast<size_t>(k)]) * buf[static_cast<size_t>(k)];
            }
            ++frames;
        }
        if (frames == 0) return s;
        for (int bnd = 0; bnd < kBands; ++bnd)
        {
            const double lo = kBandHz[static_cast<size_t>(bnd)] * std::pow(2.0, -1.0 / 6.0);
            const double hi = kBandHz[static_cast<size_t>(bnd)] * std::pow(2.0, 1.0 / 6.0);
            double e = 0.0;
            const int k0 = std::max(1, static_cast<int>(std::ceil(lo * N / sr)));
            const int k1 = std::min(N / 2, static_cast<int>(std::floor(hi * N / sr)));
            for (int k = k0; k <= k1; ++k) e += power[static_cast<size_t>(k)];
            if (k1 < k0)                                           // bande plus étroite qu'une case FFT
            {
                const int k = std::clamp(static_cast<int>(std::lround(kBandHz[static_cast<size_t>(bnd)] * N / sr)), 1, N / 2);
                e = power[static_cast<size_t>(k)] * (hi - lo) / (sr / N);
            }
            s.bandsDb[static_cast<size_t>(bnd)] = static_cast<float>(10.0 * std::log10(e / frames + 1e-20));
        }
        const float ref = s.meanBands(kMidFrom, kMidTo);
        for (auto& v : s.bandsDb) v -= ref;
        s.valid = s.lufsI > -70.0f;
        return s;
    }

    // -----------------------------------------------------------------------
    // Cible
    // -----------------------------------------------------------------------
    struct Target
    {
        juce::String name { "Commerciale" };
        float lufsShort = -9.0f;        // volume visé (LUFS court terme sur le passage fort)
        float psr = 8.0f;               // info : crête − LUFS attendu
        float sideToMidDb = -14.0f;     // largeur visée (Side 14 dB sous le Mid ; masters mesurés : −12 à −23)
        float ceilingDb = -0.3f;        // plafond (TP coupé)
        std::array<float, kBands> bandsDb {};

        // Courbe moyenne d'un master moderne, par 1/3 d'octave, en dB relatifs. Calibrée (2026-12-16) sur
        // 6 passages masterisés de styles différents (rap, trap, pop, rock) : grave 40–100 Hz ≈ +12 dB et
        // air 8–16 kHz ≈ −6 dB par rapport au médium 250 Hz–4 kHz, pente ≈ −2,5 dB/octave dans le médium.
        static Target commercial()
        {
            Target t;
            const float curve[kBands] = { -10.0f, -3.0f, 4.0f, 9.0f, 13.0f, 14.0f, 12.0f, 10.0f, 9.0f, 7.5f, 6.0f, 5.0f, 5.0f,
                                          4.0f, 2.5f, 1.5f, 1.0f, 0.0f, -1.2f, -2.5f, -3.5f, -4.5f, -5.0f, -5.5f,
                                          -5.5f, -4.0f, -3.0f, -4.0f, -6.0f, -12.0f, -24.0f };
            for (int i = 0; i < kBands; ++i) t.bandsDb[static_cast<size_t>(i)] = curve[i];
            t.normalise();
            return t;
        }

        static Target fromSignature(const Signature& s, const juce::String& name)
        {
            Target t;
            t.name = name;
            t.lufsShort = std::clamp(s.lufsSMax, -20.0f, -5.0f);
            t.psr = s.psr;
            t.sideToMidDb = std::clamp(s.sideToMidDb, -25.0f, -4.0f);
            t.ceilingDb = std::clamp(s.peakDb, -1.5f, -0.1f);
            t.bandsDb = s.bandsDb;
            return t;
        }

        void normalise()
        {
            float ref = 0.0f;
            for (int i = kMidFrom; i <= kMidTo; ++i) ref += bandsDb[static_cast<size_t>(i)];
            ref /= static_cast<float>(kMidTo - kMidFrom + 1);
            for (auto& v : bandsDb) v -= ref;
        }

        float meanBands(int from, int to) const
        {
            float s = 0.0f;
            for (int i = from; i <= to; ++i) s += bandsDb[static_cast<size_t>(i)];
            return s / static_cast<float>(to - from + 1);
        }

        juce::String toJson() const
        {
            auto* o = new juce::DynamicObject();
            o->setProperty("name", name);
            o->setProperty("description", juce::String::fromUTF8("Cible AUTO de Big Master. lufsShort : volume visé sur le passage fort (LUFS). "
                                          "psr : crête moins LUFS (info). sideToMidDb : largeur (Side par rapport au Mid, dB). "
                                          "ceilingDb : plafond. spectrumDb : forme du spectre par 1/3 d'octave (dB relatifs, "
                                          "seule la forme compte). Modifiez les valeurs puis relancez AUTO."));
            o->setProperty("lufsShort", lufsShort);
            o->setProperty("psr", psr);
            o->setProperty("sideToMidDb", sideToMidDb);
            o->setProperty("ceilingDb", ceilingDb);
            juce::Array<juce::var> hz, db;
            for (int i = 0; i < kBands; ++i)
            {
                hz.add(static_cast<double>(kBandHz[static_cast<size_t>(i)]));
                db.add(std::round(bandsDb[static_cast<size_t>(i)] * 10.0) / 10.0);
            }
            o->setProperty("spectrumHz", hz);
            o->setProperty("spectrumDb", db);
            return juce::JSON::toString(juce::var(o), false);
        }

        static bool fromJson(const juce::String& text, Target& t)
        {
            const auto v = juce::JSON::parse(text);
            if (! v.isObject()) return false;
            Target r = commercial();
            r.name = v.getProperty("name", r.name).toString();
            r.lufsShort = std::clamp(static_cast<float>(static_cast<double>(v.getProperty("lufsShort", r.lufsShort))), -24.0f, -4.0f);
            r.psr = static_cast<float>(static_cast<double>(v.getProperty("psr", r.psr)));
            r.sideToMidDb = std::clamp(static_cast<float>(static_cast<double>(v.getProperty("sideToMidDb", r.sideToMidDb))), -30.0f, 0.0f);
            r.ceilingDb = std::clamp(static_cast<float>(static_cast<double>(v.getProperty("ceilingDb", r.ceilingDb))), -3.0f, -0.1f);
            if (auto* arr = v.getProperty("spectrumDb", {}).getArray(); arr != nullptr && arr->size() == kBands)
                for (int i = 0; i < kBands; ++i) r.bandsDb[static_cast<size_t>(i)] = static_cast<float>(static_cast<double>((*arr)[i]));
            r.normalise();
            t = r;
            return true;
        }
    };
}
