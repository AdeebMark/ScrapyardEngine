// Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
'use strict';
// The Arena Designer: how a map looks and the numbers of the match. The game reads the same lines (src/arena.cpp); every
// percentage is of the map's own value, and what is not in a design stays as the map has it.
const LOOK = { sun_height: [2, 90, 1, '°'], sun_turn: [-185, 180, 5, '°'], sun: [0, 400, 5, '%'], shade: [5, 400, 5, '%'], fog: [0, 1000, 10, '%'], sky: [0, 400, 5, '%'], bright: [20, 250, 5, '%'] };
const RULE = { health: [5, 500, 5, '%'], damage: [0, 500, 5, '%'], ram: [0, 500, 10, '%'], speed: [50, 200, 5, '%'], turbo: [25, 1000, 25, '%'], jump: [25, 300, 5, '%'], special: [5, 400, 5, '%'], pickups: [5, 400, 5, '%'] };
const TINT = ['sun_colour', 'shade_colour', 'fog_colour', 'sky_colour'], ANGLE = ['sun_height', 'sun_turn'], MAP_KEYS = ['move', 'pickup', 'start'];     // the last: changes to the map itself (mapedit.js)
const PRESETS = {
  Night: { sun: 14, sun_colour: '#6d82b8', shade: 22, shade_colour: '#8d9bd0', fog_colour: '#4b5f98', sky: 9, sky_colour: '#7c8cc0', bright: 40 },
  Sunset: { sun_height: 7, sun: 120, sun_colour: '#ff8a3c', shade: 75, shade_colour: '#c89ab0', fog: 160, fog_colour: '#f0a070', sky: 75, sky_colour: '#ffb080' },
  'Thick fog': { sun: 25, sun_colour: '#d8dde2', shade: 110, shade_colour: '#c8d0d8', fog: 700, fog_colour: '#b8c0c8', sky: 60, sky_colour: '#c4ccd4', bright: 80 },
  'Winter morning': { sun_height: 14, sun: 80, sun_colour: '#ffe8d0', shade: 130, shade_colour: '#a8c4f0', fog: 200, fog_colour: '#b4cdf0', sky: 90, sky_colour: '#c0d8ff', bright: 105 },
  'Blood moon': { sun: 25, sun_colour: '#ff4030', shade: 28, shade_colour: '#a86878', fog: 180, fog_colour: '#7a1c18', sky: 14, sky_colour: '#e05048', bright: 50, health: 60, special: 50 },
  Toxic: { sun: 60, sun_colour: '#c8e070', shade: 80, shade_colour: '#a0c080', fog: 350, fog_colour: '#8cb040', sky: 50, sky_colour: '#a8cc60', bright: 85, damage: 130, pickups: 50 },
};
const design_read = text => Object.fromEntries(text.split(/\r?\n/).filter(l => l && l[0] !== '#' && l.includes('=')).map(l => { const i = l.indexOf('='), v = l.slice(i + 1), k = l.slice(0, i); return [k, k in LOOK || k in RULE ? +v : v]; }).filter(([, v]) => v === v));
// matches of our own making: a look and rules together
const CHALLENGES = {
  'Night race': { ...PRESETS.Night, speed: 150, turbo: 400, damage: 60 },
  'Glass cannons': { health: 20, damage: 200, special: 60 },
  'Double damage': { damage: 200, ram: 200 },
  'Bumper cars': { damage: 15, ram: 500, speed: 125, turbo: 300 },
  Moonwalk: { ...PRESETS.Night, jump: 300, speed: 80, special: 50 },
  'Specials only': { damage: 100, special: 5, pickups: 400 },
  'Long war': { ...PRESETS['Thick fog'], health: 400, pickups: 200 },
};
const design_text = d => '# Scrapyard Engine arena design\n' + ['map', 'challenge', ...Object.keys(LOOK), ...TINT, ...Object.keys(RULE), ...MAP_KEYS].filter(k => k in d).map(k => `${k}=${d[k]}\n`).join('');

