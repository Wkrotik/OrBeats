#include "importer.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace orb {

MapSource::MapSource(const Files& all) : files(&all) {
    const Bytes* found = nullptr;
    for (auto& [name, data] : all)
        if (lower(name) == "info.dat") {
            if (found) throw Refuse("one Info.dat required");
            found = &data;
        }
    if (!found) throw Refuse("one Info.dat required");
    info = parseJson(*found);
    if (!info.object()) throw Refuse("Info.dat must contain an object");
}
const Bytes& MapSource::file(const Value& name) const {
    if (!name.text() || name.str().empty()) throw Refuse("invalid relative song filename");
    const Bytes* found = findFile(*files, name.str());
    if (!found) throw Refuse("song file is missing: " + name.str());
    return *found;
}
std::shared_ptr<const Value> MapSource::chart(const Value& name) {
    if (name.text())
        if (auto known = charts.find(name.str()); known != charts.end()) return known->second;
    auto parsed = std::make_shared<Value>(parseJson(file(name)));
    if (!parsed->object()) throw Refuse("the chart file cannot be read");
    return charts[name.str()] = parsed;
}
Value MapSource::take(const Value& name, std::shared_ptr<const Value> known) {
    if (!known) known = chart(name);
    charts.erase(name.str());
    if (known.use_count() == 1) return std::move(const_cast<Value&>(*known));  // Made by chart(), which does not make constants.
    return *known;
}
std::vector<std::string> MapSource::chartNames() const {
    std::vector<std::string> out;
    if (!isV4()) {
        for (const Value& g : info.get("_difficultyBeatmapSets", EMPTY_LIST).items())
            for (const Value& d : g.get("_difficultyBeatmaps", EMPTY_LIST).items()) out.push_back(d.at("_beatmapFilename").str());
        return out;
    }
    std::string version = versionOf(info, "version");
    if (version != "4.0.0" && version != "4.0.1") throw Refuse("Unsupported Info format: " + (version.empty() ? "missing version" : version));
    out.push_back(info.at("audio").at("audioDataFilename").str());
    for (const Value& d : info.at("difficultyBeatmaps").items())
        out.push_back(d.at("beatmapDataFilename").str()), out.push_back(d.at("lightshowDataFilename").str());
    return out;
}
std::string Level::name() const {
    std::string label = difficulty == 4 ? "Expert+" : DIFFS[difficulty];
    return mode ? std::string(MODES[mode]) + " " + label : label;
}
std::string joinCharts(const std::vector<std::string>& names) {
    std::vector<std::pair<std::string, std::vector<std::string>>> modes;
    std::vector<std::string> out;
    for (const std::string& name : names) {
        size_t space = name.rfind(' ');
        if (space == name.npos) {
            out.push_back(name);
            continue;
        }
        std::string mode = name.substr(0, space);
        auto entry = std::find_if(modes.begin(), modes.end(), [&](auto& m) { return m.first == mode; });
        if (entry == modes.end()) entry = modes.insert(modes.end(), {mode, {}});
        entry->second.push_back(name.substr(space + 1));
    }
    for (auto& [mode, labels] : modes) out.push_back(labels.size() == 5 ? "all " + mode : mode + " (" + join(labels, ", ") + ")");
    return join(out, ", ");
}

// ---- Info format 4 -----------------------------------------------------------------------------

