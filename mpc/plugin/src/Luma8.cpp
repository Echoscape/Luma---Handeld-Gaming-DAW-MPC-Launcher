// Luma8.cpp - Luma 8, the pocket groovebox, as an instrument for Akai MPC (MPC Plugin SDK 1.2, VST2 ABI).
// SPDX-License-Identifier: MIT, Copyright (c) 2026 ECHOSCAPE
//
// The sound is ../../../engine/luma.h and the song is ../../shared/studio.h, both shared with the handheld and the launcher.
// This file is the MPC side: parameters, MIDI, the MPC's tempo and transport, presets, saving, and the touch pages (../skin).
//
// An MPC page can only show parameters, so everything on it is one: "tap" parameters the buttons set, and "shown" ones the
// plugin sets for pictures and words to follow. THE ORDER IS PERMANENT (a project keeps values by place): append only.
//
// Threads: process() plays and reads parameters. The brain thread owns the song (mu_): it carries out taps and keeps the
// pages up to date. parameterChanged() only leaves notes for them.
#include "mpc_plugin.h"
#include "../../shared/studio.h"
#include <chrono>
#include <thread>
#include <unistd.h>

using namespace luma; namespace files = chop::files;
namespace id {
constexpr int kSounds = 68, kSongs = 9, kRows = 10, kFiles = 7, kGrid = kSteps * 8;
// The eight things every lane has of its own, for automation. The other knobs are one set that follows the picked lane.
static const int kOwn[8] = {pLevel, pPan, pMute, pCut, pA, pB, pDelay, pReverb}; static const char* const kOwnName[8] = {"Level", "Pan", "Mute", "Cutoff", "Tone A", "Tone B", "Delay", "Reverb"};
enum {
    Volume, Preset, Lane, Knob, Arp = Knob + 21, Chords,     // Knob + k is luma::Param k, for k = pA..pLevel
     Octave, Kit, Pattern, ChainA, Key = ChainA + 4, Scale, Pump, WithMpc, Notes, Channels, StepTool,
    Own, kSound = Own + 64,
    tEngine = kSound, tSound, tGrid, tDo, tSong, tRecipe, tFile, tSolo, kTapEnd,
    vStep = kTapEnd, vEngine, vSoundLit, vSongLit, vRecipeLit, vFileLit, vSolo, vSolo8 = vSolo + 8, vMove = vSolo8, vKind, vLevel, vCell = vLevel + 8, vFileKind = vCell + kGrid,
    vWord = vFileKind + kFiles, wTitle = vWord, wInfo, wKnobA, wKnobB, wPack, wPage, wWhere, wSample, wCut, wToast, wLane, wSound = wLane + 8, wRow = wSound + 8, wRecipe = wRow + 8, wFile = wRecipe + kRows, kTotal = wFile + kFiles
};
enum Do { dNone, dUp, dDown, dIdea, dClear, dCopy, dUndo, dThin, dGroove, dOver, dPackBack, dPackNext, dPageBack, dPageNext, dSurprise, dCut, dFolderUp, dDrives, dFilesBack, dFilesNext, dDemoSample, dSoundBack, dSoundNext, kDos };
static const int kTapSize[] = {9, 8, kGrid, kDos - 1, kSongs, kRows, kFiles, 8};
}
static const char* const kLaneNames[8] = {"1", "2", "3", "4", "5", "6", "7", "8"};

class Luma8 : public mpc::Plugin {
public:
    static mpc::PluginInfo makeInfo() { mpc::PluginInfo i; i.name = "Luma 8"; i.vendor = "ECHOSCAPE"; i.uniqueId = MPC_FOURCC('E', 'c', 'L', 'u'); i.version = 1000; i.isInstrument = true; i.numInputs = 0; i.numOutputs = 2; i.tailSamples = 0; return i; }

