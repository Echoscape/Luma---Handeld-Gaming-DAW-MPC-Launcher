#!/usr/bin/env python3
"""Runs Luma for MPC Sample on a computer, with stand-ins for the screen, the control surface, the sound card and systemd.
Build first: sh build.sh && sh build.sh --test [aarch64].       usage: run.py play|files|card [x86_64|aarch64] [folder for pictures]
The parts can run side by side. aarch64 needs qemu-user and can't show that the sound keeps up."""
import json, os, shutil, signal, subprocess, sys, tempfile, time, wave
from pathlib import Path
sys.dont_write_bytecode = True
import numpy as np
from harness import Sample
HERE = Path(__file__).resolve().parent.parent; PART = sys.argv[1]; ARCH = sys.argv[2] if len(sys.argv) > 2 else 'x86_64'; SHOTS = Path(sys.argv[3]) if len(sys.argv) > 3 else None
T = Path(tempfile.mkdtemp(prefix='luma-sample-')); fails = 0; slow = 1 if ARCH == 'x86_64' else 3; real = HERE / f'build/luma-test-{ARCH}'; RUN = [str(real)] if ARCH == 'x86_64' else ['qemu-aarch64-static', str(real)]
def check(ok, what):
    global fails; print(('ok    ' if ok else 'FAIL  ') + what, flush=True); fails += not ok
def wait(f, s=15):
    end = time.time() + s * slow
    while time.time() < end:
        if f(): return True
        time.sleep(.05)
    return False
card = T / 'media' / 'MY CARD'; card.mkdir(parents=True); m = Sample(T / 'mpc'); m.env['LUMA_LOOSE'] = '' if ARCH == 'x86_64' else '1'
if ARCH == 'x86_64': del m.env['LUMA_LOOSE']
errf = T / 'err'
def start(): p = subprocess.Popen(RUN + ['--run', str(card)], env=m.env, stderr=open(errf, 'a')); wait(lambda: m.asked and 58 in m.leds and (T / 'mpc/pcm').exists()); time.sleep(.6 * slow); return p
def song(n=1): time.sleep(1.8 * slow); return json.loads((card / f'Luma/Songs/song{n}.json').read_text())
def loud(s=.5): n = len(m.pcm()); time.sleep(s * slow); return float(np.abs(m.pcm()[n:]).max())
def shot(n):
    if SHOTS: SHOTS.mkdir(parents=True, exist_ok=True); m.shot(SHOTS / f'{n}.png')
def bank(): return [i for i in range(8) if m.leds.get(57 + i) == 127]

