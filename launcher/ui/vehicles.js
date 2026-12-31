// Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
'use strict';
// Extras, Vehicles: what the engine adds to the game, each with a switch of its own (src/dlc.cpp: TM_DLC for all of it, TM_EXTRAS_OFF for the single ones).
// The pictures are drawn on this PC from the vehicles' models (launcher/car_picture.cpp); the names have the letters they have in the game (src/key_prompts.cpp, card_name).
const CARS = {      // special weapon: T.vehicles.special; the dial's steps in vehicle select, of 5
  trapper: { name: 'TRAPPER', fill: '#b98a3c', edge: '#2a1408', armour: 4, speed: 3 }, spectre: { name: 'SPECTRE', fill: '#2a5fd0', edge: '#0d1c4a', armour: 1, speed: 4 },
  crazy8: { name: 'CRAZY 8', fill: '#ee6d14', edge: '#2a0d06', armour: 3, speed: 3 }, brimston: { name: 'BRIMSTONE', fill: '#e6dcc4', edge: '#3a0806', armour: 3, speed: 4 },
  manslaug: { name: 'MANSLAUGHTER', fill: '#b9a566', edge: '#2a1c0c', armour: 5, speed: 2 },
  axel: { name: 'AXEL', fill: '#5a4fb0', edge: '#171033', armour: 0, speed: 0 } };
const EXTRAS_ALL = [...Object.keys(CARS), 'paints'], extras_off = () => val('TM_EXTRAS_OFF', '').split('|').filter(x => EXTRAS_ALL.includes(x));
const LETTERS = {
  B: [36, [0, 0, 25, 0, 33, 7, 33, 20, 28, 27, 36, 33, 36, 47, 27, 57, 0, 56], [13, 11, 13, 22, 21, 22, 21, 11], [13, 33, 13, 46, 23, 46, 23, 33]], I: [13, [0, 0, 13, 0, 13, 52, 7, 60, 0, 53]], M: [46, [0, 2, 11, 0, 23, 24, 35, 0, 46, 2, 46, 52, 40, 60, 33, 53, 33, 28, 23, 46, 13, 28, 13, 53, 6, 60, 0, 52]], O: [36, [8, 0, 28, 0, 36, 8, 36, 48, 28, 57, 8, 57, 0, 48, 0, 8], [13, 12, 13, 45, 23, 45, 23, 12]], N: [38, [0, 2, 11, 0, 25, 30, 25, 0, 38, 0, 38, 53, 31, 60, 25, 55, 13, 29, 13, 53, 6, 60, 0, 52]],
  T: [38, [0, 2, 38, 0, 36, 14, 25, 13, 24, 50, 19, 64, 13, 50, 14, 14, 2, 16]], R: [38, [0, 0, 26, 0, 35, 8, 35, 24, 27, 33, 38, 58, 25, 56, 16, 36, 13, 36, 13, 52, 7, 60, 0, 52], [13, 11, 13, 25, 22, 25, 22, 11]],
  A: [40, [13, 0, 26, 0, 40, 52, 34, 58, 27, 54, 25, 42, 14, 42, 12, 54, 5, 58, -1, 52], [19, 14, 16, 31, 23, 31]], P: [35, [0, 0, 26, 0, 35, 8, 35, 27, 26, 36, 13, 36, 13, 52, 7, 60, 0, 52], [13, 11, 13, 25, 22, 25, 22, 11]],
  E: [34, [0, 0, 31, 0, 29, 12, 13, 12, 13, 22, 26, 22, 25, 33, 13, 33, 13, 43, 32, 43, 34, 56, 0, 55]], S: [35, [8, 0, 33, 0, 31, 13, 16, 13, 13, 17, 16, 22, 28, 24, 35, 31, 34, 46, 26, 56, 1, 56, 3, 43, 19, 43, 22, 39, 19, 35, 7, 33, 0, 26, 0, 9]],
  C: [35, [9, 0, 33, 0, 31, 13, 16, 13, 13, 17, 13, 38, 17, 43, 33, 43, 35, 55, 8, 57, 0, 48, 0, 9]], Z: [35, [0, 0, 34, 0, 34, 12, 16, 43, 35, 43, 33, 56, 0, 55, 0, 45, 18, 13, 1, 13]], Y: [39, [-1, 0, 13, 0, 20, 20, 27, 0, 40, 0, 26, 34, 26, 54, 20, 61, 13, 53, 13, 34]],
  8: [36, [9, 0, 27, 0, 35, 7, 35, 21, 31, 28, 36, 35, 36, 49, 28, 57, 8, 57, 0, 49, 0, 35, 5, 28, 1, 21, 1, 7], [13, 11, 13, 22, 23, 22, 23, 11], [13, 34, 13, 46, 23, 46, 23, 34]],
  X: [40, [-1, 0, 13, 0, 20, 17, 27, 0, 40, 0, 28, 28, 41, 55, 34, 60, 27, 55, 20, 39, 12, 60, -1, 55, 12, 28]], L: [32, [0, 0, 13, 0, 13, 43, 31, 43, 33, 56, 0, 55]], ' ': [14],
  U: [36, [0, 0, 13, 0, 13, 42, 17, 45, 23, 45, 23, 0, 36, 0, 36, 48, 28, 57, 8, 57, 0, 48]], G: [36, [9, 0, 34, 0, 32, 13, 16, 13, 13, 17, 13, 40, 17, 45, 23, 45, 23, 35, 18, 35, 18, 25, 36, 25, 36, 57, 8, 57, 0, 48, 0, 9]], H: [37, [0, 0, 13, 0, 13, 22, 24, 22, 24, 0, 37, 0, 37, 53, 31, 60, 24, 53, 24, 34, 13, 34, 13, 53, 6, 60, 0, 53]] };
