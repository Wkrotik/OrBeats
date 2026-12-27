// The whole main.cpp with a folder on this computer in place of the console: settings, log, start.
#include <assert.h>
#include <errno.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include <sys/stat.h>
#include <unistd.h>
#define open original_open  // main.cpp refers to the game's open(), not to ours.
#include "../../src/main.cpp"
#undef open
#include <fcntl.h>
extern "C" int open(const char*, int, ...);

static std::string root;
static std::vector<std::string> notices;
static OrBeatsSettings extras;
static bool full = false;  // No space left on the console.
static int game_open(const char*, int, ...) { return 77; }
static std::string at(const char* path) { return root + path; }
static int result(int value) { return value < 0 ? (int)(0x80020000u | (unsigned)errno) : value; }
extern "C" {
int original_open(const char*, int, ...) { return -1; }
int sceKernelOpen(const char* path, int flags, int mode) { return result(open(at(path).c_str(), flags, mode)); }
int64_t sceKernelRead(int fd, void* out, size_t n) { return read(fd, out, n > 1000 ? 1000 : n); }
int64_t sceKernelWrite(int fd, const void* data, size_t n) { return full && n > 100 ? -1 : write(fd, data, n > 700 ? 700 : n); }
int sceKernelClose(int fd) { return close(fd); }
int sceKernelMmap(void*, size_t n, int, int, int, int64_t, void** out) { return *out = malloc(n), 0; }
int sceKernelMunmap(void* p, size_t) { return free(p), 0; }
int sceKernelChmod(const char*, int) { return 0; }
int sceKernelFchmod(int fd, int mode) { return fchmod(fd, (mode_t)mode); }
int sceKernelStat(const char* path, OrbisKernelStat* out) { return ps4_stat(at(path).c_str(), out); }
uint64_t sceKernelGetProcessTime() { return 12345678; }
int sceKernelMkdir(const char* path, int mode) { return result(mkdir(at(path).c_str(), (mode_t)mode)); }
int sceKernelRename(const char* a, const char* b) { return result(rename(at(a).c_str(), at(b).c_str())); }
int sceKernelUnlink(const char* path) { return result(unlink(at(path).c_str())); }
int sceKernelSendNotificationRequest(int, OrbisNotificationRequest* r, size_t n, int) { assert(n == sizeof *r && r->useIconImageUri == !full); notices.push_back(r->message); return 0; }
int sceKernelGetModuleList(OrbisKernelModule*, size_t, size_t* count) { *count = 0; return 0; }
int sceKernelGetModuleInfo(OrbisKernelModule, OrbisKernelModuleInfo*) { return -1; }
int sceKernelQueryMemoryProtection(void*, void**, void**, int32_t*) { return -1; }
int sceKernelDlsym(OrbisKernelModule, const char*, void**) { return -1; }
int sceKernelMprotect(const void*, size_t, int) { return -1; }
}
void start_extras(const OrBeatsSettings& s, void (*)(const char*), const BsdAdditive::RuntimeLibrary* songs) { assert(songs == &g_library), extras = s; }
bool stop_extras() { return true; }
extern "C" void addons_start(const addons_wanted*, uint64_t, uint64_t, void* (*)(const char*), void (*)(const char*), void (*)(const char*)) {}
extern "C" void addons_remove() {}
bool addons_mods() { return false; }

static void put(const std::string& path, const std::string& text) {
    std::filesystem::create_directories(std::filesystem::path(root + path).parent_path());
    std::ofstream(root + path, std::ios::binary) << text;
}
static std::string get(const std::string& path) {
    std::ifstream in(root + path, std::ios::binary);
    return in ? std::string(std::istreambuf_iterator<char>(in), {}) : "missing";
}

static int installs = 0;
extern "C" bool mods_install(uint64_t, uint64_t, void* (*)(const char*), void (*)(const char*)) { return ++installs == 1; }
extern "C" bool mods_verify() { return true; }
extern "C" void mods_remove() {}

int main(int argc, char** argv) {
    assert(argc == 3);
    root = argv[2];
    const std::string scenario = argv[1];
    std::filesystem::create_directories(root + "/data/orbeats/logs");
    if (scenario == "settings") {
        assert(parse_settings("").songs && parse_settings("not json").scoresaber && parse_settings("{}").own_tab && parse_settings("{\"songs\":true}").songs);
        assert(parse_settings("{}").mods_page && !parse_settings("{}").camera && parse_settings("{\"camera\": true}").camera && !parse_settings("{\"replays\": false}").replays);
        // Changed from the game: one switch, and everything else stays as it was.
        char text[80] = "{\"hide_unsupported\":false,\"mods\":false,\"mods_page\":true}";
        assert(change_setting(text, sizeof text, "mods", true) && !strcmp(text, "{\"hide_unsupported\":false,\"mods\":true,\"mods_page\":true}"));
        assert(change_setting(text, sizeof text, "songs", false) && !strcmp(text, "{\"songs\": false, \"hide_unsupported\":false,\"mods\":true,\"mods_page\":true}"));
        assert(!change_setting(text, 70, "camera", true) && parse_settings(text).mods && !parse_settings(text).songs);
        for (const char* start : {"", "{ }", "damaged"}) {
            strcpy(text, start);
            assert(change_setting(text, sizeof text, "camera", true) && parse_settings(text).camera && change_setting(text, sizeof text, "camera", false) && !parse_settings(text).camera);
        }
        put(ORB_SETTINGS, "{\n  \"songs\": false,\n  \"own_tab\": false,\n  \"scoresaber\":false, \"mods\" : true, \"skip_health_warning\" : true, \"custom_models\": false\n}\n");
        put(LOG_PATH, "before\n");
        assert(module_start(0, nullptr) == 0);
        assert(!g_settings.songs && !g_settings.own_tab && !extras.scoresaber && extras.skip_health_warning && extras.hide_promotion);
        assert(get(ORB_LOGS "/game-previous.txt") == "before\n");
        assert(get(LOG_PATH) == "[  12.345] === OrBeats " PLUGIN_VERSION " started ===\n[  12.345] settings: songs=0 own_tab=0 scoresaber=0 skip_health_warning=1 hide_promotion=1 mods=1 mods_page=1 custom_models=0 replays=1 camera=0\n");
        assert(notices.size() == 1 && notices[0].find("turned off") != std::string::npos);
        assert(module_stop(0, nullptr) == 0);
        return 0;
    }
    full = scenario == "no-space";
    assert(module_start(0, nullptr) == 0 && notices.size() == 1 && g_settings.songs && extras.scoresaber);
    Detour_hook_open.StubPtr = (void*)game_open;
    for (int i = 0; i < 3; ++i) assert(open_hook("/app0/anything", 0, 0) == 77);
    if (!full) assert(get(LOG_PATH).find("module unavailable") != std::string::npos);  // The songs were tried.
    assert(!g_additive_attempts);  // Waiting for the game's code has no limit.
    assert(get(LOG_PATH).size() < 1000);  // Opened files are not logged,
    assert(std::string(g_opened, (size_t)g_opened_size) == "[  12.345] anything\n[  12.345] anything\n[  12.345] anything\n");  // but noted with their time.
}
