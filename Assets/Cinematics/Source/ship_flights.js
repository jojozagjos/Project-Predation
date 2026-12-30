// Writes the ship's filmed take-off and landing at a pad (ship_takeoff.json, ship_land.json), the same in a station's hangar
// (ship_undock.json, ship_dock.json), and a new ship brought round to either (ship_new.json, ship_new_dock.json) -- the flight itself worked out
// here, a key every tenth of a second, because it is physics more than choreography: the lift jets spooling up, the weight
// coming off the legs, the hull swaying as it lifts and settling as it lands, the main drive taking over.
//
// Run from the repository's root:  node Assets/Cinematics/Source/ship_flights.js
// What is not the flight (the title cards) is kept from the files as they are.
//
// The stage: the ship standing on its pad, its floor at y 0 (the pad 2.6 m below), its bow towards -z. Rotations are degrees
// (pitch, yaw, roll): pitch up positive, yaw to the right positive. Every camera is kept over the pad or the open apron ahead of
// it and behind it (within 14 m of her middle across): an outpost's pads have walls and lamp posts down both long sides.
const fs = require("fs");
const path = require("path");

const dir = path.join(__dirname, "..");
const read = (name) => JSON.parse(fs.readFileSync(path.join(dir, name + ".json"), "utf8"));
const write = (name, cine) => fs.writeFileSync(path.join(dir, name + ".json"), JSON.stringify(cine, null, 2) + "\n");

const clamp01 = (x) => Math.min(Math.max(x, 0), 1);
const smooth = (x) => { x = clamp01(x); return x * x * (3 - 2 * x); };
const round = (v) => Math.round(v * 1000) / 1000;
const key = (t, value, ease = "linear") => ({ t: round(t), value: round(value), ease });

// The hull swaying on its jets: a slow roll and pitch and a drift sideways, out of step with each other, `amount` of it.
function sway(t, amount) {
    return {
        roll: 1.3 * amount * Math.sin(2 * Math.PI * 0.55 * t),
        pitch: 0.6 * amount * Math.sin(2 * Math.PI * 0.41 * t + 1.1),
        drift: 0.35 * amount * Math.sin(2 * Math.PI * 0.27 * t + 0.4),
    };
}

function track(duration, pose) {
    const keys = [];
    for (let i = 0; i <= Math.round(duration * 10); ++i) {
        const t = i / 10;
        const p = pose(t);
        keys.push({ t: round(t), position: p.position.map(round), rotation: p.rotation.map(round), ease: "linear" });
    }
    return [{ actor: "carrier", anchor: "stage", keys }];
}

function camera(name, anchor, lookAt, lookOffset, keys, lag) {
    const out = { name, anchor, look_at: lookAt, look_offset: lookOffset };
    if (lag) out.lag = lag;
    out.keys = keys.map(([t, position, fov, ease]) => ({ t, position, rotation: [0, 0, 0], fov, focus: 0, ease: ease || "in_out" }));
    return out;
}

