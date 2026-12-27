// The game's own loaders for covers and previews: set up once from its classes, or not at all. Stand-ins for the game's objects.
#include "additive_media_loader.h"
#include <assert.h>
#include <map>
#include <string>
#include <vector>
using namespace BsdAdditive;

struct Class { const char *space, *name; };
static Class sprites_c{"", "SpriteAsyncLoader"}, load_c{"", "MediaAsyncLoader"}, audio_c{"", "AudioClipAsyncLoader"}, media_c{"", "FileSystemPreviewMediaData"}, function_c{"System", "Func`3"},
    action_c{"System", "Action`1"}, string_c{"System", "String"}, twin_c{"", "MediaAsyncLoader"}, other_c{"", "Other"};
struct Method { const void* code; Class* of; std::string name; int count; };
struct Object { Class* klass; std::string text; std::vector<void*> given; const void* method; int32_t number; };
static std::map<std::string, Method> methods;
static std::vector<Object*> objects;
static std::map<uint32_t, void*> roots;
static std::string broken;  // What this game doesn't have.
static int allocations, fail_allocation, root_calls, fail_root, calls, throw_at;
static const char code[1] = {};

static Object* make(Class* c) { return ++allocations == fail_allocation ? nullptr : (objects.push_back(new Object{c, "", {}, nullptr, 0}), objects.back()); }
static void* get_class(void* o) { return ((Object*)o)->klass; }
static const char* class_name(void* c) { return ((Class*)c)->name; }
static const char* class_space(void* c) { return ((Class*)c)->space; }
static void* get_field(void* c, const char* name) { return broken == name ? nullptr : c == &sprites_c && !strcmp(name, "_loadFunc") ? (void*)&function_c : c == &sprites_c && !strcmp(name, "_destroyFunc") ? (void*)&action_c : nullptr; }
static const void* get_method(void* c, const char* name, int count) {
    const std::string key = std::string(class_name(c)) + "." + name + "/" + std::to_string(count);
    static const char* const REAL[] = {"MediaAsyncLoader.LoadSpriteAsync/2", "SpriteAsyncLoader.DestroySprite/1", "Func`3..ctor/2", "Action`1..ctor/2", "SpriteAsyncLoader..ctor/3", "AudioClipAsyncLoader.CreateDefault/0",
                                       "FileSystemPreviewMediaData..ctor/5"};
    if (broken == key) return nullptr;
    for (const char* real : REAL)
        if (key == real) return &methods.insert({key, Method{broken == key + " code" ? nullptr : code, (Class*)c, name, count}}).first->second;
    return nullptr;
}
static bool callable(const void* method) { return ((const Method*)method)->code; }
static void* new_object(void* c) { return make((Class*)c); }
static void* new_string(const char* text) {
    Object* o = make(&string_c);
    if (o) o->text = text;
    return o;
}
static void* run(const void* method, void* self, void** arguments, void** exception) {
    const Method& m = *(const Method*)method;
    if (++calls == throw_at) return *exception = (void*)1, nullptr;
    if (m.name == "CreateDefault") return assert(!self && !arguments), broken == "sound" ? make(&other_c) : make(&audio_c);
    Object* o = (Object*)self;
    assert(o->klass == m.of && m.name == ".ctor");
    if (m.of == &function_c || m.of == &action_c) return assert(!arguments[0]), o->method = *(const void**)arguments[1], nullptr;  // The native integer is given by its address.
    for (int i = 0; i < (m.of == &sprites_c ? 2 : 5); ++i) o->given.push_back(arguments[i]);
    if (m.of == &sprites_c) o->number = *(int32_t*)arguments[2];
    return nullptr;
}
static uint32_t root(void* p, bool pinned) {
    static uint32_t next = 0;
    if (++root_calls == fail_root) return 0;
    assert(p && pinned);
    return roots[++next] = p, next;
}
static void unroot(uint32_t handle) { assert(roots.erase(handle) == 1); }
static Api api() {
    Api a = {};
    a.object_get_class = get_class, a.class_get_name = class_name, a.class_get_namespace = class_space, a.class_get_field_from_name = get_field, a.class_get_method_from_name = get_method;
    a.object_new = new_object, a.runtime_invoke = run, a.gchandle_new = root, a.gchandle_free = unroot, a.string_new = new_string;
    // The rest is not used here, but has to be there.
    a.field_get_offset = [](void*) -> size_t { return 0; }, a.field_get_value = a.field_set_value = [](void*, void*, void*) { assert(false); };
    a.array_new = [](void*, size_t) -> void* { return nullptr; }, a.array_length = [](void*) -> uintptr_t { return 0; }, a.class_get_rank = [](void*) { return 0; };
    a.class_get_element_class = [](void*) -> void* { return nullptr; }, a.gc_wbarrier_set_field = [](void*, void**, void*) { assert(false); };
    a.string_length = [](void*) -> int32_t { return 0; }, a.string_chars = [](void*) -> const uint16_t* { return nullptr; };
    return a;
}
static int first, second;
static MenuApis more() {
    MenuApis e = {};
    e.domain_get = []() -> void* { return &first; };
    e.domain_get_assemblies = [](void*, size_t* n) { static const void* const all[] = {&first, &second}; return *n = 2, (const void**)all; };
    e.assembly_get_image = [](const void* a) { return (void*)a; };
    e.class_from_name = [](void* image, const char* space, const char* name) -> void* {
        if (image == &second) return broken == "two of them" && !strcmp(name, "MediaAsyncLoader") ? &twin_c : nullptr;
        for (Class* c : {&sprites_c, &load_c, &audio_c, &media_c})
            if (!strcmp(c->space, space) && !strcmp(c->name, name) && broken != name) return c;
        return nullptr;
    };
    e.field_get_type = [](void* f) -> const void* { return broken == "type" ? nullptr : f; };
    e.class_from_type = [](const void* t) { return (void*)t; };
    return e;
}
static void reset(const std::string& without = "") {
    for (Object* o : objects) delete o;
    objects.clear(), roots.clear(), methods.clear(), broken = without;
    allocations = fail_allocation = root_calls = fail_root = calls = throw_at = 0;
}
static const char FOLDER[] = "/data/GoldHEN/AFR/CUSA12878/additive/bsd_additive_000000000000000000000001-media";

