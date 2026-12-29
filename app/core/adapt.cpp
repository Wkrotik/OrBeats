// Changes for a map that cannot be converted 1:1.
//
// The changed map plays like the original does in Beat Saber without mods. A difficulty that
// needs a mod which moves or adds playable objects is left out. The strict importer still has
// to accept the result, so nothing here relaxes a rule.
#include <algorithm>
#include <cmath>
#include <functional>
#include <set>

#include "importer.h"
#include "map_mods.h"
#include "quest_songcore.h"

namespace orb {

namespace {

using Names = std::vector<std::string>;
const char* const UNNAMED_EFFECTS = "mod effects stored in the chart";
const char* const CHROMA = "Chroma: custom light, note and stage effects";
const Names MOD_DATA = {"environment", "materials", "customEvents", "pointDefinitions", "fakeColorNotes", "fakeBombNotes", "fakeObstacles",
                        "fakeBurstSliders", "environmentRemoval", "fogTrack", "settings", "assetBundle"};
const Names EDITOR_DATA = {"time", "bookmarks", "bookmarksUseOfficialBpmEvents", "lighter", "BPMChanges", "bpmChanges", "atlasBeatsMap",
                           "requirements", "suggestions"};
using Fields = std::vector<std::pair<const char*, Names>>;
const Fields V2_FIELDS = {{"_notes", {"_time", "_lineIndex", "_lineLayer", "_type", "_cutDirection"}},
                          {"_obstacles", {"_time", "_lineIndex", "_type", "_duration", "_width"}},
                          {"_events", {"_time", "_type", "_value", "_floatValue"}}};
const Fields V3_FIELDS = {{"colorNotes", {"b", "x", "y", "c", "d", "a"}},
                          {"bombNotes", {"b", "x", "y"}},
                          {"obstacles", {"b", "x", "y", "d", "w", "h"}},
                          {"sliders", {"b", "c", "x", "y", "d", "mu", "tb", "tx", "ty", "tc", "tmu", "m"}},
                          {"burstSliders", {"b", "c", "x", "y", "d", "tb", "tx", "ty", "sc", "s"}},
                          {"basicBeatmapEvents", {"b", "et", "i", "f"}},
                          {"colorBoostBeatmapEvents", {"b", "o"}},
                          {"rotationEvents", {"b", "e", "r"}}};
const std::pair<const char*, const char*> V3_BOXES[] = {
    {"lightColorEventBoxGroups", "e"}, {"lightRotationEventBoxGroups", "l"}, {"lightTranslationEventBoxGroups", "l"}, {"vfxEventBoxGroups", "l"}};
const Fields V4_FIELDS = {{"colorNotes", {"b", "r", "i"}},
                          {"bombNotes", {"b", "r", "i"}},
                          {"obstacles", {"b", "r", "i"}},
                          {"arcs", {"hb", "tb", "hr", "tr", "hi", "ti", "ai"}},
                          {"chains", {"hb", "tb", "hr", "tr", "i", "ci"}},
                          {"colorNotesData", {"x", "y", "c", "d", "a"}},
                          {"bombNotesData", {"x", "y"}},
                          {"obstaclesData", {"x", "y", "d", "w", "h"}}};

// {n} is the total count, {s} and {y} its plural ending and {detail} a name.
const std::pair<const char*, const char*> TEXT[] = {
    {"mods", "Uses {detail}"},
    {"effects", "Removes {detail}"},
    {"metadata", "Ignores unrecognised details that the unmodded game does not use: {detail}"},
    {"version", "Reads the chart as format 2.0, because it does not state its version"},
    {"angle", "Rewrites {n} note angle{s} as the same angle within one turn"},
    {"colour", "Dims custom colours that are brighter than the PS4 allows"},
    {"colour_bad", "Removes custom colours that cannot be read"},
    {"palette", "Uses the Standard colours of the same difficulty, because the PS4 keeps one set for both"},
    {"rotation", "Removes {n} rotation event{s} that only work in 90° and 360° charts"},
    {"event", "Removes {n} light event{s} of a kind the PS4 does not have"},
    {"unknown_note", "Removes {n} note entr{y} of an unknown type"},
    {"wall", "Removes {n} wall{s} the PS4 cannot place"},
    {"late_lights", "Removes {n} light event{s} outside the song's length"},
    {"late_notes", "Removes {n} note{s} outside the song's length"},
    {"late_bombs", "Removes {n} bomb{s} outside the song's length"},
    {"late_walls", "Removes or shortens {n} wall{s} running past the end of the song"},
    {"stage", "Uses {detail} instead of the original stage"},
    {"stage_lights", "Uses {detail}, without the group lighting made for the original stage"},
};

struct Chart {
    std::string mode, difficulty;
    Value entry, data;
    Value light{};
    bool hasLight = false;
    std::string stage{}, mods{};  // mods: see Level.
    std::string name() const {
        std::string label = difficulty == "ExpertPlus" ? "Expert+" : difficulty;
        return mode == "Standard" ? label : mode + " " + label;
    }
};

class Report {
    struct Change {
        std::string code, detail;
        std::vector<std::pair<std::string, size_t>> places;
    };
    std::vector<Change> found;
    std::vector<std::pair<std::string, Names>> dropped;

public:
    bool endMatters = false;  // See Converted.
    void add(const char* code, const std::string& where, size_t count = 1, const std::string& detail = "") {
        if (!count) return;
        endMatters = endMatters || startsWith(code, "late_");
        auto change = std::find_if(found.begin(), found.end(), [&](auto& c) { return c.code == code && c.detail == detail; });
        if (change == found.end()) change = found.insert(found.end(), {code, detail, {}});
        for (auto& [place, n] : change->places)
            if (place == where) return void(n += count);
        change->places.push_back({where, count});
    }
    void effects(const std::string& where) { add("effects", where, 1, UNNAMED_EFFECTS); }
    void metadata(const std::string& where, const std::string& key) { add("metadata", where, 1, clip(key, 60)); }
    void drop(const Chart& chart, const std::string& reason) {
        auto known = std::find_if(dropped.begin(), dropped.end(), [&](auto& d) { return d.first == reason; });
        if (known == dropped.end()) known = dropped.insert(dropped.end(), {reason, {}});
        known->second.push_back(chart.name());
    }
    Names refusals() const {
        Names out;
        for (auto& [reason, names] : dropped) out.push_back(joinCharts(names) + ": " + reason);
        return out;
    }
    Names lines(const Names& kept) const {
        Names out, named;
        for (const std::string& line : refusals()) out.push_back("Leaves out " + line);
        for (const Change& c : found)
            if (c.code == "effects" && c.detail != UNNAMED_EFFECTS)
                for (auto& [place, n] : c.places) named.push_back(place);
        for (const Change& c : found) {
            size_t total = 0;
            bool everywhere = false;
            Names places;
            for (auto& [place, n] : c.places) {
                if (c.detail == UNNAMED_EFFECTS && contains(named, place)) continue;
                if (!place.empty() && !contains(kept, place)) continue;
                total += n, everywhere = everywhere || place.empty();
                places.push_back(place);
            }
            if (places.empty()) continue;
            std::string text;
            for (auto& [code, pattern] : TEXT)
                if (c.code == code) text = pattern;
            const std::pair<const char*, std::string> values[] = {
                {"{n}", std::to_string(total)}, {"{s}", total == 1 ? "" : "s"}, {"{y}", total == 1 ? "y" : "ies"}, {"{detail}", c.detail}};
            for (auto& [mark, value] : values)
                if (size_t at = text.find(mark); at != text.npos) text.replace(at, strlen(mark), value);
            if (!everywhere && places.size() != kept.size()) text += " (" + joinCharts(places) + ")";
            out.push_back(text);
        }
        return out;
    }
};

// ---- Cleaning one chart ------------------------------------------------------------------------

template <class F>
void eachObject(Value* list, F act) {
    if (list && list->array())
        for (Value& item : list->items())
            if (item.object()) act(item);
}
bool isCustom(const std::string& key) { return key == "customData" || key == "_customData"; }
std::string plainName(const std::string& key) { return startsWith(key, "_") ? key.substr(1) : key; }

struct Cleaner {
    Chart& chart;
    Report& report;
    double last;  // Final beat inside the song.
    std::string where = chart.name();

