// Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
'use strict';
// My Arena: the map from above. Objects, pick-ups and start places are dragged; the changes are the lines move=, pickup= and start=
// of the design (src/arena_map.h). The pictures of the ground and of every thing are made on this PC from the player's own files
// (launcher/map_plan.cpp); until they are there, streets are lines and things are squares.
const EDIT_LONGEST = 4000, EDIT_NUMBERS = { move: 4, pickup: 4, start: 3 };
function edits_read(kind, text) {      // Map id -> numbers, or null when a part is damaged (as arena_map::parse)
  const out = new Map(); if (!text) return out; if (text.length > EDIT_LONGEST) return null;
  for (const part of text.split(',')) {
    const [id, ...v] = part.split(':'); if (!/^\d{1,4}$/.test(id) || out.has(+id) || v.length !== EDIT_NUMBERS[kind] || !v.every(x => /^-?\d+(\.\d+)?$/.test(x) && Math.abs(+x) <= 20000)) return null;
    if (kind === 'pickup' && !(Number.isInteger(+v[3]) && +v[3] >= 0 && +v[3] <= 17)) return null; out.set(+id, v.map(Number)); }
  return out;
}
const edits_text = all => [...all].map(([id, v]) => [id, ...v.map(x => +(+x).toFixed(2) || 0)].join(':')).join(',');
const map_changes = d => MAP_KEYS.reduce((n, k) => n + (edits_read(k, d[k] ?? '')?.size ?? 0), 0);
// the ground at a place, as high as the nearest way points say
function ground_at(ways, x, y, z = null) {
  let sum = 0, by = 0; const near = ways.map(w => [Math.hypot(w[0] - x, w[1] - y) + (z === null ? 0 : 3 * Math.abs(w[2] - z)), w[2]]).sort((a, b) => a[0] - b[0]).slice(0, 3);
  for (const [r, up] of near) { const k = 1 / (r * r + 1); sum += k * up; by += k; } return by ? sum / by : 0;
}

