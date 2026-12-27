// Experimental: Noodle Extensions, Mapping Extensions and Chroma for songs whose charts say that they use them. See README.md.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
// Call it while the game waits. `symbol` finds il2cpp_... functions, `log` takes one line. False: not one byte of the game was changed.
bool mods_install(uint64_t base, uint64_t size, void *(*symbol)(const char *name), void (*log)(const char *line));
// Call it on the game's thread as soon as its classes exist, before any song is played: compares the addresses and offsets with the game's own names.
// False: the mods stay off from now on.
bool mods_verify(void);
void mods_remove(void);  // When the plugin is unloaded.
#ifdef __cplusplus
}
#endif