    // Missing or malformed beats are left for the strict importer to reject.
    bool outside(const Value& beat) const { return beat.finite() && !(beat.num() >= 0 && beat.num() <= last); }

    void keepFields(Value& table, const Fields& fields) {
        for (auto& [key, allowed] : fields)
            eachObject(table.find(key), [&, &allowed = allowed](Value& item) {
                Object& members = item.members();
                for (size_t i = members.size(); i--;) {
                    if (contains(allowed, members[i].key)) continue;
                    if (members[i].value.truthy()) isCustom(members[i].key) ? report.effects(where) : report.metadata(where, members[i].key);
                    members.erase(members.begin() + long(i));
                }
            });
    }
    // Mod data inside group lights goes; the light itself stays.
    void stripNested(Value* list) {
        eachObject(list, [&](Value& item) {
            for (const char* key : {"customData", "_customData"}) {
                if (item.on(key)) report.effects(where);
                item.erase(key);
            }
            for (Member& m : item.members()) stripNested(&m.value);
        });
    }
    void metadata(Value& table, const std::function<bool(const std::string&)>& known) {
        for (const char* key : {"customData", "_customData"}) {
            const Value* custom = table.find(key);
            if (custom && custom->object())
                for (const Member& m : custom->members()) {
                    if (!m.value.truthy()) continue;
                    if (contains(MOD_DATA, plainName(m.key))) report.effects(where);
                    else if (!contains(EDITOR_DATA, plainName(m.key))) report.metadata(where, m.key);
                }
            table.erase(key);
        }
        Object& members = table.members();
        for (size_t i = members.size(); i--;)
            if (!known(members[i].key)) {
                if (members[i].value.truthy()) report.metadata(where, members[i].key);
                members.erase(members.begin() + long(i));
            }
    }
    void filter(Value& table, const char* key, const char* code, const std::function<bool(const Value&)>& keep) {
        Value* list = table.find(key);
        if (!list || !list->array()) return;
        Array& items = list->items();
        size_t before = items.size();
        items.erase(std::remove_if(items.begin(), items.end(), [&](const Value& item) { return item.object() && !keep(item); }), items.end());
        report.add(code, where, before - items.size());
    }
    void trimWalls(Value& table, const char* key, const char* beat, const char* duration) {
        Value* list = table.find(key);
        if (!list || !list->array()) return;
        Array kept;
        size_t changed = 0;
        for (Value& wall : list->items()) {
            if (!wall.object()) continue;
            const Value &start = wall.get(beat), &length = wall.get(duration);
            if (outside(start) || (length.finite() && length.num() < 0)) {
                ++changed;
                continue;
            }
            if (start.finite() && length.finite() && start.num() + length.num() > last) {
                double shorter = std::max(0.0, last - start.num());
                wall.set(duration, shorter);
                ++changed;
            }
            kept.push_back(std::move(wall));
        }
        report.add("late_walls", where, changed);
        *list = std::move(kept);
    }
    static bool impossibleWall(const Value& wall) {
        static const struct { const char* key; int64_t low, high; } SIZE[] = {{"x", -4, 7}, {"y", 0, 2}, {"w", 1, 4}, {"h", 1, 5}};
        bool bad = false;
        for (auto& [key, low, high] : SIZE) {
            const Value& v = wall.get(key);
            if (!v.integer()) return false;
            bad = bad || v.whole() < low || v.whole() > high;
        }
        return bad || wall.get("x").whole() + wall.get("w").whole() > 8;
    }
    // Angles repeat every 360 degrees, so this never changes how a note is cut.
    void turn(Value* rows) {
        eachObject(rows, [&](Value& row) {
            const Value& angle = row.get("a");
            if (!angle.finite() || (angle.num() >= -180 && angle.num() <= 180)) return;
            double turned = std::fmod(angle.num() + 180, 360);
            if (turned < 0) turned += 360;
            row.set("a", angle.integer() ? Value(int64_t(turned - 180)) : Value(turned - 180));
            report.add("angle", where);
        });
    }
    // Removes group-light steps after the end, and only the boxes that this empties.
    void trimBoxes(Value& table, const char* key, const char* events, const std::function<double(const Value&)>& beatOf) {
        Value* groups = table.find(key);
        if (!groups || !groups->truthy()) return;
        Array kept;
        size_t removed = 0;
        for (Value& group : groups->array() ? groups->items() : kept) {
            if (!group.object()) continue;
            const Value start = group.get("b");
            if (!start.finite()) {
                kept.push_back(std::move(group));
                continue;
            }
            Array boxes;
            eachObject(group.find("e"), [&](Value& box) {
                Value* steps = box.find(events);
                if (steps && steps->array()) {
                    Array& items = steps->items();
                    size_t before = items.size();
                    items.erase(std::remove_if(items.begin(), items.end(), [&](const Value& s) { return outside(start.num() + beatOf(s)); }), items.end());
                    removed += before - items.size();
                    if (before && items.empty()) return;
                }
                boxes.push_back(std::move(box));
            });
            if (boxes.empty() && group.on("e")) continue;
            group.set("e", std::move(boxes));
            if (outside(start)) ++removed;
            else kept.push_back(std::move(group));
        }
        report.add("late_lights", where, removed);
        *groups = std::move(kept);
    }
    static double stepBeat(const Value& step) {
        const Value& beat = step.get("b");
        return beat.finite() ? beat.num() : 0;
    }
    bool rotates() const { return chart.mode == "90Degree" || chart.mode == "360Degree"; }

