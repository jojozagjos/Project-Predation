# Credits and third-party content

What the game itself shows is `Assets/Data/credits.json` (CREDITS on the title): a name added here goes there too.

Everything in this repository that somebody else made, and what is known about the terms it came
under. Anything whose terms are not confirmed is marked so, because "it was free to download" and
"it is free to ship in a game" are different statements and only one of them is safe to act on.

## Audio

### Footstep clips — `Assets/Audio/Footsteps/<surface>/`

Sixty-eight clips over ten surfaces (`Assets/Data/footsteps.json`), each surface in a folder of its own. Each
was made mono 48 kHz, its lead-in silence cut, capped at 0.6 s with a fade, and loudness-matched; dirt is
two clips mixed.

| Source | Licence | Used for |
|---|---|---|
| **Kenney, Impact Sounds** (kenney.nl/assets/impact-sounds) | CC0 (licence file in the download) | concrete, wood, snow, grass; carpet steps under dirt |
| **Ali_6868, Gravel Footsteps** (freesound.org pack 21608), as cut in congusbongus' "Footsteps on different surfaces" (opengameart.org) | CC0 | gravel |
| **Eelke, "fboots on aluminum ladder 01"** (freesound.org/people/Eelke/sounds/462598), as cut in congusbongus' "Footsteps on different surfaces" (opengameart.org) | **CC-BY 3.0: credit required** | metal |
| **Fantozzi, Footsteps (Grass/Sand & Stone)** (opengameart.org) | CC0 | stone; the grit in dirt |
| **felix.blume, "Footsteps wearing sneakers walking on sand gravel pathway in the desert"** (freesound.org/people/felix.blume/sounds/705745), its preview, cut into single steps (high-passed to take out the road hum) | CC0 | sand |
| **Corsica_S, 42 Snow and Gravel Footsteps**, extracted by Iwan Gabovitch (opengameart.org) | CC0, with the recordist's permission (its readme) | snow (snow-covered gravel), ice (gravel and ice) |
| **TinyWorlds, Different steps on wood, stone, leaves, gravel and mud** (opengameart.org) | CC0 | one stone and one wood clip |

**The metal clips are CC-BY 3.0**: the game must credit them where players can see it -- "Footsteps on metal: Eelke
(freesound.org), adapted by congusbongus (opengameart.org), CC-BY 3.0" -- in an in-game credits screen or a credits
file shipped with it. There is no credits screen yet; this needs doing before any release.

These replace the JDSherbert Footstep Foley pack, whose terms were never confirmed.

### The player out of breath -- `Assets/Audio/Player/out_of_breath/out_of_breath.wav`

**ceberation, "Heavy Breathing"** (freesound.org/people/ceberation/sounds/235519), made mono and brought up to the
other sounds' level. **CC-BY 3.0: credit required** -- "Heavy breathing: ceberation (freesound.org), CC-BY 3.0" -- in the
in-game credits with the metal footsteps. It replaces the synthesised placeholder.

### The player hurt -- `Assets/Audio/Player/hurt/`

**HaelDB, "Male Grunt/Yelling sounds"** (opengameart.org/content/male-gruntyelling-sounds), dual-licensed **CC0** and OGA-BY
3.0 -- used under CC0 (no credit required, credited anyway). One grunt (`3grunt1`), its silence cut, made mono 48 kHz, a
little muffled as heard in a helmet, faded at its ends and loudness-matched to the sounds round it. It replaces the
synthesised placeholders and their recipe.

### Creatures -- `Assets/Audio/Creature/`

All **CC0** (public domain dedication: no credit required, credited anyway), from freesound.org, taken from each sound's
high-quality preview; made mono 48 kHz, cut to single takes, faded at their ends and brought to the same peak. Every sound a
creature makes is a recording now, its call and its warning too; nothing of it is synthesised. The giants and leviathans use
the same sounds, pitched down.