if PART == 'play':
    p = start(); check(m.asked, 'it asks the panel where the knobs are'); shot('sound-drums'); check(loud() < .001, 'silent until something is played'); m.press('PLAY'); v = loud(2); check(v > .05, f'PLAY makes sound ({v:.2f})'); check(m.leds.get(82) == 2, 'the PLAY light is on')
    a = loud(2); m.knob(19, 20); b = loud(2); check(b < a / 4, f'the main volume knob works ({a:.3f} to {b:.3f})'); m.knob(19, 90)
    m.press('BANK'); m.press('BANK'); time.sleep(.2 * slow); check(bank() == [2], 'PAD BANK goes to the next lane, and its light follows'); shot('sound-star-arp'); m.down('BANK'); time.sleep(.1); m.pad(6); m.up('BANK'); time.sleep(.2 * slow); check(bank() == [5], 'PAD BANK held with a pad picks that lane')
    m.press('STOP'); time.sleep(1.5 * slow); m.shift('BANK'); time.sleep(.1 * slow); check(bank() == [4], 'SHIFT and PAD BANK goes back'); time.sleep(1.5 * slow); m.send(0x99, 42, 110); v = loud(.4); m.send(0x89, 42, 0); check(v > .01, f'a pad plays the lane ({v:.3f})')
    os.write(m.keys, bytes([0x90, 60, 100])); v = loud(.4); os.write(m.keys, bytes([0x80, 60, 0])); check(v > .01, f'a MIDI keyboard plays it ({v:.3f})')
    was = song()['lanes'][4]['p'][0]; m.knob(16, 80); mid = song()['lanes'][4]['p'][0]; m.knob(16, 127); top = song()['lanes'][4]['p'][0]; m.knob(16, 0); low = song()['lanes'][4]['p'][0]; check(was < mid < 1 and mid - was < .3 and top == 1 and low == 0, f'K1 moves its value without a jump and reaches both ends ({was} {mid} {top} {low})')
    m.knob(20, 127); check(song()['lanes'][4]['p'][20] == 1, 'the fader is the lane level')
    s0 = song(); m.send(0xB0, 17, 60); m.send(0x90, 0, 127); m.send(0x80, 0, 0); m.send(0x90, 43, 127); time.sleep(.2); m.send(0x90, 82, 127); m.send(0x80, 82, 0); m.send(0x90, 81, 64); time.sleep(.2 * slow); check(m.leds.get(6) == 2 and m.leds.get(82) == 1 or m.leds.get(82) == 2 and m.leds.get(6) == 2, 'made-up presses after a knob do not change the page'); m.send(0x80, 43, 0); time.sleep(.2); m.press('STOP'); m.press('SAMPLE')
    m.press('SEQ'); was = song()['lanes'][4]['steps']; m.press('B3'); full = song()['lanes'][4]['steps']; P = next((i for i in range(4) if full[i] != was[i]), 0); check(any(full[P]), 'New idea writes a tune'); m.press('ERASE'); check(not any(song()['lanes'][4]['steps'][P]), 'ERASE empties the lane'); m.shift('MINUS'); check(song()['lanes'][4]['steps'] == full, 'SHIFT and - brings it back'); m.press('ERASE')
    m.wheel(3); m.pad(5); x = song()['lanes'][4]['steps'][P]; check(x[4] and x[4]['d'] == [3], f'Steps: the wheel picks the note, a pad sets it ({x[4]})'); m.send(0x99, 40, 100); m.at[17] = 0; m.knob(17, 90); m.wheel(-1); m.send(0x89, 40, 0); x = song()['lanes'][4]['steps'][P][4]; check(x and x['l'] > 4 and x['d'] == [2], f'holding the step changes it ({x})')
    shot('steps'); m.pad(5); check(not song()['lanes'][4]['steps'][P][4], 'a tap takes it out'); m.pad(5)
    m.press('MUTE'); m.pad(2); m.pad(12); s = song(); time.sleep(.2); check(s['lanes'][1]['p'][21] == 1, 'Mix: pads 1 to 8 mute'); shot('mix'); m.pad(12); m.shift('MUTE'); check(song()['lanes'][1]['p'][21] == 0, 'SHIFT and MUTE: everything plays')
    m.press('LOOP'); m.wheel(-8); m.pad(3); s = song(); check(s['bpm'] == 140 and s['chain'] >> 2 & 1, 'Song: the wheel is the tempo, pads 1 to 4 pick the patterns'); shot('song'); m.pad(3)
    for _ in range(4): m.press('TAP', wait=.45)
    b = song()['bpm']; check(110 < b < 130, f'TAP TEMPO ({b})'); m.press('SAMPLE'); arp = song()['lanes'][4]['p'][22]; m.press('REPEAT'); a2 = song()['lanes'][4]['p'][22]; check((arp > 0) != (a2 > 0), 'NOTE REPEAT switches the arp'); m.press('LEVELS'); m.press('KNOBFX'); shot('effects')
    m.press('B3'); m.wheel(2); shot('sounds'); m.press('B3'); m.press('ERASE'); m.press('REC'); time.sleep(.5 * slow); m.pad(1, .1); m.pad(4, .1); time.sleep(1 * slow); m.press('STOP'); s = song()['lanes'][4]; n = sum(bool(x) for pt in s['steps'] for x in pt); check(n >= 1, f'recording keeps what the pads played ({n} steps)')
    m.press('CHOP'); time.sleep(.3); shot('recipes'); m.wheel(3); time.sleep(.3 * slow); check(song()['lanes'][7]['rec'][1] >= 3, 'CHOP opens the recipes and the wheel plays them'); m.press('B3'); shot('cell'); check('bad' not in m.leds, 'every light message is well formed'); m.press('PLAY'); time.sleep(8); m.press('STOP')
    p.send_signal(signal.SIGUSR1); time.sleep(.6 * slow); shot('power'); p.send_signal(signal.SIGUSR1); check(p.wait(20 * slow) == 42, 'POWER twice: saves and asks to be switched off'); time.sleep(.2); check(not any(m.leds.get(i) for i in range(128)) and not any(any(c) for c in m.pads.values()), 'all lights are off at the end')
    e = errf.read_text(); print([l for l in e.split('\n') if l.startswith('sound:')][-1]); check(ARCH != 'x86_64' or 'sound: 0 gaps' in e, 'the sound had no gaps')
