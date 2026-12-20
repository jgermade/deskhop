/* =============================================================================
 *  Layout model
 *  Everything is in physical centimetres on the desk, x to the right, y down.
 * ===========================================================================*/
const STORE_KEY = 'deskhop-layout-draft-v1'; /* last layout seen, kept between visits */
const EPS = 0.6;   /* cm: edges closer than this count as touching */
const SNAP = 4;    /* cm: snap distance while dragging */
const COMPUTERS = ['A', 'B'];

/* The layout lives in the firmware's config in flash, which has a fixed size (layout.h) */
const LIMITS = { perComputer: 4, displays: 8, profiles: 4 };

/* Same numbers as enum os_type_e in the firmware. 'res' is what each display's size is called
   in that OS's own layout, which is what the absolute pointer space is spread over. 'abs'
   is how that OS treats an absolute pointer with several displays (from the README). */
const OS = {
  2: { name: 'macOS', res: 'Use as', unit: 'pt', main: 'menu bar',
       where: 'System Settings › Displays › “Use as”. In points: with HiDPI it is not the panel’s pixels.',
       arrange: 'System Settings › Displays › Arrange',
       abs: 'An absolute pointer only reaches the main display; the others need the DeskHop’s workaround.' },
  3: { name: 'Windows', res: 'Resolution', unit: 'px', main: 'main display',
       where: 'Settings › System › Display › Display resolution.',
       arrange: 'Settings › System › Display: drag the numbered screens',
       abs: 'An absolute pointer only reaches the main display; the others need the DeskHop’s workaround.' },
  1: { name: 'Linux', res: 'Logical size', unit: 'px', main: 'primary display',
       where: 'The resolution divided by the scale: 3840×2160 at 200 % is 1920×1080.',
       arrange: 'Your desktop’s display settings, or xrandr',
       abs: 'An absolute pointer spans every display.' },
  4: { name: 'Android', res: 'Resolution', unit: 'px', main: 'main display', single: true,
       where: 'As the device reports it.', arrange: '', abs: 'One display only.' },
  255: { name: 'Other', res: 'Resolution', unit: 'px', main: 'main display',
       where: 'As the computer’s display settings show it.', arrange: 'The computer’s display settings', abs: '' },
};
const osOf = c => OS[L.computers[c].os] || OS[255];

/* Profile shortcuts: Left Ctrl + Right Shift + 1..4 are free among the DeskHop's hotkeys */
const HOTKEYS = [1, 2, 3, 4];
const hotkeyName = n => n ? `Left Ctrl + Right Shift + ${n}` : 'None';
const freeHotkey = () => HOTKEYS.find(n => !L.profiles.some(p => p.hotkey === n)) || 0;

/* "Use as" resolution in macOS points (System Settings › Displays), kept per profile: each Mac
   keeps its own scaling for a display, and macOS can change it when the set of connected
   displays changes (e.g. the Samsung goes from 2048×1152 to 1920×1080 when the DELL joins).
   When a profile lacks one, use the same display's value from another profile where the
   same computer owns it, then from any profile. */
const resOf = (m, p) => { const r = p.res && p.res[m.id]; return r && r[0] > 0 && r[1] > 0 ? r : null; };
const ptsOf = (m, p) =>
  resOf(m, p) ||
  L.profiles.filter(q => ownerOf(m.id, q) === ownerOf(m.id, p)).map(q => resOf(m, q)).find(Boolean) ||
  L.profiles.map(q => resOf(m, q)).find(Boolean) || [1920, 1080];

/* Physical size on the desk in cm, from the diagonal in inches */
function dims(m) {
  const ar = m.ar || 16 / 9;
  const k = 2.54 * m.diag / Math.hypot(ar, 1);
  return { w: ar * k, h: k };
}
const rect = m => ({ x: m.x, y: m.y, ...dims(m) });

function exampleLayout() {
  const mon = (id, name, diag, ar) => ({ id, name, diag, ar, x: 0, y: 0 });
  const dell = mon('m1', 'DELL P2421D', 23.8, 16 / 9);
  const low = mon('m2', 'Arzopa 14"', 14, 3 / 2);
  const sam = mon('m3', 'Samsung 28" 4K', 28, 16 / 9);
  const mbp = mon('m4', 'MacBook Pro 14"', 14.2, 1512 / 982);
  const D = dims(dell), W = dims(low), S = dims(sam), M = dims(mbp);

  /* Guesses, to be dragged into place: the Arzopa centred under the DELL, the Samsung and
     the MacBook to the right of the DELL with their bottoms level with it. */
  low.x = (D.w - W.w) / 2;  low.y = D.h;
  sam.x = D.w;              sam.y = D.h - S.h;
  mbp.x = sam.x + S.w;      mbp.y = D.h - M.h;

  return {
    computers: { A: { name: 'Mac 2', os: 2 }, B: { name: 'Mac 1', os: 2 } },
    monitors: [dell, low, sam, mbp],
    profiles: [
      { name: 'Normal', hotkey: 1, owner: { m1: 'A', m2: 'A', m3: 'B', m4: 'B' }, main: {},
        res: { m1: [1920, 1080], m2: [1440, 960], m3: [1920, 1080], m4: [1512, 982] } },
      /* The DELL and the Samsung are set to 1920×1080 (HiDPI) on both Macs. The Arzopa
         alone on Mac 2 is not confirmed yet, so it borrows its value from "Normal". */
      { name: 'HDMI switch', hotkey: 2, owner: { m1: 'B', m2: 'A', m3: 'B', m4: 'B' }, main: {},
        res: { m1: [1920, 1080], m3: [1920, 1080], m4: [1512, 982] } },
    ],
    active: 0,
  };
}

