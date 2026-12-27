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

void Upkeep::start() {
    reload();
    news = loadNews();
    if (isNewer(news.app, APP_VERSION)) setup.latestApp = news.app, newsToTell = news.told != news.app;
    const int64_t today = platform::unixTime();
    if (!setup.ready()) return;
    if (news.checked > 0 && news.checked <= today && today - news.checked < 20 * 3600) {
        setup.plugin.latest = news.plugin;
        return;
    }
    kit.quiet.run(
        [this, today](Http& http) {
            SetupState state;
            fetchLatest(http, state);
            kit.quiet.post([this, today, state] {
                if (!setup.ready() || working || checking || checked) return;
                news.checked = today, news.app = setup.latestApp = state.latestApp;
                news.plugin = setup.plugin.latest = state.plugin.latest;
                newsToTell = newApp() && news.told != news.app;
                try {
                    saveNews(news);
                } catch (const Refuse&) {  // It asks again next time.
                }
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
                try {
                    saveNews(news);
                } catch (const Refuse&) {  // The offer still works this session.
                }
            });
        },
        [this](const std::string& why) { checking = false, error = why; });
}

void Upkeep::askRemove() {
    kit.dialog = Dialog{"Remove OrBeats from this PS4?", {"Beat Saber goes back to how it was. This deletes the plugin and the folder " + HOME + " with:"},
                        {"All your songs and playlists", "All models, including notes and files you copied yourself", "Your replays, camera files and settings"}, {"Remove everything", "Cancel"},
                        [this](int choice) {
                            if (choice) return;
                            working = true;
                            kit.worker.run(
                                [this](Http&) {
                                    removeEverything();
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
    news.told = setup.latestApp;
    try {
        saveNews(news);
    } catch (const Refuse&) {
    }
    kit.message("OrBeats Manager " + setup.latestApp + " is available", "You have " APP_VERSION ". Get the new package from github.com/Wkrotik/Orbeats and install it over this one. Your songs stay.", false);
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
