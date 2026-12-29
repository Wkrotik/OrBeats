// Runs the PS4 app's own code on this computer, for comparisons and memory checks.
#include <dirent.h>
#include <sys/stat.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>

#include "app.h"
#include "audio.h"
#include "beatsaver.h"
#include "check.h"
#include "former_parts.h"
#include "image.h"
#include "library.h"
#include "map_stages.h"
#include "models.h"
#include "model.h"
#include "mods.h"
#include "game_files.h"
#include "pictures.h"
#include "platform.h"
#include "unity.h"
#include "setup.h"

using namespace orb;

static const unsigned MODS = getenv("ORBEATS_MODS") ? unsigned(atoi(getenv("ORBEATS_MODS"))) : 0;  // Those of map_mods.h that count as installed.

static Bytes readLocal(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw Refuse("cannot read " + path);
    return Bytes(std::istreambuf_iterator<char>(in), {});
}
static void writeLocal(const std::string& path, const Bytes& data) { std::ofstream(path, std::ios::binary) << data; }
static void addFolder(Files& out, const std::string& path, const std::string& prefix) {
    DIR* dir = opendir(path.c_str());
    if (!dir) throw Refuse("cannot open " + path);
    while (dirent* e = readdir(dir)) {
        std::string name = e->d_name, full = path + "/" + name;
        struct stat s;
        if (name == "." || name == ".." || stat(full.c_str(), &s)) continue;
        if (S_ISDIR(s.st_mode)) addFolder(out, full, prefix + name + "/");
        else out[prefix + name] = readLocal(full);
    }
    closedir(dir);
}
static Files loadMap(const std::string& path) {
    struct stat s;
    if (!stat(path.c_str(), &s) && S_ISREG(s.st_mode)) return unzip(readLocal(path));
    Files out;
    addFolder(out, path, "");
    return out;
}
static Value texts(const std::vector<std::string>& list) {
    Array out;
    for (auto& s : list) out.push_back(s);
    return out;
}

// Prints one JSON line per map: what was refused, changed or written.
static void convert(const std::string& path, const std::string& outFolder) {
    std::string id = path.substr(path.find_last_of('/') + 1);
    Value report(Object{{"map", id}});
    try {
        Files files = loadMap(path);
        Converted made = convertMap(files, MODS);
        const Song& song = made.song;
        report.set("fingerprint", song.fingerprint), report.set("title", song.title), report.set("author", song.author), report.set("bpm", song.bpm), report.set("stage", song.stage);
        report.set("changes", texts(made.changes)), report.set("notices", texts(song.notices));
        report.set("original_audio", made.audio.original), report.set("frames", made.audio.frames), report.set("rate", made.audio.rate);
        report.set("fsb", sha256(made.audio.fsb));
        Value stats(Object{});
        for (const Level& l : song.levels)
            stats.set(mapKey(MODES[l.mode], DIFFS[l.difficulty]), Object{{"notes", l.notes}, {"bombs", l.bombs}, {"obstacles", l.walls}, {"njs", l.njs}, {"jump_offset", l.offset}});
        report.set("stats", stats);
        if (song.presentation) {
            Array palettes;
            for (const Palette& p : song.presentation->palettes) {
                Value one(Object{});
                for (size_t i = 0; i < 9; ++i)
                    if (p.colors[i]) one.set(COLORS[i], Array(p.colors[i]->begin(), p.colors[i]->end()));
                palettes.push_back(one);
            }
            report.set("presentation", Object{{"lufs", song.presentation->lufs}, {"offset", song.presentation->offset}, {"colors", palettes}});
        }
        if (!outFolder.empty()) {
            BundleSong b;
            b.id = "bsd_additive_" + sha256(song.fingerprint + sha256(made.audio.fsb)).substr(0, 24);
            b.cabSeed = song.fingerprint, b.fsb = &made.audio.fsb, b.rate = made.audio.rate, b.frames = made.audio.frames, b.vorbis = made.audio.original;
            b.audioData = &song.audioData;
            for (const Level& l : song.levels) b.levels.push_back({l.mode, l.difficulty, &l.chart, &l.light, !l.mods.empty()});
            std::vector<Bytes> texts;
            for (size_t i = 0; i < textsIn(b); ++i) texts.push_back(bundleText(b, i));
            writeLocal(outFolder + "/" + id + ".bundle", buildBundle(b, texts));
            report.set("id", b.id);
        }
    } catch (const Refuse& e) {
        report.set("error", e.what());
    }
    printf("%s\n", writeJson(report).c_str());
    fflush(stdout);
}

