// luma_api.cpp - text commands in, short text answers out.
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 ECHOSCAPE
//
//   p lane param value          a setting                 s lane pattern step len vel pitch repeats backwards count d0..d3   a step
//   d lane pattern row step v   a drum step (0-3)         w lane pattern        clear          n lane degree key down vel    a note
//   t 0|1  play                 q pattern  next pattern   c mask  chain         b bpm          y root scale
//   l lane pick                 u pump     g master       x all sound off
#include "luma_api.h"
#include "luma.h"
#include <cstdio>
#include <cstdlib>

namespace {
std::unique_ptr<luma::Core> core; std::atomic<int> shift{0}; std::atomic<float> vel{.85f};
std::mutex clipMu; std::shared_ptr<chop::Sample> smp[luma::kLanes][2], builtIn[2]; std::vector<uint32_t> cuts[luma::kLanes]; thread_local std::string say;

std::string safe(const std::string& s) { std::string o; for (char c : s) if ((unsigned char)c >= 32 && c != '"' && c != '\\') o += c; return o; }
void put(int lane, int kind, std::shared_ptr<chop::Sample> s, const chop::CutSpec& cut)
{
    auto c = std::make_shared<luma::Clip>(); c->s = s; if (kind == 0) { chop::Snapshot t; chop::makeSlices(*s, cut, s->bpm > 0 ? s->bpm : 120.f, t); c->start = t.start; c->end = t.end; cuts[lane] = t.start; }
    smp[lane][kind] = s; luma::Core::Cmd q{}; q.op = 'S'; q.a = lane; q.b = kind; q.clip = c; core->send(q);
}
} // namespace

