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
void fetchLatest(Http& http, SetupState& state);    // Reads the newest release's version numbers.

// Exposed for tests.
std::string pluginVersion(const Bytes& file);
Bytes enablePlugin(const Bytes& ini);  // Keeps every other byte.
bool isNewer(const std::string& a, const std::string& b);

}  // namespace orb
