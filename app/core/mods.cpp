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
static bool validPath(const std::string& path) {
    return !path.empty() && path[0] != '/' && path.find("..") == path.npos &&
           path.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_./") == path.npos;
}

static std::optional<ModCard> parseMod(const Value& row) {
    ModCard m;
    m.id = row.textOr("id", ""), m.name = row.textOr("name", ""), m.author = row.textOr("author", ""), m.version = row.textOr("version", "");
    m.description = row.textOr("description", ""), m.license = row.textOr("license", ""), m.origin = row.textOr("origin", ""), m.needs = row.textOr("orbeats", ""), m.warning = row.textOr("warning", "");
    m.file = row.textOr("file", ""), m.sha256 = row.textOr("sha256", ""), m.picture = row.textOr("picture", "");
    if (const Value* bytes = row.find("bytes"); bytes && bytes->integer() && bytes->whole() > 0) m.bytes = size_t(bytes->whole());
    if (!validId(m.id) || m.name.empty() || !validVersion(m.version) || !validVersion(m.needs) || !validPath(m.file) ||
        m.sha256.size() != 64 || m.sha256.find_first_not_of("0123456789abcdef") != m.sha256.npos || !m.bytes || m.bytes > MOST_BYTES) return std::nullopt;
    auto capabilities = [&](const char* key, std::vector<std::string>& names) {
        const auto* list = row.find(key);
        if (!list) return true;
        if (!list->array() || list->items().size() > 32) return false;
        for (const auto& entry : list->items()) {
            if (!entry.text()) return false;
            const auto& name = entry.str();
            if (name.empty() || name.size() > 64 || name.front() == '.' || name.back() == '.' || name.find("..") != name.npos ||
                name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-.") != name.npos || contains(names, name)) return false;
            names.push_back(name);
        }
        return true;
    };
    if (!capabilities("provides", m.provides) || !capabilities("conflicts", m.conflicts)) return std::nullopt;
    if (const Value* options = row.find("options")) m.options = options->boolean() && options->flag();
    m.component = row.textOr("component", "");
    if (!m.component.empty() && !validId(m.component)) return std::nullopt;
    if (const Value* deps = row.find("dependencies")) {
        if (!deps->object() || deps->members().size() > 32) return std::nullopt;
        for (const auto& [id, version] : deps->members())
            if (!validId(id) || id == m.id || !version.text() || !validVersion(version.str()) || !m.dependencies.emplace(id, version.str()).second) return std::nullopt;
    }
    return m;
}
std::vector<ModCard> parseMods(const Value& index) {
    if (!index.get("schema").is(1)) throw Refuse("The list of mods needs a newer OrBeats.");
    std::vector<ModCard> out;
    std::set<std::string> ids;
    for (const Value& row : index.at("mods").items())
        if (auto mod = parseMod(row); mod && (!row.has("game") || row.get("game").is("CUSA12878 2.04")) && ids.insert(mod->id).second) {
            if (validPath(mod->picture)) mod->picture = MOD_SOURCE + mod->picture + "?" + mod->version;  // A new version can have a new picture.
            else mod->picture.clear();
            if (!startsWith(MOD_SOURCE, "https://")) mod->picture = mod->picture.substr(0, mod->picture.find('?'));
            out.push_back(*mod);
        }
    return out;
}
std::vector<ModCard> fetchMods(Http& http) { return parseMods(parseJson(fetch(http, "index.json", 1 << 20))); }
bool canRun(const ModCard& card, const std::string& pluginVersion) {
    return validVersion(card.needs) && validVersion(pluginVersion) && !isNewer(card.needs, pluginVersion);
}
bool canRun(const ModCard& card) {
    const PluginState plugin = checkSetup().plugin;
    return canRun(card, plugin.installed.empty() ? plugin.bundled : plugin.installed);
}

static const ModCard* lookup(const std::vector<ModCard>& list, const std::string& id) {
    for (const auto& card : list) if (card.id == id) return &card;
    return nullptr;
}

// Inspect the same graph for a single install, Update all, and again just before
// writing a dependent. A failed prerequisite must not leave a new broken mod.
std::vector<ModCard> planMods(const std::vector<ModCard>& requested, const std::vector<ModCard>& catalog,
                              const std::vector<ModCard>& installed, const std::string& plugin) {
    std::vector<ModCard> out;
    std::vector<ModCard> roots = requested;
    for (const auto& card : requested) if (!card.component.empty()) {
        for (const auto& peer : catalog) {
            if (peer.component != card.component || lookup(roots, peer.id)) continue;
            const auto* own = lookup(installed, peer.id);
            if (own && !own->version.empty() && isNewer(peer.version, own->version)) roots.push_back(peer);
        }
    }
    std::set<std::string> visiting, done, checked;
    auto visit = [&](auto& self, const ModCard& card, bool write) -> void {
        if (done.count(card.id) || (!write && checked.count(card.id))) return;
        if (visiting.size() >= 32 || !visiting.insert(card.id).second) throw Refuse("cyclic or too deep dependency at " + card.id);
        if (!canRun(card, plugin)) throw Refuse(card.name + " needs OrBeats " + card.needs + " or newer");
        for (const auto& [id, minimum] : card.dependencies) {
            const auto* own = lookup(installed, id);
            const auto* next = lookup(roots, id);
            if (!next && own && own->problem.empty() && !isNewer(minimum, own->version)) {
                self(self, *own, false);
                continue;
            }
            if (!next) next = lookup(catalog, id);
            if (!next || isNewer(minimum, next->version) || (own && (own->version.empty() || isNewer(own->version, next->version))))
                throw Refuse(card.name + " needs " + id + " " + minimum + " or newer. Check the installed mod and catalog");
            self(self, *next, true);
        }
        visiting.erase(card.id);
        if (write) { done.insert(card.id); out.push_back(card); }
        else checked.insert(card.id);
    };
    for (const auto& card : roots) visit(visit, card, true);
    // Check the actual installation order: a failed batch can leave any prefix installed.
    auto current = installed;
    auto check = [](const ModCard& a, const ModCard& b) {
        for (const auto& capability : a.conflicts)
            if (contains(b.provides, capability)) throw Refuse(a.name + " conflicts with " + b.name + " (" + capability + ")");
    };
    for (const auto& next : out) {
        current.erase(std::remove_if(current.begin(), current.end(), [&](const ModCard& old) { return old.id == next.id; }), current.end());
        for (const auto& other : current) {
            check(next, other);
            check(other, next);
        }
        current.push_back(next);
    }
    return out;
}

std::vector<ModCard> planRemoval(const std::vector<ModCard>& requested, const std::vector<ModCard>& installed) {
    std::vector<ModCard> out;
    std::set<std::string> active;
    auto visit = [&](auto& self, const ModCard& card) -> void {
        if (lookup(out, card.id)) return;
        if (!active.insert(card.id).second) throw Refuse("cyclic dependency at " + card.id);
        for (const auto& user : installed) if (user.dependencies.count(card.id)) {
            if (!lookup(requested, user.id)) throw Refuse(user.name + " needs " + card.name + ". Remove " + user.name + " first");
            self(self, user);
        }
        active.erase(card.id);
        out.push_back(card);
    };
    for (const auto& card : requested) visit(visit, card);
    return out;
}

std::vector<ModCard> loadMods() {
    std::vector<ModCard> out;
    std::vector<std::string> listed;
    std::string last;
    try { listed = listedMods(readFile(PLUGIN_LIST, 1 << 20).value_or("")); }
    catch (const Refuse& e) { log(e.what()); }
    try { last = readFile(ORB_LOGS "/game.txt", 4 << 20).value_or(""); }
    catch (const Refuse& e) { log(e.what()); }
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
        if (mod.version.empty()) mod.problem = "No valid installation record";
        else if (!contains(listed, FOLDER + name)) mod.problem = "Not registered in GoldHEN";
        else try {
            const auto file = readFile(FOLDER + name, MOST_BYTES);
            if (!file || file->size() != mod.bytes || sha256(*file) != mod.sha256) mod.problem = "File does not match the installation record";
        } catch (const Refuse&) { mod.problem = "Cannot read the installed file"; }
        mod.failedStart = last.find("[" + id + "] off, nothing was changed for it") != last.npos;
        mod.picture = exists(FOLDER + id + ".png") ? FOLDER + id + ".png" : "";
        out.push_back(mod);
    }
    std::sort(out.begin(), out.end(), [](const ModCard& a, const ModCard& b) { return a.name < b.name; });
    return out;
}