elif PART == 'files':
    d = card / 'Loops'; d.mkdir(); w = wave.open(str(d / 'My Loop.wav'), 'wb'); w.setparams((1, 2, 44100, 0, 'NONE', '')); t = np.arange(88200); w.writeframes((np.sin(t * .06) * np.exp(-(t % 11025) / 2000) * 20000).astype('<i2').tobytes()); w.close(); (card / 'Loops/notes.txt').write_text('x')
    p = start(); m.shift('BANK'); time.sleep(.2 * slow); check(bank() == [7], 'lane 8 plays chops'); m.press('SELECT'); time.sleep(.5 * slow); shot('files'); m.press('PUSH'); time.sleep(.5 * slow); shot('files-loops'); m.press('PUSH'); check(wait(lambda: (card / 'Luma/Songs/song1-8-cell.wav').exists()), 'a sample loads from the card and is kept with the song'); time.sleep(1); shot('sample'); check(song()['lanes'][7]['smp'][0] == 'My Loop', 'the song knows its name')
    m.shift('SELECT'); ok = wait(lambda: list((card / 'Luma').glob('*/8 *.wav')), 30); time.sleep(1.5 * slow); got = sorted(x.name for x in (card / 'Luma').glob('Song 1*/*.wav')); check(ok and 'Mix.wav' in got and len(got) > 5, f'Save as WAV: {got}'); w = wave.open(str(next((card / 'Luma').glob('*/Mix.wav')))); check(w.getnframes() == round(2 * 4 * 60 / 148 * 44100), 'the WAV is exactly two bars long')
    m.press('LOOP'); m.pad(10); check(wait(lambda: (card / 'Luma/Songs/song2.json').exists()), 'pad 10 opens song 2'); m.press('B2'); m.wheel(1); shot('starters'); m.press('PUSH'); time.sleep(.2 * slow); shot('ask'); m.wheel(1); m.press('PUSH'); s = song(2); check(s['bpm'] == 150 and s['chain'] == 3, 'a starter song opens, after asking'); m.press('PLAY'); v = loud(2); check(v > .05, f'and plays ({v:.2f})'); m.press('STOP')
    m.pad(9); time.sleep(1 * slow); m.press('SAMPLE'); shot('song1-again'); m.down('SHIFT'); m.down('STOP'); check(p.wait(20 * slow) == 0, 'SHIFT and STOP held: leaves Luma'); m.up('STOP'); m.up('SHIFT'); check('missing' not in errf.read_text(), 'nothing is missing')
    (card / 'Luma/Songs/song1.json').write_text('{broken'); m.asked = False; p = start(); time.sleep(.5); check((card / 'Luma/Songs/song1.json.damaged').exists() and p.poll() is None, 'a damaged song is kept aside and Luma still opens'); p.terminate(); check(p.wait(20 * slow) == 0, 'stopped from outside: ends well')
    others = sorted(str(x.relative_to(card)) for x in card.iterdir()); check(others == ['Loops', 'Luma'], f'it only adds the folder Luma to the card ({others})')
