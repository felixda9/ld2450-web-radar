#pragma once

static const char PAGE[] PROGMEM = R"HTMLPAGE(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<title>Radar</title>
<link rel="icon" href="data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 32 32'%3E%3Cpath d='M16 3 2 20a22 22 0 0 0 28 0z' fill='%23141f2b'/%3E%3Ccircle cx='17' cy='17' r='4.5' fill='%234dd8ff'/%3E%3C/svg%3E">
<style>
  :root{
    color-scheme:dark;
    --bg:#0d151d; --panel:#141f2b; --rule:#26384a; --raised:#22334a;
    --ink:#dbe7f2; --dim:#8399ad;
    --p0:#4dd8ff; --p1:#ffb340; --p2:#ff6b8a;
  }
  *{box-sizing:border-box}
  html,body{height:100%;margin:0}
  body{display:flex;flex-direction:column;overflow:hidden;
       background:var(--bg);color:var(--ink);
       font:15px/1.35 Bahnschrift,"Avenir Next",Roboto,"Segoe UI",sans-serif;
       font-variant-numeric:tabular-nums}
  button,input{font:inherit;color:inherit}
  :focus-visible{outline:2px solid var(--p0);outline-offset:2px}

  header{flex:none;display:flex;align-items:center;gap:20px;height:52px;padding:0 20px;
         border-bottom:1px solid var(--rule)}
  h1{margin:0;font-size:17px;font-weight:600}
  #status::before{content:"";display:inline-block;width:8px;height:8px;margin-right:8px;
                  border-radius:50%;background:var(--p0)}
  #status.bad{color:var(--p1)}
  #status.bad::before{background:var(--p1)}
  #fps{margin-left:auto;color:var(--dim)}

  main{flex:1;display:flex;min-height:0}
  #plot{flex:1;min-width:0;height:100%;display:block}
  aside{flex:none;width:300px;padding:16px 20px;overflow-y:auto;
        background:var(--panel);border-left:1px solid var(--rule)}

  table{width:100%;border-collapse:collapse}
  .people{height:136px;margin-bottom:12px;border-bottom:1px solid var(--rule)}
  th{padding:0 0 6px;font-weight:400;color:var(--dim);text-align:right}
  td{padding:0;height:32px;text-align:right;font-size:17px}
  th:first-child,td:first-child{width:28px;text-align:left}
  td i{display:block;width:10px;height:10px;border-radius:50%}
  tr.lost{opacity:.45}
  #empty{margin:0;color:var(--dim)}

  fieldset{border:0;margin:0;padding:0;min-width:0}
  fieldset:disabled{opacity:.45}
  .row{display:flex;align-items:center;justify-content:space-between;gap:12px;min-height:42px}
  .row[hidden]{display:none}
  .num{color:var(--dim)}

  .seg{display:flex;border:1px solid var(--rule);border-radius:5px;overflow:hidden}
  .seg label+label{border-left:1px solid var(--rule)}
  .seg input{position:absolute;opacity:0;pointer-events:none}
  .seg span{display:block;padding:5px 11px;color:var(--dim);cursor:pointer;white-space:nowrap}
  .seg :checked+span{background:var(--raised);color:var(--p0)}
  .seg:focus-within:has(:focus-visible){outline:2px solid var(--p0);outline-offset:2px}

  .switch{appearance:none;flex:none;position:relative;width:38px;height:22px;margin:0;
          border-radius:11px;background:var(--rule);cursor:pointer;transition:background .12s}
  .switch::after{content:"";position:absolute;left:3px;top:3px;width:16px;height:16px;
                 border-radius:50%;background:var(--ink);transition:transform .12s}
  .switch:checked{background:var(--p0)}
  .switch:checked::after{background:var(--bg);transform:translateX(16px)}

  details{margin-top:10px;border-top:1px solid var(--rule)}
  summary{padding:14px 0 8px;cursor:pointer}
  .slider{display:grid;grid-template-columns:1fr auto;padding:6px 0 8px}
  .slider input{grid-column:1/-1;width:100%;margin:8px 0 0;accent-color:var(--p0)}
  .link{display:flex;align-items:center;min-height:36px;padding:0;border:0;background:none;
        color:var(--p0);text-decoration:none;cursor:pointer}
  .link.sure{color:var(--p1)}

  @media (max-width:760px){
    html,body{height:auto}
    body{overflow:auto}
    header{padding:0 16px}
    main{display:block}
    #plot{width:100%;height:calc(58vw + 44px)}
    aside{width:auto;padding:16px;border-left:0;border-top:1px solid var(--rule)}
  }
  @media (prefers-reduced-motion:reduce){*{transition:none!important}}
