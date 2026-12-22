// Makes the sounds of lake ice (Assets/Audio/World/ice_crack, ice_break): node Tools/Sounds/ice.js
const { RATE, TAU, seed, unit, range, ring, crack, thump, room, save } = require('./make.js');

// A crack running off through a sheet of ice: its high notes get there first, so it falls as it is heard
function run(out, at, loud, from, to, seconds) {
  const first = Math.floor(at * RATE), many = Math.min(Math.floor(seconds * RATE), out.length - first);
  let phase = 0, held = 0;
  for (let i = 0; i < many; ++i) {
    const t = i / many;
    const f = to + (from - to) * Math.exp(-t * 7);
    phase += TAU * f / RATE;
    held += ((unit() * 2 - 1) - held) * Math.min(f / 9000, 0.9);
    const level = loud * Math.exp(-t * 4.5) * Math.min(i / 20, 1);
    out[first + i] += (Math.sin(phase) * 0.55 + Math.sin(phase * 1.51) * 0.2 + held * 0.9) * level;
  }
}
// The sheet bending under a weight: a low creak in short jerks
function groan(out, at, loud, f, seconds) {
  let t = at;
  while (t < at + seconds) {
    const part = (t - at) / seconds;
    thump(out, t, loud * range(0.5, 1) * Math.sin(Math.PI * Math.min(part + 0.1, 1)), f * range(0.85, 1.2), range(0.012, 0.03));
    crack(out, t, loud * 0.14, 0.002, 700);
    t += range(0.012, 0.05);
  }
}

for (let k = 1; k <= 5; ++k) {
  seed(6151 * k);
  const out = new Float64Array(Math.floor(1.7 * RATE));
  thump(out, 0, 0.9, range(120, 190), 0.035);
  crack(out, 0, 1.3, range(0.006, 0.014), 500);
  run(out, 0.002, 0.7, range(3800, 6500), range(260, 480), range(0.35, 0.7));
  for (let i = 0; i < 3 + 2 * unit(); ++i) {
    const at = 0.03 + 0.5 * unit();
    crack(out, at, range(0.15, 0.5), range(0.002, 0.006), range(900, 2200));
    run(out, at, range(0.08, 0.25), range(3000, 7000), range(300, 700), range(0.15, 0.4));
  }
  groan(out, 0.12, 0.3, range(85, 130), range(0.4, 0.8));
  save('ice_crack', k, room(out, 0.35), 0.72);
}
for (let k = 1; k <= 3; ++k) {
  seed(33391 * k);
  const out = new Float64Array(Math.floor(3.1 * RATE));
  for (let i = 0; i < 7; ++i) {
    const at = 0.4 * Math.pow(unit(), 1.6);
    thump(out, at, range(0.6, 1.2), range(65, 150), range(0.04, 0.09));
    crack(out, at, range(0.7, 1.5), range(0.008, 0.03), range(350, 1100));
    run(out, at, range(0.2, 0.55), range(3000, 6000), range(200, 450), range(0.3, 0.7));
  }
  // The slabs going over against each other
  for (let i = 0; i < 34; ++i) {
    const at = 0.15 + 1.9 * Math.pow(unit(), 1.5), size = range(1.2, 3.4);
    ring(out, at, size, range(0.04, 0.16) * (1.3 - at / 2.2), 0.25);
    thump(out, at, range(0.1, 0.35) * (1.3 - at / 2.2), range(180, 420), 0.02);
  }
  // The water coming up through it
  let low = 0, band = 0;
  for (let i = Math.floor(0.12 * RATE); i < out.length; ++i) {
    const t = i / RATE - 0.12;
    const swell = Math.min(t / 0.09, 1) * Math.exp(-t * 1.9) * (0.75 + 0.25 * Math.sin(t * 21 + 3 * Math.sin(t * 6.7)));
    const n = unit() * 2 - 1;
    low += (n - low) * 0.16;
    band += (low - band) * 0.02;
    out[i] += (low - band) * swell * 1.5;
  }
  for (let i = 0; i < 40; ++i) {
    // Bubbles
    const at = 0.4 + 2.2 * unit(), f = range(260, 900), many = Math.floor(0.05 * RATE), first = Math.floor(at * RATE);
    const loud = range(0.03, 0.12) * Math.exp(-at * 0.6);
    for (let j = 0; j < many && first + j < out.length; ++j) out[first + j] += Math.sin(TAU * f * (j / RATE) * (1 + 6 * j / RATE)) * loud * Math.exp(-j / RATE * 70) * Math.min(j / 40, 1);
  }
  save('ice_break', k, room(out, 0.3), 0.9);
}
