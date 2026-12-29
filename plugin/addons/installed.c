// Finds the mods that GoldHEN has loaded next to OrBeats, and keeps their options.
// SPDX-License-Identifier: GPL-3.0-only
#define ADDON "MODS"
#include "mods.h"
#include "base.h"

enum { SHOWN = INSTALLED_MODS };
_Static_assert(SHOWN == 64 && ORB_MOST_OPTIONS == 7, "update the option callbacks");
static const struct orb_mod *g_found[INSTALLED_MODS], *g_run[SHOWN];
static int g_defaults[SHOWN][ORB_MOST_OPTIONS];
static int g_order[INSTALLED_MODS];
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
        // The mods for maps come first: they compare the game's code with what they know, which another mod may change. Then as they ask (ORB_ORDER).
        const struct map_mods *maps = NULL;
        const int *asked = NULL;
        int order = sceKernelDlsym(h, ORB_ORDER_SYMBOL, (void **)&asked) == 0 && asked ? *asked < -100 ? -100 : *asked : 0, at = g_count++;
        if (sceKernelDlsym(h, MAP_MODS_SYMBOL, (void **)&maps) == 0 && maps && !memcmp(maps->mark, MAP_MODS_MARK, sizeof(MAP_MODS_MARK))) order = -1000, g_first++;
        for (; at > 0 && g_order[at - 1] > order; at--) g_found[at] = g_found[at - 1], g_order[at] = g_order[at - 1];
        g_found[at] = mod, g_order[at] = order;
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
int mods_map_count(void) { return g_first; }
unsigned mods_for_maps(void) {
    unsigned works = 0;
    for (int h = 0; h < 1024; h++) {
        const struct map_mods *maps = NULL;
        if (sceKernelDlsym(h, MAP_MODS_SYMBOL, (void **)&maps) == 0 && maps && !memcmp(maps->mark, MAP_MODS_MARK, sizeof(MAP_MODS_MARK))) works |= maps->works;
    }
    return works;
}
int mods_count(void) { return g_count; }
const struct orb_mod *mods_at(int i) { return g_found[i]; }

// ---------------------------------------------------------------- options: one line "key value" each, in a file for every mod

// Performance 1.1 stores both choices in a single v1 field. Keep its wire
// format for older plugins but remember Custom's resolution independently.
enum { SCALES = 7 };
static const struct orb_mod *performance;
static int custom_scale;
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
            if (mod == performance && !strcmp(line, "custom_scale") && value >= 0 && value < SCALES) custom_scale = value;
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
    if (mod == performance) snprintf(text + strlen(text), sizeof(text) - strlen(text), "custom_scale %d\n", custom_scale);
    bs_option_write(name, text);
}

// ---------------------------------------------------------------- what a mod gets

static void api_log(const char *id, const char *line) { bs_log_as(id, "%.400s", line); }
static void *api_class(const char *path) { return bs_class(path); }
static const void *api_method(const char *cls, const char *name, unsigned argc) { return bs_method(cls, name, argc); }
static const void *api_rows(int i) { return mods_settings(i); }
static bool api_defaults(const void *rows, bool apply) { return mods_defaults(rows, apply); }
static int api_preset(const void *rows) { return mods_preset(rows); }
static const struct orb_api g_api = { sizeof(struct orb_api), api_log, api_class, bs_field, api_method, bs_hook, bs_runtime, bs_option_read, bs_option_write, api_rows, api_defaults, api_preset, mods_choose_preset };

bool mods_begin(int i) {
    const struct orb_mod *mod = g_found[i];
    bs_log_as(mod->id, "%s %s", mod->name, mod->version);
    // `now` still holds the author's defaults. Only mods_running commits the slot, after a successful start.
    if (g_runs < SHOWN) for (int o = 0; mod->option[o]; o++) g_defaults[g_runs][o] = mod->option[o]->now;
    if (!strcmp(mod->id, "performance") && mod->option[0] && !strcmp(mod->option[0]->key, "resolution") && mod->option[0]->values && mod->option[0]->count == SCALES + 3)
        performance = mod, custom_scale = 0;
    if (mod->option[0]) load(mod);
    if (mod == performance && mod->option[0]->now < SCALES) custom_scale = mod->option[0]->now;
    *mod->api = &g_api;
    return mod->start();
}

// ---------------------------------------------------------------- their place on the Mods page

