// Mods and Settings: two lists of options.
#pragma once
#include "mod_options.h"
#include "upkeep.h"

namespace orb {

// What OrBeats adds to the game. The names and their order are those of the Mods page in the game (plugin/include/mod_list.h).
class ModsPage : public Page {
public:
    explicit ModsPage(Kit& shared) : Page(shared) {}
    void press(uint32_t button) override { list.press(button, rows()); }
    void draw(Canvas& c) override;
    void update(double seconds) override { list.update(kit, rows(), seconds); }
    void opened() override { reload(); }
    void reload() override;

private:
    std::vector<OptionRow> rows();
    OptionRow turn(const char* group, const char* title, const char* text, bool Settings::*field);
    OptionRow pick(const char* title, const char* none, const std::vector<std::string>& files, std::string ModOptions::*field);
    void change(const std::function<void(ModOptions&)>& how);
    Options list;
    ModOptions options;
    std::vector<std::string> models[3], cameras;
};

// The app's own settings.
class SettingsPage : public Page {
public:
    SettingsPage(Kit& shared, Upkeep& state) : Page(shared), upkeep(state) {}
    void press(uint32_t button) override { list.press(button, rows()); }
    void draw(Canvas& c) override;
    void update(double seconds) override;
    bool holds() const override { return upkeep.working; }
    bool attention() const override { return upkeep.newApp(); }

private:
    std::vector<OptionRow> rows();
    Options list;
    Upkeep& upkeep;
};

}  // namespace orb
