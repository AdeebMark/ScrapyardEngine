// Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
'use strict';
// Everything that moves: the ashes and embers over the pages, the flames of the Play button (licks) and the sparks. One clock drives them,
// about 30 times a second. It stops while the window is hidden, and while the game runs and this window is not in front. With its switch off
// (Settings, General) there are still pictures only. The city behind the pages (draw_city) is our own drawing.
const calm = { matches: false }, fires = [], air = { x: -999, y: -999, wind: 0, lean: 0 };
let fire_raf = 0, fire_last = 0, fire_rests = () => false;
const NOISE = `precision highp float;
uniform vec2 size, view; uniform float t;
float hash(vec2 p){ p=fract(p*vec2(123.34,456.21)); p+=dot(p,p+45.32); return fract(p.x*p.y); }
float noise(vec2 p){ vec2 i=floor(p), f=fract(p); f=f*f*(3.-2.*f);
return mix(mix(hash(i),hash(i+vec2(1,0)),f.x),mix(hash(i+vec2(0,1)),hash(i+vec2(1,1)),f.x),f.y); }
float fbm(vec2 p){ float v=0., a=.5; for(int i=0;i<4;i++){ v+=a*noise(p); p=p*2.03+17.; a*=.5; } return v/.9375; }
vec3 heat(float x){ vec3 c=mix(vec3(0),vec3(.34,.01,.02),smoothstep(0.,.35,x));
c=mix(c,vec3(.78,.05,.07),smoothstep(.3,.6,x)); c=mix(c,vec3(.95,.24,.22),smoothstep(.55,.82,x)); return mix(c,vec3(1.,.82,.78),smoothstep(.82,1.,x)); }
float body(vec2 q, float twist){ vec2 w=vec2(fbm(q*.9+3.),fbm(q*.9+41.))-.5; float f=fbm(q*1.15+w*1.9);
float r=1.-abs(2.*fbm(q*1.5+w*2.6+vec2(9.,-t*twist))-1.); return (f*.75+r*.5)*1.5-.3; }
`;
// src: centre, half width, height of the button's top edge, heat (0 = cold); deep: how far down the button goes
const LICKS = NOISE + `uniform vec4 src[16]; uniform float reach, deep;
void main(){ vec2 p=gl_FragCoord.xy/size*view; float cold=9., low=0.;
for(int i=0;i<16;i++){ vec4 s=src[i]; if(s.w<.02) continue; low=max(low,smoothstep(s.z-deep,s.z-deep*.35,p.y)); float d=abs(p.x-s.x)-s.y, up=max(p.y-s.z,0.);
cold=min(cold, up/(reach*s.w*(.55+.9*noise(vec2(p.x/19.+s.x,t*1.3))))+max(d+up*.12,0.)/(13.*s.w+1.)+(1.-s.w)*.18); }
float f=cold>1.6?0.:clamp(body(vec2(p.x,p.y*.55-t*62.)/27.,.6)+.12-cold,0.,1.); float a=smoothstep(.04,.32,f);
float edge=smoothstep(0.,8.,view.y-p.y)*low; gl_FragColor=vec4(heat(f)*a,a)*edge; }`;

