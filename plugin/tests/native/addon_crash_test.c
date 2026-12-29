// What happens after a made-up crash: what logs/crash.txt says, that the game is closed, and that a second mistake and a broken stack do no harm.
#include <assert.h>
#include <pthread.h>
#include <stdlib.h>
#include <unistd.h>
#undef PLUGIN_VERSION
#define PLUGIN_VERSION "v1"
#include "../../addons/crash.c"

static char said[1 << 16], logged[400], told[300];
static size_t size;
static int usual, ours, opened, naps;
static bool missing, other_way;
static _Atomic int closed;
static uint64_t *own_end;
static const char *const names[] = { "eboot.bin", "Il2CppUserAssemblies.prx", "libkernel.sprx", "libSceSystemService.sprx", "better-song-list.prx" };
static char code[5][0x1000];
static const struct orb_mod g_mod = { .id = "better-song-list", .name = "Better Song List" };
int mods_count(void) { return 1; }
const struct orb_mod *mods_at(int i) { return assert(!i), &g_mod; }

static int action(int signal, const struct action *new, struct action *old) {
    assert(!old);
    if (!new->handler) return usual++, 0;
    assert(new->handler == crashed && new->flags == 0x40);
    return ours++, signal == FPE ? -1 : 0;
}
static int32_t leave(const char *path, const char *arguments[]) { return assert(!strcmp(path, "exit") && !arguments), closed++, 0; }
static void tell(const char *message) { strcpy(told, message); }
int sceKernelGetModuleList(OrbisKernelModule *out, size_t room, size_t *count) { assert(room >= 5); for (int i = 0; i < 5; i++) out[i] = i; return *count = 5, 0; }
int sceKernelGetModuleInfo(OrbisKernelModule m, OrbisKernelModuleInfo *out) { strcpy(out->name, names[m]); out->segmentInfo[0].address = code[m]; out->segmentInfo[0].size = 0x1000; out->segmentCount = 1; return 0; }
static int32_t install(int signal, void (*handler)(int, uint8_t *)) { (void)signal; return assert(handler == crashed_too), ours++, 0; }
static int32_t take_away(int signal) { (void)signal; return usual++, 0; }
int sceKernelDlsym(OrbisKernelModule m, const char *name, void **out) {  // The system's modules have numbers that are not in the list.
    if (missing) return -1;
    if (m == 0x2001 && !strcmp(name, "sigaction") && !other_way) return *out = (void *)action, 0;
    if (m == 0x2001 && !strcmp(name, "sceKernelInstallExceptionHandler")) return *out = (void *)install, 0;
    if (m == 0x2001 && !strcmp(name, "sceKernelRemoveExceptionHandler")) return *out = (void *)take_away, 0;
    if (m == 0x17 && !other_way && !strcmp(name, "sceSystemServiceLoadExec")) return *out = (void *)leave, 0;
    return -1;
}
OrbisPthread scePthreadSelf(void) { return pthread_self(); }
int scePthreadCreate(OrbisPthread *thread, const void *a, void *(*run)(void *), void *argument, const char *name) { (void)a, (void)name; return pthread_create(thread, NULL, run, argument); }
int sceKernelUsleep(uint32_t us) { assert(us == 100000); __atomic_fetch_add(&naps, 1, __ATOMIC_RELAXED); return usleep(200); }
int32_t sceKernelIsStack(void *at, void **from, void **to) { (void)at; return *from = NULL, *to = own_end, 0; }
uint64_t sceKernelGetProcessTime(void) { return 12345678; }
int bs_create(const char *path) { assert(!strcmp(path, CRASH_LOG)); return opened++, 5; }
int64_t sceKernelWrite(int fd, const void *data, size_t n) { assert(fd == 5 && size + n < sizeof(said)); memcpy(said + size, data, n), said[size += n] = 0; return (int64_t)n; }
int sceKernelClose(int fd) { return assert(fd == 5), 0; }
void bs_log_as(const char *addon, const char *format, ...) { (void)addon; va_list v; va_start(v, format); vsnprintf(logged, sizeof(logged), format, v); va_end(v); }

static struct state *state_in(uint8_t *context, int at) { return (struct state *)(context + at); }
__attribute__((no_sanitize("address")))  // Otherwise its variables are not on the real stack, where the crash is looked for.
int main(void) {
    missing = true, crash_start(tell), assert(strstr(logged, "crashes are not written down")), crash_stop(), assert(!usual);
    missing = false, other_way = true, crash_start(tell), assert(ours == 4 && !strcmp(logged, "4 of 4 kinds of crashes are written to crash.txt") && !g_leaver), crash_stop(), assert(usual == 4);
    other_way = false, g_install = NULL, g_remove = NULL, ours = usual = 0;
    crash_start(tell), assert(!strcmp(logged, "3 of 4 kinds of crashes are written to crash.txt, and the game is closed after one") && ours == 4);
    crash_modules(), assert(g_modules == 5);

    // The registers name the stack that the handler runs on, so this one is there, too.
    _Alignas(16) uint8_t context[0x400] = { 0 };
    uint64_t own[64] = { 0 };
    own_end = own + 64;
    own[10] = (uint64_t)&own[20], own[11] = (uint64_t)code[4] + 0x123;
    own[20] = (uint64_t)&own[5], own[21] = (uint64_t)code[0] + 0x456;  // The next one would go back down.
    own[30] = (uint64_t)code[1] + 0x789;
    *state_in(context, 0x40) = (struct state){ .rip = (uint64_t)code[1] + 0x10, .rsp = (uint64_t)&own[2], .rbp = (uint64_t)&own[10], .address = 0x18, .trap = 12, .rax = 0xabc };
    crashed(SEGV, NULL, context);
    assert(opened == 1 && usual == 4 && closed == 1 && !strcmp(told, "Beat Saber had an error and was closed.\nLast mod in it: Better Song List"));
    static const char start[] = "OrBeats v1, 12.346 s after the start: signal 11, the game's main thread\ntrap 12, error 0, address 0x18\nat Il2CppUserAssemblies.prx+0x10\nrax abc ";
    assert(!strncmp(said, start, sizeof(start) - 1));
    assert(strstr(said, "\nfrom better-song-list.prx+0x123\nfrom eboot.bin+0x456\non the stack:\n   better-song-list.prx+0x123\n   eboot.bin+0x456\n   Il2CppUserAssemblies.prx+0x789\n"));
    crashed(SEGV, NULL, context), assert(opened == 1 && usual == 8 && closed == 1);  // Its own mistakes are not written.

    // The other place for the registers, a jump to nowhere, and a frame that is not one.
    g_crashed = g_over = false, size = 0, memset(context, 0, sizeof(context));
    *state_in(context, 0x10) = (struct state){ .rsp = (uint64_t)&own[2], .rbp = 0x1234, .trap = 9 };
    crashed(BUS, NULL, context);
    assert(strstr(said, "signal 10") && strstr(said, "trap 9") && strstr(said, "at 0, in no module") && !strstr(said, "from"));
    g_crashed = g_over = false, size = 0, memset(context, 0, sizeof(context)), crashed(ILL, NULL, context);
    assert(strstr(said, "not where they are expected"));
    crash_stop(), assert(ours == 4);
    puts("all good");
}