    void v2() {
        Value& data = chart.data;
        metadata(data, [](const std::string& k) {
            return contains(Names{"_version", "_notes", "_obstacles", "_events", "_BPMChanges", "_bookmarks", "_waypoints", "_sliders", "_specialEventsKeywordFilters"}, k);
        });
        keepFields(data, V2_FIELDS);
        filter(data, "_notes", "unknown_note", [](const Value& n) {
            const Value& t = n.get("_type", NOTHING);
            return t.is(0) || t.is(1) || t.is(3);
        });
        if (!rotates())
            filter(data, "_events", "rotation", [](const Value& e) { return !e.get("_type", NOTHING).is(14) && !e.get("_type", NOTHING).is(15); });
        filter(data, "_events", "event", [](const Value& e) {
            const Value& t = e.get("_type", NOTHING);  // 100 and 1000 change timing and speed; those are never dropped silently.
            return !t.integer() || (t.whole() >= 0 && t.whole() <= 15) || t.whole() == 100 || t.whole() == 1000;
        });
        filter(data, "_obstacles", "wall", [](const Value& w) {
            const Value &x = w.get("_lineIndex", NOTHING), &width = w.get("_width", NOTHING), &kind = w.get("_type", NOTHING);
            if (isWallPlaceholder(w) || !x.integer() || !width.integer() || !kind.integer()) return true;
            return (kind.whole() == 0 || kind.whole() == 1) && !impossibleWall(Object{{"x", x}, {"y", 0}, {"w", width}, {"h", 5}});
        });
        auto inside = [&](const Value& e) { return !outside(e.get("_time", NOTHING)); };
        filter(data, "_events", "late_lights", inside);
        filter(data, "_notes", "late_bombs", [&](const Value& n) { return !n.get("_type", NOTHING).is(3) || inside(n); });
        filter(data, "_notes", "late_notes", inside);
        trimWalls(data, "_obstacles", "_time", "_duration");
    }

