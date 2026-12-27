// addons_game <root folder> [presses [seed [damaged]] | other-game | taken | choices | defaults]
// $ORBEATS_PLAYER is the number of the PS4 profile. Without it the user service gives an error.
// choices: prints what is chosen, then chooses the next one of each.
// The add-ons in a small stand-in for Unity and the game: the menu, the Mods page, a song and its replay. Like the real ones, the stand-ins refuse
// objects that are destroyed, lists of the wrong length and names that don't exist, which would be a crash on the console.
#include <dirent.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <orbis/libkernel.h>

#include "../../addons/addons.h"
#include "../../include/orbeats_mod.h"

// The mods from the mod repository, under other names than in their own modules.
extern "C" {
extern const orb_mod mod_replays_orbeats_mod_v1, mod_tv_camera_orbeats_mod_v1, mod_leaderboards_orbeats_mod_v1;
extern char bsmod_settings_v3[];
int mod_replays_module_start(size_t, const void*), mod_tv_camera_module_start(size_t, const void*), mod_leaderboards_module_start(size_t, const void*);
}

using std::string;
#define need(x) ((x) ? (void)0 : (dumpLog(), fprintf(stderr, "line %d: %s\n", __LINE__, #x), abort()))
static string logText, told;
static void dumpLog() { fputs(logText.c_str(), stderr); }

// ---- The game's objects ----
struct Object;
struct Method { void* code; string name; int argc; };
struct Class { string path; int element = 8; std::map<string, int> fields{}; std::vector<std::unique_ptr<Method>> methods{}; std::vector<Class*> nested{}; };
struct V2 { float x, y; };
struct V3 { float x, y, z; };
struct Q { float x, y, z, w; };
struct Color { float r, g, b, a; };
struct M44 { float m[16]; };
struct Native {  // Unity's half of an object.
    string name;
    string text{};
    Object *go = nullptr, *parent = nullptr, *material = nullptr;
    std::vector<Object*> parts{}, children{};  // Components of a GameObject (the first is its Transform), children of a Transform.
    bool active = true, enabled = true;
    int layer = 0, scene = 1, mask = 0x7fffffff, vertices = -1;
    V3 pos{0, 0, 0}, scale{1, 1, 1};
    Q rot{0, 0, 0, 1};
};
struct Object { Class* cls; void* monitor; Native* native; };
static const size_t SIZE = 0x1000;
struct Text { Class* cls; void* monitor; int length; char16_t chars[1]; };
struct Array { Class* cls; void *monitor, *bounds; uint64_t length; char items[1]; };
template <class T> static T& at(void* o, int offset) { return *reinterpret_cast<T*>(static_cast<char*>(o) + offset); }
template <class T = Object*> static T* items(Array* a) { return reinterpret_cast<T*>(reinterpret_cast<char*>(a) + 0x20); }

static std::map<string, std::unique_ptr<Class>> classes;
static Class* cls(const string& path) {
    auto& c = classes[path];
    if (!c) {
        c.reset(new Class{path});
        for (auto [name, size] : {std::pair{"UnityEngine.Vector3", 12}, {"UnityEngine.Vector2", 8}, {"UnityEngine.Color32", 4}, {"System.Int32", 4}, {"System.Byte", 1},
                                  {"UnityEngine.BoneWeight", 32}, {"UnityEngine.Matrix4x4", 64}})
            if (path == name) c->element = size;
    }
    return c.get();
}
static int field(Class* c, const string& name) {  // No two classes use the same place, because objects also have the fields of their base classes.
    static int next = 0x40;
    auto [f, fresh] = c->fields.emplace(name, 0);
    if (fresh) f->second = name == "_energyType" ? 0x10 : name == "_smallCubes" ? 0x2b : name == "beatmapCharacteristic" ? 0x10 : name == "levelId" ? 0x20 : (next += 0x20) - 0x20;
    need(f->second + 0x20 <= int(SIZE));
    return f->second;
}
static int field(const char* c, const char* name) { return field(cls(c), name); }
static std::vector<Object*> objects;  // All that have a native half.
static size_t memory = 0;
static Object* new_object(Class* c) { return memory += SIZE, new (calloc(1, SIZE)) Object{c, nullptr, nullptr}; }
static Array* new_array(Class* c, size_t n) {
    need(n < 1 << 24);
    auto* a = static_cast<Array*>(calloc(1, 0x20 + n * size_t(c->element) + 1));
    return a->cls = c, a->length = n, memory += n, a;
}
static Text* new_text(const string& s) {
    auto* t = static_cast<Text*>(calloc(1, 0x14 + 2 * s.size() + 2));
    t->length = int(s.size());
    for (size_t i = 0; i < s.size(); ++i) t->chars[i] = char16_t((unsigned char)s[i]);
    return t;
}
static string str(Text* t) {
    string s;
    for (int i = 0; t && i < t->length; ++i) s += char(t->chars[i]);
    return s;
}
static Native& n(void* o) { return need(o && static_cast<Object*>(o)->native), *static_cast<Object*>(o)->native; }
static Object* born(Object* o, const string& name) { return need(!o->native), o->native = new Native{name}, objects.push_back(o), o; }
static Object* tr(void* component) { return n(n(component).go).parts[0]; }
static void attach(Object* t, Object* parent) {
    if (Object* old = n(t).parent) { auto& c = n(old).children; c.erase(std::find(c.begin(), c.end(), t)); }
    n(t).parent = parent;
    if (parent) n(parent).children.push_back(t);
}
static Object* add(Object* go, const string& type) {
    Object* c = born(new_object(cls(type)), "");
    return n(c).go = go, n(go).parts.push_back(c), c;
}
static Object* init_go(Object* go, const string& name) { return born(go, name), add(go, "UnityEngine.Transform"), n(go).go = go, go; }
static Object* make(const string& name, Object* parent = nullptr) {
    Object* go = init_go(new_object(cls("UnityEngine.GameObject")), name);
    return attach(tr(go), parent ? tr(parent) : nullptr), go;
}
static void destroy(Object* o) {
    if (!o->native) return;
    if (n(o).go == o) {
        while (!n(tr(o)).children.empty()) destroy(n(n(tr(o)).children.back()).go);
        attach(tr(o), nullptr);
        for (auto parts = n(o).parts; Object* c : parts) delete c->native, c->native = nullptr;
    } else if (n(o).go) {
        auto& parts = n(n(o).go).parts;
        parts.erase(std::find(parts.begin(), parts.end(), o));
    }
    delete o->native, o->native = nullptr;
}
static std::vector<Object*> dying;  // Destroy() waits for the end of the frame.
static void walk(Object* t, const std::function<void(Object*)>& f) {
    f(n(t).go);
    for (auto children = n(t).children; Object* c : children) walk(c, f);
}
static bool shown(Object* go) {
    for (Object* t = tr(go); t; t = n(t).parent)
        if (!n(n(t).go).active) return false;
    return true;
}
static Object* child(Object* go, const string& name) {
    for (Object* c : n(tr(go)).children)
        if (n(n(c).go).name == name) return n(c).go;
    return nullptr;
}
static Object* part(Object* go, const string& type) {
    for (Object* c : n(go).parts)
        if (c->cls->path == type) return c;
    return nullptr;
}
static Object* clone(Object* from, Object* parent) {  // With everything below it, whose references then lead to the copies.
    std::map<Object*, Object*> copies;
    std::function<Object*(Object*, Object*)> copy = [&](Object* go, Object* under) {
        Object* out = make(n(go).name + (go == n(from).go ? "(Clone)" : ""), under);
        n(out).active = n(go).active, n(out).layer = n(go).layer;
        copies[go] = out, copies[tr(go)] = tr(out);
        for (size_t i = 1; i < n(go).parts.size(); ++i) {
            Object *old = n(go).parts[i], *c = add(out, old->cls->path);
            memcpy(reinterpret_cast<char*>(c) + 0x18, reinterpret_cast<char*>(old) + 0x18, SIZE - 0x18);
            n(c).text = n(old).text, n(c).enabled = n(old).enabled, copies[old] = c;
        }
        for (Object* t : n(tr(go)).children) copy(n(t).go, out);
        return out;
    };
    copy(n(from).go, parent ? n(parent).go : nullptr);
    for (auto [old, c] : std::map(copies))
        for (int i = 0x18; i + 8 <= int(SIZE); i += 8) {
            auto*& slot = at<Object*>(c, i);
            if (copies.count(slot)) slot = copies[slot];
            else if (c->cls->path == "SimpleDialogPromptViewController" && i == field(c->cls, "_buttons")) {
                Array *had = at<Array*>(c, i), *list = new_array(had->cls, had->length);
                for (size_t k = 0; k < had->length; ++k) items(list)[k] = copies.at(items(had)[k]);
                at<Array*>(c, i) = list;
            }
        }
    return copies.at(from);
}
static Array* find(Object* below, Class* type) {  // Below an object, or everywhere.
    std::vector<Object*> all;
    if (below) walk(tr(below), [&](Object* go) { for (Object* c : n(go).parts) if (c->cls == type) all.push_back(c); });
    else std::copy_if(objects.begin(), objects.end(), std::back_inserter(all), [&](Object* o) { return o->native && o->cls == type; });
    Array* out = new_array(type, all.size());
    return std::copy(all.begin(), all.end(), items(out)), out;
}

