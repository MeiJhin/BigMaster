#include "PluginEditor.h"
#include "Auto/AutoEngine.h"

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
    filterArrow.setTooltip("Filtres d'entrée Low Cut / High Cut"_u);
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
    autoBtn.setTooltip(juce::String::fromUTF8("AUTO : joue le passage le plus fort, Big Master capture 10 s puis propose un réglage "
                                              "complet vers la cible choisie (annulable avec la flèche Annuler)"));
    autoBtn.onClick = [this] { showAutoMenu(); };

    autoInputBtn.setTooltip("Auto Input : écoute 5 s de signal puis règle le gain d'entrée pour viser -11 LUFS (re-cliquer pour annuler)"_u);
    autoInputBtn.onClick = [this]
    {
        if (proc.getAutoInputState() == BigMasterAudioProcessor::AutoInputState::idle) proc.startAutoInput();
        else proc.cancelAutoInput();
    };
    undoBtn.setTooltip("Annuler");
    redoBtn.setTooltip("Rétablir"_u);
    undoBtn.onClick = [this] { proc.getSession().undo(); };
    redoBtn.onClick = [this] { proc.getSession().redo(); };
    aBtn.setTooltip("Réglage A"_u);
    bBtn.setTooltip("Réglage B (à la première visite, copie de A)"_u);
    aBtn.setClickingTogglesState(false);
    bBtn.setClickingTogglesState(false);
    aBtn.onClick = [this] { proc.getSession().selectSlot(0); refreshTopBar(); };
    bBtn.onClick = [this] { proc.getSession().selectSlot(1); refreshTopBar(); };
    abCopyBtn.onClick = [this] { proc.getSession().copyToOther(); };
    presetBtn.setTooltip("Presets : charger, enregistrer, parcourir");
    presetBtn.onClick = [this] { showPresetMenu(); };
    canvas.addAndMakeVisible(inputMeter);

    attachToggle(bypassBtn, ID::bypass, clipRed, false);
    attachToggle(matchBtn,  ID::match,  verdictWatch, false);
    matchBtn.setTooltip("Match : ramène la sortie au volume de l'entrée pour comparer à oreille égale. "_u
                        "Clignote tant qu'il est actif ; jamais appliqué à l'export."_u);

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
    {
        const juce::String tips[] = { "WARM : chaleur équilibrée sur tout le spectre"_u,
                               "BASS : le grave sature davantage (808, kicks)",
                               "PUNCH : la chaleur suit les attaques (batteries vivantes)",
                               "ADAPT : s'adapte au morceau (part de grave, attaques) - réglage par défaut"_u };
        for (int i = 0; i < 4; ++i)
        {
            auto& b = analogModelBtns[static_cast<size_t>(i)];
            b.getProperties().set("accent", static_cast<juce::int64>(analog.getARGB()));
            b.setTooltip(tips[i]);
            b.onClick = [this, i] { setParam(BMParamIDs::analogModel, static_cast<float>(i)); };
            canvas.addAndMakeVisible(b);
        }
    }
    llBtn.onClick = [this] { setParam(BMParamIDs::spectralHQ, 0.0f); };
    hqBtn.onClick = [this] { setParam(BMParamIDs::spectralHQ, 1.0f); };
    llBtn.setTooltip("Latence nulle : idéal pendant la production"_u);
    hqBtn.setTooltip("Moteur FFT : +1024 échantillons de latence, compensés par le DAW. Recommandé pour l'export"_u);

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
    clBtn.setTooltip("Clean : look-ahead de 2 ms, distorsion très réduite"_u);
    tpBtn.setTooltip("True Peak : plafond à -1 dBTP (sinon -0,3 dBFS)"_u);

    // --- Barre du bas ---
    monitorBtn.onClick = [this] { showMonitorMenu(); };
    monitorBtn.setTooltip("Simulation d'écoute (jamais imprimée dans l'export)"_u);
    metersBtn.setTooltip("Fenêtre Meters : historique LUFS, LRA, spectre, goniomètre, panoramique"_u);
    metersBtn.onClick = [this] { setMetersVisible(! metersPanel.isVisible()); };
    metersPanel.onClose = [this] { setMetersVisible(false); };
    metersPanel.onResetIntegrated = [this] { proc.getTelemetry().resetIntegrated.store(true); };
    canvas.addChildComponent(metersPanel);
    lufsI.onDoubleClick = [this] { proc.getTelemetry().resetIntegrated.store(true); };
    lufsI.setTooltip("Double-clic : remise à zéro du LUFS intégré"_u);
    monitorBtn.setTooltip("Simulation d'écoute (approximation par courbes d'EQ, jamais imprimée dans l'export)"_u);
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

