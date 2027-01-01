// luma.h - Luma 8's sound: eight synth engines, drums, arps, a 16-step sequencer and effects.
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 ECHOSCAPE
//
// One header, no platform code: the Android app calls it through luma_api.cpp, and the MPC versions can use it as it is.
// Realtime rule: process() never allocates, waits or reads files. Everything else arrives through a queue.
#pragma once
#include "chop/chop_engine.h"
#include "drums.h"
#include <atomic>
#include <cmath>
#include <memory>
#include <mutex>
#include <vector>

namespace luma {
constexpr int kLanes = 8, kPatterns = 4, kSteps = 16, kVoices = 44, kPerLane = 8, kChunk = 32, kGrains = 7;
constexpr float kPi = 3.14159265f, kTau = 6.2831853f;
enum Engine { eHalo, ePrism, eDrift, eBitboy, eWire, eMist, eChoir, eCell, eDrums, kEngines };
enum Param { pA, pB, pCut, pRes, pAtt, pDec, pSus, pRel, pRate, pOct, pGate, pSwing, pDrive, pChorus, pDelay, pReverb,
             pFenv, pGlide, pVib, pPan, pLevel, pMute, pArp, pChord, pOctave, pEngine, pKit, kParams };
enum ArpMode { aOff, aUp, aDown, aUpDown, aRandom, aChip };

inline float clamp(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
inline float fastTanh(float x) { x = clamp(x, -3.f, 3.f); return x * (27 + x * x) / (27 + 9 * x * x); }
inline float hz(float midi) { return 440.f * std::exp2((midi - 69.f) / 12.f); }
struct Rng { uint32_t s = 2463534242u; uint32_t u() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; } float f() { return (float)(u() >> 8) / 16777216.f; } float n() { return f() * 2 - 1; } };

struct SineTable { float t[4097]; SineTable() { for (int i = 0; i <= 4096; ++i) t[i] = std::sin(kTau * (float)i / 4096.f); } };
inline float sine(float ph)                                              // ph in turns
{
    static const SineTable s; ph -= std::floor(ph); const float x = ph * 4096.f; const int i = (int)x & 4095; return s.t[i] + (s.t[i + 1] - s.t[i]) * (x - (float)(int)x);
}
inline float blep(float t, float d) { if (t < d) { t /= d; return t + t - t * t - 1; } if (t > 1 - d) { t = (t - 1) / d; return t * t + t + t + 1; } return 0; }

// ---- wavetables: 16 shapes, each at 10 brightnesses so high notes stay clean ----------------------------------------
struct Tables {
    static constexpr int kFrames = 16, kMips = 10, kLen = 2048; std::vector<float> d;
    Tables() : d((size_t)(kFrames * kMips * (kLen + 1)))
    {
        std::vector<float> sn((size_t)kLen); for (int i = 0; i < kLen; ++i) sn[(size_t)i] = std::sin(kTau * (float)i / kLen);
        for (int f = 0; f < kFrames; ++f) for (int m = 0; m < kMips; ++m) {
            float* o = at(f, m); std::fill(o, o + kLen + 1, 0.f); const int top = std::max(1, 512 >> m);
            for (int h = 1; h <= top; ++h) { int sh = 0; const float a = amp(f, h, sh); if (std::fabs(a) < 1e-4f) continue; for (int i = 0; i < kLen; ++i) o[i] += a * sn[(size_t)((h * i + sh) & (kLen - 1))]; }
            float e = 0; if (m == 0) { for (int i = 0; i < kLen; ++i) e += o[i] * o[i]; gain_[f] = .5f / std::sqrt(e / kLen + 1e-9f); }
            for (int i = 0; i < kLen; ++i) o[i] *= gain_[f]; o[kLen] = o[0];
        }
    }
    float* at(int f, int m) { return &d[(size_t)((f * kMips + m) * (kLen + 1))]; }
    const float* at(int f, int m) const { return &d[(size_t)((f * kMips + m) * (kLen + 1))]; }
private:
    float gain_[kFrames] = {};
    static float bump(float h, float c, float w) { const float x = (h - c) / w; return std::exp(-x * x); }
    static float amp(int f, int h, int& sh)
    {
        const float n = (float)h; const bool odd = h & 1;
        switch (f) {
            case 0: return h == 1;
            case 1: return h == 1 ? 1.f : h == 2 ? .35f : h == 3 ? .12f : 0;
            case 2: return odd ? ((h / 2) & 1 ? -1.f : 1.f) / (n * n) : 0;
            case 3: return odd ? 1 / (n * std::sqrt(n)) : .25f / (n * n);
            case 4: return odd ? 1 / n : 0;
            case 5: return std::sin(kPi * n * .3f) / n;
            case 6: return std::sin(kPi * n * .12f) / n;
            case 7: return 1 / n;
            case 8: return (1 / n) * (.4f + bump(n, 5, 2) * 3);
            case 9: return (1 / n) * (.25f + bump(n, 9, 2.5f) * 6);
            case 10: sh = h * h * 3; return (1 / n) * (.3f + bump(n, 3, 1) * 2 + bump(n, 14, 4) * 6);
            case 11: return (h % 4 == 1 || h % 7 == 0) ? 1 / std::sqrt(n) * std::exp(-n * .03f) : 0;
            case 12: return ((h * 7) % 5 < 2 ? 1.f : .1f) / n * (1 + bump(n, 20, 6) * 5);
            case 13: sh = (h * 577) & 2047; return 1 / n * (.5f + .5f * std::sin(n * .7f));
            case 14: sh = h * h * 11; return std::exp(-n * .05f) * .5f;
            default: sh = (h * h * 37) & 2047; return h < 64 ? 1 / std::sqrt(n) * (.2f + (h % 3 == 0)) : 0;
        }
    }
};

// ---- samples for Mist and Cell --------------------------------------------------------------------------------------
struct Clip { std::shared_ptr<chop::Sample> s; std::vector<uint32_t> start, end; };

inline std::shared_ptr<chop::Sample> mistDefault()                       // a glassy sung C, so Mist plays with nothing loaded
{
    auto s = std::make_shared<chop::Sample>(); s->name = "Glass Choir"; s->sr = 44100; const size_t n = 44100 * 4; s->L.resize(n); s->R.resize(n); Rng r; float lp = 0;
    for (size_t i = 0; i < n; ++i) {
        const float t = (float)i / 44100.f, f = 261.626f, v = .004f * std::sin(t * 29.f), mix = .5f + .5f * std::sin(t * 1.9f); float l = 0, q = 0;
        for (int h = 1; h < 14; ++h) { const float a = (std::exp(-std::pow((h * f - 800) / 500, 2.f)) + mix * std::exp(-std::pow((h * f - 2600) / 700, 2.f)) + .25f / h) * .3f, p = t * f * h * (1 + .0004f * h) + v * h; l += a * sine(p); q += a * sine(p * 1.0011f + .3f * h); }
        lp += .2f * (r.n() - lp); const float e = std::min(1.f, std::min(t * 20, (4 - t) * 20)); s->L[i] = (l * .5f + lp * .05f) * e; s->R[i] = (q * .5f + lp * .05f) * e;
    }
    chop::measurePeaks(*s); return s;
}

// ---- what a lane plays ----------------------------------------------------------------------------------------------
struct Step { uint8_t n = 0; int8_t deg[4] = {}; uint8_t len = 1, vel = 100, reps = 1; int8_t pit = 0; bool rev = false; };
struct Svf { float a = 0, b = 0; };
struct Grain { float at = 0, inc = 0, age = 0, len = 0, pan = 0; bool on = false; };

struct Voice {
    bool on = false, gate = false; int lane = 0, eng = 0, id = 0; float midi = 60, to = 60, vel = 1; uint32_t born = 0, age = 0;
    float env = 0; bool rising = true, killed = false; Svf fl, fr;
    float ph[8] = {}, x[8] = {}; Svf form[8];
    std::vector<float> line; int write = 0; float lp = 0, last = 0;       // Wire
    Grain g[kGrains]; float nextGrain = 0, head = 0;                       // Mist
    double pos = 0, inc = 0; double from = 0, until = 0; bool rev = false; // Cell
    int row = 0, kit = 0; float decay = 1;                                 // drums
};

struct Lane {
    float p[kParams] = {}, want[kParams] = {}; Step step[kPatterns][kSteps]; drums::Grid beat[kPatterns] = {};
    long next = 0; double lateRoll = 0;
    struct Held { int deg, key; bool seq; double off; float vel; int semi; }; Held held[24]; int nHeld = 0;    // what the arp walks over
    struct Off { int id; double at; }; Off off[32]; int nOff = 0;
    struct Later { double at; int kind, a; float vel; int b; bool rev; }; Later later[16]; int nLater = 0;
    double arpAt = 0; int arpK = 0, chipId = -1; double chipPh = 0; Svf fl, fr; float duckless = 0;
};

class Core {
public:
    std::atomic<float> level[kLanes], master{0.f}, scope[256]; std::atomic<int> stepNow{-1}, patNow{0}; std::atomic<bool> playingNow{false}; std::atomic<double> posNow{0}; std::atomic<uint32_t> hits{0};

