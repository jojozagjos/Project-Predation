// Makes the creatures' skin sets (Assets/Textures/skin_*), each tiling: node Tools/CreatureSkins/skins.js [set]
const fs = require('fs');
const path = require('path');
const zlib = require('zlib');

const N = 512;
const TAU = Math.PI * 2;
const clamp = (x, a, b) => Math.min(Math.max(x, a), b);
const smooth = (a, b, x) => { const t = clamp((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); };
const mix = (a, b, t) => a + (b - a) * t;
const wrap = (i, n) => ((i % n) + n) % n;

function hash(x, y, seed) {
  let h = (x * 374761393 + y * 668265263 + seed * 2147483647) | 0;
  h = Math.imul(h ^ (h >>> 13), 1274126177);
  h ^= h >>> 16;
  return (h >>> 0) / 4294967296;
}

// Smooth noise repeating every `cells`
function noise(u, v, cells, seed) {
  const x = u * cells, y = v * cells;
  const i = Math.floor(x), j = Math.floor(y);
  const f = x - i, g = y - j;
  const a = f * f * (3 - 2 * f), b = g * g * (3 - 2 * g);
  const at = (p, q) => hash(wrap(p, cells), wrap(q, cells), seed);
  return mix(mix(at(i, j), at(i + 1, j), a), mix(at(i, j + 1), at(i + 1, j + 1), a), b);
}
function clouds(u, v, cells, seed, octaves) {
  let sum = 0, amount = 0.5, total = 0;
  for (let k = 0; k < octaves; ++k) { sum += noise(u, v, cells << k, seed + k * 17) * amount; total += amount; amount *= 0.5; }
  return sum / total;
}
// The nearest and second nearest of scattered points, and which the nearest is
function cells(u, v, across, down, seed, jitter) {
  const x = u * across, y = v * down;
  const i = Math.floor(x), j = Math.floor(y);
  let d1 = 9, d2 = 9, id = 0, dx = 0, dy = 0;
  for (let q = -2; q <= 2; ++q) for (let p = -2; p <= 2; ++p) {
    const a = wrap(i + p, across), b = wrap(j + q, down);
    const px = i + p + 0.5 + (hash(a, b, seed) - 0.5) * jitter - x;
    const py = j + q + 0.5 + (hash(a, b, seed + 7) - 0.5) * jitter - y;
    const d = Math.hypot(px, py);
    if (d < d1) { d2 = d1; d1 = d; id = hash(a, b, seed + 13); dx = px; dy = py; } else if (d < d2) d2 = d;
  }
  return { d1, d2, id, dx, dy };
}

// Winding ridges, -1 to 1: noise left to sort itself into bands all of one width
const F = 256;
let folded = null;
function folds() {
  if (folded) return folded;
  let field = new Float32Array(F * F);
  for (let k = 0; k < F * F; ++k) field[k] = hash(k % F, Math.floor(k / F), 213) * 2 - 1;
  const blur = (from, r) => {
    let out = from;
    for (const [dx, dy] of [[1, 0], [0, 1], [1, 0], [0, 1]]) {
      const next = new Float32Array(F * F);
      for (let y = 0; y < F; ++y) for (let x = 0; x < F; ++x) {
        let sum = 0;
        for (let k = -r; k <= r; ++k) sum += out[wrap(y + k * dy, F) * F + wrap(x + k * dx, F)];
        next[y * F + x] = sum / (2 * r + 1);
      }
      out = next;
    }
    return out;
  };
  for (let step = 0; step < 26; ++step) {
    const near = blur(field, 2), far = blur(field, 5);
    for (let k = 0; k < F * F; ++k) field[k] = Math.tanh((near[k] - far[k]) * 9);
  }
  folded = blur(field, 1);
  return folded;
}

// Each gives a height (0 to 1), how light, and how rough
const sets = {
  // Thick skin: long folds across it, creases between them, a fine grain
  skin_hide(u, v) {
    const wu = u + (clouds(u, v, 3, 3, 4) - 0.5) * 0.2, wv = v + (clouds(u, v, 3, 9, 4) - 0.5) * 0.16;
    const crease = (across, down, seed, wide) => {
      const c = cells(wu, wv, across, down, seed, 1);
      const e = (c.d2 - c.d1) / (c.d1 + c.d2);
      // Deep in places, hardly there in others
      return 1 - (1 - smooth(0, wide, e)) * smooth(0.3, 0.62, clouds(u, v, 6, seed + 50, 3));
    };
    const a = crease(5, 13, 21, 0.3), b = crease(13, 30, 5, 0.42), c = cells(wu, wv, 64, 80, 8, 1);
    const fine = smooth(0, 0.6, (c.d2 - c.d1) / (c.d1 + c.d2));
    const worn = clouds(u, v, 5, 31, 4);
    const h = a * 0.5 + b * 0.3 + fine * 0.1 + worn * 0.14;
    return [h, 0.34 + 0.2 * a + 0.16 * b + 0.08 * fine + 0.34 * (worn - 0.5), 0.9 - 0.16 * a - 0.1 * b - 0.08 * fine];
  },
  // Overlapping scales in rows, each with a keel, none quite alike
  skin_scales(u, v) {
    const across = 16, down = 24;
    const wu = u + (clouds(u, v, 3, 43, 2) - 0.5) * 0.05, wv = v + (clouds(u, v, 3, 44, 2) - 0.5) * 0.05;
    const y = wv * down;
    // The row above lies over the row below
    for (let row = -2; row <= 0; ++row) {
      const j = Math.floor(y) + row;
      const x = wu * across + wrap(j, 2) * 0.5;
      for (const side of [0, -1, 1]) {
        const i = Math.floor(x) + side;
        const id = hash(wrap(i, across), wrap(j, down), 41);
        const cx = x - i - 0.5 + (hash(wrap(i, across), wrap(j, down), 47) - 0.5) * 0.12, cy = y - j;
        const long = 2.0 + 0.25 * id;
        const t = cy / long;
        if (t < 0 || t > 1) continue;
        const half = 0.53 * Math.sqrt(Math.max(1 - Math.pow(Math.max(t - 0.3, 0) / 0.7, 2.2), 0));
        if (Math.abs(cx) > half) continue;
        const rim = smooth(0, 1, clamp(Math.min((half - Math.abs(cx)) / 0.14, (1 - t) / 0.1), 0, 1));
        const keel = Math.exp(-cx * cx * 120) * smooth(0.2, 0.5, t) * (1 - smooth(0.85, 1, t));
        const h = 0.1 + 0.6 * t + 0.12 * rim + 0.1 * keel - 0.35 * cx * cx;
        return [h, 0.3 + 0.16 * (id - 0.5) + 0.3 * smooth(0.35, 0.95, t) + 0.1 * rim + 0.1 * keel, 0.7 - 0.24 * rim - 0.08 * keel];
      }
    }
    return [0.05, 0.22, 0.95];
  },
  // Beads close together, large among small, round
  skin_beads(u, v) {
    const c = cells(u, v, 15, 15, 61, 0.9), f = cells(u, v, 46, 46, 62, 0.9);
    const big = (c.d2 - c.d1) / (c.d1 + c.d2), small = (f.d2 - f.d1) / (f.d1 + f.d2);
    const size = 0.24 + 0.2 * c.id;
    const dome = Math.sqrt(clamp((big - size) / (1 - size), 0, 1));
    const lies = smooth(size - 0.03, size + 0.05, big);
    const little = Math.sqrt(clamp((small - 0.18) / 0.8, 0, 1));
    const h = mix(0.1 + 0.26 * little, 0.36 + 0.55 * dome, lies);
    return [h, mix(0.26 + 0.24 * little, 0.42 + 0.3 * dome + 0.24 * (c.id - 0.5), lies), mix(0.92 - 0.12 * little, 0.66 - 0.24 * dome, lies)];
  },
  // Shell: broad plates lapped and worn, fine cracks, pits
  skin_shell(u, v) {
    const wu = u + (clouds(u, v, 3, 71, 3) - 0.5) * 0.22, wv = v + (clouds(u, v, 3, 72, 3) - 0.5) * 0.18;
    const c = cells(wu, wv, 3, 6, 73, 0.85);
    const e = (c.d2 - c.d1) / (c.d1 + c.d2);
    const seam = smooth(0.0, 0.09, e);
    // Lifted at one edge, going under its neighbour at the other
    const lift = clamp(0.5 - c.dy * 0.7, 0, 1);
    // Rubbed and crazed all over, finer at the edges
    const craze = cells(wu, wv, 22, 30, 75, 1);
    const grown = smooth(0, 0.35, (craze.d2 - craze.d1) / (craze.d1 + craze.d2));
    const worn = clouds(u, v, 7, 77, 4);
    const pit = cells(u, v, 34, 34, 76, 1);
    const pits = (1 - smooth(0.05, 0.2 + 0.12 * pit.id, pit.d1)) * smooth(0.55, 0.75, pit.id);
    const h = 0.06 + seam * (0.4 + 0.34 * lift) + 0.03 * grown * seam + 0.1 * worn - 0.1 * pits * seam;
    return [h, 0.2 + seam * (0.24 + 0.12 * lift + 0.03 * grown + 0.12 * (c.id - 0.5)) + 0.4 * (worn - 0.5) - 0.1 * pits, 0.86 - 0.4 * seam + 0.16 * pits + 0.24 * (worn - 0.5)];
  },
  // A person's skin: pores between fine crossed lines, slack creases here and there, veins under it
  skin_person(u, v) {
    const wu = u + (clouds(u, v, 3, 103, 4) - 0.5) * 0.12, wv = v + (clouds(u, v, 3, 104, 4) - 0.5) * 0.12;
    const net = cells(wu, wv, 58, 46, 105, 1), pore = cells(u, v, 72, 72, 106, 1), fold = cells(wu, wv, 5, 17, 107, 1);
    const lines = smooth(0, 0.5, (net.d2 - net.d1) / (net.d1 + net.d2));
    const pores = (1 - smooth(0.04, 0.2, pore.d1)) * smooth(0.3, 0.7, pore.id);
    const slack = smooth(0.5, 0.68, clouds(u, v, 4, 108, 3));
    const crease = (1 - smooth(0, 0.22, (fold.d2 - fold.d1) / (fold.d1 + fold.d2))) * slack;
    const vein = (1 - smooth(0.0, 0.02, Math.abs(clouds(u, v, 4, 109, 4) - 0.5))) * smooth(0.48, 0.62, clouds(u, v, 3, 110, 2));
    const blotch = clouds(u, v, 5, 111, 4);
    const h = 0.42 + 0.07 * lines - 0.07 * pores - 0.22 * crease + 0.09 * vein + 0.12 * blotch;
    return [h, 0.5 + 0.05 * lines - 0.05 * pores - 0.13 * crease - 0.09 * vein + 0.32 * (blotch - 0.5), 0.62 + 0.1 * pores + 0.1 * crease + 0.24 * (blotch - 0.5)];
  },
  // Bare flesh: short bellies of muscle pulled past each other, a pale web of sinew in between, fine veins
  skin_sinew(u, v) {
    const wu = u + (clouds(u, v, 3, 81, 4) - 0.5) * 0.3, wv = v + (clouds(u, v, 4, 82, 4) - 0.5) * 0.2;
    const c = cells(wu, wv, 9, 4, 83, 0.95), s = cells(wu, wv, 26, 9, 87, 1);
    const big = (c.d2 - c.d1) / (c.d1 + c.d2), small = (s.d2 - s.d1) / (s.d1 + s.d2);
    const belly = Math.sqrt(smooth(0.0, 0.75, big));
    const bundle = Math.sqrt(smooth(0.0, 0.7, small));
    // Its grain, broken up, along the way it pulls
    const grain = noise(wu + 0.02 * noise(u, v, 40, 90), wv * 0.125, 160, 84) * 0.6 + noise(wu, wv, 90, 85) * 0.4;
    const web = (1 - smooth(0.02, 0.2, big)) * smooth(0.35, 0.65, clouds(u, v, 5, 86, 3));
    const vein = (1 - smooth(0.0, 0.016, Math.abs(clouds(u, v, 5, 88, 4) - 0.5))) * smooth(0.45, 0.62, clouds(u, v, 3, 89, 2));
    const worn = clouds(u, v, 6, 91, 4);
    const h = 0.1 + 0.4 * belly + 0.17 * bundle + 0.05 * grain + 0.1 * vein + 0.12 * worn;
    return [h, 0.24 + 0.2 * belly + 0.13 * bundle + 0.1 * (c.id - 0.5) + 0.05 * grain + 0.28 * web - 0.14 * vein + 0.2 * (worn - 0.5), 0.72 - 0.14 * belly - 0.06 * bundle + 0.16 * web + 0.12 * (worn - 0.5)];
  },
  // Coral: small cups close together, each with its ridges
  coral_polyps(u, v) {
    const c = cells(u, v, 17, 17, 201, 0.85);
    const e = (c.d2 - c.d1) / (c.d1 + c.d2);
    const wide = 0.26 + 0.12 * c.id;
    const wall = Math.exp(-Math.pow((c.d1 - wide) / 0.085, 2));
    const cup = 1 - smooth(wide * 0.4, wide, c.d1);
    const ridges = 0.5 + 0.5 * Math.cos(Math.atan2(c.dy, c.dx) * 12);
    const grain = clouds(u, v, 40, 205, 2), worn = clouds(u, v, 5, 207, 3);
    const h = 0.4 + 0.42 * wall - 0.34 * cup + 0.1 * ridges * smooth(0.08, 0.2, c.d1) + 0.06 * grain + 0.06 * smooth(0, 0.3, e);
    return [h, 0.42 + 0.3 * wall - 0.24 * cup + 0.1 * grain + 0.3 * (worn - 0.5), 0.9 - 0.12 * wall];
  },
  // Coral whose cups have run together into winding valleys
  coral_brain(u, v) {
    const f = folds();
    const at = (x, y) => f[wrap(y, F) * F + wrap(x, F)];
    const x = u * F - 0.5, y = v * F - 0.5, i = Math.floor(x), j = Math.floor(y);
    const fold = mix(mix(at(i, j), at(i + 1, j), x - i), mix(at(i, j + 1), at(i + 1, j + 1), x - i), y - j) * 0.5 + 0.5;
    const top = smooth(0.1, 0.75, fold), groove = smooth(0.9, 0.99, fold);
    const teeth = noise(u, v, 90, 214), worn = clouds(u, v, 5, 215, 3);
    return [0.12 + 0.72 * top - 0.12 * groove + 0.2 * teeth * top * (1 - top) * 4, 0.24 + 0.36 * top - 0.05 * groove + 0.1 * teeth + 0.2 * (worn - 0.5), 0.92 - 0.14 * top];
  },
  // Sponge: felted, holed all over, holes of two sizes
  coral_sponge(u, v) {
    const a = cells(u, v, 11, 11, 221, 1), b = cells(u, v, 34, 34, 222, 1);
    const big = 1 - smooth(0.12 + 0.12 * a.id, 0.22 + 0.16 * a.id, a.d1), small = 1 - smooth(0.12, 0.34, b.d1);
    const rim = Math.exp(-Math.pow((a.d1 - 0.28 - 0.16 * a.id) / 0.07, 2));
    const felt = clouds(u, v, 30, 223, 3), worn = clouds(u, v, 4, 224, 3);
    return [0.55 + 0.16 * rim - 0.5 * big - 0.22 * small * (1 - big) + 0.16 * felt, 0.46 + 0.12 * rim - 0.32 * big - 0.14 * small + 0.16 * (felt - 0.5) + 0.26 * (worn - 0.5), 0.95];
  },
};

const crcTable = Array.from({ length: 256 }, (_, n) => { let c = n; for (let k = 0; k < 8; ++k) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c >>> 0; });
function chunk(type, data) {
  const body = Buffer.concat([Buffer.from(type), data]);
  let c = 0xffffffff;
  for (const b of body) c = crcTable[(c ^ b) & 255] ^ (c >>> 8);
  const out = Buffer.alloc(body.length + 8);
  out.writeUInt32BE(data.length, 0);
  body.copy(out, 4);
  out.writeUInt32BE((c ^ 0xffffffff) >>> 0, body.length + 4);
  return out;
}
function png(file, pixels, channels) {
  const head = Buffer.alloc(13);
  head.writeUInt32BE(N, 0); head.writeUInt32BE(N, 4); head[8] = 8; head[9] = channels === 1 ? 0 : 2;
  const raw = Buffer.alloc((N * channels + 1) * N);
  for (let y = 0; y < N; ++y) {
    const row = y * (N * channels + 1);
    raw[row] = 1;
    for (let x = 0; x < N * channels; ++x) raw[row + 1 + x] = (pixels[y * N * channels + x] - (x >= channels ? pixels[y * N * channels + x - channels] : 0)) & 255;
  }
  fs.writeFileSync(file, Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', head), chunk('IDAT', zlib.deflateSync(raw, { level: 9 })), chunk('IEND', Buffer.alloc(0))]));
}

const root = path.join(__dirname, '..', '..', 'Assets', 'Textures');
for (const [name, make] of Object.entries(sets)) {
  if (process.argv[2] && process.argv[2] !== name) continue;
  const h = new Float32Array(N * N), light = new Float32Array(N * N), rough = new Float32Array(N * N);
  let sum = 0;
  for (let y = 0; y < N; ++y) for (let x = 0; x < N; ++x) {
    const [a, b, c] = make((x + 0.5) / N, (y + 0.5) / N);
    const k = y * N + x;
    h[k] = a; light[k] = clamp(b, 0.05, 1); rough[k] = clamp(c, 0, 1);
    sum += light[k];
  }
  // All of the same lightness on average, so a skin's colour is the creature's own
  const even = 0.6 / (sum / (N * N));
  const colour = new Uint8Array(N * N * 3), normal = new Uint8Array(N * N * 3), roughness = new Uint8Array(N * N);
  const steep = 7;
  for (let y = 0; y < N; ++y) for (let x = 0; x < N; ++x) {
    const k = y * N + x;
    const l = clamp(light[k] * even, 0.02, 1);
    // The deep places a little warmer
    const deep = 1 - smooth(0.25, 0.7, l);
    const byte = (c) => Math.round(255 * Math.pow(clamp(c, 0, 1), 1 / 2.2));
    colour[k * 3] = byte(l * (1 + 0.1 * deep)); colour[k * 3 + 1] = byte(l * (1 - 0.05 * deep)); colour[k * 3 + 2] = byte(l * (1 - 0.1 * deep));
    const at = (p, q) => h[wrap(q, N) * N + wrap(p, N)];
    const sx = ((at(x + 1, y) - at(x - 1, y)) * 2 + at(x + 1, y + 1) - at(x - 1, y + 1) + at(x + 1, y - 1) - at(x - 1, y - 1)) / 8 * steep * 2;
    const sy = ((at(x, y + 1) - at(x, y - 1)) * 2 + at(x + 1, y + 1) - at(x + 1, y - 1) + at(x - 1, y + 1) - at(x - 1, y - 1)) / 8 * steep * 2;
    const len = Math.hypot(sx, sy, 1);
    normal[k * 3] = Math.round((-sx / len * 0.5 + 0.5) * 255); normal[k * 3 + 1] = Math.round((sy / len * 0.5 + 0.5) * 255); normal[k * 3 + 2] = Math.round((1 / len * 0.5 + 0.5) * 255);
    roughness[k] = Math.round(rough[k] * 255);
  }
  const folder = path.join(root, name);
  fs.mkdirSync(folder, { recursive: true });
  png(path.join(folder, name + '_BaseColor.png'), colour, 3);
  png(path.join(folder, name + '_Normal.png'), normal, 3);
  png(path.join(folder, name + '_Roughness.png'), roughness, 1);
  console.log(name);
}
