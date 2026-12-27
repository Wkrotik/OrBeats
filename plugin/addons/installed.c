// Finds the mods that GoldHEN has loaded next to OrBeats, and keeps their options.
// SPDX-License-Identifier: GPL-3.0-only
#define ADDON "MODS"
#include "mods.h"
#include "base.h"

enum { SHOWN = 11 };  // The page has buttons for this many.
static const struct orb_mod *g_found[INSTALLED_MODS], *g_run[SHOWN];
static int g_defaults[SHOWN][ORB_MOST_OPTIONS];
static int g_count, g_runs, g_first;  // g_first: how many mods for maps there are

// ---------------------------------------------------------------- finding them

static bool text_ok(const char *s, size_t most) { return s && s[0] && strnlen(s, most + 1) <= most; }
static bool id_ok(const char *id) { return text_ok(id, 32) && strspn(id, "abcdefghijklmnopqrstuvwxyz0123456789-") == strlen(id); }

static bool usable(const struct orb_mod *mod) {
    if (memcmp(mod->mark, ORB_MOD_MARK, sizeof(ORB_MOD_MARK))) return false;
    if (!id_ok(mod->id) || !text_ok(mod->name, 40) || !text_ok(mod->version, 16) || !mod->start || !mod->api) return false;
    for (int i = 0; i < ORB_MOST_OPTIONS && mod->option[i]; i++) {
        const struct orb_option *o = mod->option[i];
        if (!text_ok(o->key, 32) || !text_ok(o->name, 60) || o->count < 2 || o->now < 0 || o->now >= o->count) return false;
        for (int v = 0; o->values && v < o->count; v++) if (!text_ok(o->values[v], 40)) return false;
    }
    return !mod->option[ORB_MOST_OPTIONS];
}

static void name_of(const struct orb_mod *mod, char *out, size_t size) { snprintf(out, size, "mod-%s.txt", mod->id); }

// The system's list of modules does not have the plugins, but their handles answer.
int mods_find(void) {
    g_count = g_runs = g_first = 0;
    for (int h = 0; h < 1024; h++) {
        const struct orb_mod *mod = NULL;
        if (sceKernelDlsym(h, ORB_MOD_SYMBOL, (void **)&mod) != 0 || !mod) continue;
        bool known = false;
        if (!usable(mod)) { bs_log("module %d has a mod that this version of OrBeats can't read", h); continue; }
        for (int i = 0; i < g_count; i++) known |= !strcmp(g_found[i]->id, mod->id);
        if (known) continue;
        if (g_count == INSTALLED_MODS) { bs_log("too many mods, %s is left out", mod->id); continue; }
        // The mods for maps come first: they compare the game's code with what they know, which another mod may change.
        const struct map_mods *maps = NULL;
        int at = g_count++;
        if (sceKernelDlsym(h, MAP_MODS_SYMBOL, (void **)&maps) == 0 && maps)
            for (; at > g_first; at--) g_found[at] = g_found[at - 1];
        if (maps) g_first++;
        g_found[at] = mod;
        const struct bs_settings *rows = NULL;
        // TV Camera marks its rows ready only after loading its choices in start().
        // Reserve the file route now; the page still validates the rows before use.
        if (!mod->option[0] && sceKernelDlsym(h, BS_SETTINGS_NAME, (void **)&rows) == 0 && rows) {
            char name[64];
            name_of(mod, name, sizeof(name));
            bs_option_register(name);
        }
    }
    return g_count;
}
unsigned mods_for_maps(void) {
    unsigned works = 0;
    for (int h = 0; h < 1024; h++) {
        const struct map_mods *maps = NULL;
        if (sceKernelDlsym(h, MAP_MODS_SYMBOL, (void **)&maps) == 0 && maps && !memcmp(maps->mark, MAP_MODS_MARK, sizeof(MAP_MODS_MARK))) works |= maps->works;
    }
    return works;
}
const struct orb_mod *mods_at(int i) { return g_found[i]; }

// ---------------------------------------------------------------- options: one line "key value" each, in a file for every mod

static void load(const struct orb_mod *mod) {
    char name[64], text[1024];
    name_of(mod, name, sizeof(name));
    if (!bs_option_read(name, text, sizeof(text))) return;
    for (char *line = text; line && *line;) {
        char *end = strchr(line, '\n'), *space;
        if (end) *end = 0;
        if ((space = strrchr(line, ' '))) {
            *space++ = 0;
            int value = -1;
            for (const char *c = space; *c >= '0' && *c <= '9' && value < 1000; c++) value = (value < 0 ? 0 : value * 10) + (*c - '0');
            for (int i = 0; mod->option[i]; i++)
                if (!strcmp(mod->option[i]->key, line) && value >= 0 && value < mod->option[i]->count) mod->option[i]->now = value;
        }
        line = end ? end + 1 : NULL;
    }
}

