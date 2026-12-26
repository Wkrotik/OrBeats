# Next release — unreleased changes

Pipeline 0.5404 and web interface 0.7.41. Desktop, Main and Extras versions are unchanged.

- Fix many false import refusals of vanilla maps, including the maps in issue #6 that could be identified.
- Ask before installing a map that cannot be converted 1:1, listing exactly what would change.
- Use the companion from an Android phone or iPhone on the same network, with a layout made for it.
- Redraw Chroma lighting with the light colours of the PS4, and restore colour boosts in V2 maps.
- Fix ScoreSaber lookups for newly installed V4 maps.
- Shipped importers moved to `orbeats/tools`; metadata rules and offline conversion each have
  one implementation. See the [pipeline changelog](../../orbeats/CHANGELOG-PIPELINE.md) and
  [web changelog](../../orbeats/webapp/CHANGELOG-WEBAPP.md).
- Remove the replaced web interface (slot deploys, batches, Beat Sage, feature-flag and backup pages).
  `backup-orbeats-files.py` remains available from the command line.
- Host tests that need user-owned inputs skip by name, and CI runs every test module.

Before release:

- Play a map with single-slice chains on PS4 (BeatSaver 53b1e or 536ce).
- Install and play one map with agreed changes (BeatSaver 12b83 dims colours; 1818c removes one light event).
- Compare a redrawn Chroma map with its PC original (BeatSaver 56ad9 and 200bd), and the boosts of 25b61.
- Pair a real Android phone and iPhone, including through the Windows firewall prompt.
- Rebuild and check the Windows installer, since packaged file locations changed.
- Update the pinned `linuxdeploy-plugin-appimage` in `desktop/development/appimage-linux-tools.json`.
  Upstream replaced that file, so `setup_appimage.py` correctly refuses it and no AppImage can be packed.
