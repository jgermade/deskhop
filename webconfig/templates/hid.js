/* =============================================================================
 *  $hid: talks to the DeskHop over WebHID (the counterpart of mini.js' $http).
 *
 *  Every message is a 12-byte report: AA 55, type, 8 data bytes, XOR of the data.
 *  A proxied message (type 23) carries another type and 7 data bytes, which the
 *  board passes on to the other board over the serial link.
 * ===========================================================================*/
const PKT = {
  fwUpgrade: 4, flashLed: 9, wipeConfig: 10, saveConfig: 18, reboot: 19,
  getVal: 20, setVal: 21, getAll: 22, proxy: 23,
  readLayout: 26, writeLayout: 27, commitLayout: 28, layoutResult: 29,
};
const REPORT_ID = 6;

function makeReport(type, payload = [], proxy = false) {
  const r = new Uint8Array(12);
  r.set([0xaa, 0x55]);
  if (proxy) { r[2] = PKT.proxy; r[3] = type; r.set(Array.from(payload).slice(0, 7), 4); }
  else { r[2] = type; r.set(Array.from(payload).slice(0, 8), 3); }
  r[11] = r.slice(3, 11).reduce((a, b) => a ^ b, 0);
  return r;
}

const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));

const $hid = {
  device: null,
  waiters: [],
  listeners: {},

  get connected() { return !!(this.device && this.device.opened); },

  on(type, fn) { (this.listeners[type] = this.listeners[type] || []).push(fn); },
  emit(type, ...args) { (this.listeners[type] || []).forEach(fn => fn(...args)); },

  async connect() {
    if (!('hid' in navigator))
      throw new Error('This browser has no WebHID. Use Chrome, Edge or Brave.');
    const [device] = await navigator.hid.requestDevice({
      filters: [{ vendorId: 0x2e8a, productId: 0x107c, usagePage: 0xff00, usage: 0x10 }],
    });
    if (!device)
      throw new Error('No DeskHop chosen. Is it in config mode? (Left Ctrl + Right Shift + C + O)');
    if (!device.opened) await device.open();
    this.device = device;
    device.addEventListener('inputreport', event => this.onReport(event));
    this.emit('connect');
  },

  onReport(event) {
    const d = new Uint8Array(event.data.buffer, event.data.byteOffset, event.data.byteLength);
    const type = d[2], data = d.slice(3, 11);
    this.waiters = this.waiters.filter(w => {
      if (w.type !== type || !w.match(data)) return true;
      w.resolve(data);
      return false;
    });
    this.emit(type, data, new DataView(data.buffer));
  },

  async send(type, payload = [], both = false) {
    if (!this.connected) throw new Error('Not connected to a DeskHop.');
    /* The other board first, in case this one reboots on it */
    if (both) await this.device.sendReport(REPORT_ID, makeReport(type, payload, true));
    await this.device.sendReport(REPORT_ID, makeReport(type, payload));
  },

  wait(type, match = () => true, ms = 500) {
    return new Promise((resolve, reject) => {
      const w = { type, match, resolve };
      this.waiters.push(w);
      setTimeout(() => {
        if (!this.waiters.includes(w)) return;
        this.waiters = this.waiters.filter(x => x !== w);
        reject(new Error('The DeskHop did not answer.'));
      }, ms);
    });
  },

  async request(type, payload, match, tries = 3) {
    for (let i = 1; ; i++) {
      const answer = this.wait(type, match);
      await this.send(type, payload);
      try { return await answer; } catch (error) { if (i >= tries) throw error; }
    }
  },

  /* All settings: the board answers with one getVal message per field */
  readValues(onValue) {
    this.on(PKT.getVal, onValue);
    return this.send(PKT.getAll);
  },

  async readLayout() {
    const bytes = new Uint8Array(LAYOUT_SIZE);
    const words = LAYOUT_SIZE / 4, batch = 15;
    for (let first = 0; first < words; first += batch) {
      const idxs = [];
      for (let i = first; i < Math.min(first + batch, words); i++) idxs.push(i);
      const answers = idxs.map(i => this.wait(PKT.readLayout, d => d[0] === i).catch(() => null));
      for (const i of idxs) await this.send(PKT.readLayout, [i]);
      const got = await Promise.all(answers);
      for (let k = 0; k < idxs.length; k++) {
        const i = idxs[k];
        const d = got[k] || await this.request(PKT.readLayout, [i], x => x[0] === i);
        bytes.set(d.slice(1, 5), i * 4);
      }
    }
    return bytes;
  },

  /* Writes the layout to both boards, then commits it. Throws with what is wrong. */
  async writeLayout(bytes) {
    for (let i = 0; i < LAYOUT_SIZE / 4; i++) {
      await this.send(PKT.writeLayout, [i, ...bytes.slice(i * 4, i * 4 + 4)], true);
      if (i % 16 === 15) await sleep(5); /* let the serial link keep up */
    }
    const other = this.wait(PKT.layoutResult, () => true, 1500).catch(() => null);
    const local = this.wait(PKT.commitLayout, () => true, 1500);
    await this.send(PKT.commitLayout, [], true);
    const [mine, theirs] = await Promise.all([local, other]);
    if (mine[0]) throw new Error(`The DeskHop refused the layout: ${layoutError(mine)}`);
    if (!theirs) $logs.error('The other board did not confirm the layout. Is it connected? Save again to retry.');
    else if (theirs[0]) throw new Error(`The other board refused the layout: ${layoutError(theirs)}`);
  },
};

