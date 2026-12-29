// Mods from the mod repository: the list there, and the ones on this PS4. Each is a small GoldHEN plugin that the OrBeats plugin starts.
#pragma once
#include <map>
#include "http.h"

namespace orb {

struct ModCard {
    std::string id, name, author, version, description, license, origin, warning;
    std::string needs;               // The oldest OrBeats that can run it.
    std::string file, sha256;        // The address below MOD_SOURCE.
    std::string picture;             // The full address, or a path on this PS4.
    size_t bytes = 0;
    std::map<std::string, std::string> dependencies;  // mod id -> minimum version
    std::vector<std::string> provides, conflicts;  // Capability names, not package IDs.
    std::string component;  // Other installed mods embedding the same engine should update together.
    bool options = false;   // Has some that the player changes in the game.
    std::string problem;  // Installed file or registration problem, not a catalog claim.
    bool failedStart = false;
};
// A folder on the internet with index.json. A path on this computer works, too, for tests and for people who make mods.
extern std::string MOD_SOURCE;
std::vector<ModCard> fetchMods(Http& http);
std::vector<ModCard> parseMods(const Value& index);  // Leaves out what this version can't read.
bool canRun(const ModCard& card, const std::string& pluginVersion);
bool canRun(const ModCard& card);  // Preview against the bundled plugin before first setup.

std::vector<ModCard> loadMods();  // On this PS4, by name.
std::vector<ModCard> planMods(const std::vector<ModCard>& requested, const std::vector<ModCard>& catalog,
                              const std::vector<ModCard>& installed, const std::string& plugin);
std::vector<ModCard> planRemoval(const std::vector<ModCard>& requested, const std::vector<ModCard>& installed);
struct ModFiles {
    Bytes plugin, picture;
};
ModFiles downloadMod(Http& http, const ModCard& card, const Http::Progress& progress);
void installMod(const ModCard& card, const ModFiles& files);  // Checks the hash before writing. Also for updates.
bool provided(const std::string& capability);                // Whether a mod on this PS4 offers it, such as "songs".
void installProviders(Http& http, const std::vector<std::string>& capabilities);  // For each, the first mod in the repository that does, with what it needs. Not those that are there.
void removeMod(const std::string& id);                       // With its options.

}  // namespace orb
