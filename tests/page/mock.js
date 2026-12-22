/* A pair of simulated boards behind navigator.hid */
(() => {
  const vals = {
    0: 0,
    11: 1,
    12: 16,
    13: 28,
    14: 0,
    15: 32767,
    16: 2,
    17: 1,
    18: 0,
    19: 0,
    20: 0,
    21: 240000000,
    22: 0,
    41: 2,
    42: 16,
    43: 28,
    44: 0,
    45: 32767,
    46: 2,
    47: 2,
    48: 0,
    49: 0,
    50: 0,
    51: 240000000,
    52: 0,
    70: 8,
    71: 0,
    72: 0,
    73: 0,
    74: 57,
    75: 1,
    76: 0,
    77: 0,
    78: undefined, // Same as the page, see below
    79: 0x72a1,
    80: 1,
    81: 0,
    83: 0,
    84: 0,
    85: 1,
    86: 0,
    87: 0,
    88: 0,
    89: 0,
    90: 5,
    91: 5,
    92: 0,
    93: 1,
    94: 3,
    95: 0
  };
  const crc = b => {
    let c = ~0;
    for (const x of b) {
      c ^= x;
      for (let i = 0; i < 8; i++) c = (c >>> 1) ^ (0xEDB88320 & -(c & 1));
    }
    return ~c >>> 0;
  };
  const boards = [0, 1].map(() => ({st: new Uint8Array(252), cur: [null, null, null, null, null]}));
  window.__boards = boards;
  window.__sent = 0;
  window.__deaf = false;
  window.__bad = 0;
  window.__cap = null;
  window.__me = 0;
  let cb;
  const emit = (type, data) => {
    const r = new Uint8Array(12);
    r.set([0xaa, 0x55, type, ...data]);
    setTimeout(() => cb({data: new DataView(r.buffer)}), 1);
  };
  const u32 = v => [v & 255, (v >>> 8) & 255, (v >>> 16) & 255, (v >>> 24) & 255];
  /* Outside config mode nothing works until __shifts() */
  window.__open = false;
  window.__asked = 0;
  window.__refused = 0;
  window.__vals = vals;
  window.__shifts = () => {
    window.__open = true;
    emit(32, [1]);
  };
  window.__expire = () => {
    window.__open = false;
    emit(32, [0]);
  };
  /* cur: 0 is profile 1, 1 the remaps, and 2 to 4 the other profiles */
  const slot = (x, p) => x === 0 && p ? p + 1 : x;
  const stored = () => [0, 1, 2, 3].reduce((m, p) => m | (boards[window.__me].cur[slot(0, p)] ? 1 << p : 0), 0);
  window.__use = p => {
    if (!(stored() >> p & 1)) return;
    vals[87] = p;
    emit(33, [p, stored()]);
  };
  /* What is on GitHub: a made up firmware, with the version it's asked to have */
  window.__publish = async (version, number, damage) => {
    const image = new Uint8Array(262144), view = new DataView(image.buffer);
    for (let i = 0; i < 258048; i++) image[i] = (i >> 8) % 2 ? i * 7 + (i >> 8) : 0;
    view.setUint32(258048, 0xf00d, true);
    view.setUint16(258052, number, true);
    view.setUint32(258054, crc(image.subarray(0, 258048)), true);
    const file = new Uint8Array(524288);
    for (let i = 0; i < 1024; i++) file.set(image.subarray(i * 256, i * 256 + 256), i * 512 + 32);
    const sha256 = [...new Uint8Array(await crypto.subtle.digest('SHA-256', file))].map(b => b.toString(16).padStart(2, '0')).join('');
    if (damage) file[1000] ^= 1;
    window.__image = image;
    window.__fetched = [];
    window.fetch = async url => {
      window.__fetched.push(url);
      return new Response(url.endsWith('latest.json') ? JSON.stringify({version, number, sha256, file: 'deskhopper.uf2'}) : file);
    };
  };
  window.fetch = async () => { throw Error('offline'); };
  const up = window.__up = {step: 0, got: new Uint8Array(262144), at: 0, stopAt: 0, notNewer: false};
  const upSay = s => emit(34, [s, 0, 0, 0, ...u32(up.at)]);
  window.__upConfirm = () => up.step === 2 && upSay(up.step = 3);
  window.__upExpire = () => upSay(up.step = 0);
  function update(type, d) {
    if (type === 34 && d[0] === 0) return up.step && upSay(up.step = 0);
    if (type === 34 && d[0] === 1) return up.at = 0, upSay(up.step = 1);
    if (type === 34 && d[0] === 3) {
      if (up.step === 1) up.step = up.notNewer ? 6 : up.at === 262144 && up.got.every((b, i) => b === window.__image[i]) ? 2 : 5;
      if (up.step === 2 && dev.productId === 0x107c) setTimeout(() => window.__upConfirm(), 20);
      return upSay(up.step);
    }
    if (up.step !== 1 || up.stopAt && up.at >= up.stopAt) return;
    up.got.set(type === 35 ? d : new Uint8Array(256), up.at);
    up.at += type === 35 ? 8 : 256;
    if (up.at % 4096 === 0) upSay(1);
  }
  function handle(n, type, d) {
    const b = boards[n];
    if (type === 32) {
      if (d[0]) window.__asked++;
      if (!d[0]) window.__open = false;
      if (d[0] && (window.__open || dev.productId === 0x107c)) emit(32, [1]);
      return;
    }
    if (dev.productId !== 0x107c && !window.__open) return void window.__refused++;
    if (type === 34 || type === 35) return n === window.__me && update(type, d);
    if (type === 33 && n === window.__me) window.__use(d[0]);
    if (type === 22) {
      vals[78] ??= PAGE_VERSION;
      vals[88] = stored();
      vals[86] = window.__me;
      vals[85] = window.__me ? 0 : 1;
    }
    if (type === 10) window.__wiped = (window.__wiped || 0) + 1;
    if (type === 19) window.__reboots = (window.__reboots || 0) + 1;
    if (type === 20 && d[0] in vals) emit(20, [d[0], ...u32(vals[d[0]])]);
    if (type === 22)
      for (const k in vals) emit(20, [Number(k), ...u32(vals[k])]);
    if (type === 21) (window.__set ||= [{}, {}])[n][d[0]] = d[1] | d[2] << 8 | d[3] << 16 | d[4] << 24;
    if (type === 26) b.st.set(d.slice(1, 7), (d[0] & 63) * 6);
    const ch = d[0] & 63, at = slot(d[0] >> 6, d[1]),
          stat = (x, p, s) => emit(29, [x | p << 4, s, n, ...(b.cur[slot(x, p)] ? b.cur[slot(x, p)].slice(248) : [0, 0, 0, 0])]);
    if (type === 27 && ch === 63) stat(d[0] >> 6, d[1], b.cur[at] ? 0 : 1);
    if (type === 27 && ch < 42) emit(27, [d[0], ...(b.cur[at] ? b.cur[at].subarray(ch * 6, ch * 6 + 6) : new Uint8Array(6))]);
    if (type === 28) {
      const x = d[0], v = new DataView(b.st.buffer), c = v.getUint32(248, true);
      let s = v.getUint32(0, true) !== [0x54554F4C, 0x50414D4B][x] ? 2 : c !== crc(b.st.subarray(0, 248)) ? 3 : b.st[5] ? 0 : 1;
      if (s === 0) b.cur[slot(x, d[1])] = b.st.slice();
      if (s === 1) b.cur[slot(x, d[1])] = null;
      if (x === 0 && n === window.__me && stored() && !(stored() >> vals[87] & 1)) vals[87] = Math.log2(stored() & -stored());
      stat(x, d[1], s);
    }
    if (type === 30) window.__cap = d[0];
    if (type === 37) (window.__cursor ||= [0, 0])[n]++;
  }
  const dev = window.__dev = {
    opened: false,
    productId: 0x107c,
    collections: [{usagePage: 0xff00, usage: 0x10}],
    async close() {
      this.opened = false;
    },
    async open() {
      this.opened = true;
    },
    addEventListener(t, f) {
      cb = f;
    },
    async sendReport(id, r) {
      window.__sent++;
      if (id !== 6 || r.length !== 12) window.__bad++;
      let x = 0;
      for (let i = 3; i < 11; i++) x ^= r[i];
      if (x !== r[11]) window.__bad++;
      if (r[2] === 23) {
        if (!window.__deaf) handle(1 - window.__me, r[3], r.slice(4, 11));
      } else
        handle(window.__me, r[2], r.slice(3, 11));
    }
  };
  window.__press = (m, b, ...k) => emit(30, [m, b, ...k, ...Array(6 - k.length).fill(0)]);
  window.__cursorAt = (o, m, x, y) => emit(38, [o, m, x & 255, x >> 8, y & 255, y >> 8, 0, 0]);
  window.__sentOut = (m, b, ...k) => emit(36, [m, b, ...k, ...Array(6 - k.length).fill(0)]);
  Object.defineProperty(navigator, 'hid', {
    value: {
      requestDevice: async o => (window.__filters = o.filters, window.__none ? [] : [dev]),
      addEventListener(t, f) {
        window.__unplug = () => {
          dev.opened = false;
          f({device: dev});
        };
      }
    }
  });
})();