</style>
</head>
<body>
<header>
  <h1>LD2450 Radar</h1>
  <span id="status" role="status" class="bad">Connecting</span>
  <span id="fps"></span>
</header>

<main>
<canvas id="plot" role="img" aria-label="Radar"></canvas>
<aside>
  <div class="people">
    <table id="people" hidden>
      <thead><tr><th></th><th>Distance</th><th>Angle</th><th>Speed</th></tr></thead>
      <tbody></tbody>
    </table>
    <p id="empty">Nobody in view</p>
  </div>

  <div class="row" role="radiogroup" aria-label="Range">Range
    <div class="seg">
      <label><input type="radio" name="range" value="3000"><span>3 m</span></label>
      <label><input type="radio" name="range" value="6000"><span>6 m</span></label>
      <label><input type="radio" name="range" value="8000"><span>8 m</span></label>
    </div>
  </div>
  <label class="row">Raw points <input type="checkbox" class="switch" id="raw"></label>

  <fieldset id="board">
    <label class="row">Flip left and right <input type="checkbox" class="switch" id="mirror"></label>
    <div class="row" role="radiogroup" aria-label="Track">Track
      <div class="seg">
        <label><input type="radio" name="mode" value="single"><span>1 person</span></label>
        <label><input type="radio" name="mode" value="multi"><span>Up to 3</span></label>
      </div>
    </div>
    <div class="row">Aim <span class="num" id="aim"></span></div>
    <div class="row" id="zones" hidden>Zone filter
      <button class="link" id="zoneoff">Turn off</button></div>

    <details>
      <summary>Tuning</summary>
      <label class="slider">Smoothing <span class="num" id="azv"></span>
        <input type="range" id="az" min="0.10" max="0.97" step="0.01"></label>
      <label class="slider">Hold lost people <span class="num" id="coastv"></span>
        <input type="range" id="coast" min="0" max="60" step="1"></label>
      <label class="slider">Sideways jump <span class="num" id="gxv"></span>
        <input type="range" id="gx" min="200" max="3000" step="50"></label>
      <button class="link" id="tunereset">Reset tuning</button>
      <button class="link" id="factory">Factory reset radar</button>
      <a class="link" href="/log" download="radar.csv">Download log</a>
    </details>
  </fieldset>
</aside>
</main>

<script>
const $ = id => document.getElementById(id);
const FOV = Math.PI/3, TRAIL = 45, LOST_MS = 1500, FRAME_S = 0.09;

const cv = $('plot'), ctx = cv.getContext('2d');
const calm = matchMedia('(prefers-reduced-motion:reduce)');
const people = new Map();            // track id -> {x, y, trail, t}
let data = null, lastMsg = -1e9, lastFrame = -1;
let maxRange = +localStorage.range || 6000;
let showRaw = localStorage.raw === '1';

/* ---- drawing ---- */

const css = getComputedStyle(document.documentElement);
const INK = css.getPropertyValue('--ink'), DIM = css.getPropertyValue('--dim');
const BG  = css.getPropertyValue('--bg');
const COLORS = ['--p0','--p1','--p2'].map(k => css.getPropertyValue(k));
const FONT = getComputedStyle(document.body).fontFamily;

let W = 0, H = 0;
function fit(){
  const d = devicePixelRatio || 1;
  W = cv.clientWidth; H = cv.clientHeight;
  cv.width = Math.round(W*d); cv.height = Math.round(H*d);
  ctx.setTransform(d,0,0,d,0,0);
}
new ResizeObserver(fit).observe(cv);
addEventListener('resize', fit);
fit();

function line(x1, y1, x2, y2){
  ctx.beginPath(); ctx.moveTo(x1, y1); ctx.lineTo(x2, y2); ctx.stroke();
}

