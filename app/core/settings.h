// The switches on the Settings page.
#pragma once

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
void saveSettings(const Settings& settings);

}  // namespace orb
