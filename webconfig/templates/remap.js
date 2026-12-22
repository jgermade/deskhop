/* ============================================================================
 *  Key and mouse button remaps.
 *  Has to match src/include/keymap.h
 * ==========================================================================*/
const KEYMAP = { magic: 0x50414D4B, header: 8, rule: 12, maxRules: 20, maxKeys: 3 };
const captureMsg = 30, monitorMsg = 36, CAPTURE_MS = 10000, MONITOR_MS = 60000, MONITOR_RENEW_MS = 5000;

const MODIFIERS = ['Left Ctrl', 'Left Shift', 'Left Alt/Option', 'Left Cmd/Win', 'Right Ctrl', 'Right Shift', 'Right Alt/Option', 'Right Cmd/Win'];
const BUTTONS = ['Left click', 'Right click', 'Middle click', 'Back button', 'Forward button', 'Button 6', 'Button 7', 'Button 8'];

/* HID usage -> name. What they type depends on the keyboard layout, ask the browser for that. */
const KEY_NAMES = {}, KEY_CODES = {};
{
  const name = (first, names) => names.forEach((n, i) => { KEY_NAMES[first + i] = n; });
  const code = (first, codes) => codes.forEach((c, i) => { KEY_CODES[first + i] = c; });
  const letters = [...'ABCDEFGHIJKLMNOPQRSTUVWXYZ'], digits = [...'1234567890'], f = (a, b) => Array.from({ length: b - a + 1 }, (_, i) => `F${a + i}`);
  name(4, letters);
  name(30, digits);
  name(40, ['Enter', 'Esc', 'Backspace', 'Tab', 'Space', '-', '=', '[', ']', '\\', 'ISO #', ';', '\'', '`', ',', '.', '/', 'Caps Lock']);
  name(58, f(1, 12));
  name(70, ['Print Screen', 'Scroll Lock', 'Pause', 'Insert', 'Home', 'Page Up', 'Delete', 'End', 'Page Down', 'Right', 'Left', 'Down', 'Up', 'Num Lock']);
  name(84, ['/', '*', '-', '+', 'Enter', ...digits, '.'].map(n => `Numpad ${n}`));
  name(240, ['Scroll up', 'Scroll down', 'Scroll left', 'Scroll right']); /* Made up, see keymap.h */
  name(100, ['ISO <', 'Menu', 'Power', 'Numpad =', ...f(13, 24)]);
  code(4, letters.map(c => `Key${c}`));
  code(45, ['Minus', 'Equal', 'BracketLeft', 'BracketRight', 'Backslash', '', 'Semicolon', 'Quote', 'Backquote', 'Comma', 'Period', 'Slash']);
  code(100, ['IntlBackslash']);
}
/* The monitor shows the HID names, what they type depends on the computer */
const HID_NAMES = { ...KEY_NAMES };
navigator.keyboard?.getLayoutMap?.().then(map => {
  for (const key in KEY_CODES) if (map.has(KEY_CODES[key])) KEY_NAMES[key] = map.get(KEY_CODES[key]).toUpperCase();
  renderRemaps();
}).catch(() => {});

/* DeskHopper's own hotkeys go first, a remap would never see these: [modifiers, key] */
const HOTKEYS = [[0x01, 57], [0x10, 14], [0x10, 15], [0x21, 10], [0x21, 22], [0x21, 13], [0x21, 27], [0x03, 30], [0x03, 31], [0x03, 32], [0x03, 33], [0x22, 4], [0x22, 5]];

let remaps = [];    /* {from, to, outputs}, both are {mods, buttons, keys: []} */
let capture = null; /* {remap, side, seen, timer} */
let editing = null; /* The remap that shows its controls, the rest are just a line */

const emptyCombo = () => ({ mods: 0, buttons: 0, keys: [] });
const isEmpty = c => !c.mods && !c.buttons && !c.keys.length;
const sameCombo = (a, b) => comboKey(a) === comboKey(b);
const comboKey = c => [c.mods, c.buttons, ...[...c.keys].sort()].join();

function comboName(c) {
  return [
    ...MODIFIERS.filter((_, i) => c.mods >> i & 1),
    ...c.keys.map(k => KEY_NAMES[k] || `Key ${k}`),
    ...BUTTONS.filter((_, i) => c.buttons >> i & 1),
  ].join(' + ');
}

