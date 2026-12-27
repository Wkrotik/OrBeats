#include "plugin_list.h"

#include <algorithm>

#include "library.h"
#include "platform.h"

namespace orb {

static const std::string PLUGIN = ORB_PLUGIN;
static const char* const SECTION = "CUSA12878";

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
static bool isFormer(const std::string& path) { return std::find(std::begin(FORMER_PLUGINS), std::end(FORMER_PLUGINS), path) != std::end(FORMER_PLUGINS); }
static bool isMod(const std::string& path) { return startsWith(path, ORB_MODS "/"); }
bool pluginEnabled(const Bytes& ini) {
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
        if (line.path == PLUGIN || isFormer(line.path) || isMod(line.path)) continue;
        const size_t start = &line == &lines[0] ? 0 : line.from;  // Keeps a byte order mark.
        out += ini.substr(start, std::min(line.to + 1, ini.size()) - start);
    }
    return out;
}

Bytes listMod(const Bytes& ini, const std::string& path) {
    const Bytes clean = unlistMod(ini, path);
    const std::string newline = clean.find("\r\n") != clean.npos ? "\r\n" : "\n";
    for (const IniLine& line : readIni(clean)) {
        if (line.section != SECTION || line.path != PLUGIN) continue;
        const size_t next = std::min(line.to + 1, clean.size());  // Right after OrBeats, which starts it.
        const bool ended = next > line.to;
        return clean.substr(0, next) + (ended ? "" : newline) + path + (ended ? newline : "") + clean.substr(next);
    }
    throw Refuse("The OrBeats plugin is not in GoldHEN's list. Install it first.");
}
Bytes unlistMod(const Bytes& ini, const std::string& path) {
    Bytes out;
    const std::vector<IniLine> lines = readIni(ini);
    for (const IniLine& line : lines)
        if (const size_t start = &line == &lines[0] ? 0 : line.from; line.path != path) out += ini.substr(start, std::min(line.to + 1, ini.size()) - start);
    return out;
}
std::vector<std::string> listedMods(const Bytes& ini) {
    std::vector<std::string> out;
    for (const IniLine& line : readIni(ini))
        if (line.section == SECTION && line.value != "false" && isMod(line.path)) out.push_back(line.path);
    return out;
}

void changePluginList(const std::function<Bytes(const Bytes&)>& change) {
    const Bytes old = platform::readFile(PLUGIN_LIST, 1 << 20).value_or("");
    if (const Bytes changed = change(old); changed != old) replaceFile(PLUGIN_LIST, changed);
}

}  // namespace orb
