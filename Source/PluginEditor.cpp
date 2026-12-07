#include "PluginEditor.h"

using namespace BMColors;

namespace
{
    juce::String fmtDb(double v)  { return (v > 0.05 ? "+" : "") + juce::String(v, 1) + " dB"; }
    juce::String fmtPct(double v) { return juce::String(juce::roundToInt(v)) + " %"; }
}

void ValueButton::paintButton(juce::Graphics& g, bool highlighted, bool)
{
    auto r = getLocalBounds().toFloat().reduced(2.0f, 1.0f);
    g.setColour(woodDarkBg);
    g.fillRoundedRectangle(r, 6.0f);
    g.setColour(highlighted ? knobHighlight : woodBorder.brighter(0.25f));
    g.drawRoundedRectangle(r, 6.0f, 1.0f);
    r.reduce(4.0f, 4.0f);
    g.setColour(lavenderMuted);
    g.setFont(makeFont(10.0f, true));
    g.drawText(title, r.removeFromTop(13.0f), juce::Justification::centred, false);
    g.setColour(value == "None" ? lavenderAccent : verdictWatch);
    g.setFont(makeFont(13.0f, true));
    g.drawFittedText(value + juce::String::fromUTF8(" \xe2\x96\xbe"), r.toNearestInt(), juce::Justification::centred, 2);
}