// --- Taking off ------------------------------------------------------------------------------------------------------------
// The jets spool up with her still on her legs, grit starting to blow off the pad; the weight comes off the legs (she rises a
// hand's width as they unload); she lifts, swaying, to a hover; the legs fold; the main drive lights and she climbs away, up until
// the sky is dark round her.
{
    const T = 17;
    const cine = read("ship_takeoff");
    const LIFT = 3.0;      // off the pad
    const HOVER = 15.0;    // how high she hangs before the drive
    const DRIVE = 5.0;     // the main drive takes over
    const CLIMB = 8.4;     // up and away
    cine.duration = T;
    const where = (t) => {
        let y = 0.15 * smooth((t - 2.4) / 0.6) + (HOVER - 0.15) * smooth((t - LIFT) / 2.4);
        let z = 0;
        if (t > DRIVE) {
            const u = t - DRIVE;
            const v = Math.max(t - CLIMB, 0);
            z = -(3.0 * u * u + 1.6 * u * u * u + 3.2 * Math.pow(v, 4));
            y += 0.4 * u * u + 0.25 * u * u * u + 7.0 * Math.pow(v, 4);
        }
        return [y, z];
    };
    cine.actor_tracks = track(T, (t) => {
        const [y, z] = where(t);
        const [y1, z1] = where(t + 0.1);
        const pitch = t > DRIVE ? 0.62 * Math.atan2(y1 - y, z - z1) * 57.3 * smooth((t - DRIVE - 0.2) / 2.8) : 0;
        const amount = clamp01((t - LIFT) / 0.8) * Math.exp(-Math.max(t - LIFT, 0) / 2.6);
        const s = sway(t - LIFT, amount);
        return { position: [s.drift, y, z], rotation: [pitch + s.pitch, 0, s.roll] };
    });
    cine.cameras = [
        // Low on the apron off her port bow: the spool-up and the grit.
        camera("pad", "stage", "carrier", [0, 1.5, 0], [[0, [-13, 0.6, -36], 50, "linear"], [2.8, [-13.4, 0.5, -34.5], 48]]),
        // Low on the pad under her bow, looking up as she lifts off it and her legs fold.
        camera("legs", "stage", "carrier", [0, -1, -9], [[2.8, [-8, -1.9, -18], 58, "linear"], [4.8, [-8.6, -1.8, -19], 54]]),
        // Chasing her, left behind as the drive takes over.
        camera("chase", "carrier", "carrier", [0, 1, -12], [[4.8, [12, 7, 60], 48, "linear"], [10.4, [9, 8, 51], 45]], 0.35),
        // Beside her, the ground dropping away under them both and the sky going dark
        camera("climb", "carrier", "carrier", [0, 0, -4], [[10.4, [17, -19, -40], 58, "linear"], [T, [24, -17, -31], 50]]),
    ];
    cine.shots = [
        { t: 0, camera: "pad", blend: 0, ease: "linear" },
        { t: 2.8, camera: "legs", blend: 0, ease: "linear" },
        { t: 4.8, camera: "chase", blend: 0, ease: "linear" },
        { t: 10.4, camera: "climb", blend: 0, ease: "linear" },
    ];
    cine.fade = [];
    cine.texts[0].t = 12.6;
    cine.lights = [
        { light: "ship_lift", intensity: [key(0, 0), key(0.3, 0), key(1.8, 0.3, "in_out"), key(2.4, 0.45), key(3.0, 1, "in"),
                                         key(DRIVE, 0.85), key(7.5, 0.45, "in_out"), key(9.5, 0.1, "out"), key(T, 0.1)] },
        { light: "ship_engines", intensity: [key(0, 0.05), key(4.6, 0.1), key(5.8, 1, "in"), key(T, 1)] },
    ];
    cine.particles = [];
    cine.sounds = [
        { t: 0.4, sound: "World/shuttle_launch", volume: 0.55, at: "carrier", music: false },
        { t: 2.6, sound: "World/shuttle_launch", volume: 0.9, at: "carrier", music: false },
        { t: DRIVE, sound: "World/shuttle_launch", volume: 1, at: "carrier", music: false },
    ];
    cine.markers = [{ t: 0.05, name: "stair", value: "up" }, { t: 3.8, name: "gear", value: "up" }];
    cine.shake = [key(0, 0), key(1.2, 0.04, "in"), key(2.4, 0.12, "in"), key(3.0, 0.35, "in"), key(4.5, 0.15, "out"),
                  key(5.6, 0.45, "in"), key(7.5, 0.1, "out"), key(9, 0, "out")];
    cine.shake_speed = [key(0, 16)];
    write("ship_takeoff", cine);
}

