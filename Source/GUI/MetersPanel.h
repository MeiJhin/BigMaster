#pragma once

// ---------------------------------------------------------------------------
// Fenêtre Meters (panneau qui recouvre les modules) + analyse côté UI.
//
// ScopeAnalyser : reçoit les échantillons de sortie (ScopeFifo), garde les
//   4096 derniers, calcule à la demande le spectre (Mid) et la position
//   panoramique de chaque bande de fréquence. Tout tourne dans le thread UI.
// MetersPanel : historique LUFS (≈ 20 min), chiffres (M, S, I, LRA, PEAK, PSR),
//   spectre, goniomètre et analyseur panoramique / fréquence.
// ---------------------------------------------------------------------------

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_dsp/juce_dsp.h>
#include "BigMasterLookAndFeel.h"
#include "../PluginProcessor.h"

class ScopeAnalyser
{
public:
    static constexpr int kOrder = 12, kN = 1 << kOrder;
    static constexpr int kPoints = 160;          // points d'affichage (20 Hz – 20 kHz, log)

    ScopeAnalyser() : fft(kOrder)
    {
        for (int i = 0; i < kN; ++i)
            window[static_cast<size_t>(i)] = 0.5f - 0.5f * std::cos(2.0f * juce::MathConstants<float>::pi * static_cast<float>(i) / kN);
        specDb.fill(-100.0f);
        pan.fill(0.0f);
        levelDb.fill(-100.0f);
    }

    // Vide la file audio dans l'anneau local. Renvoie le nombre d'échantillons reçus.
    int pull(bm::ScopeFifo& fifo)
    {
        int got = 0;
        for (;;)
        {
            const int n = fifo.pull(tmpL.data(), tmpR.data(), static_cast<int>(tmpL.size()));
            if (n <= 0) break;
            for (int i = 0; i < n; ++i)
            {
                ringL[static_cast<size_t>(pos)] = tmpL[static_cast<size_t>(i)];
                ringR[static_cast<size_t>(pos)] = tmpR[static_cast<size_t>(i)];
                pos = (pos + 1) & (kN - 1);
            }
            got += n;
        }
        return got;
    }

    // Copie des n derniers échantillons (ordre chronologique), pour le goniomètre.
    void latest(float* L, float* R, int n) const
    {
        for (int i = 0; i < n; ++i)
        {
            const int k = (pos - n + i + kN) & (kN - 1);
            L[i] = ringL[static_cast<size_t>(k)];
            R[i] = ringR[static_cast<size_t>(k)];
        }
    }

    void analyse(double sampleRate)
    {
        sr = sampleRate;
        for (int i = 0; i < kN; ++i)
        {
            const int k = (pos + i) & (kN - 1);
            const float w = window[static_cast<size_t>(i)];
            bufL[static_cast<size_t>(i)] = ringL[static_cast<size_t>(k)] * w;
            bufR[static_cast<size_t>(i)] = ringR[static_cast<size_t>(k)] * w;
        }
        std::fill(bufL.begin() + kN, bufL.end(), 0.0f);
        std::fill(bufR.begin() + kN, bufR.end(), 0.0f);
        fft.performRealOnlyForwardTransform(bufL.data(), true);
        fft.performRealOnlyForwardTransform(bufR.data(), true);

        const float norm = 4.0f / static_cast<float>(kN);   // fenêtre de Hann : gain 0,5
        int bin = 1;
        for (int p = 0; p < kPoints; ++p)
        {
            const double hzHi = pointHz(p + 0.5f);
            const int hiBin = std::max(bin, std::min(kN / 2 - 1, static_cast<int>(hzHi * kN / sr)));
            double mid = 0.0, eL = 0.0, eR = 0.0;
            for (int b = bin; b <= hiBin; ++b)
            {
                const float lr = bufL[static_cast<size_t>(2 * b)], li = bufL[static_cast<size_t>(2 * b + 1)];
                const float rr = bufR[static_cast<size_t>(2 * b)], ri = bufR[static_cast<size_t>(2 * b + 1)];
                const double mr = 0.5 * (lr + rr), mi = 0.5 * (li + ri);
                mid = std::max(mid, mr * mr + mi * mi);
                eL += lr * lr + li * li;
                eR += rr * rr + ri * ri;
            }
            if (hiBin >= bin) bin = hiBin + 1;
            const float db = static_cast<float>(10.0 * std::log10(mid * norm * norm + 1.0e-12));
            auto& s = specDb[static_cast<size_t>(p)];
            s = db > s ? db : std::max(db, s - 1.2f);     // montée immédiate, descente douce
            const double aL = std::sqrt(eL), aR = std::sqrt(eR);
            const float pnow = (aL + aR) > 1.0e-9 ? static_cast<float>((aR - aL) / (aL + aR)) : 0.0f;
            pan[static_cast<size_t>(p)] += 0.35f * (pnow - pan[static_cast<size_t>(p)]);
            levelDb[static_cast<size_t>(p)] = static_cast<float>(10.0 * std::log10((eL + eR) * norm * norm * 0.5 + 1.0e-12));
        }
    }