/* =============================================================================
 *  layout_t (src/include/layout.h), byte for byte, little endian
 * ===========================================================================*/
const LAYOUT_SIZE = 480;
const LAYOUT_MAGIC = 0x4C41594F, LAYOUT_VERSION = 1;
const OFF = { displays: 12, profiles: 76, profile: 60, displayName: 316, outputName: 444, checksum: 476 };
const NAME_LEN = 16, OWNER_NONE = 0xFF, NO_DISPLAY = 0xFF;

const CRC_TABLE = Array.from({ length: 256 }, (_, n) => {
  for (let k = 0; k < 8; k++) n = n & 1 ? 0xEDB88320 ^ (n >>> 1) : n >>> 1;
  return n >>> 0;
});
const crc32 = bytes => ~bytes.reduce((c, b) => CRC_TABLE[(c ^ b) & 0xff] ^ (c >>> 8), ~0) >>> 0;

function putName(bytes, offset, name) {
  let b = new TextEncoder().encode(name || '');
  /* Up to 15 bytes, without cutting a character in half */
  while (b.length > NAME_LEN - 1) b = new TextEncoder().encode(name = name.slice(0, -1));
  bytes.set(b, offset);
}
const getName = (bytes, offset) => {
  const b = bytes.slice(offset, offset + NAME_LEN);
  return new TextDecoder().decode(b.slice(0, b.indexOf(0) < 0 ? NAME_LEN : b.indexOf(0)));
};

const LAYOUT_ERRORS = {
  1: () => 'it is not a layout this firmware understands',
  2: () => 'it arrived damaged (checksum); try again',
  3: () => 'too many displays or profiles',
  4: d => `display ${d + 1} is too small, too big or too far away`,
  5: d => `display ${d + 1} overlaps another one`,
  6: d => `profile ${d + 1} gives a display to an unknown computer`,
  7: d => `profile ${d + 1} gives more than 4 displays to one computer`,
  8: d => `a resolution in profile ${d + 1} is missing or out of range`,
  9: d => `the main display in profile ${d + 1} is not right`,
  10: d => `profile ${d + 1} repeats another profile's shortcut`,
  11: () => 'a name is too long',
};
const layoutError = data => (LAYOUT_ERRORS[data[0]] || (() => `error ${data[0]}`))(data[1]);

/* Desk centimetres to millimetres by edges, so displays that touch still touch */
const mm = cm => Math.round(cm * 10);

function encodeLayout(L) {
  const bytes = new Uint8Array(LAYOUT_SIZE), v = new DataView(bytes.buffer);
  v.setUint32(0, LAYOUT_MAGIC, true);
  v.setUint16(4, LAYOUT_VERSION, true);
  v.setUint8(6, L.monitors.length);
  v.setUint8(7, L.profiles.length);
  v.setUint8(8, L.active);

  L.monitors.forEach((m, i) => {
    const r = rect(m), o = OFF.displays + i * 8;
    const x = mm(r.x), y = mm(r.y);
    v.setInt16(o, x, true);
    v.setInt16(o + 2, y, true);
    v.setUint16(o + 4, mm(r.x + r.w) - x, true);
    v.setUint16(o + 6, mm(r.y + r.h) - y, true);
    putName(bytes, OFF.displayName + i * NAME_LEN, m.name);
  });

  L.profiles.forEach((p, pi) => {
    const o = OFF.profiles + pi * OFF.profile, A = analyze(p);
    bytes.fill(OWNER_NONE, o + 32, o + 40);
    L.monitors.forEach((m, i) => {
      const [w, h] = ptsOf(m, p);
      v.setUint16(o + i * 4, w, true);
      v.setUint16(o + i * 4 + 2, h, true);
      bytes[o + 32 + i] = COMPUTERS.indexOf(ownerOf(m.id, p));
    });
    COMPUTERS.forEach((c, ci) => {
      const i = L.monitors.findIndex(m => m.id === A.main[c]);
      bytes[o + 40 + ci] = i < 0 ? NO_DISPLAY : i;
    });
    bytes[o + 42] = p.hotkey || 0;
    putName(bytes, o + 44, p.name);
  });

  COMPUTERS.forEach((c, ci) => putName(bytes, OFF.outputName + ci * NAME_LEN, L.computers[c].name));
  v.setUint32(OFF.checksum, crc32(bytes.slice(0, OFF.checksum)), true);
  return bytes;
}

