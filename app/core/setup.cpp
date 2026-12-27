#include "setup.h"

#include <algorithm>

#include "home.h"
#include "library.h"
#include "platform.h"
#include "settings.h"

namespace orb {

using namespace platform;

static const std::string INI = "/data/GoldHEN/plugins.ini", PLUGINS = "/data/GoldHEN/plugins/", PLUGIN = ORB_PLUGIN;
static const char* const SECTION = "CUSA12878";
static const char* const RELEASES = "https://github.com/Wkrotik/OrBeats/releases/";
// Earlier names and parts of the plugin. Beat Saber must not load them next to the current one.
static const std::string FORMER[] = {PLUGINS + "beat_saber_deluxe.prx", PLUGINS + "orbeats_extras.prx", PLUGINS + "orbeats.prx"};

// "0.5.0" as numbers; nothing when it is not a version. Up to 0.8084 the plugin had versions of its own with two parts: all of them are older.
static std::vector<int> versionParts(const std::string& text) {
    std::vector<int> out;
    for (size_t at = 0; at <= text.size();) {
        size_t end = std::min(text.find('.', at), text.size());
        if (end == at || end - at > 6 || text.find_first_not_of("0123456789", at) < end) return {};
        out.push_back(atoi(text.substr(at, end - at).c_str()));
        at = end + 1;
    }
    return out.size() == 2 ? std::vector<int>{0, 0, 0, out[1]} : out;
}
bool isNewer(const std::string& a, const std::string& b) { return versionParts(a) > versionParts(b); }

// The plugin without GoldHEN's wrapper, whose parts may be stored in another order.
static Bytes plainElf(const Bytes& file) {
    if (startsWith(file, "\x7f" "ELF")) return file;
    auto bad = [] { return Refuse("a plugin file is damaged"); };
    if (!startsWith(file, "\x4f\x15\x3d\x1d") || file.size() > 2'000'000) throw bad();
    size_t segments = readLe<uint16_t>(file, 24), elf = 32 + segments * 32;
    if (file.compare(elf, 4, "\x7f" "ELF")) throw bad();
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

// Songs from this app, as many as it installs, and the switches on its Settings page.
static bool fitsThisApp(const Bytes& file) {
    Bytes elf = plainElf(file);
    return elf.find("ORB_MODES_V1") != elf.npos && elf.find("ORB_NATIVE_MAPS_V1") != elf.npos && elf.find("ORB_SETTINGS_V1") != elf.npos &&
           elf.find("ORB_SONGS_500") != elf.npos && elf.find("ORB_ADDONS_V1") != elf.npos && elf.find("ORB_HOME_V1") != elf.npos;
}

// ---- plugins.ini -------------------------------------------------------------------------------

struct IniLine {
    size_t from, to;  // Without the line end.
    std::string section, path, value;
};
static std::vector<IniLine> readIni(const Bytes& ini) {
    if (ini.find('\0') != ini.npos) throw Refuse("GoldHEN's plugins.ini is damaged. Nothing was changed.");
    std::vector<IniLine> out;
    std::string section;
    for (size_t at = 0; at < ini.size();) {
        size_t end = std::min(ini.find('\n', at), ini.size());
        size_t from = at + (at == 0 && startsWith(ini, "\xEF\xBB\xBF") ? 3 : 0);
        std::string text = trim(ini.substr(from, end - from));
        if (text.size() > 1 && text[0] == '[' && text.back() == ']') section = text.substr(1, text.size() - 2);
        size_t equals = text.find('=');
        out.push_back({from, end, section, text.substr(0, equals), equals == text.npos ? "" : text.substr(equals + 1)});
        at = end + 1;
    }
    return out;
}
static bool isFormer(const std::string& path) { return std::find(std::begin(FORMER), std::end(FORMER), path) != std::end(FORMER); }
static bool isEnabled(const Bytes& ini) {
    bool on = false;
    for (const IniLine& line : readIni(ini)) {
        if (line.section != SECTION || line.value == "false") continue;
        if (isFormer(line.path)) return false;  // Still to be cleaned up.
        on |= line.path == PLUGIN;
    }
    return on;
}

Bytes enablePlugin(const Bytes& ini) {
    // The current entry stays where it is. Without one, the former name's place is used.
    const std::vector<IniLine> lines = readIni(ini);
    const IniLine *found = nullptr, *last = nullptr;
    for (const IniLine& line : lines) {
        if (line.path != PLUGIN && !isFormer(line.path)) {
            if (line.section == SECTION && !line.path.empty()) last = &line;
            continue;
        }
        if (line.section != SECTION) throw Refuse("The OrBeats plugin is listed for every game in GoldHEN's plugins.ini. Remove that line there first.");
        if (!found || (isFormer(found->path) && line.path == PLUGIN)) found = &line;
    }
    const std::string newline = ini.find("\r\n") != ini.npos ? "\r\n" : "\n";
    Bytes out;
    for (const IniLine& line : lines) {
        size_t next = std::min(line.to + 1, ini.size());
        bool ours = line.path == PLUGIN || isFormer(line.path);
        if (ours && &line != found) continue;  // A second entry or a former part.
        size_t start = &line == &lines[0] ? 0 : line.from;  // Keeps a byte order mark.
        std::string text = ini.substr(start, next - start), old = trim(ini.substr(line.from, line.to - line.from));
        if (ours && old != PLUGIN && old != PLUGIN + "=true") text.replace(text.find(old), old.size(), PLUGIN);
        out += text;
        if (found || &line != last) continue;
        if (out.back() != '\n') out += newline + PLUGIN;  // The file ends without a line end.
        else out += PLUGIN + newline;
    }
    if (found || last) return out;
    if (!out.empty() && out.back() != '\n') out += newline;
    return out + (out.empty() ? "" : newline) + "[" + SECTION + "]" + newline + PLUGIN + newline;
}

Bytes disablePlugin(const Bytes& ini) {
    const std::vector<IniLine> lines = readIni(ini);
    Bytes out;
    for (const IniLine& line : lines) {
        if (line.path == PLUGIN || isFormer(line.path)) continue;
        const size_t start = &line == &lines[0] ? 0 : line.from;  // Keeps a byte order mark.
        out += ini.substr(start, std::min(line.to + 1, ini.size()) - start);
    }
    return out;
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
    } else if (auto former = readFile(FORMER[2], 2'000'000)) {  // Up to 0.8 it was in GoldHEN's folder.
        p.installed = pluginVersion(*former);
        if (p.installed.empty()) state.problem = "An unknown file is in place of the OrBeats plugin: " + FORMER[2];
    }
    try {
        auto ini = readFile(INI, 1 << 20);
        p.enabled = ini && isEnabled(*ini);
    } catch (const Refuse& e) {
        state.problem = e.what();
    }
    return state;
}

// ---- Installing --------------------------------------------------------------------------------

void installPlugin(Http* http, SetupState& state) {
    if (!makeFolder("/data/GoldHEN")) throw Refuse("The PS4 could not create the folder /data/GoldHEN.");
    const PluginState& p = state.plugin;
    Bytes file;
    if (std::string wanted = p.offer(); !wanted.empty() || !p.fits) {
        if (isNewer(p.latest, p.bundled) && http) {
            Value manifest = parseJson(http->get(RELEASES + std::string("latest/download/release-manifest.json"), 16384));
            const Value& row = manifest.at("plugin");
            file = http->get(RELEASES + ("download/v" + manifest.at("app").at("version").str()) + "/orbeats.prx", 2'000'000);
            if (int64_t(file.size()) != row.at("bytes").whole() || sha256(file) != row.at("sha256").str())
                throw Refuse("The downloaded plugin does not match its checksum. Nothing was changed.");
        } else {
            file = readFile(resource("orbeats.prx"), 2'000'000).value_or("");
        }
        if (pluginVersion(file).empty() || (!wanted.empty() && pluginVersion(file) != wanted) || !fitsThisApp(file))
            throw Refuse("The plugin file has an unexpected version. Nothing was changed.");
    }
    Bytes oldIni = readFile(INI, 1 << 20).value_or(""), ini = enablePlugin(oldIni);  // Also stops before anything is written.
    moveIntoOneFolder();
    std::vector<Entry> songs = loadLibrary();
    if (!file.empty()) {
        auto old = readFile(PLUGIN, 2'000'000);
        if (!old) old = readFile(FORMER[2], 2'000'000);
        if (old) replaceFile(HOME + "/previous-orbeats.prx", *old);  // The way back if the new one does not work.
        replaceFile(PLUGIN, file);
    }
    if (!exists(BASE + "/library.bin")) replaceFile(BASE + "/library.bin", encodeLibrary(songs));
    if (ini != oldIni) replaceFile(INI, ini);
    // Up to 0.8080 the extras were a plugin of their own, with their own setting for the health warning.
    const std::string health = PLUGINS + "orbeats-extras-health.txt";
    if (auto old = readFile(health, 4096); old && *old != "ORBEATS_EXTRAS_HEALTH_V1\n") {
        Settings settings = loadSettings();
        settings.skipHealthWarning = false;
        saveSettings(settings);
    }
    for (const std::string& path : {FORMER[0], FORMER[1], FORMER[2], health, PLUGINS + "orbeats-extras.log", PLUGINS + "orbeats-logo.png"}) removeFile(path);
    removeFormerFiles();
}

void removeEverything() {
    if (auto old = readFile(INI, 1 << 20))  // First, so that GoldHEN never looks for a file that is gone.
        if (const Bytes ini = disablePlugin(*old); ini != *old) replaceFile(INI, ini);
    removeOneFolder();
}

void fetchLatest(Http& http, SetupState& state) {
    Value manifest = parseJson(http.get(RELEASES + std::string("latest/download/release-manifest.json"), 16384));
    if (manifest.get("schema").is(1)) return;  // From before the PS4 app: nothing newer.
    if (!manifest.get("schema").is(2)) throw Refuse("The newest OrBeats release needs a newer app. Get it from github.com/Wkrotik/Orbeats.");
    state.latestApp = manifest.at("app").at("version").str(), state.plugin.latest = manifest.at("plugin").at("version").str();
}

static const std::string NEWS = HOME + "/updates.json";
News loadNews() {
    News out;
    try {
        if (auto raw = readFile(NEWS, 65536)) {
            const Value file = parseJson(*raw);
            if (const Value* at = file.find("checked"); at && at->integer()) out.checked = at->whole();
            out.app = file.textOr("app", ""), out.told = file.textOr("told", "");
        }
    } catch (const Refuse& e) {
        log(NEWS + " was not used: " + e.what());
    }
    return out;
}
void saveNews(const News& news) {
    makeFolder(HOME);
    replaceFile(NEWS, writeJson(Object{{"checked", news.checked}, {"app", news.app}, {"told", news.told}}));
}

}  // namespace orb
