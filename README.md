<div align="center">

<h1><picture><source media="(prefers-color-scheme: dark)" srcset="docs/images/orbeats-logo-dark.svg"><img src="docs/images/orbeats-logo-light.svg" width="420" alt="OrBeats"></picture></h1>

**Custom songs, sabers, stages, characters, notes and mods for Beat Saber on PS4, installed on the PS4 itself.**

[Download](https://github.com/Wkrotik/OrBeats/releases/latest) · [Which maps work](docs/maps.md) · [Build it yourself](docs/development.md) · [Report a problem](https://github.com/Wkrotik/OrBeats/issues/new/choose)

</div>

## Beat Saber left PlayStation. The community didn't.

In June 2025, Beat Games [ended updates and new music for Beat Saber on PlayStation](https://www.uploadvr.com/beat-saber-ends-playstation-vr-support/), and announced that
multiplayer there would be [switched off in January 2026](https://www.roadtovr.com/beat-saber-psvr-2-updates-multiplayer-end/). PC and Quest have had custom songs and mods for years. The PS4 was left behind.

So we took it into our own hands. **OrBeats** brings what PC and Quest players have to the PS4: thousands of community maps, custom sabers, notes, stages and characters, and
native ports of the mods that people actually use.

- **One app on the PS4.** OrBeats Manager finds maps on [BeatSaver](https://beatsaver.com) and models on [BeatMods](https://beatmods.com), converts them and adds them to the game. You don't need a computer.
- **Mods, as on Quest.** SongCore, PlaylistManager, BetterSongList, HitScoreVisualizer, Noodle Extensions, Chroma and [many more](https://github.com/Wkrotik/orbeats-mods), rebuilt for the PS4. Install only what you want.
- **Maps without leaving the game.** Song Downloader puts a BeatSaver page beside the main menu: search, install and play without a restart.
- **Your game stays yours.** The game's own songs, DLC and scores are not touched, and everything can be removed again.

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
3. Choose the recommended mods: **SongCore** adds your songs, **Mod Settings** the page with the options. You can also pick your own.
4. Pick a map and install it. The next time you start Beat Saber, the song selection has a tab for your songs.

**Updates:** when there is a newer version, OrBeats asks once whether to install it. It downloads the package from GitHub to `/data/pkg` and checks it. The PS4 usually does not let an open app replace itself, so you then close OrBeats and install the package with GoldHEN (**Settings → Debug Settings → Game → Package Installer**); the app shows these steps. The offer stays under **Settings → Updates**. Your songs, models, replays and settings stay.

Updating from a Manager before 0.24.0? Install the new package yourself, open OrBeats and choose **Update the plugin**.
Starting with Manager 0.13.0, check **Settings → Updates** for [plugin-only updates](docs/independent-updates.md). The plugin only runs the mods. Songs, models and the settings page are mods of their own and have their own updates. **Mods → Update all** (Square) shows the number of compatible mod upgrades. Close Beat Saber before making changes.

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
  game, their tab has one pack with all of them, and automatic ones for new songs and music styles. With the mod
  PlaylistManager there is one for each of your playlists, too, and a **+** next to a song changes them in the game.
  **Random song** highlights a song in the current pack. In Browse, press Square → Filter to narrow results by ranking or map mod.
- Your playlists are `.bplist` files in `/data/orbeats/playlists/`, as on Quest and PC. Copy more of them there while the game and OrBeats are closed.
  Only installed maps appear; no songs are downloaded. See [Quest compatibility and source audit](docs/quest-catalog.md).

**Models** has sabers, stages, characters and notes. Install one, then choose it in **Beat Saber → Mods → Custom models** for your profile. Animations and particles come along, but the PS4 can't show everything
that a PC can, and OrBeats says what is missing. Files of your own (`.saber` or Quest `.whacker` in `sabers/`, `.bloq` or Quest `.cyoob` in `notes/`, `.plat`, `.avatar`, `.vrm`, ReeSabers presets) can be copied to `/data/orbeats/models` over FTP; then open
them under **Installed** and choose **Convert for the PS4**. Models that are not verified or marked as adult are not shown.

For note blocks, choose **Models → Notes** or copy a `.bloq` file to `/data/orbeats/models/notes` and convert it under **Installed**.
The choice takes effect in the next song. Notes don’t play animations or particles. Ghost Notes and Disappearing Arrows use the game’s own blocks.

If a map asks for a stage of its own, OrBeats gets it from BeatMods together with the map. In the game, **Mods → Custom models** has separate stages for songs,
for the menu and for 90 and 360 degree songs, and **(Random)**.

**Mods** installs mods for the game from the [mod repository](https://github.com/Wkrotik/orbeats-mods): leaderboards, replays, a camera for the TV, Noodle Extensions,
Mapping Extensions and Chroma for maps that need them, and more. An installed mod is on, and removing it turns it off. You set their options in the headset,
on the **Mods** page left of the game's main menu, or next to your songs with the button **Mods** above the modifiers. OrBeats has no built-in mods: **SongCore** adds your songs, **Custom Models** shows models, and **Mod Settings** is that page. OrBeats offers them when something needs them.

**SongCore** also shows a **?** next to songs that have something to say: which mods the map needs, who made it, warnings, and its own colours, which you can turn off there. It plays Lawless and Lightshow charts, too.

Use **Next** to see more than 12 mods, and **More options** when a mod has more than eight options. **Performance → Preset → Custom** reveals the seven manual controls. **Leaderboards → Scores from** selects ScoreSaber or BeatLeader. For **TrickSaber**, choose Spin or Throw and return, then hold the rear **T** trigger in a song, not the front Move button. **Custom models → Note & saber colours** offers Balanced, Original, Vivid and Soft. Try Vivid for washed-out hand colours or Soft for excessive bloom.

If a mod has no settings entry or songs requiring it disappear, check `/data/orbeats/logs/game.txt` for startup errors. A map requiring Noodle or Mapping Extensions stays installed but is hidden when the required extension isn't running.

Model choices and mod options follow the PS4 profile that started the game. Installed songs, models and mods are shared. If the profile has no choice yet, OrBeats uses the old shared setting. **Reset to defaults** appears for mods that declare their defaults.

**Replay video (experimental):** in the game, enable **Mods → Replays → Save replays to the Capture Gallery**, then press **Replay** beside Play on a recorded song. Watch to the end and wait for export. This records the TV view during playback; it does not convert old files in the background. [Troubleshooting](https://github.com/Wkrotik/orbeats-mods#replay-video-experimental).

**PS Move:** point at something and pull the trigger. Select and Start change the section.

OrBeats asks GitHub about once a day whether there is a new version, and tells you once. It connects to BeatSaver, BeatMods and GitHub. The Leaderboards
mod asks ScoreSaber or BeatLeader, Song Downloader asks BeatSaver, and BeatTogether connects to its servers when you open Multiplayer.

## Files, problems and removing it

Everything is in one folder on the PS4, `/data/orbeats`. Outside of it there is only one line in GoldHEN's `plugins.ini`, and during an update of OrBeats Manager its package in `/data/pkg`. If something goes wrong,
`logs/app.txt` and `logs/game.txt` in this folder say what happened. With add-ons running, the plugin records up to 64 main-thread Unity errors, assertions or exceptions per launch, without needing Developer Tools. Look for `[UNITY]`. Long messages are shortened and consecutive repeats are suppressed. The next launch moves the game log to `logs/game-previous.txt`, replacing the older copy. Copy `logs/map-mods.txt` before restarting if a map fails.

To remove OrBeats, choose **Settings → Remove OrBeats** and then delete the app on the PS4's home screen. This also deletes your custom songs, models and
replays; scores and the game itself stay. Without the app, delete `/data/orbeats` over FTP and the line `/data/orbeats/orbeats.prx` in
`/data/GoldHEN/plugins.ini`.

## Credits and license

Developed by **Wkrotik**, building on [Beat Saber Deluxe by Chris Primeish and contributors](https://github.com/free5ty1e/BeatSaberPcCustomSongToPs4InstallConverter).
OrBeats retains and modifies upstream code under [GPL-3.0](LICENSE). See also [where the source comes from](SOURCE_ORIGIN.md).

The tab for your songs, the way their covers are loaded and the [mods for maps](https://github.com/Wkrotik/orbeats-mods/tree/main/map-mods) come from [Custom4Saber by Mateusz Dera](https://github.com/Mateusz-Dera/Custom4Saber)
(GPL-3.0), with parts of Heck, Chroma and Noodle Extensions by Aeroluna and Mapping Extensions by Kyle1413 (MIT).

**HyperNfs** made [what starts the mods](plugin/addons/README.md), the Mods page, custom models, replays, and the TV camera, which is a port of
[Camera2 by Kinsi](https://github.com/kinsi55/CS_BeatSaber_Camera2) (MIT).

Many mods are ports or adaptations of open source mods for Quest and PC. The [mod repository](https://github.com/Wkrotik/orbeats-mods) names the author, source and license of each.
Thanks to them, and to the GoldHEN, OpenOrbis, BeatSaver, BeatMods, BSMG and Beat Saber Quest modding communities.

## Legal

- **Unofficial.** OrBeats is a free fan project. It is not made, endorsed, sponsored or supported by Beat Games, Meta or Sony, and not affiliated with them, nor with BeatSaver, BeatMods, ScoreSaber, BeatLeader or GoldHEN.
- **Trademarks.** Beat Saber, Meta, Quest, PlayStation, PS4 and all other names and logos belong to their owners. They are used here only to say what OrBeats works with.
- **No game content.** You need your own copy of Beat Saber. OrBeats contains no files, music or DLC of the game, does not unlock paid content and does not help to get the game without buying it.
- **Maps and models** come from third parties and belong to their creators, and the music to its rights holders. OrBeats does not host them. What you download and whether you may use it is your responsibility.
- **At your own risk.** Modifying a console or a game can break the terms of Sony or Meta, lead to a ban, or cause crashes and lost data. OrBeats comes without any warranty, as the [GPL-3.0](LICENSE) says. Make backups.
- **Problems reach the right people** when you [report them here](https://github.com/Wkrotik/OrBeats/issues/new/choose), not to Beat Games, Meta or Sony. Rights holders can use the same page if something should not be here.
