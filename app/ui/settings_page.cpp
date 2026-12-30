#include "settings_page.h"

#include "home.h"

namespace orb {

using namespace look;

static Action flipping(Kit& kit, bool Settings::*field) { return {"", [&kit, field] { kit.flip(field); }}; }

void SettingsPage::update(double seconds) {
    list.update(kit, rows(), seconds);
    kit.dirty |= upkeep.busy();
}

std::vector<OptionRow> SettingsPage::rows() {
    const std::string offer = upkeep.setup.plugin.offer();
    std::string text;
    if (upkeep.checking) text = "Looking for a new version…";
    else if (!upkeep.error.empty()) text = "Updates could not be checked. " + upkeep.error;
    else if (!offer.empty()) text = "Plugin " + upkeep.setup.plugin.installed + " → " + offer + ". No Manager update needed. Close Beat Saber first.";
    else if (upkeep.newApp()) text = "A new OrBeats Manager is available.";
    else text = std::string(upkeep.checked ? "Up to date: " : "") + "OrBeats Manager " APP_VERSION ", plugin " + upkeep.setup.plugin.installed;
    OptionRow hide{"Maps", "Hide maps that can't be installed", "Leaves them out under Browse and in playlists.", kit.settings.hideUnsupported};
    hide.action = flipping(kit, &Settings::hideUnsupported);
    OptionRow packs{"", "Packs by music style", "Sorts your songs into packs such as Rock or K-Pop, and one with the newest, here and in Beat Saber.", kit.settings.automaticPacks};
    packs.action = flipping(kit, &Settings::automaticPacks);
    OptionRow updates{"OrBeats", "Updates", text};
    updates.action = offer.empty() ? Action{"Check for updates", [this] { upkeep.checkUpdates(); }} : Action{"Update the plugin", [this] { upkeep.setUp(); }, true};
    updates.busy = upkeep.busy();
    OptionRow remove{"", "Remove OrBeats", "Everything is in one folder on this PS4: " + HOME + ".", {}, "", {}, {"Remove", [this] { upkeep.askRemove(); }}};
    remove.busy = upkeep.working || upkeep.updating;
    if (!upkeep.newApp()) return {hide, packs, updates, remove};
    const size_t done = kit.worker.done, total = kit.worker.total;
    OptionRow app{"", "OrBeats Manager " + upkeep.setup.latestApp, "You have " APP_VERSION ". Your songs, mods and settings stay."};
    if (upkeep.updating) app.text = done && done == total ? "Giving it to the PS4…" : done && total ? format("Loading… %d%%", int(100 * done / total)) : "Loading…";
    app.action = {"Install the update", [this] { upkeep.updateApp(); }, true};
    app.busy = upkeep.busy();
    return {hide, packs, updates, app, remove};
}

void SettingsPage::draw(Canvas& c) {
    const auto all = rows();
    list.draw(kit, c, all);
    if (!upkeep.setup.problem.empty()) c.text(kit.medium, 26, MARGIN, 960, upkeep.setup.problem, RED, WIDTH);
    kit.hints(c, {{CROSS, all[size_t(list.focus)].on ? "Turn on or off" : "Select"}});
}

}  // namespace orb