/* --------------------------------------------------------- Device format */

function encodeRemaps(list) {
  const bytes = newBlock(KEYMAP.magic, list.length);
  list.forEach((r, i) => {
    const at = KEYMAP.header + i * KEYMAP.rule;
    [r.from, r.to].forEach((c, side) => bytes.set([c.mods, c.buttons, ...c.keys], at + 5 * side));
    bytes[at + 10] = r.outputs;
  });
  return bytes;
}

function decodeRemaps(bytes) {
  if (!isValidBlock(bytes, KEYMAP.magic) || bytes[5] > KEYMAP.maxRules) return [];

  return Array.from({ length: bytes[5] }, (_, i) => {
    const at = KEYMAP.header + i * KEYMAP.rule;
    const combo = p => ({ mods: bytes[p], buttons: bytes[p + 1], keys: [...bytes.subarray(p + 2, p + 5)].filter(Boolean) });
    return { from: combo(at), to: combo(at + 5), outputs: bytes[at + 10] };
  });
}

async function readRemaps() {
  remaps = decodeRemaps(await readBlock(BLOCK.keymap));
  editing = null;
  showStatus('remapStatus', '');
  renderRemaps();
}

/* ------------------------------------------------------------------ JSON */

/* Same numbers as the device: mods and buttons are bit masks, keys are HID usages. The names are just for people. */
function exportRemaps(list) {
  const combo = c => ({ mods: c.mods, buttons: c.buttons, keys: [...c.keys] });
  return JSON.stringify({ deskhopper: 'remaps', version: 1, remaps: list.map(r =>
    ({ name: `${comboName(r.from)} -> ${comboName(r.to) || 'Nothing'}`, from: combo(r.from), to: combo(r.to), outputs: r.outputs })) }, null, 2);
}

function importRemaps(text) {
  const json = JSON.parse(text), list = Array.isArray(json) ? json : json?.remaps;
  if (!Array.isArray(list)) throw Error('It has no remaps.');

  const byte = n => Number.isInteger(n) && n >= 0 && n < 256;
  const combo = c => {
    const keys = c?.keys || [];
    if (!c || !byte(c.mods ?? 0) || !byte(c.buttons ?? 0) || !Array.isArray(keys) || keys.length > KEYMAP.maxKeys || !keys.every(k => byte(k) && k))
      throw Error('A remap has a key that is not valid.');
    return { mods: c.mods ?? 0, buttons: c.buttons ?? 0, keys: [...new Set(keys)] };
  };
  return list.map(r => {
    const outputs = r.outputs ?? 3;
    if (![1, 2, 3].includes(outputs)) throw Error('Outputs has to be 1, 2 or 3 (both).');
    return { from: combo(r.from), to: combo(r.to), outputs };
  });
}

/* --------------------------------------------------------------- Capture */

/* The device tells us what is pressed and keeps it from the computer, so things like Cmd+Q can
   be captured too, and it doesn't depend on the keyboard layout. */
async function startCapture(remap, side) {
  if (!device || !device.opened) return showStatus('remapStatus', 'Connect to the device first.', true);

  stopCapture();
  stopMonitor();
  const end = Date.now() + CAPTURE_MS;
  const tick = () => {
    const left = Math.ceil((end - Date.now()) / 1000);
    if (left <= 0) return stopCapture();
    el('captureSeconds').textContent = left;
  };
  capture = { remap, side, seen: emptyCombo(), timer: setInterval(tick, 200) };
  tick();
  showStatus('remapStatus', '');
  renderRemaps();
  await sendReport(captureMsg, [1]);
}

function stopCapture() {
  if (!capture) return;
  clearInterval(capture.timer);
  capture = null;
  sendReport(captureMsg, [0]);
  renderRemaps();
}