    Core() : tables_(std::make_unique<Tables>())
    {
        for (auto& l : level) l = 0; for (auto& s : scope) s = 0; for (auto& v : v_) v.line.assign(4096, 0.f);
        for (int k = 0; k < drums::kKits; ++k) for (int s = 0; s < drums::kSounds; ++s) kits_[k][s] = drums::make(k, s);
        auto demo = std::make_shared<chop::Sample>(); chop::makeDemo(*demo); chop::analyse(*demo); chop::measurePeaks(*demo); auto glass = mistDefault();
        for (int i = 0; i < kLanes; ++i) { cell_[i] = std::make_shared<Clip>(); cell_[i]->s = demo; cutEqual(*cell_[i], 16); mist_[i] = std::make_shared<Clip>(); mist_[i]->s = glass; cellNow_[i] = cell_[i].get(); mistNow_[i] = mist_[i].get();
            Lane& l = lane_[i]; l.p[pCut] = .8f; l.p[pSus] = .7f; l.p[pRel] = .3f; l.p[pDec] = .4f; l.p[pRate] = .5f; l.p[pGate] = .6f; l.p[pLevel] = .75f; l.p[pPan] = .5f; l.p[pFenv] = .5f; l.p[pEngine] = i ? 0 : eDrums; std::copy(l.p, l.p + kParams, l.want); }
        queue_.reserve(16384); trash_.reserve(64); setRate(48000);
    }
    void setRate(double sr) { sr_ = (float)sr; dl_.assign((size_t)(sr * 2.1), 0.f); dr_ = dl_; ch_.assign((size_t)(sr * .06), 0.f); static const int len[8] = {1687, 1931, 2251, 2503, 2819, 3109, 3547, 3911}; for (int i = 0; i < 8; ++i) { rv_[i].assign((size_t)(len[i] * sr / 48000 * 1.35), 0.f); rw_[i] = 0; rs_[i] = 0; } }

    // ---- from the app's thread ----
    struct Cmd { char op; int a = 0, b = 0, c = 0, d = 0; float f = 0; Step s; std::shared_ptr<Clip> clip; };
    void send(Cmd c) { std::lock_guard<std::mutex> g(mu_); trash_.clear(); if (queue_.size() < 16384) queue_.push_back(std::move(c)); }
    void now(Cmd c) { apply(c); }                                         // the same, from the sound card's thread: no wait, no lock
    // Follows another sequencer (the MPC): call before every process(). beats: where it is, in quarter notes from the start of the song.
    void follow(bool on, double beats, double bpm)
    {
        bpm_ = clamp((float)bpm, 20, 300); hosted_ = true;
        if (!on) { if (playing_) { Cmd c{}; c.op = 't'; apply(c); } return; }
        const double p = std::max(0., beats * 4), in = std::fmod(p, 16.); hostPos_ = p;
        if (playing_) { double d = in - pos_; d -= 16 * std::floor(d / 16 + .5); if (std::fabs(d) < .75) { pos_ += d; if (pos_ < 0) pos_ = 0; return; } }   // the same place, or a hair off
        Cmd c{}; c.op = 't'; c.a = 1; apply(c); pos_ = in; pat_ = patternAt((long)(p / 16)); for (auto& x : lane_) { x.next = (long)std::ceil(in - 1e-6); x.arpAt = in; }
    }
    static void cutEqual(Clip& c, int n) { chop::Snapshot t; chop::CutSpec k; k.count = n; chop::makeSlices(*c.s, k, 120, t); c.start = t.start; c.end = t.end; }

