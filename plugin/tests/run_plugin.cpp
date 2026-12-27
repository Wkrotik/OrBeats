// run_plugin <orbeats.elf> <root folder> [straight]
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

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>

#include "additive_module_symbols.h"
#include "song_tab.h"
#include <orbis/libkernel.h>

using std::string;
static string root;
static char* base;
static size_t span;
static pthread_t gameThread;
static bool elsewhere = false;  // The songs were set up on another thread, while the game goes on.
static int sce(long result) { return result < 0 ? int(0x80020000u | unsigned(errno)) : int(result); }
static string at(const char* path) { return root + path; }

// ---- open(), as in the PS4's libkernel ----
extern "C" int native_open(const char* path, int flags, int mode) {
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
    return game[at] = 0xc3, *out = game + at, 0;
}
static int m_memory(void* p, void** from, void** to, int32_t* protection) {
    if (static_cast<unsigned char*>(p) < game || static_cast<unsigned char*>(p) >= game + GAME_SIZE) return int(0x8002000D);
    return *from = game, *to = game + GAME_SIZE, *protection = 5, 0;
}
static int offline() { return int(0x80410101); }

#define F(name, function) {name, reinterpret_cast<void*>(function)}
static const std::map<string, void*> SYSTEM{
    F("open", ps4_open), F("sceKernelOpen", ps4_kernel_open), F("sceKernelRead", k_read), F("sceKernelWrite", k_write), F("sceKernelClose", k_close), F("sceKernelFchmod", k_fchmod),
    F("sceKernelMkdir", k_mkdir), F("sceKernelRename", k_rename), F("sceKernelUnlink", k_unlink), F("sceKernelUsleep", k_usleep), F("sceKernelGetProcessTime", k_time),
    F("sceKernelMmap", k_map), F("sceKernelMunmap", k_unmap), F("sceKernelMprotect", k_protect), F("sceKernelSendNotificationRequest", k_notify), F("sceKernelGetModuleList", m_list),
    F("sceKernelGetModuleInfo", m_info), F("sceKernelDlsym", m_find), F("sceKernelQueryMemoryProtection", m_memory), F("scePthreadCreate", t_create), F("scePthreadJoin", t_join)};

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
    wrong += check(!elsewhere, "the songs are not set up on the game's thread");
    for (uint64_t rva : {0x986e00ul, 0x977d50ul, 0x9784f0ul, (unsigned long)BsdAdditive::kFromResultRva})
        fprintf(stderr, "[game] %#lx %s\n", (unsigned long)rva, game[rva] == 0xff ? "hooked" : "as it was");
    wrong += check(!memcmp(game + BsdAdditive::kTabSwitchRva, BsdAdditive::kTabSwitch, sizeof BsdAdditive::kTabSwitch), "the tab is on before there are songs");
    fprintf(stderr, "[system] stop: %d\n", int(start(base + d[DT_FINI])));
    memcpy(after, game + 0x986e00, 1);
    wrong += check(after[0] == 0x55 && game[BsdAdditive::kFromResultRva] == 0x55, "the game's code is not restored");
    fprintf(stderr, "[system] finished, %d problems\n", wrong);
    fflush(nullptr);
    _exit(wrong ? 1 : 0);
}
