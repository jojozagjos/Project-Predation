// Makes the sounds of glass (Assets/Audio/World/glass_break, glass_hit): node Tools/Sounds/glass.js
const { RATE, seed, unit, range, ring, crack, thump, room, save } = require('./make.js');

for (let k = 1; k <= 4; ++k) {
  seed(7919 * k);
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
  seed(104729 * k);
  const out = new Float64Array(Math.floor(0.7 * RATE));
  // Thick glass: a dull knock, a tick, hardly a ring
  thump(out, 0, 1.0, range(190, 240), 0.03);
  thump(out, 0, 0.6, range(420, 520), 0.022);
  crack(out, 0, 0.9, 0.0035, 1200);
  for (let i = 0; i < 3; ++i) ring(out, 0.0005, range(1.4, 2.2), 0.14, 0.4);
  for (let i = 0; i < 5; ++i) ring(out, range(0.12, 0.4), range(0.12, 0.2), 0.02, 0.2);
  save('glass_hit', k, room(out, 0.6), 0.75);
}
