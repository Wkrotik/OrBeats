// The app: its sections and what surrounds them. The same code runs on the PS4 and, for tests, on a computer.
#pragma once
#include "maps_page.h"
#include "models_page.h"
#include "mods_page.h"
#include "settings_page.h"

namespace orb {

class App {
public:
    App();
    void update(uint32_t held, double seconds);  // Every frame, with the buttons that are down.
    void point(const Pointer& pointer, bool click);  // Before update(). A pointer that is off is hidden.
    bool draw(Canvas& canvas);                   // False when the picture on screen is still right.
    bool working(bool pictures = true);          // Something is loading or being installed.

    // The system keyboard belongs to the platform: open it when this gives something, then call typed().
    const std::optional<Kit::Keyboard>& keyboard() const { return kit.keyboard; }
    void typed(const std::optional<std::string>& text);
    void useMove(bool on) { kit.dirty |= on != kit.moveInUse, kit.moveInUse = on; }  // Which controller the hints are for.
    void message(const std::string& title, const std::string& text) { kit.message(title, text); }

private:
    void press(uint32_t button);
    void openSection(int next);
    void openView(int step);
    void drawHeader(Canvas& c);
    Page& page() { return ready() ? *sections[section].page : first; }
    bool ready() const { return upkeep.setup.ready(); }

    Picture logo;
    double repeatAt = 0;
    uint32_t before = 0;
    int section = 0;

    Kit kit;
    Upkeep upkeep;
    SetupPage first;
    MapsPage maps;
    ModelsPage models;
    ModsPage mods;
    SettingsPage settings;
    struct Section {
        const char* name;
        Page* page;
    } sections[4];

    Worker quiet, worker;  // The last ones, so that they end first: a running job still uses the others.
};

}  // namespace orb
