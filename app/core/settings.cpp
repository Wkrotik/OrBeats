#include "settings.h"

#include "library.h"
#include "platform.h"

namespace orb {

namespace {
struct Switch {
    const char* key;
    bool Settings::*field;
};
constexpr Switch OWN[] = {{"hide_unsupported", &Settings::hideUnsupported}, {"automatic_packs", &Settings::automaticPacks}};
constexpr Switch PLUGIN[] = {
    {"songs", &Settings::songs}, {"own_tab", &Settings::ownTab}, {"scoresaber", &Settings::scoresaber},
    {"skip_health_warning", &Settings::skipHealthWarning}, {"hide_promotion", &Settings::hidePromotion}, {"mods", &Settings::mods},
    {"mods_page", &Settings::modsPage}, {"custom_models", &Settings::customModels}, {"replays", &Settings::replays}, {"camera", &Settings::camera}};
const std::string OWN_FILE = "/data/orbeats/settings.json", PLUGIN_FILE = GAME + "/settings.json";

template <size_t N>
void load(const std::string& path, const Switch (&switches)[N], Settings& out) {
    try {
        if (auto raw = platform::readFile(path, 65536)) {
            Value values = parseJson(*raw);
            for (const Switch& s : switches)
                if (const Value* v = values.find(s.key); v && v->boolean()) out.*s.field = v->flag();
        }
    } catch (const Refuse& e) {
        platform::log(path + " was not used: " + e.what());
    }
}
template <size_t N>
void save(const std::string& path, const Switch (&switches)[N], const Settings& settings) {
    Value values(Object{});
    for (const Switch& s : switches) values.set(s.key, settings.*s.field);
    Bytes text = writeJson(values);
    if (auto old = platform::readFile(path, 65536); !old || *old != text) replaceFile(path, text);
}
}  // namespace

Settings loadSettings() {
    Settings out;
    load(OWN_FILE, OWN, out), load(PLUGIN_FILE, PLUGIN, out);
    return out;
}
void saveSettings(const Settings& settings) {
    platform::makeFolder("/data/orbeats");
    save(OWN_FILE, OWN, settings);
    platform::makeFolder("/data/GoldHEN/AFR");
    if (!platform::makeFolder(GAME)) throw Refuse("The PS4 could not create the OrBeats folder in /data/GoldHEN.");
    save(PLUGIN_FILE, PLUGIN, settings);
}

}  // namespace orb