static MapSource normalizeV4(MapSource in) {
    const Value info = std::move(in.info);
    in.info = info;
    in.chartNames();  // Checks the version and the required file names.
    onlyFields(info, {"version", "song", "audio", "songPreviewFilename", "coverImageFilename", "environmentNames", "colorSchemes", "difficultyBeatmaps",
                      "customData"}, "V4 Info");
    checkMetadata(info.get("customData", EMPTY_OBJECT), Place::Info);
    const Value &song = info.at("song"), &audio = info.at("audio");
    onlyFields(song, {"title", "subTitle", "author"}, "V4 song metadata");
    onlyFields(audio, {"songFilename", "songDuration", "audioDataFilename", "bpm", "lufs", "previewStartTime", "previewDuration"}, "V4 audio metadata");
    double lufs = finite(audio.get("lufs", Value(-14)), "V4 LUFS", -100, 100), bpm = finite(audio.at("bpm"), "V4 base BPM", 1, 1000);
    Value audioData = *in.chart(audio.at("audioDataFilename"));
    double maxBeat = checkAudioData(audioData);
    Value events = tempoEventsV4(audioData);
    const Array& diffs = info.at("difficultyBeatmaps").items();
    if (diffs.empty() || diffs.size() > 25) throw Refuse("one to twenty-five supported characteristic/difficulty entries required");

    // Anything beyond plain notes and walls keeps format 4, which the game loads itself.
    bool native = audioData.on("lufsData");
    for (const Value& d : diffs) {
        const Value& mode = d.get("characteristic", NOTHING);
        native = native || mode.is("90Degree") || mode.is("360Degree");
        auto chart = in.chart(d.at("beatmapDataFilename")), light = in.chart(d.at("lightshowDataFilename"));
        for (const char* key : {"arcs", "chains", "njsEvents"}) native = native || chart->on(key);
        for (const char* key : {"colorNotes", "bombNotes", "obstacles"})
            for (const Value& e : chart->get(key, EMPTY_LIST).items()) native = native || e.get("r").truthy();
        for (const Member& m : light->members())
            native = native || (m.key != "version" && m.key != "basicEventTypesWithKeywords" && m.key != "useNormalEventsAsCompatibleEvents" && m.value.truthy());
    }

    MapSource out = in;
    out.charts.clear();
    std::vector<std::string> authors;
    std::vector<std::pair<std::string, Array>> groups;
    std::set<std::string> seen;
    const Value& schemes = info.get("colorSchemes", EMPTY_LIST);
    if (!schemes.array() || schemes.items().size() > 64) throw Refuse("invalid InfoV4 color scheme array");
    const Array& stages = info.get("environmentNames", EMPTY_LIST).items();
    for (const Value& d : diffs) {
        onlyFields(d, {"characteristic", "difficulty", "beatmapAuthors", "environmentNameIdx", "beatmapColorSchemeIdx", "noteJumpMovementSpeed",
                       "noteJumpStartBeatOffset", "beatmapDataFilename", "lightshowDataFilename", "customData"}, "V4 difficulty");
        std::string route = mapKey(d.at("characteristic"), d.at("difficulty"));
        if (!seen.insert(route).second) throw Refuse("unique vanilla V4 characteristic/difficulty entries required");
        Value custom = difficultyCustomV4(d.get("customData", EMPTY_OBJECT));
        const Value& people = d.get("beatmapAuthors", EMPTY_OBJECT);
        onlyFields(people, {"mappers", "lighters"}, "V4 authors");
        for (const Value& mapper : people.get("mappers", EMPTY_LIST).items())
            if (!contains(authors, mapper.str())) authors.push_back(mapper.str());
        auto chart = in.chart(d.at("beatmapDataFilename")), light = in.chart(d.at("lightshowDataFilename"));
        std::string file = route + ".dat", lightFile = route + ".lightshow.dat";
        try {
            if (!native) {
                chart = std::make_shared<Value>(v4ToV3(*chart, *light, events));
            } else if (playable(*chart)) {
                checkChartV4(*chart, maxBeat, d.at("noteJumpMovementSpeed").num());
                checkLightsV4(*light, maxBeat);
            }
        } catch (const Malformed&) {
            throw;
        } catch (const Refuse& e) {
            throw Refuse(d.at("difficulty").str() + " (" + d.at("beatmapDataFilename").str() + "): " + e.what());
        }
        out.charts[file] = chart;
        Value entry(Object{{"_difficulty", d.at("difficulty")}, {"_beatmapFilename", file}, {"_noteJumpMovementSpeed", d.at("noteJumpMovementSpeed")},
                           {"_noteJumpStartBeatOffset", d.at("noteJumpStartBeatOffset")}});
        if (custom.truthy()) entry.set("_customData", custom);
        if (native) out.charts[lightFile] = light, entry.set("_orbeatsLightshow", lightFile);
        if (!stages.empty()) {
            const Value& i = d.get("environmentNameIdx");
            if (!i.integer() || i.whole() < 0 || i.whole() >= int64_t(stages.size())) throw Refuse("invalid V4 environment index");
            entry.set("_environmentNameIdx", i);
        }
        if (!schemes.items().empty()) {
            const Value& i = d.get("beatmapColorSchemeIdx");
            if (!i.integer() || i.whole() < -1 || i.whole() >= int64_t(schemes.items().size())) throw Refuse("invalid InfoV4 palette index");
            entry.set("_beatmapColorSchemeIdx", i);
        }
        const std::string& mode = d.at("characteristic").str();
        auto group = std::find_if(groups.begin(), groups.end(), [&](auto& g) { return g.first == mode; });
        if (group == groups.end()) group = groups.insert(groups.end(), {mode, {}});
        group->second.push_back(std::move(entry));
    }
    Array sets, palettes;
    for (auto& [mode, entries] : groups) sets.push_back(Object{{"_beatmapCharacteristicName", mode}, {"_difficultyBeatmaps", std::move(entries)}});
    for (const Value& scheme : schemes.items()) {
        const Value no(false), &notes = scheme.get("overrideNotes", no), &lights = scheme.get("overrideLights", no);
        if (!notes.boolean() || !lights.boolean()) throw Refuse("invalid InfoV4 color override flags");
        Value chosen(Object{});
        for (const Member& m : scheme.members()) {
            if (m.key == "colorSchemeName" || m.key == "overrideNotes" || m.key == "overrideLights") continue;
            if (std::none_of(std::begin(COLORS), std::end(COLORS), [&](const char* c) { return m.key == c; })) throw Refuse("unsupported V4 color scheme fields");
            Value rgba = schemeColor(m.value);
            bool forNotes = m.key == "saberAColor" || m.key == "saberBColor" || m.key == "obstaclesColor";
            if ((forNotes ? notes : lights).flag()) chosen.set(m.key, std::move(rgba));
        }
        palettes.push_back(Object{{"useOverride", chosen.truthy()}, {"colorScheme", std::move(chosen)}});
    }
    out.info = Object{{"_version", "2.1.0"}, {"_songName", song.at("title")}, {"_songSubName", song.get("subTitle", Value(""))},
                      {"_songAuthorName", song.at("author")}, {"_levelAuthorName", join(authors, ", ")}, {"_beatsPerMinute", bpm},
                      {"_songTimeOffset", 0}, {"_orbeatsLufs", lufs}, {"_songFilename", audio.at("songFilename")},
                      {"_difficultyBeatmapSets", std::move(sets)}};
    if (!palettes.empty()) out.info.set("_colorSchemes", std::move(palettes));
    if (!stages.empty()) out.info.set("_environmentNames", stages), out.info.set("_environmentName", stages[0]);
    if (native) out.audioData = std::move(audioData);
    return out;
}

