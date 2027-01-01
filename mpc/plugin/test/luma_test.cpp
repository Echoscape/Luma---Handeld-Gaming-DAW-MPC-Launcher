// luma_test.cpp - loads the built Luma 8 the way an MPC does: plays notes and its transport, taps its pages, saves and loads a project.
//   g++ -std=c++17 -O1 -I../framework luma_test.cpp -ldl -lpthread -o t && ./t luma8.so [folder for page states]
#include "mpc_vst2_abi.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <map>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <vector>
static VstTimeInfo now; static double bpm = 120; static int bad = 0, slow = 1; static std::map<int, int> told; static void check(bool ok, const char* w) { std::printf("%s  %s\n", ok ? "ok  " : "FAIL", w); std::fflush(stdout); bad += !ok; }
static VstIntPtr host(AEffect*, VstInt32 op, VstInt32 i, VstIntPtr, void*, float) { if (op == audioMasterVersion) return 2400; if (op == audioMasterGetTime) return (VstIntPtr)&now; if (op == audioMasterAutomate) ++told[i]; return 0; }
struct Plug {
    AEffect* e; std::map<std::string, int> at; std::vector<float> L = std::vector<float>(128), R = L, all; double level = 0, busy = 0; bool sane = true;
    explicit Plug(AEffect* (*entry)(audioMasterCallback)) { e = entry(host); call(effOpen); for (int i = 0; i < e->numParams; ++i) { char b[256] = {}; call(effGetParamName, i, 0, b); at[b] = i; } e->dispatcher(e, effSetSampleRate, 0, 0, nullptr, 44100); call(effSetBlockSize, 0, 128); call(effMainsChanged, 0, 1); }
    ~Plug() { call(effMainsChanged, 0, 0); call(effClose); }
    VstIntPtr call(int op, int i = 0, VstIntPtr v = 0, void* p = nullptr) { return e->dispatcher(e, op, i, v, p, 0); }
    void run(double sec, bool play) { level = 0; all.clear(); const auto t0 = std::chrono::steady_clock::now(); double work = 0; int n = 0; for (int b = 0; b < sec * 44100 / 128; ++b, ++n) { now.sampleRate = 44100; now.tempo = bpm; now.flags = kVstTempoValid | kVstPpqPosValid | (play ? kVstTransportPlaying : 0); float* o[2] = {L.data(), R.data()}; float* in[2] = {nullptr, nullptr};
        const auto a = std::chrono::steady_clock::now(); e->processReplacing(e, in, o, 128); work += std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count(); for (float x : L) { sane &= std::isfinite(x) && std::fabs(x) < 4; level += x * x; all.push_back(x); } if (play) now.ppqPos += 128 / 44100.0 * bpm / 60; std::this_thread::sleep_until(t0 + std::chrono::microseconds((long)((b + 1) * 2902) * slow)); } busy = work / (sec + 1e-9); }
    void note(int n, int v, int ch = 0) { VstMidiEvent m{}; m.type = kVstMidiType; m.byteSize = sizeof m; m.midiData[0] = (char)((v ? 0x90 : 0x80) | ch); m.midiData[1] = (char)n; m.midiData[2] = (char)v; struct { VstInt32 n; VstIntPtr r; VstEvent* e[2]; } ev{1, 0, {(VstEvent*)&m, nullptr}}; call(effProcessEvents, 0, 0, &ev); }
    float get(const std::string& n) { return e->getParameter(e, at.at(n)); } int num(const std::string& n, int count) { return (int)std::lround(get(n) * (count - 1)); }
    std::string text(const std::string& n) { char b[256] = {}; call(effGetParamDisplay, at.at(n), 0, b); return b; }
    void set(const std::string& n, float v) { e->setParameter(e, at.at(n), v); } void turn(const std::string& n, int k, int count) { set(n, (float)k / (count - 1)); run(.15, false); }
    void tap(const std::string& n, int k, int count) { const float v = (float)k / (count - 1); const auto ms = [](int t) { std::this_thread::sleep_for(std::chrono::milliseconds(t)); }; set(n, v); ms(40); set(n, 0); ms(50); set(n, v); ms(30); set(n, 0); ms(150); run(.15, false); }   // one touch arrives as two
    std::string grid() { std::string s; for (int i = 1; i <= 128; ++i) s += (char)('0' + num("Cell " + std::to_string(i), 8)); return s; }
    int on(int row) { int n = 0; for (char c : grid().substr((size_t)row * 16, 16)) n += c >= '4'; return n; } int any() { int n = 0; for (int r = 0; r < 8; ++r) n += on(r); return n; }
    void shot(const char* dir, const char* name) { if (!dir) return; FILE* f = std::fopen((std::string(dir) + "/" + name + ".json").c_str(), "w"); std::fprintf(f, "["); for (int i = 0; i < e->numParams; ++i) { char d[256] = {}; call(effGetParamDisplay, i, 0, d); std::string t; for (char c : std::string(d)) { if (c == '"' || c == '\\') t += '\\'; t += c; } std::fprintf(f, "%s{\"v\": %f, \"txt\": \"%s\"}", i ? "," : "", e->getParameter(e, i), t.c_str()); } std::fprintf(f, "]"); std::fclose(f); }
    std::vector<uint8_t> save() { void* d = nullptr; const VstIntPtr k = call(effGetChunk, 0, 0, &d); return {(uint8_t*)d, (uint8_t*)d + k}; }
};
static void wav(const std::string& p) { FILE* f = std::fopen(p.c_str(), "wb"); const int n = 88200; auto w = [&](const void* d, size_t k) { std::fwrite(d, 1, k, f); }; auto i4 = [&](uint32_t v) { w(&v, 4); }; auto i2 = [&](uint16_t v) { w(&v, 2); }; w("RIFF", 4); i4(36 + n * 2); w("WAVEfmt ", 8); i4(16); i2(1); i2(1); i4(44100); i4(88200); i2(2); i2(16); w("data", 4); i4(n * 2); for (int i = 0; i < n; ++i) i2((uint16_t)(int16_t)(20000 * std::sin(i * .06) * std::exp(-(i % 11025) / 2000.))); std::fclose(f); }
static double beatsIn(const std::vector<float>& a) { size_t i = 0; while (i < a.size() && std::fabs(a[i]) < .01f) ++i; return (double)i / 44100 * bpm / 60; }   // how long until the first sound, in beats
int main(int argc, char** argv)
{
    void* so = dlopen(argv[1], RTLD_NOW); if (!so) { std::puts(dlerror()); return 2; } auto entry = (AEffect * (*)(audioMasterCallback)) dlsym(so, "VSTPluginMain"); const char* dir = argc > 2 ? argv[2] : nullptr; if (std::getenv("SLOW")) slow = std::atoi(std::getenv("SLOW"));
    char tmp[] = "/tmp/luma-media-XXXXXX"; const std::string media = mkdtemp(tmp); mkdir((media + "/CARD").c_str(), 0777); mkdir((media + "/CARD/Loops").c_str(), 0777); wav(media + "/CARD/Loops/My Loop.wav"); setenv("LUMA_MEDIA", media.c_str(), 1); std::vector<uint8_t> project; std::string kept;
    {
        Plug p(entry); char n[256] = {}; p.call(effGetEffectName, 0, 0, n); check(!std::strcmp(n, "Luma 8") && p.e->uniqueID == (('E' << 24) | ('c' << 16) | ('L' << 8) | 'u'), "it has its own name and number"); p.run(.6, true); check(p.level < 1e-6 && p.any() == 0, "a new track is empty and silent, also while the MPC plays"); p.run(.1, false);
        p.note(36, 100); p.run(.4, false); check(p.level > .1, "a pad plays the picked lane"); p.note(36, 0); p.run(1.5, false); p.run(.2, false); check(p.level < 1e-3, "and stops");
        for (int k = 1; k <= 9; ++k) { p.tap("Engine Tap", k, 10); p.note(36, 100); p.run(.4, false); const double l = p.level; p.note(36, 0); p.run(.8, false); if (l < .05 || p.num("Engine Lit", 10) != k) check(false, ("engine " + std::to_string(k)).c_str()); } check(true, "all nine engines tried from the page");
        p.tap("Engine Tap", 1, 10); p.tap("Sound Tap", 3, 9); check(p.num("Sound Lit", 9) == 3 && p.text("Title") == "2  Sugar Stab", "a tap picks a sound, once");
        p.tap("Grid Tap", 7 * 16 + 1, 129); check(p.on(7) == 1, "a tap sets a step, and the second press of the same tap does not clear it"); now.ppqPos = 0; p.run(.3, true); check(p.level > .05, "the step plays when the MPC plays"); p.tap("Grid Tap", 7 * 16 + 1, 129); check(p.any() == 0, "another tap clears it");
        // in time: one step at 5, so the sound has to start one beat after the MPC does, at any tempo and from any place
        p.run(2, false); p.turn("Lane", 0, 8); p.tap("Grid Tap", 7 * 16 + 5, 129); check(p.on(7) == 1, "a drum step"); for (double t : {90., 174.}) { bpm = t; now.ppqPos = 0; p.run(1.2, true); const double b = beatsIn(p.all); check(std::fabs(b - 1) < .03, ("in time with the MPC at " + std::to_string((int)t) + " BPM (" + std::to_string(b) + " beats)").c_str()); p.run(.5, false); }
        bpm = 120; now.ppqPos = 64.5; p.run(1, true); check(std::fabs(beatsIn(p.all) - .5) < .03, "also when the MPC starts in the middle"); p.set("Play With MPC", 0); now.ppqPos = 0; p.run(.6, false); p.run(1, true); check(p.level < 1e-3, "Play with the MPC can be switched off"); p.set("Play With MPC", 1); p.tap("Do Tap", 4, 24);
        p.turn("Lane", 1, 8); p.set("Cutoff", .2f); p.run(.2, false); check(std::fabs(p.get("2 Cutoff") - .2f) < .01f, "a knob turns the picked lane"); p.set("2 Cutoff", .8f); p.run(.2, false); check(std::fabs(p.get("Cutoff") - .8f) < .01f, "and the lane's own control moves it too");
        p.turn("Pad Notes", 1, 2); p.note(60, 100); p.run(.3, false); check(p.level > .01, "Piano notes play"); p.note(60, 0); p.run(.5, false); p.turn("Lanes By Channel", 1, 2); p.note(36, 120, 0); p.run(.2, false); check(p.level > .01, "a MIDI channel plays its own lane"); p.note(36, 0, 0); p.turn("Lanes By Channel", 0, 2); p.turn("Pad Notes", 0, 2);
        p.tap("Song Tap", 2, 10); check(p.text("Lane Name 2") == "Sub Heart" && p.num("Song Lit", 10) == 2 && p.text("Info") == "A Minor", "a starter song opens from the page"); bpm = 150; now.ppqPos = 0; p.run(2, true); check(p.level > 5, "and plays"); std::printf("      %.0f%% of one core of this computer\n", p.busy * 100); p.shot(dir, "a");
        p.turn("Lane", 0, 8); p.shot(dir, "b"); p.tap("Do Tap", 3, 24); p.tap("Do Tap", 7, 24); p.tap("Do Tap", 6, 24); p.tap("Solo Tap", 1, 9); check(p.num("Solo 1", 2) == 1, "solo"); p.tap("Solo Tap", 1, 9);
        p.turn("Lane", 7, 8); p.tap("Do Tap", 11, 24); p.tap("Recipe Tap", 3, 11); std::printf("      %s, %s: lit %d, %d steps, %s\n", p.text("Pack").c_str(), p.text("Recipe 3").c_str(), p.num("Recipe Lit", 11), p.any(), p.text("Message").c_str()); check(p.num("Recipe Lit", 11) == 3 && p.any() > 1, "a recipe fills the steps"); kept = p.text("Title"); p.tap("Do Tap", 15, 24); p.shot(dir, "c");
        p.tap("Do Tap", 18, 24); check(p.text("File 1") == "CARD", "Drives shows the card"); p.tap("File Tap", 1, 8); int k = 1; while (k < 7 && p.text("File " + std::to_string(k)) != "Loops") ++k; p.tap("File Tap", k, 8); check(p.text("File 1") == "My Loop.wav", "a folder opens"); p.tap("File Tap", 1, 8); p.run(.5, false); check(p.text("Sample Name") == "My Loop" && p.num("File Lit", 8) == 1, "a sample loads"); p.shot(dir, "d");
        // presets, as the MPC's browser loads them; and its habit of nudging the first parameter
        p.call(effSetProgram, 0, 9 + 4); p.run(.4, false); check(p.text("Title") == "8  Hyper Lead", "a sound preset changes the picked lane"); p.call(effSetProgram, 0, 3); p.run(.4, false); check(p.text("Info") == "F Minor", "a song preset opens the song"); p.turn("Lane", 7, 8); p.tap("Do Tap", 18, 24); p.tap("File Tap", 1, 8); p.tap("File Tap", k, 8); p.tap("File Tap", 1, 8); p.run(.5, false); p.turn("Lane", 2, 8); p.tap("Do Tap", 4, 24); p.tap("Grid Tap", 3, 129); p.set("3 Level", .33f); p.run(.3, false); kept = p.grid();
        project = p.save(); check(project.size() > 1000, "a project can be saved"); told.clear(); p.run(1, false); check(told.empty(), "nothing is sent to the MPC while nothing changes"); check(p.sane, "the sound never breaks up");
    }
    {
        Plug p(entry); p.call(effSetChunk, 0, (VstIntPtr)project.size(), project.data()); const float v = p.get("Volume"); p.set("Volume", v > .5f ? v - .01f : v + .01f); p.set("Volume", v); p.run(1, false); check(p.grid() == kept && p.num("Lane", 8) == 2 && std::fabs(p.get("3 Level") - .33f) < .01f && p.text("Info") == "F Minor", "the project comes back as it was, edits and all"); p.turn("Lane", 7, 8); check(p.text("Sample Name") == "My Loop", "with its sample");
        now.ppqPos = 0; p.run(1, true); check(p.level > 1 && p.sane, "and plays"); auto again = p.save(); p.call(effSetChunk, 0, (VstIntPtr)again.size(), again.data()); p.run(.5, false); check(p.text("Info") == "F Minor", "loading over a running one works");
        again.resize(again.size() / 2); p.call(effSetChunk, 0, (VstIntPtr)again.size(), again.data()); p.run(.3, false); check(true, "a damaged project does not crash it");
    }
    { Plug a(entry), b(entry); a.run(.2, true); b.run(.2, true); check(a.sane && b.sane, "two at once"); } { AEffect* e = entry(host); e->dispatcher(e, effOpen, 0, 0, nullptr, 0); e->dispatcher(e, effClose, 0, 0, nullptr, 0); check(true, "opened only to be listed"); }
    std::printf(bad ? "%d FAILED\n" : "all passed\n", bad); return bad != 0;
}
