#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Auto/AutoEngine.h"

namespace
{
    constexpr int kHqLatency = bm::SpectralModule::kLatency;   // STFT du Spectral HQ
    constexpr int kMaxLatencyAt192k = kHqLatency + 400;
}

BigMasterAudioProcessor::BigMasterAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "BigMaster", BMParams::createLayout())
{
    params.bind(apvts);
    session = std::make_unique<BMSession>(apvts);
    if (loadUserDefaultOnCreate && session->loadDefault())
        session->clearHistory();   // le défaut devient l'état de départ (pas d'étape d'annulation)
    startTimerHz(20);
}

BigMasterAudioProcessor::~BigMasterAudioProcessor()
{
    stopTimer();
    autoCancel = true;
    joinAutoWorker();
}

void BigMasterAudioProcessor::prepareForOfflineUse()
{
    stopTimer();
    setNonRealtime(true);
}

// ----------------------------------------------------------------- AUTO
void BigMasterAudioProcessor::joinAutoWorker()
{
    if (autoWorker.joinable()) autoWorker.join();
}

void BigMasterAudioProcessor::startAuto()
{
    cancelAuto();
    for (auto& w : autoWave) w.store(0.0f, std::memory_order_relaxed);
    autoCapPos = 0;
    autoCapFull = false;
    autoCapturing = true;
    autoState = AutoState::capturing;
    autoMessage = "Joue le passage le plus fort du morceau";
}

void BigMasterAudioProcessor::startAutoWithReference(const juce::File& f)
{
    cancelAuto();
    autoCancel = false;
    autoWorkerDone = false;
    autoState = AutoState::readingReference;
    autoMessage = juce::String::fromUTF8("Analyse de la référence…");
    autoWorker = std::thread([this, f]
    {
        bm::autom::Target t;
        juce::String err;
        autoRefOk = bm::autom::targetFromReferenceFile(f, t, err, &autoCancel);
        autoRefTarget = t;
        autoRefError = err;
        autoWorkerDone.store(true, std::memory_order_release);
    });
}

void BigMasterAudioProcessor::startAutoFromBuffer(const juce::AudioBuffer<float>& raw, double sr)
{
    cancelAuto();
    launchAutoWorker(raw, sr);
}

void BigMasterAudioProcessor::cancelAuto()
{
    autoCapturing = false;
    autoCancel = true;
    joinAutoWorker();
    autoSim.reset();
    autoCancel = false;
    autoState = AutoState::idle;
    autoMessage = {};
}

float BigMasterAudioProcessor::getAutoProgress() const noexcept
{
    if (autoState == AutoState::capturing)
        return std::clamp(static_cast<float>(autoCapPos.load()) / static_cast<float>(std::max(1, autoCap.getNumSamples())), 0.0f, 1.0f);
    if (autoState == AutoState::analysing) return autoAnalyseProgress.load();
    return autoState == AutoState::done ? 1.0f : 0.0f;
}

void BigMasterAudioProcessor::launchAutoWorker(juce::AudioBuffer<float> raw, double sr)
{
    // Réglages de l'utilisateur conservés tels quels
    bm::autom::Settings keep;
    for (auto* id : { BMParamIDs::lowCut, BMParamIDs::highCut, BMParamIDs::limClean, BMParamIDs::limTP,
                      BMParamIDs::analogOS, BMParamIDs::analogModel, BMParamIDs::spectralHQ })
        keep[id] = apvts.getRawParameterValue(id)->load();
    autoCancel = false;
    autoWorkerDone = false;
    autoAnalyseProgress = 0.0f;
    autoResult.reset();
    autoState = AutoState::analysing;
    autoMessage = juce::String::fromUTF8("Analyse en cours…");
    const auto target = autoTarget;
    const auto character = autoCharacter;
    if (autoSim == nullptr) autoSim = bm::autom::makeOfflineProcessor();
    autoWorker = std::thread([this, raw = std::move(raw), sr, keep, target, character]
    {
        auto res = std::make_unique<bm::autom::Result>(bm::autom::optimise(raw, sr, target, keep, &autoCancel,
                                                                           &autoAnalyseProgress, autoSim.get(), character));
        autoResult = std::move(res);
        autoWorkerDone.store(true, std::memory_order_release);
    });
}

