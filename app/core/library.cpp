#include "library.h"

#include <algorithm>
#include <cmath>
#include <set>

#include "image.h"
#include "platform.h"
#include "parallel.h"
#include "song_details.h"

namespace orb {

using namespace platform;

bool Entry::hasPalettes() const {
    for (auto& p : palettes)
        for (auto& c : p)
            if (c) return true;
    return false;
}

static bool isId(const std::string& id) {
    return id.size() == 37 && startsWith(id, "bsd_additive_") && id.find_first_not_of("0123456789abcdef", 13) == id.npos;
}
static bool isHex(const std::string& s, size_t size) { return s.size() == size && s.find_first_not_of("0123456789abcdef") == s.npos; }

Bytes encodeLibrary(const std::vector<Entry>& songs) {
    auto check = [](bool ok) {
        if (!ok) throw Refuse("this song does not fit the PS4's song list");
    };
    if (songs.size() > MAX_SONGS) throw Refuse(format("The PS4 can hold %d songs. Remove one first.", int(MAX_SONGS)));
    bool modes = false, looks = false, stages = false, mods = false;
    for (const Entry& s : songs) {
        for (size_t m = 1; m < MODE_COUNT; ++m) modes = modes || s.modes[m].mask;
        looks = looks || s.lufs != -14 || s.offset != 0 || s.hasPalettes();
        stages = stages || !s.stage.empty();
        mods = mods || s.mods;
    }
    modes = modes || mods;
    looks = looks || modes, stages = stages || looks;
    Bytes out;
    auto whole = [&](uint32_t v, uint32_t low, uint32_t high) { check(v >= low && v <= high), putLe(out, v); };
    auto real = [&](float v, double low, double high) { check(std::isfinite(v) && v >= float(low) && v <= float(high)), putLe(out, v); };
    auto text = [&](const std::string& s, size_t limit) {
        check(!s.empty() && s.size() < limit && std::none_of(s.begin(), s.end(), [](unsigned char c) { return c < 32 || c == 127; }));
        putLe(out, uint32_t(s.size()));
        out += s;
    };
    auto rows = [&](const ModeStats& m, uint32_t most, double maxOffset) {
        for (size_t i = 0; i < 5; ++i) {
            const Stats& r = m.rows[i];
            bool used = m.mask & 1u << i;
            check(used || (!r.notes && !r.bombs && !r.walls && r.njs == 0 && r.offset == 0));
            whole(r.notes, 0, most), whole(r.bombs, 0, most), whole(r.walls, 0, most);
            real(r.njs, used ? 0.1 : 0, 100), real(r.offset, -maxOffset, maxOffset);
        }
    };
    std::set<std::string> seen;
    putLe(out, uint32_t(songs.size()));
    for (const Entry& s : songs) {
        check(isId(s.id) && isHex(s.sha256, 64) && seen.insert(s.id).second);
        text(s.id, 81), text(s.title, 256), text(s.author, 256), text(s.sha256, 65);
        whole(s.bundle.bytes, 1, 200'000'000), putLe(out, s.bundle.fnv);
        real(s.bpm, 1, 1000), real(s.duration, 1, 1800), real(s.previewSeconds, 1, std::min(30.f, s.duration));
        whole(s.modes[0].mask, modes ? 0 : 1, 31);
        rows(s.modes[0], 200000, 20);
        whole(s.cover.bytes, 1, 6'000'000), putLe(out, s.cover.fnv);
        whole(s.preview.bytes, 44, 6'000'000), putLe(out, s.preview.fnv);
        if (stages) {
            check(s.stage.empty() || isStage(s.stage));
            text(s.stage.empty() ? "stock" : s.stage, 64);
        }
        if (looks) {
            real(s.lufs, -100, 100), real(s.offset, -10, 10);
            for (auto& palette : s.palettes) {
                uint32_t mask = 0;
                for (size_t i = 0; i < 9; ++i) mask |= uint32_t(palette[i].has_value()) << i;
                putLe(out, mask);
                for (auto& color : palette)
                    if (color)
                        for (float v : *color) real(v, 0, 1);
            }
        }
        if (modes) {
            uint32_t mask = 0;
            for (size_t m = 1; m < MODE_COUNT; ++m) mask |= uint32_t(s.modes[m].mask != 0) << (m - 1);
            putLe(out, mask);
            check(s.modes[0].mask || mask);
            for (size_t m = 1; m < MODE_COUNT; ++m)
                if (s.modes[m].mask) whole(s.modes[m].mask, 1, 31), rows(s.modes[m], 100000, 10);
        }
        if (mods) whole(s.mods, 0, 7);
    }
    if (out.size() + 20 > MAX_LIST_BYTES) throw Refuse("The PS4's song list is full. Remove a song first.");
    Bytes file = mods ? "BSDALIB5" : modes ? "BSDALIB4" : looks ? "BSDALIB3" : stages ? "BSDALIB2" : "BSDALIB1";
    putLe(file, uint32_t(out.size())), putLe(file, fnv1a(out));
    return file + out;
}

std::vector<Entry> decodeLibrary(const Bytes& data) {
    auto check = [](bool ok) {
        if (!ok) throw Refuse("The song list on this PS4 is damaged. Nothing was changed.");
    };
    check(data.size() >= 24 && data.size() <= MAX_LIST_BYTES && startsWith(data, "BSDALIB") && data[7] >= '1' && data[7] <= '5');
    int version = data[7] - '0';
    check(readLe<uint32_t>(data, 8) == data.size() - 20 && readLe<uint64_t>(data, 12) == fnv1a(std::string_view(data).substr(20)));
    size_t at = 20;
    auto whole = [&] { return at += 4, readLe<uint32_t>(data, at - 4); };
    auto hash = [&] { return at += 8, readLe<uint64_t>(data, at - 8); };
    auto real = [&] { return at += 4, readLe<float>(data, at - 4); };
    auto text = [&] {
        uint32_t n = whole();
        check(n <= 256 && n <= data.size() - at);
        at += n;
        return data.substr(at - n, n);
    };
    auto rows = [&](ModeStats& m) {
        for (Stats& r : m.rows) r.notes = whole(), r.bombs = whole(), r.walls = whole(), r.njs = real(), r.offset = real();
    };
    uint32_t count = whole();
    check(count <= MAX_SONGS);
    std::vector<Entry> songs(count);
    for (Entry& s : songs) {
        s.id = text(), s.title = text(), s.author = text(), s.sha256 = text();
        s.bundle.bytes = whole(), s.bundle.fnv = hash(), s.bpm = real(), s.duration = real(), s.previewSeconds = real();
        s.modes[0].mask = whole(), rows(s.modes[0]);
        s.cover.bytes = whole(), s.cover.fnv = hash(), s.preview.bytes = whole(), s.preview.fnv = hash();
        if (version >= 2) s.stage = text();
        if (s.stage == "stock") s.stage.clear();
        if (version >= 3) {
            s.lufs = real(), s.offset = real();
            for (auto& palette : s.palettes) {
                uint32_t mask = whole();
                check(mask < 512);
                for (size_t i = 0; i < 9; ++i)
                    if (mask & 1u << i) palette[i] = {real(), real(), real(), real()};
            }
        }
        if (version >= 4) {
            uint32_t mask = whole();
            check(mask < 1u << (MODE_COUNT - 1));
            for (size_t m = 1; m < MODE_COUNT; ++m)
                if (mask & 1u << (m - 1)) s.modes[m].mask = whole(), rows(s.modes[m]);
        }
        if (version >= 5) s.mods = whole();
    }
    // Writing it again must give the same bytes, so a later save cannot lose anything.
    check(at == data.size() && encodeLibrary(songs) == data);
    return songs;
}

Bytes scoreRecord(const Entry& song, const std::string& mapHash) {
    if (!isId(song.id) || !isHex(song.sha256, 64) || !isHex(mapHash, 40)) throw Refuse("invalid score identity");
    Bytes out = "ORBSSRC1" + song.id + song.sha256 + mapHash + char(song.modes[0].mask);
    putLe(out, fnv1a(out));
    return out;
}

// ---- Files -------------------------------------------------------------------------------------

void replaceFile(const std::string& path, const Bytes& data) {
    std::string staged = path + ".orbeats-new";
    try {
        writeFile(staged, data);
        auto back = readFile(staged, data.size() + 1);
        if (!back || *back != data) throw Refuse("The PS4 did not store a file correctly. Check its free space.");
        if (!renameFile(staged, path)) throw Refuse("The PS4 could not replace " + path + ".");
    } catch (...) {
        removeFile(staged);
        throw;
    }
}

std::vector<Entry> loadLibrary() {
    if (auto data = readFile(BASE + "/library.bin", MAX_LIST_BYTES + 1)) return decodeLibrary(*data);
    for (const std::string& name : listFolder(BASE))
        if (startsWith(name, "bsd_additive_") && endsWith(name, ".bundle"))
            throw Refuse("There are songs on this PS4 but their list is missing. Delete the folder " + BASE + " with a file manager, then install your songs again.");
    return {};
}

// What the files next to a song say, by its id. In a full library, reading them again after every change would take seconds.
static Mutex detailsLock;
static std::map<std::string, Installed> knownDetails;

static void forgetDetails(const std::string& id) {
    Locked lock(detailsLock);
    knownDetails.erase(id);
}
static Installed readDetails(const Entry& entry) {
    Installed song{entry};
    MapCard& card = song.card;
    try {
        if (auto raw = readFile(entry.mediaFolder() + "/map-info.json", 2'000'001)) {
            Value info = parseJson(*raw);
            song.mapId = info.textOr("id", "");
            if (info.count("versions")) song.mapHash = lower(info.at("versions").items()[0].textOr("hash", ""));
            song.mapper = info.get("metadata", EMPTY_OBJECT).textOr("levelAuthorName", "");
            for (const Value& change : info.get("orbeatsChanges", EMPTY_LIST).items()) song.changes.push_back(change.str());
            song.stage = info.textOr("orbeatsStage", "");
            if (const Value& tags = info.get("tags", EMPTY_LIST); tags.array())  // Maps without tags can have a null here.
                for (const Value& tag : tags.items())
                    if (tag.text()) song.tags.push_back(tag.str());
            card = parseCard(info, false);
        }
    } catch (const Refuse&) {  // The song itself works without these details. It may come from a folder, for example.
    }
    if (card.charts.empty()) {
        card.bpm = entry.bpm, card.mapper = song.mapper;
        for (size_t m = 0; m < MODE_COUNT; ++m)
            for (size_t d = 0; d < 5; ++d)
                if (entry.modes[m].mask & 1u << d) card.charts.push_back(chartLabel(std::string(MODES[m]), std::string(DIFFS[d])));
    }
    card.id = song.mapId, card.title = entry.title, card.artist = entry.author, card.seconds = int(entry.duration);
    card.coverUrl = entry.mediaFolder() + "/song-cover.png", card.previewUrl = entry.mediaFolder() + "/preview.wav";
    return song;
}

std::vector<Installed> loadInstalled() {
    std::vector<Installed> out;
    for (Entry& entry : loadLibrary()) {
        {
            Locked lock(detailsLock);
            if (auto known = knownDetails.find(entry.id); known != knownDetails.end() && known->second.entry.sha256 == entry.sha256) {
                out.push_back(known->second), out.back().entry = std::move(entry);
                continue;
            }
        }
        out.push_back(readDetails(entry));
        Locked lock(detailsLock);
        knownDetails[entry.id] = out.back();
    }
    return out;
}

static std::string listText(std::string text) {  // The plugin's list holds up to 255 bytes and no control characters.
    text.erase(std::remove_if(text.begin(), text.end(), [](unsigned char c) { return c < 32 || c == 127; }), text.end());
    while (text.size() > 255) text = clip(text, codepoints(text) - 1);
    return text;
}

// The small pictures that a map brings for its modes and mappers. What cannot be read is left out.
static constexpr size_t MOST_ICONS = 16;
static std::string iconName(size_t i) { return "icon-" + std::to_string(i) + ".png"; }
static std::vector<Bytes> takeIcons(Value& own, const MapSource& source) {
    std::vector<Bytes> icons;
    std::map<std::string, std::string> known;
    auto take = [&](Value& of) {
        Value* icon = of.object() ? of.find("icon") : nullptr;
        if (!icon) return;
        const std::string path = icon->text() ? icon->str() : "";
        auto found = known.find(path);
        if (found == known.end() && icons.size() < MOST_ICONS) {
            std::string name;
            try {
                icons.push_back(encodePng(squareImage(decodeImage(source.file(Value(path))), 128)));
                name = iconName(icons.size() - 1);
            } catch (const Refuse&) {
            }
            found = known.emplace(path, name).first;
        }
        if (found == known.end() || found->second.empty()) of.erase("icon");
        else of.set("icon", found->second);
    };
    if (Value* modes = own.find("characteristics"); modes && modes->object())
        for (Member& mode : modes->members()) take(mode.value);
    if (Value* people = own.find("contributors"); people && people->array())
        for (Value& one : people->items()) take(one);
    return icons;
}

Prepared prepareSong(const Files& files, const Converted& made, const Bytes& details, const std::string& mapHash) {
    const Song& song = made.song;
    const SongAudio& audio = made.audio;
    Prepared out;
    Entry& e = out.entry;
    BundleSong bundle{"", song.fingerprint, &audio.fsb, audio.rate, audio.frames, audio.original, &song.audioData, {}};
    for (const Level& l : song.levels) {
        bundle.levels.push_back({l.mode, l.difficulty, &l.chart, &l.light, !l.mods.empty()});
        ModeStats& mode = e.modes[size_t(l.mode)];
        mode.mask |= 1u << l.difficulty;
        mode.rows[size_t(l.difficulty)] = {uint32_t(l.notes), uint32_t(l.bombs), uint32_t(l.walls), float(l.njs), float(l.offset)};
        for (char mod : l.mods) e.mods |= mod == 'N' ? 1 : mod == 'M' ? 2 : 4;
    }

    MapSource source(files);
    const Value& info = source.info;
    bool v4 = source.isV4();
    const Value& times = v4 ? info.at("audio") : info;
    const Value& songFile = v4 ? times.at("songFilename") : info.at("_songFilename");
    const Value* clipFile = v4 ? info.find("songPreviewFilename") : nullptr;
    bool ownClip = clipFile && *clipFile != songFile;
    double full = audio.seconds(), start = ownClip ? 0 : times.get(v4 ? "previewStartTime" : "_previewStartTime").num();
    double length = times.get(v4 ? "previewDuration" : "_previewDuration", Value(std::min(10.0, full))).num();
    if (!std::isfinite(start) || start < 0) start = 0;
    if (!std::isfinite(length) || length <= 0) length = 10;
    length = std::min({30.0, std::max(1.0, length), full});
    if (start + 1 > full) start = std::max(0.0, full - length);
    length = std::min(length, full - start);

    std::vector<Bytes> texts(textsIn(bundle));
    std::string music;
    const std::function<void()> parts[] = {[&] { music = sha256(audio.fsb); }, [&] { out.preview = previewWav(source.file(ownClip ? *clipFile : songFile), start, length); },
                                           [&] { out.cover = encodePng(squareImage(decodeImage(source.file(info.at(v4 ? "coverImageFilename" : "_coverImageFilename"))), 512)); }};
    inParallel(std::size(parts) + texts.size(), [&](size_t i) {
        if (i < std::size(parts)) return parts[i]();
        const size_t number = std::size(parts) + texts.size() - 1 - i;  // The last ones are the hardest charts, which take longest.
        texts[number] = bundleText(bundle, number);
    });
    e.id = bundle.id = "bsd_additive_" + sha256("orbeats-ps4-1" + song.fingerprint + music).substr(0, 24);
    out.bundle = buildBundle(bundle, texts);
    e.previewSeconds = std::min(float(double(out.preview.size() - 44) / 4 / 44100), float(full));

    e.title = listText(song.title), e.author = listText(song.author);
    inParallel(2, [&](size_t i) { i ? void(e.bundle = {uint32_t(out.bundle.size()), fnv1a(out.bundle)}) : void(e.sha256 = sha256(out.bundle)); });
    e.cover = {uint32_t(out.cover.size()), fnv1a(out.cover)};
    e.preview = {uint32_t(out.preview.size()), fnv1a(out.preview)};
    e.bpm = float(song.bpm), e.duration = float(full), e.stage = song.stage;
    if (song.presentation) {
        e.lufs = float(song.presentation->lufs), e.offset = float(song.presentation->offset);
        for (size_t d = 0; d < 5; ++d)
            for (size_t c = 0; c < 9; ++c)
                if (auto& color = song.presentation->palettes[d].colors[c]) e.palettes[d][c] = {float((*color)[0]), float((*color)[1]), float((*color)[2]), float((*color)[3])};
    }
    Value stored = parseJson(details.empty() ? "{}" : details);
    if (!made.changes.empty()) {
        Array changes(made.changes.begin(), made.changes.end());
        stored.set("orbeatsChanges", std::move(changes));
    }
    if (const Value& custom = info.get("_customData", EMPTY_OBJECT); custom.object())
        if (const std::string stage = trim(listText(custom.textOr("_customEnvironment", ""))); !stage.empty()) stored.set("orbeatsStage", stage);
    // For mods in the game: labels, contributors, warnings and wishes, which the song itself has no place for.
    Value own = songDetails(info, v4);
    out.icons = takeIcons(own, source);
    if (own.truthy() && writeJson(own).size() <= 256 << 10) stored.set("songcore", std::move(own));
    else out.icons.clear();
    out.details = writeJson(stored);
    out.score = scoreRecord(e, mapHash);
    encodeLibrary({e});  // Refuses anything the plugin could not list, before a file is written.
    return out;
}

static void deleteSongFiles(const std::string& id) {
    std::string media = BASE + "/" + id + "-media";
    for (const std::string& path : {BASE + "/" + id + ".bundle", BASE + "/" + id + "-score-source.bin", media + "/song-cover.png", media + "/preview.wav", media + "/map-info.json"})
        removeFile(path);
    for (size_t i = 0; i < MOST_ICONS; ++i) removeFile(media + "/" + iconName(i));
    removeFolder(media);
    forgetDetails(id);
}

void installSong(const Prepared& song, const std::string& replacesId) {
    const Entry& e = song.entry;
    std::vector<Entry> songs = loadLibrary();
    bool known = std::any_of(songs.begin(), songs.end(), [&](const Entry& s) { return s.id == e.id; });
    auto old = std::find_if(songs.begin(), songs.end(), [&](const Entry& s) { return s.id == (known ? e.id : replacesId); });
    if (old != songs.end()) *old = e;
    else songs.push_back(e);
    Bytes list = encodeLibrary(songs);
    if (!makeFolder(e.mediaFolder())) throw Refuse("The PS4 could not create a folder for the song.");
    try {
        replaceFile(e.bundlePath(), song.bundle);
        replaceFile(e.mediaFolder() + "/song-cover.png", song.cover);
        replaceFile(e.mediaFolder() + "/preview.wav", song.preview);
        for (size_t i = 0; i < MOST_ICONS; ++i)
            if (const std::string path = e.mediaFolder() + "/" + iconName(i); i < song.icons.size()) replaceFile(path, song.icons[i]);
            else removeFile(path);
        replaceFile(e.mediaFolder() + "/map-info.json", song.details);
        forgetDetails(e.id);
        replaceFile(BASE + "/" + e.id + "-score-source.bin", song.score);
        replaceFile(BASE + "/library.bin", list);  // Last, so the game never sees a half-installed song.
    } catch (...) {
        if (!known) deleteSongFiles(e.id);
        throw;
    }
    if (!replacesId.empty() && replacesId != e.id) deleteSongFiles(replacesId);
}

size_t removeSongs(const std::vector<std::string>& ids) {
    std::vector<Entry> songs = loadLibrary(), left;
    size_t freed = 0;
    for (const Entry& s : songs) {
        if (!contains(ids, s.id)) {
            left.push_back(s);
            continue;
        }
        freed += size_t(s.bundle.bytes) + s.cover.bytes + s.preview.bytes;
    }
    if (left.size() + ids.size() != songs.size()) throw Refuse("These songs are no longer installed.");
    replaceFile(BASE + "/library.bin", encodeLibrary(left));  // First, so the game never looks for a song that is gone.
    for (const std::string& id : ids) deleteSongFiles(id);
    return freed;
}

}  // namespace orb