void BigMasterAudioProcessorEditor::setMetersVisible(bool visible)
{
    metersPanel.setVisible(visible);
    if (visible) metersPanel.toFront(false);
    metersBtn.setToggleState(visible, juce::dontSendNotification);
}

void BigMasterAudioProcessorEditor::notYet(juce::Component& c, const juce::String& step)
{
    if (auto* tc = dynamic_cast<juce::SettableTooltipClient*>(&c))
        tc->setTooltip("Arrive à l'étape "_u + step);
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
    for (int i = 0; i < 4; ++i)
        analogModelBtns[static_cast<size_t>(i)].setBounds(190 + (i % 2) * 70, 480 + (i / 2) * 36, 64, 28);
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
    metersPanel.setBounds(8, 72, 664, 752);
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

    glueL.setValueDb(t.glueGrDb[0].exchange(0.0f));
    glueM.setValueDb(t.glueGrDb[1].exchange(0.0f));
    glueH.setValueDb(t.glueGrDb[2].exchange(0.0f));
    detailMeter.setValueDb(t.detailUpDb.exchange(0.0f));
    const float clipNow = t.clipDb.exchange(0.0f);
    const float limNow  = t.limGrDb.exchange(0.0f);
    clipMeter.setValueDb(clipNow);
    limMeter.setValueDb(limNow);
    analogMeter.setValueDb(t.analogDrive.exchange(0.0f));
    widthIndicator.setValues(t.stereoWidth.load(), t.correlation.load());

    std::array<float, SpectralDisplay::kBands> curve {};
    for (size_t i = 0; i < curve.size(); ++i) curve[i] = t.spectralCurveDb[i].load();
    spectralDisplay.setCurve(curve);

    // Analyse des échantillons de sortie (spectre, goniomètre…) : thread UI uniquement
    analyser.pull(proc.getScopeFifo());
    if (++analyseCounter >= 2)
    {
        analyseCounter = 0;
        analyser.analyse(proc.getSampleRate() > 0.0 ? proc.getSampleRate() : 48000.0);
        std::array<float, MetersButton::kBins> spec {};
        analyser.miniBins(spec);
        for (size_t i = 0; i < spec.size(); ++i) t.miniSpectrumDb[i].store(spec[i]);
        metersBtn.setSpectrum(spec);
        if (metersPanel.isVisible())
            metersPanel.update(t, analyser, paramOn(BMParamIDs::limTP));
    }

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
    {
        const int model = juce::roundToInt(proc.getAPVTS().getRawParameterValue(BMParamIDs::analogModel)->load());
        for (int i = 0; i < 4; ++i)
            analogModelBtns[static_cast<size_t>(i)].setToggleState(i == model, juce::dontSendNotification);
    }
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
    const float target = std::clamp((limNow + clipNow) / 8.0f, 0.0f, 1.0f) * 0.8f + 0.2f;
    mascotIntensity += 0.15f * (target - mascotIntensity);
    updateAnimations();

    refreshTopBar();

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

void BigMasterAudioProcessorEditor::updateAnimations()
{
    auto& t = proc.getTelemetry();
    const bool anim = proc.getUiAnimations();
    using A = BigMasterAudioProcessor::AutoState;
    const auto as = proc.getAutoState();

    // Logo : chaque barre suit une zone du spectre de sortie (montée rapide, retombée douce)
    const int nBars = juce::jlimit(1, static_cast<int>(logoBars.size()), static_cast<int>((logoRect.getWidth() - 16.0f) / 6.0f));
    for (int b = 0; b < nBars; ++b)
    {
        float v = 0.0f;
        if (anim)
        {
            const int bin = juce::jlimit(0, MetersButton::kBins - 1, b * MetersButton::kBins / nBars);
            v = juce::jlimit(0.0f, 1.0f, (t.miniSpectrumDb[static_cast<size_t>(bin)].load() + 66.0f) / 54.0f);
        }
        auto& lb = logoBars[static_cast<size_t>(b)];
        lb += (v > lb ? 0.55f : 0.10f) * (v - lb);
    }

    // Halo du logo et bouche : suivent le niveau perçu (momentary) et ses coups (kick)
    const float mom = t.lufsMomentary.load();
    const float lvl = anim ? juce::jlimit(0.0f, 1.0f, (mom + 30.0f) / 24.0f) : 0.0f;
    logoGlow += 0.12f * (lvl - logoGlow);
    const float jump = mom - lastMomentary;
    lastMomentary = mom;
    kickEnv = anim && jump > 0.6f && mom > -40.0f ? std::min(1.0f, kickEnv + jump * 0.25f) : kickEnv * 0.86f;

    // Clignement toutes les 3 à 7 s (8 images)
    if (anim && blinkFrame < 0 && --nextBlink <= 0) { blinkFrame = 0; nextBlink = 180 + animRandom.nextInt(240); }
    float blink = 0.0f;
    if (blinkFrame >= 0)
    {
        blink = std::sin(juce::MathConstants<float>::pi * static_cast<float>(blinkFrame) / 8.0f);
        if (++blinkFrame > 8) blinkFrame = -1;
    }

    // Regard vers le bouton AUTO pendant la capture / l'analyse ; éclat de la dent quand c'est fini
    const float lookTarget = anim && (as == A::capturing || as == A::analysing || as == A::readingReference) ? 1.0f : 0.0f;
    lookPos += 0.12f * (lookTarget - lookPos);
    const int asInt = static_cast<int>(as);
    if (anim && as == A::done && lastAutoStateForAnim != asInt) sparkle = 1.0f;
    lastAutoStateForAnim = asInt;
    sparkle *= 0.965f;

    mascotAnim.blink = blink;
    mascotAnim.look = lookPos;
    mascotAnim.bounce = kickEnv;
    mascotAnim.sparkle = sparkle > 0.02f ? sparkle : 0.0f;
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
        BigMasterLookAndFeel::drawHeaderMascot(g, { 34.0f, 84.0f, 104.0f, 70.0f }, mascotIntensity, bypassed, mascotMouth, mascotAnim);
        g.restoreState();

        // Onde derrière le logo (comme le bandeau BigVoix) : forme fixe + spectre de sortie en direct
        int barIndex = 0;
        for (float wx = logoRect.getX() + 8.0f; wx < logoRect.getRight() - 8.0f; wx += 6.0f, ++barIndex)
        {
            const float env = std::sin(static_cast<float>(barIndex) * 0.37f) * 0.5f
                            + std::cos(static_cast<float>(barIndex) * 0.83f) * 0.5f;
            const float live = bypassed ? 0.0f : logoBars[static_cast<size_t>(juce::jmin(barIndex, static_cast<int>(logoBars.size()) - 1))];
            const float amp = juce::jlimit(0.0f, 1.0f, 0.35f * std::abs(env) + 0.75f * live);
            const float h = 6.0f + amp * (logoRect.getHeight() - 18.0f);
            g.setColour(waveformBg.interpolatedWith(neonHalo, 0.45f * live).withAlpha(0.55f + 0.35f * live));
            g.fillRoundedRectangle(wx, logoRect.getCentreY() - h * 0.5f, 3.0f, h, 1.5f);
        }
        const juce::String logo = juce::String(JucePlugin_Name).toUpperCase();
        g.setFont(makeFont(44.0f, true, true));
        if (logoGlow > 0.02f && ! bypassed)
        {
            // Halo néon qui respire avec le volume
            g.setColour(neonHalo.withAlpha(0.25f * logoGlow));
            for (const auto& off : { juce::Point<float>(-2.0f, 0.0f), juce::Point<float>(2.0f, 0.0f), juce::Point<float>(0.0f, -2.0f), juce::Point<float>(0.0f, 3.0f) })
                g.drawText(logo, logoRect + off, juce::Justification::centred, false);
        }
        g.setColour(neonHalo.withAlpha(0.7f));
        g.drawText(logo, logoRect.translated(0.0f, 2.0f), juce::Justification::centred, false);
        g.setColour(logoNeonCore);
        g.drawText(logo, logoRect, juce::Justification::centred, false);

        // Preset en cours (* = modifié depuis le chargement)
        auto& ses = proc.getSession();
        g.setFont(makeFont(11.0f, true));
        g.setColour(lavenderMuted);
        g.drawText(ses.getPresetName() + (ses.isModified() ? " *" : ""),
                   juce::Rectangle<float>(logoRect.getX(), 141.0f, logoRect.getWidth(), 14.0f), juce::Justification::centred, false);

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

    // Courbe de l'EQ (réponse statique réelle Bass + Air)
    {
        const auto r = eqCurveRect;
        g.setColour(woodDarkBg.darker(0.5f));
        g.fillRoundedRectangle(r, 6.0f);
        const float bass = proc.getAPVTS().getRawParameterValue(BMParamIDs::bass)->load();
        const float air  = proc.getAPVTS().getRawParameterValue(BMParamIDs::air)->load();
        const bool on = eqLed.getToggleState();
        auto respDb = [&](float hz) { return bm::EqModule::displayDb(hz, bass, air); };   // vraie réponse du module
        juce::Path p;
        for (int i = 0; i <= 80; ++i)
        {
            const float hz = 20.0f * std::pow(1000.0f, static_cast<float>(i) / 80.0f);
            const float x = r.getX() + r.getWidth() * static_cast<float>(i) / 80.0f;
            const float y = r.getCentreY() - std::clamp(respDb(hz), -10.0f, 10.0f) / 10.0f * r.getHeight() * 0.44f;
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
    paintAutoBanner(g);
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
    m.addSectionHeader("Simulation d'écoute (approximation)"_u);
    for (int i = 0; i < BMChoices::monitor.size(); ++i)
        m.addItem(1 + i, BMChoices::monitor[i], true, mon->getIndex() == i);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&monitorBtn),
                    [this](int r) { if (r > 0) setParam(BMParamIDs::monitor, static_cast<float>(r - 1)); });
}

void BigMasterAudioProcessorEditor::showMainMenu()
{
    auto* os = dynamic_cast<juce::AudioParameterChoice*>(proc.getAPVTS().getParameter(BMParamIDs::analogOS));
    juce::PopupMenu m;
    const bool hasDefault = BMSession::getDefaultFile().existsAsFile();
    m.addItem(1, "Enregistrer comme réglage par défaut"_u);
    m.addItem(4, "Charger le réglage par défaut"_u, hasDefault);
    m.addItem(5, "Revenir aux réglages d'usine"_u);
    m.addItem(6, "Supprimer le réglage par défaut"_u, hasDefault);
    m.addSeparator();

    juce::PopupMenu osMenu;
    osMenu.addItem(10, "x2 (défaut)"_u, true, os->getIndex() == 0);
    osMenu.addItem(11, "x4", true, os->getIndex() == 1);
    m.addSubMenu("Suréchantillonnage ANALOG"_u, osMenu);

    juce::PopupMenu sizeMenu;
    const int sizes[] = { 60, 70, 80, 90, 100, 110, 125, 140, 160 };
    const int cur = juce::roundToInt(100.0f * static_cast<float>(getWidth()) / kBaseWidth);
    for (int sz : sizes)
        sizeMenu.addItem(sz, juce::String(sz) + " %", true, std::abs(cur - sz) <= 1);
    m.addSubMenu("Taille de l'interface", sizeMenu);
    m.addItem(7, "Animations (logo, personnage)", true, proc.getUiAnimations());

    m.addSeparator();
    const int lat = proc.getTelemetry().latencySamples.load();
    m.addItem(2, "Latence : " + juce::String(proc.getLatencyMs(), 2) + " ms (" + juce::String(lat) + " éch.)"_u, false);
    m.addItem(3, juce::String(JucePlugin_Name) + " v" JucePlugin_VersionString " - BigAudio", false);

    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&menuBtn),
                    [this](int r)
                    {
                        auto& ses = proc.getSession();
                        if (r == 1) ses.saveAsDefault();
                        else if (r == 4) ses.loadDefault();
                        else if (r == 5) ses.resetToFactory();
                        else if (r == 6) BMSession::getDefaultFile().deleteFile();
                        else if (r == 10 || r == 11) setParam(BMParamIDs::analogOS, static_cast<float>(r - 10));
                        else if (r == 7) proc.setUiAnimations(! proc.getUiAnimations());
                        else if (r >= 60 && r <= 160)
                            setSize(juce::roundToInt(kBaseWidth * r / 100.0f), juce::roundToInt(kBaseHeight * r / 100.0f));
                    });
}

