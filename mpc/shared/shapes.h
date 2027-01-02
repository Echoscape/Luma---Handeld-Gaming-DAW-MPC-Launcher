// shapes.h - the moving picture of each engine: how high the line is at x (0..1), for a line z (0 far, 1 near) at time t.
// SPDX-License-Identifier: MIT, Copyright (c) 2026 ECHOSCAPE
#pragma once
#include "studio.h"

namespace luma {
inline float shape(int e, float x, float z, float t, float a, float b)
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
} // namespace luma