else:                                                                     # the scripts on the card, with a pretend systemd
    for f in (HERE / 'dist/card').iterdir(): (shutil.copytree if f.is_dir() else shutil.copy)(f, card / f.name)
    fake = T / 'bin'; fake.mkdir(); calls = T / 'calls'; state = T / 'state'; mounts = T / 'mounts'; mounts.write_text(f'/dev/root / ext4 ro 0 0\n/dev/mmcblk1p1 {str(card).replace(" ", chr(92) + "040")} vfat rw,noexec 0 0\n')
    def script(n, s): (fake / n).write_text('#!/bin/sh\n' + s); (fake / n).chmod(0o755)
    script('systemctl', f'echo "systemctl $*" >> "{calls}"; a=$1; for x; do u=$x; done; case "$a" in is-active) case "$u" in ac50*) grep -q ^active "{state}";; *) exit 3;; esac;; stop) [ -f "{T}/stuck" ] || echo inactive > "{state}";; start) echo active > "{state}";; esac')
    script('systemd-run', f'echo "systemd-run $*" >> "{calls}"; post=; while :; do case "$1" in --property=ExecStopPost=*) [ -f "{T}/old" ] && exit 1; post=${{1#--property=ExecStopPost=}}; shift;; --*) shift;; *) break;; esac; done; ( "$@"; $post ) > /dev/null 2>&1 &')
    prog = card / 'autorun/luma'
    def luma(body): prog.write_text(f'#!/bin/sh\necho "luma $*" >> "{calls}"\ngrep -q ^active "{state}" && echo "DREW OVER AKAI" >> "{calls}"\n{body}\n')
    def go(top=True, st='active'): calls.write_text(''); state.write_text(st + '\n'); (card / 'autorun/luma.log').unlink(missing_ok=True); subprocess.run(['dash', str(card / ('autorun.sh' if top else 'autorun/autorun.sh'))], env=dict(PATH=f'{fake}:/usr/bin:/bin', LUMA_RAM=str(T / 'ram'), LUMA_MOUNTS=str(mounts)), timeout=30)
    def text(): return calls.read_text()
    def back(): return wait(lambda: 'start --no-block ac50' in text() and state.read_text().startswith('active'), 8)
    luma('sleep .5; exit 0'); go(); ok = back(); c = text(); check(ok and c.index('stop ac50') < c.index('luma --run') < c.index('start --no-block ac50') and 'DREW' not in c, "Akai's software stops, Luma runs, Akai's software comes back"); check(f'luma --run {card}\n' in c, 'Luma gets the top of the card, also with a space in its name'); time.sleep(.3); check(not (T / 'ram/luma').exists(), 'nothing big is left in memory')
    luma('exit 42'); go(); time.sleep(1); check('poweroff' in text() and 'start --no-block' not in text(), 'POWER: the unit switches off and nothing is started')
    luma('kill -9 $$'); go(); check(back(), "Luma crashes: Akai's software comes back")
    luma('sleep 30'); go(); wait(lambda: 'luma --run' in text()); subprocess.run(['pkill', '-9', '-n', '-f', f'{T}/ram/run.sh']); check(back(), "even when the script itself is killed: Akai's software comes back"); subprocess.run(['pkill', '-f', f'{T}/ram/luma'])
    (T / 'old').touch(); luma('exit 0'); go(); check(back(), 'also with a systemd that refuses the safety line'); (T / 'old').unlink()
    luma('sleep .3'); go(top=False, st='inactive'); check('systemd-run' not in text() and 'luma --run' in text() and back(), 'SampleBoot: it runs at once'); (T / 'stuck').touch(); go(); time.sleep(1); check('luma --run' not in text(), "Akai's software will not stop: Luma stays away"); (T / 'stuck').unlink()
    print((card / 'autorun/luma.log').read_text())
if fails and errf.exists(): print(errf.read_text()[-3000:])
m.on = False; shutil.rmtree(T, ignore_errors=True); print(f'{PART} {ARCH}: {fails} failed'); os._exit(bool(fails))
