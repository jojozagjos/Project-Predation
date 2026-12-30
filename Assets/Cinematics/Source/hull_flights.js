// The shuttle's flight from the ship across to a dead station, into its hangar nose first, and back again, and the ship coming in beside one, or beside a ship adrift.
// Made from ship_launch.json, ship_docking.json, surface_insertion.json, surface_extraction.json and ship_arrive.json: node Assets/Cinematics/Source/hull_flights.js
const fs = require("fs");
const path = require("path");
const folder = path.join(__dirname, "..");

const read = (name) => JSON.parse(fs.readFileSync(path.join(folder, name + ".json"), "utf8"));
const mix = (a, b, t) => a + (b - a) * t;
const clamp = (v) => Math.min(Math.max(v, 0), 1);
const smoother = (t) => ((t = clamp(t)), t * t * t * (t * (6 * t - 15) + 10));
const round = (v) => Math.round(v * 1000) / 1000;
const degrees = 180 / Math.PI;

function at(keys, t) {
  let i = 0;
  while (i + 2 < keys.length && keys[i + 1].t <= t) i++;
  const a = keys[i], b = keys[i + 1], u = clamp((t - a.t) / (b.t - a.t));
  return { p: a.position.map((v, k) => mix(v, b.position[k], u)), r: a.rotation.map((v, k) => mix(v, b.rotation[k], u)) };
}
const speed = (keys, t) => at(keys, t + 0.1).p.map((v, k) => (v - at(keys, t - 0.1).p[k]) / 0.2);
const hermite = (a, b, va, vb, u, span) =>
  (2 * u ** 3 - 3 * u ** 2 + 1) * a + (u ** 3 - 2 * u ** 2 + u) * span * va + (-2 * u ** 3 + 3 * u ** 2) * b + (u ** 3 - u ** 2) * span * vb;
const along = (a, b, va, vb, t, span) => [0, 1, 2].map((k) => (t <= span ? hermite(a[k], b[k], va[k], vb[k], t / span, span) : b[k] + vb[k] * (t - span)));

function write(film, name, seconds, pose) {
  film.name = name;
  film.duration = seconds;
  const keys = [];
  for (let t = 0; t < seconds + 0.01; t += 0.1) {
    const { p, r } = pose(t);
    keys.push({ t: round(t), position: p.map(round), rotation: r.map(round), ease: "linear" });
  }
  film.actor_tracks[0].keys = keys;
  film.heat = [];
  fs.writeFileSync(path.join(folder, name + ".json"), JSON.stringify(film));
}
const value = (list) => list.map(([t, v]) => ({ t, value: v, ease: "in_out" }));

// Places about the station are from where the shuttle stands in its hangar, +z out of the hangar's mouth, and a yaw of 0 in through it.
// Films play from its pad, which looks the other way.
const pad = (pose) => ({ p: [-pose.p[0], pose.p[1], -pose.p[2]], r: [pose.r[0], pose.r[1] + 180, pose.r[2]] });

// Where the ship lets go of it and the station takes it on, one the same place as the other: the station lies turned to her
const kLeaves = [0, -48, -160];    // from the hangar, at the end of the launch
const kComes = [150, -30, 210];    // from the pad, at the start of the way in
const kTurned = 45;                // heading so far to the left there
const kSpeed = 24;
const turned = (v, yaw) => {
  const c = Math.cos(yaw / degrees), s = Math.sin(yaw / degrees);
  return [v[0] * c - v[2] * s, v[1], v[0] * s + v[2] * c];
};
const toShip = (v) => turned(v.map((x, k) => x - kComes[k]), kTurned).map((x, k) => x + kLeaves[k]);
const heading = (v) => Math.atan2(v[0], -v[2]) * degrees;
const nearest = (yaw, to) => yaw + 360 * Math.round((to - yaw) / 360);

{
  const film = read("ship_launch");
  const was = film.actor_tracks[0].keys;
  const from = 11.0, ends = 17.5, over = ends - 0.3;
  const s = at(was, from), v = speed(was, from), span = over - from;
  film.shots = film.shots.filter((shot) => shot.t < ends);
  film.shake = film.shake.filter((k) => k.t < 9);
  film.markers.find((m) => m.name === "go_to_site").t = over;
  write(film, "ship_launch_hull", ends, (t) => {
    if (t < from) return at(was, t);
    return { p: along(s.p, kLeaves, v, [0, 0, -kSpeed], t - from, span), r: s.r.map((r) => mix(r, 0, smoother((t - from) / (span * 0.75)))) };
  });
}

