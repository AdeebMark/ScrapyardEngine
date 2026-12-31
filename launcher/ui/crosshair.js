// Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
// The crosshair (src/crosshair.cpp in the game). A crosshair is one line of text, "SYX1:len=10,gap=5,...". Its first half here, down to
// aim_draw, is the same as src/crosshair_draw.h and must stay so: launcher/tests/test_crosshair.py compares every pixel.
const AIM_NUMBERS = { arms: [1, 0, 6], len: [10, 1, 60], wide: [2, 1, 20], gap: [5, 0, 40], ring: [0, 0, 60], rwide: [2, 1, 20], rshape: [0, 0, 2], cuts: [0, 0, 2], dot: [0, 0, 20], edge: [1, 0, 4], alpha: [100, 10, 100], size: [48, 8, 200] };   // as delivered, from, to
const AIM_READY = {
  'Cross': 'SYX1:', 'Cross and dot': 'SYX1:len=8,gap=6,dot=3', 'Small cross': 'SYX1:len=5,gap=2', 'Closed cross': 'SYX1:len=12,gap=0',
  'Heavy cross': 'SYX1:len=9,wide=4,gap=7', 'Long lines': 'SYX1:len=30,wide=1,gap=8', 'X': 'SYX1:arms=2,len=9,wide=3,gap=5', 'T': 'SYX1:arms=3,len=10,gap=5,dot=2',
  'Three lines': 'SYX1:arms=4,len=10,wide=3,gap=6', 'Wings': 'SYX1:arms=5,len=18,gap=8,dot=3', 'Arrow': 'SYX1:arms=6,len=14,wide=3,gap=0', 'Dot': 'SYX1:arms=0,dot=5',
  'Large dot': 'SYX1:arms=0,dot=10', 'Circle': 'SYX1:arms=0,ring=18', 'Circle and dot': 'SYX1:arms=0,ring=18,dot=4', 'Circle and cross': 'SYX1:len=10,gap=14,ring=18,dot=2',
  'Broken circle': 'SYX1:arms=0,ring=20,rwide=3,cuts=1,dot=3', 'Quarters': 'SYX1:arms=0,ring=20,rwide=3,cuts=2', 'Brackets': 'SYX1:arms=0,ring=18,rwide=2,rshape=1,cuts=1,dot=3',
  'Square': 'SYX1:arms=0,ring=14,rshape=1,dot=2', 'Diamond': 'SYX1:arms=0,ring=14,rshape=2,dot=3', 'Hunter': 'SYX1:len=14,wide=2,gap=16,ring=22,cuts=2,dot=3' };
