// WaveCMI native engine — a faithful port of the HTML/AudioWorklet engine.
// No JUCE dependency: used by the plugin processor and by the test harness.
#pragma once
#include <vector>
#include <array>
#include <cmath>
#include <cstdint>
#include <algorithm>
#include <memory>

namespace wcmi {

static constexpr double TAU = 6.283185307179586;
static constexpr int NREG = 8;
static constexpr int MAXV = 128;   // voice pool

struct Mulberry {
    uint32_t a;
    explicit Mulberry(uint32_t s) : a(s) {}
    double next() {
        a += 0x6D2B79F5u;
        uint32_t t = a;
        t = (uint32_t)((t ^ (t >> 15)) * (1u | t));
        t = (t + (uint32_t)((t ^ (t >> 7)) * (61u | t))) ^ t;
        return (double)((t ^ (t >> 14))) / 4294967296.0;
    }
};

struct RegParams {
    double root = 60, tune = 0, start = 0, cutoff = 1, reso = 0.1, track = 1;
    double att = 0.005, dec = 0.6, sus = 0.9, rel = 0.4;
    double lrate = 5, ldepth = 0, ldelay = 0.3; int ltarget = 0;
    double vol = 0.9, vel = 0.6; int loop = 0; double loopS = 0.5, loopE = 0.95;
    int maxv = 8, lo = 24, hi = 108, map = 0, bits = 8; double rate = 32000, send = 0.3;
};

struct GlobalParams {
    int series = 2; double hiss = 0.06, master = 0.8, spread = 0.4, bend = 0, mw = 0;
    // computed by patching (engineG)
    double vib = 0, filt = 1, vmul = 1, tune = 0, reso = 0; int hold = 0, loopF = 0, oct = 0;
};

struct FxParams {
    int drOn = 0; double drive = 0.3;
    int chOn = 0; double chRate = 0.6, chDepth = 0.5, chMix = 0.5;
    int dlOn = 0; double dlTime = 375; int dlSync = 0; double dlFb = 0.35, dlTone = 0.6; int dlPing = 1; double dlLevel = 0.35;
    int rvOn = 1; double rvSize = 0.55, rvDamp = 0.45, rvPre = 20, rvLevel = 0.3;
    double eqLow = 0, eqHigh = 0;
};

struct SeqEvent { double beat, dur; int note, reg; double vel; };

// Slider / switch patching -> computed global modulation (port of engineG)
enum SlDest { SL_NONE = 0, SL_VIBRATO, SL_FILTER, SL_VOLUME, SL_PITCH, SL_RESONANCE };
enum SwDest { SW_NONE = 0, SW_SUSTAIN, SW_LOOP, SW_VIBRATO, SW_OCTAVE };
inline void applyPatching(GlobalParams& g, const int patch[3], const double sl[3], const int swp[2], const int sw[2]) {
    g.vib = 0; g.filt = 1; g.vmul = 1; g.tune = 0; g.reso = 0; g.hold = 0; g.loopF = 0; g.oct = 0;
    for (int i = 0; i < 3; ++i) {
        double s = sl[i];
        switch (patch[i]) {
            case SL_VIBRATO: g.vib += s; break;
            case SL_FILTER: g.filt *= std::pow(2.0, (s - 1) * 5); break;
            case SL_VOLUME: g.vmul *= std::pow(s, 1.5); break;
            case SL_PITCH: g.tune += (s - 0.5) * 4; break;
            case SL_RESONANCE: g.reso += s * 0.9; break;
            default: break;
        }
    }
    for (int i = 0; i < 2; ++i) {
        if (!sw[i]) continue;
        switch (swp[i]) {
            case SW_SUSTAIN: g.hold = 1; break;
            case SW_LOOP: g.loopF = 1; break;
            case SW_VIBRATO: g.vib += 0.4; break;
            case SW_OCTAVE: g.oct = 1; break;
            default: break;
        }
    }
}

struct Buffer { std::vector<float> d; double rate = 32000; };
using BufPtr = std::shared_ptr<const Buffer>;

struct Voice {
    bool active = false;
    int r = 0, n = 60, ch = 0, st = 0, wait = 0; bool pend = false, sq = false;
    double vel = 1, pos = 0, env = 0, t = 0, s1 = 0, s2 = 0, s3 = 0, s4 = 0, pan = 0; long id = 0;
    const Buffer* buf = nullptr;
};

inline void biq(bool lowShelf, double f, double gainDb, double sr, double c[5]) {
    double A = std::pow(10.0, gainDb / 40), w = TAU * f / sr, cs = std::cos(w), sn = std::sin(w), al = sn / 2 * std::sqrt(2.0);
    double b0, b1, b2, a0, a1, a2, sq = 2 * std::sqrt(A) * al;
    if (lowShelf) { b0 = A * ((A + 1) - (A - 1) * cs + sq); b1 = 2 * A * ((A - 1) - (A + 1) * cs); b2 = A * ((A + 1) - (A - 1) * cs - sq); a0 = (A + 1) + (A - 1) * cs + sq; a1 = -2 * ((A - 1) + (A + 1) * cs); a2 = (A + 1) + (A - 1) * cs - sq; }
    else { b0 = A * ((A + 1) + (A - 1) * cs + sq); b1 = -2 * A * ((A - 1) + (A + 1) * cs); b2 = A * ((A + 1) + (A - 1) * cs - sq); a0 = (A + 1) - (A - 1) * cs + sq; a1 = 2 * ((A - 1) - (A + 1) * cs); a2 = (A + 1) - (A - 1) * cs - sq; }
    c[0] = b0 / a0; c[1] = b1 / a0; c[2] = b2 / a0; c[3] = a1 / a0; c[4] = a2 / a0;
}

class Engine {
public:
    RegParams R[NREG];
    const Buffer* data[NREG] = {};          // owned elsewhere (processor keeps the shared_ptrs alive)
    GlobalParams g;
    FxParams fx;