    void v3() {
        Value& data = chart.data;
        auto hasKey = [](const auto& table, const std::string& k) { return std::any_of(std::begin(table), std::end(table), [&](auto& f) { return k == f.first; }); };
        metadata(data, [&](const std::string& k) {
            return hasKey(V3_FIELDS, k) || hasKey(V3_BOXES, k) ||
                   contains(Names{"version", "bpmEvents", "waypoints", "_fxEventsCollection", "basicEventTypesWithKeywords", "useNormalEventsAsCompatibleEvents"}, k);
        });
        keepFields(data, V3_FIELDS);
        for (auto& [key, events] : V3_BOXES) stripNested(data.find(key));
        turn(data.find("colorNotes"));
        if (!rotates()) {
            size_t count = 0;
            eachObject(data.find("rotationEvents"), [&](Value&) { ++count; });
            report.add("rotation", where, count);
            data.erase("rotationEvents");
            filter(data, "basicBeatmapEvents", "rotation", [](const Value& e) { return !e.get("et").is(14) && !e.get("et").is(15); });
        }
        filter(data, "basicBeatmapEvents", "event", [](const Value& e) {
            const Value& t = e.get("et");
            return !t.integer() || isLightType(t) || t.is(14) || t.is(15) || t.is(100) || t.is(1000);
        });
        filter(data, "obstacles", "wall", [](const Value& w) { return !impossibleWall(w); });
        auto inside = [&](const Value& e) { return !outside(e.get("b")); };
        for (const char* key : {"basicBeatmapEvents", "colorBoostBeatmapEvents", "rotationEvents"}) filter(data, key, "late_lights", inside);
        filter(data, "colorNotes", "late_notes", inside);
        filter(data, "bombNotes", "late_bombs", inside);
        for (const char* key : {"sliders", "burstSliders"})
            filter(data, key, "late_notes", [&](const Value& n) { return inside(n) && !outside(n.get("tb")); });
        trimWalls(data, "obstacles", "b", "d");
        const Value effects = data.get("_fxEventsCollection", NOTHING);
        for (auto& [key, events] : V3_BOXES) {
            bool floats = !strcmp(key, "vfxEventBoxGroups");
            trimBoxes(data, key, events, [&](const Value& step) {
                if (!floats || !step.integer() || !effects.object()) return stepBeat(step);
                const Value& table = effects.on("_fl") ? effects.at("_fl") : effects.get("_il", EMPTY_LIST);
                size_t i = size_t(step.whole());
                return table.array() && step.whole() >= 0 && i < table.items().size() ? stepBeat(table.items()[i]) : 0.0;
            });
        }
    }

