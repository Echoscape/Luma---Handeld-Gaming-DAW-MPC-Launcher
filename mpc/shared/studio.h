// studio.h - a Luma song and everything you can do to it. The launcher and the plugin both work on one of these.
// SPDX-License-Identifier: MIT, Copyright (c) 2026 ECHOSCAPE
//
// The handheld keeps its song in web/luma.js. This is the same song in C++, and its JSON is the same, so songs fit both.
// Not thread safe: the launcher uses it from one thread, the plugin behind a lock. The sound engine has its own queue.
#pragma once
#include "../../engine/luma.h"
#include "json.h"
#include "sounds_gen.h"
#include <random>

namespace luma {
static const char* const kNoteNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char* const kScaleNames[8] = {"Minor", "Major", "Dorian", "Phrygian", "Lydian", "Harm min", "Min penta", "Maj penta"};
static const char* const kArpNames[6] = {"Off", "Up", "Down", "Up-Down", "Random", "Chip"};
static const char* const kChordNames[6] = {"1 note", "5th", "Triad", "7th", "9th", "Sus"};
static const char* const kRateNames[7] = {"1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32", "1/64"};
inline const std::vector<int>& scaleSteps(int i)
{
    static const std::vector<int> s[8] = {{0, 2, 3, 5, 7, 8, 10}, {0, 2, 4, 5, 7, 9, 11}, {0, 2, 3, 5, 7, 9, 10}, {0, 1, 3, 5, 7, 8, 10}, {0, 2, 4, 6, 7, 9, 11}, {0, 2, 3, 5, 7, 8, 11}, {0, 3, 5, 7, 10}, {0, 2, 4, 7, 9}}; return s[i & 7];
}

struct SongLane {
    int e = 0, i = 0, pack = -1, recipe = 0, cut = 16, groove = -1; float p[kParams] = {}; Step steps[kPatterns][kSteps]; drums::Grid beat[kPatterns] = {}; std::string smp[2];
    bool drum() const { return e == eDrums; } bool cell() const { return e == eCell; } bool synth() const { return e < eCell; }
};
struct Song { int bpm = 148, root = 9, scale = 0, chain = 0, pat = 0; float pump = .35f; SongLane lanes[kLanes]; };

inline void applySound(SongLane& l, int e, int i, bool keepMix)
{
    e = std::max(0, std::min(8, e)); i = std::max(0, std::min(data::kEngineInfo[e].sounds - 1, i)); const float lv = l.p[pLevel], mt = l.p[pMute], pn = l.p[pPan];
    l.e = e; l.i = i; std::copy(data::kSounds[e][i].p, data::kSounds[e][i].p + kParams, l.p); if (keepMix) { l.p[pLevel] = lv; l.p[pMute] = mt; l.p[pPan] = pn; }
}
inline Song blankSong()
{
    Song s; static const int start[kLanes][2] = {{8, 0}, {0, 1}, {3, 0}, {1, 0}, {0, 0}, {2, 0}, {6, 0}, {7, 0}}; for (int i = 0; i < kLanes; ++i) applySound(s.lanes[i], start[i][0], start[i][1], false); return s;
}

inline std::string toJson(const Song& s)
{
    using json::number; std::string o = "{\"v\":1,\"bpm\":" + number(s.bpm) + ",\"root\":" + number(s.root) + ",\"scale\":" + number(s.scale) + ",\"pump\":" + number(s.pump) + ",\"chain\":" + number(s.chain) + ",\"pat\":" + number(s.pat) + ",\"lanes\":[";
    for (int li = 0; li < kLanes; ++li) {
        const SongLane& l = s.lanes[li]; o += (li ? ",{\"e\":" : "{\"e\":") + number(l.e) + ",\"i\":" + number(l.i) + ",\"p\":["; for (int k = 0; k < kParams; ++k) o += (k ? "," : "") + number(k == pEngine ? l.e : l.p[k]);
        o += "],\"steps\":["; for (int pt = 0; pt < kPatterns; ++pt) { o += pt ? ",[" : "["; for (int i = 0; i < kSteps; ++i) { const Step& x = l.steps[pt][i]; if (i) o += ','; if (!x.n) { o += '0'; continue; } o += "{\"d\":["; for (int q = 0; q < x.n; ++q) o += (q ? "," : "") + number(x.deg[q]); o += "],\"l\":" + number(x.len) + ",\"v\":" + number(x.vel) + ",\"p\":" + number(x.pit) + ",\"r\":" + number(x.reps) + ",\"b\":" + number(x.rev) + "}"; } o += ']'; }
        o += "],\"beat\":["; for (int pt = 0; pt < kPatterns; ++pt) { o += pt ? ",[" : "["; for (int r = 0; r < 8; ++r) { o += r ? ",[" : "["; for (int i = 0; i < kSteps; ++i) { if (i) o += ','; o += (char)('0' + l.beat[pt][(size_t)r][(size_t)i]); } o += ']'; } o += ']'; }
        o += "],\"smp\":["; for (int k = 0; k < 2; ++k) o += std::string(k ? "," : "") + (l.smp[k].empty() ? "null" : json::quote(l.smp[k])); o += "],\"rec\":" + (l.pack < 0 ? std::string("null") : "[" + number(l.pack) + "," + number(l.recipe) + "]") + ",\"cut\":" + number(l.cut) + "}";
    }
    return o + "]}";
}
inline bool fromJson(const std::string& t, Song& out)                    // any number out of range is brought into it
{
    json::Value j; if (!json::Parser(t).parse(j) || j["v"].in(0, 0, 9) != 1 || j["lanes"].size() != (size_t)kLanes) return false;
    Song s; s.bpm = j["bpm"].in(148, 40, 240); s.root = j["root"].in(9, 0, 11); s.scale = j["scale"].in(0, 0, 7); s.chain = j["chain"].in(0, 0, 15); s.pat = j["pat"].in(0, 0, 3); s.pump = (float)j["pump"].num(.35, 0, 1);
    for (int li = 0; li < kLanes; ++li) {
        const auto& q = j["lanes"][(size_t)li]; SongLane& l = s.lanes[li]; const int e = q["e"].in(0, 0, 8); applySound(l, e, q["i"].in(0, 0, 7), false);
        for (int k = 0; k < kParams; ++k) { const double hi = k < pMute ? 1 : k == pMute ? 1 : k == pOctave ? 3 : k == pKit ? 3 : 5; l.p[k] = k == pEngine ? (float)e : (float)q["p"][(size_t)k].num(l.p[k], k == pOctave ? -3 : 0, hi); }
        for (int pt = 0; pt < kPatterns; ++pt) for (int i = 0; i < kSteps; ++i) {
            const auto& x = q["steps"][(size_t)pt][(size_t)i]; Step& st = l.steps[pt][i]; if (x.is(json::Value::Object)) { st.n = (uint8_t)std::min<size_t>(4, x["d"].size()); for (int k = 0; k < st.n; ++k) st.deg[k] = (int8_t)x["d"][(size_t)k].in(0, -60, 127); st.len = (uint8_t)x["l"].in(1, 1, 16); st.vel = (uint8_t)x["v"].in(100, 1, 127); st.pit = (int8_t)x["p"].in(0, -36, 36); st.reps = (uint8_t)x["r"].in(1, 1, 8); st.rev = x["b"].in(0, 0, 1); }
            for (int r = 0; r < 8; ++r) l.beat[pt][(size_t)r][(size_t)i] = (uint8_t)q["beat"][(size_t)pt][(size_t)r][(size_t)i].in(0, 0, 3);
        }
        for (int k = 0; k < 2; ++k) l.smp[k] = q["smp"][(size_t)k].s; l.cut = q["cut"].in(16, 0, 64); if (q["rec"].size() == 2) { l.pack = q["rec"][(size_t)0].in(0, 0, chop::recipes::kNumPacks - 1); l.recipe = q["rec"][(size_t)1].in(0, 0, chop::recipes::kPerPack - 1); }
    }
    out = s; return true;
}

// ---- songs to start from: every note is a step of the scale, so they stay in tune in any key --------------------------
struct Starter { const char* name; int bpm, root, scale, groove[2], sound[8][2], chord[4], bass, lead, bell; float pump; };
static const Starter kStarters[8] = {
    {"Neon Run",      150, 9, 0, {0, 0}, {{8, 3}, {0, 1}, {3, 0}, {1, 2}, {0, 0}, {2, 0}, {6, 0}, {2, 5}}, {0, 5, 2, 6}, 0, 0, 0, .4f},
    {"Soft Focus",     84, 3, 1, {2, 2}, {{8, 5}, {1, 4}, {6, 6}, {1, 0}, {1, 1}, {0, 5}, {6, 3}, {4, 1}}, {0, 5, 3, 4}, 1, 1, 1, .2f},
    {"Midnight Bus",  140, 5, 0, {5, 5}, {{8, 1}, {0, 7}, {2, 1}, {4, 6}, {2, 2}, {2, 0}, {5, 0}, {1, 0}}, {0, 3, 5, 4}, 2, 2, 1, .3f},
    {"Sugar Static",  160, 7, 1, {0, 4}, {{8, 6}, {3, 2}, {3, 3}, {3, 6}, {0, 2}, {3, 5}, {6, 1}, {2, 5}}, {3, 4, 2, 5}, 3, 3, 0, .35f},
    {"Glass Garden",   96, 2, 4, {3, 3}, {{8, 7}, {4, 4}, {4, 0}, {4, 7}, {1, 1}, {5, 0}, {4, 2}, {5, 3}}, {0, 1, 4, 5}, 1, 1, 2, .15f},
    {"Slow Orbit",    124, 10, 2, {6, 6}, {{8, 2}, {1, 4}, {2, 7}, {1, 0}, {2, 2}, {0, 5}, {5, 7}, {2, 5}}, {0, 3, 0, 4}, 0, 0, 2, .6f},
    {"Arcade Heart",  134, 4, 0, {4, 4}, {{8, 6}, {3, 2}, {3, 0}, {3, 3}, {3, 1}, {2, 0}, {6, 2}, {3, 6}}, {0, 5, 3, 6}, 3, 3, 0, .45f},
    {"Rain Room",      90, 11, 0, {7, 7}, {{8, 5}, {0, 1}, {4, 1}, {4, 7}, {1, 1}, {2, 0}, {6, 3}, {5, 1}}, {0, 2, 3, 4}, 2, 2, 1, .2f}};
inline Song starterSong(int n)
{
    const Starter& q = kStarters[n & 7]; Song s; s.bpm = q.bpm; s.root = q.root; s.scale = q.scale; s.pump = q.pump; s.chain = 3; static const float level[8] = {.8f, .72f, .52f, .5f, .5f, .42f, .4f, .42f}, pan[8] = {.5f, .5f, .42f, .6f, .5f, .5f, .5f, .36f};
    for (int i = 0; i < kLanes; ++i) { applySound(s.lanes[i], q.sound[i][0], q.sound[i][1], false); s.lanes[i].p[pLevel] = level[i]; s.lanes[i].p[pPan] = pan[i]; }
    const auto put = [&](int li, int pt, int at, int deg, int len, int vel) { Step& x = s.lanes[li].steps[pt][at]; x = Step(); x.n = 1; x.deg[0] = (int8_t)deg; x.len = (uint8_t)len; x.vel = (uint8_t)vel; };
    static const std::vector<int> bass[4] = {{0, 3, 6}, {0, 5}, {0, 7}, {0, 2, 4, 6}}; static const int lead[4][4][2] = {{{0, 4}, {3, 2}, {4, 7}, {6, 4}}, {{2, 4}, {4, 2}, {7, 0}, {-1, 0}}, {{0, 7}, {2, 4}, {5, 2}, {-1, 0}}, {{0, 2}, {2, 4}, {4, 7}, {6, 9}}}; static const int bell[3][3] = {{2, 5, 7}, {3, 6, -1}, {1, 4, 7}};
    for (int pt = 0; pt < 2; ++pt) {
        for (int r = 0; r < 8; ++r) for (int i = 0; i < kSteps; ++i) s.lanes[0].beat[pt][(size_t)r][(size_t)i] = data::kGrooves[q.groove[pt]].v[r][i];
        for (int h = 0; h < 2; ++h) {
            const int c = q.chord[pt * 2 + h], o = h * 8, low = c > 3 ? c - 7 : c; const auto& b = bass[q.bass]; for (size_t i = 0; i < b.size(); ++i) put(1, pt, o + b[i], low, (i + 1 < b.size() ? b[i + 1] : 8) - b[i], i ? 92 : 112);
            const bool arp = s.lanes[2].p[pArp] > .5f; if (arp) put(2, pt, o, low, 8, 96); else for (auto& x : lead[q.lead]) if (x[0] >= 0) put(2, pt, o + x[0], low + x[1], 2, 88 + x[0] * 3);
            for (int x : bell[q.bell]) if (x >= 0 && (pt || h)) put(3, pt, o + x, low + (x % 3 == 0 ? 4 : x % 3 == 1 ? 2 : 7), 2, 84);
            put(4, pt, o, low, q.bass == 3 ? 3 : 6, 90); if (q.bass == 3) put(4, pt, o + 4, low, 3, 80); put(5, pt, o, low, 8, 84); if (pt) put(6, pt, o, low, 7, 82); if (!pt && h) put(7, pt, o + 6, low + 4, 2, 80);
        }
    }
    return s;
}

class Studio {
public:
    Song song = blankSong(); int solo = -1; std::atomic<bool> changed{false}; Core core;
    std::shared_ptr<chop::Sample> sample[kLanes][2]; std::vector<uint32_t> cuts[kLanes];

