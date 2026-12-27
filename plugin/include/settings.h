// The switches from the app's Settings page, read from settings.json when the game starts.
#pragma once
#include <string.h>

struct OrBeatsSettings {
    // What a missing file or a missing entry means.
    bool songs = true, own_tab = true, scoresaber = true, skip_health_warning = true, hide_promotion = true;
};

// The app writes a flat JSON object of booleans. Anything that is not an explicit "false" keeps a switch on.
inline OrBeatsSettings parse_settings(const char* text) {
    auto on = [&](const char* key) {
        const char* at = strstr(text, key);
        if (!at) return true;
        at += strlen(key);
        while (*at == ' ' || *at == ':' || *at == '\t' || *at == '\r' || *at == '\n') ++at;
        return strncmp(at, "false", 5) != 0;
    };
    OrBeatsSettings out;
    out.songs = on("\"songs\"");
    out.own_tab = on("\"own_tab\"");
    out.scoresaber = on("\"scoresaber\"");
    out.skip_health_warning = on("\"skip_health_warning\"");
    out.hide_promotion = on("\"hide_promotion\"");
    return out;
}
