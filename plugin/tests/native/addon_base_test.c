// addon_base_test <empty folder>: moving the starts of the game's functions, picking and saving files, and options for each profile.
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
static char folder[256];
static const char *at(const char *path) { return strncmp(path, "/data/orbeats/", 14) ? path : path + 14; }  // In the empty folder.
static int player, answer;  // What the user service says.
static int initial_user(int *out) { return *out = player, answer; }
static int service;  // Its module, or -1.
int sceKernelDlsym(OrbisKernelModule module, const char *name, void **out) {
    if (module != service || strcmp(name, "sceUserServiceGetInitialUser")) return -1;
    return *out = (void *)initial_user, 0;
}
int sceKernelUnlink(const char *path) { return unlink(at(path)); }
int sceKernelOpen(const char *path, int flags, int mode) {
    if (flags & 0x20000) snprintf(folder, sizeof(folder), "%s", at(path));
    return open(at(path), flags & 1 ? O_WRONLY | O_CREAT | O_TRUNC : O_RDONLY, mode);
}
int64_t sceKernelRead(int fd, void *out, size_t n) { return read(fd, out, n); }
int64_t sceKernelWrite(int fd, const void *data, size_t n) { return write(fd, data, n); }
int sceKernelClose(int fd) { return close(fd); }
uint64_t sceKernelGetProcessTime(void) { static uint64_t t; return t += 7; }
int sceKernelFchmod(int fd, int mode) { return fchmod(fd, (mode_t)mode); }
int sceKernelChmod(const char *path, int mode) { return chmod(at(path), (mode_t)mode); }
int sceKernelMkdir(const char *path, int mode) { return mkdir(at(path), (mode_t)mode); }
int sceKernelGetdents(int fd, char *out, int size) {  // In two calls' worth.
    static DIR *d;
    (void)fd;
    if (!d) d = opendir(folder);
    int at = 0;
    struct dirent *e = NULL;
    for (int i = 0; i < 3 && (e = readdir(d)); i++) {
        int len = (int)strlen(e->d_name), room = (8 + len + 1 + 3) & ~3;
        assert(at + room <= size);
        memset(out + at, 0xEE, (size_t)room);
        out[at + 4] = (char)room, out[at + 5] = (char)(room >> 8), out[at + 7] = (char)len;
        memcpy(out + at + 8, e->d_name, (size_t)len + 1);
        at += room;
    }
    if (!at) { closedir(d); d = NULL; }
    return at;
}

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
    assert(!MOVE("\x48\x89\x77\x10\x48\x89\x57\x18\xc3"));  // too short
    assert(!MOVE("\x48\x8b\x05\x00\x01\x00\x00\x55"));      // relative load
    assert(!MOVE("\xe8\x00\x01\x00\x00\x55"));              // relative call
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
    const char *names[] = { "b.bsm", "a.bsm", "c d.bsm", ".hidden.bsm", "readme.txt", ".bsm", "zz.BSM" };
    char path[300], text[BS_NAME];
    for (int i = 0; i < 7; i++) { snprintf(path, sizeof(path), "models/%s", names[i]); bs_write_text(path, "x"); }
    struct bs_pick p = { .folder = "models", .ending = ".bsm", .none = "Default" }, q = p, r = p, s = p;
#define STEP(d, want) do { bs_pick_step(&p, d); bs_pick_value(&p, text, sizeof(text)); assert(!strcmp(text, want)); } while (0)
    STEP(1, "a"); STEP(1, "b"); STEP(1, "c d"); STEP(1, "Default"); STEP(1, "a");
    STEP(-1, "Default"); STEP(-1, "c d"); STEP(-1, "b");
    assert(p.count == 3 && !unlink("models/b.bsm"));  // the picked file is gone
    strcpy(q.now, "b"); STEP(1, "c d"); p = q; STEP(-1, "a");

    assert(!bs_picks_load("saved", &r, &s) && bs_folder("chosen"));
    memset(p.now, 'n', BS_NAME - 1);  // the longest name must survive, and "none" too
    bs_picks_save("saved", &p, &q); assert(bs_picks_load("saved", &r, &s) && !strcmp(r.now, p.now) && !strcmp(s.now, "b"));
    memset(q.now, 0, BS_NAME); memset(s.now, 0, BS_NAME);
    bs_picks_save("saved", &p, &q); assert(bs_picks_load("saved", &r, &s) && !s.now[0]);
    bs_picks_save("saved", &p, &p); assert(bs_picks_load("saved", &r, &s) && !strcmp(s.now, p.now));
    profiles();
    puts("pass");
}
