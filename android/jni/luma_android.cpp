// luma_android.cpp - joins the Android app to the sound engine, and plays it through AAudio with as little delay as the device allows.
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 ECHOSCAPE
#include "../../engine/luma_api.h"
#include <aaudio/AAudio.h>
#include <jni.h>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

namespace {
std::mutex mu; AAudioStream* stream = nullptr; bool wanted = false; std::atomic<int> underruns{0}, burst{0};

aaudio_data_callback_result_t play(AAudioStream* s, void*, void* out, int32_t n)
{
    luma_render((float*)out, n);
    const int u = AAudioStream_getXRunCount(s);                          // a crackle: give the sound one more burst of room
    if (u > underruns.load(std::memory_order_relaxed)) { underruns.store(u, std::memory_order_relaxed); AAudioStream_setBufferSizeInFrames(s, std::min(AAudioStream_getBufferSizeInFrames(s) + burst.load(), AAudioStream_getBufferCapacityInFrames(s))); }
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}
void reopen(AAudioStream* dead);
void failed(AAudioStream* s, void*, aaudio_result_t) { std::thread([s] { reopen(s); }).detach(); }   // headphones in or out: not allowed to restart from here

bool open()
{
    AAudioStreamBuilder* b = nullptr; if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) return false;
    AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_FLOAT); AAudioStreamBuilder_setChannelCount(b, 2); AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY); AAudioStreamBuilder_setSharingMode(b, AAUDIO_SHARING_MODE_EXCLUSIVE);
    AAudioStreamBuilder_setDataCallback(b, play, nullptr); AAudioStreamBuilder_setErrorCallback(b, failed, nullptr);
    AAudioStream* s = nullptr; const aaudio_result_t r = AAudioStreamBuilder_openStream(b, &s); AAudioStreamBuilder_delete(b); if (r != AAUDIO_OK) return false;
    luma_start(AAudioStream_getSampleRate(s)); burst = std::max(48, AAudioStream_getFramesPerBurst(s)); underruns = 0; AAudioStream_setBufferSizeInFrames(s, burst * 2);
    if (AAudioStream_requestStart(s) != AAUDIO_OK) { AAudioStream_close(s); return false; } stream = s; return true;
}
void shut() { if (stream) { AAudioStream* s = stream; stream = nullptr; AAudioStream_requestStop(s); AAudioStream_close(s); } }
void reopen(AAudioStream* dead) { std::lock_guard<std::mutex> g(mu); if (stream != dead) return; shut(); if (wanted) open(); }

struct Text { JNIEnv* e; jstring s; const char* c; Text(JNIEnv* env, jstring str) : e(env), s(str), c(str ? env->GetStringUTFChars(str, nullptr) : nullptr) {} ~Text() { if (c) e->ReleaseStringUTFChars(s, c); } };
} // namespace

#define J(type, name) extern "C" JNIEXPORT type JNICALL Java_us_thumpermusic_luma_Engine_##name
J(void, prepare)(JNIEnv*, jclass) { luma_start(48000); }
J(jboolean, resume)(JNIEnv*, jclass) { std::lock_guard<std::mutex> g(mu); wanted = true; return stream || open(); }
J(void, pause)(JNIEnv*, jclass) { std::lock_guard<std::mutex> g(mu); wanted = false; shut(); }
J(void, cmd)(JNIEnv* e, jclass, jstring t) { Text x(e, t); if (x.c) luma_cmd(x.c); }
J(void, key)(JNIEnv*, jclass, jint b, jint d) { luma_key(b, d); }
J(void, keymap)(JNIEnv*, jclass, jint s, jfloat v) { luma_keymap(s, v); }
J(jstring, status)(JNIEnv* e, jclass) { return e->NewStringUTF(luma_status()); }
J(jstring, scope)(JNIEnv* e, jclass) { return e->NewStringUTF(luma_scope()); }
J(jstring, recipes)(JNIEnv* e, jclass, jint p) { return e->NewStringUTF(luma_recipes(p)); }
J(jstring, recipe)(JNIEnv* e, jclass, jint l, jint p, jint r) { return e->NewStringUTF(luma_recipe(l, p, r)); }
J(jstring, clip)(JNIEnv* e, jclass, jint l, jint k) { return e->NewStringUTF(luma_clip(l, k)); }
J(void, cut)(JNIEnv*, jclass, jint l, jint n) { luma_cut(l, n); }
J(void, resetClip)(JNIEnv*, jclass, jint l, jint k) { luma_reset_clip(l, k); }
J(void, load)(JNIEnv* e, jclass, jint lane, jint kind, jstring name, jbyteArray pcm, jint rate)     // 16-bit stereo
{
    Text x(e, name); const int n = e->GetArrayLength(pcm) / 4; std::vector<int16_t> d((size_t)n * 2); e->GetByteArrayRegion(pcm, 0, n * 4, (jbyte*)d.data());
    std::vector<float> l((size_t)n), r((size_t)n); for (int i = 0; i < n; ++i) { l[(size_t)i] = d[(size_t)i * 2] / 32768.f; r[(size_t)i] = d[(size_t)i * 2 + 1] / 32768.f; } luma_load(lane, kind, x.c ? x.c : "Sample", l.data(), r.data(), n, rate);
}
