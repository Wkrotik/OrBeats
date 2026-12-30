# Development

| Folder | Content |
|---|---|
| `app/` | The PS4 app: `core/` (what it does, without screens), `ui/` (screens), `ps4/` (system and packaging), `host/` (the same app as a command-line tool), `tests/` |
| `plugin/` | The GoldHEN plugin that Beat Saber loads: finds, checks and starts the mods, keeps their options and writes the logs. By itself it changes nothing in the game |
| `docs/` | [Map support](maps.md) and [notes about porting mods](mod-research.md) |

## Build

You need Linux with clang 19 or newer (the mods use `#embed`), lld, llvm, make, curl, zstd and Python 3. `./setup-tools.sh` downloads the rest into `.tools`: the OpenOrbis toolkit, the
GoldHEN plugin SDK, mbedTLS and the OpenSSL 1.1 libraries that the toolkit's package tool needs. It doesn't install anything on your system.

```sh
./setup-tools.sh          # once
make -C app pkg           # plugin and app -> app/build/OrBeats-<version>.pkg
make -C app host          # app/build/host/orbtool, with memory checks
```

`make pkg` also writes `release-manifest.json`. A [combined release](independent-updates.md) needs three files under the tag `v<version>`: the package, `orbeats.prx` and this
manifest. The app looks for newer versions there and checks the plugin's checksum before it installs it.

The pictures come from `icon.svg`: run `app/assets/generate.py` and `plugin/generate_logo.py` after changing it.

## Test