    static double pointHz(float p) { return 20.0 * std::pow(1000.0, static_cast<double>(p) / (kPoints - 1)); }

    // Résumé en 32 colonnes pour le petit bouton METERS.
    void miniBins(std::array<float, 32>& out) const
    {
        for (size_t i = 0; i < out.size(); ++i)
        {
            float m = -100.0f;
            for (size_t k = i * kPoints / out.size(); k < (i + 1) * kPoints / out.size(); ++k) m = std::max(m, specDb[k]);
            out[i] = m;
        }
    }

    std::array<float, kPoints> specDb {}, pan {}, levelDb {};

private:
    juce::dsp::FFT fft;
    std::array<float, kN> window {}, ringL {}, ringR {};
    std::array<float, 2 * kN> bufL {}, bufR {};
    std::array<float, 4096> tmpL {}, tmpR {};
    int pos = 0;
    double sr = 48000.0;
};

class MetersPanel final : public juce::Component
{
public:
    MetersPanel()
    {
        closeBtn.setButtonText("X");
        closeBtn.setTooltip("Fermer la fenêtre Meters"_u);
        closeBtn.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible(closeBtn);
        resetBtn.setButtonText("Reset I / LRA");
        resetBtn.setTooltip("Remet à zéro le LUFS intégré et le LRA (comme un double-clic sur LUFS I)"_u);
        resetBtn.onClick = [this] { if (onResetIntegrated) onResetIntegrated(); };
        addAndMakeVisible(resetBtn);
    }

    std::function<void()> onClose, onResetIntegrated;

    void update(const BMTelemetry& t, const ScopeAnalyser& a, bool truePeak)
    {
        m = t.lufsMomentary.load(); s = t.lufsShort.load(); i = t.lufsIntegrated.load();
        lra = t.lra.load(); pk = t.peakHoldDb.load(); psr = t.psr.load(); tp = truePeak;
        corr = t.meterCorrelation.load();
        const int c = t.historyCount.load(std::memory_order_acquire);
        histN = std::min(c, BMTelemetry::kHistory);
        for (int k = 0; k < histN; ++k)
            hist[static_cast<size_t>(k)] = t.lufsHistory[static_cast<size_t>((c - histN + k) % BMTelemetry::kHistory)].load();
        spec = a.specDb; pan = a.pan; lvl = a.levelDb;
        a.latest(gonL.data(), gonR.data(), kGon);
        float mx = 1.0e-4f;
        for (int k = 0; k < kGon; ++k) mx = std::max(mx, std::max(std::abs(gonL[static_cast<size_t>(k)]), std::abs(gonR[static_cast<size_t>(k)])));
        const float target = 0.9f / mx;
        gonScale = target < gonScale ? target : gonScale + 0.1f * (target - gonScale);   // descend tout de suite, remonte doucement
        gonScale = std::clamp(gonScale, 1.0f, 300.0f);
        repaint();
    }

