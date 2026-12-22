/* ============================================================================
 *  Display layout editor. Desk positions and sizes are in mm, x to the right, y down.
 *  Has to match src/include/layout.h
 * ==========================================================================*/
const LAYOUT = {
  magic: 0x54554F4C, header: 8, entry: 30, nameLen: 12, maxDisplays: 8, maxPerOutput: 4, flagMain: 1, flagFixed: 2,
};
const TOUCH = 6;       /* mm, same as DESK_TOLERANCE in the firmware */
const SNAP = 30;       /* mm */
const OS_MACOS = 2;

let displays = [];     /* {name, x, y, w, h, osW, osH, out, main, fixed: [x, y] or null} */
let selected = null, drag = null, deskView = null;

const osValue = o => Number(document.querySelector(`[data-key="${o ? 46 : 16}"]`).value);
const diagonal = d => Math.round(Math.hypot(d.w, d.h) / 2.54) / 10;

function resize(d, inches) {
  const k = 25.4 * inches / Math.hypot(d.osW, d.osH);
  d.w = Math.max(1, Math.round(d.osW * k));
  d.h = Math.max(1, Math.round(d.osH * k));
}

function newDisplay(name, out, x = 0, y = 0) {
  const d = { name, out, x, y, w: 0, h: 0, osW: 1920, osH: 1080, main: false, fixed: null };
  resize(d, 24);
  return d;
}

/* ---------------------------------------------------------------- Geometry */

/* Length of the edge two rectangles {x, y, w, h} share, and which side of 'a' it is */
function sharedEdge(a, b, tolerance) {
  const alongY = [Math.max(a.y, b.y), Math.min(a.y + a.h, b.y + b.h)];
  const alongX = [Math.max(a.x, b.x), Math.min(a.x + a.w, b.x + b.w)];
  const sides = [
    ['left', a.x - b.x - b.w, alongY], ['right', b.x - a.x - a.w, alongY],
    ['top', a.y - b.y - b.h, alongX], ['bottom', b.y - a.y - a.h, alongX],
  ];
  for (const [side, gap, [from, to]] of sides)
    if (Math.abs(gap) <= tolerance && to - from >= 8) return { side, from, to };
  return null;
}

const mainOf = o => displays.find(d => d.out === o && d.main) || displays.find(d => d.out === o);

/* Arrangement in OS units, starting from the main display and following the desk */
function osArrangement(o) {
  const mine = displays.filter(d => d.out === o), first = mainOf(o), pos = new Map();
  if (!first) return pos;

  pos.set(first, { x: 0, y: 0, w: first.osW, h: first.osH });
  for (const d of mine)
    if (d.fixed && d !== first) pos.set(d, { x: d.fixed[0], y: d.fixed[1], w: d.osW, h: d.osH });

  const queue = [...pos.keys()];
  while (queue.length) {
    const a = queue.shift(), p = pos.get(a);
    for (const b of mine) {
      const edge = !pos.has(b) && sharedEdge(a, b, TOUCH);
      if (!edge) continue;
      /* Centers keep their place, as displays with different pixel sizes can't match at both ends */
      const q = { x: 0, y: 0, w: b.osW, h: b.osH }, clamp = (v, lo, hi) => Math.round(Math.min(Math.max(v, lo), hi));
      if (edge.side === 'left' || edge.side === 'right') {
        q.x = edge.side === 'right' ? p.x + p.w : p.x - q.w;
        q.y = clamp(p.y + (b.y + b.h / 2 - a.y) * p.h / a.h - q.h / 2, p.y - q.h + 32, p.y + p.h - 32);
      } else {
        q.y = edge.side === 'bottom' ? p.y + p.h : p.y - q.h;
        q.x = clamp(p.x + (b.x + b.w / 2 - a.x) * p.w / a.w - q.w / 2, p.x - q.w + 32, p.x + p.w - 32);
      }
      pos.set(b, q);
      queue.push(b);
    }
  }
  return pos;
}

