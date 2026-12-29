#include "former_parts.h"

#include <include/folders.h>

#include <algorithm>

#include "mods.h"
#include "platform.h"
#include "setup.h"

namespace orb {

using namespace platform;

namespace {
struct Part {
    const char* key;
    bool normal;     // What a missing key meant.
    const char *id, *name;
    const char* option;  // Of a mod with several of these parts: what to write when this one was off.
};
constexpr Part PARTS[] = {{"scoresaber", true, "leaderboards", "Leaderboards", nullptr}, {"replays", true, "replays", "Replays", nullptr}, {"camera", false, "tv-camera", "TV Camera", nullptr},
                          {"skip_health_warning", true, "menu-extras", "Menu Extras", "health 0\n"}, {"hide_promotion", true, "menu-extras", "Menu Extras", "banner 0\n"},
                          {"mods", false, "noodle-extensions", "Noodle Extensions", nullptr}, {"mods", false, "mapping-extensions", "Mapping Extensions", nullptr},
                          {"mods", false, "chroma", "Chroma", nullptr}};

Value readSwitches(const std::string& path) {
    try {
        if (auto raw = readFile(path, 65536))
            if (Value values = parseJson(*raw); values.object()) return values;
    } catch (const std::exception&) {  // Damaged: as if everything had its usual value.
    }
    return Value(Object{});
}
}  // namespace

std::vector<std::string> formerParts(const std::string& pluginVersion) {
    std::vector<std::string> out;
    if (pluginVersion.empty() || !isNewer("0.11.0", pluginVersion)) return out;
    const Value now = readSwitches(ORB_SETTINGS), before = readSwitches("/data/GoldHEN/AFR/CUSA12878/settings.json");  // The second one up to 0.8.
    // Up to 0.8080 there were two plugins, and the second one had a file for this.
    const auto health = readFile("/data/GoldHEN/plugins/orbeats-extras-health.txt", 4096);
    const bool keepsWarning = health && *health != "ORBEATS_EXTRAS_HEALTH_V1\n";
    std::string off;
    for (const Part& part : PARTS) {
        const Value *a = now.find(part.key), *b = before.find(part.key), *v = b && b->boolean() ? b : a;
        const bool on = (v && v->boolean() ? v->flag() : part.normal) && !(keepsWarning && std::string(part.key) == "skip_health_warning");
        if (on && !contains(out, std::string(part.id))) out.push_back(part.id);
        if (!on && part.option) off += part.option;
    }
    const std::string options = ORB_CHOSEN "/mod-menu-extras.txt";
    if (!off.empty() && contains(out, std::string("menu-extras")) && !exists(options)) {
        makeFolder(ORB_HOME), makeFolder(ORB_CHOSEN);
        writeFile(options, off);
    }
    return out;
}

std::string bringFormerParts(Http& http, const std::vector<std::string>& ids) {
    if (!exists(ORB_CHOSEN "/mod-tv-camera.txt")) renameFile(ORB_CHOSEN "/camera.txt", ORB_CHOSEN "/mod-tv-camera.txt");
    if (auto view = readFile(ORB_CHOSEN "/replay.txt", 64)) {
        if (!exists(ORB_CHOSEN "/mod-replays.txt")) writeFile(ORB_CHOSEN "/mod-replays.txt", startsWith(*view, "third") ? "view 1\n" : "view 0\n");
        removeFile(ORB_CHOSEN "/replay.txt");
    }
    std::vector<std::string> failed;
    std::vector<ModCard> all;
    auto mine = loadMods();
    std::string why;
    try {
        if (!ids.empty()) all = fetchMods(http);
    } catch (const Cancelled&) {
        throw;
    } catch (const std::exception& e) {
        why = e.what();
    }
    for (const std::string& id : ids) {
        auto same = [&](const ModCard& m) { return m.id == id; };
        if (std::any_of(mine.begin(), mine.end(), same)) continue;
        const auto card = std::find_if(all.begin(), all.end(), same);
        try {
            if (card == all.end()) throw Refuse(why.empty() ? "it is not in the mod repository" : why);
            for (const auto& step : planMods({*card}, all, mine, checkSetup().plugin.installed)) {
                installMod(step, downloadMod(http, step, {}));
                mine = loadMods();
            }
        } catch (const Cancelled&) {
            throw;
        } catch (const std::exception& e) {
            log("the mod " + id + " was not installed: " + e.what());
            failed.push_back(std::find_if(std::begin(PARTS), std::end(PARTS), [&](const Part& p) { return p.id == id; })->name);
        }
    }
    return join(failed, ", ");
}

}  // namespace orb
