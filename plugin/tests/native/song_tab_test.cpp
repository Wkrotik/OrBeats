// The tab: the whole main.cpp with a piece of memory in place of the game's code and a few of its objects.
#include <assert.h>
#include <map>
#include <string>
#include <vector>
#include <stdio.h>
#include <sys/mman.h>
#define ORBEATS_TEST_DETOUR_IMPL
#define open original_open
#include "../../src/main.cpp"
#undef open

static std::string logged;
static bool no_memory = false, locked = false;
static uint64_t hooked = 0;
static void* original(void* result, const void*) { return result; }
void* Detour_DetourFunction(Detour* d, uint64_t address, void*) {
    if (no_memory) return nullptr;
    hooked = address;
    return d->StubPtr = (void*)original;
}
extern "C" {
int original_open(const char*, int, ...) { return -1; }
int sceKernelOpen(const char*, int, int) { return 5; }
int64_t sceKernelRead(int, void*, size_t) { return -1; }
int64_t sceKernelWrite(int, const void* data, size_t n) { return logged.append((const char*)data, n), (int64_t)n; }
int sceKernelClose(int) { return 0; }
int sceKernelMmap(void*, size_t n, int, int, int, int64_t, void** out) { return *out = malloc(n), 0; }
int sceKernelMunmap(void* p, size_t) { return free(p), 0; }
int sceKernelFchmod(int, int) { return 0; }
int sceKernelChmod(const char*, int) { return 0; }
int sceKernelStat(const char*, OrbisKernelStat*) { return -1; }
uint64_t sceKernelGetProcessTime() { return 0; }
bool mods_install(uint64_t, uint64_t, void* (*)(const char*), void (*)(const char*)) { return false; }
bool mods_verify() { return false; }
void mods_remove() {}
extern "C" void addons_start(const addons_wanted*, uint64_t, uint64_t, void* (*)(const char*), void (*)(const char*), void (*)(const char*)) {}
extern "C" void addons_remove() {}
int sceKernelMkdir(const char*, int) { return 0; }
int sceKernelRename(const char*, const char*) { return 0; }
int sceKernelUnlink(const char*) { return 0; }
int sceKernelSendNotificationRequest(int, OrbisNotificationRequest*, size_t, int) { return 0; }
int sceKernelGetModuleList(OrbisKernelModule*, size_t, size_t* count) { return *count = 0; }
int sceKernelGetModuleInfo(OrbisKernelModule, OrbisKernelModuleInfo*) { return -1; }
int sceKernelQueryMemoryProtection(void* at, void** start, void** end, int32_t* protection) { return *start = at, *end = (char*)at + 4096, *protection = 5, 0; }
int sceKernelMprotect(const void*, size_t, int) { return locked ? -1 : 0; }
int sceKernelDlsym(OrbisKernelModule, const char*, void**);
}
void start_extras(const OrBeatsSettings&, void (*)(const char*), const BsdAdditive::RuntimeLibrary*) {}
bool stop_extras() { return true; }

// ---- The game's objects: the first 8 bytes say what they are ----
struct Class { const char *space, *name; };
static Class model_c{"", "BeatmapLevelsModel"}, repository_c{"", "BeatmapLevelsRepository"}, task_c{"System.Threading.Tasks", "Task"}, type_c{"System", "Type"},
    types_c{"System", "Type[]"}, method_c{"System.Reflection", "RuntimeMethodInfo"}, corlib_c{"", "mscorlib"}, other_c{"", "Other"};
struct Object { Class* klass; void* rest[8]; };
static std::vector<Object*> objects;
static Object* make(Class* c) { return objects.push_back(new Object{c, {}}), objects.back(); }
static int from_result, make_generic;  // Stand for the two methods.
static const void* inflated[2];        // MethodInfo: the address of the code comes first.
static std::map<uint32_t, void*> roots;
static std::string broken;             // What is missing or fails.
static bool ok(const char* what) { return broken != what; }