static void preset_value(char *out, size_t size) {
    const struct orb_option *o = performance->option[0];
    snprintf(out, size, "%s", o->now < SCALES ? "Custom" : o->values[o->now]);
}
void mods_choose_preset(int next) {
    if (!performance || next < 0 || next > 3) return;
    struct orb_option *o = performance->option[0];
    o->now = next == 3 ? custom_scale : SCALES + next;
    save(performance);
}
static void scale_value(char *out, size_t size) {
    const char *value = performance->option[0]->values[custom_scale];
    snprintf(out, size, "%s", !strncmp(value, "Custom ", 7) ? value + 7 : value);
}
static void scale_step(int direction) {
    custom_scale = (custom_scale + (direction < 0 ? SCALES - 1 : 1)) % SCALES;
    performance->option[0]->now = custom_scale;
    save(performance);
}
int mods_preset(const struct bs_settings *settings) {
    if (!performance || settings->list[0].value != preset_value) return -1;
    int now = performance->option[0]->now;
    return now < SCALES ? 3 : now - SCALES;
}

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
PLACES(0) PLACES(1) PLACES(2) PLACES(3) PLACES(4) PLACES(5) PLACES(6) PLACES(7)
PLACES(8) PLACES(9) PLACES(10) PLACES(11) PLACES(12) PLACES(13) PLACES(14) PLACES(15)
PLACES(16) PLACES(17) PLACES(18) PLACES(19) PLACES(20) PLACES(21) PLACES(22) PLACES(23)
PLACES(24) PLACES(25) PLACES(26) PLACES(27) PLACES(28) PLACES(29) PLACES(30) PLACES(31)
PLACES(32) PLACES(33) PLACES(34) PLACES(35) PLACES(36) PLACES(37) PLACES(38) PLACES(39)
PLACES(40) PLACES(41) PLACES(42) PLACES(43) PLACES(44) PLACES(45) PLACES(46) PLACES(47)
PLACES(48) PLACES(49) PLACES(50) PLACES(51) PLACES(52) PLACES(53) PLACES(54) PLACES(55)
PLACES(56) PLACES(57) PLACES(58) PLACES(59) PLACES(60) PLACES(61) PLACES(62) PLACES(63)
static const struct { void (*value)(char *, size_t); void (*step)(int); } g_place[SHOWN][ORB_MOST_OPTIONS] = {
    ROWS(0), ROWS(1), ROWS(2), ROWS(3), ROWS(4), ROWS(5), ROWS(6), ROWS(7),
    ROWS(8), ROWS(9), ROWS(10), ROWS(11), ROWS(12), ROWS(13), ROWS(14), ROWS(15),
    ROWS(16), ROWS(17), ROWS(18), ROWS(19), ROWS(20), ROWS(21), ROWS(22), ROWS(23),
    ROWS(24), ROWS(25), ROWS(26), ROWS(27), ROWS(28), ROWS(29), ROWS(30), ROWS(31),
    ROWS(32), ROWS(33), ROWS(34), ROWS(35), ROWS(36), ROWS(37), ROWS(38), ROWS(39),
    ROWS(40), ROWS(41), ROWS(42), ROWS(43), ROWS(44), ROWS(45), ROWS(46), ROWS(47),
    ROWS(48), ROWS(49), ROWS(50), ROWS(51), ROWS(52), ROWS(53), ROWS(54), ROWS(55),
    ROWS(56), ROWS(57), ROWS(58), ROWS(59), ROWS(60), ROWS(61), ROWS(62), ROWS(63) };

static struct shown_mod {  // a struct bs_settings with room for rows
    char mark[16];
    const char *title;
    struct bs_setting list[ORB_MOST_OPTIONS + 2];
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
    if (mod == performance) {
        memmove(s->list + 1, s->list, ORB_MOST_OPTIONS * sizeof(*s->list));
        s->list[0] = (struct bs_setting){ .name = "Preset", .value = preset_value };
        s->list[1] = (struct bs_setting){ .name = "Resolution", .value = scale_value, .step = scale_step };
    }
    if (!strcmp(mod->id, "trick-saber") && !strcmp(mod->option[0]->key, "trick")) s->list[0].name = "Hold rear T trigger";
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
            if (mod == performance) custom_scale = 0;
            save(mod);  // An explicit choice, not a deletion: the shared file may have different values.
        }
        return true;
    }
    for (int h = 0; h < 1024; h++) {  // Rows of its own: the mod does it, if it can.
        const struct bs_settings *rows = NULL;
        void (*const *defaults)(void) = NULL;
        if (sceKernelDlsym(h, BS_SETTINGS_NAME, (void **)&rows) != 0 || rows != settings) continue;
        if (sceKernelDlsym(h, ORB_DEFAULTS_SYMBOL, (void **)&defaults) != 0 || !defaults || !*defaults) return false;
        if (apply) (*defaults)();
        return true;
    }
    return false;
}