// Turns PC models into .bsm files. Prints one JSON line for each.
static void models(const std::string& path, const std::string& outFolder) {
    std::string name = path.substr(path.find_last_of('/') + 1);
    Value report(Object{{"file", name}});
    try {
        ModelFile m = convertModel(name, readLocal(path));
        report.set("kind", m.kind), report.set("name", m.name), report.set("author", m.author), report.set("missing", texts(m.missing));
        report.set("vertices", m.vertices), report.set("triangles", m.triangles), report.set("before", m.before), report.set("bytes", int64_t(m.data.size()));
        if (!outFolder.empty()) writeLocal(outFolder + "/" + name + ".bsm", m.data);
    } catch (const Refuse& e) {
        report.set("error", e.what());
    }
    printf("%s\n", writeJson(report).c_str());
    fflush(stdout);
}

// Converts damaged copies of the files. The converter checks every result with the plugin's own code; anything but a refusal ends the program.
static void damageModels(unsigned seed, int count, const std::vector<std::string>& paths) {
    srand(seed);
    int good = 0;
    std::vector<Bytes> files;
    std::vector<std::vector<std::pair<size_t, size_t>>> objects;  // Where the objects of a Unity file are, if it is not compressed: small ones are hit as often as pictures.
    for (const std::string& path : paths) {
        const Bytes& file = files.emplace_back(readLocal(path));
        auto& places = objects.emplace_back();
        try {
            const UnityFile unity(file);
            for (const UnityObject& object : unity.objects())
                if (const size_t at = file.find(object.data); at != Bytes::npos && !object.data.empty()) places.emplace_back(at, object.data.size());
        } catch (const Refuse&) {
        }
    }
    for (int i = 0; i < count; ++i) {
        const size_t which = size_t(rand()) % files.size();
        Bytes data = files[which];
        for (int n = rand() % 6 + 1; n--;) {
            size_t at = size_t(rand()) % (rand() % 3 ? data.size() : std::min<size_t>(data.size(), 3000));
            if (const auto& places = objects[which]; !places.empty() && rand() % 8) {
                const auto [from, size] = places[size_t(rand()) % places.size()];
                at = from + size_t(rand()) % size;
            }
            if (at >= data.size()) continue;
            if (rand() % (objects[which].empty() ? 12 : 200) == 0) data.resize(at + 1);
            else if (rand() % 4 == 0 && at + 4 < data.size()) memset(&data[at], rand() % 2 ? 0xFF : 0, 4);
            else data[at] = char(rand());
        }
        try {
            convertModel(paths[which].substr(paths[which].find_last_of('/') + 1), data), ++good;
        } catch (const Refuse&) {
        }
    }
    printf("tried %d, converted %d\n", count, good);
}

static Value verdictOf(const Verdict& v) {
    static const char* const FITS[] = {"unknown", "exact", "changed", "refused"};
    return Object{{"fit", FITS[int(v.fit)]}, {"notes", texts(v.notes)}};
}
// The compatibility check without the network: only the charts, and BeatSaver's rounded length.
static void check(const std::string& path, int seconds) {
    Files files = loadMap(path), music;
    for (auto& [name, data] : files)
        if (!endsWith(lower(name), ".dat")) data.swap(music[name]);
    bool needed = false;
    Value out = verdictOf(checkFiles(files, seconds, MODS, [&] {
        needed = true;
        for (auto& [name, data] : music)
            if (endsWith(lower(name), ".egg") || endsWith(lower(name), ".ogg")) return data;
        throw Refuse("no music");
    }));
    out.set("music", needed);
    printf("%s\n", writeJson(out).c_str());
}