// ---- Places ----
static Q mul(Q a, Q b) { return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y + a.y * b.w + a.z * b.x - a.x * b.z, a.w * b.z + a.z * b.w + a.x * b.y - a.y * b.x, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z}; }
static V3 turn(Q q, V3 v) { Q r = mul(mul(q, {v.x, v.y, v.z, 0}), {-q.x, -q.y, -q.z, q.w}); return {r.x, r.y, r.z}; }
static Q world_rot(Object* t) { return n(t).parent ? mul(world_rot(n(t).parent), n(t).rot) : n(t).rot; }
static V3 world(Object* t, V3 p) {
    for (; t; t = n(t).parent) p = turn(n(t).rot, {p.x * n(t).scale.x, p.y * n(t).scale.y, p.z * n(t).scale.z}), p = {p.x + n(t).pos.x, p.y + n(t).pos.y, p.z + n(t).pos.z};
    return p;
}
static V3 local(Object* t, V3 p) {
    if (n(t).parent) p = local(n(t).parent, p);
    const Q q = n(t).rot;
    p = turn({-q.x, -q.y, -q.z, q.w}, {p.x - n(t).pos.x, p.y - n(t).pos.y, p.z - n(t).pos.z});
    return {p.x / n(t).scale.x, p.y / n(t).scale.y, p.z / n(t).scale.z};
}
static M44 matrix(const std::function<V3(V3)>& f) {
    V3 o = f({0, 0, 0}), x = f({1, 0, 0}), y = f({0, 1, 0}), z = f({0, 0, 1});
    return {{x.x - o.x, x.y - o.y, x.z - o.z, 0, y.x - o.x, y.y - o.y, y.z - o.z, 0, z.x - o.x, z.y - o.y, z.z - o.z, 0, o.x, o.y, o.z, 1}};
}
static void place(Object* t, V3 p, Q q) {
    need(std::isfinite(p.x + p.y + p.z + q.x + q.y + q.z + q.w) && fabsf(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w - 1) < 0.01f);
    n(t).pos = n(t).parent ? local(n(t).parent, p) : p;
    Q up = n(t).parent ? world_rot(n(t).parent) : Q{0, 0, 0, 1};
    n(t).rot = mul({-up.x, -up.y, -up.z, up.w}, q);
}

// ---- The game's methods: a few bytes of real code each, so that they can be hooked, then one of the functions below ----
static unsigned char* text;  // The module.
static const size_t TEXT = 1 << 16;
static int methods = 0;
static void def(const char* c, const char* name, int argc, void* function) {
    static const unsigned char START[] = {0x55, 0x48, 0x89, 0xe5, 0x5d, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x48, 0xb8};
    unsigned char* code = text + 0x100 + 64 * methods++;
    need(code + 128 < text + TEXT);
    memcpy(code, START, sizeof START), memcpy(code + sizeof START, &function, 8), memcpy(code + sizeof START + 8, "\xff\xe0", 2);
    cls(c)->methods.emplace_back(new Method{code, name, argc});
}
template <class F> static void def(const char* c, const char* name, int argc, F function) { def(c, name, argc, reinterpret_cast<void*>(+function)); }
static Method* method(const char* c, const string& name) {
    for (auto& m : cls(c)->methods)
        if (m->name == name) return m.get();
    return need(!"a method of the game"), nullptr;
}
template <class... A> static void call(const char* c, const char* name, A... a) {  // As the game does it, through the hooks.
    Method* m = method(c, name);
    reinterpret_cast<void (*)(A..., Method*)>(m->code)(a..., m);
}
static void alive(Object* o) { n(o); }
static Object* mainCamera;
static int frame = 1, pressed = 0, originals = 0;  // originals: calls that reached the game
static float delta = 1 / 60.f;
static void original() { ++originals; }