const svg = (tag, props, ...kids) => { const e = document.createElementNS('http://www.w3.org/2000/svg', tag); for (const [k, v] of Object.entries(props)) e.setAttribute(k, v); e.append(...kids); return e; };
function car_name(car) {
  let x = 0, d = ''; for (const c of car.name) { const [wide, ...forms] = LETTERS[c]; for (const f of forms) { for (let i = 0; i < f.length; i += 2) d += `${i ? 'L' : 'M'}${(x + f[i] + (28 - f[i + 1]) * .15).toFixed(1)} ${f[i + 1]}`; d += 'Z'; } x += wide + 3; }
  return svg('svg', { viewBox: `-9 -5 ${x + 14} 74`, role: 'img', 'aria-label': car.name, preserveAspectRatio: 'xMinYMid' }, svg('path', { d, fill: car.fill, stroke: car.edge, 'stroke-width': 4.5, 'stroke-linejoin': 'round', 'paint-order': 'stroke', 'fill-rule': 'evenodd' }));
}
// eight splashes of paint, our own drawing
const splash = (colour, n) => { let s = n * 97 + 5; const rnd = () => (s = s * 16807 % 2147483647) / 2147483647; let d = ''; for (let i = 0; i < 22; i++) { const a = i / 22 * 6.2832, r = 15 + (i % 2 ? rnd() * 8 : rnd() * 3); d += `${i ? 'L' : 'M'}${(24 + Math.cos(a) * r).toFixed(1)} ${(24 + Math.sin(a) * r).toFixed(1)}`; } return svg('svg', { viewBox: '0 0 48 48', 'aria-hidden': 'true' }, svg('path', { d: d + 'Z', fill: colour, stroke: colour, 'stroke-width': 3, 'stroke-linejoin': 'round' }), svg('circle', { cx: 18, cy: 17, r: 3.5, fill: '#fff', opacity: .35 })); };
const PAINTS = ['#b3140d', '#e9a50c', '#2d63b8', '#3b8046', '#5d3a8c', '#1d1512', '#e8540c', '#8d8379'];

pages.vehicles = function () {
  const t = T.vehicles, all = is_on('TM_DLC', true), off = extras_off(), cars = Object.keys(CARS).filter(k => k === 'axel' || !S.vehicles || S.vehicles.includes(k)), list = [...cars, 'paints'];
  const keep = async names => { await (names.length ? set('TM_EXTRAS_OFF', EXTRAS_ALL.filter(x => names.includes(x)).join('|')) : unset('TM_EXTRAS_OFF')); };
  const one = (k, yes) => keep(yes ? extras_off().filter(x => x !== k) : [...extras_off(), k]).then(again);
  const master = h('section', { className: 'card master' }, flip([t.master, all ? t.count(list.filter(x => !off.includes(x)).length, list.length) : t.master_off], all, async yes => { await set('TM_DLC', yes ? 1 : 0); again(); }, all && off.length ? btn(t.all_on, async () => { await keep([]); again(); }) : null));
  if (!all) return [master, h('div', { className: 'gone' }, h('b', {}, t.gone), t.gone_sub)];
  const pips = (word, n) => [h('span', {}, word), ...[1, 2, 3, 4, 5].map(i => h('i', { className: i <= n ? 'full' : '' }))];
  const bay = k => { const c = CARS[k], on = !off.includes(k), shot = h('img', { className: 'shot', alt: '', draggable: false, src: `plan/card-${k}.png`, onerror: () => { shot.style.visibility = 'hidden'; } });
    return h('section', { className: 'bay' + (on ? '' : ' off') }, shot, h('div', { className: 'cap' }, car_name(c), h('button', { className: 'switch', role: 'switch', 'aria-checked': on, 'aria-label': c.name, onclick: () => one(k, !on) })),
      h('p', {}, h('b', {}, t.weapon), ' ' + t.special[k]), c.armour ? h('div', { className: 'pips', role: 'img', 'aria-label': `${t.armour} ${c.armour}/5, ${t.speed} ${c.speed}/5` }, pips(t.armour, c.armour), pips(t.speed, c.speed)) : h('p', { className: 'small' }, t.from_game)); };
  return [master, h('div', { className: 'bays' }, cars.map(bay)), h('section', { className: 'card' }, flip(t.paints, !off.includes('paints'), yes => one('paints', yes), h('div', { className: 'paints' + (off.includes('paints') ? ' off' : '') }, PAINTS.map(splash)))), h('div', { className: 'small' }, t.note)];
};
