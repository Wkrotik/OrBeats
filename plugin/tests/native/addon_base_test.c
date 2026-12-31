// addon_base_test <empty folder>: moving the starts of the game's functions, whether there are mods, and options for each profile.
#include <assert.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../../addons/files.c"
#undef ADDON
#include "../../addons/options.c"
#include "../../addons/relocate.h"

void bs_log_as(const char *addon, const char *format, ...) { (void)addon, (void)format; }
#include "addon_disk.h"

#define AT 0x900000000ull
static uint8_t code[64], out[BS_MOVED_MAX + BS_JUMP];
static int stolen;
static const char *why;
static int move(const char *bytes, size_t len) {
    memset(code, 0x90, sizeof(code));
    memcpy(code, bytes, len);
    return bs_relocate(code, AT, out, &stolen, &why);
}
#define MOVE(s) move(s, sizeof(s) - 1)
static uint64_t u64(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }

static void relocation(void) {  // Real starts of functions from Beat Saber 2.04.
    int n = MOVE("\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x83\xec\x28\x48\x8b\x05");
    assert(stolen == 17 && n == 17 + BS_JUMP && !memcmp(out, code, 17));
    assert(bs_is_jump(out + 17) && u64(out + 23) == AT + 17);
    // A compare that is relative to its place keeps what it compares with.
    n = MOVE("\x55\x48\x89\xe5\x41\x56\x53\x80\x3d\x10\x00\x00\x00\x01");
    assert(stolen == 14 && n == 7 + 15 + BS_JUMP && u64(out + 10) == AT + 14 + 0x10 && out[20] == 1);
    n = MOVE("\x55\x48\x89\xe5\x41\x56\x53\x80\x3d\xf0\xff\xff\xff\x00");
    assert(n && u64(out + 10) == AT + 14 - 0x10);
    // A far conditional jump keeps its target, with the condition turned round.
    n = MOVE("\x48\x85\xff\x0f\x84\xca\x00\x00\x00\x55\x48\x89\xe5\x41\x57");
    assert(n && stolen == 15 && out[3] == 0x75 && out[4] == BS_JUMP && u64(out + 11) == AT + 9 + 0xca);
    n = MOVE("\xc5\xf8\x10\x54\x24\x10\x8b\x44\x24\x08\xc5\xfa\x11\x47\x10");  // AVX
    assert(stolen == 15 && n == 15 + BS_JUMP && !memcmp(out, code, 15));
    // What cannot be moved is refused, never guessed.
    assert(!MOVE("\x48\x89\x77\x10\x48\x89\x57\x18\xc3\x55") && !strcmp(why, "function too short"));  // The next function starts at once.
    // Short functions with room behind them.
    assert(MOVE("\x48\x89\x77\x10\x48\x89\x57\x18\xc3\x0f\x1f\x80\0\0\0\0\x55") == 9 && stolen == 16 && !memcmp(out, code, 9));
    // An answer that is always no, as in a room's get_enableCustomLevels: 3 bytes, and 13 up to the next function.
    assert(MOVE("\x31\xc0\xc3\x66\x66\x66\x66\x2e\x0f\x1f\x84\0\0\0\0\0\x55") == 3 && stolen == 16 && !memcmp(out, code, 3));
    // NoteCutSoundEffectManager.IsSupportedNote: 14 bytes, and the branch goes to what comes right after them.
    assert(MOVE("\x83\x7e\x30\xff\x74\x08\x83\x7e\x28\x03\x0f\x95\xc0\xc3\x31\xc0\xc3") == 28 && stolen == 14);
    assert(!memcmp(out, code, 4) && out[4] == 0x75 && u64(out + 12) == AT + 14 && !memcmp(out + 20, code + 6, 8));
    // FlyingScoreEffect.HandleCutScoreBufferDidFinish: only goes on in the next function.
    assert(MOVE("\xe9\x0b\0\0\0\x66\x66\x2e\x0f\x1f\x84\0\0\0\0\0\x55") == BS_JUMP && stolen == 16 && bs_is_jump(out) && u64(out + 6) == AT + 16);
    assert(!MOVE("\xe9\x02\0\0\0"));  // Into what the hook takes away.
    assert(MOVE("\x48\x8b\x05\x00\x01\x00\x00\x55") && u64(out + 2) == AT + 263 && !memcmp(out + 10, "\x48\x8b\x40\0", 4));
    assert(MOVE("\x4c\x8d\x2d\x00\xff\xff\xff") && out[0] == 0x49 && out[1] == 0xbd && u64(out + 2) == AT - 249);
    assert(MOVE("\xe8\x00\x01\x00\x00\x55") && u64(out + 8) == AT + 261 && out[6] == 0xeb && out[7] == 8);
    assert(MOVE("\x74\x50") && out[0] == 0x75 && u64(out + 8) == AT + 82);
    // StandardLevelGameplayManager.HandleGameEnergyDidReach0 on 2.04: branch to +24, fallback +14.
    assert(MOVE("\x8b\x87\x88\x00\x00\x00\x83\xe0\xfe\x83\xf8\x04\x74\x0a"));
    assert(stolen == 14 && out[12] == 0x75 && u64(out + 20) == AT + 24 && u64(out + 34) == AT + 14);
    assert(!MOVE("\x8b\x87\x88\x00\x00\x00\x83\xe0\xfe\x83\xf8\x04\x74\xff"));
    assert(!MOVE("\x74\x03") && !MOVE("\xe8\0\0\0\0") && !MOVE("\x48\x8b\x25\x00\x01\0\0"));
    assert(!MOVE("\xeb\x10\x55"));                          // short jump
    assert(!MOVE("\xc5\xf8\x28\x05\x00\x01\x00\x00"));      // relative AVX load
}

