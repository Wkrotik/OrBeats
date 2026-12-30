// run_ps4_program <orbeats.elf> <root folder> <step>...
// Starts the program that goes into the package on this computer. It has the PS4's file format and calls only
// system functions, so this loads it and answers those calls with simple stand-ins. It proves that start-up code,
// memory, threads, exceptions and the PS4 layer work together. It cannot prove how the real system behaves.
// Steps: button names, "move:<button>" and "turn:<direction>" for a PS Move, "sleep:ms", "shot:file.ppm" and "type:words" (right after the button that opens the system keyboard).
#include <arpa/inet.h>
#include <dirent.h>
#include <dlfcn.h>
#include <elf.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <ucontext.h>
#include <unistd.h>

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

using std::string;

static thread_local char tlsOfTheProgram[64] __attribute__((aligned(32), used));  // Lies where the program expects its own.
static string root;
static char* base;
static size_t span;
static std::vector<string> steps;
static size_t stepAt = 0;
static std::atomic<int> failures{0};

static int sce(long result) { return result < 0 ? int(0x80020000u | unsigned(errno)) : int(result); }
static string at(const char* path) {
    string p = path;
    if (p == "/preinst/common/font/SSTJpPro-Regular.otf") return "/usr/share/fonts/noto-cjk/NotoSansCJK-Medium.ttc";
    if (p == "/dev/urandom") return p;
    return root + p;
}

// ---- Kernel ----
static int k_open(const char* path, int flags, int mode) {
    int native = (flags & 3) | (flags & 0x200 ? O_CREAT : 0) | (flags & 0x400 ? O_TRUNC : 0) | (flags & 0x20000 ? O_DIRECTORY : 0);
    return sce(open(at(path).c_str(), native, mode));
}
static long k_read(int f, void* p, size_t n) { return sce(read(f, p, n)); }
static long k_write(int f, const void* p, size_t n) { return sce(write(f, p, n)); }
static int k_close(int f) { return sce(close(f)); }
static long k_lseek(int f, long to, int from) { return sce(lseek(f, to, from)); }
static int k_fsync(int f) { return sce(fsync(f)); }
static int k_rename(const char* a, const char* b) { return sce(rename(at(a).c_str(), at(b).c_str())); }
static int k_unlink(const char* p) { return sce(unlink(at(p).c_str())); }
static int k_rmdir(const char* p) { return sce(rmdir(at(p).c_str())); }
static int k_mkdir(const char* p, int mode) { return sce(mkdir(at(p).c_str(), mode_t(mode))); }
static int k_chmod(const char* p, int mode) { return sce(chmod(at(p).c_str(), mode_t(mode))); }
static int k_getdents(int f, char* out, int size) {
    static std::map<int, bool> done;
    if (done[f]) return done.erase(f), 0;
    done[f] = true;
    int n = 0;
    DIR* d = fdopendir(dup(f));
    while (dirent* e = readdir(d)) {
        uint8_t length = uint8_t(strlen(e->d_name));
        uint16_t entry = uint16_t((8 + length + 1 + 3) & ~3);
        if (n + entry > size) break;
        memset(out + n, 0, entry), memcpy(out + n + 4, &entry, 2), out[n + 7] = char(length), memcpy(out + n + 8, e->d_name, length);
        n += entry;
    }
    closedir(d);
    return n;
}
static int k_text(int, const char* text, ...) {
    va_list list;
    va_start(list, text), vfprintf(stderr, text, list), va_end(list);
    return 0;
}
static uint64_t k_time() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return uint64_t(t.tv_sec) * 1000000 + uint64_t(t.tv_nsec) / 1000;
}
static int k_timeofday(timeval* t) { return gettimeofday(t, nullptr); }
static int k_usleep(unsigned n) { return usleep(n); }
static size_t k_memorySize() { return size_t(5) << 30; }
static std::atomic<long> memoryTaken{0};
static int k_allocate(long, long, size_t size, size_t, int type, long* offset) {
    static long next = 0;
    fprintf(stderr, "[system] %zu MB of memory, type %d\n", size >> 20, type);
    *offset = next, next += long(size), memoryTaken += long(size);
    return 0;
}
static int k_release(long, size_t size) { return memoryTaken -= long(size), 0; }
static int k_unmap(void* p, size_t size) { return sce(munmap(p, size)); }
static int k_fchmod(int f, int mode) { return sce(fchmod(f, mode_t(mode))); }
static int k_map(void** out, size_t size, int, int, long, size_t) {
    *out = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    return *out == MAP_FAILED ? int(0x8002000C) : 0;
}
static int k_notify(int, const char* request, size_t, int) {
    ++failures;
    fprintf(stderr, "[system] notification: %s\n", request + 45);
    return 0;
}
static int k_sysctl(const int* name, unsigned n, void* out, size_t* size, const void*, size_t) {
    if (n != 2 || name[0] != 1 || name[1] != 37) return -1;
    return getrandom(out, *size, 0) == ssize_t(*size) ? 0 : -1;
}

