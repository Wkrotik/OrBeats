// The switches of the Mods and Settings sections. The plugin reads the same file, and its Mods page in the game can change it.
#pragma once
#include <string>

namespace orb {

struct Settings {
    bool hideUnsupported = true;  // In Discover.
    bool automaticPacks = true;   // Music styles and the newest songs as packs in the game.
    // For the plugin, which reads them when Beat Saber starts.
    bool songs = true, ownTab = true, scoresaber = true, skipHealthWarning = true, hidePromotion = true;
    bool mods = false;  // Experimental. The converter uses it, too.
    bool modsPage = true, customModels = true, replays = true, camera = false;  // Add-ons inside the game.
};
Settings loadSettings();  // A missing or damaged file means the defaults.
Settings loadFormerSettings(const std::string& pluginFile);  // Up to 0.8 the plugin had a file of its own.
void saveSettings(const Settings& settings);

}  // namespace orb
