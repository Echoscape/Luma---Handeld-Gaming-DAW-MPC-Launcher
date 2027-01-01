#!/usr/bin/env python3
"""Runs the launcher the way MPC does, on a computer, with stand-ins for the display, touchscreen, pads and sound card.
Build first: sh build.sh && sh build.sh --test [arm|aarch64].   usage: run.py play|safety [x86_64|aarch64|arm] [folder for pictures]
The parts and processors can run side by side. arm and aarch64 need qemu-user, and can't show that the sound keeps up."""
import json, os, shutil, struct, subprocess, sys, tempfile, time, wave
from pathlib import Path
sys.dont_write_bytecode = True
from harness import Mpc
HERE = Path(__file__).resolve().parent.parent; PART = sys.argv[1]; ARCH = sys.argv[2] if len(sys.argv) > 2 else 'x86_64'; SHOTS = Path(sys.argv[3]) if len(sys.argv) > 3 else None
T = Path(tempfile.mkdtemp(prefix='luma-launcher-')); fails = 0; slow = 1 if ARCH == 'x86_64' else 4
def check(ok, what):
    global fails; print(('ok    ' if ok else 'FAIL  ') + what, flush=True); fails += not ok
def script(p, s): p.write_text('#!/bin/sh\n' + s); p.chmod(0o755)
def wait(f, s=20):
    end = time.time() + s * slow
    while time.time() < end:
        if f(): return True
        time.sleep(.05)
    return False
m = Mpc(T, ARCH); fake = T / 'fakebin'; fake.mkdir(); calls = T / 'calls'; state = T / 'mpc'; state.write_text('active'); calls.write_text('')
script(fake / 'systemctl', f'''echo "$*" >> {calls}
case "$1" in stop) echo stopped > {state};; start) [ -f {T}/refuse ] || echo active > {state};; is-active) grep -q active {state};; esac''')
script(fake / 'reboot', f'echo reboot >> {calls}')
script(fake / 'splashctl', f'case "$1" in show-image) [ -f {T}/nosplash ] && exit 1; grep -q stopped {state} || echo "DREW OVER MPC" >> {calls}; cp "$3" {T}/now.new && mv {T}/now.new {T}/now.png;; esac'); (T / 'sock').write_text('')
app = T / 'media/CARD/Launchers/Luma 8'; shutil.copytree(HERE / 'dist/Launchers/Luma 8', app); real = HERE / f'build/luma-test-{ARCH}'
if ARCH == 'x86_64': shutil.copy(real, app / 'bin/luma-x86_64')
else: script(app / 'bin/luma-x86_64', f'exec qemu-{ARCH}-static "{real}" "$@"')
env = dict(m.env, PATH=f'{fake}:/usr/bin:/bin', AZ0X_SCRIPT_SRCDIR=str(app), LUMA_RAM=str(T / 'ram'), LUMA_SETTLE='0', LUMA_CONFIRM='8')
SH = ['busybox', 'sh'] if shutil.which('busybox') else ['sh']
def press(**e): return subprocess.Popen(SH + [str(app / 'launch.sh')], env={k: v for k, v in dict(env, **e).items() if v}, cwd=app)
def opened(**e): a = press(**e); time.sleep(.5); return a, press(**e)
def tile(): return json.loads((app / 'launcher.json').read_text())['name']
def log(): p = app / 'luma.log'; return p.read_text(errors='replace') if p.exists() else ''
def fresh(): calls.write_text(''); (app / 'luma.log').unlink(missing_ok=True); state.write_text('active');
def song(n=1): time.sleep(1.9 if slow == 1 else 4); return json.loads((app / f'songs/song{n}.json').read_text())
def shot(n):
    if SHOTS: SHOTS.mkdir(parents=True, exist_ok=True); m.shot(SHOTS / f'{n}.png')
def bg(): return state.read_text().strip() == 'active'

