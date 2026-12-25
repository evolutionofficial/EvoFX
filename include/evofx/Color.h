#pragma once
#include "Dsp.h"
#include "Effect.h"

namespace evofx {

// Shared engine for saturation style effects: 4x oversampled shaper, DC blocker,
// tone filters, dry path delayed to stay in phase.
class Shaped : public Effect {
public:
    using Effect::Effect;
    int latency() const override { return Oversampler::kLatency; }
    void reset() override {
        for (int c = 0; c < 2; ++c) { os[c].reset(); dry[c].prepare(Oversampler::kLatency + 1); dcX[c] = dcY[c] = 0; }
        pre.reset(); post.reset(); lo.reset(); hi.reset();
    }
protected:
    struct Setup { float drive = 1, output = 1, mix = 1, tilt = 0, lowCut = 0, highCut = 20000; int bits = 0; };
    virtual float shape(float x) const = 0;
    virtual Setup setup() const = 0;
    void onChange() override {
        cfg = setup();
        pre.set(Biquad::T::HighShelf, sr, 2000, 0.7, cfg.tilt);
        post.set(Biquad::T::HighShelf, sr, 6000, 0.7, cfg.tilt * 0.5);
        lo.set(Biquad::T::HP, sr, std::max(cfg.lowCut, 10.0f)); hi.set(Biquad::T::LP, sr, cfg.highCut);
    }
    void run(float* const* io, int ch, int n) override {
        const double dc = std::exp(-2.0 * kPi * 5.0 / sr);
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < ch; ++c) {
                const float raw = io[c][i];
                dry[c].push(raw);
                float x = cfg.tilt != 0 ? pre.tick(raw, c) : raw;
                float y = os[c].process(x * cfg.drive, [this](float u) { return shape(u); });
                if (cfg.bits > 0) { const float q = static_cast<float>(1 << (cfg.bits - 1)); y = std::round(y * q) / q; }
                const double hp = y - dcX[c] + dc * dcY[c];
                dcX[c] = y; dcY[c] = std::fabs(hp) < 1e-20 ? 0 : hp; y = static_cast<float>(hp);
                if (cfg.tilt != 0) y = post.tick(y, c);
                if (cfg.lowCut > 0) y = lo.tick(y, c);
                if (cfg.highCut < 20000) y = hi.tick(y, c);
                io[c][i] = dry[c].at(Oversampler::kLatency + 1) * (1 - cfg.mix) + y * cfg.output * cfg.mix;
            }
    }
    Setup cfg;
private:
    Oversampler os[2]; Line dry[2]; Biquad pre, post, lo, hi;
    double dcX[2] = {}, dcY[2] = {};
};

class Saturator : public Shaped {
public:
    Saturator() : Shaped({{"drive", "Drive", 0, 36, 9, "dB"}, {"mode", "Mode", 0, 3, 0, "", "Tube|Tape|Transformer|Diode"},
        {"tone", "Tone", -100, 100, 0, "%"}, {"lowcut", "Low Cut", 0, 500, 0, "Hz"},
        {"highcut", "High Cut", 1000, 20000, 20000, "Hz"}, {"output", "Output", -24, 24, 0, "dB"},
        {"mix", "Mix", 0, 100, 100, "%"}}) {}
protected:
    Setup setup() const override {
        Setup s; s.drive = dbToGain(v[0]);
        // Keeps the loudness roughly steady while driving.
        s.output = dbToGain(v[5]) / std::sqrt(s.drive);
        s.tilt = v[2] * 0.06f; s.lowCut = v[3]; s.highCut = v[4]; s.mix = v[6] * 0.01f;
        return s;
    }
    float shape(float x) const override {
        switch (choice(1)) {
            case 0: return std::tanh(x + 0.15f * x * x);
            case 1: return x / std::sqrt(1 + x * x);
            case 2: return std::sin(std::clamp(x, -1.5707963f, 1.5707963f));
            default: return x >= 0 ? 1 - std::exp(-x) : -0.8f * (1 - std::exp(1.25f * x));
        }
    }
};