function hearth(el, frag, detail, before) {   // one canvas with one shader; false without WebGL
  const gl = el.getContext('webgl', { alpha: true, premultipliedAlpha: true }); if (!gl) return false;
  const prog = gl.createProgram();
  for (const [type, src] of [[gl.VERTEX_SHADER, 'attribute vec2 p; void main(){ gl_Position=vec4(p,0.,1.); }'], [gl.FRAGMENT_SHADER, frag]]) {
    const s = gl.createShader(type); gl.shaderSource(s, src); gl.compileShader(s); gl.attachShader(prog, s);
  }
  gl.linkProgram(prog); if (!gl.getProgramParameter(prog, gl.LINK_STATUS)) { console.error(gl.getProgramInfoLog(prog)); return false; }
  gl.useProgram(prog); gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
  gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 3, -1, -1, 3]), gl.STATIC_DRAW);
  const at = gl.getAttribLocation(prog, 'p'); gl.enableVertexAttribArray(at); gl.vertexAttribPointer(at, 2, gl.FLOAT, false, 0, 0);
  el.addEventListener('webglcontextlost', () => { el.style.visibility = 'hidden'; });      // the card is gone (seen under Wine): the picture behind it instead of a white field
  const seat = {}, u = n => seat[n] ??= gl.getUniformLocation(prog, n);
  fires.push((clock, dt) => {
    const w = el.clientWidth, h = el.clientHeight; if (!w || !h || !el.isConnected) return;
    const pw = Math.round(w * detail(w)), ph = Math.round(h * detail(w)); if (el.width !== pw || el.height !== ph) { el.width = pw; el.height = ph; gl.viewport(0, 0, pw, ph); }
    gl.uniform2f(u('size'), pw, ph); gl.uniform2f(u('view'), w, h); gl.uniform1f(u('t'), clock); before(gl, u, dt, w, h); gl.drawArrays(gl.TRIANGLES, 0, 3);
  });
  return true;
}
function be_calm(yes) { if (calm.matches === yes) return; calm.matches = yes; document.documentElement.classList.toggle('calm', yes); if (yes) for (const k of ['--tx', '--ty']) document.documentElement.style.removeProperty(k); kindle(); }
const toward = (now, want, dt, up, down) => now + (want - now) * (1 - Math.exp(-dt * (want > now ? up : down)));