ModFiles downloadMod(Http& http, const ModCard& card, const Http::Progress& progress) {
    if (!canRun(card)) throw Refuse("it needs OrBeats " + card.needs + " or newer. Update the plugin in Settings");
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
    if (!validId(card.id) || !validVersion(card.version)) throw Refuse("this mod cannot be installed");
    if (files.plugin.size() != card.bytes || sha256(files.plugin) != card.sha256) throw Refuse("the download does not match its checksum. Nothing was installed. Try again in a few minutes");
    const std::string path = FOLDER + card.id + ".prx";
    listMod(readFile(PLUGIN_LIST, 1 << 20).value_or(""), path);  // Refuses a damaged list before anything is written.
    const SetupState state = checkSetup();
    if (!state.ready() || !canRun(card, state.plugin.installed)) throw Refuse("check the OrBeats plugin in Settings first");
    planMods({card}, {}, loadMods(), state.plugin.installed);
    if (exists(path)) {
        const auto text = readFile(FOLDER + card.id + ".json", 1 << 16);
        const auto old = text ? parseMod(parseJson(*text)) : std::nullopt;
        if (!old || old->id != card.id) throw Refuse("no valid installation record for this mod");
        if (!isNewer(card.version, old->version)) {
            const auto installed = loadMods();
            const auto* mine = lookup(installed, card.id);
            if (card.version != old->version || old->sha256 != card.sha256 || !mine || mine->problem.empty()) throw Refuse("no newer version of this mod is available");
        }
    }
    if (!makeFolder(HOME) || !makeFolder(ORB_MODS)) throw Refuse("the PS4 could not create the folder " ORB_MODS);
    if (!files.picture.empty()) replaceFile(FOLDER + card.id + ".png", files.picture);
    Object dependencies;
    for (const auto& [id, version] : card.dependencies) dependencies.push_back({id, version});
    Array provides, conflicts;
    for (const auto& name : card.provides) provides.emplace_back(name);
    for (const auto& name : card.conflicts) conflicts.emplace_back(name);
    replaceFile(FOLDER + card.id + ".json", writeJson(Object{{"provides", provides}, {"conflicts", conflicts}, {"component", card.component}, {"options", card.options}, {"dependencies", dependencies}, {"id", card.id}, {"name", card.name}, {"author", card.author}, {"version", card.version}, {"description", card.description},
                                                             {"license", card.license}, {"origin", card.origin}, {"orbeats", card.needs}, {"warning", card.warning}, {"file", card.file}, {"sha256", card.sha256},
                                                             {"bytes", int64_t(card.bytes)}}));
    replaceFile(path, files.plugin);
    changePluginList([&](const Bytes& ini) { return contains(listedMods(ini), path) ? ini : listMod(ini, path); });
}