// ---- Threads ----
static int t_mutexInit(void** m, void*, const char*) {
    auto* made = new pthread_mutex_t;
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a), pthread_mutexattr_settype(&a, PTHREAD_MUTEX_ERRORCHECK), pthread_mutex_init(made, &a);
    *m = made;
    return 0;
}
static int t_check(int code, const char* what) {
    if (code) ++failures, fprintf(stderr, "[system] %s: %s\n", what, strerror(code));
    return code ? int(0x80020000u | unsigned(code)) : 0;
}
static int t_lock(void** m) { return t_check(pthread_mutex_lock(static_cast<pthread_mutex_t*>(*m)), "lock"); }
static int t_unlock(void** m) { return t_check(pthread_mutex_unlock(static_cast<pthread_mutex_t*>(*m)), "unlock"); }
static int t_destroy(void** m) { return t_check(pthread_mutex_destroy(static_cast<pthread_mutex_t*>(*m)), "destroy lock"); }
static int t_attr(void** a) { return *a = new pthread_attr_t, pthread_attr_init(static_cast<pthread_attr_t*>(*a)); }
static int t_attrDone(void** a) {
    auto* attr = static_cast<pthread_attr_t*>(*a);
    int code = pthread_attr_destroy(attr);
    delete attr;
    return code;
}
static int t_stack(void** a, size_t n) { return pthread_attr_setstacksize(static_cast<pthread_attr_t*>(*a), n); }
static int t_cores(void**, uint64_t cores) { return cores & ~0x7Ful ? int(0x80020016) : 0; }
static int t_create(pthread_t* t, void** a, void* (*run)(void*), void* arg, const char* name) {
    fprintf(stderr, "[system] thread %s\n", name);
    return pthread_create(t, static_cast<pthread_attr_t*>(*a), run, arg);
}
static int t_join(pthread_t t, void** out) { return pthread_join(t, out); }
static int t_yield() { return sched_yield(); }
static int t_priority(pthread_t, int number) { return number < 256 || number > 767 ? int(0x80020016) : 0; }
static int t_key(pthread_key_t* key, void (*end)(void*)) { return pthread_key_create(key, end); }

