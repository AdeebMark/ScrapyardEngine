// Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
'use strict';
// The benchmark: starts it, shows what it measured and the settings the launcher recommends from that (launcher/bench.cpp works them out).
let bench = null, bench_open = '', bench_rate = 0, bench_for = null;   // the answer of `bench`, the result shown ('' = the newest), the rate wished for (0 = the screen's), its recommendations
async function bench_changed() {
  bench_open = ''; bench_for = null; try { bench = await ask('bench'); } catch { return; }
  const end = bench.ended; if (end === 'done') { toast(T.bench.done); if (page !== 'benchmark') go('benchmark'); else again(); } else if (end) { toast(T.bench.ends[end] ?? T.bench.ends.broken, end !== 'stopped'); if (page === 'benchmark') again(); }
}
async function bench_go() {
  const t = T.bench; if (ready === null) { try { ready = await ask('shaders_ready'); } catch { /* it runs without knowing */ } }
  if (ready && ready !== 'ready') { const now = await dialog(t.cold[0], t.cold[1], t.cold_go); if (!now) return; }
  else if (!await dialog(t.start, t.ask, t.start)) return;
  await act('bench_start');
}
function bench_graph(m, most) {   // frames a second through the match; the pointer reads a moment of it
  const N = 'http://www.w3.org/2000/svg', W = 360, H = 96, el = (n, a) => { const e = document.createElementNS(N, n); for (const k in a) e.setAttribute(k, a[k]); return e; }, l = m.line; if (l.length < 3) return null;
  const x = i => i * W / (l.length - 1), y = v => H - 4 - v / most * (H - 12), svg = el('svg', { viewBox: `0 0 ${W} ${H}`, class: 'graph', preserveAspectRatio: 'none', role: 'img', 'aria-label': T.bench.graph(T.bench.maps[m.map] ?? m.map, Math.round(m.fps), Math.round(m.low)) });
  for (const v of [0, most / 2, most]) svg.append(el('line', { x1: 0, x2: W, y1: y(v), y2: y(v), class: 'grid' })); svg.append(el('polyline', { points: l.map((v, i) => `${x(i).toFixed(1)},${y(v).toFixed(1)}`).join(' '), class: 'fps' }));
  const cross = el('line', { y1: 0, y2: H, class: 'cross', visibility: 'hidden' }); svg.append(cross); const tip = h('output', { className: 'small' }, T.bench.over_time), box = h('div', { className: 'plot' }, h('span', { className: 'small top' }, String(most)), svg, tip);
  svg.onpointermove = e => { const r = svg.getBoundingClientRect(), i = Math.max(0, Math.min(l.length - 1, Math.round((e.clientX - r.left) / r.width * (l.length - 1)))); cross.setAttribute('x1', x(i)); cross.setAttribute('x2', x(i)); cross.setAttribute('visibility', 'visible'); tip.textContent = `${Math.floor(1 + i / 2)} s: ${l[i]} fps`; };
  svg.onpointerleave = () => { cross.setAttribute('visibility', 'hidden'); tip.textContent = T.bench.over_time; }; return box;
}
function bench_advice(r) {
  const t = T.bench, p = bench_for, rates = [...new Set([30, 60, 90, 120, 144, bench.hz])].filter(n => n <= bench.hz).sort((a, b) => a - b);
  const wish = choice(t.wish, [['0', t.screen_rate(bench.hz)], ...rates.filter(n => n !== bench.hz).map(n => [String(n), n + ' fps'])], String(bench_rate), v => { bench_rate = +v; bench_for = null; again(); });
  if (!p) { ask('bench_plan', r.name, bench_rate).then(a => { bench_for = a; if (page === 'benchmark') again(); }, e => toast(e.message, true)); return card(t.advice, wish); }
  const off = new Set(), news = p.list.filter(a => a.from !== a.to), word = (n, v) => SETTING_WORDS[n]?.[1](v) ?? v;
  const line = a => row([SETTING_WORDS[a.name][0][0], (t.why[a.why] ?? (() => ''))(a.a, a.b)], a.estimate ? h('span', { className: 'soft', title: t.estimate_why }, t.estimate) : null,
    a.from === a.to ? h('span', { className: 'good' }, word(a.name, a.to), ' · ', t.already) : [h('span', { className: 'oldnew' }, word(a.name, a.from), ' → ', h('b', {}, word(a.name, a.to))), h('button', { className: 'switch', role: 'switch', ariaChecked: 'true', 'aria-label': SETTING_WORDS[a.name][0][0], onclick: e => { const on = off.has(a.name); on ? off.delete(a.name) : off.add(a.name); e.currentTarget.ariaChecked = String(on); } })]);
  const apply = async () => { const want = news.filter(a => !off.has(a.name)).map(a => a.name); if (!want.length) return; if (await act('bench_apply', r.name, bench_rate, want.join('|'))) { toast(t.applied, false, [t.start, bench_go]); await refresh(); bench_for = null; again(); } };
  return card(t.advice, wish, h('div', { className: 'row' }, h('div', { className: 'what' }, h('b', { className: p.reaches ? 'good' : 'warn' }, p.target ? p.reaches ? t.reaches(p.target) : t.not_reached(p.target, p.cpu) : t.too_slow), h('div', { className: 'small' }, p.estimate ? t.guess(p.expect, p.low) : t.seen(p.expect, p.low)))),
    p.list.map(line), news.length ? row(t.apply_sub, h('button', { className: 'btn hot', disabled: !!S.running, onclick: apply }, t.apply)) : row(t.all_right));
}
pages.benchmark = () => {
  const t = T.bench, can = S.installed && !S.running && !job_on(); if (!bench) { ask('bench').then(b => { bench = b; if (page === 'benchmark') again(); }, e => toast(e.message, true)); return [head(t.title, t.sub, btn(T.profiles.back, () => go('performance')))]; }
  const r = bench.list.find(x => x.name === bench_open) ?? bench.list[0], go_button = h('button', { className: 'btn hot', disabled: !can, onclick: bench_go }, S.running ? T.play.running : r ? t.again : t.start), top = head(t.title, t.sub, go_button, btn(T.profiles.back, () => go('performance')));
  if (!r) return [top, card(t.what_title, h('p', { className: 'soft' }, t.what))];
  const most = Math.ceil(Math.max(...bench.list[0].maps.flatMap(m => m.line.length ? m.line : [m.fps]), 30) / 30) * 30, gap = r.before ? (r.fps / r.before.fps - 1) * 100 : 0, best = Math.max(...bench.list.map(x => x.score));
  const say = async (c, done) => { if (await act(c, r.name)) toast(done); }, pc = r.pc, set = Object.entries(r.set).filter(([n]) => SETTING_WORDS[n] && n !== 'TM_FPS' && n !== 'RSX_VSYNC');
  const table = h('table', { className: 'board bench' }, h('tr', {}, t.columns.map(c => h('th', {}, c))), r.maps.map((m, i) => h('tr', {}, h('td', {}, h('b', {}, t.maps[m.map] ?? m.map), h('div', { className: 'small' }, t.weight[i] ?? '')), h('td', {}, h('b', {}, Math.round(m.fps))), h('td', {}, Math.round(m.low)), h('td', {}, `${m.ms.toFixed(1)} ms`), h('td', {}, `${m.p99.toFixed(1)} ms`), h('td', {}, m.cpu < 0 ? '?' : Math.round(m.cpu * 100) + '%'), h('td', {}, m.gpu < 0 ? '?' : Math.round(m.gpu * 100) + '%'), h('td', {}, t.limits[m.limit]), h('td', {}, `${m.vram.toFixed(1)} GB`))));
  return [top,
    card(`${t.result} · ${r.when}`, h('div', { className: 'tally' }, [[r.score, t.score], [Math.round(r.fps), t.average], [Math.round(r.low), t.low]].map(([a, b]) => h('div', { className: 'share' }, h('b', {}, a), h('span', { className: 'small' }, b))),
      h('div', { className: 'small what' }, r.before ? h('div', {}, t.before(gap, r.before.when)) : null, h('div', {}, t.spread), r.score === best && bench.list.length > 1 ? h('div', { className: 'good' }, t.best) : null)),
      r.maps.some(m => m.front < .95) ? h('div', { className: 'warn' }, t.not_front) : null, r.maps.some(m => m.others > .1) ? h('div', { className: 'warn' }, t.others(Math.round(100 * Math.max(...r.maps.map(m => m.others))))) : null, table, r.maps.some(m => m.line.length) ? h('div', { className: 'plots' }, r.maps.map(m => h('div', {}, h('b', {}, t.maps[m.map] ?? m.map), bench_graph(m, most)))) : null,
      row([t.send, t.send_sub], btn(t.save, () => say('bench_save', t.saved)), btn(t.copy, () => say('bench_copy', t.copied)), btn(t.discord, async () => { if (await act('bench_copy', r.name)) { toast(t.copied); act('discord'); } }, true))),
    bench_advice(r),
    card(t.with, row([t.pc, [`${pc.cpu}, ${pc.threads} ${T.performance.threads.trim()}`, pc.memory, `${pc.card}, ${t.driver} ${pc.driver}`, pc.windows].join(' · ')]), row([t.settings, [`${r.w} x ${r.h}`, ...set.map(([n, v]) => `${SETTING_WORDS[n][0][0]}: ${SETTING_WORDS[n][1](v)}`)].join(' · ')])),
    bench.list.length > 1 ? card(t.older, bench.list.map(x => row([`${x.when} · ${t.score} ${x.score}`, `${Math.round(x.fps)} fps · ${t.low} ${Math.round(x.low)} · ${{ 1: '720p', 2: '1440p', 3: '4K' }[x.set.RSX_RENDER_SCALE ?? 1] ?? ''}`], x === r ? h('span', { className: 'good' }, t.shown) : btn(t.show, () => { bench_open = x.name; bench_for = null; show(); }), btn(T.profiles.remove, async () => { if (await dialog(T.profiles.remove, x.when, T.profiles.remove)) { bench = await ask('bench_delete', x.name); bench_open = ''; bench_for = null; again(); } })))) : null];
};
