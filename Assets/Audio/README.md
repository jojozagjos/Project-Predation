# Audio

Every sound in the game is a `.wav` file in this folder. Nothing is generated at run time.

Sounds are sorted by what makes them, one folder per category and one folder per sound inside it:

    Assets/Audio/
      Weapons/     shots, magazines, casings, impacts
      Player/      steps, landings, breath, pain
      World/       doors, lockers, crates, things picked up and dropped
      Items/       using what is in your hand: a medical kit, a battery, a keycard, a flare
      Nest/        a nest growing, its heart, cocoons
      Creature/    everything the creature does with its feet, lungs and throat
      Ambience/    the places themselves: loops for each kind of place, and things heard far off
      Weather/     what the sky does: wind, rain, gales, sandstorms, blizzards, thunder (recordings, CREDITS.md)
      UI/          the menus
      Intercom/    the ship's intercom: the recordings Assets/Data/intercom.json names
      Footsteps/   recorded steps, one set per surface (listed in Assets/Data/footsteps.json)

The game knows a sound by its category and name together -- `Creature/growl` is
`Assets/Audio/Creature/growl/` -- so two categories can each have a `hurt` and never be confused.

All of it is recordings but the menus, which are rendered from the designs in `Assets/Data/Sounds/UI.json`. Any
of it can be replaced without building anything.

## Replacing one

Put `.wav` files in the sound's folder. That is the whole procedure:

    Assets/Audio/Weapons/carbine_shot/carbine_01.wav
    Assets/Audio/Weapons/carbine_shot/carbine_02.wav
    Assets/Audio/Weapons/carbine_shot/carbine_03.wav

The game plays **every** wav in the folder and picks a
different one each time, which is the whole of how a sound stops repeating. An empty folder means that
sound is silent, and the log says which folder was empty.

A new sound is a new folder. Nothing has to be listed anywhere and nothing has to be rebuilt: the
folder is the registration, so somebody who does not build the game can still change its audio.

## Designed sounds

A sound can also be designed in `Assets/Data/Sounds/<Category>.json`, as a few layers -- noise, a tone, a voice, a
click -- each with its own envelope, pitch, filter and repeats. `sound_bake` in the console renders every one into
`Category/sound/sound_<take>.wav`; `sound_bake UI/click` does one. See `Engine/Audio/SoundDesign.h` for every field.

## What goes where

**Weapons**

| Folder | When it plays |
|---|---|
| `sidearm_shot`, `carbine_shot`, `rifle_shot`, `shotgun_shot` | A round leaves that weapon: `<weapon key>_shot`, from `weapons.json` |
| `sidearm_muffled`, `carbine_muffled`, `rifle_muffled` | The same with a suppressor on |
| `flame_start`, `flame` | The flamethrower lighting, and its burning for as long as it is held on (a loop) |
| `shot` | A round leaves a weapon with no folder of its own |
| `dry_fire` | The trigger pulled with nothing in the magazine and nothing to reload |
| `no_air` | The flamethrower's, where nothing burns |
| `mag_out`, `mag_in`, `slide`, `shell_in`, `bolt_open`, `bolt_close`, `pump_back`, `pump_forward` | Through a reload, and between shots, at the moments `reload_sounds` and `cycle_sounds` in `weapons.json` name |
| `draw`, `holster` | A weapon brought up, or put away |
| `casing` | The brass hitting the floor, a moment after each shot |
| `impact_hard`, `impact_flesh` | Where a round lands: on something solid, or in something alive |

**Player**

