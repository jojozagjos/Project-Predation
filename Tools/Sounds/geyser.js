// Makes a geyser going up (Assets/Audio/World/geyser): node Tools/Sounds/geyser.js
// 4 s of it coming to the boil, 9 s of it blowing: as Vents::kBoil and kBlow
const { RATE, TAU, seed, unit, range, thump, room, save } = require('./make.js');

const BOIL = 4, BLOW = 9;
for (let k = 1; k <= 2; ++k) {
  seed(81173 * k);
  const out = new Float64Array(Math.floor((BOIL + BLOW + 1.5) * RATE));
  // Water knocking and gulping in the throat, faster and faster
  for (let t = 0.05; t < BOIL + 0.4;) {
    const part = t / BOIL, f = range(55, 120) + 40 * part;
    thump(out, t, range(0.15, 0.4) * (0.3 + part), f, range(0.04, 0.1));
    const first = Math.floor(t * RATE), many = Math.floor(range(0.05, 0.14) * RATE), up = range(150, 420), loud = range(0.05, 0.16) * (0.3 + part);
    for (let i = 0; i < many; ++i) out[first + i] += Math.sin(TAU * up * (i / RATE) * (1 + 5 * i / RATE)) * loud * Math.sin(Math.PI * i / many);
    t += range(0.05, 0.36) * (1.15 - part);
  }
  // The rush of it: a deep roar under a hiss, surging
  let low = 0, lower = 0, mid = 0, hiss = 0, surge = 0;
  for (let i = 0; i < out.length; ++i) {
    const t = i / RATE - BOIL;
    const n = unit() * 2 - 1;
    low += (n - low) * 0.035; lower += (low - lower) * 0.006;
    mid += (n - mid) * 0.22; hiss += (n - hiss) * 0.6;
    if (i % 2400 === 0) surge = range(0.7, 1.15);
    const before = 0.05 * Math.pow(Math.max((t + BOIL) / BOIL, 0), 2);
    const level = t < 0 ? before : (Math.min(t / 0.25, 1) * (t < BLOW - 3.5 ? 1 : Math.exp(-(t - BLOW + 3.5) * 0.85)) * (0.8 + 0.2 * Math.sin(t * 5.1 + 2 * Math.sin(t * 1.7))));
    out[i] += ((low - lower) * 5.5 + (mid - low) * 1.1 + (n - hiss) * 0.35) * level * (0.85 + 0.15 * surge);
  }
  thump(out, BOIL, 1.4, 42, 0.16);
  // Water coming down again round it
  for (let i = 0; i < 900; ++i) {
    const at = BOIL + 1.3 + (BLOW - 0.6) * unit(), first = Math.floor(at * RATE), many = Math.floor(range(0.004, 0.018) * RATE);
    const loud = range(0.03, 0.16) * Math.min(Math.exp(-(at - BOIL - BLOW + 2) * 0.7), 1);
    let held = 0;
    for (let j = 0; j < many && first + j < out.length; ++j) { const n = unit() * 2 - 1; held += (n - held) * 0.35; out[first + j] += held * loud * (1 - j / many) * 2; }
  }
  save('geyser', k, room(out, 0.12), 0.95);
}
