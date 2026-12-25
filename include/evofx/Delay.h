#pragma once
#include "Common.h"
#include <vector>

namespace evofx {
// Digital delay: tempo sync, filtered feedback, ping-pong, width, modulation, ducking.
// prepare() allocates; process() never does. Call setters from the audio thread.
class Delay {
public:
    enum class Division { Whole, Half, Quarter, Eighth, Sixteenth, ThirtySecond, EighthTriplet, SixteenthTriplet };
    static float syncTimeMs(float bpm, Division d) {
        constexpr float beats[] = {4.0f, 2.0f, 1.0f, 0.5f, 0.25f, 0.125f, 1.0f / 3.0f, 1.0f / 6.0f};
        return 60000.0f / std::max(bpm, 20.0f) * beats[static_cast<int>(d)];
    }
    struct Params {
        float timeMs = 350.0f, feedback = 0.35f, mix = 0.25f;
        float lowCutHz = 80.0f, highCutHz = 9000.0f;
        bool pingPong = false;
        bool sync = false;               // true: time follows bpm and division
        float bpm = 120.0f;
        Division division = Division::Quarter;
        float width = 1.0f;              // 0 = mono repeats, 1 = normal, 2 = extra wide
        bool modulation = false;
        float rateHz = 0.5f, depth = 0.3f;   // depth 0..1 = 0..5 ms
        bool ducking = false;            // repeats drop while the input is loud
        float smoothMs = 80.0f;          // glide when the time changes, 0..500
        float inputDb = 0.0f, outputDb = 0.0f;
        bool bypass = false;
    };
    static constexpr float kMaxMs = 4000.0f;

    void prepare(double sampleRate) {
        sr = sampleRate;
        size = static_cast<int>(sr * kMaxMs * 0.001) + 8;
        for (auto& b : buf) b.assign(static_cast<size_t>(size), 0.0f);
        for (auto* s : {&fb, &mixS, &widthS, &depthS, &inS, &outS, &activeS}) s->prepare(sr, 20.0);
        duckAtt = onePole(5.0, sr); duckRel = onePole(250.0, sr);
        setParams(p); reset();
    }
    void setParams(const Params& np) {
        p = np;
        const float ms = p.sync ? syncTimeMs(p.bpm, p.division) : p.timeMs;
        time.prepare(sr, std::clamp(p.smoothMs, 0.0f, 500.0f));
        time.set(std::clamp<double>(ms, 1.0, kMaxMs) * 0.001 * sr);
        fb.set(std::clamp(p.feedback, 0.0f, 2.0f));
        widthS.set(std::clamp(p.width, 0.0f, 2.0f));
        depthS.set(p.modulation ? std::clamp(p.depth, 0.0f, 1.0f) * 0.005 * sr : 0.0);
        lfoStep = 2.0 * kPi * std::clamp(p.rateHz, 0.05f, 5.0f) / sr;
        inS.set(dbToGain(std::clamp(p.inputDb, -24.0f, 24.0f)));
        outS.set(dbToGain(std::clamp(p.outputDb, -24.0f, 24.0f)));
        activeS.set(p.bypass ? 0.0 : 1.0);
        mixS.set(std::clamp(p.mix, 0.0f, 1.0f));
        lpA = 1.0f - static_cast<float>(std::exp(-2.0 * kPi * std::min<double>(p.highCutHz, sr * 0.49) / sr));
        hpA = 1.0f - static_cast<float>(std::exp(-2.0 * kPi * std::max(p.lowCutHz, 1.0f) / sr));
    }
    void reset() {
        for (auto& b : buf) std::fill(b.begin(), b.end(), 0.0f);
        for (int c = 0; c < kMaxChannels; ++c) lp[c] = hpLp[c] = 0.0f;
        write = 0; lfo = 0.0; duckEnv = 0.0;
        for (auto* s : {&time, &fb, &mixS, &widthS, &depthS, &inS, &outS, &activeS}) s->snap();
    }
    void process(float* const* io, int channels, int n) {
        channels = std::min(channels, kMaxChannels);
        for (int i = 0; i < n; ++i) {
            const double d = time.next();
            const float f = static_cast<float>(fb.next()), m = static_cast<float>(mixS.next());
            const double depth = depthS.next();
            const float inG = static_cast<float>(inS.next()), outG = static_cast<float>(outS.next());
            const float active = static_cast<float>(activeS.next()), w = static_cast<float>(widthS.next());
            float wet[kMaxChannels] = {}, dry[kMaxChannels] = {}, raw[kMaxChannels] = {};
            float level = 0.0f;
            for (int c = 0; c < channels; ++c) {
                raw[c] = io[c][i];
                dry[c] = raw[c] * inG;
                level = std::max(level, std::fabs(dry[c]));
                // Right channel LFO is a quarter cycle ahead for stereo movement.
                const float x = read(c, d + depth * std::sin(lfo + c * kPi * 0.5));
                lp[c] = flush(lp[c] + lpA * (x - lp[c]));
                hpLp[c] = flush(hpLp[c] + hpA * (lp[c] - hpLp[c]));
                wet[c] = lp[c] - hpLp[c];
            }
            const bool ping = p.pingPong && channels == 2;
            if (ping) {
                buf[0][write] = limit(0.5f * (dry[0] + dry[1]) + f * wet[1]);
                buf[1][write] = limit(f * wet[0]);
            } else {
                for (int c = 0; c < channels; ++c) buf[c][write] = limit(dry[c] + f * wet[c]);
            }
            lfo += lfoStep; if (lfo > 2.0 * kPi) lfo -= 2.0 * kPi;
            duckEnv = level + (level > duckEnv ? duckAtt : duckRel) * (duckEnv - level);
            if (duckEnv < 1.0e-9) duckEnv = 0.0;
            const float duck = p.ducking ? 1.0f / (1.0f + 8.0f * static_cast<float>(duckEnv)) : 1.0f;
            if (channels == 2) {
                const float mid = 0.5f * (wet[0] + wet[1]), side = 0.5f * (wet[0] - wet[1]) * w;
                wet[0] = mid + side; wet[1] = mid - side;
            }
            for (int c = 0; c < channels; ++c) {
                const float y = (dry[c] * (1.0f - m) + wet[c] * duck * m) * outG;
                io[c][i] = raw[c] + active * (y - raw[c]);
            }
            if (++write >= size) write = 0;
        }
    }
private:
    // Clean below 0 dBFS, soft limit up to +6 dB so feedback above 100% stays bounded.
    static float limit(float x) {
        const float a = std::fabs(x);
        return a <= 1.0f ? x : std::copysign(1.0f + std::tanh(a - 1.0f), x);
    }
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
    Smoothed time, fb, mixS, widthS, depthS, inS, outS, activeS;
    double lfo = 0.0, lfoStep = 0.0, duckEnv = 0.0, duckAtt = 0.0, duckRel = 0.0;
};
}
