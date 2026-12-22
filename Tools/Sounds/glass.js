// Makes the sounds of glass (Assets/Audio/World/glass_break, glass_hit): node Tools/Sounds/glass.js
const fs = require('fs');
const path = require('path');

const RATE = 48000;
const TAU = Math.PI * 2;
let state = 1;
const unit = () => { state = (Math.imul(state, 1664525) + 1013904223) >>> 0; return state / 4294967296; };
const range = (a, b) => a + (b - a) * unit();

// A piece of glass ringing: a handful of tones out of tune with each other, the high ones gone first
function ring(out, at, size, loud, short) {
  const base = 1500 / Math.pow(size, 0.8);
  const tones = [1, 1.58, 2.24, 2.92, 3.76, 4.91];
  for (const tone of tones) {
    const f = base * tone * range(0.93, 1.07);
    if (f > 17000) continue;
    const decay = range(0.6, 1.4) * short * 0.09 * Math.pow(size, 0.4) * Math.pow(3000 / (f + 1200), 0.7);
    const amount = loud * range(0.3, 1) / Math.pow(tone, 0.7);
    const from = Math.floor(at * RATE), many = Math.min(Math.floor(decay * 7 * RATE), out.length - from);
    const step = TAU * f / RATE, phase = unit() * TAU, fade = Math.exp(-1 / (decay * RATE));
    let level = amount;
    for (let i = 0; i < many; ++i) { out[from + i] += Math.sin(phase + step * i) * level * Math.min(i / 12, 1); level *= fade; }
  }
}
// A crack: a burst of noise with its lows taken out
function crack(out, at, loud, seconds, low) {
  const from = Math.floor(at * RATE), many = Math.min(Math.floor(seconds * 8 * RATE), out.length - from);
  let held = 0, soft = 0;
  const keep = Math.exp(-TAU * low / RATE), fade = Math.exp(-1 / (seconds * RATE));
  let level = loud;
  for (let i = 0; i < many; ++i) {
    const n = unit() * 2 - 1;
    held = held * keep + n * (1 - keep);
    soft += ((n - held) - soft) * 0.55;
    out[from + i] += soft * level * Math.min(i / 6, 1);
    level *= fade;
  }
}
// The pane itself giving
function thump(out, at, loud, f, seconds) {
  const from = Math.floor(at * RATE), many = Math.min(Math.floor(seconds * 7 * RATE), out.length - from);
  for (let i = 0; i < many; ++i) {
    const t = i / RATE;
    out[from + i] += Math.sin(TAU * (f * t + f * 0.02 * (1 - Math.exp(-t * 40)))) * Math.exp(-t / seconds) * loud * Math.min(i / 40, 1);
  }
}
// The walls near by, giving a little of it back duller
function room(dry, amount) {
  const out = Float64Array.from(dry);
  for (const [ms, share] of [[7.3, 0.5], [12.9, 0.42], [19.7, 0.34], [28.1, 0.26], [39.4, 0.19], [53.6, 0.13], [71.2, 0.09]]) {
    const late = Math.floor(ms * RATE / 1000);
    let soft = 0;
    for (let i = late; i < out.length; ++i) { soft += (dry[i - late] - soft) * 0.3; out[i] += soft * share * amount; }
  }
  return out;
}
function save(name, k, samples, peak) {
  let most = 0;
  for (const s of samples) most = Math.max(most, Math.abs(s));
  const tail = Math.floor(0.05 * RATE), n = samples.length;
  const body = Buffer.alloc(n * 2);
  for (let i = 0; i < n; ++i) {
    // Pressed a little, as anything this loud is
    const s = Math.tanh(samples[i] / most * 1.8) / Math.tanh(1.8) * peak * Math.min((n - i) / tail, 1);
    body.writeInt16LE(Math.round(s * 32767), i * 2);
  }
  const head = Buffer.alloc(44);
  head.write('RIFF', 0); head.writeUInt32LE(36 + body.length, 4); head.write('WAVEfmt ', 8); head.writeUInt32LE(16, 16); head.writeUInt16LE(1, 20); head.writeUInt16LE(1, 22);
  head.writeUInt32LE(RATE, 24); head.writeUInt32LE(RATE * 2, 28); head.writeUInt16LE(2, 32); head.writeUInt16LE(16, 34); head.write('data', 36); head.writeUInt32LE(body.length, 40);
  const folder = path.join(__dirname, '..', '..', 'Assets', 'Audio', 'World', name);
  fs.mkdirSync(folder, { recursive: true });
  fs.writeFileSync(path.join(folder, `${name}_${k}.wav`), Buffer.concat([head, body]));
}

for (let k = 1; k <= 4; ++k) {
  state = 7919 * k;
  const out = new Float64Array(Math.floor(2.3 * RATE));
  thump(out, 0, 0.9, range(95, 130), 0.05);
  for (let i = 0; i < 9; ++i) crack(out, Math.pow(unit(), 2) * 0.07, range(0.5, 1.3), range(0.004, 0.016), range(900, 2600));
  crack(out, 0, 1.6, 0.03, 500);
  // The pane coming apart
  for (let i = 0; i < 46; ++i) ring(out, 0.004 + Math.pow(unit(), 1.7) * 0.16, range(0.25, 1.3), range(0.08, 0.24), 0.6);
  // The pieces landing over the next second, and going over once or twice
  for (let i = 0; i < 74; ++i) {
    const size = 0.16 + 0.75 * Math.pow(unit(), 2);
    let at = 0.3 + 0.2 * unit() + 0.6 * Math.pow(unit(), 1.8), loud = range(0.05, 0.2) * (0.5 + size);
    for (let hop = 0, gap = range(0.05, 0.14); hop < 3 && loud > 0.02; ++hop, gap *= 0.55) {
      ring(out, at, size, loud, 0.35);
      crack(out, at, loud * 1.1, 0.0016, 2500);
      at += gap; loud *= range(0.3, 0.6);
    }
  }
  save('glass_break', k, room(out, 0.8), 0.86);
}
for (let k = 1; k <= 3; ++k) {
  state = 104729 * k;
  const out = new Float64Array(Math.floor(0.7 * RATE));
  // Thick glass: a dull knock, a tick, hardly a ring
  thump(out, 0, 1.0, range(190, 240), 0.03);
  thump(out, 0, 0.6, range(420, 520), 0.022);
  crack(out, 0, 0.9, 0.0035, 1200);
  for (let i = 0; i < 3; ++i) ring(out, 0.0005, range(1.4, 2.2), 0.14, 0.4);
  for (let i = 0; i < 5; ++i) ring(out, range(0.12, 0.4), range(0.12, 0.2), 0.02, 0.2);
  save('glass_hit', k, room(out, 0.6), 0.75);
}
