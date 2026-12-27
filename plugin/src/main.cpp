// OrBeats for Beat Saber on PS4 (CUSA12878, version 2.04), a GoldHEN plugin.
//
// It adds the songs that the OrBeats app installed, in a tab of their own, and starts the extras (extras.cpp).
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
#include "additive_song_packs.h"
#include "additive_module_symbols.h"
#include "additive_probe_level.h"
#include "additive_local_content.h"
#include "additive_menu_profile.h"
#include "additive_runtime_library.h"
#include "additive_menu_files.h"
#include "extras.h"
#include "orbeats_branding.h"
#include "../addons/addons.h"
#include "../mods/mods.h"
#include "folders.h"
#include "playlists.h"
#include "settings.h"
#include "song_tab.h"
#include "verified_files.h"

#define LOG_PATH ORB_LOGS "/game.txt"

// The app looks for these marks to see what a plugin file can do.
extern "C" __attribute__((used)) const char orbeats_features[] = "ORB_MODES_V1 ORB_NATIVE_MAPS_V1 ORB_SETTINGS_V1 ORB_SONGS_500 ORB_ADDONS_V1 ORB_HOME_V1 ORB_MODS_V1";

static OrBeatsSettings g_settings;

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

// ---- Settings ----------------------------------------------------------------------------------

static char g_settings_text[4096];  // settings.json, with what the player changed on the Mods page. It counts from the next start on.
static void read_settings() {
    size_t size = 0;
    int fd = sceKernelOpen(ORB_SETTINGS, O_RDONLY, 0);
    if (fd >= 0) {
        int64_t n;
        while (size < sizeof g_settings_text - 1 && (n = (int64_t)sceKernelRead(fd, g_settings_text + size, sizeof g_settings_text - 1 - size)) > 0) size += (size_t)n;
        sceKernelClose(fd);
    }
    g_settings_text[size] = 0;
    g_settings = parse_settings(g_settings_text);
}
static bool setting_is_on(const char* key) {
    const OrBeatsSettings now = parse_settings(g_settings_text);
    const struct { const char* key; bool on; } all[] = {{"songs", now.songs}, {"own_tab", now.own_tab}, {"scoresaber", now.scoresaber}, {"custom_models", now.custom_models},
        {"replays", now.replays}, {"camera", now.camera}, {"mods", now.mods}, {"skip_health_warning", now.skip_health_warning}, {"hide_promotion", now.hide_promotion}};
    for (const auto& one : all) if (!strcmp(one.key, key)) return one.on;
    return false;
}
static void turn_setting(const char* key, bool on) {
    static char text[sizeof g_settings_text];
    memcpy(text, g_settings_text, sizeof text);
    if (!change_setting(text, sizeof text, key, on)) return log_write("a setting could not be changed");
    int fd = sceKernelOpen(ORB_SETTINGS ".new", O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) return log_write("the settings could not be written");
    sceKernelFchmod(fd, 0666);
    const size_t size = strlen(text);
    const bool written = (int64_t)sceKernelWrite(fd, text, size) == (int64_t)size;
    if (sceKernelClose(fd) < 0 || !written || sceKernelRename(ORB_SETTINGS ".new", ORB_SETTINGS) < 0) {
        sceKernelUnlink(ORB_SETTINGS ".new");
        return log_write("the settings could not be written");
    }
    memcpy(g_settings_text, text, sizeof text);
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

// ---- Songs --------------------------------------------------------------------------------------

// Exp 289: only this known CUSA12878 2.04 method prologue is accepted.
// This is a compatibility guard, NOT a complete module hash/build identity check.
static Detour g_additive_detour;
static BsdAdditive::Api g_additive_api;
static int g_additive_installed = 0;
static int g_additive_attempts = 0;
static int g_additive_busy = 0;
// libc RTLD_DEFAULT did not expose this kernel-loaded game's API exports
// (Exp291). Use only the independently identified Il2Cpp module's handle.
static OrbisKernelModule g_additive_module = -1;
static OrbisKernelModuleInfo g_additive_module_info;
static bool additive_module_executable(const void* context, const void* address) {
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
static uint64_t additive_find_module(void) {
    g_additive_module = -1;
    memset(&g_additive_module_info, 0, sizeof(g_additive_module_info));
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
            !additive_module_executable(&info, info.segmentInfo[0].address)) {
            g_additive_module = -1;
            return 0;
        }
        g_additive_module = modules[i]; g_additive_module_info = info;
    }
    return matches == 1 ? (uint64_t)g_additive_module_info.segmentInfo[0].address : 0;
}
static void* additive_resolve(const char* name) {
    return BsdAdditive::module_symbol(g_additive_module, name, sceKernelDlsym,
                                      additive_module_executable, &g_additive_module_info);
}

