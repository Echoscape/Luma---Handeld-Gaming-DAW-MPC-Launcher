// Luma 8's starter sounds, drum grooves and demo song.   SPDX-License-Identifier: MIT   Copyright (c) 2026 ECHOSCAPE
'use strict';
const P = { a: 0, b: 1, cut: 2, res: 3, att: 4, dec: 5, sus: 6, rel: 7, rate: 8, oct: 9, gate: 10, swing: 11, drive: 12, chorus: 13, delay: 14, reverb: 15, fenv: 16, glide: 17, vib: 18, pan: 19, level: 20, mute: 21, arp: 22, chord: 23, octave: 24, engine: 25, kit: 26 };
const BASE = [0, 0, .8, .1, 0, .4, .7, .3, .5, .3, .6, 0, 0, 0, 0, .25, .5, 0, 0, .5, .75, 0, 0, 0, 0, 0, 0];
const ENGINES = [
  ['Halo', 'Detune', 'Stack', 'Stacked analog saws'], ['Prism', 'Ratio', 'Index', 'Six-operator FM'], ['Drift', 'Position', 'Warp', 'Morphing wavetables'], ['Bitboy', 'Pulse', 'Bits', 'Console chip'],
  ['Wire', 'Tension', 'Body', 'Modeled string'], ['Mist', 'Size', 'Spray', 'Grains from a sample'], ['Choir', 'Vowel', 'Breath', 'Sung vowels'], ['Cell', 'Start', 'Fade', 'Sampler with Chop'], ['Drums', 'Tune', 'Length', 'Eight drum sounds']];
