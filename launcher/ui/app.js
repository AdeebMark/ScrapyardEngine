// Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
'use strict';
// The pages. All words are in text.js, everything that touches the PC is asked of the program (ask).
const $ = s => document.querySelector(s), host = window.chrome.webview;
let S = { settings: {}, env: {}, gpus: [] }, page = 'play', stop_listening = null;

// ---- the program behind the window ----
const waiting = new Map(); let next_id = 1;
const ask = (...what) => new Promise((ok, no) => { waiting.set(next_id, { ok, no }); host.postMessage([next_id++, ...what].join('\x1f')); });
host.addEventListener('message', e => {
  const m = e.data;
  if (m.event === 'job') { const was = S.job && S.job.on; S.job = m.job; draw_job(); if (was && !m.job.on) { ready = null; if (m.job.what === 'tools') tool_list = null; if (m.job.ok) toast(T.job.done[m.job.what]); refresh(); } return; }
  if (m.event === 'game') { S.running = m.running; if (!m.running) { refresh(); } else if (page === 'play' && S.version) show(); return; }
  if (m.event === 'report') { if (S.version) tell_reports(); return; }
  if (m.event === 'bench') { if (S.version) bench_changed(); return; }
  if (m.event === 'trophies') { if (S.version) trophies_changed(); return; }
  const w = waiting.get(m.id); waiting.delete(m.id); if (w) 'error' in m ? w.no(new Error(m.error)) : w.ok(m.ok);
});
const act = async (...what) => { try { return await ask(...what); } catch (e) { toast(e.message, true); } };
const refresh = async () => { const s = await act('state'); if (s) { S = s; $('#foot').textContent = T.version(s.version); show(); } };

// ---- settings: from the file, else what Windows' environment says, else the default ----
const val = (name, def) => S.settings[name] ?? S.env[name] ?? def;
const is_on = (name, def) => { const v = val(name, def ? '1' : '0'); return v !== '0' && v !== ''; };
async function set(name, value) {
  const old = S.settings[name]; S.settings[name] = String(value);
  try { await ask('set', name, value); } catch (e) { if (old === undefined) delete S.settings[name]; else S.settings[name] = old; toast(e.message, true); show(); }
}
async function unset(name) { if (await act('set', name, '')) delete S.settings[name]; }

// ---- building blocks ----
function h(tag, props = {}, ...kids) {
  const e = document.createElement(tag);
  for (const [k, v] of Object.entries(props)) if (k.startsWith('on')) e.addEventListener(k.slice(2), v); else if (k in e && k !== 'role') e[k] = v; else e.setAttribute(k, v);
  e.append(...kids.flat(9).filter(x => x !== null && x !== undefined && x !== '')); return e;
}
function toast(text, bad, button) {
  const t = h('div', { className: 'toast' + (bad ? ' bad' : '') }, text, button ? h('button', { className: 'btn', onclick: button[1] }, button[0]) : null);
  $('#toasts').append(t); setTimeout(() => t.remove(), bad ? 9000 : 4000);
}
const btn = (text, onclick, hot) => h('button', { className: 'btn' + (hot ? ' hot' : ''), onclick }, text);
const row = ([title, sub], ...right) => h('div', { className: 'row' }, h('div', { className: 'what' }, h('b', {}, title), sub ? h('div', { className: 'small' }, sub) : null), right);
// the game's own drawing of a map, made on this PC from the player's files (launcher/map_plan.cpp); instead: what stands there without them
const photo = (map, instead) => { const i = h('img', { className: 'photo', alt: '', draggable: false, onerror: () => instead ? i.replaceWith(instead) : i.remove() }); i.src = `plan/${map}-photo.jpg`; return i; };
const with_photo = (map, r) => { if (Object.hasOwn(T.arena.maps, map) && map !== 'any') r.prepend(photo(map)); return r; };
const card = (title, ...kids) => h('section', { className: 'card' }, h('h2', {}, title), kids);
const head = (title, sub, ...right) => h('div', { className: 'head' }, h('div', {}, h('h1', {}, title), h('div', { className: 'soft' }, sub)), right);
const flip = (words, on, change, ...more) => row(words, ...more, h('button', { className: 'switch', role: 'switch', 'aria-checked': on, 'aria-label': words[0],
  onclick: e => { const b = e.currentTarget, now = b.getAttribute('aria-checked') !== 'true'; b.setAttribute('aria-checked', now); change(now); } }));
