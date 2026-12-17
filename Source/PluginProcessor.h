#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include "Params.h"
#include "Session.h"
#include "DSP/DSPUtils.h"
#include "DSP/ClipLimiter.h"
#include "DSP/Analog.h"
#include "DSP/Comp.h"
#include "DSP/Spectral.h"
#include "DSP/Filters.h"
#include "DSP/Stereo.h"
#include "DSP/Eq.h"
#include "DSP/Meters.h"
#include "DSP/Monitor.h"
#include "Auto/AutoAnalysis.h"
#include <thread>
#include <map>

namespace bm::autom { struct Result; }

// Pointeurs vers les valeurs brutes des paramètres (lecture relaxed dans le thread audio).
struct BMParamRefs
{
    std::atomic<float>* inputGain = nullptr;
    std::atomic<float>* bypass    = nullptr;
    std::atomic<float>* spectralHQ = nullptr;
    std::atomic<float>* limClean  = nullptr;
    std::atomic<float>* clipOn    = nullptr;
    std::atomic<float>* clipGain  = nullptr;
    std::atomic<float>* limOn     = nullptr;
    std::atomic<float>* limGain   = nullptr;
    std::atomic<float>* limTP     = nullptr;
    std::atomic<float>* analogOn  = nullptr;
    std::atomic<float>* compOn    = nullptr;
    std::atomic<float>* spectralOn = nullptr;
    std::atomic<float>* spectralAmt = nullptr;
    std::atomic<float>* glue      = nullptr;
    std::atomic<float>* detail    = nullptr;
    std::atomic<float>* compOut   = nullptr;
    std::atomic<float>* color     = nullptr;
    std::atomic<float>* analogOS  = nullptr;
    std::atomic<float>* analogModel = nullptr;
    std::atomic<float>* lowCut    = nullptr;
    std::atomic<float>* highCut   = nullptr;
    std::atomic<float>* stereoOn  = nullptr;
    std::atomic<float>* width     = nullptr;
    std::atomic<float>* lowMono   = nullptr;
    std::atomic<float>* eqOn      = nullptr;
    std::atomic<float>* bass      = nullptr;
    std::atomic<float>* air       = nullptr;
    std::atomic<float>* monitor   = nullptr;
    std::atomic<float>* match     = nullptr;

    void bind(juce::AudioProcessorValueTreeState& s)
    {
        clipOn     = s.getRawParameterValue(BMParamIDs::clipOn);
        clipGain   = s.getRawParameterValue(BMParamIDs::clipGain);
        limOn      = s.getRawParameterValue(BMParamIDs::limOn);
        limGain    = s.getRawParameterValue(BMParamIDs::limGain);
        limTP      = s.getRawParameterValue(BMParamIDs::limTP);
        analogOn   = s.getRawParameterValue(BMParamIDs::analogOn);
        compOn     = s.getRawParameterValue(BMParamIDs::compOn);
        spectralOn = s.getRawParameterValue(BMParamIDs::spectralOn);
        spectralAmt = s.getRawParameterValue(BMParamIDs::spectralAmt);
        glue       = s.getRawParameterValue(BMParamIDs::glue);
        detail     = s.getRawParameterValue(BMParamIDs::detail);
        compOut    = s.getRawParameterValue(BMParamIDs::compOut);
        color      = s.getRawParameterValue(BMParamIDs::color);
        analogOS   = s.getRawParameterValue(BMParamIDs::analogOS);
        analogModel = s.getRawParameterValue(BMParamIDs::analogModel);
        inputGain  = s.getRawParameterValue(BMParamIDs::inputGain);
        bypass     = s.getRawParameterValue(BMParamIDs::bypass);
        spectralHQ = s.getRawParameterValue(BMParamIDs::spectralHQ);
        limClean   = s.getRawParameterValue(BMParamIDs::limClean);
        lowCut     = s.getRawParameterValue(BMParamIDs::lowCut);
        highCut    = s.getRawParameterValue(BMParamIDs::highCut);
        stereoOn   = s.getRawParameterValue(BMParamIDs::stereoOn);
        width      = s.getRawParameterValue(BMParamIDs::width);
        lowMono    = s.getRawParameterValue(BMParamIDs::lowMono);
        eqOn       = s.getRawParameterValue(BMParamIDs::eqOn);
        bass       = s.getRawParameterValue(BMParamIDs::bass);
        air        = s.getRawParameterValue(BMParamIDs::air);
        monitor    = s.getRawParameterValue(BMParamIDs::monitor);
        match      = s.getRawParameterValue(BMParamIDs::match);
    }
};

