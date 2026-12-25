#include "evofx/Compressor.h"
#include "evofx/Delay.h"
#include "evofx/ParametricEq.h"
#include "evofx/Analyzer.h"
#include <cstdio>
#include <vector>
using namespace evofx;
static int fails = 0;
static void check(bool ok, const char* name, double got = 0) {
    std::printf("%s  %-44s %.4f\n", ok ? "PASS" : "FAIL", name, got);
    if (!ok) ++fails;
}
using Buf = std::vector<float>;
template <class F> void run(F& fx, Buf& l, Buf& r, int block) {
    for (size_t i = 0; i < l.size(); i += block) {
        float* io[2] = { l.data() + i, r.data() + i };
        fx.process(io, 2, static_cast<int>(std::min<size_t>(block, l.size() - i)));
    }
}
static Buf sine(double f, double sr, int n, float a) {
    Buf b(n); for (int i = 0; i < n; ++i) b[i] = a * static_cast<float>(std::sin(2 * kPi * f * i / sr)); return b;
}
static float peakOf(const Buf& b, size_t from) { float p = 0; for (size_t i = from; i < b.size(); ++i) p = std::max(p, std::fabs(b[i])); return p; }

static double rmsOf(const Buf& b, size_t from) { double s = 0; for (size_t i = from; i < b.size(); ++i) s += double(b[i]) * b[i]; return std::sqrt(s / (b.size() - from)); }