    void resized() override
    {
        closeBtn.setBounds(getWidth() - 40, 8, 28, 24);
        resetBtn.setBounds(getWidth() - 150, 8, 104, 24);
    }

    void paint(juce::Graphics& g) override
    {
        using namespace BMColors;
        auto r = getLocalBounds().toFloat();
        g.setColour(juce::Colour(0xff120a1e));
        g.fillRoundedRectangle(r, 12.0f);
        g.setColour(woodBorder.brighter(0.4f));
        g.drawRoundedRectangle(r.reduced(0.5f), 12.0f, 1.2f);

        auto area = r.reduced(14.0f, 10.0f);
        auto head = area.removeFromTop(28.0f);
        g.setFont(makeFont(20.0f, true, true));
        g.setColour(lavenderAccent);
        g.drawText("METERS", head, juce::Justification::centredLeft, false);

        // Chiffres
        area.removeFromTop(6.0f);
        auto nums = area.removeFromTop(48.0f);
        const float cw = nums.getWidth() / 6.0f;
        auto cell = [&](const juce::String& title, const juce::String& value, juce::Colour col)
        {
            auto c = nums.removeFromLeft(cw).reduced(3.0f, 0.0f);
            g.setColour(woodDarkBg);
            g.fillRoundedRectangle(c, 6.0f);
            g.setColour(woodBorder.brighter(0.25f));
            g.drawRoundedRectangle(c, 6.0f, 1.0f);
            g.setColour(lavenderMuted);
            g.setFont(makeFont(10.0f, true));
            g.drawText(title, c.removeFromTop(16.0f), juce::Justification::centred, false);
            g.setColour(col);
            g.setFont(makeFont(17.0f, true));
            g.drawText(value, c.withTrimmedBottom(4.0f), juce::Justification::centred, false);
        };
        auto lu = [](float v) { return v < -70.0f ? juce::String("--") : juce::String(v, 1); };
        cell("LUFS M", lu(m), juce::Colours::white);
        cell("LUFS S", lu(s), s > -6.0f ? verdictBad : s > -8.0f ? verdictWatch : juce::Colours::white);
        cell("LUFS I", lu(i), juce::Colours::white);
        cell("LRA", i < -70.0f ? juce::String("--") : juce::String(lra, 1) + " LU", juce::Colours::white);
        cell(tp ? "PEAK (dBTP)" : "PEAK (dBFS)", pk < -70.0f ? juce::String("--") : juce::String(pk, 1), pk >= 0.0f ? verdictBad : verdictGood);
        cell("PSR", s < -70.0f ? juce::String("--") : juce::String(psr, 1), psr >= 6.0f ? verdictGood : psr >= 4.0f ? verdictWatch : verdictBad);

        area.removeFromTop(10.0f);
        drawHistory(g, area.removeFromTop(200.0f));
        area.removeFromTop(10.0f);
        drawSpectrum(g, area.removeFromTop(200.0f));
        area.removeFromTop(10.0f);
        auto bottom = area;
        drawGonio(g, bottom.removeFromLeft(bottom.getHeight()));
        bottom.removeFromLeft(10.0f);
        drawPanFreq(g, bottom);
    }

private:
    static constexpr int kGon = 1024;

    static void frame(juce::Graphics& g, juce::Rectangle<float> r, const juce::String& title)
    {
        using namespace BMColors;
        g.setColour(woodDarkBg.darker(0.5f));
        g.fillRoundedRectangle(r, 8.0f);
        g.setColour(woodBorder.brighter(0.3f));
        g.drawRoundedRectangle(r.reduced(0.5f), 8.0f, 1.0f);
        g.setColour(lavenderMuted);
        g.setFont(makeFont(10.0f, true));
        g.drawText(title, r.reduced(8.0f, 4.0f).removeFromTop(12.0f), juce::Justification::topLeft, false);
    }

