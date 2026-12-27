// Writes a song as a Unity asset bundle, the format in which Beat Saber stores its own songs.
#pragma once
#include "util.h"

namespace orb {

struct BundleLevel {
    int mode, difficulty;  // Indices into MODES and DIFFS.
    Value chart, light;
    bool ordered = false;  // The chart keeps the order of its parts. The plugin looks for the mods at the start.
};
struct BundleSong {
    std::string id;       // bsd_additive_ + 24 hexadecimal digits.
    std::string cabSeed;  // Any text that is unique to the contents.
    const Bytes* fsb;
    int rate;
    int64_t frames;
    bool vorbis;
    Value audioData;
    std::vector<BundleLevel> levels;  // Sorted by mode, then difficulty.
};
Bytes buildBundle(const BundleSong& song);

}  // namespace orb
