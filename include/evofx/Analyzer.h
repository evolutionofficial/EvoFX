#pragma once
#include "Common.h"
#include <atomic>
#include <complex>

namespace evofx {
// Spectrum data for the EQ display. push() on the audio thread (before or after the EQ
// for Pre/Post), read() on the UI thread. No locks, no allocation.
class Analyzer {
public:
    static constexpr int kSize = 4096, kBins = kSize / 2;
    void push(const float* const* io, int channels, int n) {
        int w = pos.load(std::memory_order_relaxed);
        for (int i = 0; i < n; ++i) {
            float m = 0.0f;
            for (int c = 0; c < channels; ++c) m += io[c][i];
            ring[w].store(m / static_cast<float>(std::max(channels, 1)), std::memory_order_relaxed);
            w = (w + 1) % kSize;
        }
        pos.store(w, std::memory_order_release);
    }
    // Writes kBins levels in dB (0 dB = full scale sine). Bin k is at k * sampleRate / kSize.
    void read(float* db) const {
        std::complex<float> x[kSize];
        const int start = pos.load(std::memory_order_acquire);
        for (int i = 0; i < kSize; ++i) {
            const float hann = 0.5f - 0.5f * static_cast<float>(std::cos(2.0 * kPi * i / kSize));
            x[i] = ring[(start + i) % kSize].load(std::memory_order_relaxed) * hann;
        }
        for (int i = 1, j = 0; i < kSize; ++i) {
            int bit = kSize >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j |= bit;
            if (i < j) std::swap(x[i], x[j]);
        }
        for (int len = 2; len <= kSize; len <<= 1) {
            const auto step = std::polar(1.0f, static_cast<float>(-2.0 * kPi / len));
            for (int i = 0; i < kSize; i += len) {
                std::complex<float> w(1.0f, 0.0f);
                for (int k = 0; k < len / 2; ++k, w *= step) {
                    const auto a = x[i + k], b = x[i + k + len / 2] * w;
                    x[i + k] = a + b; x[i + k + len / 2] = a - b;
                }
            }
        }
        for (int k = 0; k < kBins; ++k) db[k] = gainToDb(std::abs(x[k]) * 4.0f / kSize);
    }
private:
    std::atomic<float> ring[kSize] {};
    std::atomic<int> pos{0};
};
}