int main() {
    const Api a = api();
    {
        reset();
        MediaLoaders loaders;
        assert(loaders.prepare(a, more(), callable) && loaders.ready() && roots.size() == 2);
        Object* sprites = (Object*)loaders.sprites;
        assert(sprites->klass == &sprites_c && sprites->number == 20 && ((Object*)loaders.audio)->klass == &audio_c);
        assert(((Object*)sprites->given[0])->method == &methods.at("MediaAsyncLoader.LoadSpriteAsync/2") && ((Object*)sprites->given[1])->method == &methods.at("SpriteAsyncLoader.DestroySprite/1"));
        const int before = calls;
        assert(loaders.prepare(a, more(), callable) && calls == before);  // Once is enough.
        {
            Roots mine(a);
            void* out = nullptr;
            assert(loaders.make(a, mine, FOLDER, &out, nullptr) == Added && mine.count == 4 && ((Object*)out)->klass == &media_c);
            const auto& given = ((Object*)out)->given;
            assert(given[0] == loaders.sprites && given[1] == loaders.audio && ((Object*)given[2])->text == std::string("file://") + FOLDER);
            assert(((Object*)given[3])->text == "song-cover.png" && ((Object*)given[4])->text == "preview.wav");
            const std::string endless(300, '/');
            for (const char* folder : {(const char*)nullptr, "", "relative", endless.c_str()}) assert(loaders.make(a, mine, folder, &out, nullptr) == Incompatible);
            throw_at = calls + 1;
            assert(loaders.make(a, mine, FOLDER, &out, nullptr) == ManagedException);
            for (int i = 1; i <= 4; ++i) throw_at = 0, fail_allocation = allocations + i, assert(loaders.make(a, mine, FOLDER, &out, nullptr) == AllocationFailed);
            for (int i = 1; i <= 4; ++i) fail_allocation = 0, fail_root = root_calls + i, assert(loaders.make(a, mine, FOLDER, &out, nullptr) == AllocationFailed);
        }
        assert(roots.size() == 2);
    }
    for (const char* missing : {"SpriteAsyncLoader", "MediaAsyncLoader", "AudioClipAsyncLoader", "FileSystemPreviewMediaData", "two of them", "_loadFunc", "_destroyFunc", "type", "sound", "MediaAsyncLoader.LoadSpriteAsync/2",
                                "SpriteAsyncLoader.DestroySprite/1", "Func`3..ctor/2", "Action`1..ctor/2", "SpriteAsyncLoader..ctor/3", "AudioClipAsyncLoader.CreateDefault/0", "FileSystemPreviewMediaData..ctor/5",
                                "MediaAsyncLoader.LoadSpriteAsync/2 code", "FileSystemPreviewMediaData..ctor/5 code"}) {
        reset(missing);
        MediaLoaders loaders;
        assert(!loaders.prepare(a, more(), callable) && !loaders.ready() && roots.empty());
        const int before = calls;
        assert(!loaders.prepare(a, more(), callable) && calls == before);  // And not tried again.
        void* out = nullptr;
        Roots mine(a);
        assert(loaders.make(a, mine, FOLDER, &out, nullptr) == Incompatible && !out);
    }
    for (int i = 1; i <= 4; ++i) {
        MediaLoaders loaders;
        reset(), throw_at = i, assert(!loaders.prepare(a, more(), callable) && roots.empty());
        MediaLoaders again;
        reset(), fail_allocation = i, assert(!again.prepare(a, more(), callable) && roots.empty());
    }
    for (int i = 1; i <= 6; ++i) {
        MediaLoaders loaders;
        reset(), fail_root = i, assert(!loaders.prepare(a, more(), callable) && roots.empty());
    }
    MenuApis less = more();
    less.class_from_type = nullptr;
    MediaLoaders loaders;
    reset();
    assert(!loaders.prepare(a, less, callable));
    reset();
    puts("pass");
}
