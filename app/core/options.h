// The small files in which the game keeps what the options of its mods are set to, separate for each PS4 profile (plugin/addons/options.c does the same).
#pragma once
#include <string>
#include <vector>

namespace orb {

// Names are such as "models.txt".
std::string readOption(const std::string& name);  // Of the profile that uses the app, or else the shared one. Empty when there is none.
void writeOption(const std::string& name, const std::string& text);  // For this profile. Throws Refuse.
std::vector<std::string> optionFolders();  // The shared one and those of all profiles, for what is removed from the PS4.

}  // namespace orb