| Recording | Used for |
|---|---|
| **Streety, "swoop2g.flac"** (freesound.org/people/Streety/sounds/30241) | `swipe` |
| **aust_paul, "rip_tear FLESH!.wav"** (freesound.org/people/aust_paul/sounds/30931) | `grab` |
| **qubodup, "Swipe Whoosh"** (freesound.org/people/qubodup/sounds/60007) | `swipe` |
| **j1987, "creaturechitter.wav"** (freesound.org/people/j1987/sounds/106126) | `chitter` |
| **thegoose09, "Monster Screech.wav"** (freesound.org/people/thegoose09/sounds/125388) | `call` |
| **ecfike, "Monster Short Roar.wav"** (freesound.org/people/ecfike/sounds/132874) | `lunge` |
| **john129pats, "Hybrid Monster Growl"** (freesound.org/people/john129pats/sounds/146558) | `growl` |
| **Bananaboatman33, "Monster Howl.wav"** (freesound.org/people/Bananaboatman33/sounds/257631) | `call` |
| **VisualPony, "Hissing"** (freesound.org/people/VisualPony/sounds/269111) | `warning` |
| **bevibeldesign, "dragon roar short 3.aiff"** (freesound.org/people/bevibeldesign/sounds/315798) | `lunge` |
| **juansua990, "Monster Footsteps 01.wav"** (freesound.org/people/juansua990/sounds/339439) | `step_heavy` |
| **jawbutch, "Three Flesh Impacts.wav"** (freesound.org/people/jawbutch/sounds/344409) | `grab` |
| **clgood, "Small Creature Scamper on Carpet.wav"** (freesound.org/people/clgood/sounds/436505) | `step_light` |
| **qubodup, "Goblin Snarl"** (freesound.org/people/qubodup/sounds/442815) | `lunge` |
| **qubodup, "Monster Attack"** (freesound.org/people/qubodup/sounds/442957) | `lunge` |
| **qubodup, "Dragon Hurt"** (freesound.org/people/qubodup/sounds/442966) | `hurt` |
| **DylanTheFish, "Monster Growl.wav"** (freesound.org/people/DylanTheFish/sounds/449820) | `growl` |
| **LucasDuff, "insectoid monster clicking"** (freesound.org/people/LucasDuff/sounds/467700) | `chitter` |
| **LucasDuff, "monster bite"** (freesound.org/people/LucasDuff/sounds/467701) | `bite` |
| **LilMati, "Monster AAH!"** (freesound.org/people/LilMati/sounds/506514) | `hurt` |
| **steenish, "Crunch"** (freesound.org/people/steenish/sounds/528962) | `bite` |
| **Beefmaster69, "giant footsteps.mp3"** (freesound.org/people/Beefmaster69/sounds/531725) | `step_heavy` |
| **MSEpitaph, "Alien Xenomorph Hissing and Growling (with and without FX)"** (freesound.org/people/MSEpitaph/sounds/545484) | `warning` |
| **dragonmin, "walk_indoor_barefoot.mp3"** (freesound.org/people/dragonmin/sounds/554592) | `step_light` |
| **Leadstarson, "monster_sound_medium_death.wav"** (freesound.org/people/Leadstarson/sounds/559621) | `death` |
| **iut_Paris8, "BORIERO_Nolwen_2020_2021_Monster breathing.wav"** (freesound.org/people/iut_Paris8/sounds/567723) | `breath` |
| **Leadstarson, "monster_sound_big_death.wav"** (freesound.org/people/Leadstarson/sounds/568000) | `death` |
| **courtneyeck, "Monster Hiss"** (freesound.org/people/courtneyeck/sounds/673425) | `warning` |
| **LucasDuff, "Creature Reeling From an Attack"** (freesound.org/people/LucasDuff/sounds/673811) | `hurt` |
| **QuantumFellow, "dyingBeast"** (freesound.org/people/QuantumFellow/sounds/734841) | `death` |
| **qubodup, "Wildlife Creature Warning Howl"** (freesound.org/people/qubodup/sounds/743078) | `call` |
| **Mastersoundboy2005, "Small alien Painful Sound Effect"** (freesound.org/people/Mastersoundboy2005/sounds/763323) | `hurt` |
| **modusmogulus, "Meaty Damage Impact"** (freesound.org/people/modusmogulus/sounds/779805) | `grab` |
| **SecureSubset, "Insect Animal Growl Chitter"** (freesound.org/people/SecureSubset/sounds/800277) | `chitter` |
| **qubodup, "Crunch"** (freesound.org/people/qubodup/sounds/816237) | `bite` |
| **qubodup, "Dog Climbing Clawing Up a Tree"** (freesound.org/people/qubodup/sounds/827322) | `climb` |
| **c64cosmin, "bug legs tapping"** (freesound.org/people/c64cosmin/sounds/828623) | `climb` |
| **jedg, "Dog shake.wav"** (freesound.org/people/jedg/sounds/505822) | `shake` |
| **giddster, "Dog shaking himself dry"** (freesound.org/people/giddster/sounds/435368) | `shake` |
| **PicklesSuck, "Dog shaking it off"** (freesound.org/people/PicklesSuck/sounds/547569) | `shake` |
| **atrempe1, "Dog Shaking Off Water.wav"** (freesound.org/people/atrempe1/sounds/559961) | `shake` |
| **qubodup, "Dog Yawn"** (freesound.org/people/qubodup/sounds/827660) | `yawn` |
| **qubodup, "Dog Yawning"** (freesound.org/people/qubodup/sounds/826022) | `yawn` |
| **noahpardo, "Deep Growl Echo 1.wav"** (freesound.org/people/noahpardo/sounds/345732) | `growl` |
| **8bitmyketison, "Growl - Large Creature, Fantasy.wav"** (freesound.org/people/8bitmyketison/sounds/699932) | `growl` |
| **maatre, "Creatures_growl"** (freesound.org/people/maatre/sounds/735439) | `growl` |
| **pikachu09, "Monster Snarl 2"** (freesound.org/people/pikachu09/sounds/204609) | `snarl` |
| **pikachu09, "Monster snarl 3.wav"** (freesound.org/people/pikachu09/sounds/204610) | `snarl` |
| **pikachu09, "Monster Snarl 4"** (freesound.org/people/pikachu09/sounds/204611) | `snarl` |
| **moodyfingers, "Monster (Snarling)"** (freesound.org/people/moodyfingers/sounds/715404) | `snarl` |
| **DylanTheFish, "Body fall.wav"** (freesound.org/people/DylanTheFish/sounds/417994) | `stumble` |
| **leonelmail, "Body falls into debris"** (freesound.org/people/leonelmail/sounds/461697) | `stumble` |
| **Sclolex, "ZombieEatingFlesh.wav"** (freesound.org/people/Sclolex/sounds/236331) | `eat` |
| **Breviceps, "Zombies eating"** (freesound.org/people/Breviceps/sounds/448089) | `eat` |
| **ProductionNow, "Eating Juicy Meat.wav"** (freesound.org/people/ProductionNow/sounds/234237) | `eat` |
| **TheBuilder15, "Beast Roar"** (freesound.org/people/TheBuilder15/sounds/418394) | `roar` |
| **rsmck, "Roaring Beast"** (freesound.org/people/rsmck/sounds/687315) | `roar` |
| **aarontheonly, "Roar6.wav"** (freesound.org/people/aarontheonly/sounds/614012) | `roar` |

### Weather -- `Assets/Audio/Weather/`

All **CC0** (public domain dedication: no credit required, credited anyway), from freesound.org, taken from each sound's
high-quality preview; made mono 48 kHz, cut, levelled, and the loops crossfaded end into start.

| Recording | Used for |
|---|---|
| **director89, "Rain-Atmo.WAV"** (freesound.org/people/director89/sounds/265627) | `rain` |
| **Rubaoliva, "Heavy_Rain_Loop.wav"** (freesound.org/people/Rubaoliva/sounds/624645) | `rain_heavy` |
| **kyles, "rain light on tin roof soft.flac"** (freesound.org/people/kyles/sounds/451152) | `rain_roof` |
| **conleec, "AMB_Int_Rain_Auto_001.wav"** (freesound.org/people/conleec/sounds/149244) | `rain_cabin` |
| **dhallcomposer, "Looping Gentle Wind Ambience on an Open Desert Plain.wav"** (freesound.org/people/dhallcomposer/sounds/697217) | `wind` |
| **keirofinch, "Strong Wind Recorded with Soundfield Microphone Manchester 2"** (freesound.org/people/keirofinch/sounds/376534) | `gale` |
| **craigsmith, "G56-22-Sandstorm.wav"** (freesound.org/people/craigsmith/sounds/438877) | `sandstorm` |
| **cobratronik, "Wind__Artic__Cold.wav"** (freesound.org/people/cobratronik/sounds/117136) | `blizzard` |
| **klangfabrik, "winter wind 01c.aiff"** (freesound.org/people/klangfabrik/sounds/117513) | `blizzard` |
| **Fission9, "Huge Thunderclap"** (freesound.org/people/Fission9/sounds/576041) | `thunder_near`, and low-passed for `thunder` far off |
| **BlueDelta, "Heavy Thunder Strike - no Rain - QUADRO.wav"** (freesound.org/people/BlueDelta/sounds/446753) | `thunder_near`, and low-passed for `thunder` far off |
| **lennyboy, "Thunder.ogg"** (freesound.org/people/lennyboy/sounds/244053) | `thunder` |
| **Dave Welsh, "Thunder Clap OWB KY 441x16.wav"** (freesound.org/people/Dave%20Welsh/sounds/194364) | `thunder` |

