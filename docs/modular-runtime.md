# Modular runtime — working status

Target: a repository-first PS4 Manager with an offline bootstrap, independent feature mods and a minimal runtime. No migration of pre-release installations is required. Keep native ownership, publication, game-version, profile and hook checks.

## Decisions (user, 2026-12-28 and 29)

These are settled. Build them; do not reopen them or list them as ideas.

1. **No core mods.** OrBeats is a runtime: mod loader, SDK, game bindings, dependencies, options, logs. By itself it changes nothing the player sees. Everything else is a mod from the repository that is installed, updated and removed on its own.
2. The mods: SongCore (songs), a settings page (counterpart of BSML), a model loader (counterpart of Qosmetics), then Tracks, CustomJSONData, Noodle Extensions, Mapping Extensions and Chroma.
3. No second model renderer. The plan was a loader derived from Quest, which would have replaced the old renderer. On 2026-12-29 it turned out that neither Qosmetics nor the CustomModels mod of the Quest list has a license, so there is nothing to derive it from. The renderer we wrote ourselves is therefore the independent implementation of decision 6, and moved into the mod Custom Models.
4. The first setup offers a recommended set, the player's own choice, or nothing. Installing content without the mod that shows it asks: install both, only the content, or cancel.
5. There are no users yet: no migration of older installations, and things may break.
6. Unlicensed Quest mods: use a licensed original (often on PC) or write it independently and compare the behaviour.
7. The user tests on the PS4 once, when most of the mods are done. No hardware session for single steps.

| Part | State |
| --- | --- |
| Songs | Own mod since 0.23.0 (SongCore 2.0.0). Host-tested, not run on a PS4 |
| Settings page | Own mod since 0.23.0. Mod Settings 2.0.0 (sliders, colors, a page beside the songs) needs plugin 0.25.0; host-tested, not run on a PS4 yet |
| Models | Own mod since 0.23.0 (Custom Models 1.0.0). Host-tested, not run on a PS4 |
| First setup, missing mods | Done in Manager 0.23.0 for songs, models and options, by what a mod `provides` |
| SongCore's features | Labels, sabers, lines, Lawless and Lightshow, colours, mode icons, "?" list. Not: WIP levels, the API for other mods |

## 0.23.0 — no core mods, local only

The plugin starts and shows nothing without mods. Mod Settings reads the options of all mods through `struct orb_api`; without it they keep their saved values. Custom Models is started before the other mods (`ORB_ORDER(-1)`). `test_finished_plugin_with_settings_and_models` runs the finished files with both, one or none of them, `test_songs_need_their_mod` with and without SongCore.

Plugin 0.23.0, SongCore 2.0.0, Custom Models 1.0.0 and Mod Settings 1.0.1 belong together.

### Songs

`plugin/src/main.cpp` finds a mod that exports `orbeats_songs_v1` (`struct orb_songs` in `orbeats_mod.h`) and calls `early` before the game opens its files and `loaded` after each list of songs, at the same moments as before. Without such a mod no song file is read and no function for songs is hooked: `test_songs_need_their_mod`. The code is in the sibling repository, `mods/songcore/songs.cpp` and `songs/`, and its tests are still in `plugin/tests`, which need that repository beside this one.

Plugin 0.23.0 and SongCore 2.0.0 belong together. Plugin 0.22.0 has the songs built in and must not run with SongCore 2.0.0. Manager can install SongCore only once the catalog is published, or from a copy of it.

## 0.22.0 — SongCore level details, local only

`python3 app/quest/import_customjson.py /path/to/Quest-SongCore` checks the imported parser; `python3 app/quest/customjson_parity.py /path/to/rapidjson` compares it with the same source on RapidJSON (2,001 infos matched). `app/build/OrBeats-0.22.0-combined.zip` holds the package and the matching unpublished catalog of 20 mods, including SongCore 1.0.0 and the map mods 1.3.1. No console verification or publication. Host: 74 Manager passed, 7 skipped; 72 plugin passed; 20 mods started and stopped.

