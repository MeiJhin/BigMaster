#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

// Texte accentué : "Réglage"_u. Les sources sont en UTF-8, mais juce::String("…") lit de l'ASCII
// (les accents s'afficheraient « Ã© ») : tout texte non ASCII passe par ce suffixe.
inline juce::String operator""_u(const char* s, std::size_t n) { return juce::String::fromUTF8(s, static_cast<int>(n)); }

// ---------------------------------------------------------------------------
// Tous les paramètres de Big Master. Les identifiants sont figés : les changer
// casserait les sessions et les automations existantes.
// ---------------------------------------------------------------------------
namespace BMParamIDs
{
    // Barre du haut
    inline constexpr const char* inputGain   = "inputGain";
    inline constexpr const char* lowCut      = "lowCut";
    inline constexpr const char* highCut     = "highCut";
    inline constexpr const char* bypass      = "bypass";
    inline constexpr const char* match       = "match";

    // Modules
    inline constexpr const char* spectralOn  = "spectralOn";
    inline constexpr const char* spectralAmt = "spectralAmount";
    inline constexpr const char* spectralHQ  = "spectralHQ";

    inline constexpr const char* compOn      = "compOn";
    inline constexpr const char* glue        = "glue";
    inline constexpr const char* detail      = "detail";
    inline constexpr const char* compOut     = "compOut";

    inline constexpr const char* analogOn    = "analogOn";
    inline constexpr const char* color       = "color";

    inline constexpr const char* stereoOn    = "stereoOn";
    inline constexpr const char* width       = "width";
    inline constexpr const char* lowMono     = "lowMono";

    inline constexpr const char* eqOn        = "eqOn";
    inline constexpr const char* bass        = "bass";
    inline constexpr const char* air         = "air";

    inline constexpr const char* clipOn      = "clipOn";
    inline constexpr const char* clipGain    = "clipGain";

    inline constexpr const char* limOn       = "limiterOn";
    inline constexpr const char* limGain     = "limiterGain";
    inline constexpr const char* limClean    = "limiterClean";
    inline constexpr const char* limTP       = "limiterTP";

    // Écoute / options
    inline constexpr const char* monitor     = "monitor";
    inline constexpr const char* analogOS    = "analogOversampling";
    inline constexpr const char* analogModel = "analogModel";   // caractère ANALOG : WARM / BASS / PUNCH / ADAPT
}

namespace BMChoices
{
    inline const juce::StringArray lowCut  { "OFF", "12 Hz", "18 Hz", "24 Hz", "30 Hz", "36 Hz", "43 Hz", "54 Hz" };
    inline constexpr float lowCutHz[]      { 0.0f, 12.0f, 18.0f, 24.0f, 30.0f, 36.0f, 43.0f, 54.0f };
    inline constexpr int   lowCutDefault   = 2;

    inline const juce::StringArray highCut { "7.5 kHz", "9 kHz", "11.1 kHz", "12.5 kHz", "18 kHz", "28 kHz", "OFF" };
    inline constexpr float highCutHz[]     { 7500.0f, 9000.0f, 11100.0f, 12500.0f, 18000.0f, 28000.0f, 0.0f };
    inline constexpr int   highCutDefault  = 5;

    inline const juce::StringArray monitor { "None", "Mono", "Sides", "Laptop", "Smartphone", "Car", "Home Cinema" };
    inline const juce::StringArray analogOS { "x2", "x4" };
    inline const juce::StringArray analogModel { "WARM", "BASS", "PUNCH", "ADAPT" };
}

namespace BMParams
{
    inline juce::String formatDb(float v, int)       { return (v > 0.0f ? "+" : "") + juce::String(v, 1) + " dB"; }
    inline juce::String formatPercent(float v, int)  { return juce::String(juce::roundToInt(v)) + " %"; }

    inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
    {
        using namespace BMParamIDs;
        using PF = juce::AudioParameterFloat;
        using PB = juce::AudioParameterBool;
        using PC = juce::AudioParameterChoice;
        using Attr = juce::AudioParameterFloatAttributes;

        std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

        auto db = [&](const char* id, const char* name, float lo, float hi, float def)
        {
            p.push_back(std::make_unique<PF>(juce::ParameterID { id, 1 }, name,
                                             juce::NormalisableRange<float>(lo, hi, 0.1f), def,
                                             Attr().withLabel("dB").withStringFromValueFunction(formatDb)));
        };
        auto pct = [&](const char* id, const char* name, float def)
        {
            p.push_back(std::make_unique<PF>(juce::ParameterID { id, 1 }, name,
                                             juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), def,
                                             Attr().withLabel("%").withStringFromValueFunction(formatPercent)));
        };
        auto onOff = [&](const char* id, const char* name, bool def)
        {
            p.push_back(std::make_unique<PB>(juce::ParameterID { id, 1 }, name, def));
        };

        db(inputGain, "Input", -12.0f, 12.0f, 0.0f);
        p.push_back(std::make_unique<PC>(juce::ParameterID { lowCut, 1 },  "Low Cut",  BMChoices::lowCut,  BMChoices::lowCutDefault));
        p.push_back(std::make_unique<PC>(juce::ParameterID { highCut, 1 }, "High Cut", BMChoices::highCut, BMChoices::highCutDefault));
        onOff(bypass, "Bypass", false);
        onOff(match,  "Match",  false);

        onOff(spectralOn, "Spectral On", true);
        pct  (spectralAmt, "Spectral Amount", 0.0f);
        onOff(spectralHQ, "Spectral High Quality", false);

        onOff(compOn, "Comp On", true);
        pct  (glue,   "Glue",   0.0f);
        pct  (detail, "Detail", 0.0f);
        db   (compOut, "Comp Out", -6.0f, 6.0f, 0.0f);

        onOff(analogOn, "Analog On", true);
        pct  (color, "Color", 10.0f);

        onOff(stereoOn, "Stereo On", true);
        pct  (width, "Width", 50.0f);
        onOff(lowMono, "Low Mono", true);

        onOff(eqOn, "EQ On", true);
        db   (bass, "Bass", -9.0f, 9.0f, 0.0f);
        db   (air,  "Air",  -9.0f, 9.0f, 0.0f);

        onOff(clipOn, "Clip On", true);
        db   (clipGain, "Clip Gain", -12.0f, 12.0f, 0.0f);

        onOff(limOn, "Limiter On", true);
        db   (limGain, "Limiter Gain", -12.0f, 12.0f, 0.0f);
        onOff(limClean, "Limiter Clean", false);
        onOff(limTP, "Limiter True Peak", true);   // On par défaut depuis 2026-12-17 (crêtes réelles sous 0 dBTP, masters rap forts)

        p.push_back(std::make_unique<PC>(juce::ParameterID { monitor, 1 },  "Monitor", BMChoices::monitor, 0));
        p.push_back(std::make_unique<PC>(juce::ParameterID { analogOS, 1 }, "Analog Oversampling", BMChoices::analogOS, 0));
        p.push_back(std::make_unique<PC>(juce::ParameterID { analogModel, 1 }, "Analog Model", BMChoices::analogModel, 3));

        return { p.begin(), p.end() };
    }
}