// --- Landing ---------------------------------------------------------------------------------------------------------------
// Down out of the dark bow first on her jets, the sky coming up round her; over the roofs behind the pad and into a hover, swaying;
// the legs come down; she sinks onto the pad, the grit blowing out from under her, the legs taking her weight (she settles a hand's
// width on them); the jets spool down and the stair goes out.
{
    const T = 19;
    const cine = read("ship_land");
    const DOWN = 5.4;      // seen from the pad
    const ARRIVE = 12.4;   // in the hover over it
    const SINK = 13.4;     // starts down
    const TOUCH = 17.0;    // feet on the pad
    const HOVER = 16.0;
    cine.duration = T;
    const where = (t) => {
        if (t < ARRIVE) {
            const left = 1 - t / ARRIVE;
            return [HOVER + 190 * Math.pow(left, 2) + 23000 * Math.pow(left, 5), 95 * Math.pow(left, 2) + 26000 * Math.pow(left, 5)];
        }
        // On the legs: down a little as they take her
        return [t < TOUCH ? 0.15 + (HOVER - 0.15) * (1 - smooth((t - SINK) / (TOUCH - SINK))) : 0.15 * (1 - smooth((t - TOUCH) / 0.4)), 0];
    };
    cine.actor_tracks = track(T, (t) => {
        const [y, z] = where(t);
        const amount = clamp01((t - (ARRIVE - 1.2)) / 1.2) * clamp01((y - 0.1) / 6);
        const s = sway(t, amount);
        return { position: [s.drift, y, z], rotation: [5 * smooth((ARRIVE - t) / 5) + s.pitch, 0, s.roll] };
    });
    cine.cameras = [
        // Beside her on the way down
        camera("high", "carrier", "carrier", [0, 1, -6], [[0, [-30, -9, -32], 52, "linear"], [DOWN, [-24, -12, -38], 50]]),
        // On the apron ahead of the pad, watching her come in over the roofs
        camera("field", "stage", "carrier", [0, 0, 0], [[DOWN, [-13, 0.4, -40], 30, "linear"], [13.2, [-12.6, 0.6, -37], 58]]),
        // Low under her, the legs coming down and the jets blazing over the camera.
        camera("under", "stage", "carrier", [0, -1, -6], [[13.2, [-8, -2.0, -17], 60, "linear"], [15.8, [-8.8, -1.9, -18.2], 56]]),
        // Off her port bow for the touchdown and the stair.
        camera("pad", "stage", "carrier", [0, 0.5, -2], [[15.8, [-13.5, 0.8, -33], 50, "linear"], [T, [-13, 1.0, -31], 48]]),
    ];
    cine.shots = [
        { t: 0, camera: "high", blend: 0, ease: "linear" },
        { t: DOWN, camera: "field", blend: 0, ease: "linear" },
        { t: 13.2, camera: "under", blend: 0, ease: "linear" },
        { t: 15.8, camera: "pad", blend: 0, ease: "linear" },
    ];
    cine.lights = [
        { light: "ship_engines", intensity: [key(0, 0.35), key(6.0, 0.3), key(ARRIVE - 1, 0.05, "out"), key(T, 0.05)] },
        { light: "ship_lift", intensity: [key(0, 0.75), key(5.0, 0.8), key(ARRIVE, 0.95), key(16.3, 0.8),
                                         key(TOUCH, 1, "in"), key(TOUCH + 1.2, 0.1, "out"), key(T, 0)] },
    ];
    cine.particles = [];
    cine.sounds = [
        { t: 1.0, sound: "World/shuttle_launch", volume: 0.6, at: "carrier", music: false },
        { t: 10.4, sound: "World/shuttle_launch", volume: 0.85, at: "carrier", music: false },
    ];
    cine.markers = [{ t: 12.6, name: "gear", value: "down" }, { t: 17.8, name: "stair", value: "down" }];
    cine.shake = [key(0, 0.16), key(4.0, 0.22, "in"), key(DOWN, 0.02, "out"), key(ARRIVE, 0.05), key(14.0, 0.2, "in"), key(TOUCH - 0.1, 0.3, "in"),
                  key(TOUCH + 0.1, 0.5, "in"), key(TOUCH + 0.8, 0, "out")];
    cine.shake_speed = [key(0, 16)];
    cine.fade = [];
    write("ship_land", cine);
}