static void make_unity() {
    const char *O = "UnityEngine.Object", *G = "UnityEngine.GameObject", *C = "UnityEngine.Component", *T = "UnityEngine.Transform", *M = "UnityEngine.Material", *H = "UnityEngine.Mesh",
               *R = "UnityEngine.RectTransform", *W = "TMPro.TMP_Text", *A = "UnityEngine.Camera", *S = "UnityEngine.SkinnedMeshRenderer";
    def(O, "Internal_CloneSingleWithParent", 3, [](Object* o, Object* parent, bool) { return clone(o, parent); });
    def(O, "DestroyImmediate", 1, [](Object* o) { alive(o), destroy(o); });
    def(O, "Destroy", 1, [](Object* o) { alive(o), dying.push_back(o); });
    def(O, "set_hideFlags", 1, [](Object* o, int) { alive(o); });
    def(O, "get_name", 0, [](Object* o) { return new_text(n(n(o).go ? n(o).go : o).name); });
    def("UnityEngine.Resources", "FindObjectsOfTypeAll", 1, [](Class* type) { return find(nullptr, type); });
    def("UnityEngine.Shader", "PropertyToID", 1, [](Text* t) { return int(std::hash<string>()(str(t)) & 0xffff); });
    def(M, "CreateWithShader", 2, [](Object* o, Object* shader) { alive(shader), born(o, "material"); });
    def(M, "set_shaderKeywords", 1, [](Object* o, Array* a) { alive(o); for (size_t i = 0; i < a->length; ++i) need(items(a)[i]); });
    def(M, "set_renderQueue", 1, [](Object* o, int) { alive(o); });
    def(M, "set_color", 1, [](Object* o, Color c) { alive(o), need(std::isfinite(c.r + c.g + c.b + c.a)); });
    def(M, "SetFloatImpl", 2, [](Object* o, int, float v) { alive(o), need(std::isfinite(v)); });
    def(M, "SetTextureImpl", 2, [](Object* o, int, Object* t) { alive(o), alive(t); });
    def("UnityEngine.Texture2D", ".ctor", 2, [](Object* o, int, int) { born(o, "texture"); });
    def("UnityEngine.Texture2D", "get_whiteTexture", 0, []() { static Object* white = born(new_object(cls("UnityEngine.Texture2D")), "white"); return white; });
    def("UnityEngine.Texture", "set_anisoLevel", 1, [](Object* o, int level) { alive(o), need(level >= 1 && level <= 16); });
    def("UnityEngine.ImageConversion", "LoadImage", 2, [](Object* o, Array* png) { return alive(o), png->length > 0; });
    def(H, ".ctor", 0, [](Object* o) { born(o, "mesh"); });
    def(H, "set_vertices", 1, [](Object* o, Array* a) { need(n(o).vertices < 0 || n(o).vertices == int(a->length)), n(o).vertices = int(a->length); });
    for (const char* list : {"set_uv", "set_colors32", "set_boneWeights"}) def(H, list, 1, [](Object* o, Array* a) { need(n(o).vertices == int(a->length)); });
    def(H, "set_triangles", 1, [](Object* o, Array* a) { need(a->length % 3 == 0); for (size_t i = 0; i < a->length; ++i) need(items<unsigned>(a)[i] < unsigned(n(o).vertices)); });
    def(H, "set_bindposes", 1, [](Object* o, Array* a) { alive(o), need(a->length == 19); });
    def(H, "set_bounds_Injected", 1, [](Object* o, float* v) { alive(o), need(v[3] > 0); });
    for (const char* name : {"RecalculateBounds", "MarkDynamic"}) def(H, name, 0, alive);
    def("UnityEngine.MeshFilter", "get_sharedMesh", 0, [](Object* o) { return n(o).material; });
    def("UnityEngine.MeshFilter", "set_sharedMesh", 1, [](Object* o, Object* mesh) { if (mesh) alive(mesh); n(o).material = mesh; });
    def("UnityEngine.Renderer", "set_enabled", 1, [](Object* o, bool on) { n(o).enabled = on; });
    def("UnityEngine.Renderer", "set_sharedMaterial", 1, [](Object* o, Object* m) { alive(m), n(o).material = m; });
    def("UnityEngine.Renderer", "get_sharedMaterial", 0, [](Object* o) { return n(o).material; });
    def(S, "set_sharedMesh", 1, [](Object* o, Object* mesh) { alive(o), alive(mesh); });
    def(S, "set_bones", 1, [](Object* o, Array* a) { alive(o), need(a->length == 19); for (int i = 0; i < 19; ++i) alive(items(a)[i]); });
    def(S, "set_updateWhenOffscreen", 1, [](Object* o, bool) { alive(o); });
    def(G, ".ctor", 1, [](Object* o, Text* name) { init_go(o, str(name)); });
    def(G, "AddComponent", 1, [](Object* o, Class* type) { return add(o, type->path); });
    def(G, "SetActive", 1, [](Object* o, bool on) { n(o).active = on; });
    def(G, "get_activeSelf", 0, [](Object* o) { return n(o).active; });
    def(G, "get_activeInHierarchy", 0, [](Object* o) { return shown(o); });
    def(G, "set_layer", 1, [](Object* o, int layer) { n(o).layer = layer; });
    def(G, "get_layer", 0, [](Object* o) { return n(o).layer; });
    def(G, "get_transform", 0, tr);
    def(G, "get_scene_Injected", 1, [](Object* o, int* out) { *out = n(o).scene; });
    def(G, "CreatePrimitive", 1, [](int) { Object* go = make("Cube"); return add(go, "UnityEngine.MeshRenderer"), add(go, "UnityEngine.Collider"), go; });
    def(G, "Find", 1, [](Text* name) -> Object* { for (Object* o : objects) if (o->native && n(o).go == o && n(o).name == str(name) && shown(o)) return o; return nullptr; });
    def("UnityEngine.Behaviour", "set_enabled", 1, [](Object* o, bool on) { n(o).enabled = on; });
    def(C, "get_transform", 0, tr);
    def(C, "get_gameObject", 0, [](Object* o) { return n(o).go; });
    def(C, "GetComponentsInChildren", 2, [](Object* o, Class* type, bool) { return find(n(o).go, type); });
    def(T, "SetParent", 2, [](Object* t, Object* parent, bool) { alive(t), attach(t, parent); });
    def(T, "get_parent", 0, [](Object* t) { return n(t).parent; });
    def(T, "Find", 1, [](Object* t, Text* name) { Object* c = child(n(t).go, str(name)); return c ? tr(c) : nullptr; });
    def(T, "get_childCount", 0, [](Object* t) { return int(n(t).children.size()); });
    def(T, "GetChild", 1, [](Object* t, int i) { return n(t).children.at(size_t(i)); });
    def(T, "get_localToWorldMatrix_Injected", 1, [](Object* t, M44* m) { *m = matrix([&](V3 p) { return world(t, p); }); });
    def(T, "get_worldToLocalMatrix_Injected", 1, [](Object* t, M44* m) { *m = matrix([&](V3 p) { return local(t, p); }); });
    def(T, "get_position_Injected", 1, [](Object* t, V3* p) { *p = world(t, {0, 0, 0}); });
    def(T, "get_rotation_Injected", 1, [](Object* t, Q* q) { *q = world_rot(t); });
    def(T, "get_localPosition_Injected", 1, [](Object* t, V3* p) { *p = n(t).pos; });
    def(T, "SetPositionAndRotation_Injected", 2, [](Object* t, V3* p, Q* q) { place(t, *p, *q); });
    def(T, "SetPositionAndRotation", 2, [](Object* t, V3 p, Q q) { place(t, p, q); });
    def(T, "SetLocalPositionAndRotation_Injected", 2, [](Object* t, V3* p, Q* q) { n(t).pos = *p, n(t).rot = *q; });
    def(T, "set_localScale_Injected", 1, [](Object* t, V3* s) { need(std::fabs(s->x) <= 1e5f && std::fabs(s->y) <= 1e5f && std::fabs(s->z) <= 1e5f), n(t).scale = *s; });
    for (const char* name : {"set_anchorMin", "set_anchorMax", "set_pivot", "set_anchoredPosition", "set_sizeDelta"}) def(R, name, 1, [](Object* t, V2 v) { alive(t), need(fabsf(v.x) < 500 && fabsf(v.y) < 500); });
    def(A, "get_main", 0, []() { return mainCamera && mainCamera->native ? mainCamera : nullptr; });
    def(A, "get_cullingMask", 0, [](Object* o) { return n(o).mask; });
    def(A, "set_cullingMask", 1, [](Object* o, int mask) { n(o).mask = mask; });
    def(A, "set_fieldOfView", 1, [](Object* o, float v) { alive(o), need(v >= 1 && v < 180); });
    def(A, "set_allowMSAA", 1, [](Object* o, bool) { alive(o); });
    def(A, "set_targetTexture", 1, [](Object* o, Object* t) { alive(o), alive(t); });
    def("UnityEngine.Time", "get_frameCount", 0, []() { return frame; });
    def("UnityEngine.Time", "get_deltaTime", 0, []() { return delta; });
    def("UnityEngine.RenderTexture", "GetTemporary", 4, [](int, int, int, int) { return born(new_object(cls("UnityEngine.RenderTexture")), "picture"); });
    def("UnityEngine.RenderTexture", "IsCreated", 0, [](Object* o) { return alive(o), true; });
    def("UnityEngine.UI.RawImage", "set_texture", 1, [](Object* o, Object* t) { alive(o), alive(t); });
    def("UnityEngine.UI.Graphic", "set_material", 1, [](Object* o, Object* m) { alive(o), alive(m); });
    def("UnityEngine.UI.Graphic", "set_raycastTarget", 1, [](Object* o, bool) { alive(o); });
    def("UnityEngine.UI.LayoutElement", "set_minWidth", 1, [](Object* o, float) { alive(o); });
    def("UnityEngine.UI.Button", "Press", 0, [](Object* o) { alive(o), ++pressed; });
    def("UnityEngine.UI.Toggle", "SetIsOnWithoutNotify", 1, [](Object* o, bool on) { n(o).enabled = on; });
    def(W, "set_text", 1, [](Object* o, Text* t) { need(t), n(o).text = str(t); });
    for (const char* name : {"set_enableAutoSizing", "set_enableWordWrapping", "set_overflowMode"}) def(W, name, 1, [](Object* o, int) { alive(o); });
    for (const char* name : {"set_fontSizeMin", "set_fontSizeMax"}) def(W, name, 1, [](Object* o, float) { alive(o); });
}
static Object *leftScreen, *hookedSetup;
static void make_game() {
    const char* LIGHTS = "LightWithIdManager";
    def("HMUI.ViewController", "get_graphicRaycaster", 0, [](Object* o) { return part(n(o).go, "VRUIControls.VRGraphicRaycaster"); });
    def("HMUI.FlowCoordinator", "SetLeftScreenViewController", 2, [](Object* o, Object* page, int) { alive(o), alive(page), leftScreen = page; });
    def("SimpleDialogPromptViewController", "Init", 6, [](Object* o, Text* title, Text* message, void*, void*, void*, void*) { need(title && message), n(o).text = str(title); });
    def("VRController", "get_node", 0, [](Object* o) { return at<int>(o, field("VRController", "node")); });
    def("Saber", "get_saberType", 0, [](Object* o) { return at<int>(o, field("Saber", "type")); });
    def("ColorManager", "ColorForSaberType", 1, [](void*, int hand) { return hand ? Color{0, 0, 1, 1} : Color{1, 0, 0, 1}; });
    def("MainCamera", "get_position", 0, [](Object* o) { return world(tr(o), {0, 0, 0}); });
    def("MainCamera", "get_rotation", 0, [](Object* o) { return world_rot(tr(o)); });
    def("SmoothCamera", "Init", 6, [](Object* o, float fov, float, float, bool, V3, V3) { alive(o), need(fov > 0); });
    // These get hooks. The game's own code is only counted, where it doesn't matter for the add-ons.
    def("SimpleDialogPromptViewController/<>c__DisplayClass5_0", "<DidActivate>b__0", 0, [](Object*) { original(); });
    def("HMUI.AnimatedSwitchView", "HandleOnValueChanged", 1, [](Object* o, bool) { alive(o); });
    def("MainFlowCoordinator", "TopViewControllerWillChange", 3, [](Object*, Object*, Object*, int) { leftScreen = nullptr; });
    def("MainFlowCoordinator", "DidActivate", 3, [](Object*, bool, bool, bool) { original(); });
    def("NoteCutCoreEffectsSpawner", "SpawnNoteCutEffect", 4, [](Object*, void*, void*, int, int) { original(); });
    def("ColorNoteVisuals", "HandleNoteControllerDidInit", 1, [](Object* o, Object*) {  // Shows the arrow or the dot of the note anew.
        for (const char* list : {"_arrowMeshRenderers", "_circleMeshRenderers"}) n(items(at<Array*>(o, field("ColorNoteVisuals", list)))[0]).enabled = true;
    });
    def("BombNoteController", "Init", 2, [](Object* o, Object* data, void*) { at<Object*>(o, field("NoteController", "_noteData")) = data; });
    def("SaberModelController", "Init", 3, [](Object* o, Object* parent, Object*, Color) { attach(tr(o), parent), original(); });
    def(LIGHTS, "SetColorForId", 2, [](Object*, int, Color) { original(); });
    def(LIGHTS, "LateUpdate", 0, [](Object*) { original(); });
    def("AudioTimeSyncController", "StartSong", 1, [](Object* o, float) { at<float>(o, field("AudioTimeSyncController", "_songTime")) = 0; });
    def("AudioTimeSyncController", "Start", 0, [](Object* o) { alive(o); });
    def("SmoothCamera", "LateUpdate", 0, [](Object*) { original(); });
    def("SmoothCameraController", "Start", 0, [](Object*) { original(); });
    def("MenuTransitionsHelper", "HandleMainGameSceneDidFinish", 2, [](Object*, Object*, Object*) { original(); });
    def("SaberManager", "Update", 0, [](Object* o) { alive(o); });
    def("StandardLevelScenesTransitionSetupDataSO", "InitAndSetupScenes", 3, [](Object*, Object* settings, void*, bool) { hookedSetup = settings; });
    def("UnityEngine.UI.Button", "OnPointerClick", 1, [](Object* o, void*) { alive(o); });
    def("StandardLevelDetailView", "RefreshContent", 0, [](Object* o) { alive(o); });
    cls("SimpleDialogPromptViewController")->nested = {cls("SimpleDialogPromptViewController/<>c__DisplayClass5_0")};
}

