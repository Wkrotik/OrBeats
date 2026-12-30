# Updating OrBeats, its plugin and the mods

Close Beat Saber first. In **Settings → Updates**, check for updates, then select **Update the plugin**. The daily check may already show the offer. A Manager notice is separate: dismiss it to continue. In **Mods → Installed**, open a mod and choose **Update**, or select several and update the eligible ones. Reopen Manager to fetch a newly published mod list.

## Manager

Since 0.24.0, a newer Manager is offered once in a window and stays under **Settings → Updates**. `downloadApp()` in `core/setup.cpp` reads the manifest again, loads `OrBeats-<version>.pkg` from the tag `v<app.version>`, checks its size, SHA-256 and content ID and writes it to `/data/pkg`. `installPackage()` in `ps4/platform_ps4.cpp` gives it to the PS4's installer (BGFT), which takes over when the app is closed. It never uninstalls anything. When the PS4 refuses, the package stays, and the app explains GoldHEN's package installer. That is what happened in the only try on a PS4 (0.23.9 to 0.24.0, 2026-12-30): all three attempts were answered with 0x80990088, also after letting go of the old task and with FORCE_UPDATE. The user then installed the package with GoldHEN, and 0.24.0 started and deleted it. The next start deletes the package if that version runs, or says that it is not installed yet. The steps and error codes are in `logs/app.txt` after `installer:`.

When is a plugin-only release worth it? For a fix in what starts the mods: 260 KB from inside the app, no package to install and no restart of the Manager. Everything else needs the Manager's package, which brings its own plugin.

## Release contract

- `app.bytes` (up to 64 MiB) and `app.sha256` describe the package. Without them the app can only announce the version. Managers before 0.24.0 ignore them.

- Keep the normal shared `VERSION` build. `make -C app -j2 pkg` emits schema 2 `release-manifest.json`. Combined releases still work: an older compatible Manager can install just the plugin.
- For a plugin-only release, keep `app.version` at the latest published Manager package version and set `plugin.version` to the new plugin banner. Publish the manifest as a latest-release asset and `orbeats.prx` under **`v<plugin.version>`**. Set `plugin.bytes` to its exact size (1–2,000,000), `plugin.sha256` to its lowercase SHA-256. Never replace a released version. Managers predating this fix look under `v<app.version>`: use a combined release to reach them.
- Use numeric `major.minor.patch`. A cached offer is not permission to write: Manager rechecks the manifest, size, digest, banner and required feature markers. A changed offer needs a new check. The previous plugin is kept as `/data/orbeats/previous-orbeats.prx`.
- In `orbeats-mods`, bump the mod's own version and regenerate the schema 1 index and immutable files via its build. `orbeats` is the minimum **installed plugin**, not Manager. Use `CUSA12878 2.04` for `game`, safe relative asset paths, exact bytes (up to 4 MiB) and lowercase SHA-256. Unknown local mod versions are not overwritten. No Manager release is needed for a compatible mod.

Offline checks from the repository root (built-in fake console and HTTP replies, no GitHub or PS4):

```sh
make -C app -j2 host
env -u ORBEATS_ONLINE python3 -m pytest -q app/tests/test_app.py -k 'independent_updates or combined_release or plugin_news or rejected_'
```