Clone [orbeats-mods](https://github.com/Wkrotik/orbeats-mods) beside this checkout for the plugin simulation and map engine tests. Build the host app before running them. The tests need `pytest`; `compare_media.py` also needs Pillow, NumPy and FFmpeg.

| Command | What it checks |
|---|---|
| `make -C plugin check` | The plugin's code with stand-ins for the game and the system, and the finished plugin file started the way GoldHEN does it, next to other plugins. The add-ons run in a small stand-in for the game. |
| `pytest app/tests/test_app.py` | Setup, settings, installing and removing on a pretend console, read back with the plugin's own code. `ORBEATS_ONLINE=1` adds the screens and BeatSaver. |
| `app/tests/record.py <maps>` | Every map converts exactly as recorded in `converted.json`, and its badge says the same |
| `app/tests/compare_builds.sh <maps>` | The PS4 build converts every map like the build for this computer |
| `app/tests/compare_media.py <maps>` | Covers and preview clips against Pillow and FFmpeg |
| `app/tests/run_ps4_program.cpp` | Starts the finished PS4 program on this computer and presses buttons |
| `app/tests/install_package.sh` | The PS4 code that gives an update to the console's installer, against a stand-in that accepts, holds an old task, refuses or fails |

BeatSaver maps and game files can't be part of the repository. `test_app.py` uses `app/tests/sample-map`, which was made for this project; the
others take a folder of unpacked maps. Nothing needs game files. One test is skipped without `private/game-names.txt`, which git ignores: a list of
the game's classes, fields and methods, which has every name that the add-ons look up.

None of this proves that something works on a PS4. Say in a pull request what you tested on a console and what you didn't.

## The song file

`app/core/bundle.cpp` writes each song as a Unity asset bundle with the same structure as the game's own songs: the music, the charts as compressed
JSON, and one object of the game's type `BeatmapLevelDataSO` that connects them. The file also describes each of its types. Unity compares these
descriptions with its own, so they are written out in the code exactly as Beat Saber 2.04 has them. A game update can change them.

## How the app is divided

`core/` knows nothing of `ui/`, and only `platform.h` knows the PS4. Each part has one job:

| Files in `app/core/` | Job |
|---|---|
| `beatsaver`, `beatmods`, on top of `http` | What the websites offer |
| `check`, `rules` | Whether a map plays fully, with changes or not at all |
| `importer`, `charts`, `adapt`, `audio`, `clock`, `bundle` | Maps to song files |
| `model`, `model_unity`, `model_vrm`, `model_preset`, `image` | PC models to `.bsm` files |
| `unity`, `unity_motion`, `unity_particles` | Unity's files, and the animations and particles in them |
| `library`, `playlists`, `models` | What is installed |
| `setup`, `home` | The plugin and its updates, and the one folder with everything in it |
| `former_parts`, `map_mods` | Mods that were part of the plugin before 0.11.0, and the ones that maps can need |
| `mods`, `plugin_list` | Mods from the mod repository, and GoldHEN's list of plugins |
| `map_stages`, `chosen_models` | The stages that maps ask for, and the models that are in use |
| `pictures` | Loads as little of a picture as is needed and keeps a small copy |
| `settings` | Switches |

In `ui/`, `app` is only the shell with the four sections. Each section is a `Page` of its own, and `kit` has what they share: background work, pictures,
messages, menus, grids and lists of options. A new section is a new `Page`. `loaders` asks for the mod that songs, models or options need. Whatever a player sees in the game belongs in a mod
of the [mod repository](https://github.com/Wkrotik/orbeats-mods), also songs, models and the page with the options. The plugin's and the app's tests
need that repository next to this one, as `orbeats-mods`.

## Separate mods

A mod is a small GoldHEN plugin of its own, so it can be made, updated and removed without OrBeats. `plugin/include/orbeats_mod.h` is everything it needs, with
an example at the top. The app downloads it to `mods/` and adds it to `plugins.ini`; GoldHEN loads it; `plugin/addons/installed.c` finds it by the name it
exports, starts it on the game's thread before the first menu, and keeps its options (`ORB_SWITCH`, `ORB_CHOICE`, `ORB_NUMBER`, `ORB_COLOR`, up to 32 for each mod). The mod Mod Settings shows them.

- Hooks are written only when `start()` has returned true. A mod that doesn't fit the game changes nothing, and the player is told.
- Mods can hook the same function: the newer hook gets the older one as its original.
- `struct orb_api` only grows at its end. Anything else is a new `ORB_MOD_SYMBOL`.
- The app reads `index.json` in the [mod repository](https://github.com/Wkrotik/orbeats-mods), checks every file against its SHA-256, and doesn't offer mods that need a
  newer OrBeats. `ORBEATS_MOD_SOURCE` points the command-line tool to a folder instead.

## On the console

Close Beat Saber before you change any of its files. `plugin/include/folders.h` has all paths, for the plugin and the app.

| In `/data/orbeats/` | Content |
|---|---|
| `orbeats.prx` | The plugin, listed for `CUSA12878` in `/data/GoldHEN/plugins.ini`. `previous-orbeats.prx` is the one before the last update. |
| `settings.json` | Only on consoles that had OrBeats before 0.23.0: read once to see which parts were on |
| `songs/`, `playlists/` | Installed songs and their list, and your playlists as `.bplist` files |
| `models/sabers`, `models/stages`, `models/characters`, `models/notes` | `.bsm` files, each with a picture and an `.info` file when it comes from BeatMods |
| `mods/` | Separate mods: the plugin, its facts and its picture |
| `camera/`, `replays/` | Views for the TV, and recorded songs |
| `chosen/` | The chosen models, cameras and view of replays, and the options of separate mods |
| `cache/` | Small copies of pictures, at most 100 MB |
| `logs/` | `app.txt`, `game.txt`, `mods.txt`, `start-times.txt`, `crash.txt` (where the game crashed the last time; `plugin/name_crash.py` adds the names), and the one before of the first two |
| Other files | What the app remembers: badge results, pictures of packs, news about versions |

Up to 0.8 these files were in `/data/GoldHEN/AFR/CUSA12878`, `/data/GoldHEN/plugins` and `/data/bsmods`. `home.cpp` moves them.

## Rules

- The app and the plugin share the version in `VERSION`: the last number goes up for fixes, the middle one for new features. Changes get an entry in
  `plugin/CHANGELOG.md` or `app/CHANGELOG.md`.
- A change in behaviour comes with a test.
- Never commit game files, songs, console backups or personal data.
