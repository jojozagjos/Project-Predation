// Makes the support drone's sounds (Assets/Audio/Drone): node Tools/Sounds/drone.js
const { RATE, TAU, seed, unit, range, crack, thump, room, save } = require('./make.js');

const put = (name, k, samples, peak, loop = false) => save(name, k, samples, peak, loop, 'Drone');

// Noise whose end runs into its start, shaped by `shape(n, i)`
function circle(seconds, shape) {
  const over = Math.floor(0.4 * RATE), many = Math.floor(seconds * RATE);
  const raw = new Float64Array(many + over);
  for (let i = 0; i < raw.length; ++i) raw[i] = shape(unit() * 2 - 1, i);
  const out = new Float64Array(many);
  for (let i = 0; i < many; ++i) {
    const k = i / over;
    out[i] = i < over ? raw[i] * Math.sin(k * Math.PI / 2) + raw[many + i] * Math.cos(k * Math.PI / 2) : raw[i];
  }
  return out;
}
// A small motor through its gears: `speed(t)` in turns a second, its tones following
function motor(out, at, seconds, speed, loud, grit) {
  const first = Math.floor(at * RATE), many = Math.min(Math.floor(seconds * RATE), out.length - first);
  let turn = unit(), soft = 0, softer = 0;
  for (let i = 0; i < many; ++i) {
    const t = i / RATE;
    turn += speed(t / seconds) / RATE;
    const a = turn * TAU;
    const tone = Math.sin(a) * 0.32 + Math.sin(a * 2 + 0.6) * 0.3 + Math.sin(a * 5 + 1.1 * Math.sin(a)) * 0.2 + Math.sin(a * 11 + 0.8 * Math.sin(a * 2)) * 0.09;
    const n = unit() * 2 - 1;
    soft += (n - soft) * 0.32; softer += (soft - softer) * 0.05;
    const level = Math.min(t / 0.012, 1) * Math.min((seconds - t) / 0.03, 1);
    out[first + i] += (tone * (0.85 + 0.15 * Math.sin(a * 0.5)) + (soft - softer) * grit * (0.6 + 0.4 * Math.sin(a * 2))) * level * loud;
  }
}

