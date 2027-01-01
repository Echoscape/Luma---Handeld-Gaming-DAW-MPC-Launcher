// Luma 8 - the pocket groovebox as an MPC launcher (MPC OS 3.11 or later).
// SPDX-License-Identifier: MIT, Copyright (c) 2026 ECHOSCAPE
//
// launch.sh stops the MPC software, runs this, and starts the MPC software again when it ends, however it ends.
//   luma --run <launcher folder> <ram folder>      play
//   luma --check <launcher folder>                 can this MPC run it? (0 yes; asked before MPC is stopped)
//   luma --render <song.json> <out folder>         a song as WAVs (tests)
//
// Threads: sound (real time), MIDI (plays notes at once, hands everything to the app), files, a slow-screen painter when
// needed, and the app itself: touches, buttons and drawing. Only the app's thread touches the song.
#include "../../shared/studio.h"
#include "canvas.h"
#include "sound.h"
#include "touch.h"
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <deque>
#include <functional>
#include <poll.h>
#include <pthread.h>
#include <sys/stat.h>
#include <thread>

using namespace luma; using Clock = std::chrono::steady_clock; namespace files = chop::files;
constexpr int W = screen::W, H = screen::H;
constexpr uint32_t cBg = 0x111315, cPanel = 0x1d2023, cEdge = 0x363c41, cInk = 0xeff1ee, cDim = 0xa3aba9, cLcd = 0x070808, cLine = 0x86e4ff, cHot = 0xff5cae, cHotInk = 0x2b0418, cSel = 0x35b6ff, cSelInk = 0x03182a, cHeld = 0x3f8ba0;
static const uint32_t kPadCol[8] = {0x86e4ff, 0x35b6ff, 0x7a8cff, 0xbd7bff, 0xff5cae, 0xff9ccb, 0xffd1e6, 0xc8f3ff};
static volatile sig_atomic_t gStop = 0;
static double now() { return std::chrono::duration<double>(Clock::now().time_since_epoch()).count(); }
static std::string env(const char* k, const char* d) { const char* v = std::getenv(k); return v ? v : d; }
static bool readFile(const std::string& p, std::string& s) { FILE* f = std::fopen(p.c_str(), "rb"); if (!f) return false; char b[8192]; size_t n; s.clear(); while ((n = std::fread(b, 1, sizeof b, f)) > 0) s.append(b, n); std::fclose(f); return true; }
static bool writeFile(const std::string& p, const std::string& s) { const std::string t = p + ".new"; FILE* f = std::fopen(t.c_str(), "wb"); if (!f) return false; bool ok = std::fwrite(s.data(), 1, s.size(), f) == s.size() && std::fflush(f) == 0; if (ok) fsync(fileno(f)); ok = std::fclose(f) == 0 && ok; return ok && std::rename(t.c_str(), p.c_str()) == 0; }

#ifdef LUMA_TEST
#include "../test/fake_card.h"
#endif

// ---- a song as WAV files: each loops cleanly, because the end of the last note rings into the start ------------------
static void renderSong(const Studio::Bounce& b, const std::string& dir, const std::function<void(int)>& step)
{
    const int bars = std::max(1, __builtin_popcount((unsigned)b.song.chain)); const size_t n = (size_t)std::lround(bars * 4 * 60.0 / b.song.bpm * 44100);
    for (int w = -1; w < kLanes; ++w) {
        step(w); if (w >= 0) { bool any = false; for (int pt = 0; pt < kPatterns; ++pt) if (b.song.chain ? b.song.chain >> pt & 1 : pt == b.song.pat) { for (auto& s : b.song.lanes[w].steps[pt]) any |= s.n > 0; for (auto& r : b.song.lanes[w].beat[pt]) for (auto v : r) any |= v > 0; } if (!any || b.song.lanes[w].p[pMute] > .5f) continue; }
        auto core = std::make_unique<Core>(); core->setRate(44100); Studio::send(*core, b.song, w, b.clips); float buf[512]; core->process(buf, 2); { Core::Cmd c{}; c.op = 't'; c.a = 1; core->send(c); }
        chop::Sample s; s.sr = 44100; s.L.resize(n); s.R.resize(n); size_t at = 0; const size_t skip = n; while (at < skip + n) { const int k = (int)std::min<size_t>(256, skip + n - at); core->process(buf, k); for (int i = 0; i < k; ++i) if (at + (size_t)i >= skip) { s.L[at + (size_t)i - skip] = buf[i * 2]; s.R[at + (size_t)i - skip] = buf[i * 2 + 1]; } at += (size_t)k; }
        const SongLane& l = b.song.lanes[std::max(0, w)]; const std::string nm = w < 0 ? "Mix" : std::to_string(w + 1) + " " + data::kSounds[l.e][l.i].name; if (files::saveWav(files::join(dir, files::plainName(nm) + ".wav"), s, 0, n) != files::Saved::ok) { step(-2); return; }
    }
    step(99);
}

class App {
public:
    App(std::string self, std::string ram) : self_(std::move(self)), scr_(std::move(ram)) {}
    int run()
    {
        if (!touch_.openPanel()) { std::fprintf(stderr, "no touchscreen\n"); return 4; }
        std::fprintf(stderr, "touch: %s, x %d..%d, y %d..%d\n", touch_.name.c_str(), touch_.minX, touch_.maxX, touch_.minY, touch_.maxY);
        readSettings(); if (!scr_.open(slow_)) { std::fprintf(stderr, "no display\n"); return 3; } std::fprintf(stderr, "screen: %s\n", scr_.slow() ? "slow way" : "fast way");
        painter_ = std::thread([this] { paint(); });
        if (turn_ < 0) { const int r = firstTap(); if (r) { finish(); return r; } }
        st_ = std::make_unique<Studio>(); mkdir((self_ + "/songs").c_str(), 0777); filer_ = std::thread([this] { filer(); });
        std::string t; if (readFile(self_ + "/songs/last", t)) slot_ = std::max(0, std::min(7, std::atoi(t.c_str()) - 1)); openSlot(slot_, true);
        sound_ = std::thread([this] { soundLoop(); }); midi_.openAll(); if (const char* p = std::getenv("LUMA_MIDI")) midi_.addTest(p); live3_ = hw::contains(midi_.model, "LIVE III") || hw::contains(midi_.model, "LIVE 3"); four_ = live3_ || hw::contains(midi_.model, "XL"); pads_ = std::thread([this] { midiLoop(); });
        const int r = loop(); saveNow(); { std::lock_guard<std::mutex> g(jm_); jobs_.push_back(nullptr); } jc_.notify_one(); filer_.join(); lightsOff(); stop_ = true; sound_.join(); pads_.join(); midi_.close(); finish(); return r;
    }
private:
    // ---- settings ----
    void readSettings() { std::string t; if (!readFile(self_ + "/settings.txt", t)) return; int a = -1, b = 0, c = 0, d = 0; if (std::sscanf(t.c_str(), "%d %d %d %d", &a, &b, &c, &d) >= 1) { turn_ = a >= 0 && a < 8 ? a : -1; slow_ = b == 1; pair_ = std::max(0, std::min(31, c)); flip_ = d == 1; } }
    void writeSettings() { char b[64]; std::snprintf(b, sizeof b, "%d %d %d %d\n", turn_, (int)slow_, pair_.load(), (int)flip_); writeFile(self_ + "/settings.txt", b); }

