<div align="center">

<h1><picture><source media="(prefers-color-scheme: dark)" srcset="docs/images/orbeats-logo-dark.svg"><img src="docs/images/orbeats-logo-light.svg" width="420" alt="OrBeats"></picture></h1>

**Custom songs for Beat Saber on PS4, installed on the PS4 itself.**

[Download](https://github.com/Wkrotik/OrBeats/releases/latest) · [Which maps work](docs/maps.md) · [Build it yourself](docs/development.md) · [Report a problem](https://github.com/Wkrotik/OrBeats/issues/new/choose)

</div>

OrBeats is a PS4 app. It finds maps on [BeatSaver](https://beatsaver.com), converts them and adds them to Beat Saber in a tab of their own.
In the game it adds a page for custom sabers, stages and characters, replays, and a camera for the TV.
You don't need a computer, and the game's own songs and DLC stay as they are.

<table>
<tr>
<td width="50%"><img src="docs/images/library.png" alt="A playlist in the library"><br><sub>Library with packs, and invented sample songs</sub></td>
<td width="50%"><img src="docs/images/settings.png" alt="The Settings page with its switches"><br><sub>Settings</sub></td>
</tr>
</table>

## What you need

- A PS4 with [GoldHEN](https://github.com/GoldHEN/GoldHEN) and its plugins turned on
- Beat Saber **CUSA12878, version 2.04**. Other regions and versions don't work.
- An internet connection on the PS4

## Install

1. Download `OrBeats-<version>.pkg` from the [latest release](https://github.com/Wkrotik/OrBeats/releases/latest) and install it like any other package.
2. Open OrBeats and choose **Install the plugin**.
3. Pick a map and install it. The next time you start Beat Saber, the song selection has a tab for your songs.

Coming from the desktop app? Install the package and choose **Update the plugin**. Your songs stay installed, and the separate Extras plugin is
replaced: it is part of the main plugin now.

## Use

Every map in **Discover** gets a badge:

| Badge | Meaning |
|---|---|
| Green check | **Plays fully.** The map is converted 1:1. |
| Amber i | **Plays with changes.** Something is left out, for example custom light effects. OrBeats lists every change and asks before it installs the map. |
| Grey bar | **Not supported.** The map needs mods that are turned off or that the PS4 can't run. These maps are hidden unless you show them in Settings. |

- **Search** by song, artist, mapper or BeatSaver ID. On a map's page, Triangle plays a few seconds of the song.
- **Playlists from BeatSaver:** press Square in Discover until **Playlists** is chosen, open one and press Square to install all its maps.
- **Library** shows your songs. Press Square to select several or all of them, then add them to a playlist or remove them. There is room for 500 songs.
- **Packs:** in the game, the tab for your songs has one pack with all of them, one for each of your playlists, and automatic ones for recently added
  songs and music styles.
- **Settings** has switches for what the plugin does in the game: your songs and their tab, ScoreSaber scores, skipping the health warning and hiding
  the shop banner. **Maps with mods (experimental)** plays maps made for Noodle Extensions, Mapping Extensions or Chroma; heavy ones can run slowly or crash
  the game. Without the tab, your songs are the **OrBeats** pack next to the game's packs. Changes apply the next time the game starts.
- **In the game:** the **Mods** page is left of the main menu. Choose sabers, stages and characters there, and what the TV shows. Songs that you
  finished have a **Replay** button next to Play. Models need [a converter on a computer](plugin/addons/README.md#use) for now. The camera for the TV
  is off until you turn it on in Settings, because it can lower the frame rate.
- **PS Move:** hold the Move button and turn your wrist to browse, and pull the trigger to select. Select and Start change the page.

OrBeats asks GitHub about once a day whether there is a new version, and tells you once. It only connects to BeatSaver and GitHub, and the plugin to
ScoreSaber.

If something goes wrong, `/data/orbeats/log.txt` (the app) and `/data/GoldHEN/AFR/CUSA12878/log.txt` (the plugin) say what happened. After a plugin
update, the one before it is kept as `/data/orbeats/previous-orbeats.prx`.

## Credits and license

Developed by **Wkrotik**, building on [Beat Saber Deluxe by Chris Primeish and contributors](https://github.com/free5ty1e/BeatSaberPcCustomSongToPs4InstallConverter).
OrBeats retains and modifies upstream code under [GPL-3.0](LICENSE). See also [where the source comes from](SOURCE_ORIGIN.md).

The tab for your songs, the way their covers are loaded and the [mod support](plugin/mods/README.md) come from [Custom4Saber by Mateusz Dera](https://github.com/Mateusz-Dera/Custom4Saber)
(GPL-3.0), with parts of Heck, Chroma and Noodle Extensions by Aeroluna and Mapping Extensions by Kyle1413 (MIT).

The [add-ons inside the game](plugin/addons/README.md) are by **HyperNfs**: the Mods page, custom models, replays, and the TV camera, which is a port of
[Camera2 by Kinsi](https://github.com/kinsi55/CS_BeatSaber_Camera2) (MIT).

Thanks to the GoldHEN, OpenOrbis and BeatSaver projects. OrBeats is not affiliated with Beat Games, Meta or Sony. Game files, music and DLC are not
distributed; song creators retain the rights to their work.
