// What the add-ons share: finding the game's classes, fields and methods by name, hooking them, files and the log.
// An add-on defines ADDON, its name in the log, before it includes this.
//
// Part of the custom model mods by HyperNfs. Hooking is adapted from Custom4Saber (GPL-3.0): https://github.com/Mateusz-Dera/Custom4Saber
// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <orbis/libkernel.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../include/folders.h"
#include "../include/mod_list.h"
#include "settings.h"

#define BS_FIELD(type, obj, offset) (*(type *)((char *)(obj) + (offset)))

typedef void BsClass, BsMethod;

// One line in OrBeats' log.
__attribute__((format(printf, 2, 3))) void bs_log_as(const char *addon, const char *format, ...);
#define bs_log(...) bs_log_as(ADDON, __VA_ARGS__)

// ---- Files

int bs_create(const char *path);  // An empty file that can be read over FTP.
bool bs_folder(const char *path);  // False when it was there already.
bool bs_read_text(const char *path, char *out, size_t size);
void bs_write_text(const char *path, const char *text);

// ---- Options: small files such as "models.txt", separate for each PS4 profile

void bs_options_start(void);  // Finds out who plays. Before that, and when it is unknown, everyone shares them.
bool bs_option_read(const char *name, char *out, size_t size);  // The player's own, or else the shared one, which is only a default.
void bs_option_write(const char *name, const char *text);
void bs_option_register(const char *name);  // For a mod with custom rows that opens the file itself.

bool bs_defaults(const struct bs_settings *settings, bool apply);  // The Mods page checks before offering Reset.

// ---- IL2CPP

#define BS_IL2CPP(X) \
    X(void *, domain_get, (void)) \
    X(void **, domain_get_assemblies, (void *, size_t *)) \
    X(void *, assembly_get_image, (void *)) \
    X(BsClass *, class_from_name, (void *, const char *, const char *)) \
    X(BsClass *, class_get_nested_types, (BsClass *, void **)) \
    X(const char *, class_get_name, (BsClass *)) \
    X(BsMethod *, class_get_methods, (BsClass *, void **)) \
    X(const char *, method_get_name, (BsMethod *)) \
    X(uint32_t, method_get_param_count, (BsMethod *)) \
    X(bool, method_is_generic, (BsMethod *)) \
    X(void *, class_get_field_from_name, (BsClass *, const char *)) \
    X(size_t, field_get_offset, (void *)) \
    X(int32_t, class_instance_size, (BsClass *)) \
    X(void *, string_new, (const char *)) \
    X(void *, object_new, (BsClass *)) \
    X(void *, array_new, (BsClass *, uintptr_t)) \
    X(void *, class_get_type, (BsClass *)) \
    X(void *, type_get_object, (void *)) \
    X(uint32_t, gchandle_new, (void *, bool)) \
    X(void, gchandle_free, (uint32_t)) \
    X(void, gc_wbarrier_set_field, (void *obj, void **target, void *value)) \
    X(void *, resolve_icall, (const char *))
#define X(ret, name, args) extern ret (*il2cpp_##name) args;
BS_IL2CPP(X)
#undef X

// These are for an add-on's ..._start(). What is not found is logged, and the add-on stays off.
BsClass *bs_class(const char *path);  // "Namespace.Class", or "Namespace.Class/Nested" for a nested class.
int bs_field(const char *cls, const char *field);  // Offset of a field in an object, or -1.
// The only method with this name and parameter count, not counting generic ones (they cannot be called by address).
// Overloads that share both are refused, not guessed.
BsMethod *bs_method(const char *cls, const char *name, unsigned argc);
// Sends calls of a game method to `hook`; *original then calls the game's own code. Signature: (self, arguments..., const BsMethod *method); a static
// method has no self. Only prepares it: the game's code is changed after ..._start() has said true.
bool bs_hook(const char *cls, const char *name, unsigned argc, void *hook, void **original);
// The same for mods, which may share a method: when it is hooked already, *original is that other hook.
bool bs_hook_after_others(const char *cls, const char *name, unsigned argc, void *hook, void **original);
void *bs_runtime(const char *name);  // An il2cpp_... function by its name.

// Code address of a method, to call it: BS_CODE(m, void, void *, float)(self, 1.0f, m)
#define BS_CODE(m, ret, ...) ((ret (*)(__VA_ARGS__, const BsMethod *))*(void *const *)(m))

// A Unity object that the game has destroyed keeps its C# half, with an empty pointer.
static inline bool bs_alive(void *obj) { return obj && BS_FIELD(void *, obj, 0x10); }

// Puts an object into a field of another object. The garbage collector has to hear of it.
#define BS_SET(obj, offset, value) il2cpp_gc_wbarrier_set_field(obj, &BS_FIELD(void *, obj, offset), value)
#define BS_SET_ITEM(array, i, value) BS_SET(array, 0x20 + 8 * (size_t)(i), value)
