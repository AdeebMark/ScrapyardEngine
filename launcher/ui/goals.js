// Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
'use strict';
// Challenges with goals: which medal a match earned, and the challenge of the day and of the week. Nothing is stored but
// records.txt, which the game writes: medals are worked out from it every time. The day's and the week's are drawn from the
// date alone, so everybody has the same ones without a server.
//
// A design that belongs to a challenge has a line challenge=<id>; the game writes the id behind the result of the match.
// A medal needs all of its goals in ONE match: kills (at least), secs (at most), deaths (at most); won always.
const MEDALS = ['bronze', 'silver', 'gold'];
const GOALS = {
  'Night race': { id: 'night-race', silver: { kills: 3 }, gold: { kills: 5, secs: 240 } },
  'Glass cannons': { id: 'glass-cannons', silver: { kills: 4 }, gold: { kills: 6, secs: 150 } },
  'Double damage': { id: 'double-damage', silver: { kills: 4 }, gold: { kills: 6, secs: 210 } },
  'Bumper cars': { id: 'bumper-cars', silver: { kills: 3 }, gold: { kills: 5, secs: 360 } },
  Moonwalk: { id: 'moonwalk', silver: { kills: 3 }, gold: { kills: 5, secs: 300 } },
  'Specials only': { id: 'specials-only', silver: { kills: 4 }, gold: { kills: 6, secs: 240 } },
  'Long war': { id: 'long-war', silver: { kills: 3 }, gold: { kills: 5, deaths: 0 } },
};

const day_key = d => [d.getFullYear(), d.getMonth() + 1, d.getDate()].map(n => String(n).padStart(2, '0')).join('-');
const monday = d => new Date(d.getFullYear(), d.getMonth(), d.getDate() - (d.getDay() + 6) % 7);
// the same numbers from the same words on every PC (FNV-1a, then mulberry32)
function dice(words) {
  let a = 2166136261; for (const c of words) a = Math.imul(a ^ c.charCodeAt(0), 16777619);
  return () => { a = a + 0x6D2B79F5 | 0; let t = Math.imul(a ^ a >>> 15, 1 | a); t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t; return ((t ^ t >>> 14) >>> 0) / 4294967296; };
}
const DAY_RULES = { health: [50, 200, 300], damage: [50, 150, 200], ram: [200, 400], speed: [80, 125, 150], turbo: [50, 300, 1000], jump: [150, 200, 300], special: [10, 25, 200], pickups: [10, 25, 300] };
const DAY_MAPS = ['suburbs', 'park', 'rooftops', 'city', 'canals', 'chase', 'times', 'arena'];
function drawn(kind, date) {
  const key = day_key(kind === 'week' ? monday(date) : date), id = `${kind}-${key}`, next = dice(id), pick = a => a[Math.floor(next() * a.length)];
  const looks = Object.values(PRESETS), d = { map: pick(DAY_MAPS) }, look = pick([{}, ...looks]);
  for (const k in look) if (!(k in RULE)) d[k] = look[k];
  const names = Object.keys(DAY_RULES); for (let n = kind === 'week' ? 4 : 2; n--;) { const k = names.splice(Math.floor(next() * names.length), 1)[0]; d[k] = pick(DAY_RULES[k]); }
  d.challenge = id;
  const tough = (d.health ?? 100) / (d.damage ?? 100), secs = 30 * Math.round(Math.min(480, Math.max(150, 240 * Math.sqrt(tough))) / 30);
  return { id, design: d, goals: kind === 'week' ? { silver: { kills: 5, secs: secs + 120 }, gold: { kills: 7, secs, deaths: 0 } } : { silver: { kills: 3 }, gold: { kills: 5, secs } } };
}

const meets = (r, g) => r.result === 'won' && r.kills >= (g.kills ?? 0) && r.secs <= (g.secs ?? Infinity) && r.deaths <= (g.deaths ?? Infinity);
// 0 none, 1 bronze, 2 silver, 3 gold
const medal_of = (r, goals) => MEDALS.reduce((best, m, i) => meets(r, goals[m] ?? {}) ? i + 1 : best, 0);
const best_medal = (records, id, goals, map) => records.reduce((best, r) => r.challenge === id && (!map || r.map === map) ? Math.max(best, medal_of(r, goals)) : best, 0);
// days in a row with a win in the day's challenge; today may still be open
function streak(records, today) {
  const won = new Set(records.filter(r => r.result === 'won' && /^day-/.test(r.challenge ?? '')).map(r => r.challenge.slice(4)));
  const d = new Date(today.getFullYear(), today.getMonth(), today.getDate(), 12); let n = 0;
  if (!won.has(day_key(d))) d.setDate(d.getDate() - 1);
  while (won.has(day_key(d))) { n++; d.setDate(d.getDate() - 1); }
  return n;
}
// Statistics of all challenge matches
function totals(records) {
  const all = records.filter(r => r.map), won = all.filter(r => r.result === 'won'), sum = k => all.reduce((n, r) => n + r[k], 0); let run = 0, longest = 0;
  for (const r of all) longest = Math.max(longest, run = r.result === 'won' ? run + 1 : 0);
  return { played: all.length, won: won.length, kills: sum('kills'), deaths: sum('deaths'), secs: sum('secs'), longest };
}