    // ---- the sound card's thread ----
    void process(float* out, int frames)                                  // interleaved stereo
    {
        for (int at = 0; at < frames;) { const int n = std::min(kChunk, frames - at); chunk(out + at * 2, n); at += n; }
    }

private:
    std::unique_ptr<Tables> tables_; std::vector<float> kits_[drums::kKits][drums::kSounds];
    std::shared_ptr<Clip> cell_[kLanes], mist_[kLanes]; const Clip *cellNow_[kLanes], *mistNow_[kLanes];
    std::mutex mu_; std::vector<Cmd> queue_; std::vector<std::shared_ptr<Clip>> trash_;
    float sr_ = 48000; Lane lane_[kLanes]; Voice v_[kVoices]; Rng rng_; uint32_t clock_ = 0; int ids_ = 0;
    double pos_ = 0; bool playing_ = false; float bpm_ = 148, pump_ = 0, duck_ = 0, gain_ = 1; int pat_ = 0, nextPat_ = 0, root_ = 9, scale_ = 0, sel_ = 0, chain_ = 0; float lim_ = 1; int scopeAt_ = 0, scopeSkip_ = 0;
    bool hosted_ = false; double hostPos_ = 0;
    int patternAt(long bar) const { if (!chain_) return nextPat_; int n = 0; for (int i = 0; i < 4; ++i) n += chain_ >> i & 1; int k = (int)(bar % n); for (int i = 0; i < 4; ++i) if (chain_ >> i & 1 && !k--) return i; return 0; }
    std::vector<float> dl_, dr_, ch_, rv_[8]; size_t dw_ = 0, cw_ = 0, rw_[8] = {}; float rs_[8] = {}, dlp_ = 0, drp_ = 0, chPh_ = 0;

    // ---- notes ----
    static const std::vector<int>& scaleOf(int i)
    {
        static const std::vector<int> s[8] = {{0, 2, 3, 5, 7, 8, 10}, {0, 2, 4, 5, 7, 9, 11}, {0, 2, 3, 5, 7, 9, 10}, {0, 1, 3, 5, 7, 8, 10}, {0, 2, 4, 6, 7, 9, 11}, {0, 2, 3, 5, 7, 8, 11}, {0, 3, 5, 7, 10}, {0, 2, 4, 7, 9}};
        return s[i & 7];
    }
    float note(const Lane& l, int deg, int semi = 0) const               // semi: how far a played key is above the scale's note
    {
        const auto& s = scaleOf(scale_); const int n = (int)s.size(), o = deg >= 0 ? deg / n : -((n - 1 - deg) / n);
        return (float)(48 + root_ + s[(size_t)(deg - o * n)] + 12 * (o + (int)std::lround(l.p[pOctave])) + semi);
    }
    int eng(int i) const { return (int)std::lround(lane_[i].p[pEngine]); }
    Voice& grab(int lane)
    {
        int mine = 0; Voice *old = nullptr, *freeV = nullptr, *any = &v_[0]; auto worse = [](const Voice& a, const Voice& b) { return a.gate != b.gate ? !a.gate : a.age > b.age; };
        for (auto& v : v_) { if (!v.on) { if (!freeV) freeV = &v; continue; } if (worse(v, *any)) any = &v; if (v.lane == lane) { ++mine; if (!old || worse(v, *old)) old = &v; } }
        Voice& v = mine >= kPerLane ? *old : freeV ? *freeV : *any; auto keep = std::move(v.line); v = Voice(); v.line = std::move(keep); v.on = true; v.lane = lane; v.id = ++ids_; v.born = clock_; return v;
    }
    int start(int li, float midi, float vel)
    {
        Lane& l = lane_[li]; const int e = eng(li); float from = midi;
        if (l.p[pGlide] > .01f) { uint32_t best = 0; for (auto& v : v_) if (v.on && v.lane == li && v.born >= best) { best = v.born; from = v.to; } }
        Voice& v = grab(li); v.eng = e; v.midi = from; v.to = midi; v.vel = vel; v.gate = true; for (auto& p : v.ph) p = rng_.f();
        if (e == ePrism) for (auto& p : v.ph) p = 0;
        if (e == eWire) { std::fill(v.line.begin(), v.line.end(), 0.f); const float per = sr_ / hz(midi); const int n = std::min(4000, (int)per + 1), pick = std::max(1, (int)(per * (.08f + .4f * l.p[pB]))); float q = 0; for (int i = 0; i < n; ++i) { q += (.25f + .7f * l.p[pCut]) * (rng_.n() - q); v.line[(size_t)i] = q; } for (int i = n - 1; i >= pick; --i) v.line[(size_t)i] -= v.line[(size_t)(i - pick)]; float dc = 0; for (int i = 0; i < n; ++i) dc += v.line[(size_t)i]; dc /= (float)n; for (int i = 0; i < n; ++i) v.line[(size_t)i] = (v.line[(size_t)i] - dc) * .9f; v.write = n; }
        if (e == eMist) v.head = rng_.f() * .3f;
        hits.fetch_add(1, std::memory_order_relaxed); return v.id;
    }
    void startSlice(int li, int slice, float semis, bool rev, float vel, int id2 = -1)
    {
        Lane& l = lane_[li]; const Clip& c = *cellNow_[li]; if (c.start.empty()) return; const int n = (int)c.start.size(); slice = ((slice % n) + n) % n;
        for (auto& o : v_) if (o.on && o.lane == li) { o.gate = false; o.killed = true; }
        Voice& v = grab(li); v.eng = eCell; v.gate = true; v.vel = vel; v.midi = v.to = 60; v.row = id2; v.inc = std::exp2((double)semis / 12.0) * c.s->sr / sr_; v.rev = rev;
        const double a = c.start[(size_t)slice], b = c.end[(size_t)slice]; v.from = a + (b - a) * .9 * l.p[pA]; v.until = b; v.pos = rev ? b - 2 : v.from; hits.fetch_add(1, std::memory_order_relaxed);
    }
    void hit(int li, int row, float vel)
    {
        if (row < 0 || row > 7) return; Lane& l = lane_[li];
        if (row == 3 || row == 4) for (auto& o : v_) if (o.on && o.lane == li && (o.row == 3 || o.row == 4)) o.killed = true;
        Voice& v = grab(li); v.eng = eDrums; v.gate = true; v.vel = vel; v.row = row; v.kit = (int)clamp(std::round(l.p[pKit]), 0, 3); v.inc = std::exp2((l.p[pA] - .5f) * 24 / 12.f) * 44100.0 / sr_; if (row == 0) duck_ = 1; hits.fetch_add(1, std::memory_order_relaxed);
    }
    void stopId(int id) { for (auto& v : v_) if (v.on && v.id == id) v.gate = false; }
    void offAt(Lane& l, int id, double at) { if (l.nOff == 32) { stopId(l.off[0].id); std::copy(l.off + 1, l.off + 32, l.off); --l.nOff; } l.off[l.nOff++] = {id, at}; }
    static int chordOf(int kind, int* o) { static const int n[6] = {1, 2, 3, 4, 5, 3}, d[6][5] = {{0}, {0, 4}, {0, 2, 4}, {0, 2, 4, 6}, {0, 2, 4, 6, 8}, {0, 3, 4}}; kind = kind < 0 ? 0 : kind > 5 ? 5 : kind; std::copy(d[kind], d[kind] + n[kind], o); return n[kind]; }

