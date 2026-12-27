// The switches from the app's Settings page, read from settings.json when the game starts.
#pragma once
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
