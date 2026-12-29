#include "game_files.h"

#include "map_stages.h"
#include "pack_cover.h"
#include "platform.h"
#include "playlists.h"
#include "settings.h"

namespace orb {

static void updatePacks() {
    try {
        const std::vector<Installed> songs = loadInstalled();
        std::unique_ptr<Font> bold;  // Opened when the first picture is needed.
        writePacks(choosePacks(songs, loadPlaylists(songs), loadSettings().automaticPacks), [&](const Pack& pack) {
            if (!bold) bold = std::make_unique<Font>(platform::readFile(platform::resource("archivo-bold.ttf"), 16 << 20).value_or(""));
            std::vector<Bytes> covers;
            for (const Installed* song : pack.songs) {
                if (covers.size() == 4) break;
                if (auto file = platform::readFile(song->entry.mediaFolder() + "/song-cover.png", 8 << 20)) covers.push_back(std::move(*file));
            }
            return packCover(*bold, pack.name, covers);
        });
    } catch (const std::exception& e) {
        platform::log(std::string("the packs were not updated: ") + e.what());
    }
}

void updateGame() { updatePacks(), updateMapStages(); }

}  // namespace orb
