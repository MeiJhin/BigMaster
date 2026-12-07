#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    constexpr int kHqLatency = 1024;                 // STFT du Spectral HQ
    constexpr double kCleanLookaheadSeconds = 0.002; // look-ahead du limiteur Clean
    constexpr int kMaxLatencyAt192k = kHqLatency + 400;
}

BigMasterAudioProcessor::BigMasterAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "BigMaster", BMParams::createLayout())
{
    params.bind(apvts);
    startTimerHz(20);
}

BigMasterAudioProcessor::~BigMasterAudioProcessor()
{
    stopTimer();
}

bool BigMasterAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainInputChannelSet()  == juce::AudioChannelSet::stereo();
}

int BigMasterAudioProcessor::computeTargetLatency() const noexcept
{
    int lat = 0;
    if (params.spectralHQ->load(std::memory_order_relaxed) > 0.5f) lat += kHqLatency;
    if (params.limClean->load(std::memory_order_relaxed) > 0.5f)
        lat += static_cast<int>(std::lround(kCleanLookaheadSeconds * sampleRateHz));
    return lat;
}

void BigMasterAudioProcessor::updateLatencyNow()
{
    activeHQ.store(params.spectralHQ->load() > 0.5f, std::memory_order_relaxed);
    activeClean.store(params.limClean->load() > 0.5f, std::memory_order_relaxed);
    const int lat = computeTargetLatency();
    telemetry.latencySamples.store(lat, std::memory_order_relaxed);
    if (lat != getLatencySamples())
        setLatencySamples(lat);
}

double BigMasterAudioProcessor::getLatencyMs() const noexcept
{
    return 1000.0 * telemetry.latencySamples.load(std::memory_order_relaxed) / sampleRateHz;
}

void BigMasterAudioProcessor::timerCallback()
{
    // La latence ne change que sur le thread message, jamais depuis l'audio.
    const bool hq = params.spectralHQ->load() > 0.5f;
    const bool cl = params.limClean->load() > 0.5f;
    if (hq != activeHQ.load() || cl != activeClean.load() || computeTargetLatency() != getLatencySamples())
        updateLatencyNow();
}

void BigMasterAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    sampleRateHz = sampleRate;
    maxBlock = std::max(1, samplesPerBlock);

    const int maxLat = static_cast<int>(kMaxLatencyAt192k * std::max(1.0, sampleRate / 192000.0)) + 8;
    for (int ch = 0; ch < 2; ++ch)
    {
        hqPlaceholder[static_cast<size_t>(ch)].prepare(kHqLatency);
        cleanPlaceholder[static_cast<size_t>(ch)].prepare(static_cast<int>(kCleanLookaheadSeconds * sampleRate) + 4);
        dryDelay[static_cast<size_t>(ch)].prepare(maxLat);
    }

    inputGainSm.reset(sampleRate, 0.05);
    inputGainSm.setCurrentAndTargetValue(bm::dbToGain(params.inputGain->load()));
    bypassMix.reset(sampleRate, 0.03);
    bypassMix.setCurrentAndTargetValue(params.bypass->load() > 0.5f ? 1.0f : 0.0f);

    rmsCoeff = static_cast<float>(1.0 - std::exp(-1.0 / (0.3 * sampleRate)));
    inMs = { 0.0f, 0.0f };
    outMs = { 0.0f, 0.0f };

    updateLatencyNow();
}

void BigMasterAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int n = buffer.getNumSamples();
    if (buffer.getNumChannels() < 2 || n == 0)
        return;

    inputGainSm.setTargetValue(bm::dbToGain(params.inputGain->load(std::memory_order_relaxed)));
    bypassMix.setTargetValue(params.bypass->load(std::memory_order_relaxed) > 0.5f ? 1.0f : 0.0f);

    float* L = buffer.getWritePointer(0);
    float* R = buffer.getWritePointer(1);

    // Découpage : l'hôte peut envoyer des blocs plus grands que prévu.
    for (int start = 0; start < n; start += maxBlock)
        processChunk(L + start, R + start, std::min(maxBlock, n - start));
}

void BigMasterAudioProcessor::processChunk(float* L, float* R, int numSamples) noexcept
{
    const bool hq = activeHQ.load(std::memory_order_relaxed);
    const bool cl = activeClean.load(std::memory_order_relaxed);
    const int cleanDelay = cl ? static_cast<int>(std::lround(kCleanLookaheadSeconds * sampleRateHz)) : 0;
    const int totalLatency = (hq ? kHqLatency : 0) + cleanDelay;

    float inPk[2] = { 0.0f, 0.0f }, outPk[2] = { 0.0f, 0.0f };
    float* io[2] = { L, R };

    for (int i = 0; i < numSamples; ++i)
    {
        const float g = inputGainSm.getNextValue();
        const float b = bypassMix.getNextValue();

        for (size_t ch = 0; ch < 2; ++ch)
        {
            float x = io[ch][i] * g;

            // Mètre d'entrée (après le gain Input)
            inPk[ch] = std::max(inPk[ch], std::abs(x));
            inMs[ch] += rmsCoeff * (x * x - inMs[ch]);

            const float dry = dryDelay[ch].process(x, totalLatency);

            // --- Chaîne de traitement (modules ajoutés aux étapes suivantes) ---
            float wet = x;
            if (hq) wet = hqPlaceholder[ch].process(wet, kHqLatency);
            if (cl) wet = cleanPlaceholder[ch].process(wet, cleanDelay);

            const float y = wet + b * (dry - wet);

            outPk[ch] = std::max(outPk[ch], std::abs(y));
            outMs[ch] += rmsCoeff * (y * y - outMs[ch]);
            io[ch][i] = y;
        }
    }

    for (size_t ch = 0; ch < 2; ++ch)
    {
        bm::atomicMax(telemetry.inPeak[ch], inPk[ch]);
        bm::atomicMax(telemetry.outPeak[ch], outPk[ch]);
        telemetry.inRms[ch].store(std::sqrt(inMs[ch]), std::memory_order_relaxed);
        telemetry.outRms[ch].store(std::sqrt(outMs[ch]), std::memory_order_relaxed);
    }
}

juce::AudioProcessorParameter* BigMasterAudioProcessor::getBypassParameter() const
{
    return apvts.getParameter(BMParamIDs::bypass);
}

void BigMasterAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty("uiScale", uiScale, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, destData);
}

void BigMasterAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
    {
        if (xml->hasTagName(apvts.state.getType()))
        {
            auto state = juce::ValueTree::fromXml(*xml);
            uiScale = static_cast<float>(state.getProperty("uiScale", uiScale));
            apvts.replaceState(state);
        }
    }
}

juce::AudioProcessorEditor* BigMasterAudioProcessor::createEditor()
{
    return new BigMasterAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new BigMasterAudioProcessor();
}
