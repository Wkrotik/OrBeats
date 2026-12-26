// The whole main.cpp with a folder on this computer in place of the console: settings, log, template copy.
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
static int game_open(const char*, int, int) { return 77; }
static std::string at(const char* path) { return root + path; }
static int result(int value) { return value < 0 ? (int)(0x80020000u | (unsigned)errno) : value; }
extern "C" {
int original_open(const char*, int, ...) { return -1; }
int sceKernelOpen(const char* path, int flags, int mode) { return result(open(at(path).c_str(), flags, mode)); }
int64_t sceKernelRead(int fd, void* out, size_t n) { return read(fd, out, n > 1000 ? 1000 : n); }
int64_t sceKernelWrite(int fd, const void* data, size_t n) { return full && n > 100 ? -1 : write(fd, data, n > 700 ? 700 : n); }
int sceKernelClose(int fd) { return close(fd); }
int sceKernelFchmod(int fd, int mode) { return fchmod(fd, (mode_t)mode); }
int sceKernelMkdir(const char* path, int mode) { return result(mkdir(at(path).c_str(), (mode_t)mode)); }
int sceKernelRename(const char* a, const char* b) { return result(rename(at(a).c_str(), at(b).c_str())); }
int sceKernelUnlink(const char* path) { return result(unlink(at(path).c_str())); }
int sceKernelSendNotificationRequest(int, OrbisNotificationRequest* r, size_t n, int) { assert(n == sizeof *r && r->useIconImageUri == !full); notices.push_back(r->message); return 0; }
int sceKernelGetModuleList(OrbisKernelModule*, size_t, size_t* count) { *count = 0; return 0; }
int sceKernelGetModuleInfo(OrbisKernelModule, OrbisKernelModuleInfo*) { return -1; }
int sceKernelQueryMemoryProtection(void*, void**, void**, int32_t*) { return -1; }
int sceKernelDlsym(OrbisKernelModule, const char*, void**) { return -1; }
}
void start_extras(const OrBeatsSettings& s, void (*)(const char*)) { extras = s; }
bool stop_extras() { return true; }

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
    const std::string scenario = argv[1], song = std::string(300000, 'x') + "end";
    const std::string source = scenario == "copy-from-app0" ? "/app0/" TEMPLATE_SONG : "/archive/mount/point/" TEMPLATE_SONG;
    std::filesystem::create_directories(root + "/data/GoldHEN/plugins");
    Detour_hook_open.StubPtr = (void*)game_open;
    if (scenario == "settings") {
        assert(parse_settings("").songs && parse_settings("not json").scoresaber && parse_settings("{\"songs\":true}").songs);
        put(FOLDER "/settings.json", "{\n  \"songs\": false,\n  \"scoresaber\":false, \"skip_health_warning\" : true\n}\n");
        put(LOG_PATH, "before\n");
        assert(module_start(0, nullptr) == 0);
        assert(!g_settings.songs && !extras.scoresaber && extras.skip_health_warning && extras.hide_promotion);
        assert(get(FOLDER "/log-previous.txt") == "before\n");
        assert(get(LOG_PATH) == "=== OrBeats " PLUGIN_VERSION " started ===\nsettings: songs=0 scoresaber=0 skip_health_warning=1 hide_promotion=1\n");
        assert(notices.size() == 1 && notices[0].find("turned off") != std::string::npos);
        assert(module_stop(0, nullptr) == 0);
        return 0;
    }
    put(source, song);
    if (scenario != "not-asked") put(TEMPLATE_REQUEST, scenario == "failed-before" ? "failed\n" : "copy\n");
    if (scenario == "no-song") std::filesystem::remove(root + source);
    if (scenario == "no-space") full = true;
    assert(module_start(0, nullptr) == 0 && notices.size() == (full ? 0u : 1u) + (full ? 1u : 0u));
    assert(g_settings.songs && extras.scoresaber);
    for (int i = 0; i < 3; ++i) assert(open_hook("/app0/anything", 0, 0) == 77);  // Once, however many files the game opens.
    const bool copied = scenario == "copy" || scenario == "copy-from-app0", failed = scenario == "no-song" || scenario == "no-space";
    assert(get(TEMPLATE_COPY) == (copied ? song : "missing") && get(TEMPLATE_COPY ".part") == "missing");
    assert(get(TEMPLATE_REQUEST) == (failed || scenario == "failed-before" ? "failed\n" : "missing"));
    assert(notices.size() == (copied || failed ? 2u : 1u));
    assert(g_additive_attempts);  // The songs were tried too.
    assert(get(LOG_PATH).size() < 1000);  // Opened files are not logged.
}
