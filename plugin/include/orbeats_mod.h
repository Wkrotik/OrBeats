// Everything a mod for OrBeats needs. A mod is a small GoldHEN plugin that exports one `struct orb_mod`. OrBeats finds it, starts it on the game's
// thread before the first menu, and gives it the functions below, so a mod has no code of its own for names, hooks, files or menus.
//
//     static void (*o_explosion)(void *self, struct vec3 at, const void *method);
//     static void hk_explosion(void *self, struct vec3 at, const void *method) { if (!orb_on(&bombs)) o_explosion(self, at, method); }
//
//     ORB_SWITCH(bombs, "Hide bomb explosions", true)
//     static bool start(void) { return orb->hook("BombExplosionEffect", "SpawnExplosion", 1, (void *)hk_explosion, (void **)&o_explosion); }
//     ORB_MOD("Example", start, &bombs)
//
// Rules: a mod does nothing outside start() and its hooks. start() returns false when something is missing; then none of its hooks are written.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

struct orb_option;
// ---- What OrBeats offers. New functions are only ever added at the end, and `size` tells which ones are there.
struct orb_api {
    uint32_t size;
    void (*log)(const char *id, const char *line);                 // Use orb_log().
    void *(*class_named)(const char *path);                        // "Namespace.Class", or "Namespace.Class/Nested". NULL when missing, as below.
    int (*field)(const char *cls, const char *name);               // The offset of a field in an object, or -1.
    const void *(*method)(const char *cls, const char *name, unsigned arguments);  // The only method with this name and number of arguments.
    // Calls of a game method go to `hook` instead: (self, arguments..., method), without self for a static one. *original is the game's own code, or
    // the hook of another mod. Only in start().
    bool (*hook)(const char *cls, const char *name, unsigned arguments, void *hook, void **original);
    void *(*runtime)(const char *name);                            // A function of the IL2CPP runtime, such as "il2cpp_string_new".
    // Since 0.23.0. Small files in ORB_CHOSEN, separate for each PS4 profile. Read gives the player's own, or else the shared one.
    bool (*option_read)(const char *name, char *out, size_t size);
    void (*option_write)(const char *name, const char *text);
    // Since 0.23.0, for the one mod that shows the options of all others.
    const void *(*rows)(int i);                                    // A struct bs_settings (orbeats_files.h) for each running mod with ORB_SWITCH or ORB_CHOICE. NULL after the last one.
    bool (*defaults)(const void *rows, bool apply);                // Whether these rows can go back to their defaults, and does it.
    int (*preset)(const void *rows);                               // The first row is a list of presets: which one is chosen, the last one shows the other rows. Otherwise -1.
    void (*choose_preset)(int index);
    // Since 0.25.0, for the same mod. `row` counts in the list of these rows.
    const struct orb_option *(*option)(const void *rows, int row);  // The option behind it. NULL for a row that is more than that: use its own functions.
    void (*option_text)(const void *rows, int row, int now, char *out, size_t size);  // How the page writes one of its values.
    void (*option_set)(const void *rows, int row, int now, bool save);  // Counts at once. Without `save` it is lost when the game ends.
};
#define ORB_HAS(member) (orb->size >= offsetof(struct orb_api, member) + sizeof(orb->member))