    void v4() {
        Value &data = chart.data, &light = chart.light;
        metadata(data, [&](const std::string& k) {
            return std::any_of(V4_FIELDS.begin(), V4_FIELDS.end(), [&](auto& f) { return k == f.first; }) ||
                   contains(Names{"version", "arcsData", "chainsData", "njsEvents", "njsEventData", "rotationEvents"}, k);
        });
        keepFields(data, V4_FIELDS);
        turn(data.find("colorNotesData"));
        Array none;
        const Value smallest(Object{{"w", 1}, {"h", 1}});
        Value* table = data.find("obstaclesData");
        Array& rows = table && table->array() ? table->items() : none;
        auto row = [&](const Value& wall) -> const Value& {
            const Value& i = wall.get("i");
            return i.integer() && i.whole() >= 0 && i.whole() < int64_t(rows.size()) && rows[size_t(i.whole())].object() ? rows[size_t(i.whole())] : smallest;
        };
        filter(data, "obstacles", "wall", [&](const Value& w) { return !impossibleWall(row(w)); });
        std::set<int64_t> used;
        eachObject(data.find("obstacles"), [&](Value& w) {
            if (w.get("i").integer()) used.insert(w.get("i").whole());
        });
        for (size_t i = 0; i < rows.size(); ++i)  // Unused rows are checked too, and other rows are found by position.
            if (!used.count(int64_t(i)) && rows[i].object() && impossibleWall(rows[i])) rows[i] = smallest;
        if (Value* walls = data.find("obstacles")) {
            Array kept;
            size_t changed = 0;
            eachObject(walls, [&](Value& wall) {
                const Value start = wall.get("b"), length = row(wall).get("d");
                if (outside(start) || (length.finite() && length.num() < 0)) return void(++changed);
                if (start.finite() && length.finite() && start.num() + length.num() > last) {
                    Value shorter = row(wall);
                    shorter.set("d", std::max(0.0, last - start.num()));
                    rows.push_back(std::move(shorter));
                    wall.set("i", int64_t(rows.size()) - 1);
                    ++changed;
                }
                kept.push_back(std::move(wall));
            });
            *walls = std::move(kept);
            for (Value& item : rows)
                if (item.object() && item.get("d").finite() && (item.get("d").num() < 0 || item.get("d").num() > last))
                    item.set("d", std::clamp(item.get("d").num(), 0.0, last));
            report.add("late_walls", where, changed);
        }
        auto inside = [&](const Value& e) { return !outside(e.get("b")); };
        filter(data, "colorNotes", "late_notes", inside);
        filter(data, "bombNotes", "late_bombs", inside);
        for (const char* key : {"arcs", "chains"})
            filter(data, key, "late_notes", [&](const Value& n) { return !outside(n.get("hb")) && !outside(n.get("tb")); });
        metadata(light, [](const std::string&) { return true; });
        for (Member& m : light.members()) stripNested(&m.value);
        keepFields(light, {{"basicEvents", {"b", "i"}}, {"colorBoostEvents", {"b", "i"}}, {"waypoints", {"b", "i", "r"}}});
        for (const char* key : {"basicEvents", "colorBoostEvents", "waypoints"}) filter(light, key, "late_lights", inside);
        trimBoxes(light, "eventBoxGroups", "l", stepBeat);
    }
};

// ---- Info.dat ----------------------------------------------------------------------------------

// Scales a colour that is too bright as a whole, so that its hue stays the same.
Value dimmed(const Value& value) {
    double peak = 1;
    for (const char* key : {"r", "g", "b", "a"}) {
        const Value* v = value.find(key);
        if (!v && *key == 'a') continue;
        if (!v || !v->finite()) return NOTHING;
        if (*key != 'a') peak = std::max(peak, v->num());
    }
    Object out;
    for (const char* key : {"r", "g", "b", "a"}) out.push_back({key, std::clamp(value.get(key, Value(1)).num() / (*key == 'a' ? 1 : peak), 0.0, 1.0)});
    return out;
}
void fixColours(Value& table, const Names& names, Report& report, const std::string& where) {
    for (const std::string& name : names) {
        const Value* value = table.find(name);
        if (!value || value->null() || value->text()) continue;  // Colours written as text cannot be too bright.
        Value fixed = dimmed(*value);
        if (fixed.null()) {
            table.erase(name);
            report.add("colour_bad", where);
            continue;
        }
        bool same = true;
        for (const Member& m : fixed.members()) same = same && m.value == value->get(m.key, Value(1));
        if (!same) {
            table.set(name, fixed);
            report.add("colour", where);
        }
    }
}
Value accepted(const Value& custom, Place place, Report& report, const std::string& where) {
    Value out(Object{});
    if (!custom.object()) return out;
    for (const Member& m : custom.members()) {
        try {
            checkMetadata(Object{m}, place);
            out.set(m.key, m.value);
        } catch (const Refuse&) {
            std::string name = plainName(m.key);
            if (contains(MOD_DATA, name)) report.effects(where);
            else if (name != "requirements" && name != "suggestions") report.metadata(where, m.key);
        }
    }
    return out;
}
// Quest SongCore matches registered names ignoring whitespace and case. Only the
// capabilities our PS4 engine actually supplies may authorize an unmodified chart.
std::string capabilityName(const std::string& raw) {
    if (raw.size() > 256) return "Unknown requirement: " + clip(raw, 80);
    const auto key = songcore::sanitize(raw);
    for (const MapMod& m : MAP_MODS)
        if (key == songcore::sanitize(m.name)) return m.name;
    if (key == "cinema") return "Cinema";
    // Quest MappingExtensions src/main.cpp: requirementNames.
    if (key == "mappingextensions-precisionplacement" || key == "mappingextensions-extranoteangles" || key == "mappingextensions-morelanes")
        return "Mapping Extensions";
    return clip(raw, 80);
}
Names modNames(const Value& custom, const std::string& key) {
    const Value& list = custom.get("_" + key, custom.get(key, EMPTY_LIST));
    Names out;
    if (list.array())
        for (const Value& v : list.items()) out.push_back(v.text() ? capabilityName(v.str()) : "?");
    return out;
}
// Returns why this difficulty cannot be played without mods, or nothing.
std::string checkMods(const Chart& chart, const Value& custom, Report& report) {
    Names all = modNames(custom, "requirements"), needed;
    for (const std::string& name : all)
        if (name != "Chroma" && name != "Cinema") needed.push_back(name);  // Those two only change how a map looks.
    if (!needed.empty()) return "made for " + join(needed, " and ") + ", which OrBeats can't play in this map";
    for (const std::string& name : modNames(custom, "suggestions"))
        if (!contains(all, name)) all.push_back(name);
    for (const std::string& name : all)
        report.add("effects", chart.name(), 1,
                   name == "Chroma" ? CHROMA : name + ": " + (name == "Cinema" ? "the background video"
                                  : name == "Noodle Extensions" ? "optional note and wall effects" : "optional effects"));
    return "";
}

// ---- Charts for the plugin's mods ----------------------------------------------------------------

// The mods for this difficulty, if there are any for all that it needs. As on a PC, Chroma works when it is only suggested, too.
unsigned wantedMods(const Value& custom) {
    Names wanted = modNames(custom, "requirements");
    for (const std::string& name : wanted)
        if (name != "Cinema" && std::none_of(std::begin(MAP_MODS), std::end(MAP_MODS), [&](const MapMod& m) { return name == m.name; })) return 0;
    if (contains(modNames(custom, "suggestions"), "Chroma")) wanted.push_back("Chroma");
    unsigned out = 0;
    for (const MapMod& m : MAP_MODS)
        if (contains(wanted, std::string(m.name))) out |= m.bit;
    return out;
}
std::string letters(unsigned mods) {
    std::string out;
    for (const MapMod& m : MAP_MODS)
        if (mods & m.bit) out += m.letter;
    return out;
}
bool hasModData(const Value& chart) {
    for (const Member& m : chart.members()) {
        if (isCustom(m.key))
            for (const Member& c : m.value.object() ? m.value.members() : Object{})
                if (contains(MOD_DATA, plainName(c.key)) && c.value.truthy()) return true;
        if (m.value.array())
            for (const Value& item : m.value.items())
                if (item.object() && (item.on("customData") || item.on("_customData"))) return true;
    }
    return false;
}
// Construct before the workers start: the PS4 build has no guards on function-local statics.
const Names V2{"_notes", "_obstacles", "_events", "_sliders", "_waypoints"};
const Names V3{"bpmEvents", "rotationEvents", "colorNotes", "bombNotes", "obstacles", "sliders", "burstSliders", "waypoints", "basicBeatmapEvents",
               "colorBoostBeatmapEvents", "lightColorEventBoxGroups", "lightRotationEventBoxGroups", "lightTranslationEventBoxGroups"};

// The chart as it was made. The game's loader looks for the version at the very start and expects every list, and the plugin looks for the mods.
Value withMods(const Value& chart, const std::string& mods) {
    const bool old = chart.has("_version");
    const char *key = old ? "_version" : "version", *words = old ? "_specialEventsKeywordFilters" : "basicEventTypesWithKeywords";
    std::string version = versionOf(chart, key);
    if (!startsWith(version, old ? "2." : "3.")) throw Refuse("mods are not supported in format " + clip(version.empty() ? "?" : version, 20));
    if (std::count(version.begin(), version.end(), '.') == 1) version += ".0";
    if (version.size() > 12 || version.find_first_not_of("0123456789.") != version.npos) throw Refuse("unknown format " + clip(version, 20));
    Object out{{key, version}, {"orbeatsMods", mods}};
    for (const std::string& name : old ? V2 : V3)
        if (!chart.get(name, NOTHING).array()) out.push_back({name, Array{}});
    if (!chart.get(words, NOTHING).object()) out.push_back({words, Object{{old ? "_keywords" : "d", Array{}}}});
    for (const Member& m : chart.members())
        if (std::none_of(out.begin(), out.end(), [&](const Member& o) { return o.key == m.key; })) out.push_back(m);
    return out;
}
// For players who chose another stage in the game's settings: the plain lights.
Value plainLights(Chart chart, double last, const Value& bpm) {
    const bool old = chart.data.has("_version");
    for (const char* key : {"_notes", "_obstacles", "_sliders", "colorNotes", "bombNotes", "obstacles", "sliders", "burstSliders"})
        if (chart.data.has(key)) chart.data.set(key, Array{});
    try {
        Report ignored;
        Cleaner cleaner{chart, ignored, last};
        old ? cleaner.v2() : cleaner.v3();
        int placeholders = 0;
        return lightshowOf(v3ToConstantTempo(old ? v2ToV3(chart.data, false, bpm, &placeholders) : std::move(chart.data), bpm));
    } catch (const Refuse&) {
        return lightshowOf(EMPTY_OBJECT);
    }
}

class Adapted {
    MapSource source;
    std::string stage;
    bool v4;
    unsigned mods;  // Those that are installed.

