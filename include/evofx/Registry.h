#pragma once
#include "Color.h"
#include "Compressor.h"
#include "Delay.h"
#include "Dynamics.h"
#include "ParametricEq.h"
#include "Space.h"
#include <memory>

namespace evofx {

class TransparentFx : public Effect {
public:
    TransparentFx() : Effect({{"threshold", "Threshold", -60, 0, -18, "dB"}, {"ratio", "Ratio", 1, 20, 3},
        {"knee", "Knee", 0, 24, 6, "dB"}, {"attack", "Attack", 0.1f, 200, 10, "ms"}, {"release", "Release", 10, 2000, 120, "ms"},
        {"makeup", "Makeup", -12, 24, 0, "dB"}, {"schp", "SC HPF", 0, 500, 0, "Hz"}, {"mix", "Mix", 0, 100, 100, "%"}}) {}
    void reset() override { c.reset(); }
protected:
    void onPrepare() override { c.prepare(sr); }
    void onChange() override { c.setParams({v[0], v[1], v[2], v[3], v[4], v[5], v[7] * 0.01f, v[6]}); }
    void run(float* const* io, int ch, int n) override { c.process(io, ch, n); reductionDb = c.gainReductionDb(); }
private:
    Compressor c;
};

class DelayFx : public Effect {
public:
    DelayFx() : Effect({{"time", "Time", 1, 4000, 500, "ms"}, {"sync", "Sync", 0, 1, 1, "", "Off|On"},
        {"division", "Division", 0, 7, 2, "", "1/1|1/2|1/4|1/8|1/16|1/32|1/8T|1/16T"}, {"feedback", "Feedback", 0, 200, 35, "%"},
        {"mix", "Mix", 0, 100, 25, "%"}, {"hpf", "HPF", 20, 2000, 120, "Hz"}, {"lpf", "LPF", 500, 20000, 12000, "Hz"},
        {"pingpong", "Ping Pong", 0, 1, 0, "", "Off|On"}, {"width", "Width", 0, 200, 100, "%"},
        {"mod", "Modulation", 0, 1, 0, "", "Off|On"}, {"rate", "Rate", 0.05f, 5, 0.5f, "Hz"}, {"depth", "Depth", 0, 100, 30, "%"},
        {"duck", "Ducking", 0, 1, 0, "", "Off|On"}, {"smooth", "Smooth", 0, 500, 80, "ms"},
        {"input", "Input", -24, 24, 0, "dB"}, {"output", "Output", -24, 24, 0, "dB"}}) {}
    void reset() override { d.reset(); }
    void setTempo(float b) override { if (b > 0 && b != bpm) { bpm = b; dirty = true; } }
protected:
    void onPrepare() override { d.prepare(sr); }
    void onChange() override {
        Delay::Params p;
        p.timeMs = v[0]; p.sync = on(1); p.division = static_cast<Delay::Division>(choice(2)); p.bpm = bpm;
        p.feedback = v[3] * 0.01f; p.mix = v[4] * 0.01f; p.lowCutHz = v[5]; p.highCutHz = v[6]; p.pingPong = on(7);
        p.width = v[8] * 0.01f; p.modulation = on(9); p.rateHz = v[10]; p.depth = v[11] * 0.01f; p.ducking = on(12);
        p.smoothMs = v[13]; p.inputDb = v[14]; p.outputDb = v[15];
        d.setParams(p);
    }
    void run(float* const* io, int ch, int n) override { d.process(io, ch, n); }
private:
    Delay d; float bpm = 120;
};

// High-pass plus five bands, laid out like the EQ design.
class EqFx : public Effect {
public:
    EqFx() : Effect(make()) {}
    void reset() override { e.reset(); }
    double magnitudeDb(double f) const { return e.magnitudeDb(f); }
protected:
    void onPrepare() override { e.prepare(sr); }
    void onChange() override {
        e.setBand(0, {on(0), ParametricEq::Type::LowCut, v[1], 0, 0.7071068f, 12 * (choice(2) + 1)});
        for (int b = 0; b < 5; ++b) {
            const int p = 3 + b * 5;   // on, shape, freq, gain, q
            const ParametricEq::Type t[] = {ParametricEq::Type::Bell, ParametricEq::Type::LowShelf, ParametricEq::Type::HighShelf};
            e.setBand(b + 1, {on(p), t[choice(p + 1)], v[p + 2], v[p + 3], v[p + 4]});
        }
        e.setOutputDb(v[28]);
    }
    void run(float* const* io, int ch, int n) override { e.process(io, ch, n); }
private:
    static std::vector<Param> make() {
        std::vector<Param> p = {{"hpon", "HP On", 0, 1, 0, "", "Off|On"}, {"hpf", "HP Freq", 20, 1000, 75, "Hz"},
                                {"hps", "HP Slope", 0, 3, 0, "", "12 dB|24 dB|36 dB|48 dB"}};
        static const char* id[] = {"on1","sh1","f1","g1","q1","on2","sh2","f2","g2","q2","on3","sh3","f3","g3","q3","on4","sh4","f4","g4","q4","on5","sh5","f5","g5","q5"};
        static const char* nm[] = {"1 On","1 Shape","1 Freq","1 Gain","1 Q","2 On","2 Shape","2 Freq","2 Gain","2 Q","3 On","3 Shape","3 Freq","3 Gain","3 Q",
                                   "4 On","4 Shape","4 Freq","4 Gain","4 Q","5 On","5 Shape","5 Freq","5 Gain","5 Q"};
        const float freq[] = {120, 450, 2500, 5000, 12000};
        for (int b = 0; b < 5; ++b) {
            const int o = b * 5;
            p.push_back({id[o], nm[o], 0, 1, 1, "", "Off|On"});
            p.push_back({id[o+1], nm[o+1], 0, 2, b == 4 ? 2.0f : 0.0f, "", "Bell|Low Shelf|High Shelf"});
            p.push_back({id[o+2], nm[o+2], 20, 20000, freq[b], "Hz"});
            p.push_back({id[o+3], nm[o+3], -18, 18, 0, "dB"});
            p.push_back({id[o+4], nm[o+4], 0.1f, 18, 1});
        }
        p.push_back({"output", "Output", -24, 24, 0, "dB"});
        return p;
    }
    ParametricEq e;
};

struct Entry { const char* id; const char* name; std::unique_ptr<Effect> (*create)(); };
template <class T> std::unique_ptr<Effect> make() { return std::make_unique<T>(); }
template <int V> std::unique_ptr<Effect> makeOpto() { return std::make_unique<OptoCompressor>(V); }

inline const std::vector<Entry>& registry() {
    static const std::vector<Entry> r = {
        {"eq", "Evo EQ", make<EqFx>}, {"comp", "Evo Comp", make<TransparentFx>}, {"fet", "Evo FET", make<FetCompressor>},
        {"optowhite", "Evo Opto White", makeOpto<0>}, {"optoblack", "Evo Opto Black", makeOpto<1>},
        {"vca", "Evo VCA", make<VcaCompressor>}, {"gate", "Evo Gate", make<Gate>}, {"deesser", "Evo DeEsser", make<DeEsser>},
        {"multiband", "Evo Multiband", make<Multiband>}, {"limiter", "Evo Limiter", make<Limiter>},
        {"transient", "Evo Transient", make<TransientShaper>}, {"saturator", "Evo Saturn", make<Saturator>},
        {"distortion", "Evo Distort", make<Distortion>}, {"waveshaper", "Evo Shaper", make<WaveShaper>},
        {"clarity", "Evo Clarity", make<Clarity>}, {"lowair", "Evo LowAir", make<LowAir>}, {"vinyl", "Evo Vinyl", make<Vinyl>},
        {"delay", "Evo Delay", make<DelayFx>}, {"reverb", "Evo Reverb", make<Reverb>},
        {"modulation", "Evo Mod", make<Modulation>}, {"imager", "Evo Image", make<Imager>}, {"filter", "Evo Filter", make<Filter>}};
    return r;
}
}