/* What is wrong with the layout. Errors prevent saving it. */
function checkLayout() {
  const errors = [], warnings = [];
  let crossings = 0;

  displays.forEach((a, i) => displays.slice(i + 1).forEach(b => {
    if (Math.min(a.x + a.w, b.x + b.w) - Math.max(a.x, b.x) > TOUCH && Math.min(a.y + a.h, b.y + b.h) - Math.max(a.y, b.y) > TOUCH)
      errors.push(`${a.name} and ${b.name} overlap on the desk.`);
    if (a.out !== b.out && sharedEdge(a, b, TOUCH)) crossings++;
  }));

  /* The cursor only crosses where the desk says so, maybe through the other computer */
  for (const o of [0, 1]) {
    const reached = new Set([mainOf(o)].filter(Boolean));
    for (const a of reached)
      for (const b of displays) if (sharedEdge(a, b, TOUCH)) reached.add(b);
    for (const d of displays)
      if (d.out === o && !reached.has(d)) errors.push(`There is no way from ${mainOf(o).name} to ${d.name} on the desk, make their edges touch.`);
  }

  for (const o of [0, 1]) {
    const pos = osArrangement(o), mine = displays.filter(d => d.out === o);
    if (!mine.length) errors.push(`${outName(o)} has no displays.`);
    if (mine.length > LAYOUT.maxPerOutput) errors.push(`${outName(o)} has more than ${LAYOUT.maxPerOutput} displays.`);
    if (mine.length > 1 && osValue(o) !== OS_MACOS)
      errors.push(`${outName(o)} has several displays, which only works with MacOS for now. Set its Operating System in the Outputs tab.`);

    const seen = new Set(mine.slice(0, 1)), queue = [...seen];
    while (queue.length) {
      const a = queue.shift();
      for (const b of mine)
        if (!seen.has(b) && pos.has(a) && pos.has(b) && sharedEdge(pos.get(a), pos.get(b), 1)) { seen.add(b); queue.push(b); }
    }
    for (const d of mine) {
      if (!seen.has(d)) errors.push(`${d.name} does not touch the other displays of ${outName(o)} in MacOS. Set its position under “Check against MacOS”.`);
      if (!(d.osW > 0 && d.osH > 0)) errors.push(`${d.name} needs a resolution.`);
    }
    mine.forEach((a, i) => mine.slice(i + 1).forEach(b => {
      const p = pos.get(a), q = pos.get(b);
      if (p && q && Math.min(p.x + p.w, q.x + q.w) - Math.max(p.x, q.x) > 0 && Math.min(p.y + p.h, q.y + q.h) - Math.max(p.y, q.y) > 0)
        errors.push(`${a.name} and ${b.name} overlap in the arrangement of ${outName(o)}. Set their position under “Check against MacOS”.`);
    }));
  }
  if (!crossings) warnings.push('No display of one computer touches the other: you can only switch with the keyboard.');
  return { errors, warnings };
}

/* --------------------------------------------------------- Device format */

function encodeLayout(list) {
  const bytes = newBlock(LAYOUT.magic, list.length), view = new DataView(bytes.buffer);

  const pos = new Map([...osArrangement(0), ...osArrangement(1)]);
  list.forEach((d, i) => {
    const at = LAYOUT.header + i * LAYOUT.entry, p = pos.get(d);
    [d.x, d.y, d.w, d.h, p.x, p.y, d.osW, d.osH].forEach((v, k) => view.setInt16(at + 2 * k, Math.round(v), true));
    bytes[at + 16] = d.out;
    bytes[at + 17] = (d === mainOf(d.out) ? LAYOUT.flagMain : 0) | (d.fixed ? LAYOUT.flagFixed : 0);
    /* Cut the name without leaving half a character */
    let name = d.name, encoded = new TextEncoder().encode(name);
    while (encoded.length > LAYOUT.nameLen) encoded = new TextEncoder().encode(name = [...name].slice(0, -1).join(''));
    bytes.set(encoded, at + 18);
  });
  return bytes;
}