class Distortion : public Shaped {
public:
    Distortion() : Shaped({{"drive", "Drive", 0, 100, 50, "%"}, {"type", "Type", 0, 5, 0, "", "Tube|Tape|Analog|Clip|Fuzz|Bit"},
        {"tone", "Tone", -100, 100, 0, "%"}, {"lowcut", "Pre Low Cut", 0, 1000, 0, "Hz"},
        {"highcut", "Post High Cut", 1000, 20000, 12000, "Hz"}, {"output", "Output", -24, 24, 0, "dB"},
        {"mix", "Mix", 0, 100, 100, "%"}}) {}
protected:
    Setup setup() const override {
        Setup s; const int t = choice(1);
        s.drive = t == 5 ? 1.0f : dbToGain(v[0] * 0.42f);
        s.bits = t == 5 ? static_cast<int>(16 - v[0] * 0.13f) : 0;
        s.output = dbToGain(v[5]) * (t == 5 ? 1.0f : 0.6f);
        s.tilt = v[2] * 0.09f; s.lowCut = v[3]; s.highCut = v[4]; s.mix = v[6] * 0.01f;
        return s;
    }
    float shape(float x) const override {
        switch (choice(1)) {
            case 0: return std::tanh(x + 0.3f * x * x);
            case 1: return x / std::sqrt(1 + x * x);
            case 2: return std::atan(x) * 0.6366f;
            case 3: return std::clamp(x, -1.0f, 1.0f);
            case 4: return std::clamp(std::copysign(1 - std::exp(-std::fabs(x * 3)), x) + 0.2f * std::fabs(std::tanh(x)), -1.0f, 1.0f);
            default: return std::clamp(x, -1.0f, 1.0f);
        }
    }
};

class WaveShaper : public Shaped {
public:
    WaveShaper() : Shaped({{"drive", "Drive", 0, 36, 6, "dB"}, {"curve", "Curve", 0, 4, 0, "", "Soft|Hard|Sine Fold|Fold Back|Harmonic"},
        {"symmetry", "Symmetry", -100, 100, 0, "%"}, {"output", "Output", -24, 24, 0, "dB"}, {"mix", "Mix", 0, 100, 100, "%"}}) {}
protected:
    Setup setup() const override { Setup s; s.drive = dbToGain(v[0]); s.output = dbToGain(v[3]); s.mix = v[4] * 0.01f; return s; }
    float shape(float x) const override {
        x += v[2] * 0.005f;
        switch (choice(1)) {
            case 0: return std::tanh(x);
            case 1: return std::clamp(x, -1.0f, 1.0f);
            case 2: return std::sin(x * 1.5707963f);
            case 3: { const float t = std::fmod(std::fabs(x + 1), 4.0f); return std::fabs(t - 2) * -1 + 1; }
            default: { const float c = std::clamp(x, -1.0f, 1.0f); return 0.7f * c + 0.2f * (2 * c * c - 1) + 0.1f * (4 * c * c * c - 3 * c) + 0.2f; }
        }
    }
};

// Cleans the low mids, lifts presence and adds gentle upper harmonics.
class Clarity : public Effect {
public:
    Clarity() : Effect({{"amount", "Clarity", 0, 100, 40, "%"}, {"mud", "Mud Cut", 0, 100, 40, "%"},
        {"freq", "Presence", 1500, 8000, 3500, "Hz"}, {"output", "Output", -24, 24, 0, "dB"}}) {}
    void reset() override { mud.reset(); pres.reset(); side.reset(); }
protected:
    void onChange() override {
        mud.set(Biquad::T::Peak, sr, 320, 0.9, -v[1] * 0.06);
        pres.set(Biquad::T::Peak, sr, v[2], 0.7, v[0] * 0.05);
        side.set(Biquad::T::HP, sr, v[2]);
    }
    void run(float* const* io, int ch, int n) override {
        const float a = v[0] * 0.0015f, out = dbToGain(v[3]);
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < ch; ++c) {
                const float y = pres.tick(mud.tick(io[c][i], c), c);
                const float h = std::tanh(side.tick(y, c) * 3);
                io[c][i] = (y + a * h) * out;
            }
    }
private:
    Biquad mud, pres, side;
};

