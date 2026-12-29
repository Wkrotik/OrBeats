# What starts the mods

This finds the mods from the [mod repository](https://github.com/Wkrotik/orbeats-mods), starts them on the game's thread and keeps their options. By itself it changes nothing in the game.

| File | What it is |
|---|---|
| `addons.h` | What the plugin calls |
| `base.c`, `base.h` | Finds the game's classes, fields and methods by name, hooks methods, starts everything |
| `relocate.h` | Moves the start of a game function, so that a hook can still call it |
| `installed.c`, `mods.h` | Finds the mods, starts them and keeps their options (`include/orbeats_mod.h`) |
| `files.c`, `options.c`, `settings.h` | Choices and small files, for each profile of the PS4 |

- A mod gets its hooks only when everything it needs was found and its `start()` said yes. The others are not affected.
- Mods can hook the same function: the newer hook gets the older one as its original. If a plugin that is not a mod of OrBeats was there first, it is called, too.

## Where it comes from

Written by HyperNfs as separate plugins, a part of the OrBeats plugin since 0.8.0. The hooks are adapted from [Custom4Saber](https://github.com/Mateusz-Dera/Custom4Saber) (GPL-3.0).
Since 0.23.0 the page with the options and the custom models are mods: `mods/mod-settings` and `mods/custom-models`.

## Tests

`tests/native/addons_game.cpp` is a small stand-in for Unity and the game. The mods run in it through menus, songs and replays, also with thousands
of random presses. Like the real ones, the stand-ins refuse destroyed objects and lists of the wrong length. The other tests read cut off and damaged
files. If `private/game-names.txt` has the list of the game's names, every name is compared with it. None of that shows how something looks.
