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
extern const orb_mod mod_settings_orbeats_mod_v1, mod_models_orbeats_mod_v1, mod_replays_orbeats_mod_v1, mod_tv_camera_orbeats_mod_v1, mod_leaderboards_orbeats_mod_v1, mod_songs_orbeats_mod_v1;
extern char mod_tv_camera_bsmod_settings_v3[], mod_models_bsmod_settings_v3[];
extern void (*const mod_models_orbeats_defaults_v1)();
extern void (*const mod_tv_camera_orbeats_defaults_v1)();
extern orb_option *const mod_tv_camera_orbeats_more_v1[], *const mod_replays_orbeats_more_v1[];
extern const int mod_models_orbeats_order_v1;
extern const orb_songs mod_songs_orbeats_songs_v1;
// The songs themselves have tests of their own.
static int listsOfSongs;
void songs_early(void (*)(const char*)) {}
void songs_loaded(void*, unsigned) { ++listsOfSongs; }
void songs_remove() {}
bool songs_changed() { return false; }
bool songs_has(const char*) { return false; }
bool songs_in_tab() { return false; }
int mod_replays_module_start(size_t, const void*), mod_tv_camera_module_start(size_t, const void*), mod_leaderboards_module_start(size_t, const void*);
}

using std::string;
#define need(x) ((x) ? (void)0 : (dumpLog(), fprintf(stderr, "%s\nline %d: %s\n", told.c_str(), __LINE__, #x), abort()))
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
    Color color{1, 1, 1, 1};
    std::vector<Object*> parts{}, children{};  // Components of a GameObject (the first is its Transform), children of a Transform.
    bool active = true, enabled = true;
    int layer = 0, scene = 1, mask = 0x7fffffff, vertices = -1;
    V3 pos{0, 0, 0}, scale{1, 1, 1};
    Q rot{0, 0, 0, 1};
};
struct Object { Class* cls; void* monitor; Native* native; };
static bool is_a(const Class* c, const Class* type) {  // Only where a class of the game and one that it is made from are both looked for.
    return c == type || (type->path == "HMUI.RangeValuesTextSlider" && c->path == "HMUI.CustomFormatRangeValuesSlider");
}
static const size_t SIZE = 0x2000;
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
    if (below) walk(tr(below), [&](Object* go) { for (Object* c : n(go).parts) if (is_a(c->cls, type)) all.push_back(c); });
    else std::copy_if(objects.begin(), objects.end(), std::back_inserter(all), [&](Object* o) { return o->native && is_a(o->cls, type); });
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
static std::map<Object*, float> widths;  // What was asked of a LayoutElement; 23 before.
// The game's own avatar: a task that is done some frames later, clothes, and where the head and the hands are.
static struct { Object *task, *data; int left, asked, worn; bool fails; V3 head; } avatar;
static Object* new_avatar() {
    const char *V = "BeatSaber.BeatAvatarSDK.BeatAvatarVisualController", *P = "BeatSaber.BeatAvatarSDK.BeatAvatarPoseController";
    Object *go = make("BeatAvatar"), *head = make("Head", go), *is = add(go, "BeatSaber.BeatAvatarAdapter.BeatAvatar"), *pose = add(go, P);
    make("Glasses", head), make("Body", go), make("LeftHand", go), make("RightHand", go);
    at<Object*>(pose, field(P, "_headTransform")) = tr(head);
    at<Object*>(is, field(is->cls, "_avatarVisualController")) = add(go, V), at<Object*>(is, field(is->cls, "_avatarPoseController")) = pose;
    return is;
}
static void avatar_loads() {  // Once per frame.
    if (!avatar.task || --avatar.left) return;
    at<int>(avatar.task, field(avatar.task->cls, "m_stateFlags")) |= avatar.fails ? 0x200000 : 0x1000000;
    if (!avatar.fails) at<Object*>(avatar.task, field(avatar.task->cls, "m_result")) = new_avatar();
    avatar.task = nullptr;
}
static int forwardedLogs;
static bool unityLogging;
static int frame = 1, pressed = 0, originals = 0;  // originals: calls that reached the game
static float delta = 1 / 60.f;
static void original() { ++originals; }

