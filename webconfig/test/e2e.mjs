// End-to-end test of the config page against a simulated DeskHop.
// The simulated boards validate layouts with the firmware's own C code (test/layout_tool).
//   make -C test tool && node webconfig/test/e2e.mjs [config.htm|config-unpacked.htm] [screenshot.png]
import { createRequire } from 'node:module';
import { execFileSync } from 'node:child_process';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const require = createRequire(import.meta.url);
const { chromium } = require('playwright');

const here = path.dirname(fileURLToPath(import.meta.url));
const root = path.resolve(here, '../..');
const tool = path.join(root, 'test/build/layout_tool');
const page_file = path.join(root, 'webconfig', process.argv[2] || 'config.htm');
const shot = process.argv[3];

let failures = 0;
const check = (cond, what) => { console.log(`${cond ? 'ok  ' : 'FAIL'} ${what}`); if (!cond) failures++; };

const legacyHex = execFileSync(tool, ['legacy', '1', '2', '1', '1']).toString().trim();

/* Runs in the page before anything else: a fake navigator.hid with two boards */
function mock({ legacyHex }) {
  const hex2 = h => Uint8Array.from(h.match(/../g), b => parseInt(b, 16));
  /* Field sizes as in api_field_map (src/protocol.c) */
  const SIZE = { 0: 1, 1: 2, 2: 2, 3: 2, 70: 4, 71: 1, 72: 1, 73: 1, 74: 1, 75: 1, 76: 1, 77: 2, 78: 2, 79: 4, 80: 1, 81: 1, 82: 1, 83: 1, 84: 1 };
  for (const base of [10, 40]) Object.assign(SIZE, { [base]: 4, [base + 1]: 4, [base + 2]: 4, [base + 3]: 4, [base + 4]: 4, [base + 5]: 4,
    [base + 6]: 1, [base + 7]: 1, [base + 8]: 1, [base + 9]: 1, [base + 10]: 1, [base + 11]: 7, [base + 12]: 7 });
  const initial = { 0: 0, 1: 16000, 2: 8000, 3: 0, 70: 8, 71: 0, 72: 0, 73: 0, 74: 0x39, 75: 1, 76: 0, 77: 0, 78: 1100, 79: 0xdeadbeef,
    80: 1, 81: 0, 82: 0, 83: 0, 84: 0,
    10: 0, 11: 1, 12: 16, 13: 28, 14: 0, 15: 32767, 16: 2, 17: 2, 18: 0, 19: 0, 20: 0, 21: 240e6, 22: 0,
    40: 1, 41: 1, 42: 16, 43: 28, 44: 0, 45: 32767, 46: 1, 47: 1, 48: 0, 49: 0, 50: 0, 51: 240e6, 52: 0 };

  const sim = window.__sim = {
    values: { ...initial }, layout: hex2(legacyHex), otherLayout: hex2(legacyHex),
    staging: { local: new Uint8Array(480), other: new Uint8Array(480) },
    log: [], saved: { local: 0, other: 0 }, commits: [], noLayout: false,
  };
  const listeners = [];
  const respond = (type, data) => setTimeout(() => {
    const r = new Uint8Array(12); r.set([0xaa, 0x55, type]); r.set(data.slice(0, 8), 3);
    listeners.forEach(fn => fn({ data: new DataView(r.buffer) }));
  }, 1);
  const valueBytes = key => {
    const out = [key]; let v = sim.values[key];
    for (let i = 0; i < SIZE[key]; i++) { out.push(v % 256); v = Math.floor(v / 256); }
    return out;
  };

  async function handle(r) {
    let board = 'local', type = r[2], data = r.slice(3, 11);
    if (r.slice(3, 11).reduce((a, b) => a ^ b, 0) !== r[11]) throw new Error('bad checksum');
    if (type === 23) { board = 'other'; type = r[3]; data = r.slice(4, 11); }
    sim.log.push({ board, type, data: Array.from(data) });
    const local = board === 'local';
    switch (type) {
      case 22: if (local) for (const k of Object.keys(sim.values)) respond(20, valueBytes(Number(k))); break;
      case 20: if (local) respond(20, valueBytes(data[0])); break;
      case 21: {
        const key = data[0]; let v = 0;
        for (let i = SIZE[key]; i >= 1; i--) v = v * 256 + data[i];
        if (local) sim.values[key] = v;
        break;
      }
      case 26: if (local && !sim.noLayout && data[0] < 120) respond(26, [data[0], ...sim.layout.slice(data[0] * 4, data[0] * 4 + 4)]); break;
      case 27: if (data[0] < 120 && !sim.noLayout) sim.staging[board].set(data.slice(1, 5), data[0] * 4); break;
      case 28: {
        if (sim.noLayout) break;
        const staged = sim.staging[board];
        const [code, detail] = await window.validateLayout(Array.from(staged, b => b.toString(16).padStart(2, '0')).join(''));
        sim.commits.push({ board, code, detail });
        if (!code) local ? (sim.layout = staged.slice()) : (sim.otherLayout = staged.slice());
        respond(local ? 28 : 29, [code, detail]);
        break;
      }
      case 18: sim.saved[board]++; break;
    }
  }

  const device = {
    opened: false,
    async open() { this.opened = true; },
    addEventListener(type, fn) { if (type === 'inputreport') listeners.push(fn); },
    async sendReport(id, report) { if (id !== 6 || report.length !== 12) throw new Error('bad report'); await handle(report); },
  };
  Object.defineProperty(Navigator.prototype, 'hid', { configurable: true, get: () => ({
    requestDevice: async () => [device], addEventListener() {},
  }) });
}