/* Returns true if the report was about a capture */
function handleCaptureReport(data) {
  if (data[2] === monitorMsg) return monitorReport('sent', data), true;
  if (data[2] !== captureMsg) return false;
  if (monitor) return monitorReport('keyboard', data), true;
  if (!capture) return true;

  const [mods, buttons, ...rest] = data.slice(3, 11), keys = rest.filter(k => k > 3), { seen, remap, side } = capture;
  if (mods || buttons || keys.length) {
    seen.mods |= mods;
    seen.buttons |= buttons;
    seen.keys = [...new Set([...seen.keys, ...keys])];
    return true;
  }

  /* Everything released */
  const tooMany = seen.keys.length > KEYMAP.maxKeys;
  if (!tooMany && !isEmpty(seen)) remap[side] = seen;
  stopCapture();
  if (tooMany) showStatus('remapStatus', `Up to ${KEYMAP.maxKeys} keys, besides Ctrl, Shift, Alt, Cmd and mouse buttons.`, true);
  return true;
}

/* --------------------------------------------------------------- Monitor */

/* Each change on the keyboard comes twice from the device: what is held, then what it sent to this
   computer. The browser adds what the operating system made of it, which is where a computer that
   thinks it has a different kind of keyboard (ANSI, ISO) swaps keys. */
let monitor = null; /* {end, timer, renew} */
const monitorLines = [];

const hex = k => `0x${k.toString(16).padStart(2, '0')}`;

function stateName(data) {
  const [mods, buttons, ...rest] = data.slice(3, 11), keys = rest.filter(k => k > 3);
  const names = [
    ...MODIFIERS.filter((_, i) => mods >> i & 1),
    ...keys.map(k => `${HID_NAMES[k] || 'Key'} (${hex(k)})`),
    ...BUTTONS.filter((_, i) => buttons >> i & 1),
  ];
  return names.join(' + ') || 'nothing';
}

function monitorLine(text) {
  const time = new Date().toISOString().slice(11, 23);
  monitorLines.push(`${time}  ${text}`);
  if (monitorLines.length > 500) monitorLines.shift();
  const log = el('monitorLog');
  log.textContent = monitorLines.join('\n');
  log.scrollTop = log.scrollHeight;
}

function monitorReport(what, data) {
  if (!monitor) return;
  monitorLine(what === 'keyboard' ? `keyboard  ${stateName(data)}` : `  sent    ${stateName(data)}`);
}

function monitorKey(event) {
  if (!monitor || event.repeat) return;
  const mods = [['ctrlKey', 'Ctrl'], ['shiftKey', 'Shift'], ['altKey', 'Alt/Option'], ['metaKey', 'Cmd/Win']]
    .filter(([p]) => event[p]).map(([, n]) => n).join('+');
  monitorLine(`  browser ${event.type.padEnd(7)} code=${event.code} key=${JSON.stringify(event.key)}${mods ? ` with ${mods}` : ''}`);
}

function renderMonitor() {
  const left = monitor ? Math.max(0, Math.ceil((monitor.end - Date.now()) / 1000)) : 0;
  el('monitorStart').textContent = monitor ? 'Stop' : 'Start watching';
  el('monitorStatus').textContent = monitor ? `Press some keys… ${left} s` : '';
}

async function startMonitor() {
  if (!device || !device.opened) return showStatus('remapStatus', 'Connect to the device first.', true);

  stopCapture();
  stopMonitor();
  monitor = {
    end: Date.now() + MONITOR_MS,
    timer: setInterval(() => (Date.now() >= monitor.end ? stopMonitor() : renderMonitor()), 500),
    renew: setInterval(() => sendReport(captureMsg, [2]), MONITOR_RENEW_MS), /* It times out like a capture */
  };
  monitorLine(`--- watching, ${navigator.userAgent}`);
  renderMonitor();
  await sendReport(captureMsg, [2]);
}

function stopMonitor() {
  if (!monitor) return;
  clearInterval(monitor.timer);
  clearInterval(monitor.renew);
  monitor = null;
  monitorLine('--- stopped');
  sendReport(captureMsg, [0]);
  renderMonitor();
}

el('monitorStart').addEventListener('click', () => (monitor ? stopMonitor() : startMonitor()));
el('monitorCopy').addEventListener('click', async () => {
  await navigator.clipboard.writeText(monitorLines.join('\n')).catch(() => {});
});
window.addEventListener('keydown', monitorKey, true);
window.addEventListener('keyup', monitorKey, true);
document.addEventListener('visibilitychange', () => document.hidden && stopMonitor());

/* -------------------------------------------------------------- Rendering */