// ---- IL2CPP ----
static std::set<uint32_t> handles;
static int socialScreen = 0;       // The engine's: is there a second screen, is it open, what does it show.
static bool screenOpen = false, mirrored = true;
static int screenMode = 0;
static void* symbol(const char* name) {
    static std::map<string, void*> known;
    if (known.empty()) {
        auto set = [&](const char* key, auto function) { known[string("il2cpp_") + key] = reinterpret_cast<void*>(+function); };
        set("domain_get_assemblies", [](void*, size_t* count) { static void* all[2] = {all, nullptr}; return *count = 2, all; });
        set("assembly_get_image", [](void* a) { return a; });
        set("class_from_name", [](void*, const char* ns, const char* name) -> Class* {
            string path = (*ns ? string(ns) + "." : "") + name;
            return path == "Missing" ? nullptr : cls(path);
        });
        set("class_get_nested_types", [](Class* c, void** it) { auto& i = *reinterpret_cast<size_t*>(it); return i < c->nested.size() ? c->nested[i++] : nullptr; });
        set("class_get_name", [](Class* c) { return c->path.c_str() + c->path.find_last_of("./", c->path.find('<')) + 1; });
        set("class_get_methods", [](Class* c, void** it) { auto& i = *reinterpret_cast<size_t*>(it); return i < c->methods.size() ? c->methods[i++].get() : nullptr; });
        set("method_get_name", [](Method* m) { return m->name.c_str(); });
        set("method_get_param_count", [](Method* m) { return unsigned(m->argc); });
        set("method_is_generic", [](Method*) { return false; });
        set("class_get_field_from_name", [](Class* c, const char* name) { return reinterpret_cast<void*>(size_t(field(c, name))); });
        set("class_get_method_from_name", [](Class* c, const char* name, int argc) -> Method* { for (auto& m : c->methods) if (m->name == name && m->argc == argc) return m.get(); return nullptr; });
        set("field_get_offset", [](void* f) { return reinterpret_cast<size_t>(f); });
        set("class_instance_size", [](Class*) { return int(SIZE); });
        set("string_new", [](const char* s) { return new_text(s); });
        set("object_new", [](Class* c) { return new_object(c); });
        set("array_new", [](Class* c, uintptr_t count) { return new_array(c, count); });
        set("class_get_type", [](Class* c) { return c; });
        set("type_get_object", [](void* c) { return c; });
        set("gchandle_new", [](void* o, bool) { static uint32_t next = 0; return need(o), handles.insert(++next), next; });
        set("gchandle_free", [](uint32_t h) { need(handles.erase(h)); });
        set("gc_wbarrier_set_field", [](void* o, void** slot, void* value) { need(o), *slot = value; });
        set("resolve_icall", [](const char* s) -> void* {
            auto is = [&](const char* part) { return strstr(s, part) != nullptr; };
            if (is("set_showDeviceView")) return reinterpret_cast<void*>(+[](bool on) { mirrored = on; });
            if (is("Internal_SetSocialScreenMode")) return reinterpret_cast<void*>(+[](int mode) { screenMode = mode; });
            if (is("Internal_GetSocialScreenMode")) return reinterpret_cast<void*>(+[]() { return screenMode; });
            if (is("Internal_GetSocialScreenEnabled")) return reinterpret_cast<void*>(+[]() { return screenOpen; });
            if (is("Internal_SetSocialScreenEnabled")) return reinterpret_cast<void*>(+[](bool on) { return screenOpen = on && socialScreen, 0; });
            return is("set_socialScreenOutputMode") ? reinterpret_cast<void*>(+[](int mode) { need(mode == 0 || mode == 2); }) : nullptr;
        });
        // mov rax, [rip+...]; ret
        int32_t distance = int32_t(TEXT - 0x17);  // The domain is behind the module's code.
        memcpy(text + 0x10, "\x48\x8b\x05", 3), memcpy(text + 0x13, &distance, 4), text[0x17] = 0xc3;
        known["il2cpp_domain_get"] = text + 0x10;
    }
    auto f = known.find(name);
    return f == known.end() ? nullptr : f->second;
}

// ---- The system ----
static string root;
static string where(const char* path) { return root + path; }
static std::map<int, string> folders;
static int sce(long r) { return r < 0 ? int(0x80020000u | unsigned(errno)) : int(r); }
static uint64_t now = 40000000;
static unsigned char* engine;
static int profile() { return getenv("ORBEATS_PLAYER") ? atoi(getenv("ORBEATS_PLAYER")) : 0; }
static const size_t ENGINE = 0x700000;
// A mod with nonzero defaults, including a switch. The page order differs from the load order.
static bool testDefaults;
static const orb_api* sampleApi;
ORB_SWITCH(enabled, "Enabled", true)
ORB_CHOICE(scale, "Scale", 1, "Small", "Medium", "Large")
static orb_mod sample = {ORB_MOD_MARK, "sample", "Sample", "1", [] { return true; }, &sampleApi, {&enabled, &scale}};
extern "C" {
int sceKernelOpen(const char* path, int flags, int mode) {
    path = addons_option_path(path, flags);
    int fd = open(where(path).c_str(), (flags & 3) | (flags & 0x200 ? O_CREAT : 0) | (flags & 0x400 ? O_TRUNC : 0) | (flags & 0x20000 ? O_DIRECTORY : 0), mode_t(mode));
    if (fd >= 0 && flags & 0x20000) folders[fd] = where(path);
    return sce(fd);
}
int64_t sceKernelRead(int fd, void* out, size_t n) { return read(fd, out, std::min<size_t>(n, 100000)); }
int64_t sceKernelWrite(int fd, const void* data, size_t n) { return write(fd, data, std::min<size_t>(n, 100000)); }
int64_t sceKernelLseek(int fd, int64_t to, int from) { return lseek(fd, to, from); }
int sceKernelClose(int fd) { return folders.erase(fd), sce(close(fd)); }
int sceKernelGetdents(int fd, char* out, int size) {  // 4 bytes number, 2 size of the entry, 1 kind, 1 length of the name, the name.
    static DIR* d = nullptr;
    if (!d) d = opendir(folders.at(fd).c_str());
    int at = 0;
    dirent* e = nullptr;
    for (int i = 0; i < 3 && (e = readdir(d)); ++i) {
        int length = int(strlen(e->d_name)), room = (8 + length + 1 + 3) & ~3;
        need(at + room <= size);
        memset(out + at, 0xEE, size_t(room));
        out[at + 4] = char(room), out[at + 5] = char(room >> 8), out[at + 7] = char(length);
        memcpy(out + at + 8, e->d_name, size_t(length) + 1);
        at += room;
    }
    if (!at) closedir(d), d = nullptr;
    return at;
}
int sceKernelMkdir(const char* path, int mode) { return sce(mkdir(where(path).c_str(), mode_t(mode))); }
int sceKernelChmod(const char* path, int mode) { return sce(chmod(where(path).c_str(), mode_t(mode))); }
int sceKernelFchmod(int fd, int mode) { return sce(fchmod(fd, mode_t(mode))); }
int sceKernelRename(const char* a, const char* b) { return sce(rename(where(a).c_str(), where(b).c_str())); }
int sceKernelUnlink(const char* path) { return sce(unlink(where(path).c_str())); }
int sceKernelMmap(void*, size_t n, int protection, int, int, int64_t, void** out) { return *out = mmap(nullptr, n, protection, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0), *out == MAP_FAILED ? -1 : 0; }
int sceKernelMunmap(void* at, size_t n) { return munmap(at, n); }
int sceKernelMprotect(const void*, size_t, int) { return 0; }
int sceKernelGetModuleList(OrbisKernelModule* out, size_t, size_t* count) { return out[0] = 1, out[1] = 100, *count = 2, 0; }
int sceKernelGetModuleInfo(OrbisKernelModule module, OrbisKernelModuleInfo* info) { return strcpy(info->name, module == 100 ? "Il2CppUserAssemblies.prx" : "eboot.bin"), info->segmentInfo[0] = {engine, uint32_t(ENGINE), 5}, 0; }
int sceKernelDlsym(OrbisKernelModule module, const char* name, void** out) {
    if (testDefaults && module == 104 && !strcmp(name, ORB_MOD_SYMBOL)) return *out = &sample, 0;
    if (module >= 101 && module <= 103) {  // The mods, each a module of its own.
        if (!strcmp(name, "orbeats_mod_v1")) return *out = const_cast<orb_mod*>(module == 101 ? &mod_replays_orbeats_mod_v1 : module == 102 ? &mod_tv_camera_orbeats_mod_v1 : &mod_leaderboards_orbeats_mod_v1), 0;
        return module == 102 && !strcmp(name, "bsmod_settings_v3") ? *out = &bsmod_settings_v3, 0 : -1;
    }
    if (module == 9 && !strcmp(name, "sceUserServiceGetInitialUser")) return *out = reinterpret_cast<void*>(+[](int* id) { return profile() ? *id = profile(), 0 : int(0x80960002); }), 0;
    if (module != 100) return -1;
    if (!strcmp(name, "g_SocialScreenEnabled")) return *out = &socialScreen, 0;
    return *out = symbol(name), *out ? 0 : -1;
}
uint64_t sceKernelGetProcessTime() { return now; }
int scePthreadCreate(OrbisPthread* thread, const void*, void* (*run)(void*), void* arg, const char*) { return pthread_create(thread, nullptr, run, arg); }
int scePthreadDetach(OrbisPthread thread) { return pthread_detach(thread); }
int scePthreadJoin(OrbisPthread thread, void** result) { return pthread_join(thread, result); }
int scePthreadMutexInit(OrbisPthreadMutex* m, const void*, const char*) { return *m = new std::mutex, 0; }
int scePthreadMutexLock(OrbisPthreadMutex* m) { return static_cast<std::mutex*>(*m)->lock(), 0; }
int scePthreadMutexUnlock(OrbisPthreadMutex* m) { return static_cast<std::mutex*>(*m)->unlock(), 0; }
int sceKernelUsleep(uint32_t us) { return usleep(us), 0; }
}