// ---- Info format 2 -----------------------------------------------------------------------------

static double noteSpeed(int difficulty, const Value& value) {  // The game's defaults for zero and below.
    if (!value.finite()) throw Refuse("invalid NJS");
    if (value.num() <= 0) return difficulty == 3 ? 12 : difficulty == 4 ? 16 : 10;
    return finite(value, "NJS", 0.1, 100);
}

// Some editors store their own notes with the older spelling.
static Value withModernEditorData(Value chart) {
    Value* custom = chart.find("customData");
    if (!custom || !custom->object()) return chart;
    Value legacy(Object{});
    for (const char* key : {"_time", "_bookmarks"})
        if (const Value* v = custom->find(key)) legacy.set(key, *v);
    checkEditorMetadata(legacy);
    for (const Member& m : legacy.members()) {
        std::string modern = m.key.substr(1);
        if (custom->has(modern)) throw Refuse("ambiguous editor metadata: " + m.key + "/" + modern);
        Value value = m.value;
        if (m.key == "_bookmarks")
            for (Value& marker : value.items()) {
                Object renamed;
                for (const Member& f : marker.members()) renamed.push_back({f.key == "_time" ? "b" : f.key == "_name" ? "n" : "c", f.value});
                marker = std::move(renamed);
            }
        custom->erase(m.key);
        custom->set(modern, std::move(value));
    }
    return chart;
}