    Luma8() : mpc::Plugin(makeInfo())
    {
        using namespace id; using mpc::boolParam; using mpc::choiceParam; using mpc::floatParam; using mpc::intParam; const auto quiet = [this](mpc::Param p) { p.automatable = false; addParam(p); }; const auto pct = [&](const std::string& i, const std::string& n, float def) { addParam(floatParam(i.c_str(), n.c_str(), 0.f, 100.f, def, "", 0)); };
        pct("volume", "Volume", 80); quiet(intParam("preset", "Preset", 1, kSounds + kSongs, 1)); quiet(choiceParam("lane", "Lane", std::vector<std::string>(kLaneNames, kLaneNames + 8), 1));
        static const char* const kn[21] = {"Tone A", "Tone B", "Cutoff", "Reso", "Attack", "Decay", "Sustain", "Release", "Arp Rate", "Arp Octaves", "Arp Gate", "Swing", "Drive", "Chorus", "Delay", "Reverb", "Filter Env", "Glide", "Vibrato", "Pan", "Level"}; for (int k = 0; k < 21; ++k) pct("k" + std::to_string(k), kn[k], data::kSounds[0][1].p[k] * 100);
        addParam(choiceParam("arp", "Arp", {kArpNames, kArpNames + 6}, 0)); addParam(choiceParam("chord", "Chord", {kChordNames, kChordNames + 6}, 0)); addParam(intParam("octave", "Octave", -3, 3, -2)); addParam(choiceParam("kit", "Kit", {"Kit 1", "Kit 2", "Kit 3", "Kit 4"}, 0));
        addParam(choiceParam("pattern", "Pattern", {"A", "B", "C", "D"}, 0)); for (const char* c : {"A", "B", "C", "D"}) addParam(boolParam((std::string("chain") + c).c_str(), (std::string("Play ") + c).c_str(), false));
        addParam(choiceParam("key", "Key", {kNoteNames, kNoteNames + 12}, 9)); addParam(choiceParam("scale", "Scale", {kScaleNames, kScaleNames + 8}, 0)); pct("pump", "Pump", 35); addParam(boolParam("withmpc", "Play With MPC", true)); quiet(choiceParam("notes", "Pad Notes", {"In key", "Piano"}, 0)); quiet(boolParam("channels", "Lanes By Channel", false)); quiet(choiceParam("tool", "Step Tool", {"Notes", "Length", "Accent"}, 0));
        const Song s = blankSong(); for (int li = 0; li < 8; ++li) for (int j = 0; j < 8; ++j) { const std::string n = std::to_string(li + 1) + " " + kOwnName[j], i = "l" + std::to_string(li + 1) + "_" + std::to_string(j); if (kOwn[j] == pMute) addParam(boolParam(i.c_str(), n.c_str(), false)); else pct(i, n, s.lanes[li].p[kOwn[j]] * 100); }
        static const char* const tn[] = {"Engine Tap", "Sound Tap", "Grid Tap", "Do Tap", "Song Tap", "Recipe Tap", "File Tap", "Solo Tap"}; for (int t = 0; t < 8; ++t) quiet(intParam(("t" + std::to_string(t)).c_str(), tn[t], 0, kTapSize[t], 0));
        const auto show = [&](const std::string& n, int count) { quiet(intParam(("v_" + n).c_str(), n.c_str(), 0, count - 1, 0)); }; show("Now Step", 17); show("Engine Lit", 10); show("Sound Lit", 9); show("Song Lit", 10); show("Recipe Lit", 11); show("File Lit", 8); for (int i = 1; i <= 8; ++i) show("Solo " + std::to_string(i), 2);
        show("Picture", 54); show("Lane Kind", 3); for (int i = 1; i <= 8; ++i) show("Meter " + std::to_string(i), 25); for (int i = 1; i <= kGrid; ++i) show("Cell " + std::to_string(i), 8); for (int i = 1; i <= kFiles; ++i) show("File Kind " + std::to_string(i), 3);
        const auto word = [&](const std::string& n) { quiet(floatParam(("w_" + n).c_str(), n.c_str(), 0.f, 1.f, 0.f, "", 3)); }; for (const char* n : {"Title", "Info", "Name A", "Name B", "Pack", "Recipe Page", "Where", "Sample Name", "Cut", "Message"}) word(n); for (const char* n : {"Lane Name ", "Sound Name ", "Row Name "}) for (int i = 1; i <= 8; ++i) word(n + std::to_string(i)); for (int i = 1; i <= kRows; ++i) word("Recipe " + std::to_string(i)); for (int i = 1; i <= kFiles; ++i) word("File " + std::to_string(i));
        if (numParams() != kTotal) { mpc::log("Luma 8: %d parameters, expected %d\n", numParams(), (int)kTotal); std::abort(); }
        // Presets for the MPC's browser: whole songs first, then every sound, for the picked lane. A program is only its number.
        for (int i = 0; i < kSongs; ++i) program("Song: " + songName(i), kSounds + i + 1); for (int i = 0; i < kSounds; ++i) { int e, n; soundAt(i, e, n); program(std::string(data::kEngineInfo[e].name) + ": " + data::kSounds[e][n].name, i + 1); }
    }
    ~Luma8() override { quit_ = true; if (brain_.joinable()) brain_.join(); if (loader_.joinable()) loader_.join(); }

    void prepare(double sr, int) override
    {
        std::lock_guard<std::mutex> g(mu_); if (!st_) { st_ = std::make_unique<Studio>(); if (!stash_.empty()) restore(); else if (!fresh_) fresh_ = true; }   // made here: the MPC also creates plugins only to read their names
        st_->core.setRate(sr); core_.store(&st_->core); if (!brain_.joinable()) brain_ = std::thread([this] { brain(); });
    }
    void reset() override { if (Core* c = core_) { Core::Cmd q{}; q.op = 'x'; c->now(q); } }

