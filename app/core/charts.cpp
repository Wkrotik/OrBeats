#include "charts.h"

#include <algorithm>
#include <cmath>

namespace orb {

using Rows = std::vector<Range>;
static const Value FALSE(false), EMPTY_TEXT("");

std::string versionOf(const Value& data, const char* key) {
    const Value* v = data.find(key);
    return !v ? "" : v->text() ? v->str() : v->number() ? numberText(v->num()) : "";
}
static bool isFormat(const Value& data, const char* key, const char* prefix) { return startsWith(versionOf(data, key), prefix); }

static std::string unknownFields(const Value& data, std::initializer_list<const char*> known) {
    std::vector<std::string> out;
    for (const Member& m : data.members())
        if (std::none_of(known.begin(), known.end(), [&](const char* k) { return m.key == k; })) out.push_back(m.key);
    std::sort(out.begin(), out.end());
    return join(out, ", ");
}
static bool noKeywords(const Value& data) {
    const Value* k = data.find("basicEventTypesWithKeywords");
    if (!k) return true;
    if (!k->object()) return false;
    return k->members().empty() || (k->members().size() == 1 && k->has("d") && k->at("d").array() && k->at("d").items().empty());
}
static const Array& listOf(const Value& data, const char* key) { return data.get(key, EMPTY_LIST).items(); }
static bool isWhole(const Value& v, int64_t low, int64_t high) { return v.integer() && v.whole() >= low && v.whole() <= high; }

// ---- Tempo -------------------------------------------------------------------------------------

Tempo::Tempo(const Value& baseBpm, const Value& events) : base(finite(baseBpm, "base BPM", 1, 1000)), bpms{base} {
    if (!events.array() || events.items().size() > 10000) throw Refuse("invalid BPM event list");
    double last = -1;
    for (const Value& e : events.items()) {
        if (!e.object() || !e.has("m") || !unknownFields(e, {"b", "m"}).empty()) throw Refuse("invalid BPM event shape");
        double b = finite(e.get("b"), "BPM event beat", 0, 1000000), m = finite(e.at("m"), "BPM event value", 1, 1000000);
        if (b <= last) throw Refuse("BPM events must be strictly increasing");
        last = b;
        if (b == 0) {
            bpms[0] = m;
        } else {
            double t = time(b);
            beats.push_back(b), seconds.push_back(t), bpms.push_back(m);
        }
    }
}
double Tempo::time(const Value& value) const {
    double beat = finite(value, "beat position", 0, 1000000);
    size_t i = size_t(std::upper_bound(beats.begin(), beats.end(), beat) - beats.begin()) - 1;
    return seconds[i] + (beat - beats[i]) * 60 / bpms[i];
}
bool Tempo::changes() const {
    return std::any_of(bpms.begin(), bpms.end(), [&](double b) { return b != bpms[0]; });
}

// ---- Format 2 ----------------------------------------------------------------------------------

void checkBookmarks(const Value& value, bool legacy) {
    if (!value.array() || value.items().size() > 10000) throw Refuse("invalid editor bookmark list");
    const char *beat = legacy ? "_time" : "b", *name = legacy ? "_name" : "n", *color = legacy ? "_color" : "c";
    for (const Value& marker : value.items()) {
        if (!marker.object() || !marker.has(beat) || !marker.has(name) || !unknownFields(marker, {beat, name, color}).empty())
            throw Refuse("unsupported editor bookmark fields");
        const Value& at = marker.at(beat);
        if (!at.finite() || std::fabs(at.num()) > 1000000) throw Refuse("invalid editor bookmark beat");
        if (!marker.at(name).text() || codepoints(marker.at(name).str()) > 1000) throw Refuse("invalid editor bookmark name");
        if (const Value* c = marker.find(color))
            if (!c->array() || c->items().size() != 4 || std::any_of(c->items().begin(), c->items().end(), [](auto& x) { return !x.finite(); }))
                throw Refuse("invalid editor bookmark color");
    }
}

// Editor-grid markers never move objects. Applying them would retime the song wrongly.
static void checkGridMarkers(const Value& value) {
    if (!value.array()) throw Refuse("invalid V2 editor BPM marker list");
    for (const Value& marker : value.items()) {
        if (!marker.object() || !marker.has("_time") || !marker.has("_BPM") ||
            !unknownFields(marker, {"_time", "_BPM", "_beatsPerBar", "_metronomeOffset"}).empty())
            throw Refuse("unsupported V2 editor BPM marker fields");
        for (const Member& m : marker.members())
            if (!m.value.finite()) throw Refuse("invalid V2 editor BPM marker values");
        if (marker.at("_BPM").num() <= 0 || marker.get("_beatsPerBar", Value(4)).num() <= 0) throw Refuse("invalid V2 editor BPM marker values");
    }
}

void checkEditorMetadata(const Value& custom) {
    if (!custom.object()) throw Refuse("V2 chart custom metadata must be an object");
    for (const Member& m : custom.members()) {
        const Value& v = m.value;
        if (m.key == "_bookmarks") checkBookmarks(v, true);
        else if (m.key == "_BPMChanges" || m.key == "_bpmChanges") checkGridMarkers(v);
        else if (m.key == "_bookmarksUseOfficialBpmEvents" && v.boolean()) continue;
        else if (m.key == "_atlasBeatsMap" && isWhole(v, 0, 0xffffffff)) continue;
        else if (m.key == "_time" && v.finite()) continue;
        else if ((m.key == "_requirements" || m.key == "_suggestions") && v.array() && v.items().empty()) continue;
        else throw Refuse("unsupported V2 chart custom metadata: " + m.key);
    }
}

// Only the exact all-zero entry that old editors wrote, never real geometry.
bool isWallPlaceholder(const Value& w) {
    if (!w.object() || w.members().size() != 5) return false;
    for (const char* key : {"_lineIndex", "_type", "_width"})
        if (!w.has(key) || !isWhole(w.at(key), 0, 0)) return false;
    for (const char* key : {"_time", "_duration"})
        if (!w.has(key) || !w.at(key).number() || w.at(key).num() != 0) return false;
    return true;
}

Value v2ToV3(const Value& data, bool allowRotations, const Value& baseBpm, int* placeholders) {
    if (!isFormat(data, "_version", "2.")) throw Refuse("requires V2 beatmap version 2.x");
    const Value& markers = data.get("_BPMChanges", EMPTY_LIST);
    checkGridMarkers(markers);
    for (const Value& m : markers.items())
        if (!baseBpm.finite() || baseBpm.num() <= 0 || m.at("_BPM").num() != baseBpm.num())
            throw Refuse("unsupported top-level V2 BPM changes; runtime timing cannot be dropped");
    checkEditorMetadata(data.get("_customData", EMPTY_OBJECT));
    auto emptyList = [](const Value* v) { return !v || (v->array() && v->items().empty()); };
    if (!emptyList(data.find("_waypoints"))) throw Refuse("nonempty V2 waypoints are unsupported");
    if (!emptyList(data.find("_sliders"))) throw Refuse("unsupported nonempty V2 _sliders");
    if (const Value* k = data.find("_specialEventsKeywordFilters"))
        if (!k->object() || (!k->members().empty() && (k->members().size() != 1 || !k->has("_keywords") || !emptyList(k->find("_keywords")))))
            throw Refuse("unsupported nonempty V2 _specialEventsKeywordFilters");
    std::string unknown = unknownFields(data, {"_version", "_notes", "_obstacles", "_events", "_BPMChanges", "_bookmarks", "_customData",
                                               "_waypoints", "_sliders", "_specialEventsKeywordFilters"});
    if (!unknown.empty()) throw Refuse("unsupported V2 fields: " + unknown);

    Array notes, bombs, walls, events, rotations, boosts;
    for (const Value& n : listOf(data, "_notes")) {
        const Value& type = n.get("_type", NOTHING);
        if (!unknownFields(n, {"_time", "_lineIndex", "_lineLayer", "_type", "_cutDirection"}).empty() || !(type.is(0) || type.is(1) || type.is(3)))
            throw Refuse("unsupported V2 note/mod data");
        Object out{{"b", n.at("_time")}, {"x", n.at("_lineIndex")}, {"y", n.at("_lineLayer")}};
        if (type.is(3)) {
            bombs.push_back(std::move(out));
        } else {
            out.push_back({"c", type}), out.push_back({"d", n.at("_cutDirection")}), out.push_back({"a", 0});
            notes.push_back(std::move(out));
        }
    }
    int ignored = 0;
    for (const Value& w : listOf(data, "_obstacles")) {
        const Value& type = w.get("_type", NOTHING);
        if (!unknownFields(w, {"_time", "_lineIndex", "_type", "_duration", "_width"}).empty() || !(type.is(0) || type.is(1)))
            throw Refuse("unsupported V2 wall/mod data");
        if (isWallPlaceholder(w)) {
            ++ignored;
            continue;
        }
        bool crouch = type.is(1);
        walls.push_back(Object{{"b", w.at("_time")}, {"x", w.at("_lineIndex")}, {"y", crouch ? 2 : 0},
                               {"d", w.at("_duration")}, {"w", w.at("_width")}, {"h", crouch ? 3 : 5}});
    }
    for (const Value& e : listOf(data, "_events")) {
        const Value &type = e.get("_type", NOTHING), &value = e.get("_value", NOTHING);
        if (!unknownFields(e, {"_time", "_type", "_value", "_floatValue"}).empty() || !type.integer())
            throw Refuse("unsupported V2 event/rotation/mod data");
        int64_t t = type.whole();
        if ((t == 14 || t == 15) && allowRotations) {  // Early and late rotation; the value selects an angle.
            static const int ANGLES[] = {-60, -45, -30, -15, 15, 30, 45, 60};
            if (!isWhole(value, 0, 7)) throw Refuse("invalid V2 rotation value");
            if (const Value* f = e.find("_floatValue"))
                if (!f->finite()) throw Refuse("invalid V2 rotation float");
            rotations.push_back(Object{{"b", e.at("_time")}, {"e", t - 14}, {"r", ANGLES[value.whole()]}});
        } else if (t < 0 || t > 13) {
            throw Refuse("unsupported V2 event/rotation/mod data");
        } else if (t == 5) {  // Format 3 keeps colour switches in their own list.
            if (!value.integer()) throw Refuse("invalid V2 colour boost value");
            boosts.push_back(Object{{"b", e.at("_time")}, {"o", value.whole() == 1}});
        } else {
            events.push_back(Object{{"b", e.at("_time")}, {"et", type}, {"i", e.at("_value")}, {"f", e.get("_floatValue", Value(1.0))}});
        }
    }
    if (placeholders) *placeholders = ignored;
    Value out(Object{{"version", "3.3.0"}, {"colorNotes", std::move(notes)}, {"bombNotes", std::move(bombs)},
                     {"obstacles", std::move(walls)}, {"basicBeatmapEvents", std::move(events)}});
    if (!rotations.empty()) out.set("rotationEvents", std::move(rotations));
    if (!boosts.empty()) out.set("colorBoostBeatmapEvents", std::move(boosts));
    return out;
}

// ---- Format 3 lighting -------------------------------------------------------------------------

static const char* const COLOR_BOXES = "lightColorEventBoxGroups";
static const char* const ROTATION_BOXES = "lightRotationEventBoxGroups";

bool hasBoxes(const Value& data) { return data.on(COLOR_BOXES) || data.on(ROTATION_BOXES); }

static void lightNumber(const Value& v, const char* label, double low, double high, bool whole = false) {
    if ((whole && !v.integer()) || !v.finite() || v.num() < low || v.num() > high) throw Refuse(std::string("invalid lighting ") + label);
}
// Unlike checkRecord, missing fields are left alone here.
static void lightRecord(const Value& value, const Rows& fields, const char* label, const char* except = "", const char* except2 = "") {
    if (!value.object()) throw Refuse(std::string("unsupported lighting ") + label + " fields");
    for (const Member& m : value.members()) {
        if (m.key == except || m.key == except2) continue;
        auto f = std::find_if(fields.begin(), fields.end(), [&](const Range& r) { return m.key == r.key; });
        if (f == fields.end()) throw Refuse(std::string("unsupported lighting ") + label + " fields");
        lightNumber(m.value, (std::string(label) + "." + m.key).c_str(), f->low, f->high, f->whole);
        if (f->low == -1 && f->high == 102 && m.value.num() > 30 && m.value.num() < 100) throw Refuse("invalid lighting ease enum");
    }
}
static Array checkedBoosts(const Value& entries, double maxBeat) {
    if (!entries.array() || entries.items().size() > 200000) throw Refuse("invalid colorBoostBeatmapEvents list");
    Array out;
    for (const Value& item : entries.items()) {
        if (!item.object() || !unknownFields(item, {"b", "o"}).empty()) throw Refuse("invalid colorBoostBeatmapEvents shape");
        lightNumber(item.get("b"), "boost beat", 0, maxBeat);
        const Value& on = item.get("o", FALSE);
        if (!on.boolean()) throw Refuse("invalid colorBoostBeatmapEvents boost boolean");
        out.push_back(Object{{"b", item.get("b")}, {"o", on}});
    }
    return out;
}
static const Rows& filterFields() {
    static const Rows fields{{"f", 0, 2, true},      {"p", 0, 100000, true}, {"t", 0, 100000, true},
                             {"r", 0, 1, true},      {"c", 0, 100000, true}, {"n", 0, 3, true},
                             {"s", -2147483648.0, 2147483647.0, true}, {"l", 0, 1, false}, {"d", 0, 3, true}};
    return fields;
}
static void checkBoxes(const Value& data, double maxBeat) {
    size_t total = 0;
    for (const char* key : {COLOR_BOXES, ROTATION_BOXES}) {
        bool color = key == COLOR_BOXES;
        const char* steps = color ? "e" : "l";
        Rows box{{"w", 0, maxBeat, false}, {"d", 0, 2, true}, {"t", 0, 2, true}, {"b", 0, 1, true}, {"i", -1, 102, true}}, step{{"b", 0, maxBeat, false}};
        if (color) {
            box.insert(box.end(), {{"r", -10000, 10000, false}});
            step.insert(step.end(), {{"i", 0, 2, true}, {"c", -1, 2, true}, {"s", 0, 100, false}, {"f", 0, 10000, true}, {"sb", 0, 100, false}, {"sf", 0, 10000, true}});
        } else {
            box.insert(box.end(), {{"s", -10000, 10000, false}, {"a", 0, 2, true}, {"r", 0, 1, true}});
            step.insert(step.end(), {{"p", 0, 1, true}, {"e", -1, 102, true}, {"l", 0, 10000, true}, {"r", -100000, 100000, false}, {"o", 0, 2, true}});
        }
        const Value& groups = data.get(key, EMPTY_LIST);
        if (!groups.array() || groups.items().size() > 20000) throw Refuse("invalid lighting group list");
        for (const Value& group : groups.items()) {
            if (!group.object() || !unknownFields(group, {"b", "g", "e"}).empty()) throw Refuse("unsupported lighting group fields");
            lightNumber(group.get("b"), "group beat", 0, maxBeat);
            lightNumber(group.get("g"), "group ID", 0, 1023, true);
            const Value& boxes = group.get("e", EMPTY_LIST);
            if (!boxes.array() || boxes.items().size() > 1024) throw Refuse("invalid lighting box list");
            for (const Value& b : boxes.items()) {
                if (!b.object()) throw Refuse("invalid lighting box object");
                lightRecord(b, box, "box", "f", steps);
                lightRecord(b.get("f", EMPTY_OBJECT), filterFields(), "filter");
                const Value& events = b.get(steps, EMPTY_LIST);
                if (!events.array() || events.items().size() > 20000) throw Refuse("invalid lighting base-event list");
                for (const Value& e : events.items()) {
                    lightRecord(e, step, "base event");
                    if (group.get("b").num() + e.get("b").num() > maxBeat + 1e-5) throw Refuse("lighting base event exceeds song");
                }
                total += 1 + events.items().size();
                if (total > 400000) throw Refuse("lighting event budget exceeded");
            }
        }
    }
}
Value lightshowOf(const Value& data) {
    Value out(Object{{"version", "3.3.0"}});
    for (const char* key : {"basicBeatmapEvents", "colorBoostBeatmapEvents", COLOR_BOXES, ROTATION_BOXES, "lightTranslationEventBoxGroups"})
        out.set(key, data.get(key, EMPTY_LIST));
    if (const Value* flag = data.find("useNormalEventsAsCompatibleEvents")) out.set("useNormalEventsAsCompatibleEvents", *flag);
    return out;
}

// ---- Format 3 at a constant tempo --------------------------------------------------------------

static void checkArcs(const Value& entries, double maxBeat) {
    if (!entries.array() || entries.items().size() > 100000) throw Refuse("invalid sliders (arcs) list");
    int index = 0;
    for (const Value& arc : entries.items()) {
        std::string prefix = format("sliders (arc %d)", index++);
        if (!arc.object() || arc.members().size() != 12 ||
            !unknownFields(arc, {"b", "c", "x", "y", "d", "mu", "tb", "tx", "ty", "tc", "tmu", "m"}).empty())
            throw Refuse(prefix + ": unsupported fields; vanilla V3 SliderData required");
        double head = finite(arc.at("b"), prefix + " head beat", 0, maxBeat), tail = finite(arc.at("tb"), prefix + " tail beat", 0, maxBeat);
        if (tail <= head) throw Refuse(prefix + ": tail beat must be after head beat");
        static const std::pair<const char*, int> LIMITS[] = {{"c", 1}, {"x", 3}, {"tx", 3}, {"y", 2}, {"ty", 2}, {"d", 8}, {"tc", 8}, {"m", 2}};
        for (auto [key, high] : LIMITS)
            if (!isWhole(arc.at(key), 0, high)) throw Refuse(prefix + ": invalid " + key);
        for (const char* key : {"mu", "tmu"}) finite(arc.at(key), prefix + " " + key, -100, 100);
    }
}

static const std::pair<const char*, std::vector<const char*>> SHAPES[] = {
    {"colorNotes", {"b", "x", "y", "c", "d", "a"}},
    {"bombNotes", {"b", "x", "y"}},
    {"obstacles", {"b", "x", "y", "d", "w", "h"}},
    {"basicBeatmapEvents", {"b", "et", "i", "f"}},
    {"sliders", {"b", "c", "x", "y", "d", "mu", "tb", "tx", "ty", "tc", "tmu", "m"}},
};

Value v3ToConstantTempo(Value data, const Value& bpm) {
    if (!isFormat(data, "version", "3.")) throw Refuse("V3 beatmap required");
    data = withoutInertIndices(std::move(data));
    std::string unknown = unknownFields(
        data, {"version", "colorNotes", "bombNotes", "obstacles", "basicBeatmapEvents", "bpmEvents", "sliders", "colorBoostBeatmapEvents", COLOR_BOXES,
               ROTATION_BOXES, "rotationEvents", "burstSliders", "waypoints", "lightTranslationEventBoxGroups", "vfxEventBoxGroups", "customData",
               "_customData", "_fxEventsCollection", "basicEventTypesWithKeywords", "useNormalEventsAsCompatibleEvents"});
    if (!unknown.empty()) throw Refuse("unsupported V3 fields: " + unknown);
    std::vector<std::string> refused;
    if (data.on("burstSliders")) refused.push_back("burstSliders (chains)");
    if (data.on("lightTranslationEventBoxGroups")) refused.push_back("lightTranslationEventBoxGroups");
    if (data.on("rotationEvents")) refused.push_back("rotationEvents (rotating maps)");
    if (data.on("vfxEventBoxGroups")) refused.push_back("vfxEventBoxGroups");
    if (data.on("waypoints")) refused.push_back("waypoints");
    if (!refused.empty()) throw Refuse("unsupported V3 features: " + join(refused, ", "));
    for (auto& [key, shape] : SHAPES) {
        std::string label = !strcmp(key, "sliders") ? "sliders (arcs)" : key;
        Value* entries = data.find(key);
        if (!entries) continue;
        if (!entries->array() || entries->items().size() > 200000) throw Refuse("invalid bounded V3 " + label);
        for (Value& entry : entries->items()) {
            bool ok = entry.object();
            if (ok)
                for (const Member& m : entry.members())
                    ok = ok && std::any_of(shape.begin(), shape.end(), [&](const char* s) { return m.key == s; });
            if (!ok) throw Refuse("unsupported V3 " + label + " fields");
            if (entry.members().size() < shape.size())  // The game reads a missing number as zero.
                for (const char* field : shape)
                    if (!entry.has(field)) entry.set(field, 0);
        }
    }
    checkArcs(data.get("sliders", EMPTY_LIST), 1000000);
    if (data.on("_customData")) throw Refuse("unsupported legacy custom data");
    const Value& custom = data.get("customData", EMPTY_OBJECT);
    if (!custom.object()) throw Refuse("unsupported V3 custom/mod data");
    for (const Member& m : custom.members())  // Editors leave empty lists behind; those change nothing.
        if (m.value.truthy() && !contains(std::vector<std::string>{"lighter", "time", "bookmarks", "bookmarksUseOfficialBpmEvents"}, m.key)) throw Refuse("unsupported V3 custom/mod data");
    if (const Value* b = custom.find("bookmarks")) checkBookmarks(*b, false);
    if (!custom.get("bookmarksUseOfficialBpmEvents", FALSE).boolean()) throw Refuse("invalid editor bookmark timing flag");
    const Value& fx = data.get("_fxEventsCollection", EMPTY_OBJECT);
    if (!fx.object() || !unknownFields(fx, {"_il", "_fl"}).empty() || fx.on("_il") || fx.on("_fl")) throw Refuse("unsupported FX events");
    if (!noKeywords(data)) throw Refuse("unsupported light keywords");
    if (!data.get("useNormalEventsAsCompatibleEvents", FALSE).boolean()) throw Refuse("invalid compatibility flag");
    Tempo tempo(bpm, data.get("bpmEvents", EMPTY_LIST));
    checkBoxes(data, 1000000);
    if (hasBoxes(data))
        for (double rate : tempo.bpms)
            if (std::fabs(rate - tempo.bpms[0]) > std::max(1e-8 * std::max(std::fabs(rate), std::fabs(tempo.bpms[0])), 1e-6))
                throw Refuse("event-box lighting with changing BPM is not yet supported; distribution timing must be preserved");

    Value out(Object{{"version", "3.3.0"}});
    if (const Value* flag = data.find("useNormalEventsAsCompatibleEvents")) out.set("useNormalEventsAsCompatibleEvents", *flag);
    Array boosts = checkedBoosts(data.get("colorBoostBeatmapEvents", EMPTY_LIST), 1000000);
    for (Value& e : boosts) e.set("b", tempo.baked(e.at("b").num()));
    if (!boosts.empty()) out.set("colorBoostBeatmapEvents", std::move(boosts));
    if (hasBoxes(data)) {
        double factor = tempo.base / tempo.bpms[0];
        for (const char* key : {COLOR_BOXES, ROTATION_BOXES}) {
            Value groups = data.get(key, EMPTY_LIST);
            for (Value& group : groups.items()) {
                group.set("b", group.get("b").num() * factor);
                if (Value* boxes = group.find("e"))
                    for (Value& box : boxes->items()) {
                        if (Value* w = box.find("w")) *w = w->num() * factor;
                        if (Value* events = box.find(key == COLOR_BOXES ? "e" : "l"))
                            for (Value& e : events->items()) e.set("b", e.get("b").num() * factor);
                    }
            }
            out.set(key, std::move(groups));
        }
    }
    for (auto& [key, shape] : SHAPES) {
        Value* source = data.find(key);
        Value entries = source ? std::move(*source) : EMPTY_LIST;
        for (Value& e : entries.items()) {
            double old = finite(e.at("b"), "beat position", 0, 1000000);
            if (!strcmp(key, "sliders")) e.set("tb", tempo.baked(e.at("tb").num()));
            if (!strcmp(key, "obstacles")) {
                double duration = finite(e.at("d"), "wall duration", 0, 1000000);
                e.set("d", tempo.baked(old + duration) - tempo.baked(old));
            }
            e.set("b", tempo.baked(old));
        }
        out.set(key, std::move(entries));
    }
    return out;
}

void checkConstantTempo(Value& data, double maxBeat, bool stage) {
    auto shaped = [&](const Value& e, const std::vector<const char*>& shape) {
        return e.members().size() == shape.size() && std::all_of(shape.begin(), shape.end(), [&](const char* s) { return e.has(s); });
    };
    const Array& notes = listOf(data, "colorNotes");
    if (notes.empty() || notes.size() > 100000) throw Refuse("proof needs a nonempty bounded colorNotes list");
    for (const Value& note : notes) {
        if (!shaped(note, SHAPES[0].second)) throw Refuse("invalid V3 color-note shape");
        finite(note.at("b"), "note beat", 0, maxBeat);
        finite(note.at("a"), "note angle", -180, 180);
        static const std::pair<const char*, int> LIMITS[] = {{"x", 3}, {"y", 2}, {"c", 1}, {"d", 8}};
        for (auto [key, high] : LIMITS)
            if (!isWhole(note.at(key), 0, high)) throw Refuse(std::string("invalid color-note ") + key);
    }
    checkArcs(data.get("sliders", EMPTY_LIST), maxBeat);
    checkedBoosts(data.get("colorBoostBeatmapEvents", EMPTY_LIST), maxBeat);
    checkBoxes(data, maxBeat);
    if (hasBoxes(data) && !stage) throw Refuse("event-box lighting requires explicit reviewed environment");
    for (const Value& e : listOf(data, "bombNotes")) {
        finite(e.at("b"), "bombNotes beat", 0, maxBeat);
        if (!isWhole(e.at("x"), 0, 3) || !isWhole(e.at("y"), 0, 2)) throw Refuse("invalid bomb coordinate");
    }
    for (const Value& e : listOf(data, "obstacles")) {
        finite(e.at("b"), "obstacles beat", 0, maxBeat);
        finite(e.at("d"), "wall duration", 0, maxBeat - e.at("b").num());
        static const struct { const char* key; int low, high; } LIMITS[] = {{"x", -4, 7}, {"y", 0, 2}, {"w", 1, 4}, {"h", 1, 5}};
        for (auto& [key, low, high] : LIMITS)
            if (!isWhole(e.at(key), low, high))
                throw Refuse(std::string("invalid wall geometry: unsupported ") + key + "=" + writeJson(e.at(key)) + "; supported range is " +
                             rangeText(low, high) + "; no geometry was changed");
        if (e.at("x").whole() + e.at("w").whole() > 8) throw Refuse("wall exceeds bounded vanilla extent");
    }
    for (const Value& e : listOf(data, "basicBeatmapEvents")) {
        finite(e.at("b"), "basicBeatmapEvents beat", 0, maxBeat);
        if (!isLightType(e.at("et")) || !e.at("i").integer())
            throw Refuse("invalid basic event: unsupported lighting event type/value " + writeJson(e.at("et")) + "/" + writeJson(e.at("i")) +
                         "; no lighting was discarded");
        finite(e.at("f"), "basic event float", -100000, 100000);
    }
    // The game reads these lists without checking that they exist.
    for (const char* key : {"bombNotes", "obstacles", "sliders", "burstSliders", "bpmEvents", "rotationEvents", "waypoints", "basicBeatmapEvents",
                            "colorBoostBeatmapEvents", COLOR_BOXES, ROTATION_BOXES, "lightTranslationEventBoxGroups"})
        if (!data.has(key)) data.set(key, Array{});
    data.set("basicEventTypesWithKeywords", Object{{"d", Array{}}});
    if (!data.has("useNormalEventsAsCompatibleEvents")) data.set("useNormalEventsAsCompatibleEvents", false);
}

// ---- Format 4 ----------------------------------------------------------------------------------

static const Value& at(const Value& i, const Array& items, const std::string& name) {
    return items[size_t(checkNumber(i, name + " index", 0, double(items.size()) - 1, true).whole())];
}

double checkAudioData(const Value& data) {
    onlyFields(data, {"version", "songChecksum", "songSampleCount", "songFrequency", "bpmData", "lufsData"}, "native V4 AudioData");
    if (!data.get("version", NOTHING).is("4.0.0")) throw Refuse("unsupported native AudioData version");
    const Value& checksum = data.get("songChecksum", EMPTY_TEXT);
    if (!checksum.text() || checksum.str().size() > 128 || std::any_of(checksum.str().begin(), checksum.str().end(), [](unsigned char c) { return c < 32; }))
        throw Refuse("invalid native AudioData checksum");
    int64_t rate = checkNumber(data.get("songFrequency", NOTHING), "sample rate", 1, 192000, true).whole();
    int64_t count = checkNumber(data.get("songSampleCount", NOTHING), "sample count", double(rate), double(rate * 600), true).whole();
    int64_t lastSample = 0;
    double lastBeat = 0;
    const Array& regions = boundedRows(data.get("bpmData", NOTHING), "BPM regions", 10000);
    if (regions.empty()) throw Refuse("native AudioData needs BPM regions");
    for (const Value& r : regions) {
        onlyFields(r, {"si", "ei", "sb", "eb"}, "native V4 BPM region");
        int64_t si = checkNumber(r.get("si"), "start sample", 0, double(count), true).whole(), ei = checkNumber(r.get("ei"), "end sample", 0, double(count), true).whole();
        double sb = checkNumber(r.get("sb"), "start beat").num(), eb = checkNumber(r.get("eb"), "end beat").num();
        if (si != lastSample || si >= ei || std::fabs(sb - lastBeat) > 1e-7 || eb <= sb)
            throw Refuse("native BPM regions must cover contiguous samples and beats from zero");
        checkNumber((eb - sb) * double(rate) * 60 / double(ei - si), "region BPM", 1, 1000000);
        lastSample = ei, lastBeat = eb;
    }
    if (lastSample != count) throw Refuse("native BPM regions must cover entire audio");
    int64_t end = 0;
    for (const Value& r : boundedRows(data.get("lufsData", EMPTY_LIST), "LUFS regions", 10000)) {
        checkRecord(r, {{"si", 0, double(count), true}, {"ei", 0, double(count), true}, {"l", -100, 100, false}}, "LUFS region");
        if (r.get("si").whole() < end || r.get("ei").whole() <= r.get("si").whole()) throw Refuse("invalid native LUFS region order");
        end = r.get("ei").whole();
    }
    return lastBeat;
}

bool durationMatches(const Value& data, int rate, int64_t samples) {
    int64_t source = data.at("songFrequency").whole();
    int64_t difference = std::llabs(samples * source - data.at("songSampleCount").whole() * rate);
    return difference <= (rate == source ? rate : rate + source);  // One sample, or two clock roundings.
}

Value resampleAudioData(const Value& data, int rate, int64_t samples, const std::string& checksum) {
    checkAudioData(data);
    if (!durationMatches(data, rate, samples)) throw Refuse("native AudioData and stored audio durations disagree");
    Value out = data;
    int64_t total = data.at("songSampleCount").whole();
    double source = data.at("songFrequency").num();
    for (const char* key : {"bpmData", "lufsData"})
        if (Value* regions = out.find(key))
            for (Value& r : regions->items())
                for (const char* field : {"si", "ei"}) {
                    int64_t value = r.get(field).whole();
                    r.set(field, value == total ? samples : int64_t(std::nearbyint(double(value * rate) / source)));
                }
    out.set("songFrequency", rate), out.set("songSampleCount", samples), out.set("songChecksum", checksum);
    checkAudioData(out);
    return out;
}

static void checkChartVersion(const Value& data, const char* message) {
    const Value& v = data.get("version", NOTHING);
    if (!v.is("4.0.0") && !v.is("4.0.1") && !v.is("4.1.0")) throw Refuse(message);
}

int64_t checkChartV4(const Value& data, double maxBeat, double njs) {
    onlyFields(data, {"version", "colorNotesData", "bombNotesData", "obstaclesData", "arcsData", "chainsData", "njsEventData", "colorNotes",
                      "bombNotes", "obstacles", "arcs", "chains", "njsEvents", "customData"}, "native V4 chart");
    checkChartVersion(data, "unsupported native chart version");
    if (data.on("customData")) throw Refuse("unsupported native V4 version/mod data");
    const std::pair<const char*, Rows> metadata[] = {
        {"colorNotesData", {{"x", 0, 3, true}, {"y", 0, 2, true}, {"c", 0, 1, true}, {"d", 0, 8, true}, {"a", -180, 180, true}}},
        {"bombNotesData", {{"x", 0, 3, true}, {"y", 0, 2, true}}},
        {"obstaclesData", {{"x", -4, 7, true}, {"y", 0, 2, true}, {"d", 0, maxBeat, false}, {"w", 1, 4, true}, {"h", 1, 5, true}}},
        {"arcsData", {{"m", -100, 100, false}, {"tm", -100, 100, false}, {"a", 0, 2, true}}},
        {"chainsData", {{"tx", 0, 3, true}, {"ty", 0, 2, true}, {"c", 1, 128, true}, {"s", 0.001, 100, false}}},
        {"njsEventData", {{"d", -100, 100, false}, {"p", 0, 1, true}, {"e", -1, 102, true}}},
    };
    size_t total = 0;
    for (auto& [name, fields] : metadata) {
        std::string key = name;
        for (const Value& row : boundedRows(data.get(key, EMPTY_LIST), key)) {
            if (key == "obstaclesData" && row.get("y").integer() && row.get("y").whole() > 2)
                throw Refuse(format("unsupported PS4 wall layer %lld; supported layers are 0..2. The native loader would move this wall to the floor; "
                                    "no geometry was changed", (long long)row.get("y").whole()));
            checkRecord(row, fields, key);
            if (key == "obstaclesData" && row.get("x").whole() + row.get("w").whole() > 8) throw Refuse("native wall exceeds vanilla extent");
            if (key == "njsEventData") checkNumber(njs + row.get("d").num(), "resulting NJS", 0.1, 100);
        }
        total += data.count(key);
    }
    int64_t slices = 0;
    const Array& notes = listOf(data, "colorNotesData");
    for (std::string key : {"colorNotes", "bombNotes", "obstacles", "arcs", "chains", "njsEvents"}) {
        bool arc = key == "arcs", chain = key == "chains", speed = key == "njsEvents";
        double last = -1;
        const Array& meta = listOf(data, speed ? "njsEventData" : (key + "Data").c_str());
        for (const Value& e : boundedRows(data.get(key, EMPTY_LIST), key)) {
            if (arc) onlyFields(e, {"hb", "tb", "hr", "tr", "hi", "ti", "ai"}, "native V4 arcs");
            else if (chain) onlyFields(e, {"hb", "tb", "hr", "tr", "i", "ci"}, "native V4 chains");
            else if (speed) onlyFields(e, {"b", "i"}, "native V4 njsEvents");
            else onlyFields(e, {"b", "i", "r"}, "native V4 " + key);
            double head = checkNumber(e.get(arc || chain ? "hb" : "b"), key + " beat", 0, maxBeat).num();
            if (speed && head <= last) throw Refuse("NJS event beats must increase strictly");
            last = head;
            if (arc || chain) {
                checkNumber(e.get("hr"), "rotation lane", -360, 360, true);
                checkNumber(e.get("tr"), "rotation lane", -360, 360, true);
                double tail = checkNumber(e.get("tb"), key + " tail beat", 0, maxBeat).num();
                if (tail < head || (arc && tail == head)) throw Refuse(key + " tail must follow head");
                at(e.get(arc ? "hi" : "i"), notes, key + " head");
                if (arc) at(e.get("ti"), notes, "arc tail"), at(e.get("ai"), meta, "arc");
                else slices += at(e.get("ci"), meta, "chain").get("c").whole() - 1;
            } else {
                if (!speed) checkNumber(e.get("r"), "rotation lane", -360, 360, true);
                const Value& row = at(e.get("i"), meta, key);
                if (key == "obstacles" && head + row.get("d").num() > maxBeat + 1e-6) throw Refuse("native wall exceeds audio");
            }
        }
        total += data.count(key);
    }
    int64_t count = int64_t(data.count("colorNotes")) + slices;
    if (total > 1000000 || count < 1 || count > 100000) throw Refuse("native V4 object budget or playable notes invalid");
    return count;
}

static const char* const BOX_TABLES[][2] = {{"lightColorEventBoxes", "lightColorEvents"},
                                            {"lightRotationEventBoxes", "lightRotationEvents"},
                                            {"lightTranslationEventBoxes", "lightTranslationEvents"},
                                            {"fxEventBoxes", "floatFxEvents"}};

bool checkLightsV4(const Value& data, double maxBeat) {
    const Range ease{"e", -1, 102, true}, on{"p", 0, 1, true};
    const Rows box{{"w", 0, maxBeat, false}, {"d", 0, 2, true}, {"s", -10000, 10000, false}, {"t", 0, 2, true}, {"b", 0, 1, true}, ease};
    Rows moving = box;
    moving.insert(moving.end(), {{"a", 0, 2, true}, {"f", 0, 1, true}});
    const std::pair<const char*, Rows> fields[] = {
        {"basicEventsData", {{"t", 0, 19, true}, {"i", -100000, 100000, true}, {"f", -100000, 100000, false}}},
        {"colorBoostEventsData", {{"b", 0, 1, true}}},
        {"indexFilters", filterFields()},
        {"lightColorEvents", {on, ease, {"c", -1, 2, true}, {"b", 0, 100, false}, {"f", 0, 10000, true}, {"sb", 0, 100, false}, {"sf", 0, 10000, true}}},
        {"lightRotationEvents", {on, ease, {"l", 0, 10000, true}, {"r", -100000, 100000, false}, {"d", 0, 2, true}}},
        {"lightTranslationEvents", {on, ease, {"t", -100000, 100000, false}}},
        {"floatFxEvents", {on, ease, {"v", -100000, 100000, false}}},
        {"waypointsData", {{"x", 0, 3, true}, {"y", 0, 2, true}, {"o", -1, 8, true}}},
        {"lightColorEventBoxes", box},
        {"lightRotationEventBoxes", moving},
        {"lightTranslationEventBoxes", moving},
        {"fxEventBoxes", box},
    };
    onlyFields(data, {"version", "basicEventsData", "colorBoostEventsData", "indexFilters", "lightColorEvents", "lightRotationEvents",
                      "lightTranslationEvents", "floatFxEvents", "waypointsData", "lightColorEventBoxes", "lightRotationEventBoxes",
                      "lightTranslationEventBoxes", "fxEventBoxes", "basicEvents", "colorBoostEvents", "waypoints", "eventBoxGroups",
                      "basicEventTypesWithKeywords", "useNormalEventsAsCompatibleEvents"}, "native V4 lightshow");
    if (!data.get("version", NOTHING).is("4.0.0") || !data.get("useNormalEventsAsCompatibleEvents", FALSE).boolean())
        throw Refuse("invalid native V4 lightshow version/compatibility");
    if (!noKeywords(data)) throw Refuse("native V4 light keywords need separate support");
    size_t total = 0;
    for (auto& [name, schema] : fields) {
        std::string key = name;
        for (const Value& row : boundedRows(data.get(key, EMPTY_LIST), key)) {
            checkRecord(row, schema, key);
            if (key == "basicEventsData" && !isLightType(row.get("t"))) throw Refuse("invalid native V4 basicEventsData.t");
        }
        total += data.count(key);
    }
    for (std::string key : {"basicEvents", "colorBoostEvents", "waypoints"}) {
        const Array& table = listOf(data, (key + "Data").c_str());
        for (const Value& e : boundedRows(data.get(key, EMPTY_LIST), key)) {
            if (key == "waypoints") {
                onlyFields(e, {"b", "i", "r"}, "native V4 waypoints");
                checkNumber(e.get("r"), "waypoint rotation", -360, 360, true);
            } else {
                onlyFields(e, {"b", "i"}, "native V4 " + key);
            }
            checkNumber(e.get("b"), "light beat", 0, maxBeat);
            at(e.get("i"), table, key);
        }
        total += data.count(key);
    }
    const Array& filters = listOf(data, "indexFilters");
    for (const Value& group : boundedRows(data.get("eventBoxGroups", EMPTY_LIST), "eventBoxGroups", 20000)) {
        onlyFields(group, {"b", "g", "t", "e"}, "native V4 event group");
        double start = checkNumber(group.get("b"), "group beat", 0, maxBeat).num();
        checkNumber(group.get("g"), "group ID", 0, 1023, true);
        auto& [boxKey, eventKey] = BOX_TABLES[checkNumber(group.get("t"), "group type", 1, 4, true).whole() - 1];
        const Array &boxes = listOf(data, boxKey), &events = listOf(data, eventKey);
        for (const Value& b : boundedRows(group.get("e", EMPTY_LIST), "group boxes", 1024)) {
            onlyFields(b, {"f", "e", "l"}, "native V4 event box index");
            at(b.get("f"), filters, "filter"), at(b.get("e"), boxes, "event box");
            ++total;
            for (const Value& e : boundedRows(b.get("l", EMPTY_LIST), "box events", 20000)) {
                onlyFields(e, {"b", "i"}, "native V4 box event");
                checkNumber(start + checkNumber(e.get("b"), "relative beat", 0, maxBeat).num(), "absolute light beat", 0, maxBeat);
                at(e.get("i"), events, eventKey);
                ++total;
            }
        }
        ++total;
    }
    if (total > 400000) throw Refuse("native V4 lighting budget exceeded");
    return data.on("eventBoxGroups");
}

Value tempoEventsV4(const Value& data) {
    checkAudioData(data);
    double rate = data.at("songFrequency").num();
    Array out;
    for (const Value& r : data.at("bpmData").items()) {
        const Value& sb = r.get("sb");
        out.push_back(Object{{"b", sb}, {"m", (r.get("eb").num() - sb.num()) * rate * 60 / (r.get("ei").num() - r.get("si").num())}});
    }
    return out;
}

Value v4ToV3(const Value& data, const Value& light, const Value& events) {
    static const char* const EMPTY[] = {"arcs", "arcsData", "chains", "chainsData", "njsEvents", "njsEventData", "rotationEvents"};
    onlyFields(data, {"version", "customData", "arcs", "arcsData", "chains", "chainsData", "njsEvents", "njsEventData", "rotationEvents", "colorNotes",
                      "bombNotes", "obstacles", "colorNotesData", "bombNotesData", "obstaclesData"}, "V4 chart");
    checkChartVersion(data, "unsupported V4 chart version");
    std::vector<std::string> refused;
    for (const char* key : EMPTY)
        if (data.on(key)) refused.push_back(key);
    if (data.on("customData")) refused.push_back("customData");
    if (!refused.empty()) throw Refuse("unsupported V4 features: " + join(refused, ", "));
    if (!light.get("version", NOTHING).is("4.0.0")) throw Refuse("V4 lightshow required");
    std::vector<std::string> active;
    for (const Member& m : light.members())
        if (m.key != "version" && m.key != "basicEventTypesWithKeywords" && m.key != "useNormalEventsAsCompatibleEvents" && m.value.truthy()) active.push_back(m.key);
    if (!active.empty() || !noKeywords(light)) throw Refuse("unsupported V4 lightshow features: " + (active.empty() ? "keywords" : join(active, ", ")));
    if (!light.get("useNormalEventsAsCompatibleEvents", FALSE).boolean()) throw Refuse("invalid V4 lightshow compatibility flag");
    Value out(Object{{"version", "3.3.0"}, {"bpmEvents", events}, {"sliders", Array{}}, {"basicBeatmapEvents", Array{}}});
    for (int kind = 0; kind < 3; ++kind) {
        std::string key = SHAPES[kind].first;
        const std::vector<const char*>& shape = SHAPES[kind].second;  // "b" comes first; the rest is stored in the shared rows.
        const Value &items = data.get(key, EMPTY_LIST), &rows = data.get(key + "Data", EMPTY_LIST);
        if (!items.array() || !rows.array() || items.items().size() > 200000 || rows.items().size() > 200000) throw Refuse("invalid bounded V4 " + key);
        for (const Value& row : rows.items()) {
            bool ok = row.object();
            if (ok)
                for (const Member& m : row.members()) ok = ok && std::any_of(shape.begin() + 1, shape.end(), [&](const char* s) { return m.key == s; });
            if (!ok) throw Refuse("unsupported V4 " + key + " metadata fields");
        }
        Array converted;
        for (const Value& item : items.items()) {
            onlyFields(item, {"b", "r", "i"}, "V4 " + key + " event");
            const Value& i = item.get("i");
            if (!isWhole(i, 0, int64_t(rows.items().size()) - 1)) throw Refuse("invalid V4 " + key + " metadata index");
            if (!item.get("r").number() || item.get("r").num() != 0) throw Refuse("unsupported V4 object rotation");
            if (!item.get("b").finite() || item.get("b").num() < 0 || item.get("b").num() > 1000000) throw Refuse("invalid V4 beat");
            const Value& row = rows.items()[size_t(i.whole())];
            Object made{{"b", item.get("b")}};
            for (auto field = shape.begin() + 1; field != shape.end(); ++field) made.push_back({*field, row.get(*field)});
            converted.push_back(std::move(made));
        }
        out.set(key, std::move(converted));
    }
    return out;
}

// ---- Format 3 with its own tempo ---------------------------------------------------------------

Value audioDataOf(const Tempo& tempo, int64_t samples) {
    double duration = double(samples) / 44100;
    Array regions;
    for (size_t i = 0; i < tempo.beats.size() && tempo.seconds[i] < duration; ++i) {
        double sec = tempo.seconds[i], end = std::min(duration, i + 1 < tempo.seconds.size() ? tempo.seconds[i + 1] : duration);
        regions.push_back(Object{{"si", int64_t(std::nearbyint(sec * 44100))}, {"ei", int64_t(std::nearbyint(end * 44100))},
                                 {"sb", tempo.beats[i]}, {"eb", tempo.beats[i] + (end - sec) * tempo.bpms[i] / 60}});
    }
    Value out(Object{{"version", "4.0.0"}, {"songSampleCount", samples}, {"songFrequency", 44100}, {"bpmData", std::move(regions)}});
    checkAudioData(out);
    return out;
}

static int64_t append(Value& target, const char* key, Value row) {
    Value* table = target.find(key);
    if (!table) table = &target.set(key, Array{});
    table->items().push_back(std::move(row));
    return int64_t(table->items().size()) - 1;
}
static Value picked(const Value& from, std::initializer_list<const char*> fields) {
    Object out;
    for (const char* f : fields) out.push_back({f, from.get(f)});
    return out;
}

NativeChart v3ToV4(const Value& data, const Value& audioData, double njs) {
    onlyFields(data, {"version", "colorNotes", "bombNotes", "obstacles", "sliders", "burstSliders", "bpmEvents", "basicBeatmapEvents",
                      "colorBoostBeatmapEvents", COLOR_BOXES, ROTATION_BOXES, "lightTranslationEventBoxGroups", "vfxEventBoxGroups",
                      "_fxEventsCollection", "basicEventTypesWithKeywords", "useNormalEventsAsCompatibleEvents", "customData", "_customData",
                      "rotationEvents", "waypoints"}, "native V4 V3 source");
    if (!isFormat(data, "version", "3.") || data.on("_customData") || data.on("rotationEvents") || data.on("waypoints"))
        throw Refuse("native conversion requires unrotated vanilla V3 source");
    const Value& custom = data.get("customData", EMPTY_OBJECT);
    if (custom.on("customEvents")) throw Refuse("Mod-dependent customEvents (such as AnimateTrack) are unsupported; no effects were stripped");
    onlyFields(custom, {"lighter", "time", "bookmarks", "bookmarksUseOfficialBpmEvents"}, "native V4 editor metadata");
    if (!noKeywords(data)) throw Refuse("native conversion does not yet support light keywords");
    NativeChart made{Value(Object{{"version", "4.1.0"}}), Value(Object{{"version", "4.0.0"}})};
    Value &out = made.chart, &light = made.light;
    light.set("useNormalEventsAsCompatibleEvents", data.get("useNormalEventsAsCompatibleEvents", FALSE));

    for (const Value& e : boundedRows(data.get("colorNotes", EMPTY_LIST), "colorNotes")) {
        onlyFields(e, {"b", "x", "y", "c", "d", "a"}, "native V4 colorNotes");
        int64_t i = append(out, "colorNotesData", picked(e, {"x", "y", "c", "d", "a"}));
        append(out, "colorNotes", Object{{"b", e.get("b")}, {"i", i}});
    }
    for (const Value& e : boundedRows(data.get("bombNotes", EMPTY_LIST), "bombNotes")) {
        onlyFields(e, {"b", "x", "y"}, "native V4 bombNotes");
        int64_t i = append(out, "bombNotesData", picked(e, {"x", "y"}));
        append(out, "bombNotes", Object{{"b", e.get("b")}, {"i", i}});
    }
    for (const Value& e : boundedRows(data.get("obstacles", EMPTY_LIST), "obstacles")) {
        onlyFields(e, {"b", "x", "y", "d", "w", "h"}, "native V4 obstacles");
        int64_t i = append(out, "obstaclesData", picked(e, {"x", "y", "d", "w", "h"}));
        append(out, "obstacles", Object{{"b", e.get("b")}, {"i", i}});
    }
    for (const Value& e : boundedRows(data.get("sliders", EMPTY_LIST), "V3 arcs")) {
        onlyFields(e, {"b", "c", "x", "y", "d", "mu", "tb", "tx", "ty", "tc", "tmu", "m"}, "native V4 V3 arc");
        int64_t head = append(out, "colorNotesData", picked(e, {"x", "y", "c", "d"}));
        int64_t tail = append(out, "colorNotesData", Object{{"x", e.get("tx")}, {"y", e.get("ty")}, {"c", e.get("c")}, {"d", e.get("tc")}});
        int64_t arc = append(out, "arcsData", Object{{"m", e.get("mu")}, {"tm", e.get("tmu")}, {"a", e.get("m")}});
        append(out, "arcs", Object{{"hb", e.get("b")}, {"tb", e.get("tb")}, {"hi", head}, {"ti", tail}, {"ai", arc}});
    }
    for (const Value& e : boundedRows(data.get("burstSliders", EMPTY_LIST), "V3 chains")) {
        onlyFields(e, {"b", "c", "x", "y", "d", "tb", "tx", "ty", "sc", "s"}, "native V4 V3 chain");
        int64_t head = append(out, "colorNotesData", picked(e, {"x", "y", "c", "d"}));
        int64_t chain = append(out, "chainsData", Object{{"tx", e.get("tx")}, {"ty", e.get("ty")}, {"c", e.get("sc")}, {"s", e.get("s")}});
        append(out, "chains", Object{{"hb", e.get("b")}, {"tb", e.get("tb")}, {"i", head}, {"ci", chain}});
    }
    for (const Value& e : boundedRows(data.get("basicBeatmapEvents", EMPTY_LIST), "basicBeatmapEvents")) {
        onlyFields(e, {"b", "et", "i", "f"}, "native V4 basicBeatmapEvents");
        int64_t i = append(light, "basicEventsData", Object{{"t", e.get("et")}, {"i", e.get("i")}, {"f", e.get("f")}});
        append(light, "basicEvents", Object{{"b", e.get("b")}, {"i", i}});
    }
    for (const Value& e : boundedRows(data.get("colorBoostBeatmapEvents", EMPTY_LIST), "colorBoostBeatmapEvents")) {
        onlyFields(e, {"b", "o"}, "native V4 colorBoostBeatmapEvents");
        if (!e.get("o", FALSE).boolean()) throw Refuse("invalid V3 boost boolean");
        int64_t i = append(light, "colorBoostEventsData", Object{{"b", int(e.get("o", FALSE).flag())}});
        append(light, "colorBoostEvents", Object{{"b", e.get("b")}, {"i", i}});
    }
    const Value& fx = data.get("_fxEventsCollection", EMPTY_OBJECT);
    onlyFields(fx, {"_fl", "_il"}, "native V4 V3 FX collection");
    if (fx.on("_il")) throw Refuse("integer FX has no reviewed V4 target; refusing loss");
    static const char* const GROUPS[] = {COLOR_BOXES, ROTATION_BOXES, "lightTranslationEventBoxGroups", "vfxEventBoxGroups"};
    for (int kind = 1; kind <= 4; ++kind) {
        auto& [boxKey, eventKey] = BOX_TABLES[kind - 1];
        for (const Value& group : boundedRows(data.get(GROUPS[kind - 1], EMPTY_LIST), GROUPS[kind - 1], 20000)) {
            if (kind == 4) onlyFields(group, {"b", "g", "e", "t"}, "native V4 V3 group");
            else onlyFields(group, {"b", "g", "e"}, "native V4 V3 group");
            if (kind == 4 && !group.get("t").is(1)) throw Refuse("nonfloat V3 FX requires native V3 preservation");
            Array boxes;
            for (const Value& box : boundedRows(group.get("e", EMPTY_LIST), "V3 boxes", 1024)) {
                if (kind == 1) onlyFields(box, {"f", "w", "d", "t", "b", "i", "r", "e"}, "native V4 V3 box");
                else if (kind == 4) onlyFields(box, {"f", "w", "d", "s", "t", "b", "i", "l"}, "native V4 V3 box");
                else onlyFields(box, {"f", "w", "d", "s", "t", "b", "i", "a", "r", "l"}, "native V4 V3 box");
                int64_t filter = append(light, "indexFilters", box.get("f", EMPTY_OBJECT));
                Value row = picked(box, {"w", "d", "t", "b"});
                row.set("s", box.get(kind == 1 ? "r" : "s"));
                row.set("e", box.get("i"));
                if (kind == 2 || kind == 3) row.set("a", box.get("a")), row.set("f", box.get("r"));
                int64_t boxId = append(light, boxKey, std::move(row));
                Array events;
                for (const Value& entry : boundedRows(box.get(kind == 1 ? "e" : "l", EMPTY_LIST), "V3 box events", 20000)) {
                    const Value& e = kind == 4 ? at(entry, fx.get("_fl", EMPTY_LIST).items(), "V3 float FX") : entry;
                    Value record(Object{});
                    if (kind == 1) {
                        onlyFields(e, {"b", "i", "c", "s", "f", "sb", "sf"}, "native V4 V3 base event");
                        const Value& transition = e.get("i");
                        if (!isWhole(transition, 0, 2)) throw Refuse("invalid V3 color transition");
                        record = picked(e, {"c", "f", "sb", "sf"});
                        record.set("p", transition.whole() == 2 ? 1 : 0), record.set("e", transition.whole() == 0 ? -1 : 0), record.set("b", e.get("s"));
                    } else {
                        if (kind == 2) onlyFields(e, {"b", "p", "e", "l", "r", "o"}, "native V4 V3 base event");
                        else if (kind == 3) onlyFields(e, {"b", "p", "e", "t"}, "native V4 V3 base event");
                        else onlyFields(e, {"b", "p", "i", "v"}, "native V4 V3 base event");
                        for (const Member& m : e.members())
                            if (m.key != "b") record.set(kind == 2 && m.key == "o" ? "d" : kind == 4 && m.key == "i" ? "e" : m.key, m.value);
                    }
                    int64_t i = append(light, eventKey, std::move(record));
                    events.push_back(Object{{"b", e.get("b")}, {"i", i}});
                }
                boxes.push_back(Object{{"f", filter}, {"e", boxId}, {"l", std::move(events)}});
            }
            append(light, "eventBoxGroups", Object{{"b", group.get("b")}, {"g", group.get("g")}, {"t", kind}, {"e", std::move(boxes)}});
        }
    }
    double maxBeat = checkAudioData(audioData);
    checkChartV4(out, maxBeat, njs);
    checkLightsV4(light, maxBeat);
    return made;
}

static Value without(const Value& from, std::initializer_list<const char*> keys) {
    Object out;
    for (const Member& m : from.members())
        if (std::none_of(keys.begin(), keys.end(), [&](const char* k) { return m.key == k; })) out.push_back(m);
    return out;
}

Preserved checkPreservedV3(const Value& data, const Value& audioData, double njs) {
    double maxBeat = checkAudioData(audioData);
    for (const Value& e : boundedRows(data.get("rotationEvents", EMPTY_LIST), "rotation events", 20000)) {
        onlyFields(e, {"b", "e", "r"}, "native V4 rotation event");
        checkNumber(e.get("b"), "rotation beat", 0, maxBeat);
        checkNumber(e.get("e"), "rotation execution time", 0, 1, true);
        checkNumber(e.get("r"), "rotation angle", -360, 360);
    }
    const Value& effects = data.get("_fxEventsCollection", EMPTY_OBJECT);
    onlyFields(effects, {"_il", "_fl"}, "native V4 V3 FX collection");
    size_t total = 0;
    for (std::string table : {"_il", "_fl"}) {
        Rows schema{{"b", 0, maxBeat, false}, {"p", 0, 1, true}, {"v", -100000, 100000, table == "_il"}};
        if (table == "_fl") schema.push_back({"i", -1, 102, true});
        for (const Value& e : boundedRows(effects.get(table, EMPTY_LIST), table)) checkRecord(e, schema, table);
        total += effects.count(table);
    }
    for (const Value& group : boundedRows(data.get("vfxEventBoxGroups", EMPTY_LIST), "V3 FX groups", 20000)) {
        onlyFields(group, {"b", "g", "e", "t"}, "native V4 V3 FX group");
        checkRecord(without(group, {"e"}), {{"b", 0, maxBeat, false}, {"g", 0, 1023, true}, {"t", 0, 2, true}}, "V3 FX group");
        int64_t kind = group.get("t").whole();
        const Array& table = listOf(effects, kind == 1 ? "_fl" : "_il");
        for (const Value& box : boundedRows(group.get("e", EMPTY_LIST), "V3 FX boxes", 1024)) {
            onlyFields(box, {"f", "w", "d", "s", "t", "b", "i", "l"}, "native V4 V3 FX box");
            checkRecord(without(box, {"f", "l"}), {{"w", 0, maxBeat, false}, {"d", 0, 2, true}, {"s", -10000, 10000, false}, {"t", 0, 2, true},
                                                   {"b", 0, 1, true}, {"i", -1, 102, true}}, "V3 FX box");
            checkRecord(box.get("f", EMPTY_OBJECT), filterFields(), "V3 FX filter");
            for (const Value& ref : boundedRows(box.get("l", EMPTY_LIST), "V3 FX references", 20000)) {
                const Value& e = at(ref, table, "V3 FX");
                checkNumber(group.get("b").num() + e.get("b").num(), "absolute FX beat", 0, maxBeat);
                if (kind == 2) checkNumber(e.get("v"), "boolean FX value", 0, 1, true);
                ++total;
            }
            ++total;
        }
        ++total;
    }
    if (total > 400000) throw Refuse("native V3 FX budget exceeded");
    NativeChart checked = v3ToV4(without(data, {"vfxEventBoxGroups", "_fxEventsCollection", "rotationEvents"}), audioData, njs);
    return {checkChartV4(checked.chart, maxBeat, njs), checked.light.on("eventBoxGroups") || data.on("vfxEventBoxGroups")};
}

Value preservedLights(const Value& data) {
    Value out(Object{{"version", data.at("version")}});
    for (const char* key : {"basicBeatmapEvents", "colorBoostBeatmapEvents", COLOR_BOXES, ROTATION_BOXES, "lightTranslationEventBoxGroups",
                            "vfxEventBoxGroups", "_fxEventsCollection", "basicEventTypesWithKeywords", "useNormalEventsAsCompatibleEvents"})
        if (const Value* v = data.find(key)) out.set(key, *v);
    return out;
}

int64_t noteCount(const Value& data) {
    int64_t count = int64_t(data.count("colorNotes"));
    if (isFormat(data, "version", "4.")) {
        for (const Value& e : listOf(data, "chains")) count += data.at("chainsData").items().at(size_t(e.get("ci").whole())).get("c").whole() - 1;
    } else {
        for (const Value& e : listOf(data, "burstSliders")) count += std::max<int64_t>(e.get("sc").whole(), 1) - 1;
    }
    return count;
}

}  // namespace orb