static void make_avatars() {
    const char *S = "BeatSaber.BeatAvatarAdapter.BeatAvatarSystem", *V = "BeatSaber.BeatAvatarSDK.BeatAvatarVisualController";
    def(S, "InstantiateAvatar", 3, [](Object* system, int context, int, Object* container) {
        need(context == 2 && container == at<Object*>(system, field(system->cls, "_container")) && container && !avatar.task);
        ++avatar.asked, avatar.left = 4;
        return avatar.task = new_object(cls("Task`1"));
    });
    def(V, "UpdateAvatarVisual", 1, [](Object* v, Object* data) { alive(v), need(data == avatar.data && at<Object*>(v, field(v->cls, "_avatarPartsModel"))), ++avatar.worn; });
    def("BeatSaber.BeatAvatarSDK.BeatAvatarPoseController", "UpdateTransforms", 6, [](Object* p, V3 head, V3 left, V3 right, Q a, Q b, Q c) {
        Object* go = n(p).go;
        avatar.head = head;
        place(tr(child(go, "Head")), head, a), place(tr(child(go, "LeftHand")), left, b), place(tr(child(go, "RightHand")), right, c);
    });
}
static Object* avatars() {  // The collection in the main menu. It lives as long as the game.
    static Object* once;
    if (once) return once;
    Object *all = new_object(cls("BeatSaber.AvatarCore.AvatarSystemCollection")), *system = new_object(cls("BeatSaber.BeatAvatarAdapter.BeatAvatarSystem")), *model = new_object(cls("BeatSaber.BeatAvatarSDK.AvatarDataModel"));
    at<Object*>(all, field(all->cls, "_fallbackAvatarSystem")) = system;
    at<Object*>(system, field(system->cls, "_container")) = new_object(cls("Zenject.DiContainer")), at<Object*>(system, field(system->cls, "_avatarDataModel")) = model;
    at<Object*>(model, field(model->cls, "_avatarPartsModel")) = new_object(cls("BeatSaber.BeatAvatarSDK.AvatarPartsModel"));
    at<Object*>(model, field(model->cls, "_avatarData")) = avatar.data = new_object(cls("BeatSaber.BeatAvatarSDK.AvatarData"));
    return once = all;
}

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
    def(M, "CreateWithMaterial", 2, [](Object* o, Object* from) { alive(from), born(o, "copy of " + n(from).name); });
    def(M, "set_shaderKeywords", 1, [](Object* o, Array* a) { alive(o); for (size_t i = 0; i < a->length; ++i) need(items(a)[i]); });
    def(M, "set_renderQueue", 1, [](Object* o, int) { alive(o); });
    def(M, "set_color", 1, [](Object* o, Color c) { alive(o), need(n(o).name.find("DarkEnvironment") == string::npos), need(std::isfinite(c.r + c.g + c.b + c.a)); });
    def(M, "SetFloatImpl", 2, [](Object* o, int, float v) { alive(o), need(std::isfinite(v)); });
    def(M, "SetTextureImpl", 2, [](Object* o, int, Object* t) { alive(o), alive(t); });
    def("UnityEngine.Texture2D", ".ctor", 2, [](Object* o, int, int) { born(o, "texture"); });
    def("UnityEngine.Texture2D", "get_whiteTexture", 0, []() { static Object* white = born(new_object(cls("UnityEngine.Texture2D")), "white"); return white; });
    def("UnityEngine.Texture", "set_wrapMode", 1, [](Object* o, int) { alive(o); });
    def("UnityEngine.UI.Image", "set_sprite", 1, [](Object* o, Object* sprite) { alive(o), alive(sprite), n(o).material = sprite; });
    def("UnityEngine.UI.Graphic", "set_color", 1, [](Object* o, Color c) { n(o).color = c; });
    def("UnityEngine.ScriptableObject", "CreateScriptableObjectInstanceFromType", 2, [](Class* type, bool) { return born(new_object(type), "made"); });
    def(T, "SetAsLastSibling", 0, [](Object* t) { alive(t); });
    def("UnityEngine.Texture", "set_anisoLevel", 1, [](Object* o, int level) { alive(o), need(level >= 1 && level <= 16); });
    def("UnityEngine.ImageConversion", "LoadImage", 2, [](Object* o, Array* png) { return alive(o), png->length > 0; });
    def(H, ".ctor", 0, [](Object* o) { born(o, "mesh"); });
    def(H, "set_vertices", 1, [](Object* o, Array* a) { need(n(o).vertices < 0 || n(o).vertices == int(a->length)), n(o).vertices = int(a->length); });
    for (const char* list : {"set_uv", "set_colors32", "set_boneWeights"}) def(H, list, 1, [](Object* o, Array* a) { need(n(o).vertices == int(a->length)); });
    def(H, "set_triangles", 1, [](Object* o, Array* a) { need(a->length % 3 == 0); for (size_t i = 0; i < a->length; ++i) need(items<unsigned>(a)[i] < unsigned(n(o).vertices)); });
    def(H, "set_bindposes", 1, [](Object* o, Array* a) { alive(o), need(a->length == 19); });
    def(H, "set_bounds_Injected", 1, [](Object* o, float* v) { alive(o), need(v[3] > 0); });
    for (const char* name : {"RecalculateBounds", "RecalculateNormals", "MarkDynamic"}) def(H, name, 0, alive);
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
    def(C, "GetComponentInParent", 2, [](Object* o, Class* type, bool hidden) -> Object* {
        need(hidden);
        for (Object* t = tr(n(o).go); t; t = n(t).parent) if (Object* found = part(n(t).go, type->path)) return found;
        return nullptr;
    });
    def(O, "FindObjectOfType", 1, [](Class* type) -> Object* { for (Object* o : objects) if (o->native && o->cls == type && shown(n(o).go)) return o; return nullptr; });
    def(C, "GetComponentsInChildren", 2, [](Object* o, Class* type, bool) { return find(n(o).go, type); });
    def(T, "SetParent", 2, [](Object* t, Object* parent, bool) { alive(t), attach(t, parent); });
    def(T, "get_parent", 0, [](Object* t) { return n(t).parent; });
    def(T, "Find", 1, [](Object* t, Text* name) { Object* c = child(n(t).go, str(name)); return c ? tr(c) : nullptr; });
    def(T, "get_childCount", 0, [](Object* t) { return int(n(t).children.size()); });
    def(T, "GetChild", 1, [](Object* t, int i) { return n(t).children.at(size_t(i)); });
    def(T, "get_localToWorldMatrix_Injected", 1, [](Object* t, M44* m) { *m = matrix([&](V3 p) { return world(t, p); }); });
    def(T, "get_worldToLocalMatrix_Injected", 1, [](Object* t, M44* m) { *m = matrix([&](V3 p) { return local(t, p); }); });
    def(T, "get_position_Injected", 1, [](Object* t, V3* p) { *p = world(t, {0, 0, 0}); });
    def(T, "get_position", 0, [](Object* t) { return world(t, {0, 0, 0}); });
    def(T, "get_rotation", 0, [](Object* t) { return world_rot(t); });
    def(T, "get_rotation_Injected", 1, [](Object* t, Q* q) { *q = world_rot(t); });
    def(T, "get_localPosition_Injected", 1, [](Object* t, V3* p) { *p = n(t).pos; });
    def(T, "get_localRotation_Injected", 1, [](Object* t, Q* q) { *q = n(t).rot; });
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
    def("UnityEngine.UI.LayoutElement", "set_minWidth", 1, [](Object* o, float width) { alive(o), widths[o] = width; });
    def("UnityEngine.UI.LayoutElement", "get_minWidth", 0, [](Object* o) { return alive(o), widths.count(o) ? widths[o] : 23.f; });
    def("UnityEngine.UI.Button", "Press", 0, [](Object* o) { alive(o), ++pressed; });
    def("UnityEngine.UI.Toggle", "SetIsOnWithoutNotify", 1, [](Object* o, bool on) { n(o).enabled = on; });
    def(W, "set_text", 1, [](Object* o, Text* t) { need(t), n(o).text = str(t); });
    for (const char* name : {"set_enableAutoSizing", "set_enableWordWrapping", "set_overflowMode", "set_alignment", "set_richText"}) def(W, name, 1, [](Object* o, int) { alive(o); });
    for (const char* name : {"set_fontSizeMin", "set_fontSizeMax"}) def(W, name, 1, [](Object* o, float) { alive(o); });
}
static Object *leftScreen, *hookedSetup;
static Object* songsFlow;               // Solo while it is open.
static Object* leftRoot;                // The screen itself.
static void show_left(Object* page) {
    const char* V = "HMUI.ViewController";
    if (leftScreen && leftScreen->native) at<bool>(leftScreen, field(V, "_isActivated")) = false, n(n(leftScreen).go).active = false;
    if ((leftScreen = page)) at<bool>(page, field(V, "_isActivated")) = true, n(n(page).go).active = true;
    if (leftRoot && leftRoot->native) at<Object*>(leftRoot, field("HMUI.Screen", "_rootViewController")) = page;
}
// The game's sliders: a value from 0 to 1 in steps, and words that a class of its own makes of it.
static const char *STEPS = "HMUI.TextSlider", *RANGE = "HMUI.RangeValuesTextSlider";
static void draw_slider(Object* s) { n(at<Object*>(s, field(STEPS, "_valueText"))).text = str(reinterpret_cast<Text* (*)(Object*, float, Method*)>(method(RANGE, "TextForNormalizedValue")->code)(s, at<float>(s, field(STEPS, "_normalizedValue")), nullptr)); }
static void move_slider(Object* s, float to) {
    const int steps = at<int>(s, field(STEPS, "_numberOfSteps"));
    need(to >= 0 && to <= 1);
    if (steps > 1) to = roundf(to * float(steps - 1)) / float(steps - 1);
    if (at<float>(s, field(STEPS, "_normalizedValue")) == to) return;  // As the game does it: then nothing is drawn.
    at<float>(s, field(STEPS, "_normalizedValue")) = to, draw_slider(s);
}
static void make_controls() {
    def(STEPS, "set_numberOfSteps", 1, [](Object* s, int count) { alive(s), need(count > 1), at<int>(s, field(STEPS, "_numberOfSteps")) = count; });
    def(STEPS, "set_normalizedValue", 1, [](Object* s, float to) { alive(s), move_slider(s, to); });
    def(STEPS, "Refresh", 0, [](Object* s) { alive(s), draw_slider(s); });
    def(RANGE, "TextForNormalizedValue", 1, [](Object* s, float) { return alive(s), new_text("the game's"); });
    def(RANGE, "set_interactable", 1, [](Object* s, bool on) { n(s).enabled = on; });
    // The two parts of the page for colors. Without their own Awake(), which runs when they are first shown, they can't take one.
    def("RGBPanelController", "set_color", 1, [](Object* o, Color c) { need(shown(n(o).go)), at<Color>(o, field("RGBPanelController", "_color")) = c; });
    def("HSVPanelController", "set_color", 1, [](Object* o, Color c) { need(shown(n(o).go)), at<Color>(o, field("HSVPanelController", "_hsvColor")) = c; });
    def("HSVPanelController", "get_color", 0, [](Object* o) { return alive(o), at<Color>(o, field("HSVPanelController", "_hsvColor")); });
    def("HMUI.FlowCoordinator", "YoungestChildFlowCoordinatorOrSelf", 0, [](Object* o) { return alive(o), songsFlow ? songsFlow : o; });
    def("GameplaySetupViewController", "DidActivate", 3, [](Object* o, bool, bool, bool) { alive(o); });
    def("UnityEngine.UI.Selectable", "set_interactable", 1, [](Object* o, bool on) { n(o).enabled = on; });
    def("UnityEngine.UI.Image", "set_type", 1, [](Object* o, int) { alive(o); });
}
static void make_game() {
    make_controls();
    const char* LIGHTS = "LightWithIdManager";
    def("HMUI.ViewController", "get_graphicRaycaster", 0, [](Object* o) { return part(n(o).go, "VRUIControls.VRGraphicRaycaster"); });
    def("HMUI.FlowCoordinator", "SetLeftScreenViewController", 2, [](Object* o, Object* page, int) { alive(o), alive(page), at<Object*>(o, field("HMUI.FlowCoordinator", "_leftScreenViewController")) = page, show_left(page); });
    def("SimpleDialogPromptViewController", "Init", 6, [](Object* o, Text* title, Text* message, void* first, void* second, void* third, void*) {
        need(title && message), n(o).text = str(title);
        void* const texts[] = {first, second, third};  // A button without words is hidden.
        for (int i = 0; i < 3; ++i) n(n(items(at<Array*>(o, field(o->cls, "_buttons")))[i]).go).active = texts[i];
    });
    def("VRController", "get_node", 0, [](Object* o) { return at<int>(o, field("VRController", "node")); });
    def("Saber", "get_saberType", 0, [](Object* o) { return at<int>(o, field("Saber", "type")); });
    def("ColorManager", "ColorForSaberType", 1, [](void*, int hand) { return hand ? Color{0, 0, 1, 1} : Color{1, 0, 0, 1}; });
    def("MainCamera", "get_position", 0, [](Object* o) { return world(tr(o), {0, 0, 0}); });
    def("MainCamera", "get_rotation", 0, [](Object* o) { return world_rot(tr(o)); });
    def("SmoothCamera", "Init", 6, [](Object* o, float fov, float, float, bool, V3, V3) { alive(o), need(fov > 0); });
    // These get hooks. The game's own code is only counted, where it doesn't matter for the add-ons.
    def("HMUI.AnimatedSwitchView", "HandleOnValueChanged", 1, [](Object* o, bool) { alive(o); });
    def("MainFlowCoordinator", "TopViewControllerWillChange", 3, [](Object*, Object*, Object*, int) { show_left(nullptr); });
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
    def("TMPro.TMP_Text", "set_color", 1, [](Object* o, Color) { alive(o); });
    def("BeatmapLevel", "GetEnvironmentName", 2, [](Object* level, Object* mode, int) { return need(level), alive(mode), new_text("BigMirrorEnvironment"); });
    def("BeatmapCharacteristicCollection", "GetBeatmapCharacteristicBySerializedName", 1, [](Object*, Text* name) -> Object* { return need(name), nullptr; });
    def("StandardLevelDetailView", "SetContent", 6, [](Object* o, void*, int, void*, int, void*, void*) { alive(o); });
    def("StandardLevelDetailView", "HandleBeatmapCharacteristicSegmentedControlControllerDidSelectBeatmapCharacteristic", 2, [](Object* o, void*, void*) { alive(o); });
    def("HMUI.TextSegmentedControl", "SetTexts", 2, [](Object* o, void*, void*) { alive(o); });
    cls("SaberManager")->nested = {cls("SaberManager/InitData")};
    def("GameplayCoreInstaller", "InstallBindings", 0, [](Object*) {});
    def("SaberManager", "Start", 0, [](Object* o) { alive(o); });
    def("BeatLineManager", "HandleNoteWasSpawned", 1, [](Object*, Object*) {});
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
        set("runtime_invoke", [](Method* m, Object* self, void** with, void** thrown) -> void* {
            need(self && !*thrown);
            if (m->argc == 1) return reinterpret_cast<void* (*)(Object*, void*, Method*)>(m->code)(self, with[0], m);
            return need(m->argc == 3), reinterpret_cast<void* (*)(Object*, int, int, void*, Method*)>(m->code)(self, *static_cast<int*>(with[0]), *static_cast<int*>(with[1]), with[2], m);
        });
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
static bool testDefaults, testPicker, testMapOrder, testSongs;
static const orb_api* mapApi;
static map_mods engineStatus = {MAP_MODS_MARK, 0, nullptr};
static void* originalNote;
static int mapNotes, otherSabers;
static void other_saber(Object*, Object*, Object*, Color, Method*) { ++otherSabers; }  // Of a plugin that is not a mod of OrBeats.
static void mapNote(Object* visuals, Object* controller, Method* m) {
    ++mapNotes;
    reinterpret_cast<void (*)(Object*, Object*, Method*)>(originalNote)(visuals, controller, m);
}
static orb_mod mapTest = {ORB_MOD_MARK, "map-test", "Map test", "1", [] {
    // Simulate the map engine's original-code check and its shared note entry.
    if (memcmp(method("ColorNoteVisuals", "HandleNoteControllerDidInit")->code, "\x55\x48", 2)) return false;
    if (!mapApi->hook("ColorNoteVisuals", "HandleNoteControllerDidInit", 1, reinterpret_cast<void*>(mapNote), &originalNote)) return false;
    engineStatus.works = MAP_CHROMA;
    return true;
}, &mapApi, {}};
ORB_CHOICE(resolution, "Preset / resolution", 0, "Custom 100%", "Custom 90%", "Custom 80%", "Custom 70%", "Custom 60%", "Custom 110%", "Custom 120%", "Game default", "Balanced", "Performance")
static const orb_api* perfApi;
static orb_mod perf = {ORB_MOD_MARK, "performance", "Performance", "1.1.0", [] { return true; }, &perfApi, {&resolution}};
static orb_mod extra[12];
static const orb_api* sampleApi;
ORB_SWITCH(enabled, "Enabled", true)
ORB_CHOICE(scale, "Scale", 1, "Small", "Medium", "Large")
static orb_mod sample = {ORB_MOD_MARK, "sample", "Sample", "1", [] { return true; }, &sampleApi, {&enabled, &scale}};
// One with every kind of option, and more of them than fit on a page.
static bool testControls;
static const orb_api* controlsApi;
ORB_NUMBER(size, "Size", 100, 50, 200, 5, 0, "%")
ORB_NUMBER(shift, "Shift", 0, -200, 200, 5, 1, " cm")
ORB_COLOR(paint, "Paint", 0xFF8800)
ORB_CHOICE(speed, "Speed", 2, "one", "two", "three", "four", "five", "six", "seven", "eight", "nine")
ORB_CHOICE(shape, "Shape", 0, "Box", "Round")
ORB_SWITCH(s1, "First", true)
ORB_SWITCH(s2, "Second", false)
ORB_SWITCH(s3, "Third", false)
ORB_SWITCH(s4, "Fourth", true)
ORB_NUMBER(last, "Last", 1, 1, 3, 1, 3, "")
static orb_option* const moreControls[] = {&s3, &s4, &last.option, nullptr};  // ORB_MORE.
static orb_mod controls = {ORB_MOD_MARK, "controls", "Controls", "1", [] { return true; }, &controlsApi, {&size.option, &shift.option, &paint, &speed, &shape, &s1, &s2}};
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
OrbisPthread scePthreadSelf() { return pthread_self(); }
int32_t sceKernelIsStack(void*, void**, void**) { return -1; }
int sceKernelGetModuleList(OrbisKernelModule* out, size_t, size_t* count) { return out[0] = 1, out[1] = 100, *count = 2, 0; }
int sceKernelGetModuleInfo(OrbisKernelModule module, OrbisKernelModuleInfo* info) { return strcpy(info->name, module == 100 ? "Il2CppUserAssemblies.prx" : "eboot.bin"), info->segmentInfo[0] = {engine, uint32_t(ENGINE), 5}, 0; }
int sceKernelDlsym(OrbisKernelModule module, const char* name, void** out) {
    if (testMapOrder && module == 104) {
        if (!strcmp(name, ORB_MOD_SYMBOL)) return *out = &mapTest, 0;
        if (!strcmp(name, MAP_MODS_SYMBOL)) return *out = &engineStatus, 0;
    }
    if (testPicker && !strcmp(name, ORB_MOD_SYMBOL)) {
        if (module == 104) return *out = &perf, 0;
        if (module >= 105 && module < 117) return *out = &extra[module - 105], 0;
    }
    if (testControls && module == 104) {
        if (!strcmp(name, ORB_MOD_SYMBOL)) return *out = &controls, 0;
        if (!strcmp(name, ORB_MORE_SYMBOL)) return *out = const_cast<orb_option**>(moreControls), 0;
    }
    if (testDefaults && module == 104 && !strcmp(name, ORB_MOD_SYMBOL)) return *out = &sample, 0;
    if (module >= 101 && module <= 103) {  // The mods, each a module of its own.
        if (!strcmp(name, "orbeats_mod_v1")) return *out = const_cast<orb_mod*>(module == 101 ? &mod_replays_orbeats_mod_v1 : module == 102 ? &mod_tv_camera_orbeats_mod_v1 : &mod_leaderboards_orbeats_mod_v1), 0;
        if (!strcmp(name, ORB_MORE_SYMBOL) && module <= 102) return *out = const_cast<orb_option**>(module == 101 ? mod_replays_orbeats_more_v1 : mod_tv_camera_orbeats_more_v1), 0;
        if (module == 102 && !strcmp(name, ORB_DEFAULTS_SYMBOL)) return *out = const_cast<void (**)()>(&mod_tv_camera_orbeats_defaults_v1), 0;
        return module == 102 && !strcmp(name, "bsmod_settings_v3") ? *out = mod_tv_camera_bsmod_settings_v3, 0 : -1;
    }
    if (module == 118 && !strcmp(name, ORB_MOD_SYMBOL)) return *out = const_cast<orb_mod*>(&mod_settings_orbeats_mod_v1), 0;
    if (module == 119) {  // Loaded last, but it asks to be started early.
        if (!strcmp(name, ORB_MOD_SYMBOL)) return *out = const_cast<orb_mod*>(&mod_models_orbeats_mod_v1), 0;
        if (!strcmp(name, "bsmod_settings_v3")) return *out = mod_models_bsmod_settings_v3, 0;
        if (!strcmp(name, ORB_DEFAULTS_SYMBOL)) return *out = const_cast<void (**)()>(&mod_models_orbeats_defaults_v1), 0;
        if (!strcmp(name, ORB_ORDER_SYMBOL)) return *out = const_cast<int*>(&mod_models_orbeats_order_v1), 0;
    }
    if (testSongs && module == 120 && !strcmp(name, ORB_MOD_SYMBOL)) return *out = const_cast<orb_mod*>(&mod_songs_orbeats_mod_v1), 0;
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
struct Menu { Object *root, *flow, *mainView, *lights, *camera, *view, *hand[2], *solo, *setup, *input; } menu;
static int number;  // Of the level whose page is open.
static bool turning = false;  // The next song is a 360 degree one.
static void set_key(void* at_, int level) {
    static Object* characteristic = nullptr;
    if (!characteristic) characteristic = born(new_object(cls("BeatmapCharacteristicSO")), "Standard"), at<Text*>(characteristic, field("BeatmapCharacteristicSO", "_serializedName")) = new_text("Standard");
    at<bool>(characteristic, field("BeatmapCharacteristicSO", "_containsRotationEvents")) = turning;
    at<Object*>(at_, 0) = characteristic, at<int>(at_, 8) = 3, at<Text*>(at_, 0x10) = new_text("custom/level_" + std::to_string(level));
}
static void open_level(int level) { number = level, set_key(&at<char>(menu.view, field(VIEW, "<beatmapKey>k__BackingField")), level), call(VIEW, "RefreshContent", menu.view); }
static void make_menu() {
    menu.root = make("Menu");
    Object *env = make("MenuEnvironmentManager", menu.root), *own = make("DefaultMenuEnvironment", env);
    add(env, "MenuEnvironmentManager");
    for (const char* name : {"BasicMenuGround", "MenuFogRing", "Notes", "PileOfNotes", "Hidden", "Logo"}) n(make(name, own)).active = strcmp(name, "Hidden") != 0;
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
    at<Object*>(menu.flow, field("MainFlowCoordinator", "_avatarSystemCollection")) = avatars();
    at<Object*>(menu.flow, field("MainFlowCoordinator", "_mainMenuViewController")) = menu.mainView = add(make("MainMenu", screens), "MainMenuViewController");
    // Two rows of the game's settings.
    Object *row = make("AntialiasingLevel", screens), *name = make("NameText", row), *picker = make("Picker", row), *step = add(picker, "StepValuePicker");
    add(row, "NamedIntListSettingsController"), add(name, TMP), add(name, "BGLib.Polyglot.LocalizedTextMeshProUGUI");
    at<Object*>(step, field("StepValuePicker", "_decButton")) = button(picker, "Dec", "<");
    at<Object*>(step, field("StepValuePicker", "_incButton")) = button(picker, "Inc", ">");
    at<Object*>(step, field("StepValuePicker", "_valueText")) = add(make("Value", picker), TMP);
    Object *line = make("EnableFPSCounterSetting", screens), *title = make("NameText", line), *view = make("Switch", line);
    add(title, TMP), add(title, "BGLib.Polyglot.LocalizedTextMeshProUGUI"), add(view, "HMUI.AnimatedSwitchView"), add(view, "HMUI.ToggleWithCallbacks");
    // A slider, as in the settings for the sabers, and the page left of the songs with the one for colors.
    Object *angle = make("Slider", make("RotationX", screens)), *slider = add(angle, "HMUI.CustomFormatRangeValuesSlider");
    at<Object*>(slider, field(STEPS, "_valueText")) = add(make("Value", angle), TMP), at<int>(slider, field(STEPS, "_numberOfSteps")) = 37;
    at<float>(slider, field(STEPS, "_normalizedValue")) = 0.5f, n(at<Object*>(slider, field(STEPS, "_valueText"))).text = "0.0", n(slider).enabled = false;
    Object* setup = make("GameplaySetup", screens);
    menu.setup = add(setup, "GameplaySetupViewController");
    make("Tabs", setup), make("Modifiers", setup);
    Object *colors = make("Colors", setup), *edit = add(make("EditColorScheme", colors), "EditColorSchemeController");
    at<Object*>(edit, field(edit->cls, "_rgbPanelController")) = add(make("RGB", n(edit).go), "RGBPanelController");
    at<Object*>(edit, field(edit->cls, "_hsvPanelController")) = add(make("HSV", n(edit).go), "HSVPanelController");
    n(colors).active = false;
    menu.solo = add(make("Solo", menu.root), "SoloFreePlayFlowCoordinator"), songsFlow = nullptr;
    menu.input = add(make("Input", menu.root), "VRUIControls.VRInputModule");
    Object* system = add(make("ScreenSystem", menu.root), "HMUI.ScreenSystem");
    at<Object*>(system, field(system->cls, "_leftScreen")) = leftRoot = add(make("LeftScreen", menu.root), "HMUI.Screen");
    at<Object*>(menu.flow, field("HMUI.FlowCoordinator", "_screenSystem")) = system;
    // The page of a song.
    Object* page = make("LevelDetail", screens);
    menu.view = add(page, VIEW);
    at<Object*>(menu.view, field(VIEW, "_actionButton")) = button(page, "ActionButton", "PLAY");
    at<Object*>(menu.view, field(VIEW, "_practiceButton")) = button(page, "PracticeButton", "PRACTICE");
    at<Object*>(menu.view, field(VIEW, "_favoriteToggle")) = add(make("Favorite", page), "UnityEngine.UI.Toggle");
    Object *bar = make("LevelBar", page), *author = make("Author", bar);
    at<Object*>(at<Object*>(menu.view, field(VIEW, "_levelBar")) = add(bar, "LevelBar"), field("LevelBar", "_authorNameText")) = add(author, TMP);
    at<Object*>(menu.view, field(VIEW, "_beatmapLevel")) = new_object(cls("BeatmapLevel"));
    leftScreen = nullptr;
    call("SmoothCameraController", "Start", menu.camera);
    call("MainFlowCoordinator", "DidActivate", menu.flow, true, true, false);
    show_left(at<Object*>(menu.flow, field("HMUI.FlowCoordinator", "_providedLeftScreenViewController")));
}

#include "leaderboard_game.h"

#include "notes_game.h"

// ---- A song ----
struct Song { Object *root, *lights, *clock, *manager, *saber[2], *model[2], *player, *camera, *setup, *results; } song;
static V3 swing(int hand, float t) { return {(hand ? 0.3f : -0.3f) + 0.2f * sinf(t * 9), 1.1f + 0.3f * cosf(t * 7), 0.5f}; }
static float songTime() { return at<float>(song.clock, field(ATSC, "_songTime")); }
static bool inRoom = false;  // The next song is played with another player, who has sabers and lights too.
static Object *otherLights, *otherSaber[2], *otherModel[2];
static Object* saber_model(int hand, Object* saber) {
    Object *model = make("SaberModel"), *basic = make("BasicSaber", model), *handle = add(make("SaberHandle", basic), "UnityEngine.MeshRenderer");
    n(handle).material = born(new_object(cls("UnityEngine.Material")), "handle");
    for (const char* name : {"FakeGlow0", "FakeGlow1"}) make(name, model);
    Object *c = add(model, "SaberModelController"), *trail = add(model, "SaberTrail");
    at<Object*>(c, field("SaberModelController", "_colorManager")) = new_object(cls("ColorManager"));
    at<Object*>(c, field("SaberModelController", "_saberTrail")) = trail;
    at<int>(saber, field("Saber", "type")) = hand;
    call("SaberModelController", "Init", c, tr(saber), saber, Color{1, 1, 1, 1});
    return c;
}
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
    if (inRoom) add(make("PlayersManager", song.root), "MultiplayerPlayersManager");
    Object *env = make(inRoom ? "MultiplayerArena" : "Environment", song.root), *origin = make("Origin", song.root);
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
        at<Object*>(song.manager, field("SaberManager", hand ? "_rightSaber" : "_leftSaber")) = song.saber[hand];
        song.model[hand] = saber_model(hand, song.saber[hand]);
    }
    if (inRoom) {  // Later than the player's own.
        Object* other = make("ConnectedPlayer", song.root);
        add(other, "MultiplayerConnectedPlayerFacade"), add(other, "PlayerTransforms"), n(tr(other)).pos = {0, 0, 12};
        otherLights = lights_in(make("Construction", other));
        for (int hand = 0; hand < 2; ++hand) otherSaber[hand] = add(make("OtherSaber", other), "Saber"), otherModel[hand] = saber_model(hand, otherSaber[hand]);
    }
    make_notes(song.root);
    song.camera = smooth_camera(origin, "MainCamera");
    call(ATSC, "Start", song.clock);
    call("SmoothCameraController", "Start", song.camera);
    call(ATSC, "StartSong", song.clock, 0.f);
    song.results = nullptr;
}
static void frame_done() {
    ++frame, now += 16667, avatar_loads();
    for (auto list = std::move(dying); Object* o : list) destroy(o);
    dying.clear();
}
static void smooth_frame() {  // Unity calls it for every camera that is switched on.
    for (auto all = objects; Object* o : all)
        if (o->native && o->cls->path == "SmoothCamera" && n(o).enabled && shown(n(o).go)) call("SmoothCamera", "LateUpdate", o);
}
static bool inSong = false;
static V3 carriedTo{0, 0, 0};  // Where a map has moved the player.
static void song_frame(bool paused = false) {
    if (!paused) at<float>(song.clock, field(ATSC, "_songTime")) += delta;
    at<int>(song.clock, field(ATSC, "_state")) = paused;
    auto from = [](V3 p) { return V3{p.x + carriedTo.x, p.y + carriedTo.y, p.z + carriedTo.z}; };
    for (int hand = 0; hand < 2; ++hand) place(tr(song.saber[hand]), from(swing(hand, songTime())), {0, sinf(songTime()), 0, cosf(songTime())});  // The controllers.
    at<V3>(song.player, field("PlayerTransforms", "_headWorldPos")) = from({0.1f * sinf(songTime()), 1.7f, 0});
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
    if (inRoom) call("LightWithIdManager", "SetColorForId", otherLights, frame % 7, Color{0.5f, 0.1f, 1, 1}), call("LightWithIdManager", "LateUpdate", otherLights);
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
    call("VRUIControls.VRInputModule", "Process", menu.input);
    smooth_frame(), frame_done();
}

