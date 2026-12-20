/* =============================================================================
 *  Settings: the key/value fields of src/protocol.c (api_field_map), the page's
 *  sections, and connecting, reading and saving everything.
 * ===========================================================================*/

/* Fields that have no input of their own: live status and the legacy screen settings,
   which the layout sets (screen count, position and OS per output). */
const HIDDEN_FIELDS = {
  0: 'uint8', 1: 'int16', 2: 'int16',
  11: 'uint32', 16: 'uint8', 17: 'uint8',
  41: 'uint32', 46: 'uint8', 47: 'uint8',
};
const KEY = { A: { count: 11, os: 16, pos: 17 }, B: { count: 41, os: 46, pos: 47 } };
const SIZES = { uint8: 1, int8: 1, uint16: 2, int16: 2, uint32: 4, int32: 4, uint64: 7 };

const device = { values: {} }; /* last values read from (or saved to) the DeskHop, by key */

const inputOf = key => $(`.api[data-key="${key}"]`);
const scaleOf = el => Number(el.dataset.scale) || 1;

function readNumber(data, type) {
  const v = new DataView(data.buffer, data.byteOffset + 1);
  switch (type) {
    case 'uint8': return v.getUint8(0);
    case 'int8': return v.getInt8(0);
    case 'uint16': return v.getUint16(0, true);
    case 'int16': return v.getInt16(0, true);
    case 'uint32': return v.getUint32(0, true);
    case 'int32': return v.getInt32(0, true);
    case 'uint64': return Array.from(data.slice(1, 8)).reduceRight((n, b) => n * 256 + b, 0);
  }
}

function writeNumber(key, type, value) {
  const bytes = new Uint8Array(8), v = new DataView(bytes.buffer);
  bytes[0] = key;
  value = Math.round(Number(value) || 0);
  switch (type) {
    case 'uint8': case 'int8': v.setUint8(1, value & 0xff); break;
    case 'uint16': case 'int16': v.setUint16(1, value & 0xffff, true); break;
    case 'uint32': case 'int32': v.setUint32(1, value >>> 0, true); break;
    case 'uint64': for (let i = 1; i < 8; i++) { bytes[i] = value % 256; value = Math.floor(value / 256); } break;
  }
  return bytes;
}

/* Raw device value <-> what the input shows */
function showValue(el, raw) {
  const value = raw / scaleOf(el);
  if (el.type === 'checkbox') el.checked = !!value;
  else if (el.hasAttribute('data-fw-ver')) el.value = `v${Math.floor((value - 100) / 1000)}.${(value - 100) % 1000}`;
  else if (el.hasAttribute('data-hex')) el.value = (value >>> 0).toString(16);
  else el.value = value;
  el.dataset.fetched = inputValue(el);
  el.classList.remove('changed');
  showRange(el);
}
const inputValue = el => el.type === 'checkbox' ? (el.checked ? 1 : 0) : el.value;
const showRange = el => { const out = el.parentElement.querySelector('output'); if (out) out.textContent = el.value; };
const isChanged = el => !el.readOnly && el.value !== '' && String(inputValue(el)) !== el.dataset.fetched;

$hid.on(PKT.getVal, data => {
  const key = data[0], el = inputOf(key);
  const type = el ? el.dataset.type : HIDDEN_FIELDS[key];
  if (!type) return;
  const raw = readNumber(data, type);
  device.values[key] = raw;
  if (el) showValue(el, raw);
  liveValue(key, raw);
});

document.addEventListener('input', event => {
  const el = event.target;
  if (!el.classList.contains('api')) return;
  showRange(el);
  el.classList.toggle('changed', isChanged(el));
});

/* =============================================================================
 *  Connect, read, save
 * ===========================================================================*/
function setConnected(on) {
  document.body.classList.toggle('connected', on);
  $('#connectBtn').disabled = on;
  const fw = inputOf(78);
  $('#status').textContent = on ? `Connected${fw && fw.value ? ' · firmware ' + fw.value : ''}` : 'Not connected';
  if (!on && ui.mode === 'live') setMode('edit');
}

async function connectAndRead() {
  await $hid.connect();
  setConnected(true);
  $logs.success('Connected to the DeskHop');
  await readAll();
}