static Detour g_probe_load_detour, g_probe_check_detour;
static int g_probe_routes_installed = 0, g_probe_enabled = 0, g_probe_registered = 0;
static BsdAdditive::RuntimeLibrary g_library;
static BsdAdditive::Playlists g_playlists;
static BsdAdditive::MenuMedia g_playlist_art[BsdAdditive::kMaxExtraPacks];
static BsdAdditive::VerifiedFiles g_verified;
static BsdAdditive::ProbeContext g_probe_contexts[BsdAdditive::kMaxGeneratedLevels];
static void* (*g_probe_unbox)(void*) = NULL;
static BsdAdditive::MenuApis g_menu_apis={};
static BsdAdditive::PaletteApis g_palette_apis={};
static BsdAdditive::MediaLoaders g_loaders;
static BsdAdditive::MenuMedia g_pack_art;
// Without the game's loaders every cover and preview stays in memory, so there is only room for the newest songs.
static const size_t kPreloadedSongs=64;
static BsdAdditive::MenuMedia g_menu_media[kPreloadedSongs];
static BsdAdditive::MediaBytes g_menu_song={},g_menu_preview={}; // Of one song at a time.
static int g_menu_enabled=0,g_menu_failed=0;
static int menu_file_open(const char* path){return sceKernelOpen(path,O_RDONLY,0);}
static int64_t menu_file_read(int fd,void* out,size_t n){return sceKernelRead(fd,out,n);}
static void menu_file_close(int fd){sceKernelClose(fd);}
static const BsdAdditive::MenuFileIo kMenuIo={menu_file_open,menu_file_read,menu_file_close,malloc,free};
static int additive_read_menu(const BsdAdditive::MenuFileSpec& spec,BsdAdditive::MediaBytes* out){
    // The pack cover belongs to the plugin, not any song's mutable FTP files.
    if (&spec==&BsdAdditive::kMenuPack) {
        if (!out) return 1;
        if (out->data||out->size) return -1;
        unsigned char* data=(unsigned char*)malloc(OrBeatsBrand::kLogoBytes);
        if (!data) return -1;
        memcpy(data,OrBeatsBrand::kLogoPng,OrBeatsBrand::kLogoBytes);
        out->data=data;out->size=OrBeatsBrand::kLogoBytes;return 1;
    }
    BsdAdditive::MenuFileDiagnostic d;
    int result=BsdAdditive::read_menu_file(kMenuIo,spec,out,&d);
    if(result!=1){
        char message[768];snprintf(message,sizeof(message),
            "[ADDITIVE MEDIA] file refused stage=%s code=0x%lx bytes=%lu/%lu hash=0x%lx expected=0x%lx path=%s",
            d.stage,(unsigned long)d.code,(unsigned long)d.actual,(unsigned long)spec.bytes,
            (unsigned long)d.hash,(unsigned long)spec.fnv,spec.path);
        log_write(message);
    }
    return result;
}
// The shell needs a file URI. Failure only loses the toast icon, never song loading.
static bool prepare_notification_icon(void) {
    const char* path=ORB_ICON;
    const char* temp=ORB_ICON ".new";
    uint64_t hash=UINT64_C(14695981039346656037);
    for(size_t i=0;i<OrBeatsBrand::kLogoBytes;++i){hash^=OrBeatsBrand::kLogoPng[i];hash*=UINT64_C(1099511628211);}
    BsdAdditive::MenuFileDiagnostic diagnostic;
    BsdAdditive::MenuFileSpec wanted={path,OrBeatsBrand::kLogoBytes,hash};
    if(BsdAdditive::read_menu_file(kMenuIo,wanted,NULL,&diagnostic)==1)return true;
    sceKernelUnlink(temp);  // Left over when the console lost power.
    int fd=sceKernelOpen(temp,O_WRONLY|O_CREAT|O_EXCL,0644);
    if(fd<0)return false;
    size_t at=0;
    while(at<OrBeatsBrand::kLogoBytes){
        int64_t n=(int64_t)sceKernelWrite(fd,OrBeatsBrand::kLogoPng+at,OrBeatsBrand::kLogoBytes-at);
        if(n<=0||(uint64_t)n>OrBeatsBrand::kLogoBytes-at)break;
        at+=(size_t)n;
    }
    int closed=sceKernelClose(fd);
    BsdAdditive::MenuFileSpec staged={temp,OrBeatsBrand::kLogoBytes,hash};
    if(at!=OrBeatsBrand::kLogoBytes||closed!=0||
       BsdAdditive::read_menu_file(kMenuIo,staged,NULL,&diagnostic)!=1||sceKernelRename(temp,path)!=0){
        sceKernelUnlink(temp);return false;
    }
    return BsdAdditive::read_menu_file(kMenuIo,wanted,NULL,&diagnostic)==1;
}
static void additive_free_menu_pair(void){
    free((void*)g_menu_song.data);g_menu_song={};
    free((void*)g_menu_preview.data);g_menu_preview={};
}
static const char kVerifiedPath[] = ORB_SONGS "/verified.bin";
// Size and times of a file. False when it is missing or has another size than the song list says.
static bool file_stamp(const char* path, size_t bytes, uint64_t fnv, BsdAdditive::FileStamp* out) {
    int64_t info[32] = {};
    if (sceKernelStat(path, (OrbisKernelStat*)info) < 0) return false;
    // The toolkit's header and the system's own structure put the size 8 bytes apart. The times of change are in front of it in both.
    for (size_t at = 9; at <= 10; ++at) {
        if (info[at] < 0 || (uint64_t)info[at] != bytes) continue;
        *out = {BsdAdditive::VerifiedFiles::digest((const unsigned char*)path, strlen(path)), bytes, fnv,
                info[at - 4] * 1000000000 + info[at - 3], info[at - 2] * 1000000000 + info[at - 1]};
        return true;
    }
    return false;
}
// Runs the full check only for a file that changed since it was last found right.
template <typename Check>
static int verified_once(const char* path, size_t bytes, uint64_t fnv, Check check) {
    BsdAdditive::FileStamp stamp;
    const bool there = file_stamp(path, bytes, fnv, &stamp);
    if (there && g_verified.contains(stamp)) return g_verified.remember(stamp, true), 1;
    const int result = check();
    if (there && result == 1) g_verified.remember(stamp, false);
    return result;
}
static void load_verified(void) {
    static unsigned char bytes[BsdAdditive::VerifiedFiles::kMostBytes + 1];
    int fd = sceKernelOpen(kVerifiedPath, O_RDONLY, 0);
    if (fd < 0) return;
    size_t size = 0;
    int64_t n;
    while (size < sizeof bytes && (n = (int64_t)sceKernelRead(fd, bytes + size, sizeof bytes - size)) > 0) size += (size_t)n;
    sceKernelClose(fd);
    g_verified.read(bytes, size);
}
static void save_verified(void) {
    if (!g_verified.changed) return;
    static unsigned char bytes[BsdAdditive::VerifiedFiles::kMostBytes];
    const size_t size = g_verified.write(bytes);
    int fd = sceKernelOpen(kVerifiedPath, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    sceKernelFchmod(fd, 0644);
    sceKernelWrite(fd, bytes, size);  // Cut short, it doesn't match its own checksum and is not used.
    sceKernelClose(fd);
}
// 1 when a song's file is there and right, 0 when it is missing, -1 when it is damaged. FNV finds damage by accident;
// the app has compared SHA-256 and read everything back when it installed the song.
static int additive_one_file_state(const BsdAdditive::ReviewedSong& song) {
    int fd=sceKernelOpen(song.path,O_RDONLY,0);
    if(fd==(int)0x80020002) return 0; // ENOENT
    if(fd<0) return -1;
    static unsigned char bytes[262144];uint64_t hash=UINT64_C(14695981039346656037);
    size_t total=0;int64_t n=0;
    while((n=sceKernelRead(fd,bytes,sizeof(bytes)))>0){
        total+=(size_t)n;if(total>song.bytes)break;
        hash=BsdAdditive::probe_fnv_update(hash,bytes,(size_t)n);
    }
    sceKernelClose(fd);
    return n==0 && total==song.bytes && hash==song.fnv ? 1 : -1;
}
// A whole file, in memory of its own: the game's heap is nearly full. NULL when it can't be read or is larger than `most`.
struct WholeFile {
    unsigned char* bytes = NULL;
    size_t size = 0, mapped = 0;
    ~WholeFile() { if (bytes) sceKernelMunmap(bytes, mapped); }
    bool read(int fd, size_t most) {
        void* memory = NULL;
        mapped = (most + 1 + 0x3FFF) & ~(size_t)0x3FFF;
        if (sceKernelMmap(NULL, mapped, 3, 0x1002, -1, 0, &memory) < 0 || !memory) return false;
        bytes = (unsigned char*)memory;
        int64_t n = 0;
        while (size <= most && (n = (int64_t)sceKernelRead(fd, bytes + size, most + 1 - size)) > 0) size += (size_t)n;
        return n == 0 && size <= most;
    }
};
static int additive_load_library(void){
    int fd=sceKernelOpen(BsdAdditive::kLibraryPath,O_RDONLY,0);
    if(fd==(int)0x80020002){g_library.count=0;return 0;} // Nothing installed yet.
    if(fd<0)return -1;
    WholeFile file;
    bool valid=file.read(fd,BsdAdditive::kLibraryMaxBytes);
    sceKernelClose(fd);
    valid=valid&&BsdAdditive::decode_library(g_library,file.bytes,file.size);
    return valid?1:-1; // Present invalid manifest never falls back to compiled songs.
}
template <typename Keep>
static void keep_songs(Keep keep) {
    size_t kept = 0;
    for (size_t i = 0; i < g_library.count; ++i) {
        if (!keep(i)) continue;
        g_library.songs[kept] = g_library.songs[i], g_library.approved[kept] = g_library.approved[i], g_library.mods[kept] = g_library.mods[i];
        g_probe_contexts[kept++] = g_probe_contexts[i];
    }
    g_library.count = kept;
}
static void notify(const char* message, bool logo);
// A song whose file is missing or damaged is never shown. The others are.
static void leave_out_damaged_songs(void) {
    static bool good[BsdAdditive::kMaxGeneratedLevels];
    size_t damaged = 0;
    char message[256];
    for (size_t i = 0; i < g_library.count; ++i) {
        const BsdAdditive::ReviewedSong& song = g_library.songs[i];
        const int state = verified_once(song.path, song.bytes, song.fnv, [&] { return additive_one_file_state(song); });
        good[i] = state == 1;
        if (good[i]) continue;
        if (++damaged > 10) continue;  // Enough to see what happened.
        snprintf(message, sizeof message, "[SONGS] %s is %s and left out", song.id, state ? "damaged" : "missing");
        log_write(message);
    }
    if (!damaged) return;
    keep_songs([](size_t i) { return good[i]; });
    snprintf(message, sizeof message, "%lu song%s damaged and left out.\nInstall %s again in OrBeats.", (unsigned long)damaged, damaged == 1 ? " is" : "s are", damaged == 1 ? "it" : "them");
    log_write(message);
    notify(message, false);
}
static void load_playlists(void) {
    g_playlists.count = 0;
    if (!g_settings.own_tab) return;
    int fd = sceKernelOpen(BsdAdditive::kPacksPath, O_RDONLY, 0);
    if (fd < 0) return;  // Older versions of the app don't write it.
    WholeFile file;
    bool good = file.read(fd, BsdAdditive::kPacksMaxBytes);
    sceKernelClose(fd);
    good = good && BsdAdditive::decode_playlists(g_playlists, g_library, file.bytes, file.size);
    char message[96];
    snprintf(message, sizeof message, good ? "[TAB] %u packs besides all songs" : "[TAB] packs.bin is damaged; only the pack with all songs", (unsigned)g_playlists.count);
    log_write(message);
}
// The pictures of the playlists. A missing one is no reason to leave out the pack.
static void build_playlist_art(void) {
    for (size_t i = 0; i < g_playlists.count; ++i) {
        if (g_playlist_art[i].state) continue;
        BsdAdditive::MediaBytes png = {};
        if (g_playlists.pictures[i].bytes && additive_read_menu(g_playlists.pictures[i], &png) == 1)
            g_playlists.packs[i].sprite = g_playlist_art[i].picture(g_additive_api, g_menu_apis, png);
        free((void*)png.data);
        if (!g_playlists.packs[i].sprite) log_write("[TAB] a pack has no picture of its own");
    }
}
static int additive_probe_active(void);
// Exact managed ABI: reference arguments are direct objects; CancellationToken
// is a one-pointer VALUE struct, forwarded unchanged in its register.
static void* additive_probe_load(void* self,void* id,void* path,void* asset,
                                 uintptr_t cancel,const void* method) {
    const BsdAdditive::ReviewedSong* song=additive_probe_active()?BsdAdditive::library_song(g_library,g_additive_api,id):NULL;
    if(!song)
        return Detour_Stub(&g_probe_load_detour,void*(*)(void*,void*,void*,void*,uintptr_t,const void*),self,id,path,asset,cancel,method);
    BsdAdditive::Roots roots(g_additive_api);
    void* new_path=g_additive_api.string_new(song->path);
    if(!roots.keep(new_path)) {
        log_write("[ADDITIVE CONTENT] path allocation failed; original loader handles missing file");
        return Detour_Stub(&g_probe_load_detour,void*(*)(void*,void*,void*,void*,uintptr_t,const void*),self,id,path,asset,cancel,method);
    }
    void* new_asset=g_additive_api.string_new(song->asset);
    if(!roots.keep(new_asset))
        return Detour_Stub(&g_probe_load_detour,void*(*)(void*,void*,void*,void*,uintptr_t,const void*),self,id,path,asset,cancel,method);
    log_write("[ADDITIVE CONTENT] load routed OWN ID to verified probe bundle (NOT playback proof)");
    return Detour_Stub(&g_probe_load_detour,void*(*)(void*,void*,void*,void*,uintptr_t,const void*),self,id,new_path,new_asset,cancel,method);
}
static void* additive_probe_check(void* self,void* id,void* path,uintptr_t cancel,const void* method) {
    const BsdAdditive::ReviewedSong* song=additive_probe_active()?BsdAdditive::library_song(g_library,g_additive_api,id):NULL;
    if(!song)
        return Detour_Stub(&g_probe_check_detour,void*(*)(void*,void*,void*,uintptr_t,const void*),self,id,path,cancel,method);
    BsdAdditive::Roots roots(g_additive_api);
    void* new_path=g_additive_api.string_new(song->path);
    if(!roots.keep(new_path))
        return Detour_Stub(&g_probe_check_detour,void*(*)(void*,void*,void*,uintptr_t,const void*),self,id,path,cancel,method);
    log_write("[ADDITIVE CONTENT] existence check routed OWN ID; returning REAL async result");
    return Detour_Stub(&g_probe_check_detour,void*(*)(void*,void*,void*,uintptr_t,const void*),self,id,new_path,cancel,method);
}
static void additive_restore_probe_routes(void){
    if(g_probe_routes_installed&2)Detour_RestoreFunction(&g_probe_check_detour);
    if(g_probe_routes_installed&1)Detour_RestoreFunction(&g_probe_load_detour);
    g_probe_routes_installed=0;g_probe_enabled=0;g_probe_registered=0;
    additive_free_menu_pair();
}
static int additive_probe_active(void){
    return g_settings.songs && g_probe_enabled && g_probe_registered;
}

// ---- The tab (song_tab.h) ---------------------------------------------------------------------

static Detour g_tab_detour;
static BsdAdditive::TabApis g_tab_apis = {};
static BsdAdditive::OwnTab g_tab;
static const void* g_tab_method = NULL;       // Task.FromResult<BeatmapLevelsRepository>
static unsigned char* g_tab_switch = NULL;    // The getter in the game's code, once it may be written.
static bool g_tab_hooked = false, g_tab_on = false, g_tab_asked = false;

static void* tab_from_result(void* result, const void* method) {
    if (!result && method && method == g_tab_method && g_tab.repository) {
        result = g_tab.repository;
        if (!g_tab_asked) g_tab_asked = true, log_write("[TAB] the game asked for the songs of the tab");
    }
    return Detour_Stub(&g_tab_detour, void* (*)(void*, const void*), result, method);
}
static int additive_code_matches(uint64_t address, const unsigned char* expected, size_t size);
// With the other hooks, before the game runs. Changes nothing that can be seen until the songs are ready.
static void prepare_tab(uint64_t base) {
    using namespace BsdAdditive;
    if (!g_settings.own_tab) return;
    if (!additive_code_matches(base + kTabSwitchRva, kTabSwitch, sizeof kTabSwitch) || !additive_code_matches(base + kFromResultRva, kFromResult, sizeof kFromResult))
        return log_write("[TAB] refused: unknown/already-patched method bytes; the songs stay a pack");
    g_tab_apis.get_corlib = (void* (*)())additive_resolve("il2cpp_get_corlib");
    g_tab_apis.class_from_name = g_menu_apis.class_from_name;
    g_tab_apis.class_get_type = g_palette_apis.class_get_type;
    g_tab_apis.type_get_object = g_palette_apis.type_get_object;
    g_tab_apis.method_get_object = (void* (*)(const void*, void*))additive_resolve("il2cpp_method_get_object");
    if (!g_tab_apis.complete()) return log_write("[TAB] refused: a function of the game is missing; the songs stay a pack");
    if (sceKernelMprotect((void*)(base + kTabSwitchRva), sizeof kTabSwitch, 7) < 0) return log_write("[TAB] refused: the switch can't be changed; the songs stay a pack");
    Detour_Construct(&g_tab_detour, DetourMode_x64);
    if (!Detour_DetourFunction(&g_tab_detour, base + kFromResultRva, (void*)tab_from_result)) return log_write("[TAB] refused: no memory for the hook; the songs stay a pack");
    g_tab_hooked = true;
    g_tab_switch = (unsigned char*)(base + kTabSwitchRva);
}
// On the game's thread, before the songs are added: whether they go to the tab.
static bool tab_ready(void* model) {
    if (!g_tab_switch) return false;
    if (!g_tab_method) {
        const void* method = BsdAdditive::repository_from_result(g_additive_api, g_tab_apis, model);
        if (!method || !additive_module_executable(&g_additive_module_info, *(const void* const*)method)) {
            g_tab_switch = NULL;  // The hook stays, but passes everything on.
            log_write("[TAB] refused: the game's list method was not found; the songs stay a pack");
            return false;
        }
        g_tab_method = method;
    }
    return true;
}
static void turn_tab(bool on) {
    if (!g_tab_switch || on == g_tab_on) return;
    memcpy(g_tab_switch, on ? BsdAdditive::kTabSwitchOn : BsdAdditive::kTabSwitch, sizeof BsdAdditive::kTabSwitchOn);
    g_tab_on = on;
}
static BsdAdditive::Result add_songs(void* model,void* const* contexts,bool tab,bool* ready,BsdAdditive::Diagnostic* diagnostic) {
    BsdAdditive::LocalContent local(g_additive_api,g_probe_unbox,g_probe_contexts[0].class_value_size,
        g_library.approved,g_library.count,tab?g_playlists.packs:NULL,tab?g_playlists.count:0);
    BsdAdditive::FactoryBatch batch={contexts,g_library.approved,g_library.count,
        BsdAdditive::prepare_local_content_many,&local};
    BsdAdditive::Result result = BsdAdditive::append_stock_pack(g_additive_api,model,diagnostic,
        g_probe_enabled?BsdAdditive::make_probe_level:NULL,NULL,NULL,NULL,
        g_menu_enabled?g_pack_art.pack_sprite:NULL,g_probe_enabled?&batch:NULL,tab?&g_tab:NULL);
    if(g_probe_enabled)result=local.finish(result,diagnostic);
    *ready=local.ready&&(result==BsdAdditive::Added||result==BsdAdditive::AlreadyPresent);
    return result;
}
static bool g_mods_new = false;  // Hooked, but not yet compared with the game's own names.
static bool uses_mods() {
    for (size_t i = 0; i < g_library.count; ++i)
        if (g_library.mods[i]) return true;
    return false;
}
// Without the mods such a chart can't be played, and one for Mapping Extensions would crash the game.
static void leave_out_mod_songs(const char* why) {
    const size_t all = g_library.count;
    keep_songs([](size_t i) { return !g_library.mods[i]; });
    const size_t kept = g_library.count;
    char message[256];
    snprintf(message, sizeof message, "%lu song%s left out.\n%s", (unsigned long)(all - kept), all - kept == 1 ? " needs mods and was" : "s need mods and were", why);
    log_write(message);
    notify(message, false);
}

static bool has_code(const void* method) {
    return method && additive_module_executable(&g_additive_module_info, *(const void* const*)method);
}
// On the game's thread: how the game gets the covers and previews. False when they can't be shown; no songs are added then.
static bool prepare_media(BsdAdditive::Diagnostic* diagnostic) {
    if (!g_pack_art.state) {
        BsdAdditive::MediaBytes logo = {};
        if (additive_read_menu(BsdAdditive::kMenuPack, &logo) == 1 && !g_pack_art.picture(g_additive_api, g_menu_apis, logo)) log_write("[MEDIA] the pack gets a picture of the game's");
        free((void*)logo.data);
    }
    const bool first = !g_loaders.state;
    if (g_loaders.prepare(g_additive_api, g_menu_apis, has_code)) {
        for (size_t i = 0; i < g_library.count; ++i) {
            g_probe_contexts[i].loaders = &g_loaders;
            g_probe_contexts[i].media_folder = g_library.songs[i].folder;
            g_probe_contexts[i].menu_preview_duration = g_library.songs[i].preview_duration;
        }
        if (first) log_write("[MEDIA] the game loads covers and previews when it needs them");
        return true;
    }
    char message[256];
    if (first) {
        snprintf(message, sizeof message, "[MEDIA] the game's loaders can't be used (%s); covers and previews are loaded now", g_loaders.stage);
        log_write(message);
    }
    if (g_library.count > kPreloadedSongs) {
        const size_t left_out = g_library.count - kPreloadedSongs;
        keep_songs([left_out](size_t i) { return i >= left_out; });  // The newest are at the end.
        snprintf(message, sizeof message, "Only your newest %lu songs are shown.\nThis version of the game has no room for more.", (unsigned long)kPreloadedSongs);
        log_write(message);
        notify(message, false);
        load_playlists();
    }
    for (size_t i = 0; i < g_library.count; ++i) {
        const BsdAdditive::ReviewedSong& song = g_library.songs[i];
        if (!g_menu_media[i].state && (additive_read_menu(song.cover, &g_menu_song) != 1 || additive_read_menu(song.preview, &g_menu_preview) != 1)) return additive_free_menu_pair(), false;
        const BsdAdditive::Result media = g_menu_media[i].build(g_additive_api, g_menu_apis, g_menu_song, g_menu_preview, diagnostic);
        additive_free_menu_pair();  // The game has its own copy.
        if (media != BsdAdditive::Added) {
            snprintf(message, sizeof message, "[MEDIA] refused song=%lu: %s stage=%s; no repository change", (unsigned long)i, BsdAdditive::result_name(media), diagnostic->stage);
            log_write(message);
            return false;
        }
        g_probe_contexts[i].menu_media = g_menu_media[i].preview;
        g_probe_contexts[i].menu_preview_duration = song.preview_duration;
    }
    return true;
}

// ---- The add-ons ----
static bool g_songs_ready = false;
static bool wants_addons() {
    static const bool mods = addons_mods();
    return mods || g_settings.mods_page || g_settings.custom_models || g_settings.replays || g_settings.camera;
}
// On the game's thread, once, when its classes exist and none of the code that gets hooks has run.
static void start_addons() {
    static bool started = false;
    if (started || !wants_addons()) return;
    started = true;
    const addons_wanted wanted = {g_settings.mods_page, g_settings.custom_models, g_settings.camera, g_settings.replays, setting_is_on, turn_setting};
    const OrbisKernelModuleSegmentInfo& code = g_additive_module_info.segmentInfo[0];
    addons_start(&wanted, (uint64_t)code.address, code.size, additive_resolve, log_write, [](const char* message) { notify(message, false); });
}

static void additive_load_all_hook(void* model, const void* method) {
    log_write("the game loads its song list");
    Detour_Stub(&g_additive_detour, void (*)(void*, const void*), model, method);
    log_write("the game's song list is loaded");
    save_opened(false);
    start_addons();
    if (!g_songs_ready || g_menu_failed) return;
    if (__sync_lock_test_and_set(&g_additive_busy, 1)) return;
    if (g_mods_new && (g_mods_new = false, !mods_verify())) {
        leave_out_mod_songs("Mods don't work with this game version.");
        load_playlists();
    }
    if (!g_library.count) { __sync_lock_release(&g_additive_busy); return; }
    BsdAdditive::Diagnostic diagnostic;
    if(g_probe_enabled && g_menu_enabled && !prepare_media(&diagnostic)){
        g_menu_failed=1;g_probe_registered=0;__sync_lock_release(&g_additive_busy);return;
    }
    for(size_t i=0;i<g_library.count;++i)g_probe_contexts[i].characteristic_model=model;
    static void* contexts[BsdAdditive::kMaxGeneratedLevels];
    for(size_t i=0;i<g_library.count;++i)contexts[i]=&g_probe_contexts[i];
    g_probe_registered=0; // clear stale routes before any failed re-registration
    const bool tab=g_probe_enabled && tab_ready(model);
    if(tab){if(g_menu_enabled)build_playlist_art();g_tab.extras=g_playlists.packs;g_tab.extra_count=g_playlists.count;}
    bool ready=false;
    BsdAdditive::Result result=add_songs(model,contexts,tab,&ready,&diagnostic);
    if(tab && g_playlists.count && !ready && result!=BsdAdditive::PublicationUnsafe) {
        char message[256];snprintf(message,sizeof(message),"[TAB] the packs besides all songs were refused: %s; stage=%s",BsdAdditive::result_name(result),diagnostic.stage);log_write(message);
        g_playlists.count=g_tab.extra_count=0;  // Better one pack than none.
        result=add_songs(model,contexts,tab,&ready,&diagnostic);
    }
    if(g_probe_enabled && ready) {
        g_probe_registered=1;
        if(tab){turn_tab(true);log_write("[TAB] the songs have a tab of their own");}
        char msg[160];snprintf(msg,sizeof(msg),"[ADDITIVE CONTENT] registered %lu songs; NOT audio/map gameplay proof",(unsigned long)g_library.count);log_write(msg);
    }
    __sync_lock_release(&g_additive_busy);
    char message[512];
    if(diagnostic.palette_rank>=0){char evidence[320];snprintf(evidence,sizeof(evidence),
        "[ADDITIVE PALETTE ARRAY] rank=%d element=%s.%s count=%lu stored=%lu bounds=%d",
        diagnostic.palette_rank,diagnostic.palette_element_ns?diagnostic.palette_element_ns:"<null>",
        diagnostic.palette_element?diagnostic.palette_element:"<null>",
        (unsigned long)diagnostic.palette_count,(unsigned long)diagnostic.palette_stored,
        diagnostic.palette_bounds?1:0);log_write(evidence);}
    snprintf(message, sizeof(message), "[ADDITIVE] %s; stage=%s repo=%d counts=%lu/%lu/%lu model_count=%d; pack=%s",
        BsdAdditive::result_name(result), diagnostic.stage, diagnostic.repository,
        (unsigned long)diagnostic.counts[0], (unsigned long)diagnostic.counts[1],
        (unsigned long)diagnostic.counts[2], diagnostic.pack_count, BsdAdditive::kPackId);
    log_write(message);
}
static int additive_code_matches(uint64_t address, const unsigned char* expected, size_t size) {
    void *start = NULL, *end = NULL;
    int32_t prot = 0;
    if (sceKernelQueryMemoryProtection((void*)address, &start, &end, &prot) < 0) return 0;
    if ((prot & 5) != 5 || address < (uint64_t)start || address > (uint64_t)end
        || size > (uint64_t)end - address) return 0;
    return memcmp((void*)address, expected, size) == 0;
}
// Everything for the songs that can be done before the game has started. False when it will have none.
static bool prepare_songs(uint64_t base) {
    int library_state=additive_load_library();
    if(library_state<0){log_write("[ADDITIVE LIBRARY] invalid/unreadable manifest; no hooks or registration");return false;}
    if (uses_mods()) {
        if (!g_settings.mods) leave_out_mod_songs("Turn on \"Maps with mods\" in the OrBeats settings to play them.");
        else if (!mods_install(base, g_additive_module_info.segmentInfo[0].size, additive_resolve, log_write)) leave_out_mod_songs("Mods don't work together with this game version or another plugin.");
        else g_mods_new = true;
    }
    if(!g_library.count){log_write("[ADDITIVE LIBRARY] no songs installed");return false;}
    load_verified();
    leave_out_damaged_songs();
    save_verified();
    if(!g_library.count){return false;}
    load_playlists();
    {
        for(size_t i=0;i<g_library.count;++i){
            const BsdAdditive::ReviewedSong& song=g_library.songs[i];
            g_probe_contexts[i].spec={song.id,song.title,song.bpm,song.duration,
                1,song.difficulties,song.author,song.difficulty_mask,song.environment,song.presentation,song.modes};
            g_probe_contexts[i].class_value_size=(int32_t(*)(void*,uint32_t*))additive_resolve("il2cpp_class_value_size");
        }
        g_probe_unbox=(void*(*)(void*))additive_resolve("il2cpp_object_unbox");
        // Both17byte prefixes are complete push/mov/sub instructions only.
        // Do NOT detour GetAssetBundleStreamingAssetsPath(0x977a10): its
        // first14bytes include RIP-relative CMP, which SDK stub cannot relocate.
        static const unsigned char load_prologue[]={0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x53,0x48,0x83,0xec,0x18};
        static const unsigned char check_prologue[]={0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x53,0x48,0x83,0xec,0x58};
        if(!g_probe_contexts[0].class_value_size || !g_probe_unbox ||
           !additive_code_matches(base+0x977d50,load_prologue,sizeof(load_prologue)) ||
           !additive_code_matches(base+0x9784f0,check_prologue,sizeof(check_prologue))){
            log_write("[ADDITIVE CONTENT] extra API/method bytes refused; no registration");
            return false;
        }
        { // Covers and previews are read when the game shows them, or in prepare_media().
            g_menu_apis.domain_get=(void*(*)())additive_resolve("il2cpp_domain_get");
            g_menu_apis.domain_get_assemblies=(const void**(*)(void*,size_t*))additive_resolve("il2cpp_domain_get_assemblies");
            g_menu_apis.assembly_get_image=(void*(*)(const void*))additive_resolve("il2cpp_assembly_get_image");
            g_menu_apis.class_from_name=(void*(*)(void*,const char*,const char*))additive_resolve("il2cpp_class_from_name");
            g_menu_apis.object_unbox=g_probe_unbox;g_menu_apis.class_value_size=g_probe_contexts[0].class_value_size;
            g_menu_apis.field_get_type=(const void*(*)(void*))additive_resolve("il2cpp_field_get_type");
            g_menu_apis.class_from_type=(void*(*)(const void*))additive_resolve("il2cpp_class_from_type");
            g_palette_apis={g_menu_apis.domain_get,g_menu_apis.domain_get_assemblies,
                g_menu_apis.assembly_get_image,g_menu_apis.class_from_name,
                (const void*(*)(void*))additive_resolve("il2cpp_class_get_type"),
                (void*(*)(const void*))additive_resolve("il2cpp_type_get_object")};
            for(size_t i=0;i<g_library.count;++i)g_probe_contexts[i].palette_apis=&g_palette_apis;
            if(!g_menu_apis.domain_get||!g_menu_apis.domain_get_assemblies||!g_menu_apis.assembly_get_image||!g_menu_apis.class_from_name){
                additive_free_menu_pair();log_write("[ADDITIVE MEDIA] public class lookup APIs unavailable; no registration");return false;
            }
            g_menu_enabled=1;
            log_write("[MEDIA] song files verified; covers and previews wait for the game's thread");
        }
        Detour_Construct(&g_probe_load_detour,DetourMode_x64);
        if(!Detour_DetourFunction(&g_probe_load_detour,base+0x977d50,(void*)additive_probe_load)){
            additive_free_menu_pair();log_write("[ADDITIVE CONTENT] load detour allocation failed");return false;
        }
        g_probe_routes_installed=1;
        Detour_Construct(&g_probe_check_detour,DetourMode_x64);
        if(!Detour_DetourFunction(&g_probe_check_detour,base+0x9784f0,(void*)additive_probe_check)){
            additive_restore_probe_routes();
            log_write("[ADDITIVE CONTENT] check detour failed; load detour restored");return false;
        }
        g_probe_routes_installed=3;g_probe_enabled=1;
        prepare_tab(base);
        log_write("[ADDITIVE CONTENT] library bundles verified; exact OWN-ID-only routes armed; no stock path redirect");
    }
    return true;
}
__attribute__((noinline))  // Its large stack frame is not for every open() of the game.
static void try_install_additive_hook(void) {
    if ((!g_settings.songs && !wants_addons()) || g_additive_installed || g_additive_attempts >= 50) return;
    uint64_t base = additive_find_module();
    if (!base) {  // Not an attempt: other plugins and the game can open any number of files before the game's code is there.
        static bool said = false;
        if (!said) log_write("[ADDITIVE] waiting/refused: unique executable Il2CppUserAssemblies.prx module unavailable");
        said = true;
        return;
    }
    ++g_additive_attempts;
    // All 17 bytes are complete push/mov/sub instructions, with NO relative
    // branches or RIP-relative operands. SDK's 14-byte jump copies 17 bytes.
    static const unsigned char prologue[] = {0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56,
        0x41,0x55,0x41,0x54,0x53,0x48,0x83,0xec,0x38};
    static const unsigned char getter[] = {0x48,0x8b,0x47,0x50,0x48,0x8b,0x40,0x10,0xc3};
    if (!additive_code_matches(base + 0x986e00, prologue, sizeof(prologue)) ||
        !additive_code_matches(base + 0x987770, getter, sizeof(getter))) {
        log_write("[ADDITIVE] refused: unknown/already-patched method bytes; no code changed");
        g_additive_attempts = 50;
        return;
    }
    const char* missing = NULL;
    if (!BsdAdditive::resolve_api(g_additive_api, additive_resolve, &missing)) {
        if (g_additive_attempts == 1 || g_additive_attempts == 50) {
            char message[192]; snprintf(message, sizeof(message), "[ADDITIVE] waiting/refused: module=%d API %s unresolved/nonlocal/nonexecutable (attempt %d/50); no fallback", g_additive_module, missing, g_additive_attempts);
            log_write(message);
        }
        return;
    }
    char api_message[192];
    snprintf(api_message, sizeof(api_message), "[ADDITIVE] resolved 20 APIs via sceKernelDlsym; module=%d base=0x%lx (not registration)", g_additive_module, base);
    log_write(api_message);
    g_additive_attempts = 50;
    g_songs_ready = g_settings.songs && prepare_songs(base);
    if (!g_songs_ready && !wants_addons()) return;
    Detour_Construct(&g_additive_detour, DetourMode_x64);
    void* stub = Detour_DetourFunction(&g_additive_detour, base + 0x986e00, (void*)additive_load_all_hook);
    if (!stub) { additive_restore_probe_routes(); log_write("[ADDITIVE] detour allocation failed; no registration attempted"); return; }
    g_additive_installed = 1;
    log_write("[ADDITIVE] post-LoadAll hook armed; awaiting game-thread callback (not proof of registration)");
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
            try_install_additive_hook();
            if (!g_opened_saved && sceKernelGetProcessTime() > 180000000) save_opened(true);  // The menu has been there for a while.
            __sync_lock_release(&inside);
        }
    }
    // The "..." matters: the system's open() has it too and expects the caller to say how many vector registers hold arguments.
    return HOOK_CONTINUE(hook_open, int (*)(const char*, int, ...), path, flags, mode);
}
extern "C" int open(const char* path, int flags, ...);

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
    read_settings();
    char line[256];
    snprintf(line, sizeof line, "settings: songs=%d own_tab=%d scoresaber=%d skip_health_warning=%d hide_promotion=%d mods=%d mods_page=%d custom_models=%d replays=%d camera=%d",
             g_settings.songs, g_settings.own_tab, g_settings.scoresaber, g_settings.skip_health_warning, g_settings.hide_promotion, g_settings.mods, g_settings.mods_page,
             g_settings.custom_models, g_settings.replays, g_settings.camera);
    log_write(line);
    notify(g_settings.songs ? "OrBeats " PLUGIN_VERSION "\nBy Wkrotik" : "OrBeats " PLUGIN_VERSION "\nCustom songs are turned off", true);
    // Not earlier, so that nothing above goes through the hook, and not later: the extras have a thread, which must not open a file meanwhile.
    Detour_Construct(&Detour_hook_open, DetourMode_x64);
    if (!Detour_DetourFunction(&Detour_hook_open, (uint64_t)(void*)&open, (void*)open_hook)) log_write("the system's open() could not be hooked: no songs");
    start_extras(g_settings, log_write, &g_library);
    return 0;
}

extern "C" int module_stop(size_t, const void*) {
    if (!stop_extras()) return -1;  // The game may be inside one of our functions.
    if (g_additive_installed) {
        Detour_RestoreFunction(&g_additive_detour);
        g_additive_installed = 0;
    }
    turn_tab(false);
    if (g_tab_hooked) Detour_RestoreFunction(&g_tab_detour);
    g_tab_hooked = false;
    additive_restore_probe_routes();
    mods_remove();
    addons_remove();
    return 0;
}
