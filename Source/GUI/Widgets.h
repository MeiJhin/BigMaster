#pragma once

#include "BigMasterLookAndFeel.h"
#include <array>
#include <functional>

// ---------------------------------------------------------------------------
// Knob + nom au-dessus + valeur en dessous.
// ---------------------------------------------------------------------------
class LabeledKnob final : public juce::Component
{
public:
    LabeledKnob(juce::String nameText, juce::Colour accent, bool bipolar, bool hero)
        : name(std::move(nameText)), isHero(hero)
    {
        knob.configure(accent, bipolar, hero);
        addAndMakeVisible(knob);
        knob.onValueChange = [this] { repaint(); };
    }

    std::function<juce::String(double)> formatter = [](double v) { return juce::String(v, 1); };
    BMKnob knob;

    void setMuted(bool m) { knob.setSectionMuted(m); muted = m; repaint(); }

    void resized() override
    {
        auto r = getLocalBounds();
        r.removeFromTop(nameH());
        r.removeFromBottom(valueH());
        knob.setBounds(r.withSizeKeepingCentre(std::min(r.getWidth(), r.getHeight()), std::min(r.getWidth(), r.getHeight())));
    }

    void paint(juce::Graphics& g) override
    {
        using namespace BMColors;
        auto r = getLocalBounds();
        g.setColour(muted ? textDisabled : lavenderAccent);
        g.setFont(makeFont(isHero ? 13.0f : 11.5f, true));
        g.drawText(name, r.removeFromTop(nameH()), juce::Justification::centred, false);

        const auto valueRect = r.removeFromBottom(valueH());
        g.setColour(muted ? textDisabled : juce::Colours::white);
        g.setFont(makeFont(isHero ? 14.0f : 12.0f, true));
        g.drawText(formatter(knob.getValue()), valueRect, juce::Justification::centred, false);
    }

private:
    int nameH() const  { return isHero ? 17 : 15; }
    int valueH() const { return isHero ? 18 : 16; }
    juce::String name;
    bool isHero = false, muted = false;
};

// ---------------------------------------------------------------------------
// Vumètre d'entrée horizontal stéréo : RMS plein + crête en trait + valeur crête.
// ---------------------------------------------------------------------------
class InputMeter final : public juce::Component
{
public:
    void push(float peakL, float peakR, float rmsL, float rmsR)
    {
        auto upd = [](float& s, float vDb, float fall) { s = vDb > s ? vDb : std::max(vDb, s - fall); };
        upd(pk[0], bmDb(peakL), 0.6f);  upd(pk[1], bmDb(peakR), 0.6f);
        upd(rm[0], bmDb(rmsL), 0.5f);   upd(rm[1], bmDb(rmsR), 0.5f);
        const float p = std::max(bmDb(peakL), bmDb(peakR));
        if (p > held || --holdFrames <= 0) { held = p; holdFrames = 90; }
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        using namespace BMColors;
        auto r = getLocalBounds().toFloat();
        const auto text = r.removeFromRight(40.0f);
        const float barH = (r.getHeight() - 3.0f) * 0.5f;
        for (int ch = 0; ch < 2; ++ch)
        {
            const juce::Rectangle<float> track(r.getX(), r.getY() + static_cast<float>(ch) * (barH + 3.0f), r.getWidth(), barH);
            g.setColour(woodDarkBg.darker(0.4f));
            g.fillRoundedRectangle(track, 3.0f);
            const float rw = norm(rm[ch]) * track.getWidth();
            if (rw > 0.5f)
            {
                juce::ColourGradient grad(meterPurple, track.getX(), 0, meterPink, track.getRight(), 0, false);
                g.setGradientFill(grad);
                g.fillRoundedRectangle(track.withWidth(rw), 3.0f);
            }
            const float px = track.getX() + norm(pk[ch]) * track.getWidth();
            g.setColour(pk[ch] >= 0.0f ? clipRed : lavenderAccent);
            g.fillRect(px - 1.0f, track.getY(), 2.0f, track.getHeight());
            g.setColour(woodBorder.brighter(0.2f));
            g.drawRoundedRectangle(track, 3.0f, 1.0f);
        }
        g.setColour(held >= 0.0f ? clipRed : lavenderAccent);
        g.setFont(BMColors::makeFont(12.0f, true));
        g.drawText(held <= -60.0f ? juce::String("-inf") : juce::String(held, 1), text, juce::Justification::centredRight, false);
    }

private:
    static float bmDb(float lin) { return lin > 1.0e-5f ? 20.0f * std::log10(lin) : -100.0f; }
    static float norm(float db)  { return std::clamp((db + 48.0f) / 51.0f, 0.0f, 1.0f); }
    float pk[2] { -100.0f, -100.0f }, rm[2] { -100.0f, -100.0f };
    float held = -100.0f;
    int holdFrames = 0;
};

