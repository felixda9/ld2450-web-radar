#pragma once

static const char PAGE[] PROGMEM = R"HTMLPAGE(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<title>Radar</title>
<link rel="icon" href="data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 32 32'%3E%3Cpath d='M16 3 2 20a22 22 0 0 0 28 0z' fill='%23223449'/%3E%3Ccircle cx='17' cy='17' r='4.5' fill='%234dd8ff'/%3E%3C/svg%3E">
<style>
  :root{
    color-scheme:dark;
    --bg:#0b121a; --panel:#121c27; --raised:#1b2938; --rule:#22323f;
    --ink:#e1ebf4; --dim:#8299ad; --faint:#536a7e; --ok:#46d39a;
    --p0:#4dd8ff; --p1:#ffb340; --p2:#ff6b8a;
  }
  *{box-sizing:border-box}
  html,body{height:100%;margin:0}
  body{display:grid;grid-template:"head head" 52px "scope side" minmax(0,1fr) "hist side" auto / minmax(0,1fr) 332px;
       background:var(--bg);color:var(--ink);overflow:hidden;
       font:15px/1.3 Bahnschrift,"Avenir Next",Roboto,"Segoe UI",sans-serif;
       font-variant-numeric:tabular-nums}
  button,input{font:inherit;color:inherit}
  :focus-visible{outline:2px solid var(--p0);outline-offset:2px}

  header{grid-area:head;display:flex;align-items:stretch;background:var(--panel);
         border-bottom:1px solid var(--rule);white-space:nowrap}
  header>*{display:flex;align-items:center;gap:9px;padding:0 18px}
  header>[hidden]{display:none}
  h1{margin:0;font-size:17px;font-weight:600;border-right:1px solid var(--rule)}
  h1 svg{width:24px;height:24px;margin-left:-2px}
  #status{margin-right:auto}
  #status::before{content:"";width:9px;height:9px;border-radius:50%;background:var(--ok)}
  #status.bad{color:var(--p1)}
  #status.bad::before{background:var(--p1)}
  .stat{color:var(--dim);border-left:1px solid var(--rule)}
  .stat:empty{display:none}
  .bars{display:flex;align-items:flex-end;gap:2px;height:14px}
  .bars i{width:3px;background:var(--faint);opacity:.5}
  .bars i:nth-child(1){height:4px}
  .bars i:nth-child(2){height:7px}
  .bars i:nth-child(3){height:10px}
  .bars i:nth-child(4){height:14px}
  .bars i.on{background:var(--ink);opacity:1}

  .scope{grid-area:scope;position:relative;min-height:0}
  canvas{position:absolute;inset:0;width:100%;height:100%;display:block}
  .tools{position:absolute;z-index:1;top:16px;left:18px;right:18px;display:flex;
         justify-content:space-between;pointer-events:none}
  .tools>*{pointer-events:auto}
  .hist{grid-area:hist;position:relative;height:172px;border-top:1px solid var(--rule);background:#0e1620}
  .hist[hidden]{display:none}

  aside{grid-area:side;overflow-y:auto;background:var(--panel);border-left:1px solid var(--rule)}
  section{padding:14px 18px 12px;border-bottom:1px solid var(--rule)}
  fieldset section:last-child{border:0}
  h2{display:flex;justify-content:space-between;margin:0 0 6px;font-size:15px;font-weight:600}
  h2 span{color:var(--dim);font-weight:400}

  .people{padding:14px 0 0;border-bottom-width:0}
  .people h2{padding:0 18px 4px}
  ul{list-style:none;margin:0;padding:0;border-bottom:1px solid var(--rule)}
  li{display:grid;grid-template-columns:30px 1fr 76px 56px;column-gap:12px;align-items:center;
     height:58px;padding:0 18px;border-top:1px solid var(--rule)}
  li.focus{background:var(--raised)}
  li svg{width:30px;height:30px;color:var(--c)}
  li svg circle{fill:none;stroke:currentColor;stroke-width:1.5;opacity:.45}
  li .dist{font-size:23px;font-weight:600}
  li .pair{text-align:right;line-height:1.35}
  li .pair span{display:block}
  li .pair span+span{color:var(--dim);font-size:13px}
  li.held{opacity:.5}
  li.none,li.none svg{color:var(--faint)}
  li.none .dist{font-size:15px;font-weight:400}

  fieldset{border:0;margin:0;padding:0;min-width:0}
  fieldset:disabled{opacity:.45}
  .row{display:flex;align-items:center;justify-content:space-between;gap:12px;min-height:40px}
  .row[hidden]{display:none}
  .num{color:var(--dim)}

  .seg{display:flex;border:1px solid var(--rule);border-radius:5px;overflow:hidden;background:var(--bg)}
  .seg input{position:absolute;opacity:0;pointer-events:none}
  .seg span,.seg button{display:block;padding:6px 12px;border:0;background:none;
                        color:var(--dim);cursor:pointer;white-space:nowrap}
  .seg label+label,.seg button+button{border-left:1px solid #2a3c4c}
  .seg span:hover,.seg button:hover{color:var(--ink)}
  .seg :checked+span,.seg [aria-pressed=true]{background:var(--raised);color:var(--p0)}
  .seg:has(:focus-visible){outline:2px solid var(--p0);outline-offset:2px}

  .switch{appearance:none;flex:none;position:relative;width:38px;height:22px;margin:0;
          border-radius:11px;background:#2b3e4f;cursor:pointer;transition:background .12s}
  .switch::after{content:"";position:absolute;left:3px;top:3px;width:16px;height:16px;
                 border-radius:50%;background:var(--ink);transition:transform .12s}
  .switch:checked{background:var(--p0)}
  .switch:checked::after{background:var(--bg);transform:translateX(16px)}

  .aim{display:flex;align-items:center;gap:12px}
  .aim svg{width:112px;height:18px}
  #aimv{min-width:62px;text-align:right}

  .slider{display:grid;grid-template-columns:1fr auto;padding:5px 0 6px}
  .slider input{appearance:none;grid-column:1/-1;width:100%;height:20px;margin:3px 0 0;
                background:none;cursor:pointer}
  .slider input::-webkit-slider-runnable-track{height:4px;border-radius:2px;
    background:linear-gradient(var(--p0),var(--p0)) 0/var(--v,50%) 100% no-repeat #2b3e4f}
  .slider input::-webkit-slider-thumb{appearance:none;width:14px;height:20px;margin-top:-8px;
    border-radius:3px;background:var(--ink)}
  .slider input::-moz-range-track{height:4px;border-radius:2px;background:#2b3e4f}
  .slider input::-moz-range-progress{height:4px;border-radius:2px;background:var(--p0)}
  .slider input::-moz-range-thumb{width:14px;height:20px;border:0;border-radius:3px;background:var(--ink)}

  .btns{display:grid;grid-template-columns:1fr 1fr;gap:8px;padding-top:4px}
  .btn{min-height:36px;padding:7px 10px;border:1px solid var(--rule);border-radius:5px;
       background:var(--raised);text-align:center;text-decoration:none;color:var(--ink);cursor:pointer}
  .btn:hover{border-color:var(--faint)}
  .btn.sure{border-color:var(--p1);color:var(--p1)}
  .btn.wide{grid-column:1/-1}

  @media (max-width:820px){
    html,body{height:auto}
    body{display:block;overflow:auto}
    header{height:52px}
    header>*{padding:0 12px}
    #up,#fps,#wifi b{display:none}
    .tools{position:static;padding:12px 12px 0;flex-wrap:wrap;gap:8px}
    #plot{position:static;height:calc(56vw + 58px)}
    .hist{height:156px}
    aside{border-left:0;border-top:1px solid var(--rule)}
  }
  @media (max-width:420px){.tools .seg span,.tools .seg button{padding:6px 8px}}
  @media (prefers-reduced-motion:reduce){*{transition:none!important}}
</style>
</head>
<body>
<header>
  <h1><svg viewBox="0 0 32 32" aria-hidden="true"><path d="M16 4 3 20a21 21 0 0 0 26 0z" fill="#2c465f"/><path d="M9.5 12a12 12 0 0 0 13 0" fill="none" stroke="#5a7d9c" stroke-width="1.5"/><circle cx="18" cy="17" r="3.5" fill="#4dd8ff"/></svg>LD2450 Radar</h1>
  <span id="status" role="status" class="bad">Connecting</span>
  <span class="stat" id="fps"></span>
  <span class="stat" id="wifi" hidden><span class="bars" aria-hidden="true"><i></i><i></i><i></i><i></i></span><b style="font-weight:400"></b></span>
  <span class="stat" id="up"></span>
</header>

<div class="scope">
  <div class="tools">
    <div class="seg" role="radiogroup" aria-label="Range">
      <label><input type="radio" name="range" value="3000"><span>3 m</span></label>
      <label><input type="radio" name="range" value="6000"><span>6 m</span></label>
      <label><input type="radio" name="range" value="8000"><span>8 m</span></label>
    </div>
    <div class="seg" role="group" aria-label="Layers">
      <button data-layer="trails">Trails</button>
      <button data-layer="raw">Raw points</button>
      <button data-layer="heat">Heatmap</button>
      <button data-layer="graph">Graph</button>
    </div>
  </div>
  <canvas id="plot" role="img" aria-label="Radar"></canvas>
</div>

<div class="hist" hidden><canvas id="hist" role="img" aria-label="Distance over the last minute"></canvas></div>

<aside>
  <section class="people">
    <h2>People <span id="count">0</span></h2>
    <ul id="people"></ul>
  </section>

  <fieldset id="board">
    <section>
      <h2>Radar</h2>
      <div class="row" role="radiogroup" aria-label="Track">Track
        <div class="seg">
          <label><input type="radio" name="mode" value="single"><span>1 person</span></label>
          <label><input type="radio" name="mode" value="multi"><span>Up to 3</span></label>
        </div>
      </div>
      <label class="row">Flip left and right <input type="checkbox" class="switch" id="mirror"></label>
      <div class="row">Aim
        <span class="aim">
          <svg viewBox="0 0 112 18" aria-hidden="true">
            <path d="M1 9h110M1 5v8M28.5 6v6M56 2v14M83.5 6v6M111 5v8" stroke="#536a7e" fill="none"/>
            <path id="aimm" d="M0 9l-5-8h10z" visibility="hidden"/>
          </svg>
          <span class="num" id="aimv"></span>
        </span>
      </div>
      <div class="row" id="zones" hidden>Zone filter <button class="btn" id="zoneoff">Turn off</button></div>
    </section>

    <section>
      <h2>Tuning</h2>
      <label class="slider">Smoothing <span class="num" id="azv"></span>
        <input type="range" id="az" min="0.10" max="0.97" step="0.01"></label>
      <label class="slider">Hold lost people <span class="num" id="coastv"></span>
        <input type="range" id="coast" min="0" max="60" step="1"></label>
      <label class="slider">Sideways jump <span class="num" id="gxv"></span>
        <input type="range" id="gx" min="200" max="3000" step="50"></label>
      <div class="btns">
        <button class="btn" id="tunereset">Reset tuning</button>
        <a class="btn" href="/log" download="radar.csv">Download log</a>
        <button class="btn wide" id="factory">Factory reset radar</button>
      </div>
    </section>
  </fieldset>
</aside>

<script>
const $ = id => document.getElementById(id);
const FOV = Math.PI/3, DEG = Math.PI/180;
const TRAIL = 45, LOST_MS = 1500, FRAME_S = 0.09, HIST_MS = 60000;

const calm = matchMedia('(prefers-reduced-motion:reduce)');
const people = new Map();            // track id -> {x, y, t, trail, since, tag}
const past   = new Map();            // track id -> {c, pts:[{t, d, held}]}
let data = null, lastMsg = -1e9, lastFrame = -1;
let maxRange = +localStorage.range || 6000;
let focus = -1, focusFrom = '';      // colour slot under the pointer, and where the pointer is

const layers = {trails:true, raw:false, heat:false, graph:false};
for (const k in layers) if (localStorage[k]) layers[k] = localStorage[k] === '1';

const css = getComputedStyle(document.documentElement);
const token = k => css.getPropertyValue(k).trim();
const INK = token('--ink'), DIM = token('--dim'), FAINT = token('--faint'), BG = token('--bg'), OK = token('--ok');
const COLORS = ['--p0','--p1','--p2'].map(token);
const FONT = getComputedStyle(document.body).fontFamily;

/* ---- canvases ---- */

function surface(cv){
  const s = {cv, ctx:cv.getContext('2d'), W:0, H:0, mouse:null};
  const fit = () => {
    const d = devicePixelRatio || 1;
    s.W = cv.clientWidth; s.H = cv.clientHeight;
    cv.width = Math.round(s.W*d); cv.height = Math.round(s.H*d);
    s.ctx.setTransform(d,0,0,d,0,0);
  };
  new ResizeObserver(fit).observe(cv);
  addEventListener('resize', fit);
  cv.onpointermove = cv.onpointerdown = e => { s.mouse = {x:e.offsetX, y:e.offsetY}; };
  cv.onpointerleave = () => { s.mouse = null; };
  fit();
  return s;
}
const plot = surface($('plot')), hist = surface($('hist'));
const ctx = plot.ctx;

function line(c, x1, y1, x2, y2){
  c.beginPath(); c.moveTo(x1, y1); c.lineTo(x2, y2); c.stroke();
}
function label(c, text, x, y, size, color, align = 'left', weight = 400){
  c.font = weight+' '+size+'px '+FONT;
  c.textAlign = align; c.textBaseline = 'middle';
  c.lineJoin = 'round'; c.lineWidth = 4; c.strokeStyle = BG;
  c.strokeText(text, x, y);
  c.fillStyle = color; c.fillText(text, x, y);
}
const grid = alpha => 'rgba(125,168,205,'+alpha+')';
const metres = mm => (mm/1000).toFixed(1)+' m';
const bearing = rad => Math.round(Math.abs(rad)/DEG)+'\u00b0'+(Math.abs(rad) < DEG/2 ? '' : rad < 0 ? ' left' : ' right');

/* ---- radar plot ---- */

let prev = performance.now();
function draw(now){
  const dt = Math.min(now - prev, 100); prev = now;
  const lost = setStatus(now);
  const {W, H, mouse} = plot, small = W < 560;

  const padX = small ? 36 : 52, padT = small ? 16 : 30, padB = small ? 32 : 42;
  const k = Math.max(0.001, Math.min((W - 2*padX)/(2*maxRange*Math.sin(FOV)), (H - padT - padB)/maxRange));
  const R = maxRange*k, ox = W/2, oy = padT + (H - padT - padB - R)*0.4;
  const px = x => ox + x*k, py = y => oy + y*k;
  const at = (a, r) => [ox + Math.sin(a)*r, oy + Math.cos(a)*r];
  const arc = r => { ctx.beginPath(); ctx.arc(ox, oy, r, Math.PI/2 - FOV, Math.PI/2 + FOV); };

  ctx.clearRect(0, 0, W, H);
  ctx.globalAlpha = lost ? 0.45 : 1;

  ctx.beginPath(); ctx.moveTo(ox, oy);
  ctx.arc(ox, oy, R, Math.PI/2 - FOV, Math.PI/2 + FOV); ctx.closePath();
  const g = ctx.createRadialGradient(ox, oy, 0, ox, oy, R);
  g.addColorStop(0, '#1a2c3d'); g.addColorStop(1, '#0f1a25');
  ctx.fillStyle = g; ctx.fill();
  ctx.save(); ctx.clip();
  if (layers.heat) drawHeat(px, py, k);
  if (data && data.mod.zt > 0) drawZones(px, py, k);
  ctx.restore();

  // range arcs every metre, fainter ones halfway
  ctx.lineWidth = 1;
  for (let m = 0.5; m <= maxRange/1000; m += 0.5){
    arc(m*1000*k);
    ctx.strokeStyle = grid(m % 1 ? 0.08 : 0.24); ctx.stroke();
  }
  for (let a = -60; a <= 60; a += 15){
    ctx.strokeStyle = grid(a === 0 ? 0.42 : a % 30 ? 0.08 : 0.18);
    line(ctx, ox, oy, ...at(a*DEG, R));
  }
  // degree scale
  arc(R + 5); ctx.strokeStyle = '#2c4256'; ctx.stroke();
  for (let a = -60; a <= 60; a += small ? 5 : 1){
    ctx.strokeStyle = a % 15 ? '#34495d' : DIM; ctx.lineWidth = 1;
    line(ctx, ...at(a*DEG, R + 5), ...at(a*DEG, R + 5 + (a % 15 ? a % 5 ? 3 : 6 : 9)));
    if (a % (small ? 30 : 15) === 0)
      label(ctx, Math.abs(a)+'\u00b0', ...at(a*DEG, R + (small ? 23 : 27)), 13, DIM, 'center');
  }
  const labels = [];
  for (let m = 1; m <= maxRange/1000; m++){
    const [x, y] = at(-FOV + 0.1, m*1000*k);
    label(ctx, small ? ''+m : m+' m', x, y, 13, DIM, 'center');
    labels.push({x:x - 14, y:y - 8, w:28, h:16});
  }

  // the module
  ctx.fillStyle = INK; ctx.fillRect(ox - 13, oy - 8, 26, 6);
  if (!lost){ ctx.fillStyle = OK; ctx.fillRect(ox + 7, oy - 7, 4, 4); }

  if (!lost){
    const ease = calm.matches ? 1 : 1 - Math.exp(-dt/70);
    let near = -1;
    for (const p of people.values()){
      p.x += (p.t.fx - p.x)*ease;
      p.y += (p.t.fy - p.y)*ease;
      if (mouse && Math.hypot(px(p.x) - mouse.x, py(p.y) - mouse.y) < 24) near = p.t.c;
    }
    if (mouse || focusFrom === 'plot'){ focus = near; focusFrom = near < 0 ? '' : 'plot'; }
    const fade = p => focus >= 0 && focus !== p.t.c ? 0.3 : 1;
    if (layers.trails) for (const p of people.values()) drawTrail(p, px, py, fade(p));
    if (layers.raw)    for (const p of people.values()) drawRaw(p, px, py, fade(p));
    placeTags(px, py, labels);
    for (const p of people.values()) drawPerson(p, px, py, k, fade(p));
    if (mouse && near < 0) drawCursor(mouse, ox, oy, k, R, arc);
  }
  ctx.globalAlpha = 1;

  if (layers.graph) drawHistory(now, lost);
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
    if (text !== 'Live') people.clear();
    list();
  }
  return text !== 'Live';
}

function drawTrail(p, px, py, fade){             // a ribbon that narrows with age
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
  ctx.globalAlpha = 0.4*fade; ctx.fill(); ctx.globalAlpha = 1;
}

function drawRaw(p, px, py, fade){
  ctx.fillStyle = INK;
  p.trail.forEach((q, i) => {
    if (q.rx === undefined) return;
    ctx.globalAlpha = (0.1 + 0.6*i/p.trail.length)*fade;
    ctx.beginPath(); ctx.arc(px(q.rx), py(q.ry), 1.75, 0, 7); ctx.fill();
  });
  ctx.globalAlpha = 1;
}

// Tags go right or left, above or below: away from other people and tags, and not in the walking direction.
const TAGS = [[1,1], [-1,1], [1,-1], [-1,-1]];
const overlap = (a, b) => Math.max(0, Math.min(a.x + a.w, b.x + b.w) - Math.max(a.x, b.x))*
                          Math.max(0, Math.min(a.y + a.h, b.y + b.h) - Math.max(a.y, b.y));
function placeTags(px, py, labels){
  const boxes = [...labels];
  for (const p of people.values()) boxes.push({p, x:px(p.x) - 17, y:py(p.y) - 17, w:34, h:34});
  for (const p of people.values()){
    const x = px(p.x), y = py(p.y);
    let best = null, least = Infinity;
    for (const tag of TAGS){
      const box = {p, x:tag[0] > 0 ? x + 24 : x - 96, y:tag[1] > 0 ? y - 42 : y + 8, w:72, h:38};
      let cost = tag === p.tag ? 0 : 300;
      if (tag[0]*p.t.vx > 350) cost += 200;
      if (tag[1] < 0) cost += 60;
      if (box.x < 0 || box.x + box.w > plot.W || box.y < 0 || box.y + box.h > plot.H) cost += 9000;
      for (const b of boxes) if (b.p !== p) cost += 3*overlap(box, b);
      if (cost < least){ least = cost; best = box; p.next = tag; }
    }
    p.tag = p.next;
    boxes.push(best);
  }
}

function drawPerson(p, px, py, k, fade){
  const t = p.t, x = px(p.x), y = py(p.y), held = t.m > 2;
  const v = Math.hypot(t.vx, t.vy), alpha = fade*(held ? 0.45 : 1);
  ctx.strokeStyle = ctx.fillStyle = COLORS[t.c];

  ctx.beginPath(); ctx.arc(x, y, 15, 0, 7);
  ctx.globalAlpha = 0.13*alpha; ctx.fill();
  ctx.globalAlpha = 0.45*alpha; ctx.lineWidth = focus === t.c ? 2 : 1; ctx.stroke();

  ctx.globalAlpha = alpha;
  if (v > 200 && !held){                         // where they will be in half a second
    const l = Math.max(Math.min(v*0.5*k, 60), 22)/v;
    ctx.lineWidth = 2;
    line(ctx, x, y, x + t.vx*l, y + t.vy*l);
  }
  ctx.beginPath(); ctx.arc(x, y, 6, 0, 7); ctx.fill();

  const [d, u] = p.tag, align = d < 0 ? 'right' : 'left';
  ctx.strokeStyle = FAINT; ctx.lineWidth = 1;
  ctx.beginPath(); ctx.moveTo(x + 11*d, y - 11*u); ctx.lineTo(x + 24*d, y - 24*u);
  ctx.lineTo(x + 32*d, y - 24*u); ctx.stroke();
  label(ctx, metres(Math.hypot(t.fx, t.fy)), x + 37*d, y - 24*u - 6, 16, INK, align, 600);
  label(ctx, (v/1000).toFixed(1)+' m/s', x + 37*d, y - 24*u + 11, 13, DIM, align);
  ctx.globalAlpha = 1;
}

function drawCursor(m, ox, oy, k, R, arc){
  const r = Math.hypot(m.x - ox, m.y - oy), a = Math.atan2(m.x - ox, m.y - oy);
  if (r > R || Math.abs(a) > FOV) return;
  ctx.strokeStyle = FAINT; ctx.lineWidth = 1; ctx.setLineDash([3,4]);
  arc(r); ctx.stroke();
  line(ctx, ox, oy, ox + Math.sin(a)*R, oy + Math.cos(a)*R);
  ctx.setLineDash([]);
  const left = m.x + 130 > plot.W;
  label(ctx, metres(r/k)+'  '+bearing(a), m.x + (left ? -12 : 12), m.y - 14, 14, INK, left ? 'right' : 'left');
}

function drawZones(px, py, k){
  const s = data.cfg.mirror ? -1 : 1, z = data.mod.z;
  for (let i = 0; i < 12; i += 4){
    const [x1, y1, x2, y2] = z.slice(i, i+4);
    if (x1 === x2 || y1 === y2) continue;
    ctx.beginPath();
    ctx.rect(px(s*x1), py(y1), s*(x2-x1)*k, (y2-y1)*k);
    if (data.mod.zt === 2){ ctx.fillStyle = 'rgba(130,153,173,.18)'; ctx.fill(); }
    ctx.strokeStyle = DIM; ctx.lineWidth = 1; ctx.stroke();
  }
}

/* ---- heatmap: where people have been, 25 cm cells, fades over minutes ---- */

const GW = 64, GH = 32, CELL = 250;
const heat = new Float32Array(GW*GH);
const heatCv = Object.assign(document.createElement('canvas'), {width:GW, height:GH});
const heatCtx = heatCv.getContext('2d');

function addHeat(t){
  const cx = t.fx/CELL + GW/2, cy = t.fy/CELL;
  for (let y = Math.floor(cy) - 3; y <= cy + 3; y++)
    for (let x = Math.floor(cx) - 3; x <= cx + 3; x++)
      if (x >= 0 && x < GW && y >= 0 && y < GH)
        heat[y*GW + x] += Math.exp(-((x + 0.5 - cx)**2 + (y + 0.5 - cy)**2)/1.6);
}
function drawHeat(px, py, k){
  let max = 8;
  for (const v of heat) if (v > max) max = v;
  const img = heatCtx.createImageData(GW, GH);
  for (let i = 0; i < heat.length; i++)
    img.data.set([70, 211, 154, 175*Math.sqrt(heat[i]/max)], i*4);
  heatCtx.putImageData(img, 0, 0);
  ctx.imageSmoothingQuality = 'high';
  ctx.drawImage(heatCv, px(-GW/2*CELL), py(0), GW*CELL*k, GH*CELL*k);
}

/* ---- distance over the last minute ---- */

function drawHistory(now, lost){
  const {ctx:c, W, H, mouse} = hist;
  const L = 52, T = 34, w = W - L - 22, h = H - T - 26;
  const X = t => L + w*(1 - (now - t)/HIST_MS), Y = d => T + h*(1 - Math.min(d, maxRange)/maxRange);

  c.clearRect(0, 0, W, H);
  label(c, 'Distance', 18, 17, 15, INK, 'left', 600);
  for (let d = 0; d <= maxRange; d += maxRange > 3000 ? 2000 : 1000){
    c.strokeStyle = d ? '#1b2a38' : '#2c4256'; c.lineWidth = 1;
    line(c, L, Y(d), L + w, Y(d));
    label(c, d/1000+' m', L - 9, Y(d), 13, DIM, 'right');
  }
  for (let s = 60; s >= 0; s -= 15)
    label(c, s ? s+' s' : 'now', L + w*(1 - s/60), H - 13, 13, DIM, s === 60 ? 'left' : s ? 'center' : 'right');

  c.save(); c.beginPath(); c.rect(L, T - 4, w + 2, h + 8); c.clip();
  c.lineWidth = 2; c.lineJoin = 'round';
  for (const tr of past.values()){
    const base = (focus >= 0 && focus !== tr.c ? 0.25 : 1)*(lost ? 0.45 : 1);
    c.strokeStyle = COLORS[tr.c];
    for (let i = 1; i < tr.pts.length; ){        // solid while seen, faint while held
      const held = tr.pts[i].held;
      c.globalAlpha = base*(held ? 0.35 : 1);
      c.beginPath(); c.moveTo(X(tr.pts[i-1].t), Y(tr.pts[i-1].d));
      for (; i < tr.pts.length && tr.pts[i].held === held; i++) c.lineTo(X(tr.pts[i].t), Y(tr.pts[i].d));
      c.stroke();
    }
  }
  c.restore();

  if (mouse && mouse.x >= L && mouse.x <= L + w){
    const t = now - HIST_MS*(1 - (mouse.x - L)/w), left = mouse.x + 70 > W;
    c.strokeStyle = FAINT; c.lineWidth = 1;
    line(c, mouse.x, T, mouse.x, T + h);
    label(c, Math.round((now - t)/1000)+' s ago', Math.min(Math.max(mouse.x, 120), W - 50), 17, 13, DIM, 'center');
    const hits = [];
    for (const tr of past.values()){
      const q = tr.pts.find(q => Math.abs(q.t - t) < 120);
      if (q) hits.push({c:tr.c, d:q.d, y:Y(q.d)});
    }
    hits.sort((a, b) => a.y - b.y);
    let y = Math.min(T + 4, H - 26 - 17*hits.length);
    for (const q of hits){                       // values stack instead of overlapping
      y = Math.max(y, q.y - 9);
      c.fillStyle = COLORS[q.c];
      c.beginPath(); c.arc(mouse.x, q.y, 4, 0, 7); c.fill();
      c.beginPath(); c.arc(mouse.x + (left ? -14 : 14), y, 3, 0, 7); c.fill();
      label(c, metres(q.d), mouse.x + (left ? -22 : 22), y, 14, INK, left ? 'right' : 'left', 600);
      y += 17;
    }
  }
}

/* ---- people list, one fixed row per colour ---- */

const rows = COLORS.map((c, i) => {
  const li = document.createElement('li');
  li.style.setProperty('--c', c);
  li.innerHTML = '<svg viewBox="-15 -15 30 30" aria-hidden="true"><circle r="13"/><path fill="currentColor"/></svg>'+
    '<span class="dist"></span><span class="pair"><span></span><span></span></span><span class="pair"><span></span><span></span></span>';
  li.onpointerenter = () => { if (!li.classList.contains('none')){ focus = i; focusFrom = 'list'; list(); } };
  li.onpointerleave = () => { focus = -1; focusFrom = ''; list(); };
  $('people').append(li);
  const [speed, angle, time, state] = li.querySelectorAll('.pair span');
  return {li, icon:li.querySelector('path'), dist:li.querySelector('.dist'), speed, angle, time, state};
});

function list(){
  const bySlot = [];
  for (const p of people.values()) bySlot[p.t.c] = p;
  rows.forEach((r, i) => {
    const p = bySlot[i];
    if (!p){
      r.li.className = 'none';
      r.icon.setAttribute('d', 'M-2 0a2 2 0 1 0 4 0a2 2 0 1 0-4 0');
      r.icon.removeAttribute('transform');
      r.dist.textContent = '\u2013';
      for (const k of ['speed','angle','time','state']) r[k].textContent = '';
      return;
    }
    const t = p.t, v = Math.hypot(t.vx, t.vy), held = t.m > 2, moving = v > 200;
    const s = Math.floor((performance.now() - p.since)/1000);
    r.li.className = (held ? 'held ' : '')+(focus === i ? 'focus' : '');
    r.icon.setAttribute('d', moving ? 'M8 0-5 6-2 0-5-6z' : 'M-4 0a4 4 0 1 0 8 0a4 4 0 1 0-8 0');
    r.icon.setAttribute('transform', 'rotate('+(moving ? Math.round(Math.atan2(t.vy, t.vx)/DEG) : 0)+')');
    r.dist.textContent = metres(Math.hypot(t.fx, t.fy));
    r.speed.textContent = (v/1000).toFixed(1)+' m/s';
    r.angle.textContent = bearing(Math.atan2(t.fx, t.fy));
    r.time.textContent = Math.floor(s/60)+':'+String(s % 60).padStart(2, '0');
    r.state.textContent = held ? 'lost' : 'in view';
  });
  $('count').textContent = people.size;
}

/* ---- aim: the middle bearing of everyone seen past 1.5 m ---- */

const bearings = [];
function showAim(){
  const s = [...bearings].sort((a,b) => a-b), a = s.length < 15 ? null : s[s.length >> 1]/DEG;
  $('aimm').setAttribute('visibility', a === null ? 'hidden' : 'visible');
  if (a === null){ $('aimv').textContent = '\u2013'; return; }
  const deg = Math.round(Math.abs(a)), ok = deg < 3;
  $('aimm').setAttribute('transform', 'translate('+(56 + Math.max(-30, Math.min(30, a))*55/30).toFixed(1)+')');
  $('aimm').setAttribute('fill', ok ? OK : COLORS[0]);
  $('aimv').textContent = ok ? 'Centred' : deg+'\u00b0 '+(a < 0 ? 'left' : 'right');
}

/* ---- data in ---- */

function receive(d){
  if (data && data.cfg.mirror !== d.cfg.mirror){
    bearings.length = 0; heat.fill(0);
  }
  data = d;
  const now = lastMsg = performance.now();
  if (d.n !== lastFrame){                        // skip repeats of the same radar frame
    lastFrame = d.n;
    if (d.age > LOST_MS) people.clear(); else frame(d, now);
  }
  sync(d);
  list();
}

function frame(d, now){
  const seen = new Set();
  for (let i = 0; i < heat.length; i++) heat[i] *= 0.9995;
  for (const t of d.t){
    seen.add(t.id);
    const r = Math.hypot(t.fx, t.fy);
    let p = people.get(t.id);
    if (!p) people.set(t.id, p = {x:t.fx, y:t.fy, trail:[], since:now});
    if (!past.has(t.id)) past.set(t.id, {c:t.c, pts:[]});
    p.t = t;
    p.trail.push(t.m ? {x:t.fx, y:t.fy} : {x:t.fx, y:t.fy, rx:t.x, ry:t.y});
    if (p.trail.length > TRAIL) p.trail.shift();
    past.get(t.id).pts.push({t:now, d:r, held:t.m > 2});
    if (t.m) continue;
    addHeat(t);
    if (r > 1500){
      bearings.push(Math.atan2(t.fx, t.fy));
      if (bearings.length > 1200) bearings.shift();
    }
  }
  for (const id of people.keys()) if (!seen.has(id)) people.delete(id);
  for (const [id, tr] of past){
    while (tr.pts.length && now - tr.pts[0].t > HIST_MS + 500) tr.pts.shift();
    if (!tr.pts.length) past.delete(id);
  }
  const n = people.size, text = n === 1 ? '1 person' : n+' people';
  if (plot.cv.getAttribute('aria-label') !== text) plot.cv.setAttribute('aria-label', text);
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

function showSlider(id){
  const el = $(id);
  $(id+'v').textContent = SLIDERS[id].text(+el.value);
  el.style.setProperty('--v', 100*(el.value - el.min)/(el.max - el.min)+'%');
}

function sync(d){
  for (const id in SLIDERS) if (free(id)){ $(id).value = SLIDERS[id].toPage(d.cfg[id]); showSlider(id); }
  if (free('mirror')) $('mirror').checked = !!d.cfg.mirror;
  if (free('mode')) for (const r of document.getElementsByName('mode'))
    r.checked = d.mod.mode === (r.value === 'single' ? 1 : 2);
  $('zones').hidden = d.mod.zt <= 0;
  showAim();

  $('fps').textContent = Math.round(d.fps)+' fps';
  $('wifi').hidden = !d.rssi;
  $('wifi').lastElementChild.textContent = d.rssi+' dBm';
  const bars = d.rssi > -56 ? 4 : d.rssi > -66 ? 3 : d.rssi > -76 ? 2 : 1;
  document.querySelectorAll('.bars i').forEach((b, i) => b.classList.toggle('on', i < bars));
  const m = Math.floor(d.up/60), h = Math.floor(m/60), days = Math.floor(h/24);
  $('up').textContent = 'Up '+(days ? days+' d '+h%24+' h' : h ? h+' h '+m%60+' min' : m+' min');
}

for (const id in SLIDERS) $(id).oninput = () => {
  hold(id); showSlider(id);
  send(id+'='+SLIDERS[id].toBoard(+$(id).value));
};
$('mirror').onchange = e => { hold('mirror'); send('mirror='+(e.target.checked ? 1 : 0)); };
for (const r of document.getElementsByName('mode'))
  r.onchange = () => { hold('mode'); send('mode='+r.value); };
for (const r of document.getElementsByName('range')){
  r.checked = +r.value === maxRange;
  r.onchange = () => { maxRange = localStorage.range = +r.value; };
}
for (const b of document.querySelectorAll('[data-layer]')){
  const k = b.dataset.layer;
  const show = () => {
    b.setAttribute('aria-pressed', layers[k]);
    if (k === 'graph') hist.cv.parentNode.hidden = !layers.graph;
  };
  b.onclick = () => { layers[k] = !layers[k]; localStorage[k] = layers[k] ? 1 : 0; show(); };
  show();
}
$('zoneoff').onclick = () => send('mod=zoneoff');

function confirmed(id, action){      // needs a second press
  const b = $(id), text = b.textContent;
  let timer = 0;
  const disarm = () => { clearTimeout(timer); timer = 0; b.textContent = text; b.classList.remove('sure'); };
  b.onclick = () => {
    if (timer){ disarm(); action(); return; }
    b.textContent = 'Press again'; b.classList.add('sure');
    timer = setTimeout(disarm, 3000);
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

list();
connect();
poll();
requestAnimationFrame(draw);
</script>
</body>
</html>)HTMLPAGE";