// ---- Services ----
static std::vector<char> screen(1920 * 1080 * 4);
static void* buffers[2];
static int64_t flipped = 0;
static int frames = 0;
static int v_open(int, int, int, const void*) { return 7; }
static void v_attribute(void*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t) {}
static int v_register(int, int, void* const* list, int n, const void*) { return memcpy(buffers, list, size_t(n) * 8), 0; }
static int v_rate(int, int) { return 0; }
static int v_flip(int, int index, unsigned, int64_t arg) {
    memcpy(screen.data(), buffers[index], screen.size());
    usleep(8000);
    flipped = arg, ++frames;
    return 0;
}
static int v_status(int, char* out) { return memcpy(out + 24, &flipped, 8), 0; }  // flipArg
static int u_start(void*) { return 0; }
static int u_user(int* out) { return *out = 0x10000001, 0; }
static int p_init() { return 0; }
static int p_open(int, int, int, void*) { return 3; }
static string typed;
static uint16_t* keyboardText;
static int keyboardPolls = 0;
static uint32_t moveButtons = 0;  // What the PS Move reports until the next step.
static float moveGyro[3];
static int p_read(int, char* out) {
    static const std::map<string, uint32_t> BUTTONS{{"up", 0x10}, {"right", 0x20}, {"down", 0x40}, {"left", 0x80}, {"l1", 0x400}, {"r1", 0x800}, {"triangle", 0x1000}, {"circle", 0x2000}, {"cross", 0x4000}, {"square", 0x8000}, {"options", 0x8}};
    static bool release = false;
    static uint64_t until = 0;
    memset(out, 0, 120);
    memset(out + 4, 128, 4);  // Sticks at rest.
    out[76] = 1;              // Connected.
    if (release) return release = false, 0;
    if (k_time() < until) return 0;
    moveButtons = 0, moveGyro[0] = moveGyro[1] = moveGyro[2] = 0;
    if (stepAt == steps.size()) {
        fprintf(stderr, "[system] finished after %d frames, %d problems\n", frames, failures.load());
        fflush(nullptr);
        _exit(failures ? 1 : 0);
    }
    const string& step = steps[stepAt++];
    string value = step.substr(std::min(step.size(), step.find(':') + 1));
    if (auto b = BUTTONS.find(step); b != BUTTONS.end()) memcpy(out, &b->second, 4), release = true;
    else if (step.compare(0, 5, "move:") == 0) {
        static const std::map<string, uint32_t> MOVES{{"select", 1}, {"trigger", 2}, {"start", 8}, {"triangle", 16}, {"circle", 32}, {"cross", 64}, {"square", 128}};
        moveButtons = MOVES.at(value), until = k_time() + 60'000;
    } else if (step.compare(0, 5, "turn:") == 0) {  // About 17 degrees with the Move button held: one arrow.
        moveButtons = 4, until = k_time() + 200'000;
        (value == "left" || value == "right" ? moveGyro[1] : moveGyro[0]) = value == "left" || value == "up" ? 1.5f : -1.5f;
    } else if (step.compare(0, 6, "sleep:") == 0) until = k_time() + uint64_t(std::stoi(value)) * 1000;
    else if (step.compare(0, 5, "shot:") == 0) {
        std::ofstream f(value, std::ios::binary);
        f << "P6 1920 1080 255\n";
        for (size_t i = 0; i < screen.size(); i += 4) f.put(screen[i + 2]).put(screen[i + 1]).put(screen[i]);
    } else ++failures, fprintf(stderr, "unknown step %s\n", step.c_str());
    return 0;
}
static int s_ok() { return 0; }
static int g_open(int, int type, int index) { return type || index ? int(0x80EE0005) : 7; }  // One of two is there.
static int g_read(int handle, char* out) {
    if (handle != 7) return 1;
    const float accel[3] = {0, 1, 0};
    memcpy(out, accel, 12), memcpy(out + 12, moveGyro, 12), memcpy(out + 24, &moveButtons, 2);
    return 0;
}
static int s_exit(const char* what, void*) {
    fprintf(stderr, "[system] the app closed itself: %s\n", what);
    _exit(3);
}
static int i_open(const char* setting, void*) {
    memcpy(&keyboardText, setting + 40, 8);
    uint16_t* title;
    memcpy(&title, setting + 72, 8);
    fprintf(stderr, "[system] keyboard: ");
    while (*title) fputc(*title++, stderr);
    fprintf(stderr, ", text \"");
    for (uint16_t* c = keyboardText; *c; ++c) fputc(*c < 128 ? *c : '?', stderr);
    fprintf(stderr, "\"\n");
    keyboardPolls = 0;
    // The app does not read the controller while the keyboard is open, so the answer is taken here.
    if (stepAt < steps.size() && steps[stepAt].compare(0, 5, "type:") == 0) typed = steps[stepAt++].substr(5);
    return 0;
}
static int i_status() {
    if (++keyboardPolls < 30) return 1;
    size_t n = 0;
    for (size_t i = 0; i < typed.size() && n < 100;) {  // Up to U+FFFF is enough here.
        uint8_t c = uint8_t(typed[i]);
        int extra = c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        unsigned v = extra ? c & (0x3F >> extra) : c;
        for (++i; extra--; ++i) v = v << 6 | (uint8_t(typed[i]) & 0x3F);
        keyboardText[n++] = uint16_t(v);
    }
    keyboardText[n] = 0;
    return 2;
}
static int i_result(int* out) { return *out = 0, 0; }

