#include "beatsaver.h"

#include <algorithm>

#include "importer.h"

namespace orb {

static std::string text(const Value* v) { return v && v->text() ? v->str() : ""; }
static double number(const Value* v) { return v && v->finite() ? v->num() : 0; }

std::string chartLabel(const std::string& mode, const std::string& difficulty) {
    static const std::pair<const char*, const char*> NAMES[] = {{"Standard", ""}, {"OneSaber", "One Saber "}, {"NoArrows", "No Arrows "}, {"90Degree", "90° "}, {"360Degree", "360° "}};
    std::string prefix = mode + " ";
    for (auto [name, label] : NAMES)
        if (mode == name) prefix = label;
    return prefix + (difficulty == "ExpertPlus" ? "Expert+" : difficulty);
}

MapCard parseCard(const Value& map) {
    MapCard c;
    const Value &meta = map.at("metadata"), &stats = map.get("stats", EMPTY_OBJECT);
    const Array& versions = map.at("versions").items();
    if (versions.empty()) throw Refuse("this map has no published version");
    const Value& version = versions[0];
    c.id = map.at("id").str();
    c.hash = lower(version.at("hash").str());
    auto hex = [](const std::string& s) { return s.find_first_not_of("0123456789abcdef") == s.npos; };
    if (c.id.empty() || c.id.size() > 12 || !hex(c.id) || c.hash.size() != 40 || !hex(c.hash)) throw Refuse("unexpected map details");
    c.title = text(meta.find("songName"));
    if (c.title.empty()) c.title = text(map.find("name"));
    if (std::string sub = text(meta.find("songSubName")); !sub.empty()) c.title += " " + sub;
    c.artist = text(meta.find("songAuthorName"));
    c.mapper = text(meta.find("levelAuthorName"));
    if (c.mapper.empty()) c.mapper = text(map.get("uploader", EMPTY_OBJECT).find("name"));
    c.downloadUrl = version.at("downloadURL").str();
    c.coverUrl = text(version.find("coverURL"));
    c.bpm = number(meta.find("bpm")), c.seconds = int(number(meta.find("duration")));
    c.rating = number(stats.find("score")), c.upvotes = int(number(stats.find("upvotes"))), c.downvotes = int(number(stats.find("downvotes")));
    for (const Value& d : version.get("diffs", EMPTY_LIST).items()) {
        c.charts.push_back(chartLabel(text(d.find("characteristic")), text(d.find("difficulty"))));
        if (!d.on("ne") && !d.on("me") && !d.on("vivify")) c.playable = true;
        if (!d.on("vivify")) c.playableWithMods = true;
        static const std::pair<const char*, const char*> MODS[] = {{"ne", "Noodle Extensions"}, {"me", "Mapping Extensions"}, {"vivify", "Vivify"}, {"chroma", "Chroma"}, {"cinema", "Cinema"}};
        for (auto [key, name] : MODS)
            if (d.on(key) && !contains(c.mods, std::string(name))) c.mods.push_back(name);
    }
    c.details = writeJson(map);
    return c;
}

std::vector<MapCard> search(Http& http, const Search& query, int page) {
    // "Best match" without words would be an arbitrary order.
    const char* order = query.text.empty() && query.sort == 3 ? "Rating" : SORTS[query.sort].key;
    Value reply = parseJson(http.get(format("https://api.beatsaver.com/search/text/%d?q=%s&sortOrder=%s", page,
                                            urlEncode(query.text).c_str(), order), 8 << 20));
    std::vector<MapCard> out;
    for (const Value& map : reply.at("docs").items()) {
        try {
            out.push_back(parseCard(map));
        } catch (const Refuse&) {  // One odd entry must not hide the others.
        }
    }
    return out;
}

std::optional<MapCard> mapByKey(Http& http, const std::string& text) {
    std::string key = lower(text);
    // Words such as "cafe" are searched as words only.
    if (key.empty() || key.size() > 6 || key.find_first_not_of("0123456789abcdef") != key.npos || key.find_first_of("0123456789") == key.npos) return std::nullopt;
    try {
        return parseCard(parseJson(http.get("https://api.beatsaver.com/maps/id/" + key, 2'000'000)));
    } catch (const Cancelled&) {
        throw;
    } catch (const Refuse&) {  // No map has this key.
        return std::nullopt;
    }
}

std::string mapHash(const Files& files) {
    Sha1 hash;
    for (auto& [name, data] : files)
        if (lower(name) == "info.dat") hash.add(data);
    MapSource source(files);
    for (const std::string& name : source.chartNames()) hash.add(source.file(name));
    return hash.hex();
}

Files download(Http& http, const MapCard& map, const Http::Progress& progress) {
    return openMap(unzip(http.get(map.downloadUrl, 100'000'000, progress)), map.hash);
}
Files openMap(Files all, const std::string& mapHashWanted) {
    Files files;
    // Some archives keep the map in a folder.
    std::string folder;
    int infos = 0;
    for (auto& [name, data] : all)
        if (std::string base = lower(name); base == "info.dat" || endsWith(base, "/info.dat")) folder = name.substr(0, name.size() - 8), ++infos;
    if (infos != 1) throw Refuse("the download does not hold exactly one map");
    for (auto& [name, data] : all)
        if (startsWith(name, folder)) files.emplace(name.substr(folder.size()), std::move(data));
    std::string hash;
    try {
        hash = mapHash(files);
    } catch (const Malformed& e) {
        throw Refuse(std::string("malformed map data: ") + e.what());
    }
    if (hash != mapHashWanted) throw Refuse("the download does not match BeatSaver's checksum");
    return files;
}

}  // namespace orb