const browser = await chromium.launch();
const page = await browser.newPage({ viewport: { width: 1360, height: 900 } });
const errors = [];
page.on('pageerror', e => errors.push(e.message));
page.on('dialog', d => d.accept());
await page.exposeFunction('validateLayout', hex =>
  execFileSync(tool, ['check'], { input: hex }).toString().trim().split(' ').map(Number));
await page.addInitScript(mock, { legacyHex });
await page.goto('file://' + page_file);
await page.waitForSelector('#desk .mon');

const log = () => page.$$eval('#log div', ds => ds.map(d => d.textContent));
const names = () => page.$$eval('#desk .mon .name', ns => ns.map(n => n.textContent));

/* 1. Connect and read: the board has the layout derived from legacy settings */
await page.click('#connectBtn');
await page.waitForFunction(() => document.body.classList.contains('connected'));
await page.waitForFunction(() => [...document.querySelectorAll('#log div')].some(d => d.textContent.startsWith('Read the settings')), null, { timeout: 10000 });
check(JSON.stringify(await names()) === '["A1","B1"]', 'reads the layout from the board (A1, B1)');
check(await page.$eval('[data-key="12"]', e => e.value) === '16', 'reads per-output settings (speed A = 16)');
check(await page.$eval('[data-key="78"]', e => e.value) === 'v1.0', 'shows the firmware version');
check((await page.textContent('#status')).includes('v1.0'), 'status shows connected and the version');

/* 2. Load the example and save */
await page.click('summary');
await page.click('text=Layout: load the two-Macs example');
check((await names()).includes('DELL P2421D'), 'example loaded');
await page.click('[data-sec="mouse"]');
await page.check('[data-key="75"]', { force: true }).catch(() => {});
await page.uncheck('[data-key="75"]');   /* acceleration was on */
await page.click('[data-sec="displays"]');
await page.click('text=Save to DeskHop');
await page.waitForFunction(() => [...document.querySelectorAll('#log div')].some(d => d.textContent.startsWith('Saved') || d.style.color.includes('255')), null, { timeout: 10000 });
const sim = await page.evaluate(() => ({ ...window.__sim, layout: Array.from(window.__sim.layout), otherLayout: Array.from(window.__sim.otherLayout) }));
check(sim.commits.length === 2 && sim.commits.every(c => c.code === 0), `both boards accept the layout (${JSON.stringify(sim.commits)})`);
check(JSON.stringify(sim.layout) === JSON.stringify(sim.otherLayout), 'both boards got the same bytes');
check(sim.saved.local === 1 && sim.saved.other === 1, 'saved on both boards');
check(sim.values[75] === 0, 'setting changed on the board (acceleration off)');
check(sim.log.some(m => m.board === 'other' && m.type === 21 && m.data[0] === 75), 'setting sent to the other board too');
check(sim.values[11] === 2 && sim.values[41] === 2, 'legacy screen counts follow the active profile (2 + 2)');
check(sim.values[17] === 1 && sim.values[47] === 2, 'legacy positions follow the crossing (A left, B right)');
check((await log()).some(l => l.startsWith('Saved to both boards')), 'reports success');

