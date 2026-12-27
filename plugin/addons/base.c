// Starts the add-ons, looks up the game's names for them and hooks its methods.
// SPDX-License-Identifier: GPL-3.0-only
#include <stdarg.h>

static const char *g_loading = "ADDONS";  // The one that is starting.
#define ADDON g_loading
#include "addons.h"
#include "base.h"
#include "mods.h"
#include "relocate.h"

#define X(ret, name, args) ret (*il2cpp_##name) args;
BS_IL2CPP(X)
#undef X

// ---------------------------------------------------------------- log

static void (*g_log)(const char *);

void bs_log_as(const char *addon, const char *format, ...) {
    if (!g_log) return;
    char line[512];
    int n = snprintf(line, sizeof(line), "[%s] ", addon);
    va_list ap;
    va_start(ap, format);
    vsnprintf(line + n, sizeof(line) - (size_t)n, format, ap);
    va_end(ap);
    g_log(line);
}

// ---------------------------------------------------------------- names

BsClass *bs_class(const char *path) {
    char buf[256];
    if (strlen(path) >= sizeof(buf)) return NULL;
    strcpy(buf, path);
    char *nested = strchr(buf, '/');
    if (nested) *nested++ = 0;
    char *name = strrchr(buf, '.');
    const char *ns = name ? buf : "";
    if (name) *name++ = 0; else name = buf;
    size_t count = 0;
    void **assemblies = il2cpp_domain_get_assemblies(il2cpp_domain_get(), &count);
    BsClass *k = NULL;
    for (size_t i = 0; i < count && !k; i++) {
        void *image = il2cpp_assembly_get_image(assemblies[i]);
        if (image) k = il2cpp_class_from_name(image, ns, name);
    }
    while (k && nested) {
        char *next = strchr(nested, '/');
        if (next) *next++ = 0;
        void *it = NULL;
        BsClass *n;
        while ((n = il2cpp_class_get_nested_types(k, &it)) && strcmp(il2cpp_class_get_name(n), nested)) {}
        k = n;
        nested = next;
    }
    if (!k) bs_log("not in this game: class %s", path);
    return k;
}

int bs_field(const char *cls, const char *field) {
    BsClass *k = bs_class(cls);
    void *f = k ? il2cpp_class_get_field_from_name(k, field) : NULL;
    if (!f) { bs_log("not in this game: field %s.%s", cls, field); return -1; }
    return (int)il2cpp_field_get_offset(f);
}

BsMethod *bs_method(const char *cls, const char *name, unsigned argc) {
    BsClass *k = bs_class(cls);
    BsMethod *m, *found = NULL;
    void *it = NULL;
    while (k && (m = il2cpp_class_get_methods(k, &it))) {
        if (strcmp(il2cpp_method_get_name(m), name) || il2cpp_method_get_param_count(m) != argc || il2cpp_method_is_generic(m)) continue;
        if (found) { bs_log("more than one method %s.%s with %u arguments", cls, name, argc); return NULL; }
        found = m;
    }
    if (!found || !*(void *const *)found) { bs_log("not in this game: method %s.%s with %u arguments", cls, name, argc); return NULL; }
    return found;
}

// ---------------------------------------------------------------- hooks

enum { HOOKS = 128, ROOM = 0x10000 };
struct hook { uint8_t *fn, old[BS_JUMP + 16], bytes[BS_JUMP + 16]; int size; };
static struct hook g_hook[HOOKS];
static int g_hooks, g_ready;  // Written to the game, and prepared after those.
static uint8_t *g_moved;      // The moved starts of all hooked functions.
static size_t g_moved_size;
static uint64_t g_text, g_text_size;
static bool g_taken;          // Another plugin was there first.

