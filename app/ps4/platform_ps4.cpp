// PS4 side of platform.h. Uses the system's own calls; the toolkit's C library has other constants for many of them.
#include <algorithm>
#include <cstddef>
#include <cstring>

#include <orbis/AudioOut.h>
#include <orbis/Net.h>

#include <include/folders.h>

#include "platform.h"
#include "system.h"
#include "util.h"

extern "C" int sysctl(const int* name, unsigned count, void* old, size_t* oldSize, const void* data, size_t size);

namespace orb {

using namespace ps4;

static constexpr int READ = 0, WRITE = 1, CREATE = 0x200, TRUNCATE = 0x400, FOLDER = 0x20000;
static constexpr int32_t MISSING = int32_t(0x80020002), NOT_A_FOLDER = int32_t(0x80020014), ALREADY_THERE = int32_t(0x80020011);
static const char* const HOME = ORB_HOME;

static Refuse failure(const char* what, const std::string& path, int code) {
    platform::log(format("%s %s: 0x%08x", what, path.c_str(), unsigned(code)));
    return Refuse(format("The PS4 could not %s %s (error 0x%08x).", what, path.c_str(), unsigned(code)));
}

// ---- Log ---------------------------------------------------------------------------------------

static int logFile = -1;

void ps4::startLog() {
    platform::makeFolder(ORB_LOGS);
    std::string path = ORB_LOGS "/app.txt";
    sceKernelRename(path.c_str(), ORB_LOGS "/app-previous.txt");
    logFile = sceKernelOpen(path.c_str(), WRITE | CREATE | TRUNCATE, 0666);
    platform::log("OrBeats for PS4 " APP_VERSION);
}
void platform::log(const std::string& line) {
    std::string text = "[OrBeats] " + line + "\n";
    sceKernelDebugOutText(0, "%s", text.c_str());
    if (logFile >= 0) sceKernelWrite(logFile, text.data(), text.size());
}

// ---- Files -------------------------------------------------------------------------------------

std::optional<Bytes> platform::readFile(const std::string& path, size_t limit) {
    int file = sceKernelOpen(path.c_str(), READ, 0);
    if (file == MISSING || file == NOT_A_FOLDER) return std::nullopt;
    if (file < 0) throw failure("read", path, file);
    Bytes out;
    int code = 0;
    for (size_t step = 1 << 20;;) {
        size_t at = out.size();
        out.resize(at + step);
        code = int(sceKernelRead(file, &out[at], step));
        out.resize(at + size_t(std::max(0, code)));
        if (code <= 0 || out.size() > limit) break;
    }
    sceKernelClose(file);
    if (code < 0) throw failure("read", path, code);
    if (out.size() > limit) throw Refuse(path + " is larger than expected.");
    return out;
}
std::optional<Bytes> platform::readStart(const std::string& path, size_t bytes, size_t& size) {
    int file = sceKernelOpen(path.c_str(), READ, 0);
    if (file < 0) return std::nullopt;
    const int64_t end = int64_t(sceKernelLseek(file, 0, 2)), start = int64_t(sceKernelLseek(file, 0, 0));  // From the end, from the start.
    Bytes out(end > 0 && !start ? size_t(std::min<int64_t>(end, int64_t(bytes))) : 0, '\0');
    int64_t code = out.empty() ? 0 : int64_t(sceKernelRead(file, out.data(), out.size()));
    sceKernelClose(file);
    if (end < 0 || start || code < 0) return std::nullopt;
    size = size_t(end), out.resize(size_t(code));
    return out;
}
void platform::writeFile(const std::string& path, const Bytes& data) {
    int file = sceKernelOpen(path.c_str(), WRITE | CREATE | TRUNCATE, 0777);
    if (file < 0) throw failure("write", path, file);
    int code = 0;
    for (size_t done = 0; done < data.size(); done += size_t(code)) {
        code = int(sceKernelWrite(file, data.data() + done, std::min<size_t>(data.size() - done, 1 << 20)));
        if (code <= 0) break;
    }
    int flushed = sceKernelFsync(file);
    sceKernelClose(file);
    if (code < 0 || (!code && !data.empty())) throw failure("write", path, code);
    if (flushed < 0) throw failure("write", path, flushed);
}
bool platform::renameFile(const std::string& from, const std::string& to) {
    int code = sceKernelRename(from.c_str(), to.c_str());
    if (code < 0) log(format("rename %s: 0x%08x", to.c_str(), unsigned(code)));
    return code >= 0;
}
bool platform::removeFile(const std::string& path) { return sceKernelUnlink(path.c_str()) >= 0; }
bool platform::removeFolder(const std::string& path) { return sceKernelRmdir(path.c_str()) >= 0; }
bool platform::makeFolder(const std::string& path) {
    int code = sceKernelMkdir(path.c_str(), 0777);
    if (code >= 0) sceKernelChmod(path.c_str(), 0777);  // The game writes to these folders, too.
    return code >= 0 || code == ALREADY_THERE;
}
bool platform::exists(const std::string& path) {
    int file = sceKernelOpen(path.c_str(), READ, 0);
    if (file >= 0) sceKernelClose(file);
    return file >= 0;
}
std::vector<std::string> platform::listFolder(const std::string& path) {
    std::vector<std::string> out;
    int file = sceKernelOpen(path.c_str(), READ | FOLDER, 0);
    if (file < 0) return out;
    std::vector<char> buffer(65536);
    for (int size; (size = sceKernelGetdents(file, buffer.data(), int(buffer.size()))) > 0;)
        for (int at = 0; at + 8 < size;) {  // Number (4), entry size (2), type (1), name length (1), name.
            uint16_t entry;
            memcpy(&entry, &buffer[size_t(at) + 4], 2);
            size_t name = uint8_t(buffer[size_t(at) + 7]);
            if (entry < 8 || at + entry > size || name > size_t(entry) - 8) break;
            out.emplace_back(&buffer[size_t(at) + 8], name);
            at += entry;
        }
    sceKernelClose(file);
    return out;
}

static int goldhenJailbreak() {  // For consoles where /data is closed to apps. Command 2 of GoldHEN's system call 500.
    static uint8_t backup[256];
    long result = 500;
    register void* argument asm("rsi") = backup;
    asm volatile("syscall" : "+a"(result), "+r"(argument) : "D"(2L) : "rcx", "rdx", "r8", "r9", "r10", "r11", "memory", "cc");
    return int(result);
}
bool ps4::openData() {
    std::string probe = std::string(HOME) + "/.write-test";
    auto works = [&] {
        platform::makeFolder(HOME);
        int file = sceKernelOpen(probe.c_str(), WRITE | CREATE | TRUNCATE, 0666);
        if (file >= 0) sceKernelClose(file), sceKernelUnlink(probe.c_str());
        return file >= 0;
    };
    if (works()) return true;
    int code = goldhenJailbreak();
    platform::log(format("asked GoldHEN for access to /data: %d", code));
    return works();
}

// ---- System libraries --------------------------------------------------------------------------

Module::Module(const char* library, uint32_t id, bool isPublic) : name(library) {
    int code = isPublic ? sceSysmoduleLoadModule(OrbisSysModule(id)) : int(sceSysmoduleLoadModuleInternal(OrbisSysModuleInternal(id)));
    static OrbisKernelModule list[256];
    size_t count = 0;
    if (code >= 0) code = sceKernelGetModuleList(list, 256, &count);
    for (size_t i = 0; code >= 0 && i < std::min<size_t>(count, 256); ++i) {
        OrbisKernelModuleInfo info;
        memset(&info, 0, sizeof info);
        info.size = sizeof info;
        if (sceKernelGetModuleInfo(list[i], &info) < 0) continue;
        std::string file(info.name, strnlen(info.name, sizeof info.name));
        file = file.substr(0, file.find('.'));
        if (file == library) handle = int32_t(list[i]);
    }
    if (handle < 0) throw Refuse(format("The PS4 could not load %s (error 0x%08x).", library, unsigned(code)));
}
void* Module::find(const char* symbol) const {
    void* address = nullptr;
    int code = sceKernelDlsym(handle, symbol, &address);
    if (code < 0 || !address) throw Refuse(format("The PS4 has no %s in %s (error 0x%08x).", symbol, name, unsigned(code)));
    return address;
}

// ---- Network -----------------------------------------------------------------------------------

namespace {
struct Network {
    Module library{"libSceNet", ORBIS_SYSMODULE_INTERNAL_NET};
    ORB_BIND(library, sceNetInit);
    ORB_BIND(library, sceNetPoolCreate);
    ORB_BIND(library, sceNetResolverCreate);
    ORB_BIND(library, sceNetResolverStartNtoa);
    ORB_BIND(library, sceNetResolverDestroy);
    ORB_BIND(library, sceNetSocket);
    ORB_BIND(library, sceNetConnect);
    ORB_BIND(library, sceNetSetsockopt);
    ORB_BIND(library, sceNetSend);
    ORB_BIND(library, sceNetRecv);
    ORB_BIND(library, sceNetSocketClose);
    int pool = -1;
    Network() {
        ORB_LOOKUP(library, sceNetInit);
        ORB_LOOKUP(library, sceNetPoolCreate);
        ORB_LOOKUP(library, sceNetResolverCreate);
        ORB_LOOKUP(library, sceNetResolverStartNtoa);
        ORB_LOOKUP(library, sceNetResolverDestroy);
        ORB_LOOKUP(library, sceNetSocket);
        ORB_LOOKUP(library, sceNetConnect);
        ORB_LOOKUP(library, sceNetSetsockopt);
        ORB_LOOKUP(library, sceNetSend);
        ORB_LOOKUP(library, sceNetRecv);
        ORB_LOOKUP(library, sceNetSocketClose);
        int started = sceNetInit();
        pool = sceNetPoolCreate("orbeats", 128 * 1024, 0);
        platform::log(format("network: init 0x%08x, pool 0x%08x", unsigned(started), unsigned(pool)));
        if (pool < 0) throw Refuse(format("The PS4's network could not be started (error 0x%08x).", unsigned(pool)));
    }
};
platform::Mutex networkLock;
Network* network = nullptr;  // Kept until the app closes.
struct Address {             // The system's sockaddr_in.
    uint8_t size = 16, family = 2;
    uint16_t port = 0;
    uint32_t ip = 0;
    uint16_t virtualPort = 0;
    uint8_t rest[6] = {};
};
static_assert(sizeof(Address) == 16);
}  // namespace

void ps4::startNetwork() {
    platform::Locked lock(networkLock);
    if (!network) network = new Network;
}
int platform::connectTo(const std::string& host, int port) {
    startNetwork();
    int resolver = network->sceNetResolverCreate("orbeats", network->pool, 0);
    if (resolver < 0) return log(format("resolver: 0x%08x", unsigned(resolver))), -1;
    OrbisNetInAddr ip{};
    int code = network->sceNetResolverStartNtoa(resolver, host.c_str(), &ip, 5'000'000, 3, 0);
    network->sceNetResolverDestroy(resolver);
    if (code < 0) return log(format("no address for %s: 0x%08x", host.c_str(), unsigned(code))), -1;
    int s = network->sceNetSocket("orbeats", 2, 1, 0);
    if (s < 0) return log(format("socket: 0x%08x", unsigned(s))), -1;
    int wait = 20'000'000, on = 1;  // Microseconds.
    network->sceNetSetsockopt(s, 0xFFFF, 0x1005, &wait, sizeof wait);  // Send and receive timeouts.
    network->sceNetSetsockopt(s, 0xFFFF, 0x1006, &wait, sizeof wait);
    network->sceNetSetsockopt(s, 0xFFFF, 0x0800, &on, sizeof on);  // A closed connection is an error, not a signal.
    Address to;
    to.port = __builtin_bswap16(uint16_t(port)), to.ip = ip.s_addr;
    code = network->sceNetConnect(s, reinterpret_cast<const OrbisNetSockaddr*>(&to), sizeof to);
    if (code >= 0) return s;
    log(format("connect %s: 0x%08x", host.c_str(), unsigned(code)));
    network->sceNetSocketClose(s);
    return -1;
}
int platform::sendTo(int s, const void* data, size_t size) { return network->sceNetSend(s, data, size, 0); }
int platform::receiveFrom(int s, void* data, size_t size) { return network->sceNetRecv(s, data, size, 0); }
void platform::disconnect(int s) { network->sceNetSocketClose(s); }

// ---- Sound -------------------------------------------------------------------------------------

namespace {
struct Speaker {
    Module library{"libSceAudioOut", ORBIS_SYSMODULE_INTERNAL_AUDIOOUT};
    ORB_BIND(library, sceAudioOutInit);
    ORB_BIND(library, sceAudioOutOpen);
    ORB_BIND(library, sceAudioOutOutput);
    ORB_BIND(library, sceAudioOutClose);
    Speaker() {
        ORB_LOOKUP(library, sceAudioOutInit);
        ORB_LOOKUP(library, sceAudioOutOpen);
        ORB_LOOKUP(library, sceAudioOutOutput);
        ORB_LOOKUP(library, sceAudioOutClose);
        platform::log(format("sound: 0x%08x", unsigned(sceAudioOutInit())));  // An error when it is already running.
    }
};
Speaker* speaker = nullptr;  // Kept until the app closes.
}  // namespace

int platform::openSound() {
    if (!speaker) speaker = new Speaker;
    // The main output belongs to the system (255), not to the player.
    int sound = speaker->sceAudioOutOpen(255, ORBIS_AUDIO_OUT_PORT_TYPE_MAIN, 0, SOUND_BLOCK, 48000, ORBIS_AUDIO_OUT_PARAM_FORMAT_S16_STEREO);
    if (sound < 0) throw Refuse(format("The PS4 could not play sound (error 0x%08x).", unsigned(sound)));
    return sound;
}
bool platform::playSound(int sound, const int16_t* block) { return speaker->sceAudioOutOutput(sound, block) >= 0; }
void platform::closeSound(int sound) {
    speaker->sceAudioOutOutput(sound, nullptr);
    speaker->sceAudioOutClose(sound);
}

// ---- Threads, time and the rest ----------------------------------------------------------------

platform::Mutex::Mutex() {
    // The system stores one pointer. The toolkit's type for it is larger than that.
    if (scePthreadMutexInit(reinterpret_cast<OrbisPthreadMutex*>(&handle), nullptr, "orbeats") < 0) throw Refuse("The PS4 could not create a lock.");
}
platform::Mutex::~Mutex() { scePthreadMutexDestroy(reinterpret_cast<OrbisPthreadMutex*>(&handle)); }
void platform::Mutex::lock() { scePthreadMutexLock(reinterpret_cast<OrbisPthreadMutex*>(&handle)); }
void platform::Mutex::unlock() { scePthreadMutexUnlock(reinterpret_cast<OrbisPthreadMutex*>(&handle)); }

void* platform::startThread(const char* name, void* (*run)(void*), void* argument) {
    OrbisPthreadAttr attributes;
    OrbisPthread thread;
    int code = scePthreadAttrInit(&attributes);
    if (code >= 0) {
        code = scePthreadAttrSetstacksize(&attributes, 2 << 20);
        if (code >= 0) {
            scePthreadAttrSetaffinity(&attributes, 0x3F);  // Any of the six app cores; keep the system default if refused.
            code = scePthreadCreate(&thread, &attributes, run, argument, name);
        }
        scePthreadAttrDestroy(&attributes);
    }
    if (code < 0) throw Refuse(format("The PS4 could not start a thread (error 0x%08x).", unsigned(code)));
    static_assert(sizeof(OrbisPthread) == sizeof(void*));
    return reinterpret_cast<void*>(thread);
}
void platform::waitForThread(void* thread) { scePthreadJoin(reinterpret_cast<OrbisPthread>(thread), nullptr); }
void platform::sleepMs(int milliseconds) { sceKernelUsleep(uint32_t(milliseconds) * 1000); }

int64_t platform::unixTime() {
    OrbisKernelTimeval now{};
    sceKernelGettimeofday(&now);
    return int64_t(now.tv_sec);
}
int64_t platform::milliseconds() { return int64_t(sceKernelGetProcessTime() / 1000); }
bool platform::randomBytes(void* out, size_t size) {
    static const int NAME[] = {1, 37};  // kern.arandom
    auto* to = static_cast<uint8_t*>(out);
    while (size) {
        size_t part = std::min<size_t>(size, 64);
        if (sysctl(NAME, 2, to, &part, nullptr, 0) || !part) break;
        to += part, size -= part;
    }
    if (!size) return true;
    int file = sceKernelOpen("/dev/urandom", READ, 0);
    int got = file < 0 ? -1 : int(sceKernelRead(file, to, size));
    if (file >= 0) sceKernelClose(file);
    return got == int(size);
}
static int player = 0;
void ps4::setPlayer(int id) { player = id; }
int platform::playerId() { return player; }
std::string platform::resource(const char* name) { return std::string("/app0/assets/") + name; }
std::vector<std::string> platform::fallbackFonts() {
    const std::string folder = "/preinst/common/font/";
    return {folder + "SST-Medium.otf", folder + "SSTJpPro-Regular.otf", folder + "SCEPS4Yoongd-Medium.otf", folder + "DFHEI5-SONY.ttf"};
}

}  // namespace orb
