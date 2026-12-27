// OrBeats' folder on the PS4, and bringing in the files of older versions.
#pragma once
#include <include/folders.h>

#include <string>

namespace orb {

inline const std::string HOME = ORB_HOME;
void moveIntoOneFolder();   // Up to 0.8 the files were in four places. Throws Refuse; trying again goes on where it stopped.
void removeFormerFiles();   // Logs and leftovers in the old places, and their folders when nothing else is in them.

void removeTree(const std::string& path);  // A folder with everything in it. What can't be deleted stays.
void removeOneFolder();     // Everything in it: songs, models, replays and settings. Throws Refuse when something is left.

}  // namespace orb
