// What the plugin reads besides the songs themselves.
#pragma once

namespace orb {

// Brings the packs and the stages of maps up to date with the songs, the playlists and the settings. Problems only go to the log. Not for the UI thread.
void updateGame();

}  // namespace orb
