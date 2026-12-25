#pragma once
#include "Common.h"
#include <cstdint>
#include <vector>

namespace evofx {

struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] = {}, z2[2] = {};
    enum class T { LP, HP, AP, Peak, LowShelf, HighShelf };
    void set(T t, double sr, double f, double q = 0.70710678, double db = 0.0) {
        const double w = 2.0 * kPi * std::clamp(f, 10.0, sr * 0.45) / sr, cs = std::cos(w);
        const double al = std::sin(w) / (2.0 * q), A = std::pow(10.0, db / 40.0), sq = 2.0 * std::sqrt(A) * al;
        double n0 = 1, n1 = -2 * cs, n2 = 1, d0 = 1 + al, d1 = -2 * cs, d2 = 1 - al;
        switch (t) {
            case T::LP: n0 = (1 - cs) / 2; n1 = 1 - cs; n2 = n0; break;
            case T::HP: n0 = (1 + cs) / 2; n1 = -(1 + cs); n2 = n0; break;
            case T::AP: n0 = 1 - al; n2 = 1 + al; break;
            case T::Peak: n0 = 1 + al * A; n2 = 1 - al * A; d0 = 1 + al / A; d2 = 1 - al / A; break;
            case T::LowShelf:
                n0 = A * ((A + 1) - (A - 1) * cs + sq); n1 = 2 * A * ((A - 1) - (A + 1) * cs);
                n2 = A * ((A + 1) - (A - 1) * cs - sq); d0 = (A + 1) + (A - 1) * cs + sq;
                d1 = -2 * ((A - 1) + (A + 1) * cs); d2 = (A + 1) + (A - 1) * cs - sq; break;
            case T::HighShelf:
                n0 = A * ((A + 1) + (A - 1) * cs + sq); n1 = -2 * A * ((A - 1) + (A + 1) * cs);
                n2 = A * ((A + 1) + (A - 1) * cs - sq); d0 = (A + 1) - (A - 1) * cs + sq;
                d1 = 2 * ((A - 1) - (A + 1) * cs); d2 = (A + 1) - (A - 1) * cs - sq; break;
        }
        b0 = n0 / d0; b1 = n1 / d0; b2 = n2 / d0; a1 = d1 / d0; a2 = d2 / d0;
    }
    float tick(float x, int c) {
        const double y = b0 * x + z1[c];
        z1[c] = b1 * x - a1 * y + z2[c];
        z2[c] = b2 * x - a2 * y;
        if (std::fabs(z1[c]) < 1e-30) z1[c] = 0;
        if (std::fabs(z2[c]) < 1e-30) z2[c] = 0;
        return static_cast<float>(y);
    }
    void reset() { z1[0] = z1[1] = z2[0] = z2[1] = 0; }
};

// 4x oversampling with windowed-sinc FIR. Latency: kTaps/4 samples at base rate.
class Oversampler {
public:
    static constexpr int kF = 4, kTaps = 129, kLatency = (kTaps - 1) / kF;
    Oversampler() {
        double sum = 0;
        for (int i = 0; i < kTaps; ++i) {
            const double m = i - (kTaps - 1) / 2.0, x = m * 0.9 / kF;
            const double s = m == 0 ? 1.0 : std::sin(kPi * x) / (kPi * x);
            const double w = 0.42 - 0.5 * std::cos(2 * kPi * i / (kTaps - 1)) + 0.08 * std::cos(4 * kPi * i / (kTaps - 1));
            h[i] = static_cast<float>(s * w); sum += h[i];
        }
        for (auto& v : h) v = static_cast<float>(v / sum);
    }
    void reset() { *this = Oversampler(); }
    template <class Fn> float process(float x, Fn&& shape) {
        float out = 0.0f;
        for (int k = 0; k < kF; ++k) {
            up[upPos] = k == 0 ? x * kF : 0.0f;
            const float u = fir(up, upPos);
            upPos = (upPos + 1) % kTaps;
            down[downPos] = shape(u);
            if (k == 0) out = fir(down, downPos);
            downPos = (downPos + 1) % kTaps;
        }
        return out;
    }
private:
    float fir(const float* b, int pos) const {
        float s = 0.0f;
        for (int i = 0; i <= pos; ++i) s += h[i] * b[pos - i];
        for (int i = pos + 1; i < kTaps; ++i) s += h[i] * b[pos - i + kTaps];
        return s;
    }
    float h[kTaps], up[kTaps] = {}, down[kTaps] = {};
    int upPos = 0, downPos = 0;
};

// Fixed delay, also used to keep dry signals aligned with latent wet paths.
struct Line {
    std::vector<float> b; int w = 0;
    void prepare(int n) { b.assign(static_cast<size_t>(std::max(n, 1)), 0.0f); w = 0; }
    void push(float x) { b[static_cast<size_t>(w)] = x; if (++w >= static_cast<int>(b.size())) w = 0; }
    float at(int d) const {   // d = 1 is the newest sample
        int i = w - d; const int n = static_cast<int>(b.size());
        while (i < 0) i += n;
        return b[static_cast<size_t>(i)];
    }
    float frac(double d) const {
        const int i = static_cast<int>(d); const float t = static_cast<float>(d - i);
        return at(i) + t * (at(i + 1) - at(i));
    }
};

struct Noise {
    std::uint32_t s = 0x12345678u;
    float next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return static_cast<float>(s) * 4.6566129e-10f - 1.0f; }
};
}