    // key: which button holds it (-1 from the sequencer, which gives a length instead)
    void press(int li, int deg, int key, float vel, double len, int semi = 0)
    {
        Lane& l = lane_[li]; const int e = eng(li);
        if (e == eDrums) { hit(li, deg, vel); return; }
        if (e == eCell) { startSlice(li, deg, 0, false, vel, key); return; }
        int ch[5]; const int n = chordOf((int)std::lround(l.p[pChord]), ch);
        const bool first = l.nHeld == 0; const int arp = (int)std::lround(l.p[pArp]);
        for (int i = 0; i < n && l.nHeld < 24; ++i) l.held[l.nHeld++] = {deg + ch[i], key, key < 0, pos_ + len, vel, semi};
        if (arp == aOff) { for (int i = 0; i < n; ++i) { const int id = start(li, note(l, deg + ch[i], semi), vel * (n > 2 ? .8f : 1.f)); if (key < 0) offAt(l, id, pos_ + len); else for (auto& v : v_) if (v.on && v.id == id) v.row = 100 + key; } }
        else if (first) { l.arpAt = pos_; l.arpK = 0; }
    }
    void release(int li, int key)
    {
        Lane& l = lane_[li]; for (int i = 0; i < l.nHeld;) if (l.held[i].key == key) l.held[i] = l.held[--l.nHeld]; else ++i;
        for (auto& v : v_) if (v.on && v.lane == li && ((v.row == 100 + key && v.eng < eCell) || (v.eng == eCell && v.row == key))) v.gate = false;
    }
    void silence(int li) { Lane& l = lane_[li]; l.nHeld = l.nOff = l.nLater = 0; l.chipId = -1; for (auto& v : v_) if (v.on && v.lane == li) { v.gate = false; v.killed = true; } }
    static double arpStep(float r) { static const double s[7] = {4, 2, 4.0 / 3, 1, 2.0 / 3, .5, .25}; return s[(int)clamp(r * 6.99f, 0, 6)]; }

    void fire(int li, long k, double when)
    {
        Lane& l = lane_[li]; const int s = (int)(k & 15);
        if (eng(li) == eDrums) {
            for (int r = 0; r < 8; ++r) { const int h = l.beat[pat_][(size_t)r][(size_t)s]; if (!h) continue; hit(li, r, h == drums::loud ? 1.f : .72f); if (h == drums::roll) for (int q = 1; q < 3; ++q) if (l.nLater < 16) l.later[l.nLater++] = {when + q / 3.0, 0, r, .6f + .12f * (float)q, 0, false}; }
            return;
        }
        const Step& st = l.step[pat_][s]; if (!st.n) return; const float vel = (float)st.vel / 127.f;
        if (eng(li) == eCell) { startSlice(li, st.deg[0], st.pit, st.rev, vel, -2); for (int q = 1; q < st.reps; ++q) if (l.nLater < 16) l.later[l.nLater++] = {when + (double)q / st.reps, 1, st.deg[0], vel, st.pit, st.rev}; offAt(l, ids_, when + st.len - .02); return; }
        for (int i = 0; i < st.n; ++i) press(li, st.deg[i], -1, vel, st.len - .1);
    }
    void tick(int li)
    {
        Lane& l = lane_[li];
        if (playing_) while (true) { const double t = (double)l.next + ((l.next & 1) ? l.p[pSwing] * .5 : 0); if (pos_ < t) break; fire(li, l.next, t); ++l.next; }
        for (int i = 0; i < l.nLater;) if (pos_ >= l.later[i].at) { const auto x = l.later[i]; l.later[i] = l.later[--l.nLater]; if (x.kind == 0) hit(li, x.a, x.vel); else { startSlice(li, x.a, (float)x.b, x.rev, x.vel, -2); offAt(l, ids_, x.at + .95); } } else ++i;
        for (int i = 0; i < l.nOff;) if (pos_ >= l.off[i].at) { stopId(l.off[i].id); l.off[i] = l.off[--l.nOff]; } else ++i;
        for (int i = 0; i < l.nHeld;) if (l.held[i].seq && pos_ >= l.held[i].off) { for (int j = i; j + 1 < l.nHeld; ++j) l.held[j] = l.held[j + 1]; --l.nHeld; } else ++i;
        const int arp = (int)std::lround(l.p[pArp]), e = eng(li);
        if (arp == aOff || !l.nHeld || e >= eCell) { if (l.chipId >= 0) { stopId(l.chipId); l.chipId = -1; } return; }
        int d[24]; const int n = l.nHeld; for (int i = 0; i < n; ++i) d[i] = l.held[i].deg * 16 + l.held[i].semi; std::sort(d, d + n); const int uniq = (int)(std::unique(d, d + n) - d), oct = 1 + (int)(l.p[pOct] * 3.99f), size = (int)scaleOf(scale_).size(), all = uniq * oct;
        auto nth = [&](int k) { const int x = d[k % uniq], semi = x & 15; return note(l, (x - semi) / 16 + size * (k / uniq), semi); };
        if (arp == aChip) {                                               // the console trick: one held voice that flicks through the chord
            const double rate = 14 + 46 * l.p[pRate]; Voice* v = nullptr; for (auto& x : v_) if (x.on && x.id == l.chipId && x.gate) v = &x;
            if (!v) { l.chipPh = 0; l.chipId = start(li, nth(0), l.held[0].vel); for (auto& x : v_) if (x.on && x.id == l.chipId) v = &x; } else l.chipPh += rate * kChunk / sr_;
            if (v) { v->to = nth((int)l.chipPh % all); v->midi = v->to; } return;
        }
        if (l.chipId >= 0) { stopId(l.chipId); l.chipId = -1; }
        const double st = arpStep(l.p[pRate]); if (pos_ < l.arpAt) return; if (pos_ - l.arpAt > st * 2) l.arpAt = pos_;
        const int k = l.arpK++; int i = 0; const int bounce = std::max(1, all * 2 - 2), b = k % bounce;
        switch (arp) { case aDown: i = all - 1 - k % all; break; case aUpDown: i = b < all ? b : bounce - b; break; case aRandom: i = (int)(rng_.f() * (float)all) % all; break; default: i = k % all; }
        const int id = start(li, nth(i), l.held[0].vel * (k % 4 == 0 ? 1.f : .82f)); offAt(l, id, l.arpAt + st * (.08 + .9 * l.p[pGate])); l.arpAt += st;
    }