if ('hid' in navigator)
  navigator.hid.addEventListener('disconnect', event => {
    if (event.device !== $hid.device) return;
    $hid.device = null;
    setConnected(false);
    $logs.info('The DeskHop disconnected (config mode ended?)');
  });
else $('#noHid').hidden = false;

async function readAll() {
  device.values = {};
  await $hid.send(PKT.getAll);
  await sleep(400); /* the answers arrive as getVal messages, handled above */

  for (const c of COMPUTERS)
    legacy[c] = {
      screen_count: device.values[KEY[c].count] || 1,
      pos: device.values[KEY[c].pos] || (c === 'A' ? 2 : 1),
      os: device.values[KEY[c].os] || 255,
    };
  const os = { A: legacy.A.os, B: legacy.B.os };

  let stored = null;
  try { stored = decodeLayout(await $hid.readLayout(), os); }
  catch { $logs.info('This firmware does not keep a display layout; starting from its screen settings.'); }

  L = stored || fromLegacy(legacy);
  ui.selected = ui.cursor = ui.cursorMon = null;
  renderAll();
  setConnected(true);
  $logs.success(stored ? `Read the settings and the display layout (${L.monitors.length} displays, ${L.profiles.length} profiles)`
    : 'Read the settings');
}

/* Until the mouse logic uses the layout (phase 3), keep the legacy settings in step with
   the active profile: OS, how many displays and on which side of the other computer. */
function legacyFromLayout() {
  const p = profile(), A = analyze(p), out = {};
  const sideOfA = A.cross.find(e => e.axis === 'h');
  for (const c of COMPUTERS) {
    const count = L.monitors.filter(m => ownerOf(m.id, p) === c).length;
    out[KEY[c].os] = L.computers[c].os;
    out[KEY[c].count] = Math.min(Math.max(count, 1), LIMITS.perComputer);
    /* Only a left/right crossing says which side each one is on */
    if (sideOfA) out[KEY[c].pos] = ownerOf(sideOfA.to.id, p) === c ? 2 : 1;
  }
  return out;
}

async function saveAll() {
  if (!$hid.connected) throw new Error('Connect the DeskHop first.');
  const problems = layoutProblems(L);
  if (problems.length) throw new Error(`Not saved. Fix the display layout first: ${problems.join(' ')}`);

  let sent = 0;
  for (const el of $$('.api')) {
    if (!isChanged(el)) continue;
    await $hid.send(PKT.setVal, writeNumber(Number(el.dataset.key), el.dataset.type, Number(inputValue(el)) * scaleOf(el)), true);
    el.dataset.fetched = inputValue(el);
    el.classList.remove('changed');
    sent++;
  }

  for (const [key, value] of Object.entries(legacyFromLayout())) {
    if (device.values[key] === value) continue;
    await $hid.send(PKT.setVal, writeNumber(Number(key), HIDDEN_FIELDS[key], value), true);
    device.values[key] = value;
  }

  await $hid.writeLayout(encodeLayout(L));
  await $hid.send(PKT.saveConfig, [], true);
  $logs.success(`Saved to both boards: the display layout${sent ? ` and ${sent} setting${sent > 1 ? 's' : ''}` : ''}`);
}

async function wipeConfig() {
  await $hid.send(PKT.wipeConfig, [], true);
  $logs.info('Settings erased on both boards');
  await sleep(300);
  await readAll();
}

/* =============================================================================
 *  Page sections
 * ===========================================================================*/
$('#nav').on('click', event => {
  const b = event.target.closest('[data-sec]');
  if (!b) return;
  $$('#nav button').forEach(x => x.attr('aria-selected', String(x === b)));
  $('#sec-displays').hidden = b.dataset.sec !== 'displays';
  $$('.settings').forEach(s => s.hidden = s.id !== `sec-${b.dataset.sec}`);
  if (b.dataset.sec === 'displays') renderDesk();
});

$$('.show-advanced').forEach(cb => cb.on('change', () => cb.closest('.settings').classList.toggle('show-adv', cb.checked)));

window.addEventListener('beforeunload', event => {
  if ($$('.api').some(isChanged)) event.preventDefault();
});

/* The "More" menu closes once something is chosen, or on a click elsewhere */
document.addEventListener('click', event => {
  const menu = $('.menu');
  if (menu.open && (!menu.contains(event.target) || event.target.closest('.menu > div button'))) menu.open = false;
});