const toggle = (words, name, def) => flip(words, is_on(name, def), on => set(name, on ? 1 : 0));
function choice(words, options, now, change) {   // options: [value, text]; a value set by hand elsewhere stays and is shown
  if (!options.some(o => o[0] === now)) options = [...options, [now, T.custom + now]];
  return row(words, h('select', { 'aria-label': words[0], onchange: e => change(e.target.value) }, options.map(([v, t]) => h('option', { value: v, selected: v === now }, t))));
}
const select = (words, name, def, options) => choice(words, options, val(name, def), v => v === '' ? unset(name) : set(name, v));
function dialog(title, text, ok, input, most = 40) {   // resolves to true / the text, or null
  return new Promise(done => {
    const field = input === undefined ? null : h('input', { type: 'text', maxLength: most, value: input });
    const d = h('dialog', { onclose: () => { d.remove(); done(d.returnValue === 'ok' ? (field ? field.value.trim() : true) : null); } },
      h('form', { method: 'dialog' }, h('h2', {}, title), text ? h('p', {}, text) : null, field, h('div', {}, h('button', { className: 'btn', value: '', type: 'button', onclick: () => d.close('') }, T.cancel), h('button', { className: 'btn hot', value: 'ok' }, ok))));
    document.body.append(d); d.showModal(); if (field) field.select();
  });
}
// ---- a long job: its card is redrawn in place while it runs ----
let ready = null, tool_list = null; const chosen = { source: null, eboot: null };
const job_on = () => !!(S.job && S.job.on), job_alone = () => job_on() && S.job.what !== 'hd';     // the HD textures are made beside a running game
async function start_job(what, ...more) { if (await act('job', what, ...more)) { S.job = { what, on: true, name: '', step: 0, steps: 0, done: 0, all: 0, text: '', tail: '' }; again(); } }
function job_card(...kinds) {
  if (!S.job || !kinds.includes(S.job.what) || (S.job.ok && !S.job.on)) return null;
  queueMicrotask(draw_job);
  return h('section', { className: 'card', id: 'job' }, h('div', { className: 'row' }, h('div', { className: 'what' }, h('b', { id: 'job_name' }), h('progress', { id: 'job_bar', max: 1000 }), h('div', { className: 'small', id: 'job_text' })), h('button', { className: 'btn', id: 'job_stop', onclick: () => act('job_stop') }, T.job.stop)),
    h('details', { id: 'job_more' }, h('summary', {}, T.job.details), h('pre', { id: 'job_tail' })));
}
function draw_job() {
  if (!$('#job') || !S.job) return; const j = S.job, bar = $('#job_bar'), share = j.all ? Math.min(1, j.done / j.all) : 0;
  $('#job_name').textContent = j.on ? T.job[j.what] : j.stopped ? T.job.stopped : T.job.failed + j.text;
  $('#job_name').className = j.on ? '' : j.stopped ? 'warn' : 'bad'; $('#job_stop').hidden = bar.hidden = !j.on;
  if (j.all) bar.value = share * 1000; else bar.removeAttribute('value');
  $('#job_text').textContent = j.on ? (j.steps ? T.job.step(j.step, j.steps) : '') + (T.job.names[j.name] ?? j.name) + (j.all ? ` · ${Math.floor(share * 100)}%` : '') : '';
  $('#job_more').hidden = !j.tail; const p = $('#job_tail'), end = p.scrollTop + p.clientHeight > p.scrollHeight - 30; p.textContent = j.tail; if (end) p.scrollTop = p.scrollHeight;
}

const size = b => b >= 1e9 ? (b / 1e9).toFixed(1) + ' GB' : (b / 1e6).toFixed(1) + ' MB';

