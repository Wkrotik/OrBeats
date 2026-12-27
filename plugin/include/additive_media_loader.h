// The game's own way to show songs that are files: it loads a cover or a preview when the player gets to the song and forgets it again later.
// So hundreds of songs cost neither time at the start nor memory. The way to set it up is from Custom4Saber by Mateusz Dera (GPL-3.0).
#pragma once
#include "additive_menu_media.h"
#include <stdio.h>

namespace BsdAdditive {

struct MediaLoaders {
    static const int32_t kSpritesKept = 20;  // Of the covers shown last, as in Custom4Saber.
    void *sprites = NULL, *audio = NULL;     // SpriteAsyncLoader and AudioClipAsyncLoader, kept until the game ends.
    void* media_class = NULL;                // FileSystemPreviewMediaData
    const void* media_ctor = NULL;
    uint32_t handles[2] = {};
    int state = 0;  // 1 ready, -1 not possible with this game; it is not tried again.
    const char* stage = "not tried";

    bool ready() const { return state == 1; }

    // On the game's thread. `callable` says whether a method has code in the game.
    bool prepare(const Api& a, const MenuApis& e, bool (*callable)(const void* method)) {
        if (state) return ready();
        state = -1;
        if (!complete(a) || !callable || !e.domain_get || !e.domain_get_assemblies || !e.assembly_get_image || !e.class_from_name || !e.field_get_type || !e.class_from_type)
            return stage = "functions of the game", false;
        void* sprite_class = find_class(a, e, "", "SpriteAsyncLoader");
        void* load_class = find_class(a, e, "", "MediaAsyncLoader");
        void* audio_class = find_class(a, e, "", "AudioClipAsyncLoader");
        media_class = find_class(a, e, "", "FileSystemPreviewMediaData");
        if (!sprite_class || !load_class || !audio_class || !media_class) return stage = "classes", false;
        void* load_type = delegate_class(a, e, sprite_class, "_loadFunc");
        void* destroy_type = delegate_class(a, e, sprite_class, "_destroyFunc");
        if (!load_type || !destroy_type) return stage = "delegates", false;
        const void* load = a.class_get_method_from_name(load_class, "LoadSpriteAsync", 2);
        const void* destroy = a.class_get_method_from_name(sprite_class, "DestroySprite", 1);
        const void* load_ctor = a.class_get_method_from_name(load_type, ".ctor", 2);
        const void* destroy_ctor = a.class_get_method_from_name(destroy_type, ".ctor", 2);
        const void* sprite_ctor = a.class_get_method_from_name(sprite_class, ".ctor", 3);
        const void* create = a.class_get_method_from_name(audio_class, "CreateDefault", 0);
        media_ctor = a.class_get_method_from_name(media_class, ".ctor", 5);
        const void* const needed[] = {load, destroy, load_ctor, destroy_ctor, sprite_ctor, create, media_ctor};
        for (const void* method : needed)
            if (!method || !callable(method)) return stage = "methods", false;
        Roots roots(a);
        void* load_function = delegate(a, roots, load_type, load_ctor, load);
        void* destroy_function = delegate(a, roots, destroy_type, destroy_ctor, destroy);
        if (!load_function || !destroy_function) return stage = "making the delegates", false;
        bool threw = false;
        void* made = a.object_new(sprite_class);
        if (!roots.keep(made)) return stage = "memory", false;
        int32_t kept = kSpritesKept;
        void* arguments[] = {load_function, destroy_function, &kept};
        invoke(a, sprite_ctor, made, arguments, &threw);
        if (threw) return stage = "making the cover loader", false;
        void* sound = invoke(a, create, NULL, NULL, &threw);
        if (threw || !roots.keep(sound) || a.object_get_class(sound) != audio_class) return stage = "making the sound loader", false;
        handles[0] = a.gchandle_new(made, true);
        handles[1] = a.gchandle_new(sound, true);
        if (!handles[0] || !handles[1]) {
            for (uint32_t& handle : handles)
                if (handle) a.gchandle_free(handle), handle = 0;
            return stage = "memory", false;
        }
        sprites = made, audio = sound, state = 1, stage = "ready";
        return true;
    }

    // What a song shows: the two files the app puts into the song's folder. The new object is only in `roots`.
    Result make(const Api& a, Roots& roots, const char* folder, void** out, Diagnostic* d) const {
        if (!ready() || !folder || folder[0] != '/') return refuse(d, "media-loaders");
        char address[256];
        const int size = snprintf(address, sizeof address, "file://%s", folder);
        if (size <= 0 || size >= (int)sizeof address) return refuse(d, "media-folder");
        void* text[3];
        const char* const words[] = {address, "song-cover.png", "preview.wav"};
        for (int i = 0; i < 3; ++i) {
            text[i] = a.string_new(words[i]);
            if (!roots.keep(text[i])) return AllocationFailed;
        }
        void* media = a.object_new(media_class);
        if (!roots.keep(media)) return AllocationFailed;
        void* arguments[] = {sprites, audio, text[0], text[1], text[2]};
        bool threw = false;
        invoke(a, media_ctor, media, arguments, &threw);
        if (threw) return ManagedException;
        *out = media;
        return Added;
    }

private:
    static void* delegate_class(const Api& a, const MenuApis& e, void* owner, const char* name) {
        void* f = a.class_get_field_from_name(owner, name);
        const void* type = f ? e.field_get_type(f) : NULL;
        return type ? e.class_from_type(type) : NULL;
    }
    // A delegate for a static method: no object, and the method itself.
    static void* delegate(const Api& a, Roots& roots, void* type, const void* ctor, const void* method) {
        void* made = a.object_new(type);
        if (!roots.keep(made)) return NULL;
        void* arguments[] = {NULL, &method};
        bool threw = false;
        invoke(a, ctor, made, arguments, &threw);
        return threw ? NULL : made;
    }
};

}  // namespace BsdAdditive