static bool prepare(const char *cls, const char *name, unsigned argc, void *hook, void **original, bool share) {
    BsMethod *m = bs_method(cls, name, argc);
    if (!m) return false;
    uint8_t *fn = *(uint8_t **)m;  // a method's record starts with its code address
    const char *why = "";
    if ((uint64_t)fn < g_text || (uint64_t)fn - g_text + 64 > g_text_size) { bs_log("%s.%s is not in the game's code", cls, name); return false; }
    if (share && bs_is_jump(fn)) {  // The new hook takes the place of the other one and calls it as the original.
        for (int i = 0; i < g_ready; i++) if (g_hook[g_hooks + i].fn == fn) { bs_log("%s.%s is hooked twice", cls, name); return false; }
        if (g_hooks + g_ready == HOOKS) { bs_log("too many hooks"); return false; }
        if (sceKernelMprotect(fn, BS_JUMP, 7) < 0) { bs_log("%s.%s cannot be changed", cls, name); return false; }
        struct hook *h = &g_hook[g_hooks + g_ready++];
        *h = (struct hook){ .fn = fn, .size = BS_JUMP };
        memcpy(h->old, fn, BS_JUMP);
        memcpy(original, fn + 6, sizeof(*original));
        bs_write_jump(h->bytes, (uint64_t)hook);
        return true;
    }
    // Hooks of two plugins on one function would work. But it means that a separate copy of an add-on is loaded, too, and then everything happens twice.
    if (bs_is_jump(fn)) { bs_log("another plugin has already changed %s.%s", cls, name); g_taken = true; return false; }
    void *room = NULL;
    if (!g_moved && sceKernelMmap(0, ROOM, 7, 0x1000 | 0x2, -1, 0, &room) >= 0) g_moved = room;
    struct hook *h = &g_hook[g_hooks + g_ready];
    if (!g_moved || g_hooks + g_ready == HOOKS || g_moved_size + BS_MOVED_MAX + BS_JUMP > ROOM) { bs_log("no memory for a hook"); return false; }
    uint8_t *moved = g_moved + g_moved_size;
    int len = bs_relocate(fn, (uint64_t)fn, moved, &h->size, &why);
    if (!len) { bs_log("%s.%s cannot be hooked: %s", cls, name, why); return false; }
    if (sceKernelMprotect(fn, (size_t)h->size, 7) < 0) { bs_log("%s.%s cannot be changed", cls, name); return false; }
    g_moved_size += ((size_t)len + 15) & ~(size_t)15;
    h->fn = fn;
    memcpy(h->old, fn, (size_t)h->size);
    memset(h->bytes, 0x90, sizeof(h->bytes));
    bs_write_jump(h->bytes, (uint64_t)hook);
    *original = moved;
    g_ready++;
    return true;
}

bool bs_hook(const char *cls, const char *name, unsigned argc, void *hook, void **original) { return prepare(cls, name, argc, hook, original, false); }
bool bs_hook_after_others(const char *cls, const char *name, unsigned argc, void *hook, void **original) { return prepare(cls, name, argc, hook, original, true); }

static void *(*g_symbol)(const char *name);
void *bs_runtime(const char *name) { return strncmp(name, "il2cpp_", 7) ? NULL : g_symbol(name); }

// Writes what was prepared, or forgets it.
static void write_hooks(bool wanted) {
    for (int j = 0; wanted && j < g_ready; j++) memcpy(g_hook[g_hooks + j].fn, g_hook[g_hooks + j].bytes, (size_t)g_hook[g_hooks + j].size);
    if (wanted) g_hooks += g_ready;
    g_ready = 0;
}

// ---------------------------------------------------------------- start

extern const struct bs_settings models_settings, camera_settings, replay_settings;
bool page_start(void), models_start(void), camera_start(void), replay_start(void);

enum { MODELS, CAMERA, REPLAY, PAGE, ADDONS };
static const struct { const char *log, *title; bool (*start)(void); } g_addon[ADDONS] = {
    { "MODELS", ORB_MOD_MODELS, models_start }, { "CAMERA", ORB_MOD_CAMERA, camera_start }, { "REPLAY", ORB_MOD_REPLAYS, replay_start }, { "PAGE", "The Mods page", page_start },
};
static bool g_running[ADDONS];

// ---------------------------------------------------------------- the mods on the Mods page, as in the app

static bool (*g_is_on)(const char *key);
static void (*g_turn)(const char *key, bool on);
#define SWITCH(key) \
    static void key##_value(char *out, size_t size) { snprintf(out, size, g_is_on(#key) ? "On" : "Off"); } \
    static void key##_step(int direction) { (void)direction; g_turn(#key, !g_is_on(#key)); }
SWITCH(songs) SWITCH(own_tab) SWITCH(scoresaber) SWITCH(custom_models) SWITCH(replays) SWITCH(camera) SWITCH(mods) SWITCH(skip_health_warning) SWITCH(hide_promotion)
#define ROW(title, key) { .name = title, .value = key##_value, .step = key##_step, .is_switch = true, .at_start = true }

enum { MOST_ROWS = 8, MODS = 7 };
static struct own_mod {  // a struct bs_settings with room for rows
    char mark[16];
    const char *title;
    struct bs_setting list[MOST_ROWS];
} g_mod[MODS] = {
    { BS_SETTINGS_MARK, ORB_MOD_SONGS, { ROW(ORB_TURNED_ON, songs), ROW(ORB_OWN_TAB, own_tab) } },
    { BS_SETTINGS_MARK, ORB_MOD_SCORES, { ROW(ORB_TURNED_ON, scoresaber) } },
    { BS_SETTINGS_MARK, ORB_MOD_MODELS, { ROW(ORB_TURNED_ON, custom_models) } },
    { BS_SETTINGS_MARK, ORB_MOD_REPLAYS, { ROW(ORB_TURNED_ON, replays) } },
    { BS_SETTINGS_MARK, ORB_MOD_CAMERA, { ROW(ORB_TURNED_ON, camera) } },
    { BS_SETTINGS_MARK, ORB_MOD_MAPS, { ROW(ORB_TURNED_ON, mods) } },
    { BS_SETTINGS_MARK, ORB_MOD_MENUS, { ROW(ORB_HEALTH_ROW, skip_health_warning), ROW(ORB_BANNER_ROW, hide_promotion) } },
};

