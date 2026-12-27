# App changes

## 0.13.0

- Update the plugin independently of Manager. Check mod requirements against the installed plugin, not the app.
- Keep the amber badge and changes list without a second single-map prompt. Only the game chooses active models.
- Reconvert or reinstall notes and sabers to keep more of their original shading, glow and colour mixes.

## 0.12.0

- Press Options to select songs, models or mods. Map checks, downloads and conversions can run in parallel.
- Browse, convert and choose `.bloq` note blocks. Model choices follow the PS4 profile; installed files stay shared.
- Preserve more detail in large meshes and improve texture selection, diffuse colours, cut-outs and particles. Reinstall or reconvert existing models to see the changes.

## 0.11.0

- The app is called **OrBeats Manager**.
- **Mods are separate:** leaderboards, replays, the TV camera, the menu switches, Noodle Extensions, Mapping Extensions and Chroma are installed and removed like any other
  mod. An installed mod is on. The update installs the ones that you had turned on. The TV camera says that it may lower the frame rate.
- **Models move:** animations and particles of PC sabers and stages are converted. Models that you already have need to be installed again for that.
- **L2 and R2** change the view of a section, for example from Browse to Installed.
- **PS Move:** point at something and pull the trigger, as in Beat Saber.
- Menus have no Cancel line any more: Circle closes them. The notes about restarting the game are gone, because the game is never open at the same time.
- Needs plugin 0.11.0: choose **Update the plugin** when the app asks. Your songs, models and settings stay.

## 0.10.0

- **Mods** works like Maps and Models: **Browse** has mods from the mod repository to install, update and remove, and **Installed** what you have. The parts of OrBeats
  are there, too, and can be turned on and off. Their options are now only on the Mods page in the game.
- **Pictures** load several at once, animated ones only as far as their first picture, and a small copy stays on the PS4 for the next time.
- **Maps with a stage of their own** can be installed. OrBeats gets the stage from BeatMods, too.
- Needs plugin 0.10.0: choose **Update the plugin** when the app asks. Your songs, models and settings stay.

## 0.9.0

- **New layout** with four sections: Maps, Models, Mods and Settings. Each has its views in one row at the top; press Up to reach it.
- **Models:** find sabers, stages and characters on BeatMods, install them and choose them, all on the PS4. The app converts PC files itself, also your
  own ones (`.saber`, `.plat`, `.avatar`, `.vrm`, ReeSabers presets). Adult and unverified models are not shown.
- **Mods:** every switch for the game is here now, with its options below it. The Mods page in the game has the same names, order and choices.
- **One folder:** everything is in `/data/orbeats`. Updating the plugin moves your songs, models, replays and settings there.
- **Remove OrBeats** in Settings deletes this folder and the line in GoldHEN's list of plugins.
- Animated covers (GIF) show their first picture.
- Needs plugin 0.9.0: choose **Update the plugin** when the app opens.

## 0.8.0

- Four new switches in Settings for the add-ons inside the game: the Mods page, custom sabers, stages and characters, replays, and a camera for the TV.
- **Mods (experimental)** is now called **Maps with mods (experimental)**, so that it isn't mistaken for the Mods page.
- Needs plugin 0.8.0: choose **Update the plugin** in Settings.

## 0.7.0

- Room for 500 songs instead of 64. Needs plugin 0.7.0: choose **Update the plugin** in Settings.
- **Playlists from BeatSaver:** a new choice in Discover. Install all maps of a playlist at once, or only those that play fully, and stop at any time.
  Its songs become a playlist of yours, which is a pack in the game.
- **Listen before installing:** Triangle on a map's page plays a few seconds of the song.
- Says once when a new version of OrBeats is out. It asks GitHub about once a day.
- Waits a moment and tries again when BeatSaver limits requests.
- Tested on a PS4: installing songs, 54 of them, and the packs made from them.

## 0.6.0

- Your songs are sorted into packs in the game's tab: all songs, your own playlists, recently added, and music styles. Make playlists in the
  library: select songs and press Square. A switch in Settings turns off the automatic packs.
- New switch **Mods (experimental)**: installs and plays maps made for Noodle Extensions, Mapping Extensions or Chroma. Off by default. Heavy maps can
  run slowly or crash the game.
- Fixed: closing the app while a map was being installed could crash it.
- Needs plugin 0.6.0: choose **Update the plugin** in Settings.

## 0.5.0

- Fixed: Beat Saber still crashed while it was starting when other plugins were installed. Choose **Update the plugin** in Settings before you play.
- The app and its plugin have the same version now. The plugin was 0.8084 before; the app knows that such versions are older.

## 0.4.0

- Your songs get a tab of their own in the game's song selection. A switch in Settings turns them back into a pack next to the game's packs.
  Needs plugin 0.8084: choose **Update the plugin** in Settings. Not tested on a PS4 yet.
- Fixed one of two causes for Beat Saber crashing while it was starting, with the plugins that came with 0.2.0 and 0.3.0.

## 0.3.0

- First setup is one step: install the plugin. Songs no longer need a copy of one of the game's own songs, so Beat Saber doesn't have to be
  opened first. The app now writes the whole song file itself.
- Songs no longer carry leftover charts and lights of the game's song.
- Maps with empty mod entries in V3 charts count as fully playable. They were refused before.

## 0.2.0

- Badges show whether a map plays fully, plays with changes or can't be installed. Maps that can't be installed are hidden; a switch in Settings
  shows them.
- Library: select several songs or all of them and remove them together.
- Settings page with switches for the plugin: your songs, ScoreSaber scores, health warning and shop banner.
- One plugin instead of two. Updating removes the separate Extras plugin.
- First setup no longer needs the old extractor. Beat Saber shows “OrBeats is ready” when it is done.
- PS Move can control the app. Not tested on a PS4 yet.
- Cross confirms in the PS4's keyboard. It was Circle, as in Japan.
- Search also finds BeatSaver IDs.

## 0.1.0

- First version: search BeatSaver, convert and install maps on the PS4, remove songs, install and update the plugins.
