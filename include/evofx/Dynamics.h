#pragma once
#include "Dsp.h"
#include "Effect.h"

namespace evofx {

// FET style (1176 family behaviour). Feedback detector solved without a sample delay.
class FetCompressor : public Effect {
public:
    FetCompressor() : Effect({{"input", "Input", -12, 36, 12, "dB"}, {"output", "Output", -24, 24, 0, "dB"},
        {"attack", "Attack", 1, 7, 4}, {"release", "Release", 1, 7, 4},
        {"ratio", "Ratio", 0, 4, 0, "", "4:1|8:1|12:1|20:1|All"}, {"mix", "Mix", 0, 100, 100, "%"},
        {"schp", "SC HPF", 0, 500, 0, "Hz"}}) {}
    void reset() override { env = 0; hp.reset(); }
protected:
    void onChange() override {
        // 7 is the fastest setting, as on the classic unit.
        att = onePole(0.8 * std::pow(0.02 / 0.8, (v[2] - 1) / 6.0), sr);
        rel = onePole(1100.0 * std::pow(50.0 / 1100.0, (v[3] - 1) / 6.0), sr);
        const double ratios[] = {4, 8, 12, 20, 20};
        slope = ratios[choice(4)] - 1.0;
        if (v[6] > 0) hp.set(Biquad::T::HP, sr, v[6]);
    }
    void run(float* const* io, int ch, int n) override {
        const bool all = choice(4) == 4;
        const float in = dbToGain(v[0]), out = dbToGain(v[1]), m = v[5] * 0.01f;
        const double thr = all ? -24.0 : -18.0 + choice(4) * 1.5;
        const float bias = all ? 0.18f : 0.04f;
        float peakGr = 0;
        for (int i = 0; i < n; ++i) {
            float x[2] = {}, key = 0;
            for (int c = 0; c < ch; ++c) {
                x[c] = io[c][i] * in;
                key = std::max(key, std::fabs(v[6] > 0 ? hp.tick(x[c], c) : x[c]));
            }
            const double level = gainToDb(key);
            const double a = slope * std::max(0.0, level - env - thr) > env ? att : rel;
            double next = a * env + (1 - a) * slope * (level - thr);
            next /= 1 + (1 - a) * slope;
            env = level - next > thr ? next : a * env;
            if (env < 1e-9) env = 0;
            peakGr = std::max(peakGr, static_cast<float>(env));
            const float g = dbToGain(static_cast<float>(-env));
            for (int c = 0; c < ch; ++c) {
                float y = x[c] * g;
                y = std::tanh(y + bias * y * y) - 0.0f;   // FET and output stage colour
                io[c][i] = io[c][i] * (1 - m) + y * out * m;
            }
        }
        reductionDb = peakGr;
    }
private:
    double att = 0, rel = 0, slope = 3, env = 0;
    Biquad hp;
};

// Optical leveller with two-stage, programme dependent release.
// voice 0 = tube (2A family), 1 = solid state (3A family).
class OptoCompressor : public Effect {
public:
    explicit OptoCompressor(int voiceIn) : Effect({{"gain", "Gain", 0, 40, 0, "dB"},
        {"reduction", "Peak Reduction", 0, 100, 40}, {"mode", "Mode", 0, 1, 0, "", "Compress|Limit"},
        {"mix", "Mix", 0, 100, 100, "%"}, {"schp", "SC HPF", 0, 500, 0, "Hz"}}), voice(voiceIn) {}
    void reset() override { fast = slow = 0; hp.reset(); }
protected:
    void onChange() override {
        att = onePole(voice ? 4.0 : 10.0, sr); rel = onePole(voice ? 45.0 : 60.0, sr);
        slowAtt = onePole(300.0, sr); slowRel = onePole(voice ? 1500.0 : 2500.0, sr);
        if (v[4] > 0) hp.set(Biquad::T::HP, sr, v[4]);
    }
    void run(float* const* io, int ch, int n) override {
        const double thr = -v[1] * 0.45, slope = choice(2) ? 9.0 : 2.2;
        const float makeup = dbToGain(v[0]), m = v[3] * 0.01f;
        float peakGr = 0;
        for (int i = 0; i < n; ++i) {
            float key = 0;
            for (int c = 0; c < ch; ++c) key = std::max(key, std::fabs(v[4] > 0 ? hp.tick(io[c][i], c) : io[c][i]));
            const double level = gainToDb(key);
            const double a = slope * std::max(0.0, level - fast - thr) > fast ? att : rel;
            const double next = (a * fast + (1 - a) * slope * (level - thr)) / (1 + (1 - a) * slope);
            fast = level - next > thr ? next : a * fast;
            if (fast < 1e-9) fast = 0;
            const double target = 0.7 * fast;
            slow = target + (target > slow ? slowAtt : slowRel) * (slow - target);
            const float gr = static_cast<float>(std::max(fast, slow));
            peakGr = std::max(peakGr, gr);
            const float g = dbToGain(-gr);
            for (int c = 0; c < ch; ++c) {
                float y = io[c][i] * g * makeup;
                y = voice ? std::tanh(y * 0.8f) / 0.8f : std::tanh(y + 0.08f * y * y);
                io[c][i] = io[c][i] * (1 - m) + y * m;
            }
        }
        reductionDb = peakGr;
    }
private:
    int voice;
    double att = 0, rel = 0, slowAtt = 0, slowRel = 0, fast = 0, slow = 0;
    Biquad hp;
};

class VcaCompressor : public Effect {
public:
    VcaCompressor() : Effect({{"threshold", "Threshold", -40, 10, -18, "dB"}, {"ratio", "Ratio", 1.5f, 40, 4},
        {"attack", "Attack", 0.1f, 30, 10, "ms"}, {"release", "Release", 50, 2500, 200, "ms"},
        {"knee", "Knee", 0, 1, 1, "", "Hard|Soft"}, {"detector", "Detector", 0, 1, 1, "", "Peak|RMS"},
        {"hpf", "SC HPF", 0, 500, 80, "Hz"}, {"lpf", "SC LPF", 1000, 20000, 20000, "Hz"},
        {"input", "Input", -24, 24, 0, "dB"}, {"output", "Output", -24, 24, 0, "dB"}, {"mix", "Mix", 0, 100, 100, "%"}}) {}
    void reset() override { env = 0; rms = 0; hp.reset(); lp.reset(); }
protected:
    void onChange() override {
        att = onePole(v[2], sr); rel = onePole(v[3], sr); avg = onePole(8.0, sr);
        hp.set(Biquad::T::HP, sr, std::max(v[6], 10.0f)); lp.set(Biquad::T::LP, sr, v[7]);
    }
    void run(float* const* io, int ch, int n) override {
        const float in = dbToGain(v[8]), out = dbToGain(v[9]), m = v[10] * 0.01f;
        const float k = choice(4) ? 10.0f : 0.0f, slope = 1 - 1 / v[1];
        float peakGr = 0;
        for (int i = 0; i < n; ++i) {
            float key = 0;
            for (int c = 0; c < ch; ++c) {
                float s = io[c][i] * in;
                if (v[6] > 0) s = hp.tick(s, c);
                if (v[7] < 20000) s = lp.tick(s, c);
                key = std::max(key, std::fabs(s));
            }
            rms = key * key + avg * (rms - key * key);
            const float level = gainToDb(choice(5) ? std::sqrt(static_cast<float>(rms)) * 1.41421356f : key);
            const float over = level - v[0];
            float want = 0;
            if (2 * over >= k) want = slope * over;
            else if (2 * over > -k) want = slope * (over + k / 2) * (over + k / 2) / (2 * k);
            env = want + (want > env ? att : rel) * (env - want);
            if (env < 1e-9) env = 0;
            peakGr = std::max(peakGr, static_cast<float>(env));
            const float g = dbToGain(static_cast<float>(-env)) * in * out;
            for (int c = 0; c < ch; ++c) io[c][i] *= 1 - m + m * g;
        }
        reductionDb = peakGr;
    }
private:
    double att = 0, rel = 0, avg = 0, env = 0, rms = 0;
    Biquad hp, lp;
};

class Gate : public Effect {
public:
    Gate() : Effect({{"threshold", "Threshold", -80, 0, -45, "dB"}, {"range", "Range", 0, 80, 60, "dB"},
        {"attack", "Attack", 0.05f, 50, 1, "ms"}, {"hold", "Hold", 0, 500, 60, "ms"},
        {"release", "Release", 5, 1000, 150, "ms"}}) {}
    void reset() override { gain = 0; det = 0; held = 0; open = false; }
protected:
    void onChange() override { att = onePole(v[2], sr); rel = onePole(v[4], sr); detRel = onePole(10, sr); }
    void run(float* const* io, int ch, int n) override {
        const float hi = dbToGain(v[0]), lo = dbToGain(v[0] - 4), floor = dbToGain(-v[1]);
        const int hold = static_cast<int>(v[3] * 0.001 * sr);
        for (int i = 0; i < n; ++i) {
            float key = 0;
            for (int c = 0; c < ch; ++c) key = std::max(key, std::fabs(io[c][i]));
            det = key > det ? key : key + detRel * (det - key);
            if (det >= hi) { open = true; held = hold; }
            else if (det < lo) { if (held > 0) --held; else open = false; }
            const double want = open ? 1.0 : floor;
            gain = want + (want > gain ? att : rel) * (gain - want);
            for (int c = 0; c < ch; ++c) io[c][i] *= static_cast<float>(gain);
        }
        reductionDb = -gainToDb(static_cast<float>(gain));
    }
private:
    double att = 0, rel = 0, detRel = 0, gain = 0, det = 0;
    int held = 0; bool open = false;
};

class DeEsser : public Effect {
public:
    DeEsser() : Effect({{"freq", "Frequency", 2000, 12000, 6000, "Hz"}, {"threshold", "Threshold", -60, 0, -30, "dB"},
        {"range", "Range", 0, 24, 8, "dB"}, {"listen", "Listen", 0, 1, 0, "", "Off|On"}}) {}
    void reset() override { lp.reset(); env = 0; }
protected:
    void onChange() override { lp.set(Biquad::T::LP, sr, v[0]); att = onePole(1, sr); rel = onePole(60, sr); }
    void run(float* const* io, int ch, int n) override {
        float peakGr = 0;
        for (int i = 0; i < n; ++i) {
            float low[2] = {}, high[2] = {}, key = 0;
            for (int c = 0; c < ch; ++c) {
                low[c] = lp.tick(io[c][i], c); high[c] = io[c][i] - low[c];
                key = std::max(key, std::fabs(high[c]));
            }
            const double want = std::clamp(static_cast<double>(gainToDb(key) - v[1]), 0.0, static_cast<double>(v[2]));
            env = want + (want > env ? att : rel) * (env - want);
            peakGr = std::max(peakGr, static_cast<float>(env));
            const float g = dbToGain(static_cast<float>(-env));
            for (int c = 0; c < ch; ++c) io[c][i] = on(3) ? high[c] : low[c] + high[c] * g;
        }
        reductionDb = peakGr;
    }
private:
    Biquad lp; double att = 0, rel = 0, env = 0;
};

// Four bands, Linkwitz-Riley 24 dB/oct with phase compensation, flat when idle.
class Multiband : public Effect {
public:
    Multiband() : Effect(make()) {}
    void reset() override {
        for (auto* f : all()) f->reset();
        for (auto& e : env) e = 0;
    }
protected:
    void onChange() override {
        const double f1 = v[0], f2 = std::max<double>(v[1], f1 * 1.2), f3 = std::max<double>(v[2], f2 * 1.2);
        for (int k = 0; k < 2; ++k) {
            midLp[k].set(Biquad::T::LP, sr, f2); midHp[k].set(Biquad::T::HP, sr, f2);
            loLp[k].set(Biquad::T::LP, sr, f1); loHp[k].set(Biquad::T::HP, sr, f1);
            hiLp[k].set(Biquad::T::LP, sr, f3); hiHp[k].set(Biquad::T::HP, sr, f3);
        }
        apLow.set(Biquad::T::AP, sr, f3); apHigh.set(Biquad::T::AP, sr, f1);
        for (int b = 0; b < 4; ++b) { att[b] = onePole(v[5 + b * 5], sr); rel[b] = onePole(v[6 + b * 5], sr); }
    }
    void run(float* const* io, int ch, int n) override {
        const float m = v[23] * 0.01f;
        float peakGr = 0;
        for (int i = 0; i < n; ++i) {
            float band[4][2] = {}, dry[2] = {};
            for (int c = 0; c < ch; ++c) {
                const float x = io[c][i];
                float lo = midLp[1].tick(midLp[0].tick(x, c), c), hi = midHp[1].tick(midHp[0].tick(x, c), c);
                lo = apLow.tick(lo, c); hi = apHigh.tick(hi, c);
                band[0][c] = loLp[1].tick(loLp[0].tick(lo, c), c); band[1][c] = loHp[1].tick(loHp[0].tick(lo, c), c);
                band[2][c] = hiLp[1].tick(hiLp[0].tick(hi, c), c); band[3][c] = hiHp[1].tick(hiHp[0].tick(hi, c), c);
                for (int b = 0; b < 4; ++b) dry[c] += band[b][c];
            }
            float out[2] = {};
            for (int b = 0; b < 4; ++b) {
                const int p = 3 + b * 5;   // threshold, ratio, attack, release, gain
                float key = 0;
                for (int c = 0; c < ch; ++c) key = std::max(key, std::fabs(band[b][c]));
                const double want = std::max(0.0f, gainToDb(key) - v[p]) * (1 - 1 / v[p + 1]);
                env[b] = want + (want > env[b] ? att[b] : rel[b]) * (env[b] - want);
                if (env[b] < 1e-9) env[b] = 0;
                peakGr = std::max(peakGr, static_cast<float>(env[b]));
                const float g = dbToGain(v[p + 4] - static_cast<float>(env[b]));
                for (int c = 0; c < ch; ++c) out[c] += band[b][c] * g;
            }
            for (int c = 0; c < ch; ++c) io[c][i] = dry[c] * (1 - m) + out[c] * m;
        }
        reductionDb = peakGr;
    }
private:
    static std::vector<Param> make() {
        std::vector<Param> p = {{"x1", "Low / Low-Mid", 40, 500, 150, "Hz"}, {"x2", "Low-Mid / High-Mid", 300, 4000, 1000, "Hz"},
                                {"x3", "High-Mid / High", 2000, 16000, 5000, "Hz"}};
        static const char* id[] = {"t1","r1","a1","l1","g1","t2","r2","a2","l2","g2","t3","r3","a3","l3","g3","t4","r4","a4","l4","g4"};
        static const char* nm[] = {"Low Thresh","Low Ratio","Low Attack","Low Release","Low Gain",
            "LowMid Thresh","LowMid Ratio","LowMid Attack","LowMid Release","LowMid Gain",
            "HighMid Thresh","HighMid Ratio","HighMid Attack","HighMid Release","HighMid Gain",
            "High Thresh","High Ratio","High Attack","High Release","High Gain"};
        for (int b = 0; b < 4; ++b) {
            const int o = b * 5;
            p.push_back({id[o], nm[o], -60, 0, -20, "dB"}); p.push_back({id[o+1], nm[o+1], 1, 20, 2});
            p.push_back({id[o+2], nm[o+2], 0.1f, 100, 15.0f - b * 3, "ms"}); p.push_back({id[o+3], nm[o+3], 10, 1000, 150.0f - b * 25, "ms"});
            p.push_back({id[o+4], nm[o+4], -18, 18, 0, "dB"});
        }
        p.push_back({"mix", "Mix", 0, 100, 100, "%"});
        return p;
    }
    std::vector<Biquad*> all() {
        return {&midLp[0], &midLp[1], &midHp[0], &midHp[1], &loLp[0], &loLp[1], &loHp[0], &loHp[1],
                &hiLp[0], &hiLp[1], &hiHp[0], &hiHp[1], &apLow, &apHigh};
    }
    Biquad midLp[2], midHp[2], loLp[2], loHp[2], hiLp[2], hiHp[2], apLow, apHigh;
    double att[4] = {}, rel[4] = {}, env[4] = {};
};

// Lookahead limiter / clipper. The sample peak never exceeds the ceiling.
class Limiter : public Effect {
public:
    Limiter() : Effect({{"input", "Input", 0, 24, 0, "dB"}, {"ceiling", "Ceiling", -12, 0, -1, "dB"},
        {"release", "Release", 1, 1000, 100, "ms"}, {"mode", "Mode", 0, 1, 0, "", "Limiter|Clipper"}}) {}
    int latency() const override { return look - 1; }
    void reset() override {
        for (auto& d : delay) d.prepare(look);
        need.prepare(look); held.prepare(look);
        for (int i = 0; i < look; ++i) { need.push(1); held.push(1); }
        sum = look; g = 1;
    }
protected:
    void onPrepare() override { look = std::max(2, static_cast<int>(sr * 0.0015)); }
    void onChange() override { rel = onePole(v[2], sr); }
    void run(float* const* io, int ch, int n) override {
        const float in = dbToGain(v[0]), ceil = dbToGain(v[1]);
        const bool clip = choice(3) == 1;
        float low = 1;
        for (int i = 0; i < n; ++i) {
            float peak = 0;
            for (int c = 0; c < ch; ++c) { const float x = io[c][i] * in; delay[c].push(x); peak = std::max(peak, std::fabs(x)); }
            need.push(clip || peak <= ceil ? 1.0f : ceil / peak);
            float m = 1;
            for (int k = 1; k <= look; ++k) m = std::min(m, need.at(k));
            g = m < g ? m : m + rel * (g - m);
            const float leaving = held.at(look);
            held.push(static_cast<float>(g));
            sum += static_cast<double>(held.at(1)) - leaving;
            const float gain = static_cast<float>(sum / look);
            low = std::min(low, gain);
            for (int c = 0; c < ch; ++c) io[c][i] = std::clamp(delay[c].at(look) * gain, -ceil, ceil);
        }
        reductionDb = -gainToDb(low);
    }
private:
    int look = 72;
    Line delay[2], need, held;
    double rel = 0, g = 1, sum = 0;
};

class TransientShaper : public Effect {
public:
    TransientShaper() : Effect({{"attack", "Attack", -100, 100, 0, "%"}, {"sustain", "Sustain", -100, 100, 0, "%"},
        {"output", "Output", -24, 24, 0, "dB"}}) {}
    void reset() override { fa = sa = fr = sl = 0; g = 0; }
protected:
    void onChange() override {
        cFa = onePole(1, sr); cSa = onePole(25, sr); cR = onePole(80, sr); cSl = onePole(600, sr); cG = onePole(2, sr);
    }
    void run(float* const* io, int ch, int n) override {
        const float out = dbToGain(v[2]);
        for (int i = 0; i < n; ++i) {
            float key = 0;
            for (int c = 0; c < ch; ++c) key = std::max(key, std::fabs(io[c][i]));
            auto follow = [key](double& e, double a, double r) { e = key + (key > e ? a : r) * (e - key); };
            follow(fa, cFa, cR); follow(sa, cSa, cR);   // differ only while attacking
            follow(fr, cFa, cR); follow(sl, cFa, cSl);  // differ only while decaying
            const float attDb = std::max(0.0f, gainToDb(static_cast<float>(fa)) - gainToDb(static_cast<float>(sa)));
            const float susDb = std::max(0.0f, gainToDb(static_cast<float>(sl)) - gainToDb(static_cast<float>(fr)));
            const double want = key < 1e-4f && sl < 1e-4 ? 0.0
                : std::clamp(v[0] * 0.01f * std::min(attDb, 18.0f) + v[1] * 0.01f * std::min(susDb, 18.0f), -18.0f, 18.0f);
            g = want + cG * (g - want);
            const float gain = dbToGain(static_cast<float>(g)) * out;
            for (int c = 0; c < ch; ++c) io[c][i] *= gain;
        }
    }
private:
    double fa = 0, sa = 0, fr = 0, sl = 0, g = 0, cFa = 0, cSa = 0, cR = 0, cSl = 0, cG = 0;
};
}
