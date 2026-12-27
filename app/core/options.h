// The small files in which the game keeps what the options of its mods are set to, separate for each PS4 profile (plugin/addons/options.c does the same).
#pragma once
#include <string>
#include <vector>

namespace orb {

std::vector<std::string> optionFolders();  // The shared one and those of all profiles, for what is removed from the PS4.

}  // namespace orb
