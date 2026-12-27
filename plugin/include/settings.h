// The switches from the app's Settings page, read from settings.json when the game starts.
#pragma once
#include <stdio.h>
#include <string.h>

struct OrBeatsSettings {
    // What a missing file or a missing entry means.
    bool songs = true, own_tab = true, scoresaber = true, skip_health_warning = true, hide_promotion = true;
    bool mods_page = true, custom_models = true, replays = true;  // The add-ons inside the game.
    bool mods = false, camera = false;  // These have to be turned on: the first is experimental, the second costs frame rate.
};

// The app writes a flat JSON object of booleans. Anything that is not an explicit "false" keeps a switch on, except for the two that are off without a file.
inline OrBeatsSettings parse_settings(const char* text) {
    auto on = [&](const char* key, bool missing = true) {
        const char* at = strstr(text, key);
        if (!at) return missing;
        at += strlen(key);
        while (*at == ' ' || *at == ':' || *at == '\t' || *at == '\r' || *at == '\n') ++at;
        return missing ? strncmp(at, "false", 5) != 0 : strncmp(at, "true", 4) == 0;
    };
    OrBeatsSettings out;
    out.songs = on("\"songs\"");
    out.own_tab = on("\"own_tab\"");
    out.scoresaber = on("\"scoresaber\"");
    out.skip_health_warning = on("\"skip_health_warning\"");
    out.hide_promotion = on("\"hide_promotion\"");
    out.mods_page = on("\"mods_page\"");
    out.custom_models = on("\"custom_models\"");
    out.replays = on("\"replays\"");
    out.mods = on("\"mods\"", false);
    out.camera = on("\"camera\"", false);
    return out;
}

// Changes one switch in the text of settings.json and leaves everything else as it is, also what only the app knows. False when it does not fit.
inline bool change_setting(char* text, size_t capacity, const char* key, bool on) {
    char name[64];
    snprintf(name, sizeof name, "\"%s\"", key);
    const char* value = on ? "true" : "false";
    size_t size = strlen(text);
    if (!strchr(text, '{') || !strrchr(text, '}')) {
        if (capacity < 3) return false;
        strcpy(text, "{}"), size = 2;
    }
    char* from = strstr(text, name);
    if (from) {
        from += strlen(name);
        while (*from == ' ' || *from == ':' || *from == '\t' || *from == '\r' || *from == '\n') ++from;
        size_t old = strspn(from, "abcdefghijklmnopqrstuvwxyz"), fresh = strlen(value);
        if (!old || size - old + fresh >= capacity) return false;
        memmove(from + fresh, from + old, strlen(from + old) + 1);
        memcpy(from, value, fresh);
        return true;
    }
    from = strchr(text, '{') + 1;
    char entry[80];
    const bool empty = from[strspn(from, " \t\r\n")] == '}';
    const size_t fresh = (size_t)snprintf(entry, sizeof entry, "%s: %s%s", name, value, empty ? "" : ", ");
    if (size + fresh >= capacity) return false;
    memmove(from + fresh, from, strlen(from) + 1);
    memcpy(from, entry, fresh);
    return true;
}
