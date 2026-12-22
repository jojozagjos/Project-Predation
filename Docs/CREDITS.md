# Credits and third-party content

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

These replace the JDSherbert Footstep Foley pack, whose terms were never confirmed. The synthesised
footstep is still in `Assets/Data/Sounds/Player.json` as `step`, for when no clips load.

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
| **SpaceJoe, "Sniffing Dog 1.wav"** (freesound.org/people/SpaceJoe/sounds/483039) | `sniff` |
| **esperri, "Dog Sniffing.wav"** (freesound.org/people/esperri/sounds/118965) | `sniff` |
| **21100375, "Dog Sniffing.wav"** (freesound.org/people/21100375/sounds/593133) | `sniff` |
| **Sclolex, "ZombieEatingFlesh.wav"** (freesound.org/people/Sclolex/sounds/236331) | `eat` |
| **Breviceps, "Zombies eating"** (freesound.org/people/Breviceps/sounds/448089) | `eat` |
| **ProductionNow, "Eating Juicy Meat.wav"** (freesound.org/people/ProductionNow/sounds/234237) | `eat` |
| **Marvin_Chiriguaya, "Monster scream"** (freesound.org/people/Marvin_Chiriguaya/sounds/705784) | `rage` |
| **giddster, "Monster scream 4"** (freesound.org/people/giddster/sounds/416053) | `rage` |
| **Unaxete, "Forest Monster Scream1"** (freesound.org/people/Unaxete/sounds/259281) | `rage` |
| **TheBuilder15, "Beast Roar"** (freesound.org/people/TheBuilder15/sounds/418394) | `roar` |
| **rsmck, "Roaring Beast"** (freesound.org/people/rsmck/sounds/687315) | `roar` |
| **aarontheonly, "Roar6.wav"** (freesound.org/people/aarontheonly/sounds/614012) | `roar` |
| **marlonnnnnn, "Abomination Monster Vocalizations"** (freesound.org/people/marlonnnnnn/sounds/830859) | `mutter` |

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
