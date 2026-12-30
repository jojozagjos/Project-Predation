// Writes the ship coming into orbit (ship_arrive.json) and under way out of it (ship_depart.json).
//
// Run from the repository's root:  node Assets/Cinematics/Source/space_flights.js
//
// The stage: where the ship lies in orbit, her bow towards -z, the world ahead of her and to starboard. No fades: each starts and ends on a cut.
const fs = require("fs");
const path = require("path");

const dir = path.join(__dirname, "..");
const read = (name) => JSON.parse(fs.readFileSync(path.join(dir, name + ".json"), "utf8"));
const write = (name, cine) => fs.writeFileSync(path.join(dir, name + ".json"), JSON.stringify(cine, null, 2) + "\n");
const round = (v) => Math.round(v * 1000) / 1000;
const key = (t, value, ease = "linear") => ({ t: round(t), value: round(value), ease });
const track = (T, pose) => {
    const keys = [];
    for (let i = 0; i <= Math.round(T * 10); ++i) {
        const p = pose(i / 10);
        keys.push({ t: round(i / 10), position: p.position.map(round), rotation: p.rotation.map(round), ease: "linear" });
    }
    return [{ actor: "carrier", anchor: "stage", keys }];
};
const camera = (name, anchor, lookAt, lookOffset, keys) => ({
    name, anchor, look_at: lookAt, look_offset: lookOffset,
    keys: keys.map(([t, position, fov, ease]) => ({ t, position, rotation: [0, 0, 0], fov, focus: 0, ease: ease || "in_out" })),
});
const cuts = (...list) => list.map(([t, name]) => ({ t, camera: name, blend: 0, ease: "linear" }));

// Out of the dark past the camera; beside her as her jets take the way off her, the world out ahead; and lying over it
{
    const T = 16;
    const STOP = 11.5;
    const cine = read("ship_arrive");
    cine.duration = T;
    cine.actor_tracks = track(T, (t) => {
        const left = Math.max(1 - t / STOP, 0);
        return { position: [0, 0, 3000 * Math.pow(left, 2.6)], rotation: [1.6 * Math.sin(Math.PI * Math.min(t / STOP, 1)), 0, 0] };
    });
    cine.cameras = [
        camera("past", "stage", "carrier", [0, 3, 0], [[0, [19, -6, 722], 30, "linear"], [5.2, [17, -5, 706], 60]]),
        camera("beside", "carrier", "carrier", [-5, 3, -30], [[5.2, [31, 1, 42], 58, "linear"], [10.4, [24, 9, 50], 52]]),
        camera("over", "stage", "stage", [8, 0, -90], [[10.4, [-34, 26, 112], 50, "linear"], [T, [-26, 19, 88], 46]]),
    ];
    cine.shots = cuts([0, "past"], [5.2, "beside"], [10.4, "over"]);
    cine.markers = [{ t: 5.1, name: "arrive", value: "" }, { t: 10.6, name: "say", value: "orbit" }];
    cine.texts = cine.texts.map((text) => ({ ...text, t: 11.2, duration: 4.2 }));
    cine.sounds = [{ t: 2.6, sound: "World/shuttle_launch", volume: 0.6, at: "carrier", music: false }];
    cine.lights = [
        { light: "ship_engines", intensity: [key(0, 0.5), key(4.6, 0.35), key(7, 0.05, "out"), key(T, 0.05)] },
        { light: "ship_lift", intensity: [key(0, 0), key(5.0, 0.2), key(6.4, 0.8, "in_out"), key(9.6, 0.7), key(STOP, 0, "out"), key(T, 0)] },
    ];
    cine.shake = [key(0, 0), key(3.6, 0.02), key(4.6, 0.5, "in"), key(5.2, 0.06, "out"), key(9, 0.05), key(STOP, 0, "out")];
    cine.fade = [];
    cine.ambient_scale = [key(0, 2.2), key(T, 2.2)];
    write("ship_arrive", cine);
}

// Under way: her drive lighting, and off ahead into the dark
{
    const T = 10.5;
    const LIGHT = 2.6;
    const cine = read("ship_depart");
    cine.duration = T;
    cine.actor_tracks = track(T, (t) => ({ position: [0, 0, -(2.4 * Math.pow(Math.max(t - LIGHT, 0), 2) + 1.9 * Math.pow(Math.max(t - LIGHT - 1.4, 0), 5))], rotation: [0, 0, 0] }));
    cine.cameras = [
        camera("beside", "carrier", "carrier", [0, 2, -4], [[0, [-30, 3, 6], 50, "linear"], [5.0, [-27, 5, 40], 54]]),
        camera("behind", "stage", "carrier", [0, 2, -20], [[5.0, [-15, 9, 34], 56, "linear"], [T, [-13, 8, 24], 40]]),
    ];
    cine.shots = cuts([0, "beside"], [5.0, "behind"]);
    cine.texts = cine.texts.map((text) => ({ ...text, t: 6.4 }));
    cine.lights = [{ light: "ship_engines", intensity: [key(0, 0.05), key(1.2, 0.3, "in_out"), key(LIGHT + 0.6, 1, "in"), key(T, 1)] }];
    cine.shake = [key(0, 0), key(LIGHT, 0.02, "in"), key(LIGHT + 0.7, 0.4, "in"), key(6, 0.05, "out"), key(8, 0, "out")];
    cine.fade = [];
    cine.ambient_scale = [key(0, 2.2), key(T, 2.2)];
    write("ship_depart", cine);
}
