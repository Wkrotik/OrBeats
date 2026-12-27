// The frame around customdata.c: the list of hooked functions, the detours, the running level and Mapping Extensions.
//
// Taken from Custom4Saber 2.00 (platform/ps4/plugin/main.c, commit 562ca92, 2026-12-21), https://github.com/Mateusz-Dera/Custom4Saber,
// GPL-3.0. Changed for OrBeats from 2026-12-27 on: README.md lists what.
#include <math.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include <orbis/libkernel.h>
#include <GoldHEN/GoldHEN.h>
#include <GoldHEN/HDE64.h>

#include "mods.h"

#define FOLDER "/data/GoldHEN/AFR/CUSA12878"
#define LEVEL_PREFIX "bsd_additive_"  // Of every song that OrBeats installs.

// ---------------------------------------------------------------- log

static int g_logfd = -1;
static unsigned g_logged;
static OrbisPthreadMutex g_logmtx;

__attribute__((format(printf, 1, 2))) static void slog(const char *fmt, ...) {
    if (g_logfd < 0) return;
    char buf[1024];
    uint64_t t = sceKernelGetProcessTime();
    int n = snprintf(buf, sizeof(buf), "[%4llu.%03llu] ", (unsigned long long)(t / 1000000), (unsigned long long)(t / 1000 % 1000));
    va_list ap;
    va_start(ap, fmt);
    int m = vsnprintf(buf + n, sizeof(buf) - (size_t)n - 2, fmt, ap);
    va_end(ap);
    if (m > 0) n += m;
    if (n > (int)sizeof(buf) - 2) n = sizeof(buf) - 2;
    buf[n++] = '\n';
    scePthreadMutexLock(&g_logmtx);
    if (g_logged < 4u << 20) g_logged += (unsigned)n, sceKernelWrite(g_logfd, buf, (size_t)n);
    scePthreadMutexUnlock(&g_logmtx);
}

static void hexbytes(char *out, const uint8_t *p, int n) {
    for (int i = 0; i < n; i++) sprintf(out + i * 3, "%02x ", p[i]);
    out[n * 3] = 0;
}

// ---------------------------------------------------------------- IL2CPP API

typedef void Il2CppDomain, Il2CppAssembly, Il2CppImage, Il2CppClass, Il2CppType, Il2CppObject, Il2CppString,
    Il2CppThread, Il2CppArray, FieldInfo, MethodInfo;

static Il2CppDomain *(*p_domain_get)(void);
static const Il2CppAssembly **(*p_domain_get_assemblies)(const Il2CppDomain *, size_t *);
static const Il2CppImage *(*p_assembly_get_image)(const Il2CppAssembly *);
static Il2CppClass *(*p_class_from_name)(const Il2CppImage *, const char *, const char *);
static const MethodInfo *(*p_class_get_method_from_name)(Il2CppClass *, const char *, int);
static FieldInfo *(*p_class_get_field_from_name)(Il2CppClass *, const char *);
static size_t (*p_field_get_offset)(FieldInfo *);
static const char *(*p_class_get_name)(Il2CppClass *);
static Il2CppObject *(*p_object_new)(Il2CppClass *);
static Il2CppString *(*p_string_new)(const char *);
static Il2CppArray *(*p_array_new)(Il2CppClass *, uintptr_t);
static Il2CppObject *(*p_runtime_invoke)(const MethodInfo *, void *, void **, Il2CppObject **);
static const Il2CppType *(*p_class_get_type)(Il2CppClass *);
static Il2CppObject *(*p_type_get_object)(const Il2CppType *);
static Il2CppClass *(*p_object_get_class)(void *);
static uint32_t (*p_gchandle_new)(Il2CppObject *, bool);
static void (*p_gchandle_free)(uint32_t);
static const MethodInfo *(*p_class_get_methods)(Il2CppClass *, void **);
static const char *(*p_method_get_name)(const MethodInfo *);
static uint32_t (*p_method_get_param_count)(const MethodInfo *);
static uint32_t (*p_method_get_flags)(const MethodInfo *, uint32_t *);
static Il2CppClass *(*p_class_get_nested_types)(Il2CppClass *, void **);

struct api_ent { const char *name; void **fn; };
#define API(var, sym) { sym, (void **)&var }
static struct api_ent g_api[] = {
    API(p_domain_get, "il2cpp_domain_get"),
    API(p_domain_get_assemblies, "il2cpp_domain_get_assemblies"),
    API(p_assembly_get_image, "il2cpp_assembly_get_image"),
    API(p_class_from_name, "il2cpp_class_from_name"),
    API(p_class_get_method_from_name, "il2cpp_class_get_method_from_name"),
    API(p_class_get_field_from_name, "il2cpp_class_get_field_from_name"),
    API(p_field_get_offset, "il2cpp_field_get_offset"),
    API(p_class_get_name, "il2cpp_class_get_name"),
    API(p_object_new, "il2cpp_object_new"),
    API(p_string_new, "il2cpp_string_new"),
    API(p_array_new, "il2cpp_array_new"),
    API(p_runtime_invoke, "il2cpp_runtime_invoke"),
    API(p_class_get_type, "il2cpp_class_get_type"),
    API(p_type_get_object, "il2cpp_type_get_object"),
    API(p_object_get_class, "il2cpp_object_get_class"),
    API(p_gchandle_new, "il2cpp_gchandle_new"),
    API(p_gchandle_free, "il2cpp_gchandle_free"),
    API(p_class_get_methods, "il2cpp_class_get_methods"),
    API(p_method_get_name, "il2cpp_method_get_name"),
    API(p_method_get_param_count, "il2cpp_method_get_param_count"),
    API(p_method_get_flags, "il2cpp_method_get_flags"),
    API(p_class_get_nested_types, "il2cpp_class_get_nested_types"),
};
#define N_API (sizeof(g_api) / sizeof(g_api[0]))

#include "customdata_targets.h"
// Time measurements for the log. g_perf: switches for experiments, all off.
static unsigned g_perf;
static uint64_t g_pf_upd_tsc, g_pf_init_tsc, g_pf_init_worst, g_pf_win_tsc;
static unsigned g_pf_upd_n, g_pf_init_n, g_pf_early;
static unsigned g_an_hidden;  // walls skipped this window because they are fully dissolved (customdata.c)
static uint64_t g_pf_mgr[3];  // sparkle manager, head interaction, haptic manager
static inline uint64_t pf_tsc(void) { unsigned lo, hi; __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi)); return ((uint64_t)hi << 32) | lo; }
static void tk_frame(void);
static float g_song_time;
static Il2CppClass *find_class_any(const char *full);
static void nx_note_spawn(float *ret, void *md, void *note);
static void nx_obst_spawn(float *ret, void *md, void *obst);
static uint64_t g_base;  // text segment of Il2CppUserAssemblies.prx (RVA 0)
static uint64_t g_text_size;
#define AT(rva) ((void *)(g_base + (rva)))

// ---------------------------------------------------------------- game code (v02.04 RVAs)

