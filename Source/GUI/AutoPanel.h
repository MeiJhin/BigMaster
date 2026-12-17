#pragma once

// ---------------------------------------------------------------------------
// Écran AUTO : remplace les modules pendant tout le déroulé de l'AUTO.
//   1. Préparer  : caractère (Équilibré / Clean / Punch) + cible (Commerciale, référence, mes cibles)
//   2. Capturer  : forme d'onde du passage fort qui se remplit, compte à rebours
//   3. Analyser  : balayage de la capture, passes de réglage sur la copie invisible
//   4. Écouter   : mesures avant → après, courbe tonale vs cible, réglages ; Avant / Après, Garder, Annuler
// Le réglage est appliqué dès la fin de l'analyse (on l'entend tout de suite) : « Annuler » revient en arrière.
// Style Big Master (palette BigAudio, accent AUTO #FF2E63). Thread message uniquement.
// ---------------------------------------------------------------------------

#include "BigMasterLookAndFeel.h"
#include "../PluginProcessor.h"
#include "../Auto/AutoEngine.h"
#include <functional>
#include <map>

class AutoPanel final : public juce::Component
{
public:
    explicit AutoPanel(BigMasterAudioProcessor& p) : proc(p)
    {
        auto add = [this](PanelButton& b) { addChildComponent(b); };
        for (auto* b : { &closeBtn, &chBalanced, &chClean, &chPunch, &tgCommercial, &tgReference, &tgCustom,
                         &startBtn, &cancelBtn, &beforeBtn, &afterBtn, &keepBtn, &revertBtn, &retryBtn,
                         &saveTargetBtn, &folderBtn })
            add(*b);

        closeBtn.setTooltip("Fermer l'écran AUTO (pendant la capture ou l'analyse : annule ; après : garde le réglage)"_u);
        closeBtn.onClick = [this] { closeRequested(); };

        chBalanced.onClick = [this] { proc.setAutoCharacter(bm::autom::Character::balanced); repaint(); };
        chClean.onClick    = [this] { proc.setAutoCharacter(bm::autom::Character::clean);    repaint(); };
        chPunch.onClick    = [this] { proc.setAutoCharacter(bm::autom::Character::punch);    repaint(); };

        tgCommercial.onClick = [this] { pendingRef = juce::File(); proc.setAutoTarget(bm::autom::Target::commercial()); repaint(); };
        tgReference.onClick  = [this] { chooseReference(); };
        tgCustom.onClick     = [this] { showCustomTargets(); };
        saveTargetBtn.onClick = [this] { saveCurrentTarget(); };
        folderBtn.onClick     = [this] { openTargetsFolder(); };

        startBtn.onClick  = [this] { start(); };
        cancelBtn.onClick = [this] { closeRequested(); };
        retryBtn.onClick  = [this] { proc.dismissAuto(); start(); };
        beforeBtn.onClick = [this] { proc.setAutoCompareBefore(true);  repaint(); };
        afterBtn.onClick  = [this] { proc.setAutoCompareBefore(false); repaint(); };
        keepBtn.onClick   = [this] { proc.keepAuto();   if (onClose) onClose(); };
        revertBtn.onClick = [this] { proc.revertAuto(); if (onClose) onClose(); };

        chBalanced.setTooltip("Clipper et limiteur se partagent le travail"_u);
        chClean.setTooltip("Le limiteur fait l'essentiel : son plus lisse, plus propre"_u);
        chPunch.setTooltip("Le clipper attaque les crêtes : plus d'impact, plus de mordant"_u);
        tgCommercial.setTooltip("Équilibre moyen de masters modernes, environ −9 LUFS court terme"_u);
        tgReference.setTooltip("Choisis un morceau (WAV, AIFF, FLAC, MP3) : Big Master vise son volume, sa largeur et son équilibre"_u);
        tgCustom.setTooltip("Tes cibles enregistrées (fichiers JSON dans Documents/Big Master/Cibles)"_u);
        beforeBtn.setTooltip("Écoute les réglages d'avant l'AUTO"_u);
        afterBtn.setTooltip("Écoute le réglage proposé par l'AUTO"_u);
        keepBtn.setTooltip("Garde le réglage et revient aux modules (tout reste réglable à la main)"_u);
        revertBtn.setTooltip("Revient exactement aux réglages d'avant l'AUTO"_u);
    }

    std::function<void()> onClose;

    // Appelé à 60 Hz par l'éditeur quand l'écran est visible.
    void tick(float momentaryLufs)
    {
        ++frame;
        momentary = momentaryLufs;
        layoutButtons();
        repaint();
    }

    // Annule / garde selon l'étape, puis ferme (bouton X ou clic sur AUTO pendant le déroulé).
    void closeRequested()
    {
        using A = BigMasterAudioProcessor::AutoState;
        switch (proc.getAutoState())
        {
            case A::capturing: case A::analysing: case A::readingReference: proc.cancelAuto(); break;
            case A::done:   proc.keepAuto(); break;
            case A::failed: proc.dismissAuto(); break;
            case A::idle:   break;
        }
        if (onClose) onClose();
    }

    void resized() override { layoutButtons(); }