// Données publiées par le thread audio pour l'UI (atomiques, jamais de verrou).
// Les crêtes sont des « maximums depuis la dernière lecture » : l'UI les remet à 0 (exchange).
struct BMTelemetry
{
    static constexpr int kSpectralBands = 24;

    std::array<std::atomic<float>, 2> inPeak  {};   // linéaire
    std::array<std::atomic<float>, 2> inRms   {};   // linéaire
    std::array<std::atomic<float>, 2> outPeak {};
    std::array<std::atomic<float>, 2> outRms  {};

    std::array<std::atomic<float>, 3> glueGrDb {};  // L / M / H (dB, positif = réduction)
    std::atomic<float> detailUpDb   { 0.0f };       // remontée Detail (dB)
    std::atomic<float> clipDb       { 0.0f };       // quantité d'écrêtage (dB)
    std::atomic<float> limGrDb      { 0.0f };       // réduction du limiteur (dB)
    std::atomic<float> analogDrive  { 0.0f };       // 0..1
    std::atomic<float> stereoWidth  { 0.5f };       // 0..1
    std::atomic<float> correlation  { 1.0f };       // -1..1
    std::array<std::atomic<float>, kSpectralBands> spectralCurveDb {};

    std::atomic<float> lufsShort    { -100.0f };
    std::atomic<float> lufsMomentary { -100.0f };
    std::atomic<float> lufsIntegrated { -100.0f };
    std::atomic<float> lra          { 0.0f };
    std::atomic<float> peakHoldDb   { -100.0f };   // maintien 3 s (dBTP si TP actif)
    std::atomic<float> psr          { 0.0f };
    std::atomic<float> meterCorrelation { 1.0f };  // lissée 0,5 s
    std::array<std::atomic<float>, 32> miniSpectrumDb {};   // rempli par l'UI (pour la maquette)

    // Historique LUFS court terme : une valeur par seconde, 20 min (tampon circulaire).
    static constexpr int kHistory = 1200;
    std::array<std::atomic<float>, kHistory> lufsHistory {};
    std::atomic<int> historyCount { 0 };            // nombre total de valeurs écrites
    std::atomic<bool> resetIntegrated { false };    // demandé par l'UI (double-clic)

    std::atomic<int>   latencySamples { 0 };
    std::atomic<float> matchGainDb  { 0.0f };       // gain appliqué par Match (dB)
};

