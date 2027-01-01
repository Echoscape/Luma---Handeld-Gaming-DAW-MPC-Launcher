"""Plays Luma's engine off line and measures it.   python3 engine/test/engine_test.py libluma.so"""
import ctypes as C, json, sys, time
import numpy as np
lib = C.CDLL(sys.argv[1]); SR = 48000
for f in ("status", "scope", "recipes", "recipe", "clip"): getattr(lib, "luma_" + f).restype = C.c_char_p
lib.luma_start.argtypes = [C.c_double]; lib.luma_load.argtypes = [C.c_int, C.c_int, C.c_char_p, C.POINTER(C.c_float), C.POINTER(C.c_float), C.c_int, C.c_double]
lib.luma_start(SR); bad = 0
A, B, CUT, RES, ATT, DEC, SUS, REL, RATE, OCT, GATE, SWING, DRIVE, CHORUS, DELAY, REVERB, FENV, GLIDE, VIB, PAN, LEVEL, MUTE, ARP, CHORD, OCTAVE, ENGINE, KIT = range(27)
NAMES = "Halo Prism Drift Bitboy Wire Mist Choir Cell".split()
def cmd(s): lib.luma_cmd(s.encode())
def run(sec):
    n = int(sec * SR); o = np.zeros(n * 2, np.float32); p = o.ctypes.data_as(C.POINTER(C.c_float))
    for i in range(0, n, 192): lib.luma_render(C.cast(C.addressof(p.contents) + i * 8, C.POINTER(C.c_float)), min(192, n - i))
    return o.reshape(-1, 2)
def check(ok, what):
    global bad; print(("ok    " if ok else "FAIL  ") + what); bad += not ok
def pitch(x, f):
    x = x.mean(1); n = len(x); s = np.abs(np.fft.rfft(x * np.hanning(n), n * 4)); fr = np.fft.rfftfreq(n * 4, 1 / SR); best = []
    for h in range(1, 5):
        m = (fr > f * h * .94) & (fr < f * h * 1.06); i = np.argmax(s * m); best.append((s[i], fr[i] / h))
    return max(best)[1]
def clean(): cmd("x;t 0"); run(.3); cmd("p 1 11 0;p 1 12 0;p 1 13 0;p 1 14 0;p 1 15 0;p 1 17 0;p 1 18 0;p 1 22 0;p 1 23 0;p 1 24 0;p 1 4 0;p 1 5 .5;p 1 6 .8;p 1 7 .25;p 1 16 .5;p 1 2 .85;p 1 3 0;p 1 20 .75")
cmd("y 9 0;u 0;g 1;l 1"); loud = []
for e in range(7):
    ok = True; off = 0; q = 0; tail = 0; peaks = []
    for a, b in ((0, 0), (.3, .3), (.5, .7), (1, 1)):
        clean(); cmd(f"p 1 25 {e};p 1 0 {a};p 1 1 {b}"); run(.3); x = run(.05)
        cmd("n 1 7 20 1 1"); x = run(1.0); cmd("n 1 7 20 0 0"); r = run(1.6); ok &= np.isfinite(x).all() and np.abs(x).max() < 1; peaks.append(np.sqrt((x[4800:] ** 2).mean())); tail = max(tail, np.abs(r[-2000:]).max())
        if e not in (5,) and not (e == 1 and a > .6) and not (e == 6 and b == 1) and not (e == 3 and b == 1): off = max(off, abs(1200 * np.log2(pitch(x[9600:], 440) / 440)))
    loud.append(np.mean(peaks)); check(ok and min(peaks) > .01, f"{NAMES[e]}: sounds at every setting, no overload  (rms {', '.join('%.3f' % p for p in peaks)})"); check(tail < 2e-3, f"{NAMES[e]}: goes quiet after the key"); check(off < 14, f"{NAMES[e]}: in tune (within {off:.0f} cents)")
check(max(loud) / min(loud) < 4, f"the engines are about as loud as each other ({20*np.log10(max(loud)/min(loud)):.1f} dB apart)")
clean(); cmd("p 1 25 0;p 1 0 0;p 1 1 0;p 1 7 0;b 120"); run(.2)
def onsets(x, thr=.02):
    e = np.abs(x).max(1); e = np.convolve(e, np.ones(96) / 96, "same"); return [i for i in range(400, len(e)) if e[i] > thr and e[i - 400:i - 100].max(initial=0) < thr * .5 and e[i - 1] <= thr]