| Folder | When it plays |
|---|---|
| `step` | A footstep, where the surface has no recordings in `Footsteps` |
| `wade` | A step in water, louder the deeper it is (the ground's step fades under it); lower and softer, each stroke swimming at the surface, on its beat (with a splash) |
| `swim_under` | A stroke under the water: the water pushed past |
| `water_in` | Going into water until swimming: as hard as the body came down into it |
| `surface` | Your own head coming up out of the water: the water streaming off |
| `land` | Hitting the ground from a height |
| `hurt`, `death` | Anybody taking damage, and dying: in your own head when it is you |
| `out_of_breath` | After running until there is nothing left |
| `struggle` | Fighting a creature's grip |
| `torch_on`, `torch_off` | The torch switched |
| `dose_note` | The suit's dose meter, out in the light of a flaring sun |
| `suit_leak`, `suit_alarm`, `suit_sealed` | Air going out of a tear, the suit's warning, and a tear closed |
| `suit_up` | Getting into the suit |
| `heartbeat` | Badly hurt |

**World**

| Folder | When it plays |
|---|---|
| `door`, `door_locked` | A door swings; a locked one is tried |
| `door_bash`, `door_slam` | A creature throwing itself at a locked door, and the door giving way |
| `glass_break` | A window broken by a round or by something coming through it |
| `glass_hit` | A round on reinforced glass, which holds |
| `ice_crack`, `ice_break` | Thin ice cracking under a load, and giving way |
| `geyser` | A geyser: 4 s coming to the boil, 9 s blowing |
| `locker` | Somebody gets into or out of a locker |
| `pickup`, `drop` | An item taken, and something knocked about |
| `gas_leak`, `gas_burst` | Gas or air getting out of a pipe or a window (a loop), and a pipe bursting |
| `fire` | The nearest ground or wall burning (a loop) |
| `breaker`, `switch`, `spark` | The breaker box thrown, a switch, and wiring sparking |
| `airlock_open`, `airlock_shut`, `airlock_fill`, `airlock_drain`, `airlock_lever`, `airlock_cycle` | An airlock's doors, the air coming in and going out, its hand lever, and the ship's and shuttle's workings |
| `ramp` | A ramp going down or up |
| `engine_loop`, `shuttle_launch` | Engines running (a loop), and the shuttle leaving |
| `terminal_beep`, `terminal_working`, `terminal_done`, `terminal_dead` | A terminal: a key, busy, finished, and refusing |
| `transmission`, `shuttle_alarm` | A message coming in, and the shuttle's warning |
| `vent_thump` | Something in the vents |
| `lift_button`, `lift_chime` | An elevator called or sent, and arriving |
| `crate_open`, `ammo_take`, `crate_close` | An ammunition crate opened and drawn from, and its lid falling shut |

**Items**

| Folder | When it plays |
|---|---|
| `medkit_open`, `medkit_apply` | A medical kit opened, and put to use |
| `battery_out`, `battery_in` | The old cell out of the torch, and the new one in |
| `keycard_swipe`, `keycard_accept` | A keycard swiped, and a locked door accepting it |
| `flare_strike`, `flare_throw` | A flare struck, and thrown |
| `flare_burn` | A thrown flare burning where it lies, looping until it is spent |
| `inspect` | A sample container turned over in the hands |
| `button`, `dial` | A key or a dial on something held: the trackers, the direction finder, the circuit tester |
| `radio_knob` | The radio's knob, turned on or to another channel |
| `radio_open`, `radio_close` | Somebody's voice coming in over the radio, and going |
| `radio_static` | Under a voice on the radio (a loop), louder the weaker it comes in |
| `land_<surface>` | Anything loose hitting the ground: one set for each surface in `Assets/Data/footsteps.json`, louder the harder it lands, lower the heavier it is |

**Drone**

| Folder | When it plays |
|---|---|
| `wheels`, `roll` | Driving: its motors, and its tyres on the ground, both following its speed |
| `fans` | Swimming, following how hard it pushes |
| `mast` | Its camera turning |
| `servo`, `fold` | Its legs moving to another way of going; folding up |
| `grip` | Each foot taking hold of a wall |
| `knock`, `land` | Driven into something; coming down from a leap |
| `wake`, `dead` | Starting up in its dock, and destroyed |

**Nest**

| Folder | When it plays |
|---|---|
| `grow` | A nest taking hold somewhere |
| `heartbeat` | The nest's heart, beating, from where it hangs |
| `heart_hurt`, `heart_burst` | The heart shot, and the heart destroyed |
| `cocoon_wrap`, `cocoon_cut` | Somebody wrapped up at a nest; somebody cut free |

**Creature**

| Folder | When it plays |
|---|---|
| `step_light`, `step_heavy` | Each foot as it comes down, heavy for anything over 170 kg |
| `climb` | Claws on a wall or a ceiling |
| `breath` | Every few seconds while alive and not playing dead; quicker after running |
| `growl` | Now and then while it means somebody harm |
| `chitter` | Now and then while it is looking into something, or wandering |
| `call` | Rearing up to call the others |
| `warning` | Rearing up to warn somebody off its ground |
| `swipe`, `bite`, `lunge`, `grab` | Each blow, as it starts |
| `hurt`, `death` | Wounded, and killed |

A small creature is played higher and a large one lower, from the same files.

**Ambience**

The loops are faded in and out by where you are, measured a few times a second:

| Folder | Heard |
|---|---|
| `room_tone`, `vent` | Indoors: the hum of the place and the air in its ducts |
| `vent_close` | Inside a vent or the crawlspace, where the fan is right there |
| `nest` | Near a nest, before you see it |
| `shore` | Near open water: the surf, or a lake lapping (a recording: Docs/CREDITS.md) |
| `flood_lap` | In or just over the water standing in a flooded building, lapping round the room |
| `underwater` | With your head under water: its low murmur |
| `buzz` | The nearest failing or flickering lamp, from where it hangs, stuttering with its light |
| `groan`, `drip`, `distant_bang` | Now and then, somewhere out of sight: a building's noises indoors (water dripping only where it is wet), only something falling far off outside |

`audio.ambience` sets how loud all of it is, and the weather too.

**Weather**

Recordings, not designs (their sources are in Docs/CREDITS.md). Faded in by the site's weather and wind, and heard
through a roof or the shuttle's hull muffled -- but for the rain on that roof or hull itself:

| Folder | Heard |
|---|---|
| `wind` | Outside, as hard as it blows, gusting; a breath of it indoors |
| `gale` | Outside in a strong wind |
| `rain`, `rain_heavy` | Outside in rain, the one giving way to the other as it gets heavier |
| `rain_roof` | Under a roof in rain: the rain on it |
| `rain_cabin` | In the shuttle in rain: the rain on its hull |
| `sandstorm` | Outside in dust and sandstorms |
| `blizzard` | Outside in heavy snow and blizzards |
| `thunder`, `thunder_near` | After each flash of lightning, as long after as the sound takes to come: a long roll from far off, a crack close by |

**UI**

| Folder | When it plays |
|---|---|
| `hover`, `click`, `back`, `confirm` | The front end |

## Format

Mono or stereo `.wav`, 8, 16, 24 or 32 bit PCM or 32 bit float, any sample rate -- it is resampled on
load and downmixed to mono, because the mixer positions a sound in the world and a stereo file has
already decided something that is not its business.

Trailing silence is trimmed automatically. Packs usually carry some, and it delays every sound queued
behind it by however long it is.

## Loudness

Recordings are best left with their natural dynamics rather than normalised hard. The mixer leaves
headroom and has a limiter on its output, which turns the whole mix down for a moment when something
very loud happens -- it never bends the waveform -- so a gunshot can be a gunshot without the footsteps
having to be shouted.

## Licensing

Anything added here has to be cleared for use and recorded in `Docs/CREDITS.md`. A sound with no licence
file is not cleared, whatever the page it came from said.
