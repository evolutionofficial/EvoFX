#include "evofx/Loudness.h"
#include "evofx/Registry.h"
#include <chrono>
#include <cstdio>
using namespace evofx;
static int fails = 0;
static void check(bool ok, const std::string& name, double got = 0) {
    if (!ok) { std::printf("FAIL  %-48s %.5f\n", name.c_str(), got); ++fails; }
}
using Buf = std::vector<float>;
static void run(Effect& fx, Buf& l, Buf& r, int block = 256) {
    for (size_t i = 0; i < l.size(); i += block) {
        float* io[2] = {l.data() + i, r.data() + i};
        fx.process(io, 2, static_cast<int>(std::min<size_t>(block, l.size() - i)));
    }
}
static Buf sine(double f, double sr, int n, float a) {
    Buf b(n); for (int i = 0; i < n; ++i) b[i] = a * static_cast<float>(std::sin(2 * kPi * f * i / sr)); return b;
}
static double rms(const Buf& b, size_t from = 0) { double s = 0; for (size_t i = from; i < b.size(); ++i) s += double(b[i]) * b[i]; return std::sqrt(s / (b.size() - from)); }
static float peak(const Buf& b, size_t from = 0) { float p = 0; for (size_t i = from; i < b.size(); ++i) p = std::max(p, std::fabs(b[i])); return p; }
static bool finite(const Buf& b) { for (float x : b) if (!std::isfinite(x)) return false; return true; }
static std::unique_ptr<Effect> get(const char* id, double sr) {
    for (auto& e : registry()) if (std::string(e.id) == id) { auto f = e.create(); f->prepare(sr); return f; }
    return nullptr;
}