// ---- controls ----
const KEYS = { up: 'UP', down: 'DOWN', left: 'LEFT', right: 'RIGHT', cross: 'SPACE', circle: 'E', square: 'SHIFT+X', triangle: 'F', l1: 'Q', r1: 'R', l2: '1', r2: '2', l3: 'Z', r3: 'C', start: 'ENTER', select: 'TAB', lup: 'W', ldown: 'S', lleft: 'A', lright: 'D', rup: 'I', rdown: 'K', rleft: 'J', rright: 'L' };
const PADS = { up: 'UP', down: 'DOWN', left: 'LEFT', right: 'RIGHT', cross: 'A', circle: 'B', square: 'X', triangle: 'Y', l1: 'LB', r1: 'RB', l2: 'LT', r2: 'RT', l3: 'LS', r3: 'RS', start: 'START', select: 'BACK' };
const PS = { A: 'Cross', B: 'Circle', X: 'Square', Y: 'Triangle', LB: 'L1', RB: 'R1', LT: 'L2', RT: 'R2', LS: 'L3', RS: 'R3', BACK: 'Select' };
const FACE = { UP: 'D-pad up', DOWN: 'D-pad down', LEFT: 'D-pad left', RIGHT: 'D-pad right', START: 'Start', BACK: 'Back' };
const GAMEPAD = ['A', 'B', 'X', 'Y', 'LB', 'RB', 'LT', 'RT', 'BACK', 'START', 'LS', 'RS', 'UP', 'DOWN', 'LEFT', 'RIGHT'];   // the browser's order
const NAMED = { 8: 'BACK', 9: 'TAB', 13: 'ENTER', 16: 'SHIFT', 17: 'CTRL', 20: 'CAPS', 32: 'SPACE', 33: 'PGUP', 34: 'PGDN', 35: 'END', 36: 'HOME', 37: 'LEFT', 38: 'UP', 39: 'RIGHT', 40: 'DOWN', 45: 'INS', 46: 'DEL' };
const key_name = c => c >= 65 && c <= 90 || c >= 48 && c <= 57 ? String.fromCharCode(c) : c >= 96 && c <= 105 ? 'NUM' + (c - 96) : NAMED[c];
function binds(name, def) {   // as the game reads it: a key given to one action is taken from the defaults of the others
  const own = {}, out = {};
  for (const part of val(name, '').split(/[;,]/)) { const [a, v] = part.split('='); if (v !== undefined && a.trim().toLowerCase() in def) own[a.trim().toLowerCase()] = v.replaceAll(' ', '').toUpperCase(); }
  const taken = new Set(Object.values(own).flatMap(v => v.split('+')));
  for (const a in def) out[a] = own[a] ?? (def[a].split('+').filter(k => !taken.has(k)).join('+') || 'NONE');
  return out;
}
async function save_binds(name, def, now) {
  const text = Object.keys(def).filter(a => now[a] !== def[a]).map(a => `${a}=${now[a]}`).join(';');
  if (text || name in S.env) await set(name, text || Object.keys(def).map(a => `${a}=${def[a]}`).join(';')); else await unset(name);
}
function listen(box, words, start) {   // one box waits for a key or button at a time
  if (stop_listening) stop_listening();
  const old = box.textContent; box.textContent = words; box.classList.add('wait');
  let over = false; const end = () => { if (over) return; over = true; stop_listening = null; undo(); box.classList.remove('wait'); box.textContent = old; };
  const esc = e => { if (e.keyCode === 27) { e.preventDefault(); end(); } }, away = e => { if (e.target !== box && !e.button) end(); };
  addEventListener('keydown', esc, true); addEventListener('pointerdown', away, true); addEventListener('blur', end);
  const more = start(end); const undo = () => { removeEventListener('keydown', esc, true); removeEventListener('pointerdown', away, true); removeEventListener('blur', end); more(); };
  stop_listening = end;
}
const fps_limit = () => { const own = +val('TM_FPS', '0') || 0, cap = +val('RSX_FPS_LIMIT', '0') || 0; return String(cap && (!own || cap < own) ? cap : own); };   // '0' = none; the second is the setting of older versions
const again = () => { const y = $('#page').scrollTop; show(); $('#page').scrollTop = y; };
function bind_key(box, action) {
  listen(box, T.controls.press_key, end => {
    const on = async e => {
      if (e.keyCode === 27) return; e.preventDefault(); e.stopPropagation(); if (e.repeat) return;
      const k = key_name(e.keyCode); if (!k) return toast(T.controls.bad_key, true);
      if (k === val('TM_VOICE_KEY', 'V') || k === val('TM_CHAT_KEY', 'T')) return toast(T.controls.taken + (k === val('TM_VOICE_KEY', 'V') ? T.controls.voice_key[0] : T.controls.chat_key[0]), true);
      end(); const now = binds('PAD_KEYS', KEYS);
      for (const a in now) if (a !== action) now[a] = now[a].split('+').filter(x => x !== k).join('+') || 'NONE';
      now[action] = k; await save_binds('PAD_KEYS', KEYS, now); again();
    };
    addEventListener('keydown', on, true); return () => removeEventListener('keydown', on, true);
  });
}
// a key that is not a button of the controller: talking, the chat. MOUSE3 to 5: the wheel and the two side buttons
const MOUSE = { 1: 'MOUSE3', 3: 'MOUSE4', 4: 'MOUSE5' };
function bind_own(box, name, def, mouse) {
  listen(box, mouse ? T.controls.press_any : T.controls.press_key, end => {
    const take = async k => {
      if (!k) return toast(T.controls.bad_key, true);
      const now = binds('PAD_KEYS', KEYS), used = Object.keys(now).find(a => now[a].split('+').includes(k)), other = name === 'TM_VOICE_KEY' ? val('TM_CHAT_KEY', 'T') : val('TM_VOICE_KEY', 'V');
      if (used || other === k) return toast(T.controls.taken + (used ? T.controls.names[used] : name === 'TM_VOICE_KEY' ? T.controls.chat_key[0] : T.controls.voice_key[0]), true);
      end(); if (k === def) await unset(name); else await set(name, k); again();
    };
    const on = e => { if (e.keyCode === 27) return; e.preventDefault(); e.stopPropagation(); if (!e.repeat) take(key_name(e.keyCode)); };
    const click = e => { if (!mouse || !MOUSE[e.button]) return; e.preventDefault(); e.stopPropagation(); take(MOUSE[e.button]); };
    const quiet = e => { if (mouse && MOUSE[e.button]) { e.preventDefault(); e.stopPropagation(); } };
    addEventListener('keydown', on, true); addEventListener('mousedown', click, true); addEventListener('mouseup', quiet, true);
    return () => { removeEventListener('keydown', on, true); removeEventListener('mousedown', click, true); setTimeout(() => removeEventListener('mouseup', quiet, true), 500); };
  });
}
const own_key = (words, name, def, mouse) => row(words, h('button', { className: 'key own', 'aria-label': words[0], onclick: e => bind_own(e.currentTarget, name, def, mouse) }, val(name, def) === 'NONE' ? T.controls.none : val(name, def)));
function bind_pad(box, action) {
  const down = () => { const s = new Set(); for (const g of navigator.getGamepads()) if (g && g.mapping === 'standard') g.buttons.forEach((b, i) => { if (GAMEPAD[i] && (b.pressed || b.value > .5)) s.add(GAMEPAD[i]); }); return s; };
  listen(box, T.controls.press_pad, end => {
    let held = down(); const timer = setInterval(async () => {
      const s = down(), k = [...s].find(x => !held.has(x)); held = s; if (!k) return;
      end(); const now = binds('PAD_BUTTONS', PADS), other = Object.keys(now).find(a => now[a] === k);
      if (other) now[other] = now[action]; now[action] = k; await save_binds('PAD_BUTTONS', PADS, now); again();
    }, 30);
    return () => clearInterval(timer);
  });
}

// DLSS, FSR, XeSS: which one, how the scene is drawn for it, and the ones that can still be fetched
function upscaler_card(t) {
  const old = val('TM_DLSS', 'off'), was = old !== 'off' && old !== '0' && old !== '', now = val('TM_UPSCALER', was ? 'dlss' : 'off'), quality = val('TM_UPSCALE', was && old !== '1' ? old : 'native');
  const rtx = S.gpus.some(g => /RTX/.test(g.name)), can = Object.keys(t.upscalers).filter(n => n !== 'dlss' || rtx), have = can.filter(n => S.upscalers[n]), scale = +val('RSX_RENDER_SCALE', '1');
  const save = async (which, how) => { await set('TM_UPSCALER', which); await set('TM_UPSCALE', how); if ('TM_DLSS' in S.settings) await unset('TM_DLSS'); again(); };
  const steps = [['native', t.up_native], ...(scale === 3 ? [['quality', t.up_quality]] : []), ...(scale > 1 ? [['performance', t.up_performance]] : [])], step = steps.some(s => s[0] === quality) ? quality : 'native';
  const get = n => row(t.upscalers[n], h('button', { className: 'btn', disabled: job_on() || !!S.running, onclick: async () => { if (await dialog(t.upscalers[n][0], t.up_ask[n] + t.up_ask_end, t.up_button)) start_job(n); } }, t.up_button));
  return card(t.up_title, have.length ? [choice(t.upscaler, [['off', T.off], ...have.map(n => [n, t.upscalers[n][0]])], have.includes(now) ? now : 'off', v => save(v, step)), have.includes(now) ? choice(t.up_how, steps, step, v => save(now, v)) : null] : null,
    S.can_rebuild && S.installed ? can.filter(n => !S.upscalers[n]).map(get) : null);
}