BigMasterAudioProcessorEditor::BigMasterAudioProcessorEditor(BigMasterAudioProcessor& p)
    : AudioProcessorEditor(&p), proc(p)
{
    setLookAndFeel(&lnf);
    addAndMakeVisible(canvas);
    auto& s = proc.getAPVTS();
    namespace ID = BMParamIDs;

    auto attachKnob = [&](LabeledKnob& k, const char* id, std::function<juce::String(double)> f)
    {
        k.formatter = std::move(f);
        canvas.addAndMakeVisible(k);
        sliderAtts.push_back(std::make_unique<SliderAttachment>(s, id, k.knob));
        if (auto* prm = dynamic_cast<juce::RangedAudioParameter*>(s.getParameter(id)))
            k.knob.setDoubleClickReturnValue(true, prm->convertFrom0to1(prm->getDefaultValue()));
    };
    auto attachToggle = [&](juce::ToggleButton& b, const char* id, juce::Colour accent, bool isLed)
    {
        b.getProperties().set("accent", static_cast<juce::int64>(accent.getARGB()));
        if (isLed) b.getProperties().set("isModuleLed", true);
        canvas.addAndMakeVisible(b);
        buttonAtts.push_back(std::make_unique<ButtonAttachment>(s, id, b));
    };

    // --- Barre du haut ---
    attachKnob(inputKnob, ID::inputGain, fmtDb);
    filterArrow.getProperties().set("icon", "arrow");
    filterArrow.setTooltip("Filtres d'entrée Low Cut / High Cut");
    filterArrow.onClick = [this] { showFilterMenu(); };
    canvas.addAndMakeVisible(filterArrow);

    undoBtn.getProperties().set("icon", "undo");
    redoBtn.getProperties().set("icon", "redo");
    menuBtn.getProperties().set("icon", "burger");
    presetBtn.getProperties().set("icon", "disk");
    menuBtn.onClick = [this] { showMainMenu(); };
    autoBtn.getProperties().set("isAutoButton", true);
    for (auto* b : { &autoInputBtn, &undoBtn, &redoBtn, &abCopyBtn, &presetBtn, &menuBtn, &autoBtn })
        canvas.addAndMakeVisible(b);
    for (auto* b : { &aBtn, &bBtn })
    {
        b->getProperties().set("accent", static_cast<juce::int64>(knobActiveTop.getARGB()));
        canvas.addAndMakeVisible(b);
    }
    aBtn.setToggleState(true, juce::dontSendNotification);
    notYet(autoInputBtn, "8");  notYet(undoBtn, "8");  notYet(redoBtn, "8");
    notYet(aBtn, "8");          notYet(bBtn, "8");     notYet(abCopyBtn, "8");
    notYet(autoBtn, "9");      notYet(presetBtn, "8 (presets)");
    canvas.addAndMakeVisible(inputMeter);

    attachToggle(bypassBtn, ID::bypass, clipRed, false);
    attachToggle(matchBtn,  ID::match,  verdictWatch, false);
    notYet(matchBtn, "8");

    // --- Modules ---
    attachToggle(spectralLed, ID::spectralOn, spectral, true);
    attachToggle(compLed,     ID::compOn,     comp,     true);
    attachToggle(analogLed,   ID::analogOn,   analog,   true);
    attachToggle(stereoLed,   ID::stereoOn,   stereo,   true);
    attachToggle(eqLed,       ID::eqOn,       eq,       true);
    attachToggle(clipLed,     ID::clipOn,     clip,     true);
    attachToggle(limLed,      ID::limOn,      limiter,  true);

    attachKnob(spectralKnob, ID::spectralAmt, fmtPct);
    canvas.addAndMakeVisible(spectralDisplay);
    for (auto* b : { &llBtn, &hqBtn })
    {
        b->getProperties().set("accent", static_cast<juce::int64>(spectral.getARGB()));
        canvas.addAndMakeVisible(b);
    }
    llBtn.onClick = [this] { setParam(BMParamIDs::spectralHQ, 0.0f); };
    hqBtn.onClick = [this] { setParam(BMParamIDs::spectralHQ, 1.0f); };
    llBtn.setTooltip("Latence nulle : idéal pendant la production");
    hqBtn.setTooltip("Moteur FFT : +1024 échantillons de latence, compensés par le DAW. Recommandé pour l'export");

    attachKnob(glueKnob,    ID::glue,    fmtPct);
    attachKnob(detailKnob,  ID::detail,  fmtPct);
    attachKnob(compOutKnob, ID::compOut, fmtDb);
    for (auto* m : { &glueL, &glueM, &glueH, &detailMeter, &analogMeter, &clipMeter, &limMeter })
        canvas.addAndMakeVisible(m);

    attachKnob(colorKnob, ID::color, fmtPct);
    attachKnob(widthKnob, ID::width, fmtPct);
    attachToggle(lmBtn, ID::lowMono, stereo, false);
    lmBtn.setTooltip("Low Mono : tout ce qui est sous 120 Hz passe en mono");
    canvas.addAndMakeVisible(widthIndicator);

    attachKnob(bassKnob, ID::bass, fmtDb);
    attachKnob(airKnob,  ID::air,  fmtDb);

    attachKnob(clipKnob, ID::clipGain, fmtDb);
    attachKnob(limKnob,  ID::limGain,  fmtDb);
    attachToggle(clBtn, ID::limClean, limiter, false);
    attachToggle(tpBtn, ID::limTP,    limiter, false);
    clBtn.setTooltip("Clean : look-ahead de 2 ms, distorsion très réduite");
    tpBtn.setTooltip("True Peak : plafond à -1 dBTP (sinon -0,3 dBFS)");

    // --- Barre du bas ---
    monitorBtn.onClick = [this] { showMonitorMenu(); };
    monitorBtn.setTooltip("Simulation d'écoute (jamais imprimée dans l'export)");
    notYet(metersBtn, "7");
    lufsI.onDoubleClick = [] {};
    for (auto* c : std::initializer_list<juce::Component*> { &monitorBtn, &metersBtn, &lufsS, &lufsI, &peakCell, &dynCell, &stereoCell })
        canvas.addAndMakeVisible(c);

    layoutCanvas();

    setResizable(true, true);
    setResizeLimits(juce::roundToInt(kBaseWidth * 0.6), juce::roundToInt(kBaseHeight * 0.6),
                    juce::roundToInt(kBaseWidth * 1.6), juce::roundToInt(kBaseHeight * 1.6));
    getConstrainer()->setFixedAspectRatio(static_cast<double>(kBaseWidth) / kBaseHeight);
    const float sc = std::clamp(proc.getUiScale(), 0.6f, 1.6f);
    setSize(juce::roundToInt(kBaseWidth * sc), juce::roundToInt(kBaseHeight * sc));

    refreshFromTelemetry();
    startTimerHz(60);
}