// arp: 1 up 2 down 3 up-down 4 random 5 chip.  chord: 0 one note 1 fifth 2 triad 3 seventh 4 ninth 5 sus
const SOUNDS = [
  [['Wide Saws', { a: .55, b: 1, cut: .72, chord: 2, sus: .8, rel: .35, chorus: .35, reverb: .45, fenv: .6, dec: .45 }],
   ['Sub Heart', { a: .1, b: 0, cut: .34, res: .15, octave: -2, dec: .4, sus: .85, rel: .12, drive: .25, reverb: 0, fenv: .62, glide: .2 }],
   ['Sugar Stab', { a: .6, b: .9, cut: .6, res: .2, chord: 3, dec: .3, sus: .1, rel: .25, drive: .2, delay: .35, reverb: .35, fenv: .8 }],
   ['Comet Arp', { a: .35, b: .5, cut: .5, res: .3, arp: 1, chord: 3, rate: .5, oct: .4, gate: .45, dec: .25, sus: .2, delay: .55, reverb: .4, fenv: .72 }],
   ['Hyper Lead', { a: .45, b: .8, cut: .88, drive: .55, glide: .3, vib: .25, sus: .9, rel: .2, delay: .4, reverb: .35, octave: 1 }],
   ['Mall Pad', { a: .5, b: .7, cut: .42, att: .6, rel: .7, sus: .9, chord: 4, chorus: .7, reverb: .75, fenv: .45, octave: -1 }],
   ['Acid Ribbon', { a: 0, b: 0, cut: .3, res: .85, dec: .28, sus: .1, rel: .1, glide: .35, drive: .5, delay: .3, fenv: .85, octave: -1, arp: 3, oct: .3, rate: .5 }],
   ['Reese', { a: .75, b: .35, cut: .38, res: .2, octave: -2, sus: 1, rel: .15, drive: .4, chorus: .3, reverb: .05, glide: .2 }]],
  [['Glass Bell', { a: .72, b: .45, cut: .95, dec: .55, sus: 0, rel: .6, delay: .4, reverb: .6, octave: 1 }],
   ['Soft Keys', { a: .1, b: .3, cut: .8, dec: .6, sus: .25, rel: .35, chorus: .5, chord: 3, reverb: .35 }],
   ['Idol Pluck', { a: .3, b: .5, cut: .9, dec: .25, sus: 0, rel: .25, delay: .45, reverb: .4, octave: 1 }],
   ['Crystal Run', { a: .55, b: .4, cut: .95, dec: .25, sus: 0, arp: 3, chord: 4, rate: .5, oct: .5, gate: .4, delay: .5, reverb: .5, octave: 1 }],
   ['FM Bass', { a: .1, b: .62, cut: .6, dec: .35, sus: .5, rel: .1, octave: -2, drive: .3, reverb: 0 }],
   ['Metal Petal', { a: .9, b: .7, cut: .9, dec: .4, sus: 0, rel: .5, reverb: .7, delay: .3 }],
   ['Night Organ', { a: .02, b: .2, cut: .75, sus: 1, rel: .15, chord: 4, chorus: .6, vib: .15, reverb: .4 }],
   ['Laser Kiss', { a: .8, b: .95, cut: .9, dec: .12, sus: 0, rel: .1, drive: .35, delay: .5, octave: 1, glide: .3 }]],
  [['Pool Pad', { a: .5, b: .2, cut: .5, att: .5, rel: .7, sus: .9, chord: 3, chorus: .6, reverb: .75, octave: -1 }],
   ['Melt Lead', { a: .55, b: .45, cut: .75, glide: .4, vib: .3, sus: .85, chorus: .4, delay: .45, reverb: .4 }],
   ['Vapor Keys', { a: .25, b: .3, cut: .6, dec: .5, sus: .35, rel: .4, chord: 4, chorus: .8, reverb: .6, vib: .2 }],
   ['Glitch Choir', { a: .65, b: .6, cut: .7, arp: 4, chord: 3, rate: .84, oct: .5, gate: .35, delay: .45, reverb: .5, dec: .2, sus: .3 }],
   ['Growl', { a: .6, b: .9, cut: .45, res: .35, octave: -2, drive: .6, sus: .9, rel: .1, reverb: .05, fenv: .68, glide: .2 }],
   ['Neon Pluck', { a: .78, b: .2, cut: .55, dec: .22, sus: 0, rel: .2, fenv: .8, delay: .5, reverb: .4, octave: 1 }],
   ['Sunken Bells', { a: .72, b: .1, cut: .62, dec: .7, sus: 0, rel: .7, chorus: .6, reverb: .8, delay: .35 }],
   ['Zap Arp', { a: .4, b: .7, cut: .6, res: .4, arp: 2, chord: 2, rate: .84, oct: .6, gate: .3, dec: .15, sus: 0, drive: .3, delay: .4, fenv: .7 }]],
  [['Star Arp', { a: .5, b: .1, arp: 5, chord: 3, rate: .45, oct: .3, sus: .6, dec: .35, rel: .15, delay: .45, reverb: .3, octave: 1 }],
   ['Level One', { a: .7, b: 0, cut: .95, dec: .25, sus: .3, rel: .05, arp: 1, chord: 2, rate: .5, oct: .4, gate: .5, delay: .25, octave: 1 }],
   ['Triangle Bass', { a: 0, b: 0, cut: .9, octave: -2, sus: .9, rel: .05, reverb: 0, drive: .1 }],
   ['Coin Lead', { a: .3, b: .05, cut: 1, vib: .35, sus: .7, rel: .08, delay: .35, reverb: .2, octave: 1 }],
   ['Boss Fight', { a: .9, b: .4, cut: .9, arp: 5, chord: 2, rate: .9, oct: .5, sus: .8, drive: .35, delay: .2 }],
   ['Pocket Pad', { a: .5, b: .15, cut: .55, att: .35, rel: .5, sus: .8, arp: 5, chord: 4, rate: .15, chorus: .6, reverb: .55 }],
   ['Crushed Toy', { a: .3, b: .85, cut: .75, dec: .35, sus: .3, rel: .15, delay: .3, reverb: .25, octave: 1 }],
   ['Power Up', { a: .75, b: .1, cut: .95, arp: 1, chord: 4, rate: .9, oct: .9, gate: .5, dec: .2, sus: .2, delay: .5, reverb: .3 }]],
  [['Koto Petal', { a: .35, b: .4, cut: .85, dec: .5, sus: 0, rel: .4, delay: .3, reverb: .45 }],
   ['Nylon Drift', { a: .6, b: .6, cut: .6, dec: .6, sus: 0, rel: .45, chorus: .25, reverb: .35 }],
   ['Bowed Glass', { a: .2, b: .7, cut: .7, att: .35, dec: .8, sus: .9, rel: .5, reverb: .7, vib: .2 }],
   ['Harp Run', { a: .4, b: .3, cut: .9, dec: .55, sus: 0, rel: .5, arp: 3, chord: 4, rate: .67, oct: .7, gate: .6, delay: .35, reverb: .55 }],
   ['Rubber Bass', { a: .75, b: .8, cut: .5, dec: .4, sus: 0, rel: .15, octave: -2, drive: .35, reverb: 0 }],
   ['Broken Guitar', { a: .15, b: .9, cut: .8, dec: .6, sus: .1, chord: 1, drive: .75, delay: .3, reverb: .3, octave: -1 }],
   ['Sitar Star', { a: 0, b: .5, cut: .95, res: .35, dec: .6, sus: .1, rel: .4, glide: .2, delay: .4, reverb: .4 }],
   ['Music Box', { a: .25, b: .1, cut: .95, dec: .35, sus: 0, rel: .5, octave: 2, delay: .35, reverb: .65 }]],
  [['Cloud Choir', { a: .6, b: .4, cut: .8, att: .4, rel: .7, sus: .9, chord: 2, reverb: .75, chorus: .3 }],
   ['Snowfall', { a: .15, b: .9, cut: .85, att: .25, rel: .6, sus: .8, delay: .5, reverb: .7, octave: 1 }],
   ['Slush Loop', { a: .85, b: .2, cut: .5, att: .3, rel: .6, sus: 1, chorus: .8, reverb: .6, octave: -1, vib: .3 }],
   ['Grain Pluck', { a: .2, b: .3, cut: .75, dec: .25, sus: 0, rel: .25, delay: .5, reverb: .4 }],
   ['Shimmer Arp', { a: .3, b: .6, cut: .85, dec: .3, sus: .2, arp: 1, chord: 4, rate: .5, oct: .6, gate: .6, delay: .45, reverb: .65 }],
   ['Ghost Organ', { a: .75, b: .1, cut: .6, sus: 1, rel: .4, chord: 4, chorus: .5, reverb: .5, octave: -1 }],
   ['Dust', { a: .02, b: 1, cut: .65, sus: .7, rel: .4, drive: .4, reverb: .5 }],
   ['Halo Swell', { a: .5, b: .7, cut: .7, att: .75, rel: .85, sus: 1, chord: 3, reverb: .9, delay: .3 }]],
  [['Ah Ooh', { a: .05, b: .12, cut: .85, att: .25, rel: .45, sus: .9, chord: 2, chorus: .35, reverb: .6, octave: 0 }],
   ['Idol Stack', { a: .3, b: .08, cut: .95, att: .1, rel: .25, sus: .9, chord: 3, delay: .3, reverb: .45, octave: 1 }],
   ['Robot Hook', { a: .55, b: 0, cut: .9, glide: 0, sus: .9, rel: .05, drive: .3, arp: 5, chord: 2, rate: .1, delay: .3, reverb: .25 }],
   ['Whisper Pad', { a: .2, b: .75, cut: .75, att: .5, rel: .7, sus: .9, chord: 4, reverb: .8 }],
   ['Ooh Bass', { a: .95, b: 0, cut: .5, octave: -1, sus: .9, rel: .15, drive: .25, reverb: .1, glide: .2 }],
   ['Vowel Run', { a: .4, b: .05, cut: .9, arp: 3, chord: 3, rate: .5, oct: .4, gate: .5, dec: .3, sus: .4, delay: .45, reverb: .4 }],
   ['Lullaby', { a: .85, b: .2, cut: .7, att: .15, rel: .4, sus: .8, vib: .25, delay: .35, reverb: .55, octave: 1 }],
   ['Angel Stab', { a: .1, b: .05, cut: .9, dec: .3, sus: 0, rel: .35, chord: 4, delay: .5, reverb: .6 }]],
  [['Vox Chop', { a: 0, cut: 1, delay: .3, reverb: .25, rel: .1, fenv: .5 }], ['Dusty Chop', { a: 0, cut: .62, drive: .45, reverb: .12, fenv: .5 }], ['Wet Chop', { a: 0, cut: .8, chorus: .5, delay: .55, reverb: .6, fenv: .5 }], ['Blown Chop', { a: 0, cut: .9, drive: .85, delay: .2, reverb: .15, fenv: .5 }]],
  [['Stock Kit', { a: .5, b: 1, cut: 1, kit: 0, reverb: .1 }], ['808 Kit', { a: .5, b: 1, cut: 1, kit: 1, reverb: .1 }], ['Tight Kit', { a: .5, b: 1, cut: 1, kit: 2, reverb: .05 }], ['Bubble Kit', { a: .5, b: 1, cut: 1, kit: 3, reverb: .15 }], ['Blown 808', { a: .45, b: 1, cut: 1, kit: 1, drive: .7 }], ['Lo-fi Kit', { a: .4, b: .9, cut: .68, kit: 0, drive: .35, reverb: .15 }], ['Arcade Kit', { a: .62, b: .8, cut: 1, kit: 3, drive: .4, delay: .2 }], ['Slush Kit', { a: .3, b: 1, cut: .72, kit: 2, chorus: .3, reverb: .6 }]]];
