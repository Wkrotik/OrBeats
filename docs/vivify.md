# Vivify on the PS4: what is known, and what is missing

State: 2026-12-29. Nothing of this has run on a PS4. Of 182 test maps, five need Vivify.

[Vivify](https://github.com/Aeroluna/Vivify) (MIT, `747c13f`) shows a map's own objects, animations and screen effects. They come in a Unity bundle beside the map. Its events are ordinary work: about 8,800 lines of C#, and most of what they call is in the game already (bundles, animators, render textures, `Blit`). The map engine in `orbeats-mods/map-mods` has the tracks and points that they need.

The hard part is the bundle. It has compiled shaders for PC (DXBC), sometimes for Quest (SPIR-V), and never for the PS4. Every one has to be translated:

    DXBC ─ dxbc-spirv (MIT) ─> SPIR-V ─ opengnm-psbc (MIT) ─> PS4 code ─ into Unity's own shader format

| Step | State |
| --- | --- |
| Read the shaders of a PC bundle | Works, tried with 3 maps |
| DXBC to SPIR-V | Works, 4 shaders of real maps pass the validator |
| SPIR-V to PS4 code | Stopped before at the 64-bit pointers of these shaders. The compiler's source of 2026-10 allows them; not built and tried yet |
| Unity's format for PS4 shaders | Understood: all 380 programs of 8 shaders of the game can be taken apart and put together again byte for byte, with the right checksum |
| Give the code Unity's inputs instead of the compiler's own | A change of the compiler was started for its older version |
| Does Unity on the PS4 accept a changed shader? | **Unknown, and it decides everything.** Smallest test: one of the game's own shaders, repacked with a changed colour |
| Rest of the bundle (textures, meshes, platform number) | Not started. The Manager reads such bundles already for custom models |
| Speed in PSVR | Unknown. Some maps have 32 shaders with 90 programs each |

Without translated shaders, only shapes and pictures could be shown with the game's shaders. Most of these maps would look wrong, so that is no goal of its own.

For the small test, the game's own bundle `maincore_assets` is needed (shader `Custom/OverlayQuad`). It is not on this computer; the earlier work was done with a copy on a phone. It belongs into the ignored `private/`, never into git. The script that swaps the code of one program is `ps4-shader-repack.py`, in the research folder of the archive of 2026-12-27 below `temp/`.

Order: build the compiler and translate the shaders of the three known maps; the small test on the PS4; the bundle converter in the Manager; then the events, starting with the six that these maps use: InstantiatePrefab, DestroyObject, AnimateTrack, AssignObjectPrefab, SetRenderingSettings and AssignTrackParent.

Not to be used: `trail-b1az3r/vivify-quest`. Its license forbids work with Claude. `Gay-Axolotl/Vivify-Quest` has no license.