let prev = performance.now();
function draw(now){
  const dt = Math.min(now - prev, 100); prev = now;
  const lost = setStatus(now);

  const small = W < 560;
  const padX = small ? 16 : 40, top = small ? 24 : 36, bottom = small ? 16 : 32;
  const k = Math.min((W - 2*padX)/(2*maxRange*Math.sin(FOV)), (H - top - bottom)/maxRange);
  const ox = W/2, oy = top + (H - top - bottom - maxRange*k)*0.3;
  const px = x => ox + x*k, py = y => oy + y*k;
  const R = maxRange*k;

  ctx.clearRect(0,0,W,H);
  ctx.globalAlpha = lost ? 0.5 : 1;

  ctx.beginPath();
  ctx.moveTo(ox, oy); ctx.arc(ox, oy, R, Math.PI/2 - FOV, Math.PI/2 + FOV); ctx.closePath();
  ctx.fillStyle = '#111c27'; ctx.fill();

  if (data && data.mod.zt > 0){
    ctx.save(); ctx.clip(); drawZones(px, py, k); ctx.restore();
  }

  ctx.lineWidth = 1;
  for (let a = -2; a <= 2; a++){
    ctx.strokeStyle = a ? '#26394b' : '#3a5670';
    line(ox, oy, ox + Math.sin(a*FOV/2)*R, oy + Math.cos(a*FOV/2)*R);
  }
  ctx.font = '13px '+FONT;
  ctx.textAlign = 'left'; ctx.textBaseline = 'alphabetic';
  const la = -FOV + 0.12;
  for (let m = 1; m <= maxRange/1000; m++){
    const r = m*1000*k;
    ctx.beginPath(); ctx.arc(ox, oy, r, Math.PI/2 - FOV, Math.PI/2 + FOV);
    ctx.strokeStyle = '#2f465c'; ctx.stroke();
    ctx.fillStyle = DIM;
    ctx.fillText(m+' m', ox + Math.sin(la)*r + 5, oy + Math.cos(la)*r - 5);
  }

  ctx.beginPath(); ctx.arc(ox, oy, 5, 0, 7); ctx.fillStyle = INK; ctx.fill();

  if (!lost){
    const ease = calm.matches ? 1 : 1 - Math.exp(-dt/70);
    for (const p of people.values()){
      p.x += (p.t.fx - p.x)*ease;
      p.y += (p.t.fy - p.y)*ease;
      drawTrail(p, px, py);
    }
    if (showRaw) for (const p of people.values()) drawRaw(p, px, py);
    for (const p of people.values()) drawPerson(p, px, py, k);
  }
  ctx.globalAlpha = 1;
  requestAnimationFrame(draw);
}

function setStatus(now){
  const silent = now - lastMsg > LOST_MS;
  const text = silent ? (data ? 'Connection lost' : 'Connecting')
             : data.age > LOST_MS ? 'No signal from the radar' : 'Live';
  const el = $('status');
  if (el.textContent !== text){
    el.textContent = text;
    el.className = text === 'Live' ? '' : 'bad';
  }
  return text !== 'Live';
}

function drawTrail(p, px, py){                   // a ribbon that narrows with age
  const pts = p.trail.map((q,i,t) => {
    const a = t[Math.max(i-2, 0)], b = t[Math.min(i+2, t.length-1)];
    return [px((a.x+q.x+b.x)/3), py((a.y+q.y+b.y)/3)];
  });
  pts.splice(-2, 2, [px(p.x), py(p.y)]);
  if (pts.length < 3) return;
  const left = [], right = [];
  pts.forEach(([x,y], i) => {
    const a = pts[Math.max(i-1, 0)], b = pts[Math.min(i+1, pts.length-1)];
    const l = Math.hypot(b[0]-a[0], b[1]-a[1]) || 1, w = 3.5*i/pts.length/l;
    left.push([x - (b[1]-a[1])*w, y + (b[0]-a[0])*w]);
    right.unshift([x + (b[1]-a[1])*w, y - (b[0]-a[0])*w]);
  });
  ctx.beginPath();
  for (const [x,y] of left.concat(right)) ctx.lineTo(x, y);
  ctx.closePath();
  ctx.fillStyle = COLORS[p.t.c];
  ctx.globalAlpha = 0.35; ctx.fill(); ctx.globalAlpha = 1;
}

function drawRaw(p, px, py){
  ctx.fillStyle = INK;
  p.trail.forEach((q, i) => {
    if (q.rx === undefined) return;
    ctx.globalAlpha = 0.1 + 0.6*i/p.trail.length;
    ctx.beginPath(); ctx.arc(px(q.rx), py(q.ry), 1.75, 0, 7); ctx.fill();
  });
  ctx.globalAlpha = 1;
}

