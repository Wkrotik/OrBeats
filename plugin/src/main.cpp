// OrBeats for Beat Saber on PS4 (CUSA12878, version 2.04), a GoldHEN plugin.
//
// It finds the mods that OrBeats Manager installed, starts them at the right moment and offers them what they share. SongCore, a mod, adds the songs.
// Everything is read once, when the game starts, and nothing in the game's own files is changed.
//
// Based on Beat Saber Deluxe by Chris Primeish and contributors (GPL-3.0).
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <orbis/libkernel.h>
#include <GoldHEN/Common.h>
#include "additive_module_symbols.h"
#include "orbeats_branding.h"
#include "../addons/addons.h"
#include "orbeats_mod.h"
#include "folders.h"

#define LOG_PATH ORB_LOGS "/game.txt"

// The app looks for these marks to see what a plugin file can do.
extern "C" __attribute__((used)) const char orbeats_features[] = "ORB_HOME_V1 ORB_RUNTIME_V1";

static void log_write(const char* message) {
    int fd = sceKernelOpen(LOG_PATH, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0) return;
    sceKernelFchmod(fd, 0644);  // GoldHEN can create files that nobody may read.
    char time[32];
    const uint64_t now = sceKernelGetProcessTime() / 1000;  // Since the game was started.
    const int size = snprintf(time, sizeof time, "[%4u.%03u] ", (unsigned)(now / 1000), (unsigned)(now % 1000));
    sceKernelWrite(fd, time, (size_t)size);
    sceKernelWrite(fd, message, strlen(message));
    sceKernelWrite(fd, "\n", 1);
    sceKernelClose(fd);
}

// ---- How long the start takes -------------------------------------------------------------------

