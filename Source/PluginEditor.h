#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "GUI/BigMasterLookAndFeel.h"
#include "GUI/Widgets.h"
#include "GUI/MetersPanel.h"
#include "GUI/AutoPanel.h"

// Bouton à deux lignes (titre + valeur), style cellule de mesure — utilisé pour Monitor.
class ValueButton final : public juce::Button
{
public:
    explicit ValueButton(juce::String t) : juce::Button(t), title(std::move(t)) {}
    void setValueText(const juce::String& v) { if (v != value) { value = v; repaint(); } }
    void paintButton(juce::Graphics& g, bool highlighted, bool) override;
private:
    juce::String title, value;
};

class BigMasterAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                            private juce::Timer
{
public:
    explicit BigMasterAudioProcessorEditor(BigMasterAudioProcessor&);
    ~BigMasterAudioProcessorEditor() override;

    void paint(juce::Graphics&) override {}
    void resized() override;

    static constexpr int kBaseWidth  = 680;
    static constexpr int kBaseHeight = 920;

    // Lit la télémétrie et met à jour l'affichage (appelé à 60 Hz ; public pour l'outil de maquette).
    void refreshFromTelemetry();
    // Ouvre / ferme la fenêtre Meters (public pour l'outil de maquette).
    void setMetersVisible(bool visible);
    // Ouvre / ferme l'écran AUTO (public pour l'outil de maquette).
    void setAutoPanelVisible(bool visible);

private:
    // Le canevas porte tout le dessin à l'échelle 1 ; il est agrandi d'un bloc par une transformation.
    struct Canvas final : public juce::Component
    {
        explicit Canvas(BigMasterAudioProcessorEditor& o) : owner(o) {}
        void paint(juce::Graphics& g) override { owner.paintCanvas(g); }
        void paintOverChildren(juce::Graphics& g) override { owner.paintCanvasOver(g); }
        void mouseDown(const juce::MouseEvent& e) override { owner.canvasMouseDown(e); }
        void mouseMove(const juce::MouseEvent& e) override { owner.canvasMouseMove(e); }
        BigMasterAudioProcessorEditor& owner;
    };

    void timerCallback() override { refreshFromTelemetry(); }
    void paintCanvas(juce::Graphics&);
    void paintCanvasOver(juce::Graphics&);
    void canvasMouseDown(const juce::MouseEvent&);
    void canvasMouseMove(const juce::MouseEvent&);
    void layoutCanvas();

    void showFilterMenu();
    void showMainMenu();
    void showMonitorMenu();
    void showPresetMenu();
    void showSavePresetDialog();
    void onAutoButton();
    void refreshTopBar();
    void setParam(const char* id, float plainValue);
    bool paramOn(const char* id) const;
    void notYet(juce::Component& c, const juce::String& step);

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    BigMasterAudioProcessor& proc;
    BigMasterLookAndFeel lnf;
    Canvas canvas { *this };
    juce::TooltipWindow tooltips { this, 500 };

    // --- Barre du haut ---
    LabeledKnob inputKnob { "INPUT", BMColors::knobActiveTop, true, false };
    juce::TextButton filterArrow, autoInputBtn { "Auto In" }, undoBtn, redoBtn, abCopyBtn { "A>B" }, presetBtn, menuBtn, autoBtn { "AUTO" };
    juce::ToggleButton aBtn { "A" }, bBtn { "B" }, bypassBtn { "Bypass" }, matchBtn { "Match" };
    InputMeter inputMeter;

    // --- Modules ---
    juce::ToggleButton spectralLed { "SPECTRAL" }, compLed { "COMP" }, analogLed { "ANALOG" }, stereoLed { "STEREO" },
                       eqLed { "EQ" }, clipLed { "CLIP" }, limLed { "LIMITER" };

    LabeledKnob spectralKnob { "AMOUNT", BMColors::spectral, false, true };
    SpectralDisplay spectralDisplay;
    juce::ToggleButton llBtn { "Low Latency" }, hqBtn { "High Quality" };

    LabeledKnob glueKnob    { "GLUE",     BMColors::comp, false, true };
    LabeledKnob detailKnob  { "DETAIL",   BMColors::comp, false, true };
    LabeledKnob compOutKnob { "COMP OUT", BMColors::comp, true,  false };
    BarMeter glueL { "L", BMColors::comp, 6.0f, true }, glueM { "M", BMColors::comp, 6.0f, true },
             glueH { "H", BMColors::comp, 6.0f, true }, detailMeter { "UP", BMColors::comp, 6.0f, false };

    LabeledKnob colorKnob { "COLOR", BMColors::analog, false, true };
    BarMeter analogMeter { "SAT", BMColors::analog, 1.0f, false };
    std::array<juce::ToggleButton, 4> analogModelBtns { juce::ToggleButton { "WARM" }, juce::ToggleButton { "BASS" },
                                                        juce::ToggleButton { "PUNCH" }, juce::ToggleButton { "ADAPT" } };

    LabeledKnob widthKnob { "WIDTH", BMColors::stereo, true, true };
    juce::ToggleButton lmBtn { "LM" };
    WidthIndicator widthIndicator;

    LabeledKnob bassKnob { "BASS", BMColors::eq, true, true };
    LabeledKnob airKnob  { "AIR",  BMColors::eq, true, true };
    juce::Rectangle<float> eqCurveRect;

    LabeledKnob clipKnob { "GAIN", BMColors::clip, true, true };
    BarMeter clipMeter { "CLIP", BMColors::clip, 6.0f, false };

    LabeledKnob limKnob { "GAIN", BMColors::limiter, true, true };
    BarMeter limMeter { "GR", BMColors::limiter, 12.0f, true };
    juce::ToggleButton clBtn { "CL" }, tpBtn { "TP" };

    // --- Barre du bas ---
    ValueButton monitorBtn { "MONITOR" };
    MetersButton metersBtn;
    ScopeAnalyser analyser;
    MetersPanel metersPanel;
    AutoPanel autoPanel { proc };
    int analyseCounter = 0;
    MetricCell lufsS { "LUFS S" }, lufsI { "LUFS I" }, peakCell { "PEAK" }, dynCell { "DYNAMICS" }, stereoCell { "STEREO" };

    std::vector<std::unique_ptr<SliderAttachment>> sliderAtts;
    std::vector<std::unique_ptr<ButtonAttachment>> buttonAtts;

    std::unique_ptr<juce::AlertWindow> saveDialog;
    juce::Path mascotMouth;
    juce::Rectangle<float> headerRect, logoRect;
    struct Strip { juce::Rectangle<float> r; juce::Colour c; juce::ToggleButton* led; };
    std::vector<Strip> strips;
    float mascotIntensity = 0.2f;
    // Animations légères (thread UI) : logo qui suit le spectre, clignement, bouche, regard, éclat.
    void updateAnimations();
    std::array<float, 64> logoBars {};
    float logoGlow = 0.0f, kickEnv = 0.0f, lastMomentary = -100.0f, sparkle = 0.0f, lookPos = 0.0f;
    int blinkFrame = -1, nextBlink = 240;
    juce::Random animRandom;
    BigMasterLookAndFeel::MascotAnim mascotAnim;
    int lastAutoStateForAnim = 0;
    int frameCounter = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BigMasterAudioProcessorEditor)
};