    // sequencer
    std::vector<SeqEvent> seqEv;            // swapped in from the message thread by the owner
    double seqLen = 4, seqTempo = 120, seqPos = 0; bool seqPlay = false;

    void prepare(double sampleRate, int maxBlock) {
        sr = sampleRate;
        SL.assign((size_t)std::max(maxBlock, 512), 0.f); SR.assign(SL.size(), 0.f);   // render() is called with at most 256 samples
        chN = (int)std::ceil(sr * 0.05); chL.assign(chN, 0.f); chR.assign(chN, 0.f); chW = 0; chPh = 0;
        dN = (int)std::ceil(sr * 2.1); dL.assign(dN, 0.f); dR.assign(dN, 0.f); dW = 0; dlpL = dlpR = 0;
        pN = (int)std::ceil(sr * 0.26); pB.assign(pN, 0.f); pW = 0;
        const double base[8] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
        for (int j = 0; j < 8; ++j) { rvLen[j] = base[j] * sr / 44100.0; rvMax[j] = (int)std::ceil(rvLen[j] * 1.7) + 4; rvB[j].assign(rvMax[j], 0.f); rvW[j] = 0; rvLp[j] = 0; }
        for (auto& e : eqS) e = 0;
        Mulberry r(1979); for (int i = 0; i < 256; ++i) dac[i] = r.next() - 0.5;
        offs.reserve(1024); offs.clear();
        for (auto& v : V) v.active = false;
        for (auto& L : lph) L = 0;
    }

    void panic() { for (auto& v : V) v.active = false; offs.clear(); }
    // full reset (host reset / transport jump): deterministic state like a fresh instance
    void resetState() {
        panic(); age = 0; rnd = Mulberry(42); for (auto& L : lph) L = 0; lastB1 = -1; seqPos = 0;
        std::fill(chL.begin(), chL.end(), 0.f); std::fill(chR.begin(), chR.end(), 0.f); chW = 0; chPh = 0;
        std::fill(dL.begin(), dL.end(), 0.f); std::fill(dR.begin(), dR.end(), 0.f); dW = 0; dlpL = dlpR = 0;
        std::fill(pB.begin(), pB.end(), 0.f); pW = 0;
        for (int j = 0; j < 8; ++j) { std::fill(rvB[j].begin(), rvB[j].end(), 0.f); rvW[j] = 0; rvLp[j] = 0; }
        for (auto& e : eqS) e = 0;
    }

