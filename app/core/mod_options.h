// What the options of the mods are set to. The Mods page in the game reads and writes the same small files (plugin/addons).
#pragma once
#include <string>
#include <vector>

namespace orb {

struct ModOptions {
    std::string saber, stage, character;  // Names of files without their ending. Empty: the game's own.
    bool seeBody = true;
    std::string menuCamera, songCamera;   // The same. Empty: the TV shows what the headset shows.
    bool replayThird = false;
    std::string& model(int kind) { return kind == 0 ? saber : kind == 1 ? stage : character; }
};
ModOptions loadModOptions();
void saveModOptions(const ModOptions& options);  // Throws Refuse.
std::vector<std::string> cameraFiles();          // Names without their ending.

}  // namespace orb
