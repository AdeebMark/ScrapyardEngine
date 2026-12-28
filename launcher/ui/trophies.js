// Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
'use strict';
// The title's own trophies. Names, texts and pictures come from the player's copy of the game each time (src/trophy_set.h); nothing of them is in this program.
let trophy_seen = null, trophy_show = 'all';      // the ids unlocked when we last looked
const trophy_points = { P: 180, G: 90, S: 30, B: 15 };      // how much each one fills the bar
const trophy_share = l => { const of = x => x.reduce((n, t) => n + trophy_points[t.grade], 0), counted = l.filter(t => t.grade !== 'P'); return counted.length ? Math.floor(100 * of(counted.filter(t => t.when !== null)) / of(counted)) : 0; };
const trophy_when = s => { const d = new Date(s * 1000), p = n => String(n).padStart(2, '0'); return `${d.getFullYear()}-${p(d.getMonth() + 1)}-${p(d.getDate())} ${p(d.getHours())}:${p(d.getMinutes())}`; };
function trophy_cup(grade) {
  const s = document.createElementNS('http://www.w3.org/2000/svg', 'svg'), d = document.createElementNS('http://www.w3.org/2000/svg', 'path');
  s.setAttribute('viewBox', '0 0 24 24'); s.setAttribute('class', 'cup ' + grade); s.setAttribute('role', 'img'); s.setAttribute('aria-label', T.trophies.grades[grade]); d.setAttribute('d', ICONS.trophies); s.append(d); return s;
}
// how far it is: 5 / 25 with a bar, for those that count something
const trophy_far = t => t.when !== null || !t.of ? null : h('div', { className: 'far' }, h('progress', { max: t.of, value: t.have, 'aria-label': `${t.have} / ${t.of}` }), h('b', {}, `${t.have.toLocaleString('en')} / ${t.of.toLocaleString('en')}`));
function trophy_row(t) {
  const w = T.trophies, got = t.when !== null, secret = t.hidden && !got;
  const picture = secret ? h('span', { className: 'secret' }, '?') : h('img', { src: `trophy/${t.id}.png`, alt: '', draggable: false, loading: 'lazy' });
  return h('div', { className: `row trophy ${t.grade}${got ? ' got' : ''}` }, picture, trophy_cup(t.grade), h('div', { className: 'what' }, h('b', {}, secret ? w.hidden[0] : t.name), h('div', { className: 'small' }, secret ? w.hidden[1] : t.detail), trophy_far(t)), h('span', { className: got ? 'good' : 'soft' }, got ? trophy_when(t.when) : w.locked));
}
pages.trophies = function () {
  const w = T.trophies, box = h('div'); box.style.display = 'contents';
  act('trophies').then(s => {
    if (s === undefined) return; if (!s) return box.replaceChildren(card(w.list, row(w.none)));
    trophy_seen = new Set(s.list.filter(t => t.when !== null).map(t => t.id)); const share = trophy_share(s.list), top = s.list.filter(t => t.grade === 'P'), rest = s.list.filter(t => t.grade !== 'P');
    const count = g => { const l = s.list.filter(t => t.grade === g), n = l.filter(t => t.when !== null).length; return h('div', { className: 'count' }, trophy_cup(g), h('b', {}, `${n} / ${l.length}`), h('span', { className: 'small' }, w.grades[g])); };
    const list = h('div'); const fill = () => { const l = rest.filter(t => trophy_show === 'all' || (t.when !== null) === (trophy_show === 'got')); list.replaceChildren(...(l.length ? l.map(trophy_row) : [h('div', { className: 'row soft' }, trophy_show === 'got' ? w.nothing : w.every)])); }; fill();
    const pick = h('select', { 'aria-label': w.list, onchange: e => { trophy_show = e.target.value; fill(); } }, [['all', w.all], ['open', w.open], ['got', w.got]].map(([v, t]) => h('option', { value: v, selected: v === trophy_show }, t)));
    box.replaceChildren(card(s.title || w.list, h('div', { className: 'tally' }, h('div', { className: 'share' }, h('b', {}, share + '%'), h('span', { className: 'small' }, w.progress(trophy_seen.size, s.list.length))), h('progress', { max: 100, value: share, 'aria-label': share + '%' }), ['P', 'G', 'S', 'B'].map(count)), top.map(t => trophy_row({ ...t, have: rest.filter(x => x.when !== null).length, of: rest.length }))),
      h('section', { className: 'card' }, h('div', { className: 'head' }, h('div', {}, h('h2', {}, w.list)), pick), list));
  });
  return [head(T.pages.trophies, w.sub), box, card(w.options, select(w.note, 'TM_TROPHY_NOTE', '1', [['1', w.notes[1]], ['2', w.notes[2]], ['0', w.notes[0]]]), row(w.rules), row(w.online))];
};
// the game has written something: the page follows, and a new one is said
async function trophies_changed() {
  let s; try { s = await ask('trophies'); } catch { return; } if (!s) return;
  const now = s.list.filter(t => t.when !== null), fresh = trophy_seen ? now.filter(t => !trophy_seen.has(t.id)) : []; trophy_seen = new Set(now.map(t => t.id));
  for (const t of fresh) toast(h('span', { className: 'trophynews' }, h('img', { src: `trophy/${t.id}.png`, alt: '' }), T.trophies.news(t.name)), false, page === 'trophies' ? null : [T.trophies.look, () => go('trophies')]);
  if (page === 'trophies') again();
}
ask('trophies').then(s => { if (s) trophy_seen ??= new Set(s.list.filter(t => t.when !== null).map(t => t.id)); }, () => {});
