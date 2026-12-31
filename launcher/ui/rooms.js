// Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
'use strict';
// The page Online, what players do with each other: rooms, quick play, invitations, friends, ranking, reports (server/community.py).
// Everything from the server is other people's words: it only ever becomes text (h), never HTML.
const LINK = 'scrapyard://join/', guest_name = s => { s = s.trim(); if (s.toLowerCase().startsWith(LINK)) s = s.slice(LINK.length).replace(/\/$/, ''); return good_name(s) ? s : ''; };
let rooms = null, friends = null, boards = {}, board = 'season', board_season = '', reports = null, sent_week = '';
const same = (a, b) => a.toLowerCase() === b.toLowerCase(), clock = s => `${Math.floor(s / 60)}:${String(Math.floor(s % 60)).padStart(2, '0')}`;
const can_play = () => S.installed && !S.running && !job_alone();
async function go_online(where) {
  if (!await ready_online()) return;
  if (await act('online_play', where)) toast(T.online.starting);
}
const room_open = r => r.state === 2 && r.players < r.most && !r.locked;
async function join(name) {
  const t = T.online, n = guest_name(name); if (!n) return toast(t.no_name, true);
  const r = await server_says('rooms'); if (r.no) return toast(r.no, true); rooms = r.ok; fill_rooms();
  const x = rooms.rooms.find(x => same(x.host, n)); if (!x) return toast(t.no_room(n), true);
  if (x.players >= x.most) return toast(t.full, true);
  go_online('join:' + x.ip);
}
// an invitation was clicked somewhere: the program behind the window keeps the name until the page asks for it
async function take_invitation() {
  const n = await ask('invited').catch(() => ''); if (!n || S.setup) return; const t = T.online; if (page !== 'online') go('online');
  if (await dialog(t.invited(n), '', t.join)) join(n);
}
host.addEventListener('message', e => { if (e.data.event === 'invited') take_invitation(); if (e.data.event === 'game' && !e.data.running) setTimeout(() => { send_week(); boards = {}; if (page === 'ranking') load_board(); }, 3000); });

// ---- rooms ----
function room_row(r) {
  const t = T.online, state = r.locked ? t.locked : r.players >= r.most ? t.full : r.state === 2 ? t.waiting : t.in_match;
  return with_photo(r.map, row([r.title, h('span', {}, [t.room_of(r.host) + (r.known ? ' ✓' : '') + (r.place ? ' #' + r.place : ''), T.arena.maps[r.map] ?? t.any_map, t.modes[r.mode] ?? t.other_mode, t.count(r.players, r.most)].join(' · '), h('span', { 'data-ip': r.ip }, ping_words(r.ip)), h('div', { className: room_open(r) ? 'good' : '' }, state + ' · ' + t.fair))],
    btn(t.copy_link, async () => { if (await act('copy', LINK + r.host)) toast(t.copied); }), h('button', { className: 'btn hot', disabled: !can_play() || r.players >= r.most || r.locked, onclick: () => join(r.host) }, t.join)));
}
function fill_rooms() {
  const box = $('#rooms'); if (!box) return; const t = T.online, list = rooms && [...rooms.rooms].sort((a, b) => room_open(b) - room_open(a) || b.players - a.players);
  box.replaceChildren(...(!list ? [h('div', { className: 'row small' }, t.asking)] : list.length ? list.map(room_row) : [h('div', { className: 'row small' }, t.no_rooms)]));
}
async function load_rooms() { const r = await server_says('rooms'); rooms = r.ok ?? { rooms: [] }; fill_rooms(); }
// The way to the hosts, measured by this PC itself (src/online_people.cpp): only while the page is looked at
let pings = {};
const ping_words = ip => pings[ip] === undefined ? '' : ` · ${pings[ip]} ms`;
async function load_pings() {
  if (page !== 'online' || document.hidden || !online_on() || S.running || !rooms?.rooms.length) return;
  pings = await ask('pings', rooms.rooms.slice(0, 30).map(r => r.ip).join(' ')).catch(() => ({})) ?? {};
  for (const e of document.querySelectorAll('#rooms [data-ip]')) e.textContent = ping_words(e.dataset.ip);
}
setInterval(load_pings, 2000);
function play_rows(ours) {
  const t = T.online, code = h('input', { type: 'text', maxLength: 60, spellcheck: false, 'aria-label': t.code[0], onkeydown: e => { if (e.key === 'Enter') join(code.value); } }), start = (words, f, hot) => h('button', { className: 'btn' + (hot ? ' hot' : ''), disabled: !can_play(), onclick: f }, words);
  return [row(t.quick, start(t.quick_go, () => go_online('quick'), true)), row(t.host, start(t.host_go, () => go_online('host'))), ours ? [invite_row(), row(t.code, code, start(t.join, () => join(code.value)))] : null];      // the list of rooms is that of our own server
}
// The player's own invitation: always the same link, it leads to the room this player has open
const my_name = () => { const n = me ? me.name : val('PS3_NP_ONLINE_ID', 'Player'); return n === 'Player' ? '' : n; };
function invite_row() {
  const t = T.online, n = my_name();
  return row(t.invite, n ? h('input', { type: 'text', className: 'invite', id: 'invite', readOnly: true, value: LINK + n, 'aria-label': t.invite[0], onfocus: e => e.target.select() }) : null,
    btn(t.copy_link, async () => { if (await ready_online() && await act('copy', LINK + my_name())) toast(t.copied); }));
}
function rooms_card() { load_rooms(); queueMicrotask(fill_rooms); return card(T.online.rooms, h('div', { id: 'rooms' })); }

