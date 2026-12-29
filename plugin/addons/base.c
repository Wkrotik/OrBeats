// Starts the mods, looks up the game's names for them and hooks its methods.
// SPDX-License-Identifier: GPL-3.0-only
#include <stdarg.h>

static const char *g_loading = "ADDONS";  // The one that is starting.
#define ADDON g_loading
#include "addons.h"
#include "base.h"
#include "mods.h"
#include "relocate.h"

#define X(ret, name, args) ret (*il2cpp_##name) args;
BS_IL2CPP(X)
#undef X

// ---------------------------------------------------------------- log

static void (*g_log)(const char *);

void bs_log_as(const char *addon, const char *format, ...) {
    if (!g_log) return;
    char line[512];
    int n = snprintf(line, sizeof(line), "[%s] ", addon);
    va_list ap;
    va_start(ap, format);
    vsnprintf(line + n, sizeof(line) - (size_t)n, format, ap);
    va_end(ap);
    g_log(line);
}

// ---------------------------------------------------------------- names

BsClass *bs_class(const char *path) {
    char buf[256];
    if (strlen(path) >= sizeof(buf)) return NULL;
    strcpy(buf, path);
    char *nested = strchr(buf, '/');
    if (nested) *nested++ = 0;
    char *name = strrchr(buf, '.');
    const char *ns = name ? buf : "";
    if (name) *name++ = 0; else name = buf;
    size_t count = 0;
    void **assemblies = il2cpp_domain_get_assemblies(il2cpp_domain_get(), &count);
    BsClass *k = NULL;
    for (size_t i = 0; i < count && !k; i++) {
        void *image = il2cpp_assembly_get_image(assemblies[i]);
        if (image) k = il2cpp_class_from_name(image, ns, name);
    }
    while (k && nested) {
        char *next = strchr(nested, '/');
        if (next) *next++ = 0;
        void *it = NULL;
        BsClass *n;
        while ((n = il2cpp_class_get_nested_types(k, &it)) && strcmp(il2cpp_class_get_name(n), nested)) {}
        k = n;
        nested = next;
    }
    if (!k) bs_log("not in this game: class %s", path);
    return k;
}

int bs_field(const char *cls, const char *field) {
    BsClass *k = bs_class(cls);
    void *f = k ? il2cpp_class_get_field_from_name(k, field) : NULL;
    if (!f) { bs_log("not in this game: field %s.%s", cls, field); return -1; }
    return (int)il2cpp_field_get_offset(f);
}

BsMethod *bs_method(const char *cls, const char *name, unsigned argc) {
    BsClass *k = bs_class(cls);
    BsMethod *m, *found = NULL;
    void *it = NULL;
    while (k && (m = il2cpp_class_get_methods(k, &it))) {
        if (strcmp(il2cpp_method_get_name(m), name) || il2cpp_method_get_param_count(m) != argc || il2cpp_method_is_generic(m)) continue;
        if (found) { bs_log("more than one method %s.%s with %u arguments", cls, name, argc); return NULL; }
        found = m;
    }
    if (!found || !*(void *const *)found) { bs_log("not in this game: method %s.%s with %u arguments", cls, name, argc); return NULL; }
    return found;
}

// ---------------------------------------------------------------- hooks

enum { HOOKS = 512, ROOM = 0x20000 };
struct hook { uint8_t *fn, old[BS_JUMP + 16], bytes[BS_JUMP + 16]; int size; };
static struct hook g_hook[HOOKS];
static int g_hooks, g_ready;  // Written to the game, and prepared after those.
static uint8_t *g_moved;      // The moved starts of all hooked functions.
static size_t g_moved_size;
static uint64_t g_text, g_text_size;

bool bs_hook(const char *cls, const char *name, unsigned argc, void *hook, void **original) {
    BsMethod *m = bs_method(cls, name, argc);
    if (!m) return false;
    uint8_t *fn = *(uint8_t **)m;  // a method's record starts with its code address
    const char *why = "";
    if ((uint64_t)fn < g_text || (uint64_t)fn - g_text + 64 > g_text_size) { bs_log("%s.%s is not in the game's code", cls, name); return false; }
    if (bs_is_jump(fn)) {  // The new hook takes the place of the other one and calls it as the original.
        for (int i = 0; i < g_ready; i++) if (g_hook[g_hooks + i].fn == fn) { bs_log("%s.%s is hooked twice", cls, name); return false; }
        if (g_hooks + g_ready == HOOKS) { bs_log("too many hooks"); return false; }
        if (sceKernelMprotect(fn, BS_JUMP, 7) < 0) { bs_log("%s.%s cannot be changed", cls, name); return false; }
        struct hook *h = &g_hook[g_hooks + g_ready++];
        *h = (struct hook){ .fn = fn, .size = BS_JUMP };
        memcpy(h->old, fn, BS_JUMP);
        memcpy(original, fn + 6, sizeof(*original));
        bs_write_jump(h->bytes, (uint64_t)hook);
        return true;
    }
    void *room = NULL;
    if (!g_moved && sceKernelMmap(0, ROOM, 7, 0x1000 | 0x2, -1, 0, &room) >= 0) g_moved = room;
    struct hook *h = &g_hook[g_hooks + g_ready];
    if (!g_moved || g_hooks + g_ready == HOOKS || g_moved_size + BS_MOVED_MAX + BS_JUMP > ROOM) { bs_log("no memory for a hook"); return false; }
    uint8_t *moved = g_moved + g_moved_size;
    int len = bs_relocate(fn, (uint64_t)fn, moved, &h->size, &why);
    if (!len) {
        bs_log("%s.%s cannot be hooked: %s (%02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x)", cls, name, why,
               fn[0], fn[1], fn[2], fn[3], fn[4], fn[5], fn[6], fn[7], fn[8], fn[9], fn[10], fn[11], fn[12], fn[13]);
        return false;
    }
    if (sceKernelMprotect(fn, (size_t)h->size, 7) < 0) { bs_log("%s.%s cannot be changed", cls, name); return false; }
    g_moved_size += ((size_t)len + 15) & ~(size_t)15;
    h->fn = fn;
    memcpy(h->old, fn, (size_t)h->size);
    memset(h->bytes, 0x90, sizeof(h->bytes));
    bs_write_jump(h->bytes, (uint64_t)hook);
    *original = moved;
    g_ready++;
    return true;
}