// ---- the preview: a drawing of our own, not the game's picture ----
function draw_scene(el, d, w, height) {
  el.width = w; el.height = height; const g = el.getContext('2d'), W = w, H = height, line = H * .62;
  const rgb = s => [1, 3, 5].map(i => Math.pow(parseInt(s.slice(i, i + 2), 16) / 255, 2.2)), lum = c => .2126 * c[0] + .7152 * c[1] + .0722 * c[2], times = (c, k) => c.map(x => x * k), plus = (a, b) => a.map((x, i) => x + b[i]);
  const own = { sun: [1, .8, .52], shade: [.3, .3, .32], fog: [.5, .43, .3], sky: [.42, .5, .6] }, pct = (k, def = 100) => (d[k] ?? def) / 100;
  const layer = (n, by) => { const c = d[n + '_colour'], o = own[n]; if (!c) return times(o, by); const t = rgb(c), l = lum(t); return times(t, l > 0 ? by * lum(o) / l : 0); };
  const up = d.sun_height ?? 30, turn = d.sun_turn ?? -48, sun = layer('sun', pct('sun')), shade = layer('shade', pct('shade')), sky = layer('sky', pct('sky')), thick = 1 - Math.exp(-.45 * pct('fog'));
  const eye = pct('bright') * .75 / Math.pow(Math.max(.02, lum(sun) * .35 + lum(shade) * .6 + lum(sky) * .35), .55) * .75;       // the game's picture adapts to the light as well
  const mist = times(layer('fog', 1), .15 + .85 * Math.min(1.6, lum(sun) * .5 + lum(shade) + lum(sky) * .5)), css = (c, a = 1) => `rgba(${c.map(x => Math.round(255 * Math.pow(Math.min(1, x * eye / (1 + .35 * x * eye)), 1 / 2.2))).join()},${a})`, far = (c, k) => plus(times(c, 1 - k), times(mist, k));
  const s = g.createLinearGradient(0, 0, 0, line); s.addColorStop(0, css(times(sky, .75))); s.addColorStop(.6, css(far(sky, thick * .5))); s.addColorStop(1, css(far(times(sky, 1.2), Math.min(1, thick * 1.1)))); g.fillStyle = s; g.fillRect(0, 0, W, H);
  const sx = W * (.5 + Math.sin((turn + 78) * Math.PI / 180) * .42), sy = line - Math.min(1, up / 75) * line * .92, r = H * .045, glow = g.createRadialGradient(sx, sy, r * .4, sx, sy, H * .5), hot = times(sun, 1.6);
  glow.addColorStop(0, css(times(hot, 2))); glow.addColorStop(.09, css(hot, .8)); glow.addColorStop(.3, css(sun, .22)); glow.addColorStop(1, css(sun, 0)); g.globalAlpha = 1 - .75 * thick; g.fillStyle = glow; g.fillRect(0, 0, W, line); g.globalAlpha = 1;
  const flat = Math.sin(up * Math.PI / 180), wall = plus(times(shade, .5), times(sun, .28 * (1 - .5 * flat))), dark = times(shade, .42);
  g.fillStyle = css(far(times(dark, .9), Math.min(1, thick * 1.25))); g.beginPath(); g.moveTo(0, line); for (let i = 0; i <= 40; i++) g.lineTo(W * i / 40, line - H * (.09 + .05 * Math.sin(i * .55) + .03 * Math.sin(i * 1.7 + 2))); g.lineTo(W, line); g.fill();
  const ground = times(plus(times(shade, .4), times(sun, .75 * flat + .06)), .55), q = g.createLinearGradient(0, line, 0, H); q.addColorStop(0, css(far(ground, Math.min(1, thick * 1.2)))); q.addColorStop(.5, css(far(ground, thick * .4))); q.addColorStop(1, css(ground)); g.fillStyle = q; g.fillRect(0, line, W, H - line);
  const lean = (.5 - sx / W) * 2 / Math.max(.18, Math.tan(Math.max(4, up) * Math.PI / 180)), shadow = css(times(ground, .32), Math.min(.75, lum(sun) * 1.4) * (1 - thick * .7));
  const house = (x, w2, h2, k) => { x *= W; w2 *= W; h2 *= H; const b = line + H * .025 * (1 - k), len = H * .13;
    g.fillStyle = shadow; g.beginPath(); g.moveTo(x, b); g.lineTo(x + w2, b); g.lineTo(x + w2 + lean * len, b + len * .6); g.lineTo(x + lean * len, b + len * .6); g.fill();
    g.fillStyle = css(far(wall, thick * k)); g.fillRect(x, b - h2, w2, h2); g.fillStyle = css(far(dark, thick * k)); sx < x + w2 / 2 ? g.fillRect(x + w2 * .62, b - h2, w2 * .38, h2) : g.fillRect(x, b - h2, w2 * .38, h2);
    const lit = lum(sun) < .3; for (let i = 0; i < 3; i++) for (let j = 0; j < Math.floor(h2 / (H * .07)); j++) { g.fillStyle = lit && (i * 7 + j * 5 + Math.round(x)) % 3 ? 'rgba(255,190,90,.8)' : css(far(times(dark, .5), thick * k)); g.fillRect(x + w2 * (.14 + .28 * i), b - h2 + H * (.025 + .068 * j), w2 * .15, H * .034); } };
  house(.04, .1, .3, .8); house(.17, .07, .2, .95); house(.7, .12, .36, .75); house(.86, .11, .24, .85); house(.4, .06, .13, 1);
  g.strokeStyle = css(times(ground, 2.4), .7); g.lineWidth = H * .012; g.setLineDash([H * .05, H * .05]); g.beginPath(); g.moveTo(W * .47, line + H * .02); g.lineTo(W * .3, H); g.stroke(); g.setLineDash([]);
  const cx = W * .56, cy = H * .87, u = H * .1;                                                       // the car, a plain box on wheels
  g.fillStyle = shadow; g.beginPath(); g.moveTo(cx - u * 1.8, cy + u * .5); g.lineTo(cx + u * 1.8, cy + u * .5); g.lineTo(cx + u * 1.8 + lean * u, cy + u * .95); g.lineTo(cx - u * 1.8 + lean * u, cy + u * .95); g.fill();
  const paint = [.75, .22, .03], body = plus(times(shade, .9), times(sun, .75)); g.fillStyle = css(body.map((x, i) => x * paint[i] * 1.3)); g.beginPath(); g.moveTo(cx - u * 2, cy + u * .3); g.lineTo(cx - u * 1.9, cy - u * .3); g.lineTo(cx - u * 1.1, cy - u * .42); g.lineTo(cx - u * .6, cy - u); g.lineTo(cx + u * .7, cy - u); g.lineTo(cx + u * 1.2, cy - u * .4); g.lineTo(cx + u * 2, cy - u * .25); g.lineTo(cx + u * 2, cy + u * .3); g.fill();
  g.fillStyle = css(times(dark, .5)); g.beginPath(); g.moveTo(cx - u * .85, cy - u * .42); g.lineTo(cx - u * .48, cy - u * .88); g.lineTo(cx + u * .58, cy - u * .88); g.lineTo(cx + u * .95, cy - u * .42); g.fill();
  for (const x of [-1.2, 1.2]) { g.fillStyle = css(times(dark, .22)); g.beginPath(); g.arc(cx + x * u, cy + u * .3, u * .38, 0, 7); g.fill(); g.fillStyle = css(times(body, .4)); g.beginPath(); g.arc(cx + x * u, cy + u * .3, u * .17, 0, 7); g.fill(); }
}