int main() {
    for (double sr : {44100.0, 48000.0, 96000.0}) {
        std::printf("-- %.0f Hz\n", sr);
        const int n = static_cast<int>(sr);
        { // delay: echo timing, ping-pong side, bounded at max feedback
            Delay d; d.setParams({100.0f, 0.5f, 1.0f, 1.0f, 20000.0f, false}); d.prepare(sr);
            Buf l(n, 0), r(n, 0); l[0] = r[0] = 1; run(d, l, r, 256);
            int at = 0; for (int i = 1; i < n / 7; ++i) if (std::fabs(l[i]) > std::fabs(l[at])) at = i;
            check(std::abs(at - static_cast<int>(sr * 0.1)) <= 1, "delay first echo position", at);
            d.setParams({100.0f, 0.5f, 1.0f, 1.0f, 20000.0f, true}); d.reset();
            Buf pl(n, 0), pr(n, 0); pl[0] = pr[0] = 1; run(d, pl, pr, 256);
            const int a = static_cast<int>(sr * 0.1), b = 2 * a;
            check(std::fabs(pl[a]) > 0.2f && std::fabs(pr[a]) < 1e-3f, "ping-pong first echo left", pl[a]);
            check(std::fabs(pr[b]) > 0.05f && std::fabs(pl[b]) < 1e-3f, "ping-pong second echo right", pr[b]);
            d.setParams({30.0f, 5.0f, 1.0f, 20.0f, 20000.0f, false}); d.reset();
            Buf s = sine(100, sr, n * 4, 0.5f), s2 = s; std::fill(s.begin() + n, s.end(), 0); s2 = s; run(d, s, s2, 512);
            check(peakOf(s, n * 3) < 3.0f && peakOf(s, n * 3) <= peakOf(s, 0), "delay self-oscillation stays bounded", peakOf(s, n * 3));
            check(std::fabs(Delay::syncTimeMs(120, Delay::Division::Quarter) - 500) < 1e-3f, "sync 1/4 at 120 BPM = 500 ms", Delay::syncTimeMs(120, Delay::Division::Quarter));
            Delay::Params q; q.sync = true; q.bpm = 150; q.division = Delay::Division::Eighth; q.mix = 1; q.feedback = 0; q.lowCutHz = 1; q.highCutHz = 20000;
            d.setParams(q); d.reset(); Buf sy(n, 0), sy2(n, 0); sy[0] = sy2[0] = 1; run(d, sy, sy2, 100);
            check(std::fabs(sy[static_cast<int>(sr * 0.2)]) > 0.3f, "sync echo lands on 1/8", sy[static_cast<int>(sr * 0.2)]);
            q.sync = false; q.timeMs = 50; q.pingPong = true; q.width = 0; d.setParams(q); d.reset();
            Buf m(n, 0), m2(n, 0); m[0] = m2[0] = 1; run(d, m, m2, 100);
            check(m == m2, "width 0 gives mono repeats");
            q.pingPong = false; q.width = 1; q.timeMs = 200; q.ducking = false;
            d.setParams(q); d.reset(); Buf u = sine(200, sr, n, 0.8f), u2 = u; run(d, u, u2, 100);
            q.ducking = true; d.setParams(q); d.reset(); Buf k = sine(200, sr, n, 0.8f), k2 = k; run(d, k, k2, 100);
            check(peakOf(k, n / 2) < 0.4f * peakOf(u, n / 2), "ducking lowers repeats under loud input", peakOf(k, n / 2));
            q.ducking = false; q.modulation = true; q.depth = 1; q.rateHz = 5; d.setParams(q); d.reset();
            Buf o = sine(200, sr, n, 0.5f), o2 = o; run(d, o, o2, 100);
            check(peakOf(o, 0) < 0.6f && o != o2, "modulation moves channels, stays stable", peakOf(o, 0));
            q.bypass = true; q.inputDb = 12; d.setParams(q); d.reset();
            Buf y = sine(200, sr, 4096, 0.5f), y2 = y, ref = y; run(d, y, y2, 100);
            check(y == ref, "delay bypass is bit exact");
        }
        { // EQ: measured response matches the drawn curve
            ParametricEq e; ParametricEq::Band b{true, ParametricEq::Type::Bell, 1000, 6, 1};
            e.prepare(sr); e.setBand(0, b); e.reset();
            for (double f : {100.0, 1000.0, 8000.0}) {
                e.reset(); Buf l = sine(f, sr, n, 0.25f), r = l; run(e, l, r, 333);
                const double got = 20 * std::log10(rmsOf(l, n / 2) / (0.25 / std::sqrt(2.0)));
                check(std::fabs(got - e.magnitudeDb(f)) < 0.1, "EQ measured vs curve (dB)", got);
            }
            check(std::fabs(e.magnitudeDb(1000) - 6) < 0.01, "EQ bell centre +6 dB", e.magnitudeDb(1000));
            ParametricEq c; c.prepare(sr); c.setBand(0, {true, ParametricEq::Type::LowCut, 100, 0, 0.707f}); c.reset();
            check(std::fabs(c.magnitudeDb(100) + 3.01) < 0.1, "EQ low cut -3 dB at corner", c.magnitudeDb(100));
            ParametricEq off; off.prepare(sr); Buf l = sine(500, sr, 4096, 0.5f), r = l, ref = l; run(off, l, r, 64);
            check(l == ref, "EQ with all bands off is bit exact");
        }
        { // EQ slopes, output, bypass, analyzer
            for (int slope : {12, 24, 36, 48}) {
                ParametricEq c; c.prepare(sr); c.setBand(0, {true, ParametricEq::Type::LowCut, 200, 0, 0.7071068f, slope}); c.reset();
                const double oct = c.magnitudeDb(25) - c.magnitudeDb(12.5);
                check(std::fabs(oct - slope * 1.0034) < 0.3, "EQ low cut slope dB/oct", oct);
                check(std::fabs(c.magnitudeDb(200) + 3.01) < 0.05, "EQ low cut corner stays -3 dB", c.magnitudeDb(200));
            }
            ParametricEq e; e.prepare(sr); e.setOutputDb(-6); e.reset();
            Buf l(1000, 0.5f), r = l; run(e, l, r, 64);
            check(std::fabs(gainToDb(l.back() / 0.5f) + 6) < 0.01, "EQ output gain", gainToDb(l.back() / 0.5f));
            e.setBypass(true); e.reset(); Buf bl(1000, 0.5f), br = bl; run(e, bl, br, 64);
            check(bl.back() == 0.5f, "EQ bypass", bl.back());
            Analyzer an; const double f = 64 * sr / Analyzer::kSize; Buf t = sine(f, sr, Analyzer::kSize, 0.5f);
            const float* io[2] = { t.data(), t.data() }; an.push(io, 2, Analyzer::kSize);
            float db[Analyzer::kBins]; an.read(db);
            check(std::fabs(db[64] + 6.02f) < 0.1f && db[600] < -90, "analyzer peak level and floor", db[64]);
        }
        { // compressor: static level, attack, release, block-size independence
            Compressor c; Compressor::Params p; p.thresholdDb = -20; p.ratio = 4; p.kneeDb = 0;
            p.attackMs = 5; p.releaseMs = 100; c.setParams(p); c.prepare(sr);
            check(std::fabs(c.reductionFor(-8) - 9) < 1e-4, "comp 12 dB over at 4:1 gives 9 dB", c.reductionFor(-8));
            Buf l(n, dbToGain(-8)), r = l; run(c, l, r, 128);
            check(std::fabs(gainToDb(l.back()) + 17) < 0.05, "comp settled output -17 dB", gainToDb(l.back()));
            const int t = static_cast<int>(sr * 0.005);
            const float grT = -8 - gainToDb(l[t - 1]);
            check(std::fabs(grT - 9 * 0.632f) < 0.2f, "comp attack 63% after 5 ms", grT);
            Buf ql(n / 10, 0.001f), qr = ql; run(c, ql, qr, 128);
            const float left = -gainToDb(ql.back() / 0.001f);
            check(std::fabs(left - 9 * 0.368f) < 0.1f, "comp release 37% left after 100 ms", left);
            c.reset(); Buf a = sine(200, sr, n, 0.8f), a2 = a, b = a, b2 = a; run(c, a, a2, 32); c.reset(); run(c, b, b2, 1023);
            check(a == b, "comp same result for any block size");
            c.reset(); Buf loud(n, 0.8f), quiet(n, 0.05f); run(c, loud, quiet, 256);
            check(std::fabs(loud.back() / 0.8f - quiet.back() / 0.05f) < 1e-5f, "comp stereo link keeps balance", quiet.back());
        }
    }
    std::printf("%s (%d failures)\n", fails ? "FAILED" : "ALL PASSED", fails);
    return fails ? 1 : 0;
}
