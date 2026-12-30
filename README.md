# Path Signals (OpenTTD style)

A mod (file name `SovietSignals.dll`) for **Workers & Resources: Soviet Republic** that replaces block and chain signals with path signals, the way OpenTTD does it. Two signals are enough for any junction:

| Button | Signal | Where |
|---|---|---|
| 1-WAY | **One-way path signal**: trains pass in one direction only | double track, in front of junctions |
| PATH | **Path signal**: controls trains from the front, trains from behind pass freely | platforms, passing loops |

A train reserves its whole way to the next place where it can stand without blocking others. Only then does the lamp turn green. Several trains can be in one junction at once if their ways do not touch.

**F8** shows the reserved track.

## Where to put signals

- Put a signal where a train may wait: in front of a junction, not in the middle of it.
- After a junction, leave room for your longest train before the next signal. If there is no room, trains skip that signal as a waiting place and reserve further.
- On single track, put signals only at the passing loops, one at each end of each loop track.
- A line without any signals follows the game's own rules.

## What happens to an existing save

Nothing needs to be rebuilt. One-way signals become one-way path signals, mixed signals become path signals. Old two-way signals keep controlling both directions, but by reserved path. The mod adds nothing to the save: remove it and the game's own signals are back.

## Install

You need the Steam version, build 26953348. With any other build the mod switches itself off and says so.

**Use one loading method.** If you use either launcher, skip the bundled `loader` folder, including `xinput9_1_0.dll`. When switching from a manual install, remove the `SovietSignals.dll` line from `mods.txt`. Keep any loader needed by other mods. If you previously copied this plugin into the launcher's local plugins folder, move that copy out before using the Workshop version.

**With [Soviet Mod Loader](https://steamcommunity.com/sharedfiles/filedetails/?id=3839893111)** subscribe to this item, open `SovietModLoader.exe`, enable `SovietSignals` under Plugins and launch the game. The launcher finds the Workshop files automatically.

**With [TesmioLoader](https://steamcommunity.com/sharedfiles/filedetails/?id=3773169177)** subscribe to the mod, open `tesmiolauncher.exe` and check `SovietSignals.dll` under **Plugins**. Click **Launch**. Nothing to copy. On Linux, set this as launch option in Steam (right click the game, Properties, General) and start the game as always:

```
WINEDLLOVERRIDES=xinput9_1_0=n,b bash -c 'IFS=; exec ${@/SovietRepublic?*.exe/SovietRepublic/tesmiolauncher.exe}' -- %command%
```

Not from the Workshop: put `SovietSignals.dll`, `SovietSignals.ini` and `media_soviet` into the loader's folder `plugins`.

**Manual installation without either launcher**

1. Close the game. Open its folder (Steam: right click, Manage, Browse local files).
2. From the Workshop item’s `plugins` folder (or the top level of the standalone ZIP), copy `SovietSignals.dll` and the folder `media_soviet` there.
3. **If you already have a `mods.txt`** (RepublicMP or Enhanced Maps): add a last line `SovietSignals.dll` to it. It has to come after `RepublicMP.dll`. Do not copy the loader.
   **If not:** also copy `xinput9_1_0.dll` and `mods.txt` from the folder `loader`.
4. Linux and Steam Deck only: in Steam right click the game, Properties, General, Launch options, and paste `WINEDLLOVERRIDES="xinput9_1_0=n,b" %command%`. Without it the mod does not start. All steps are in the [Linux guide](https://steamcommunity.com/sharedfiles/filedetails/?id=3865301722).

To remove a manual install, delete the line in `mods.txt`. `SovietSignals.log` in the game folder says what the mod did.

Settings are in `SovietSignals.ini` next to the DLL (optional):

```ini
[SovietSignals]
; Windows key code, 119 = F8, 0 = off
OverlayKey=119
; 1 = reserved track is shown from the start
ShowReserved=0
```

## Known limits

- Multiplayer (RepublicMP) is not tested. Both mods run together on one PC. All players would need the same version.
- Copy and paste of an area turns path signals into old two-way signals. Click them once with the PATH button.
- While a signal tool is active, the game still paints its old blocks.
- Tutorial maps and campaign maps with a running tutorial keep the game's signal buttons. The new rules still apply there.
- Metro keeps the game's own signal rules.
- More trains than a single line has room for will still block each other.

## Is the Workshop file built from this source?

You can check it. GitHub builds every [release](https://github.com/H-experience/SovietSignals/releases) from this source, and the release links to the build log, the checksums and a signed proof of origin. Compare the checksum of `SovietSignals.dll` from the `plugins` folder of the Workshop item with the one in the release of the same version. Or build it yourself: `./build.sh` with Zig 0.16.0 gives exactly the same file.

## Build and test

`./build.sh` needs [Zig](https://ziglang.org) 0.16.0. `tests/run.sh` runs the signal engine on made-up networks without the game and looks for collisions and stuck trains. `tools/lab.py` runs the real game invisibly, with a read-only copy of the game folder.

Not affiliated with 3Division or Hooded Horse. No game code or game files are included.