// ---- The game: its menu ----
static const char *PROMPT = "SimpleDialogPromptViewController", *TMP = "TMPro.TextMeshProUGUI", *BUTTON = "UnityEngine.UI.Button", *ATSC = "AudioTimeSyncController", *VIEW = "StandardLevelDetailView";
static Object* lights_in(Object* parent, const string& name = "Lights") {
    Object* l = add(make(name, parent), "LightWithIdManager");
    Array* colors = new_array(cls("System.Byte"), 20 * 4);  // Nullable<Color>[]
    colors->length = 4;
    for (int i = 0; i < 4; ++i) colors->items[0x20 - offsetof(Array, items) + size_t(20 * i)] = i % 2;
    at<Array*>(l, field("LightWithIdManager", "_colors")) = colors;
    return l;
}
static Object* button(Object* parent, const string& name, const string& label) {
    Object *go = make(name, parent), *words = make("Text", go);
    n(add(words, TMP)).text = label;
    add(words, "BGLib.Polyglot.LocalizedTextMeshProUGUI"), add(go, "UnityEngine.UI.LayoutElement");
    return add(go, BUTTON);
}
static Object* smooth_camera(Object* parent, const string& mainName) {
    Object *holder = make("SmoothCameraController", parent), *go = make("SmoothCamera", holder), *smooth = add(go, "SmoothCamera"), *head = make(mainName, parent);
    n(tr(head)).pos = {0, 1.7f, 0};
    mainCamera = add(head, "UnityEngine.Camera");
    at<Object*>(smooth, field("SmoothCamera", "_camera")) = add(go, "UnityEngine.Camera");
    at<Object*>(smooth, field("SmoothCamera", "_mainCamera")) = add(head, "MainCamera");
    n(smooth).enabled = false;
    Object* controller = add(holder, "SmoothCameraController");
    return at<Object*>(controller, field("SmoothCameraController", "_smoothCamera")) = smooth, controller;
}
struct Menu { Object *root, *flow, *mainView, *lights, *camera, *view, *hand[2]; } menu;
static int number;  // Of the level whose page is open.
static bool turning = false;  // The next song is a 360 degree one.
static void set_key(void* at_, int level) {
    static Object* characteristic = nullptr;
    if (!characteristic) characteristic = new_object(cls("BeatmapCharacteristicSO")), at<Text*>(characteristic, field("BeatmapCharacteristicSO", "_serializedName")) = new_text("Standard");
    at<bool>(characteristic, field("BeatmapCharacteristicSO", "_containsRotationEvents")) = turning;
    at<Object*>(at_, 0) = characteristic, at<int>(at_, 8) = 3, at<Text*>(at_, 0x10) = new_text("custom/level_" + std::to_string(level));
}
static void open_level(int level) { number = level, set_key(&at<char>(menu.view, field(VIEW, "<beatmapKey>k__BackingField")), level), call(VIEW, "RefreshContent", menu.view); }
static void make_menu() {
    menu.root = make("Menu");
    Object *env = make("MenuEnvironmentManager", menu.root), *own = make("DefaultMenuEnvironment", env);
    add(env, "MenuEnvironmentManager");
    for (const char* name : {"BasicMenuGround", "Notes", "PileOfNotes", "Hidden"}) n(make(name, own)).active = strcmp(name, "Hidden") != 0;
    menu.lights = lights_in(menu.root);
    for (int hand = 0; hand < 2; ++hand) {
        Object *go = make(hand ? "ControllerRight" : "ControllerLeft", menu.root), *handle = make("MenuHandle", go), *glow = add(make("Glow", handle), "SetSaberGlowColor");
        n(tr(go)).pos = {hand ? 0.3f : -0.3f, 1, 0.4f};
        at<Object*>(glow, field("SetSaberGlowColor", "_colorManager")) = new_object(cls("ColorManager"));
        at<int>(menu.hand[hand] = add(go, "VRController"), field("VRController", "node")) = 4 + hand;
    }
    menu.camera = smooth_camera(menu.root, "MenuMainCamera");
    // The window that the Mods page is a copy of, and the main menu's parts.
    Object *screens = make("Screens", menu.root), *window = make("SimpleDialogPrompt", screens), *prompt = add(window, PROMPT);
    at<Object*>(add(window, "VRUIControls.VRGraphicRaycaster"), field("VRUIControls.VRGraphicRaycaster", "_physicsRaycaster")) = prompt;
    Array* buttons = new_array(cls(BUTTON), 3);
    for (int i = 0; i < 3; ++i) items(buttons)[i] = button(window, "Button", "Ok");
    at<Array*>(prompt, field(PROMPT, "_buttons")) = buttons;
    menu.flow = add(make("Flow", menu.root), "MainFlowCoordinator");
    at<Object*>(menu.flow, field("MainFlowCoordinator", "_simpleDialogPromptViewController")) = prompt;
    at<Object*>(menu.flow, field("MainFlowCoordinator", "_mainMenuViewController")) = menu.mainView = add(make("MainMenu", screens), "MainMenuViewController");
    // Two rows of the game's settings.
    Object *row = make("AntialiasingLevel", screens), *name = make("NameText", row), *picker = make("Picker", row), *step = add(picker, "StepValuePicker");
    add(row, "NamedIntListSettingsController"), add(name, TMP), add(name, "BGLib.Polyglot.LocalizedTextMeshProUGUI");
    at<Object*>(step, field("StepValuePicker", "_decButton")) = button(picker, "Dec", "<");
    at<Object*>(step, field("StepValuePicker", "_incButton")) = button(picker, "Inc", ">");
    at<Object*>(step, field("StepValuePicker", "_valueText")) = add(make("Value", picker), TMP);
    Object *line = make("EnableFPSCounterSetting", screens), *title = make("NameText", line), *view = make("Switch", line);
    add(title, TMP), add(title, "BGLib.Polyglot.LocalizedTextMeshProUGUI"), add(view, "HMUI.AnimatedSwitchView"), add(view, "HMUI.ToggleWithCallbacks");
    // The page of a song.
    Object* page = make("LevelDetail", screens);
    menu.view = add(page, VIEW);
    at<Object*>(menu.view, field(VIEW, "_actionButton")) = button(page, "ActionButton", "PLAY");
    at<Object*>(menu.view, field(VIEW, "_practiceButton")) = button(page, "PracticeButton", "PRACTICE");
    leftScreen = nullptr;
    call("SmoothCameraController", "Start", menu.camera);
    call("MainFlowCoordinator", "DidActivate", menu.flow, true, true, false);
    leftScreen = at<Object*>(menu.flow, field("HMUI.FlowCoordinator", "_providedLeftScreenViewController"));
}

