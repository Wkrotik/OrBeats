// Writes a song as a Unity asset bundle, the format in which Beat Saber stores its own songs.
#pragma once
#include "util.h"

namespace orb {

struct BundleLevel {
    int mode, difficulty;  // Indices into MODES and DIFFS.
    const Value *chart, *light;
    bool ordered = false;  // The chart keeps the order of its parts. The plugin looks for the mods at the start.
};
struct BundleSong {
    std::string id;       // bsd_additive_ + 24 hexadecimal digits.
    std::string cabSeed;  // Any text that is unique to the contents.
    const Bytes* fsb;
    int rate;
    int64_t frames;
    bool vorbis;
    const Value* audioData;
    std::vector<BundleLevel> levels;  // Sorted by mode, then difficulty.
};
// The compressed texts in it: the tempo, then the chart and the lights of each level. They take most of the time, can be made at the same time, and
// don't depend on `id`.
inline size_t textsIn(const BundleSong& song) { return 1 + 2 * song.levels.size(); }
Bytes bundleText(const BundleSong& song, size_t number);
Bytes buildBundle(const BundleSong& song, const std::vector<Bytes>& texts);

}  // namespace orb