    void paint(juce::Graphics& g) override
    {
        using namespace BMColors;
        using A = BigMasterAudioProcessor::AutoState;
        const auto r = getLocalBounds().toFloat();
        const auto as = proc.getAutoState();

        // Fond : panneau sombre, liseré AUTO, léger halo en haut
        g.setColour(woodDarkBg);
        g.fillRoundedRectangle(r, 12.0f);
        juce::ColourGradient halo(autoRed.withAlpha(0.20f), r.getCentreX(), r.getY(), autoRed.withAlpha(0.0f), r.getCentreX(), r.getY() + 180.0f, false);
        g.setGradientFill(halo);
        g.fillRoundedRectangle(r.withHeight(180.0f), 12.0f);
        g.setColour(autoRed.withAlpha(0.85f));
        g.drawRoundedRectangle(r.reduced(0.75f), 12.0f, 1.5f);

        // En-tête : titre + étapes
        g.setColour(autoRed);
        g.setFont(makeFont(26.0f, true, true));
        g.drawText("AUTO", juce::Rectangle<float>(22.0f, 14.0f, 110.0f, 34.0f), juce::Justification::centredLeft, false);
        const int step = as == A::idle ? 0 : (as == A::capturing || as == A::readingReference) ? 1 : as == A::analysing ? 2 : 3;
        const char* names[] = { "Préparer", "Capturer", "Analyser", "Écouter" };
        float sx = 126.0f;
        for (int i = 0; i < 4; ++i)
        {
            const bool cur = i == step, past = i < step && as != A::failed;
            const juce::Rectangle<float> pill(sx, 20.0f, 104.0f, 24.0f);
            g.setColour(cur ? autoRed : past ? autoRed.withAlpha(0.28f) : juce::Colours::white.withAlpha(0.06f));
            g.fillRoundedRectangle(pill, 12.0f);
            g.setColour(cur ? juce::Colours::white : past ? lavenderAccent : lavenderMuted.withAlpha(0.7f));
            g.setFont(makeFont(11.5f, cur));
            g.drawText(juce::String(i + 1) + "  " + juce::String::fromUTF8(names[i]), pill, juce::Justification::centred, false);
            if (i < 3)
            {
                g.setColour(juce::Colours::white.withAlpha(0.15f));
                g.fillRect(pill.getRight() + 2.0f, pill.getCentreY() - 0.5f, 6.0f, 1.0f);
            }
            sx += 112.0f;
        }

        const auto body = juce::Rectangle<float>(22.0f, 62.0f, r.getWidth() - 44.0f, r.getHeight() - 84.0f);
        switch (as)
        {
            case A::idle:             paintReady(g, body); break;
            case A::readingReference:
            case A::capturing:        paintCapture(g, body, as == A::readingReference); break;
            case A::analysing:        paintAnalyse(g, body); break;
            case A::done:             paintReview(g, body); break;
            case A::failed:           paintFailed(g, body); break;
        }
    }

private:
    // ------------------------------------------------------------- boutons
    struct PanelButton final : public juce::Button
    {
        PanelButton(const juce::String& t, juce::Colour c, bool filledStyle = false)
            : juce::Button(t), accent(c), filled(filledStyle) {}
        juce::String subtitle;
        juce::Colour accent;
        bool filled, selected = false;
        void paintButton(juce::Graphics& g, bool over, bool down) override
        {
            using namespace BMColors;
            auto r = getLocalBounds().toFloat().reduced(1.0f);
            const float rad = std::min(10.0f, r.getHeight() * 0.5f);
            const bool on = filled || selected;
            g.setColour(on ? accent.withAlpha(filled ? (down ? 0.75f : over ? 0.95f : 0.85f) : 0.22f)
                           : juce::Colours::white.withAlpha(over ? 0.09f : 0.045f));
            g.fillRoundedRectangle(r, rad);
            g.setColour(on ? accent : juce::Colours::white.withAlpha(over ? 0.35f : 0.18f));
            g.drawRoundedRectangle(r, rad, on ? 1.6f : 1.0f);
            const auto textCol = filled ? juce::Colours::white : selected ? juce::Colours::white : lavenderAccent;
            if (subtitle.isEmpty())
            {
                g.setColour(textCol);
                g.setFont(makeFont(std::min(14.0f, r.getHeight() * 0.48f), true));
                g.drawText(getButtonText(), r, juce::Justification::centred, true);
            }
            else
            {
                g.setColour(textCol);
                g.setFont(makeFont(14.5f, true));
                g.drawText(getButtonText(), r.withTrimmedTop(8.0f).withHeight(20.0f).reduced(10.0f, 0.0f), juce::Justification::centredLeft, true);
                g.setColour(selected ? lavenderAccent : lavenderMuted);
                g.setFont(makeFont(11.0f));
                g.drawFittedText(subtitle, r.withTrimmedTop(30.0f).reduced(10.0f, 2.0f).toNearestInt(), juce::Justification::topLeft, 2, 1.0f);
            }
        }
    };

    BigMasterAudioProcessor& proc;
    int frame = 0;
    float momentary = -100.0f;
    juce::File pendingRef;
    std::unique_ptr<juce::FileChooser> refChooser;

    PanelButton closeBtn { "X", BMColors::lavenderMuted };
    PanelButton chBalanced { "Équilibré"_u, BMColors::autoRed }, chClean { "Clean", BMColors::autoRed }, chPunch { "Punch", BMColors::autoRed };
    PanelButton tgCommercial { "Commerciale", BMColors::autoRed }, tgReference { "Morceau de référence"_u, BMColors::autoRed },
                tgCustom { "Mes cibles", BMColors::autoRed };
    PanelButton startBtn { "LANCER LA CAPTURE", BMColors::autoRed, true }, cancelBtn { "Annuler", BMColors::lavenderMuted };
    PanelButton beforeBtn { "Avant", BMColors::lavenderMuted }, afterBtn { "Après"_u, BMColors::autoRed };
    PanelButton keepBtn { "Garder ce réglage"_u, BMColors::autoRed, true }, revertBtn { "Annuler l'AUTO", BMColors::lavenderMuted };
    PanelButton retryBtn { "Réessayer"_u, BMColors::autoRed, true };
    PanelButton saveTargetBtn { "Enregistrer la cible", BMColors::lavenderMuted }, folderBtn { "Dossier des cibles", BMColors::lavenderMuted };

