#pragma once
#include <algorithm>
#include <cmath>

namespace evofx {
constexpr double kPi = 3.14159265358979323846;
constexpr int kMaxChannels = 2;

inline float dbToGain(float db) { return std::pow(10.0f, db * 0.05f); }
inline float gainToDb(float g)  { return 20.0f * std::log10(std::max(g, 1.0e-9f)); }
inline double onePole(double ms, double sr) { return ms <= 0.0 ? 0.0 : std::exp(-1.0 / (ms * 0.001 * sr)); }
inline float flush(float x) { return std::fabs(x) < 1.0e-20f ? 0.0f : x; }

// Parameter smoother so knob moves do not click.
struct Smoothed {
    double value = 0.0, target = 0.0, coef = 0.0;
    void prepare(double sr, double ms) { coef = onePole(ms, sr); }
    void set(double t) { target = t; }
    void snap() { value = target; }
    double next() { value = target + coef * (value - target); return value; }
};
}