cmd("w 1 0;q 0"); [cmd(f"s 1 0 {s} 1 110 0 1 0 1 0") for s in (0, 4, 8, 12)]; cmd("p 1 5 .05;p 1 6 0;t 1"); x = run(4.0); on = np.array(onsets(x)); gaps = np.diff(on) / SR; check(len(on) in (7, 8) and np.abs(gaps - .5).max() < .003, f"steps land on the beat ({len(on)} notes, worst {1000*np.abs(gaps-.5).max() if len(on)>1 else 0:.1f} ms off)")
cmd("t 0;w 1 0"); run(.5)
for mode, name in enumerate("up down up-down random chip".split(), 1):
    clean(); cmd(f"p 1 22 {mode};p 1 23 2;p 1 8 .5;p 1 9 .3;p 1 10 .3;p 1 5 .02;p 1 6 {0 if mode<5 else .8}"); run(.1); h = json.loads(lib.luma_status())["hits"]; cmd("n 1 0 20 1 1"); x = run(1.0); h2 = json.loads(lib.luma_status())["hits"] - h; cmd("n 1 0 20 0 0"); r = run(1.2)
    check((h2 == 1 if mode == 5 else 7 <= h2 <= 9) and np.abs(r[-3000:]).max() < 2e-3, f"arp {name}: {h2} notes in a second, then stops")
clean(); cmd("p 0 25 8;p 0 20 .8;w 0 0;" + ";".join(f"d 0 0 0 {s} 2" for s in (0, 4, 8, 12)) + ";d 0 0 3 2 3;t 1"); x = run(2); cmd("t 0"); check(.2 < np.abs(x).max() < 1, "drums play"); run(1)
clean(); cmd("p 1 25 7;p 1 0 0"); r = json.loads(lib.luma_recipe(1, 6, 2)); want = [1,0,3,4,0,6,7,0,9,0,11,12,0,14,15,0]; check([s[0] + 1 for s in r["steps"]] == want, "a recipe gives the same steps as in Flipbook"); check(len(json.loads(lib.luma_recipes(20))["names"]) == 100 and json.loads(lib.luma_recipes(0))["packs"] == 21, "21 packs of 100 recipes")
cmd("w 1 0;" + ";".join(f"s 1 0 {i} 1 110 {s[1]} {s[2]} {s[3]} {int(s[0]>=0)} {max(0,s[0])}" for i, s in enumerate(r["steps"])) + ";t 1"); x = run(2); cmd("t 0"); check(.05 < np.abs(x).max() < 1, "and it plays")
t = np.arange(SR * 2) / SR; w = (np.sin(2 * np.pi * 261.6 * t) * (np.sin(2 * np.pi * 2 * t) > 0)).astype(np.float32); lib.luma_load(1, 0, b"My \"loop\"", w.ctypes.data_as(C.POINTER(C.c_float)), None, len(w), SR); c = json.loads(lib.luma_clip(1, 0)); check(c["name"] == "My loop" and len(c["cuts"]) == 16 and len(c["peaks"]) == 128, "a sample loads into Cell"); lib.luma_cut(1, 0); check(2 <= len(json.loads(lib.luma_clip(1, 0))["cuts"]) <= 12, "and cuts at its hits")
clean(); lib.luma_load(1, 1, b"m", w.ctypes.data_as(C.POINTER(C.c_float)), None, len(w), SR); cmd("p 1 25 5;p 1 0 .5"); run(.1); cmd("n 1 7 20 1 1"); check(np.abs(run(1)).max() > .02, "and into Mist"); cmd("n 1 7 20 0 0"); run(.5)
rng = np.random.default_rng(4)                                            # random use, as hard as a person could be on it
worst = 0; fin = True; cmd("t 1")
for i in range(1500):
    cmd(f"p {rng.integers(8)} {rng.integers(22)} {rng.random():.3f}"); k = rng.integers(8)
    if i % 5 == 0: cmd(f"p {k} 25 {rng.integers(9)};p {k} 22 {rng.integers(6)};p {k} 23 {rng.integers(6)};p {k} 24 {rng.integers(-3,4)}")
    cmd(f"s {k} {rng.integers(4)} {rng.integers(16)} {rng.integers(1,17)} 100 {rng.integers(-12,13)} {rng.integers(1,5)} {rng.integers(2)} {rng.integers(5)} {rng.integers(-9,20)} 2 4 6;d {k} 0 {rng.integers(8)} {rng.integers(16)} {rng.integers(4)};n {k} {rng.integers(-20,40)} {rng.integers(30)} {rng.integers(2)} 1;q {rng.integers(4)};b {rng.integers(40,240)}")
    if i % 100 == 0: lib.luma_recipe(int(k), int(rng.integers(21)), int(rng.integers(100)))
    x = run(.02); fin &= bool(np.isfinite(x).all()); worst = max(worst, np.abs(x).max())
check(fin and worst <= 1, f"1,500 random moves never break the sound (loudest {worst:.2f})"); cmd("t 0;x"); run(3); check(np.abs(run(.5)).max() < .02, "and it can still be silenced")
for li in range(8): cmd(f"p {li} 25 {[8,0,3,1,0,2,6,5][li]};p {li} 1 .9;p {li} 22 0;p {li} 23 4;p {li} 21 0;p {li} 7 .5;w {li} 0;" + ";".join(f"s {li} 0 {s} 4 110 0 1 0 2 {s%7} {s%7+3}" for s in range(0, 16, 2)))
cmd("q 0;t 1"); run(1); a = time.time(); run(8); print(f"info  a very full song uses {100*(time.time()-a)/8:.0f}% of one core on this computer"); cmd("t 0")
print(f"{bad} FAILED" if bad else "all passed"); sys.exit(bool(bad))
