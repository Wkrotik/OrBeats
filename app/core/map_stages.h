// Maps that ask for a custom stage, as SongCore and CustomPlatforms do it on PC.
#pragma once
#include "http.h"
#include "library.h"

namespace orb {

void updateMapStages();  // Tells the plugin which song wants which stage. After every change of the library.
bool hasStage(const std::string& name);
bool getStage(Http& http, const std::string& name);  // Finds it on BeatMods and installs it. False when it is not there or can't be converted.

}  // namespace orb
