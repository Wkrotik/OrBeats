// The packs beside "All songs" in the game: the player's playlists, the newest songs and music styles.
#pragma once
#include <functional>

#include "library.h"

namespace orb {

// A .bplist file, as PlaylistCore has them on Quest. The mod PlaylistManager shows and changes the same files in the game.
struct Playlist {
    std::string name;
    std::vector<std::string> maps;  // As in playlistRef(). Also the ones that are not installed. In the order they were added.
    std::string file;               // Its path. Empty for a new one.
};
inline constexpr size_t MAX_PLAYLISTS = 64, MAX_PACKS = 24;

// What stands for a song in a playlist: its BeatSaver key, so an updated map stays in its playlists; or else its hash or its ID.
std::string playlistRef(const Installed& song);
// Damaged files are left alone, and so is a second one with the same name.
std::vector<Playlist> loadPlaylists(const std::vector<Installed>& songs);
// Changes only what is different, and keeps everything in the files that OrBeats does not know. A list that is missing in `lists` is deleted.
void savePlaylists(const std::vector<Playlist>& lists, const std::vector<Installed>& songs);
std::string playlistName(const std::string& typed);  // What is left of a typed name. May be empty.

struct Pack {
    std::string id, name;
    std::vector<const Installed*> songs;
    std::string file;  // Of a playlist. Empty for the automatic ones.
    bool own() const { return !file.empty(); }
};
// Playlists first. If `automatic`, then "Recently added" and the styles with the most songs. `songs` has the oldest song first, as in the library.
std::vector<Pack> choosePacks(const std::vector<Installed>& songs, const std::vector<Playlist>& lists, bool automatic);

// Writes the automatic ones for SongCore, and the pictures of playlists that have none of their own into their files.
// `draw` makes the picture of a pack, 512 x 512 as PNG, and is only called when it is missing or has changed.
void writePacks(const std::vector<Pack>& packs, const std::function<Bytes(const Pack&)>& draw);

}  // namespace orb
