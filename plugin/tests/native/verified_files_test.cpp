// The list of files that were already checked: kept as written, and never believed when damaged.
#include "verified_files.h"
#include <assert.h>
#include <stdio.h>
#include <vector>
using namespace BsdAdditive;
int main() {
    static VerifiedFiles files, again;
    std::vector<unsigned char> bytes(VerifiedFiles::kMostBytes);
    assert(files.write(bytes.data()) == 16);
    again.read(bytes.data(), 16);
    assert(!again.known_count && !again.changed);
    for (uint64_t i = 0; i < VerifiedFiles::kMost + 5; ++i) files.remember({i, i * 3, i * 7, int64_t(i), -int64_t(i)}, false);
    assert(files.changed && files.seen_count == VerifiedFiles::kMost && files.write(bytes.data()) == VerifiedFiles::kMostBytes);
    again.read(bytes.data(), bytes.size());
    assert(again.known_count == VerifiedFiles::kMost && again.contains({5, 15, 35, 5, -5}));
    for (FileStamp other : {FileStamp{6, 15, 35, 5, -5}, FileStamp{5, 16, 35, 5, -5}, FileStamp{5, 15, 36, 5, -5}, FileStamp{5, 15, 35, 6, -5}, FileStamp{5, 15, 35, 5, -6}}) assert(!again.contains(other));
    again.remember({5, 15, 35, 5, -5}, true);
    assert(!again.changed);
    for (size_t n : {size_t(0), size_t(15), size_t(17), size_t(56), bytes.size() - 40}) again.read(std::vector<unsigned char>(bytes.begin(), bytes.begin() + long(n)).data(), n), assert(!again.known_count);
    for (size_t n = 0; n < bytes.size(); n += 97) {
        bytes[n] ^= 1, again.read(bytes.data(), bytes.size()), bytes[n] ^= 1;
        assert(!again.known_count);
    }
    puts("pass");
}