function drawPerson(p, px, py, k){
  const t = p.t, x = px(p.x), y = py(p.y), held = t.m > 2;
  ctx.strokeStyle = ctx.fillStyle = COLORS[t.c];

  ctx.globalAlpha = held ? 0.2 : 0.4;
  ctx.lineWidth = 1;
  ctx.beginPath(); ctx.arc(x, y, 16, 0, 7); ctx.stroke();

  ctx.globalAlpha = held ? 0.45 : 1;
  const v = Math.hypot(t.vx, t.vy);
  if (v > 200 && !held){                         // where they will be in half a second
    const l = Math.min(v*0.5*k, 60)/v;
    ctx.lineWidth = 2;
    line(x, y, x + t.vx*l, y + t.vy*l);
  }
  ctx.beginPath(); ctx.arc(x, y, 6, 0, 7); ctx.fill();

  const text = (Math.hypot(p.x, p.y)/1000).toFixed(1)+' m';
  const flip = x + 80 > W;
  ctx.font = '600 15px '+FONT;
  ctx.textBaseline = 'middle'; ctx.textAlign = flip ? 'right' : 'left';
  ctx.lineJoin = 'round'; ctx.lineWidth = 4; ctx.strokeStyle = BG;
  ctx.strokeText(text, x + (flip ? -23 : 23), y);
  ctx.fillStyle = INK;
  ctx.fillText(text, x + (flip ? -23 : 23), y);
  ctx.globalAlpha = 1;
}

function drawZones(px, py, k){
  const s = data.cfg.mirror ? -1 : 1, z = data.mod.z;
  for (let i = 0; i < 12; i += 4){
    const [x1, y1, x2, y2] = z.slice(i, i+4);
    if (x1 === x2 || y1 === y2) continue;
    ctx.beginPath();
    ctx.rect(px(s*x1), py(y1), s*(x2-x1)*k, (y2-y1)*k);
    if (data.mod.zt === 2){ ctx.fillStyle = 'rgba(131,153,173,.18)'; ctx.fill(); }
    ctx.strokeStyle = DIM; ctx.lineWidth = 1; ctx.stroke();
  }
}

/* ---- aim: the middle bearing of everyone seen past 1.5 m ---- */

const bearings = [];
function aim(){
  if (bearings.length < 15) return null;
  const s = [...bearings].sort((a,b) => a-b);
  return s[s.length >> 1];
}
function aimText(){
  const a = aim();
  if (a === null) return '\u2013';
  const deg = Math.round(Math.abs(a)*180/Math.PI);
  return deg < 3 ? 'Centred' : deg+'\u00b0 '+(a < 0 ? 'left' : 'right');
}
/* ---- data in ---- */

function receive(d){
  if (data && data.cfg.mirror !== d.cfg.mirror) bearings.length = 0;
  data = d;
  lastMsg = performance.now();
  sync(d);
  list(d);
  if (d.age > LOST_MS) people.clear();
  if (d.n === lastFrame) return;                 // same radar frame again
  lastFrame = d.n;

  const seen = new Set();
  for (const t of d.t){
    seen.add(t.id);
    let p = people.get(t.id);
    if (!p) people.set(t.id, p = {x:t.fx, y:t.fy, trail:[]});
    p.t = t;
    p.trail.push(t.m ? {x:t.fx, y:t.fy} : {x:t.fx, y:t.fy, rx:t.x, ry:t.y});
    if (p.trail.length > TRAIL) p.trail.shift();
    if (!t.m && Math.hypot(t.fx, t.fy) > 1500){
      bearings.push(Math.atan2(t.fx, t.fy));
      if (bearings.length > 240) bearings.shift();
    }
  }
  for (const id of people.keys()) if (!seen.has(id)) people.delete(id);

  const n = people.size, label = n === 1 ? '1 person' : n+' people';
  if (cv.getAttribute('aria-label') !== label) cv.setAttribute('aria-label', label);
}

function list(d){
  const deg = t => Math.round(Math.atan2(t.fx, t.fy)*180/Math.PI);
  $('people').hidden = !d.t.length;
  $('empty').hidden = !!d.t.length;
  $('people').tBodies[0].innerHTML = d.t.map(t =>
    '<tr'+(t.m > 2 ? ' class="lost"' : '')+'><td><i style="background:var(--p'+t.c+')"></i></td>'+
    '<td>'+(Math.hypot(t.fx, t.fy)/1000).toFixed(1)+' m</td>'+
    '<td>'+deg(t)+'&deg;</td>'+
    '<td>'+(Math.hypot(t.vx, t.vy)/1000).toFixed(1)+' m/s</td></tr>').join('');
  $('fps').textContent = Math.round(d.fps)+' fps';
}

