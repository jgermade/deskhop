/* ============================================================================
 *  Firmware updates: the board next to us gets the one published with the last
 *  release, and the other board copies it. Has to match src/update.c
 * ==========================================================================*/
const PUBLISHED = 'https://jgermade.github.io/deskhopper/firmware/';
const UPDATES_SINCE = 8502; /* v0.84.2, older boards can't be updated from here */
const IMAGE_SIZE = 256 * 1024, METADATA_AT = IMAGE_SIZE - 4096, FLASH_PAGE = 256, FLASH_SECTOR = 4096;
const updateMsg = { command: 34, data: 35 };
const updateDo = { cancel: 0, start: 1, blankPage: 2, finish: 3 };
const updateIs = { idle: 0, receiving: 1, ready: 2, installing: 3 };
const updateErrors = { 0: 'Nobody confirmed it in time, nothing has changed.', 4: 'The boards are copying their firmware from each other, try again in a minute.', 5: 'The board did not get it right, try again.',
  6: 'The board already has this version or a newer one.', 7: 'Updates are disabled in the firmware of this board.' };

let available = null, updateReply = {}, isUpdating = false, canInstall = false;

const updateStatus = (text, isError) => showStatus('updateStatus', text, isError);

/* Returns true if the report was about an update */
function handleUpdateReport(data) {
  if (data[2] !== updateMsg.command) return false;
  updateReply = { status: data[3], received: new DataView(data.buffer, data.byteOffset + 7, 4).getUint32(0, true) };
  return true;
}

/* The same button checks and installs */
function showUpdate() {
  const isNew = !!available && deviceValues[78] < available.number, isManual = isNew && deviceValues[78] < UPDATES_SINCE;
  canInstall = isNew && !isManual;
  el('updateButton').textContent = canInstall ? `Install v${available.version}` : 'Check for updates';
  el('updateButton').classList.toggle('button-primary', canInstall);
  el('updateManual').hidden = !isManual;
  el('updateNews').hidden = !isNew;
  if (!isNew) return;

  el('updateNews').href = `https://github.com/jgermade/deskhopper/releases/tag/v${available.version}`;
  el('updateFile').href = PUBLISHED + available.file;
}

function updateHandler() {
  return canInstall ? installUpdate() : checkUpdate();
}

/* Only when asked to, the page works without a connection */
async function checkUpdate() {
  updateStatus('Checking…');
  try {
    const response = await fetch(`${PUBLISHED}latest.json`, { cache: 'no-store' });
    if (!response.ok) throw Error(response.status);
    available = await response.json();
  } catch {
    available = null;
    showUpdate();
    return updateStatus('Could not reach GitHub. Is there a connection?', true);
  }
  const mine = deviceValues[78];
  showUpdate();
  updateStatus(mine < available.number ? `v${available.version} is available.`
    : mine > available.number ? `This board is ahead of the last release, v${available.version}.` : 'This is the latest version.');
}

/* A UF2 file has blocks of 512 bytes, with 256 of contents each */
async function downloadFirmware() {
  const response = await fetch(PUBLISHED + available.file, { cache: 'no-store' });
  if (!response.ok) throw Error('Could not download it.');
  const file = new Uint8Array(await response.arrayBuffer());

  const hash = [...new Uint8Array(await crypto.subtle.digest('SHA-256', file))].map(b => b.toString(16).padStart(2, '0')).join('');
  const image = new Uint8Array(IMAGE_SIZE);
  if (hash === available.sha256 && file.length === IMAGE_SIZE * 2) {
    for (let i = 0; i < IMAGE_SIZE / FLASH_PAGE; i++) image.set(file.subarray(i * 512 + 32, i * 512 + 32 + FLASH_PAGE), i * FLASH_PAGE);

    /* Magic, version and checksum */
    const view = new DataView(image.buffer, METADATA_AT);
    if (view.getUint32(0, true) === 0xf00d && view.getUint16(4, true) === available.number && view.getUint32(6, true) === crc32(image.subarray(0, METADATA_AT)))
      return image;
  }
  throw Error('The download is damaged or was just replaced, try again in a few minutes.');
}

const updateFailure = () => Error(!device?.opened ? 'The board was disconnected. It still has its firmware.' : updateErrors[updateReply.status] || 'The board stopped answering. It still has its firmware.');

async function updateCommand(command, expected, ms = 3000) {
  updateReply = {};
  await sendReport(updateMsg.command, [command]);
  await waitFor(() => 'status' in updateReply || !device?.opened, ms);
  if (!expected.includes(updateReply.status)) throw updateFailure();
}

async function sendFirmware(image) {
  await updateCommand(updateDo.start, [updateIs.receiving]);
  for (let at = 0; at < IMAGE_SIZE; at += FLASH_PAGE) {
    const page = image.subarray(at, at + FLASH_PAGE);
    if (page.some(b => b)) for (let i = 0; i < FLASH_PAGE; i += 8) await sendReport(updateMsg.data, page.subarray(i, i + 8));
    else await sendReport(updateMsg.command, [updateDo.blankPage]);

    const sent = at + FLASH_PAGE;
    if (sent % FLASH_SECTOR) continue;
    if (!await waitFor(() => updateReply.received === sent || !device?.opened, 3000) || !device?.opened) throw updateFailure();
    el('updateProgress').value = sent / IMAGE_SIZE;
  }
}

/* It asks for both Shift keys again, being connected is not enough to replace the firmware */
async function confirmFirmware() {
  const dialog = el('accessDialog'), isAnswered = () => updateReply.status !== updateIs.ready || !device?.opened;
  const expected = [updateIs.ready, updateIs.installing];

  await updateCommand(updateDo.finish, expected);
  if (!inConfigMode()) {
    el('accessTitle').textContent = `Install v${available.version}?`;
    dialog.showModal();
    while (dialog.open && !isAnswered()) {
      await waitFor(() => !dialog.open || isAnswered(), 10000);
      if (dialog.open && !isAnswered()) await updateCommand(updateDo.finish, expected);
    }
  }
  const isCancelled = !inConfigMode() && !dialog.open;
  dialog.close();
  if (isCancelled) {
    await sendReport(updateMsg.command, [updateDo.cancel]);
    return false;
  }
  if (!await waitFor(isAnswered, 3000) || updateReply.status !== updateIs.installing) throw updateFailure();
  return true;
}

function installUpdate() {
  askFirst(`Install v${available.version}?`, [
    'It takes about a minute. The cursor may stutter while the board gets it.',
    'Then this board restarts, and the other one copies it through the cable and restarts too.',
    'Leave everything plugged in for two minutes. Your settings stay.',
  ], 'Download and install', async () => {
    const { version } = available;
    isUpdating = true;
    document.body.classList.add('is-updating');
    el('updateProgress').value = 0;
    try {
      updateStatus('Downloading…');
      const image = await downloadFirmware();
      updateStatus('Sending it to the board…');
      await sendFirmware(image);
      if (await confirmFirmware()) {
        available = null;
        updateStatus(`Installing v${version}. Leave both boards plugged in for two minutes, then connect again.`);
      } else updateStatus('Cancelled, nothing has changed.');
    } catch (error) {
      el('accessDialog').close();
      if (device?.opened) await sendReport(updateMsg.command, [updateDo.cancel]);
      updateStatus(error.message, true);
    }
    isUpdating = false;
    document.body.classList.remove('is-updating');
    showUpdate();
  });
}

addEventListener('beforeunload', event => { if (isUpdating) event.preventDefault(); });
