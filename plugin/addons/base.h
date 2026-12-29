// What the runtime offers to mods: finding the game's classes, fields and methods by name, hooking them, files and the log.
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
    X(size_t, field_get_offset, (void *))
#define X(ret, name, args) extern ret (*il2cpp_##name) args;
BS_IL2CPP(X)
#undef X

// What is not found is logged.
BsClass *bs_class(const char *path);  // "Namespace.Class", or "Namespace.Class/Nested" for a nested class.
int bs_field(const char *cls, const char *field);  // Offset of a field in an object, or -1.
// The only method with this name and parameter count, not counting generic ones (they cannot be called by address).
// Overloads that share both are refused, not guessed.
BsMethod *bs_method(const char *cls, const char *name, unsigned argc);
// Sends calls of a game method to `hook`; *original then calls the game's own code, or the hook that was there before. Signature: (self, arguments...,
// const BsMethod *method); a static method has no self. Only prepares it: the game's code is changed after start() has said true.
bool bs_hook(const char *cls, const char *name, unsigned argc, void *hook, void **original);
void *bs_runtime(const char *name);  // An il2cpp_... function by its name.

// Code address of a method, to call it: BS_CODE(m, void, void *, float)(self, 1.0f, m)
#define BS_CODE(m, ret, ...) ((ret (*)(__VA_ARGS__, const BsMethod *))*(void *const *)(m))