// ---------------------------------------------------------------------------
// Barre verticale (réduction de gain du haut vers le bas, ou niveau du bas vers le haut).
// ---------------------------------------------------------------------------
class BarMeter final : public juce::Component
{
public:
    BarMeter(juce::String label, juce::Colour accentCol, float rangeDb, bool fromTop)
        : text(std::move(label)), accent(accentCol), range(rangeDb), topDown(fromTop) {}

    void setValueDb(float db)
    {
        value = db > value ? db : std::max(db, value - range * 0.02f);
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        using namespace BMColors;
        auto r = getLocalBounds().toFloat();
        const auto lab = text.isNotEmpty() ? r.removeFromBottom(14.0f) : juce::Rectangle<float>();
        const auto track = r.reduced(r.getWidth() > 14.0f ? (r.getWidth() - 12.0f) * 0.5f : 0.0f, 0.0f);
        g.setColour(woodDarkBg.darker(0.4f));
        g.fillRoundedRectangle(track, 3.0f);

        // Graduations tous les dB (ou tous les 3 dB si l'échelle est grande)
        const float step = range > 9.0f ? 3.0f : 1.0f;
        g.setColour(woodBorder.brighter(0.15f));
        for (float d = step; d < range; d += step)
        {
            const float y = topDown ? track.getY() + d / range * track.getHeight()
                                    : track.getBottom() - d / range * track.getHeight();
            g.drawHorizontalLine(juce::roundToInt(y), track.getX() + 2.0f, track.getRight() - 2.0f);
        }

        const float n = std::clamp(value / range, 0.0f, 1.0f);
        if (n > 0.002f)
        {
            const float h = n * track.getHeight();
            const auto fill = topDown ? track.withHeight(h) : track.withTrimmedTop(track.getHeight() - h);
            juce::ColourGradient grad(accent.brighter(0.3f), fill.getX(), topDown ? fill.getY() : fill.getBottom(),
                                      accent.darker(0.2f), fill.getX(), topDown ? fill.getBottom() : fill.getY(), false);
            g.setGradientFill(grad);
            g.fillRoundedRectangle(fill, 3.0f);
        }
        g.setColour(woodBorder.brighter(0.25f));
        g.drawRoundedRectangle(track, 3.0f, 1.0f);

        if (text.isNotEmpty())
        {
            g.setColour(lavenderMuted);
            g.setFont(makeFont(10.5f, true));
            g.drawText(text, lab, juce::Justification::centred, false);
        }
    }

private:
    juce::String text;
    juce::Colour accent;
    float range = 6.0f, value = 0.0f;
    bool topDown = true;
};

