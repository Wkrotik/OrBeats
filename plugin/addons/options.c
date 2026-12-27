// Options belong to the PS4 profile that started the game. Installed content stays shared.
// SPDX-License-Identifier: GPL-3.0-only
#define ADDON "OPTIONS"
#include "addons.h"
#include "base.h"
#include "mods.h"

static char g_own[64];  // Empty if the system did not identify the player.

void bs_options_start(void) {
    int code = -1, player = 0;
    int (*initial_user)(int *) = NULL;
    g_own[0] = 0;
    // Only query the service the game already uses. Do not load or start it here.
    for (int h = 0; h < 1024 && !initial_user; h++)
        if (sceKernelDlsym(h, "sceUserServiceGetInitialUser", (void **)&initial_user) != 0) initial_user = NULL;
    if (initial_user) code = initial_user(&player);
    if (code >= 0 && ORB_IS_PROFILE(player)) snprintf(g_own, sizeof(g_own), ORB_CHOSEN_OWN, (unsigned)player);
    if (g_own[0]) bs_log("using PS4 profile"); else bs_log("shared by all profiles: the PS4 did not say who plays (%#x)", (unsigned)code);
}

bool bs_option_read(const char *name, char *out, size_t size) {
    char path[160];
    if (g_own[0]) {
        snprintf(path, sizeof(path), "%s/%s", g_own, name);
        if (bs_read_text(path, out, size)) return true;
    }
    snprintf(path, sizeof(path), ORB_CHOSEN "/%s", name);
    return bs_read_text(path, out, size);
}

void bs_option_write(const char *name, const char *text) {
    char path[160];
    if (g_own[0]) bs_folder(g_own);
    snprintf(path, sizeof(path), "%s/%s", g_own[0] ? g_own : ORB_CHOSEN, name);
    bs_write_text(path, text);
}

// Mods with custom rows (e.g. TV Camera) open their own mod-<id>.txt directly. Never swap a profile's
// contents into the shared file, even temporarily. Publish exact paths once, before the mod starts.
static struct route { char shared[128], own[128]; bool use_own; } g_route[INSTALLED_MODS];
static int g_routes;

void bs_option_register(const char *name) {
    if (!g_own[0]) return;
    int i = __atomic_load_n(&g_routes, __ATOMIC_RELAXED);
    if (i == INSTALLED_MODS) return;
    struct route *r = &g_route[i];
    bs_folder(g_own);
    snprintf(r->shared, sizeof(r->shared), ORB_CHOSEN "/%s", name);
    snprintf(r->own, sizeof(r->own), "%s/%s", g_own, name);
    char text[1024];
    r->use_own = bs_read_text(r->own, text, sizeof(text));
    __atomic_store_n(&g_routes, i + 1, __ATOMIC_RELEASE);
}

// In the existing open hook, on any thread. No I/O or allocation here. Read the shared default
// until the first write; even a failed write must never be retried against the shared file.
const char *addons_option_path(const char *path, int flags) {
    int count = __atomic_load_n(&g_routes, __ATOMIC_ACQUIRE);
    for (int i = 0; i < count; i++) {
        struct route *r = &g_route[i];
        if (strcmp(path, r->shared)) continue;
        if (flags & (3 | 0x200 | 0x400)) __atomic_store_n(&r->use_own, true, __ATOMIC_RELAXED);  // write, create or truncate
        return __atomic_load_n(&r->use_own, __ATOMIC_RELAXED) ? r->own : path;
    }
    return path;
}