class BigMasterAudioProcessor final : public juce::AudioProcessor,
                                      private juce::Timer
{
public:
    BigMasterAudioProcessor();
    ~BigMasterAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorParameter* getBypassParameter() const override;

    juce::AudioProcessorValueTreeState& getAPVTS() noexcept { return apvts; }
    BMTelemetry& getTelemetry() noexcept { return telemetry; }
    bm::ScopeFifo& getScopeFifo() noexcept { return scope; }

    // Latence voulue par les réglages actuels (HQ / Clean), en échantillons.
    int computeTargetLatency() const noexcept;
    // Applique tout de suite la latence voulue (thread message, ou outils hors ligne).
    void updateLatencyNow();
    double getLatencyMs() const noexcept;

    // Réglages : A/B, Undo/Redo, défaut, presets (thread message uniquement).
    BMSession& getSession() noexcept { return *session; }
    // Les outils (tests) peuvent ignorer le réglage par défaut de l'utilisateur.
    static inline bool loadUserDefaultOnCreate = true;

    // Auto Input : écoute 5 s de signal, mesure le LUFS intégré de l'entrée brute,
    // puis amène le gain d'entrée vers −11 LUFS en 1 s. Tout se décide sur le thread message.
    enum class AutoInputState { idle, listening, adjusting };
    static constexpr float kAutoInputTargetLufs = -11.0f;
    static constexpr float kAutoInputSeconds = 5.0f;
    void startAutoInput();
    void cancelAutoInput();
    AutoInputState getAutoInputState() const noexcept { return autoInState; }
    float getAutoInputProgress() const noexcept;    // 0..1 pendant l'écoute
    void runAutoInputStep();                        // appelé par le timer (public pour les tests)

    // AUTO : capture 10 s de signal (entrée brute, passage le plus fort), puis optimisation
    // dans un thread séparé (copie cachée du plug-in), puis application des réglages (thread message).
    enum class AutoState { idle, readingReference, capturing, analysing, done, failed };
    static constexpr float kAutoCaptureSeconds = 10.0f;
    void startAuto();                               // lance la capture avec la cible actuelle
    void startAutoWithReference(const juce::File& f);   // cible tirée d'un morceau, puis capture
    void cancelAuto();
    AutoState getAutoState() const noexcept { return autoState; }
    float getAutoProgress() const noexcept;         // 0..1 (capture ou analyse)
    juce::String getAutoMessage() const { return autoMessage; }
    const bm::autom::Target& getAutoTarget() const noexcept { return autoTarget; }
    void setAutoTarget(const bm::autom::Target& t) { autoTarget = t; }
    bm::autom::Character getAutoCharacter() const noexcept { return autoCharacter; }
    void setAutoCharacter(bm::autom::Character c) noexcept { autoCharacter = c; }
    void runAutoStep();                             // appelé par le timer (public pour les tests)
    // Écran AUTO : forme d'onde de la capture (crête par tranche, écrite par le thread audio).
    static constexpr int kAutoWaveSlices = 240;
    float getAutoWave(int slice) const noexcept { return autoWave[static_cast<size_t>(slice)].load(std::memory_order_relaxed); }
    // Résultat (thread message, valide dans l'état done) : mesures avant / après et réglages proposés.
    const bm::autom::Result* getAutoResult() const noexcept { return autoResult.get(); }
    float getAutoBeforeValue(const char* id) const;     // valeur avant l'AUTO (pour « avant → après »)
    // Le résultat est appliqué tout de suite (on l'entend) ; l'utilisateur le garde ou l'annule.
    void setAutoCompareBefore(bool before);         // écoute « Avant » / « Après » pendant la revue
    bool isAutoComparingBefore() const noexcept { return autoShowingBefore; }
    void keepAuto();                                // garde le réglage → idle
    void revertAuto();                              // revient aux réglages d'avant → idle
    void dismissAuto();                             // ferme un échec → idle
    // Pour les tests : fournit directement l'extrait au lieu de la capture en direct.
    void startAutoFromBuffer(const juce::AudioBuffer<float>& raw, double sr);

    // Copie cachée pour la simulation AUTO : sans timer, rendu hors ligne.
    void prepareForOfflineUse();

    float getUiScale() const noexcept { return uiScale; }
    void  setUiScale(float s) noexcept { uiScale = s; }
    bool  getUiAnimations() const noexcept { return uiAnimations; }
    void  setUiAnimations(bool on) noexcept { uiAnimations = on; }

private:
    void timerCallback() override;
    void processChunk(float* L, float* R, int numSamples) noexcept;

    juce::AudioProcessorValueTreeState apvts;
    BMParamRefs params;
    BMTelemetry telemetry;

    double sampleRateHz = 48000.0;
    int    maxBlock     = 512;

    // Configuration de latence appliquée (écrite par le thread message, lue par l'audio).
    std::atomic<bool> activeHQ    { false };
    std::atomic<bool> activeClean { false };

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> inputGainSm;
    juce::SmoothedValue<float> bypassMix;   // 0 = traité, 1 = bypass

    std::array<bm::DelayLine, 2> dryDelay;
    juce::AudioBuffer<float> dryBuf;

    bm::InputFilters filters;
    bm::SpectralModule spectral;
    bm::CompModule comp;
    bm::AnalogModule analog;
    bm::StereoModule stereo;
    bm::EqModule eq;
    bm::ClipModule clip;
    bm::LimiterModule limiter;
    bm::MonitorModule monitor;

    // Mesures de sortie
    bm::LoudnessMeter loudness;
    std::array<bm::TruePeakDetector, 2> tpDetect;
    bm::ScopeFifo scope;
    float peakHold = 0.0f;
    int peakHoldLeft = 0, historyLeft = 0;

    // Mètres d'entrée/sortie : moyenne quadratique exponentielle (~300 ms).
    float rmsCoeff = 0.0f;
    std::array<float, 2> inMs { 0.0f, 0.0f }, outMs { 0.0f, 0.0f };
    // Corrélation et largeur de sortie (moyennes ~300 ms)
    float corrCoeff = 0.0f, corrLR = 0.0f, corrLL = 0.0f, corrRR = 0.0f, midMs = 0.0f, sideMs = 0.0f;

    float uiScale = 1.0f;               // 1re ouverture à 100 %
    bool uiAnimations = true;

    std::unique_ptr<BMSession> session;

    // Match : niveau perçu (pondération K, comme les LUFS) du sec (après Input) et du son TRAITÉ
    // (avant le Bypass). Fenêtre lente ≈ 3 s, stable sur la musique. Quand un réglage de traitement
    // change, la lente suit pendant 1 s une fenêtre rapide 0,12 s en dB → compensation en ≈ 0,3 s.
    // Le gain ne s'applique qu'au son traité : le Bypass reste le son d'origine.
    void updateMatch(const float* const* dry, const float* const* wet, int numSamples) noexcept;
    float matchCoeff = 0.0f, matchSmooth = 0.0f, matchTarget = 1.0f;
    float matchDryMs = 0.0f, matchWetMs = 0.0f, matchFastDb = 0.0f, matchGain = 1.0f;
    bool matchFastValid = false;
    int matchTrackLeft = 0;                 // > 0 : on suit la fenêtre rapide (juste après un changement)
    float matchParamSig = 0.0f;             // signature des réglages de traitement
    bool matchParamSigValid = false;
    bm::BiquadCoeffs kPre, kRlb;
    bm::Biquad kDry[2][2], kWet[2][2];      // [canal][étage]

    // Auto Input
    bm::LoudnessMeter autoInMeter;
    std::atomic<bool> autoInListen { false }, autoInReset { false };
    std::atomic<float> autoInLufs { -100.0f };
    std::atomic<int> autoInSignalSamples { 0 };
    AutoInputState autoInState = AutoInputState::idle;
    float autoInFrom = 0.0f, autoInTo = 0.0f;
    int autoInStep = 0;

    // AUTO
    void launchAutoWorker(juce::AudioBuffer<float> raw, double sr);
    void joinAutoWorker();
    void applyAutoResult();
    AutoState autoState = AutoState::idle;
    juce::String autoMessage;
    bm::autom::Target autoTarget = bm::autom::Target::commercial();
    bm::autom::Character autoCharacter = bm::autom::Character::balanced;
    juce::AudioBuffer<float> autoCap;               // alloué dans prepareToPlay (10 s)
    std::atomic<bool> autoCapturing { false }, autoCapFull { false };
    std::atomic<int> autoCapPos { 0 };
    std::thread autoWorker;
    std::atomic<bool> autoCancel { false }, autoWorkerDone { false };
    std::atomic<float> autoAnalyseProgress { 0.0f };
    std::unique_ptr<bm::autom::Result> autoResult;
    std::unique_ptr<BigMasterAudioProcessor> autoSim;   // copie cachée, créée/détruite sur le thread message
    bm::autom::Target autoRefTarget;
    bool autoRefOk = false;
    juce::String autoRefError;
    int autoDoneTicks = 0;
    std::array<std::atomic<float>, kAutoWaveSlices> autoWave {};
    std::map<juce::String, float> autoBefore;          // = bm::autom::Settings
    bool autoShowingBefore = false;
    void applySettingsNow(const std::map<juce::String, float>& s);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BigMasterAudioProcessor)
};
