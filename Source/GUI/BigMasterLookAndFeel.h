#pragma once

// Habillage Big Master : repris de BigVoix (palette, knobs à graduations, bandeaux « bois »,
// personnage cartoon), décliné pour une interface verticale avec une couleur par module.

#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>
#include <algorithm>

namespace BMColors
{
    // --- Palette BigVoix (identique) ---
    inline const juce::Colour bgCenter         { 0xff3B1054 };
    inline const juce::Colour bgEdge           { 0xff240836 };
    inline const juce::Colour neonHalo         { 0xff9333EA };

    inline const juce::Colour knobActiveTop    { 0xffA855F7 };
    inline const juce::Colour knobActiveBot    { 0xff7E22CE };
    inline const juce::Colour knobHighlight    { 0xffC084FC };
    inline const juce::Colour knobInactiveTop  { 0xff6B7280 };
    inline const juce::Colour knobInactiveBot  { 0xff4B5563 };

    inline const juce::Colour woodDarkBg       { 0xff1A0726 };
    inline const juce::Colour woodGrainLine    { 0xff240B36 };
    inline const juce::Colour woodBorder       { 0xff2E1042 };
    inline const juce::Colour waveformBg       { 0xff4C1D95 };

    inline const juce::Colour logoNeonCore     { 0xffD8B4FE };
    inline const juce::Colour lavenderAccent   { 0xffE9D5FF };
    inline const juce::Colour lavenderMuted    { 0xffA78BFA };
    inline const juce::Colour textDisabled     { 0xff6B7280 };

    inline const juce::Colour meterPurple      { 0xffA855F7 };
    inline const juce::Colour meterPink        { 0xffEC4899 };
    inline const juce::Colour clipRed          { 0xffF43F5E };
    inline const juce::Colour goldTooth        { 0xffFBBF24 };
    inline const juce::Colour tonguePink       { 0xffDB2777 };

    // --- Couleurs de module (néons de la même famille) ---
    inline const juce::Colour spectral         { 0xff22D3EE };  // cyan néon : clarté
    inline const juce::Colour comp             { 0xffA855F7 };  // violet BigVoix : le cœur
    inline const juce::Colour analog           { 0xffFB923C };  // orange tube : chaleur
    inline const juce::Colour stereo           { 0xff818CF8 };  // indigo : espace
    inline const juce::Colour eq               { 0xffEC4899 };  // rose néon : tonalité
    inline const juce::Colour clip             { 0xffFBBF24 };  // or (la dent du personnage)
    inline const juce::Colour limiter          { 0xffF43F5E };  // rouge rosé : le mur
    inline const juce::Colour autoRed          { 0xffFF2E63 };

    // --- Verdicts des mètres ---
    inline const juce::Colour verdictGood      { 0xff38BDF8 };  // bleu = conforme
    inline const juce::Colour verdictWatch     { 0xffF59E0B };  // ambre = à surveiller
    inline const juce::Colour verdictBad       { 0xffF43F5E };  // rouge = problème

    inline juce::Font makeFont(float height, bool bold = false, bool italic = false)
    {
        auto opts = juce::FontOptions(height);
        if (bold && italic) opts = opts.withStyle("Bold Italic");
        else if (bold)      opts = opts.withStyle("Bold");
        else if (italic)    opts = opts.withStyle("Italic");
        return juce::Font(opts);
    }
}

// ---------------------------------------------------------------------------
// Knob rotatif BigVoix : double-clic = défaut, Ctrl/Cmd+clic = saisie clavier.
// Propriétés : "accent" (couleur int64), "bipolar", "hero" (gros knob).
// ---------------------------------------------------------------------------
class BMKnob final : public juce::Slider
{
public:
    BMKnob()
    {
        setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        setPopupDisplayEnabled(false, false, nullptr);
        setVelocityBasedMode(false);
        setMouseDragSensitivity(220);
    }

    void configure(juce::Colour accent, bool bipolar, bool hero)
    {
        getProperties().set("accent", static_cast<juce::int64>(accent.getARGB()));
        getProperties().set("bipolar", bipolar);
        getProperties().set("hero", hero);
    }

