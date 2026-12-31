// Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
'use strict';
// Profiles: the settings under a name, to switch between and to share (launcher/profiles.cpp checks every value; here are only the words for them).
const yes_no = v => v === '1' ? T.on : T.off, percent = v => v + '%', of_list = l => v => l[v] ?? v, plain = v => v;
const SETTING_WORDS = (() => {
  const g = T.graphics, c = T.controls, p = T.performance, hud = T.hud, w = T.profiles;
  const o = { PS3_BORDERLESS: [g.borderless, yes_no], PS3_WINDOW: [g.window, v => v.replace('x', ' x ')], TM_FPS: [g.fps, v => v === '0' ? g.no_limit : v + ' fps'], RSX_VSYNC: [g.vsync, of_list(g.vsyncs)], RSX_REFLEX: [g.reflex, of_list([T.off, T.on, g.boost])],
    RSX_RENDER_SCALE: [g.scale, v => g['scale' + v] ?? v], RSX_FSR: [g.fsr, yes_no], RSX_FSR_SHARPNESS: [g.sharp, of_list(g.sharps)], TM_NO_MLAA: [g.aa, v => v === '1' ? T.off : T.on], TM_DRAW_DISTANCE: [g.distance, of_list(g.distances)], TM_PS3_BLUR: [g.blur, yes_no],
    TM_UPSCALER: [g.upscaler, v => g.upscalers[v]?.[0] ?? T.off], TM_UPSCALE: [g.up_how, v => g['up_' + v] ?? v], TM_HD: [g.hd, yes_no], TM_WIDE: [g.wide, of_list(g.wides)], TM_FOV: [g.fov, percent], TM_HDR: [g.hdr, v => v === 'off' ? T.off : g.hdr_auto], TM_HDR_WHITE: [g.hdr_white, v => v + ' nits'], TM_HDR_HIGHLIGHTS: [g.hdr_high, percent], TM_FILM: [g.replay, yes_no], TM_MOOD: [T.arena.mood, v => v === 'random' ? T.arena.mood_random : v ? named(v) : T.arena.mood_own],
    PAD_KEYS: [w.keys, v => v ? w.own_keys : w.default_keys], PAD_BUTTONS: [w.buttons, v => v ? w.own_keys : w.default_keys], PAD_PLAYERS: [c.players, of_list(c.player)], PAD_VIBRATION: [c.vibration, percent], PAD_DEADZONE_LEFT: [c.dead_left, v => v === 'fine' ? c.fine : v + '%'], PAD_DEADZONE_RIGHT: [c.dead_right, v => v === 'fine' ? c.fine : v + '%'], PAD_SENS_RIGHT: [c.sens, percent], PAD_INVERT_RIGHT_Y: [c.invert, yes_no], PAD_LIGHT_BAR: [c.light, yes_no], PAD_DASH: [c.dash, yes_no], TM_PAD_STYLE: [c.style, of_list({ auto: T.auto, ps: c.ps, xbox: c.xbox })], TM_MENU_MOUSE: [c.mouse, yes_no],
    TM_HUD: [hud.all, yes_no], TM_CROSSHAIR: [[T.crosshair.title], v => v ? named(v) : T.crosshair.own], TM_CROSSHAIR_SIZE: [w.aim_size, percent], TM_HIGH_PERF: [p.high, yes_no], TM_JQ_WORKERS: [p.jobs, v => v || T.auto], TM_JQ_EXTRA: [w.jobs_more, v => v || T.auto], TM_SOUND_CORE: [p.sound, v => v ? yes_no(v) : T.auto], RSX_SHOW_FPS: [p.fps, of_list([T.off, p.fps_small, p.fps_full])], RSX_PERF_CORNER: [w.corner, of_list(p.corners)],
    TM_HUD_RADAR: [hud.radar, of_list(hud.radars)], TM_SOUND_MUSIC: [T.sound.music, percent], TM_SOUND_EFFECTS: [T.sound.effects, percent], TM_SOUND_VOICES: [T.sound.voices, percent], TM_SOUND_FORMAT: [T.sound.format, of_list(T.sound.formats)], TM_SUBTITLES: [T.sound.subtitles, yes_no],
    TM_SKIP_INTRO: [p.intro, yes_no], TM_GAME_MENU: [p.menu, yes_no], TM_MENU_OPACITY: [w.menu_solid, percent], TM_MENU_SIZE: [w.menu_size, percent], TM_MENU_FULL: [w.menu_full, yes_no], TM_LAUNCHER_MOTION: [p.motion, yes_no], TM_TROPHY_NOTE: [w.trophies, of_list(T.trophies.notes)] };
  for (const [k, t] of Object.entries(hud.parts)) o['TM_HUD_' + k] = [['HUD: ' + t[0]], yes_no];
  for (const [k, t] of Object.entries(hud.sliders)) o['TM_HUD_' + k] = [['HUD: ' + t[0]], percent];
  return o;
})();
const setting_title = n => SETTING_WORDS[n]?.[0][0] ?? n, setting_value = (n, v) => v === '~' ? T.profiles.own_value : (SETTING_WORDS[n]?.[1] ?? plain)(v);
// a profile in a few words: how it draws
const profile_words = s => [s.TM_UPSCALER !== 'off' && T.graphics.upscalers[s.TM_UPSCALER] ? T.graphics.upscalers[s.TM_UPSCALER][0] + (s.TM_UPSCALE !== 'native' ? ` (${T.profiles.short[s.TM_UPSCALE] ?? s.TM_UPSCALE})` : '') : '', { 1: '720p', 2: '1440p', 3: '4K' }[s.RSX_RENDER_SCALE], setting_value('TM_FPS', s.TM_FPS), s.TM_WIDE !== 'off' ? setting_value('TM_WIDE', s.TM_WIDE) : '', s.TM_HD === '1' ? T.profiles.hd : ''].filter(Boolean).join(' · ');
const old_new = c => h('span', { className: 'oldnew' }, h('span', { className: 'soft' }, setting_value(c.name, c.from)), ' → ', h('b', {}, setting_value(c.name, c.to)));
// what a profile would change, to be agreed to; add: it comes from somebody else and goes into the list as well. Resolves to true when it is in use
function profile_dialog(look, code, add) {
  return new Promise(done => {
    const w = T.profiles, groups = [...new Set(look.changes.map(c => c.group))], on = new Set(groups), can = () => look.changes.some(c => on.has(c.group) && !c.no); let used = false;
    const use = btn(add ? w.add_use : w.use, async () => { use.disabled = true; if (add && !await act('profile_add', code)) return; const r = await act('profile_use', code, [...on].join(',')); if (r === undefined) { use.disabled = false; return; } used = true; await refresh_quietly(); toast(w.used); d.close(); }, true); use.disabled = !can();
    const d = h('dialog', { id: 'profile', onclose: () => { d.remove(); done(used); } }, h('h2', {}, look.name), h('p', { className: 'small' }, look.changes.length ? w.changes(look.changes.length) : w.no_changes),
      h('div', { className: 'changes' }, groups.map(g => h('section', {}, flip([w.groups[g]], true, yes => { yes ? on.add(g) : on.delete(g); use.disabled = !can(); }), look.changes.filter(c => c.group === g).map(c => h('div', { className: 'change' }, h('span', {}, setting_title(c.name)), c.no ? h('span', { className: 'warn' }, w.not_here[c.no]) : old_new(c)))))),
      h('p', { className: 'small' }, w.never), h('div', {}, btn(T.cancel, () => d.close()), add ? btn(w.add, async () => { if (await act('profile_add', code)) { toast(w.added); d.close(); } }) : null, use));
    document.body.append(d); d.showModal();
  });
}
async function take_profile(code) { const look = await act('profile_look', code); if (look) { await profile_dialog(look, code, true); if (page === 'profiles') again(); } }
// keeps the settings of now under a name; draw: gets the new list
async function save_profile(draw) {
  const w = T.profiles, n = await dialog(w.save, w.save_ask, w.save, w.first_name, 32); if (!n) return; const d = await act('profiles'), there = d && d.list.some(p => p.name.toLowerCase() === n.toLowerCase()); if (there && !await dialog(w.over, w.over_ask(n), w.over)) return;
  const now = await act('profile_save', n, there ? 'over' : ''); if (now) { draw(now); toast(w.saved); }
}
pages.profiles = function () {
  const w = T.profiles, box = h('div'); box.style.display = 'contents'; const change = async (msg, ...what) => { const d = await act(...what); if (d) { draw(d); if (msg) toast(msg); } };
  const save = () => save_profile(d => { draw(d); draw_top(); });
  async function share(p) {
    const d = h('dialog', { onclose: () => d.remove() }, h('h2', {}, w.share + ': ' + p.name), h('p', {}, w.share_ask), h('pre', { className: 'code' }, p.code), h('div', {}, btn(T.cancel, () => d.close()),
      btn(w.share_file, async () => { d.close(); if (await act('profile_export', p.name)) toast(w.share_done); }), btn(w.share_copy, async () => { d.close(); if (await act('copy', p.code)) toast(w.share_copied); }, true)));
    document.body.append(d); d.showModal();
  }
  const line = p => row([p.name, profile_words(p.set)], p.used ? h('span', { className: 'good' }, w.in_use) : btn(w.use, async () => { const text = await act('profile_text', p.name), look = text && await act('profile_look', text); if (look && await profile_dialog(look, text, false)) again(); }, true),
    btn(w.share, () => share(p)), p.used ? null : btn(w.over, async () => { if (await dialog(w.over, w.over_ask(p.name), w.over)) change(w.saved, 'profile_save', p.name, 'over'); }), btn(w.rename, async () => { const n = await dialog(w.rename, '', w.rename, p.name, 32); if (n && n !== p.name) change('', 'profile_rename', p.name, n); }), btn(w.remove, async () => { if (await dialog(w.remove, w.remove_ask(p.name), w.remove)) change('', 'profile_delete', p.name); }));
  const draw = d => box.replaceChildren(card(w.present, row([d.list.find(p => p.used)?.name ?? w.unsaved, profile_words(d.now)], btn(w.save, save, !d.list.some(p => p.used)))), card(w.yours, d.list.length ? d.list.map(line) : row(w.none)));
  act('profiles').then(d => d && draw(d));
  return [head(w.title, w.sub, btn(w.back, () => go(tab_of(page)))), box,
    card(w.get, row(w.get_code, btn(w.paste, async () => { const t = await dialog(w.paste, w.paste_sub, w.paste_look, '', 6000); if (t) take_profile(t); })), row(w.get_file, btn(w.choose, async () => { const t = await act('profile_file'); if (t) take_profile(t); }))),
    card(w.good_to_know, h('div', { className: 'row' }, h('div', { className: 'what small' }, w.what)))];
};
