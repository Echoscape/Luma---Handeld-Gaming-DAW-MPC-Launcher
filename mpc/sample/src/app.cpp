// Luma 8 on Akai's MPC Sample - a test version that runs from the microSD card (firmware 1.4, Developer Mode).
// SPDX-License-Identifier: MIT, Copyright (c) 2026 ECHOSCAPE
//
// card/autorun/autorun.sh stops Akai's software, runs this from memory, and starts Akai's software again when it ends.
//   luma --run <card folder>                   play. Everything it writes goes to <card folder>/Luma
//   luma --render <song.json> <out folder>     a song as WAVs (tests)
//   luma --bench                               how much of this processor the sound needs
// Ends with 42 when the POWER button switched the unit off: then nothing is started again.
//
// Threads: sound (real time), MIDI (plays notes at once, hands everything else to the app), files, the painter, and the app
// itself: buttons and drawing. Only the app's thread touches the song.
#define LUMA_W 320
#define LUMA_H 240
#include "../../shared/studio.h"
#include "../../shared/bounce.h"
#include "../../shared/shapes.h"
#include "../../launcher/src/canvas.h"
#include "panel.h"
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <deque>
#include <functional>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <sys/stat.h>
#include <thread>
#if defined(__x86_64__)
#include <xmmintrin.h>
#endif

using namespace luma; using Clock = std::chrono::steady_clock; namespace files = chop::files;
constexpr int W = screen::W, H = screen::H;
constexpr uint32_t cBg = 0x0b0d0e, cPanel = 0x1d2226, cInk = 0xf4f6f3, cDim = 0xaab3b2, cOff = 0x69737a, cLine = 0x86e4ff, cHot = 0xff5cae, cHotInk = 0x2b0418, cSel = 0x35b6ff, cSelInk = 0x03182a, cHeld = 0x3f8ba0;
static const uint32_t kPadCol[8] = {0x86e4ff, 0x35b6ff, 0x7a8cff, 0xbd7bff, 0xff5cae, 0xff9ccb, 0xffd1e6, 0xc8f3ff};
static const char* const kPat[4] = {"A", "B", "C", "D"};
static volatile sig_atomic_t gStop = 0, gPower = 0;
static double now() { return std::chrono::duration<double>(Clock::now().time_since_epoch()).count(); }
static bool readFile(const std::string& p, std::string& s) { FILE* f = std::fopen(p.c_str(), "rb"); if (!f) return false; char b[8192]; size_t n; s.clear(); while ((n = std::fread(b, 1, sizeof b, f)) > 0) s.append(b, n); std::fclose(f); return true; }
static bool writeFile(const std::string& p, const std::string& s) { const std::string t = p + ".new"; FILE* f = std::fopen(t.c_str(), "wb"); if (!f) return false; bool ok = std::fwrite(s.data(), 1, s.size(), f) == s.size() && std::fflush(f) == 0; if (ok) fsync(fileno(f)); ok = std::fclose(f) == 0 && ok; return ok && std::rename(t.c_str(), p.c_str()) == 0; }
static float unit(float v) { return std::max(0.f, std::min(1.f, v)); }
static void flushTiny()                                                   // numbers too small to hear are slow to work with: round them to 0
{
#if defined(__aarch64__)
    uint64_t r; __asm__ volatile("mrs %0, fpcr" : "=r"(r)); r |= 1u << 24; __asm__ volatile("msr fpcr, %0" : : "r"(r));
#elif defined(__x86_64__)
    _mm_setcsr(_mm_getcsr() | 0x8040);
#endif
}

#ifdef LUMA_TEST
#define FAKE_CHANNELS 2
#define FAKE_PERIODS 4
#include "../../launcher/test/fake_card.h"
#endif

// The control surface: button notes and knob numbers on MIDI channel 1.
enum Btn { bKnobFx = 0, bPadFx = 1, bSample = 6, bSeq = 7, bErase = 9, bRepeat = 11, b1 = 12, b2 = 13, b3 = 14, bBank = 35, bSelect = 36, bLevels = 40, bMute = 43, bShift = 49, bTap = 53, bPlus = 54, bMinus = 55, bSampleRec = 73, bLoop = 74, bChop = 75, bSeqRec = 80, bStop = 81, bPlay = 82, bPush = 111 };
enum Cc { ccK1 = 16, ccVolume = 19, ccFader = 20, ccBank = 57, ccMeterL = 83, ccWheel = 100 };

