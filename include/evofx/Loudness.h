#pragma once
#include "Dsp.h"

namespace evofx {
// ITU-R BS.1770 loudness: momentary (400 ms), short term (3 s), integrated (gated).
// Integrated keeps up to one hour; call reset() to start a new measurement.
class Loudness {
public:
    void prepare(double sampleRate) {
        sr = sampleRate;
        auto design = [this](Biquad& f, double f0, double q, bool shelf) {
            const double K = std::tan(kPi * f0 / sr), Vh = std::pow(10.0, 3.999843853973347 / 20.0), Vb = std::pow(Vh, 0.4996667741545416);
            const double a0 = 1 + K / q + K * K;
            if (shelf) { f.b0 = (Vh + Vb * K / q + K * K) / a0; f.b1 = 2 * (K * K - Vh) / a0; f.b2 = (Vh - Vb * K / q + K * K) / a0; }
            else { f.b0 = 1; f.b1 = -2; f.b2 = 1; }
            f.a1 = 2 * (K * K - 1) / a0; f.a2 = (1 - K / q + K * K) / a0;
        };
        design(shelf, 1681.974450955533, 0.7071752369554196, true);
        design(high, 38.13547087602444, 0.5003270373238773, false);
        hop = static_cast<int>(sr * 0.1);
        blocks.reserve(36000);
        reset();
    }
    void reset() { shelf.reset(); high.reset(); blocks.clear(); for (auto& h : hops) h = 0; acc = 0; count = 0; seen = 0; }
    void push(const float* const* io, int channels, int n) {
        for (int i = 0; i < n; ++i) {
            for (int c = 0; c < std::min(channels, 2); ++c) {
                const float y = high.tick(shelf.tick(io[c][i], c), c);
                acc += static_cast<double>(y) * y;
            }
            if (++count == hop) {
                hops[seen % 30] = acc / hop; acc = 0; count = 0; ++seen;
                if (seen >= 4 && blocks.size() < blocks.capacity()) blocks.push_back(mean(4));
            }
        }
    }
    double momentary() const { return lufs(mean(4)); }
    double shortTerm() const { return lufs(mean(30)); }
    double integrated() const {
        double sum = 0; int n = 0;
        for (double b : blocks) if (lufs(b) > -70) { sum += b; ++n; }
        if (!n) return -120;
        const double gate = lufs(sum / n) - 10;
        double s2 = 0; int n2 = 0;
        for (double b : blocks) if (lufs(b) > -70 && lufs(b) > gate) { s2 += b; ++n2; }
        return n2 ? lufs(s2 / n2) : -120;
    }
private:
    static double lufs(double p) { return p > 1e-12 ? -0.691 + 10 * std::log10(p) : -120.0; }
    double mean(int k) const {
        const int have = static_cast<int>(std::min<long>(seen, k));
        double s = 0;
        for (int i = 1; i <= have; ++i) s += hops[(seen - i) % 30];
        return have ? s / have : 0;
    }
    Biquad shelf, high; double sr = 48000, acc = 0, hops[30] = {}; int hop = 4800, count = 0; long seen = 0;
    std::vector<double> blocks;
};
}
