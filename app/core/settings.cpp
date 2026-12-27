#include "settings.h"

#include "library.h"
#include "platform.h"

namespace orb {

namespace {
struct Switch {
    const char* key;
    bool Settings::*field;
};
constexpr Switch SWITCHES[] = {
    {"hide_unsupported", &Settings::hideUnsupported}, {"automatic_packs", &Settings::automaticPacks},
    {"songs", &Settings::songs}, {"own_tab", &Settings::ownTab}, {"scoresaber", &Settings::scoresaber},
    {"skip_health_warning", &Settings::skipHealthWarning}, {"hide_promotion", &Settings::hidePromotion}, {"mods", &Settings::mods},
    {"mods_page", &Settings::modsPage}, {"custom_models", &Settings::customModels}, {"replays", &Settings::replays}, {"camera", &Settings::camera}};

bool load(const std::string& path, Settings& out) {
    try {
        auto raw = platform::readFile(path, 65536);
        if (!raw) return false;
        Value values = parseJson(*raw);
        for (const Switch& s : SWITCHES)
            if (const Value* v = values.find(s.key); v && v->boolean()) out.*s.field = v->flag();
        return true;
    } catch (const Refuse& e) {
        platform::log(path + " was not used: " + e.what());
        return false;
    }
}
}  // namespace

Settings loadSettings() {
    Settings out;
    load(ORB_SETTINGS, out);
    return out;
}
Settings loadFormerSettings(const std::string& pluginFile) {
    Settings out;
    load(ORB_SETTINGS, out), load(pluginFile, out);
    return out;
}
void saveSettings(const Settings& settings) {
    Value values(Object{});
    for (const Switch& s : SWITCHES) values.set(s.key, settings.*s.field);
    Bytes text = writeJson(values);
    platform::makeFolder(HOME);
    if (auto old = platform::readFile(ORB_SETTINGS, 65536); !old || *old != text) replaceFile(ORB_SETTINGS, text);
}

}  // namespace orb
