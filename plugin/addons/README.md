# Add-ons inside the game

A **Mods page** next to the main menu, as on PC and Quest, and what is set there: **custom sabers, stages and characters**, a **camera for the TV**
and **replays**. The names are those of the app's Mods section (`include/mod_list.h`). All of them change only what you see: scores and charts stay as they are.

HyperNfs made them as four separate plugins. Since 0.8.0 they are part of the OrBeats plugin.

| File | What it is |
|---|---|
| `addons.h` | What the plugin calls |
| `base.c`, `base.h` | Starts the add-ons, finds the game's classes, fields and methods by name, hooks methods |
| `relocate.h` | Moves the start of a game function, so that a hook can still call it |
| `files.c`, `settings.h` | Choices and small files, and how an add-on offers settings to the Mods page |
| `installed.c`, `mods.h` | Separate mods from the mod repository: finds and starts them and keeps their options (`include/orbeats_mod.h`) |
| `page.c` | The Mods page, made of copies of the game's own window, buttons and rows |
| `models.c`, `bsm.h`, `fx.h`, `body.h` | Custom models: their files, trails and sparks, and a body that follows the head and two hands |
| `camera.c`, `camera.h`, `json.h` | The camera for the TV |
| `replay.c`, `replay.h` | Replays |

## Where it comes from

- Written by HyperNfs. The hooks are adapted from [Custom4Saber](https://github.com/Mateusz-Dera/Custom4Saber) (GPL-3.0).
- `camera.c` ports [Camera2](https://github.com/kinsi55/CS_BeatSaber_Camera2) by Kinsi (MIT, `LICENSE.camera2`) and reads its files.
- The page follows [BeatSaberMarkupLanguage](https://github.com/monkeymanboy/BeatSaberMarkupLanguage). What a stage hides and how sabers are
  coloured follows CustomPlatforms and CustomSabersLite.

## Use

Everything is in `/data/orbeats`. Changes on the Mods page are saved at once.

**Models.** The PS4 can't run the shaders of PC models, so the app turns them into `.bsm` files (`app/core/model.h`). It takes `.saber`, `.plat`, `.avatar`,
`.vrm` and ReeSabers presets (`.json`, `.reesaber`), and says what it had to leave out: Unity's particles, animations, swinging hair, moving fingers.
Trails, motion blur and sparks of ReeSabers presets are close to the original, not the same. The files are in `models/sabers`, `models/stages` and
`models/characters`, and a new choice shows at once. Models are other people's work, so none are included.

**Stages** follow CustomPlatforms: a stage that the map asks for comes first, then the choice for songs or for 90 and 360 degree songs. The menu has its own.
Only one stage is in memory, so another one in the menu means a short load after each song.

**Camera.** Off by default, because the second view takes graphics time. Turn on **TV camera** and start the game again. Then
choose one camera for the menu and one for songs, or **Headset view**. A camera is a file in `camera/` in Camera2's format; `First person` and
`Third person` are made at the first start. Movement scripts go to `camera/MovementScripts/`. If the headset stutters, hide things from the TV or
choose **Headset view** for songs.

**Replays.** Every song that you finish in solo or party is saved to `replays/`, and its page then has a **Replay** button. The newest run
replaces the one before it, but a failed one never replaces a finished one. Practice is not saved. A file has about 100 bytes per frame, so 1 to 3 MB
for most songs. A replay uses the modifiers and settings of the run. The game cuts the notes again, so the score can differ by a few points, and it
is told that the result does not count.

## What OrBeats changed

- One base instead of a copy in every plugin, and no thread of their own: the add-ons start on the game's thread, when it has loaded its song list
  and before there is a menu. The camera also has a step before the engine starts, because the engine makes a picture for the TV only when that is
  switched on by then.
- All or nothing for each add-on: hooks are written when everything it needs was found. If another plugin has changed the same function, for example
  one of the four separate plugins, the add-on stays off and says so. The others are not affected.
- The Mods page lists everything the plugin does, with a switch for each. A switch is saved in `settings.json` and works after a restart of the game.
- The Mods page knows the add-ons directly. Other plugins can still have a button: they export a `struct bs_settings` (see `settings.h`).
- Damaged files are refused more often: replays with modifiers, settings or rotations that the game can't use, and models with wrong material numbers,
  points or rotations.
- Left out: saving a replay to the PS4's gallery. The recorder's functions could not be found on the console.

## Tests

`tests/native/addons_game.cpp` is a small stand-in for Unity and the game. The add-ons run in it through menus, songs and replays, also with thousands
of random presses. Like the real ones, the stand-ins refuse destroyed objects and lists of the wrong length. The other tests read cut off and damaged
files. If `private/game-names.txt` has the list of the game's names, every name is compared with it. None of that shows how something looks.
