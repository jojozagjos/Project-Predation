# Scripts

Every helper the project has. Nothing here is required to build the game — they are the shortest
way to do the things you do over and over.

Windows only, for now. The folder keeps its platform name because the game is meant to run on other
desktops eventually, and when that work starts it gets a folder beside this one.

## Windows

| Script | What it does |
|---|---|
| `Play.cmd` | Builds if anything changed, then starts the game. The one to double-click. |
| `build.cmd [preset] [target]` | Configures if needed, then builds. Default preset `windows-debug`. Waits if another build is running. |
| `test.cmd [preset]` | Runs the unit tests through CTest. |
| `package.cmd [preset]` | Lays out a folder and zips it. With no preset it does two: the shipping build as `ProjectPredation.zip`, and `windows-relwithdebinfo` as `ProjectPredation-dev.zip`, which keeps the console and the debug tools. |
| `clean.cmd [all]` | Clears vcpkg working trees. `all` also deletes every preset's compiled output, keeping the shared dependency tree. |
| `vsenv.cmd` | Finds MSVC through `vswhere` and sets up the x64 environment. The others call it; you do not. |


## Blender/Suit

What the crew suit is made with. In order, from the full model to the game's own file:

| Script | What it does |
|---|---|
| `suitlib.py` `build_body.py` `build_gear.py` `surface.py` | The full-detail suit, built inside Blender. |
| `game.py` | The light copy for the game: its skeleton, texture layout and export. |
| `build_options.py` `build_clothes.py` `export_options.py` | The suit locker's other parts and the work clothes, exported without touching `suit.blend`. |
| `gloves.py` `cuffs.py` `stripe.py` | The hands, their cuffs and the helmet's band, put straight into `suit.psuit` after an export. |

## The window-holding preamble

Every `.cmd` here but `vsenv.cmd` starts with the same lines. They are worth explaining once.

When Explorer runs a double-clicked script it starts `cmd /c`, and `/c` closes the window the
instant the script finishes. Everything the script printed goes with it, so a run that worked and
a run that failed look exactly the same from the outside: a flash, then nothing. The preamble
notices that case and runs the script again under a shell that waits for a key.

It tells the two cases apart by looking at `%cmdcmdline%`, the command line of the shell the script
is running under. A double-clicked script is named on it; a script typed at a prompt that was
already open is not, because that shell was started for the person, not for this file. The match is
on the file name rather than the full path on purpose: Explorer does not always hand over the same
spelling of a path that the script sees for itself, and a missed pause is a window that vanishes.

It calls `find.exe` by its full path under `%SystemRoot%`. If you have Git or MSYS on your PATH,
the bare name `find` can resolve to the Unix `find` instead, which does not understand `/i` and
fails — and a failed test here means the window closes without pausing, which is exactly the
problem this code exists to prevent.

`PRED_NO_PAUSE=1` turns the behaviour off, which is what you want from a build server. Pausing when
it was not needed costs nothing — with no console to read a key from, `pause` returns at once.

## Line endings

`.gitattributes` checks the `.cmd` files out with CRLF line endings. This is not cosmetic: `cmd.exe`
seeks through a batch file by byte offset, and `goto` in a file with bare LF endings can land in the
wrong place. If you edit these with a tool that rewrites line endings, check them afterwards.

## Two builds

`windows-debug`, `windows-relwithdebinfo` and `windows-release` are developer builds: the model
editor is on the title screen and its commands are in the console. `windows-shipping` is what other
people get — same code, `PRED_DEV_TOOLS=OFF`, no way in to any of that.

They are separate folders under `build/` on purpose. The developer tools are a cached CMake
variable, so building a shipping exe inside a developer folder used to leave that folder without
its tools, silently, until somebody noticed a missing button.

To tell them apart at a glance: the developer build says "developer build" beside the byline on the
title screen, and both say which they are in the first line of the log.

## Where the dependencies live

All presets share one vcpkg tree at `build/vcpkg_installed`, set by `VCPKG_INSTALLED_DIR` in the
base presets. vcpkg's default is one tree per build folder, which on this project was 3.1 GB each
and identical every time. Sharing is safe because a triplet's tree already holds both the debug and
the release libraries.