static void showSetup(const SetupState& s) {
    const PluginState& p = s.plugin;
    printf("%s\n", writeJson(Object{{"installed", p.installed}, {"bundled", p.bundled}, {"latest", p.latest}, {"offer", p.offer()}, {"enabled", p.enabled}, {"fits", p.fits}, {"ready", s.ready()}, {"problem", s.problem}}).c_str());
}

// The app's own steps against the fake PS4 folder in $ORBEATS_ROOT.
static bool appCommand(const std::vector<std::string>& a) {
    Http http;
    const std::string& verb = a[0];
    if (verb == "setup") {
        SetupState state = checkSetup();
        for (size_t i = 1; i < a.size(); ++i) {
            if (a[i] == "latest") fetchLatest(http, state);
            else if (a[i] == "plugin") {  // As in ui/upkeep.cpp.
                const auto former = formerParts(state.plugin.installed);
                installPlugin(&http, state), bringFormerParts(http, former), state = checkSetup();
            }
            else if (a[i] == "remove") removeEverything(), state = checkSetup();
            else return false;
        }
        showSetup(state);
    } else if (verb == "search" && (a.size() == 4 || a.size() == 5)) {
        for (const MapCard& m : search(http, {a[1], std::stoi(a[2]), a.size() == 5 ? std::stoi(a[4]) : 0}, std::stoi(a[3])))
            printf("%s | %s | %s | %s | %zu charts | %s\n", m.id.c_str(), m.title.c_str(), m.artist.c_str(), m.mapper.c_str(), m.charts.size(), !missingMods(m, 0) ? "playable" : "needs mods");
    } else if (verb == "install" && a.size() >= 2) {  // A folder, or a BeatSaver key.
        for (size_t i = 1; i < a.size(); ++i) {
            struct stat s;
            Files files;
            Bytes details;
            std::string hash;
            if (!stat(a[i].c_str(), &s)) {
                files = loadMap(a[i]), hash = mapHash(files);
                std::string key = a[i].substr(a[i].find_last_of('/') + 1);
                details = writeJson(Object{{"id", key}, {"metadata", Object{{"levelAuthorName", "Mapper"}}}, {"versions", Array{Object{{"hash", hash}}}}});
            } else {
                MapCard card = parseCard(parseJson(http.get("https://api.beatsaver.com/maps/id/" + a[i], 2'000'000)));
                files = download(http, card, {}), details = card.details, hash = card.hash;
            }
            Converted made = convertMap(files, MODS);
            Prepared song = prepareSong(files, made, details, hash);
            std::string replaces;
            for (const Installed& old : loadInstalled())
                if (!old.mapId.empty() && old.mapId == parseJson(details).textOr("id", "")) replaces = old.entry.id;
            installSong(song, replaces);
            printf("%s %s\n", song.entry.id.c_str(), writeJson(texts(made.changes)).c_str());
        }
    } else if (verb == "check") {  // BeatSaver keys, over the network.
        for (size_t i = 1; i < a.size(); ++i) {
            MapCard card = parseCard(parseJson(http.get("https://api.beatsaver.com/maps/id/" + a[i], 2'000'000)));
            int tries = 1;
            auto verdict = checkMap(http, card, MODS);
            for (; !verdict && tries < 6; ++tries) platform::sleepMs(1000), verdict = checkMap(http, card, MODS);
            Value out = verdictOf(verdict.value_or(Verdict{}));
            out.set("map", a[i]), out.set("tries", tries);
            printf("%s\n", writeJson(out).c_str());
        }
    } else if (verb == "library") {
        for (const Installed& s : loadInstalled())
            printf("%s | %s | %s | %s | %zu changes\n", s.entry.id.c_str(), s.entry.title.c_str(), s.mapId.c_str(), s.mapHash.c_str(), s.changes.size());
    } else if (verb == "lists" && a.size() == 3) {
        bool last = false;
        for (const ListCard& l : searchLists(http, a[1], std::stoi(a[2]), last)) printf("%s | %s | %s | %d maps\n", l.id.c_str(), l.name.c_str(), l.owner.c_str(), l.maps);
        printf("last %d\n", last);
    } else if (verb == "list" && a.size() == 3) {
        bool last = false;
        const std::vector<MapCard> maps = listMaps(http, a[1], std::stoi(a[2]), last);
        for (const MapCard& m : maps) printf("%s | %s | %s\n", m.id.c_str(), m.title.c_str(), m.previewUrl.c_str());
        printf("last %d\n", last);
    } else if (verb == "remove" && a.size() >= 2) {
        printf("%zu\n", removeSongs({a.begin() + 1, a.end()}));
    } else if (verb == "unlist" && a.size() == 3) {  // Takes a song out of a playlist.
        const std::vector<Installed> songs = loadInstalled();
        std::vector<Playlist> lists = loadPlaylists(songs);
        for (Playlist& list : lists)
            if (list.name == a[1]) list.maps.erase(std::remove(list.maps.begin(), list.maps.end(), a[2]), list.maps.end());
        savePlaylists(lists, songs);
    } else if (verb == "packs" && a.size() == 1) {
        updateGame();
        const std::vector<Installed> songs = loadInstalled();
        for (const Pack& p : choosePacks(songs, loadPlaylists(songs), loadSettings().automaticPacks)) {
            std::vector<std::string> keys;
            for (const Installed* s : p.songs) keys.push_back(s->mapId);
            printf("%s | %s | %s\n", p.id.c_str(), p.name.c_str(), join(keys, " ").c_str());
        }
    } else if (verb == "find-models" && a.size() == 4) {  // Kind, words, page.
        bool last = false;
        for (const ModelCard& m : searchModels(http, std::stoi(a[1]), a[2], std::stoi(a[3]), last)) printf("%s | %s | %s | %s\n", m.id.c_str(), m.name.c_str(), m.author.c_str(), m.fileUrl.c_str());
        printf("last %d\n", last);
    } else if (verb == "add-model" && a.size() == 4) {  // A file, as if it came from BeatMods with this id and name.
        ModelCard card;
        card.id = a[2], card.name = a[3], card.author = "Someone";
        printf("%s\n", installModel(card, convertModel(a[1].substr(a[1].find_last_of('/') + 1), readLocal(a[1])), "").c_str());
    } else if (verb == "models" || verb == "convert-models" || verb == "remove-models") {
        for (const OwnModel& m : loadModels()) {
            if (verb == "convert-models" && !m.original.empty()) convertOwnModel(m);
            if (verb == "remove-models") removeModel(m);
            if (verb == "models") printf("%s\n", writeJson(Object{{"kind", m.kind}, {"file", m.file}, {"name", m.name}, {"author", m.author}, {"id", m.id}, {"converted", m.original.empty()}, {"bytes", int64_t(m.bytes)}, {"missing", texts(m.missing)}}).c_str());
        }
    } else if (verb == "get-stage" && a.size() == 2) {
        printf("%d\n", getStage(http, a[1]));
    } else if (verb == "mods" && a.size() == 1) {
        for (const ModCard& m : loadMods()) printf("%s | %s | %s\n", m.id.c_str(), m.name.c_str(), m.version.c_str());
    } else if (verb == "find-mods" && a.size() == 1) {
        for (const ModCard& m : fetchMods(http)) printf("%s | %s | %s | %d\n", m.id.c_str(), m.name.c_str(), m.version.c_str(), canRun(m));
    } else if (verb == "add-mod" && a.size() == 2) {
        const auto catalog = fetchMods(http);
        const auto plugin = checkSetup().plugin;
        for (const ModCard& m : catalog) if (m.id == a[1])
            for (const auto& step : planMods({m}, catalog, loadMods(), plugin.installed.empty() ? plugin.bundled : plugin.installed))
                installMod(step, downloadMod(http, step, {}));
    } else if (verb == "check-mods" && a.size() == 1) {
        for (const auto& m : loadMods()) printf("%s | %s%s\n", m.id.c_str(), m.problem.empty() ? "OK" : m.problem.c_str(), m.failedStart ? " | failed startup" : "");
    } else if (verb == "remove-mod" && a.size() == 2) {
        removeMod(a[1]);
    } else if (verb == "picture" && a.size() == 4) {  // Address, size, file: as the app shows it.
        const int size = std::stoi(a[2]);
        auto image = keptPicture(a[1], size);
        printf(image ? "kept\n" : "loaded\n");
        if (!image) keepPicture(a[1], size, *(image = squareImage(decodeImage(fetchPicture(http, a[1])), size)));
        writeLocal(a[3], encodePng(*image));
    } else if (verb == "first-gif" && a.size() == 3) {  // Every shorter start of it has to say that it is not enough.
        const Bytes file = readLocal(a[1]);
        const Bytes first = firstGifPicture(file).value();
        for (size_t n = 0; n + 1 < first.size(); ++n)
            if (firstGifPicture(std::string_view(file).substr(0, n))) throw Refuse("a cut off picture was taken");
        writeLocal(a[2], encodePng(decodeImage(first)));
    } else if (verb == "recode" && a.size() == 2) {
        fwrite("same\n", 1, encodeLibrary(decodeLibrary(readLocal(a[1]))) == readLocal(a[1]) ? 5 : 0, stdout);
    } else {
        return false;
    }
    return true;
}