static Song importV2(MapSource source, const SongAudio& audio) {
    const Value& info = source.info;
    if (source.isV4()) throw Refuse("InfoV2 required");
    checkMetadata(info.get("_customData", EMPTY_OBJECT), Place::Info);
    finite(info.get("_songTimeOffset"), "song offset", -10, 10);
    const Value& bpm = info.at("_beatsPerMinute");
    Song song;
    Value nativeAudio = source.audioData;

    struct Entry {
        int mode;
        const Value* data;
        std::shared_ptr<const Value> chart;
    };
    std::vector<Entry> entries;
    // One chart that needs the original tempo moves the whole song to native charts, which share one timeline.
    bool forceNative = false, preserve = false;
    for (const Value& group : info.get("_difficultyBeatmapSets", EMPTY_LIST).items()) {
        const Value& modeName = group.get("_beatmapCharacteristicName", NOTHING);
        mapKey(modeName, "Easy");
        int mode = modeIndex(modeName.str());
        for (const Value& d : group.get("_difficultyBeatmaps", EMPTY_LIST).items()) {
            auto chart = source.chart(d.at("_beatmapFilename"));
            entries.push_back({mode, &d, chart});
            if (d.has("_orbeatsMods")) continue;  // The game reads these as they are.
            if (startsWith(versionOf(*chart, "_version"), "2.") && (mode == 3 || mode == 4))
                for (const Value& e : chart->get("_events", EMPTY_LIST).items())
                    if (e.get("_type", NOTHING).is(14) || e.get("_type", NOTHING).is(15)) forceNative = preserve = true;
            if (startsWith(versionOf(*chart, "version"), "3.")) {
                Tempo tempo(bpm, chart->get("bpmEvents", EMPTY_LIST));
                bool fx = chart->on("vfxEventBoxGroups"), rotates = chart->on("rotationEvents");
                preserve = preserve || rotates || fx || chart->on("_fxEventsCollection");
                forceNative = forceNative || rotates || fx || chart->on("burstSliders") || chart->on("lightTranslationEventBoxGroups") ||
                              (hasBoxes(*chart) && tempo.changes());
            }
        }
    }

    std::set<std::string> seen;
    std::vector<std::string> skipped, stagesUsed;
    std::vector<bool> plain;  // Per level: a constant-tempo format 3 chart that still needs its final check.
    std::vector<const Value*> kept;
    for (Entry& entry : entries) {
        const Value& d = *entry.data;
        checkMetadata(d.get("_customData", EMPTY_OBJECT), Place::DifficultyV2);
        std::string name = mapKey(MODES[entry.mode], d.at("_difficulty"));
        if (!seen.insert(name).second) throw Refuse("unknown/duplicate difficulty");
        Level level{entry.mode, diffIndex(d.at("_difficulty").str()), {}, {}};
        level.njs = noteSpeed(level.difficulty, d.get("_noteJumpMovementSpeed"));
        level.offset = finite(d.get("_noteJumpStartBeatOffset"), "jump offset", -10, 10);
        bool native = false, preserved = false;
        auto shown = [&](const Value& chart) { return entry.mode == int(LIGHTSHOW) || playable(chart); };  // That one is only watched.
        if (const Value* mods = d.find("_orbeatsMods")) {
            level.mods = mods->str(), level.chart = source.take(d.at("_beatmapFilename"), std::move(entry.chart)), level.light = source.take(d.at("_orbeatsLightshow"));
            preserved = level.chart.on("_notes") || playable(level.chart);
        } else try {
            Value raw = source.take(d.at("_beatmapFilename"), std::move(entry.chart));
            if (startsWith(versionOf(raw, "version"), "3.")) raw = withModernEditorData(std::move(raw));
            if (startsWith(versionOf(raw, "_version"), "2.")) {
                int placeholders = 0;
                raw = v2ToV3(raw, entry.mode == 3 || entry.mode == 4, bpm, &placeholders);
                if (placeholders) song.notices.push_back(format("Ignored %d empty wall entries in %s; every playable wall is kept.", placeholders, level.name().c_str()));
            }
            raw = withoutInertIndices(std::move(raw));
            native = startsWith(versionOf(raw, "version"), "4.");
            if ((forceNative || native) && !shown(raw)) {
                skipped.push_back(level.name());
                continue;
            }
            if (native) {
                if (nativeAudio.null()) throw Refuse("native V4 requires reviewed AudioData");
                level.light = *source.chart(d.at("_orbeatsLightshow"));
                checkChartV4(raw, checkAudioData(nativeAudio), level.njs);
            } else if (forceNative && startsWith(versionOf(raw, "version"), "3.")) {
                native = true;
                Value derived = audioDataOf(Tempo(bpm, raw.get("bpmEvents", EMPTY_LIST)), audio.samples);
                if (!nativeAudio.null() && nativeAudio != derived)
                    throw Refuse("per-difficulty BPM regions differ; native audio routing requires one shared timeline");
                nativeAudio = derived;
                if (preserve) {
                    preserved = true;
                    checkPreservedV3(raw, nativeAudio, level.njs);
                    raw.set("basicEventTypesWithKeywords", Object{{"d", Array{}}});
                    level.light = preservedLights(raw);
                } else {
                    NativeChart made = v3ToV4(raw, nativeAudio, level.njs);
                    raw = std::move(made.chart), level.light = std::move(made.light);
                }
            } else {
                raw = v3ToConstantTempo(std::move(raw), bpm);
            }
            level.chart = std::move(raw);
        } catch (const Malformed&) {
            throw;
        } catch (const Refuse& e) {
            throw Refuse(name + " (" + d.at("_beatmapFilename").str() + "): " + e.what());
        }

        Value stage = info.get("_environmentName", NOTHING);
        if (const Value* index = d.find("_environmentNameIdx"); index && !index->null()) {
            const Value& names = info.get("_environmentNames", EMPTY_LIST);
            if (!index->integer() || !names.array() || index->whole() < 0) throw Refuse("invalid lighting environment index");
            size_t i = size_t(index->whole()), count = names.items().size();
            if ((count && (i >= count || !names.items()[i].text())) || (!count && i)) throw Refuse("invalid lighting environment index");
            if (count) stage = names.items()[i];
        }
        if (isStage(stage)) song.stage = stage.str();
        bool boxes = native ? level.light.on("eventBoxGroups") || hasBoxes(level.light) || level.light.on("vfxEventBoxGroups") : hasBoxes(level.chart);
        if (boxes && !isStage(stage))
            throw Refuse("event-box lighting requires an available PS4 stock environment; requested " + (stage.text() ? stage.str() : "None"));
        if (!preserved && !shown(level.chart)) {
            skipped.push_back(level.name());
            continue;
        }
        stagesUsed.push_back(stage.text() ? stage.str() : "");
        plain.push_back(!native && level.mods.empty());
        kept.push_back(&d);
        song.levels.push_back(std::move(level));
    }
    if (song.levels.empty()) throw Refuse("None of its difficulties holds anything to play.");
    if (!song.stage.empty())
        for (const std::string& used : stagesUsed)
            if (used != song.stage) throw Refuse("mixed per-difficulty environments need independent routing; not supported yet");
    if (!skipped.empty()) song.notices.push_back("Not installed, because they hold nothing to play: " + joinCharts(skipped) + ".");

    song.title = info.get("_songName", NOTHING).text() ? info.at("_songName").str() : "";
    if (trim(song.title).empty() || codepoints(song.title) > 200) throw Refuse("invalid song title");
    song.author = clip(trim(info.get("_songAuthorName", Value("")).str()), 200);
    if (song.author.empty()) song.author = "Unknown artist";
    song.bpm = finite(bpm, "BPM", 1, 1000);
    Value shown = info;
    Array groups;
    for (size_t i = 0; i < kept.size(); ++i)
        groups.push_back(Object{{"_beatmapCharacteristicName", MODES[song.levels[i].mode]}, {"_difficultyBeatmaps", Array{*kept[i]}}});
    shown.set("_difficultyBeatmapSets", std::move(groups));
    song.presentation = presentationOf(shown);

    double maxBeat = double(audio.samples) / 44100 * song.bpm / 60;
    if (!nativeAudio.null() && !durationMatches(nativeAudio, 44100, audio.samples)) throw Refuse("native AudioData duration disagrees with audio");
    double nativeEnd = nativeAudio.null() ? 0 : checkAudioData(nativeAudio);
    for (size_t i = 0; i < song.levels.size(); ++i) {
        Level& level = song.levels[i];
        if (plain[i]) {
            checkConstantTempo(level.chart, maxBeat, !song.stage.empty());
            level.light = lightshowOf(level.chart);
        } else if (startsWith(versionOf(level.chart, "version"), "4.")) {
            checkLightsV4(level.light, nativeEnd);
        }
        if (level.chart.has("_notes")) {
            for (const Value& n : level.chart.at("_notes").items()) level.bombs += n.get("_type", NOTHING).is(3), level.notes += !n.get("_type", NOTHING).is(3);
            level.walls = int64_t(level.chart.count("_obstacles"));
            continue;
        }
        level.notes = noteCount(level.chart);
        level.bombs = int64_t(level.chart.count("bombNotes")), level.walls = int64_t(level.chart.count("obstacles"));
    }
    std::sort(song.levels.begin(), song.levels.end(), [](const Level& a, const Level& b) {
        return std::pair(a.mode, a.difficulty) < std::pair(b.mode, b.difficulty);
    });

    if (audio.fsb.empty()) {
        for (const Level& l : song.levels) requireFinite(l.chart), requireFinite(l.light);
        requireFinite(nativeAudio);
        return song;
    }
    std::string everything = song.title + "\n" + song.author + "\n" + numberText(song.bpm) + "\n" + song.stage + writeJson(nativeAudio);
    for (const Level& l : song.levels)
        everything += sha256(writeJson(l.chart)) + sha256(writeJson(l.light)) + l.name() + numberText(l.njs) + "/" + numberText(l.offset);
    if (song.presentation) {
        everything += numberText(song.presentation->lufs) + numberText(song.presentation->offset);
        for (const Palette& p : song.presentation->palettes)
            for (auto& c : p.colors) {
                everything += c ? 'c' : '-';
                if (c)
                    for (double v : *c) everything += numberText(v) + ",";
            }
    }
    song.fingerprint = sha256(everything);
    if (!nativeAudio.null())
        song.audioData = resampleAudioData(nativeAudio, audio.rate, audio.frames, song.fingerprint);
    else
        song.audioData = Object{{"version", "4.0.0"}, {"songChecksum", song.fingerprint}, {"songSampleCount", audio.frames}, {"songFrequency", audio.rate},
                                {"bpmData", Array{Object{{"si", 0}, {"ei", audio.frames}, {"sb", 0.0}, {"eb", audio.seconds() * song.bpm / 60}}}}};
    return song;
}

Song importExact(MapSource source, const SongAudio& audio) {
    try {
        return importV2(source.isV4() ? normalizeV4(std::move(source)) : std::move(source), audio);
    } catch (const Malformed& e) {
        throw Refuse(std::string("malformed map data: ") + e.what());
    }
}

const Bytes& songFile(const MapSource& source) {
    const Value* song = source.isV4() ? source.info.get("audio", EMPTY_OBJECT).find("songFilename") : source.info.find("_songFilename");
    return source.file(song ? *song : NOTHING);
}

Converted convertMap(const Files& files, unsigned mods) {
    MapSource source(files);
    return convertMap(source, storeAudio(songFile(source)), mods);
}
Converted convertMap(const MapSource& source, SongAudio audio, unsigned mods) {
    if (audio.seconds() > 600) throw Refuse("the song is longer than 10 minutes");
    try {
        Song made = importExact(source, audio);
        return {std::move(made), std::move(audio), {}};
    } catch (const Refuse& problem) {
        return adaptMap(source, std::move(audio), problem, mods);
    }
}

}  // namespace orb