const stage = { hot: 0, surge: 0 };   // hot: the pointer is on Play; surge: the game starts
// Grey towers in the ash at the lower edge, as wide as the window; drawn once for every size of it.
function draw_city(el) {
  const k = Math.min(devicePixelRatio, 2), W = el.width = Math.round(innerWidth * k), H = el.height = Math.round(innerHeight * k), g = el.getContext('2d'); let seed = 11; const rnd = (a = 0, b = 1) => { seed = (seed * 16807) % 2147483647; return a + seed / 2147483647 * (b - a); };
  const sky = g.createLinearGradient(0, 0, 0, H); sky.addColorStop(0, '#f6f3ef'); sky.addColorStop(.55, '#ece8e2'); sky.addColorStop(1, '#cbc4bb'); g.fillStyle = sky; g.fillRect(0, 0, W, H);
  const smoke = (x, y, r, a, c = '120,112,106') => { const f = g.createRadialGradient(x, y, 0, x, y, r); f.addColorStop(0, `rgba(${c},${a})`); f.addColorStop(1, `rgba(${c},0)`); g.fillStyle = f; g.fillRect(x - r, y - r, 2 * r, 2 * r); };
  for (let i = 0; i < 26; i++) smoke(rnd(0, W), H * rnd(.35, 1.02), W * rnd(.05, .2), rnd(.03, .11));
  for (const [tall, colour, dark, step] of [[.30, '#c5beb6', .05, 34], [.22, '#a9a19a', .10, 44], [.13, '#7d7670', .16, 58]]) {
    for (let x = -20 * k; x < W;) { const w = rnd(.6, 1.5) * step * k, h = H * tall * rnd(.35, 1), y = H - h; g.fillStyle = colour; g.fillRect(x, y, w, h); if (rnd() < .35) g.fillRect(x + w * .42, y - h * .16, Math.max(1, w * .05), h * .16); if (rnd() < .3) { g.beginPath(); g.moveTo(x, y); g.lineTo(x + w * rnd(.2, .9), y - h * rnd(.04, .1)); g.lineTo(x + w, y); g.fill(); }
      g.fillStyle = `rgba(20,14,12,${dark})`; g.fillRect(x + w * .72, y, w * .28, h); for (let wy = y + 7 * k; wy < H; wy += 8 * k) for (let wx = x + 4 * k; wx < x + w - 5 * k; wx += 7 * k) if (rnd() < .5) g.fillRect(wx, wy, 3 * k, 4 * k);
      x += w + (rnd() < .3 ? rnd(0, 1.4) * step * k : 0); }
    const mist = g.createLinearGradient(0, H * (1 - tall), 0, H); mist.addColorStop(0, 'rgba(236,232,226,0)'); mist.addColorStop(1, 'rgba(236,232,226,.62)'); g.fillStyle = mist; g.fillRect(0, H * (1 - tall), W, H * tall); }
  for (let i = 0; i < W * H / 9000; i++) { const dark = rnd() < .7, r = rnd() < .97 ? rnd(.3, 1.1) : rnd(1.2, 3); g.fillStyle = dark ? `rgba(40,30,26,${rnd(.05, .4)})` : `rgba(160,20,26,${rnd(.1, .5)})`; g.beginPath(); g.ellipse(rnd(0, W), rnd(0, H), r * k * rnd(.6, 1.8), r * k, rnd(0, 3), 0, 7); g.fill(); }
}
// Embers rise and ashes fall, few of them; more when the game starts
function burn_air(el) {
  const g = el.getContext('2d'), all = []; let seen = '';
  const born = (p, any) => { const ember = Math.random() < (stage.surge > .1 ? .95 : .6); Object.assign(p, { ember, x: Math.random() * innerWidth, y: any ? Math.random() * innerHeight : ember ? innerHeight + 8 : -8, r: ember ? .7 + Math.random() * 1.7 : .8 + Math.random() * 2.2, v: ember ? -(24 + Math.random() * 62) : 9 + Math.random() * 20, w: Math.random() * 6.3, s: .6 + Math.random() * 1.6 }); return p; };
  fires.push((clock, dt) => {
    const k = Math.min(devicePixelRatio, 2), size = innerWidth + 'x' + innerHeight + k; if (size !== seen) { seen = size; el.width = innerWidth * k; el.height = innerHeight * k; } g.setTransform(k, 0, 0, k, 0, 0); g.clearRect(0, 0, innerWidth, innerHeight);
    stage.surge = Math.max(0, stage.surge - dt * .7); air.lean = toward(air.lean, air.wind, dt, 3, 3); while (all.length < 46) all.push(born({}, true));
    for (const p of all) { p.y += p.v * dt * (p.ember ? 1 + stage.surge * 4 : 1); p.x += (Math.sin(clock * p.s + p.w) * 12 + air.lean * 22) * dt; if (p.y < -12 || p.y > innerHeight + 12) born(p);
      g.beginPath(); if (p.ember) { const a = .35 + .4 * Math.sin(clock * 5 * p.s + p.w) ** 2; g.fillStyle = `rgba(196,${22 + 30 * a | 0},30,${a})`; g.arc(p.x, p.y, p.r, 0, 7); } else { g.fillStyle = 'rgba(70,60,55,.22)'; g.ellipse(p.x, p.y, p.r * 1.7, p.r * .7, clock * p.s + p.w, 0, 7); } g.fill(); }
  });
}
// what: () => list of { x, half, top (from the canvas' bottom), want }; the heat of each is kept here and follows want
function burn_licks(el, reach, deep, what) {
  const heats = new Float32Array(16), out = new Float32Array(64);   // at most 16 buttons, as in LICKS
  hearth(el, LICKS, () => 1, (gl, u, dt) => {
    const list = what(dt); out.fill(0);
    list.forEach((s, i) => { heats[i] = toward(heats[i], s.want, dt, 9, 2.4); out.set([s.x, s.half, s.top, heats[i]], i * 4); });
    gl.uniform4fv(u('src'), out); gl.uniform1f(u('reach'), reach); gl.uniform1f(u('deep'), deep);
  });
}
let fire_clock = 20;
function fire_step(now) {
  fire_raf = 0; if (fire_rests()) return;
  const dt = calm.matches ? 9 : Math.min(now - fire_last, 60) / 1000;
  if (calm.matches || now - fire_last >= 30) { fire_last = now; if (!calm.matches) fire_clock = fire_clock > 600 ? 20 : fire_clock + dt; for (const f of fires) f(fire_clock, dt); }
  if (!calm.matches) fire_raf = requestAnimationFrame(fire_step);
}
const kindle = () => { fire_raf ||= requestAnimationFrame(fire_step); };   // go on (or, with animations off, draw once more)
for (const [who, what] of [[window, 'focus'], [window, 'resize'], [document, 'visibilitychange']]) who.addEventListener(what, kindle);