// --- A new ship brought round from the yard --------------------------------------------------------------------------------
// Slow and bow first over the pad on its jets, down onto its legs, the way in let down; the last shot walks up to it and hands
// over to each player's own eyes there.
{
    const T = 15.5;
    const ARRIVE = 7.5;
    const SINK = 8.0;
    const TOUCH = 12.0;
    const HOVER = 16.0;
    write("ship_new", {
        name: "ship_new",
        duration: T,
        pauses_gameplay: true,
        blend_out: 0.8,
        loop: false,
        actors: [{ name: "carrier", bind: "ship_stage" }],
        cameras: [
            camera("ahead", "stage", "carrier", [0, 0, 0], [[0, [-13, 0.4, -40], 34, "linear"], [6.6, [-12.6, 0.6, -37], 58]]),
            camera("under", "stage", "carrier", [0, -1, -6], [[6.6, [-8, -2.0, -17], 62, "linear"], [10.4, [-8.8, -1.9, -18.2], 56]]),
            camera("pad", "stage", "carrier", [0, 0.5, -2], [[10.4, [-13.5, 0.8, -36], 50, "linear"], [13.4, [-13, 1.0, -34], 48]]),
            camera("boarding", "boarding", "", [0, 0, 0], [[13.4, [0, 1.72, 0.25], 62, "linear"], [T, [0, 1.65, 0], 60]]),
        ],
        shots: [
            { t: 0, camera: "ahead", blend: 0, ease: "linear" },
            { t: 6.6, camera: "under", blend: 0, ease: "linear" },
            { t: 10.4, camera: "pad", blend: 0, ease: "linear" },
            { t: 13.4, camera: "boarding", blend: 0, ease: "linear" },
        ],
        actor_tracks: track(T, (t) => {
            let y;
            let z = 0;
            if (t < ARRIVE) {
                const left = Math.pow(1 - t / ARRIVE, 2);
                // Down from well over the roofs behind the pad
                z = 95 * left;
                y = HOVER + 190 * left;
            } else if (t < TOUCH) {
                y = 0.15 + (HOVER - 0.15) * (1 - smooth((t - SINK) / (TOUCH - SINK)));
            } else {
                const u = (t - TOUCH) / 0.8;
                y = 0.15 * (1 - smooth(u * 2));
            }
            const s = sway(t, 0.7 * clamp01((y - 0.1) / 6));
            return { position: [s.drift, y, z], rotation: [s.pitch, 0, s.roll] };
        }),
        paths: [],
        clips: [],
        sounds: [
            { t: 0.1, sound: "World/shuttle_launch", volume: 0.6, at: "carrier", music: false },
            { t: 5.4, sound: "World/shuttle_launch", volume: 0.85, at: "carrier", music: false },
        ],
        markers: [{ t: 6.8, name: "gear", value: "down" }, { t: 13.4, name: "way_in", value: "" }],
        texts: [],
        lights: [
            { light: "ship_engines", intensity: [key(0, 0.35), key(5, 0.25), key(ARRIVE, 0.05, "out"), key(T, 0.05)] },
            { light: "ship_lift", intensity: [key(0, 0.7), key(ARRIVE, 0.9), key(11.4, 0.8), key(TOUCH, 1, "in"), key(TOUCH + 1.2, 0.1, "out"), key(T, 0)] },
        ],
        particles: [],
        shake: [key(0, 0), key(5.5, 0.05, "in"), key(8.5, 0.18, "in"), key(TOUCH - 0.1, 0.28, "in"), key(TOUCH + 0.1, 0.45, "in"), key(TOUCH + 0.8, 0, "out")],
        shake_speed: [key(0, 16)],
        fade: [],
        heat: [],
        fog_scale: [],
        ambient_scale: [],
    });
}

// --- A station's hangar ----------------------------------------------------------------------------------------------------
// In the same frame: its deck 2.48 m under her floor, from z -46 to 60, a gate 44 wide and 19 high at each end. She comes in by the
// one at her stern and goes out by the one ahead of her.
const HANG = 2.6; // over the deck, legs up
const text = [];
const film = (name, T, more) => ({
    name, duration: T, pauses_gameplay: true, blend_out: 0, loop: false, actors: [{ name: "carrier", bind: "ship_stage" }],
    paths: [], clips: [], texts: text, particles: [], shake_speed: [key(0, 16)], fade: [], heat: [], fog_scale: [], ambient_scale: [], ...more,
});
const settle = (t, touch) => 0.15 * (1 - smooth((t - touch) / 0.4));

