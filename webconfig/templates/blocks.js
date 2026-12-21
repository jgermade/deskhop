/* ============================================================================
 *  Blocks: settings too big for a single value, sent in chunks to both boards.
 *  Has to match the "Blocks" section of src/include/protocol.h
 * ==========================================================================*/
const BLOCK = { layout: 0, keymap: 1, size: 252, chunk: 6, statusChunk: 0x3f };
const blockMsg = { set: 26, get: 27, save: 28, status: 29 };
const blockErrors = { 2: 'bad header', 3: 'bad checksum', 4: 'bad contents', 5: 'it is updating its firmware, try again in a minute' };

let blockChunks = null, blockReplies = {};


function crc32(bytes) {
  let crc = ~0;
  for (const b of bytes) {
    crc ^= b;
    for (let i = 0; i < 8; i++) crc = (crc >>> 1) ^ (0xEDB88320 & -(crc & 1));
  }
  return ~crc >>> 0;
}

/* All blocks start with magic, version and count, and have a checksum at the end */
function newBlock(magic, count) {
  const bytes = new Uint8Array(BLOCK.size), view = new DataView(bytes.buffer);
  view.setUint32(0, magic, true);
  bytes[4] = 1;
  bytes[5] = count;
  return bytes;
}

const blockChecksum = bytes => crc32(bytes.subarray(0, BLOCK.size - 4));

function isValidBlock(bytes, magic) {
  const view = new DataView(bytes.buffer);
  return view.getUint32(0, true) === magic && bytes[4] === 1 && view.getUint32(BLOCK.size - 4, true) === blockChecksum(bytes);
}

function showStatus(id, text, isError = false) {
  const status = el(id);
  status.textContent = text;
  status.className = isError ? 'error' : '';

  /* The ones from the save bars float over the page, errors until they are clicked */
  clearTimeout(status.timer);
  if (text && !isError && status.closest('.save-bar')) status.timer = setTimeout(() => { status.textContent = ''; }, 6000);
}

async function waitFor(condition, ms) {
  for (const end = Date.now() + ms; Date.now() < end && !condition();) await wait(20);
  return condition();
}

/* Returns true if the report was about a block */
function handleBlockReport(data) {
  if (data[2] === blockMsg.get) {
    blockChunks?.set(data[3], data.slice(4, 4 + BLOCK.chunk));
    return true;
  }
  if (data[2] === blockMsg.status) {
    blockReplies[data[5]] = { block: data[3], status: data[4], crc: new DataView(data.buffer, data.byteOffset + 6, 4).getUint32(0, true) };
    return true;
  }
  return false;
}

async function readBlock(block, profile = 0) {
  const total = BLOCK.size / BLOCK.chunk, bytes = new Uint8Array(BLOCK.size);
  blockChunks = new Map();
  for (let i = 0; i < total; i++) await sendReport(blockMsg.get, [block << 6 | i, profile]);
  await waitFor(() => blockChunks.size === total, 2000);

  blockChunks.forEach((chunk, i) => bytes.set(chunk, (i & 0x3f) * BLOCK.chunk));
  blockChunks = null;
  return bytes;
}

/* Send it to both boards and check what they have afterwards. Shows how it went, and returns true if
   both have it. Only layouts have several profiles. */
async function writeBlock(block, bytes, statusId, profile = 0) {
  if (!device || !device.opened) return showStatus(statusId, 'Connect to the device first.', true);

  const crc = blockChecksum(bytes), isEmpty = !bytes[5];
  new DataView(bytes.buffer).setUint32(BLOCK.size - 4, crc, true);

  showStatus(statusId, 'Saving...');
  blockReplies = {};
  for (let i = 0; i < BLOCK.size / BLOCK.chunk; i++) {
    await sendReport(blockMsg.set, [block << 6 | i, ...bytes.subarray(i * BLOCK.chunk, (i + 1) * BLOCK.chunk)], true);
    await wait(3);
  }
  await sendReport(blockMsg.save, [block, profile], true);
  await waitFor(() => blockReplies[0] && blockReplies[1], 3000);

  const problems = [0, 1].map(o => {
    const reply = blockReplies[o];
    if (!reply || reply.block !== (block | profile << 4)) return `${outName(o)}'s board did not answer, does it have the same firmware?`;
    if (reply.status > 1) return `${outName(o)}'s board rejected it: ${blockErrors[reply.status] || reply.status}.`;
    return reply.crc === (isEmpty ? 0 : crc) ? '' : `${outName(o)}'s board has something different.`;
  }).filter(Boolean);

  if (problems.length) showStatus(statusId, problems.join(' '), true);
  else showStatus(statusId, isEmpty ? 'Not in use any more, on both boards.' : 'Saved on both boards, already in use.');
  return !problems.length;
}