BigMasterAudioProcessorEditor::~BigMasterAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

void BigMasterAudioProcessorEditor::notYet(juce::Component& c, const juce::String& step)
{
    if (auto* tc = dynamic_cast<juce::SettableTooltipClient*>(&c))
        tc->setTooltip("Arrive à l'étape " + step);
}

void BigMasterAudioProcessorEditor::setParam(const char* id, float plainValue)
{
    if (auto* prm = proc.getAPVTS().getParameter(id))
    {
        prm->beginChangeGesture();
        prm->setValueNotifyingHost(prm->convertTo0to1(plainValue));
        prm->endChangeGesture();
    }
}

bool BigMasterAudioProcessorEditor::paramOn(const char* id) const
{
    return proc.getAPVTS().getRawParameterValue(id)->load(std::memory_order_relaxed) > 0.5f;
}

void BigMasterAudioProcessorEditor::resized()
{
    const float scale = static_cast<float>(getWidth()) / static_cast<float>(kBaseWidth);
    canvas.setBounds(0, 0, kBaseWidth, kBaseHeight);
    canvas.setTransform(juce::AffineTransform::scale(scale));
    proc.setUiScale(scale);
}

void BigMasterAudioProcessorEditor::layoutCanvas()
{
    // Barre du haut (0–70)
    inputKnob.setBounds(6, 2, 60, 66);
    filterArrow.setBounds(66, 42, 20, 20);
    autoInputBtn.setBounds(90, 22, 68, 26);
    inputMeter.setBounds(166, 18, 128, 30);
    undoBtn.setBounds(302, 22, 26, 26);
    redoBtn.setBounds(328, 22, 26, 26);
    aBtn.setBounds(360, 22, 26, 26);
    bBtn.setBounds(386, 22, 26, 26);
    abCopyBtn.setBounds(412, 22, 34, 26);
    bypassBtn.setBounds(452, 22, 56, 26);
    matchBtn.setBounds(510, 22, 50, 26);
    presetBtn.setBounds(562, 22, 26, 26);
    menuBtn.setBounds(590, 22, 26, 26);
    autoBtn.setBounds(618, 9, 56, 52);

    headerRect = { 12.0f, 72.0f, 656.0f, 86.0f };
    logoRect   = { 150.0f, 78.0f, 380.0f, 74.0f };

    strips.clear();
    auto strip = [&](float x, float y, float w, float h, juce::Colour c, juce::ToggleButton& led)
    {
        strips.push_back({ { x, y, w, h }, c, &led });
        led.setBounds(juce::roundToInt(x) + 16, juce::roundToInt(y) + 6, 150, 22);
    };

    // SPECTRAL
    strip(12, 164, 656, 140, spectral, spectralLed);
    spectralKnob.setBounds(28, 190, 104, 110);
    spectralDisplay.setBounds(150, 174, 418, 120);
    llBtn.setBounds(578, 200, 82, 26);
    hqBtn.setBounds(578, 232, 82, 26);

    // COMP
    strip(12, 310, 656, 130, comp, compLed);
    glueKnob.setBounds(28, 334, 104, 102);
    glueL.setBounds(158, 320, 24, 112);
    glueM.setBounds(186, 320, 24, 112);
    glueH.setBounds(214, 320, 24, 112);
    detailKnob.setBounds(282, 334, 104, 102);
    detailMeter.setBounds(392, 320, 24, 112);
    compOutKnob.setBounds(470, 348, 86, 84);

    // ANALOG | STEREO
    strip(12, 446, 323, 120, analog, analogLed);
    colorKnob.setBounds(28, 470, 104, 94);
    analogMeter.setBounds(150, 456, 24, 104);
    strip(345, 446, 323, 120, stereo, stereoLed);
    widthKnob.setBounds(361, 470, 104, 94);
    lmBtn.setBounds(476, 500, 46, 26);
    widthIndicator.setBounds(532, 470, 126, 84);

    // EQ
    strip(12, 572, 656, 110, eq, eqLed);
    bassKnob.setBounds(40, 590, 104, 90);
    airKnob.setBounds(536, 590, 104, 90);
    eqCurveRect = { 170.0f, 584.0f, 340.0f, 88.0f };

    // CLIP | LIMITER
    strip(12, 688, 323, 120, clip, clipLed);
    clipKnob.setBounds(28, 712, 104, 94);
    clipMeter.setBounds(150, 698, 24, 104);
    strip(345, 688, 323, 120, limiter, limLed);
    limKnob.setBounds(361, 712, 104, 94);
    limMeter.setBounds(476, 698, 24, 104);
    clBtn.setBounds(520, 716, 52, 26);
    tpBtn.setBounds(520, 750, 52, 26);

    // Barre du bas
    monitorBtn.setBounds(12, 832, 80, 66);
    metersBtn.setBounds(94, 832, 86, 66);
    const int cellW = 97;
    int x = 182;
    for (auto* c : { &lufsS, &lufsI, &peakCell, &dynCell, &stereoCell })
    {
        c->setBounds(x, 832, cellW, 66);
        x += cellW;
    }
}

