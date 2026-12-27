// A tab of their own for the installed songs: the "custom levels" category of the game's song selection. The PS4 version of the game has
// it, but it is switched off, and the list behind it is always empty.
//
// How to bring it back comes from Custom4Saber (GPL-3.0, https://github.com/Mateusz-Dera/Custom4Saber): the switch is one small getter, and
// the empty list is a call of Task.FromResult<BeatmapLevelsRepository>(null), which gets our repository instead.
#pragma once
#include "additive_menu_media.h"

namespace BsdAdditive {

// Both functions in version 2.04, with the bytes that must be there.
static const uint64_t kTabSwitchRva = 0x1c1a250, kFromResultRva = 0xc3a990;
// mov rax, [rdi+108h]; movzx eax, byte [rax+10h]; ret
static const unsigned char kTabSwitch[] = {0x48, 0x8b, 0x87, 0x08, 0x01, 0x00, 0x00, 0x0f, 0xb6, 0x40, 0x10, 0xc3};
static const unsigned char kTabSwitchOn[] = {0xb0, 0x01, 0xc3};  // mov al, 1; ret
// push rbp; mov rbp, rsp; push r14; push rbx; mov rax, [rsi+38h]; mov rbx, rdi: whole instructions that can be moved
static const unsigned char kFromResult[] = {0x55, 0x48, 0x89, 0xe5, 0x41, 0x56, 0x53, 0x48, 0x8b, 0x46, 0x38, 0x48, 0x89, 0xfb};

struct TabApis {
    void* (*get_corlib)();
    void* (*class_from_name)(void*, const char*, const char*);
    const void* (*class_get_type)(void*);
    void* (*type_get_object)(const void*);
    void* (*method_get_object)(const void*, void*);
    bool complete() const { return get_corlib && class_from_name && class_get_type && type_get_object && method_get_object; }
};

// The game's method Task.FromResult<BeatmapLevelsRepository>. Its code is shared by every class, so only this object tells its calls from the
// others. NULL when something is not as expected.
inline const void* repository_from_result(const Api& a, const TabApis& t, void* model) {
    if (!complete(a) || !t.complete() || !model) return NULL;
    Roots roots(a);
    void* model_class = a.object_get_class(model);
    void* repository_field = named(a, model_class, "BeatmapLevelsModel") ? field(a, model_class, "ostAndExtrasBeatmapLevelsRepository", 0x10) : NULL;
    void* repository = repository_field ? read_ref(a, model, repository_field) : NULL;
    void* repository_class = repository ? a.object_get_class(repository) : NULL;
    if (!named(a, repository_class, "BeatmapLevelsRepository")) return NULL;
    void* corlib = t.get_corlib();
    void* task = corlib ? t.class_from_name(corlib, "System.Threading.Tasks", "Task") : NULL;
    void* type = corlib ? t.class_from_name(corlib, "System", "Type") : NULL;
    const void* general = task ? a.class_get_method_from_name(task, "FromResult", 1) : NULL;
    if (!general || !type) return NULL;
    // FromResult.MakeGenericMethod(new[] {typeof(BeatmapLevelsRepository)})
    void* reflected = t.method_get_object(general, NULL);
    if (!roots.keep(reflected)) return NULL;
    void* argument = t.type_get_object(t.class_get_type(repository_class));
    if (!roots.keep(argument)) return NULL;
    void* types = a.array_new(type, 1);
    if (!roots.keep(types) || a.array_length(types) != 1) return NULL;
    a.gc_wbarrier_set_field(types, (void**)((char*)types + 32), argument);
    const void* make = a.class_get_method_from_name(a.object_get_class(reflected), "MakeGenericMethod", 1);
    if (!make) return NULL;
    bool threw = false;
    void* arguments[] = {types};
    void* made = invoke(a, make, reflected, arguments, &threw);
    if (threw || !roots.keep(made) || !a.class_get_method_from_name(a.object_get_class(made), "MakeGenericMethod", 1)) return NULL;
    const void* method = NULL;
    memcpy(&method, (char*)made + 16, sizeof method);  // Il2CppReflectionMethod.method
    return method != general ? method : NULL;
}

}  // namespace BsdAdditive