// ---- sparks: thrown from metal that is struck ----
const sparks = []; let spark_raf = 0, spark_last = 0;
function strike(x, y, n = 14, force = 1) {
  if (calm.matches) return;
  for (let i = 0; i < n && sparks.length < 240; i++) { const a = -Math.PI / 2 + (Math.random() - .5) * 2.6, v = (90 + Math.random() * 330) * force; sparks.push({ x, y, vx: Math.cos(a) * v, vy: Math.sin(a) * v, age: 0, life: .3 + Math.random() * .55 }); }
  if (!spark_raf) { spark_last = performance.now(); spark_raf = requestAnimationFrame(spark_step); }
}
function spark_step(now) {
  const el = document.querySelector('#sparks'), g = el.getContext('2d'), k = devicePixelRatio, dt = Math.min(now - spark_last, 50) / 1000; spark_last = now;
  const w = Math.round(innerWidth * k), h = Math.round(innerHeight * k); if (el.width !== w || el.height !== h) { el.width = w; el.height = h; }
  g.setTransform(k, 0, 0, k, 0, 0); g.clearRect(0, 0, innerWidth, innerHeight); g.globalCompositeOperation = 'lighter'; g.lineCap = 'round';
  for (let i = sparks.length; i--;) {
    const s = sparks[i]; s.age += dt; if (s.age >= s.life) { sparks.splice(i, 1); continue; }
    s.vy += 760 * dt; s.vx *= 1 - 1.4 * dt; s.x += s.vx * dt; s.y += s.vy * dt; const f = 1 - s.age / s.life;
    g.strokeStyle = `rgba(255,${Math.round(40 + 190 * f)},${Math.round(40 + 180 * f * f)},${f})`; g.lineWidth = .8 + 1.4 * f; g.beginPath(); g.moveTo(s.x, s.y); g.lineTo(s.x - s.vx * .022, s.y - s.vy * .022); g.stroke();
  }
  spark_raf = sparks.length ? requestAnimationFrame(spark_step) : 0;
}

// ---- the hand: what is touched warms up, the picture of the Play page shifts a little ----
const METAL = '.btn,.big,.key,.scene,.bay';
addEventListener('pointermove', e => {
  air.x = e.clientX; air.y = e.clientY; const x = e.clientX / innerWidth * 2 - 1, y = e.clientY / innerHeight * 2 - 1; air.wind = x; if (calm.matches) return;
  const r = document.documentElement.style; r.setProperty('--tx', x.toFixed(3)); r.setProperty('--ty', y.toFixed(3));
  const m = e.target.closest?.(METAL); if (m) { const b = m.getBoundingClientRect(); m.style.setProperty('--mx', e.clientX - b.left + 'px'); m.style.setProperty('--my', e.clientY - b.top + 'px'); }
}, { passive: true });
document.documentElement.addEventListener('pointerleave', () => { air.x = air.y = -999; air.wind = 0; });
addEventListener('pointerdown', e => { const m = e.target.closest?.(METAL + ',.switch'); if (m && !m.disabled) strike(e.clientX, e.clientY, m.matches('.big') ? 40 : 14, m.matches('.big') ? 1.5 : 1); }, { passive: true });
