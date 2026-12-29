// The whole main.cpp with a folder on this computer in place of the console: log, start.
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
extern "C" void addons_start(uint64_t, uint64_t, void* (*)(const char*), void (*)(const char*), void (*)(const char*)) {}
extern "C" void addons_remove() {}
extern "C" unsigned mods_for_maps() { return 0; }
const char* addons_option_path(const char* path, int) { return path; }
static bool mods = true;
bool addons_mods() { return mods; }

static void put(const std::string& path, const std::string& text) {
    std::filesystem::create_directories(std::filesystem::path(root + path).parent_path());
    std::ofstream(root + path, std::ios::binary) << text;
}
static std::string get(const std::string& path) {
    std::ifstream in(root + path, std::ios::binary);
    return in ? std::string(std::istreambuf_iterator<char>(in), {}) : "missing";
}

int main(int argc, char** argv) {
    assert(argc == 3);
    root = argv[2];
    const std::string scenario = argv[1];
    std::filesystem::create_directories(root + "/data/orbeats/logs");
    if (scenario == "no-mods") {  // Then nothing of the game is ever looked at.
        mods = false;
        put(LOG_PATH, "before\n");
        assert(module_start(0, nullptr) == 0 && notices.size() == 1 && notices[0].find("OrBeats") == 0);
        assert(get(ORB_LOGS "/game-previous.txt") == "before\n");
        const std::string log = "[  12.345] === OrBeats " PLUGIN_VERSION " started ===\n[  12.345] no mods are installed: the game stays as it is\n";
        assert(get(LOG_PATH) == log);
        Detour_hook_open.StubPtr = (void*)game_open;
        for (int i = 0; i < 3; ++i) assert(open_hook("/app0/anything", 0, 0) == 77);
        assert(get(LOG_PATH) == log && !g_list_hooked && module_stop(0, nullptr) == 0);
        return 0;
    }
    full = scenario == "no-space";
    assert(module_start(0, nullptr) == 0 && notices.size() == 1);
    Detour_hook_open.StubPtr = (void*)game_open;
    for (int i = 0; i < 3; ++i) assert(open_hook("/app0/anything", 0, 0) == 77);
    if (!full) assert(get(LOG_PATH).find("waiting for the game's code") != std::string::npos);
    assert(!g_refused && !g_list_hooked);  // Waiting for the game's code has no limit.
    assert(get(LOG_PATH).size() < 1000);  // Opened files are not logged,
    assert(std::string(g_opened, (size_t)g_opened_size) == "[  12.345] anything\n[  12.345] anything\n[  12.345] anything\n");  // but noted with their time.
}