// ---- the page ----
let arenas = null, results = [];
function surprise() {
  const pick = a => a[Math.floor(Math.random() * a.length)], near = (lo, hi, step) => lo + step * Math.floor(Math.random() * ((hi - lo) / step + 1)), d = { ...PRESETS[pick(Object.keys(PRESETS))] };
  for (const k in RULE) delete d[k];
  d.sun_turn = near(-180, 175, 5); if (Math.random() < .5) d.fog = near(50, 500, 50);
  const twist = { health: [[25, 50, 200, 300]], damage: [[50, 150, 200]], ram: [[200, 400]], speed: [[80, 125, 140]], turbo: [[50, 300, 1000]], jump: [[150, 200]], special: [[10, 25, 200]], pickups: [[10, 25, 300]] };
  for (let left = 3; left--;) { const k = pick(Object.keys(twist)); d[k] = pick(twist[k][0]); }
  return d;
}
pages.arena = function () {
  const t = T.arena, box = h('div'); box.style.display = 'contents';
  const free = name => { let n = name; for (let i = 2; arenas.some(a => a.name.toLowerCase() === n.toLowerCase()); i++) n = `${name} ${i}`; return n; };
  const use = async name => { name ? await set('TM_ARENA', name) : await unset('TM_ARENA'); draw(); };
  const make = async (name, d) => { const l = await act('arena_save', free(name), design_text(d), 'new'); if (l) { const made = l.find(a => !arenas.some(b => b.name === a.name)); arenas = l; await use(made ? made.name : name); $('#page').scrollTop = 0; } };
  // a challenge with goals: its design is made once and used again; the day's and the week's take the place of the ones before
  const start = async (name, d, id, renew) => {
    const has = arenas.find(a => design_read(a.text).challenge === id); if (has) { await use(has.name); return ready(); }
    const old = renew && arenas.find(a => a.name === name && (design_read(a.text).challenge ?? '').startsWith(renew));
    if (old) { const l = await act('arena_save', name, design_text(d)); if (!l) return; arenas = l; await use(name); } else await make(name, d);
    ready(); };
  const ready = () => { $('#page').scrollTop = 0; toast(t.challenge_ready); };
  const goal = g => ['won', g.kills && t.goal_kills(g.kills), g.secs && t.goal_secs(g.secs), 'deaths' in g && t.goal_deaths(g.deaths)].filter(Boolean).map(x => x === 'won' ? t.goal_won : x).join(', ');
  const goals = (g, best) => h('span', { className: 'goals' }, MEDALS.map((m, i) => h('span', { className: `medal ${m}${best > i ? ' got' : ''}` }, h('b', {}, t.medals[m]), ' ' + goal(g[m] ?? {}) + (best > i ? ' ✓' : ''))));
  const quest = (name, d, id, g, renew, title = name) => { const c = h('canvas', { 'aria-hidden': 'true' }); draw_scene(c, d, 256, 144); const rules = Object.keys(RULE).filter(k => k in d && d[k] !== 100).map(k => `${t.names[k][0]} ${d[k]}%`).join(', ');
    return h('button', { className: 'scene', onclick: () => start(name, d, id, renew) }, d.map && d.map !== 'any' ? photo(d.map, c) : c, h('span', {}, h('b', {}, title), h('span', { className: 'small' }, d.map ? [h('bdi', {}, t.maps[d.map]), ' · '] : '', rules), goals(g, best_medal(results, id, g, d.map)))); };
  const tile = (name, d, go_on) => { const c = h('canvas', { 'aria-hidden': 'true' }); draw_scene(c, d, 256, 144); return h('button', { className: 'scene', onclick: go_on }, c, h('span', {}, name)); };
  function editor(a) {
    const d = design_read(a.text), view = h('canvas', { className: 'view', role: 'img', 'aria-label': t.preview }); let timer = 0, saving = Promise.resolve();
    const store = of_map => { clearTimeout(timer); timer = 0; a.text = design_text(d); saving = saving.then(async () => {
      if (S.running && of_map !== true) { const f = (await act('arenas') ?? []).find(x => x.name === a.name), had = f && design_read(f.text); if (had && had.map === d.map) for (const k of MAP_KEYS) if (k in had) d[k] = had[k]; else delete d[k]; }      // the editor in the game may have saved meanwhile
      a.text = design_text(d); return act('arena_save', a.name, a.text); }); };
    const in_game = h('button', { className: 'btn hot', disabled: !!S.running || !S.installed || job_alone(), onclick: async () => { in_game.disabled = true; if (timer) store(); await saving; if (await act('arena_edit', d.map)) toast(t.edit.starting); else in_game.disabled = false; } }, t.edit.open);
    const changed = () => { draw_scene(view, d, 960, 540); clearTimeout(timer); timer = setTimeout(store, 250); }; draw_scene(view, d, 960, 540);
    const slider = (k, [lo, hi, step, unit]) => {
      const angle = ANGLE.includes(k), none = angle ? lo : 100, [title, sub] = t.names[k], out = h('output', { className: 'small' }), say = () => { out.textContent = k in d ? d[k] + unit : t.own; };
      const r = h('input', { type: 'range', min: lo, max: hi, step, 'aria-label': title, oninput: () => { const v = +r.value; if (v === none) delete d[k]; else d[k] = v; if (k in RULE) delete d.challenge; say(); changed(); } }); r.value = d[k] ?? none; say();
      return h('div', { className: 'slide' }, h('div', { title: sub ?? '' }, title), r, out); };
    const tint = k => { const c = h('input', { type: 'color', value: d[k] ?? '#808080', 'aria-label': t.names[k][0], oninput: () => { d[k] = c.value; c.classList.remove('off'); back.hidden = false; changed(); } }), back = h('button', { className: 'link', onclick: () => { delete d[k]; c.classList.add('off'); back.hidden = true; changed(); } }, t.own_colour); back.hidden = !(k in d); if (!(k in d)) c.classList.add('off');
      return h('div', { className: 'slide' }, h('div', {}, t.names[k][0]), c, back); };
    const choose = async v => { if (v === (d.map ?? 'any')) return;
      if (map_changes(d) && !await dialog(t.map[0], t.edit.leave(map_changes(d)), t.edit.leave_ok)) return draw();
      for (const k of MAP_KEYS) delete d[k]; d.map = v; delete d.challenge; store(true); draw(); };
    const map = h('div', {}, row(t.map), h('div', { className: 'scenes maps' }, Object.entries(t.maps).map(([v, name]) => h('button', { className: 'scene', 'aria-pressed': String(v === (d.map ?? 'any')), onclick: () => choose(v) }, v === 'any' ? null : photo(v), h('span', {}, name)))));
    return [h('div', { className: 'two' }, h('section', { className: 'card' }, h('h2', {}, a.name), view, h('div', { className: 'small' }, t.preview_sub), map,
        row([t.edit.title, d.map && d.map !== 'any' ? `${t.edit.count(map_changes(d))}. ${t.edit.ways}` : t.edit.which], ...(d.map && d.map !== 'any' ? [btn(t.edit.plan, () => map_editor(d, () => { delete d.challenge; store(true); }, draw)), in_game] : [])),
        row(t.share, btn(t.share_code, async () => { if (await act('copy', design_code(a.name, d))) toast(t.copied); }), btn(t.share_file, async () => { if (timer) store(); await saving; if (await act('arena_export', a.name)) toast(t.exported); })),
        h('div', { className: 'row' }, h('div', { className: 'what small' }, t.saved), btn(t.remove, async () => { if (await dialog(t.remove, t.remove_ask(a.name), t.remove)) { clearTimeout(timer); await saving; const l = await act('arena_delete', a.name); if (l) { arenas = l; await use(''); } } }))),
      h('div', { className: 'stack' }, card(t.look, slider('sun_height', LOOK.sun_height), slider('sun_turn', LOOK.sun_turn), slider('sun', LOOK.sun), tint('sun_colour'), slider('shade', LOOK.shade), tint('shade_colour'), slider('fog', LOOK.fog), tint('fog_colour'), slider('sky', LOOK.sky), tint('sky_colour'), slider('bright', LOOK.bright)),
        card(t.rules, Object.entries(RULE).map(([k, v]) => slider(k, v)), h('div', { className: 'small' }, t.rules_sub))))];
  }
  function draw() {
    if (page !== 'arena') return; const now = val('TM_ARENA', ''), today = new Date(), day = drawn('day', today), week = drawn('week', today), days = streak(results, today), a = arenas.find(x => x.name === now);
    box.replaceChildren(card(t.used, choice(t.use, [['', t.nothing], ...arenas.map(x => [x.name, x.name])], a ? now : '', use), choice(t.mood, [['', t.mood_own], ['random', t.mood_random], ...Object.keys(PRESETS).map(n => [n, named(n)])], val('TM_MOOD', ''), v => v ? set('TM_MOOD', v) : unset('TM_MOOD'))),
      h('section', { className: 'card' }, h('h2', {}, t.now), h('div', { className: 'small' }, t.now_sub + (days ? ' ' + t.streak(days) : '')), h('div', { className: 'scenes pair' }, quest('Challenge of the day', day.design, day.id, day.goals, 'day-', t.day), quest('Challenge of the week', week.design, week.id, week.goals, 'week-', t.week))),
      ...(a ? editor(a) : []),
      h('section', { className: 'card' }, h('h2', {}, t.fresh), h('div', { className: 'small' }, t.fresh_sub), h('div', { className: 'scenes' }, Object.entries(PRESETS).map(([n, d]) => tile(named(n), d, () => make(n, d))), tile(t.blank, {}, () => make(t.blank_name, {})), tile(t.surprise, surprise(), () => make(t.surprise_name, surprise())))),
      h('section', { className: 'card' }, h('h2', {}, t.challenges), h('div', { className: 'small' }, t.challenges_sub), h('div', { className: 'scenes' }, Object.entries(CHALLENGES).map(([n, d]) => quest(n, { ...d, challenge: GOALS[n].id }, GOALS[n].id, GOALS[n], undefined, named(n))))));
  }
  Promise.all([act('arenas'), act('records')]).then(([l, r]) => { results = r || []; if (l) { arenas = l; draw(); } });
  return [head(T.pages.arena, t.sub, btn(t.import, async () => { const old = arenas || [], l = await act('arena_import'); if (l) { const n = l.find(x => !old.some(y => y.name === x.name)); arenas = l; if (n) await use(n.name); toast(t.imported); } }), btn(t.paste, async () => { const text = await dialog(t.paste, t.paste_sub, t.paste_button, '', 900); if (!text) return; const got = design_from_code(text); if (!got) return toast(t.bad_code, true); await make(got.name, got.d); }), btn(t.open, () => act('open', 'arenas'))), box];
};
