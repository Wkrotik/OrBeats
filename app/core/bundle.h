// Unity asset bundles: reads the game's own song file and writes a new song in the same layout.
#pragma once
#include "util.h"

namespace orb {

struct BundleLevel {
    int mode, difficulty;  // Indices into MODES and DIFFS.
    Value chart, light;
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
Bytes buildBundle(const Bytes& templateBundle, const BundleSong& song);

// Checks a song file copied from the game and returns a small, uncompressed template without its music.
Bytes slimTemplate(const Bytes& stockBundle);

// Raw decompressors, exposed for tests.
Bytes unpackLz4(std::string_view data, size_t size);
Bytes unpackLzma(std::string_view data, size_t size);

}  // namespace orb
