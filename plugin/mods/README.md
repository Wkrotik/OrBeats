# Mods

This folder plays maps made for **Noodle Extensions**, **Chroma** and **Mapping Extensions**. It is experimental and off until the player turns on
**Maps with mods** in the app.

## Where it comes from

The code is from [Custom4Saber](https://github.com/Mateusz-Dera/Custom4Saber) 2.00 by Mateusz Dera (GPL-3.0), commit
`562ca92f82af80e8925359bd60750634f71688e7` of 2026-12-21, folder `platform/ps4/plugin`. It carries over behaviour and parts of

- [Heck](https://github.com/Aeroluna/Heck) with Chroma and Noodle Extensions by Aeroluna (MIT, `LICENSE.heck`)
- [Mapping Extensions](https://github.com/Kylemc1413/MappingExtensions) by Kyle1413 (MIT, `LICENSE.mapping-extensions`)

| File | Compared with Custom4Saber |
|---|---|
| `customdata_targets.h`, `fields.h`, `lightid_tables.h` | Unchanged |
| `customdata.c` | Reads and applies the charts' mod data. Changed in the places below. |
| `mods.c` | The parts of `main.c` that this needs: detours, table of functions, running level, Mapping Extensions |
| `mods.h` | New: what the plugin calls |

## What OrBeats changed (from 2026-12-27 on)

- **Which mods a chart uses** is in the chart: the app writes `"orbeatsMods":"NMC"` right behind its version (N: Noodle Extensions, M: Mapping
  Extensions, C: Chroma). Custom4Saber looks it up in Info.dat. Without that mark, and in every level that is not from OrBeats, each hook passes the
  call on.
- **All or nothing.** All functions are compared with the expected bytes first, and the hooks are written only when every one can be. When the songs
  are loaded, the names of the classes, methods and fields are compared as well. If anything differs, the mods stay off and the songs that need
  them are left out.
- Hooked only if at least one installed song needs mods and the switch is on. The large tables are mapped only then. All hooks can be undone.
- Numbers from charts are limited, because many become integers and too large ones have no defined result.
- Left out: loading songs, reading Info.dat and its colours (the app stores colours in the song), mirrored charts, arcs and chains in Mapping
  Extensions, and test aids that are switched on by files.
- The log is `/data/GoldHEN/AFR/CUSA12878/mods-log.txt`, 4 MB at most. Cut and missed notes are only logged when they have mod data.

## Tests

`make -C plugin check` reads `tests/data/mods-*.dat` and randomly damaged versions of them, and starts the finished plugin with stand-ins for all
hooked functions. None of that shows how a map looks or runs in the game.
