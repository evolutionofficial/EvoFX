#pragma once
#include "Common.h"
#include <array>
#include <complex>

namespace evofx {
// 8-band EQ, RBJ cookbook biquads (transposed direct form II, double precision).
class ParametricEq {
public:
    enum class Type { Bell, LowShelf, HighShelf, LowCut, HighCut };
    struct Band { bool on = false; Type type = Type::Bell; float freq = 1000.0f, gainDb = 0.0f, q = 0.707f; };
    static constexpr int kBands = 8;

    void prepare(double sampleRate) {
        sr = sampleRate;
        for (auto& s : st) {
            s.f.prepare(sr / kChunk, 20.0); s.g.prepare(sr / kChunk, 20.0);
            s.q.prepare(sr / kChunk, 20.0); s.amt.prepare(sr / kChunk, 10.0);
        }
        for (int i = 0; i < kBands; ++i) setBand(i, st[i].band);
        reset();
    }
    void setBand(int i, const Band& b) {
        if (i < 0 || i >= kBands) return;
        auto& s = st[i];
        // Changing filter type restarts from silence (amount fades in) to avoid a jump.
        if (b.type != s.band.type) { s.amt.value = 0.0; s.clear(); }
        s.band = b;
        s.f.set(std::log(std::clamp<double>(b.freq, 10.0, sr * 0.49)));
        s.g.set(std::clamp(b.gainDb, -30.0f, 30.0f));
        s.q.set(std::clamp(b.q, 0.1f, 18.0f));
        s.amt.set(b.on ? 1.0 : 0.0);
    }
    void reset() {
        for (auto& s : st) { s.f.snap(); s.g.snap(); s.q.snap(); s.amt.snap(); s.clear(); s.update(sr); }
        phase = 0;
    }
    void process(float* const* io, int channels, int n) {
        channels = std::min(channels, kMaxChannels);
        for (int i = 0; i < n; ++i) {
            if (phase == 0)
                for (auto& s : st) { s.f.next(); s.g.next(); s.q.next(); s.amt.next(); s.update(sr); }
            phase = (phase + 1) % kChunk;
            for (auto& s : st) {
                if (!s.band.on && s.amt.value < 1.0e-4) continue;
                for (int c = 0; c < channels; ++c) {
                    const double x = io[c][i];
                    const double y = s.b0 * x + s.z1[c];
                    s.z1[c] = s.b1 * x - s.a1 * y + s.z2[c];
                    s.z2[c] = s.b2 * x - s.a2 * y;
                    io[c][i] = static_cast<float>(x + s.amt.value * (y - x));
                }
            }
        }
    }
    // Total response of the active bands at a frequency (for drawing the curve).
    double magnitudeDb(double freq) const {
        const std::complex<double> z = std::polar(1.0, -2.0 * kPi * freq / sr);
        double db = 0.0;
        for (const auto& s : st)
            if (s.band.on)
                db += 20.0 * std::log10(std::abs((s.b0 + s.b1 * z + s.b2 * z * z) / (1.0 + s.a1 * z + s.a2 * z * z)) + 1e-12);
        return db;
    }
private:
    static constexpr int kChunk = 16;
    struct State {
        Band band;
        Smoothed f, g, q, amt;
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        double z1[kMaxChannels] = {}, z2[kMaxChannels] = {};
        void clear() { for (int c = 0; c < kMaxChannels; ++c) z1[c] = z2[c] = 0.0; }
        void update(double sr) {
            const double w = 2.0 * kPi * std::exp(f.value) / sr, cs = std::cos(w);
            const double A = std::pow(10.0, g.value / 40.0), al = std::sin(w) / (2.0 * q.value);
            const double sq = 2.0 * std::sqrt(A) * al;
            double n0 = 1, n1 = 0, n2 = 0, d0 = 1, d1 = 0, d2 = 0;
            switch (band.type) {
                case Type::Bell:
                    n0 = 1 + al * A; n1 = -2 * cs; n2 = 1 - al * A;
                    d0 = 1 + al / A; d1 = -2 * cs; d2 = 1 - al / A; break;
                case Type::LowShelf:
                    n0 = A * ((A + 1) - (A - 1) * cs + sq); n1 = 2 * A * ((A - 1) - (A + 1) * cs);
                    n2 = A * ((A + 1) - (A - 1) * cs - sq); d0 = (A + 1) + (A - 1) * cs + sq;
                    d1 = -2 * ((A - 1) + (A + 1) * cs); d2 = (A + 1) + (A - 1) * cs - sq; break;
                case Type::HighShelf:
                    n0 = A * ((A + 1) + (A - 1) * cs + sq); n1 = -2 * A * ((A - 1) + (A + 1) * cs);
                    n2 = A * ((A + 1) + (A - 1) * cs - sq); d0 = (A + 1) - (A - 1) * cs + sq;
                    d1 = 2 * ((A - 1) - (A + 1) * cs); d2 = (A + 1) - (A - 1) * cs - sq; break;
                case Type::LowCut:
                    n0 = (1 + cs) / 2; n1 = -(1 + cs); n2 = n0;
                    d0 = 1 + al; d1 = -2 * cs; d2 = 1 - al; break;
                case Type::HighCut:
                    n0 = (1 - cs) / 2; n1 = 1 - cs; n2 = n0;
                    d0 = 1 + al; d1 = -2 * cs; d2 = 1 - al; break;
            }
            b0 = n0 / d0; b1 = n1 / d0; b2 = n2 / d0; a1 = d1 / d0; a2 = d2 / d0;
        }
    };
    std::array<State, kBands> st;
    double sr = 48000.0;
    int phase = 0;
};
}
