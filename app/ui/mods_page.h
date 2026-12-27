// Mods: from the mod repository, and the ones on this PS4 with those that are part of OrBeats.
#pragma once
#include "batch.h"
#include "mods.h"
#include "selection.h"

namespace orb {

class ModsPage : public Page {
public:
    explicit ModsPage(Kit& shared) : Page(shared) {}
    void press(uint32_t button) override;
    void draw(Canvas& c) override;
    void update(double seconds) override;
    void opened() override;
    void left() override { open.reset(), selection.stop(), top.active = false; }
    void reload() override;
    std::vector<BarItem> views() override;
    bool holds() const override { return working; }
    bool attention() const override { return updates() > 0; }
    std::string status() const override;

private:
    struct Included;  // A part of the OrBeats plugin that is shown as a mod.
    static const std::vector<Included> INCLUDED;
    struct Item {     // What one card stands for.
        const Included* included = nullptr;
        ModCard mod;                      // The newest version that is known.
        std::optional<ModCard> mine;      // The one on this PS4.
        bool newer() const { return mine && mod.version != mine->version && canUpdate; }
        bool canUpdate = false;
        bool offered() const { return !included && (mine ? newer() : canUpdate); }  // To install or update.
    };
    std::vector<Item> items(bool all) const;  // From the repository, or on this PS4.
    std::optional<Item> find(const std::string& id) const;
    int updates() const;
    bool isOn(const Included& part) const;

    std::vector<BarItem> bar();
    void loadList();
    std::vector<Action> actions(const Item& item);
    Selection::Cards cards(const std::vector<Item>& items) const;
    void useSelected();  // Installs, updates or removes them.
    void install(const ModCard& card);
    void askInstall(const std::vector<ModCard>& mods);
    void installAll(const std::vector<ModCard>& mods);
    void removeAll(const std::vector<ModCard>& mods);
    void remove(const ModCard& mod);
    void drawDetail(Canvas& c, const Item& item);

    bool browsing = true;
    Bar top;
    Grid grids[2];
    Selection selection;
    std::vector<ModCard> found, own;
    std::string pluginVersion;  // Snapshot for drawing. Installation checks the file again.
    bool loading_ = false, loaded = false;
    std::string error;
    std::optional<std::string> open;  // The id of the open page.
    int focus = 0;
    bool working = false;  // On one, or on all of the batch.
    Batch batch;
};

}  // namespace orb
