// Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
'use strict';
// The section Online: our server, the player's account on it (launcher/account.cpp, server/accounts.py), the name in the game.
// Online play off, or not signed in: any name the player likes. Online with an account: the account's name.
const good_name = s => /^[A-Za-z][A-Za-z0-9_-]{2,15}$/.test(s), good_server = s => { const m = /^([A-Za-z0-9]([A-Za-z0-9.-]*[A-Za-z0-9])?)(?::(\d{1,5}))?$/.exec(s); return !!m && m[1].length < 200 && (m[3] === undefined || +m[3] > 0 && +m[3] < 65536); };
let me = null, there = null, asked = 0;      // the account {name, email}; the server: null = not asked yet, false = no answer, {game, players, version}
const online_on = () => is_on('TM_ONLINE', true) && !!val('TM_ONLINE_SERVER', '');
// resolves to {ok} or {no: a sentence for the player}
async function server_says(what, d = {}) {
  try { const r = await ask('online', what, JSON.stringify(d)); if ('ok' in r) return r; if (r.no === 'signed_out' && S.signed_in) { S.signed_in = false; me = null; } return { no: T.online.errors[r.no] ?? T.online.errors.server, word: r.no }; } catch (e) { return { no: e.message }; }
}
async function name_in_game() { if (me && online_on() && val('PS3_NP_ONLINE_ID', '') !== me.name) await set('PS3_NP_ONLINE_ID', me.name); }
async function look_at_server(now) {
  if (!now && Date.now() - asked < 20000) return; asked = Date.now();
  const r = await server_says('status'); there = r.ok ?? false;
  if (there && S.signed_in && !me) { const m = await server_says('me'); if (m.ok) { me = m.ok; await name_in_game(); } else if (m.word === 'signed_out') toast(m.no, true); if (section_of(page) === 'online') again(); }
  draw_server();
}
const server_word = () => { const t = T.online; return there === null ? ['', t.asking] : !there || !there.game ? ['bad', t.away] : there.version !== 'scrapyard ' + S.version ? ['warn', t.other_version(there.version.replace('scrapyard ', ''))] : ['good', t.there]; };
function draw_server() {
  const b = $('#server_word'), n = $('#server_players'); if (!b) return; const [c, w] = server_word();
  b.className = c; b.textContent = w; if (n) n.textContent = there && there.game ? ' · ' + T.online.players(there.players) : '';
}
// A few fields; it stays open, and what was typed stays, until `send` has worked. fields: [key, label, type, value, check (a sentence that says what is wrong, or '')]
function form(title, text, ok, fields, send) {
  return new Promise(done => {
    const said = h('div', { className: 'bad formsay', role: 'alert' }), go_on = h('button', { className: 'btn hot', type: 'submit' }, ok); let result = null;
    const inputs = fields.map(([k, label, type, value, live]) => {
      const hint = h('span', { className: 'small', role: 'status' }), i = h('input', { type, name: k, value: value ?? '', maxLength: 100, spellcheck: false, autocomplete: 'off' }); let turn = 0;
      if (live) i.addEventListener('input', () => { const mine = ++turn; hint.textContent = ''; setTimeout(async () => { if (mine !== turn || !i.value) return; const [c, w] = await live(i.value.trim()); if (mine === turn) { hint.className = 'small ' + c; hint.textContent = w; } }, 350); });
      return [k, i, h('label', {}, h('span', { className: 'lab' }, label, hint), i)]; });
    const d = h('dialog', { onclose: () => { d.remove(); done(result); } }, h('form', { className: 'fields', onsubmit: async e => {
      e.preventDefault(); if (go_on.disabled) return; said.textContent = ''; go_on.disabled = true; const v = Object.fromEntries(inputs.map(([k, i]) => [k, i.type === 'password' ? i.value : i.value.trim()])), r = await send(v); go_on.disabled = false;
      if (r.no) said.textContent = r.no; else { result = r.ok; d.close(); } } },
      h('h2', {}, title), text ? h('p', {}, text) : null, inputs.map(i => i[2]), said, h('div', {}, h('button', { className: 'btn', type: 'button', onclick: () => d.close() }, T.cancel), go_on)));
    document.body.append(d); d.showModal(); inputs[0][1].focus();
  });
}
const name_check = async v => { const t = T.online; if (me && v.toLowerCase() === me.name.toLowerCase()) return ['', '']; if (!good_name(v)) return ['bad', t.name_rule]; const r = await server_says('name', { name: v }); return r.ok ? ['good', t.free] : ['bad', r.no]; };
const twice = v => v.again === undefined || v.again === v.password || v.again === v.new ? null : { no: T.online.errors.not_the_same };
async function signed(r, words) { if (!r) return; me = r; S.signed_in = true; await name_in_game(); toast(words(r.name)); again(); }
const sign_up = async () => { const t = T.online, own = val('PS3_NP_ONLINE_ID', 'Player');
  signed(await form(t.create, t.create_sub, t.create, [['name', t.name[0], 'text', /^Player(_\d{4})?$/.test(own) ? '' : own, name_check], ['email', t.email, 'text'], ['password', t.password, 'password'], ['again', t.again, 'password']], async v => twice(v) ?? server_says('register', { name: v.name, email: v.email, password: v.password })), t.welcome); };
