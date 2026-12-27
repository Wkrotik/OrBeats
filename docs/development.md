# Development

| Folder | Content |
|---|---|
| `app/` | The PS4 app: `core/` (converter, song list, setup, downloads), `ui/` (screens), `ps4/` (system and packaging), `host/` (the same app as a command-line tool), `tests/` |
| `plugin/` | The GoldHEN plugin that Beat Saber loads: adds the songs and their tab, shows ScoreSaber scores, skips the health warning, hides the shop banner. `mods/` plays maps that need mods, and `addons/` has the Mods page, custom models, the camera for the TV and replays. |
| `tools/` | `convert-model.py` turns PC sabers, stages and characters into files for the plugin |
| `docs/` | [Map support](maps.md) and [notes about porting mods](mod-research.md) |

## Build

You need Linux with clang, lld, llvm, make, curl, zstd and Python 3. `./setup-tools.sh` downloads the rest into `.tools`: the OpenOrbis toolkit, the
GoldHEN plugin SDK, mbedTLS and the OpenSSL 1.1 libraries that the toolkit's package tool needs. It doesn't install anything on your system.

```sh
./setup-tools.sh          # once
make -C app pkg           # plugin and app -> app/build/OrBeats-<version>.pkg
make -C app host          # app/build/host/orbtool, with memory checks
```

`make pkg` also writes `release-manifest.json`. A release needs three files under the tag `v<version>`: the package, `orbeats.prx` and this
manifest. The app looks for newer versions there and checks the plugin's checksum before it installs it.

The pictures come from `icon.svg`: run `app/assets/generate.py` and `plugin/generate_logo.py` after changing it.

## Test

The tests need `pytest`; `compare_media.py` also needs Pillow, NumPy and FFmpeg.

| Command | What it checks |
|---|---|
| `make -C plugin check` | The plugin's code with stand-ins for the game and the system, and the finished plugin file started the way GoldHEN does it, next to other plugins. The add-ons run in a small stand-in for the game. |
| `pytest app/tests/test_app.py` | Setup, settings, installing and removing on a pretend console, read back with the plugin's own code. `ORBEATS_ONLINE=1` adds the screens and BeatSaver. |
| `app/tests/record.py <maps>` | Every map converts exactly as recorded in `converted.json`, and its badge says the same |
| `app/tests/compare_builds.sh <maps>` | The PS4 build converts every map like the build for this computer |
| `app/tests/compare_media.py <maps>` | Covers and preview clips against Pillow and FFmpeg |
| `app/tests/run_ps4_program.cpp` | Starts the finished PS4 program on this computer and presses buttons |

BeatSaver maps and game files can't be part of the repository. `test_app.py` uses `app/tests/sample-map`, which was made for this project; the
others take a folder of unpacked maps. Nothing needs game files. One test is skipped without `private/game-names.txt`, which git ignores: a list of
the game's classes, fields and methods, which has every name that the add-ons look up.

None of this proves that something works on a PS4. Say in a pull request what you tested on a console and what you didn't.

## The song file

`app/core/bundle.cpp` writes each song as a Unity asset bundle with the same structure as the game's own songs: the music, the charts as compressed
JSON, and one object of the game's type `BeatmapLevelDataSO` that connects them. The file also describes each of its types. Unity compares these
descriptions with its own, so they are written out in the code exactly as Beat Saber 2.04 has them. A game update can change them.

## On the console

Close Beat Saber before you change any of its files.

| Path | Content |
|---|---|
| `/data/GoldHEN/plugins/orbeats.prx` | The plugin, listed for `CUSA12878` in `/data/GoldHEN/plugins.ini` |
| `/data/GoldHEN/AFR/CUSA12878/settings.json` | The switches the plugin reads when the game starts |
| `…/CUSA12878/log.txt`, `log-previous.txt` | The plugin's log, one per start of the game |
| `/data/bsmods/` | Models, camera files and replays, and what is chosen on the Mods page |
| `…/CUSA12878/start-times.txt`, `mods-log.txt` | How long each start took, and the log of the mods |
| `…/CUSA12878/additive/library.bin` | The song list, always written last. The game opens a song only if its size and checksum match the list. |
| `…/CUSA12878/additive/packs.bin`, `packs/` | The packs next to "all songs", and their pictures |
| `…/CUSA12878/additive/` | One bundle, cover, preview and ScoreSaber identity per song |
| `/data/orbeats/` | The app's log, settings, playlists, badge results, what it knows about new versions, and the plugin before the last update |

## Rules

- The app and the plugin share the version in `VERSION`: the last number goes up for fixes, the middle one for new features. Changes get an entry in
  `plugin/CHANGELOG.md` or `app/CHANGELOG.md`.
- A change in behaviour comes with a test.
- Never commit game files, songs, console backups or personal data.