    void noteOn(int n, double vel, int reg = -1, int wait = 0, bool sq = false) {
        for (int r = 0; r < NREG; ++r) {
            if (reg >= 0 && r != reg) continue;
            const RegParams& p = R[r]; const Buffer* b = data[r];
            if (!b || b->d.empty()) continue;
            if (reg < 0 && (!p.map || n < p.lo || n > p.hi)) continue;
            for (auto& x : V) if (x.active && x.r == r && x.n == n && x.st < 3) x.st = 3;
            // voice stealing within the register
            int act = 0; for (auto& x : V) if (x.active && x.r == r && x.st < 4) ++act;
            while (act >= std::max(1, p.maxv)) {
                Voice* old = nullptr; for (auto& x : V) if (x.active && x.r == r && x.st < 4 && (!old || x.id < old->id)) old = &x;
                if (!old) break;
                old->st = 4; --act;
            }
            Voice* v = nullptr; for (auto& x : V) if (!x.active) { v = &x; break; }
            if (!v) { Voice* old = nullptr; for (auto& x : V) if (!old || x.id < old->id) old = &x; v = old; }
            bool used[MAXV] = {}; for (auto& x : V) if (x.active && x.st < 4 && x.ch < MAXV) used[x.ch] = true;
            int ch = 0; while (ch < MAXV - 1 && used[ch]) ++ch;
            long id = age++;
            *v = Voice();
            v->active = true; v->r = r; v->n = n; v->vel = vel; v->buf = b; v->ch = ch; v->id = id; v->wait = wait; v->sq = sq;
            size_t len = b->d.size();
            v->pos = (double)std::min<size_t>(len - 1, (size_t)std::floor(p.start * (double)len));
            double frac = std::fmod((double)id * 0.618, 1.0);
            v->pan = ((id % 2) ? 1.0 : -1.0) * (0.35 + 0.65 * frac);
        }
    }
    void noteOff(int n) { for (auto& x : V) if (x.active && !x.sq && x.n == n && x.st < 3) { if (g.hold) x.pend = true; else x.st = 3; } }
    void setHold(int h) { int was = g.hold; g.hold = h; if (was && !h) for (auto& x : V) if (x.active && x.pend && x.st < 3) { x.st = 3; x.pend = false; } }
    void stopSeq() { for (auto& x : V) if (x.active && x.sq && x.st < 3) x.st = 3; offs.clear(); }
    void killRegister(int r) { for (auto& x : V) if (x.active && x.r == r) x.st = 4; }
    void releaseBuffer(const Buffer* b) { for (auto& x : V) if (x.active && x.buf == b) x.active = false; }
    bool bufferInUse(const Buffer* b) const { for (auto& x : V) if (x.active && x.buf == b) return true; return false; }

    // Sequencer: b0/b1 in beats (host ppq or internal). Call once per block before render.
    void runSeq(int N, double bps, bool hostDriven, double hostPpq) {
        if (!seqPlay && !hostDriven) return;
        double b0 = hostDriven ? hostPpq : seqPos;
        if (hostDriven && std::abs(b0 - lastB1) > 1e-3 && lastB1 >= 0) { stopSeq(); }
        double b1 = b0 + N * bps, len = std::max(0.25, seqLen);
        if (!seqEv.empty()) {
            for (double cyc = std::floor(b0 / len) * len; cyc < b1; cyc += len) {
                for (auto& e : seqEv) {
                    double tb = cyc + e.beat;
                    if (tb >= b0 && tb < b1) {
                        noteOn(e.note, e.vel, e.reg, (int)std::floor((tb - b0) / bps), true);
                        if (offs.size() < 4096) offs.push_back({tb + e.dur, e.note, e.reg});
                    }
                }
            }
        }
        if (!offs.empty()) {
            size_t w = 0;
            for (size_t i = 0; i < offs.size(); ++i) {
                if (offs[i].at < b1) { for (auto& x : V) if (x.active && x.sq && x.n == offs[i].n && x.r == offs[i].r && x.st < 3) { x.st = 3; break; } }
                else offs[w++] = offs[i];
            }
            offs.resize(w);
        }
        if (!hostDriven) seqPos = b1;
        lastB1 = hostDriven ? b1 : -1;
        curBeat = std::fmod(b0, len);
    }
    double curBeat = -1;