void BigMasterAudioProcessorEditor::refreshFromTelemetry()
{
    auto& t = proc.getTelemetry();
    ++frameCounter;

    inputMeter.push(t.inPeak[0].exchange(0.0f), t.inPeak[1].exchange(0.0f),
                    t.inRms[0].load(), t.inRms[1].load());
    t.outPeak[0].exchange(0.0f);
    t.outPeak[1].exchange(0.0f);

    glueL.setValueDb(t.glueGrDb[0].load());
    glueM.setValueDb(t.glueGrDb[1].load());
    glueH.setValueDb(t.glueGrDb[2].load());
    clipMeter.setValueDb(t.clipDb.load());
    limMeter.setValueDb(t.limGrDb.load());
    analogMeter.setValueDb(t.analogDrive.load());
    widthIndicator.setValues(t.stereoWidth.load(), t.correlation.load());

    std::array<float, SpectralDisplay::kBands> curve {};
    for (size_t i = 0; i < curve.size(); ++i) curve[i] = t.spectralCurveDb[i].load();
    spectralDisplay.setCurve(curve);

    std::array<float, MetersButton::kBins> spec {};
    for (size_t i = 0; i < spec.size(); ++i) spec[i] = t.miniSpectrumDb[i].load();
    metersBtn.setSpectrum(spec);

    // Verdicts de la barre du bas
    const float ls = t.lufsShort.load();
    if (ls < -70.0f) lufsS.set("--", "SILENT", textDisabled);
    else lufsS.set(juce::String(ls, 1), ls > -6.0f ? "VERY LOUD" : ls > -8.0f ? "LOUD" : ls > -16.0f ? "GOOD" : "QUIET",
                   ls > -6.0f ? verdictBad : ls > -8.0f ? verdictWatch : ls > -16.0f ? verdictGood : verdictWatch);
    const float li = t.lufsIntegrated.load();
    lufsI.set(li < -70.0f ? juce::String("--") : juce::String(li, 1), li < -70.0f ? "SILENT" : "INTEGRATED",
              li < -70.0f ? textDisabled : verdictGood);
    const float pk = t.peakHoldDb.load();
    const bool tp = paramOn(BMParamIDs::limTP);
    peakCell.set(pk < -70.0f ? juce::String("--") : juce::String(pk, 1) + (tp ? " TP" : ""),
                 pk >= 0.0f ? "OVER" : "OK", pk < -70.0f ? textDisabled : (pk >= 0.0f ? verdictBad : verdictGood));
    const float psr = t.psr.load();
    if (ls < -70.0f) dynCell.set("--", "SILENT", textDisabled);
    else dynCell.set(juce::String(psr, 1), psr >= 10.0f ? "DYNAMIC" : psr >= 6.0f ? "PUNCHY" : psr >= 4.0f ? "DENSE" : "FLAT",
                     psr >= 6.0f ? verdictGood : psr >= 4.0f ? verdictWatch : verdictBad);
    const float corr = t.meterCorrelation.load();
    if (ls < -70.0f) stereoCell.set("--", "SILENT", textDisabled);
    else stereoCell.set(juce::String(corr, 2), corr < -0.15f ? "PHASE" : corr > 0.97f ? "MONO" : "OK",
                        corr < -0.15f ? verdictBad : corr > 0.97f ? verdictWatch : verdictGood);

    // États dépendant des paramètres
    const bool hq = paramOn(BMParamIDs::spectralHQ);
    llBtn.setToggleState(! hq, juce::dontSendNotification);
    hqBtn.setToggleState(hq, juce::dontSendNotification);
    filterArrow.setToggleState(false, juce::dontSendNotification);

    spectralKnob.setMuted(! spectralLed.getToggleState());
    for (auto* k : { &glueKnob, &detailKnob, &compOutKnob }) k->setMuted(! compLed.getToggleState());
    colorKnob.setMuted(! analogLed.getToggleState());
    widthKnob.setMuted(! stereoLed.getToggleState());
    bassKnob.setMuted(! eqLed.getToggleState());
    airKnob.setMuted(! eqLed.getToggleState());
    clipKnob.setMuted(! clipLed.getToggleState());
    limKnob.setMuted(! limLed.getToggleState());

    const auto* mon = proc.getAPVTS().getParameter(BMParamIDs::monitor);
    monitorBtn.setValueText(mon->getCurrentValueAsText());

    // Le personnage s'énerve avec la réduction du limiteur et du clipper.
    const float target = std::clamp((t.limGrDb.load() + t.clipDb.load()) / 8.0f, 0.0f, 1.0f) * 0.8f + 0.2f;
    mascotIntensity += 0.15f * (target - mascotIntensity);

    // Le bouton Match clignote tant qu'il est actif.
    if (paramOn(BMParamIDs::match))
        matchBtn.setAlpha((frameCounter / 20) % 2 == 0 ? 1.0f : 0.45f);
    else
        matchBtn.setAlpha(1.0f);

    canvas.repaint(headerRect.getSmallestIntegerContainer());
    canvas.repaint(eqCurveRect.getSmallestIntegerContainer());
    if (paramOn(BMParamIDs::bypass) || frameCounter % 30 == 0)
        canvas.repaint();
}

