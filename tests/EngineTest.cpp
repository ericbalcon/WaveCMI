// Engine test: every sound parameter must make an audible difference; no NaN; sequencer timing.
// Optional: EngineTest <ref.f32> compares a scenario with a render from the HTML engine.
#include "Engine.h"
#include <cstdio>
#include <string>
#include <functional>
#include <fstream>

using namespace wcmi;
static const double SR = 44100;
static double gVel = 1.0;

static std::shared_ptr<Buffer> makeTone(double rate, double f0, double secs, bool decay) {
    auto b = std::make_shared<Buffer>(); b->rate = rate; size_t n = (size_t)(rate * secs); b->d.resize(n);
    for (size_t i = 0; i < n; ++i) { double t = i / rate, s = 0; for (int h = 1; h <= 20; ++h) if (h * f0 < rate / 2) s += std::sin(TAU * h * f0 * t) / h; b->d[i] = (float)(0.5 * s * (decay ? std::exp(-t * 2) : 1.0)); }
    return b;
}

struct Scenario { std::function<void(Engine&)> setup; std::vector<std::array<double, 3>> notes; double dur = 1.5; std::vector<SeqEvent> seq; double seqLen = 4, tempo = 120; };

static std::vector<float> render(const Scenario& sc, std::shared_ptr<Buffer> buf, std::vector<float>* right = nullptr) {
    Engine e; e.prepare(SR, 512);
    e.R[0].map = 1; e.R[0].loop = 1; e.R[0].loopS = 0.3; e.R[0].loopE = 0.9; e.R[0].rate = buf->rate; e.fx.rvOn = 0;
    e.data[0] = buf.get();
    if (sc.setup) sc.setup(e);
    if (!sc.seq.empty()) { e.seqEv = sc.seq; e.seqLen = sc.seqLen; e.seqTempo = sc.tempo; e.seqPlay = true; }
    size_t N = (size_t)(sc.dur * SR); std::vector<float> L(N), R(N);
    const int B = 128;
    for (size_t pos = 0; pos < N; pos += B) {
        int n = (int)std::min<size_t>(B, N - pos);
        for (auto& nt : sc.notes) { size_t on = (size_t)(nt[1] * SR), off = (size_t)(nt[2] * SR); if (on >= pos && on < pos + n) e.noteOn((int)nt[0], gVel); if (off >= pos && off < pos + n) e.noteOff((int)nt[0]); }
        e.runSeq(n, e.seqTempo / 60.0 / SR, false, 0);
        e.render(L.data() + pos, R.data() + pos, n);
    }
    if (right) *right = R;
    return L;
}
static double rms(const std::vector<float>& a, size_t s = 0, size_t e = 0) { if (!e) e = a.size(); double t = 0; for (size_t i = s; i < e; ++i) t += a[i] * a[i]; return std::sqrt(t / std::max<size_t>(1, e - s)); }
static double diffDb(const std::vector<float>& a, const std::vector<float>& b) { double t = 0; for (size_t i = 0; i < a.size(); ++i) { double d = a[i] - b[i]; t += d * d; } double r = rms(a); return 20 * std::log10(std::sqrt(t / a.size()) / std::max(1e-12, r)); }
static bool finite(const std::vector<float>& a) { for (auto v : a) if (!std::isfinite(v)) return false; return true; }

int fails = 0;
static void check(const char* name, std::function<void(Engine&)> A, std::function<void(Engine&)> Bf, Scenario base, std::shared_ptr<Buffer> buf, double minDb = -45) {
    Scenario a = base, b = base; a.setup = A; b.setup = Bf;
    std::vector<float> ra, rb; auto la = render(a, buf, &ra), lb = render(b, buf, &rb);
    la.insert(la.end(), ra.begin(), ra.end()); lb.insert(lb.end(), rb.begin(), rb.end());
    double d = diffDb(la, lb); bool ok = d > minDb && finite(lb) && rms(la) > 1e-5;
    if (!ok) ++fails;
    std::printf("%-28s %7.1f dB  %s\n", name, d, ok ? "OK" : "FAIL");
}

