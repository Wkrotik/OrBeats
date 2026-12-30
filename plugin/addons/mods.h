// Mods from the mod repository: separate GoldHEN plugins that OrBeats finds, starts and gives a place on the Mods page.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "../include/orbeats_mod.h"

enum { INSTALLED_MODS = 64 };
unsigned mods_for_maps(void);                   // MAP_NOODLE and so on: which of them run.
int mods_map_count(void);  // Prefix that must see unmodified game code.
int mods_find(void);                            // How many are loaded.
int mods_count(void);                           // The same number, later.
const struct orb_mod *mods_at(int i);
bool mods_begin(int i);                         // Calls its start(). Its hooks are only prepared then.
void mods_running(int i);                       // It works: its options belong on the Mods page.
const struct bs_settings *mods_settings(int i);  // The i-th one of those, or NULL.
int mods_preset(const struct bs_settings *settings);  // -1 if no preset picker, 3 for Custom.
void mods_choose_preset(int index);
const struct orb_option *mods_option(const struct bs_settings *settings, int row);  // As in struct orb_api.
void mods_option_text(const struct bs_settings *settings, int row, int now, char *out, size_t size);
void mods_option_set(const struct bs_settings *settings, int row, int now, bool keep);
bool mods_defaults(const struct bs_settings *settings, bool apply);  // Has declared defaults; apply them if asked.
