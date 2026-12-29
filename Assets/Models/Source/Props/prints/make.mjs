// Draws every page, label and screen the props carry onto one sheet: node make.mjs
import { execFileSync } from "node:child_process";
import { mkdtempSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";

const here = dirname(fileURLToPath(import.meta.url));
const picture = resolve(here, "../../../../Textures/prints.png");
const W = 4096, H = 2368, PAD = 10;
const cells = [];
const add = (name, w, h, back, html, css = "") => cells.push({ name, w, h, back, html, css });

let seed = 7;
const rand = () => ((seed = (seed * 16807) % 2147483647) / 2147483647);
const bars = (w, h) => {
    let x = 0, out = "";
    while (x < w - 4) {
        const b = 1 + Math.floor(rand() * 3);
        out += `<i style="position:absolute;left:${x}px;top:0;width:${b}px;height:${h}px;background:#111"></i>`;
        x += b + 1 + Math.floor(rand() * 3);
    }
    return `<div style="position:relative;width:${w}px;height:${h}px">${out}</div>`;
};
const table = (rows, head) => `<table>${head ? `<tr>${head.map((c) => `<th>${c}</th>`).join("")}</tr>` : ""}${rows.map((r) => `<tr>${r.map((c) => `<td>${c}</td>`).join("")}</tr>`).join("")}</table>`;
const hand = (t) => `<span class="hand">${t}</span>`;

// Pages, A4
const A4 = [380, 537], white = "#e9e7df";
add("page_log", ...A4, white, `<h1>SHIFT LOG</h1><div class="sub">Section B &nbsp; Sheet 14</div>` + table([
    ["06:00", hand("took over, all quiet")], ["07:15", hand("pump 2 noisy, oiled it")], ["09:40", hand("filters changed")], ["11:00", hand("water 62%")],
    ["13:30", hand("lamp out by stairs")], ["14:10", hand("lamp changed")], ["16:00", hand("water 60%")], ["17:45", hand("door 4 sticking")], ["18:00", hand("handed over")], ["", ""], ["", ""], ["", ""]], ["TIME", "ENTRY"]), "page");
add("page_check", ...A4, white, `<h1>DAILY CHECKS</h1><div class="sub">Tick when done. Report faults to the duty desk.</div>` + table(
    ["Air pressure", "Oxygen", "Water level", "Water filters", "Main pump", "Standby pump", "Generator fuel", "Generator oil", "Emergency lamps", "Extinguishers", "First aid box", "Outer doors", "Radio"].map((t, i) => [t, i < 9 ? hand("&#10003;") : "", i < 9 ? hand(["ok", "ok", "62", "new", "ok", "ok", "3/4", "low", "ok"][i]) : ""]), ["ITEM", "&#10003;", "READING"]), "page");
add("page_stores", ...A4, white, `<h1>STORES REQUEST</h1><div class="sub">Form 12. One item to a line.</div>` + table([
    ["4", "Filter, air, 300 mm"], ["2", "Seal kit, pump"], ["12", "Lamp, tube"], ["1", "Hose, 10 m"], ["6", "Gloves, pair, large"], ["2", "Oil, 5 l"], ["24", "Cell, 1.5 V"], ["1", "Ladder, step"], ["", ""], ["", ""]], ["QTY", "ITEM"]) +
    `<div class="foot">Requested by ${hand("B shift")}<br>Issued ______________</div>`, "page");
add("page_safety", ...A4, white, `<div class="band">BEFORE WORK</div><ol><li>Tell the duty desk where you are going.</li><li>Isolate the supply and lock it off.</li><li>Test that it is dead.</li><li>Wear gloves and eye protection.</li><li>Never work alone on live plant.</li><li>Clear up and sign the work off.</li></ol><div class="band dark">EMERGENCY: PRESS ANY RED BUTTON</div>`, "page big");
add("page_rota", ...A4, white, `<h1>SHIFT ROTA</h1>` + table([["MON", "A", "B", "C"], ["TUE", "A", "B", "C"], ["WED", "C", "A", "B"], ["THU", "C", "A", "B"], ["FRI", "B", "C", "A"], ["SAT", "B", "C", "A"], ["SUN", "off", "C", "A"]], ["", "06-14", "14-22", "22-06"]) +
    `<h2>MEALS</h2>${table([["Breakfast", "05:30"], ["Dinner", "13:30"], ["Supper", "21:30"]])}`, "page roomy");
add("page_text", ...A4, white, `<h1>PUMP ROOM: RESTARTING AFTER A LOSS OF POWER</h1><p>1. Check that the suction valve is open and the delivery valve is shut.</p><p>2. Bleed the casing until water runs clear.</p><p>3. Switch the isolator on. Wait for the green lamp.</p><p>4. Press START and hold for three seconds.</p><p>5. Open the delivery valve slowly. The gauge should rise to 4 bar and stay there.</p><p>6. If the gauge falls back, stop the pump and start again from step 2.</p><p>7. Enter the time and the reading in the log.</p><h2>Do not leave the pump running against a shut valve for more than one minute.</h2>`, "page");
add("page_plan", 620, 438, white, `<h1>FIRE AND EVACUATION</h1><svg width="570" height="300" viewBox="0 0 570 300" fill="none" stroke="#222" stroke-width="3"><path d="M5 5H565V295H5Z M200 5V120 M5 120H140 M250 120H565 M390 120V5 M5 180H240 M240 180V295 M390 180V295 M390 180H565"/><path d="M100 150H530" stroke="#1d7a3c" stroke-width="5" stroke-dasharray="12 7"/><path d="M520 140l18 10-18 10z" fill="#1d7a3c" stroke="#1d7a3c"/><circle cx="100" cy="150" r="7" fill="#b3261e" stroke="none"/></svg><p><b style="color:#b3261e">&#9679;</b> You are here &nbsp; <b style="color:#1d7a3c">&#9644;</b> Way out &nbsp; Leave by the nearest way out. Meet at the landing pad.</p>`, "page");

// Notes by hand, square
const note = (name, back, t, size = 30) => add(name, 200, 200, back, `<div class="note" style="font-size:${size}px">${t}</div>`);
note("note_a", "#efe08a", "filters<br>due friday");
note("note_b", "#efe08a", "KEEP THIS<br>DOOR SHUT");
note("note_c", "#b9d3ea", "wash your<br>own mug");
note("note_d", "#eec3b4", "pump 2<br>still noisy");

// A whiteboard
add("whiteboard", 1180, 686, "#eef0ee", `<div class="wb"><div style="left:50px;top:30px;color:#a3231b;font-size:54px"><u>THIS WEEK</u></div>
<div style="left:50px;top:128px"><s>change filters</s></div><div style="left:50px;top:200px"><s>lamps, corridor</s></div><div style="left:50px;top:272px">seals, pump 2</div><div style="left:50px;top:344px">count the stores</div><div style="left:50px;top:416px">grease door 4</div><div style="left:50px;top:488px">fuel: ask for 2 more</div>
<svg style="position:absolute;left:520px;top:20px" width="650" height="640" viewBox="0 0 650 640" fill="none" stroke="#1c4a8c" stroke-width="6" stroke-linecap="round"><path d="M22 62L190 56 194 158 18 164Z M392 60L590 54 594 160 388 166Z M396 330L594 334 590 440 392 436Z M26 336L200 330 196 436 22 440Z"/><path d="M202 108L376 106 M356 92L378 106 358 122 M492 172L494 316 M478 298L494 318 508 298 M384 384L214 386 M232 370L212 386 234 402" stroke="#a3231b"/></svg>
<div style="left:572px;top:100px;color:#1c4a8c">TANK</div><div style="left:948px;top:100px;color:#1c4a8c">PUMP</div><div style="left:940px;top:376px;color:#1c4a8c">FILTER</div><div style="left:588px;top:376px;color:#1c4a8c">TAPS</div>
<div style="left:742px;top:66px;color:#a3231b;font-size:30px">4 bar</div><div style="left:1030px;top:240px;color:#a3231b;font-size:30px">3.5 bar</div><div style="left:560px;top:540px;font-size:40px">62% &rarr; 60% &rarr; 57% ?</div></div>`);

// Labels
const label = (name, w, h, body, back = "#e9e7df") => add(name, w, h, back, `<div class="label">${body}</div>`);
label("carton", 260, 170, `<b>STORES</b><span>FILTER, AIR 300 MM</span><span>QTY 4 &nbsp; 6.2 KG</span>${bars(236, 44)}<span style="font-size:13px">40 218 775</span>`);
label("carton_b", 260, 170, `<b>STORES</b><span>LAMP, TUBE 600 MM</span><span>QTY 12 &nbsp; 3.4 KG</span>${bars(236, 44)}<span style="font-size:13px">40 218 412</span>`);
label("drawer", 160, 72, `<b style="font-size:30px;text-align:center;border:0">A - F</b>`);
label("shelf", 220, 44, `<b style="font-size:24px;border:0;white-space:nowrap">BAY 2 &nbsp; FILTERS</b>`);
label("tag_drive", 150, 108, `<b style="font-size:22px">DATA</b><span style="font-size:15px">SERIAL 40771</span><span style="font-size:15px">KEEP DRY</span>`);
label("tag_records", 150, 108, `<b style="font-size:22px">RECORDS</b><span style="font-size:15px">SERIAL 11863</span><span style="font-size:15px">KEEP DRY</span>`);
label("tag_card", 168, 96, `<b style="font-size:22px">ACCESS</b><span style="font-size:16px">ALL DOORS</span><span style="font-size:16px">NO. 0417</span>`);
label("tag_sample", 120, 100, `<b style="font-size:20px">SAMPLE</b><span style="font-size:15px">DO NOT OPEN</span>`);
label("tag_battery", 90, 150, `<b style="font-size:24px">12 V</b><span style="font-size:15px">40 AH</span><span style="font-size:15px">DO NOT BURN</span>`);
label("tag_fuse", 88, 36, `<span style="font-size:20px;margin-top:-6px">16 A</span>`);
add("level", 80, 420, "#e9e7df", ["100", "75", "50", "25", "0"].map((t, i) => `<div style="position:absolute;left:6px;top:${8 + i * 92}px;font:700 22px/30px Arial;color:#161616"><u style="display:inline-block;width:22px;height:4px;background:#161616;margin:0 8px 6px 0"></u>${t}</div>`).join(""));
add("meter", 220, 220, "#e9e7df", `<svg width="220" height="220" viewBox="-110 -132 220 220" font-family="Arial" font-weight="700" fill="#161616" text-anchor="middle">${[0, 100, 200, 300, 400, 500].map((v, i) => { const a = (-55 + i * 22) * Math.PI / 180, s = Math.sin(a), c = -Math.cos(a); return `<path d="M${s * 78} ${c * 78}L${s * 94} ${c * 94}" stroke="#161616" stroke-width="5"/><text x="${s * 60}" y="${c * 60 + 8}" font-size="20">${v}</text>`; }).join("")}<text x="0" y="34" font-size="30">V</text></svg>`);
label("tote", 200, 100, `<b style="font-size:26px">SEALS</b><span style="font-size:20px">PUMP, 40 MM</span>`);
for (const [n, t] of [["binder_a", "LOGS"], ["binder_b", "PLANT"], ["binder_c", "STORES"], ["binder_d", "SAFETY"]])
    add(n, 64, 190, white, `<div style="position:absolute;left:0;top:0;width:190px;height:64px;transform:translate(64px,0) rotate(90deg);transform-origin:0 0;font:700 34px/64px Arial;text-align:center;color:#1a1a1a">${t}</div>`);
add("drum", 460, 220, white, `<div class="label"><b style="font-size:44px">LUBRICATING OIL</b><div style="display:flex;gap:22px;align-items:center"><svg width="110" height="110" viewBox="0 0 110 110"><path d="M55 4L106 55 55 106 4 55Z" fill="#fff" stroke="#c3271d" stroke-width="7"/><path d="M55 26c4 16 22 22 18 40-2 11-11 15-18 15s-16-5-17-15c-1-9 5-12 8-18 2 5 5 7 8 7 3-9-2-17 1-29z" fill="#111"/></svg><div style="font-size:26px;line-height:34px">200 LITRES<br>KEEP FROM FLAME<br>STORE UPRIGHT</div></div></div>`);
add("ammo", 400, 200, "#d9b93a", `<div class="label" style="padding:12px 18px"><b style="font-size:52px;border-color:#1a1a1a">AMMUNITION</b><span style="font-size:30px">MIXED, BOXED</span><span style="font-size:30px">KEEP DRY</span></div>`);
add("ammo_lid", 400, 200, "#39412c", `<div class="stencil"><div style="font-size:62px">AMMUNITION</div><div style="font-size:40px">18 KG &nbsp; THIS SIDE UP</div></div>`);
for (const [n, t, c] of [["ammo_rifle", "RIFLE", "#b9a06a"], ["ammo_pistol", "PISTOL", "#a8b0b4"], ["ammo_shell", "SHELLS", "#a8402c"]])
    add(n, 220, 130, c, `<div style="font:700 44px/60px Arial;text-align:center;color:#151515;padding-top:14px">${t}<div style="font:600 24px/30px Arial">${t === "SHELLS" ? "25" : "50"} ROUNDS</div></div>`);
add("extinguisher", 330, 300, white, `<div style="background:#b3261e;color:#fff;font:700 40px/58px Arial;text-align:center">FIRE</div><div style="font:600 20px/27px Arial;padding:10px 16px;color:#151515">1 &nbsp; Pull the pin<br>2 &nbsp; Aim at the foot of the fire<br>3 &nbsp; Squeeze the lever<br>4 &nbsp; Sweep from side to side<br><br>FOAM &nbsp; 6 LITRES<br>Not for electrical fires</div>`);
add("gas", 250, 150, "#e9e7df", `<div class="label"><b style="font-size:36px">ARGON</b><span style="font-size:22px">200 BAR</span><span style="font-size:22px">NO NAKED FLAME</span></div>`);
add("plate", 260, 160, "#8f9294", `<div style="font:600 17px/24px Arial;color:#17191a;padding:10px 14px;border:2px solid #4a4d4f;margin:4px;height:124px;box-sizing:border-box">TYPE 40-3<br>SERIAL 118206<br>400 V &nbsp; 50 HZ &nbsp; 7.5 KW<br>2900 RPM</div>`);
add("plate_yellow", 360, 150, "#d8a81e", `<div style="font:700 40px/50px Arial;color:#151515;text-align:center;padding-top:22px">DANGER<div style="font:600 26px/34px Arial">HIGH VOLTAGE</div></div>`);
add("fuel", 420, 170, "#d7d3c4", `<div style="font:700 66px/80px Arial;color:#8f1d15;text-align:center;padding-top:8px">FUEL<div style="font:700 30px/40px Arial;color:#151515">NO SMOKING</div></div>`);
add("flammable", 170, 170, "#c3271d", `<svg width="170" height="170" viewBox="0 0 170 170"><path d="M85 14L156 85 85 156 14 85Z" fill="none" stroke="#fff" stroke-width="5"/><path d="M85 40c6 22 30 30 25 54-3 15-15 20-25 20s-22-7-23-20c-1-12 7-16 11-24 2 6 6 9 11 9 4-12-3-23 1-39z" fill="#fff"/><path d="M56 124H114" stroke="#fff" stroke-width="6"/></svg>`);
add("cross", 200, 200, "#e9e9e4", `<svg width="200" height="200"><path d="M74 24h52v50h50v52h-50v50H74v-50H24V74h50z" fill="#1f7a45"/></svg>`);
add("crate", 300, 150, "#b7905f", `<div class="stencil" style="color:#2a2018"><div style="font-size:44px">FRAGILE</div><div style="font-size:30px">THIS WAY UP &uarr;&uarr;</div></div>`);
// Faces of dials
const ticks = (n, a0, a1, r0, r1, w, c = "#161616") => Array.from({ length: n }, (_, i) => { const a = ((a0 + ((a1 - a0) * i) / (n - 1)) * Math.PI) / 180; return `<path d="M${100 + Math.sin(a) * r0} ${100 - Math.cos(a) * r0}L${100 + Math.sin(a) * r1} ${100 - Math.cos(a) * r1}" stroke="${c}" stroke-width="${w}"/>`; }).join("");
const ring = (list, a0, step, r, size) => list.map((t, i) => { const a = ((a0 + step * i) * Math.PI) / 180; return `<text x="${100 + Math.sin(a) * r}" y="${100 - Math.cos(a) * r + size * 0.35}" font-size="${size}" text-anchor="middle" font-family="Arial" font-weight="600" fill="#161616">${t}</text>`; }).join("");
add("clock", 320, 320, "#efeee8", `<svg width="320" height="320" viewBox="0 0 200 200">${ticks(61, 0, 360, 90, 95, 1)}${ticks(13, 0, 360, 85, 95, 3.4)}${ring([12, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11], 0, 30, 72, 19)}</svg>`);
add("gauge", 200, 200, "#efeee8", `<svg width="200" height="200" viewBox="0 0 200 200">${ticks(31, -135, 135, 82, 92, 2)}${ticks(7, -135, 135, 74, 92, 5)}${ring([0, 2, 4, 6, 8, 10, 12], -135, 45, 56, 20)}<path d="M ${100 + Math.sin(1.57) * 87} ${100 - Math.cos(1.57) * 87} A 87 87 0 0 1 ${100 + Math.sin(2.356) * 87} ${100 - Math.cos(2.356) * 87}" fill="none" stroke="#b3261e" stroke-width="8"/><text x="100" y="168" font-size="20" text-anchor="middle" font-family="Arial" fill="#161616">bar</text></svg>`);
// What a machine sells, a can's label all the way round it and a packet's front
const drops = (n, w, h, c, r0, r1, o) => Array.from({ length: n }, () => `<circle cx="${(rand() * w).toFixed(0)}" cy="${(rand() * h).toFixed(0)}" r="${(r0 + rand() * (r1 - r0)).toFixed(1)}" fill="${c}" opacity="${o}"/>`).join("");
const slice = (x, y, r, rind, flesh) => `<g transform="translate(${x} ${y})"><circle r="${r}" fill="${rind}"/><circle r="${r * 0.88}" fill="#fff6d8"/>${Array.from({ length: 8 }, (_, i) => { const p = (i * Math.PI) / 4 + 0.08, q = ((i + 1) * Math.PI) / 4 - 0.08, k = r * 0.8; return `<path d="M${Math.cos((p + q) / 2) * r * 0.08} ${Math.sin((p + q) / 2) * r * 0.08}L${Math.cos(p) * k} ${Math.sin(p) * k}A${k} ${k} 0 0 1 ${Math.cos(q) * k} ${Math.sin(q) * k}Z" fill="${flesh}"/>`; }).join("")}</g>`;
const art = (name, w, h, back, inside) => add(name, w, h, back, `<svg width="${w}" height="${h}" viewBox="0 0 ${w} ${h}" font-family="Arial" text-anchor="middle">${inside}</svg>`);
const word = (x, y, size, c, t, extra = "") => `<text x="${x}" y="${y}" font-size="${size}" font-weight="900" fill="${c}" ${extra}>${t}</text>`;
const round = (t, size, c, edge) => [130, 390].map((x) => `<text x="${x}" y="118" font-size="${size}" font-weight="900" font-style="italic" fill="${c}" stroke="${edge}" stroke-width="8" paint-order="stroke" transform="rotate(-7 ${x} 118)">${t}</text>`).join("");
const small = (c) => [130, 390].map((x) => `<text x="${x}" y="206" font-size="19" font-weight="700" fill="${c}">330 ML</text>`).join("") + `<path d="M0 8H520 M0 212H520" stroke="${c}" stroke-width="3" opacity=".6"/>`;
art("can_a", 520, 220, "#a3171a", `<path d="M0 150C90 90 170 200 260 150S430 90 520 150V220H0Z" fill="#5e0b0f"/><path d="M0 140C90 80 170 190 260 140S430 80 520 140" fill="none" stroke="#f4ead8" stroke-width="9"/>${round("COLA", 76, "#fffaf0", "#5e0b0f")}${small("#f4ead8")}`);
art("can_b", 520, 220, "#f1cf3a", `${slice(20, 170, 62, "#d9a514", "#f3c92c")}${slice(262, 178, 62, "#d9a514", "#f3c92c")}${slice(505, 170, 62, "#d9a514", "#f3c92c")}${round("LEMON", 60, "#1f5a30", "#fdf3bd")}${small("#1f5a30")}`);
art("can_c", 520, 220, "#2f7fb8", `<rect width="520" height="220" fill="#8cc7e6"/><path d="M0 120C60 100 120 140 190 120S320 100 390 122 470 104 520 120V220H0Z" fill="#2f7fb8"/><path d="M0 156C60 136 120 176 190 156S320 136 390 158 470 140 520 156V220H0Z" fill="#1d5a8c"/>${drops(34, 520, 110, "#ffffff", 2, 6, 0.55)}${round("WATER", 60, "#ffffff", "#1d5a8c")}${small("#e6f3fa")}`);
art("can_d", 520, 220, "#e87417", `<path d="M0 150H520V220H0Z" fill="#b9480c"/>${slice(0, 176, 56, "#c95608", "#f59a2a")}${slice(260, 176, 56, "#c95608", "#f59a2a")}${slice(520, 176, 56, "#c95608", "#f59a2a")}${round("ORANGE", 54, "#fff3dc", "#a53f08")}${small("#fff3dc")}`);
const packet = (name, back, light, dark, title, size, picture, what) => art(name, 220, 330, back, `<path d="M0 0H220V330H0Z" fill="${back}"/><path d="M0 120C60 80 150 170 220 110V330H0Z" fill="${dark}"/>${picture}<rect y="0" width="220" height="20" fill="${light}" opacity=".85"/><rect y="310" width="220" height="20" fill="${light}" opacity=".85"/><g transform="rotate(-8 110 90)"><rect x="12" y="50" width="196" height="64" rx="10" fill="${light}"/>${word(110, 50 + 32 + size * 0.36, size, dark, title)}</g><text x="110" y="298" font-size="17" font-weight="700" fill="${light}">${what}</text>`);
const crisp = (x, y, r, t) => `<g transform="translate(${x} ${y}) rotate(${t})"><ellipse rx="${r}" ry="${r * 0.72}" fill="#e9b23c" stroke="#b97a17" stroke-width="3"/><path d="M${-r * 0.6} 0Q0 ${-r * 0.4} ${r * 0.6} 0M${-r * 0.5} ${r * 0.25}Q0 ${-r * 0.1} ${r * 0.5} ${r * 0.25}" fill="none" stroke="#c98f22" stroke-width="3"/></g>`;
packet("pack_a", "#d6302a", "#ffe9a8", "#8c120f", "CHIPS", 44, crisp(70, 215, 42, -20) + crisp(142, 190, 40, 25) + crisp(112, 248, 44, 5), "SALTED &nbsp;35 G");
const nut = (x, y, t) => `<g transform="translate(${x} ${y}) rotate(${t})"><path d="M-30 0C-30 -20 -8 -18 0 -10 8 -18 30 -20 30 0 30 20 8 18 0 10 -8 18 -30 20 -30 0Z" fill="#d7a45c" stroke="#8a5a24" stroke-width="3"/><path d="M-18 -6v12M-9 -5v10M9 -5v10M18 -6v12" stroke="#b27d3b" stroke-width="3"/></g>`;
packet("pack_b", "#3f7a35", "#f3ebc4", "#1e4219", "PEANUTS", 37, nut(66, 200, -25) + nut(150, 186, 30) + nut(80, 254, 12) + nut(150, 244, -15), "ROASTED &nbsp;50 G");
packet("pack_c", "#e0a53b", "#fff4d6", "#6b3d14", "OAT BAR", 38, `<g transform="rotate(-14 110 220)"><rect x="38" y="188" width="144" height="60" rx="9" fill="#b8803a" stroke="#7a4c1b" stroke-width="4"/>${Array.from({ length: 26 }, () => `<ellipse cx="${48 + rand() * 124}" cy="${196 + rand() * 44}" rx="8" ry="4.5" fill="#e2b771" transform="rotate(${(rand() * 90).toFixed(0)} ${(48 + rand() * 124).toFixed(0)} 218)"/>`).join("")}</g>`, "HONEY &nbsp;45 G");
packet("pack_d", "#5b2c8a", "#f2d27a", "#2b0f49", "CHOC", 52, `<g transform="rotate(-12 110 218)">${[0, 1, 2].map((i) => [0, 1].map((j) => `<rect x="${42 + i * 46}" y="${176 + j * 42}" width="44" height="40" rx="5" fill="#5a3018"/><rect x="${49 + i * 46}" y="${182 + j * 42}" width="30" height="27" rx="3" fill="#74421f"/>`).join("")).join("")}</g>`, "MILK &nbsp;50 G");
art("scr_vend", 800, 150, "#8d1013", `<defs><linearGradient id="v" x2="0" y2="1"><stop offset="0" stop-color="#c4201f"/><stop offset="1" stop-color="#7a0d10"/></linearGradient></defs><rect width="800" height="150" fill="url(#v)"/><path d="M0 128C200 92 560 168 800 112V150H0Z" fill="#ffd9a0" opacity=".9"/>
<g transform="translate(70 70) rotate(-10)"><rect x="-25" y="-46" width="50" height="92" rx="8" fill="#f6efe0"/><path d="M-25 6C-8 -8 8 20 25 6V30H-25Z" fill="#c4201f"/><rect x="-21" y="-52" width="42" height="8" rx="3" fill="#b9bcc0"/></g>
<g transform="translate(730 70) rotate(9)"><path d="M-32 -50L-26 -44 -20 -50 -14 -44 -8 -50 -2 -44 4 -50 10 -44 16 -50 22 -44 28 -50 32 -46V46L26 50 20 44 14 50 8 44 2 50 -4 44 -10 50 -16 44 -22 50 -28 44 -32 48Z" fill="#f3c63f"/><ellipse rx="20" ry="14" cy="8" fill="#e9922c"/></g>
${word(400, 92, 70, "#fff7e6", "DRINKS &amp; SNACKS", 'letter-spacing="1" stroke="#5c090b" stroke-width="10" paint-order="stroke" stroke-linejoin="round" textLength="540" lengthAdjust="spacingAndGlyphs"')}`);
art("vend_price", 560, 26, "#14161a", Array.from({ length: 6 }, (_, i) => `<rect x="${i * 93.3 + 12}" y="3" width="69" height="20" rx="3" fill="#f2efe4"/><text x="${i * 93.3 + 46}" y="18.5" font-size="15" font-weight="700" fill="#151515">${["120", "120", "140", "90", "110", "110"][i]}</text>`).join(""));
add("vend_keys", 190, 250, "#17191b", `<div style="display:grid;grid-template-columns:repeat(3,1fr);gap:9px;padding:12px;font:700 28px/46px Arial;color:#141414;text-align:center">${["A", "B", "C", "D", "E", "1", "2", "3", "4", "5", "6", "7"].map((k) => `<div style="background:#b9bcbd">${k}</div>`).join("")}</div>`);

// A solar panel's cells, six by ten
add("solar", 360, 600, "#10141c", `<svg width="360" height="600" viewBox="0 0 360 600">${Array.from({ length: 60 }, (_, i) => { const x = 6 + (i % 6) * 58, y = 6 + Math.floor(i / 6) * 58.8; return `<path d="M${x + 7} ${y}h44l7 7v44.8l-7 7h-44l-7 -7v-44.8z" fill="#0f1f40"/><path d="M${x + 10} ${y}v58.8M${x + 29} ${y}v58.8M${x + 48} ${y}v58.8" stroke="#9aa6b8" stroke-width="1.6"/>`; }).join("")}</svg>`);
label("load", 260, 110, `<b style="font-size:30px">630 KG</b><span style="font-size:24px">8 PERSONS</span>`, "#b9bcbe");
label("inverter", 260, 150, `<b style="font-size:34px">DC 600 V</b><span style="font-size:22px">LIVE IN DAYLIGHT</span><span style="font-size:22px">ISOLATE FIRST</span>`, "#d8a81e");

// Screens
const scr = (name, w, h, body) => add(name, w, h, "#071014", `<div class="scr">${body}</div>`);
const M = [560, 308];
const log = [["05:58", "Shift change"], ["06:12", "Door 4 closed"], ["06:40", "Pump 2 vibration high"], ["06:41", "Pump 2 stopped by hand"], ["07:02", "Pump 1 started"], ["07:15", "Pump 2 test run"], ["09:40", "Filter change, bank B"], ["11:00", "Water level 62%"], ["13:30", "Lamp fault, stairs"], ["14:12", "Lamp fault cleared"]];
scr("scr_log", ...M, `<div class="bar"><b>EVENT LOG</b><span>PAGE 1 OF 9</span></div>${log.slice(0, 9).map(([t, e]) => `<div class="row"><i>${t}</i><span${/high|fault,/.test(e) ? ' class="warn"' : ""}>${e}</span></div>`).join("")}`);
const meter = (t, v, r, warn) => `<div class="row"><span style="width:118px">${t}</span><span style="width:260px;height:15px;border:1px solid #4f7683;margin-top:6px"><u style="display:block;height:15px;width:${v}%;background:${warn ? "#d08a24" : "#4fa3b5"}"></u></span><em${warn ? ' class="warn"' : ""}>${r}</em></div>`;
scr("scr_status", ...M, `<div class="bar"><b>PLANT STATUS</b><span>LIVE</span></div>${meter("AIR", 84, "101 kPa")}${meter("OXYGEN", 70, "20.9 %")}${meter("WATER", 62, "62 %")}${meter("FUEL", 31, "31 %", 1)}${meter("HEAT", 55, "19 C")}${meter("POWER", 47, "142 kW")}${meter("PUMP 1", 78, "2900")}${meter("PUMP 2", 0, "STOP", 1)}`);
const wave = (w, h, n, k) => { let y = h * 0.5, out = `M0 ${y.toFixed(0)}`; for (let i = 1; i <= n; i++) { y = Math.min(h - 6, Math.max(6, y + (rand() - 0.5) * k + (h * 0.5 - y) * 0.12)); out += `L${((w * i) / n).toFixed(1)} ${y.toFixed(1)}`; } return out; };
const grid = (w, h) => { let o = ""; for (let i = 0; i <= 8; i++) o += `M${(w * i) / 8} 0V${h}`; for (let i = 0; i <= 4; i++) o += `M0 ${(h * i) / 4}H${w}`; return `<path d="${o}" stroke="#1d3a44" stroke-width="1" fill="none"/>`; };
scr("scr_chart", ...M, `<div class="bar"><b>PRESSURE, 24 H</b><span>KPA</span></div><svg width="520" height="218" style="margin:12px 20px">${grid(520, 190)}<path d="${wave(520, 190, 70, 44)}" fill="none" stroke="#78c7d8" stroke-width="3"/><path d="${wave(520, 190, 70, 26)}" fill="none" stroke="#d08a24" stroke-width="2"/><g font-family="Consolas" font-size="17" fill="#8fb4bd"><text x="0" y="212">00</text><text x="122" y="212">06</text><text x="252" y="212">12</text><text x="382" y="212">18</text><text x="500" y="212">24</text></g></svg>`);
scr("scr_table", ...M, `<div class="bar"><b>STORES</b><span>BAY 2</span></div><div class="row"><i style="width:76px">CODE</i><i style="width:300px">ITEM</i><i>LEFT</i></div>${[["2041", "Filter, air", "4"], ["2042", "Filter, water", "11"], ["2107", "Seal kit, pump", "0"], ["2115", "Hose, 10 m", "3"], ["2230", "Lamp, tube", "26"], ["2231", "Lamp, lens", "8"], ["2302", "Cell, 1.5 V", "140"], ["2318", "Gloves, pair", "19"]].map((r) => `<div class="row${r[2] === "0" ? " warn" : ""}"><span style="width:76px">${r[0]}</span><span style="width:300px">${r[1]}</span><span>${r[2]}</span></div>`).join("")}`);
scr("scr_login", ...M, `<div style="text-align:center;padding-top:74px;font-size:26px">DUTY DESK<div style="margin:26px auto 0;width:280px;height:42px;border:2px solid #78c7d8;text-align:left;font-size:24px;line-height:42px;padding-left:12px">ID <b>&#9608;</b></div><div style="font-size:18px;color:#8fb4bd;padding-top:20px">Touch card or type number</div></div>`);
scr("scr_wall", 1180, 650, `<div class="bar" style="font-size:30px;line-height:56px;height:56px"><b>SITE OVERVIEW</b><span>ALL SECTIONS</span></div>
<svg style="position:absolute;left:30px;top:84px" width="760" height="380" viewBox="0 0 760 380" fill="none" stroke="#78c7d8" stroke-width="4"><path d="M20 20H300V180H20Z M300 20H470V330H300Z M20 180H300V330H20Z M470 20H740V150H470Z M470 150H620V330H470Z M620 150H740V330H620Z"/><path d="M130 180h40 M300 90v40 M470 90v40 M300 250v40 M545 150h40 M620 230v40" stroke="#071014" stroke-width="8"/><g font-family="Consolas" font-size="25" fill="#cfe7ec" stroke="none"><text x="44" y="60">PLANT</text><text x="44" y="220">STORES</text><text x="322" y="60">HALL</text><text x="494" y="60">CONTROL</text><text x="490" y="190">LAB</text><text x="640" y="190">AIR</text></g><g stroke="none"><circle cx="270" cy="50" r="9" fill="#d08a24"/><circle cx="440" cy="50" r="9" fill="#4fb57c"/><circle cx="270" cy="210" r="9" fill="#4fb57c"/><circle cx="710" cy="50" r="9" fill="#4fb57c"/><circle cx="590" cy="180" r="9" fill="#4fb57c"/><circle cx="714" cy="180" r="9" fill="#4fb57c"/></g></svg>
<svg style="position:absolute;left:30px;top:490px" width="760" height="130">${grid(760, 128)}<path d="${wave(760, 128, 90, 34)}" fill="none" stroke="#78c7d8" stroke-width="3"/></svg>
<div style="position:absolute;left:830px;top:84px;width:330px;font-size:27px;line-height:50px">${[["AIR", "101 kPa"], ["OXYGEN", "20.9 %"], ["WATER", "62 %"], ["FUEL", "31 %"], ["HEAT", "19 C"], ["POWER", "142 kW"], ["PUMP 1", "RUN"], ["PUMP 2", "STOP"], ["DOOR 4", "SHUT"], ["ELEVATOR", "READY"]].map(([a, b]) => `<div style="display:flex;justify-content:space-between;border-bottom:1px solid #23434d${/31|STOP/.test(b) ? ";color:#e0a03c" : ""}"><span>${a}</span><span>${b}</span></div>`).join("")}</div>`);
scr("scr_lab", 330, 220, `<div class="bar"><b>SAMPLE 7</b></div><svg width="310" height="160" style="margin:8px 10px"><path d="M0 150H310 M0 0V150" stroke="#4f7683" stroke-width="2" fill="none"/><path d="M0 148L40 146 52 60 64 144 110 142 120 20 132 140 180 138 192 92 204 142 250 144 262 118 272 146 310 148" fill="none" stroke="#78c7d8" stroke-width="3"/></svg>`);
scr("scr_gen", 330, 190, `<div style="font-size:26px;line-height:40px;padding:10px 16px"><div style="display:flex;justify-content:space-between"><span>VOLTS</span><b>400</b></div><div style="display:flex;justify-content:space-between"><span>HERTZ</span><b>50.0</b></div><div style="display:flex;justify-content:space-between"><span>LOAD</span><b>38 %</b></div><div style="display:flex;justify-content:space-between"><span>HOURS</span><b>8214</b></div></div>`);
scr("scr_chamber", 440, 192, `<div style="font-size:30px;line-height:46px;padding:22px 24px"><div style="display:flex;justify-content:space-between"><span>INSIDE</span><b>1.0 bar</b></div><div style="display:flex;justify-content:space-between"><span>OUTSIDE</span><b>1.0 bar</b></div><div style="display:flex;justify-content:space-between"><span>OXYGEN</span><b>21 %</b></div></div>`);
for (const [n, t] of [["scr_temp", "4 C"], ["scr_zero", "0:00"], ["scr_rpm", "0000"], ["scr_ready", "READY"]])
    scr(n, 200, 100, `<div style="font:700 ${t.length > 4 ? 50 : 60}px/100px Consolas;text-align:center;color:#9fe0ec">${t}</div>`);

// Packed in shelves, tallest first
cells.sort((a, b) => b.h - a.h);
let x = 0, y = 0, high = 0;
const at = {};
for (const c of cells) {
    if (x + c.w + 2 * PAD > W) { x = 0; y += high; high = 0; }
    c.x = x + PAD; c.y = y + PAD;
    x += c.w + 2 * PAD;
    high = Math.max(high, c.h + 2 * PAD);
    if (c.y + c.h + PAD > H) throw new Error(`no room for ${c.name}`);
    at[c.name] = [c.x / W, c.y / H, (c.x + c.w) / W, (c.y + c.h) / H];
}
const html = `<!doctype html><meta charset="utf-8"><style>
*{box-sizing:border-box}body{margin:0;width:${W}px;height:${H}px;background:#777;position:relative;overflow:hidden;-webkit-font-smoothing:antialiased}
.c{position:absolute;overflow:hidden;color:#1b1b1b;font-family:Arial}.hand{font-family:"Segoe Print";color:#1f2f6b;font-size:15px}
.page{padding:26px 24px;font-size:15px;line-height:21px}.page h1{font:700 23px/27px Arial;margin:0 0 6px}.page h2{font:700 16px/21px Arial;margin:14px 0 6px}.page .sub{font-size:13px;margin-bottom:10px;color:#444}
.page table{border-collapse:collapse;width:100%}.page td,.page th{border:1px solid #666;padding:3px 7px;text-align:left;height:27px;font-size:14px}.page th{font-size:12px;background:#d3d1c7}.page p{margin:0 0 9px}.page .foot{margin-top:24px;line-height:34px}
.roomy td,.roomy th{height:34px;font-size:17px}.big{font-size:20px;line-height:27px;padding:0}.big li{margin:0 22px 14px 0}.big ol{margin:20px 0 16px}.band{background:#d8a81e;font:700 34px/70px Arial;text-align:center}.band.dark{background:#b3261e;color:#fff;font-size:19px;line-height:50px;position:absolute;left:0;right:0;bottom:0}
.note{font-family:"Segoe Print";color:#20242c;text-align:center;padding-top:46px;line-height:1.5}
.wb{position:absolute;inset:0;font-family:"Segoe Print";font-size:40px;color:#22262a}.wb>div{position:absolute;white-space:nowrap}
.label{padding:9px 12px;display:flex;flex-direction:column;gap:4px;font:600 18px/1.22 Arial;color:#161616}.label b{font:700 25px/1.2 Arial;border-bottom:3px solid #222;white-space:nowrap}
.stencil{font-family:"Stencil","Arial Black",Arial;color:#c9c4a4;text-align:center;padding-top:34px;line-height:1.4;white-space:nowrap}
.scr{position:absolute;inset:0;font-family:Consolas;color:#cfe7ec}.scr .bar{display:flex;justify-content:space-between;background:#12323c;padding:0 16px;height:38px;font-size:20px;line-height:38px}.scr .row{display:flex;gap:14px;padding:0 16px;font-size:20px;line-height:29px;white-space:nowrap}.scr i{font-style:normal;color:#8fb4bd}.scr em{font-style:normal}.warn{color:#e0a03c!important}.scr u{text-decoration:none}
</style>${cells.map((c) => `<div class="c" style="left:${c.x - PAD}px;top:${c.y - PAD}px;width:${c.w + 2 * PAD}px;height:${c.h + 2 * PAD}px;background:${c.back}"></div><div class="c ${c.css}" style="left:${c.x}px;top:${c.y}px;width:${c.w}px;height:${c.h}px;background:${c.back}">${c.html}</div>`).join("\n")}`;
const work = mkdtempSync(join(tmpdir(), "prints-"));
const page = join(work, "prints.html");
writeFileSync(page, html);
execFileSync("C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe", ["--headless=new", "--disable-gpu", "--hide-scrollbars", "--force-device-scale-factor=1", `--user-data-dir=${join(work, "profile")}`,
    `--window-size=${W},${H}`, `--screenshot=${picture}`, pathToFileURL(page).href], { stdio: "ignore" });

// The letters the game writes a building's own pages with (Game/World/SitePrints.cpp), white on black, each in its cell
const CELL = [80, 76], BASE = 52, INSET = 12, SIZE = 48, COLUMNS = 25;
const faces = [["sans", "400 48px Arial"], ["bold", "700 48px Arial"], ["hand", '400 48px "Segoe Print"'], ["mono", "400 48px Consolas"]];
const letters = Array.from({ length: 95 }, (_, i) => String.fromCharCode(32 + i));
const typeHigh = Math.ceil((faces.length * letters.length) / COLUMNS) * CELL[1];
const script = `const c=document.querySelector("canvas").getContext("2d");c.fillStyle="#000";c.fillRect(0,0,2000,${typeHigh});c.fillStyle="#fff";const out={};let n=0;
for(const [name,font] of ${JSON.stringify(faces)}){c.font=font;out[name]=[];for(const l of ${JSON.stringify(letters)}){c.fillText(l,(n%${COLUMNS})*${CELL[0]}+${INSET},Math.floor(n/${COLUMNS})*${CELL[1]}+${BASE});out[name].push(+c.measureText(l).width.toFixed(2));n++}}
document.querySelector("pre").textContent=JSON.stringify(out);`;
const typePage = join(work, "type.html");
writeFileSync(typePage, `<!doctype html><meta charset="utf-8"><style>body{margin:0;background:#000}canvas{display:block}pre{display:none}</style><canvas width="2000" height="${typeHigh}"></canvas><pre></pre><script>${script}</script>`);
const edge = (...more) => execFileSync("C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe", ["--headless=new", "--disable-gpu", "--hide-scrollbars", "--force-device-scale-factor=1", `--user-data-dir=${join(work, "profile")}`, ...more, pathToFileURL(typePage).href], { stdio: ["ignore", "pipe", "ignore"], encoding: "utf8", maxBuffer: 1 << 26 });
edge(`--window-size=2000,${typeHigh}`, `--screenshot=${resolve(here, "../../../../Textures/print_type.png")}`);
const wide = JSON.parse(edge("--dump-dom").match(/<pre>(.*?)<\/pre>/s)[1]);
writeFileSync(resolve(here, "../../../../Textures/prints.json"), JSON.stringify({ prints: at, type: { cell: CELL, base: BASE, inset: INSET, size: SIZE, columns: COLUMNS, faces: faces.map(([name]) => ({ name, wide: wide[name] })) } }) + "\n");
console.log(cells.length, "prints, used to", y + high, "of", H);