extern "C" {
void luma_start(double rate)
{
    if (!core) { core = std::make_unique<luma::Core>(); auto d = std::make_shared<chop::Sample>(); chop::makeDemo(*d); chop::analyse(*d); chop::measurePeaks(*d); auto m = luma::mistDefault(); builtIn[0] = d; builtIn[1] = m; std::lock_guard<std::mutex> g(clipMu); for (int i = 0; i < luma::kLanes; ++i) { smp[i][0] = d; smp[i][1] = m; cuts[i].clear(); for (uint32_t k = 0; k < 16; ++k) cuts[i].push_back((uint32_t)(d->frames() * k / 16)); } }
    core->setRate(rate);
}
void luma_render(float* o, int n) { if (core) core->process(o, n); else std::fill(o, o + n * 2, 0.f); }
void luma_key(int b, int down) { if (!core) return; luma::Core::Cmd c{}; c.op = 'k'; c.a = b; c.b = down; c.d = shift.load(); c.f = vel.load(); core->send(c); }
void luma_keymap(int s, float v) { shift = s; vel = v; }

void luma_cmd(const char* t)
{
    if (!core || !t) return;
    while (*t) {
        while (*t == ' ' || *t == ';' || *t == '\n') ++t; if (!*t) break; luma::Core::Cmd c{}; c.op = *t++; float v[16] = {}; int n = 0;
        while (*t && *t != ';') { char* e; const float x = std::strtof(t, &e); if (e == t) { ++t; continue; } if (n < 16) v[n++] = std::isfinite(x) ? x : 0; t = e; }
        c.a = (int)v[0]; c.b = (int)v[1]; c.c = (int)v[2]; c.d = (int)v[3];
        switch (c.op) {
            case 'p': c.f = v[2]; break;
            case 's': c.s.len = (uint8_t)luma::clamp(v[3], 1, 16); c.s.vel = (uint8_t)luma::clamp(v[4], 1, 127); c.s.pit = (int8_t)luma::clamp(v[5], -36, 36); c.s.reps = (uint8_t)luma::clamp(v[6], 1, 8); c.s.rev = v[7] > .5f; c.s.n = (uint8_t)luma::clamp(v[8], 0, 4); for (int i = 0; i < 4; ++i) c.s.deg[i] = (int8_t)luma::clamp(v[9 + i], -60, 127); break;
            case 'd': c.c = ((int)v[2] & 7) << 4 | ((int)v[3] & 15); c.d = (int)v[4]; break;
            case 'n': c.f = v[4]; break;
            case 'b': case 'u': case 'g': c.f = v[0]; break;
            case 'w': case 't': case 'q': case 'c': case 'y': case 'l': case 'x': break;
            default: continue;
        }
        core->send(c);
    }
}
const char* luma_status()
{
    if (!core) return "{}"; char b[400]; int n = std::snprintf(b, sizeof b, "{\"play\":%d,\"step\":%d,\"pos\":%.2f,\"pat\":%d,\"hits\":%u,\"out\":%.3f,\"lv\":[", (int)core->playingNow.load(), core->stepNow.load(), core->posNow.load(), core->patNow.load(), core->hits.load(), core->master.load());
    for (int i = 0; i < luma::kLanes; ++i) n += std::snprintf(b + n, sizeof b - (size_t)n, "%s%.3f", i ? "," : "", core->level[i].load()); std::snprintf(b + n, sizeof b - (size_t)n, "]}"); say = b; return say.c_str();
}
const char* luma_scope() { say.clear(); if (!core) return ""; char b[8]; for (auto& s : core->scope) { std::snprintf(b, sizeof b, "%d,", (int)luma::clamp(s.load() * 300, -99, 99)); say += b; } say += "0"; return say.c_str(); }
const char* luma_recipes(int pack)
{
    using namespace chop::recipes; pack = std::max(0, std::min(kNumPacks - 1, pack)); say = "{\"pack\":\"" + std::string(kPacks[pack]) + "\",\"packs\":" + std::to_string(kNumPacks) + ",\"names\":["; for (int i = 0; i < kPerPack; ++i) say += std::string(i ? ",\"" : "\"") + kAdj[pack][i % 10] + " " + kNouns[i / 10] + "\""; say += "]}"; return say.c_str();
}
const char* luma_recipe(int lane, int pack, int r)                        // cuts the lane's sample the recipe's way and returns its 16 steps
{
    using namespace chop; if (!core) return "{}"; lane &= 7; pack = std::max(0, std::min(recipes::kNumPacks - 1, pack)); r = std::max(0, std::min(recipes::kPerPack - 1, r)); std::lock_guard<std::mutex> g(clipMu); auto s = smp[lane][0]; if (!s) return "{}";
    const auto& rc = recipes::kAll[pack * recipes::kPerPack + r]; put(lane, 0, s, cutForRecipe(rc)); Cooked k; cookRecipe(rc, (int)cuts[lane].size(), s->keyMinor, k);
    say = "{\"swing\":" + std::to_string(std::max(0.f, k.swing) * 2) + ",\"slices\":" + std::to_string(cuts[lane].size()) + ",\"steps\":["; for (int i = 0; i < 16; ++i) { const int c = k.step[i]; say += (i ? ",[" : "[") + std::to_string(c) + "," + std::to_string(k.pitch[i] + (int)std::lround(k.speed)) + "," + std::to_string(k.ratchet[i]) + "," + (c >= 0 && k.rev[(size_t)c] ? "1" : "0") + "]"; } say += "]}"; return say.c_str();
}
const char* luma_clip(int lane, int kind)
{
    lane &= 7; kind = kind ? 1 : 0; std::lock_guard<std::mutex> g(clipMu); auto s = smp[lane][kind]; if (!s) return "{}"; char b[96]; std::snprintf(b, sizeof b, "\",\"bpm\":%.1f,\"sec\":%.2f,\"peaks\":[", s->bpm, (double)s->frames() / s->sr); say = "{\"name\":\"" + safe(s->name) + b;
    const size_t P = s->peaks.size(); for (int i = 0; i < 128; ++i) { int m = 0; for (size_t j = P * (size_t)i / 128; j < P * (size_t)(i + 1) / 128; ++j) m = std::max(m, (int)s->peaks[j]); say += (i ? "," : "") + std::to_string(m); }
    say += "],\"cuts\":["; if (!kind) for (size_t i = 0; i < cuts[lane].size(); ++i) { std::snprintf(b, sizeof b, "%s%.4f", i ? "," : "", (double)cuts[lane][i] / (double)std::max<size_t>(1, s->frames())); say += b; } say += "]}"; return say.c_str();
}
void luma_load(int lane, int kind, const char* name, const float* L, const float* R, int n, double rate)
{
    if (!core || n < 200 || !L) return; lane &= 7; kind = kind ? 1 : 0; auto s = std::make_shared<chop::Sample>(); s->name = name ? name : "Sample"; s->sr = rate; const size_t m = (size_t)std::min((double)n, rate * chop::kMaxSeconds); s->L.assign(L, L + m); if (R) s->R.assign(R, R + m); else s->R = s->L;
    float pk = 0; for (size_t i = 0; i < m; ++i) { if (!std::isfinite(s->L[i])) s->L[i] = 0; if (!std::isfinite(s->R[i])) s->R[i] = 0; pk = std::max(pk, std::max(std::fabs(s->L[i]), std::fabs(s->R[i]))); } if (pk > 1e-5f) for (size_t i = 0; i < m; ++i) { s->L[i] *= .9f / pk; s->R[i] *= .9f / pk; }
    if (!kind) chop::analyse(*s); chop::measurePeaks(*s); std::lock_guard<std::mutex> g(clipMu); put(lane, kind, s, chop::CutSpec());
}
void luma_reset_clip(int lane, int kind) { if (!core) return; lane &= 7; kind = kind ? 1 : 0; std::lock_guard<std::mutex> g(clipMu); if (smp[lane][kind] != builtIn[kind]) put(lane, kind, builtIn[kind], chop::CutSpec()); }
void luma_cut(int lane, int slices) { if (!core) return; lane &= 7; std::lock_guard<std::mutex> g(clipMu); if (!smp[lane][0]) return; chop::CutSpec c; if (slices <= 0) c.kind = 1; else c.count = std::min(64, slices); put(lane, 0, smp[lane][0], c); }
}