static void* get_class(void* o) { return ((Object*)o)->klass; }
static const char* class_name(void* c) { return ((Class*)c)->name; }
static const char* class_space(void* c) { return ((Class*)c)->space; }
static int a_field;
static void* get_field(void* c, const char* name) { return c == &model_c && !strcmp(name, "ostAndExtrasBeatmapLevelsRepository") && ok("field") ? &a_field : nullptr; }
static size_t get_offset(void*) { return 0x10; }
static void get_value(void* o, void*, void* out) { memcpy(out, (char*)o + 0x10, 8); }
static void set_value(void*, void*, void*) { assert(false); }
static const void* get_method(void* c, const char* name, int count) {
    if (c == &task_c && !strcmp(name, "FromResult") && count == 1 && ok("FromResult")) return &from_result;
    if (c == &method_c && !strcmp(name, "MakeGenericMethod") && count == 1 && ok("MakeGenericMethod")) return &make_generic;
    return nullptr;
}
static void* new_object(void*) { assert(false); return nullptr; }
static void* run_method(const void* method, void* self, void** arguments, void** exception) {
    assert(method == &make_generic && ((Object*)self)->klass == &method_c && ((Object*)self)->rest[1] == &from_result);
    Object* types = (Object*)arguments[0];
    assert(types->klass == &types_c && ((Object*)types->rest[3])->klass == &type_c && ((Object*)types->rest[3])->rest[1] == &repository_c);
    if (!ok("throws")) return *exception = self, nullptr;
    if (!ok("null result")) return nullptr;
    Object* made = make(ok("wrong result") ? &method_c : &other_c);
    made->rest[1] = ok("no method") ? (void*)inflated : nullptr;
    return made;
}
static void* new_array(void* c, size_t n) {
    assert(c == &type_c && n == 1);
    Object* o = make(&types_c);
    return o->rest[2] = (void*)n, o;
}
static uintptr_t get_length(void* a) { return (uintptr_t)((Object*)a)->rest[2]; }
static int get_rank(void*) { return 1; }
static void* get_element(void*) { return &type_c; }
static void barrier(void*, void** at, void* value) { *at = value; }
static uint32_t next_root = 0;
static uint32_t new_root(void* o, bool) { return roots[++next_root] = o, next_root; }
static void free_root(uint32_t n) { assert(roots.erase(n) == 1); }
static void* new_string(const char*) { return nullptr; }
static int32_t string_length(void*) { return 0; }
static const uint16_t* string_chars(void*) { return nullptr; }

static void* get_corlib() { return &corlib_c; }
static void* find_class(void* image, const char* space, const char* name) {
    assert(image == &corlib_c);
    if (!ok(name)) return nullptr;
    return !strcmp(name, "Task") && !strcmp(space, "System.Threading.Tasks") ? &task_c : !strcmp(name, "Type") && !strcmp(space, "System") ? &type_c : nullptr;
}
static const void* class_type(void* c) { return c; }
static void* type_object(const void* c) { Object* o = make(&type_c); return o->rest[1] = (void*)c, o; }
static void* method_object(const void* m, void*) { Object* o = make(&method_c); return o->rest[1] = (void*)m, o; }
int sceKernelDlsym(OrbisKernelModule, const char* name, void** out) {
    *out = !strcmp(name, "il2cpp_get_corlib") ? (void*)get_corlib : !strcmp(name, "il2cpp_method_get_object") ? (void*)method_object : nullptr;
    return *out && ok(name) ? 0 : -1;
}

static unsigned char* code;
static const size_t kCodeSize = 0x1c20000;
static bool original_code() { return !memcmp(code + BsdAdditive::kTabSwitchRva, BsdAdditive::kTabSwitch, sizeof BsdAdditive::kTabSwitch); }
static void fresh() {
    module_stop(0, nullptr);
    assert(original_code() && roots.empty());
    g_tab_switch = nullptr, g_tab_method = nullptr, g_tab_asked = false, g_tab = {};
    g_settings = {}, logged.clear(), broken.clear(), hooked = 0, no_memory = locked = false;
    memcpy(code + BsdAdditive::kFromResultRva, BsdAdditive::kFromResult, sizeof BsdAdditive::kFromResult);
}

