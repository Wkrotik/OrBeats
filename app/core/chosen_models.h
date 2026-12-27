// The current player's saber, stage, character and notes. The Mods page reads and writes the same files (plugin/addons/models.c).
#pragma once
#include <string>

namespace orb {

struct ChosenModels {  // Names of files without their ending. Empty: the game's own.
    std::string saber, stage, character, notes;
    std::string& of(int kind) { return kind == 0 ? saber : kind == 1 ? stage : kind == 2 ? character : notes; }
};
ChosenModels loadChosenModels();
void saveChosenModels(const ChosenModels& chosen);  // Throws Refuse.
void forgetModel(int kind, const std::string& file);  // One that is removed: nobody on this PS4 uses it any more.

}  // namespace orb
