#pragma once
#include "Dsp.h"
#include "Effect.h"

namespace evofx {

// Eight line feedback delay network with input diffusion and early reflections.
class Reverb : public Effect {
public:
    Reverb() : Effect({{"algo", "Algorithm", 0, 2, 1, "", "Room|Hall|Plate"}, {"predelay", "Pre-Delay", 0, 200, 20, "ms"},
        {"size", "Size", 20, 200, 100, "%"}, {"decay", "Decay", 0.3f, 20, 2.5f, "s"},
        {"damping", "Damping", 1000, 20000, 7000, "Hz"}, {"diffusion", "Diffusion", 0, 100, 70, "%"},
        {"early", "Early / Late", 0, 100, 70, "%"}, {"mod", "Modulation", 0, 100, 30, "%"},
        {"locut", "Lo Cut", 20, 1000, 120, "Hz"}, {"hicut", "Hi Cut", 1000, 20000, 12000, "Hz"},
        {"width", "Width", 0, 100, 100, "%"}, {"mix", "Mix", 0, 100, 25, "%"}}) {}
    void reset() override {
        for (auto& l : line) l.prepare(static_cast<int>(sr * 0.25));
        for (auto& a : ap) a.prepare(static_cast<int>(sr * 0.05));
        pre.prepare(static_cast<int>(sr * 0.21)); early.prepare(static_cast<int>(sr * 0.2));
        for (auto& s : damp) s = 0;
        lo.reset(); hi.reset(); phase = 0;
    }
protected:
    void onChange() override {
        static const double ms[3][8] = {{11.3, 13.7, 17.1, 19.9, 23.3, 27.1, 29.9, 33.7},
                                        {31.7, 37.1, 43.3, 49.7, 56.9, 63.1, 71.3, 79.9},
                                        {17.9, 21.1, 24.7, 29.3, 33.1, 38.9, 43.7, 47.9}};
        for (int k = 0; k < 8; ++k) {
            len[k] = ms[choice(0)][k] * 0.001 * sr * v[2] * 0.01;
            gain[k] = static_cast<float>(std::pow(10.0, -3.0 * len[k] / (v[3] * sr)));
        }
        lpA = static_cast<float>(1 - std::exp(-2 * kPi * std::min<double>(v[4], sr * 0.45) / sr));
        lo.set(Biquad::T::HP, sr, v[8]); hi.set(Biquad::T::LP, sr, v[9]);
    }
    void run(float* const* io, int ch, int n) override {
        static const double apMs[4] = {4.7, 3.6, 12.7, 9.3}, erMs[6] = {7, 11.5, 17, 23.5, 31, 41};
        const float diff = v[5] * 0.007f, lateMix = v[6] * 0.01f, m = v[11] * 0.01f, w = v[10] * 0.01f;
        const double mod = v[7] * 0.01 * 0.0004 * sr;
        for (int i = 0; i < n; ++i) {
            float mono = 0;
            for (int c = 0; c < ch; ++c) mono += io[c][i] / ch;
            pre.push(mono);
            float x = pre.at(static_cast<int>(v[1] * 0.001 * sr) + 1);
            x = hi.tick(lo.tick(x, 0), 0);
            early.push(x);
            float er[2] = {};
            for (int k = 0; k < 6; ++k)
                er[k & 1] += early.at(static_cast<int>(erMs[k] * 0.001 * sr * v[2] * 0.01) + 1) * (0.5f - 0.06f * k);
            for (int k = 0; k < 4; ++k) {
                const float d = ap[k].at(static_cast<int>(apMs[k] * 0.001 * sr));
                const float in = x - diff * d;
                ap[k].push(in);
                x = d + diff * in;
            }
            float s[8], sum = 0;
            for (int k = 0; k < 8; ++k) {
                const double wob = k < 2 ? mod * (1 + std::sin(phase + k * kPi)) : 0.0;
                const float raw = line[k].frac(len[k] + wob);
                damp[k] = flush(damp[k] + lpA * (raw - damp[k]));
                s[k] = damp[k] * gain[k];
                sum += s[k];
            }
            for (int k = 0; k < 8; ++k) line[k].push(x * 0.5f + s[k] - 0.25f * sum);   // Householder mix
            phase += 2 * kPi * 0.7 / sr; if (phase > 2 * kPi) phase -= 2 * kPi;
            float l = 0.35f * (s[0] - s[1] + s[2] - s[3] + s[4] - s[5] + s[6] - s[7]);
            float r = 0.35f * (s[0] + s[1] - s[2] - s[3] + s[4] + s[5] - s[6] - s[7]);
            const float mid = 0.5f * (l + r), side = 0.5f * (l - r) * w;
            const float wet[2] = {(mid + side) * lateMix + er[0] * (1 - lateMix), (mid - side) * lateMix + er[1] * (1 - lateMix)};
            for (int c = 0; c < ch; ++c) io[c][i] = io[c][i] * (1 - m) + wet[c] * m;
        }
    }
private:
    Line line[8], ap[4], pre, early; Biquad lo, hi;
    double len[8] = {}, phase = 0; float gain[8] = {}, damp[8] = {}, lpA = 1;
};

class Modulation : public Effect {
public:
    Modulation() : Effect({{"type", "Type", 0, 5, 0, "", "Chorus|Flanger|Phaser|Vibrato|Tremolo|Ring Mod"},
        {"rate", "Rate", 0.05f, 12, 0.8f, "Hz"}, {"depth", "Depth", 0, 100, 50, "%"},
        {"feedback", "Feedback", -90, 90, 30, "%"}, {"freq", "Ring Freq", 20, 4000, 440, "Hz"},
        {"mix", "Mix", 0, 100, 50, "%"}}) {}
    void reset() override {
        for (auto& l : line) l.prepare(static_cast<int>(sr * 0.05));
        for (auto& c : z) for (auto& s : c) s = 0;
        lfo = carrier = 0; last[0] = last[1] = 0;
    }
protected:
    void run(float* const* io, int ch, int n) override {
        const int t = choice(0);
        const float depth = v[2] * 0.01f, fb = v[3] * 0.01f, m = t == 3 ? 1.0f : v[5] * 0.01f;
        for (int i = 0; i < n; ++i) {
            for (int c = 0; c < ch; ++c) {
                const float x = io[c][i];
                const double s = std::sin(lfo + (t == 4 ? 0.0 : c * kPi * 0.5));
                float y = x;
                if (t == 0 || t == 1 || t == 3) {
                    const double centre = t == 0 ? 15.0 : t == 1 ? 2.5 : 4.0, swing = t == 0 ? 6.0 : t == 1 ? 2.3 : 2.5;
                    y = line[c].frac((centre + swing * depth * s) * 0.001 * sr);
                    line[c].push(x + (t == 1 ? fb * y : 0.0f));
                } else if (t == 2) {
                    const double f = 200.0 * std::pow(20.0, 0.5 + 0.5 * depth * s);
                    const double k = std::tan(kPi * std::min(f, sr * 0.45) / sr);
                    const float a = static_cast<float>((k - 1) / (k + 1));
                    float u = x + fb * last[c];
                    for (int st = 0; st < 6; ++st) { const float o = a * u + z[c][st]; z[c][st] = flush(u - a * o); u = o; }
                    last[c] = u; y = u;
                } else if (t == 4) {
                    y = x * static_cast<float>(1.0 - depth * (0.5 + 0.5 * s));
                } else {
                    y = x * static_cast<float>(std::sin(carrier));
                }
                io[c][i] = x * (1 - m) + y * m;
            }
            lfo += 2 * kPi * v[1] / sr; if (lfo > 2 * kPi) lfo -= 2 * kPi;
            carrier += 2 * kPi * v[4] / sr; if (carrier > 2 * kPi) carrier -= 2 * kPi;
        }
    }
private:
    Line line[2]; float z[2][6] = {}, last[2] = {}; double lfo = 0, carrier = 0;
};

class Imager : public Effect {
public:
    Imager() : Effect({{"width", "Width", 0, 200, 100, "%"}, {"balance", "Balance", -100, 100, 0, "%"},
        {"rotation", "Rotation", -45, 45, 0, "deg"}, {"bassmono", "Bass Mono", 0, 500, 0, "Hz"},
        {"mono", "Mono Check", 0, 1, 0, "", "Off|On"}}) {}
    void reset() override { hp1.reset(); hp2.reset(); ll = rr = lr = 0; correlation = 1; }
    float correlation = 1.0f;
protected:
    void onChange() override { const double f = std::max(v[3], 10.0f); hp1.set(Biquad::T::HP, sr, f, 0.5); hp2.set(Biquad::T::HP, sr, f, 0.5); }
    void run(float* const* io, int ch, int n) override {
        if (ch < 2) return;
        const float w = v[0] * 0.01f, bl = std::min(1.0f, 1 - v[1] * 0.01f), br = std::min(1.0f, 1 + v[1] * 0.01f);
        const float a = v[2] * static_cast<float>(kPi / 180), ca = std::cos(a), sa = std::sin(a);
        const double k = onePole(300, sr);
        for (int i = 0; i < n; ++i) {
            const float l = io[0][i], r = io[1][i];
            const float mid = 0.5f * (l + r); float side = 0.5f * (l - r) * w;
            if (v[3] > 0) side = hp2.tick(hp1.tick(side, 0), 0);   // low end collapses to mono
            const float x = (mid + side) * bl, y = (mid - side) * br;
            float ol = x * ca - y * sa, orr = x * sa + y * ca;
            ll = ol * ol + k * (ll - ol * ol); rr = orr * orr + k * (rr - orr * orr); lr = ol * orr + k * (lr - ol * orr);
            if (on(4)) ol = orr = 0.5f * (ol + orr);
            io[0][i] = ol; io[1][i] = orr;
        }
        correlation = ll * rr > 1e-20 ? static_cast<float>(lr / std::sqrt(ll * rr)) : 1.0f;
    }
private:
    Biquad hp1, hp2; double ll = 0, rr = 0, lr = 0;
};

// Zero delay state variable filter with envelope follower and LFO.
class Filter : public Effect {
public:
    Filter() : Effect({{"type", "Type", 0, 4, 0, "", "Low Pass|High Pass|Band Pass|Notch|Peak"},
        {"cutoff", "Cutoff", 20, 20000, 4800, "Hz"}, {"q", "Resonance", 0.1f, 10, 0.7f}, {"drive", "Drive", 0, 24, 0, "dB"},
        {"envamt", "Env Amount", -100, 100, 0, "%"}, {"lforate", "LFO Rate", 0.05f, 20, 1, "Hz"},
        {"lfodepth", "LFO Depth", 0, 100, 0, "%"}, {"output", "Output", -24, 24, 0, "dB"}, {"mix", "Mix", 0, 100, 100, "%"}}) {}
    void reset() override { s1[0] = s1[1] = s2[0] = s2[1] = 0; env = 0; lfo = 0; }
protected:
    void run(float* const* io, int ch, int n) override {
        const float drive = dbToGain(v[3]), out = dbToGain(v[7]), m = v[8] * 0.01f;
        const double att = onePole(5, sr), rel = onePole(120, sr), k = 1.0 / v[2];
        for (int i = 0; i < n; ++i) {
            float key = 0;
            for (int c = 0; c < ch; ++c) key = std::max(key, std::fabs(io[c][i]));
            env = key + (key > env ? att : rel) * (env - key);
            const double oct = v[4] * 0.05 * std::min(env, 1.0) + v[6] * 0.03 * std::sin(lfo);
            const double f = std::clamp(v[1] * std::pow(2.0, oct), 20.0, sr * 0.45);
            const double g = std::tan(kPi * f / sr), a1 = 1 / (1 + g * (g + k)), a2 = g * a1, a3 = g * a2;
            lfo += 2 * kPi * v[5] / sr; if (lfo > 2 * kPi) lfo -= 2 * kPi;
            for (int c = 0; c < ch; ++c) {
                const float x = io[c][i];
                const double u = v[3] > 0 ? std::tanh(x * drive) : x;
                const double v3 = u - s2[c], bp = a1 * s1[c] + a2 * v3, lp = s2[c] + a2 * s1[c] + a3 * v3;
                s1[c] = 2 * bp - s1[c]; s2[c] = 2 * lp - s2[c];
                const double hp = u - k * bp - lp;
                double y = lp;
                switch (choice(0)) { case 1: y = hp; break; case 2: y = bp * k; break; case 3: y = lp + hp; break; case 4: y = lp - hp; break; default: break; }
                io[c][i] = x * (1 - m) + static_cast<float>(y) * out * m;
            }
        }
    }
private:
    double s1[2] = {}, s2[2] = {}, env = 0, lfo = 0;
};
}