void BigMasterAudioProcessor::applyAutoResult()
{
    if (autoResult == nullptr || ! autoResult->ok)
    {
        autoState = AutoState::failed;
        autoMessage = autoResult != nullptr ? autoResult->message : juce::String::fromUTF8("Échec de l'analyse.");
        return;
    }
    autoBefore.clear();
    for (const auto& kv : autoResult->settings)
        if (auto* raw = apvts.getRawParameterValue(kv.first))
            autoBefore[kv.first] = raw->load();
    autoShowingBefore = false;
    applySettingsNow(autoResult->settings);
    const auto& o = autoResult->output;
    autoState = AutoState::done;
    autoMessage = "AUTO " + juce::String(bm::autom::characterName(autoCharacter)) + " (" + autoTarget.name + ") : " + juce::String(o.lufsSMax, 1) + " LUFS S, PSR "
                + juce::String(o.peakDb - o.lufsSMax, 1);
}

void BigMasterAudioProcessor::applySettingsNow(const bm::autom::Settings& set)
{
    for (const auto& [id, v] : set)
        if (auto* prm = apvts.getParameter(id))
        {
            const float nv = prm->convertTo0to1(v);
            if (std::abs(prm->getValue() - nv) < 1.0e-6f) continue;
            prm->beginChangeGesture();
            prm->setValueNotifyingHost(nv);
            prm->endChangeGesture();
        }
}

float BigMasterAudioProcessor::getAutoBeforeValue(const char* id) const
{
    const auto it = autoBefore.find(id);
    if (it != autoBefore.end()) return it->second;
    if (auto* raw = apvts.getRawParameterValue(id)) return raw->load();
    return 0.0f;
}

void BigMasterAudioProcessor::setAutoCompareBefore(bool before)
{
    if (autoState != AutoState::done || autoResult == nullptr || before == autoShowingBefore) return;
    autoShowingBefore = before;
    applySettingsNow(before ? autoBefore : autoResult->settings);
}

void BigMasterAudioProcessor::keepAuto()
{
    if (autoState == AutoState::done && autoShowingBefore) setAutoCompareBefore(false);
    autoShowingBefore = false;
    autoState = AutoState::idle;
    autoMessage = {};
}

void BigMasterAudioProcessor::revertAuto()
{
    if (autoState == AutoState::done) applySettingsNow(autoBefore);
    autoShowingBefore = false;
    autoState = AutoState::idle;
    autoMessage = {};
}

void BigMasterAudioProcessor::dismissAuto()
{
    if (autoState == AutoState::failed || autoState == AutoState::done) { autoState = AutoState::idle; autoMessage = {}; }
}