int main() {
    code = (unsigned char*)mmap(nullptr, kCodeSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    assert(code != MAP_FAILED);
    memcpy(code + BsdAdditive::kTabSwitchRva, BsdAdditive::kTabSwitch, sizeof BsdAdditive::kTabSwitch);
    const uint64_t base = (uint64_t)code;
    g_additive_module = 1;
    g_additive_api = {get_class, class_name, class_space, get_field, get_offset, get_value, set_value, get_method, new_object, run_method, new_array, get_length,
                      get_rank, get_element, barrier, new_root, free_root, new_string, string_length, string_chars};
    g_menu_apis.class_from_name = find_class;
    g_palette_apis.class_get_type = class_type, g_palette_apis.type_get_object = type_object;
    static const char marker = 0;
    g_additive_module_info.segmentCount = 1;
    Object* model = make(&model_c);
    Object* repository = make(&repository_c);
    model->rest[1] = repository;
    inflated[0] = code + BsdAdditive::kFromResultRva;
    Object *theirs = make(&other_c), *ours = make(&repository_c);
    auto call = [&](void* result, const void* method) { return tab_from_result(result, method); };
    // il2cpp's functions are looked up in the game's module, which these stand-ins are not part of.
    auto prepare = [&] {
        g_additive_module_info.segmentInfo[0] = {(void*)((uint64_t)get_corlib & ~0xffffffull), 0x2000000, 5};
        prepare_tab(base);
        g_additive_module_info.segmentInfo[0] = {code, kCodeSize, 5};
    };

    fresh();
    prepare();
    assert(g_tab_hooked && hooked == base + BsdAdditive::kFromResultRva && original_code());
    assert(call(nullptr, inflated) == nullptr && call(theirs, inflated) == theirs);
    assert(tab_ready(model) && tab_ready(model) && g_tab_method == inflated && roots.empty() && original_code());
    assert(call(nullptr, inflated) == nullptr);  // The songs are not ready yet.
    g_tab.repository = ours;
    turn_tab(true), turn_tab(true);
    assert(!memcmp(code + BsdAdditive::kTabSwitchRva, "\xb0\x01\xc3", 3));
    assert(call(nullptr, inflated) == ours && call(nullptr, inflated) == ours);
    assert(call(nullptr, &from_result) == nullptr && call(nullptr, nullptr) == nullptr && call(theirs, inflated) == theirs && call(theirs, &from_result) == theirs);
    assert(logged.find("asked for the songs") == logged.rfind("asked for the songs") && logged.find("refused") == logged.npos);
    fresh();  // Checks that the game's code is back.

    // Turned off, or anything unexpected: the switch is never touched, and the songs stay a pack.
    g_settings.own_tab = false;
    prepare();
    assert(!g_tab_hooked && !tab_ready(model) && logged.empty());
    for (uint64_t rva : {BsdAdditive::kTabSwitchRva, BsdAdditive::kFromResultRva}) {
        fresh();
        code[rva + 5] ^= 1;
        prepare();
        code[rva + 5] ^= 1;
        assert(!g_tab_hooked && !tab_ready(model) && logged.find("unknown/already-patched") != logged.npos);
    }
    for (const char* missing : {"il2cpp_get_corlib", "il2cpp_method_get_object"}) {
        fresh();
        broken = missing;
        prepare();
        assert(!g_tab_hooked && !tab_ready(model) && logged.find("missing") != logged.npos);
    }
    fresh();
    locked = true;
    prepare();
    assert(!g_tab_hooked && !tab_ready(model));
    fresh();
    no_memory = true;
    prepare();
    assert(!g_tab_hooked && !tab_ready(model));
    for (const char* what : {"field", "Task", "Type", "FromResult", "MakeGenericMethod", "throws", "null result", "wrong result", "no method"}) {
        fresh();
        prepare();
        broken = what;
        assert(!tab_ready(model) && logged.find("list method") != logged.npos && roots.empty());
        broken.clear();
        assert(!tab_ready(model));  // Not tried again.
        turn_tab(true);
        assert(original_code() && call(nullptr, inflated) == nullptr);
    }
    fresh();
    prepare();
    inflated[0] = &marker;  // Code outside the game.
    assert(!tab_ready(model));
    fresh();
    for (Object* o : objects) delete o;
    munmap(code, kCodeSize);
    puts("pass");
}