// Its four wheels' motors, turning evenly
{
  seed(31337);
  const LONG = 3, TURN = 74;
  const grind = circle(LONG, (() => { let a = 0, b = 0; return (n) => { a += (n - a) * 0.3; b += (a - b) * 0.04; return a - b; }; })());
  const out = new Float64Array(grind.length);
  for (let i = 0; i < out.length; ++i) {
    const t = i / RATE;
    // Each a hair off the others, all of them back where they began by the end
    let tone = 0;
    for (const [off, share] of [[0, 1], [1 / 3, 0.8], [-2 / 3, 0.7], [1, 0.6]]) {
      const a = TAU * (TURN + off) * t;
      tone += share * (Math.sin(a) * 0.4 + Math.sin(a * 3 + 0.5) * 0.24 + Math.sin(a * 7 + 0.7 * Math.sin(a)) * 0.13 + Math.sin(a * 14 + 0.9 * Math.sin(a * 2)) * 0.045);
    }
    out[i] = tone * 0.42 + grind[i] * 0.9 * (0.7 + 0.3 * Math.sin(TAU * TURN * t));
  }
  put('wheels', 1, out, 0.6, true);
}
// Tyres on what is under them
{
  seed(7207);
  let low = 0, lower = 0, bump = 0, aim = 0;
  const out = circle(4, (n, i) => {
    low += (n - low) * 0.16; lower += (low - lower) * 0.012;
    if (i % 1300 === 0) aim = Math.pow(unit(), 2);
    bump += (aim - bump) * 0.004;
    return (low - lower) * (0.55 + 0.9 * bump);
  });
  for (let i = 0; i < 150; ++i) crack(out, unit() * 3.9, range(0.03, 0.2), range(0.0008, 0.003), 900);
  put('roll', 1, out, 0.55, true);
}
// Its fans in the water: blades beating, the wash behind them
{
  seed(55511);
  const LONG = 3, TURN = 21;
  let low = 0, lower = 0;
  const wash = circle(LONG, (n) => { low += (n - low) * 0.055; lower += (low - lower) * 0.008; return low - lower; });
  const out = new Float64Array(wash.length);
  for (let i = 0; i < out.length; ++i) {
    const t = i / RATE, a = TAU * TURN * t, b = TAU * (TURN + 1 / 3) * t;
    const beat = 0.5 + 0.28 * Math.sin(a * 3) + 0.22 * Math.sin(b * 3 + 1);
    out[i] = wash[i] * 2.6 * beat + (Math.sin(a * 6) + Math.sin(b * 6)) * 0.06 + Math.sin(a * 3) * 0.12 + Math.sin(b * 9 + 0.4) * 0.025;
  }
  for (let i = 0; i < 26; ++i) {
    // Bubbles off the blades
    const first = Math.floor(unit() * (LONG - 0.2) * RATE), many = Math.floor(range(0.02, 0.06) * RATE), f = range(380, 1100), loud = range(0.02, 0.07);
    for (let j = 0; j < many; ++j) out[first + j] += Math.sin(TAU * f * (j / RATE) * (1 + 6 * j / RATE)) * loud * Math.sin(Math.PI * j / many);
  }
  put('fans', 1, out, 0.6, true);
}
// Its camera turning on its mast
{
  seed(909);
  const LONG = 2, TURN = 131;
  const fine = circle(LONG, (() => { let a = 0; return (n) => { a += (n - a) * 0.5; return n - a; }; })());
  const out = new Float64Array(fine.length);
  for (let i = 0; i < out.length; ++i) {
    const a = TAU * TURN * i / RATE;
    out[i] = Math.sin(a * 2) * 0.3 + Math.sin(a * 5 + 0.8 * Math.sin(a)) * 0.22 + Math.sin(a * 9) * 0.06 + fine[i] * 0.16;
  }
  put('mast', 1, out, 0.4, true);
}
// A leg's joints: a short run of a motor and the stop it comes up against
for (let k = 1; k <= 6; ++k) {
  seed(1213 * k);
  const long = range(0.09, 0.15), out = new Float64Array(Math.floor(0.32 * RATE));
  const from = range(150, 210), to = from * range(1.25, 1.7);
  motor(out, 0, long, (t) => from + (to - from) * Math.sin(Math.PI * Math.min(t * 1.2, 1)), 0.5, 0.7);
  thump(out, long * 0.93, 0.5, range(260, 380), 0.008);
  crack(out, long * 0.93, 0.35, 0.0018, 1400);
  put('servo', k, room(out, 0.2), 0.5);
}
// All of its legs at once, into another shape
for (let k = 1; k <= 3; ++k) {
  seed(4241 * k);
  const out = new Float64Array(Math.floor(0.95 * RATE));
  for (let leg = 0; leg < 4; ++leg) {
    const at = 0.03 + 0.045 * leg + range(0, 0.03), long = range(0.34, 0.46), from = range(105, 140), to = range(170, 215);
    motor(out, at, long, (t) => from + (to - from) * Math.pow(Math.sin(Math.PI * Math.min(t * 0.95 + 0.05, 1)), 0.6), 0.3, 0.8);
    thump(out, at + long, 0.55, range(170, 260), 0.016);
    crack(out, at + long, 0.4, 0.003, 1100);
  }
  put('fold', k, room(out, 0.25), 0.6);
}
// A foot taking hold: its magnets pulling it on
for (let k = 1; k <= 6; ++k) {
  seed(8087 * k);
  const out = new Float64Array(Math.floor(0.2 * RATE));
  thump(out, 0.002, 0.9, range(300, 430), 0.009);
  thump(out, 0.002, 0.4, range(1150, 1500), 0.005);
  crack(out, 0, 0.55, 0.0012, 1800);
  crack(out, range(0.012, 0.02), 0.25, 0.001, 2400);
  put('grip', k, room(out, 0.25), 0.55);
}
// Come down on its wheels: its springs, and everything on it shaken
for (let k = 1; k <= 4; ++k) {
  seed(6619 * k);
  const out = new Float64Array(Math.floor(0.6 * RATE));
  thump(out, 0, 1.3, range(78, 100), 0.045);
  thump(out, 0.004, 0.6, range(210, 270), 0.02);
  for (let i = 0; i < 9; ++i) {
    const at = 0.004 + 0.17 * Math.pow(unit(), 1.4), loud = range(0.1, 0.35) * Math.exp(-at * 9);
    thump(out, at, loud, range(700, 2300), range(0.004, 0.014));
    crack(out, at, loud, 0.0014, 1500);
  }
  put('land', k, room(out, 0.35), 0.8);
}
// Its body against something
for (let k = 1; k <= 4; ++k) {
  seed(2503 * k);
  const out = new Float64Array(Math.floor(0.45 * RATE));
  thump(out, 0, 1, range(150, 210), 0.02);
  for (const tone of [1, 2.32, 3.9, 5.7]) thump(out, 0, 0.3 / tone, range(400, 480) * tone, 0.045 / Math.sqrt(tone));
  crack(out, 0, 0.7, 0.0025, 900);
  put('knock', k, room(out, 0.3), 0.7);
}
// Waking: relays, its motors tried, two notes
{
  seed(12007);
  const out = new Float64Array(Math.floor(1.7 * RATE));
  for (const at of [0, 0.09, 0.31]) { crack(out, at, 0.5, 0.0016, 1500); thump(out, at, 0.35, 420, 0.007); }
  motor(out, 0.34, 0.75, (t) => 40 + 130 * Math.sin(Math.PI * Math.min(t * 0.8, 1)), 0.32, 0.6);
  for (const [at, f] of [[1.02, 784], [1.2, 1046.5]]) {
    const first = Math.floor(at * RATE), many = Math.floor(0.2 * RATE);
    for (let i = 0; i < many; ++i) out[first + i] += (Math.sin(TAU * f * i / RATE) + 0.25 * Math.sin(TAU * 3 * f * i / RATE)) * 0.17 * Math.min(i / 150, 1) * Math.exp(-i / RATE / 0.07);
  }
  put('wake', 1, room(out, 0.2), 0.6);
}
// Going dead: everything on it running down
{
  seed(9973);
  const out = new Float64Array(Math.floor(1.6 * RATE));
  crack(out, 0, 0.8, 0.004, 700);
  thump(out, 0, 0.6, 180, 0.03);
  motor(out, 0.02, 1.35, (t) => 170 * Math.pow(1 - t, 1.7) + 9, 0.42, 0.8);
  thump(out, 1.2, 0.5, 230, 0.014);
  put('dead', 1, room(out, 0.25), 0.65);
}