    void render(float* L, float* Rr, int N) {
        if (N > (int)SL.size()) { render(L, Rr, (int)SL.size()); render(L + SL.size(), Rr + SL.size(), N - (int)SL.size()); return; }
        std::fill(L, L + N, 0.f); std::fill(Rr, Rr + N, 0.f);
        std::fill(SL.begin(), SL.begin() + N, 0.f); std::fill(SR.begin(), SR.begin() + N, 0.f);
        const bool ser1 = g.series == 1;
        const double hiss = g.hiss * (ser1 ? 0.07 : 0.04), kC = std::exp(-4.6 / (0.004 * sr));
        double lv[NREG], dp[NREG];
        for (int r = 0; r < NREG; ++r) { lph[r] += R[r].lrate * N / sr; if (lph[r] >= 1) lph[r] -= 1; lv[r] = std::sin(lph[r] * TAU); dp[r] = std::min(1.0, R[r].ldepth + g.mw + g.vib); lvOut[r] = lv[r] * dp[r]; }
        for (auto& x : V) {
            if (!x.active) continue;
            const RegParams& p = R[x.r];
            const Buffer* B = x.buf; if (!B) { x.active = false; continue; }
            x.t += N / sr;
            double dl = p.ldelay > 0 ? std::min(1.0, x.t / p.ldelay) : 1, m = lv[x.r] * dp[x.r] * dl;
            double semi = x.n + 12 * g.oct - p.root + p.tune + g.bend + g.tune; if (p.ltarget == 0) semi += m * 2;
            double ratio = std::pow(2.0, semi / 12), inc = B->rate * ratio / sr;
            double fT = 0.5 * B->rate * ratio * (ser1 ? 0.68 : 0.95);
            double fc = std::exp(std::log(18000.0) * (1 - p.track) + std::log(fT) * p.track) * 0.02 * std::pow(50.0, p.cutoff) * g.filt;
            if (p.ltarget == 1) fc *= std::pow(2.0, m * 3);
            fc = std::min(std::max(fc, 20.0), sr * 0.45);
            double gg = 1 - std::exp(-TAU * fc / sr), k = std::min(0.97, p.reso + g.reso) * 3.9;
            double LV = std::pow(2.0, (double)std::lround((double)p.bits)) - 1;
            double aInc = 1.0 / std::max(1.0, p.att * sr), dC = std::exp(-4.6 / (p.dec * sr)), rC = std::exp(-4.6 / (p.rel * sr)), SUS = dbA(p.sus);
            double amp = (1 - p.vel + p.vel * x.vel) * 1.3 * dbA(p.vol) * g.vmul; if (p.ltarget == 2) amp *= 1 - (0.5 + 0.5 * lv[x.r]) * dp[x.r] * dl;
            double pn = x.pan * g.spread, gl = std::sqrt(0.5 * (1 - pn)), gr = std::sqrt(0.5 * (1 + pn)), snd = p.send;
            const float* d = B->d.data(); const size_t len = B->d.size();
            const int lp = p.loop || g.loopF;
            double lS = std::floor(p.loopS * (double)len), lE = std::max(lS + 2, std::min((double)len, std::floor(p.loopE * (double)len)));
            for (int i = 0; i < N; ++i) {
                if (x.wait > 0) { --x.wait; continue; }
                if (x.st == 0) { x.env += aInc; if (x.env >= 1) { x.env = 1; x.st = 1; } }
                else if (x.st == 1) { x.env = SUS + (x.env - SUS) * dC; }
                else if (x.st == 3) { x.env *= rC; if (x.env < 1e-4) { x.active = false; break; } }
                else if (x.st == 4) { x.env *= kC; if (x.env < 1e-4) { x.active = false; break; } }
                size_t ip = (size_t)x.pos; if (ip >= len) { x.active = false; break; }
                double q = std::round(((double)d[ip] * 0.5 + 0.5) * LV);
                double y = q / LV * 2 - 1; if (ser1 && LV <= 1023) y += dac[((long)q) & 255] * (2 / LV) * 1.6;
                y += (rnd.next() - 0.5) * hiss;
                x.pos += inc; if (lp && x.pos >= lE) x.pos -= (lE - lS);
                double u = std::tanh(y - k * x.s4);
                x.s1 += gg * (u - x.s1); x.s2 += gg * (x.s1 - x.s2); x.s3 += gg * (x.s2 - x.s3); x.s4 += gg * (x.s3 - x.s4);
                double o = x.s4 * (1 + k * 0.35) * x.env * amp;
                L[i] += (float)(o * gl); Rr[i] += (float)(o * gr);
                if (snd > 0) { SL[i] += (float)(o * gl * snd); SR[i] += (float)(o * gr * snd); }
            }
        }
        runFx(L, Rr, N);
        const double vol = g.master * 1.4;
        for (int i = 0; i < N; ++i) { L[i] = (float)std::tanh(L[i] * vol); Rr[i] = (float)std::tanh(Rr[i] * vol); }
    }

