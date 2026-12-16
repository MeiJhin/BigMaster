#pragma once

// ---------------------------------------------------------------------------
// MONITOR : simulation d'écoute, en toute fin de chaîne, APRÈS les mètres.
// Jamais imprimée dans l'export : le processeur ne l'applique pas en rendu
// hors ligne (isNonRealtime()).
//
// Modes : None, Mono (Mid sur les deux HP), Sides (Side seul, en mono),
// Laptop, Smartphone, Car, Home Cinema.
// Les appareils sont des APPROXIMATIONS par courbes d'EQ typiques (coupe-bas
// du haut-parleur avec sa résonance, bosses/creux, bande passante, largeur),
// pas des mesures réelles. Le chargement de réponses impulsionnelles (.wav)
// est prévu plus tard : il remplacera ces courbes appareil par appareil.
// Changement de mode : fondu sortant/entrant de 15 ms, sans clic.
// ---------------------------------------------------------------------------

#include "DSPUtils.h"
#include <juce_audio_basics/juce_audio_basics.h>

namespace bm
{
    class MonitorModule
    {
    public:
        enum Mode { none = 0, mono, sides, laptop, smartphone, car, homeCinema, numModes };
        static constexpr int kMaxStages = 6;

        struct Stage { enum Type { hp, lp, bell, lowShelf, highShelf } type; double hz, q, db; };
        struct Device { int numStages; Stage st[kMaxStages]; float width; float trimDb; };

        // Courbes typiques (sources : réponses publiées de petits HP, mesures d'habitacle) ;
        // width = gain du Side (0 = mono), trimDb = compensation de niveau approximative.
        static const Device& device(int mode) noexcept
        {
            static const Device devices[] = {
                // Laptop : HP 2 × 2 cm, coupure ~180 Hz avec bosse de résonance, médium-aigu en avant, image étroite
                { 5, { { Stage::hp, 180.0, 1.1, 0 }, { Stage::hp, 150.0, 0.7, 0 }, { Stage::bell, 320.0, 1.4, 3.0 },
                       { Stage::bell, 2800.0, 1.2, 3.0 }, { Stage::lp, 14000.0, 0.7, 0 } }, 0.55f, 2.0f },
                // Smartphone : HP ~1 cm, rien sous ~400 Hz, pic 1–4 kHz, aigu limité, quasi mono
                { 5, { { Stage::hp, 450.0, 1.3, 0 }, { Stage::hp, 380.0, 0.7, 0 }, { Stage::bell, 1000.0, 1.0, 2.0 },
                       { Stage::bell, 3500.0, 1.3, 5.0 }, { Stage::lp, 9000.0, 0.8, 0 } }, 0.15f, 5.0f },
                // Voiture : gain d'habitacle dans le grave, onde stationnaire ~250 Hz, aigu un peu terne
                { 5, { { Stage::hp, 30.0, 0.7, 0 }, { Stage::lowShelf, 90.0, 0.7, 6.0 }, { Stage::bell, 250.0, 1.5, -3.5 },
                       { Stage::bell, 2500.0, 1.0, -2.0 }, { Stage::highShelf, 8000.0, 0.7, -3.0 } }, 0.85f, -2.5f },
                // Home cinéma : caisson (grave étendu et renforcé), centre légèrement creusé, aigu ouvert
                { 4, { { Stage::hp, 22.0, 0.7, 0 }, { Stage::lowShelf, 70.0, 0.8, 4.0 }, { Stage::bell, 3000.0, 1.0, -1.5 },
                       { Stage::highShelf, 10000.0, 0.7, 1.5 } }, 1.1f, -1.5f },
            };
            return devices[std::clamp(mode - laptop, 0, 3)];
        }

        void prepare(double sr, int mode)
        {
            sampleRate = sr;
            fadeStep = static_cast<float>(1.0 / (0.015 * sr));
            current = std::clamp(mode, 0, numModes - 1);
            pending = current;
            gain = 1.0f;
            design(current);
        }

        void process(float* L, float* R, int n, int mode) noexcept
        {
            mode = std::clamp(mode, 0, numModes - 1);
            if (mode != pending) pending = mode;
            if (current == none && pending == none) return;

            for (int i = 0; i < n; ++i)
            {
                // Fondu : on descend vers 0, on change de mode, on remonte.
                if (pending != current)
                {
                    gain -= fadeStep;
                    if (gain <= 0.0f)
                    {
                        gain = 0.0f;
                        current = pending;
                        design(current);
                    }
                }
                else if (gain < 1.0f)
                {
                    gain = std::min(1.0f, gain + fadeStep);
                }

                float l = L[i], r = R[i];
                if (current != none)
                {
                    const float m = 0.5f * (l + r), s = 0.5f * (l - r);
                    if (current == mono)       { l = r = m; }
                    else if (current == sides) { l = r = s; }
                    else
                    {
                        const float sw = s * width;
                        l = m + sw;
                        r = m - sw;
                        for (int k = 0; k < numStages; ++k)
                        {
                            l = fl[k].process(l);
                            r = fr[k].process(r);
                        }
                        l *= trim;
                        r *= trim;
                    }
                }

                // Pendant le fondu, on passe par le mode « sec » (None) : sortie = dry + g·(traité − dry)
                const float g = (current == none) ? 0.0f : gain;
                L[i] += g * (l - L[i]);
                R[i] += g * (r - R[i]);
            }
        }

    private:
        void design(int mode) noexcept
        {
            numStages = 0;
            width = 1.0f;
            trim = 1.0f;
            for (int k = 0; k < kMaxStages; ++k) { fl[k].reset(); fr[k].reset(); }
            if (mode < laptop) return;
            const auto& d = device(mode);
            numStages = d.numStages;
            width = d.width;
            trim = dbToGain(d.trimDb);
            for (int k = 0; k < numStages; ++k)
            {
                const auto& s = d.st[k];
                BiquadCoeffs c;
                switch (s.type)
                {
                    case Stage::hp:        c = rbj::highpass(sampleRate, s.hz, s.q); break;
                    case Stage::lp:        c = rbj::lowpass(sampleRate, s.hz, s.q); break;
                    case Stage::bell:      c = rbj::bell(sampleRate, s.hz, s.q, s.db); break;
                    case Stage::lowShelf:  c = rbj::lowShelf(sampleRate, s.hz, s.q, s.db); break;
                    case Stage::highShelf: c = rbj::highShelf(sampleRate, s.hz, s.q, s.db); break;
                }
                fl[k].c = c;
                fr[k].c = c;
            }
        }

        double sampleRate = 48000.0;
        float fadeStep = 0.001f, gain = 1.0f, width = 1.0f, trim = 1.0f;
        int current = none, pending = none, numStages = 0;
        Biquad fl[kMaxStages], fr[kMaxStages];
    };
}
