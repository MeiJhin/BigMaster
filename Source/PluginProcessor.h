#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include "Params.h"
#include "DSP/DSPUtils.h"

// Pointeurs vers les valeurs brutes des paramètres (lecture relaxed dans le thread audio).
struct BMParamRefs
{
    std::atomic<float>* inputGain = nullptr;
    std::atomic<float>* bypass    = nullptr;
    std::atomic<float>* spectralHQ = nullptr;
    std::atomic<float>* limClean  = nullptr;

    void bind(juce::AudioProcessorValueTreeState& s)
    {
        inputGain  = s.getRawParameterValue(BMParamIDs::inputGain);
        bypass     = s.getRawParameterValue(BMParamIDs::bypass);
        spectralHQ = s.getRawParameterValue(BMParamIDs::spectralHQ);
        limClean   = s.getRawParameterValue(BMParamIDs::limClean);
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
    std::atomic<float> clipDb       { 0.0f };       // quantité d'écrêtage (dB)
    std::atomic<float> limGrDb      { 0.0f };       // réduction du limiteur (dB)
    std::atomic<float> analogDrive  { 0.0f };       // 0..1
    std::atomic<float> stereoWidth  { 0.5f };       // 0..1
    std::atomic<float> correlation  { 1.0f };       // -1..1
    std::array<std::atomic<float>, kSpectralBands> spectralCurveDb {};

    std::atomic<float> lufsShort    { -100.0f };
    std::atomic<float> lufsIntegrated { -100.0f };
    std::atomic<float> peakHoldDb   { -100.0f };
    std::atomic<float> psr          { 0.0f };
    std::atomic<float> meterCorrelation { 1.0f };
    std::array<std::atomic<float>, 32> miniSpectrumDb {};

    std::atomic<int>   latencySamples { 0 };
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

    // Latence voulue par les réglages actuels (HQ / Clean), en échantillons.
    int computeTargetLatency() const noexcept;
    // Applique tout de suite la latence voulue (thread message, ou outils hors ligne).
    void updateLatencyNow();
    double getLatencyMs() const noexcept;

    float getUiScale() const noexcept { return uiScale; }
    void  setUiScale(float s) noexcept { uiScale = s; }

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

    // Étape 1 : retards provisoires qui tiennent la place du Spectral HQ et du look-ahead Clean.
    std::array<bm::DelayLine, 2> hqPlaceholder, cleanPlaceholder, dryDelay;

    // Mètres d'entrée/sortie : moyenne quadratique exponentielle (~300 ms).
    float rmsCoeff = 0.0f;
    std::array<float, 2> inMs { 0.0f, 0.0f }, outMs { 0.0f, 0.0f };

    float uiScale = 0.8f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BigMasterAudioProcessor)
};
