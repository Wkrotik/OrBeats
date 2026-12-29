// The installed songs: the plugin's library file and the files next to it.
#pragma once
#include "rules.h"
#include "beatsaver.h"
#include "bundle.h"
#include "home.h"
#include "importer.h"

namespace orb {

inline const std::string BASE = ORB_SONGS;
inline constexpr size_t MAX_SONGS = 500, MAX_LIST_BYTES = 1 << 20;  // As in the plugin.

struct FileCheck {
    uint32_t bytes = 0;
    uint64_t fnv = 0;
};
struct Stats {
    uint32_t notes = 0, bombs = 0, walls = 0;
    float njs = 0, offset = 0;
};
struct ModeStats {
    uint32_t mask = 0;
    std::array<Stats, 5> rows{};
};
struct Entry {
    std::string id, title, author, sha256, stage;  // An empty stage is the standard one.
    FileCheck bundle, cover, preview;
    float bpm = 0, duration = 0, previewSeconds = 0;
    std::array<ModeStats, MODE_COUNT> modes{};  // Standard first.
    float lufs = -14, offset = 0;
    uint32_t mods = 0;  // Of all its charts: 1 Noodle Extensions, 2 Mapping Extensions, 4 Chroma. The plugin leaves the song out without them.
    std::array<std::array<std::optional<std::array<float, 4>>, 9>, 5> palettes{};

    std::string bundlePath() const { return BASE + "/" + id + ".bundle"; }
    std::string mediaFolder() const { return BASE + "/" + id + "-media"; }
    bool hasPalettes() const;
};
Bytes encodeLibrary(const std::vector<Entry>& songs);
std::vector<Entry> decodeLibrary(const Bytes& data);
Bytes scoreRecord(const Entry& song, const std::string& mapHash);

struct Installed {
    Entry entry;
    std::string mapId, mapHash;        // Empty for songs that did not come from BeatSaver.
    std::string mapper;
    std::vector<std::string> changes;  // What was changed to install it.
    std::string stage;                 // The name of the custom stage that the map asks for, or empty.
    std::vector<std::string> tags;     // BeatSaver's, such as "rock".
    MapCard card;                      // For the app's pages, with the files on this PS4. Has no `details`.
};

// Everything here reads and writes through platform.h. Failed writes leave the previous library in place.
void replaceFile(const std::string& path, const Bytes& data);  // Staged, read back, then renamed.
std::vector<Entry> loadLibrary();
std::vector<Installed> loadInstalled();  // Reads the files next to each song only once.

struct Prepared {
    Entry entry;
    Bytes bundle, cover, preview, details, score;
    std::vector<Bytes> icons;  // Of its modes and mappers: icon-0.png and so on, as `details` calls them.
};
Prepared prepareSong(const Files& files, const Converted& made, const Bytes& details, const std::string& mapHash);
void installSong(const Prepared& song, const std::string& replacesId);  // replacesId: an older version of the same map, or empty.
size_t removeSongs(const std::vector<std::string>& ids);                // All or none. Returns how many bytes became free.

}  // namespace orb
