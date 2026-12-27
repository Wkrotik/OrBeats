#include "pack_cover.h"

#include <algorithm>

#include "platform.h"
#include "playlists.h"
#include "settings.h"

namespace orb {

Bytes packCover(Font& bold, const std::string& name, const std::vector<Bytes>& covers) {
    constexpr int SIZE = 512, PAD = 34;
    constexpr Color INK = 0xFFFFFFFF, BACK = 0xFF151517;
    std::vector<Picture> tiles;
    const bool four = covers.size() >= 4;
    for (const Bytes& cover : covers) {
        if (tiles.size() == (four ? 4u : 1u)) break;
        try {
            tiles.push_back(toPicture(squareImage(decodeImage(cover), four ? SIZE / 2 : SIZE)));
        } catch (const Refuse&) {
        }
    }
    Canvas c;
    c.clip = {0, 0, SIZE, SIZE};
    c.fill(c.clip, BACK);
    for (size_t i = 0; i < tiles.size(); ++i) c.picture(tiles[i], int(i % 2) * SIZE / 2, int(i / 2) * SIZE / 2);
    // Dark enough at the bottom for white letters on any cover.
    for (int y = 0; y < SIZE; ++y) c.fill({0, y, SIZE, 1}, Color(std::clamp(40 + (y - 130) * 190 / 260, 40, 230)) << 24);
    int size = 74;
    std::vector<std::string> lines;
    for (;; size -= 6) {  // The largest letters that show the whole name on three lines.
        lines = Canvas::wrap(bold, size, name, SIZE - 2 * PAD);
        bool fits = lines.size() <= 3;
        for (const std::string& line : lines) fits = fits && Canvas::measure(bold, size, line) <= SIZE - 2 * PAD;
        if (fits || size <= 44) break;
    }
    if (lines.size() > 3) lines.resize(3);
    int y = SIZE - PAD - 34 - int(lines.size() - 1) * (size + 4);
    for (const std::string& line : lines) c.text(bold, size, PAD, y, line, INK, SIZE - 2 * PAD), y += size + 4;
    // The game's two colours, as in the logo.
    c.fill({PAD, SIZE - 30, 90, 9}, 0xFFFF4B5C, 4), c.fill({PAD + 100, SIZE - 30, 90, 9}, 0xFF2E8BFF, 4);
    Image out;
    out.width = out.height = SIZE;
    out.rgb.resize(size_t(SIZE) * SIZE * 3);
    for (int row = 0; row < SIZE; ++row)
        for (int x = 0; x < SIZE; ++x) {
            const uint32_t p = c.pixels[size_t(row) * Canvas::W + size_t(x)];
            uint8_t* to = &out.rgb[(size_t(row) * SIZE + size_t(x)) * 3];
            to[0] = uint8_t(p >> 16), to[1] = uint8_t(p >> 8), to[2] = uint8_t(p);
        }
    return encodePng(out);
}

void updatePacks() {
    try {
        const std::vector<Installed> songs = loadInstalled();
        std::unique_ptr<Font> bold;  // Opened when the first picture is needed.
        writePacks(choosePacks(songs, loadPlaylists(), loadSettings().automaticPacks), [&](const Pack& pack) {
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

}  // namespace orb
