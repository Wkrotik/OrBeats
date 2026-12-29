// Turns PC models (.saber, .plat, .avatar, .bloq), VRM characters and ReeSabers presets into the .bsm files that the mod Custom Models shows (bsm.h, the same file as in the mod).
#pragma once
#include "util.h"

namespace orb {

enum ModelKind { SABER, STAGE, CHARACTER, NOTES };
inline constexpr int MODEL_KINDS = 4;
struct ModelFile {
    Bytes data;  // The .bsm file.
    int kind = SABER;
    std::string name, author;
    int vertices = 0, triangles = 0, before = 0;  // `before`: vertices of the original.
    std::vector<std::string> missing;             // What could not be kept, in words for the player.
};
bool isModel(const std::string& fileName);  // By its ending.
ModelFile convertModel(const std::string& fileName, std::string_view data);  // Throws Refuse.
struct ModelInfo {
    int kind = SABER;
    std::string name, author;
};
ModelInfo readModel(std::string_view bsm);  // Throws Refuse. The start of the file is enough.

}  // namespace orb