    void parameterChanged(int i, float v) override                        // any thread
    {
        using namespace id; if (i >= kTapEnd) return;
        if (i >= tEngine) { const int k = (int)std::lround(v), t = i - tEngine; if (k <= 0) return; const int64_t n = ms(); if (lastTap_[t] == k && n - tapAt_[t] < 190) return; lastTap_[t] = k; tapAt_[t] = n; std::lock_guard<std::mutex> g(tapMu_); if (taps_.size() < 64) taps_.push_back({t, k - 1}); return; }   // one tap arrives as two presses, 30 to 140 ms apart
        if (i == Preset) presetAt_ = ms(); if (!ours_) moved_[i] = true;
    }

    void process(mpc::ProcessContext& x) override
    {
        float *L = x.outputs[0], *R = x.numOutputs > 1 ? x.outputs[1] : L; Core* c = core_; if (!c) { std::fill(L, L + x.numFrames, 0.f); if (R != L) std::fill(R, R + x.numFrames, 0.f); return; }
        awake_.store(true, std::memory_order_relaxed); const auto& t = x.transport; const bool tempo = t.valid && t.tempoValid, on = t.valid && t.playing && getBool(id::WithMpc); if (tempo) bpm_ = t.bpm; const double bpm = bpm_; if (on && !(t.ppqValid)) { if (!was_) beat_ = 0; } else if (t.ppqValid) beat_ = t.ppqPos; was_ = on;
        liveKnobs(*c); const float vol = get(id::Volume) / 80.f, g1 = vol * vol; int at = 0, e = 0; float buf[256];
        while (at < x.numFrames) {
            while (e < x.numMidiEvents && x.midi[e].sampleOffset <= at) midi(*c, x.midi[e++]); int n = std::min(128, x.numFrames - at); if (e < x.numMidiEvents) n = std::min(n, std::max(1, x.midi[e].sampleOffset - at));
            c->follow(on, beat_, bpm); c->process(buf, n); for (int i = 0; i < n; ++i) { gain_ += (g1 - gain_) * .002f; L[at + i] = buf[i * 2] * gain_; if (R != L) R[at + i] = buf[i * 2 + 1] * gain_; } at += n; if (on) beat_ += n * bpm / 60 / sampleRate();
        }
        while (e < x.numMidiEvents) midi(*c, x.midi[e++]);
    }

    bool formatValue(int i, float v, std::string& out) override
    {
        using namespace id; if (i >= vWord) { std::lock_guard<std::mutex> g(wordMu_); out = words_[i - vWord]; return true; }
        if (i == Preset) { const int n = (int)std::lround(v) - 1; if (n >= kSounds) out = "Song: " + songName(n - kSounds); else { int e, k; soundAt(n, e, k); out = data::kSounds[e][k].name; } return true; }
        int k = -1; if (i >= Knob && i < Arp) k = i - Knob; else if (i >= Own && i < kSound) k = kOwn[(i - Own) & 7]; if (k < 0) return false; char b[24]; v /= 100;
        if (k == pRate) { if (getInt(Arp) == aChip) { std::snprintf(b, sizeof b, "%d Hz", (int)std::lround(14 + 46 * v)); out = b; } else out = kRateNames[std::min(6, (int)(v * 6.99f))]; return true; } if (k == pOct) { out = std::to_string(1 + (int)(v * 3.99f)); return true; }
        if (k == pPan) { if (std::fabs(v - .5f) < .01f) out = "Centre"; else { std::snprintf(b, sizeof b, "%s %d", v < .5f ? "Left" : "Right", (int)std::lround(std::fabs(v - .5f) * 200)); out = b; } return true; } if (k == pFenv) { out = std::to_string((int)std::lround((v - .5f) * 200)); return true; } return false;
    }

    // What a project keeps besides the parameters: "LU8" 1, the picked lane, the song as the handheld writes it, then where the samples are.
    void saveExtraState(std::vector<uint8_t>& o) override
    {
        std::lock_guard<std::mutex> g(mu_); if (!st_) { o = stash_; return; } takeMoved(); std::string s = "LU8\1"; s += (char)('0' + lane_); s += toJson(st_->song); for (auto& l : path_) for (auto& p : l) s += "\n" + p; o.insert(o.end(), s.begin(), s.end());
    }
    void loadExtraState(const uint8_t* d, size_t n) override { if (n < 6 || std::memcmp(d, "LU8\1", 4)) return; std::lock_guard<std::mutex> g(mu_); stash_.assign(d, d + n); for (auto& m : moved_) m = false; keepPreset_ = true; if (st_) restore(); }

private:
    struct Tap { int what, n; };
    static int64_t ms() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
    static void soundAt(int i, int& e, int& n) { i = std::max(0, std::min(id::kSounds - 1, i)); e = 0; while (i >= data::kEngineInfo[e].sounds) i -= data::kEngineInfo[e++].sounds; n = i; }
    static std::string songName(int i) { return i ? kStarters[(i - 1) & 7].name : "Luma Demo"; }
    void program(const std::string& n, int number) { names_.push_back(std::make_unique<std::string>(n.substr(0, 24))); addProgram(names_.back()->c_str(), {80.f, (float)number}); }