    void drawHistory(juce::Graphics& g, juce::Rectangle<float> r)
    {
        using namespace BMColors;
        frame(g, r, "HISTORIQUE LUFS (court terme)");
        auto p = r.reduced(34.0f, 20.0f).withTrimmedRight(-20.0f);
        constexpr float lo = -36.0f, hi = 0.0f;
        auto yOf = [&](float v) { return p.getBottom() - (std::clamp(v, lo, hi) - lo) / (hi - lo) * p.getHeight(); };

        g.setFont(makeFont(9.0f, true));
        for (float v : { -30.0f, -24.0f, -18.0f, -12.0f, -6.0f, 0.0f })
        {
            g.setColour(lavenderMuted.withAlpha(0.18f));
            g.drawHorizontalLine(juce::roundToInt(yOf(v)), p.getX(), p.getRight());
            g.setColour(lavenderMuted.withAlpha(0.7f));
            g.drawText(juce::String(juce::roundToInt(v)), juce::Rectangle<float>(r.getX() + 2.0f, yOf(v) - 6.0f, 28.0f, 12.0f),
                       juce::Justification::centredRight, false);
        }
        // Zone cible « commerciale » (−9 ± 1)
        g.setColour(verdictGood.withAlpha(0.10f));
        g.fillRect(juce::Rectangle<float>::leftTopRightBottom(p.getX(), yOf(-8.0f), p.getRight(), yOf(-10.0f)));

        const int span = std::clamp(histN, 60, BMTelemetry::kHistory);     // au moins 1 min affichée
        const float dx = p.getWidth() / static_cast<float>(span - 1);
        if (histN > 1)
        {
            juce::Path line, fill;
            bool started = false;
            for (int k = 0; k < histN; ++k)
            {
                const float x = p.getX() + dx * static_cast<float>(k);
                const float y = yOf(hist[static_cast<size_t>(k)]);
                if (! started) { line.startNewSubPath(x, y); fill.startNewSubPath(x, p.getBottom()); fill.lineTo(x, y); started = true; }
                else { line.lineTo(x, y); fill.lineTo(x, y); }
            }
            fill.lineTo(p.getX() + dx * static_cast<float>(histN - 1), p.getBottom());
            fill.closeSubPath();
            g.setGradientFill(juce::ColourGradient(autoRed.withAlpha(0.45f), 0.0f, p.getY(), meterPurple.withAlpha(0.08f), 0.0f, p.getBottom(), false));
            g.fillPath(fill);
            g.setColour(autoRed.brighter(0.3f));
            g.strokePath(line, juce::PathStrokeType(1.6f));
        }
        if (i > -70.0f)
        {
            juce::Path d;
            d.startNewSubPath(p.getX(), yOf(i));
            d.lineTo(p.getRight(), yOf(i));
            juce::Path dashed;
            const float dashes[] = { 5.0f, 4.0f };
            juce::PathStrokeType(1.2f).createDashedStroke(dashed, d, dashes, 2);
            g.setColour(juce::Colours::white.withAlpha(0.75f));
            g.fillPath(dashed);
            g.setFont(makeFont(9.0f, true));
            g.drawText("I " + juce::String(i, 1), juce::Rectangle<float>(p.getRight() - 60.0f, yOf(i) - 13.0f, 60.0f, 12.0f),
                       juce::Justification::centredRight, false);
        }
        g.setColour(lavenderMuted.withAlpha(0.7f));
        g.setFont(makeFont(9.0f, true));
        const int minutes = (span + 59) / 60;
        g.drawText(juce::String(minutes) + " min", r.reduced(8.0f, 4.0f), juce::Justification::bottomRight, false);
    }