    // ---- sound ----
    void soundLoop()
    {
        sched_param sp{}; sp.sched_priority = 70; if (pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp)) std::fprintf(stderr, "sound: no real-time priority\n"); hw::Output out; std::vector<float> b; bool told = false; double lastTry = 0;
        while (!stop_) {
            if (!open_) {
                if (now() - lastTry < 2 && lastTry > 0) { screen::nap(50); continue; } lastTry = now(); bool ok = false; const auto devs = hw::Output::devices(); if (devs.empty() && !told) std::fprintf(stderr, "sound: no output found\n");
                for (auto& d : devs) { for (const int per : {128, 256}) if ((ok = out.open(d, per, 3))) break; if (ok) break; } told = true; if (!ok) { noSound_ = true; continue; }
                outs_ = out.channels; noSound_ = false; st_->core.setRate(out.rate); b.assign((size_t)out.period * 2, 0.f); open_ = true;
            }
            const double t = now(); st_->core.process(b.data(), out.period); const float load = (float)((now() - t) * out.rate / out.period); load_ = load_ * .99f + load * .01f; if (load > worst_) worst_ = load;
            if (!out.write(b.data(), pair_)) { std::fprintf(stderr, "sound: lost the output: %s\n", std::strerror(errno)); out.close(); open_ = false; } drops_ = out.drops.load(); if (pair_ != lastPair_) { out.clearPairs(); lastPair_ = pair_; }
        }
        std::fprintf(stderr, "sound: %d gaps, busiest %.0f%%\n", drops_.load(), (double)worst_ * 100); out.close();
    }

    // ---- pads, buttons, knobs and keyboards ----
    struct Seen { int port = -1, n = 0; double at = 0; };
    void midiLoop()
    {
        sched_param sp{}; sp.sched_priority = 60; pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp); std::vector<pollfd> f; int logged = 0; static Seen seen[16 * 128];
        while (!stop_) {
            f.clear(); for (auto& p : midi_.ports) f.push_back({p.fd, POLLIN, 0}); if (f.empty()) { screen::nap(50); continue; } if (poll(f.data(), f.size(), 50) <= 0) continue;
            for (size_t i = 0; i < f.size(); ++i) if (f[i].revents) midi_.read((int)i, [&](const hw::Message& m) {
                const auto& p = midi_.ports[i]; if (logged < 300 && m.status != 0xA9) { ++logged; std::fprintf(stderr, "midi in: %s %02X %02X %02X\n", p.name.c_str(), m.status, m.a, m.b); }
                if (p.surface) {                                              // the same press can arrive on two ports: the second copy is dropped
                    if (((m.status & 0xf0) != 0xA0)) { Seen& s = seen[(m.status >> 4 & 7) * 256 + (m.status & 15 ? 128 : 0) + m.a]; const double t = now(); if (s.n > 0 && s.port != (int)i && t - s.at < .05) { --s.n; return; } if (s.port != (int)i || t - s.at > .05) s.n = 0; s.port = (int)i; s.at = t; ++s.n; }
                    surface(m);
                } else keyboard(m);
            });
        }
    }
    static int padOf(int note) { static const int map[16] = {37, 36, 42, 82, 40, 38, 46, 44, 48, 47, 45, 43, 49, 55, 51, 53}; for (int i = 0; i < 16; ++i) if (map[i] == note) return i; return -1; }
    void surface(const hw::Message& m)
    {
        const int kind = m.status & 0xf0, ch = m.status & 15; const bool on = kind == 0x90 && m.b > 0;
        if (ch == 9 && (kind == 0x90 || kind == 0x80)) { const int p = padOf(m.a); if (p >= 0) pad(p, on, m.b); return; }
        if (kind == 0x90 || kind == 0x80) post({on ? 'B' : 'b', m.a, m.b}); else if (kind == 0xB0 && ch == 0) post({'C', m.a, m.b});
    }
    void pad(int p, bool on, int vel)
    {
        if (on) { if (padDown_[p]) return; padDown_[p] = true; if (padPlays_ && !shift_) { const int li = padLane_, row = padRow(p); padLaneHeld_[p] = li; send('n', li, row, 200 + p, 1, (float)std::max(20, vel) / 127.f); post({'N', row, vel}); } else post({'P', p, vel}); }
        else { padDown_[p] = false; if (padLaneHeld_[p] >= 0) { send('n', padLaneHeld_[p], 0, 200 + p, 0, 0); padLaneHeld_[p] = -1; } }
    }
    int padRow(int p) const { return padKind_ == 2 ? p & 7 : padKind_ == 1 ? padBank_ * 16 + p : padBase_ + p; }   // drums, chops, notes of the scale
    void keyboard(const hw::Message& m)
    {
        const int kind = m.status & 0xf0; if (kind != 0x90 && kind != 0x80) return; const bool on = kind == 0x90 && m.b; const int li = padLane_; static int held[128]; static bool init = false; if (!init) { std::fill(held, held + 128, -1); init = true; }
        if (!on) { if (held[m.a] >= 0) send('n', held[m.a], 0, 300 + m.a, 0, 0); held[m.a] = -1; return; }
        held[m.a] = li; if (padKind_) send('n', li, padKind_ == 2 ? (m.a - 36) & 7 : std::max(0, m.a - 36), 300 + m.a, 1, (float)m.b / 127.f); else send('m', li, m.a, 300 + m.a, 1, (float)m.b / 127.f);
    }
    void send(char o, int a, int b, int c, int d, float f) { Core::Cmd q{}; q.op = o; q.a = a; q.b = b; q.c = c; q.d = d; q.f = f; st_->core.send(std::move(q)); }
    struct Event { char kind; int a, b; }; void post(Event e) { std::lock_guard<std::mutex> g(em_); if (events_.size() < 4096) events_.push_back(e); }
    void light(int cc, int v) { if (cc < 0) return; if (ledWas_[cc] == v) return; ledWas_[cc] = v; const uint8_t d[3] = {0xB0, (uint8_t)cc, (uint8_t)v}; midi_.send(d, 3); }
    void padColour(int p, uint32_t c, int level)
    {
        const uint32_t x = (c >> 16 & 255) * (uint32_t)level / 512 << 16 | (c >> 8 & 255) * (uint32_t)level / 512 << 8 | (c & 255) * (uint32_t)level / 512; if (padWas_[p] == x) return; padWas_[p] = x;
        static const struct { const char* name; uint8_t id; } ids[] = {{"LIVE III", 0x58}, {"LIVE II", 0x47}, {"LIVE", 0x3B}, {"XL", 0x5A}, {"TOUCH", 0x37}, {"ONE+", 0x56}, {"ONE PLUS", 0x56}, {"ONE G2", 0x00}, {"ONE", 0x46}, {"KEY 61", 0x4B}, {"KEY61", 0x4B}, {"KEY 37 G2", 0x01}, {"KEY 37", 0x57}, {"KEY37", 0x57}, {"X", 0x3A}};
        int id = -1; for (auto& i : ids) if (hw::contains(midi_.model, i.name)) { id = i.id; break; } if (id < 0) return;
        for (int k = 0; k < (four_ ? 4 : 1); ++k) { const uint8_t d[12] = {0xF0, 0x47, 0x7F, (uint8_t)id, 0x65, 0, 4, (uint8_t)(four_ ? p * 4 + k : p), (uint8_t)(x >> 16 & 127), (uint8_t)(x >> 8 & 127), (uint8_t)(x & 127), 0xF7}; midi_.send(d, 12); }
    }
    void lights()
    {
        const int step = st_->core.stepNow, pt = st_->core.patNow; const bool play = st_->core.playingNow; const SongLane& l = st_->song.lanes[lane_]; const int scale = (int)scaleSteps(st_->song.scale).size();
        for (int p = 0; p < 16; ++p) {
            uint32_t c = kPadCol[lane_]; int v = 0;
            if (shift_) { c = p < 8 ? kPadCol[p] : 0; v = p == lane_ ? 255 : 70; }
            else if (padPlays_) { const int r = padRow(p); if (padDown_[p]) { c = 0xffffff; v = 255; } else if (l.cell()) { c = kPadCol[p & 7]; v = r < (int)st_->cuts[lane_].size() ? 110 : 0; } else if (l.drum()) { c = kPadCol[r]; v = p < 8 ? 130 : 50; } else v = ((r % scale) + scale) % scale == 0 ? 200 : 45; }
            else if (page_ == 1) { const bool hit = l.drum() ? l.beat[pat_][(size_t)(row_ & 7)][(size_t)p] : l.steps[pat_][p].n > 0; v = hit ? 220 : p % 4 == 0 ? 40 : 16; if (play && pt == pat_ && p == step) { c = 0xffffff; v = 255; } }
            else { const int k = p & 7; c = kPadCol[k]; v = p < 8 ? (st_->silent(k) ? 12 : 90 + (int)(165 * std::min(1.f, st_->core.level[k] * 2))) : st_->solo == k ? 255 : 25; if (p >= 8) c = 0xffffff; }
            padColour(p, c, v);
        }
        light(live3_ ? 86 : 82, play ? 3 : 1); light(live3_ ? 101 : 73, rec_ ? 3 : 1); light(live3_ ? 85 : 81, play ? 1 : 0); light(52, page_ == 0 ? 3 : 1); light(live3_ ? 33 : -1, page_ == 2 ? 3 : 1); light(11, !l.cell() && !l.drum() && l.p[pArp] > .5f ? 3 : 1); light(44, page_ == 2 ? 3 : 1); light(67, hasUndo_ ? 3 : 0); light(49, shift_ ? 3 : 1);
        const int bank = padKind_ == 0 ? octave_ + 1 : (int)padBank_; for (int i = 0; i < 4; ++i) light(35 + i, bank == i ? 3 : 1); light(53, play && step % 4 == 0 ? 3 : 0);
    }
    void lightsOff() { for (int p = 0; p < 16; ++p) padColour(p, 0, 0); for (int i = 0; i < 128; ++i) if (ledWas_[i] > 0) light(i, 0); for (int i = 0; i < 10; ++i) { midi_.flush(); screen::nap(5); } }
    void syncPads() { const SongLane& l = st_->song.lanes[lane_]; if (lane_ != padLane_) send('l', lane_, 0, 0, 0, 0); padLane_ = lane_; padKind_ = l.drum() ? 2 : l.cell() ? 1 : 0; padBase_ = octave_ * (int)scaleSteps(st_->song.scale).size(); padPlays_ = over_ == oNone ? page_ == 0 || page_ == 3 || (page_ == 1 && stepPads_ == 0) : true; }

    // ---- the slow files: loading, saving, making WAVs ----
    void job(std::function<void()> f) { { std::lock_guard<std::mutex> g(jm_); jobs_.push_back(std::move(f)); } jc_.notify_one(); }
    void later(std::function<void()> f) { std::lock_guard<std::mutex> g(em_); done_.push_back(std::move(f)); }
    void filer() { while (true) { std::function<void()> f; { std::unique_lock<std::mutex> g(jm_); jc_.wait(g, [this] { return !jobs_.empty(); }); f = std::move(jobs_.front()); jobs_.pop_front(); } if (!f) return; f(); } }
    std::string songFile(int s) const { return self_ + "/songs/song" + std::to_string(s + 1) + ".json"; }
    std::string clipFile(int s, int li, int k) const { return self_ + "/songs/song" + std::to_string(s + 1) + "-" + std::to_string(li + 1) + (k ? "-mist.wav" : "-cell.wav"); }
    void saveNow()
    {
        if (!st_ || !st_->changed) return; st_->changed = false; const std::string t = toJson(st_->song), p = songFile(slot_); const int s = slot_; job([this, t, p, s] { if (!writeFile(p, t) || !writeFile(self_ + "/songs/last", std::to_string(s + 1))) later([this] { toast("Can't save: is the drive full or locked?"); }); });
    }
    void openSlot(int s, bool first = false)
    {
        if (!first) saveNow(); send('t', 0, 0, 0, 0, 0); slot_ = s; hasUndo_ = false; for (int i = 0; i < kLanes; ++i) for (int k = 0; k < 2; ++k) st_->resetSample(i, k); std::string t; Song n; const bool any = readFile(songFile(s), t), ok = any && fromJson(t, n);
        if (any && !ok) { std::rename(songFile(s).c_str(), (songFile(s) + ".damaged").c_str()); toast("That song could not be read. It is kept as .damaged"); }
        if (ok) st_->replace(n); else if (first && !any) st_->loadDemo(); else st_->replace(blankSong()); pat_ = st_->song.pat; st_->changed = !any; const int ticket = ++ticket_;
        for (int i = 0; i < kLanes; ++i) for (int k = 0; k < 2; ++k) if (!st_->song.lanes[i].smp[k].empty()) { const std::string f = clipFile(s, i, k), nm = st_->song.lanes[i].smp[k]; job([this, f, nm, i, k, ticket] { auto q = std::make_shared<chop::Sample>(); const bool got = files::load(f, *q) && Studio::prepare(*q, k == 0); q->name = nm; later([this, q, got, i, k, ticket, nm] { if (ticket != ticket_) return; if (got) { st_->setSample(i, k, q); st_->changed = false; } else toast("The sample " + nm + " is missing"); dirty_ = true; }); }); }
        song_ = -1; for (int i = 0; i < 8; ++i) used_[i] = access(songFile(i).c_str(), F_OK) == 0; used_[s] = true; if (!first) job([this, s] { writeFile(self_ + "/songs/last", std::to_string(s + 1)); }); dirty_ = true;
    }
    void loadSample(const std::string& path, const std::string& name)
    {
        const int li = lane_, k = st_->song.lanes[li].e == eMist, s = slot_, ticket = ticket_; toast("Loading " + name); job([=] {
            auto q = std::make_shared<chop::Sample>(); if (!files::load(path, *q) || !Studio::prepare(*q, k == 0)) { later([this, name] { toast("Can't read " + name); }); return; } std::string nm = name.substr(0, name.find_last_of('.')); q->name = nm; const bool kept = files::saveWav(clipFile(s, li, k), *q, 0, q->frames()) == files::Saved::ok;
            later([=] { if (ticket != ticket_) return; mark(); st_->setSample(li, k, q); if (!k) { auto& l = st_->song.lanes[li]; bool any = false; for (auto& x : l.steps[pat_]) any |= x.n > 0; if (!any) for (int i = 0; i < kSteps; ++i) { Step x; x.n = 1; x.deg[0] = (int8_t)i; x.vel = 105; l.steps[pat_][i] = x; st_->sendStep(li, pat_, i); } } hasUndo_ = false; toast(kept ? nm + " is loaded" : "Loaded, but it can't be kept with the song"); dirty_ = true; });
        });
    }
    void exportWavs()
    {
        if (exporting_) return; exporting_ = true; const auto b = st_->forBounce(); const std::string name = "Song " + std::to_string(slot_ + 1) + " " + std::to_string(b.song.bpm) + " BPM"; toast("Making WAVs, keep playing");
        job([=] { std::string home = self_; for (int i = 0; i < 2; ++i) home = home.substr(0, home.find_last_of('/')); if (home.size() > 14 && home.compare(home.size() - 14, 14, "/MPC Documents") == 0) home.resize(home.size() - 14); if (home.empty()) home = "/"; const std::string base = files::join(home, "Luma"); mkdir(base.c_str(), 0777); std::string dir;
            if (files::newFolder(base, name, dir) != files::Saved::ok) { later([this] { exporting_ = false; toast("Can't write to this drive"); }); return; }
            renderSong(b, dir, [=](int w) { later([=] { if (w == -2) { exporting_ = false; toast("The drive is full or locked"); } else if (w == 99) { exporting_ = false; toast("Saved in Luma / " + dir.substr(dir.find_last_of('/') + 1), 8); } }); });
        });
    }
    void browse(const std::string& path, const std::string& title)
    {
        job([=] { std::vector<files::Entry> v; if (path.empty()) v = files::drives(env("LUMA_MEDIA", "/media")); else { files::list(path, v, true); } later([=] { if (over_ != oFiles) return; files_ = v; where_ = path; whereName_ = title; filePage_ = 0; fileSel_ = 0; dirty_ = true; }); });
    }

    // ---- undo: one step back ----
    void mark() { undo_ = st_->song; hasUndo_ = true; }
    void undo() { if (!hasUndo_) { toast("Nothing to undo"); return; } Song s = st_->song; const int keep = st_->solo; st_->replace(undo_); st_->solo = keep; undo_ = s; st_->changed = true; toast("Undone. Press again to bring it back"); dirty_ = true; }

    // ---- drawing helpers. Every button also says what a touch on it does ----
    struct Zone { int x, y, w, h; std::function<void(int, int)> press, move; std::function<void()> release; };
    void zone(int x, int y, int w, int h, std::function<void(int, int)> p, std::function<void(int, int)> m = nullptr, std::function<void()> r = nullptr) { if (building_) zones_.push_back({x, y, w, h, std::move(p), std::move(m), std::move(r)}); }
    enum Look { Plain, On, Hot, Dark };
    void btn(int x, int y, int w, int h, const std::string& s, int look, std::function<void()> f, int font = kBold)
    {
        const uint32_t fill = look == On ? cSel : look == Hot ? cHot : look == Dark ? 0x16191b : cPanel, ink = look == On ? cSelInk : look == Hot ? cHotInk : cInk; c_.card(x, y, w, h, 12, fill, look == On || look == Hot ? fill : cEdge, 2); c_.text(font, x + w / 2, y + h / 2, s, ink, Canvas::Centre, w - 12); zone(x, y, w, h, [f](int, int) { f(); });
    }
    struct Knob { std::string name, text; float v; std::function<void(float)> turn; };
    void setKnob(int i, std::string n, std::string t, float v, std::function<void(float)> f) { knob_[i] = {std::move(n), std::move(t), v, std::move(f)}; }
    void paramKnob(int i, int k) { const int li = lane_; const float v = st_->song.lanes[li].p[k]; setKnob(i, st_->paramName(li, k), st_->valueText(li, k, v), v, [this, li, k](float d) { st_->set(li, k, std::max(0.f, std::min(1.f, st_->song.lanes[li].p[k] + d))); }); }
    void wholeKnob(int i, const char* n, std::string t, int v, int lo, int hi, std::function<void(int)> f) { setKnob(i, n, std::move(t), hi > lo ? (float)(v - lo) / (float)(hi - lo) : 0, [this, i, v, lo, hi, f](float d) { acc_[i] += d * (float)std::max(10, hi - lo); const int s = (int)acc_[i]; if (!s) return; acc_[i] -= (float)s; f(std::max(lo, std::min(hi, v + s))); }); }
    void knobs()
    {
        for (int i = 0; i < 4; ++i) { const int x = 952, y = 92 + i * 153, h = 147; c_.card(x, y, 312, h, 16, cPanel, cEdge, 2); const Knob& k = knob_[i]; if (k.name.empty()) continue;
            c_.dial(x + 72, y + h / 2 + 4, 50, 13, k.v, cSel, cHot, 0x363c41); c_.text(kText, x + 140, y + 46, k.name, cDim, Canvas::Left, 164); c_.text(kTitle, x + 140, y + 90, k.text, cInk, Canvas::Left, 166);
            zone(x, y, 312, h, [](int, int) {}, [this, i](int dx, int dy) { turnKnob(i, (float)(dx - dy) / 300.f); }); }
    }
    void turnKnob(int i, float d) { if (!knob_[i].name.empty() && knob_[i].turn) { knob_[i].turn(d); dirty_ = true; refreshKnobs(); } }
    void refreshKnobs() { building_ = false; const int a = c_.x0, b = c_.y0, c = c_.x1, d = c_.y1; c_.clip(0, 0, 0, 0); pageKnobs(); c_.x0 = a; c_.y0 = b; c_.x1 = c; c_.y1 = d; building_ = true; }   // so the next click counts on from here
    void toast(const std::string& s, double secs = 3) { toast_ = s; toastEnd_ = now() + secs; dirty_ = true; }

    // ---- pages ----
    enum Over { oNone, oSounds, oRecipes, oFiles, oSettings, oQuit, oClear, oStarters };
    void pickLane(int i) { lane_ = (i + 8) & 7; bank_ = 0; row_ = 0; sel_ = 0; group_ = std::min(group_, groups() - 1); dirty_ = true; }
    int groups() const { return st_->song.lanes[lane_].synth() ? 5 : 3; }
    void setPage(int p) { page_ = p; over_ = oNone; dirty_ = true; }
    void play() { const bool on = !st_->core.playingNow; send('t', on, 0, 0, 0, 0); if (!on) { rec_ = false; } dirty_ = true; }
    void pattern(int p) { pat_ = p; st_->song.pat = p; send('q', p, 0, 0, 0, 0); st_->changed = true; dirty_ = true; }

    void pageKnobs()
    {
        for (auto& k : knob_) k = {}; SongLane& l = st_->song.lanes[lane_]; Song& s = st_->song;
        if (page_ == 0) {
            static const int syn[5][4] = {{pA, pB, pCut, pRes}, {pAtt, pDec, pSus, pRel}, {pRate, pOct, pGate, pSwing}, {pDrive, pChorus, pDelay, pReverb}, {pFenv, pGlide, pVib, pPan}}, oth[3][4] = {{pA, pB, pCut, pRes}, {pDrive, pChorus, pDelay, pReverb}, {pSwing, pPan, pLevel, -1}}; for (int i = 0; i < 4; ++i) { const int k = l.synth() ? syn[group_][i] : oth[group_][i]; if (k >= 0) paramKnob(i, k); }
        } else if (page_ == 1) {
            if (l.drum()) { paramKnob(0, pA); paramKnob(1, pB); paramKnob(2, pSwing); paramKnob(3, pLevel); return; }
            Step& x = l.steps[pat_][sel_]; const int li = lane_, pt = pat_, i = sel_; const auto upd = [this, li, pt, i] { st_->sendStep(li, pt, i); st_->changed = true; dirty_ = true; }; const std::string at = "Step " + std::to_string(sel_ + 1) + " "; if (!x.n) { setKnob(0, at + "is empty", "Tap it", 0, [](float) {}); paramKnob(3, pSwing); return; }
            wholeKnob(0, (at + "force").c_str(), std::to_string(x.vel), x.vel, 1, 127, [&x, upd](int v) { x.vel = (uint8_t)v; upd(); }); wholeKnob(1, (at + "length").c_str(), std::to_string(x.len), x.len, 1, 16, [&x, upd](int v) { x.len = (uint8_t)v; upd(); });
            if (l.cell()) { wholeKnob(2, (at + "pitch").c_str(), (x.pit > 0 ? "+" : "") + std::to_string(x.pit), x.pit, -24, 24, [&x, upd](int v) { x.pit = (int8_t)v; upd(); }); wholeKnob(3, (at + "repeats").c_str(), std::to_string(x.reps), x.reps, 1, 8, [&x, upd](int v) { x.reps = (uint8_t)v; upd(); }); } else { const int lo = x.deg[0]; wholeKnob(2, (at + "note").c_str(), st_->noteName(lane_, lo), lo, -14, 28, [&x, upd, lo](int v) { for (int q = 0; q < x.n; ++q) x.deg[q] = (int8_t)std::max(-60, std::min(60, x.deg[q] + v - lo)); upd(); }); paramKnob(3, pSwing); }
        } else if (page_ == 2) { paramKnob(0, pLevel); paramKnob(1, pPan); paramKnob(2, pDelay); paramKnob(3, pReverb); }
        else {
            wholeKnob(0, "Tempo", std::to_string(s.bpm), s.bpm, 40, 240, [this](int v) { st_->song.bpm = v; st_->sendSong(); st_->changed = true; dirty_ = true; }); wholeKnob(1, "Key", kNoteNames[s.root], s.root, 0, 11, [this](int v) { st_->song.root = v; st_->sendSong(); st_->changed = true; dirty_ = true; });
            wholeKnob(2, "Scale", kScaleNames[s.scale], s.scale, 0, 7, [this](int v) { st_->song.scale = v; st_->sendSong(); st_->changed = true; dirty_ = true; }); setKnob(3, "Pump", std::to_string((int)std::lround(s.pump * 100)), s.pump, [this](float d) { st_->song.pump = std::max(0.f, std::min(1.f, st_->song.pump + d)); st_->sendSong(); st_->changed = true; });
        }
    }
    void bars()
    {
        static const char* const names[4] = {"Sound", "Steps", "Mix", "Song"}; for (int i = 0; i < 4; ++i) btn(16 + i * 138, 12, 130, 68, names[i], page_ == i ? On : Plain, [this, i] { setPage(i); });
        const Song& s = st_->song; c_.text(kBig, 590, 34, std::to_string(s.bpm) + " BPM", cInk); c_.text(kText, 590, 64, std::string(kNoteNames[s.root]) + " " + kScaleNames[s.scale], cDim); zone(576, 8, 170, 76, [this](int, int) { setPage(3); });
        c_.card(756, 12, 96, 68, 12, rec_ ? cHot : cPanel, rec_ ? cHot : cEdge, 2); c_.box(790, 32, 28, 28, 14, rec_ ? cHotInk : cHot); zone(756, 12, 96, 68, [this](int, int) { record(); });
        const bool on = st_->core.playingNow; c_.box(860, 12, 132, 68, 12, cHot); if (on) c_.box(912, 32, 28, 28, 4, cHotInk); else c_.tri(914, 46, 28, cHotInk); zone(860, 12, 132, 68, [this](int, int) { play(); }); drawnPlay_ = on;
        btn(1016, 12, 248, 68, "Back to MPC", Dark, [this] { over_ = oQuit; dirty_ = true; });
        for (int i = 0; i < 8; ++i) laneTab(i);
    }
    void laneTab(int i)
    {
        const int x = 16 + i * 157, y = 712, w = 149, h = 76; const bool on = i == lane_, off = st_->silent(i); c_.card(x, y, w, h, 12, on ? 0x1b3a50 : cPanel, on ? cSel : cEdge, on ? 3 : 2); c_.text(kBig, x + 14, y + 24, std::to_string(i + 1), off ? 0x5c6468 : on ? cLine : cInk); c_.text(kTiny, x + w - 12, y + 24, off ? "muted" : st_->engineName(i), cDim, Canvas::Right, 100); c_.text(kTiny, x + 14, y + 48, st_->soundName(i), off ? 0x5c6468 : cInk, Canvas::Left, w - 24);
        const float v = std::min(1.f, std::sqrt(std::max(0.f, st_->core.level[i].load())) * 1.1f); c_.box(x + 12, y + 62, w - 24, 6, 3, cLcd); if (v > .03f) c_.box(x + 12, y + 62, (int)((float)(w - 24) * v), 6, 3, v > .9f ? cHot : cLine); zone(x, y, w, h, [this, i](int, int) { pickLane(i); });
    }
    void record() { if (rec_) rec_ = false; else { rec_ = true; if (!st_->core.playingNow) send('t', 1, 0, 0, 0, 0); mark(); toast("Recording: play the pads"); } dirty_ = true; }

    static constexpr int kLx = 16, kLy = 172, kLw = 924, kLh = 348;
    void soundPage()
    {
        SongLane& l = st_->song.lanes[lane_]; const auto step = [this](int d) { SongLane& q = st_->song.lanes[lane_]; const int n = data::kEngineInfo[q.e].sounds; st_->pickSound(lane_, q.e, (q.i + d + n) % n); dirty_ = true; };
        btn(16, 92, 80, 72, "<", Plain, [step] { step(-1); }, kBig); btn(860, 92, 80, 72, ">", Plain, [step] { step(1); }, kBig); c_.card(104, 92, 748, 72, 14, cPanel, cEdge, 2); c_.text(kTitle, 128, 128, st_->soundName(lane_), cInk, Canvas::Left, 380); c_.text(kText, 828, 128, std::string(st_->engineName(lane_)) + " · change", cLine, Canvas::Right, 300); zone(104, 92, 748, 72, [this](int, int) { engine_ = st_->song.lanes[lane_].e; over_ = oSounds; dirty_ = true; });
        lcd();
        static const char* const g5[5] = {"Tone", "Envelope", "Arp", "Effects", "Motion"}; static const char* const g3[3] = {"Tone", "Effects", "Feel"}; const int n = groups(), gw = (924 - (n - 1) * 8) / n; for (int i = 0; i < n; ++i) btn(16 + i * (gw + 8), 530, gw, 62, l.synth() ? g5[i] : g3[i], group_ == i ? On : Plain, [this, i] { group_ = i; dirty_ = true; });
        // keys on the screen: the same sixteen as the pads
        const int q = l.drum() ? 8 : 16, kw = (924 - (q - 1) * 6) / q; const int size = (int)scaleSteps(st_->song.scale).size();
        for (int i = 0; i < q; ++i) { const int r = padRow(i), x = 16 + i * (kw + 6); const bool lit = touchKey_[i]; const bool root = l.synth() && ((r % size) + size) % size == 0, none = l.cell() && r >= (int)st_->cuts[lane_].size(); c_.card(x, 602, kw, 98, 10, lit ? cLine : none ? cBg : root ? 0x24506a : cPanel, lit ? cLine : cEdge, 2);
            if (!none) c_.text(l.drum() ? kTiny : kText, x + kw / 2, 678, l.drum() ? data::kDrumNames[i] : l.cell() ? std::to_string(r + 1) : st_->noteName(lane_, r), lit ? cSelInk : root ? cInk : cDim, Canvas::Centre, kw - 2);
            zone(x, 602, kw, 98, [this, i, r](int, int) { touchKey_[i] = true; send('n', lane_, r, 100 + i, 1, .85f); noteIn(r, 105); dirty_ = true; }, nullptr, [this, i, li = lane_] { touchKey_[i] = false; send('n', li, 0, 100 + i, 0, 0); dirty_ = true; }); }
    }
    void lcd()
    {
        SongLane& l = st_->song.lanes[lane_]; c_.card(kLx, kLy, kLw, kLh, 16, cLcd, cEdge, 2); picture();
        c_.text(kText, kLx + 24, kLy + 26, l.cell() ? st_->sample[lane_][0]->name : l.e == eMist ? st_->sample[lane_][1]->name : data::kEngineInfo[l.e].what, cLine, Canvas::Left, 560);
        std::vector<std::pair<std::string, std::function<void()>>> b; std::vector<int> look; const auto add = [&](const std::string& s, int lk, std::function<void()> f) { b.push_back({s, std::move(f)}); look.push_back(lk); };
        if (l.synth()) {
            const int arp = (int)l.p[pArp], ch = (int)l.p[pChord]; add(std::string("Arp ") + kArpNames[arp], arp ? On : Plain, [this, arp] { st_->set(lane_, pArp, (float)((arp + 1) % 6)); dirty_ = true; }); add(kChordNames[ch], ch ? On : Plain, [this, ch] { st_->set(lane_, pChord, (float)((ch + 1) % 6)); dirty_ = true; });
            add("Oct −", Plain, [this] { st_->set(lane_, pOctave, std::max(-3.f, st_->song.lanes[lane_].p[pOctave] - 1)); dirty_ = true; }); add("Oct +", Plain, [this] { st_->set(lane_, pOctave, std::min(3.f, st_->song.lanes[lane_].p[pOctave] + 1)); dirty_ = true; }); if (l.e == eMist) add("Load sample", Hot, [this] { openFiles(); });
        } else if (l.cell()) {
            add(l.pack >= 0 ? Studio::recipeName(l.pack, l.recipe) : "Recipes", l.pack >= 0 ? On : Hot, [this] { const SongLane& q = st_->song.lanes[lane_]; if (q.pack >= 0) { pack_ = q.pack; rpage_ = q.recipe / 20; } over_ = oRecipes; dirty_ = true; }); add(l.cut > 0 ? "Cut " + std::to_string(l.cut) : "Cut at hits", l.pack < 0 ? On : Plain, [this] { static const int c[5] = {8, 16, 32, 64, 0}; int i = 0; while (i < 4 && c[i] != st_->song.lanes[lane_].cut) ++i; mark(); st_->setCut(lane_, c[(i + 1) % 5]); dirty_ = true; });
            add("Load sample", Hot, [this] { openFiles(); }); if (!st_->builtIn(lane_, 0)) add("Use demo", Plain, [this] { st_->resetSample(lane_, 0); st_->changed = true; dirty_ = true; });
        } else { const int kit = (int)l.p[pKit]; for (int i = 0; i < 4; ++i) add("Kit " + std::to_string(i + 1), kit == i ? On : Plain, [this, i] { st_->set(lane_, pKit, (float)i); dirty_ = true; }); add("Next groove", Hot, [this] { mark(); toast(std::string("Groove: ") + st_->groove(lane_, pat_)); }); }
        const int n = (int)b.size(), w = (kLw - 32 - (n - 1) * 10) / n; for (int i = 0; i < n; ++i) btn(kLx + 16 + i * (w + 10), kLy + kLh - 76, w, 60, b[(size_t)i].first, look[(size_t)i], b[(size_t)i].second);
    }
    void openFiles() { over_ = oFiles; dirty_ = true; if (where_.empty() && files_.empty()) browse("", "Drives"); }
    static float shape(int e, float x, float z, float t, float a, float b)
    {
        const float ev = std::min(1.f, std::min(x * 9, (1 - x) * 9)); const auto G = [](float p, float c, float w) { return std::exp(-((p - c) * (p - c)) / (w * w)); }; const auto h = [](float n) { const float s = std::sin(n * 127.1f) * 43758.5f; return s - std::floor(s); };
        switch (e) {
            case 0: { float s = 0; for (int i = -1; i < 2; ++i) { const float p = x * 4 + z * (1 + b) + t * .25f + (float)i * z * (.05f + a * .3f), q = p - std::floor(p); s += q < .88f ? q / .88f * 2 - 1 : 1 - (q - .88f) / .12f * 2; } return ev * s * .3f; }
            case 1: return ev * .75f * std::sin(kTau * 2.2f * x + t + (.4f + z * 3.6f * (b + .15f)) * std::sin(kTau * (3 + std::round(a * 6)) * x - t * .8f));
            case 2: { const float m = z * .8f + a * .5f + std::sin(t * .4f) * .15f, p = kTau * 3 * x + t * .5f, s = std::sin(p); return ev * .7f * ((1 - m) * s + m * std::tanh(s * (3 + b * 9)) * std::cos(p * .5f * (1 + b))); }
            case 3: { static const float nn[4] = {0, .33f, .66f, 1}; const float q = std::floor(x * 32) / 32, r = std::floor(z * 8), n = nn[(int)(r + std::floor(t * 3)) & 3], d = .2f + a * .5f, p = q * (3 + n * 3); return x > .03f && x < .97f ? (p - std::floor(p) < d ? .6f : -.45f) : 0; }
            case 4: { const float d = std::exp(-(1 - z) * 2.2f); float s = 0; for (int n = 1; n < 7; ++n) { const float f = (float)n; s += std::sin(kPi * f * x) * std::sin(f * (.22f + a * .4f) * kPi) / f * std::cos(t * f * 1.4f - z * f * 2) * (n > 2 ? .4f + b : 1); } return s * (.35f + d * .6f); }
            case 5: { float s = 0; const float r = std::floor(z * 26); for (int i = 0; i < 4; ++i) { const float f = (float)i; s += G(x, h(r * 7 + f * 3.7f), .012f + a * .05f) * (.5f + .5f * std::sin(t * (1 + h(f + r)) + h(r + f * 9) * 9)); } return s * .9f; }
            default: { const float v = a * 1.4f + z * .7f + std::sin(t * .5f) * .3f; return G(x, .16f + .08f * std::sin(v * 3), .05f) * 1.2f + G(x, .4f + .16f * std::sin(v * 2 + 1), .055f) * .9f + G(x, .68f + .06f * std::cos(v * 4), .05f) * .55f; }
        }
    }
    void picture()
    {
        const SongLane& l = st_->song.lanes[lane_]; const int x0 = kLx + 2, y0 = kLy + 44, w = kLw - 4, h = kLh - 44 - 84; if (c_.out(x0, y0, w, h)) return;
        if (l.cell()) {
            const auto& s = *st_->sample[lane_][0]; const auto& cu = st_->cuts[lane_]; const int now = st_->core.playingNow && l.steps[st_->core.patNow][std::max(0, st_->core.stepNow.load())].n ? l.steps[st_->core.patNow][std::max(0, st_->core.stepNow.load())].deg[0] : -1; const float N = (float)std::max<size_t>(1, s.frames());
            for (size_t i = 0; i < cu.size(); ++i) { const int a = x0 + 14 + (int)((float)cu[i] / N * (float)(w - 28)), b = x0 + 14 + (int)((i + 1 < cu.size() ? (float)cu[i + 1] : N) / N * (float)(w - 28)); c_.rect(a + 1, y0, std::max(1, b - a - 2), h, kPadCol[i & 7], (int)i == now ? 130 : (int)i / 16 == bank_ ? 56 : 20); }
            for (int i = 0; i < 180; ++i) { int p = 0; for (int k = i * 2048 / 180; k < (i + 1) * 2048 / 180 && k < (int)s.peaks.size(); ++k) p = std::max<int>(p, s.peaks[(size_t)k]); const int z = std::max(1, p * h * 46 / 25500); c_.rect(x0 + 14 + i * (w - 28) / 180, y0 + h / 2 - z, 3, z * 2, cLine); } return;
        }
        if (l.drum()) {                                                    // the eight drums, lighting up as they play
            const int step = st_->core.stepNow, pt = st_->core.patNow; for (int i = 0; i < 8; ++i) { const int bw = (w - 28 - 7 * 10) / 8, x = x0 + 14 + i * (bw + 10); const bool hit = st_->core.playingNow && step >= 0 && l.beat[pt][(size_t)i][(size_t)step]; c_.box(x, y0, bw, h, 14, kPadCol[i], hit ? 255 : 42); c_.text(kTiny, x + bw / 2, y0 + h / 2, data::kDrumNames[i], hit ? cLcd : cInk, Canvas::Centre); } return;
        }
        constexpr int R = 20, M = 72; const float a = l.p[pA], b = l.p[pB], lv = std::min(1.f, st_->core.level[lane_] * 3.2f), cut = .5f + l.p[pCut] * .6f, hh = (float)h * 1.28f;
        for (int i = 0; i < R; ++i) {
            const float z = (float)i / (R - 1), s = .58f + .46f * z, by = (float)y0 + hh * (.17f + .56f * std::pow(z, 1.25f)), rw = (float)w * .93f * s, rx = (float)x0 + ((float)w - rw) / 2, amp = hh * .17f * s * cut * (.45f + .8f * lv); const int al = (int)((.14f + .86f * z * z) * 255); const uint32_t col = i == R - 1 && lv > .05f ? cHot : cLine;
            float py[M + 1]; const int live = R - 1 - i; for (int j = 0; j <= M; ++j) { const float x = (float)j / M; py[j] = by - shape(l.e, x, z, tm_, a, b) * amp - (live < rows_ ? row_s_[(rowAt_ + live) % 24][j] * hh * .3f * s * std::min(1.f, std::min(x * 9, (1 - x) * 9)) : 0); }
            for (int j = 0; j < M; ++j) { const float ax = rx + rw * (float)j / M, bx = rx + rw * (float)(j + 1) / M; for (int x = (int)ax; x < (int)bx; ++x) { const int yy = (int)(py[j] + (py[j + 1] - py[j]) * ((float)x - ax) / (bx - ax)); for (int y = std::max(yy, c_.y0); y < std::min(c_.y1, std::min(y0 + h, (int)(by + hh * .12f))); ++y) if (x >= c_.x0 && x < c_.x1) c_.px[(size_t)(y * W + x)] = cLcd; } }
            for (int j = 0; j < M; ++j) c_.line(rx + rw * (float)j / M, std::max((float)y0, py[j]), rx + rw * (float)(j + 1) / M, std::max((float)y0, py[j + 1]), 1.3f + 1.8f * z, col, al);
        }
    }
    void animate(float dt)
    {
        const float lv = std::min(1.f, st_->core.level[lane_] * 3.2f); const uint32_t h = st_->core.hits; if (h != hits_) { punch_ = std::min(3.f, punch_ + 1.2f); hits_ = h; } tm_ += dt * (.5f + lv * 1.4f + punch_); punch_ *= .9f; rowAt_ = (rowAt_ + 23) % 24; for (int j = 0; j <= 72; ++j) row_s_[rowAt_][j] = st_->core.scope[(size_t)(40 + j * 2)]; rows_ = lv > .006f ? std::min(24, rows_ + 1) : std::max(0, rows_ - 2);
    }

    static constexpr int kGx = 106, kGy = 190, kGw = 52, kGh = 50;
    int rowOf(int r) const { const SongLane& l = st_->song.lanes[lane_]; return l.drum() ? r : l.cell() ? std::max(0, scroll()) + r : scroll() + r; }   // r counts from the bottom
    int scroll() const { const SongLane& l = st_->song.lanes[lane_]; return l.drum() ? 0 : l.cell() ? std::max(0, cellScroll_[lane_]) : noteScroll_[lane_]; }
    void stepsPage()
    {
        SongLane& l = st_->song.lanes[lane_]; static const char* const pn[4] = {"A", "B", "C", "D"}; for (int i = 0; i < 4; ++i) btn(16 + i * 98, 92, 90, 56, pn[i], pat_ == i ? On : Plain, [this, i] { pattern(i); });
        btn(416, 92, 200, 56, std::string("Copy to ") + pn[(pat_ + 1) & 3], Plain, [this] { mark(); st_->copyAll(pat_, (pat_ + 1) & 3); toast("Copied. Now on the new pattern"); pattern((pat_ + 1) & 3); }); btn(624, 92, 130, 56, "Clear", Plain, [this] { mark(); st_->clear(lane_, pat_); dirty_ = true; }); btn(762, 92, 178, 56, stepPads_ ? "Pads: steps" : "Pads: notes", stepPads_ ? On : Plain, [this] { stepPads_ ^= 1; dirty_ = true; });
        grid();
        zone(kGx, 156, kGw * 16, kGy - 156, [this](int x, int) { sel_ = std::max(0, std::min(15, (x - kGx) / kGw)); dirty_ = true; });
        zone(kGx, kGy, kGw * 16, kGh * 8, [this](int x, int y) { const int i = std::max(0, std::min(15, (x - kGx) / kGw)), r = rowOf(7 - std::max(0, std::min(7, (y - kGy) / kGh))); gridX_ = x; gridY_ = y; cellLast_ = i; row_ = st_->song.lanes[lane_].drum() ? r : row_; gridOn_ = st_->toggle(lane_, pat_, i, r); gridRow_ = r; sel_ = i; dirty_ = true; },
            [this](int dx, int dy) { gridX_ += dx; gridY_ += dy; const int i = (gridX_ - kGx) / kGw; if (i < 0 || i > 15 || i == cellLast_) return; cellLast_ = i; const SongLane& q = st_->song.lanes[lane_]; const bool has = q.drum() ? q.beat[pat_][(size_t)(gridRow_ & 7)][(size_t)i] > 0 : Studio::has(q.steps[pat_][i], gridRow_); if (has == gridOn_) return; if (q.drum() && !gridOn_) { st_->song.lanes[lane_].beat[pat_][(size_t)(gridRow_ & 7)][(size_t)i] = 0; st_->sendBeat(lane_, pat_, gridRow_ & 7, i); } else st_->toggle(lane_, pat_, i, gridRow_); dirty_ = true; });
        if (l.drum()) for (int r = 0; r < 8; ++r) zone(16, kGy + (7 - r) * kGh, 86, kGh, [this, r](int, int) { row_ = r; send('n', lane_, r, 90, 1, .9f); dirty_ = true; });
        struct T { const char* s; int look; std::function<void()> f; }; std::vector<T> t; const auto len = [this](int d) { Step& x = st_->song.lanes[lane_].steps[pat_][sel_]; if (!x.n) { toast("Tap a step number first"); return; } x.len = (uint8_t)std::max(1, std::min(16, x.len + d)); st_->sendStep(lane_, pat_, sel_); st_->changed = true; dirty_ = true; };
        if (l.drum()) t = {{"Next groove", Hot, [this] { mark(); toast(std::string("Groove: ") + st_->groove(lane_, pat_)); }}, {"Fewer hits", Plain, [this] { mark(); st_->thin(lane_, pat_); dirty_ = true; }}, {"Undo", Plain, [this] { undo(); }}};
        else if (l.cell()) t = {{"Chops +", Plain, [this] { move(4); }}, {"Chops −", Plain, [this] { move(-4); }}, {"Backwards", l.steps[pat_][sel_].rev ? On : Plain, [this] { Step& x = st_->song.lanes[lane_].steps[pat_][sel_]; if (!x.n) return; x.rev = !x.rev; st_->sendStep(lane_, pat_, sel_); st_->changed = true; dirty_ = true; }}, {"Undo", Plain, [this] { undo(); }}, {"Surprise", Hot, [this] { mark(); const int p = st_->rnd(chop::recipes::kNumPacks), r = st_->rnd(100); st_->cook(lane_, p, r, pat_); toast(Studio::recipeName(p, r)); }}};
        else t = {{"Higher", Plain, [this] { move(4); }}, {"Lower", Plain, [this] { move(-4); }}, {"Longer", Plain, [len] { len(1); }}, {"Shorter", Plain, [len] { len(-1); }}, {"Undo", Plain, [this] { undo(); }}, {"Idea", Hot, [this] { mark(); st_->idea(lane_, pat_); noteScroll_[lane_] = 0; dirty_ = true; }}};
        const int n = (int)t.size(), w = (924 - (n - 1) * 8) / n; for (int i = 0; i < n; ++i) btn(16 + i * (w + 8), 612, w, 84, t[(size_t)i].s, t[(size_t)i].look, t[(size_t)i].f);
    }
    void move(int d) { const SongLane& l = st_->song.lanes[lane_]; if (l.drum()) return; if (l.cell()) cellScroll_[lane_] = std::max(0, std::min((int)st_->cuts[lane_].size() - 8, cellScroll_[lane_] + d)); else noteScroll_[lane_] = std::max(-21, std::min(28, noteScroll_[lane_] + d)); dirty_ = true; }
    void grid()
    {
        const SongLane& l = st_->song.lanes[lane_]; if (c_.out(16, 156, 924, 440)) return; const bool on = st_->core.playingNow && st_->core.patNow == pat_; const int step = on ? st_->core.stepNow.load() : -1; const int size = (int)scaleSteps(st_->song.scale).size(); c_.rect(16, 156, 924, 440, cBg);
        for (int i = 0; i < 16; ++i) { const bool s = i == sel_ && !l.drum(); if (s) c_.box(kGx + i * kGw + 2, 158, kGw - 4, 27, 8, cSel); c_.text(kTiny, kGx + i * kGw + kGw / 2, 172, std::to_string(i + 1), s ? cSelInk : i == step ? cHot : i % 4 == 0 ? cInk : cDim, Canvas::Centre); }
        for (int r = 0; r < 8; ++r) {
            const int y = kGy + (7 - r) * kGh, q = rowOf(r); const bool root = l.synth() && ((q % size) + size) % size == 0, pick = l.drum() && q == row_; c_.text(l.drum() ? kTiny : kText, 20, y + kGh / 2, l.drum() ? data::kDrumNames[q] : l.cell() ? "Chop " + std::to_string(q + 1) : st_->noteName(lane_, q), pick || root ? cLine : cDim, Canvas::Left, 88);
            for (int i = 0; i < 16; ++i) {
                uint32_t f = i % 4 == 0 ? 0x24292d : 0x181c1f; int v = 0; bool tail = false;
                if (l.drum()) v = l.beat[pat_][(size_t)q][(size_t)i]; else { const Step& x = l.steps[pat_][i]; if (Studio::has(x, q)) v = 1; else for (int k = 1; k < 16 && !tail; ++k) { const Step& o = l.steps[pat_][(i - k + 16) & 15]; if (i - k < 0) break; if (Studio::has(o, q)) { tail = o.len > k; break; } } if (v && l.cell() && x.rev) f = cHot; }
                if (v) f = f == cHot ? cHot : l.drum() && v == drums::loud ? 0xffffff : l.drum() && v == drums::roll ? cHot : cLine; else if (tail) f = cHeld; if (i == step) f = Canvas::mix(f, 0xffffff, v ? 130 : 46);
                c_.box(kGx + i * kGw + 2, y + 2, kGw - 4, kGh - 4, 8, f); if (v && !l.drum() && !l.cell()) c_.box(kGx + i * kGw + 8, y + kGh - 12, std::max(3, (kGw - 16) * l.steps[pat_][i].vel / 127), 4, 2, cSelInk); if (v == drums::roll && l.drum()) for (int k = 0; k < 3; ++k) c_.box(kGx + i * kGw + 12 + k * 11, y + 20, 6, 10, 2, cHotInk);
            }
        }
    }
    void mixPage()
    {
        for (int i = 0; i < 8; ++i) strip(i);
    }
    void strip(int i)
    {
        const int x = 16 + i * 116, w = 110, top = 190, h = 370; if (c_.out(x, 92, w, 608)) return; const SongLane& l = st_->song.lanes[i]; const bool on = i == lane_; c_.card(x, 92, w, 608, 14, cPanel, on ? cSel : cEdge, on ? 3 : 2); std::string s = st_->soundName(i), b; const size_t sp = s.find(' '); if (sp != std::string::npos) { b = s.substr(sp + 1); s.resize(sp); } c_.text(kTiny, x + w / 2, b.empty() ? 138 : 126, s, cInk, Canvas::Centre, w - 10); c_.text(kTiny, x + w / 2, 150, b, cInk, Canvas::Centre, w - 10);
        zone(x, 92, w, 90, [this, i](int, int) { pickLane(i); }); const float v = l.p[pLevel], m = std::min(1.f, std::sqrt(std::max(0.f, st_->core.level[i].load())) * 1.1f); c_.box(x + 14, top, w - 28, h, 10, cLcd); const int fy = top + h - (int)(v * (float)h), my = top + h - (int)(m * v * (float)h);
        for (int y = fy; y < top + h; ++y) c_.row(x + 16, y, w - 32, Canvas::mix(0x1d5a78, 0x7a2c58, 255 * (top + h - y) / h), 200); for (int y = std::max(fy, my); y < top + h; ++y) c_.row(x + 16, y, w - 32, Canvas::mix(cSel, cHot, 255 * (top + h - y) / h), 255); c_.box(x + 10, std::min(top + h - 10, fy - 5), w - 20, 10, 5, cInk);
        zone(x, top, w, h, [this, i](int, int) { if (lane_ != i) pickLane(i); }, [this, i](int, int dy) { st_->set(i, pLevel, std::max(0.f, std::min(1.f, st_->song.lanes[i].p[pLevel] - (float)dy / (float)370))); dirty_ = true; });
        btn(x + 10, 572, w - 20, 56, "Mute", l.p[pMute] > .5f ? Hot : Dark, [this, i] { mute(i); }); btn(x + 10, 634, w - 20, 56, "Solo", st_->solo == i ? On : Dark, [this, i] { st_->setSolo(i); dirty_ = true; });
    }
    void mute(int i) { st_->set(i, pMute, st_->song.lanes[i].p[pMute] > .5f ? 0.f : 1.f); dirty_ = true; }
    void songPage()
    {
        c_.card(16, 92, 924, 170, 16, cPanel, cEdge, 2); c_.text(kName, 40, 122, "Patterns that play in turn", cInk); static const char* const pn[4] = {"A", "B", "C", "D"}; for (int i = 0; i < 4; ++i) { const bool on = st_->song.chain >> i & 1; btn(40 + i * 150, 154, 140, 88, pn[i], on ? On : Dark, [this, i] { st_->song.chain ^= 1 << i; st_->sendSong(); st_->changed = true; dirty_ = true; }, kBig); } c_.text(kText, 660, 198, st_->song.chain ? "Plays in this order" : "Repeats one pattern", cDim, Canvas::Left, 270);
        c_.card(16, 272, 924, 236, 16, cPanel, cEdge, 2); c_.text(kName, 40, 302, "Your songs", cInk); c_.text(kText, 916, 302, "Saved by itself", cDim, Canvas::Right); for (int i = 0; i < 8; ++i) { const int x = 40 + (i & 3) * 220, y = 330 + (i >> 2) * 84; btn(x, y, 212, 76, "", slot_ == i ? On : Dark, [this, i] { if (i != slot_) openSlot(i); }); c_.text(kBig, x + 24, y + 38, std::to_string(i + 1), slot_ == i ? cSelInk : cInk); c_.text(kText, x + 64, y + 38, slot_ == i ? "open" : used_[i] ? "saved" : "empty", slot_ == i ? cSelInk : cDim); }
        btn(16, 518, 300, 86, "Save as WAV", exporting_ ? Plain : Hot, [this] { exportWavs(); }); btn(328, 518, 300, 86, "Starter songs", Plain, [this] { over_ = oStarters; dirty_ = true; }); btn(640, 518, 300, 86, "Start over", Plain, [this] { over_ = oClear; clearKind_ = 0; dirty_ = true; });
        btn(16, 614, 300, 86, "Settings", Plain, [this] { over_ = oSettings; dirty_ = true; }); btn(328, 614, 300, 86, "Undo", Plain, [this] { undo(); }); btn(640, 614, 300, 86, "Tap tempo", Plain, [this] { tapTempo(); });
    }
    void tapTempo() { const double t = now(); if (t - tapLast_ > 2) taps_ = 0; if (taps_++) { const double b = 60 / (t - tapLast_); tapBpm_ = taps_ == 2 ? b : tapBpm_ * .6 + b * .4; if (taps_ > 2) { st_->song.bpm = std::max(40, std::min(240, (int)std::lround(tapBpm_))); st_->sendSong(); st_->changed = true; } } tapLast_ = t; dirty_ = true; }

    // ---- windows over the page ----
    void overlay()
    {
        const auto close = [this] { over_ = oNone; dirty_ = true; }; if (over_ == oQuit || over_ == oClear) {
            for (int y = 0; y < H; ++y) c_.row(0, y, W, 0, 190); zones_.clear(); c_.card(290, 250, 700, 300, 22, cPanel, cEdge, 2); const bool q = over_ == oQuit; c_.text(kTitle, 640, 320, q ? std::string("Go back to MPC?") : clearKind_ ? std::string("Load ") + starterName(clearKind_ - 1) + "?" : std::string("Start over?"), cInk, Canvas::Centre); c_.text(kText, 640, 372, q ? "Your song is saved. MPC takes a moment to start." : "It replaces song " + std::to_string(slot_ + 1) + ". Undo brings it back.", cDim, Canvas::Centre, 660);
            btn(320, 430, 310, 90, "Stay here", Plain, close); btn(650, 430, 310, 90, q ? "Back to MPC" : clearKind_ ? "Load it" : "Start over", Hot, [this, q] { if (q) { quit_ = true; return; } mark(); const Song old = st_->song; if (clearKind_ == 1) st_->loadDemo(); else if (clearKind_) st_->replace(starterSong(clearKind_ - 2)); else st_->replace(blankSong()); for (int i = 0; i < kLanes; ++i) for (int k = 0; k < 2; ++k) st_->song.lanes[i].smp[k] = old.lanes[i].smp[k]; pattern(0); st_->changed = true; over_ = oNone; dirty_ = true; }); return;
        }
        c_.rect(0, 84, W, 624, cBg); const size_t keep = zones_.size(); (void)keep; btn(1016, 92, 248, 66, "Close", Plain, close);
        if (over_ == oSounds) {
            c_.text(kTitle, 24, 124, "Sounds for lane " + std::to_string(lane_ + 1), cInk); for (int e = 0; e < 9; ++e) btn(16, 168 + e * 60, 250, 54, data::kEngineInfo[e].name, engine_ == e ? On : Plain, [this, e] { engine_ = e; dirty_ = true; });
            c_.text(kText, 290, 186, data::kEngineInfo[engine_].what, cLine); const SongLane& l = st_->song.lanes[lane_]; for (int i = 0; i < data::kEngineInfo[engine_].sounds; ++i) btn(290 + (i & 1) * 490, 216 + (i >> 1) * 123, 480, 113, data::kSounds[engine_][i].name, l.e == engine_ && l.i == i ? On : Plain, [this, i] { mark(); st_->pickSound(lane_, engine_, i); group_ = std::min(group_, groups() - 1); dirty_ = true; hear(); }, kName);
        } else if (over_ == oRecipes) {
            using namespace chop::recipes; c_.text(kTitle, 24, 124, kPacks[pack_], cInk, Canvas::Left, 480); btn(520, 92, 110, 66, "< Pack", Plain, [this] { pack_ = (pack_ + kNumPacks - 1) % kNumPacks; rpage_ = 0; dirty_ = true; }); btn(638, 92, 110, 66, "Pack >", Plain, [this] { pack_ = (pack_ + 1) % kNumPacks; rpage_ = 0; dirty_ = true; }); btn(760, 92, 240, 66, "Surprise", Hot, [this] { pack_ = st_->rnd(kNumPacks); const int r = st_->rnd(100); rpage_ = r / 20; cook(r); });
            const SongLane& l = st_->song.lanes[lane_]; for (int i = 0; i < 20; ++i) { const int r = rpage_ * 20 + i; btn(16 + (i & 3) * 314, 170 + (i >> 2) * 90, 306, 82, Studio::recipeName(pack_, r), l.pack == pack_ && l.recipe == r ? On : Plain, [this, r] { cook(r); }); } for (int i = 0; i < 5; ++i) btn(16 + i * 251, 628, 243, 66, std::to_string(i * 20 + 1) + "–" + std::to_string(i * 20 + 20), rpage_ == i ? On : Dark, [this, i] { rpage_ = i; dirty_ = true; });
        } else if (over_ == oFiles) {
            c_.text(kTitle, 24, 124, whereName_.empty() ? "Drives" : whereName_, cInk, Canvas::Left, 690); if (!where_.empty()) btn(760, 92, 240, 66, "Up", Plain, [this] { upFolder(); }); const int per = 12, pages = std::max(1, ((int)files_.size() + per - 1) / per); filePage_ = std::max(0, std::min(pages - 1, filePage_));
            for (int i = 0; i < per; ++i) { const int k = filePage_ * per + i; if (k >= (int)files_.size()) break; const auto& f = files_[(size_t)k]; const int x = 16 + (i % 2) * 628, y = 170 + (i / 2) * 76; c_.card(x, y, 620, 70, 12, f.folder ? 0x1b3a50 : cPanel, k == fileSel_ ? cSel : cEdge, k == fileSel_ ? 3 : 2); c_.text(kText, x + 20, y + 35, f.name, cInk, Canvas::Left, f.folder ? 490 : 580); if (f.folder) c_.text(kTiny, x + 600, y + 35, "open", cLine, Canvas::Right); zone(x, y, 620, 70, [this, k](int, int) { fileSel_ = k; openFile(); }); }
            if (files_.empty()) c_.text(kText, 640, 380, where_.empty() ? "No drive found. Plug in a USB stick or an SD card." : "No WAV or MP3 files here.", cDim, Canvas::Centre); btn(16, 636, 200, 62, "Earlier", filePage_ ? Plain : Dark, [this] { filePage_ = std::max(0, filePage_ - 1); dirty_ = true; }); btn(1064, 636, 200, 62, "More", filePage_ + 1 < pages ? Plain : Dark, [this, pages] { filePage_ = std::min(pages - 1, filePage_ + 1); dirty_ = true; }); c_.text(kText, 640, 667, "Page " + std::to_string(filePage_ + 1) + " of " + std::to_string(pages), cDim, Canvas::Centre);
        } else if (over_ == oStarters) {
            c_.text(kTitle, 24, 124, "Starter songs", cInk); for (int i = 0; i < 9; ++i) { const int x = 16 + (i % 3) * 419, y = 176 + (i / 3) * 174; btn(x, y, 410, 164, "", Plain, [this, i] { clearKind_ = i + 1; over_ = oClear; dirty_ = true; }); c_.text(kTitle, x + 28, y + 62, starterName(i), cInk, Canvas::Left, 360); c_.text(kText, x + 28, y + 108, i ? std::to_string(kStarters[i - 1].bpm) + " BPM · " + kNoteNames[kStarters[i - 1].root] + " " + kScaleNames[kStarters[i - 1].scale] : "148 BPM · A Minor", cLine); }
        } else if (over_ == oSettings) {
            c_.text(kTitle, 24, 124, "Settings", cInk); const auto row = [this](int i, const std::string& a, const std::string& b) { c_.card(16, 176 + i * 104, 1248, 94, 14, cPanel, cEdge, 2); c_.text(kName, 40, 208 + i * 104, a, cInk); c_.text(kText, 40, 242 + i * 104, b, cDim, Canvas::Left, 860); };
            const int p = pair_; row(0, "Sound goes to outputs " + std::to_string(p * 2 + 1) + " and " + std::to_string(p * 2 + 2), noSound_ ? "No sound output was found" : "This MPC has " + std::to_string(outs_.load()) + " outputs. Change it if you hear nothing."); btn(960, 190, 140, 66, "−", Plain, [this] { pair_ = std::max(0, pair_ - 1); writeSettings(); dirty_ = true; }, kBig); btn(1110, 190, 140, 66, "+", Plain, [this] { pair_ = std::min(std::max(0, outs_ / 2 - 1), pair_ + 1); writeSettings(); dirty_ = true; }, kBig);
            row(1, "Q-Link knobs", flip_ ? "The bottom knob moves the top dial" : "The top knob moves the top dial"); btn(960, 294, 290, 66, "Turn round", Plain, [this] { flip_ = !flip_; writeSettings(); dirty_ = true; });
            row(2, "Touchscreen", "If touches land in the wrong place, line it up again"); btn(960, 398, 290, 66, turn_ < 0 ? "At next start" : "Line up again", turn_ < 0 ? On : Plain, [this] { const int t = turn_; turn_ = -1; writeSettings(); turn_ = t; toast("It asks for one tap the next time Luma opens"); });
            row(3, "Screen", scr_.slow() ? "Using the slow way, without moving pictures" : "Using the fast way"); btn(960, 502, 290, 66, slow_ ? "Try the fast way" : "Use the slow way", Plain, [this] { slow_ = !slow_; writeSettings(); toast("Changes the next time Luma opens"); });
            char b[120]; std::snprintf(b, sizeof b, "Sound uses %d%% of one processor, %d gaps", (int)std::lround(load_ * 100), drops_.load()); row(4, "Luma 8 " VERSION, b);
        }
    }
    static const char* starterName(int i) { return i ? kStarters[i - 1].name : "Luma Demo"; }
    void hear() { const SongLane& l = st_->song.lanes[lane_]; if (st_->core.playingNow) return; send('l', lane_, 0, 0, 0, 0); send('n', lane_, l.drum() ? 0 : 0, 95, 1, .8f); hearEnd_ = now() + .5; hearLane_ = lane_; }
    void cook(int r) { mark(); st_->cook(lane_, pack_, r, pat_); if (!st_->core.playingNow) send('t', 1, 0, 0, 0, 0); dirty_ = true; }
    void upFolder() { if (where_.empty()) { over_ = oNone; dirty_ = true; return; } if (trail_.empty()) { browse("", "Drives"); return; } const auto t = trail_.back(); trail_.pop_back(); browse(t.first, t.second); }
    void openFile() { if (fileSel_ < 0 || fileSel_ >= (int)files_.size()) return; const auto f = files_[(size_t)fileSel_]; if (f.folder) { trail_.push_back({where_, whereName_}); browse(f.path, f.name); } else { over_ = oNone; loadSample(f.path, f.name); } dirty_ = true; }

    void drawAll()
    {
        c_.rect(c_.x0, c_.y0, c_.x1 - c_.x0, c_.y1 - c_.y0, cBg); pageKnobs(); bars(); if (over_ == oNone || over_ == oQuit || over_ == oClear) { if (page_ == 0) soundPage(); else if (page_ == 1) stepsPage(); else if (page_ == 2) mixPage(); else songPage(); knobs(); } if (over_) overlay();
        if (now() < toastEnd_) { const int w = Canvas::width(kBold, toast_) + 60; c_.card(640 - w / 2, 640, w, 60, 18, 0xe9f6ff, 0xe9f6ff); c_.text(kBold, 640, 670, toast_, cSelInk, Canvas::Centre, 1200); }
    }
    void part(int x, int y, int w, int h, const std::function<void()>& f) { building_ = false; c_.clip(x, y, w, h); f(); if (now() < toastEnd_) { const int tw = Canvas::width(kBold, toast_) + 60; c_.card(640 - tw / 2, 640, tw, 60, 18, 0xe9f6ff, 0xe9f6ff); c_.text(kBold, 640, 670, toast_, cSelInk, Canvas::Centre, 1200); } c_.clip(0, 0, W, H); building_ = true; give(x, y, w, h); }

    // ---- the painter: copies finished parts to the display, so drawing never waits for it ----
    void give(int x, int y, int w, int h)
    {
        std::lock_guard<std::mutex> g(pm_); for (int j = y; j < y + h; ++j) std::copy(&c_.px[(size_t)(j * W + x)], &c_.px[(size_t)(j * W + x)] + w, &shown_[(size_t)(j * W + x)]);
        if (bx1_ <= bx0_) { bx0_ = x; by0_ = y; bx1_ = x + w; by1_ = y + h; } else { bx0_ = std::min(bx0_, x); by0_ = std::min(by0_, y); bx1_ = std::max(bx1_, x + w); by1_ = std::max(by1_, y + h); } pc_.notify_one();
    }
    void paint()
    {
        std::vector<uint32_t> f((size_t)(W * H)); while (true) { int x, y, w, h; { std::unique_lock<std::mutex> g(pm_); pc_.wait(g, [this] { return bx1_ > bx0_ || painted_; }); if (bx1_ <= bx0_) return; x = bx0_; y = by0_; w = bx1_ - bx0_; h = by1_ - by0_; bx1_ = bx0_ = 0; for (int j = y; j < y + h; ++j) std::copy(&shown_[(size_t)(j * W + x)], &shown_[(size_t)(j * W + x)] + w, &f[(size_t)(j * W + x)]); }
            std::lock_guard<std::mutex> g(sm_); if (!scr_.show(f.data(), x, y, w, h)) paintFailed_ = true; else ++painted_n_; }
    }
    void finish() { c_.clip(0, 0, W, H); c_.rect(0, 0, W, H, cBg); c_.text(kTitle, 640, 390, "Starting MPC", cInk, Canvas::Centre); give(0, 0, W, H); { std::lock_guard<std::mutex> g(pm_); painted_ = true; } pc_.notify_one(); painter_.join(); scr_.close(); touch_.close(); }

    // First start only: one tap on a spot tells which way round this model's touchscreen reports.
    int firstTap()
    {
        const int x = 256, y = 280; double start = now(), swapAt = start + 20; bool draw = true; std::string note = "Only this once: it lines up the touchscreen."; const double limit = std::atof(env("LUMA_IDLE", "60").c_str());
        while (!gStop) {
            alarm(60); if (paintFailed_) return 3; if (draw) { draw = false; c_.rect(0, 0, W, H, cBg); c_.box(x - 64, y - 64, 128, 128, 64, cSel); c_.box(x - 58, y - 58, 116, 116, 58, cBg); c_.box(x - 14, y - 14, 28, 28, 14, cHot); c_.text(kHuge, 400, y - 30, "Tap the circle", cInk); c_.text(kText, 400, y + 24, note, cDim); c_.text(kText, 400, y + 56, "MPC comes back by itself after a minute without a touch.", cDim); give(0, 0, W, H); }
            std::vector<Touch::Change> v; if (!touch_.read(v)) return 4; for (auto& e : v) if (e.what == Touch::Release) { const int t = touch_.solve(e.id, .2f, .35f); std::fprintf(stderr, "first tap: %d,%d turn %d\n", touch_.finger[e.id].x, touch_.finger[e.id].y, t); start = now(); swapAt = now() + 20; if (t >= 0) { turn_ = t; slow_ = scr_.slow(); writeSettings(); return 0; } note = "That missed the circle. Try again, on the pink dot."; draw = true; }
            if (now() > swapAt) { swapAt = 1e18; std::lock_guard<std::mutex> g(sm_); const bool was = scr_.slow(); scr_.open(!was); std::fprintf(stderr, "screen: no tap yet, trying the %s way\n", scr_.slow() ? "slow" : "fast"); draw = true; } if (now() - start > limit) return 5; screen::nap(20);
        }
        return 0;
    }

    // ---- what the MPC's own controls do ----
    void noteIn(int row, int vel) { if (rec_ && st_->core.playingNow) pending_.push_back({(int)(st_->core.posNow + .5) & 15, row, vel, lane_, st_->core.posNow - std::floor(st_->core.posNow) >= .5}); }
    struct Pending { int step, row, vel, lane; bool early; };
    void record(int step) { for (size_t i = 0; i < pending_.size();) { const auto p = pending_[i]; if (!p.early || p.step == step) { st_->recordKey(p.lane, st_->core.patNow, p.step, p.row, p.vel); pending_.erase(pending_.begin() + (long)i); dirty_ = true; } else ++i; } }   // a note played just before its step waits, or it would sound twice
    void wheel(int d)
    {
        if (over_ == oFiles) { fileSel_ = std::max(0, std::min((int)files_.size() - 1, fileSel_ + d)); filePage_ = fileSel_ / 12; } else if (over_ == oRecipes) { const SongLane& l = st_->song.lanes[lane_]; cook(std::max(0, std::min(99, (l.pack == pack_ ? l.recipe : -1) + d))); rpage_ = st_->song.lanes[lane_].recipe / 20; }
        else if (page_ == 0 || over_ == oSounds) { const SongLane& l = st_->song.lanes[lane_]; int e = l.e, i = l.i + d; if (i < 0) { e = (e + 8) % 9; i = data::kEngineInfo[e].sounds - 1; } else if (i >= data::kEngineInfo[e].sounds) { e = (e + 1) % 9; i = 0; } st_->pickSound(lane_, e, i); engine_ = e; group_ = std::min(group_, groups() - 1); hear(); }
        else if (page_ == 1) { const SongLane& l = st_->song.lanes[lane_]; if (l.drum()) row_ = (row_ + 8 + (d > 0 ? 1 : -1)) & 7; else move(d); } else if (page_ == 2) st_->set(lane_, pLevel, std::max(0.f, std::min(1.f, st_->song.lanes[lane_].p[pLevel] + (float)d * .02f))); else { st_->song.bpm = std::max(40, std::min(240, st_->song.bpm + d)); st_->sendSong(); st_->changed = true; } dirty_ = true;
    }
    void button(int n, bool on)
    {
        if (n == 49) { shift_ = on; dirty_ = true; return; } if (!on) return; if (n >= 0x54 && n <= 0x57 && !live3_) return;
        switch (n) {
            case 82: play(); break; case 83: send('t', 1, 0, 0, 0, 0); dirty_ = true; break; case 81: send('t', 0, 0, 0, 0, 0); rec_ = false; dirty_ = true; break; case 73: case 80: record(); break; case 52: if (hw::contains(midi_.model, "ONE G2")) setPage(3); else setPage(0); break; case 123: case 8: setPage(3); break;
            case 44: case 43: case 33: if (n == 43 && live3_) break; setPage(2); break; case 41: if (live3_) { over_ = oSounds; engine_ = st_->song.lanes[lane_].e; dirty_ = true; } else if (hw::contains(midi_.model, "ONE G2")) setPage(0); else setPage(1); break; case 5: setPage(1); break; case 6: if (live3_ && st_->song.lanes[lane_].cell()) openFiles(); break;
            case 11: { const SongLane& l = st_->song.lanes[lane_]; if (l.synth()) { st_->set(lane_, pArp, l.p[pArp] > .5f ? 0.f : 1.f); toast(l.p[pArp] > .5f ? "Arp on" : "Arp off"); } break; } case 53: tapTempo(); break; case 67: undo(); break;
            case 35: case 36: case 37: case 38: if (padKind_ == 0) octave_ = n - 36; else if (padKind_ == 1) bank_ = n - 35; dirty_ = true; break;
            case 54: pickLane(lane_ + 1); break; case 55: pickLane(lane_ - 1); break; case 56: wheel(-1); break; case 57: wheel(1); break; case 58: case 111: if (over_ == oFiles) openFile(); break; case 122: mark(); st_->copyAll(pat_, (pat_ + 1) & 3); pattern((pat_ + 1) & 3); toast("Copied. Now on the new pattern"); break; case 9: case 124: mark(); st_->clear(lane_, pat_); toast("Cleared lane " + std::to_string(lane_ + 1)); break;
        }
    }
    void handle(const Event& e)
    {
        if (e.kind == 'N') { noteIn(e.a, e.b); return; } if (e.kind == 'B' || e.kind == 'b') { button(e.a, e.kind == 'B'); return; }
        if (e.kind == 'C') { const int d = e.b <= 64 ? e.b : e.b - 128; if (e.a >= 16 && e.a < 20 && over_ == oNone) { const int i = flip_ ? 19 - e.a : e.a - 16; turnKnob(i, (float)d * (shift_ ? .002f : .008f)); } else if (e.a == 100) wheel(d); return; }
        if (e.kind == 'P') {
            if (shift_) { if (e.a < 8) pickLane(e.a); return; } SongLane& l = st_->song.lanes[lane_];
            if (page_ == 1) { if (l.drum()) { st_->toggle(lane_, pat_, e.a, row_); } else { Step& x = l.steps[pat_][e.a]; sel_ = e.a; if (x.n) { x = Step(); st_->sendStep(lane_, pat_, e.a); st_->changed = true; } else st_->toggle(lane_, pat_, e.a, scroll()); } } else if (page_ == 2) { if (e.a < 8) mute(e.a); else st_->setSolo(e.a - 8); } dirty_ = true;
        }
    }

    int loop()
    {
        struct Held { bool on = false; int x = 0, y = 0; std::function<void(int, int)> move; std::function<void()> release; } f[Touch::kFingers]; double lastFrame = 0, lastBars = 0, lastSave = now(), lastLights = 0; int step = -2; const double quitAt = std::atof(env("LUMA_QUIT", "0").c_str()), began = now();
        while (!gStop && !quit_) {
            alarm(60); if (paintFailed_) return 3; if (quitAt > 0 && now() - began > quitAt) return 0; std::vector<Touch::Change> v; if (!touch_.read(v)) return 4;
            for (auto& e : v) { float fx, fy; touch_.at(turn_, e.id, fx, fy); const int x = (int)(fx * W), y = (int)(fy * H); Held& h = f[e.id];
                if (e.what == Touch::Press) { h = {}; h.on = true; h.x = x; h.y = y; for (size_t i = zones_.size(); i--;) { const Zone& z = zones_[i]; if (x >= z.x && y >= z.y && x < z.x + z.w && y < z.y + z.h) { const auto p = z.press; h.move = z.move; h.release = z.release; if (p) p(x, y); break; } } }
                else if (e.what == Touch::Move && h.on) { const auto m = h.move; const int dx = x - h.x, dy = y - h.y; h.x = x; h.y = y; if (m) m(dx, dy); } else if (e.what == Touch::Release && h.on) { const auto r = h.release; h = {}; if (r) r(); } }
            std::vector<Event> ev; std::vector<std::function<void()>> dn; { std::lock_guard<std::mutex> g(em_); ev.swap(events_); dn.swap(done_); } for (auto& e : ev) handle(e); for (auto& d : dn) d();
            padBank_ = bank_; syncPads(); const double t = now(); if (hearEnd_ > 0 && t > hearEnd_) { hearEnd_ = 0; send('n', hearLane_, 0, 95, 0, 0); } if (toastEnd_ > 0 && t > toastEnd_) { toastEnd_ = 0; dirty_ = true; } if (st_->core.playingNow != drawnPlay_) dirty_ = true;
            const int s = st_->core.playingNow ? st_->core.stepNow.load() : -1; record(s); if (st_->core.playingNow && st_->song.chain && page_ != 1 && st_->core.patNow != pat_) { pat_ = st_->core.patNow; }
            if (t - lastLights > .03) { lastLights = t; lights(); midi_.flush(); } if (t - lastSave > 1.5) { lastSave = t; saveNow(); } const bool slow = scr_.slow();
            if (dirty_ && t - lastFrame > (slow ? .1 : .025)) { dirty_ = false; lastFrame = t; zones_.clear(); drawAll(); give(0, 0, W, H); step = s; }
            else if (!dirty_ && !slow && over_ == oNone && t - lastFrame > .045) { const float dt = (float)std::min(.1, t - lastFrame); lastFrame = t;
                if (page_ == 0) { animate(dt); part(kLx, kLy, kLw, kLh, [this] { lcd(); }); } else if (page_ == 1 && s != step) part(16, 156, 924, 440, [this] { grid(); }); else if (page_ == 2) part(16, 185, 924, 380, [this] { mixPage(); }); step = s; if (t - lastBars > .09) { lastBars = t; part(16, 770, 1248, 14, [this] { for (int i = 0; i < 8; ++i) laneTab(i); }); } }
            screen::nap(slow ? 8 : 4);
        }
        return 0;
    }

    std::string self_; Canvas c_; screen::Screen scr_; Touch touch_; std::unique_ptr<Studio> st_; hw::Midi midi_; std::thread painter_, sound_, pads_, filer_; std::atomic<bool> stop_{false}, open_{false}, noSound_{false}, paintFailed_{false}; std::atomic<int> pair_{0}, outs_{0}, drops_{0}, painted_n_{0}; int lastPair_ = 0; std::atomic<float> load_{0}; float worst_ = 0;
    std::atomic<int> padLane_{-1}, padKind_{0}, padBase_{0}, padBank_{0}; std::atomic<bool> padPlays_{true}, shift_{false}, padDown_[16] = {}; int padLaneHeld_[16] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
    std::mutex em_, jm_, pm_, sm_; std::condition_variable jc_, pc_; std::vector<Event> events_; std::vector<std::function<void()>> done_; std::deque<std::function<void()>> jobs_; std::vector<uint32_t> shown_ = std::vector<uint32_t>((size_t)(W * H)); int bx0_ = 0, by0_ = 0, bx1_ = 0, by1_ = 0; bool painted_ = false;
    std::vector<Zone> zones_; bool building_ = true, dirty_ = true, quit_ = false, rec_ = false, drawnPlay_ = false, slow_ = false, flip_ = false, live3_ = false, four_ = false, exporting_ = false; Knob knob_[4]; float acc_[4] = {};
    int turn_ = -1, page_ = 0, lane_ = 0, over_ = oNone, group_ = 0, pat_ = 0, sel_ = 0, row_ = 0, bank_ = 0, octave_ = 0, stepPads_ = 1, slot_ = 0, engine_ = 0, pack_ = 0, rpage_ = 0, clearKind_ = 0, ticket_ = 0, song_ = -1, noteScroll_[8] = {}, cellScroll_[8] = {}, gridX_ = 0, gridY_ = 0, cellLast_ = 0, gridRow_ = 0; bool gridOn_ = false, used_[8] = {}, touchKey_[16] = {};
    Song undo_; bool hasUndo_ = false; std::vector<Pending> pending_; std::string toast_; double toastEnd_ = 0, hearEnd_ = 0, tapLast_ = 0, tapBpm_ = 0; int hearLane_ = 0, taps_ = 0; std::vector<files::Entry> files_; std::string where_, whereName_; int filePage_ = 0, fileSel_ = 0; std::vector<std::pair<std::string, std::string>> trail_;
    float tm_ = 0, punch_ = 0, row_s_[24][73] = {}; int rows_ = 0, rowAt_ = 0; uint32_t hits_ = 0; int ledWas_[128] = {}; uint32_t padWas_[16] = {};
};