    // ---- the sound card's thread ----
    // Knobs go straight to the sound, so automation is as quick as it can be. The brain writes them into the song a moment later.
    void liveKnobs(Core& c)
    {
        using namespace id; const int li = shownLane_; for (int k = 0; k < 21; ++k) if (heard(Knob + k)) put(c, 'p', li, k, get(Knob + k) / 100); if (heard(Arp)) put(c, 'p', li, pArp, get(Arp)); if (heard(Chords)) put(c, 'p', li, pChord, get(Chords)); if (heard(Octave)) put(c, 'p', li, pOctave, get(Octave)); if (heard(Kit)) put(c, 'p', li, pKit, get(Kit));
        for (int i = Own; i < kSound; ++i) if (heard(i)) { const int k = kOwn[(i - Own) & 7]; if (k != pMute || solo_ < 0) put(c, 'p', (i - Own) >> 3, k, k == pMute ? get(i) : get(i) / 100); }
        if (heard(Pattern)) { Core::Cmd q{}; q.op = 'q'; q.a = getInt(Pattern); c.now(q); } if (heard(Pump)) { Core::Cmd q{}; q.op = 'u'; q.f = get(Pump) / 100; c.now(q); }
    }
    bool heard(int i) { if (!moved_[i].load(std::memory_order_relaxed)) { last_[i] = -1; return false; } const float v = getNormalised(i); if (v == last_[i]) return false; last_[i] = v; return true; }
    static void put(Core& c, char o, int a, int b, float f) { Core::Cmd q{}; q.op = o; q.a = a; q.b = b; q.f = f; c.now(q); }
    void midi(Core& c, const mpc::MidiEvent& e)
    {
        const int st = e.data[0] & 0xf0, n = e.data[1] & 127; if (e.isAllNotesOff()) { Core::Cmd q{}; q.op = 'x'; c.now(q); std::fill(held_, held_ + 128, -1); return; } if (st != 0x90 && st != 0x80) return; Core::Cmd q{}; q.c = 200 + n;
        if (st == 0x80 || !e.data[2]) { if (held_[n] < 0) return; q.op = 'n'; q.a = held_[n]; held_[n] = -1; c.now(q); return; }
        const int ch = e.data[0] & 15, li = getBool(id::Channels) ? ch & 7 : shownLane_.load(); if (held_[n] >= 0) { Core::Cmd r{}; r.op = 'n'; r.a = held_[n]; r.c = 200 + n; c.now(r); } held_[n] = li; q.a = li; q.d = 1; q.f = (float)e.data[2] / 127.f; const int kind = kind_[li];
        if (kind == 2) { q.op = 'n'; q.b = (n + 12 * 8 - 36) & 7; if (n < 36) q.b = (n + 4) & 7; } else if (kind == 1) { q.op = 'n'; q.b = std::max(0, n - 36); } else if (getInt(id::Notes)) { q.op = 'm'; q.b = n; } else { q.op = 'n'; q.b = n - 36; }
        c.now(q);
    }

