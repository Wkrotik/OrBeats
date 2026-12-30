# Quest 1.40.8_7379 → OrBeats 0.23.0

[Listing](https://mods.bsquest.xyz/1.40.8_7379/) · [97 release tags and initial license checks](quest-1.40.8_7379.csv). The CSV is a research inventory, **not** an installation manifest. Quest core is a dependency set for that game and loader, not a popularity ranking. PS4 game 2.04 cannot execute Android ARM64 `.qmod` libraries. Do not add the Quest URL as a Manager repository.

## Core decisions

| Quest entry | PS4 decision |
|---|---|
| SongCore | Adapted capability name matching from 1.1.24 and, since 0.22.0, its CustomJSONData level details parser, compiled from source at `851cb60`; imports store the result as `songcore` in `map-info.json`. The mod `songcore` 2.0.1 adds the songs in the PS4 way and has, after Quest: difficulty names, mode labels and icons, Lawless and Lightshow, one-saber, rotation-line and colour overrides, and the list of requirements and contributors. No WIP levels. Not the SongCore API. |
| PlaylistCore | Built into the mod `playlist-manager`, with PlaylistManager's "+" and covers next to a song. The `.bplist` files are shared with Manager, and fields it does not know are kept. No sync service, no automatic download of missing songs, no reordering in the game, no API for other mods. |
| SongDownloader | Adapted 0.8.8 Ranked, Mapping Extensions, Noodle Extensions and Chroma query parameters. Since the mod `song-downloader` 1.0.0, maps can also be installed while the game runs: the Manager's own converter, compiled into a mod, and SongCore 2.1.0, which loads the game's song list again. BeatTogether 1.1.0 uses it for missing songs, as MultiplayerCore does. Version 1.1.0 adds the page right of the main menu: words, order, filter, covers, Download and Play as on Quest. Different: the page opens with a button and searches when the keyboard is closed, not with every letter; ScoreSaber as a source is left out. Tested on a computer only: the finished mod makes the same files as the Manager, and finds maps on the real BeatSaver. |
| MetaCore | Duration formatter only. The 1.6.2 source file matches the pinned MIT revision byte for byte. No dependency on the Quest runtime. |
| BSML | The Quest version has no license. Mod Settings follows the PC version (MIT): the page left of the main menu, the one beside the songs, sliders and the color picker, made of the game's own controls. No markup engine: mods declare their options in C, and larger pages use `sdk/orbeats_ui.h`. |
| custom-types | Do not install Android type patching. PS4 mods use existing game classes and the native SDK. |
| Lapiz | Quest dependency injection is not present on PS4. Keep explicit module startup. |
| paper2_scotland2 | Keep native bounded logging. No Scotland2 loader. |
| PlayerDataKeeper | Do not transplant Quest save hooks or write stock saves. Existing OrBeats settings are separate. |
| Unicode | `unicode` 1.0.0. The fonts of the PS4, read from the console, and two small Noto fonts (OFL). Emoji in one colour. On a PS4 the fonts load; how the characters look has not been seen there yet. |
| FakeId | Excluded: changes the reported player age, not needed for PS4 mod loading. |

## Other mods ported from Quest

Each is a mod of its own in the sibling repository, with its upstream license and commit in the folder. All of them have only been tested on a computer.

| Quest mod | OrBeats mod | Different on the PS4 |
|---|---|---|
| Smoothed Controller | `smoothed-controller` 1.0.0 | Same filter; also checked against the original calculation. |
| Hit Score Visualizer | `hit-score-visualizer` 1.0.0 | From the PC original (MIT), because the Quest port has no license. Texts for misses and bad cuts included. |
| Random Song Picker | no mod of its own | The dice of Better Song List does it, from all of your songs, whichever tab is open. |
| Recently Played | `recently-played` 1.0.3 | - |
| Quick Restart | `quick-restart` 1.1.1 | Own code, no license. For the pause button of the PS4 controllers; you choose for how long to hold it. |
| BSNightcore | `nightcore` 1.0.0 | Previews keep their usual length. |
| HidePacks | `hide-packs` 1.0.2 | A button below the songs of the pack and a switch that shows the hidden ones, instead of a tab of its own. |
| Score Percentage | `score-percentage` 1.0.0 | Own code, no license. No multiplayer, no pp, no window with details. Before a song was played with it, charts with chains have no percentage in the song selection. |
| SliceDetails | `slice-details` 1.1.1 | From the PC original (MIT), because the Quest port has no license. Numbers below each note instead of a hint; arcs and chains do not count for the scores. |
| SongChartVisualizer | `song-chart-visualizer` 1.1.1 | From the PC original (GPL-3.0). The chart is one picture, so its line has one colour. |
| AntiVertigo | `anti-vertigo` 1.0.0 | Three sizes instead of four sliders. |
| Clock Mod | `clock` 1.1.1 | Own code, no license. No stopwatches, rainbow or battery. |
| Image Cover Expander | `cover-expander` 1.1.1 | Own code, no license. |
| QuestSounds | `custom-sounds` 1.0.1 | Own code, no license. OGG and 16-bit WAV. No lobby music and no volumes. |
| BeatTogether, MultiplayerCore | `beat-together` 1.2.1 | One mod for both. On a PS4, versions up to 1.0.8 opened BeatTogether's own server, created rooms and joined Quick Play, where 1.0.8 crashed when the room played a song that was not there. With 1.0.9, a PS4 was in a room with another player: a custom song that was not there was only watched, without a crash, and the log shows a round with a song of the game. 1.1.0 downloads missing songs through `song-downloader`; on a PS4 two songs that the room picked came in time and were played with another player (2026-12-30), and one over ten minutes was only watched. 1.2.0 plays maps that require Noodle Extensions or Mapping Extensions when that mod runs, as the original does; not tried on a PS4 yet. Different from PC and Quest: no own page for requirements, colours or a difficulty for each player; in rooms of more than five, the intro is not repeated for every group of four. The PS4 names 1.40.8 as its protocol. |
| GraphicsTweaks | `performance` 1.2.0, `steady-frame-rate` 1.0.0 | No license, so written independently. Left out: resolution of menus, foveation, refresh rate, colour space, and CPU and GPU levels, which belong to the Quest's hardware. |
| BetterSongList | `better-song-list` 1.0.1 | Stars and pp are those of the day a song was installed, because nothing is downloaded in the game. No filters for V3 environments and Vivify. Searching only owned songs is off at first, since every check asks the PS Store. |
| Chroma, Tracks, CustomJSONData, Noodle Extensions, Mapping Extensions | `chroma`, `noodle-extensions`, `mapping-extensions` 1.4.0 | One engine in three mods. Tracks and CustomJSONData are not mods of their own: they are the shared part. Since 1.4.0 with calculated points, player and fog tracks, linked notes, fades of single lights and the old environment removal. Limits are in the sibling repository's `map-mods/README.md`. Noodle Extensions follows Heck (MIT), because its Quest port has no license. |

## Using the adapters

- Close both titles. Put `.bplist` files in `/data/orbeats/playlists/` and start a configured Manager. Rows are matched by custom level ID or hash, then by BeatSaver key. Up to 64 files in filename order, 8 MiB each. Rows that are not installed stay in the file. When two files have the same title, Manager uses only the first and changes neither; the game shows both. Covers up to 1024 x 1024 (PNG or JPEG) are shown in the game. Deleting a playlist never deletes its songs; removing a song takes it out of every playlist, as on Quest.
- **Browse → Square → Filter** selects one server-side filter. Circle clears text and filter. **Installed → Random song** highlights an item in the current pack, using RandomSongPicker 0.4.0's uniform selection. It does not launch gameplay.
- Separate `orbeats-mods` candidates, not bundled in the Manager package: **Bomb Qolorer** (first renderer; since 1.2.0 a switch and the game's colour picker), **PracticeTweaqs** (speed range using native controls), **HitsoundTweaqs** (chain-link sound enable and volume, no timing/pitch changes). All default to stock behavior. Host tests do not prove hardware hooks, visuals, speed limits or audible changes.
- The map mods are compared with Quest in `map-mods/README.md`; it lists what is still missing. The Chroma 2.10.3 gradient source matches 2.10.2. Mapping Extensions 0.25.4 changes no imported calculations. Other catalog entries are not converted by this inventory. In particular, native equivalents are not proof of source or feature parity. Online services need separate client compatibility and service authorization; Quest compositor features such as Transparency depend on OVROverlay.

## Combined 0.21.0 candidate

Installed song order follows [BetterSongList's title and artist keys](https://github.com/bsq-ports/BetterSongList/blob/157ffda6d8531e2d34c3a531f56bd46bda7370c6/src/Sorters/SortMethods.cpp) (GPLv3), with ASCII case folding and the first available mapper as artist fallback. [BetterSongSearch](https://github.com/bsq-ports/BetterSongSearchQuest/blob/6eb3674a4fa6fee0257bfb9d9fbb394f19e32276/src/Util/SongUtil.cpp) informed the local duration and requirement filters. PS4 uses installed song metadata, not a full Quest search database.

The sibling catalog's `quest/gameplay_parity.py` compares Jump Distance bounds with QuestJDFixer 3.4.0 and uses MIT PC TrickSaber and Counters+ for normalized pressure and note-event references. Per-hand spin rates and cut particle count reduction are independent PS4 features informed by Quest Lite and ParticleTuner behaviour. EasyOffset's PC tree has an MIT notice, but the existing PS4 Saber Offset remains independent. No full port or hardware parity is implied.

## Priority after the first batch: map compatibility

The 1.3.1 map-engine candidates compile pinned Quest source directly: Tracks 2.5.4 easing, Chroma 2.10.3 gradients and MappingExtensions 0.25.4 value hooks. Light events follow Quest's rules for keeping and ending gradients. The 1.4.0 engine adds what maps could still ask for; see `map-mods/README.md` in the sibling repository for sources and gaps.

The 1.2.0 candidates cover Chroma V2 propagation objects and Tracks `lerpHSV` colour animation. Vector splines no longer affect dissolve or colour points. See `quest/parity.py` in the sibling mod repository for direct comparisons to licensed Mapping Extensions and Tracks code. These tests exercise calculations, not the entire Quest Noodle mod. No reuse grant was found in the Quest Noodle Extensions v1.6.3 or CustomModels v1.2.1 trees checked. Use licensed alternatives or independent implementations with behavioural fixtures; keep expected outputs, versions and tolerances separate from implementation code.

The original CSV only checked `LICENSE`. Further inspection found MIT in BeatmapScanner v1.0.3 `LICENSE.txt` and ExpCounter v0.2.0 `Quest/LICENSE`. PlayerDataKeeper and UnicodeQuest have later MIT revisions; pin those versions and check content before reuse. A bundled dependency's notice (for example TwitchIRC in ChatUI) does not cover the surrounding mod.

## Reproduction and licensing

`python3 app/quest/catalog.py --output /tmp/quest.csv` checks only the literal root `LICENSE` at each listed release tag. Tags and the listing can change. A 404 does not rule out `COPYING`, alternate names, file headers or a separate grant. A recognized heading is not clearance for the entire project, its assets or dependencies. Check the exact revision and preserve notices before adapting code. No license is not permission.

For an offline source check, put local Git clones named `PlaylistCore`, `SongDownloader`, `RandomSongPicker`, `MetaCore` and `Quest-SongCore` under `$src` (repositories in the CSV; MetaCore needs history beyond the release). Run:

```sh
python3 app/quest/import_catalog.py "$src"
python3 app/quest/import_songcore.py "$src/Quest-SongCore"
```

Add `--write` only to regenerate reviewed adapters. Pins and notices are in `app/core/quest_catalog.h`, `app/core/quest_songcore.h`, `app/licenses/` and `LICENSE`. The independent mod folders carry upstream references and MIT notices where required. The normal build does not need upstream checkouts.

## Options compared with the originals, 2026-12-31

What a player can set there and still not here, after the options of 2026-12-31:

- **Replays** (Replay for Quest has no license, so only its behaviour was compared): moving the headset through the replay, tilt correction, resolution, bitrate and other render settings. Points and combo are wrong after a jump, because a replay here holds movements and not cuts.
- **TV Camera**: no scenes, several cameras, or moving the camera with the hand, as Camera2 has. Camera files keep their own values.
- **Counters**: all lines are below the percentage; Counters+ gives each counter a place, and has personal best, spinometer and fail counters.
- **Custom Models**: no option for the width of the game's own trail, and no notes that only the headset shows.
- **HitScoreVisualizer**: everything is in the config file; no fonts.
- **GraphicsTweaks**: one resolution for menus and songs.
- **Bail Out** was removed: the game has No Fail.
