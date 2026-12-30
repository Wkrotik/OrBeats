// Finds the mods that GoldHEN has loaded next to OrBeats, and keeps their options.
// SPDX-License-Identifier: GPL-3.0-only
#define ADDON "MODS"
#include "mods.h"
#include "base.h"

enum { SHOWN = INSTALLED_MODS };
static struct found {
    const struct orb_mod *mod;
    int order, defaults[ORB_ALL_OPTIONS];
    const struct bs_settings *own;  // Rows that the mod works itself. With options, both are on one page.
    void (*own_defaults)(void);
    struct orb_option *option[ORB_ALL_OPTIONS + 1];  // Those of the mod itself, then those of ORB_MORE. NULL after the last one.
} g_found[INSTALLED_MODS], *g_run[SHOWN];
static int g_count, g_runs, g_first, g_places;  // g_places: how many options have a place. | g_first: how many mods for maps there are

// ---------------------------------------------------------------- finding them

static bool text_ok(const char *s, size_t most) { return s && s[0] && strnlen(s, most + 1) <= most; }
static bool id_ok(const char *id) { return text_ok(id, 32) && strspn(id, "abcdefghijklmnopqrstuvwxyz0123456789-") == strlen(id); }

static bool option_ok(const struct orb_option *o) {
    if (!text_ok(o->key, 32) || !text_ok(o->name, 60) || o->count < 2 || o->now < 0 || o->now >= o->count) return false;
    for (int v = 0; o->values && v < o->count; v++) if (!text_ok(o->values[v], 40)) return false;
    if (!orb_is_number(o)) return true;
    const struct orb_number *n = (const struct orb_number *)o;
    return o->count <= 10000 && n->step > 0 && n->decimals >= 0 && n->decimals <= 3 && n->unit && strnlen(n->unit, 13) <= 12;
}
static bool usable(const struct orb_mod *mod, struct orb_option *const *more, struct orb_option **out) {
    if (memcmp(mod->mark, ORB_MOD_MARK, sizeof(ORB_MOD_MARK))) return false;
    if (!id_ok(mod->id) || !text_ok(mod->name, 40) || !text_ok(mod->version, 16) || !mod->start || !mod->api) return false;
    int n = 0;
    while (n < ORB_MOST_OPTIONS && mod->option[n]) out[n] = mod->option[n], n++;
    if (n == ORB_MOST_OPTIONS && mod->option[n]) return false;
    for (int i = 0; more && more[i]; i++) {
        if (n == ORB_ALL_OPTIONS) return false;
        out[n++] = more[i];
    }
    out[n] = NULL;
    for (int i = 0; i < n; i++) if (!option_ok(out[i])) return false;
    return true;
}

static void name_of(const struct orb_mod *mod, char *out, size_t size) { snprintf(out, size, "mod-%s.txt", mod->id); }
// The file of its options. A mod with rows of its own may keep those in the file above.
static void file_of(const struct found *f, char *out, size_t size) { if (f->own) snprintf(out, size, "mod-%s-options.txt", f->mod->id); else name_of(f->mod, out, size); }

