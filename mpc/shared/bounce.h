// bounce.h - a song as WAV files, for the launcher and the MPC Sample version.
// SPDX-License-Identifier: MIT, Copyright (c) 2026 ECHOSCAPE
#pragma once
#include "studio.h"
#include <functional>

namespace luma {
// ---- a song as WAV files: each loops cleanly, because the end of the last note rings into the start ------------------
inline void renderSong(const Studio::Bounce& b, const std::string& dir, const std::function<void(int)>& step)
{
    const int bars = std::max(1, __builtin_popcount((unsigned)b.song.chain)); const size_t n = (size_t)std::lround(bars * 4 * 60.0 / b.song.bpm * 44100);
    for (int w = -1; w < kLanes; ++w) {
        step(w); if (w >= 0) { bool any = false; for (int pt = 0; pt < kPatterns; ++pt) if (b.song.chain ? b.song.chain >> pt & 1 : pt == b.song.pat) { for (auto& s : b.song.lanes[w].steps[pt]) any |= s.n > 0; for (auto& r : b.song.lanes[w].beat[pt]) for (auto v : r) any |= v > 0; } if (!any || b.song.lanes[w].p[pMute] > .5f) continue; }
        auto core = std::make_unique<Core>(); core->setRate(44100); Studio::send(*core, b.song, w, b.clips); float buf[512]; core->process(buf, 2); { Core::Cmd c{}; c.op = 't'; c.a = 1; core->send(c); }
        chop::Sample s; s.sr = 44100; s.L.resize(n); s.R.resize(n); size_t at = 0; const size_t skip = n; while (at < skip + n) { const int k = (int)std::min<size_t>(256, skip + n - at); core->process(buf, k); for (int i = 0; i < k; ++i) if (at + (size_t)i >= skip) { s.L[at + (size_t)i - skip] = buf[i * 2]; s.R[at + (size_t)i - skip] = buf[i * 2 + 1]; } at += (size_t)k; }
        const SongLane& l = b.song.lanes[std::max(0, w)]; const std::string nm = w < 0 ? "Mix" : std::to_string(w + 1) + " " + data::kSounds[l.e][l.i].name; if (chop::files::saveWav(chop::files::join(dir, chop::files::plainName(nm) + ".wav"), s, 0, n) != chop::files::Saved::ok) { step(-2); return; }
    }
    step(99);
}
} // namespace luma
