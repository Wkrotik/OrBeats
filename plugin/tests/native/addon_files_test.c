// addon_files_test <empty folder>: what mods get from sdk/orbeats_files.h to pick a file out of a folder and to remember it.
#include <assert.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#define MOD_ID "test"
#define MOD_VERSION "1"
#include "orbeats_files.h"
#include "addon_disk.h"
static void api_log(const char *id, const char *line) { (void)id, (void)line; }
static char stored[200];
static bool api_read(const char *name, char *out, size_t size) { assert(!strcmp(name, "own")); snprintf(out, size, "%s", stored); return out[0]; }
static void api_write(const char *name, const char *text) { assert(!strcmp(name, "own")); strcpy(stored, text); }

int main(int argc, char **argv) {
    struct orb_api api = { .size = offsetof(struct orb_api, option_read), .log = api_log, .option_read = api_read, .option_write = api_write };
    orb = &api;
    assert(ORB_HAS(runtime) && !ORB_HAS(option_read) && !ORB_HAS(option_write));  // As an older OrBeats says it.
    api.size = sizeof(api);
    assert(ORB_HAS(option_write) && ORB_HAS(choose_preset));
    assert(argc == 2 && !chdir(argv[1]) && bs_folder("models"));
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
    strcpy(q.now, "b"), assert(!bs_options_load("own", &r, &s));
    memset(p.now, 'n', BS_NAME - 1);  // the longest name must survive, and "none" too
    bs_options_save("own", &p, &q); assert(bs_options_load("own", &r, &s) && !strcmp(r.now, p.now) && !strcmp(s.now, "b"));
    memset(q.now, 0, BS_NAME); memset(s.now, 0, BS_NAME);
    bs_options_save("own", &p, &q); assert(bs_options_load("own", &r, &s) && !s.now[0]);
    bs_options_save("own", &p, &p); assert(bs_options_load("own", &r, &s) && !strcmp(s.now, p.now));
    // Any file, never one of the other choices.
    struct bs_pick any = { .folder = "models", .ending = ".bsm", .none = "Default", .more = { "(Default)", "(Random)" } };
    int seen[2] = { 0 };
    for (int i = 0; i < 100; i++) { assert(bs_pick_any(&any, text) && (!strcmp(text, "a") || !strcmp(text, "c d"))); seen[text[0] == 'c']++; }
    assert(seen[0] > 20 && seen[1] > 20 && !unlink("models/a.bsm") && !unlink("models/c d.bsm") && !bs_pick_any(&any, text));
    puts("pass");
}