    void apply(Cmd& c)
    {
        const int li = c.a & 7; Lane& l = lane_[li];
        switch (c.op) {
            case 'p': if (c.b >= 0 && c.b < kParams) { const float was = l.want[c.b]; l.want[c.b] = c.f; if (c.b >= pArp) { l.p[c.b] = c.f; if (c.b == pEngine && was != c.f) silence(li); if (c.b == pArp && was != c.f) { l.nHeld = 0; for (auto& v : v_) if (v.on && v.lane == li) v.gate = false; } } } break;
            case 's': l.step[c.b & 3][c.c & 15] = c.s; break;
            case 'd': l.beat[c.b & 3][(size_t)(c.c >> 4 & 7)][(size_t)(c.c & 15)] = (uint8_t)(c.d & 3); break;
            case 'w': for (auto& s : l.step[c.b & 3]) s = Step(); l.beat[c.b & 3] = {}; break;
            case 'k': { Lane& q = lane_[sel_]; if (c.b) press(sel_, c.a + (eng(sel_) >= eCell ? c.d : 0), c.a, c.f, 0); else for (int i = 0; i < kLanes; ++i) release(i, c.a); (void)q; break; }
            case 'n': if (c.d) press(li, c.b, c.c, c.f, 0); else release(li, c.c); break;
            case 'm': { const auto& q = scaleOf(scale_); const int x = c.b - 48 - root_, o = (int)std::floor(x / 12.f), in = x - 12 * o; int i = (int)q.size() - 1; while (i && q[(size_t)i] > in) --i;   // a piano key: the scale's note below it, and how far above that
                if (c.d) press(li, i + o * (int)q.size(), c.c, c.f, 0, in - q[(size_t)i]); else release(li, c.c); break; }
            case 't': playing_ = c.a; if (playing_) { pos_ = 0; pat_ = nextPat_; for (auto& x : lane_) { x.next = 0; x.arpAt = 0; x.nLater = x.nOff = 0; } for (int i = 0; i < kLanes; ++i) silence(i); } else for (int i = 0; i < kLanes; ++i) { Lane& x = lane_[i]; x.nLater = 0; x.nHeld = 0; for (int j = 0; j < x.nOff; ++j) stopId(x.off[j].id); x.nOff = 0; for (auto& v : v_) if (v.on && v.lane == i) v.gate = false; } break;
            case 'q': nextPat_ = c.a & 3; if (!playing_) pat_ = nextPat_; break;
            case 'c': chain_ = c.a & 15; break;
            case 'b': if (!hosted_) bpm_ = clamp(c.f, 40, 240); break;
            case 'y': root_ = ((c.a % 12) + 12) % 12; scale_ = c.b & 7; break;
            case 'l': sel_ = li; break;
            case 'u': pump_ = clamp(c.f, 0, 1); break;
            case 'g': gain_ = clamp(c.f, 0, 1.5f); break;
            case 'x': for (int i = 0; i < kLanes; ++i) silence(i); break;
            case 'S': { silence(li); for (auto& v : v_) if (v.lane == li) v.on = false; auto& at = c.b ? mist_[li] : cell_[li]; trash_.push_back(std::move(at)); at = std::move(c.clip); (c.b ? mistNow_ : cellNow_)[li] = at.get(); break; }
        }
    }

    // ---- sound ----
    void svf(Svf& s, float g, float k, float in, float& lp, float& bp) const { const float a1 = 1 / (1 + g * (g + k)), a2 = g * a1, a3 = g * a2, v3 = in - s.b, v1 = a1 * s.a + a2 * v3, v2 = s.b + a2 * s.a + a3 * v3; s.a = 2 * v1 - s.a; s.b = 2 * v2 - s.b; lp = v2; bp = v1; }