#include "leaderboard_game.h"

#include "notes_game.h"

// ---- A song ----
struct Song { Object *root, *lights, *clock, *manager, *saber[2], *model[2], *player, *camera, *setup, *results; } song;
static V3 swing(int hand, float t) { return {(hand ? 0.3f : -0.3f) + 0.2f * sinf(t * 9), 1.1f + 0.3f * cosf(t * 7), 0.5f}; }
static float songTime() { return at<float>(song.clock, field(ATSC, "_songTime")); }
static void start_song(int level, bool practice = false) {
    // As in the game: first the choice of what to load, then the menu is only hidden, then the scene.
    static Object* setup = born(new_object(cls("StandardLevelScenesTransitionSetupDataSO")), "StandardLevelScenesTransitionSetupData");  // There is only one.
    song.setup = setup;
    const char* SETUP = "StandardLevelScenesTransitionSetupDataSO";
    set_key(&at<char>(song.setup, field(SETUP, "<beatmapKey>k__BackingField")), level);
    Object *modifiers = new_object(cls("GameplayModifiers")), *settings = new_object(cls("PlayerSpecificSettings"));
    at<uint8_t>(modifiers, 0x14) = 1, at<float>(settings, field("PlayerSpecificSettings", "_playerHeight")) = 1.8f;
    at<Object*>(song.setup, field(SETUP, "<gameplayModifiers>k__BackingField")) = modifiers;
    at<Object*>(song.setup, field(SETUP, "<practiceSettings>k__BackingField")) = practice ? settings : nullptr;
    call(SETUP, "InitAndSetupScenes", song.setup, settings, (void*)nullptr, false);
    n(menu.root).active = false;
    song.root = make("Song");
    Object *env = make("Environment", song.root), *origin = make("Origin", song.root);
    song.lights = lights_in(env);
    for (const char* name : {"BasicGameHUD", "PlayersPlace", "SmallTrackLaneRings", "RotatingLasersPair", "TrackMirror", "NeonTube", "BuildingLeft"}) add(make("Mesh", make(name, env)), "UnityEngine.MeshRenderer");
    for (const char* name : {"Feet", "Box"}) add(make(name, child(env, "PlayersPlace")), "UnityEngine.MeshRenderer");
    Object* rings = add(child(env, "SmallTrackLaneRings"), "TrackLaneRingsManager");
    Array* list = new_array(cls("TrackLaneRing"), 3);
    for (int i = 0; i < 3; ++i) items(list)[i] = add(make("Ring", song.root), "TrackLaneRing");
    at<Array*>(rings, field("TrackLaneRingsManager", "_rings")) = list;
    song.manager = add(origin, "SaberManager"), song.player = add(origin, "PlayerTransforms"), song.clock = add(make("Clock", song.root), ATSC);
    for (int hand = 0; hand < 2; ++hand) {
        song.saber[hand] = add(make(hand ? "RightSaber" : "LeftSaber", origin), "Saber");
        at<int>(song.saber[hand], field("Saber", "type")) = hand;
        at<Object*>(song.manager, field("SaberManager", hand ? "_rightSaber" : "_leftSaber")) = song.saber[hand];
        Object *model = make("SaberModel"), *basic = make("BasicSaber", model), *handle = add(make("SaberHandle", basic), "UnityEngine.MeshRenderer");
        n(handle).material = born(new_object(cls("UnityEngine.Material")), "handle");
        for (const char* name : {"FakeGlow0", "FakeGlow1"}) make(name, model);
        Object *c = song.model[hand] = add(model, "SaberModelController"), *trail = add(model, "SaberTrail");
        at<Object*>(c, field("SaberModelController", "_colorManager")) = new_object(cls("ColorManager"));
        at<Object*>(c, field("SaberModelController", "_saberTrail")) = trail;
        call("SaberModelController", "Init", c, tr(song.saber[hand]), song.saber[hand], Color{1, 1, 1, 1});
    }
    make_notes(song.root);
    song.camera = smooth_camera(origin, "MainCamera");
    call(ATSC, "Start", song.clock);
    call("SmoothCameraController", "Start", song.camera);
    call(ATSC, "StartSong", song.clock, 0.f);
    song.results = nullptr;
}
static void frame_done() {
    ++frame, now += 16667;
    for (auto list = std::move(dying); Object* o : list) destroy(o);
    dying.clear();
}
static void smooth_frame() {  // Unity calls it for every camera that is switched on.
    for (auto all = objects; Object* o : all)
        if (o->native && o->cls->path == "SmoothCamera" && n(o).enabled && shown(n(o).go)) call("SmoothCamera", "LateUpdate", o);
}
static bool inSong = false;
static void song_frame(bool paused = false) {
    if (!paused) at<float>(song.clock, field(ATSC, "_songTime")) += delta;
    at<int>(song.clock, field(ATSC, "_state")) = paused;
    for (int hand = 0; hand < 2; ++hand) place(tr(song.saber[hand]), swing(hand, songTime()), {0, sinf(songTime()), 0, cosf(songTime())});  // The controllers.
    at<V3>(song.player, field("PlayerTransforms", "_headWorldPos")) = {0.1f * sinf(songTime()), 1.7f, 0};
    at<Q>(song.player, field("PlayerTransforms", "_headWorldRot")) = {0, 0, 0, 1};
    call("SaberManager", "Update", song.manager);
    if (frame % 3 == 0) any_note();
    if (frame % 9 == 0) {
        char info[SIZE] = {};
        at<int>(info, field("NoteCutInfo", "saberType") - 0x10) = frame % 2;
        call("NoteCutCoreEffectsSpawner", "SpawnNoteCutEffect", (Object*)nullptr, (void*)info, (void*)nullptr, 1, 1);
    }
    if (frame % 5 == 0) call("LightWithIdManager", "SetColorForId", song.lights, frame % 7, Color{0.5f, 0.1f, 1, 1});
    call("LightWithIdManager", "LateUpdate", song.lights);
    smooth_frame(), frame_done();
}
static void end_song(int state, bool restart = false) {  // 0 left early, 1 cleared, 2 failed
    song.results = new_object(cls("LevelCompletionResults"));
    at<int>(song.results, field("LevelCompletionResults", "levelEndStateType")) = state;
    at<int>(song.results, field("LevelCompletionResults", "levelEndAction")) = restart ? 2 : 0;
    destroy(song.root);
    n(menu.root).active = true;
    call("MenuTransitionsHelper", "HandleMainGameSceneDidFinish", (Object*)nullptr, song.setup, song.results);
    mainCamera = part(child(menu.root, "MenuMainCamera"), "UnityEngine.Camera");
}
static void menu_frame() {
    if (frame % 5 == 0) call("LightWithIdManager", "SetColorForId", menu.lights, frame % 7, Color{0.5f, 0.1f, 1, 1});
    call("LightWithIdManager", "LateUpdate", menu.lights);
    smooth_frame(), frame_done();
}