### Guns, doors, airlocks, tools, engines and rooms -- `Assets/Audio/Weapons/`, `Items/`, `World/`, `Drone/`, `Ambience/`, `Music/drone` and most of `Player/`

All **CC0** (public domain dedication: no credit required, credited anyway), from two places:

- **The Free Firearm Sound Effects Library**, Still North Media (archive.org): the gunshots, from the microphone nearest each gun
- **FSD50K** (zenodo.org/record/4060432), the Music Technology Group at Universitat Pompeu Fabra: only those of its recordings their makers gave away as CC0, each from freesound.org

Cut to single takes and made mono 48 kHz; some pitched, filtered, layered with another or given a room; the loops
crossfaded end into start; each levelled to what it stands in for. The sounds of things landing on dirt, grass, sand and
snow have some of this game's own footsteps in them.

| Gun | Used for |
|---|---|
| 1911 (`A_42P`) | `Weapons/shot` |
| AK-47 (`C_28P`) | `Weapons/carbine_muffled`, `Weapons/carbine_shot` |
| Mosin Nagant (`M_21P`) | `Weapons/rifle_muffled`, `Weapons/rifle_shot` |
| Mossberg (`N_30P`) | `Weapons/shotgun_shot` |
| Walther PPQ (`X_39P`) | `Weapons/sidearm_muffled`, `Weapons/sidearm_shot` |