    enum class TargetKind { commercial, reference, custom };
    TargetKind targetKind() const
    {
        if (pendingRef.existsAsFile()) return TargetKind::reference;
        const auto n = proc.getAutoTarget().name;
        if (n == "Commerciale") return TargetKind::commercial;
        if (n.startsWith(juce::String::fromUTF8("Référence"))) return TargetKind::reference;
        return TargetKind::custom;
    }

    void layoutButtons()
    {
        using A = BigMasterAudioProcessor::AutoState;
        const auto as = proc.getAutoState();
        const int w = getWidth(), h = getHeight();
        // Visibilité appliquée seulement quand elle change (jamais de masquage pendant un clic)
        std::map<juce::Component*, bool> want;
        for (auto* c : getChildren()) want[c] = false;
        struct Shower { std::map<juce::Component*, bool>& m; void operator()(juce::Component& c, bool v = true) const { m[&c] = v; } };
        const Shower show { want };
        closeBtn.setBounds(w - 46, 18, 28, 28);
        show(closeBtn);

        if (as == A::idle)
        {
            const int cw = (w - 44 - 24) / 3;
            const auto ch = proc.getAutoCharacter();
            int x = 22;
            for (auto* b : { &chBalanced, &chClean, &chPunch })
            {
                b->setBounds(x, 214, cw, 64);
                show(*b);
                x += cw + 12;
            }
            chBalanced.selected = ch == bm::autom::Character::balanced;
            chClean.selected    = ch == bm::autom::Character::clean;
            chPunch.selected    = ch == bm::autom::Character::punch;
            chBalanced.subtitle = "Clip et limiteur se partagent le volume"_u;
            chClean.subtitle    = "Le limiteur travaille : son lisse, propre"_u;
            chPunch.subtitle    = "Le clipper mord les crêtes : plus d'impact"_u;

            x = 22;
            for (auto* b : { &tgCommercial, &tgReference, &tgCustom })
            {
                b->setBounds(x, 322, cw, 64);
                show(*b);
                x += cw + 12;
            }
            const auto k = targetKind();
            const auto t = proc.getAutoTarget();
            tgCommercial.selected = k == TargetKind::commercial;
            tgReference.selected  = k == TargetKind::reference;
            tgCustom.selected     = k == TargetKind::custom;
            tgCommercial.subtitle = "−9 LUFS, rap / pop moderne"_u;
            tgReference.subtitle  = pendingRef.existsAsFile() ? pendingRef.getFileName()
                                  : k == TargetKind::reference ? t.name.fromFirstOccurrenceOf(": ", false, false)
                                                               : "Vise le son d'un morceau"_u;
            tgCustom.subtitle     = k == TargetKind::custom ? t.name : "Cibles enregistrées (JSON)"_u;
            saveTargetBtn.setBounds(22, 394, 150, 24);
            folderBtn.setBounds(180, 394, 150, 24);
            show(saveTargetBtn, k != TargetKind::commercial && ! pendingRef.existsAsFile());
            show(folderBtn, true);

            startBtn.setBounds(w / 2 - 150, h - 98, 300, 50);
            show(startBtn, true);
        }
        else if (as == A::capturing || as == A::analysing || as == A::readingReference)
        {
            cancelBtn.setBounds(w / 2 - 80, h - 72, 160, 40);
            show(cancelBtn, true);
        }
        else if (as == A::done)
        {
            const bool before = proc.isAutoComparingBefore();
            beforeBtn.selected = before;
            afterBtn.selected = ! before;
            beforeBtn.setBounds(22, h - 72, 92, 44);
            afterBtn.setBounds(118, h - 72, 92, 44);
            revertBtn.setBounds(w - 22 - 170 - 10 - 210, h - 72, 170, 44);
            keepBtn.setBounds(w - 22 - 210, h - 72, 210, 44);
            for (auto* b : { &beforeBtn, &afterBtn, &revertBtn, &keepBtn }) show(*b);
        }
        else if (as == A::failed)
        {
            retryBtn.setBounds(w / 2 - 170, h - 98, 160, 44);
            cancelBtn.setBounds(w / 2 + 10, h - 98, 160, 44);
            show(retryBtn, true);
            show(cancelBtn, true);
        }
        for (auto& [c, v] : want)
            if (c->isVisible() != v) c->setVisible(v);
    }

    // ------------------------------------------------------------- actions
    void start()
    {
        if (pendingRef.existsAsFile())
        {
            const auto f = pendingRef;
            pendingRef = juce::File();
            proc.startAutoWithReference(f);
        }
        else
            proc.startAuto();
        repaint();
    }

    void chooseReference()
    {
        refChooser = std::make_unique<juce::FileChooser>("Morceau de référence"_u, juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3");
        juce::Component::SafePointer<AutoPanel> safe(this);
        refChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                [safe](const juce::FileChooser& fc)
                                {
                                    if (safe == nullptr) return;
                                    const auto f = fc.getResult();
                                    if (f.existsAsFile()) safe->pendingRef = f;
                                    safe->repaint();
                                });
    }