{
  const film = read("surface_insertion");
  // On to the line of the mouth, in through it, and down
  const kLine = [0, 2.6, 78], kIn = [0, 0, -9], t1 = 14, t2 = t1 + 13.5, t3 = t2 + 1.8, ends = t3 + 1.4;
  film.shots = [{ ...film.shots[0], camera: "wide" }];
  film.cameras = film.cameras.filter((c) => c.name === "wide");
  film.cameras[0].keys.forEach((k, i) => { k.position = [10.5, 2.2, 6]; k.t = i === 0 ? 0 : ends; });
  film.sounds[0].t = round(t3 - 0.15);
  film.sounds[1].t = round(t3 + 0.4);
  film.markers[0].t = round(t3 + 0.9);
  film.particles = [];
  film.shake = value([[0, 0.02], [t1 - 4, 0.05], [t1, 0.02], [t2, 0.02], [t3 - 0.2, 0.05], [t3, 0.3], [ends, 0]]);
  const first = turned([0, -1.2, -kSpeed], -kTurned);
  const where = (t) => (t < t1 ? along(kComes, kLine, first, kIn, t, t1) : [0, mix(kLine[1], 1.1, smoother((t - t1) / (t2 - t1))), hermite(kLine[2], 0, kIn[2], 0, clamp((t - t1) / (t2 - t1)), t2 - t1)]);
  write(film, "surface_insertion_hull", ends, (t) => {
    const down = smoother((t - t2) / (t3 - t2));
    const p = where(Math.min(t, t2));
    const way = where(t + 0.05).map((v, k) => (v - where(Math.max(t - 0.05, 0))[k]) / (t < 0.05 ? 0.05 + t : 0.1));
    const straight = smoother((t - (t1 - 5)) / 5);
    const yaw = mix(heading(way), 0, straight);
    const pitch = mix(Math.atan2(way[1], Math.hypot(way[0], way[2])) * degrees * 0.8, 0, straight);
    return pad({ p: [p[0], mix(p[1], 0, down), p[2]], r: [t < t1 ? pitch : 0, t < t1 ? yaw : 0, 0] });
  });
}

// Up, round, and out through the mouth, and how it is going where the ship takes it on
const kGoes = [0, 12, 110], kAway = [0, 2.5, 22];
{
  const film = read("surface_extraction");
  const lifts = 4, turns = 5.4, round_ = 14, ends = 27, gone = ends - 0.15;
  film.shots = film.shots.map((shot) => ({ ...shot }));
  const view = film.cameras.find((c) => c.name === "pad_view");
  view.keys.forEach((k) => (k.position = [10.5, 2.2, 6]));
  film.particles = [];
  film.shake = value([[0, 0.02], [3.5, 0.06], [7, 0.03], [15, 0.06], [ends, 0.03]]);
  film.markers[0].t = round(gone);
  write(film, "surface_extraction_hull", ends, (t) => {
    const up = 2.4 * smoother((t - lifts) / 2.6);
    const yaw = 180 * smoother((t - turns) / (round_ - 1 - turns));
    if (t < round_ - 1) return pad({ p: [0, up, 0], r: [0, yaw, 0] });
    const span = gone - (round_ - 1);
    const p = along([0, 2.4, 0], kGoes, [0, 0, 0], kAway, t - (round_ - 1), span);
    return pad({ p: [p[0], p[2] < 30 ? 2.4 : p[1] < 2.4 ? 2.4 : p[1], p[2]], r: [6 * smoother((p[2] - 34) / 50), 180, 0] });
  });
}

