// The add-ons inside the game: the Mods page and custom models. They also start separate mods. See README.md.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
struct addons_wanted {
    bool page, models;
    // The switches in settings.json by their names there, as they will be at the next start. For the Mods page.
    bool (*is_on)(const char *key);
    void (*turn)(const char *key, bool on);
};

// Which mods for maps run: 1 Noodle Extensions, 2 Mapping Extensions, 4 Chroma. After addons_start().
unsigned mods_for_maps(void);
// Call it once on the game's thread, as soon as the game's classes exist and before there is a menu. `symbol` finds il2cpp_... functions, `log`
// takes one line, `tell` shows the player a message. An add-on that does not find everything it needs changes nothing.
void addons_start(const struct addons_wanted *wanted, uint64_t text, uint64_t size, void *(*symbol)(const char *name), void (*log)(const char *line),
                  void (*tell)(const char *message));
bool addons_mods(void);    // Whether mods from the mod repository are installed. They need addons_start(), too.
const char *addons_option_path(const char *path, int flags);  // Direct opens of a mod's registered settings file.
void addons_remove(void);  // When the plugin is unloaded.
#ifdef __cplusplus
}
#endif
