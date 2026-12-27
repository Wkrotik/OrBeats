#include "rules.h"

#include <algorithm>
#include <cmath>

namespace orb {

int modeIndex(std::string_view mode) {
    for (int i = 0; i < 5; ++i)
        if (mode == MODES[i]) return i;
    return -1;
}
int diffIndex(std::string_view difficulty) {
    for (int i = 0; i < 5; ++i)
        if (difficulty == DIFFS[i]) return i;
    return -1;
}
std::string mapKey(const Value& mode, const Value& difficulty) {
    std::string m = mode.text() ? mode.str() : "None", d = difficulty.text() ? difficulty.str() : "None";
    if (modeIndex(m) < 0 || diffIndex(d) < 0)
        throw Refuse("unsupported vanilla characteristic/difficulty: " + clip(m, 80) + " " + clip(d, 80) +
                     "; the whole pack is refused rather than stripping charts");
    return m == "Standard" ? d : m + "/" + d;
}

std::string rangeText(double low, double high) {
    auto text = [](double v) { return v == std::floor(v) ? format("%.0f", v) : numberText(v); };
    return text(low) + ".." + text(high);
}
static bool within(const Value& v, double low, double high) { return v.finite() && low <= v.num() && v.num() <= high; }

double finite(const Value& value, const std::string& name, double low, double high) {
    if (!within(value, low, high)) throw Refuse("invalid " + name + "; unsupported value, supported range is " + rangeText(low, high));
    return value.num();
}
const Value& checkNumber(const Value& value, const std::string& name, double low, double high, bool whole) {
    if ((whole && !value.integer()) || !within(value, low, high))
        throw Refuse("invalid native V4 " + name + "; unsupported value, supported range is " + rangeText(low, high) + (whole ? " (integer)" : ""));
    return value;
}
void onlyFields(const Value& value, std::initializer_list<const char*> fields, const std::string& name) {
    if (value.object()) {
        bool known = true;
        for (const Member& m : value.members())
            known = known && std::any_of(fields.begin(), fields.end(), [&](const char* f) { return m.key == f; });
        if (known) return;
    }
    throw Refuse("unsupported " + name + " fields");
}
const Array& boundedRows(const Value& value, const std::string& name, size_t limit) {
    if (!value.array() || value.items().size() > limit) throw Refuse("invalid bounded native V4 " + name);
    return value.items();
}
void checkRecord(const Value& value, const std::vector<Range>& fields, const std::string& name) {
    bool known = value.object();
    if (known)
        for (const Member& m : value.members())
            known = known && std::any_of(fields.begin(), fields.end(), [&](const Range& f) { return m.key == f.key; });
    if (!known) throw Refuse("unsupported native V4 " + name + " fields");
    for (const Range& f : fields) {
        const Value& n = value.get(f.key);
        if ((f.whole && !n.integer()) || !within(n, f.low, f.high)) checkNumber(n, name + "." + f.key, f.low, f.high, f.whole);
        if (f.low == -1 && f.high == 102 && n.num() > 30 && n.num() < 100) throw Refuse("invalid native V4 easing enum");
    }
}

bool isStage(const Value& name) {
    static const char* const STAGES[] = {
        "BTS", "BigMirror", "Billie", "Britney", "Collider", "CrabRave", "DaftPunk", "Default", "Dragons2", "Dragons", "EDM",
        "FitBeat", "Gaga", "GreenDay", "GreenDayGrenade", "Halloween", "HipHop", "Interscope", "KDA", "Kaleidoscope", "Lattice",
        "LinkinPark2", "LinkinPark", "Lizzo", "Metallica", "Monstercat2", "Monstercat", "Nice", "Origins", "Panic2", "Panic", "Pyro",
        "Queen", "RockMixtape", "Rocket", "Skrillex", "TheRollingStones", "TheSecond", "TheWeeknd", "Timbaland", "Triangle", "Weave"};
    if (!name.text() || !endsWith(name.str(), "Environment")) return false;
    std::string_view stem(name.str().data(), name.str().size() - 11);
    return std::any_of(std::begin(STAGES), std::end(STAGES), [&](const char* s) { return stem == s; });
}
// Lanes 14/15 rotate the player, 20 and above are timing or special channels.
bool isLightType(const Value& type) {
    return type.integer() && ((type.whole() >= 0 && type.whole() <= 13) || (type.whole() >= 16 && type.whole() <= 19));
}

// ---- Custom data -------------------------------------------------------------------------------

[[noreturn]] static void refuseCustom(const std::string& key, const std::string& detail = "") {
    throw Refuse("unsupported requirements/custom metadata: " + key + detail);
}
static void checkText(const std::string& key, const Value& value) {
    if (!value.text() || codepoints(value.str()) > 10000) throw Refuse("invalid descriptive text metadata: " + key);
}
static std::string modList(const std::vector<std::string>& names) {
    std::vector<std::string> shown;
    for (size_t i = 0; i < names.size() && i < 4; ++i) shown.push_back(clip(names[i], 80));
    return "; mod-dependent maps are not supported (" + join(shown, ", ") + "); no effects were stripped";
}
static void checkEnabledMods(const std::string& key, const Value& mods) {
    if (!mods.object()) throw Refuse("invalid editor provenance metadata: " + key);
    std::vector<std::string> enabled;
    for (const Member& m : mods.members())  // Beatmapper keeps editor-only colour previews under customColors.
        if (m.key != "customColors" && (m.value.object() ? m.value.on("isEnabled") : m.value.truthy())) enabled.push_back(m.key);
    std::sort(enabled.begin(), enabled.end());
    if (!enabled.empty()) refuseCustom(key, modList(enabled));
}

static bool checkCommon(const std::string& name, const std::string& key, const Value& value) {
    if (name == "requirements" || name == "suggestions") {
        if (value.array() && value.items().empty()) return true;
        std::vector<std::string> names;
        if (value.array())
            for (const Value& v : value.items()) names.push_back(v.text() ? v.str() : "?");
        refuseCustom(key, value.array() ? modList(names) : "");
    } else if (name == "warnings" || name == "information") {
        if (!value.array() || value.items().size() > 1000) throw Refuse("invalid descriptive message list: " + key);
        for (const Value& v : value.items()) checkText(key, v);
    } else if (name == "customEnvironment" || name == "customEnvironmentHash") {
        checkText(key, value);  // A stage from CustomPlatforms. See map_stages.h.
    } else if (name == "editorOffset" || name == "editorOldOffset") {
        if (!value.finite()) refuseCustom(key);
    } else {
        return false;
    }
    return true;
}

// Returns false for a field that no editor is known to write there.
static bool checkInfoField(const std::string& name, const std::string& key, const Value& value) {
    if (name == "contributors") return true;
    if (name == "editors" || name == "songMetadata" || name == "beatSage" || name == "editorSettings") {
        if (!value.object()) throw Refuse("invalid editor provenance metadata: " + key);
        if (name == "editorSettings") {
            for (const Member& editor : value.members())
                if (editor.value.object()) checkEnabledMods(key, editor.value.get("modSettings", EMPTY_OBJECT));
            checkEnabledMods(key, value.get("modSettings", EMPTY_OBJECT));
        }
    } else if (name == "editor" || name == "description" || name == "automapper") {
        checkText(key, value);
    } else if (name == "characteristicData") {
        bool ok = value.array() && value.items().size() <= 100;
        if (ok)
            for (const Value& row : value.items()) {
                ok = ok && row.object();
                if (ok)
                    for (const Member& m : row.members())
                        ok = ok && m.value.text() && (m.key == "characteristic" || m.key == "label" || m.key == "iconPath");
            }
        if (!ok) throw Refuse("invalid characteristic display metadata: " + key);
    } else if (name == "firstNoteBeat" || name == "introPadSeconds") {
        if (!within(value, 0, 100000)) throw Refuse("invalid descriptive timing annotation: " + key);
    } else {
        return false;
    }
    return true;
}

void checkMetadata(const Value& custom, Place place) {
    if (!custom.object()) throw Refuse("unsupported requirements/custom metadata");
    for (const Member& m : custom.members()) {
        std::string name = startsWith(m.key, "_") ? m.key.substr(1) : m.key;
        if (checkCommon(name, m.key, m.value)) continue;
        bool known = false;
        if (place == Place::Info) known = checkInfoField(name, m.key, m.value);
        else if ((place == Place::DifficultyV2) == startsWith(m.key, "_"))
            known = name == "difficultyLabel" ||
                    std::any_of(std::begin(LEGACY_COLORS), std::end(LEGACY_COLORS), [&](const char* c) { return name == c + 1; });
        if (!known) refuseCustom(m.key);
    }
}

Value withoutInertIndices(Value chart) {
    for (const char* key : {"_beatmapColorSchemeIdx", "_environmentNameIdx"}) {
        const Value* found = chart.find(key);
        if (found && !(found->integer() && found->whole() == 0)) throw Refuse(std::string("unsupported chart-level presentation index: ") + key);
        chart.erase(key);
    }
    return chart;
}
bool playable(const Value& chart) {
    for (const char* key : {"colorNotes", "bombNotes", "obstacles", "sliders", "burstSliders", "arcs", "chains"})
        if (chart.on(key)) return true;
    return false;
}

// ---- Colours -----------------------------------------------------------------------------------

bool Palette::empty() const {
    return std::none_of(colors.begin(), colors.end(), [](auto& c) { return c.has_value(); });
}

static double scalar(const Value& value, double low, double high) {
    if (!within(value, low, high))
        throw Refuse("invalid authored presentation scalar; supported range is " + rangeText(low, high) + ". Overdriven colours above 1 are not clamped");
    return value.num();
}
static std::array<double, 4> color(const Value& value) {
    bool ok = value.object() && value.has("r") && value.has("g") && value.has("b");
    if (ok)
        for (const Member& m : value.members()) ok = ok && m.key.size() == 1 && strchr("rgba", m.key[0]);
    if (!ok) throw Refuse("invalid authored RGBA color");
    return {scalar(value.at("r"), 0, 1), scalar(value.at("g"), 0, 1), scalar(value.at("b"), 0, 1), scalar(value.get("a", Value(1)), 0, 1)};
}

Value schemeColor(const Value& value) {
    if (value.text()) {
        const std::string& s = value.str();
        if (s.size() != 8 || s.find_first_not_of("0123456789abcdefABCDEF") != s.npos)
            throw Refuse("invalid InfoV4 hexadecimal RGBA color; expected eight hex digits");
        Object out;
        for (int i = 0; i < 4; ++i) out.push_back({std::string(1, "rgba"[i]), double(strtol(s.substr(size_t(i) * 2, 2).c_str(), nullptr, 16)) / 255});
        return out;
    }
    color(value);
    return value;
}

Value difficultyCustomV4(const Value& custom) {
    checkMetadata(custom, Place::DifficultyV4);
    Value out{Object{}};
    for (const Member& m : custom.members()) {
        if (m.key == "difficultyLabel") {
            if (!m.value.text() || codepoints(m.value.str()) > 200) throw Refuse("invalid InfoV4 difficulty label");
            out.set("_difficultyLabel", m.value);
        } else if (std::any_of(std::begin(LEGACY_COLORS), std::end(LEGACY_COLORS), [&](const char* c) { return m.key == c + 1; })) {
            out.set("_" + m.key, schemeColor(m.value));
        }
    }
    return out;
}

std::optional<Presentation> presentationOf(const Value& info) {
    Presentation out;
    const Value& schemes = info.get("_colorSchemes", EMPTY_LIST);
    if (!schemes.array() || schemes.items().size() > 64) throw Refuse("invalid authored color schemes");
    std::array<bool, 5> seen{};
    for (const Value& group : info.get("_difficultyBeatmapSets", EMPTY_LIST).items())
        for (const Value& d : group.get("_difficultyBeatmaps", EMPTY_LIST).items()) {
            Palette palette;
            const Value& idx = d.get("_beatmapColorSchemeIdx", Value(-1));
            int64_t count = int64_t(schemes.items().size()), i = idx.integer() ? idx.whole() : -2;
            if (i == 0 && !count) i = -1;  // Some editors write index 0 without any scheme.
            if (i < -1 || i >= count) throw Refuse("invalid authored color scheme index");
            if (i >= 0) {
                const Value& scheme = schemes.items()[size_t(i)];
                const Value& use = scheme.get("useOverride", Value(false));
                const Value& content = scheme.get("colorScheme", EMPTY_OBJECT);
                bool ok = scheme.object() && use.boolean() && content.object();
                if (ok)
                    for (const Member& m : scheme.members()) ok = ok && (m.key == "useOverride" || m.key == "colorScheme");
                if (!ok) throw Refuse("invalid InfoV2 color scheme");
                for (const Member& m : content.members()) {
                    auto slot = std::find_if(std::begin(COLORS), std::end(COLORS), [&](const char* c) { return m.key == c; });
                    if (slot == std::end(COLORS)) {
                        if (m.key != "colorSchemeId") throw Refuse("unsupported InfoV2 color scheme fields");
                    } else if (use.flag()) {
                        palette.colors[size_t(slot - COLORS)] = color(m.value);
                    }
                }
            }
            for (size_t c = 0; c < 9; ++c)
                if (const Value* own = d.get("_customData", EMPTY_OBJECT).find(LEGACY_COLORS[c])) palette.colors[c] = color(*own);
            int level = diffIndex(d.at("_difficulty").str());
            if (level < 0) throw Refuse("invalid presentation difficulty");
            Palette& target = out.palettes[size_t(level)];
            if (seen[size_t(level)] && !(target == palette))
                throw Refuse("different palettes for same difficulty across characteristics need expanded presentation support");
            seen[size_t(level)] = true;
            target = palette;
        }
    out.lufs = scalar(info.get("_orbeatsLufs", Value(-14)), -100, 100);
    out.offset = scalar(info.get("_songTimeOffset"), -10, 10);
    bool standard = out.lufs == -14 && out.offset == 0 && std::all_of(out.palettes.begin(), out.palettes.end(), [](auto& p) { return p.empty(); });
    if (standard) return std::nullopt;
    return out;
}

}  // namespace orb