| Recording | Used for |
|---|---|
| **000600, "BodyFall.wav"** (freesound.org/people/000600/sounds/187136) | `Player/death` |
| **_stubb, "Camera Button_Depress_Near_mono.wav"** (freesound.org/people/_stubb/sounds/406618) | `World/lift_button` |
| **a1234, "Chuckling crows.wav"** (freesound.org/people/a1234/sounds/26958) | `Wildlife/crow` |
| **Adam_N, "Body fall_03.wav"** (freesound.org/people/Adam_N/sounds/346693) | `Player/death` |
| **Adam_N, "Clatter wood_01.wav"** (freesound.org/people/Adam_N/sounds/349266) | `Items/land_wood` |
| **Adam_N, "Clatter wood_03.wav"** (freesound.org/people/Adam_N/sounds/349264) | `Items/land_wood` |
| **Adam_N, "Clatter wood_04.wav"** (freesound.org/people/Adam_N/sounds/349263) | `Items/land_wood` |
| **Adam_N, "Clatter wood_07.wav"** (freesound.org/people/Adam_N/sounds/349268) | `Items/land_wood` |
| **Adam_N, "Crackle (fire).wav"** (freesound.org/people/Adam_N/sounds/164471) | `World/fire` |
| **Adam_N, "Door impact 1.wav"** (freesound.org/people/Adam_N/sounds/164566) | `World/door_bash` |
| **Adam_N, "Door impact 6.wav"** (freesound.org/people/Adam_N/sounds/164569) | `World/door_bash` |
| **Adam_N, "Door impact 9.wav"** (freesound.org/people/Adam_N/sounds/164571) | `World/airlock_cycle`, `World/airlock_shut`, `World/door_bash` |
| **Adam_N, "Lock rattle 1.wav"** (freesound.org/people/Adam_N/sounds/164649) | `World/door_locked` |
| **Adam_N, "Spray 3.wav"** (freesound.org/people/Adam_N/sounds/164685) | `Items/medkit_apply` |
| **Adam_N, "Squelch_4.wav"** (freesound.org/people/Adam_N/sounds/148972) | `Weapons/impact_flesh` |
| **Adam_N, "Thump 1.wav"** (freesound.org/people/Adam_N/sounds/164585) | `Items/land_grass`, `Items/land_sand`, `Items/land_snow` |
| **Adam_N, "Thump 2.wav"** (freesound.org/people/Adam_N/sounds/164584) | `Items/land_concrete`, `Items/land_dirt`, `Items/land_grass`, `Items/land_gravel`, `Items/land_ice`, `Items/land_sand`, `Items/land_snow`, `Player/heartbeat`, `World/breaker`, `World/drop`, `World/glass_hit` |
| **Adam_N, "Thump 3.wav"** (freesound.org/people/Adam_N/sounds/164583) | `Items/land_dirt`, `Items/land_grass`, `Items/land_sand`, `Items/land_snow`, `Player/land`, `World/breaker`, `World/glass_hit` |
| **Adam_N, "Thump 4.wav"** (freesound.org/people/Adam_N/sounds/164582) | `Player/heartbeat` |
| **adcbicycle, "23.wav"** (freesound.org/people/adcbicycle/sounds/13875) | `Drone/knock`, `Items/land_metal` |
| **adcbicycle, "24.wav"** (freesound.org/people/adcbicycle/sounds/13876) | `Drone/knock`, `Items/land_metal` |
| **adeluc4, "wood stove latch.wav"** (freesound.org/people/adeluc4/sounds/125343) | `Weapons/*_mag_in`, `World/breaker`, `World/crate_open` |
| **Alexsani, "chairsqueak.wav"** (freesound.org/people/Alexsani/sounds/117289) | `Ambience/groan` |
| **alyceobvious, "6_27_07 cricket 1.mp3"** (freesound.org/people/alyceobvious/sounds/112339) | `Wildlife/cricket` |
| **animationIsaac, "thump (on carpet)"** (freesound.org/people/animationIsaac/sounds/133282) | `Items/land_concrete`, `Player/death`, `Player/land`, `World/door_bash`, `World/door_slam` |
| **Anthousai, "bullet shells - handfull - consolidated.wav"** (freesound.org/people/Anthousai/sounds/337236) | `World/ammo_take` |
| **Anthousai, "bullet shells - single - consolidated.wav"** (freesound.org/people/Anthousai/sounds/337233) | `Weapons/casing` |
| **Anthousai, "footsteps - gravel 01.wav"** (freesound.org/people/Anthousai/sounds/398778) | `Items/land_gravel` |
| **baidonovan, "Carbonation Release and Fizz.wav"** (freesound.org/people/baidonovan/sounds/187332) | `Items/medkit_apply` |
| **benniknop, "Mobile Phone Button Click iPhone"** (freesound.org/people/benniknop/sounds/317851) | `Items/button` |
| **Bexhillcollege, "Thrown Object"** (freesound.org/people/Bexhillcollege/sounds/272065) | `Items/land_concrete`, `Items/land_ice`, `Items/land_metal`, `Items/land_stone`, `Items/land_wood`, `World/drop` |
| **Bidone, "Raven 2.mp3"** (freesound.org/people/Bidone/sounds/67356) | `Wildlife/crow` |
| **Bidone, "Raven.mp3"** (freesound.org/people/Bidone/sounds/66763) | `Wildlife/crow` |
| **bigmonmulgrew, "mechanical key hard.wav"** (freesound.org/people/bigmonmulgrew/sounds/378085) | `Drone/grip`, `Items/battery_in`, `Items/battery_out`, `Player/suit_sealed`, `Player/suit_up`, `Weapons/*_dry_fire`, `Weapons/holster`, `Weapons/*_holster`, `World/switch`, `World/terminal_beep`, `World/terminal_dead` |
| **bigmonmulgrew, "mechanical key medium.wav"** (freesound.org/people/bigmonmulgrew/sounds/378084) | `Items/battery_in`, `Items/battery_out`, `Items/inspect`, `Player/suit_up`, `Weapons/holster`, `Weapons/*_holster`, `World/pickup`, `World/terminal_beep`, `World/terminal_dead` |
| **bigmonmulgrew, "mechanical key soft.wav"** (freesound.org/people/bigmonmulgrew/sounds/378083) | `World/terminal_dead` |
| **celadon_noise, "cemeterygate3.aif"** (freesound.org/people/celadon_noise/sounds/399453) | `Ambience/groan` |
| **chris_sciacca, "Crickets.wav"** (freesound.org/people/chris_sciacca/sounds/253645) | `Wildlife/cricket` |
| **cliftonmcarlson, "Harbor Ambience 2"** (freesound.org/people/cliftonmcarlson/sounds/254130) | `Ambience/flood_lap` |
| **davidworksonline, "crow1.wav"** (freesound.org/people/davidworksonline/sounds/54973) | `Wildlife/crow` |
| **DiscoveryME, "generator small 01"** (freesound.org/people/DiscoveryME/sounds/367175) | `World/machine_generator` |
| **DLTBGYD, "BB Gas Hand Gun.mp3"** (freesound.org/people/DLTBGYD/sounds/325157) | `Weapons/draw`, `Weapons/*_draw`, `Weapons/*_dry_fire`, `Weapons/sidearm_muffled`, `Weapons/slide`, `Weapons/*_slide` |
| **EagleStealthTeam, "Creaking Metal - With Metallic Reverb"** (freesound.org/people/EagleStealthTeam/sounds/172407) | `Ambience/groan`, `Music/drone` |
| **Eelke, "Sea waves in a cave"** (freesound.org/people/Eelke/sounds/279047) | `Ambience/flood_lap` |
| **Electroviolence, "Bonfire Flames"** (freesound.org/people/Electroviolence/sounds/234548) | `World/fire` |
| **EpicWizard, "Cottage Door Handles - Assorted Opening, Rattling and Closing"** (freesound.org/people/EpicWizard/sounds/345312) | `World/door_locked` |
| **Ferdinger, "train_door_4.wav"** (freesound.org/people/Ferdinger/sounds/146205) | `World/airlock_shut` |
| **frankelmedico, "road flare ignite burns.wav"** (freesound.org/people/frankelmedico/sounds/348767) | `Items/battery_in`, `Items/flare_burn`, `Items/flare_strike` |
| **GamerGuy150, "scanner preview color.wav"** (freesound.org/people/GamerGuy150/sounds/424390) | `World/terminal_working` |
| **Gear-Richie, "phonedrop.mp3"** (freesound.org/people/Gear-Richie/sounds/197472) | `Items/land_concrete`, `Items/land_ice`, `Items/land_metal`, `Items/land_stone`, `World/drop` |
| **gevaroy, "002.wav"** (freesound.org/people/gevaroy/sounds/173559) | `World/glass_break` |
| **gevaroy, "003.wav"** (freesound.org/people/gevaroy/sounds/173558) | `World/glass_break` |
| **gevaroy, "006.wav"** (freesound.org/people/gevaroy/sounds/173576) | `World/glass_break` |
| **gevaroy, "008.wav"** (freesound.org/people/gevaroy/sounds/173580) | `World/glass_break` |
| **GiocoSound, "Footstep_Metal_1.wav"** (freesound.org/people/GiocoSound/sounds/421134) | `Drone/land`, `Player/land` |
| **GiocoSound, "Footstep_Metal_Crouch_1.wav"** (freesound.org/people/GiocoSound/sounds/421147) | `Drone/dead`, `Drone/land` |
| **GiocoSound, "SFX_Steps_Gravel_Run.wav"** (freesound.org/people/GiocoSound/sounds/401346) | `Items/land_gravel` |
| **guitarguy1985, "buzzer.wav"** (freesound.org/people/guitarguy1985/sounds/54047) | `World/shuttle_alarm` |
| **helenacm, "robust-door-closing.wav"** (freesound.org/people/helenacm/sounds/232988) | `World/airlock_shut`, `World/door` |
| **hintringer, "pressing a light toggle switch"** (freesound.org/people/hintringer/sounds/249931) | `World/switch` |
| **isteak, "Seagull single call"** (freesound.org/people/isteak/sounds/263786) | `Wildlife/gull` |
| **jaava73, "gate_1.wav"** (freesound.org/people/jaava73/sounds/54269) | `Ambience/groan` |
| **JarredGibb, "Extractor Fan 02.wav"** (freesound.org/people/JarredGibb/sounds/219488) | `Ambience/vent_close`, `Drone/fans` |
| **jeff25, "caisse-4.wav"** (freesound.org/people/jeff25/sounds/84446) | `Items/medkit_open`, `World/crate_open` |
| **joe_anderson22, "Microwave Beeps"** (freesound.org/people/joe_anderson22/sounds/389214) | `Drone/wake`, `Items/keycard_accept`, `Items/tracker_beep`, `Player/suit_alarm`, `World/terminal_beep`, `World/terminal_done` |
| **josepharaoh99, "Air Hiss"** (freesound.org/people/josepharaoh99/sounds/367125) | `Player/suit_leak`, `World/airlock_cycle`, `World/airlock_open`, `World/gas_burst` |
| **kennysvoice, "AK47 SFX.mp3"** (freesound.org/people/kennysvoice/sounds/351778) | `Weapons/rifle_bolt_close`, `Weapons/rifle_bolt_open`, `Weapons/carbine_muffled`, `Weapons/draw`, `Weapons/*_draw`, `Weapons/*_mag_in`, `Weapons/*_mag_out`, `Weapons/slide`, `Weapons/*_slide`, `World/ammo_take` |
| **KieranKeegan, "Landing_Forest_1.wav"** (freesound.org/people/KieranKeegan/sounds/422751) | `Items/land_grass` |
| **KieranKeegan, "Rachet click"** (freesound.org/people/KieranKeegan/sounds/418850) | `Drone/grip` |
| **KingBowser, "Compressors #2.ogg"** (freesound.org/people/KingBowser/sounds/253628) | `World/machine_pump` |
| **Kinoton, "Match Strike, 4x"** (freesound.org/people/Kinoton/sounds/415155) | `Items/flare_strike` |
| **klangfabrik, "autoslidingdoors01.aiff"** (freesound.org/people/klangfabrik/sounds/195905) | `World/airlock_open`, `World/airlock_shut` |
| **klangfabrik, "UTS-15 Shotgun with pump action 4takes.wav"** (freesound.org/people/klangfabrik/sounds/233044) | `Weapons/rifle_bolt_close`, `Weapons/rifle_bolt_open`, `Weapons/shotgun_pump_back`, `Weapons/shotgun_pump_forward` |
| **Kodack, "Punching a Door"** (freesound.org/people/Kodack/sounds/256857) | `World/door_bash` |
| **kvgarlic, "CricketFallEveningNov2011.wav"** (freesound.org/people/kvgarlic/sounds/134772) | `Wildlife/cricket` |
| **kyles, "door metal big heavy close kinda slam thud echo offmic.wav"** (freesound.org/people/kyles/sounds/406197) | `Ambience/distant_bang`, `World/ramp` |
| **ldezem, "Anvil - Lokomo 125 kg - Hammer on 3mm steel 1 time short v2"** (freesound.org/people/ldezem/sounds/386114) | `Weapons/impact_hard` |
| **ldezem, "Anvil - Lokomo 125 kg - Hammer on 3mm steel 1 time short"** (freesound.org/people/ldezem/sounds/386113) | `Weapons/impact_hard` |
| **ldezem, "Gas furnace - Ignition long"** (freesound.org/people/ldezem/sounds/386164) | `Weapons/flamethrower_flame_start` |
| **ldezem, "Gas furnace - Ignition tight"** (freesound.org/people/ldezem/sounds/386163) | `Weapons/flamethrower_flame_start` |
| **ldezem, "Gas furnace - Relaxed ignition"** (freesound.org/people/ldezem/sounds/386162) | `World/shuttle_launch` |
| **ldezem, "Hose - Coupler remove"** (freesound.org/people/ldezem/sounds/386182) | `Items/medkit_apply`, `Player/suit_sealed`, `World/airlock_drain`, `World/airlock_fill` |
| **ldezem, "Leg vise - Clang"** (freesound.org/people/ldezem/sounds/386196) | `World/airlock_cycle`, `World/airlock_fill`, `World/airlock_lever`, `World/breaker`, `World/ramp` |
| **ldezem, "Leg vise - Slide"** (freesound.org/people/ldezem/sounds/386195) | `Drone/fold`, `Weapons/rifle_bolt_close`, `Weapons/rifle_bolt_open`, `World/airlock_lever`, `World/breaker`, `World/door`, `World/ramp` |
| **ldezem, "Match - Lighting short"** (freesound.org/people/ldezem/sounds/386200) | `Items/flare_strike` |
| **ldezem, "Power hammer - Billeter Klunz 50kg - Exhaust vent end"** (freesound.org/people/ldezem/sounds/386355) | `World/airlock_cycle`, `World/airlock_drain`, `World/airlock_fill`, `World/airlock_open`, `World/airlock_shut`, `World/breaker`, `World/gas_burst` |
| **ldezem, "Ratchet - Stahlwille - Tighten 1 short"** (freesound.org/people/ldezem/sounds/386207) | `Drone/grip`, `Items/inspect`, `Weapons/draw`, `Weapons/*_draw`, `Weapons/*_mag_in`, `World/ammo_take`, `World/pickup` |
| **ldezem, "Ratchet - Vlc - Tighten 1 short"** (freesound.org/people/ldezem/sounds/386204) | `Drone/fold`, `Drone/grip`, `Items/keycard_accept`, `Weapons/rifle_bolt_close`, `Weapons/rifle_muffled`, `World/airlock_fill` |
| **ldezem, "Ratchet drill - Unbranded - Tighten"** (freesound.org/people/ldezem/sounds/386208) | `Drone/grip` |
| **ldezem, "Steel - Angle iron drop big"** (freesound.org/people/ldezem/sounds/386215) | `Weapons/impact_hard` |
| **ldezem, "Steel - Angle iron drop small"** (freesound.org/people/ldezem/sounds/386214) | `Drone/land` |
| **ldezem, "Steel - Chain drop"** (freesound.org/people/ldezem/sounds/386213) | `Drone/land`, `Player/death` |
| **ldezem, "Steel - Drop to forge"** (freesound.org/people/ldezem/sounds/386219) | `Drone/dead`, `Drone/land` |
| **ldezem, "Tool-case - Big Tool-case close"** (freesound.org/people/ldezem/sounds/386404) | `World/crate_close` |
| **ldezem, "Tool-case - Close short"** (freesound.org/people/ldezem/sounds/386403) | `Items/medkit_open`, `World/crate_close` |
| **ldezem, "Tool-case - Close"** (freesound.org/people/ldezem/sounds/386402) | `World/crate_close` |
| **ldezem, "Tool-case - Drawer open fast"** (freesound.org/people/ldezem/sounds/386406) | `Items/battery_in`, `Items/battery_out`, `Items/keycard_swipe`, `Weapons/holster`, `Weapons/*_holster` |
| **ldezem, "Torch - Ignition tool scratch"** (freesound.org/people/ldezem/sounds/386381) | `Weapons/flamethrower_flame_start` |
| **lensflare8642, "shotgun sounds"** (freesound.org/people/lensflare8642/sounds/145209) | `Weapons/shotgun_shell_in` |
| **leonelmail, "Spring Loaded Metal Door Creak Open Close 02"** (freesound.org/people/leonelmail/sounds/429130) | `Ambience/groan` |
| **lolamadeus, "Watermelon_Splat3.wav"** (freesound.org/people/lolamadeus/sounds/159663) | `Weapons/impact_flesh` |
| **Lunardrive, "Metal Door Slam_SoundSmith.wav"** (freesound.org/people/Lunardrive/sounds/48980) | `Ambience/distant_bang`, `World/door_slam` |
| **Marissrar, "Flashlight clicking.wav"** (freesound.org/people/Marissrar/sounds/366897) | `Items/dial`, `Player/torch_off`, `Player/torch_on` |
| **melarancida, "Goccia_02.wav"** (freesound.org/people/melarancida/sounds/47385) | `Ambience/drip` |
| **melarancida, "Goccia_05.wav"** (freesound.org/people/melarancida/sounds/47388) | `Ambience/drip` |
| **mephisto_egmont, "Metal Doors Close.wav"** (freesound.org/people/mephisto_egmont/sounds/369924) | `Ambience/distant_bang`, `World/door`, `World/door_slam` |
| **michorvath, "Click"** (freesound.org/people/michorvath/sounds/414763) | `Player/dose_note`, `World/lift_button` |
| **mickyman5000, "Factory_Crane_Bang.wav"** (freesound.org/people/mickyman5000/sounds/340632) | `Ambience/distant_bang`, `World/ramp` |
| **mickyman5000, "Factory_Crane_Roll_Long.wav"** (freesound.org/people/mickyman5000/sounds/340633) | `Drone/roll` |
| **mickyman5000, "Hand_Crane_On_Off_1.wav"** (freesound.org/people/mickyman5000/sounds/340709) | `World/breaker` |
| **mickyman5000, "JCB_Bucket_Rotating_3.wav"** (freesound.org/people/mickyman5000/sounds/340730) | `World/ramp` |
| **mickyman5000, "Laser_Machine_Lateral_Shift.wav"** (freesound.org/people/mickyman5000/sounds/340645) | `Drone/wake` |
| **mickyman5000, "Metallic_Barrel_Hits_Various_2.wav"** (freesound.org/people/mickyman5000/sounds/340533) | `Drone/knock`, `Items/land_metal` |
| **mickyman5000, "Ratchet_Triple_Click_Slow.wav"** (freesound.org/people/mickyman5000/sounds/340577) | `Drone/fold`, `Drone/grip`, `Weapons/rifle_bolt_open` |
| **mickyman5000, "Steel_Drum_Bangs.wav"** (freesound.org/people/mickyman5000/sounds/340498) | `World/door_bash`, `World/vent_thump` |
| **mickyman5000, "Steel_Sheet_Banging.wav"** (freesound.org/people/mickyman5000/sounds/340495) | `World/vent_thump` |
| **mickyman5000, "Surround_Sound_Speaker_Turn_On.wav"** (freesound.org/people/mickyman5000/sounds/340084) | `World/lift_button` |
| **MikaF, "breaking_small_window.wav"** (freesound.org/people/MikaF/sounds/163364) | `World/glass_break`, `World/glass_hit` |
| **mikemovies, "Old air conditioning unit"** (freesound.org/people/mikemovies/sounds/273620) | `Ambience/room_tone` |
| **mikemovies, "Old air conditioning unit"** (freesound.org/people/mikemovies/sounds/273620) | `World/machine_fan` |
| **mincedbeats, "Typewriter Button SLIDE 1A.wav"** (freesound.org/people/mincedbeats/sounds/433600) | `Items/battery_in`, `Items/medkit_apply`, `Items/medkit_open`, `World/crate_close`, `World/crate_open`, `World/transmission` |
| **mincedbeats, "Typewriter Button SLIDE 1B.wav"** (freesound.org/people/mincedbeats/sounds/433599) | `Items/inspect`, `Items/medkit_open`, `World/crate_close`, `World/crate_open`, `World/pickup`, `World/transmission` |
| **mincedbeats, "Typewriter Button SLIDE 2A.wav"** (freesound.org/people/mincedbeats/sounds/433598) | `Items/battery_out`, `Items/keycard_swipe` |
| **mincedbeats, "Typewriter Button SLIDE 2B.wav"** (freesound.org/people/mincedbeats/sounds/433597) | `Items/battery_out`, `Items/keycard_swipe` |
| **morganveilleux, "thump- cloth"** (freesound.org/people/morganveilleux/sounds/389999) | `Player/death` |
| **mrmccormack, "MrM_Gas_Steam_Escape.wav"** (freesound.org/people/mrmccormack/sounds/182359) | `World/airlock_drain`, `World/gas_burst` |
| **mrmccormack, "MrM_OldAutoFocus_Nikon2020.wav"** (freesound.org/people/mrmccormack/sounds/116608) | `Drone/fold`, `Drone/servo`, `Drone/wake` |
| **newagesoup, "MECH-KEYBOARD-01.wav"** (freesound.org/people/newagesoup/sounds/348239) | `Items/battery_in`, `Items/keycard_accept` |
| **newagesoup, "MECH-KEYBOARD-02.wav"** (freesound.org/people/newagesoup/sounds/348238) | `Items/battery_in` |
| **NHumphrey, "Handbrake On.wav"** (freesound.org/people/NHumphrey/sounds/200974) | `World/airlock_lever` |
| **NHumphrey, "Refridgerator hum.wav"** (freesound.org/people/NHumphrey/sounds/200979) | `World/machine_fridge` |
| **nicktermer, "small metal object fall"** (freesound.org/people/nicktermer/sounds/259553) | `Items/land_concrete` |
| **ninebilly, "Handbrake.wav"** (freesound.org/people/ninebilly/sounds/173007) | `World/airlock_lever` |
| **northern87, "Stone dropping to ground_northern87"** (freesound.org/people/northern87/sounds/369981) | `Items/land_stone`, `Weapons/impact_hard` |
| **OfItAll, "Gas Torch Burn"** (freesound.org/people/OfItAll/sounds/244230) | `Weapons/flame`, `Weapons/flamethrower_flame_start`, `World/engine_loop`, `World/geyser`, `World/shuttle_launch` |
| **olliehahn12, "Fire Place.aif"** (freesound.org/people/olliehahn12/sounds/264312) | `World/fire` |
| **opriema, "thud_me.wav"** (freesound.org/people/opriema/sounds/400188) | `Player/land`, `Player/struggle` |
| **Oscar de Ávila, "Depressurization of the brakes of a train.mp3"** (freesound.org/people/Oscar%20de%20%C3%81vila/sounds/140036) | `World/airlock_cycle`, `World/gas_burst` |
| **pagancow, "Zipper2.wav"** (freesound.org/people/pagancow/sounds/15414) | `Player/suit_up` |
| **pagancow, "Zipper3.wav"** (freesound.org/people/pagancow/sounds/15415) | `Player/suit_up` |
| **pengo_au, "steam_burst.wav"** (freesound.org/people/pengo_au/sounds/90143) | `Player/suit_leak` |
| **peridactyloptrix, "Kung Fu punch 1"** (freesound.org/people/peridactyloptrix/sounds/209392) | `Weapons/impact_flesh` |
| **peridactyloptrix, "Kung Fu punch 2"** (freesound.org/people/peridactyloptrix/sounds/209393) | `Weapons/impact_flesh` |
| **peridactyloptrix, "Kung Fu punch 3"** (freesound.org/people/peridactyloptrix/sounds/209490) | `Weapons/impact_flesh` |
| **peridactyloptrix, "Kung Fu punch 4"** (freesound.org/people/peridactyloptrix/sounds/209627) | `Weapons/impact_flesh` |
| **peridactyloptrix, "Kung Fu punch 5"** (freesound.org/people/peridactyloptrix/sounds/210897) | `Weapons/impact_flesh` |
| **Phil25, "Flat Button Clicks"** (freesound.org/people/Phil25/sounds/202909) | `Items/radio_close`, `Items/radio_knob`, `Items/radio_open` |
| **philberts, "ice_landing.wav"** (freesound.org/people/philberts/sounds/71510) | `Items/land_ice` |
| **Planet-Leader, "FireExtinguisher.wav"** (freesound.org/people/Planet-Leader/sounds/155516) | `Player/suit_leak` |
| **qubodup, "Clean Whoosh Sound"** (freesound.org/people/qubodup/sounds/60013) | `Items/flare_throw` |
| **qubodup, "metal_click_17.flac"** (freesound.org/people/qubodup/sounds/67605) | `Items/battery_in`, `Items/battery_out`, `World/switch` |
| **qubodup, "Plane Loop.flac"** (freesound.org/people/qubodup/sounds/184723) | `Music/drone`, `World/engine_loop`, `World/shuttle_launch` |
| **qubodup, "Slow Swosh 40"** (freesound.org/people/qubodup/sounds/60027) | `Items/flare_throw` |
| **qubodup, "Swipe Whoosh"** (freesound.org/people/qubodup/sounds/60007) | `Items/flare_throw` |
| **ReadeOnly, "! 2.wav"** (freesound.org/people/ReadeOnly/sounds/47598) | `Wildlife/finch` |
| **ReadeOnly, "''' 2.wav"** (freesound.org/people/ReadeOnly/sounds/47604) | `Wildlife/finch` |
| **ReadeOnly, "''' 4.wav"** (freesound.org/people/ReadeOnly/sounds/47606) | `Wildlife/finch` |
| **ReadeOnly, "''' 7.wav"** (freesound.org/people/ReadeOnly/sounds/47609) | `Wildlife/finch` |
| **ReadeOnly, "bobbiepeaches01.wav"** (freesound.org/people/ReadeOnly/sounds/85407) | `Wildlife/finch` |
| **ReadeOnly, "bobbiepeaches02.wav"** (freesound.org/people/ReadeOnly/sounds/85408) | `Wildlife/finch` |
| **Reitanna, "velcro2.wav"** (freesound.org/people/Reitanna/sounds/252256) | `Items/medkit_open` |
| **RutgerMuller, "Car Air Vent.wav"** (freesound.org/people/RutgerMuller/sounds/50901) | `Player/suit_air` |
| **RutgerMuller, "car electrical window 1 button opens.wav"** (freesound.org/people/RutgerMuller/sounds/50890) | `Drone/mast`, `Drone/wheels` |
| **RutgerMuller, "Range Hood Air.wav"** (freesound.org/people/RutgerMuller/sounds/50751) | `Ambience/vent` |
| **Ryding, "fotsteg i djupsnö 1.wav"** (freesound.org/people/Ryding/sounds/94322) | `Items/land_snow` |
| **Ryding, "Skinnjacka.wav"** (freesound.org/people/Ryding/sounds/97167) | `Player/struggle` |
| **Ryding, "Vårjacka.wav"** (freesound.org/people/Ryding/sounds/97171) | `Items/inspect`, `Player/death`, `Player/land`, `Player/step`, `Player/struggle`, `Player/suit_up`, `Weapons/draw`, `Weapons/*_draw`, `Weapons/holster`, `Weapons/*_holster`, `World/pickup` |
| **RytmenPinnen, "fire.wav"** (freesound.org/people/RytmenPinnen/sounds/87168) | `World/fire` |
| **sandome, "w_c_oo_06.wav"** (freesound.org/people/sandome/sounds/68326) | `Ambience/drip` |
| **sandome, "w_c_oo_07.wav"** (freesound.org/people/sandome/sounds/68327) | `Ambience/drip` |
| **sandome, "w_c_oo_08.wav"** (freesound.org/people/sandome/sounds/68328) | `Ambience/drip` |
| **simplen00b, "gen_off.wav"** (freesound.org/people/simplen00b/sounds/182328) | `Drone/dead` |
| **soundjoao, "Printer Startup.wav"** (freesound.org/people/soundjoao/sounds/331355) | `World/terminal_working` |
| **Soundscape_Leuphana, "20131203_Closing Locker _ZoomH2nXY.wav"** (freesound.org/people/Soundscape_Leuphana/sounds/209656) | `World/locker` |
| **stomachache, "brokenfridge.WAV"** (freesound.org/people/stomachache/sounds/45198) | `Ambience/buzz` |
| **Taberius, "hissing_gas - zischendes gas.wav"** (freesound.org/people/Taberius/sounds/327534) | `World/airlock_drain`, `World/airlock_fill`, `World/gas_burst`, `World/gas_leak`, `World/transmission` |
| **theneedle.tv, "sparkler_fuse_nm.wav"** (freesound.org/people/theneedle.tv/sounds/316682) | `World/spark` |
| **theshuggie, "Elevator.wav"** (freesound.org/people/theshuggie/sounds/371013) | `World/lift_chime` |
| **toiletrolltube, "110717_02 (3) seagull.wav"** (freesound.org/people/toiletrolltube/sounds/174892) | `Wildlife/gull` |
| **toiletrolltube, "110717_02 (4) seagull.wav"** (freesound.org/people/toiletrolltube/sounds/174899) | `Wildlife/gull` |
| **toiletrolltube, "110724_01 (5) seagull.wav"** (freesound.org/people/toiletrolltube/sounds/174898) | `Wildlife/gull` |
| **toiletrolltube, "110728_01 (9) seagull.wav"** (freesound.org/people/toiletrolltube/sounds/174895) | `Wildlife/gull` |
| **TurtleLG, "HighCrackingHammerGavel.WAV"** (freesound.org/people/TurtleLG/sounds/80447) | `Weapons/impact_hard` |
| **txirimiri, "Water sound"** (freesound.org/people/txirimiri/sounds/185769) | `Items/radio_close`, `Items/radio_open`, `Items/radio_static` |
| **TylerAM, "Thump; close.wav"** (freesound.org/people/TylerAM/sounds/389665) | `Player/struggle` |
| **wubitog, "Steam/hiss"** (freesound.org/people/wubitog/sounds/234782) | `Items/medkit_apply`, `Player/suit_sealed`, `World/airlock_open`, `World/airlock_shut` |
| **Yoyodaman234, "Close Waterfall 3"** (freesound.org/people/Yoyodaman234/sounds/348816) | `World/geyser` |
| **Yoyodaman234, "concrete footstep 1"** (freesound.org/people/Yoyodaman234/sounds/166509) | `Items/land_concrete`, `Player/land` |
| **Yoyodaman234, "dirt/gravel footstep 2"** (freesound.org/people/Yoyodaman234/sounds/166510) | `Items/land_dirt` |
| **Yoyodaman234, "dirt/gravel footstep 3"** (freesound.org/people/Yoyodaman234/sounds/223154) | `Items/land_dirt` |
| **Yoyodaman234, "Metal Shed Door Close 1"** (freesound.org/people/Yoyodaman234/sounds/334683) | `World/door` |
| **zehmx, "Cabinet door"** (freesound.org/people/zehmx/sounds/322862) | `World/crate_open`, `World/door`, `World/locker` |
| **zehmx, "Cabinet"** (freesound.org/people/zehmx/sounds/322859) | `World/locker` |

