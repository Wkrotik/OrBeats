#include "check.h"

#include <include/folders.h>

#include <algorithm>

#include "importer.h"
#include "library.h"

namespace orb {

// `sure`: a slightly longer song would not change the result.
static Verdict convertSilently(const Files& files, double seconds, unsigned mods, const Bytes* song, bool* sure = nullptr) {
    try {
        MapSource source(files);
        SongAudio audio;
        if (song) audio = storeAudio(*song), audio.fsb.clear();
        else audio.frames = audio.samples = int64_t(seconds * 44100);
        Converted made = convertMap(source, std::move(audio), mods);
        if (sure) *sure = !made.endMatters;
        return {made.changes.empty() ? Fit::Full : Fit::Changes, made.changes};
    } catch (const Malformed& e) {
        return {Fit::No, {std::string("malformed map data: ") + e.what()}};
    } catch (const Refuse& e) {
        return {Fit::No, {e.what()}};
    }
}

Verdict checkFiles(const Files& files, int seconds, unsigned mods, const std::function<Bytes()>& song) {
    try {
        MapSource source(files);
        songFile(source);  // Missing music is a reason to refuse a map, too.
        if (source.isV4()) {  // This format writes down the exact length.
            const Value* name = source.info.get("audio", EMPTY_OBJECT).find("audioDataFilename");
            Value data = parseJson(source.file(name ? *name : NOTHING));
            double samples = data.get("songSampleCount").num(), rate = data.get("songFrequency").num();
            if (samples > 0 && rate > 0) return convertSilently(files, samples / rate, mods, nullptr);
        }
    } catch (const Malformed& e) {
        return {Fit::No, {std::string("malformed map data: ") + e.what()}};
    } catch (const Refuse& e) {
        return {Fit::No, {e.what()}};
    }
    // BeatSaver rounds to the nearest second.
    bool sure = false;
    Verdict shorter = convertSilently(files, std::max(0.1, seconds - 0.51), mods, nullptr, &sure);
    if (sure && seconds < 599) return shorter;  // The longest song that can be installed has 600.
    Verdict longer = convertSilently(files, seconds + 0.51, mods, nullptr);
    if (shorter.fit == longer.fit && shorter.notes == longer.notes) return longer;
    Bytes music = song();  // Something happens right at the end of the song.
    return convertSilently(files, 0, mods, &music);
}

// ---- Reading parts of a zip file ---------------------------------------------------------------------

namespace {
struct ZipEntry {
    std::string name, record;  // The record is its line in the zip's list of files.
    size_t from, to;           // Where it is in the zip.
};
constexpr const char* DAMAGED = "the map download is damaged";
}  // namespace

// A small zip with only these files, so the usual unpacking code and its checks do the rest.
static Files unpack(const std::vector<const ZipEntry*>& entries, const std::map<const ZipEntry*, Bytes>& data) {
    Bytes zip, list;
    for (const ZipEntry* e : entries) {
        Bytes record = e->record;
        uint32_t at = uint32_t(zip.size());
        memcpy(&record[42], &at, 4);
        zip += data.at(e), list += record;
    }
    uint32_t size = uint32_t(list.size()), at = uint32_t(zip.size());
    zip += list + "PK\5\6";
    putLe<uint32_t>(zip, 0);
    putLe(zip, uint16_t(entries.size())), putLe(zip, uint16_t(entries.size()));
    putLe(zip, size), putLe(zip, at), putLe<uint16_t>(zip, 0);
    return unzip(zip);
}

std::optional<Verdict> checkMap(Http& http, const MapCard& map, unsigned mods) {
    auto end = http.part(map.downloadUrl, "-65536", 65536);
    if (!end) return std::nullopt;
    size_t close = end->data.rfind("PK\5\6");
    if (close == end->data.npos) throw Refuse(DAMAGED);
    size_t count = readLe<uint16_t>(end->data, close + 10), listSize = readLe<uint32_t>(end->data, close + 12), listAt = readLe<uint32_t>(end->data, close + 16);
    if (listAt < end->from || listAt + listSize > end->from + close || count > 1000) throw Refuse(DAMAGED);  // Maps have few files.
    std::vector<ZipEntry> entries;
    for (size_t at = listAt - end->from; entries.size() < count;) {
        size_t name = readLe<uint16_t>(end->data, at + 28), size = 46 + name + readLe<uint16_t>(end->data, at + 30) + readLe<uint16_t>(end->data, at + 32);
        if (end->data.compare(at, 4, "PK\1\2") || at + size > close) throw Refuse(DAMAGED);
        entries.push_back({end->data.substr(at + 46, name), end->data.substr(at, size), readLe<uint32_t>(end->data, at + 42), listAt});
        at += size;
    }
    std::vector<ZipEntry*> sorted;
    for (ZipEntry& e : entries) sorted.push_back(&e);
    std::sort(sorted.begin(), sorted.end(), [](ZipEntry* a, ZipEntry* b) { return a->from < b->from; });
    for (size_t i = 0; i + 1 < sorted.size(); ++i) sorted[i]->to = sorted[i + 1]->from;

    // Every wanted file, with neighbours in one request.
    auto fetch = [&](const std::vector<const ZipEntry*>& wanted, size_t limit) {
        std::map<const ZipEntry*, Bytes> data;
        for (size_t i = 0; i < wanted.size();) {
            size_t last = i;
            while (last + 1 < wanted.size() && wanted[last + 1]->from < wanted[last]->to + 32768) ++last;
            size_t from = wanted[i]->from, to = wanted[last]->to;
            if (to <= from || to - from > limit) throw Refuse(DAMAGED);
            Bytes block;
            if (from >= end->from) {
                block = end->data.substr(from - end->from, to - from);
            } else {
                auto part = http.part(map.downloadUrl, format("%zu-%zu", from, to - 1), limit);
                if (!part) throw Refuse("The server does not offer parts of this file.");
                block = std::move(part->data);
            }
            for (; i <= last; ++i) data[wanted[i]] = block.substr(wanted[i]->from - from, wanted[i]->to - wanted[i]->from);
        }
        return unpack(wanted, data);
    };
    std::vector<const ZipEntry*> charts;
    for (ZipEntry* e : sorted)
        if (endsWith(lower(e->name), ".dat")) charts.push_back(e);
    if (charts.empty()) return Verdict{Fit::No, {"the download does not hold exactly one map"}};
    Files files = fetch(charts, 60'000'000);
    for (const ZipEntry& e : entries)
        if (!endsWith(e.name, "/")) files.emplace(e.name, "");  // Only their names are needed.
    try {
        files = openMap(std::move(files), map.hash);
    } catch (const Refuse& e) {
        return Verdict{Fit::No, {e.what()}};
    }
    return checkFiles(files, map.seconds, mods, [&] {
        MapSource source(files);
        const Value& name = source.isV4() ? source.info.at("audio").at("songFilename") : source.info.at("_songFilename");
        for (const ZipEntry& e : entries)
            if (std::string base = "/" + lower(e.name); endsWith(base, "/" + lower(name.str()))) return fetch({&e}, 100'000'000).begin()->second;
        throw Refuse(DAMAGED);
    });
}

// ---- Known results -----------------------------------------------------------------------------------

static const std::string STORE = ORB_HOME "/checked-maps.json";

void Verdicts::load() {
    try {
        auto raw = platform::readFile(STORE, 8 << 20);
        if (!raw) return;
        Value all = parseJson(*raw);
        if (!all.get("app", NOTHING).is(APP_VERSION) || !all.get("mods", NOTHING).is(int64_t(mods))) return;  // Another version may convert maps differently.
        for (const Value& row : all.at("maps").items()) {
            Verdict v{Fit(row.at("fit").whole()), {}};
            for (const Value& note : row.get("notes", EMPTY_LIST).items()) v.notes.push_back(note.str());
            if (v.fit > Fit::Unknown && v.fit <= Fit::No) add(row.at("map").str(), std::move(v));
        }
    } catch (const std::exception& e) {
        platform::log(std::string("the list of checked maps was not used: ") + e.what());
    }
}
void Verdicts::save() const {
    Array maps;
    for (const std::string& hash : order) {
        const Verdict& v = known.at(hash);
        Value row(Object{{"map", hash}, {"fit", int(v.fit)}});
        if (!v.notes.empty()) row.set("notes", Array(v.notes.begin(), v.notes.end()));
        maps.push_back(std::move(row));
    }
    platform::makeFolder(ORB_HOME);
    try {
        replaceFile(STORE, writeJson(Object{{"app", APP_VERSION}, {"mods", int64_t(mods)}, {"maps", std::move(maps)}}));
    } catch (const Refuse& e) {
        platform::log(e.what());  // They are checked again next time.
    }
}
const Verdict* Verdicts::find(const std::string& mapHash) const {
    auto found = known.find(mapHash);
    return found == known.end() ? nullptr : &found->second;
}
void Verdicts::add(const std::string& mapHash, Verdict verdict) {
    if (known.insert_or_assign(mapHash, std::move(verdict)).second) order.push_back(mapHash);
    if (order.size() > 3000) known.erase(order.front()), order.erase(order.begin());
}

}  // namespace orb