const DRUMS = ['Kick', 'Snare', 'Clap', 'Hat', 'Open hat', 'Rim', 'Tom', 'Perc'];
const GROOVES = [['Hyperpop', 'X..x..x...x..x..', '....X.......X...', '....X.......X..r', 'xxxxxxxxxxxxxxrr', '..x...x...x...x.', '', '', 'x..x..x..x..x..x'], ['PlugnB', 'X.....x...x..x..', '', '....X.......X...', 'x.xrx.x.x.x.x.r.', '......x.........', '', '', '...x......x.....'],
  ['R&B', 'X......x..x.....', '', '....X.......X..x', 'x.x.x.x.x.x.x.x.', '', '.......x..x.....', '', ''], ['Slush', 'X.........x.....', '....X.......X...', '', 'x...x...x...x...', '..........x.....', '', '............x.x.', ''],
  ['Jersey', 'X...X...X..x..x.', '', '....x.......x...', '..x...x...x...x.', '', '', '', '...x..x....x..x.'], ['Trap', 'X......x..x.....', '', '........X.......', 'x.x.xrx.x.x.xxr.', '', '', '', ''],
  ['House', 'X...X...X...X...', '', '....X.......X...', 'x.x.x.x.x.x.x.x.', '..X...X...X...X.', '', '', ''], ['Boom bap', 'X.....x...x.....', '....X.......X...', '', 'x.x.x.x.x.x.x.x.', '', '', '', '']];