    // status helpers for the UI
    double lvOut[NREG] = {};
    template <typename F> void forEachActive(F f) const { for (auto& x : V) if (x.active && x.st < 4 && x.buf) f(x.r, x.pos / (double)x.buf->d.size(), x.ch); }

private:
    double sr = 44100;
    Voice V[MAXV];
    long age = 0;
    Mulberry rnd{42};
    double dac[256] = {};
    double lph[NREG] = {};
    struct Off { double at; int n, r; };
    std::vector<Off> offs;
    double lastB1 = -1;
    std::vector<float> SL, SR;
    // fx state
    int chN = 1, chW = 0; double chPh = 0; std::vector<float> chL, chR;
    int dN = 1, dW = 0; double dlpL = 0, dlpR = 0; std::vector<float> dL, dR;
    int pN = 1, pW = 0; std::vector<float> pB;
    double rvLen[8] = {}; int rvMax[8] = {}; std::vector<float> rvB[8]; int rvW[8] = {}; double rvLp[8] = {};
    double eqS[8] = {};

    static double dbA(double v) { return v <= 0 ? 0 : std::pow(10.0, -2 * (1 - v)) * std::min(1.0, v * 20); }

    float rd(const std::vector<float>& buf, int n, int w, double dd) const {
        double r = w - dd; while (r < 0) r += n; int i0 = (int)r; double fr = r - i0; int i1 = (i0 + 1) % n;
        return (float)(buf[i0] * (1 - fr) + buf[i1] * fr);
    }

