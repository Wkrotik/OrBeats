// Where OrBeats keeps its files on the PS4. The app and the plugin both use this list, so everything stays in one folder.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#define ORB_HOME "/data/orbeats"
#define ORB_PLUGIN ORB_HOME "/orbeats.prx"
#define ORB_ICON ORB_HOME "/icon.png"
#define ORB_SETTINGS ORB_HOME "/settings.json"  // The app's and the plugin's.
#define ORB_SONGS ORB_HOME "/songs"
#define ORB_MAP_STAGES ORB_SONGS "/stages.txt"  // Lines of a song's id and the stage it asks for.
#define ORB_SABERS ORB_HOME "/models/sabers"
#define ORB_NOTES ORB_HOME "/models/notes"
#define ORB_STAGES ORB_HOME "/models/stages"
#define ORB_CHARACTERS ORB_HOME "/models/characters"
#define ORB_MODS ORB_HOME "/mods"  // From the mod repository: plugins of their own.
#define ORB_CAMERA ORB_HOME "/camera"
#define ORB_REPLAYS ORB_HOME "/replays"
#define ORB_CHOSEN ORB_HOME "/chosen"  // What the options of the mods are set to: small text files.
#define ORB_CHOSEN_OWN ORB_CHOSEN "/%08x"  // The same for one PS4 profile, by its number. A file that is missing here is taken from ORB_CHOSEN.
#define ORB_IS_PROFILE(number) ((number) > 255)  // Smaller ones are the system and "everyone".
#define ORB_LOGS ORB_HOME "/logs"