void BigMasterAudioProcessorEditor::paintCanvas(juce::Graphics& g)
{
    const juce::Rectangle<float> full(0.0f, 0.0f, static_cast<float>(kBaseWidth), static_cast<float>(kBaseHeight));
    juce::ColourGradient bg(bgCenter, 340.0f, 300.0f, bgEdge.darker(0.35f), 0.0f, 920.0f, true);
    g.setGradientFill(bg);
    g.fillRect(full);

    // Barre du haut et barre du bas : bandeaux sombres
    g.setColour(woodDarkBg.withAlpha(0.65f));
    g.fillRect(0.0f, 0.0f, full.getWidth(), 68.0f);
    g.fillRect(0.0f, 822.0f, full.getWidth(), full.getHeight() - 822.0f);
    g.setColour(woodBorder.brighter(0.2f));
    g.drawHorizontalLine(68, 0.0f, full.getWidth());
    g.drawHorizontalLine(822, 0.0f, full.getWidth());

    // Rappel des filtres d'entrée
    {
        const auto& s = proc.getAPVTS();
        const auto lc = s.getParameter(BMParamIDs::lowCut)->getCurrentValueAsText();
        const auto hc = s.getParameter(BMParamIDs::highCut)->getCurrentValueAsText();
        g.setColour(lavenderMuted);
        g.setFont(makeFont(10.0f, true));
        g.drawText("LC " + lc + "   HC " + hc, juce::Rectangle<float>(166.0f, 50.0f, 134.0f, 14.0f),
                   juce::Justification::centredLeft, false);
    }

    // En-tête : personnage + logo néon
    const bool bypassed = paramOn(BMParamIDs::bypass);
    BigMasterLookAndFeel::drawModuleStrip(g, headerRect, knobActiveTop, true);
    {
        g.saveState();
        g.reduceClipRegion(headerRect.toNearestInt());
        BigMasterLookAndFeel::drawHeaderMascot(g, { 34.0f, 84.0f, 104.0f, 70.0f }, mascotIntensity, bypassed, mascotMouth);
        g.restoreState();

        // Onde décorative derrière le logo (comme le bandeau BigVoix)
        int barIndex = 0;
        g.setColour(waveformBg.withAlpha(0.7f));
        for (float wx = logoRect.getX() + 8.0f; wx < logoRect.getRight() - 8.0f; wx += 6.0f, ++barIndex)
        {
            const float env = std::sin(static_cast<float>(barIndex) * 0.37f) * 0.5f
                            + std::cos(static_cast<float>(barIndex) * 0.83f) * 0.5f;
            const float h = 6.0f + std::abs(env) * (logoRect.getHeight() - 18.0f);
            g.fillRoundedRectangle(wx, logoRect.getCentreY() - h * 0.5f, 3.0f, h, 1.5f);
        }
        const juce::String logo = juce::String(JucePlugin_Name).toUpperCase();
        g.setFont(makeFont(44.0f, true, true));
        g.setColour(neonHalo.withAlpha(0.7f));
        g.drawText(logo, logoRect.translated(0.0f, 2.0f), juce::Justification::centred, false);
        g.setColour(logoNeonCore);
        g.drawText(logo, logoRect, juce::Justification::centred, false);

        const auto info = juce::Rectangle<float>(540.0f, 82.0f, 118.0f, 66.0f);
        const int lat = proc.getTelemetry().latencySamples.load();
        g.setFont(makeFont(10.0f, true));
        g.setColour(lavenderMuted);
        g.drawText("LATENCE", info.withHeight(14.0f), juce::Justification::centredRight, false);
        g.setFont(makeFont(17.0f, true));
        g.setColour(lat == 0 ? verdictGood : verdictWatch);
        g.drawText(lat == 0 ? juce::String("0 ms") : juce::String(proc.getLatencyMs(), 1) + " ms",
                   info.withY(info.getY() + 14.0f).withHeight(22.0f), juce::Justification::centredRight, false);
        g.setFont(makeFont(10.0f, true));
        g.setColour(lavenderAccent.withAlpha(0.5f));
        g.drawText("v" JucePlugin_VersionString, info.withTrimmedTop(46.0f), juce::Justification::centredRight, false);
    }

    for (const auto& s : strips)
        BigMasterLookAndFeel::drawModuleStrip(g, s.r, s.c, s.led->getToggleState());

    // Courbe indicative de l'EQ (forme approximative des deux réglages)
    {
        const auto r = eqCurveRect;
        g.setColour(woodDarkBg.darker(0.5f));
        g.fillRoundedRectangle(r, 6.0f);
        const float bass = proc.getAPVTS().getRawParameterValue(BMParamIDs::bass)->load();
        const float air  = proc.getAPVTS().getRawParameterValue(BMParamIDs::air)->load();
        const bool on = eqLed.getToggleState();
        auto respDb = [&](float hz)
        {
            const float lf = 1.0f / (1.0f + std::pow(hz / 70.0f, 2.0f));
            const float dip = std::exp(-std::pow(std::log2(hz / 280.0f) / 0.9f, 2.0f));
            const float hf = 1.0f / (1.0f + std::pow(9000.0f / hz, 1.6f));
            return bass * lf - (bass > 0.0f ? bass * 0.28f * dip : 0.0f) + air * hf;
        };
        juce::Path p;
        for (int i = 0; i <= 80; ++i)
        {
            const float hz = 20.0f * std::pow(1000.0f, static_cast<float>(i) / 80.0f);
            const float x = r.getX() + r.getWidth() * static_cast<float>(i) / 80.0f;
            const float y = r.getCentreY() - respDb(hz) / 6.0f * r.getHeight() * 0.42f;
            if (i == 0) p.startNewSubPath(x, y); else p.lineTo(x, y);
        }
        g.setColour(lavenderMuted.withAlpha(0.3f));
        g.drawHorizontalLine(juce::roundToInt(r.getCentreY()), r.getX() + 2.0f, r.getRight() - 2.0f);
        g.setColour((on ? eq : textDisabled).withAlpha(0.35f));
        g.strokePath(p, juce::PathStrokeType(5.0f));
        g.setColour(on ? eq.brighter(0.4f) : textDisabled);
        g.strokePath(p, juce::PathStrokeType(1.8f));
        g.setColour(woodBorder.brighter(0.3f));
        g.drawRoundedRectangle(r.reduced(0.5f), 6.0f, 1.0f);
    }

    // Petits libellés
    g.setFont(makeFont(10.0f, true));
    g.setColour(lavenderMuted);
    g.drawText(analogLed.getToggleState() ? "OS " + proc.getAPVTS().getParameter(BMParamIDs::analogOS)->getCurrentValueAsText() : "",
               juce::Rectangle<float>(270.0f, 450.0f, 58.0f, 14.0f), juce::Justification::centredRight, false);
    g.drawText("CEIL " + juce::String(paramOn(BMParamIDs::limTP) ? "-1.0 dBTP" : "-0.3 dB"),
               juce::Rectangle<float>(510.0f, 782.0f, 150.0f, 14.0f), juce::Justification::centredLeft, false);
    g.drawText("CEIL -0.1 dB", juce::Rectangle<float>(190.0f, 782.0f, 130.0f, 14.0f), juce::Justification::centredLeft, false);
}