function decodeLayout(bytes) {
  const view = new DataView(bytes.buffer);
  if (!isValidBlock(bytes, LAYOUT.magic) || bytes[5] > LAYOUT.maxDisplays) return null;

  return Array.from({ length: bytes[5] }, (_, i) => {
    const at = LAYOUT.header + i * LAYOUT.entry, name = bytes.subarray(at + 18, at + 30), end = name.indexOf(0);
    const s16 = k => view.getInt16(at + 2 * k, true), u16 = k => view.getUint16(at + 2 * k, true);
    return {
      name: new TextDecoder().decode(end < 0 ? name : name.subarray(0, end)),
      x: s16(0), y: s16(1), w: u16(2), h: u16(3), osW: u16(6), osH: u16(7), out: bytes[at + 16],
      main: !!(bytes[at + 17] & LAYOUT.flagMain),
      fixed: bytes[at + 17] & LAYOUT.flagFixed ? [s16(4), s16(5)] : null,
    };
  });
}

/* --------------------------------------------------------------- Transfer */

/* Profiles: several layouts, for displays that move to the other computer. 'displays' is the one on
   the desk, and the rest wait here with their changes. */
const PROFILES = 4;
let drafts = [], profile = 0, profileInUse = 0, profilesStored = 0;

const isStored = p => !!(profilesStored >> p & 1);
const profileKeys = p => `Left Ctrl + Left Shift + ${p + 1}`;

async function readLayout() {
  /* Before 0.83.0 there was only one, and we don't know if it's there until we read it */
  const isOld = !(88 in deviceValues);
  profilesStored = isOld ? 1 : deviceValues[88];
  profileInUse = deviceValues[87] || 0;

  drafts = [];
  for (let p = 0; p < PROFILES; p++) {
    const stored = isStored(p) && decodeLayout(await readBlock(BLOCK.layout, p));
    if (stored && stored.length) drafts[p] = stored;
    else profilesStored &= ~(1 << p);
  }
  for (const id of ['profiles', 'profileTip', 'profileUse', 'profilesHint']) el(id).hidden = isOld;
  profile = -1;
  openProfile(profileInUse);
  watchCursor();
}

/* An empty one starts as a copy of the one on the desk: usually just one display changes */
function openProfile(p) {
  const from = profile;
  if (from >= 0) drafts[from] = displays;

  profile = p;
  selected = null;
  displays = drafts[p] || (from >= 0 && profilesStored ? displays.map(d => ({ ...d, fixed: d.fixed && [...d.fixed] })) : layoutFromOutputs());

  showStatus('layoutStatus', '');
  renderLayout();
}

async function saveLayout(list) {
  const p = profile, isEmpty = !list.length;
  if (!await writeBlock(BLOCK.layout, encodeLayout(list), 'layoutStatus', p)) return;

  /* The boards do the same, see src/profiles.c */
  profilesStored = isEmpty ? profilesStored & ~(1 << p) : profilesStored | 1 << p;
  if (!isStored(profileInUse) && profilesStored) profileInUse = Math.log2(profilesStored & -profilesStored);

  if (profilesStored && isEmpty) showStatus('layoutStatus', `Deleted from both boards. Profile ${profileInUse + 1} is in use.`);
  if (!isEmpty && p !== profileInUse) showStatus('layoutStatus', `Saved on both boards. Press ${profileKeys(p)} to use it.`);
  renderLayout();
}

/* The one in use changed, with the hotkey or from here. Returns true if the report was about that. */
function handleProfileReport(data) {
  if (data[2] !== packetType.profileMsg) return false;

  [, , , profileInUse, profilesStored] = data;
  showStatus('layoutStatus', `Profile ${profileInUse + 1} is in use now.`);
  renderProfiles();
  return true;
}

function renderProfiles() {
  /* The layout replaces some of the settings in Outputs */
  document.body.classList.toggle('has-layout', profilesStored > 0);

  for (const button of el('profiles').querySelectorAll('[data-profile]')) {
    const p = Number(button.dataset.profile);
    button.setAttribute('aria-pressed', p === profile);
    button.classList.toggle('is-stored', isStored(p));
    button.classList.toggle('is-in-use', isStored(p) && p === profileInUse);
    button.title = isStored(p) ? p === profileInUse ? 'In use' : 'Saved' : 'Empty';
    button.setAttribute('aria-label', `Profile ${p + 1}, ${button.title.toLowerCase()}`);
  }
  el('profileUse').disabled = profile === profileInUse || !isStored(profile);
  el('profileKey').textContent = profile + 1;
  el('layoutReset').textContent = profilesStored & ~(1 << profile) ? 'Delete profile…' : 'Reset layout…';
  el('layoutReset').disabled = profilesStored > 0 && !isStored(profile);
}

