// Mods: from the mod repository, and the ones on this PS4 with those that are part of OrBeats.
#pragma once
#include "kit.h"
#include "mods.h"

namespace orb {

class ModsPage : public Page {
public:
    explicit ModsPage(Kit& shared) : Page(shared) {}
    void press(uint32_t button) override;
    void draw(Canvas& c) override;
    void update(double seconds) override;
    void opened() override;
    void left() override { open.reset(), top.active = false; }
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
    };
    std::vector<Item> items(bool all) const;  // From the repository, or on this PS4.
    std::optional<Item> find(const std::string& id) const;
    int updates() const;
    bool isOn(const Included& part) const;

    std::vector<BarItem> bar();
    void loadList();
    std::vector<Action> actions(const Item& item);
    void install(const ModCard& card);
    void remove(const ModCard& mod);
    void drawDetail(Canvas& c, const Item& item);

    bool browsing = true;
    Bar top;
    Grid grids[2];
    std::vector<ModCard> found, own;
    bool loading_ = false, loaded = false;
    std::string error;
    std::optional<std::string> open;  // The id of the open page.
    int focus = 0;
    bool working = false;
};

}  // namespace orb
