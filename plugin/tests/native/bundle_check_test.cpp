// Every song file is read and checked. A song whose file is missing or damaged is left out, and only that one.
#include <assert.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
namespace BsdAdditive {
static const size_t kMaxGeneratedLevels = 500;
struct ReviewedSong { const char* path; size_t bytes; uint64_t fnv; const char* id; };
inline uint64_t probe_fnv_update(uint64_t state, const unsigned char* bytes, size_t n) {
    for (size_t i = 0; i < n; ++i) state = (state ^ bytes[i]) * UINT64_C(1099511628211);
    return state;
}
}  // namespace BsdAdditive
static const char IDS[2][38] = {"one", "two"};
static const BsdAdditive::ReviewedSong SONGS[] = {{"first", 5, UINT64_C(0xa430d84680aabd0b), IDS[0]}, {"second", 5, UINT64_C(0x4f59ff5e730c8af3), IDS[1]}};
static std::vector<unsigned char> bytes[2];
static size_t offset = 0;
static int opens[2] = {0, 0}, current = -1, read_error = -1, closes = 0;
static bool live = false;
static int sceKernelOpen(const char* p, int flags, int mode) {
    assert(!live && flags == O_RDONLY && mode == 0);
    current = strcmp(p, SONGS[0].path) ? 1 : 0;
    assert(!strcmp(p, SONGS[current].path));
    offset = 0, live = opens[current] >= 0;
    return opens[current];
}
static int64_t sceKernelRead(int fd, void* dest, size_t n) {  // Two bytes at a time.
    assert(live && fd == 0 && n == 262144);
    if (read_error == current) return -5;
    size_t take = std::min<size_t>(bytes[current].size() - offset, 2);
    return memcpy(dest, bytes[current].data() + offset, take), offset += take, (int64_t)take;
}
static int sceKernelClose(int fd) { return assert(live && fd == 0), live = false, ++closes, 0; }
static struct { size_t count; BsdAdditive::ReviewedSong songs[2]; const char* approved[2]; uint8_t mods[2]; } g_library;
static int g_probe_contexts[2];
static char g_left_out[2][38];
static size_t g_left_out_count;
static std::string logged, shown;
static void log_write(const char* text) { logged += text, logged += "\n"; }
static void notify(const char* text) { shown = text; }
template <typename Check> static int verified_once(const char*, size_t, uint64_t, Check check) { return check(); }  // Nothing is known yet.
#include "extracted.h"  // additive_one_file_state, keep_songs and leave_out_damaged_songs from SongCore's songs.cpp
static std::string left() {  // The songs that remain, with everything that belongs to them.
    g_library = {2, {SONGS[0], SONGS[1]}, {SONGS[0].id, SONGS[1].id}, {1, 2}}, g_probe_contexts[0] = 10, g_probe_contexts[1] = 20;
    logged = shown = "", closes = 0, g_left_out_count = 0;
    leave_out_damaged_songs();
    assert(!live && g_left_out_count == 2 - g_library.count);
    for (size_t i = 0; i < g_left_out_count; ++i)
        for (size_t k = 0; k < g_library.count; ++k) assert(strcmp(g_left_out[i], g_library.songs[k].id));
    std::string out;
    for (size_t i = 0; i < g_library.count; ++i) {
        const int n = !strcmp(g_library.songs[i].id, "two");
        assert(g_library.approved[i] == SONGS[n].id && g_library.mods[i] == n + 1 && g_probe_contexts[i] == 10 * (n + 1));
        out += g_library.songs[i].id, out += " ";
    }
    return out;
}
int main() {
    bytes[0] = {'h', 'e', 'l', 'l', 'o'}, bytes[1] = {'w', 'o', 'r', 'l', 'd'};
    assert(left() == "one two " && closes == 2 && logged.empty() && shown.empty());
    for (int i = 0; i < 2; ++i) {
        const std::string rest = i ? "one " : "two ";
        const auto good = bytes[i];
        opens[i] = (int)0x80020002, assert(left() == rest && closes == 1 && logged.find("missing") != logged.npos), opens[i] = 0;
        opens[i] = -9, assert(left() == rest && closes == 1), opens[i] = 0;
        bytes[i][0] = 'x', assert(left() == rest && closes == 2 && logged.find("damaged") != logged.npos), bytes[i] = good;
        bytes[i].pop_back(), assert(left() == rest), bytes[i] = good;
        bytes[i].push_back('!'), assert(left() == rest), bytes[i] = good;
        read_error = i, assert(left() == rest && closes == 2), read_error = -1;
        assert(shown == "1 song is damaged and left out.\nInstall it again in OrBeats.");
    }
    opens[0] = opens[1] = (int)0x80020002;
    assert(left().empty() && shown == "2 songs are damaged and left out.\nInstall them again in OrBeats.");
    puts("pass");
}