/* ---- settings ---- */

const SLIDERS = {                    // smoothing runs the other way on the board
  az:    { toBoard: v => (1-v).toFixed(2), toPage: v => 1-v, text: v => Math.round(v*100)+'%' },
  coast: { toBoard: v => v, toPage: v => v, text: v => (v*FRAME_S).toFixed(1)+' s' },
  gx:    { toBoard: v => v, toPage: v => v, text: v => (v/1000).toFixed(1)+' m' },
};
const touched = {};
const hold = id => { touched[id] = performance.now(); };
const free = id => !(performance.now() - touched[id] < 1000);

function sync(d){
  for (const id in SLIDERS) if (free(id)){
    $(id).value = SLIDERS[id].toPage(d.cfg[id]);
    $(id+'v').textContent = SLIDERS[id].text(+$(id).value);
  }
  if (free('mirror')) $('mirror').checked = !!d.cfg.mirror;
  if (free('mode')) for (const r of document.getElementsByName('mode'))
    r.checked = d.mod.mode === (r.value === 'single' ? 1 : 2);
  $('zones').hidden = d.mod.zt <= 0;
  $('aim').textContent = aimText();
}

for (const id in SLIDERS) $(id).oninput = () => {
  hold(id);
  $(id+'v').textContent = SLIDERS[id].text(+$(id).value);
  send(id+'='+SLIDERS[id].toBoard(+$(id).value));
};
$('mirror').onchange = e => { hold('mirror'); send('mirror='+(e.target.checked ? 1 : 0)); };
for (const r of document.getElementsByName('mode'))
  r.onchange = () => { hold('mode'); send('mode='+r.value); };
for (const r of document.getElementsByName('range')){
  r.checked = +r.value === maxRange;
  r.onchange = () => { maxRange = localStorage.range = +r.value; };
}
$('raw').checked = showRaw;
$('raw').onchange = e => { showRaw = e.target.checked; localStorage.raw = showRaw ? 1 : 0; };
$('zoneoff').onclick = () => send('mod=zoneoff');

function confirmed(id, action){      // needs a second press
  const b = $(id), label = b.textContent;
  let timer = 0;
  const calmDown = () => { clearTimeout(timer); timer = 0; b.textContent = label; b.classList.remove('sure'); };
  b.onclick = () => {
    if (timer){ calmDown(); action(); return; }
    b.textContent = 'Press again to reset'; b.classList.add('sure');
    timer = setTimeout(calmDown, 3000);
  };
}
confirmed('tunereset', () => send('prefs=reset'));
confirmed('factory',   () => send('mod=factory'));

/* ---- connection: WebSocket, with polling while it is down ---- */

let ws = null, wsAlive = 0, retry = 0;
const wsOpen = () => ws && ws.readyState === 1;
function send(cmd){ if (wsOpen()) ws.send(cmd); }

function connect(){
  const s = ws = new WebSocket('ws://'+location.hostname+':81/');
  wsAlive = performance.now();
  s.onopen = () => { retry = 0; };
  s.onmessage = e => {
    if (s !== ws) return;
    wsAlive = performance.now();
    receive(JSON.parse(e.data));
  };
  s.onclose = () => { if (s === ws) reconnect(); };
}
function reconnect(){
  const s = ws; ws = null;
  if (s) s.close();
  retry = Math.min(retry + 1, 6);
  setTimeout(connect, 500*retry);
}
setInterval(() => {                  // the board sends twice a second at least
  if (ws && performance.now() - wsAlive > 4000) reconnect();
  $('board').disabled = !wsOpen();
}, 500);

async function poll(){
  let wait = 500;
  if (performance.now() - lastMsg > 1000 || !wsOpen()){
    try {
      const r = await fetch('/targets', {cache:'no-store', signal:AbortSignal.timeout(2000)});
      receive(await r.json());
      wait = 90;
    } catch (e) {}
  }
  setTimeout(poll, wait);
}

connect();
poll();
requestAnimationFrame(draw);
</script>
</body>
</html>)HTMLPAGE";