{
  const film = read("ship_docking");
  const was = film.actor_tracks[0].keys;
  const joins = 6.4, longer = 6.6, span = joins + longer;
  const s = toShip(kGoes), away = turned(kAway, kTurned), e = at(was, joins), v = speed(was, joins);
  const yaw0 = 180 + kTurned;
  for (const list of [film.shots, film.clips, film.sounds, film.markers, film.particles, ...film.cameras.map((c) => c.keys)]) {
    for (const each of list || []) if (each.t > 1) each.t = round(each.t + longer);
  }
  const ends = film.duration + longer;
  film.shake = [...value([[0, 0.03], [10, 0.05], [span, 0.03], [21, 0]]), ...film.shake.filter((k) => k.t > 20).map((k) => ({ ...k, t: round(k.t + longer) }))];
  write(film, "ship_docking_hull", ends, (t) => {
    if (t >= span) return at(was, t - longer);
    const u = smoother(t / span);
    const way = along(s, e.p, away, v, t + 0.05, span).map((x, k) => x - along(s, e.p, away, v, t, span)[k]);
    const yaw = mix(nearest(heading(way), 180), e.r[1], smoother((t - span + 5) / 5));
    return { p: along(s, e.p, away, v, t, span), r: [mix(6, e.r[0], u), mix(yaw0, yaw, smoother(t / 2)), mix(0, e.r[2], u)] };
  });
}

// The ship coming in beside a dead station, or a ship adrift: over her shoulder as it grows ahead, under her as she brakes, then the two of them
for (const drifter of [false, true]) {
  const film = read("ship_arrive");
  const T = 15.5, still = 10.5, under = 6, both = 10;
  const there = drifter ? [60, -3, -388] : toShip([0, 5, -40]);
  film.duration = T;
  film.name = drifter ? "ship_arrive_drifter" : "ship_arrive_hull";
  film.actor_tracks[0].keys = [];
  const where = (t) => {
    const left = Math.pow(1 - clamp(t / still), 2.6);
    return [-40 * left, 16 * left, 700 * left];
  };
  for (let t = 0; t < T + 0.01; t += 0.1) {
    const lean = Math.sin(Math.PI * clamp(t / still)) ** 2;
    film.actor_tracks[0].keys.push({ t: round(t), position: where(t).map(round), rotation: [round(1.6 * lean), round(-1.2 * lean), round(-2 * lean)], ease: "linear" });
  }
  const cam = (name, anchor, look, offset, keys, lag) => ({ name, anchor, look_at: look, look_offset: offset, ...(lag ? { lag } : {}),
    keys: keys.map(([t, position, fov]) => ({ t, position, rotation: [0, 0, 0], fov, focus: 0, ease: t === 0 ? "linear" : "in_out" })) });
  film.cameras = [
    cam("behind", "carrier", "stage", there, [[0, [27, 16, 92], 58], [under, [22, 12, 78], 50]], 0.3),
    cam("under", "stage", "carrier", [0, 1, 0], [[under, [21, -15, -58], 62], [both, [24, -12, -66], 56]]),
    drifter ? cam("both", "stage", "stage", [24, 0, -284], [[both, [118, 16, -442], 66], [T, [112, 13, -438], 63]])
            : cam("both", "stage", "stage", [26, -8, -300], [[both, [78, 26, 96], 74], [T, [71, 22, 86], 71]]),
  ];
  film.shots = [["behind", 0], ["under", under], ["both", both]].map(([camera, t]) => ({ t, camera, blend: 0, ease: "linear" }));
  film.markers = film.markers.map((m) => ({ ...m, t: m.name === "say" ? 11 : m.t }));
  film.texts = [];
  film.fade = [];
  film.lights = [{ light: "ship_engines", intensity: value([[0, 0.8], [2.5, 0.6], [4, 0.05], [T, 0.05]]) },
                 { light: "ship_lift", intensity: value([[0, 0], [5.6, 0], [6.6, 0.8], [8.6, 0.6], [10, 0], [T, 0]]) }];
  film.sounds = [{ t: 0.1, sound: "World/shuttle_launch", volume: 0.5, at: "carrier", music: false }, { t: 6.1, sound: "World/shuttle_launch", volume: 0.7, at: "carrier", music: false }];
  film.shake = value([[0, 0.05], [3, 0.05], [5, 0], [6.4, 0.12], [8.6, 0.08], [10, 0], [T, 0]]);
  film.ambient_scale = value([[0, 2.4], [T, 2.4]]);
  fs.writeFileSync(path.join(folder, film.name + ".json"), JSON.stringify(film));
}
