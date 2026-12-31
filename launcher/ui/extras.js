// Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
'use strict';
// Sharing designs by a code, the report for a problem, and updates of the launcher itself.

// SYE1:<name>;key=value;...   readable, so that everybody can see what is in it; the program checks every value again when it is stored
const CODE_KEYS = ['map', ...Object.keys(LOOK), ...TINT, ...Object.keys(RULE), ...MAP_KEYS];
const design_code = (name, d) => 'SYE1:' + [encodeURIComponent(name), ...CODE_KEYS.filter(k => k in d).map(k => `${k}=${String(d[k]).replace('#', '')}`)].join(';');
function design_from_code(text) {
  const m = /SYE1:([^\s;]*)((?:;[^\s;]*)*)/.exec(text); if (!m) return null;
  let name = 'Shared'; try { name = decodeURIComponent(m[1]).replace(/[^A-Za-z0-9 -]/g, '-').trim().slice(0, 32) || name; } catch { /* a damaged name */ }
  const d = {};
  for (const part of m[2].split(';')) {
    const i = part.indexOf('='), k = part.slice(0, i), v = part.slice(i + 1), range = LOOK[k] ?? RULE[k];
    if (i < 1 || !CODE_KEYS.includes(k)) continue;
    if (range) { if (/^-?\d{1,4}(\.\d{1,3})?$/.test(v)) d[k] = Math.min(range[1], Math.max(range[0], +v)); }
    else if (k === 'map') { if (Object.hasOwn(T.arena.maps, v)) d[k] = v; }
    else if (MAP_KEYS.includes(k)) { if (edits_read(k, v)) d[k] = v; }
    else if (/^[0-9a-f]{6}$/i.test(v)) d[k] = '#' + v.toLowerCase();
  }
  return Object.keys(d).length ? { name, d } : null;
}

async function make_report() {
  const t = T.game, words = await dialog(t.report[0], t.report_ask, t.report_button, '', 500); if (words === null) return;
  const name = await act('report', words); if (name) report_dialog({ kind: 'asked', text: '', file: name });
}
// something went wrong and the program has made a report by itself: what it was, and what to do with the file. Nothing is sent.
function report_dialog(r) {
  return new Promise(done => {
    const t = T.report, d = h('dialog', { id: 'report', onclose: () => { d.remove(); done(); } }, h('h2', {}, t.titles[r.kind] ?? t.titles.job), r.text ? h('p', {}, tell(r.text)) : null,
      r.file ? [h('p', { className: 'good' }, t.ready), h('p', { className: 'small' }, r.file), h('p', { className: 'small' }, t.how)] : h('p', { className: 'warn' }, t.not_made),
      h('div', {}, btn(t.close, () => d.close()), r.file ? [btn(t.show, () => act('report_show', r.file)), btn(t.copy, async () => { if (await act('report_copy', r.file)) toast(t.copied); }), btn(t.discord, async () => { if (await act('report_copy', r.file)) toast(t.copied); act('discord'); }, true)] : null));
    document.body.append(d); d.showModal();
  });
}
let telling = false;
async function tell_reports() {
  if (telling) return; telling = true;
  try { for (let r; (r = await ask('made_report'));) await report_dialog(r); } catch { /* the next event asks again */ } telling = false;
}