const AIM_64 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_';
const aim_fresh = () => ({ ...Object.fromEntries(Object.entries(AIM_NUMBERS).map(([k, v]) => [k, v[0]])), colour: 'FFFFFF', hit: 'FF3020', turns: true, pic: 0, px: null });
function aim_read(text) {   // a crosshair, or null
  const m = /SYX1:(\S*)/.exec(text); if (!m) return null; const d = aim_fresh();
  for (const one of m[1].split(',')) {
    if (!one) { if (m[1] === '' ) continue; return null; }
    const s = one.indexOf('='); if (s < 0) return null; const k = one.slice(0, s), v = one.slice(s + 1);
    if (k === 'colour' || k === 'hit') { if (k === 'hit' && v === 'none') d.turns = false; else if (/^[0-9a-f]{6}$/i.test(v)) d[k] = v.toUpperCase(); else return null; }
    else if (k === 'pic') {
      const p = /^(25|64)\.([\w-]+)$/.exec(v); if (!p) return null; d.pic = +p[1]; const want = d.pic * d.pic * 2; if (p[2].length !== Math.ceil(want * 4 / 3)) return null;
      d.px = new Uint8Array(want); let bits = 0, have = 0, n = 0; for (const c of p[2]) { bits = (bits << 6 | AIM_64.indexOf(c)) & 0xFFFFF; have += 6; if (have >= 8) { have -= 8; d.px[n++] = bits >> have; } } }
    else if (Object.hasOwn(AIM_NUMBERS, k)) { if (!/^\d{1,4}$/.test(v)) return null; d[k] = Math.min(Math.max(+v, AIM_NUMBERS[k][1]), AIM_NUMBERS[k][2]); }
  }
  return d;
}
function aim_code(d) {
  const o = []; for (const [k, v] of Object.entries(AIM_NUMBERS)) if (d[k] !== v[0] && (d.pic ? k === 'alpha' || k === 'size' : k !== 'size')) o.push(k + '=' + d[k]);
  if (d.colour !== 'FFFFFF') o.push('colour=' + d.colour); if (!d.turns) o.push('hit=none'); else if (d.hit !== 'FF3020') o.push('hit=' + d.hit);
  if (d.pic) { let s = '', bits = 0, have = 0; for (const b of d.px) { bits = (bits << 8 | b) & 0xFFFFF; have += 8; while (have >= 6) { have -= 6; s += AIM_64[bits >> have & 63]; } } if (have) s += AIM_64[bits << 6 - have & 63]; o.push(`pic=${d.pic}.${s}`); }
  return 'SYX1:' + o.join(',');
}
function aim_draw(d, k, on) {   // k: pixels for a length of 1; on: a target is under it. Colour times alpha, as in the game
  const turned = on && d.turns, c = parseInt(turned ? d.hit : d.colour, 16), rgb = [c >> 16 & 255, c >> 8 & 255, c & 255], alpha = d.alpha / 100, round = v => Math.floor(v + .5), MOST = 1024; let n, out;
  const put = (x, y, v, a) => { const q = (y * n + x) * 4; for (let i = 0; i < 3; i++) out[q + i] = round(v[i] * alpha); out[q + 3] = round(a * 255 * alpha); };
  if (d.pic) {
    const s = d.pic; n = Math.min(Math.max(round(d.size * k), 4), MOST); out = new Uint8ClampedArray(n * n * 4);
    for (let y = 0; y < n; y++) for (let x = 0; x < n; x++) {
      const x0 = x * s / n, x1 = (x + 1) * s / n, y0 = y * s / n, y1 = (y + 1) * s / n, sum = [0, 0, 0, 0]; let all = 0;
      for (let v = Math.floor(y0); v < s && v < y1; v++) for (let u = Math.floor(x0); u < s && u < x1; u++) {
        const part = (Math.min(x1, u + 1) - Math.max(x0, u)) * (Math.min(y1, v + 1) - Math.max(y0, v)); if (part <= 0) continue;
        const q = (v * s + u) * 2, r = (d.px[q] >> 4) * 17, g = (d.px[q] & 15) * 17, b = (d.px[q + 1] >> 4) * 17, a = (d.px[q + 1] & 15) / 15, light = Math.max(r, Math.max(g, b)) / 255; all += part;
        sum[0] += part * a * (turned ? rgb[0] * light : r); sum[1] += part * a * (turned ? rgb[1] * light : g); sum[2] += part * a * (turned ? rgb[2] * light : b); sum[3] += part * a; }
      if (all > 0) { for (let i = 0; i < 4; i++) sum[i] /= all; put(x, y, sum, sum[3]); } }
    return { n, rgba: out };
  }
  const px = (v, least) => Math.max(round(v * k), least), arms = d.arms, w = px(d.wide, 1), len = px(d.len, 1), edge = d.edge ? px(d.edge, 1) : 0, R = d.ring ? px(d.ring, 1) : 0, rw = px(d.rwide, 1), dot = d.dot ? px(d.dot, 1) : 0, cut = R * .3;
  const gap = arms === 6 && !d.gap ? -w / 2 : px(d.gap, 0), h = Math.sqrt(.5), l = Math.sqrt(.75);
  const way = [[], [[0, -1], [0, 1], [-1, 0], [1, 0]], [[-h, -h], [h, -h], [-h, h], [h, h]], [[-1, 0], [1, 0], [0, 1]], [[0, 1], [-l, -.5], [l, -.5]], [[-1, 0], [1, 0]], [[-h, h], [h, h]]][arms];
  let far = dot / 2; if (arms) far = Math.max(far, gap + len + w); if (R > 0) far = Math.max(far, (R + rw) * (d.rshape ? 1.4143 : 1)); far += edge + 1;
  const odd = (arms ? w : dot) & 1; n = Math.min(Math.ceil(far) * 2 + odd, MOST - 1 + odd); out = new Uint8ClampedArray(n * n * 4);
  const cover = s => Math.min(Math.max(.5 - s, 0), 1);
  for (let j = 0; j < n; j++) for (let i = 0; i < n; i++) {
    const x = i + .5 - n / 2, y = j + .5 - n / 2; let s = 1e9;
    for (const [a, b] of way) { const u = x * a + y * b, v = Math.abs(x * b - y * a); s = Math.min(s, Math.max(Math.max(gap - u, u - gap - len), v - w / 2)); }
    if (R > 0) { const X = Math.abs(x), Y = Math.abs(y), r = d.rshape === 1 ? Math.max(X, Y) : d.rshape === 2 ? (X + Y) * h : Math.sqrt(x * x + y * y); let q = Math.abs(r - R) - rw / 2;
      if (d.cuts === 1) q = Math.max(q, cut - Math.min(X, Y)); else if (d.cuts === 2) q = Math.max(q, cut - Math.abs(X - Y) * h); s = Math.min(s, q); }
    if (dot > 0) s = Math.min(s, Math.sqrt(x * x + y * y) - dot / 2);
    const inside = cover(s), all = edge > 0 ? Math.max(inside, cover(s - edge)) : inside; if (all <= 0) continue;
    put(i, j, [rgb[0] * inside, rgb[1] * inside, rgb[2] * inside], all); }
  return { n, rgba: out };
}
const AIM_LIKE_OWN = 'SYX1:arms=0,ring=15,cuts=1,edge=0,colour=CCCCCC';      // about what the game's own looks like, to begin a drawing with
function aim_sheet(d) {   // any crosshair on the 25 x 25 squares, to be drawn on; null: an empty sheet
  const N = 25, o = aim_fresh(); o.pic = N; o.size = 50; o.px = new Uint8Array(N * N * 2); if (!d) return o;
  o.alpha = d.alpha; o.hit = d.hit; o.turns = d.turns; if (d.pic === N) { o.size = d.size; o.px.set(d.px); return o; }
  let cell = d.size / N, s = { ...d, alpha: 100 };
  if (!d.pic) {   // a square is as wide as the lines, or a third or a fifth of it, when all fits; else the lines get as wide as a square
    const half = Math.max(d.arms ? d.gap + d.len : 0, d.ring ? (d.ring + d.rwide / 2) * (d.rshape === 2 ? 1.4143 : 1) : 0, d.dot / 2), least = half * 2 / N, line = d.arms ? d.wide : d.ring ? d.rwide : d.dot || 2;
    cell = ([2, 4, 6].includes(d.arms) ? [line / 2] /* slanted ones need small squares */ : [line / 5, line / 3, line]).find(x => x >= least && x * N >= 8) || Math.max(least, .32); s = { ...s, edge: 0, wide: Math.max(d.wide, cell), rwide: Math.max(d.rwide, cell), dot: d.dot && Math.max(d.dot, cell) }; }
  o.size = Math.min(Math.max(Math.round(cell * N), 8), 200); const k = Math.min(8, 900 / (d.pic ? d.size : Math.max(cell * N, 1))), p = aim_draw(s, k, false), M = 8, to4 = v => Math.round(Math.min(v, 255) / 17);
  for (let j = 0; j < N; j++) for (let i = 0; i < N; i++) {
    const sum = [0, 0, 0, 0]; for (let v = 0; v < M; v++) for (let u = 0; u < M; u++) { const x = Math.floor(p.n / 2 + (i - N / 2 + (u + .5) / M) * cell * k), y = Math.floor(p.n / 2 + (j - N / 2 + (v + .5) / M) * cell * k); if (x >= 0 && y >= 0 && x < p.n && y < p.n) for (let c = 0; c < 4; c++) sum[c] += p.rgba[(y * p.n + x) * 4 + c]; }
    const a = sum[3] / 255 / M / M, full = d.pic ? to4(a * 255) : a > .42 ? 15 : 0, q = (j * N + i) * 2; if (!full) continue;
    const [r, g, b] = sum.map(v => to4(v / sum[3] * 255)); o.px[q] = r << 4 | g; o.px[q + 1] = b << 4 | full; }
  return o;
}
// ---- the page's part ----
function aim_put(c, d, x, y, k, on) {   // onto a canvas, its middle at x, y
  const p = aim_draw(d, k, on), t = document.createElement('canvas'); t.width = t.height = p.n; const im = new ImageData(p.n, p.n);
  for (let i = 0; i < p.rgba.length; i += 4) { const a = p.rgba[i + 3]; im.data[i + 3] = a; if (a) for (let j = 0; j < 3; j++) im.data[i + j] = p.rgba[i + j] * 255 / a; }
  t.getContext('2d').putImageData(im, 0, 0); c.drawImage(t, Math.floor(x - p.n / 2 + .5), Math.floor(y - p.n / 2 + .5));
}
function aim_own(c, x, y, k, on) {      // the game's own, roughly: a split ring, red on a target
  c.strokeStyle = on ? '#d8362a' : '#c4c8cc'; c.lineWidth = 2 * k; for (const a of [.12, .62, 1.12, 1.62]) { c.beginPath(); c.arc(x, y, 15 * k, Math.PI * a, Math.PI * (a + .26)); c.stroke(); }
}
function aim_ground(c, W, H) { const g = c.createLinearGradient(0, 0, 0, H); g.addColorStop(0, '#5a7288'); g.addColorStop(.5, '#a9835f'); g.addColorStop(.51, '#4b463f'); g.addColorStop(1, '#23211f'); c.fillStyle = g; c.fillRect(0, 0, W, H); }
const aim_percent = () => { const v = parseInt(val('TM_CROSSHAIR_SIZE', '100'), 10); return Number.isFinite(v) ? Math.min(Math.max(v, 50), 300) : 100; };
let aim_files = null;
const aim_now = () => { const n = val('TM_CROSSHAIR', ''); if (!n) return null; const text = AIM_READY[n] ?? (aim_files || []).find(x => x.name === n)?.text; return text === undefined ? null : aim_read(text); };
async function aim_picture(file) {      // any picture the browser can read -> 64 x 64, its middle stays the middle
  const b = await createImageBitmap(file), S = 256, one = document.createElement('canvas'); one.width = one.height = S; const c = one.getContext('2d', { willReadFrequently: true }), f = S / Math.max(b.width, b.height), w = b.width * f, h2 = b.height * f;
  c.drawImage(b, (S - w) / 2, (S - h2) / 2, w, h2); const im = c.getImageData(0, 0, S, S), p = im.data, L = Math.ceil((S - w) / 2), T0 = Math.ceil((S - h2) / 2), R = S - 1 - L, B = S - 1 - T0, at = (x, y) => (y * S + x) * 4;
  const corners = [at(L, T0), at(R, T0), at(L, B), at(R, B)], first = corners[0], off = (i, j) => Math.max(Math.abs(p[i] - p[j]), Math.abs(p[i + 1] - p[j + 1]), Math.abs(p[i + 2] - p[j + 2]));
  if (corners.every(i => p[i + 3] > 250 && off(i, first) < 24)) { const back = [p[first], p[first + 1], p[first + 2]];      // no see-through ground: the colour of the corners becomes one
    for (let i = 0; i < p.length; i += 4) { const far = Math.max(Math.abs(p[i] - back[0]), Math.abs(p[i + 1] - back[1]), Math.abs(p[i + 2] - back[2])); p[i + 3] = p[i + 3] * Math.min(Math.max((far - 16) / 48, 0), 1); } c.putImageData(im, 0, 0); }
  let half = 0; for (let y = 0; y < S; y++) for (let x = 0; x < S; x++) if (p[at(x, y) + 3] > 12) half = Math.max(half, Math.abs(x + .5 - S / 2) + .5, Math.abs(y + .5 - S / 2) + .5); if (!half) return null;
  const two = document.createElement('canvas'); two.width = two.height = 64; const c2 = two.getContext('2d'); c2.imageSmoothingQuality = 'high'; c2.drawImage(one, S / 2 - half, S / 2 - half, half * 2, half * 2, 0, 0, 64, 64);
  const q = c2.getImageData(0, 0, 64, 64).data, d = aim_fresh(), to4 = v => Math.round(v / 17); d.pic = 64; d.px = new Uint8Array(64 * 64 * 2);
  for (let i = 0; i < 64 * 64; i++) { d.px[i * 2] = to4(q[i * 4]) << 4 | to4(q[i * 4 + 1]); d.px[i * 2 + 1] = to4(q[i * 4 + 2]) << 4 | to4(q[i * 4 + 3]); } return d;
}
function aim_part(changed) {            // the part of the page HUD; changed(): its preview is out of date
  const t = T.crosshair, box = h('div', { className: 'stack' }); let on = false, start = null /* what a new drawing begins with, while that is being chosen */, tool = { colour: '#ffffff', wipe: false, lr: true, ud: true }, timer = 0, saving = Promise.resolve(), flush = null;
  const use = async n => { await done(); if (n) await set('TM_CROSSHAIR', n); else await unset('TM_CROSSHAIR'); draw(); changed(); };
  const done = async () => { if (flush) flush(); await saving; };
  const free = n => { n = n.replace(/[^A-Za-z0-9 _-]/g, '').trim().slice(0, 28) || t.fresh_name; const taken = x => Object.keys(AIM_READY).concat(aim_files.map(y => y.name)).some(y => y.toLowerCase() === x.toLowerCase()); let k = n; for (let i = 2; taken(k); i++) k = `${n} ${i}`; return k; };
  const make = async (n, d) => { await done(); n = free(n); const l = await act('crosshair_save', n, aim_code(d), 'new'); if (l) { aim_files = l; start = null; await use(n); } };
  const tile = (name, d, go_on, now, look = '') => { const c = h('canvas', { 'aria-hidden': 'true' }), x = c.getContext('2d'); c.width = c.height = 120; if (look !== 'new') aim_ground(x, 120, 120); if (d) aim_put(x, d, 60, 60, 1.3, false); else if (d === null) aim_own(x, 60, 60, 1.3, false); else if (look === 'new') { x.strokeStyle = '#1a0a02'; x.lineWidth = 9; x.beginPath(); x.moveTo(60, 30); x.lineTo(60, 90); x.moveTo(30, 60); x.lineTo(90, 60); x.stroke(); }
    return h('button', { className: 'scene aim ' + look, 'aria-pressed': !!now, onclick: go_on }, c, h('span', {}, name)); };
  function editor(a) {
    const d = aim_read(a.text); if (!d) return [h('div', { className: 'small bad' }, t.damaged), row([a.name], btn(t.remove, () => remove(a)))];
    const store = () => { clearTimeout(timer); timer = 0; flush = null; a.text = aim_code(d); const text = a.text; saving = saving.then(() => act('crosshair_save', a.name, text)); };
    const touched = () => { a.live = d; paint(); changed(d); clearTimeout(timer); flush = store; timer = setTimeout(store, 250); };
    const slider = (k, unit = '') => { const [, lo, hi] = AIM_NUMBERS[k], out = h('output', { className: 'small' }), say = () => { out.textContent = d[k] ? d[k] + unit : t.off; }, r = h('input', { type: 'range', min: lo, max: hi, step: 1, 'aria-label': t.names[k], oninput: () => { d[k] = +r.value; say(); touched(); } }); r.value = d[k]; say(); return h('div', { className: 'slide' }, h('div', {}, t.names[k]), r, out); };
    const list = (k, back) => choice([t.names[k]], t.lists[k].map((x, i) => [String(i), x]), String(d[k]), v => { d[k] = +v; touched(); if (back) { store(); draw(); } });
    const tint = (k, name) => { const c = h('input', { type: 'color', value: '#' + d[k].toLowerCase(), 'aria-label': name, oninput: () => { d[k] = c.value.slice(1).toUpperCase(); touched(); } }); return h('div', { className: 'slide' }, h('div', {}, name), c); };
    const turns = flip(t.turns, d.turns, v => { d.turns = v; touched(); store(); draw(); }), hit = d.turns ? tint('hit', t.hit) : null;
    if (d.pic) return [...(d.pic === 25 ? grid(d, touched) : [h('div', { className: 'small' }, t.pic_sub)]), slider('size'), slider('alpha', '%'), turns, hit, foot(a)];
    return [list('arms', true), d.arms ? [slider('len'), slider('wide'), slider('gap')] : null, slider('ring'), d.ring ? [slider('rwide'), list('rshape'), list('cuts')] : null, d.ring ? null : btn(t.ring_on, () => { d.ring = 18; touched(); store(); draw(); }), slider('dot'), slider('edge'), slider('alpha', '%'), tint('colour', t.colour), turns, hit, foot(a)].flat();
  }
  function grid(d, touched) {
    const N = 25, Z = 16, c = h('canvas', { className: 'grid', role: 'img', 'aria-label': t.grid }), x = c.getContext('2d'); c.width = c.height = N * Z; let last = null;
    const show_all = () => { for (let j = 0; j < N; j++) for (let i = 0; i < N; i++) { x.fillStyle = (i + j) % 2 ? '#2b3036' : '#343a41'; x.fillRect(i * Z, j * Z, Z, Z); const q = (j * N + i) * 2, a = d.px[q + 1] & 15; if (a) { x.fillStyle = `rgba(${(d.px[q] >> 4) * 17},${(d.px[q] & 15) * 17},${(d.px[q + 1] >> 4) * 17},${a / 15})`; x.fillRect(i * Z, j * Z, Z, Z); } }
      x.strokeStyle = '#ff8a24'; x.lineWidth = 1; x.strokeRect(12 * Z + .5, 12 * Z + .5, Z - 1, Z - 1); };
    const dot = (i, j) => { const v = parseInt(tool.colour.slice(1), 16), to4 = y => Math.round((y & 255) / 17), set1 = (a, b) => { if (a < 0 || b < 0 || a >= N || b >= N) return; const q = (b * N + a) * 2; d.px[q] = tool.wipe ? 0 : to4(v >> 16) << 4 | to4(v >> 8); d.px[q + 1] = tool.wipe ? 0 : to4(v) << 4 | 15; };
      for (const a of tool.lr ? [i, N - 1 - i] : [i]) for (const b of tool.ud ? [j, N - 1 - j] : [j]) set1(a, b); };
    const at = e => { const r = c.getBoundingClientRect(); return [Math.floor((e.clientX - r.left - c.clientLeft) / c.clientWidth * N), Math.floor((e.clientY - r.top - c.clientTop) / c.clientHeight * N)]; };
    const go = e => { const [i, j] = at(e), [a, b] = last || [i, j], n = Math.max(Math.abs(i - a), Math.abs(j - b), 1); for (let s = 0; s <= n; s++) dot(Math.round(a + (i - a) * s / n), Math.round(b + (j - b) * s / n)); last = [i, j]; show_all(); touched(); };
    c.addEventListener('pointerdown', e => { if (e.button) return; c.setPointerCapture(e.pointerId); last = null; go(e); }); c.addEventListener('pointermove', e => { if (last) go(e); }); for (const n of ['pointerup', 'pointercancel']) c.addEventListener(n, () => { last = null; }); show_all();
    const pen = h('input', { type: 'color', value: tool.colour, 'aria-label': t.pen, oninput: () => { tool.colour = pen.value; tool.wipe = false; rub.setAttribute('aria-checked', false); } }), wipe = flip(t.wipe, tool.wipe, v => { tool.wipe = v; }), rub = wipe.querySelector('[role=switch]');
    return [h('div', { className: 'small' }, t.grid_sub), c, h('div', { className: 'slide' }, h('div', {}, t.pen), pen, btn(t.clear, () => { d.px.fill(0); show_all(); touched(); })), wipe, flip(t.lr, tool.lr, v => { tool.lr = v; }), flip(t.ud, tool.ud, v => { tool.ud = v; })];
  }
  const share = (name, text) => act('copy', `${name} ${text}`).then(ok => { if (ok) toast(t.copied); });
  const remove = async a => { if (!await dialog(t.remove, t.remove_ask(a.name), t.remove)) return; clearTimeout(timer); flush = null; await saving; const l = await act('crosshair_delete', a.name); if (l) { aim_files = l; await use(''); } };
  const foot = a => row([a.name, t.saved], btn(t.share, async () => { await done(); share(a.name, a.text); }), btn(t.remove, () => remove(a)));
  let paint = () => {};
  function draw() {
    if (!aim_files) return; const now = val('TM_CROSSHAIR', ''), mine = aim_files.find(x => x.name === now), ready = AIM_READY[now], view = h('canvas', { className: 'view', role: 'img', 'aria-label': t.preview }), live = () => mine && mine.live || aim_now();
    paint = () => { const W = view.width = 640, H = view.height = 360, c = view.getContext('2d'), k = aim_percent() / 100 * 1.5; aim_ground(c, W, H); c.fillStyle = '#0b0c0e'; c.beginPath(); c.roundRect(270, 190, 100, 44, 9); c.roundRect(288, 168, 64, 34, 8); c.fill(); const d = live(); if (d) aim_put(c, d, W / 2, H / 2, k, on); else aim_own(c, W / 2, H / 2, 1.5, on); }; paint();
    const out = h('output', { className: 'small' }), say = v => { out.textContent = v + '%'; }, size = h('input', { type: 'range', min: 50, max: 300, step: 5, 'aria-label': t.size, oninput: () => { S.settings.TM_CROSSHAIR_SIZE = size.value; say(size.value); paint(); changed(); }, onchange: () => size.value === '100' ? unset('TM_CROSSHAIR_SIZE') : set('TM_CROSSHAIR_SIZE', size.value) }); size.value = aim_percent(); say(size.value);
    const pick = h('input', { type: 'file', accept: 'image/png,image/webp,image/jpeg,image/bmp,image/gif', hidden: true, onchange: async () => { const f = pick.files[0]; if (!f) return; let d = null; try { d = await aim_picture(f); } catch { /* not a picture */ } if (d) await make(f.name.replace(/\.[^.]*$/, ''), d); else toast(t.bad_picture, true); } });
    const paste = async () => { const text = await dialog(t.paste, t.paste_sub, t.paste_button, '', 12000); if (!text) return; const d = aim_read(text); if (d) await make(text.slice(0, text.indexOf('SYX1:')).trim() || t.paste_name, d); else toast(t.bad_code, true); };
    if (start) {   // step one of a new one: what it begins with
      const base = (name, text, id, shown = name) => tile(shown, text === null ? null : text ? aim_read(text) || undefined : undefined, () => { start = { id, name, text }; draw(); }, start.id === id);
      const begin = async () => { const s = start, d = s.text === null ? aim_read(AIM_LIKE_OWN) : s.text ? aim_read(s.text) : null; await make(s.text ? t.copy_name(s.name.replace(/^My /, '')) : t.drawn_name, aim_sheet(d)); const g = box.querySelector('.grid'); if (g) g.closest('.card').scrollIntoView({ block: 'start' }); };
      box.replaceChildren(h('section', { className: 'card' }, h('h2', {}, t.begin), h('div', { className: 'small' }, t.begin_sub), h('div', { className: 'scenes aims' }, base(t.own, null, 'own'), base(t.empty, '', 'empty'), Object.entries(AIM_READY).map(([n, x]) => base(n, x, 'r ' + n, named(n))), aim_files.filter(x => aim_read(x.text)).map(x => base(x.name, x.text, 'f ' + x.name))),
        row([named(start.name), t.begin_row], btn(t.cancel, () => { start = null; draw(); }), btn(t.begin_button, begin, true)))); return; }
    box.replaceChildren(h('section', { className: 'card' }, h('h2', {}, t.title), h('div', { className: 'small' }, t.sub), h('div', { className: 'scenes aims' }, tile(t.own, null, () => use(''), !now), Object.entries(AIM_READY).map(([n, x]) => tile(named(n), aim_read(x), () => use(n), n === now)), aim_files.map(x => tile(x.name, aim_read(x.text) || undefined, () => use(x.name), x.name === now)), tile(t.blank, undefined, async () => { await done(); start = { id: 'own', name: t.own, text: null }; draw(); box.scrollIntoView({ block: 'start' }); }, false, 'new')),
        row(t.more, btn(t.import, () => pick.click()), btn(t.paste, paste), pick)),
      h('div', { className: 'two' }, h('section', { className: 'card' }, h('h2', {}, now && !live() ? t.gone(now) : ready ? named(now) : now || t.own), view, flip(t.on, on, v => { on = v; paint(); }), now ? h('div', { className: 'slide' }, h('div', {}, t.size), size, out) : null, h('div', { className: 'small' }, t.where)),
        card(t.change, mine ? editor(mine) : [h('div', { className: 'small' }, ready !== undefined ? t.ready_sub : t.own_sub), ready !== undefined ? row(t.copy, btn(t.copy_button, () => make(t.copy_name(now), aim_read(ready)))) : null, ready !== undefined ? row(t.share_row, btn(t.share, () => share(now, ready))) : null])));
  }
  if (aim_files) draw(); act('crosshairs').then(l => { if (l) { aim_files = l; draw(); changed(); } });
  return box;
}