void BigMasterAudioProcessorEditor::refreshTopBar()
{
    auto& ses = proc.getSession();
    aBtn.setToggleState(ses.getSlot() == 0, juce::dontSendNotification);
    bBtn.setToggleState(ses.getSlot() == 1, juce::dontSendNotification);
    abCopyBtn.setButtonText(ses.getSlot() == 0 ? "A>B" : "B>A");
    abCopyBtn.setTooltip(ses.getSlot() == 0 ? "Copie A dans B" : "Copie B dans A");
    undoBtn.setAlpha(ses.canUndo() ? 1.0f : 0.4f);
    redoBtn.setAlpha(ses.canRedo() ? 1.0f : 0.4f);

    using S = BigMasterAudioProcessor::AutoInputState;
    const auto st = proc.getAutoInputState();
    juce::String txt = "Auto In";
    if (st == S::listening)
    {
        const float left = BigMasterAudioProcessor::kAutoInputSeconds * (1.0f - proc.getAutoInputProgress());
        txt = proc.getAutoInputProgress() <= 0.0f ? juce::String::fromUTF8("Écoute…") : "Ecoute " + juce::String(juce::roundToInt(std::ceil(left))) + " s";
    }
    else if (st == S::adjusting)
        txt = juce::String::fromUTF8("Réglage…");
    if (autoInputBtn.getButtonText() != txt) autoInputBtn.setButtonText(txt);
    autoInputBtn.setAlpha(st == S::idle || (frameCounter / 15) % 2 == 0 ? 1.0f : 0.6f);

    // AUTO : compte à rebours pendant la capture, clignote pendant l'analyse
    using A = BigMasterAudioProcessor::AutoState;
    const auto as = proc.getAutoState();
    const bool busy = as == A::capturing || as == A::analysing || as == A::readingReference;
    juce::String at = "AUTO";
    if (as == A::capturing && proc.getAutoProgress() > 0.0f)
        at = juce::String(juce::roundToInt(std::ceil(BigMasterAudioProcessor::kAutoCaptureSeconds * (1.0f - proc.getAutoProgress())))) + " s";
    if (autoBtn.getButtonText() != at) autoBtn.setButtonText(at);
    if (static_cast<bool>(autoBtn.getProperties().getWithDefault("running", false)) != busy)
    {
        autoBtn.getProperties().set("running", busy);
        autoBtn.repaint();
    }
    autoBtn.setAlpha(! busy || (frameCounter / 15) % 2 == 0 ? 1.0f : 0.7f);
    const bool active = as != A::idle;
    if (active || autoWasActive) canvas.repaint(140, 90, 450, 62);
    autoWasActive = active;
}