// When the game opened which of its files, to see where the time goes until the menu is there. Kept in memory while the game starts.
static char g_opened[65536];
static volatile int g_opened_size = 0;
static bool g_opened_saved = false;
static void note_open(const char* path) {
    if (g_opened_saved) return;
    char line[160];
    const uint64_t now = sceKernelGetProcessTime() / 1000;
    int size = snprintf(line, sizeof line, "[%4u.%03u] %s", (unsigned)(now / 1000), (unsigned)(now % 1000), path);
    if (size >= (int)sizeof line) size = (int)sizeof line - 1;
    line[size++] = '\n';
    const int at = __sync_fetch_and_add(&g_opened_size, size);
    if (at + size <= (int)sizeof g_opened) memcpy(g_opened + at, line, (size_t)size);
}
static void save_opened(bool last) {
    if (g_opened_saved) return;
    g_opened_saved = last;
    int size = g_opened_size;
    if (size > (int)sizeof g_opened) size = (int)sizeof g_opened;
    int fd = sceKernelOpen(ORB_LOGS "/start-times.txt", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    sceKernelFchmod(fd, 0644);
    sceKernelWrite(fd, g_opened, (size_t)size);
    sceKernelClose(fd);
}

// ---- The game's code ---------------------------------------------------------------------------

static Detour g_list_detour;
static bool g_list_hooked = false, g_refused = false;
static OrbisKernelModule g_game_module = -1;
static OrbisKernelModuleInfo g_game_module_info;
static bool game_module_executable(const void* context, const void* address) {
    const OrbisKernelModuleInfo* info = (const OrbisKernelModuleInfo*)context;
    if (!info || !address || !info->segmentCount || info->segmentCount > 4) return false;
    const uint64_t value = (uint64_t)address;
    for (uint32_t i = 0; i < info->segmentCount; ++i) {
        const OrbisKernelModuleSegmentInfo& segment = info->segmentInfo[i];
        const uint64_t begin = (uint64_t)segment.address;
        // PS4 protection flags: readable=1, executable=4. Subtraction avoids
        // wraparound when checking range end. Reject cross-module results.
        if ((segment.prot & 5) == 5 && value >= begin && value - begin < segment.size) return true;
    }
    return false;
}
static uint64_t game_find_module(void) {
    g_game_module = -1;
    memset(&g_game_module_info, 0, sizeof(g_game_module_info));
    OrbisKernelModule modules[256];
    size_t available = 0;
    if (sceKernelGetModuleList(modules, 256, &available) < 0 || available > 256) return 0;
    int matches = 0;
    for (size_t i = 0; i < available; ++i) {
        OrbisKernelModuleInfo info;
        memset(&info, 0, sizeof(info)); info.size = sizeof(info);
        if (sceKernelGetModuleInfo(modules[i], &info) < 0) continue;
        if (strcmp(info.name, "Il2CppUserAssemblies.prx") != 0) continue;
        if (++matches != 1 || modules[i] < 0 || !info.segmentCount || info.segmentCount > 4 ||
            !game_module_executable(&info, info.segmentInfo[0].address)) {
            g_game_module = -1;
            return 0;
        }
        g_game_module = modules[i]; g_game_module_info = info;
    }
    return matches == 1 ? (uint64_t)g_game_module_info.segmentInfo[0].address : 0;
}
static void* game_resolve(const char* name) {
    return BsdAdditive::module_symbol(g_game_module, name, sceKernelDlsym,
                                      game_module_executable, &g_game_module_info);
}

static int game_code_matches(uint64_t address, const unsigned char* expected, size_t size) {
    void *start = NULL, *end = NULL;
    int32_t prot = 0;
    if (sceKernelQueryMemoryProtection((void*)address, &start, &end, &prot) < 0) return 0;
    if ((prot & 5) != 5 || address < (uint64_t)start || address > (uint64_t)end
        || size > (uint64_t)end - address) return 0;
    return memcmp((void*)address, expected, size) == 0;
}

// ---- Mods --------------------------------------------------------------------------------------

static void notify(const char* message, bool logo);
static bool has_mods() {
    static const bool any = addons_mods();
    return any;
}
// The mod that adds songs, if there is one. Two of them would add everything twice, so only the first one counts.
static const orb_songs* songs_mod() {
    static const orb_songs* found = NULL;
    static bool looked = false;
    if (looked) return found;
    looked = true;
    for (int h = 0; h < 1024; ++h) {
        const orb_songs* one = NULL;
        if (sceKernelDlsym(h, ORB_SONGS_SYMBOL, (void**)&one) != 0 || !one || memcmp(one->mark, ORB_SONGS_MARK, sizeof ORB_SONGS_MARK) || !one->early || !one->loaded) continue;
        if (!found) found = one;
        else if (one != found) log_write("another mod for songs is installed, too, and is not used");
    }
    return found;
}
// On the game's thread, once, when its classes exist and none of the code that gets hooks has run.
static void start_addons() {
    static bool started = false;
    if (started || !has_mods()) return;
    started = true;
    const OrbisKernelModuleSegmentInfo& code = g_game_module_info.segmentInfo[0];
    addons_start((uint64_t)code.address, code.size, game_resolve, log_write, [](const char* message) { notify(message, false); });
}
static void list_hook(void* model, const void* method) {
    log_write("the game loads its song list");
    Detour_Stub(&g_list_detour, void (*)(void*, const void*), model, method);
    log_write("the game's song list is loaded");
    save_opened(false);
    start_addons();
    if (const orb_songs* songs = songs_mod()) songs->loaded(model, mods_for_maps());
}
__attribute__((noinline))  // Its large stack frame is not for every open() of the game.
static void try_install_hook(void) {
    if (g_list_hooked || g_refused || !has_mods()) return;
    const uint64_t base = game_find_module();
    if (!base) {  // Other plugins and the game can open any number of files before the game's code is there.
        static bool said = false;
        if (!said) log_write("waiting for the game's code");
        said = true;
        return;
    }
    // Only this known method of CUSA12878 2.04 is accepted. All 17 bytes are complete push/mov/sub instructions, with NO relative
    // branches or RIP-relative operands. SDK's 14-byte jump copies 17 bytes.
    static const unsigned char prologue[] = {0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56,
        0x41,0x55,0x41,0x54,0x53,0x48,0x83,0xec,0x38};
    if (!game_code_matches(base + 0x986e00, prologue, sizeof(prologue))) {
        log_write("refused: unknown/already-patched method bytes; no code changed, no mods");
        g_refused = true;
        return;
    }
    Detour_Construct(&g_list_detour, DetourMode_x64);
    if (!Detour_DetourFunction(&g_list_detour, base + 0x986e00, (void*)list_hook)) {
        log_write("no memory for the hook; no mods");
        g_refused = true;
        return;
    }
    g_list_hooked = true;
    char message[128];
    snprintf(message, sizeof message, "the game's code is there: module=%d base=0x%lx", g_game_module, (unsigned long)base);
    log_write(message);
    if (const orb_songs* songs = songs_mod()) songs->early(log_write);
    else log_write("no mod for songs is installed: only the game's own songs");
}

// ---- Start --------------------------------------------------------------------------------------

static Detour Detour_hook_open;  // HOOK_CONTINUE expects this name.

// The game's code is loaded after its plugins. Its first own files after that are a good moment to continue: the game waits for them, and nothing of
// the code that gets hooks is running yet. Our helper thread and other plugins open files too, which would do it while the game goes on.
static int open_hook(const char* path, int flags, int mode) {
    static int inside = 0;
    if (path && !strncmp(path, "/app0/", 6)) {
        note_open(path + 6);
        if (!__sync_lock_test_and_set(&inside, 1)) {
            try_install_hook();
            if (!g_opened_saved && sceKernelGetProcessTime() > 180000000) save_opened(true);  // The menu has been there for a while.
            __sync_lock_release(&inside);
        }
    }
    if (path && !strncmp(path, ORB_CHOSEN "/mod-", sizeof(ORB_CHOSEN "/mod-") - 1)) path = addons_option_path(path, flags);
    // The "..." matters: the system's open() has it too and expects the caller to say how many vector registers hold arguments.
    return HOOK_CONTINUE(hook_open, int (*)(const char*, int, ...), path, flags, mode);
}
extern "C" int open(const char* path, int flags, ...);

// The shell needs a file URI. Failure only loses the picture of the message.
static bool prepare_notification_icon(void) {
    static unsigned char have[4096];
    int fd = sceKernelOpen(ORB_ICON, O_RDONLY, 0);
    if (fd >= 0) {
        size_t at = 0;
        int64_t n;
        bool same = true;
        while (same && (n = (int64_t)sceKernelRead(fd, have, sizeof have)) > 0) same = at + (size_t)n <= OrBeatsBrand::kLogoBytes && !memcmp(have, OrBeatsBrand::kLogoPng + at, (size_t)n), at += (size_t)n;
        sceKernelClose(fd);
        if (same && at == OrBeatsBrand::kLogoBytes) return true;
    }
    sceKernelUnlink(ORB_ICON ".new");  // Left over when the console lost power.
    fd = sceKernelOpen(ORB_ICON ".new", O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (fd < 0) return false;
    size_t at = 0;
    while (at < OrBeatsBrand::kLogoBytes) {
        int64_t n = (int64_t)sceKernelWrite(fd, OrBeatsBrand::kLogoPng + at, OrBeatsBrand::kLogoBytes - at);
        if (n <= 0 || (uint64_t)n > OrBeatsBrand::kLogoBytes - at) break;
        at += (size_t)n;
    }
    if (sceKernelClose(fd) == 0 && at == OrBeatsBrand::kLogoBytes && sceKernelRename(ORB_ICON ".new", ORB_ICON) == 0) return true;
    sceKernelUnlink(ORB_ICON ".new");
    return false;
}
static void notify(const char* message, bool logo) {
    OrbisNotificationRequest request;
    memset(&request, 0, sizeof request);
    request.type = (OrbisNotificationRequestType)0;
    request.targetId = -1;
    snprintf(request.message, sizeof request.message, "%s", message);
    if (logo && prepare_notification_icon()) {
        request.useIconImageUri = 1;
        snprintf(request.iconUri, sizeof request.iconUri, "file://" ORB_ICON);
    }
    sceKernelSendNotificationRequest(0, &request, sizeof request, 0);
}

extern "C" int module_start(size_t, const void*) {
    static const char* const folders[] = {ORB_HOME, ORB_LOGS};
    for (const char* folder : folders)
        if (sceKernelMkdir(folder, 0777) >= 0) sceKernelChmod(folder, 0777);  // The app writes there, too.
    sceKernelRename(LOG_PATH, ORB_LOGS "/game-previous.txt");  // One log per start, and the one before it.
    log_write("=== OrBeats " PLUGIN_VERSION " started ===");
    if (!has_mods()) log_write("no mods are installed: the game stays as it is");
    notify("OrBeats " PLUGIN_VERSION "\nBy Wkrotik", true);
    // Not earlier, so that nothing above goes through the hook.
    Detour_Construct(&Detour_hook_open, DetourMode_x64);
    if (!Detour_DetourFunction(&Detour_hook_open, (uint64_t)(void*)&open, (void*)open_hook)) log_write("the system's open() could not be hooked: no mods");
    return 0;
}

extern "C" int module_stop(size_t, const void*) {
    if (g_list_hooked) Detour_RestoreFunction(&g_list_detour);
    g_list_hooked = false;
    addons_remove();
    return 0;
}