// ---- The Mods page, as the player sees it ----
static Array* page_buttons() { return at<Array*>(leftScreen, field(PROMPT, "_buttons")); }
static void press(Object* b) {  // A press comes back as the number of the button in the window's list.
    Array* all = page_buttons();
    for (size_t i = 0; i < all->length; ++i)
        if (items(all)[i] == b) {
            Object* closure = new_object(cls("SimpleDialogPromptViewController/<>c__DisplayClass5_0"));
            at<int>(closure, field(closure->cls, "buttonNum")) = int(i), at<Object*>(closure, field(closure->cls, "<>4__this")) = leftScreen;
            return call("SimpleDialogPromptViewController/<>c__DisplayClass5_0", "<DidActivate>b__0", closure);
        }
    need(!"the button is connected");
}
static string label(Object* go) { return n(items(find(go, cls(TMP)))[0]).text; }
static void open_mod(const string& title) {
    for (Object* t : n(tr(leftScreen)).children)
        if (Object* b = part(n(t).go, BUTTON); b && label(n(t).go) == title) { press(b), need(n(leftScreen).text == (title == "Back" ? "MODS" : title)); return; }
    need(!"a mod's button");
}
static Object* row(const string& name) {
    for (Object* t : n(tr(leftScreen)).children)
        if (Object* go = n(t).go; n(go).active && child(go, "NameText") && label(child(go, "NameText")) == name) return go;
    return need(!"a row"), nullptr;
}
static string step(const string& name, int direction = 1) {  // What the row says afterwards.
    Object *go = row(name), *picker = part(child(go, "Picker"), "StepValuePicker");
    press(at<Object*>(picker, field("StepValuePicker", direction > 0 ? "_incButton" : "_decButton")));
    return n(at<Object*>(picker, field("StepValuePicker", "_valueText"))).text;
}
static bool flip(const string& name) {
    Object *view = child(row(name), "Switch"), *toggle = part(view, "HMUI.ToggleWithCallbacks");
    call("HMUI.AnimatedSwitchView", "HandleOnValueChanged", part(view, "HMUI.AnimatedSwitchView"), !n(toggle).enabled);
    return n(toggle).enabled;
}
static string file(const string& path) {
    string out;
    if (FILE* f = fopen((root + path).c_str(), "rb")) {
        for (int c; (c = fgetc(f)) != EOF;) out += char(c);
        fclose(f);
    }
    return out;
}
static string chosen(const string& name) {
    char folder[40] = "";
    if (profile()) snprintf(folder, sizeof folder, "%08x/", unsigned(profile()));
    return file("/data/orbeats/chosen/" + (folder + name));
}
static bool exists(const string& path) { return !access((root + path).c_str(), F_OK); }
static Object* below(Object* go, const string& name) {
    Object* found = nullptr;
    return walk(tr(go), [&](Object* o) { if (!found && n(o).name == name) found = o; }), found;
}
static Object* replay_button() {
    Object* b = nullptr;
    for (Object* t : n(tr(menu.view)).children)
        if (n(n(t).go).active && label(n(t).go) == "REPLAY") b = part(n(t).go, BUTTON);
    return b;
}
static float apart(V3 a, V3 b) { return fabsf(a.x - b.x) + fabsf(a.y - b.y) + fabsf(a.z - b.z); }
static void say(const char* line) { logText += line, logText += "\n"; }

// The switches of settings.json, which count from the next start on.
static std::map<string, bool> switches;
static Object* reset_button() {
    for (Object* t : n(tr(leftScreen)).children)
        if (Object* go = n(t).go; n(go).active && part(go, BUTTON) && label(go) == "Reset to defaults") return part(go, BUTTON);
    return nullptr;
}
static string displayed(const string& name) {
    Object* picker = part(child(row(name), "Picker"), "StepValuePicker");
    return n(at<Object*>(picker, field("StepValuePicker", "_valueText"))).text;
}
static void defaults() {
    need(!reset_button());
    open_mod("TV Camera"), need(!reset_button()), open_mod("Back");  // Custom rows have no declared defaults.
    open_mod("Sample"), need(reset_button() && !enabled.now && displayed("Scale") == "Large");
    press(reset_button());
    need(enabled.now && scale.now == 1 && displayed("Scale") == "Medium" && n(part(child(row("Enabled"), "Switch"), "HMUI.ToggleWithCallbacks")).enabled);
    need(!flip("Enabled") && step("Scale", -1) == "Small");
    press(reset_button()), need(chosen("mod-sample.txt") == "enabled 1\nscale 1\n"), open_mod("Back");
    open_mod("Custom models"), need(displayed("Sabers") == "test-fx" && displayed("Character") == "test-body");
    need(step("Notes") == "test-notes");
    press(reset_button());
    need(displayed("Notes") == "Default" && chosen("notes.txt") == "\n\n");
    need(displayed("Sabers") == "Default" && displayed("Character") == "None" && displayed("Stage in the menu") == "As in songs");
    need(chosen("models.txt") == "\n\n" && chosen("stages.txt") == "\n\n" && chosen("character.txt") == "\n\n");
    open_mod("Back"), open_mod("Custom songs"), press(reset_button()), need(switches["own_tab"]), open_mod("Back");
    need(!reset_button());
    destroy(menu.root), make_menu(), open_mod("Sample");  // Rebuilding the page must not recapture the defaults.
    need(step("Scale") == "Large"), press(reset_button()), need(displayed("Scale") == "Medium");
}
static void choices() {
    for (const auto& [mod, row] : {std::pair{"Custom models", "Sabers"}, {"Custom models", "Stage in songs"}, {"Custom models", "Stage in the menu"}, {"TV Camera", "TV in the menu"},
                                   {"TV Camera", "TV in songs"}, {"Replays", "Watch replays in"}}) {
        open_mod(mod), printf("%s: %s\n", row, displayed(row).c_str()), step(row);
        open_mod("Back");
    }
}
static void check_switches() {  // What the game reads only when it starts. A note is there while the choice differs from what is running.
    const string note = " <size=75%><color=#FFD42A>from the next start</color></size>";
    for (const auto& [title, name, key] : {std::tuple{"Custom songs", string("Tab for your songs"), "own_tab"}}) {
        open_mod(title);
        need(flip(name) && switches[key] && !flip(name + note) && !switches[key] && flip(name) && !flip(name + note));
        open_mod("Back");
    }
}

static void write(const string& path, const string& data) {
    FILE* f = fopen((root + path).c_str(), "wb");
    need(f && fwrite(data.data(), 1, data.size(), f) == data.size()), fclose(f);
}
// The number of materials tells the stages apart: which one is used is only in the log.
static string stage_of_song(int level) {
    logText.clear();
    start_song(level);
    for (int i = 0; i < 10; ++i) song_frame();
    check_notes(false);
    const bool shown = child(child(song.root, "Environment"), "CustomModel");
    end_song(0);
    for (int i = 0; i < 10; ++i) menu_frame();
    const size_t at_ = logText.find("stage is ");
    need(shown == (at_ != string::npos));
    return shown ? logText.substr(at_ + 9, logText.find('\n', at_) - at_ - 9) : "";
}
static bool menu_has_stage() { return below(child(child(menu.root, "MenuEnvironmentManager"), "DefaultMenuEnvironment"), "CustomModel"); }
// As on PC: one stage for songs, one for the menu, one for songs that turn, and maps that ask for one.
static void stages() {
    const string folder = "/data/orbeats/models/stages/", list = "/data/orbeats/songs/stages.txt";
    write(folder + "wide.bsm", file(folder + "test.bsm")), write(folder + "asked.bsm", file(folder + "test.bsm"));
    mkdir((root + "/data/orbeats/songs").c_str(), 0777);
    open_mod("Custom models");
    need(step("Stage in songs", -1) == "wide" && stage_of_song(1) == "wide" && menu_has_stage());
    need(step("Stage in the menu") == "(Default)" && stage_of_song(1) == "wide" && !menu_has_stage());
    need(step("Stage in the menu", -1) == "As in songs" && step("Stage in the menu", -1) == "wide" && step("Stage in the menu", -1) == "test");
    need(stage_of_song(1) == "wide" && menu_has_stage() && stage_of_song(1) == "wide" && menu_has_stage());  // Its parts are loaded again every time.
    turning = true;
    need(stage_of_song(1) == "wide" && step("Stage in 90 and 360 degree songs", -1) == "wide" && step("Stage in 90 and 360 degree songs", -1) == "test" && stage_of_song(1) == "test");
    write(list, "custom/level_11 nothing\ncustom/level_1 asked\ncustom/level_2 gone\n");
    need(stage_of_song(1) == "asked" && stage_of_song(2) == "test" && stage_of_song(11) == "test");
    turning = false;
    need(stage_of_song(1) == "asked" && stage_of_song(2) == "wide" && chosen("stages.txt") == "test\ntest\n");
    need(step("Stage in songs") == "Default" && stage_of_song(3).empty() && step("Stage in songs") == "(Random)");
    std::map<string, int> seen;
    for (int i = 0; i < 60; ++i) ++seen[stage_of_song(3)];
    need(seen.size() == 3 && seen.count("wide") && seen.count("test") && seen.count("asked"));
    need(step("Stage in songs", -1) == "Default" && step("Stage in the menu", -1) == "asked" && step("Stage in the menu", -1) == "(Random)" && step("Stage in the menu", -1) == "(Default)" && step("Stage in the menu", -1) == "As in songs");
    need(step("Stage in 90 and 360 degree songs", -1) == "asked" && step("Stage in 90 and 360 degree songs", -1) == "(Random)" && step("Stage in 90 and 360 degree songs", -1) == "(Default)" &&
         step("Stage in 90 and 360 degree songs", -1) == "As in songs");
    for (const string& name : {folder + "wide.bsm", folder + "asked.bsm", list}) unlink((root + name).c_str());
    open_mod("Back");
}