    const char *CUSTOM, *PALETTE;

    Names colourNames() const {
        Names out;
        for (const char* c : LEGACY_COLORS) out.push_back(v4 ? c + 1 : c);
        return out;
    }

    void collect() {
        Value& info = source.info;
        const char* key = v4 ? "customData" : "_customData";
        info.set(key, accepted(info.get(key, EMPTY_OBJECT), Place::Info, report, ""));
        const Names scheme(std::begin(COLORS), std::end(COLORS));
        eachObject(info.find(v4 ? "colorSchemes" : "_colorSchemes"), [&](Value& s) {
            if (v4) fixColours(s, scheme, report, "");
            else if (Value* content = s.find("colorScheme"); content && content->object()) fixColours(*content, scheme, report, "");
        });
        const Value& stages = info.get(v4 ? "environmentNames" : "_environmentNames", EMPTY_LIST);
        std::set<std::string> seen;
        auto add = [&](const Value& mode, const Value& entry) {
            Chart chart{mode.text() ? mode.str() : "None", entry.textOr(v4 ? "difficulty" : "_difficulty", ""), entry, {}};
            Value custom = entry.get(CUSTOM, EMPTY_OBJECT);
            std::string reason;
            if (modeIndex(chart.mode) < 0) reason = "OrBeats does not know " + clip(chart.mode, 40) + " charts";
            else if (diffIndex(chart.difficulty) < 0) reason = "unknown difficulty name";
            else {
                const unsigned wanted = v4 ? 0 : wantedMods(custom), lacking = wanted & NEEDED_MODS & ~mods;
                if (lacking) reason = "needs " + mapModNames(lacking) + ", which you can install in Mods";
                else if (wanted & mods) chart.mods = letters(wanted);  // Also the one for Chroma when it is not there: installing it later is enough.
                else reason = checkMods(chart, custom, report);
            }
            if (!chart.mods.empty() && (contains(modNames(custom, "requirements"), "Cinema") || contains(modNames(custom, "suggestions"), "Cinema"))) report.add("effects", chart.name(), 1, "Cinema: the background video");
            if (seen.count(chart.name())) reason = "listed twice";
            if (!reason.empty()) return report.drop(chart, reason);
            seen.insert(chart.name());
            Report kept;  // Nothing of these is lost.
            chart.entry.set(CUSTOM, accepted(custom, v4 ? Place::DifficultyV4 : Place::DifficultyV2, chart.mods.empty() ? report : kept, chart.name()));
            fixColours(*chart.entry.find(CUSTOM), colourNames(), report, chart.name());
            const Value& index = entry.get(v4 ? "environmentNameIdx" : "_environmentNameIdx", v4 ? ZERO : NOTHING);
            if (!v4) chart.stage = info.textOr("_environmentName", "");
            if (index.integer() && stages.array() && index.whole() >= 0 && index.whole() < int64_t(stages.items().size())) {
                const Value& name = stages.items()[size_t(index.whole())];
                chart.stage = name.text() ? name.str() : "";
            }
            chart.hasLight = v4;
            charts.push_back(std::move(chart));
        };
        if (v4) {
            for (const Value& entry : info.at("difficultyBeatmaps").items()) add(entry.get("characteristic", NOTHING), entry);
        } else {
            for (const Value& group : info.get("_difficultyBeatmapSets", EMPTY_LIST).items())
                for (const Value& entry : group.get("_difficultyBeatmaps", EMPTY_LIST).items()) add(group.get("_beatmapCharacteristicName", NOTHING), entry);
        }
    }

