#include "option_pages.h"

#include <include/mod_list.h>

#include <algorithm>

#include "home.h"
#include "models.h"

namespace orb {

using namespace look;

static Action flipping(Kit& kit, bool Settings::*field) { return {"", [&kit, field] { kit.flip(field); }}; }

// ---- Mods --------------------------------------------------------------------------------------

void ModsPage::reload() {
    options = loadModOptions();
    cameras = cameraFiles();
    for (auto& kind : models) kind.clear();
    for (const OwnModel& model : loadModels())
        if (model.original.empty()) models[model.kind].push_back(model.file);
}

void ModsPage::change(const std::function<void(ModOptions&)>& how) {
    ModOptions changed = options;
    how(changed);
    try {
        saveModOptions(changed);
        options = changed;
    } catch (const Refuse& e) {
        kit.message("The choice could not be saved", sentence(e.what()));
    }
}
OptionRow ModsPage::turn(const char* group, const char* title, const char* text, bool Settings::*field) {
    OptionRow row{group, title, text, kit.settings.*field};
    row.action = flipping(kit, field);
    return row;
}
OptionRow ModsPage::pick(const char* title, const char* none, const std::vector<std::string>& files, std::string ModOptions::*field) {
    const std::string now = options.*field;
    OptionRow row{"", title, "", {}, now.empty() ? none : now};
    row.indented = true;
    row.step = [this, files, field, now](int direction) {  // None, then the files, then none again.
        const int count = int(files.size()) + 1, at = now.empty() ? 0 : int(std::find(files.begin(), files.end(), now) - files.begin()) + 1;
        const int next = (std::min(at, count) + direction + count) % count;
        change([&](ModOptions& o) { o.*field = next ? files[size_t(next) - 1] : ""; });
    };
    return row;
}

std::vector<OptionRow> ModsPage::rows() {
    std::vector<OptionRow> out;
    const Settings& on = kit.settings;
    auto below = [](OptionRow row) { return row.indented = true, row; };
    out.push_back(turn("In the game", ORB_MOD_SONGS, "Adds the songs you install to Beat Saber.", &Settings::songs));
    if (on.songs) out.push_back(below(turn("", ORB_OWN_TAB, "When this is off, they are a pack next to the game's packs.", &Settings::ownTab)));
    out.push_back(turn("", ORB_MOD_SCORES, "Shows the world's best scores for your songs.", &Settings::scoresaber));
    out.push_back(turn("", ORB_MOD_MODELS, "Your own sabers, stage and character. Get more in Models.", &Settings::customModels));
    if (on.customModels) {
        out.push_back(pick(ORB_SABERS_ROW, ORB_DEFAULT, models[SABER], &ModOptions::saber));
        out.push_back(pick(ORB_STAGE_ROW, ORB_DEFAULT, models[STAGE], &ModOptions::stage));
        out.push_back(pick(ORB_CHARACTER_ROW, ORB_NO_CHARACTER, models[CHARACTER], &ModOptions::character));
        OptionRow body{"", ORB_BODY_ROW, "Shows your character in the headset too, not only on the TV.", options.seeBody};
        body.action.run = [this] { change([](ModOptions& o) { o.seeBody = !o.seeBody; }); };
        out.push_back(below(body));
    }
    out.push_back(turn("", ORB_MOD_REPLAYS, "Records the songs you finish. A Replay button next to Play shows them again.", &Settings::replays));
    if (on.replays) {
        OptionRow view{"", ORB_REPLAY_ROW, "", {}, options.replayThird ? ORB_THIRD_PERSON : ORB_FIRST_PERSON};
        view.step = [this](int) { change([](ModOptions& o) { o.replayThird = !o.replayThird; }); };
        out.push_back(below(view));
    }
    out.push_back(turn("", ORB_MOD_CAMERA, "Gives the TV a smooth or third-person view of its own. This can lower the frame rate.", &Settings::camera));
    if (on.camera) {
        out.push_back(pick(ORB_CAMERA_MENU_ROW, ORB_HEADSET, cameras, &ModOptions::menuCamera));
        out.push_back(pick(ORB_CAMERA_SONG_ROW, ORB_HEADSET, cameras, &ModOptions::songCamera));
    }
    out.push_back(turn("", ORB_MOD_MAPS " (experimental)", "Plays maps for Noodle Extensions, Mapping Extensions and Chroma. Heavy ones can crash the game.", &Settings::mods));
    out.push_back(turn(ORB_MOD_MENUS, ORB_HEALTH_ROW, "Goes straight to the menu when the game starts.", &Settings::skipHealthWarning));
    out.push_back(turn("", ORB_BANNER_ROW, "Removes the advertisement for music packs from the main menu.", &Settings::hidePromotion));
    out.push_back(turn("", "Mods page in the game", "Puts everything on this page next to the main menu, so you can change it in the headset.", &Settings::modsPage));
    return out;
}

void ModsPage::draw(Canvas& c) {
    const auto all = rows();
    list.draw(kit, c, all);
    const OptionRow& row = all[size_t(list.focus)];
    kit.hints(c, {{CROSS, row.step ? "Next, or use left and right" : "Turn on or off"}});
    kit.note(c, "Changes apply the next time you start Beat Saber.");
}

// ---- Settings ----------------------------------------------------------------------------------

void SettingsPage::update(double seconds) {
    list.update(kit, rows(), seconds);
    kit.dirty |= upkeep.checking || upkeep.working;
}

std::vector<OptionRow> SettingsPage::rows() {
    const std::string offer = upkeep.setup.plugin.offer();
    std::string text;
    if (upkeep.checking) text = "Looking for a new version…";
    else if (!upkeep.error.empty()) text = "Updates could not be checked. " + upkeep.error;
    else if (!offer.empty()) text = "Plugin " + offer + " is available. Your songs stay installed.";
    else if (upkeep.newApp()) text = "OrBeats " + upkeep.setup.latestApp + " is available on github.com/Wkrotik/Orbeats.";
    else text = std::string(upkeep.checked ? "Up to date: " : "") + "OrBeats " APP_VERSION ", plugin " + upkeep.setup.plugin.installed;
    OptionRow hide{"Maps", "Hide maps that can't be installed", "Leaves them out under Browse and in playlists.", kit.settings.hideUnsupported};
    hide.action = flipping(kit, &Settings::hideUnsupported);
    OptionRow packs{"", "Packs by music style", "Sorts your songs into packs such as Rock or K-Pop, and one with the newest, here and in Beat Saber.", kit.settings.automaticPacks};
    packs.action = flipping(kit, &Settings::automaticPacks);
    OptionRow updates{"OrBeats", "Updates", text};
    updates.action = offer.empty() ? Action{"Check for updates", [this] { upkeep.checkUpdates(); }} : Action{"Update the plugin", [this] { upkeep.setUp(); }, true};
    updates.busy = upkeep.checking || upkeep.working;
    OptionRow remove{"", "Remove OrBeats", "Everything is in one folder on this PS4: " + HOME + ".", {}, "", {}, {"Remove", [this] { upkeep.askRemove(); }}};
    remove.busy = upkeep.working;
    return {hide, packs, updates, remove};
}

void SettingsPage::draw(Canvas& c) {
    const auto all = rows();
    list.draw(kit, c, all);
    if (!upkeep.setup.problem.empty()) c.text(kit.medium, 26, MARGIN, 960, upkeep.setup.problem, RED, WIDTH);
    kit.hints(c, {{CROSS, all[size_t(list.focus)].on ? "Turn on or off" : "Select"}});
}

}  // namespace orb
