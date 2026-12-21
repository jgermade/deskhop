const mgmtReportId = 6;
var device;

const el = id => document.getElementById(id);
const escapeHtml = s => String(s).replace(/[&<>"']/g, c => `&#${c.charCodeAt(0)};`);
const wait = ms => new Promise(resolve => setTimeout(resolve, ms));

const packetType = {
  keyboardReportMsg: 1, mouseReportMsg: 2, outputSelectMsg: 3, firmwareUpgradeMsg: 4, switchLockMsg: 7,
  syncBordersMsg: 8, flashLedMsg: 9, wipeConfigMsg: 10, readConfigMsg: 16, writeConfigMsg: 17, saveConfigMsg: 18,
  rebootMsg: 19, getValMsg: 20, setValMsg: 21, getValAllMsg: 22, proxyPacketMsg: 23
};

function calcChecksum(report) {
  let checksum = 0;
  for (let i = 3; i < 11; i++)
    checksum ^= report[i];

  return checksum;
}

async function sendReport(type, payload = [], sendBoth = false) {
  if (!device || !device.opened)
    return;

  /* First send this one, if the first one gets e.g. rebooted */
  if (sendBoth) {
    var reportProxy = makeReport(type, payload, true);
    await device.sendReport(mgmtReportId, reportProxy);
    }

    var report = makeReport(type, payload, false);
    await device.sendReport(mgmtReportId, report);
}

function makeReport(type, payload, proxy=false) {
  var dataOffset = proxy ? 4 : 3;
  report = new Uint8Array([0xaa, 0x55, type, ...new Array(9).fill(0)]);

  if (proxy)
    report = new Uint8Array([0xaa, 0x55, packetType.proxyPacketMsg, type, ...new Array(7).fill(0), type]);

  if (payload) {
    report.set([...payload], dataOffset);
    report[report.length - 1] = calcChecksum(report);
  }
  return report;
}

/* How many of the units the device stores go into one of the units the form shows, so
   a field can be presented in something a person thinks in and still be sent as what the
   firmware expects. Set from form.py; 1 for everything that needs no conversion. */
function scaleOf(element) {
  return Number(element.getAttribute('data-scale')) || 1;
}

function packValue(element, key, dataType, buffer) {
  const dataOffset = 1;
  var buffer = new ArrayBuffer(8);
  var view = new DataView(buffer);

  const methods = {
    "uint32": view.setUint32,
    "uint64": view.setUint32, /* Yes, I know. :-| */
    "int32": view.setInt32,
    "uint16": view.setUint16,
    "uint8": view.setUint8,
    "int16": view.setInt16,
    "int8": view.setInt8
  };

  if (dataType in methods) {
    const method = methods[dataType];
    if (element.type === 'checkbox')
      view.setUint8(dataOffset, element.checked ? 1 : 0, true);
    else
      method.call(view, dataOffset, element.value * scaleOf(element), true);
  }

  view.setUint8(0, key);
  return new Uint8Array(buffer);
}

if (!('hid' in navigator)) el('warning').hidden = false;

el('connectButton').addEventListener('click', () => connectHandler());
el('exitButton').addEventListener('click', () => rebootHandler());
document.querySelectorAll('[data-save-settings]').forEach(button => button.addEventListener('click', () => saveHandler(button.dataset.saveSettings)));
document.querySelectorAll('[data-handler]').forEach(button => button.addEventListener('click', () => window[button.dataset.handler]()));

/* The save buttons stick right below the header, which takes several lines on a narrow window */
new ResizeObserver(([entry]) => document.documentElement.style.setProperty('--top-height', `${entry.target.offsetHeight}px`))
  .observe(document.querySelector('.top'));

/* Tabs, also with the arrow keys */
const tabs = [...document.querySelectorAll('[role=tab]')];

function selectTab(tab) {
  for (const t of tabs) {
    t.setAttribute('aria-selected', t === tab);
    t.tabIndex = t === tab ? 0 : -1;
    el(t.getAttribute('aria-controls')).hidden = t !== tab;
  }
}
tabs.forEach((tab, i) => {
  tab.addEventListener('click', () => selectTab(tab));
  tab.addEventListener('keydown', event => {
    if (event.key !== 'ArrowLeft' && event.key !== 'ArrowRight') return;
    const other = tabs[(i + (event.key === 'ArrowRight' ? 1 : tabs.length - 1)) % tabs.length];
    selectTab(other);
    other.focus();
  });
});

/* Outputs are called after what is plugged into their board. We only know once connected: the
   board that got the hotkey is the one with the keyboard. */
let deviceValues = {}, outputNames = ['A', 'B'];
const outName = o => `Output ${outputNames[o]}`;
const thisOutput = () => deviceValues[86] || 0;

function showDevice() {
  const isConnected = !!(device && device.opened), here = thisOutput();

  outputNames = ['A', 'B'];
  if (isConnected) {
    outputNames[here] = deviceValues[85] ? 'keyboard' : 'mouse';
    outputNames[1 - here] = deviceValues[85] ? 'mouse' : 'keyboard';
  }
  el('deviceName').textContent = isConnected ? outputNames[here] : 'Config';
  document.title = `DeskHopper ${el('deviceName').textContent}`;
  document.querySelectorAll('[data-output]').forEach(e => { e.textContent = outName(e.dataset.output); });

  const columns = document.querySelectorAll('.column');
  columns[Math.max(0, outputNames.indexOf('keyboard'))].append(el('settingsKeyboard'));
  columns[isConnected ? outputNames.indexOf('mouse') : 1].append(el('settingsMouse'));

  document.body.classList.toggle('is-connected', isConnected);
  document.body.classList.toggle('keyboard-on-b', outputNames[1] === 'keyboard');
  el('connection').textContent = isConnected ? 'Connected' : 'Not connected';
  el('connectButton').hidden = isConnected;
  el('exitButton').hidden = !isConnected;
}

/* Explain the consequences and call 'action' if the user agrees */
function askFirst(title, consequences, yes, action) {
  const dialog = el('confirmDialog');
  el('confirmTitle').textContent = title;
  el('confirmList').innerHTML = consequences.map(c => `<li>${escapeHtml(c)}</li>`).join('');
  el('confirmYes').textContent = yes;
  dialog.returnValue = '';
  dialog.onclose = () => { if (dialog.returnValue === 'yes') action(); };
  dialog.showModal();
}

async function connectHandler() {
  if (device && device.opened)
    return;

  const devices = await navigator.hid.requestDevice({
    filters: [{ vendorId: 0x2e8a, productId: 0x107c, usagePage: 0xff00, usage: 0x10 }]
  });
  if (!devices.length)
    return;

  device = devices[0];
  await device.open();
  device.addEventListener('inputreport', handleInputReport);
  await readHandler();
}

/* Unplugged, or out of config mode */
navigator.hid?.addEventListener?.('disconnect', event => {
  if (event.device !== device) return;
  device = undefined;
  stopCapture();
  showDevice();
  renderLayout();
  renderRemaps();
});

async function blinkHandler() {
  await sendReport(packetType.flashLedMsg, []);
}

async function blinkBothHandler() {
  await sendReport(packetType.flashLedMsg, [], true);
}

function getValue(element) {
  if (element.type === 'checkbox')
    return element.checked ? 1 : 0;
  else
    return element.value;
}

function setValue(element, value) {
  element.setAttribute('fetched-value', value);

  if (element.type === 'checkbox')
    element.checked = value;
  else
    element.value = value;
    element.dispatchEvent(new Event('input', { bubbles: true }));
}


function updateElement(key, event) {
  var dataOffset = 4;
  var element = document.querySelector(`[data-key="${key}"]`);

  if (!element)
    return;

  const methods = {
    "uint32": event.data.getUint32,
    "uint64": event.data.getUint32, /* Yes, I know. :-| */
    "int32": event.data.getInt32,
    "uint16": event.data.getUint16,
    "uint8": event.data.getUint8,
    "int16": event.data.getInt16,
    "int8": event.data.getInt8
  };

  dataType = element.getAttribute('data-type');

  if (dataType in methods) {
    var value = methods[dataType].call(event.data, dataOffset, true) / scaleOf(element);
    setValue(element, value);

    if (element.hasAttribute('data-hex'))
      setValue(element, parseInt(value).toString(16));

    if (element.hasAttribute('data-fw-ver')) {
      /* u16 version = major * 10000 + minor * 100 + patch + 100, see CMakeLists.txt */
      const version = value - 100;
      setValue(element, `v${Math.floor(version / 10000)}.${Math.floor(version / 100) % 100}.${version % 100}`);
    }
  }
}

async function readHandler() {
  if (!device || !device.opened)
    return connectHandler();

  deviceValues = {};
  await sendReport(packetType.getValAllMsg);

  /* The last one to arrive. The layout starts from these values if there is none stored. */
  await waitFor(() => 86 in deviceValues, 2000);
  showDevice();
  await readLayout();
  await readRemaps();
}

async function handleInputReport(event) {
  var data = new Uint8Array(event.data.buffer);
  var key = data[3];

  if (handleBlockReport(data) || handleCaptureReport(data))
    return;

  deviceValues[key] = event.data.getUint32(4, true);
  updateElement(key, event);
}

async function rebootHandler() {
  /* Both boards are in configuration mode */
  await sendReport(packetType.rebootMsg, [], true);
}

async function valueChangedHandler(element) {
  var key = element.getAttribute('data-key');
  var dataType = element.getAttribute('data-type');

  var origValue = element.getAttribute('fetched-value');
  var newValue = getValue(element);

  if (origValue != newValue) {
    uintBuffer = packValue(element, key, dataType);

    /* Send to both devices */
    await sendReport(packetType.setValMsg, uintBuffer, true);

    /* Set this as the current value */
    element.setAttribute('fetched-value', newValue);
  }
}

/* The absolute range is the same for both axes but displays are wider than tall, so moving the
   same distance takes 16:9 more vertically. The firmware corrects it for each display. */
async function speedChangedHandler(element) {
  const vertical = element.closest('.field').querySelector('[type=hidden]');
  vertical.value = Math.round(element.value * 16 / 9);
  await valueChangedHandler(element);
  await valueChangedHandler(vertical);
}

/* Its other settings only make sense when it's enabled */
document.querySelectorAll('.screensaver-mode select').forEach(select => select.addEventListener('input', () =>
  select.closest('.output').classList.toggle('has-screensaver', Number(select.value) > 0)));

async function saveHandler(statusId) {
  const elements = document.querySelectorAll('.api');

  if (!device || !device.opened)
    return showStatus(statusId, 'Connect to the device first.', true);

  for (const element of elements) {
    var origValue = element.getAttribute('fetched-value')

    if (element.hasAttribute('readonly'))
      continue;

    if (origValue != getValue(element))
      await valueChangedHandler(element);
  }
  await sendReport(packetType.saveConfigMsg, [], true);
  showStatus(statusId, 'Sent to both boards.');
}

function wipeConfigHandler() {
  askFirst('Wipe the whole configuration?', [
    'The settings of both outputs go back to their defaults, on both boards.',
    'The display layout and the key remaps are deleted too.',
    'It can\'t be undone.',
  ], 'Wipe config', async () => {
    await sendReport(packetType.wipeConfigMsg, [], true);
    await wait(500);
    await readHandler();
  });
}