    void clean(double seconds) {
        double last = 0;
        if (v4)
            for (const Value& region : source.chart(source.info.at("audio").at("audioDataFilename"))->at("bpmData").items()) last = std::max(last, region.at("eb").num());
        std::vector<Chart> kept;
        for (Chart& chart : charts) {
            try {
                auto read = [&](const char* key) {
                    try {
                        return v4 ? *source.chart(chart.entry.at(key)) : source.take(chart.entry.at(key));  // Lights of format 4 are often shared.
                    } catch (const Refuse&) {
                        throw Refuse("the chart file cannot be read");
                    }
                };
                chart.data = read(v4 ? "beatmapDataFilename" : "_beatmapFilename");
                if (chart.mods == "C" && !hasModData(chart.data)) {  // It says so, but there is nothing to be shown.
                    chart.mods.clear();
                    report.add("effects", chart.name(), 1, CHROMA);
                }
                if (!v4) {
                    if (!chart.data.on("version") && !chart.data.on("_version") && chart.data.has("_notes")) {
                        chart.data.set("_version", "2.0.0");
                        report.add("version", chart.name());
                    }
                    Tempo tempo(source.info.at("_beatsPerMinute"), chart.data.get("bpmEvents", EMPTY_LIST));
                    size_t i = 0;
                    while (i + 1 < tempo.seconds.size() && tempo.seconds[i + 1] <= seconds) ++i;
                    last = tempo.beats[i] + (seconds - tempo.seconds[i]) * tempo.bpms[i] / 60 - 1e-4;  // Clear of rounding.
                }
                Cleaner cleaner{chart, report, last};
                if (!chart.mods.empty()) {
                    chart.light = plainLights(chart, last, source.info.at("_beatsPerMinute"));
                    chart.data = withMods(chart.data, chart.mods);
                    Names names;
                    for (const MapMod& m : MAP_MODS)
                        if (chart.mods.find(m.letter) != chart.mods.npos && mods & m.bit) names.push_back(m.name);
                    report.add("mods", chart.name(), 1, join(names, ", "));
                } else if (v4) {
                    chart.light = read("lightshowDataFilename");
                    cleaner.v4();
                } else {
                    chart.data.has("_version") ? cleaner.v2() : cleaner.v3();
                }
                kept.push_back(std::move(chart));
            } catch (const Refuse& e) {
                report.drop(chart, clip(e.what(), 300));
            }
        }
        charts = std::move(kept);
    }

    // The PS4 bundle has one stage per song, and group lights only fit the stage they were made for.
    void chooseStage() {
        std::vector<std::pair<std::string, int>> known;
        for (const Chart& chart : charts)
            if (isStage(chart.stage)) {
                auto entry = std::find_if(known.begin(), known.end(), [&](auto& k) { return k.first == chart.stage; });
                if (entry == known.end()) known.push_back({chart.stage, 1});
                else ++entry->second;
            }
        int most = 0;
        for (auto& [name, count] : known)
            if (count > most) stage = name, most = count;
        for (Chart& chart : charts) {
            if (chart.stage == stage) continue;
            Value& table = chart.hasLight ? chart.light : chart.data;
            Names keys{"eventBoxGroups"};
            if (!chart.hasLight) keys = {V3_BOXES[0].first, V3_BOXES[1].first, V3_BOXES[2].first, V3_BOXES[3].first, "_fxEventsCollection"};
            bool had = false;
            for (const std::string& key : keys) had = table.on(key) || had, table.erase(key);
            if (had || !stage.empty())
                report.add(had ? "stage_lights" : "stage", chart.name(), 1,
                           stage.empty() ? "a standard stage" : "the " + stage.substr(0, stage.size() - 11) + " stage");
        }
    }

