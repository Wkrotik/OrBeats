// BeatSaver search and downloads.
#pragma once
#include "http.h"

namespace orb {

inline constexpr unsigned NO_MOD = 1u << 31;
struct MapCard {
    std::string id, title, artist, mapper, hash, downloadUrl, coverUrl;
    std::string previewUrl;           // A few seconds of the song: MP3, or our own WAV once it is installed.
    double bpm = 0, rating = 0;
    int seconds = 0, upvotes = 0, downvotes = 0;
    std::vector<std::string> charts;  // chartLabel(), in BeatSaver's order.
    std::vector<std::string> mods;    // Names of mods that the map asks for.
    std::vector<unsigned> needs;      // Per chart: bits of map_mods.h, or NO_MOD when it can't be played on the PS4 at all.
    Bytes details;                    // The full reply, stored next to an installed song.
};
// What has to be installed first: 0 when at least one chart can be played, NO_MOD when nothing helps.
unsigned missingMods(const MapCard& card, unsigned installed);
MapCard parseCard(const Value& map, bool withDetails = true);
std::string chartLabel(const std::string& mode, const std::string& difficulty);  // "Expert+", "One Saber Hard"

struct Search {
    std::string text;
    int sort = 0;  // Index into SORTS.
    int filter = 0;  // Index into SEARCH_FILTERS and Quest SongDownloader's query suffixes.
    bool operator==(const Search& o) const { return text == o.text && sort == o.sort && filter == o.filter; }
};
inline constexpr const char* SEARCH_FILTERS[] = {"All maps", "Ranked", "Mapping Extensions", "Noodle Extensions", "Chroma"};
struct SortName {
    const char *label, *key;
};
inline constexpr SortName SORTS[] = {{"Top rated", "Rating"}, {"Latest", "Latest"}, {"Curated", "Curated"}, {"Best match", "Relevance"}};
inline constexpr int BEST_MATCH = 3;  // Needs words.

std::vector<MapCard> search(Http& http, const Search& query, int page);  // Empty after the last page. Unplayable maps are included.
std::optional<MapCard> mapByKey(Http& http, const std::string& text);  // When the text is a BeatSaver key such as "1a0ba".

// Playlists that people made on BeatSaver.
struct ListCard {
    std::string id, name, owner, coverUrl;
    int maps = -1;  // Not always known.
};
std::vector<ListCard> searchLists(Http& http, const std::string& text, int page, bool& last);
std::vector<MapCard> listMaps(Http& http, const std::string& id, int page, bool& last);  // 500 on a page. Maps that were deleted are left out.

Files download(Http& http, const MapCard& map, const Http::Progress& progress);  // Unpacked and checked against its hash.
Files openMap(Files all, const std::string& hash);  // The same checks for files that are already unpacked.
std::string mapHash(const Files& files);

}  // namespace orb
