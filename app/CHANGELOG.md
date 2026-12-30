# App changes

## 0.26.0

- No changes. The same version as the plugin.

## 0.25.0

- No changes. The same version as the plugin.

## 0.24.0

- **Updates from inside the app.** When there is a newer OrBeats Manager, a window asks once whether you want to install it. "Install the update" loads the package from GitHub, checks it and gives it to the PS4's own installer; then OrBeats has to be closed for a moment. "Close" leaves everything as it is, and the update stays under **Settings**. Your songs, mods and settings stay.
- When the PS4 does not take the package, it stays in `/data/pkg`, and the app says how to install it with GoldHEN.
- A newer plugin is announced the same way, once.

## 0.23.6

- Mods install without a question. What there is to know about a mod, such as "Experimental", is text on its page.
- Several selected maps install without a question, too. Those that play with changes are counted at the end, and the page of a song shows what is different. A whole playlist still asks, because it can be long.
- Maps with Noodle Extensions, Mapping Extensions or Chroma no longer warn about it. Only the pages of the three mods do.

## 0.23.5

- No changes. The same version as the plugin.

## 0.23.4

- No changes. The same version as the plugin.

## 0.23.3

- Maps that use Noodle Extensions, Mapping Extensions or Chroma say before you install them that they can look different from PC and can crash the game. The three mods say it, too.

## 0.23.2

- No changes. The same version as the plugin.

## 0.23.1

- Notes and sabers with the shiny shaders of CustomNotes and CustomSaber (`BeatSaber P/Complete` and `Tach/Complete`) look as on PC: dark or coloured metal and plastic with light from the model's own lamp and the reflections of its own picture. Before, they were one flat glowing colour, and a dark model came out bright. Add these models again to see it.
- Stages can ask for the game's own dark floor by name (`_dark_replace`), as with CustomPlatforms. Needs Custom Models 1.0.1.

## 0.23.0

- OrBeats has no built-in mods any more. **SongCore** adds your songs, **Custom Models** shows sabers, notes, stages and characters, and **Mod Settings** is the page in the game. Install, update and remove each like any other mod.
- Playlists are `.bplist` files in `/data/orbeats/playlists`, the same as on Quest and PC, and no longer in `playlists.json`. The mod **PlaylistManager** shows them in the game and changes them there. Files you copy there can be changed, too: OrBeats only touches the song list and the name, and leaves the rest as it is. There can be 64 instead of 12.
- Your own playlists get their picture inside the file. A playlist that came with one keeps it.
- The first setup recommends SongCore, PlaylistManager and Mod Settings. You can also choose mods yourself, or none.
- OrBeats asks before it installs a map without SongCore, a playlist without PlaylistManager, a model without Custom Models, or a mod with options without Mod Settings: install what is missing, continue without it, or cancel.
- **Lawless** and **Lightshow** charts are installed. So are charts that only have walls. Both need SongCore 2.0.0.
- Keep the small pictures that a map brings for its modes and mappers.
- A map's own colours from its custom data are applied by SongCore in the game, where you can turn them off, and no longer written into the song list. Songs that are already installed keep them as they are.
- Removed: the switches for parts of OrBeats under Mods. Removing a mod turns it off, and your songs and models stay on the PS4.

## 0.22.0

- Keep a map's custom details when it is installed: difficulty and characteristic labels, requirements, suggestions, warnings, information, colours and contributors. They are read by Quest SongCore's own parser (MIT, pinned at `851cb60`) and stored in the song's `map-info.json` for mods in the game, first of all SongCore. Songs that are already installed need to be installed again.

## 0.21.0

- Installed → top bar → Square sorts the current pack by title, artist, mapper, length or BPM and filters by map requirements or duration. Options still starts selection. Random Song uses the filtered view; stored playlists and the game’s order stay intact.

## 0.20.0

- Read local Quest PlaylistCore `.bplist` files as read-only packs of installed maps. No downloads or changes to source playlists.
- Browse → Square → Filter uses Quest SongDownloader's Ranked, Mapping Extensions, Noodle Extensions and Chroma search parameters.
- Add Random Song Picker to Installed, scoped to the visible pack. Use MetaCore duration formatting and pin SongCore capability matching to Quest 1.40.8_7379.

## 0.19.0

- Convert local Quest `.whacker` saber and `.cyoob` note packages. Read manifest metadata, arrows and nested notes, chains and bombs. Prefer the desktop bundle where available. Android-only textures and custom shaders may not convert faithfully.

## 0.18.0

- First setup prefers a verified compatible release at least as recent as the bundled runtime, with offline fallback. Explicit updates still fail closed.
- Check declared mod capability conflicts before installation, including dependencies. Warn before model installs or conversions when Custom Models is disabled.

## 0.17.0

- Custom song conversion uses Quest SongCore's capability name matching for requirements and suggestions. Recognize three explicit Mapping Extensions aliases, not arbitrary prefixes. Existing installed charts are not rewritten.

## 0.16.0

- Manager resolves minimum-version mod dependencies, shows additional installs before download and protects required mods from removal. Installed checks registration and file hashes, offers repair and flags explicit startup failures in the last game log.

## 0.14.0

- Mods: Update all shows the number of compatible upgrades and keeps mod warnings. Browse has a Make a mod shortcut to the contribution instructions.
- Model help now points to the in-game picker.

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
