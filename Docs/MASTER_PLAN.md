# Master plan: everything before the tutorial and the ending

Written 2026-10-12, in answer to: *tell me the plan of how we will approach everything, in lots of detail -- a full list
before we start the ending and the tutorial.*

This is the one list: what, in what order, and how. The older plans and reviews it was drawn from are gone; what they still had
open is in [Kept from the older plans](#kept-from-the-older-plans).

**How to use it.** You do not need to bring anything up again before its phase comes: if it is in here, it is planned.
The table at the end ([Where your requests went](#where-your-requests-went)) lists everything you have raised and the
phase it is in. Each phase ends playable, tested and pushed. Story, tutorial and ending stay last (your direction), and
nothing here writes lore: where a choice touches the story, it is marked **Your call**.

---

## Done so far (for reference)

- Open exploration: the ship, the 3D system map, travel, seeded systems and planets, outposts, landing regions, saves.
- Non-flat terrain by world; ground scatter by biome (boulders, spires, ice, crystal, basalt, leafy trees, conifers,
  shrubs, grass cards); weather by world (first pass); far sun shadows; planet rendering baked and fast.
- Outposts bigger and busier (size tiers, back streets, parked vehicles, pallets, beacons); owners (CIRRA, independent,
  industrial, abandoned).
- The ship: metal hull, landing gear, a boarding stair that slides out of a covered slot and swings down; the shuttle
  rebuilt (frame, doors, ramp, fin, engines, legs).
- Sky: no sun sweep on takeoff, no glow blobs; the sky fades to space only as the camera itself climbs.
- 74 new footstep clips by surface, each surface in its own folder.
- Every outpost world has air; the home system is the same in every campaign (fixed seed) and Kestrel's world is like
  Earth, so the start can be laid out by hand.

---

## The order from here, and how the game progresses (you, 2026-12-08)

**Your order:** finish the progression and the game loop -- facilities and everything that goes with them included -- then items,
then the AI and the creatures fully, then what is out in space, then more features if wanted.

**The loop (as it stands, and what it is for):** take a contract at the ship's terminal -> fly there (farther pays more, and is
harder) -> the shuttle down -> do the job on site, taking samples and salvage -> back aboard -> sell, claim and restock at an
outpost -> refit -> go farther.

**How the crew gets better (you, 2026-12-08: option C -- frames with module slots; the set ships were cool but not convenient,
and the Lantern looked like an aeroplane, not a spaceship).** Two ladders:
1. **Refits -- the fast ladder** (as now): drive, sensors, hold, shuttle, webbing, tracker, lamp, medbay, fabricator, fitted at an
   outpost's workshop a tier at a time. They belong to the crew and go with them into every ship.
2. **Frames and modules -- the slow ladder.** At an outpost's ship yard (the workshop kiosk's SHIP YARD and FITTING pages):
   - **A frame** is a ship bought whole: its **core** laid out by us to be convenient (the way in with the gear room, terminal and
     loadout locker right by it, the bay, the cockpit, the briefing room, short routes, lifts where there are decks) and a number of
     **slots** -- compartments along her that stand empty and sealed until something is fitted in them. Every frame is a
     spaceship (thrusters, radiators, legs; no wings, tails or aircraft engines), each its own shape, the same paint and the same
     worn kit. Bought once, a ship is theirs for good and can be taken out again at any yard (you, 2026-12-14: no trading in).
     0. *MV Halloran's Promise* -- the starter, no slots: refits only. The worst ship.
     1. *CSV Corwin's Lantern* -- the small frame, 3 slots (made again as a spaceship).
     2. *MV Galloway Star* -- 4 slots.
     3. *ESV Long Watch* -- 6 slots.
     4. *CHV Atlas Benedict* -- the command ship, 8 slots: the only one that carries everything at once.
   - **A module** is bought once and fitted in whichever slot is chosen, on a picture of the ship (FITTING): it becomes the room there
     (its own fittings) **and** a part on her outside at that slot (a thruster pod, a dish, cargo doors...), so two ships of the same
     frame look different. Moving one or taking it out costs nothing, and what is fitted goes into the next ship.
   - **A module does something by itself, at once** (you, 2026-12-14: they were unclear and not rewarding; they only let a refit be
     bought before): each is worth a whole step of one of the refits, on top of those fitted.
     - *Drive section*: crosses further and flies quicker. *Sensor suite*: the charts reach further. *Cargo hold*: more samples, better kept.
     - *Medbay*: the crew patched up between sites. *Workshop*: supplies made out of samples. (Each of these refits needs its room.)
     How many steps of refit a ship takes is her own (armoury.json's `hulls`): the bigger, the more.
   - **Each outpost's yard sells its own range** (you, 2026-12-08: no blueprints -- an outpost that builds a module already knows
     how): the drive section and the cargo hold at every one, the rest at some (the same every visit), so the one wanted is found by
     travelling. More kinds later (lab, armoury, quarters -- with the items phase). Parts found on sites stay in the refits' tiers.
3. **Building and swapping modules only at an outpost** (you, 2026-12-08), space-station outposts too when there are any. Paint too:
   hull, trim and accents, the shuttle with them (PAINT).
4. **Later, with the outpost rework** (you, 2026-12-14): things are bought by going to the right place at an outpost -- modules at the yard,
   kit at a store -- and what is owned is then fitted at the ship's terminal, so that outposts are worth exploring.
   Begun 2026-12-14: three stands to walk between, workshop, stores and shipyard .
   **In the rework** (you, 2026-12-14): you go into the buildings to buy things, and buying a new ship is a cutscene.

**Building it, in order:** (1) the rules -- modules, slots in the campaign, ceilings from modules, the yard and fitting pages,
tests; (2) slots in the frames' models and the modules' rooms and outside parts, built in Blender and put in by the game; (3) each
frame made again round a convenient core, as a spaceship -- the Lantern first; (4) the old FIX 941-948 ships' side rooms become slots.

---

## Phase 1 -- Make it look real ✅

Everything you raised in the last message about looks. Order inside the phase is the order I will do them.

**Done (2026-10-14).** Everything above is in, with these notes:
- 1.4: pebbles, leaf litter (needles under conifers) and moss on rocks; flowers in drifts.
- 1.6: ambient occlusion (r.ao, not with multisampling); the near shadow cascade and the occlusion's small radius do the
  work of contact shadows -- say if anything still looks to float in sunlight.
- 1.8: drifts against the walls on snow and sand worlds, sparks from failing lamps, drops falling from damp ceilings. The
  outposts' own details (steam, smoke, windsocks and flags, blinking mast lights, oil stains, tyre tracks, cables and
  pipes) moved to the outpost rework in Phase 2: the outposts are being rebuilt there, and dressing them now would be
  thrown away.

### 1.1 Worn exteriors for the ship and the shuttle ✅
- **What:** painted metal that has been used: chipped edges, grime in the seams, streaks below vents and windows,
  scuffs where people walk, darker panel lines, the paint a little different from panel to panel.
- **How:** the downloaded texture sets (cargo_crate and the other worn-metal sets) as the base. To avoid the *tiling*
  look you disliked before: each panel gets its own texture offset and rotation (so no repeat lines up), the texture is
  big on the hull (a metre or more per repeat), and a second, larger "dirt" pattern breaks up whatever repeat is left.
  Edges and corners get extra wear from the shape itself (the shader brightens and roughens where faces meet).
- **Also:** functional decals only (hazard stripes, arrows, "NO STEP", panel numbers, the crew's marking slot);
  nothing with story in it.

### 1.2 Real crates and cargo, inside the ship and out ✅
- **What:** the textured cubes become actual objects: ribbed plastic crates with lids and handles, metal cases with
  latches and corner guards, steel drums, gas bottles in racks, cargo nets, pallets wrapped in film, tool chests,
  equipment cases with foam inserts.
- **How:** a small prop library made from parts (as the shuttle is): each prop a few shaped pieces with its own
  material, so the texture fits its shape. One library used by the ship, outposts, facilities and wrecks.

### 1.3 Weather you can feel ✅
- **Sand and dust (your example):** no more cubes. Soft, round, blurred sprites that fade near surfaces; streaks
  blowing past in the wind; and, most important, the air itself thickens: fog density and colour follow the storm, so
  in a sandstorm you see 30-60 m and everything is tinted. Gusts come and go, so visibility breathes.
- **Snow:** soft flakes that drift and swirl, faster streaks in a blizzard; upward faces whiten as it falls.
- **Rain:** streaks lit by lights, splashes on the ground, surfaces darker and shinier when wet, drips under edges;
  thunder and lightning in storms (a flash, then thunder a moment later).
- **Ash:** slow grey flakes; embers glowing in ash storms; a dim orange haze.
- **Wind** drives all of it from one value per site, which also moves the plants (1.4) and sets the sound.
- **Sound:** recorded loops by weather (wind, rain, sand hiss), louder outside, muffled indoors. CC0 where possible.

### 1.4 Grass and things moving in the wind ✅
- **Grass:** dense ground cover where the world has plant life, drawn in rings round the camera (dense close up, thin
  further away, none far out) so it costs little. Colour by biome, patchy, thinner on slopes and paths, none on roads
  and pads.
- **Wind sway:** grass bends and ripples in gusts; shrubs sway; trees bend at the trunk and their leaves flutter; dead
  trees creak. All done in the vertex shader (cheap), by how far each point is from its root.
- **Small things:** pebbles and small stones, leaf litter under trees, flowers or moss on some worlds.

### 1.5 The doorstep and the rest of the flicker (z-fighting) ✅
- The facility doorstep sill is fixed. The automatic test that finds flickering faces will be run on facilities and
  wrecks too, not only the ship and outposts, so new ones are caught before you see them.

### 1.6 Light and air ✅
- Ambient occlusion (darkening in corners and under things), contact shadows, light shafts in dusty or foggy air, fog
  colour matching the sky, auto-exposure tuned (stepping from a dark room into daylight adjusts like an eye).
- A pass on lamp brightness and bloom, so lights read as bright without glowing blobs.

### 1.7 Space (your earlier request: more to see) ✅
- A starfield with colour and brightness variety, the Milky Way band, a faint nebula backdrop per system; planets with a
  glowing rim of atmosphere, rings that cast shadows; the sun with a corona and a soft lens flare; moons in the sky from
  the ground; dust streaming past the windows when travelling (in already).

### 1.8 Little details for realism ✅
- Outposts: oil stains, tyre tracks, puddles after rain, steam from vents, smoke from stacks, windsocks and flags in the
  wind, blinking aircraft lights on masts, cables and pipes between buildings.
- Sites: wreckage and old equipment near where people were, tracks and footprints in snow and sand, drifts piling
  against walls.
- Effects: sparks from damaged machines, dripping water, flickering broken lights.

### 1.9 Quality settings ✅
- One preset that scales grass, scatter, shadows, weather and effects, so weaker machines still run well.

---

## Phase 2 -- Worlds that feel different (out of the bowl) ✅

- ✅ **A real horizon** (W1): the site sits in open land with a far terrain ring out to a few kilometres. *Done 2026-10-18.*
  The edge of where you can go is the land itself (a ravine, a cliff, water) or a soft limit, never a ring of rock --
  *done 2026-10-19: ridges with cliff faces, ravines on canyon and mountain worlds, the sea at coasts, one pass each.*
- ✅ **Landmarks** (W3) -- *done 2026-10-19, natural ones*: arches, spires, buttes, balanced rocks, giant trees, crystal and
  ice towers scattered over the land by the world (in groups where its land makes them), near and far, never on the site,
  each its own shape, and old masts now and then. (Decided 2026-10-19, your pick: crashed hulks come with the wrecks in
  Phase 11B, so any hulk seen can be explored.)
- ✅ **Landform types** (W2) -- *done 2026-10-25. 2026-10-20 five more: ice sheets (pressure ridges, crevasses, peaks standing out),
  glacial valleys (a U-shaped trough), lava plains (hummocks, blisters, a volcano's cone far off), karst (sinkholes, limestone
  towers round it), highlands (moor and tors on a plateau, the land falling away); 2026-10-25 dune seas, and the last three: mesa country (benches stepping down the land, great stepped mesas and lone buttes round it), pillar fields (badland gullies, stands of rock pillars over the ground and taller ones beyond), crystal fields (crystal clusters thick over low ground, great crystals and ridges further off); each world's landforms at their own size round the site (ranges, mesas, great
  craters, swells)*: mesa country, canyons, crater fields, ice sheets, dune seas, lava plains, pillars and
  sinkholes, glacial valleys, highlands, crystal fields.