const beatOf = (g) => GROOVES[g].slice(1).map((r) => Array.from({ length: 16 }, (_, i) => '.xXr'.indexOf(r[i] || '.')));
const blankBeat = () => Array.from({ length: 8 }, () => Array(16).fill(0)), blankSteps = () => Array(16).fill(0);
function soundParams(e, i) { const p = BASE.slice(); for (const [k, v] of Object.entries(SOUNDS[e][i][1])) p[P[k]] = v; p[P.engine] = e; return p; }
function newLane(e, i) { return { e, i, p: soundParams(e, i), steps: [0, 0, 0, 0].map(blankSteps), beat: [0, 0, 0, 0].map(blankBeat), smp: [null, null], rec: null, cut: 16 }; }
function blankSong() { return { v: 1, bpm: 148, root: 9, scale: 0, pump: .35, chain: 0, pat: 0, lanes: [newLane(8, 0), newLane(0, 1), newLane(3, 0), newLane(1, 0), newLane(0, 0), newLane(2, 0), newLane(6, 0), newLane(7, 0)] }; }
function demoSong() {
  const s = blankSong(), L = s.lanes, n = (d, l = 1, v = 100) => ({ d: [].concat(d), l, v, p: 0, r: 1, b: 0 }), put = (li, pt, o) => { for (const k in o) L[li].steps[pt][k] = o[k]; }, lv = [.8, .7, .56, .6, .5, .5, .5, .62];
  L[0] = newLane(8, 3); lv.forEach((v, i) => { L[i].p[P.level] = v; }); [.5, .5, .36, .66, .5, .5, .5, .58].forEach((v, i) => { L[i].p[P.pan] = v; });
  L[0].beat[0] = beatOf(0); L[0].beat[1] = beatOf(1); const ch = [0, 5, 2, 6];
  ch.forEach((d, i) => { const r = d > 3 ? d - 7 : d;
    put(1, 0, { [i * 4]: n(d, 2, 120), [i * 4 + 3]: n(d, 1, 100) }); put(1, 1, { [i * 4]: n(d, 4, 115) }); put(2, 0, { [i * 4]: n(r, 4) }); put(2, 1, { [i * 4]: n(r, 4, 80) });
    put(4, 0, { [i * 4]: n(r, 3, 105) }); put(5, 1, { [i * 4]: n(r, 4, 100) }); put(6, 1, { [i * 4]: n(r, 4, 90) }); });
  put(3, 0, { 0: n(7), 3: n(9), 6: n(11), 8: n(9), 11: n(8), 14: n(6) }); put(3, 1, { 2: n(11), 6: n(9), 10: n(7), 14: n(8) }); s.chain = 3; L[7].rec = [6, 2]; return s;
}
