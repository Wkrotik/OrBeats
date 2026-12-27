// run_plugin <orbeats.elf> <root folder> [straight|shifted] [functions]
// functions: lines with the address and the first bytes of the game functions that the mods hook. Each one is called afterwards.
// Starts the finished plugin on this computer the way GoldHEN and Beat Saber do, with stand-ins for the system and for the game's code.
// The other tests run the plugin's source; this one runs what the compiler and the linker made of it. Two things are as on the console:
// the stack is not aligned when the plugin is started and when other plugins open files (seen in crash reports), and open() begins like the system's own, which saves
// the vector registers when the caller doesn't say that there are none.
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>
#include <dlfcn.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "additive_module_symbols.h"
#include "song_tab.h"
#include <orbis/libkernel.h>

using std::string;
static string root;
static char* base;
static size_t span;
static pthread_t gameThread;
static int songFiles = 0;       // Opened.
static bool elsewhere = false;  // The songs were set up on another thread, while the game goes on.
static int sce(long result) { return result < 0 ? int(0x80020000u | unsigned(errno)) : int(result); }
static string at(const char* path) { return root + path; }

// ---- open(), as in the PS4's libkernel ----
extern "C" int native_open(const char* path, int flags, int mode) {
    songFiles += strstr(path, ".bundle") != nullptr;
    if (strstr(path, ".bundle") && !pthread_equal(pthread_self(), gameThread)) elsewhere = true;
    int native = (flags & 3) | (flags & 8 ? O_APPEND : 0) | (flags & 0x200 ? O_CREAT : 0) | (flags & 0x400 ? O_TRUNC : 0) | (flags & 0x800 ? O_EXCL : 0);
    return sce(open(at(path).c_str(), native, mode));
}
extern "C" int ps4_open(const char*, int, ...);
extern "C" int ps4_kernel_open(const char*, int, int);
extern "C" long start_shifted(void* function);  // Calls it as GoldHEN's loader does.
extern "C" long start_straight(void* function);
extern "C" int shifted_open(const char*, int, int);  // sceKernelOpen() from another plugin that GoldHEN is starting.
asm(R"(
.pushsection .text
.balign 4096
ps4_open:
    push %rbp
    mov %rsp, %rbp
    push %r15
    push %r14
    push %r13
    push %r12
    push %rbx
    sub $0xd8, %rsp
    mov %esi, %r15d
    mov %rdi, %r14
    test %al, %al
    je 1f
    movaps %xmm0, -0xd0(%rbp)
1:  and $-16, %rsp
    call native_open
    lea -0x28(%rbp), %rsp
    pop %rbx
    pop %r12
    pop %r13
    pop %r14
    pop %r15
    pop %rbp
    ret
ps4_kernel_open:
    push %rbp
    mov %rsp, %rbp
    xor %eax, %eax
    call ps4_open
    pop %rbp
    ret
.balign 4096
start_shifted:
    push %rbp
    mov %rsp, %rbp
    mov %rdi, %rax
    xor %edi, %edi
    xor %esi, %esi
    sub $8, %rsp
    call *%rax
    leave
    ret
shifted_open:
    push %rbp
    mov %rsp, %rbp
    sub $8, %rsp
    call ps4_kernel_open
    leave
    ret
start_straight:
    push %rbp
    mov %rsp, %rbp
    mov %rdi, %rax
    xor %edi, %edi
    xor %esi, %esi
    call *%rax
    leave
    ret
.popsection
)");