{
    const T = 32;
    const OUT = 8;       // coming to it, before the turn in
    const START = [70, 46, 430];
    const RATE = [-24.7, -15.3, -52.1]; // how fast she is going at that turn
    const at = (t) => t + OUT;
    const OVER = 16.5;   // where she stands, in the air, from there
    const SINK = 17.2;
    const TOUCH = 20.6;
    // From PredationGamePort.cpp's kWaits: 268, 168, 847
    const where = (all) => {
        const t = all - OUT;
        if (t < 0) return START.map((v, i) => v + RATE[i] * t);
        const left = Math.pow(1 - clamp01(t / OVER), 2);
        const aside = Math.pow(1 - clamp01(t / 8.5), 3);
        const y = t < SINK ? HANG + (START[1] - HANG) * aside : t < TOUCH ? 0.15 + (HANG - 0.15) * (1 - smooth((t - SINK) / (TOUCH - SINK))) : settle(t, TOUCH);
        return [START[0] * aside, y, START[2] * left];
    };
    write("ship_dock", film("ship_dock", T, {
        actor_tracks: track(T, (t) => {
            const p = where(t);
            const n = where(t + 0.1);
            const way = [n[0] - p[0], n[1] - p[1], n[2] - p[2]];
            const along = Math.max(Math.hypot(way[0], way[2]), 0.05);
            const steer = 1 - smooth((t - OUT - 6) / 3);
            const s = sway(t, 0.45 * clamp01((t - OUT - 13) / 2) * clamp01((p[1] - 0.1) / 2));
            return { position: [p[0] + s.drift, p[1], p[2]], rotation: [Math.atan2(way[1], along) * 57.3 * 0.7 * steer + s.pitch, Math.atan2(way[0], along) * 57.3 * steer, s.roll] };
        }),
        cameras: [
            // Past the bow, and the station out ahead of her
            camera("ahead", "stage", "carrier", [-34, -8, -96], [[0, [318, 186, 902], 50, "linear"], [5.2, [204, 121, 664], 46]]),
            // Over her shoulder, all of the station before them both
            camera("approach", "stage", "carrier", [-46, -16, -90], [[5.2, [150, 86, 610], 54, "linear"], [at(5.6), [96, 60, 372], 48]]),
            // Off the gate as it opens, and her past it and in
            camera("gate", "stage", "carrier", [0, 2, -14], [[at(5.6), [41, 15, 150], 56, "linear"], [at(10.6), [39, 14, 146], 50]]),
            // On the deck inside, under her as she comes to it
            camera("inside", "stage", "carrier", [0, 1, -6], [[at(10.6), [-25, 1.2, -33], 58, "linear"], [at(17.0), [-23.5, 0.8, -31], 52]]),
            camera("pad", "stage", "carrier", [0, 0.5, -2], [[at(17.0), [-19, 0.4, -31], 54, "linear"], [T, [-17.5, 0.8, -29.5], 48]]),
        ],
        shots: [0, 5.2, at(5.6), at(10.6), at(17.0)].map((t, i) => ({ t, camera: ["ahead", "approach", "gate", "inside", "pad"][i], blend: 0, ease: "linear" })),
        markers: [{ t: 0.05, name: "hangar", value: "stern shut" }, { t: at(2.4), name: "hangar", value: "stern open" }, { t: at(13.6), name: "gear", value: "down" },
                  { t: at(14.4), name: "hangar", value: "stern shut" }, { t: at(21.8), name: "stair", value: "down" }],
        sounds: [{ t: 0.2, sound: "World/shuttle_launch", volume: 0.5, at: "carrier", music: false }, { t: at(10.6), sound: "World/shuttle_launch", volume: 0.7, at: "carrier", music: false },
                 { t: at(14.4), sound: "World/ramp", volume: 0.7, at: "carrier", music: false }],
        lights: [
            { light: "ship_engines", intensity: [key(0, 0.7), key(at(6), 0.5), key(at(11), 0.15, "out"), key(at(OVER), 0.05), key(T, 0.05)] },
            { light: "ship_lift", intensity: [key(0, 0), key(at(9), 0.1), key(at(13), 0.7, "in_out"), key(at(20), 0.7), key(at(TOUCH), 0.9, "in"), key(at(TOUCH + 1.2), 0.1, "out"), key(T, 0)] },
        ],
        shake: [key(0, 0.02), key(at(9), 0.05), key(at(12), 0.12, "in"), key(at(TOUCH - 0.1), 0.18), key(at(TOUCH + 0.1), 0.4, "in"), key(at(TOUCH + 0.8), 0, "out")],
    }));
}