void BigMasterAudioProcessor::runAutoStep()
{
    switch (autoState)
    {
        case AutoState::readingReference:
            if (autoWorkerDone.load(std::memory_order_acquire))
            {
                joinAutoWorker();
                if (autoRefOk) { autoTarget = autoRefTarget; startAuto(); }
                else { autoState = AutoState::failed; autoMessage = autoRefError; autoDoneTicks = 0; }
            }
            break;
        case AutoState::capturing:
            if (autoCapFull.load(std::memory_order_acquire))
            {
                autoCapturing = false;
                launchAutoWorker(autoCap, sampleRateHz);
            }
            break;
        case AutoState::analysing:
            if (autoWorkerDone.load(std::memory_order_acquire))
            {
                joinAutoWorker();
                autoSim.reset();
                applyAutoResult();
                autoDoneTicks = 0;
            }
            break;
        case AutoState::done:       // reste affiché jusqu'à « Garder » / « Annuler » sur l'écran AUTO
        case AutoState::failed:
            break;
        case AutoState::idle:
            break;
    }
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
        lat += bm::LimiterModule::lookaheadSamples(sampleRateHz);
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

void BigMasterAudioProcessor::startAutoInput()
{
    autoInReset.store(true);
    autoInSignalSamples.store(0);
    autoInLufs.store(-100.0f);
    autoInListen.store(true);
    autoInState = AutoInputState::listening;
}

void BigMasterAudioProcessor::cancelAutoInput()
{
    autoInListen.store(false);
    autoInState = AutoInputState::idle;
}

float BigMasterAudioProcessor::getAutoInputProgress() const noexcept
{
    if (autoInState != AutoInputState::listening) return autoInState == AutoInputState::adjusting ? 1.0f : 0.0f;
    return std::clamp(static_cast<float>(autoInSignalSamples.load()) / static_cast<float>(kAutoInputSeconds * sampleRateHz), 0.0f, 1.0f);
}

void BigMasterAudioProcessor::runAutoInputStep()
{
    auto* prm = apvts.getParameter(BMParamIDs::inputGain);
    if (autoInState == AutoInputState::listening)
    {
        if (static_cast<float>(autoInSignalSamples.load()) < kAutoInputSeconds * static_cast<float>(sampleRateHz)) return;
        autoInListen.store(false);
        const float lufs = autoInLufs.load();
        if (lufs < -70.0f) { autoInState = AutoInputState::idle; return; }
        autoInFrom = params.inputGain->load();
        autoInTo = std::clamp(kAutoInputTargetLufs - lufs, -12.0f, 12.0f);
        autoInStep = 0;
        autoInState = AutoInputState::adjusting;
        prm->beginChangeGesture();
    }
    if (autoInState == AutoInputState::adjusting)
    {
        constexpr int kSteps = 20;                          // 20 × 50 ms = 1 s, réglage progressif
        ++autoInStep;
        const float v = autoInFrom + (autoInTo - autoInFrom) * static_cast<float>(autoInStep) / kSteps;
        prm->setValueNotifyingHost(prm->convertTo0to1(v));
        if (autoInStep >= kSteps)
        {
            prm->endChangeGesture();
            autoInState = AutoInputState::idle;
        }
    }
}

void BigMasterAudioProcessor::timerCallback()
{
    session->tick();
    if (autoInState != AutoInputState::idle) runAutoInputStep();
    if (autoState != AutoState::idle) runAutoStep();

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
        dryDelay[static_cast<size_t>(ch)].prepare(maxLat);
    }

    dryBuf.setSize(2, maxBlock, false, true, false);
    if (! autoCapturing.load())
        autoCap.setSize(2, static_cast<int>(sampleRate * kAutoCaptureSeconds), false, true, false);
    else
    {
        autoCapturing = false;                      // changement de fréquence pendant la capture : on recommence
        autoCap.setSize(2, static_cast<int>(sampleRate * kAutoCaptureSeconds), false, true, false);
        autoCapPos = 0;
        autoCapturing = true;
    }
    filters.prepare(sampleRate, juce::roundToInt(params.lowCut->load()), juce::roundToInt(params.highCut->load()));
    spectral.prepare(sampleRate, maxBlock, params.spectralOn->load() > 0.5f, params.spectralAmt->load());
    comp.prepare(sampleRate, maxBlock, params.compOn->load() > 0.5f, params.glue->load(), params.detail->load(), params.compOut->load());
    analog.prepare(sampleRate, maxBlock, params.analogOn->load() > 0.5f, params.color->load());
    stereo.prepare(sampleRate, params.stereoOn->load() > 0.5f, params.width->load(), params.lowMono->load() > 0.5f);
    eq.prepare(sampleRate, params.eqOn->load() > 0.5f, params.bass->load(), params.air->load());
    clip.prepare(sampleRate, maxBlock, params.clipOn->load() > 0.5f, params.clipGain->load());
    limiter.prepare(sampleRate, maxBlock, params.limOn->load() > 0.5f, params.limGain->load());

    inputGainSm.reset(sampleRate, 0.05);
    inputGainSm.setCurrentAndTargetValue(bm::dbToGain(params.inputGain->load()));
    bypassMix.reset(sampleRate, 0.03);
    bypassMix.setCurrentAndTargetValue(params.bypass->load() > 0.5f ? 1.0f : 0.0f);

    rmsCoeff = static_cast<float>(1.0 - std::exp(-1.0 / (0.3 * sampleRate)));
    inMs = { 0.0f, 0.0f };
    outMs = { 0.0f, 0.0f };
    corrLR = corrLL = corrRR = midMs = sideMs = 0.0f;
    corrCoeff = static_cast<float>(1.0 - std::exp(-1.0 / (0.5 * sampleRate)));
    monitor.prepare(sampleRate, juce::roundToInt(params.monitor->load()));
    autoInMeter.prepare(sampleRate);
    matchCoeff = static_cast<float>(1.0 - std::exp(-1.0 / (3.0 * sampleRate)));
    matchSmooth = static_cast<float>(1.0 - std::exp(-1.0 / (0.06 * sampleRate)));
    matchDryMs = matchWetMs = matchFastDb = 0.0f;
    matchFastValid = false;
    matchTrackLeft = 0;
    matchGain = matchTarget = 1.0f;
    bm::designKWeighting(sampleRate, kPre, kRlb);
    for (int ch = 0; ch < 2; ++ch)
    {
        kDry[ch][0].c = kPre; kDry[ch][1].c = kRlb;
        kWet[ch][0].c = kPre; kWet[ch][1].c = kRlb;
        for (int st = 0; st < 2; ++st) { kDry[ch][st].reset(); kWet[ch][st].reset(); }
    }
    loudness.prepare(sampleRate);
    for (auto& d : tpDetect) d.reset();
    peakHold = 0.0f;
    peakHoldLeft = 0;
    historyLeft = static_cast<int>(sampleRate);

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

void BigMasterAudioProcessor::updateMatch(const float* const* dry, const float* const* wet, int numSamples) noexcept
{
    const bool offline = isNonRealtime();
    const bool on = ! offline && params.match->load(std::memory_order_relaxed) > 0.5f;

    // Un réglage de traitement vient de bouger ? (signature des paramètres, lecture d'atomiques seulement)
    {
        float sig = 0.0f, w = 1.0f;
        for (auto* a : { params.spectralOn, params.spectralAmt, params.spectralHQ, params.compOn, params.glue, params.detail,
                         params.compOut, params.analogOn, params.color, params.analogOS, params.analogModel, params.stereoOn,
                         params.width, params.lowMono, params.eqOn, params.bass, params.air, params.clipOn, params.clipGain,
                         params.limOn, params.limGain, params.limClean, params.limTP, params.lowCut, params.highCut, params.match })
        {
            sig += w * a->load(std::memory_order_relaxed);
            w *= 1.37f;
        }
        if (sig != matchParamSig)
        {
            if (matchParamSigValid) matchTrackLeft = static_cast<int>(1.0 * sampleRateHz);   // compensation rapide
            matchParamSig = sig;
            matchParamSigValid = true;
        }
    }

    if (! on)
    {
        // Match coupé : aucune mesure (CPU nul) ; à l'allumage, la signature déclenche le suivi rapide.
        matchTarget = 1.0f;
        if (offline) matchGain = 1.0f;
        matchDryMs = matchWetMs = 0.0f;
        matchFastValid = false;
        telemetry.matchGainDb.store(bm::gainToDb(matchGain, -24.0f), std::memory_order_relaxed);
        return;
    }

    // Niveau perçu (pondération K) du sec et du son traité (avant Bypass)
    double dBlk = 0.0, wBlk = 0.0;
    for (int i = 0; i < numSamples; ++i)
    {
        float d = 0.0f, w = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
        {
            const float kd = kDry[ch][1].process(kDry[ch][0].process(dry[ch][i]));
            const float kw = kWet[ch][1].process(kWet[ch][0].process(wet[ch][i]));
            d += kd * kd;
            w += kw * kw;
        }
        matchDryMs += matchCoeff * (d - matchDryMs);
        matchWetMs += matchCoeff * (w - matchWetMs);
        dBlk += d;
        wBlk += w;
    }
    dBlk /= numSamples;
    wBlk /= numSamples;
    if (dBlk > 1.0e-7 && wBlk > 1.0e-10)                                // signal au-dessus de ≈ −70 LUFS
    {
        // Fenêtre rapide en dB (≈ 0,12 s) : suit aussi vite une hausse qu'une baisse de 24 dB.
        const float blkDb = static_cast<float>(10.0 * std::log10(dBlk / wBlk));
        const float k = 1.0f - std::exp(-static_cast<float>(numSamples) / (0.12f * static_cast<float>(sampleRateHz)));
        if (! matchFastValid) { matchFastDb = blkDb; matchFastValid = true; }
        matchFastDb += k * (blkDb - matchFastDb);
        if (matchTrackLeft > 0)
        {
            matchTrackLeft -= numSamples;
            matchWetMs = matchDryMs * std::pow(10.0f, -matchFastDb / 10.0f);   // la fenêtre lente suit la rapide
        }
        const float useDb = (matchDryMs > 1.0e-9f && matchWetMs > 1.0e-12f) ? 10.0f * std::log10(matchDryMs / matchWetMs) : matchFastDb;
        matchTarget = std::clamp(std::pow(10.0f, useDb / 20.0f), 0.0631f, 15.85f);   // −24…+24 dB
    }                                                                   // silence : on garde le gain
    telemetry.matchGainDb.store(bm::gainToDb(matchGain, -24.0f), std::memory_order_relaxed);
}

void BigMasterAudioProcessor::processChunk(float* L, float* R, int numSamples) noexcept
{
    const bool hq = activeHQ.load(std::memory_order_relaxed);
    const bool cl = activeClean.load(std::memory_order_relaxed);
    const int totalLatency = (hq ? kHqLatency : 0) + (cl ? bm::LimiterModule::lookaheadSamples(sampleRateHz) : 0);

    float* io[2] = { L, R };
    float* dry[2] = { dryBuf.getWritePointer(0), dryBuf.getWritePointer(1) };
    float inPk[2] = { 0.0f, 0.0f }, outPk[2] = { 0.0f, 0.0f };

    // 0. Auto Input : mesure de l'entrée brute (avant le gain) pendant l'écoute
    if (autoInListen.load(std::memory_order_relaxed))
    {
        if (autoInReset.exchange(false, std::memory_order_relaxed)) autoInMeter.reset();
        autoInMeter.process(L, R, numSamples);
        if (autoInMeter.getMomentary() > -60.0f)          // on n'écoute que quand il y a du signal
            autoInSignalSamples.fetch_add(numSamples, std::memory_order_relaxed);
        autoInLufs.store(autoInMeter.getIntegrated(), std::memory_order_relaxed);
    }

    // 0 bis. AUTO : capture de l'entrée brute, seulement quand il y a du signal (> −60 dBFS RMS)
    if (autoCapturing.load(std::memory_order_relaxed) && ! autoCapFull.load(std::memory_order_relaxed))
    {
        float e = 0.0f, pk = 0.0f;
        for (int i = 0; i < numSamples; ++i)
        {
            e += L[i] * L[i] + R[i] * R[i];
            pk = std::max(pk, std::max(std::abs(L[i]), std::abs(R[i])));
        }
        if (e > 2.0e-6f * static_cast<float>(numSamples))
        {
            const int pos = autoCapPos.load(std::memory_order_relaxed);
            const int n = std::min(numSamples, autoCap.getNumSamples() - pos);
            if (n > 0)
            {
                autoCap.copyFrom(0, pos, L, n);
                autoCap.copyFrom(1, pos, R, n);
                autoCapPos.store(pos + n, std::memory_order_relaxed);
                const int slice = std::min(kAutoWaveSlices - 1,
                                           static_cast<int>(static_cast<juce::int64>(pos) * kAutoWaveSlices / std::max(1, autoCap.getNumSamples())));
                bm::atomicMax(autoWave[static_cast<size_t>(slice)], pk);
            }
            if (pos + n >= autoCap.getNumSamples()) autoCapFull.store(true, std::memory_order_release);
        }
    }

    // 1. Gain d'entrée + mètre d'entrée + chemin sec (retardé de la latence totale, pour le Bypass)
    for (int i = 0; i < numSamples; ++i)
    {
        const float g = inputGainSm.getNextValue();
        for (size_t ch = 0; ch < 2; ++ch)
        {
            const float x = io[ch][i] * g;
            inPk[ch] = std::max(inPk[ch], std::abs(x));
            inMs[ch] += rmsCoeff * (x * x - inMs[ch]);
            dry[ch][i] = dryDelay[ch].process(x, totalLatency);
            io[ch][i] = x;
        }
    }

    // 2. Filtres d'entrée puis modules, dans l'ordre du brief
    filters.process(L, R, numSamples,
                    juce::roundToInt(params.lowCut->load(std::memory_order_relaxed)),
                    juce::roundToInt(params.highCut->load(std::memory_order_relaxed)));
    {
        std::array<float, bm::SpectralModule::kBands> curve {};
        spectral.process(L, R, numSamples,
                         params.spectralOn->load(std::memory_order_relaxed) > 0.5f,
                         params.spectralAmt->load(std::memory_order_relaxed), hq, curve);
        for (size_t b = 0; b < curve.size(); ++b)
            telemetry.spectralCurveDb[b].store(curve[b], std::memory_order_relaxed);
    }
    {
        std::array<float, bm::CompModule::kBands> gr {};
        float up = 0.0f;
        comp.process(L, R, numSamples,
                     params.compOn->load(std::memory_order_relaxed) > 0.5f,
                     params.glue->load(std::memory_order_relaxed),
                     params.detail->load(std::memory_order_relaxed),
                     params.compOut->load(std::memory_order_relaxed), gr, up);
        for (size_t b = 0; b < gr.size(); ++b) bm::atomicMax(telemetry.glueGrDb[b], gr[b]);
        bm::atomicMax(telemetry.detailUpDb, up);
    }
    const float drive = analog.process(L, R, numSamples,
                                       params.analogOn->load(std::memory_order_relaxed) > 0.5f,
                                       params.color->load(std::memory_order_relaxed),
                                       juce::roundToInt(params.analogOS->load(std::memory_order_relaxed)),
                                       juce::roundToInt(params.analogModel->load(std::memory_order_relaxed)));
    bm::atomicMax(telemetry.analogDrive, drive);
    stereo.process(L, R, numSamples,
                   params.stereoOn->load(std::memory_order_relaxed) > 0.5f,
                   params.width->load(std::memory_order_relaxed),
                   params.lowMono->load(std::memory_order_relaxed) > 0.5f);
    eq.process(L, R, numSamples,
               params.eqOn->load(std::memory_order_relaxed) > 0.5f,
               params.bass->load(std::memory_order_relaxed),
               params.air->load(std::memory_order_relaxed));
    const float clipDb = clip.process(L, R, numSamples,
                                      params.clipOn->load(std::memory_order_relaxed) > 0.5f,
                                      params.clipGain->load(std::memory_order_relaxed));
    const float limDb = limiter.process(L, R, numSamples,
                                        params.limOn->load(std::memory_order_relaxed) > 0.5f,
                                        params.limGain->load(std::memory_order_relaxed),
                                        cl,
                                        params.limTP->load(std::memory_order_relaxed) > 0.5f);
    bm::atomicMax(telemetry.clipDb, clipDb);
    bm::atomicMax(telemetry.limGrDb, limDb);

    // 3. Match (mesure son traité / sec), puis Bypass (fondu) + mètre de sortie.
    //    Les mètres voient la sortie SANS Match ; Match ne touche que le son traité.
    updateMatch(dry, io, numSamples);
    for (int i = 0; i < numSamples; ++i)
    {
        const float b = bypassMix.getNextValue();
        matchGain += matchSmooth * (matchTarget - matchGain);
        for (size_t ch = 0; ch < 2; ++ch)
        {
            const float wet = io[ch][i];
            const float y = wet + b * (dry[ch][i] - wet);
            outPk[ch] = std::max(outPk[ch], std::abs(y));
            outMs[ch] += rmsCoeff * (y * y - outMs[ch]);
            const float wm = wet * matchGain;
            io[ch][i] = wm + b * (dry[ch][i] - wm);
        }
        const float l = io[0][i], r = io[1][i];
        corrLR += corrCoeff * (l * r - corrLR);
        corrLL += corrCoeff * (l * l - corrLL);
        corrRR += corrCoeff * (r * r - corrRR);
        midMs  += rmsCoeff * (0.25f * (l + r) * (l + r) - midMs);
        sideMs += rmsCoeff * (0.25f * (l - r) * (l - r) - sideMs);
    }

    // 4. Mesures de sortie : LUFS (S, M, I, LRA), crête maintenue 3 s, PSR, historique
    if (telemetry.resetIntegrated.exchange(false, std::memory_order_relaxed))
        loudness.resetIntegrated();
    loudness.process(L, R, numSamples);
    {
        float pk = std::max(outPk[0], outPk[1]);
        if (params.limTP->load(std::memory_order_relaxed) > 0.5f)
            for (int i = 0; i < numSamples; ++i)
                pk = std::max(pk, std::max(tpDetect[0].push(L[i]), tpDetect[1].push(R[i])));
        peakHoldLeft -= numSamples;
        if (pk >= peakHold || peakHoldLeft <= 0)
        {
            peakHold = pk;
            peakHoldLeft = static_cast<int>(3.0 * sampleRateHz);
        }
        const float st = loudness.getShortTerm();
        const float pkDb = bm::gainToDb(peakHold, -100.0f);
        telemetry.lufsShort.store(st, std::memory_order_relaxed);
        telemetry.lufsMomentary.store(loudness.getMomentary(), std::memory_order_relaxed);
        telemetry.lufsIntegrated.store(loudness.getIntegrated(), std::memory_order_relaxed);
        telemetry.lra.store(loudness.getLra(), std::memory_order_relaxed);
        telemetry.peakHoldDb.store(pkDb, std::memory_order_relaxed);
        telemetry.psr.store(st > -70.0f ? std::max(0.0f, pkDb - st) : 0.0f, std::memory_order_relaxed);

        historyLeft -= numSamples;
        if (historyLeft <= 0)
        {
            historyLeft += static_cast<int>(sampleRateHz);
            const int c = telemetry.historyCount.load(std::memory_order_relaxed);
            telemetry.lufsHistory[static_cast<size_t>(c % BMTelemetry::kHistory)].store(st, std::memory_order_relaxed);
            telemetry.historyCount.store(c + 1, std::memory_order_release);
        }
    }
    scope.push(L, R, numSamples);

    // Corrélation (-1…+1, lissée 0,5 s) et largeur (0 = mono, 0,5 = L/R indépendants, 1 = opposition de phase)
    {
        const float den = std::sqrt(corrLL * corrRR);
        const float corr = den > 1.0e-9f ? std::clamp(corrLR / den, -1.0f, 1.0f) : 1.0f;
        const float m = std::sqrt(midMs), sd = std::sqrt(sideMs);
        const float w = (m + sd) > 1.0e-6f ? sd / (m + sd) : 0.0f;
        telemetry.correlation.store(corr, std::memory_order_relaxed);
        telemetry.meterCorrelation.store(corr, std::memory_order_relaxed);
        telemetry.stereoWidth.store(w, std::memory_order_relaxed);
    }

    // 5. Monitor (écoute seulement) : jamais appliqué en rendu hors ligne (export)
    if (! isNonRealtime())
        monitor.process(L, R, numSamples, juce::roundToInt(params.monitor->load(std::memory_order_relaxed)));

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
    state.setProperty("uiAnimations", uiAnimations, nullptr);
    session->writeTo(state);
    state.setProperty("bmAutoTarget", autoTarget.toJson(), nullptr);
    state.setProperty("bmAutoCharacter", static_cast<int>(autoCharacter), nullptr);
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
            uiAnimations = static_cast<bool>(state.getProperty("uiAnimations", true));
            apvts.replaceState(state);
            session->readFrom(state);
            bm::autom::Target t;
            if (bm::autom::Target::fromJson(state.getProperty("bmAutoTarget", "").toString(), t)) autoTarget = t;
            autoCharacter = static_cast<bm::autom::Character>(juce::jlimit(0, 2, static_cast<int>(state.getProperty("bmAutoCharacter", 0))));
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
