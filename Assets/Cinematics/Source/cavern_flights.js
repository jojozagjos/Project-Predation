// The shuttle's flight down to a site and back up from it where the site stands in a cavern: over its hole, and straight through.
// Made from surface_insertion.json and surface_extraction.json: node Assets/Cinematics/Source/cavern_flights.js
const fs = require("fs");
const path = require("path");
const folder = path.join(__dirname, "..");

const kOver = 94;      // where it hovers, over the land up there
const kDown = 8;       // how much longer it takes down than elsewhere
const kUp = 4;         // and up

const read = (name) => JSON.parse(fs.readFileSync(path.join(folder, name + ".json"), "utf8"));
const mix = (a, b, t) => a + (b - a) * t;
const smooth = (t) => t * t * (3 - 2 * t);
const smoother = (t) => t * t * t * (t * (6 * t - 15) + 10);
const round = (v) => Math.round(v * 1000) / 1000;

function at(keys, t) {
  let i = 0;
  while (i + 2 < keys.length && keys[i + 1].t <= t) i++;
  const a = keys[i], b = keys[i + 1], u = Math.min(Math.max((t - a.t) / (b.t - a.t), 0), 1);
  return { p: a.position.map((v, k) => mix(v, b.position[k], u)), r: a.rotation.map((v, k) => mix(v, b.rotation[k], u)) };
}
const speed = (keys, t) => at(keys, t + 0.1).p.map((v, k) => (v - at(keys, t - 0.1).p[k]) / 0.2);

// Everything timed after `from`, later by `more`
function later(film, from, more) {
  film.duration += more;
  for (const list of [film.shots, film.sounds, film.markers, film.particles, film.shake, film.heat, ...film.cameras.map((c) => c.keys)]) {
    for (const each of list || []) if (each.t > from) each.t = round(each.t + more);
  }
}

function write(film, name, keys) {
  film.name = name;
  film.actor_tracks[0].keys = keys.map((k) => ({ t: round(k.t), position: k.p.map(round), rotation: k.r.map(round), ease: "linear" }));
  fs.writeFileSync(path.join(folder, name + ".json"), JSON.stringify(film));
}

{
  const film = read("surface_insertion");
  const was = film.actor_tracks[0].keys;
  const t0 = 25, t1 = 36.8, t2 = 49.6, t3 = 51.4;
  const s = at(was, t0), v = speed(was, t0), T = t1 - t0;
  const keys = was.filter((k) => k.t < t0 - 0.05).map((k) => ({ t: k.t, p: k.position, r: k.rotation }));
  // Each way slowing to nothing over the hole, never past it
  const ease = (from, to, rate, u) => {
    const n = Math.max((-rate * T) / (from - to), 1.6);
    return to + (from - to) * Math.pow(1 - u, n);
  };
  for (let t = t0; t < film.duration + kDown + 0.01; t += 0.1) {
    if (t < t1) {
      const u = (t - t0) / T;
      const flare = 9 * Math.pow(Math.sin(Math.PI * Math.pow(u, 0.8)), 2);
      keys.push({ t, p: [ease(s.p[0], 0, v[0], u), ease(s.p[1], kOver, v[1], u), ease(s.p[2], 0, v[2], u)],
                  r: [mix(s.r[0], 0, smooth(Math.min(u * 1.6, 1))) + flare, mix(s.r[1], 180, smooth(u)), mix(s.r[2], 0, smooth(u))] });
    } else {
      const y = t < t2 ? mix(kOver, 3, smoother((t - t1) / (t2 - t1))) : t < t3 ? mix(3, 0, smooth((t - t2) / (t3 - t2))) : 0;
      keys.push({ t, p: [0, y, 0], r: [0, 180, 0] });
    }
  }
  later(film, 34, kDown);
  // Only from under the hole: anywhere further off is in the dark
  film.shots = [{ ...film.shots[0], camera: "ground" }];
  film.cameras = film.cameras.filter((c) => c.name === "ground");
  write(film, "surface_insertion_cavern", keys);
}

{
  const film = read("surface_extraction");
  const was = film.actor_tracks[0].keys;
  const t0 = 8, t1 = 14.6, join = 17;
  const s = at(was, t0), v = speed(was, t0)[1], T = t1 - t0;
  const e = at(was, join), w = speed(was, join), t2 = join + kUp, U = t2 - t1;
  const climb = 19;
  const hermite = (a, b, va, vb, u, span) =>
    (2 * u ** 3 - 3 * u ** 2 + 1) * a + (u ** 3 - 2 * u ** 2 + u) * span * va + (-2 * u ** 3 + 3 * u ** 2) * b + (u ** 3 - u ** 2) * span * vb;
  const keys = was.filter((k) => k.t < t0 - 0.05).map((k) => ({ t: k.t, p: k.position, r: k.rotation }));
  for (let t = t0; t < t2 - 0.05; t += 0.1) {
    if (t < t1) keys.push({ t, p: [0, hermite(s.p[1], 84, v, climb, (t - t0) / T, T), 0], r: [0, 180, 0] });
    else {
      const u = (t - t1) / U;
      keys.push({ t, p: [0, 1, 2].map((k) => hermite([0, 84, 0][k], e.p[k], [0, climb, 0][k], w[k], u, U)), r: [0, 1, 2].map((k) => mix([0, 180, 0][k], e.r[k], smooth(u))) });
    }
  }
  for (const k of was) if (k.t > join - 0.05) keys.push({ t: k.t + kUp, p: k.position, r: k.rotation });
  later(film, 12, kUp);
  const pad = film.cameras.find((c) => c.name === "pad_view");
  const near = [[-12, 2, -10], [-11, 1.8, -9], [-11, 1.8, -9]];
  pad.keys.forEach((k, i) => (k.position = near[i]));
  write(film, "surface_extraction_cavern", keys);
}