static void *(*g_symbol)(const char *name);
void *bs_runtime(const char *name) { return strncmp(name, "il2cpp_", 7) ? NULL : g_symbol(name); }

// Writes what was prepared, or forgets it.
static void write_hooks(bool wanted) {
    for (int j = 0; wanted && j < g_ready; j++) memcpy(g_hook[g_hooks + j].fn, g_hook[g_hooks + j].bytes, (size_t)g_hook[g_hooks + j].size);
    if (wanted) g_hooks += g_ready;
    g_ready = 0;
}

// Unity uses an IL2CPP string (object header, signed length, UTF-16 data).
// Only main-thread errors, assertions and exceptions. Keep the callback bounded
// even when a broken component throws every frame. game.txt rotates each launch.
struct unity_text { void *header[2]; int length; uint16_t data[]; };
static void unity_line(const struct unity_text *s, char *out, size_t cap) {
    size_t i = 0;
    if (s && s->length > 0) for (; i < (size_t)s->length && i + 1 < cap; ++i) {
        unsigned c = s->data[i];
        out[i] = c < 32 ? ' ' : c < 127 ? (char)c : '?';
    }
    out[i] = 0;
}
static void (*unity_original)(void *, void *, int, bool, const BsMethod *);
static void unity_error(void *message, void *stack, int type, bool main_thread, const BsMethod *method) {
    static unsigned count;
    static char last[256];
    if (main_thread && (type == 0 || type == 1 || type == 4) && count < 64) {
        char text[256], from[160];
        unity_line(message, text, sizeof text);
        if (*text && strcmp(last, text)) {
            strcpy(last, text);
            unity_line(stack, from, sizeof from);
            ++count;
            bs_log_as("UNITY", "%s: %s%s%s", type == 4 ? "exception" : type == 1 ? "assert" : "error", text, *from ? " at " : "", from);
            if (count == 64) bs_log_as("UNITY", "error limit reached for this session");
        }
    }
    unity_original(message, stack, type, main_thread, method);
}
static void unity_start(void) {
    BsMethod *enable = bs_method("UnityEngine.Application", "SetLogCallbackDefined", 1);
    if (!enable) return;
    bool ok = bs_hook("UnityEngine.Application", "CallLogCallback", 4, (void *)unity_error, (void **)&unity_original);
    write_hooks(ok);
    if (ok) {
        BS_CODE(enable, void, bool)(true, enable);
        bs_log_as("UNITY", "main-thread errors enabled (64 per session)");
    }
}

// ---------------------------------------------------------------- start

void addons_start(uint64_t text, uint64_t size, void *(*symbol)(const char *name), void (*log)(const char *line), void (*tell)(const char *message)) {
    g_log = log, g_text = text, g_text_size = size, g_symbol = symbol;
#define X(ret, name, args) if (!(il2cpp_##name = (ret (*) args)symbol("il2cpp_" #name))) { bs_log("not in this game: il2cpp_" #name); tell("Mods are off.\nThis version of the game is different."); return; }
    BS_IL2CPP(X)
#undef X
    bs_folder(ORB_HOME), bs_folder(ORB_CHOSEN), bs_options_start();
    char off[256] = "";
    crash_start(tell);
    const int count = mods_find();  // The mods for maps come first: they check the original game before they install their own hooks.
    crash_modules();
    for (int i = 0; i <= count; i++) {
        if (i == mods_map_count()) g_loading = "UNITY", unity_start();
        if (i == count) break;
        g_loading = mods_at(i)->id;
        const bool on = mods_begin(i);
        bs_log(on ? "on, %d functions hooked" : "off, nothing was changed for it", g_ready);
        write_hooks(on);
        if (on) mods_running(i);
        else if (strlen(off) + strlen(mods_at(i)->name) + 3 < sizeof(off)) snprintf(off + strlen(off), sizeof(off) - strlen(off), "%s%s", off[0] ? ", " : "", mods_at(i)->name);
    }
    g_loading = "ADDONS";
    if (!off[0]) return;
    char message[400];
    snprintf(message, sizeof(message), "Turned off: %s.\nThis version of the game is different.", off);
    tell(message);
}

void addons_remove(void) {
    crash_stop();
    while (g_hooks) { g_hooks--; memcpy(g_hook[g_hooks].fn, g_hook[g_hooks].old, (size_t)g_hook[g_hooks].size); }
}
