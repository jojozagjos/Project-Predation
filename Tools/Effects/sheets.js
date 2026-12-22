// Makes the effects' animated sheets (Assets/Textures/effects): node Tools/Effects/sheets.js [flame|fireball|puff|spray]
// Each is eight by eight frames of a small fluid simulation. Red: heat. Green: how thick. Blue: how lit from above.
const fs = require('fs');
const path = require('path');
const zlib = require('zlib');

const N = 192;      // cells across the simulation
const FRAME = 128;  // pixels across a frame
const ACROSS = 8;
const FRAMES = ACROSS * ACROSS;
const clamp = (x, a, b) => Math.min(Math.max(x, a), b);
const smooth = (a, b, x) => { const t = clamp((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); };
const mix = (a, b, t) => a + (b - a) * t;

function randomFrom(seed) {
  let s = seed >>> 0;
  return () => { s = (s + 0x6D2B79F5) >>> 0; let t = Math.imul(s ^ (s >>> 15), 1 | s); t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t; return ((t ^ (t >>> 14)) >>> 0) / 4294967296; };
}
function hash(x, y, z, seed) {
  let h = (x * 374761393 + y * 668265263 + z * 1274126177 + seed * 974711) | 0;
  h = Math.imul(h ^ (h >>> 13), 1274126177);
  return ((h ^ (h >>> 16)) >>> 0) / 4294967296;
}
function noise(x, y, z, seed) {
  const i = Math.floor(x), j = Math.floor(y), k = Math.floor(z);
  const f = x - i, g = y - j, h = z - k;
  const a = f * f * (3 - 2 * f), b = g * g * (3 - 2 * g), c = h * h * (3 - 2 * h);
  const at = (p, q, r) => hash(i + p, j + q, k + r, seed);
  const flat = (r) => mix(mix(at(0, 0, r), at(1, 0, r), a), mix(at(0, 1, r), at(1, 1, r), a), b);
  return mix(flat(0), flat(1), c);
}

// Air on a grid, y up, its edges open
class Fluid {
  constructor() {
    const n = N * N;
    this.u = new Float32Array(n); this.v = new Float32Array(n);
    this.heat = new Float32Array(n); this.thick = new Float32Array(n);
    this.p = new Float32Array(n); this.div = new Float32Array(n); this.curl = new Float32Array(n);
    this.a = new Float32Array(n); this.b = new Float32Array(n);
  }
  sample(f, x, y) {
    x = clamp(x, 0, N - 1.001); y = clamp(y, 0, N - 1.001);
    const i = x | 0, j = y | 0, s = x - i, t = y - j, k = j * N + i;
    return (f[k] * (1 - s) + f[k + 1] * s) * (1 - t) + (f[k + N] * (1 - s) + f[k + N + 1] * s) * t;
  }
  carry(from, into, dt) {
    for (let j = 0; j < N; ++j) for (let i = 0; i < N; ++i) {
      const k = j * N + i;
      const x = i - this.u[k] * dt * 0.5, y = j - this.v[k] * dt * 0.5;
      into[k] = this.sample(from, i - this.sample(this.u, x, y) * dt, j - this.sample(this.v, x, y) * dt);
    }
  }
  step(dt, look) {
    const { u, v, heat, thick, p, div, curl } = this;
    // Swirls kept from dying away
    for (let j = 1; j < N - 1; ++j) for (let i = 1; i < N - 1; ++i) { const k = j * N + i; curl[k] = 0.5 * (v[k + 1] - v[k - 1] - u[k + N] + u[k - N]); }
    for (let j = 2; j < N - 2; ++j) for (let i = 2; i < N - 2; ++i) {
      const k = j * N + i;
      let gx = Math.abs(curl[k + 1]) - Math.abs(curl[k - 1]), gy = Math.abs(curl[k + N]) - Math.abs(curl[k - N]);
      const l = Math.hypot(gx, gy) + 1e-4; gx /= l; gy /= l;
      u[k] += dt * look.swirl * gy * curl[k];
      v[k] += dt * (look.swirl * -gx * curl[k] + look.lift * heat[k] + look.drift * thick[k]);
    }
    const slow = Math.exp(-look.drag * dt);
    for (let k = 0; k < u.length; ++k) { u[k] *= slow; v[k] *= slow; }
    for (let j = 1; j < N - 1; ++j) for (let i = 1; i < N - 1; ++i) { const k = j * N + i; div[k] = -0.5 * (u[k + 1] - u[k - 1] + v[k + N] - v[k - N]); }
    for (let pass = 0; pass < 36; ++pass) for (let odd = 0; odd < 2; ++odd)
      for (let j = 1; j < N - 1; ++j) for (let i = 1 + ((j + odd) & 1); i < N - 1; i += 2) { const k = j * N + i; p[k] += 1.72 * ((div[k] + p[k - 1] + p[k + 1] + p[k - N] + p[k + N]) * 0.25 - p[k]); }
    for (let j = 1; j < N - 1; ++j) for (let i = 1; i < N - 1; ++i) { const k = j * N + i; u[k] -= 0.5 * (p[k + 1] - p[k - 1]); v[k] -= 0.5 * (p[k + N] - p[k - N]); }
    this.carry(u, this.a, dt); this.carry(v, this.b, dt);
    [this.u, this.a] = [this.a, this.u]; [this.v, this.b] = [this.b, this.v];
    this.carry(heat, this.a, dt); this.carry(thick, this.b, dt);
    [this.heat, this.a] = [this.a, this.heat]; [this.thick, this.b] = [this.b, this.thick];
    const h = this.heat, d = this.thick;
    for (let k = 0; k < h.length; ++k) {
      // Cooling fast while hot, giving smoke as it goes
      const lost = Math.min(h[k], dt * (look.cool * h[k] + look.quench));
      h[k] -= lost; d[k] = d[k] * Math.exp(-look.thin * dt) + lost * look.soot;
    }
  }
}

// Heat and thickness as pictures, and how much light from above and one side comes through to each place
function picture(fluid) {
  const heat = new Float32Array(FRAME * FRAME), thick = new Float32Array(FRAME * FRAME), lit = new Float32Array(FRAME * FRAME);
  const k = N / FRAME;
  for (let y = 0; y < FRAME; ++y) for (let x = 0; x < FRAME; ++x) {
    const i = (x + 0.5) * k - 0.5, j = (FRAME - y - 0.5) * k - 0.5, at = y * FRAME + x;
    // Nothing touches a frame's edge
    const rim = smooth(0, 9, Math.min(x, y, FRAME - 1 - x, FRAME - 1 - y));
    heat[at] = fluid.sample(fluid.heat, i, j) * rim;
    thick[at] = fluid.sample(fluid.thick, i, j) * rim;
    let over = 0;
    for (let s = 1; s <= 14; ++s) over += fluid.sample(fluid.thick, i - s * 1.7, j + s * 2.6);
    lit[at] = Math.exp(-over * 0.17);
  }
  return { heat, thick, lit };
}
// Several thin fires one behind another
function together(list) {
  const out = list[0];
  for (let n = 1; n < list.length; ++n) {
    const w = 0.85 - n * 0.2;
    for (let k = 0; k < out.heat.length; ++k) {
      const a = out.thick[k], b = list[n].thick[k] * w;
      out.lit[k] = (out.lit[k] * (a + 1e-4) + list[n].lit[k] * b) / (a + b + 1e-4);
      out.heat[k] = 1 - (1 - clamp(out.heat[k], 0, 1)) * (1 - clamp(list[n].heat[k] * w, 0, 1));
      out.thick[k] = a + b;
    }
  }
  return out;
}

function simulate(seeds, look, begin, feed, frames, warm) {
  const runs = seeds.map((seed) => {
    const fluid = new Fluid(), random = randomFrom(seed);
    begin(fluid, random, seed);
    let t = 0;
    const kept = [];
    for (let f = -warm; f < frames; ++f) {
      for (let s = 0; s < look.steps; ++s) { feed(fluid, t, seed); fluid.step(look.dt, look); t += look.dt; }
      if (f >= 0) kept.push(picture(fluid));
    }
    return kept;
  });
  return runs[0].map((_, f) => together(runs.map((r) => r[f])));
}

const sheets = {
  // Burning on and on, the end run into the start
  flame() {
    const look = { dt: 1, steps: 2, swirl: 0.32, lift: 0.105, drift: 0, drag: 0.012, cool: 0.012, quench: 0.0068, soot: 0.16, thin: 0.035 };
    const feed = (f, t, seed) => {
      for (let j = 6; j < 26; ++j) for (let i = 0; i < N; ++i) {
        const x = (i - N / 2) / (N * 0.24);
        // Lowest in its middle, where it burns off the ground
        if (j < 8 + 9 * x * x || j > 17 + 7 * x * x) continue;
        const hot = (1 - smooth(0.55, 1, Math.abs(x))) * smooth(0.3, 0.62, noise(i * 0.075, t * 0.03, 0, seed) * 0.65 + noise(i * 0.2, t * 0.08, 3, seed) * 0.35 + 0.1);
        const k = j * N + i;
        f.heat[k] = Math.max(f.heat[k], hot);
        f.v[k] += hot * 0.05;
        f.u[k] += (noise(i * 0.05, j * 0.1, t * 0.06, seed + 9) - 0.5) * 0.35;
      }
      // The air about it never still
      for (let j = 15; j < N; j += 1) for (let i = 0; i < N; ++i) f.u[j * N + i] += (noise(i * 0.03, j * 0.03, t * 0.05, seed + 5) - 0.5) * 0.06;
    };
    const extra = 20;
    const all = simulate([11, 29, 47], look, () => {}, feed, FRAMES + extra, 90);
    return all.slice(0, FRAMES).map((frame, f) => {
      if (f < FRAMES - extra) return all[f + extra];
      const t = (f - (FRAMES - extra)) / extra, a = all[f + extra], b = all[f - (FRAMES - extra)];
      const out = { heat: new Float32Array(a.heat.length), thick: new Float32Array(a.heat.length), lit: new Float32Array(a.heat.length) };
      for (let k = 0; k < out.heat.length; ++k) for (const c of ['heat', 'thick', 'lit']) out[c][k] = mix(a[c][k], b[c][k], smooth(0, 1, t));
      return out;
    }).map((frame) => {
      // Its foot faded into what it burns on
      for (let y = 0; y < FRAME; ++y) for (let x = 0; x < FRAME; ++x) { const k = y * FRAME + x, foot = smooth(4, 26, FRAME - 1 - y); frame.heat[k] *= foot; frame.thick[k] *= foot; }
      return frame;
    });
  },
  // A gout of burning fuel, rolling up into its own smoke
  fireball() {
    const look = { dt: 1, steps: 2, swirl: 0.42, lift: 0.028, drift: 0.002, drag: 0.012, cool: 0.013, quench: 0.0055, soot: 0.62, thin: 0.013 };
    const begin = (f, random, seed) => {
      for (let j = 0; j < N; ++j) for (let i = 0; i < N; ++i) {
        const x = (i - N / 2) / N, y = (j - N * 0.42) / N, r = Math.hypot(x, y), k = j * N + i;
        const a = Math.atan2(y, x);
        const edge = 0.18 + 0.14 * (noise(Math.cos(a) * 2.2 + 9, Math.sin(a) * 2.2 + 9, 1, seed) - 0.35);
        const in_ = 1 - smooth(edge * 0.55, edge, r);
        f.heat[k] = in_ * (0.75 + 0.5 * noise(i * 0.07, j * 0.07, 0, seed));
        const out = 7.5 * in_ * (0.4 + 1.3 * noise(Math.cos(a) * 3 + 5, Math.sin(a) * 3 + 5, 3, seed));
        f.u[k] = x / (r + 0.02) * out * smooth(0, 0.05, r) + (noise(i * 0.06, j * 0.06, 7, seed) - 0.5) * 4.5 * in_;
        f.v[k] = y / (r + 0.02) * out * smooth(0, 0.05, r) + (noise(i * 0.06, j * 0.06, 13, seed) - 0.5) * 4.5 * in_;
      }
    };
    return simulate([5, 83], look, begin, () => {}, FRAMES, 0);
  },
  // Dust or smoke knocked out of something, billowing and thinning
  puff() {
    const look = { dt: 1, steps: 2, swirl: 0.4, lift: 0, drift: 0.004, drag: 0.02, cool: 0, quench: 0, soot: 0, thin: 0.012 };
    const begin = (f, random, seed) => {
      for (let j = 0; j < N; ++j) for (let i = 0; i < N; ++i) {
        const x = (i - N / 2) / N, y = (j - N * 0.46) / N, r = Math.hypot(x, y), k = j * N + i;
        const a = Math.atan2(y, x);
        const edge = 0.17 + 0.16 * (noise(Math.cos(a) * 2.5 + 9, Math.sin(a) * 2.5 + 9, 1, seed) - 0.3);
        const in_ = 1 - smooth(edge * 0.4, edge, r);
        f.thick[k] = in_ * (0.5 + noise(i * 0.09, j * 0.09, 0, seed));
        const out = 9.5 * in_ * (0.3 + 1.5 * noise(Math.cos(a) * 3.5 + 5, Math.sin(a) * 3.5 + 5, 3, seed));
        f.u[k] = x / (r + 0.02) * out * smooth(0, 0.05, r) + (noise(i * 0.07, j * 0.07, 7, seed) - 0.5) * 5 * in_;
        f.v[k] = y / (r + 0.02) * out * smooth(0, 0.05, r) + (noise(i * 0.07, j * 0.07, 13, seed) - 0.5) * 5 * in_;
      }
    };
    return simulate([17, 61], look, begin, () => {}, FRAMES, 0);
  },
};

// Liquid thrown upward out of one place, sixteen ways it might break up: red how deep, green where it is, blue its fine mist
function spray() {
  const W = FRAME * ACROSS, cell = W / 4;
  const pixels = Buffer.alloc(W * W * 4, 0);
  for (let n = 0; n < 16; ++n) {
    const random = randomFrom(n * 7919 + 3);
    const deep = new Float32Array(cell * cell), mist = new Float32Array(cell * cell);
    const blob = (x, y, r, sx, sy, w) => {
      const reach = r * 2.2, stretch = 1 + w;
      for (let j = Math.max(0, Math.floor(y - reach * stretch)); j <= Math.min(cell - 1, y + reach * stretch); ++j)
        for (let i = Math.max(0, Math.floor(x - reach * stretch)); i <= Math.min(cell - 1, x + reach * stretch); ++i) {
          const dx = i + 0.5 - x, dy = j + 0.5 - y;
          const along = (dx * sx + dy * sy) / stretch, across = dx * sy - dy * sx;
          const d = (along * along + across * across) / (r * r);
          if (d < 4) deep[j * cell + i] += Math.pow(1 - d / 4, 3) * Math.min(r / 3.2, 1.6);
        }
    };
    const fromX = cell * 0.5, fromY = cell * 0.88;
    const strands = 16 + Math.floor(random() * 10), lean = (random() - 0.5) * 0.5;
    for (let s = 0; s < strands; ++s) {
      const angle = lean + (random() + random() - 1) * 0.85, reach = cell * (0.25 + 0.55 * random());
      let x = fromX + (random() - 0.5) * 9, y = fromY;
      let dx = Math.sin(angle), dy = -Math.cos(angle);
      let r = 0.9 + 2.1 * random() * random();
      const bend = (random() - 0.5) * 0.012;
      // Drawn out into a thread that necks and beads
      for (let along = 0; along < reach; along += 1.6) {
        const t = along / reach;
        const neck = 0.55 + 0.45 * Math.sin(along * (0.16 + 0.05 * s % 0.1) + s * 2.1);
        if (t < 0.55 || neck > 0.62) blob(x, y, Math.max(r * (1 - 0.72 * t) * (0.45 + 0.6 * neck), 0.75), dx, dy, 0.4);
        const turn = Math.atan2(dx, -dy) + bend * 1.6;
        dx = Math.sin(turn); dy = -Math.cos(turn);
        x += dx * 1.6; y += dy * 1.6;
      }
      // What has come off its end
      for (let d = 0, count = 3 + Math.floor(random() * 6); d < count; ++d) {
        const on = 4 + random() * cell * 0.16;
        blob(x + dx * on + (random() - 0.5) * 12, y + dy * on + (random() - 0.5) * 12, 0.7 + 1.5 * random() * random(), dx, dy, 0.7 * random());
      }
    }
    for (let d = 0; d < 260; ++d) {
      const angle = lean + (random() + random() + random() - 1.5) * 1.1, on = cell * 0.78 * Math.sqrt(random());
      blob(fromX + Math.sin(angle) * on, fromY - Math.cos(angle) * on, 0.5 + 0.9 * random() * random() * random(), Math.sin(angle), -Math.cos(angle), random());
    }
    for (let j = 0; j < cell; ++j) for (let i = 0; i < cell; ++i) {
      const x = (i - fromX) / cell, y = (fromY - j) / cell, r = Math.hypot(x, y);
      const wide = Math.abs(Math.atan2(x, Math.max(y, 0.001)) - lean);
      mist[j * cell + i] = (1 - smooth(0.2, 0.85, r)) * smooth(-0.06, 0.06, y) * (1 - smooth(0.35, 1.05, wide)) * smooth(0.25, 0.8, noise(i * 0.035, j * 0.035, n, 5) * 0.6 + noise(i * 0.1, j * 0.1, n, 9) * 0.4);
    }
    const ox = (n % 4) * cell, oy = Math.floor(n / 4) * cell;
    for (let j = 0; j < cell; ++j) for (let i = 0; i < cell; ++i) {
      const k = ((oy + j) * W + ox + i) * 4, h = deep[j * cell + i];
      const rim = smooth(0, 6, Math.min(i, j, cell - 1 - i, cell - 1 - j));
      pixels[k] = clamp(Math.sqrt(h) * 0.62 * rim, 0, 1) * 255;
      pixels[k + 1] = smooth(0.1, 0.34, h) * rim * 255;
      pixels[k + 2] = clamp(mist[j * cell + i] * rim, 0, 1) * 255;
      pixels[k + 3] = 255;
    }
  }
  return { pixels, wide: W };
}

function lay(frames) {
  const W = FRAME * ACROSS;
  const pixels = Buffer.alloc(W * W * 4, 0);
  frames.forEach((frame, f) => {
    const ox = (f % ACROSS) * FRAME, oy = Math.floor(f / ACROSS) * FRAME;
    for (let y = 0; y < FRAME; ++y) for (let x = 0; x < FRAME; ++x) {
      const k = ((oy + y) * W + ox + x) * 4, a = y * FRAME + x;
      pixels[k] = clamp(frame.heat[a], 0, 1) * 255;
      pixels[k + 1] = clamp(1 - Math.exp(-frame.thick[a] * 1.6), 0, 1) * 255;
      pixels[k + 2] = clamp(frame.lit[a], 0, 1) * 255;
      pixels[k + 3] = 255;
    }
  });
  return { pixels, wide: W };
}

function png({ pixels, wide }) {
  const table = []; for (let n = 0; n < 256; ++n) { let c = n; for (let k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1; table[n] = c >>> 0; }
  const crc = (b) => { let c = 0xFFFFFFFF; for (const x of b) c = table[(c ^ x) & 255] ^ (c >>> 8); return (c ^ 0xFFFFFFFF) >>> 0; };
  const chunk = (type, data) => { const head = Buffer.alloc(4); head.writeUInt32BE(data.length); const body = Buffer.concat([Buffer.from(type), data]); const tail = Buffer.alloc(4); tail.writeUInt32BE(crc(body)); return Buffer.concat([head, body, tail]); };
  const high = pixels.length / 4 / wide, raw = Buffer.alloc((wide * 3 + 1) * high);
  for (let y = 0; y < high; ++y) for (let x = 0; x < wide; ++x) for (let c = 0; c < 3; ++c) raw[y * (wide * 3 + 1) + 1 + x * 3 + c] = pixels[(y * wide + x) * 4 + c];
  const header = Buffer.alloc(13); header.writeUInt32BE(wide, 0); header.writeUInt32BE(high, 4); header[8] = 8; header[9] = 2;
  return Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', header), chunk('IDAT', zlib.deflateSync(raw, { level: 9 })), chunk('IEND', Buffer.alloc(0))]);
}

const only = process.argv[2];
for (const name of ['flame', 'fireball', 'puff', 'spray']) {
  if (only && only !== name) continue;
  const file = path.join(__dirname, '..', '..', 'Assets', 'Textures', 'effects', name + '.png');
  fs.writeFileSync(file, png(name === 'spray' ? spray() : lay(sheets[name]())));
  console.log(name, 'done');
}
