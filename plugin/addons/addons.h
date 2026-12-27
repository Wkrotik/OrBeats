// The add-ons inside the game: the Mods page, custom models, the camera for the TV, and replays. See README.md.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
struct addons_wanted {
    bool page, models, camera, replays;
    // The switches in settings.json by their names there, as they will be at the next start. For the Mods page.
    bool (*is_on)(const char *key);
    void (*turn)(const char *key, bool on);
};

// For the camera: the engine makes a picture for the TV only when that is switched on while it starts. Call it on a helper thread as soon as the
// game's code is loaded, and then addons_early_done() every millisecond until it says true: a part of the change must be gone before VR starts.
void addons_early(int module, void (*log)(const char *line));
bool addons_early_done(void);

// Call it once on the game's thread, as soon as the game's classes exist and before there is a menu. `symbol` finds il2cpp_... functions, `log`
// takes one line, `tell` shows the player a message. An add-on that does not find everything it needs changes nothing.
void addons_start(const struct addons_wanted *wanted, uint64_t text, uint64_t size, void *(*symbol)(const char *name), void (*log)(const char *line),
                  void (*tell)(const char *message));
bool addons_mods(void);    // Whether mods from the mod repository are installed. They need addons_start(), too.
void addons_remove(void);  // When the plugin is unloaded.
#ifdef __cplusplus
}
#endif