void BigMasterAudioProcessorEditor::paintAutoBanner(juce::Graphics& g)
{
    using A = BigMasterAudioProcessor::AutoState;
    const auto as = proc.getAutoState();
    if (as == A::idle) return;
    const juce::Rectangle<float> r(150.0f, 96.0f, 430.0f, 50.0f);   // sur le bandeau du logo
    const bool fail = as == A::failed;
    const auto accent = fail ? juce::Colour(0xFFF43F5E) : juce::Colour(0xFFFF2E63);
    g.setColour(woodDarkBg.withAlpha(0.96f));
    g.fillRoundedRectangle(r, 9.0f);
    g.setColour(accent);
    g.drawRoundedRectangle(r, 9.0f, 1.6f);

    juce::String line1, line2;
    const float prog = proc.getAutoProgress();
    const auto tname = proc.getAutoTarget().name;
    switch (as)
    {
        case A::readingReference: line1 = juce::String::fromUTF8("Analyse du morceau de référence…"); line2 = "Recherche de son passage le plus fort"; break;
        case A::capturing:
            line1 = prog <= 0.0f ? juce::String::fromUTF8("Lance la lecture sur le passage le plus fort du morceau")
                                 : juce::String::fromUTF8("Capture du passage fort…");
            line2 = juce::String::fromUTF8("Cible : ") + tname + juce::String::fromUTF8("  ·  re-clic sur AUTO pour annuler");
            break;
        case A::analysing: line1 = juce::String::fromUTF8("Recherche du meilleur réglage…"); line2 = juce::String::fromUTF8("Cible : ") + tname + juce::String::fromUTF8("  ·  la lecture peut continuer"); break;
        case A::done: line1 = proc.getAutoMessage(); line2 = juce::String::fromUTF8("Réglage appliqué : ajuste à ton goût, ou la flèche Annuler (en haut) pour revenir"); break;
        case A::failed: line1 = "AUTO impossible : " + proc.getAutoMessage(); line2 = juce::String::fromUTF8("Relance AUTO pendant la lecture du morceau"); break;
        case A::idle: break;
    }
    g.setColour(juce::Colours::white);
    g.setFont(makeFont(13.0f, true));
    g.drawText(line1, r.withTrimmedLeft(14.0f).withTrimmedRight(14.0f).withHeight(24.0f).translated(0.0f, 3.0f), juce::Justification::centredLeft, true);
    g.setColour(lavenderAccent.withAlpha(0.85f));
    g.setFont(makeFont(10.5f, false));
    g.drawText(line2, r.withTrimmedLeft(14.0f).withTrimmedRight(14.0f).withTrimmedTop(24.0f).withHeight(16.0f), juce::Justification::centredLeft, true);
    if (as == A::capturing || as == A::analysing)
    {
        const auto bar = juce::Rectangle<float>(r.getX() + 10.0f, r.getBottom() - 6.0f, r.getWidth() - 20.0f, 3.0f);
        g.setColour(juce::Colours::white.withAlpha(0.12f));
        g.fillRoundedRectangle(bar, 1.5f);
        g.setColour(accent);
        g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * juce::jlimit(0.0f, 1.0f, prog)), 1.5f);
    }
}