## Models

### The guns -- `Assets/Models/Weapons/`

Made for the game: each is built by its own script in `Assets/Models/Source/Weapons/`.

## Code

Dependencies are declared in `vcpkg.json` and their licences are the ones vcpkg records. All of them
are permissive. The one worth naming is **Opus** (BSD three-clause), which compresses voice: it is
the codec every voice application uses and there is no obligation beyond keeping the notice.

**libjuice** (MPL-2.0) was here and is gone. It did hole punching; the game now does its own, simpler
kind through the lobby server (ADR-067), so the only copyleft obligation in the project went with it.

## Everything else

Models, textures and all other assets in this repository are original to the project.

### Water -- `Assets/Audio/Ambience/shore/`, `Assets/Audio/World/splash/`, `Assets/Audio/Player/wade/`

From opengameart.org, made mono 48 kHz and levelled. The shore loop is the eight waves end to end, crossfaded, its end
crossfaded into its start. They replace the synthesised placeholders (whose designs are taken out of
`Assets/Data/Sounds`, so a bake does not bring them back).

| Recording | Licence | Used for |
|---|---|---|
| **jasinski, "Beach Ocean Waves"** (freesound.org/people/jasinski/sounds/18363), cut by qubodup (opengameart.org/node/11174) | CC0 | `Ambience/shore` |
| **transitking, "Water Waves"** (freesound.org/people/transitking/sounds/11505), cut by qubodup (opengameart.org/content/water-waves) | CC0 | `Ambience/shore` |
| **Peludo, "Water Splash and sand footsteps"** (opengameart.org/content/water-splash-and-sand-footsteps), splash1 and splash2 | CC0 (the author asks that games reference their itch.io page; the page gives no address -- find it before a release) | `World/splash` |
| **Blender Foundation, "Water Step Splashes (Yo Frankie!)"**, submitted by Lamoot (opengameart.org/content/water-step-splashes-yo-frankie) | **CC-BY 3.0: credit required** | `Player/wade` |

