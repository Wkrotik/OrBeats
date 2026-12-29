// The switches of the Settings section.
#pragma once
#include <string>

namespace orb {

struct Settings {
    bool hideUnsupported = true;  // In Discover.
    bool automaticPacks = true;   // Music styles and the newest songs as packs in the game.
};
Settings loadSettings();  // A missing or damaged file means the defaults.
Settings loadFormerSettings(const std::string& pluginFile);  // Up to 0.8 the plugin had a file of its own.
void saveSettings(const Settings& settings);

}  // namespace orb
