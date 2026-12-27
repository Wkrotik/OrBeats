<div align="center">

<h1><picture><source media="(prefers-color-scheme: dark)" srcset="docs/images/orbeats-logo-dark.svg"><img src="docs/images/orbeats-logo-light.svg" width="420" alt="OrBeats"></picture></h1>

**Custom songs, sabers, stages, characters, notes and mods for Beat Saber on PS4, installed on the PS4 itself.**

[Download](https://github.com/Wkrotik/OrBeats/releases/latest) · [Which maps work](docs/maps.md) · [Build it yourself](docs/development.md) · [Report a problem](https://github.com/Wkrotik/OrBeats/issues/new/choose)

</div>

**OrBeats Manager** is a PS4 app. It finds maps on [BeatSaver](https://beatsaver.com) and models on [BeatMods](https://beatmods.com), converts them and adds them to Beat Saber.
It also has mods for the game, from leaderboards and replays to a steadier frame rate.
You don't need a computer, and the game's own songs and DLC stay as they are.

<table>
<tr>
<td width="50%"><img src="docs/images/maps.png" alt="Installed songs"><br><sub>Maps, with invented sample songs</sub></td>
<td width="50%"><img src="docs/images/mods.png" alt="The Mods section"><br><sub>Mods</sub></td>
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

Updating from an older Manager? Install the new package, open OrBeats and choose **Update the plugin**. Your songs, models, replays and settings stay.
Starting with Manager 0.13.0, check **Settings → Updates** for [plugin-only updates](docs/independent-updates.md). For mods, open **Mods → Installed → Update**. Close Beat Saber before making changes.

## Use

L1 and R1 change the section, L2 and R2 its views, for example **Browse** and **Installed**. Circle goes back.

Press **Options** on a song, model or mod list to select several items. Cross toggles one item, Triangle selects or clears all eligible items, and Square opens the action. Circle cancels selection.

**Maps**

| Badge | Meaning |
|---|---|
| Green check | **Plays fully.** The map is converted 1:1. |
| Amber i | **Plays with changes.** Something is left out, for example custom light effects. Check the changes on the map page. Install proceeds without another prompt. |
| Grey bar | **Not supported.** The map needs mods that you don't have or that the PS4 can't run. These maps are hidden unless you show them in Settings. |

- **Browse** searches BeatSaver by song, artist, mapper or ID. On a map's page, Triangle plays a few seconds of the song.
- **Playlists** are BeatSaver's: open one and press Square to install all its maps.
- **Installed** has your songs, with room for 500. Press Options to select several or all of them, then add them to a playlist or remove them. In the
  game, their tab has one pack with all of them, one for each of your playlists, and automatic ones for new songs and music styles.

**Models** has sabers, stages, characters and notes. Install one, then choose it in **Beat Saber → Mods → Custom models** for your profile. Animations and particles come along, but the PS4 can't show everything
that a PC can, and OrBeats says what is missing. Files of your own (`.saber`, `.plat`, `.avatar`, `.vrm`, ReeSabers presets) can be copied to `/data/orbeats/models` over FTP; then open
them under **Installed** and choose **Convert for the PS4**. Models that are not verified or marked as adult are not shown.

For note blocks, choose **Models → Notes** or copy a `.bloq` file to `/data/orbeats/models/notes` and convert it under **Installed**.
Reinstall or reconvert older note and saber files for the improved shading and colour mixes in 0.13.0. The choice takes effect in the next song. Notes don’t play animations or particles. Ghost Notes and Disappearing Arrows use the game’s own blocks.

If a map asks for a stage of its own, OrBeats gets it from BeatMods together with the map. In the game, **Mods → Custom models** has separate stages for songs,
for the menu and for 90 and 360 degree songs, and **(Random)**.

**Mods** installs mods for the game from the [mod repository](https://github.com/Wkrotik/orbeats-mods): leaderboards, replays, a camera for the TV, Noodle Extensions,
Mapping Extensions and Chroma for maps that need them, and more. An installed mod is on, and removing it turns it off. You set their options in the headset,
on the **Mods** page left of the game's main menu. **Installed** also has the three parts of OrBeats itself: custom songs, custom models and the Mods page.

Model choices and mod options follow the PS4 profile that started the game. Installed songs, models and mods are shared. If the profile has no choice yet, OrBeats uses the old shared setting. **Reset to defaults** appears for mods that declare their defaults.

**Replay video (experimental):** update Replays to 1.1.0 or later. In the game, enable **Mods → Replays → Save replays to the Capture Gallery**, then press **Replay** beside Play on a recorded song. Watch to the end and wait for export. This records the TV view during playback; it does not convert old files in the background. [Troubleshooting](https://github.com/Wkrotik/orbeats-mods#replay-video-experimental).

**PS Move:** point at something and pull the trigger. Select and Start change the section.

OrBeats asks GitHub about once a day whether there is a new version, and tells you once. It connects to BeatSaver, BeatMods and GitHub. The Leaderboards
mod asks ScoreSaber or BeatLeader.

## Files, problems and removing it

Everything is in one folder on the PS4, `/data/orbeats`. Outside of it there is only one line in GoldHEN's `plugins.ini`. If something goes wrong,
`logs/app.txt` and `logs/game.txt` in this folder say what happened.

To remove OrBeats, choose **Settings → Remove OrBeats** and then delete the app on the PS4's home screen. This also deletes your custom songs, models and
replays; scores and the game itself stay. Without the app, delete `/data/orbeats` over FTP and the line `/data/orbeats/orbeats.prx` in
`/data/GoldHEN/plugins.ini`.

## Credits and license

Developed by **Wkrotik**, building on [Beat Saber Deluxe by Chris Primeish and contributors](https://github.com/free5ty1e/BeatSaberPcCustomSongToPs4InstallConverter).
OrBeats retains and modifies upstream code under [GPL-3.0](LICENSE). See also [where the source comes from](SOURCE_ORIGIN.md).

The tab for your songs, the way their covers are loaded and the [mods for maps](https://github.com/Wkrotik/orbeats-mods/tree/main/map-mods) come from [Custom4Saber by Mateusz Dera](https://github.com/Mateusz-Dera/Custom4Saber)
(GPL-3.0), with parts of Heck, Chroma and Noodle Extensions by Aeroluna and Mapping Extensions by Kyle1413 (MIT).

The [add-ons inside the game](plugin/addons/README.md) are by **HyperNfs**: the Mods page, custom models, replays, and the TV camera, which is a port of
[Camera2 by Kinsi](https://github.com/kinsi55/CS_BeatSaber_Camera2) (MIT).

Thanks to the GoldHEN, OpenOrbis and BeatSaver projects. OrBeats is not affiliated with Beat Games, Meta or Sony. Game files, music and DLC are not
distributed; song creators retain the rights to their work.
