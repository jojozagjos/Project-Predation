# Open issues (from your notes, 2026-11-30)

Every point from your latest message, so none is missed. Each is ticked off here (with its FIX number) as it is done.

| # | What you saw | State |
|---|---|---|
| 1 | The build failed linking `PredationTests.exe` while the dev zip was being made (image 209) | Not a code problem: the test program was running (my test pass) and Windows would not let the linker overwrite it. |
| 2 | The model editor renders nothing | Done (FIX 827): the testing area round the world's middle was hidden whenever the world's eye was far from it, and the editor's model stands there. |
| 3 | The menu: no lobby list, only joining by typing a code | Done (FIX 818): the list is gone -- a code, or on the same network the host's address, typed in. The game no longer announces itself on the network. |
| 4 | The screens (briefing, terminal) should be the same for everybody | Done (FIX 839): the pages were already shared; what turns on them (the planet, the site model, STORES and REFIT) now turns by the shared clock, the same on every screen. If you saw some other difference, tell me which screen. |
| 5 | Leaving the outpost: the cutscene laggy, and for the others the landing gear lagged behind the ship | Gear done (FIX 840): it was placed a frame behind the ship. The lag I could not reproduce: host and client both ran the take-off at about 150 fps here. If it happens again, a perf_report during it would show what is slow. |
| 6 | Put aboard the ship (the map loading), the others lost all game audio (open-mic proximity chat on) | Most likely the same as 28 (FIX 820): a bad sample in the mix silenced everything for good; now kept out and cleared. |
| 7 | A lobby called "Kitchen" on the network tab: is the game safe? | Explained and fixed (FIX 817): "Kitchen" was our own automated test, which announced a made-up lobby to the whole network while it ran on this machine. It now only answers whoever asks it, and the game no longer lists network games at all. |
| 8 | Lag going round the planet while the briefing played (image 210: "Update: orders" 9 ms) | Done (FIX 815): the new globe worked out its noise for every point each redraw; its surface is now worked out once per world. |
| 9 | During the landing the players cannot hear each other's mics | Done (FIX 821): flying, where the others sit arrived late and put them far behind the shuttle; seated together they are heard beside you. |
| 10 | The markers spawn oddly (image 211), and packing one up says "a marker is wanted" (image 212) | Done (FIX 825, 826): packing up a planted marker no longer says one is wanted; the markers in the crate are held there until taken. |
| 11 | Leaving the planet: the planet sometimes not behind you, flying out to the side of it | Done (FIX 841): the ship's attitude froze while the crew was down at the site and the ship went on round its orbit; coming back up it turned from the old one slowly, the world off to one side. Now put straight where it should be. (In a test_site, with no campaign, the world is always behind you.) |
| 12 | The briefing should be started by the players, not start by itself | Done (FIX 819): orders in, the navigation console says "Play briefing"; anybody starts it. |
| 13 | After several `test_site`s in a row the other client cannot see mined materials, open doors, etc. | Done (FIX 837, 838): two causes. The same site built again on the host was not built again on the others' machines, so every door and item after meant a different one on each; and doors and items were numbered in one byte, so past 255 (this site has 260 doors) they pointed at the wrong ones. |
| 14 | With several torches on, the other players glow (every torch lights every player) | Done (FIX 822): the others' torches lit their own arms and chest from a hand in front of them; out past their hands now, small. |
| 15 | Bring back real windows: see through the existing ones, no fake windows | Done (FIX 831): the panes are glass again; you can see into the rooms and out of them. |
| 16 | A cave generated against the facility: rock teeth along its wall (image 213) | Done (FIX 816): the cave's rock where it meets a mine's doorway was laid above the ground too. |
| 17 | Windows under water are still perfectly clear | Done (FIX 832): the sea through a window is lost in murk with distance; the pale band at the top of the windows was the cloud deck, drawn through them -- not any more. |
| 18 | The code: written down next to the terminal where they left it | Done (FIX 824): a sticky note on the terminal's bench saying where the code was left (room, floor, building); the objective says only to look round the terminal. |
| 19 | Left the code terminal, and the others think I'm still at it | Done (FIX 823): the host lets go of a device for anybody who has walked away from it. |
| 20 | Climbing down a ladder into the water: can't equip anything under water after | Done (FIX 833): leaving a ladder into the water left the hands "on the ladder" for good; now let go of as anywhere else. |
| 21 | The drones under water: never thought about | Done (FIX 835): under water the drone swims -- where you look, jump up, crouch down -- instead of sinking and crawling the bottom. |
| 22 | A leviathan that can't reach you swims back and forth: it should swim off and wait | Done (FIX 834): two rushes that get nowhere near you and it gives you up there, draws off into the murk and waits until you move where it can reach. |
| 23 | The water: at a point between in and out you can see through it (image 214) | Done (FIX 836): half under at the surface, what is under the water's line now has the water's colour and murk, as wholly under. (Your image 214 is not here to compare: worth a look.) |
| 24 | Players should hear the others while they are drones | Done (FIX 821): dead and flying a drone, your mic is open and you are heard from the drone. |
| 25 | Waterfalls drawn wrong in the torch's beam (images 215, 216) | Done (FIX 828): ice, white water and frozen falls lit by the torch like everything else. |
| 26 | The flat 2D snow particles: get rid of them | Done (FIX 829): no flat flakes; snow is only the snow in the air. |
| 27 | A window snowed up outside is still clear from inside (image 217) | Done (FIX 830): a window under drifted snow outside is wall, from inside too. |
| 28 | Every player's audio randomly cuts out completely (not only when the map loads) | Guarded (FIX 820): one sample that was not a number -- from a microphone, or a sound placed where it could not be -- stayed in the reverb for good and silenced everything. Now kept out everywhere, and caught and cleared at once if it ever gets in. (I could not make it happen here, so this is the likely cause, not a proven one.) |