const sign_in = async () => { const t = T.online; signed(await form(t.sign_in, '', t.sign_in, [['who', t.who, 'text'], ['password', t.password, 'password']], v => server_says('login', v)), t.hello); };
const lost_password = async () => { const t = T.online; let email = ''; if (!await form(t.lost, t.lost_sub, t.lost_go, [['email', t.email, 'text']], async v => { email = v.email; return server_says('forgot', v); })) return;
  signed(await form(t.lost, t.code_sub, t.change, [['code', t.code_word, 'text'], ['new', t.password_new, 'password'], ['again', t.again, 'password']], async v => twice(v) ?? server_says('recover', { email, code: v.code, new: v.new })), t.hello); };
async function sign_out() { await server_says('logout'); S.signed_in = false; me = null; toast(T.online.bye); again(); }
const change_name = async () => { const t = T.online; signed(await form(t.new_name, t.new_name_sub, t.change, [['name', t.name[0], 'text', me.name, name_check]], v => server_says('change', v)), t.saved_name); };
const change_email = async () => { const t = T.online; signed(await form(t.new_email, '', t.change, [['email', t.email, 'text', me.email], ['password', t.password_now, 'password']], v => server_says('change', v)), () => t.saved_email); };
const change_password = async () => { const t = T.online; signed(await form(t.new_password, t.new_password_sub, t.change, [['password', t.password_now, 'password'], ['new', t.password_new, 'password'], ['again', t.again, 'password']], async v => v.again !== v.new ? { no: t.errors.not_the_same } : server_says('change', { password: v.password, new: v.new })), () => t.saved_password); };
const delete_account = async () => { const t = T.online; if (await form(t.remove, t.remove_sub, t.remove, [['password', t.password_now, 'password']], v => server_says('delete', v))) { S.signed_in = false; me = null; toast(t.removed); again(); } };

const field = (words, now, most, hint, change) => row(words, h('input', { type: 'text', value: now, maxLength: most, placeholder: hint, spellcheck: false, 'aria-label': words[0],
  onkeydown: e => { if (e.key === 'Enter') e.target.blur(); }, onchange: async e => { if (!await change(e.target.value.trim())) e.target.value = now; else again(); } }));