el('profiles').addEventListener('click', event => {
  const button = event.target.closest('[data-profile]');
  if (button) openProfile(Number(button.dataset.profile));
});
el('profileUse').addEventListener('click', () => sendReport(packetType.profileMsg, [profile], true));

/* One display per screen, in a row, the way Screen Count and Screen Position describe it */
function layoutFromOutputs() {
  const list = [];
  for (const o of [0, 1]) {
    const value = k => Number(document.querySelector(`[data-key="${k + (o ? 40 : 10)}"]`).value);
    const right = value(7) === 2;
    for (let i = 0; i < Math.max(1, value(1)); i++) {
      const d = newDisplay(`${'AB'[o]}${i + 1}`, o);
      d.x = right ? i * d.w : -(i + 1) * d.w;
      d.main = i === 0;
      list.push(d);
    }
  }
  return list;
}

/* -------------------------------------------------------------- Detection */

/* Chrome knows the resolution and the arrangement of this computer's displays, only the size
   and the place on the desk are missing. Keeps those if they were there already. */
async function detectDisplays() {
  if (!device || !device.opened) return showStatus('layoutStatus', 'Connect to the device first.', true);

  let screens;
  try {
    screens = [...(await window.getScreenDetails()).screens];
  } catch (error) {
    return showStatus('layoutStatus', 'The browser did not allow it, add the displays by hand.', true);
  }

  const out = thisOutput(), others = displays.filter(d => d.out !== out), mine = displays.filter(d => d.out === out);
  const main = screens.find(s => s.isPrimary) || screens[0];
  let isNew = false;

  const found = screens.slice(0, LAYOUT.maxPerOutput).map((s, i) => {
    const at = [s.left - main.left, s.top - main.top], same = d => d.osW === s.width && d.osH === s.height;
    const positions = osArrangement(out);
    const old = mine.find(d => same(d) && positions.get(d)?.x === at[0] && positions.get(d)?.y === at[1])
      || mine.find(d => d.name === s.label.slice(0, LAYOUT.nameLen)) || mine.find(same);
    if (old) mine.splice(mine.indexOf(old), 1);
    else isNew = true;

    const d = old || newDisplay(s.label.slice(0, LAYOUT.nameLen) || `${'AB'[out]}${i + 1}`, out);
    return { d, old, set: { osW: s.width, osH: s.height, main: s === main, fixed: s === main ? null : at } };
  });

  /* Without a place on the desk, start from the arrangement in the OS at a common scale */
  const mm = 0.27, right = Math.max(0, ...others.map(d => d.x + d.w)), left = Math.min(...found.map(({ set }) => set.fixed ? set.fixed[0] : 0));
  for (const { d, set } of found) {
    Object.assign(d, set);
    const [x, y] = d.fixed || [0, 0];
    if (isNew) Object.assign(d, { x: right + Math.round((x - left) * mm), y: Math.round(y * mm), w: Math.round(d.osW * mm), h: Math.round(d.osH * mm) });
  }

  displays = [...others, ...found.map(f => f.d)].sort((a, b) => a.out - b.out);
  selected = null;
  renderLayout();
  showStatus('layoutStatus', isNew
    ? `Displays of ${outName(out)} detected. Set their size in inches, place them on the desk and save.`
    : `Displays of ${outName(out)} up to date. Save if anything changed.`);
}

/* -------------------------------------------------------------- Rendering */