// An add-on that runs adds its own rows below its switch. They work at once, but only while it runs.
static void own_rows(int mod, int addon, const struct bs_settings *more) {
    struct bs_setting *list = g_mod[mod].list;
    memset(list + 1, 0, (MOST_ROWS - 1) * sizeof(*list));
    for (int i = 0; g_running[addon] && more->list[i].name && i < MOST_ROWS - 2; i++) list[1 + i] = more->list[i];
}

const struct bs_settings *bs_own_settings(int n) {
    if (!g_is_on || !g_turn || n < 0 || n >= MODS) return NULL;
    if (!n) own_rows(2, MODELS, &models_settings), own_rows(3, REPLAY, &replay_settings), own_rows(4, CAMERA, &camera_settings);
    _Static_assert(offsetof(struct own_mod, list) == offsetof(struct bs_settings, list), "the same layout");
    return (const struct bs_settings *)&g_mod[n];
}

void addons_start(const struct addons_wanted *wanted, uint64_t text, uint64_t size, void *(*symbol)(const char *name), void (*log)(const char *line),
                  void (*tell)(const char *message)) {
    const bool want[ADDONS] = { wanted->models, wanted->camera, wanted->replays, wanted->page };
    g_log = log, g_text = text, g_text_size = size, g_symbol = symbol;
    g_is_on = wanted->is_on, g_turn = wanted->turn;
    bool runtime = true;
#define X(ret, name, args) if (!(il2cpp_##name = (ret (*) args)symbol("il2cpp_" #name))) { bs_log("not in this game: il2cpp_" #name); runtime = false; }
    BS_IL2CPP(X)
#undef X
    if (runtime) bs_folder(ORB_HOME), bs_folder(ORB_CHOSEN);
    char off[256] = "";
    for (int i = 0; i < ADDONS; i++) {
        if (!want[i]) continue;
        g_loading = g_addon[i].log;
        g_ready = 0;
        if (runtime && g_addon[i].start()) {
            g_running[i] = true;
            bs_log("on, %d functions hooked", g_ready);
            write_hooks(true);
        } else {
            bs_log("off, nothing was changed for it");
            snprintf(off + strlen(off), sizeof(off) - strlen(off), "%s%s", off[0] ? ", " : "", g_addon[i].title);
        }
        write_hooks(false);
    }
    // After OrBeats' own, so that these find the game as it was.
    for (int i = 0, n = runtime ? mods_find() : 0; i < n; i++) {
        g_loading = mods_at(i)->id;
        const bool on = mods_begin(i);
        bs_log(on ? "on, %d functions hooked" : "off, nothing was changed for it", g_ready);
        write_hooks(on);
        if (on) mods_running(i);
        else if (strlen(off) + strlen(mods_at(i)->name) + 3 < sizeof(off)) snprintf(off + strlen(off), sizeof(off) - strlen(off), "%s%s", off[0] ? ", " : "", mods_at(i)->name);
    }
    g_loading = "ADDONS";
    if (!off[0]) return;
    char message[400];
    snprintf(message, sizeof(message), "Turned off: %s.\n%s", off, g_taken ? "Another plugin already does the same." : "This version of the game is different.");
    tell(message);
}

void addons_remove(void) {
    while (g_hooks) { g_hooks--; memcpy(g_hook[g_hooks].fn, g_hook[g_hooks].old, (size_t)g_hook[g_hooks].size); }
    memset(g_running, 0, sizeof(g_running));
}

// ---------------------------------------------------------------- before the engine starts

bool camera_early(int module);  // Whether the TV setting was changed.
void camera_early_end(void);
static void *volatile *g_domain;

void addons_early(int module, void (*log)(const char *line)) {
    g_log = log;
    // il2cpp_domain_get() itself would create the domain too early, so this watches the variable that it reads (mov rax, [rip+d]).
    const uint8_t *code = NULL;
    int32_t distance;
    if (sceKernelDlsym(module, "il2cpp_domain_get", (void **)&code) != 0 || !code || memcmp(code, "\x48\x8b\x05", 3)) {
        bs_log("il2cpp_domain_get looks different, the TV stays as it is");
        return;
    }
    memcpy(&distance, code + 3, 4);
    if (camera_early(module)) g_domain = (void *volatile *)(code + 7 + distance);
}

bool addons_early_done(void) {
    if (!g_domain) return true;
    if (!*g_domain) return false;
    camera_early_end();
    g_domain = NULL;
    return true;
}