static void one_evening(int level) {
    check_switches();
    // Everything on the page.
    open_mod("Custom models");
    need(step("Sabers") == "test-fx" && step("Stage in songs") == "(Random)" && step("Stage in songs") == "test" && step("Character") == "test-body" && step("Character") == "None" && step("Character", -1) == "test-body" && step("Notes") == "test-notes");
    need(!flip("See your body") && flip("See your body"));
    need(chosen("models.txt") == "test-fx\ntest\n" && chosen("character.txt") == "test-body\n\n");
    for (int i = 0; i < 10; ++i) menu_frame();
    for (Object* hand : menu.hand) need(child(n(hand).go, "CustomModel") && !n(child(n(hand).go, "MenuHandle")).active);
    need(below(menu.root, "CustomModel") && below(child(child(menu.root, "MenuEnvironmentManager"), "DefaultMenuEnvironment"), "CustomModel"));
    auto character = [] { return std::any_of(objects.begin(), objects.end(), [](Object* o) { return o->native && n(o).name == "CustomCharacter"; }); };
    need(character());
    open_mod("Back"), open_mod("TV Camera");
    need(step("TV in the menu") == "Third person" && !mirrored && screenMode == 1 && screenOpen);
    need(step("TV in the menu") == "Headset view" && mirrored && step("TV in the menu") == "First person" && step("TV in songs") == "Third person");
    for (int i = 0; i < 300; ++i) menu_frame();
    open_mod("Back"), open_mod("Replays"), need(step("Watch replays in") == "Third person"), open_mod("Back");

    // A song, with a break. It is recorded, and the models are in it.
    open_level(level), need(!replay_button());
    start_song(level), need(hookedSetup);
    std::set<float> heights;
    for (int i = 0; i < 400; ++i) {
        song_frame(i > 200 && i < 220);
        for (Object* m : song.model) if (Object* part = below(n(m).go, "Moving")) heights.insert(n(tr(part)).pos.y);
    }
    check_notes(true);
    need(heights.size() > 20 && *heights.begin() >= 0 && *heights.rbegin() <= 0.2f);  // The model's own animation runs.
    need(below(child(song.root, "Environment"), "Moving") && below(child(song.root, "Environment"), "Particles"));
    for (Object* m : song.model) need(child(n(m).go, "CustomModel") && !n(child(n(m).go, "BasicSaber")).active);
    Object* env = child(song.root, "Environment");
    need(child(env, "CustomModel") && n(child(env, "BasicGameHUD")).active && character());
    end_song(1);
    need(!at<bool>(song.results, field("LevelCompletionResults", "invalidated")));
    for (int i = 0; i < 10; ++i) menu_frame();

    // Failing it later does not replace the finished one. Practising is not recorded.
    start_song(level);
    for (int i = 0; i < 30; ++i) song_frame();
    end_song(2);
    open_level(level + 1), start_song(level + 1, true);
    for (int i = 0; i < 30; ++i) song_frame();
    end_song(1), open_level(level + 1), need(!replay_button());

    // The replay: the sabers go where they went, whatever the controllers do, and the result doesn't count.
    open_level(level), need(replay_button());
    int before = pressed;
    call(BUTTON, "OnPointerClick", replay_button(), (void*)nullptr);
    need(pressed == before + 1);
    start_song(level);
    need(at<uint8_t>(at<Object*>(song.setup, field("StandardLevelScenesTransitionSetupDataSO", "<gameplayModifiers>k__BackingField")), 0x14) == 1);
    for (int i = 0; i < 300; ++i) {
        song_frame();
        const float t = songTime();
        if (i > 2 && (t < 3.2f || t > 3.4f)) for (int hand = 0; hand < 2; ++hand) need(apart(world(tr(song.saber[hand]), {0, 0, 0}), swing(hand, t)) < 0.02f);
    }
    end_song(2), need(at<bool>(song.results, field("LevelCompletionResults", "invalidated")));
    for (int i = 0; i < 10; ++i) menu_frame();

    // Everything back to how the game has it.
    open_mod("Custom models"), need(step("Notes") == "Default" && step("Sabers") == "Default" && step("Stage in songs") == "Default" && step("Character") == "None"), open_mod("Back");
    open_mod("TV Camera"), need(step("TV in songs") == "Headset view" && step("TV in songs") == "First person"), open_mod("Back");
    open_mod("Replays"), need(step("Watch replays in") == "First person"), open_mod("Back");
    for (int i = 0; i < 10; ++i) menu_frame();
    for (Object* hand : menu.hand) need(n(child(n(hand).go, "MenuHandle")).active && !child(n(hand).go, "CustomModel"));
    need(!character());
    call("MainFlowCoordinator", "TopViewControllerWillChange", menu.flow, menu.view, menu.mainView, 0), need(leftScreen);
}

int main(int argc, char** argv) {
    need(argc >= 2);
    root = argv[1];
    testDefaults = argc > 2 && !strcmp(argv[2], "defaults");
    text = static_cast<unsigned char*>(mmap(nullptr, TEXT + 0x1000, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    symbol("");
    engine = static_cast<unsigned char*>(mmap(nullptr, ENGINE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    static const unsigned char CODE[] = {0x85, 0xFF, 0x0F, 0x95, 0xC0, 0x45, 0x31, 0xF6, 0x38, 0x05, 0x00, 0x10, 0x00, 0x00};
    const bool other = argc > 2 && !strcmp(argv[2], "other-game"), taken = argc > 2 && !strcmp(argv[2], "taken");
    if (!other) memcpy(engine + 0x5F89A7, CODE, sizeof CODE);
    unsigned char& openAtStart = engine[0x5F89A7 + sizeof CODE + 0x1000];
    openAtStart = 1;
    make_unity(), make_game(), make_leaderboard_code();
    std::vector<unsigned char> code(text, text + TEXT);

    at<void*>(text, TEXT) = nullptr;
    mod_replays_module_start(0, nullptr), mod_tv_camera_module_start(0, nullptr);
    usleep(100000);
    need(socialScreen == !other && openAtStart == 1);  // The engine reads both now.
    at<void*>(text, TEXT) = text;
    usleep(100000);
    need(openAtStart == other);

    born(new_object(cls("UnityEngine.Material")), "UINoGlow"), born(new_object(cls("UnityEngine.Shader")), "Custom/CustomParticles");
    if (taken) memcpy(method("SaberModelController", "Init")->code, "\xff\x25\0\0\0\0", 6), memcpy(code.data(), text, TEXT);
    const addons_wanted wanted = {true, true, [](const char* key) { return switches[key]; }, [](const char* key, bool on) { switches[key] = on; }};
    addons_start(&wanted, uint64_t(text), TEXT, symbol, say, [](const char* message) { told += message; });
    if (other || taken) {  // One of them stays off, and nothing of it is hooked. The others work.
        need(told == (other ? "Turned off: TV Camera.\nThis version of the game is different." : "Turned off: Custom models.\nAnother plugin already does the same."));
        const char* untouched = other ? "SmoothCamera" : "NoteCutCoreEffectsSpawner";
        need(!memcmp(method(untouched, other ? "LateUpdate" : "SpawnNoteCutEffect")->code, "\x55\x48", 2));
        make_menu(), open_mod(other ? "Custom models" : "Replays"), need(other ? step("Sabers") == "test-fx" : step("Watch replays in") == "Third person");
    } else if (testDefaults) {
        make_menu(), defaults();
    } else if (argc > 2 && !strcmp(argv[2], "choices")) {
        make_menu(), choices();
    } else {
        need(told.empty());
        make_menu();
        if (argc <= 4) {  // With a fourth word, the files are damaged: then only the random part.
            need(exists("/data/orbeats/camera/First person.json") && exists("/data/orbeats/replays"));
            leaderboard_evening();
            size_t kept[6];
            for (int i = 0; i < 6; ++i) one_evening(10 * i), kept[i] = handles.size();
            stages();
            const size_t once = handles.size();
            stages(), stages(), need(handles.size() == once);
            need(kept[1] == kept[5] && originals > 0);  // Nothing is held longer with every song.
        }
        // Then anything, in any order. Now and then the game makes new menus.
        srand(argc > 3 ? unsigned(atoi(argv[3])) : 7);
        for (int i = 0; i < (argc > 2 ? atoi(argv[2]) : 3000); ++i) {
            const int what = rand() % 40;
            if (inSong) {
                if (what == 0) end_song(rand() % 3, rand() % 4 == 0), inSong = false;
                else song_frame(what < 4);
            } else if (what == 0) {
                open_level(rand() % 3);
                if (Object* b = replay_button(); b && rand() % 2) call(BUTTON, "OnPointerClick", b, (void*)nullptr);
                start_song(rand() % 4 ? number : rand() % 3, rand() % 5 == 0), inSong = true;
            } else if (what == 1 && rand() % 4 == 0) destroy(menu.root), make_menu();
            else if (what < 12) press(items(page_buttons())[3 + size_t(rand()) % (page_buttons()->length - 3)]);
            else if (what < 14) open_mod("Custom models"), flip("See your body");
            else menu_frame();
        }
    }
    addons_remove();
    need(!memcmp(code.data(), text, TEXT));
    if (getenv("SHOW_LOG")) dumpLog();
    printf("pass: %d methods, %d frames, %zu handles, %zu MB of objects\n", methods, frame, handles.size(), memory >> 20);
}
