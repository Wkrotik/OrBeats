// What a map's Info.dat says beyond the game's own fields, as Quest SongCore reads it (TryGetBasicLevelDetails).
#pragma once
#include "json.h"

namespace orb {

// {"characteristics": {"Standard": {"label", "icon", "difficulties": {"ExpertPlus": {"label", "environmentType", "oneSaber", "rotationLines",
// "requirements", "suggestions", "warnings", "information", "colors": {"colorLeft": [r, g, b, a]}}}}}, "contributors": [{"name", "role", "icon"}]}
// Only what the map gives: an empty object when that is nothing. Never throws for odd custom data.
Value songDetails(const Value& info, bool v4);

}  // namespace orb