    void osc(Voice& v, const Lane& l, float f, float* L, float* R, int n)
    {
        const float a = l.p[pA], b = l.p[pB], d0 = f / sr_, t = (float)v.age / sr_;
        switch (v.eng) {
        case eHalo: {
            const float un = 1 + b * 6; const int N = (int)std::ceil(un - .001f); const float sp = a * a * .035f + .0004f, g = .34f / std::sqrt(un);
            for (int k = 0; k < N; ++k) { const float pos = N > 1 ? 2.f * (float)k / (float)(N - 1) - 1 : 0, d = std::min(.45f, d0 * (1 + pos * sp)), w = g * std::min(1.f, un - (float)k), pn = N > 1 ? (k & 1 ? 1 : -1) * (.25f + .55f * std::fabs(pos)) : 0, gl = w * (1 - pn), gr = w * (1 + pn); float p = v.ph[k];
                for (int i = 0; i < n; ++i) { const float s = 2 * p - 1 - blep(p, d); L[i] += s * gl; R[i] += s * gr; p += d; if (p >= 1) p -= 1; } v.ph[k] = p; }
            float p = v.ph[7]; const float d = d0 * .5f; for (int i = 0; i < n; ++i) { const float s = .3f * fastTanh(1.6f * sine(p)); L[i] += s; R[i] += s; p += d; if (p >= 1) p -= 1; } v.ph[7] = p; break; }
        case ePrism: {                                                    // three pairs of operators; the last pair is the short tine
            static const float rt[12] = {.5f, 1, 1.5f, 2, 3, 3.5f, 4, 5, 7, 9, 11, 14}; const float r = rt[(int)clamp(a * 11.99f, 0, 11)], dec = .15f + 2.5f * l.p[pDec] * l.p[pDec], ix = (b * b * 2.2f + b * .3f) * std::min(1.f, 6000.f / (f * (1 + r))), e1 = ix * (.25f + .75f * std::exp(-t / dec)), e2 = ix * .7f * (.3f + .7f * std::exp(-t / (dec * .5f))), e3 = .5f * b * std::exp(-t * 14), am = .5f + .5f * std::exp(-t / dec);
            float* q = v.ph; for (int i = 0; i < n; ++i) { v.x[0] = sine(q[0] + v.x[0] * .06f * b); const float m2 = sine(q[2]), m3 = sine(q[4]); const float c1 = sine(q[1] + e1 * v.x[0]), c2 = sine(q[3] + e2 * m2), c3 = sine(q[5] + e3 * m3); L[i] += .42f * c1 + (.28f * c2 + .16f * c3 * e3 * 3) * am; R[i] += .42f * c1 - (.2f * c2 - .16f * c3 * e3 * 3) * am + .1f * c2;
                q[0] += d0 * r; q[1] += d0; q[2] += d0 * 1.0f; q[3] += d0 * 2.003f; q[4] += std::min(.4f, d0 * 14); q[5] += d0 * 1.002f; for (int k = 0; k < 6; ++k) if (q[k] >= 1) q[k] -= std::floor(q[k]); } break; }
        case eDrift: {
            const float pos = clamp(a + .11f * sine(t * .23f + v.ph[6]) + .06f * std::exp(-t * 3), 0, 1) * 14.999f; const int fr = (int)pos; const float mx = pos - (float)fr; int m = 0; while (m < 9 && (512 >> m) * d0 * (1 + b) > .48f) ++m;
            const float *w0 = tables_->at(fr, m), *w1 = tables_->at(fr + 1, m), bend = b * .42f;
            for (int c = 0; c < 2; ++c) { float p = v.ph[c]; const float d = d0 * (c ? 1.0024f : .9976f); float* o = c ? R : L, *u = c ? L : R; for (int i = 0; i < n; ++i) { const float k = .5f - bend, z = p < k ? p * .5f / k : .5f + (p - k) * .5f / (1 - k), x = z * 2048; const int j = std::min(2047, (int)x); const float fx = x - (float)j, s0 = w0[j] + (w0[j + 1] - w0[j]) * fx, s1 = w1[j] + (w1[j + 1] - w1[j]) * fx, s = (s0 + (s1 - s0) * mx) * .5f; o[i] += s; u[i] += s * .35f; p += d; if (p >= 1) p -= 1; } v.ph[c] = p; } break; }
        case eBitboy: {
            const int w = (int)clamp(a * 4.99f, 0, 4); static const float duty[5] = {.5f, .5f, .25f, .125f, .06f}; const float du = duty[w], q = std::exp2(5.f - 3.5f * b), hold = 1 + b * b * 14, d = std::min(.45f, d0); float p = v.ph[0];
            for (int i = 0; i < n; ++i) { float s; if (w == 0) { s = 4 * std::fabs(p - .5f) - 1; s = std::floor(s * 7.5f + .5f) / 7.5f * 1.1f; } else { float p2 = p + 1 - du; if (p2 >= 1) p2 -= 1; s = (p < du ? 1.f : -1.f) + blep(p, d) - blep(p2, d); s = (s - (2 * du - 1)) * .55f; }
                v.x[1] += 1; if (v.x[1] >= hold) { v.x[1] -= hold; v.x[0] = b > .02f ? std::floor(s * q + .5f) / q : s; } const float o = .62f * v.x[0]; L[i] += o; R[i] += o; p += d; if (p >= 1) p -= 1; } v.ph[0] = p; break; }
        case eWire: {
            const float per = sr_ / f, bright = .12f + .86f * (1 - a) * (1 - a), damp = std::pow(.001f, 1 / (f * (.35f + 5.5f * l.p[pDec] + 2 * a))), bow = l.p[pSus] * l.p[pSus] * .09f * (v.gate ? 1.f : 0.f), lag = 1 - (1 - bright) * .9f, dl = std::max(2.f, per - (1 - lag) / lag);
            for (int i = 0; i < n; ++i) { float rp = (float)v.write - dl; while (rp < 0) rp += 4096; const int j = (int)rp; const float fx = rp - (float)j, y = v.line[(size_t)(j & 4095)] + (v.line[(size_t)((j + 1) & 4095)] - v.line[(size_t)(j & 4095)]) * fx; v.lp += lag * (y - v.lp); v.last = .995f * v.last + bow * rng_.n() * .1f; const float in = fastTanh(v.lp * damp + v.last * bow * 4 + bow * .25f * rng_.n()); v.line[(size_t)v.write] = in; v.write = (v.write + 1) & 4095;
                float lo, bp; svf(v.form[0], std::tan(kPi * 190 / sr_), .5f, y, lo, bp); float lo2, bp2; svf(v.form[1], std::tan(kPi * 430 / sr_), .4f, y, lo2, bp2); const float bo = l.p[pB], o = y * (1.f - .25f * bo) + (bp + bp2 * .7f) * bo * .5f; L[i] += 2 * o; R[i] += 2 * (o * (1.f - .3f * bo) + bp2 * bo * .3f); } break; }
        case eMist: {
            const Clip& c = *mistNow_[v.lane]; const auto& S = *c.s; const float N = (float)S.frames(); if (N < 100) break; const float len = (.025f + .4f * a * a) * sr_, rate = (float)(std::exp2((v.midi - 60) / 12.f) * S.sr / sr_); v.head += (float)n * .12f / N * (float)S.sr / sr_; if (v.head > 1) v.head -= 1; v.nextGrain -= (float)n;
            if (v.nextGrain <= 0) { v.nextGrain += len / 3.6f; if (v.nextGrain < 0) v.nextGrain = 0; for (auto& g : v.g) if (!g.on) { g.on = true; g.age = 0; g.len = len * (.8f + .4f * rng_.f()); g.inc = rate * (rng_.f() < b * .25f ? 2.f : 1.f) * (1 + b * .006f * rng_.n()); g.at = clamp(v.head + b * .35f * rng_.n(), 0, .97f) * N; g.pan = .5f + rng_.n() * (.15f + .35f * b); break; } }
            for (auto& g : v.g) if (g.on) { const float gl = 1.1f * std::sqrt(1 - g.pan), gr = 1.1f * std::sqrt(g.pan); for (int i = 0; i < n; ++i) { const size_t j = (size_t)g.at; if (j + 1 >= S.L.size() || g.age >= g.len) { g.on = false; break; } const float fx = g.at - (float)j, w = .5f - .5f * sine(g.age / g.len + .25f); L[i] += w * gl * (S.L[j] + (S.L[j + 1] - S.L[j]) * fx); R[i] += w * gr * (S.R[j] + (S.R[j + 1] - S.R[j]) * fx); g.at += g.inc; g.age += 1; } } break; }
        case eChoir: {
            static const float F[5][4] = {{800, 1150, 2900, 3900}, {400, 1600, 2700, 3300}, {300, 2000, 2900, 3500}, {450, 800, 2830, 3500}, {325, 700, 2700, 3500}}, G[5][4] = {{1, .63f, .1f, .1f}, {1, .28f, .2f, .14f}, {1, .35f, .3f, .2f}, {1, .5f, .15f, .1f}, {1, .25f, .06f, .04f}};
            const float pos = clamp(a + .03f * sine(t * .4f + v.ph[6]), 0, 1) * 3.999f; const int j = (int)pos; const float m = pos - (float)j, up = v.midi > 60 ? 1 + (v.midi - 60) * .006f : 1; const float up2 = (1 + .9f * std::min(1.f, a * 2)) * (1 + .8f * b); float g[4], am[4]; for (int k = 0; k < 4; ++k) { g[k] = std::tan(kPi * std::min(.45f, up * (F[j][k] + (F[j + 1][k] - F[j][k]) * m) / sr_)); am[k] = G[j][k] + (G[j + 1][k] - G[j][k]) * m; }
            for (int c = 0; c < 2; ++c) { float *o = c ? R : L, p = v.ph[c], p2 = v.ph[c + 2]; const float vib = .0035f * sine(t * (c ? 5.1f : 4.7f)) * std::min(1.f, t * 2), d = d0 * (1 + vib + (c ? .003f : -.003f)), e = d0 * (1 - vib + (c ? -.006f : .006f)); for (int i = 0; i < n; ++i) { const float x = (.5f * (2 * p - 1 - blep(p, d)) + .5f * (2 * p2 - 1 - blep(p2, e))) * (1 - .7f * b) + b * .8f * rng_.n(); float s = x * .05f; for (int k = 0; k < 4; ++k) { float lo, bp; svf(v.form[c * 4 + k], g[k], .11f + .03f * (float)k, x, lo, bp); s += bp * am[k] * .26f; } o[i] += s * up2; p += d; if (p >= 1) p -= 1; p2 += e; if (p2 >= 1) p2 -= 1; } v.ph[c] = p; v.ph[c + 2] = p2; } break; }
        case eCell: {
            const auto& S = *cellNow_[v.lane]->s; const double size = (double)S.frames() - 2, fade = .003 * S.sr; const float fall = std::exp(-b * b * 40 / sr_);
            for (int i = 0; i < n; ++i) { if (v.pos < v.from || v.pos >= v.until - 1 || v.pos >= size) { v.on = false; break; } const size_t j = (size_t)v.pos; const float fx = (float)(v.pos - (double)j), ed = v.decay * (v.rev ? std::min(1.f, (float)((v.pos - v.from) / fade)) : std::min(1.f, (float)((v.until - v.pos) / fade))); v.decay *= fall; L[i] += ed * (S.L[j] + (S.L[j + 1] - S.L[j]) * fx); R[i] += ed * (S.R[j] + (S.R[j + 1] - S.R[j]) * fx); v.pos += v.rev ? -v.inc : v.inc; } break; }
        case eDrums: {
            static const float pan[8] = {0, 0, 0, .16f, -.16f, -.2f, -.28f, .32f}; const auto& w = kits_[v.kit][v.row]; const float q = std::exp(-(1 - b) * (1 - b) * 28 / sr_), pn = pan[v.row];
            for (int i = 0; i < n; ++i) { const size_t j = (size_t)v.pos; if (j + 1 >= w.size() || v.decay < 1e-3f) { v.on = false; break; } const float s = (w[j] + (w[j + 1] - w[j]) * (float)(v.pos - (double)j)) * v.decay; L[i] += s * (1 - pn); R[i] += s * (1 + pn); v.pos += v.inc; v.decay *= q; } break; }
        }
    }
    void voice(Voice& v, const Lane& l, float* OL, float* OR, int n)
    {
        float L[kChunk] = {}, R[kChunk] = {}; const float t = (float)n / sr_;
        if (v.eng < eCell) { const float gl = l.p[pGlide]; if (gl > .01f) v.midi += (v.to - v.midi) * (1 - std::exp(-t / (.004f + .25f * gl * gl))); else v.midi = v.to; }
        const float vib = l.p[pVib] * .5f * sine((float)v.age / sr_ * 5.6f) * std::min(1.f, (float)v.age / sr_ * 3), f = std::min(sr_ * .4f, hz(v.midi + vib)); osc(v, l, f, L, R, n);
        // loudness
        float to = 0, k; const float at = .0015f + 1.8f * l.p[pAtt] * l.p[pAtt] * l.p[pAtt], de = .012f + 2.5f * l.p[pDec] * l.p[pDec], re = .006f + 2.5f * l.p[pRel] * l.p[pRel] * l.p[pRel]; const bool plain = v.eng >= eCell;
        const float was = v.env; if (v.killed) { k = .0025f; } else if (!v.gate) { k = plain ? (v.eng == eDrums ? 9 : .012f) : re; if (v.eng == eDrums) to = 1; } else if (plain) { to = 1; k = .0006f; } else if (v.rising) { to = 1.25f; k = at * .62f; } else { to = v.eng == eWire ? 1 : l.p[pSus]; k = de; }
        v.env += (to - v.env) * (1 - std::exp(-t / k)); if (v.rising && v.env >= 1) { v.env = 1; v.rising = false; } if ((!v.gate || v.killed) && v.env < 4e-4f) v.on = false; if (v.gate && !v.rising && !plain && v.env < 2e-4f) v.on = false;
        // filter
        const bool filt = v.eng != eDrums; float g = 0, q = 0; if (filt) { const float fe = (l.p[pFenv] - .5f) * 2, fenv = std::exp(-(float)v.age / sr_ / de), oc = l.p[pCut] * 9.6f + fe * fenv * 5 + (v.midi - 60) / 36.f; g = std::tan(kPi * clamp(30 * std::exp2(oc), 25, sr_ * .44f) / sr_); q = 1.6f - 1.5f * l.p[pRes]; }
        const float amp = .3f * (.35f + .65f * v.vel) * (plain ? 1.9f : 1), da = (v.env - was) / (float)n, comp = 1 - .25f * l.p[pRes]; float e = was;
        for (int i = 0; i < n; ++i) { e += da; float a = L[i], b = R[i], bp; if (filt) { svf(v.fl, g, q, a, a, bp); svf(v.fr, g, q, b, b, bp); } OL[i] += a * e * amp * comp; OR[i] += b * e * amp * comp; }
        v.age += (uint32_t)n;
    }
    void chunk(float* out, int n)
    {
        if (mu_.try_lock()) { for (auto& c : queue_) apply(c); queue_.clear(); mu_.unlock(); }
        clock_ += 1; const double adv = (double)n * bpm_ * 4 / 60 / sr_;
        if (playing_ && pos_ >= 16) { pos_ -= 16; for (auto& l : lane_) { l.next -= 16; l.arpAt -= 16; for (int i = 0; i < l.nOff; ++i) l.off[i].at -= 16; for (int i = 0; i < l.nLater; ++i) l.later[i].at -= 16; for (int i = 0; i < l.nHeld; ++i) l.held[i].off -= 16; }
            if (hosted_) nextPat_ = chain_ ? patternAt(std::lround(hostPos_ / 16)) : nextPat_;
            else if (chain_) { for (int i = 1; i <= 4; ++i) { const int c = (pat_ + i) & 3; if (chain_ >> c & 1) { nextPat_ = c; break; } } } pat_ = nextPat_; }
        for (int i = 0; i < kLanes; ++i) { Lane& l = lane_[i]; for (int k = 0; k < pArp; ++k) l.p[k] += (l.want[k] - l.p[k]) * .12f; tick(i); }
        float ML[kChunk] = {}, MR[kChunk] = {}, CS[kChunk] = {}, DL[kChunk] = {}, DR[kChunk] = {}, RL[kChunk] = {}, RR[kChunk] = {}; const float dk = 1 - pump_ * .85f * duck_; duck_ *= std::exp(-(float)n / sr_ / .11f);
        for (int li = 0; li < kLanes; ++li) {
            Lane& l = lane_[li]; float L[kChunk] = {}, R[kChunk] = {}; bool any = false; for (auto& v : v_) if (v.on && v.lane == li) { voice(v, l, L, R, n); any = true; }
            if (!any) { level[li].store(level[li].load(std::memory_order_relaxed) * .94f, std::memory_order_relaxed); if (li == sel_) snap(L, R, n); continue; }
            const bool dr = eng(li) == eDrums; if (dr && l.p[pCut] < .985f) { const float g = std::tan(kPi * clamp(30 * std::exp2(l.p[pCut] * 9.6f), 25, sr_ * .44f) / sr_), q = 1.6f - 1.4f * l.p[pRes]; float bp; for (int i = 0; i < n; ++i) { svf(l.fl, g, q, L[i], L[i], bp); svf(l.fr, g, q, R[i], R[i], bp); } }
            const float d = l.p[pDrive], pre = 1 + d * d * 18, post = 1 / (1 + d * d * 5 + d * 1.2f), lv = l.p[pLevel] * l.p[pLevel] * 1.9f * (l.p[pMute] > .5f ? 0.f : 1.f) * (dr ? 1 : dk), gl = lv * std::min(1.f, 2 * (1 - l.p[pPan])), gr = lv * std::min(1.f, 2 * l.p[pPan]), c = l.p[pChorus], de = l.p[pDelay] * l.p[pDelay], rv = l.p[pReverb] * l.p[pReverb]; float top = 0;
            for (int i = 0; i < n; ++i) { float a = L[i], b = R[i]; if (d > .01f) { a = a + (fastTanh(a * pre * 1.6f) * 1.1f * post * 1.6f - a) * std::min(1.f, d * 4); b = b + (fastTanh(b * pre * 1.6f) * 1.1f * post * 1.6f - b) * std::min(1.f, d * 4); } L[i] = a; R[i] = b; a *= gl; b *= gr; top = std::max(top, std::max(std::fabs(a), std::fabs(b))); ML[i] += a; MR[i] += b; CS[i] += (a + b) * .5f * c; DL[i] += a * de; DR[i] += b * de; RL[i] += a * rv; RR[i] += b * rv; }
            level[li].store(std::max(top, level[li].load(std::memory_order_relaxed) * .94f), std::memory_order_relaxed); if (li == sel_) snap(L, R, n);
        }
        effects(ML, MR, CS, DL, DR, RL, RR, n); float top = 0;
        for (int i = 0; i < n; ++i) { float a = ML[i] * gain_, b = MR[i] * gain_; const float pk = std::max(std::fabs(a), std::fabs(b)), want = pk > .82f ? .82f / pk : 1; lim_ = want < lim_ ? lim_ + (want - lim_) * .35f : lim_ + (1 - lim_) * .00025f; a = soft(a * lim_); b = soft(b * lim_); out[i * 2] = a; out[i * 2 + 1] = b; top = std::max(top, std::max(std::fabs(a), std::fabs(b))); }
        master.store(std::max(top, master.load(std::memory_order_relaxed) * .95f), std::memory_order_relaxed);
        stepNow.store(playing_ ? (int)pos_ & 15 : -1, std::memory_order_relaxed); patNow.store(pat_, std::memory_order_relaxed); playingNow.store(playing_, std::memory_order_relaxed); posNow.store(pos_, std::memory_order_relaxed);
        hostPos_ += adv; if (!playing_ && pos_ > 1e6) { pos_ -= 1e6; for (auto& l : lane_) { l.arpAt -= 1e6; for (int i = 0; i < l.nOff; ++i) l.off[i].at -= 1e6; } } pos_ += adv;
    }
    static float soft(float x) { const float a = std::fabs(x); return a <= .8f ? x : std::copysign(.8f + .19f * std::tanh((a - .8f) / .19f), x); }
    void snap(const float* L, const float* R, int n) { for (int i = 0; i < n; ++i) if (++scopeSkip_ >= 4) { scopeSkip_ = 0; scope[(size_t)scopeAt_].store((L[i] + R[i]) * .5f, std::memory_order_relaxed); scopeAt_ = (scopeAt_ + 1) & 255; } }
    void effects(float* ML, float* MR, const float* CS, const float* DL, const float* DR, const float* RL, const float* RR, int n)
    {
        const size_t dN = dl_.size(), cN = ch_.size(), dt = (size_t)clamp(sr_ * 60 / bpm_ * .75f, 100, (float)dN - 2);
        for (int i = 0; i < n; ++i) {
            ch_[cw_] = CS[i]; chPh_ += .55f / sr_; if (chPh_ >= 1) chPh_ -= 1; float wet[2]; for (int c = 0; c < 2; ++c) { const float d = sr_ * (.012f + .0045f * sine(chPh_ + .25f * (float)c)); float p = (float)cw_ - d; if (p < 0) p += (float)cN; const size_t j = (size_t)p; const float fx = p - (float)j; wet[c] = ch_[j % cN] + (ch_[(j + 1) % cN] - ch_[j % cN]) * fx; } cw_ = (cw_ + 1) % cN;
            const size_t r = (dw_ + dN - dt) % dN; const float a = dl_[r], b = dr_[r]; dlp_ += .32f * (a - dlp_); drp_ += .32f * (b - drp_); dl_[dw_] = DL[i] + DR[i] * .3f + drp_ * .48f; dr_[dw_] = dlp_ * .92f + DR[i] * .3f; dw_ = (dw_ + 1) % dN;
            float x[8], sum = 0; for (int k = 0; k < 8; ++k) { const float y = rv_[k][rw_[k]]; rs_[k] += .42f * (y - rs_[k]); x[k] = rs_[k]; sum += x[k]; } sum *= .25f; const float il = RL[i] + a * .12f, ir = RR[i] + b * .12f; float wl = 0, wr = 0;
            for (int k = 0; k < 8; ++k) { rv_[k][rw_[k]] = ((k & 1) ? ir : il) * .5f + (x[k] - sum) * .86f; if (++rw_[k] >= rv_[k].size()) rw_[k] = 0; ((k & 1) ? wr : wl) += (k & 2) ? -x[k] : x[k]; }
            ML[i] += wet[0] * .9f + a * .8f + wl * .75f; MR[i] += wet[1] * .9f + b * .8f + wr * .75f;
        }
    }
};
} // namespace luma
