// Settings: the app's own. What belongs to a mod is set on the Mods page in Beat Saber.
#pragma once
#include "upkeep.h"

namespace orb {

class SettingsPage : public Page {
public:
    SettingsPage(Kit& shared, Upkeep& state) : Page(shared), upkeep(state) {}
    void press(uint32_t button) override { list.press(button, rows()); }
    void draw(Canvas& c) override;
    void update(double seconds) override;
    bool holds() const override { return upkeep.working; }
    bool attention() const override { return upkeep.newApp() || !upkeep.setup.plugin.offer().empty(); }

private:
    std::vector<OptionRow> rows();
    Options list;
    Upkeep& upkeep;
};

}  // namespace orb
