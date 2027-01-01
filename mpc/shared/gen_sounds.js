// Turns web/sounds.js into sounds_gen.h, so the MPC versions have exactly the handheld's sounds, grooves and demo song.
// usage: node gen_sounds.js > sounds_gen.h          SPDX-License-Identifier: MIT, Copyright (c) 2026 ECHOSCAPE
const fs = require('fs'), path = require('path');
const src = fs.readFileSync(path.join(__dirname, '../../web/sounds.js'), 'utf8').replace("'use strict';", '');
const M = new Function(src + '; return { ENGINES, SOUNDS, GROOVES, DRUMS, soundParams, beatOf, demoSong };')();
const s = (t) => JSON.stringify(t), num = (v) => Number.isInteger(v) ? String(v) + '.f' : String(v).replace(/^0/, '') + 'f';
const out = ['// Made by gen_sounds.js from web/sounds.js. Do not edit.', '#pragma once', 'namespace luma { namespace data {',
  'struct EngineInfo { const char *name, *a, *b, *what; int sounds; };',
  `static const EngineInfo kEngineInfo[9] = {${M.ENGINES.map((e, i) => `{${e.map(s).join(', ')}, ${M.SOUNDS[i].length}}`).join(', ')}};`,
  'struct Sound { const char* name; float p[27]; };',
  'static const Sound kSounds[9][8] = {\n' + M.SOUNDS.map((g, e) => '  {' + g.map((x, i) => `{${s(x[0])}, {${M.soundParams(e, i).map(num).join(',')}}}`).join(',\n   ') + '}').join(',\n') + '};',
  'struct Groove { const char* name; unsigned char v[8][16]; };',
  'static const Groove kGrooves[8] = {\n' + M.GROOVES.map((g, i) => `  {${s(g[0])}, {${M.beatOf(i).map((r) => `{${r.join(',')}}`).join(',')}}}`).join(',\n') + '};',
  `static const char* const kDrumNames[8] = {${M.DRUMS.map(s).join(', ')}};`,
  `static const char kDemo[] = R"J(${JSON.stringify(M.demoSong()).match(/.{1,8000}/g).join(')J" R"J(')})J";`, '} }'];
console.log(out.join('\n'));
