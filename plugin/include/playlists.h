// The packs beside "All songs": playlists, the newest songs and music styles. The app chooses them and writes packs.bin; the plugin only shows them.
//
//   "ORBPACK1", size and FNV-1a of the rest, number of packs, then for each pack:
//   its ID, its name, size and FNV-1a of its picture (packs/<ID>.png), number of songs, the songs' IDs
//
// Numbers are little-endian and texts have their length in front, as in library.bin.
#pragma once
#include "additive_local_content.h"
#include "additive_runtime_library.h"

namespace BsdAdditive {

static const char kPacksPath[] = "/data/GoldHEN/AFR/CUSA12878/additive/packs.bin";
static const size_t kPacksMaxBytes = 131072;

struct Playlists {
    size_t count = 0;
    ExtraPack packs[kMaxExtraPacks];
    char ids[kMaxExtraPacks][24], names[kMaxExtraPacks][129], paths[kMaxExtraPacks][96];
    MenuFileSpec pictures[kMaxExtraPacks];
    uint8_t songs[kMaxExtraPacks][kMaxGeneratedLevels];
};

// Songs that are not installed any more are left out, and so is a pack without songs. False when the file is damaged; there are no packs then.
inline bool decode_playlists(Playlists& out, const RuntimeLibrary& library, const unsigned char* bytes, size_t size) {
    out.count = 0;
    if (size < 24 || size > kPacksMaxBytes || memcmp(bytes, "ORBPACK1", 8)) return false;
    LibraryReader r = {bytes + 8, size - 8, true};
    const uint32_t length = r.u32();
    const uint64_t digest = r.u64();
    if (length != r.n || probe_fnv_update(UINT64_C(14695981039346656037), r.p, r.n) != digest) return false;
    const uint32_t packs = r.u32();
    if (packs > kMaxExtraPacks) return false;
    size_t count = 0;
    for (uint32_t i = 0; i < packs; ++i) {
        ExtraPack& pack = out.packs[count];
        if (!r.text(out.ids[count], sizeof out.ids[count]) || !own_pack_id(out.ids[count]) || !r.text(out.names[count], sizeof out.names[count])) return false;
        for (size_t j = 0; j < count; ++j)
            if (!strcmp(out.ids[j], out.ids[count])) return false;
        snprintf(out.paths[count], sizeof out.paths[count], "/data/GoldHEN/AFR/CUSA12878/additive/packs/%s.png", out.ids[count]);
        const uint32_t picture_bytes = r.u32();
        out.pictures[count] = {out.paths[count], picture_bytes, r.u64()};
        pack = {out.ids[count], out.names[count], NULL, out.songs[count], 0};
        const uint32_t songs = r.u32();
        if (!r.ok || songs > kMaxGeneratedLevels) return false;
        for (uint32_t j = 0; j < songs; ++j) {
            char id[81];
            if (!r.text(id, sizeof id)) return false;
            for (size_t k = 0; k < library.count; ++k) {
                if (strcmp(library.songs[k].id, id)) continue;
                bool twice = false;
                for (size_t n = 0; n < pack.count; ++n) twice |= out.songs[count][n] == k;
                if (!twice) out.songs[count][pack.count++] = (uint8_t)k;
            }
        }
        if (pack.count) ++count;
    }
    if (!r.ok || r.n) return false;
    out.count = count;
    return true;
}

}  // namespace BsdAdditive
