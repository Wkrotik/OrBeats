// The picture of a playlist in the game: the covers of its first songs with its name on top.
#pragma once
#include "canvas.h"

namespace orb {

Bytes packCover(Font& bold, const std::string& name, const std::vector<Bytes>& covers);  // PNG, 512 x 512. Damaged covers are left out.

// Brings the packs in the game up to date with the songs, the playlists and the settings. Problems only go to the log. Not for the UI thread.
void updatePacks();

}  // namespace orb