bool provided(const std::string& capability) {
    const auto mine = loadMods();
    return std::any_of(mine.begin(), mine.end(), [&](const ModCard& mod) { return contains(mod.provides, capability); });
}
void installProviders(Http& http, const std::vector<std::string>& capabilities) {
    const std::string plugin = checkSetup().plugin.installed;
    const auto all = fetchMods(http), mine = loadMods();
    std::vector<ModCard> wanted;
    for (const std::string& capability : capabilities) {
        auto offers = [&](const ModCard& mod) { return contains(mod.provides, capability); };
        if (std::any_of(mine.begin(), mine.end(), offers) || std::any_of(wanted.begin(), wanted.end(), offers)) continue;
        const auto card = std::find_if(all.begin(), all.end(), [&](const ModCard& mod) { return offers(mod) && canRun(mod, plugin); });
        if (card == all.end()) throw Refuse("the mod repository has no mod for this yet");
        wanted.push_back(*card);
    }
    if (wanted.empty()) return;
    for (const ModCard& mod : planMods(wanted, all, mine, plugin)) installMod(mod, downloadMod(http, mod, {}));
}

void removeMod(const std::string& id) {
    if (!validId(id)) throw Refuse("this is not a mod of OrBeats");
    const auto installed = loadMods();
    if (const auto* mine = lookup(installed, id)) planRemoval({*mine}, installed);
    const std::string path = FOLDER + id;
    changePluginList([&](const Bytes& ini) { return unlistMod(ini, path + ".prx"); });
    if (!removeFile(path + ".prx") && exists(path + ".prx")) throw Refuse("the PS4 could not delete " + path + ".prx");
    for (const std::string& rest : {path + ".json", path + ".png"}) removeFile(rest);
    for (const std::string& folder : optionFolders()) removeFile(folder + "/mod-" + id + ".txt");
    removeFolder(ORB_MODS);  // When it was the last one.
}

}  // namespace orb