// Runs the app without a screen: button names, "wait", "done", "frames:N", "type:words", "fps" and "shot:file.png".
static void playApp(const std::vector<std::string>& steps) {
    static const std::map<std::string, uint32_t> BUTTONS{{"up", UP}, {"down", DOWN}, {"left", LEFT}, {"right", RIGHT}, {"cross", CROSS}, {"circle", CIRCLE}, {"square", SQUARE}, {"triangle", TRIANGLE}, {"l1", L1}, {"r1", R1}, {"l2", L2}, {"r2", R2}, {"options", OPTIONS}};
    App app;
    Canvas canvas;
    auto frame = [&](uint32_t held) { app.update(held, 1.0 / 60), app.draw(canvas); };
    frame(0);
    for (const std::string& step : steps) {
        std::string value = step.find(':') == step.npos ? "" : step.substr(step.find(':') + 1);
        if (auto button = BUTTONS.find(step); button != BUTTONS.end()) {
            frame(button->second), frame(0);
        } else if (step == "wait" || step == "done") {  // "done" doesn't wait for pictures and badges.
            int64_t end = platform::unixTime() + 90;
            for (int quiet = 0; quiet < 12;) {
                if (platform::unixTime() > end) throw Refuse("the app is still working after 90 seconds");
                frame(0);
                quiet = app.working(step == "wait") ? 0 : quiet + 1;
                platform::sleepMs(5);
            }
            for (int i = 0; i < 40; ++i) frame(0);  // Lets scrolling finish.
        } else if (startsWith(step, "frames:")) {
            for (int i = 0; i < std::stoi(value); ++i) frame(0), platform::sleepMs(5);
        } else if (startsWith(step, "point:") || startsWith(step, "click:")) {  // "click:960,540"; "point:off" is the controller again.
            Pointer p;
            p.on = value != "off";
            if (p.on) p.x = std::stof(value), p.y = std::stof(value.substr(value.find(',') + 1));
            app.useMove(p.on), app.point(p, step[0] == 'c'), frame(0);
        } else if (startsWith(step, "type:")) {
            if (!app.keyboard()) throw Refuse("the keyboard is not open");
            app.typed(value);
            frame(0);
        } else if (startsWith(step, "mash:")) {  // Random buttons for a number of seconds: "mash:7,30".
            srand(unsigned(std::stoi(value)));
            static const uint32_t LIKELY[] = {UP, DOWN, DOWN, LEFT, RIGHT, RIGHT, CROSS, CROSS, CROSS, CIRCLE, SQUARE, TRIANGLE, L1, R1, L2, R2, OPTIONS};
            int presses = 0;
            for (int64_t end = platform::unixTime() + std::stoi(value.substr(value.find(',') + 1)); platform::unixTime() < end; ++presses) {
                uint32_t pressed = LIKELY[size_t(rand()) % std::size(LIKELY)];
                for (int n = rand() % 12; n-- >= 0;) frame(pressed), platform::sleepMs(2);
                if (rand() % 3 == 0) {
                    Pointer p;
                    p.on = rand() % 4, p.x = float(rand() % Canvas::W), p.y = float(rand() % Canvas::H);
                    app.useMove(p.on), app.point(p, rand() % 2);
                }
                for (int n = rand() % 40; n-- >= 0;) frame(0), platform::sleepMs(4);
                static const char* const WORDS[] = {"queen", "夜", "", "zzzzqqq", "imagine dragons"};
                if (app.keyboard()) app.typed(rand() % 5 ? std::optional<std::string>(WORDS[rand() % 5]) : std::nullopt);
            }
            printf("%d presses\n", presses);
        } else if (startsWith(step, "shot:")) {
            Image image{Canvas::W, Canvas::H, {}};
            for (uint32_t p : canvas.pixels) image.rgb.push_back(uint8_t(p >> 16)), image.rgb.push_back(uint8_t(p >> 8)), image.rgb.push_back(uint8_t(p));
            writeLocal(value, encodePng(image));
        } else if (step == "fps") {
            timespec a, b;
            clock_gettime(CLOCK_MONOTONIC, &a);
            for (int i = 0; i < 60; ++i) app.update(i % 2 ? RIGHT : 0, 1.0 / 60), app.draw(canvas);
            clock_gettime(CLOCK_MONOTONIC, &b);
            printf("%.2f ms per frame\n", (double(b.tv_sec - a.tv_sec) * 1e3 + double(b.tv_nsec - a.tv_nsec) / 1e6) / 60);
        } else {
            throw Refuse("unknown step " + step);
        }
    }
}