    void showCustomTargets()
    {
        const auto folder = bm::autom::targetsFolder();
        const auto files = folder.findChildFiles(juce::File::findFiles, false, "*.json");
        const auto cur = proc.getAutoTarget().name;
        juce::PopupMenu m;
        for (int i = 0; i < files.size(); ++i)
            m.addItem(100 + i, files[i].getFileNameWithoutExtension(), true, files[i].getFileNameWithoutExtension() == cur);
        if (files.isEmpty())
            m.addItem(-1, "Aucune cible enregistrée pour l'instant"_u, false);
        m.addSeparator();
        m.addItem(2, "Ouvrir le dossier des cibles (JSON modifiables)");
        juce::Component::SafePointer<AutoPanel> safe(this);
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&tgCustom),
                        [safe, files](int r)
                        {
                            if (safe == nullptr) return;
                            if (r == 2) safe->openTargetsFolder();
                            else if (r >= 100 && r - 100 < files.size())
                            {
                                bm::autom::Target t;
                                if (bm::autom::Target::fromJson(files[r - 100].loadFileAsString(), t))
                                {
                                    t.name = files[r - 100].getFileNameWithoutExtension();
                                    safe->pendingRef = juce::File();
                                    safe->proc.setAutoTarget(t);
                                }
                                else
                                    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Cible illisible",
                                                                           "Le fichier JSON n'a pas pu être lu : "_u + files[r - 100].getFileName());
                            }
                            safe->repaint();
                        });
    }

    void saveCurrentTarget()
    {
        auto t = proc.getAutoTarget();
        auto name = t.name.fromFirstOccurrenceOf(": ", false, false);
        if (name.isEmpty()) name = t.name;
        const auto folder = bm::autom::targetsFolder();
        folder.createDirectory();
        const auto f = folder.getChildFile(juce::File::createLegalFileName(name.trim()) + ".json");
        t.name = f.getFileNameWithoutExtension();
        if (f.replaceWithText(t.toJson())) proc.setAutoTarget(t);
        repaint();
    }

    void openTargetsFolder()
    {
        const auto folder = bm::autom::targetsFolder();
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

    // ------------------------------------------------------------- dessin
    static void sectionTitle(juce::Graphics& g, const juce::String& t, float x, float y)
    {
        using namespace BMColors;
        g.setColour(lavenderMuted);
        g.setFont(makeFont(11.5f, true));
        g.drawText(t, juce::Rectangle<float>(x, y, 400.0f, 16.0f), juce::Justification::centredLeft, false);
    }

    void paintSignalLine(juce::Graphics& g, juce::Rectangle<float> r) const
    {
        using namespace BMColors;
        const float lvl = juce::jlimit(0.0f, 1.0f, (momentary + 40.0f) / 34.0f);
        g.setColour(lavenderMuted);
        g.setFont(makeFont(11.0f));
        g.drawText(momentary > -60.0f ? "Signal : " + juce::String(momentary, 1) + " LUFS" : juce::String("Pas de signal : lance la lecture"),
                   r.withWidth(220.0f), juce::Justification::centredLeft, false);
        const auto bar = juce::Rectangle<float>(r.getX() + 226.0f, r.getCentreY() - 3.0f, r.getWidth() - 226.0f, 6.0f);
        g.setColour(juce::Colours::white.withAlpha(0.08f));
        g.fillRoundedRectangle(bar, 3.0f);
        g.setColour(momentary > -60.0f ? autoRed.withAlpha(0.85f) : textDisabled);
        g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * lvl), 3.0f);
    }

    void paintReady(juce::Graphics& g, juce::Rectangle<float> b) const
    {
        using namespace BMColors;
        g.setColour(juce::Colours::white);
        g.setFont(makeFont(21.0f, true));
        g.drawText("Joue le passage le plus fort du morceau", b.withHeight(30.0f), juce::Justification::centredLeft, false);
        g.setColour(lavenderAccent.withAlpha(0.85f));
        g.setFont(makeFont(12.5f));
        g.drawFittedText(juce::String::fromUTF8("Le refrain, le drop. Big Master capture 10 s de signal brut (les blancs ne comptent pas), "
                                                 "puis une copie invisible du plug-in essaie jusqu'à 8 réglages et garde le meilleur. "
                                                 "La lecture n'est jamais interrompue."),
                         b.withTrimmedTop(34.0f).withHeight(40.0f).toNearestInt(), juce::Justification::topLeft, 3, 1.0f);
        paintSignalLine(g, juce::Rectangle<float>(b.getX(), 124.0f, b.getWidth(), 18.0f));

        sectionTitle(g, "CARACTÈRE"_u, b.getX(), 192.0f);
        sectionTitle(g, "CIBLE", b.getX(), 300.0f);

        g.setColour(lavenderMuted.withAlpha(0.8f));
        g.setFont(makeFont(11.0f));
        g.drawFittedText(juce::String::fromUTF8("Non touchés par l'AUTO : filtres d'entrée, CL / TP, caractère ANALOG, suréchantillonnage, High Quality. "
                                                 "Après l'analyse, tu écoutes avant / après et tu gardes ou annules."),
                         juce::Rectangle<int>(22, 436, getWidth() - 44, 34), juce::Justification::centred, 2, 1.0f);
    }

    void paintWave(juce::Graphics& g, juce::Rectangle<float> r, float filled, float dim, float sweep) const
    {
        using namespace BMColors;
        g.setColour(juce::Colours::black.withAlpha(0.35f));
        g.fillRoundedRectangle(r, 10.0f);
        g.setColour(juce::Colours::white.withAlpha(0.07f));
        g.drawRoundedRectangle(r, 10.0f, 1.0f);
        g.fillRect(r.getX() + 8.0f, r.getCentreY() - 0.5f, r.getWidth() - 16.0f, 1.0f);

        const int n = BigMasterAudioProcessor::kAutoWaveSlices;
        const auto inner = r.reduced(10.0f, 12.0f);
        const float bw = inner.getWidth() / static_cast<float>(n);
        float mx = 1.0e-3f;
        for (int i = 0; i < n; ++i) mx = std::max(mx, proc.getAutoWave(i));
        const float norm = 0.95f / std::max(0.05f, mx);
        const int upTo = juce::roundToInt(filled * static_cast<float>(n));
        for (int i = 0; i < n; ++i)
        {
            const float x = inner.getX() + static_cast<float>(i) * bw;
            float v = proc.getAutoWave(i) * norm;
            v = v > 0.0f ? std::pow(juce::jlimit(0.0f, 1.0f, v), 0.7f) : 0.0f;
            const float hh = std::max(1.0f, v * inner.getHeight() * 0.5f);
            juce::Colour c = i < upTo ? autoRed : juce::Colours::white.withAlpha(0.10f);
            if (sweep >= 0.0f)
            {
                const float d = std::abs(static_cast<float>(i) / static_cast<float>(n) - sweep);
                c = autoRed.interpolatedWith(juce::Colours::white, juce::jlimit(0.0f, 1.0f, 1.0f - d * 12.0f) * 0.8f)
                          .withAlpha(juce::jlimit(0.25f, 1.0f, dim + (1.0f - d * 6.0f)));
            }
            else if (i < upTo)
                c = c.withAlpha(dim);
            g.setColour(c);
            g.fillRect(x + 0.5f, inner.getCentreY() - hh, std::max(1.0f, bw - 1.0f), hh * 2.0f);
        }
        if (sweep >= 0.0f)
        {
            const float sx = inner.getX() + sweep * inner.getWidth();
            juce::ColourGradient gl(autoRed.withAlpha(0.0f), sx - 60.0f, 0.0f, autoRed.withAlpha(0.35f), sx, 0.0f, false);
            g.setGradientFill(gl);
            g.fillRect(juce::Rectangle<float>(sx - 60.0f, r.getY() + 2.0f, 60.0f, r.getHeight() - 4.0f));
            g.setColour(juce::Colours::white.withAlpha(0.9f));
            g.fillRect(sx - 0.75f, r.getY() + 6.0f, 1.5f, r.getHeight() - 12.0f);
        }
        else if (filled > 0.0f && filled < 1.0f)
        {
            const float px = inner.getX() + filled * inner.getWidth();
            g.setColour(juce::Colours::white.withAlpha(0.85f));
            g.fillRect(px - 0.75f, r.getY() + 6.0f, 1.5f, r.getHeight() - 12.0f);
        }
    }

    void paintProgress(juce::Graphics& g, juce::Rectangle<float> r, float p) const
    {
        using namespace BMColors;
        g.setColour(juce::Colours::white.withAlpha(0.08f));
        g.fillRoundedRectangle(r, r.getHeight() * 0.5f);
        g.setColour(autoRed);
        g.fillRoundedRectangle(r.withWidth(std::max(r.getHeight(), r.getWidth() * juce::jlimit(0.0f, 1.0f, p))), r.getHeight() * 0.5f);
        g.setColour(lavenderAccent);
        g.setFont(makeFont(12.0f, true));
        g.drawText(juce::String(juce::roundToInt(100.0f * p)) + " %", r.translated(0.0f, 14.0f), juce::Justification::centred, false);
    }

    void paintCapture(juce::Graphics& g, juce::Rectangle<float> b, bool readingRef) const
    {
        using namespace BMColors;
        const float p = readingRef ? 0.0f : proc.getAutoProgress();
        juce::String title, sub;
        if (readingRef)
        {
            title = "Lecture du morceau de référence…"_u;
            sub = "Recherche de ses 10 secondes les plus fortes, puis la capture commencera."_u;
        }
        else if (p <= 0.0f)
        {
            title = "En attente du signal…"_u;
            sub = "Lance la lecture sur le passage le plus fort : la capture démarre toute seule."_u;
        }
        else
        {
            const int left = juce::roundToInt(std::ceil(BigMasterAudioProcessor::kAutoCaptureSeconds * (1.0f - p)));
            title = "Capture du passage fort : encore " + juce::String(left) + " s";
            sub = "Signal brut, sans traitement. Les blancs sont ignorés : la capture fait une pause s'il n'y a plus de son."_u;
        }
        g.setColour(juce::Colours::white);
        g.setFont(makeFont(21.0f, true));
        g.drawText(title, b.withHeight(30.0f), juce::Justification::centredLeft, false);
        g.setColour(lavenderAccent.withAlpha(0.85f));
        g.setFont(makeFont(12.5f));
        g.drawFittedText(sub, b.withTrimmedTop(34.0f).withHeight(36.0f).toNearestInt(), juce::Justification::topLeft, 2, 1.0f);

        const auto wave = juce::Rectangle<float>(b.getX(), 140.0f, b.getWidth(), 250.0f);
        if (readingRef)
        {
            paintWave(g, wave, 0.0f, 0.4f, -1.0f);
            const float ph = static_cast<float>(frame % 90) / 90.0f;
            g.setColour(autoRed.withAlpha(0.8f));
            for (int i = 0; i < 3; ++i)
            {
                const float a = juce::MathConstants<float>::twoPi * (ph + static_cast<float>(i) / 3.0f);
                g.fillEllipse(wave.getCentreX() + 26.0f * std::cos(a) - 5.0f, wave.getCentreY() + 26.0f * std::sin(a) - 5.0f, 10.0f, 10.0f);
            }
        }
        else
            paintWave(g, wave, p, 0.95f, -1.0f);
        paintProgress(g, juce::Rectangle<float>(b.getX() + 40.0f, 412.0f, b.getWidth() - 80.0f, 8.0f), p);
        paintSignalLine(g, juce::Rectangle<float>(b.getX() + 40.0f, 452.0f, b.getWidth() - 80.0f, 18.0f));
    }

    void paintAnalyse(juce::Graphics& g, juce::Rectangle<float> b) const
    {
        using namespace BMColors;
        const float p = proc.getAutoProgress();
        g.setColour(juce::Colours::white);
        g.setFont(makeFont(21.0f, true));
        g.drawText("Recherche du meilleur réglage…"_u, b.withHeight(30.0f), juce::Justification::centredLeft, false);
        g.setColour(lavenderAccent.withAlpha(0.85f));
        g.setFont(makeFont(12.5f));
        g.drawFittedText("Une copie invisible de Big Master traite la capture, mesure le résultat et corrige, passe après passe. "
                         "Tu peux continuer à écouter."_u,
                         b.withTrimmedTop(34.0f).withHeight(36.0f).toNearestInt(), juce::Justification::topLeft, 2, 1.0f);

        const auto wave = juce::Rectangle<float>(b.getX(), 120.0f, b.getWidth(), 170.0f);
        const float sweep = static_cast<float>(frame % 100) / 100.0f;
        paintWave(g, wave, 1.0f, 0.35f, sweep);

        const auto& t = proc.getAutoTarget();
        const int pass = juce::jlimit(1, 8, static_cast<int>(std::ceil(p * 8.0f + 0.001f)));
        struct Line { juce::String text; int state; };   // 0 à venir, 1 en cours, 2 fait
        const Line lines[] = {
            { "Capture : 10 s du passage fort"_u, 2 },
            { "Mesures : volume, dynamique, largeur stéréo, équilibre sur 31 bandes"_u, p > 0.0f || frame % 60 > 20 ? 2 : 1 },
            { "Cible : "_u + t.name + "  (" + juce::String(t.lufsShort, 1) + " LUFS, caractère " + bm::autom::characterName(proc.getAutoCharacter()) + ")"_u, 2 },
            { "Passe " + juce::String(pass) + " / 8 : essai du réglage, mesure, correction", 1 },
            { "Choix du meilleur essai et application"_u, 0 },
        };
        float y = 308.0f;
        for (const auto& l : lines)
        {
            const auto row = juce::Rectangle<float>(b.getX() + 6.0f, y, b.getWidth() - 12.0f, 20.0f);
            const auto dot = juce::Rectangle<float>(row.getX(), row.getCentreY() - 5.0f, 10.0f, 10.0f);
            if (l.state == 2) { g.setColour(autoRed); g.fillEllipse(dot); }
            else if (l.state == 1)
            {
                const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(frame) * 0.15f);
                g.setColour(autoRed.withAlpha(0.35f + 0.65f * pulse));
                g.drawEllipse(dot.reduced(0.5f), 2.0f);
            }
            else { g.setColour(juce::Colours::white.withAlpha(0.18f)); g.drawEllipse(dot.reduced(0.5f), 1.0f); }
            g.setColour(l.state == 0 ? lavenderMuted.withAlpha(0.6f) : l.state == 1 ? juce::Colours::white : lavenderAccent);
            g.setFont(makeFont(12.5f, l.state == 1));
            g.drawText(l.text, row.withTrimmedLeft(20.0f), juce::Justification::centredLeft, true);
            y += 24.0f;
        }
        paintProgress(g, juce::Rectangle<float>(b.getX() + 40.0f, 444.0f, b.getWidth() - 80.0f, 8.0f), p);
    }

    struct Row { const char* id; const char* label; const char* unit; juce::Colour col; int decimals; };

    void paintReview(juce::Graphics& g, juce::Rectangle<float> b) const
    {
        using namespace BMColors;
        const auto* res = proc.getAutoResult();
        if (res == nullptr) return;
        const auto& in = res->input;
        const auto& out = res->output;
        const auto& t = proc.getAutoTarget();

        g.setColour(juce::Colours::white);
        g.setFont(makeFont(21.0f, true));
        g.drawText(proc.isAutoComparingBefore() ? juce::String("Tu écoutes : AVANT l'AUTO"_u) : juce::String("Réglage appliqué : écoute !"_u),
                   b.withHeight(30.0f), juce::Justification::centredLeft, false);
        g.setColour(lavenderAccent.withAlpha(0.85f));
        g.setFont(makeFont(12.5f));
        g.drawText(juce::String::fromUTF8("Caractère ") + bm::autom::characterName(proc.getAutoCharacter()) + "  ·  cible " + t.name
                       + "  ·  " + juce::String(res->passes) + " passes",
                   b.withTrimmedTop(32.0f).withHeight(18.0f), juce::Justification::centredLeft, true);

        // --- Mesures : avant → après (cible)
        const auto mbox = juce::Rectangle<float>(b.getX(), 112.0f, 278.0f, 178.0f);
        g.setColour(juce::Colours::black.withAlpha(0.3f));
        g.fillRoundedRectangle(mbox, 10.0f);
        sectionTitle(g, "MESURES SUR LE PASSAGE FORT", mbox.getX() + 12.0f, mbox.getY() + 8.0f);
        struct M { juce::String name; float a, o, tg; juce::String unit; };
        const M ms[] = {
            { "Volume (LUFS S)", in.lufsSMax, out.lufsSMax, t.lufsShort, "" },
            { "Dynamique (PSR)", in.psr, out.psr, t.psr, " dB" },
            { "Largeur (Side/Mid)", in.sideToMidDb, out.sideToMidDb, t.sideToMidDb, " dB" },
            { juce::String::fromUTF8("Crête"), in.peakDb, out.peakDb, t.ceilingDb, " dB" },
        };
        float y = mbox.getY() + 32.0f;
        g.setFont(makeFont(10.0f, true));
        g.setColour(lavenderMuted.withAlpha(0.8f));
        g.drawText("AVANT", juce::Rectangle<float>(mbox.getX() + 128.0f, y, 46.0f, 14.0f), juce::Justification::centredRight, false);
        g.drawText(juce::String::fromUTF8("APRÈS"), juce::Rectangle<float>(mbox.getX() + 176.0f, y, 46.0f, 14.0f), juce::Justification::centredRight, false);
        g.drawText("CIBLE", juce::Rectangle<float>(mbox.getX() + 222.0f, y, 46.0f, 14.0f), juce::Justification::centredRight, false);
        y += 18.0f;
        for (const auto& m : ms)
        {
            g.setColour(lavenderAccent);
            g.setFont(makeFont(12.0f));
            g.drawText(m.name, juce::Rectangle<float>(mbox.getX() + 12.0f, y, 120.0f, 28.0f), juce::Justification::centredLeft, false);
            g.setColour(lavenderMuted);
            g.drawText(juce::String(m.a, 1), juce::Rectangle<float>(mbox.getX() + 128.0f, y, 46.0f, 28.0f), juce::Justification::centredRight, false);
            g.setColour(juce::Colours::white);
            g.setFont(makeFont(13.5f, true));
            g.drawText(juce::String(m.o, 1), juce::Rectangle<float>(mbox.getX() + 176.0f, y, 46.0f, 28.0f), juce::Justification::centredRight, false);
            g.setColour(autoRed.withAlpha(0.9f));
            g.setFont(makeFont(12.0f));
            const bool isCeiling = &m == &ms[3];       // la crête est un plafond, pas une valeur à atteindre
            g.drawText((isCeiling ? juce::String::fromUTF8("≤ ") : juce::String()) + juce::String(m.tg, 1),
                       juce::Rectangle<float>(mbox.getX() + 214.0f, y, 54.0f, 28.0f), juce::Justification::centredRight, false);
            y += 30.0f;
        }

        // --- Équilibre tonal : avant, après, cible (31 bandes, relatif au médium)
        const auto tbox = juce::Rectangle<float>(mbox.getRight() + 12.0f, 112.0f, b.getRight() - mbox.getRight() - 12.0f, 178.0f);
        g.setColour(juce::Colours::black.withAlpha(0.3f));
        g.fillRoundedRectangle(tbox, 10.0f);
        sectionTitle(g, "ÉQUILIBRE TONAL"_u, tbox.getX() + 12.0f, tbox.getY() + 8.0f);
        const auto plot = tbox.reduced(14.0f, 0.0f).withTrimmedTop(44.0f).withTrimmedBottom(22.0f);
        constexpr float lo = -28.0f, hi = 18.0f;
        auto yOf = [&](float db) { return plot.getBottom() - (juce::jlimit(lo, hi, db) - lo) / (hi - lo) * plot.getHeight(); };
        auto xOf = [&](int i) { return plot.getX() + plot.getWidth() * static_cast<float>(i) / static_cast<float>(bm::autom::kBands - 1); };
        g.setColour(juce::Colours::white.withAlpha(0.07f));
        for (float db : { -20.0f, -10.0f, 0.0f, 10.0f }) g.fillRect(plot.getX(), yOf(db), plot.getWidth(), 1.0f);
        g.setFont(makeFont(9.5f));
        g.setColour(lavenderMuted.withAlpha(0.7f));
        const std::pair<int, const char*> marks[] = { { 2, "30" }, { 10, "200" }, { 17, "1k" }, { 24, "5k" }, { 29, "16k" } };
        for (const auto& [i, txt] : marks)
            g.drawText(txt, juce::Rectangle<float>(xOf(i) - 15.0f, plot.getBottom() + 4.0f, 30.0f, 12.0f), juce::Justification::centred, false);

        auto curve = [&](const std::array<float, bm::autom::kBands>& v)
        {
            juce::Path pth;
            for (int i = 0; i < bm::autom::kBands; ++i)
            {
                const float px = xOf(i), py = yOf(v[static_cast<size_t>(i)]);
                if (i == 0) pth.startNewSubPath(px, py); else pth.lineTo(px, py);
            }
            return pth;
        };
        {
            juce::Path tp = curve(t.bandsDb), dashed;
            const float dashes[] = { 5.0f, 4.0f };
            juce::PathStrokeType(1.4f).createDashedStroke(dashed, tp, dashes, 2);
            g.setColour(lavenderAccent.withAlpha(0.75f));
            g.fillPath(dashed);
        }
        g.setColour(juce::Colours::white.withAlpha(0.35f));
        g.strokePath(curve(in.bandsDb), juce::PathStrokeType(1.4f, juce::PathStrokeType::curved));
        g.setColour(autoRed);
        g.strokePath(curve(out.bandsDb), juce::PathStrokeType(2.2f, juce::PathStrokeType::curved));
        // Légende
        auto legend = [&](float x, juce::Colour c, const juce::String& s)
        {
            g.setColour(c);
            g.fillRect(x, tbox.getY() + 33.0f, 14.0f, 2.0f);
            g.setColour(lavenderMuted);
            g.setFont(makeFont(10.0f));
            g.drawText(s, juce::Rectangle<float>(x + 18.0f, tbox.getY() + 27.0f, 50.0f, 14.0f), juce::Justification::centredLeft, false);
        };
        legend(tbox.getRight() - 210.0f, juce::Colours::white.withAlpha(0.4f), "avant");
        legend(tbox.getRight() - 145.0f, autoRed, juce::String::fromUTF8("après"));
        legend(tbox.getRight() - 80.0f, lavenderAccent, "cible");

        // --- Réglages proposés : avant → après
        sectionTitle(g, "RÉGLAGES PROPOSÉS"_u, b.getX(), 302.0f);
        const Row rows[] = {
            { BMParamIDs::inputGain,   "INPUT",    " dB", lavenderAccent, 1 },
            { BMParamIDs::spectralAmt, "SPECTRAL", " %",  spectral, 0 },
            { BMParamIDs::glue,        "GLUE",     " %",  comp, 0 },
            { BMParamIDs::detail,      "DETAIL",   " %",  comp, 0 },
            { BMParamIDs::color,       "COLOR",    " %",  analog, 0 },
            { BMParamIDs::width,       "WIDTH",    " %",  stereo, 0 },
            { BMParamIDs::bass,        "BASS",     " dB", eq, 1 },
            { BMParamIDs::air,         "AIR",      " dB", eq, 1 },
            { BMParamIDs::clipGain,    "CLIP",     " dB", clip, 1 },
            { BMParamIDs::limGain,     "LIMITER",  " dB", limiter, 1 },
        };
        const float cw = (b.getWidth() - 4.0f * 8.0f) / 5.0f, chh = 54.0f;
        for (int i = 0; i < 10; ++i)
        {
            const auto& row = rows[i];
            const auto cell = juce::Rectangle<float>(b.getX() + static_cast<float>(i % 5) * (cw + 8.0f), 324.0f + static_cast<float>(i / 5) * (chh + 8.0f), cw, chh);
            const auto it = res->settings.find(row.id);
            const float after = it != res->settings.end() ? it->second : proc.getAutoBeforeValue(row.id);
            const float before = proc.getAutoBeforeValue(row.id);
            const bool changed = std::abs(after - before) > 0.05f;
            g.setColour(row.col.withAlpha(changed ? 0.14f : 0.05f));
            g.fillRoundedRectangle(cell, 8.0f);
            g.setColour(row.col.withAlpha(changed ? 0.8f : 0.25f));
            g.drawRoundedRectangle(cell.reduced(0.5f), 8.0f, 1.0f);
            g.setColour(row.col);
            g.setFont(makeFont(10.5f, true));
            g.drawText(row.label, cell.withTrimmedTop(6.0f).withHeight(14.0f), juce::Justification::centred, false);
            auto fmt = [&](float v)
            {
                const bool signedUnit = juce::String(row.unit) == " dB";
                return (signedUnit && v > 0.04f ? "+" : "") + juce::String(v, row.decimals) + row.unit;
            };
            g.setColour(juce::Colours::white);
            g.setFont(makeFont(15.0f, true));
            g.drawText(fmt(after), cell.withTrimmedTop(19.0f).withHeight(18.0f), juce::Justification::centred, false);
            g.setColour(lavenderMuted.withAlpha(0.85f));
            g.setFont(makeFont(10.0f));
            g.drawText(changed ? "avant " + fmt(before) : juce::String("inchangé"_u), cell.withTrimmedTop(37.0f).withHeight(13.0f),
                       juce::Justification::centred, false);
        }
        g.setColour(lavenderMuted.withAlpha(0.85f));
        g.setFont(makeFont(11.0f));
        g.drawText("Garde le réglage puis affine à l'oreille : tout reste réglable à la main."_u,
                   juce::Rectangle<float>(b.getX(), 452.0f, b.getWidth(), 16.0f), juce::Justification::centred, false);
    }

    void paintFailed(juce::Graphics& g, juce::Rectangle<float> b) const
    {
        using namespace BMColors;
        g.setColour(clipRed);
        g.setFont(makeFont(21.0f, true));
        g.drawText("AUTO impossible", b.withHeight(30.0f), juce::Justification::centredLeft, false);
        g.setColour(juce::Colours::white);
        g.setFont(makeFont(14.0f));
        g.drawFittedText(proc.getAutoMessage(), b.withTrimmedTop(44.0f).withHeight(60.0f).toNearestInt(), juce::Justification::topLeft, 3, 1.0f);
        g.setColour(lavenderAccent.withAlpha(0.85f));
        g.setFont(makeFont(12.5f));
        g.drawFittedText("Tes réglages n'ont pas été modifiés. Relance pendant la lecture du passage le plus fort du morceau."_u,
                         b.withTrimmedTop(110.0f).withHeight(40.0f).toNearestInt(), juce::Justification::topLeft, 2, 1.0f);
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AutoPanel)
};
