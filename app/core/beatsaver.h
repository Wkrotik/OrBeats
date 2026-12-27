// BeatSaver search and downloads.
#pragma once
#include "http.h"

namespace orb {

struct MapCard {
    std::string id, title, artist, mapper, hash, downloadUrl, coverUrl;
    double bpm = 0, rating = 0;
    int seconds = 0, upvotes = 0, downvotes = 0;
    std::vector<std::string> charts;  // chartLabel(), in BeatSaver's order.
    std::vector<std::string> mods;    // Names of mods that the map asks for.
    bool playable = false;            // At least one chart does not depend on mods.
    bool playableWithMods = false;    // The same with the mods that the plugin has.
    Bytes details;                    // The full reply, stored next to an installed song.
};
MapCard parseCard(const Value& map);
std::string chartLabel(const std::string& mode, const std::string& difficulty);  // "Expert+", "One Saber Hard"

struct Search {
    std::string text;
    int sort = 0;  // Index into SORTS.
    bool operator==(const Search& o) const { return text == o.text && sort == o.sort; }
};
struct SortName {
    const char *label, *key;
};
inline constexpr SortName SORTS[] = {{"Top rated", "Rating"}, {"Latest", "Latest"}, {"Curated", "Curated"}, {"Best match", "Relevance"}};

std::vector<MapCard> search(Http& http, const Search& query, int page);  // Empty after the last page. Unplayable maps are included.
std::optional<MapCard> mapByKey(Http& http, const std::string& text);  // When the text is a BeatSaver key such as "1a0ba".
Files download(Http& http, const MapCard& map, const Http::Progress& progress);  // Unpacked and checked against its hash.
Files openMap(Files all, const std::string& hash);  // The same checks for files that are already unpacked.
std::string mapHash(const Files& files);

}  // namespace orb