// ---- pages ----
const pages = {
  play() {
    const t = T.play, own = val('PS3_BORDERLESS', '1') !== '0', scale = { 1: '720p', 2: '1440p', 3: '4K' }[val('RSX_RENDER_SCALE', '1')] ?? '';
    const want = val('LD_GPU', '').toLowerCase(), gpu = (want && S.gpus.find(g => g.name.toLowerCase().includes(want))) || [...S.gpus].sort((a, b) => b.mb - a.mb)[0];
    const tile = (a, b, to) => h('button', { className: 'tile', onclick: () => go(to) }, h('span', { className: 'small' }, a), h('b', { title: b }, b));
    const big = S.installed ? h('button', { id: 'play', className: 'big' + (S.running ? ' on' : ''), disabled: !!S.running || job_alone(), onclick: start }, S.running ? t.running : t.button) : h('button', { className: 'big', onclick: () => go('game') }, t.setup);
    return [h('img', { className: 'title', src: 'title.webp', alt: 'Scrapyard Engine' }),
      h('div', { className: 'start' }, h('div', { className: 'ignite' }, play_fire, big),
        h('div', { className: 'state' }, h('span', { className: S.installed ? 'good' : 'warn' }, S.running && S.installed ? t.is_running : job_on() ? T.job[S.job.what] + ' …' : S.installed ? t.ready : t.none), h('span', { className: 'small' }, S.installed ? t.copy : t.none_sub))),
      h('div', { className: 'tiles' }, tile(t.display, `${own ? t.borderless : t.window} · ${scale} · ${fps_limit() === '0' ? T.graphics.no_limit : fps_limit() + ' fps'}`, 'graphics'), tile(t.controls, val('PAD_PLAYERS', 'shared') === 'shared' ? t.shared : t.two, 'controls'), tile(t.gpu, gpu ? gpu.name : '?', 'graphics'), tile(t.shaders, S.shaders ? S.shaders + t.saved : t.no_shaders, 'performance'), online_tile())];
  },
  graphics() {
    const t = T.graphics, sizes = ['1280x720', '1600x900', '1920x1080', '2560x1440', '3840x2160'];
    return [head(T.pages.graphics, T.next_start, btn(T.profiles.title, () => go('profiles'))),
      card(t.display, toggle(t.borderless, 'PS3_BORDERLESS', true), select(t.window, 'PS3_WINDOW', '1280x720', sizes.map(s => [s, s.replace('x', ' x ')])), select(t.gpu, 'LD_GPU', '', [['', T.auto], ...S.gpus.map(g => [g.name, g.name])]), choice(t.fps, [['0', t.no_limit], ['30', t.fps30], ...[...new Set([40, 45, 50, 60, 75, 90, 100, 120, 144, 165, 180, 240, +fps_limit()])].filter(n => n && n !== 30).sort((a, b) => a - b).map(n => [String(n), n + ' fps'])], fps_limit(), async v => { await set('TM_FPS', v); if (val('RSX_FPS_LIMIT', '0') !== '0') await set('RSX_FPS_LIMIT', '0'); }),
        select(t.vsync, 'RSX_VSYNC', 'off', Object.entries(t.vsyncs)), select(t.reflex, 'RSX_REFLEX', '0', [['0', T.off], ['1', T.on], ['2', t.boost]])),
      card(t.picture, choice(t.scale, [['1', t.scale1], ['2', t.scale2], ['3', t.scale3]], val('RSX_RENDER_SCALE', '1'), async v => { await set('RSX_RENDER_SCALE', v); again(); }), toggle(t.fsr, 'RSX_FSR', true), select(t.sharp, 'RSX_FSR_SHARPNESS', '0.2', Object.entries(t.sharps).sort((a, b) => a[0] - b[0])),
        flip(t.aa, !is_on('TM_NO_MLAA', false), on => set('TM_NO_MLAA', on ? 0 : 1)), select(t.distance, 'TM_DRAW_DISTANCE', '2', Object.entries(t.distances)),
        select(t.wide, 'TM_WIDE', 'off', Object.entries(t.wides)), select(t.fov, 'TM_FOV', '100', [80, 90, 100, 110, 120, 130].map(n => [String(n), n + '%'])), row(t.photo, btn(t.pictures, () => act('open', 'pictures'))),
        flip(t.replay, is_on('TM_REPLAY', true), on => set('TM_REPLAY', on ? 1 : 0), btn(t.films, () => act('open', 'replays')))),
      card(t.hdr_title, select(t.hdr, 'TM_HDR', 'auto', [['off', T.off], ['auto', t.hdr_auto]]), select(t.hdr_white, 'TM_HDR_WHITE', '200', [100, 150, 200, 250, 300, 400].map(n => [String(n), n + ' nits'])), select(t.hdr_high, 'TM_HDR_HIGHLIGHTS', '100', [['0', T.off], ...[50, 75, 100, 125, 150, 200].map(n => [String(n), n + '%'])])),
      job_card('dlss', 'fsr', 'xess'),
      upscaler_card(t),
      job_card('hd'),
      card(t.hd_title, S.hd ? toggle(t.hd, 'TM_HD', false) : null, S.installed ? row(t.hd_make, S.hd ? h('span', { className: S.hd_done ? 'good' : 'soft' }, `${S.hd} · ${size(S.hd_bytes)}`) : null, S.hd_done ? null : h('button', { className: 'btn', disabled: job_on(), onclick: async () => { if (await dialog(t.hd_make[0], t.hd_ask, t.hd_button)) start_job('hd'); } }, S.hd ? t.hd_go_on : t.hd_button)) : null)];
  },
  controls() {
    const t = T.controls, keys = binds('PAD_KEYS', KEYS), pads = binds('PAD_BUTTONS', PADS), ps = val('TM_PAD_STYLE', 'auto') !== 'xbox', name = b => b === 'NONE' ? t.none : ps && PS[b] || FACE[b] || b;
    const line = a => h('div', { className: 'bind' }, h('span', {}, t.names[a]),
      h('button', { className: 'key' + (keys[a] === 'NONE' ? ' none' : ''), 'aria-label': `${t.names[a]}, ${t.keyboard}`, onclick: e => bind_key(e.currentTarget, a) }, keys[a] === 'NONE' ? t.none : keys[a].split('+').join(' / ')),
      a in PADS ? h('button', { className: 'key' + (pads[a] === 'NONE' ? ' none' : ''), 'aria-label': `${t.names[a]}, ${t.pad}`, onclick: e => bind_pad(e.currentTarget, a) }, name(pads[a])) : h('button', { className: 'key fixed', disabled: true }, t.stick));
    const top = () => h('div', { className: 'bind top' }, h('span', {}, t.action), h('div', { className: 'key' }, t.keyboard), h('div', { className: 'key' }, t.pad));
    const pct = list => list.map(n => [String(n), n + '%']), dead = [...pct([0, 5, 10, 15, 20, 25, 30]), ['fine', t.fine]];
    const restore = btn(t.restore, async () => { if (await dialog(t.restore, t.restore_ask, t.restore)) { for (const [n, d] of [['PAD_KEYS', KEYS], ['PAD_BUTTONS', PADS]]) await save_binds(n, d, { ...d }); for (const n of ['TM_VOICE_KEY', 'TM_CHAT_KEY']) await unset(n); show(); toast(t.restored); } });
    return [head(T.pages.controls, t.sub, restore),
      h('div', { className: 'two' }, card(t.actions, top(), ['cross', 'circle', 'square', 'triangle', 'l1', 'r1', 'l2', 'r2', 'l3', 'r3', 'start', 'select'].map(line)), card(t.moves, top(), ['lup', 'ldown', 'lleft', 'lright', 'up', 'down', 'left', 'right', 'rup', 'rdown', 'rleft', 'rright'].map(line))),
      h('div', { className: 'small' }, t.hint),
      card(t.options, choice(t.style, [['auto', T.auto], ['ps', t.ps], ['xbox', t.xbox]], val('TM_PAD_STYLE', 'auto'), async v => { await set('TM_PAD_STYLE', v); again(); }), toggle(t.mouse, 'TM_MENU_MOUSE', true), select(t.players, 'PAD_PLAYERS', 'shared', Object.entries(t.player))),
      card(t.talk, choice(t.voice, Object.entries(t.voices), ['open', 'off'].includes(val('TM_VOICE', 'ptt')) ? val('TM_VOICE', 'ptt') : 'ptt', async v => { await set('TM_VOICE', v); again(); }), val('TM_VOICE', 'ptt') === 'off' ? null : own_key(val('TM_VOICE', 'ptt') === 'open' ? t.voice_switch : t.voice_key, 'TM_VOICE_KEY', 'V', true),
        val('TM_VOICE', 'ptt') === 'off' ? null : select(t.voice_volume, 'TM_VOICE_VOLUME', '100', pct([25, 50, 75, 100, 150, 200])), own_key(t.chat_key, 'TM_CHAT_KEY', 'T', false)),
      card(t.controller, select(t.vibration, 'PAD_VIBRATION', '100', [['0', T.off], ...pct([25, 50, 75, 100, 150, 200])]), select(t.dead_left, 'PAD_DEADZONE_LEFT', '0', dead), select(t.dead_right, 'PAD_DEADZONE_RIGHT', '0', dead), select(t.sens, 'PAD_SENS_RIGHT', '100', pct([50, 75, 100, 125, 150, 200])),
        toggle(t.invert, 'PAD_INVERT_RIGHT_Y', false), toggle(t.dash, 'PAD_DASH', true), toggle(t.light, 'PAD_LIGHT_BAR', true))];
  },
  performance() {
    const t = T.performance, w = val('TM_JQ_WORKERS'), x = val('TM_JQ_EXTRA', '0'), jobs = w === undefined ? '' : `${w}+${x}`;
    const state = h('span'), tell = () => { state.textContent = t.ready[ready] ?? ''; state.className = ready === 'ready' ? 'good' : 'warn'; };
    if (ready) tell(); else if (S.installed && !job_on()) ask('shaders_ready').then(r => { ready = r; if (r) again(); }, () => {});
    return [head(T.pages.performance, T.next_start, btn(T.bench.title, () => go('benchmark'))),
      card(t.pc, row([t.cpu, ''], h('span', { className: 'soft' }, `${S.cpu} · ${S.threads}${t.threads}`)), toggle(t.high, 'TM_HIGH_PERF', false)),
      card(t.game, choice([t.jobs[0], t.jobs[1] + S.auto_jobs], [['', T.auto], ['4+0', t.low], ['6+6', t.high_jobs]], jobs, async v => { const [a, b] = v.split('+'); if (v) { await set('TM_JQ_WORKERS', a); await set('TM_JQ_EXTRA', b); } else { await unset('TM_JQ_WORKERS'); await unset('TM_JQ_EXTRA'); } }),
        toggle(t.sound, 'TM_SOUND_CORE', S.threads >= 8), select(t.fps, 'RSX_SHOW_FPS', '0', [['0', T.off], ['1', t.fps_small], ['2', t.fps_full]]), select(t.corner, 'RSX_PERF_CORNER', 'tl', Object.entries(t.corners)), toggle(t.intro, 'TM_SKIP_INTRO', true)),
      card(t.menu_title, toggle(t.menu, 'TM_GAME_MENU', true), select(t.menu_solid, 'TM_MENU_OPACITY', '90', [['100', t.solid], ...['90', '80', '70', '60', '50', '40', '25'].map(n => [n, n + '%'])]), select(t.menu_size, 'TM_MENU_SIZE', '100', ['75', '90', '100', '115', '130', '150'].map(n => [n, n + '%'])), toggle(t.menu_full, 'TM_MENU_FULL', false)),
      card(t.launcher, flip(t.motion, is_on('TM_LAUNCHER_MOTION', true), on => { set('TM_LAUNCHER_MOTION', on ? 1 : 0); be_calm(!on); })),
      job_card('shaders'),
      card(t.shaders, S.installed ? row(t.prepare, state, h('button', { className: 'btn', disabled: job_on() || !!S.running, onclick: () => start_job('shaders') }, ready === 'ready' ? t.prepare_again : t.prepare_button)) : null, row(t.saved, h('span', { className: 'soft' }, `${S.shaders} · ${size(S.shader_bytes)}`)))];
  },
  saves() {
    const box = h('div'), t = T.saves; box.style.display = 'contents';
    const pct = n => `${Math.floor(n * 100 / 18)}%`, info = i => i.error || (i.slots.length ? i.slots.map(s => (i.slots.length > 1 ? `${t.slot}${s.slot}: ` : t.story) + pct(s.events)).join(' · ') : t.no_story);
    const change = async (msg, ...what) => { const d = await act(...what); if (d) { draw(d); toast(msg); } };
    function draw(d) {
      const live = d.live, slots = live && live.slots || []; const list = [];
      list.push(row(live ? [t.live, info(live)] : [t.live, t.no_live], live ? h('span', { className: 'good' }, t.in_use) : null, live && !live.error ? btn(t.keep, async () => { const n = await dialog(t.keep, t.keep_ask, t.keep, 'My save'); if (n) change(t.kept, 'save_keep', n); }) : null));
      for (const k of d.kept) list.push(row([k.name, info(k.info)], k.info.error ? null : btn(t.use, async () => { if (await dialog(t.use, `${t.use_ask} "${k.name}".`, t.use)) change(t.done, 'save_use', k.name); })));
      const parts = [card(t.yours, list)];
      const edit = [];
      if (slots.length) {
        const which = h('select', { 'aria-label': t.slot, onchange: () => { how.value = slots[which.selectedIndex].events; } }, slots.map(s => h('option', { value: s.slot }, t.slot + s.slot)));
        const how = h('select', { id: 'story', 'aria-label': t.progress[0] }, t.heroes.map((n, c) => h('optgroup', { label: n }, Array.from({ length: c === 2 ? 7 : 6 }, (_, i) => h('option', { value: c * 6 + i }, `${c * 6 + i}${t.events} (${pct(c * 6 + i)})`))))); how.value = slots[0].events;
        edit.push(row(t.progress, slots.length > 1 ? which : null, how, btn(t.apply, () => change(t.done, 'save_story', which.value, how.value)), btn(t.whole, () => change(t.done, 'save_story', which.value, 18))));
      }
      if (live && !live.error) edit.push(row(t.forever, d.unlocked && is_on('TM_DLC', true) ? h('span', { className: 'good' }, t.is_open) : btn(t.forever_button, async () => { if (await dialog(t.forever[0], t.forever_ask, t.forever_button)) { const now = await act('save_unlock'); if (now) { await set('TM_DLC', 1); draw(now); toast(t.done); } } })));
      edit.push(toggle(t.unlock, 'TM_UNLOCK_ALL', false));
      const when = d.last && d.last.replace(/^(\d{4})(\d\d)(\d\d)-(\d\d)(\d\d)(\d\d).*/, '$1-$2-$3 $4:$5:$6');
      edit.push(row([t.undo[0], when ? t.undo[1] + when : t.no_undo], h('button', { className: 'btn', disabled: !when, onclick: async () => { if (await dialog(t.undo_button, t.undo_ask, t.undo_button)) change(t.undone, 'save_undo'); } }, t.undo_button)));
      parts.push(card(t.edit, edit)); if (results) parts.push(results); box.replaceChildren(...parts);
    }
    let results = null;
    const clock = s => `${Math.floor(s / 60)}:${(s % 60).toFixed(2).padStart(5, '0')}`;
    act('records').then(list => {
      const best = new Map(); for (const r of (list || []).filter(r => r.event)) { const k = r.event * 4 + r.hard, b = best.get(k); best.set(k, { ...(b && b.secs <= r.secs ? b : r), n: (b ? b.n : 0) + 1 }); }
      const lines = [...best].sort((a, b) => a[0] - b[0]).map(([, r]) => row([`${t.event}${r.event} · ${t.hard[r.hard] ?? ''}`, `${r.when} · ${r.n}${t.times}`], h('b', {}, clock(r.secs))));
      const maps = new Map(); for (const r of (list || []).filter(r => r.map)) { const m = maps.get(r.map) || { n: 0, won: 0, kills: 0 }; m.n++; m.kills = Math.max(m.kills, r.kills); if (r.result === 'won') { m.won++; if (!m.best || r.secs < m.best) m.best = r.secs; } maps.set(r.map, m); }
      const fights = [...maps].map(([k, m]) => with_photo(k, row([T.arena.maps[k] ?? k, t.fights(m)], h('b', {}, m.best ? clock(m.best) : ''))));
      results = h('div', {}, card(t.results, lines.length ? lines : row(t.no_results)), card(t.challenges, fights.length ? [row([t.totals[0], t.total(totals(list || []))]), ...fights] : row(t.no_challenges))); results.style.display = 'contents'; if (box.childElementCount) box.append(results);
    });
    act('saves').then(d => d && draw(d));
    return [head(T.pages.saves, t.sub, btn(t.import, async () => { const d = await act('save_import'); if (d) { draw(d); toast(t.imported); } }), btn(t.open, () => act('open', 'saves'))), box];
  },
  game() {
    const t = T.game, said = h('span', { className: 'soft' }), found = h('div'); found.style.display = 'contents';
    const verify = btn(t.verify_button, async () => {
      verify.disabled = true; said.className = 'soft'; said.textContent = t.verifying; const v = await act('verify'); verify.disabled = false; if (!v) { said.textContent = ''; return; }
      said.className = v.ok ? 'good' : 'bad'; said.textContent = v.ok ? t.all_good(v.files, size(v.bytes)) : v.elf === 'missing' ? t.elf_missing : v.elf !== 'ok' ? t.elf_other : v.bad ? t.empty(v.bad, v.first) : t.few(v.files);
    });
    const choose = async what => {
      const c = await act('choose', what); if (!c) return; if (c.supported) { chosen.source = c; }
      const known = !!c.id; found.replaceChildren(h('section', { className: 'card' }, h('h2', {}, c.path),
        row([t.release, ''], h('span', { className: c.supported ? 'good' : 'bad' }, known ? `${c.id}${c.version ? ' · ' + c.version : ''}: ${c.supported ? t.supported : t.later}` : t.no_game)),
        known ? row([t.program, ''], h('span', { className: c.eboot === 'plain' ? 'good' : c.eboot === 'self' ? 'warn' : 'bad' }, t.eboot[c.eboot])) : null)); found.firstChild.scrollIntoView({ block: 'nearest' });
      if (!S.installed) draw_setup();
    };
    const setup = h('section', { className: 'card' });
    async function look() { tool_list = null; draw_setup(); tool_list = await act('tools') ?? []; draw_setup(); }
    function draw_setup() {
      const missing = (tool_list || []).filter(x => !x.found), source = S.files || S.has_disc || chosen.source, copy = chosen.source || S.disc, kind = copy ? copy.eboot : '';
      // EBOOT.elf is optional; it is missed only when the copy's own program is encrypted, or the build could not use it
      const asks = !S.files && source && (kind === 'self' || kind === 'missing' || (S.job && S.job.wrong === 'eboot' && chosen.tried === chosen.source)), program = !!chosen.eboot && chosen.eboot.state === 'ok', auto = kind === 'self' && !(chosen.auto && S.job && S.job.wrong === 'eboot');      // auto: RPCS3 can do it
      const go_on = tool_list && tool_list.length && !missing.length && source && (S.files || kind !== 'disc') && !job_on();
      const pick_program = async () => { const c = await act('choose_eboot'); if (c) { chosen.eboot = c; draw_setup(); } };
      setup.replaceChildren(h('h2', {}, t.setup), h('div', { className: 'soft' }, t.setup_sub),
        row(t.source, h('span', { className: source ? 'good path' : 'soft' }, chosen.source ? chosen.source.path.split(/[\\/]/).filter(Boolean).pop() : source ? t.source_there : ''), btn(t.choose_iso, () => choose('iso')), btn(t.choose_folder, () => choose('folder'))),
        S.files ? null : row(t.eboot_row, h('span', { className: program ? 'good' : chosen.eboot ? 'bad' : asks ? 'warn' : 'soft' }, chosen.eboot ? t.eboot_state[chosen.eboot.state] : asks ? auto ? t.eboot_auto : t.eboot_asks : t.eboot_not), btn(t.choose_eboot, pick_program)),
        row(t.tools, h('span', { className: !tool_list ? 'soft' : missing.length ? 'warn' : 'good' }, !tool_list ? t.looking : missing.length ? '' : t.all_there), tool_list ? btn(t.look, look) : null, missing.length ? h('button', { className: 'btn hot', disabled: job_on(), onclick: async () => { if (await dialog(t.install_all, t.install_ask + '\n\n' + missing.map(x => x.name).join('\n'), t.install_all)) start_job('tools'); } }, t.install_all) : null),
        ...missing.map(x => row([x.name, x.get], btn(t.install, () => act('install', x.name)))),
        h('div', { className: 'row' }, h('div', { className: 'what' }), h('button', { className: 'btn hot', disabled: !go_on, onclick: async () => { const rpcs3 = asks && !program && auto; if (rpcs3) { if (!await dialog(t.auto_dialog[0], t.auto_dialog[1], t.auto_dialog[2])) return; } else if (asks && !program) { if (await dialog(t.eboot_dialog[0], t.eboot_dialog[1], t.choose_eboot)) pick_program(); return; }
          chosen.tried = chosen.source; chosen.auto = rpcs3; start_job('setup', chosen.source ? chosen.source.path : '', program ? chosen.eboot.path : '', '', rpcs3 ? 'rpcs3' : ''); } }, t.begin)));
    }
    if (!S.installed) { draw_setup(); if (!tool_list && S.can_rebuild) look(); }
    return [head(T.pages.game, t.sub), job_card('setup', 'build', 'tools'), S.installed || !S.can_rebuild ? null : setup,
      card(t.installed, row([S.files ? t.state[0] : t.missing, S.root], S.installed ? h('span', { className: 'good' }, T.play.ready) : null, btn(t.open, () => act('open', 'game'))), S.files ? row(t.verify, said, verify) : null, S.can_rebuild && S.installed ? row(t.rebuild, h('button', { className: 'btn', disabled: job_on() || !!S.running, onclick: async () => { if (await dialog(t.rebuild[0], t.rebuild[1], t.rebuild_button)) start_job('build'); } }, t.rebuild_button)) : null, row(t.log, btn(t.log_button, () => act('open', 'log'))), row(t.report, btn(t.report_open, () => act('open', 'reports')), btn(t.report_button, make_report))),
      update_card(),
      S.installed ? card(t.extra, toggle(t.dlc, 'TM_DLC', true)) : null,
      !S.installed && S.can_rebuild ? null : h('div', {}, h('h2', {}, t.check), h('div', { className: 'soft' }, t.check_sub)),
      !S.installed && S.can_rebuild ? null : h('div', { className: 'two pick' }, h('div', { className: 'card' }, h('h2', {}, t.iso), h('div', { className: 'soft' }, t.iso_sub), btn(t.choose_iso, () => choose('iso'), true)), h('div', { className: 'card' }, h('h2', {}, t.folder), h('div', { className: 'soft' }, t.folder_sub), btn(t.choose_folder, () => choose('folder')))),
      found];
  },
};
async function start() { const b = $('#play'); b.disabled = true; b.classList.add('on'); stage.surge = 1.6; kindle(); if (!await act('play')) { b.disabled = false; b.classList.remove('on'); } }
// pages without a button of their own in the dock; they stand behind the one named here
const BEHIND = { profiles: 'graphics', benchmark: 'performance' }, dock_of = p => BEHIND[p] ?? p;
function show() {
  if (S.setup) page = 'install'; document.querySelector('nav').hidden = !!S.setup;
  be_calm(!is_on('TM_LAUNCHER_MOTION', true));
  if (stop_listening) stop_listening();
  for (const b of $('#links').children) b.dataset.page === dock_of(page) ? b.setAttribute('aria-current', 'page') : b.removeAttribute('aria-current');
  $('#page').className = page; document.body.dataset.page = page; stage.want = page === 'play' ? 1 : 0;
  $('#page').replaceChildren(...pages[page]().filter(Boolean)); $('#page').scrollTop = 0; kindle();
}
function go(p) {   // the new page comes in from the side its button is on
  const order = Object.keys(T.pages), side = Math.sign(order.indexOf(dock_of(p)) - order.indexOf(dock_of(page)) || (BEHIND[p] ? 1 : BEHIND[page] ? -1 : 0)), b = $(`#links [data-page=${dock_of(p)}]`).getBoundingClientRect(); page = p; show(); refresh_quietly();
  if (!side || calm.matches) return; strike(b.left + b.width / 2, b.top, 16, .8);
  [...$('#page').children].forEach((e, i) => e.animate([{ opacity: 0, translate: `${side * 60}px 0` }, { opacity: 1, translate: '0 0' }], { duration: 320, delay: Math.min(i, 6) * 40, easing: 'cubic-bezier(.2,.8,.2,1)', fill: 'backwards' }));
}
async function refresh_quietly() { try { S = await ask('state'); } catch { /* the page keeps what it has */ } }