SongCore hooks `GameplayCoreInstaller.InstallBindings`, which the map engine detours as well. The plugin starts map mods first and chains the later hook. Check on hardware with and without the map mods. On the console, first look in `game.txt` for `[songcore] on` and for hooks that could not be placed.

## 0.21.0 — combined local candidate

**Stale:** `app/build/OrBeats-0.21.0-combined.zip` has older map mods than the sibling repository (now 1.3.1). Use the 0.22.0 archive.

`make -C plugin && make -C app host pkg`, then build the sibling catalog and run `.venv/bin/python app/tests/combined_candidate.py ../orbeats-mods app/build/OrBeats-0.21.0-combined.zip` with a new output path. This is a host archive, **not** an installer or a PS4 directory overlay. The PKG includes the base plugin, not the optional mods. The archive's `repo/` is the matching unpublished catalog. Manager's online catalog will not supply these builds until published. No console writes or publication in this batch.

The temporary Manager installation checked all 19 mods, binary and picture readback, metadata, exactly one registration each and unrelated entries. Host: 73 Manager passed, 7 skipped; 72 plugin passed; sibling simulation started/stopped all 19 (map engine tested separately). This does not establish concurrent hook compatibility on hardware.

For one hardware session: check startup and original songs first. Set Intro Skip to Both triggers when using TrickSaber. Compare Low bloom with Balanced on notes/sabers. Check cut counts, particle reduction, jump bounds, failed results with Bail Out and Performance settings. Test Ghost Choir lines and Somewhere Out There pause UI before As The World Caves In; preserve both game and map logs immediately after a crash. Gallery export, online scores and multiplayer remain separate limitations.

## 0.20.0 — Quest catalog adapters, local only

[Core decisions, release inventory, reproduction and scope](quest-catalog.md). Manager adds read-only packs, search filters and random selection. The sibling mod repository adds Bomb Qolorer, PracticeTweaqs and HitsoundTweaqs as independent, default-stock candidates. No change to built-in provider ownership. Local checks: Manager 73 passed, 7 skipped; plugin 72 passed; 19 mods started and stopped in simulation. No console verification or publication.

## 0.19.0 — Quest file interoperability

Manager reads `.whacker` and `.cyoob` packages without running Quest code. `python3 app/quest/import_saberbridge.py /path/to/SaberBridge` checks the note hierarchy against pinned MIT [SaberBridge](https://github.com/Foxie117/SaberBridge) source; `--write` regenerates the adapter and license. Both platforms' bundles still need Unity serialization and texture formats the PS4 converter supports. Synthetic fixtures are not gameplay evidence.

## 0.18.0 — setup foundation

- Fresh setup checks the release manifest and prefers a compatible, size/hash/version-verified runtime no older than the bundle. Offline or unusable release: use the bundle. Explicit update failures do not substitute a different version. The bundle still includes the original three features.
- Catalog `provides` and `conflicts` are persisted and checked both ways at planning and write time. Named dependencies are still resolved by ID. The current built-ins are not catalog providers.
- Single and batch model downloads and conversions warn when Custom Models is disabled. Choosing Enable must save successfully before the operation starts. No separate missing-loader install path yet.
- Local checks: Manager 69 passed, 7 skipped; plugin 72 passed; sibling catalog build check and 16 mod tests passed. Native package built, no hardware result.

## Remaining sequence

1. The remaining core mods of the Quest list: CustomJSONData and Tracks as parts that the map mods share.
2. Chroma, Noodle Extensions and Mapping Extensions closer to Quest.
3. Gameplay mods from licensed originals. Then one package, one archive and one hardware session.

Keep Quest imports pinned and license-checked. No license was found for Qosmetics, CustomModels, BSML and Quest Noodle Extensions. Keep the map engine's hook on notes before the one of Custom Models, and the choices per profile.
