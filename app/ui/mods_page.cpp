#include "mods_page.h"

#include <algorithm>

#include "library.h"
#include "map_mods.h"
#include "platform.h"
#include "setup.h"

namespace orb {

using namespace look;

// ---- What there is -----------------------------------------------------------------------------

std::vector<ModsPage::Item> ModsPage::items(bool all) const {
    std::vector<Item> out;
    auto pair = [&](const ModCard& mod, const std::vector<ModCard>& others) { return std::find_if(others.begin(), others.end(), [&](const ModCard& m) { return m.id == mod.id; }); };
    if (all) {
        for (const ModCard& mod : found) {
            const auto mine = pair(mod, own);
            const bool offer = canRun(mod, pluginVersion) && (mine == own.end() || (!mine->version.empty() && isNewer(mod.version, mine->version)));
            out.push_back({mod, mine == own.end() ? std::nullopt : std::optional(*mine), offer});
        }
        return out;
    }
    for (const ModCard& mod : own) {
        const auto newest = pair(mod, found);
        const bool newer = newest != found.end() && !mod.version.empty() && (isNewer(newest->version, mod.version) ||
            (!mod.problem.empty() && mod.version == newest->version && mod.sha256 == newest->sha256));
        out.push_back({newer ? *newest : mod, mod, newer && canRun(*newest, pluginVersion)});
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
std::string ModsPage::status() const {
    const int waiting = updates();
    return waiting ? plural(size_t(waiting), "update") : plural(own.size(), "mod");
}

// ---- Moving around -----------------------------------------------------------------------------

void ModsPage::reload() {
    own = loadMods();
    pluginVersion = checkSetup().plugin.installed;
    kit.dirty = true;
}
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
std::vector<BarItem> ModsPage::views() {
    if (open || selection.on) return {};
    auto tabs = bar();
    tabs.resize(2);  // L2/R2 switch views, never run actions.
    return tabs;
}
std::vector<BarItem> ModsPage::bar() {
    std::vector<BarItem> result{{"Browse", [this] { browsing = true; if (!loaded && !loading_) loadList(); }, browsing}, {"Installed", [this] { browsing = false; }, !browsing}};
    const int count = updates();
    if (count) result.push_back({format("Update all (%d)", count), [this] {
        std::vector<ModCard> pending;
        for (const Item& item : items(false)) if (item.newer()) pending.push_back(item.mod);
        if (!pending.empty()) askInstall(pending);
    }, false, SQUARE});
    if (browsing) result.push_back({"Make a mod", [this] {
        kit.message("Make a mod", "Find the SDK and porting guide at github.com/Wkrotik/orbeats-mods. Submit a pull request for review to share your mod here.");
    }, false, TRIANGLE});
    return result;
}
void ModsPage::update(double seconds) {
    grids[browsing].update(kit, seconds);
    kit.dirty |= working || (browsing && loading_);  // Spinners turn.
}

void ModsPage::press(uint32_t button) {
    if (working) {
        if (button == CIRCLE && !batch.titles.empty()) kit.worker.cancel = true;
        return;
    }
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
    if (selection.press(button, cards(all), [this] { useSelected(); })) return void(top.active &= !selection.on);
    if (selection.on) return grid.move(button, int(all.size()));
    if (top.press(button, bar(), grid.focus < COLUMNS, all.empty())) return;
    if (button == CROSS && all.empty() && !error.empty()) loadList();
    else if (button == CROSS && !all.empty()) open = all[size_t(grid.focus)].mod.id, focus = 0;
    else grid.move(button, int(all.size()));
}

Selection::Cards ModsPage::cards(const std::vector<Item>& all) const {
    Selection::Cards out;
    for (const Item& item : all)
        if (browsing ? item.offered() : item.mine.has_value()) out.ids.push_back(item.mod.id);
    if (const size_t at = size_t(grids[browsing].focus); at < all.size()) out.focused = all[at].mod.id;
    return out;
}

static long songsWith(unsigned mod) {
    try {
        const std::vector<Entry> songs = loadLibrary();
        return std::count_if(songs.begin(), songs.end(), [&](const Entry& song) { return mod == ~0u || (song.mods & mod) != 0; });
    } catch (const Refuse&) {
        return 0;
    }
}

// ---- Work --------------------------------------------------------------------------------------

std::vector<Action> ModsPage::actions(const Item& item) {
    std::vector<Action> out;
    if (!item.mine && item.offered()) out.push_back({"Install", [this, mod = item.mod] { install(mod); }, true});
    else if (item.newer() || (item.mine && !item.mine->problem.empty() && item.canUpdate))
        out.push_back({item.newer() ? "Update" : "Repair", [this, mod = item.mod] { install(mod); }, true});
    if (item.mine) out.push_back({"Remove", [this, mod = *item.mine] { remove(mod); }});
    out.push_back({"Back", [this] { open.reset(); }});
    return out;
}
void ModsPage::install(const ModCard& card) {
    if (!card.dependencies.empty() || !card.component.empty()) return askInstall({card});
    working = true;
    kit.worker.run(
        [this, card](Http& http) {
            installMod(card, downloadMod(http, card, [this](size_t done, size_t total) { kit.worker.done = done, kit.worker.total = total; }));
            kit.worker.post([this] { working = false, focus = 0, reload(); });
        },
        [this](const std::string& why) {
            working = false, reload();
            if (!why.empty()) kit.message("This mod can't be installed", sentence(why));
        });
}
void ModsPage::useSelected() {
    std::vector<ModCard> chosen, newer;
    for (const Item& item : items(browsing)) {
        if (!selection.marked.count(item.mod.id) || (browsing ? !item.offered() : !item.mine)) continue;
        chosen.push_back(browsing ? item.mod : *item.mine);
        if (item.newer()) newer.push_back(item.mod);
    }
    if (chosen.empty()) return;
    if (browsing) return askInstall(chosen);
    if (newer.empty()) return removeAll(chosen);
    kit.menu(plural(chosen.size(), "mod") + " selected", {{"Update " + plural(newer.size(), "mod"), [this, newer] { askInstall(newer); }}, {"Remove " + plural(chosen.size(), "mod"), [this, chosen] { removeAll(chosen); }}});
}
void ModsPage::askInstall(const std::vector<ModCard>& requested) {
    std::vector<ModCard> mods;
    try { mods = planMods(requested, found, own, pluginVersion); }
    catch (const Refuse& e) { return kit.message("Cannot install these mods", sentence(e.what())); }
    installAll(mods);  // What there is to say about a mod is on its page. Nobody has to confirm it.
}
void ModsPage::installAll(const std::vector<ModCard>& mods) {
    std::vector<std::string> titles;
    for (const ModCard& mod : mods) titles.push_back(mod.name);
    selection.stop();
    working = true;
    auto files = std::make_shared<std::vector<ModFiles>>(mods.size());
    BatchSteps steps;
    steps.fetch = [mods, files](Http& http, size_t i, const Http::Progress& progress) { (*files)[i] = downloadMod(http, mods[i], progress); };
    steps.store = [mods, files](Http&, size_t i, Pipeline&) { installMod(mods[i], std::exchange((*files)[i], {})); };
    runBatch(kit, batch, titles, 0, steps, [this](const Batch& result) {
        working = false, batch = {}, reload();
        std::vector<std::string> text;
        if (result.done) text.push_back(result.done == 1 ? "It works the next time you start Beat Saber." : "They work the next time you start Beat Saber.");
        for (const std::string& remark : result.remarks("")) text.push_back(remark);
        if (text.empty()) text.push_back("Nothing was changed.");
        kit.dialog = Dialog{result.title("mod"), text, result.left, {"OK"}, {}, !result.stopped.empty()};
    });
}

// Songs that can't be played without this mod.
static std::string lossOf(const ModCard& mod) {
    if (contains(mod.provides, std::string("songs")))
        if (const long mine = songsWith(~0u)) return format("Your %ld song%s on this PS4, but Beat Saber doesn't show %s without this mod.", mine, mine == 1 ? " stays" : "s stay", mine == 1 ? "it" : "them");
    if (contains(mod.provides, std::string("models.sabers"))) return "Your models stay on this PS4, but Beat Saber doesn't show them without this mod.";
    if (contains(mod.provides, std::string("playlists"))) return "Your playlists stay on this PS4, but Beat Saber doesn't show them without this mod.";
    if (contains(mod.provides, std::string("settings"))) return "Your mods keep their options, but you can't change them in Beat Saber without this mod.";
    for (const MapMod& one : MAP_MODS)
        if (one.id == mod.id && one.bit & NEEDED_MODS)
            if (const long need = songsWith(one.bit)) return format("%ld of your songs need%s ", need, need == 1 ? "s" : "") + mod.name + ". Beat Saber leaves " + (need == 1 ? "it" : "them") + " out until you install it again.";
    return "";
}
void ModsPage::removeAll(const std::vector<ModCard>& requested) {
    if (requested.size() == 1) return remove(requested[0]);
    std::vector<ModCard> mods;
    try { mods = planRemoval(requested, own); }
    catch (const Refuse& e) { return kit.message("Cannot remove these mods", sentence(e.what())); }
    std::vector<std::string> text{"These mods and their options will be deleted from this PS4."}, names;
    for (const ModCard& mod : mods) {
        names.push_back(mod.name);
        if (const std::string loss = lossOf(mod); !loss.empty()) text.push_back(loss);
    }
    kit.dialog = Dialog{format("Remove %zu mods?", mods.size()), text, names, {format("Remove %zu mods", mods.size()), "Cancel"}, [this, mods](int choice) {
                            if (choice) return;
                            std::vector<std::string> kept;
                            for (const ModCard& mod : mods) {
                                try {
                                    removeMod(mod.id);
                                } catch (const Refuse& e) {
                                    kept.push_back(mod.name + ": " + sentence(e.what()));
                                }
                            }
                            selection.stop(), reload();
                            if (!kept.empty()) kit.dialog = Dialog{plural(kept.size(), "mod") + " could not be removed", {}, kept, {"OK"}, {}, true};
                        }, true};
}
void ModsPage::remove(const ModCard& mod) {
    std::vector<std::string> text{"“" + mod.name + "” and its options will be deleted from this PS4."};
    if (const std::string loss = lossOf(mod); !loss.empty()) text.push_back(loss);
    kit.dialog = Dialog{"Remove this mod?", text, {}, {"Remove", "Cancel"}, [this, mod](int choice) {
                            if (choice) return;
                            try {
                                removeMod(mod.id);
                            } catch (const Refuse& e) {
                                kit.message("The mod was not removed", sentence(e.what()));
                            }
                            selection.stop(), reload(), focus = 0;
                            if (!find(mod.id)) open.reset();
                        }, true};
}

// ---- Drawing -----------------------------------------------------------------------------------

void ModsPage::draw(Canvas& c) {
    if (open)
        if (const auto item = find(*open)) return drawDetail(c, *item);
    const auto all = items(browsing);
    Grid& grid = grids[browsing];
    const Selection::Cards choice = cards(all);
    std::vector<GridCard> list;
    for (const Item& item : all) {
        const std::string tag = item.mine && (!item.mine->problem.empty() || item.mine->failedStart) ? "Check" : item.newer() ? "Update" : browsing && item.mine ? "Installed" : "";
        list.push_back({item.mod.name, item.mod.author, item.mod.picture, tag, Fit::Unknown, selection.mark(item.mod.id, contains(choice.ids, item.mod.id))});
    }
    if (selection.on) selection.draw(kit, c, "mod", "");
    else top.draw(kit, c, bar(), "");
    if (!list.empty()) grid.draw(kit, c, list, !top.active);
    else if (loading_) kit.spinner(c, Canvas::W / 2, 580, 30);
    else if (!error.empty()) kit.empty(c, "The list of mods can't be reached", error);
    else kit.empty(c, "No mods yet", "New ones will show up here.");
    if (working) return batch.draw(kit, c);
    if (selection.on) {
        const Item* here = size_t(grid.focus) < all.size() ? &all[size_t(grid.focus)] : nullptr;
        const std::string why = !here || contains(choice.ids, choice.focused) ? "" : here->mine ? "Already installed" : "Needs OrBeats " + here->mod.needs + " or newer";
        const bool updates = std::any_of(all.begin(), all.end(), [&](const Item& item) { return item.newer() && selection.marked.count(item.mod.id); });
        const std::string count = plural(selection.marked.size(), "mod");
        return selection.drawHints(kit, c, choice, browsing ? "Install " + count : updates ? "Update or remove" : "Remove " + count, why);
    }
    Hints hints{{CROSS, list.empty() && !error.empty() ? "Try again" : "Open"}};
    if (!choice.ids.empty()) hints.push_back({OPTIONS, "Select several"});
    kit.hints(c, hints);
}

void ModsPage::drawDetail(Canvas& c, const Item& item) {
    const ModCard& mod = item.mod;
    kit.cover(c, mod.picture, MARGIN, 190, 480);
    const int x = MARGIN + 480 + 64, width = Canvas::W - MARGIN - x;
    int y = 236;
    for (const std::string& line : Canvas::wrap(kit.bold, 56, mod.name, width, 2)) c.text(kit.bold, 56, x, y, line, INK, width), y += 66;
    c.text(kit.medium, 34, x, y, mod.author.empty() ? "Copied here by hand" : "By " + mod.author, INK, width), y += 46;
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
    if (!mod.warning.empty()) note(mod.warning, AMBER);
    if (item.mine && !item.mine->problem.empty()) note(item.mine->problem + ".", AMBER);
    else if (item.mine) note(item.mine->version != mod.version ? "Version " + item.mine->version + " is installed." : "Installed.", GREEN);
    if (item.mine && item.mine->failedStart) note("Failed to start in the last game log. See /data/orbeats/logs/game.txt.", AMBER);
    std::vector<std::string> needs;
    for (const auto& [id, version] : mod.dependencies) needs.push_back(id + " " + version + "+");
    if (!needs.empty()) note("Requires: " + join(needs, ", "), MUTED);
    if (!mod.needs.empty() && !canRun(mod, pluginVersion)) note("Needs plugin " + mod.needs + " or newer. Check for updates in Settings.", AMBER);
    if (mod.options && !provided("settings") && mod.id != "mod-settings") note("Install Mod Settings, too, to change its options in Beat Saber.", MUTED);
    else if (item.mine && mod.options) note("Its options are on the Mods page in Beat Saber, left of the main menu.", MUTED);
    if (!mod.origin.empty()) note("Based on " + mod.origin.substr(startsWith(mod.origin, "https://") ? 8 : 0), MUTED);
    kit.hints(c, {{CROSS, "Select"}, {CIRCLE, "Back"}});
}

}  // namespace orb