    // The PS4 keeps one set of colours per difficulty, whatever the characteristic.
    void shareColours() {
        std::map<std::string, const Chart*> first;
        for (Chart& chart : charts) {
            const Chart* prior = first.emplace(chart.difficulty, &chart).first->second;
            const Value palette = prior->entry.get(PALETTE, NOTHING);
            if (prior == &chart || palette == chart.entry.get(PALETTE, NOTHING)) continue;
            chart.entry.erase(PALETTE);
            if (!palette.null()) chart.entry.set(PALETTE, palette);
            report.add("palette", chart.name());
        }
    }

public:
    Report report;
    std::vector<Chart> charts;

    Adapted(const MapSource& original, double seconds, unsigned installed)
        : source(original), v4(source.isV4()), mods(installed), CUSTOM(v4 ? "customData" : "_customData"), PALETTE(v4 ? "beatmapColorSchemeIdx" : "_beatmapColorSchemeIdx") {
        collect();
        clean(seconds);
        chooseStage();
        shareColours();
    }

    MapSource write(const std::vector<Chart>& chosen) const {
        MapSource out = source;
        out.charts.clear();
        if (v4) out.charts = source.charts;  // Keeps the tempo regions.
        Array entries;
        std::vector<std::pair<std::string, Array>> groups;
        int number = 0;
        for (const Chart& chart : chosen) {
            Value entry = chart.entry;
            std::string name = format("chart-%d.dat", number), light = format("light-%d.dat", number);
            ++number;
            out.charts[name] = std::make_shared<Value>(chart.data);
            if (v4) {
                out.charts[light] = std::make_shared<Value>(chart.light);
                entry.set("beatmapDataFilename", name), entry.set("lightshowDataFilename", light);
                if (!stage.empty()) entry.set("environmentNameIdx", 0);
                entries.push_back(std::move(entry));
                continue;
            }
            entry.erase("_environmentNameIdx");
            entry.set("_beatmapFilename", name);
            if (!chart.mods.empty()) {
                out.charts[light] = std::make_shared<Value>(chart.light);
                entry.set("_orbeatsMods", chart.mods), entry.set("_orbeatsLightshow", light);
            }
            auto group = std::find_if(groups.begin(), groups.end(), [&](auto& g) { return g.first == chart.mode; });
            if (group == groups.end()) group = groups.insert(groups.end(), {chart.mode, {}});
            group->second.push_back(std::move(entry));
        }
        if (v4) {
            out.info.set("difficultyBeatmaps", std::move(entries));
            if (!stage.empty()) out.info.set("environmentNames", Array{stage});
        } else {
            Array sets;
            for (auto& [mode, list] : groups) sets.push_back(Object{{"_beatmapCharacteristicName", mode}, {"_difficultyBeatmaps", std::move(list)}});
            out.info.set("_difficultyBeatmapSets", std::move(sets));
            if (!stage.empty()) out.info.set("_environmentName", stage), out.info.erase("_environmentNames");
        }
        return out;
    }
};

// Drops the importer's own difficulty prefix, because the caller names the difficulty.
std::string reasonOf(const Refuse& e) {
    std::string text = e.what();
    if (startsWith(text, "None of its difficulties holds")) return "it only contains lights";
    if (size_t at = text.find(".dat): "); at != text.npos) text = text.substr(at + 7);
    return clip(text, 300);
}

}  // namespace

Converted adaptMap(const MapSource& source, SongAudio audio, const Refuse& problem, unsigned mods) {
    std::optional<Adapted> plan;
    try {
        plan.emplace(source, double(audio.samples) / 44100, mods);
    } catch (const Malformed&) {
        throw problem;  // Damaged beyond this step, so the first reason is the useful one.
    }
    std::vector<Chart> charts = plan->charts;
    auto finish = [&](Song song) {
        Names kept;
        for (const Chart& c : charts) kept.push_back(c.name());
        Names changes = plan->report.lines(kept);
        if (changes.empty()) throw problem;
        return Converted{std::move(song), std::move(audio), std::move(changes), plan->report.endMatters};
    };
    auto nothingLeft = [&] { return Refuse("No difficulty can be installed. " + join(plan->report.refusals(), "; ")); };
    if (charts.empty()) throw nothingLeft();
    try {
        return finish(importExact(plan->write(charts), audio));
    } catch (const Refuse& stillRefused) {
        // Find the difficulties that the strict importer refuses, and say why.
        std::vector<Chart> kept;
        for (const Chart& chart : charts) {
            try {
                importExact(plan->write({chart}), audio);
                kept.push_back(chart);
            } catch (const Refuse& e) {
                plan->report.drop(chart, reasonOf(e)), plan->report.endMatters = true;
            }
        }
        if (kept.size() == charts.size()) throw;
        charts = std::move(kept);
    }
    if (charts.empty()) throw nothingLeft();
    return finish(importExact(plan->write(charts), audio));
}

}  // namespace orb