    Studio() : rng_(std::random_device{}()) { built_[0] = demoLoop(); built_[1] = mistDefault(); for (auto& l : sample) { l[0] = built_[0]; l[1] = built_[1]; } for (int i = 0; i < kLanes; ++i) cutNow(i); sendAll(); }
    static std::shared_ptr<chop::Sample> demoLoop() { auto d = std::make_shared<chop::Sample>(); chop::makeDemo(*d); chop::analyse(*d); chop::measurePeaks(*d); return d; }
    bool builtIn(int li, int kind) const { return sample[li][kind] == built_[kind]; }

    // ---- to the engine ----
    void op(char o, int a = 0, int b = 0, int c = 0, int d = 0, float f = 0) { Core::Cmd q{}; q.op = o; q.a = a; q.b = b; q.c = c; q.d = d; q.f = f; core.send(std::move(q)); }
    void sendParam(int li, int k) { const float v = k == pMute ? (solo >= 0 ? (float)(solo != li) : song.lanes[li].p[k]) : k == pEngine ? (float)song.lanes[li].e : song.lanes[li].p[k]; op('p', li, k, 0, 0, v); }
    void sendStep(int li, int pt, int i) { Core::Cmd q{}; q.op = 's'; q.a = li; q.b = pt; q.c = i; q.s = song.lanes[li].steps[pt][i]; core.send(std::move(q)); }
    void sendBeat(int li, int pt, int r, int i) { op('d', li, pt, r << 4 | i, song.lanes[li].beat[pt][(size_t)r][(size_t)i]); }
    void sendPattern(int li, int pt) { op('w', li, pt); for (int i = 0; i < kSteps; ++i) { if (song.lanes[li].steps[pt][i].n) sendStep(li, pt, i); for (int r = 0; r < 8; ++r) if (song.lanes[li].beat[pt][(size_t)r][(size_t)i]) sendBeat(li, pt, r, i); } }
    void sendSound(int li) { sendParam(li, pEngine); for (int k = 0; k < kParams; ++k) if (k != pEngine) sendParam(li, k); }
    void sendSong() { op('b', 0, 0, 0, 0, (float)song.bpm); op('y', song.root, song.scale); op('u', 0, 0, 0, 0, song.pump); op('c', song.chain); op('q', song.pat); }
    void sendAll() { for (int i = 0; i < kLanes; ++i) { sendSound(i); for (int pt = 0; pt < kPatterns; ++pt) sendPattern(i, pt); } sendSong(); }