if PART == 'play':
    import numpy as np
    a = press(); time.sleep(.6); check(tile() == 'Saved? Tap to open' and 'stop' not in calls.read_text(), 'the first press only changes the tile'); b = press()
    check(wait(lambda: 'screen:' in log()), 'the second press opens Luma'); time.sleep(.5 * slow); shot('first-tap'); m.tap(900, 700); check(not (app / 'settings.txt').exists(), 'a tap off the circle is not taken'); m.tap(256, 280)
    check(wait(lambda: '54 channels' in log()), 'the sound card is open'); time.sleep(.5 * slow)
    m.tap(926, 46); time.sleep(3 * slow); loud = np.abs(m.pcm()[-44100:]).max(); check(loud > .1, f'PLAY makes sound ({loud:.2f})'); shot('sound-drums')
    m.tap(90 + 157 * 2, 750); m.tap(219, 46); shot('steps'); m.tap(81, 46); time.sleep(.3); shot('sound-bitboy'); m.button(81); time.sleep(1.5 * slow); n = len(m.pcm()); time.sleep(.5 * slow); quiet = np.abs(m.pcm()[n:]).max(); check(quiet < .05, f'the STOP button stops it ({quiet:.3f})')
    m.tap(90 + 157 * 4, 750); n = len(m.pcm()); m.pad(3, .5 * slow); got = np.abs(m.pcm()[n:]).max(); check(got > .03, f'a pad plays the picked lane ({got:.2f})'); led = m.lights(); time.sleep(.3); led = m.lights(); check(b'\xf0\x47\x7f\x58\x65\x00\x04' in led, 'the pads light up'); m.leds = b''; m.button(82); time.sleep(.5 * slow); led = m.lights(); check(b'\xb0\x56\x03' in led, 'the PLAY light goes on'); m.button(81)
    was = song()['lanes'][4]['p'][0]; [m.send(0xB0, 16, 127) for _ in range(10)]; s = song(); check(s['lanes'][4]['p'][0] < was - .05, f"the top Q-Link turns the top dial ({was} to {s['lanes'][4]['p'][0]})")
    m.tap(90 + 157 * 2, 750); m.tap(219, 46); m.tap(61, 120); shot('before-clear'); m.tap(706, 120); time.sleep(.3 * slow); shot('cleared'); s0 = song()['lanes'][2]['steps'][0]; m.pad(4); s1 = song()['lanes'][2]['steps'][0]; shot('pad-step'); check(bool(s1[3]) != bool(s0[3]), 'a pad sets a step on the Steps page'); m.drag(132 + 52 * 8, 215, 132 + 52 * 11, 215); s2 = song()['lanes'][2]['steps'][0]; check(all(s2[i] and max(s2[i]['d']) == 7 for i in range(8, 12)), 'a finger draws a row of notes'); m.button(9); check(not any(song()['lanes'][2]['steps'][0]), 'ERASE clears the lane'); m.button(67); check(song()['lanes'][2]['steps'][0] == s2, 'UNDO brings it back')
    # load a sample from the card into the Cell lane, and find it again after a restart
    d = T / 'media/CARD/Loops'; d.mkdir(); w = wave.open(str(d / 'My Loop.wav'), 'wb'); w.setparams((1, 2, 44100, 0, 'NONE', '')); t = np.arange(88200); w.writeframes((np.sin(t * .06) * np.exp(-(t % 11025) / 2000) * 20000).astype('<i2').tobytes()); w.close()
    m.tap(90 + 157 * 7, 750); m.tap(81, 46); m.tap(800, 466); time.sleep(.5 * slow); shot('drives'); m.tap(300, 205); time.sleep(.5 * slow); i = sorted(x.name for x in (T / 'media/CARD').iterdir()).index('Loops'); m.tap(300 + 628 * (i % 2), 205 + 76 * (i // 2)); time.sleep(.5 * slow); m.tap(300, 205); check(wait(lambda: (app / 'songs/song1-8-cell.wav').exists()), 'a sample loads from the card and is kept with the song'); time.sleep(1); shot('sample'); check(song()['lanes'][7]['smp'][0] == 'My Loop', 'the song knows its name')
    m.tap(495, 46); m.tap(160, 560); ok = wait(lambda: list((T / 'media/CARD/Luma').glob('*/8 *.wav')), 30); time.sleep(1); got = sorted(p.name for p in (T / 'media/CARD/Luma').glob('*/*.wav')); check(ok and 'Mix.wav' in got and len(got) > 5, f'Save as WAV: {got}')
    if got: w = wave.open(str(next((T / 'media/CARD/Luma').glob('*/Mix.wav')))); check(w.getnframes() == round(2 * 4 * 60 / 148 * 44100), 'the WAV is exactly two bars long')
    m.tap(480, 560); shot('starters'); m.tap(640, 260); shot('load-starter'); m.tap(800, 475); k = song(); check(k['bpm'] == 150 and k['chain'] == 3, 'a starter song opens'); m.tap(495, 46); m.tap(926, 46); time.sleep(2 * slow); loud = np.abs(m.pcm()[-44100:]).max(); check(loud > .1, f'and plays ({loud:.2f})'); m.tap(926, 46)
    m.tap(40 + 220 + 100, 368); check(wait(lambda: (app / 'songs/song2.json').exists()), 'song 2 opens'); m.tap(140, 368); time.sleep(1); m.tap(1140, 46); shot('quit'); m.tap(800, 475); check(b.wait(20 * slow) == 0 and bg(), 'Back to MPC starts MPC again'); cs = calls.read_text(); check(cs.index('stop acvs') < cs.index('start acvs') and not (T / 'ram/luma').exists(), 'nothing is left in memory'); a.wait(20); gaps = log()
    if ARCH == 'x86_64': check('sound: 0 gaps' in gaps, 'the sound had no gaps')
    fresh(); a, b = opened(); check(wait(lambda: '54 channels' in log()), 'it opens without asking for the tap again'); time.sleep(1 * slow); m.tap(90 + 157 * 7, 750); m.tap(926, 46); time.sleep(1 * slow); shot('again'); check('missing' not in log() and song()['lanes'][7]['smp'][0] == 'My Loop', 'the song and its sample are back'); b.terminate(); b.wait(20 * slow); check(bg(), 'stopped from outside: MPC comes back'); a.wait(20)
    print(gaps)
else:
    fresh(); a, b = opened(LUMA_IDLE='2'); check(b.wait(30 * slow) == 0 and bg(), 'no touches: MPC comes back by itself'); a.wait(20)
    for sig in ('TERM', 'KILL'):
        fresh(); a, b = opened(); wait(lambda: 'screen:' in log()); subprocess.run(['pkill', f'-{sig}', '-f', f'{T}/.* --run' if ARCH == 'x86_64' else f'{real} --run {app}']); b.wait(20 * slow); check(bg(), f'Luma killed ({sig}): MPC comes back'); a.wait(20)
    S = dict(LUMA_FB='', ECHOSCAPE_SPLASHCTL=str(fake / 'splashctl'), ECHOSCAPE_SPLASH_SOCK=str(T / 'sock')); (app / 'settings.txt').unlink(missing_ok=True)
    fresh(); a, b = opened(**S); check(wait(lambda: (T / 'now.png').exists()), 'no direct way to the display: it uses the start-up picture program'); m.tap(256, 280); wait(lambda: '54 channels' in log()); time.sleep(1 * slow); m.tap(1140, 46); time.sleep(.5 * slow); m.tap(800, 475); check(b.wait(20 * slow) == 0 and bg() and 'DREW OVER' not in calls.read_text(), 'touches work there too'); a.wait(20)
    fresh(); (T / 'nosplash').touch(); a, b = opened(**S); b.wait(20 * slow); check('stop' in calls.read_text() and bg(), "picture can't be shown: MPC comes back"); (T / 'nosplash').unlink(); a.wait(20)
    fresh(); a, b = opened(ECHOSCAPE_TOUCH_DEV=str(T / 'none')); b.wait(20 * slow); check('stop' not in calls.read_text(), 'no touchscreen: MPC is not closed at all'); a.wait(20)
    fresh(); (T / 'refuse').touch(); (app / 'settings.txt').unlink(missing_ok=True); a, b = opened(LUMA_IDLE='1'); b.wait(40 * slow); check('reboot' in calls.read_text(), 'MPC will not start: the unit restarts'); a.wait(20)
if fails: print(log())
shutil.rmtree(T); print(f'{fails} failed'); sys.exit(bool(fails))