- ✅ **Each world's own light, air and sound** (W4) -- *done: each star its own colour and size; thin air a paler, darker sky,
  no air a black sky with its stars, thick air hazed; moons lighting the night; ambience by weather (by world: tried 2026-10-25 and taken out again, to be done better later)*:
  the star's colour, thick air warm and hazy, thin air with a dark sky at noon, moons at night, ambience by biome.
- ✅ **Landing areas that feel like somewhere** (your note): a reason the pad is there, things round it, a way in. *Done; first
  pass done 2026-10-20: red beacons pulsing at the pad's edges, cargo staged beside it (a container or two, a fuel tank),
  a windsock filled by the wind, trails worn from it to the doors and out along the valleys.*
- ✅ **Outposts on the world's own ground**, with the same scatter and weather round them. *First part done 2026-10-20: the
  world's own terrain round every outpost (its landforms, grass, trees and stones, the slab levelled into it, the land
  running on with no cliffs, the ship's way in kept low, a soft limit where it ends); its weather 2026-10-25; and 2026-10-26 Kestrel
  Station on the home world's own ground too (its fence's square levelled, a road out of the gate), and the landing and takeoff
  cinematics filmed at the outpost itself, on its ground, not a copy on a slab.*
- ✅ **A full outpost rework** -- *done 2026-10-20/25: a landing field of one to three pads sized for bigger ships, hangars,
  a town of one to three streets, clusters out along a road in, things out on the land, the world's ground and weather
  round it, footprints; interiors with Phase 3, people with Phase 13* (you, 2026-10-12: "way too small and don't make sense at all"): outposts laid out as
  real places with a reason to exist -- a landing field with taxiways and service bays, a town or works round it (operations,
  fuel, cargo, workshops, quarters, a canteen, power and water), roads that lead somewhere, the land round it used (fields,
  mines, antennas) -- sized by the outpost's importance, many times bigger than now, and walkable. And sized for the ship
  as upgrades make it bigger (you, 2026-10-13): fields, pads and hangars that take the largest hull it can grow to, not
  only the one it starts as. With real buildings people would use (hangars, workshops, warehouses, offices, quarters,
  a canteen, a control tower), the world's own ground under it -- terrain, grass and scatter as at a site -- and its
  weather (rain, snow, dust, storms and lightning, as at sites).
  And (you, 2026-10-19): the world's own terrain under and round it; pretty big; a large pad, sized for the ship as it
  will grow; redesigned so the buildings and everything between them connect (today some do not); fitted to where it is
  -- snowed on, green, sandy, as the world is; air everywhere people are. My additions, for you to say yes or no to: a road
  in from the land round it and the field's lights to bring the ship down, service vehicles at the pad, and the world's
  weather showing on it (snow banked against walls and ploughed off the field, sand drifted against the hangars).
- ✅ **The outposts' details** (moved from 1.8) -- *done 2026-10-25; flags and tyre tracks left for when the outposts are redone with the tutorial's layout*: steam from vents, smoke from stacks, windsocks and flags in the wind,
  blinking lights on masts, oil stains and tyre tracks, cables and pipes between buildings.
- ✅ **Ground of more than one kind** (you, 2026-10-18) -- *done 2026-10-18: a second surface per world in ragged patches,
  sand beaches along the sea, footsteps to match; 2026-10-20 by how the land lies: hollows darker and damp, rises paler and dry, trails worn bare from the pad to the doors and out along the valleys*: the ground
  blended from several surfaces -- soil, gravel, grass, sand, rock -- in patches by how the land lies (wet hollows, dry
  rises, worn paths), not one texture over the whole world.
- ✅ **Every world its own** (you, 2026-10-19: "all planets need to be unique ... lava ... toxic planets") -- *done 2026-10-26 (mist in the hollows the last); first part
  2026-10-19*: lava pools on volcanic worlds (crusted, glowing, lighting their banks, burning), acid on toxic ones (wading
  burns), frozen lakes and seas on icy ones (walked on), steam and gas vents, mist in jungle
  hollows, frozen waterfalls down cliffs, spindrift in the wind, lightning glass on storm worlds.