function checkRemaps() {
  const errors = [], warnings = [];

  remaps.forEach((r, i) => {
    const name = comboName(r.from);
    if (isEmpty(r.from)) return errors.push(`Remap ${i + 1}: choose what to press.`);
    if (sameCombo(r.from, r.to)) errors.push(`${name} becomes itself.`);
    if (remaps.slice(0, i).some(o => sameCombo(o.from, r.from) && o.outputs & r.outputs)) errors.push(`${name} is there twice.`);

    if (HOTKEYS.some(([mods, key]) => (r.from.mods & mods) === mods && r.from.keys.includes(key)))
      warnings.push(`${name} is a DeskHopper hotkey, so it won't be remapped.`);
    if (r.from.buttons === 1 && !r.from.mods && !r.from.keys.length && !(r.to.buttons & 1))
      warnings.push('You won\'t be able to left click. To undo it, press Left Ctrl + Right Shift + C + O: it always works in config mode.');
  });
  return { errors, warnings };
}

const TRASH_ICON = '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M4 7h16M9 7V4h6v3M6 7l1 13h10l1-13M10 11v5M14 11v5"/></svg>';

function renderRemaps() {
  el('captureBanner').hidden = !capture;

  const option = (group, names, value) => `<optgroup label="${group}">${names.map(([k, n]) => `<option value="${value}${k}">${escapeHtml(n)}</option>`).join('')}</optgroup>`;
  const all = option('Modifiers', MODIFIERS.map((n, i) => [i, n]), 'm') + option('Mouse buttons', BUTTONS.map((n, i) => [i, n]), 'b')
    + option('Mouse wheel', Object.entries(KEY_NAMES).filter(([k]) => k >= 240), 'k') + option('Keys', Object.entries(KEY_NAMES).filter(([k]) => k < 240), 'k');

  const combo = (r, i, side) => {
    const active = capture && capture.remap === r && capture.side === side;
    return `<div class="remap-combo" data-side="${side}">
      <div class="remap-name">${active ? 'Press it now…' : escapeHtml(comboName(r[side])) || (side === 'to' ? 'Nothing' : '—')}</div>
      <button type="button" class="button" data-do="capture"${active ? ' disabled' : ''}>Press it</button>
      <select data-do="add" aria-label="Add a key"><option value="">Add…</option>${all}</select>
      ${isEmpty(r[side]) ? '' : '<button type="button" class="button button-clear" data-do="clear">Clear</button>'}</div>`;
  };

  const WHERE = [[3, 'Both outputs'], [1, `Only ${outName(0)}`], [2, `Only ${outName(1)}`]];
  const remove = i => `<button type="button" class="button button-clear button-icon" data-do="remove" aria-label="Remove remap ${i + 1}" title="Remove">${TRASH_ICON}</button>`;
  const line = (r, i) => `<div class="remap remap-line" data-i="${i}">
    <div class="remap-summary"><strong>${escapeHtml(comboName(r.from)) || '—'}</strong> <span class="remap-arrow">→</span> <strong>${escapeHtml(comboName(r.to)) || 'Nothing'}</strong></div>
    <div class="remap-where"><span class="hint">${WHERE.find(([v]) => v === r.outputs)?.[1] || ''}</span>
    <button type="button" class="button" data-do="edit">Edit</button>${remove(i)}</div></div>`;

  el('remapList').innerHTML = remaps.map((r, i) => r !== editing ? line(r, i) : `<div class="remap" data-i="${i}">
    ${combo(r, i, 'from')}<div class="remap-arrow">→</div>${combo(r, i, 'to')}
    <div class="remap-where"><select data-do="outputs" aria-label="Where">${WHERE
      .map(([v, n]) => `<option value="${v}"${v === r.outputs ? ' selected' : ''}>${n}</option>`).join('')}</select>
    <button type="button" class="button" data-do="done">Done</button>${remove(i)}</div></div>`).join('');

  const { errors, warnings } = checkRemaps();
  el('remapWarnings').innerHTML = [...errors, ...warnings].map(w => `<p class="error">${escapeHtml(w)}</p>`).join('');
  el('remapSave').disabled = errors.length > 0;
  el('remapSave').title = errors[0] || '';
  el('remapAdd').disabled = remaps.length >= KEYMAP.maxRules;
}

/* ------------------------------------------------------------ Interaction */

function remapAt(target) {
  return [remaps[target.closest('.remap')?.dataset.i], target.closest('.remap-combo')?.dataset.side];
}

