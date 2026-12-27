// The switches on the Settings page.
#pragma once

namespace orb {

struct Settings {
    bool hideUnsupported = true;  // In Discover.
    // For the plugin, which reads them when Beat Saber starts.
    bool songs = true, ownTab = true, scoresaber = true, skipHealthWarning = true, hidePromotion = true;
};
Settings loadSettings();  // A missing or damaged file means the defaults.
void saveSettings(const Settings& settings);

}  // namespace orb