// The system's list of modules does not have the plugins, but their handles answer.
int mods_find(void) {
    g_count = g_runs = g_first = g_places = 0;
    for (int h = 0; h < 1024; h++) {
        const struct orb_mod *mod = NULL;
        if (sceKernelDlsym(h, ORB_MOD_SYMBOL, (void **)&mod) != 0 || !mod) continue;
        bool known = false;
        struct orb_option *const *more = NULL;
        struct found now = { .mod = mod };
        if (sceKernelDlsym(h, ORB_MORE_SYMBOL, (void **)&more) != 0) more = NULL;
        if (!usable(mod, more, now.option)) { bs_log("module %d has a mod that this version of OrBeats can't read", h); continue; }
        for (int i = 0; i < g_count; i++) known |= !strcmp(g_found[i].mod->id, mod->id);
        if (known) continue;
        if (g_count == INSTALLED_MODS) { bs_log("too many mods, %s is left out", mod->id); continue; }
        // The mods for maps come first: they compare the game's code with what they know, which another mod may change. Then as they ask (ORB_ORDER).
        const struct map_mods *maps = NULL;
        const int *asked = NULL;
        int order = sceKernelDlsym(h, ORB_ORDER_SYMBOL, (void **)&asked) == 0 && asked ? *asked < -100 ? -100 : *asked : 0, at = g_count++;
        if (sceKernelDlsym(h, MAP_MODS_SYMBOL, (void **)&maps) == 0 && maps && !memcmp(maps->mark, MAP_MODS_MARK, sizeof(MAP_MODS_MARK))) order = -1000, g_first++;
        for (; at > 0 && g_found[at - 1].order > order; at--) g_found[at] = g_found[at - 1];
        const struct bs_settings *rows = NULL;
        void (*const *defaults)(void) = NULL;
        if (sceKernelDlsym(h, BS_SETTINGS_NAME, (void **)&rows) != 0) rows = NULL;
        if (rows && sceKernelDlsym(h, ORB_DEFAULTS_SYMBOL, (void **)&defaults) == 0 && defaults) now.own_defaults = *defaults;
        now.order = order, now.own = rows, g_found[at] = now;
        // TV Camera marks its rows ready only after loading its choices in start().
        // Reserve the file route now; the page still validates the rows before use.
        if (rows) {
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
const struct orb_mod *mods_at(int i) { return g_found[i].mod; }

// ---------------------------------------------------------------- options: one line "key value" each, in a file for every mod

// Performance 1.1 stores both choices in a single v1 field. Keep its wire
// format for older plugins but remember Custom's resolution independently.
enum { SCALES = 7, OPTIONS_TEXT = 2048 };  // OPTIONS_TEXT: 32 lines with a key of 32 letters and a color fit.
static const struct orb_mod *performance;
static struct found *g_performance;
static int custom_scale;
static void load(const struct found *f) {
    const struct orb_mod *mod = f->mod;
    char name[64], text[OPTIONS_TEXT];
    file_of(f, name, sizeof(name));
    if (!bs_option_read(name, text, sizeof(text))) return;
    for (char *line = text; line && *line;) {
        char *end = strchr(line, '\n'), *space;
        if (end) *end = 0;
        if ((space = strrchr(line, ' '))) {
            *space++ = 0;
            int value = -1;
            for (const char *c = space; *c >= '0' && *c <= '9' && value <= ORB_COLORS; c++) value = (value < 0 ? 0 : value * 10) + (*c - '0');
            if (mod == performance && !strcmp(line, "custom_scale") && value >= 0 && value < SCALES) custom_scale = value;
            for (int i = 0; f->option[i]; i++)
                if (!strcmp(f->option[i]->key, line) && value >= 0 && value < f->option[i]->count) f->option[i]->now = value;
        }
        line = end ? end + 1 : NULL;
    }
}

static void save(const struct found *f) {
    const struct orb_mod *mod = f->mod;
    char name[64], text[OPTIONS_TEXT] = "";
    file_of(f, name, sizeof(name));
    for (int i = 0; f->option[i]; i++) snprintf(text + strlen(text), sizeof(text) - strlen(text), "%s %d\n", f->option[i]->key, f->option[i]->now);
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
static const struct orb_option *api_option(const void *rows, int row) { return mods_option(rows, row); }
static void api_option_text(const void *rows, int row, int now, char *out, size_t size) { mods_option_text(rows, row, now, out, size); }
static void api_option_set(const void *rows, int row, int now, bool keep) { mods_option_set(rows, row, now, keep); }
static const struct orb_api g_api = { sizeof(struct orb_api), api_log, api_class, bs_field, api_method, bs_hook, bs_runtime, bs_option_read, bs_option_write, api_rows, api_defaults, api_preset, mods_choose_preset, api_option, api_option_text, api_option_set };

bool mods_begin(int i) {
    struct found *f = &g_found[i];
    const struct orb_mod *mod = f->mod;
    bs_log_as(mod->id, "%s %s", mod->name, mod->version);
    for (int o = 0; f->option[o]; o++) f->defaults[o] = f->option[o]->now;  // `now` still holds the author's defaults.
    if (!strcmp(mod->id, "performance") && mod->option[0] && !strcmp(mod->option[0]->key, "resolution") && mod->option[0]->values && mod->option[0]->count == SCALES + 3)
        performance = mod, g_performance = f, custom_scale = 0;
    if (f->option[0]) load(f);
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
    save(g_performance);
}
static void scale_value(char *out, size_t size) {
    const char *value = performance->option[0]->values[custom_scale];
    snprintf(out, size, "%s", !strncmp(value, "Custom ", 7) ? value + 7 : value);
}
static void scale_step(int direction) {
    custom_scale = (custom_scale + (direction < 0 ? SCALES - 1 : 1)) % SCALES;
    performance->option[0]->now = custom_scale;
    save(g_performance);
}
int mods_preset(const struct bs_settings *settings) {
    if (!performance || settings->list[0].value != preset_value) return -1;
    int now = performance->option[0]->now;
    return now < SCALES ? 3 : now - SCALES;
}

static void write_value(const struct orb_option *o, int now, char *out, size_t size) {
    if (o->values) snprintf(out, size, "%s", o->values[now]);
    else if (orb_is_switch(o)) snprintf(out, size, "%s", now ? "On" : "Off");
    else if (orb_is_color(o)) snprintf(out, size, "#%06X", (unsigned)now);
    else {
        const struct orb_number *n = (const struct orb_number *)o;
        const int value = n->from + now * n->step, digits = value < 0 ? -value : value;
        int one = 1;
        for (int i = 0; i < n->decimals; i++) one *= 10;
        if (n->decimals) snprintf(out, size, "%s%d.%0*d%s", value < 0 ? "-" : "", digits / one, n->decimals, digits % one, n->unit);
        else snprintf(out, size, "%d%s", value, n->unit);
    }
}
// Rows are also read by functions that don't say for which one, so every option has a place with its own pair.
enum { PLACES = 768 };
static struct { const struct found *mod; struct orb_option *option; } g_place[PLACES];
static void place_value(int p, char *out, size_t size) { write_value(g_place[p].option, g_place[p].option->now, out, size); }
static void place_step(int p, int direction) {
    struct orb_option *o = g_place[p].option;
    if (orb_is_color(o)) return;
    o->now = (o->now + (direction < 0 ? o->count - 1 : 1)) % o->count;
    save(g_place[p].mod);
}
#define PLACE(p) \
    static void v_##p(char *out, size_t size) { place_value(0x##p, out, size); } \
    static void s_##p(int direction) { place_step(0x##p, direction); }
#define ROW(p) { v_##p, s_##p },
#define SIXTEEN(X, p) X(p##0) X(p##1) X(p##2) X(p##3) X(p##4) X(p##5) X(p##6) X(p##7) X(p##8) X(p##9) X(p##A) X(p##B) X(p##C) X(p##D) X(p##E) X(p##F)
#define ALL(X, p) SIXTEEN(X, p##0) SIXTEEN(X, p##1) SIXTEEN(X, p##2) SIXTEEN(X, p##3) SIXTEEN(X, p##4) SIXTEEN(X, p##5) SIXTEEN(X, p##6) SIXTEEN(X, p##7) \
    SIXTEEN(X, p##8) SIXTEEN(X, p##9) SIXTEEN(X, p##A) SIXTEEN(X, p##B) SIXTEEN(X, p##C) SIXTEEN(X, p##D) SIXTEEN(X, p##E) SIXTEEN(X, p##F)
ALL(PLACE, 0) ALL(PLACE, 1) ALL(PLACE, 2)
static const struct { void (*value)(char *, size_t); void (*step)(int); } g_call[] = { ALL(ROW, 0) ALL(ROW, 1) ALL(ROW, 2) };
_Static_assert(sizeof(g_call) / sizeof(*g_call) == PLACES, "a pair for every place");

static struct shown_mod {  // a struct bs_settings with room for rows
    char mark[16];
    const char *title;
    struct bs_setting list[ORB_ALL_OPTIONS + 2];
} g_shown[SHOWN];

// How many rows are above its options.
static int rows_above(const struct found *f) {
    int n = f->mod == performance;
    for (int i = 0; f->own && !memcmp(f->own->mark, BS_SETTINGS_MARK, sizeof(BS_SETTINGS_MARK)) && f->own->list[i].name; i++) n++;
    return n;
}
void mods_running(int i) {
    struct found *f = &g_found[i];
    const struct orb_mod *mod = f->mod;
    int n = 0;
    while (f->option[n]) n++;
    if (!n) return;
    const int above = rows_above(f), own = above - (mod == performance);
    if (g_runs == SHOWN || g_places + n > PLACES || above + n > ORB_ALL_OPTIONS + 1) { bs_log_as(mod->id, "no room for its options on the Mods page"); return; }
    struct shown_mod *s = &g_shown[g_runs];
    memset(s, 0, sizeof(*s));
    strcpy(s->mark, BS_SETTINGS_MARK);
    s->title = mod->name;
    for (int o = 0; o < n; o++, g_places++) {
        g_place[g_places].mod = f, g_place[g_places].option = f->option[o];
        s->list[own + o] = (struct bs_setting){ .name = f->option[o]->name, .value = g_call[g_places].value, .step = g_call[g_places].step, .is_switch = orb_is_switch(f->option[o]) };
    }
    if (own) memcpy(s->list, f->own->list, (size_t)own * sizeof(*s->list));
    if (mod == performance) {
        memmove(s->list + 1, s->list, (size_t)n * sizeof(*s->list));
        s->list[0] = (struct bs_setting){ .name = "Preset", .value = preset_value };
        s->list[1] = (struct bs_setting){ .name = "Resolution", .value = scale_value, .step = scale_step };
    }
    if (!strcmp(mod->id, "trick-saber") && !strcmp(f->option[0]->key, "trick")) s->list[own].name = "Hold rear T trigger";
    g_run[g_runs++] = f;
}
const struct bs_settings *mods_settings(int i) {
    _Static_assert(offsetof(struct shown_mod, list) == offsetof(struct bs_settings, list), "the same layout");
    return i >= 0 && i < g_runs ? (const struct bs_settings *)&g_shown[i] : NULL;
}

// The option of a row of ours. For Performance the first two rows are its presets.
static struct orb_option *option_of(const struct bs_settings *settings, int row, struct found **mod) {
    for (int i = 0; i < g_runs; i++) {
        if (settings != mods_settings(i)) continue;
        *mod = g_run[i];
        const bool presets = g_run[i]->mod == performance;
        const int above = rows_above(g_run[i]);
        for (int o = presets; g_run[i]->option[o]; o++) if (o + above == row) return g_run[i]->option[o];
        return NULL;
    }
    return NULL;
}
const struct orb_option *mods_option(const struct bs_settings *settings, int row) {
    struct found *mod;
    return option_of(settings, row, &mod);
}
void mods_option_text(const struct bs_settings *settings, int row, int now, char *out, size_t size) {
    struct found *mod;
    const struct orb_option *o = option_of(settings, row, &mod);
    if (size) out[0] = 0;
    if (o && now >= 0 && now < o->count) write_value(o, now, out, size);
}
void mods_option_set(const struct bs_settings *settings, int row, int now, bool keep) {
    struct found *mod;
    struct orb_option *o = option_of(settings, row, &mod);
    if (!o || now < 0 || now >= o->count) return;
    o->now = now;
    if (keep) save(mod);
}

bool mods_defaults(const struct bs_settings *settings, bool apply) {
    for (int i = 0; i < g_runs; i++) {
        if (settings != mods_settings(i)) continue;
        if (apply) {
            const struct found *f = g_run[i];
            for (int o = 0; f->option[o]; o++) f->option[o]->now = f->defaults[o];
            if (f->mod == performance) custom_scale = 0;
            if (f->own && f->own_defaults) f->own_defaults();
            save(f);  // An explicit choice, not a deletion: the shared file may have different values.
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
