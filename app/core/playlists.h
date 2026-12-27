// The packs beside "All songs" in the game: the player's playlists, the newest songs and music styles.
#pragma once
#include <functional>

#include "library.h"

namespace orb {

struct Playlist {
    std::string name;
    std::vector<std::string> maps;  // BeatSaver keys, so an updated map stays in its playlists. In the order they were added.
};
inline constexpr size_t MAX_PLAYLISTS = 12, MAX_PACKS = 24;

std::vector<Playlist> loadPlaylists();  // A missing or damaged file means none.
void savePlaylists(const std::vector<Playlist>& lists);
std::string playlistName(const std::string& typed);  // What is left of a typed name. May be empty.

struct Pack {
    std::string id, name;
    std::vector<const Installed*> songs;
    bool own = false;  // A playlist.
};
// Playlists first. If `automatic`, then "Recently added" and the styles with the most songs. `songs` has the oldest song first, as in the library.
std::vector<Pack> choosePacks(const std::vector<Installed>& songs, const std::vector<Playlist>& lists, bool automatic);

// Writes them for the plugin. `draw` makes the picture of a pack, 512 x 512 as PNG, and is only called when it is missing or has changed.
void writePacks(const std::vector<Pack>& packs, const std::function<Bytes(const Pack&)>& draw);

}  // namespace orb
