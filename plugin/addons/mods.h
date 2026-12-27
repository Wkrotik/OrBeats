// Mods from the mod repository: separate GoldHEN plugins that OrBeats finds, starts and gives a place on the Mods page.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "../include/orbeats_mod.h"

enum { INSTALLED_MODS = 32 };
unsigned mods_for_maps(void);                   // MAP_NOODLE and so on: which of them run.
int mods_find(void);                            // How many are loaded.
const struct orb_mod *mods_at(int i);
bool mods_begin(int i);                         // Calls its start(). Its hooks are only prepared then.
void mods_running(int i);                       // It works: its options belong on the Mods page.
const struct bs_settings *mods_settings(int i);  // The i-th one of those, or NULL.
bool mods_defaults(const struct bs_settings *settings, bool apply);  // Has declared defaults; apply them if asked.