void BigMasterAudioProcessorEditor::paintCanvasOver(juce::Graphics& g)
{
    if (! paramOn(BMParamIDs::bypass))
        return;
    g.setColour(juce::Colours::black.withAlpha(0.42f));
    g.fillRect(0, 160, kBaseWidth, 822 - 160);
    const juce::Rectangle<float> badge(190.0f, 470.0f, 300.0f, 38.0f);
    g.setColour(woodDarkBg.withAlpha(0.95f));
    g.fillRoundedRectangle(badge, 8.0f);
    g.setColour(clipRed);
    g.drawRoundedRectangle(badge, 8.0f, 1.5f);
    g.setColour(lavenderAccent);
    g.setFont(makeFont(13.5f, true));
    g.drawText("BYPASS (le gain Input reste actif)", badge, juce::Justification::centred, false);
}

void BigMasterAudioProcessorEditor::canvasMouseDown(const juce::MouseEvent& e)
{
    // Clic sur la bouche du personnage = Bypass (comme BigVoix)
    if (mascotMouth.contains(e.position))
        setParam(BMParamIDs::bypass, paramOn(BMParamIDs::bypass) ? 0.0f : 1.0f);
}

void BigMasterAudioProcessorEditor::canvasMouseMove(const juce::MouseEvent& e)
{
    canvas.setMouseCursor(mascotMouth.contains(e.position) ? juce::MouseCursor::PointingHandCursor
                                                           : juce::MouseCursor::NormalCursor);
}