// Adds an octave below the bass, and an air shelf on top.
class LowAir : public Effect {
public:
    LowAir() : Effect({{"sub", "Sub", 0, 100, 30, "%"}, {"range", "Sub Range", 40, 160, 100, "Hz"},
        {"air", "Air", 0, 12, 3, "dB"}, {"airfreq", "Air Freq", 6000, 18000, 12000, "Hz"},
        {"output", "Output", -24, 24, 0, "dB"}}) {}
    void reset() override { lp1.reset(); lp2.reset(); smooth.reset(); shelf.reset(); env = 0; flip = 1; wasNeg = false; }
protected:
    void onChange() override {
        lp1.set(Biquad::T::LP, sr, v[1]); lp2.set(Biquad::T::LP, sr, v[1]); smooth.set(Biquad::T::LP, sr, v[1] * 0.9);
        shelf.set(Biquad::T::HighShelf, sr, v[3], 0.7, v[2]); rel = onePole(40, sr);
    }
    void run(float* const* io, int ch, int n) override {
        const float amt = v[0] * 0.01f, out = dbToGain(v[4]);
        for (int i = 0; i < n; ++i) {
            float mono = 0;
            for (int c = 0; c < ch; ++c) mono += io[c][i] / ch;
            const float low = lp2.tick(lp1.tick(mono, 0), 0);
            if (low < -1e-4f) wasNeg = true;
            else if (low > 1e-4f && wasNeg) { wasNeg = false; flip = -flip; }
            env = std::max<double>(std::fabs(low), env * rel);
            const float sub = smooth.tick(static_cast<float>(flip * env), 0) * amt;
            for (int c = 0; c < ch; ++c) io[c][i] = (shelf.tick(io[c][i], c) + sub) * out;
        }
    }
private:
    Biquad lp1, lp2, smooth, shelf;
    double env = 0, rel = 0; int flip = 1; bool wasNeg = false;
};

class Vinyl : public Effect {
public:
    Vinyl() : Effect({{"wow", "Wow", 0, 100, 25, "%"}, {"flutter", "Flutter", 0, 100, 15, "%"},
        {"crackle", "Crackle", 0, 100, 25, "%"}, {"hiss", "Hiss", 0, 100, 15, "%"}, {"wear", "Wear", 0, 100, 30, "%"},
        {"mix", "Mix", 0, 100, 100, "%"}}) {}
    int latency() const override { return base; }
    void reset() override {
        for (int c = 0; c < 2; ++c) { line[c].prepare(base * 2 + 8); dry[c].prepare(base + 1); }
        hp.reset(); lp.reset(); click.reset(); p1 = p2 = 0; pop = 0; rng = Noise();
    }
protected:
    void onPrepare() override { base = static_cast<int>(sr * 0.008); }
    void onChange() override {
        hp.set(Biquad::T::HP, sr, 20 + v[4] * 1.3); lp.set(Biquad::T::LP, sr, 19000 - v[4] * 130);
        click.set(Biquad::T::LP, sr, 5000);
    }
    void run(float* const* io, int ch, int n) override {
        const double wow = v[0] * 0.01 * 0.004 * sr, flut = v[1] * 0.01 * 0.00025 * sr;
        const float cr = v[2] * 0.01f, hs = v[3] * 0.00004f, drive = 1 + v[4] * 0.01f, m = v[5] * 0.01f;
        for (int i = 0; i < n; ++i) {
            const double d = base + wow * std::sin(p1) + flut * std::sin(p2);
            p1 += 2 * kPi * 0.555 / sr; p2 += 2 * kPi * 7.3 / sr;
            if (p1 > 2 * kPi) p1 -= 2 * kPi;
            if (p2 > 2 * kPi) p2 -= 2 * kPi;
            if ((rng.next() + 1) * 0.5f < cr * 12.0f / static_cast<float>(sr)) pop = rng.next() * 0.25f * cr;
            const float noise = click.tick(pop, 0) + rng.next() * hs;
            pop *= 0.85f;
            for (int c = 0; c < ch; ++c) {
                line[c].push(io[c][i]); dry[c].push(io[c][i]);
                float y = line[c].frac(d + 1);
                y = lp.tick(hp.tick(std::tanh(y * drive) / drive, c), c) + noise;
                io[c][i] = dry[c].at(base + 1) * (1 - m) + y * m;
            }
        }
    }
private:
    int base = 384; Line line[2], dry[2]; Biquad hp, lp, click;
    double p1 = 0, p2 = 0; float pop = 0; Noise rng;
};
}