function renderDesk() {
  const desk = el('desk');
  if (!drag) {
    const xs = displays.flatMap(d => [d.x, d.x + d.w]), ys = displays.flatMap(d => [d.y, d.y + d.h]);
    deskView = displays.length ? [Math.min(...xs) - 90, Math.min(...ys) - 90, Math.max(...xs) - Math.min(...xs) + 180, Math.max(...ys) - Math.min(...ys) + 180] : [0, 0, 1000, 500];
  }
  desk.setAttribute('viewBox', deskView.join(' '));

  let svg = displays.map((d, i) => `<g data-i="${i}" class="out-${'ab'[d.out]}${d === selected ? ' selected' : ''}">
    <rect x="${d.x + 3}" y="${d.y + 3}" width="${d.w - 6}" height="${d.h - 6}" rx="8"/>
    <text x="${d.x + d.w / 2}" y="${d.y + d.h / 2 - 28}" font-size="38">${escapeHtml(d.name)}</text>
    <text x="${d.x + d.w / 2}" y="${d.y + d.h / 2 + 12}" font-size="26">${outName(d.out)} · ${diagonal(d)}"</text>
    <text x="${d.x + d.w / 2}" y="${d.y + d.h / 2 + 46}" font-size="26">${d.osW}×${d.osH}</text></g>`).join('');

  displays.forEach((a, i) => displays.slice(i + 1).forEach(b => {
    const e = sharedEdge(a, b, TOUCH);
    if (!e) return;
    const vertical = e.side === 'left' || e.side === 'right';
    const at = { left: a.x, right: a.x + a.w, top: a.y, bottom: a.y + a.h }[e.side];
    const line = vertical ? [at, e.from, at, e.to] : [e.from, at, e.to, at];
    svg += `<line class="${a.out === b.out ? 'local' : 'remote'}" x1="${line[0]}" y1="${line[1]}" x2="${line[2]}" y2="${line[3]}"/>`;
  }));
  desk.innerHTML = svg;
  renderCursor();
}

function renderPanel() {
  const d = selected, panel = el('displayPanel');
  if (!d) {
    panel.innerHTML = '<p class="hint">Click a display to edit it.</p>';
    el('osFields').innerHTML = '';
    return;
  }
  const p = osArrangement(d.out).get(d) || { x: 0, y: 0 }, isMain = d === mainOf(d.out);
  const number = (field, value, more = '') => `<input type="number" data-field="${field}" value="${value}" ${more}>`;

  const field = (name, control, css = '') => `<div class="field ${css}"><label class="field-name" for="d-${name}">${name}</label>${control}</div>`;

  panel.innerHTML = `<h3>${escapeHtml(d.name)}</h3><div class="fields">
    ${field('Name', `<input type="text" id="d-Name" data-field="name" maxlength="${LAYOUT.nameLen}" value="${escapeHtml(d.name)}">`)}
    ${field('Computer', `<select id="d-Computer" data-field="out">${[0, 1].map(o => `<option value="${o}"${o === d.out ? ' selected' : ''}>${outName(o)}</option>`).join('')}</select>`)}
    ${field('Size', `${number('inches', diagonal(d), 'id="d-Size" min="5" max="100" step="0.1"')}<span class="field-help">In inches.</span>`)}
    ${field('Resolution', `<div class="pair">${number('osW', d.osW, 'id="d-Resolution" min="1" max="16000"')} × ${number('osH', d.osH, 'aria-label="Height" min="1" max="16000"')}</div>
      <span class="field-help">On MacOS, “Use as” in System Settings › Displays.</span>`)}
    <label class="wide"><input type="checkbox" id="isMain" data-field="main"${isMain ? ' checked disabled' : ''}>Main display of ${outName(d.out)}</label></div>
    <div class="toolbar"><button type="button" class="button" id="displayRemove">Remove display</button></div>`;

  el('osFields').innerHTML = isMain ? '' : `
    <div class="field-name">Position of ${escapeHtml(d.name)}, from the main display</div>
    <div class="pair">${number('osX', p.x, `aria-label="Horizontal" ${d.fixed ? '' : 'readonly'}`)} , ${number('osY', p.y, `aria-label="Vertical" ${d.fixed ? '' : 'readonly'}`)}</div>
    <p><label><input type="checkbox" id="isAuto" data-field="auto"${d.fixed ? '' : ' checked'}>Work it out from the desk</label></p>`;
}