**The wading steps are CC-BY 3.0**: credit them with the others that need it -- "Wading steps: Blender Foundation (Yo
Frankie!), via opengameart.org, CC-BY 3.0".

### Swimming -- `Assets/Audio/Player/water_in/`, `Assets/Audio/Player/surface/`, `Assets/Audio/Player/swim_under/`, `Assets/Audio/Ambience/underwater/`

From opengameart.org, made mono 48 kHz, their silence before cut, and levelled. The strokes under the water are the single
bubbles taken down (low-passed); the murmur under the water is a bubble loop taken down further, its end crossfaded into its
start. They replace the synthesised placeholders (whose designs are taken out of `Assets/Data/Sounds`).

| Recording | Licence | Used for |
|---|---|---|
| **rubberduck, "40 CC0 water / splash / slime SFX"** (opengameart.org/content/40-cc0-water-splash-slime-sfx), splash_01, 04, 07 and 11 | CC0 | `Player/water_in` |
| the same, splash_06, 08, 14 and 15 | CC0 | `Player/surface` |
| the same, bubble_01 and bubble_02 | CC0 | `Player/swim_under` |
| **BMacZero (Brian MacIntosh), "bubble sound effects"** (opengameart.org/content/bubble-sound-effects), bubbles-single1, 2 and 3 | CC0 | `Player/swim_under` |
| the same, bubbles-loop2-amp | CC0 | `Ambience/underwater` |
