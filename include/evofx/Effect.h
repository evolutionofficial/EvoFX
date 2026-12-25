#pragma once
#include "Common.h"
#include <string>
#include <vector>

namespace evofx {
struct Param {
    const char* id; const char* name; float min, max, def;
    const char* unit = ""; const char* choices = nullptr;   // "A|B|C" makes a list
};

// Common interface used by the plugin wrapper and by EvoStudio.
// prepare() may allocate; process() and set() never do (after construction).
class Effect {
public:
    explicit Effect(std::vector<Param> p) : params(std::move(p)) {
        for (auto& d : params) v.push_back(d.def);
    }
    virtual ~Effect() = default;
    const std::vector<Param> params;
    void set(int i, float x) {
        const float c = std::clamp(x, params[i].min, params[i].max);
        if (c != v[i]) { v[i] = c; dirty = true; }
    }
    void setById(const std::string& id, float x) {
        for (size_t i = 0; i < params.size(); ++i) if (id == params[i].id) set(static_cast<int>(i), x);
    }
    float get(int i) const { return v[i]; }
    void prepare(double sampleRate) { sr = sampleRate; onPrepare(); onChange(); dirty = false; reset(); }
    void process(float* const* io, int channels, int n) {
        if (dirty) { onChange(); dirty = false; }
        run(io, std::min(channels, kMaxChannels), n);
    }
    virtual void reset() = 0;
    virtual int latency() const { return 0; }
    virtual void setTempo(float) {}
    float reductionDb = 0.0f;   // meter for dynamics effects
protected:
    virtual void onPrepare() {}
    virtual void onChange() {}
    virtual void run(float* const* io, int channels, int n) = 0;
    int choice(int i) const { return static_cast<int>(v[i] + 0.5f); }
    bool on(int i) const { return v[i] > 0.5f; }
    std::vector<float> v;
    double sr = 48000.0;
    bool dirty = true;
};
}
