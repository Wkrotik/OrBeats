// The switches from the app's Settings page, read from settings.json when the game starts.
#pragma once
#include <string.h>

struct OrBeatsSettings {
    // What a missing file or a missing entry means.
    bool songs = true, own_tab = true, scoresaber = true, skip_health_warning = true, hide_promotion = true;
    bool mods = false;  // Experimental, so it is the one that has to be turned on.
};

// The app writes a flat JSON object of booleans. Anything that is not an explicit "false" keeps a switch on, except for the mods.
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
    out.mods = on("\"mods\"", false);
    return out;
}