// ---- friends ----
async function friends_do(what, name, words) { const r = await server_says(what, { name }); if (r.no) return toast(r.no, true); if (words) toast(words); load_friends(); }
function fill_friends() {
  const box = $('#friends'); if (!box) return; const t = T.online, f = friends, small = (w, go_on) => btn(w, go_on);
  const block = n => small(t.block, async () => { if (await dialog(t.block, t.block_ask(n), t.block)) friends_do('block', n, t.blocked(n)); });
  if (!f) return box.replaceChildren(h('div', { className: 'row small' }, t.asking));
  const rows = [...f.asking.map(n => row([n, t.wants], small(t.accept, () => friends_do('friend', n)), small(t.decline, () => friends_do('unfriend', n)), block(n))),
    ...[...f.friends].sort((a, b) => b.online - a.online).map(p => row([p.name, h('span', { className: p.online ? 'good' : '' }, p.online ? t.online_now + (p.room ? ' · ' + t.room_of(p.name) : '') : t.offline)], p.room ? h('button', { className: 'btn hot', disabled: !can_play(), onclick: () => join(p.name) }, t.join) : null, small(t.unfriend, () => friends_do('unfriend', p.name)), block(p.name))),
    ...f.asked.map(n => row([n, t.asked], small(t.unfriend, () => friends_do('unfriend', n)))), ...f.blocked.map(n => row([n, t.is_blocked], small(t.unblock, () => friends_do('unblock', n))))];
  box.replaceChildren(...(rows.length ? rows : [h('div', { className: 'row small' }, t.no_friends)]));
}
async function load_friends() { const r = await server_says('friends'); if (r.ok) { friends = r.ok; fill_friends(); } }
function friends_card() {
  const t = T.online; load_friends(); queueMicrotask(fill_friends);
  return card(t.friends, h('div', { id: 'friends' }), h('div', { className: 'row' }, h('div', { className: 'what' }), btn(t.report, () => report_player('')), btn(t.add, async () => { const r = await form(t.add, '', t.add, [['name', t.add_ask, 'text']], v => server_says('friend', v)); if (r) { toast(t.added(r.name)); load_friends(); } })));
}
async function report_player(name) { const t = T.online; if (await form(t.report, t.report_sub, t.report_go, [['name', t.add_ask, 'text', name], ['why', t.report_why, 'text']], v => server_says('report', v))) toast(t.reported); }