static std::atomic<int> soundOpen{0};
static int a_open(int user, int port, int index, uint32_t length, uint32_t rate, uint32_t format) {
    if (user != 255 || port || index || length != 1024 || rate != 48000 || format != 1 || soundOpen++) return ++failures, int(0x80260002);
    return fprintf(stderr, "[system] sound opened\n"), 0x20000001;
}
static int a_output(int handle, const int16_t* block) {
    static int heard = 0;
    if (handle != 0x20000001 || !soundOpen) return ++failures, int(0x80260003);
    if (!block) return fprintf(stderr, "[system] sound ended, %d blocks with sound\n", heard), heard = 0;
    for (int i = 0; i < 2048; ++i)
        if (block[i]) {
            ++heard;
            break;
        }
    return usleep(21'333), 2048;
}
static int a_close(int) { return --soundOpen, 0; }

static int n_pool(const char*, int, int) { return 11; }
static int n_resolver(const char*, int, int) { return 12; }
static const char* const testServer = getenv("ORB_TEST_PORT");  // Every connection goes there instead, on this computer.
static int n_lookup(int, const char* host, in_addr* out, int, int, int) {
    if (testServer) return out->s_addr = htonl(INADDR_LOOPBACK), 0;
    addrinfo hints{}, *found;
    hints.ai_family = AF_INET;
    if (getaddrinfo(host, nullptr, &hints, &found)) return int(0x804101E8);
    *out = reinterpret_cast<sockaddr_in*>(found->ai_addr)->sin_addr;
    freeaddrinfo(found);
    return 0;
}
static int n_done(int) { return 0; }
static int n_socket(const char*, int, int, int) { return socket(AF_INET, SOCK_STREAM, 0); }
static int n_connect(int s, const uint8_t* to, unsigned) {
    sockaddr_in a{};
    if (to[0] != 16 || to[1] != 2) return int(0x80410116);
    a.sin_family = AF_INET, memcpy(&a.sin_port, to + 2, 2), memcpy(&a.sin_addr, to + 4, 4);
    if (testServer) a.sin_port = htons(uint16_t(atoi(testServer)));
    return connect(s, reinterpret_cast<sockaddr*>(&a), sizeof a) ? int(0x8041013D) : 0;
}
static int n_option(int, int, int, const void*, unsigned) { return 0; }
static int n_send(int s, const void* p, size_t n, int) { return int(send(s, p, n, MSG_NOSIGNAL)); }
static int n_receive(int s, void* p, size_t n, int) { return int(recv(s, p, n, 0)); }
static int n_close(int s) { return close(s); }

// The PS4's package installer. $ORB_INSTALLER: "old" has a task from the last installation that has to go first, "stubborn" never takes an app that is open, "broken" fails while it copies.
static bool oldTask = true;
static int installTask = 0, installLook = 0;
static string installerIs() { const char* how = getenv("ORB_INSTALLER"); return how ? how : ""; }
static int b_start(const uint64_t* memory) { return memory[0] && memory[1] == 1 << 20 ? 0 : int(0x80990002); }
static int b_take(const char* wish, int* task) {
    auto text = [wish](int at) { return *reinterpret_cast<const char* const*>(wish + at); };
    const string path = text(16);
    fprintf(stderr, "[installer] %s, %s, kind %d, option 0x%x, slot %d\n", path.c_str(), text(32), *reinterpret_cast<const int*>(wish + 4), *reinterpret_cast<const unsigned*>(wish + 56), *reinterpret_cast<const int*>(wish + 104));
    if (path.rfind("/user/data/", 0) || access((root + path.substr(5)).c_str(), R_OK) || string(text(8)) != "" || string(text(64)) != "0") return int(0x80990033);
    if (installerIs() == "stubborn" || (installerIs() == "old" && oldTask)) return int(0x80990088);
    return *task = installTask = 12, 0;
}
static int b_find(const char* content, int kind, int* task) { return string(content) == "IV0000-ORBT00001_00-ORBEATSPS4APP000" && kind == 6 && oldTask ? *task = 5, 0 : int(0x80990019); }
static int b_begin(int task) { return task == installTask ? 0 : int(0x80990003); }
static int b_stop(int task) { return task == 5 ? 0 : int(0x80990003); }
static int b_forget(int task) { return task == 5 ? oldTask = false, 0 : int(0x80990003); }
static int b_progress(int task, char* out) {
    const uint64_t size = 7'405'568, copied = std::min<uint64_t>(size, uint64_t(installLook++) * 1'000'000);
    if (task != installTask) return int(0x80990003);
    if (installerIs() == "broken" && installLook > 3) *reinterpret_cast<uint32_t*>(out + 4) = 0x80A30026;
    return memcpy(out + 8, &size, 8), memcpy(out + 16, &copied, 8), 0;
}

static const char* const MODULES[] = {"libkernel.sprx", "libSceVideoOut.sprx", "libSceUserService.sprx", "libScePad.sprx", "libSceSystemService.sprx", "libSceNet.sprx", "libSceCommonDialog.sprx", "libSceImeDialog.sprx", "libSceMove.sprx", "libSceAudioOut.sprx", "libSceAppInstUtil.sprx", "libSceBgft.sprx"};
static int m_load(unsigned) { return 0; }
static int m_list(int* out, size_t, size_t* count) {
    for (int i = 0; i < int(std::size(MODULES)); ++i) out[i] = 100 + i;
    return *count = std::size(MODULES), 0;
}
static int m_info(int handle, char* info) { return strcpy(info + 8, MODULES[handle - 100]), 0; }
static int m_find(int, const char* symbol, void** out);

#define F(name, function) {name, reinterpret_cast<void*>(function)}
static const std::map<string, void*> SYSTEM{
    F("sceKernelOpen", k_open), F("sceKernelRead", k_read), F("sceKernelWrite", k_write), F("sceKernelClose", k_close), F("sceKernelFsync", k_fsync), F("sceKernelRename", k_rename),
    F("sceKernelUnlink", k_unlink), F("sceKernelRmdir", k_rmdir), F("sceKernelMkdir", k_mkdir), F("sceKernelChmod", k_chmod), F("sceKernelLseek", k_lseek), F("sceKernelGetdents", k_getdents), F("sceKernelDebugOutText", k_text),
    F("sceKernelGetProcessTime", k_time), F("sceKernelGettimeofday", k_timeofday), F("sceKernelUsleep", k_usleep), F("sceKernelGetDirectMemorySize", k_memorySize),
    F("sceKernelAllocateDirectMemory", k_allocate), F("sceKernelMapDirectMemory", k_map), F("sceKernelSendNotificationRequest", k_notify), F("sysctl", k_sysctl),
    F("sceKernelGetModuleList", m_list), F("sceKernelGetModuleInfo", m_info), F("sceKernelDlsym", m_find), F("sceSysmoduleLoadModule", m_load), F("sceSysmoduleLoadModuleInternal", m_load),
    F("scePthreadMutexInit", t_mutexInit), F("scePthreadMutexLock", t_lock), F("scePthreadMutexUnlock", t_unlock), F("scePthreadMutexDestroy", t_destroy), F("scePthreadAttrInit", t_attr),
    F("scePthreadAttrDestroy", t_attrDone), F("scePthreadAttrSetstacksize", t_stack), F("scePthreadAttrSetaffinity", t_cores), F("scePthreadCreate", t_create), F("scePthreadJoin", t_join),
    F("sceKernelReleaseDirectMemory", k_release), F("sceKernelMunmap", k_unmap), F("sceKernelFchmod", k_fchmod), F("scePthreadDetach", pthread_detach), F("scePthreadSelf", pthread_self), F("scePthreadSetprio", t_priority),
    F("scePthreadYield", t_yield), F("scePthreadKeyCreate", t_key), F("scePthreadGetspecific", pthread_getspecific), F("scePthreadSetspecific", pthread_setspecific), F("sceSysmoduleIsLoadedInternal", m_load),
    F("__error", __errno_location), F("_exit", _exit), F("_fcntl", fcntl), F("_open", open), F("_write", write), F("_writev", writev)};
static const std::map<string, void*> SERVICES{
    F("sceVideoOutOpen", v_open), F("sceVideoOutSetBufferAttribute", v_attribute), F("sceVideoOutRegisterBuffers", v_register), F("sceVideoOutSetFlipRate", v_rate), F("sceVideoOutSubmitFlip", v_flip),
    F("sceVideoOutGetFlipStatus", v_status), F("sceUserServiceInitialize", u_start), F("sceUserServiceGetInitialUser", u_user), F("scePadInit", p_init), F("scePadOpen", p_open), F("scePadReadState", p_read),
    F("sceAudioOutInit", s_ok), F("sceAudioOutOpen", a_open), F("sceAudioOutOutput", a_output), F("sceAudioOutClose", a_close),
    F("sceAppInstUtilInitialize", s_ok), F("sceBgftServiceIntInit", b_start), F("sceBgftServiceIntDownloadRegisterTaskByStorageEx", b_take), F("sceBgftServiceDownloadStartTask", b_begin),
    F("sceBgftServiceDownloadFindTaskByContentId", b_find), F("sceBgftServiceIntDownloadStopTask", b_stop), F("sceBgftServiceIntDownloadUnregisterTask", b_forget), F("sceBgftServiceDownloadGetProgress", b_progress),
    F("sceMoveInit", s_ok), F("sceMoveOpen", g_open), F("sceMoveReadStateLatest", g_read),
    F("sceSystemServiceHideSplashScreen", s_ok), F("sceSystemServiceLoadExec", s_exit), F("sceCommonDialogInitialize", s_ok), F("sceImeDialogInit", i_open), F("sceImeDialogGetStatus", i_status),
    F("sceImeDialogGetResult", i_result), F("sceImeDialogTerm", s_ok), F("sceNetInit", s_ok), F("sceNetPoolCreate", n_pool), F("sceNetResolverCreate", n_resolver), F("sceNetResolverStartNtoa", n_lookup),
    F("sceNetResolverDestroy", n_done), F("sceNetSocket", n_socket), F("sceNetConnect", n_connect), F("sceNetSetsockopt", n_option), F("sceNetSend", n_send), F("sceNetRecv", n_receive), F("sceNetSocketClose", n_close)};
static int m_find(int, const char* symbol, void** out) {
    auto found = SERVICES.find(symbol);
    if (found == SERVICES.end()) return ++failures, fprintf(stderr, "no stand-in for %s\n", symbol), int(0x80020003);
    return *out = found->second, 0;
}

static void crashed(int signal, siginfo_t* info, void* context) {
    auto* c = static_cast<ucontext_t*>(context);
    auto rip = c->uc_mcontext.gregs[REG_RIP];
    fprintf(stderr, "signal %d at program address 0x%llx, touching %p\n", signal, rip - reinterpret_cast<long long>(base), info->si_addr);
    auto* stack = reinterpret_cast<long long*>(c->uc_mcontext.gregs[REG_RSP]);
    for (int i = 0, shown = 0; i < 400 && shown < 16; ++i)
        if (long long a = stack[i] - reinterpret_cast<long long>(base); a > 0 && a < long(span)) fprintf(stderr, "  0x%llx\n", a), ++shown;
    _exit(4);
}

static std::map<string, void*> ownNames;  // Of the program: its functions and data.
static void* loadProgram(const char* path) {  // Returns where it starts.
    std::ifstream in(path, std::ios::binary);
    string file(std::istreambuf_iterator<char>(in), {});
    auto* head = reinterpret_cast<Elf64_Ehdr*>(file.data());
    auto* parts = reinterpret_cast<Elf64_Phdr*>(file.data() + head->e_phoff);
    for (int i = 0; i < head->e_phnum; ++i)
        if (parts[i].p_type == PT_LOAD) span = std::max<size_t>(span, (parts[i].p_vaddr + parts[i].p_memsz + 0x3FFF) & ~0x3FFFul);
    base = static_cast<char*>(mmap(nullptr, span, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    Elf64_Dyn* dynamic = nullptr;
    for (int i = 0; i < head->e_phnum; ++i) {
        if (parts[i].p_type == PT_LOAD) memcpy(base + parts[i].p_vaddr, file.data() + parts[i].p_offset, parts[i].p_filesz);
        if (parts[i].p_type == PT_DYNAMIC) dynamic = reinterpret_cast<Elf64_Dyn*>(base + parts[i].p_vaddr);
    }
    std::map<long, unsigned long> d;
    for (; dynamic->d_tag; ++dynamic) d[dynamic->d_tag] = dynamic->d_un.d_val;
    auto* symbols = reinterpret_cast<Elf64_Sym*>(base + d[DT_SYMTAB]);
    const char* names = base + d[DT_STRTAB];
    for (auto [table, size] : {std::pair{d[DT_RELA], d[DT_RELASZ]}, std::pair{d[DT_JMPREL], d[DT_PLTRELSZ]}})
        for (auto* r = reinterpret_cast<Elf64_Rela*>(base + table); r < reinterpret_cast<Elf64_Rela*>(base + table + size); ++r) {
            auto& target = *reinterpret_cast<uint64_t*>(base + r->r_offset);
            const Elf64_Sym& s = symbols[ELF64_R_SYM(r->r_info)];
            uint64_t value = 0;
            if (ELF64_R_TYPE(r->r_info) == R_X86_64_RELATIVE) {
                target = reinterpret_cast<uint64_t>(base) + uint64_t(r->r_addend);
                continue;
            }
            if (s.st_shndx) value = reinterpret_cast<uint64_t>(base) + s.st_value;
            else if (auto f = SYSTEM.find(names + s.st_name); f != SYSTEM.end()) value = reinterpret_cast<uint64_t>(f->second);
            else if (auto g = SERVICES.find(names + s.st_name); g != SERVICES.end()) value = reinterpret_cast<uint64_t>(g->second);  // A mod names them itself.
            else value = reinterpret_cast<uint64_t>(dlsym(RTLD_DEFAULT, names + s.st_name));  // pthread_*, clock_gettime and the like.
            if (!value && ELF64_ST_BIND(s.st_info) != STB_WEAK) fprintf(stderr, "no stand-in for %s\n", names + s.st_name);
            target = value + (ELF64_R_TYPE(r->r_info) == R_X86_64_JUMP_SLOT ? 0 : uint64_t(r->r_addend));
        }
    for (int i = 0; i < head->e_phnum; ++i)
        if (parts[i].p_type == PT_LOAD && parts[i].p_flags & PF_X) mprotect(base + parts[i].p_vaddr, (parts[i].p_memsz + 0x3FFF) & ~0x3FFFul, PROT_READ | PROT_EXEC);
    auto* sections = reinterpret_cast<Elf64_Shdr*>(file.data() + head->e_shoff);
    for (int i = 0; i < head->e_shnum; ++i)
        if (sections[i].sh_type == SHT_SYMTAB)
            for (size_t j = 0; j < sections[i].sh_size / sizeof(Elf64_Sym); ++j) {
                const auto& s = reinterpret_cast<Elf64_Sym*>(file.data() + sections[i].sh_offset)[j];
                if (s.st_shndx && s.st_name) ownNames[file.data() + sections[sections[i].sh_link].sh_offset + s.st_name] = base + s.st_value;
            }
    tlsOfTheProgram[0] = 0;
    static char alternate[65536];
    stack_t spare{alternate, 0, sizeof alternate};
    sigaltstack(&spare, nullptr);
    struct sigaction action {};
    action.sa_sigaction = crashed, action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    for (int s : {SIGSEGV, SIGBUS, SIGILL, SIGTRAP, SIGFPE, SIGABRT}) sigaction(s, &action, nullptr);
    return base + head->e_entry;
}

#ifndef ORB_LIBRARY  // Another test includes this file to run a mod.
int main(int argc, char** argv) {
    if (argc < 3) return 2;
    root = argv[2];
    steps.assign(argv + 3, argv + argc);
    void* start = loadProgram(argv[1]);
    // argc, argv, environment and auxiliary values, each list ending with zero.
    alignas(16) static uint64_t arguments[] = {1, uint64_t("/app0/eboot.bin"), 0, 0, 0, 0};
    reinterpret_cast<void (*)(void*)>(start)(arguments);
}
#endif