    // ---- sounds ----
    void set(int li, int k, float v) { song.lanes[li].p[k] = v; sendParam(li, k); changed = true; }
    void pickSound(int li, int e, int i) { applySound(song.lanes[li], e, i, true); sendSound(li); changed = true; }
    const char* engineName(int li) const { return data::kEngineInfo[song.lanes[li].e].name; }
    const char* soundName(int li) const { return data::kSounds[song.lanes[li].e][song.lanes[li].i].name; }
    void setSolo(int li) { solo = solo == li ? -1 : li; for (int i = 0; i < kLanes; ++i) sendParam(i, pMute); }
    bool silent(int li) const { return solo >= 0 ? solo != li : song.lanes[li].p[pMute] > .5f; }

    // ---- steps ----
    static bool has(const Step& x, int deg) { for (int q = 0; q < x.n; ++q) if (x.deg[q] == deg) return true; return false; }
    static void drop(Step& x, int deg) { int n = 0; for (int q = 0; q < x.n; ++q) if (x.deg[q] != deg) x.deg[n++] = x.deg[q]; x.n = (uint8_t)n; if (!n) x = Step(); }
    static void add(Step& x, int deg) { if (x.n == 4) { std::copy(x.deg + 1, x.deg + 4, x.deg); x.n = 3; } x.deg[x.n++] = (int8_t)deg; }
    // A note, chop or drum hit on or off. Returns true if it is on now.
    bool toggle(int li, int pt, int i, int row)
    {
        SongLane& l = song.lanes[li]; changed = true;
        if (l.drum()) { auto& v = l.beat[pt][(size_t)(row & 7)][(size_t)i]; v = (uint8_t)((v + 1) & 3); sendBeat(li, pt, row & 7, i); return v; }
        Step& x = l.steps[pt][i]; bool on = false; if (has(x, row)) drop(x, row); else { on = true; if (!x.n) { x = Step(); x.len = l.cell() ? 1 : 2; x.vel = 105; } if (l.cell()) { x.n = 1; x.deg[0] = (int8_t)row; } else add(x, row); } sendStep(li, pt, i); return on;
    }
    void recordKey(int li, int pt, int i, int row, int vel)
    {
        SongLane& l = song.lanes[li]; changed = true; if (l.drum()) { l.beat[pt][(size_t)(row & 7)][(size_t)i] = vel > 85 ? drums::loud : drums::on; sendBeat(li, pt, row & 7, i); return; }
        Step& x = l.steps[pt][i]; if (!x.n || l.cell()) { x = Step(); x.len = l.cell() ? 1 : 2; x.vel = (uint8_t)std::max(1, std::min(127, vel)); x.n = 1; x.deg[0] = (int8_t)row; } else if (!has(x, row)) add(x, row); sendStep(li, pt, i);
    }
    void clear(int li, int pt) { SongLane& l = song.lanes[li]; for (auto& s : l.steps[pt]) s = Step(); l.beat[pt] = {}; op('w', li, pt); changed = true; }
    void copyAll(int from, int to) { if (from == to) return; for (int li = 0; li < kLanes; ++li) { SongLane& l = song.lanes[li]; std::copy(l.steps[from], l.steps[from] + kSteps, l.steps[to]); l.beat[to] = l.beat[from]; sendPattern(li, to); } changed = true; }
    const char* groove(int li, int pt, int g = -1)
    {
        SongLane& l = song.lanes[li]; l.groove = g < 0 ? (l.groove + 1) & 7 : g & 7; for (int r = 0; r < 8; ++r) for (int i = 0; i < kSteps; ++i) l.beat[pt][(size_t)r][(size_t)i] = data::kGrooves[l.groove].v[r][i]; sendPattern(li, pt); changed = true; return data::kGrooves[l.groove].name;
    }
    void thin(int li, int pt) { for (auto& r : song.lanes[li].beat[pt]) for (auto& v : r) if (v && v != drums::loud && rnd(10) < 3) v = 0; sendPattern(li, pt); changed = true; }
    void idea(int li, int pt)                                             // a short tune from the chord notes of the scale: always in key
    {
        static const int pen[6] = {0, 2, 4, 6, 7, 9}; static const std::vector<int> beats[5] = {{0, 3, 6, 8, 11, 14}, {0, 4, 6, 10, 12}, {0, 2, 3, 6, 8, 10, 11, 14}, {0, 6, 12}, {2, 5, 8, 10, 13}};
        const auto& b = beats[rnd(5)]; int k = rnd(4); SongLane& l = song.lanes[li]; for (auto& s : l.steps[pt]) s = Step();
        for (size_t i = 0; i < b.size(); ++i) { k = std::max(0, std::min(5, k + rnd(5) - 2)); Step& x = l.steps[pt][b[i]]; x.n = 1; x.deg[0] = (int8_t)pen[i + 1 == b.size() ? 0 : k]; x.len = (uint8_t)std::max(1, (i + 1 < b.size() ? b[i + 1] : 16) - b[i] - (rnd(10) < 4)); x.vel = (uint8_t)(85 + rnd(35)); } sendPattern(li, pt); changed = true;
    }