    void runFx(float* L, float* Rr, int N) {
        const FxParams& f = fx;
        const double dk = 1 + f.drive * 14, dg = 1 / std::pow(dk, 0.85);
        const double chInc = (0.05 + f.chRate * 4.95) / sr, chBase = 0.012 * sr, chDep = 0.006 * f.chDepth * sr;
        double dt = f.dlTime / 1000;
        if (f.dlSync) { static const double div[6] = {1, 0.5, 0.75, 0.25, 1.0 / 3, 2}; dt = 60 / std::max(20.0, seqTempo) * div[std::max(0, std::min(5, f.dlSync - 1))]; }
        const double dS = std::min((double)dN - 2, std::max(1.0, dt * sr)), dtc = 0.05 + f.dlTone * 0.9;
        const double sz = 0.5 + f.rvSize, rt = 0.4 + f.rvSize * f.rvSize * 9, damp = f.rvDamp * 0.85;
        const int pre = std::min(pN - 1, std::max(1, (int)std::floor(f.rvPre / 1000 * sr)));
        double rl[8], rg[8]; for (int j = 0; j < 8; ++j) { rl[j] = rvLen[j] * sz; rg[j] = std::pow(10.0, -3 * rl[j] / (sr * rt)); }
        double eqL[5], eqH[5]; biq(true, 220, f.eqLow * 12, sr, eqL); biq(false, 4500, f.eqHigh * 12, sr, eqH);
        const bool eqOn = f.eqLow != 0 || f.eqHigh != 0;
        double* E = eqS;
        for (int i = 0; i < N; ++i) {
            double a = L[i], b = Rr[i];
            if (f.drOn) { a = std::tanh(a * dk) * dg; b = std::tanh(b * dk) * dg; }
            if (f.chOn) {
                chL[chW] = (float)a; chR[chW] = (float)b; chPh += chInc; if (chPh >= 1) chPh -= 1;
                double m1 = chBase + chDep * std::sin(chPh * TAU), m2 = chBase + chDep * std::sin(chPh * TAU + 3.141592653589793 * 0.5);
                double wl = rd(chL, chN, chW, m1), wr = rd(chR, chN, chW, m2); chW = (chW + 1) % chN;
                a = a * (1 - f.chMix * 0.5) + wr * f.chMix * 0.7; b = b * (1 - f.chMix * 0.5) + wl * f.chMix * 0.7;
            }
            double sl = SL[i], sr2 = SR[i], dOutL = 0, dOutR = 0;
            if (f.dlOn) {
                dOutL = rd(dL, dN, dW, dS); dOutR = rd(dR, dN, dW, dS);
                dlpL += dtc * (dOutL - dlpL); dlpR += dtc * (dOutR - dlpR);
                if (f.dlPing) { dL[dW] = (float)((sl + sr2) * 0.5 + dlpR * f.dlFb); dR[dW] = (float)(dlpL * f.dlFb); }
                else { dL[dW] = (float)(sl + dlpL * f.dlFb); dR[dW] = (float)(sr2 + dlpR * f.dlFb); }
                dW = (dW + 1) % dN; a += dOutL * f.dlLevel * 2.6; b += dOutR * f.dlLevel * 2.6;
            }
            if (f.rvOn) {
                pB[pW] = (float)((sl + sr2) * 0.5 + (dOutL + dOutR) * 0.15); int pr = pW - pre; if (pr < 0) pr += pN; double rin = pB[pr]; pW = (pW + 1) % pN;
                double Y[8];
                for (int j = 0; j < 8; ++j) { double r = rvW[j] - rl[j]; int M = rvMax[j]; while (r < 0) r += M; int i0 = (int)r; double fr = r - i0; double y = rvB[j][i0] * (1 - fr) + rvB[j][(i0 + 1) % M] * fr; rvLp[j] += (1 - damp) * (y - rvLp[j]); Y[j] = rvLp[j] * rg[j]; }
                double h0 = Y[0] + Y[1], h1 = Y[0] - Y[1], h2 = Y[2] + Y[3], h3 = Y[2] - Y[3], h4 = Y[4] + Y[5], h5 = Y[4] - Y[5], h6 = Y[6] + Y[7], h7 = Y[6] - Y[7];
                double k0 = h0 + h2, k1 = h1 + h3, k2 = h0 - h2, k3 = h1 - h3, k4 = h4 + h6, k5 = h5 + h7, k6 = h4 - h6, k7 = h5 - h7;
                double o[8] = {k0 + k4, k1 + k5, k2 + k6, k3 + k7, k0 - k4, k1 - k5, k2 - k6, k3 - k7};
                for (int j = 0; j < 8; ++j) { rvB[j][rvW[j]] = (float)(rin + o[j] * 0.35355); rvW[j] = (rvW[j] + 1) % rvMax[j]; }
                a += (Y[0] + Y[2] + Y[4] + Y[6]) * 0.5 * f.rvLevel; b += (Y[1] + Y[3] + Y[5] + Y[7]) * 0.5 * f.rvLevel;
            }
            if (eqOn) {
                double y = eqL[0] * a + E[0]; E[0] = eqL[1] * a - eqL[3] * y + E[1]; E[1] = eqL[2] * a - eqL[4] * y; a = y;
                y = eqL[0] * b + E[2]; E[2] = eqL[1] * b - eqL[3] * y + E[3]; E[3] = eqL[2] * b - eqL[4] * y; b = y;
                y = eqH[0] * a + E[4]; E[4] = eqH[1] * a - eqH[3] * y + E[5]; E[5] = eqH[2] * a - eqH[4] * y; a = y;
                y = eqH[0] * b + E[6]; E[6] = eqH[1] * b - eqH[3] * y + E[7]; E[7] = eqH[2] * b - eqH[4] * y; b = y;
            }
            L[i] = (float)a; Rr[i] = (float)b;
        }
    }
};

} // namespace wcmi
