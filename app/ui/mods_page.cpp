#include "mods_page.h"

#include <include/mod_list.h>

#include <algorithm>

#include "platform.h"
#include "setup.h"

namespace orb {

using namespace look;

struct ModsPage::Included {
    const char *id, *name, *text, *picture;
    std::vector<bool Settings::*> switches;
};
const std::vector<ModsPage::Included> ModsPage::INCLUDED{
    {":songs", ORB_MOD_SONGS, "Adds the songs you install to Beat Saber, in a tab of their own.", "songs.png", {&Settings::songs}},
    {":scores", ORB_MOD_SCORES, "Shows the world's best scores for your songs.", "scoresaber.png", {&Settings::scoresaber}},
    {":models", ORB_MOD_MODELS, "Your own sabers, stages and character. Get them in Models.", "models.png", {&Settings::customModels}},
    {":replays", ORB_MOD_REPLAYS, "Records the songs you finish. A Replay button next to Play shows them again.", "replays.png", {&Settings::replays}},
    {":camera", ORB_MOD_CAMERA, "Gives the TV a smooth or third-person view of its own. This can lower the frame rate in the headset.", "camera.png", {&Settings::camera}},
    {":maps", ORB_MOD_MAPS, "Experimental. Plays maps for Noodle Extensions, Mapping Extensions and Chroma. Heavy ones can crash the game. It also decides which maps OrBeats lets you install.", "maps.png",
     {&Settings::mods}},
    {":menus", ORB_MOD_MENUS, "Skips the health warning when the game starts, and hides the advertisement for music packs.", "menus.png", {&Settings::skipHealthWarning, &Settings::hidePromotion}},
    {":page", "Mods page", "The page next to the main menu in Beat Saber, where you change the options of all your mods in the headset.", "page.png", {&Settings::modsPage}},
};

// ---- What there is -----------------------------------------------------------------------------

std::vector<ModsPage::Item> ModsPage::items(bool all) const {
    std::vector<Item> out;
    auto pair = [&](const ModCard& mod, const std::vector<ModCard>& others) { return std::find_if(others.begin(), others.end(), [&](const ModCard& m) { return m.id == mod.id; }); };
    if (all) {
        for (const ModCard& mod : found) {
            const auto mine = pair(mod, own);
            out.push_back({nullptr, mod, mine == own.end() ? std::nullopt : std::optional(*mine), canRun(mod)});
        }
        return out;
    }
    for (const ModCard& mod : own) {
        const auto newest = pair(mod, found);
        const bool update = newest != found.end() && canRun(*newest) && (mod.version.empty() || isNewer(newest->version, mod.version));
        out.push_back({nullptr, update ? *newest : mod, mod, update});
    }
    for (const Included& part : INCLUDED) {
        Item item;
        item.included = &part;
        item.mod.id = part.id, item.mod.name = part.name, item.mod.description = part.text, item.mod.picture = platform::resource(part.picture);
        out.push_back(item);
    }
    return out;
}
std::optional<ModsPage::Item> ModsPage::find(const std::string& id) const {
    for (bool all : {false, true})
        for (const Item& item : items(all))
            if (item.mod.id == id) return item;
    return std::nullopt;
}
int ModsPage::updates() const {
    int count = 0;
    for (const Item& item : items(false)) count += item.newer();
    return count;
}
bool ModsPage::isOn(const Included& part) const {
    return std::any_of(part.switches.begin(), part.switches.end(), [&](bool Settings::*field) { return kit.settings.*field; });
}
std::string ModsPage::status() const {
    const int waiting = updates();
    return waiting ? plural(size_t(waiting), "update") : plural(own.size(), "mod");
}

// ---- Moving around -----------------------------------------------------------------------------

void ModsPage::reload() { own = loadMods(), kit.dirty = true; }
void ModsPage::opened() {
    reload();
    if (!loaded && !loading_) loadList();
}
void ModsPage::loadList() {
    loading_ = true, error.clear();
    kit.worker.run(
        [this](Http& http) {
            auto list = fetchMods(http);
            kit.worker.post([this, list = std::move(list)] { found = list, loading_ = false, loaded = true; });
        },
        [this](const std::string& why) { loading_ = false, error = why.empty() ? "Loading was stopped." : why; });
}
std::vector<BarItem> ModsPage::bar() {
    return {{"Browse", [this] { browsing = true; if (!loaded && !loading_) loadList(); }, browsing}, {"Installed", [this] { browsing = false; }, !browsing}};
}
void ModsPage::update(double seconds) {
    grids[browsing].update(kit, seconds);
    kit.dirty |= working || (browsing && loading_);  // Spinners turn.
}

void ModsPage::press(uint32_t button) {
    if (working) return;
    if (open) {
        const auto item = find(*open);
        if (button == CIRCLE || !item) return open.reset();
        const auto all = actions(*item);
        focus = std::clamp(focus, 0, int(all.size()) - 1);
        if (button == LEFT) focus = std::max(0, focus - 1);
        else if (button == RIGHT) focus = std::min(int(all.size()) - 1, focus + 1);
        else if (button == CROSS) all[size_t(focus)].run();
        return;
    }
    const auto all = items(browsing);
    Grid& grid = grids[browsing];
    grid.focus = std::clamp(grid.focus, 0, std::max(0, int(all.size()) - 1));
    if (top.press(button, bar(), grid.focus < COLUMNS, all.empty())) return;
    if (button == CROSS && all.empty() && !error.empty()) loadList();
    else if (button == CROSS && !all.empty()) open = all[size_t(grid.focus)].mod.id, focus = 0;
    else grid.move(button, int(all.size()));
}

// ---- Work --------------------------------------------------------------------------------------

std::vector<Action> ModsPage::actions(const Item& item) {
    std::vector<Action> out;
    if (item.included) out.push_back(isOn(*item.included) ? Action{"Turn off", [this, part = item.included] { turn(*part); }} : Action{"Turn on", [this, part = item.included] { turn(*part); }, true});
    else if (!item.mine && canRun(item.mod)) out.push_back({"Install", [this, mod = item.mod] { install(mod); }, true});
    else if (item.newer()) out.push_back({"Update", [this, mod = item.mod] { install(mod); }, true});
    if (item.mine) out.push_back({"Remove", [this, mod = *item.mine] { remove(mod); }});
    out.push_back({"Back", [this] { open.reset(); }});
    return out;
}
void ModsPage::turn(const Included& part) {
    const bool on = !isOn(part);
    for (bool Settings::*field : part.switches)
        if (kit.settings.*field != on) kit.flip(field);
}
void ModsPage::install(const ModCard& card) {
    working = true;
    kit.worker.run(
        [this, card](Http& http) {
            installMod(http, card, [this](size_t done, size_t total) { kit.worker.done = done, kit.worker.total = total; });
            kit.worker.post([this] { working = false, focus = 0, reload(); });
        },
        [this](const std::string& why) {
            working = false, reload();
            if (!why.empty()) kit.message("This mod can't be installed", sentence(why));
        });
}
void ModsPage::remove(const ModCard& mod) {
    kit.dialog = Dialog{"Remove this mod?", {"“" + mod.name + "” and its options will be deleted from this PS4."}, {}, {"Remove", "Cancel"}, [this, mod](int choice) {
                            if (choice) return;
                            try {
                                removeMod(mod.id);
                            } catch (const Refuse& e) {
                                kit.message("The mod was not removed", sentence(e.what()));
                            }
                            reload(), focus = 0;
                            if (!find(mod.id)) open.reset();
                        }, true};
}

// ---- Drawing -----------------------------------------------------------------------------------

void ModsPage::draw(Canvas& c) {
    if (open)
        if (const auto item = find(*open)) return drawDetail(c, *item);
    const auto all = items(browsing);
    Grid& grid = grids[browsing];
    std::vector<GridCard> cards;
    for (const Item& item : all) {
        const std::string tag = item.newer() ? "Update" : item.included ? (isOn(*item.included) ? "" : "Off") : browsing && item.mine ? "Installed" : "";
        cards.push_back({item.mod.name, item.included ? "Part of OrBeats" : item.mod.author, item.mod.picture, tag, Fit::Unknown, {}});
    }
    top.draw(kit, c, bar(), "");
    if (!cards.empty()) grid.draw(kit, c, cards, !top.active);
    else if (loading_) kit.spinner(c, Canvas::W / 2, 580, 30);
    else if (!error.empty()) kit.empty(c, "The list of mods can't be reached", error);
    else kit.empty(c, "No mods yet", "New ones will show up here.");
    kit.hints(c, {{CROSS, cards.empty() && !error.empty() ? "Try again" : "Open"}});
}

void ModsPage::drawDetail(Canvas& c, const Item& item) {
    const ModCard& mod = item.mod;
    kit.cover(c, mod.picture, MARGIN, 190, 480);
    const int x = MARGIN + 480 + 64, width = Canvas::W - MARGIN - x;
    int y = 236;
    for (const std::string& line : Canvas::wrap(kit.bold, 56, mod.name, width, 2)) c.text(kit.bold, 56, x, y, line, INK, width), y += 66;
    c.text(kit.medium, 34, x, y, item.included ? "Part of OrBeats" : mod.author.empty() ? "Copied here by hand" : "By " + mod.author, INK, width), y += 46;
    std::vector<std::string> facts;
    if (!mod.version.empty()) facts.push_back("Version " + mod.version);
    if (mod.bytes) facts.push_back(format("%zu KB", (mod.bytes + 1023) / 1024));
    if (!mod.license.empty()) facts.push_back(mod.license);
    if (!facts.empty()) c.text(kit.medium, 28, x, y, join(facts, " · "), MUTED, width), y += 48;
    for (const std::string& line : Canvas::wrap(kit.medium, 27, mod.description, width, 5)) c.text(kit.medium, 27, x, y, line, MUTED), y += 38;
    y = std::max(y + 20, 520);
    if (working) {
        kit.spinner(c, float(x + 26), float(y + 34), 22);
        c.text(kit.bold, 32, x + 74, y + 45, "Installing", INK);
        return kit.hints(c, {});
    }
    kit.buttons(c, x, y, actions(item), focus);
    y += 130;
    auto note = [&](const std::string& text, Color color) {
        for (const std::string& line : Canvas::wrap(kit.medium, 28, text, width)) c.text(kit.medium, 28, x, y, line, color), y += 40;
        y += 10;
    };
    if (item.included) note(isOn(*item.included) ? "On." : "Off.", isOn(*item.included) ? GREEN : MUTED);
    else if (item.mine) note(item.newer() ? "Version " + item.mine->version + " is installed." : "Installed.", GREEN);
    else if (!canRun(mod)) note("It needs OrBeats " + mod.needs + " or newer. Update OrBeats first.", AMBER);
    if (item.mine || (item.included && isOn(*item.included) && std::string(mod.id) != ":page")) note("Its options are on the Mods page in Beat Saber, left of the main menu.", MUTED);
    if (item.mine || item.included) note("Changes count from the next start of Beat Saber.", MUTED);
    if (!mod.origin.empty()) note("Based on " + mod.origin.substr(startsWith(mod.origin, "https://") ? 8 : 0), MUTED);
    kit.hints(c, {{CROSS, "Select"}, {CIRCLE, "Back"}});
}

}  // namespace orb