// ---- the dock ----
const ICONS = { play: 'M7 4l13 8-13 8z', hud: 'M3 5h18v14H3zM6.500 8h3v3h-3zM6 16h5M15 16h3M12 12h.01', graphics: 'M3 5h18v11H3zM8 20h8M12 16v4', controls: 'M7 7h10a5 5 0 0 1 4.6 7l-1 3.2a2 2 0 0 1-3.4.7L15 15H9l-2.200 2.900a2 2 0 0 1-3.400-.7l-1-3.200A5 5 0 0 1 7 7zM8 9.500v3M6.500 11h3M16 11h.01',
  performance: 'M4.200 18a9 9 0 1 1 15.600 0M12 14l4-5.500M12 14h.01', saves: 'M4 4h12l4 4v12H4zM8 4v5h7V4M8 20v-6h8v6', replays: 'M4 12a8 8 0 1 0 2.600-5.900M4 4v4.500h4.500M10.500 9l5 3-5 3z', trophies: 'M7 4h10v5a5 5 0 0 1-10 0zM7 6H4v1.500a3 3 0 0 0 3 3M17 6h3v1.500a3 3 0 0 1-3 3M12 14v4M8.500 20h7M10 18h4', online: 'M12 3a9 9 0 1 0 0 18 9 9 0 0 0 0-18zM3 12h18M12 3c5 5 5 13 0 18M12 3c-5 5-5 13 0 18', arena: 'M3 19l6-11 4 7 2.500-4L21 19zM17 5.500h.01', cheats: 'M12 3l2.600 5.600 6.100.700-4.500 4.200 1.200 6L12 16.500 6.600 19.500l1.200-6L3.300 9.300l6.100-.700z', mods: 'M10 4h4v3a2 2 0 1 0 4 0h2v13H4V7h3a1.500 1.500 0 1 0 3 0z', game: 'M3 6h6l2 2.500h10V19H3z' };
