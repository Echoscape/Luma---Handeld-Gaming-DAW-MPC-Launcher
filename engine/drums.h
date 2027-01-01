// drums.h - Chop Lab's drum machine: four kits of eight synthesized sounds, made once when the app starts, and their voices.
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 ECHOSCAPE
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace drums {
constexpr int kSounds = 8, kKits = 4, kSteps = 16; constexpr double kRate = 44100.0;
static const char* const kNames[kSounds] = {"Kick", "Snare", "Clap", "Hat", "Open hat", "Rim", "Tom", "Perc"};
static const char* const kKitNames[kKits] = {"Stock", "808", "Tight", "Chip"};
enum Hit : uint8_t { off, on, loud, roll };                    // roll = three quick hits inside the step
using Grid = std::array<std::array<uint8_t, kSteps>, kSounds>;

struct Groove { const char* name; const char* row[kSounds]; }; // x on, X loud, r roll
static const Groove kGrooves[8] = {
    {"Boom bap", {"X.....x...x.....", "....X.......X...", "", "x.x.x.x.x.x.x.x.", "", "", "", ""}},
    {"Trap",     {"X......x..x.....", "", "........X.......", "x.x.xrx.x.x.xxr.", "", "", "", ""}},
    {"PlugnB",   {"X.....x...x..x..", "", "....X.......X...", "x.xrx.x.x.x.x.r.", "......x.........", "", "", "...x......x....."}},
    {"R&B",      {"X......x..x.....", "", "....X.......X..x", "x.x.x.x.x.x.x.x.", "", ".......x..x.....", "", ""}},
    {"Hyperpop", {"X..x..x...x..x..", "....X.......X...", "....X.......X..r", "xxxxxxxxxxxxxxrr", "..x...x...x...x.", "", "", "x..x..x..x..x..x"}},
    {"Jersey",   {"X...X...X..x..x.", "", "....x.......x...", "..x...x...x...x.", "", "", "", "...x..x....x..x."}},
    {"House",    {"X...X...X...X...", "", "....X.......X...", "x.x.x.x.x.x.x.x.", "..X...X...X...X.", "", "", ""}},
    {"Slush",    {"X.........x.....", "....X.......X...", "", "x...x...x...x...", "..........x.....", "", "............x.x.", ""}}};
inline Grid gridOf(const Groove& g)
{
    Grid o{}; for (int r = 0; r < kSounds; ++r) for (int i = 0; g.row[r][i] && i < kSteps; ++i) { const char c = g.row[r][i]; o[(size_t)r][(size_t)i] = c == 'x' ? on : c == 'X' ? loud : c == 'r' ? roll : off; }
    return o;
}

inline std::vector<float> make(int kit, int sound)
{
    static const double secs[kSounds] = {.5, .32, .3, .09, .45, .09, .45, .22};
    const bool deep = kit == 1, tight = kit == 2, chip = kit == 3;
    const double len = secs[sound] * (deep && sound == 0 ? 2.4 : tight ? .7 : 1.0), tau = 6.283185307179586;
    std::vector<float> v((size_t)(len * kRate)); uint32_t rng = 7919u * (uint32_t)(kit * 8 + sound + 1);
    auto noise = [&] { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (double)rng / 2147483648.0 - 1.0; };
    auto wave = [&](double ph) { return chip ? (std::fmod(ph, tau) < tau / 2 ? .6 : -.6) : std::sin(ph); };
    static const double metal[6] = {2.0, 3.0, 4.16, 5.43, 6.79, 8.21};
    double ph = 0, ph2 = 0, lp = 0, last = 0, held = 0; double mp[6] = {};
    for (size_t i = 0; i < v.size(); ++i) {
        const double t = (double)i / kRate; double x = 0;
        switch (sound) {
            case 0: { const double f = (deep ? 42 : chip ? 55 : 50) + (deep ? 90 : 130) * std::exp(-t * (deep ? 38 : 30)); ph += tau * f / kRate;
                      x = wave(ph) * std::exp(-t * (deep ? 3.0 : tight ? 11 : 7.5)) + .25 * noise() * std::exp(-t * 400); break; }
            case 1: { ph += tau * (deep ? 175 : 190 + 60 * std::exp(-t * 60)) / kRate; x = .5 * wave(ph) * std::exp(-t * 20) + .6 * noise() * std::exp(-t * (tight ? 24 : 14)); break; }
            case 2: { double e = 0; for (double s : {0.0, .011, .023}) if (t >= s) e = std::max(e, std::exp(-(t - s) * (s > .02 ? 18 : 160))); const double n = noise(); lp += .35 * (n - lp); x = 1.1 * (lp - last) * e * 1.6; last += .08 * (lp - last); break; }
            case 3: case 4: { double m = 0; for (int k = 0; k < 6; ++k) { mp[k] += (deep ? 205.0 : 247.0) * metal[k] * 1.6 / kRate; mp[k] -= std::floor(mp[k]); m += mp[k] < .5 ? 1 : -1; }
                      const double n = .5 * m / 3 + .6 * noise(); lp += .55 * (n - lp); x = .75 * (n - lp) * std::exp(-t * (sound == 3 ? (tight ? 90 : 55) : 8)); break; }
            case 5: { ph += tau * 1720 / kRate; ph2 += tau * 820 / kRate; x = (.6 * wave(ph) + .5 * wave(ph2)) * std::exp(-t * 75); break; }
            case 6: { ph += tau * ((deep ? 85 : 110) + 70 * std::exp(-t * 18)) / kRate; x = wave(ph) * std::exp(-t * 8); break; }
            default: { ph += tau * (chip ? 990 : 640) * (t < .05 ? 1 : 1.5) / kRate; x = .6 * wave(ph) * std::exp(-t * 18); break; }
        }
        if (chip) { if (i % 4 == 0) held = std::round(x * 10) / 10; x = held; }
        v[i] = (float)(std::tanh(x * 1.3) * std::min(1.0, (len - t) * 200));
    }
    float pk = 1e-6f; for (float f : v) pk = std::max(pk, std::fabs(f));
    static const float level[kSounds] = {.95f, .8f, .75f, .42f, .42f, .55f, .8f, .5f}; for (float& f : v) f *= level[sound] / pk;
    return v;
}

class Machine {
public:
    std::vector<float> wav[kKits][kSounds];
    Machine() { for (int k = 0; k < kKits; ++k) for (int s = 0; s < kSounds; ++s) wav[k][s] = make(k, s); }
    void hit(int kit, int s, float gain, float semis)
    {
        if (s == 3 || s == 4) for (auto& v : voices_) if (v.w && (v.sound == 3 || v.sound == 4)) v.fade = .99f;   // the hats cut each other
        Voice* b = &voices_[0]; for (auto& v : voices_) { if (!v.w) { b = &v; break; } if (v.at > b->at) b = &v; }
        *b = {&wav[kit][s], 0, std::pow(2.0, semis / 12.0) * kRate / rate, gain, 1.f, 1.f, s};
    }
    void quiet() { for (auto& v : voices_) v.w = nullptr; }
    void render(float* L, float* R, int n)
    {
        static const float pan[kSounds] = {.5f, .5f, .5f, .58f, .42f, .4f, .36f, .66f};
        for (auto& v : voices_) if (v.w) {
            const std::vector<float>& w = *v.w; const float gl = v.gain * std::min(1.f, 2 * (1 - pan[v.sound])), gr = v.gain * std::min(1.f, 2 * pan[v.sound]);
            for (int i = 0; i < n; ++i) {
                const size_t k = (size_t)v.at; if (k + 1 >= w.size() || v.env < 1e-3f) { v.w = nullptr; break; }
                const float x = (w[k] + (w[k + 1] - w[k]) * (float)(v.at - (double)k)) * v.env; L[i] += x * gl; R[i] += x * gr; v.at += v.inc; v.env *= v.fade;
            }
        }
    }
    double rate = kRate;
private:
    struct Voice { const std::vector<float>* w = nullptr; double at = 0, inc = 1; float gain = 1, env = 1, fade = 1; int sound = 0; };
    Voice voices_[24];
};
} // namespace drums