    // ---- samples, cuts and recipes ----
    void cook(int li, int pack, int recipe, int pt)
    {
        using namespace chop; pack = ((pack % recipes::kNumPacks) + recipes::kNumPacks) % recipes::kNumPacks; recipe = std::max(0, std::min(recipes::kPerPack - 1, recipe)); SongLane& l = song.lanes[li]; l.pack = pack; l.recipe = recipe; cutNow(li);
        Cooked k; cookRecipe(recipes::kAll[pack * recipes::kPerPack + recipe], (int)cuts[li].size(), sample[li][0]->keyMinor, k); l.p[pSwing] = std::max(0.f, std::min(1.f, k.swing * 2)); sendParam(li, pSwing);
        for (int i = 0; i < kSteps; ++i) { Step x; if (k.step[i] >= 0) { x.n = 1; x.deg[0] = (int8_t)k.step[i]; x.vel = 105; x.pit = (int8_t)std::max(-36, std::min(36, k.pitch[i] + (int)std::lround(k.speed))); x.reps = (uint8_t)std::max(1, std::min(8, k.ratchet[i])); x.rev = k.rev[(size_t)k.step[i]]; } l.steps[pt][i] = x; } sendPattern(li, pt); changed = true;
    }
    static std::string recipeName(int pack, int i) { using namespace chop::recipes; return std::string(kAdj[pack][i % 10]) + " " + kNouns[i / 10]; }
    void setCut(int li, int n) { song.lanes[li].cut = n; song.lanes[li].pack = -1; cutNow(li); changed = true; }
    void setSample(int li, int kind, std::shared_ptr<chop::Sample> s) { sample[li][kind] = std::move(s); song.lanes[li].smp[kind] = builtIn(li, kind) ? "" : sample[li][kind]->name; if (kind) { auto c = std::make_shared<Clip>(); c->s = sample[li][1]; clip(li, 1, c); } else cutNow(li); changed = true; }
    void resetSample(int li, int kind) { if (!builtIn(li, kind)) setSample(li, kind, built_[kind]); song.lanes[li].smp[kind].clear(); }
    static bool prepare(chop::Sample& s, bool slices)                     // after reading a file, on the thread that read it
    {
        if (s.frames() < 200) return false; float pk = 0; for (size_t i = 0; i < s.frames(); ++i) pk = std::max(pk, std::max(std::fabs(s.L[i]), std::fabs(s.R[i]))); if (pk > 1e-5f) for (size_t i = 0; i < s.frames(); ++i) { s.L[i] *= .9f / pk; s.R[i] *= .9f / pk; }
        if (slices) chop::analyse(s); chop::measurePeaks(s); return true;
    }
    void cutNow(int li)
    {
        const SongLane& l = song.lanes[li]; chop::CutSpec c; if (l.pack >= 0) c = chop::cutForRecipe(chop::recipes::kAll[l.pack * chop::recipes::kPerPack + l.recipe]); else if (l.cut <= 0) c.kind = 1; else c.count = std::min(64, l.cut);
        chop::Snapshot t; const auto& s = sample[li][0]; chop::makeSlices(*s, c, s->bpm > 0 ? s->bpm : 120.f, t); cuts[li] = t.start; auto q = std::make_shared<Clip>(); q->s = s; q->start = t.start; q->end = t.end; clip(li, 0, q);
    }