int main(int argc, char** argv) {
    auto buf = makeTone(32000, 261.6256, 2.0, false), dec = makeTone(32000, 261.6256, 2.0, true);
    Scenario s; s.notes = {{60, 0, 0.9}};
    Scenario longS; longS.dur = 3; longS.notes = {{60, 0, 2.5}};
    Scenario rel; rel.dur = 2.5; rel.notes = {{60, 0, 0.6}};
    Scenario chord; chord.notes = {{60, 0, 0.9}, {64, 0.02, 0.9}, {67, 0.04, 0.9}};
    Scenario low; low.notes = {{36, 0, 0.9}};
    auto none = [](Engine&) {};
    std::printf("== register parameters ==\n");
    check("tune", none, [](Engine& e) { e.R[0].tune = 3; }, s, buf);
    check("root", none, [](Engine& e) { e.R[0].root = 55; }, s, buf);
    check("start", none, [](Engine& e) { e.R[0].start = 0.4; e.R[0].loop = 0; }, s, dec);
    check("cutoff", none, [](Engine& e) { e.R[0].cutoff = 0.4; }, s, buf);
    check("reso", [](Engine& e) { e.R[0].cutoff = 0.6; }, [](Engine& e) { e.R[0].cutoff = 0.6; e.R[0].reso = 0.85; }, s, buf);
    check("track (low note)", none, [](Engine& e) { e.R[0].track = 0; }, low, buf);
    check("attack", none, [](Engine& e) { e.R[0].att = 0.4; }, s, buf);
    check("decay", [](Engine& e) { e.R[0].sus = 0.5; }, [](Engine& e) { e.R[0].sus = 0.5; e.R[0].dec = 3; }, s, buf);
    check("sustain", none, [](Engine& e) { e.R[0].sus = 0.4; }, s, buf);
    check("damping", none, [](Engine& e) { e.R[0].rel = 2; }, rel, buf);
    check("level", none, [](Engine& e) { e.R[0].vol = 0.5; }, s, buf);
    gVel = 0.3; check("velocity", [](Engine& e) { e.R[0].vel = 0; }, [](Engine& e) { e.R[0].vel = 1; }, s, buf); gVel = 1.0;
    check("vibrato depth", none, [](Engine& e) { e.R[0].ldepth = 0.5; }, s, buf);
    check("vibrato rate", [](Engine& e) { e.R[0].ldepth = 0.5; e.R[0].lrate = 2; }, [](Engine& e) { e.R[0].ldepth = 0.5; e.R[0].lrate = 9; }, s, buf);
    check("vibrato delay", [](Engine& e) { e.R[0].ldepth = 0.5; e.R[0].ldelay = 0; }, [](Engine& e) { e.R[0].ldepth = 0.5; e.R[0].ldelay = 1.5; }, s, buf);
    check("vibrato -> filter", [](Engine& e) { e.R[0].ldepth = 0.6; }, [](Engine& e) { e.R[0].ldepth = 0.6; e.R[0].ltarget = 1; }, s, buf);
    check("vibrato -> level", [](Engine& e) { e.R[0].ldepth = 0.6; }, [](Engine& e) { e.R[0].ldepth = 0.6; e.R[0].ltarget = 2; }, s, buf);
    check("loop", [](Engine& e) { e.R[0].loop = 0; }, [](Engine& e) { e.R[0].loop = 1; }, longS, buf);
    check("loop start", none, [](Engine& e) { e.R[0].loopS = 0.6; }, longS, dec);
    check("loop end", none, [](Engine& e) { e.R[0].loopE = 0.5; }, longS, dec);
    check("bits", none, [](Engine& e) { e.R[0].bits = 4; }, s, buf);
    check("channels (maxv)", none, [](Engine& e) { e.R[0].maxv = 1; }, chord, buf);
    check("keyboard map off", none, [](Engine& e) { e.R[0].map = 0; }, s, buf, -500);
    check("low key", none, [](Engine& e) { e.R[0].lo = 62; }, s, buf, -500);
    std::printf("== global ==\n");
    check("series I", none, [](Engine& e) { e.g.series = 1; }, s, buf);
    check("hiss", [](Engine& e) { e.g.hiss = 0; }, [](Engine& e) { e.g.hiss = 1; }, s, buf);
    check("master", none, [](Engine& e) { e.g.master = 0.3; }, s, buf);
    check("spread", [](Engine& e) { e.g.spread = 0; }, [](Engine& e) { e.g.spread = 1; }, chord, buf);
    auto patched = [](double s0, double s1, double s2, int w0, int w1) { return [=](Engine& e) { int p[3] = {SL_VIBRATO, SL_FILTER, SL_VOLUME}; double sl[3] = {s0, s1, s2}; int sp[2] = {SW_SUSTAIN, SW_LOOP}; int sw[2] = {w0, w1}; applyPatching(e.g, p, sl, sp, sw); }; };
    check("slider 1 vibrato", patched(0, 1, 1, 0, 0), patched(0.8, 1, 1, 0, 0), s, buf);
    check("slider 2 filter", patched(0, 1, 1, 0, 0), patched(0, 0.3, 1, 0, 0), s, buf);
    check("slider 3 volume", patched(0, 1, 1, 0, 0), patched(0, 1, 0.4, 0, 0), s, buf);
    check("switch 1 sustain", patched(0, 1, 1, 0, 0), patched(0, 1, 1, 1, 0), rel, buf);
    check("switch 2 loop", [](Engine& e) { e.R[0].loop = 0; }, [&](Engine& e) { e.R[0].loop = 0; patched(0, 1, 1, 0, 1)(e); }, longS, buf);
    check("pitch bend", none, [](Engine& e) { e.g.bend = 2; }, s, buf);
    std::printf("== effects ==\n");
    Scenario fxs; fxs.dur = 2.5; fxs.notes = {{60, 0, 0.4}};
    check("drive", none, [](Engine& e) { e.fx.drOn = 1; e.fx.drive = 0.6; }, fxs, buf);
    check("chorus", none, [](Engine& e) { e.fx.chOn = 1; }, fxs, buf);
    check("chorus rate", [](Engine& e) { e.fx.chOn = 1; e.fx.chRate = 0.1; }, [](Engine& e) { e.fx.chOn = 1; e.fx.chRate = 0.9; }, fxs, buf);
    check("chorus depth", [](Engine& e) { e.fx.chOn = 1; e.fx.chDepth = 0.1; }, [](Engine& e) { e.fx.chOn = 1; e.fx.chDepth = 1; }, fxs, buf);
    check("chorus mix", [](Engine& e) { e.fx.chOn = 1; e.fx.chMix = 0.1; }, [](Engine& e) { e.fx.chOn = 1; e.fx.chMix = 1; }, fxs, buf);
    check("delay", none, [](Engine& e) { e.fx.dlOn = 1; }, fxs, buf);
    check("delay time", [](Engine& e) { e.fx.dlOn = 1; e.fx.dlTime = 200; }, [](Engine& e) { e.fx.dlOn = 1; e.fx.dlTime = 600; }, fxs, buf);
    check("delay sync", [](Engine& e) { e.fx.dlOn = 1; }, [](Engine& e) { e.fx.dlOn = 1; e.fx.dlSync = 4; }, fxs, buf);
    check("delay feedback", [](Engine& e) { e.fx.dlOn = 1; e.fx.dlFb = 0.1; }, [](Engine& e) { e.fx.dlOn = 1; e.fx.dlFb = 0.8; }, fxs, buf);
    check("delay tone", [](Engine& e) { e.fx.dlOn = 1; e.fx.dlFb = 0.6; e.fx.dlTone = 0.1; }, [](Engine& e) { e.fx.dlOn = 1; e.fx.dlFb = 0.6; e.fx.dlTone = 1; }, fxs, buf);
    check("delay ping-pong", [](Engine& e) { e.fx.dlOn = 1; e.fx.dlPing = 0; }, [](Engine& e) { e.fx.dlOn = 1; e.fx.dlPing = 1; }, fxs, buf);
    check("delay level", [](Engine& e) { e.fx.dlOn = 1; e.fx.dlLevel = 0.1; }, [](Engine& e) { e.fx.dlOn = 1; e.fx.dlLevel = 0.8; }, fxs, buf);
    check("reverb", none, [](Engine& e) { e.fx.rvOn = 1; }, fxs, buf);
    check("reverb size", [](Engine& e) { e.fx.rvOn = 1; e.fx.rvSize = 0.1; }, [](Engine& e) { e.fx.rvOn = 1; e.fx.rvSize = 0.95; }, fxs, buf);
    check("reverb damping", [](Engine& e) { e.fx.rvOn = 1; e.fx.rvDamp = 0; }, [](Engine& e) { e.fx.rvOn = 1; e.fx.rvDamp = 0.95; }, fxs, buf);
    check("reverb pre-delay", [](Engine& e) { e.fx.rvOn = 1; e.fx.rvPre = 0; }, [](Engine& e) { e.fx.rvOn = 1; e.fx.rvPre = 200; }, fxs, buf);
    check("reverb level", [](Engine& e) { e.fx.rvOn = 1; e.fx.rvLevel = 0.1; }, [](Engine& e) { e.fx.rvOn = 1; e.fx.rvLevel = 0.8; }, fxs, buf);
    check("fx send", [](Engine& e) { e.fx.rvOn = 1; e.R[0].send = 0; }, [](Engine& e) { e.fx.rvOn = 1; e.R[0].send = 1; }, fxs, buf);
    check("eq low", none, [](Engine& e) { e.fx.eqLow = 1; }, fxs, buf);
    check("eq high", none, [](Engine& e) { e.fx.eqHigh = 1; }, fxs, buf);
    std::printf("== sequencer ==\n");
    {
        Scenario q; q.dur = 2.2; q.tempo = 120; q.seqLen = 4;
        for (int i = 0; i < 4; ++i) q.seq.push_back({(double)i, 0.2, 60, 0, 1.0});   // quarter notes at 120 bpm = 0.5 s
        q.setup = [](Engine& e) { e.R[0].loop = 0; e.R[0].map = 0; };
        auto L = render(q, dec);
        int found = 0; double expect[4] = {0, 0.5, 1.0, 1.5};
        for (double t : expect) { size_t i0 = (size_t)(t * SR); double before = t > 0 ? rms(L, i0 - 600, i0 - 100) : 0, after = rms(L, i0 + 50, i0 + 600); if (after > before * 3 + 1e-4) ++found; }
        bool ok = found == 4; if (!ok) ++fails; std::printf("%-28s %d/4 onsets on the beat  %s\n", "seq timing", found, ok ? "OK" : "FAIL");
    }
    {   // extremes must stay finite
        Scenario x; x.dur = 2; x.notes = {{24, 0, 1.5}, {96, 0, 1.5}};
        x.setup = [](Engine& e) { e.R[0].reso = 0.95; e.R[0].cutoff = 0; e.R[0].bits = 3; e.g.reso = 0.9; e.fx = FxParams{1, 1, 1, 1, 1, 1, 1, 2000, 0, 0.95, 1, 1, 1, 1, 1, 0, 250, 1, 1, 1}; };
        auto L = render(x, buf); bool ok = finite(L); if (!ok) ++fails; std::printf("%-28s %s\n", "extreme settings finite", ok ? "OK" : "FAIL");
    }
    if (argc > 1) {   // compare with the HTML engine reference render (mono L, float32, 44.1 kHz)
        std::ifstream f(argv[1], std::ios::binary); std::vector<float> ref; float v; while (f.read((char*)&v, 4)) ref.push_back(v);
        Scenario c; c.dur = ref.size() / SR; c.notes = {{60, 0, 0.9}};
        c.setup = [](Engine& e) { e.g.hiss = 0; };
        auto L = render(c, buf); L.resize(ref.size());
        double d = diffDb(ref, L); bool ok = d < -40; if (!ok) ++fails;
        std::printf("%-28s %7.1f dB (difference to HTML render)  %s\n", "matches HTML engine", d, ok ? "OK" : "FAIL");
    }
    std::printf("\n%s (%d failures)\n", fails ? "SOME TESTS FAILED" : "ALL TESTS PASSED", fails);
    return fails ? 1 : 0;
}
