// Writes the ship's filmed take-off and landing at a pad (ship_takeoff.json, ship_land.json), and a
// new ship brought round to it (ship_new.json) -- the flight itself worked out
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
// hand's width as they unload); she lifts, swaying, to a hover; the legs fold; the main drive lights and she climbs away.
{
    const T = 12;
    const cine = read("ship_takeoff");
    const LIFT = 3.0;      // off the pad
    const HOVER = 15.0;    // how high she hangs before the drive
    const DRIVE = 5.0;     // the main drive takes over
    cine.duration = T;
    cine.actor_tracks = track(T, (t) => {
        let y = 0.15 * smooth((t - 2.4) / 0.6) + (HOVER - 0.15) * smooth((t - LIFT) / 2.4);
        let z = 0;
        let pitch = 0;
        if (t > DRIVE) {
            const u = t - DRIVE;
            z = -(3.0 * u * u + 1.6 * u * u * u);
            y += 0.4 * u * u + 0.25 * u * u * u;
            pitch = 8 * smooth((t - DRIVE - 0.2) / 2.8);
        }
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
        camera("chase", "carrier", "carrier", [0, 1, -12], [[4.8, [12, 7, 60], 48, "linear"], [T, [8, 8.5, 48], 44]], 0.35),
    ];
    cine.shots = [
        { t: 0, camera: "pad", blend: 0, ease: "linear" },
        { t: 2.8, camera: "legs", blend: 0, ease: "linear" },
        { t: 4.8, camera: "chase", blend: 0, ease: "linear" },
    ];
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
// In from high up stern first, the main drive braking her; it goes out and the lift jets hold her in a hover over the pad,
// swaying; the legs come down; she sinks onto the pad, the grit blowing out from under her, the legs taking her weight (she
// settles a hand's width on them); the jets spool down and the stair goes out.
{
    const T = 14;
    const cine = read("ship_land");
    const ARRIVE = 7.4;    // in the hover over the pad
    const SINK = 8.6;      // starts down
    const TOUCH = 12.2;    // feet on the pad
    const HOVER = 16.0;
    cine.duration = T;
    cine.actor_tracks = track(T, (t) => {
        let y;
        let z = 0;
        let pitch = 0;
        if (t < ARRIVE) {
            const left = Math.pow(1 - t / ARRIVE, 3);
            z = -900 * left;
            y = HOVER + 220 * left;
            pitch = -8 * Math.pow(1 - t / ARRIVE, 1.5);
        } else if (t < TOUCH) {
            y = 0.15 + (HOVER - 0.15) * (1 - smooth((t - SINK) / (TOUCH - SINK)));
        } else {
            // On the legs: down a little as they take her, and back.
            const u = (t - TOUCH) / 0.8;
            y = 0.15 * (1 - smooth(u * 2)) - 0.06 * Math.sin(Math.PI * clamp01(u));
        }
        const amount = clamp01((t - (ARRIVE - 1.2)) / 1.2) * clamp01((y - 0.1) / 6);
        const s = sway(t, amount);
        return { position: [s.drift, y, z], rotation: [pitch + s.pitch, 0, s.roll] };
    });
    cine.cameras = [
        // At the back of the pad, watching her come in out of the sky over it.
        camera("field", "stage", "carrier", [0, 0, 0], [[0, [9, 0.4, 22], 40, "linear"], [8.4, [8.5, 0.6, 21], 54]]),
        // Low under her, the legs coming down and the jets blazing over the camera.
        camera("under", "stage", "carrier", [0, -1, -6], [[8.4, [-8, -2.0, -17], 60, "linear"], [11.0, [-8.8, -1.9, -18.2], 56]]),
        // Off her port bow for the touchdown and the stair.
        camera("pad", "stage", "carrier", [0, 0.5, -2], [[11.0, [-13.5, 0.8, -33], 50, "linear"], [T, [-13, 1.0, -31], 48]]),
    ];
    cine.shots = [
        { t: 0, camera: "field", blend: 0, ease: "linear" },
        { t: 8.4, camera: "under", blend: 0, ease: "linear" },
        { t: 11.0, camera: "pad", blend: 0, ease: "linear" },
    ];
    cine.lights = [
        { light: "ship_engines", intensity: [key(0, 0.2), key(3.0, 0.95, "in"), key(6.0, 0.95), key(ARRIVE + 0.2, 0.05, "out"), key(T, 0.05)] },
        { light: "ship_lift", intensity: [key(0, 0), key(5.0, 0), key(6.2, 0.5, "in_out"), key(ARRIVE, 0.9), key(11.5, 0.8),
                                         key(TOUCH, 1, "in"), key(TOUCH + 1.2, 0.1, "out"), key(T, 0)] },
    ];
    cine.particles = [];
    cine.sounds = [
        { t: 1.0, sound: "World/shuttle_launch", volume: 0.6, at: "carrier", music: false },
        { t: 6.0, sound: "World/shuttle_launch", volume: 0.85, at: "carrier", music: false },
    ];
    cine.markers = [{ t: 7.8, name: "gear", value: "down" }, { t: 13.0, name: "stair", value: "down" }];
    cine.shake = [key(0, 0), key(3.0, 0.12, "in"), key(7.0, 0.05, "out"), key(9.0, 0.2, "in"), key(TOUCH - 0.1, 0.3, "in"),
                  key(TOUCH + 0.1, 0.5, "in"), key(TOUCH + 0.8, 0, "out")];
    cine.shake_speed = [key(0, 16)];
    cine.fade = [key(0, 1), key(0.8, 0, "out"), key(T - 0.8, 0), key(T - 0.1, 1, "in")];
    write("ship_land", cine);
}

// --- A new ship brought round from the yard --------------------------------------------------------------------------------
// Slow and bow first over the pad on its jets, down onto its legs, the way in let down; the last shot walks up to it and hands
// over to each player's own eyes there.
{
    const T = 17;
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
            camera("boarding", "boarding", "", [0, 0, 0], [[13.4, [0.5, 2.0, 2.6], 60, "linear"], [T, [0, 1.65, 0], 60]]),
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
                z = 230 * left;
                y = HOVER + 26 * left;
            } else if (t < TOUCH) {
                y = 0.15 + (HOVER - 0.15) * (1 - smooth((t - SINK) / (TOUCH - SINK)));
            } else {
                const u = (t - TOUCH) / 0.8;
                y = 0.15 * (1 - smooth(u * 2)) - 0.06 * Math.sin(Math.PI * clamp01(u));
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
