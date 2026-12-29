// How a mod offers settings of its own kind to the Mods page. It exports one struct bs_settings under the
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