// ---- Kernel ----
static long k_read(int f, void* p, size_t n) { return sce(read(f, p, n)); }
static long k_write(int f, const void* p, size_t n) { return sce(write(f, p, n)); }
static int k_close(int f) { return sce(close(f)); }
static int k_fchmod(int f, int mode) { return sce(fchmod(f, mode_t(mode))); }
static int k_mkdir(const char* p, int mode) { return sce(mkdir(at(p).c_str(), mode_t(mode))); }
static int k_rename(const char* a, const char* b) { return sce(rename(at(a).c_str(), at(b).c_str())); }
static int k_unlink(const char* p) { return sce(unlink(at(p).c_str())); }
static int k_stat(const char* p, void* out) { return ps4_stat(at(p).c_str(), out); }
static int k_usleep(unsigned n) { return usleep(n); }
static uint64_t k_time() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return uint64_t(t.tv_sec) * 1000000 + uint64_t(t.tv_nsec) / 1000;
}
static int k_map(void*, size_t size, int protection, int, int, int64_t, void** out) {
    *out = mmap(nullptr, size, protection & 7, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return *out == MAP_FAILED ? int(0x8002000C) : 0;
}
static int k_unmap(void* p, size_t size) { return sce(munmap(p, size)); }
static int k_protect(const void* p, size_t size, int protection) {
    uintptr_t from = uintptr_t(p) & ~4095ul, to = (uintptr_t(p) + size + 4095) & ~4095ul;
    return sce(mprotect(reinterpret_cast<void*>(from), to - from, protection & 7));
}
static int k_notify(int, const char* request, size_t, int) { return fprintf(stderr, "[system] notification: %s\n", request + 45), 0; }
static int t_create(pthread_t* t, const void*, void* (*run)(void*), void* arg, const char* name) {
    fprintf(stderr, "[system] thread %s\n", name);
    return pthread_create(t, nullptr, run, arg);
}
static int t_join(pthread_t t, void** out) { return pthread_join(t, out); }

// ---- The game's module: empty, except for the first bytes of the functions that the plugin looks at ----
static unsigned char* game;
static bool loaded = false;
static const size_t GAME_SIZE = 0x4000000;
static void put(uint64_t rva, std::initializer_list<int> bytes) {
    for (int b : bytes) game[rva++] = (unsigned char)b;
}
static void make_game() {
    game = static_cast<unsigned char*>(mmap(nullptr, GAME_SIZE, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
    put(0x986e00, {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x53, 0x48, 0x83, 0xec, 0x38});
    put(0x987770, {0x48, 0x8b, 0x47, 0x50, 0x48, 0x8b, 0x40, 0x10, 0xc3});
    put(0x977d50, {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x53, 0x48, 0x83, 0xec, 0x18});
    put(0x9784f0, {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x53, 0x48, 0x83, 0xec, 0x58});
    memcpy(game + BsdAdditive::kTabSwitchRva, BsdAdditive::kTabSwitch, sizeof BsdAdditive::kTabSwitch);
    memcpy(game + BsdAdditive::kFromResultRva, BsdAdditive::kFromResult, sizeof BsdAdditive::kFromResult);
}
static int m_list(OrbisKernelModule* out, size_t, size_t* count) {  // The system's modules are there from the start.
    for (int i = 0; i < 40; ++i) out[i] = i + 1;
    return out[40] = 100, *count = loaded ? 41 : 40, 0;
}
static int m_info(OrbisKernelModule module, OrbisKernelModuleInfo* info) {
    strcpy(info->name, module == 100 ? "Il2CppUserAssemblies.prx" : "libkernel.sprx");
    info->segmentCount = 1;
    info->segmentInfo[0] = {game, uint32_t(GAME_SIZE), 5};
    return 0;
}
static int m_find(OrbisKernelModule, const char* symbol, void** out) {  // Any il2cpp function: a place in the module that returns at once.
    static std::map<string, int> known;
    if (strncmp(symbol, "il2cpp_", 7)) return int(0x80020003);
    int at = 0x1000 + 16 * known.emplace(symbol, int(known.size())).first->second;
    return put(uint64_t(at), {0x31, 0xc0, 0xc3}), *out = game + at, 0;  // And answers with nothing.
}
static int m_memory(void* p, void** from, void** to, int32_t* protection) {
    if (static_cast<unsigned char*>(p) < game || static_cast<unsigned char*>(p) >= game + GAME_SIZE) return int(0x8002000D);
    return *from = game, *to = game + GAME_SIZE, *protection = 5, 0;
}
// The game's functions for the mods: the real first bytes, then one that counts the call and returns.
static std::vector<uint64_t> modFunctions;
static int* calls() { return reinterpret_cast<int*>(game + 0x100); }
static void make_mod_functions(const char* path) {
    std::ifstream in(path);
    string address, bytes;
    while (in >> address >> bytes) {
        uint64_t rva = std::stoull(address, nullptr, 16);
        std::vector<unsigned char> code;
        for (size_t i = 0; i < bytes.size(); i += 2) code.push_back((unsigned char)std::stoi(bytes.substr(i, 2), nullptr, 16));
        auto ends = [&](std::initializer_list<int> with) { return code.size() >= with.size() && std::equal(with.begin(), with.end(), code.end() - long(with.size())); };
        auto add = [&](std::initializer_list<int> more) { code.insert(code.end(), more.begin(), more.end()); };
        auto place = [&](uint64_t target, int behind) {  // A 32-bit distance, as code for reading from there has it.
            int32_t distance = int32_t(int64_t(target) - int64_t(rva + code.size() + 4 + size_t(behind)));
            for (int i = 0; i < 4; ++i) code.push_back((unsigned char)(distance >> 8 * i));
        };
        static const unsigned char FRAME[] = {0x48, 0x89, 0xe5};  // mov rbp, rsp
        bool frame = std::search(code.begin(), code.end(), FRAME, FRAME + 3) != code.end();
        if (ends({0x80, 0x3d})) place(0x200, 1), add({0});       // cmp byte [there], 0
        else if (ends({0x48, 0x8b, 0x05})) place(0x200, 0);      // mov rax, [there]
        add({0xff, 0x05}), place(0x100, 0);                      // inc dword [calls]
        add({0x31, 0xc0});
        if (frame) add({0x48, 0x89, 0xec, 0x5d});
        add({0xc3});
        memcpy(game + rva, code.data(), code.size());
        modFunctions.push_back(rva);
    }
}
static int locks = 0;
static int lock_init(void** lock, void*, const char*) { return *lock = new pthread_mutex_t(PTHREAD_MUTEX_INITIALIZER), 0; }
static int lock_take(void** lock) { return ++locks, pthread_mutex_lock(static_cast<pthread_mutex_t*>(*lock)); }
static int lock_give(void** lock) { return --locks, pthread_mutex_unlock(static_cast<pthread_mutex_t*>(*lock)); }
static size_t memory_size() { return 100 << 20; }
static int memory_free(size_t* size) { return *size = 100 << 20, 0; }
static int memory_free_at(long, long, size_t, long* at, size_t* size) { return *at = 0, *size = 100 << 20, 0; }
static int neo() { return 0; }
static int offline() { return int(0x80410101); }

#define F(name, function) {name, reinterpret_cast<void*>(function)}
static const std::map<string, void*> SYSTEM{
    F("open", ps4_open), F("sceKernelOpen", ps4_kernel_open), F("sceKernelRead", k_read), F("sceKernelWrite", k_write), F("sceKernelClose", k_close), F("sceKernelFchmod", k_fchmod),
    F("sceKernelMkdir", k_mkdir), F("sceKernelRename", k_rename), F("sceKernelUnlink", k_unlink), F("sceKernelStat", k_stat), F("sceKernelUsleep", k_usleep), F("sceKernelGetProcessTime", k_time),
    F("sceKernelMmap", k_map), F("sceKernelMunmap", k_unmap), F("sceKernelMprotect", k_protect), F("sceKernelSendNotificationRequest", k_notify), F("sceKernelGetModuleList", m_list),
    F("sceKernelGetModuleInfo", m_info), F("sceKernelDlsym", m_find), F("sceKernelQueryMemoryProtection", m_memory), F("scePthreadCreate", t_create), F("scePthreadJoin", t_join),
    F("scePthreadMutexInit", lock_init), F("scePthreadMutexLock", lock_take), F("scePthreadMutexUnlock", lock_give), F("sceKernelGetDirectMemorySize", memory_size),
    F("sceKernelAvailableFlexibleMemorySize", memory_free), F("sceKernelAvailableDirectMemorySize", memory_free_at), F("sceKernelIsNeoMode", neo), F("scePthreadSelf", pthread_self)};

static void crashed(int signal, siginfo_t*, void* context) {
    auto* c = static_cast<ucontext_t*>(context);
    auto rip = c->uc_mcontext.gregs[REG_RIP];
    fprintf(stderr, "signal %d in %s, plugin address 0x%llx\n", signal, rip >= (long long)ps4_open && rip < (long long)ps4_kernel_open ? "open()" : "the plugin or the system",
            rip - reinterpret_cast<long long>(base));
    auto* stack = reinterpret_cast<long long*>(c->uc_mcontext.gregs[REG_RSP]);
    for (int i = 0, shown = 0; i < 4000 && shown < 8; ++i)
        if (long long a = stack[i] - reinterpret_cast<long long>(base); a > 0 && a < long(span)) fprintf(stderr, "  0x%llx\n", a), ++shown;
    _exit(4);
}
static int check(bool good, const char* what) { return good ? 0 : (fprintf(stderr, "wrong: %s\n", what), 1); }

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    root = argv[2];
    gameThread = pthread_self();
    std::ifstream in(argv[1], std::ios::binary);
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
            const char* name = names + s.st_name;
            uint64_t value = 0;
            if (ELF64_R_TYPE(r->r_info) == R_X86_64_RELATIVE) {
                target = reinterpret_cast<uint64_t>(base) + uint64_t(r->r_addend);
                continue;
            }
            if (s.st_shndx) value = reinterpret_cast<uint64_t>(base) + s.st_value;
            else if (auto f = SYSTEM.find(name); f != SYSTEM.end()) value = reinterpret_cast<uint64_t>(f->second);
            else if (!strncmp(name, "sce", 3)) value = reinterpret_cast<uint64_t>(offline);  // Network libraries.
            else value = reinterpret_cast<uint64_t>(dlsym(RTLD_DEFAULT, name));
            if (!value && ELF64_ST_BIND(s.st_info) != STB_WEAK) fprintf(stderr, "no stand-in for %s\n", name);
            target = value + (ELF64_R_TYPE(r->r_info) == R_X86_64_JUMP_SLOT ? 0 : uint64_t(r->r_addend));
        }
    for (int i = 0; i < head->e_phnum; ++i)
        if (parts[i].p_type == PT_LOAD && parts[i].p_flags & PF_X) mprotect(base + parts[i].p_vaddr, (parts[i].p_memsz + 0x3FFF) & ~0x3FFFul, PROT_READ | PROT_EXEC);
    make_game();
    if (argc > 4) make_mod_functions(argv[4]);
    static unsigned char original[64][32];
    for (size_t i = 0; i < modFunctions.size(); ++i) memcpy(original[i], game + modFunctions[i], 32);
    static char alternate[65536];
    stack_t spare{alternate, 0, sizeof alternate};
    sigaltstack(&spare, nullptr);
    struct sigaction action {};
    action.sa_sigaction = crashed, action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    for (int s : {SIGSEGV, SIGBUS, SIGILL, SIGTRAP, SIGABRT}) sigaction(s, &action, nullptr);

    auto start = argc > 3 && !strcmp(argv[3], "straight") ? start_straight : start_shifted;
    unsigned char before[32], after[32];
    memcpy(before, reinterpret_cast<void*>(ps4_open), sizeof before);
    fprintf(stderr, "[system] start: %d\n", int(start(base + d[DT_INIT])));
    int wrong = check(memcmp(before, reinterpret_cast<void*>(ps4_open), 14), "open() is not hooked");
    // Other plugins and the game open files before and after the game's code is there. Before that, it can be many.
    mkdir(at("/app0").c_str(), 0777);
    close(open(at("/app0/file").c_str(), O_CREAT | O_WRONLY, 0666));
    auto kernel_open = start == start_shifted ? shifted_open : ps4_kernel_open;
    for (int i = 0; i < 206; ++i) {
        loaded = i >= 200;
        if (i == 200) usleep(60000);  // The helper thread sees the game's code first.
        int f = i % 2 ? ps4_open("/app0/file", 0) : kernel_open("/app0/file", 0, 0);
        wrong += check(f >= 0 && !close(f), "a file of the game does not open");
        wrong += check(kernel_open("/app0/none", 0, 0) == int(0x80020002), "a missing file has another error");
    }
    fprintf(stderr, "[game] song files read: %d\n", songFiles);
    wrong += check(!elsewhere, "the songs are not set up on the game's thread");
    for (uint64_t rva : {0x986e00ul, 0x977d50ul, 0x9784f0ul, (unsigned long)BsdAdditive::kFromResultRva})
        fprintf(stderr, "[game] %#lx %s\n", (unsigned long)rva, game[rva] == 0xff ? "hooked" : "as it was");
    wrong += check(!memcmp(game + BsdAdditive::kTabSwitchRva, BsdAdditive::kTabSwitch, sizeof BsdAdditive::kTabSwitch), "the tab is on before there are songs");
    int hooked = 0, called = 0;
    static void* object[8192];  // Every part of it points to itself.
    for (void*& part : object) part = object;
    for (uint64_t rva : modFunctions)
        if (game[rva] == 0xff) {
            int before = *calls();
            reinterpret_cast<void* (*)(void*, void*, void*, void*, void*, void*, void*, void*, void*, void*, void*, void*, float, float, float, float, float, float, float, float)>(game + rva)(
                object, object, object, object, object, object, object, object, object, object, object, object, 1, 1, 1, 1, 1, 1, 1, 1);
            ++hooked, called += *calls() == before + 1;
        }
    fprintf(stderr, "[game] mods: %d functions, %d of them reached\n", hooked, called);
    fprintf(stderr, "[system] stop: %d\n", int(start(base + d[DT_FINI])));
    memcpy(after, game + 0x986e00, 1);
    wrong += check(after[0] == 0x55 && game[BsdAdditive::kFromResultRva] == 0x55, "the game's code is not restored");
    wrong += check(!locks, "a lock is still taken");
    for (size_t i = 0; i < modFunctions.size(); ++i) wrong += check(!memcmp(original[i], game + modFunctions[i], 32), "a function for the mods is not restored");
    fprintf(stderr, "[system] finished, %d problems\n", wrong);
    fflush(nullptr);
    _exit(wrong ? 1 : 0);
}