    float xOfHz(juce::Rectangle<float> p, double hz) const
    {
        return p.getX() + p.getWidth() * static_cast<float>(std::log(hz / 20.0) / std::log(1000.0));
    }

    void drawSpectrum(juce::Graphics& g, juce::Rectangle<float> r)
    {
        using namespace BMColors;
        frame(g, r, "SPECTRE");
        auto p = r.reduced(30.0f, 20.0f);
        constexpr float lo = -84.0f, hi = -6.0f;
        auto yOf = [&](float v) { return p.getBottom() - (std::clamp(v, lo, hi) - lo) / (hi - lo) * p.getHeight(); };

        g.setFont(makeFont(9.0f, true));
        for (double hz : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
        {
            const float x = xOfHz(p, hz);
            g.setColour(lavenderMuted.withAlpha(0.15f));
            g.drawVerticalLine(juce::roundToInt(x), p.getY(), p.getBottom());
            g.setColour(lavenderMuted.withAlpha(0.7f));
            g.drawText(hz >= 1000.0 ? juce::String(hz / 1000.0, 0) + "k" : juce::String(juce::roundToInt(hz)),
                       juce::Rectangle<float>(x - 16.0f, p.getBottom() + 2.0f, 32.0f, 12.0f), juce::Justification::centred, false);
        }

        juce::Path line, fill;
        for (int k = 0; k < ScopeAnalyser::kPoints; ++k)
        {
            const float x = p.getX() + p.getWidth() * static_cast<float>(k) / (ScopeAnalyser::kPoints - 1);
            // Pente +3 dB/oct (lecture « bruit rose = plat », comme la plupart des analyseurs de mastering)
            const double hz = ScopeAnalyser::pointHz(static_cast<float>(k));
            const float y = yOf(spec[static_cast<size_t>(k)] + 3.0f * static_cast<float>(std::log2(hz / 1000.0)));
            if (k == 0) { line.startNewSubPath(x, y); fill.startNewSubPath(x, p.getBottom()); fill.lineTo(x, y); }
            else { line.lineTo(x, y); fill.lineTo(x, y); }
        }
        fill.lineTo(p.getRight(), p.getBottom());
        fill.closeSubPath();
        g.setGradientFill(juce::ColourGradient(meterPink.withAlpha(0.45f), 0.0f, p.getY(), meterPurple.withAlpha(0.1f), 0.0f, p.getBottom(), false));
        g.fillPath(fill);
        g.setColour(meterPink.brighter(0.3f));
        g.strokePath(line, juce::PathStrokeType(1.4f));
    }

    void drawGonio(juce::Graphics& g, juce::Rectangle<float> r)
    {
        using namespace BMColors;
        frame(g, r, "GONIOMETRE");
        auto p = r.reduced(16.0f, 18.0f);
        const auto c = p.getCentre();
        const float rad = std::min(p.getWidth(), p.getHeight()) * 0.5f;
        g.setColour(lavenderMuted.withAlpha(0.2f));
        g.drawLine(c.x - rad, c.y + rad, c.x + rad, c.y - rad, 1.0f);   // R
        g.drawLine(c.x - rad, c.y - rad, c.x + rad, c.y + rad, 1.0f);   // L
        g.drawVerticalLine(juce::roundToInt(c.x), c.y - rad, c.y + rad);
        g.setFont(makeFont(9.0f, true));
        g.setColour(lavenderMuted.withAlpha(0.7f));
        g.drawText("L", juce::Rectangle<float>(c.x - rad, c.y - rad, 14.0f, 12.0f), juce::Justification::centred, false);
        g.drawText("R", juce::Rectangle<float>(c.x + rad - 14.0f, c.y - rad, 14.0f, 12.0f), juce::Justification::centred, false);
        g.drawText("M", juce::Rectangle<float>(c.x - 7.0f, c.y - rad - 2.0f, 14.0f, 12.0f), juce::Justification::centred, false);

        juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(r.reduced(2.0f).toNearestInt());
        g.setColour(stereo.withAlpha(0.55f));
        const float k = rad * gonScale * 0.7071f;
        for (int n = 0; n < kGon; ++n)
        {
            const float l = gonL[static_cast<size_t>(n)], rr = gonR[static_cast<size_t>(n)];
            const float x = c.x + (rr - l) * k;
            const float y = c.y - (l + rr) * k;
            g.fillRect(x, y, 1.6f, 1.6f);
        }
        g.setColour(corr < -0.15f ? verdictBad : corr < 0.2f ? verdictWatch : lavenderAccent);
        g.setFont(makeFont(10.0f, true));
        g.drawText("corr " + juce::String(corr, 2), r.reduced(8.0f, 4.0f), juce::Justification::bottomRight, false);
    }

    void drawPanFreq(juce::Graphics& g, juce::Rectangle<float> r)
    {
        using namespace BMColors;
        frame(g, r, "PANORAMIQUE / FREQUENCE");
        auto p = r.reduced(30.0f, 20.0f);
        g.setColour(lavenderMuted.withAlpha(0.2f));
        g.drawVerticalLine(juce::roundToInt(p.getCentreX()), p.getY(), p.getBottom());
        g.setFont(makeFont(9.0f, true));
        g.setColour(lavenderMuted.withAlpha(0.7f));
        g.drawText("L", p.withWidth(12.0f).withY(p.getBottom() + 2.0f).withHeight(12.0f), juce::Justification::centred, false);
        g.drawText("R", p.withX(p.getRight() - 12.0f).withWidth(12.0f).withY(p.getBottom() + 2.0f).withHeight(12.0f), juce::Justification::centred, false);
        auto yOfHz = [&](double hz) { return p.getBottom() - p.getHeight() * static_cast<float>(std::log(hz / 20.0) / std::log(1000.0)); };
        for (double hz : { 100.0, 1000.0, 10000.0 })
        {
            const float y = yOfHz(hz);
            g.setColour(lavenderMuted.withAlpha(0.15f));
            g.drawHorizontalLine(juce::roundToInt(y), p.getX(), p.getRight());
            g.setColour(lavenderMuted.withAlpha(0.7f));
            g.drawText(hz >= 1000.0 ? juce::String(hz / 1000.0, 0) + "k" : juce::String(juce::roundToInt(hz)),
                       juce::Rectangle<float>(r.getX() + 2.0f, y - 6.0f, 26.0f, 12.0f), juce::Justification::centredRight, false);
        }
        for (int k = 0; k < ScopeAnalyser::kPoints; ++k)
        {
            const float lv = std::clamp((lvl[static_cast<size_t>(k)] + 80.0f) / 70.0f, 0.0f, 1.0f);
            if (lv <= 0.02f) continue;
            const float x = p.getCentreX() + 0.5f * p.getWidth() * std::clamp(pan[static_cast<size_t>(k)], -1.0f, 1.0f);
            const float y = yOfHz(ScopeAnalyser::pointHz(static_cast<float>(k)));
            const float sz = 2.0f + 5.0f * lv;
            g.setColour(stereo.interpolatedWith(meterPink, static_cast<float>(k) / ScopeAnalyser::kPoints).withAlpha(0.25f + 0.6f * lv));
            g.fillEllipse(x - sz * 0.5f, y - sz * 0.5f, sz, sz);
        }
    }

    juce::TextButton closeBtn, resetBtn;
    float m = -100.0f, s = -100.0f, i = -100.0f, lra = 0.0f, pk = -100.0f, psr = 0.0f, corr = 1.0f, gonScale = 10.0f;
    bool tp = false;
    int histN = 0;
    std::array<float, BMTelemetry::kHistory> hist {};
    std::array<float, ScopeAnalyser::kPoints> spec {}, pan {}, lvl {};
    std::array<float, kGon> gonL {}, gonR {};
};
