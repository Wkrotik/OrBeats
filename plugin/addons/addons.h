// Starts the mods and gives them what they share. See README.md.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
// Which mods for maps run: 1 Noodle Extensions, 2 Mapping Extensions, 4 Chroma. After addons_start().
unsigned mods_for_maps(void);
// Call it once on the game's thread, as soon as the game's classes exist and before there is a menu. `symbol` finds il2cpp_... functions, `log`
// takes one line, `tell` shows the player a message. A mod that does not find everything it needs changes nothing.
void addons_start(uint64_t text, uint64_t size, void *(*symbol)(const char *name), void (*log)(const char *line),
                  void (*tell)(const char *message));
bool addons_mods(void);    // Whether any are installed.
const char *addons_option_path(const char *path, int flags);  // Direct opens of a mod's registered settings file.
// crash.c: writes where the game crashed to logs/crash.txt and closes it. crash_modules(): again after more modules were loaded.
void crash_start(void (*tell)(const char *message));
void crash_modules(void);
void crash_stop(void);
void addons_remove(void);  // When the plugin is unloaded.
#ifdef __cplusplus
}
#endif
