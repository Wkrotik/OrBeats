#include "mods.h"

#include <algorithm>
#include <set>

#include "library.h"
#include "options.h"
#include "platform.h"
#include "plugin_list.h"
#include "setup.h"

namespace orb {

using namespace platform;

std::string MOD_SOURCE = "https://raw.githubusercontent.com/Wkrotik/orbeats-mods/main/";
static const std::string FOLDER = ORB_MODS "/";
static constexpr size_t MOST_BYTES = 4 << 20;

static Bytes fetch(Http& http, const std::string& path, size_t limit, const Http::Progress& progress = {}) {
    if (startsWith(MOD_SOURCE, "https://")) return http.get(MOD_SOURCE + path, limit, progress);
    if (auto file = readFile(MOD_SOURCE + path, limit)) return *file;
    throw Refuse(path + " is missing");
}

static bool validId(const std::string& id) { return !id.empty() && id.size() <= 32 && id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-") == id.npos; }
static bool validPath(const std::string& path) { return !path.empty() && path[0] != '/' && path.find("..") == path.npos && path.find_first_of(" \r\n:?#") == path.npos; }

static std::optional<ModCard> parseMod(const Value& row) {
    ModCard m;
    m.id = row.textOr("id", ""), m.name = row.textOr("name", ""), m.author = row.textOr("author", ""), m.version = row.textOr("version", "");
    m.description = row.textOr("description", ""), m.license = row.textOr("license", ""), m.origin = row.textOr("origin", ""), m.needs = row.textOr("orbeats", ""), m.warning = row.textOr("warning", "");
    m.file = row.textOr("file", ""), m.sha256 = row.textOr("sha256", ""), m.picture = row.textOr("picture", "");
    if (const Value* bytes = row.find("bytes"); bytes && bytes->integer() && bytes->whole() > 0) m.bytes = size_t(bytes->whole());
    if (!validId(m.id) || m.name.empty() || m.version.empty() || !validPath(m.file) || m.sha256.size() != 64 || !m.bytes || m.bytes > MOST_BYTES) return std::nullopt;
    return m;
}
std::vector<ModCard> parseMods(const Value& index) {
    if (!index.get("schema").is(1)) throw Refuse("The list of mods needs a newer OrBeats.");
    std::vector<ModCard> out;
    std::set<std::string> ids;
    for (const Value& row : index.at("mods").items())
        if (auto mod = parseMod(row); mod && ids.insert(mod->id).second) {
            if (validPath(mod->picture)) mod->picture = MOD_SOURCE + mod->picture + "?" + mod->version;  // A new version can have a new picture.
            else mod->picture.clear();
            if (!startsWith(MOD_SOURCE, "https://")) mod->picture = mod->picture.substr(0, mod->picture.find('?'));
            out.push_back(*mod);
        }
    return out;
}
std::vector<ModCard> fetchMods(Http& http) { return parseMods(parseJson(fetch(http, "index.json", 1 << 20))); }
bool canRun(const ModCard& card) { return card.needs.empty() || !isNewer(card.needs, APP_VERSION); }

std::vector<ModCard> loadMods() {
    std::vector<ModCard> out;
    for (const std::string& name : listFolder(ORB_MODS)) {
        if (name[0] == '.' || !endsWith(name, ".prx") || !validId(name.substr(0, name.size() - 4))) continue;
        const std::string id = name.substr(0, name.size() - 4);
        ModCard mod;
        try {
            if (auto text = readFile(FOLDER + id + ".json", 1 << 16))
                if (auto read = parseMod(parseJson(*text)); read && read->id == id) mod = *read;
        } catch (const std::exception& e) {
            log("the facts about the mod " + id + " can't be read: " + e.what());
        }
        if (mod.id.empty()) mod.id = mod.name = id;  // Copied here by hand, for example.
        mod.picture = exists(FOLDER + id + ".png") ? FOLDER + id + ".png" : "";
        out.push_back(mod);
    }
    std::sort(out.begin(), out.end(), [](const ModCard& a, const ModCard& b) { return a.name < b.name; });
    return out;
}

ModFiles downloadMod(Http& http, const ModCard& card, const Http::Progress& progress) {
    if (!canRun(card)) throw Refuse("it needs OrBeats " + card.needs + " or newer");
    ModFiles out;
    out.plugin = fetch(http, card.file, MOST_BYTES, progress);
    try {
        if (startsWith(card.picture, MOD_SOURCE)) out.picture = fetch(http, card.picture.substr(MOD_SOURCE.size()), MOST_BYTES);
    } catch (const Refuse& e) {  // It works without.
        log("no picture for the mod " + card.id + ": " + e.what());
    }
    return out;
}

void installMod(const ModCard& card, const ModFiles& files) {
    if (!validId(card.id) || !canRun(card)) throw Refuse("this mod cannot be installed");
    if (files.plugin.size() != card.bytes || sha256(files.plugin) != card.sha256) throw Refuse("the download does not match its checksum. Nothing was installed. Try again in a few minutes");
    if (!makeFolder(HOME) || !makeFolder(ORB_MODS)) throw Refuse("the PS4 could not create the folder " ORB_MODS);
    const std::string path = FOLDER + card.id + ".prx";
    listMod(readFile(PLUGIN_LIST, 1 << 20).value_or(""), path);  // Refuses a damaged list before anything is written.
    if (!files.picture.empty()) replaceFile(FOLDER + card.id + ".png", files.picture);
    replaceFile(FOLDER + card.id + ".json", writeJson(Object{{"id", card.id}, {"name", card.name}, {"author", card.author}, {"version", card.version}, {"description", card.description},
                                                             {"license", card.license}, {"origin", card.origin}, {"orbeats", card.needs}, {"warning", card.warning}, {"file", card.file}, {"sha256", card.sha256},
                                                             {"bytes", int64_t(card.bytes)}}));
    replaceFile(path, files.plugin);
    changePluginList([&](const Bytes& ini) { return contains(listedMods(ini), path) ? ini : listMod(ini, path); });
}

void removeMod(const std::string& id) {
    if (!validId(id)) throw Refuse("this is not a mod of OrBeats");
    const std::string path = FOLDER + id;
    changePluginList([&](const Bytes& ini) { return unlistMod(ini, path + ".prx"); });
    if (!removeFile(path + ".prx") && exists(path + ".prx")) throw Refuse("the PS4 could not delete " + path + ".prx");
    for (const std::string& rest : {path + ".json", path + ".png"}) removeFile(rest);
    for (const std::string& folder : optionFolders()) removeFile(folder + "/mod-" + id + ".txt");
    removeFolder(ORB_MODS);  // When it was the last one.
}

}  // namespace orb