/* 3. Read back: same layout, byte for byte */
await page.click('summary');
await page.click('text=Read again from the DeskHop');
await page.waitForFunction(() => [...document.querySelectorAll('#log div')].filter(d => d.textContent.startsWith('Read the settings')).length >= 2, null, { timeout: 10000 });
const again = await page.evaluate(() => Array.from(encodeLayout(L)));
check(JSON.stringify(again) === JSON.stringify(sim.layout), 'layout read back encodes to the same bytes');
check(JSON.stringify(await names()) === JSON.stringify(['DELL P2421D', 'Arzopa 14"', 'Samsung 28" 4K', 'MacBook Pro 14"']), 'names survive the round trip');
check(await page.$$eval('#tabs button', bs => bs.length) === 2, 'both profiles survive the round trip');

/* 4. Live mode draws the cursor */
await page.click('[data-mode="live"]');
await page.waitForSelector('#desk .cursor', { timeout: 3000 }).catch(() => {});
check(!!(await page.$('#desk .cursor')), 'live mode shows the cursor');
check((await page.textContent('#modeHint')).includes('x 16000'), 'live mode shows the raw position');
if (shot) await page.screenshot({ path: shot });
await page.click('[data-mode="edit"]');

/* 5. A layout the firmware would refuse is not sent */
const commitsBefore = sim.commits.length;
await page.evaluate(() => { L.monitors[1].x = L.monitors[0].x; L.monitors[1].y = L.monitors[0].y; renderAll(); });
await page.click('text=Save to DeskHop');
await page.waitForTimeout(300);
check((await log()).some(l => l.includes('overlap')), 'overlapping displays: explained, not saved');
check((await page.evaluate(() => window.__sim.commits.length)) === commitsBefore, 'nothing committed');

/* 6. The firmware's own refusal is reported (duplicate shortcut, bypassing the page's check) */
await page.evaluate(() => { L = exampleLayout(); L.profiles[1].hotkey = 1; window.layoutProblems = () => []; renderAll(); });
await page.click('text=Save to DeskHop');
await page.waitForFunction(() => [...document.querySelectorAll('#log div')].some(d => d.textContent.includes('refused')), null, { timeout: 5000 }).catch(() => {});
check((await log()).some(l => l.includes('refused the layout: profile 2 repeats')), 'firmware refusal shown with its reason');

/* 7. Firmware without layout support: falls back to the legacy settings */
await page.evaluate(() => { window.__sim.noLayout = true; window.__sim.values[11] = 2; window.__sim.values[41] = 1; });
await page.click('summary');
await page.click('text=Read again from the DeskHop');
await page.waitForFunction(() => [...document.querySelectorAll('#log div')].some(d => d.textContent.includes('does not keep a display layout')), null, { timeout: 15000 }).catch(() => {});
check(JSON.stringify(await names()) === '["A1","A2","B1"]', 'old firmware: layout from screen settings (A1 A2 B1)');

check(errors.length === 0, `no page errors ${errors.join(' | ')}`);
await browser.close();
console.log(failures ? `${failures} failed` : 'all passed');
process.exit(failures ? 1 : 0);