// name: label for the log. rva: address in the US game 2.04. exp, explen: its first code bytes; without them (functions that are only
// called) mods_verify() still compares the address with the game's own name for it.
// sym: "Namespace.Class.Nested$$Method" as the game's metadata names it; ord: which of the methods with that name in the class.
// sig: not used here.
struct target { const char *name; uint32_t rva; const char *exp; int explen; const char *sym; int ord; int sig; };
#define SIG(argc, is_static) (1 + (argc) + ((is_static) ? 0x100 : 0))
enum {
    T_MODEL_LOAD, T_ATSC_UPDATE, T_ME_NOTE_SPAWN, T_ME_OBST_SPAWN, T_ME_V2_NOTE, T_ME_V2_OBST, T_ME_V3_NOTE,
    T_ME_V3_BOMB, T_ME_V3_OBST, T_ME_OBST_MERGE, T_LIVENESS, T_ME_NOTE_COPY, T_ME_OBST_COPY, NX_TARGET_IDS,
    T_X_RING_FIRST, T_X_RING_ADD, T_X_CUTOUT, T_X_STRETCH_SETALL, T_X_CUTOUT_ANIM, T_COUNT
};
static const struct target T[T_COUNT] = {
    [T_MODEL_LOAD] = { "BeatmapLevelsModel.LoadBeatmapLevelDataAsync", 0x9877F0,
                       "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x83\xec\x68", 17, "BeatmapLevelsModel$$LoadBeatmapLevelDataAsync", 0, SIG(3, 0) },
    [T_ATSC_UPDATE] = { "AudioTimeSyncController.Update", 0x1B3E500,
                        "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x83\xec\x78", 17, "AudioTimeSyncController$$Update", 0, SIG(0, 0) },
    [T_ME_NOTE_SPAWN] = { "BeatmapObjectSpawnMovementData.GetJumpingNoteSpawnData", 0x1B5C590,
                          "\x55\x48\x89\xe5\x41\x57\x41\x56\x53\x48\x83\xec\x48\x44\x8b\x4a\x48", 17, "BeatmapObjectSpawnMovementData$$GetJumpingNoteSpawnData", 0, SIG(1, 0) },
    [T_ME_OBST_SPAWN] = { "BeatmapObjectSpawnMovementData.GetObstacleSpawnData", 0x1B5C890,
                          "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x83\xec\x28\x80\x3d", 19, "BeatmapObjectSpawnMovementData$$GetObstacleSpawnData", 0, SIG(1, 0) },
    [T_ME_V2_NOTE] = { "BeatmapDataLoaderVersion2_6_0AndEarlier.ColorNoteConverter.Convert", 0x9EF220,
                       "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x83\xec\x18\x8b\x46\x1c", 20, "BeatmapDataLoaderVersion2_6_0AndEarlier.BeatmapDataLoader.ColorNoteConverter$$Convert", 0, SIG(1, 0) },
    [T_ME_V2_OBST] = { "BeatmapDataLoaderVersion2_6_0AndEarlier.ObstacleConverter.Convert", 0x9EF590,
                       "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x83\xec\x18\x80\x3d", 19, "BeatmapDataLoaderVersion2_6_0AndEarlier.BeatmapDataLoader.ObstacleConverter$$Convert", 0, SIG(1, 0) },
    [T_ME_V3_NOTE] = { "BeatmapDataLoaderVersion3.ColorNoteConverter.Convert", 0x9E9090,
                       "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x83\xec\x18\xc5\xfa\x10\x46\x10", 22, "BeatmapDataLoaderVersion3.BeatmapDataLoader.ColorNoteConverter$$Convert", 0, SIG(1, 0) },
    [T_ME_V3_BOMB] = { "BeatmapDataLoaderVersion3.BombNoteConverter.Convert", 0x9E91D0,
                       "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x54\x53\x48\x83\xec\x10\xc5\xfa\x10\x46\x10", 20, "BeatmapDataLoaderVersion3.BeatmapDataLoader.BombNoteConverter$$Convert", 0, SIG(1, 0) },
    [T_ME_V3_OBST] = { "BeatmapDataLoaderVersion3.ObstacleConverter.Convert", 0x9E92D0,
                       "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x54\x53\x48\x83\xec\x10\x80\x3d", 17, "BeatmapDataLoaderVersion3.BeatmapDataLoader.ObstacleConverter$$Convert", 0, SIG(1, 0) },
    [T_ME_OBST_MERGE] = { "BeatmapDataObstaclesMergingTransform.ProcessData", 0x95F8A0,
                          "\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x54\x53\x80\x3d", 13, "BeatmapDataObstaclesMergingTransform.<>c__DisplayClass0_0$$<CreateTransformedData>g__ProcessData|0", 0 },
    [T_LIVENESS] = { "liveness: process object", 0x341230, "\x48\x85\xff\x0f\x84\xca\x00\x00\x00\x55\x48\x89\xe5\x41\x57", 15 },
    [T_ME_NOTE_COPY] = { "NoteData.GetCopy", 0x354C90, "\x55\x48\x89\xe5\x41\x56\x53\x48\x83\xec\x40\x80\x3d", 13, "NoteData$$GetCopy", 0, SIG(0, 0) },
    [T_ME_OBST_COPY] = { "ObstacleData.GetCopy", 0x3557B0, "\x55\x48\x89\xe5\x41\x57\x41\x56\x53\x48\x83\xec\x18\x80\x3d", 15, "ObstacleData$$GetCopy", 0, SIG(0, 0) },
    NX_TARGET_ROWS
    [T_X_RING_FIRST] = { "TrackLaneRingsRotationEffect.GetFirstRingDestinationRotationAngle", 0x1CA0100, "", 0,
                         "TrackLaneRingsRotationEffect$$GetFirstRingDestinationRotationAngle", 0, SIG(0, 0) },
    [T_X_RING_ADD] = { "TrackLaneRingsRotationEffect.AddRingRotationEffect", 0x1C9FCC0, "", 0,
                       "TrackLaneRingsRotationEffect$$AddRingRotationEffect", 0, SIG(4, 0) },
    [T_X_CUTOUT] = { "CutoutEffect.SetCutout(float)", 0x1C635D0, "", 0, "CutoutEffect$$SetCutout", 0, SIG(1, 0) },
    [T_X_STRETCH_SETALL] = { "StretchableObstacle.SetAllProperties", 0x1C51C70, "", 0, "StretchableObstacle$$SetAllProperties", 0, SIG(5, 0) },
    [T_X_CUTOUT_ANIM] = { "CutoutAnimateEffect.SetCutout", 0x1C63370, "", 0, "CutoutAnimateEffect$$SetCutout", 0, SIG(1, 0) },
};

// Field offsets of game classes: one variable per field, see fields.h. resolve_fields() sets them at start.
enum { FLD_INSIDE = 1 };
#define FIELD(var, cls, name, off, flag) static int32_t var = off;
#include "fields.h"
#undef FIELD
static const struct field { int32_t *var; const char *id, *cls, *name; int32_t flag; } g_fields[] = {
#define FIELD(var, cls, name, off, flag) { &var, #var, cls, name, flag },
#include "fields.h"
#undef FIELD
};

typedef void *(*ModelLoad_t)(void *self, void *levelId, int version, void *ct, const MethodInfo *mi);
static ModelLoad_t o_ModelLoad;
typedef void (*AtscUpdate_t)(void *self, const MethodInfo *mi);
static AtscUpdate_t o_AtscUpdate;
static const MethodInfo *m_FindObjectsOfTypeAll;