function icon(p) {
  const s = document.createElementNS('http://www.w3.org/2000/svg', 'svg'), d = document.createElementNS('http://www.w3.org/2000/svg', 'path');
  s.setAttribute('viewBox', '0 0 24 24'); s.setAttribute('aria-hidden', 'true'); d.setAttribute('d', ICONS[p]); s.append(d); return s;
}
const touched = b => !b.disabled && b.matches(':hover,:focus-visible');
$('#links').append(...Object.entries(T.pages).map(([p, name]) => { const b = h('button', { onclick: () => { if (p !== page) go(p); } }, icon(p), h('span', { 'data-bold': T.dock[p] ?? name }, T.dock[p] ?? name)); b.dataset.page = p; return b; }));
$('#links').addEventListener('keydown', e => {
  const step = { ArrowRight: 1, ArrowLeft: -1 }[e.key], all = [...$('#links').children], b = step && all[all.indexOf(document.activeElement) + step];
  if (b) { e.preventDefault(); b.focus(); go(b.dataset.page); }
});
$('#links').addEventListener('pointerover', kindle); $('#links').addEventListener('pointerout', kindle);
let runner = null;   // the flame that runs along the dock from the old button to the new one
burn_licks($('#licks'), 50, 66, dt => {
  const c = $('#licks').getBoundingClientRect(), list = [...$('#links').children].map(b => { const r = b.getBoundingClientRect(), here = b.dataset.page === dock_of(page); return { x: r.left - c.left + r.width / 2, half: r.width / 2 - 8, top: c.bottom - r.top - 4, want: here ? 1 : touched(b) ? .5 : 0 }; });
  const goal = list[Object.keys(T.pages).indexOf(dock_of(page))]; runner ??= goal.x; runner = toward(runner, goal.x, dt, 9, 9); const far = Math.abs(goal.x - runner);
  return [...list, { x: runner, half: 26, top: goal.top - 8, want: far > 24 ? 1 : 0 }];
});
const play_fire = h('canvas', { 'aria-hidden': 'true' });
burn_licks(play_fire, 74, 80, () => {
  const b = play_fire.nextElementSibling, c = play_fire.getBoundingClientRect(), r = b.getBoundingClientRect(), hot = touched(b); stage.want = page !== 'play' ? 0 : hot || b.matches('.on') ? 1.2 : 1; if (r.width) { stage.x = r.left + r.width / 2; stage.y = r.top + r.height / 2; }
  return [{ x: r.left - c.left + r.width / 2, half: r.width / 2 - 8, top: c.bottom - r.top - 4, want: hot ? 1 : b.disabled && !b.matches('.on') ? 0 : .42 }];
});
fire_rests = () => document.hidden || !!S.running && !document.hasFocus();
burn_stage($('#fire'));
// extras.js, the last script, asks for the state and shows the first page