void BigMasterAudioProcessorEditor::showFilterMenu()
{
    auto& s = proc.getAPVTS();
    auto* lc = dynamic_cast<juce::AudioParameterChoice*>(s.getParameter(BMParamIDs::lowCut));
    auto* hc = dynamic_cast<juce::AudioParameterChoice*>(s.getParameter(BMParamIDs::highCut));

    juce::PopupMenu m;
    m.addSectionHeader("Low Cut (12 dB/oct)");
    for (int i = 0; i < BMChoices::lowCut.size(); ++i)
        m.addItem(100 + i, BMChoices::lowCut[i], true, lc->getIndex() == i);
    m.addSectionHeader("High Cut (12 dB/oct)");
    for (int i = 0; i < BMChoices::highCut.size(); ++i)
        m.addItem(200 + i, BMChoices::highCut[i], true, hc->getIndex() == i);

    filterArrow.setToggleState(true, juce::dontSendNotification);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&filterArrow),
                    [this](int r)
                    {
                        if (r >= 200)      setParam(BMParamIDs::highCut, static_cast<float>(r - 200));
                        else if (r >= 100) setParam(BMParamIDs::lowCut, static_cast<float>(r - 100));
                        canvas.repaint();
                    });
}

void BigMasterAudioProcessorEditor::showMonitorMenu()
{
    auto* mon = dynamic_cast<juce::AudioParameterChoice*>(proc.getAPVTS().getParameter(BMParamIDs::monitor));
    juce::PopupMenu m;
    m.addSectionHeader("Simulation d'écoute (approximation)");
    for (int i = 0; i < BMChoices::monitor.size(); ++i)
        m.addItem(1 + i, BMChoices::monitor[i], true, mon->getIndex() == i);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&monitorBtn),
                    [this](int r) { if (r > 0) setParam(BMParamIDs::monitor, static_cast<float>(r - 1)); });
}