/* The legacy settings, per output: how many screens, the side it is on relative to the other
   computer (pos: 1 left, 2 right) and its OS. Defaults as in src/defaults.c and user_config.h;
   settings.js replaces them with the device's values. Same conversion as layout_from_legacy(). */
const DEFAULT_LEGACY = { A: { screen_count: 1, pos: 2, os: 2 }, B: { screen_count: 1, pos: 1, os: 1 } };

/* Turn today's settings into a layout: each output's main screen next to the border, its
   extra screens further out on its own side, as do_screen_switch() treats them. Sizes and
   resolutions are unknown, so they start at 24" 16:9 and the resolution is left to fill in. */
function fromLegacy(cfg) {
  const d = dims({ diag: 24, ar: 16 / 9 });
  const monitors = [], owner = {};
  for (const c of COMPUTERS) {
    const dir = cfg[c].pos === 2 ? 1 : -1;
    for (let i = 0; i < cfg[c].screen_count; i++) {
      const id = `${c.toLowerCase()}${i + 1}`;
      monitors.push({ id, name: `${c}${i + 1}`, diag: 24, ar: 16 / 9, x: dir > 0 ? i * d.w : -(i + 1) * d.w, y: 0 });
      owner[id] = c;
    }
  }
  return {
    computers: { A: { name: 'Computer A', os: cfg.A.os }, B: { name: 'Computer B', os: cfg.B.os } },
    monitors,
    profiles: [{ name: 'Default', hotkey: 1, owner, main: {}, res: {} }],
    active: 0,
  };
}

function loadLayout() {
  try {
    const s = JSON.parse(localStorage.getItem(STORE_KEY));
    return s && Array.isArray(s.monitors) && Array.isArray(s.profiles) && s.profiles.length ? s : null;
  } catch { return null; }
}
function saveLayout() {
  try { localStorage.setItem(STORE_KEY, JSON.stringify(L)); } catch { /* private mode etc. */ }
}

let L = loadLayout() || fromLegacy(DEFAULT_LEGACY);
const ui = { selected: null, mode: 'edit', drag: null, view: null, cursor: null, cursorMon: null };
let legacy = JSON.parse(JSON.stringify(DEFAULT_LEGACY));