void BigMasterAudioProcessorEditor::showAutoMenu()
{
    using A = BigMasterAudioProcessor::AutoState;
    const auto as = proc.getAutoState();
    if (as == A::capturing || as == A::analysing || as == A::readingReference)
    {
        proc.cancelAuto();                                  // re-clic pendant l'AUTO = annuler
        return;
    }
    const auto folder = bm::autom::targetsFolder();
    const auto files = folder.findChildFiles(juce::File::findFiles, false, "*.json");
    const auto cur = proc.getAutoTarget().name;

    juce::PopupMenu m;
    m.addItem(1, juce::String::fromUTF8("Lancer AUTO  (") + bm::autom::characterName(proc.getAutoCharacter()) + ", cible : " + cur + ")");
    m.addSeparator();
    m.addSectionHeader(juce::String::fromUTF8("Caractère"));
    const auto ch = proc.getAutoCharacter();
    m.addItem(30, juce::String::fromUTF8("Équilibré (Clip + Limiter)"), true, ch == bm::autom::Character::balanced);
    m.addItem(31, "Clean (plus de limiteur, son plus propre)", true, ch == bm::autom::Character::clean);
    m.addItem(32, "Punch (plus de clipper, attaques plus franches)", true, ch == bm::autom::Character::punch);
    m.addSeparator();
    m.addSectionHeader("Cible");
    m.addItem(10, juce::String::fromUTF8("Commerciale (−9 LUFS, rap / pop moderne)"), true, cur == "Commerciale");
    for (int i = 0; i < files.size(); ++i)
        m.addItem(100 + i, files[i].getFileNameWithoutExtension(), true, files[i].getFileNameWithoutExtension() == cur);
    m.addItem(20, juce::String::fromUTF8("Depuis un morceau de référence…"));
    m.addItem(21, juce::String::fromUTF8("Enregistrer la cible actuelle"), cur != "Commerciale");
    m.addItem(22, "Ouvrir le dossier des cibles (JSON modifiables)");

    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&autoBtn),
                    [this, files, folder](int r)
                    {
                        if (r == 1) proc.startAuto();
                        else if (r >= 30 && r <= 32) { proc.setAutoCharacter(static_cast<bm::autom::Character>(r - 30)); proc.startAuto(); }
                        else if (r == 10) proc.setAutoTarget(bm::autom::Target::commercial());
                        else if (r >= 100 && r - 100 < files.size())
                        {
                            bm::autom::Target t;
                            if (bm::autom::Target::fromJson(files[r - 100].loadFileAsString(), t))
                            {
                                t.name = files[r - 100].getFileNameWithoutExtension();
                                proc.setAutoTarget(t);
                            }
                            else
                                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Cible illisible",
                                                                       juce::String::fromUTF8("Le fichier JSON n'a pas pu être lu : ") + files[r - 100].getFileName());
                        }
                        else if (r == 20)
                        {
                            refChooser = std::make_unique<juce::FileChooser>(juce::String::fromUTF8("Morceau de référence"), juce::File(),
                                                                             "*.wav;*.aif;*.aiff;*.flac;*.mp3");
                            refChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                                    [this](const juce::FileChooser& fc)
                                                    {
                                                        const auto f = fc.getResult();
                                                        if (f.existsAsFile()) proc.startAutoWithReference(f);
                                                    });
                        }
                        else if (r == 21)
                        {
                            auto t = proc.getAutoTarget();
                            auto name = t.name.fromFirstOccurrenceOf(": ", false, false);
                            if (name.isEmpty()) name = t.name;
                            folder.createDirectory();
                            const auto f = folder.getChildFile(juce::File::createLegalFileName(name.trim()) + ".json");
                            t.name = f.getFileNameWithoutExtension();
                            if (f.replaceWithText(t.toJson())) proc.setAutoTarget(t);
                        }
                        else if (r == 22)
                        {
                            folder.createDirectory();
                            const auto ex = folder.getChildFile("Commerciale perso.json");
                            if (! ex.existsAsFile())
                            {
                                auto t = bm::autom::Target::commercial();
                                t.name = "Commerciale perso";
                                ex.replaceWithText(t.toJson());
                            }
                            folder.startAsProcess();
                        }
                        canvas.repaint();
                    });
}