int main(int argc, char** argv) {
    std::vector<std::string> a(argv + 1, argv + argc);
    if (const char* source = getenv("ORBEATS_MOD_SOURCE")) MOD_SOURCE = source;  // A folder with a slash at its end.
    try {
        if (a.size() >= 3 && a[0] == "convert")
            for (size_t i = 2; i < a.size(); ++i) convert(a[i], a[1] == "-" ? "" : a[1]);
        else if (a.size() >= 3 && a[0] == "bsm")
            for (size_t i = 2; i < a.size(); ++i) models(a[i], a[1] == "-" ? "" : a[1]);
        else if (a.size() >= 4 && a[0] == "damage-models") damageModels(unsigned(std::stoi(a[1])), std::stoi(a[2]), {a.begin() + 3, a.end()});
        else if (a.size() == 3 && a[0] == "check-files") check(a[1], std::stoi(a[2]));
        else if (a.size() == 3 && a[0] == "cover") writeLocal(a[2], encodePng(squareImage(decodeImage(readLocal(a[1])), 512)));
        else if (a.size() == 5 && a[0] == "preview") writeLocal(a[4], previewWav(readLocal(a[1]), std::stod(a[2]), std::stod(a[3])));
        else if (a.size() == 3 && a[0] == "clip") {
            const std::vector<int16_t> clip = decodeClip(readLocal(a[1]));
            writeLocal(a[2], Bytes(reinterpret_cast<const char*>(clip.data()), clip.size() * 2));
        } else if (!a.empty() && a[0] == "ui") playApp({a.begin() + 1, a.end()});
        else if (!a.empty() && appCommand(a)) return 0;
        else return fprintf(stderr, "usage: orbtool convert <out folder|-> <map>... | bsm <out folder|-> <model>... | cover <in> <out> | preview <ogg> <start> <seconds> <out> | clip <mp3 or wav> <out>\n"), 2;
    } catch (const std::exception& e) {
        fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
