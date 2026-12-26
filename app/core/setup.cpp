#include "setup.h"

#include "library.h"
#include "platform.h"
#include "settings.h"

namespace orb {

using namespace platform;

static const std::string INI = "/data/GoldHEN/plugins.ini", PLUGINS = "/data/GoldHEN/plugins/", PLUGIN = PLUGINS + "orbeats.prx";
// The plugin answers the request when Beat Saber starts: it copies one of the game's songs, or writes "failed".
static const std::string REQUEST = GAME + "/template-request.txt", COPIED = GAME + "/template-source.bundle", TEMPLATE = BASE + "/template.bundle";
static const char* const SECTION = "CUSA12878";
static const char* const RELEASES = "https://github.com/Wkrotik/OrBeats/releases/";
// Earlier names and parts of the plugin. Beat Saber must not load them next to the current one.
static const std::string FORMER[] = {PLUGINS + "beat_saber_deluxe.prx", PLUGINS + "orbeats_extras.prx"};

bool isNewer(const std::string& a, const std::string& b) {
    const char *x = a.c_str(), *y = b.c_str();
    while (*x || *y) {
        char *endX, *endY;
        long m = strtol(x, &endX, 10), n = strtol(y, &endY, 10);
        if (m != n) return m > n;
        if (endX == x && endY == y) return false;
        x = *endX == '.' ? endX + 1 : endX, y = *endY == '.' ? endY + 1 : endY;
    }
    return false;
}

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
            size_t dot = version.find('.');
            if (dot != version.npos && dot > 0 && version.size() - dot == 5 && to != elf.npos && elf[to] == ' ') return version;
        }
    return "";
}

// Songs from this app, and the switches on its Settings page.
static bool fitsThisApp(const Bytes& file) {
    Bytes elf = plainElf(file);
    return elf.find("ORB_MODES_V1") != elf.npos && elf.find("ORB_NATIVE_MAPS_V1") != elf.npos && elf.find("ORB_SETTINGS_V1") != elf.npos;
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
static bool isFormer(const std::string& path) { return path == FORMER[0] || path == FORMER[1]; }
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

// ---- State -------------------------------------------------------------------------------------

std::string PluginState::offer() const {
    std::string best = isNewer(latest, bundled) ? latest : bundled;
    return isNewer(best, installed) ? best : "";
}

static void finishTemplate() {
    auto song = readFile(COPIED, 200'000'001);
    if (!song) return;
    replaceFile(TEMPLATE, slimTemplate(*song));
    removeFile(COPIED), removeFile(REQUEST);
}

SetupState checkSetup() {
    SetupState state;
    PluginState& p = state.plugin;
    if (auto file = readFile(resource("orbeats.prx"), 2'000'000)) p.bundled = pluginVersion(*file);
    if (auto file = readFile(PLUGIN, 2'000'000)) {
        p.installed = pluginVersion(*file);
        if (p.installed.empty()) state.problem = "An unknown file is in place of the OrBeats plugin: " + PLUGIN;
        else p.fits = fitsThisApp(*file);
    }
    try {
        auto ini = readFile(INI, 1 << 20);
        p.enabled = ini && isEnabled(*ini);
        if (exists(COPIED)) finishTemplate(), state.justFinished = p.fits && p.enabled;
        if (exists(TEMPLATE) || !loadLibrary().empty()) state.songTemplate = Template::Ready;
        else if (auto request = readFile(REQUEST, 64)) {
            state.songTemplate = Template::Requested;
            if (startsWith(*request, "failed")) {
                state.songTemplate = Template::Missing;
                state.problem = "Beat Saber could not copy its song. Check that the game is updated to version 2.04 and that the PS4 has free space, then try again.";
            }
        }
    } catch (const Refuse& e) {
        state.problem = e.what();
    }
    return state;
}

void installPlugin(Http* http, SetupState& state) {
    for (const char* folder : {"/data/GoldHEN", "/data/GoldHEN/plugins", "/data/GoldHEN/AFR"}) makeFolder(folder);
    if (!makeFolder(GAME) || !makeFolder(BASE)) throw Refuse("The PS4 could not create the OrBeats folder in /data/GoldHEN.");
    std::vector<Entry> songs = loadLibrary();  // Stops here when the existing list is damaged.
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
    if (!file.empty()) {
        if (auto old = readFile(PLUGIN, 2'000'000)) {  // The way back if the new one does not work.
            makeFolder("/data/orbeats");
            replaceFile("/data/orbeats/previous-orbeats.prx", *old);
        }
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
    for (const std::string& path : {FORMER[0], FORMER[1], health, PLUGINS + "orbeats-extras.log", GAME + "/bs_log.txt", BASE + "/companion-protocol.json",
                                    GAME + "/game_data_requests.txt", GAME + "/game_data_status.txt"})
        removeFile(path);
}

void requestTemplate() { replaceFile(REQUEST, "copy\n"); }

void fetchLatest(Http& http, SetupState& state) {
    Value manifest = parseJson(http.get(RELEASES + std::string("latest/download/release-manifest.json"), 16384));
    if (manifest.get("schema").is(1)) return;  // From before the PS4 app: nothing newer.
    if (!manifest.get("schema").is(2)) throw Refuse("The newest OrBeats release needs a newer app. Get it from github.com/Wkrotik/Orbeats.");
    state.latestApp = manifest.at("app").at("version").str(), state.plugin.latest = manifest.at("plugin").at("version").str();
}

Bytes readTemplate() {
    if (auto file = readFile(TEMPLATE, 200'000'001)) return *file;
    for (const Entry& song : loadLibrary())
        if (auto file = readFile(song.bundlePath(), 200'000'001); file && sha256(*file) == song.sha256) return *file;
    throw Refuse("The song template is missing. Open Settings to create it.");
}

}  // namespace orb