{
    const T = 16;
    const LIFT = 3.0;
    const GOES = 6.0;
    const where = (t) => {
        const u = Math.max(t - GOES, 0);
        const y = 0.15 * smooth((t - 2.4) / 0.6) + (HANG - 0.15) * smooth((t - LIFT) / 2.4);
        return [0, y + 0.012 * Math.pow(Math.max(u - 5, 0), 3), -(0.9 * u * u + 0.2 * u * u * u)];
    };
    write("ship_undock", film("ship_undock", T, {
        actor_tracks: track(T, (t) => {
            const s = sway(t - LIFT, 0.45 * clamp01((t - LIFT) / 0.8) * Math.exp(-Math.max(t - LIFT, 0) / 2.6));
            const p = where(t);
            return { position: [p[0] + s.drift, p[1], p[2]], rotation: [2.5 * smooth((t - 12) / 3) + s.pitch, 0, s.roll] };
        }),
        cameras: [
            camera("pad", "stage", "carrier", [0, 0.5, 0], [[0, [-19, 0.4, -31], 54, "linear"], [5.4, [-20.5, 0.2, -33], 50]]),
            camera("behind", "stage", "carrier", [0, 1, -8], [[5.4, [19, 5, 47], 56, "linear"], [9.6, [18, 5.5, 45], 50]]),
            camera("outside", "stage", "carrier", [0, 0, 0], [[9.6, [40, 17, -150], 54, "linear"], [T, [44, 19, -172], 44]]),
        ],
        shots: [0, 5.4, 9.6].map((t, i) => ({ t, camera: ["pad", "behind", "outside"][i], blend: 0, ease: "linear" })),
        markers: [{ t: 0.05, name: "stair", value: "up" }, { t: 0.05, name: "hangar", value: "bow shut" }, { t: 1.2, name: "hangar", value: "bow open" }, { t: 3.6, name: "gear", value: "up" },
                  { t: 12.6, name: "hangar", value: "bow shut" }],
        sounds: [{ t: 0.4, sound: "World/shuttle_launch", volume: 0.5, at: "carrier", music: false }, { t: 1.2, sound: "World/ramp", volume: 0.7, at: "carrier", music: false },
                 { t: GOES, sound: "World/shuttle_launch", volume: 0.9, at: "carrier", music: false }],
        lights: [
            { light: "ship_lift", intensity: [key(0, 0), key(1.8, 0.3, "in_out"), key(3.0, 0.9, "in"), key(9, 0.6), key(12, 0.1, "out"), key(T, 0)] },
            { light: "ship_engines", intensity: [key(0, 0.05), key(GOES - 0.4, 0.1), key(GOES + 1, 0.6, "in"), key(11, 1), key(T, 1)] },
        ],
        shake: [key(0, 0), key(2.4, 0.1, "in"), key(3.0, 0.25, "in"), key(5, 0.08, "out"), key(GOES + 0.8, 0.25, "in"), key(9, 0.05, "out"), key(T, 0)],
    }));
}