static void put(const char *path, const char *text) { bs_write_text(path, text); }
static bool holds(const char *path, const char *want) {
    char text[1100];
    return bs_read_text(path, text, sizeof(text)) ? !strcmp(text, want) : !want;
}
#define OPTION(name, want) do { char text_[300]; assert(bs_option_read(name, text_, sizeof(text_)) == !!*want && !strcmp(text_, want)); } while (0)
static void play_as(int module, int code, int number) { service = module, answer = code, player = number, bs_options_start(); }

static void profiles(void) {
    put("chosen/a", "shared");
    // Not known who plays: no library, an error, or a number that is nobody.
    const int unknown[][3] = { { -1, 0, 0x10000001 }, { 7, -5, 0x10000001 }, { 7, 0, -1 }, { 7, 0, 0 }, { 7, 0, 255 } };
    for (int i = 0; i < 5; i++) {
        play_as(unknown[i][0], unknown[i][1], unknown[i][2]);
        bs_option_write("b", "everyone"); OPTION("a", "shared"); OPTION("b", "everyone"); OPTION("none", "");
        bs_option_register("mod-a.txt");
        assert(!strcmp(addons_option_path(ORB_CHOSEN "/mod-a.txt", 1), ORB_CHOSEN "/mod-a.txt") && access("chosen/10000001", F_OK));
        unlink("chosen/b");
    }
    // Two profiles start from what was there and do not see each other's.
    play_as(1000, 0, 0x10000001);
    OPTION("a", "shared"); assert(access("chosen/10000001", F_OK));
    bs_option_write("a", "one"); OPTION("a", "one");
    play_as(7, 0, 0x1a2b3c4d);
    OPTION("a", "shared"); bs_option_write("a", "two"); bs_option_write("b", "two");
    play_as(7, 0, 0x10000001);
    OPTION("a", "one"); OPTION("b", "");
    assert(holds("chosen/a", "shared") && holds("chosen/1a2b3c4d/a", "two") && holds("chosen/b", NULL));
    put("chosen/10000001/a", ""); OPTION("a", "shared");  // Cut off: the shared one.
    char large[400];
    memset(large, 'x', sizeof(large) - 1), large[sizeof(large) - 1] = 0;
    put("chosen/10000001/a", large); OPTION("a", "shared");

    // A mod opening its own settings: only the registered path changes, never the shared file.
    const char *a = ORB_CHOSEN "/mod-a.txt", *b = ORB_CHOSEN "/mod-b.txt", *other = ORB_CHOSEN "/mod-a.txt.old";
    put(a, "shared"); put("chosen/10000001/mod-a.txt", ""); put("chosen/10000001/mod-b.txt", "own");
    bs_option_register("mod-a.txt"); bs_option_register("mod-b.txt");
    assert(holds(addons_option_path(a, 0), "shared") && holds(addons_option_path(b, 0), "own"));
    assert(addons_option_path(other, 1) == other);
    put(addons_option_path(a, 0x601), "new");
    assert(holds(addons_option_path(a, 0), "new") && holds(a, "shared") && holds("chosen/10000001/mod-a.txt", "new"));
}

int main(int argc, char **argv) {
    relocation();
    assert(argc == 2 && !chdir(argv[1]));
    assert(bs_folder("models") && !bs_folder("models"));
    assert(bs_folder("chosen"));
    // Whether there are mods: only plugins count, and not the ones that a computer hides.
    assert(!addons_mods() && bs_folder(ORB_MODS) && !addons_mods());
    put(ORB_MODS "/readme.txt", "x"), put(ORB_MODS "/.hidden.prx", "x"), put(ORB_MODS "/a.json", "x"), put(ORB_MODS "/.prx", "x"), assert(!addons_mods());
    put(ORB_MODS "/a.prx", "x"), assert(addons_mods());
    profiles();
    puts("pass");
}