const profile = () => L.profiles[L.active];
const ownerOf = (id, p = profile()) => p.owner[id] || 'A';
const cname = c => L.computers[c].name || `Output ${c}`;
const byId = id => L.monitors.find(m => m.id === id);
const esc = s => String(s).replace(/[&<>"']/g, ch => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[ch]));
const fmt = n => (Math.round(n * 10) / 10).toString();

/* Shared edges between displays. axis 'h' = cross by moving left/right, 'v' = up/down.
   'from' is the display on the left / on top. */
function sharedEdges(monitors) {
  const out = [];
  for (let i = 0; i < monitors.length; i++)
    for (let j = i + 1; j < monitors.length; j++)
      for (const [pm, qm] of [[monitors[i], monitors[j]], [monitors[j], monitors[i]]]) {
        const p = rect(pm), q = rect(qm);
        if (Math.abs(p.x + p.w - q.x) < EPS) {
          const y1 = Math.max(p.y, q.y), y2 = Math.min(p.y + p.h, q.y + q.h);
          if (y2 - y1 > EPS) out.push({ from: pm, to: qm, axis: 'h', x1: q.x, x2: q.x, y1, y2, len: y2 - y1 });
        }
        if (Math.abs(p.y + p.h - q.y) < EPS) {
          const x1 = Math.max(p.x, q.x), x2 = Math.min(p.x + p.w, q.x + q.w);
          if (x2 - x1 > EPS) out.push({ from: pm, to: qm, axis: 'v', x1, x2, y1: q.y, y2: q.y, len: x2 - x1 });
        }
      }
  return out;
}

function overlaps(a, b) {
  const p = rect(a), q = rect(b);
  return Math.min(p.x + p.w, q.x + q.w) - Math.max(p.x, q.x) > EPS &&
         Math.min(p.y + p.h, q.y + q.h) - Math.max(p.y, q.y) > EPS;
}

function analyze(p = profile()) {
  const edges = sharedEdges(L.monitors);
  const cross = edges.filter(e => ownerOf(e.from.id, p) !== ownerOf(e.to.id, p));
  const local = edges.filter(e => ownerOf(e.from.id, p) === ownerOf(e.to.id, p));
  const warnings = [];
  const main = {};

  for (let i = 0; i < L.monitors.length; i++)
    for (let j = i + 1; j < L.monitors.length; j++)
      if (overlaps(L.monitors[i], L.monitors[j]))
        warnings.push(`${L.monitors[i].name} and ${L.monitors[j].name} overlap.`);

  for (const c of COMPUTERS) {
    const mine = L.monitors.filter(m => ownerOf(m.id, p) === c);
    if (!mine.length) { warnings.push(`${cname(c)} has no displays in this profile.`); continue; }
    if (mine.length > LIMITS.perComputer)
      warnings.push(`${cname(c)} has ${mine.length} displays in this profile; the DeskHop keeps up to ${LIMITS.perComputer} per computer.`);
    if (osOf(c).single && mine.length > 1)
      warnings.push(`${cname(c)} runs ${osOf(c).name}, which the DeskHop treats as a single display.`);

    for (const m of mine)
      if (!resOf(m, p))
        warnings.push(`${m.name}: “${osOf(c).res}” on ${cname(c)} not set in this profile, using ${ptsOf(m, p).join('×')}.`);

    /* Are this computer's displays one connected block? The OS joins them anyway. */
    const seen = new Set([mine[0].id]), queue = [mine[0]];
    while (queue.length) {
      const m = queue.shift();
      for (const e of local) {
        const other = e.from === m ? e.to : e.to === m ? e.from : null;
        if (other && ownerOf(other.id, p) === c && !seen.has(other.id)) { seen.add(other.id); queue.push(other); }
      }
    }
    if (seen.size !== mine.length)
      warnings.push(`${cname(c)}'s displays don't touch each other. ${osOf(c).name} joins them anyway, so the cursor won't follow the desk.`);

    /* Main display: the one chosen, else the one with the longest edge to the other computer. */
    const chosen = p.main[c];
    if (chosen && mine.some(m => m.id === chosen)) main[c] = chosen;
    else {
      let best = mine[0].id, bestLen = -1;
      for (const e of cross) for (const m of [e.from, e.to])
        if (ownerOf(m.id, p) === c && e.len > bestLen) { best = m.id; bestLen = e.len; }
      main[c] = best;
    }
  }

  if (!cross.length && L.monitors.length)
    warnings.push('No edge touches both computers: the mouse cannot cross, only the keyboard shortcut switches.');

  return { cross, local, warnings, main };
}

/* Arrangement in macOS points for one computer, derived from the desk: start at the main
   display and walk the edges it shares with this computer's other displays, turning the
   physical offset along each edge into points with the scale of the display already placed. */
function pointsLayout(c, p, A) {
  const mine = L.monitors.filter(m => ownerOf(m.id, p) === c);
  const pos = {};
  if (!mine.length) return pos;
  const start = byId(A.main[c]) || mine[0];
  const [sw, sh] = ptsOf(start, p);
  pos[start.id] = { x: 0, y: 0, w: sw, h: sh };

  const queue = [start];
  while (queue.length) {
    const pm = queue.shift(), P = pos[pm.id], pr = rect(pm), perCm = P.w / pr.w;
    for (const e of A.local) {
      const qm = e.from === pm ? e.to : e.to === pm ? e.from : null;
      if (!qm || pos[qm.id] || ownerOf(qm.id, p) !== c) continue;
      const qr = rect(qm), [w, h] = ptsOf(qm, p), Q = { w, h };
      if (e.axis === 'h') {
        Q.x = qm === e.to ? P.x + P.w : P.x - w;
        const cy = P.y + P.h / 2 + ((qr.y + qr.h / 2) - (pr.y + pr.h / 2)) * perCm;
        Q.y = Math.round(Math.min(Math.max(cy - h / 2, P.y - h + 1), P.y + P.h - 1));
      } else {
        Q.y = qm === e.to ? P.y + P.h : P.y - h;
        const cx = P.x + P.w / 2 + ((qr.x + qr.w / 2) - (pr.x + pr.w / 2)) * perCm;
        Q.x = Math.round(Math.min(Math.max(cx - w / 2, P.x - w + 1), P.x + P.w - 1));
      }
      pos[qm.id] = Q;
      queue.push(qm);
    }
  }

  /* Displays that touch nothing: macOS would still put them next to the others */
  let right = Math.max(...Object.values(pos).map(q => q.x + q.w));
  for (const m of mine)
    if (!pos[m.id]) { const [w, h] = ptsOf(m, p); pos[m.id] = { x: right, y: 0, w, h }; right += w; }
  return pos;
}

/* The 0..32767 absolute space a mouse uses covers the bounding box of the computer's displays */
function absMapper(pos) {
  const qs = Object.values(pos);
  const x0 = Math.min(...qs.map(q => q.x)), y0 = Math.min(...qs.map(q => q.y));
  const w = Math.max(...qs.map(q => q.x + q.w)) - x0, h = Math.max(...qs.map(q => q.y + q.h)) - y0;
  return (x, y) => [Math.round((x - x0) / w * 32767), Math.round((y - y0) / h * 32767)];
}

/* What the firmware would keep per computer: each display in points and in absolute units */
function firmwarePreview(p = profile()) {
  const A = analyze(p), out = {};
  for (const c of COMPUTERS) {
    const pos = pointsLayout(c, p, A), ids = Object.keys(pos);
    if (!ids.length) { out[c] = []; continue; }
    const abs = absMapper(pos);
    out[c] = ids.map(id => {
      const q = pos[id], [x1, y1] = abs(q.x, q.y), [x2, y2] = abs(q.x + q.w, q.y + q.h);
      return { name: byId(id).name, pts: `${q.w}×${q.h} @ ${q.x},${q.y}`, x1, y1, x2, y2 };
    });
  }
  return out;
}

/* Where the cursor lands, in points and absolute units, at physical point pt on display m */
function landing(m, pt) {
  const p = profile(), c = ownerOf(m.id), pos = pointsLayout(c, p, analyze(p)), q = pos[m.id], r = rect(m);
  const x = Math.round(q.x + (pt.x - r.x) / r.w * q.w), y = Math.round(q.y + (pt.y - r.y) / r.h * q.h);
  return { x, y, abs: absMapper(pos)(x, y) };
}

/* =============================================================================
 *  Rendering
 * ===========================================================================*/
const desk = $('#desk');

function computeView() {
  const rs = L.monitors.map(rect);
  if (!rs.length) return { x: -60, y: -40, w: 200, h: 120 };
  const pad = 22;
  const x1 = Math.min(...rs.map(r => r.x)) - pad, y1 = Math.min(...rs.map(r => r.y)) - pad;
  const x2 = Math.max(...rs.map(r => r.x + r.w)) + pad, y2 = Math.max(...rs.map(r => r.y + r.h)) + pad;
  return { x: x1, y: y1, w: x2 - x1, h: y2 - y1 };
}

function renderTabs() {
  $('#tabs').innerHTML = L.profiles.map((p, i) =>
    `<button data-profile="${i}" aria-selected="${i === L.active}" title="Double-click to rename">${esc(p.name)}</button>`).join('');
}

function renderDesk() {
  if (!ui.drag || !ui.view) ui.view = computeView();
  const v = ui.view, p = profile(), A = analyze(p);
  desk.attr('viewBox', `${v.x} ${v.y} ${v.w} ${v.h}`);
  desk.setAttribute('class', ui.mode);

  let s = `<defs><pattern id="grid" width="10" height="10" patternUnits="userSpaceOnUse">
      <path d="M10 0H0V10" fill="none" stroke="#e8ebf0" stroke-width=".3"/></pattern></defs>
    <rect x="${v.x - 1000}" y="${v.y - 1000}" width="${v.w + 2000}" height="${v.h + 2000}" fill="url(#grid)" data-bg/>`;

  const activeOwner = ui.mode !== 'edit' && ui.cursorMon ? ownerOf(ui.cursorMon) : null;
  for (const m of L.monitors) {
    const r = rect(m), o = ownerOf(m.id), isMain = A.main[o] === m.id;
    const cls = ['mon', `own-${o}`, ui.selected === m.id && ui.mode === 'edit' ? 'sel' : '',
                 activeOwner && activeOwner !== o ? 'dim' : ''].join(' ');
    const cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    s += `<g class="${cls}" data-id="${m.id}">
      <rect class="body" x="${r.x + .4}" y="${r.y + .4}" width="${r.w - .8}" height="${r.h - .8}" rx="1"/>
      ${isMain ? `<rect class="menubar" x="${r.x + .4}" y="${r.y + .4}" width="${r.w - .8}" height="1.6" rx=".6"/>` : ''}
      <text class="name" x="${cx}" y="${cy - 2.6}">${esc(m.name)}</text>
      <text class="sub" x="${cx}" y="${cy + 2}">${esc(cname(o))}${isMain ? ' · main display' : ''}</text>
      <text class="sub" x="${cx}" y="${cy + 5.6}" style="fill:var(--muted)">${fmt(m.diag)}" · ${resOf(m, p) ? resOf(m, p).join('×') + ' ' + osOf(o).unit : osOf(o).res + ' ?'}</text>
    </g>`;
  }
  for (const e of A.local)
    s += `<line class="edge local" x1="${e.x1}" y1="${e.y1}" x2="${e.x2}" y2="${e.y2}"/>`;
  for (const e of A.cross) {
    const mx = (e.x1 + e.x2) / 2, my = (e.y1 + e.y2) / 2;
    s += `<line class="edge cross" x1="${e.x1}" y1="${e.y1}" x2="${e.x2}" y2="${e.y2}"/>
      <g class="xmark"><circle cx="${mx}" cy="${my}" r="3.4"/><text x="${mx}" y="${my}">${e.axis === 'h' ? '↔' : '↕'}</text></g>`;
  }
  if (ui.mode !== 'edit' && ui.cursor) {
    const { x, y } = ui.cursor;
    s += `<path class="cursor" d="M${x} ${y} l0 6 l1.5 -1.5 l1.4 3 l1.2 -.55 l-1.4 -2.95 l2.2 0 z"/>`;
  }
  desk.innerHTML = s;

  $('#modeHint').textContent = {
    edit: 'Drag displays to match your desk; edges snap together. Double-click a display to give it to the other computer in this profile.',
    test: 'Move your mouse over the desk: the cursor only crosses where displays touch, like it would with the DeskHop.',
    live: liveHint(),
  }[ui.mode];
}

function osPreview(c, p, A) {
  const pos = pointsLayout(c, p, A), ids = Object.keys(pos);
  if (!ids.length) return `<div class="mac"><strong>${esc(cname(c))}</strong><p>No displays in this profile.</p></div>`;
  const qs = Object.values(pos);
  const x0 = Math.min(...qs.map(q => q.x)), y0 = Math.min(...qs.map(q => q.y));
  const x1 = Math.max(...qs.map(q => q.x + q.w)), y1 = Math.max(...qs.map(q => q.y + q.h));
  const pad = (x1 - x0) * .03, font = Math.min((x1 - x0) * .09, (y1 - y0) * .12);
  const body = ids.map(id => {
    const q = pos[id], m = byId(id), res = resOf(m, p);
    return `<rect x="${q.x}" y="${q.y}" width="${q.w}" height="${q.h}" rx="${font * .3}"
          fill="#fff" stroke="var(--${c})" stroke-width="${font * .12}"/>
      ${A.main[c] === id ? `<rect x="${q.x}" y="${q.y}" width="${q.w}" height="${font * .45}" fill="var(--ink)" opacity=".6"/>` : ''}
      <text x="${q.x + q.w / 2}" y="${q.y + q.h / 2 - font * .55}" font-size="${font}" text-anchor="middle" dominant-baseline="middle">${esc(m.name)}</text>
      <text x="${q.x + q.w / 2}" y="${q.y + q.h / 2 + font * .65}" font-size="${font * .75}" fill="${res ? 'var(--muted)' : 'var(--warn)'}"
            text-anchor="middle" dominant-baseline="middle">${ptsOf(m, p).join('×')}${res ? '' : ' ?'}</text>`;
  }).join('');
  const main = byId(A.main[c]);
  const os = osOf(c);
  return `<div class="mac"><strong><span class="chip ${c}"></span> ${esc(cname(c))} · ${os.name}</strong>
    <svg viewBox="${x0 - pad} ${y0 - pad} ${x1 - x0 + 2 * pad} ${y1 - y0 + 2 * pad}">${body}</svg>
    <p>${os.arrange ? `${esc(os.arrange)}: place them like this (to scale in ${os.unit}). ` : ''}${ids.length > 1 ? `${os.main[0].toUpperCase() + os.main.slice(1)} on <b>${esc(main ? main.name : '?')}</b>.` : ''}</p></div>`;
}

function renderSide() {
  const p = profile(), A = analyze(p), m = byId(ui.selected);
  let s = `<div class="card"><h2>Computers</h2>
    ${COMPUTERS.map(c => `<div class="row"><span class="chip ${c}"></span>
      <label style="min-width:62px">Output ${c}</label>
      <input type="text" data-comp="${c}" maxlength="15" value="${esc(L.computers[c].name)}">
      <select data-os="${c}">${Object.entries(OS).map(([v, o]) => `<option value="${v}"${Number(v) === L.computers[c].os ? ' selected' : ''}>${o.name}</option>`).join('')}</select></div>
      ${osOf(c).abs ? `<p class="hint" style="margin:2px 0 0 18px;font-size:12px">${esc(osOf(c).abs)}</p>` : ''}`).join('')}
  </div>`;

  if (m) {
    const o = ownerOf(m.id);
    s += `<div class="card"><h2>Display</h2>
      <div class="row"><label>Name</label><input type="text" data-field="name" maxlength="15" value="${esc(m.name)}"></div>
      <div class="row"><label>Size</label><input type="number" data-field="diag" min="10" max="60" step="0.1" value="${fmt(m.diag)}" style="width:76px"> inches</div>
      <div class="row"><label>${esc(osOf(o).res)}</label>
        <input type="number" data-res="0" min="0" value="${resOf(m, p) ? resOf(m, p)[0] : ''}" placeholder="${ptsOf(m, p)[0]}" style="width:76px"> ×
        <input type="number" data-res="1" min="0" value="${resOf(m, p) ? resOf(m, p)[1] : ''}" placeholder="${ptsOf(m, p)[1]}" style="width:76px"> ${osOf(o).unit}</div>
      <p class="hint" style="margin-top:6px">On ${esc(cname(o))}, with the displays of “${esc(p.name)}” connected. ${esc(osOf(o).where)}
        If you change the scaling on that computer, update it here and save again.</p>
      <div class="row"><label>In “${esc(p.name)}”</label><div class="seg">
        ${COMPUTERS.map(c => `<button class="own-${c}" data-owner="${c}" aria-pressed="${o === c}">${esc(cname(c))}</button>`).join('')}</div></div>
      <div class="row"><label>${esc(osOf(o).main[0].toUpperCase() + osOf(o).main.slice(1))}</label>
        <label style="min-width:0;color:inherit"><input type="checkbox" data-main ${A.main[o] === m.id ? 'checked' : ''}>
        on this display of ${esc(cname(o))}</label></div>
      <div class="row" style="margin-top:12px"><button class="danger" id="delMon">Remove display</button></div>
    </div>`;
  } else {
    s += `<div class="card"><h2>Display</h2><p class="hint">Click a display to set its size in inches, its resolution as the computer lays it out, and which computer it belongs to in each profile.</p></div>`;
  }

  s += `<div class="card"><h2>Profile</h2>
    <div class="row"><label>Name</label><input type="text" id="profileName" maxlength="15" value="${esc(p.name)}"></div>
    <div class="row"><label>Shortcut</label><select id="profileHotkey">
      ${[0, ...HOTKEYS].map(n => `<option value="${n}"${(p.hotkey || 0) === n ? ' selected' : ''}>${hotkeyName(n)}</option>`).join('')}</select></div>
    ${p.hotkey && L.profiles.some(q => q !== p && q.hotkey === p.hotkey) ? `<div class="warn">Another profile uses the same shortcut.</div>` : ''}
    <p class="hint" style="margin-top:8px">Press it when you change what is connected where (an HDMI or KVM switch, an input on the display), so the DeskHop knows. Try it here too.</p>
    ${L.profiles.length > 1 ? '<div class="row" style="margin-top:8px"><button class="danger" id="delProfile">Delete profile</button></div>' : ''}
  </div>`;

  s += `<div class="card"><h2>Crossings between computers</h2>
    ${A.cross.length ? `<ul class="list">${A.cross.map(e => `<li>
        <span><span class="chip ${ownerOf(e.from.id)}"></span> ${esc(e.from.name)} ${e.axis === 'h' ? '↔' : '↕'}
        <span class="chip ${ownerOf(e.to.id)}"></span> ${esc(e.to.name)}</span>
        <span class="axis">${e.axis === 'h' ? 'left / right' : 'up / down'} · ${fmt(e.len)} cm</span></li>`).join('')}</ul>`
      : '<p class="hint">None yet.</p>'}
    ${A.warnings.map(w => `<div class="warn">${esc(w)}</div>`).join('')}
  </div>`;

  s += `<div class="card"><h2>Arrange on each computer</h2>${COMPUTERS.map(c => osPreview(c, p, A)).join('')}</div>`;

  const fw = firmwarePreview(p);
  s += `<div class="card"><details><summary>Where the cursor lands on each computer</summary>
    ${COMPUTERS.map(c => `<p style="margin:10px 0 4px"><span class="chip ${c}"></span> ${esc(cname(c))}</p>
      <table><tr><th>Display</th><th>Layout</th><th>x1</th><th>y1</th><th>x2</th><th>y2</th></tr>
      ${fw[c].map(r => `<tr><td>${esc(r.name)}</td><td>${r.pts}</td><td>${r.x1}</td><td>${r.y1}</td><td>${r.x2}</td><td>${r.y2}</td></tr>`).join('')}
      </table>`).join('')}
    <p class="hint" style="margin-top:8px">Each display in its computer's own layout and in that computer's absolute 0–32767 space:
      the firmware works this out from the layout.</p>
  </details></div>`;

  $('#side').innerHTML = s;
}

/* Can display m go to computer c in profile p without passing the per-computer limit? */
function roomFor(m, c, p = profile()) {
  if (ownerOf(m.id, p) === c) return true;
  if (L.monitors.filter(x => ownerOf(x.id, p) === c).length < LIMITS.perComputer) return true;
  $logs.error(`${cname(c)} already has ${LIMITS.perComputer} displays in “${p.name}”, the most the DeskHop keeps.`);
  return false;
}

function renderLimits() {
  $('#limits').textContent = `${L.monitors.length}/${LIMITS.displays} displays · ${L.profiles.length}/${LIMITS.profiles} profiles`;
  $('#addMon').disabled = L.monitors.length >= LIMITS.displays;
  $('#dupProfile').disabled = L.profiles.length >= LIMITS.profiles;
}

function renderAll() {
  renderLimits();
  renderTabs();
  renderDesk();
  renderSide();
  saveLayout();
  $$('[data-cname]').forEach(el => el.textContent = cname(el.dataset.cname));
}

/* =============================================================================
 *  Interaction
 * ===========================================================================*/
function svgPoint(event) {
  const pt = desk.createSVGPoint();
  pt.x = event.clientX; pt.y = event.clientY;
  return pt.matrixTransform(desk.getScreenCTM().inverse());
}

function snap(m, x, y) {
  const d = dims(m);
  let bx = Math.round(x * 2) / 2, by = Math.round(y * 2) / 2, dx = SNAP, dy = SNAP;
  for (const o of L.monitors) {
    if (o === m) continue;
    const q = rect(o);
    for (const cx of [q.x, q.x + q.w, q.x - d.w, q.x + q.w - d.w, q.x + (q.w - d.w) / 2]) {
      const dist = Math.abs(x - cx);
      if (dist < dx) { dx = dist; bx = cx; }
    }
    for (const cy of [q.y, q.y + q.h, q.y - d.h, q.y + q.h - d.h, q.y + (q.h - d.h) / 2]) {
      const dist = Math.abs(y - cy);
      if (dist < dy) { dy = dist; by = cy; }
    }
  }
  return { x: bx, y: by };
}

const contains = (r, pt) => pt.x >= r.x && pt.x <= r.x + r.w && pt.y >= r.y && pt.y <= r.y + r.h;
const clampTo = (r, pt) => ({ x: Math.min(Math.max(pt.x, r.x + .5), r.x + r.w - .5), y: Math.min(Math.max(pt.y, r.y + .5), r.y + r.h - .5) });

function testMove(pt) {
  const inside = L.monitors.find(m => contains(rect(m), pt));
  const current = ui.cursorMon && byId(ui.cursorMon);

  if (!current) {
    if (inside) { ui.cursorMon = inside.id; ui.cursor = pt; $logs.info(`Cursor on ${inside.name} (${cname(ownerOf(inside.id))})`); }
  } else if (inside === current) {
    ui.cursor = pt;
  } else if (inside && sharedEdges([current, inside]).length) {
    const from = ownerOf(current.id), to = ownerOf(inside.id);
    const axis = sharedEdges([current, inside])[0].axis === 'h' ? 'left/right' : 'up/down';
    if (from !== to) {
      const at = landing(inside, pt);
      $logs.success(`Switch ${cname(from)} → ${cname(to)}  (${current.name} → ${inside.name}, ${axis}), lands at ${at.x},${at.y} pt = abs ${at.abs.join(',')}`);
    }
    else $logs.info(`${cname(to)}: ${current.name} → ${inside.name}`);
    ui.cursorMon = inside.id;
    ui.cursor = pt;
  } else {
    ui.cursor = clampTo(rect(current), pt);
  }
  renderDesk();
}

desk.on('pointerdown', event => {
  if (ui.mode !== 'edit') return;
  const g = event.target.closest('.mon');
  if (!g) { ui.selected = null; renderAll(); return; }
  const m = byId(g.dataset.id);
  const pt = svgPoint(event);
  ui.selected = m.id;
  ui.drag = { m, dx: pt.x - m.x, dy: pt.y - m.y, moved: false };
  desk.setPointerCapture(event.pointerId);
  renderAll();
});

desk.on('pointermove', event => {
  const pt = svgPoint(event);
  if (ui.mode === 'test') return testMove(pt);
  if (ui.mode === 'live') return;
  if (!ui.drag) return;
  const { m, dx, dy } = ui.drag;
  const s = snap(m, pt.x - dx, pt.y - dy);
  if (s.x !== m.x || s.y !== m.y) { m.x = s.x; m.y = s.y; ui.drag.moved = true; renderDesk(); }
});

desk.on('pointerup', () => {
  if (!ui.drag) return;
  const moved = ui.drag.moved;
  ui.drag = null;
  if (moved) renderAll();
});

desk.on('dblclick', event => {
  if (ui.mode !== 'edit') return;
  const g = event.target.closest('.mon');
  if (!g) return;
  const p = profile(), id = g.dataset.id, to = ownerOf(id) === 'A' ? 'B' : 'A';
  if (!roomFor(byId(id), to)) return;
  p.owner[id] = to;
  $logs.info(`In “${p.name}”, ${byId(id).name} now belongs to ${cname(p.owner[id])}`);
  renderAll();
});

document.addEventListener('keydown', event => {
  if (ui.mode !== 'edit' || !ui.selected || event.target.closest('input, select, textarea')) return;
  const step = event.shiftKey ? 10 : 1, m = byId(ui.selected);
  const moves = { ArrowLeft: [-step, 0], ArrowRight: [step, 0], ArrowUp: [0, -step], ArrowDown: [0, step] };
  if (!moves[event.key]) return;
  event.preventDefault();
  m.x += moves[event.key][0];
  m.y += moves[event.key][1];
  renderAll();
});

$('#tabs').on('click', event => {
  const b = event.target.closest('[data-profile]');
  if (!b) return;
  L.active = Number(b.dataset.profile);
  ui.cursor = ui.cursorMon = null;
  $logs.info(`Profile: ${profile().name}`);
  renderAll();
});

$('#tabs').on('dblclick', event => {
  if (event.target.closest('[data-profile]')) $('#profileName')?.select();
});

$('#dupProfile').on('click', () => {
  const p = profile();
  if (L.profiles.length >= LIMITS.profiles) return;
  L.profiles.push({ name: `${p.name} copy`, hotkey: freeHotkey(), owner: { ...p.owner }, main: { ...p.main }, res: JSON.parse(JSON.stringify(p.res || {})) });
  L.active = L.profiles.length - 1;
  renderAll();
  $('#profileName').select();
});

$('#mode').on('click', event => {
  const b = event.target.closest('[data-mode]');
  if (!b) return;
  setMode(b.dataset.mode);
});

$('#addMon').on('click', () => {
  const rs = L.monitors.map(rect);
  const x = rs.length ? Math.max(...rs.map(r => r.x + r.w)) : 0;
  const y = rs.length ? Math.min(...rs.map(r => r.y)) : 0;
  if (L.monitors.length >= LIMITS.displays) return;
  /* Give it to the computer with room in every profile, preferring the one with fewer displays */
  const count = (c, p) => L.monitors.filter(m => ownerOf(m.id, p) === c).length;
  const to = COMPUTERS.filter(c => L.profiles.every(p => count(c, p) < LIMITS.perComputer))
    .sort((a, b) => count(a, profile()) - count(b, profile()))[0];
  if (!to) return $logs.error(`Both computers already have ${LIMITS.perComputer} displays in some profile.`);
  const id = `m${Date.now().toString(36)}`;
  L.monitors.push({ id, name: `Display ${L.monitors.length + 1}`, diag: 24, ar: 16 / 9, x, y });
  for (const p of L.profiles) p.owner[id] = to;
  ui.selected = id;
  setMode('edit');
  renderAll();
});

/* Side panel: one set of delegated handlers. 'input' updates live, 'change' re-renders. */
const side = $('#side');

/* 'change' fires as focus leaves a field; redraw once focus has landed on the next one,
   then put it back there, so tabbing or clicking from field to field keeps working. */
function rerenderKeepingFocus() {
  setTimeout(() => {
    const el = document.activeElement;
    const sel = !el || !side.contains(el) ? null
      : el.dataset.res ? `[data-res="${el.dataset.res}"]`
      : el.dataset.field ? `[data-field="${el.dataset.field}"]`
      : el.dataset.comp ? `[data-comp="${el.dataset.comp}"]`
      : el.id ? `#${el.id}` : null;
    renderAll();
    const again = sel && $(sel, side);
    if (again) { again.focus(); again.select?.(); }
  });
}
side.on('input', event => {
  const t = event.target, m = byId(ui.selected);
  if (t.dataset.comp) {
    L.computers[t.dataset.comp].name = t.value;
    $$(`[data-cname="${t.dataset.comp}"]`).forEach(el => el.textContent = cname(t.dataset.comp));
  }
  else if (t.id === 'profileName') { profile().name = t.value; renderTabs(); }
  else if (m && t.dataset.field === 'name') m.name = t.value;
  else if (m && t.dataset.res) {
    const p = profile(), r = (p.res = p.res || {})[m.id] = (resOf(m, p) || ptsOf(m, p)).slice();
    r[Number(t.dataset.res)] = Math.max(0, Number(t.value) || 0);
    if (r[0] > 0 && r[1] > 0) m.ar = r[0] / r[1];
  }
  else if (m && t.dataset.field === 'diag' && Number(t.value) >= 10) m.diag = Number(t.value);
  else return;
  renderDesk();
  saveLayout();
});

side.on('change', event => {
  const t = event.target, m = byId(ui.selected);
  if (t.matches('input[type=text], input[type=number]')) return rerenderKeepingFocus();
  if (t.dataset.os) L.computers[t.dataset.os].os = Number(t.value);
  else if (t.id === 'profileHotkey') setProfileHotkey(Number(t.value));
  else if (m && t.hasAttribute('data-main')) {
    const o = ownerOf(m.id);
    if (t.checked) profile().main[o] = m.id; else delete profile().main[o];
  }
  renderAll();
});

side.on('click', event => {
  const t = event.target.closest('button');
  if (!t) return;
  const m = byId(ui.selected), p = profile();
  if (m && t.dataset.owner) { if (!roomFor(m, t.dataset.owner)) return; p.owner[m.id] = t.dataset.owner; }
  else if (m && t.id === 'delMon') {
    L.monitors = L.monitors.filter(x => x !== m);
    for (const q of L.profiles) { delete q.owner[m.id]; if (q.res) delete q.res[m.id]; for (const c in q.main) if (q.main[c] === m.id) delete q.main[c]; }
    $logs.info(`Removed ${m.name}`);
    ui.selected = null;
  } else if (t.id === 'delProfile') {
    $logs.info(`Deleted profile ${p.name}`);
    L.profiles.splice(L.active, 1);
    L.active = Math.max(0, L.active - 1);
  } else return;
  renderAll();
});

function setProfileHotkey(n) {
  profile().hotkey = n;
  if (n) $logs.info(`“${profile().name}”: ${hotkeyName(n)}`);
}

/* Try the profile shortcuts in the page. A browser can't tell left from right modifiers in
   a combination, so any Ctrl + Shift + digit will do here. */
document.addEventListener('keydown', event => {
  if (!event.ctrlKey || !event.shiftKey || !/^Digit[1-4]$/.test(event.code)) return;
  const n = Number(event.code.slice(5)), i = L.profiles.findIndex(p => p.hotkey === n);
  event.preventDefault();
  if (i < 0) return $logs.error(`No profile uses ${hotkeyName(n)}`);
  L.active = i;
  ui.cursor = ui.cursorMon = null;
  $logs.success(`${hotkeyName(n)} → profile “${profile().name}”`);
  renderAll();
});

function openExport() {
  $('#exportPre').textContent = JSON.stringify({
    computers: L.computers,
    monitors: L.monitors.map(m => ({ ...m, x: +fmt(m.x), y: +fmt(m.y) })),
    profiles: L.profiles.map(p => ({ ...p, crossings: analyze(p).cross.map(e => `${e.from.name} ${e.axis === 'h' ? '<->' : '^v'} ${e.to.name}`), firmware: firmwarePreview(p) })),
  }, null, 2);
  $('#exportDlg').showModal();
}

function startOver(choice) {
  if (!confirm('Replace the layout on this page? Nothing changes on the DeskHop until you save.')) return;
  if (choice === 'example') {
    L = exampleLayout();
    $logs.info('Loaded the example: two Macs and an HDMI switch');
  } else {
    L = fromLegacy(legacy);
    $logs.info($hid.connected ? 'Started over from the DeskHop’s screen settings'
      : 'Not connected: started from the firmware’s default settings (one display per computer)');
  }
  ui.selected = ui.cursor = ui.cursorMon = null;
  renderAll();
}

function setMode(mode) {
  ui.mode = mode;
  ui.cursor = ui.cursorMon = null;
  $$('#mode button').forEach(x => x.attr('aria-pressed', String(x.dataset.mode === mode)));
  if (mode === 'live') liveStart(); else liveStop();
  renderDesk();
}

/* =============================================================================
 *  Live: where the DeskHop thinks the cursor is. Polls the active output and the
 *  pointer position (0..32767 in that computer's absolute space) and draws it on the
 *  desk, assuming that space covers all of the computer's displays (phase 1 checks it).
 * ===========================================================================*/
const live = { timer: null, output: null, x: null, y: null };

function liveHint() {
  if (!$hid.connected) return 'Connect the DeskHop to see where it thinks the cursor is.';
  if (live.output === null || live.x === null) return 'Waiting for the DeskHop…';
  return `The DeskHop says: ${cname(COMPUTERS[live.output] || 'A')}, x ${live.x}, y ${live.y} of 32767. ` +
    'Drawn assuming that range covers all of that computer’s displays in this profile (still to be checked on macOS and Windows).';
}

function liveStart() {
  liveStop();
  if (!$hid.connected) return;
  live.timer = setInterval(async () => {
    try { for (const key of [0, 1, 2]) await $hid.send(PKT.getVal, [key]); }
    catch (error) { liveStop(); $logs.error(error.message); }
  }, 150);
}
function liveStop() { clearInterval(live.timer); live.timer = null; }

/* Called by settings.js for every value the DeskHop reports */
function liveValue(key, value) {
  if (key === 0) live.output = value;
  else if (key === 1) live.x = value;
  else if (key === 2) live.y = value;
  else return;
  if (ui.mode === 'live' && key === 2) placeLiveCursor();
}

/* Inverse of landing(): absolute units on a computer -> its display -> desk centimetres */
function placeLiveCursor() {
  const c = COMPUTERS[live.output];
  ui.cursor = ui.cursorMon = null;
  if (c && live.x !== null && live.y !== null) {
    const p = profile(), pos = pointsLayout(c, p, analyze(p)), qs = Object.entries(pos);
    if (qs.length) {
      const vals = qs.map(([, q]) => q);
      const x0 = Math.min(...vals.map(q => q.x)), y0 = Math.min(...vals.map(q => q.y));
      const w = Math.max(...vals.map(q => q.x + q.w)) - x0, h = Math.max(...vals.map(q => q.y + q.h)) - y0;
      const px = x0 + live.x / 32767 * w, py = y0 + live.y / 32767 * h;
      const hit = qs.find(([, q]) => px >= q.x && px <= q.x + q.w && py >= q.y && py <= q.y + q.h);
      if (hit) {
        const [id, q] = hit, r = rect(byId(id));
        ui.cursorMon = id;
        ui.cursor = { x: r.x + (px - q.x) / q.w * r.w, y: r.y + (py - q.y) / q.h * r.h };
      }
    }
  }
  renderDesk();
}

window.addEventListener('resize', () => renderDesk());
renderAll();
