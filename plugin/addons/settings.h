// How an add-on offers settings to the Mods page. Another GoldHEN plugin can have a button there, too: it exports one struct bs_settings under the
// name BS_SETTINGS_NAME. Only the struct and that name matter.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

struct bs_setting {
    const char *name;                       // NULL ends the list
    void (*value)(char *out, size_t size);  // writes the current value as text; a switch writes On or Off
    union {
        void (*step)(int direction);        // 1: next value, -1: previous one. The mod saves it. Called on the game's main thread
        void (*picture)(void *image);       // for is_picture: gets a UnityEngine.UI.RawImage to fill, every time it is shown
    };
    bool is_switch;                         // shown as a switch, not as < value >
    bool is_picture;                        // a 16:9 picture below the rows, the last in the list. Needs no value
    bool at_start;                          // works from the next start of the game on. The page says so once it is changed
};
struct bs_settings {
    char mark[16];                          // BS_SETTINGS_MARK
    const char *title;                      // the text on the mod's button
    struct bs_setting list[];
};
#define BS_SETTINGS_NAME "bsmod_settings_v3"
#define BS_SETTINGS_MARK "bsmod-settings3"
#define BS_SETTINGS(id, title, ...) const struct bs_settings id = { BS_SETTINGS_MARK, title, { __VA_ARGS__, { .name = NULL } } }

static inline bool bs_is_settings(const struct bs_settings *mod) {
    return !memcmp(mod->mark, BS_SETTINGS_MARK, sizeof(mod->mark)) && mod->title && mod->list[0].name;
}
const struct bs_settings *bs_own_settings(int i);  // Of OrBeats, in the order of the page. NULL after the last one.

// ---- One file out of a folder, or none

enum { BS_FILES = 512, BS_NAME = 64 };
struct bs_pick {
    const char *folder, *ending, *none;   // none: how "no file" is called
    const char *more[2];                  // choices besides the files; "(" comes before every letter
    char now[BS_NAME];                    // file name without its ending; empty: none
    char file[BS_FILES][BS_NAME];
    int count;
};
void bs_pick_step(struct bs_pick *p, int direction);
bool bs_pick_any(struct bs_pick *p, char out[BS_NAME]);  // Any of the files. False when there is none.
void bs_pick_value(const struct bs_pick *p, char *out, size_t size);
bool bs_picks_load(const char *name, struct bs_pick *a, struct bs_pick *b);  // Two picks are two lines of an option file (base.h). False when nothing was saved yet.
void bs_picks_save(const char *name, const struct bs_pick *a, const struct bs_pick *b);