// ---- ranking ----
const table = (cols, rows, own) => h('table', { className: 'board' }, h('thead', {}, h('tr', {}, cols.map(c => h('th', { scope: 'col' }, c)))), h('tbody', {}, [...rows.map((r, i) => [i + 1, r]), ...(own && own[0] > rows.length ? [own] : [])].map(([n, r]) => h('tr', { className: me && same(r[0], me.name) ? 'mine' : '' }, [n, ...r].map(x => h('td', {}, String(x)))))));
function fill_board() {
  const box = $('#board'); if (!box) return; const t = T.online, b = boards[board === 'week' ? 'week' : 'season' + board_season], pick = board === 'week' ? r => [r.name, r.kills, clock(r.secs), r.deaths] : r => [r.name, r.points, r.wins, r.matches, r.kills, r.deaths];
  box.replaceChildren(h('div', { className: 'row' }, h('div', { className: 'what small' }, board === 'week' ? t.week_sub : t.season_row[1]), board === 'season' && b && b.seasons.length > 1 ? h('select', { 'aria-label': t.season, onchange: e => { board_season = e.target.value; load_board(); } }, b.seasons.map(s => h('option', { value: s, selected: s === b.season }, s))) : null,
    ...['season', 'week'].map(k => h('button', { className: 'btn' + (board === k ? ' hot' : ''), 'aria-pressed': String(board === k), onclick: () => { board = k; load_board(); } }, k === 'week' ? t.weekly : t.season))),
    !b ? h('div', { className: 'row small' }, t.asking) : b.no ? h('div', { className: 'row small' }, b.no) : b.rows.length ? table(board === 'week' ? t.week_cols : t.cols, b.rows.map(pick), b.me && [b.me.place, pick(b.me)]) : h('div', { className: 'row small' }, t.no_rows));
}
async function load_board() {
  fill_board(); const w = board === 'week', k = w ? 'week' : 'season' + board_season, r = await server_says(w ? 'weekly' : 'ranking', w ? { id: 'week-' + day_key(monday(new Date())) } : board_season ? { season: board_season } : {});
  boards[k] = r.ok ?? { no: r.no, rows: [], seasons: [] }; fill_board();
}
function ranking_card() { load_board(); queueMicrotask(fill_board); return card(T.online.ranking, h('div', { id: 'board' })); }
// the best won match of this week's challenge goes to the server; it keeps the better one
async function send_week() {
  if (!S.signed_in) return; const id = 'week-' + day_key(monday(new Date())), all = await ask('records').catch(() => []), won = all.filter(r => r.challenge === id && r.result === 'won').sort((a, b) => b.kills - a.kills || a.secs - b.secs)[0];
  if (!won) return; const score = `${won.kills} ${won.deaths} ${won.secs}`; if (sent_week === id + score) return; const r = await server_says('challenge', { id, score }); if (r.ok) { sent_week = id + score; boards.week = r.ok; fill_board(); }
}

const links = () => { if (online_on() && is_on('TM_ONLINE_LINKS', true)) act('invitations', 1); };

// ---- the owner's reports ----
function fill_reports() {
  const box = $('#reports'); if (!box || !reports) return; const t = T.online, tell = async d => { const r = await server_says('admin', d); if (r.no) return toast(r.no, true); reports = r.ok; fill_reports(); };
  const ban = n => btn(t.ban, async () => { if (await dialog(t.ban, t.ban_ask(n), t.ban)) tell({ do: 'ban', name: n }); }), unban = n => btn(t.unban, () => tell({ do: 'unban', name: n }));
  box.replaceChildren(h('div', { className: 'row small' }, t.admin_sub(reports.accounts, reports.banned.length)),
    ...(reports.reports.length ? reports.reports.map(r => row([r.name, `${r.why} (${t.by(r.by)}, ${new Date(r.made * 1000).toLocaleString()}; ${t.times(r.times)})`], r.banned ? unban(r.name) : ban(r.name), btn(t.done, () => tell({ do: 'done', id: String(r.id) })))) : [h('div', { className: 'row small' }, t.no_reports)]),
    ...reports.banned.map(n => row([n, t.banned], unban(n))));
}
function admin_card() { server_says('admin', { do: 'list' }).then(r => { if (r.ok) { reports = r.ok; fill_reports(); } }); queueMicrotask(fill_reports); return card(T.online.admin, h('div', { id: 'reports' })); }

setInterval(() => { if (document.hidden || S.running || !['online', 'friends'].includes(page)) return; if (online_on()) load_rooms(); if (me) load_friends(); }, 15000);