    // ---- the whole song ----
    void replace(const Song& s) { song = s; solo = -1; sendAll(); for (int i = 0; i < kLanes; ++i) cutNow(i); }
    static Song demoSong() { Song s; fromJson(data::kDemo, s); return s; }
    void loadDemo() { replace(demoSong()); const SongLane& l = song.lanes[7]; const int a = l.pack, b = l.recipe; for (int pt : {0, 1}) cook(7, a, b, pt); }
    std::string noteName(int li, int deg) const
    {
        const auto& q = scaleSteps(song.scale); const int n = (int)q.size(), o = (int)std::floor((double)deg / n), m = 48 + song.root + q[(size_t)(deg - o * n)] + 12 * (o + (int)std::lround(song.lanes[li].p[pOctave])); return std::string(kNoteNames[((m % 12) + 12) % 12]) + std::to_string((int)std::floor(m / 12.0) - 1);
    }
    std::string valueText(int li, int k, float v) const
    {
        char b[24]; const SongLane& l = song.lanes[li];
        if (k == pRate) { if (std::lround(l.p[pArp]) == aChip) { std::snprintf(b, sizeof b, "%d Hz", (int)std::lround(14 + 46 * v)); return b; } return kRateNames[std::min(6, (int)(v * 6.99f))]; }
        if (k == pOct) return std::to_string(1 + (int)(v * 3.99f));
        if (k == pPan) { if (std::fabs(v - .5f) < .01f) return "C"; std::snprintf(b, sizeof b, "%c%d", v < .5f ? 'L' : 'R', (int)std::lround(std::fabs(v - .5f) * 200)); return b; }
        return std::to_string((int)std::lround(k == pFenv ? (v - .5f) * 200 : v * 100));
    }
    const char* paramName(int li, int k) const
    {
        static const char* const n[] = {"", "", "Cutoff", "Reso", "Attack", "Decay", "Sustain", "Release", "Rate", "Octaves", "Gate", "Swing", "Drive", "Chorus", "Delay", "Reverb", "Filt env", "Glide", "Vibrato", "Pan", "Level"}; return k == pA ? data::kEngineInfo[song.lanes[li].e].a : k == pB ? data::kEngineInfo[song.lanes[li].e].b : k <= pLevel ? n[k] : "";
    }
    int rnd(int n) { return (int)(rng_() % (unsigned)n); }