function renderPreview() {
  el('osPreview').innerHTML = [0, 1].map(o => {
    const pos = [...osArrangement(o)];
    if (pos.length < 2) return '';
    const x = Math.min(...pos.map(([, p]) => p.x)), y = Math.min(...pos.map(([, p]) => p.y));
    const w = Math.max(...pos.map(([, p]) => p.x + p.w)) - x, h = Math.max(...pos.map(([, p]) => p.y + p.h)) - y;
    return `<div>${outName(o)}</div>
      <svg viewBox="${x - 40} ${y - 40} ${w + 80} ${h + 80}">${pos.map(([d, p]) => `<g class="out-${'ab'[o]}">
        <rect x="${p.x}" y="${p.y}" width="${p.w}" height="${p.h}" rx="20"/>
        <text x="${p.x + p.w / 2}" y="${p.y + p.h / 2 - 50}" font-size="150">${escapeHtml(d.name)}</text>
        <text x="${p.x + p.w / 2}" y="${p.y + p.h / 2 + 110}" font-size="100">${p.x}, ${p.y}</text></g>`).join('')}</svg>`;
  }).join('');
}

function renderChecks() {
  const { errors, warnings } = checkLayout();
  el('layoutWarnings').innerHTML = [...errors, ...warnings].map(w => `<p class="error">${escapeHtml(w)}</p>`).join('');
  el('layoutSave').disabled = errors.length > 0;
  el('layoutSave').title = errors[0] || '';
  el('layoutAdd').disabled = displays.length >= LAYOUT.maxDisplays;
}

function renderLayout() {
  renderProfiles();
  renderDesk();
  renderPanel();
  renderPreview();
  renderChecks();
}

/* ------------------------------------------------------------ Interaction */

function deskPoint(event) {
  return new DOMPoint(event.clientX, event.clientY).matrixTransform(el('desk').getScreenCTM().inverse());
}

/* Closest position where an edge or the center lines up with another display */
function snapTo(d, x, y) {
  const best = { x: Math.round(x), y: Math.round(y) }, distance = { x: SNAP, y: SNAP };
  const consider = (axis, value, candidate) => {
    if (Math.abs(value - candidate) < distance[axis]) {
      distance[axis] = Math.abs(value - candidate);
      best[axis] = Math.round(candidate);
    }
  };
  for (const o of displays) {
    if (o === d) continue;
    for (const c of [o.x, o.x + o.w, o.x - d.w, o.x + o.w - d.w, o.x + (o.w - d.w) / 2]) consider('x', x, c);
    for (const c of [o.y, o.y + o.h, o.y - d.h, o.y + o.h - d.h, o.y + (o.h - d.h) / 2]) consider('y', y, c);
  }
  return best;
}

el('desk').addEventListener('pointerdown', event => {
  const group = event.target.closest('g');
  selected = group ? displays[group.dataset.i] : null;
  if (selected) {
    const p = deskPoint(event);
    drag = { dx: p.x - selected.x, dy: p.y - selected.y };
    el('desk').setPointerCapture(event.pointerId);
  }
  renderLayout();
});

el('desk').addEventListener('pointermove', event => {
  if (!drag) return;
  const p = deskPoint(event);
  Object.assign(selected, snapTo(selected, p.x - drag.dx, p.y - drag.dy));
  renderDesk();
});

for (const type of ['pointerup', 'pointercancel'])
  el('desk').addEventListener(type, () => { if (drag) { drag = null; renderLayout(); } });

el('desk').addEventListener('keydown', event => {
  const move = { ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, -1], ArrowDown: [0, 1] }[event.key];
  if (!move || !selected) return;
  event.preventDefault();
  selected.x += move[0] * (event.shiftKey ? 10 : 1);
  selected.y += move[1] * (event.shiftKey ? 10 : 1);
  renderLayout();
});

for (const id of ['displayPanel', 'osFields']) el(id).addEventListener('change', event => {
  const field = event.target.dataset.field, value = event.target.value, d = selected;
  if (!field || !d) return;
  const inches = diagonal(d), p = osArrangement(d.out).get(d);

  if (field === 'name') d.name = value.trim() || '?';
  if (field === 'out') { d.out = Number(value); d.main = false; d.fixed = null; }
  if (field === 'inches' && value > 0) resize(d, Number(value));
  if ((field === 'osW' || field === 'osH') && value > 0) { d[field] = Math.round(value); resize(d, inches); }
  if (field === 'main') {
    displays.filter(o => o.out === d.out).forEach(o => { o.main = o === d; o.fixed = null; });
  }
  if (field === 'auto') d.fixed = event.target.checked ? null : [p.x, p.y];
  if (field === 'osX' && d.fixed) d.fixed[0] = Math.round(value);
  if (field === 'osY' && d.fixed) d.fixed[1] = Math.round(value);
  renderLayout();
});