static void str_to_utf8(void *s, char *out, int cap) {
    out[0] = 0;
    if (!s) return;
    int len = *(int32_t *)((char *)s + 0x10);
    const uint16_t *ch = (const uint16_t *)((char *)s + 0x14);
    int o = 0;
    for (int i = 0; i < len && o < cap - 4; i++) {
        uint32_t c = ch[i];
        if (c < 0x80) out[o++] = (char)c;
        else if (c < 0x800) { out[o++] = 0xC0 | (c >> 6); out[o++] = 0x80 | (c & 0x3F); }
        else { out[o++] = 0xE0 | (c >> 12); out[o++] = 0x80 | ((c >> 6) & 0x3F); out[o++] = 0x80 | (c & 0x3F); }
    }
    out[o] = 0;
}
static void **arr_data(void *arr) { return (void **)((char *)arr + 0x20); }
static uintptr_t arr_len(void *arr) { return *(uintptr_t *)((char *)arr + 0x18); }
static void *str_array(const char **items, int n) {
    static Il2CppClass *text;
    if (!text) text = find_class_any("System.String");
    void *a = p_array_new(text, (uintptr_t)n);
    for (int i = 0; i < n; i++) arr_data(a)[i] = p_string_new(items[i]);
    return a;
}

static const char *cls_name(void *obj) { return obj ? p_class_get_name(p_object_get_class(obj)) : "null"; }
static Il2CppObject *invoke(const char *what, const MethodInfo *m, void *obj, void **args) {
    Il2CppObject *exc = NULL;
    Il2CppObject *r = p_runtime_invoke(m, obj, args, &exc);
    if (exc) slog("ERROR %s threw %s", what, cls_name(exc));
    return exc ? NULL : r;
}
static const char *jskip(const char *p) { while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t') p++; return p; }
// Own number parser: libc strtod is not trusted inside the game process.
static const char *jnumber(const char *p, double *out) {
    const char *s = p;
    double sign = 1, v = 0;
    if (*p == '-') { sign = -1; p++; } else if (*p == '+') p++;
    const char *d = p;
    while (*p >= '0' && *p <= '9') v = v * 10 + (*p++ - '0');
    if (*p == '.') {
        p++;
        double f = 0.1;
        while (*p >= '0' && *p <= '9') { v += (*p++ - '0') * f; f *= 0.1; }
    }
    if (p == d || (p == d + 1 && *d == '.')) return NULL;
    if (*p == 'e' || *p == 'E') {
        const char *q = p + 1;
        int es = 1, ex = 0;
        if (*q == '-') { es = -1; q++; } else if (*q == '+') q++;
        if (*q >= '0' && *q <= '9') {
            while (*q >= '0' && *q <= '9' && ex < 400) ex = ex * 10 + (*q++ - '0');
            while (ex-- > 0) v = es > 0 ? v * 10 : v / 10;
            p = q;
        }
    }
    (void)s;
    *out = sign * v;
    return p;
}

static bool file_exists(const char *path) { (void)path; return false; }  // Custom4Saber's test aids are switched on by files.

// ---------------------------------------------------------------- the running level

static bool g_mods_off = true;  // Until mods_verify() has found everything as expected.
// The song whose data the game asked for last ("" for a song of the game), and what the chart that was read last asks for. The mods rest (g_muted)
// unless both are the same song: the game keeps the chart that was played last and does not read it again.
static char g_cur_level[160], g_fx_level[160];
static struct { bool noodle, mapping, chroma; int difficulty; } g_fx;
static bool g_muted = true, g_me_on;
static bool g_nx_noodle, g_nx_chroma;
static void mods_refresh(int difficulty) {  // Negative: not known yet.
    bool mine = !g_mods_off && g_cur_level[0] && !strcmp(g_cur_level, g_fx_level) && (difficulty < 0 || difficulty == g_fx.difficulty);
    g_nx_noodle = mine && g_fx.noodle, g_nx_chroma = mine && g_fx.chroma, g_me_on = mine && g_fx.mapping;
    g_muted = !(g_nx_noodle || g_nx_chroma || g_me_on);
}
static bool own_level(void *id, char *out, int cap) {
    str_to_utf8(id, out, cap);
    return !strncmp(out, LEVEL_PREFIX, sizeof(LEVEL_PREFIX) - 1);
}
static void *hk_ModelLoad(void *self, void *levelId, int version, void *ct, const MethodInfo *mi) {
    char id[sizeof(g_cur_level)];
    bool own = own_level(levelId, id, sizeof(id));
    memcpy(g_cur_level, own ? id : "", own ? sizeof(id) : 1);
    mods_refresh(-1);
    return o_ModelLoad(self, levelId, version, ct, mi);
}

// ---------------------------------------------------------------- hook install

// Own detour: copies whole instructions until >= 14 bytes. RIP-relative `cmp byte [rip+d32], imm8` (80 3D)
// becomes `push rax; movabs rax, abs; cmp byte [rax], imm8; pop rax`. Anything else relative is refused.
static uint8_t *g_stub_page;
static int g_stub_used;

static void emit_jmp_abs(uint8_t *p, int *n, uint64_t to) {
    p[(*n)++] = 0xFF; p[(*n)++] = 0x25;
    memset(p + *n, 0, 4); *n += 4;
    memcpy(p + *n, &to, 8); *n += 8;
}

static bool check_target(int i) {
    const struct target *t = &T[i];
    if (t->rva + 32 > g_text_size) return false;
    const uint8_t *fn = AT(t->rva);
    if (!t->explen || !memcmp(fn, t->exp, (size_t)t->explen)) return true;
    char hb[3 * 20 + 1];
    hexbytes(hb, fn, 20);
    slog("MISMATCH %s rva %#x: %s", t->name, t->rva, hb);
    return false;
}

// What a detour needs to know before anything is changed: the moved code goes to the stub page, the jump into the game comes later.
struct patch { uint8_t *fn, bytes[32], old[32]; int size; };
static bool g_patched;
static struct patch g_patch[T_COUNT];
static int g_npatch;

static int detour(int i, void *hook, void **orig) {
    uint8_t *fn = AT(T[i].rva);
    if (g_npatch >= T_COUNT) return 0;
    if (!g_stub_page) {
        void *p = NULL;
        int r = sceKernelMmap(0, 0x4000, VM_PROT_ALL, 0x1000 | 0x2, -1, 0, &p);
        if (r < 0 || !p) { slog("ERROR stub mmap %x", r); return 0; }
        g_stub_page = p;
    }
    uint8_t buf[128];
    int n = 0, stolen = 0;
    while (stolen < 14) {
        hde64s hs;
        const uint8_t *ip = fn + stolen;
        if (ip[0] == 0xC5 || ip[0] == 0xC4) {  // AVX (VEX prefix): the decoder does not know these; register and memory forms
            int p = ip[0] == 0xC5 ? 2 : 3, map = ip[0] == 0xC5 ? 1 : (ip[1] & 0x1F), vl = p + 2;
            uint8_t op = ip[p], modrm = ip[p + 1];
            int mod = modrm >> 6, rm = modrm & 7;
            if (map == 1 && op == 0x77) vl = p + 1;  // vzeroupper: no operand byte
            else {
                if (mod != 3 && rm == 4) { if (mod == 0 && (ip[vl] & 7) == 5) vl += 4; vl++; }
                if (mod == 0 && rm == 5) { slog("SKIP %s: unsupported rip-relative AVX at +%d", T[i].name, stolen); return 0; }
                if (mod == 1) vl += 1; else if (mod == 2) vl += 4;
                if (map == 3 || (map == 1 && ((op >= 0x70 && op <= 0x73) || op == 0xC2 || op == 0xC4 || op == 0xC5 || op == 0xC6))) vl++;
            }
            memcpy(buf + n, ip, vl); n += vl; stolen += vl;
            continue;
        }
        // A function that ends inside the bytes to move is too short for the jump: the next function would be hit.
        if (ip[0] == 0xC3 || ip[0] == 0xC2 || ip[0] == 0xCC) { slog("SKIP %s: function ends at +%d", T[i].name, stolen); return 0; }
        unsigned len = hde64_disasm(ip, &hs);
        if (len == 0 || (hs.flags & F_ERROR)) { slog("SKIP %s: decode error at +%d", T[i].name, stolen); return 0; }
        if ((hs.flags & F_MODRM) && hs.modrm_mod == 0 && hs.modrm_rm == 5) {
            if (len == 7 && ip[0] == 0x80 && ip[1] == 0x3D) {
                int32_t d; memcpy(&d, ip + 2, 4);
                uint64_t abs = (uint64_t)(ip + 7) + (int64_t)d;
                buf[n++] = 0x50;
                buf[n++] = 0x48; buf[n++] = 0xB8; memcpy(buf + n, &abs, 8); n += 8;
                buf[n++] = 0x80; buf[n++] = 0x38; buf[n++] = ip[6];
                buf[n++] = 0x58;
            } else { slog("SKIP %s: unsupported rip-relative at +%d", T[i].name, stolen); return 0; }
        } else if (len == 6 && ip[0] == 0x0F && (ip[1] & 0xF0) == 0x80) {
            // jcc rel32: inverted short jcc over an absolute jump to the original target
            int32_t d; memcpy(&d, ip + 2, 4);
            buf[n++] = 0x70 | ((ip[1] & 0x0F) ^ 1); buf[n++] = 14;
            emit_jmp_abs(buf, &n, (uint64_t)(ip + 6) + (int64_t)d);
        } else if (hs.flags & F_RELATIVE) {
            slog("SKIP %s: relative branch at +%d", T[i].name, stolen); return 0;
        } else {
            memcpy(buf + n, ip, len); n += len;
        }
        stolen += len;
    }
    emit_jmp_abs(buf, &n, (uint64_t)(fn + stolen));
    if (g_stub_used + n > 0x4000) { slog("ERROR stub page full"); return 0; }
    uint8_t *stub = g_stub_page + g_stub_used;
    memcpy(stub, buf, n);
    g_stub_used += (n + 15) & ~15;
    *orig = stub;
    struct patch *to = &g_patch[g_npatch];
    int pn = 0;
    if (stolen > (int)sizeof(to->bytes)) return 0;
    emit_jmp_abs(to->bytes, &pn, (uint64_t)hook);
    while (pn < stolen) to->bytes[pn++] = 0x90;
    to->fn = fn, to->size = stolen;
    memcpy(to->old, fn, (size_t)stolen);
    g_npatch++;
    return 1;
}


// ---------------------------------------------------------------- game objects

static Il2CppClass *find_class_any(const char *full) {
    char ns[128] = "", name[128];
    const char *dot = strrchr(full, '.');
    if (dot) { snprintf(ns, sizeof(ns), "%.*s", (int)(dot - full), full); snprintf(name, sizeof(name), "%s", dot + 1); }
    else snprintf(name, sizeof(name), "%s", full);
    size_t na = 0;
    const Il2CppAssembly **as = p_domain_get_assemblies(p_domain_get(), &na);
    for (size_t i = 0; i < na; i++) {
        const Il2CppImage *img = p_assembly_get_image(as[i]);
        Il2CppClass *k = img ? p_class_from_name(img, ns, name) : NULL;
        if (k) return k;
    }
    return NULL;
}
static void *objects_of(Il2CppClass *k) {
    if (!m_FindObjectsOfTypeAll) {
        Il2CppClass *res = find_class_any("UnityEngine.Resources");
        m_FindObjectsOfTypeAll = res ? p_class_get_method_from_name(res, "FindObjectsOfTypeAll", 1) : NULL;
        if (!m_FindObjectsOfTypeAll) return NULL;
    }
    void *type = p_type_get_object(p_class_get_type(k));
    void *args[1] = { type };
    return invoke("Resources.FindObjectsOfTypeAll", m_FindObjectsOfTypeAll, NULL, args);
}
static Il2CppObject *call0(void *obj, const char *method) {
    const MethodInfo *m = obj ? p_class_get_method_from_name(p_object_get_class(obj), method, 0) : NULL;
    return m ? invoke(method, m, obj, NULL) : NULL;
}
static bool call0_bool(void *obj, const char *method) {
    Il2CppObject *r = call0(obj, method);
    return r && *(uint8_t *)((char *)r + 0x10);
}
static void obj_name(void *obj, char *out, int cap) { str_to_utf8(call0(obj, "get_name"), out, cap); }
// Forces the clean-up the game does at a scene change (see hk_AtscUpdate).
static void song_cleanup(void) {
    Il2CppClass *gc = find_class_any("System.GC"), *res = find_class_any("UnityEngine.Resources");
    const MethodInfo *collect = gc ? p_class_get_method_from_name(gc, "Collect", 0) : NULL;
    const MethodInfo *unload = res ? p_class_get_method_from_name(res, "UnloadUnusedAssets", 0) : NULL;
    if (collect) invoke("GC.Collect", collect, NULL, NULL);
    if (unload) invoke("Resources.UnloadUnusedAssets", unload, NULL, NULL);
}

// The player's origin while a player track moves it (set every frame by tk_frame), and its rest position.
static void *g_player_origin; static unsigned g_player_origin_tick; static float g_player_origin_base[3];

// AudioTimeSyncController.Update runs once per rendered frame while a level is loaded. Every 5 s one line for the log.
static uint64_t g_ft_last, g_ft_window, g_ft_sum, g_ft_worst;
static int g_ft_n, g_ft_12, g_ft_20, g_ft_40;
static float g_song_len;
static bool g_song_cleaned;
static void hk_AtscUpdate(void *self, const MethodInfo *mi) {
    if (g_muted || !self) {
        g_ft_last = 0;
        o_AtscUpdate(self, mi);
        return;
    }
    uint64_t now = sceKernelGetProcessTime();
    if (g_ft_last && now - g_ft_last < 1000000) {
        uint64_t d = now - g_ft_last;
        g_ft_sum += d; g_ft_n++;
        if (d > g_ft_worst) g_ft_worst = d;
        if (d > 12000) g_ft_12++;
        if (d > 20000) g_ft_20++;
        if (d > 40000) g_ft_40++;
    } else {
        g_ft_window = now; g_ft_sum = g_ft_worst = 0; g_ft_n = g_ft_12 = g_ft_20 = g_ft_40 = 0;
        g_pf_win_tsc = pf_tsc(); g_pf_upd_tsc = g_pf_init_tsc = g_pf_init_worst = 0; g_pf_upd_n = g_pf_init_n = g_pf_early = 0;
        slog("song frames: first Update (song time %.1f s)", (double)*(float *)((char *)self + OFF_ATSC_SONG_TIME));
        g_song_len = 0; g_song_cleaned = false;
    }
    // Workaround: the full Mapping Extensions test map crashed the game at the scene change after the song
    // (the asset clean-up met an object with a null class), 5 times of 5. With one forced collection shortly
    // before the end it did not, 2 times of 2. The cause is not known. The hitch (about 80 ms) falls in the
    // last second and a half of the song.
    float song_time = *(float *)((char *)self + OFF_ATSC_SONG_TIME);
    g_song_time = song_time;
    tk_frame();
    if (g_song_len <= 0 && song_time > 1) {
        Il2CppObject *len = call0(self, "get_songLength");
        g_song_len = len ? *(float *)((char *)len + 0x10) : -1;
        slog("song length %.1f s", (double)g_song_len);
    }
    if (!g_song_cleaned && g_song_len > 5 && song_time > g_song_len - 1.5f) {
        g_song_cleaned = true;
        slog("end of song clean-up at %.1f s", (double)song_time);
        song_cleanup();
    }
    g_ft_last = now;
    if (now - g_ft_window >= 5000000 && g_ft_n) {
        slog("song frames: t=%.0f s  %d frames  avg %.2f ms  worst %.1f ms  >12ms %d  >20ms %d  >40ms %d",
             (double)*(float *)((char *)self + OFF_ATSC_SONG_TIME), g_ft_n, (double)g_ft_sum / g_ft_n / 1000.0,
             (double)g_ft_worst / 1000.0, g_ft_12, g_ft_20, g_ft_40);
        uint64_t tsc = pf_tsc();
        if ((g_pf_upd_n || g_pf_init_n) && tsc > g_pf_win_tsc) {
            double us = (double)(now - g_ft_window) / (double)(tsc - g_pf_win_tsc);  // microseconds per tick
            slog("walls: t=%.0f s  %.0f alive per frame  update %.2f ms per frame  %u spawned  init %.3f ms each, worst %.2f ms  "
                 "%u ended early  perf %u  %.0f hidden per frame", (double)*(float *)((char *)self + OFF_ATSC_SONG_TIME), (double)g_pf_upd_n / g_ft_n,
                 g_pf_upd_tsc * us / g_ft_n / 1000.0, g_pf_init_n, g_pf_init_n ? g_pf_init_tsc * us / g_pf_init_n / 1000.0 : 0,
                 g_pf_init_worst * us / 1000.0, g_pf_early, g_perf, (double)g_an_hidden / g_ft_n);
            g_an_hidden = 0;
            slog("wall managers: t=%.0f s  per frame: saber sparkles %.2f ms, head interaction %.2f ms, haptics %.2f ms",
                 (double)*(float *)((char *)self + OFF_ATSC_SONG_TIME), g_pf_mgr[0] * us / g_ft_n / 1000.0, g_pf_mgr[1] * us / g_ft_n / 1000.0,
                 g_pf_mgr[2] * us / g_ft_n / 1000.0);
        }
        g_pf_mgr[0] = g_pf_mgr[1] = g_pf_mgr[2] = 0;
        g_pf_win_tsc = tsc; g_pf_upd_tsc = g_pf_init_tsc = g_pf_init_worst = 0; g_pf_upd_n = g_pf_init_n = g_pf_early = 0;
        g_ft_window = now; g_ft_sum = g_ft_worst = 0; g_ft_n = g_ft_12 = g_ft_20 = g_ft_40 = 0;
    }
    o_AtscUpdate(self, mi);
    // the time the game's objects use in this frame (their updates run after this one): without it every
    // animation of the plugin is one frame behind the game's own movement (MEASURED against the PC)
    g_song_time = *(float *)((char *)self + OFF_ATSC_SONG_TIME);
}

// ---- Mapping Extensions ----
// Port of the PC mod Mapping Extensions (MIT, Copyright (c) 2019 Kyle1413,
// https://github.com/Kylemc1413/MappingExtensions) to Beat Saber PS4 2.04. The game compiles the small
// helpers the PC mod patches into their callers, so the hooks sit one level higher: the converters of
// the map loader (which clamp out-of-range values), the time-row processor (which indexes an array
// with the line index, unchecked) and the functions that compute where an object spawns.
// Not ported: mirrored maps (left-handed mode), arcs and chains, 360-degree rotation events.
#define ME_I(o, off) (*(int32_t *)((char *)(o) + (off)))
#define ME_F(o, off) (*(float *)((char *)(o) + (off)))
static const float kLane = 0.6f, kBaseY = 0.25f, kUpperY = 0.85f, kTopY = 1.45f, kObstYOffset = -0.15f;
static unsigned g_me_notes, g_me_walls;

static bool me_precise(int v) { return v >= 1000 || v <= -1000; }
static bool me_layer_special(int v) { return v > 2 || v < 0; }
// Sideways distance of a line from the centre, in metres.
static float me_x(void *md, int line) {
    float num = -(ME_I(md, MD_LINES) - 1) * 0.5f;
    if (!me_precise(line)) return (num + line) * kLane;
    if (line <= -1000) line += 2000;
    return num + line * kLane / 1000;
}
static float game_y(int layer) { return layer == 0 ? kBaseY : layer == 1 ? kUpperY : kTopY; }
static float me_y(int layer) {
    const float delta = kTopY - kUpperY;
    if (me_precise(layer)) return kUpperY - delta - delta + layer * delta / 1000;
    if (me_layer_special(layer)) return kUpperY - delta + layer * delta;
    return game_y(layer);
}
static float game_high(void *md, int layer) { return ME_F(md, layer == 0 ? MD_BASE_Y : layer == 1 ? MD_UPPER_Y : MD_TOP_Y); }
static float me_high(void *md, int layer) {
    float upper = ME_F(md, MD_UPPER_Y), delta = ME_F(md, MD_TOP_Y) - upper;
    if (me_precise(layer)) return upper - delta - delta + layer * delta / 1000;
    if (me_layer_special(layer)) return upper - delta + layer * delta;
    return game_high(md, layer);
}

typedef float *(*SpawnData_t)(float *ret, void *md, void *data, void *mi);
static SpawnData_t o_MeNoteSpawn, o_MeObstSpawn;

// The game indexes arrays with the line index, the line layer and the wall width, without bounds checks
// (the time-row processor and the wall merger are two known places; a search did not find them all, and
// maps crashed the game with damaged memory). So the objects the game sees always hold values inside the
// grid, and the real Mapping Extensions values live in this table, keyed by the object. Only the two
// functions that compute spawn positions read it.
struct me_entry { void *key; int32_t line, layer, width, height; float beat; bool live; };  // beat: of the object, checked on lookup
enum { ME_SLOTS = 1 << 17 };
static struct me_entry *g_me_tab;  // ME_SLOTS entries, mapped by mods_install().
static unsigned g_me_count, g_me_hits, g_me_full;
static volatile bool g_me_spawned;
static unsigned me_slot(void *key) { return (unsigned)(((uintptr_t)key >> 4) * 2654435761u) & (ME_SLOTS - 1); }
// A new level starts to load after objects of the previous one were spawned: the old entries are stale.
static void me_tab_touch(void) {
    if (!g_me_spawned) return;
    slog("ME table: previous level had %u entries, %u spawn lookups hit, %u not stored", g_me_count, g_me_hits, g_me_full);
    memset(g_me_tab, 0, ME_SLOTS * sizeof(*g_me_tab));
    g_me_count = g_me_hits = g_me_full = 0; g_me_notes = g_me_walls = 0;
    g_me_spawned = false;
}
static void me_tab_put(void *key, int line, int layer, int width, int height) {
    if (g_me_count >= ME_SLOTS / 4 * 3) { g_me_full++; return; }
    unsigned i = me_slot(key);
    while (g_me_tab[i].key && g_me_tab[i].key != key) i = (i + 1) & (ME_SLOTS - 1);
    if (!g_me_tab[i].key) g_me_count++;
    g_me_tab[i] = (struct me_entry){ key, line, layer, width, height, ME_F(key, NX_OBJ_BEAT), true };
}
static const struct me_entry *me_tab_get(void *key) {
    if (!g_me_count || g_muted) return NULL;
    for (unsigned i = me_slot(key); g_me_tab[i].key; i = (i + 1) & (ME_SLOTS - 1))
        if (g_me_tab[i].key == key)  // the game frees copies: the address can belong to another object now
            return g_me_tab[i].live && g_me_tab[i].beat == ME_F(key, NX_OBJ_BEAT) ? &g_me_tab[i] : NULL;
    return NULL;
}
// A copy of an ordinary object must not keep the entry of a dead object that had its address before.
static void me_tab_drop(void *key) {
    if (!g_me_count) return;
    for (unsigned i = me_slot(key); g_me_tab[i].key; i = (i + 1) & (ME_SLOTS - 1))
        if (g_me_tab[i].key == key) { g_me_tab[i].live = false; return; }
}
static int me_clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
// Nearest line of the grid (0..3) for a Mapping Extensions line value.
static int me_grid_line(int line) {
    if (!me_precise(line)) return me_clamp(line, 0, 3);
    if (line <= -1000) line += 2000;
    // me_x: metres from the centre = -1.5 + line * 0.6 / 1000; grid line g sits at (g - 1.5) * 0.6
    float g = (-1.5f + line * kLane / 1000) / kLane + 1.5f;
    return me_clamp((int)(g + 0.5f), 0, 3);
}
static int me_grid_layer(int layer) {
    if (!me_precise(layer)) return me_clamp(layer, 0, 2);
    return me_clamp((int)((layer <= -1000 ? layer + 2000 : layer) / 1000.0f - 1 + 0.5f), 0, 2);
}

// NoteSpawnData: moveStartOffset, moveEndOffset, jumpEndOffset (3 floats each), gravityBase.
static float *hk_MeNoteSpawn(float *ret, void *md, void *note, void *mi) {
    o_MeNoteSpawn(ret, md, note, mi);
    g_me_spawned = true;
    const struct me_entry *e = md && note ? me_tab_get(note) : NULL;
    if (!e) { nx_note_spawn(ret, md, note); return ret; }
    g_me_hits++;
    const float *right = &ME_F(md, MD_RIGHT);
    float x = me_x(md, e->line), x0 = me_x(md, ME_I(note, ND_LINE));
    // Sideways: the real line replaces the grid line. Height before the jump stays as the game computed it.
    for (int k = 0; k < 3; k++) { ret[k * 3] = right[0] * x; ret[k * 3 + 1] += right[1] * (x - x0); ret[k * 3 + 2] = right[2] * x; }
    ret[9] += me_high(md, e->layer) - game_high(md, ME_I(note, ND_LAYER));
    if (g_me_notes++ < 5) slog("ME note: line %d layer %d (grid %d %d) -> x %.3f gravity base %.3f", e->line, e->layer,
                               ME_I(note, ND_LINE), ME_I(note, ND_LAYER), x, ret[9]);
    nx_note_spawn(ret, md, note);
    return ret;
}
static float me_jump_offset_y(void *md) {
    static void *provider; static float value; static uint64_t at;
    void *p = *(void **)((char *)md + MD_JUMP_OFFSET);
    uint64_t now = sceKernelGetProcessTime();
    if (p && p != provider) {  // EXPERIMENT: read once per level, no periodic refresh
        Il2CppObject *r = call0(p, "get_jumpOffsetY");
        if (!r) r = call0(p, "IJumpOffsetYProvider.get_jumpOffsetY");
        value = r ? ME_F(r, 0x10) : 0;
        if (p != provider) slog("ME jump offset y: %.3f (%s)", value, r ? "read" : "NOT READ");
        provider = p; at = now;
    }
    return value;
}

// ObstacleSpawnData: moveOffset (3 floats), obstacleWidth, obstacleHeight.
static float *hk_MeObstSpawn(float *ret, void *md, void *obst, void *mi) {
    o_MeObstSpawn(ret, md, obst, mi);
    g_me_spawned = true;
    const struct me_entry *e = md && obst ? me_tab_get(obst) : NULL;
    if (!e) { nx_obst_spawn(ret, md, obst); return ret; }
    g_me_hits++;
    int line = e->line, layer = e->layer, w = e->width, h = e->height;
    bool hs = me_precise(h);  // plain heights 1..5 are ordinary version 3 walls
    const float *right = &ME_F(md, MD_RIGHT);
    float width = me_precise(w) ? ((w <= -1000 ? w + 2000 : w) - 1000) / 1000.0f * kLane : w * kLane;
    float x = me_x(md, line), y = ret[1];
    if (me_layer_special(layer)) {
        y = me_y(layer) + kObstYOffset + me_jump_offset_y(md);
        if (y < ME_F(md, MD_OBST_MIN_Y)) y = ME_F(md, MD_OBST_MIN_Y);
    }
    float height;
    if (hs) height = (h <= -1000 ? (h + 2000) / 1000.0f : (h - 1000) / 1000.0f) * kLane;
    else { height = h * kLane; float room = ME_F(md, MD_OBST_TOP_Y) - y; if (height > room) height = room; }
    ret[0] = right[0] * x + (width - kLane) * 0.5f; ret[1] = y; ret[2] = right[2] * x; ret[3] = width; ret[4] = height;
    if (g_me_walls++ < 5) slog("ME wall: line %d layer %d width %d height %d -> x %.3f y %.3f w %.3f h %.3f", line, layer, w, h, ret[0], y, width, height);
    nx_obst_spawn(ret, md, obst);
    return ret;
}

static bool is_class(void *obj, const char *name, Il2CppClass **cache) {
    Il2CppClass *k = obj ? p_object_get_class(obj) : NULL;
    if (!k) return false;
    if (*cache) return k == *cache;
    if (strcmp(p_class_get_name(k), name) != 0) return false;
    *cache = k;
    return true;
}
static Il2CppClass *g_k_note, *g_k_obst;
#include "customdata.c"

// After the loader converted a note: keep grid values in the object, the real ones in the table.
static void me_fix_note(void *note, int line, int layer, int dir, bool has_dir) {
    me_tab_touch();
    if (g_muted) return;  // Not only for Mapping Extensions: the game can't take places outside its grid from any chart.
    if (!is_class(note, "NoteData", &g_k_note)) return;
    if (line < 0 || line > 3 || me_layer_special(layer)) {
        me_tab_put(note, line, layer, 0, 0);
        int gl = me_grid_line(line), gy = me_grid_layer(layer);
        ME_I(note, ND_LINE) = gl; ME_I(note, ND_FLIP_LINE) = gl;
        ME_I(note, ND_LAYER) = gy; ME_I(note, ND_BEFORE_JUMP) = gy;
    }
    if (!has_dir) return;
    // The game has a native angle offset per note: direction "down" plus the angle gives any cut angle.
    if (dir >= 1000 && dir <= 1360) { ME_I(note, ND_CUTDIR) = 1; ME_F(note, ND_ANGLE) += 1000 - dir; }
    else if (dir >= 2000 && dir <= 2360) { ME_I(note, ND_CUTDIR) = 8; ME_F(note, ND_ANGLE) += 2000 - dir; }
}
typedef void *(*Convert_t)(void *self, void *save, void *mi);
static Convert_t o_MeV2Note, o_MeV2Obst, o_MeV3Note, o_MeV3Bomb, o_MeV3Obst;
static void *hk_MeV2Note(void *self, void *save, void *mi) {
    void *r = o_MeV2Note(self, save, mi);
    if (r && save) me_fix_note(r, ME_I(save, NX_V2N_LINE), ME_I(save, NX_V2N_LAYER), ME_I(save, NX_V2N_DIR), true);
    nx_converted(r, save);
    return r;
}
static void *hk_MeV3Note(void *self, void *save, void *mi) {
    void *r = o_MeV3Note(self, save, mi);
    if (r && save) me_fix_note(r, ME_I(save, NX_V3N_X), ME_I(save, NX_V3N_Y), ME_I(save, NX_V3N_DIR), true);
    nx_converted(r, save);
    return r;
}
static void *hk_MeV3Bomb(void *self, void *save, void *mi) {
    void *r = o_MeV3Bomb(self, save, mi);
    if (r && save) me_fix_note(r, ME_I(save, NX_V3B_X), ME_I(save, NX_V3B_Y), 0, false);
    nx_converted(r, save);
    return r;
}
// After the loader converted a wall. `layer` and `height` are the game's own values unless the map gave
// Mapping Extensions ones.
static void me_fix_obst(void *r, int line, int layer, int width, int height) {
    if (g_muted) return;
    bool special = line < 0 || line > 3 || me_layer_special(layer) || width < 1 || me_precise(width) || me_precise(height);
    if (!special) return;  // an ordinary wall: the game's own values stay
    int gl = me_grid_line(line);
    me_tab_put(r, line, layer, width, height);
    ME_I(r, OD_LINE) = gl;
    ME_I(r, OD_LAYER) = me_grid_layer(layer);
    ME_I(r, OD_HEIGHT) = me_precise(height) ? 1 : me_clamp(height, 1, 5);
    ME_I(r, OD_WIDTH) = me_precise(width) ? 1 : me_clamp(width, 1, 4 - gl);
}
static void *hk_MeV2Obst(void *self, void *save, void *mi) {
    void *r = o_MeV2Obst(self, save, mi);
    me_tab_touch();
    if (!r || !save || !is_class(r, "ObstacleData", &g_k_obst)) return r;
    int type = ME_I(save, NX_V2O_TYPE), layer = ME_I(r, OD_LAYER), height = ME_I(r, OD_HEIGHT);
    if (!g_muted && type >= 1000 && type <= 4005000) {
        int h, start = 0;
        if (type >= 4001) { type -= 4001; h = type / 1000; start = type % 1000; }
        else h = type - 1000;
        height = (int)(h / 1000.0f * 5 * 1000 + 1000);
        layer = (int)(start / 750.0f * 5 * 1000 + 1334);
    }
    me_fix_obst(r, ME_I(save, NX_V2O_LINE), layer, ME_I(save, NX_V2O_WIDTH), height);
    nx_converted(r, save);
    return r;
}
static void *hk_MeV3Obst(void *self, void *save, void *mi) {
    void *r = o_MeV3Obst(self, save, mi);
    me_tab_touch();
    if (!r || !save || !is_class(r, "ObstacleData", &g_k_obst)) return r;
    me_fix_obst(r, ME_I(save, NX_V3O_X), ME_I(save, NX_V3O_Y), ME_I(save, NX_V3O_W), ME_I(save, NX_V3O_H));
    nx_converted(r, save);
    return r;
}
// The game spawns copies of the loaded objects: a copy inherits the table entry of its source.
typedef void *(*Copy_t)(void *self, void *a, void *b, void *c, void *d, void *e);
static Copy_t o_MeNoteCopy, o_MeNoteCopyWith, o_MeObstCopy;
static void *me_copied(void *src, void *copy) {
    nx_copied(src, copy);
    const struct me_entry *e = src && copy && copy != src ? me_tab_get(src) : NULL;
    if (e) { struct me_entry v = *e; me_tab_put(copy, v.line, v.layer, v.width, v.height); }
    else if (copy && copy != src) me_tab_drop(copy);
    return copy;
}
static void *hk_MeNoteCopy(void *self, void *a, void *b, void *c, void *d, void *e) { return me_copied(self, o_MeNoteCopy(self, a, b, c, d, e)); }
static void *hk_MeObstCopy(void *self, void *a, void *b, void *c, void *d, void *e) { return me_copied(self, o_MeObstCopy(self, a, b, c, d, e)); }

// The game merges walls that follow each other in one line. Mapping Extensions walls stay as they are.
static Convert_t o_MeObstMerge;
static void *hk_MeObstMerge(void *closure, void *item, void *mi) {
    if (item && (me_tab_get(item) || nx_tab_get(item))) return item;
    return o_MeObstMerge(closure, item, mi);
}


// The asset clean-up walks every managed object. It crashed on a reference to memory whose class pointer is 0 (seen by Custom4Saber's author
// after songs with Mapping Extensions). This hook skips such a reference.
static void (*o_Liveness)(void *obj, void *state);
static unsigned g_live_bad;
static void hk_Liveness(void *obj, void *state) {
    if (obj && *(uintptr_t *)obj == 0) {
        if (g_live_bad++ < 5) slog("clean-up: object %p without a class skipped", obj);
        return;
    }
    o_Liveness(obj, state);
}

// ---------------------------------------------------------------- the game's own names

// Class for a dotted path "Namespace.Class.Nested": every split into namespace and class is tried in
// every assembly; the rest of the path names nested classes.
static Il2CppClass *class_by_path(const char *path) {
    char buf[256];
    size_t len = strlen(path), na = 0;
    if (len >= sizeof(buf)) return NULL;
    const Il2CppAssembly **as = p_domain_get_assemblies(p_domain_get(), &na);
    for (int cut = (int)len; cut >= 0; cut--) {  // cut: the namespace is path[0..cut), without its last dot
        if (cut != 0 && path[cut - 1] != '.') continue;
        memcpy(buf, path, len + 1);
        const char *ns = "";
        char *first = buf;
        if (cut > 0) { buf[cut - 1] = 0; ns = buf; first = buf + cut; }
        if (!*first) continue;
        char *rest = strchr(first, '.');
        // "<>c" style names have no dot; a dot here always starts a nested class name.
        if (rest) *rest++ = 0;
        for (size_t i = 0; i < na; i++) {
            const Il2CppImage *img = p_assembly_get_image(as[i]);
            Il2CppClass *k = img ? p_class_from_name(img, ns, first) : NULL;
            char *seg = rest;
            while (k && seg) {
                char *next = strchr(seg, '.');
                if (next) *next = 0;
                void *it = NULL;
                Il2CppClass *n, *found = NULL;
                while ((n = p_class_get_nested_types(k, &it)) != NULL)
                    if (!strcmp(p_class_get_name(n), seg)) { found = n; break; }
                if (next) *next = '.';
                k = found;
                seg = next ? next + 1 : NULL;
            }
            if (k) return k;
        }
    }
    return NULL;
}

// Code address of the ord-th method called `name` in the class, or NULL.
static const MethodInfo *method_by_name(Il2CppClass *k, const char *name, int ord) {
    void *it = NULL;
    const MethodInfo *mi;
    while ((mi = p_class_get_methods(k, &it)) != NULL) {
        if (strcmp(p_method_get_name(mi), name) != 0) continue;
        if (ord-- == 0) return mi;
    }
    return NULL;
}
static void *method_code(Il2CppClass *k, const char *name, int ord) {
    const MethodInfo *mi = method_by_name(k, name, ord);
    return mi ? *(void *const *)mi : NULL;  // MethodInfo starts with the method pointer
}


// The addresses and offsets in this folder are fixed. This asks the running game for each of them by name.
static bool names_match(void) {
    int wrong = 0;
    const char *last = NULL;
    Il2CppClass *k = NULL;
    for (size_t i = 0; i < sizeof(g_fields) / sizeof(g_fields[0]); i++) {
        const struct field *f = &g_fields[i];
        if (!last || strcmp(last, f->cls)) k = class_by_path(f->cls), last = f->cls;
        FieldInfo *fi = k ? p_class_get_field_from_name(k, f->name) : NULL;
        int32_t off = fi ? (int32_t)p_field_get_offset(fi) - (f->flag & FLD_INSIDE ? 0x10 : 0) : -1;
        if (off != *f->var) slog("field %s.%s is at %#x, not at %#x", f->cls, f->name, off, *f->var), wrong++;
    }
    for (int i = 0; i < T_COUNT; i++) {
        const char *sep = T[i].sym ? strstr(T[i].sym, "$$") : NULL;
        if (!sep) continue;
        char path[256];
        snprintf(path, sizeof(path), "%.*s", (int)(sep - T[i].sym), T[i].sym);
        k = class_by_path(path);
        void *code = k ? method_code(k, sep + 2, T[i].ord) : NULL;
        if (code == AT(T[i].rva)) continue;
        slog("method %s is at %p, not at %p", T[i].name, code, AT(T[i].rva));
        if (code || !T[i].explen) wrong++;  // Not found by name is fine where the code itself was compared.
    }
    slog("%d fields and %d methods compared with the game's own names, %d differ", (int)(sizeof(g_fields) / sizeof(g_fields[0])), T_COUNT, wrong);
    return !wrong;
}

// ---------------------------------------------------------------- start

static void *map_memory(size_t size) {
    void *p = NULL;
    return sceKernelMmap(0, (size + 0x3FFF) & ~(size_t)0x3FFF, 3, 0x1000 | 0x2, -1, 0, &p) < 0 ? NULL : p;
}

bool mods_install(uint64_t base, uint64_t size, void *(*symbol)(const char *name), void (*log)(const char *line)) {
    static const struct { int target; void *hook, **original; } HOOKS[] = {
#define HOOK(t, name) { t, (void *)hk_##name, (void **)&o_##name }
        HOOK(T_MODEL_LOAD, ModelLoad),
        HOOK(T_ATSC_UPDATE, AtscUpdate),
        HOOK(T_LIVENESS, Liveness),
        HOOK(T_ME_NOTE_SPAWN, MeNoteSpawn),
        HOOK(T_ME_OBST_SPAWN, MeObstSpawn),
        HOOK(T_ME_V2_NOTE, MeV2Note),
        HOOK(T_ME_V2_OBST, MeV2Obst),
        HOOK(T_ME_V3_NOTE, MeV3Note),
        HOOK(T_ME_V3_BOMB, MeV3Bomb),
        HOOK(T_ME_V3_OBST, MeV3Obst),
        HOOK(T_ME_OBST_MERGE, MeObstMerge),
        HOOK(T_ME_NOTE_COPY, MeNoteCopy),
        HOOK(T_ME_OBST_COPY, MeObstCopy),
        HOOK(T_NX_V3_JSON, NxV3Json),
        HOOK(T_NX_V2_JSON, NxV2Json),
        HOOK(T_NX_V3_SAVE, NxV3Save),
        HOOK(T_NX_V2_SAVE, NxV2Save),
        HOOK(T_CH_NOTE_VIS, ChNoteVis),
        HOOK(T_NX_OBST_INIT, ChObstInit),
        HOOK(T_NX_OBST_LEN, NxObstLen),
        HOOK(T_NX_PLAYER_XF, NxPlayerXf),
        HOOK(T_CH_SPAWN_FX, ChSpawnFx),
        HOOK(T_CH_LIGHT, ChLight),
        HOOK(T_CH_EV_COPY, EvCopy),
        { T_PF_HEAD, (void *)hk_PfMgr1, (void **)&o_PfMgr[1] },
        HOOK(T_PF_OBST_UPDATE, PfObstUpdate),
        HOOK(T_GC_INSTALL, GcInstall),
        HOOK(T_NX_NOTE_CUT, NxNoteCut),
        HOOK(T_NX_NOTE_MISSED, NxNoteMissed),
        HOOK(T_NX_NOTE_STARTJUMP, NxNoteStartJump),
        HOOK(T_NX_NOTE_INIT, NxNoteInit),
        HOOK(T_CH_RING, ChRing),
        HOOK(T_CH_LASER, ChLaser),
        HOOK(T_AN_NOTE_UPDATE, AnNoteUpdate),
        HOOK(T_NX_MV_INIT, MvInit),
        HOOK(T_SL_SPAWN, SlSpawn),
        HOOK(T_SL_BURST, SlBurst),
        HOOK(T_SL_COPY, SlCopy),
        HOOK(T_SL_INIT, SlInit),
        HOOK(T_SL_UPDATE, SlUpdate),
        HOOK(T_BOX_REFRESH, BoxRefresh)
#undef HOOK
    };
    g_base = base, g_text_size = size;
    if (scePthreadMutexInit(&g_logmtx, NULL, "orbeats_mods") >= 0) g_logfd = sceKernelOpen(FOLDER "/mods-log.txt", 0x1 | 0x200 | 0x400, 0666);
    for (size_t i = 0; i < N_API; i++)
        if (!(*g_api[i].fn = symbol(g_api[i].name))) {
            log("[MODS] off: a function of the game's runtime is missing");
            return false;
        }
    for (int i = 0; i < T_COUNT; i++)
        if (!check_target(i)) {
            char line[200];
            snprintf(line, sizeof(line), "[MODS] off: another plugin or another version of the game changed %s", T[i].name);
            log(line);
            return false;
        }
    g_nx_tab = map_memory(NX_SLOTS * sizeof(*g_nx_tab));
    g_me_tab = map_memory(ME_SLOTS * sizeof(*g_me_tab));
    bool ready = g_nx_tab && g_me_tab;
    for (size_t i = 0; ready && i < sizeof(HOOKS) / sizeof(HOOKS[0]); i++) ready = detour(HOOKS[i].target, HOOKS[i].hook, HOOKS[i].original);
    for (int i = 0; ready && i < g_npatch; i++) ready = sceKernelMprotect(g_patch[i].fn, (size_t)g_patch[i].size, VM_PROT_ALL) >= 0;
    if (!ready) {
        log("[MODS] off: no memory, or a function that cannot be hooked");
        return false;
    }
    for (int i = 0; i < g_npatch; i++) memcpy(g_patch[i].fn, g_patch[i].bytes, (size_t)g_patch[i].size);
    g_patched = true;
    char line[100];
    snprintf(line, sizeof(line), "[MODS] %d functions hooked; they rest until a song needs them", g_npatch);
    log(line);
    return true;
}

void mods_remove(void) {
    for (int i = 0; g_patched && i < g_npatch; i++) memcpy(g_patch[i].fn, g_patch[i].old, (size_t)g_patch[i].size);
    g_patched = false;
}

bool mods_verify(void) {
    g_mods_off = !names_match();
    mods_refresh(-1);
    return !g_mods_off;
}
