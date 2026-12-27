// Taken from Custom4Saber 2.00 (commit 562ca92), GPL-3.0. Changed for OrBeats from 2026-12-27 on: README.md lists what.
//
// ---- Custom data of map objects: shared by Chroma colours and the Noodle Extensions draft ----
// The game drops the custom data of a map (it parses with JsonUtility into classes without such a field).
// This file reads the JSON text the game is about to parse, binds each entry to the save data item the
// game builds from it, and keeps what the hooks need in a table keyed by the game object.
//
// ACTIVE: per-object colours of the PC mod Chroma for notes and walls (`_color` / `color`).
//   Chroma: MIT License, Copyright (c) 2020-2021 Aeroluna, https://github.com/Aeroluna/Heck
// EXPERIMENTAL (g_nx_noodle; off with the flag file /data/BeatSaberCustomSongs/nonoodle): static properties of
//   Noodle Extensions, first run in the game on 2026-12-15.
//   Noodle Extensions and Heck: MIT License, Copyright (c) 2020-2021 Aeroluna
//   https://github.com/Aeroluna/NoodleExtensions   https://github.com/Aeroluna/Heck
// See noodle_draft.c for the full notes of the draft (what was verified in the dump and what is assumed).
// g_nx_noodle and g_nx_chroma: see mods_refresh() in mods.c.
// Per level, as on PC: g_nx_noodle is on only when the difficulty lists "Noodle Extensions" in its requirements,
// g_nx_chroma only when it lists "Chroma" in its requirements or suggestions (see struct diff in main.c). The data
// of a mod that is off is dropped while the file is parsed. The flag file `allmods` applies all data always.


// Layout of the IL2CPP runtime and the .NET library (not of the game). Game fields are in fields.h.
enum { NX_LIST_ITEMS = 0x10, NX_LIST_SIZE = 0x18,  // System.Collections.Generic.List<T>
       NX_ARR_LEN = 0x18, NX_ARR_DATA = 0x20,      // Il2CppArray
       NX_STR_LEN = 0x10, NX_STR_CHARS = 0x14 };   // Il2CppString (UTF-16)

enum { NX_F_POSX = 1 << 0, NX_F_POSY = 1 << 1, NX_F_W = 1 << 2, NX_F_H = 1 << 3, NX_F_LEN = 1 << 4,
       NX_F_FAKE = 1 << 5, NX_F_UNINT = 1 << 6, NX_F_GRAV = 1 << 7, NX_F_LOOK = 1 << 8, NX_F_FLIPX = 1 << 9,
       NX_F_FLIPY = 1 << 10, NX_F_CUT = 1 << 11, NX_F_ROTY = 1 << 12, NX_F_ROT3 = 1 << 13, NX_F_LROT = 1 << 14,
       NX_F_NJS = 1 << 15, NX_F_OFFSET = 1 << 16, NX_F_TRACK = 1 << 17, NX_F_ANIM = 1 << 18, NX_F_COLOR = 1 << 19,
       NX_F_NOSPAWNFX = 1 << 20, NX_F_TAIL = 1 << 21 };  // TAIL: an arc or chain gives its end a position
// Walls the player cannot touch (fake or not interactable). When every wall of the level is one, the game's check
// of the head against the walls has nothing to find and is skipped (0.3-0.7 ms per frame with 500 walls alive).
static unsigned g_pf_nghost;
static bool g_pf_nohead;
// What the hooks of the running level need (the rest is written into the object when it is converted).
#define NX_F_TABLE (NX_F_LEN | NX_F_TAIL | NX_F_POSX | NX_F_POSY | NX_F_W | NX_F_H | NX_F_FAKE | NX_F_UNINT | NX_F_GRAV | NX_F_LOOK | NX_F_FLIPX | NX_F_FLIPY | NX_F_COLOR | NX_F_NOSPAWNFX | NX_F_NJS | NX_F_OFFSET | NX_F_ROT3 | NX_F_LROT | NX_F_ANIM | NX_F_TRACK)

// ---------------------------------------------------------------- JSON
// A scanner, not a tree: a Noodle map can be many megabytes and hold a hundred thousand walls.
// Uses jskip and jnumber of main.c.

static const char *nx_str_end(const char *p) {  // p at the opening quote; returns the byte after the closing one
    for (p++; *p && *p != '"'; p++) if (*p == '\\' && p[1]) p++;
    return *p ? p + 1 : NULL;
}
// Skips one value of any kind.
static const char *nx_skip(const char *p) {
    p = jskip(p);
    if (*p == '"') return nx_str_end(p);
    if (*p == '{' || *p == '[') {
        int depth = 0;
        do {
            char c = *p;
            if (!c) return NULL;
            if (c == '"') { p = nx_str_end(p); if (!p) return NULL; continue; }
            if (c == '{' || c == '[') depth++; else if (c == '}' || c == ']') depth--;
            p++;
        } while (depth > 0);
        return p;
    }
    const char *s = p;
    while (*p && *p != ',' && *p != '}' && *p != ']' && *p != ' ' && *p != '\n' && *p != '\r' && *p != '\t') p++;
    return p == s ? NULL : p;
}
struct nx_it { const char *p; bool fail; };
// Next member of an object. True: key and klen are set and it->p is at the value; the caller moves it->p
// behind the value. False: the object ended (it->p is behind it) or the text is broken (it->fail).
static bool nx_member(struct nx_it *it, const char **key, int *klen) {
    if (!it->p) { it->fail = true; return false; }
    const char *p = jskip(it->p);
    if (*p == ',') p = jskip(p + 1);
    if (*p == '}') { it->p = p + 1; return false; }
    const char *e = *p == '"' ? nx_str_end(p) : NULL;
    if (!e) { it->fail = true; return false; }
    *key = p + 1; *klen = (int)(e - p) - 2;
    p = jskip(e);
    if (*p != ':') { it->fail = true; return false; }
    it->p = jskip(p + 1);
    return true;
}
// Next element of an array, the same rules.
static bool nx_elem(struct nx_it *it) {
    if (!it->p) { it->fail = true; return false; }
    const char *p = jskip(it->p);
    if (*p == ',') p = jskip(p + 1);
    if (*p == ']') { it->p = p + 1; return false; }
    if (!*p) { it->fail = true; return false; }
    it->p = p;
    return true;
}
static bool nx_key(const char *key, int klen, const char *name) { return (int)strlen(name) == klen && !memcmp(key, name, klen); }
static bool nx_is_num(const char *p) { return *p == '-' || (*p >= '0' && *p <= '9'); }
// A number; anything else is skipped and reported as absent.
static const char *nx_num(const char *p, float *out, bool *has) {
    double d;
    const char *e = nx_is_num(p) ? jnumber(p, &d) : NULL;
    *has = e != NULL;
    if (e) { *out = (float)(d > 1e9 ? 1e9 : d >= -1e9 ? d : -1e9); return e; }  // Many are made an int afterwards.
    return nx_skip(p);
}
static const char *nx_bool(const char *p, bool *out, bool *has) {
    *has = true;
    if (!strncmp(p, "true", 4)) { *out = true; return p + 4; }
    if (!strncmp(p, "false", 5)) { *out = false; return p + 5; }
    float f;
    p = nx_num(p, &f, has);
    *out = f != 0;
    return p;
}
// An array of numbers where an element may be null, as in "_position": [null, 2]. Bit i of *mask: element i given.
static const char *nx_floats(const char *p, float *out, int max, unsigned *mask) {
    *mask = 0;
    if (*p != '[') return nx_skip(p);
    struct nx_it it = { p + 1, false };
    for (int i = 0; nx_elem(&it); i++) {
        float f; bool has;
        it.p = nx_num(it.p, &f, &has);
        if (has && i < max) { out[i] = f; *mask |= 1u << i; }
    }
    return it.fail ? NULL : it.p;
}

// ---- Noodle Extensions: path animation of one object (`_animation` in its custom data) ----
// Each property is a list of points [values..., time, "easing"]; time runs from 0 (the object starts its jump) through
// 0.5 (it reaches the player) to 1 (end of its flight). Kept for the running level in two growing arrays.
// NOT DONE: colour, interactable, time.
enum { AN_DEFPOS, AN_POS, AN_LROT, AN_ROT, AN_SCALE, AN_DISSOLVE, AN_DISSOLVE_ARROW, AN_COLOR,
       // values of components (AnimateComponent): fog attenuation, offset, start y, height; tube light alpha, fog intensity
       AN_FOG_ATT, AN_FOG_OFF, AN_FOG_Y, AN_FOG_H, AN_TUBE_ALPHA, AN_TUBE_FOG, AN_PROPS };
enum { AN_NAMED = AN_COLOR + 1 };  // the properties an `_animation` object names directly
struct an_pt { float v[4], t; uint8_t ease, spline; };  // spline: the piece that ends at this point is a Catmull-Rom curve
// hint: the point the last evaluation ended at, per property. Time runs forward, so the next evaluation is nearly
// always in the same or the next segment, and the search over the points (far apart in memory) is not needed.
struct an_obj { uint32_t first[AN_PROPS]; uint32_t count[AN_PROPS]; uint16_t hint[AN_PROPS]; };
// The points live in blocks mapped from the system (the plugin's heap refused one array of several megabytes).
// The points of one property are always inside one block. Blocks are kept for the next level.
enum { AN_BLOCK = 32768, AN_BLOCKS = 256 };  // 32768 points = 640 KiB; 8 million points at most
static struct an_pt *g_an_block[AN_BLOCKS]; static uint32_t g_an_npts;
#ifdef AN_MAP  // the host test harness uses the C library
#define bm_alloc malloc
#define bm_calloc calloc
#define bm_realloc realloc
#define bm_free free
#else
// Memory for everything in this file: mapped from the system's flexible memory (over 200 MiB free in the game), not
// taken from the C library heap, which the game leaves nearly full. A header of 16 bytes keeps the mapped size.
// Mapped memory starts as zeros.
static void *bm_alloc(size_t n) {
    size_t size = (n + 16 + 0x3FFF) & ~(size_t)0x3FFF; void *p = NULL;
    if (sceKernelMmap(0, size, VM_PROT_ALL, 0x1000 | 0x2, -1, 0, &p) < 0 || !p) return NULL;
    *(uint64_t *)p = size;
    return (char *)p + 16;
}
static void bm_free(void *p) { if (p) sceKernelMunmap((char *)p - 16, *(uint64_t *)((char *)p - 16)); }
static void *bm_calloc(size_t n, size_t each) { return bm_alloc(n * each); }
static void *bm_realloc(void *p, size_t n) {
    if (!p) return bm_alloc(n);
    size_t have = *(uint64_t *)((char *)p - 16) - 16;
    if (n <= have) return p;
    void *q = bm_alloc(n);
    if (!q) return NULL;
    memcpy(q, p, have); bm_free(p);
    return q;
}
#endif
#ifndef AN_MAP
// Free memory of the process as the system reports it. The toolchain header declares these two with the wrong
// parameter types, so they are called through the documented signatures.
static void mem_log(const char *when) {
    int (*avail_direct)(int64_t, int64_t, size_t, int64_t *, size_t *) = (void *)sceKernelAvailableDirectMemorySize;
    int (*avail_flex)(size_t *) = (void *)sceKernelAvailableFlexibleMemorySize;
    size_t total = sceKernelGetDirectMemorySize(), dsize = 0, fsize = 0; int64_t dstart = 0;
    int rd = avail_direct(0, (int64_t)total, 0x4000, &dstart, &dsize), rf = avail_flex(&fsize);
    slog("memory %s: direct total %lu MiB, largest free direct block %lu KiB at 0x%lx (result 0x%x), free flexible %lu KiB (result 0x%x), Pro %d",
         when, (unsigned long)(total >> 20), (unsigned long)(dsize >> 10), (unsigned long)dstart, rd, (unsigned long)(fsize >> 10), rf,
         sceKernelIsNeoMode());
}
static void *an_map(size_t n) { void *p = NULL; return sceKernelMmap(0, n, VM_PROT_ALL, 0x1000 | 0x2, -1, 0, &p) < 0 ? NULL : p; }
#define AN_MAP an_map
#endif
static struct an_pt *an_pt_at(uint32_t i) { return &g_an_block[i / AN_BLOCK][i % AN_BLOCK]; }
// Adds one point to the property that starts at *first and has *count points; moves the property to a new block
// when the current one is full.
static bool an_add(const struct an_pt *a, uint32_t *first, uint32_t *count) {
    uint32_t b = g_an_npts / AN_BLOCK;
    if (b >= AN_BLOCKS || *count >= AN_BLOCK - 1) return false;
    if (!g_an_block[b] && !(g_an_block[b] = AN_MAP(AN_BLOCK * sizeof(struct an_pt)))) return false;
    if (*count && g_an_npts % AN_BLOCK == 0) {  // the property would cross into this block: move what it has
        memcpy(g_an_block[b], an_pt_at(*first), (size_t)*count * sizeof(*a));
        *first = g_an_npts; g_an_npts += *count;
    }
    *an_pt_at(g_an_npts++) = *a; (*count)++;
    return true;
}
static struct an_obj *g_an_objs; static uint32_t g_an_nobjs, g_an_capobjs;
static unsigned g_an_named, g_an_splines, g_an_full;
static const char *g_nx_why = "";  // why the last parse failed, when the reason is not the text itself
static const char *g_nx_where;      // the last object or event the parser started
// The mapped text of the map being parsed, and how much of its start went back to the system.
static struct { char *base; size_t size, released; bool keep; } g_txt;
// Gives back the text before `upto`. Nothing may read the text before that point afterwards.
static void nx_text_release(const char *upto) {
    if (!g_txt.base || g_txt.keep || upto < g_txt.base || upto >= g_txt.base + g_txt.size) return;
    size_t off = (size_t)(upto - g_txt.base) & ~(size_t)0x3FFF;
    if (off < g_txt.released + 0x40000) return;
    sceKernelMunmap(g_txt.base + g_txt.released, off - g_txt.released);
    g_txt.released = off;
}
static const char *const an_ease_names[] = { "easeLinear", "easeStep", "easeInQuad", "easeOutQuad", "easeInOutQuad", "easeInCubic",
    "easeOutCubic", "easeInOutCubic", "easeInQuart", "easeOutQuart", "easeInOutQuart", "easeInQuint", "easeOutQuint", "easeInOutQuint",
    "easeInSine", "easeOutSine", "easeInOutSine", "easeInExpo", "easeOutExpo", "easeInOutExpo", "easeInCirc", "easeOutCirc",
    "easeInOutCirc", "easeInBack", "easeOutBack", "easeInOutBack", "easeInElastic", "easeOutElastic", "easeInOutElastic",
    "easeInBounce", "easeOutBounce", "easeInOutBounce" };
static float an_bounce(float t) {
    if (t < 1 / 2.75f) return 7.5625f * t * t;
    if (t < 2 / 2.75f) { t -= 1.5f / 2.75f; return 7.5625f * t * t + 0.75f; }
    if (t < 2.5f / 2.75f) { t -= 2.25f / 2.75f; return 7.5625f * t * t + 0.9375f; }
    t -= 2.625f / 2.75f; return 7.5625f * t * t + 0.984375f;
}
static float an_ease(int id, float t) {
    const float PI = 3.14159265f, c1 = 1.70158f, c2 = c1 * 1.525f, c3 = c1 + 1;
    float u = 1 - t;
    switch (id) {
    case 1: return t >= 1 ? 1 : 0;
    case 2: return t * t;
    case 3: return 1 - u * u;
    case 4: return t < 0.5f ? 2 * t * t : 1 - 2 * u * u;
    case 5: return t * t * t;
    case 6: return 1 - u * u * u;
    case 7: return t < 0.5f ? 4 * t * t * t : 1 - 4 * u * u * u;
    case 8: return t * t * t * t;
    case 9: return 1 - u * u * u * u;
    case 10: return t < 0.5f ? 8 * t * t * t * t : 1 - 8 * u * u * u * u;
    case 11: return t * t * t * t * t;
    case 12: return 1 - u * u * u * u * u;
    case 13: return t < 0.5f ? 16 * t * t * t * t * t : 1 - 16 * u * u * u * u * u;
    case 14: return 1 - cosf(t * PI / 2);
    case 15: return sinf(t * PI / 2);
    case 16: return -(cosf(PI * t) - 1) / 2;
    case 17: return t <= 0 ? 0 : powf(2, 10 * t - 10);
    case 18: return t >= 1 ? 1 : 1 - powf(2, -10 * t);
    case 19: return t <= 0 ? 0 : t >= 1 ? 1 : t < 0.5f ? powf(2, 20 * t - 10) / 2 : (2 - powf(2, -20 * t + 10)) / 2;
    case 20: return 1 - sqrtf(1 - t * t);
    case 21: return sqrtf(1 - u * u);
    case 22: return t < 0.5f ? (1 - sqrtf(1 - 4 * t * t)) / 2 : (sqrtf(1 - 4 * u * u) + 1) / 2;
    case 23: return c3 * t * t * t - c1 * t * t;
    case 24: return 1 - c3 * u * u * u + c1 * u * u;
    case 25: return t < 0.5f ? (4 * t * t * ((c2 + 1) * 2 * t - c2)) / 2 : (4 * u * u * ((c2 + 1) * (2 * t - 2) + c2) + 2) / 2;
    case 26: return t <= 0 ? 0 : t >= 1 ? 1 : -powf(2, 10 * t - 10) * sinf((t * 10 - 10.75f) * (2 * PI / 3));
    case 27: return t <= 0 ? 0 : t >= 1 ? 1 : powf(2, -10 * t) * sinf((t * 10 - 0.75f) * (2 * PI / 3)) + 1;
    case 28: return t <= 0 ? 0 : t >= 1 ? 1 : t < 0.5f ? -(powf(2, 20 * t - 10) * sinf((20 * t - 11.125f) * (2 * PI / 4.5f))) / 2
                                                      : (powf(2, -20 * t + 10) * sinf((20 * t - 11.125f) * (2 * PI / 4.5f))) / 2 + 1;
    case 29: return 1 - an_bounce(u);
    case 30: return an_bounce(t);
    case 31: return t < 0.5f ? (1 - an_bounce(1 - 2 * t)) / 2 : (1 + an_bounce(2 * t - 1)) / 2;
    default: return t;
    }
}
// Named point definitions of the map. A property that names one keeps the name's number; it is looked up when the
// property is used, so the definitions may stand anywhere in the file.
enum { PD_MAX = 512, PD_NAME = 48, PD_REF = 0x80000000u };
static struct { char name[PD_NAME]; uint32_t first, count; } g_pd[PD_MAX];
static unsigned g_pd_n, g_pd_defined;
static uint32_t pd_id(const char *name, int len) {  // 1-based; 0: no room
    if (len <= 0 || len >= PD_NAME) return 0;
    for (unsigned i = 0; i < g_pd_n; i++) if (!g_pd[i].name[len] && !memcmp(g_pd[i].name, name, len)) return i + 1;
    if (g_pd_n == PD_MAX) return 0;
    memset(&g_pd[g_pd_n], 0, sizeof(g_pd[0])); memcpy(g_pd[g_pd_n].name, name, len);
    return ++g_pd_n;
}
// One property: [[v.., t, "easing"], ...], or one point [v..], or the name of a point definition.
// dims: how many values a point has; 0: find out from the point (a definition does not say what it is for).
static const char *an_parse_prop(const char *p, int dims, uint32_t *first, uint32_t *count) {
    *first = g_an_npts; *count = 0;
    if (*p == '"') {
        const char *end = nx_str_end(p);
        if (!end) return NULL;
        uint32_t id = pd_id(p + 1, (int)(end - p) - 2);
        g_an_named++;
        if (id) { *first = PD_REF | id; *count = 1; }
        return end;
    }
    if (*p != '[') return nx_skip(p);
    const char *q = jskip(p + 1);
    bool flat = *q != '[';
    struct nx_it it = { p + 1, false };
    for (;;) {
        const char *pt;
        if (flat) pt = p; else { if (!nx_elem(&it)) break; pt = it.p; }
        struct an_pt a; memset(&a, 0, sizeof(a));
        if (*pt == '[') {
            struct nx_it e = { pt + 1, false };
            int n = 0; float nums[6] = { 0, 0, 0, 0, 0, 0 };
            while (nx_elem(&e)) {
                if (*e.p == '"') {
                    const char *end = nx_str_end(e.p);
                    if (!end) return NULL;
                    int len = (int)(end - e.p) - 2;
                    if (len > 6 && !memcmp(e.p + 1, "spline", 6)) { g_an_splines++; a.spline = 1; }
                    else for (unsigned i = 0; i < sizeof(an_ease_names) / sizeof(*an_ease_names); i++)
                        if (nx_key(e.p + 1, len, an_ease_names[i])) a.ease = (uint8_t)i;
                    e.p = end;
                } else {
                    float f; bool has;
                    e.p = nx_num(e.p, &f, &has);
                    if (has && n < 6) nums[n++] = f;
                }
            }
            if (e.fail) return NULL;
            int d = dims ? dims : n <= 2 ? 1 : n >= 5 ? 4 : 3;
            for (int i = 0; i < d && i < 4; i++) a.v[i] = nums[i];
            a.t = n > d ? nums[d] : 0;
            if (!an_add(&a, first, count)) { g_an_full++; }
            if (flat) return e.p;
            it.p = e.p;
        } else { if (flat) return nx_skip(pt); it.p = nx_skip(pt); }
    }
    return it.fail ? NULL : it.p;
}
// The `_animation` object. Returns the index of the stored object + 1 in *out (0: nothing usable).
static const char *an_parse(const char *p, bool v2, uint32_t *out) {
    static const char *const k2[AN_NAMED] = { "_definitePosition", "_position", "_localRotation", "_rotation", "_scale", "_dissolve", "_dissolveArrow", "_color" };
    static const char *const k3[AN_NAMED] = { "definitePosition", "offsetPosition", "localRotation", "offsetWorldRotation", "scale", "dissolve", "dissolveArrow", "color" };
    *out = 0;
    if (*p != '{') return nx_skip(p);
    struct an_obj o; memset(&o, 0, sizeof(o));
    bool any = false;
    struct nx_it it = { p + 1, false };
    const char *k; int kl;
    while (nx_member(&it, &k, &kl)) {
        int prop = -1;
        for (int i = 0; i < AN_NAMED; i++) if (nx_key(k, kl, v2 ? k2[i] : k3[i])) prop = i;
        // AnimateComponent: { "BloomFogEnvironment": { "attenuation": points, ... }, "TubeBloomPrePassLight": { ... } }
        bool fog = !v2 && nx_key(k, kl, "BloomFogEnvironment"), tube = !v2 && nx_key(k, kl, "TubeBloomPrePassLight");
        if (!g_nx_chroma && (fog || tube || prop == AN_COLOR)) { it.p = nx_skip(it.p); if (!it.p) return NULL; continue; }
        if ((fog || tube) && *it.p == '{') {
            struct nx_it c = { it.p + 1, false }; const char *ck; int ckl;
            while (nx_member(&c, &ck, &ckl)) {
                int cp = fog ? (nx_key(ck, ckl, "attenuation") ? AN_FOG_ATT : nx_key(ck, ckl, "offset") ? AN_FOG_OFF : nx_key(ck, ckl, "startY") ? AN_FOG_Y :
                                nx_key(ck, ckl, "height") ? AN_FOG_H : -1)
                             : (nx_key(ck, ckl, "colorAlphaMultiplier") ? AN_TUBE_ALPHA : nx_key(ck, ckl, "bloomFogIntensityMultiplier") ? AN_TUBE_FOG : -1);
                if (cp < 0) { c.p = nx_skip(c.p); if (!c.p) return NULL; continue; }
                c.p = an_parse_prop(c.p, 1, &o.first[cp], &o.count[cp]);
                if (!c.p) return NULL;
                if (o.count[cp]) any = true;
            }
            if (c.fail) return NULL;
            it.p = c.p; continue;
        }
        // version 3 names for objects of the environment on a track
        if (!v2 && prop < 0) prop = nx_key(k, kl, "position") || nx_key(k, kl, "localPosition") ? AN_POS : nx_key(k, kl, "rotation") ? AN_ROT : -1;
        if (prop < 0) { it.p = nx_skip(it.p); continue; }
        it.p = an_parse_prop(it.p, prop == AN_COLOR ? 4 : prop >= AN_DISSOLVE ? 1 : 3, &o.first[prop], &o.count[prop]);
        if (!it.p) return NULL;
        if (o.count[prop]) any = true;
    }
    if (it.fail) return NULL;
    if (any) {
        if (g_an_nobjs == g_an_capobjs) {
            g_an_capobjs = g_an_capobjs ? g_an_capobjs * 2 : 1024;
            g_an_objs = bm_realloc(g_an_objs, (size_t)g_an_capobjs * sizeof(o));
            if (!g_an_objs) { g_an_capobjs = g_an_nobjs = 0; g_nx_why = "no memory for animation objects"; return NULL; }
        }
        g_an_objs[g_an_nobjs++] = o; *out = g_an_nobjs;
    }
    return it.p;
}
// The largest scale an animation object gives on each axis (1 without a scale animation).
static bool an_max_scale(uint32_t anim, float *m) {
    m[0] = m[1] = m[2] = 1;
    if (!anim) return true;
    if (anim > g_an_nobjs) return false;
    const struct an_obj *o = &g_an_objs[anim - 1];
    uint32_t n = o->count[AN_SCALE], first = o->first[AN_SCALE];
    if (!n) return true;
    if (first & PD_REF) {
        uint32_t id = first & ~PD_REF;
        if (!id || id > g_pd_n) return false;
        first = g_pd[id - 1].first; n = g_pd[id - 1].count;
    }
    if (!n || first + n > g_an_npts) return false;
    m[0] = m[1] = m[2] = 0;
    for (uint32_t i = 0; i < n; i++) { const struct an_pt *p = an_pt_at(first + i); for (int k = 0; k < 3; k++) if (fabsf(p->v[k]) > m[k]) m[k] = fabsf(p->v[k]); }
    return true;
}
// The value of one property at time t (0..1). Rotations are interpolated by the caller (quat: out is a quaternion).
static void nx_quat_euler(const float *deg, float *q);
static bool an_eval(uint32_t anim, int prop, float t, bool quat, float *out) {
    if (!anim || anim > g_an_nobjs) return false;
    const struct an_obj *o = &g_an_objs[anim - 1];
    uint32_t n = o->count[prop], first = o->first[prop];
    if (n && (first & PD_REF)) {
        uint32_t id = first & ~PD_REF;
        if (!id || id > g_pd_n) return false;
        first = g_pd[id - 1].first; n = g_pd[id - 1].count;
    }
    if (!n || first + n > g_an_npts) return false;
    const struct an_pt *p = an_pt_at(first);
    uint32_t i = 0;
    int nd = prop == AN_COLOR ? 4 : 3;  // a colour has four parts; the caller gives room for four
    if (t <= p[0].t || n == 1) i = 0;
    else if (t >= p[n - 1].t) i = n - 1;
    else {
        uint32_t lo = 0, hi = n - 1;  // p[lo].t <= t < p[hi].t
        uint32_t g = o->hint[prop];
        if (g + 1 < n && p[g].t <= t && t < p[g + 1].t) { lo = g; hi = g + 1; }
        else if (g + 2 < n && p[g + 1].t <= t && t < p[g + 2].t) { lo = g + 1; hi = g + 2; }
        else while (hi - lo > 1) { uint32_t mid = (lo + hi) / 2; if (p[mid].t <= t) lo = mid; else hi = mid; }
        if (lo != g && lo < 65535) ((struct an_obj *)o)->hint[prop] = (uint16_t)lo;
        float span = p[hi].t - p[lo].t, f = span > 0 ? (t - p[lo].t) / span : 1;
        f = an_ease(p[hi].ease, f);
        if (quat) {
            float a[4], b[4]; nx_quat_euler(p[lo].v, a); nx_quat_euler(p[hi].v, b);
            float dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
            if (dot < 0) { dot = -dot; for (int k = 0; k < 4; k++) b[k] = -b[k]; }
            float wa = 1 - f, wb = f;
            if (dot < 0.9995f) { float th = acosf(dot), s = sinf(th); wa = sinf((1 - f) * th) / s; wb = sinf(f * th) / s; }
            float len = 0;
            for (int k = 0; k < 4; k++) { out[k] = a[k] * wa + b[k] * wb; len += out[k] * out[k]; }
            len = len > 0 ? 1 / sqrtf(len) : 1;
            for (int k = 0; k < 4; k++) out[k] *= len;
        } else if (p[hi].spline) {  // as in the mod: neighbours as control points, the ends repeated
            const float *p0 = p[lo ? lo - 1 : lo].v, *p1 = p[lo].v, *p2 = p[hi].v, *p3 = p[hi + 1 < n ? hi + 1 : hi].v;
            float f2 = f * f, f3 = f2 * f;
            for (int k = 0; k < nd; k++)
                out[k] = 0.5f * (2 * p1[k] + (p2[k] - p0[k]) * f + (2 * p0[k] - 5 * p1[k] + 4 * p2[k] - p3[k]) * f2 +
                                 (3 * p1[k] - p0[k] - 3 * p2[k] + p3[k]) * f3);
        } else for (int k = 0; k < nd; k++) out[k] = p[lo].v[k] + (p[hi].v[k] - p[lo].v[k]) * f;
        return true;
    }
    if (quat) nx_quat_euler(p[i].v, out); else memcpy(out, p[i].v, (size_t)nd * 4);
    return true;
}

// ---- Chroma: environment enhancement (`_environment` of the map) ----
// Each entry finds game objects of the scene by their path ("Scene.[0]Environment.[5]Name", the mod's format) and
// switches them off, moves, turns or scales them. Applied once when the level starts.
// ASSUMED: the path format above (sibling index in brackets before each name, scene name first); version 2
//   positions are in lane units (0.6 m), version 3 in metres.
// NOT DONE: `geometry`, `components`, `_lightID`. The small regex
//   engine knows: literals, . \d \w \s \b-less escapes, [classes], ( | ) groups, * + ? {n,m} with lazy forms, ^ $.
enum { EN_REGEX, EN_EXACT, EN_CONTAINS, EN_STARTS, EN_ENDS };
enum { EN_ACTIVE = 1, EN_SCALE = 2, EN_POS = 4, EN_LPOS = 8, EN_ROT = 16, EN_LROT = 32, EN_OTHER = 64 };
struct en_entry { char id[200]; uint8_t method, active, flags; float scale[3], pos[3], lpos[3], rot[3], lrot[3]; uint16_t dup, track;
                  uint8_t geo, gshader; uint16_t gmat; float gcol[4];  // geo: 1 + Unity primitive type; gmat: 1 + named material
                  uint8_t gtri, gkw;  // geometry: the quad gets a triangle mesh; 1 + keyword set of an inline material
                  uint8_t cm; float cfog[4], ctube[2]; int16_t clid, cltype; };  // cm: the parts of `components` that are given (CM_*)
enum { CM_FOG_ATT = 1, CM_FOG_OFF = 2, CM_FOG_Y = 4, CM_FOG_H = 8, CM_TUBE_ALPHA = 16, CM_TUBE_FOG = 32, CM_LID = 64, CM_LTYPE = 128 };
// A light that a component entry gave its own id: light id events of its group find it here before the table.
enum { LID_OVER = 256 };
struct lid_over { int group, id; void *light; };
static struct lid_over g_lid_over[LID_OVER];
static unsigned g_nlid_over;
static struct { struct en_entry *e; unsigned n, cap, other, geo; bool v2; } g_en;
static bool fx_mine(void) { return !g_muted; }

struct re_cont { const char *p, *pe; const struct re_cont *next; const char *ip, *ipe, *s0; int n, min, max; bool lazy; };
static const char *g_re_start;
static bool re_m(const char *p, const char *pe, const char *s, const struct re_cont *k);
static bool re_rep(const char *ip, const char *ipe, const char *rp, const char *rpe, const char *s, const struct re_cont *k,
                   int n, int min, int max, bool lazy, const char *s0) {
    struct re_cont loop = { rp, rpe, k, ip, ipe, s, n, min, max, lazy };
    bool can_more = n < max && !(n > 0 && s == s0);  // an empty round would loop for ever
    if (lazy) {
        if (n >= min && re_m(rp, rpe, s, k)) return true;
        return can_more && re_m(ip, ipe, s, &loop);
    }
    if (can_more && re_m(ip, ipe, s, &loop)) return true;
    return n >= min && re_m(rp, rpe, s, k);
}
static bool re_class(const char *p, const char *pe, unsigned char ch) {  // p..pe: inside of [...]
    bool neg = p < pe && *p == '^', hit = false;
    if (neg) p++;
    while (p < pe) {
        unsigned char a = (unsigned char)*p++;
        if (a == '\\' && p < pe) {
            char e = *p++;
            if (e == 'd') { if (ch >= '0' && ch <= '9') hit = true; continue; }
            if (e == 'w') { if ((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_') hit = true; continue; }
            if (e == 's') { if (ch == ' ' || ch == '\t') hit = true; continue; }
            a = (unsigned char)e;
        }
        if (p + 1 < pe && *p == '-') { unsigned char b = (unsigned char)p[1]; p += 2; if (ch >= a && ch <= b) hit = true; }
        else if (ch == a) hit = true;
    }
    return hit != neg;
}
static bool re_one(const char *a, const char *ae, unsigned char ch) {  // one single-character atom a..ae against ch
    if (!ch) return false;
    if (*a == '[') return re_class(a + 1, ae - 1, ch);
    if (*a == '.') return true;
    if (*a == '\\') {
        char e = a[1];
        if (e == 'd') return ch >= '0' && ch <= '9';
        if (e == 'D') return !(ch >= '0' && ch <= '9');
        if (e == 'w') return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_';
        if (e == 'W') return !((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_');
        if (e == 's') return ch == ' ' || ch == '\t';
        if (e == 'S') return !(ch == ' ' || ch == '\t');
        return ch == (unsigned char)e;
    }
    return ch == (unsigned char)*a;
}
static bool re_m(const char *p, const char *pe, const char *s, const struct re_cont *k) {
    if (p == pe) {
        if (!k) return true;
        if (k->ip) return re_rep(k->ip, k->ipe, k->p, k->pe, s, k->next, k->n + 1, k->min, k->max, k->lazy, k->s0);
        return re_m(k->p, k->pe, s, k->next);
    }
    int depth = 0;  // alternation at the top level of this piece
    for (const char *q = p; q < pe; q++) {
        if (*q == '\\') { q++; continue; }
        if (*q == '[') { for (q++; q < pe && *q != ']'; q++) if (*q == '\\') q++; continue; }
        if (*q == '(') depth++; else if (*q == ')') depth--;
        else if (*q == '|' && depth == 0) return re_m(p, q, s, k) || re_m(q + 1, pe, s, k);
    }
    if (*p == '^') return s == g_re_start && re_m(p + 1, pe, s, k);
    if (*p == '$') return !*s && re_m(p + 1, pe, s, k);
    const char *a = p, *ae;  // the atom
    bool group = false;
    if (*p == '(') {
        int d = 0; const char *q = p;
        for (; q < pe; q++) {
            if (*q == '\\') { q++; continue; }
            if (*q == '[') { for (q++; q < pe && *q != ']'; q++) if (*q == '\\') q++; continue; }
            if (*q == '(') d++; else if (*q == ')' && --d == 0) break;
        }
        if (q >= pe) return false;
        ae = q + 1; group = true;
    } else if (*p == '[') {
        const char *q = p + 1;
        if (q < pe && *q == '^') q++;
        if (q < pe && *q == ']') q++;
        for (; q < pe && *q != ']'; q++) if (*q == '\\') q++;
        if (q >= pe) return false;
        ae = q + 1;
    } else if (*p == '\\') { if (p + 1 >= pe) return false; ae = p + 2; }
    else ae = p + 1;
    int min = 1, max = 1; const char *r = ae;  // the quantifier
    if (r < pe && *r == '*') { min = 0; max = 1 << 20; r++; }
    else if (r < pe && *r == '+') { min = 1; max = 1 << 20; r++; }
    else if (r < pe && *r == '?') { min = 0; max = 1; r++; }
    else if (r < pe && *r == '{' && r + 1 < pe && r[1] >= '0' && r[1] <= '9') {
        const char *q = r + 1; int lo = 0, hi;
        while (q < pe && *q >= '0' && *q <= '9') lo = lo * 10 + (*q++ - '0');
        hi = lo;
        if (q < pe && *q == ',') { q++; if (q < pe && *q >= '0' && *q <= '9') { hi = 0; while (q < pe && *q >= '0' && *q <= '9') hi = hi * 10 + (*q++ - '0'); } else hi = 1 << 20; }
        if (q < pe && *q == '}') { min = lo; max = hi; r = q + 1; }
    }
    bool lazy = false;
    if (r > ae && r < pe && *r == '?') { lazy = true; r++; }
    if (group) {
        const char *ip = a + 1, *ipe = ae - 1;
        if (ipe - ip >= 2 && ip[0] == '?' && ip[1] == ':') ip += 2;
        return re_rep(ip, ipe, r, pe, s, k, 0, min, max, lazy, NULL);
    }
    if (lazy) {
        const char *t = s; int n = 0;
        for (;;) {
            if (n >= min && re_m(r, pe, t, k)) return true;
            if (n >= max || !re_one(a, ae, (unsigned char)*t)) return false;
            t++; n++;
        }
    }
    const char *t = s; int n = 0;
    while (n < max && re_one(a, ae, (unsigned char)*t)) { t++; n++; }
    for (; n >= min; n--, t--) if (re_m(r, pe, t, k)) return true;
    return false;
}
static bool re_search(const char *re, const char *text) {
    const char *pe = re + strlen(re);
    g_re_start = text;
    for (const char *s = text;; s++) {
        if (re_m(re, pe, s, NULL)) return true;
        if (!*s) return false;
    }
}
// A piece of text that every match of the expression must contain (the longest one found), or "" when none is
// sure. A path without it is skipped before the expression runs: most of the cost of matching was there.
static void re_literal(const char *re, char *out, size_t cap) {
    char run[96]; size_t n = 0, best = 0; int depth = 0;
    out[0] = 0;
    if (strchr(re, '|')) return;
    for (const char *p = re;; p++) {
        char c = *p; bool lit = false; char ch = 0;
        if (c == '\\' && p[1]) {
            p++;
            if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9'))) { lit = true; ch = *p; }  // \( \] \. are that character
        } else if (c && !strchr("^$.[](){}*+?", c)) { lit = true; ch = c; }
        if (lit && depth == 0 && n < sizeof(run) - 1) { run[n++] = ch; continue; }
        if ((c == '?' || c == '*' || c == '{') && n) n--;  // the character before may be absent
        if (n > best && n < cap) { memcpy(out, run, n); out[n] = 0; best = n; }
        n = 0;
        if (!c) break;
        if (c == '(') depth++;
        else if (c == ')' && depth) depth--;
        else if (c == '[') { while (p[1] && p[1] != ']') { if (p[1] == '\\' && p[2]) p++; p++; } }
    }
}
static bool en_match(const struct en_entry *e, const char *path) {
    size_t li = strlen(e->id), lp = strlen(path);
    switch (e->method) {
    case EN_EXACT: return !strcmp(path, e->id);
    case EN_CONTAINS: return strstr(path, e->id) != NULL;
    case EN_STARTS: return lp >= li && !memcmp(path, e->id, li);
    case EN_ENDS: return lp >= li && !memcmp(path + lp - li, e->id, li);
    default: return re_search(e->id, path);
    }
}
static uint16_t tk_id(const char *name, int len);
// Chroma geometry: an entry of the environment list can make a new shape instead of naming an object.
//   "geometry": { "type": "Cube", "material": "name" | { "color": [r,g,b,a], "shader": "Standard" } }
// and the map's "materials": { "name": { "color": ..., "shader": ... } }.
// The Triangle type is a quad whose mesh is replaced by one triangle, as in the mod.
// A shape with a light shader is a light of the game (see en_shape_light). `shaderKeywords` are set as given.
// NOT DONE: shaders other than Standard, OpaqueLight, TransparentLight and Glowing (Standard is used), a material's track,
//   collision.
enum { MAT_MAX = 128, MAT_NAME = 40, KW_SETS = 96, KW_MAX = 12, KW_LEN = 40 };
// `shaderKeywords` of a material: when given, they replace the keywords the plugin would switch on (as in the mod).
static struct { char kw[KW_MAX][KW_LEN]; uint8_t n; } g_kw[KW_SETS];
static unsigned g_nkw;
static struct { char name[MAT_NAME]; float col[4]; uint8_t shader, kw; void *obj; } g_mat[MAT_MAX];  // kw: 1 + keyword set
static uint32_t g_mat_handle[MAT_MAX];  // keeps the material object from the garbage collector while the plugin holds it
static unsigned g_nmat;
static uint8_t mat_shader(const char *s, int len) {
    return nx_key(s, len, "OpaqueLight") ? 1 : nx_key(s, len, "TransparentLight") ? 2 : nx_key(s, len, "Glowing") ? 3 : 0;
}
// One material object: p at '{'.
static const char *mat_parse_one(const char *p, float *col, uint8_t *shader, uint8_t *kw) {
    struct nx_it d = { p + 1, false }; const char *k; int kl; unsigned m;
    col[0] = col[1] = col[2] = col[3] = 0; *shader = 0; *kw = 0;  // as in the mod: no `color` leaves the material black and clear
    while (nx_member(&d, &k, &kl)) {
        if (kl > 1 && k[0] == '_') { k++; kl--; }
        if (nx_key(k, kl, "color")) { float v[4] = { 1, 1, 1, 1 }; d.p = nx_floats(d.p, v, 4, &m); if ((m & 7) == 7) { memcpy(col, v, 12); col[3] = (m & 8) ? v[3] : 1; } }
        else if (nx_key(k, kl, "shader") && *d.p == '"') {
            const char *end = nx_str_end(d.p);
            if (!end) return NULL;
            *shader = mat_shader(d.p + 1, (int)(end - d.p) - 2); d.p = end;
        } else if (nx_key(k, kl, "shaderKeywords") && *d.p == '[') {
            struct nx_it a = { d.p + 1, false };
            unsigned set = g_nkw < KW_SETS ? g_nkw++ : KW_SETS;
            if (set < KW_SETS) { g_kw[set].n = 0; *kw = (uint8_t)(set + 1); }
            while (nx_elem(&a)) {
                if (*a.p != '"') { a.p = nx_skip(a.p); if (!a.p) return NULL; continue; }
                const char *end = nx_str_end(a.p);
                if (!end) return NULL;
                int len = (int)(end - a.p) - 2;
                if (set < KW_SETS && g_kw[set].n < KW_MAX && len > 0 && len < KW_LEN) { memcpy(g_kw[set].kw[g_kw[set].n], a.p + 1, (size_t)len); g_kw[set].kw[g_kw[set].n++][len] = 0; }
                a.p = end;
            }
            if (a.fail) return NULL;
            d.p = a.p;
        } else d.p = nx_skip(d.p);
        if (!d.p) return NULL;
    }
    return d.fail ? NULL : d.p;
}
static uint16_t mat_find(const char *name, int len) {
    for (unsigned i = 0; i < g_nmat; i++) if ((int)strlen(g_mat[i].name) == len && !memcmp(g_mat[i].name, name, (size_t)len)) return (uint16_t)(i + 1);
    return 0;
}
static const char *mat_parse(const char *p) {  // p at '{' of `materials`
    if (*p != '{' || !g_nx_chroma) return nx_skip(p);
    struct nx_it d = { p + 1, false }; const char *k; int kl;
    while (nx_member(&d, &k, &kl)) {
        if (*d.p != '{' || kl <= 0 || kl >= MAT_NAME || g_nmat >= MAT_MAX) { d.p = nx_skip(d.p); if (!d.p) return NULL; continue; }
        memset(&g_mat[g_nmat], 0, sizeof(g_mat[0]));
        memcpy(g_mat[g_nmat].name, k, (size_t)kl);
        if (!(d.p = mat_parse_one(d.p, g_mat[g_nmat].col, &g_mat[g_nmat].shader, &g_mat[g_nmat].kw))) return NULL;
        g_nmat++;
    }
    return d.fail ? NULL : d.p;
}
static const char *en_parse_geo(const char *p, struct en_entry *e) {  // p at '{' of `geometry`
    struct nx_it d = { p + 1, false }; const char *k; int kl;
    e->gcol[0] = e->gcol[1] = e->gcol[2] = e->gcol[3] = 1;
    e->geo = 1 + 3;  // a cube
    while (nx_member(&d, &k, &kl)) {
        if (kl > 1 && k[0] == '_') { k++; kl--; }
        if (nx_key(k, kl, "type") && *d.p == '"') {
            const char *end = nx_str_end(d.p);
            if (!end) return NULL;
            const char *s = d.p + 1; int len = (int)(end - d.p) - 2;
            e->geo = (uint8_t)(1 + (nx_key(s, len, "Sphere") ? 0 : nx_key(s, len, "Capsule") ? 1 : nx_key(s, len, "Cylinder") ? 2 :
                                    nx_key(s, len, "Plane") ? 4 : nx_key(s, len, "Quad") || nx_key(s, len, "Triangle") ? 5 : 3));
            e->gtri = nx_key(s, len, "Triangle");
            d.p = end;
        } else if (nx_key(k, kl, "material") && *d.p == '"') {
            const char *end = nx_str_end(d.p);
            if (!end) return NULL;
            int len = (int)(end - d.p) - 2;  // the name is kept in `id` (a shape has no id): `materials` may come later in the file
            if (len > 0 && len < MAT_NAME) { memcpy(e->id, d.p + 1, (size_t)len); e->id[len] = 0; e->gmat = 1; }
            d.p = end;
        } else if (nx_key(k, kl, "material") && *d.p == '{') d.p = mat_parse_one(d.p, e->gcol, &e->gshader, &e->gkw);
        else d.p = nx_skip(d.p);
        if (!d.p) return NULL;
    }
    return d.fail ? NULL : d.p;
}
static const char *en_parse_comp(const char *p, struct en_entry *e) {  // p at '{' of `components`
    struct nx_it d = { p + 1, false }; const char *k; int kl; float f; bool has;
    while (nx_member(&d, &k, &kl)) {
        int what = nx_key(k, kl, "BloomFogEnvironment") ? 0 : nx_key(k, kl, "TubeBloomPrePassLight") ? 1 : nx_key(k, kl, "ILightWithId") ? 2 : -1;
        if (what < 0 || *d.p != '{') { e->flags |= EN_OTHER; d.p = nx_skip(d.p); if (!d.p) return NULL; continue; }
        struct nx_it c = { d.p + 1, false }; const char *ck; int ckl;
        while (nx_member(&c, &ck, &ckl)) {
            static const char *const fog[4] = { "attenuation", "offset", "startY", "height" };
            int hit = -1;
            if (what == 0) { for (int i = 0; i < 4; i++) if (nx_key(ck, ckl, fog[i])) hit = i; }
            else if (what == 1) hit = nx_key(ck, ckl, "colorAlphaMultiplier") ? 0 : nx_key(ck, ckl, "bloomFogIntensityMultiplier") ? 1 : -1;
            else hit = nx_key(ck, ckl, "lightID") ? 0 : nx_key(ck, ckl, "type") ? 1 : -1;
            if (hit < 0) { c.p = nx_skip(c.p); if (!c.p) return NULL; continue; }
            c.p = nx_num(c.p, &f, &has);
            if (!c.p) return NULL;
            if (!has) continue;
            if (what == 0) { e->cfog[hit] = f; e->cm |= (uint8_t)(1u << hit); }
            else if (what == 1) { e->ctube[hit] = f; e->cm |= (uint8_t)(CM_TUBE_ALPHA << hit); }
            else if (hit == 0) { e->clid = (int16_t)f; e->cm |= CM_LID; }
            else { e->cltype = (int16_t)f; e->cm |= CM_LTYPE; }
        }
        if (c.fail) return NULL;
        d.p = c.p;
    }
    return d.fail ? NULL : d.p;
}
static const char *en_parse(const char *p, bool v2) {
    if (*p != '[' || !g_nx_chroma) return nx_skip(p);
    g_en.v2 = v2;
    struct nx_it it = { p + 1, false };
    while (nx_elem(&it)) {
        if (*it.p != '{') { it.p = nx_skip(it.p); continue; }
        struct en_entry e; memset(&e, 0, sizeof(e));
        bool has_id = false;
        struct nx_it d = { it.p + 1, false }; const char *k; int kl; unsigned m; bool b, hb;
        while (nx_member(&d, &k, &kl)) {
            const char *key = v2 && kl > 1 && k[0] == '_' ? k + 1 : k; int keyl = v2 && kl > 1 && k[0] == '_' ? kl - 1 : kl;
            if (nx_key(key, keyl, "id") && *d.p == '"') {
                const char *end = nx_str_end(d.p);
                if (!end) return NULL;
                unsigned n = 0;
                for (const char *q = d.p + 1; q < end - 1 && n < sizeof(e.id) - 1; q++) { if (*q == '\\' && q + 1 < end - 1) q++; e.id[n++] = *q; }
                has_id = n > 0 && (end - d.p) - 2 < (long)sizeof(e.id) * 2;
                d.p = end;
            } else if (nx_key(key, keyl, "lookupMethod") && *d.p == '"') {
                const char *end = nx_str_end(d.p);
                if (!end) return NULL;
                int len = (int)(end - d.p) - 2;
                e.method = nx_key(d.p + 1, len, "Exact") ? EN_EXACT : nx_key(d.p + 1, len, "Contains") ? EN_CONTAINS :
                           nx_key(d.p + 1, len, "StartsWith") ? EN_STARTS : nx_key(d.p + 1, len, "EndsWith") ? EN_ENDS : EN_REGEX;
                d.p = end;
            } else if (nx_key(key, keyl, "active")) { d.p = nx_bool(d.p, &b, &hb); if (hb) { e.flags |= EN_ACTIVE; e.active = b; } }
            else if (nx_key(key, keyl, "scale")) { d.p = nx_floats(d.p, e.scale, 3, &m); if ((m & 7) == 7) e.flags |= EN_SCALE; }
            else if (nx_key(key, keyl, "position")) { d.p = nx_floats(d.p, e.pos, 3, &m); if ((m & 7) == 7) e.flags |= EN_POS; }
            else if (nx_key(key, keyl, "localPosition")) { d.p = nx_floats(d.p, e.lpos, 3, &m); if ((m & 7) == 7) e.flags |= EN_LPOS; }
            else if (nx_key(key, keyl, "rotation")) { d.p = nx_floats(d.p, e.rot, 3, &m); if ((m & 7) == 7) e.flags |= EN_ROT; }
            else if (nx_key(key, keyl, "localRotation")) { d.p = nx_floats(d.p, e.lrot, 3, &m); if ((m & 7) == 7) e.flags |= EN_LROT; }
            else if (nx_key(key, keyl, "geometry") && *d.p == '{') d.p = en_parse_geo(d.p, &e);
            else if (!v2 && nx_key(key, keyl, "components") && *d.p == '{') d.p = en_parse_comp(d.p, &e);
            else if (v2 && nx_key(key, keyl, "lightID")) { float f; d.p = nx_num(d.p, &f, &hb); if (hb) { e.clid = (int16_t)f; e.cm |= CM_LID; } }
            else if (nx_key(key, keyl, "duplicate")) { float f; d.p = nx_num(d.p, &f, &hb); if (hb && f >= 1) e.dup = (uint16_t)(f > 200 ? 200 : f); }
            else if (nx_key(key, keyl, "track") && *d.p == '"') {
                const char *end = nx_str_end(d.p);
                if (!end) return NULL;
                e.track = tk_id(d.p + 1, (int)(end - d.p) - 2); d.p = end;
            }
            else { if (!nx_key(key, keyl, "id") && !nx_key(key, keyl, "lookupMethod")) e.flags |= EN_OTHER; d.p = nx_skip(d.p); }
            if (!d.p) return NULL;
        }
        if (d.fail) return NULL;
        it.p = d.p;
        if (e.flags & EN_OTHER) g_en.other++;
        if (e.geo) { has_id = true; if (!e.gmat) e.id[0] = 0; e.dup = 0; g_en.geo++; }
        if (!has_id || (!(e.flags & ~EN_OTHER) && !e.dup && !e.track && !e.geo && !e.cm)) continue;
        if (g_en.n == g_en.cap) {
            unsigned cap = g_en.cap ? g_en.cap * 2 : 64;
            struct en_entry *ne = bm_realloc(g_en.e, (size_t)cap * sizeof(e));
            if (!ne) { g_nx_why = "no memory for environment entries"; return NULL; }
            g_en.e = ne; g_en.cap = cap;
        }
        g_en.e[g_en.n++] = e;
    }
    return it.fail ? NULL : it.p;
}

// ---- Noodle Extensions: tracks and the custom events that animate them ----
// An object names up to four tracks. AssignPathAnimation gives a track a path animation (same meaning as the
// object's own `_animation`, which wins per property). AnimateTrack moves the whole track over a span of beats:
// its value is added (position), multiplied (scale, dissolve) or composed (rotations).
// NOT DONE: time, legacy `_BPMChanges` of the custom data (the game does not use them for the notes either).
enum { TK_MAX = 256, TK_NAME = 40, TK_PATH = 0, TK_ANIMATE = 1, TK_PARENT = 2, TK_PLAYER = 3 };
struct tk_event { float beat, dur; uint32_t anim; uint16_t track, parent; uint8_t kind, ease; };
// parent: the track this one hangs under (AssignTrackParent); self: the fixed transform that event gave this track
// as a parent.
// prev: the path that was there before the last AssignPathAnimation; the new path comes in over `dur` beats.
struct tk_state { uint32_t path[AN_PROPS]; struct { uint32_t prev; float beat, dur; uint8_t ease; } blend[AN_PROPS];
                  struct { uint32_t anim; float beat, dur; uint8_t ease; } act[AN_PROPS];
                  uint16_t parent; uint32_t self; };
static struct { char names[TK_MAX][TK_NAME]; unsigned n; struct tk_event *ev; unsigned nev, capev, cur; float bpm, beat;
                struct tk_state st[TK_MAX]; unsigned other, dropped;
                uint16_t player; void *origin; float obase[3]; unsigned nparent, nplayer;
                bool moved; float mp[3], mr[4]; } g_tk;  // moved: the player's origin is on a track, at mp turned by mr
static uint16_t tk_id(const char *name, int len) {  // 1-based; 0: no room
    if (len <= 0 || len >= TK_NAME) return 0;
    for (unsigned i = 0; i < g_tk.n; i++) if (!g_tk.names[i][len] && !memcmp(g_tk.names[i], name, len)) return (uint16_t)(i + 1);
    if (g_tk.n == TK_MAX) return 0;
    memcpy(g_tk.names[g_tk.n], name, len); g_tk.names[g_tk.n][len] = 0;
    return (uint16_t)++g_tk.n;
}
// "name" or ["name", ...] into up to max ids.
static const char *tk_parse_names(const char *p, uint16_t *ids, int max) {
    int n = 0;
    if (*p == '"') {
        const char *end = nx_str_end(p);
        if (!end) return NULL;
        ids[0] = tk_id(p + 1, (int)(end - p) - 2);
        return end;
    }
    if (*p != '[') return nx_skip(p);
    struct nx_it it = { p + 1, false };
    while (nx_elem(&it)) {
        if (*it.p != '"') { it.p = nx_skip(it.p); continue; }
        const char *end = nx_str_end(it.p);
        if (!end) return NULL;
        if (n < max) { ids[n] = tk_id(it.p + 1, (int)(end - it.p) - 2); if (ids[n]) n++; }
        it.p = end;
    }
    return it.fail ? NULL : it.p;
}
static const char *tk_parse_event(const char *p, bool v2) {
    g_nx_where = p; nx_text_release(p);
    if (*p != '{') return nx_skip(p);
    struct nx_it it = { p + 1, false };
    const char *k, *data = NULL; int kl, kind = -1; float beat = 0; bool has;
    while (nx_member(&it, &k, &kl)) {
        if (nx_key(k, kl, v2 ? "_time" : "b")) it.p = nx_num(it.p, &beat, &has);
        else if (nx_key(k, kl, v2 ? "_type" : "t") && *it.p == '"') {
            const char *end = nx_str_end(it.p);
            if (!end) return NULL;
            int len = (int)(end - it.p) - 2;
            if (nx_key(it.p + 1, len, "AssignPathAnimation")) kind = TK_PATH;
            else if (nx_key(it.p + 1, len, "AnimateTrack") || nx_key(it.p + 1, len, "AnimateComponent")) kind = TK_ANIMATE;
            else if (nx_key(it.p + 1, len, "AssignTrackParent")) kind = TK_PARENT;
            else if (nx_key(it.p + 1, len, "AssignPlayerToTrack")) kind = TK_PLAYER;
            it.p = end;
        } else if (nx_key(k, kl, v2 ? "_data" : "d")) { data = it.p; it.p = nx_skip(it.p); }
        else it.p = nx_skip(it.p);
        if (!it.p) return NULL;
    }
    if (it.fail) return NULL;
    if ((!g_nx_noodle && (kind == TK_PARENT || kind == TK_PLAYER)) || (!g_nx_noodle && !g_nx_chroma)) kind = -1;
    if (kind < 0 || !data || *data != '{') { g_tk.other++; return it.p; }
    uint16_t ids[17] = { 0 }, pid[1] = { 0 }; float dur = 0; uint8_t ease = 0;
    struct nx_it d = { data + 1, false };
    while (nx_member(&d, &k, &kl)) {
        if (nx_key(k, kl, v2 ? "_track" : "track") && kind != TK_PARENT) d.p = tk_parse_names(d.p, ids, 16);
        else if (nx_key(k, kl, v2 ? "_childrenTracks" : "childrenTracks") && kind == TK_PARENT) d.p = tk_parse_names(d.p, ids, 16);
        else if (nx_key(k, kl, v2 ? "_parentTrack" : "parentTrack") && kind == TK_PARENT) d.p = tk_parse_names(d.p, pid, 1);
        else if (nx_key(k, kl, v2 ? "_duration" : "duration")) d.p = nx_num(d.p, &dur, &has);
        else if (nx_key(k, kl, v2 ? "_easing" : "easing") && *d.p == '"') {
            const char *end = nx_str_end(d.p);
            if (!end) return NULL;
            for (unsigned i = 0; i < sizeof(an_ease_names) / sizeof(*an_ease_names); i++)
                if (nx_key(d.p + 1, (int)(end - d.p) - 2, an_ease_names[i])) ease = (uint8_t)i;
            d.p = end;
        } else d.p = nx_skip(d.p);
        if (!d.p) return NULL;
    }
    if (d.fail) return NULL;
    uint32_t anim;
    if (!an_parse(data, v2, &anim)) return NULL;
    if (!anim && kind != TK_PARENT && kind != TK_PLAYER) { g_tk.other++; return it.p; }
    if (kind == TK_PARENT) { if (!pid[0]) { g_tk.other++; return it.p; } g_tk.nparent++; }
    if (kind == TK_PLAYER) g_tk.nplayer++;
    for (int i = 0; i < 16 && ids[i]; i++) {
        if (g_tk.nev == g_tk.capev) {
            unsigned cap = g_tk.capev ? g_tk.capev * 2 : 256;
            struct tk_event *ne = bm_realloc(g_tk.ev, (size_t)cap * sizeof(*ne));
            if (!ne) { g_tk.dropped++; continue; }
            g_tk.ev = ne; g_tk.capev = cap;
        }
        g_tk.ev[g_tk.nev++] = (struct tk_event){ beat, dur, anim, ids[i], pid[0], (uint8_t)kind, ease };
    }
    return it.p;
}
// Version 2: [{"_name": "x", "_points": [...]}, ...]; version 3: {"x": [...], ...}.
static const char *pd_parse(const char *p, bool v2) {
    if (v2) {
        if (*p != '[') return nx_skip(p);
        struct nx_it it = { p + 1, false };
        while (nx_elem(&it)) {
            if (*it.p != '{') { it.p = nx_skip(it.p); continue; }
            struct nx_it d = { it.p + 1, false }; const char *k, *points = NULL; int kl; uint32_t id = 0;
            while (nx_member(&d, &k, &kl)) {
                if (nx_key(k, kl, "_name") && *d.p == '"') {
                    const char *end = nx_str_end(d.p);
                    if (!end) return NULL;
                    id = pd_id(d.p + 1, (int)(end - d.p) - 2); d.p = end;
                } else if (nx_key(k, kl, "_points")) { points = d.p; d.p = nx_skip(d.p); }
                else d.p = nx_skip(d.p);
                if (!d.p) return NULL;
            }
            if (d.fail) return NULL;
            if (id && points) {
                if (!an_parse_prop(points, 0, &g_pd[id - 1].first, &g_pd[id - 1].count)) return NULL;
                g_pd_defined++;
            }
            it.p = d.p;
        }
        return it.fail ? NULL : it.p;
    }
    if (*p != '{') return nx_skip(p);
    struct nx_it d = { p + 1, false }; const char *k; int kl;
    while (nx_member(&d, &k, &kl)) {
        uint32_t id = pd_id(k, kl);
        if (!id) { d.p = nx_skip(d.p); continue; }
        if (!(d.p = an_parse_prop(d.p, 0, &g_pd[id - 1].first, &g_pd[id - 1].count))) return NULL;
        g_pd_defined++;
    }
    return d.fail ? NULL : d.p;
}
static const char *tk_parse_events(const char *p, bool v2) {
    if (*p != '[') return nx_skip(p);
    struct nx_it it = { p + 1, false };
    while (nx_elem(&it)) if (!(it.p = tk_parse_event(it.p, v2))) return NULL;
    if (it.fail) return NULL;
    for (unsigned i = 1; i < g_tk.nev; i++) {  // files are in beat order as a rule; keep the order of equal beats
        struct tk_event e = g_tk.ev[i]; unsigned j = i;
        while (j && g_tk.ev[j - 1].beat > e.beat) { g_tk.ev[j] = g_tk.ev[j - 1]; j--; }
        g_tk.ev[j] = e;
    }
    return it.p;
}
static void tk_reset(void) { g_tk.cur = 0; g_tk.beat = 0; memset(g_tk.st, 0, sizeof(g_tk.st)); g_tk.player = 0; g_tk.origin = NULL; g_tk.moved = false; }

enum { NX_TRACKS = 4 };  // tracks one object can name
struct nx_cd { uint32_t flags; float px, py, sw, sh, fx, fy, cut, roty, col[4], njs, off, rot[3], lrot[3]; uint32_t anim; uint16_t track[NX_TRACKS]; float tx, ty, sl; };

// The custom data object of one note, bomb or wall. p at '{'.
static const char *nx_parse_cd(const char *p, bool v2, struct nx_cd *cd) {
    struct nx_it it = { p + 1, false };
    const char *k; int kl;
    while (nx_member(&it, &k, &kl)) {
        float v[4] = { 0, 0, 0, 0 }, f; unsigned m; bool b, has;
        if (nx_key(k, kl, v2 ? "_color" : "color")) {  // Chroma: red, green, blue and optional alpha, 0..1 (more is brighter)
            it.p = nx_floats(it.p, v, 4, &m);
            if ((m & 7) == 7) { memcpy(cd->col, v, 12); cd->col[3] = (m & 8) ? v[3] : 1; cd->flags |= NX_F_COLOR; }
        } else if (nx_key(k, kl, v2 ? "_disableSpawnEffect" : "spawnEffect")) {  // Chroma: no flash where the note appears
            it.p = nx_bool(it.p, &b, &has);
            if (has && b == v2) cd->flags |= NX_F_NOSPAWNFX;  // version 2: true disables; version 3: false disables
        } else if (nx_key(k, kl, v2 ? "_tailPosition" : "tailCoordinates")) {
            float v[2]; unsigned m;
            it.p = nx_floats(it.p, v, 2, &m);
            if ((m & 3) == 3) { cd->tx = v[0]; cd->ty = v[1]; cd->flags |= NX_F_TAIL; }
        } else if (nx_key(k, kl, v2 ? "_position" : "coordinates")) {
            it.p = nx_floats(it.p, v, 2, &m);
            if (m & 1) { cd->px = v[0]; cd->flags |= NX_F_POSX; }
            if (m & 2) { cd->py = v[1]; cd->flags |= NX_F_POSY; }
        } else if (nx_key(k, kl, v2 ? "_scale" : "size")) {
            it.p = nx_floats(it.p, v, 3, &m);
            if (m & 1) { cd->sw = v[0]; cd->flags |= NX_F_W; }
            if (m & 2) { cd->sh = v[1]; cd->flags |= NX_F_H; }
            if (m & 4) { cd->sl = v[2]; cd->flags |= NX_F_LEN; }
        } else if (nx_key(k, kl, v2 ? "_flip" : "flip")) {
            it.p = nx_floats(it.p, v, 2, &m);
            if (m & 1) { cd->fx = v[0]; cd->flags |= NX_F_FLIPX; }
            if (m & 2) { cd->fy = v[1]; cd->flags |= NX_F_FLIPY; }
        } else if (v2 && nx_key(k, kl, "_fake")) {
            it.p = nx_bool(it.p, &b, &has);
            if (has && b) cd->flags |= NX_F_FAKE;
        } else if (v2 && nx_key(k, kl, "_interactable")) {
            it.p = nx_bool(it.p, &b, &has);
            if (has && !b) cd->flags |= NX_F_UNINT;
        } else if (!v2 && nx_key(k, kl, "fake")) {  // the mark of fk_rewrite
            it.p = nx_bool(it.p, &b, &has);
            if (has && b) cd->flags |= NX_F_FAKE;
        } else if (!v2 && nx_key(k, kl, "uninteractable")) {
            it.p = nx_bool(it.p, &b, &has);
            if (has && b) cd->flags |= NX_F_UNINT;
        } else if (nx_key(k, kl, v2 ? "_disableNoteGravity" : "disableNoteGravity")) {
            it.p = nx_bool(it.p, &b, &has);
            if (has && b) cd->flags |= NX_F_GRAV;
        } else if (nx_key(k, kl, v2 ? "_disableNoteLook" : "disableNoteLook")) {
            it.p = nx_bool(it.p, &b, &has);
            if (has && b) cd->flags |= NX_F_LOOK;
        } else if (v2 && nx_key(k, kl, "_cutDirection")) {
            it.p = nx_num(it.p, &f, &has);
            if (has) { cd->cut = f; cd->flags |= NX_F_CUT; }
        } else if (nx_key(k, kl, v2 ? "_rotation" : "worldRotation")) {
            if (*it.p == '[') {
                it.p = nx_floats(it.p, v, 3, &m);
                if (m && v[0] == 0 && v[2] == 0) { cd->roty = v[1]; cd->flags |= NX_F_ROTY; }
                else if (m) { memcpy(cd->rot, v, 12); cd->flags |= NX_F_ROT3; }
            } else {
                it.p = nx_num(it.p, &f, &has);
                if (has) { cd->roty = f; cd->flags |= NX_F_ROTY; }
            }
        } else {
            if (nx_key(k, kl, v2 ? "_noteJumpMovementSpeed" : "noteJumpMovementSpeed")) {
                it.p = nx_num(it.p, &f, &has);
                if (has) { cd->njs = f; cd->flags |= NX_F_NJS; }
                continue;
            }
            if (nx_key(k, kl, v2 ? "_noteJumpStartBeatOffset" : "noteJumpStartBeatOffset")) {
                it.p = nx_num(it.p, &f, &has);
                if (has) { cd->off = f; cd->flags |= NX_F_OFFSET; }
                continue;
            }
            if (nx_key(k, kl, v2 ? "_localRotation" : "localRotation")) {
                it.p = nx_floats(it.p, v, 3, &m);
                if (m && (v[0] != 0 || v[1] != 0 || v[2] != 0)) { memcpy(cd->lrot, v, 12); cd->flags |= NX_F_LROT; }
                continue;
            }
            if (nx_key(k, kl, v2 ? "_track" : "track")) {
                cd->flags |= NX_F_TRACK;
                if (!(it.p = tk_parse_names(it.p, cd->track, NX_TRACKS))) return NULL;
                continue;
            }
            else if (nx_key(k, kl, v2 ? "_animation" : "animation")) {
                cd->flags |= NX_F_ANIM;
                it.p = an_parse(it.p, v2, &cd->anim);
                continue;
            }
            it.p = nx_skip(it.p);
        }
    }
    return it.fail ? NULL : it.p;
}

// ---------------------------------------------------------------- one level being loaded

enum { NX_K_NOTE, NX_K_BOMB, NX_K_OBST, NX_K_ARC, NX_K_CHAIN, NX_KINDS };  // version 2 keeps bombs in the note array: NX_K_BOMB stays empty
static const char *const nx_kind_name[NX_KINDS] = { "notes", "bombs", "walls", "arcs", "chains" };
struct nx_item { float beat; int32_t line, cd; };  // line: INT32_MIN when the file has no whole number there
struct nx_bind { void *save; int32_t cd; };
static struct {
    volatile uintptr_t thread;  // the thread that loads; 0: nothing is loading
    bool v2, bound;
    struct nx_item *items[NX_KINDS]; int n[NX_KINDS], cap[NX_KINDS]; bool ok[NX_KINDS];
    struct nx_cd *cds; int ncd, capcd;
    struct nx_bind *map; unsigned mapcap;
    unsigned fake_v3, applied, with_cd, n_track, n_anim, n_njs, n_lrot, n_rot3, n_len;
} g_nx;

// ---- Chroma light colours: the basic lighting events of the file that carry a colour ----
struct ev_grad { float from[4], to[4], beats; uint8_t ease, on; };
// Chroma data of ring rotation events (type 8) and laser speed events (types 12, 13).
enum { XR_STEP = 1, XR_PROP = 2, XR_SPEED = 4, XR_ROT = 8, XR_DIR = 16, XR_STEPM = 32, XR_PROPM = 64, XR_SPEEDM = 128,
       XR_COUNTER = 256, XR_RESET = 512, XR_LOCK = 1024, XR_PRECISE = 2048, XR_FILTER_BIG = 4096, XR_FILTER_SMALL = 8192 };
struct ev_extra { uint32_t f; float step, prop, speed, rot, stepm, propm, speedm, precise; int8_t dir; };
struct ch_grad { void *self; struct ev_grad g; float t0, base_a; };
static struct ch_grad g_ch_grad[32];
static bool g_ds_reset;       // a level starts: the kept cutout effects of note objects are no longer valid
static bool g_ch_prop_reset;  // a new level was parsed: the sets of lights must be made again
static int g_ch_one_top; static unsigned g_ch_id_logged, g_ch_fades_logged, g_ch_ring_n, g_ch_laser_n;  // defined with the light id code below
static unsigned g_ch_grads;
// id_first, id_count: the event's light ids in g_ev_ids; own_col: the file gave a colour (col is valid).
struct ev_item { float beat; int32_t type, value; float col[4]; bool has; struct ev_grad g; uint32_t id_first; uint16_t id_count; bool own_col, prop; struct ev_extra x; };
static uint16_t *g_ev_ids; static uint32_t g_ev_nids, g_ev_capids;
static bool ev_id_add(int id) {
    if (id < 0 || id > 65535) return true;
    if (g_ev_nids == g_ev_capids) {
        uint32_t cap = g_ev_capids ? g_ev_capids * 2 : 4096;
        uint16_t *n = bm_realloc(g_ev_ids, (size_t)cap * 2);
        if (!n) return false;
        g_ev_ids = n; g_ev_capids = cap;
    }
    g_ev_ids[g_ev_nids++] = (uint16_t)id;
    return true;
}
static struct { struct ev_item *items; int n, cap; unsigned coloured, light_id, gradient, bpm_events, extras, prop_id; } g_evf;  // the file
struct ev_col { float col[4], time; int32_t type, value; struct ev_grad g; uint32_t id_first; uint16_t id_count; bool own_col, prop; struct ev_extra x; };  // one coloured event of the loaded level
struct ev_entry { void *key; const struct ev_col *c; };
struct ev_tab { struct ev_entry *e; unsigned cap, count; };
static struct ev_col *g_ev_cols;
static struct ev_tab g_ev_orig, g_ev_copy;  // event object -> colour: the events of the beatmap, and their copies
static unsigned g_ev_applied, g_ev_logged;
// Changes of tempo inside the song (official events: v2 `_events` type 100 with `_floatValue`, v3 `bpmEvents`).
// The mods count the beats of custom events with them, as the game does for the notes.
enum { BPM_MAX = 256 };
static struct { float beat, bpm, sec; } g_bpm[BPM_MAX];
static int g_nbpm;
static void bpm_add(float beat, float bpm) {
    if (bpm <= 0 || g_nbpm >= BPM_MAX) return;
    int i = g_nbpm++;
    for (; i > 0 && g_bpm[i - 1].beat > beat; i--) g_bpm[i] = g_bpm[i - 1];
    g_bpm[i].beat = beat; g_bpm[i].bpm = bpm; g_bpm[i].sec = 0;
}
static void bpm_finish(float base) {  // the time in seconds of each change
    float beat = 0, sec = 0, bpm = base > 0 ? base : 120;
    for (int i = 0; i < g_nbpm; i++) {
        sec += (g_bpm[i].beat - beat) * 60 / bpm;
        g_bpm[i].sec = sec; beat = g_bpm[i].beat; bpm = g_bpm[i].bpm;
    }
}
static float bpm_beat(float sec, float base) {
    float beat = 0, at = 0, bpm = base > 0 ? base : 120;
    for (int i = 0; i < g_nbpm && g_bpm[i].sec <= sec; i++) { beat = g_bpm[i].beat; at = g_bpm[i].sec; bpm = g_bpm[i].bpm; }
    return beat + (sec - at) * bpm / 60;
}
static const char *bpm_parse_v3(const char *p) {  // p at '[' of `bpmEvents`
    if (*p != '[') return nx_skip(p);
    struct nx_it it = { p + 1, false };
    unsigned cnt = 0;
    while (nx_elem(&it)) {
        if (*it.p != '{') { it.p = nx_skip(it.p); continue; }
        struct nx_it d = { it.p + 1, false }; const char *k; int kl; float b = 0, m = 0, f; bool has;
        while (nx_member(&d, &k, &kl)) {
            if (nx_key(k, kl, "b")) { d.p = nx_num(d.p, &f, &has); if (has) b = f; }
            else if (nx_key(k, kl, "m")) { d.p = nx_num(d.p, &f, &has); if (has) m = f; }
            else d.p = nx_skip(d.p);
            if (!d.p) return NULL;
        }
        if (d.fail) return NULL;
        bpm_add(b, m); cnt++;
        it.p = d.p;
    }
    if (cnt > 1) g_evf.bpm_events += cnt;  // one event only states the tempo of the whole song
    return it.fail ? NULL : it.p;
}
static const char *ev_parse_item(const char *p, bool v2) {
    struct ev_item e; memset(&e, 0, sizeof(e));
    float fvalue = 0;
    struct nx_it it = { p + 1, false };
    const char *k; int kl;
    while (nx_member(&it, &k, &kl)) {
        float f; bool has;
        if (nx_key(k, kl, v2 ? "_time" : "b")) { it.p = nx_num(it.p, &f, &has); if (has) e.beat = f; }
        else if (nx_key(k, kl, v2 ? "_type" : "et")) { it.p = nx_num(it.p, &f, &has); if (has) e.type = (int32_t)f; }
        else if (nx_key(k, kl, v2 ? "_value" : "i")) { it.p = nx_num(it.p, &f, &has); if (has) e.value = (int32_t)f; }
        else if (v2 && nx_key(k, kl, "_floatValue")) { it.p = nx_num(it.p, &f, &has); if (has) fvalue = f; }
        else if (nx_key(k, kl, v2 ? "_customData" : "customData") && *it.p == '{' && g_nx_chroma) {
            struct nx_it c = { it.p + 1, false };
            const char *ck; int ckl;
            while (nx_member(&c, &ck, &ckl)) {
                float v[4] = { 0, 0, 0, 0 }; unsigned m;
                if (nx_key(ck, ckl, v2 ? "_color" : "color")) {
                    c.p = nx_floats(c.p, v, 4, &m);
                    if ((m & 7) == 7) { memcpy(e.col, v, 12); e.col[3] = (m & 8) ? v[3] : 1; e.has = e.own_col = true; }
                } else {
                    bool is_prop = v2 && nx_key(ck, ckl, "_propID");
                    if (is_prop && e.id_count) { c.p = nx_skip(c.p); continue; }  // light ids win
                    if (is_prop || nx_key(ck, ckl, v2 ? "_lightID" : "lightID")) {
                        if (is_prop) { g_evf.prop_id++; e.prop = true; } else { g_evf.light_id++; e.prop = false; e.id_count = 0; }
                        e.id_first = g_ev_nids; float idv; bool has;
                        if (*c.p == '[') {
                            struct nx_it ids = { c.p + 1, false };
                            while (nx_elem(&ids)) {
                                ids.p = nx_num(ids.p, &idv, &has);
                                if (!ids.p) return NULL;
                                if (has && e.id_count < 65535 && ev_id_add((int)idv)) e.id_count++;
                            }
                            if (ids.fail) return NULL;
                            c.p = ids.p;
                        } else {
                            c.p = nx_num(c.p, &idv, &has);
                            if (has && ev_id_add((int)idv)) e.id_count = 1;
                        }
                        e.id_count = (uint16_t)(g_ev_nids - e.id_first);
                        continue;
                    } else if (nx_key(ck, ckl, "_lightGradient") && *c.p == '{') {
                        // Legacy Chroma: the lights of this event's group go from one colour to another.
                        g_evf.gradient++;
                        struct nx_it g = { c.p + 1, false }; const char *gk; int gkl; unsigned gm0 = 0, gm1 = 0; bool has;
                        while (nx_member(&g, &gk, &gkl)) {
                            if (nx_key(gk, gkl, "_duration")) g.p = nx_num(g.p, &e.g.beats, &has);
                            else if (nx_key(gk, gkl, "_startColor")) g.p = nx_floats(g.p, e.g.from, 4, &gm0);
                            else if (nx_key(gk, gkl, "_endColor")) g.p = nx_floats(g.p, e.g.to, 4, &gm1);
                            else if (nx_key(gk, gkl, "_easing") && *g.p == '"') {
                                const char *end = nx_str_end(g.p);
                                if (!end) return NULL;
                                for (unsigned i = 0; i < sizeof(an_ease_names) / sizeof(*an_ease_names); i++)
                                    if (nx_key(g.p + 1, (int)(end - g.p) - 2, an_ease_names[i])) e.g.ease = (uint8_t)i;
                                g.p = end;
                            } else g.p = nx_skip(g.p);
                            if (!g.p) return NULL;
                        }
                        if (g.fail) return NULL;
                        if ((gm0 & 7) == 7 && (gm1 & 7) == 7) {
                            if (!(gm0 & 8)) e.g.from[3] = 1;
                            if (!(gm1 & 8)) e.g.to[3] = 1;
                            e.g.on = 1;
                        }
                        c.p = g.p; continue;
                    }
                    {   // ring and laser extras (legacy names; `_preciseSpeed` etc.)
                        static const struct { const char *k2, *k3; uint32_t bit; int field; } num[] = {
                            { "_step", "step", XR_STEP, 0 }, { "_prop", "prop", XR_PROP, 1 }, { "_speed", "speed", XR_SPEED, 2 },
                            { "_rotation", "rotation", XR_ROT, 3 }, { "_stepMult", "stepMult", XR_STEPM, 4 },
                            { "_propMult", "propMult", XR_PROPM, 5 }, { "_speedMult", "speedMult", XR_SPEEDM, 6 },
                            { "_preciseSpeed", "speed", XR_PRECISE, 7 }, { "_direction", "direction", XR_DIR, 8 } };
                        bool took = false;
                        for (unsigned i = 0; i < sizeof(num) / sizeof(*num) && !took; i++) {
                            if (!nx_key(ck, ckl, v2 ? num[i].k2 : num[i].k3)) continue;
                            if (!v2 && num[i].bit == XR_SPEED && (e.type == 12 || e.type == 13)) continue;  // version 3: `speed` of a laser
                            if (!v2 && num[i].bit == XR_PRECISE && e.type != 12 && e.type != 13) continue;
                            float f; bool has;
                            c.p = nx_num(c.p, &f, &has); took = true;
                            if (!has) break;
                            e.x.f |= num[i].bit;
                            if (num[i].field == 8) e.x.dir = (int8_t)f; else (&e.x.step)[num[i].field] = f;
                        }
                        if (took) continue;
                        bool b, hb;
                        if (nx_key(ck, ckl, v2 ? "_lockPosition" : "lockRotation")) { c.p = nx_bool(c.p, &b, &hb); if (hb && b) e.x.f |= XR_LOCK; continue; }
                        if (nx_key(ck, ckl, v2 ? "_counterSpin" : "counterSpin")) { c.p = nx_bool(c.p, &b, &hb); if (hb && b) e.x.f |= XR_COUNTER; continue; }
                        if (nx_key(ck, ckl, v2 ? "_reset" : "reset")) { c.p = nx_bool(c.p, &b, &hb); if (hb && b) e.x.f |= XR_RESET; continue; }
                        if (nx_key(ck, ckl, v2 ? "_nameFilter" : "nameFilter") && *c.p == '"') {
                            const char *end = nx_str_end(c.p);
                            if (!end) return NULL;
                            int len = (int)(end - c.p) - 2;
                            if (len >= 3 && (!memcmp(c.p + 1, "Big", 3) || !memcmp(c.p + 1, "big", 3))) e.x.f |= XR_FILTER_BIG;
                            else e.x.f |= XR_FILTER_SMALL;
                            c.p = end; continue;
                        }
                    }
                    c.p = nx_skip(c.p);
                }
            }
            if (c.fail) return NULL;
            it.p = c.p;
        } else it.p = nx_skip(it.p);
    }
    if (it.fail) return NULL;
    if (v2 && e.type == 100) { g_evf.bpm_events++; bpm_add(e.beat, fvalue); }
    if (e.g.on && !e.own_col) { memcpy(e.col, e.g.from, 16); e.has = e.own_col = true; }  // so the event is bound like a coloured one
    if (e.id_count) e.has = true;
    if (e.x.f && (e.type == 8 || e.type == 12 || e.type == 13)) { e.has = true; g_evf.extras++; } else e.x.f = 0;
    if (e.has) g_evf.coloured++;
    if (g_evf.n == g_evf.cap) {
        g_evf.cap = g_evf.cap ? g_evf.cap * 2 : 256;
        g_evf.items = bm_realloc(g_evf.items, (size_t)g_evf.cap * sizeof(e));
        if (!g_evf.items) { g_evf.n = g_evf.cap = 0; g_nx_why = "no memory for light events"; return NULL; }
    }
    g_evf.items[g_evf.n++] = e;
    return it.p;
}
static const char *ev_parse_array(const char *p, bool v2) {
    if (*p != '[') return nx_skip(p);
    struct nx_it it = { p + 1, false };
    while (nx_elem(&it)) it.p = *it.p == '{' ? ev_parse_item(it.p, v2) : nx_skip(it.p);
    return it.fail ? NULL : it.p;
}
static void ev_free_file(void) { bm_free(g_evf.items); memset(&g_evf, 0, sizeof(g_evf)); }

// One element of a note, bomb or wall array. p at '{'.
static const char *nx_parse_item(const char *p, bool v2, int kind) {
    struct nx_item item = { 0, INT32_MIN, -1 };
    struct nx_cd cd; memset(&cd, 0, sizeof(cd));
    struct nx_it it = { p + 1, false };
    const char *k; int kl;
    while (nx_member(&it, &k, &kl)) {
        float f; bool has;
        if (nx_key(k, kl, v2 ? "_time" : "b")) { it.p = nx_num(it.p, &f, &has); if (has) item.beat = f; }
        else if (nx_key(k, kl, v2 ? "_lineIndex" : "x")) { it.p = nx_num(it.p, &f, &has); if (has && f > -1e9f && f < 1e9f && f == (float)(int32_t)f) item.line = (int32_t)f; }
        else if (nx_key(k, kl, v2 ? "_customData" : "customData") && *it.p == '{') it.p = nx_parse_cd(it.p, v2, &cd);
        else it.p = nx_skip(it.p);
    }
    if (it.fail) return NULL;
    if (kind >= NX_K_ARC) item.line = INT32_MIN;  // the save data of arcs and chains keeps the line elsewhere: not compared
    if (!g_nx_chroma) cd.flags &= ~(uint32_t)(NX_F_COLOR | NX_F_NOSPAWNFX);
    if (!g_nx_noodle) cd.flags &= NX_F_COLOR | NX_F_NOSPAWNFX;
    if (cd.flags) {
        if (g_nx.ncd == g_nx.capcd) {
            g_nx.capcd = g_nx.capcd ? g_nx.capcd * 2 : 1024;
            g_nx.cds = bm_realloc(g_nx.cds, (size_t)g_nx.capcd * sizeof(cd));
        }
        item.cd = g_nx.ncd;
        g_nx.cds[g_nx.ncd++] = cd;
        g_nx.with_cd++;
        if (kind == NX_K_OBST && (cd.flags & (NX_F_FAKE | NX_F_UNINT))) g_pf_nghost++;
        if (cd.flags & NX_F_TRACK) g_nx.n_track++;
        if (cd.flags & NX_F_ANIM) g_nx.n_anim++;
        if (cd.flags & (NX_F_NJS | NX_F_OFFSET)) g_nx.n_njs++;
        if (cd.flags & NX_F_LROT) g_nx.n_lrot++;
        if (cd.flags & NX_F_ROT3) g_nx.n_rot3++;
        if (cd.flags & NX_F_LEN) g_nx.n_len++;
    }
    if (g_nx.n[kind] == g_nx.cap[kind]) {
        g_nx.cap[kind] = g_nx.cap[kind] ? g_nx.cap[kind] * 2 : 4096;
        g_nx.items[kind] = bm_realloc(g_nx.items[kind], (size_t)g_nx.cap[kind] * sizeof(item));
    }
    g_nx.items[kind][g_nx.n[kind]++] = item;
    return it.p;
}
// An array of notes, bombs or walls (kind >= 0), or an array that is only counted (kind < 0). p at the value.
static const char *nx_parse_array(const char *p, bool v2, int kind, unsigned *count) {
    if (*p != '[') return nx_skip(p);
    struct nx_it it = { p + 1, false };
    while (nx_elem(&it)) {
        if (count) (*count)++;
        // An element that is not an object: counted as an item without custom data, so the count check decides.
        g_nx_where = it.p; nx_text_release(it.p);
        if (kind >= 0 && *it.p == '{') it.p = nx_parse_item(it.p, v2, kind);
        else {
            if (kind >= 0) { const char *q = nx_parse_item("{}", v2, kind); (void)q; }
            it.p = nx_skip(it.p);
        }
    }
    return it.fail ? NULL : it.p;
}
// The whole difficulty file. False: the text is not what the scanner understands (nothing is applied then).
static bool nx_parse_map(const char *text, bool v2) {
    const char *p = jskip(text);
    if (*p != '{') return false;
    struct nx_it it = { p + 1, false };
    const char *k; int kl;
    while (nx_member(&it, &k, &kl)) {
        if (v2 && nx_key(k, kl, "_notes")) it.p = nx_parse_array(it.p, v2, NX_K_NOTE, NULL);
        else if (v2 && nx_key(k, kl, "_obstacles")) it.p = nx_parse_array(it.p, v2, NX_K_OBST, NULL);
        else if (nx_key(k, kl, v2 ? "_events" : "basicBeatmapEvents")) it.p = ev_parse_array(it.p, v2);
        else if (!v2 && nx_key(k, kl, "bpmEvents")) it.p = bpm_parse_v3(it.p);
        else if (!v2 && nx_key(k, kl, "colorNotes")) it.p = nx_parse_array(it.p, v2, NX_K_NOTE, NULL);
        else if (!v2 && nx_key(k, kl, "bombNotes")) it.p = nx_parse_array(it.p, v2, NX_K_BOMB, NULL);
        else if (!v2 && nx_key(k, kl, "obstacles")) it.p = nx_parse_array(it.p, v2, NX_K_OBST, NULL);
        else if (!v2 && nx_key(k, kl, "sliders")) it.p = nx_parse_array(it.p, v2, NX_K_ARC, NULL);
        else if (!v2 && nx_key(k, kl, "burstSliders")) it.p = nx_parse_array(it.p, v2, NX_K_CHAIN, NULL);
        else if (v2 && nx_key(k, kl, "_customData") && *it.p == '{') {
            struct nx_it c = { it.p + 1, false };
            const char *ck; int ckl;
            while (nx_member(&c, &ck, &ckl)) {
                c.p = nx_key(ck, ckl, "_customEvents") ? tk_parse_events(c.p, v2) : nx_key(ck, ckl, "_pointDefinitions") ? pd_parse(c.p, v2) :
                      nx_key(ck, ckl, "_environment") ? en_parse(c.p, v2) : nx_key(ck, ckl, "_materials") ? mat_parse(c.p) : nx_skip(c.p);
                if (!c.p) return false;
            }
            if (c.fail) return false;
            it.p = c.p;
        } else if (!v2 && nx_key(k, kl, "customData") && *it.p == '{') {
            // Version 3 keeps fake objects here. JsonUtility ignores them, so the game never has them.
            struct nx_it c = { it.p + 1, false };
            const char *ck; int ckl;
            while (nx_member(&c, &ck, &ckl)) {
                if (nx_key(ck, ckl, "fakeColorNotes") || nx_key(ck, ckl, "fakeBombNotes") || nx_key(ck, ckl, "fakeObstacles") ||
                    nx_key(ck, ckl, "fakeBurstSliders")) c.p = nx_parse_array(c.p, v2, -1, &g_nx.fake_v3);
                else if (nx_key(ck, ckl, "customEvents")) { if (!(c.p = tk_parse_events(c.p, v2))) return false; }
                else if (nx_key(ck, ckl, "pointDefinitions")) { if (!(c.p = pd_parse(c.p, v2))) return false; }
                else if (nx_key(ck, ckl, "environment")) { if (!(c.p = en_parse(c.p, v2))) return false; }
                else if (nx_key(ck, ckl, "materials")) { if (!(c.p = mat_parse(c.p))) return false; }
                else c.p = nx_skip(c.p);
            }
            if (c.fail) return false;
            it.p = c.p;
        } else it.p = nx_skip(it.p);
    }
    return !it.fail;
}

// The text of a System.String, one byte per character (the keys and numbers of a map are ASCII; any
// other character becomes '?', which only ever lands inside strings that are skipped).
static char *nx_narrow(void *str) {
    int n = str ? ME_I(str, NX_STR_LEN) : 0;
    if (n <= 0) return NULL;
    const uint16_t *w = (const uint16_t *)((char *)str + NX_STR_CHARS);
    // A big map (8 MB and more) does not fit the plugin's heap, and the game's process has little memory left. So a
    // big text is mapped from the system, and the parser gives back the part it has read while it goes on
    // (nx_text_release): the points and tables it builds take the place of the text.
    size_t size = ((size_t)n + 1 + 0x3FFF) & ~(size_t)0x3FFF;
    char *b = NULL;
    if (n > 0x80000 && !g_txt.base) {
        void *p = NULL;
        if (sceKernelMmap(0, size, VM_PROT_ALL, 0x1000 | 0x2, -1, 0, &p) >= 0 && p) { b = p; g_txt.base = b; g_txt.size = size; g_txt.released = 0; }
    }
    if (!b && !(b = bm_alloc((size_t)n + 1))) return NULL;
    for (int i = 0; i < n; i++) b[i] = w[i] && w[i] < 0x80 ? (char)w[i] : '?';
    b[n] = 0;
    return b;
}
static void nx_narrow_free(char *b) {
    if (!b) return;
    if (b == g_txt.base) {
        if (g_txt.size > g_txt.released) sceKernelMunmap(g_txt.base + g_txt.released, g_txt.size - g_txt.released);
        g_txt.base = NULL;
    } else bm_free(b);
}

// ---------------------------------------------------------------- the table of the running level
// Like g_me_tab of Mapping Extensions: keyed by the object of the game (NoteData, ObstacleData). An
// entry also holds the beat of its object, and a lookup compares it, because the game frees copies of
// objects and can give the same address to another object (the table is cleared only when a new level
// loads after one was played).
struct nx_entry { void *key; uint32_t flags; float beat, px, py, sw, sh, fx, fy, col[4], njs, off, rot[3], lrot[3]; uint32_t anim; uint16_t track[NX_TRACKS]; float tx, ty, sl; };
enum { NX_SLOTS = 1 << 17 };
static struct nx_entry *g_nx_tab;  // NX_SLOTS entries, mapped by mods_install().
static unsigned g_ch_notes, g_ch_walls;
static unsigned g_nx_wall_rot, g_nx_note_rot;
static unsigned g_pf_logged;
enum { PF_AUTO_WALLS = 3000 };
static bool g_pf_auto;
enum { AN_NHID = 4096 };
#define AN_NHID_FREED ((void *)1)
static void *g_an_nhid[AN_NHID];  // notes not shown because they wait for their own start
static bool g_an_wait_notes;      // this level's spawn-ahead time was raised
static unsigned g_an_waited;
static unsigned g_nx_count, g_nx_hits, g_nx_full, g_nx_reused, g_nx_logged;
static unsigned g_nx_evlog;  // per level: lines of the note event log (test aid)
static volatile bool g_nx_spawned;
static unsigned nx_slot(void *key) { return (unsigned)(((uintptr_t)key >> 4) * 2654435761u) & (NX_SLOTS - 1); }
static struct nx_entry *nx_tab_find(void *key) {
    if (!g_nx_count || g_muted) return NULL;
    for (unsigned i = nx_slot(key); g_nx_tab[i].key; i = (i + 1) & (NX_SLOTS - 1))
        if (g_nx_tab[i].key == key) return &g_nx_tab[i];
    return NULL;
}
static const struct nx_entry *nx_tab_get(void *obj) {
    struct nx_entry *e = obj ? nx_tab_find(obj) : NULL;
    if (!e || !e->flags) return NULL;
    if (e->beat != ME_F(obj, NX_OBJ_BEAT)) { g_nx_reused++; return NULL; }
    return e;
}
static void nx_tab_put(const struct nx_entry *v) {
    unsigned i = nx_slot(v->key);
    while (g_nx_tab[i].key && g_nx_tab[i].key != v->key) i = (i + 1) & (NX_SLOTS - 1);
    if (!g_nx_tab[i].key) {
        if (g_nx_count >= NX_SLOTS / 4 * 3) { g_nx_full++; return; }
        g_nx_count++;
    }
    g_nx_tab[i] = *v;
}
// MERGE POINT d (me_copied). The game plays copies of the loaded objects: a copy inherits the entry.
// A copy of an ordinary object must not keep the entry of a dead object that had its address before.
// VERIFIED: NoteData.GetCopy 0x354D70 and ObstacleData.GetCopy 0x355890 are the virtual GetCopy (slot 6).
// ASSUMED: nothing else copies these objects (NoteData.CopyWith 0x355150 is in T[] of main.c but not hooked).
static void nx_copied(void *src, void *copy) {
    if (!src || !copy || src == copy || !g_nx_count) return;
    const struct nx_entry *e = nx_tab_get(src);
    if (e) { struct nx_entry v = *e; v.key = copy; nx_tab_put(&v); return; }
    struct nx_entry *old = nx_tab_find(copy);
    if (old) old->flags = 0;
}

// ---------------------------------------------------------------- load hooks

static unsigned nx_bind_slot(void *key) { return (unsigned)(((uintptr_t)key >> 4) * 2654435761u) & (g_nx.mapcap - 1); }
static int nx_bind_get(void *save) {
    if (!g_nx.map) return -1;
    for (unsigned i = nx_bind_slot(save); g_nx.map[i].save; i = (i + 1) & (g_nx.mapcap - 1))
        if (g_nx.map[i].save == save) return g_nx.map[i].cd;
    return -1;
}
static bool nx_same_beat(float a, float b) { float d = a - b; if (d < 0) d = -d; float m = a < 0 ? -a : a; return d <= 0.0005f + m * 1e-5f; }
// One list of the save data against one parsed array.
static void nx_bind_list(void *list, int kind) {
    void *arr = list ? *(void **)((char *)list + NX_LIST_ITEMS) : NULL;
    int size = list ? ME_I(list, NX_LIST_SIZE) : 0, bad = 0, bound = 0;
    g_nx.ok[kind] = false;
    if (size != g_nx.n[kind] || (size && (!arr || ME_I(arr, NX_ARR_LEN) < size))) {
        slog("custom data: %s OFF for this level: the game has %d, the file has %d", nx_kind_name[kind], size, g_nx.n[kind]);
        return;
    }
    void **data = (void **)((char *)arr + NX_ARR_DATA);
    // save data items: the offsets depend on the version and the kind (arcs and chains: the line is not compared)
    int32_t obeat = !g_nx.v2 ? NX_V3_BEAT : kind == NX_K_OBST ? NX_V2O_TIME : NX_V2N_TIME;
    int32_t oline = g_nx.v2 ? (kind == NX_K_OBST ? NX_V2O_LINE : NX_V2N_LINE) : kind == NX_K_BOMB ? NX_V3B_X : kind == NX_K_OBST ? NX_V3O_X : NX_V3N_X;
    for (int i = 0; i < size; i++) {
        const struct nx_item *it = &g_nx.items[kind][i];
        void *s = data[i];
        if (!s || !nx_same_beat(ME_F(s, obeat), it->beat) || (it->line != INT32_MIN && ME_I(s, oline) != it->line)) bad++;
    }
    if (bad) { slog("custom data: %s OFF for this level: %d of %d differ from the file", nx_kind_name[kind], bad, size); return; }
    for (int i = 0; i < size; i++) {
        int cd = g_nx.items[kind][i].cd;
        if (cd < 0) continue;
        unsigned j = nx_bind_slot(data[i]);
        while (g_nx.map[j].save) j = (j + 1) & (g_nx.mapcap - 1);
        g_nx.map[j] = (struct nx_bind){ data[i], cd };
        bound++;
    }
    g_nx.ok[kind] = true;
    slog("custom data: %d %s, %d with custom data", size, nx_kind_name[kind], bound);
}
static void nx_free_load(void) {
    for (int k = 0; k < NX_KINDS; k++) { bm_free(g_nx.items[k]); g_nx.items[k] = NULL; g_nx.n[k] = g_nx.cap[k] = 0; g_nx.ok[k] = false; }
    bm_free(g_nx.cds); g_nx.cds = NULL; g_nx.ncd = g_nx.capcd = 0;
    bm_free(g_nx.map); g_nx.map = NULL; g_nx.mapcap = 0;
    g_nx.bound = false;
    g_nx.fake_v3 = g_nx.applied = g_nx.with_cd = g_nx.n_track = g_nx.n_anim = g_nx.n_njs = g_nx.n_lrot = g_nx.n_rot3 = g_nx.n_len = 0;
}
// Before the game parses a difficulty. True: this thread now owns g_nx and must call nx_end.
static bool nx_begin(void *json, bool v2) {
    uintptr_t self = (uintptr_t)scePthreadSelf();
    if (!__sync_bool_compare_and_swap(&g_nx.thread, 0, self)) { slog("custom data: a second level loads at the same time, left alone"); return false; }
    nx_free_load();
    if (g_nx_spawned) {  // a level was played since the table was filled: its entries are stale
        slog("custom data table: previous level had %u entries, %u lookups hit, %u not stored, %u addresses reused",
             g_nx_count, g_nx_hits, g_nx_full, g_nx_reused);
        memset(g_nx_tab, 0, NX_SLOTS * sizeof(*g_nx_tab));
        g_an_npts = g_an_nobjs = 0; g_an_named = g_an_splines = g_an_full = 0; g_pd_n = g_pd_defined = 0; g_en.n = g_en.other = g_en.geo = 0; g_nlid_over = 0; g_nkw = 0; g_nmat = 0; g_nbpm = 0;
        memset(g_ch_grad, 0, sizeof(g_ch_grad)); g_ch_grads = 0; g_ev_nids = 0; g_ch_one_top = 0; g_ch_id_logged = g_ch_fades_logged = 0; g_ch_ring_n = g_ch_laser_n = 0; g_ch_prop_reset = true;
        g_tk.n = g_tk.nev = g_tk.other = g_tk.dropped = g_tk.nparent = g_tk.nplayer = 0; tk_reset();
        g_nx_count = g_nx_hits = g_nx_full = g_nx_reused = g_nx_logged = g_nx_evlog = 0;
        g_ch_notes = g_ch_walls = 0; g_nx_wall_rot = 0; g_pf_logged = 0; g_nx_note_rot = 0;
        g_nx_spawned = false;
    }
    g_nx.v2 = v2;
    ev_free_file();
    {
        struct ev_entry *o = g_ev_orig.e, *k = g_ev_copy.e; struct ev_col *cl = g_ev_cols;
        memset(&g_ev_orig, 0, sizeof(g_ev_orig)); memset(&g_ev_copy, 0, sizeof(g_ev_copy)); g_ev_cols = NULL;
        bm_free(o); bm_free(k); bm_free(cl); g_ev_applied = g_ev_logged = 0;
    }
    mem_log("before the map text copy");
    char *text = nx_narrow(json);
    g_nx_why = ""; g_nx_where = NULL;
    bool ok = text && nx_parse_map(text, v2);
    if (!ok) slog("custom data: the difficulty file was not understood (%s%s), nothing applied; last element at %ld: %.90s",
                  text ? "parse" : "no memory for the text", g_nx_why, text && g_nx_where ? (long)(g_nx_where - text) : -1L,
                  text && g_nx_where ? g_nx_where : "");
    mem_log("after parsing, text still held");
    nx_narrow_free(text);
    if (!ok) { nx_free_load(); return true; }
    if (g_nx.ncd) {
        unsigned cap = 64;
        while (cap < (unsigned)g_nx.ncd * 2) cap *= 2;
        g_nx.map = bm_calloc(cap, sizeof(struct nx_bind));
        g_nx.mapcap = g_nx.map ? cap : 0;
    }
    if (g_an_nobjs) slog("Noodle animation: %u objects with a path animation, %u points; %u uses of named point definitions (%u names, %u defined); "
                         "%u spline points (Catmull-Rom; for rotations straight turning is used), %u points dropped for lack of memory", g_an_nobjs, g_an_npts, g_an_named, g_pd_n, g_pd_defined,
                         g_an_splines, g_an_full);
    if (g_tk.n || g_tk.nev || g_tk.other)
        slog("Noodle tracks: %u tracks, %u track events (of them %u AssignTrackParent, %u AssignPlayerToTrack); NOT SUPPORTED: %u other "
             "custom events (or events with no supported property), %u dropped", g_tk.n, g_tk.nev, g_tk.nparent, g_tk.nplayer,
             g_tk.other, g_tk.dropped);
    g_pf_auto = g_nx.n[NX_K_OBST] >= PF_AUTO_WALLS;
    g_pf_nohead = g_nx.n[NX_K_OBST] > 0 && g_pf_nghost == (unsigned)g_nx.n[NX_K_OBST];
    if (g_pf_nohead) slog("wall performance: all %d walls of this level cannot be touched, the head check is skipped", g_nx.n[NX_K_OBST]);
    g_pf_nghost = 0;
    if (g_pf_auto) slog("wall performance: %d walls in this level, walls end early behind the player", g_nx.n[NX_K_OBST]);
    slog("custom data: version %d file, %d notes %d bombs %d walls, %u with custom data", v2 ? 2 : 3, g_nx.n[NX_K_NOTE],
         g_nx.n[NX_K_BOMB], g_nx.n[NX_K_OBST], g_nx.with_cd);
    return true;
}
static void nx_end(void) {
    if (g_nx.with_cd || g_nx.fake_v3)
        slog("custom data: applied to %u objects. NOT SUPPORTED in this map: %u objects on tracks, %u with animation, %u with own "
             "speed or offset (done, see the movement line), %u with local rotation (done), %u with rotation off the vertical axis (done), %u walls with length (done), %u fake "
             "objects of a version 3 map (missing)", g_nx.applied, g_nx.n_track, g_nx.n_anim, g_nx.n_njs, g_nx.n_lrot,
             g_nx.n_rot3, g_nx.n_len, g_nx.fake_v3);
    nx_free_load();
    ev_free_file();
    g_nx.thread = 0;
}

// GetBeatmapDataFromSaveDataJson(string beatmapJson, string defaultLightshowJson, BeatmapDifficulty, float startBpm,
//     bool loadingForDesignatedEnvironment, IEnvironmentInfo, BeatmapLevelDataVersion, PlayerSpecificSettings,
//     IBeatmapLightEventConverter), static, the same list in both versions.
// VERIFIED: rdi json, rsi lightshow json, edx difficulty, xmm0 bpm, ecx bool, r8 environment, r9d version, two
//   arguments on the stack ([rbp+0x10], [rbp+0x18]); both functions test [json+0x10] (the length) and call
//   JsonUtility.FromJson 0xBABF80; two callers each (LoadBeatmapData and the lambda of the async variant), so the
//   functions are not inlined; the first 20 bytes are pushes and `cmp byte [rip+x], 0`, which detour relocates.
// ASSUMED: a third stack argument (the MethodInfo) may or may not exist; the hook passes one extra word on.
//   The thread: the converters run on the thread that called this function.
typedef void *(*NxJson_t)(void *json, void *lightshow, int difficulty, float bpm, int designated, void *env, int version,
                          void *settings, void *lights, void *mi);
static NxJson_t o_NxV3Json, o_NxV2Json;
// ---- Noodle Extensions, version 3: fake objects ----
// A version 3 map keeps its fake notes, bombs and walls in customData.fakeColorNotes, fakeBombNotes and
// fakeObstacles; the game's loader never sees them. Before the game reads the file, the text is rewritten: each
// fake array is merged into its normal array in beat order, and every merged element gets the mark `"fake":true`
// in its customData (the custom data parser turns that mark into the same flag as `_fake` of version 2).
// The emptied fake array is renamed so it is not counted as missing. Text outside these arrays is copied as it is
// (characters outside ASCII were already replaced by '?' in the narrow copy; they occur only in names).
struct fk_el { const char *p; int len; float beat; int order; bool fake; };
static int fk_cmp(const void *a, const void *b) {
    const struct fk_el *x = a, *y = b;
    if (x->beat != y->beat) return x->beat < y->beat ? -1 : 1;
    return x->order - y->order;
}
struct fk_buf { char *p; size_t n, cap; bool fail; };
static void fk_put(struct fk_buf *o, const char *s, size_t n) {
    if (o->fail) return;
    if (o->n + n + 1 > o->cap) {
        size_t cap = o->cap ? o->cap : 65536;
        while (cap < o->n + n + 1) cap *= 2;
        char *np = bm_realloc(o->p, cap);
        if (!np) { o->fail = true; return; }
        o->p = np; o->cap = cap;
    }
    memcpy(o->p + o->n, s, n); o->n += n; o->p[o->n] = 0;
}
// Collects the elements of one array (p at '['); returns the byte after the array or NULL.
static const char *fk_collect(const char *p, bool fake, struct fk_el **els, int *n, int *cap) {
    if (*p != '[') return NULL;
    struct nx_it it = { p + 1, false };
    while (nx_elem(&it)) {
        const char *start = it.p, *end = nx_skip(it.p);
        if (!end) return NULL;
        float beat = 0;
        if (*start == '{') {
            struct nx_it m = { start + 1, false };
            const char *k; int kl;
            while (nx_member(&m, &k, &kl)) {
                float f; bool has;
                if (nx_key(k, kl, "b")) { m.p = nx_num(m.p, &f, &has); if (has) beat = f; break; }
                m.p = nx_skip(m.p);
                if (!m.p) return NULL;
            }
        }
        if (*n == *cap) {
            *cap = *cap ? *cap * 2 : 1024;
            *els = bm_realloc(*els, (size_t)*cap * sizeof(**els));
            if (!*els) return NULL;
        }
        (*els)[*n] = (struct fk_el){ start, (int)(end - start), beat, *n, fake }; (*n)++;
        it.p = end;
    }
    return it.fail ? NULL : it.p;
}
static void fk_emit(struct fk_buf *o, const struct fk_el *e) {
    if (!e->fake || *e->p != '{') { fk_put(o, e->p, (size_t)e->len); return; }
    // find the customData object of this element
    struct nx_it m = { e->p + 1, false };
    const char *k; int kl, at = -1;
    while (nx_member(&m, &k, &kl)) {
        if (nx_key(k, kl, "customData") && *m.p == '{') { at = (int)(m.p - e->p) + 1; break; }
        m.p = nx_skip(m.p);
        if (!m.p) break;
    }
    if (at > 0) {
        fk_put(o, e->p, (size_t)at);
        const char *rest = jskip(e->p + at);
        const char *mark = *rest == '}' ? "\"fake\":true" : "\"fake\":true,";
        fk_put(o, mark, strlen(mark));
        fk_put(o, e->p + at, (size_t)(e->len - at));
    } else {
        const char *rest = jskip(e->p + 1);
        static const char mark[] = "{\"customData\":{\"fake\":true}";
        fk_put(o, mark, sizeof(mark) - 1);
        if (*rest != '}') fk_put(o, ",", 1);
        fk_put(o, e->p + 1, (size_t)(e->len - 1));
    }
}
// Returns a new text (malloc) or NULL when there is nothing to merge or the text is not understood.
enum { FK_N = 4 };
static char *fk_rewrite(const char *text, unsigned *merged) {
    static const char *const main_key[FK_N] = { "colorNotes", "bombNotes", "obstacles", "burstSliders" };
    static const char *const fake_key[FK_N] = { "fakeColorNotes", "fakeBombNotes", "fakeObstacles", "fakeBurstSliders" };
    const char *main_at[FK_N] = { 0 }, *main_end[FK_N] = { 0 }, *fake_at[FK_N] = { 0 }, *fake_name[FK_N] = { 0 };
    *merged = 0;
    if (!strstr(text, "\"fake")) return NULL;
    const char *p = jskip(text);
    if (*p != '{') return NULL;
    struct nx_it it = { p + 1, false };
    const char *k; int kl;
    while (nx_member(&it, &k, &kl)) {
        bool cd = nx_key(k, kl, "customData") && *it.p == '{';
        for (int i = 0; i < FK_N; i++) if (nx_key(k, kl, main_key[i]) && *it.p == '[') main_at[i] = it.p;
        if (cd) {
            struct nx_it c = { it.p + 1, false };
            const char *ck; int ckl;
            while (nx_member(&c, &ck, &ckl)) {
                for (int i = 0; i < FK_N; i++) if (nx_key(ck, ckl, fake_key[i]) && *c.p == '[') { fake_at[i] = c.p; fake_name[i] = ck; }
                c.p = nx_skip(c.p);
                if (!c.p) return NULL;
            }
            if (c.fail) return NULL;
            it.p = c.p;
        } else {
            const char *end = nx_skip(it.p);
            if (!end) return NULL;
            for (int i = 0; i < FK_N; i++) if (main_at[i] == it.p) main_end[i] = end;
            it.p = end;
        }
    }
    if (it.fail) return NULL;
    // the pieces to replace, in the order of the text
    struct { const char *from, *to; int kind; } cut[FK_N]; int ncut = 0;
    for (int i = 0; i < FK_N; i++) if (main_at[i] && main_end[i] && fake_at[i]) { cut[ncut].from = main_at[i]; cut[ncut].to = main_end[i]; cut[ncut].kind = i; ncut++; }
    if (!ncut) return NULL;
    for (int a = 0; a < ncut; a++) for (int b = a + 1; b < ncut; b++) if (cut[b].from < cut[a].from) { __typeof__(cut[0]) t = cut[a]; cut[a] = cut[b]; cut[b] = t; }
    struct fk_buf o = { 0 };
    const char *pos = text;
    for (int a = 0; a < ncut && !o.fail; a++) {
        int i = cut[a].kind, n = 0, cap = 0;
        struct fk_el *els = NULL;
        if (!fk_collect(main_at[i], false, &els, &n, &cap)) { bm_free(els); bm_free(o.p); return NULL; }
        int before = n;
        if (!fk_collect(fake_at[i], true, &els, &n, &cap)) { bm_free(els); bm_free(o.p); return NULL; }
        *merged += (unsigned)(n - before);
        qsort(els, (size_t)n, sizeof(*els), fk_cmp);
        fk_put(&o, pos, (size_t)(cut[a].from - pos));
        fk_put(&o, "[", 1);
        for (int e = 0; e < n; e++) { if (e) fk_put(&o, ",", 1); fk_emit(&o, &els[e]); }
        fk_put(&o, "]", 1);
        pos = cut[a].to;
        bm_free(els);
    }
    fk_put(&o, pos, strlen(pos));
    if (o.fail || !*merged) { bm_free(o.p); return NULL; }
    // rename the merged fake arrays in the copy: the same offsets shifted by what was inserted before them is not
    // known here, so the names are found again
    for (int i = 0; i < FK_N; i++) {
        if (!fake_name[i] || !(main_at[i] && main_end[i])) continue;
        char pat[32]; snprintf(pat, sizeof(pat), "\"%s\"", fake_key[i]);
        char *f = strstr(o.p, pat);
        if (f) f[1] = 'x';
    }
    return o.p;
}

// A version 3 file that leaves out some of its arrays crashes the game's loader (seen on the console with a file
// that had no bpmEvents, rotationEvents, waypoints, light event box groups and basicEventTypesWithKeywords; the same
// file with them loads). Map tools drop empty arrays, so the missing ones are put in as empty before the game reads
// the text. Returns a new text, or NULL when nothing is missing.
static char *v3_fill(const char *text, unsigned *added) {
    static const char *const keys[] = { "bpmEvents", "rotationEvents", "colorNotes", "bombNotes", "obstacles", "sliders", "burstSliders",
                                        "waypoints", "basicBeatmapEvents", "colorBoostBeatmapEvents", "lightColorEventBoxGroups",
                                        "lightRotationEventBoxGroups", "lightTranslationEventBoxGroups", "basicEventTypesWithKeywords" };
    enum { NKEYS = sizeof(keys) / sizeof(*keys) };
    bool have[NKEYS] = { false };
    *added = 0;
    const char *p = jskip(text);
    if (*p != '{') return NULL;
    struct nx_it it = { p + 1, false };
    const char *k; int kl;
    while (nx_member(&it, &k, &kl)) {
        for (unsigned i = 0; i < NKEYS; i++) if (nx_key(k, kl, keys[i])) have[i] = true;
        it.p = nx_skip(it.p);
        if (!it.p) return NULL;
    }
    if (it.fail) return NULL;
    unsigned missing = 0;
    for (unsigned i = 0; i < NKEYS; i++) if (!have[i]) missing++;
    if (!missing) return NULL;
    size_t len = strlen(p), at = 0;
    char *o = bm_alloc(len + 64 * NKEYS + 8);
    if (!o) return NULL;
    o[at++] = '{';
    for (unsigned i = 0; i < NKEYS; i++) {
        if (have[i]) continue;
        at += (size_t)snprintf(o + at, 64, i == NKEYS - 1 ? "\"%s\":{\"d\":[]}," : "\"%s\":[],", keys[i]);
    }
    const char *rest = jskip(p + 1);
    if (*rest == '}') at--;  // an empty object: no comma before its end
    memcpy(o + at, rest, strlen(rest) + 1);
    *added = missing;
    return o;
}
// Which mods this chart asks for: OrBeats writes "orbeatsMods" behind the version, at the start of the text. N: Noodle Extensions,
// M: Mapping Extensions, C: Chroma. False: none of them, or not one of our songs.
static bool nx_mods(void *json, int difficulty) {
    static const char key[] = "\"orbeatsMods\":\"";
    enum { NKEY = sizeof(key) - 1, NEAR = 80 };
    int n = json ? ME_I(json, NX_STR_LEN) : 0, at = 0, same = 0;
    const uint16_t *w = json ? (const uint16_t *)((char *)json + NX_STR_CHARS) : NULL;
    if (n > NEAR) n = NEAR;
    for (; at < n && same < NKEY; at++) same = w[at] == (uint8_t)key[same] ? same + 1 : w[at] == '"';
    memset(&g_fx, 0, sizeof(g_fx));
    g_fx.difficulty = difficulty;
    for (; same == NKEY && at < n && w[at] != '"'; at++) g_fx.noodle |= w[at] == 'N', g_fx.mapping |= w[at] == 'M', g_fx.chroma |= w[at] == 'C';
    snprintf(g_fx_level, sizeof(g_fx_level), "%s", g_cur_level);
    mods_refresh(difficulty);
    if (!g_muted) slog("%s, difficulty %d: Noodle Extensions %d, Mapping Extensions %d, Chroma %d", g_cur_level, difficulty, g_nx_noodle, g_me_on, g_nx_chroma);
    return !g_muted;
}
// The installer of a level's scene knows which level really starts. The chart that was read last can belong to another one.
typedef void (*GcInstall_t)(void *self, void *mi);
static GcInstall_t o_GcInstall;
static void hk_GcInstall(void *self, void *mi) {
    void *sd = self ? *(void **)((char *)self + GC_SETUP_DATA) : NULL;
    char id[sizeof(g_cur_level)] = "";
    bool own = sd && own_level(*(void **)((char *)sd + GCS_BEATMAP_KEY + BK_LEVELID), id, sizeof(id));  // BeatmapKey is a struct read in place
    memcpy(g_cur_level, own ? id : "", own ? sizeof(id) : 1);
    mods_refresh(sd ? ME_I(sd, GCS_BEATMAP_KEY + BK_DIFFICULTY) : -1);
    o_GcInstall(self, mi);
}
static void *hk_NxV3Json(void *json, void *lightshow, int difficulty, float bpm, int designated, void *env, int version,
                         void *settings, void *lights, void *mi) {
    if (!nx_mods(json, difficulty)) return o_NxV3Json(json, lightshow, difficulty, bpm, designated, env, version, settings, lights, mi);
    if (json) {
        char *text = nx_narrow(json), *cur = text, *out = NULL, *filled = NULL;
        unsigned merged = 0, added = 0;
        g_txt.keep = true;  // the rewrites read the whole text again
        // As on PC (FakeNotesJson of the mod, game 1.37.1 and later): the fake arrays are read whatever the
        // requirements say. Without the Noodle Extensions requirement their objects are ordinary objects.
        if (g_nx_noodle && text && (out = fk_rewrite(text, &merged))) cur = out;
        if (cur && (filled = v3_fill(cur, &added))) cur = filled;
        g_txt.keep = false;
        if (cur != text) {
            void *s = p_string_new(cur);
            if (s) {
                json = s;
                if (merged) slog("Noodle fake objects: %u merged into the normal arrays of the version 3 file (%u -> %u bytes)", merged,
                                 (unsigned)strlen(text), (unsigned)strlen(cur));
                if (added) slog("version 3 file: %u missing arrays put in as empty", added);
            }
        }
        bm_free(out); bm_free(filled); nx_narrow_free(text);
    }
    bool mine = nx_begin(json, false);
    void *r = o_NxV3Json(json, lightshow, difficulty, bpm, designated, env, version, settings, lights, mi);
    if (mine) nx_end();
    return r;
}
static void *hk_NxV2Json(void *json, void *lightshow, int difficulty, float bpm, int designated, void *env, int version,
                         void *settings, void *lights, void *mi) {
    if (!nx_mods(json, difficulty)) return o_NxV2Json(json, lightshow, difficulty, bpm, designated, env, version, settings, lights, mi);
    bool mine = nx_begin(json, true);
    void *r = o_NxV2Json(json, lightshow, difficulty, bpm, designated, env, version, settings, lights, mi);
    if (mine) nx_end();
    return r;
}

// GetBeatmapDataFromSaveData(BeatmapSaveData, LightshowSaveData, BeatmapDifficulty, float startBpm, bool,
//     EnvironmentKeywords, IEnvironmentLightGroups, PlayerSpecificSettings, IBeatmapLightEventConverter[, Stopwatch]).
// VERIFIED: one caller each (the JSON function above, at 0x9E7F78 and 0x9EE0C6), rdi is the save data; version 3
//   gets three stack arguments (the caller pushes settings, converter and 0); the first 20 bytes are pushes and
//   `sub rsp, imm32`; the list offsets are from dump.cs.
// ASSUMED: List<T> keeps _items at 0x10 and _size at 0x18; JsonUtility fills a list in the order of the file;
//   the hook passes four stack words on, which is at least as many as either function reads.
typedef void *(*NxSave_t)(void *save, void *lightshow, int difficulty, float bpm, int designated, void *keywords, void *groups,
                          void *s0, void *s1, void *s2, void *s3);
static NxSave_t o_NxV3Save, o_NxV2Save;
static bool nx_loading_here(void) { return g_nx.thread && g_nx.thread == (uintptr_t)scePthreadSelf(); }
// Version 3 notes and bombs. The game converts them inline (ColorNoteConverter.Convert and
// BombNoteConverter.Convert have no call sites, VERIFIED with xref), so no converter hook sees them. After the
// game built the BeatmapData, this walks all its items and matches each NoteData to a save data item by beat,
// kind, colour, line and layer. Notes with the same beat and the same values are interchangeable.
static void me_fix_note(void *note, int line, int layer, int dir, bool has_dir);
static void nx_converted(void *r, void *save);
static void *nx_field(void *obj, const char *name) {
    FieldInfo *f = obj ? p_class_get_field_from_name(p_object_get_class(obj), name) : NULL;
    return f ? *(void **)((char *)obj + p_field_get_offset(f)) : NULL;
}
static void nx_v3_notes(void *beatmap, void *save) {
    void *lists[2] = { *(void **)((char *)save + NX_V3_COLOR_NOTES), *(void **)((char *)save + NX_V3_BOMB_NOTES) };
    void **data[2] = { NULL, NULL }; int n[2] = { 0, 0 }; uint8_t *used[2] = { NULL, NULL };
    for (int k = 0; k < 2; k++) {
        void *arr = lists[k] ? *(void **)((char *)lists[k] + NX_LIST_ITEMS) : NULL;
        n[k] = arr ? ME_I(lists[k], NX_LIST_SIZE) : 0;
        data[k] = arr ? (void **)((char *)arr + NX_ARR_DATA) : NULL;
        used[k] = n[k] ? bm_calloc((size_t)n[k], 1) : NULL;
        if (n[k] && !used[k]) n[k] = 0;
    }
    void *head = nx_field(nx_field(nx_field(beatmap, "_allBeatmapData"), "_items"), "head");
    FieldInfo *fnext = head ? p_class_get_field_from_name(p_object_get_class(head), "next") : NULL;
    FieldInfo *fitem = head ? p_class_get_field_from_name(p_object_get_class(head), "item") : NULL;
    int matched = 0, missed = 0, guard = 0;
    if (head && fnext && fitem && (n[0] || n[1])) {
        size_t onext = p_field_get_offset(fnext), oitem = p_field_get_offset(fitem);
        void *node = head;
        do {
            void *it = *(void **)((char *)node + oitem);
            if (it && is_class(it, "NoteData", &g_k_note)) {
                int gt = ME_I(it, NX_ND_GAMEPLAY), k = gt == 1 ? 1 : gt == 0 || gt == 2 ? 0 : -1;  // 2: a note that became the head of a chain
                int best = -1;
                for (int i = 0; k >= 0 && i < n[k]; i++) {
                    void *sv = data[k][i];
                    if (used[k][i] || !sv || !nx_same_beat(ME_F(sv, NX_V3_BEAT), ME_F(it, NX_OBJ_BEAT))) continue;
                    if (k == 0 && ME_I(sv, NX_V3N_COLOR) != ME_I(it, ND_COLOR)) continue;  // c: 0 = saber A, 1 = saber B
                    if (best < 0) best = i;
                    if (ME_I(sv, k ? NX_V3B_X : NX_V3N_X) == ME_I(it, ND_LINE) && ME_I(sv, k ? NX_V3B_Y : NX_V3N_Y) == ME_I(it, ND_LAYER)) { best = i; break; }
                }
                if (best >= 0) {
                    void *sv = data[k][best];
                    used[k][best] = 1; matched++;
                    me_fix_note(it, ME_I(sv, k ? NX_V3B_X : NX_V3N_X), ME_I(sv, k ? NX_V3B_Y : NX_V3N_Y), k == 0 ? ME_I(sv, NX_V3N_DIR) : 0, k == 0);
                    nx_converted(it, sv);
                } else if (k >= 0) missed++;
            }
            node = *(void **)((char *)node + onext);
        } while (node && node != head && ++guard < 4000000);
    }
    slog("custom data: version 3 notes and bombs: %d matched to the file, %d not matched (file has %d + %d)%s", matched, missed,
         n[0], n[1], head && fnext && fitem ? "" : " (item list of the game NOT FOUND)");
    bm_free(used[0]); bm_free(used[1]);
}
// Light events with a colour: the game's event objects are found in the finished beatmap. For each basic event
// type the game keeps the order of the file, so the events of one type are paired in order; the value must be
// equal, and when the map has no tempo changes the time must fit too (the game may add events of its own).
static Il2CppClass *g_k_bev;
static const struct ev_col *ev_get_in(const struct ev_tab *t, void *ev) {
    struct ev_entry *tab = t->e; unsigned cap = t->cap;
    if (!tab || !cap) return NULL;
    for (unsigned i = (unsigned)(((uintptr_t)ev >> 4) * 2654435761u) & (cap - 1), n = 0; n < cap; i = (i + 1) & (cap - 1), n++) {
        if (tab[i].key == ev) {
            const struct ev_col *k = tab[i].c;
            return k && k->type == ME_I(ev, BEV_TYPE) && k->value == ME_I(ev, BEV_VALUE) && k->time == ME_F(ev, BDI_TIME) ? k : NULL;
        }
        if (!tab[i].key) return NULL;
    }
    return NULL;
}
// An entry counts only while the object still is that event (the game copies the events for each run of a level and
// frees the copies, so an address can come back as another event).
static const struct ev_col *ev_get(void *ev) {
    if (!ev || g_muted) return NULL;
    const struct ev_col *k = ev_get_in(&g_ev_copy, ev);
    return k ? k : ev_get_in(&g_ev_orig, ev);
}
static bool ev_put(struct ev_tab *t, void *ev, const struct ev_col *k) {
    struct ev_entry *tab = t->e; unsigned cap = t->cap;
    if (!tab || !cap) return false;
    for (unsigned i = (unsigned)(((uintptr_t)ev >> 4) * 2654435761u) & (cap - 1), n = 0; n < cap; i = (i + 1) & (cap - 1), n++) {
        if (tab[i].key && tab[i].key != ev) continue;
        if (!tab[i].key) { if (t->count >= cap / 2) return false; t->count++; }
        tab[i].c = k; tab[i].key = ev;
        return true;
    }
    return false;
}
// BasicBeatmapEventData.GetCopy(): the copy keeps the colour. The copies of one run of a level are made in one go;
// when a new go starts, the table of the copies is emptied, so it never fills up over many runs.
// VERIFIED: virtual slot 6, RVA 0x351980; the first 16 bytes are pushes, `sub rsp` and `cmp byte [rip+x], 0`.
typedef void *(*EvCopy_t)(void *self, void *mi);
static EvCopy_t o_EvCopy;
static unsigned g_ev_copies, g_ev_lost, g_ev_rounds;
static uint64_t g_ev_last_copy;
static void *hk_EvCopy(void *self, void *mi) {
    void *r = o_EvCopy(self, mi);
    const struct ev_col *k = r && g_ev_orig.e ? ev_get(self) : NULL;
    if (k) {
        uint64_t now = sceKernelGetProcessTime();
        if (now - g_ev_last_copy > 1500000 && g_ev_copy.e && g_ev_copy.count) {
            memset(g_ev_copy.e, 0, (size_t)g_ev_copy.cap * sizeof(struct ev_entry));
            g_ev_copy.count = 0; g_ev_copies = 0; g_ev_rounds++;
        }
        g_ev_last_copy = now;
        if (ev_put(&g_ev_copy, r, k)) g_ev_copies++; else g_ev_lost++;
    }
    return r;
}
// The game puts "lights on" events (types 0 and 4, value 1) at time 0 into every map. On PC (1.44.1, pictures of
// maps with and without light events) these groups are dark until the map lights them. Same here: the game's events
// at time 0 that the file does not have are turned into "off".
static void ev_drop_defaults(void *beatmap) {
    bool in_file[2] = { false, false };
    for (int i = 0; i < g_evf.n && g_evf.items[i].beat < 0.0005f; i++)
        if (g_evf.items[i].value == 1 && (g_evf.items[i].type == 0 || g_evf.items[i].type == 4)) in_file[g_evf.items[i].type == 4] = true;
    void *head = nx_field(nx_field(nx_field(beatmap, "_allBeatmapData"), "_items"), "head");
    FieldInfo *fnext = head ? p_class_get_field_from_name(p_object_get_class(head), "next") : NULL;
    FieldInfo *fitem = head ? p_class_get_field_from_name(p_object_get_class(head), "item") : NULL;
    if (!head || !fnext || !fitem) return;
    size_t onext = p_field_get_offset(fnext), oitem = p_field_get_offset(fitem);
    void *node = head; int guard = 0, off = 0;
    do {
        void *it = *(void **)((char *)node + oitem);
        if (it && ME_F(it, BDI_TIME) > 0.0005f) break;  // the list is in time order
        if (it && is_class(it, "BasicBeatmapEventData", &g_k_bev)) {
            int type = ME_I(it, BEV_TYPE);
            if ((type == 0 || type == 4) && ME_I(it, BEV_VALUE) == 1 && !in_file[type == 4]) { ME_I(it, BEV_VALUE) = 0; off++; }
        }
        node = *(void **)((char *)node + onext);
    } while (node && node != head && ++guard < 4096);
    if (off) slog("lights: %d default \"on\" events of the game at time 0 turned off (the file has %d light events)", off, g_evf.n);
}
static void ev_match(void *beatmap, float bpm) {
    g_tk.bpm = bpm;
    bpm_finish(bpm);
    ev_drop_defaults(beatmap);
    if (g_nbpm) slog("tempo: %d changes in the map (first at beat %.2f to %.1f); custom events follow them", g_nbpm, g_bpm[0].beat, g_bpm[0].bpm);
    if (!g_evf.coloured || !g_evf.items) return;
    bool sorted = true;
    for (int i = 1; i < g_evf.n; i++) if (g_evf.items[i].beat < g_evf.items[i - 1].beat) { sorted = false; break; }
    if (!sorted) { slog("Chroma lights: the events of the file are not in time order, colours not applied"); return; }
    unsigned cap = 64;
    while (cap < g_evf.coloured * 2) cap *= 2;
    struct ev_entry *tab = bm_calloc(cap, sizeof(*tab)), *copies = bm_calloc(cap * 2, sizeof(*tab));
    struct ev_col *cols = bm_calloc(g_evf.coloured, sizeof(*cols));
    if (!tab || !copies || !cols) {
        slog("Chroma lights: no memory for %u coloured events, colours not applied", g_evf.coloured);
        bm_free(tab); bm_free(copies); bm_free(cols); return;
    }
    unsigned ncol = 0;
    g_ev_copies = g_ev_lost = g_ev_rounds = 0;
    g_ev_cols = cols;
    g_ev_copy.count = 0; g_ev_copy.cap = cap * 2; g_ev_copy.e = copies;
    g_ev_orig.count = 0; g_ev_orig.cap = cap; g_ev_orig.e = tab;
    enum { TYPES = 64 };
    int cur[TYPES]; memset(cur, 0, sizeof(cur));
    bool timed = g_evf.bpm_events == 0 && bpm > 1;
    void *head = nx_field(nx_field(nx_field(beatmap, "_allBeatmapData"), "_items"), "head");
    FieldInfo *fnext = head ? p_class_get_field_from_name(p_object_get_class(head), "next") : NULL;
    FieldInfo *fitem = head ? p_class_get_field_from_name(p_object_get_class(head), "item") : NULL;
    unsigned paired = 0, coloured = 0, extra = 0; int guard = 0;
    if (head && fnext && fitem) {
        size_t onext = p_field_get_offset(fnext), oitem = p_field_get_offset(fitem);
        void *node = head;
        do {
            void *it = *(void **)((char *)node + oitem);
            if (it && is_class(it, "BasicBeatmapEventData", &g_k_bev)) {
                int type = ME_I(it, BEV_TYPE), value = ME_I(it, BEV_VALUE);
                float time = ME_F(it, BDI_TIME);
                if (type >= 0 && type < TYPES) {
                    int j = cur[type];
                    while (j < g_evf.n && g_evf.items[j].type != type) j++;
                    const struct ev_item *f = j < g_evf.n ? &g_evf.items[j] : NULL;
                    float dt = f && timed ? f->beat * 60.0f / bpm - time : 0;
                    if (f && f->value == value && dt > -0.03f && dt < 0.03f) {
                        cur[type] = j + 1; paired++;
                        if (f->has) {
                            if (ncol < g_evf.coloured) {
                                struct ev_col *k = &cols[ncol++];
                                memcpy(k->col, f->col, 16); k->time = time; k->type = type; k->value = value; k->g = f->g;
                                k->id_first = f->id_first; k->id_count = f->id_count; k->own_col = f->own_col; k->x = f->x; k->prop = f->prop;
                                if (ev_put(&g_ev_orig, it, k)) coloured++;
                            }
                        }
                    } else { cur[type] = j; extra++; }  // an event of the game without a partner in the file
                }
            }
            node = *(void **)((char *)node + onext);
        } while (node && node != head && ++guard < 4000000);
    }
    slog("Chroma lights: %u of %u coloured events of the file bound (%u events paired, %u of the game unpaired, time check %s); "
         "%u with light ids (done, by the environment's table), %u with prop ids (done), %u gradients (done)", coloured, g_evf.coloured, paired, extra,
         timed ? "on" : "off", g_evf.light_id, g_evf.prop_id, g_evf.gradient);
}

// LightSwitchEventEffect.HandleColorChangeBeatmapEvent(BasicBeatmapEventData): the original sets up the light with the
// colours of the scheme; then the colour of the event replaces red, green and blue in what the original prepared
// (the tween's from and to values and the stored boost alternatives), and the alpha values are scaled.
// VERIFIED in the disassembly: the tween is at [this+0x90], its from value at +0x48 and to value at +0x58 (the
//   "on" branch writes the same colour to both); alternatives at this+0x98 and this+0xA8; the first 20 bytes are
//   pushes, `and rsp` and `sub rsp`; 0 direct call sites (a delegate).
// DIFFERENT from the PC mod: a fade towards the next event keeps this event's colour; light ids and gradients are
//   not done.
typedef void (*ChLight_t)(void *self, void *ev, void *mi);
static ChLight_t o_ChLight;
// Running gradients, one per light effect at most. A new event for the same effect ends its gradient (as in the mod).
static void ch_light_set(void *self, const float *rgba, float base_a) {
    void *tween = *(void **)((char *)self + CH_LSE_TWEEN);
    float *cols[4] = { tween ? (float *)((char *)tween + TW_FROM) : NULL, tween ? (float *)((char *)tween + TW_TO) : NULL,
                       (float *)((char *)self + CH_LSE_ALT_FROM), (float *)((char *)self + CH_LSE_ALT_TO) };  // the tween's fromValue and toValue: generic class: stays fixed
    for (int i = 0; i < 4; i++) if (cols[i]) { memcpy(cols[i], rgba, 12); if (base_a >= 0) cols[i][3] = base_a * rgba[3]; else cols[i][3] *= rgba[3]; }
    static const MethodInfo *m_set;
    if (!m_set) m_set = p_class_get_method_from_name(p_object_get_class(self), "SetColor", 1);
    if (m_set && cols[0]) { float now[4]; memcpy(now, cols[0], 16); void *a[1] = { now }; invoke("LightSwitchEventEffect.SetColor", m_set, self, a); }
}
// Once per frame.
static void ch_grad_frame(void) {
    for (int i = 0; i < 32; i++) {
        struct ch_grad *g = &g_ch_grad[i];
        if (!g->self) continue;
        if (g_song_time < g->t0 - 0.1f) { g->self = NULL; continue; }  // the song started again
        float dur = g->g.beats * 60.0f / (g_tk.bpm > 0 ? g_tk.bpm : 120), f = dur > 0 ? (g_song_time - g->t0) / dur : 1;
        bool end = f >= 1;
        f = an_ease(g->g.ease, f < 0 ? 0 : f > 1 ? 1 : f);
        float col[4];
        for (int k = 0; k < 4; k++) col[k] = g->g.from[k] + (g->g.to[k] - g->g.from[k]) * f;
        ch_light_set(g->self, col, g->base_a);
        if (end) g->self = NULL;
    }
}
// ---- Chroma light ids: one event for single lights of a group ----
// The game keeps the lights of a group in LightWithIdManager._lights[group id] (a List); the mod addresses one light
// by an id from a table per environment. An event with light ids is not given to the game: the chosen lights are set
// here, with own fades, because the game's fade works on the whole group.
// The id is translated by the mod's table of the running environment (lightid_tables.h; the environment is the name
// of the scene that holds the "Environment" object). An id the table does not have, and every id in an environment
// without a table, is taken as the n-th light of the list, counted from 1.
// ASSUMED: the game on the console registers the lights of a group in the same order as the PC game the tables
//   were made with (the group sizes fit: 66 ring lights against table indexes 6..65); fade lasts 1.5 s and flash 0.6 s as in the game; ILightWithId.ColorWasSet is found
//   by name on the light's class.
// NOT DONE: `_propID` (lights grouped by position), the float value of the event.
#include "lightid_tables.h"
static struct { char level[96], env[64]; const struct lid_row *row[16]; unsigned logged; } g_lid;
static void lid_setup(void) {
    if (!strcmp(g_lid.level, g_cur_level)) return;
    snprintf(g_lid.level, sizeof(g_lid.level), "%s", g_cur_level);
    memset(g_lid.row, 0, sizeof(g_lid.row)); g_lid.env[0] = 0; g_lid.logged = 0;
    static const MethodInfo *m_find;
    if (!m_find) { Il2CppClass *k = find_class_any("UnityEngine.GameObject"); m_find = k ? p_class_get_method_from_name(k, "Find", 1) : NULL; }
    void *a[1] = { p_string_new("Environment") };
    void *go = m_find ? invoke("GameObject.Find", m_find, NULL, a) : NULL;
    Il2CppObject *sc = go ? call0(go, "get_scene") : NULL;
    const MethodInfo *m_name = sc ? p_class_get_method_from_name(p_object_get_class(sc), "get_name", 0) : NULL;
    if (m_name) str_to_utf8(invoke("Scene.get_name", m_name, (char *)sc + 0x10, NULL), g_lid.env, sizeof(g_lid.env));  // a struct: unboxed
    unsigned found = 0;
    for (unsigned i = 0; i < sizeof(g_lid_rows) / sizeof(g_lid_rows[0]); i++)
        if (!strcmp(g_lid_rows[i].env, g_lid.env) && g_lid_rows[i].group < 16) { g_lid.row[g_lid_rows[i].group] = &g_lid_rows[i]; found++; }
    slog("Chroma light ids: environment \"%s\", %u groups have a table%s", g_lid.env, found, found ? "" : " (ids are counted in the list's order)");
}
static int lid_index(int group, int id) {
    lid_setup();
    const struct lid_row *r = group >= 0 && group < 16 ? g_lid.row[group] : NULL;
    int idx = r && id >= 1 && id <= r->n ? r->map[id - 1] : -1;
    if (g_lid.logged < 6) { g_lid.logged++; slog("Chroma light ids: group %d id %d -> light %d of the list%s", group, id, idx >= 0 ? idx : id - 1, idx >= 0 ? " (table)" : " (no table entry)"); }
    return idx >= 0 ? idx : id - 1;
}
enum { CH_ONE = 1024 };
struct ch_one { void *light; float from[4], to[4], t0, dur; };
static struct ch_one g_ch_one[CH_ONE];
static unsigned g_ch_id_events, g_ch_id_missing;
static void ch_one_send(void *light, const float *rgba) {
    static Il2CppClass *k_last; static const MethodInfo *m_last;
    Il2CppClass *k = p_object_get_class(light);
    if (k != k_last) { k_last = k; m_last = p_class_get_method_from_name(k, "ColorWasSet", 1); }
    if (!m_last) { g_ch_id_missing++; return; }
    float col[4]; memcpy(col, rgba, 16);
    void *a[1] = { col };
    invoke("ILightWithId.ColorWasSet", m_last, light, a);
}
static void ch_one_frame(void) {
    int top = 0;
    for (int i = 0; i < g_ch_one_top; i++) {
        struct ch_one *o = &g_ch_one[i];
        if (!o->light) continue;
        if (g_song_time < o->t0 - 0.1f) { o->light = NULL; continue; }  // the song started again: the light is gone
        float f = o->dur > 0 ? (g_song_time - o->t0) / o->dur : 1, col[4];
        if (f > 1) f = 1;
        for (int k = 0; k < 4; k++) col[k] = o->from[k] + (o->to[k] - o->from[k]) * f;
        ch_one_send(o->light, col);
        if (f >= 1) {
            if (g_ch_fades_logged++ < 4) slog("Chroma light ids: fade of one light ended at %.2f s (started %.2f s), final alpha %.2f", g_song_time, o->t0, col[3]);
            o->light = NULL;
        } else top = i + 1;
    }
    g_ch_one_top = top;
}
static void ch_one_set(void *light, const float *from, const float *to, float dur) {
    int slot = -1;
    for (int i = 0; i < g_ch_one_top; i++) {
        if (g_ch_one[i].light == light) { slot = i; break; }
        if (slot < 0 && !g_ch_one[i].light) slot = i;
    }
    if (dur <= 0) { if (slot >= 0 && g_ch_one[slot].light == light) g_ch_one[slot].light = NULL; ch_one_send(light, to); return; }
    if (slot < 0) { if (g_ch_one_top == CH_ONE) { ch_one_send(light, to); return; } slot = g_ch_one_top; }
    if (slot >= g_ch_one_top) g_ch_one_top = slot + 1;
    struct ch_one *o = &g_ch_one[slot];
    o->light = light; memcpy(o->from, from, 16); memcpy(o->to, to, 16); o->t0 = g_song_time; o->dur = dur;
    ch_one_send(light, from);
}
static void ch_so_color(void *so, float *out) {
    Il2CppObject *b = so ? call0(so, "get_color") : NULL;
    if (b) memcpy(out, (char *)b + 0x10, 16); else { out[0] = out[1] = out[2] = 1; out[3] = 0.75f; }
}
// `_propID` (legacy): the lights of a group in sets, one set per ring for lights that sit on a ring, else one set per
// distance along the track. The mod numbers ring sets by the ring's place in the ring manager.
// ASSUMED: ring order = order of making (instance id, as for the environment paths); a set for lights off the rings
//   is keyed by z rounded to a metre, in the order first met.
enum { CH_PROP_LIGHTS = 512, CH_PROP_GROUPS = 8 };
static struct { void *list; int count, sets; uint8_t set[CH_PROP_LIGHTS]; } g_ch_prop[CH_PROP_GROUPS];
static void *ch_light_transform(void *light) {
    static Il2CppClass *k_last; static const MethodInfo *m_last;
    Il2CppClass *k = p_object_get_class(light);
    if (k != k_last) { k_last = k; m_last = p_class_get_method_from_name(k, "get_transform", 0); }
    if (m_last) return invoke("get_transform", m_last, light, NULL);
    void *parent = *(void **)((char *)light + CH_LWI_PARENT);  // LightWithIds.LightWithId._parentLightWithIds
    return parent ? call0(parent, "get_transform") : NULL;
}
static const uint8_t *ch_prop_sets(void *list, void *items, int count, int *sets) {
    int slot = -1;
    if (g_ch_prop_reset) { g_ch_prop_reset = false; memset(g_ch_prop, 0, sizeof(g_ch_prop)); }
    for (int i = 0; i < CH_PROP_GROUPS; i++) {
        if (g_ch_prop[i].list == list && g_ch_prop[i].count == count) { *sets = g_ch_prop[i].sets; return g_ch_prop[i].set; }
        if (slot < 0 && !g_ch_prop[i].list) slot = i;
    }
    if (slot < 0) slot = 0;
    if (count > CH_PROP_LIGHTS) count = CH_PROP_LIGHTS;
    struct { void *ring; int32_t id; int z; bool is_ring; } key[CH_PROP_LIGHTS]; int nkey = 0;
    static int16_t of[CH_PROP_LIGHTS];
    for (int i = 0; i < count; i++) {
        void *light = ((void **)((char *)items + 0x20))[i], *t = light ? ch_light_transform(light) : NULL, *ring = NULL;
        int z = 0; char nm[64];
        for (void *p = t; p && !ring; p = call0(p, "get_parent")) { obj_name(p, nm, sizeof(nm)); if (strstr(nm, "TrackLaneRing")) ring = p; }
        if (!ring && t) { Il2CppObject *pos = call0(t, "get_position"); if (pos) z = (int)lroundf(*(float *)((char *)pos + 0x18)); }
        int k = 0;
        for (; k < nkey; k++) if (ring ? key[k].ring == ring : (!key[k].is_ring && key[k].z == z)) break;
        if (k == nkey) {
            Il2CppObject *id = ring ? call0(ring, "GetInstanceID") : NULL;
            key[nkey].ring = ring; key[nkey].is_ring = ring != NULL; key[nkey].z = z; key[nkey].id = id ? *(int32_t *)((char *)id + 0x10) : 0;
            nkey++;
        }
        of[i] = (int16_t)k;
    }
    // ring sets first, in the order the rings were made; then the others in the order met
    uint8_t order[CH_PROP_LIGHTS]; int rank = 0;
    for (int k = 0; k < nkey; k++) {
        if (!key[k].is_ring) continue;
        int r = 0;
        for (int j = 0; j < nkey; j++) if (key[j].is_ring && key[j].id > key[k].id) r++;
        order[k] = (uint8_t)r; rank++;
    }
    for (int k = 0; k < nkey; k++) if (!key[k].is_ring) order[k] = (uint8_t)(rank++ < 255 ? rank - 1 : 255);
    for (int i = 0; i < count; i++) g_ch_prop[slot].set[i] = order[of[i]];
    g_ch_prop[slot].list = list; g_ch_prop[slot].count = count; g_ch_prop[slot].sets = nkey;
    int on_rings = 0;
    for (int k = 0; k < nkey; k++) if (key[k].is_ring) on_rings++;
    slog("Chroma prop ids: a group of %d lights makes %d sets (%d of them rings)", count, nkey, on_rings);
    *sets = nkey;
    return g_ch_prop[slot].set;
}
static void ch_one_apply(void *light, int kind, const float *dark, const float *normal, const float *high) {
    if (kind == 0) ch_one_set(light, dark, dark, 0);
    else if (kind == 2) ch_one_set(light, high, normal, 0.6f);
    else if (kind == 3) ch_one_set(light, high, dark, 1.5f);
    else ch_one_set(light, normal, normal, 0);
}
static void ch_light_ids(void *self, const struct ev_col *e) {
    void *mgr = *(void **)((char *)self + CH_LSE_MANAGER);
    void *arr = mgr ? *(void **)((char *)mgr + CH_LWM_LIGHTS) : NULL;
    int group = ME_I(self, CH_LSE_LIGHTS_ID), ngroups = arr ? ME_I(arr, 0x18) : 0;
    void *list = arr && group >= 0 && group < ngroups ? ((void **)((char *)arr + 0x20))[group] : NULL;
    void *items = list ? *(void **)((char *)list + 0x10) : NULL;
    int count = list && items ? ME_I(list, 0x18) : 0;
    int v = e->value, kind = v <= 0 ? 0 : (v - 1) % 4 + 1;  // 0 off, 1 on, 2 flash, 3 fade, 4 transition
    float normal[4], high[4], off = ME_F(self, CH_LSE_OFF_INTENSITY);
    if (e->own_col) { memcpy(normal, e->col, 16); memcpy(high, e->col, 16); high[3] *= 1.2f; }
    else if (v >= 9) { normal[0] = normal[1] = normal[2] = 1; normal[3] = 0.75f; memcpy(high, normal, 16); high[3] = 1; }
    else {
        // VERIFIED on the console (the game's own tween for plain events): values 1-4 take _lightColor0 (0x20),
        // values 5-8 take _lightColor1 (0x28).
        int boost = *(uint8_t *)((char *)self + CH_LSE_BOOST) ? 2 : 0, one = v >= 5 && v <= 8 ? 1 : 0;
        const int32_t lc[4] = { CH_LSE_LIGHT0, CH_LSE_LIGHT1, CH_LSE_LIGHT0_BOOST, CH_LSE_LIGHT1_BOOST }, hc[4] = { CH_LSE_HIGH0, CH_LSE_HIGH1, CH_LSE_HIGH0_BOOST, CH_LSE_HIGH1_BOOST };
        ch_so_color(*(void **)((char *)self + lc[boost + one]), normal);
        ch_so_color(*(void **)((char *)self + hc[boost + one]), high);
    }
    float dark[4] = { normal[0], normal[1], normal[2], kind == 0 ? off * normal[3] : 0 };
    if (kind == 0) dark[3] = off;
    unsigned done = 0;
    int nsets = 0;
    const uint8_t *sets = e->prop && count > 0 ? ch_prop_sets(list, items, count, &nsets) : NULL;
    unsigned rounds = e->prop ? (unsigned)(count > CH_PROP_LIGHTS ? CH_PROP_LIGHTS : count) : e->id_count;
    for (unsigned i = 0; i < rounds; i++) {
        int idx; void *forced = NULL;
        if (e->prop) {  // every light whose set is named by the event
            bool hit = false;
            for (unsigned j = 0; j < e->id_count && e->id_first + j < g_ev_nids && !hit; j++) hit = g_ev_ids[e->id_first + j] == sets[i];
            if (!hit) continue;
            idx = (int)i;
        } else {
            if (e->id_first + i >= g_ev_nids) break;
            idx = lid_index(group, (int)g_ev_ids[e->id_first + i]);
            for (unsigned o = 0; o < g_nlid_over; o++) {  // every light a component entry gave this id; the last one goes on below
                if (g_lid_over[o].group != group || g_lid_over[o].id != (int)g_ev_ids[e->id_first + i]) continue;
                if (forced) { ch_one_apply(forced, kind, dark, normal, high); done++; }
                forced = g_lid_over[o].light;
            }
        }
        if (!forced && (idx < 0 || idx >= count)) continue;
        void *light = forced ? forced : ((void **)((char *)items + 0x20))[idx];
        if (!light) continue;
        ch_one_apply(light, kind, dark, normal, high);
        done++;
    }
    g_ch_id_events++;
    if (g_ch_id_logged++ < 6) slog("Chroma light %s: event type %d value %d, group %d has %d lights, %u ids in the event, %u lights set, "
                                   "colour %.2f %.2f %.2f %.2f (%s)", e->prop ? "prop ids" : "ids", e->type, e->value, group, count, e->id_count, done, normal[0],
                                   normal[1], normal[2], normal[3], e->own_col ? "from the map" : "of the game");
}
// ---- Chroma: ring rotation and laser extras ----
// Rings (the mod's TriggerRotation): an event with extras is not given to the game; the rotation is started here
// with the game's own values where the map gives none.
// ASSUMED: `_direction` 1 turns the opposite way to 0 (sign as in the mod: 1 -> clockwise = negative angle);
//   a spawner whose own rotation is 45 degrees or less is the "big rings" one for `_nameFilter` and `_counterSpin`.
// NOT DONE: the game's random step when the map gives no `_step` uses its largest value.
typedef void (*ChRing_t)(void *self, void *ev, void *mi);
static ChRing_t o_ChRing, o_ChLaser;
static void hk_ChRing(void *self, void *ev, void *mi) {
    const struct ev_col *e = self ? ev_get(ev) : NULL;
    void *fx = e && e->x.f ? *(void **)((char *)self + CH_RING_EFFECT) : NULL;
    if (!fx) { o_ChRing(self, ev, mi); return; }
    const struct ev_extra *x = &e->x;
    float rot = ME_F(self, CH_RING_ROTATION), step = ME_F(self, CH_RING_STEP), speed = ME_F(self, CH_RING_SPEED); int prop = ME_I(self, CH_RING_PROP);
    bool big = rot <= 45.0f;
    if (((x->f & XR_FILTER_BIG) && !big) || ((x->f & XR_FILTER_SMALL) && big)) return;
    if (x->f & XR_ROT) rot = x->rot;
    if (x->f & XR_STEP) step = x->step;
    if (x->f & XR_PROP) prop = (int)x->prop;
    if (x->f & XR_SPEED) speed = x->speed;
    if (x->f & XR_STEPM) step *= x->stepm;
    if (x->f & XR_PROPM) prop = (int)(prop * x->propm);
    if (x->f & XR_SPEEDM) speed *= x->speedm;
    static unsigned flip;
    bool right = (x->f & XR_DIR) ? x->dir == 1 : (flip++ & 1);
    if ((x->f & XR_COUNTER) && big) right = !right;
    if (x->f & XR_RESET) { right = false; rot = ME_F(self, CH_RING_ROTATION); step = 0; prop = 50; speed = 50; }  // as in the mod: all rings line up fast
    float (*first)(void *, const MethodInfo *) = AT(T[T_X_RING_FIRST].rva);                       // GetFirstRingDestinationRotationAngle
    void (*add)(void *, float, float, int, float, const MethodInfo *) = AT(T[T_X_RING_ADD].rva);  // AddRingRotationEffect
    float dest = first(fx, NULL) + rot * (right ? -1.0f : 1.0f);
    add(fx, dest, step, prop, speed, NULL);
    if (g_ch_ring_n++ < 6) slog("Chroma rings: %s rings turn to %.1f degrees, step %.2f, propagation %d, speed %.2f (flags 0x%x)", big ? "big" : "small",
                                dest, step, prop, speed, x->f);
}
// Lasers (types 12 and 13): `_lockPosition` keeps the laser where it is, `_preciseSpeed` gives the speed as a
// fraction, `_direction` the sense. The game's handler runs first; its result is corrected.
// ASSUMED: speed = value * 20 degrees per second as in the PC game; `_direction` 1 = positive speed.
static void hk_ChLaser(void *self, void *ev, void *mi) {
    const struct ev_col *e = self ? ev_get(ev) : NULL;
    if (!e || !e->x.f) { o_ChLaser(self, ev, mi); return; }
    void *tr = *(void **)((char *)self + CH_LASER_TRANSFORM);
    float keep[4]; bool kept = false;
    if ((e->x.f & XR_LOCK) && tr) {
        Il2CppObject *q = call0(tr, "get_localRotation");
        if (q) { memcpy(keep, (char *)q + 0x10, 16); kept = true; }
    }
    o_ChLaser(self, ev, mi);
    if (kept) {
        static const MethodInfo *m_set;
        if (!m_set) m_set = p_class_get_method_from_name(p_object_get_class(tr), "set_localRotation", 1);
        void *a[1] = { keep };
        if (m_set) invoke("Transform.set_localRotation", m_set, tr, a);
    }
    float speed = ME_F(self, CH_LASER_SPEED);
    if (e->value != 0) {
        // the game's speed for this value gives the degrees per unit (20 times the effect's own multiplier)
        float abs_speed = speed < 0 ? -speed : speed, unit = abs_speed / (float)e->value;
        float mag = (e->x.f & XR_PRECISE) ? e->x.precise * unit : abs_speed;
        float sign = (e->x.f & XR_DIR) ? (e->x.dir == 1 ? 1.0f : -1.0f) : (speed < 0 ? -1.0f : 1.0f);
        ME_F(self, CH_LASER_SPEED) = mag * sign;
    }
    if (g_ch_laser_n++ < 6) slog("Chroma laser: event type %d value %d, speed %.1f -> %.1f degrees per second%s (flags 0x%x)", e->type, e->value,
                                 speed, ME_F(self, CH_LASER_SPEED), kept ? ", position kept" : "", e->x.f);
}
static void hk_ChLight(void *self, void *ev, void *mi) {
    const struct ev_col *e = self ? ev_get(ev) : NULL;
    if (e && e->id_count) { ch_light_ids(self, e); return; }
    o_ChLight(self, ev, mi);
    if (!self) return;
    for (int i = 0; i < 32; i++) if (g_ch_grad[i].self == self) g_ch_grad[i].self = NULL;
    void *tween = *(void **)((char *)self + CH_LSE_TWEEN);
    if (!e || !e->own_col) {
        static unsigned plain;
        if (g_ev_orig.e && tween && plain++ < 24) {
            const float *f = (const float *)((char *)tween + TW_FROM), *t = (const float *)((char *)tween + TW_TO);
            slog("light without own colour at %.2f s: event value %d, game colour %.2f %.2f %.2f %.2f -> %.2f %.2f %.2f %.2f", g_song_time, ev ? ME_I(ev, BEV_VALUE) : -1,
                 f[0], f[1], f[2], f[3], t[0], t[1], t[2], t[3]);
        }
        return;
    }
    float base_a = tween ? ME_F(tween, TW_FROM + 12) : 1;
    ch_light_set(self, e->col, -1);
    if (e->g.on) {
        for (int i = 0; i < 32; i++) if (!g_ch_grad[i].self) {
            g_ch_grad[i] = (struct ch_grad){ self, e->g, g_song_time, base_a };
            if (g_ch_grads++ < 4) slog("Chroma gradient: event type %d, %.2f beats, %.2f %.2f %.2f -> %.2f %.2f %.2f, light alpha %.2f", e->type,
                                       e->g.beats, e->g.from[0], e->g.from[1], e->g.from[2], e->g.to[0], e->g.to[1], e->g.to[2], base_a);
            break;
        }
    }
    g_ev_applied++;
    if (g_ev_logged++ < 6) slog("Chroma light (%u copies tracked, %u not tracked, table emptied %u times): event type %d value %d -> %.2f %.2f %.2f",
                                g_ev_copies, g_ev_lost, g_ev_rounds, e->type, e->value, e->col[0], e->col[1], e->col[2]);
}

// Arcs and chains of a version 3 file: the game's SliderData objects are matched to the file's `sliders` and
// `burstSliders` (time, colour, then line and layer of the head), and their custom data goes into the table under
// the SliderData object. Done with it: `coordinates`, `tailCoordinates` (see hk_SlSpawn), and for chains the data
// that a chain's link notes take over (see hk_SlBurstNote).
// The arc itself (colour, own speed, tracks, animation): see hk_SlInit and hk_SlUpdate.
static Il2CppClass *g_k_slider;
static unsigned g_sl_arcs, g_sl_chains;
static void nx_v3_sliders(void *beatmap, void *save) {
    void *lists[2] = { *(void **)((char *)save + NX_V3_SLIDERS), *(void **)((char *)save + NX_V3_BURST_SLIDERS) };
    void **data[2] = { NULL, NULL }; int n[2] = { 0, 0 }; uint8_t *used[2] = { NULL, NULL };
    g_sl_arcs = g_sl_chains = 0;
    if (!g_nx.ok[NX_K_ARC]) lists[0] = NULL;
    if (!g_nx.ok[NX_K_CHAIN]) lists[1] = NULL;
    for (int k = 0; k < 2; k++) {
        void *arr = lists[k] ? *(void **)((char *)lists[k] + NX_LIST_ITEMS) : NULL;
        n[k] = arr ? ME_I(lists[k], NX_LIST_SIZE) : 0;
        data[k] = arr ? (void **)((char *)arr + NX_ARR_DATA) : NULL;
        used[k] = n[k] ? bm_calloc((size_t)n[k], 1) : NULL;
        if (n[k] && !used[k]) n[k] = 0;
    }
    if (!n[0] && !n[1]) return;
    void *head = nx_field(nx_field(nx_field(beatmap, "_allBeatmapData"), "_items"), "head");
    FieldInfo *fnext = head ? p_class_get_field_from_name(p_object_get_class(head), "next") : NULL;
    FieldInfo *fitem = head ? p_class_get_field_from_name(p_object_get_class(head), "item") : NULL;
    int matched = 0, missed = 0, with = 0, guard = 0;
    if (head && fnext && fitem) {
        size_t onext = p_field_get_offset(fnext), oitem = p_field_get_offset(fitem);
        void *node = head;
        do {
            void *it = *(void **)((char *)node + oitem);
            if (it && is_class(it, "SliderData", &g_k_slider)) {
                int k = ME_I(it, SLD_TYPE) == 1 ? 1 : 0, best = -1;  // SliderData.sliderType: 1 = burst (a chain)
                for (int i = 0; i < n[k]; i++) {
                    void *sv = data[k][i];
                    if (used[k][i] || !sv || !nx_same_beat(ME_F(sv, NX_V3_BEAT), ME_F(it, NX_OBJ_BEAT))) continue;
                    if (ME_I(sv, NX_V3S_COLOR) != ME_I(it, SLD_COLOR)) continue;  // colour
                    if (best < 0) best = i;
                    if (ME_I(sv, NX_V3S_X) == ME_I(it, SLD_HEAD_LINE) && ME_I(sv, NX_V3S_Y) == ME_I(it, SLD_HEAD_LAYER)) { best = i; break; }
                }
                if (best < 0) { missed++; }
                else {
                    used[k][best] = 1; matched++;
                    int ci = nx_bind_get(data[k][best]);
                    if (ci >= 0 && g_nx_noodle) {
                        const struct nx_cd *cd = &g_nx.cds[ci];
                        uint32_t keep = cd->flags & NX_F_TABLE;
                        if (keep) {
                            struct nx_entry e; memset(&e, 0, sizeof(e));
                            e.key = it; e.flags = keep; e.beat = ME_F(it, NX_OBJ_BEAT);
                            e.px = cd->px; e.py = cd->py; e.tx = cd->tx; e.ty = cd->ty; e.njs = cd->njs; e.off = cd->off;
                            memcpy(e.col, cd->col, sizeof(e.col)); memcpy(e.rot, cd->rot, sizeof(e.rot)); memcpy(e.lrot, cd->lrot, sizeof(e.lrot));
                            e.anim = cd->anim; memcpy(e.track, cd->track, sizeof(e.track));
                            nx_tab_put(&e);
                            with++; g_nx.applied++;
                            if (k) g_sl_chains++; else g_sl_arcs++;
                        }
                    }
                }
            }
            node = *(void **)((char *)node + onext);
        } while (node && node != head && ++guard < 4000000);
    }
    slog("custom data: arcs and chains: %d matched to the file, %d not matched (file has %d arcs, %d chains), %d with custom data", matched, missed, n[0], n[1], with);
    bm_free(used[0]); bm_free(used[1]);
}
static void *hk_NxV3Save(void *save, void *lightshow, int difficulty, float bpm, int designated, void *keywords, void *groups,
                         void *s0, void *s1, void *s2, void *s3) {
    bool mine = save && nx_loading_here() && !g_nx.v2;
    if (mine && g_nx.map) {
        nx_bind_list(*(void **)((char *)save + NX_V3_COLOR_NOTES), NX_K_NOTE);
        nx_bind_list(*(void **)((char *)save + NX_V3_BOMB_NOTES), NX_K_BOMB);
        nx_bind_list(*(void **)((char *)save + NX_V3_OBSTACLES), NX_K_OBST);
        nx_bind_list(*(void **)((char *)save + NX_V3_SLIDERS), NX_K_ARC);    // BeatmapSaveData.sliders
        nx_bind_list(*(void **)((char *)save + NX_V3_BURST_SLIDERS), NX_K_CHAIN);  // BeatmapSaveData.burstSliders
        g_nx.bound = true;
    }
    void *r = o_NxV3Save(save, lightshow, difficulty, bpm, designated, keywords, groups, s0, s1, s2, s3);
    if (mine && r) { nx_v3_notes(r, save); nx_v3_sliders(r, save); ev_match(r, bpm); }
    return r;
}
static void *hk_NxV2Save(void *save, void *lightshow, int difficulty, float bpm, int designated, void *keywords, void *groups,
                         void *s0, void *s1, void *s2, void *s3) {
    if (save && nx_loading_here() && g_nx.map && g_nx.v2) {
        nx_bind_list(*(void **)((char *)save + NX_V2_NOTES), NX_K_NOTE);
        nx_bind_list(*(void **)((char *)save + NX_V2_OBSTACLES), NX_K_OBST);
        g_nx.bound = true;
    }
    bool mine = save && nx_loading_here() && g_nx.v2;
    void *r = o_NxV2Save(save, lightshow, difficulty, bpm, designated, keywords, groups, s0, s1, s2, s3);
    if (mine && r) ev_match(r, bpm);
    return r;
}

// MERGE POINT b (the five converter hooks of main.c): r is the object the converter returned, save its input.
// VERIFIED: the converters and their arguments are those main.c already hooks; NoteData.scoringType is at 0x2C
//   and Ignore is -1 (the PC mod sets the same value for a fake note); ScoreModel.ComputeMaxMultipliedScoreForBeatmap
//   (0x9D3220) reads [note+0x2C]; BeatmapObjectData.rotation is an int at 0x24.
// ASSUMED: scoringType -1 keeps the note out of the maximum score, as on the PC; the row processor does not
//   overwrite it; a rotation of any whole degree is harmless in an ordinary level (rotation is NOT known to
//   be free of array lookups: test before trusting it); the angle sign of _cutDirection equals the PC one.
static void nx_converted(void *r, void *save) {
    if (!r || !save || !g_nx.bound || !nx_loading_here()) return;
    int ci = nx_bind_get(save);
    if (ci < 0) return;
    struct nx_cd masked = g_nx.cds[ci];
    if (!g_nx_noodle) masked.flags &= NX_F_COLOR | NX_F_NOSPAWNFX;
    if (!masked.flags) return;
    const struct nx_cd *cd = &masked;
    bool note = is_class(r, "NoteData", &g_k_note);
    if (!note && !is_class(r, "ObstacleData", &g_k_obst)) return;
    g_nx.applied++;
    if (note) {
        if (cd->flags & NX_F_FAKE) ME_I(r, NX_ND_SCORING) = -1;
        if ((cd->flags & NX_F_CUT) && ME_I(r, NX_ND_GAMEPLAY) == 0) {
            if (ME_I(r, ND_CUTDIR) != 8) ME_I(r, ND_CUTDIR) = 1;  // any direction stays, everything else is "down" plus the angle
            ME_F(r, ND_ANGLE) = cd->cut;
        }
    }
    if (cd->flags & NX_F_ROTY) ME_I(r, NX_OBJ_ROTATION) = (int)(cd->roty < 0 ? cd->roty - 0.5f : cd->roty + 0.5f);
    uint32_t keep = cd->flags & NX_F_TABLE;
    if (!note) keep &= ~(uint32_t)(NX_F_GRAV | NX_F_LOOK | NX_F_FLIPX | NX_F_FLIPY);
    else keep &= ~(uint32_t)(NX_F_W | NX_F_H);
    if (!keep) return;
    struct nx_entry e = { r, keep, ME_F(r, NX_OBJ_BEAT), cd->px, cd->py, cd->sw, cd->sh, cd->fx, cd->fy,
                          { cd->col[0], cd->col[1], cd->col[2], cd->col[3] }, cd->njs, cd->off,
                          { cd->rot[0], cd->rot[1], cd->rot[2] }, { cd->lrot[0], cd->lrot[1], cd->lrot[2] }, cd->anim, { cd->track[0], cd->track[1], cd->track[2], cd->track[3] } };
    e.sl = cd->sl;
    nx_tab_put(&e);
}

// ---------------------------------------------------------------- spawn positions

static float nx_line_y(float layer) { return kBaseY + layer * kLane; }           // SpawnDataManager.LineYPosForLineLayer
static float nx_high(float layer) { return 0.525f * layer + 0.858333f; }          // HighestJumpPosYForLineLayer without the jump offset

// MERGE POINT c, notes and bombs: after the game (and Mapping Extensions) filled NoteSpawnData.
// ret: moveStartOffset, moveEndOffset, jumpEndOffset (three floats each), gravityBase.
// Follows SpawnDataManager.GetJumpingNoteSpawnData of the mod (the branch for game 1.40.8 and later).
// VERIFIED: the layout of NoteSpawnData and the fields of BeatmapObjectSpawnMovementData (dump.cs); the
//   same object goes to GetJumpingNoteSpawnData and then to NoteController.Init
//   (BeatmapObjectSpawnController.HandleNoteDataCallback 0x1B5BAC0 calls the former at +0x76).
// ASSUMED: the game's own formula is the one the mod replaces, so that the gravity base can be corrected by
//   a difference; writing flipYSide here is early enough for NoteController.Init to read it.
// DIFFERENT from the PC: the layer a note starts from before its jump is the one the game computed from the
//   grid values, not the mod's own stacking of notes that share a column.
static void nx_note_spawn(float *ret, void *md, void *note) {
    g_nx_spawned = true;
    const struct nx_entry *e = md && note ? nx_tab_get(note) : NULL;
    if (e) g_nx_hits++;
    if (!e || !(e->flags & (NX_F_POSX | NX_F_POSY | NX_F_FLIPX | NX_F_FLIPY | NX_F_GRAV))) {
        // In a map that requires Noodle Extensions the mod computes every note itself, and its highest jump height
        // is a straight line through the game's three values (0.858, 1.383, 1.908 against 0.85, 1.4, 1.9).
        // MEASURED on a real map: plain notes were 8 mm lower (layers 0 and 2) or 17 mm higher (layer 1) than on PC.
        if (g_nx_noodle && md && note) {
            int y = ME_I(note, ND_LAYER);
            if (y >= 0 && y <= 2) ret[9] += nx_high((float)y) - game_high(md, y);
        }
        return;
    }
    int lines = ME_I(md, MD_LINES), gl = ME_I(note, ND_LINE), gy = ME_I(note, ND_LAYER), gb = ME_I(note, ND_BEFORE_JUMP);
    float half = lines * 0.5f, num = -(lines - 1) * 0.5f;
    float line = (e->flags & NX_F_POSX) ? e->px + half : (float)gl;
    float layer = (e->flags & NX_F_POSY) ? e->py : (float)gy;
    float flip = (e->flags & NX_F_FLIPX) ? e->fx + half : (e->flags & NX_F_POSX) ? line : (float)ME_I(note, ND_FLIP_LINE);
    bool colour = ME_I(note, ND_COLOR) != -1, grav = (e->flags & NX_F_GRAV) != 0;
    float start = grav ? layer : (float)gb;
    float xj = (num + line) * kLane, xm = colour ? (num + flip) * kLane : xj;
    // with gravity off the mod uses the note's own layer for all three offsets (SpawnDataManager: gravityOverride)
    float ym = nx_line_y(start), yj = grav ? ym : nx_line_y((float)gb);
    const float *right = &ME_F(md, MD_RIGHT);
    for (int k = 0; k < 2; k++) { ret[k * 3] = right[0] * xm; ret[k * 3 + 1] = right[1] * xm + ym; ret[k * 3 + 2] = right[2] * xm; }
    ret[6] = right[0] * xj; ret[7] = right[1] * xj + yj; ret[8] = right[2] * xj;
    if ((e->flags & NX_F_POSY) || (g_nx_noodle && gy >= 0 && gy <= 2)) ret[9] += nx_high(layer) - game_high(md, gy);
    // The game's gravity base is its highest jump height minus the height of the layer before the jump, and the game
    // knows three such layers: any other value (a stack of more than three notes in one column) counts as the top
    // one. The mod's heights are linear. MEASURED: eight bombs of one column flew 0.6 m too high per extra layer.
    ret[9] += (gb == 0 ? nx_line_y(0) : gb == 1 ? nx_line_y(1) : nx_line_y(2)) - ym;
    if (e->flags & NX_F_FLIPY) ME_F(note, NX_ND_FLIP_Y) = e->fy;
    else if (e->flags & NX_F_POSX) ME_F(note, NX_ND_FLIP_Y) = 0;
    if (g_nx_logged++ < 5) slog("custom data note: line %.3f layer %.3f flip %.3f -> x %.3f y %.3f gravity base %.3f", line, layer, flip, xj, ym, ret[9]);
}

// MERGE POINT c, walls. ret: moveOffset (three floats), obstacleWidth, obstacleHeight.
// Follows SpawnDataManager.GetObstacleSpawnData of the mod. The mod does not keep a wall above the floor.
// VERIFIED: the game's function 0x1B5BED0 computes x, adds the jump offset to y, limits y from below with
//   [md+0x30], height = min(height * 0.6, [md+0x34] - y), width = width * 0.6, x += (width - 0.6) / 2.
// ASSUMED: me_jump_offset_y of main.c gives the value the game adds.
static void nx_obst_spawn(float *ret, void *md, void *obst) {
    g_nx_spawned = true;
    const struct nx_entry *e = md && obst ? nx_tab_get(obst) : NULL;
    // In a map that requires Noodle Extensions the mod computes every wall itself, also one without custom data,
    // and it has no lower limit for y: with a negative jump offset (a short player) the wall sits lower than the
    // game alone would put it. Measured on PC: y -0.1 where the game's limit gives 0.1.
    bool all = g_nx_noodle && md && obst;
    if (!e && !all) return;
    if (e) g_nx_hits++;
    uint32_t fl = e ? e->flags : 0;
    if (!(fl & (NX_F_POSX | NX_F_POSY | NX_F_W | NX_F_H)) && !all) return;
    int lines = ME_I(md, MD_LINES);
    const float *right = &ME_F(md, MD_RIGHT);
    float width = (fl & NX_F_W) ? e->sw * kLane : ret[3], height = ret[4], y = ret[1];
    if (fl & NX_F_POSY) y = nx_line_y(e->py) + kObstYOffset + me_jump_offset_y(md);
    else if (all) y = nx_line_y((float)ME_I(obst, OD_LAYER)) + kObstYOffset + me_jump_offset_y(md);
    if (fl & NX_F_H) height = e->sh * kLane;
    else if ((fl & NX_F_POSY) || all) {
        height = ME_I(obst, OD_HEIGHT) * kLane;
        float room = ME_F(md, MD_OBST_TOP_Y) - y;
        if (height > room) height = room;
    }
    if (fl & NX_F_POSX) {
        float x = (-(lines - 1) * 0.5f + e->px + (float)(lines / 2)) * kLane;
        ret[0] = right[0] * x + (width - kLane) * 0.5f; ret[2] = right[2] * x;
    } else ret[0] += (width - ret[3]) * 0.5f;
    ret[1] = y; ret[3] = width; ret[4] = height;
    if (e && g_nx_logged++ < 10) slog("custom data wall: -> x %.3f y %.3f width %.3f height %.3f", ret[0], y, width, height);
}

// ---------------------------------------------------------------- fake and uninteractable

static const struct nx_entry *nx_of_controller(void *nc) {
    void *data = nc ? *(void **)((char *)nc + NX_NC_NOTE_DATA) : NULL;
    return data ? nx_tab_get(data) : NULL;
}

// BeatmapObjectManager.HandleNoteControllerNoteWasCut(NoteController, in NoteCutInfo): the mod skips the event
// for a fake note and only removes the note (FakeNotePatches.Prefix).
// VERIFIED: the function invokes the delegate at [this+0x30] (noteWasCutEvent) when it is not null, then calls
//   RemoveNoteControllerEventCallbacks (0x1B59000) and a virtual despawn; the first 14 bytes are pushes and
//   `mov rax, [rdi+0x30]`, no branch. Called through the interface only (0 direct call sites), which a detour
//   at the entry also catches.
// ASSUMED: score, combo and energy hear of a cut only through this event; nothing subscribes to the event
//   while the function runs (the hook empties the field for the call and puts the old value back). The cut
//   effects of the mod (NoteCutCoreEffectsSpawner.HandleNoteWasCut 0x1C75C30) are not played.
typedef void (*NxNoteCut_t)(void *self, void *nc, void *info, void *mi);
static NxNoteCut_t o_NxNoteCut;
static void nx_event(const char *what, void *nc, const struct nx_entry *e, const void *info) {
    if (!e || g_nx_evlog >= 200) return;  // Only notes with mod data: writing to the disk while playing should stay rare.
    g_nx_evlog++;
    void *data = nc ? *(void **)((char *)nc + NX_NC_NOTE_DATA) : NULL;
    const uint8_t *b = info ? (const uint8_t *)info : NULL;
    const float *p = info ? (const float *)((const char *)info + NCI_NOTE_POSITION) : NULL;
    slog("note %s: time %.2f flags %x%s speedOK %d dirOK %d typeOK %d dirDeviation %.0f at %.2f %.2f %.2f", what,
         data ? ME_F(data, BDI_TIME) : -1, e ? e->flags : 0, data && ME_I(data, NX_ND_SCORING) == -1 ? " ignored" : "",
         b ? b[NCI_SPEED_OK] : -1, b ? b[NCI_DIRECTION_OK] : -1, b ? b[NCI_SABER_TYPE_OK] : -1, info ? *(const float *)((const char *)info + NCI_CUT_DIR_DEVIATION) : 0,
         p ? p[0] : 0, p ? p[1] : 0, p ? p[2] : 0);
}
static void hk_NxNoteCut(void *self, void *nc, void *info, void *mi) {
    const struct nx_entry *e = self ? nx_of_controller(nc) : NULL;
    nx_event(e && (e->flags & NX_F_FAKE) ? "cut (fake, hidden from score)" : "cut", nc, e, info);
    if (!e || !(e->flags & NX_F_FAKE)) { o_NxNoteCut(self, nc, info, mi); return; }
    void **slot = (void **)((char *)self + NX_BOM_NOTE_WAS_CUT);
    void *saved = *slot;
    *slot = NULL;
    o_NxNoteCut(self, nc, info, mi);
    *slot = saved;
}

// NoteController.SendNoteWasMissedEvent(): a fake note that passes the player is not a miss.
// The mod patches BeatmapObjectManager.HandleNoteControllerNoteWasMissed instead. On the PS4 that function
// (0x1B5A0E0) is 24 bytes with a short jump in the first 14 (detour refuses it) and shares its code with
// ObstacleControllerBase.InvokeDidInitEvent, so the hook sits one level lower, on the sender.
// VERIFIED: three callers, all tail jumps from NoteDidPassMissedMarker of the game, bomb and tutorial note;
//   the first 20 bytes are pushes and `cmp byte [rip+x], 0`.
// ASSUMED: nothing that the note itself needs listens to this event.
typedef void (*NxNoteVoid_t)(void *self, void *mi);
static NxNoteVoid_t o_NxNoteMissed, o_NxNoteStartJump;
static void hk_NxNoteMissed(void *self, void *mi) {
    const struct nx_entry *e = nx_of_controller(self);
    nx_event(e && (e->flags & NX_F_FAKE) ? "passed (fake, no miss)" : "MISSED", self, e, NULL);
    if (e && (e->flags & NX_F_FAKE)) return;
    o_NxNoteMissed(self, mi);
}

static void nx_set_can_be_cut(void *cuttable, bool value) {
    static Il2CppClass *klass; static const MethodInfo *method;
    if (!cuttable) return;
    Il2CppClass *k = p_object_get_class(cuttable);
    if (k != klass) { klass = k; method = p_class_get_method_from_name(k, "set_canBeCut", 1); }
    if (!method) return;
    void *args[1] = { &value };
    invoke("CuttableBySaber.set_canBeCut", method, cuttable, args);
}
// NoteController.HandleNoteDidStartJump(): a game note becomes cuttable when its jump starts. The mod skips
// GameNoteController.NoteDidStartJump for an uninteractable note; that function (0x1B66430) starts with
// `cmp; je; ret`, which detour refuses, so this hook runs the original and switches the note off again.
// VERIFIED: GameNoteController.NoteDidStartJump walks the arrays at [this+0x88] and [this+0x90] and calls the
//   virtual at vtable+0x188 with 1 on every element; BombNoteController.Init does the same call on [this+0x88];
//   the first 20 bytes of this function are pushes and `cmp byte [rip+x], 0`.
// ASSUMED: that virtual is CuttableBySaber.set_canBeCut; this function is what calls NoteDidStartJump; no
//   physics step runs between the two calls.
static Il2CppClass *g_k_gnc, *g_k_bnc;
static void hk_NxNoteStartJump(void *self, void *mi) {
    o_NxNoteStartJump(self, mi);
    const struct nx_entry *e = nx_of_controller(self);
    if (!e || !(e->flags & NX_F_UNINT) || !is_class(self, "GameNoteController", &g_k_gnc)) return;
    const int lists[2] = { NX_GNC_BIG_CUT, NX_GNC_SMALL_CUT };
    for (int l = 0; l < 2; l++) {
        void *arr = *(void **)((char *)self + lists[l]);
        int n = arr ? ME_I(arr, NX_ARR_LEN) : 0;
        for (int i = 0; i < n; i++) nx_set_can_be_cut(((void **)((char *)arr + NX_ARR_DATA))[i], false);
    }
}

// ---- Noodle Extensions: own speed and spawn offset of one object ----
// The game has one VariableMovementDataProvider; the parts of a note (NoteMovement, NoteWaiting, NoteFloorMovement,
// NoteJump) and a wall read jump duration, jump distance and the three positions from it through an interface.
// An object with its own speed or offset gets a second provider object of the same class whose fields hold the
// values for that object (the mod on the PC does the same with a class of its own, NoodleMovementDataProvider).
// VERIFIED in the disassembly: the getters of the provider are plain field reads (jump duration 0x44, half jump
//   duration 0x48, jump distance 0x3C, waiting 0x4C, speed 0x34/0x30, spawn ahead 0x84); the three position getters
//   (0x50/0x5C/0x68) add a vector read from _playerTransforms ([this+0x18] + 0x9C);
//   CalculateCurrentNoteJumpGravity and JumpPosY... use only these fields; Init (0x1B60800) computes
//   one beat = 60 / bpm, halves the start half jump (in beats) while speed * beat * half > max - 0.001, adds the
//   offset, floors at 0.25; half jump duration = beat * that; spawn ahead = half jump duration + 0.5.
// ASSUMED: the spawn controller reads spawnAheadTime after Init returned (raised here when an object needs more);
//   plain pointer stores into game objects are safe for the collector (the plugin does that elsewhere).
// NOT DONE: sliders, the mirrored copies, ObstacleScaleUp; speed events do not reach the second provider.
enum { MV_SIZE = 0xB8, MV_CLONES = 256 };
typedef struct { float x, y, z; } mv_vec3;
static struct {
    void *real;  // the provider of the running level
    float start_half, max_half, njs, bpm, value; int type;
    struct { float njs, off; bool has_njs, has_off; void *obj; uint32_t handle; } clone[MV_CLONES];
    int nclone; unsigned swapped, restored, refused, logged, own, notes_logged;
} g_mv;
static float mv_half_duration(bool has_njs, float njs, bool has_off, float off, float *speed, float *half_beats) {
    float n = has_njs ? njs : g_mv.njs;
    if (n < 0.01f) n = 0.01f;
    float one = g_mv.bpm > 0 ? 60.0f / g_mv.bpm : 0.5f, h = g_mv.start_half;
    for (int i = 0; i < 16 && n * one * h > g_mv.max_half - 0.001f; i++) h *= 0.5f;
    h += has_off ? off : (g_mv.type == 1 ? g_mv.value : 0);
    if (h < 0.25f) h = 0.25f;
    *speed = n; *half_beats = h;
    return g_mv.type == 2 && !has_off ? g_mv.value : one * h;
}
static void *mv_clone(const struct nx_entry *e) {
    bool hn = e->flags & NX_F_NJS, ho = e->flags & NX_F_OFFSET;
    for (int i = 0; i < g_mv.nclone; i++)
        if (g_mv.clone[i].has_njs == hn && g_mv.clone[i].has_off == ho && (!hn || g_mv.clone[i].njs == e->njs) &&
            (!ho || g_mv.clone[i].off == e->off)) return g_mv.clone[i].obj;
    if (g_mv.nclone >= MV_CLONES || !g_mv.real) { g_mv.refused++; return NULL; }
    char *real = g_mv.real, *o = (char *)p_object_new(p_object_get_class(g_mv.real));
    if (!o) return NULL;
    // _playerTransforms (0x18): the three position getters add its head offset. The real provider keeps that object
    // alive. The references at 0x20 and 0x28 stay null: no getter uses them.
    *(void **)(o + MV_PLAYER) = *(void **)(real + MV_PLAYER);
    memcpy(o + MV_TARGET_NJS, real + MV_TARGET_NJS, MV_SIZE - MV_TARGET_NJS);
    float n, hb, half = mv_half_duration(hn, e->njs, ho, e->off, &n, &hb), dist = n * half * 2;
    o[MV_UPDATED] = 0;
    ME_F(o, MV_TARGET_NJS) = ME_F(o, MV_NJS) = ME_F(o, MV_PREV_NJS) = ME_F(o, MV_INIT_NJS) = n;
    ME_F(o, MV_JUMP_DIST) = dist; ME_F(o, MV_HALF_DIST) = dist * 0.5f; ME_F(o, MV_JUMP_DUR) = half * 2; ME_F(o, MV_HALF_DUR) = half;
    ME_F(o, MV_WAITING) = ME_F(real, MV_SPAWN_AHEAD) - 0.5f - half;
    const float *c = (const float *)(real + MV_CENTER), *f = (const float *)(real + MV_FORWARD);
    for (int k = 0; k < 3; k++) {
        ME_F(o, MV_MOVE_START + 4 * k) = c[k] + f[k] * (dist * 0.5f + 100.0f);
        ME_F(o, MV_MOVE_END + 4 * k) = c[k] + f[k] * dist * 0.5f;
        ME_F(o, MV_JUMP_END + 4 * k) = c[k] - f[k] * dist * 0.5f;
    }
    ME_I(o, MV_VALUE_TYPE) = 2; ME_F(o, MV_HALF_BEATS) = hb;
    memset(o + MV_INTERPOLATION, 0, 0x14);
    int i = g_mv.nclone++;
    g_mv.clone[i].njs = e->njs; g_mv.clone[i].off = e->off; g_mv.clone[i].has_njs = hn; g_mv.clone[i].has_off = ho;
    g_mv.clone[i].obj = o; g_mv.clone[i].handle = p_gchandle_new((Il2CppObject *)o, false);
    if (g_mv.logged++ < 8) slog("Noodle movement: provider %d for speed %s%.2f offset %s%.2f -> speed %.2f, half jump %.3f s (%.2f beats), "
                                "jump distance %.2f; level: speed %.2f, half jump %.3f s, spawn ahead %.3f s", i, hn ? "" : "(level) ",
                                hn ? e->njs : 0, ho ? "" : "(level) ", ho ? e->off : 0, n, half, hb, dist, ME_F(real, MV_NJS), ME_F(real, MV_HALF_DUR),
                                ME_F(real, MV_SPAWN_AHEAD));
    return o;
}
static bool mv_is_provider(void *p) {
    if (p == g_mv.real) return true;
    for (int i = 0; i < g_mv.nclone; i++) if (g_mv.clone[i].obj == p) return true;
    return false;
}
// Puts the right provider into one component. A pooled component can still hold the provider of an earlier object.
static void mv_set(void *component, int offset, void *want) {
    if (!component) return;
    void **slot = (void **)((char *)component + offset);
    if (*slot == want || !mv_is_provider(*slot)) return;  // an unknown object there: not the field this code expects
    *slot = want;
    if (want == g_mv.real) g_mv.restored++; else g_mv.swapped++;
}
static void mv_apply_note(void *ctl, const struct nx_entry *e) {
    if (!g_mv.real || (!g_mv.nclone && !(e && (e->flags & (NX_F_NJS | NX_F_OFFSET))))) return;
    void *want = e && (e->flags & (NX_F_NJS | NX_F_OFFSET)) ? mv_clone(e) : NULL;
    if (!want) want = g_mv.real;
    void *nm = *(void **)((char *)ctl + NC_MOVEMENT);
    if (!nm) return;
    mv_set(nm, NM_PROVIDER, want);
    mv_set(*(void **)((char *)nm + NM_WAITING), NW_PROVIDER, want);
    mv_set(*(void **)((char *)nm + NM_FLOOR), NF_PROVIDER, want);
    mv_set(*(void **)((char *)nm + NM_JUMP), NJ_PROVIDER, want);
}
static void mv_apply_wall(void *ctl, const struct nx_entry *e) {
    if (!g_mv.real || (!g_mv.nclone && !(e && (e->flags & (NX_F_NJS | NX_F_OFFSET))))) return;
    void *want = e && (e->flags & (NX_F_NJS | NX_F_OFFSET)) ? mv_clone(e) : NULL;
    mv_set(ctl, OC_PROVIDER, want ? want : g_mv.real);
}
// VariableMovementDataProvider.Init(float startHalfJumpDurationInBeats, float maxHalfJumpDistance, float
//     noteJumpMovementSpeed, float minRelativeNoteJumpSpeed, float bpm, NoteJumpValueType, float noteJumpValue,
//     Vector3 centerPosition, Vector3 forwardVector)
// VERIFIED: xmm0..xmm4 the five floats, esi the type, xmm5 the value, xmm6/xmm7 the centre, the forward vector on the
//   stack; the first 15 bytes are pushes and two AVX register instructions.
typedef void (*MvInit_t)(void *self, float start_half, float max_half, float njs, float min_rel, float bpm, int type, float value,
                         mv_vec3 centre, mv_vec3 forward, void *mi);
static MvInit_t o_MvInit;
// Applies the environment entries to the objects of the running scene.
// Which objects count: those under a root object named "Environment" (every environment scene of the game has one;
// the menu's scene, which stays loaded, does not), and never an asset (an object outside every scene).
// DIFFERENT from the mod: the scene's name in the path is always "Scene" (reading the real name needs a call on a
//   struct that is not proven safe here); the gameplay scene ("GameCore") is left out.
static struct { void **tr; int n; int32_t *hash; unsigned hcap; uint32_t *off; char *buf; size_t len, cap; int32_t scene, core, *rank; int room; void *root; } g_ens;
static int en_find(void *t) {
    for (unsigned h = (unsigned)(((uintptr_t)t >> 4) * 2654435761u) & (g_ens.hcap - 1);; h = (h + 1) & (g_ens.hcap - 1)) {
        int32_t i = g_ens.hash[h];
        if (i < 0) return -1;
        if (g_ens.tr[i] == t) return i;
    }
}
// Direct calls for the walk over the scene (the first field of a MethodInfo is the address of the compiled method).
static struct { bool ready; const MethodInfo *m_count, *m_child, *m_name;
                int (*count)(void *, const MethodInfo *); void *(*child)(void *, int, const MethodInfo *);
                void *(*name)(void *, const MethodInfo *); } g_enx;
static bool en_api(void *t) {
    if (g_enx.ready) return true;
    Il2CppClass *k = p_object_get_class(t);
    g_enx.m_count = p_class_get_method_from_name(k, "get_childCount", 0);
    g_enx.m_child = p_class_get_method_from_name(k, "GetChild", 1);
    g_enx.m_name = p_class_get_method_from_name(k, "get_name", 0);
    if (!g_enx.m_count || !g_enx.m_child || !g_enx.m_name) return false;
    g_enx.count = *(void **)g_enx.m_count; g_enx.child = *(void **)g_enx.m_child; g_enx.name = *(void **)g_enx.m_name;
    return g_enx.ready = g_enx.count && g_enx.child && g_enx.name;
}
// Lists one object and everything under it. Its path is the parent's path (offset `po`, or the text `lit` for a
// root object) and ".[index]name".
static void en_walk(void *t, uint32_t po, const char *lit, int index, int depth) {
    if (!t || depth > 40 || g_ens.n >= g_ens.room - 8192) return;
    char name[96], piece[128];
    str_to_utf8(g_enx.name(t, g_enx.m_name), name, sizeof(name));
    snprintf(piece, sizeof(piece), ".[%d]%s", index, name);
    size_t lp = po ? strlen(g_ens.buf + po) : strlen(lit), need = lp + strlen(piece) + 1;
    if (g_ens.len + need > g_ens.cap) {
        size_t cap = g_ens.cap * 2 + need + 65536;
        char *nb = bm_realloc(g_ens.buf, cap);
        if (!nb) return;
        g_ens.buf = nb; g_ens.cap = cap;
    }
    uint32_t at = (uint32_t)g_ens.len;
    memcpy(g_ens.buf + at, po ? g_ens.buf + po : lit, lp); strcpy(g_ens.buf + at + lp, piece);
    g_ens.len += need;
    int i = g_ens.n++;
    g_ens.tr[i] = t; g_ens.off[i] = at;
    unsigned h = (unsigned)(((uintptr_t)t >> 4) * 2654435761u) & (g_ens.hcap - 1);
    while (g_ens.hash[h] >= 0) h = (h + 1) & (g_ens.hcap - 1);
    g_ens.hash[h] = i;
    int kids = g_enx.count(t, g_enx.m_count);
    for (int k = 0; k < kids; k++) en_walk(g_enx.child(t, k, g_enx.m_child), at, NULL, k, depth + 1);
}
static uint32_t en_path(int i, int depth) {  // offset of the path in g_ens.buf; 0: not an environment object
    if (g_ens.off[i]) return g_ens.off[i] == 1 ? 0 : g_ens.off[i];
    g_ens.off[i] = 1;
    void *t = g_ens.tr[i];
    if (!t || depth > 40) return 0;
    char name[96], piece[128]; const char *prefix;
    obj_name(t, name, sizeof(name));
    void *parent = call0(t, "get_parent");
    if (parent) {
        int pi = en_find(parent);
        uint32_t po = pi >= 0 ? en_path(pi, depth + 1) : 0;
        if (!po) return 0;
        prefix = g_ens.buf + po;
    } else {  // a root object: it counts when it is in the scene of the "Environment" root
        void *go = call0(t, "get_gameObject");
        Il2CppObject *scene = go ? call0(go, "get_scene") : NULL;
        int32_t handle = scene ? *(int32_t *)((char *)scene + 0x10) : 0;
        if (!handle || (handle != g_ens.scene && handle != g_ens.core)) return 0;
        prefix = handle == g_ens.core ? "GameCore" : "Scene";
    }
    Il2CppObject *sib = call0(t, "GetSiblingIndex");
    int index = sib ? *(int32_t *)((char *)sib + 0x10) : 0;
    if (!parent && g_ens.rank && g_ens.rank[i] >= 0) index = g_ens.rank[i];
    snprintf(piece, sizeof(piece), ".[%d]%s", index, name);
    size_t lp = strlen(prefix), need = lp + strlen(piece) + 1;
    if (g_ens.len + need > g_ens.cap) {
        size_t po = prefix >= g_ens.buf && prefix < g_ens.buf + g_ens.cap ? (size_t)(prefix - g_ens.buf) : 0;
        size_t cap = g_ens.cap * 2 + need + 65536;
        char *nb = bm_realloc(g_ens.buf, cap);
        if (!nb) return 0;
        g_ens.buf = nb; g_ens.cap = cap;
        if (po) prefix = g_ens.buf + po;
    }
    uint32_t at = (uint32_t)g_ens.len;
    memcpy(g_ens.buf + at, prefix, lp); strcpy(g_ens.buf + at + lp, piece);
    g_ens.len += need;
    return g_ens.off[i] = at;
}
static void en_set(void *obj, const char *method, const float *v, int floats) {
    const MethodInfo *m = p_class_get_method_from_name(p_object_get_class(obj), method, 1);
    float val[4]; memcpy(val, v, (size_t)floats * 4);
    void *a[1] = { val };
    if (m) invoke(method, m, obj, a);
}
static bool g_en_pending;
// Objects of the environment that follow a track (`_track` of an entry): AnimateTrack moves, turns and scales them.
enum { EN_TRACKED = 1024 };
static struct { void *t; uint16_t track; } g_en_tracked[EN_TRACKED];
static struct { void *fog, *tube; } g_en_tcomp[EN_TRACKED];  // component arrays of a tracked object, looked up on first use (kept by a gc handle)
static uint32_t g_en_thandle[EN_TRACKED][2];
static uint8_t g_en_tlooked[EN_TRACKED];
static struct { float v[6]; uint8_t mask; } g_en_tlast[EN_TRACKED];  // what was last written (fog 0-3, tube 4-5)
static int g_en_ntracked;
static int g_nfog;           // fog components changed in this level (see fog_params)
static unsigned g_cm_logged;
static void en_tracked_reset(void) {
    for (int i = 0; i < g_en_ntracked && i < EN_TRACKED; i++) {
        for (int k = 0; k < 2; k++) if (g_en_thandle[i][k]) { p_gchandle_free(g_en_thandle[i][k]); g_en_thandle[i][k] = 0; }
        g_en_tlooked[i] = 0; g_en_tcomp[i].fog = g_en_tcomp[i].tube = NULL; g_en_tlast[i].mask = 0;
    }
    g_en_ntracked = 0; g_nfog = 0; g_cm_logged = 0;
}
// Adds a copied object and its children to the list, so that later entries find them by path.
static void en_add_tree(void *t, int depth) {
    if (!t || g_ens.n >= g_ens.room || depth > 30) return;
    int i = g_ens.n++;
    g_ens.tr[i] = t; g_ens.off[i] = 0; if (g_ens.rank) g_ens.rank[i] = -1;
    unsigned h = (unsigned)(((uintptr_t)t >> 4) * 2654435761u) & (g_ens.hcap - 1);
    while (g_ens.hash[h] >= 0) h = (h + 1) & (g_ens.hcap - 1);
    g_ens.hash[h] = i;
    en_path(i, 0);
    Il2CppObject *cnt = call0(t, "get_childCount");
    int n = cnt ? *(int32_t *)((char *)cnt + 0x10) : 0;
    static const MethodInfo *m_child;
    if (!m_child) m_child = p_class_get_method_from_name(p_object_get_class(t), "GetChild", 1);
    for (int k = 0; m_child && k < n; k++) { int idx = k; void *a[1] = { &idx }; en_add_tree(invoke("Transform.GetChild", m_child, t, a), depth + 1); }
}
// ---- Chroma components of an environment entry ----
//   "components": { "ILightWithId": { "lightID": n, "type": n },
//                   "BloomFogEnvironment": { "attenuation", "offset", "startY", "height" },
//                   "TubeBloomPrePassLight": { "colorAlphaMultiplier", "bloomFogIntensityMultiplier" } }
// As in the mod, the components are those of the object and of everything under it. The AnimateComponent event
// animates the fog and tube light values of the objects on a track (see en_track_frame).
// The fog values live in an asset the game shares between levels: the first change of a level puts a copy of the
// asset into the component and into the fog object, so the game's own asset stays as it was.
// ASSUMED: `type` n is the light group n + 1 (true for the five basic light event types).
// A LightWithIds component holds several lights (array or list at 0x28): each of them is treated the same way.
static void *en_comps(void *t, const char *cls, void **type) {  // array of the components of a class, or NULL
    static const MethodInfo *m_all;
    if (!*type) { Il2CppClass *k = find_class_any(cls); if (k) *type = p_type_get_object(p_class_get_type(k)); }
    if (!m_all) m_all = p_class_get_method_from_name(p_object_get_class(t), "GetComponentsInChildren", 2);
    if (!*type || !m_all) return NULL;
    bool inactive = true; void *a[2] = { *type, &inactive };
    return invoke("GetComponentsInChildren", m_all, t, a);
}
enum { EN_FOGS = 8 };
static struct { void *comp, *copy; } g_fog[EN_FOGS];
static void *fog_params(void *comp) {  // the level's own copy of the component's fog values
    for (int i = 0; i < g_nfog; i++) if (g_fog[i].comp == comp) return g_fog[i].copy;
    static const MethodInfo *m_clone;
    if (!m_clone) { Il2CppClass *ko = find_class_any("UnityEngine.Object"); m_clone = ko ? p_class_get_method_from_name(ko, "Internal_CloneSingle", 1) : NULL; }
    void *params = *(void **)((char *)comp + EN_FOG_PARAMS), *bloom = *(void **)((char *)comp + EN_FOG_BLOOM);  // BloomFogEnvironment._fogParams, ._bloomFog
    void *a[1] = { params };
    void *copy = params && m_clone && g_nfog < EN_FOGS ? invoke("Object.Internal_CloneSingle", m_clone, NULL, a) : NULL;
    if (!copy) return NULL;
    *(void **)((char *)comp + EN_FOG_PARAMS) = copy;
    if (bloom && *(void **)((char *)bloom + EN_BLOOM_DEFAULT) == params) *(void **)((char *)bloom + EN_BLOOM_DEFAULT) = copy;  // BloomFogSO._defaultFogParams
    g_fog[g_nfog].comp = comp; g_fog[g_nfog++].copy = copy;
    return copy;
}
static void fog_set(void *comp, unsigned mask, const float *v) {  // mask: bit 0 attenuation, 1 offset, 2 start y, 3 height
    void *params = fog_params(comp), *bloom = *(void **)((char *)comp + EN_FOG_BLOOM);
    if (!params) return;
    const int32_t at[4] = { EN_FP_ATTENUATION, EN_FP_OFFSET, EN_FP_START_Y, EN_FP_HEIGHT };
    for (int i = 0; i < 4; i++) if (mask & (1u << i)) ME_F(params, at[i]) = v[i];
    static const MethodInfo *m_upd;
    if (bloom && !m_upd) m_upd = p_class_get_method_from_name(p_object_get_class(bloom), "UpdateShaderParams", 0);
    if (bloom && m_upd) invoke("BloomFogSO.UpdateShaderParams", m_upd, bloom, NULL);
}
static void tube_set(void *tube, unsigned mask, const float *v) {  // mask: bit 0 colour alpha multiplier, 1 fog intensity
    static const MethodInfo *m_dirty, *m_fog;
    if (!m_dirty) { Il2CppClass *k = p_object_get_class(tube); m_dirty = p_class_get_method_from_name(k, "MarkDirty", 0); m_fog = p_class_get_method_from_name(k, "set_bloomFogIntensityMultiplier", 1); }
    if (mask & 1) { ME_F(tube, EN_TUBE_ALPHA) = v[0]; if (m_dirty) invoke("TubeBloomPrePassLight.MarkDirty", m_dirty, tube, NULL); }
    if (mask & 2) { float f = v[1]; void *a[1] = { &f }; if (m_fog) invoke("set_bloomFogIntensityMultiplier", m_fog, tube, a); else ME_F(tube, EN_TUBE_FOG) = f; }
}
static void en_components(const struct en_entry *e, void *t) {
    static void *t_fog, *t_tube, *t_light;
    int nf = 0, nt = 0, nl = 0;
    if (e->cm & 15) {
        void *arr = en_comps(t, "BloomFogEnvironment", &t_fog);
        nf = arr ? ME_I(arr, 0x18) : 0;
        for (int i = 0; i < nf; i++) { void *c = ((void **)((char *)arr + 0x20))[i]; if (c) fog_set(c, e->cm & 15, e->cfog); }
    }
    if (e->cm & (CM_TUBE_ALPHA | CM_TUBE_FOG)) {
        void *arr = en_comps(t, "TubeBloomPrePassLight", &t_tube);
        nt = arr ? ME_I(arr, 0x18) : 0;
        for (int i = 0; i < nt; i++) { void *c = ((void **)((char *)arr + 0x20))[i]; if (c) tube_set(c, (e->cm >> 4) & 3, e->ctube); }
    }
    if (e->cm & (CM_LID | CM_LTYPE)) {
        void *arr = en_comps(t, "LightWithIdMonoBehaviour", &t_light);
        nl = arr ? ME_I(arr, 0x18) : 0;
        for (int i = 0; i < nl; i++) {
            void *c = ((void **)((char *)arr + 0x20))[i];
            if (!c) continue;
            if (e->cm & CM_LTYPE) {  // LightWithIdMonoBehaviour: _ID 0x20, _lightManager 0x28, _isRegistered 0x30
                void *mgr = *(void **)((char *)c + CH_LMB_MANAGER); void *a[1] = { c };
                bool reg = *(uint8_t *)((char *)c + CH_LMB_REGISTERED) && mgr;
                const MethodInfo *m_un = reg ? p_class_get_method_from_name(p_object_get_class(mgr), "UnregisterLight", 1) : NULL;
                const MethodInfo *m_re = reg ? p_class_get_method_from_name(p_object_get_class(mgr), "RegisterLight", 1) : NULL;
                if (m_un && m_re) invoke("LightWithIdManager.UnregisterLight", m_un, mgr, a);
                ME_I(c, CH_LMB_ID) = e->cltype + 1;
                if (m_un && m_re) invoke("LightWithIdManager.RegisterLight", m_re, mgr, a);
            }
            if ((e->cm & CM_LID) && g_nlid_over < LID_OVER) g_lid_over[g_nlid_over++] = (struct lid_over){ ME_I(c, CH_LMB_ID), e->clid, c };
        }
    }
    if (e->cm & (CM_LID | CM_LTYPE)) {
        static void *t_many;
        void *arr = en_comps(t, "LightWithIds", &t_many);
        for (int i = 0; arr && i < ME_I(arr, 0x18); i++) {
            void *c = ((void **)((char *)arr + 0x20))[i];
            void *set = c ? *(void **)((char *)c + CH_LWS_LIGHTS) : NULL, *mgr = c ? *(void **)((char *)c + CH_LWS_MANAGER) : NULL;  // _lightWithIds, _lightManager
            if (!set) continue;
            const char *kn = cls_name(set); void **items; int count;
            if (strstr(kn, "[]")) { items = (void **)((char *)set + 0x20); count = ME_I(set, 0x18); }
            else if (strstr(kn, "List")) { void *ia = *(void **)((char *)set + 0x10); if (!ia) continue; items = (void **)((char *)ia + 0x20); count = ME_I(set, 0x18); }
            else { static unsigned odd; if (odd++ < 2) slog("Chroma components: LightWithIds keeps its lights in a %s: not handled", kn); continue; }
            for (int j = 0; j < count && j < 4096; j++) {
                void *one = items[j];  // LightWithIds.LightWithId: _lightId 0x10, _isRegistered 0x24
                if (!one) continue;
                if (e->cm & CM_LTYPE) {
                    void *a[1] = { one };
                    bool reg = *(uint8_t *)((char *)one + CH_LWI_REGISTERED) && mgr;
                    const MethodInfo *m_un = reg ? p_class_get_method_from_name(p_object_get_class(mgr), "UnregisterLight", 1) : NULL;
                    const MethodInfo *m_re = reg ? p_class_get_method_from_name(p_object_get_class(mgr), "RegisterLight", 1) : NULL;
                    if (m_un && m_re) invoke("LightWithIdManager.UnregisterLight", m_un, mgr, a);
                    ME_I(one, CH_LWI_ID) = e->cltype + 1;
                    if (m_un && m_re) invoke("LightWithIdManager.RegisterLight", m_re, mgr, a);
                }
                if ((e->cm & CM_LID) && g_nlid_over < LID_OVER) g_lid_over[g_nlid_over++] = (struct lid_over){ ME_I(one, CH_LWI_ID), e->clid, one };
                nl++;
            }
        }
    }
    if (g_cm_logged++ < 8) {
        char nm[64]; obj_name(t, nm, sizeof(nm));
        slog("Chroma components: \"%s\" (parts 0x%x): %d fog, %d tube light, %d light id components set", nm, e->cm, nf, nt, nl);
    }
}
static void en_props(const struct en_entry *e, void *t, float unit) {
    if (e->cm) en_components(e, t);
    if (e->flags & EN_SCALE) en_set(t, "set_localScale", e->scale, 3);
    if (e->flags & EN_POS) { float v[3] = { e->pos[0] * unit, e->pos[1] * unit, e->pos[2] * unit }; en_set(t, "set_position", v, 3); }
    if (e->flags & EN_LPOS) { float v[3] = { e->lpos[0] * unit, e->lpos[1] * unit, e->lpos[2] * unit }; en_set(t, "set_localPosition", v, 3); }
    if (e->flags & EN_ROT) { float q[4]; nx_quat_euler(e->rot, q); en_set(t, "set_rotation", q, 4); }
    if (e->flags & EN_LROT) { float q[4]; nx_quat_euler(e->lrot, q); en_set(t, "set_localRotation", q, 4); }
    if (e->flags & EN_ACTIVE) {
        void *go = call0(t, "get_gameObject");
        const MethodInfo *m = go ? p_class_get_method_from_name(p_object_get_class(go), "SetActive", 1) : NULL;
        bool on = e->active; void *a[1] = { &on };
        if (m) invoke("GameObject.SetActive", m, go, a);
    }
}
// A material for a shape, as the mod makes it: a new material with one of the game's shaders and a colour.
// ASSUMED: the shader names of the PC game exist here ("Custom/SimpleLit", "Custom/OpaqueNeonLight",
//   "Custom/TransparentNeonLight"); when Shader.Find gives nothing the shape keeps the material Unity gave it.
static void *en_material(uint8_t shader, const float *col, uint8_t kwset) {
    static void *sh[4]; static bool tried[4];
    static Il2CppClass *k_mat; static const MethodInfo *m_find, *m_make, *m_col, *m_kw, *m_id, *m_float;
    float c4[4]; memcpy(c4, col, 16);
    if (shader > 3) shader = 0;
    // As in the mod: the Standard shader with an empty keyword list is the Glowing material with the colour's alpha
    // at 0 (the look such a material had in old game versions: a flat colour that does not take light).
    bool flat = shader == 0 && kwset && kwset <= KW_SETS && g_kw[kwset - 1].n == 0;
    if (flat) { shader = 3; kwset = 0; c4[3] = 0; }
    if (!k_mat) {
        Il2CppClass *ks = find_class_any("UnityEngine.Shader");
        k_mat = find_class_any("UnityEngine.Material");
        m_find = ks ? p_class_get_method_from_name(ks, "Find", 1) : NULL;
        m_make = k_mat ? p_class_get_method_from_name(k_mat, "CreateWithShader", 2) : NULL;
        m_col = k_mat ? p_class_get_method_from_name(k_mat, "set_color", 1) : NULL;
        m_kw = k_mat ? p_class_get_method_from_name(k_mat, "EnableKeyword", 1) : NULL;
        m_id = ks ? p_class_get_method_from_name(ks, "PropertyToID", 1) : NULL;
        m_float = k_mat ? p_class_get_method_from_name(k_mat, "SetFloatImpl", 2) : NULL;
    }
    if (!k_mat || !m_find || !m_make || !m_col) return NULL;
    if (!tried[shader]) {
        static const char *const names[4] = { "Custom/SimpleLit", "Custom/OpaqueNeonLight", "Custom/TransparentNeonLight", "Custom/Glowing" };
        void *a[1] = { p_string_new(names[shader]) };
        tried[shader] = true;
        sh[shader] = invoke("Shader.Find", m_find, NULL, a);
        if (!sh[shader]) {  // Shader.Find does not see every shader of the build: look among the loaded ones
            Il2CppClass *ks = find_class_any("UnityEngine.Shader");
            void *type = ks ? p_type_get_object(p_class_get_type(ks)) : NULL, *args[1] = { type };
            void *arr = type ? invoke("Resources.FindObjectsOfTypeAll", m_FindObjectsOfTypeAll, NULL, args) : NULL;
            int n = arr ? (int)*(uintptr_t *)((char *)arr + 0x18) : 0;
            for (int i = 0; i < n; i++) {
                void *one = ((void **)((char *)arr + 0x20))[i]; char nm[96];
                if (!one) continue;
                obj_name(one, nm, sizeof(nm));
                if (!sh[shader] && !strcmp(nm, names[shader])) sh[shader] = one;
            }
        }
        if (sh[shader]) p_gchandle_new(sh[shader], false);  // kept for good: the plugin holds the pointer
        slog("Chroma geometry: shader %s %s", names[shader], sh[shader] ? "found" : "NOT FOUND");
    }
    if (!sh[shader] && shader == 3) return flat ? en_material(0, col, 0xFF) : en_material(0, col, kwset);  // no such shader here
    if (!sh[shader]) return NULL;
    void *mat = p_object_new(k_mat);
    if (!mat) return NULL;
    void *a2[2] = { mat, sh[shader] };
    invoke("Material.CreateWithShader", m_make, NULL, a2);
    void *a1[1] = { c4 };
    invoke("Material.set_color", m_col, mat, a1);
    if ((shader == 0 || shader == 3) && m_id && m_float) {  // as in the mod: no metal look; the glowing material takes no fog
        void *an[1] = { p_string_new(shader == 0 ? "_Metallic" : "_FogStartOffset") };
        Il2CppObject *oid = invoke("Shader.PropertyToID", m_id, NULL, an);
        int id = oid ? *(int *)((char *)oid + 0x10) : 0; float v = shader == 0 ? 0 : __builtin_inff();
        void *af[2] = { &id, &v };
        if (oid) invoke("Material.SetFloatImpl", m_float, mat, af);
    }
    if (kwset && kwset <= KW_SETS) {
        static const MethodInfo *m_set;
        if (!m_set) m_set = p_class_get_method_from_name(k_mat, "set_shaderKeywords", 1);
        const char *items[KW_MAX];
        for (unsigned i = 0; i < g_kw[kwset - 1].n; i++) items[i] = g_kw[kwset - 1].kw[i];
        void *ak[1] = { str_array(items, g_kw[kwset - 1].n) };
        if (m_set && ak[0]) invoke("Material.set_shaderKeywords", m_set, mat, ak);
        static unsigned logged;
        if (logged++ < 4) slog("Chroma geometry: material gets %u shader keywords from the map (first \"%s\")", g_kw[kwset - 1].n, g_kw[kwset - 1].n ? g_kw[kwset - 1].kw[0] : "");
    } else if (shader == 0 && m_kw) {
        static const char *const kw[] = { "DIFFUSE", "ENABLE_DIFFUSE", "ENABLE_FOG", "ENABLE_HEIGHT_FOG", "ENABLE_SPECULAR", "FOG", "HEIGHT_FOG",
                                          "REFLECTION_PROBE_BOX_PROJECTION", "SPECULAR", "_EMISSION", "_ENABLE_FOG_TINT", "_RIMLIGHT_NONE" };
        for (unsigned i = 0; i < sizeof(kw) / sizeof(*kw); i++) { void *ak[1] = { p_string_new(kw[i]) }; invoke("Material.EnableKeyword", m_kw, mat, ak); }
    }
    return mat;
}
// Makes the shape of one entry under the environment's root object (so it goes away with the level). Returns its
// transform.
enum { EN_SHAPES = 3000 };
typedef struct { float x, y, z; } an_v3;
typedef struct { float x, y, z, w; } an_q;
static struct { bool ready; an_v3 (*get_pos)(void *, const MethodInfo *); void (*set_pos)(void *, an_v3, const MethodInfo *);
                void (*set_rot)(void *, an_q, const MethodInfo *); void (*set_scale)(void *, an_v3, const MethodInfo *);
                void *(*get_tr)(void *, const MethodInfo *);
                const MethodInfo *m_get_pos, *m_set_pos, *m_set_rot, *m_set_scale, *m_get_tr; } g_tr;
static bool an_transform_api(void *component) {
    if (g_tr.ready) return true;
    g_tr.m_get_tr = p_class_get_method_from_name(p_object_get_class(component), "get_transform", 0);
    void *tr = g_tr.m_get_tr ? invoke("get_transform", g_tr.m_get_tr, component, NULL) : NULL;
    if (!tr) return false;
    Il2CppClass *k = p_object_get_class(tr);
    g_tr.m_get_pos = p_class_get_method_from_name(k, "get_localPosition", 0);
    g_tr.m_set_pos = p_class_get_method_from_name(k, "set_localPosition", 1);
    g_tr.m_set_rot = p_class_get_method_from_name(k, "set_localRotation", 1);
    g_tr.m_set_scale = p_class_get_method_from_name(k, "set_localScale", 1);
    if (!g_tr.m_get_pos || !g_tr.m_set_pos || !g_tr.m_set_rot || !g_tr.m_set_scale) return false;
    // the first field of a MethodInfo is the address of the compiled method
    g_tr.get_tr = *(void **)g_tr.m_get_tr; g_tr.get_pos = *(void **)g_tr.m_get_pos; g_tr.set_pos = *(void **)g_tr.m_set_pos;
    g_tr.set_rot = *(void **)g_tr.m_set_rot; g_tr.set_scale = *(void **)g_tr.m_set_scale;
    g_tr.ready = g_tr.get_tr && g_tr.get_pos && g_tr.set_pos && g_tr.set_rot && g_tr.set_scale;
    slog("Noodle animation: transform methods %s (get_transform %p, set_localPosition %p)", g_tr.ready ? "ready" : "MISSING",
         (void *)g_tr.get_tr, (void *)g_tr.set_pos);
    return g_tr.ready;
}
// A shape with a light shader becomes a light of the game, as in the mod: it gets a TubeBloomPrePassLight, a
// ParametricBoxController that draws it and a TubeBloomPrePassLightWithId that takes the colour of a light group.
// The three are added while the object is switched off, so that they start with their fields set. What the game
// cannot give them here (it injects them on PC) is copied from lights of the environment: the light manager and
// the light type. The box controller sets the object's scale and position from the light's width and length each
// time it refreshes; hk_BoxRefresh puts back what the map gave (the mod patches the same function).
// The light starts in group 0 and dark; `components.ILightWithId` moves it to a group and gives it an id.
enum { GEO_BOXES = 512 };
static void *g_geo_box[GEO_BOXES];
static int g_ngeo_box;
static void *g_geo_mgr, *g_geo_tube;
static unsigned g_geo_light_logged;
typedef void (*BoxRefresh_t)(void *self, void *mi);
static BoxRefresh_t o_BoxRefresh;
static void hk_BoxRefresh(void *self, void *mi) {
    int mine = -1;
    for (int i = 0; !g_muted && i < g_ngeo_box && mine < 0; i++) if (g_geo_box[i] == self) mine = i;
    if (mine < 0 || !self || !g_tr.ready) { o_BoxRefresh(self, mi); return; }
    void *tr = g_tr.get_tr(self, g_tr.m_get_tr);
    static const MethodInfo *m_gs; static an_v3 (*gs)(void *, const MethodInfo *);
    if (tr && !m_gs) { m_gs = p_class_get_method_from_name(p_object_get_class(tr), "get_localScale", 0); gs = m_gs ? *(void **)m_gs : NULL; }
    if (!tr || !gs) { o_BoxRefresh(self, mi); return; }
    an_v3 pos = g_tr.get_pos(tr, g_tr.m_get_pos), sc = gs(tr, m_gs);
    o_BoxRefresh(self, mi);
    g_tr.set_pos(tr, pos, g_tr.m_set_pos); g_tr.set_scale(tr, sc, g_tr.m_set_scale);
}
static void en_shape_light(void *go, void *t, void *rend) {
    static const MethodInfo *m_add, *m_active;
    static void *t_tube, *t_box, *t_lw, *t_any_tube, *t_any_light;
    if (!m_add) {
        Il2CppClass *kg = p_object_get_class(go), *k;
        m_add = p_class_get_method_from_name(kg, "AddComponent", 1); m_active = p_class_get_method_from_name(kg, "SetActive", 1);
        if ((k = find_class_any("TubeBloomPrePassLight"))) t_tube = p_type_get_object(p_class_get_type(k));
        if ((k = find_class_any("ParametricBoxController"))) t_box = p_type_get_object(p_class_get_type(k));
        if ((k = find_class_any("TubeBloomPrePassLightWithId"))) t_lw = p_type_get_object(p_class_get_type(k));
    }
    if (!g_geo_tube) { void *arr = en_comps(g_ens.root, "TubeBloomPrePassLight", &t_any_tube); if (arr && ME_I(arr, 0x18) > 0) g_geo_tube = ((void **)((char *)arr + 0x20))[0]; }
    if (!g_geo_mgr) {
        void *arr = en_comps(g_ens.root, "LightWithIdMonoBehaviour", &t_any_light);
        for (int i = 0; arr && i < ME_I(arr, 0x18) && !g_geo_mgr; i++) { void *c = ((void **)((char *)arr + 0x20))[i]; if (c) g_geo_mgr = *(void **)((char *)c + CH_LMB_MANAGER); }
    }
    bool ok = m_add && m_active && t_tube && t_box && t_lw && g_geo_tube && g_geo_mgr && rend && g_ngeo_box < GEO_BOXES && an_transform_api(t);
    if (ok) {
        bool off = false, on = true; void *a0[1] = { &off }, *a1[1] = { &on }, *at[1] = { t_tube }, *ab[1] = { t_box }, *al[1] = { t_lw };
        invoke("GameObject.SetActive", m_active, go, a0);
        void *tube = invoke("GameObject.AddComponent", m_add, go, at), *box = invoke("GameObject.AddComponent", m_add, go, ab);
        void *lw = tube && box ? invoke("GameObject.AddComponent", m_add, go, al) : NULL;
        if (tube && box && lw) {
            *(void **)((char *)box + EN_BOX_RENDERER) = rend;                              // ParametricBoxController._meshRenderer
            *(void **)((char *)tube + EN_TUBE_POSTPROCESS) = *(void **)((char *)g_geo_tube + EN_TUBE_POSTPROCESS);  // _mainEffectPostProcessEnabled
            *(void **)((char *)tube + EN_BPL_TYPE) = *(void **)((char *)g_geo_tube + EN_BPL_TYPE);  // BloomPrePassLight._lightType
            *(void **)((char *)tube + EN_BPL_REG_TYPE) = *(void **)((char *)g_geo_tube + EN_BPL_REG_TYPE);  // ._registeredWithLightType
            *(void **)((char *)tube + EN_TUBE_BOX) = box;                                  // _parametricBoxController
            *(void **)((char *)lw + EN_TLW_TUBE) = tube;                                   // TubeBloomPrePassLightWithId._tubeBloomPrePassLight
            *(void **)((char *)lw + CH_LMB_MANAGER) = g_geo_mgr;                           // LightWithIdMonoBehaviour._lightManager
            g_geo_box[g_ngeo_box++] = box;
        } else ok = false;
        invoke("GameObject.SetActive", m_active, go, a1);
    }
    if (g_geo_light_logged++ < 4) slog("Chroma geometry: light shape %s (environment light %p, light manager %p)", ok ? "is a light of the game" : "stays a plain shape",
                                       g_geo_tube, g_geo_mgr);
}
// The mod's triangle: corners (-0.5,-0.5) (0.5,-0.5) (0,0.5) in the plane z = 0. Made once per level start.
static void *g_tri_mesh; static uint32_t g_tri_handle;
static void *en_triangle(void) {
    if (g_tri_mesh) return g_tri_mesh;
    Il2CppClass *km = find_class_any("UnityEngine.Mesh"), *k3 = find_class_any("UnityEngine.Vector3"), *k2 = find_class_any("UnityEngine.Vector2"),
                *ki = find_class_any("System.Int32");
    if (!km || !k3 || !k2 || !ki) return NULL;
    const MethodInfo *m_ctor = p_class_get_method_from_name(km, ".ctor", 0), *m_v = p_class_get_method_from_name(km, "set_vertices", 1),
                     *m_uv = p_class_get_method_from_name(km, "set_uv", 1), *m_t = p_class_get_method_from_name(km, "set_triangles", 1),
                     *m_n = p_class_get_method_from_name(km, "RecalculateNormals", 0), *m_b = p_class_get_method_from_name(km, "RecalculateBounds", 0);
    if (!m_ctor || !m_v || !m_uv || !m_t) return NULL;
    void *mesh = p_object_new(km);
    if (!mesh) return NULL;
    invoke("Mesh.ctor", m_ctor, mesh, NULL);
    void *av = p_array_new(k3, 3), *au = p_array_new(k2, 3), *at = p_array_new(ki, 3);
    if (!av || !au || !at) return NULL;
    static const float v[9] = { -0.5f, -0.5f, 0, 0.5f, -0.5f, 0, 0, 0.5f, 0 }, uv[6] = { 0, 0, 1, 0, 0.5f, 1 };
    static const int32_t tri[3] = { 0, 1, 2 };
    memcpy((char *)av + 0x20, v, sizeof(v)); memcpy((char *)au + 0x20, uv, sizeof(uv)); memcpy((char *)at + 0x20, tri, sizeof(tri));
    void *a1[1] = { av }, *a2[1] = { au }, *a3[1] = { at };
    invoke("Mesh.set_vertices", m_v, mesh, a1); invoke("Mesh.set_uv", m_uv, mesh, a2); invoke("Mesh.set_triangles", m_t, mesh, a3);
    if (m_b) invoke("Mesh.RecalculateBounds", m_b, mesh, NULL);
    if (m_n) invoke("Mesh.RecalculateNormals", m_n, mesh, NULL);
    g_tri_handle = p_gchandle_new(mesh, false);
    return g_tri_mesh = mesh;
}
static void *en_shape(const struct en_entry *e) {
    static const MethodInfo *m_prim, *m_parent, *m_gcic, *m_setmat, *m_enable;
    static void *t_rend, *t_coll;
    if (!g_ens.root) return NULL;
    if (!m_prim) {
        Il2CppClass *kg = find_class_any("UnityEngine.GameObject"), *k;
        m_prim = kg ? p_class_get_method_from_name(kg, "CreatePrimitive", 1) : NULL;
        if ((k = find_class_any("UnityEngine.MeshRenderer"))) t_rend = p_type_get_object(p_class_get_type(k));
        if ((k = find_class_any("UnityEngine.Collider"))) t_coll = p_type_get_object(p_class_get_type(k));
    }
    if (!m_prim) return NULL;
    int type = e->geo - 1; void *a[1] = { &type };
    void *go = invoke("GameObject.CreatePrimitive", m_prim, NULL, a);
    void *t = go ? call0(go, "get_transform") : NULL;
    if (!t) return NULL;
    if (!m_parent) m_parent = p_class_get_method_from_name(p_object_get_class(t), "SetParent", 1);
    if (!m_gcic) m_gcic = p_class_get_method_from_name(p_object_get_class(t), "GetComponentInChildren", 2);
    void *ap[1] = { g_ens.root };
    if (m_parent) invoke("Transform.SetParent", m_parent, t, ap);
    bool yes = true;
    void *ar[2] = { t_rend, &yes }, *ac[2] = { t_coll, &yes };
    void *rend = t_rend && m_gcic ? invoke("GetComponentInChildren", m_gcic, t, ar) : NULL;
    void *coll = t_coll && m_gcic ? invoke("GetComponentInChildren", m_gcic, t, ac) : NULL;
    if (coll) {  // the mod removes the collider unless the map asks for collision
        if (!m_enable) m_enable = p_class_get_method_from_name(p_object_get_class(coll), "set_enabled", 1);
        bool off = false; void *ae[1] = { &off };
        if (m_enable) invoke("Collider.set_enabled", m_enable, coll, ae);
    }
    if (e->gtri) {
        static void *t_filter; static const MethodInfo *m_setmesh;
        if (!t_filter) { Il2CppClass *k = find_class_any("UnityEngine.MeshFilter"); if (k) t_filter = p_type_get_object(p_class_get_type(k)); }
        void *af[2] = { t_filter, &yes };
        void *filter = t_filter && m_gcic ? invoke("GetComponentInChildren", m_gcic, t, af) : NULL, *mesh = filter ? en_triangle() : NULL;
        if (filter && !m_setmesh) m_setmesh = p_class_get_method_from_name(p_object_get_class(filter), "set_sharedMesh", 1);
        void *am[1] = { mesh };
        if (mesh && m_setmesh) invoke("MeshFilter.set_sharedMesh", m_setmesh, filter, am);
        slog("Chroma geometry: triangle mesh %s", mesh && m_setmesh ? "set" : "NOT set (a quad stays)");
    }
    void *mat = NULL;
    if (e->gmat) {  // a named material: made once, shared by its shapes
        uint16_t id = mat_find(e->id, (int)strlen(e->id));
        if (id) {
            if (!g_mat[id - 1].obj && (g_mat[id - 1].obj = en_material(g_mat[id - 1].shader, g_mat[id - 1].col, g_mat[id - 1].kw)))
                g_mat_handle[id - 1] = p_gchandle_new(g_mat[id - 1].obj, false);
            mat = g_mat[id - 1].obj;
        }
    } else mat = en_material(e->gshader, e->gcol, e->gkw);
    if (rend && mat) {
        if (!m_setmat) m_setmat = p_class_get_method_from_name(p_object_get_class(rend), "set_sharedMaterial", 1);
        void *am[1] = { mat };
        if (m_setmat) invoke("Renderer.set_sharedMaterial", m_setmat, rend, am);
    }
    uint8_t shader = e->gshader;
    if (e->gmat) { uint16_t id = mat_find(e->id, (int)strlen(e->id)); shader = id ? g_mat[id - 1].shader : 0; }
    if (shader && rend && o_BoxRefresh) en_shape_light(go, t, rend);
    return t;
}
static void en_apply(void) {
    if (!g_en.n) return;
    if (!fx_mine()) { slog("Chroma environment: not applied, the running level \"%s\" is not the parsed one \"%s\"", g_cur_level, g_fx_level); return; }
    uint64_t t0 = sceKernelGetProcessTime();
    // The objects are listed by walking down from the root objects of the two scenes that count: the scene of the
    // active object named "Environment", and the scene of the ring clones, which the game spawns as root objects of
    // its gameplay scene (VERIFIED on the console; the mod calls it "GameCore"). The walk uses direct calls and
    // touches only these objects (about 2200 of the 9000 transforms that exist), which is what made the first
    // version slow: it asked every transform for its parent, name and index through the slow call path.
    static const MethodInfo *m_find;
    static Il2CppClass *k_go;
    if (!k_go) { k_go = find_class_any("UnityEngine.GameObject"); m_find = k_go ? p_class_get_method_from_name(k_go, "Find", 1) : NULL; }
    void *a_env[1] = { p_string_new("Environment") }, *a_core[1] = { p_string_new("GameCore") };
    void *go_env = m_find ? invoke("GameObject.Find", m_find, NULL, a_env) : NULL;
    static const MethodInfo *m_scene;
    if (!m_scene) { Il2CppClass *k = find_class_any("UnityEngine.SceneManagement.SceneManager"); m_scene = k ? p_class_get_method_from_name(k, "GetSceneByName", 1) : NULL; }
    void *t_env = go_env ? call0(go_env, "get_transform") : NULL;
    if (!t_env || !en_api(t_env)) { slog("Chroma environment: no active \"Environment\" object, nothing applied"); return; }
    memset(&g_ens, 0, sizeof(g_ens));
    g_ens.room = 40960;  // listed objects and the copies made by `_duplicate`
    g_ens.tr = bm_alloc((size_t)g_ens.room * sizeof(void *));
    for (g_ens.hcap = 1024; g_ens.hcap < (unsigned)g_ens.room * 2; g_ens.hcap *= 2) {}
    g_ens.hash = bm_alloc((size_t)g_ens.hcap * 4); g_ens.off = bm_alloc((size_t)g_ens.room * 4);
    g_ens.rank = bm_alloc((size_t)g_ens.room * 4);
    g_ens.cap = 262144; g_ens.buf = bm_alloc(g_ens.cap); g_ens.len = 2;  // offsets 0 and 1 have a meaning
    if (!g_ens.tr || !g_ens.hash || !g_ens.off || !g_ens.buf || !g_ens.rank) {
        bm_free(g_ens.tr); bm_free(g_ens.hash); bm_free(g_ens.off); bm_free(g_ens.buf); bm_free(g_ens.rank);
        slog("Chroma environment: no memory"); return;
    }
    memset(g_ens.hash, 0xFF, (size_t)g_ens.hcap * 4);
    memset(g_ens.rank, 0xFF, (size_t)g_ens.room * 4);
    g_ens.root = t_env;
    Il2CppObject *sc_env = call0(go_env, "get_scene"), *sc_core = m_scene ? invoke("SceneManager.GetSceneByName", m_scene, NULL, a_core) : NULL;
    g_ens.scene = sc_env ? *(int32_t *)((char *)sc_env + 0x10) : 0;
    g_ens.core = sc_core ? *(int32_t *)((char *)sc_core + 0x10) : 0;
    if (g_ens.core == g_ens.scene) g_ens.core = 0;
    // the environment's scene: its root objects in their order
    // Scene is a struct: its methods take the address of the data inside the boxed object.
    const MethodInfo *m_roots = sc_env ? p_class_get_method_from_name(p_object_get_class(sc_env), "GetRootGameObjects", 0) : NULL;
    void *roots = m_roots ? invoke("Scene.GetRootGameObjects", m_roots, (char *)sc_env + 0x10, NULL) : NULL;
    int nroots = roots ? ME_I(roots, 0x18) : 0;
    for (int r = 0; r < nroots; r++) {
        void *go = ((void **)((char *)roots + 0x20))[r];
        void *t = go ? call0(go, "get_transform") : NULL;
        Il2CppObject *sib = t ? call0(t, "GetSiblingIndex") : NULL;
        en_walk(t, 0, "Scene", sib ? *(int32_t *)((char *)sib + 0x10) : r, 0);
    }
    int env_roots = nroots;
    if (!nroots) en_walk(t_env, 0, "Scene", 0, 0);
    // The gameplay scene: the game reports sibling index 0 for all its root objects (seen on the console), so they
    // are numbered in the order they were made. ASSUMED: a later object has a lower instance id (ids of objects made
    // at run time are negative and count down), which gives the rings the order along the track.
    roots = g_ens.core && sc_core && m_roots ? invoke("Scene.GetRootGameObjects", m_roots, (char *)sc_core + 0x10, NULL) : NULL;
    nroots = roots ? ME_I(roots, 0x18) : 0;
    if (nroots > 0) {
        int32_t *ids = bm_alloc((size_t)nroots * 4); void **ts = bm_alloc((size_t)nroots * sizeof(void *));
        for (int r = 0; ids && ts && r < nroots; r++) {
            void *go = ((void **)((char *)roots + 0x20))[r];
            ts[r] = go ? call0(go, "get_transform") : NULL;
            Il2CppObject *id = ts[r] ? call0(ts[r], "GetInstanceID") : NULL;
            ids[r] = id ? *(int32_t *)((char *)id + 0x10) : 0;
        }
        for (int r = 0; ids && ts && r < nroots; r++) {
            int rank = 0;
            for (int j = 0; j < nroots; j++) if (ts[j] && ids[j] > ids[r]) rank++;
            int first = g_ens.n;
            en_walk(ts[r], 0, "GameCore", rank, 0);
            if (g_ens.n > first) g_ens.rank[first] = rank;  // en_path of a copy made later reads it
        }
        bm_free(ids); bm_free(ts);
    }
    int n = g_ens.n, in_scene = g_ens.n;
    slog("Chroma environment: scene %d has %d root objects, gameplay scene %d has %d", g_ens.scene, env_roots, g_ens.core, nroots);
    uint64_t t_scan = sceKernelGetProcessTime();
    unsigned changed = 0, no_match = 0, copies = 0, tracked = 0;
    float unit = g_en.v2 ? 0.6f : 1.0f;
    static const MethodInfo *m_clone, *m_clone_root;
    if (!m_clone) {
        Il2CppClass *ko = find_class_any("UnityEngine.Object");
        m_clone = ko ? p_class_get_method_from_name(ko, "Internal_CloneSingleWithParent", 3) : NULL;
        m_clone_root = ko ? p_class_get_method_from_name(ko, "Internal_CloneSingle", 1) : NULL;
    }
    en_tracked_reset();
    if (g_tri_handle) { p_gchandle_free(g_tri_handle); g_tri_handle = 0; }
    g_tri_mesh = NULL; g_ngeo_box = 0; g_geo_mgr = g_geo_tube = NULL; g_geo_light_logged = 0;
    for (unsigned i = 0; i < MAT_MAX; i++) {  // the materials of the last level are no longer used
        if (g_mat_handle[i]) { p_gchandle_free(g_mat_handle[i]); g_mat_handle[i] = 0; }
        if (i < g_nmat) g_mat[i].obj = NULL;
    }
    unsigned shapes = 0, shape_fail = 0;
    for (unsigned k = 0; k < g_en.n; k++) {
        const struct en_entry *e = &g_en.e[k];
        unsigned hits = 0;
        uint64_t te = sceKernelGetProcessTime();
        if (e->geo) {
            void *t = shapes < EN_SHAPES ? en_shape(e) : NULL;
            if (!t) { shape_fail++; continue; }
            shapes++;
            en_props(e, t, unit);
            if (k < 8) slog("Chroma environment: entry %u (a shape) took %lu us", k, (unsigned long)(sceKernelGetProcessTime() - te));
            if (e->track && g_en_ntracked < EN_TRACKED) { g_en_tracked[g_en_ntracked].t = t; g_en_tracked[g_en_ntracked++].track = e->track; tracked++; }
            continue;
        }
        int limit = g_ens.n;  // copies made by this entry are not matched by it
        char must[64] = "";
        if (e->method == EN_REGEX) re_literal(e->id, must, sizeof(must));
        for (int i = 0; i < limit; i++) {
            uint32_t po = g_ens.off[i];
            if (po < 2 || (must[0] && !strstr(g_ens.buf + po, must)) || !en_match(e, g_ens.buf + po)) continue;
            hits++;
            void *targets[201]; int nt = 0;
            if (!e->dup) targets[nt++] = g_ens.tr[i];
            for (int d = 0; d < e->dup; d++) {  // the copies take the entry's properties, the original stays as it is
                void *go = call0(g_ens.tr[i], "get_gameObject"), *parent = call0(g_ens.tr[i], "get_parent"), *copy = NULL;
                bool stays = true; void *a3[3] = { go, parent, &stays }, *a1[1] = { go };
                if (go && parent && m_clone) copy = invoke("Object.Internal_CloneSingleWithParent", m_clone, NULL, a3);
                else if (go && !parent && m_clone_root) copy = invoke("Object.Internal_CloneSingle", m_clone_root, NULL, a1);
                void *ct = copy ? call0(copy, "get_transform") : NULL;
                if (!ct) continue;
                copies++; targets[nt++] = ct;
                en_add_tree(ct, 0);
            }
            for (int ti = 0; ti < nt; ti++) {
                void *t = targets[ti];
                en_props(e, t, unit);
                if (e->track && g_en_ntracked < EN_TRACKED) { g_en_tracked[g_en_ntracked].t = t; g_en_tracked[g_en_ntracked++].track = e->track; tracked++; }
            }
        }
        changed += hits;
        if (!hits) no_match++;
        if (k < 8) slog("Chroma environment: entry %u \"%.60s\" (method %d, flags 0x%x, %u copies each, track %u) -> %u objects, %lu us", k, e->id, e->method,
                        e->flags, e->dup, e->track, hits, (unsigned long)(sceKernelGetProcessTime() - te));
    }
    if (copies || tracked || shapes || shape_fail) slog("Chroma environment: %u copies made, %u shapes made (%u failed), %u objects follow a track", copies, shapes, shape_fail, tracked);
    slog("Chroma environment: %u entries on %d environment objects (of %d transforms): %u changes, %u entries matched nothing; %u entries "
         "had parts NOT SUPPORTED; took %lu ms (listing %lu ms)", g_en.n, in_scene, n, changed, no_match, g_en.other,
         (unsigned long)((sceKernelGetProcessTime() - t0) / 1000), (unsigned long)((t_scan - t0) / 1000));
    if (file_exists("/data/BeatSaberCustomSongs/envdump")) {  // test aid: where the ring clones live
        int shown = 0;
        for (int i = 0; i < n && shown < 4; i++) {
            char nm[96], line[400] = ""; int len = 0;
            if (!g_ens.tr[i]) continue;
            obj_name(g_ens.tr[i], nm, sizeof(nm));
            if (!strstr(nm, "Ring(Clone)")) continue;
            void *go = call0(g_ens.tr[i], "get_gameObject");
            Il2CppObject *sc = go ? call0(go, "get_scene") : NULL;
            for (void *t = g_ens.tr[i]; t && len < 300; t = call0(t, "get_parent")) { obj_name(t, nm, sizeof(nm)); len += snprintf(line + len, sizeof(line) - len, "%s < ", nm); }
            slog("env ring: scene %d (environment scene %d), active %d: %s", sc ? *(int32_t *)((char *)sc + 0x10) : 0, g_ens.scene, go ? call0_bool(go, "get_activeInHierarchy") : 0, line);
            shown++;
        }
    }
    if (file_exists("/data/BeatSaberCustomSongs/envdump"))  // test aid: every path of the environment
        for (int i = 0; i < n; i++) if (g_ens.off[i] >= 2) slog("env: %s", g_ens.buf + g_ens.off[i]);
    bm_free(g_ens.hash); bm_free(g_ens.off); bm_free(g_ens.buf); bm_free(g_ens.rank); bm_free(g_ens.tr);
}
// PS4 ONLY, not in the mod: a wall that never gets thicker than 4 cm on two of its sides (wall art: lines a few
// millimetres thick) is drawn without its translucent fill and its depth pass. Both are hidden inside the wall's frame at that
// thickness, and they are half of the wall's draw calls (measured on a map with 500 such walls alive: 1.7 ms of the
// frame). The renderers are found once per wall object and switched back on when the pooled wall is reused for a
// normal wall. A wall on a track is left alone (its scale is not known ahead). Switch off with `perf 64`.
enum { PF_WR = 4096, PF_HID = 4096 };
static void *g_hid[PF_HID];  // walls whose scale was set to nothing because they are dissolved (one per slot; a clash only costs a call)
static unsigned g_pf_skipped;
static struct { void *wall, *r[2]; uint8_t off; } g_wr[PF_WR];
static unsigned g_wr_n, g_wr_thin;
static void pf_thin(void *self, const struct nx_entry *e) {
    bool thin = false;
    float m[3];
    if (e && g_nx_noodle && !e->track[0] && an_max_scale(e->anim, m)) {
        // a line: thin on two sides. A sheet (thin on one side only) shows its fill on its two large faces.
        float least = 1e9f, second = 1e9f;
        for (int k = 0; k < 3; k++) {
            float d = fabsf(ME_F(self, k == 0 ? OC_WIDTH : k == 1 ? OC_HEIGHT : OC_LENGTH)) * m[k];
            if (d < least) { second = least; least = d; } else if (d < second) second = d;
        }
        thin = second < 0.04f;
    }
    unsigned h = (unsigned)(((uintptr_t)self >> 4) * 2654435761u) & (PF_WR - 1), probes = 0;
    while (g_wr[h].wall && g_wr[h].wall != self && probes++ < 64) h = (h + 1) & (PF_WR - 1);
    static const MethodInfo *m_all, *m_en; static void *t_rend;
    if (g_wr[h].wall != self) {
        if (!thin || g_wr[h].wall || g_wr_n >= PF_WR / 2) return;  // a normal wall that was never changed, or no room
        if (!t_rend) { Il2CppClass *k = find_class_any("UnityEngine.Renderer"); if (k) t_rend = p_type_get_object(p_class_get_type(k)); }
        if (!m_all) m_all = p_class_get_method_from_name(p_object_get_class(self), "GetComponentsInChildren", 2);
        bool inactive = true; void *a[2] = { t_rend, &inactive };
        void *arr = t_rend && m_all ? invoke("GetComponentsInChildren", m_all, self, a) : NULL;
        int n = arr ? ME_I(arr, 0x18) : 0;
        void *core = NULL, *depth = NULL;
        for (int i = 0; i < n && i < 32; i++) {
            void *r = ((void **)((char *)arr + 0x20))[i]; char name[64];
            if (!r) continue;
            obj_name(r, name, sizeof(name));
            if (!core && strstr(name, "Core")) core = r; else if (!depth && strstr(name, "DepthWrite")) depth = r;
        }
        if (!core && !depth) return;
        g_wr[h].wall = self; g_wr[h].r[0] = core; g_wr[h].r[1] = depth; g_wr[h].off = 0; g_wr_n++;
    }
    if (g_wr[h].off == (uint8_t)thin) return;
    for (int k = 0; k < 2; k++) {
        void *r = g_wr[h].r[k];
        if (!r) continue;
        if (!m_en) m_en = p_class_get_method_from_name(p_object_get_class(r), "set_enabled", 1);
        bool on = !thin; void *b[1] = { &on };
        if (m_en) invoke("Renderer.set_enabled", m_en, r, b);
    }
    g_wr[h].off = (uint8_t)thin;
    if (thin && g_wr_thin++ == 0) slog("wall performance: thin walls are drawn without fill and depth pass (first one: sides %.3f %.3f %.3f m, largest scale %.1f %.1f %.1f)",
                                       ME_F(self, OC_WIDTH), ME_F(self, OC_HEIGHT), ME_F(self, OC_LENGTH), m[0], m[1], m[2]);
}
static void hk_MvInit(void *self, float start_half, float max_half, float njs, float min_rel, float bpm, int type, float value,
                      mv_vec3 centre, mv_vec3 forward, void *mi) {
    o_MvInit(self, start_half, max_half, njs, min_rel, bpm, type, value, centre, forward, mi);
    en_tracked_reset();
    g_ds_reset = true;
    if (g_wr_n) { slog("wall performance: %u wall objects had their renderers looked up, %u times a thin wall was set", g_wr_n, g_wr_thin); memset(g_wr, 0, sizeof(g_wr)); }
    g_wr_n = g_wr_thin = 0;
    if (g_pf_skipped) slog("wall performance: %u wall updates of hidden walls were skipped in the last level", g_pf_skipped);
    g_pf_skipped = 0; memset(g_hid, 0, sizeof(g_hid));
    g_en_pending = true;  // applied at the first frame of the song: by then the scene has spawned its rings
    for (int i = 0; i < g_mv.nclone; i++) if (g_mv.clone[i].handle) p_gchandle_free(g_mv.clone[i].handle);
    if (g_mv.swapped) slog("Noodle movement: previous level used %d providers, %u components switched, %u switched back, %u refused",
                           g_mv.nclone, g_mv.swapped, g_mv.restored, g_mv.refused);
    memset(&g_mv, 0, sizeof(g_mv));
    g_an_wait_notes = false;
    if (!self || !g_nx_noodle) return;
    g_mv.real = self; g_mv.start_half = start_half; g_mv.max_half = max_half; g_mv.njs = njs; g_mv.bpm = bpm; g_mv.value = value;
    g_mv.type = type;
    // The longest flight of an object with its own values decides how early the game must spawn.
    // Every object of the level is made this early and waits, so the time is limited. 20 s was too short: wall art
    // that hangs in view for a minute (half jump of 50 s) showed up half a minute late against the PC game.
    enum { MV_AHEAD_MAX = 90 };
    float need = 0; unsigned own = 0;
    for (unsigned i = 0; i < NX_SLOTS; i++) {
        const struct nx_entry *e = &g_nx_tab[i];
        if (!e->key || !(e->flags & (NX_F_NJS | NX_F_OFFSET))) continue;
        float n, hb, half = mv_half_duration(e->flags & NX_F_NJS, e->njs, e->flags & NX_F_OFFSET, e->off, &n, &hb);
        if (half + 0.5f > need) need = half + 0.5f;
        own++;
    }
    float ahead = ME_F(self, MV_SPAWN_AHEAD);
    g_mv.own = own;
    if (need > MV_AHEAD_MAX) need = MV_AHEAD_MAX;
    if (own) slog("Noodle movement: level speed %.2f, bpm %.1f, type %d value %.2f, spawn ahead %.3f s; %u objects with own speed or "
                  "offset need up to %.3f s%s", njs, bpm, type, value, ahead, own, need, need > ahead ? " -> spawn ahead raised" : "");
    g_an_wait_notes = need > ahead; memset(g_an_nhid, 0, sizeof(g_an_nhid)); g_an_waited = 0;
    if (need > ahead) { ME_F(self, MV_SPAWN_AHEAD) = need; ME_F(self, MV_WAITING) = need - 0.5f - ME_F(self, MV_HALF_DUR); }
}

// NoteController.Init(NoteData, in NoteSpawnData, float endRotation, float uniformScale, bool rotateTowardsPlayer,
//     bool useRandomRotation).
// _disableNoteLook: the note is initialised with rotateTowardsPlayer = false. The mod does more: it also
//   holds the note at its end rotation from the start of the jump (NoteJumpNoodlifier). PARTLY the same.
// Uninteractable bomb: its collider is switched off after Init (the mod: MiscFakePatches.BombNoteCuttable).
// VERIFIED: rsi note data, rdx spawn data, xmm0 and xmm1 the floats, ecx and r8d the bools; 11 direct callers,
//   BombNoteController.Init (0x1B628F0) enables its cuttable and tail-jumps here; the first 17 bytes are
//   pushes and `sub rsp, 0x48`.
// ASSUMED: rotateTowardsPlayer = false is enough to stop the note from turning to the player.
static void ch_bomb(void *ctl, const struct nx_entry *e);
static void nx_quat_euler(const float *deg, float *q);
static void nx_quat_mul(const float *a, const float *b, float *o);
// Noodle Extensions, notes: rotation of the lane about three axes and the note's own rotation. The mod (NoteInit
// patch): NoteJump and NoteFloorMovement get the world rotation and its inverse, the note's transform is turned to
// it, and the start, middle and end rotations of the jump are multiplied by the local rotation.
// VERIFIED on the console. Offsets from the dump: NoteJump _rotatedObject 0x20, start/middle/
//   end rotation 0xA4/0xB4/0xC4, world rotation 0x11C, inverse 0x12C; NoteFloorMovement world 0x68, inverse 0x78.
// ASSUMED: nothing else keeps a copy of the lane rotation for the flight of the note.
static void nx_note_rotation(void *ctl, const struct nx_entry *e) {
    void *nm = *(void **)((char *)ctl + NC_MOVEMENT);
    char *floor = nm ? *(char **)((char *)nm + NM_FLOOR) : NULL, *jump = nm ? *(char **)((char *)nm + NM_JUMP) : NULL;
    if (!floor || !jump) return;
    static const MethodInfo *m_tr, *m_set;
    if (!m_tr) m_tr = p_class_get_method_from_name(p_object_get_class(ctl), "get_transform", 0);
    void *tr = m_tr ? invoke("get_transform", m_tr, ctl, NULL) : NULL;
    if (tr && !m_set) m_set = p_class_get_method_from_name(p_object_get_class(tr), "set_localRotation", 1);
    if (!tr || !m_set) return;
    float q[4], l[4];
    if (e->flags & NX_F_ROT3) {
        nx_quat_euler(e->rot, q);
        float inv[4] = { -q[0], -q[1], -q[2], q[3] };
        memcpy(jump + NJ_WORLD, q, 16); memcpy(jump + NJ_WORLD_INV, inv, 16);
        memcpy(floor + NF_WORLD, q, 16); memcpy(floor + NF_WORLD_INV, inv, 16);
        void *a[1] = { q };
        invoke("Transform.set_localRotation", m_set, tr, a);
    }
    if (e->flags & NX_F_LROT) {
        // as the mod (NoteInitNoodlifier): the note's own transform is turned by world * local; the note's start,
        // middle and end rotations stay the game's, and nx_note_look combines them every frame
        float base[4]; memcpy(base, jump + NJ_WORLD, 16);
        nx_quat_euler(e->lrot, l);
        nx_quat_mul(base, l, base);
        void *a[1] = { base };
        invoke("Transform.set_localRotation", m_set, tr, a);
    }
    if (g_nx_note_rot++ < 6) slog("Noodle note rotation: beat %.2f world %.1f %.1f %.1f (%s) local %.1f %.1f %.1f (%s)", e->beat, e->rot[0],
                                  e->rot[1], e->rot[2], e->flags & NX_F_ROT3 ? "set" : "kept", e->lrot[0], e->lrot[1], e->lrot[2],
                                  e->flags & NX_F_LROT ? "set" : "none");
}
typedef void (*NxNoteInit_t)(void *self, void *data, void *spawn, float end_rotation, float scale, int look, int random, void *mi);
static NxNoteInit_t o_NxNoteInit;
static void nx_quat_mul(const float *a, const float *b, float *o);
static void tk_advance(void) {
    if (!g_tk.nev) return;
    float beat = bpm_beat(g_song_time, g_tk.bpm);
    if (beat < g_tk.beat - 0.25f) tk_reset();  // the song started again
    g_tk.beat = beat;
    while (g_tk.cur < g_tk.nev && g_tk.ev[g_tk.cur].beat <= beat) {
        const struct tk_event *ev = &g_tk.ev[g_tk.cur++];
        if (!ev->track || ev->track > TK_MAX) continue;
        struct tk_state *s = &g_tk.st[ev->track - 1];
        if (ev->kind == TK_PLAYER) { g_tk.player = ev->track; continue; }
        if (ev->kind == TK_PARENT) {
            if (ev->parent && ev->parent <= TK_MAX && ev->parent != ev->track) { s->parent = ev->parent; g_tk.st[ev->parent - 1].self = ev->anim; }
            continue;
        }
        if (!ev->anim || ev->anim > g_an_nobjs) continue;
        const struct an_obj *o = &g_an_objs[ev->anim - 1];
        for (int p = 0; p < AN_PROPS; p++) {
            if (!o->count[p]) continue;
            if (ev->kind == TK_PATH) {
                s->blend[p].prev = s->path[p]; s->blend[p].beat = ev->beat; s->blend[p].dur = ev->dur; s->blend[p].ease = ev->ease;
                s->path[p] = ev->anim;
            }
            else { s->act[p].anim = ev->anim; s->act[p].beat = ev->beat; s->act[p].dur = ev->dur; s->act[p].ease = ev->ease; }
        }
    }
}
// How far an event that started at `beat` and lasts `dur` beats is. The mod turns the duration into seconds once, with
// the level's base tempo (CoroutineEventManager: 60 * duration / currentBpm), and measures song time from the event.
// MEASURED on the PC (level with a tempo change before the event): the base tempo is used, not the changed one.
static float tk_frac(float beat, float dur) {
    if (dur <= 0) return 1;
    float base = g_tk.bpm > 0 ? g_tk.bpm : 120, b = 0, at = 0, bpm = base;
    for (int i = 0; i < g_nbpm && g_bpm[i].beat <= beat; i++) { b = g_bpm[i].beat; at = g_bpm[i].sec; bpm = g_bpm[i].bpm; }
    return (g_song_time - (at + (beat - b) * 60 / bpm)) / (dur * 60 / base);
}
// What AnimateTrack gives a track for one property right now.
static bool tk_act(const struct tk_state *s, int prop, bool quat, float *v) {
    if (!s->act[prop].anim) return false;
    float tt = tk_frac(s->act[prop].beat, s->act[prop].dur);
    tt = an_ease(s->act[prop].ease, tt < 0 ? 0 : tt > 1 ? 1 : tt);
    return an_eval(s->act[prop].anim, prop, tt, quat, v);
}
static void an_rotate(const float *q, const float *v, float *o);
// The transform of a track used as a parent (or as the player's track), with all its own parents: position in
// metres, rotation, scale. The mod makes a game object per parent track; here the same sum is computed.
// ASSUMED: position and scale of the parent are in the same units as an object's offset position (0.6 m).
static void tk_track_xf(uint16_t track, float *pos, float *rot, float *sc) {
    pos[0] = pos[1] = pos[2] = 0; rot[0] = rot[1] = rot[2] = 0; rot[3] = 1; sc[0] = sc[1] = sc[2] = 1;
    uint16_t chain[8]; int n = 0;
    for (uint16_t t = track; t && t <= TK_MAX && n < 8; t = g_tk.st[t - 1].parent) chain[n++] = t;
    for (int i = n - 1; i >= 0; i--) {  // from the outermost parent inwards
        const struct tk_state *s = &g_tk.st[chain[i] - 1];
        // as the mod (ParentObject.Update): the parent's own rotation also turns its position; the local rotation
        // comes after and turns only the children
        float lp[3] = { 0, 0, 0 }, lr[4] = { 0, 0, 0, 1 }, ll[4] = { 0, 0, 0, 1 }, ls[3] = { 1, 1, 1 }, v[4];
        if (s->self) {
            if (an_eval(s->self, AN_POS, 0, false, v)) memcpy(lp, v, 12);
            if (an_eval(s->self, AN_ROT, 0, true, v)) memcpy(lr, v, 16);
            if (an_eval(s->self, AN_LROT, 0, true, v)) memcpy(ll, v, 16);
            if (an_eval(s->self, AN_SCALE, 0, false, v)) memcpy(ls, v, 12);
        }
        if (tk_act(s, AN_POS, false, v)) for (int k = 0; k < 3; k++) lp[k] += v[k];
        if (tk_act(s, AN_ROT, true, v)) nx_quat_mul(lr, v, lr);
        if (tk_act(s, AN_LROT, true, v)) nx_quat_mul(ll, v, ll);
        if (tk_act(s, AN_SCALE, false, v)) for (int k = 0; k < 3; k++) ls[k] *= v[k];
        float w[3] = { lp[0] * 0.6f, lp[1] * 0.6f, lp[2] * 0.6f };
        an_rotate(lr, w, w);
        for (int k = 0; k < 3; k++) w[k] *= sc[k];
        an_rotate(rot, w, w);
        for (int k = 0; k < 3; k++) { pos[k] += w[k]; sc[k] *= ls[k]; }
        nx_quat_mul(lr, ll, lr);
        nx_quat_mul(rot, lr, rot);
    }
}
// The parent transform of an object, when one of its tracks has a parent.
static bool tk_parent_xf(const struct nx_entry *e, float *pos, float *rot, float *sc) {
    for (int i = 0; i < NX_TRACKS && e->track[i]; i++) {
        uint16_t p = g_tk.st[e->track[i] - 1].parent;
        if (p) { tk_track_xf(p, pos, rot, sc); return true; }
    }
    return false;
}
// One property of one object at time t of its path: its own animation, else the path of its tracks, combined with
// what AnimateTrack currently gives those tracks.
// One track's path for one property, between the old path and the new while AssignPathAnimation's duration runs.
static bool an_path1(const struct tk_state *s, int prop, float t, bool quat, float *out) {
    if (!s->path[prop] || !an_eval(s->path[prop], prop, t, quat, out)) return false;
    float old[4], f = tk_frac(s->blend[prop].beat, s->blend[prop].dur);
    if (f < 1 && s->blend[prop].prev && an_eval(s->blend[prop].prev, prop, t, quat, old)) {
        f = an_ease(s->blend[prop].ease, f < 0 ? 0 : f);
        if (quat) {
            float dot = old[0] * out[0] + old[1] * out[1] + old[2] * out[2] + old[3] * out[3], len = 0;
            for (int k = 0; k < 4; k++) { out[k] = old[k] + ((dot < 0 ? -out[k] : out[k]) - old[k]) * f; len += out[k] * out[k]; }
            len = sqrtf(len);
            if (len > 1e-6f) for (int k = 0; k < 4; k++) out[k] /= len;
        } else for (int k = 0; k < (prop == AN_COLOR ? 4 : 3); k++) out[k] = old[k] + (out[k] - old[k]) * f;
        static unsigned lines; static float last;
        if (lines < 8 && g_tk.beat - last > 1.0f) { lines++; last = g_tk.beat; slog("path change: property %d at beat %.1f, mix %.2f, value %.2f %.2f %.2f", prop, (double)g_tk.beat, (double)f, out[0], out[1], out[2]); }
        if (g_tk.beat < last) { last = g_tk.beat; lines = 0; }
    }
    return true;
}
// The mod's rule for two values of one property (AnimationHelper): positions add, rotations and the rest multiply.
static void an_comb(int prop, bool quat, float *acc, const float *v) {
    if (prop == AN_COLOR) for (int k = 0; k < 4; k++) acc[k] *= v[k];
    else if (quat) nx_quat_mul(acc, v, acc);
    else if (prop == AN_POS || prop == AN_DEFPOS) for (int k = 0; k < 3; k++) acc[k] += v[k];
    else for (int k = 0; k < 3; k++) acc[k] *= v[k];
}
static bool an_get(const struct nx_entry *e, int prop, float t, bool quat, float *out) {
    bool has = an_eval(e->anim, prop, t, quat, out);
    float v[4];
    int size = quat || prop == AN_COLOR ? 16 : 12;
    if (!has)  // no value of its own: the paths of all its tracks together
        for (int i = 0; i < NX_TRACKS && e->track[i]; i++) {
            if (!an_path1(&g_tk.st[e->track[i] - 1], prop, t, quat, v)) continue;
            if (!has) { memcpy(out, v, size); has = true; } else an_comb(prop, quat, out, v);
        }
    for (int i = 0; i < NX_TRACKS && e->track[i]; i++) {
        if (!tk_act(&g_tk.st[e->track[i] - 1], prop, quat, v)) continue;
        if (!has || prop == AN_DEFPOS) { memcpy(out, v, size); has = true; } else an_comb(prop, quat, out, v);
    }
    return has;
}
static void an_rotate(const float *q, const float *v, float *o) {  // o = q * v
    float x = q[0], y = q[1], z = q[2], w = q[3];
    float tx = 2 * (y * v[2] - z * v[1]), ty = 2 * (z * v[0] - x * v[2]), tz = 2 * (x * v[1] - y * v[0]);
    float r[3] = { v[0] + w * tx + (y * tz - z * ty), v[1] + w * ty + (z * tx - x * tz), v[2] + w * tz + (x * ty - y * tx) };
    memcpy(o, r, 12);
}
// Path animation of a note or bomb, applied after the game moved it (the mod: NoteJump and NoteFloorMovement patches).
// Time: (song time - (note time - half jump)) / jump duration, held at 0 before the jump.
// ASSUMED: the lane position that a definite position is relative to is NoteJump._endPos (x and y); a note's
//   transform.localScale is 1 without animation; NoteMovement's own copies of the position (0x80...) may stay as the
//   game computed them.
// The cutout effects of a note object (the notes are reused, so the answer is kept per object until the next level).
enum { DS_NOTES = 128 };
struct ds_note { void *ctl; void *body[3]; void *arrow; void *vis; void *dac; uint8_t nbody; };
typedef void (*ChVis_t)(void *self, void *nc, void *mi);
static ChVis_t o_ChNoteVis;
static struct ds_note g_ds[DS_NOTES];
static unsigned g_ds_logged;
static const struct ds_note *ds_find(void *ctl) {
    if (g_ds_reset) { g_ds_reset = false; memset(g_ds, 0, sizeof(g_ds)); g_ds_logged = 0; }
    unsigned h = (unsigned)(((uintptr_t)ctl >> 4) * 2654435761u) % DS_NOTES;
    for (int probe = 0; probe < DS_NOTES; probe++, h = (h + 1) % DS_NOTES) {
        if (g_ds[h].ctl == ctl) return &g_ds[h];
        if (g_ds[h].ctl) continue;
        struct ds_note *n = &g_ds[h];
        n->ctl = ctl;
        static void *t_fx, *t_vis; static const MethodInfo *m_gcic;
        if (!t_fx) { Il2CppClass *k = find_class_any("CutoutAnimateEffect"); if (k) t_fx = p_type_get_object(p_class_get_type(k)); }
        if (!t_vis) { Il2CppClass *k = find_class_any("ColorNoteVisuals"); if (k) t_vis = p_type_get_object(p_class_get_type(k)); }
        if (!m_gcic) m_gcic = p_class_get_method_from_name(p_object_get_class(ctl), "GetComponentInChildren", 2);
        if (!t_fx || !m_gcic) return n;
        bool yes = true; void *a2[2] = { t_fx, &yes };
        if (t_vis) { void *av[2] = { t_vis, &yes }; n->vis = invoke("GetComponentInChildren", m_gcic, ctl, av); }
        static void *t_dac;
        if (!t_dac) { Il2CppClass *k = find_class_any("DisappearingArrowController"); if (k) t_dac = p_type_get_object(p_class_get_type(k)); }
        if (t_dac) { void *ad[2] = { t_dac, &yes }; n->dac = invoke("GetComponentInChildren", m_gcic, ctl, ad); }
        void *fx = invoke("GetComponentInChildren", m_gcic, ctl, a2);
        void *arr = fx ? *(void **)((char *)fx + DS_CUTOUTS) : NULL;  // CutoutAnimateEffect._cuttoutEffects
        int cnt = arr ? (int)*(uintptr_t *)((char *)arr + 0x18) : 0;
        for (int i = 0; i < cnt && i < 8; i++) {
            void *one = ((void **)((char *)arr + 0x20))[i]; char nm[48];
            if (!one) continue;
            obj_name(one, nm, sizeof(nm));
            if (!strcmp(nm, "NoteArrow")) n->arrow = one;
            else if (n->nbody < 3) n->body[n->nbody++] = one;
        }
        static unsigned lines;
        if (lines++ < 3) slog("Noodle dissolve: a note object has %d cutout effects (%d body, arrow %s)", cnt, n->nbody, n->arrow ? "yes" : "no");
        return n;
    }
    return NULL;
}
// Half jump and jump duration of a note. The jump's own copies (0xF0, 0xF4) are written when the jump starts: before
// that they are those of the note that used this pooled object last (MEASURED: wrong scale before the jump after a
// note with its own offset). The note's movement provider has them from the start.
// VERIFIED (mv_clone): provider jump duration 0x44, half jump 0x48; NoteJump._variableMovementDataProvider 0x50.
static float nj_half(const char *jump, float *span) {
    const char *pv = *(char *const *)(jump + NJ_PROVIDER);
    float h = pv ? ME_F(pv, MV_HALF_DUR) : ME_F(jump, NJ_HALF), s = pv ? ME_F(pv, MV_JUMP_DUR) : ME_F(jump, NJ_JUMP);
    if (s <= 0) { h = ME_F(jump, NJ_HALF); s = ME_F(jump, NJ_JUMP); }
    if (span) *span = s;
    return h;
}
static unsigned g_an_note_logged;
// The turning of a note during its jump as the mod does it (NoteJumpNoodlifier.DoNoteLook): the game's own code
// works in the space of the note's parent and takes the "up" of the turned part from the world, so a note whose own
// transform is turned (world or local rotation of the map, a parent track) rolls further every frame. The mod
// computes everything in world space; the same here, after the game's update. `base` is the rotation of the note's
// own transform, `parent` the rotation of a parent track or NULL.
// VERIFIED (dump): NoteJump._rotatedObject 0x20, _playerTransforms 0x38, _rotateTowardsPlayer 0x13C;
//   PlayerTransforms._headPseudoLocalPos 0x80, _originParentTransform 0xE0.
// ASSUMED: the note's own transform has no turned or moved parent of the game (its local values are world values).
static void q_conj(const float *q, float *o) { o[0] = -q[0]; o[1] = -q[1]; o[2] = -q[2]; o[3] = q[3]; }
static void q_norm(float *q) { float n = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]); if (n > 1e-9f) for (int k = 0; k < 4; k++) q[k] /= n; }
static void q_nlerp(const float *a, const float *b, float t, float *o) {
    if (t < 0) t = 0; else if (t > 1) t = 1;
    float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3], s = d < 0 ? -1.0f : 1.0f, r[4];
    for (int k = 0; k < 4; k++) r[k] = a[k] + (s * b[k] - a[k]) * t;
    q_norm(r); memcpy(o, r, 16);
}
static void q_slerp(const float *a, const float *b, float t, float *o) {
    if (t < 0) t = 0; else if (t > 1) t = 1;
    float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3], s = 1;
    if (d < 0) { d = -d; s = -1; }
    if (d > 0.9995f) { q_nlerp(a, b, t, o); return; }
    float th = acosf(d), sn = sinf(th), wa = sinf((1 - t) * th) / sn, wb = s * sinf(t * th) / sn, r[4];
    for (int k = 0; k < 4; k++) r[k] = a[k] * wa + b[k] * wb;
    memcpy(o, r, 16);
}
static void q_look(const float *fwd, const float *up, float *o) {  // Quaternion.LookRotation
    float z[3] = { fwd[0], fwd[1], fwd[2] }, n = sqrtf(z[0] * z[0] + z[1] * z[1] + z[2] * z[2]);
    o[0] = o[1] = o[2] = 0; o[3] = 1;
    if (n < 1e-6f) return;
    for (int k = 0; k < 3; k++) z[k] /= n;
    float x[3] = { up[1] * z[2] - up[2] * z[1], up[2] * z[0] - up[0] * z[2], up[0] * z[1] - up[1] * z[0] };
    n = sqrtf(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
    if (n < 1e-6f) return;
    for (int k = 0; k < 3; k++) x[k] /= n;
    float y[3] = { z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0] };
    float m00 = x[0], m11 = y[1], m22 = z[2], tr = m00 + m11 + m22;
    if (tr > 0) { float s = sqrtf(tr + 1) * 2; o[3] = s / 4; o[0] = (y[2] - z[1]) / s; o[1] = (z[0] - x[2]) / s; o[2] = (x[1] - y[0]) / s; }
    else if (m00 > m11 && m00 > m22) { float s = sqrtf(1 + m00 - m11 - m22) * 2; o[3] = (y[2] - z[1]) / s; o[0] = s / 4; o[1] = (y[0] + x[1]) / s; o[2] = (z[0] + x[2]) / s; }
    else if (m11 > m22) { float s = sqrtf(1 + m11 - m00 - m22) * 2; o[3] = (z[0] - x[2]) / s; o[0] = (y[0] + x[1]) / s; o[1] = s / 4; o[2] = (z[1] + y[2]) / s; }
    else { float s = sqrtf(1 + m22 - m00 - m11) * 2; o[3] = (x[1] - y[0]) / s; o[0] = (z[0] + x[2]) / s; o[1] = (z[1] + y[2]) / s; o[2] = s / 4; }
    q_norm(o);
}
enum { NL_SLOTS = 256 };
static struct { void *ctl; float q[4]; float num; float at; } g_nl[NL_SLOTS];  // what this code gave the turned part last frame
static unsigned g_nl_logged;
static bool g_nl_done;  // nx_note_look ran for the note of this call
static void nx_note_look(void *self, char *jump, void *tr, const float *base, const float *parent, bool no_look) {
    g_nl_done = true;
    void *rotated = *(void **)(jump + NJ_ROTATED), *pt = *(void **)(jump + NJ_PLAYER);
    float span, half = nj_half(jump, &span);
    if (!rotated || !pt || span <= 0 || !g_tr.ready) return;
    float num = (g_song_time - (ME_F(jump, NJ_NOTE_TIME) - half)) / span;
    // as in the game: the turning happens only in the first half of the jump; after that the rotation stays
    if (num < 0 || num >= 0.5f) return;
    if (no_look) { const float *e = (const float *)(jump + NJ_ROT_END); g_tr.set_rot(rotated, (an_q){ e[0], e[1], e[2], e[3] }, g_tr.m_set_rot); return; }
    static const MethodInfo *m_wpos, *m_wrot, *m_set_wrot;
    static an_v3 (*get_wpos)(void *, const MethodInfo *); static an_q (*get_wrot)(void *, const MethodInfo *);
    static void (*set_wrot)(void *, an_q, const MethodInfo *);
    if (!m_set_wrot) {
        Il2CppClass *k = p_object_get_class(rotated);
        m_wpos = p_class_get_method_from_name(k, "get_position", 0); m_wrot = p_class_get_method_from_name(k, "get_rotation", 0);
        m_set_wrot = p_class_get_method_from_name(k, "set_rotation", 1);
        if (!m_wpos || !m_wrot || !m_set_wrot) { m_set_wrot = NULL; return; }
        get_wpos = *(void *const *)m_wpos; get_wrot = *(void *const *)m_wrot; set_wrot = *(void *const *)m_set_wrot;
    }
    float qs[4], qm[4], qe[4], a[4], res[4];
    nx_quat_mul(base, (const float *)(jump + NJ_ROT_START), qs);
    nx_quat_mul(base, (const float *)(jump + NJ_ROT_MIDDLE), qm);
    nx_quat_mul(base, (const float *)(jump + NJ_ROT_END), qe);
    if (num < 0.125f) q_slerp(qs, qm, sinf(num * 3.14159265f * 4), a); else q_slerp(qm, qe, sinf((num - 0.125f) * 3.14159265f * 2), a);
    memcpy(res, a, 16);
    if (*(uint8_t *)(jump + NJ_LOOK)) {
        float wr[4]; memcpy(wr, jump + NJ_WORLD_INV, 16);
        if (parent) { float pi[4]; q_conj(parent, pi); nx_quat_mul(wr, pi, wr); }
        float head[3]; memcpy(head, (char *)pt + NX_PT_HEAD_POS, 12);
        // with the player on a track the value is relative to the track (hk_NxPlayerXf): back to the world, as the
        // mod's TransformPoint of the track's object does
        if (g_tk.moved && g_tk.origin && *(void **)((char *)pt + NX_PT_ORIGIN) == g_tk.origin) { an_rotate(g_tk.mr, head, head); for (int k = 0; k < 3; k++) head[k] += g_tk.mp[k]; }
        void *op = *(void **)((char *)pt + NX_PT_ORIGIN_PARENT);
        if (op) { an_v3 p = get_wpos(op, m_wpos); an_q r = get_wrot(op, m_wrot); float rq[4] = { r.x, r.y, r.z, r.w }; an_rotate(rq, head, head); head[0] += p.x; head[1] += p.y; head[2] += p.z; }
        float inv[4], up[3] = { 0, 1, 0 }, upv[3], t1[3], t2[3];
        q_conj(wr, inv); an_rotate(inv, up, upv);
        an_v3 bp = get_wpos(tr, m_wpos);
        float pos[3] = { bp.x, bp.y, bp.z };
        an_rotate(wr, pos, t1); an_rotate(wr, head, t2);
        float mult = (t2[1] + (t1[1] - t2[1]) * 0.8f) - t2[1];
        float d[3] = { pos[0] - head[0] - upv[0] * mult, pos[1] - head[1] - upv[1] * mult, pos[2] - head[2] - upv[2] * mult };
        float n = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (n > 1e-6f) for (int k = 0; k < 3; k++) d[k] /= n;
        an_rotate(wr, d, d); an_rotate(base, d, d);
        // "up" of the turned part: what this code set last frame; at the start of the jump the start rotation
        // The top bits of the product: note objects sit at addresses a multiple of a large power of two apart, and
        // the low bits of the product then repeat. MEASURED: two notes shared a slot, each lost its last rotation
        // every frame and turned upside down against the PC. A taken slot: the next ones, else the oldest.
        unsigned h0 = ((uint32_t)((uintptr_t)self >> 4) * 2654435761u) >> 24, h = h0, old = h0;
        for (unsigned k = 0; k < 8; k++) {
            unsigned s = (h0 + k) & (NL_SLOTS - 1);
            if (g_nl[s].ctl == self) { h = s; old = s; break; }
            if (g_nl[s].at < g_nl[old].at || g_nl[s].at > g_song_time) old = s;
            h = old;
        }
        g_nl[h].at = g_song_time;
        const float *prev = g_nl[h].ctl == self && g_nl[h].num <= num ? g_nl[h].q : qs;
        float pup[3], b[4];
        an_rotate(prev, up, pup);
        q_look(d, pup, b);
        q_nlerp(a, b, num * 2, res);
        g_nl[h].ctl = self; memcpy(g_nl[h].q, res, 16); g_nl[h].num = num;
    }
    set_wrot(rotated, (an_q){ res[0], res[1], res[2], res[3] }, m_set_wrot);
    if (g_nl_logged < 4 && num > 0.3f) { g_nl_logged++; slog("Noodle note look: note at %.2f s, jump %.2f, turned part set to %.3f %.3f %.3f %.3f in world space", ME_F(jump, NJ_NOTE_TIME), num, res[0], res[1], res[2], res[3]); }
}
typedef void (*AnNoteUpdate_t)(void *self, void *mi);
static AnNoteUpdate_t o_AnNoteUpdate;
static void an_note_update(void *self);
// The mod replaces the game's turning of a note towards the player for every note of a Noodle map (the transpiler of
// NoteJumpNoodlifier), also for a note without custom data.
static void hk_AnNoteUpdate(void *self, void *mi) {
    o_AnNoteUpdate(self, mi);
    if (!g_nx_noodle || !self) return;
    g_nl_done = false;
    an_note_update(self);
    if (g_nl_done) return;
    void *nm = *(void **)((char *)self + NC_MOVEMENT);
    char *jump = nm ? *(char **)((char *)nm + NM_JUMP) : NULL;
    if (!jump || !an_transform_api(self)) return;
    void *tr = g_tr.get_tr(self, g_tr.m_get_tr);
    float base[4]; memcpy(base, jump + NJ_WORLD, 16);
    if (tr) nx_note_look(self, jump, tr, base, NULL, false);
}
static void an_note_update(void *self) {
    // A level with objects that need a long spawn-ahead time makes every note that early, and the note waits. The PC
    // game makes each note at its own time (half a jump and the 0.5 s approach before the note's time), so there a
    // waiting note does not exist: here it is not shown until then.
    if (g_an_wait_notes) {
        void *nm0 = *(void **)((char *)self + NC_MOVEMENT);
        char *jump0 = nm0 ? *(char **)((char *)nm0 + NM_JUMP) : NULL;
        if (jump0 && an_transform_api(self)) {
            bool waiting = g_song_time < ME_F(jump0, NJ_NOTE_TIME) - nj_half(jump0, NULL) - 0.5f;
            // the table of hidden notes: open addressing, a freed slot keeps a marker so that later entries are found
            unsigned h = (unsigned)(((uintptr_t)self >> 4) * 2654435761u) & (AN_NHID - 1);
            int at = -1, spare = -1;
            for (int k = 0; k < AN_NHID; k++) {
                void *s = g_an_nhid[(h + k) & (AN_NHID - 1)];
                if (s == self) { at = (int)((h + k) & (AN_NHID - 1)); break; }
                if (s == AN_NHID_FREED) { if (spare < 0) spare = (int)((h + k) & (AN_NHID - 1)); continue; }
                if (!s) { if (spare < 0) spare = (int)((h + k) & (AN_NHID - 1)); break; }
            }
            if (waiting) {
                if (at < 0 && spare >= 0) {
                    void *tr0 = g_tr.get_tr(self, g_tr.m_get_tr);
                    // not 0: the game turns the note with its transform, which a scale of nothing breaks (bad cuts later)
                    if (tr0) { g_tr.set_scale(tr0, (an_v3){ 0.001f, 0.001f, 0.001f }, g_tr.m_set_scale); g_an_nhid[spare] = self; at = spare; g_an_waited++; }
                }
                if (at >= 0) return;
            } else if (at >= 0) {
                void *tr0 = g_tr.get_tr(self, g_tr.m_get_tr);
                if (tr0) g_tr.set_scale(tr0, (an_v3){ 1, 1, 1 }, g_tr.m_set_scale);
                g_an_nhid[at] = AN_NHID_FREED;
            }
        }
    }
    if (!g_nx_count) return;
    void *data = *(void **)((char *)self + NX_NC_NOTE_DATA);
    const struct nx_entry *e = data ? nx_tab_get(data) : NULL;
    if (!e) return;
    void *nm = *(void **)((char *)self + NC_MOVEMENT);
    char *jump = nm ? *(char **)((char *)nm + NM_JUMP) : NULL;
    if (!jump || !an_transform_api(self)) return;
    if (!g_an_nobjs || !(e->anim || e->track[0])) {
        // no animation: a note with a rotation of its own (or without the look at the player) still needs the mod's turning
        if (!(e->flags & (NX_F_ROT3 | NX_F_LROT | NX_F_LOOK))) return;
        void *tr0 = g_tr.get_tr(self, g_tr.m_get_tr);
        float base[4], l[4]; memcpy(base, jump + NJ_WORLD, 16);
        if (e->flags & NX_F_LROT) { nx_quat_euler(e->lrot, l); nx_quat_mul(base, l, base); }
        if (tr0) nx_note_look(self, jump, tr0, base, NULL, e->flags & NX_F_LOOK);
        return;
    }
    tk_advance();
    float span, half = nj_half(jump, &span), t = span > 0 ? (g_song_time - (ME_F(jump, NJ_NOTE_TIME) - half)) / span : 0;
    if (t < 0) t = 0; else if (t > 1) t = 1;
    void *tr = g_tr.get_tr(self, g_tr.m_get_tr);
    if (!tr) return;
    float v[3], off[3], s[3] = { 1, 1, 1 }, pp[3], pr[4], ps[3];
    bool par = tk_parent_xf(e, pp, pr, ps);
    bool has_def = an_get(e, AN_DEFPOS, t, false, v), has_pos = an_get(e, AN_POS, t, false, off);
    if (has_def || has_pos || par) {
        const float *w = (const float *)(jump + NJ_WORLD), *wi = (const float *)(jump + NJ_WORLD_INV);
        an_v3 got = g_tr.get_pos(tr, g_tr.m_get_pos);
        float in[3] = { got.x, got.y, got.z }, p[3], out[3];
        an_rotate(wi, in, p);
        if (has_def) {
            // the mod's base of a definite position (NoteInitNoodlifier, InternalNoteOffset): x of the jump's end,
            // y of the jump's start plus the rise of the jump (gravity * half jump squared / 2)
            // VERIFIED (dump): NoteJump._startOffset 0xD4, _endOffset 0xE0, _gravityBase 0xEC.
            // The rise is the jump's gravity base: gravity = 2 * base / half jump squared (the jump's own _gravity,
            // 0xF8, is written when the jump starts and is stale before it). MEASURED: same height as the PC.
            float rise = ME_F(jump, NJ_GRAVITY_BASE);
            float d[3] = { ME_F(jump, NJ_END_OFFSET) + v[0] * 0.6f, ME_F(jump, NJ_START_OFFSET + 4) + rise + v[1] * 0.6f, v[2] * 0.6f };
            const char *pv = *(char *const *)(jump + NJ_PROVIDER);
            if (pv && g_song_time < ME_F(jump, NJ_NOTE_TIME) - half) {
                // before the jump (NoteFloorMovementNoodlifier): the game's position, moved by the distance between
                // the definite position at time 0 and the end of this movement (provider's move end position 0x5C
                // plus the jump's start offset)
                for (int k = 0; k < 3; k++) p[k] += d[k] - (ME_F(pv, MV_MOVE_END + 4 * k) + ME_F(jump, NJ_START_OFFSET + 4 * k));
            } else memcpy(p, d, 12);
        }
        if (has_pos) { p[0] += off[0] * 0.6f; p[1] += off[1] * 0.6f; p[2] += off[2] * 0.6f; }
        an_rotate(w, p, out);
        if (par) { for (int k = 0; k < 3; k++) out[k] *= ps[k]; an_rotate(pr, out, out); for (int k = 0; k < 3; k++) out[k] += pp[k]; }
        g_tr.set_pos(tr, (an_v3){ out[0], out[1], out[2] }, g_tr.m_set_pos);
        // The mod changes what NoteJump returns, so the game's own copy of the position is the animated one.
        memcpy((char *)nm + NM_POSITION, out, 12);  // NoteMovement._position; the game copies it to _prevPosition next frame
        if (g_an_note_logged < 6 && t > 0.3f) {
            g_an_note_logged++;
            slog("Noodle animation note: time %.2f s at %.3f of its path, game position %.2f %.2f %.2f -> %.2f %.2f %.2f%s",
                 ME_F(data, BDI_TIME), t, in[0], in[1], in[2], out[0], out[1], out[2], has_def ? " (definite)" : "");
        }
    }
    // Rotation as in the mod: `_rotation` turns the lane of the note (the game uses it for the flight from the next
    // frame on), `_localRotation` turns the note itself. A parent track turns the note too.
    // ASSUMED: without a rotation in the map the lane rotation is none (true outside 360 degree levels). The fixed
    //   `_localRotation` of the note stays inside the game's own turning of the note, so with both a fixed and an
    //   animated local rotation the order of the two differs from the mod.
    float qa[4], ql[4];
    bool has_rot = an_get(e, AN_ROT, t, true, qa), has_lrot = an_get(e, AN_LROT, t, true, ql);
    bool turned = has_rot || has_lrot || par || (e->flags & (NX_F_ROT3 | NX_F_LROT));
    if (turned) {
        float world[4] = { 0, 0, 0, 1 }, full[4];
        if (e->flags & NX_F_ROT3) nx_quat_euler(e->rot, world);
        if (has_rot) {
            nx_quat_mul(world, qa, world);
            float inv[4] = { -world[0], -world[1], -world[2], world[3] };
            memcpy(jump + NJ_WORLD, world, 16); memcpy(jump + NJ_WORLD_INV, inv, 16);
            // the mod sets the same pair on the movement before the jump (NoteUpdateNoodlifier: floorMovement._worldRotation)
            char *fl = *(char **)((char *)nm + NM_FLOOR);
            if (fl) { memcpy(fl + NF_WORLD, world, 16); memcpy(fl + NF_WORLD_INV, inv, 16); }
        }
        memcpy(full, world, 16);
        if (par) nx_quat_mul(pr, full, full);
        if (e->flags & NX_F_LROT) { float l[4]; nx_quat_euler(e->lrot, l); nx_quat_mul(full, l, full); }
        if (has_lrot) nx_quat_mul(full, ql, full);
        g_tr.set_rot(tr, (an_q){ full[0], full[1], full[2], full[3] }, g_tr.m_set_rot);
        nx_note_look(self, jump, tr, full, par ? pr : NULL, e->flags & NX_F_LOOK);
        static unsigned lines; static float last;
        if (g_song_time < last) { lines = 0; last = g_song_time; }
        if (lines < 14 && g_song_time - last > 1.3f) { lines++; last = g_song_time; an_v3 at = g_tr.get_pos(tr, g_tr.m_get_pos); slog("Noodle rotation: note position %.2f %.2f %.2f", at.x, at.y, at.z); slog("Noodle animation note rotation: note at %.2f s, path %.2f, lane %.2f %.2f %.2f %.2f, note %.2f %.2f %.2f %.2f",
                                                                    ME_F(data, BDI_TIME), t, world[0], world[1], world[2], world[3], full[0], full[1], full[2], full[3]); }
    } else { float base[4]; memcpy(base, jump + NJ_WORLD, 16); nx_note_look(self, jump, tr, base, NULL, e->flags & NX_F_LOOK); }
    bool has_scale = an_get(e, AN_SCALE, t, false, s);
    if (par) { has_scale = true; for (int k = 0; k < 3; k++) s[k] *= ps[k]; }
    // Dissolve as in the mod: the game's cutout effect of the note body (1 - dissolve) and of the arrow
    // (1 - dissolveArrow). When a note has no cutout effect, a note that cannot be cut is hidden at dissolve 0.
    // The arrow with its glow and the dot: the game's own DisappearingArrowController.SetArrowTransparency, the
    // function the mod calls (it fades the glow objects and sets the arrow's cutout). A note without that component
    // (chain link) gets only the arrow's cutout.
    // VERIFIED (disassembly of 0x13DCCD0): the function reads its MethodInfo, so the real one is passed; it does
    //   nothing when the value is the one it set last.
    float d[3], da[3];
    bool has_d = an_get(e, AN_DISSOLVE, t, false, d), has_da = an_get(e, AN_DISSOLVE_ARROW, t, false, da);
    if (has_d || has_da) {
        const struct ds_note *n = ds_find(self);
        void (*set)(void *, float, const MethodInfo *) = AT(T[T_X_CUTOUT].rva);  // CutoutEffect.SetCutout(float)
        if (n && has_d && n->nbody) {
            float want = 1 - (d[0] < 0 ? 0 : d[0] > 1 ? 1 : d[0]);
            for (int k = 0; k < n->nbody; k++) if (fabsf(ME_F(n->body[k], DS_CUTOUT) - want) > 0.002f) set(n->body[k], want, NULL);
            if (g_ds_logged < 6 && want > 0.05f && want < 0.95f) { g_ds_logged++; slog("Noodle dissolve: note at %.2f s, path %.2f, body cutout %.2f on %d effects", ME_F(data, BDI_TIME), t, want, n->nbody); }
        } else if (has_d && (e->flags & (NX_F_FAKE | NX_F_UNINT)) && d[0] <= 0) { has_scale = true; s[0] = s[1] = s[2] = 0; }
        static const MethodInfo *m_sat;
        if (n && has_da && n->dac && !m_sat) m_sat = p_class_get_method_from_name(p_object_get_class(n->dac), "SetArrowTransparency", 1);
        void *sat = m_sat ? *(void *const *)m_sat : NULL;  // MethodInfo.methodPointer is the first field
        if (n && has_da && n->dac && sat) {
            float a = da[0] < 0 ? 0 : da[0] > 1 ? 1 : da[0];
            ((void (*)(void *, float, const MethodInfo *))sat)(n->dac, a, m_sat);
            static unsigned lines;
            if (lines < 3 && a < 0.5f) { lines++; slog("Noodle dissolveArrow: note at %.2f s, arrow and glow at %.2f through the game's own function", ME_F(data, BDI_TIME), a); }
        } else if (n && has_da && n->arrow) {
            float want = 1 - (da[0] < 0 ? 0 : da[0] > 1 ? 1 : da[0]);
            if (fabsf(ME_F(n->arrow, DS_CUTOUT) - want) > 0.002f) set(n->arrow, want, NULL);
        }
    }
    if (has_scale) g_tr.set_scale(tr, (an_v3){ s[0], s[1], s[2] }, g_tr.m_set_scale);
    // Animated colour (Chroma): the game's own colouring of the note runs again with the colour in the scheme, as at
    // the note's start (see hk_ChNoteVis). ASSUMED: running it again during the flight has no other effect (it also
    // raises the note's "did init" event of the visuals; nothing in the game was found to listen).
    float c[4];
    if (an_get(e, AN_COLOR, t, false, c)) {
        const struct ds_note *n = ds_find(self);
        void *vis = n ? n->vis : NULL, *cm = vis ? *(void **)((char *)vis + CH_VIS_MANAGER) : NULL, *scheme = cm ? *(void **)((char *)cm + CH_CM_SCHEME) : NULL;
        const float *cur = vis ? (const float *)((char *)vis + CH_VIS_COLOR) : NULL;
        if (scheme && o_ChNoteVis && (fabsf(cur[0] - c[0]) > 0.004f || fabsf(cur[1] - c[1]) > 0.004f || fabsf(cur[2] - c[2]) > 0.004f)) {
            float saved[8], *both = (float *)((char *)scheme + CS_A);
            memcpy(saved, both, sizeof(saved));
            memcpy(both, c, 16); memcpy(both + 4, c, 16);
            o_ChNoteVis(vis, self, NULL);
            memcpy(both, saved, sizeof(saved));
            static unsigned lines; static float last;
            if (g_song_time < last) { lines = 0; last = g_song_time; }
            if (lines < 6 && g_song_time - last > 0.5f) { lines++; last = g_song_time; slog("Chroma animated colour: note at %.2f s, path %.2f, wanted %.2f %.2f %.2f, the game stored %.2f %.2f %.2f", ME_F(data, BDI_TIME), t, c[0], c[1], c[2], cur[0], cur[1], cur[2]); }
        }
    }
}
static unsigned g_en_frame;
static void en_track_frame(void) {
    if (!g_en_ntracked || !g_tk.nev || !fx_mine()) return;
    tk_advance();
    for (int i = 0; i < g_en_ntracked; i++) {
        void *t = g_en_tracked[i].t; uint16_t id = g_en_tracked[i].track; float v[4];
        if (!t || !id || id > TK_MAX || !an_transform_api(t)) continue;
        const struct tk_state *s = &g_tk.st[id - 1];
        float unit = g_en.v2 ? 0.6f : 1.0f;
        if (tk_act(s, AN_POS, false, v)) g_tr.set_pos(t, (an_v3){ v[0] * unit, v[1] * unit, v[2] * unit }, g_tr.m_set_pos);
        if (tk_act(s, AN_LROT, true, v) || tk_act(s, AN_ROT, true, v)) g_tr.set_rot(t, (an_q){ v[0], v[1], v[2], v[3] }, g_tr.m_set_rot);
        if (tk_act(s, AN_SCALE, false, v)) g_tr.set_scale(t, (an_v3){ v[0], v[1], v[2] }, g_tr.m_set_scale);
        // AnimateComponent
        unsigned fm = 0, tm = 0; float fv[4], tv[2];
        for (int k = 0; k < 4; k++) if (tk_act(s, AN_FOG_ATT + k, false, v)) { fv[k] = v[0]; fm |= 1u << k; }
        for (int k = 0; k < 2; k++) if (tk_act(s, AN_TUBE_ALPHA + k, false, v)) { tv[k] = v[0]; tm |= 1u << k; }
        if (!fm && !tm) continue;
        {   // an animation that has ended gives the same values every frame: write only what changed
            unsigned now = fm | (tm << 4); bool same = g_en_tlast[i].mask == now;
            for (int k = 0; k < 4 && same; k++) if ((fm & (1u << k)) && g_en_tlast[i].v[k] != fv[k]) same = false;
            for (int k = 0; k < 2 && same; k++) if ((tm & (1u << k)) && g_en_tlast[i].v[4 + k] != tv[k]) same = false;
            if (same) continue;
            g_en_tlast[i].mask = (uint8_t)now;
            for (int k = 0; k < 4; k++) if (fm & (1u << k)) g_en_tlast[i].v[k] = fv[k];
            for (int k = 0; k < 2; k++) if (tm & (1u << k)) g_en_tlast[i].v[4 + k] = tv[k];
        }
        static void *t_fog, *t_tube;
        if (!g_en_tlooked[i]) {
            g_en_tlooked[i] = 1;
            g_en_tcomp[i].fog = en_comps(t, "BloomFogEnvironment", &t_fog); g_en_tcomp[i].tube = en_comps(t, "TubeBloomPrePassLight", &t_tube);
            g_en_thandle[i][0] = g_en_tcomp[i].fog ? p_gchandle_new(g_en_tcomp[i].fog, false) : 0;
            g_en_thandle[i][1] = g_en_tcomp[i].tube ? p_gchandle_new(g_en_tcomp[i].tube, false) : 0;
        }
        void *fa = g_en_tcomp[i].fog, *ta = g_en_tcomp[i].tube;
        for (int k = 0; fm && fa && k < ME_I(fa, 0x18); k++) { void *c = ((void **)((char *)fa + 0x20))[k]; if (c) fog_set(c, fm, fv); }
        for (int k = 0; tm && ta && k < ME_I(ta, 0x18); k++) { void *c = ((void **)((char *)ta + 0x20))[k]; if (c) tube_set(c, tm, tv); }
        static unsigned clog; static void *cseen;
        if (cseen != g_en_tracked[0].t) { cseen = g_en_tracked[0].t; clog = 0; }
        if (clog < 6 && (g_en_frame % 180) == 0) { clog++; slog("Chroma AnimateComponent: track %u, fog parts 0x%x (%.3f %.3f %.3f %.3f) on %d, tube parts 0x%x (%.2f %.2f) on %d, song time %.1f",
            id, fm, fm & 1 ? fv[0] : 0, fm & 2 ? fv[1] : 0, fm & 4 ? fv[2] : 0, fm & 8 ? fv[3] : 0, fa ? ME_I(fa, 0x18) : 0, tm, tm & 1 ? tv[0] : 0, tm & 2 ? tv[1] : 0, ta ? ME_I(ta, 0x18) : 0, (double)g_song_time); }
    }
    g_en_frame++;
    static unsigned frame, lines; static void *seen;
    if (seen != g_en_tracked[0].t) { seen = g_en_tracked[0].t; frame = lines = 0; }
    if (frame++ % 240 == 0 && lines < 12) {  // check aid: where the tracked objects are
        for (int i = 0; i < g_en_ntracked && i < 3; i++, lines++) {
            Il2CppObject *p = call0(g_en_tracked[i].t, "get_position"), *sc = call0(g_en_tracked[i].t, "get_localScale");
            char nm[64]; obj_name(g_en_tracked[i].t, nm, sizeof(nm));
            if (p && sc) slog("env track: %s (track %u) at %.2f %.2f %.2f, scale %.2f %.2f %.2f, song time %.1f", nm, g_en_tracked[i].track,
                              ((float *)((char *)p + 0x10))[0], ((float *)((char *)p + 0x10))[1], ((float *)((char *)p + 0x10))[2],
                              ((float *)((char *)sc + 0x10))[0], ((float *)((char *)sc + 0x10))[1], ((float *)((char *)sc + 0x10))[2], (double)g_song_time);
        }
    }
}
// AssignPlayerToTrack: the player's origin follows a track. Called once per frame.
// ASSUMED: PlayerTransforms._originTransform (0x28) is the object the mod moves (it moves the "LocalPlayerGameCore"
//   origin), and its local rotation is identity without the mod.
static void tk_frame(void) {
    if (g_en_pending) { g_en_pending = false; en_apply(); }
    ch_grad_frame();
    ch_one_frame();
    en_track_frame();
    if (!g_tk.nev || !g_tk.nplayer || !g_tr.ready || !g_mv.real || !fx_mine()) return;
    tk_advance();
    if (!g_tk.player) return;
    void *pt = *(void **)((char *)g_mv.real + MV_PLAYER), *origin = pt ? *(void **)((char *)pt + NX_PT_ORIGIN) : NULL;
    if (!origin) return;
    if (origin != g_tk.origin) {
        an_v3 b = g_tr.get_pos(origin, g_tr.m_get_pos);
        g_tk.origin = origin; g_tk.obase[0] = b.x; g_tk.obase[1] = b.y; g_tk.obase[2] = b.z;
        slog("Noodle player track: origin %p, rest position %.2f %.2f %.2f", origin, b.x, b.y, b.z);
        for (int which = 0; which < 2; which++) {  // the chain of parents of the origin and of the head
            void *t = which ? *(void **)((char *)pt + NX_PT_HEAD) : origin;
            char line[400] = "", nm[64]; int len = 0;
            for (int depth = 0; t && depth < 10; depth++) {
                obj_name(t, nm, sizeof(nm));
                len += snprintf(line + len, sizeof(line) - len, "%s%s", depth ? " < " : "", nm);
                if (len >= (int)sizeof(line) - 1) break;
                t = call0(t, "get_parent");
            }
            slog("Noodle player track: %s chain: %s", which ? "head" : "origin", line);
        }
    }
    g_player_origin = origin; g_player_origin_tick++; memcpy(g_player_origin_base, g_tk.obase, 12);
    float p[3], r[4], s[3];
    tk_track_xf(g_tk.player, p, r, s);
    static unsigned dbg;
    if (dbg++ % 180 == 0 && dbg < 2000) {
        an_v3 now = g_tr.get_pos(origin, g_tr.m_get_pos);
        void *cam = *(void **)((char *)pt + NX_PT_HEAD);
        float wp[3] = { 0, 0, 0 };
        if (cam) { void *bx = call0(cam, "get_position"); (void)bx; }
        slog("Noodle player track: t %.1f s, origin local position read back %.2f %.2f %.2f, track gives %.2f %.2f %.2f, head world %.2f %.2f %.2f",
             g_song_time, now.x, now.y, now.z, p[0], p[1], p[2], ME_F(pt, NX_PT_HEAD_WORLD_POS), ME_F(pt, NX_PT_HEAD_WORLD_POS + 4), ME_F(pt, NX_PT_HEAD_WORLD_POS + 8));
        (void)wp;
    }
    g_tr.set_pos(origin, (an_v3){ g_tk.obase[0] + p[0], g_tk.obase[1] + p[1], g_tk.obase[2] + p[2] }, g_tr.m_set_pos);
    g_tr.set_rot(origin, (an_q){ r[0], r[1], r[2], r[3] }, g_tr.m_set_rot);
    memcpy(g_tk.mp, p, 12); memcpy(g_tk.mr, r, 16); g_tk.moved = true;
}
// The game places notes relative to the head ("pseudo local" values of PlayerTransforms). With the player on a track
// the mod replaces these values with ones relative to the track's object (PlayerTransformsNoodlePatch), so a note
// does not follow the moved player. Same here, after the game's own update.
// VERIFIED (dump): PlayerTransforms head pos 0x80, rot 0x8C, z only 0x9C, left hand 0xA8/0xB4, right hand 0xC4/0xD0.
// ASSUMED: the parents of the origin are at the world's zero, so the game's values are world values.
typedef void (*PtUpdate_t)(void *self, void *mi);
static PtUpdate_t o_NxPlayerXf;
static void hk_NxPlayerXf(void *self, void *mi) {
    o_NxPlayerXf(self, mi);
    if (!self || !g_tk.moved || !g_tk.origin || *(void **)((char *)self + NX_PT_ORIGIN) != g_tk.origin || *((uint8_t *)self + NX_PT_OVERRIDE_HEAD)) return;
    float inv[4]; q_conj(g_tk.mr, inv);
    const int32_t pos[3] = { NX_PT_HEAD_POS, NX_PT_LEFT_POS, NX_PT_RIGHT_POS }, rot[3] = { NX_PT_HEAD_ROT, NX_PT_LEFT_ROT, NX_PT_RIGHT_ROT };
    for (int i = 0; i < 3; i++) {
        float *p = &ME_F(self, pos[i]), *q = &ME_F(self, rot[i]), d[3] = { p[0] - g_tk.mp[0], p[1] - g_tk.mp[1], p[2] - g_tk.mp[2] }, o[3], oq[4];
        an_rotate(inv, d, o); memcpy(p, o, 12);
        nx_quat_mul(inv, q, oq); memcpy(q, oq, 16);
    }
    const float z[3] = { 0, 0, 1 }; float f[3]; an_rotate(g_tk.mr, z, f);
    const float *hp = &ME_F(self, NX_PT_HEAD_POS); float dot = hp[0] * f[0] + hp[1] * f[1] + hp[2] * f[2];
    for (int k = 0; k < 3; k++) ME_F(self, NX_PT_HEAD_Z_POS + 4 * k) = dot * f[k];
}
static const struct nx_entry *g_sl_chain;  // the chain whose links are being made right now (see hk_SlBurst)
static unsigned g_sl_links;
static void hk_NxNoteInit(void *self, void *data, void *spawn, float end_rotation, float scale, int look, int random, void *mi) {
    const struct nx_entry *e = data ? nx_tab_get(data) : NULL;
    if (g_sl_chain && data && !e) {
        struct nx_entry link = *g_sl_chain;
        link.key = data; link.beat = ME_F(data, NX_OBJ_BEAT);
        link.flags &= ~(uint32_t)(NX_F_POSX | NX_F_POSY | NX_F_TAIL | NX_F_FLIPX | NX_F_FLIPY | NX_F_GRAV | NX_F_W | NX_F_H);
        if (link.flags) { nx_tab_put(&link); e = nx_tab_get(data); }
        if (link.flags & NX_F_FAKE) ME_I(data, NX_ND_SCORING) = -1;
        if (g_sl_links++ < 4) slog("Noodle chain link: note at %.2f s takes the chain's data (flags 0x%x)", ME_F(data, BDI_TIME), link.flags);
    }
    if (e && (e->flags & NX_F_LOOK)) look = 0;
    if (self) mv_apply_note(self, e);
    if (g_mv.own && data && g_mv.notes_logged++ < 40) {
        void *nm = self ? *(void **)((char *)self + NC_MOVEMENT) : NULL, *pv = nm ? *(void **)((char *)nm + NM_PROVIDER) : NULL;
        slog("Noodle movement note: time %.2f s, spawned %.3f s before it, %s provider (half jump %.3f s, distance %.2f)", ME_F(data, BDI_TIME),
             ME_F(data, BDI_TIME) - g_song_time, pv == g_mv.real ? "level" : "own", pv ? ME_F(pv, MV_HALF_DUR) : 0, pv ? ME_F(pv, MV_JUMP_DIST) : 0);
    }
    o_NxNoteInit(self, data, spawn, end_rotation, scale, look, random, mi);
    if (e && self && (e->flags & (NX_F_ROT3 | NX_F_LROT))) nx_note_rotation(self, e);
    if (g_tk.nev && self) an_transform_api(self);
    if (g_an_nobjs && self && g_tr.ready) {  // a pooled note may still carry the scale of an animated one
        void *tr = g_tr.get_tr(self, g_tr.m_get_tr);
        if (tr) g_tr.set_scale(tr, (an_v3){ 1, 1, 1 }, g_tr.m_set_scale);
    }
    if (is_class(self, "BombNoteController", &g_k_bnc)) {
        if (e && (e->flags & NX_F_UNINT)) nx_set_can_be_cut(*(void **)((char *)self + NX_BNC_CUT), false);
        ch_bomb(self, e);
    }
}

// ObstacleController.Init(ObstacleData, in ObstacleSpawnData): a fake or uninteractable wall gets an empty
// collision box (the mod: ObstacleInitNoodlifier sets bounds.size to zero for uninteractable walls and makes
// PlayerHeadAndObstacleInteraction skip fake ones).
// VERIFIED: Init writes _bounds at [this+0xA4] (16 bytes at 0x1B761EA, 8 more at 0x1B761E3); one direct caller
//   plus the virtual slot 7; the first 20 bytes are pushes and `sub rsp, imm32`.
// ASSUMED: Bounds is centre then extents; an empty box never contains the head and makes no saber sparks.
typedef void (*NxObstInit_t)(void *self, void *data, void *spawn, void *mi);
static NxObstInit_t o_NxObstInit;
static void hk_NxObstInit(void *self, void *data, void *spawn, void *mi) {
    const struct nx_entry *e = data ? nx_tab_get(data) : NULL;
    o_NxObstInit(self, data, spawn, mi);
    if (e && (e->flags & (NX_F_FAKE | NX_F_UNINT))) memset((char *)self + OC_BOUNDS + 0xC, 0, 12);
}

// MERGE POINT f. Needs the Mapping Extensions hooks (their converter, spawn and copy hooks call into this file).
// ---------------------------------------------------------------- Chroma: colours of single objects
// The game takes the colour of a note and of a wall from the colour scheme each time the object is set up.
// The hook puts the object's own colour into the scheme for the length of that one call.
// VERIFIED in the disassembly: ColorNoteVisuals.HandleNoteControllerDidInit (0x1B66DE0) reads
//   [this+0x48] (ColorManager) -> [+0x10] (ColorScheme) -> +0x34 (saber A) or +0x44 (saber B), 16 bytes, and
//   stores the result at this+0x58; ObstacleController.Init (0x1B75D30) reads [this+0x60] -> [+0x10] -> +0x54
//   and stores it at this+0xDC.
// NOT VERIFIED: that mirrored notes, cut effects and debris take the same colour.
typedef void (*ChVis_t)(void *self, void *nc, void *mi);
static ChVis_t o_ChNoteVis;
static void hk_ChNoteVis(void *self, void *nc, void *mi) {
    void *ctl = self ? *(void **)((char *)self + CH_VIS_CONTROLLER) : NULL;
    void *note = ctl ? *(void **)((char *)ctl + NX_NC_NOTE_DATA) : NULL;
    void *cm = self ? *(void **)((char *)self + CH_VIS_MANAGER) : NULL;
    void *scheme = cm ? *(void **)((char *)cm + CH_CM_SCHEME) : NULL;
    const struct nx_entry *e = scheme && g_nx_count && is_class(note, "NoteData", &g_k_note) ? nx_tab_get(note) : NULL;
    g_nx_spawned = true;
    if (!e || !(e->flags & NX_F_COLOR)) { o_ChNoteVis(self, nc, mi); return; }
    float saved[8], *both = (float *)((char *)scheme + CS_A);  // saber A and saber B colours, side by side
    memcpy(saved, both, sizeof(saved));
    memcpy(both, e->col, 16); memcpy(both + 4, e->col, 16);
    o_ChNoteVis(self, nc, mi);
    memcpy(both, saved, sizeof(saved));
    const float *got = (const float *)((char *)self + CH_VIS_COLOR);
    if (g_ch_notes++ < 6) slog("Chroma note: beat %.2f wants %.2f %.2f %.2f, the game stored %.2f %.2f %.2f %.2f", e->beat,
                               e->col[0], e->col[1], e->col[2], got[0], got[1], got[2], got[3]);
}
typedef void (*ChObst_t)(void *self, void *data, void *spawn, void *mi);
static ChObst_t o_ChObstInit;
// The third value of `_scale` / `size` is the wall's length in lanes (the mod: ObstacleInitNoodlifier puts it in place
// of speed * duration; the wall's times stay those of its duration). Here the game's Init runs with the duration that
// gives this length, then duration and times are put back.
// ASSUMED: Init takes the wall's speed from its provider as jump distance / jump duration.
static void ch_obst_orig(void *self, void *data, void *spawn, void *mi, const struct nx_entry *e) {
    void *pv = self && data && e && (e->flags & NX_F_LEN) && g_nx_noodle ? *(void **)((char *)self + OC_PROVIDER) : NULL;
    float speed = pv && ME_F(pv, MV_JUMP_DUR) > 0.001f ? ME_F(pv, MV_JUMP_DIST) / ME_F(pv, MV_JUMP_DUR) : 0;
    if (speed <= 0.01f) { o_ChObstInit(self, data, spawn, mi); return; }
    float dur = ME_F(data, OD_DURATION), want = e->sl * 0.6f / speed;
    ME_F(data, OD_DURATION) = want;
    o_ChObstInit(self, data, spawn, mi);
    ME_F(data, OD_DURATION) = dur;
    ME_F(self, OC_DURATION) = dur; ME_F(self, OC_T_AVOIDED) -= want - dur; ME_F(self, OC_T_FINISH) -= want - dur;  // _obstacleDuration, avoided mark, finish
    static unsigned lines;
    if (lines++ < 4) slog("Noodle wall length: %.2f lanes at speed %.2f -> length %.2f m (duration %.3f s kept, finish %.3f)", e->sl, speed, ME_F(self, OC_LENGTH), dur, ME_F(self, OC_T_FINISH));
}
static void ch_obst_init(void *self, void *data, void *spawn, void *mi) {
    void *cm = self ? *(void **)((char *)self + CH_OC_MANAGER) : NULL;
    void *scheme = cm ? *(void **)((char *)cm + CH_CM_SCHEME) : NULL;
    const struct nx_entry *e = scheme && g_nx_count && is_class(data, "ObstacleData", &g_k_obst) ? nx_tab_get(data) : NULL;
    g_nx_spawned = true;
    if (self && g_nx_noodle) mv_apply_wall(self, data && g_nx_count ? nx_tab_get(data) : NULL);
    if (!e || !(e->flags & NX_F_COLOR)) {
        ch_obst_orig(self, data, spawn, mi, e);
        // A fake or uninteractable wall gets an empty collision box (see hk_NxObstInit of the draft).
        if (e && (e->flags & (NX_F_FAKE | NX_F_UNINT))) memset((char *)self + OC_BOUNDS + 0xC, 0, 12);
        return;
    }
    float saved[4], *c = (float *)((char *)scheme + CS_WALL);
    memcpy(saved, c, sizeof(saved));
    memcpy(c, e->col, 16);
    ch_obst_orig(self, data, spawn, mi, e);
    memcpy(c, saved, sizeof(saved));
    if (e->flags & (NX_F_FAKE | NX_F_UNINT)) memset((char *)self + OC_BOUNDS + 0xC, 0, 12);
    const float *got = (const float *)((char *)self + CH_OC_COLOR);
    if (g_ch_walls++ < 6) slog("Chroma wall: beat %.2f wants %.2f %.2f %.2f, the game stored %.2f %.2f %.2f %.2f", e->beat,
                               e->col[0], e->col[1], e->col[2], got[0], got[1], got[2], got[3]);
}

// Noodle Extensions, walls: rotation of the whole lane about three axes (`_rotation` as an array) and the wall's own
// rotation (`_localRotation`). The mod: ObstacleInitNoodlifier sets _worldRotation and
// transform.localRotation = worldRotation * localRotation.
// VERIFIED on the console. ObstacleController._worldRotation is at 0x120; ManualUpdate turns
//   the position with it each frame.
// ASSUMED: Init leaves transform.localRotation equal to the world rotation and nothing changes it later.
static void nx_quat_euler(const float *deg, float *q) {  // Unity order: z, then x, then y
    float h = 0.0087266462f, sx = sinf(deg[0] * h), cx = cosf(deg[0] * h), sy = sinf(deg[1] * h), cy = cosf(deg[1] * h),
          sz = sinf(deg[2] * h), cz = cosf(deg[2] * h);
    q[0] = cy * sx * cz + sy * cx * sz; q[1] = sy * cx * cz - cy * sx * sz;
    q[2] = cy * cx * sz - sy * sx * cz; q[3] = cy * cx * cz + sy * sx * sz;
}
static void nx_quat_mul(const float *a, const float *b, float *o) {
    float r[4] = { a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
                   a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2] };
    memcpy(o, r, 16);
}
static void nx_wall_rotation(void *self, const struct nx_entry *e) {
    static const MethodInfo *m_tr, *m_set;
    if (!m_tr) m_tr = p_class_get_method_from_name(p_object_get_class(self), "get_transform", 0);
    void *tr = m_tr ? invoke("get_transform", m_tr, self, NULL) : NULL;
    if (!tr) return;
    if (!m_set) m_set = p_class_get_method_from_name(p_object_get_class(tr), "set_localRotation", 1);
    if (!m_set) return;
    float *world = (float *)((char *)self + OC_WORLD_ROTATION), q[4], l[4];
    if (e->flags & NX_F_ROT3) { nx_quat_euler(e->rot, q); memcpy(world, q, 16); }
    memcpy(q, world, 16);
    if (e->flags & NX_F_LROT) { nx_quat_euler(e->lrot, l); nx_quat_mul(q, l, q); }
    void *a[1] = { q };
    invoke("Transform.set_localRotation", m_set, tr, a);
    if (g_nx_wall_rot++ < 6) slog("Noodle wall rotation: beat %.2f world %.1f %.1f %.1f (%s) local %.1f %.1f %.1f -> %.3f %.3f %.3f %.3f",
                                  e->beat, e->rot[0], e->rot[1], e->rot[2], e->flags & NX_F_ROT3 ? "set" : "kept", e->lrot[0], e->lrot[1],
                                  e->lrot[2], q[0], q[1], q[2], q[3]);
}
// The game's wall update calls GetObstacleLength every frame and stores the result in _length (VERIFIED: one call
// site, 0x1B584B8, followed by the store to this+0x98). The mod patches that function the same way (UseCustomLength).
typedef float (*ObLen_t)(void *self, void *mi);
static ObLen_t o_NxObstLen;
static float hk_NxObstLen(void *self, void *mi) {
    void *data = self && g_nx_count && g_nx_noodle ? *(void **)((char *)self + OC_DATA) : NULL;  // _obstacleData
    const struct nx_entry *e = data ? nx_tab_get(data) : NULL;
    if (e && (e->flags & NX_F_LEN)) return e->sl * 0.6f;
    return o_NxObstLen(self, mi);
}
static void hk_ChObstInit(void *self, void *data, void *spawn, void *mi) {
    uint64_t t0 = pf_tsc();
    ch_obst_init(self, data, spawn, mi);
    const struct nx_entry *e = self && data && g_nx_count && g_nx_noodle ? nx_tab_get(data) : NULL;
    if (e && (e->flags & (NX_F_ROT3 | NX_F_LROT))) nx_wall_rotation(self, e);
    if (g_an_nobjs && self && g_tr.ready) {  // a pooled wall may still carry the scale of an animated one
        void *tr = g_tr.get_tr(self, g_tr.m_get_tr);
        if (tr) g_tr.set_scale(tr, (an_v3){ 1, 1, 1 }, g_tr.m_set_scale);
        unsigned h = (unsigned)(((uintptr_t)self >> 4) * 2654435761u) & (PF_HID - 1);
        if (g_hid[h] == self) g_hid[h] = NULL;
    }
    if (self && g_pf_logged < 8) {
        g_pf_logged++;
        void *pv = *(void **)((char *)self + OC_PROVIDER);
        slog("wall times: song %.2f s, wall at %.2f s, start offset %.3f, three quarters %.3f, avoided %.3f, finish %.3f, duration %.3f, "
             "length %.2f; provider speed %.2f half jump %.3f", g_song_time, data ? ME_F(data, BDI_TIME) : 0, ME_F(self, OC_START_OFFSET),
             ME_F(self, OC_T_THREE_QUARTERS), ME_F(self, OC_T_AVOIDED), ME_F(self, OC_T_FINISH), ME_F(self, OC_DURATION),
             ME_F(self, OC_LENGTH), pv ? ME_F(pv, MV_NJS) : 0, pv ? ME_F(pv, MV_HALF_DUR) : 0);
    }
    if (self && !(g_perf & (1 | 8 | 16 | 64))) pf_thin(self, e);
    // Experiments with the wall's renderers: perf 1 none is drawn, 8 no glow, 16 no fill (the translucent core).
    static bool touched;
    if (self && ((g_perf & (1 | 8 | 16)) || touched)) {
        touched = true;
        static void *t_rend; static const MethodInfo *m_all, *m_en;
        if (!t_rend) { Il2CppClass *k = find_class_any("UnityEngine.Renderer"); if (k) t_rend = p_type_get_object(p_class_get_type(k)); }
        if (!m_all) m_all = p_class_get_method_from_name(p_object_get_class(self), "GetComponentsInChildren", 2);
        bool inactive = true; void *a[2] = { t_rend, &inactive };
        void *arr = t_rend && m_all ? invoke("GetComponentsInChildren", m_all, self, a) : NULL;
        uint64_t n = arr ? *(uint64_t *)((char *)arr + 0x18) : 0;
        static unsigned logged;
        for (uint64_t i = 0; i < n && i < 32; i++) {
            void *r = *(void **)((char *)arr + 0x20 + 8 * i);
            if (!r) continue;
            char name[64]; obj_name(r, name, sizeof(name));
            bool on = !(g_perf & 1);
            if ((g_perf & 8) && strstr(name, "Glow")) on = false;
            if ((g_perf & 16) && strstr(name, "Core")) on = false;
            if (!m_en) m_en = p_class_get_method_from_name(p_object_get_class(r), "set_enabled", 1);
            void *b[1] = { &on };
            if (m_en) invoke("Renderer.set_enabled", m_en, r, b);
            if (logged < 8) { logged++; slog("wall renderer %u of %u: %s (%s) -> %s", (unsigned)i, (unsigned)n, name, cls_name(r), on ? "on" : "off"); }
        }
    }
    uint64_t d = pf_tsc() - t0;
    g_pf_init_tsc += d; g_pf_init_n++;
    if (d > g_pf_init_worst) g_pf_init_worst = d;
}
// Three managers that look at the walls every frame: only timed here.
typedef void (*PfMgr_t)(void *self, void *mi);
static PfMgr_t o_PfMgr[3];
#define PF_MGR(i) static void hk_PfMgr##i(void *self, void *mi) { uint64_t t0 = pf_tsc(); o_PfMgr[i](self, mi); g_pf_mgr[i] += pf_tsc() - t0; }
PF_MGR(0) PF_MGR(2)
static void hk_PfMgr1(void *self, void *mi) {
    if (g_pf_nohead && g_nx_noodle && !(g_perf & 64) && fx_mine()) return;
    uint64_t t0 = pf_tsc(); o_PfMgr[1](self, mi); g_pf_mgr[1] += pf_tsc() - t0;
}
// ObstacleController.ManualUpdate(): timed, and a wall that is well behind the player ends at once.
// The game keeps a wall until the end of its flight, which is as long behind the player as in front of him (5 s in
// some wall maps), so about half of the live walls are out of sight. Ending them halves the per-frame work.
// On: rc "perf 2", or by itself for a level with PF_AUTO_WALLS walls or more. A wall ends when its far end is
// PF_BEHIND_M metres behind the player (at least PF_BEHIND_S seconds after it passed).
// VERIFIED: the first 15 bytes are pushes and `sub rsp`; the game ends a wall by calling finishedMovementEvent
//   (ObstacleController + 0x68) from this same function, the handler is BeatmapObjectManager.Despawn.
// DIFFERENT from the game: a player who turns round does not see the walls that passed.
#define PF_BEHIND_M 15.0f
#define PF_BEHIND_S 0.5f
// Path animation of a wall, applied after the game moved it (the mod: ObstacleUpdateNoodlifier and its GetPosForTime
// patch). Time: (song time - (wall time - half jump)) / (jump duration + wall duration).
// Positions are in lane units (0.6 m). A definite position replaces the game's position; it is relative to the
// wall's own lane position at the player's plane.
// ASSUMED: that lane position is the x and y the game gives the wall this frame (the mod uses the end position with
//   z = 0); transform.localScale of a wall is 1 without animation.
// DIFFERENT from the mod: dissolve only shows or hides the wall (hidden at 0), no cutout effect.
static unsigned g_an_applied, g_an_logged;
static void an_wall(void *self, void *data, void *pv, const struct nx_entry *e) {
    if (!an_transform_api(self)) return;
    float half = ME_F(pv, MV_HALF_DUR), jump = ME_F(pv, MV_JUMP_DUR), span = jump + ME_F(self, OC_DURATION);
    float t = span > 0 ? (g_song_time - (ME_F(data, BDI_TIME) - half)) / span : 0;
    if (t < 0) t = 0; else if (t > 1) t = 1;
    void *tr = g_tr.get_tr(self, g_tr.m_get_tr);
    if (!tr) return;
    {   // a wall that is fully dissolved is not shown: nothing else of its animation is worth computing this frame
        float d0[4];
        unsigned h = (unsigned)(((uintptr_t)self >> 4) * 2654435761u) & (PF_HID - 1);
        if (!(g_perf & 64) && an_get(e, AN_DISSOLVE, t, false, d0) && d0[0] <= 0) {
            g_tr.set_scale(tr, (an_v3){ 0, 0, 0 }, g_tr.m_set_scale);
            g_hid[h] = self;
            g_an_hidden++;
            return;
        }
        if (g_hid[h] == self) g_hid[h] = NULL;
    }
    float *world = (float *)((char *)self + OC_WORLD_ROTATION), used[4], v[3], q[4], r[4];
    memcpy(used, world, 16);  // what the game turned the position with this frame
    bool has_rot = an_get(e, AN_ROT, t, true, q), has_lrot = an_get(e, AN_LROT, t, true, r);
    float w[4]; memcpy(w, used, 16);
    float pp[3], pr[4], ps[3];
    bool par = tk_parent_xf(e, pp, pr, ps);
    if (has_rot || has_lrot || par) {
        float base[4];
        if (e->flags & NX_F_ROT3) nx_quat_euler(e->rot, base);
        else { float deg[3] = { 0, (float)ME_I(data, NX_OBJ_ROTATION), 0 }; nx_quat_euler(deg, base); }
        memcpy(w, base, 16);
        if (has_rot) { nx_quat_mul(base, q, w); memcpy(world, w, 16); }
        float full[4]; memcpy(full, w, 16);
        if (e->flags & NX_F_LROT) { float l[4]; nx_quat_euler(e->lrot, l); nx_quat_mul(full, l, full); }
        if (has_lrot) nx_quat_mul(full, r, full);
        if (par) nx_quat_mul(pr, full, full);
        g_tr.set_rot(tr, (an_q){ full[0], full[1], full[2], full[3] }, g_tr.m_set_rot);
    }
    bool has_def = an_get(e, AN_DEFPOS, t, false, v), has_pos = false; float off[3];
    has_pos = an_get(e, AN_POS, t, false, off);
    if (has_def || has_pos || has_rot || par) {
        an_v3 got = g_tr.get_pos(tr, g_tr.m_get_pos);
        float inv[4] = { -used[0], -used[1], -used[2], used[3] }, in[3] = { got.x, got.y, got.z }, p[3];
        an_rotate(inv, in, p);
        if (has_def) { p[0] += v[0] * 0.6f; p[1] += v[1] * 0.6f; p[2] = v[2] * 0.6f; }
        if (has_pos) { p[0] += off[0] * 0.6f; p[1] += off[1] * 0.6f; p[2] += off[2] * 0.6f; }
        float out[3]; an_rotate(w, p, out);
        if (par) { for (int k = 0; k < 3; k++) out[k] *= ps[k]; an_rotate(pr, out, out); for (int k = 0; k < 3; k++) out[k] += pp[k]; }
        g_tr.set_pos(tr, (an_v3){ out[0], out[1], out[2] }, g_tr.m_set_pos);
        if (g_an_logged < 6 && has_def) {
            g_an_logged++;
            slog("Noodle animation wall: time %.2f s at %.3f of its path, game position %.2f %.2f %.2f, definite %.2f %.2f %.2f -> %.2f %.2f %.2f",
                 ME_F(data, BDI_TIME), t, in[0], in[1], in[2], v[0], v[1], v[2], out[0], out[1], out[2]);
        }
    }
    float s[3] = { 1, 1, 1 }, d[3];
    bool has_scale = an_get(e, AN_SCALE, t, false, s);
    if (par) { has_scale = true; for (int k = 0; k < 3; k++) s[k] *= ps[k]; }
    if (an_get(e, AN_DISSOLVE, t, false, d)) { has_scale = true; if (d[0] <= 0) s[0] = s[1] = s[2] = 0; }
    // PS4 ONLY, not in the mod: wall art uses walls a few millimetres thick that the PC shows through bloom. Here
    // such a wall is thinner than a pixel and vanishes, so each side is kept at 1.5 mrad of the view at least.
    // Switch off with `perf 32`.
    if (!(g_perf & 32) && (s[0] > 0 || s[1] > 0 || s[2] > 0)) {
        float dim[3] = { ME_F(self, OC_WIDTH) * s[0], ME_F(self, OC_HEIGHT) * s[1], ME_F(self, OC_LENGTH) * s[2] };
        if (dim[0] < 0.06f || dim[1] < 0.06f || dim[2] < 0.06f) {
            an_v3 at = g_tr.get_pos(tr, g_tr.m_get_pos);
            float min = sqrtf(at.x * at.x + at.y * at.y + at.z * at.z) * 0.0015f;
            if (min > 0.06f) min = 0.06f;
            for (int k = 0; k < 3; k++) {
                float base = ME_F(self, k == 0 ? OC_WIDTH : k == 1 ? OC_HEIGHT : OC_LENGTH);
                if (dim[k] < min && base > 0.0001f) { s[k] = min / base; has_scale = true; }
            }
        }
    }
    if (has_scale) g_tr.set_scale(tr, (an_v3){ s[0], s[1], s[2] }, g_tr.m_set_scale);
    // Animated colour (Chroma): the wall's colour field and the game's own function that colours the wall, with the
    // arguments its Init uses (width times 0.98, read from the code). ASSUMED: the last argument (an offset of the
    // wall's pattern, a random number in Init) may be any fixed number; the wall's time is used.
    float c[4];
    if (an_get(e, AN_COLOR, t, false, c)) {
        float *cur = (float *)((char *)self + CH_OC_COLOR); void *so = *(void **)((char *)self + OC_STRETCHABLE);
        if (so && (fabsf(cur[0] - c[0]) > 0.004f || fabsf(cur[1] - c[1]) > 0.004f || fabsf(cur[2] - c[2]) > 0.004f)) {
            typedef struct { float r, g, b, a; } col4;
            void (*set_all)(void *, float, float, float, col4, float, const MethodInfo *) = AT(T[T_X_STRETCH_SETALL].rva);  // StretchableObstacle.SetAllProperties
            memcpy(cur, c, 12);
            set_all(so, ME_F(self, OC_WIDTH) * 0.98f, ME_F(self, OC_HEIGHT), ME_F(self, OC_LENGTH), (col4){ c[0], c[1], c[2], cur[3] }, ME_F(data, BDI_TIME), NULL);
            static unsigned lines; static float last;
            if (g_song_time < last) { lines = 0; last = g_song_time; }
            if (lines < 6 && g_song_time - last > 0.5f) { lines++; last = g_song_time; slog("Chroma animated colour: wall at %.2f s, path %.2f, colour %.2f %.2f %.2f", ME_F(data, BDI_TIME), t, c[0], c[1], c[2]); }
        }
    }
    g_an_applied++;
}
typedef void (*PfObstUpdate_t)(void *self, void *mi);
static PfObstUpdate_t o_PfObstUpdate;
static void hk_PfObstUpdate(void *self, void *mi) {
    uint64_t t0 = pf_tsc();
    // A level that raises the spawn-ahead time makes every wall that early (see hk_MvInit). On PC a wall exists only
    // from its own start, half a jump and the 0.5 s of the first movement before its time. Until then the wall is
    // not shown here, and its update runs every eighth frame only.
    if (g_an_wait_notes && g_nx_noodle && self && !(g_perf & 64)) {
        void *data = *(void **)((char *)self + OC_DATA), *pv = *(void **)((char *)self + OC_PROVIDER);
        if (data && pv && an_transform_api(self)) {
            float start = ME_F(data, BDI_TIME) - ME_F(pv, MV_HALF_DUR) - 0.5f;
            unsigned h = (unsigned)(((uintptr_t)self >> 4) * 2654435761u) & (PF_HID - 1);
            if (g_song_time < start) {
                if (g_hid[h] != self) {
                    void *tr = g_tr.get_tr(self, g_tr.m_get_tr);
                    if (tr) { g_tr.set_scale(tr, (an_v3){ 0, 0, 0 }, g_tr.m_set_scale); g_hid[h] = self; }
                }
                if (!((g_ft_n + h) & 7)) o_PfObstUpdate(self, mi);
                g_an_hidden++; g_pf_upd_tsc += pf_tsc() - t0; g_pf_upd_n++;
                return;
            }
            if (g_song_time < start + 0.25f) {  // back to full size; an animated wall gets its own scale below
                void *tr = g_tr.get_tr(self, g_tr.m_get_tr);
                if (tr) g_tr.set_scale(tr, (an_v3){ 1, 1, 1 }, g_tr.m_set_scale);
                if (g_hid[h] == self) g_hid[h] = NULL;
            }
        }
    }
    // PS4 ONLY, not in the mod: a wall that cannot be touched and is fully dissolved right now is neither seen nor
    // felt, so the game's own update of it runs only every eighth frame (walls take turns). The game computes a
    // wall from the song time, not from the last frame, so nothing is lost; the full update always runs once the
    // wall's flight is over, so it ends as usual. Wall art keeps most of its walls hidden most of the time.
    if (g_an_nobjs && g_nx_noodle && self && !(g_perf & 64)) {
        void *data = *(void **)((char *)self + OC_DATA), *pv = *(void **)((char *)self + OC_PROVIDER);
        const struct nx_entry *e = data && pv ? nx_tab_get(data) : NULL;
        if (e && (e->anim || e->track[0]) && (e->flags & (NX_F_FAKE | NX_F_UNINT))) {
            tk_advance();
            float half = ME_F(pv, MV_HALF_DUR), span = ME_F(pv, MV_JUMP_DUR) + ME_F(self, OC_DURATION), d0[4];
            float t = span > 0 ? (g_song_time - (ME_F(data, BDI_TIME) - half)) / span : 0;
            unsigned h = (unsigned)(((uintptr_t)self >> 4) * 2654435761u) & (PF_HID - 1);
            if (t < 0) t = 0;  // a wall that waits for its flight has the animation's first values
            if (t < 1 && ((g_ft_n + h) & 7) && an_get(e, AN_DISSOLVE, t, false, d0) && d0[0] <= 0 && an_transform_api(self)) {
                if (g_hid[h] != self) {
                    void *tr = g_tr.get_tr(self, g_tr.m_get_tr);
                    if (tr) { g_tr.set_scale(tr, (an_v3){ 0, 0, 0 }, g_tr.m_set_scale); g_hid[h] = self; }
                }
                if (g_hid[h] == self) { g_an_hidden++; g_pf_skipped++; g_pf_upd_tsc += pf_tsc() - t0; g_pf_upd_n++; return; }
            }
        }
    }
    o_PfObstUpdate(self, mi);
    if (g_an_nobjs && g_nx_noodle && self) {
        void *data = *(void **)((char *)self + OC_DATA), *pv = *(void **)((char *)self + OC_PROVIDER);
        const struct nx_entry *e = data && pv ? nx_tab_get(data) : NULL;
        if (e && (e->anim || e->track[0])) { tk_advance(); an_wall(self, data, pv, e); g_pf_upd_tsc += pf_tsc() - t0; g_pf_upd_n++; return; }
    }
    if (((g_perf & 2) || g_pf_auto) && self) {
        void *data = *(void **)((char *)self + OC_DATA), *pv = *(void **)((char *)self + OC_PROVIDER);
        void *ev = *(void **)((char *)self + OC_FINISHED_EVENT);
        if (data && pv && ev && !*((char *)self + OC_DISSOLVING)) {
            float njs = ME_F(pv, MV_NJS), half = ME_F(pv, MV_HALF_DUR), end = ME_F(data, BDI_TIME) + ME_F(self, OC_DURATION);
            float margin = njs > 0.1f ? PF_BEHIND_M / njs : 100;
            if (margin < PF_BEHIND_S) margin = PF_BEHIND_S;
            // only well before the game would end it by itself (the flight ends half a jump after the wall's end)
            if (g_song_time > end + margin && g_song_time < end + half - 0.2f) {
                static const MethodInfo *m_inv;
                if (!m_inv) m_inv = p_class_get_method_from_name(p_object_get_class(ev), "Invoke", 1);
                void *a[1] = { self };
                if (m_inv) { invoke("finishedMovementEvent", m_inv, ev, a); g_pf_early++; }
            }
        }
    }
    g_pf_upd_tsc += pf_tsc() - t0; g_pf_upd_n++;
}

// Chroma, bombs: the colour is a property of the bomb's material ("_SimpleColor" on the PC).
// Bombs are pooled, so a bomb that was coloured gets the default colour back when it is reused without a colour.
// ASSUMED: the first renderer under the bomb is its body and its material has "_SimpleColor".
static void ch_bomb(void *ctl, const struct nx_entry *e) {
    enum { N = 64 };
    static void *coloured[N];
    static float def[4]; static bool have_def;
    static unsigned logged;
    bool want = e && (e->flags & NX_F_COLOR);
    int slot = -1, free_slot = -1;
    for (int i = 0; i < N; i++) { if (coloured[i] == ctl) slot = i; else if (!coloured[i] && free_slot < 0) free_slot = i; }
    if (!want && slot < 0) return;
    static void *t_rend; static const MethodInfo *m_gcic;
    if (!t_rend) { Il2CppClass *k = find_class_any("UnityEngine.MeshRenderer"); if (k) t_rend = p_type_get_object(p_class_get_type(k)); }
    if (!m_gcic) m_gcic = p_class_get_method_from_name(p_object_get_class(ctl), "GetComponentInChildren", 2);
    if (!t_rend || !m_gcic) return;
    bool yes = true; void *a2[2] = { t_rend, &yes };
    void *rend = invoke("GetComponentInChildren", m_gcic, ctl, a2);
    void *mat = rend ? call0(rend, "get_material") : NULL;
    if (!mat) return;
    static const MethodInfo *m_get, *m_set;
    if (!m_get) { m_get = p_class_get_method_from_name(p_object_get_class(mat), "GetColor", 1); m_set = p_class_get_method_from_name(p_object_get_class(mat), "SetColor", 2); }
    if (!m_get || !m_set) return;
    void *name = p_string_new("_SimpleColor");
    void *a1[1] = { name };
    if (!have_def) {
        Il2CppObject *o = invoke("Material.GetColor", m_get, mat, a1);
        if (!o) return;
        memcpy(def, (char *)o + 0x10, 16); have_def = true;
    }
    float col[4]; memcpy(col, want ? e->col : def, 16);
    void *as[2] = { name, col };
    invoke("Material.SetColor", m_set, mat, as);
    if (want) { if (slot < 0 && free_slot >= 0) coloured[free_slot] = ctl; } else coloured[slot] = NULL;
    if (logged++ < 6) {
        char mn[64]; obj_name(mat, mn, sizeof(mn));
        slog("Chroma bomb: material %s, default %.2f %.2f %.2f, set %.2f %.2f %.2f%s", mn, def[0], def[1], def[2], col[0], col[1], col[2], want ? "" : " (back to default)");
    }
}

// Chroma, _disableSpawnEffect: BeatEffectSpawner.HandleNoteDidStartJump(NoteController) makes the flash; skipped for such notes.
// VERIFIED: 0 direct call sites (a delegate), the first 20 bytes are pushes and `sub rsp, 0x98`.
typedef void (*ChSpawnFx_t)(void *self, void *nc, void *mi);
static ChSpawnFx_t o_ChSpawnFx;
static unsigned g_ch_nofx;
static void hk_ChSpawnFx(void *self, void *nc, void *mi) {
    const struct nx_entry *e = nx_of_controller(nc);
    if (e && (e->flags & NX_F_NOSPAWNFX)) { if (g_ch_nofx++ < 3) slog("Chroma: spawn effect skipped, beat %.2f", e->beat); return; }
    o_ChSpawnFx(self, nc, mi);
}

// ---- Noodle Extensions: arcs and chains ----
// `coordinates` and `tailCoordinates`: the game computes where the head and the tail of an arc or chain are in
// GetSliderSpawnData (0x1B5C1B0; rdi result, rsi the movement data, rdx the SliderData: read from the code). The
// result is head offset (3 floats), head gravity base, tail offset (3), tail gravity base. The x of each end and its
// gravity base are replaced the way nx_note_spawn does it for a note; the links of a chain are placed by the game
// between the two ends.
// ASSUMED: the y of an end's offset is the row the game starts it from and stays as the game computed it.
typedef float *(*SlSpawn_t)(float *ret, void *md, void *sd, void *mi);
static SlSpawn_t o_SlSpawn;
static unsigned g_sl_logged;
static float *hk_SlSpawn(float *ret, void *md, void *sd, void *mi) {
    o_SlSpawn(ret, md, sd, mi);
    const struct nx_entry *e = md && sd && g_nx_count ? nx_tab_get(sd) : NULL;
    if (!e || !(e->flags & (NX_F_POSX | NX_F_POSY | NX_F_TAIL))) {
        if (g_nx_noodle && md && sd) {  // as for a plain note: the mod's own highest jump height
            int h = ME_I(sd, SLD_HEAD_LAYER), t = ME_I(sd, SLD_TAIL_LAYER);
            if (h >= 0 && h <= 2) ret[3] += nx_high((float)h) - game_high(md, h);
            if (t >= 0 && t <= 2) ret[7] += nx_high((float)t) - game_high(md, t);
        }
        return ret;
    }
    int lines = ME_I(md, MD_LINES);
    float half = lines * 0.5f, num = -(lines - 1) * 0.5f;
    const float *right = &ME_F(md, MD_RIGHT);
    float before[8]; memcpy(before, ret, sizeof(before));
    if (e->flags & NX_F_POSX) { float x = (num + e->px + half) * kLane; ret[0] = right[0] * x; ret[2] = right[2] * x; }
    if (e->flags & NX_F_POSY) ret[3] += nx_high(e->py) - game_high(md, ME_I(sd, SLD_HEAD_LAYER));
    if (e->flags & NX_F_TAIL) {
        float x = (num + e->tx + half) * kLane;
        ret[4] = right[0] * x; ret[6] = right[2] * x;
        ret[7] += nx_high(e->ty) - game_high(md, ME_I(sd, SLD_TAIL_LAYER));
    }
    if (g_sl_logged++ < 6) slog("Noodle %s: time %.2f s, head x %.2f -> %.2f (gravity base %.2f -> %.2f), tail x %.2f -> %.2f (%.2f -> %.2f)",
                                ME_I(sd, SLD_TYPE) == 1 ? "chain" : "arc", ME_F(sd, BDI_TIME), before[0], ret[0], before[3], ret[3], before[4], ret[4], before[7], ret[7]);
    return ret;
}
// The links of a chain: BurstSliderSpawner.ProcessSliderData (0x1B5C6E0) makes a NoteData for each link and hands
// it to the spawner, which sets up a note object at once (NoteController.Init). While a chain with custom data is
// being processed, hk_NxNoteInit puts each link note into the table with the chain's data (colour, fake, not
// interactable, tracks, animation, speed), so every hook that works for a note works for the link. A fake chain's
// links score nothing. (The factory NoteData.CreateBurstSliderNoteData has no caller in the game code: inlined.)
typedef void (*SlBurst_t)(void *sd, void *spawn, int first, void *provider, void *delegate, void *mi);
static SlBurst_t o_SlBurst;
static void hk_SlBurst(void *sd, void *spawn, int first, void *provider, void *delegate, void *mi) {
    const struct nx_entry *e = sd && g_nx_count ? nx_tab_get(sd) : NULL;
    struct nx_entry copy;
    if (e) { copy = *e; g_sl_chain = &copy; }
    o_SlBurst(sd, spawn, first, provider, delegate, mi);
    g_sl_chain = NULL;
}
// The arc itself (SliderController; a chain has no object of its own, only its link notes).
// Init (0x1C52CC0): own speed and offset by giving the arc and its movement the provider that mv_clone makes for a
// note with the same values; colour by SliderController._initColor (0xE4), which is what the mod sets.
// ManualUpdate (0x1C55CC0): tracks and animation. Time along the path is the time since the head started its jump
// (SliderMovement._timeSinceHeadNoteJump 0xA4) over jump duration + length of the arc, as in the mod.
// ASSUMED: the provider's half jump duration is at 0x48 (the same field the note log reads); the position offset is
//   in lane units (0.6 m) and turned by the arc's lane rotation (SliderMovement._worldRotation 0x5C).
// Dissolve multiplies the alpha of the arc's colour (the colour the arc had after Init is kept in g_sl_base);
// rotation and scale are set on the arc's transform. An arc with own speed is in the table like a note, so the
// spawn-ahead time of the level already counts it.
// ASSUMED: the arc's transform has no rotated parent, so lane rotation * animated rotation is its local rotation.
// ASSUMED: a definite position moves the arc's object from where the game has it sideways and up by x and y, and
//   puts it at z along the lane; the head and tail places stay inside the arc's own shape.
typedef void (*SlInit_t)(void *self, int length_type, void *sd, void *spawn, float scale, float random, void *mi);
static SlInit_t o_SlInit;
static unsigned g_sl_init_logged, g_sl_anim_logged, g_sl_def_logged;
enum { SL_BASE = 64 };
static struct { void *arc; float col[4]; } g_sl_base[SL_BASE];
static unsigned g_sl_nbase;
static void hk_SlInit(void *self, int length_type, void *sd, void *spawn, float scale, float random, void *mi) {
    const struct nx_entry *e = sd && g_nx_count ? nx_tab_get(sd) : NULL;
    bool own = e && (e->flags & (NX_F_NJS | NX_F_OFFSET));
    if (self && g_mv.real && (g_mv.nclone || own)) {  // a pooled arc may still hold the provider of an earlier arc
        void *want = own ? mv_clone(e) : NULL, *mvmt = *(void **)((char *)self + SLC_MOVEMENT);
        if (!want) want = g_mv.real;
        mv_set(self, SLC_PROVIDER, want);
        if (mvmt) mv_set(mvmt, SLM_PROVIDER, want);
    }
    o_SlInit(self, length_type, sd, spawn, scale, random, mi);
    if (e && self && (e->flags & NX_F_COLOR)) memcpy((char *)self + SLC_COLOR, e->col, 16);
    if (self && g_an_nobjs && g_nx_noodle) {
        unsigned slot = SL_BASE;
        for (unsigned i = 0; i < SL_BASE && slot == SL_BASE; i++) if (g_sl_base[i].arc == self) slot = i;
        if (slot == SL_BASE) slot = g_sl_nbase++ % SL_BASE;
        g_sl_base[slot].arc = self; memcpy(g_sl_base[slot].col, (char *)self + SLC_COLOR, 16);
        void *mvmt = *(void **)((char *)self + SLC_MOVEMENT), *tr = mvmt ? *(void **)((char *)mvmt + SLM_TRANSFORM) : NULL;
        if (tr && g_tr.ready) g_tr.set_scale(tr, (an_v3){ 1, 1, 1 }, g_tr.m_set_scale);  // a pooled arc may carry the scale of an animated one
    }
    if (e && g_sl_init_logged++ < 6) slog("Noodle arc: time %.2f s set up (flags 0x%x%s%s)", ME_F(sd, BDI_TIME), e->flags, e->flags & NX_F_COLOR ? ", own colour" : "",
                                          own ? ", own speed or offset" : "");
}
typedef void (*SlUpdate_t)(void *self, void *mi);
static SlUpdate_t o_SlUpdate;
static void hk_SlUpdate(void *self, void *mi) {
    o_SlUpdate(self, mi);
    if (!g_an_nobjs || !g_nx_noodle || !self) return;
    void *sd = *(void **)((char *)self + SLC_DATA);
    const struct nx_entry *e = sd ? nx_tab_get(sd) : NULL;
    if (!e || !(e->anim || e->track[0])) return;
    tk_advance();
    char *mvmt = *(char **)((char *)self + SLC_MOVEMENT); void *pv = *(void **)((char *)self + SLC_PROVIDER);
    void *tr = mvmt ? *(void **)(mvmt + SLM_TRANSFORM) : NULL;
    if (!mvmt || !pv || !tr || !an_transform_api(self)) return;
    // the mod's time of an arc's animation: since the head's jump began, over 0.75 of a jump plus the arc's length
    float span = 1.5f * ME_F(pv, MV_HALF_DUR) + ME_F(sd, SLD_TAIL_TIME) - ME_F(sd, BDI_TIME), t = span > 0 ? ME_F(mvmt, SLM_TIME) / span : 0, off[3], col[4];
    if (t < 0) t = 0; else if (t > 1) t = 1;
    float def[3];
    bool has_pos = an_get(e, AN_POS, t, false, off), has_col = an_get(e, AN_COLOR, t, false, col), has_def = an_get(e, AN_DEFPOS, t, false, def);
    if (has_pos || has_def) {
        // In the lane's own axes: the definite position replaces the distance along the lane (the arc no longer
        // flies by itself) and shifts the arc sideways and up; the offset position is added.
        const float *w = (const float *)(mvmt + SLM_WORLD);
        float wi[4] = { -w[0], -w[1], -w[2], w[3] }, p[3], out[3];
        an_v3 got = g_tr.get_pos(tr, g_tr.m_get_pos);
        float in[3] = { got.x, got.y, got.z };
        an_rotate(wi, in, p);
        if (has_def) { p[0] += def[0] * 0.6f; p[1] += def[1] * 0.6f; p[2] = def[2] * 0.6f; }
        if (has_pos) { p[0] += off[0] * 0.6f; p[1] += off[1] * 0.6f; p[2] += off[2] * 0.6f; }
        an_rotate(w, p, out);
        g_tr.set_pos(tr, (an_v3){ out[0], out[1], out[2] }, g_tr.m_set_pos);
        if (has_def && g_sl_def_logged < 4 && t > 0.3f) {
            g_sl_def_logged++;
            slog("Noodle animation arc: definite position %.2f %.2f %.2f at %.3f of its path, game position %.2f %.2f %.2f -> %.2f %.2f %.2f", def[0], def[1], def[2], t,
                 in[0], in[1], in[2], out[0], out[1], out[2]);
        }
    }
    float dis[4], sc[3], qa[4], ql[4];
    bool has_dis = an_get(e, AN_DISSOLVE, t, false, dis), has_sc = an_get(e, AN_SCALE, t, false, sc);
    bool has_rot = an_get(e, AN_ROT, t, true, qa), has_lrot = an_get(e, AN_LROT, t, true, ql);
    // Dissolve as in the mod: the arc's own cutout effect (1 - dissolve), not its alpha.
    // VERIFIED (dump): SliderControllerBase._cutoutAnimateEffect 0x28, CutoutAnimateEffect.SetCutout(float) 0x1C629A0.
    void *fx = has_dis ? *(void **)((char *)self + SLC_CUTOUT) : NULL;
    if (fx) {
        void (*set)(void *, float, const MethodInfo *) = AT(T[T_X_CUTOUT_ANIM].rva);
        set(fx, 1 - (dis[0] < 0 ? 0 : dis[0] > 1 ? 1 : dis[0]), NULL);
    }
    if (has_col) memcpy((char *)self + SLC_COLOR, col, 16);
    if (has_sc) g_tr.set_scale(tr, (an_v3){ sc[0], sc[1], sc[2] }, g_tr.m_set_scale);
    if (has_rot || has_lrot) {
        float q[4]; memcpy(q, mvmt + SLM_WORLD, 16);
        if (has_rot) nx_quat_mul(q, qa, q);
        if (has_lrot) nx_quat_mul(q, ql, q);
        g_tr.set_rot(tr, (an_q){ q[0], q[1], q[2], q[3] }, g_tr.m_set_rot);
    }
    if ((has_pos || has_def || has_col || has_sc || has_rot || has_lrot) && g_sl_anim_logged < 6 && t > 0.3f) {
        g_sl_anim_logged++;
        slog("Noodle animation arc: time %.2f s at %.3f of its path, offset %.2f %.2f %.2f, colour %.2f %.2f %.2f%s", ME_F(sd, BDI_TIME), t, has_pos ? off[0] : 0,
             has_pos ? off[1] : 0, has_pos ? off[2] : 0, has_col ? col[0] : 0, has_col ? col[1] : 0, has_col ? col[2] : 0, has_col ? "" : " (none)");
        slog("Noodle animation arc: alpha %.2f%s, scale %.2f %.2f %.2f%s, rotation %s", has_col ? col[3] : 1, has_dis ? " (dissolve)" : "", has_sc ? sc[0] : 1,
             has_sc ? sc[1] : 1, has_sc ? sc[2] : 1, has_sc ? "" : " (none)", has_rot || has_lrot ? "set" : "none");
    }
}
// The game plays copies of the loaded arcs and chains (SliderData.GetCopy 0x355C40): a copy takes over the entry.
typedef void *(*SlCopy_t)(void *self, void *mi);
static SlCopy_t o_SlCopy;
static void *hk_SlCopy(void *self, void *mi) {
    void *r = o_SlCopy(self, mi);
    nx_copied(self, r);
    return r;
}
