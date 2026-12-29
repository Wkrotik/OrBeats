// When the game crashes: writes down where, to logs/crash.txt, and closes it as if you had closed it yourself.
// The PS4's own way ends in an error screen that never goes away, and it keeps nothing that a player could send.
// SPDX-License-Identifier: GPL-3.0-only
#define ADDON "CRASH"
#include <stdarg.h>
#include <stdatomic.h>
#include <stddef.h>
#include "addons.h"
#include "base.h"
#include "mods.h"

#define CRASH_LOG ORB_LOGS "/crash.txt"
enum { ILL = 4, FPE = 8, BUS = 10, SEGV = 11, SIGNALS = 4, MODULES = 256, FRAMES = 48, STACK = 384, WAIT = 80 };
static const int g_signals[SIGNALS] = { SEGV, BUS, ILL, FPE };

// The system is made from FreeBSD 9, the toolchain's headers are not.
struct action { void (*handler)(int signal, void *info, uint8_t *context); int flags; uint32_t mask[4]; };
enum { WITH_CONTEXT = 0x40 };
struct state {  // The registers of a thread, in the context.
    uint64_t onstack, rdi, rsi, rdx, rcx, r8, r9, rax, rbx, rbp, r10, r11, r12, r13, r14, r15;
    uint32_t trap; uint16_t fs, gs; uint64_t address; uint32_t flags; uint16_t es, ds; uint64_t error, rip, cs, rflags, rsp, ss;
};
_Static_assert(offsetof(struct state, address) == 0x88 && offsetof(struct state, rip) == 0xA0 && offsetof(struct state, rsp) == 0xB8, "mcontext");

static int (*g_action)(int signal, const struct action *new, struct action *old);
static int32_t (*g_install)(int signal, void (*handler)(int signal, uint8_t *context)), (*g_remove)(int signal);  // The other way to the same thing.
static int32_t (*g_exit)(const char *path, const char *arguments[]);
static void (*g_tell)(const char *);
static OrbisPthread g_game_thread, g_crashed_thread, g_leaver;
static _Atomic bool g_crashed, g_leave, g_over;
static struct { char name[40]; uint64_t at, size; } g_module[MODULES];  // Read before: not much can be trusted afterwards.
static int g_modules, g_file = -1;
static const char *g_suspect;  // The first mod among the callers.

__attribute__((format(printf, 1, 2))) static void line(const char *format, ...) {
    char text[200];
    va_list list;
    va_start(list, format);
    int n = vsnprintf(text, sizeof(text) - 1, format, list);
    va_end(list);
    if (n < 0) return;
    if (n > (int)sizeof(text) - 2) n = sizeof(text) - 2;
    text[n++] = '\n';
    if (g_file >= 0) sceKernelWrite(g_file, text, (size_t)n);
}
static int module_at(uint64_t address) {
    for (int i = 0; i < g_modules; i++) if (address - g_module[i].at < g_module[i].size) return i;
    return -1;
}
static void place(const char *what, uint64_t address, bool caller) {
    const int m = module_at(address);
    if (m < 0) { line("%s %#llx, in no module", what, (unsigned long long)address); return; }
    line("%s %s+%#llx", what, g_module[m].name, (unsigned long long)(address - g_module[m].at));
    for (int i = 0; caller && !g_suspect && i < mods_count(); i++) {
        const char *id = mods_at(i)->id;
        const size_t n = strlen(id);
        if (!strncmp(g_module[m].name, id, n) && g_module[m].name[n] == '.') g_suspect = mods_at(i)->name;
    }
}
static void forget(void) {  // The same thing happens again after this, and then the system ends the game its own way.
    const struct action usual = { 0 };
    for (int i = 0; i < SIGNALS; i++) if (g_action) g_action(g_signals[i], &usual, NULL); else if (g_remove) g_remove(g_signals[i]);
}