// The description of a release on GitHub, without what makes no sense in the launcher. Only text is made of it, never a link or HTML.
const NOT_NEWS = /^\||^For 64-bit|^The other files|Download one of|releases\/latest|#install\)|issues\/new|^\*\*You (?:already )?have /;
const news_text = body => body.replace(/\r/g, '').split(/\n\s*\n/).map(p => p.trim()).filter(p => p && !NOT_NEWS.test(p)).join('\n\n').replace(/!?\[([^\]\n]*)\]\([^)\s]+\)/g, '$1');
function later_than(a, b) { const x = a.split('.').map(Number), y = b.split('.').map(Number); for (let i = 0; i < 3; i++) if (x[i] !== y[i]) return x[i] > y[i]; return false; }
function releases_of(text, mine) {      // [{version, date, newer, text}], the newest first; a damaged list is none
  let all; try { all = JSON.parse(text); } catch { return []; }
  return (Array.isArray(all) ? all : []).filter(r => r && !r.draft && !r.prerelease && /^v?\d+\.\d+\.\d+$/.test(r.tag_name) && typeof r.body === 'string')
    .map(r => { const version = r.tag_name.replace('v', ''); return { version, date: String(r.published_at ?? '').slice(0, 10), newer: later_than(version, mine), text: news_text(r.body.slice(0, 20000)) }; })
    .filter(r => r.text).sort((a, b) => later_than(a.version, b.version) ? -1 : 1);
}
function said(text) {
  const out = []; let list = null;
  const words = s => s.split(/(\*\*[^*]+\*\*|`[^`]+`)/).filter(Boolean).map(w => /^\*\*.+\*\*$/.test(w) ? h('b', {}, w.slice(2, -2).replace(/`/g, '')) : /^`.+`$/.test(w) ? h('code', {}, w.slice(1, -1)) : w);
  for (const line of text.split('\n')) {
    const l = line.trim();
    if (/^[-*\u2022]\s/.test(l)) { if (!list) out.push(list = h('ul')); list.append(h('li', {}, words(l.slice(1).trim()))); }
    else { list = null; if (l) out.push(h('p', {}, words(l.replace(/^#+\s+(.*)$/, '**$1**')))); }
  }
  return out;
}
const news_of = u => { const all = releases_of(u.releases, S.version), fresh = all.filter(n => n.newer); return u.newer ? fresh.length || !u.notes ? fresh : [{ version: u.version, date: '', text: u.notes }] : all.slice(0, 3); };
function whats_new(u) {      // resolves to true when the update is wanted
  const t = T.game;
  return new Promise(done => {
    const d = h('dialog', { className: 'news', onclose: () => { d.remove(); done(d.returnValue === 'ok'); } }, h('h2', {}, t.whats_new), h('p', { className: 'small' }, u.newer ? t.update_there(u.version) + ' ' + t.update_yours(S.version) : t.update_newest),
      h('div', { className: 'said', tabIndex: 0 }, news_of(u).map(n => h('section', {}, h('h3', {}, n.version, h('span', { className: 'small' }, n.date)), said(n.text)))),
      u.newer && S.updates === 'on' ? h('p', { className: 'small' }, t.update_ask(u.version, '')) : null,
      h('div', {}, btn(u.newer && S.updates === 'on' ? t.update_later : t.news_close, () => d.close('')), u.newer && S.updates === 'on' ? btn(t.update_button, () => d.close('ok'), true) : null));
    document.body.append(d); d.showModal();
  });
}
// The window opens by itself once for each version; after "Later" a line at the edge says it at every start.
const news_seen = v => { try { const was = localStorage.getItem('news'); if (v) localStorage.setItem('news', v); return was; } catch { return null; } };

let update_there = null;
async function look_for_update(asked) {      // at every start of the launcher, and with the button
  if (S.rebuild_due && S.files && !asked) toast(T.game.due[0], false, [T.play.setup, () => go('game')]);
  if (S.updates === 'off' || !asked && (S.updates !== 'on' || !is_on('TM_UPDATE_CHECK', true))) return;
  let u; try { u = await ask('update_check'); } catch (e) { if (asked) toast(e.message, true); return; }      // at the start nobody has to know that there is no network
  if (!u) return;
  if (u.newer) {
    update_there = u; if (page === 'general') again();
    const busy = document.querySelector('dialog[open]') || S.running || job_on();
    if (asked || (!busy && news_seen() !== u.version)) { news_seen(u.version); await install_update(); }
    else toast(T.game.update_there(u.version), false, [T.game.whats_new, install_update]);
  } else if (asked) { if (news_of(u).length) await whats_new(u); else toast(T.game.update_newest); }
}
async function install_update() {
  const t = T.game; if (!await whats_new(update_there)) return;
  toast(t.update_loading); await act('update_install');
}
function update_card() {
  const t = T.game, on = S.updates === 'on', say = on ? '' : S.updates === 'source' ? t.update_source : t.update_none;
  return card(t.updates, S.rebuild_due && S.files ? row(t.due, h('button', { className: 'btn hot', disabled: job_on() || !!S.running, onclick: () => start_job('setup') }, t.due_button)) : null,
    row([t.update_now[0], t.update_now[1] + S.version + (say ? '. ' + say : '')], S.updates === 'off' ? null : update_there && on ? btn(t.whats_new, install_update, true) : btn(t.update_look, () => look_for_update(true))),
    on ? toggle(t.update_auto, 'TM_UPDATE_CHECK', true) : null);
}

// ---- cheats (src/cheats.cpp) ----
pages.cheats = function () {
  const t = T.cheats, all = Object.keys(t.names), on = () => val('TM_CHEATS', '').split('|').filter(k => all.includes(k));
  const keep = names => names.length ? set('TM_CHEATS', all.filter(k => names.includes(k)).join('|')) : unset('TM_CHEATS');
  return [head(T.pages.cheats, t.sub, btn(on().length < all.length ? t.all : t.none, async () => { await keep(on().length < all.length ? all : []); again(); }, true)),
    card(t.list, all.map(k => flip(t.names[k], on().includes(k), yes => keep([...on().filter(x => x !== k), ...(yes ? [k] : [])])))),
    card(t.note, h('div', { className: 'row' }, h('div', { className: 'what small' }, t.note_sub)), row(t.more, btn(t.more_go, () => go('arena'))))];
};

// ---- replays (src/replay_world.cpp) ----
pages.replays = function () {
  const t = T.replays, box = h('div'); box.style.display = 'contents'; const id = r => [r.file, r.kept ? 1 : 0];
  async function share(r) {
    const d = h('dialog', { onclose: () => d.remove() }, h('h2', {}, t.share), h('p', {}, t.share_ask), h('div', {}, btn(T.cancel, () => d.close()),
      btn(t.share_file, async () => { d.close(); if (await act('replay_export', ...id(r))) toast(t.share_done); }), btn(t.share_copy, async () => { d.close(); if (await act('replay_copy', ...id(r))) toast(t.share_copied); }, true)));
    document.body.append(d); d.showModal();
  }
  function line(r) {
    const own = r.kept ? r.file.slice(0, -9) : '', map = T.arena.maps[r.map] ?? r.map, when = r.made.replace(/ (\d\d)-(\d\d)-(\d\d)$/, ' $1:$2'), named = own && !/^\d{4}-\d\d-\d\d \d\d-/.test(own);
    const change = async (msg, ...what) => { const l = await act(...what); if (l) { draw(l); if (msg) toast(msg); } };
    const bin = btn(t.remove, async () => { if (await dialog(t.remove, t.remove_ask, t.remove)) change('', 'replay_delete', ...id(r)); });
    if (!r.good) return row([r.file, t.damaged], bin);
    const watch = h('button', { className: 'btn hot', disabled: !!S.running || !S.installed || job_alone(), onclick: async e => { const b = e.currentTarget; b.disabled = true; if (await act('replay_play', ...id(r))) toast(t.starting); else b.disabled = false; } }, t.watch);
    return with_photo(r.map, row([named ? own : `${map} · ${t.results[r.result] ?? ''}`, [named ? `${map} · ${t.results[r.result] ?? ''}` : '', when, t.line(r), r.mood && named(r.mood), size(r.bytes)].filter(Boolean).join(' · ')], watch, btn(t.share, () => share(r)),
      r.kept ? btn(t.rename, async () => { const n = await dialog(t.rename, t.rename_ask, t.rename, named ? own : map); if (n) change('', 'replay_rename', r.file, n); }) : btn(t.keep_it, () => change(t.kept_now, 'replay_keep', r.file)), bin));
  }
  function draw(all) {
    const list = [...all].sort((a, b) => b.made.localeCompare(a.made)), rows = (kept, none) => { const l = list.filter(r => r.kept === kept).map(line); return l.length ? l : row(none); };
    box.replaceChildren(card(t.last, rows(false, t.none)), card(t.kept, rows(true, t.none_kept)));
  }
  act('replays').then(l => l && draw(l));
  return [head(T.pages.replays, t.sub, btn(t.import, async () => { const l = await act('replay_import'); if (l) { draw(l); toast(t.imported); } }), btn(t.open, () => act('open', 'replays'))),
    card(t.options, toggle(t.save, 'TM_REPLAY_SAVE', true), select(t.keep, 'TM_REPLAY_KEEP', '10', [...[3, 5, 10, 20, 50, 100].map(n => [String(n), String(n)]), ['0', t.all]]),
      flip(T.graphics.replay, is_on('TM_REPLAY', true), on => set('TM_REPLAY', on ? 1 : 0), btn(T.graphics.films, () => act('open', 'replays'))), row(T.graphics.photo, btn(T.graphics.pictures, () => act('open', 'pictures')))), box];
};

// ---- mods ----
pages.mods = function () {
  const t = T.mods, list = h('section', { className: 'card' }, h('h2', {}, t.yours)); const on = () => val('TM_MODS', '').split('|').filter(Boolean);
  const keep = names => names.length ? set('TM_MODS', names.join('|')) : unset('TM_MODS');
  function draw(all) {
    if (!all) return;
    const rows = all.map(m => {
      let a = {}; try { a = JSON.parse(m.about) ?? {}; } catch { /* none, or a damaged one */ }
      const text = k => typeof a[k] === 'string' ? a[k].slice(0, 200) : '', name = text('name') || m.folder;
      const sub = [text('version'), text('author') && t.by + text('author'), m.files && t.files(m.files), m.pictures && t.pictures(m.pictures), m.numbers && t.numbers(m.numbers)].filter(Boolean).join(' · ');
      const what = [name, h('span', {}, sub, text('description') ? h('div', {}, text('description')) : null, m.usable ? null : h('div', { className: 'warn' }, t.bad_name))];
      const r = m.usable ? flip(what, on().includes(m.folder), yes => keep([...on().filter(x => x !== m.folder), ...(yes ? [m.folder] : [])])) : row(what);
      const bin = btn(t.remove, async () => { if (await dialog(t.remove, t.remove_ask(name), t.remove)) { const l = await act('mod_delete', m.folder); if (l) { await keep(on().filter(x => x !== m.folder)); draw(l); } } }); m.usable ? r.lastChild.before(bin) : r.append(bin); r.querySelector('.switch')?.setAttribute('aria-label', name);
      return r;
    });
    list.replaceChildren(h('h2', {}, t.yours), ...rows, h('div', { className: 'row' }, h('div', { className: 'what small' }, rows.length ? t.first : t.none)));
  }
  act('mods').then(draw);
  return [head(T.pages.mods, t.sub, btn(t.add, async () => { const l = await act('mod_install'); if (l) { draw(l); toast(t.added); } }, true), btn(t.open, () => act('open', 'mods'))), list,
    card(t.make, h('pre', {}, t.how))];
};

// ---- the installer ----
let to_folder = null, want_shortcut = true;
pages.install = function () {
  const t = T.install, f = to_folder ?? S.setup.folder, box = h('section', { className: 'card' });
  const go_on = async e => { const b = e.currentTarget; b.disabled = true; b.textContent = t.busy; if (!await act('setup_install', f.path, want_shortcut ? 1 : 0)) again(); };
  box.append(row([t.where, f.why ? h('span', { className: 'bad' }, tell(f.why)) : t.free(f.free)], h('span', { className: 'path' }, f.path), btn(t.choose, async () => { const c = await act('setup_folder'); if (c) { to_folder = c; again(); } })),
    flip(t.shortcut, want_shortcut, on => { want_shortcut = on; }), h('div', { className: 'row' }, h('div', { className: 'what' }), h('button', { className: 'btn hot', disabled: !!f.why, onclick: go_on }, f.there ? t.again : t.begin)));
  return [head(t.title, `${T.version(S.setup.version).split('\n')[0]}. ${t.sub}`), box, card(t.next, h('pre', {}, t.steps))];
};

if (DIALOGS.length) ask('words', ...DIALOGS).catch(() => {});
try { const p = sessionStorage.getItem('page'); sessionStorage.removeItem('page'); if (p && Object.hasOwn(pages, p)) page = p; } catch { /* the first page */ }
refresh().then(() => { look_for_update(false); links(); take_invitation(); tell_reports(); });