function map_editor(d, changed, closed) {
  const t = T.arena.edit, all = Object.fromEntries(MAP_KEYS.map(k => [k, edits_read(k, d[k] ?? '') ?? new Map()]));
  let m = null, pics = null, order = [], sel = null, view = null, drag = null, waiting = true, sized = false, undo = [], shown = { move: true, pickup: true, start: true }, raf = 0;
  const c = h('canvas', { className: 'mapview', tabIndex: 0, 'aria-label': t.title }), side = h('div', { className: 'mapside' }), g = c.getContext('2d');
  const box = h('dialog', { className: 'mapedit', onclose: () => { cancelAnimationFrame(raf); watch.disconnect(); box.remove(); closed(); } },
    h('div', { className: 'maphead' }, h('h2', {}, `${t.title}: ${T.arena.maps[d.map]}`), h('span', { className: 'small' }, t.help), btn(t.undo, () => back()), btn(t.done, () => box.close(), true)), h('div', { className: 'mapbody' }, c, side));
  // where a thing is now: x, y, z, and what else it has
  const own = { move: () => m.objects, pickup: () => m.pickups, start: () => m.ways }, there = { move: function* () { for (const [i, o] of m.objects.entries()) if (!o[4] || all.move.has(i)) yield i; }, pickup: () => m.pickups.keys(), start: function* () { for (const [i, w] of m.ways.entries()) if (w[3] === 1 || w[3] === 2) yield i; } };
  const now = (k, i) => { const o = own[k]()[i], e = all[k].get(i); return k === 'move' ? e ? [o[0] + e[0], o[1] + e[1], o[2] + e[2]] : o : e ?? o; };
  const size = (k, i) => k === 'move' ? Math.min(m.objects[i][3], 160) : 0;
  const keep = () => { for (const k of MAP_KEYS) if (all[k].size) d[k] = edits_text(all[k]); else delete d[k]; changed(); };
  const remember = () => { undo.push(MAP_KEYS.map(k => new Map([...all[k]].map(([i, v]) => [i, [...v]])))); if (undo.length > 100) undo.shift(); };
  const back = () => { const was = undo.pop(); if (!was) return; MAP_KEYS.forEach((k, i) => { all[k] = was[i]; }); keep(); panel(); paint(); };
  function put(k, i, v) {      // v: the numbers of the line, null: as the map has it
    const old = all[k].get(i); if (v) all[k].set(i, v); else all[k].delete(i);
    if (v && edits_text(all[k]).length > EDIT_LONGEST) { if (old) all[k].set(i, old); else all[k].delete(i); toast(t.full, true); return false; } return true; }
  function carry(k, i, x, y) {      // to another place, on the ground there
    const o = own[k]()[i], e = all[k].get(i), z0 = now(k, i)[2], p = now(k, i), z = z0 + ground_at(m.ways, x, y, p[2]) - ground_at(m.ways, p[0], p[1], p[2]);
    return put(k, i, k === 'move' ? [x - o[0], y - o[1], z - o[2], e?.[3] ?? 0] : k === 'pickup' ? [x, y, z, e?.[3] ?? o[3]] : [x, y, z]); }

  const X = x => (x - view.x) * view.k + c.width / 2, Y = y => c.height / 2 - (y - view.y) * view.k, back_x = px => (px - c.width / 2) / view.k + view.x, back_y = py => view.y - (py - c.height / 2) / view.k;
  function fit() { const xs = m.ways.map(w => w[0]), ys = m.ways.map(w => w[1]), a = Math.min(...xs), b = Math.max(...xs), e = Math.min(...ys), f = Math.max(...ys); view = { x: (a + b) / 2, y: (e + f) / 2, k: .92 * Math.min(c.width / (b - a + 1), c.height / (f - e + 1)) }; }
  // a thing's own picture: where it lies in the sheet, w, h, its left upper corner from the thing's place, pixels a unit, then the same from the side
  const shape = i => { const s = pics?.things[i]; return s?.length ? s : null; }, by_size = () => order.filter(i => !m.objects[i][4] || all.move.has(i));
  function stamp(i, p, turn, alpha, frame) {
    const [sx, sy, w, hh, ox, oy, s] = shape(i), k = view.k, one = devicePixelRatio || 1, a = [ox * k, -oy * k, w / s * k, hh / s * k];
    g.save(); g.translate(X(p[0]), Y(p[1])); g.rotate(-turn * Math.PI / 180); g.globalAlpha = alpha; g.drawImage(pics.above, sx, sy, w, hh, ...a); g.globalAlpha = 1;
    if (frame) { const q = 3 * one; for (const [colour, wide] of [['#000a', 4], [frame, 2]]) { g.strokeStyle = colour; g.lineWidth = wide * one; g.strokeRect(a[0] - q, a[1] - q, a[2] + 2 * q, a[3] + 2 * q); } } g.restore(); }
  const probe = h('canvas', { width: 5, height: 5 }).getContext('2d', { willReadFrequently: true });
  function on_shape(i, px, py) {      // how large the thing under the pointer is, or 0
    const [sx, sy, w, hh, ox, oy, s] = shape(i), p = now('move', i), k = view.k, one = devicePixelRatio || 1, r = (all.move.get(i)?.[3] ?? 0) * Math.PI / 180, dx = px - X(p[0]), dy = py - Y(p[1]);
    const x = ((dx * Math.cos(r) - dy * Math.sin(r)) / k - ox) * s, y = ((dx * Math.sin(r) + dy * Math.cos(r)) / k + oy) * s, near = 4 * one * s / k; if (x < -near || y < -near || x > w + near || y > hh + near) return 0;
    const size = Math.max(w, hh) / s * k; if (size > 24 * one) { const a = Math.max(0, x - near), b = Math.max(0, y - near), e = Math.min(w, x + near) - a, f = Math.min(hh, y + near) - b; if (e <= 0 || f <= 0) return 0; probe.clearRect(0, 0, 5, 5); probe.drawImage(pics.above, sx + a, sy + b, e, f, 0, 0, 5, 5); if (!probe.getImageData(0, 0, 5, 5).data.some((v, n) => n % 4 === 3 && v > 40)) return 0; }
    return Math.max(size, 1); }
  const paint = () => { raf ||= requestAnimationFrame(draw); };
  function draw() {
    raf = 0; if (!m || !view) return; const W = c.width, H = c.height, k = view.k, one = devicePixelRatio || 1;
    g.fillStyle = '#0d1012'; g.fillRect(0, 0, W, H);
    g.imageSmoothingQuality = 'medium'; if (pics) { const [x0, y1, s, w, hh] = pics.ground; g.drawImage(pics.below, X(x0), Y(y1), w / s * k, hh / s * k); }
    g.lineCap = 'round'; g.lineJoin = 'round'; if (!pics)      // the ways the opponents drive: the streets of the map
    for (const [colour, wide] of [['#2b3137', 34], ['#3a4249', 26]]) { g.strokeStyle = colour; g.lineWidth = Math.max(2 * one, wide * k); g.beginPath(); for (const w of m.ways) for (const n of w.slice(4)) { const q = m.ways[n]; if (q && Math.hypot(q[0] - w[0], q[1] - w[1]) < 900) { g.moveTo(X(w[0]), Y(w[1])); g.lineTo(X(q[0]), Y(q[1])); } } g.stroke(); }
    const far = (x, y, r) => X(x) + r < 0 || X(x) - r > W || Y(y) + r < 0 || Y(y) - r > H;
    if (pics) for (const i of by_size()) if (shape(i)) {
      const p = now('move', i), e = all.move.get(i), on = sel?.k === 'move' && sel.i === i, r = Math.hypot(shape(i)[2], shape(i)[3]) / shape(i)[6] * k + Math.hypot(shape(i)[4], shape(i)[5]) * k, o = m.objects[i];
      if (e && !far(o[0], o[1], r)) stamp(i, o, 0, .28); if (e) { g.strokeStyle = '#ff8a24'; g.lineWidth = 1.5 * one; g.setLineDash([5 * one, 5 * one]); g.beginPath(); g.moveTo(X(o[0]), Y(o[1])); g.lineTo(X(p[0]), Y(p[1])); g.stroke(); g.setLineDash([]); }
      if (!far(p[0], p[1], r)) stamp(i, p, e?.[3] ?? 0, shown.move ? 1 : .55, !shown.move ? null : on ? '#fff' : e ? '#ff8a24' : null); }
    if (shown.move) for (const i of there.move()) { if (shape(i)) continue;
      const p = now('move', i), r = Math.max(3 * one, size('move', i) * k * .6), e = all.move.get(i), on = sel?.k === 'move' && sel.i === i; if (far(p[0], p[1], r)) continue;
      if (e) { const o = m.objects[i]; g.strokeStyle = '#ff8a2488'; g.lineWidth = one; g.setLineDash([5 * one, 5 * one]); g.beginPath(); g.moveTo(X(o[0]), Y(o[1])); g.lineTo(X(p[0]), Y(p[1])); g.stroke(); g.beginPath(); g.arc(X(o[0]), Y(o[1]), r, 0, 7); g.stroke(); g.setLineDash([]); }
      g.save(); g.translate(X(p[0]), Y(p[1])); g.rotate(-(e?.[3] ?? 0) * Math.PI / 180); g.fillStyle = on ? '#ffc857cc' : e ? '#ff8a24aa' : '#7b8791aa'; g.strokeStyle = on ? '#fff' : '#000a'; g.lineWidth = one; g.beginPath(); g.rect(-r * .75, -r * .75, r * 1.5, r * 1.5); g.fill(); g.stroke(); if (on || e) { g.beginPath(); g.moveTo(0, 0); g.lineTo(0, -r * .75); g.stroke(); } g.restore(); }
    const dot = (kind, i, r) => { const p = now(kind, i), on = sel?.k === kind && sel.i === i, e = all[kind].has(i); if (far(p[0], p[1], r)) return;
      if (e) { const o = own[kind]()[i]; g.strokeStyle = '#ffffff55'; g.lineWidth = one; g.setLineDash([4 * one, 4 * one]); g.beginPath(); g.moveTo(X(o[0]), Y(o[1])); g.lineTo(X(p[0]), Y(p[1])); g.stroke(); g.setLineDash([]); }
      g.fillStyle = kind === 'pickup' ? `hsl(${(all.pickup.get(i)?.[3] ?? m.pickups[i][3]) * 137 % 360} 75% 60%)` : m.ways[i][3] === 1 ? '#4db2ff' : '#ff5a4d'; g.strokeStyle = on ? '#fff' : e ? '#ffc857' : '#000'; g.lineWidth = (on || e ? 2 : 1) * one; g.beginPath();
      if (kind === 'pickup') g.arc(X(p[0]), Y(p[1]), r, 0, 7); else { g.moveTo(X(p[0]), Y(p[1]) - 1.4 * r); g.lineTo(X(p[0]) + 1.2 * r, Y(p[1]) + r); g.lineTo(X(p[0]) - 1.2 * r, Y(p[1]) + r); g.closePath(); } g.fill(); g.stroke(); };
    const r = Math.min(9, Math.max(3.5, 14 * k)) * one; if (shown.pickup) for (const i of there.pickup()) dot('pickup', i, r); if (shown.start) for (const i of there.start()) dot('start', i, r * 1.15);
  }
  function hit(px, py) {      // what is under the pointer: the small things first, then the smallest object
    let best = null, least = 13 * (devicePixelRatio || 1);
    for (const k of ['start', 'pickup']) if (shown[k]) for (const i of there[k]()) { const p = now(k, i), r = Math.hypot(X(p[0]) - px, Y(p[1]) - py); if (r < least) { least = r; best = { k, i }; } }
    if (best || !shown.move) return best; let small = Infinity;
    for (const i of there.move()) { if (shape(i)) { const r = on_shape(i, px, py); if (r && r < small) { small = r; best = { k: 'move', i }; } continue; }
      const p = now('move', i), r = Math.max(6 * (devicePixelRatio || 1), size('move', i) * view.k * .6); if (Math.hypot(X(p[0]) - px, Y(p[1]) - py) < r && r < small) { small = r; best = { k: 'move', i }; } } return best;
  }
  function number(words, v, step, go_on) { const f = h('input', { type: 'number', step, value: +v.toFixed(1), 'aria-label': words, onchange: () => { const x = +f.value; if (f.value !== '' && Math.abs(x) <= 20000) { remember(); go_on(x); keep(); panel(); paint(); } else f.value = +v.toFixed(1); } }); return h('label', { className: 'slide' }, h('div', {}, words), f); }
  function panel() {
    const kinds = MAP_KEYS.map(k => flip([t.kinds[k], `${[...there[k]()].length} · ${t.count(all[k].size)}`], shown[k], on => { shown[k] = on; if (!on && sel?.k === k) sel = null; panel(); paint(); })); let thing = h('div', { className: 'small' }, t.pick);
    if (sel) {
      const { k, i } = sel, p = now(k, i), e = all[k].get(i), o = own[k]()[i], at = (n, x) => { const q = [p[0], p[1], p[2]]; q[n] = x; put(k, i, k === 'move' ? [q[0] - o[0], q[1] - o[1], q[2] - o[2], e?.[3] ?? 0] : k === 'pickup' ? [...q, e?.[3] ?? o[3]] : q); };
      const s = k === 'move' && shape(i), look = s && s.length > 7 ? h('canvas', { className: 'maplook', width: 208, height: 208, role: 'img', 'aria-label': `${t.one[k]} ${i}` }) : null;
      if (look) look.getContext('2d').drawImage(pics.side, s[7], s[8], s[9], s[10], (208 - s[9]) / 2, (208 - s[10]) / 2, s[9], s[10]);
      thing = h('div', {}, h('h2', {}, `${k === 'start' ? t.starts[o[3]] : t.one[k]} ${i}`), look, number('X', p[0], 5, x => at(0, x)), number('Y', p[1], 5, x => at(1, x)), number(t.up, p[2], 1, x => at(2, x)),
        k === 'move' ? number(t.turn, e?.[3] ?? 0, 15, x => put(k, i, [e?.[0] ?? 0, e?.[1] ?? 0, e?.[2] ?? 0, x])) : null, k === 'move' ? h('div', { className: 'small' }, t.radius(Math.round(o[3]))) : null,
        k === 'pickup' ? h('label', { className: 'slide' }, h('div', {}, t.type), h('select', { onchange: x => { remember(); put(k, i, [p[0], p[1], p[2], +x.target.value]); keep(); panel(); paint(); } }, t.types.map((n, v) => h('option', { value: v, selected: v === (e?.[3] ?? o[3]) }, n)))) : null,
        e ? btn(t.reset, () => { remember(); put(k, i, null); keep(); panel(); paint(); }) : null); }
    side.replaceChildren(...kinds, ...waiting ? [h('div', { className: 'small' }, t.drawing)] : [], h('section', { className: 'card' }, thing), h('div', { className: 'small' }, t.note), btn(t.reset_all, async () => { if (!map_changes(d) || !await dialog(t.reset_all, t.reset_ask, t.reset_all)) return; remember(); for (const k of MAP_KEYS) all[k].clear(); keep(); panel(); paint(); }));
  }
  const at = e => { const r = c.getBoundingClientRect(); return [(e.clientX - r.left) * c.width / r.width, (e.clientY - r.top) * c.height / r.height]; };
  c.addEventListener('pointerdown', e => { if (!m || !view || e.button > 2) return; const [x, y] = at(e), over = e.button === 0 ? hit(x, y) : null; c.setPointerCapture(e.pointerId); if (e.button === 0) { sel = over; panel(); }
    drag = over ? { x, y, from: now(over.k, over.i).slice(0, 2), moved: false } : { x, y, pan: [view.x, view.y] }; paint(); });
  c.addEventListener('pointermove', e => { if (!drag) { if (view && m) c.style.cursor = hit(...at(e)) ? 'grab' : ''; return; } const [x, y] = at(e);
    if (drag.pan) { view.x = drag.pan[0] - (x - drag.x) / view.k; view.y = drag.pan[1] + (y - drag.y) / view.k; }
    else if (drag.moved || Math.hypot(x - drag.x, y - drag.y) > 4) { if (!drag.moved) { remember(); drag.moved = true; drag.was = all[sel.k].get(sel.i); } if (drag.was) all[sel.k].set(sel.i, drag.was); else all[sel.k].delete(sel.i); if (!carry(sel.k, sel.i, drag.from[0] + (x - drag.x) / view.k, drag.from[1] - (y - drag.y) / view.k)) { drag = null; panel(); } } paint(); });
  const drop = () => { if (drag?.moved) { keep(); panel(); } drag = null; }; c.addEventListener('pointerup', drop); c.addEventListener('pointercancel', drop); c.addEventListener('contextmenu', e => e.preventDefault());
  c.addEventListener('wheel', e => { e.preventDefault(); if (!m || !view) return; const [x, y] = at(e), wx = back_x(x), wy = back_y(y); view.k = Math.min(20, Math.max(.02, view.k * Math.exp(-e.deltaY * .0015))); view.x = wx - (x - c.width / 2) / view.k; view.y = wy + (y - c.height / 2) / view.k; paint(); }, { passive: false });
  box.addEventListener('keydown', e => {
    if (e.ctrlKey && e.key.toLowerCase() === 'z') { e.preventDefault(); return back(); } if (e.target !== c || !sel) return;
    const step = e.shiftKey ? 1 : 10, by = { ArrowLeft: [-step, 0], ArrowRight: [step, 0], ArrowUp: [0, step], ArrowDown: [0, -step] }[e.key], p = now(sel.k, sel.i);
    if (by) { e.preventDefault(); remember(); carry(sel.k, sel.i, p[0] + by[0], p[1] + by[1]); }
    else if ((e.key === 'q' || e.key === 'e') && sel.k === 'move') { remember(); const v = all.move.get(sel.i) ?? [0, 0, 0, 0]; put('move', sel.i, [v[0], v[1], v[2], ((v[3] + (e.key === 'q' ? step === 10 ? 15 : 1 : step === 10 ? -15 : -1)) % 360 + 360) % 360]); }
    else if (e.key === 'Delete') { remember(); put(sel.k, sel.i, null); } else return; keep(); panel(); paint(); });
  const watch = new ResizeObserver(() => { const r = c.getBoundingClientRect(), by = devicePixelRatio || 1; if (r.width < 9) return; c.width = Math.round(r.width * by); c.height = Math.round(r.height * by); if (m && (!view || !sized)) fit(); sized = true; paint(); });
  document.body.append(box); box.showModal(); watch.observe(c); side.append(h('div', { className: 'small' }, t.reading));
  act('arena_places', d.map).then(p => { if (!p) return box.close(); m = p; order = m.objects.map((_, i) => i).sort((a, b) => m.objects[b][3] - m.objects[a][3]); if (sized) fit(); panel(); paint();
    act('arena_plan', d.map).then(async q => {
      const load = async what => { const i = new Image(); i.src = `plan/${d.map}-${what}`; await i.decode(); return i; };
      if (q) try { const [below, above, side_] = await Promise.all(['ground.jpg', 'things.png', 'looks.png'].map(load)); pics = { ...q, below, above, side: side_ }; } catch { toast(t.no_drawing, true); }
      waiting = false; if (box.isConnected) { panel(); paint(); } }); });
}
