// The models on this PS4: the plugin's .bsm files, with a picture and a few facts next to each.
#pragma once
#include "beatmods.h"

namespace orb {

struct OwnModel {
    int kind = SABER;
    std::string file;                  // Its name without ending, which the game shows, too.
    std::string name, author, id;      // The id on BeatMods, or empty.
    std::string picture;               // Path, or empty.
    std::string original;              // A PC file that was copied here by hand and is not converted yet: its path.
    std::vector<std::string> missing;  // What could not be kept.
    size_t bytes = 0;
};
std::vector<OwnModel> loadModels();  // By name.
// Both return the name in OwnModel::file. The original of a converted file stays as it is.
std::string installModel(const ModelCard& card, const ModelFile& made, const Bytes& picture);
std::string convertOwnModel(const OwnModel& model);
void removeModel(const OwnModel& model);

std::string modelFileName(const std::string& name);  // What the PS4's disk and the plugin accept.

}  // namespace orb