const server_state = () => { look_at_server(false); queueMicrotask(draw_server); return h('span', {}, h('span', { id: 'server_word' }), h('span', { id: 'server_players' })); };
const ours = () => { const s = val('TM_ONLINE_SERVER', ''); return !s || s === S.server; };
// what stands there for somebody without an account, or whose account the server has not told us of yet
const sign_rows = () => { const t = T.online; return S.signed_in ? row([t.signed_in, there === false ? t.away : t.asking], btn(t.sign_out, sign_out)) : row(t.none, there && there.mail ? btn(t.lost, lost_password) : null, btn(t.sign_in, sign_in), btn(t.create, sign_up, true)); };
pages.online = function () {
  const t = T.online, state = server_state();
  return [card(t.title, flip([t.on, state], online_on(), async yes => { if (yes) await ready_online(); else await set('TM_ONLINE', 0); again(); }, btn(t.look, () => { there = null; draw_server(); look_at_server(true); })), play_rows(ours()), h('div', { className: 'row small' }, t.address_sub)),
    online_on() && ours() ? rooms_card() : null].filter(Boolean);
};
pages.friends = function () { look_at_server(false); return [me ? friends_card() : card(T.online.friends, sign_rows())]; };
pages.ranking = function () { look_at_server(false); return [ranking_card()]; };
pages.account = function () {
  const t = T.online, server = val('TM_ONLINE_SERVER', ''), state = server_state(), locked = S.signed_in && online_on();      // then the account's name counts
  const name = locked ? null : field([t.name[0], me ? t.name_off(me.name) : t.name[1]], val('PS3_NP_ONLINE_ID', 'Player'), 16, 'Player', async v => { if (!good_name(v)) return toast(t.name_rule, true), false; await set('PS3_NP_ONLINE_ID', v); toast(t.saved_name(v)); return true; });
  const account = me ? [row([me.name, t.signed_in], btn(t.new_name, change_name), btn(t.sign_out, sign_out)), name, row([t.email, me.email], btn(t.change, change_email)), row([t.password, '••••••••'], btn(t.change, change_password)), row(t.remove_row, btn(t.remove, delete_account))] : [name, sign_rows()];
  return [card(t.you, row([t.title, state]), account), me && me.admin ? admin_card() : null,
    more('account', flip(t.links, is_on('TM_ONLINE_LINKS', true), async yes => { await set('TM_ONLINE_LINKS', yes ? 1 : 0); act('invitations', yes ? 1 : 0); }), field(t.server, server === S.server ? '' : server, 210, t.server_hint, async v => { if (v && !good_server(v)) return toast(t.bad_server, true), false; if (v) await set('TM_ONLINE_SERVER', v); else if (is_on('TM_ONLINE', true)) await set('TM_ONLINE_SERVER', S.server); else await unset('TM_ONLINE_SERVER'); return true; }),
      h('div', { className: 'row' }, h('div', { className: 'what small' }, t.note_sub)))].filter(Boolean);
};
// Whatever needs online play switches it on by itself; only a name of the player's own is asked for first
async function ready_online() {
  if (online_on()) return true; const t = T.online;
  if (!me && val('PS3_NP_ONLINE_ID', 'Player') === 'Player') {
    const n = await form(t.first_name, t.first_name_sub, t.go_on, [['name', t.name[0], 'text']], async v => good_name(v.name) && v.name !== 'Player' ? { ok: v.name } : { no: t.name_rule }); if (!n) return false; await set('PS3_NP_ONLINE_ID', n);
  }
  if (!val('TM_ONLINE_SERVER', '')) await set('TM_ONLINE_SERVER', S.server);
  await set('TM_ONLINE', 1); await name_in_game(); links(); if (section_of(page) === 'online') again(); return online_on();
}
// The Play page: nobody is asked for anything before the player uses the online part.
const tile_words = () => !online_on() ? T.online.tile_off : there === null ? T.online.asking : there && there.game ? T.online.players(there.players) : T.online.away;
const look_for_tile = () => look_at_server(false).then(() => { const b = $('#online_tile'); if (b) b.textContent = tile_words(); });
function online_tile() {
  if (online_on()) look_for_tile();
  return h('button', { onclick: () => go('online') }, h('span', { className: 'small' }, T.online.now), h('b', { id: 'online_tile' }, tile_words()));
}
setInterval(() => { if (!document.hidden && !S.running && (section_of(page) === 'online' || page === 'play' && online_on())) look_for_tile(); }, 30000);