void BigMasterAudioProcessorEditor::showPresetMenu()
{
    auto& ses = proc.getSession();
    const auto& fac = ses.getFactoryPresets();
    const auto user = ses.getUserPresetFiles();
    const auto cur = ses.getPresetName();

    juce::PopupMenu m;
    m.addItem(1, juce::String::fromUTF8("Enregistrer le preset…"));
    m.addItem(2, juce::String::fromUTF8("Preset précédent"));
    m.addItem(3, "Preset suivant");
    m.addSeparator();
    m.addSectionHeader("Presets d'usine");
    juce::StringArray cats;
    for (const auto& f : fac) cats.addIfNotAlreadyThere(f.category);
    for (const auto& c : cats)
    {
        juce::PopupMenu sub;
        for (size_t i = 0; i < fac.size(); ++i)
            if (fac[i].category == c) sub.addItem(100 + static_cast<int>(i), fac[i].name, true, fac[i].name == cur);
        m.addSubMenu(c, sub);
    }
    m.addSeparator();
    m.addSectionHeader("Mes presets");
    if (user.isEmpty()) m.addItem(4, "(aucun pour l'instant)", false);
    for (int i = 0; i < user.size(); ++i)
        m.addItem(1000 + i, user[i].getFileNameWithoutExtension(), true, user[i].getFileNameWithoutExtension() == cur);
    m.addSeparator();
    m.addItem(5, "Ouvrir le dossier des presets");

    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&presetBtn),
                    [this, user](int r)
                    {
                        auto& s = proc.getSession();
                        if (r == 1) showSavePresetDialog();
                        else if (r == 2) s.stepPreset(-1);
                        else if (r == 3) s.stepPreset(1);
                        else if (r == 5)
                        {
                            BMSession::getPresetsFolder().createDirectory();
                            BMSession::getPresetsFolder().startAsProcess();
                        }
                        else if (r >= 1000 && r - 1000 < user.size()) s.loadUserPreset(user[r - 1000]);
                        else if (r >= 100 && r < 1000) s.loadFactoryPreset(r - 100);
                        canvas.repaint();
                    });
}

