#pragma once
#include "Common.h"

namespace evofx {
// Transparent feed-forward compressor: stereo-linked peak detector, soft knee,
// attack/release smoothing on the gain reduction in dB.
class Compressor {
public:
    struct Params {
        float thresholdDb = -18.0f, ratio = 3.0f, kneeDb = 6.0f;
        float attackMs = 10.0f, releaseMs = 120.0f, makeupDb = 0.0f, mix = 1.0f;
        float sidechainHpHz = 0.0f;   // 0 = off
    };
    void prepare(double sampleRate) {
        sr = sampleRate;
        makeup.prepare(sr, 20.0); mixS.prepare(sr, 20.0);
        setParams(p); reset();
    }
    void setParams(const Params& np) {
        p = np;
        att = onePole(p.attackMs, sr); rel = onePole(p.releaseMs, sr);
        hpR = p.sidechainHpHz > 0.0f ? std::exp(-2.0 * kPi * p.sidechainHpHz / sr) : 0.0;
        makeup.set(p.makeupDb); mixS.set(std::clamp(p.mix, 0.0f, 1.0f));
    }
    void reset() {
        env = 0.0; meter = 0.0f; makeup.snap(); mixS.snap();
        for (int c = 0; c < kMaxChannels; ++c) hpX[c] = hpY[c] = 0.0;
    }
    // Static curve: gain reduction in dB (>= 0) for a given detector level.
    float reductionFor(float levelDb) const {
        const float slope = 1.0f - 1.0f / std::max(p.ratio, 1.0f);
        const float over = levelDb - p.thresholdDb, k = std::max(p.kneeDb, 0.0f);
        if (2.0f * over <= -k) return 0.0f;
        if (2.0f * over >= k) return slope * over;
        const float t = over + k * 0.5f;
        return slope * t * t / (2.0f * k);
    }
    // key may be null (internal) or an external sidechain with the same channel count.
    void process(float* const* io, int channels, int n, const float* const* key = nullptr) {
        channels = std::min(channels, kMaxChannels);
        float peakGr = 0.0f;
        for (int i = 0; i < n; ++i) {
            float peak = 0.0f;
            for (int c = 0; c < channels; ++c) {
                double x = key ? key[c][i] : io[c][i];
                if (hpR > 0.0) {
                    const double y = hpR * (hpY[c] + x - hpX[c]);
                    hpX[c] = x; hpY[c] = std::fabs(y) < 1e-20 ? 0.0 : y; x = hpY[c];
                }
                peak = std::max(peak, static_cast<float>(std::fabs(x)));
            }
            const double want = reductionFor(gainToDb(peak));
            env = want + (want > env ? att : rel) * (env - want);
            if (env < 1e-9) env = 0.0;
            const float gr = static_cast<float>(env);
            peakGr = std::max(peakGr, gr);
            const float g = dbToGain(static_cast<float>(makeup.next()) - gr);
            const float m = static_cast<float>(mixS.next());
            for (int c = 0; c < channels; ++c) io[c][i] *= 1.0f - m + m * g;
        }
        meter = peakGr;
    }
    float gainReductionDb() const { return meter; }
private:
    Params p;
    double sr = 48000.0, att = 0, rel = 0, hpR = 0, env = 0;
    double hpX[kMaxChannels] = {}, hpY[kMaxChannels] = {};
    float meter = 0.0f;
    Smoothed makeup, mixS;
};
}
