// The GoldHEN plugin that Beat Saber needs for the songs.
#pragma once
#include "http.h"
#include "util.h"

namespace orb {

struct PluginState {
    std::string installed, bundled, latest;  // Versions; empty when missing or unknown.
    bool fits = false;                       // Understands this app's songs and settings.
    bool enabled = false;                    // Listed for Beat Saber in plugins.ini, without its former parts.
    std::string offer() const;               // The newest version that can be installed now, or empty.
};
struct SetupState {
    PluginState plugin;
    std::string latestApp;
    std::string problem;  // Something the player has to look at.
    bool ready() const { return plugin.fits && plugin.enabled; }
};

SetupState checkSetup();
void installPlugin(Http* http, SetupState& state);  // The bundled file, or a newer one from GitHub when `latest` is known.
void removeEverything();  // The line in plugins.ini, then OrBeats' folder. The app itself is deleted from the PS4's home screen.

// What is known about newer versions of the app, kept between starts.
struct News {
    int64_t checked = 0;    // When it last asked, in seconds since 1970.
    std::string app, told;  // The newest version, and the one that the player was told about.
    std::string plugin;     // An offer only. Always recheck the manifest before installing.
    std::string toldPlugin; // The plugin that the player was told about.
    std::string pending;    // The app's version that was given to the PS4's installer.
};
News loadNews();
void saveNews(const News& news);
void fetchLatest(Http& http, SetupState& state);    // Reads the newest release's version numbers.
std::string appPackage(const std::string& version);  // Where its package goes: GoldHEN's package installer looks there, too.
void downloadApp(Http& http, const std::string& version, const Http::Progress& progress);  // Checks everything before it writes.
void installApp(const std::string& version);  // Throws Refuse when the PS4 does not take it. The package stays.

bool validVersion(const std::string& text);  // Release and mod versions, not old two-part plugin banners.
std::string pluginVersion(const Bytes& file);
bool isNewer(const std::string& a, const std::string& b);

}  // namespace orb
