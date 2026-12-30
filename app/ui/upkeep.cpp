#include "upkeep.h"

#include "former_parts.h"
#include "home.h"
#include "platform.h"

namespace orb {

using namespace look;

void Upkeep::reload() {
    const std::string latest = setup.plugin.latest, latestApp = setup.latestApp;
    try {
        setup = checkSetup();
    } catch (const Refuse& e) {
        setup = {};
        setup.problem = e.what();
    }
    setup.plugin.latest = latest, setup.latestApp = latestApp;
    kit.dirty = true;
}

void Upkeep::save() {
    try {
        saveNews(news);
    } catch (const Refuse& e) {  // Only the notices suffer.
        platform::log(std::string("news were not saved: ") + e.what());
    }
}
// One notice for each version. The app brings a plugin of its own, so it goes first.
void Upkeep::findNews() {
    const std::string plugin = setup.plugin.offer();
    newsToTell = newApp() ? news.told != setup.latestApp : setup.ready() && !plugin.empty() && news.toldPlugin != plugin;
}

void Upkeep::start() {
    reload();
    news = loadNews();
    if (isNewer(news.app, APP_VERSION)) setup.latestApp = news.app;
    if (!news.pending.empty()) {
        if (isNewer(news.pending, APP_VERSION)) unfinished = true;
        else platform::removeFile(appPackage(news.pending)), news.pending.clear(), save();  // It is installed: this is the new app.
    }
    const int64_t today = platform::unixTime();
    if (!setup.ready()) return;
    if (news.checked > 0 && news.checked <= today && today - news.checked < 20 * 3600) {
        setup.plugin.latest = news.plugin;
        findNews();
        return;
    }
    findNews();
    kit.quiet.run(
        [this, today](Http& http) {
            SetupState state;
            fetchLatest(http, state);
            kit.quiet.post([this, today, state] {
                if (!setup.ready() || busy() || checked) return;
                news.checked = today, news.app = setup.latestApp = state.latestApp;
                news.plugin = setup.plugin.latest = state.plugin.latest;
                findNews();
                save();
            });
        },
        {});  // Offline: nobody asked for it.
}

void Upkeep::setUp() {
    working = true;
    kit.worker.run(
        [this, state = setup](Http& http) mutable {
            const std::vector<std::string> former = formerParts(state.plugin.installed);
            installPlugin(&http, state);
            kit.worker.post([this, first = state.plugin.installed.empty(), missing = bringFormerParts(http, former)] {
                working = false;
                reload();
                kit.settings = loadSettings();
                if (done) done(first);
                if (!missing.empty()) kit.message("Some parts of OrBeats are mods of their own now", "These could not be downloaded: " + missing + ". You can install them under Mods.");
            });
        },
        [this](const std::string& why) {
            working = false;
            reload();
            setup.plugin.latest.clear();  // A stale offer must not hide Check for updates.
            kit.message("Setup did not finish", sentence(why));
        });
}

void Upkeep::checkUpdates() {
    checking = true;
    error.clear();
    kit.worker.run(
        [this](Http& http) {
            SetupState state;
            fetchLatest(http, state);
            kit.worker.post([this, state] {
                setup.plugin.latest = state.plugin.latest, setup.latestApp = state.latestApp;
                checking = false, checked = true;
                newsToTell = false;
                news.checked = platform::unixTime(), news.app = state.latestApp, news.plugin = state.plugin.latest;
                save();
            });
        },
        [this](const std::string& why) { checking = false, error = why; });
}

void Upkeep::updateApp() {
    if (busy()) return;
    updating = true;
    error.clear();
    kit.worker.done = kit.worker.total = 0;
    kit.dirty = true;
    kit.worker.run(
        [this, wanted = setup.latestApp](Http& http) {
            downloadApp(http, wanted, [this](size_t loaded, size_t all) { kit.worker.done = loaded, kit.worker.total = all; });
            kit.worker.post([this, wanted] {
                if (!news.pending.empty() && news.pending != wanted) platform::removeFile(appPackage(news.pending));
                news.pending = wanted, news.told.clear();  // It asks again if this is still the older app next time.
                save();
                giveToSystem();
            });
        },
        [this](const std::string& why) {
            updating = false;
            kit.message("The update was not installed", sentence(why));
        });
}

void Upkeep::giveToSystem() {
    kit.worker.run(
        [this, version = news.pending](Http&) {
            installApp(version);
            kit.worker.post([this, version] {
                updating = false;
                kit.dialog = Dialog{"The PS4 is installing OrBeats Manager " + version,
                                    {"This app has to be closed for that. Open it again when the PS4 says that the installation is done. It only takes a moment."}, {},
                                    {"Close OrBeats", "Later"}, [](int choice) { if (!choice) platform::closeApp(); }};
            });
        },
        [this, version = news.pending](const std::string& why) {
            updating = false;
            kit.dialog = Dialog{"One more step for OrBeats Manager " + version,
                                {"The PS4 did not take the update from this app. " + sentence(why), "The new package is on this PS4, so you can install it with GoldHEN:"},
                                {"Close OrBeats.", "On the home screen, open Settings, then Debug Settings, Game and Package Installer.", "Choose " + appPackage(version) + "."},
                                {"Close OrBeats", "Later"}, [](int choice) { if (!choice) platform::closeApp(); }};
        });
}

void Upkeep::askRemove() {
    kit.dialog = Dialog{"Remove OrBeats from this PS4?", {"Beat Saber goes back to how it was. This deletes the plugin and the folder " + HOME + " with:"},
                        {"All your songs and playlists", "All models, including notes and files you copied yourself", "Your replays, camera files and settings"}, {"Remove everything", "Cancel"},
                        [this](int choice) {
                            if (choice) return;
                            working = true;
                            kit.worker.run(
                                [this, pending = news.pending](Http&) {
                                    removeEverything();
                                    if (!pending.empty()) platform::removeFile(appPackage(pending));  // An update that was not installed.
                                    kit.worker.post([this] {
                                        working = false;
                                        reload();
                                        news = {}, newsToTell = false;
                                        setup.plugin.latest.clear();
                                        kit.settings = {};
                                        if (removed) removed();
                                        kit.message("OrBeats is removed", "To delete this app too, press the Options button on it on the home screen and choose Delete. To start again, install the plugin here.", false);
                                    });
                                },
                                [this](const std::string& why) {
                                    working = false;
                                    reload();
                                    kit.message("Not everything was removed", sentence(why));
                                });
                        }, true};
}

void Upkeep::tellNews() {
    newsToTell = false;
    kit.dirty = true;
    if (newApp()) {
        const std::string version = setup.latestApp;
        const bool again = unfinished && news.pending == version;
        news.told = version;
        save();
        std::vector<std::string> text{"You have " APP_VERSION ". Your songs, mods and settings stay."};
        if (again) text = {"The PS4 has not finished installing it. You still have " APP_VERSION ".", "If it does not appear by itself, close OrBeats and choose " + appPackage(version) + " in Settings > Debug Settings > Game > Package Installer."};
        kit.dialog = Dialog{again ? "OrBeats Manager " + version + " is not installed yet" : "OrBeats Manager " + version + " is available", text, {},
                            {again ? "Try again" : "Install the update", "Close"}, [this](int choice) {
                                if (choice) return;
                                if (show) show();
                                updateApp();
                            }};
        return;
    }
    const std::string version = news.toldPlugin = setup.plugin.offer();
    save();
    kit.dialog = Dialog{"A new OrBeats plugin is available", {"You have " + setup.plugin.installed + ", the new one is " + version + ". It starts your mods in Beat Saber. Close Beat Saber first. Your songs, mods and settings stay."}, {},
                        {"Install the update", "Close"}, [this](int choice) {
                            if (choice || busy()) return;
                            if (show) show();
                            setUp();
                        }};
}

// ---- The first page ----------------------------------------------------------------------------

void SetupPage::press(uint32_t button) {
    if (button == CROSS && !upkeep.working) upkeep.setUp();
}
void SetupPage::draw(Canvas& c) {
    const PluginState& p = upkeep.setup.plugin;
    const bool first = p.installed.empty();
    c.text(kit.bold, 44, MARGIN, 208, first ? "Set up OrBeats" : "Update OrBeats' plugin", INK);
    const std::string text = first ? "Beat Saber needs the OrBeats plugin for your songs, models and mods. GoldHEN loads it when the game starts. Everything goes into one folder on this PS4, " + HOME + ", and you can remove it again in Settings."
                             : p.fits ? "Version " + p.installed + " of the plugin is turned off, or listed together with an older part."
                                      : "Version " + p.installed + " of the plugin is too old for this app. Your songs, models, replays and settings stay, and move into one folder: " + HOME + ".";
    int y = 268;
    for (const std::string& line : Canvas::wrap(kit.medium, 30, text, 1400)) c.text(kit.medium, 30, MARGIN, y, line, MUTED), y += 44;
    y += 16;
    if (upkeep.working) {
        kit.spinner(c, MARGIN + 28, float(y + 38), 22);
        c.text(kit.bold, 32, MARGIN + 76, y + 49, first ? "Installing" : "Updating", INK);
    } else {
        kit.button(c, MARGIN, y, first ? "Install the plugin" : "Update the plugin", true, true);
    }
    y += 128;
    for (const std::string& line : Canvas::wrap(kit.medium, 28, upkeep.setup.problem, WIDTH)) c.text(kit.medium, 28, MARGIN, y, line, RED), y += 40;
    kit.hints(c, {{CROSS, "Select"}});
    kit.note(c, "OrBeats Manager " APP_VERSION);
}

}  // namespace orb
