#pragma once

#include <juce_core/juce_core.h>
#include <atomic>
#include <cmath>
#include <vector>
#include <algorithm>

namespace bm
{
    inline float dbToGain(float db) noexcept { return std::pow(10.0f, db * 0.05f); }
    inline float gainToDb(float g, float floorDb = -120.0f) noexcept
    {
        return g > 1.0e-6f ? 20.0f * std::log10(g) : floorDb;
    }

    // Maximum atomique sans verrou (pour les crêtes publiées vers l'UI).
    inline void atomicMax(std::atomic<float>& a, float v) noexcept
    {
        float cur = a.load(std::memory_order_relaxed);
        while (v > cur && ! a.compare_exchange_weak(cur, v, std::memory_order_relaxed)) {}
    }

    // ---------------------------------------------------------------------------
    // Biquad en double (forme transposée II) + formules RBJ. Le double garde la
    // précision des filtres très graves (12 Hz à 192 kHz).
    // ---------------------------------------------------------------------------
    struct BiquadCoeffs
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;

        // Réponse en amplitude (dB) à la fréquence hz.
        double magnitudeDb(double sr, double hz) const noexcept
        {
            const double w = 2.0 * juce::MathConstants<double>::pi * hz / sr;
            const double c1 = std::cos(w), s1 = std::sin(w), c2 = std::cos(2.0 * w), s2 = std::sin(2.0 * w);
            const double nr = b0 + b1 * c1 + b2 * c2, ni = -(b1 * s1 + b2 * s2);
            const double dr = 1.0 + a1 * c1 + a2 * c2, di = -(a1 * s1 + a2 * s2);
            const double m = std::sqrt((nr * nr + ni * ni) / std::max(1.0e-30, dr * dr + di * di));
            return 20.0 * std::log10(std::max(1.0e-9, m));
        }
    };

    namespace rbj
    {
        struct Pre { double c, al, A; };
        inline Pre pre(double sr, double hz, double q, double db = 0.0) noexcept
        {
            const double w = 2.0 * juce::MathConstants<double>::pi * std::min(hz, 0.49 * sr) / sr;
            return { std::cos(w), std::sin(w) / (2.0 * q), std::pow(10.0, db / 40.0) };
        }
        inline BiquadCoeffs norm(double b0, double b1, double b2, double a0, double a1, double a2) noexcept
        {
            return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
        }
        inline BiquadCoeffs highpass(double sr, double hz, double q) noexcept
        {
            const auto p = pre(sr, hz, q);
            return norm((1 + p.c) / 2, -(1 + p.c), (1 + p.c) / 2, 1 + p.al, -2 * p.c, 1 - p.al);
        }
        inline BiquadCoeffs lowpass(double sr, double hz, double q) noexcept
        {
            const auto p = pre(sr, hz, q);
            return norm((1 - p.c) / 2, 1 - p.c, (1 - p.c) / 2, 1 + p.al, -2 * p.c, 1 - p.al);
        }
        inline BiquadCoeffs bell(double sr, double hz, double q, double db) noexcept
        {
            const auto p = pre(sr, hz, q, db);
            return norm(1 + p.al * p.A, -2 * p.c, 1 - p.al * p.A, 1 + p.al / p.A, -2 * p.c, 1 - p.al / p.A);
        }
        inline BiquadCoeffs lowShelf(double sr, double hz, double q, double db) noexcept
        {
            const auto p = pre(sr, hz, q, db);
            const double A = p.A, sq = 2.0 * std::sqrt(A) * p.al;
            return norm(A * ((A + 1) - (A - 1) * p.c + sq), 2 * A * ((A - 1) - (A + 1) * p.c), A * ((A + 1) - (A - 1) * p.c - sq),
                        (A + 1) + (A - 1) * p.c + sq, -2 * ((A - 1) + (A + 1) * p.c), (A + 1) + (A - 1) * p.c - sq);
        }
        inline BiquadCoeffs highShelf(double sr, double hz, double q, double db) noexcept
        {
            const auto p = pre(sr, hz, q, db);
            const double A = p.A, sq = 2.0 * std::sqrt(A) * p.al;
            return norm(A * ((A + 1) + (A - 1) * p.c + sq), -2 * A * ((A - 1) + (A + 1) * p.c), A * ((A + 1) + (A - 1) * p.c - sq),
                        (A + 1) - (A - 1) * p.c + sq, 2 * ((A - 1) - (A + 1) * p.c), (A + 1) - (A - 1) * p.c - sq);
        }
    }

    struct Biquad
    {
        BiquadCoeffs c;
        double s1 = 0.0, s2 = 0.0;
        float process(float xf) noexcept
        {
            const double x = xf;
            const double y = c.b0 * x + s1;
            s1 = c.b1 * x - c.a1 * y + s2;
            s2 = c.b2 * x - c.a2 * y;
            return static_cast<float>(y);
        }
        void reset() noexcept { s1 = s2 = 0.0; }
    };

    // Ligne de retard entière, mémoire allouée une seule fois dans prepare().
    class DelayLine
    {
    public:
        void prepare(int maxDelaySamples)
        {
            buffer.assign(static_cast<size_t>(juce::nextPowerOfTwo(maxDelaySamples + 1)), 0.0f);
            mask = static_cast<int>(buffer.size()) - 1;
            writePos = 0;
        }
        void reset() noexcept { std::fill(buffer.begin(), buffer.end(), 0.0f); writePos = 0; }

        // Écrit x et renvoie l'échantillon retardé de `delay` (0 = pas de retard).
        float process(float x, int delay) noexcept
        {
            buffer[static_cast<size_t>(writePos)] = x;
            const float y = buffer[static_cast<size_t>((writePos - delay) & mask)];
            writePos = (writePos + 1) & mask;
            return y;
        }

    private:
        std::vector<float> buffer;
        int mask = 0, writePos = 0;
    };
}
