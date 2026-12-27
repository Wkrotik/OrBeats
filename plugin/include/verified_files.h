// Remembers which song files were already read and found to be right, so that the game does not have to wait for hundreds of megabytes on
// every start. A file counts as unchanged while its size and its times of change are the same; otherwise it is read and checked again.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace BsdAdditive {

struct FileStamp {
    uint64_t name;  // FNV-1a of the path.
    uint64_t size, fnv;
    int64_t modified, changed;  // Nanoseconds.
    bool operator==(const FileStamp& o) const {
        return name == o.name && size == o.size && fnv == o.fnv && modified == o.modified && changed == o.changed;
    }
};

struct VerifiedFiles {
    static const size_t kMost = 256;  // Three files for each of 64 songs, and the pictures of the playlists.
    FileStamp known[kMost], seen[kMost];
    size_t known_count = 0, seen_count = 0;
    bool changed = false;  // Something was checked anew, so the list on the disk is out of date.

    bool contains(const FileStamp& stamp) const {
        for (size_t i = 0; i < known_count; ++i)
            if (known[i] == stamp) return true;
        return false;
    }
    void remember(const FileStamp& stamp, bool was_known) {
        if (seen_count < kMost) seen[seen_count++] = stamp;
        changed |= !was_known;
    }

    // The file is "ORBSEEN1", then the stamps, then the FNV-1a of all that.
    static const size_t kMostBytes = 8 + kMost * sizeof(FileStamp) + 8;
    static uint64_t digest(const unsigned char* bytes, size_t size) {
        uint64_t hash = UINT64_C(14695981039346656037);
        for (size_t i = 0; i < size; ++i) hash = (hash ^ bytes[i]) * UINT64_C(1099511628211);
        return hash;
    }
    void read(const unsigned char* bytes, size_t size) {
        known_count = 0;
        if (size < 16 || size > kMostBytes || (size - 16) % sizeof(FileStamp) || memcmp(bytes, "ORBSEEN1", 8)) return;
        uint64_t expected;
        memcpy(&expected, bytes + size - 8, 8);
        if (digest(bytes, size - 8) != expected) return;
        known_count = (size - 16) / sizeof(FileStamp);
        memcpy((void*)known, bytes + 8, size - 16);
    }
    size_t write(unsigned char* out) const {  // Into kMostBytes. Returns the size.
        const size_t size = 8 + seen_count * sizeof(FileStamp);
        memcpy(out, "ORBSEEN1", 8);
        memcpy(out + 8, (const void*)seen, size - 8);
        const uint64_t hash = digest(out, size);
        memcpy(out + size, &hash, 8);
        return size + 8;
    }
};
static_assert(sizeof(FileStamp) == 40, "no gaps in the file");

}  // namespace BsdAdditive