int main(int argc, char** argv)
{
    std::setvbuf(stderr, nullptr, _IONBF, 0); if (argc < 3) { std::fprintf(stderr, "Luma 8 " VERSION ": started by launch.sh\n"); return 2; }
    if (!std::strcmp(argv[1], "--check")) {
        Touch t; if (!t.openPanel()) { std::fprintf(stderr, "no touchscreen found\n"); return 4; } if (!std::getenv("LUMA_FB") && !screen::Screen::haveCtl() && !screen::Screen::haveCard()) { std::fprintf(stderr, "no display found\n"); return 3; }
        std::fprintf(stderr, "check: touch \"%s\", splashctl %d, card %d\n", t.name.c_str(), screen::Screen::haveCtl(), screen::Screen::haveCard()); for (auto& c : hw::cards()) std::fprintf(stderr, "check: sound card %d \"%s\" \"%s\"\n", c.num, c.id.c_str(), c.name.c_str()); return 0;
    }
    if (argc < 4) return 2;
    if (!std::strcmp(argv[1], "--render")) { auto s = std::make_unique<Studio>(); std::string t; Song g; if (!std::strcmp(argv[2], "demo")) s->loadDemo(); else if (readFile(argv[2], t) && fromJson(t, g)) s->replace(g); else return 2; renderSong(s->forBounce(), argv[3], [](int) {}); return 0; }
    for (int s : {SIGTERM, SIGINT, SIGHUP}) signal(s, [](int) { gStop = 1; }); signal(SIGPIPE, SIG_IGN);
#ifdef LUMA_TEST
    if (const char* p = std::getenv("LUMA_PCM")) { hw::Output::testPcm = p; fake::rec = std::fopen(p, "wb"); hw::doIoctl = fake::card; }
#endif
    auto* app = new App(argv[2], argv[3]); const int r = app->run(); std::fprintf(stderr, "end: %d\n", r); _exit(r);
}
