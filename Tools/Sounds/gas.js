// Makes gas blowing out of a seal, and a room of it going up (Assets/Audio/World/gas_leak, gas_burst): node Tools/Sounds/gas.js
const { RATE, TAU, seed, unit, range, thump, room, save } = require('./make.js');

// A thin steady hiss with a flutter in it, its end run into its start
{
  seed(40127);
  const LONG = 6, OVER = 0.5;
  const raw = new Float64Array(Math.floor((LONG + OVER) * RATE));
  let low = 0, high = 0, wander = 0, aim = 0;
  for (let i = 0; i < raw.length; ++i) {
    if (i % 1900 === 0) aim = range(-1, 1);
    wander += (aim - wander) * 0.0006;
    const n = unit() * 2 - 1;
    low += (n - low) * 0.09;
    high += (n - high) * (0.62 + 0.1 * wander);
    const t = i / RATE;
    raw[i] = (high - low) * (0.8 + 0.16 * wander + 0.05 * Math.sin(TAU * 23 * t + 3 * wander)) + low * 0.5;
  }
  const many = Math.floor(LONG * RATE), over = Math.floor(OVER * RATE);
  const out = new Float64Array(many);
  for (let i = 0; i < many; ++i) {
    const k = i / over;
    out[i] = i < over ? raw[i] * Math.sin(k * Math.PI / 2) + raw[many + i] * Math.cos(k * Math.PI / 2) : raw[i];
  }
  save('gas_leak', 1, out, 0.5, true);
}

// The whump: a breath in, the pressure of it, a roar rolling off the walls, and what falls after
for (let k = 1; k <= 2; ++k) {
  seed(92821 * k);
  const out = new Float64Array(Math.floor(4.2 * RATE));
  thump(out, 0.05, 3.2, range(38, 46), 0.34);
  thump(out, 0.07, 1.8, range(70, 88), 0.16);
  let low = 0, lower = 0, mid = 0, surge = 1, aim = 1;
  for (let i = 0; i < out.length; ++i) {
    const t = i / RATE - 0.05;
    const n = unit() * 2 - 1;
    const wide = 0.3 * Math.exp(-Math.max(t, 0) * 4) + 0.02;
    low += (n - low) * wide;
    lower += (low - lower) * 0.004;
    mid += (n - mid) * 0.35;
    if (i % 3100 === 0) aim = range(0.6, 1.25);
    surge += (aim - surge) * 0.0008;
    const level = t < 0 ? 0.05 : Math.min(t / 0.012, 1) * (Math.exp(-t * 2.1) + 0.7 * Math.exp(-t * 9));
    out[i] += ((low - lower) * 4.2 + mid * 0.5 * Math.exp(-Math.max(t, 0) * 14)) * level * surge;
  }
  for (let i = 0; i < 70; ++i) {
    const at = 0.5 + 2.8 * Math.pow(unit(), 1.5);
    thump(out, at, range(0.02, 0.11) * Math.exp(-at * 0.7), range(180, 1400), range(0.008, 0.05));
  }
  save('gas_burst', k, room(room(out, 0.35), 0.2), 0.97);
}
