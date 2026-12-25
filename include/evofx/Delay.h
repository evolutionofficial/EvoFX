#pragma once
#include "Common.h"
#include <vector>

namespace evofx {
// Digital delay with filtered feedback, optional ping-pong.
// prepare() allocates; process() never does. Call setters from the audio thread.
class Delay {
public:
    struct Params {
        float timeMs = 350.0f, feedback = 0.35f, mix = 0.25f;
        float lowCutHz = 80.0f, highCutHz = 9000.0f;
        bool pingPong = false;
    };
    static constexpr float kMaxMs = 4000.0f;

    void prepare(double sampleRate) {
        sr = sampleRate;
        size = static_cast<int>(sr * kMaxMs * 0.001) + 8;
        for (auto& b : buf) b.assign(static_cast<size_t>(size), 0.0f);
        time.prepare(sr, 80.0); fb.prepare(sr, 20.0); mixS.prepare(sr, 20.0);
        setParams(p); reset();
    }
    void setParams(const Params& np) {
        p = np;
        time.set(std::clamp<double>(p.timeMs, 1.0, kMaxMs) * 0.001 * sr);
        fb.set(std::clamp(p.feedback, 0.0f, 0.98f));
        mixS.set(std::clamp(p.mix, 0.0f, 1.0f));
        lpA = 1.0f - static_cast<float>(std::exp(-2.0 * kPi * std::min<double>(p.highCutHz, sr * 0.49) / sr));
        hpA = 1.0f - static_cast<float>(std::exp(-2.0 * kPi * std::max(p.lowCutHz, 1.0f) / sr));
    }
    void reset() {
        for (auto& b : buf) std::fill(b.begin(), b.end(), 0.0f);
        for (int c = 0; c < kMaxChannels; ++c) lp[c] = hpLp[c] = 0.0f;
        write = 0; time.snap(); fb.snap(); mixS.snap();
    }
    void process(float* const* io, int channels, int n) {
        channels = std::min(channels, kMaxChannels);
        for (int i = 0; i < n; ++i) {
            const double d = time.next();
            const float f = static_cast<float>(fb.next()), m = static_cast<float>(mixS.next());
            float wet[kMaxChannels] = {}, dry[kMaxChannels] = {};
            for (int c = 0; c < channels; ++c) {
                dry[c] = io[c][i];
                const float x = read(c, d);
                lp[c] = flush(lp[c] + lpA * (x - lp[c]));
                hpLp[c] = flush(hpLp[c] + hpA * (lp[c] - hpLp[c]));
                wet[c] = lp[c] - hpLp[c];
            }
            const bool ping = p.pingPong && channels == 2;
            if (ping) {
                buf[0][write] = 0.5f * (dry[0] + dry[1]) + f * wet[1];
                buf[1][write] = f * wet[0];
            } else {
                for (int c = 0; c < channels; ++c) buf[c][write] = dry[c] + f * wet[c];
            }
            for (int c = 0; c < channels; ++c) io[c][i] = dry[c] * (1.0f - m) + wet[c] * m;
            if (++write >= size) write = 0;
        }
    }
private:
    // 4-point Hermite read; delay is at least a few samples.
    float read(int c, double delay) const {
        double pos = write - std::max(delay, 3.0);
        if (pos < 0) pos += size;
        const int i1 = static_cast<int>(pos);
        const float t = static_cast<float>(pos - i1);
        auto at = [&](int k) { return buf[c][static_cast<size_t>((k + size) % size)]; };
        const float a = at(i1 - 1), b = at(i1), cc = at(i1 + 1), d = at(i1 + 2);
        const float c1 = 0.5f * (cc - a), c2 = a - 2.5f * b + 2.0f * cc - 0.5f * d,
                    c3 = 0.5f * (d - a) + 1.5f * (b - cc);
        return ((c3 * t + c2) * t + c1) * t + b;
    }
    Params p;
    double sr = 48000.0;
    int size = 0, write = 0;
    std::vector<float> buf[kMaxChannels];
    float lp[kMaxChannels] = {}, hpLp[kMaxChannels] = {}, lpA = 1.0f, hpA = 0.0f;
    Smoothed time, fb, mixS;
};
}
