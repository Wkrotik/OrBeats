// The GoldHEN plugin and the one-time song template.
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
enum class Template { Missing, Requested, Ready };
struct SetupState {
    PluginState plugin;
    Template songTemplate = Template::Missing;
    std::string latestApp;
    bool justFinished = false;  // The template was completed by this look.
    std::string problem;  // Something the player has to look at.
    bool pluginReady() const { return plugin.fits && plugin.enabled; }
    bool ready() const { return pluginReady() && songTemplate == Template::Ready; }
};

// Also finishes the template step when Beat Saber has copied the song since the last look.
SetupState checkSetup();
void installPlugin(Http* http, SetupState& state);  // The bundled file, or a newer one from GitHub when `latest` is known.
void requestTemplate();                             // Asks the plugin to copy one song when Beat Saber starts next.
void fetchLatest(Http& http, SetupState& state);    // Reads the newest release's version numbers.
Bytes readTemplate();

// Exposed for tests.
std::string pluginVersion(const Bytes& file);
Bytes enablePlugin(const Bytes& ini);  // Keeps every other byte.
bool isNewer(const std::string& a, const std::string& b);

}  // namespace orb
