// Luma 8's screens and controls. The sound is made by engine/luma.h; this file only tells it what to do.
// SPDX-License-Identifier: MIT   Copyright (c) 2026 ECHOSCAPE
'use strict';
const N = window.LumaNative, $ = (s, r = document) => r.querySelector(s), app = $('#app');
const NOTES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'], SCALES = [['Minor', [0, 2, 3, 5, 7, 8, 10]], ['Major', [0, 2, 4, 5, 7, 9, 11]], ['Dorian', [0, 2, 3, 5, 7, 9, 10]], ['Phrygian', [0, 1, 3, 5, 7, 8, 10]], ['Lydian', [0, 2, 4, 6, 7, 9, 11]], ['Harm min', [0, 2, 3, 5, 7, 8, 11]], ['Min penta', [0, 3, 5, 7, 10]], ['Maj penta', [0, 2, 4, 7, 9]]];
const ARPS = ['Off', 'Up', 'Down', 'Up-Dn', 'Random', 'Chip'], CHORDS = ['1 note', '5th', 'Triad', '7th', '9th', 'Sus'], RATES = ['1/4', '1/8', '1/8T', '1/16', '1/16T', '1/32', '1/64'], PAGES = ['Sound', 'Steps', 'Mix', 'Song'];
const GROUPS = [['Tone', ['a', 'b', 'cut', 'res']], ['Envelope', ['att', 'dec', 'sus', 'rel']], ['Arp', ['rate', 'oct', 'gate', 'swing']], ['Effects', ['drive', 'chorus', 'delay', 'reverb']], ['Motion', ['fenv', 'glide', 'vib', 'pan']]];
const GROUPS2 = [['Tone', ['a', 'b', 'cut', 'res']], ['Effects', ['drive', 'chorus', 'delay', 'reverb']], ['Feel', ['swing', 'pan']]], GR = () => L().e > 6 ? GROUPS2 : GROUPS;
const LABEL = { cut: 'Cutoff', res: 'Reso', att: 'Attack', dec: 'Decay', sus: 'Sustain', rel: 'Release', rate: 'Rate', oct: 'Octaves', gate: 'Gate', swing: 'Swing', drive: 'Drive', chorus: 'Chorus', delay: 'Delay', reverb: 'Reverb', fenv: 'Filt env', glide: 'Glide', vib: 'Vibrato', pan: 'Pan' };
const PADCOL = ['#86e4ff', '#35b6ff', '#7a8cff', '#bd7bff', '#ff5cae', '#ff9ccb', '#ffd1e6', '#c8f3ff'];
let S, slot = 1, lane = 2, page = 0, group = 0, over = null, rec = false, rowAt = 0, cur = { s: 0, r: 0 }, bank = 0, recipes = false, solo = -1, st = { lv: [] }, select = false, dirty = false, packNames = {};
const L = () => S.lanes[lane], isDrum = (l = L()) => l.e === 8, isCell = (l = L()) => l.e === 7, size = () => SCALES[S.scale][1].length, clamp = (x, a, b) => Math.min(b, Math.max(a, x));

// ---- talking to the sound engine ----
let out = []; const cmd = (s) => { out.push(s); }, flush = () => { if (out.length) { N.cmd(out.join(';')); out = []; } };
const f = (x) => Math.round(x * 1e4) / 1e4, sendP = (li, k) => cmd(`p ${li} ${k} ${f(k === P.mute ? (solo >= 0 ? +(solo !== li) : S.lanes[li].p[k]) : S.lanes[li].p[k])}`);
function sendStep(li, pt, i) { const x = S.lanes[li].steps[pt][i]; cmd(x ? `s ${li} ${pt} ${i} ${x.l} ${x.v} ${x.p} ${x.r} ${x.b} ${x.d.length} ${x.d.join(' ')}` : `s ${li} ${pt} ${i} 1 100 0 1 0 0`); }
function sendBeat(li, pt) { S.lanes[li].beat[pt].forEach((r, a) => r.forEach((v, i) => { if (v) cmd(`d ${li} ${pt} ${a} ${i} ${v}`); })); }
function sendLane(li) { const l = S.lanes[li]; cmd(`p ${li} ${P.engine} ${l.e}`); l.p.forEach((_, k) => { if (k !== P.engine) sendP(li, k); }); for (let pt = 0; pt < 4; pt++) { cmd(`w ${li} ${pt}`); l.steps[pt].forEach((x, i) => { if (x) sendStep(li, pt, i); }); sendBeat(li, pt); } }
function sendSong() { cmd(`b ${S.bpm}`); cmd(`y ${S.root} ${S.scale}`); cmd(`u ${S.pump}`); cmd(`c ${S.chain}`); cmd(`q ${S.pat}`); }
const change = () => { dirty = true; };
function keymap() { N.keymap(isCell() ? bank * 8 : 0, .85); cmd(`l ${lane}`); direct(); }
const direct = () => N.direct(page === 0 && !over && !recipes);

// ---- songs ----
function load(n) {
  N.cmd('t 0;x'); slot = n; let t = null; try { t = JSON.parse(N.read('song' + n) || 'null'); } catch (e) { t = null; }
  const ok = t && t.v === 1 && Array.isArray(t.lanes) && t.lanes.length === 8; S = ok ? t : n === 1 ? demoSong() : blankSong(); solo = -1; S.lanes.forEach((_, i) => sendLane(i)); sendSong(); flush();
  S.lanes.forEach((l, i) => { for (let k = 0; k < 2; k++) if (!(l.smp[k] && N.restore(`s${n}_${i}_${k}`, i, k))) { if (l.smp[k]) l.smp[k] = null; N.resetClip(i, k); } if (l.e === 7) { if (l.rec) recut(i); else N.cut(i, l.cut); } });
  if (!ok && n === 1) { const r = S.lanes[7].rec; for (const pt of [0, 1]) cook(7, r[0], r[1], pt); flush(); } N.write('last', String(n)); lane = clamp(lane, 0, 7); keymap(); dirty = true;
}
const recut = (li) => { const r = S.lanes[li].rec; return JSON.parse(N.recipe(li, r[0], r[1])); };
function cook(li, pack, i, pt) { const l = S.lanes[li]; l.rec = [pack, i]; const r = recut(li); l.p[P.swing] = f(r.swing); sendP(li, P.swing); l.steps[pt] = r.steps.map((x) => x[0] < 0 ? 0 : { d: [x[0]], l: 1, v: 105, p: x[1], r: x[2], b: x[3] }); cmd(`w ${li} ${pt}`); l.steps[pt].forEach((x, k) => { if (x) sendStep(li, pt, k); }); change(); }
function save() { if (dirty && S) { dirty = false; S.pat = S.pat & 3; N.write('song' + slot, JSON.stringify(S)); } }
setInterval(save, 2500); window.__pause = () => { save(); if (teaching) ACT.close(); };