- ✅ **Signs of the organism beyond the creatures** (you, 2026-10-19; faint early and plainer later, kinds my pick; then, the same day: wherever the creatures are, so at every mission site, plainer the harder the place) --
  *first pass done*: root-like branching rock formations, one shared rhythm (a faint
  glow, lamps dipping) the same on every world. Their colours, how far out they are plainest and the rhythm's
  timing are data (universe.json `signs`) for you to set when the story is written. Old human finds wait for the records.
  (Decided 2026-10-19, your pick: crystal does not glow; a glow in the dark stays the organisms' sign.)
- ✅ **Trees and grass over all the land** (you, 2026-10-18: "just around the facility") -- *done 2026-10-18*: woods and
  clearings round the site and out to the horizon, grass over all the ground you can walk on, thinner in the woods.
- **What each world throws at you, and the suit** (you, 2026-10-20: my pick; oxygen no hassle, no going back to restock) --
  *made 2026-10-25, taken out again 2026-10-26 (you): to be remade with the suits, Phase 9. What it was*: the suit recycles its air and seals its own tears; a tear only leaks where the air cannot be breathed,
  and only torn again and again does it run out (shelter puts it right). Toxic air poisons through a tear; frozen worlds and
  blizzards bring cold, scorching worlds and lava heat; airless, storm-beaten and crystal worlds radiation in spells. Bars by
  the health bar only while something is wrong.
- **Sounds of each world** -- *tried 2026-10-25 and taken out again (you: better without them); to be done better in Phase 14*: recorded beds by world and time of day (woods, jungle, night insects,
  ice, bubbling mud), hushed in storms. More to come (calls, wind through things, distant rumbles).
- ✅ **Water you can see** (moved up from Phase 12, 2026-10-14, because so much else has to know about it) -- *done
  2026-10-18; streams 2026-10-26 (frozen over on frozen worlds); recorded water sounds still to come*: a water surface
  (reflections, darker with depth, gentle waves, foam at the shore, rain rings in a storm); a sea level at oceanic, island
  and coast sites, and lakes and streams elsewhere, with buildings and pads kept on dry ground; wading in the shallows
  (slower, splashing steps and sound); swimming (in since); streams and rivers (2026-10-26).

---

## Phase 3 -- Facilities: bigger, fuller, all different

(Moved before the missions, 2026-10-26: every new kind of mission is built on what a site has in it -- its terminals,
breakers, doors, rooms and things worth taking -- and this rework changes exactly those. Built here so each site lays out
its systems for missions to use: the objective graph, Phase 4, asks a site for "a terminal" or "a breaker", not where.)

Your notes: they all look the same outside, feel small, are just room-hallway-stairs, need lots more in them, vents
should look like vents, and the lamp path is not loved. From the worlds plan F1-F4:

- **Site systems, laid out for missions:** each site says what it has -- its power (circuits, breakers, the field
  generator), its doors and locks, its terminals and what is on them, what is worth taking -- for the mission kinds
  (Phase 4) to use.
- **Every outpost building enterable (you, 2026-10-25):** built with this rework -- the outposts' blocks, sheds, hangars and
  habitats given interiors from the same generator (built as you near them, so arriving stays quick). Sealed shells until then.
  (The outposts as a whole are to be redone to the tutorial's layout with the story, Phase 17: kept to what carries over.)
- **Facility types**, each with its own recipe: research lab, mining operation, comms relay, habitat, refinery, cargo
  depot, observatory, survey camp. Each has its own outside shape, rooms, props and lighting.
- **Rooms with a purpose and sensible neighbours:** a clean room behind an airlock, a control room overlooking a hall,
  quarters near a mess.
- **Space that feels big:** double-height halls with catwalks and a mezzanine, warehouse floors with racking, atriums,
  long sightlines and windows to the outside, ramps and spiral stairs, lifts and ladders, several buildings joined by
  covered walkways and tunnels, service tunnels and maintenance shafts.
- **Lots in them:** dressing by purpose (benches, sinks, fume hoods, turbines, valves, bunks, lockers, kitchens, server
  racks, specimen stores), cables and pipes along ceilings, functional signage and labels.
- **Vents that look like vents:** grilles, frames, ducting running to them.
- **Condition you can read:** power out (emergency lighting), fire, stripped, left in a hurry, frozen, overgrown,
  occupied (nest growth).
- **Every facility its own from outside, and good to look at (you, 2026-10-26):** no two alike -- each type's own
  silhouette (a lab's clean blocks and glazing, a mine's headframe and sheds, a relay's masts, a refinery's tanks and
  pipework, a habitat's rounded modules), roofs, facades, windows, doors, colour and materials varying by type, owner and
  condition, so a site reads as what it is from the shuttle.
  *Begun 2026-10-26 (and, you: not just squares -- different shapes, realistic): each site is one of eight types by what kind
  of place it is; each building has a shape -- an L, T, U, H, cross, a ring round a courtyard, stepping back as it rises, or a
  tower over a lower hall, some wings lower than the rest -- with the rooms planned inside it and the walls, roofs and
  parapets following it; and an outside by its type: cladding colour and finish, windows in a steady rhythm (strips, punched
  or tall), bands, ribs, a stripe in its accent colour, corner piers, door frames and canopies, and on its roofs plant,
  vents, stacks, panels, masts, dishes and an observatory's dome. Since then: the structures round them by type (FIX 178), windows
  that are real from inside, and condition on the outside.*
- **Joined underground, now and then (you, 2026-10-26: sometimes, not often):** some sites' buildings linked by a tunnel
  under the ground between their lower levels, as well as (or instead of) going outside. *Done 2026-10-26: on about one
  site in seven or eight, the main building and a neighbour each with a floor under the ground and a doorway there, a lit
  passage between them.*
- **Outsides that sit in the land:** dug into hillsides, on stilts, fences and gates, vehicle bays, solar arrays,
  antennas, cargo; snow-buried or half collapsed by condition.
- **The way in** (replacing the lamp row): one of a lit entrance, light spilling from a door, a worn path, signage, or
  a beacon -- chosen per site.
- **Owners** change materials, colours, signage and upkeep, as outposts already do.
- **Mirrors in what is generated** (you, 2026-10-13): the mirrors that exist now (the test map's, polished, brushed and
  matte) placed by the generator where they belong -- washrooms, changing rooms, quarters, labs, polished panels and steel
  -- in facilities, outposts, stations and wrecks; cracked, fogged or dirty by condition.

**Underground (you, 2026-10-20), built with this rework -- basements already in.** The ground is a height field, which
cannot have anything under it, so underground places are built as their own pieces, set into it:
- **Underground facilities (you: like the normal ones; owners and kinds as the outposts' are):** levels below a site's
  buildings (the generator already stacks floors), reached by stairs, a lift or a ladder shaft; or whole facilities that
  are mostly underground with only an entrance block showing -- a bunker, a mine with its headframe and shafts and
  tunnels, a vault.
- **Caves (you, 2026-10-20: where a facility or something needed to be down there):** reached from workings -- a mine,
  a tunnel, a facility's lowest level breaking into a cave; a network of passages and chambers made as their own mesh
  (carved from a 3D field, smoothed into rock), entered where it meets a hillside or a crater wall or a sinkhole -- the
  ground cut away round the mouth so the two join. Narrow squeezes to crawl, drops to climb, pools, an underground river;
  lit only by what you bring, glowing growth or crystals in some; their own echo. Lava tubes on volcanic worlds, ice caves
  on frozen ones.
- **Flooded caves (you):** a cave or working flooded, to be swum through to reach something a job needs -- the swimming,
  underwater light and murk that are in already. (Underwater facilities, out in the sea, come with Phase 3B.)
- **What it needs underneath:** the minimap, the creatures' navigation, sound and lighting all handle levels already
  (the facilities have them); the new parts are the cave mesh and how its mouth meets the ground.
- Order: underground facility levels first (reusing the buildings), then mines, then caves, then flooded ones.

*Progress 2026-11-02:*
- *Buildings planned as buildings: corridors first, rooms filling out to the outer walls (every window real), service spaces for
  the ducts, bigger rooms under the ground; halls two storeys high now and then.*
- *Doors of their kinds (room, security, heavy, way out); airlocks at every way out where there is no air -- interlocked,
  cycling with lights, hiss and mist.*
- *Light fittings with housings; frames lining their openings; stains as decals.*
- *Structures round the buildings by type: headframes and spoil, tank farms in bunds with pipe racks and flare stacks, gantry
  cranes, dishes, fenced solar arrays, weather stations.*
- *Floods: only in basements, at any level, through the passages between them, with sounds, ripples and floating things;
  stale, silted water with a film on it; plunging into it and floating back up.*
- *Every room big enough for what it is for and furnished; the rooms over what a building must have varied (FIX 182). The
  structures looked over close to: nothing floating or fighting for its face, buildings of every kind tested for it.*
- *No owners at the places on the planets (you, 2026-11-02): they are where CIRRA sends you -- missions and tasks, your job. (Outposts keep theirs.)*
- *Catwalks along the tall halls, with a landing and a ladder up through it (FIX 189).*
- *A clean room behind an airlock in research buildings and observatories (FIX 190).*
- *Vehicle bays with roller shutters where a place is worked; vehicle airlocks where there is no air (FIX 191).*
- *The site systems laid out for missions (SiteSystems, FIX 193).*
- *Bunkers: mostly under the ground, an entrance block over them (FIX 194).*
- *Mines: a mining bunker's lowest floor its workings, rock, timbered, railed (FIX 195).*
- *Caves: broken into from a mine's workings, an adit and then winding passages and chambers in the rock (FIX 196).*
- *Flooded caves: their low ground under water, sumps to swim, the way back dry (FIX 197).*
- *Stilts on frozen, jungle and ocean worlds; bunkers under the land, only their entrance blocks showing (FIX 198-199).*
- *Set into hillsides on hilly worlds: the land rising behind, earth banked against the back wall and partway along the sides, no window or way out under it (FIX 204).*
- *Snowed under on frozen worlds: a building left to the cold drifted up its walls to its windows and over, deepest in the lee, walked up, a way kept down to each door; snow on every roof (FIX 205).*
- *Half fallen in: now and then a building left long ago or burnt has a corner come down -- the stumps of its walls broken off at heights, its floor cracked, the ends of its floors jutting from the wall left standing, slabs and rubble -- and the rest planned whole inside, walled off where it broke (FIX 206).*
- *Outposts' blocks and operations block to go into: planned inside as a site's buildings are, fitted to the outpost's own outside, a real door under each canopy; stood in for until built, one after another once the outpost is there, the same order on every machine (FIX 208).*
- *Phase 3 done (2026-11-03). Held back (you, 2026-11-03): the rest of the outposts -- the insides of their sheds, hangars and habitats -- until upgrades and the tutorial are added.*
- *Caves big -- long ways, branches, caverns -- with caches, a survey station for the data mission now and then, and listed for missions (FIX 200-201).*

---

## Phase 3B -- Water (moved up from 12, you 2026-10-27: while the worlds and the facilities are being done)

*Begun 2026-10-27: flooded buildings -- a storey under the ground standing in water nearly to its ceiling, or a ground floor
under a hand's breadth or two, waded and swum in (`site_flood`).*

(The water surface, sea levels at sites and wading are in Phase 2.)

*2026-11-03: caustics on the shallow floor (FIX 216).*

*Phase 3B done (2026-11-09): flooded interiors and swimming, the open sea's waves, foam and spray (FIX 241, 261-264, 291), water worlds
(the platform on legs, sea-floor facilities with moon pools or lockouts: FIX 244-246, 255-260), under the surface (light, murk, the
torch, caustics, soft shadows, kelp, schools of fish: FIX 228-237, 253-254, 293-294) and the deep ocean past the shelf's edge (FIX
292). The huge organisms wait for the creatures and their AI (Phase 7), as you had them.*

1. Flooded interiors and swimming; 2. deeper open water; 3. underwater outside places; 4. the deep ocean; 5. huge aquatic
organisms. And (you, 2026-10-18) water worlds: planets that are nearly all ocean, reached by platforms and islands, with
underwater structures and life.

Already in (Phase 2): the water surface (sky, sun, waves with the wind, rain rings, whitecaps in a gale, lightning, the
torch, clear shallows, foam washing at the shore), the sea at coasts and round islands, lakes in low ground, wading
(slower, splashing, a lapping shore), swimming, frozen lakes and seas on icy worlds (walked on), streams and rivers from the far
land to the sea (2026-10-26). (Recorded water sounds: Phase 14.)

**Plan for water worlds and better water (you, 2026-10-20):**
- **Waves that can get really big, by the weather.** The surface moved on the GPU as a sum of travelling waves (Gerstner:
  the crests sharpen and the water moves round in circles, not only up and down), their height, length and direction
  from the world's wind and weather -- glassy in a calm, a chop in a breeze, swells of several metres in a storm, and on a
  water world's open ocean, storm seas of ten metres and more. The same waves worked out on the CPU for whatever floats or
  swims (a swimmer lifted and dropped by them, the shore's wash timed to them), the same for everybody from the campaign
  clock. Spray and blown foam off the crests in a gale.
- **More real water:** the colour by depth and what is in it (blue open ocean, green coastal, brown silty), light
  through the crests, foam that streaks and fades along the waves, caustics on the shallow floor, a proper sky
  reflection with the sun's glitter path.
- **Water worlds:** nearly all ocean -- a site there is a platform or a rig on legs, a floating station, or a chain of
  small islands and reefs; walkways between, the sea all round and below; ladders down to the water and moon pools in
  the floors; underwater structures and wrecks below; a shuttle landing on a pad.
- **Under the surface:** the ocean floor going down to the deep, kelp-like growth and life (Phase 7's creatures), light
  dying away with depth to dark, the torch the only light down there.
- Order: waves and the water's look first (every coast and lake gains), then the platform site, then underwater places.

---

## Phase 4 -- Why go there: the mission foundation

From the proposal's step 2 and the worlds plan's M1-M3. *Order (2026-10-26): the objective graph first (done); the mission
kinds on the sites Phase 3 makes; the map scan, contracts and the log, the brief and the debrief alongside -- none of those
wait on the sites.*

- **An objective graph:** *done 2026-10-26: what a mission is for, as data -- templates of steps (Assets/Data/missions.json:
  restore power, download, carry to the shuttle), each with what it waits on, its text and when the crew learns of it --
  laid over a site's mission and worked out from its state on every machine; the objective shows what is open. The download
  mission is the first template.*
- **Mission kinds (you, 2026-10-26: my pick), on Phase 3's sites:** *begun 2026-11-09: the survey (FIX 295) -- a survey site's
  mission, readings at markers set out across the site and back to the shuttle with them; a station's restore (FIX 301) -- breaker, then life support restarted at its console; a signal's transmitter found and shut down (FIX 302). Each kind's wording is data (missions.json). Finished 2026-11-12 (FIX 390): the other way round for the two that have one -- about half of facilities have their plant to get running at a control console (its power back first where it is out) rather than their data to recover, and about half of signals have gone silent, their transmitter to be brought back on the air by hand (lid, power, sender) rather than shut down; which, from the site's own seed, so a contract and the orbit scan say so beforehand.* Facilities -- recover data, or get a system running;
  stations on the ground -- restore power and life support; surveys -- readings at marked points across the site; signals --
  find what is transmitting and shut it down or bring it back. (Wrecks wait for their rework, Phase 11B.)
- **On the map:** *done 2026-11-09 (FIX 307): an orbit scan shows each landing region with a category icon (structure, wreck,
  signal, survey; anomaly kept for the story phase, your choice) and a one-line read ("Facility, cargo depot. Data held on
  site."), as data; better sensors add the threat. Places with nothing say so.* (Once suits have ratings, Phase 9, the rating
  needed.)
- **Contracts:** *done 2026-11-09 (FIX 308): your direction -- picked at a terminal on the ship (the ops room's wall), worked
  up close with the pointer, its screen seen by everybody from across the room; with the ship's log (its leads, its entries)
  and the debrief on it too. A new one chimes and the intercom says so. Marked on the map with what is wanted and the reward;
  taking one on plots the course; paid on return with its mission done (contracts.json).* At outposts: with the outpost redo.
  **Leads** *(FIX 310)*: found on sites, marked on the map with the note that led there, kept on the terminal.
- **On the site:** *done 2026-11-09 (FIX 311): a landing brief on the arrival card (the contract and what it pays, or the first
  thing to do, and whether there is a map; the arrival intercom line its voice); the tracker points only at what the crew
  knows (no map: the terminal once found); objectives appear as they are learnt (the objective graph). (A ping was made and
  taken out again for realism, FIX 313; the arrival card became the shuttle's screen, FIX 315.)*
- **The debrief:** *done 2026-11-09 (FIX 310): the place, the result, what was paid, who came back and who was left behind,
  and the leads found -- on the terminal, and in the log.* (What it is worth beyond credits: Phase 8.)
- **The early game made linear** *done 2026-11-09 (FIX 309), your direction: like the tutorial area, always the same and
  easier: set contracts in the home system, one after the other -- a survey on Kestrel's world, data from the inner world, a
  signal further out -- then the open contracts. The salvage and first-upgrade steps join it when those systems exist.*

**Phase 4 done (2026-11-09), version 0.5.0.**

After it (2026-11-10, your list): **resources** -- deposits on every site by its kind of world, samples carried back to the
ship's hold, sold at an outpost from the terminal's CARGO page (FIX 343; what upgrades are built from in Phase 8);
**difficulty** on the map and the terminal (FIX 338); the **flight down and back up seen from the seats** (no cutscenes,
no fades: the dive, the burning air round the shuttle, out over the site; FIX 325-327); the **ship coming down onto an outpost
seen from aboard** (FIX 328, 335); a site cloud deck and the planets' clouds lit in 3D (FIX 321, 340); landing places on
the land the globe shows (FIX 333); the game started solo and opened to others from the pause menu (FIX 336).

---

## Phase 5 -- Things to work out on site ✅

(Moved up, 2026-10-26: these are the kinds of step the new missions are made of.)

- **Codes** found on clue objects (functional text, generated -- your answer allows it), **power routing**, **repair**,
  **diagnosis**, as objective steps; complications and optional goals.
- Clues readable at a distance; colour-blind safe markers.
- **Finished 2026-11-12 (FIX 408-412, 425-426).** Codes (a secured terminal's keypad, its code on a note in another room),
  repair and diagnosis (a terminal's blown fuse, a multitool and a circuit tester), power routing (a cut feed switched to the
  standby at a feeder cabinet outside), clues readable from a couple of metres, colour-blind safe lamps. Complications: power
  out, a faulted breaker, a secured terminal, a blown fuse, a cut feed (the weather's warning taken out
  again, FIX 428). Optional goals: a records drive on a bench in another building, paid for when it comes back
  aboard, never needed to finish.
- **Begun (FIX 303-306, 2026-11-09): devices worked by hand, up close.** Your direction: mission devices are worked by
  hand, not "press and wait" -- pressing one brings the camera up to it and its parts are clicked with the mouse, with no
  prompt on each switch (the tutorial will teach them). Done: the breaker board (door, main switch, six breakers, now and
  then a faulted one to find and leave off), a station's life-support console (three systems started in turn, each at
  pressure, or it all trips) and a signal's transmitter (lid, transmit off, then power). Power routing, repair, codes
  and diagnosis are to be built the same way.

---

## Phase 6 -- Missions made longer and hands-on (proposed 2026-11-13; wrecks moved to Phase 11B)

(You, 2026-11-13: the missions should be longer and not just standing next to something -- more immersive, like planting the
markers. Wrecks: moved after Phase 11, 2026-11-01, as Phase 11B.)

**What a mission is today:** a few stops, each a device worked by hand (breaker, console, transmitter, keypad, fuse box,
feeder cabinet) or a place stood at (a survey's markers: stand by one and wait). Ten to fifteen minutes on a good run.

**The proposal: every kind has a beginning, a middle and an end you do with your hands, spread over the site.**

1. **Surveys -- the crew sets the survey up.** The markers come in a crate in the shuttle's hold: each is carried out to its
   place on the map, planted (pushed into the ground, its legs kicked out, levelled with its bubble, switched on), then read
   once all are up (they triangulate: a reading needs three working). Some places are awkward -- on a ridge, across a stream,
   inside a building's yard -- and a marker knocked over (or by something else) stops reading until set up again. At the end
   they can be left (cheaper) or packed back up and carried home (pays more).
   ✅ Done 2026-11-23 (FIX 686): the crate on the cabin's bench, planting at a point's flag, legs, clamps and the bubble up close,
   the switch, three working for readings, knocked over by creatures and giants, packed up for 30 credits a marker.
2. **Data -- find it, then get it out.** Not only "stand at the terminal": the drive is pulled from a rack you open, a damaged
   one needs its board swapped from another machine, a big archive needs a portable unit carried in from the shuttle and
   cabled to the rack while it copies (anything that hears it may come).
   ✅ Done 2026-11-23 (FIX 690): server racks' drive bays -- pulled, damaged (a board from another rack's hatch with a
   multitool), or an archive copied onto the copy unit from the shuttle's bench (loud, 90 s).
3. **Getting something running -- a chain, not a switch.** Fuel to bring from the store, a pump primed by hand, a valve line-up
   to set, then the start. Each step is somewhere else in the building.
   ✅ Done 2026-11-23 (FIX 691): filler + fuel can, hand pump (8 strokes), four valves to a plate; any order; a valve turned
   while it starts trips it.
4. **Signals -- track it down.** A hand-held direction finder (the scanner idea, Phase 8, brought forward): the signal is found
   by walking it down -- louder, steadier the nearer -- to a transmitter that may be in a cave, up a mast, or moved.
   ✅ Done 2026-11-23 (FIX 692): the Direction Finder on the shuttle's bench; the tracker only once it is found.
5. **New kinds:** a beacon set up on high ground (carried up in parts, assembled, aimed); samples taken at three deposits and
   kept cold; a lost crew's last camp found and its log recovered (functional text only -- no lore, your rule).
   ✅ Beacon and samples done 2026-11-23 (FIX 709-710). The lost crew's camp waits on the story (you, 2026-11-23: found by
   following someone or something and working out where to go, never pointed to).

**Things that make it last, not just longer:** carrying things (both hands for big ones -- no gun up), the shuttle as base
(crates, a trolley), work that makes noise, steps that can be done in either order, and a short debrief of what was done.

**Your call:** which of these to build first; whether missions should get longer by having more steps or by having bigger
steps; and whether to do this before or after the creatures (Phase 7) -- my suggestion is creatures first (a mission is only
tense with something out there), then this.

---

## Phase 7 -- Creatures, wildlife and the AI (rework plan, 2026-11-13) ✅

Your direction (2026-11-13): rework them fully to look at -- not all grey; any size, from very small to as big as a war-of-the-
worlds tripod, and in the water like Subnautica's leviathans (our own designs, not theirs); their animations remade; how they
behave and think made to feel real and alive, without the dumb decisions; animals as well; sometimes they were there before
us; the signs reworked; and usually no animals at all, so it feels empty. The nest: taken out for now. Earlier answers
(2026-10-06 and 10-12): native wildlife on some worlds, a subtle shared signature, limited information sharing, organisms of
different kinds can fight each other.

**Keep (it works and is worth building on):**
- The mind's core: every option scored on named considerations, with every decision and its reasons logged (CreatureBrain).
- Its senses: sight with cover and light, hearing, smell; doors, crawlspaces and ceilings as ways to move.
- Its best habits: stalking from cover, ambushes at doors, flanking towards shots, playing dead, searching, the voice lure
  (VoiceMemory), and learning what works against this crew (TacticLearner).
- The physics side: ragdolls, hitboxes, being hurt in parts.
- The anatomy idea: bodies built from parts (spine, legs, neck, head, jaw, tail), from a seed, the same on every machine.

**Take out:** the nest (the heart on the wall, the growth, wrapping players) and the arrival timer that makes a creature turn
up a while after landing.

**Rework:**
1. **Where they come from.** Placed by the place, at the start, not arriving: most sites have none; some have a creature
   that lives there (a lair it comes back to, trails worn to water or to where it feeds, old kills); a few have something just
   passing through. Native animals on some worlds, few of them -- emptiness is the default. A site's map read hints at it.
2. **Bodies of every size.** Size classes, each its own way of moving and its own rules:
   - *Small* (cat to dog): many legs or few, fast, in vents and under floors, in numbers sometimes.
   - *Human-sized* (today's): the main hunters indoors.
   - *Large* (horse to elephant): outdoors and in big halls only; push through doors and thin walls.
   - *Colossal* (tens of metres -- tripod-tall): outdoors only, slow, seen from far off, felt in the ground and heard;
     cannot reach you indoors, but can tear a roof off or block the way back. A different kind of fear: keep out of sight.
   - *In water* (leviathan-scale): under the sea at water sites and round the floating pad and the moon pool -- seen as a
     shape below, heard far off; a reason to fear the dive.
   New body plans for these (tripod-like tall walkers, long-bodied swimmers, low many-legged runners) on the same parts system.
3. **How they look.** A proper skin: a material per creature from its world -- colour, pattern, wet or dry, plates, hide,
   translucent parts, glows -- instead of grey; detail up close (folds, scars), simple from far. Our own designs, nothing
   copied from another game.
4. **How they move.** Animation remade: procedural walking with real foot placement on slopes and stairs, weight shift,
   breathing, head tracking, secondary motion (tails, jaws, loose skin), and distinct gaits per size (a colossus's slow
   heavy stride, a swimmer's undulation). Turning, starting and stopping that look like weight, not sliding.
5. **How they think -- alive, not dumb.** Needs that drive them (hunger, rest, safety, territory, curiosity), so between
   hunts they do things: patrol, feed, rest in their lair, drink, mark. Fixes for the dumb decisions: commitment (no
   flip-flopping), sensible paths (no walking into the open in a lit corridor when it is hiding), memory of where it was
   hurt, retreating to recover, never stuck on geometry. Logged as now, so "why did it do that" can be answered.
6. **Wildlife.** Harmless or skittish animals on some worlds -- fliers, grazers, scuttlers, fish -- that react to the crew and
   to the organism (they go quiet, they run): the place's mood and its warning system.
7. **The signs, reworked.** What it leaves: tracks in mud and snow, drag marks, feeding remains, scratched doors, shed skin,
   its smell (a scanner reading later), the rock formations kept but rarer and stranger. Signs that say how long ago and how
   big -- "something was here last night" versus "something lives here".
8. **Kinds fighting each other** (your earlier answer): a big one hunting a small one, rivals over ground.

**Order (my suggestion):** remove the nest and the arrival timer; placement by the place; the needs-driven mind and the
decision fixes (tested on today's bodies); bodies by size and the new skin; the animation; wildlife; signs; colossal and
water last (they need the most new work).

**Your call:** see the questions with this plan (2026-11-13).

---

## Phase 8 -- The loop: armoury, credits, upgrades

- A physical **armoury** stocked from what the campaign owns; a small free kit always there; better gear scarce.
- **Credits and components** from salvage, the contracts of Phase 4 and the samples sold from the hold (FIX 343: the hold is
  ready to be built from); **upgrades** at outposts (drive, sensors, hold,
  ship size, modules); some tiers need a found component, so exploring moves the ship on.
- **A wipe** (your answer): lose field gear and salvage, plus a capped 10-20% credit fee; permanent progression stays.
- **Research:** samples and data into knowledge (better scans, leads).
- **The jump cutscene made again**, with the drive upgrades (you, 2026-10-13): it turns while it plays and the player is
  sometimes seen flying for a moment; redone as one steady shot of the ship going, nobody seen out of place.

**Where it stands (2026-11-24):**
- ✅ **The armoury** holds kit in numbers; the locker draws from it and takes back what is handed in; weapons loaded from its rounds
  (FIX 712).
- ✅ **Stores at outposts** (the terminal's STORES page): each outpost its own goods and prices (FIX 712). (An outpost's own counter
  waits with the outpost redo.)
- ✅ **Refit at outposts** (REFIT): Drive, Sensors, Webbing, Shuttle, a tier at a time, for credits, samples from the hold and parts
  found on sites (FIX 712).
- ✅ **A wipe's fee** (15%, at most 2000) on top of the kit lost (FIX 712).
- ✅ **The briefing's kit list**, the locker picking and marking it (FIX 726).
- ✅ **Both hands for big things** (copy unit, fuel can, beacon parts: no gun while carrying one), the belt longer with the Webbing
  upgrade (FIX 727). (A back slot for a long gun was left out: the belt and the hands did what was wanted.)
- ✅ **The Shuttle upgrade**: a shorter launch countdown (FIX 728).
- Waiting on you: **research** (what samples and data would be studied into), and **the jump cutscene** -- in the campaign the ship
  now flies between worlds and stars seen from its own windows, and the old jump cutscene only plays on the old way of deploying;
  say where you still see it turning, and it will be made again there.

**Added 2026-11-23 (your notes): the inventory and kit reworked, and restocking at outposts.**
Today: six slots, items picked up in the world; tools (multitool, circuit tester) only on the shuttle's shelf; the loadout locker
gives a kit; the copy unit, markers, fuel can are mission kit lying about. It is hard to know what you need, and you can go down
without it. Proposal (best for play, for you to confirm):
- **The armoury is the one place kit comes from.** Tools (multitool, circuit tester, direction finder), consumables (medkits,
  batteries, flares, ammunition) and mission kit are all racked there, each in a numbered amount the ship owns. The shuttle's shelf
  stays as a fallback copy of the tools only (so a crew is never stuck), but a crew that kits up first saves the walk.
- **The briefing says what to take.** Its last slide lists the kit the mission wants ("bring: multitool, circuit tester — the terminal
  may need repair") from the mission plan itself, and the armoury rack lights those items.
- **Slots by size, not one each:** belt (small tools, cells, flares), hands (one big thing, two-handed: copy unit, fuel can, marker —
  no gun up while carrying), back (rifle or a big case). The HUD shows what is in hand and what the hands would be needed for.
- **Stock runs down:** medkits, batteries, flares, ammunition, markers lost, boards used are taken out of the ship's stock when
  drawn and not brought back. **Outposts restock them** (bought from the ship's terminal or the outpost's counter, per outpost:
  different outposts carry different things, some cheaper). Running low is a reason to plan a stop.
- **Losing kit:** a wipe loses what was carried down (your rule); kit left on a site can be gone back for while the site is kept.

---

## Phase 9 -- Suits and the crew's look

- A real suit model instead of the box people; the crew's own markings first, a CIRRA contractor patch second (your
  answer); customization; shared suit tiers with hazard ratings; modules you can see on the suit; a first-person body.
- **What each world throws at you, and the suit (moved here 2026-10-26: made in Phase 2, taken out again to be remade --
  you):** air, cold, heat, radiation and how a suit stands up to them, remade with the suit tiers and their hazard
  ratings. (What it was: air that recycles and tears that seal, cold and heat over minutes, radiation in spells, bars by the
  health bar while something is wrong.)
- **Still to do (you, 2026-12-07: "don't we still need suit upgrades you can see, a visor, customization?"):** the suit body, markings and the helmet lamp are in; left are --
  1. **The suit locker** beside the loadout locker (and at a new campaign): the suit turning in front of you, parts on one
     side (helmet shell, torso cut, pack, gloves, boots) and colours and pattern on the other, the visor's tint (clear,
     smoke, gold, amber).
  2. **The visor in first person:** a faint tint and the rim of the visor at the screen's edge, with a setting to turn it off.
  3. **Suit upgrades you can see,** fitted at the outposts: lamp cell and lamp head (the lamp's tiers are already in the
     model), plating, insulation, seals -- each showing on the suit and giving its benefit.
  4. **The unsuited body** (work clothes) for the start, before the suit is put on.
  *State (2026-12-14):* all of these are in (FIX 969-971, 1000). Without the suit: white work clothes, bare-headed, no visor.
  5. **What each world throws at you** against the suit (above), with the suit's ratings.

---

## Phase 10 -- The ship and the shuttle reworked (you, 2026-12-07: ship first, then the shuttle)

**Your answers (2026-12-07):** the ship before the shuttle, so the shuttle fits inside it; there will be several kinds of ship
and this one is the worst -- the starter, not meant to be nice; everything must make sense and be realistic (the shuttle
leaving must never open the ship to space); the shuttle's flights stay automatic; the rest left to me.

**My picks:**
- **The starter ship:** a cramped, second-hand contractor hauler -- one deck, about the length it is now, worn paint, patched
  plates, exposed pipes and cable trays, CIRRA stencils. Every later ship is a step up from it, so it is built so more ship
  models can be added: its rooms, doors, seats, screens and anchors read from the model, not written into the code.
- ✅ **Outside (built 2026-12-07, FIX 926):** a new modelled hull (Blender, as the suit is), the drive and sensor upgrades still showing on it, landing legs
  and the boarding stair as now. The filmed ship flights kept, re-checked against the new hull.
- ✅ **Inside (built 2026-12-07, FIX 926):** every room modelled and lived in -- cockpit, ops room, bunks, gear room, galley, engine room
  (and a utility closet with the air tanks).
- **How a ship is made (you, 2026-12-07):** the engine lays out the rooms (walls, floors, doors, collision); Blender makes the
  models (the hull outside, the furniture and fittings), with markers (empties) in them saying where the screens, seats,
  lamps, spawn points and lockers go. The scripts that build them are in Assets/Models/Source/Ships.
- **Every ship its own (you, 2026-12-07):** each kind of ship must look and feel different -- its own shape, layout, materials
  and character, never the starter repainted.
- ✅ **The bay is a sealed compartment (your note; built 2026-12-07, FIX 922 -- pumped down while everybody sits in the shuttle, no cutscene for it, as you said):** behind an interlocked pressure door from the crew section. To launch: everybody
  in the shuttle, the pressure door shuts and locks, the bay is pumped down -- its air pumped back into tanks, not let out,
  warning lights and the hiss of it, a gauge falling -- and only then do the floor doors open and the shuttle drops out.
  Coming back: in through the floor doors, they shut, the bay fills with air again, and only then does the pressure door
  unlock. The bay sized for the reworked shuttle.
- ✅ ~~**The boarding airlock interlocked**~~ (you, 2026-11-09; built 2026-12-07, FIX 925) -- **replaced by one hatch (you, 2026-12-07:
  "remake the entrance to just be 1 door so no airlock"; FIX 934):** a single sliding hatch in the ops room's port side, worked
  from a control either side of it, never shutting on anybody in it.
- ✅ **The ship and the shuttle cleaned up (your notes and screenshots, 2026-12-07; FIX 934, 935):** nothing floating or
  clipping, no papers or boards, walled engine bells, one front light each, the cockpit open into the nose, one locker,
  doors with frames and a slot to slide into; the shuttle's crates and locker gone, a bigger windscreen, a faceted nose, the
  ship's make of thruster, the CIRRA mark painted flat, solid all round.
- ✅ **Then the shuttle (built 2026-12-07, FIX 930 -- the model, the inside and the hand-worked ramp; its screen's details reworked too, FIX 932):** a new model and a real inside -- cockpit ahead, cabin and hold behind, a bit bigger than now, still four
  seats -- its screen's details reworked. (Its small airlock at the back was taken out again, FIX 935: the ramp is its one
  door, you 2026-12-07.)
  - ✅ *Its back door worked by hand (you, 2026-12-07; FIX 930, 935):* the ramp at the back is opened and shut by the crew, not by itself -- a
    control by it inside, and outside the ramp itself (no button on the hull) -- and the shuttle will not take off from a site, nor leave the ship, until it is shut.
- ✅ **The later ships, each its own shape (FIX 941-948)** -- built as set ships first: the Lantern (freighter), the
  Galloway Star (hauler), the Long Watch (twin hull), the Atlas Benedict (carrier), each with its own way in. **Now frames**
  (you, 2026-12-08, option C -- "How the game progresses" at the top): the starter has no slots; the Lantern 3, the Galloway 4, the
  Long Watch 6, the Atlas 8. **Reworked as compact spaceships (you, 2026-12-08: too big, useless space, not all ramps; FIX 953-959):**
  the Lantern (two decks forward, a folding stair under her nose, nacelles, ~46 m), the Galloway Star (one deck, a wedge and a tall
  block, a self-levelling boarding ladder out of her side, ~44 m), the Long Watch (three hulls on one deck, a gangway out of the port hull's bow), the Atlas Benedict (two decks, a wide side ramp into the fore hall, the bridge up a stair, eight module rooms round the bay, stepped tiers over it); each
  has a room per module slot (slot_1..n) and a bunk room. Ramps and stairs are solid shut, as they move and down. **Finished 2026-12-13 (FIX 960-968):** their hulls reshaped and plated, the rooms lived in, every module's room fitted out with its part on the hull outside, each ship's way in its own machinery (WayIn), every seat sat in; and a checker for anything floating, flickering, standing in a room or showing the inside from outside (Assets/Models/Source/Ships/check.py). The refit-tier parts on the later hulls
  (dishes, fins, rings) are gone: on a frame, what is on her outside comes from her modules; only the starter still shows her
  refits. Outposts' pads take the largest ship (ShipSpec::kLargestShip).
- **Big ships, never inconvenient (you, 2026-12-07):** later ships get very big, but never tiresome to live in -- short routes
  between the rooms used most (cockpit, gear room, bay), lifts and ladders where there are decks, the contract terminal and
  the gear locker near the boarding hatch, nothing that needs a long walk every trip.
- **Ship names:** each kind of ship gets a fitting in-world name -- I propose a list for you to approve before any is used.
- **Shops at the outposts (you, 2026-12-07):** the ship yard, the gear and item shops and the rest in different districts of
  each outpost, laid out by the outpost's procedural generation so no two are alike, but never inconvenient -- each a short,
  clearly signed walk from the landing pads.
- ✅ **Landing pads sized for the largest ship (you, 2026-12-07; done 2026-12-07, FIX 933 -- the biggest ship 40 by 96 m, ShipSpec::kLargestShip; Kestrel widened about its bay, its pad 58 m across and run out across the apron):** every outpost pad (and any site pad a ship lands on) made
  big enough for the biggest ship in the game, not just the starter.
- ✅ **The screens, planned (you, 2026-12-07: where each goes, nothing cut off, look like screens; done 2026-12-07 -- housings FIX 914, no blank screens and only real readings FIX 915/920, margins and nothing cut off FIX 916/917, the shuttle's FIX 932):**
  - *Where each goes on the starter ship:* the two briefing screens on the ops room's forward wall, seen from every seat; the
    contract terminal at standing height on the starboard wall over its desk; the loadout locker's screen at eye height on its
    door; in the cockpit, the helm's course screen in the middle of the console and a systems screen (drive, fuel, hull, air)
    either side of it, tilted up to the seats; the boarding hatch's panel beside it; the bay's panel beside the pressure door (bay pressure, the floor doors, the shuttle). No blank coloured
    panels: everything that looks like a screen shows something.
  - *Nothing cut off:* every screen gets a safe margin inside its bezel that nothing is drawn in, text too long for its space
    is wrapped or made smaller rather than clipped ("SURVEY SITE 28, VAL..." on the terminal today), and each screen is
    checked from where it is used (seated, standing at it, walking past) so no frame, wall or fitting covers part of it.
  - *Looking like a screen:* a real housing -- a bezel with depth and a recessed glass face, rounded corners, a small status
    light and a maker's strip, mounted on a bracket or set into the panel it belongs to -- dark glass with a faint reflection
    when it is off or dim, the picture slightly inset and glowing with a soft edge, a fine pixel and scan-line texture close
    up. One housing used by every screen in the game (ship, shuttle, outposts, sites) so they all improve together.
- **Every ship cutscene reworked (you, 2026-12-07: "rework all ship cutscenes, like entering the planet"; the take-off and the landing done 2026-12-07, FIX 927 -- lift jets, grit off the pad, sway, a lagging chase camera):** taking off,
  leaving the pad, arriving in orbit, going into a world's air, landing, the shuttle's launch and docking -- each filmed again
  against the new hull, with the weight below.
  The ship always arrives in orbit bow first -- no stern-first braking burn and turn (you, 2026-12-08).
- **Ship flying improved (you, 2026-12-07):** the filmed flights (leaving the pad, arriving in orbit, entry, landing) given
  weight: a slow spool-up and lift with the legs unloading, the hull settling and swaying under thrust, engine glow and heat
  shimmer, dust and debris thrown off the pad, a camera that follows with lag and a little shake rather than sitting rigid,
  and the ship's own lights. Still no fades (the original cutscenes for boarding and leaving are kept, as you chose).

**Ship names (you, 2026-12-07: "sci-fi 80s ship names", a real name and nicknames; then "you pick").** Picked: the first of
each pair -- **MV Halloran's Promise** ("the Promise", "the Broken Promise") for the starter, **CSV Corwin's Lantern** ("the
Lamp"), **MV Galloway Star** ("Gally"), **ESV Long Watch** ("the Watch") and **CHV Atlas Benedict** ("Big Ben"); the second
of each kept as a spare. The table as proposed: Each ship model has a maker's class, a registered name painted on the hull and on the screens,
and the nickname its crews actually call it. Two choices per ship, starter first, biggest last:

| Ship | Class (maker's) | Registered name | Nickname(s) |
| --- | --- | --- | --- |
| Starter hauler (the worst) | Brennan-Holt BH-9 utility hauler | **MV Halloran's Promise** | "the Promise" -- "the Broken Promise" when it acts up |
| (or) | | **MV Kettering Ann** | "Old Annie", "the Kettle" |
| Light survey ship | Sable-class survey tender | **CSV Corwin's Lantern** | "the Lamp" |
| (or) | | **CSV Vanguard Reach** | "the Reach" |
| Contractor workhorse | Tarrant T-60 heavy contractor | **MV Galloway Star** | "Gally" |
| (or) | | **ISV Iron Covenant** | "the Cov" |
| Long-range expedition ship | Meridian-class deep tender | **ESV Long Watch** | "the Watch" |
| (or) | | **ESV Calder Horizon** | "Cal" |
| Biggest (carrier hauler) | Atlas-class heavy carrier | **CHV Atlas Benedict** | "Big Ben" |
| (or) | | **CHV Sovereign Tide** | "the Tide" |

(The prefixes are the usual kind: MV merchant vessel, CSV contract survey vessel, ISV independent service vessel, ESV
expedition support vessel, CHV contract heavy vessel. All of it changeable: names, makers, prefixes.)

---

## Phase 10B -- Facility generation finished (you, 2026-12-07: after the ship phase, "it's not done")

Proposed: ideas to add, and what would need improving for each when we get there. Yours to keep, change or drop.

Gone through again against the game on 2026-12-23. *Done:*
- 1: halls two storeys high with catwalks, malls with galleries round a concourse, warehouses in aisles, ladders and lifts. Not made:
  rooms three storeys high, spiral stairs, ramps.
- 2: every kind of place a set of rooms that belong together, near what they belong to, labs with an airlock and a clean room. The
  sets are in FacilityLayout, not in a data file.
- 3, 8, 9 and 16. 4: barricades, camps, sickbeds, spills, luggage, what fell and what burnt, by the building's condition.
- 5: crawlspaces and ceiling vents, used by players and creatures. 6: trays, pipes and hangers along every corridor, lamps on
  circuits of their own, emergency lamps.
- 7: breaches, fallen floors, broken walls, flooding, and corridors that have come down with another way round (FIX 1585).
- 10: roads, fences, yards, covered ways and tubes between buildings. 11: towers, stepped, crossed and courtyard blocks, bunkers, caverns, ruins, sea-floor halls, and domes at outposts.
- 12: soot, rust, broken glass, snow and growth outside to match inside. 13: buildings made ahead on other threads, rooms out of
  sight not drawn. 15: jobs read the site's breakers, circuits, doors and rooms.
- 14: the tests go through dozens of seeds of each kind; pictures of them are taken by script, with no command in the game for it.

**Inside the buildings**
1. **Big spaces, not corridor-room-stairs:** atriums open through several floors, mezzanines and galleries over a hall,
   open-plan labs and offices, warehouse floors with racking aisles, spiral stairs and ramps. *Needs:* the layout planner
   (FacilityLayout) to plan spaces across floors rather than floor by floor; lighting that copes with tall spaces (more
   shadowed lights, or baked light); creature navigation over open drops.
2. **Rooms that belong together by type:** each kind of place a chain of rooms that makes sense -- a lab's airlock, gowning,
   clean room and sample store; a mine's lamp room, cage and processing; a refinery's control room overlooking its plant;
   a relay's equipment hall and the dish's base. *Needs:* per-type recipes moved into data (JSON) instead of code, so
   adding a kind of place is writing a file.
3. **Dressing by purpose, denser:** clutter that tells you what happened -- papers, cups, tools put down, chairs pushed
   back, open lockers, a meal left -- and kit specific to each room. *Needs:* merging small props into one draw per room
   (instancing) so dense rooms stay above 60 fps; more modelled props (Blender, as the suit) instead of boxes.
4. **What happened here, readable:** scenes left behind -- a barricade, an evacuation in a
   hurry, a breach, a lab accident -- picked to suit the site's condition and the creatures there. *Needs:* a "scene"
   layer placed after furnishing; the story's lore clues will later use the same slots (Phase 17, nothing written now).
5. **Vents and service ways you can use:** crawlable ducts and maintenance crawlways between rooms (prone fits), access
   hatches, and the creatures' vent travel (AI review) through the same network. *Needs:* the duct network laid out as a
   real graph, crawl-height navigation for players and creatures, sound through ducts.
6. **Power you can see and follow:** cable runs from the generator to the breakers to the rooms, lights and doors going
   out room by room as circuits fail, emergency lighting on its own circuit, flicker on a failing one. *Needs:* lights
   tied to SiteSystems circuits (not just on/off for the site), more shadowed lights budgeted per room.
7. **Damage that changes the layout:** collapsed corridors forcing another way round, holed floors to drop through,
   depressurised sections behind sealed doors (decompression if opened), flooded lower floors (beyond basements),
   fire-gutted wings. *Needs:* the planner to guarantee every objective stays reachable by some route; physics and
   navigation updated for holes and debris.
8. **Windows and views that matter:** control rooms overlooking plant, observation decks, interior windows between labs.
   *Needs:* glass (transparent) rendering and the reflection already used for mirrors.
9. **Wayfinding:** deck plans on walls, room numbers, floor numbers by the stairs and lifts, hazard markings, painted
   lines to areas. Functional text only. *Needs:* Signs/Lettering placed from the plan, and the minimap matching them.

**Outside**
10. **Each site a small campus:** roads and tracks between buildings, parked vehicles, fences and gates, a pad for the
    shuttle, cargo yards, perimeter lights, covered walkways between buildings (some above ground, some below). *Needs:*
    a site-wide plan above the buildings' plans; terrain flattened under roads and pads.
11. **More silhouettes:** towers, domes, cliff-face and canyon-bridge facilities, buildings in a sinkhole or crater wall,
    half-buried habitat modules. *Needs:* building shapes beyond extruded footprints (curved walls, domes) in the mesh builder.
12. **Condition from outside:** scorch, rust streaks, collapsed roof sections, broken windows, frost, overgrowth, nest growth
    on the walls, matching inside. *Needs:* decals and material variation by condition across the whole site.
16. **Landing pads that look different (you, 2026-12-07):** a site's pad not just a square -- built of sections at different
    levels with stairs between them, varied outlines, rails, lamps, and crates, boxes and other props spawned on it; the
    water worlds' floating pad above all (pontoons, walkways, stairs down to the water and the dive point). Clean kit: no
    fussy wall details, nothing floating, no raised 3D lettering. *Needs:* a pad builder with parts (deck sections, stairs,
    ramps, rails, props) laid out per seed, flattened terrain or pontoons under it, and room kept clear for the largest
    shuttle and its ramp.

**Under the hood**
13. **Performance:** interiors built as you near them (as outposts already do), rooms hidden when out of sight (portals),
    distant buildings simplified. Needed before any of the bigger spaces above.
14. **A review gallery:** a test command that builds many seeds of each type and photographs them, so every change is
    checked across dozens of sites rather than one (and the same seed is always the same site on every machine).
15. **Missions reading the new parts:** SiteSystems listing ducts, circuits, scenes and the campus, so jobs can use them.

Suggested order when we reach it: 13 and 14 first (they make the rest safe), then 2, 1, 3, 6, 10 (with 16, the pads), 7, then the rest.

---

## Phase 10B2 -- The land and the kinds of site (you, 2026-12-21: next, after the fourth list)

- **Far detail**: past the site the land is flat and bare; real mountains and ranges on the skyline, ice fields and the like
  further out, seen on the way down. Cheap to draw.
- **The ground's look**: textures that follow the land (slope, height, wet, wind) instead of looking scattered.
- **Fully underground facilities**. *Done: buried bunkers, and sites on the floor of one giant cave, the shuttle flown down through its roof (FIX 1505-1508).*
- **Every kind of site different**: laid out, generated and played differently, some with a challenge of their own -- not
  reskins.
- **The site's kind on the navigation map as an upgrade**: the company gives the basic navigation; the rest is bought.
- **Outside props with a purpose**: placed where work happens (along a road, at a door, by a pad), not scattered.
- **Worked caves lit**: a cave that has been worked has lamps strung through it. The facility's mineshaft becomes part of the
  cave, not the building.
- **New features** for the land: proposed to you first, built only once you pick them.

---

## Phase 10C -- The outpost rework (you, 2026-12-21: before Phase 11) -- DONE 2026-12-22 (FIX 1296-1305)

- **Buildings generated their own way**, not the site generator's: building types (store, ship yard, workshop, quarters,
  offices, hangars...), each laid out and furnished for what it is.
- **Explored on foot**: you walk the outpost and find the store to buy supplies, the yard for ships and modules. Nothing is
  bought from a menu at the landing pad (the three stands begun 2026-12-14 become these buildings).
- **Changing ship is a cinematic**: the new ship brought round or seen in the yard, the crew going aboard.
- **Optimised**: outposts are slow now; they are made cheap to draw and to build.

### Outposts as industrial malls (you, 2026-12-22) -- DONE 2026-12-23 (FIX 1497-1504)

- An outpost becomes an **industrial-looking mall**: a tall atrium several floors high under a glazed roof, open walkways
  down its sides with the shops along them, bridges across, and a big glazed front with a canopy and a sign.
- **Many overall shapes**, not only rectangles, with lots of variation from one outpost to the next.

### Outposts made again (you, 2026-12-23) -- DONE 2026-12-23 (FIX 1545-1605)

- **A new generator** for all of them, Kestrel too: streets that bend, fork and ring, two to four landing pads sized to the
  ships, separate buildings all to be gone into, yards between them and far places at the end of a track.
- **Only one building or two is a mall**; the others differ in outline, roof, windows and paint.
- **Alive**: ships come, stand and leave, turbines and the radar turn, birds over the land, vehicles of this world's own make.
- **The crew lands on a free pad**, not the same one each time.
- **Nothing floats**: tests look over every outpost and every prop for parts held up by nothing.
- Not made: rooms three storeys high, spiral stairs, ramps between floors.

---

## Phase 11 -- Space places: stations and derelicts -- DONE 2026-12-29

(Built: working stations, dead ones and abandoned ships, on the map and seen from space, each with its film of arriving; the
hangar and its gate; zero-G for the crew and the drone; the jobs. Not built: people, which are in Phase 13, and small points of
interest to fly past.)

Your direction (2026-10-12): stations are places you can **get things at** and **have missions at**, and some are
abandoned.

**Ships dock (you, 2026-12-21):** the ships are reworked so they dock at a station: she comes alongside, connects to it, and the
crew walk across. **No cinematic** for docking -- it is all in play.

- **Working stations**, in orbit or deep in a system: dock (the ship connects; no cinematic) and walk aboard -- trade,
  refit and upgrades, a contracts board, crew services, the station's own people and owners (as outposts have them:
  CIRRA, independent, industrial). They work as orbital outposts.
- **Abandoned and damaged stations**: the facility systems (power, doors, terminals, codes) in a station's shape --
  ring corridors, docking spines, hab modules, hydroponics, reactor sections -- with conditions as wrecks have them
  (power out, vented sections, overrun); salvage, logs and missions inside.
- **Derelict ships** drifting in a system: smaller than a station, a ship's layout, the same conditions.
- **Missions at them**: contracts to recover, repair, investigate or rescue at a station; leads that point to one.
- **Getting there**: no zero-G, no EVA, no manual docking (your answer) -- stations keep gravity; docking is done from a
  console and seen live, the ship connecting to the station, with no cinematic (you, 2026-12-21).
- **Scan-and-fly-past points of interest**: debris fields, beacons, wrecks too small to board.

**Your answers (2026-12-28):**

- All different, one family, generated: a long spine with modules on it, in the manner of the stations in the Alien films.
- A working station sells stores. Ships and ship work are at outposts only (2026-12-29). Every other one is a site: some only abandoned and still running, some dead.
- A dead station has no gravity in its damaged parts: you float, much as you swim. Its power brings the gravity back.
- Some have a creature or a small group, some have nothing. No giants.
- The ship docks at the working ones; the shuttle goes to the others, as to any site.
- No people yet, there or at the outposts.
- Jobs: a site's, where they make sense, and bringing the station back: power, air, gravity, by hand.
- Abandoned ships: the kinds you can buy, at their own size and with their own rooms. The shuttle stops alongside and you float over (your answer, 2026-12-28, in place of "nobody goes outside"). Small ones often, a huge one now and then. There is no air in any of them.
- Ships and shuttles land in a station's hangar, behind a gate that shuts, and docking has a film of its own (2026-12-28, in place of "no cinematic").
- All of them are on the map and can be visited at any time, with a contract or without.
- Black holes and the like are there to be seen: one system in three or so has one thing (SkySight), never the home system.
- New models are fine for all of it, and for anything at a site or an outpost that needs the same.
- They are places of their own in a system, on the map like its worlds: some keep by a planet, some are alone between the orbits.

**How a working one is made:** the ship flies into a hangar, the gate shuts behind her, and a door from the hangar leads into the
halls (the outposts' own, with their counters). The rest of the station is built round that.

**What the pictures have in common** (Sevastopol, Renaissance, Gateway), to build ours from without copying any:

- One heavy level body, wide and thin, made of plates laid over plates, darkest underneath.
- Towers of uneven height standing in clusters on it, stepped, with thin bridges from one to the next.
- Masts and lattice booms, most of them hanging below; one or two long arms running out and narrowing.
- Nearly black. Shape is read against the planet or the star behind it, with one edge lit.
- Small windows, few and in rows; one big lit dock mouth; slow red lamps at the ends of things.
- Detail in bands, crowded at joints and edges, with bare plate between.
- Inside: low ceilings, padded and ribbed corridors, thick door frames, lit from the floor and the corners.

---

## Phase 11B -- Wrecks, salvage and the hold (moved here from 6, 2026-11-01)

(You, 2026-11-01: the wrecks wait for the space stations and ship models that can be explored, so a wreck is one of those,
crashed on a planet.)

- (You, 2026-12-28: a wreck is a crashed ship or a crashed station, and you go inside it, on the planet. So the station
  rooms of Phase 11 are made so that a stretch of them can be laid down on a world, broken open and lying over.)
- (You, 2026-10-26: the wreck sites as they are -- giant metal plates -- are to be reworked fully: actual ships, or something
  else that makes more sense. No missions are built on them until then.)
- Broken hulls you walk into: Phase 11's stations and derelict ships, come down on a world -- broken, tilted, half buried;
  conditions (recent, old, picked over, occupied, environmental damage, unexplained); owners; the flight recorder (a factual
  log entry, plus slots for your recordings); salvage into the ship's hold with credit values and tags (upgrades, contracts,
  research). The crashed hulks seen on the land (decided 2026-10-19) come with these, so any hulk seen can be explored.
- Built 2026-12-29: crashed ships and crashed stations, torn open, with the flight recorder job, conditions and salvage. Left:
  slots for your recordings in the recorder, with the story.

---

## Phase 12 -- (Water: moved up to Phase 3B, 2026-10-27)

---

## Phase 13 -- More kinds of place

- **People at outposts** (you, 2026-10-20: maybe later, not now -- moved here from Phase 2): workers walking between
  buildings, loading cargo, at the fuel pumps.
- Anomalies; remote stations with the bigger facility systems; more to the signal and survey places than their first
  missions (Phase 4) -- a signal tracked across a system with several outcomes, discoveries for the ship's log.
  (The underground -- facility levels, mines, caves, flooded caves -- moved to Phase 3, which builds it.)

---

## Phase 14 -- Sound

**Where it is (2026-12-29):** built -- ambience by place and weather, the ship's hum and creaks, footsteps by surface, recorded water,
creature voices by body, birds and crickets from where they are, machines heard while a building has power. Waiting on you: your
recordings for every spoken line, and whether the suit radio should be able to fail (it changes how the game plays). Outposts are
kept quiet, as you asked.

- Ambience by place and weather; the ship's hum and creaks; outposts' activity; machinery on a powered site; a suit
  radio (so comms can fail); creature voices by body; more footstep surfaces; recorded water sounds in place of the
  made ones.
- **Each world's own sounds (moved here 2026-10-26: tried in Phase 2 and taken out again -- you: better without them, to be
  done better):** beds by world and time of day, heard only where there is something making them (birds where there are
  trees, insects where things grow, ice cracking where there is ice), not from anywhere.
- **The voices (you, 2026-11-10: all the voice acting with the audio here):** every spoken line recorded -- the intercom (its
  contract and arrival lines), the briefing's objective lines (objective_survey, objective_restore, objective_signal) and the
  rest still subtitled and timed with placeholders -- recordings, never text to speech.

---

## Phase 15 -- Interface, settings, credits

**Where it is (2026-12-29):** built -- the map reworked (one person has it at a time, everything in space is on it), settings (quality
presets, subtitles, audio, controls, interface size, colour-safe lights), the save and load screens, and the credits screen.

- Polish of what Phase 4 makes (the map's categories, contracts and leads, the objective list, the ping) once it has been
  played; settings (quality preset, audio, controls, accessibility); a **credits screen** (also needed for the CC-BY
  footstep sounds); save/load screens.

---

## Phase 16 -- Under the hood (alongside every phase)

- Performance budgets per phase (frame time with grass, weather, facilities, creatures), level of detail, culling.
- Multiplayer sync for each new system; save versioning (older saves refused while it is just you, where that saves
  work).
- Developer tools for each system (spawn, preview, report), as now.

---

## Phase 17 -- Story machinery, then the story, the tutorial and the ending (last)

- **Machinery first, as data:** story threads, fragments placed in places, logs and recordings; rules for when enough
  is known to reveal the next step; the final destination hidden on the map until its thread is complete.
- **Then the story, written and reviewed by you** (your locked direction is in memory; nothing is built from it until
  you go through every point).
- **The starting area reworked for the tutorial** (you, 2026-10-12): Kestrel Station rebuilt as the place the tutorial
  happens -- with the full outpost rework's scale and sense, on its Earth-like world.
- **The tutorial says what things are** (you, 2026-12-14): the refits, the fabricator and the medbay among them, as they are met. It also has
  the one time the suit is off: you put it on there, and it stays on after.
- **The outposts redone to match the tutorial's layout** (you, 2026-10-26), once the story elements are in.
- **The tutorial** at Kestrel Station (approach, establishing shot, hangar, the starting ship), teaching controls and
  the systems that exist by then (codes, power, suit ratings).
- **The ending**, with its own look.

---

## Items and tools (across the phases; added 2026-11-12, you asked whether items belong in the plan)

There are items already (Docs/ITEMS.md): the medical kit, torch cells, the keycard, flares, the sample container, the mission's
data drive and the two weapons. What the phases ahead need from them, each with its phase:

- **Phase 5 -- the tools the work on site is done with**, carried and used by hand like the rest: a **multitool** (repair: a
  panel's cover off, a fault mended, a cable spliced), a **circuit tester** (diagnosis: what is live, what has failed, read off
  its little screen), **jumper cables / a power cell** (power routing: a dead room run off a live one, or off the cell for a while),
  and somewhere to write down what a clue says (the codes). The shuttle carries a small locker of them, so a crew sets out with
  what the job needs.
- **Phase 7 -- against the creatures**: a motion tracker (a pulse that shows what moves, and is heard), things to hold a door with
  (a bar, a welded seam), deterrents (a flare already scares; a noisemaker to draw them off).
- **Phase 8 -- the armoury and what is bought**: field gear stocked from what the campaign owns (more medical kits, cells, flares,
  better torches), scarce better gear; what is lost in a wipe.
- **Phase 9 -- the suit's**: its modules (a helmet lamp, a better air supply, a heat or cold layer) and air canisters on airless
  worlds.
- **Phase 11B -- salvage**: what is taken off wrecks, into the hold.

## Gameplay ideas (proposed 2026-11-12, yours to keep, change or drop -- none of it built until you say)

Things that would make the game play better, each placed in the phase it would go with:

1. **Pointing things out to the crew** (Phase 5 or 15): look at something and press a key to mark it for everybody for a while --
   a door, a device, a deposit, something moving. The single best help to a crew that is not in one room.
2. **Weather that turns** (Phase 5) -- *the warning was built (FIX 426) and taken out again at your word (FIX 428); the spells are there*: a storm coming in over a mission -- the sky darkening, the wind getting up, the rain and the
   distance it hides worse by the minute -- so a crew decides whether to push on or get back to the shuttle.
3. **Leaving before dark** (Phase 5/7): the hours as they go at a site mattering -- a site at dusk gets dark while the crew is there,
   and what is out there is busier at night (with Phase 7).
4. **Optional goals that pay** (Phase 5) -- *the first built (FIX 425: a records drive)*: a second terminal's data, a sample from a far deposit, a beacon set up -- for credits, never
   needed to finish.
5. **Downed before dead** (Phase 7): someone badly hurt goes down and can be got up by another in a few seconds, or dragged to the
   shuttle; only then dead. Keeps a crew together.
6. **Carrying weight** (Phase 8): what you carry slows you -- samples, salvage, a second weapon -- so a run back to the shuttle
   with the hold's worth is a choice.
7. **The shuttle as the crew's base on a site** (Phase 5): its locker (resupply, a few of each), a place to heal slowly, its lamps
   to bring it home in the dark.
8. **A scanner for what is in the ground** (Phase 8): resources found by a sweep that pings, louder the nearer -- and heard by
   anything else that listens (Phase 7).
9. **Crew tags** (Phase 8): bring back a fallen crewmate's tags and the wipe costs less.
10. **Comms that can fail** (Phase 14, already planned): out of range or deep underground the radio breaks up, and you are on your
    own.

## Kept from the older plans

Still open when those were taken away, each for its own time:

- **A crewmate who drops out** can only come back by joining again; picking up where they were is not built.
- **Telling who is who at a distance**: no names over heads (yours to say).
- **Kit presets** at the armoury: a kit saved and drawn in one go, as far as stock allows.
- **Items**: a suppressor, a winch for the shuttle.
- **Patterns** for the ship's paint, as the suit's have.
- **The workings of a mine**: rails and carts, props and lamps along the adits, worked faces.
- **For the story (your call, nothing decided):** what the final destination is, what the threads are and where they start, how the
  tutorial ties in, how much CIRRA knows, how many pieces it takes.

## Where your requests went

| You raised | Where |
|---|---|
| Sky snapping to stars leaving a planet | ✅ Done (sky follows the camera's height) |
| Shuttle back door gap, fin not connecting | ✅ Done |
| Ship stair floating up, undercarriage | ✅ Done (slot and flap, real frame) |
| Doorstep z-fighting | ✅ Done; test extended in 1.5 |
| Outposts need air | ✅ Done |
| Same starting planet every seed; linear start | ✅ Done (fixed home system); the set early contracts in Phase 4 |
| Worn texture on ship and shuttle | ✅ 1.1 |
| Crates look like scratched cubes | ✅ 1.2 |
| Weather looks bad; sand is cubes and does not block vision | ✅ 1.3 |
| Grass on planets; trees and bushes in the wind | ✅ Done (grass cover round you on grassy worlds; plants sway with the wind) |
| Denser trees where needed | ✅ Done (groves on temperate worlds, dense forest on jungle worlds) |
| Other things to look real | ✅ 1.6-1.8 |
| More to see in space | ✅ 1.7 |
| Shadows further | ✅ Done (far shadow map) |
| Facilities look the same outside, feel small, need more in them | Phase 3 |
| Vents should look like vents | Phase 3 |
| Lamps leading the way | Phase 3 (the way in) |
| Landing area should feel better | ✅ Done (Phase 2) |
| Going to planets feels like nothing is there; why go places | Phase 4 |
| Worlds and facilities feel like a retexture | Worlds ✅ (Phase 2); facilities Phase 3 |
| Telling players where missions are | Phase 4 |
| The nest needs rethinking | Phase 7.2 |
| The AI | Phase 7 |
| Footsteps (done), metal footsteps | ✅ Done; more surfaces in Phase 14 |
| Outposts small and dead; a full outpost rework | ✅ Done (Phase 2); redone to the tutorial's layout in Phase 17 |
| Starting area reworked for the tutorial | Phase 17 |
| Starting planet like Earth | ✅ Done |
| Ship glowing in the sun in space | ✅ Done (rougher hull, space sun no brighter than a clear day) |
| Z-fighting on the stair | ✅ Done (and a test for it) |
| Version number to know the build | ✅ Done: `v0.2.0 build N`, N counted automatically; the version goes up a step each phase |
| Stations: get things there, missions there, abandoned ones | Phase 11 |
| Stair and landing gear textures; shuttle engines and stripes | ✅ Done |
| Nose without collision; gear in the floor; light through the bay doors | ✅ Done |
| Stuck in the closing door; the doorway message | ✅ Done (the door waits for you; no message) |
| Running wobble | ✅ Done (toned down) |
| Landing area picked for you | ✅ Done (you choose it on the map) |
| Debug windows behind the map and cinematics | ✅ Done |
| Landing title card | ✅ Done (redesigned; real local time) |
| Sand: in the shuttle, in buildings, pouring out of buildings; the shuttle seen through fog; clear blue sky in a storm; planets too sharp in the sky | ✅ Done |
| Flare kept after it was dropped | ✅ Done |
| Sand footsteps | ✅ Done (new recording) |
| Terrain row on the planet panel | ✅ Removed |
| Floating cubes under the stair | ✅ Done (the side beams were being drawn as their short end pieces) |
| Landing title card too modern | ✅ Reverted to the old one (keeps the real local time) |
| Containers that do not look like containers | ✅ Done (corrugated freight containers everywhere) |
| Freeze when closing a lobby | ✅ Done (the router is no longer waited on) |
| Graphics settings must not remove shadows | ✅ Done (shadows are always on; presets scale distance, grass, weather, mirrors, edges) |
| Out-of-breath sound | ✅ Done (your recording; CC-BY, credited) |
| Credits for the CC-BY sounds | Phase 15 |
| Low graphics showing as Custom; the shadow slider going lower than it can be set | ✅ Done (Low stays Low; the slider starts where shadows can) |
| Landing area still picked for you | ✅ Done (the planet view picks none either) |
| Debug windows under the cinematic bars | ✅ Done (the bars and fades are drawn under the windows) |
| Outside to inside switching at once | ✅ Done (the air eases over half a second through a doorway) |
| Sand in buildings; the shuttle odd through a doorway | ✅ Done |
| Grass sitting on the ground, popping in and out, ending in a line | ✅ Done (grows out of the ground with distance; matched to the ground; thins out at its edge) |
| Lamps gone, only their lights; a block floating in the sky | ✅ A likely cause fixed (a mesh given back while still drawn); tell me if you see it again |
| Ground texture tiling | ✅ Done |
| Standing on the shuttle and ship roofs | ✅ Done |
| Jump cutscene turning, the player seen flying | Phase 8, with the drive upgrades |
| Outposts too small for a ship that will grow | ✅ Done (Phase 2) |
| Thunder and lightning that light everything; realistic clouds for the weather | ✅ Done (designed thunder for now; recordings would be better) |
| Weather and lightning the same for every player | ✅ Done (and the rule from now on: anything everybody would compare is synced) |
| Head through the shuttle's side to its prompt | ✅ Done (its nose solid at its skin; a test checks all along it) |
| Clouds that look real; the whole sky and the ground lit by lightning | ✅ Done |
| Grass and trees showing their card edges | ✅ Done (tufts fan from a root; crowns lit as one mass; edge-on cards thin away) |
| Planets blurry close to; weather visible from space and the map | ✅ Done (detail worked out over the baked maps; storm systems, dust veils, lightning on the night side) |
| Every sun looks the same | ✅ Done (its own colour, its real size from where you are, a little brighter or dimmer by its light) |
| Ambience: rain, wind and storms you can hear, nothing out of place, muffled indoors | ✅ Done (recorded weather, CC0; drips only where it is wet) |
| Straight to a world in another system; nothing to see arriving at a system | ✅ Done |
| The ship going over the landing area before the shuttle can go down | ✅ Done |
| Outposts: buildings, ground, grass, weather; people walking about | ✅ Done (Phase 2); people in Phase 13 |
| Mirrors placed by generation | Phase 3 (facilities), and outposts, stations and wrecks as they come |
| Clouds swaying back and forth fast | ✅ Done (they drift one way with the wind, by the campaign clock) |
| Noisy pattern in the torch beam | ✅ Done (no more jitter in its haze) |
| Rain loud inside buildings; facility lit by lightning indoors | ✅ Done (loud on the top floor only; lightning lights only what the sky reaches) |
| Snow on the character the moment they step out | ✅ Done (bodies, creatures, the drone and held things are never snowed or rained on) |
| Thunder and much else too loud | ✅ Done (weather and ambience recordings levelled to one loudness, thunder and roof rain turned down); say what is still off |
| Mud steps sounded like guts; one surface over the whole world | ✅ Done (mud steps removed, that ground uses gravel; the world's rock and soil show through in patches) |
| Pause and inventory open together; moving while paused | ✅ Done (pause stops movement and every action; Escape closes the inventory first) |
| Planets and moons drawn over each other on the map | ✅ Done (moons spaced by size, planets pushed out to make room; tested) |
| Sound in space in the cutscenes | ✅ Done (a camera outside the ship in space hears nothing but music) |
| The near-instant travel cutscene | ✅ Removed (both leaving and arriving, with a near-instant drive) |
| Ship snapping into place on the globe | ✅ Done (drawn where it really is round its orbit all the time) |
| A crash site appearing the moment the ship came back | ✅ Done (places are found as the orbit carries the ship over them, after a while, not on arrival) |
| Third person: the character jittering when strafing | ✅ Done (the camera was framing last frame's pose) |
| Weather starting up and changing smoothly | ✅ Done (each world's weather comes and goes in spells over minutes, building to storms at its peaks, the same for every player) |
| Snow and puddles appearing at once; the shuttle arriving snowed on | ✅ Done (the ground as the last hour left it on arrival, building up over minutes after; the shuttle comes down clean and gathers it; the ground under it keeps what was there when it landed) |
| Snow on sloped edges; snow cleared under creatures | ✅ Done |
| A storm's sky white, its clouds unrealistic | ✅ Done (a closed low deck, the day dimmed and greyed under it, the horizon lost in the rain) |
| Planet lightning in squares | ✅ Done (soft flashes in the cloud, a few at a time) |
| Torch looking like it lit far mountains; off centre | ✅ Done (its haze drawn over the sky too and toned down; aimed in at the crosshair) |
| Travel far too fast with a top drive; the ship snapping over a site | ✅ Done (no faster past drive tier 6 within a system; moving over a site always takes some seconds) |
| Sound in cinematics; the launch beep too loud | ✅ Cinematic sounds kept (only wind and ambience go in space); beep turned down |
| Weather too loud indoors | ✅ Done (rain, wind and thunder much quieter and more muffled under a roof; the roof's drumming only loud on the top floor) |
| A landing area appearing out of nowhere; scanners | ✅ Scanning removed for now: every place on a world and everything about it known at once (ideas for what scanners could become: your call) |
| Grass growing in as you walk; tufts sunk in the ground | ✅ Done (all of it out to 28 m, then thinning out past 100 m by fading, not sinking; only a little sunk in snow) |
| A ringed world's rings from its ground | ✅ Done (a band across the sky, the world's shadow across it at night) |
| The sun jumping as the ship got over a landing spot; turning too fast | ✅ Done (its way round stays steady to the end, tested; big swings turned at a ship's pace; turning no longer sped up much by the drive) |
| Leaving for another system: the planet vanishing, full speed at once | ✅ Done (twenty seconds leaving first: turning, gathering speed, the world falling behind) |
| A planet jumping as the ship came into orbit | ✅ Done (it settles down to the orbit's height, not dropped onto it) |
| Rock on the flat ground; footsteps not matching | ✅ Done (small outcrops on rises only; footsteps on them sound of rock) |
| sandstorm_2 sounding bad; the scan's on-screen text | ✅ Removed |
| Footprints in everything soft, filled in by the weather | ✅ Done (sand, snow, soft earth, snow lying on any ground, mud in the rain; sooner gone in falling snow, blowing sand, rain) |
| The ship spinning round to line up for a site; the planet snapping as it gets there | ✅ Done (it goes on the way it was going and bends round to the place, no swing at the end) |
| Rocks and leaves inside buildings; drops lying on the floor | ✅ Done |
| The test map seen from a site | ✅ Done (sites moved 6 km from the testing area, the lab and the ship) |
| The gale sound | ✅ Done (a real strong wind, recorded with a SoundField microphone, CC0) |
| The arrival cinematic gone for a new world | ✅ Back |
| Leaving an outpost straight from the map | ✅ Done (the map plots it; the ship takes off from the helm) |
| Planets and moons in the sky as white circles | ✅ Done (faces of their own) |
| Terrain and lamps missing after a while; things bugging out | ✅ Done (each site gives its meshes back; the grass, far too heavy, cut to a third) |
| The countdown in the corner | ✅ Removed |
| Seeing the ship overhead from a world's ground | ✅ Done (a point of sunlit light going over at night) |
| Ship rotation when changing course felt strange | ✅ Changed earlier (the turn no longer swings through the planet); tell me if it still feels off |
| Ground all one texture | ✅ Done (a second surface in patches on every world; sand beaches; footsteps match) |
| Water as real as it can be, with the weather | ✅ Done (waves with the wind, rain rings, whitecaps in a gale, lightning and the torch on it, foam at the shore) |
| Swimming, underwater places and life, water worlds | Phase 12 |
| Trees and grass only round the facility | ✅ Done (woods and clearings out to the horizon; grass everywhere you can walk) |
| Water at every site; walking off forever | ✅ Done (lakes at about half the places; the edge is cliffs, ravines or the sea, with a pass somewhere) |
| Distant trees looking poor | ✅ Done (crowns of several lumps, tiered conifers, softly lit; nearer ones out to 200 m) |
| A quicker way to test planets | ✅ Done: `test_site <biome> [ground] [water] [seed]` from anywhere, the title screen too |
| Console autocomplete | ✅ Done (finds any part of a name, shows usage and argument values, arrow keys pick) |
| Outposts: terrain, big, a pad for the grown ship, buildings that connect, fitted to the world, air | ✅ Done (Phase 2) |
| Landmarks right by the facility; the same landmark everywhere | ✅ Done (scattered over the land near and far; each its own shape) |
| Every planet unique; lava; things on toxic worlds | ✅ Done (Phase 2: lava, acid, ice, vents, mist, spindrift, lightning glass, landforms) |
| Signs of the organism besides the creatures | ✅ First pass (formations at every creature site, one shared rhythm; tunable in universe.json) |
| Everything synced in multiplayer | ✅ Checked: all of the world comes from the site seed, the shared place and the shared clock; burns dealt by the host; the site test commands are solo-only |
| Ending and tutorial | Phase 17, last |
| Streams and rivers that come from somewhere and go somewhere | ✅ Done (Phase 2: in from the far land, over falls, out to the distance or the sea) |
| The suit, oxygen and what each world throws at you | Made in Phase 2, taken out again (you): remade in Phase 9 with the suit tiers |
| Each world's own sounds | Tried in Phase 2, taken out again (you): Phase 14 |
| Wrecks as giant metal plates: rework them as actual ships | Phase 11B (after the stations and ship models, you 2026-11-01) |
| Outposts redone to match the tutorial | Phase 17 |
| The airlock shuts behind the crew (the ship's air is let out now) | Phase 10, when the ships are redone (you 2026-11-09) |
| The site rework before the missions | Done in the plan: facilities are Phase 3, the missions Phase 4 |

---

## Where we are

Phases 1 and 2 are done (Phase 2 2026-10-26: the horizon, the edge of the land, water and streams and rivers, mixed ground,
the woods, landforms, landmarks, each world's light and air, landing areas, the outposts on their worlds' ground, the
organism's signs). Left from it for later, as you asked: the suit against each world (now in Phase 9) and each world's
sounds (Phase 14).

Reordered 2026-10-26 (you asked for the site rework before the missions): **Phase 3 is now the facility rework**, built so
each site lays out its systems for missions; **Phase 4 the mission foundation**, whose objective graph is in already;
**Phase 5 the things to work out on site** (moved up from 8: they are what the new missions are made of); then wrecks,
creatures and the loop (6-8), each one later than it was. Phase 3 is next (version 0.4).

Moved up 2026-10-27 (you: the water worlds while the worlds and facilities are being done): **water is now Phase 3B**,
straight after the facilities -- flooded buildings first (begun), then the platform sites of the water worlds, then under
the sea.

Reordered 2026-11-01 (you): **the wrecks are Phase 11B**, after the stations and derelicts of Phase 11, so a crashed ship or
station is one of those models come down on a world. And the facility layout is to be reworked (you: yes) -- rooms out to
the outer walls so the windows are real, airlocks, doors of different kinds, double-height halls.

**Phase 4 finished 2026-11-12** (the last of its mission kinds, FIX 390; with it the landings, the clouds and the cinematics seen from aboard, FIX 371-389). **Phase 5 finished 2026-11-12** (FIX 408-412, 425-426): codes, repair, diagnosis and power routing worked by hand, the complications and the first optional goal (the weather's warning taken out again, FIX 428). **2026-11-13:** the flight down made one seamless dive for every world and the ship filmed going down into a world (FIX 428-440); plans written for **Phase 6 (missions made longer and hands-on)** and **Phase 7 (creatures, wildlife and the AI, reworked)** -- waiting on your answers before either is built.

**2026-11-16 -- what is left to finish Phase 6 and Phase 7** (you asked for the list; FIX 443-499 did most of Phase 7):

*Phase 6 (missions made longer and hands-on) -- begun (FIX 495-497: signals indoors, bigger surveys, data down a mine's cave
more often, work only on contracts, ratings), the rest to build:*
1. Surveys set up by hand: markers carried from a crate in the shuttle, planted (legs out, levelled, switched on), read once
   three are up; packed back up and carried home for more pay.
2. Data got out by hand: a drive pulled from a rack you open; a damaged one's board swapped from another machine; a big archive
   copied by a portable unit carried in from the shuttle and cabled up, heard while it runs.
3. Getting something running as a chain: fuel brought from a store, a pump primed by hand, valves set, then the start.
4. Signals: a direction finder of their own (the tracker beeps already); transmitters up a mast or moved.
5. New kinds: a beacon carried up onto high ground in parts and aimed; samples from three deposits kept cold; a lost crew's last
   camp and its log (functional text only).
6. What makes it last: carrying in both hands (no gun up), the shuttle as a base (crates, a trolley), noisy work, steps in
   either order, a debrief of what was done.
7. Caves at more kinds of site (only mines have them, as the way in is a mine's adit).
   Your calls: which first; longer by more steps or by bigger ones.

*Phase 7 (creatures, wildlife and the AI) -- built: no nest/lairs/healing, placement by the place, needs, sizes, packs, weather,
standing up rarely, swimming and floating, bodies' new parts, recorded sounds, difficulty by distance, giants and leviathans
with their own minds. The six things then left are done too: wildlife, the signs, animation, swarms and riding lifts (FIX 682-685);
kinds fighting each other was built and taken out again at your word (FIX 705).*

*Elsewhere:* a credits screen before any release (two CC-BY recordings need crediting where players see it): Phase 15.

**2026-11-22 -- your feedback round (FIX 617-667).** The AI, airlocks, giants, leviathans, cutscenes for clients, multiplayer
sync and the old breaker box (617-656); then this round: F3 crash (656), no visor drops in cutscenes (657), no edge of the
world coming down (658), fog kept out of the water and lying as a bank when coming down (659-660), real lake ice (661), frozen
sites' navigation and the hang on quitting (662), the face (663, then 666: mandibles, no chin -- you left the pick to me),
eyes that glow like an animal's (664), the leviathan only going for those it can reach (665), planets in relief up close (667).
Not reproduced, waiting on more from you: arms and legs vanishing with the carbine and tracker, and walking slowly until
sprinting. Still open from before: hyper-real models, the airlock's place (a screenshot would help), idle tentacle sway in
multiplayer. **Next: the rest of Phase 7** (the list of 2026-11-16 above: wildlife, signs, kinds fighting, swarms and
runners, feet on stairs and slopes, creatures riding lifts), then Phase 6's hands-on missions.

**2026-11-23 -- Phase 7 finished (FIX 668-685).** The last of its list: wildlife as real animals (birds and fish, FIX 676),
the signs reworked (tracks, remains and drag marks, claw gouges, a shed skin: FIX 682), kinds fighting each other (FIX 684),
swarms and many-legged runners (FIX 685), creatures riding lifts (FIX 683); feet on stairs and slopes, weight shift and gaits
were in already. With it this round's giant and leviathan fixes (FIX 669-681). **Next: Phase 6, missions made longer and hands-on**
-- the list of 2026-11-16 above: surveys set up by hand first, then data got out by hand, then the chains.

**2026-12-22 -- the stopping point before your solo and multiplayer tests (FIX 1307-1321).** What is left, in order:
1. Whatever your tests turn up.
2. Sites in one giant cavern, beside the buried two-bunker kind (Phase 10B2). *Done (FIX 1505-1508).*
3. The models made better: the crew without and with the suit, all five ships and the shuttle.
4. Phase 11, space places: stations and derelicts, docking in play, black holes and other sights, worlds with more than one sun.
5. Phase 11B, wrecks: those stations and ships come down on a world, with salvage.
6. Facility generation still open (Phase 10B): spaces through several floors, rooms by recipe, scenes of what happened, damage that
   changes the way round, more silhouettes, condition seen from outside, far rooms not drawn.
7. People at outposts and more kinds of place (Phase 13).
8. Sound and voices (Phase 14), interface, settings and credits (Phase 15).
9. The story, the tutorial and the ending (Phase 17), last, every point gone through with you.
