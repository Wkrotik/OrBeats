#include "setup.h"

#include <algorithm>

#include "home.h"
#include "library.h"
#include "platform.h"
#include "plugin_list.h"
#include "settings.h"

namespace orb {

using namespace platform;

static const std::string PLUGIN = ORB_PLUGIN;
static const char* const RELEASES = "https://github.com/Wkrotik/OrBeats/releases/";

// "0.5.0" as numbers; nothing when it is not a version. Up to 0.8084 the plugin had versions of its own with two parts: all of them are older.
static std::vector<int> versionParts(const std::string& text) {
    if (text.size() > 20) return {};
    std::vector<int> out;
    for (size_t at = 0; at <= text.size();) {
        size_t end = std::min(text.find('.', at), text.size());
        if (end == at || end - at > 6 || text.find_first_not_of("0123456789", at) < end) return {};
        out.push_back(atoi(text.substr(at, end - at).c_str()));
        at = end + 1;
    }
    if (out.size() == 2 && !out[0]) return {0, 0, 0, out[1]};
    return out.size() == 3 ? out : std::vector<int>{};
}
bool validVersion(const std::string& text) { return versionParts(text).size() == 3; }
bool isNewer(const std::string& a, const std::string& b) { return versionParts(a) > versionParts(b); }

// The plugin without GoldHEN's wrapper, whose parts may be stored in another order.
static Bytes plainElf(const Bytes& file) {
    if (startsWith(file, "\x7f" "ELF")) return file;
    auto bad = [] { return Refuse("a plugin file is damaged"); };
    if (!startsWith(file, "\x4f\x15\x3d\x1d") || file.size() > 2'000'000) throw bad();
    size_t segments = readLe<uint16_t>(file, 24), elf = 32 + segments * 32;
    if (elf > file.size() || file.compare(elf, 4, "\x7f" "ELF")) throw bad();
    size_t table = size_t(readLe<uint64_t>(file, elf + 32)), count = readLe<uint16_t>(file, elf + 56), size = 0;
    if (!count || count >= 128 || table > 4096) throw bad();
    struct Part {
        uint64_t offset, bytes;
    };
    std::vector<Part> parts;
    for (size_t i = 0; i < count; ++i) {
        parts.push_back({readLe<uint64_t>(file, elf + table + i * 56 + 8), readLe<uint64_t>(file, elf + table + i * 56 + 32)});
        if (parts[i].offset > 2'000'000 || parts[i].bytes > 2'000'000) throw bad();
        size = std::max(size, size_t(parts[i].offset + parts[i].bytes));
    }
    size_t head = table + count * 56;
    if (size > 2'000'000 || head > size || elf + head > file.size()) throw bad();
    Bytes out(size, '\0');
    out.replace(0, head, file, elf, head);
    for (size_t i = 0; i < segments; ++i) {
        uint64_t flags = readLe<uint64_t>(file, 32 + i * 32), offset = readLe<uint64_t>(file, 40 + i * 32), bytes = readLe<uint64_t>(file, 48 + i * 32);
        if ((flags & 0xFFFFF) != 0x2804) continue;
        size_t p = size_t(flags >> 20);
        if (p >= count || bytes != parts[p].bytes || offset > file.size() || bytes > file.size() - offset) throw bad();
        out.replace(size_t(parts[p].offset), size_t(bytes), file, size_t(offset), size_t(bytes));
    }
    out.replace(40, 8, 8, '\0');
    out.replace(58, 6, 6, '\0');
    return out;
}

std::string pluginVersion(const Bytes& file) {
    Bytes elf;
    try {
        elf = plainElf(file);
    } catch (const Refuse&) {
        return "";
    }
    for (const std::string mark : {"=== OrBeats v", "=== Beat Saber Deluxe v", "=== BS Deluxe v"})
        for (size_t at = elf.find(mark); at != elf.npos; at = elf.find(mark, at + 1)) {
            size_t from = at + mark.size(), to = elf.find_first_not_of("0123456789.", from);
            std::string version = elf.substr(from, to - from);
            if (versionParts(version).size() >= 2 && to != elf.npos && elf[to] == ' ') return version;
        }
    return "";
}

// One that only starts mods, from the folder of this app.
static bool fitsThisApp(const Bytes& file) {
    Bytes elf = plainElf(file);
    return elf.find("ORB_HOME_V1") != elf.npos && elf.find("ORB_RUNTIME_V1") != elf.npos;
}

// ---- State -------------------------------------------------------------------------------------

std::string PluginState::offer() const {
    std::string best = isNewer(latest, bundled) ? latest : bundled;
    return isNewer(best, installed) ? best : "";
}

SetupState checkSetup() {
    SetupState state;
    PluginState& p = state.plugin;
    if (auto file = readFile(resource("orbeats.prx"), 2'000'000)) p.bundled = pluginVersion(*file);
    if (auto file = readFile(PLUGIN, 2'000'000)) {
        p.installed = pluginVersion(*file);
        if (p.installed.empty()) state.problem = "An unknown file is in place of the OrBeats plugin: " + PLUGIN;
        else p.fits = fitsThisApp(*file);
    } else if (auto former = readFile(FORMER_PLUGINS[2], 2'000'000)) {  // Up to 0.8 it was in GoldHEN's folder.
        p.installed = pluginVersion(*former);
        if (p.installed.empty()) state.problem = "An unknown file is in place of the OrBeats plugin: " + FORMER_PLUGINS[2];
    }
    try {
        auto ini = readFile(PLUGIN_LIST, 1 << 20);
        p.enabled = ini && pluginEnabled(*ini);
    } catch (const Refuse& e) {
        state.problem = e.what();
    }
    return state;
}

// ---- Installing --------------------------------------------------------------------------------

struct Release {
    std::string app, plugin, hash;
    int64_t bytes = 0;
    std::string appHash;  // Of the package. Empty when the release does not say.
    int64_t appBytes = 0;
};
static bool isHash(const std::string& text) { return text.size() == 64 && text.find_first_not_of("0123456789abcdef") == text.npos; }
constexpr int64_t MOST_PACKAGE = 64 << 20;

static Release latestRelease(Http& http) {
    const Value manifest = parseJson(http.get(RELEASES + std::string("latest/download/release-manifest.json"), 16384));
    if (manifest.get("schema").is(1)) return {};  // From before the PS4 app.
    if (!manifest.get("schema").is(2)) throw Refuse("The newest OrBeats release needs a newer app. Get it from github.com/Wkrotik/Orbeats.");
    const Value& row = manifest.at("plugin");
    Release r{manifest.at("app").at("version").str(), row.at("version").str(), row.at("sha256").str(), row.at("bytes").whole()};
    if (!validVersion(r.app) || !validVersion(r.plugin) || r.bytes <= 0 || r.bytes > 2'000'000 || !isHash(r.hash))
        throw Refuse("The OrBeats release manifest is invalid.");
    if (const Value* hash = manifest.at("app").find("sha256")) {
        r.appHash = hash->str(), r.appBytes = manifest.at("app").at("bytes").whole();
        if (!isHash(r.appHash) || r.appBytes < 4096 || r.appBytes > MOST_PACKAGE) throw Refuse("The OrBeats release manifest is invalid.");
    }
    return r;
}

void installPlugin(Http* http, SetupState& state) {
    if (!state.problem.empty()) throw Refuse(state.problem);
    const PluginState& p = state.plugin;
    Bytes file;
    // Only automatic first setup can fall back. Never substitute another build for an explicit update.
    if (http && p.installed.empty() && p.latest.empty()) {
        try {
            const Release release = latestRelease(*http);
            if (!release.plugin.empty() && !isNewer(p.bundled, release.plugin)) {
                Bytes candidate = http->get(RELEASES + ("download/v" + release.plugin) + "/orbeats.prx", 2'000'000);
                if (int64_t(candidate.size()) != release.bytes || sha256(candidate) != release.hash ||
                    pluginVersion(candidate) != release.plugin || !fitsThisApp(candidate)) throw Refuse("Incompatible or damaged runtime download");
                file = std::move(candidate);
            }
        } catch (const Refuse& error) {
            log(std::string("First setup: using bundled runtime: ") + error.what());
        }
    }
    if (std::string wanted = p.offer(); file.empty() && (!wanted.empty() || !p.fits)) {
        if (isNewer(p.installed, wanted.empty() ? p.bundled : wanted)) throw Refuse("The installed plugin is newer. Update OrBeats Manager first.");
        if (isNewer(p.latest, p.bundled) && http) {
            const Release release = latestRelease(*http);
            if (release.plugin != wanted) throw Refuse("The release changed. Check for updates again.");
            file = http->get(RELEASES + ("download/v" + release.plugin) + "/orbeats.prx", 2'000'000);
            if (int64_t(file.size()) != release.bytes || sha256(file) != release.hash)
                throw Refuse("The downloaded plugin does not match its checksum. Nothing was changed.");
        } else {
            file = readFile(resource("orbeats.prx"), 2'000'000).value_or("");
        }
        if (pluginVersion(file).empty() || (!wanted.empty() && pluginVersion(file) != wanted) || !fitsThisApp(file))
            throw Refuse("The plugin file has an unexpected version. Nothing was changed.");
    }
    Bytes oldIni = readFile(PLUGIN_LIST, 1 << 20).value_or(""), ini = enablePlugin(oldIni);  // Also stops before anything is written.
    const SetupState now = checkSetup();
    if (!now.problem.empty() || now.plugin.installed != p.installed || now.plugin.fits != p.fits) throw Refuse("The plugin changed. Check setup again.");
    if (!makeFolder("/data/GoldHEN")) throw Refuse("The PS4 could not create the folder /data/GoldHEN.");
    moveIntoOneFolder();
    std::vector<Entry> songs = loadLibrary();
    if (!file.empty()) {
        auto old = readFile(PLUGIN, 2'000'000);
        if (!old) old = readFile(FORMER_PLUGINS[2], 2'000'000);
        if (old) replaceFile(HOME + "/previous-orbeats.prx", *old);  // The way back if the new one does not work.
        replaceFile(PLUGIN, file);
    }
    if (!exists(BASE + "/library.bin")) replaceFile(BASE + "/library.bin", encodeLibrary(songs));
    if (ini != oldIni) replaceFile(PLUGIN_LIST, ini);
    for (const std::string& path : {FORMER_PLUGINS[0], FORMER_PLUGINS[1], FORMER_PLUGINS[2], std::string("/data/GoldHEN/plugins/orbeats-extras-health.txt"), std::string("/data/GoldHEN/plugins/orbeats-extras.log"),
                                    std::string("/data/GoldHEN/plugins/orbeats-logo.png")}) removeFile(path);
    removeFormerFiles();
}

void removeEverything() {
    changePluginList(disablePlugin);  // First, so that GoldHEN never looks for a file that is gone.
    removeOneFolder();
}

void fetchLatest(Http& http, SetupState& state) {
    const Release release = latestRelease(http);
    state.latestApp = release.app, state.plugin.latest = release.plugin;
}

// ---- The app itself ----------------------------------------------------------------------------

static const std::string PACKAGES = "/data/pkg";
static const char* const CONTENT_ID = "IV0000-ORBT00001_00-ORBEATSPS4APP000";  // As in ps4/package.py.

std::string appPackage(const std::string& version) { return PACKAGES + "/OrBeats-" + version + ".pkg"; }

void downloadApp(Http& http, const std::string& version, const Http::Progress& progress) {
    const Release release = latestRelease(http);
    if (release.app != version) throw Refuse("The release changed. Check for updates again.");
    if (release.appHash.empty()) throw Refuse("This version can't be installed from here. Get it from github.com/Wkrotik/Orbeats.");
    const std::string path = appPackage(version);
    const Bytes file = http.get(RELEASES + ("download/v" + version) + "/OrBeats-" + version + ".pkg", size_t(release.appBytes), progress);
    if (int64_t(file.size()) != release.appBytes || sha256(file) != release.appHash) throw Refuse("The downloaded package does not match its checksum. Nothing was changed.");
    if (file.compare(0, 4, "\x7f" "CNT") || file.compare(0x40, strlen(CONTENT_ID) + 1, CONTENT_ID, strlen(CONTENT_ID) + 1)) throw Refuse("The downloaded file is not a package of OrBeats Manager. Nothing was changed.");
    if (!makeFolder(PACKAGES)) throw Refuse("The PS4 could not create the folder " + PACKAGES + ".");
    replaceFile(path, file);
}

void installApp(const std::string& version) { installPackage(appPackage(version), CONTENT_ID, "OrBeats Manager " + version); }

// ---- News --------------------------------------------------------------------------------------

static const std::string NEWS = HOME + "/updates.json";
News loadNews() {
    News out;
    try {
        if (auto raw = readFile(NEWS, 65536)) {
            const Value file = parseJson(*raw);
            if (const Value* at = file.find("checked"); at && at->integer()) out.checked = at->whole();
            out.app = file.textOr("app", ""), out.told = file.textOr("told", "");
            out.plugin = file.textOr("plugin", "");
            out.toldPlugin = file.textOr("toldPlugin", ""), out.pending = file.textOr("pending", "");
            if (!validVersion(out.plugin)) out.plugin.clear();
            if (!validVersion(out.pending)) out.pending.clear();
        }
    } catch (const Refuse& e) {
        log(NEWS + " was not used: " + e.what());
    }
    return out;
}
void saveNews(const News& news) {
    makeFolder(HOME);
    replaceFile(NEWS, writeJson(Object{{"checked", news.checked}, {"app", news.app}, {"told", news.told}, {"plugin", news.plugin}, {"toldPlugin", news.toldPlugin}, {"pending", news.pending}}));
}

}  // namespace orb