el('remapList').addEventListener('click', event => {
  const [remap, side] = remapAt(event.target), action = event.target.closest('[data-do]')?.dataset.do;
  if (action === 'capture') return startCapture(remap, side);
  if (action === 'edit' || action === 'done') stopCapture(), editing = action === 'edit' ? remap : null;
  else if (action === 'clear') remap[side] = emptyCombo();
  else if (action === 'remove') remaps = remaps.filter(r => r !== remap);
  else return;
  renderRemaps();
});

el('remapList').addEventListener('change', event => {
  const [remap, side] = remapAt(event.target), value = event.target.value, n = Number(value.slice(1));
  if (event.target.dataset.do === 'outputs') remap.outputs = Number(value);
  else if (value[0] === 'm') remap[side].mods |= 1 << n;
  else if (value[0] === 'b') remap[side].buttons |= 1 << n;
  else if (value[0] === 'k' && !remap[side].keys.includes(n) && remap[side].keys.length < KEYMAP.maxKeys) remap[side].keys.push(n);
  renderRemaps();
});

el('remapAdd').addEventListener('click', () => {
  stopCapture();
  remaps.push(editing = { from: emptyCombo(), to: emptyCombo(), outputs: 3 });
  renderRemaps();
});

el('remapExport').addEventListener('click', () => {
  const link = document.createElement('a');
  link.href = URL.createObjectURL(new Blob([exportRemaps(remaps)], { type: 'application/json' }));
  link.download = 'deskhopper-remaps.json';
  link.click();
  setTimeout(() => URL.revokeObjectURL(link.href), 1000);
});

/* The JSON is pasted, or read from a file, into a dialog that checks it before adding it */
function importError(text) {
  try { importRemaps(text); return ''; } catch (error) {
    return error instanceof SyntaxError ? 'It is not JSON.' : error.message;
  }
}

function openImport(text = '') {
  el('tabRemaps').click();
  el('importText').value = text;
  checkImport();
  el('importDialog').showModal();
  el('importText').focus();
}

function checkImport() {
  const text = el('importText').value.trim();
  el('importError').textContent = text && importError(text);
  el('importAdd').disabled = !text || !!el('importError').textContent;
}

el('remapImport').addEventListener('click', () => openImport());
el('importText').addEventListener('input', checkImport);
el('importChoose').addEventListener('click', () => el('remapFile').click());
el('remapFile').addEventListener('change', async event => {
  const file = event.target.files[0];
  event.target.value = '';
  if (file) el('importText').value = await file.text(), checkImport();
});
el('importDialog').addEventListener('close', () => {
  if (el('importDialog').returnValue === 'add') addImported(el('importText').value);
  el('importDialog').returnValue = '';
});

/* Pasting remaps anywhere on the page, but not in a field, opens the dialog with them */
document.addEventListener('paste', event => {
  if (event.target.closest?.('input, textarea, select, [contenteditable]') || document.querySelector('dialog[open]')) return;
  const text = event.clipboardData?.getData('text/plain').trim();
  if (!text) return;
  event.preventDefault();
  if (importError(text)) showToast('That is not a list of remaps. Use the JSON from Export.');
  else openImport(text);
});

/* Adds them after the ones there are, the same one twice is skipped. Nothing is saved until Save. */
function addImported(text) {
  let list;
  try { list = importRemaps(text); } catch (error) {
    return showStatus('remapStatus', `Could not import it: ${error instanceof SyntaxError ? 'it is not JSON.' : error.message}`, true);
  }
  const same = (a, b) => sameCombo(a.from, b.from) && sameCombo(a.to, b.to) && a.outputs === b.outputs;
  const added = list.filter((r, i) => !remaps.some(o => same(o, r)) && !list.slice(0, i).some(o => same(o, r)));
  if (remaps.length + added.length > KEYMAP.maxRules) return showStatus('remapStatus', `Up to ${KEYMAP.maxRules} remaps.`, true);

  stopCapture();
  editing = null;
  remaps.push(...added);
  renderRemaps();
  showStatus('remapStatus', added.length ? `Added ${added.length}, save them to keep them.` : 'They were all there already.');
}

el('remapSave').addEventListener('click', () => writeBlock(BLOCK.keymap, encodeRemaps(remaps), 'remapStatus'));
