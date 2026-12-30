// Setting OrBeats up, updating the plugin, news about versions, and removing everything again.
#pragma once
#include "kit.h"
#include "setup.h"

namespace orb {

class Upkeep {
public:
    explicit Upkeep(Kit& shared) : kit(shared) {}
    void start();
    void setUp();
    void checkUpdates();
    void updateApp();  // Downloads the new package and gives it to the PS4's installer.
    void askRemove();
    void tellNews();  // Shows it once, when there is something new.
    bool hasNews() const { return newsToTell; }
    bool newApp() const { return isNewer(setup.latestApp, APP_VERSION); }

    SetupState setup;
    bool working = false, checking = false, checked = false, updating = false;
    bool busy() const { return working || checking || updating; }
    std::string error;                       // Why updates could not be checked.
    std::function<void(bool first)> done;    // After setting up.
    std::function<void()> removed;
    std::function<void()> show;              // Opens the page where the progress is.

private:
    void reload();
    void save();
    void findNews();
    void giveToSystem();
    Kit& kit;
    News news;
    bool newsToTell = false, unfinished = false;  // unfinished: the PS4 took the package, but this is still the older app.
};

class SetupPage : public Page {  // The only page until everything is in place.
public:
    SetupPage(Kit& shared, Upkeep& state) : Page(shared), upkeep(state) {}
    void press(uint32_t button) override;
    void draw(Canvas& c) override;
    void update(double) override { kit.dirty |= upkeep.working; }
    bool holds() const override { return upkeep.working; }

private:
    Upkeep& upkeep;
};

}  // namespace orb
