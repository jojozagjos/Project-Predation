// Makes the cut-out pictures the small animals and the sea's weed are drawn with: node Tools/CreatureSkins/cards.js [name]
const fs = require('fs');
const path = require('path');
const zlib = require('zlib');

const TAU = Math.PI * 2;
const clamp = (x, a, b) => Math.min(Math.max(x, a), b);
const smooth = (a, b, x) => { const t = clamp((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); };
const mix = (a, b, t) => a + (b - a) * t;
function hash(x, y, seed) {
  let h = (x * 374761393 + y * 668265263 + seed * 2147483647) | 0;
  h = Math.imul(h ^ (h >>> 13), 1274126177);
  h ^= h >>> 16;
  return (h >>> 0) / 4294967296;
}
function noise(x, y, seed) {
  const i = Math.floor(x), j = Math.floor(y), f = x - i, g = y - j;
  const a = f * f * (3 - 2 * f), b = g * g * (3 - 2 * g);
  return mix(mix(hash(i, j, seed), hash(i + 1, j, seed), a), mix(hash(i, j + 1, seed), hash(i + 1, j + 1, seed), a), b);
}
const clouds = (x, y, seed) => noise(x, y, seed) * 0.55 + noise(x * 2.1, y * 2.1, seed + 3) * 0.3 + noise(x * 4.3, y * 4.3, seed + 5) * 0.15;

// One feather seen flat: `x` across it (-1 to 1), `y` from its root (0) to its end (1); null off it
function feather(x, y, id, point) {
  if (y < 0 || y > 1) return null;
  const half = 0.98 * Math.sqrt(clamp(1 - Math.pow(Math.max(y - point, 0) / (1 - point), 2), 0, 1));
  if (Math.abs(x) > half) return null;
  const shaft = Math.exp(-x * x * 900);
  const barbs = 0.5 + 0.5 * Math.sin((y * 26 - Math.abs(x) * 5) * TAU + id * 9);
  const lit = x < 0 ? 0.06 : -0.03;
  return 0.74 + lit + 0.05 * barbs + 0.14 * (id - 0.5) - 0.2 * shaft - 0.3 * smooth(0.72, 1, Math.abs(x) / Math.max(half, 0.01)) - 0.12 * smooth(0.85, 1, y);
}

const cards = {
  // Top left a wing (root to tip, front to back), beside it a tail and a coat of small feathers;
  // below a fish's side (head to tail, back to belly), its tail and a fin
  wildlife: { size: 1024, at(u, v) {
    if (u < 0.5 && v < 0.5) return wing(u * 2, v * 2);
    if (u < 0.75 && v < 0.5) return fan((u - 0.5) * 4, v * 2);
    if (v < 0.5) return u > 0.97 && v < 0.04 ? [1, 1] : coat((u - 0.75) * 4, v * 2);
    if (u < 0.5) return flank(u * 2, v * 2 - 1);
    if (u < 0.75) return tail((u - 0.5) * 4, v * 2 - 1);
    return fin((u - 0.75) * 4, v * 2 - 1);
  } },
  // Four across: a leaf of kelp, two tufts of sea grass, a frond of red weed; foot at the bottom
  sea_weed: { size: 1024, wide: 1024, high: 512, at(u, v) {
    const k = Math.min(Math.floor(u * 4), 3);
    const x = u * 4 - k, y = 1 - v;
    return k === 0 ? kelp(x, y) : k === 3 ? frond(x, y) : grass(x, y, k);
  } },
};

function wing(s, c) {
  let best = null;
  // The long ones behind, each lying over the next one out
  for (let i = 17; i >= 0; --i) {
    const at = (i + 0.5) / 18;
    const out = Math.max(at - 0.55, 0) / 0.45;
    const lean = out * 0.55;
    const x = (s - at - (c - 0.35) * lean * 0.5) * 18 / (1.05 - 0.25 * out * c);
    const f = feather(x * 0.82, (c - 0.28) / (0.7 - 0.05 * hash(i, 1, 3)), hash(i, 0, 3), 0.62 + 0.2 * out);
    if (f !== null) best = [f - 0.1 * out, 1];
  }
  // Two rows of short ones over their roots
  for (const [from, long, many, seed] of [[0.2, 0.34, 26, 5], [0.08, 0.26, 32, 6]]) {
    for (let i = 0; i < many; ++i) {
      const f = feather((s - (i + 0.5) / many) * many * 0.8, (c - from) / long, hash(i, seed, 7), 0.5);
      if (f !== null) best = [f + 0.05, 1];
    }
  }
  if (c < 0.2) best = [0.78 + 0.1 * clouds(s * 40, c * 40, 9) - 0.1, 1];
  // The end rounded off at its front
  if (best !== null && c < 0.5 * smooth(0.86, 1.02, s)) return [0.6, 0];
  return best || [0.6, 0];
}
function fan(s, c) {
  let best = null;
  for (const i of [0, 9, 1, 8, 2, 7, 3, 6, 4, 5]) {
    const lean = (i - 4.5) / 4.5;
    const middle = 0.5 + lean * (0.06 + 0.36 * c);
    const f = feather((s - middle) / 0.075, c / (0.97 - 0.08 * Math.abs(lean)), hash(i, 2, 11), 0.8);
    if (f !== null) best = [f, 1];
  }
  return best || [0.6, 0];
}
function coat(s, c) {
  const down = 14, across = 9;
  for (let row = -2; row <= 0; ++row) {
    const j = Math.floor(c * down) + row;
    const x = s * across + ((j % 2) + 2) % 2 * 0.5;
    const i = Math.floor(x);
    const f = feather((x - i - 0.5) * 1.9, (c * down - j) / 2.6, hash(((i % across) + across) % across, ((j % down) + down) % down, 13), 0.35);
    if (f !== null) return [f, 1];
  }
  return [0.5, 1];
}
function flank(s, c) {
  let l = 0.72;
  // Its scales, lapped towards the tail
  const across = 44, down = 22;
  for (let k = 0; k >= -1; --k) {
    const i = Math.floor(s * across) - k - 1;
    const y = c * down + (((i % 2) + 2) % 2) * 0.5;
    const j = Math.floor(y);
    const dx = s * across - i - 0.35, dy = y - j - 0.5;
    const d = Math.hypot(dx * 0.75, dy);
    if (dx < 0 || d > 0.9) continue;
    l = 0.6 + 0.24 * hash(i, j, 21) + 0.2 * smooth(0.25, 0.55, d) - 0.32 * smooth(0.56, 0.68, d);
    break;
  }
  // The line along its side
  l -= 0.2 * Math.exp(-Math.pow((c - 0.42 - 0.08 * Math.sin(s * 3)) / 0.012, 2)) * smooth(0.28, 0.34, s);
  // Its head bare: cheek, gill and mouth
  const gill = 0.265 - 0.7 * Math.pow(c - 0.5, 2);
  if (s < gill) {
    l = 0.74 + 0.12 * (clouds(s * 60, c * 30, 23) - 0.5);
    l -= 0.12 * Math.exp(-Math.pow((s - gill + 0.055 + 0.03 * Math.sin(c * 9)) / 0.007, 2));
    if (Math.abs(c - 0.56 - s * 0.7) < 0.012 && s < 0.08) l = 0.12;
    if (Math.hypot((s - 0.045) / 0.6, c - 0.4) < 0.014) l = 0.15;
  }
  l -= 0.5 * Math.exp(-Math.pow((s - gill) / 0.007, 2)) * smooth(0.12, 0.25, c) * (1 - smooth(0.78, 0.92, c));
  const eye = Math.hypot((s - 0.115) * 1.0, (c - 0.4) * 0.5);
  if (eye < 0.03) l = eye < 0.017 ? 0.02 : eye < 0.026 ? 0.62 : 0.3;
  if (Math.hypot(s - 0.109, (c - 0.385) * 0.5) < 0.005) l = 1;
  return [clamp(l, 0, 1), 1];
}
const rays = (a, many) => 0.5 + 0.5 * Math.cos(a * many * TAU);
function tail(s, c) {
  // Forked, its rays spreading from where it joins
  const y = Math.abs(c - 0.5) * 2;
  const end = 0.62 + 0.36 * Math.pow(y, 1.5);
  const top = 0.16 + 0.84 * smooth(0, 0.75, s);
  const ragged = 0.03 * noise(c * 40, 1, 31);
  if (s > end - ragged || y > top) return [0.6, 0];
  const r = rays(y / Math.max(top, 0.05), 9);
  return [0.55 + 0.3 * r - 0.2 * smooth(0.6, 1, s / end) + 0.08 * clouds(s * 20, c * 20, 32), 1];
}
function fin(s, c) {
  // Along the back: high in front, falling away behind; its foot at the bottom
  const up = 1 - c;
  const x = clamp(s - up * 0.22, 0, 1);
  const high = Math.pow(clamp(x / 0.16, 0, 1), 0.7) * (1 - 0.72 * smooth(0.2, 1, x));
  const r = rays(x, 13);
  if (s - up * 0.22 < 0 || up > high * (0.86 + 0.12 * r)) return [0.6, 0];
  return [0.5 + 0.34 * r - 0.14 * up, 1];
}
function kelp(x, y) {
  const middle = 0.5 + 0.03 * Math.sin(y * 9);
  const wide = 0.4 * Math.pow(Math.sin(Math.PI * Math.pow(clamp(0.03 + 0.97 * y, 0, 1), 0.55)), 0.8) + 0.012;
  const edge = wide * (0.9 + 0.1 * Math.sin(y * 70) + 0.06 * noise(y * 60, x > middle ? 1 : 2, 41));
  // The bladder it floats by, at its foot
  const float = Math.hypot((x - 0.5) * 1.0, (y - 0.06) * 2) < 0.085;
  const d = Math.abs(x - middle);
  if (!float && (d > edge || y > 0.985)) return [0.6, 0];
  if (float) return [0.72 + 0.25 * smooth(0.08, 0, Math.hypot(x - 0.47, (y - 0.07) * 2)), 1];
  // Wrinkled out from the rib
  const wrinkle = 0.5 + 0.5 * Math.sin((y * 34 - d * 9) + 5 * clouds(x * 8, y * 14, 42));
  const holes = clouds(x * 14, y * 26, 44);
  if (d > edge * 0.45 && holes > 0.8) return [0.6, 0];
  return [0.5 + 0.24 * wrinkle + 0.2 * Math.exp(-Math.pow(d / 0.018, 2)) - 0.18 * smooth(0.75, 1, d / edge) + 0.3 * (clouds(x * 6, y * 10, 43) - 0.5), 1];
}
function grass(x, y, k) {
  let best = null;
  for (let i = 0; i < 15; ++i) {
    const r = (n) => hash(i, n, 50 + k);
    const tall = 0.5 + 0.48 * r(1);
    if (y > tall) continue;
    const t = y / tall;
    const foot = 0.3 + 0.4 * r(2), lean = (foot - 0.5) * 1.1 + (r(3) - 0.5) * 0.5;
    const middle = foot + lean * t * t * 0.8 + 0.02 * Math.sin(t * 6 + r(4) * 9);
    const wide = (0.017 + 0.014 * r(5)) * (1 - 0.75 * Math.pow(t, 3));
    const d = (x - middle) / wide;
    if (Math.abs(d) > 1) continue;
    // Old at the ends, crusted here and there
    const crust = clouds(x * 40, y * 40, 55 + i) > 0.68 ? 0.22 : 0;
    best = [0.42 + 0.36 * t + 0.16 * (r(6) - 0.5) + 0.1 * Math.cos(d * 9) - 0.14 * Math.abs(d) + crust - 0.2 * smooth(0.85, 1, t), 1];
  }
  return best || [0.6, 0];
}
const twigs = (() => {
  const out = [];
  let n = 0;
  const grow = (x, y, a, long, wide, depth) => {
    const bx = x + Math.sin(a) * long, by = y + Math.cos(a) * long;
    out.push([x, y, bx, by, wide, wide * 0.7]);
    if (depth === 0) return;
    for (const side of [-1, 1]) grow(bx, by, a + side * (0.28 + 0.3 * hash(++n, depth, 61)), long * (0.68 + 0.16 * hash(n, 9, 62)), wide * 0.72, depth - 1);
  };
  grow(0.5, 0, -0.15, 0.24, 0.028, 5);
  grow(0.47, 0, -0.5, 0.2, 0.022, 4);
  grow(0.53, 0, 0.5, 0.22, 0.022, 4);
  return out;
})();
function frond(x, y) {
  let best = null;
  for (const [ax, ay, bx, by, a, b] of twigs) {
    const dx = bx - ax, dy = by - ay;
    const t = clamp(((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy), 0, 1);
    const d = Math.hypot(x - ax - dx * t, y - ay - dy * t) / mix(a, b, t);
    if (d < 1 && (best === null || d < best)) best = d;
  }
  return best === null || y > 0.99 || x < 0.01 || x > 0.99 ? [0.6, 0] : [0.86 - 0.4 * best * best + 0.2 * (clouds(x * 20, y * 20, 63) - 0.5), 1];
}

function png(file, w, h, bytes) {
  const table = new Int32Array(256).map((_, n) => { let c = n; for (let k = 0; k < 8; ++k) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c; });
  const crc = (b) => { let c = -1; for (const x of b) c = table[(c ^ x) & 255] ^ (c >>> 8); return (c ^ -1) >>> 0; };
  const chunk = (type, data) => {
    const out = Buffer.alloc(12 + data.length);
    out.writeUInt32BE(data.length, 0); out.write(type, 4, 'latin1'); data.copy(out, 8);
    out.writeUInt32BE(crc(out.subarray(4, 8 + data.length)), 8 + data.length);
    return out;
  };
  const raw = Buffer.alloc(h * (1 + w * 4));
  for (let y = 0; y < h; ++y) Buffer.from(bytes.buffer, y * w * 4, w * 4).copy(raw, y * (1 + w * 4) + 1);
  const head = Buffer.alloc(13);
  head.writeUInt32BE(w, 0); head.writeUInt32BE(h, 4); head[8] = 8; head[9] = 6;
  fs.writeFileSync(file, Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', head), chunk('IDAT', zlib.deflateSync(raw, { level: 9 })), chunk('IEND', Buffer.alloc(0))]));
}

for (const [name, card] of Object.entries(cards)) {
  if (process.argv[2] && process.argv[2] !== name) continue;
  const w = card.wide || card.size, h = card.high || card.size;
  const out = new Uint8Array(w * h * 4);
  for (let y = 0; y < h; ++y) for (let x = 0; x < w; ++x) {
    // Four looks at each point, for smooth edges
    let l = 0, a = 0;
    for (const [p, q] of [[0.25, 0.25], [0.75, 0.25], [0.25, 0.75], [0.75, 0.75]]) {
      const [light, there] = card.at((x + p) / w, (y + q) / h);
      l += light * (there + 0.001); a += there + 0.001;
    }
    const k = (y * w + x) * 4;
    const grey = Math.round(255 * Math.pow(clamp(l / a, 0, 1), 1 / 2.2));
    out[k] = out[k + 1] = out[k + 2] = grey; out[k + 3] = Math.round(clamp(a / 4, 0, 1) * 255);
  }
  png(path.join(__dirname, '..', '..', 'Assets', 'Textures', name + '.png'), w, h, out);
  console.log(name);
}