el('displayPanel').addEventListener('click', event => {
  if (event.target.id !== 'displayRemove') return;
  displays = displays.filter(d => d !== selected);
  selected = null;
  renderLayout();
});

el('layoutAdd').addEventListener('click', () => {
  const count = o => displays.filter(d => d.out === o).length;
  selected = newDisplay(`Display ${displays.length + 1}`, count(1) < count(0) ? 1 : 0, Math.max(0, ...displays.map(d => d.x + d.w)), Math.min(0, ...displays.map(d => d.y)));
  displays.push(selected);
  renderLayout();
});

el('layoutDetect').addEventListener('click', detectDisplays);
el('layoutSave').addEventListener('click', () => saveLayout(displays));
el('layoutReset').addEventListener('click', () => {
  if (!device || !device.opened) return showStatus('layoutStatus', 'Connect to the device first.', true);
  if (profilesStored & ~(1 << profile)) return askFirst(`Delete profile ${profile + 1}?`, [
    'It is deleted from both boards, right away.',
    ...(profile === profileInUse ? ['It is in use now, so the first of the others will be used instead.'] : []),
    'Your drawing stays here until you close or reload this page. “Save layout” puts it back.',
  ], 'Delete profile', () => saveLayout([]));

  askFirst('Reset the layout?', [
    'The layout is deleted from both boards, right away.',
    'The cursor goes back to crossing only sideways, following “Screen Count” and “Screen Position”, which show up again in Outputs. Displays above or below others won\'t be reachable.',
    'Key remaps and all other settings stay as they are.',
    'Your drawing stays here until you close or reload this page. “Save layout” puts it back.',
  ], 'Reset layout', () => saveLayout([]));
});

/* Changing the operating system in Outputs affects what can be saved */
for (const key of [16, 46]) document.querySelector(`[data-key="${key}"]`).addEventListener('change', renderChecks);

/* ----------------------------------------------------------------- Cursor */

/* The board with the mouse says where the cursor is, as long as we keep asking (see cursor_task).
   Only on the profile in use: the monitors are numbered as they were saved. */
const cursorMsg = 37, cursorPosMsg = 38;
let cursorAt = null; /* {out, monitor, x, y}, x and y from 0 to 32767 */

function cursorDisplay() {
  if (!cursorAt || profile !== profileInUse) return null;
  const d = cursorAt.monitor === 255 ? mainOf(cursorAt.out) : displays[cursorAt.monitor];
  return d && d.out === cursorAt.out ? d : null;
}

function renderCursor() {
  const desk = el('desk'), d = cursorDisplay();
  desk.querySelector('#deskCursor')?.remove();
  desk.querySelectorAll('.has-cursor').forEach(g => g.classList.remove('has-cursor'));
  if (!d) return;

  desk.querySelector(`g[data-i="${displays.indexOf(d)}"]`)?.classList.add('has-cursor');
  const x = d.x + d.w * cursorAt.x / 32767, y = d.y + d.h * cursorAt.y / 32767;
  desk.insertAdjacentHTML('beforeend', `<path id="deskCursor" d="M${x} ${y}v22l5.5-5 4.5 10 4-2-4.5-9.5h7.5z"/>`);
}

function handleCursorReport(data) {
  if (data[2] !== cursorPosMsg) return false;
  cursorAt = { out: data[3], monitor: data[4], x: data[5] | data[6] << 8, y: data[7] | data[8] << 8 };
  renderCursor();
  return true;
}

function watchCursor() {
  if (device && device.opened && isAllowed && !el('panelLayouts').hidden && !document.hidden) sendReport(cursorMsg, [1], true);
}
setInterval(watchCursor, 5000);
el('tabLayouts').addEventListener('click', watchCursor);
document.addEventListener('visibilitychange', watchCursor);