// ---- The Mods page, as the player sees it ----
static std::vector<Object*> page_buttons() {  // Those that can be pointed at.
    std::vector<Object*> all;
    Array* found = find(n(leftScreen).go, cls(BUTTON));
    for (size_t i = 0; i < found->length; ++i) if (shown(n(items(found)[i]).go)) all.push_back(items(found)[i]);
    return all;
}
static void press(Object* b) { need(b && shown(n(b).go)), call(BUTTON, "OnPointerClick", b, (void*)nullptr); }
static string label(Object* go) { Array* words = find(go, cls(TMP)); return words->length ? n(items(words)[0]).text : ""; }
static void open_mod(const string& title) {
    for (Object* t : n(tr(leftScreen)).children)
        if (Object* b = part(n(t).go, BUTTON); b && label(n(t).go) == title) { press(b), need(!n(leftScreen).text.rfind(title == "Back" ? "MODS" : title, 0)); return; }  // "Custom Models   1 / 2"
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
static float row_width() {  // Of Play, Practice and Replay, without the gaps.
    float all = 0;
    for (Object* t : n(tr(menu.view)).children)
        if (Object *go = n(t).go, *room = part(go, "UnityEngine.UI.LayoutElement"); n(go).active && room && part(go, BUTTON) && (label(go) == "PLAY" || label(go) == "PRACTICE" || label(go) == "REPLAY")) all += widths.count(room) ? widths[room] : 23;
    return all * n(tr(menu.view)).scale.x;
}
static float apart(V3 a, V3 b) { return fabsf(a.x - b.x) + fabsf(a.y - b.y) + fabsf(a.z - b.z); }
static void say(const char* line) { logText += line, logText += "\n"; }

static Object* reset_button() {
    for (Object* t : n(tr(leftScreen)).children)
        if (Object* go = n(t).go; n(go).active && part(go, BUTTON) && label(go) == "Reset to defaults") return part(go, BUTTON);
    return nullptr;
}
static string displayed(const string& name) {
    Object* picker = part(child(row(name), "Picker"), "StepValuePicker");
    return n(at<Object*>(picker, field("StepValuePicker", "_valueText"))).text;
}
static Object* slider(const string& name) { return part(child(row(name), "Slider(Clone)"), "HMUI.CustomFormatRangeValuesSlider"); }
static string words(const string& name) { return n(at<Object*>(slider(name), field(STEPS, "_valueText"))).text; }
static bool on_page(const string& name) {
    for (Object* t : n(tr(leftScreen)).children) if (Object* go = n(t).go; n(go).active && child(go, "NameText") && label(child(go, "NameText")) == name) return true;
    return false;
}
static void click(const string& title) {
    for (Object* b : page_buttons()) if (label(n(b).go) == title) return press(b);
    need(!"a button with these words");
}
static void controls_test() {
    auto frames = [](int count) { while (count--) menu_frame(); };
    auto saved = [] { return chosen("mod-controls.txt"); };
    // What was chosen before, also for the options after the seventh one. A value that doesn't exist leaves the default.
    need(size.option.now == 30 && shift.option.now == 0 && paint.now == 0x102030 && speed.now == 2 && !s4.now && last.option.now == 2);
    need(orb_number(&size) == 200 && orb_number(&shift) == -20 && fabsf(orb_number(&last) - 0.003f) < 1e-6f && fabsf(orb_part(&paint, 2) - 48 / 255.f) < 1e-6f);
    const string before = saved();
    open_mod("Custom Models"), open_mod("Back");
    click("Controls"), need(n(leftScreen).text == "Controls   1 / 2" && on_page("Size") && on_page("Third") && !on_page("Fourth"));
    need(words("Size") == "200%" && words("Shift") == "-20.0 cm" && words("Speed") == "three" && displayed("Shape") == "Box" && n(slider("Size")).enabled);
    // A slider counts at once, and is saved when the hand is still.
    move_slider(slider("Size"), 0.1f), need(words("Size") == "65%");
    frames(1), need(size.option.now == 3 && saved() == before);
    move_slider(slider("Shift"), 0.4875f), frames(1), need(words("Shift") == "-0.5 cm" && saved() == before);
    frames(60), need(saved().find("size 3\nshift 39\n") == 0);
    move_slider(slider("Speed"), 1), frames(1), need(words("Speed") == "nine" && speed.now == 8);
    need(step("Shape") == "Round" && saved().find("speed 8\nshape 1\n") != string::npos);  // Another row does not lose it.
    // The other options, and back.
    click("More options"), need(n(leftScreen).text == "Controls   2 / 2" && on_page("Fourth") && !on_page("Size") && words("Last") == "0.003");
    need(flip("Fourth")), move_slider(slider("Last"), 0), click("More options"), need(on_page("Size") && !on_page("Last"));
    frames(1), need(saved().find("s4 1\n") != string::npos);
    // A color: both parts follow each other, Cancel takes it back and OK keeps it.
    auto rgb = [] { return part(below(n(leftScreen).go, "RGB(Clone)"), "RGBPanelController"); };
    auto hsv = [] { return part(below(n(leftScreen).go, "HSV(Clone)"), "HSVPanelController"); };
    auto red = [&] { return at<Color>(rgb(), field("RGBPanelController", "_color")).r; };
    const string kept = saved();
    click("Change"), need(n(leftScreen).text == "Paint" && !on_page("Size") && shown(n(rgb()).go) && fabsf(red() - 16 / 255.f) < 1e-6f && page_buttons().size() == 2);
    at<Color>(rgb(), field("RGBPanelController", "_color")) = {1, 0.5f, 0, 1}, frames(1);
    need(paint.now == 0xFF8000 && at<Color>(hsv(), field("HSVPanelController", "_hsvColor")).r == 1 && saved() == kept);
    at<Color>(hsv(), field("HSVPanelController", "_hsvColor")) = {0, 0, 1, 1}, frames(1), need(paint.now == 0x0000FF && red() == 0);
    click("Cancel"), need(paint.now == 0x102030 && saved() == kept && n(leftScreen).text == "Controls   1 / 2" && on_page("Paint") && !shown(n(rgb()).go));
    click("Change"), at<Color>(rgb(), field("RGBPanelController", "_color")) = {0, 1, 0, 1}, frames(1), click("OK");
    need(paint.now == 0x00FF00 && saved().find("paint 65280\n") != string::npos);
    Object* sample = nullptr;
    for (Object* c : n(below(row("Paint"), "Color")).parts) if (c->cls->path == "HMUI.ImageView") sample = c;
    need(sample && n(sample).color.g == 1 && n(sample).color.r == 0);
    click("Change"), at<Color>(rgb(), field("RGBPanelController", "_color")) = {1, 1, 1, 1}, frames(1);
    destroy(menu.root), make_menu(), frames(2);  // The game makes new menus meanwhile.
    need(n(leftScreen).text == "MODS"), click("Controls"), need(words("Size") == "65%");
    click("Reset to defaults"), need(words("Size") == "100%" && words("Shift") == "0.0 cm" && paint.now == 0xFF8800 && last.option.now == 0);

    // Beside the songs. The game's own parts move down together, once.
    auto open_songs = [] {
        const bool first = !child(n(menu.setup).go, "GameSettings");
        songsFlow = menu.solo, call("MainFlowCoordinator", "TopViewControllerWillChange", menu.flow, menu.mainView, (void*)nullptr, 0);
        at<Object*>(menu.solo, field("HMUI.FlowCoordinator", "_leftScreenViewController")) = menu.setup, show_left(menu.setup);
        call("GameplaySetupViewController", "DidActivate", menu.setup, first, true, false);
    };
    auto close_songs = [] {
        songsFlow = nullptr, show_left(nullptr);
        call("MainFlowCoordinator", "TopViewControllerWillChange", menu.flow, (void*)nullptr, menu.mainView, 0);
    };
    Object* page = leftScreen;
    open_songs(), frames(3);
    Object* moved = child(n(menu.setup).go, "GameSettings");
    need(leftScreen == menu.setup && moved && n(tr(moved)).children.size() == 3 && n(tr(menu.setup)).children.size() == 2 && child(moved, "Tabs") && !n(child(moved, "Colors")).active);
    click("Mods"), frames(3), need(leftScreen != menu.setup && leftScreen != page && n(leftScreen).text == "MODS");
    click("Controls"), need(words("Size") == "100%"), move_slider(slider("Size"), 0), frames(1), need(size.option.now == 0);
    click("Back"), need(saved().find("size 0\n") == 0 && n(leftScreen).text == "MODS"), click("Back"), frames(3);
    need(leftScreen == menu.setup && n(n(menu.setup).go).active);
    click("Mods"), click("Controls"), close_songs(), frames(3), need(leftScreen == page);
    if (n(leftScreen).text == "MODS") click("Controls");
    need(words("Size") == "50%");  // The other page was changed meanwhile.
    open_songs(), frames(3), need(leftScreen == menu.setup && n(tr(menu.setup)).children.size() == 2);
    Object* there = nullptr;  // The game has forgotten to hide our page: it goes a moment later.
    for (Object* o : objects) if (o->native && o->cls->path == PROMPT && o != page && n(o).text == "Controls   1 / 2") there = o;
    need(there), n(n(there).go).active = true, frames(200), need(!n(n(there).go).active);
    click("Mods"), need(leftScreen == there && n(leftScreen).text == "Controls   1 / 2"), click("Back"), click("Back");
    // Something else shows this page: then the button does nothing.
    at<Object*>(menu.solo, field("HMUI.FlowCoordinator", "_leftScreenViewController")) = nullptr;
    click("Mods"), need(leftScreen == menu.setup);
    close_songs();
}
static void picker_test() {
    need(n(leftScreen).text == "MODS   1 / 2");
    click("Next"), click("zz11"), click("Back"), need(n(leftScreen).text == "MODS   2 / 2");
    click("Previous"), click("Performance"), click("Preset: Balanced ▼"), click("Custom");
    need(displayed("Resolution") == "90%" && step("Resolution") == "80%");
    click("Preset: Custom ▼"), click("Performance"), need(resolution.now == 9);
    for (Object* t : n(tr(leftScreen)).children)
        if (Object* go = n(t).go; child(go, "NameText") && label(child(go, "NameText")) == "Resolution") need(!n(go).active);
    click("Preset: Performance ▼"), click("Custom"), need(resolution.now == 2);
    press(reset_button()), need(displayed("Resolution") == "100%");
}
static void defaults() {
    need(!reset_button());
    // Rows of its own and options: one page, two files.
    open_mod("TV Camera"), need(reset_button() && step("TV in the menu") != "First person");
    move_slider(slider("Third person: height"), 20 / 60.f), need(words("Third person: height") == "2.0 m"), menu_frame(), open_mod("Back"), open_mod("TV Camera");  // Leaving the page saves it.
    need(chosen("mod-tv-camera-options.txt").find("height 20\n") != string::npos && chosen("mod-tv-camera.txt").find("height") == string::npos);
    press(reset_button()), need(displayed("TV in the menu") == "First person" && words("Third person: height") == "1.9 m"), open_mod("Back");
    open_mod("Sample"), need(reset_button() && !enabled.now && displayed("Scale") == "Large");
    press(reset_button());
    need(enabled.now && scale.now == 1 && displayed("Scale") == "Medium" && n(part(child(row("Enabled"), "Switch"), "HMUI.ToggleWithCallbacks")).enabled);
    need(!flip("Enabled") && step("Scale", -1) == "Small");
    press(reset_button()), need(chosen("mod-sample.txt") == "enabled 1\nscale 1\n"), open_mod("Back");
    open_mod("Custom Models"), need(displayed("Sabers") == "test-fx" && displayed("Character") == "test-body");
    need(step("Notes") == "test-notes");
    need(step("Note & saber colours", -1) == "Soft" && chosen("notes.txt") == "test-notes\nSoft\n");
    need(step("Note & saber colours", -1) == "Low bloom" && chosen("notes.txt") == "test-notes\nLow bloom\n");
    need(step("Note & saber colours", 1) == "Soft");
    press(reset_button());
    need(displayed("Notes") == "Default" && chosen("notes.txt") == "\n\n");
    need(displayed("Sabers") == "Default" && displayed("Character") == "Default" && displayed("Stage in the menu") == "As in songs");
    need(chosen("models.txt") == "\n\n" && chosen("stages.txt") == "\n\n" && chosen("character.txt") == "\n\n");
    open_mod("Back");
    need(!reset_button());
    destroy(menu.root), make_menu(), open_mod("Sample");  // Rebuilding the page must not recapture the defaults.
    need(step("Scale") == "Large"), press(reset_button()), need(displayed("Scale") == "Medium");
}
static void choices() {
    for (const auto& [mod, row] : {std::pair{"Custom Models", "Sabers"}, {"Custom Models", "Stage in songs"}, {"Custom Models", "Stage in the menu"}, {"TV Camera", "TV in the menu"},
                                   {"TV Camera", "TV in songs"}, {"Replays", "Watch replays in"}}) {
        open_mod(mod), printf("%s: %s\n", row, displayed(row).c_str()), step(row);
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
static Object* menu_part(const char* name) { return child(child(child(menu.root, "MenuEnvironmentManager"), "DefaultMenuEnvironment"), name); }
// As CustomPlatforms does it, the notes make room for a stage, and the sign stays.
static bool menu_has_stage() {
    const bool there = below(child(child(menu.root, "MenuEnvironmentManager"), "DefaultMenuEnvironment"), "CustomModel");
    need(n(menu_part("Logo")).active && !n(menu_part("Hidden")).active && n(menu_part("Notes")).active == !there && n(menu_part("PileOfNotes")).active == !there);
    return there;
}
// A stage that asks for the game's own dark material in its first one.
static string dark(string data) {
    auto number = [&](size_t at) { uint32_t v; return memcpy(&v, &data[at], 4), v; };
    size_t at = 156;
    for (uint32_t i = number(12); i--;) at += 4 + (number(at) + 3 & ~3u);
    data[at + 11] |= 1;
    return data;
}
// The same with a wide floor of that material, which does not move.
static string dark_floor(string data) {
    data = dark(data);
    auto number = [&](size_t at) { uint32_t v; return memcpy(&v, &data[at], 4), v; };
    size_t at = 156;
    for (uint32_t i = number(12); i--;) at += 4 + (number(at) + 3 & ~3u);
    at += 36 * number(16);
    const size_t first = at;
    for (uint32_t i = number(20); i--;) at += 16 + 24 * number(at + 8) + 4 * number(at + 12);
    const uint32_t none = 0xffffffff, zero = 0;
    const float corner[9] = {-30, 0, -30, 30, 0, 30, 30, 0.5f, -30};
    memcpy(&data[first + 4], &zero, 4), memset(&data[first + 16], 0, 12 * number(first + 8)), memcpy(&data[first + 16], corner, sizeof(corner));
    memcpy(&data[at + 4 + 12 + 48], &none, 4);  // No effects, the numbers of parts, two moving parts.
    return data;
}
// As on PC: one stage for songs, one for the menu, one for songs that turn, and maps that ask for one.
static void stages() {
    const string folder = "/data/orbeats/models/stages/", list = "/data/orbeats/songs/stages.txt";
    write(folder + "wide.bsm", dark(file(folder + "test.bsm"))), write(folder + "asked.bsm", file(folder + "test.bsm"));
    mkdir((root + "/data/orbeats/songs").c_str(), 0777);
    open_mod("Custom Models");
    need(step("Stage in songs", -1) == "wide" && stage_of_song(1) == "wide" && menu_has_stage());
    int own = 0;
    for (Object* o : objects) own += o->native && n(o).material && n(o).material->native && n(n(o).material).name == "copy of DarkEnvironmentSimple";
    need(own > 0);
    need(!n(menu_part("BasicMenuGround")).active && !n(menu_part("MenuFogRing")).active);
    need(step("Stage in the menu") == "(Default)" && stage_of_song(1) == "wide" && !menu_has_stage());
    need(n(menu_part("BasicMenuGround")).active && n(menu_part("MenuFogRing")).active);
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

    // A wide floor of the game's material stands on the game's own floor, whose glow stays.
    write(folder + "floor.bsm", dark_floor(file(folder + "test.bsm")));
    open_mod("Custom Models");
    need(step("Stage in songs") == "(Random)" && step("Stage in songs") == "floor" && stage_of_song(1) == "floor" && menu_has_stage());
    need(n(menu_part("BasicMenuGround")).active && n(menu_part("MenuFogRing")).active);
    need(n(tr(child(child(child(menu.root, "MenuEnvironmentManager"), "DefaultMenuEnvironment"), "CustomModel"))).pos.y == -0.05f);
    need(step("Stage in songs") == "test" && stage_of_song(1) == "test" && menu_has_stage() && !n(menu_part("MenuFogRing")).active);
    need(step("Stage in songs", -1) == "floor" && step("Stage in songs", -1) == "(Random)" && step("Stage in songs", -1) == "Default" && stage_of_song(1).empty() && !menu_has_stage());
    need(n(menu_part("BasicMenuGround")).active && n(menu_part("MenuFogRing")).active);
    unlink((root + folder + "floor.bsm").c_str());
    open_mod("Back");
}

// Without a character of the player's own, the game's avatar is there: loaded by the game, dressed as in its editor, with the head hidden from the headset.
static void own_avatar() {
    auto named = [](const string& name) { return std::count_if(objects.begin(), objects.end(), [&](Object* o) { return o->native && n(o).go == o && n(o).name == name; }); };
    auto it = []() -> Object* { for (Object* o : objects) if (o->native && n(o).name == "CustomCharacter") return child(o, "BeatAvatar"); return nullptr; };
    auto frames = [](int count) { while (count--) menu_frame(); };
    auto leave = [] { for (auto all = objects; Object* o : all) if (o->native && n(o).name == "CustomCharacter") destroy(o); };  // The scene goes, with what was made in it.
    open_mod("Custom Models"), need(step("Character") == "(None)"), frames(10), need(!it() && !named("BeatAvatar"));
    int asked = avatar.asked, worn = avatar.worn;
    need(step("Character", -1) == "Default"), frames(2), need(!it()), frames(10);
    need(it() && named("BeatAvatar") == 1 && avatar.asked == asked + 1 && avatar.worn == worn + 1 && apart(avatar.head, n(tr(n(menu.camera).go)).pos) < 5);
    need(n(child(it(), "Head")).layer == 3 && n(child(it(), "Body")).layer == 3);
    need(flip("See your body")), frames(10);
    need(it() && named("BeatAvatar") == 1 && n(child(it(), "Head")).layer == 3 && n(child(child(it(), "Head"), "Glasses")).layer == 3 && n(child(it(), "Body")).layer == 10 && n(child(it(), "LeftHand")).layer == 10);
    worn = avatar.worn, at<Object*>(avatar.data, 0x30) = reinterpret_cast<Object*>(new_text("other")), frames(5), need(avatar.worn == worn + 1);
    need(!flip("See your body"));
    // Another choice while it still loads: it does not stay behind.
    frames(1), need(avatar.task && step("Character") == "(None)"), frames(10), need(!it() && !named("BeatAvatar") && !named("CustomCharacter"));
    need(step("Character", -1) == "Default"), frames(1), need(avatar.task && !flip("See your body") == false), frames(10), need(it() && named("BeatAvatar") == 1 && !flip("See your body"));
    open_mod("Back");
    // In a song it is made again and follows the head of the player there.
    leave(), asked = avatar.asked, start_song(1);
    for (int i = 0; i < 20; ++i) song_frame();
    need(it() && avatar.asked == asked + 1 && fabsf(avatar.head.y - 1.7f) < 0.01f);
    leave(), end_song(0), frames(10), need(it() && named("BeatAvatar") == 1);
    start_song(1);
    // Only one controller is on: the character is there all the same, and the other hand rests beside it.
    end_song(0), leave(), n(n(menu.hand[0]).go).active = false, frames(15);
    need(it() && named("BeatAvatar") == 1 && logText.find("no left controller, that hand rests") != string::npos);
    // And it follows the head in every frame, not only when the other one is looked for.
    V3& seen = n(tr(n(mainCamera).go)).pos;  // The headset.
    const float stood = seen.x;
    int moved = 0;
    for (int i = 0; i < 90; ++i) {
        const float before = avatar.head.x;
        seen.x += 0.002f, menu_frame(), moved += avatar.head.x > before;
    }
    if (moved < 88) fprintf(stderr, "the character moved in %d of 90 frames, head %.3f, headset %.3f\n", moved, avatar.head.x, seen.x);
    need(moved >= 88), seen.x = stood;
    n(n(menu.hand[0]).go).active = true, frames(5), need(it());
    // A load that never ends is asked for again, and what still comes of it later is thrown away.
    start_song(1), end_song(0), leave(), frames(2), need(avatar.task);
    Object* stuck = avatar.task;
    avatar.task = nullptr, asked = avatar.asked, frames(560), need(!it() && avatar.asked == asked);
    frames(80), need(it() && named("BeatAvatar") == 1 && avatar.asked == asked + 1);
    at<Object*>(stuck, field(stuck->cls, "m_result")) = new_avatar(), at<int>(stuck, field(stuck->cls, "m_stateFlags")) |= 0x1000000;
    need(named("BeatAvatar") == 2), frames(3), need(it() && named("BeatAvatar") == 1);
    // The game can't load it: asked once for each scene, and nothing else happens.
    leave(), avatar.fails = true, asked = avatar.asked, start_song(1);
    for (int i = 0; i < 40; ++i) song_frame();
    need(!it() && avatar.asked == asked + 1 && logText.find("no avatar: the game could not load it") != string::npos);
    end_song(0), frames(20), need(avatar.asked == asked + 2 && !it()), avatar.fails = false;
    open_mod("Custom Models"), open_mod("Back");
}

// A map that has carried the player far away and high up: the character stands there on its own feet, and the TV camera looks on from there.
static void carried() {
    open_mod("Custom Models");
    for (int i = 0; i < 9 && step("Character") != "test-body"; ++i) {}
    open_mod("Back"), open_mod("TV Camera");
    for (int i = 0; i < 9 && step("TV in songs") != "Third person"; ++i) {}
    open_mod("Back"), start_song(1);
    carriedTo = {100, 50, 800};
    n(tr(make("NoodlePlayerTrackRoot", song.root))).pos = carriedTo;
    for (int i = 0; i < 90; ++i) song_frame();
    float low = 1e9f, high = -1e9f;
    for (Object* o : objects)
        if (o->native && n(o).name == "Bone" && n(o).go == o && shown(o)) { const V3 at = world(tr(o), {0, 0, 0}); low = fminf(low, at.y), high = fmaxf(high, at.y), need(fabsf(at.x - 100) < 2 && fabsf(at.z - 800) < 2); }
    need(low > 49.7f && low < 50.3f && high > 51 && high < 52.3f);
    const V3 camera = world(tr(child(n(song.camera).go, "SmoothCamera")), {0, 0, 0});
    need(fabsf(camera.x - 100) < 6 && fabsf(camera.y - 50) < 6 && fabsf(camera.z - 800) < 6);
    carriedTo = {0, 0, 0}, end_song(0);
    for (int i = 0; i < 40; ++i) menu_frame();
}
// The first menu of an evening switches its controllers on after everything else. The character comes as soon as there are hands.
static void late_hands() {
    auto it = [] { return std::any_of(objects.begin(), objects.end(), [](Object* o) { return o->native && n(o).name == "CustomCharacter"; }); };
    for (Object* hand : menu.hand) n(n(hand).go).active = false;
    for (int i = 0; i < 100; ++i) menu_frame();
    need(!it());
    for (Object* hand : menu.hand) n(n(hand).go).active = true;
    for (int i = 0; i < 45; ++i) menu_frame();
    need(it());
}
static void one_evening(int level) {
    // Everything on the page.
    open_mod("Custom Models");
    need(step("Sabers") == "test-fx" && step("Stage in songs") == "(Random)" && step("Stage in songs") == "test" && step("Character") == "(None)" && step("Character") == "test-body" && step("Character") == "Default" && step("Character", -1) == "test-body" && step("Notes") == "test-notes");
    need(flip("See your body") && !flip("See your body"));
    need(chosen("models.txt") == "test-fx\ntest\n" && chosen("character.txt") == "test-body\n\n");
    for (int i = 0; i < 10; ++i) menu_frame();
    for (Object* hand : menu.hand) need(child(n(hand).go, "CustomModel") && !n(child(n(hand).go, "MenuHandle")).active);
    // Saber Offset moves what the game's handle hangs on: the model goes along.
    Object *handle = tr(child(n(menu.hand[1]).go, "MenuHandle")), *shown = tr(child(n(menu.hand[1]).go, "CustomModel"));
    n(handle).pos = {0.05f, 0, -0.1f}, n(handle).rot = {0.6f, 0, 0, 0.8f}, menu_frame();
    need(!memcmp(&n(shown).pos, &n(handle).pos, sizeof(V3)) && !memcmp(&n(shown).rot, &n(handle).rot, sizeof(Q)));
    n(handle).pos = {0, 0, 0}, n(handle).rot = {0, 0, 0, 1}, menu_frame(), need(!n(shown).pos.z);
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
    // 200 notes at once: with places for 160 the last ones were the game's own, larger ones.
    for (int i = 0; i < 10; ++i) menu_frame();
    noteCount = 200, start_song(level), song_frame();
    for (const Note& one : pool) init_note(one, one.visuals ? 0 : -1, 1), need(note_shows(one) != "game");
    end_song(0), noteCount = 12;
    for (int i = 0; i < 10; ++i) menu_frame();

    // Failing it later does not replace the finished one. Practising is not recorded.
    start_song(level);
    for (int i = 0; i < 30; ++i) song_frame();
    end_song(2);
    open_level(level + 1), start_song(level + 1, true);
    for (int i = 0; i < 30; ++i) song_frame();
    end_song(1), open_level(level + 1), need(!replay_button() && row_width() == 46);

    // The replay: the sabers go where they went, whatever the controllers do, and the result doesn't count.
    open_level(level), need(replay_button() && row_width() < 44), open_level(level + 1), need(row_width() == 46), open_level(level), need(row_width() < 44);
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
    open_mod("Custom Models"), need(step("Notes") == "Default" && step("Sabers") == "Default" && step("Stage in songs") == "Default" && step("Character", -1) == "(None)"), open_mod("Back");
    open_mod("TV Camera"), need(step("TV in songs") == "Headset view" && step("TV in songs") == "First person"), open_mod("Back");
    open_mod("Replays"), need(step("Watch replays in") == "First person"), open_mod("Back");
    for (int i = 0; i < 10; ++i) menu_frame();
    for (Object* hand : menu.hand) need(n(child(n(hand).go, "MenuHandle")).active && !child(n(hand).go, "CustomModel"));
    need(!character());
    open_mod("Custom Models"), need(step("Character", -1) == "Default"), open_mod("Back");
    call("MainFlowCoordinator", "TopViewControllerWillChange", menu.flow, menu.view, menu.mainView, 0), need(leftScreen);
}

// What SongCore adds to the page of a song, and the colours and modes that maps bring.
static void songs() {
    const string id = "bsd_additive_00112233445566778899aabb", folder = root + "/data/orbeats/songs/" + id + "-media";
    auto write = [&](const string& name, const string& bytes) { FILE* f = fopen((folder + "/" + name).c_str(), "wb"); need(f), fwrite(bytes.data(), 1, bytes.size(), f), fclose(f); };
    need(!system(("mkdir -p '" + folder + "'").c_str()));
    string wishes;
    for (int i = 0; i < 9; ++i) wishes += (i ? ",\"Hint " : "\"Hint ") + std::to_string(i) + "\"";
    write("map-info.json", "{\"songcore\":{\"characteristics\":{\"Standard\":{\"difficulties\":{\"Expert\":{\"requirements\":[\"Noodle Extensions\",\"Cinema\"],\"information\":[" + wishes +
          "],\"colors\":{\"colorLeft\":[1,0.5,0,1]}}}}},\"contributors\":[{\"name\":\"Someone\",\"role\":\"Mapper\",\"icon\":\"icon-0.png\"},{\"name\":\"Other\",\"role\":\"Lights\",\"icon\":\"icon-1.png\"}]}}");
    write("icon-0.png", string("\x89PNG\r\n\x1a\n\0\0\0\rIHDR\0\0\0\x80\0\0\0\x80", 24)), write("icon-1.png", "damaged");
    mod_songs_orbeats_songs_v1.loaded(nullptr, MAP_NOODLE);
    need(listsOfSongs == 1);
    const Method* find_mode = method("BeatmapCharacteristicCollection", "GetBeatmapCharacteristicBySerializedName");
    auto mode = [&](const char* name) { return reinterpret_cast<Object* (*)(Object*, Text*, const Method*)>(find_mode->code)(nullptr, new_text(name), find_mode); };
    Object *lawless = mode("Lawless"), *lights = mode("Lightshow");
    need(lawless && lights && lawless != lights && !mode("Other"));
    need(str(at<Text*>(lawless, field("BeatmapCharacteristicSO", "_serializedName"))) == "Lawless" && at<Object*>(lights, field("BeatmapCharacteristicSO", "_icon"))->native);

    auto own = [&](int difficulty) {
        char* key = &at<char>(menu.view, field(VIEW, "<beatmapKey>k__BackingField"));
        set_key(key, 0), at<int>(key, 8) = difficulty, at<Text*>(key, 0x10) = new_text(id);
        call(VIEW, "RefreshContent", menu.view);
    };
    auto question = [&]() -> Object* {
        for (Object* t : n(tr(menu.view)).children) if (part(n(t).go, BUTTON) && label(n(t).go) == "?") return n(t).go;
        return nullptr;
    };
    auto panel = [&] { return child(n(menu.view).go, "SongCoreList"); };
    auto click = [&](Object* go) { need(go && shown(go)), call(BUTTON, "OnPointerClick", part(go, BUTTON), (void*)nullptr); };
    auto named = [&](const string& name) -> Object* { for (Object* t : n(tr(panel())).children) if (part(n(t).go, BUTTON) && shown(n(t).go) && label(n(t).go) == name) return n(t).go; return nullptr; };
    auto lines = [&] {
        std::vector<string> out;
        for (Object* t : n(tr(panel())).children) if (Object* words = part(n(t).go, TMP); words && shown(n(t).go)) out.push_back(n(words).text.substr(0, n(words).text.find('\n')));
        return out;
    };
    size_t kept = 0;
    for (int round = 0; round < 6; ++round) {
        make_menu();
        open_level(1), need(!question());  // One of the game's songs.
        own(3), need(question() && shown(question()) && !shown(panel()));
        need(shown(n(at<Object*>(menu.view, field(VIEW, "_practiceButton"))).go));
        click(question()), need(shown(panel()));
        auto l = lines();
        need(l.size() == 7 && l[0] == "Noodle Extensions" && l[1] == "Cinema" && l[2] == "Someone" && l[3] == "Other" && l[4] == "Note colors <color=#FF8000>FF8000</color>" && l[5] == "Hint 0" && l[6] == "Hint 1");
        need(named("On") && !named("Off")), click(named("On")), need(named("Off") && !named("On") && chosen("mod-songcore.txt").find("notes 0") != string::npos);
        click(named("Off")), need(named("On") && chosen("mod-songcore.txt").find("notes 1") != string::npos);
        click(named("More")), need(lines().size() == 7 && lines()[0] == "Hint 2" && lines()[6] == "Hint 8");
        click(named("More")), need(lines().size() == 1 && lines()[0] == "Environment"), click(named("More")), need(lines()[0] == "Noodle Extensions");
        click(named("Close")), need(!shown(panel()));
        click(question()), own(3), need(!shown(panel()));                  // Another choice on the page closes it.
        own(1), need(shown(question()));                                   // Its mappers belong to all difficulties.
        open_level(2), need(!shown(question()));
        destroy(menu.root);
        if (round == 2) kept = handles.size();
    }
    need(handles.size() == kept);  // Nothing is held longer with every menu.

    // The colours, as the game makes ready for a song.
    const char* SCENES = "StandardLevelScenesTransitionSetupDataSO";
    Object *setup = born(new_object(cls(SCENES)), "setup"), *core = new_object(cls("GameplayCoreSceneSetupData")), *base = new_object(cls("ColorScheme"));
    at<Color>(base, field("ColorScheme", "_saberBColor")) = {0, 0, 1, 1};
    auto play = [&](const string& level) {
        char* key = &at<char>(setup, field(SCENES, "<beatmapKey>k__BackingField"));
        set_key(key, 0), at<Text*>(key, 0x10) = new_text(level);
        at<Object*>(setup, field(SCENES, "<colorScheme>k__BackingField")) = at<Object*>(core, field("GameplayCoreSceneSetupData", "colorScheme")) = base;
        at<Object*>(setup, field("LevelScenesTransitionSetupDataSO", "<gameplayCoreSceneSetupData>k__BackingField")) = core;
        call(SCENES, "InitAndSetupScenes", setup, new_object(cls("PlayerSpecificSettings")), (void*)nullptr, false);
        return at<Object*>(core, field("GameplayCoreSceneSetupData", "colorScheme"));
    };
    Object* scheme = play(id);
    need(scheme != base && scheme == at<Object*>(setup, field(SCENES, "<colorScheme>k__BackingField")));
    need(at<Color>(scheme, field("ColorScheme", "_saberAColor")).g == 0.5f && at<Color>(scheme, field("ColorScheme", "_saberBColor")).b == 1 && at<Color>(scheme, field("ColorScheme", "_environmentColor0")).g == 0.5f);
    need(play("custom/level_1") == base);
}

// In a room only the player has the chosen models. The stage stays the game's, and the lights of the others change nothing.
static void room() {
    auto count = [](const string& line) { int all = 0; for (size_t at_ = 0; (at_ = logText.find(line, at_)) != string::npos; ++at_) ++all; return all; };
    open_mod("Custom Models"), need(step("Sabers") == "test-fx" && step("Stage in songs", -1) == "test" && step("Character") == "(None)" && step("Character") == "test-body"), open_mod("Back");
    for (int i = 0; i < 10; ++i) menu_frame();
    need(menu_has_stage());
    for (int round = 0; round < 3; ++round) {
        logText.clear(), inRoom = true, start_song(1);
        for (int i = 0; i < 60; ++i) song_frame();
        for (Object* m : song.model) need(child(n(m).go, "CustomModel"));
        for (Object* m : otherModel) need(!child(n(m).go, "CustomModel") && n(part(child(child(n(m).go, "BasicSaber"), "SaberHandle"), "UnityEngine.MeshRenderer")).enabled);
        need(!below(song.root, "CustomCharacter") && !child(child(song.root, "MultiplayerArena"), "CustomModel") && !child(child(child(song.root, "ConnectedPlayer"), "Construction"), "CustomModel"));
        need(!count("stage is ") && count("saber 0 is ") == 1 && count("saber 1 is ") == 1 && count("notes are ") <= 1 && count("character is ") <= 1);
        need(count("menu: ") == 0 && menu_has_stage());
        Object* body = nullptr;  // It follows the hands of the player, not those 12 m away.
        for (Object* o : objects) if (o->native && n(o).go == o && n(o).name == "CustomCharacter" && shown(o)) body = o;
        need(body);
        for (Object* t : n(tr(body)).children) if (n(n(t).go).name == "Bone") need(fabsf(world(t, {0, 0, 0}).z) < 4);
        end_song(1), inRoom = false;
        for (int i = 0; i < 10; ++i) menu_frame();
        need(menu_has_stage() && count("stage is ") <= 1);
        logText.clear(), start_song(1);  // Alone again: with the stage.
        for (int i = 0; i < 10; ++i) song_frame();
        need(count("stage is test") == 1 && child(child(song.root, "Environment"), "CustomModel")), end_song(1);
        for (int i = 0; i < 10; ++i) menu_frame();
    }
}
int main(int argc, char** argv) {
    need(argc >= 2);
    root = argv[1];
    testMapOrder = argc > 2 && !strcmp(argv[2], "map-order");
    testPicker = argc > 2 && !strcmp(argv[2], "picker");
    if (testPicker) {
        static char names[12][8];
        for (int i = 0; i < 12; i++) {
            snprintf(names[i], sizeof(names[i]), "zz%02d", i);
            extra[i] = sample, extra[i].id = extra[i].name = names[i];
        }
    }
    testControls = argc > 2 && !strcmp(argv[2], "controls");
    testDefaults = argc > 2 && !strcmp(argv[2], "defaults");
    testSongs = argc > 2 && (!strcmp(argv[2], "songcore") || atoi(argv[2]) > 0);
    text = static_cast<unsigned char*>(mmap(nullptr, TEXT + 0x1000, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    symbol("");
    engine = static_cast<unsigned char*>(mmap(nullptr, ENGINE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    static const unsigned char CODE[] = {0x85, 0xFF, 0x0F, 0x95, 0xC0, 0x45, 0x31, 0xF6, 0x38, 0x05, 0x00, 0x10, 0x00, 0x00};
    const bool other = argc > 2 && !strcmp(argv[2], "other-game"), taken = argc > 2 && !strcmp(argv[2], "taken");
    if (!other) memcpy(engine + 0x5F89A7, CODE, sizeof CODE);
    unsigned char& openAtStart = engine[0x5F89A7 + sizeof CODE + 0x1000];
    openAtStart = 1;
    make_unity(), make_avatars(), make_game(), make_leaderboard_code();
    if (testMapOrder) {
        def("UnityEngine.Application", "SetLogCallbackDefined", 1, [](bool enabled) { unityLogging = enabled; });
        def("UnityEngine.Application", "CallLogCallback", 4, [](Text*, Text*, int, bool) { ++forwardedLogs; });
    }
    std::vector<unsigned char> code(text, text + TEXT);

    at<void*>(text, TEXT) = nullptr;
    mod_replays_module_start(0, nullptr), mod_tv_camera_module_start(0, nullptr);
    auto wait = [](auto done) { usleep(100000); for (int i = 0; i < 100 && !done(); i++) usleep(50000); };  // Longer on a busy computer.
    wait([&] { return socialScreen == !other; });
    need(socialScreen == !other && openAtStart == 1);  // The engine reads both now.
    at<void*>(text, TEXT) = text;
    wait([&] { return openAtStart == other; });
    need(openAtStart == other);

    born(new_object(cls("UnityEngine.Material")), "UINoGlow"), born(new_object(cls("UnityEngine.Material")), "DarkEnvironmentSimple"), born(new_object(cls("UnityEngine.Shader")), "Custom/CustomParticles"), born(new_object(cls("UnityEngine.Sprite")), "RoundRect10");
    if (taken) {  // Another plugin was there first.
        unsigned char* at = static_cast<unsigned char*>(method("SaberModelController", "Init")->code);
        void* to = reinterpret_cast<void*>(other_saber);
        memcpy(at, "\xff\x25\0\0\0\0", 6), memcpy(at + 6, &to, 8), memcpy(code.data(), text, TEXT);
    }
    addons_start(uint64_t(text), TEXT, symbol, say, [](const char* message) { told += message; });
    need(logText.find("[custom-models] Custom Models") < logText.find("[replays] Replays"));
    if (other) {  // One of them stays off, and nothing of it is hooked. The others work.
        need(told == "Turned off: TV Camera.\nThis version of the game is different.");
        need(!memcmp(method("SmoothCamera", "LateUpdate")->code, "\x55\x48", 2));
        make_menu(), open_mod("Custom Models"), need(step("Sabers") == "test-fx");
    } else if (taken) {  // Both get the call.
        need(told.empty());
        make_menu(), open_mod("Custom Models"), need(step("Sabers") == "test-fx"), open_mod("Back");
        start_song(1);
        need(otherSabers == 2);
        for (Object* m : song.model) need(child(n(m).go, "CustomModel"));
    } else if (testPicker) {
        make_menu(), picker_test();
    } else if (testSongs && !atoi(argv[2])) {
        songs();
    } else if (testControls) {
        make_menu(), controls_test();
    } else if (testDefaults) {
        make_menu(), defaults();
    } else if (argc > 2 && !strcmp(argv[2], "room")) {
        make_menu(), room();
    } else if (argc > 2 && !strcmp(argv[2], "choices")) {
        make_menu(), choices();
    } else {
        need(told.empty());
        make_menu();
        if (argc <= 4) {  // With a fourth word, the files are damaged: then only the random part.
            need(exists("/data/orbeats/camera/First person.json") && exists("/data/orbeats/replays"));
            late_hands(), leaderboard_evening();
            size_t kept[6];
            for (int i = 0; i < 6; ++i) one_evening(10 * i), kept[i] = handles.size();
            own_avatar();
            stages();
            const size_t once = handles.size();
            stages(), stages(), need(handles.size() == once);
            carried();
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
            else if (what < 12) press(page_buttons()[size_t(rand()) % page_buttons().size()]);
            else if (what < 14) {
                if (n(leftScreen).text != "MODS") open_mod("Back");  // The list may show another mod.
                open_mod("Custom Models"), flip("See your body");
            }
            else menu_frame();
        }
    }
    if (testMapOrder) {
        need(mapNotes > 0 && unityLogging);
        auto send = [](const string& s, int type, bool main) {
            call("UnityEngine.Application", "CallLogCallback", new_text(s), new_text("source\nline"), type, main);
        };
        send("ignored", 2, true), send("ignored", 0, false);
        send("failure", 4, true), send("failure", 4, true);
        need(logText.find("[UNITY] exception: failure at source line") != string::npos);
        need(logText.find("[UNITY] error: ignored") == string::npos);
        for (int i = 1; i <= 64; ++i) send("test-error-" + std::to_string(i), 0, true);
        need(forwardedLogs == 68 && logText.find("test-error-63") != string::npos && logText.find("test-error-64") == string::npos);
    }
    addons_remove();
    need(!memcmp(code.data(), text, TEXT));
    if (getenv("SHOW_LOG")) dumpLog();
    printf("pass: %d methods, %d frames, %zu handles, %zu MB of objects\n", methods, frame, handles.size(), memory >> 20);
}