// ---- small pieces ----
let toastT; function toast(t) { let e = $('#toast'); if (!e) { e = document.createElement('div'); e.id = 'toast'; app.append(e); } e.textContent = t; e.style.opacity = 1; clearTimeout(toastT); toastT = setTimeout(() => { e.style.opacity = 0; }, 1500); }
const esc = (s) => String(s).replace(/[&<>"]/g, (c) => `&#${c.charCodeAt(0)};`), on = (b, c = 'on') => b ? ` class="${c}"` : '';
function noteName(deg) { const s = SCALES[S.scale][1], o = Math.floor(deg / s.length), m = S.root + s[deg - o * s.length] + 12 * (o + L().p[P.octave]); return NOTES[((m % 12) + 12) % 12] + (3 + Math.floor(m / 12)); }
const arc = (v, r) => { const a = (135 + v * 270) * Math.PI / 180; return (38 + r * Math.cos(a)).toFixed(1) + ' ' + (38 + r * Math.sin(a)).toFixed(1); };
function knobText(k, v) { return k === 'rate' ? (L().p[P.arp] === 5 ? Math.round(14 + 46 * v) + ' Hz' : RATES[Math.min(6, Math.floor(v * 6.99))]) : k === 'oct' ? 1 + Math.floor(v * 3.99) : k === 'pan' ? (Math.abs(v - .5) < .01 ? 'C' : (v < .5 ? 'L' : 'R') + Math.round(Math.abs(v - .5) * 200)) : k === 'fenv' ? Math.round((v - .5) * 200) : Math.round(v * 100); }
function knob(k) { const v = L().p[P[k]], n = k === 'a' ? ENGINES[L().e][1] : k === 'b' ? ENGINES[L().e][2] : LABEL[k]; return `<div class="knob" data-k="${k}"><svg viewBox="0 0 76 76" fill="none"><defs><linearGradient id="g" gradientUnits="userSpaceOnUse" x1="9" y1="0" x2="67" y2="0"><stop offset=".1" stop-color="#35b6ff"/><stop offset=".9" stop-color="#ff5cae"/></linearGradient></defs><path d="M17.5 58.5A29 29 0 1 1 58.5 58.5" stroke="#363c41" stroke-width="6" stroke-linecap="round"/><path class="v" d="M17.5 58.5A29 29 0 ${v * 270 > 180 ? 1 : 0} 1 ${arc(Math.max(v, .002), 29)}" stroke="url(#g)" stroke-width="6" stroke-linecap="round"/><text x="38" y="44" text-anchor="middle" fill="#eff1ee" font-family="Azeret" font-weight="600" font-size="16">${knobText(k, v)}</text></svg><span>${n}</span></div>`; }

// ---- drawing the pages ----
function draw() {
  if (!S) return; const l = L(), E = ENGINES[l.e], head = `<div class="row" id="head"><button class="sq" data-do="prevE">L1</button><button id="name" data-do="sounds"><span class="wide">${page === 3 ? 'Song ' + slot : E[0]}</span><span class="s">${page === 3 ? 'saves by itself' : `${lane + 1} · ${SOUNDS[l.e][l.i][0]}`}</span></button><button class="sq" data-do="nextE">R1</button></div>`;
  const lanes = `<div class="row" id="lanes">${S.lanes.map((x, i) => `<button data-lane="${i}" class="${i === lane ? 'on' : ''}${x.p[P.mute] || (solo >= 0 && solo !== i) ? ' mute' : ''}">${i + 1}<i></i></button>`).join('')}</div>`;
  const foot = `<div class="row" id="foot">${PAGES.map((p, i) => `<button data-page="${i}"${on(i === page)}>${p}</button>`).join('')}<button class="rec${rec ? ' on' : ''}" data-do="rec" aria-label="Record"><svg width="22" height="22"><circle cx="11" cy="11" r="9"/></svg></button><button class="play" data-do="play" aria-label="Play or stop"><svg width="24" height="24" viewBox="0 0 20 20"><path id="pi" d="${st.play ? 'M3 3H17V17H3Z' : 'M4 2L18 10L4 18Z'}" fill="currentColor"/></svg></button></div>`;
  app.innerHTML = head + `<div id="page">${[sound, steps, mix, song][page]()}</div>` + (page === 2 ? '' : lanes) + foot + (over ? overlay() : ''); cv = null; lit = -2; direct(); change0();
}
let change0 = () => {};
const groups = () => { const q = GR(); group = Math.min(group, q.length - 1); return `<div class="row tabs">${q.map((g, i) => `<button data-group="${i}"${on(i === group)}>${g[0]}</button>`).join('')}</div><div id="knobs">${q[group][1].map(knob).join('')}</div>`; };
function sound() {
  const l = L();
  if (isDrum()) return `<div id="pads">${DRUMS.map((d, i) => `<button data-pad="${i}" style="background:${PADCOL[i]}"><span>${d}</span><small>${['Left', 'Down', 'Up', 'Right', 'Y', 'B', 'X', 'A'][i]}</small></button>`).join('')}</div>` + groups();
  if (isCell() && recipes) { const [pk, ri] = l.rec || [6, 0], q = names(pk), top = clamp(ri - 2, 0, 95); return `<div class="row tools"><button data-do="packPrev" style="flex:0 0 58px">◀</button><button data-do="packs" class="wide" style="font-size:18px">${esc(q.pack)}</button><button data-do="packNext" style="flex:0 0 58px">▶</button><button class="hot" data-do="surprise" style="flex:0 0 118px">Surprise</button><button data-do="slices" style="flex:0 0 104px">Slices</button></div><div class="rcp">${[0, 1, 2, 3, 4, 5].map((k) => { const i = top + k; return i > 99 ? '' : `<button data-rcp="${i}"${on(l.rec && i === ri)}><span>${q.names[i]}</span>${l.rec && i === ri ? mini(l.steps[st.pat || 0]) : `<small class="dim">${i + 1} of 100</small>`}</button>`; }).join('')}</div>`; }
  const chips = isCell() ? `<button data-do="loadS">Load sample</button><button data-do="cut">Cut: ${l.rec ? 'recipe' : l.cut ? l.cut : 'hits'}</button><button data-do="bank">Chops ${bank * 8 + 1}-${bank * 8 + 8}</button><button class="hot" data-do="recipes">Recipes</button>`
    : `${l.e === 5 ? '<button data-do="loadS">Sample</button>' : ''}<button data-do="arp"${on(l.p[P.arp])}>Arp ${ARPS[l.p[P.arp]]}</button><button data-do="chord"${on(l.p[P.chord])}>${CHORDS[l.p[P.chord]]}</button><button data-do="octD">Oct −</button><button data-do="octU">Oct +</button>`;
  return `<div id="lcd"><canvas width="690" height="330"></canvas><div class="top"><span id="tl">${esc(isCell() || l.e === 5 ? clip().name : ENGINES[l.e][3])}</span><span>${S.bpm} · ${NOTES[S.root]} ${SCALES[S.scale][0]}</span></div><div class="chips">${chips}</div></div>` + groups();
}
const mini = (t) => `<svg viewBox="0 0 320 26" preserveAspectRatio="none">${t.map((x, i) => `<rect x="${i * 20 + 1}" y="0" width="17" height="26" rx="3" fill="${x ? ['#86e4ff', '#35b6ff', '#ff5cae'][x.d[0] % 3] : '#1d2023'}"/>`).join('')}</svg>`;
const names = (p) => packNames[p] || (packNames[p] = JSON.parse(N.recipes(p))), clip = () => JSON.parse(N.clip(lane, isCell() ? 0 : 1) || '{}');
let clipC = null, clipK = '';
const rowDeg = (r) => rowAt + 7 - r;                                       // the note on a grid row, top row highest
function cellAt(i, r) { const l = L(), pt = S.pat; if (isDrum()) { const v = l.beat[pt][7 - r][i]; return v ? [v === 2 ? 'h' : v === 3 ? 'r' : 'n', ''] : null; } const d = rowDeg(r), x = l.steps[pt][i]; if (x && x.d.includes(d)) return ['n', isCell() ? (x.b ? '◀' : '') + (x.p ? (x.p > 0 ? '+' : '') + x.p : '') + (x.r > 1 ? '×' + x.r : '') : '']; if (!isCell()) for (let k = 1; k < 16 && k <= i; k++) { const y = l.steps[pt][i - k]; if (y && y.l > k && y.d.includes(d)) return ['t', '']; } return null; }
function steps() {
  let g = ''; for (let r = 0; r < 8; r++) { const d = rowDeg(r); g += `<div class="lab${!isDrum() && !isCell() && ((d % size()) + size()) % size() === 0 ? ' root' : ''}">${isDrum() ? DRUMS[7 - r].replace('Open hat', 'Open') : isCell() ? 'Cut ' + (d + 1) : noteName(d)}</div>`; for (let i = 0; i < 16; i++) { const c = cellAt(i, r); g += `<div class="c${i % 4 ? '' : ' q'}${c ? ' ' + c[0] : ''}${cur.s === i && cur.r === r ? ' cur' : ''}" data-c="${r * 16 + i}">${c ? c[1] : ''}</div>`; } }
  const pats = `<div class="row tools">${'ABCD'.split('').map((c, i) => `<button data-pat="${i}"${on(S.pat === i)}>${c}</button>`).join('')}<button data-do="copy" style="flex:1.5">Copy to ${'BCDA'[S.pat]}</button><button data-do="clear" style="flex:1.3">Clear</button></div>`;
  const t = isDrum() ? `<button data-do="groove" class="hot">Next groove</button><button data-do="sparse">Thin out</button>` : isCell() ? `<button data-do="rowU">Row ▲</button><button data-do="rowD">Row ▼</button><button data-do="pitU">Pitch +</button><button data-do="pitD">Pitch −</button><button data-do="rep">Repeat</button><button data-do="rev">Reverse</button>` : `<button data-do="rowU">Notes ▲</button><button data-do="rowD">Notes ▼</button><button data-do="longer">Longer</button><button data-do="shorter">Shorter</button><button data-do="idea" class="hot">Idea</button>`;
  return pats + `<div id="grid">${g}</div><div class="row tools">${t}</div>`;
}
function mix() { return `<div id="mix">${S.lanes.map((l, i) => `<div class="strip${i === lane ? ' on' : ''}" data-strip="${i}"><div class="nm">${SOUNDS[l.e][l.i][0]}</div><div class="f" data-fade="${i}"><u style="height:${l.p[P.level] * 100}%"></u><i></i><s style="bottom:calc(${l.p[P.level] * 100}% - 3px)"></s></div><button data-mute="${i}"${on(l.p[P.mute], 'hot')}>M</button><button data-solo="${i}"${on(solo === i)}>S</button></div>`).join('')}</div>`; }
function song() {
  return `<div class="box"><h2>Tempo and key</h2><div class="row"><button data-do="bpm-10">−10</button><button data-do="bpm-1">−1</button><div class="big" style="flex:1.5">${S.bpm}</div><button data-do="bpm+1">+1</button><button data-do="bpm+10">+10</button></div><div class="row"><button data-do="root">Key ${NOTES[S.root]}</button><button data-do="scale" style="flex:1.6">${SCALES[S.scale][0]}</button><button data-do="pump" style="flex:1.4">Pump ${Math.round(S.pump * 100)}</button></div></div>
  <div class="box"><h2>Patterns that play in turn</h2><div class="row">${'ABCD'.split('').map((c, i) => `<button data-chain="${i}"${on(S.chain >> i & 1)}>${c}</button>`).join('')}<div class="dim" style="flex:2;display:grid;place-items:center;font-size:17px">${S.chain ? 'Plays in turn' : 'Loops one'}</div></div></div>
  <div class="box" style="flex:1"><h2>Your songs</h2><div class="row" style="flex:1">${[1, 2, 3, 4].map(songB).join('')}</div><div class="row" style="flex:1">${[5, 6, 7, 8].map(songB).join('')}</div><div class="row"><button data-do="reset">Start over</button><button data-do="help">Buttons</button><button data-do="teach">Set up buttons</button></div></div>`;
}
const songB = (n) => `<button data-song="${n}"${on(n === slot)} style="height:auto">${n}${n === slot || N.read('song' + n) ? '' : '<br><small class="dim">empty</small>'}</button>`;
function overlay() {
  const bar = (t) => `<div class="row" style="height:58px"><h2>${t}</h2><button data-do="close" style="flex:0 0 120px">Close</button></div>`;
  if (over === 'sounds') return `<div id="over">${bar(ENGINES[L().e][0] + ' sounds')}<div class="list">${SOUNDS[L().e].map((x, i) => `<button data-snd="${i}"${on(i === L().i)}>${x[0]}</button>`).join('')}</div></div>`;
  if (over === 'packs') return `<div id="over">${bar('Recipe packs')}<div class="list">${Array.from({ length: 21 }, (_, i) => `<button data-pack="${i}"${on(L().rec && L().rec[0] === i)} style="font-size:18px">${esc(names(i).pack)}</button>`).join('')}</div></div>`;
  if (over === 'teach') { const [n, d] = TEACH[tq.length] || ['Done', '']; return `<div id="over">${bar('Set up the buttons')}<div style="flex:1;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:22px;text-align:center"><div class="dim" style="font-size:22px">${tq.length + 1} of 8 · press</div><div class="wide" style="font-size:54px;color:var(--line)">${n}</div><div class="dim" style="font-size:20px">${d}</div><div style="font-size:20px;min-height:26px">${tmsg}</div></div><div class="row" style="height:58px"><button data-do="teachSkip">Skip this one</button><button data-do="teachOff">Back to normal</button></div></div>`; }
  if (over === 'reset') return `<div id="over">${bar('Start song ' + slot + ' over?')}<div class="list" style="grid-template-columns:1fr"><button class="hot" data-do="resetYes">Yes, clear this song</button><button data-do="close">No, keep it</button></div></div>`;
  return `<div id="over">${bar('Buttons')}<div class="help">${[['D-pad, X Y A B', 'Play eight notes, chops or drums'], ['L1 / R1', 'Change engine. On Steps and Mix: change lane'], ['L2 / R2', 'Change page'], ['Start', 'Play or stop'], ['Select + Left / Right', 'Change lane'], ['Select + Up / Down', 'Octave, or the next eight chops'], ['Select + L1 / R1', 'Previous or next sound'], ['Select + A', 'Record what you play into the steps'], ['Select + B', 'Arp mode'], ['Select + X', 'Chord'], ['Select + Y', 'Mute the lane'], ['On Steps', 'D-pad moves, A sets, B clears, X and Y change length, or a chop\'s pitch'], ['On Mix', 'Left / Right picks, Up / Down sets the level, A mutes, B solos'], ['On Song', 'D-pad changes the tempo, L1 / R1 the key']].map((h) => `<b>${h[0]}</b><span>${h[1]}</span>`).join('')}</div></div>`;
}

// ---- what the buttons do ----
function setP(k, v, li = lane) { S.lanes[li].p[P[k]] = v; sendP(li, P[k]); change(); }
function pickSound(i) { const l = L(), lv = l.p[P.level], mt = l.p[P.mute]; l.i = i; l.p = soundParams(l.e, i); l.p[P.level] = lv; l.p[P.mute] = mt; l.p.forEach((_, k) => sendP(lane, k)); change(); }
function pickEngine(d) { const l = L(); l.e = (l.e + d + 9) % 9; recipes = false; cmd(`p ${lane} ${P.engine} ${l.e}`); pickSound(0); if (l.e === 7) { if (l.rec) recut(lane); else N.cut(lane, l.cut); } rowAt = 0; keymap(); draw(); }
function pickLane(i) { lane = (i + 8) % 8; recipes = recipes && isCell(); rowAt = isDrum() || isCell() ? 0 : clamp(rowAt, -14, 28); keymap(); draw(); }
function pickPage(i) { page = (i + 4) % 4; over = null; for (let k = 0; k < 8; k++) N.key(k, 0); draw(); }
function setPat(i) { S.pat = i; cmd(`q ${i}`); change(); draw(); }
const selStep = () => L().steps[S.pat][cur.s];
function editStep(fn) { const x = selStep(); if (!x) { toast('Pick a step that has a note'); return; } fn(x); sendStep(lane, S.pat, cur.s); change(); draw(); }
function toggle(i, r, set) {
  const l = L(), pt = S.pat; if (isDrum()) { const a = 7 - r, v = l.beat[pt][a][i]; l.beat[pt][a][i] = set === false ? 0 : (v + 1) % 4; cmd(`d ${lane} ${pt} ${a} ${i} ${l.beat[pt][a][i]}`); if (l.beat[pt][a][i] && !st.play) cmd(`n ${lane} ${a} 40 1 .8`); change(); return; }
  const d = rowDeg(r); let x = l.steps[pt][i]; if (set === false) { if (x) { x.d = x.d.filter((y) => y !== d); if (!x.d.length) l.steps[pt][i] = 0; } } else if (x && x.d.includes(d)) { x.d = x.d.filter((y) => y !== d); if (!x.d.length) l.steps[pt][i] = 0; }
  else { if (!x) x = l.steps[pt][i] = { d: [], l: isCell() ? 1 : 2, v: 105, p: 0, r: 1, b: 0 }; if (isCell()) x.d = [d]; else { x.d.push(d); if (x.d.length > 4) x.d.shift(); } if (!st.play) { cmd(`n ${lane} ${d} 40 1 .8`); setTimeout(() => { cmd(`n ${lane} ${d} 40 0 0`); }, 180); } }
  sendStep(lane, pt, i); change();
}
function idea() { const l = L(), pt = S.pat, pen = [0, 2, 4, 6, 7, 9], R = Math.random, beats = [[0, 3, 6, 8, 11, 14], [0, 4, 6, 10, 12], [0, 2, 3, 6, 8, 10, 11, 14], [0, 6, 12], [2, 5, 8, 10, 13]][Math.floor(R() * 5)]; let k = Math.floor(R() * 4); l.steps[pt] = blankSteps(); beats.forEach((b, i) => { k = clamp(k + Math.floor(R() * 5) - 2, 0, 5); l.steps[pt][b] = { d: [pen[i === beats.length - 1 ? 0 : k]], l: Math.max(1, (beats[i + 1] || 16) - b - (R() < .4 ? 1 : 0)), v: 85 + Math.floor(R() * 35), p: 0, r: 1, b: 0 }; }); rowAt = 0; cmd(`w ${lane} ${pt}`); l.steps[pt].forEach((x, i) => { if (x) sendStep(lane, pt, i); }); change(); }
const cyc = (k, n) => { const v = (L().p[P[k]] + 1) % n; setP(k, v); };
const TEACH = [['Left', 'on the D-pad', 21], ['Down', 'on the D-pad', 20], ['Up', 'on the D-pad', 19], ['Right', 'on the D-pad', 22], ['Y', 'the button with Y on it', 100], ['B', 'the button with B on it', 97], ['X', 'the button with X on it', 99], ['A', 'the button with A on it', 96]]; let tq = [], tmsg = '', teaching = false;
function teachEnd() { if (teaching) { teaching = false; N.learn(false); } }
let rawT = 0;                                                               // one press can send two signals: the first one counts
const gotRaw = (id) => { if (tq.includes(id)) { tmsg = 'You already used that one for ' + TEACH[tq.indexOf(id)][0]; draw(); return; } tmsg = 'Got it (' + id + ')'; teachNext(id); };
window.__raw = (id) => { if (over !== 'teach' || performance.now() - rawT < 300) return; gotRaw(id); rawT = performance.now(); };
function teachNext(id) { tq.push(id); if (tq.length < 8) { draw(); return; } teachEnd(); const m = tq.map((x, i) => x && `${x}=${TEACH[i][2]}`).filter(Boolean).join(','); if (m) N.teach(m); over = null; draw(); toast(m ? 'Buttons set up' : 'Nothing changed'); }
const sayOff = () => toast('Synth lanes only');
const ACT = {
  prevE: () => page === 3 ? ACT.rootD() : page === 1 || page === 2 ? pickLane(lane - 1) : pickEngine(-1), nextE: () => page === 3 ? ACT.root() : page === 1 || page === 2 ? pickLane(lane + 1) : pickEngine(1), sounds: () => { if (page !== 3) { over = 'sounds'; draw(); } }, close: () => { teachEnd(); over = null; draw(); }, teach: () => { tq = []; tmsg = ''; teaching = true; over = 'teach'; N.learn(true); draw(); }, teachSkip: () => { tmsg = ''; teachNext(''); }, teachOff: () => { teachEnd(); N.teach(''); over = null; draw(); toast('Back to the normal buttons'); }, help: () => { over = 'help'; draw(); }, packs: () => { over = 'packs'; draw(); },
  play: () => { cmd(st.play ? 't 0' : 't 1'); }, rec: () => { rec = !rec; toast(rec ? 'Recording into the steps' : 'Recording off'); draw(); },
  arp: () => { if (L().e > 6) return sayOff(); cyc('arp', 6); draw(); if (page) toast('Arp: ' + ARPS[L().p[P.arp]]); }, chord: () => { if (L().e > 6) return sayOff(); cyc('chord', 6); draw(); }, octU: () => oct(1), octD: () => oct(-1), bank: () => { bank = (bank + 1) % 4; keymap(); draw(); },
  loadS: () => { $('#file').value = ''; $('#file').click(); }, cut: () => { const l = L(), c = [16, 32, 8, 0]; l.cut = l.rec ? 16 : c[(c.indexOf(l.cut) + 1) % 4]; l.rec = null; N.cut(lane, l.cut); clipK = ''; change(); draw(); },
  recipes: () => { recipes = true; if (!L().rec) cook(lane, 6, 0, S.pat); clipK = ''; draw(); }, slices: () => { recipes = false; clipK = ''; draw(); }, packPrev: () => pack(-1), packNext: () => pack(1), surprise: () => { cook(lane, Math.floor(Math.random() * 21), Math.floor(Math.random() * 100), S.pat); draw(); },
  copy: () => { const l = S.lanes, a = S.pat, b = (a + 1) & 3; l.forEach((x, i) => { x.steps[b] = JSON.parse(JSON.stringify(x.steps[a])); x.beat[b] = JSON.parse(JSON.stringify(x.beat[a])); cmd(`w ${i} ${b}`); x.steps[b].forEach((y, k) => { if (y) sendStep(i, b, k); }); sendBeat(i, b); }); change(); toast(`All lanes copied to ${'ABCD'[b]}`); },
  clear: () => { const l = L(); l.steps[S.pat] = blankSteps(); l.beat[S.pat] = blankBeat(); cmd(`w ${lane} ${S.pat}`); change(); draw(); }, groove: () => { const l = L(); l.gr = ((l.gr ?? -1) + 1) % 8; l.beat[S.pat] = beatOf(l.gr); cmd(`w ${lane} ${S.pat}`); sendBeat(lane, S.pat); change(); draw(); toast(GROOVES[l.gr][0]); },
  sparse: () => { const b = L().beat[S.pat]; b.forEach((r, a) => r.forEach((v, i) => { if (v && v !== 2 && Math.random() < .3) { r[i] = 0; cmd(`d ${lane} ${S.pat} ${a} ${i} 0`); } })); change(); draw(); },
  rowU: () => { rowAt = Math.min(rowAt + (isCell() ? 8 : size()), isCell() ? 56 : 28); draw(); }, rowD: () => { rowAt = Math.max(rowAt - (isCell() ? 8 : size()), isCell() ? 0 : -21); draw(); }, longer: () => editStep((x) => { x.l = Math.min(16, x.l + 1); }), shorter: () => editStep((x) => { x.l = Math.max(1, x.l - 1); }), pitU: () => editStep((x) => { x.p = Math.min(24, x.p + 1); }), pitD: () => editStep((x) => { x.p = Math.max(-24, x.p - 1); }), rep: () => editStep((x) => { x.r = x.r % 4 + 1; }), rev: () => editStep((x) => { x.b = x.b ? 0 : 1; }), idea: () => { idea(); draw(); },
  rootD: () => { S.root = (S.root + 10) % 12; ACT.root(); }, root: () => { S.root = (S.root + 1) % 12; cmd(`y ${S.root} ${S.scale}`); change(); draw(); }, scale: () => { S.scale = (S.scale + 1) % 8; cmd(`y ${S.root} ${S.scale}`); change(); draw(); }, pump: () => { S.pump = S.pump > .95 ? 0 : f(Math.round((S.pump + .1) * 10) / 10); cmd(`u ${S.pump}`); change(); draw(); },
  reset: () => { over = 'reset'; draw(); }, resetYes: () => { const was = slot; N.cmd('t 0;x'); S = blankSong(); S.lanes.forEach((_, i) => sendLane(i)); sendSong(); flush(); for (let i = 0; i < 8; i++) for (let k = 0; k < 2; k++) N.resetClip(i, k); slot = was; over = null; change(); save(); keymap(); draw(); toast('Cleared'); }
};
for (const d of [-10, -1, 1, 10]) ACT['bpm' + (d > 0 ? '+' : '') + d] = () => { S.bpm = clamp(S.bpm + d, 40, 240); cmd(`b ${S.bpm}`); change(); draw(); };
function oct(d) { if (isCell()) { bank = (bank + d + 4) % 4; keymap(); draw(); return; } if (isDrum()) return; setP('octave', clamp(L().p[P.octave] + d, -3, 3)); draw(); toast('Octave ' + (L().p[P.octave] > 0 ? '+' : '') + L().p[P.octave]); }
function pack(d) { const r = L().rec || [6, 0]; cook(lane, (r[0] + d + 21) % 21, 0, S.pat); draw(); }

// ---- playing and recording ----
function recordKey(k) {
  if (!rec || !st.play) return; const s = Math.round(livePos()) & 15, l = L(), pt = st.pat;
  if (isDrum()) { l.beat[pt][k][s] = 2; cmd(`d ${lane} ${pt} ${k} ${s} 2`); } else { const d = isCell() ? k + bank * 8 : k, x = l.steps[pt][s]; if (x && !isCell()) { if (!x.d.includes(d)) { x.d.push(d); if (x.d.length > 4) x.d.shift(); } } else l.steps[pt][s] = { d: [d], l: isCell() ? 1 : 2, v: 105, p: 0, r: 1, b: 0 }; sendStep(lane, pt, s); } change(); if (page === 1) draw();
}
let posT = 0; const livePos = () => st.play ? st.pos + (performance.now() - posT) / 1000 * S.bpm / 15 : 0;
function touchNote(k, down) { N.key(k, down ? 1 : 0); if (down) { recordKey(k); glow(k); } }
function glow(k) { const e = $(`[data-pad="${k}"]`); if (e) { e.classList.add('hit'); setTimeout(() => e.classList.remove('hit'), 90); } }

// ---- touch ----
const ptr = new Map();
app.addEventListener('pointerdown', (e) => {
  const t = e.target, b = t.closest('button'), k = t.closest('.knob'), fd = t.closest('[data-fade]'), grid = t.closest('#grid'), lcd = t.closest('#lcd'); let h = null; e.preventDefault(); try { app.setPointerCapture(e.pointerId); } catch (_) { /* gone */ }
  if (b && b.dataset.pad) { h = { note: +b.dataset.pad }; touchNote(h.note, true); } else if (k) h = { knob: k.dataset.k, y: e.clientY, x: e.clientX, v: L().p[P[k.dataset.k]] }; else if (fd) { h = { fade: +fd.dataset.fade, el: fd }; if (lane !== h.fade) { lane = h.fade; keymap(); app.querySelectorAll('.strip').forEach((x, i) => x.classList.toggle('on', i === lane)); } }
  else if (grid) { const c = gridCell(e); if (c) { cur = { s: c[0], r: c[1] }; const had = cellAt(c[0], c[1]); h = { grid: c, had: !!had, was: had && had[0] }; if (isDrum() || !had || had[0] === 't') { toggle(c[0], c[1]); h.done = true; } draw(); } } else if (b) h = { btn: b }; else if (lcd) { const r = lcd.getBoundingClientRect(); h = { note: clamp(Math.floor((e.clientX - r.left) / r.width * 8), 0, 7) }; touchNote(h.note, true); }
  if (h) ptr.set(e.pointerId, h); if (h && h.fade !== undefined) fade(h, e);
});
const gridCell = (e) => { const g = $('#grid').getBoundingClientRect(), q = scale, x = (e.clientX - g.left) / q - 8 - 65, y = (e.clientY - g.top) / q - 8, w = (g.width / q - 16 - 65) / 16, t = (g.height / q - 16) / 8, s = Math.floor(x / w), r = Math.floor(y / t); return s < 0 || s > 15 || r < 0 || r > 7 ? null : [s, r]; };
function fade(h, e) { const r = h.el.getBoundingClientRect(), v = f(clamp(1 - (e.clientY - r.top) / r.height, 0, 1)); setP('level', v, h.fade); h.el.querySelector('u').style.height = v * 100 + '%'; h.el.querySelector('s').style.bottom = `calc(${v * 100}% - 3px)`; }
app.addEventListener('pointermove', (e) => {
  const h = ptr.get(e.pointerId); if (!h) return;
  if (h.knob) { const v = f(clamp(h.v + ((h.y - e.clientY) + (e.clientX - h.x) * .5) / scale / 230, 0, 1)); if (v !== L().p[P[h.knob]]) { setP(h.knob, v); const el = $(`.knob[data-k="${h.knob}"]`); if (el) el.outerHTML = knob(h.knob); } } else if (h.fade !== undefined) fade(h, e);
  else if (h.grid && !isDrum() && !isCell()) { const c = gridCell(e), x = L().steps[S.pat][h.grid[0]]; if (c && x && c[0] > h.grid[0] && c[0] - h.grid[0] + 1 !== x.l) { x.l = c[0] - h.grid[0] + 1; h.done = true; sendStep(lane, S.pat, h.grid[0]); change(); draw(); } }
  else if (h.note !== undefined && $('#lcd')) { const r = $('#lcd').getBoundingClientRect(), k = clamp(Math.floor((e.clientX - r.left) / r.width * 8), 0, 7); if (k !== h.note) { touchNote(h.note, false); h.note = k; touchNote(k, true); } }
});
function up(e, cancel) {
  const h = ptr.get(e.pointerId); if (!h) return; ptr.delete(e.pointerId); if (h.note !== undefined) { touchNote(h.note, false); return; }
  if (h.grid && !h.done && h.had && !cancel) { toggle(h.grid[0], h.grid[1]); draw(); } if (!h.btn || cancel) return; const at = document.elementFromPoint(e.clientX, e.clientY); if (at && at.closest('button') === h.btn) tap(h.btn.dataset);
}
app.addEventListener('pointerup', (e) => up(e, false)); app.addEventListener('pointercancel', (e) => up(e, true)); document.addEventListener('contextmenu', (e) => e.preventDefault());
function tap(d) {
  if (d.do) ACT[d.do](); else if (d.lane) pickLane(+d.lane); else if (d.page) pickPage(+d.page); else if (d.group) { group = +d.group; draw(); } else if (d.snd) { pickSound(+d.snd); over = null; keymap(); draw(); } else if (d.pack) { cook(lane, +d.pack, 0, S.pat); over = null; draw(); } else if (d.rcp) { cook(lane, L().rec ? L().rec[0] : 6, +d.rcp, S.pat); draw(); }
  else if (d.pat) setPat(+d.pat); else if (d.chain) { S.chain ^= 1 << +d.chain; cmd(`c ${S.chain}`); change(); draw(); } else if (d.song) { if (+d.song !== slot) { change(); save(); load(+d.song); draw(); toast('Song ' + slot); } }
  else if (d.mute) { const i = +d.mute; S.lanes[i].p[P.mute] ^= 1; sendP(i, P.mute); change(); draw(); } else if (d.solo) { const i = +d.solo; solo = solo === i ? -1 : i; S.lanes.forEach((_, k) => sendP(k, P.mute)); draw(); }
}

// ---- the handheld's buttons (Android key codes) ----
const KEY = { 19: 2, 20: 1, 21: 0, 22: 3, 100: 4, 97: 5, 99: 6, 96: 7 }, MOVE = { 19: [0, -1], 20: [0, 1], 21: [-1, 0], 22: [1, 0] }, A = 96, B = 97, X = 99, Y = 100;
window.__key = (c, down, rep) => {
  if (!S) return; if (c === 109) { select = down; return; } const note = KEY[c];
  if (!down) return; if (c === 4) { if (over) ACT.close(); else if (recipes) ACT.slices(); else if (page) pickPage(0); else N.leave(); return; }
  if (c === 108) { if (!rep) ACT.play(); return; } if (c === 104) { if (!rep) pickPage(page - 1); return; } if (c === 105) { if (!rep) pickPage(page + 1); return; }
  if (select) { if (rep) return; if (c === 21) pickLane(lane - 1); else if (c === 22) pickLane(lane + 1); else if (c === 19) oct(1); else if (c === 20) oct(-1); else if (c === 102 || c === 103) { const n = SOUNDS[L().e].length; pickSound((L().i + (c === 103 ? 1 : n - 1)) % n); draw(); } else if (c === A) ACT.rec(); else if (c === B) { ACT.arp(); if (L().e < 7) toast('Arp: ' + ARPS[L().p[P.arp]]); } else if (c === X) { ACT.chord(); if (L().e < 7) toast('Chord: ' + CHORDS[L().p[P.chord]]); } else if (c === Y) tap({ mute: String(lane) }); return; }
  if (c === 102) { ACT.prevE(); return; } if (c === 103) { ACT.nextE(); return; }
  if (over) return; if (page === 0) { if (isCell() && recipes) { const r = L().rec || [6, 0]; if (c === 19 || c === 20) { cook(lane, r[0], clamp(r[1] + (c === 20 ? 1 : -1), 0, 99), S.pat); draw(); } else if (c === 21 || c === 22) pack(c === 22 ? 1 : -1); else if (c === A && !rep) ACT.surprise(); else if (c === B) ACT.slices(); return; } if (note !== undefined && !rep) { recordKey(note); glow(note); } return; }
  const m = MOVE[c];
  if (page === 1) { if (m) { cur.s = (cur.s + m[0] + 16) % 16; const r = cur.r + m[1]; if (r < 0 || r > 7) { if (isDrum()) cur.r = (r + 8) % 8; else rowAt = clamp(rowAt - m[1], isCell() ? 0 : -21, isCell() ? 56 : 28); } else cur.r = r; } else if (rep && c !== X && c !== Y) return; else if (c === A) toggle(cur.s, cur.r); else if (c === B) toggle(cur.s, cur.r, false); else if (c === X) { if (!isDrum()) return isCell() ? ACT.pitU() : ACT.longer(); } else if (c === Y) { if (!isDrum()) return isCell() ? ACT.pitD() : ACT.shorter(); } draw(); }
  else if (page === 2) { if (m && m[0]) pickLane(lane + m[0]); else if (m) { setP('level', f(clamp(L().p[P.level] - m[1] * .04, 0, 1))); draw(); } else if (c === A && !rep) tap({ mute: String(lane) }); else if (c === B && !rep) tap({ solo: String(lane) }); }
  else if (m) ACT[m[0] ? (m[0] > 0 ? 'bpm+10' : 'bpm-10') : m[1] < 0 ? 'bpm+1' : 'bpm-1']();
};
window.__loaded = (li, kind, ok) => { clipK = ''; if (ok) { const l = S.lanes[li]; if (kind === 0) { if (l.rec) recut(li); else N.cut(li, l.cut); } draw(); } };

// ---- loading a sample ----
$('#file').addEventListener('change', async (e) => {
  const file = e.target.files[0]; if (!file) return; const li = lane, kind = isCell() ? 0 : 1; toast('Loading ' + file.name.slice(0, 26));
  try {
    const ac = new (window.OfflineAudioContext || window.webkitOfflineAudioContext)(2, 44100, 44100), a = await ac.decodeAudioData(await file.arrayBuffer()), n = Math.min(a.length, 44100 * 32), l = a.getChannelData(0), r = a.numberOfChannels > 1 ? a.getChannelData(1) : l; if (n < 400) throw new Error('short');
    const name = file.name.replace(/\.[^.]*$/, '').replace(/[^\x20-\x7e\u00a0-\ud7ff]/g, '').slice(0, 40), key = `s${slot}_${li}_${kind}`; N.sampleBegin(key, name, 44100); const q = 24000;
    for (let i = 0; i < n; i += q) { const m = Math.min(q, n - i), d = new Int16Array(m * 2); for (let j = 0; j < m; j++) { d[j * 2] = clamp(l[i + j], -1, 1) * 32767; d[j * 2 + 1] = clamp(r[i + j], -1, 1) * 32767; } const u = new Uint8Array(d.buffer); let s = ''; for (let j = 0; j < u.length; j += 8192) s += String.fromCharCode.apply(null, u.subarray(j, j + 8192)); N.sampleChunk(btoa(s)); }
    S.lanes[li].smp[kind] = name; N.sampleEnd(li, kind); change(); save(); if (a.length > n) toast('Loaded the first 32 seconds');
  } catch (err) { toast('That file could not be read'); }
});

// ---- the live picture ----
let cv = null, lit = -2, scale = 1, tm = 0, last = 0, lastHits = 0, punch = 0; const rows = []; const h = (n) => { const s = Math.sin(n * 127.1) * 43758.5; return s - Math.floor(s); }, G = (x, c, w) => Math.exp(-((x - c) * (x - c)) / (w * w)), TAU = Math.PI * 2;
function shape(e, x, z, t, a, b) {
  const env = Math.min(1, x * 9, (1 - x) * 9);
  if (e === 0) { let s = 0; for (let i = -1; i < 2; i++) { const p = x * 4 + z * (1 + b) + t * .25 + i * z * (.05 + a * .3), q = p - Math.floor(p); s += q < .88 ? q / .88 * 2 - 1 : 1 - (q - .88) / .12 * 2; } return env * s * .3; }
  if (e === 1) return env * .75 * Math.sin(TAU * 2.2 * x + t + (.4 + z * 3.6 * (b + .15)) * Math.sin(TAU * (3 + Math.round(a * 6)) * x - t * .8));
  if (e === 2) { const m = z * .8 + a * .5 + Math.sin(t * .4) * .15, p = TAU * 3 * x + t * .5, s = Math.sin(p); return env * .7 * ((1 - m) * s + m * Math.tanh(s * (3 + b * 9)) * Math.cos(p * .5 * (1 + b))); }
  if (e === 3) { const q = Math.floor(x * 32) / 32, r = Math.floor(z * 8), n = [0, .33, .66, 1][(r + Math.floor(t * 3)) % 4], d = .2 + a * .5, p = q * (3 + n * 3); return x > .03 && x < .97 ? (p - Math.floor(p) < d ? .6 : -.45) : 0; }
  if (e === 4) { const d = Math.exp(-(1 - z) * 2.2); let s = 0; for (let n = 1; n < 7; n++) s += Math.sin(Math.PI * n * x) * Math.sin(n * (.22 + a * .4) * Math.PI) / n * Math.cos(t * n * 1.4 - z * n * 2) * (n > 2 ? .4 + b : 1); return s * (.35 + d * .6); }
  if (e === 5) { let s = 0; const r = Math.floor(z * 26); for (let i = 0; i < 4; i++) s += G(x, h(r * 7 + i * 3.7), .012 + a * .05) * (.5 + .5 * Math.sin(t * (1 + h(i + r)) + h(r + i * 9) * 9)); return s * .9; }
  const v = a * 1.4 + z * .7 + Math.sin(t * .5) * .3; return G(x, .16 + .08 * Math.sin(v * 3), .05) * 1.2 + G(x, .4 + .16 * Math.sin(v * 2 + 1), .055) * .9 + G(x, .68 + .06 * Math.cos(v * 4), .05) * .55;
}
function picture(dt) {
  const c = cv.getContext('2d'), W = cv.width, H = cv.height, l = L(), e = l.e; c.fillStyle = '#070808'; c.fillRect(0, 0, W, H); c.lineJoin = 'round';
  if (e === 7) { const k = lane + '|' + JSON.stringify(l.rec) + l.cut + l.smp[0]; if (k !== clipK) { clipC = clip(); clipK = k; } const q = clipC; if (!q || !q.peaks) return; const top = 52, hh = H - 132, w = W - 32, cu = q.cuts, x = selNow(l); cu.forEach((v, i) => { const a = 16 + v * w, b = 16 + (cu[i + 1] ?? 1) * w; c.fillStyle = PADCOL[i % 8]; c.globalAlpha = i === x ? .5 : i >= bank * 8 && i < bank * 8 + 8 ? .2 : .07; c.fillRect(a + 1, top, Math.max(1, b - a - 2), hh); }); c.globalAlpha = 1; c.fillStyle = '#86e4ff'; q.peaks.forEach((p, i) => { const z = Math.max(2, p / 255 * hh * .46); c.fillRect(16 + i * w / 128 + 1, top + hh / 2 - z, w / 128 - 2, z * 2); }); return; }
  const R = 24, M = 96, a = l.p[0], b = l.p[1], lv = Math.min(1, (st.lv[lane] || 0) * 3.2), cut = .5 + l.p[2] * .6, sc = rows; tm += dt * (.5 + lv * 1.4 + punch); punch *= .9;
  for (let i = 0; i < R; i++) { const z = i / (R - 1), s = .58 + .46 * z, y0 = H * (.34 + .42 * Math.pow(z, 1.25)), w = W * .93 * s, x0 = (W - w) / 2, amp = H * .15 * s * cut * (.45 + .8 * lv), live = sc[R - 1 - i], pts = []; for (let j = 0; j <= M; j++) { const x = j / M, v = shape(e, x, z, tm, a, b) * amp + (live ? live[j + 8] * s * .75 * Math.min(1, x * 9, (1 - x) * 9) : 0); pts.push(x0 + x * w, y0 - v); }
    c.beginPath(); c.moveTo(pts[0], pts[1]); for (let j = 2; j < pts.length; j += 2) c.lineTo(pts[j], pts[j + 1]); c.lineTo(x0 + w, y0 + H * .16); c.lineTo(x0, y0 + H * .16); c.closePath(); c.globalAlpha = 1; c.fillStyle = '#070808'; c.fill();
    c.beginPath(); c.moveTo(pts[0], pts[1]); for (let j = 2; j < pts.length; j += 2) c.lineTo(pts[j], pts[j + 1]); c.strokeStyle = i === R - 1 && lv > .05 ? '#ff5cae' : '#86e4ff'; c.globalAlpha = .14 + .86 * z * z; c.lineWidth = 1.2 + 2 * z; c.stroke(); } c.globalAlpha = 1;
}
function selNow(l) { if (!st.play) return -1; const x = l.steps[st.pat][st.step]; return x ? x.d[0] : -1; }
function frame(now) {
  requestAnimationFrame(frame); flush(); if (!S || now - last < 30) return; const dt = Math.min(.1, (now - last) / 1000); last = now; const was = st.play, wp = st.pat; try { st = JSON.parse(N.status()); } catch (e) { return; } posT = performance.now(); if (!st.lv) { st = { lv: [] }; return; }
  if (st.hits !== lastHits) { punch = Math.min(3, punch + 1.2); lastHits = st.hits; } if (st.play !== was) { const p = $('#pi'); if (p) p.setAttribute('d', st.play ? 'M3 3H17V17H3Z' : 'M4 2L18 10L4 18Z'); } if (st.pat !== wp && S.chain && st.play) { S.pat = st.pat; if (page === 1 || recipes) draw(); }
  app.querySelectorAll(page === 2 ? '.strip .f i' : '#lanes i').forEach((e, i) => { const v = Math.min(1, Math.sqrt(st.lv[i] || 0) * 1.1); e.style.transform = page === 2 ? `scaleY(${v})` : `scaleX(${v})`; });
  if (page === 1 && st.step !== lit) { app.querySelectorAll('#grid .now').forEach((e) => e.classList.remove('now')); if (st.step >= 0 && st.pat === S.pat) for (let r = 0; r < 8; r++) { const e = $(`[data-c="${r * 16 + st.step}"]`); if (e) e.classList.add('now'); } lit = st.step; }
  if (page === 0 && !over) { cv = cv || $('#lcd canvas'); if (cv) { if (L().e < 7 && (st.lv[lane] > .002 || rows.length)) { const q = N.scope().split(','); rows.unshift(q.slice(0, 120).map(Number)); if (rows.length > 24 || st.lv[lane] <= .002) rows.length = Math.min(24, st.lv[lane] <= .002 ? rows.length - 2 : 24); } picture(dt); } }
}
function fit() { scale = Math.min(innerWidth, innerHeight) / 720; app.style.transform = `scale(${scale})`; } addEventListener('resize', fit); fit();
window.onerror = (m, s, l, c) => { N.log(`${m} @${l}:${c}`); };
(function boot() { if (!N.ready()) { setTimeout(boot, 60); return; } load(clamp(parseInt(N.read('last'), 10) || 1, 1, 8)); draw(); flush(); requestAnimationFrame(frame); })();
