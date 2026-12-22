/* templates/wheel.js: somewhere to try the inertia of the wheel, see src/inertia.c. The board gets the
   setting as soon as it changes, before saving it. */

const WHEEL_SPAN = 2500, WHEEL_PAUSE = 700; /* In ms: what fits in the graph, and what starts another one */
const wheelPen = el('wheelGraph').getContext('2d');
let wheelStart = -Infinity, wheelLast = -Infinity;

el('wheelList').innerHTML = Array.from({ length: 300 }, (_, i) => `<div>Line ${i + 1}</div>`).join('');

el('wheelList').addEventListener('wheel', event => {
  const { width, height } = el('wheelGraph'), now = event.timeStamp;

  if (now - wheelLast > WHEEL_PAUSE || now - wheelStart > WHEEL_SPAN) {
    wheelStart = now;
    wheelPen.clearRect(0, 0, width, height);
  }
  wheelLast = now;

  /* Computers accelerate the wheel: the root leaves room for both a single notch and a flick */
  const bar = Math.min(1, Math.sqrt(Math.abs(event.deltaY) / 600)) * height;
  wheelPen.fillStyle = getComputedStyle(el('wheelGraph')).color;
  wheelPen.fillRect((now - wheelStart) / WHEEL_SPAN * (width - 6), height - bar, 5, bar);
}, { passive: true });
