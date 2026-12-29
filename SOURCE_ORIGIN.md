# Where the source comes from

The plugin builds on Beat Saber Deluxe / BeatSaberPcCustomSongToPs4InstallConverter by Chris Primeish and contributors:
https://github.com/free5ty1e/BeatSaberPcCustomSongToPs4InstallConverter
Inherited baseline commit: `60ca3a42d337c8c702e6b6f7872ac2c832f8c602`. GPL and upstream notices remain intact.

This repository started with a reviewed source-only snapshot. The inherited Git history contained game files and personal development notes and was
deliberately not imported.

The songs, the models and the page with the options are mods since 0.23.0. Their code is in the [mod repository](https://github.com/Wkrotik/orbeats-mods), in
`mods/songcore`, `mods/custom-models` and `mods/mod-settings`. There, `songs/song_tab.h` and `songs/additive_media_loader.h` are written for OrBeats, with the places in the game's code and the way to
use them taken from Custom4Saber (GPL-3.0, commit `562ca92`): https://github.com/Mateusz-Dera/Custom4Saber. The settings for the PS4's sound output
in `app/ps4/platform_ps4.cpp` are from there too.

`plugin/mods/` is the mod support of the same commit of Custom4Saber, with changes. It contains parts of Heck (MIT) and Mapping Extensions (MIT).
`plugin/mods/README.md` lists what was changed; the licences are next to it.

`plugin/addons/` was written by HyperNfs as separate plugins and merged on 2026-12-27. The converter for PC models in `app/core/model*.cpp`
follows their Python converter, which used UnityPy. The hooks in `base.c` and
`relocate.h` are adapted from Custom4Saber (GPL-3.0), and `camera.c` and `camera.h` are a port of Camera2 (MIT, `plugin/addons/LICENSE.camera2`):
https://github.com/kinsi55/CS_BeatSaber_Camera2. `plugin/addons/README.md` lists what was changed.

The note model format, placement and fallback rules follow [CustomNotes](https://github.com/legoandmars/BeatSaberCustomNotes)
(MIT, Copyright (c) 2019 Kyle1413, `app/licenses/customnotes.txt`). Mesh simplification uses [meshoptimizer](https://github.com/zeux/meshoptimizer)
(MIT, Copyright (c) 2016-2025 Arseny Kapoulkine, `app/licenses/meshoptimizer.txt`).

The app is written for OrBeats. `app/ps4/link.ld`, `app/ps4/startup.cpp` and `app/ps4/elf_check.py` are based on OpenOrbis. Third-party parts:
mbedTLS (Apache-2.0), miniz (MIT), stb (public domain), bcdec (MIT or public domain), minimp3 (CC0), dlmalloc (MIT-0), musl through OpenOrbis (MIT), cJSON (MIT) and the Archivo font (OFL-1.1).
Their licences are in `app/licenses/` and `plugin/third_party/`.

No game files, songs, personal settings, console backups or compiled programs are included. `app/tests/sample-map` and
`app/tests/tone.mp3` were made for this project.
