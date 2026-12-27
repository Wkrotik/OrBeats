// Hook targets of the custom data layer (Chroma colours, Noodle Extensions draft). Included by main.c.
#define NX_TARGET_IDS \
    T_NX_V3_JSON, T_NX_V2_JSON, T_NX_V3_SAVE, T_NX_V2_SAVE, T_NX_NOTE_CUT, T_NX_NOTE_MISSED, T_NX_NOTE_STARTJUMP, \
    T_NX_NOTE_INIT, T_NX_MV_INIT, T_NX_OBST_INIT, T_CH_NOTE_VIS, T_CH_SPAWN_FX, T_CH_LIGHT, T_CH_EV_COPY, T_PF_OBST_UPDATE, T_PF_SPARKLE, T_PF_HEAD, T_PF_HAPTIC, T_AN_NOTE_UPDATE, T_CH_RING, T_CH_LASER, T_SL_SPAWN, T_SL_BURST, T_SL_COPY, T_SL_INIT, T_SL_UPDATE, T_BOX_REFRESH, T_GC_INSTALL, T_NX_OBST_LEN, T_NX_PLAYER_XF
#define NX_TARGET_ROWS \
    [T_NX_V3_JSON] = { "BeatmapDataLoaderVersion3.BeatmapDataLoader.GetBeatmapDataFromSaveDataJson", 0x9E7FD0, \
                       "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54\x53\x50\x80\x3d", 16, "BeatmapDataLoaderVersion3.BeatmapDataLoader$$GetBeatmapDataFromSaveDataJson", 0, SIG(9, 1) }, \
    [T_NX_V2_JSON] = { "BeatmapDataLoaderVersion2_6_0AndEarlier.BeatmapDataLoader.GetBeatmapDataFromSaveDataJson", 0x9EE120, \
                       "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54\x53\x50\x80\x3d", 16, "BeatmapDataLoaderVersion2_6_0AndEarlier.BeatmapDataLoader$$GetBeatmapDataFromSaveDataJson", 0, SIG(9, 1) }, \
    [T_NX_V3_SAVE] = { "BeatmapDataLoaderVersion3.BeatmapDataLoader.GetBeatmapDataFromSaveData", 0x9E80D0, \
                       "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\xb8\x00\x00\x00", 20, "BeatmapDataLoaderVersion3.BeatmapDataLoader$$GetBeatmapDataFromSaveData", 0, SIG(10, 1) }, \
    [T_NX_V2_SAVE] = { "BeatmapDataLoaderVersion2_6_0AndEarlier.BeatmapDataLoader.GetBeatmapDataFromSaveData", 0x9EE220, \
                       "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\x88\x00\x00\x00", 20, "BeatmapDataLoaderVersion2_6_0AndEarlier.BeatmapDataLoader$$GetBeatmapDataFromSaveData", 0, SIG(9, 1) }, \
    [T_NX_NOTE_CUT] = { "BeatmapObjectManager.HandleNoteControllerNoteWasCut", 0x1B5AB00, \
                        "\x55\x48\x89\xe5\x41\x57\x41\x56\x53\x50\x48\x8b\x47\x30\x48\x89\xf3", 17, "BeatmapObjectManager$$HandleNoteControllerNoteWasCut", 0, SIG(2, 0) }, \
    [T_NX_NOTE_MISSED] = { "NoteController.SendNoteWasMissedEvent", 0x1B64410, \
                           "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54\x53\x50\x80\x3d", 16, "NoteController$$SendNoteWasMissedEvent", 0, SIG(0, 0) }, \
    [T_NX_NOTE_STARTJUMP] = { "NoteController.HandleNoteDidStartJump", 0x1B6B510, \
                              "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54\x53\x50\x80\x3d", 16, "NoteController$$HandleNoteDidStartJump", 0, SIG(0, 0) }, \
    [T_NX_NOTE_INIT] = { "NoteController.Init", 0x1B63310, \
                         "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x83\xec\x48\x48\x8b\x05", 20, "NoteController$$Init", 0, SIG(6, 0) }, \
    [T_NX_OBST_INIT] = { "ObstacleController.Init", 0x1B75460, \
                         "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\x98\x00\x00\x00", 20, "ObstacleController$$Init", 0, SIG(2, 0) }, \
    [T_CH_NOTE_VIS] = { "ColorNoteVisuals.HandleNoteControllerDidInit", 0x1B677A0, \
                        "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x83\xec\x28\x48\x8b\x05", 20, "ColorNoteVisuals$$HandleNoteControllerDidInit", 0, SIG(1, 0) }, \
    [T_CH_SPAWN_FX] = { "BeatEffectSpawner.HandleNoteDidStartJump", 0x1C73CB0, \
                        "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\x98\x00\x00\x00", 20, "BeatEffectSpawner$$HandleNoteDidStartJump", 0, SIG(1, 0) }, \
    [T_CH_LIGHT] = { "LightSwitchEventEffect.HandleColorChangeBeatmapEvent", 0x1C8C1E0, \
                     "\x55\x48\x89\xe5\x41\x57\x41\x56\x53\x48\x83\xe4\xe0\x48\x81\xec\xc0\x00\x00\x00", 20, "LightSwitchEventEffect$$HandleColorChangeBeatmapEvent", 0, SIG(1, 0) }, \
    [T_CH_EV_COPY] = { "BasicBeatmapEventData.GetCopy", 0x3518A0, "\x55\x48\x89\xe5\x53\x48\x83\xec\x18\x80\x3d", 11, "BasicBeatmapEventData$$GetCopy", 0, SIG(0, 0) }, \
    [T_NX_OBST_LEN] = { "ObstacleController.GetObstacleLength", 0x1B75E60, "\x55\x48\x89\xe5\x41\x56\x53\x48\x83\xec\x30\x80\x3d", 13, "ObstacleController$$GetObstacleLength", 0, SIG(0, 0) }, \
    [T_NX_PLAYER_XF] = { "PlayerTransforms.Update", 0x1D107C0, "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x54\x53\x48\x83\xec\x30", 15, "PlayerTransforms$$Update", 0, SIG(0, 0) }, \
    [T_PF_OBST_UPDATE] = { "ObstacleController.ManualUpdate", 0x1B586D0, \
                           "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x54\x53\x48\x83\xec\x40", 15, "ObstacleController$$ManualUpdate", 0, SIG(0, 0) }, \
    [T_PF_SPARKLE] = { "ObstacleSaberSparkleEffectManager.Update", 0x1C79560, "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\x88", 17, "ObstacleSaberSparkleEffectManager$$Update", 0, SIG(0, 0) }, \
    [T_PF_HEAD] = { "PlayerHeadAndObstacleInteraction.Update", 0x1D0F6A0, "\x55\x48\x89\xe5\x41\x56\x53\x80\x3d", 9, "PlayerHeadAndObstacleInteraction$$Update", 0, SIG(0, 0) }, \
    [T_PF_HAPTIC] = { "ArcAndObstacleHapticEffectManager.Update", 0x1C62080, "\x55\x48\x89\xe5\x53\x50\x48\x8b\x47\x48\x48\x89\xfb\x80\x78\x21\x00", 17, "ArcAndObstacleHapticEffectManager$$Update", 0, SIG(0, 0) }, \
    [T_AN_NOTE_UPDATE] = { "NoteController.Update", 0x1B6B1E0, \
                           "\x48\x8b\x07\x48\x8b\x88\x38\x02\x00\x00\x48\x8b\xb0\x40\x02\x00\x00", 17, "NoteController$$Update", 0, SIG(0, 0) }, \
    [T_CH_RING] = { "TrackLaneRingsRotationEffectSpawner.HandleBeatmapEvent", 0x1CA0390, \
                    "\x55\x48\x89\xe5\x41\x57\x41\x56\x53\x48\x83\xec\x18\x8b\x47\x34", 16, "TrackLaneRingsRotationEffectSpawner$$HandleBeatmapEvent", 0, SIG(1, 0) }, \
    [T_CH_LASER] = { "LightRotationEventEffect.HandleBeatmapEvent", 0x1C8B9E0, \
                     "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x54\x53\x48\x83\xec\x30", 15, "LightRotationEventEffect$$HandleBeatmapEvent", 0, SIG(1, 0) }, \
    [T_NX_MV_INIT] = { "VariableMovementDataProvider.Init", 0x1B611C0, \
                       "\x55\x48\x89\xe5\x53\x50\xc4\x41\x38\x57\xc0\xc5\x78\x2e\xc4", 15, "VariableMovementDataProvider$$Init", 0, SIG(9, 0) }, \
    [T_SL_SPAWN] = { "BeatmapObjectSpawnMovementData.GetSliderSpawnData", 0x1B5CB70, \
                     "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x83\xec\x68", 17, "BeatmapObjectSpawnMovementData$$GetSliderSpawnData", 0, SIG(1, 0) }, \
    [T_SL_BURST] = { "BurstSliderSpawner.ProcessSliderData", 0x1B5D0A0, \
                     "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\xd8\x00\x00\x00", 20, "BurstSliderSpawner$$ProcessSliderData", 0, SIG(5, 1) }, \
    [T_SL_COPY] = { "SliderData.GetCopy", 0x355B60, \
                    "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x83\xec\x48", 17, "SliderData$$GetCopy", 0, SIG(0, 0) }, \
    [T_SL_INIT] = { "SliderController.Init", 0x1C53690, \
                    "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x83\xec\x68", 17, "SliderController$$Init", 0, SIG(5, 0) }, \
    [T_SL_UPDATE] = { "SliderController.ManualUpdate", 0x1C56690, \
                      "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x83\xec\x18", 17, "SliderController$$ManualUpdate", 0, SIG(0, 0) }, \
    [T_BOX_REFRESH] = { "ParametricBoxController.Refresh", 0x19987D0, \
                        "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x54\x53\x48\x83\xec\x60", 15, "ParametricBoxController$$Refresh", 0, SIG(0, 0) }, \
    [T_GC_INSTALL] = { "GameplayCoreInstaller.InstallBindings", 0x1D251D0, \
                       "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\x88\x00\x00\x00", 20, "GameplayCoreInstaller$$InstallBindings", 0, SIG(0, 0) },
