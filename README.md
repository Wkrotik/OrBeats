<div align="center">

<h1><picture><source media="(prefers-color-scheme: dark)" srcset="docs/images/orbeats-logo-dark.svg"><img src="docs/images/orbeats-logo-light.svg" width="420" alt="OrBeats"></picture></h1>

**Custom songs for Beat Saber on PS4, installed on the PS4 itself.**

[Download](https://github.com/Wkrotik/OrBeats/releases/latest) · [Which maps work](docs/maps.md) · [Build it yourself](docs/development.md) · [Report a problem](https://github.com/Wkrotik/OrBeats/issues/new/choose)

</div>

OrBeats is a PS4 app. It finds maps on [BeatSaver](https://beatsaver.com), converts them and adds them to Beat Saber as a pack of their own.
You don't need a computer, and the game's own songs and DLC stay as they are.

<table>
<tr>
<td width="50%"><img src="docs/images/library.png" alt="Selecting songs in the library"><br><sub>Library, with invented sample songs</sub></td>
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
3. Close the app and start Beat Saber once. Wait for the message **“OrBeats is ready”**, then close the game. New songs are built from a copy of
   one of the game's own songs, and only the game can open it.
4. Open OrBeats again, pick a map and install it. It is in the **OrBeats** pack the next time you start Beat Saber.

Coming from the desktop app? Install the package and choose **Update the plugin**. Your songs stay installed, and the separate Extras plugin is
replaced: it is part of the main plugin now.

## Use

Every map in **Discover** gets a badge:

| Badge | Meaning |
|---|---|
| Green check | **Plays fully.** The map is converted 1:1. |
| Amber i | **Plays with changes.** Something is left out, for example custom light effects. OrBeats lists every change and asks before it installs the map. |
| Grey bar | **Not supported.** The map needs mods that the PS4 can't run. These maps are hidden unless you show them in Settings. |

- **Search** by song, artist, mapper or BeatSaver ID.
- **Library** shows your songs. Press Square to select several or all of them and remove them together. There is room for 64 songs.
- **Settings** has switches for what the plugin does in the game: your songs, ScoreSaber scores, skipping the health warning and hiding the shop
  banner. Changes apply the next time the game starts.
- **PS Move:** hold the Move button and turn your wrist to browse, and pull the trigger to select. Select and Start change the page.

If something goes wrong, `/data/orbeats/log.txt` (the app) and `/data/GoldHEN/AFR/CUSA12878/log.txt` (the plugin) say what happened. After a plugin
update, the one before it is kept as `/data/orbeats/previous-orbeats.prx`.

## Credits and license

Developed by **Wkrotik**, building on [Beat Saber Deluxe by Chris Primeish and contributors](https://github.com/free5ty1e/BeatSaberPcCustomSongToPs4InstallConverter).
OrBeats retains and modifies upstream code under [GPL-3.0](LICENSE). See also [where the source comes from](SOURCE_ORIGIN.md).

Thanks to the GoldHEN, OpenOrbis and BeatSaver projects. OrBeats is not affiliated with Beat Games, Meta or Sony. Game files, music and DLC are not
distributed; song creators retain the rights to their work.