void BigMasterAudioProcessorEditor::showMainMenu()
{
    auto* os = dynamic_cast<juce::AudioParameterChoice*>(proc.getAPVTS().getParameter(BMParamIDs::analogOS));
    juce::PopupMenu m;
    m.addItem(1, "Enregistrer comme réglage par défaut (étape 8)", false);

    juce::PopupMenu osMenu;
    osMenu.addItem(10, "x2 (défaut)", true, os->getIndex() == 0);
    osMenu.addItem(11, "x4", true, os->getIndex() == 1);
    m.addSubMenu("Suréchantillonnage ANALOG", osMenu);

    juce::PopupMenu sizeMenu;
    const int sizes[] = { 60, 70, 80, 90, 100, 125, 150 };
    const int cur = juce::roundToInt(100.0f * static_cast<float>(getWidth()) / kBaseWidth);
    for (int sz : sizes)
        sizeMenu.addItem(sz, juce::String(sz) + " %", true, std::abs(cur - sz) <= 1);
    m.addSubMenu("Taille de l'interface", sizeMenu);

    m.addSeparator();
    const int lat = proc.getTelemetry().latencySamples.load();
    m.addItem(2, "Latence : " + juce::String(proc.getLatencyMs(), 2) + " ms (" + juce::String(lat) + " éch.)", false);
    m.addItem(3, juce::String(JucePlugin_Name) + " v" JucePlugin_VersionString " - BigAudio", false);

    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&menuBtn),
                    [this](int r)
                    {
                        if (r == 10 || r == 11) setParam(BMParamIDs::analogOS, static_cast<float>(r - 10));
                        else if (r >= 60 && r <= 150)
                            setSize(juce::roundToInt(kBaseWidth * r / 100.0f), juce::roundToInt(kBaseHeight * r / 100.0f));
                    });
}