class App {
public:
    explicit App(std::string card) : card_(std::move(card)), home_(files::join(card_, "Luma")) {}
    int run()
    {
        if (!scr_.open()) { std::fprintf(stderr, "no screen\n"); return 3; }
        painter_ = std::thread([this] { paint(); }); c_.rect(0, 0, W, H, cBg); c_.text(kHuge, 160, 108, "LUMA 8", cLine, Canvas::Centre); c_.text(kText, 160, 142, "Opening your songs", cDim, Canvas::Centre); give(0, 0, W, H);
        st_ = std::make_unique<Studio>(); mkdir(home_.c_str(), 0777); mkdir((home_ + "/Songs").c_str(), 0777); filer_ = std::thread([this] { filer(); });
        std::string t; if (readFile(home_ + "/Songs/last", t)) slot_ = std::max(0, std::min(7, std::atoi(t.c_str()) - 1)); openSlot(slot_, true); if (access((home_ + "/Songs").c_str(), W_OK)) toast("Can't save on this card", 6);
        bool any = false; for (auto& p : panel::midiPorts(true)) any |= panel::openPort(surf_, p, true); if (!any) { std::fprintf(stderr, "no control surface\n"); finish(); return 4; }
        for (int i = 0; i < 128; ++i) ledWas_[i] = -1;
        for (auto& x : padWas_) x = ~0u;
        static const uint8_t ask[] = {0xF0, 0x47, 0x7F, 0x5C, 0x42, 0x00, 0x00, 0xF7}; surf_.send(ask, sizeof ask); surf_.flush();   // where are the knobs? It answers as if each had moved
        power_.open(); sound_ = std::thread([this] { soundLoop(); }); pads_ = std::thread([this] { midiLoop(); });
        const int r = loop(); saveNow(); job(nullptr); filer_.join(); lightsOff(); stop_ = true; sound_.join(); pads_.join(); surf_.close(); power_.close(); finish(r == 42); return r;
    }
private:
    // ---- sound ----
    void soundLoop()
    {
        sched_param sp{}; sp.sched_priority = 70; if (pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp)) std::fprintf(stderr, "sound: no real-time priority\n"); cores(1, 3); flushTiny();
        hw::Output out; std::vector<float> b; bool told = false; double lastTry = 0; float gain = 0;
        while (!stop_) {
            if (!open_) {
                if (lastTry > 0 && now() - lastTry < 2) { screen::nap(50); continue; } lastTry = now(); const auto devs = panel::outputs(); if (devs.empty() && !told) std::fprintf(stderr, "sound: no card called I2S\n"); told = true;
                bool ok = false; for (auto& d : devs) for (const int per : {128, 256}) if (!ok) ok = out.open(d, per, 4);
                noSound_ = !ok; if (!ok) continue; st_->core.setRate(out.rate); b.assign((size_t)out.period * 2, 0.f); open_ = true;
            }
            const double t = now(); st_->core.process(b.data(), out.period); const float v = volume_, want = v * v, step = (want - gain) / (float)out.period; float pk[2] = {0, 0};
            for (int i = 0; i < out.period; ++i) { gain += step; for (int c = 0; c < 2; ++c) { float& x = b[(size_t)(i * 2 + c)]; pk[c] = std::max(pk[c], std::fabs(x)); x *= gain; } } gain = want; for (int c = 0; c < 2; ++c) peak_[c] = std::max(pk[c], peak_[c] * .97f);
            const float load = (float)((now() - t) * out.rate / out.period); load_ = load_ * .99f + load * .01f; worst_ = std::max(worst_.load(), load);
            if (!out.write(b.data(), 0)) { std::fprintf(stderr, "sound: lost the output: %s\n", std::strerror(errno)); out.close(); open_ = false; } drops_ = out.drops.load();
        }
        std::fprintf(stderr, "sound: %d gaps, usually %.0f%% busy, at most %.0f%%\n", drops_.load(), (double)load_ * 100, (double)worst_ * 100); out.close();
    }
    static void cores(int from, int to) { if (sysconf(_SC_NPROCESSORS_ONLN) <= to) return; cpu_set_t s; CPU_ZERO(&s); for (int i = from; i <= to; ++i) CPU_SET(i, &s); sched_setaffinity(0, sizeof s, &s); }

    // ---- pads, buttons, knobs and keyboards ----
    // Turning a knob or hitting a pad shakes the panel, which can then report presses nobody made, some without a release.
    // So a press that arrives right after one of those, or that opens another page, only counts as a whole press: down, held, up.
    void midiLoop()
    {
        sched_param sp{}; sp.sched_priority = 60; pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp); cores(1, 3); std::vector<pollfd> f; double look = 0; int logged = 0; uint64_t seen[2] = {};
        while (!stop_) {
            if (now() > look) { look = now() + 2; for (size_t i = keys_.ports.size(); i--;) if (keys_.ports[i].fd < 0) keys_.ports.erase(keys_.ports.begin() + (long)i); for (auto& p : panel::midiPorts(false)) { bool have = false; for (auto& k : keys_.ports) have |= k.name == p.path; if (!have && keys_.ports.size() < 8) panel::openPort(keys_, p, false); } }   // a keyboard can be plugged in later
            f.clear(); for (auto* m : {&surf_, &keys_}) for (auto& p : m->ports) f.push_back({p.fd, POLLIN, 0}); if (poll(f.data(), f.size(), 50) <= 0) continue;
            for (size_t i = 0; i < f.size(); ++i) if (f[i].revents) { const size_t s = surf_.ports.size(); if (i < s) { surf_.read((int)i, [&](const hw::Message& m) { if (logged < 200 && (m.status & 0xf0) != 0xA0 && (m.status != 0xB0 || !((seen[m.a >> 6] >> (m.a & 63)) & 1))) { ++logged; if (m.status == 0xB0) seen[m.a >> 6] |= 1ull << (m.a & 63); std::fprintf(stderr, "panel: %02X %02X %02X\n", m.status, m.a, m.b); } surface(m); }); if (surf_.ports[i].fd < 0) { std::fprintf(stderr, "the control surface went away\n"); gStop = 1; return; } } else { keys_.read((int)(i - s), [&](const hw::Message& m) { keyboard(m); }); if (f[i].revents & (POLLHUP | POLLERR)) { auto& p = keys_.ports[i - s]; if (p.fd >= 0) ::close(p.fd); p.fd = -1; } } }
        }
        keys_.close();
    }
    static int padOf(int note) { static const int map[16] = {37, 36, 42, 82, 40, 38, 46, 44, 48, 47, 45, 43, 49, 55, 51, 53}; for (int i = 0; i < 16; ++i) if (map[i] == note) return i; return -1; }
    static bool pageButton(int n) { for (int b : {bKnobFx, bPadFx, bSample, bSeq, bErase, bRepeat, bSelect, bLevels, bMute, bSampleRec, bLoop, bChop}) if (b == n) return true; return false; }
    void surface(const hw::Message& m)
    {
        const int kind = m.status & 0xf0, ch = m.status & 15; const double t = now();
        if (ch == 9) { const int p = padOf(m.a); if (p >= 0 && (kind == 0x90 || kind == 0x80)) { shaken_ = t; pad(p, kind == 0x90 && m.b > 0, m.b); } return; }
        if (ch) return;
        if (kind == 0xB0) {
            if (m.a == ccWheel) { const int d = m.b <= 64 ? m.b : m.b - 128; if (d) post({'W', d, 0}); return; }
            if (m.a == ccVolume) volume_ = (float)m.b / 127.f; else if (m.a >= ccK1 && m.a <= ccFader) post({'C', m.a, m.b}); else return;
            shaken_ = t; return;
        }
        if (kind != 0x90 && kind != 0x80) return;
        if (kind == 0x90 && m.b) { if (m.b != 127) return; downAt_[m.a] = t; waits_[m.a] = pageButton(m.a) || t - shaken_ < .1; if (!waits_[m.a]) post({'B', m.a, 0}); }
        else { if (waits_[m.a] && downAt_[m.a] > 0 && t - downAt_[m.a] > .008) post({'B', m.a, 0}); waits_[m.a] = false; downAt_[m.a] = 0; post({'b', m.a, 0}); }
    }
    void pad(int p, bool on, int vel)
    {
        if (on) { if (padDown_[p]) return; padDown_[p] = true; if (padPlays_ && !shift_ && !bankHeld_) { const int li = padLane_, row = padRow(p); padHeld_[p] = li; send('n', li, row, 200 + p, 1, (float)std::max(20, vel) / 127.f); post({'N', row, vel}); } else post({'P', p, vel}); }
        else { if (!padDown_[p]) return; padDown_[p] = false; if (padHeld_[p] >= 0) { send('n', padHeld_[p], 0, 200 + p, 0, 0); padHeld_[p] = -1; } else post({'p', p, 0}); }
    }
    int padRow(int p) const { return padKind_ == 2 ? p & 7 : padKind_ == 1 ? padBank_ * 16 + p : padBase_ + p; }   // drums, chops, notes of the scale
    void keyboard(const hw::Message& m)
    {
        const int kind = m.status & 0xf0; if (kind != 0x90 && kind != 0x80) return; const bool on = kind == 0x90 && m.b; const int li = padLane_; if (li < 0) return;
        if (keyHeld_[m.a]) send('n', keyHeld_[m.a] - 1, 0, 300 + m.a, 0, 0);
        keyHeld_[m.a] = 0; if (!on) return; keyHeld_[m.a] = li + 1; if (padKind_) send('n', li, padKind_ == 2 ? (m.a - 36) & 7 : std::max(0, m.a - 36), 300 + m.a, 1, (float)m.b / 127.f); else send('m', li, m.a, 300 + m.a, 1, (float)m.b / 127.f);
    }
    void send(char o, int a = 0, int b = 0, int c = 0, int d = 0, float f = 0) { Core::Cmd q{}; q.op = o; q.a = a; q.b = b; q.c = c; q.d = d; q.f = f; st_->core.send(std::move(q)); }
    struct Event { char kind; int a, b; }; void post(Event e) { std::lock_guard<std::mutex> g(em_); if (events_.size() < 4096) events_.push_back(e); }

    // ---- lights. Most buttons: 1 dim, 2 white, 3 dim red, 4 red. PLAY is green and the record buttons are red ----
    void light(int cc, int v) { if (ledWas_[cc] == v) return; ledWas_[cc] = v; const uint8_t d[3] = {0xB0, (uint8_t)cc, (uint8_t)v}; surf_.send(d, 3); }
    void padColour(int p, uint32_t c, int level)
    {
        const auto part = [&](int s) { return (c >> s & 255) * (uint32_t)std::min(255, level) / 512; }; const uint32_t x = part(16) << 16 | part(8) << 8 | part(0); if (padWas_[p] == x) return; padWas_[p] = x;
        const uint8_t d[12] = {0xF0, 0x47, 0x7F, 0x5C, 0x65, 0, 4, (uint8_t)p, (uint8_t)(x >> 16 & 127), (uint8_t)(x >> 8 & 127), (uint8_t)(x & 127), 0xF7}; surf_.send(d, 12);
    }
    void lights()
    {
        const int step = st_->core.stepNow, pt = st_->core.patNow; const bool play = st_->core.playingNow; const SongLane& l = lane(); const int scale = (int)scaleSteps(st_->song.scale).size();
        for (int p = 0; p < 16; ++p) {
            uint32_t c = kPadCol[lane_]; int v = 0;
            if (shift_ || bankHeld_) { c = kPadCol[p & 7]; v = p < 8 ? (p == lane_ ? 255 : 60) : 0; }
            else if (padPlays_) { const int r = padRow(p); if (padDown_[p]) { c = 0xffffff; v = 255; } else if (l.cell()) { c = kPadCol[p & 7]; v = r < (int)st_->cuts[lane_].size() ? 110 : 0; } else if (l.drum()) { c = kPadCol[r]; v = p < 8 ? 130 : 50; } else v = ((r % scale) + scale) % scale == 0 ? 200 : 45; }
            else if (page_ == pSteps) { const bool hit = stepOn(p); v = hit ? 220 : p % 4 == 0 ? 45 : 16; if (play && pt == pat_ && p == step) { c = 0xffffff; v = 255; } }
            else if (page_ == pMix) { const int k = p & 7; c = p < 8 ? kPadCol[k] : 0xffffff; v = p < 8 ? (st_->silent(k) ? 10 : 90 + (int)(165 * std::min(1.f, st_->core.level[k] * 2))) : st_->solo == k ? 255 : 22; }
            else if (p < 4) { c = cLine; v = st_->song.chain >> p & 1 ? 220 : 30; } else if (p >= 8) { c = cHot; v = slot_ == p - 8 ? 255 : used_[p - 8] ? 90 : 20; }
            padColour(p, c, v);
        }
        const bool arp = l.synth() && l.p[pArp] > .5f, beat = play && step % 4 == 0; bool muted = false; for (int i = 0; i < 8; ++i) muted |= st_->silent(i);
        light(bSample, page_ == pSound ? 2 : 1); light(bSeq, page_ == pSteps ? 2 : 1); light(bMute, page_ == pMix ? 2 : muted ? 3 : 1); light(bLoop, page_ == pSong ? 2 : 1); light(bKnobFx, page_ == pSound && group_ == fxGroup() ? 2 : 1); light(bPadFx, page_ == pSteps && stepPads_ ? 2 : 1);
        light(bBank, 1); light(bErase, 1); light(bRepeat, arp ? 2 : 1); light(bChop, l.cell() ? 2 : 1); light(bLevels, l.synth() && l.p[pChord] > .5f ? 2 : 1); light(bSelect, l.cell() || l.e == eMist ? 2 : 1); light(bTap, beat ? 2 : 1); light(bSampleRec, 0); light(bSeqRec, rec_ ? 2 : 1); light(bPlay, play ? 2 : 1); light(bStop, play ? 2 : 1);
        for (int i = 0; i < 8; ++i) light(ccBank + i, i == lane_ ? 127 : 0);
        for (int c = 0; c < 2; ++c) { static const float at[5] = {.03f, .12f, .3f, .6f, .92f}; int m = 0; for (int i = 0; i < 5; ++i) if (peak_[c] > at[i]) m |= 1 << i; light(ccMeterL + c, m); }
        padColour(16, kPadCol[lane_], 160);
    }
    void lightsOff() { for (int p = 0; p < 17; ++p) padColour(p, 0, 0); for (int i = 0; i < 128; ++i) if (ledWas_[i] > 0) light(i, 0); for (int i = 0; i < 20; ++i) { surf_.flush(); screen::nap(5); } }

    // ---- the slow files: loading, saving, making WAVs ----
    void job(std::function<void()> f) { { std::lock_guard<std::mutex> g(jm_); jobs_.push_back(std::move(f)); } jc_.notify_one(); }
    void later(std::function<void()> f) { std::lock_guard<std::mutex> g(em_); done_.push_back(std::move(f)); }
    void filer() { while (true) { std::function<void()> f; { std::unique_lock<std::mutex> g(jm_); jc_.wait(g, [this] { return !jobs_.empty(); }); f = std::move(jobs_.front()); jobs_.pop_front(); } if (!f) return; f(); } }
    std::string songFile(int s) const { return home_ + "/Songs/song" + std::to_string(s + 1) + ".json"; }
    std::string clipFile(int s, int li, int k) const { return home_ + "/Songs/song" + std::to_string(s + 1) + "-" + std::to_string(li + 1) + (k ? "-mist.wav" : "-cell.wav"); }
    void saveNow()
    {
        if (!st_->changed) return; st_->changed = false; const std::string t = toJson(st_->song), p = songFile(slot_); const int s = slot_;
        job([this, t, p, s] { if (!writeFile(p, t) || !writeFile(home_ + "/Songs/last", std::to_string(s + 1))) later([this] { toast("Can't save: card full or locked?"); }); });
    }
    void openSlot(int s, bool first = false)
    {
        if (!first) saveNow(); send('t'); rec_ = false; slot_ = s; hasUndo_ = false; for (int i = 0; i < kLanes; ++i) for (int k = 0; k < 2; ++k) st_->resetSample(i, k); std::string t; Song n; if (!first) { job([this] { std::lock_guard<std::mutex> g(wm_); idle_ = true; wc_.notify_one(); }); std::unique_lock<std::mutex> g(wm_); wc_.wait_for(g, std::chrono::seconds(5), [this] { return idle_; }); idle_ = false; }   // what was saved has to be there before it is read
        const bool any = readFile(songFile(s), t), ok = any && fromJson(t, n); if (any && !ok) { std::rename(songFile(s).c_str(), (songFile(s) + ".damaged").c_str()); toast("Song not readable, kept as .damaged", 6); }
        if (ok) st_->replace(n); else if (first && !any) st_->loadDemo(); else st_->replace(blankSong()); pat_ = st_->song.pat; st_->changed = !any; const int ticket = ++ticket_;
        for (int i = 0; i < kLanes; ++i) for (int k = 0; k < 2; ++k) if (!st_->song.lanes[i].smp[k].empty()) { const std::string f = clipFile(s, i, k), nm = st_->song.lanes[i].smp[k]; job([this, f, nm, i, k, ticket] { auto q = std::make_shared<chop::Sample>(); const bool got = files::load(f, *q) && Studio::prepare(*q, k == 0); q->name = nm; later([this, q, got, i, k, ticket, nm] { if (ticket != ticket_) return; if (got) { const bool was = st_->changed; st_->setSample(i, k, q); st_->changed = was; } else toast("Missing sample: " + nm); dirty_ = true; }); }); }
        for (int i = 0; i < 8; ++i) used_[i] = access(songFile(i).c_str(), F_OK) == 0; used_[s] = true; if (!first) job([this, s] { writeFile(home_ + "/Songs/last", std::to_string(s + 1)); }); dirty_ = true;
    }
    void loadSample(const std::string& path, const std::string& name)
    {
        const int li = lane_, k = lane().e == eMist, s = slot_, ticket = ticket_; toast("Loading " + name, 20); job([=, this] {
            auto q = std::make_shared<chop::Sample>(); if (!files::load(path, *q) || !Studio::prepare(*q, k == 0)) { later([this, name] { toast("Can't read " + name); }); return; } const std::string nm = name.substr(0, name.find_last_of('.')); q->name = nm; const bool kept = files::saveWav(clipFile(s, li, k), *q, 0, q->frames()) == files::Saved::ok;
            later([=, this] { if (ticket != ticket_) return; st_->setSample(li, k, q); if (!k) { auto& l = st_->song.lanes[li]; bool any = false; for (auto& x : l.steps[pat_]) any |= x.n > 0; if (!any) for (int i = 0; i < kSteps; ++i) { Step x; x.n = 1; x.deg[0] = (int8_t)i; x.vel = 105; l.steps[pat_][i] = x; st_->sendStep(li, pat_, i); } } hasUndo_ = false; toast(kept ? nm + " is loaded" : "Loaded, but can't be kept"); dirty_ = true; });
        });
    }
    void exportWavs()
    {
        if (exporting_) { toast("Still making the last WAVs"); return; } exporting_ = true; const auto b = st_->forBounce(); const std::string name = "Song " + std::to_string(slot_ + 1) + " " + std::to_string(b.song.bpm) + " BPM"; toast("Making WAVs, keep playing", 30);
        job([=, this] { std::string dir; if (files::newFolder(home_, name, dir) != files::Saved::ok) { later([this] { exporting_ = false; toast("Can't write to the card"); }); return; }
            renderSong(b, dir, [=, this](int w) { later([=, this] { if (w == -2) { exporting_ = false; toast("The card is full or locked"); } else if (w == 99) { exporting_ = false; toast("Saved: Luma / " + dir.substr(dir.find_last_of('/') + 1), 8); } }); }); });
    }

    // ---- undo: one step back ----
    void mark() { undo_ = st_->song; hasUndo_ = true; }
    void undo() { if (!hasUndo_) { toast("Nothing to undo"); return; } Song s = st_->song; const int keep = st_->solo; for (int i = 0; i < kLanes; ++i) for (int k = 0; k < 2; ++k) undo_.lanes[i].smp[k] = s.lanes[i].smp[k]; undo_.pat = pat_; st_->replace(undo_); if (keep >= 0) st_->setSolo(keep); undo_ = s; touched(); toast("Undone. SHIFT and + brings it back"); }

    // ---- what the song is doing ----
    enum Page { pSound, pSteps, pMix, pSong };
    SongLane& lane() { return st_->song.lanes[lane_]; }
    void touched() { st_->changed = true; dirty_ = true; }
    void setPage(Page p) { page_ = p; list_.open = false; dirty_ = true; }
    void pickLane(int i) { lane_ = (i + 8) & 7; bank_ = 0; sel_ = 0; holdPad_ = -1; group_ = std::min(group_, groups() - 1); showRow(); dirty_ = true; }
    void pattern(int p) { pat_ = p; st_->song.pat = p; send('q', p); touched(); }
    void play(bool on) { send('t', on); if (!on) rec_ = false; dirty_ = true; }
    void record() { rec_ = !rec_; if (rec_) { mark(); if (!st_->core.playingNow) play(true); toast("Recording: play the pads"); } dirty_ = true; }
    void setBpm(int v) { st_->song.bpm = std::max(40, std::min(240, v)); st_->sendSong(); touched(); }
    void tapTempo() { const double t = now(); if (t - tapLast_ > 2) taps_ = 0; if (taps_++) { const double b = 60 / (t - tapLast_); tapBpm_ = taps_ == 2 ? b : tapBpm_ * .6 + b * .4; if (taps_ > 2) setBpm((int)std::lround(tapBpm_)); } tapLast_ = t; dirty_ = true; }
    void mute(int i) { st_->set(i, pMute, st_->song.lanes[i].p[pMute] > .5f ? 0.f : 1.f); dirty_ = true; }
    void solo(int i) { st_->setSolo(i); dirty_ = true; }
    void hear() { if (st_->core.playingNow) return; send('l', lane_); send('n', lane_, 0, 95, 1, .8f); hearEnd_ = now() + .5; hearLane_ = lane_; }
    void pick(int e, int i) { st_->pickSound(lane_, e, i); group_ = std::min(group_, groups() - 1); showRow(); hear(); dirty_ = true; }
    void nextSound(int d) { int e = lane().e, i = lane().i + (d > 0 ? 1 : -1); if (i < 0) { e = (e + 8) % 9; i = data::kEngineInfo[e].sounds - 1; } else if (i >= data::kEngineInfo[e].sounds) { e = (e + 1) % 9; i = 0; } pick(e, i); }
    void cook(int pack, int r) { st_->cook(lane_, pack, r, pat_); if (!st_->core.playingNow) play(true); dirty_ = true; }
    void nextArp() { if (!lane().synth()) { toast("Arp works with note sounds"); return; } const int a = ((int)lane().p[pArp] + 1) % 6; st_->set(lane_, pArp, (float)a); toast(std::string("Arp: ") + kArpNames[a]); }
    void nextChord() { if (!lane().synth()) { toast("Chords work with note sounds"); return; } const int a = ((int)lane().p[pChord] + 1) % 6; st_->set(lane_, pChord, (float)a); toast(std::string("Chord: ") + kChordNames[a]); }
    void nextCut() { static const int c[5] = {8, 16, 32, 64, 0}; int i = 0; while (i < 4 && c[i] != lane().cut) ++i; mark(); st_->setCut(lane_, c[(i + 1) % 5]); bank_ = 0; showRow(); toast(lane().cut ? "Cut in " + std::to_string(lane().cut) : "Cut at the hits"); }
    void octave(int d)
    {
        if (lane().cell()) { const int n = std::max(1, ((int)st_->cuts[lane_].size() + 15) / 16); bank_ = std::max(0, std::min(n - 1, bank_ + d)); toast("Chops " + std::to_string(bank_ * 16 + 1) + " to " + std::to_string(std::min((bank_ + 1) * 16, (int)st_->cuts[lane_].size()))); }
        else if (lane().drum()) toast("The pads play eight drums"); else { octave_ = std::max(-3, std::min(3, octave_ + d)); toast("Pads: octave " + std::string(octave_ > 0 ? "+" : "") + std::to_string(octave_)); }
    }

    // ---- steps ----
    bool stepOn(int i) { const SongLane& l = lane(); return l.drum() ? l.beat[pat_][(size_t)(row() & 7)][(size_t)i] > 0 : l.steps[pat_][i].n > 0; }
    int& row() { return row_[lane_]; }
    int lowRow() { const SongLane& l = lane(); return l.drum() ? 0 : scroll_[lane_]; }
    void showRow()                                                        // keeps the cursor's row in the eight that are on the screen
    {
        const SongLane& l = lane(); const int n = (int)st_->cuts[lane_].size(); if (l.drum()) { row() &= 7; return; } row() = l.cell() ? std::max(0, std::min(n - 1, row())) : std::max(-21, std::min(35, row()));
        int& s = scroll_[lane_]; if (l.cell()) s = std::max(0, std::min(s, std::max(0, n - 8))); if (row() < s) s = row(); if (row() > s + 7) s = row() - 7;
    }
    void stepPad(int i, int vel)
    {
        SongLane& l = lane(); sel_ = i; if (!shiftMark_) { mark(); shiftMark_ = true; }
        if (l.drum()) { auto& v = l.beat[pat_][(size_t)(row() & 7)][(size_t)i]; v = (uint8_t)(v ? 0 : vel > 100 ? drums::loud : drums::on); st_->sendBeat(lane_, pat_, row() & 7, i); touched(); if (v && !st_->core.playingNow) { send('n', lane_, row() & 7, 95, 1, .9f); hearEnd_ = now() + .2; hearLane_ = lane_; } return; }
        if (l.steps[pat_][i].n) { const Step& x = l.steps[pat_][i]; row() = x.deg[0]; showRow(); holdPad_ = i; holdAt_ = now(); dirty_ = true; return; }   // a step that is there: hold it to change it, tap it to take it out
        st_->toggle(lane_, pat_, i, row()); l.steps[pat_][i].vel = (uint8_t)std::max(1, vel); st_->sendStep(lane_, pat_, i); holdPad_ = i; holdAt_ = 0; if (!st_->core.playingNow) { send('l', lane_); send('n', lane_, row(), 95, 1, (float)vel / 127.f); hearEnd_ = now() + .3; hearLane_ = lane_; } touched();
    }
    void stepPadUp(int i) { if (holdPad_ != i) return; holdPad_ = -1; if (holdAt_ > 0 && now() - holdAt_ < .4) { lane().steps[pat_][i] = Step(); st_->sendStep(lane_, pat_, i); touched(); } }
    void nudge(int d)                                                     // the held step up or down
    {
        Step& x = lane().steps[pat_][sel_]; if (!x.n) return; const int lo = lane().cell() ? 0 : -21, hi = lane().cell() ? (int)st_->cuts[lane_].size() - 1 : 35; for (int q = 0; q < x.n; ++q) x.deg[q] = (int8_t)std::max(lo, std::min(hi, x.deg[q] + d)); row() = x.deg[0]; showRow(); st_->sendStep(lane_, pat_, sel_); holdAt_ = 0; touched();
    }
    void newIdea() { mark(); if (lane().drum()) toast(std::string("Groove: ") + st_->groove(lane_, pat_)); else if (lane().cell()) { const int p = st_->rnd(chop::recipes::kNumPacks), r = st_->rnd(100); cook(p, r); toast(Studio::recipeName(p, r)); } else { st_->idea(lane_, pat_); toast("A new tune, in key"); } showRow(); dirty_ = true; }
    void noteIn(int r, int vel) { if (page_ == pSteps) { row() = r; showRow(); dirty_ = true; } if (rec_ && st_->core.playingNow) pending_.push_back({(int)(st_->core.posNow + .5) & 15, r, vel, lane_, st_->core.posNow - std::floor(st_->core.posNow) >= .5}); }
    struct Pending { int step, row, vel, lane; bool early; };
    void record(int step) { for (size_t i = 0; i < pending_.size();) { const auto p = pending_[i]; if (!p.early || p.step == step) { st_->recordKey(p.lane, st_->core.patNow, p.step, p.row, p.vel); pending_.erase(pending_.begin() + (long)i); dirty_ = true; } else ++i; } }   // a note played just before its step waits, or it would sound twice

    // ---- lists: sounds, recipes, files, songs, the menu. The wheel moves, a push chooses, the left button goes back ----
    struct List { bool open = false; std::string title, mid; std::vector<std::pair<std::string, std::string>> rows; int sel = 0; std::function<void(int)> move, pick; std::function<void()> back, middle; };
    void show(List l) { l.open = true; l.sel = std::max(0, std::min((int)l.rows.size() - 1, l.sel)); list_ = std::move(l); dirty_ = true; }
    void shut() { list_.open = false; dirty_ = true; }
    void listMove(int d) { const int n = (int)list_.rows.size(); if (!n) return; list_.sel = std::max(0, std::min(n - 1, list_.sel + d)); dirty_ = true; if (const auto f = list_.move) f(list_.sel); }
    void listPick() { if (list_.rows.empty()) return; if (const auto f = list_.pick) f(list_.sel); else shut(); dirty_ = true; }
    void listBack() { if (const auto f = list_.back) f(); else shut(); dirty_ = true; }
    void soundList()
    {
        List l; l.title = "Sounds for lane " + std::to_string(lane_ + 1); l.mid = "Next type"; auto at = std::make_shared<std::vector<std::pair<int, int>>>(); for (int e = 0; e < 9; ++e) for (int i = 0; i < data::kEngineInfo[e].sounds; ++i) { if (e == lane().e && i == lane().i) l.sel = (int)at->size(); at->push_back({e, i}); l.rows.push_back({data::kSounds[e][i].name, data::kEngineInfo[e].name}); }
        mark(); l.move = [this, at](int k) { pick((*at)[(size_t)k].first, (*at)[(size_t)k].second); }; l.middle = [this, at] { const int e = ((*at)[(size_t)list_.sel].first + 1) % 9; for (size_t k = 0; k < at->size(); ++k) if ((*at)[k].first == e) { listMove((int)k - list_.sel); break; } }; show(std::move(l));
    }
    void recipes(int pack)
    {
        using namespace chop::recipes; pack = (pack + kNumPacks) % kNumPacks; List l; l.title = kPacks[pack]; l.mid = "Next pack"; for (int i = 0; i < kPerPack; ++i) l.rows.push_back({Studio::recipeName(pack, i), std::to_string(i + 1)}); l.sel = lane().pack == pack ? lane().recipe : 0;
        l.move = [this, pack](int k) { cook(pack, k); }; l.pick = [this, pack](int k) { if (lane().pack != pack || lane().recipe != k) cook(pack, k); shut(); }; l.middle = [this, pack] { recipes(pack + 1); }; show(std::move(l));
    }
    void chops()
    {
        if (!lane().cell()) for (int i = 0; i < 8; ++i) if (st_->song.lanes[i].cell()) { pickLane(i); break; }
        if (!lane().cell()) { toast("Pick a Cell sound for chops"); return; } mark(); recipes(std::max(0, lane().pack));
    }
    void sampleFiles() { if (!lane().cell() && lane().e != eMist) { toast("Pick a Cell or Mist sound first"); return; } browse(where_.empty() ? card_ : where_); }
    void browse(const std::string& path)
    {
        where_ = path; List l; const bool top = path == card_; l.title = top ? "microSD card" : path.substr(path.find_last_of('/') + 1); auto v = std::make_shared<std::vector<files::Entry>>(); files::list(path, *v, true); for (auto& e : *v) l.rows.push_back({e.name, e.folder ? "folder" : ""});
        const auto up = [this, top, path] { if (top) shut(); else { const std::string was = path.substr(path.find_last_of('/') + 1); browse(path.substr(0, path.find_last_of('/'))); for (size_t i = 0; i < list_.rows.size(); ++i) if (list_.rows[i].first == was) list_.sel = (int)i; } };
        l.back = up; l.pick = [this, v](int k) { const auto e = (*v)[(size_t)k]; if (e.folder) browse(e.path); else { shut(); loadSample(e.path, e.name); } }; show(std::move(l));
    }
    void songs() { List l; l.title = "Your songs"; l.sel = slot_; for (int i = 0; i < 8; ++i) l.rows.push_back({"Song " + std::to_string(i + 1), slot_ == i ? "open" : used_[i] ? "saved" : "empty"}); l.pick = [this](int k) { shut(); if (k != slot_) openSlot(k); }; show(std::move(l)); }
    void starters()
    {
        List l; l.title = "Starter songs"; l.rows.push_back({"Luma Demo", "148 BPM"}); for (auto& s : kStarters) l.rows.push_back({s.name, std::to_string(s.bpm) + " BPM"});
        l.pick = [this](int k) { ask("Replace song " + std::to_string(slot_ + 1) + "?", "Load it", [this, k] { fill([&] { if (k) st_->replace(starterSong(k - 1)); else st_->loadDemo(); }); }); }; show(std::move(l));
    }
    void fill(const std::function<void()>& f) { mark(); const Song old = st_->song; f(); for (int i = 0; i < kLanes; ++i) for (int k = 0; k < 2; ++k) st_->song.lanes[i].smp[k] = old.lanes[i].smp[k]; pattern(0); pickLane(lane_); toast("SHIFT and − brings the old one back", 5); }
    void ask(const std::string& q, const char* yes, std::function<void()> f) { List l; l.title = q; l.rows = {{"Keep it as it is", ""}, {yes, ""}}; l.pick = [this, f](int k) { shut(); if (k) f(); }; show(std::move(l)); }
    void menu()
    {
        List l; l.title = "Menu"; l.rows = {{"Save as WAV", "to the card"}, {"Starter songs", ""}, {"Start over", "empty song"}, {"Unmute everything", ""}, {"About this test version", ""}, {"Back to Akai's software", ""}};
        l.pick = [this](int k) { shut(); if (k == 0) exportWavs(); else if (k == 1) starters(); else if (k == 2) ask("Empty song " + std::to_string(slot_ + 1) + "?", "Start over", [this] { fill([&] { st_->replace(blankSong()); }); }); else if (k == 3) unmute(); else if (k == 4) about(); else ask("Leave Luma?", "Back to Akai", [this] { quit_ = true; }); }; show(std::move(l));
    }
    void about() { List l; l.title = "About"; l.rows = {{"Luma 8 for MPC Sample", VERSION}, {"Sound processor in use", std::to_string((int)std::lround(load_ * 100)) + "%"}, {"At most", std::to_string((int)std::lround(worst_ * 100)) + "%"}, {"Gaps in the sound", std::to_string(drops_)}, {"Sound output", noSound_ ? "not found" : "working"}}; show(std::move(l)); }
    void unmute() { if (st_->solo >= 0) st_->setSolo(st_->solo); for (int i = 0; i < 8; ++i) if (st_->song.lanes[i].p[pMute] > .5f) mute(i); toast("Every lane plays"); }

    // ---- knobs. They point somewhere already, so a turn moves a value along its own way: nothing jumps, and both ends can be reached ----
    struct Knob { std::string name, text; float v = 0; int steps = 0; std::function<void(float)> set; };
    static float follow(float v, float was, float is) { return unit(is > was ? v + (1 - v) * (is - was) / std::max(1e-4f, 1 - was) : v - v * (was - is) / std::max(1e-4f, was)); }
    void paramKnob(int i, int k) { if (k < 0) return; const int li = lane_; const float v = lane().p[k]; knob_[i] = {st_->paramName(li, k), st_->valueText(li, k, v), v, 0, [this, li, k](float x) { st_->set(li, k, x); }}; }
    void wholeKnob(int i, const char* n, std::string t, int v, int lo, int hi, std::function<void(int)> f) { knob_[i] = {n, std::move(t), (float)(v - lo) / (float)(hi - lo), hi - lo, [lo, hi, f](float x) { f(lo + (int)std::lround(x * (float)(hi - lo))); }}; }
    void turnKnob(int i, float is)
    {
        const float was = at_[i]; at_[i] = is; if (was < 0 || is == was || list_.open) return; pageKnobs(); Knob k = knob_[i]; if (!k.set) return;
        float v = k.v; if (k.steps && fineName_[i] == k.name && std::fabs(fine_[i] - v) * (float)k.steps <= .51f) v = fine_[i];   // between two whole numbers: go on from there
        v = follow(v, was, is); fine_[i] = v; fineName_[i] = k.name; k.set(v); dirty_ = true;
    }
    int groups() { return lane().synth() ? 7 : 4; }
    int fxGroup() { return lane().synth() ? 4 : 2; }
    const char* groupName(int g) { static const char* const a[7] = {"Tone", "Filter", "Envelope", "Arp", "Effects", "Motion", "Output"}; static const char* const b[4] = {"Tone", "Drive", "Effects", "Output"}; return lane().synth() ? a[g % 7] : b[g & 3]; }
    void pageKnobs()
    {
        for (auto& k : knob_) k = {}; SongLane& l = lane(); Song& s = st_->song;
        if (page_ == pSound) { static const int syn[7][3] = {{pA, pB, pCut}, {pRes, pFenv, pDrive}, {pAtt, pDec, pRel}, {pRate, pOct, pGate}, {pChorus, pDelay, pReverb}, {pGlide, pVib, pSwing}, {pSus, pPan, pLevel}}, oth[4][3] = {{pA, pB, pCut}, {pRes, pDrive, pSwing}, {pChorus, pDelay, pReverb}, {pPan, pLevel, -1}}; for (int i = 0; i < 3; ++i) paramKnob(i, l.synth() ? syn[group_][i] : oth[group_][i]); }
        else if (page_ == pSteps) {
            if (l.drum()) { paramKnob(0, pA); paramKnob(1, pB); paramKnob(2, pSwing); return; } const int li = lane_, pt = pat_, i = sel_; Step& x = l.steps[pt][i]; if (!x.n) { knob_[0].name = "Step " + std::to_string(i + 1); knob_[0].text = "empty"; paramKnob(2, pSwing); return; }
            const auto upd = [this, li, pt, i] { st_->sendStep(li, pt, i); holdAt_ = 0; touched(); }; wholeKnob(0, "Force", std::to_string(x.vel), x.vel, 1, 127, [&x, upd](int v) { x.vel = (uint8_t)v; upd(); });
            if (l.cell()) { wholeKnob(1, "Pitch", (x.pit > 0 ? "+" : "") + std::to_string(x.pit), x.pit, -24, 24, [&x, upd](int v) { x.pit = (int8_t)v; upd(); }); wholeKnob(2, "Repeats", std::to_string(x.reps), x.reps, 1, 8, [&x, upd](int v) { x.reps = (uint8_t)v; upd(); }); }
            else { wholeKnob(1, "Length", std::to_string(x.len), x.len, 1, 16, [&x, upd](int v) { x.len = (uint8_t)v; upd(); }); paramKnob(2, pSwing); }
        } else if (page_ == pMix) { if (sends_) { paramKnob(0, pChorus); paramKnob(1, pDelay); paramKnob(2, pReverb); } else { paramKnob(0, pLevel); paramKnob(1, pPan); paramKnob(2, pDrive); } }
        else {
            wholeKnob(0, "Key", kNoteNames[s.root], s.root, 0, 11, [this](int v) { st_->song.root = v; st_->sendSong(); touched(); }); wholeKnob(1, "Scale", kScaleNames[s.scale], s.scale, 0, 7, [this](int v) { st_->song.scale = v; st_->sendSong(); touched(); });
            knob_[2] = {"Pump", std::to_string((int)std::lround(s.pump * 100)), s.pump, 0, [this](float v) { st_->song.pump = v; st_->sendSong(); touched(); }};
        }
    }

    // ---- the three buttons above the screen: what they say and what they do, also with SHIFT held ----
    struct Soft { std::string name; int look = 0; std::function<void()> f; };
    enum Look { Plain, On, Hot };
    void softs(Soft (&s)[3])
    {
        const bool sh = shift_; SongLane& l = lane();
        if (list_.open) { s[0] = {"Back", Plain, [this] { listBack(); }}; if (list_.middle) s[1] = {list_.mid, Plain, [this] { const auto f = list_.middle; f(); }}; if (!list_.rows.empty()) s[2] = {list_.pick ? "Choose" : "Done", Hot, [this] { listPick(); }}; return; }
        if (page_ == pSound) {
            s[0] = {sh ? "< Knobs" : groupName(group_), On, [this, sh] { group_ = (group_ + (sh ? groups() - 1 : 1)) % groups(); dirty_ = true; }};
            if (l.synth()) s[1] = sh ? Soft{kChordNames[(int)l.p[pChord]], l.p[pChord] > .5f ? On : Plain, [this] { nextChord(); }} : Soft{std::string("Arp ") + kArpNames[(int)l.p[pArp]], l.p[pArp] > .5f ? On : Plain, [this] { nextArp(); }};
            else if (l.cell()) s[1] = sh ? Soft{l.cut ? "Cut " + std::to_string(l.cut) : "Cut at hits", Plain, [this] { nextCut(); }} : Soft{"Recipes", Plain, [this] { chops(); }};
            else s[1] = sh ? Soft{"Groove", Plain, [this] { newIdea(); }} : Soft{"Kit " + std::to_string((int)l.p[pKit] + 1), Plain, [this] { const int k = ((int)lane().p[pKit] + 1) & 3; st_->set(lane_, pKit, (float)k); hear(); dirty_ = true; }};
            s[2] = sh && (l.cell() || l.e == eMist) ? Soft{"Load file", Hot, [this] { sampleFiles(); }} : Soft{"Sounds", Hot, [this] { soundList(); }};
        } else if (page_ == pSteps) {
            s[0] = sh ? Soft{std::string("Copy to ") + kPat[(pat_ + 1) & 3], Plain, [this] { copyPattern(); }} : Soft{std::string("Pattern ") + kPat[pat_], On, [this] { pattern((pat_ + 1) & 3); }}; s[1] = sh ? Soft{"Clear", Plain, [this] { clearLane(); }} : Soft{stepPads_ ? "Pads: steps" : "Pads: notes", Plain, [this] { stepPads_ = !stepPads_; dirty_ = true; }};
            s[2] = {l.drum() ? "New groove" : l.cell() ? "Surprise" : "New idea", Hot, [this] { newIdea(); }};
        } else if (page_ == pMix) { s[0] = {"Mute", l.p[pMute] > .5f ? Hot : Plain, [this] { mute(lane_); }}; s[1] = {"Solo", st_->solo == lane_ ? On : Plain, [this] { solo(lane_); }}; s[2] = {sends_ ? "Effects" : "Levels", On, [this] { sends_ = !sends_; dirty_ = true; }}; }
        else { s[0] = {"Songs", On, [this] { songs(); }}; s[1] = {"Starters", Plain, [this] { starters(); }}; s[2] = {"Menu", Hot, [this] { menu(); }}; }
    }
    void copyPattern() { mark(); const int to = (pat_ + 1) & 3; st_->copyAll(pat_, to); pattern(to); toast(std::string("Copied. Now on pattern ") + kPat[to]); }
    void clearLane() { mark(); st_->clear(lane_, pat_); toast("Cleared. SHIFT and − brings it back"); }

    // ---- the MPC's own controls ----
    void button(int n)
    {
        const bool sh = shift_;
        switch (n) {
            case b1: case b2: case b3: { Soft s[3]; softs(s); if (const auto f = s[n - b1].f) f(); dirty_ = true; break; }
            case bSample: setPage(pSound); break; case bSeq: setPage(pSteps); break; case bMute: if (sh) unmute(); else setPage(pMix); break;
            case bLoop: if (sh) { Step& x = lane().steps[pat_][sel_]; if (page_ == pSteps && lane().cell() && x.n) { x.rev = !x.rev; st_->sendStep(lane_, pat_, sel_); touched(); toast(x.rev ? "This chop plays backwards" : "This chop plays forwards"); } else toast("Steps page: turns a chop round"); } else setPage(pSong); break;
            case bKnobFx: group_ = fxGroup(); setPage(pSound); break; case bPadFx: if (page_ == pSteps && !list_.open) stepPads_ = !stepPads_; else { stepPads_ = true; setPage(pSteps); } dirty_ = true; break;
            case bErase: if (sh) copyPattern(); else clearLane(); break;
            case bRepeat: if (sh || !lane().synth()) nextArp(); else { const bool on = lane().p[pArp] > .5f; if (on) arpWas_[lane_] = (int)lane().p[pArp]; st_->set(lane_, pArp, on ? 0.f : (float)std::max(1, arpWas_[lane_])); toast(on ? "Arp off" : std::string("Arp: ") + kArpNames[(int)lane().p[pArp]]); } break;
            case bLevels: if (sh) { st_->song.scale = (st_->song.scale + 1) & 7; st_->sendSong(); touched(); toast(std::string("Scale: ") + kScaleNames[st_->song.scale]); } else nextChord(); break;
            case bChop: chops(); break; case bSelect: if (sh) exportWavs(); else sampleFiles(); break; case bTap: tapHeld_ = true; tapTempo(); break;
            case bMinus: if (sh) undo(); else octave(-1); break; case bPlus: if (sh) undo(); else octave(1); break;
            case bSampleRec: toast("No sampling in this test version"); break; case bSeqRec: record(); break; case bPlay: play(true); break;
            case bStop: if (sh) stopAt_ = now(); else { if (!st_->core.playingNow) for (int i = 0; i < 8; ++i) send('l', i); play(false); } break;
            case bPush: push(); break; case bBank: bankHeld_ = true; bankUsed_ = false; bankAt_ = now(); dirty_ = true; break; case bShift: shift_ = true; dirty_ = true; break;
            default: break;
        }
    }
    void release(int n)
    {
        if (n == bShift) { shift_ = false; stopAt_ = 0; dirty_ = true; } else if (n == bStop) stopAt_ = 0; else if (n == bTap) tapHeld_ = false;
        else if (n == bBank && bankHeld_) { bankHeld_ = false; if (!bankUsed_ && now() - bankAt_ < 1) pickLane(lane_ + (shift_ ? -1 : 1)); dirty_ = true; }
    }
    void push()
    {
        if (list_.open) { listPick(); return; } if (page_ == pSound) soundList(); else if (page_ == pSong) songs(); else if (page_ == pMix) mute(lane_);
        else { mark(); st_->toggle(lane_, pat_, sel_, row()); dirty_ = true; }
    }
    void wheel(int d)
    {
        if (tapHeld_) { setBpm(st_->song.bpm + d); return; } if (list_.open) { listMove(d); return; }
        if (page_ == pSound) nextSound(d); else if (page_ == pMix) pickLane(lane_ + (d > 0 ? 1 : -1)); else if (page_ == pSong) setBpm(st_->song.bpm + d);
        else if (holdPad_ >= 0 && !lane().drum()) nudge(d); else if (shift_) { sel_ = (sel_ + d + 16) & 15; dirty_ = true; } else { row() += d; showRow(); dirty_ = true; }
    }
    void handle(const Event& e)
    {
        switch (e.kind) {
            case 'N': noteIn(e.a, e.b); break; case 'B': button(e.a); break; case 'b': release(e.a); break; case 'W': wheel(e.a); break; case 'p': stepPadUp(e.a); break;
            case 'C': { const float v = (float)e.b / 127.f; if (e.a < ccVolume) turnKnob(e.a - ccK1, v); else if (e.a == ccFader) { const float was = at_[3]; at_[3] = v; if (was >= 0 && v != was) { st_->set(lane_, pLevel, follow(lane().p[pLevel], was, v)); dirty_ = true; } } break; }
            case 'P': if (shift_ || bankHeld_) { bankUsed_ = true; if (e.a < 8) pickLane(e.a); } else if (list_.open) break; else if (page_ == pSteps) stepPad(e.a, e.b); else if (page_ == pMix) { if (e.a < 8) mute(e.a); else solo(e.a - 8); } else if (page_ == pSong) { if (e.a < 4) { st_->song.chain ^= 1 << e.a; st_->sendSong(); touched(); } else if (e.a >= 8 && e.a - 8 != slot_) openSlot(e.a - 8); } break;
            default: break;
        }
    }
    void syncPads()
    {
        const SongLane& l = lane(); if (lane_ != padLane_ && padLane_ >= 0) send('l', padLane_); padLane_ = lane_; padKind_ = l.drum() ? 2 : l.cell() ? 1 : 0; padBase_ = octave_ * (int)scaleSteps(st_->song.scale).size(); padBank_ = bank_; padPlays_ = list_.open || page_ == pSound || (page_ == pSteps && !stepPads_);
    }

    // ---- drawing ----
    void toast(const std::string& s, double secs = 2.5) { toast_ = s; toastEnd_ = now() + secs; dirty_ = true; }
    static constexpr int kTop = 46, kPicH = 120, kKnobY = 170;
    void drawAll()
    {
        c_.clip(0, 0, W, H); c_.rect(0, 0, W, H, cBg); Soft s[3]; softs(s); for (int i = 0; i < 3; ++i) { if (s[i].name.empty()) continue; const int x = 2 + i * 107; const uint32_t f = s[i].look == On ? cSel : s[i].look == Hot ? cHot : cPanel; c_.box(x, 0, 102, 21, 5, f); c_.text(kText, x + 51, 10, s[i].name, s[i].look == On ? cSelInk : s[i].look == Hot ? cHotInk : cInk, Canvas::Centre, 98); }
        if (list_.open) drawList(); else { status(); body(); pageKnobs(); knobs(); } lanes(); note();
    }
    void body() { if (page_ == pSound) picture(); else if (page_ == pSteps) grid(); else if (page_ == pMix) mix(); else songPage(); }
    void note() { if (now() >= toastEnd_) return; const int w = std::min(W - 8, Canvas::width(kText, toast_) + 20); c_.box(160 - w / 2, 142, w, 24, 8, 0xe9f6ff); c_.text(kText, 160, 153, toast_, cSelInk, Canvas::Centre, w - 12); }
    void status()
    {
        const Song& s = st_->song; c_.box(2, 25, 18, 18, 5, kPadCol[lane_]); c_.text(kBold, 11, 33, std::to_string(lane_ + 1), cSelInk, Canvas::Centre); const std::string nm = page_ == pSong ? "Song " + std::to_string(slot_ + 1) : st_->soundName(lane_); c_.text(kName, 26, 33, nm, cInk, Canvas::Left, 168);
        const bool on = st_->core.playingNow; drawnPlay_ = on; c_.text(kBold, 272, 33, std::to_string(s.bpm) + " BPM", cInk, Canvas::Right); c_.text(kBold, 288, 33, kPat[st_->core.playingNow ? st_->core.patNow.load() : pat_], cLine, Canvas::Centre); if (rec_) c_.box(302, 27, 13, 13, 7, cHot); else if (on) c_.tri(303, 33, 12, cHot); else c_.box(303, 28, 11, 11, 2, cOff);
    }
    void knobs()
    {
        for (int i = 0; i < 3; ++i) { const Knob& k = knob_[i]; const int x = 2 + i * 107; c_.box(x, kKnobY, 102, 44, 6, cPanel); if (k.name.empty()) continue; c_.text(kTiny, x + 7, kKnobY + 9, k.name, cDim, Canvas::Left, 90); c_.text(kBig, x + 7, kKnobY + 24, k.text, k.set ? cInk : cOff, Canvas::Left, 92); if (k.set) { c_.box(x + 7, kKnobY + 36, 88, 4, 2, 0x000000); c_.box(x + 7, kKnobY + 36, std::max(3, (int)(88 * k.v)), 4, 2, cSel); } }
    }
    void lanes()
    {
        for (int i = 0; i < 8; ++i) { const int x = i * 40 + 1; if (c_.out(x, 217, 38, 23)) continue; const bool on = i == lane_, off = st_->silent(i); c_.box(x, 217, 38, 23, 5, on ? cSel : cPanel); c_.text(kBold, x + (off ? 9 : 12), 226, std::to_string(i + 1), on ? cSelInk : off ? cOff : cInk, Canvas::Centre); if (off) c_.text(kTiny, x + 26, 226, "off", on ? cSelInk : cHot, Canvas::Centre); const float v = std::min(1.f, std::sqrt(std::max(0.f, st_->core.level[i].load())) * 1.1f); c_.box(x + 4, 234, 30, 3, 1, 0x000000); if (v > .04f) c_.box(x + 4, 234, (int)(30 * v), 3, 1, v > .9f ? cHot : on ? cInk : cLine); }
    }
    void drawList()
    {
        c_.text(kBold, 6, 33, list_.title, cLine, Canvas::Left, 250); const int n = (int)list_.rows.size(), per = 7; c_.text(kTiny, 314, 33, n ? std::to_string(list_.sel + 1) + " of " + std::to_string(n) : "", cDim, Canvas::Right); int top = std::max(0, std::min(n - per, list_.sel - per / 2)); if (!n) c_.text(kText, 160, 120, "No WAV or MP3 files here", cDim, Canvas::Centre);
        for (int i = 0; i < per && top + i < n; ++i) { const int y = kTop + i * 24; const bool s = top + i == list_.sel; const auto& r = list_.rows[(size_t)(top + i)]; if (s) c_.box(2, y, 316, 23, 6, cSel); const int rw = r.second.empty() ? 0 : Canvas::width(kText, r.second) + 12; c_.text(kName, 10, y + 11, r.first, s ? cSelInk : cInk, Canvas::Left, 300 - rw); c_.text(kText, 310, y + 11, r.second, s ? cSelInk : cDim, Canvas::Right); }
    }
    void picture()
    {
        const SongLane& l = lane(); const int x0 = 2, y0 = kTop, w = 316, h = kPicH; c_.box(x0, y0, w, h, 6, 0x000000);
        if (l.cell()) {
            const auto& s = *st_->sample[lane_][0]; const auto& cu = st_->cuts[lane_]; const Step* p = st_->core.playingNow ? &l.steps[st_->core.patNow][std::max(0, st_->core.stepNow.load())] : nullptr; const int on = p && p->n ? p->deg[0] : -1; const float N = (float)std::max<size_t>(1, s.frames());
            for (size_t i = 0; i < cu.size(); ++i) { const int a = x0 + 4 + (int)((float)cu[i] / N * 308), b = x0 + 4 + (int)((i + 1 < cu.size() ? (float)cu[i + 1] : N) / N * 308); c_.rect(a, y0 + 18, std::max(1, b - a - 1), h - 22, kPadCol[i & 7], (int)i == on ? 150 : (int)i / 16 == bank_ ? 64 : 22); }
            for (int i = 0; i < 154; ++i) { int q = 0; for (int k = i * 2048 / 154; k < (i + 1) * 2048 / 154 && k < (int)s.peaks.size(); ++k) q = std::max<int>(q, s.peaks[(size_t)k]); const int z = std::max(1, q * 46 / 255); c_.rect(x0 + 4 + i * 2, y0 + 67 - z, 1, z * 2, cLine); } c_.text(kTiny, 8, y0 + 9, s.name + (l.pack >= 0 ? " · " + Studio::recipeName(l.pack, l.recipe) : ""), cLine, Canvas::Left, 300); return;
        }
        if (l.drum()) {                                                   // laid out like the pads: 1 to 4 below, 5 to 8 above
            const int step = st_->core.stepNow, pt = st_->core.patNow; for (int i = 0; i < 8; ++i) { const int x = x0 + 5 + (i & 3) * 77, y = y0 + (i < 4 ? 62 : 5); const bool hit = (st_->core.playingNow && step >= 0 && l.beat[pt][(size_t)i][(size_t)step]) || padDown_[i] || padDown_[i + 8]; c_.box(x, y, 74, 53, 6, kPadCol[i], hit ? 255 : 48); c_.text(kText, x + 37, y + 26, data::kDrumNames[i], hit ? cSelInk : cInk, Canvas::Centre, 72); } return;
        }
        constexpr int R = 13, M = 52; const float a = l.p[pA], b = l.p[pB], lv = std::min(1.f, st_->core.level[lane_] * 3.2f), cut = .5f + l.p[pCut] * .6f, hh = (float)h * 1.2f; const int keep = c_.y1, keep0 = c_.y0; c_.y0 = std::max(c_.y0, y0); c_.y1 = std::min(c_.y1, y0 + h);
        for (int i = 0; i < R; ++i) {
            const float z = (float)i / (R - 1), s = .58f + .46f * z, by = (float)y0 + hh * (.2f + .56f * std::pow(z, 1.25f)), rw = (float)w * .93f * s, rx = (float)x0 + ((float)w - rw) / 2, amp = hh * .19f * s * cut * (.45f + .8f * lv); const int al = (int)((.2f + .8f * z * z) * 255); const uint32_t col = i == R - 1 && lv > .05f ? cHot : cLine;
            float py[M + 1]; const int live = R - 1 - i; for (int j = 0; j <= M; ++j) { const float x = (float)j / M; py[j] = by - shape(l.e, x, z, tm_, a, b) * amp - (live < rows_ ? trace_[(traceAt_ + live) % 24][j] * hh * .3f * s * std::min(1.f, std::min(x * 9, (1 - x) * 9)) : 0); }
            for (int j = 0; j < M; ++j) { const float ax = rx + rw * (float)j / M, bx = rx + rw * (float)(j + 1) / M; for (int x = (int)ax; x < (int)bx; ++x) { const int yy = (int)(py[j] + (py[j + 1] - py[j]) * ((float)x - ax) / (bx - ax)); for (int y = std::max(yy, c_.y0); y < std::min(c_.y1, (int)(by + hh * .12f)); ++y) if (x >= c_.x0 && x < c_.x1) c_.px[(size_t)(y * W + x)] = 0; } }
            for (int j = 0; j < M; ++j) c_.line(rx + rw * (float)j / M, py[j], rx + rw * (float)(j + 1) / M, py[j + 1], 1.f + .9f * z, col, al);
        }
        c_.y0 = keep0; c_.y1 = keep; c_.text(kTiny, 8, y0 + 9, std::string(st_->engineName(lane_)) + " · " + (l.e == eMist ? st_->sample[lane_][1]->name : data::kEngineInfo[l.e].what), cLine, Canvas::Left, 300);
    }
    void animate(float dt)
    {
        const float lv = std::min(1.f, st_->core.level[lane_] * 3.2f); const uint32_t h = st_->core.hits; if (h != hits_) { punch_ = std::min(3.f, punch_ + 1.2f); hits_ = h; } tm_ += dt * (.5f + lv * 1.4f + punch_); punch_ *= .9f; traceAt_ = (traceAt_ + 23) % 24; for (int j = 0; j <= 52; ++j) trace_[traceAt_][j] = st_->core.scope[(size_t)(30 + j * 3)]; rows_ = lv > .006f ? std::min(24, rows_ + 1) : std::max(0, rows_ - 2);
    }
    void grid()
    {
        const SongLane& l = lane(); const int gx = 46, cw = 17, rh = 15, low = lowRow(), size = (int)scaleSteps(st_->song.scale).size(), step = st_->core.playingNow && st_->core.patNow == pat_ ? st_->core.stepNow.load() : -1; c_.rect(0, kTop, W, kPicH, cBg);
        for (int r = 0; r < 8; ++r) {
            const int y = kTop + (7 - r) * rh, q = low + r; const bool cur = q == row(), root = l.synth() && ((q % size) + size) % size == 0; if (cur) c_.box(0, y, W, rh, 3, 0x24506a); c_.text(kTiny, 3, y + 7, l.drum() ? std::string(data::kDrumNames[q]).substr(0, std::string(data::kDrumNames[q]).find(' ')) : l.cell() ? "Chop" + std::to_string(q + 1) : st_->noteName(lane_, q), cur ? cInk : root ? cLine : cDim, Canvas::Left, 42);
            for (int i = 0; i < 16; ++i) {
                uint32_t f = i % 4 == 0 ? 0x343b40 : 0x20262a; int v = 0; bool tail = false; if (l.drum()) v = l.beat[pat_][(size_t)q][(size_t)i]; else { const Step& x = l.steps[pat_][i]; if (Studio::has(x, q)) v = 1; else for (int k = 1; k <= i && !tail; ++k) { const Step& o = l.steps[pat_][i - k]; if (Studio::has(o, q)) { tail = o.len > k; break; } } if (v && l.cell() && x.rev) f = cHot; }
                if (v) f = f == cHot ? cHot : l.drum() && v == drums::loud ? 0xffffff : l.drum() && v == drums::roll ? cHot : cLine; else if (tail) f = cHeld; if (i == step) f = Canvas::mix(f, 0xffffff, v ? 130 : 60); const int x = gx + i * cw; if (cur && i == sel_) { c_.box(x, y, cw - 1, rh, 3, cHot); c_.box(x + 2, y + 2, cw - 5, rh - 4, 2, v ? f : cBg); } else c_.box(x + 1, y + 1, cw - 3, rh - 2, 3, f);
            }
        }
    }
    void mix()
    {
        c_.rect(0, kTop, W, kPicH, cBg); for (int i = 0; i < 8; ++i) {
            const int x = i * 40 + 1, top = kTop + 15, h = kPicH - 17; const SongLane& l = st_->song.lanes[i]; const bool on = i == lane_, off = st_->silent(i); if (on) c_.box(x, kTop, 38, kPicH, 5, 0x24506a); std::string s = st_->engineName(i); c_.text(kTiny, x + 19, kTop + 7, s, off ? cOff : on ? cInk : cDim, Canvas::Centre, 40); c_.box(x + 9, top, 20, h, 4, 0x000000); const float v = l.p[pLevel], m = off ? 0 : std::min(1.f, std::sqrt(std::max(0.f, st_->core.level[i].load())) * 1.1f); const int fy = top + h - (int)(v * (float)h), my = top + h - (int)(m * v * (float)h);
            for (int y = fy; y < top + h; ++y) c_.row(x + 10, y, 18, off ? 0x2a3034 : y >= my ? Canvas::mix(cSel, cHot, 255 * (top + h - y) / h) : 0x1c4c66, 255); c_.box(x + 6, std::min(top + h - 4, fy - 2), 26, 4, 2, off ? cOff : cInk); if (st_->solo == i) c_.text(kTiny, x + 19, top + h - 10, "solo", cInk, Canvas::Centre);
        }
    }
    void songPage()
    {
        c_.rect(0, kTop, W, kPicH, cBg); c_.text(kTiny, 6, kTop + 6, "Patterns in a row: pads 1 to 4", cDim); for (int i = 0; i < 4; ++i) { const bool on = st_->song.chain >> i & 1, here = st_->core.playingNow && st_->core.patNow == i; c_.box(2 + i * 80, kTop + 14, 76, 32, 6, on ? cSel : cPanel); if (here) c_.box(2 + i * 80, kTop + 41, 76, 5, 2, cHot); c_.text(kTitle, 40 + i * 80, kTop + 28, kPat[i], on ? cSelInk : cDim, Canvas::Centre); }
        c_.text(kTiny, 6, kTop + 56, "Your songs: pads 9 to 16", cDim); c_.text(kTiny, 314, kTop + 56, "wheel: tempo", cDim, Canvas::Right);
        for (int i = 0; i < 8; ++i) { const int x = 2 + (i & 3) * 80, y = kTop + (i < 4 ? 92 : 64); const bool on = slot_ == i; c_.box(x, y, 76, 26, 6, on ? cHot : cPanel); c_.text(kBold, x + 12, y + 12, std::to_string(i + 1), on ? cHotInk : cInk, Canvas::Centre); c_.text(kTiny, x + 24, y + 12, on ? "open" : used_[i] ? "saved" : "empty", on ? cHotInk : used_[i] ? cInk : cOff); }
    }

    // ---- the painter: copies finished parts to the screen, so drawing never waits for its slow link ----
    void part(int x, int y, int w, int h, const std::function<void()>& f) { c_.clip(x, y, w, h); f(); note(); c_.clip(0, 0, W, H); give(x, y, w, h); }
    void give(int x, int y, int w, int h)
    {
        std::lock_guard<std::mutex> g(pm_); for (int j = y; j < y + h; ++j) std::copy(&c_.px[(size_t)(j * W + x)], &c_.px[(size_t)(j * W + x)] + w, &shown_[(size_t)(j * W + x)]);
        if (bx1_ <= bx0_) { bx0_ = x; by0_ = y; bx1_ = x + w; by1_ = y + h; } else { bx0_ = std::min(bx0_, x); by0_ = std::min(by0_, y); bx1_ = std::max(bx1_, x + w); by1_ = std::max(by1_, y + h); } pc_.notify_one();
    }
    void paint()
    {
        std::vector<uint32_t> f((size_t)(W * H)); while (true) { int x, y, w, h; { std::unique_lock<std::mutex> g(pm_); pc_.wait(g, [this] { return bx1_ > bx0_ || painted_; }); if (bx1_ <= bx0_) return; x = bx0_; y = by0_; w = bx1_ - bx0_; h = by1_ - by0_; bx1_ = bx0_ = 0; for (int j = y; j < y + h; ++j) std::copy(&shown_[(size_t)(j * W + x)], &shown_[(size_t)(j * W + x)] + w, &f[(size_t)(j * W + x)]); } scr_.show(f.data(), x, y, w, h); }
    }
    void finish(bool off = false) { c_.clip(0, 0, W, H); c_.rect(0, 0, W, H, cBg); c_.text(kTitle, 160, 112, off ? "Switching off" : "Starting Akai's software", cInk, Canvas::Centre, 310); c_.text(kText, 160, 142, "Your song is saved", cDim, Canvas::Centre); give(0, 0, W, H); { std::lock_guard<std::mutex> g(pm_); painted_ = true; } pc_.notify_one(); painter_.join(); scr_.close(); }

    int loop()
    {
        double lastFrame = 0, lastBars = 0, lastSave = now(), lastLights = 0, powerAt = -9; int step = -2;
        while (!gStop && !quit_) {
            alarm(30); std::vector<Event> ev; std::vector<std::function<void()>> dn; { std::lock_guard<std::mutex> g(em_); ev.swap(events_); dn.swap(done_); } for (auto& e : ev) handle(e); for (auto& d : dn) d(); syncPads(); const double t = now();
            if (power_.pressed() || gPower) { gPower = 0; if (t - powerAt < 4) return 42; powerAt = t; toast("Press POWER again to switch off", 4); } if (stopAt_ > 0 && t - stopAt_ > 1) return 0;
            if (hearEnd_ > 0 && t > hearEnd_) { hearEnd_ = 0; send('n', hearLane_, 0, 95, 0, 0); } if (toastEnd_ > 0 && t > toastEnd_) { toastEnd_ = 0; dirty_ = true; } if (st_->core.playingNow != drawnPlay_ && !list_.open) dirty_ = true; if (holdPad_ < 0) shiftMark_ = false;
            const int s = st_->core.playingNow ? st_->core.stepNow.load() : -1; record(s); if (s >= 0 && st_->song.chain && page_ != pSteps && st_->core.patNow != pat_) { pat_ = st_->core.patNow; dirty_ = true; }
            if (t - lastLights > .03) { lastLights = t; lights(); surf_.flush(); } if (t - lastSave > 1.5) { lastSave = t; saveNow(); }
            if (dirty_ && t - lastFrame > .03) { dirty_ = false; lastFrame = t; drawAll(); give(0, 0, W, H); step = s; }
            else if (!dirty_ && t - lastFrame > .05) { const float dt = (float)std::min(.1, t - lastFrame); lastFrame = t; if (!list_.open) { if (page_ == pSound) { animate(dt); part(0, kTop, W, kPicH, [this] { picture(); }); } else if ((page_ == pSteps || page_ == pSong) && s != step) part(0, kTop, W, kPicH, [this] { body(); }); else if (page_ == pMix) part(0, kTop, W, kPicH, [this] { mix(); }); } step = s; if (t - lastBars > .1) { lastBars = t; part(0, 232, W, 8, [this] { lanes(); }); } }
            screen::nap(4);
        }
        return 0;
    }

    std::string card_, home_; Canvas c_; panel::Display scr_; panel::Power power_; std::unique_ptr<Studio> st_; hw::Midi surf_, keys_; std::thread painter_, sound_, pads_, filer_;
    std::atomic<bool> stop_{false}, open_{false}, noSound_{false}, padPlays_{true}, shift_{false}, bankHeld_{false}, padDown_[16] = {}; std::atomic<int> drops_{0}, padLane_{-1}, padKind_{0}, padBase_{0}, padBank_{0}; std::atomic<float> load_{0}, worst_{0}, volume_{.5f}, peak_[2] = {};
    int padHeld_[16] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1}, keyHeld_[128] = {}; double shaken_ = 0, downAt_[128] = {}; bool waits_[128] = {};   // the MIDI thread's own
    std::mutex em_, jm_, pm_, wm_; std::condition_variable jc_, pc_, wc_; bool idle_ = false; std::vector<Event> events_; std::vector<std::function<void()>> done_; std::deque<std::function<void()>> jobs_; std::vector<uint32_t> shown_ = std::vector<uint32_t>((size_t)(W * H)); int bx0_ = 0, by0_ = 0, bx1_ = 0, by1_ = 0; bool painted_ = false;
    Page page_ = pSound; int lane_ = 0, group_ = 0, pat_ = 0, sel_ = 0, bank_ = 0, octave_ = 0, slot_ = 0, ticket_ = 0, row_[8] = {}, scroll_[8] = {}, arpWas_[8] = {}, holdPad_ = -1; double holdAt_ = 0; bool stepPads_ = true, sends_ = false, dirty_ = true, quit_ = false, rec_ = false, drawnPlay_ = false, exporting_ = false, tapHeld_ = false, bankUsed_ = false, shiftMark_ = false, used_[8] = {};
    List list_; Knob knob_[3]; float at_[4] = {-1, -1, -1, -1}, fine_[3] = {}; std::string fineName_[3]; Song undo_; bool hasUndo_ = false; std::vector<Pending> pending_; std::string toast_, where_; double toastEnd_ = 0, hearEnd_ = 0, tapLast_ = 0, tapBpm_ = 0, stopAt_ = 0, bankAt_ = 0; int hearLane_ = 0, taps_ = 0;
    float tm_ = 0, punch_ = 0, trace_[24][53] = {}; int rows_ = 0, traceAt_ = 0; uint32_t hits_ = 0; int ledWas_[128]; uint32_t padWas_[17];
};