    // ---- the brain: everything below holds mu_ ----
    void brain()
    {
        int tick = 0; while (!quit_) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10)); if (!awake_) continue; std::vector<Tap> t; { std::lock_guard<std::mutex> g(tapMu_); t.swap(taps_); }
            { std::lock_guard<std::mutex> g(mu_); takeMoved(); presetJob(); for (auto& x : t) tap(x); if (!t.empty() || ++tick % 3 == 0) view(); }
            publish();
        }
    }
    void mark() { undo_ = st_->song; hasUndo_ = true; }
    SongLane& l() { return st_->song.lanes[lane_]; }
    void takeMoved()                                                      // what was turned on the MPC goes into the song
    {
        using namespace id; const auto took = [this](int i) { return moved_[i].exchange(false); }; Song& s = st_->song; if (took(id::Lane)) { const int n = getInt(id::Lane); if (n != lane_) { for (int i = Knob; i <= Kit; ++i) moved_[i] = false; pickLane(n); } }
        for (int k = 0; k < 21; ++k) if (took(Knob + k)) st_->set(lane_, k, get(Knob + k) / 100); if (took(Arp)) st_->set(lane_, pArp, get(Arp)); if (took(Chords)) st_->set(lane_, pChord, get(Chords)); if (took(Octave)) st_->set(lane_, pOctave, get(Octave)); if (took(Kit)) st_->set(lane_, pKit, get(Kit));
        for (int i = Own; i < kSound; ++i) if (took(i)) { const int k = kOwn[(i - Own) & 7]; st_->set((i - Own) >> 3, k, k == pMute ? get(i) : get(i) / 100); } bool song = false; if (took(Pattern)) { s.pat = getInt(Pattern); song = true; } for (int i = 0; i < 4; ++i) if (took(ChainA + i)) { s.chain = (s.chain & ~(1 << i)) | (int)getBool(ChainA + i) << i; song = true; }
        if (took(Key)) { s.root = getInt(Key); song = true; } if (took(Scale)) { s.scale = getInt(Scale); song = true; } if (took(Pump)) { s.pump = get(Pump) / 100; song = true; } if (song) st_->sendSong();
    }
    void pickLane(int n) { lane_ = (n + 8) & 7; shownLane_ = lane_; page_ = l().pack >= 0 ? l().recipe / id::kRows : 0; if (l().pack >= 0) pack_ = l().pack; }
    // The number counts once it has stayed put for a moment, and never while a project loads, or it would undo the project's edits.
    void presetJob()
    {
        const int n = getInt(id::Preset) - 1; if (keepPreset_.exchange(false) || preset_ < 0) { preset_ = n; moved_[id::Preset] = false; return; } if (!moved_[id::Preset] || ms() - presetAt_ < 100) return; moved_[id::Preset] = false; if (n == preset_) return; preset_ = n; mark();
        if (n >= id::kSounds) openSong(n - id::kSounds); else { int e, k; soundAt(n, e, k); st_->pickSound(lane_, e, k); }
    }
    void openSong(int i) { Song s = i ? starterSong(i - 1) : Studio::demoSong(); for (int k = 0; k < 8; ++k) for (int j = 0; j < 2; ++j) { s.lanes[k].smp[j] = st_->song.lanes[k].smp[j]; } st_->replace(s); if (!i) for (int pt : {0, 1}) st_->cook(7, s.lanes[7].pack, s.lanes[7].recipe, pt); song_ = i; pickLane(lane_); say(songName(i) + (i ? " (" + std::to_string(kStarters[i - 1].bpm) + " BPM)" : " (148 BPM)")); }
    void restore()
    {
        const std::string s(stash_.begin(), stash_.end()); size_t at = s.find('\n'); Song g; if (!fromJson(s.substr(5, at == std::string::npos ? at : at - 5), g)) return; for (int i = 0; i < 8; ++i) for (int j = 0; j < 2; ++j) st_->resetSample(i, j); st_->replace(g); hasUndo_ = false; song_ = -1; pickLane(s[4] - '0');
        for (auto& a : path_) for (auto& p : a) { p.clear(); if (at != std::string::npos) { const size_t e = s.find('\n', at + 1); p = s.substr(at + 1, e == std::string::npos ? e : e - at - 1); at = e; } } for (int i = 0; i < 8; ++i) for (int j = 0; j < 2; ++j) if (!path_[i][j].empty()) load(path_[i][j], i, j, false); for (auto& m : moved_) m = false;
    }
    // Files are read on their own thread, one after the other.
    void load(const std::string& p, int li, int kind, bool byHand)
    {
        want_.push_back({p, li, kind, byHand}); if (loading_) return; if (loader_.joinable()) loader_.join(); loading_ = true; loader_ = std::thread([this] {
            while (!quit_) {
                Want w; { std::lock_guard<std::mutex> g(mu_); if (want_.empty()) { loading_ = false; return; } w = want_.front(); want_.erase(want_.begin()); } auto q = std::make_shared<chop::Sample>(); const std::string n = w.path.substr(w.path.find_last_of('/') + 1); const bool ok = files::load(w.path, *q) && Studio::prepare(*q, w.kind == 0); q->name = n.substr(0, n.find_last_of('.'));
                std::lock_guard<std::mutex> g(mu_); if (!w.byHand && path_[w.lane][w.kind] != w.path) continue; if (!ok) { say((w.byHand ? "Can't read " : "Missing: ") + n); continue; } path_[w.lane][w.kind] = w.path; st_->setSample(w.lane, w.kind, q); if (!w.byHand) continue; say(q->name + " is loaded");
                if (!w.kind) { auto& x = st_->song.lanes[w.lane]; const int pt = st_->song.pat; bool any = false; for (auto& y : x.steps[pt]) any |= y.n > 0; if (!any) for (int i = 0; i < kSteps; ++i) { Step y; y.n = 1; y.deg[0] = (int8_t)i; y.vel = 105; x.steps[pt][i] = y; st_->sendStep(w.lane, pt, i); } }
            }
        });
    }
    void browse(const std::string& p) { where_ = p; files_.clear(); if (p.empty()) files_ = files::drives(mediaDir()); else files::list(p, files_, true); filePage_ = 0; }
    static std::string mediaDir() { const char* m = std::getenv("LUMA_MEDIA"); return m ? m : "/media"; }
    void say(const std::string& s) { toast_ = s; toastEnd_ = ms() + 4000; }
    int scroll() const { return st_->song.lanes[lane_].drum() ? 0 : scroll_[lane_]; }

    void tap(const Tap& t)
    {
        using namespace id; const int pt = st_->song.pat; SongLane& q = l(); switch (tEngine + t.what) {
            case tEngine: mark(); st_->pickSound(lane_, t.n, 0); break; case tSound: if (t.n < data::kEngineInfo[q.e].sounds) { mark(); st_->pickSound(lane_, q.e, t.n); } break; case tSolo: st_->setSolo(t.n); solo_ = st_->solo; break;
            case tGrid: { const int row = scroll() + 7 - t.n / 16, i = t.n % 16, tool = getInt(StepTool); if (q.drum() && tool) { auto& v = q.beat[pt][(size_t)row][(size_t)i]; v = tool == 1 ? (v == drums::roll ? drums::on : drums::roll) : (v == drums::loud ? drums::on : drums::loud); st_->sendBeat(lane_, pt, row, i); break; }
                if (q.drum()) { auto& v = q.beat[pt][(size_t)row][(size_t)i]; v = v ? 0 : drums::on; st_->sendBeat(lane_, pt, row, i); break; } if (!tool) { st_->toggle(lane_, pt, i, row); break; }
                if (tool == 1) { for (int k = i; k >= 0; --k) if (Studio::has(q.steps[pt][k], row)) { q.steps[pt][k].len = (uint8_t)(i - k + 1); st_->sendStep(lane_, pt, k); break; } } else if (Step& x = q.steps[pt][i]; x.n) { x.vel = x.vel > 115 ? 70 : x.vel < 90 ? 100 : 127; st_->sendStep(lane_, pt, i); } break; }
            case tSong: mark(); openSong(t.n); break; case tRecipe: { const int r = page_ * kRows + t.n; mark(); if (!q.cell()) st_->pickSound(lane_, eCell, 0); st_->cook(lane_, pack_, r, pt); say(Studio::recipeName(pack_, r)); break; }
            case tFile: { const size_t k = (size_t)(filePage_ * kFiles + t.n); if (k >= files_.size()) break; const auto f = files_[k]; if (f.folder) { trail_.push_back(where_); browse(f.path); } else { mark(); if (!q.cell() && q.e != eMist) st_->pickSound(lane_, eCell, 0); say("Loading " + f.name); load(f.path, lane_, q.e == eMist, true); } break; }
            case tDo: act(t.n + 1); break;
        }
    }
    void act(int d)
    {
        using namespace id; const int pt = st_->song.pat; SongLane& q = l(); const int top = q.cell() ? std::max(0, (int)st_->cuts[lane_].size() - 8) : 28, low = q.cell() ? 0 : -21; switch (d) {
            case dUp: scroll_[lane_] = std::min(top, scroll_[lane_] + 4); break; case dDown: scroll_[lane_] = std::max(low, scroll_[lane_] - 4); break; case dClear: mark(); st_->clear(lane_, pt); break; case dCopy: mark(); st_->copyAll(pt, (pt + 1) & 3); st_->song.pat = (pt + 1) & 3; st_->sendSong(); say("Copied. Now on the new one"); break;
            case dIdea: mark(); if (q.drum()) say(std::string("Groove: ") + st_->groove(lane_, pt)); else if (q.cell()) { pack_ = st_->rnd(chop::recipes::kNumPacks); const int r = st_->rnd(100); page_ = r / kRows; st_->cook(lane_, pack_, r, pt); say(Studio::recipeName(pack_, r)); } else { st_->idea(lane_, pt); scroll_[lane_] = 0; } break;
            case dThin: mark(); if (q.drum()) st_->thin(lane_, pt); break; case dUndo: if (hasUndo_) { const Song was = st_->song; st_->replace(undo_); undo_ = was; say("Undone. Tap again to redo"); } else say("Nothing to undo"); break; case dOver: mark(); { Song b = blankSong(); b.root = st_->song.root; b.scale = st_->song.scale; st_->replace(b); song_ = -1; } say("Empty song. Undo brings it back"); break;
            case dPackBack: pack_ = (pack_ + chop::recipes::kNumPacks - 1) % chop::recipes::kNumPacks; page_ = 0; break; case dPackNext: pack_ = (pack_ + 1) % chop::recipes::kNumPacks; page_ = 0; break; case dPageBack: page_ = (page_ + 9) % 10; break; case dPageNext: page_ = (page_ + 1) % 10; break;
            case dSurprise: { mark(); if (!q.cell()) st_->pickSound(lane_, eCell, 0); pack_ = st_->rnd(chop::recipes::kNumPacks); const int r = st_->rnd(100); page_ = r / kRows; st_->cook(lane_, pack_, r, pt); say(Studio::recipeName(pack_, r)); break; }
            case dCut: { static const int c[5] = {8, 16, 32, 64, 0}; int i = 0; while (i < 4 && c[i] != q.cut) ++i; mark(); st_->setCut(lane_, c[(i + 1) % 5]); break; } case dDrives: trail_.clear(); browse(""); break; case dFolderUp: if (trail_.empty()) browse(""); else { const std::string p = trail_.back(); trail_.pop_back(); browse(p); } break;
            case dFilesBack: filePage_ = std::max(0, filePage_ - 1); break; case dFilesNext: if ((filePage_ + 1) * kFiles < (int)files_.size()) ++filePage_; break; case dDemoSample: for (int j = 0; j < 2; ++j) { st_->resetSample(lane_, j); path_[lane_][j].clear(); } say("Back to the built-in sample"); break;
            case dSoundBack: case dSoundNext: { int e = q.e, n = q.i + (d == dSoundNext ? 1 : -1); if (n < 0) { e = (e + 8) % 9; n = data::kEngineInfo[e].sounds - 1; } else if (n >= data::kEngineInfo[e].sounds) { e = (e + 1) % 9; n = 0; } mark(); st_->pickSound(lane_, e, n); break; }
        }
    }

    // ---- the pages: view() works out what they should show, publish() tells the MPC about what changed, holding no lock ----
    void view()
    {
        using namespace id; if (st_->song.lanes[0].p[0] != st_->song.lanes[0].p[0]) return; const Song& s = st_->song; const SongLane& q = s.lanes[lane_]; auto& w = plain_; const auto set = [&](int i, float v) { w[i] = v; }; const auto word = [&](int i, std::string t) { if (t.size() > 31) t.resize(31); text_[i - vWord] = std::move(t); }; for (int i = 0; i < 8; ++i) kind_[i] = s.lanes[i].drum() ? 2 : s.lanes[i].cell() ? 1 : 0;
        set(Preset, (float)preset_ + 1); set(id::Lane, (float)lane_); for (int k = 0; k < 21; ++k) set(Knob + k, q.p[k] * 100); set(Arp, q.p[pArp]); set(Chords, q.p[pChord]); set(Octave, q.p[pOctave]); set(Kit, q.p[pKit]); set(Pattern, (float)s.pat); for (int i = 0; i < 4; ++i) set(ChainA + i, (float)(s.chain >> i & 1)); set(Key, (float)s.root); set(Scale, (float)s.scale); set(Pump, s.pump * 100);
        for (int i = 0; i < 64; ++i) { const int k = kOwn[i & 7]; const float v = s.lanes[i >> 3].p[k]; set(Own + i, k == pMute ? v : v * 100); }
        const Core& c = st_->core; const bool play = c.playingNow; const int step = play ? c.stepNow.load() : -1, now = c.patNow; const float lv = std::min(1.f, c.level[lane_] * 3.2f); const uint32_t h = c.hits; if (h != hits_) { hits_ = h; phase_ += .35f; } phase_ += lv * .25f; set(vStep, play && now == s.pat ? (float)(step + 1) : 0); set(vEngine, (float)q.e + 1); set(vSoundLit, (float)q.i + 1); set(vSongLit, (float)song_ + 1); set(vRecipeLit, q.cell() && q.pack == pack_ && q.recipe / kRows == page_ ? (float)(q.recipe % kRows + 1) : 0); int fl = 0;
        for (int i = 0; i < kFiles; ++i) { const size_t k = (size_t)(filePage_ * kFiles + i); const bool any = k < files_.size(); set(vFileKind + i, any ? files_[k].folder ? 1.f : 2.f : 0.f); word(wFile + i, any ? files_[k].name : i || !files_.empty() ? "" : where_.empty() ? "Tap Drives to start" : "No WAV or MP3 files here"); if (any && !files_[k].folder && files_[k].path == path_[lane_][q.e == eMist]) fl = i + 1; } set(vFileLit, (float)fl);
        for (int i = 0; i < 8; ++i) { set(vSolo + i, (float)(st_->solo == i)); set(vLevel + i, std::round(std::min(1.f, std::sqrt(std::max(0.f, c.level[i].load())) * 1.1f) * 24)); word(wLane + i, st_->soundName(i)); word(wSound + i, i < data::kEngineInfo[q.e].sounds ? data::kSounds[q.e][i].name : ""); } set(vMove, (float)(std::min(8, q.e) * 6 + (int)phase_ % 6)); set(vKind, (float)kind_[lane_]);
        const int size = (int)scaleSteps(s.scale).size(); for (int r = 0; r < 8; ++r) {
            const int row = scroll() + 7 - r; word(wRow + r, q.drum() ? data::kDrumNames[row] : q.cell() ? "Chop " + std::to_string(row + 1) : st_->noteName(lane_, row)); const bool root = q.synth() && ((row % size) + size) % size == 0;
            for (int i = 0; i < 16; ++i) { int v = i % 4 == 0; if (root) v = 2; if (q.drum()) { const int b = q.beat[s.pat][(size_t)row][(size_t)i]; if (b) v = b == drums::loud ? 5 : b == drums::roll ? 6 : 4; } else { const Step& x = q.steps[s.pat][i]; if (Studio::has(x, row)) v = x.rev ? 6 : x.vel > 115 ? 5 : x.vel < 80 ? 7 : 4; else for (int k = 1; k <= i; ++k) if (Studio::has(q.steps[s.pat][i - k], row)) { if (q.steps[s.pat][i - k].len > k) v = 3; break; } } set(vCell + r * 16 + i, (float)v); }
        }
        word(wTitle, std::to_string(lane_ + 1) + "  " + st_->soundName(lane_)); word(wInfo, std::string(kNoteNames[s.root]) + " " + kScaleNames[s.scale]); word(wKnobA, data::kEngineInfo[q.e].a); word(wKnobB, data::kEngineInfo[q.e].b); word(wPack, chop::recipes::kPacks[pack_]); word(wPage, std::to_string(page_ + 1) + " of 10"); for (int i = 0; i < kRows; ++i) word(wRecipe + i, Studio::recipeName(pack_, page_ * kRows + i));
        word(wWhere, where_.empty() ? "Drives" : where_.substr(where_.find_last_of('/') + 1)); word(wSample, q.e == eMist || q.cell() ? st_->sample[lane_][q.e == eMist]->name : "Loads into this lane"); word(wCut, q.pack >= 0 ? "Recipe cut" : q.cut > 0 ? "Cut " + std::to_string(q.cut) : "Cut at hits"); word(wToast, ms() < toastEnd_ ? toast_ : data::kEngineInfo[q.e].what); ready_ = true;
    }
    void publish()
    {
        if (!ready_) return; using namespace id; for (int i = 0; i < vWord && !quit_; ++i) { if (i == Volume || (i >= WithMpc && i <= StepTool) || (i >= tEngine && i < kTapEnd) || moved_[i]) continue; const float n = param(i).toNormalised(plain_[i]); if (std::fabs(getNormalised(i) - n) < 2e-5f) continue; { ours_ = true; setNormalised(i, n); ours_ = false; } notifyHostParameterChanged(i); }
        for (int i = vWord; i < kTotal && !quit_; ++i) { { std::lock_guard<std::mutex> g(wordMu_); if (words_[i - vWord] == text_[i - vWord]) continue; words_[i - vWord] = text_[i - vWord]; } const float v = getNormalised(i) + .0625f; setNormalised(i, v > .95f ? .0625f : v); notifyHostParameterChanged(i); }   // the value moves along with the words, so the MPC reads them again
    }

    struct Want { std::string path; int lane, kind; bool byHand; };
    std::vector<std::unique_ptr<std::string>> names_; std::unique_ptr<Studio> st_; std::atomic<Core*> core_{nullptr}; std::mutex mu_, tapMu_, wordMu_; std::thread brain_, loader_; std::atomic<bool> quit_{false}, awake_{false}, keepPreset_{false}; static thread_local bool ours_; std::atomic<bool> moved_[id::kTotal] = {}; float last_[id::kTotal] = {}; std::vector<Tap> taps_; std::atomic<int> lastTap_[8] = {}; std::atomic<int64_t> tapAt_[8] = {}, presetAt_{0};
    std::vector<uint8_t> stash_; std::atomic<int> shownLane_{1}, kind_[8] = {}, solo_{-1}; int lane_ = 1, preset_ = -1, pack_ = 0, page_ = 0, song_ = -1, scroll_[8] = {}, filePage_ = 0; bool fresh_ = false, loading_ = false, ready_ = false, hasUndo_ = false; Song undo_; std::string path_[8][2], where_, toast_; int64_t toastEnd_ = 0; std::vector<std::string> trail_; std::vector<files::Entry> files_; std::vector<Want> want_;
    float plain_[id::kTotal] = {}; std::string text_[id::kTotal - id::vWord], words_[id::kTotal - id::vWord]; uint32_t hits_ = 0; float phase_ = 0; int held_[128] = {}; double beat_ = 0, bpm_ = 120; bool was_ = false; float gain_ = 1;
public:
    static void* operator new(size_t n) { void* p = ::operator new(n); std::memset(p, 0, n); return p; }
    static void operator delete(void* p) { ::operator delete(p); }
};
thread_local bool Luma8::ours_ = false;
MPC_PLUGIN_ENTRY(Luma8)