    // The song as sound, faster than it plays: for saving WAVs. only: one lane, or -1 for all. Runs on any thread with its own copy.
    static void send(Core& core, const Song& s, int only, const std::shared_ptr<Clip> (&clips)[kLanes][2])
    {
        const auto op = [&](char o, int a, int b, int c, int d, float f) { Core::Cmd q{}; q.op = o; q.a = a; q.b = b; q.c = c; q.d = d; q.f = f; core.send(std::move(q)); };
        for (int li = 0; li < kLanes; ++li) {
            const SongLane& l = s.lanes[li]; op('p', li, pEngine, 0, 0, (float)l.e); for (int k = 0; k < kParams; ++k) if (k != pEngine) op('p', li, k, 0, 0, k == pMute && only >= 0 ? (float)(li != only) : l.p[k]);
            for (int pt = 0; pt < kPatterns; ++pt) for (int i = 0; i < kSteps; ++i) { if (l.steps[pt][i].n) { Core::Cmd q{}; q.op = 's'; q.a = li; q.b = pt; q.c = i; q.s = l.steps[pt][i]; core.send(std::move(q)); } for (int r = 0; r < 8; ++r) if (l.beat[pt][(size_t)r][(size_t)i]) op('d', li, pt, r << 4 | i, l.beat[pt][(size_t)r][(size_t)i], 0); }
            for (int k = 0; k < 2; ++k) if (clips[li][k]) { Core::Cmd q{}; q.op = 'S'; q.a = li; q.b = k; q.clip = std::make_shared<Clip>(*clips[li][k]); core.send(std::move(q)); }
        }
        int first = s.pat; if (s.chain) for (first = 0; !(s.chain >> first & 1);) ++first; op('b', 0, 0, 0, 0, (float)s.bpm); op('y', s.root, s.scale, 0, 0, 0); op('u', 0, 0, 0, 0, s.pump); op('c', s.chain, 0, 0, 0, 0); op('q', first, 0, 0, 0, 0);
    }
    struct Bounce { Song song; std::shared_ptr<Clip> clips[kLanes][2]; };
    Bounce forBounce() const { Bounce b; b.song = song; for (int i = 0; i < kLanes; ++i) for (int k = 0; k < 2; ++k) b.clips[i][k] = clips_[i][k]; return b; }
private:
    std::shared_ptr<chop::Sample> built_[2]; std::shared_ptr<Clip> clips_[kLanes][2]; std::mt19937 rng_;
    void clip(int li, int kind, std::shared_ptr<Clip> c) { clips_[li][kind] = c; Core::Cmd q{}; q.op = 'S'; q.a = li; q.b = kind; q.clip = std::make_shared<Clip>(*c); core.send(std::move(q)); }
};
} // namespace luma