    void setSectionMuted(bool shouldMute)
    {
        if (static_cast<bool>(getProperties().getWithDefault("muted", false)) != shouldMute)
        {
            getProperties().set("muted", shouldMute);
            repaint();
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isCommandDown() || e.mods.isCtrlDown())
        {
            showDirectKeyboardInput();
            return;
        }
        juce::Slider::mouseDown(e);
    }

private:
    std::unique_ptr<juce::Label> inlineEditor;

    void showDirectKeyboardInput()
    {
        using namespace BMColors;
        inlineEditor = std::make_unique<juce::Label>("DirectInput", juce::String(getValue(), 1));
        inlineEditor->setBounds(getLocalBounds().withSizeKeepingCentre(std::max(48, getWidth() - 6), 22));
        inlineEditor->setColour(juce::Label::backgroundColourId, woodDarkBg);
        inlineEditor->setColour(juce::Label::textColourId, lavenderAccent);
        inlineEditor->setColour(juce::Label::outlineColourId, knobActiveTop);
        inlineEditor->setColour(juce::TextEditor::backgroundColourId, woodDarkBg);
        inlineEditor->setColour(juce::TextEditor::textColourId, lavenderAccent);
        inlineEditor->setColour(juce::TextEditor::highlightColourId, neonHalo);
        inlineEditor->setJustificationType(juce::Justification::centred);
        inlineEditor->setEditable(true, true, false);
        inlineEditor->onEditorHide = [this]()
        {
            if (inlineEditor != nullptr)
            {
                const auto raw = inlineEditor->getText().retainCharacters("0123456789.,-+").replaceCharacter(',', '.');
                if (raw.isNotEmpty())
                    setValue(raw.getDoubleValue(), juce::sendNotificationSync);
                juce::MessageManager::callAsync([sp = juce::Component::SafePointer<BMKnob>(this)]()
                                                { if (sp != nullptr) sp->inlineEditor.reset(); });
            }
        };
        addAndMakeVisible(*inlineEditor);
        inlineEditor->showEditor();
    }
};

class BigMasterLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    BigMasterLookAndFeel()
    {
        using namespace BMColors;
        setColour(juce::PopupMenu::backgroundColourId, woodDarkBg);
        setColour(juce::PopupMenu::textColourId, lavenderAccent);
        setColour(juce::PopupMenu::headerTextColourId, knobHighlight);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, neonHalo.withAlpha(0.45f));
        setColour(juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
        setColour(juce::TooltipWindow::backgroundColourId, woodDarkBg);
        setColour(juce::TooltipWindow::textColourId, lavenderAccent);
        setColour(juce::TooltipWindow::outlineColourId, knobActiveTop);
        setColour(juce::ResizableWindow::backgroundColourId, bgEdge);
    }

    static juce::Colour accentOf(const juce::Component& c, juce::Colour fallback = BMColors::knobActiveTop)
    {
        const auto v = c.getProperties()["accent"];
        return v.isVoid() ? fallback : juce::Colour(static_cast<juce::uint32>(static_cast<juce::int64>(v)));
    }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                          float pos, float startAngle, float endAngle, juce::Slider& slider) override
    {
        using namespace BMColors;

        const auto area = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                                 static_cast<float>(width), static_cast<float>(height)).reduced(2.0f);
        const float radius = std::min(area.getWidth(), area.getHeight()) * 0.5f;
        const auto centre  = area.getCentre();

        const bool hero    = slider.getProperties().getWithDefault("hero", false);
        const bool bipolar = slider.getProperties().getWithDefault("bipolar", false);
        const bool muted   = slider.getProperties().getWithDefault("muted", false);
        const auto accent  = accentOf(slider);

        // Actif = section allumée et réglage différent du neutre.
        bool active = ! muted;
        const double def = slider.getDoubleClickReturnValue();
        const double span = slider.getMaximum() - slider.getMinimum();
        const bool atNeutral = std::abs(slider.getValue() - (bipolar ? def : slider.getMinimum())) < span * 0.004;

        const float angle = startAngle + pos * (endAngle - startAngle);

        // Halo néon
        if (active && (hero || slider.isMouseOverOrDragging()))
        {
            const float glowR = radius * (hero ? 1.0f : 0.9f);
            juce::ColourGradient halo(accent.withAlpha(atNeutral ? 0.16f : (hero ? 0.42f : 0.28f)), centre.x, centre.y,
                                      accent.withAlpha(0.0f), centre.x + glowR, centre.y, true);
            g.setGradientFill(halo);
            g.fillEllipse(centre.x - glowR, centre.y - glowR, glowR * 2.0f, glowR * 2.0f);
        }

        // Graduations
        const int numTicks = hero ? 31 : 21;
        const float tickOuterR = radius - 1.5f;
        const float tickInnerR = radius - (hero ? 7.0f : 5.0f);
        const float midProp = bipolar ? static_cast<float>((def - slider.getMinimum()) / span) : 0.0f;

        for (int i = 0; i < numTicks; ++i)
        {
            const float prop = static_cast<float>(i) / static_cast<float>(numTicks - 1);
            const float a = startAngle + prop * (endAngle - startAngle);
            bool lit = false;
            if (active && ! atNeutral)
            {
                lit = bipolar ? (pos >= midProp ? (prop >= midProp - 0.01f && prop <= pos + 0.01f)
                                                : (prop <= midProp + 0.01f && prop >= pos - 0.01f))
                              : (prop <= pos + 0.01f);
            }
            const float sa = std::sin(a), ca = -std::cos(a);
            g.setColour(lit ? accent.interpolatedWith(juce::Colours::white, 0.45f) : lavenderMuted.withAlpha(0.26f));
            g.drawLine(centre.x + sa * tickInnerR, centre.y + ca * tickInnerR,
                       centre.x + sa * tickOuterR, centre.y + ca * tickOuterR, hero ? 1.8f : 1.3f);
        }

        // Corps
        const float bodyR = tickInnerR - (hero ? 6.0f : 3.5f);
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.fillEllipse(centre.x - bodyR, centre.y - bodyR + 2.5f, bodyR * 2.0f, bodyR * 2.0f);

        const juce::Colour top = active ? accent.brighter(0.15f) : knobInactiveTop;
        const juce::Colour bot = active ? accent.darker(0.75f)  : knobInactiveBot;
        juce::ColourGradient body(top, centre.x, centre.y - bodyR, bot, centre.x, centre.y + bodyR, false);
        g.setGradientFill(body);
        g.fillEllipse(centre.x - bodyR, centre.y - bodyR, bodyR * 2.0f, bodyR * 2.0f);

        g.setColour(active ? accent.brighter(0.6f).withAlpha(0.75f) : juce::Colours::white.withAlpha(0.22f));
        g.drawEllipse(centre.x - bodyR + 0.8f, centre.y - bodyR + 0.8f, (bodyR - 0.8f) * 2.0f, (bodyR - 0.8f) * 2.0f,
                      hero ? 2.2f : 1.4f);

        // Pointeur triangle
        juce::Path tri;
        const float triW = hero ? 6.0f : 4.0f, triH = hero ? 9.0f : 6.0f;
        const float triTop = -bodyR + (hero ? 5.0f : 3.0f);
        tri.addTriangle(0.0f, triTop, -triW, triTop + triH, triW, triTop + triH);
        g.setColour(active ? juce::Colours::white : lavenderAccent.withAlpha(0.85f));
        g.fillPath(tri, juce::AffineTransform::rotation(angle).translated(centre.x, centre.y));
    }

    void drawToggleButton(juce::Graphics& g, juce::ToggleButton& button, bool highlighted, bool) override
    {
        using namespace BMColors;
        const auto r = button.getLocalBounds().toFloat().reduced(1.5f);
        const bool on = button.getToggleState();
        const auto accent = accentOf(button);

        // Interrupteur de module : diode + titre
        if (button.getProperties().getWithDefault("isModuleLed", false))
        {
            const float d = 11.0f;
            const juce::Rectangle<float> led(r.getX() + 2.0f, r.getCentreY() - d * 0.5f, d, d);
            if (on)
            {
                g.setColour(accent.withAlpha(0.35f));
                g.fillEllipse(led.expanded(4.0f));
                juce::ColourGradient lg(accent.brighter(0.8f), led.getCentreX(), led.getY(),
                                        accent.darker(0.3f), led.getCentreX(), led.getBottom(), false);
                g.setGradientFill(lg);
                g.fillEllipse(led);
            }
            else
            {
                g.setColour(woodDarkBg.darker(0.5f));
                g.fillEllipse(led);
            }
            g.setColour(on ? accent.brighter(0.4f) : woodBorder.brighter(0.4f));
            g.drawEllipse(led, 1.2f);

            g.setFont(makeFont(17.0f, true, true));
            g.setColour(on ? accent.interpolatedWith(juce::Colours::white, 0.25f) : textDisabled);
            g.drawText(button.getButtonText(), r.withTrimmedLeft(d + 9.0f), juce::Justification::centredLeft, false);
            return;
        }

        // Bouton pilule (LL/HQ, LM, CL, TP, Bypass, Match, A/B…)
        const float corner = r.getHeight() * 0.32f;
        g.setColour(on ? accent.withAlpha(0.30f) : woodDarkBg);
        g.fillRoundedRectangle(r, corner);
        g.setColour(highlighted ? accent.brighter(0.5f) : (on ? accent : woodBorder.brighter(0.3f)));
        g.drawRoundedRectangle(r, corner, 1.3f);
        g.setColour(on ? juce::Colours::white : lavenderMuted);
        g.setFont(makeFont(std::min(12.5f, r.getHeight() * 0.55f), true));
        g.drawText(button.getButtonText(), r, juce::Justification::centred, false);
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour&,
                              bool highlighted, bool down) override
    {
        using namespace BMColors;
        const auto r = button.getLocalBounds().toFloat().reduced(1.2f);

        if (button.getProperties().getWithDefault("isAutoButton", false))
        {
            const bool running = button.getProperties().getWithDefault("running", false);
            juce::ColourGradient grad(autoRed.brighter(highlighted ? 0.35f : 0.15f), r.getX(), r.getY(),
                                      autoRed.darker(0.6f), r.getX(), r.getBottom(), false);
            g.setColour(autoRed.withAlpha(running ? 0.55f : 0.30f));
            g.fillRoundedRectangle(r.expanded(1.0f), 10.0f);
            g.setGradientFill(grad);
            g.fillRoundedRectangle(r.reduced(2.0f), 9.0f);
            g.setColour(juce::Colours::white.withAlpha(down ? 0.9f : 0.55f));
            g.drawRoundedRectangle(r.reduced(2.0f), 9.0f, 1.4f);
            return;
        }

        g.setColour(down ? neonHalo.withAlpha(0.55f) : woodDarkBg);
        g.fillRoundedRectangle(r, 5.0f);
        g.setColour(highlighted ? knobHighlight : woodBorder.brighter(0.3f));
        g.drawRoundedRectangle(r, 5.0f, 1.3f);
    }

    void drawButtonText(juce::Graphics& g, juce::TextButton& button, bool highlighted, bool) override
    {
        using namespace BMColors;
        const auto r = button.getLocalBounds().toFloat();
        const auto col = highlighted ? juce::Colours::white : lavenderAccent;

        if (button.getProperties().getWithDefault("isAutoButton", false))
        {
            g.setColour(juce::Colours::white);
            g.setFont(makeFont(r.getHeight() * 0.36f, true, true));
            g.drawText(button.getButtonText(), r, juce::Justification::centred, false);
            return;
        }

        const juce::String icon = button.getProperties().getWithDefault("icon", "");
        if (icon == "burger")
        {
            const auto ic = r.withSizeKeepingCentre(15.0f, 11.0f);
            g.setColour(col);
            g.fillRoundedRectangle(ic.getX(), ic.getY(), ic.getWidth(), 2.0f, 1.0f);
            g.fillRoundedRectangle(ic.getX(), ic.getCentreY() - 1.0f, ic.getWidth(), 2.0f, 1.0f);
            g.fillRoundedRectangle(ic.getX(), ic.getBottom() - 2.0f, ic.getWidth(), 2.0f, 1.0f);
            return;
        }
        if (icon == "disk")
        {
            const auto ic = r.withSizeKeepingCentre(14.0f, 14.0f);
            g.setColour(col);
            g.drawRoundedRectangle(ic, 2.0f, 1.5f);
            g.fillRect(ic.getX() + 3.0f, ic.getY(), ic.getWidth() - 6.0f, 5.0f);
            g.drawRect(ic.getX() + 3.0f, ic.getBottom() - 6.0f, ic.getWidth() - 6.0f, 6.0f, 1.2f);
            return;
        }
        if (icon == "undo" || icon == "redo")
        {
            const auto ic = r.withSizeKeepingCentre(14.0f, 12.0f);
            juce::Path p;
            const bool undo = icon == "undo";
            p.addCentredArc(ic.getCentreX(), ic.getCentreY() + 2.0f, 5.5f, 5.0f, 0.0f,
                            undo ? -2.2f : 2.2f, undo ? 0.9f : -0.9f, true);
            g.setColour(col);
            g.strokePath(p, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            const float ax = undo ? ic.getCentreX() - 4.6f : ic.getCentreX() + 4.6f;
            const float ay = ic.getCentreY() - 1.2f;
            juce::Path head;
            head.addTriangle(ax - 3.0f, ay, ax + 3.0f, ay, ax, ay - 4.0f);
            g.fillPath(head, juce::AffineTransform::rotation(undo ? -0.5f : 0.5f, ax, ay));
            return;
        }
        if (icon == "arrow")
        {
            juce::Path p;
            const auto c = r.getCentre();
            const bool open = button.getToggleState();
            if (open) p.addTriangle(c.x - 4.0f, c.y + 2.5f, c.x + 4.0f, c.y + 2.5f, c.x, c.y - 2.5f);
            else      p.addTriangle(c.x - 4.0f, c.y - 2.5f, c.x + 4.0f, c.y - 2.5f, c.x, c.y + 2.5f);
            g.setColour(col);
            g.fillPath(p);
            return;
        }

        g.setColour(col);
        g.setFont(makeFont(std::min(12.5f, r.getHeight() * 0.5f), true));
        g.drawText(button.getButtonText(), r, juce::Justification::centred, false);
    }

    void drawBubble(juce::Graphics& g, juce::BubbleComponent&, const juce::Point<float>&,
                    const juce::Rectangle<float>& body) override
    {
        using namespace BMColors;
        g.setColour(woodDarkBg.withAlpha(0.95f));
        g.fillRoundedRectangle(body, 5.0f);
        g.setColour(knobActiveTop);
        g.drawRoundedRectangle(body, 5.0f, 1.4f);
    }

    juce::Font getPopupMenuFont() override { return BMColors::makeFont(14.0f); }

    // Bandeau « bois » BigVoix, avec liseré et lueur dans la couleur du module.
    static void drawModuleStrip(juce::Graphics& g, const juce::Rectangle<float>& r, juce::Colour accent, bool active)
    {
        using namespace BMColors;
        const float bevel = 14.0f;
        juce::Path strip;
        strip.startNewSubPath(r.getX() + bevel, r.getY());
        strip.lineTo(r.getRight() - 6.0f, r.getY());
        strip.quadraticTo(r.getRight(), r.getY(), r.getRight(), r.getY() + 6.0f);
        strip.lineTo(r.getRight(), r.getBottom() - 6.0f);
        strip.quadraticTo(r.getRight(), r.getBottom(), r.getRight() - 6.0f, r.getBottom());
        strip.lineTo(r.getX() + bevel, r.getBottom());
        strip.lineTo(r.getX(), r.getBottom() - bevel);
        strip.lineTo(r.getX(), r.getY() + bevel);
        strip.closeSubPath();

        g.setColour(woodDarkBg);
        g.fillPath(strip);

        g.saveState();
        g.reduceClipRegion(strip);
        g.setColour(woodGrainLine.withAlpha(0.65f));
        for (float ly = r.getY() + 5.0f; ly < r.getBottom(); ly += 7.5f)
        {
            juce::Path grain;
            grain.startNewSubPath(r.getX(), ly);
            grain.cubicTo(r.getX() + r.getWidth() * 0.33f, ly + 2.2f, r.getX() + r.getWidth() * 0.66f, ly - 2.2f,
                          r.getRight(), ly + 0.8f);
            g.strokePath(grain, juce::PathStrokeType(1.1f));
        }
        // Lueur de la couleur du module, en haut à gauche
        if (active)
        {
            juce::ColourGradient glow(accent.withAlpha(0.13f), r.getX(), r.getY(),
                                      accent.withAlpha(0.0f), r.getX() + r.getWidth() * 0.55f, r.getY(), true);
            g.setGradientFill(glow);
            g.fillRect(r);
        }
        g.restoreState();

        g.setColour(active ? accent.withAlpha(0.55f) : woodBorder.darker(0.2f));
        g.strokePath(strip, juce::PathStrokeType(1.5f));
    }

    // Personnage BigVoix (œil, sourcil, bouche avec la dent en or), recomposé pour
    // tenir dans le bandeau d'en-tête horizontal. `intensity` 0..1 l'énerve.
    // Animations légères de la mascotte (toutes à 0 = image fixe).
    struct MascotAnim
    {
        float blink = 0.0f;     // 0 œil ouvert … 1 fermé
        float look = 0.0f;      // −1 … +1 : pupille vers la gauche / la droite
        float bounce = 0.0f;    // 0 … 1 : la bouche s'ouvre avec les coups de grosse caisse
        float sparkle = 0.0f;   // 0 … 1 : éclat de la dent en or (fin d'AUTO)
    };

    // Sans animation (image fixe). Surcharge plutôt qu'argument par défaut « = {} » : Clang (macOS)
    // refuse un argument par défaut qui construit une structure imbriquée dans sa propre classe.
    static void drawHeaderMascot(juce::Graphics& g, const juce::Rectangle<float>& box, float intensity,
                                 bool bypassed, juce::Path& outMouthHitPath)
    {
        drawHeaderMascot(g, box, intensity, bypassed, outMouthHitPath, MascotAnim{});
    }

    static void drawHeaderMascot(juce::Graphics& g, const juce::Rectangle<float>& box, float intensity,
                                 bool bypassed, juce::Path& outMouthHitPath, const MascotAnim& anim)
    {
        using namespace BMColors;
        intensity = bypassed ? 0.05f : std::clamp(intensity, 0.1f, 1.0f);
        const float blinkK = 1.0f - 0.9f * std::clamp(anim.blink, 0.0f, 1.0f);
        const float w = box.getWidth(), h = box.getHeight();
        const float x0 = box.getX(), y0 = box.getY();

        // Œil
        const float eyeCx = x0 + w * 0.30f, eyeCy = y0 + h * 0.30f;
        const float eyeRx = w * 0.15f, eyeRy = h * (0.16f + 0.04f * intensity) * blinkK;
        juce::Path eye;
        eye.addEllipse(eyeCx - eyeRx, eyeCy - eyeRy, eyeRx * 2.0f, eyeRy * 2.0f);
        g.setColour(bypassed ? textDisabled : juce::Colours::white);
        g.fillPath(eye);

        const float pupilR = eyeRx * (0.36f - 0.08f * intensity);
        const float px = eyeCx + eyeRx * (0.18f + 0.30f * std::clamp(anim.look, -1.0f, 1.0f));
        if (blinkK > 0.35f)
        {
            g.saveState();
            g.reduceClipRegion(eye);
            g.setColour(bgEdge);
            g.fillEllipse(px - pupilR, eyeCy - pupilR * 0.6f, pupilR * 2.0f, pupilR * 2.0f);
            g.setColour(juce::Colours::white);
            g.fillEllipse(px + eyeRx * 0.08f - pupilR * 0.35f, eyeCy - pupilR * 0.95f, pupilR * 0.6f, pupilR * 0.6f);
            g.restoreState();
        }

        // Sourcil incliné (plus froncé quand ça pousse)
        const float tilt = h * (0.05f + 0.11f * intensity);
        juce::Path brow;
        brow.startNewSubPath(eyeCx - eyeRx * 1.15f, eyeCy - eyeRy * 1.15f - tilt * 0.4f);
        brow.lineTo(eyeCx + eyeRx * 1.15f, eyeCy - eyeRy * 0.55f + tilt * 0.5f);
        brow.lineTo(eyeCx + eyeRx * 1.15f, eyeCy - eyeRy * 1.45f);
        brow.lineTo(eyeCx - eyeRx * 1.15f, eyeCy - eyeRy * 1.65f);
        brow.closeSubPath();
        g.setColour(bgCenter);
        g.fillPath(brow);
        g.setColour(woodDarkBg);
        g.strokePath(eye, juce::PathStrokeType(3.0f));
        g.drawLine(eyeCx - eyeRx * 1.1f, eyeCy - eyeRy * 1.05f - tilt * 0.35f,
                   eyeCx + eyeRx * 1.12f, eyeCy - eyeRy * 0.48f + tilt * 0.45f, 4.0f);

        // Bouche
        const float mouthX = x0 + w * 0.06f, mouthY = y0 + h * 0.58f;
        const float mouthW = w * 0.62f,      mouthH = h * (0.27f + 0.10f * intensity + 0.07f * std::clamp(anim.bounce, 0.0f, 1.0f));
        outMouthHitPath.clear();
        outMouthHitPath.startNewSubPath(mouthX, mouthY + mouthH * 0.15f);
        outMouthHitPath.cubicTo(mouthX + mouthW * 0.45f, mouthY - mouthH * 0.10f,
                                mouthX + mouthW * 0.95f, mouthY + mouthH * 0.05f,
                                mouthX + mouthW, mouthY + mouthH * 0.42f);
        outMouthHitPath.cubicTo(mouthX + mouthW * 0.92f, mouthY + mouthH * 0.98f,
                                mouthX + mouthW * 0.35f, mouthY + mouthH * 1.05f,
                                mouthX, mouthY + mouthH * 0.85f);
        outMouthHitPath.closeSubPath();

        g.setColour(woodDarkBg.darker(0.5f));
        g.fillPath(outMouthHitPath);
        g.saveState();
        g.reduceClipRegion(outMouthHitPath);
        g.setColour(bypassed ? knobInactiveBot : tonguePink);
        g.fillEllipse(mouthX + mouthW * 0.15f, mouthY + mouthH * 0.48f, mouthW * 0.78f, mouthH * 0.65f);

        const float toothW = mouthW / 4.2f, topH = mouthH * 0.30f, botH = mouthH * 0.24f;
        for (int t = 0; t < 4; ++t)
        {
            const juce::Rectangle<float> tr(mouthX + static_cast<float>(t) * toothW + 2.0f, mouthY - 2.0f, toothW - 3.0f, topH);
            if (t == 2)
            {
                juce::ColourGradient shiny(goldTooth, tr.getX(), tr.getY(), knobHighlight, tr.getRight(), tr.getBottom(), true);
                g.setGradientFill(shiny);
                g.fillRoundedRectangle(tr, 3.0f);
                const float sx = tr.getCentreX(), sy = tr.getCentreY();
                const float s = tr.getWidth() * (0.28f + 0.35f * std::clamp(anim.sparkle, 0.0f, 1.0f));
                g.setColour(juce::Colours::white.withAlpha(0.8f + 0.2f * anim.sparkle));
                g.drawLine(sx - s, sy, sx + s, sy, 1.4f + anim.sparkle);
                g.drawLine(sx, sy - s, sx, sy + s, 1.4f + anim.sparkle);
            }
            else
            {
                g.setColour(bypassed ? textDisabled : juce::Colours::white);
                g.fillRoundedRectangle(tr, 3.0f);
            }
            g.setColour(bypassed ? textDisabled : juce::Colours::white.darker(0.05f));
            g.fillRoundedRectangle(mouthX + static_cast<float>(t) * toothW + 3.0f, mouthY + mouthH - botH + 3.0f,
                                   toothW - 3.0f, botH, 3.0f);
        }
        g.restoreState();
        g.setColour(bypassed ? knobInactiveTop : woodDarkBg);
        g.strokePath(outMouthHitPath, juce::PathStrokeType(3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        if (anim.sparkle > 0.01f && ! bypassed)
        {
            // Étoile qui jaillit de la dent en or
            const float sx = mouthX + 2.5f * toothW, sy = mouthY - 4.0f, r = 9.0f * anim.sparkle;
            g.setColour(goldTooth.withAlpha(anim.sparkle));
            g.drawLine(sx - r, sy, sx + r, sy, 1.6f);
            g.drawLine(sx, sy - r, sx, sy + r, 1.6f);
            g.drawLine(sx - r * 0.5f, sy - r * 0.5f, sx + r * 0.5f, sy + r * 0.5f, 1.0f);
            g.drawLine(sx - r * 0.5f, sy + r * 0.5f, sx + r * 0.5f, sy - r * 0.5f, 1.0f);
        }
    }
};
