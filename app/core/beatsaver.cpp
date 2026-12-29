#include "beatsaver.h"

#include <algorithm>

#include "importer.h"
#include "quest_catalog.h"

namespace orb {

static std::string text(const Value* v) { return v && v->text() ? v->str() : ""; }
static double number(const Value* v) { return v && v->finite() ? v->num() : 0; }

std::string chartLabel(const std::string& mode, const std::string& difficulty) {
    static const std::pair<const char*, const char*> NAMES[] = {{"Standard", ""}, {"OneSaber", "One Saber "}, {"NoArrows", "No Arrows "}, {"90Degree", "90° "}, {"360Degree", "360° "}, {"Lawless", "Lawless "}, {"Lightshow", "Lightshow "}};
    std::string prefix = mode + " ";
    for (auto [name, label] : NAMES)
        if (mode == name) prefix = label;
    return prefix + (difficulty == "ExpertPlus" ? "Expert+" : difficulty);
}

MapCard parseCard(const Value& map, bool withDetails) {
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
    c.coverUrl = text(version.find("coverURL")), c.previewUrl = text(version.find("previewURL"));
    c.bpm = number(meta.find("bpm")), c.seconds = int(number(meta.find("duration")));
    c.rating = number(stats.find("score")), c.upvotes = int(number(stats.find("upvotes"))), c.downvotes = int(number(stats.find("downvotes")));
    for (const Value& d : version.get("diffs", EMPTY_LIST).items()) {
        c.charts.push_back(chartLabel(text(d.find("characteristic")), text(d.find("difficulty"))));
        c.needs.push_back(d.on("vivify") ? NO_MOD : (d.on("ne") ? 1u : 0u) | (d.on("me") ? 2u : 0u));
        static const std::pair<const char*, const char*> MODS[] = {{"ne", "Noodle Extensions"}, {"me", "Mapping Extensions"}, {"vivify", "Vivify"}, {"chroma", "Chroma"}, {"cinema", "Cinema"}};
        for (auto [key, name] : MODS)
            if (d.on(key) && !contains(c.mods, std::string(name))) c.mods.push_back(name);
    }
    if (withDetails) c.details = writeJson(map);
    return c;
}

unsigned missingMods(const MapCard& card, unsigned installed) {
    unsigned best = NO_MOD;
    for (unsigned needs : card.needs) best = std::min(best, needs & ~installed);  // The fewest, and one mod rather than two.
    return best;
}

std::vector<MapCard> search(Http& http, const Search& query, int page) {
    static_assert(std::size(SEARCH_FILTERS) == std::size(quest::searchFilters));
    if (size_t(query.sort) >= std::size(SORTS) || size_t(query.filter) >= std::size(SEARCH_FILTERS)) throw Refuse("Unknown search option");
    // "Best match" without words would be an arbitrary order.
    const char* order = query.text.empty() && query.sort == BEST_MATCH ? "Rating" : SORTS[query.sort].key;
    Value reply = parseJson(http.get(format("https://api.beatsaver.com/search/text/%d?q=%s&sortOrder=%s%s", page,
                                            urlEncode(query.text).c_str(), order, quest::searchFilters[query.filter]), 8 << 20));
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

std::vector<ListCard> searchLists(Http& http, const std::string& words, int page, bool& last) {
    // Without words, every other order starts with whatever was made last: mostly empty and private ones.
    Value reply = parseJson(http.get(format("https://api.beatsaver.com/playlists/search/%d?q=%s&order=%s", page, urlEncode(words).c_str(), words.empty() ? "Curated" : "Relevance"), 8 << 20));
    const Array& docs = reply.at("docs").items();
    last = docs.empty();
    std::vector<ListCard> out;
    for (const Value& list : docs) {
        try {
            ListCard c;
            c.id = std::to_string(list.at("playlistId").whole());
            for (char letter : text(list.find("name"))) c.name += uint8_t(letter) < 32 ? ' ' : letter;
            c.name = trim(c.name);
            if (c.name.empty()) c.name = "Playlist " + c.id;
            c.owner = text(list.get("owner", EMPTY_OBJECT).find("name"));
            c.coverUrl = text(list.find("playlistImage"));
            if (const Value* count = list.get("stats", EMPTY_OBJECT).find("totalMaps"); count && count->integer()) c.maps = int(count->whole());
            if (c.maps) out.push_back(std::move(c));
        } catch (const Refuse&) {
        }
    }
    return out;
}

std::vector<MapCard> listMaps(Http& http, const std::string& id, int page, bool& last) {
    Value reply = parseJson(http.get("https://api.beatsaver.com/playlists/id/" + id + "/" + std::to_string(page), 24 << 20));
    const Array& rows = reply.at("maps").items();
    last = rows.empty();
    std::vector<MapCard> out;
    for (const Value& row : rows) {
        try {
            out.push_back(parseCard(row.at("map")));
        } catch (const Refuse&) {
        }
    }
    return out;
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
