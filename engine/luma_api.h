// luma_api.h - Luma 8 as plain C calls, for the Android app, the tests and other front ends.
// SPDX-License-Identifier: MIT
#pragma once
extern "C" {
void  luma_start(double rate);                                            // safe to call again when the rate changes
void  luma_render(float* interleaved, int frames);                        // the sound card's thread
void  luma_cmd(const char* text);                                         // "p lane param value;..." - see luma_api.cpp
void  luma_key(int button, int down);                                     // one of the eight note buttons, on the picked lane
void  luma_keymap(int slotShift, float velocity);
const char* luma_status();                                                // these return text that stays valid until the thread's next call
const char* luma_scope();
const char* luma_recipes(int pack);
const char* luma_recipe(int lane, int pack, int recipe);
const char* luma_clip(int lane, int kind);
void  luma_load(int lane, int kind, const char* name, const float* L, const float* R, int frames, double rate);   // kind 0 Cell, 1 Mist
void  luma_reset_clip(int lane, int kind);                                 // back to the built-in sample
void  luma_cut(int lane, int slices);                                     // 0 = where the hits are
}
