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