static void save(const struct orb_mod *mod) {
    char name[64], text[1024] = "";
    name_of(mod, name, sizeof(name));
    for (int i = 0; mod->option[i]; i++) snprintf(text + strlen(text), sizeof(text) - strlen(text), "%s %d\n", mod->option[i]->key, mod->option[i]->now);
    bs_option_write(name, text);
}

// ---------------------------------------------------------------- what a mod gets

static void api_log(const char *id, const char *line) { bs_log_as(id, "%.400s", line); }
static void *api_class(const char *path) { return bs_class(path); }
static const void *api_method(const char *cls, const char *name, unsigned argc) { return bs_method(cls, name, argc); }
static const struct orb_api g_api = { sizeof(struct orb_api), api_log, api_class, bs_field, api_method, bs_hook_after_others, bs_runtime };

bool mods_begin(int i) {
    const struct orb_mod *mod = g_found[i];
    bs_log_as(mod->id, "%s %s", mod->name, mod->version);
    // `now` still holds the author's defaults. Only mods_running commits the slot, after a successful start.
    if (g_runs < SHOWN) for (int o = 0; mod->option[o]; o++) g_defaults[g_runs][o] = mod->option[o]->now;
    if (mod->option[0]) load(mod);
    *mod->api = &g_api;
    return mod->start();
}

// ---------------------------------------------------------------- their place on the Mods page

// The page calls plain functions without saying for which row, so every place has its own pair.
static void option_value(int m, int o, char *out, size_t size) {
    const struct orb_option *opt = g_run[m]->option[o];
    snprintf(out, size, "%s", opt->values ? opt->values[opt->now] : opt->now ? "On" : "Off");
}
static void option_step(int m, int o, int direction) {
    struct orb_option *opt = g_run[m]->option[o];
    opt->now = (opt->now + (direction < 0 ? opt->count - 1 : 1)) % opt->count;
    save(g_run[m]);
}
#define PLACE(m, o) \
    static void v_##m##_##o(char *out, size_t size) { option_value(m, o, out, size); } \
    static void s_##m##_##o(int direction) { option_step(m, o, direction); }
#define PLACES(m) PLACE(m, 0) PLACE(m, 1) PLACE(m, 2) PLACE(m, 3) PLACE(m, 4) PLACE(m, 5) PLACE(m, 6)
#define ROWS(m) { { v_##m##_0, s_##m##_0 }, { v_##m##_1, s_##m##_1 }, { v_##m##_2, s_##m##_2 }, { v_##m##_3, s_##m##_3 }, { v_##m##_4, s_##m##_4 }, { v_##m##_5, s_##m##_5 }, { v_##m##_6, s_##m##_6 } }
PLACES(0) PLACES(1) PLACES(2) PLACES(3) PLACES(4) PLACES(5) PLACES(6) PLACES(7) PLACES(8) PLACES(9) PLACES(10)
static const struct { void (*value)(char *, size_t); void (*step)(int); } g_place[SHOWN][ORB_MOST_OPTIONS] = {
    ROWS(0), ROWS(1), ROWS(2), ROWS(3), ROWS(4), ROWS(5), ROWS(6), ROWS(7), ROWS(8), ROWS(9), ROWS(10) };

static struct shown_mod {  // a struct bs_settings with room for rows
    char mark[16];
    const char *title;
    struct bs_setting list[ORB_MOST_OPTIONS + 1];
} g_shown[SHOWN];

void mods_running(int i) {
    const struct orb_mod *mod = g_found[i];
    if (!mod->option[0]) return;
    if (g_runs == SHOWN) { bs_log_as(mod->id, "no room for its options on the Mods page"); return; }
    struct shown_mod *s = &g_shown[g_runs];
    memset(s, 0, sizeof(*s));
    strcpy(s->mark, BS_SETTINGS_MARK);
    s->title = mod->name;
    for (int o = 0; mod->option[o]; o++)
        s->list[o] = (struct bs_setting){ .name = mod->option[o]->name, .value = g_place[g_runs][o].value, .step = g_place[g_runs][o].step, .is_switch = !mod->option[o]->values };
    g_run[g_runs++] = mod;
}
const struct bs_settings *mods_settings(int i) {
    _Static_assert(offsetof(struct shown_mod, list) == offsetof(struct bs_settings, list), "the same layout");
    return i >= 0 && i < g_runs ? (const struct bs_settings *)&g_shown[i] : NULL;
}

bool mods_defaults(const struct bs_settings *settings, bool apply) {
    for (int i = 0; i < g_runs; i++) {
        if (settings != mods_settings(i)) continue;
        if (apply) {
            const struct orb_mod *mod = g_run[i];
            for (int o = 0; mod->option[o]; o++) mod->option[o]->now = g_defaults[i][o];
            save(mod);  // An explicit choice, not a deletion: the shared file may have different values.
        }
        return true;
    }
    return false;  // A plugin with its own rows doesn't declare defaults.
}
