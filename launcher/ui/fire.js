// Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
'use strict';
// Everything that moves: the scrapyard at night behind the pages (stage), the flames round the dock's buttons and the Play button
// (licks), and the sparks. One clock drives them, about 30 times a second. It stops while the window is hidden, and while the game
// runs and this window is not in front. With its switch off (Performance page) there are still pictures only; without WebGL the steel plate stays.
const calm = { matches: false }, fires = [], air = { x: -999, y: -999, wind: 0, lean: 0 };
let fire_raf = 0, fire_last = 0, fire_rests = () => false;
const NOISE = `precision highp float;
uniform vec2 size, view; uniform float t;
float hash(vec2 p){ p=fract(p*vec2(123.34,456.21)); p+=dot(p,p+45.32); return fract(p.x*p.y); }
float noise(vec2 p){ vec2 i=floor(p), f=fract(p); f=f*f*(3.-2.*f);
return mix(mix(hash(i),hash(i+vec2(1,0)),f.x),mix(hash(i+vec2(0,1)),hash(i+vec2(1,1)),f.x),f.y); }
float fbm(vec2 p){ float v=0., a=.5; for(int i=0;i<4;i++){ v+=a*noise(p); p=p*2.03+17.; a*=.5; } return v/.9375; }
vec3 heat(float x){ vec3 c=mix(vec3(0),vec3(.62,.09,.01),smoothstep(0.,.35,x));
c=mix(c,vec3(.98,.38,.05),smoothstep(.3,.6,x)); c=mix(c,vec3(1.,.72,.22),smoothstep(.55,.82,x)); return mix(c,vec3(1.,.95,.76),smoothstep(.82,1.,x)); }
float body(vec2 q, float twist){ vec2 w=vec2(fbm(q*.9+3.),fbm(q*.9+41.))-.5; float f=fbm(q*1.15+w*1.9);
float r=1.-abs(2.*fbm(q*1.5+w*2.6+vec2(9.,-t*twist))-1.); return (f*.75+r*.5)*1.5-.3; }
`;
// The yard is our own drawing: three layers of black shapes (draw_yard) in the red, green and blue of one picture. The shader puts mist
// between them, moves them against each other with the pointer, and lights them: a torch at the pointer, the car's lamps at Play.
const STAGE = NOISE + `uniform float power, wind; uniform vec2 hand, car; uniform sampler2D yard;
float motes(vec2 p, float cell, float seed){ p+=vec2(-t*9.,sin(t*.3+seed)*14.-t*4.); vec2 i=floor(p/cell), f=p-(i+.5)*cell; float r=hash(i+seed); if(r<.6) return 0.;
f-=(vec2(hash(i+seed+7.),hash(i+seed+13.))-.5)*cell*.7; return smoothstep(1.7,.3,length(f))*(.5+.5*sin(t*(.6+r)+r*40.)); }
vec3 look(vec2 p, vec3 move){ float s=max(1.,view.x/1850.); vec2 q=vec2((p.x-view.x*.5)/(2048.*s)+.5,(p.y-94.)/(512.*s)); vec3 m;
m.r=texture2D(yard,q+vec2(move.x,0.)).r; m.g=texture2D(yard,q+vec2(move.y,0.)).g; m.b=texture2D(yard,q+vec2(move.z,0.)).b; return q.y>.995?vec3(0.):m; }
float box(vec2 p, vec2 b, float r){ vec2 d=abs(p)-b+r; return length(max(d,0.))+min(max(d.x,d.y),0.)-r; }
void main(){ vec2 p=gl_FragCoord.xy/size*view; float on=min(power,1.), hot=max(power-1.,0.), y=max(p.y-94.,0.);
vec3 move=wind*vec3(.003,.008,.017), m=look(p,move), rim=clamp(m-look(p+vec2(0.,2.5),move),0.,1.);
float m1=fbm(vec2(p.x/330.-t*.035,p.y/120.+t*.012)), m2=fbm(vec2(p.x/230.-t*.07+9.,p.y/75.+t*.02));
vec2 dh=(p-hand)/210.; float torch=exp(-dot(dh,dh)*2.2);
vec3 sky=mix(vec3(.026,.031,.038),vec3(.30,.165,.075),exp(-y/150.)*.62)+vec3(.05,.055,.062)*m1*exp(-y/420.), mist=vec3(.25,.155,.09);
vec3 c=mix(sky,sky*.42+vec3(.008,.010,.013),m.r); c=mix(c,mist,m1*m1*.75*exp(-y/120.));
c=mix(c,vec3(.022,.024,.028),m.g*.96); c=mix(c,mist*.8,m2*m2*.7*exp(-y/70.)); c=mix(c,vec3(.009,.010,.012),m.b);
c+=(rim.r*.05+rim.g*.10+rim.b*.13)*vec3(1.,.72,.5); c+=torch*(vec3(.10,.085,.065)*(.45+m1)+dot(rim,vec3(.35,.5,.6))*vec3(1.,.86,.66));
vec2 q=p-car; vec2 a=vec2(abs(q.x),q.y);
float cab=box(vec2(a.x+max(q.y-50.,0.)*.42,q.y-88.),vec2(232.,66.),26.), hull=min(box(q-vec2(0.,-26.),vec2(322.,76.),26.),box(a-vec2(238.,30.),vec2(76.,34.),24.)), d=min(cab,hull);
float solid=smoothstep(1.,-1.,d)*on; c=mix(c,vec3(.013,.014,.017),solid);
float glass=smoothstep(1.,-1.,box(vec2(a.x+max(q.y-50.,0.)*.42,q.y-98.),vec2(208.,44.),16.))*on; c+=glass*vec3(.016,.021,.027)*(1.+2.*m1);
c+=on*smoothstep(3.,0.,abs(d+1.5))*step(d,0.5)*smoothstep(-40.,60.,q.y)*vec3(.20,.15,.11);
float flick=.93+.07*noise(vec2(t*9.,3.)), I=on*(.34+.66*smoothstep(0.,.18,hot)+hot*1.4)*flick; vec2 l=a-vec2(238.,22.); float r=length(l), fog=.55+.9*m2;
c+=on*smoothstep(27.,25.,r)*vec3(.05); float lamp=smoothstep(22.,17.,r)*(.72+.28*step(.35,fract(l.x/7.)));
c+=I*(lamp*vec3(1.15,1.,.76)+vec3(1.,.80,.52)*(.55*exp(-r/26.)+.30*fog*exp(-r/110.)+.12*fog*exp(-r/330.)+.42*exp(-abs(l.y)/2.6)*exp(-abs(l.x)/150.)));
c+=(motes(p,74.,1.)+motes(p*1.3,58.,5.)*.7)*(vec3(.10)+.9*torch*vec3(1.,.85,.65)+I*.8*exp(-r/220.)*vec3(1.,.85,.6));
c*=mix(.62,1.,on)*(1.-.35*smoothstep(.35,1.,length((p/view-vec2(.5,.45))*vec2(1.,.9))*1.35)); c+=(hash(gl_FragCoord.xy+fract(t))-.5)/170.;
gl_FragColor=vec4(clamp(c,0.,1.),1.); }`;
function draw_yard() {
  let seed = 7; const rnd = (a = 0, b = 1) => { seed = (seed * 16807) % 2147483647; return a + seed / 2147483647 * (b - a); }, W = 2048, H = 512;
  const sheet = (w = W, hh = H) => { const c = document.createElement('canvas'); c.width = w; c.height = hh; return c; }, out = sheet(), o = out.getContext('2d'); o.fillStyle = '#000'; o.fillRect(0, 0, W, H); o.globalCompositeOperation = 'lighter';
  const layer = (colour, paint) => { const c = sheet(), g = c.getContext('2d'); g.fillStyle = g.strokeStyle = colour; g.lineCap = 'round'; paint(g); o.drawImage(c, 0, 0); };
  function wreck(g, x, y, w, hh, flat) {   // a car from the side, on the ground line y; flat: pressed
    g.save(); g.translate(x, y); g.rotate(rnd(-.035, .035)); if (rnd() < .5) g.scale(-1, 1); g.scale(w / 100, hh / 34); const van = !flat && rnd() < .25;
    g.beginPath(); g.moveTo(-50, -4); g.lineTo(-49, -17); if (van) { g.lineTo(-46, -36); g.lineTo(22, -36); g.lineTo(32, -20); } else { g.lineTo(-30, -20); g.lineTo(-20, -33); g.lineTo(10, -33); g.lineTo(24, -20); } g.lineTo(46, -16); g.lineTo(50, -4); g.closePath(); g.fill();
    if (!flat) for (const k of [-30, 30]) { g.beginPath(); g.arc(k, -4, 8, 0, 7); g.fill(); }
    g.globalCompositeOperation = 'destination-out'; g.beginPath(); if (van) g.rect(8, -32, 13, 10); else { g.moveTo(-25, -20.500); g.lineTo(-18, -30); g.lineTo(-6, -30); g.lineTo(-6, -20.500); g.closePath(); g.moveTo(-3, -20.500); g.lineTo(-3, -30); g.lineTo(9, -30); g.lineTo(18, -20.500); } g.fill();
    if (!flat) for (const k of [-30, 30]) { g.beginPath(); g.arc(k, -4, 3, 0, 7); g.fill(); }
    g.restore();
  }
  const pile = (g, x, n, w) => { let y = H; for (let i = 0; i < n; i++) { const hh = w * rnd(.19, .27); wreck(g, x + rnd(-w * .07, w * .07), y, w * rnd(.92, 1.06), hh, i < n - 1); y -= hh * .93; } };
  const heap = (g, x, w, hh) => { g.beginPath(); g.moveTo(x - w, H); for (let i = 0; i <= 26; i++) { const u = i / 13 - 1; g.lineTo(x + u * w, H - hh * Math.pow(Math.cos(u * 1.57), .8) - rnd(0, hh * .13)); } g.lineTo(x + w, H); g.fill(); for (let i = 0; i < 12; i++) { const u = rnd(-.75, .75), y = H - hh * Math.cos(u * 1.57) * .95; g.lineWidth = rnd(1.5, 4); g.beginPath(); g.moveTo(x + u * w, y + 12); g.lineTo(x + u * w + rnd(-20, 20), y - rnd(8, 34)); g.stroke(); } };
  const truss = (g, x1, y1, x2, y2, w) => { const n = Math.round(Math.hypot(x2 - x1, y2 - y1) / w), a = Math.atan2(y2 - y1, x2 - x1), px = -Math.sin(a) * w / 2, py = Math.cos(a) * w / 2, at = (i, s) => [x1 + (x2 - x1) * i / n + px * s, y1 + (y2 - y1) * i / n + py * s]; g.beginPath(); for (const s of [1, -1]) { g.moveTo(...at(0, s)); g.lineTo(...at(n, s)); } g.moveTo(...at(0, 1)); for (let i = 1; i <= n; i++) g.lineTo(...at(i, i % 2 ? -1 : 1)); g.stroke(); };
  layer('#f00', g => {
    for (const [x, w, k] of [[120, 260, 90], [560, 300, 70], [1010, 380, 60], [1480, 300, 85], [1930, 260, 110]]) heap(g, x, w, k);
    for (const [x, w, k] of [[700, 26, 210], [752, 20, 170], [1330, 24, 190]]) { g.fillRect(x, H - k, w, k); g.fillRect(x - 4, H - k, w + 8, 7); }
    g.lineWidth = 3; truss(g, 330, H, 330, 96, 20); truss(g, 210, 100, 640, 100, 16); g.fillRect(212, 104, 46, 34); g.fillRect(316, 104, 34, 30); g.lineWidth = 2.500; g.beginPath(); g.moveTo(330, 52); g.lineTo(330, 100); g.moveTo(230, 96); g.lineTo(330, 52); g.lineTo(600, 94); g.moveTo(560, 104); g.lineTo(560, 200); g.stroke();
    g.fillRect(536, 198, 48, 12); wreck(g, 560, 238, 92, 28, false);
    g.lineWidth = 2.500; for (const x of [1640, 1880]) { truss(g, x, H, x, 190, 16); g.beginPath(); for (const y of [215, 245]) { g.moveTo(x - 46, y); g.lineTo(x + 46, y); } g.stroke(); } g.lineWidth = 1.200; g.beginPath(); for (const k of [-44, 44]) { g.moveTo(1640 + k, 216); g.quadraticCurveTo(1760 + k, 262, 1880 + k, 216); g.moveTo(1880 + k, 216); g.quadraticCurveTo(1980 + k, 256, 2090 + k, 226); } g.stroke();
  });
  layer('#0f0', g => { for (const [x, n, w] of [[60, 5, 150], [225, 7, 145], [385, 6, 150], [540, 4, 140], [690, 2, 140], [1370, 2, 140], [1520, 5, 145], [1680, 6, 150], [1840, 8, 145], [1995, 5, 150]]) pile(g, x, n, w); heap(g, 960, 330, 40); });
  layer('#00f', g => {
    for (const [x, n, w] of [[95, 5, 250], [345, 2, 225], [1960, 6, 245], [1715, 2, 230]]) pile(g, x, n, w);
    for (const [x, n] of [[520, 4], [585, 2], [1525, 3], [1460, 1]]) for (let i = 0; i < n; i++) { g.beginPath(); g.roundRect(x - 32 + rnd(-4, 4), H - 19 * (i + 1), 64, 18, 8); g.fill(); }
  });
  return out;
}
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

