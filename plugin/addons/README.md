# Add-ons inside the game

A **Mods page** next to the main menu, as on PC and Quest, **custom sabers, stages and characters**, and what starts the mods from the mod repository. They change
only what you see: scores and charts stay as they are.

HyperNfs made them as separate plugins. Since 0.8.0 they are part of the OrBeats plugin; replays and the TV camera are mods of the repository since 0.11.0.

| File | What it is |
|---|---|
| `addons.h` | What the plugin calls |
| `base.c`, `base.h` | Starts the add-ons, finds the game's classes, fields and methods by name, hooks methods |
| `relocate.h` | Moves the start of a game function, so that a hook can still call it |
| `files.c`, `settings.h` | Choices and small files, and how an add-on offers settings to the Mods page |
| `installed.c`, `mods.h` | Separate mods from the mod repository: finds and starts them and keeps their options (`include/orbeats_mod.h`) |
| `page.c` | The Mods page, made of copies of the game's own window, buttons and rows |
| `models.c`, `notes.h`, `bsm.h` | Custom models and their files |
| `fx.h`, `body.h` | Trails and sparks, and a body that follows the head and two hands |
| `motion.h`, `particles.h`, `moving.h` | Parts that move by themselves, particles, and how both get into the game |

## Where it comes from

- Written by HyperNfs. The hooks are adapted from [Custom4Saber](https://github.com/Mateusz-Dera/Custom4Saber) (GPL-3.0).
- The page follows [BeatSaberMarkupLanguage](https://github.com/monkeymanboy/BeatSaberMarkupLanguage). What a stage hides and how sabers are
  coloured follows CustomPlatforms and CustomSabersLite.

## Use

Everything is in `/data/orbeats`. Changes on the Mods page are saved at once.

**Models.** The PS4 can't run the shaders of PC models, so the app turns them into `.bsm` files (`app/core/model.h`). It takes `.saber`, `.plat`, `.bloq`, `.avatar`,
`.vrm` and ReeSabers presets (`.json`, `.reesaber`), and says what it had to leave out: figures that an animation bends, changing colours, swinging hair, moving fingers.
Animations that run by themselves become keys for each part; those that wait for a cut or a miss are left out. Particles become emitters with the same settings, without
collisions and with noise that only looks similar.
Trails, motion blur and sparks of ReeSabers presets are close to the original, not the same. The files are in `models/sabers`, `models/stages`,
`models/notes` and `models/characters`. Models are other people's work, so none are included.

**Notes** change with the next song. `notes.h` swaps only the visible mesh, not the collider. It follows [CustomNotes](https://github.com/legoandmars/BeatSaberCustomNotes)
for arrows, dots, chain heads and links, and bombs. Note models are static. Ghost Notes and Disappearing Arrows keep the game's own visuals.

**Stages** follow CustomPlatforms: a stage that the map asks for comes first, then the choice for songs or for 90 and 360 degree songs. The menu has its own.
Only one stage is in memory, so another one in the menu means a short load after each song.

## What OrBeats changed

- One base instead of a copy in every plugin, and no thread of their own: the add-ons start on the game's thread, when it has loaded its song list
  and before there is a menu.
- All or nothing for each add-on: hooks are written when everything it needs was found. If another plugin has changed the same function, for example
  one of the four separate plugins, the add-on stays off and says so. The others are not affected.
- The Mods page lists everything the plugin does, with a switch for each. A switch is saved in `settings.json` and works after a restart of the game.
- The Mods page knows the add-ons directly. Other plugins can still have a button: they export a `struct bs_settings` (see `settings.h`).
- Damaged files are refused more often: models with wrong material numbers, points or rotations.

## Tests

`tests/native/addons_game.cpp` is a small stand-in for Unity and the game. The add-ons run in it through menus, songs and replays, also with thousands
of random presses. Like the real ones, the stand-ins refuse destroyed objects and lists of the wrong length. The other tests read cut off and damaged
files. If `private/game-names.txt` has the list of the game's names, every name is compared with it. None of that shows how something looks.
