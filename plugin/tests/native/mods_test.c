// mods_test                      the marker, and that the mods rest for every other song
// mods_test <damaged> <chart>... reads charts like the game does, each one also <damaged> times with random damage
#include <assert.h>
#include <stdio.h>
#include <sys/mman.h>
#include <time.h>
#include "../../mods/mods.c"

static char written[1 << 16];
static size_t writtenSize;
static bool keepLog;
static int64_t sceKernelWrite(int f, const void *p, size_t n) {
    (void)f;
    if (keepLog && writtenSize + n < sizeof written) memcpy(written + writtenSize, p, n), written[writtenSize += n] = 0;
    return (int64_t)n;
}
// Every piece ends at memory that can't be read, so one byte too far is noticed.
static long mapped;
static int sceKernelMmap(void *a, size_t n, int p, int f, int d, int64_t o, void **out) {
    (void)a, (void)p, (void)f, (void)d, (void)o;
    char *at = mmap(NULL, n + 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    assert(at != MAP_FAILED && !mprotect(at + n, 4096, PROT_NONE));
    return *out = at, mapped += (long)n, 0;
}
static int sceKernelMunmap(void *p, size_t n) { mapped -= (long)n; return munmap(p, n); }

struct text { char head[0x10]; int32_t size; uint16_t chars[]; };
static struct text *text(const char *s, size_t n) {  // A System.String.
    struct text *t = malloc(sizeof *t + 2 * (n + 1));
    memset(t, 0, sizeof *t);
    t->size = (int32_t)n;
    for (size_t i = 0; i < n; i++) t->chars[i] = (uint8_t)s[i];
    return t->chars[n] = 0, t;
}
static struct text *made;  // Text that the hooks made for the game.
static Il2CppString *string_new(const char *s) { return free(made), made = text(s, strlen(s)); }

static unsigned reads, objects;
static void *json(void *text, void *l, int d, float b, int g, void *e, int v, void *s, void *i, void *m) {
    (void)text, (void)l, (void)d, (void)b, (void)g, (void)e, (void)v, (void)s, (void)i, (void)m;
    return reads++, objects += (unsigned)(g_nx.n[NX_K_NOTE] + g_nx.n[NX_K_BOMB] + g_nx.n[NX_K_OBST]), NULL;
}
static void *load(void *s, void *l, int v, void *c, const MethodInfo *m) { (void)s, (void)l, (void)v, (void)c, (void)m; return NULL; }
static void choose(const char *id) { struct text *t = text(id, strlen(id)); hk_ModelLoad(NULL, t, 0, NULL, NULL); free(t); }
static void chart(const char *s, size_t n, bool v2) {
    struct text *t = text(s, n);
    (v2 ? hk_NxV2Json : hk_NxV3Json)(t, NULL, 4, 120, 0, NULL, 0, NULL, NULL, NULL);
    free(t);
    g_nx_spawned = g_me_spawned = true;  // As if it had been played, so the next one starts clean.
}

// ---- The game's names: a class is its path, a field or method its number in our own lists ----
static const char *broken = "";  // This one is missing or elsewhere.
static int elsewhere;
static const void *assemblies[2];
static Il2CppDomain *domain(void) { return assemblies; }
static const Il2CppAssembly **domain_assemblies(const Il2CppDomain *d, size_t *n) { (void)d; return *n = 2, assemblies; }
static const Il2CppImage *image(const Il2CppAssembly *a) { return a ? a : assemblies; }
static const char *path_of(int i, size_t *n) {  // Of a field's class, or of a method's.
    int fields = sizeof g_fields / sizeof *g_fields;
    if (i < fields) return *n = strlen(g_fields[i].cls), g_fields[i].cls;
    const char *sym = i < fields + T_COUNT ? T[i - fields].sym : NULL;
    return *n = sym ? (size_t)(strstr(sym, "$$") - sym) : 0, i < fields + T_COUNT ? sym ? sym : "" : NULL;
}
static Il2CppClass *known(const char *path, size_t n) {  // The class itself or one around it.
    size_t m;
    const char *p;
    for (int i = 0; (p = path_of(i, &m)); i++)
        if (n && m >= n && !memcmp(p, path, n) && (m == n || p[n] == '.')) {
            static char names[600][200];
            for (int k = 0;; k++) {
                if (!names[k][0]) memcpy(names[k], p, n);
                if (strlen(names[k]) == n && !memcmp(names[k], p, n)) return names[k];
            }
        }
    return NULL;
}
static bool is_namespace(const char *n) { return !strncmp(n, "BeatmapDataLoaderVersion", 24) || !strncmp(n, "BeatmapSaveDataVersion", 22); }
static Il2CppClass *class_from_name(const Il2CppImage *i, const char *ns, const char *name) {
    char path[300];
    if (i != assemblies || (*ns ? !is_namespace(ns) : is_namespace(name))) return NULL;
    return known(path, (size_t)snprintf(path, sizeof path, "%s%s%s", ns, *ns ? "." : "", name));
}
static const char *class_name(Il2CppClass *k) { const char *dot = strrchr(k, '.'); return dot ? dot + 1 : k; }
static Il2CppClass *nested(Il2CppClass *k, void **it) {
    size_t n = strlen(k), m;
    const char *p;
    for (int i = (int)(intptr_t)*it; (p = path_of(i, &m)); i++)
        if (m > n && !memcmp(p, k, n) && p[n] == '.') {
            size_t end = n + 1;
            while (end < m && p[end] != '.') end++;
            return *it = (void *)(intptr_t)(i + 1), known(p, end);
        }
    return NULL;
}
static FieldInfo *field(Il2CppClass *k, const char *name) {
    for (size_t i = 0; i < sizeof g_fields / sizeof *g_fields; i++)
        if (!strcmp(g_fields[i].cls, k) && !strcmp(g_fields[i].name, name)) return strcmp(name, broken) || elsewhere ? (void *)&g_fields[i] : NULL;
    return NULL;
}
static size_t field_offset(FieldInfo *f) {
    const struct field *i = f;
    return (size_t)(*i->var + (i->flag & FLD_INSIDE ? 0x10 : 0) + (strcmp(i->name, broken) ? 0 : elsewhere));
}
struct method { void *code; const char *name; } methods[4000];
static int nmethods;
static const MethodInfo *class_methods(Il2CppClass *k, void **it) {  // Those of one class follow each other, overloads in their order.
    size_t n = strlen(k);
    for (int i = (int)(intptr_t)*it; i < T_COUNT * 4; i++) {
        int want = i % 4;
        for (int t = i / 4; t < T_COUNT; t++, want = 0) {
            const char *sym = T[t].sym;
            if (!sym || strncmp(sym, k, n) || strncmp(sym + n, "$$", 2) || want > T[t].ord) continue;
            struct method *m = &methods[nmethods++ % 4000];
            *it = (void *)(intptr_t)(want < T[t].ord ? t * 4 + want + 1 : t * 4 + 4);
            m->name = sym + n + 2, m->code = want < T[t].ord ? NULL : AT(T[t].rva);
            if (m->code && !strcmp(m->name, broken)) m->code = (char *)m->code + elsewhere, m->name = elsewhere ? m->name : "renamed";
            return m;
        }
        return NULL;
    }
    return NULL;
}
static const char *method_name(const MethodInfo *m) { return ((const struct method *)m)->name; }
static void test_names(void) {
    g_base = 0x10000000, assemblies[1] = &assemblies[1];
    p_domain_get = domain, p_domain_get_assemblies = domain_assemblies, p_assembly_get_image = image, p_class_from_name = class_from_name;
    p_class_get_name = class_name, p_class_get_nested_types = nested, p_class_get_field_from_name = field, p_field_get_offset = field_offset;
    p_class_get_methods = class_methods, p_method_get_name = method_name;
    writtenSize = 0;
    if (!mods_verify()) printf("%s", written), abort();
    assert(!g_mods_off && strstr(written, " 0 differ"));
    broken = "levelID", assert(!mods_verify() && g_mods_off);
    elsewhere = 8, assert(!mods_verify());
    broken = "GetJumpingNoteSpawnData", assert(!mods_verify());
    elsewhere = 0, assert(mods_verify());  // Not found, but its code was compared.
    broken = "SetAllProperties", assert(!mods_verify());
    broken = "", assert(mods_verify());
}

int main(int argc, char **argv) {
    static const char *const mine = "bsd_additive_0123456789abcdef01234567";
    p_string_new = string_new, o_NxV3Json = o_NxV2Json = json, o_ModelLoad = load;
    g_nx_tab = calloc(NX_SLOTS, sizeof *g_nx_tab), g_me_tab = calloc(ME_SLOTS, sizeof *g_me_tab);
    pthread_mutex_init(&g_logmtx, NULL);
    g_logfd = 3, keepLog = true;
#define CHART(mods) "{\"version\":\"3.3.0\"," mods "\"colorNotes\":[{\"b\":1,\"x\":0,\"y\":0,\"c\":0,\"d\":1,\"customData\":{\"color\":[1,0,0]}}]}"
#define TRY(id, mods, N, M, C) choose(id), chart(CHART(mods), sizeof(CHART(mods)) - 1, false), assert(g_nx_noodle == N && g_me_on == M && g_nx_chroma == C && g_muted == !(N || M || C))
    TRY(mine, "\"orbeatsMods\":\"NMC\",", false, false, false);  // Not verified yet.
    test_names(), writtenSize = 0;
    TRY(mine, "\"orbeatsMods\":\"NMC\",", true, true, true);
    assert(strstr(written, "1 notes"));
    TRY(mine, "\"orbeatsMods\":\"C\",", false, false, true);
    TRY(mine, "\"orbeatsMods\":\"\",", false, false, false);
    TRY(mine, "", false, false, false);
    TRY("BeatSaber", "\"orbeatsMods\":\"NMC\",", false, false, false);  // One of the game's own.
    TRY(mine, "\"bpmEvents\":[],\"rotationEvents\":[],\"bombNotes\":[],\"obstacles\":[],\"orbeatsMods\":\"NMC\",", false, false, false);  // Not at the start.
    TRY(mine, "\"orbeatsMods\":\"M\",", false, true, false);
    choose("BeatSaber"), assert(g_muted);
    choose(mine), assert(!g_muted);  // The chart that was read last is still known.
    mods_refresh(3), assert(g_muted);
    mods_refresh(4), assert(!g_muted);
    choose("");
    for (size_t n = 0; n < 60; n++) chart(CHART("\"orbeatsMods\":\"N\","), n, false), chart(CHART("\"orbeatsMods\":\"N\","), n, true);

    int damaged = argc > 1 ? atoi(argv[1]) : 0;
    unsigned seed = 1;
    for (int i = 2; i < argc; i++) {
        FILE *f = fopen(argv[i], "rb");
        assert(f);
        fseek(f, 0, SEEK_END);
        size_t n = (size_t)ftell(f);
        rewind(f);
        char *s = malloc(n + 1);
        assert(fread(s, 1, n, f) == n);
        s[n] = 0, fclose(f);
        bool v2 = strstr(s, "\"_notes\"") != NULL;
        choose(mine);
        writtenSize = 0, written[0] = 0, g_logged = 0, objects = 0;
        struct timespec from, to;
        clock_gettime(CLOCK_MONOTONIC, &from);
        chart(s, n, v2);
        clock_gettime(CLOCK_MONOTONIC, &to);
        assert(!g_muted);
        bool bad = strstr(written, "not understood");
        printf("%s\t%s\t%u\t%.0f ms\t%s\n", argv[i], v2 ? "v2" : "v3", objects, (double)(to.tv_sec - from.tv_sec) * 1e3 + (double)(to.tv_nsec - from.tv_nsec) / 1e6, bad ? "NOT UNDERSTOOD" : "read");
        for (int k = 0; k < damaged; k++) {
            // A piece of the chart, so that this stays quick: the start with the marker, and any place after it.
            size_t from = 120 + (size_t)rand_r(&seed) % (n > 400 ? n - 200 : 200), size = 4000 + (size_t)rand_r(&seed) % 60000;
            char *copy = malloc(n + 1);
            size_t head = n < 3000 ? n : 3000, tail = from >= n ? 0 : n - from < size ? n - from : size;
            memcpy(copy, s, head);
            if (head + tail > n) tail = n - head;
            memcpy(copy + head, s + from, tail);
            size_t m = head + tail;
            for (int hit = 1 + (int)(rand_r(&seed) % 12); hit--;) {
                size_t at = 60 + (size_t)rand_r(&seed) % (m > 120 ? m - 60 : 60);
                if (at >= m) continue;
                switch (rand_r(&seed) % 4) {
                    case 0: copy[at] = "{}[],:\"\\0-e."[rand_r(&seed) % 12]; break;
                    case 1: copy[at] = (char)rand_r(&seed); break;
                    case 2: for (size_t x = at; x < m && x < at + 12; x++) if (copy[x] >= '0' && copy[x] <= '9') copy[x] = '9'; break;
                    default: if (rand_r(&seed) % 8 == 0) m = at;
                }
            }
            if (m > 100) chart(copy, m, v2);
            free(copy);
        }
        free(s);
    }
    choose(""), assert(g_muted);
    free(made);
    printf("pass: %u charts read, %ld KB kept for the next one\n", reads, mapped >> 10);
    return 0;
}