const stage = { want: 0, now: 0, surge: 0, x: 640, y: 320 };   // want: 0 the yard alone, 1 with the car behind Play, more = its lamps up; x, y: the Play button
function burn_stage(el) {
  let drawn = false;
  hearth(el, STAGE, w => Math.min(1, 1440 / w), (gl, u, dt, w, h) => {
    if (!drawn) { drawn = true; gl.pixelStorei(gl.UNPACK_FLIP_Y_WEBGL, true); gl.bindTexture(gl.TEXTURE_2D, gl.createTexture()); gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGB, gl.RGB, gl.UNSIGNED_BYTE, draw_yard()); gl.generateMipmap(gl.TEXTURE_2D); for (const k of [gl.TEXTURE_WRAP_S, gl.TEXTURE_WRAP_T]) gl.texParameteri(gl.TEXTURE_2D, k, gl.CLAMP_TO_EDGE); }
    stage.surge = toward(stage.surge, 0, dt, 1, 1.1); stage.now = toward(stage.now, stage.want + stage.surge, dt, 5, 2.6); air.lean = toward(air.lean, air.wind, dt, 3, 3);
    gl.uniform1f(u('power'), stage.now); gl.uniform1f(u('wind'), air.lean); gl.uniform2f(u('hand'), air.x, h - air.y); gl.uniform2f(u('car'), stage.x, h - stage.y);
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
    g.strokeStyle = `rgba(255,${Math.round(90 + 150 * f)},${Math.round(20 + 150 * f * f)},${f})`; g.lineWidth = .8 + 1.4 * f; g.beginPath(); g.moveTo(s.x, s.y); g.lineTo(s.x - s.vx * .022, s.y - s.vy * .022); g.stroke();
  }
  spark_raf = sparks.length ? requestAnimationFrame(spark_step) : 0;
}

// ---- the hand: steel warms up where it is touched, the yard shifts a little and is lit by it ----
const METAL = '.btn,.big,.tile,.key,.scene,#links button';
addEventListener('pointermove', e => {
  air.x = e.clientX; air.y = e.clientY; const x = e.clientX / innerWidth * 2 - 1, y = e.clientY / innerHeight * 2 - 1; air.wind = x; if (calm.matches) return;
  const r = document.documentElement.style; r.setProperty('--tx', x.toFixed(3)); r.setProperty('--ty', y.toFixed(3));
  const m = e.target.closest?.(METAL); if (m) { const b = m.getBoundingClientRect(); m.style.setProperty('--mx', e.clientX - b.left + 'px'); m.style.setProperty('--my', e.clientY - b.top + 'px'); }
}, { passive: true });
document.documentElement.addEventListener('pointerleave', () => { air.x = air.y = -999; air.wind = 0; });
addEventListener('pointerdown', e => { const m = e.target.closest?.(METAL + ',.switch'); if (m && !m.disabled) strike(e.clientX, e.clientY, m.matches('.big') ? 40 : 14, m.matches('.big') ? 1.5 : 1); }, { passive: true });