// ---------------------------------------------------------------------------
// Courbe de correction du SPECTRAL (24 bandes, ±6 dB) sur une grille fréquentielle.
// ---------------------------------------------------------------------------
class SpectralDisplay final : public juce::Component
{
public:
    static constexpr int kBands = 24;
    void setCurve(const std::array<float, kBands>& db)
    {
        for (size_t i = 0; i < db.size(); ++i)
            curve[i] += 0.35f * (db[i] - curve[i]);
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        using namespace BMColors;
        const auto r = getLocalBounds().toFloat();
        g.setColour(woodDarkBg.darker(0.5f));
        g.fillRoundedRectangle(r, 6.0f);

        auto xOfHz = [&](float hz) { return r.getX() + r.getWidth() * std::log(hz / 20.0f) / std::log(1000.0f); };
        g.setFont(makeFont(9.5f));
        for (float hz : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
        {
            const float x = xOfHz(hz);
            g.setColour(woodBorder.brighter(0.1f));
            g.drawVerticalLine(juce::roundToInt(x), r.getY() + 2.0f, r.getBottom() - 2.0f);
            g.setColour(lavenderMuted.withAlpha(0.5f));
            g.drawText(hz >= 1000.0f ? juce::String(juce::roundToInt(hz / 1000.0f)) + "k" : juce::String(juce::roundToInt(hz)),
                       juce::Rectangle<float>(x + 2.0f, r.getBottom() - 13.0f, 26.0f, 12.0f), juce::Justification::left, false);
        }
        const float midY = r.getCentreY();
        g.setColour(lavenderMuted.withAlpha(0.35f));
        g.drawHorizontalLine(juce::roundToInt(midY), r.getX() + 2.0f, r.getRight() - 2.0f);

        auto yOf = [&](float db) { return midY - std::clamp(db / 6.0f, -1.0f, 1.0f) * (r.getHeight() * 0.42f); };
        juce::Path p;
        for (int i = 0; i < kBands; ++i)
        {
            const float hz = static_cast<float>(40.0 * std::pow(400.0, i / 23.0));   // = bm::SpectralBands::centerHz
            const float x = xOfHz(hz), y = yOf(curve[static_cast<size_t>(i)]);
            if (i == 0) p.startNewSubPath(r.getX() + 2.0f, y);
            p.lineTo(x, y);
        }
        p.lineTo(r.getRight() - 2.0f, yOf(curve[kBands - 1]));
        auto smooth = p.createPathWithRoundedCorners(18.0f);

        juce::Path fill(smooth);
        fill.lineTo(r.getRight() - 2.0f, midY);
        fill.lineTo(r.getX() + 2.0f, midY);
        fill.closeSubPath();
        g.setColour(spectral.withAlpha(0.16f));
        g.fillPath(fill);
        g.setColour(spectral.withAlpha(0.35f));
        g.strokePath(smooth, juce::PathStrokeType(5.0f));
        g.setColour(spectral.brighter(0.4f));
        g.strokePath(smooth, juce::PathStrokeType(1.8f));

        g.setColour(woodBorder.brighter(0.3f));
        g.drawRoundedRectangle(r.reduced(0.5f), 6.0f, 1.0f);
    }

private:
    std::array<float, kBands> curve {};
};

// ---------------------------------------------------------------------------
// Indicateur de largeur / corrélation (STEREO) : arc en demi-cercle.
// ---------------------------------------------------------------------------
class WidthIndicator final : public juce::Component
{
public:
    void setValues(float width01, float corr)
    {
        w += 0.2f * (width01 - w);
        c += 0.2f * (corr - c);
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        using namespace BMColors;
        auto r = getLocalBounds().toFloat();
        const auto lab = r.removeFromBottom(14.0f);
        const auto centre = juce::Point<float>(r.getCentreX(), r.getBottom() - 2.0f);
        const float rad = std::min(r.getWidth() * 0.5f, r.getHeight()) - 3.0f;

        juce::Path arc;
        arc.addCentredArc(centre.x, centre.y, rad, rad, 0.0f, -juce::MathConstants<float>::halfPi,
                          juce::MathConstants<float>::halfPi, true);
        g.setColour(woodDarkBg.darker(0.4f));
        g.strokePath(arc, juce::PathStrokeType(7.0f));

        // Secteur de largeur, centré sur la verticale
        const float half = juce::MathConstants<float>::halfPi * std::clamp(w, 0.02f, 1.0f);
        juce::Path wide;
        wide.addCentredArc(centre.x, centre.y, rad, rad, 0.0f, -half, half, true);
        g.setColour(stereo.withAlpha(0.9f));
        g.strokePath(wide, juce::PathStrokeType(7.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Aiguille de corrélation (-1 à gauche, +1 à droite)
        const float a = juce::jmap(std::clamp(c, -1.0f, 1.0f), -1.0f, 1.0f,
                                   -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi);
        const auto colN = c < -0.15f ? verdictBad : (c < 0.2f ? verdictWatch : lavenderAccent);
        g.setColour(colN);
        g.drawLine(centre.x, centre.y, centre.x + std::sin(a) * (rad - 9.0f), centre.y - std::cos(a) * (rad - 9.0f), 2.0f);
        g.fillEllipse(centre.x - 3.0f, centre.y - 3.0f, 6.0f, 6.0f);

        g.setColour(lavenderMuted);
        g.setFont(makeFont(10.0f, true));
        g.drawText("L", lab.withWidth(14.0f), juce::Justification::centredLeft, false);
        g.drawText("R", lab.withTrimmedLeft(lab.getWidth() - 14.0f), juce::Justification::centredRight, false);
        g.drawText("corr " + juce::String(c, 2), lab, juce::Justification::centred, false);
    }

private:
    float w = 0.5f, c = 1.0f;
};

// ---------------------------------------------------------------------------
// Cellule de mesure de la barre du bas : nom, valeur, verdict coloré.
// ---------------------------------------------------------------------------
class MetricCell final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit MetricCell(juce::String title) : name(std::move(title)) {}

    void set(const juce::String& valueText, const juce::String& verdictText, juce::Colour verdictCol)
    {
        if (valueText == value && verdictText == verdict && verdictCol == colour) return;
        value = valueText; verdict = verdictText; colour = verdictCol;
        repaint();
    }

    std::function<void()> onDoubleClick;
    void mouseDoubleClick(const juce::MouseEvent&) override { if (onDoubleClick) onDoubleClick(); }

    void paint(juce::Graphics& g) override
    {
        using namespace BMColors;
        auto r = getLocalBounds().toFloat().reduced(2.0f, 1.0f);
        g.setColour(woodDarkBg);
        g.fillRoundedRectangle(r, 6.0f);
        g.setColour(woodBorder.brighter(0.25f));
        g.drawRoundedRectangle(r, 6.0f, 1.0f);

        r.reduce(4.0f, 3.0f);
        g.setColour(lavenderMuted);
        g.setFont(makeFont(10.0f, true));
        g.drawText(name, r.removeFromTop(12.0f), juce::Justification::centred, false);
        g.setColour(juce::Colours::white);
        g.setFont(makeFont(15.0f, true));
        g.drawText(value, r.removeFromTop(18.0f), juce::Justification::centred, false);

        const auto pill = r.removeFromTop(15.0f).withSizeKeepingCentre(std::min(r.getWidth(), 66.0f), 14.0f);
        g.setColour(colour.withAlpha(0.22f));
        g.fillRoundedRectangle(pill, 7.0f);
        g.setColour(colour);
        g.drawRoundedRectangle(pill, 7.0f, 1.0f);
        g.setFont(makeFont(9.5f, true));
        g.drawText(verdict, pill, juce::Justification::centred, false);
    }

private:
    juce::String name, value { "--" }, verdict { "SILENT" };
    juce::Colour colour { BMColors::textDisabled };
};

// ---------------------------------------------------------------------------
// Bouton « Meters » avec mini-spectre animé.
// ---------------------------------------------------------------------------
class MetersButton final : public juce::Button
{
public:
    MetersButton() : juce::Button("Meters") { bins.fill(-100.0f); }
    static constexpr int kBins = 32;
    void setSpectrum(const std::array<float, kBins>& db)
    {
        for (size_t i = 0; i < db.size(); ++i)
            bins[i] = db[i] > bins[i] ? db[i] : std::max(db[i], bins[i] - 1.5f);
        repaint();
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool) override
    {
        using namespace BMColors;
        auto r = getLocalBounds().toFloat().reduced(2.0f, 1.0f);
        g.setColour(woodDarkBg);
        g.fillRoundedRectangle(r, 6.0f);
        g.setColour(highlighted ? knobHighlight : woodBorder.brighter(0.25f));
        g.drawRoundedRectangle(r, 6.0f, 1.0f);

        r.reduce(5.0f, 3.0f);
        g.setColour(lavenderMuted);
        g.setFont(makeFont(10.0f, true));
        g.drawText("METERS", r.removeFromTop(12.0f), juce::Justification::centred, false);

        const float bw = r.getWidth() / static_cast<float>(kBins);
        for (int i = 0; i < kBins; ++i)
        {
            const float n = std::clamp((bins[static_cast<size_t>(i)] + 72.0f) / 72.0f, 0.0f, 1.0f);
            const float h = std::max(1.5f, n * r.getHeight());
            g.setColour(meterPurple.interpolatedWith(meterPink, static_cast<float>(i) / kBins));
            g.fillRect(r.getX() + static_cast<float>(i) * bw + 0.5f, r.getBottom() - h, bw - 1.0f, h);
        }
    }

private:
    std::array<float, kBins> bins {};
};
