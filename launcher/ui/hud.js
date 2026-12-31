// Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
// The HUD of a match (src/hud.cpp): what is shown, how large, how solid, how far from the edges. The preview is our own drawing.
const HUD_PARTS = ['MAP', 'HEALTH', 'WEAPONS', 'SCORES', 'AIM', 'NAMES', 'MESSAGES', 'BUTTONS'];
const HUD_SLIDERS = { SIZE: [50, 150, 5, 100], ALPHA: [10, 100, 5, 100], EDGE: [0, 25, 1, 0] };      // from, to, step, as the game has it
const HUD_PRESETS = { full: [...HUD_PARTS], simple: ['HEALTH', 'WEAPONS', 'AIM'], none: null };
function hud_draw(canvas, o) {   // o: on, the parts, SIZE, ALPHA, EDGE
  const W = canvas.width = 960, H = canvas.height = 540, c = canvas.getContext('2d'), sky = c.createLinearGradient(0, 0, 0, H);
  sky.addColorStop(0, '#1c2530'); sky.addColorStop(.52, '#8a5a34'); sky.addColorStop(.53, '#2b2a28'); sky.addColorStop(1, '#151515'); c.fillStyle = sky; c.fillRect(0, 0, W, H);
  c.fillStyle = '#111418'; for (const [x, w, h] of [[60, 120, 70], [230, 60, 120], [330, 160, 50], [620, 90, 95], [760, 150, 60]]) c.fillRect(x, 282 - h, w, h);
  c.fillStyle = '#0b0c0e'; c.beginPath(); c.roundRect(390, 330, 180, 70, 14); c.roundRect(420, 296, 120, 50, 12); c.fill(); c.fillStyle = '#c22'; c.fillRect(402, 350, 26, 10); c.fillRect(532, 350, 26, 10);   // a car from behind
  c.fillStyle = '#1a1d21'; c.beginPath(); c.roundRect(640, 262, 52, 24, 5); c.fill();                                                                                                                        // another one
  if (!o.on) return;
  const s = o.SIZE / 100, e = o.EDGE / 100 * W;
  const part = (k, ax, ay, draw) => { if (!o[k]) return; c.save(); c.globalAlpha = o.ALPHA / 100; if (ax !== null) { const px = (ax + 1) / 2 * W, py = (ay + 1) / 2 * H; c.translate(px - ax * e, py - ay * e); c.scale(s, s); c.translate(-px, -py); } draw(); c.restore(); };
  const text = (t, x, y, size, colour = '#e8e2d6', align = 'left') => { c.fillStyle = colour; c.font = `600 ${size}px Oswald, Cairo, Impact, sans-serif`; c.textAlign = align; c.fillText(t, x, y); };
  part('MAP', -1, -1, () => { c.fillStyle = '#0e1216cc'; c.strokeStyle = '#c9a25a'; c.lineWidth = 3; c.beginPath(); c.arc(104, 100, 62, 0, 7); c.fill(); c.stroke(); c.strokeStyle = '#5d6670'; c.beginPath(); c.moveTo(60, 120); c.lineTo(100, 80); c.lineTo(150, 100); c.stroke();
    for (const [x, y] of [[82, 72], [134, 118], [120, 66]]) { c.fillStyle = '#e04a32'; c.beginPath(); c.arc(x, y, 4, 0, 7); c.fill(); } c.fillStyle = '#fff'; c.beginPath(); c.moveTo(104, 92); c.lineTo(110, 108); c.lineTo(98, 108); c.fill(); });
  part('SCORES', -1, 1, () => { text('4:32', 40, 424, 26); [['1', '#ffd27a'], ['2', '#e8e2d6'], ['3', '#e8e2d6']].forEach(([n, f], i) => { c.fillStyle = '#0e1216b0'; c.fillRect(40, 434 + i * 24, 130, 21); text(n, 48, 451 + i * 24, 16, f); c.fillStyle = f; c.fillRect(66, 442 + i * 24, 92 - i * 24, 5); }); });
  part('WEAPONS', 0, 1, () => { for (let i = 0; i < 4; i++) { c.fillStyle = i === 1 ? '#c9a25add' : '#0e1216b0'; c.beginPath(); c.roundRect(352 + i * 66, 452, 58, 46, 5); c.fill(); text(String([3, 12, 1, 5][i]), 402 + i * 66, 492, 17, i === 1 ? '#17120a' : '#e8e2d6', 'right'); }
    if (o.BUTTONS) { c.fillStyle = '#e8e2d6'; c.beginPath(); c.roundRect(626, 440, 24, 22, 4); c.fill(); text('F', 638, 457, 16, '#17191c', 'center'); } });
  part('HEALTH', 1, 1, () => { c.lineWidth = 13; for (const [r, f, colour] of [[64, .8, '#58b04a'], [46, .55, '#4a90c8']]) { c.strokeStyle = '#0e1216c0'; c.beginPath(); c.arc(856, 446, r, Math.PI * .75, Math.PI * 1.95); c.stroke(); c.strokeStyle = colour; c.beginPath(); c.arc(856, 446, r, Math.PI * .75, Math.PI * (.75 + 1.2 * f)); c.stroke(); } text('86', 856, 456, 28, '#fff', 'center'); });
  if (o.AIM && o.aim) aim_put(c, o.aim, 666, 272, .75 * aim_percent() / 100, false); else part('AIM', null, 0, () => aim_own(c, 666, 272, .75, false));
  part('NAMES', null, 0, () => { text(T.hud.someone, 666, 214, 16, '#fff', 'center'); c.fillStyle = '#0e1216c0'; c.fillRect(630, 220, 72, 7); c.fillStyle = '#e04a32'; c.fillRect(630, 220, 46, 7); });
  part('MESSAGES', null, 0, () => text(T.hud.message, 480, 130, 26, '#ffd27a', 'center'));
}
pages.hud = function () {
  const t = T.hud, now = () => ({ on: is_on('TM_HUD', true), ...Object.fromEntries(HUD_PARTS.map(k => [k, is_on('TM_HUD_' + k, true)])), ...Object.fromEntries(Object.entries(HUD_SLIDERS).map(([k, r]) => { const v = parseInt(val('TM_HUD_' + k, r[3]), 10); return [k, Number.isFinite(v) ? Math.min(Math.max(v, r[0]), r[1]) : r[3]]; })) });
  const o = now(), view = h('canvas', { className: 'view', role: 'img', 'aria-label': t.preview }), paint = () => { o.aim ??= aim_now(); hud_draw(view, o); }, aim = aim_part(d => { o.aim = d ?? aim_now(); paint(); }); paint();
  const keep = (name, v, def) => v === def ? unset(name) : set(name, v);
  const slider = k => {
    const [lo, hi, step, def] = HUD_SLIDERS[k], [title, sub] = t.sliders[k], out = h('output', { className: 'small' }), say = () => { out.textContent = o[k] === def ? t.own : o[k] + '%'; };
    const r = h('input', { type: 'range', min: lo, max: hi, step, 'aria-label': title, title: sub, oninput: () => { o[k] = +r.value; say(); paint(); }, onchange: () => keep('TM_HUD_' + k, o[k], def) }); r.value = o[k]; say();
    return h('div', { className: 'slide' }, h('div', { title: sub }, title), r, out); };
  const preset = async k => { const list = HUD_PRESETS[k]; await keep('TM_HUD', list ? 1 : 0, 1); if (list) for (const p of HUD_PARTS) await keep('TM_HUD_' + p, list.includes(p) ? 1 : 0, 1); again(); };
  const reset = async () => { for (const k of ['TM_HUD', ...[...HUD_PARTS, ...Object.keys(HUD_SLIDERS)].map(x => 'TM_HUD_' + x), 'TM_HUD_RADAR', 'TM_CROSSHAIR', 'TM_CROSSHAIR_SIZE']) await unset(k); again(); };
  const look = select(t.radar, 'TM_HUD_RADAR', '0', Object.entries(t.radars)); look.hidden = !o.MAP;      // how the map looks
  return [head(T.pages.hud, t.sub, btn(t.reset, reset)),
    h('div', { className: 'two' }, h('section', { className: 'card' }, h('h2', {}, t.preview), view, h('div', { className: 'small' }, t.preview_sub), Object.keys(HUD_SLIDERS).map(slider)),
      card(t.shown, row(t.preset, Object.keys(HUD_PRESETS).map(k => btn(t.presets[k], () => preset(k)))),
        flip(t.all, o.on, v => { o.on = v; paint(); keep('TM_HUD', v ? 1 : 0, 1); }),
        HUD_PARTS.map(k => [flip(t.parts[k], o[k], v => { o[k] = v; paint(); keep('TM_HUD_' + k, v ? 1 : 0, 1); if (k === 'MAP') look.hidden = !v; }), k === 'MAP' ? look : null]).flat())), aim,
    card(T.performance.fps[0], select(T.performance.fps, 'RSX_SHOW_FPS', '0', [['0', T.off], ['1', T.performance.fps_small], ['2', T.performance.fps_full]]), select(T.performance.corner, 'RSX_PERF_CORNER', 'tl', Object.entries(T.performance.corners)))];
};