// ---- Options. OrBeats shows them on its Mods page in the game and saves them. A change counts at once.
struct orb_option {
    const char *key, *name;
    const char *const *values;  // NULL for a switch, a number and a color.
    int count;                  // Of the values; 2 for a switch, ORB_COLORS for a color.
    int now;                    // The default, then what the player chose: a number of a value, 0 and 1, or 0xRRGGBB.
};
#define ORB_SWITCH(id, label, normal) static struct orb_option id = { #id, label, NULL, 2, normal };
#define ORB_CHOICE(id, label, normal, ...) \
    static const char *const id##_values[] = { __VA_ARGS__ }; \
    static struct orb_option id = { #id, label, id##_values, sizeof(id##_values) / sizeof(*id##_values), normal };

// Since OrBeats 0.25.0 ("orbeats" in mod.json): a number with a slider, and a color with the game's color picker. A choice with more than eight values has a
// slider, too. In ORB_MOD they are &id.option for a number and &id for a color.
//     ORB_NUMBER(size, "Size", 100, 50, 200, 5, 0, "%")      50% to 200% in steps of 5; orb_number(&size) is 100.0f.
//     ORB_NUMBER(shift, "Shift", 0, -200, 200, 5, 1, " cm")  One decimal: -20.0 cm to 20.0 cm in steps of 0.5; orb_number(&shift) is 0.0f.
//     ORB_COLOR(tint, "Color", 0xFF8800)                     orb_part(&tint, 0) is its red, 1 its green and 2 its blue, from 0 to 1.
#define ORB_COLORS 0x1000000
struct orb_number { struct orb_option option; int from, step, decimals; const char *unit; };  // The values are from, from + step, ... with that many decimals.
#define ORB_NUMBER(id, label, normal, from, to, step, decimals, unit) \
    _Static_assert((to) - (from) > (step) && ((to) - (from)) % (step) == 0 && ((normal) - (from)) % (step) == 0, "the steps of " #id); \
    static struct orb_number id = { { #id, label, NULL, ((to) - (from)) / (step) + 1, ((normal) - (from)) / (step) }, from, step, decimals, unit };
#define ORB_COLOR(id, label, normal) static struct orb_option id = { #id, label, NULL, ORB_COLORS, normal };
static inline bool orb_is_switch(const struct orb_option *o) { return !o->values && o->count == 2; }
static inline bool orb_is_color(const struct orb_option *o) { return !o->values && o->count == ORB_COLORS; }
static inline bool orb_is_number(const struct orb_option *o) { return !o->values && o->count != 2 && o->count != ORB_COLORS; }
static inline float orb_number(const struct orb_number *n) {
    float value = (float)(n->from + n->option.now * n->step);
    for (int i = 0; i < n->decimals; i++) value /= 10;
    return value;
}
static inline float orb_part(const struct orb_option *color, int part) { return (float)(color->now >> (16 - 8 * part) & 255) / 255; }

// ---- Map mods: what maps can ask for. The three share their code (map-mods/ in the mod repository), and only one of them runs it. OrBeats starts these
// before all others, and leaves out the songs that ask for one that is not there.
#define MAP_MODS_SYMBOL "orbeats_map_mods_v1"
#define MAP_MODS_MARK "map-mods-1"
enum { MAP_NOODLE = 1, MAP_MAPPING = 2, MAP_CHROMA = 4 };  // As in the song list.
struct map_mods { char mark[16]; volatile unsigned works; void (*allow)(unsigned which); };  // works: which ones, in the mod that runs the code; otherwise 0

// ---- The mod that adds songs of its own to the game. Only one can: SongCore. `early` is called before the game runs, before start() and without `orb`;
// `loaded` on the game's thread, after start(), each time the game has loaded its song list. works: as in struct map_mods.
#define ORB_SONGS_SYMBOL "orbeats_songs_v1"
#define ORB_SONGS_MARK "orbeats-songs-1"
struct orb_songs { char mark[16]; void (*early)(void (*log)(const char *line)); void (*loaded)(void *model, unsigned works); };

// ---- For a mod with rows of its own (struct bs_settings): puts back their defaults.
#define ORB_DEFAULTS_SYMBOL "orbeats_defaults_v1"
#define ORB_DEFAULTS(function) __attribute__((visibility("default"))) void (*const orbeats_defaults_v1)(void) = function;

// ---- Mods start in the order GoldHEN loaded them, after the ones for maps. A mod that others build on asks to be earlier: the lowest number is first, the
// usual one is 0. Of two mods that hook the same method, the later one is called first and calls the other as the original.
#define ORB_ORDER_SYMBOL "orbeats_order_v1"
#define ORB_ORDER(number) __attribute__((visibility("default"))) const int orbeats_order_v1 = number;

// ---- The mod
#ifndef ORB_LOADED  // For the rare mod that must act before the game starts: what to do as soon as GoldHEN has loaded it. `orb` is not there yet.
#define ORB_LOADED() ((void)0)
#endif
#ifndef ORB_UNLOADED  // For the rare mod with hooks of its own: how to undo them.
#define ORB_UNLOADED() ((void)0)
#endif
#define ORB_MOD_MARK "orbeats-mod-1"
#define ORB_MOD_SYMBOL "orbeats_mod_v1"
enum { ORB_MOST_OPTIONS = 7, ORB_ALL_OPTIONS = 32 };  // In ORB_MOD, and together with those in ORB_MORE.
struct orb_mod {
    char mark[16];
    const char *id, *name, *version;
    bool (*start)(void);
    const struct orb_api **api;                     // OrBeats fills it in before start().
    struct orb_option *option[ORB_MOST_OPTIONS + 1];  // NULL after the last one.
};
#define ORB_MOD(name_, start_, ...) \
    __attribute__((visibility("default"))) int module_start(size_t size, const void *args) { (void)size, (void)args; ORB_LOADED(); return 0; }  /* The system wants to call these. */ \
    __attribute__((visibility("default"))) int module_stop(size_t size, const void *args) { (void)size, (void)args; ORB_UNLOADED(); return 0; } \
    __attribute__((visibility("default"))) const struct orb_mod orbeats_mod_v1 = { ORB_MOD_MARK, MOD_ID, name_, MOD_VERSION, start_, &orb, { __VA_ARGS__ } };
// Since OrBeats 0.25.0. For a mod with more than seven options: the rest of them, on a line of its own. The page shows them after the others.
#define ORB_MORE_SYMBOL "orbeats_more_v1"
#define ORB_MORE(...) __attribute__((visibility("default"))) struct orb_option *const orbeats_more_v1[] = { __VA_ARGS__, NULL };
#ifdef MOD_ID  // Set by the build of a mod, together with MOD_VERSION.
static const struct orb_api *orb;
static inline void orb_log(const char *line) { orb->log(MOD_ID, line); }  // To /data/orbeats/logs/game.txt.
static inline bool orb_on(const struct orb_option *o) { return o->now != 0; }
#endif

// ---- Shorthands for hooks
#define ORB_FIELD(type, obj, offset) (*(type *)((char *)(obj) + (offset)))
#define ORB_CODE(m, ret, ...) ((ret (*)(__VA_ARGS__, const void *))*(void *const *)(m))  // To call a method: ORB_CODE(m, void, void *, float)(self, 1.0f, m)
struct vec3 { float x, y, z; };
struct quat { float x, y, z, w; };