__attribute__((no_sanitize("address")))  // It reads all of the stack, which the checks of the tests would take for a mistake.
static void write_down(int signal, const uint8_t *context) {
    g_file = bs_create(CRASH_LOG);
    line("OrBeats " PLUGIN_VERSION ", %.3f s after the start: signal %d, %s", (double)sceKernelGetProcessTime() / 1e6, signal, scePthreadSelf() == g_game_thread ? "the game's main thread" : "another thread");
    // Where the registers are is not written down anywhere. This thread is still on the stack that they name.
    const struct state *s = NULL;
    for (int at = 0x40; at >= 0x10 && !s; at -= 0x30) {
        const struct state *one = (const struct state *)(context + at);
        if (one->rsp - (uint64_t)&s < 0x10000) s = one;
    }
    void *from = NULL, *to = NULL;
    if (!s) line("the registers are not where they are expected");
    else {
        line("trap %u, error %#llx, address %#llx", s->trap, (unsigned long long)s->error, (unsigned long long)s->address);
        place("at", s->rip, true);
        line("rax %llx rbx %llx rcx %llx rdx %llx", (unsigned long long)s->rax, (unsigned long long)s->rbx, (unsigned long long)s->rcx, (unsigned long long)s->rdx);
        line("rsi %llx rdi %llx rbp %llx rsp %llx", (unsigned long long)s->rsi, (unsigned long long)s->rdi, (unsigned long long)s->rbp, (unsigned long long)s->rsp);
        line("r8 %llx r9 %llx r10 %llx r11 %llx", (unsigned long long)s->r8, (unsigned long long)s->r9, (unsigned long long)s->r10, (unsigned long long)s->r11);
        line("r12 %llx r13 %llx r14 %llx r15 %llx", (unsigned long long)s->r12, (unsigned long long)s->r13, (unsigned long long)s->r14, (unsigned long long)s->r15);
    }
    const uint64_t top = (s ? s->rsp : (uint64_t)&s) & ~7ull;
    if (sceKernelIsStack((void *)top, &from, &to) < 0 || (uint64_t)to <= top) to = (void *)(top + 0x400);
    const uint64_t end = (uint64_t)to;
    // Who called it: the game's code and ours keep rbp, so each frame leads to the next one. Only upwards.
    uint64_t frame = s ? s->rbp : 0, least = top;
    for (int i = 0; i < FRAMES && frame >= least && frame + 16 <= end && !(frame & 7); i++) {
        const uint64_t *at = (const uint64_t *)frame;
        place("from", at[1], true);
        least = frame + 16, frame = at[0];
    }
    // And everything on the stack that could be one, in case a function in between does not keep it.
    line("on the stack:");
    for (uint64_t at = top; at + 8 <= end && at < top + 8 * STACK; at += 8) if (module_at(*(const uint64_t *)at) >= 0) place("  ", *(const uint64_t *)at, false);
    if (g_file >= 0) sceKernelClose(g_file);
    g_file = -1;
}
static void crashed(int signal, void *info, uint8_t *context);
static void crashed_too(int signal, uint8_t *context) { crashed(signal, NULL, context); }
static void crashed(int signal, void *info, uint8_t *context) {
    (void)info;
    if (atomic_exchange(&g_crashed, true)) {
        if (g_crashed_thread == scePthreadSelf()) { forget(); return; }  // A mistake in here.
        while (!g_over) sceKernelUsleep(100000);
        return;
    }
    g_crashed_thread = scePthreadSelf();
    write_down(signal, context);
    if (g_leaver) g_leave = true;
    for (int i = 0; g_leaver && i < WAIT; i++) sceKernelUsleep(100000);
    forget();  // It did not close.
    g_over = true;
}
static void *leaver(void *nothing) {  // Another thread closes the game: the one that crashed may hold anything.
    char message[200];
    while (!g_leave) sceKernelUsleep(100000);
    if (g_suspect) snprintf(message, sizeof(message), "Beat Saber had an error and was closed.\nLast mod in it: %s", g_suspect);
    else snprintf(message, sizeof(message), "Beat Saber had an error and was closed.");
    g_tell(message);
    g_exit("exit", NULL);
    return nothing;
}

// The system's own modules are not all in the list of modules, or have no name there. So every number that one can have is asked.
static void *system_function(const char *name) {
    void *code = NULL;
    for (OrbisKernelModule m = 0; m < 0x2200; m++) if (sceKernelDlsym(m, name, &code) == 0 && code) { bs_log("%s is in module %#x", name, (unsigned)m); return code; }
    bs_log("%s is not in this system", name);
    return NULL;
}
void crash_modules(void) {
    static OrbisKernelModule list[MODULES];
    static OrbisKernelModuleInfo info;
    size_t count = 0;
    g_modules = 0;
    if (sceKernelGetModuleList(list, MODULES, &count) < 0) return;
    for (size_t i = 0; i < count && i < MODULES; i++) {
        memset(&info, 0, sizeof(info)), info.size = sizeof(info);
        if (sceKernelGetModuleInfo(list[i], &info) < 0 || !info.segmentCount) continue;
        snprintf(g_module[g_modules].name, sizeof(g_module->name), "%.39s", info.name);
        g_module[g_modules].at = (uint64_t)info.segmentInfo[0].address, g_module[g_modules++].size = info.segmentInfo[0].size;
    }
}
void crash_start(void (*tell)(const char *message)) {
    g_game_thread = scePthreadSelf(), g_tell = tell;
    crash_modules();
    *(void **)&g_action = system_function("sigaction");
    if (!g_action) *(void **)&g_install = system_function("sceKernelInstallExceptionHandler"), *(void **)&g_remove = system_function("sceKernelRemoveExceptionHandler");
    *(void **)&g_exit = system_function("sceSystemServiceLoadExec");
    if (!g_action && !g_install) { bs_log("crashes are not written down"); return; }
    const struct action ours = { .handler = crashed, .flags = WITH_CONTEXT };
    int on = 0;
    for (int i = 0; i < SIGNALS; i++) {
        const int32_t result = g_action ? g_action(g_signals[i], &ours, NULL) : g_install(g_signals[i], crashed_too);
        if (result == 0) on++; else bs_log("signal %d: %#x", g_signals[i], (unsigned)result);
    }
    if (!on || !g_exit || scePthreadCreate(&g_leaver, NULL, leaver, NULL, "orbeats crash") < 0) g_leaver = 0;
    bs_log("%d of %d kinds of crashes are written to crash.txt%s", on, SIGNALS, g_leaver ? ", and the game is closed after one" : "");
}
void crash_stop(void) { forget(); }