// A new ship brought in to the same place
{
    const T = 16.5;
    const OVER = 8.5;
    const TOUCH = 12.6;
    const out = film("ship_new_dock", T, {
        blend_out: 0.8,
        actor_tracks: track(T, (t) => {
            const y = t < OVER + 0.4 ? HANG : t < TOUCH ? 0.15 + (HANG - 0.15) * (1 - smooth((t - OVER - 0.4) / (TOUCH - OVER - 0.4))) : settle(t, TOUCH);
            const s = sway(t, 0.4 * clamp01((y - 0.1) / 2));
            return { position: [s.drift, y, 210 * Math.pow(1 - clamp01(t / OVER), 2)], rotation: [s.pitch, 0, s.roll] };
        }),
        cameras: [
            camera("inside", "stage", "carrier", [0, 1, -6], [[0, [-25, 1.2, -33], 40, "linear"], [8.8, [-23.5, 0.8, -31], 54]]),
            camera("pad", "stage", "carrier", [0, 0.5, -2], [[8.8, [-19, 0.4, -31], 54, "linear"], [14.4, [-17.5, 0.8, -29.5], 48]]),
            camera("boarding", "boarding", "", [0, 0, 0], [[14.4, [0, 1.72, 0.25], 62, "linear"], [T, [0, 1.65, 0], 60]]),
        ],
        shots: [0, 8.8, 14.4].map((t, i) => ({ t, camera: ["inside", "pad", "boarding"][i], blend: 0, ease: "linear" })),
        markers: [{ t: 0.05, name: "hangar", value: "stern ajar" }, { t: 6.4, name: "hangar", value: "stern shut" }, { t: 7.0, name: "gear", value: "down" }, { t: 14.4, name: "way_in", value: "" }],
        sounds: [{ t: 0.1, sound: "World/shuttle_launch", volume: 0.6, at: "carrier", music: false }, { t: 6.4, sound: "World/ramp", volume: 0.7, at: "carrier", music: false }],
        lights: [
            { light: "ship_engines", intensity: [key(0, 0.35), key(5, 0.2), key(OVER, 0.05, "out"), key(T, 0.05)] },
            { light: "ship_lift", intensity: [key(0, 0.6), key(12, 0.7), key(TOUCH, 0.9, "in"), key(TOUCH + 1.2, 0.1, "out"), key(T, 0)] },
        ],
        shake: [key(0, 0), key(5.5, 0.05, "in"), key(TOUCH - 0.1, 0.18, "in"), key(TOUCH + 0.1, 0.4, "in"), key(TOUCH + 0.8, 0, "out")],
    });
    write("ship_new_dock", out);
}

// --- Thrusters just fitted, tried for the first time where she stands. "stern" is the middle of her drives -------------------
{
    const T = 8;
    write("ship_new_drive", {
        ...film("ship_new_drive", T, {
            blend_out: 0.6,
            actor_tracks: track(T, (t) => {
                // Pushing against her legs
                const push = smooth((t - 4.0) / 0.8) * (1 - smooth((t - 6.6) / 0.8));
                return { position: [0.012 * push * Math.sin(t * 41), 0, -0.07 * push], rotation: [-0.12 * push, 0, 0.05 * push * Math.sin(t * 23)] };
            }),
            cameras: [
                camera("flank", "stern", "stern", [0, 0, -1.5], [[0, [-10.5, 1.4, 3.5], 44, "linear"], [3.6, [-8.5, 0.6, 7.5], 46]]),
                camera("aft", "stern", "stern", [0, 0, 0], [[3.6, [5.5, -0.9, 12.0], 50, "linear"], [T, [7.0, -0.6, 13.5], 46]]),
            ],
            shots: [0, 3.6].map((t, i) => ({ t, camera: ["flank", "aft"][i], blend: 0, ease: "linear" })),
            markers: [{ t: 0.01, name: "gear", value: "down" }, { t: 0.02, name: "way_in", value: "" }],
            sounds: [{ t: 0.2, sound: "World/airlock_cycle", volume: 0.6, at: "stern", music: false }, { t: 3.7, sound: "World/shuttle_launch", volume: 0.7, at: "stern", music: false }],
            lights: [{ light: "ship_engines", intensity: [key(0, 0), key(3.9, 0.02), key(5.0, 0.75, "in"), key(6.4, 0.7), key(7.6, 0.05, "out"), key(T, 0)] }],
            shake: [key(0, 0), key(4.0, 0, "in"), key(5.0, 0.2, "in"), key(6.4, 0.18), key(7.6, 0, "out")],
        }),
    });
}