/* Returns null when the bytes are not a layout (e.g. firmware without layout support) */
function decodeLayout(bytes, os) {
  const v = new DataView(bytes.buffer);
  if (v.getUint32(0, true) !== LAYOUT_MAGIC || v.getUint16(4, true) !== LAYOUT_VERSION ||
      v.getUint32(OFF.checksum, true) !== crc32(bytes.slice(0, OFF.checksum)))
    return null;

  const n = bytes[6], np = bytes[7];
  const monitors = [];
  for (let i = 0; i < n; i++) {
    const o = OFF.displays + i * 8;
    const w = v.getUint16(o + 4, true) / 10, h = v.getUint16(o + 6, true) / 10;
    monitors.push({
      id: `d${i}`, name: getName(bytes, OFF.displayName + i * NAME_LEN),
      diag: Math.hypot(w, h) / 2.54, ar: w / h,
      x: v.getInt16(o, true) / 10, y: v.getInt16(o + 2, true) / 10,
    });
  }

  const profiles = [];
  for (let pi = 0; pi < np; pi++) {
    const o = OFF.profiles + pi * OFF.profile, p = { name: getName(bytes, o + 44), hotkey: bytes[o + 42], owner: {}, main: {}, res: {} };
    monitors.forEach((m, i) => {
      const owner = bytes[o + 32 + i];
      if (owner === OWNER_NONE) return;
      p.owner[m.id] = COMPUTERS[owner];
      p.res[m.id] = [v.getUint16(o + i * 4, true), v.getUint16(o + i * 4 + 2, true)];
    });
    COMPUTERS.forEach((c, ci) => { const i = bytes[o + 40 + ci]; if (i < n) p.main[c] = monitors[i].id; });
    profiles.push(p);
  }

  const computers = {};
  COMPUTERS.forEach((c, ci) => computers[c] = { name: getName(bytes, OFF.outputName + ci * NAME_LEN), os: os[c] });
  return { computers, monitors, profiles, active: Math.min(bytes[8], np - 1) };
}

/* What the firmware would refuse, said before sending (same rules as layout_validate) */
function layoutProblems(L) {
  const out = [];
  if (!L.monitors.length) out.push('Add at least one display.');
  if (L.monitors.length > LIMITS.displays) out.push(`At most ${LIMITS.displays} displays.`);
  if (L.profiles.length > LIMITS.profiles) out.push(`At most ${LIMITS.profiles} profiles.`);
  for (let i = 0; i < L.monitors.length; i++) {
    const m = L.monitors[i], r = rect(m);
    if (r.w < 5 || r.h < 5 || r.w > 300 || r.h > 300) out.push(`${m.name}: the size is out of range.`);
    if (Math.abs(r.x) > 990 || Math.abs(r.y) > 990 || Math.abs(r.x + r.w) > 990 || Math.abs(r.y + r.h) > 990)
      out.push(`${m.name} is too far from the others.`);
    for (let j = 0; j < i; j++)
      if (overlaps(m, L.monitors[j])) out.push(`${m.name} and ${L.monitors[j].name} overlap.`);
  }
  L.profiles.forEach((p, i) => {
    for (const c of COMPUTERS) {
      const count = L.monitors.filter(m => ownerOf(m.id, p) === c).length;
      if (count > LIMITS.perComputer) out.push(`“${p.name}”: ${cname(c)} has more than ${LIMITS.perComputer} displays.`);
    }
    if (p.hotkey && L.profiles.slice(0, i).some(q => q.hotkey === p.hotkey))
      out.push(`“${p.name}” uses the same shortcut as another profile.`);
    for (const m of L.monitors) {
      const [w, h] = ptsOf(m, p);
      if (w < 200 || h < 200 || w > 16384 || h > 16384) out.push(`“${p.name}”: ${m.name}'s resolution is out of range.`);
    }
  });
  return out;
}