int main() {
    // Every effect: finite and bounded at default, minimum and maximum settings, block size independent.
    for (double sr : {44100.0, 96000.0}) {
        const int n = static_cast<int>(sr / 2);
        for (auto& e : registry()) {
            for (int setting = 0; setting < 3; ++setting) {
                auto fx = e.create(); fx->prepare(sr);
                for (size_t p = 0; p < fx->params.size(); ++p)
                    if (setting) fx->set(static_cast<int>(p), setting == 1 ? fx->params[p].min : fx->params[p].max);
                Noise ns; Buf l(n), r(n);
                for (int i = 0; i < n; ++i) { l[i] = 0.5f * ns.next(); r[i] = 0.5f * ns.next(); }
                for (int i = n / 2; i < n; ++i) l[i] = r[i] = 0;
                run(*fx, l, r);
                check(finite(l) && finite(r), std::string(e.id) + " finite, setting " + std::to_string(setting));
                if (std::string(e.id) != "eq" || setting != 2)   // stacked EQ boosts are legitimately huge
                    check(peak(l) < 400, std::string(e.id) + " bounded, setting " + std::to_string(setting), peak(l));
            }
            auto a = e.create(), b = e.create(); a->prepare(sr); b->prepare(sr);
            Buf l = sine(220, sr, n, 0.6f), r = sine(330, sr, n, 0.4f), l2 = l, r2 = r;
            run(*a, l, r, 17); run(*b, l2, r2, 1024);
            float diff = 0; for (int i = 0; i < n; ++i) diff = std::max(diff, std::fabs(l[i] - l2[i]));
            check(diff < 1e-4f, std::string(e.id) + " block size independent", diff);
        }
    }
    const double sr = 48000; const int n = 48000;
    auto level = [&](const char* id, float amp, const char* p = nullptr, float val = 0) {
        auto fx = get(id, sr); if (p) fx->setById(p, val);
        Buf l = sine(1000, sr, n, amp), r = l; run(*fx, l, r); return gainToDb(peak(l, n / 2));
    };
    for (const char* id : {"fet", "optowhite", "optoblack", "vca", "comp"}) {
        const float inc = level(id, 0.5f) - level(id, 0.05f);
        check(inc < 15, std::string(id) + " compresses a 20 dB step", inc);
    }
    { auto fx = get("fet", sr); fx->setById("ratio", 3); fx->setById("attack", 7); Buf l = sine(100, sr, n, 0.9f), r = l; run(*fx, l, r);
      check(peak(l, n / 2) < 0.6f && fx->reductionDb > 10, "fet fast 20:1 limits without blowing up", peak(l, n / 2)); }
    { check(level("gate", 0.001f) < -90, "gate closes on quiet signal", level("gate", 0.001f));
      check(std::fabs(level("gate", 0.5f) + 6.02f) < 0.2f, "gate passes loud signal", level("gate", 0.5f)); }
    { auto fx = get("deesser", sr); Buf l = sine(9000, sr, n, 0.5f), r = l; run(*fx, l, r); check(rms(l, n / 2) < 0.25, "deesser reduces 9 kHz", rms(l, n / 2));
      check(std::fabs(level("deesser", 0.5f) + 6.02f) < 0.3f, "deesser leaves 1 kHz", level("deesser", 0.5f)); }
    { for (double f : {50.0, 150.0, 400.0, 1000.0, 3000.0, 5000.0, 12000.0}) {
          auto fx = get("multiband", sr); for (const char* t : {"t1", "t2", "t3", "t4"}) fx->setById(t, 0);
          Buf l = sine(f, sr, n, 0.2f), r = l; run(*fx, l, r);
          const double db = 20 * std::log10(rms(l, n / 2) / (0.2 / std::sqrt(2.0)));
          check(std::fabs(db) < 0.2, "multiband flat sum at " + std::to_string(int(f)), db); } }
    { auto fx = get("limiter", sr); fx->setById("input", 18); Noise ns; Buf l(n), r(n);
      for (int i = 0; i < n; ++i) { l[i] = ns.next() * (i % 977 < 20 ? 1.0f : 0.1f); r[i] = -l[i]; }
      run(*fx, l, r); check(peak(l) <= dbToGain(-1) + 1e-6f, "limiter holds ceiling", peak(l));
      auto q = get("limiter", sr); Buf s = sine(500, sr, n, 0.2f), s2 = s, ref = s; run(*q, s, s2);
      check(std::fabs(s[5000] - ref[5000 - q->latency()]) < 1e-6f, "limiter latency matches report", q->latency()); }
    for (const char* id : {"saturator", "waveshaper", "vinyl"}) {
        auto fx = get(id, sr); fx->setById("mix", 0); Buf l = sine(1000, sr, n, 0.5f), r = l, ref = l; run(*fx, l, r);
        check(std::fabs(l[9000] - ref[9000 - fx->latency()]) < 1e-5f, std::string(id) + " dry path latency", l[9000]);
    }
    { auto fx = get("reverb", sr); fx->setById("mix", 100); fx->setById("decay", 2); fx->setById("damping", 20000);
      Buf l(n * 4, 0), r(n * 4, 0); l[0] = r[0] = 1; run(*fx, l, r);
      auto e = [&](double a) { Buf w(l.begin() + size_t(a * sr), l.begin() + size_t((a + 0.3) * sr)); return 20 * std::log10(rms(w) + 1e-12); };
      const double slope = (e(0.5) - e(1.5));
      check(slope > 20 && slope < 45, "reverb decays about 30 dB per second at RT60 2 s", slope);
      check(peak(r, n) > 1e-6f && l != r, "reverb tail is stereo", peak(r, n)); }
    { auto fx = get("imager", sr); fx->setById("width", 0); Buf l = sine(300, sr, n, 0.5f), r = sine(500, sr, n, 0.5f); run(*fx, l, r);
      check(l == r, "imager width 0 is mono"); }
    { auto hi = get("filter", sr); hi->setById("cutoff", 200); Buf l = sine(4000, sr, n, 0.5f), r = l; run(*hi, l, r);
      check(rms(l, n / 2) < 0.01, "filter low pass removes 4 kHz", rms(l, n / 2)); }
    { auto plus = get("transient", sr); plus->setById("attack", 100); Buf l(n, 0.001f); for (int i = 4800; i < n; ++i) l[i] = 0.3f; Buf r = l; run(*plus, l, r);
      check(peak(l) > 0.45f && std::fabs(l.back() - 0.3f) < 0.02f, "transient boosts the attack only", peak(l)); }
    { for (double rate : {44100.0, 48000.0, 96000.0}) {
          Loudness m; m.prepare(rate); Buf s = sine(1000, rate, int(rate * 5), dbToGain(-23)), s2 = s;
          const float* io[2] = {s.data(), s2.data()}; m.push(io, 2, int(s.size()));
          check(std::fabs(m.integrated() + 23) < 0.1, "loudness -23 LUFS reference", m.integrated()); } }
    // Rough CPU cost: seconds of audio processed per second, stereo 48 kHz.
    for (auto& e : registry()) {
        auto fx = e.create(); fx->prepare(sr); Buf l = sine(220, sr, n * 4, 0.5f), r = l;
        const auto t0 = std::chrono::steady_clock::now(); run(*fx, l, r);
        std::printf("speed %-12s %6.0fx realtime\n", e.id, 4.0 / std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    }
    std::printf("%s (%d failures), %zu effects\n", fails ? "FAILED" : "ALL PASSED", fails, registry().size());
    return fails ? 1 : 0;
}