// How long the sound takes to make, compared with how long it lasts: every starter song, and the busiest 128 samples of each.
static int bench()
{
    flushTiny(); for (int n = -1; n < 8; ++n) {
        auto s = std::make_unique<Studio>(); if (n < 0) s->loadDemo(); else s->replace(starterSong(n)); s->core.setRate(44100); s->op('t', 1); float b[256]; double sum = 0, top = 0; const int N = 44100 * 10 / 128; for (int i = 0; i < N; ++i) { const double t = now(); s->core.process(b, 128); const double d = now() - t; sum += d; top = std::max(top, d); }
        std::printf("%-14s %5.1f%% of one core, busiest block %5.1f%%\n", n < 0 ? "Luma Demo" : kStarters[n].name, sum / (N * 128 / 44100.) * 100, top / (128 / 44100.) * 100);
    }
    return 0;
}

int main(int argc, char** argv)
{
    std::setvbuf(stderr, nullptr, _IONBF, 0); const std::string what = argc > 1 ? argv[1] : ""; if (what == "--bench") return bench(); if (argc < 3) { std::fprintf(stderr, "Luma 8 for MPC Sample " VERSION ": started by autorun.sh\n"); return 2; }
    if (what == "--render" && argc > 3) { auto s = std::make_unique<Studio>(); std::string t; Song g; if (!std::strcmp(argv[2], "demo")) s->loadDemo(); else if (readFile(argv[2], t) && fromJson(t, g)) s->replace(g); else return 2; renderSong(s->forBounce(), argv[3], [](int) {}); return 0; }
    if (what != "--run") return 2; std::fprintf(stderr, "Luma 8 for MPC Sample " VERSION "\n"); for (int s : {SIGTERM, SIGINT, SIGHUP}) signal(s, [](int) { gStop = 1; }); signal(SIGPIPE, SIG_IGN);
#ifdef LUMA_TEST
    signal(SIGUSR1, [](int) { gPower = 1; }); if (const char* p = std::getenv("LUMA_PCM")) { hw::Output::testPcm = p; fake::rec = std::fopen(p, "wb"); hw::doIoctl = fake::card; }
#endif
    auto* app = new App(argv[2]); const int r = app->run(); std::fprintf(stderr, "end: %d\n", r); _exit(r);
}