void BigMasterAudioProcessorEditor::showSavePresetDialog()
{
    saveDialog = std::make_unique<juce::AlertWindow>("Enregistrer le preset",
                                                     "Nom du preset (dans Documents/" JucePlugin_Name "/Presets) :",
                                                     juce::MessageBoxIconType::NoIcon, this);
    auto cur = proc.getSession().getPresetName();
    saveDialog->addTextEditor("name", cur == "Neutre" ? juce::String("Mon preset") : cur);
    saveDialog->addButton("Enregistrer", 1, juce::KeyPress(juce::KeyPress::returnKey));
    saveDialog->addButton("Annuler", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    saveDialog->enterModalState(true, juce::ModalCallbackFunction::create([this](int r)
    {
        if (r == 1 && saveDialog != nullptr)
        {
            const auto name = saveDialog->getTextEditorContents("name");
            auto file = BMSession::getPresetsFolder().getChildFile(juce::File::createLegalFileName(name.trim()) + ".bmpreset");
            if (file.existsAsFile())
            {
                auto opts = juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::QuestionIcon)
                                                     .withTitle("Preset existant")
                                                     .withMessage(juce::String::fromUTF8("Remplacer le preset « ") + name.trim() + juce::String::fromUTF8(" » ?"))
                                                     .withButton("Remplacer", 1).withButton("Annuler", 0)
                                                     .withAssociatedComponent(this);
                juce::Component::SafePointer<BigMasterAudioProcessorEditor> safe(this);
                juce::AlertWindow::showAsync(opts, [safe, name](int choice)
                {
                    if (safe != nullptr && choice == 1)
                    {
                        safe->proc.getSession().saveUserPreset(name);
                        safe->canvas.repaint();
                    }
                });
            }
            else
            {
                proc.getSession().saveUserPreset(name);
                canvas.repaint();
            }
        }
        saveDialog.reset();
    }), false);
}
