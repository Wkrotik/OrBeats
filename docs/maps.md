# Which maps work

OrBeats converts maps in the formats V2, V3 and V4, including arcs, chains, colours, group lighting and the modes Standard, One Saber, No Arrows,
90° and 360°. The badge in the app is the result of a real check of the map's charts, not a guess from its tags.

Of 184 maps used for testing (121 listed as free of mods, 62 that use mods, and one more), 104 convert 1:1, 46 with changes, and 34 can't be installed.

## Plays with changes

The app lists the changes for each map before anything is installed.

| | |
|---|---|
| **Removed** | Chroma and Cinema effects, and notes, walls or lights outside the song or in places the game can't show |
| **Adjusted** | Custom colours brighter than the PS4 allows are dimmed. If difficulties use different stages, the song keeps one. |
| **Left out** | Difficulties that need mods, or that use modes the PS4 version doesn't have, such as Lawless and Lightshow |

Without Chroma, the notes and walls stay the same. Only the lights fall back to the map's normal ones.

## With mods (experimental)

Maps made for Noodle Extensions, Mapping Extensions or Chroma play when you have installed that mod under **Mods → Browse**. The code of all three comes from
[Custom4Saber](https://github.com/Mateusz-Dera/Custom4Saber), whose author calls it experimental and tested it on a PS4 Pro. Heavy maps can run slowly or crash the game.

**What to expect:** notes and walls mostly move as on PC. The scenery often does not look the same, and thin walls that draw pictures can show white lines.
Known: Ghost Choir (`1362d`) shows white lines at times, and As The World Caves In (`210e3`) and Somewhere Out There (`1e6ff`) have crashed Beat Saber.
Maps without these mods are not affected. If the game crashes often, remove the three mods.

- These maps get the amber badge, and the app says which mods they use before it installs them.
- With all three installed, 9 of 182 test maps can't be installed instead of 34. Of these nine, five need Vivify.
- Not supported: Vivify ([what is missing](vivify.md)), and mods in maps of the format V4.
- If you remove Noodle Extensions or Mapping Extensions, Beat Saber leaves out the songs that need it until you install it again. Without Chroma, only the lights change.

## Not supported

- Maps in which every difficulty needs a mod that you have not installed
- Songs longer than 10 minutes
- Files that are damaged or break the format's rules

## How the music is stored

The original Ogg Vorbis audio is copied without encoding it again. Only a file the game can't read directly, such as a mono file, is stored
uncompressed instead, which is lossless but takes about eight times the space.
