#include "app.h"

#include <algorithm>
#include <cmath>

namespace orb {

namespace {

constexpr Color BACKGROUND = 0xFF151517, PANEL = 0xFF1F1F22, RAISED = 0xFF2D2D31, INK = 0xFFF5F5F6, MUTED = 0xFFAAAAB1, LINE = 0xFF34343A;
constexpr Color BLUE = 0xFF4A9DFF, ON_BLUE = 0xFF06121F, RED = 0xFFFF7480, AMBER = 0xFFF3BE62, GREEN = 0xFF6FD6A0;
constexpr int MARGIN = 96, WIDTH = Canvas::W - 2 * MARGIN;
constexpr int COLUMNS = 6, COVER = 263, GAP = 30, ROW = COVER + 108;
constexpr int TOP = 262, BOTTOM = 984;  // Of the scrolling area.

Color difficultyColor(const std::string& chart) {
    static const std::pair<const char*, Color> COLORS[] = {{"Easy", 0xFF6FD6A0}, {"Normal", 0xFF74BDFF}, {"Hard", 0xFFFFB060}, {"Expert", 0xFFFF858F}, {"Expert+", 0xFFD3A2FF}};
    for (auto [name, color] : COLORS)
        if (chart == name || endsWith(chart, std::string(" ") + name)) return color;
    return MUTED;
}
std::string megabytes(size_t bytes) { return format(bytes < 9'950'000 ? "%.1f MB" : "%.0f MB", double(bytes) / 1e6); }
size_t sizeOf(const Entry& e) { return size_t(e.bundle.bytes) + e.cover.bytes + e.preview.bytes; }
std::string plural(size_t n, const char* word) { return format("%zu %s%s", n, word, n == 1 ? "" : "s"); }
Bytes asset(const char* name) {
    auto file = platform::readFile(platform::resource(name), 16 << 20);
    if (!file) throw Refuse(std::string("The app is damaged: it is missing ") + name + ".");
    return *file;
}
std::string sentence(std::string text) {  // Converter reasons start in lower case and have no full stop.
    if (!text.empty()) text[0] = char(toupper(uint8_t(text[0])));
    if (!text.empty() && !strchr(".!?", text.back())) text += '.';
    return text;
}

}  // namespace

App::App() : medium(asset("archivo-medium.ttf")), bold(asset("archivo-bold.ttf")), headerLogo(toPicture(decodeImage(asset("header.png")))) {
    settings = loadSettings();
    reloadLibrary();
    reloadSetup();
    startSearch();
}
App::~App() = default;

bool App::working() { return worker.busy() || covers.loading() || checks.working(); }

// ---- Input -------------------------------------------------------------------------------------

void App::update(uint32_t held, double seconds) {
    now += seconds;
    uint32_t fresh = held & ~before;
    before = held;
    constexpr uint32_t ARROWS = UP | DOWN | LEFT | RIGHT;
    if (fresh & ARROWS) repeatAt = now + 0.38;
    else if (held & ARROWS && now >= repeatAt) fresh |= held & ARROWS, repeatAt = now + 0.085;
    for (uint32_t bit = 1; bit <= R1; bit <<= 1)
        if (fresh & bit) press(bit), dirty = true;
    dirty |= worker.collect();
    dirty |= covers.changed();
    if (checks.changed()) refreshShown(), dirty = true;
    if (tab == DISCOVER && searchError.empty() && focus() + 3 * COLUMNS >= int(shown.size())) loadMore();

    int row = tab == SETTINGS ? 0 : focus() / COLUMNS;
    double wanted = std::max(0, (row + 1) * ROW - 22 - (BOTTOM - TOP)), low = row * ROW, &at = scrollOf[tab];
    double target = at < wanted ? wanted : at > low ? low : at, step_ = (target - at) * std::min(1.0, seconds * 16);
    if (std::fabs(target - at) < 0.6) step_ = target - at;
    if (step_ != 0) at += step_, dirty = true;
    if (step != Step::None || settingUp || searching || checkingUpdates) dirty = true;  // Spinners turn.
}

void App::press(uint32_t button) {
    if (dialog) {
        int last = int(dialog->buttons.size()) - 1;
        if (button == LEFT) dialog->focus = std::max(0, dialog->focus - 1);
        else if (button == RIGHT) dialog->focus = std::min(last, dialog->focus + 1);
        else if (button == UP) dialog->scroll = std::max(0, dialog->scroll - 1);
        else if (button == DOWN) ++dialog->scroll;
        else if (button == CROSS || button == CIRCLE) {
            auto chosen = std::move(dialog->chosen);
            int choice = button == CROSS ? dialog->focus : last;
            dialog.reset();
            if (chosen) chosen(choice);
        }
        return;
    }
    if (step != Step::None) {  // Only a download can be stopped.
        if (button == CIRCLE && step == Step::Downloading) worker.cancel = true;
        return;
    }
    if (settingUp) return;
    if (button == L1) return openTab(tab - 1);
    if (button == R1) return openTab(tab + 1);
    if (map) {
        auto actions = mapActions();
        int count = int(actions.size());
        if (button == CIRCLE) map.reset();
        else if (button == LEFT) mapFocus = std::max(0, mapFocus - 1);
        else if (button == RIGHT) mapFocus = std::min(count - 1, mapFocus + 1);
        else if (button == CROSS && count) actions[size_t(std::clamp(mapFocus, 0, count - 1))].run();
        return;
    }
    if (tab == SETTINGS && setup.ready()) {
        auto rows = settingRows();
        const int count = int(rows.size());
        if (button == UP) focus() = std::max(0, focus() - 1);
        else if (button == DOWN) focus() = std::min(count - 1, focus() + 1);
        else if (button == CROSS) {
            const Row& row = rows[size_t(std::clamp(focus(), 0, count - 1))];
            if (row.field) flip(row.field);
            else if (row.action.run) row.action.run();
        }
        return;
    }
    if (tab == SETTINGS) {
        auto actions = setupActions();
        int count = int(actions.size());
        if (button == LEFT) focus() = std::max(0, focus() - 1);
        else if (button == RIGHT) focus() = std::min(count - 1, focus() + 1);
        else if (button == CROSS && count) actions[size_t(std::clamp(focus(), 0, count - 1))].run();
        return;
    }
    if (tab == LIBRARY) {
        const int count = int(songs.size());
        if (button & (UP | DOWN | LEFT | RIGHT) || focus() >= count) return moveInGrid(button, count);
        const std::string& id = songs[size_t(focus())].entry.id;
        if (!selecting) {
            if (button == CROSS) mapFromLibrary = true, openMap(cards[size_t(focus())]);
            else if (button == SQUARE) selecting = true, marked = {id};
        } else if (button == CROSS) {
            auto at = std::find(marked.begin(), marked.end(), id);
            if (at == marked.end()) marked.push_back(id);
            else marked.erase(at);
        } else if (button == TRIANGLE) {
            bool all = int(marked.size()) == count;
            marked.clear();
            if (!all)
                for (const Installed& song : songs) marked.push_back(song.entry.id);
        } else if (button == SQUARE && !marked.empty()) {
            std::vector<Installed> chosen;
            for (const Installed& s : songs)
                if (contains(marked, s.entry.id)) chosen.push_back(s);
            remove(chosen);
        } else if (button == CIRCLE) {
            selecting = false, marked.clear();
        }
        return;
    }
    if (button == TRIANGLE) keyboard = Keyboard{"Search BeatSaver", query.text};
    else if (button == SQUARE) query.sort = (query.sort + 1) % int(std::size(SORTS)), startSearch();
    else if (button == CIRCLE && !query.text.empty()) query.text.clear(), startSearch();
    else if (button == CROSS && shown.empty() && !searchError.empty()) startSearch();
    else if (button == CROSS && focus() < int(shown.size())) mapFromLibrary = false, openMap(found[shown[size_t(focus())]]);
    else moveInGrid(button, int(shown.size()));
    if (!searchError.empty() && button == DOWN) searchError.clear();  // Tries to load more once more.
}

void App::typed(const std::optional<std::string>& text) {
    keyboard.reset();
    before = ~0u;  // The button that closed the keyboard must not press anything here.
    dirty = true;
    if (!text || trim(*text) == query.text) return;
    query.text = trim(*text);
    query.sort = query.text.empty() ? 0 : 3;
    startSearch();
}

void App::moveInGrid(uint32_t button, int count) {
    int& at = focus();
    if (button == LEFT && at % COLUMNS) --at;
    else if (button == RIGHT && at % COLUMNS < COLUMNS - 1 && at + 1 < count) ++at;
    else if (button == UP && at >= COLUMNS) at -= COLUMNS;
    else if (button == DOWN && at / COLUMNS < (count - 1) / COLUMNS) at = std::min(at + COLUMNS, count - 1);
}

void App::openTab(int next) {
    if (next < DISCOVER || next > SETTINGS) return;
    map.reset();
    selecting = false, marked.clear();
    tab = Tab(next);
    if (tab == SETTINGS) focus() = 0, reloadSetup();
}

void App::openMap(const MapCard& card) {
    map = card;
    mapFocus = 0;
    mapJustInstalled = false;
    newerHash.clear();
    const Installed* mine = installedMap(card.id);
    if (!mapFromLibrary) {
        if (mine && mine->mapHash != card.hash) newerHash = card.hash;
        return;
    }
    if (card.id.empty()) return;
    worker.run(
        [this, id = card.id](Http& http) {
            MapCard latest = parseCard(parseJson(http.get("https://api.beatsaver.com/maps/id/" + id, 2'000'000)));
            worker.post([this, latest] {
                const Installed* song = installedMap(latest.id);
                if (map && map->id == latest.id && song && song->mapHash != latest.hash) map = latest, newerHash = latest.hash;
            });
        },
        [](const std::string&) {});  // Offline: the installed song is still shown.
}

void App::message(const std::string& title, const std::string& text, bool warning) {
    dialog = Dialog{title, {text}, {}, {"OK"}, {}, warning};
    dirty = true;
}

const Installed* App::installedMap(const std::string& mapId) const {
    for (const Installed& s : songs)
        if (!mapId.empty() && s.mapId == mapId) return &s;
    return nullptr;
}

// ---- Work --------------------------------------------------------------------------------------

void App::startSearch() {
    found.clear(), shown.clear();
    focusOf[DISCOVER] = 0, scrollOf[DISCOVER] = 0;
    nextPage = 0, searchEnded = searching = false;
    searchError.clear();
    ++searchNumber;
    loadMore();
}

void App::loadMore() {
    if (searching || searchEnded) return;
    searching = true;
    int number = searchNumber;
    worker.run(
        [this, number, wanted = query, page = nextPage](Http& http) {
            auto list = std::make_shared<std::vector<MapCard>>();
            if (!page)
                if (auto exact = mapByKey(http, wanted.text)) list->push_back(std::move(*exact));
            std::vector<MapCard> part = search(http, wanted, page);
            const bool ended = part.empty();
            for (MapCard& m : part) list->push_back(std::move(m));
            worker.post([this, number, list, page, ended] {
                if (number != searchNumber) return;
                for (MapCard& m : *list)  // A new upload can move a map to the next page.
                    if (std::none_of(found.begin(), found.end(), [&](const MapCard& f) { return f.id == m.id; })) found.push_back(std::move(m));
                nextPage = page + 1, searchEnded = ended, searching = false;
                refreshShown();
            });
        },
        [this, number](const std::string& error) {
            if (number == searchNumber) searching = false, searchError = error;
        });
}

// ---- Compatibility -----------------------------------------------------------------------------

Verdict App::verdictOf(const MapCard& card) {
    // BeatSaver knows which difficulties rely on mods that change what is played.
    if (!card.playable) return {Fit::No, {"every difficulty needs " + (card.mods.empty() ? "mods" : join(card.mods, ", ")) + ", which the PS4 can't run"}};
    return checks.find(card.hash).value_or(Verdict{});
}

void App::refreshShown() {
    // Nothing disappears from under the player's eyes: maps on the screen and above it stay where they are.
    size_t seen = size_t(int(scrollOf[DISCOVER]) / ROW + (BOTTOM - TOP) / ROW + 2) * COLUMNS;
    shown.resize(std::min(shown.size(), std::max(seen, size_t(focusOf[DISCOVER]) + 1)));
    for (size_t i = shown.empty() ? 0 : shown.back() + 1; i < found.size(); ++i)
        if (!settings.hideUnsupported || verdictOf(found[i]).fit != Fit::No) shown.push_back(i);
}

void App::flip(bool Settings::*field) {
    settings.*field = !(settings.*field);
    try {
        saveSettings(settings);
    } catch (const Refuse& e) {
        settings.*field = !(settings.*field);
        return message("The setting could not be saved", sentence(e.what()));
    }
    if (field == &Settings::hideUnsupported) shown.clear(), focusOf[DISCOVER] = 0, scrollOf[DISCOVER] = 0, refreshShown();
}

// ---- Library and setup -------------------------------------------------------------------------

void App::reloadLibrary() {
    songs.clear(), cards.clear();
    libraryError.clear();
    try {
        songs = loadInstalled();
        std::reverse(songs.begin(), songs.end());  // Newest first.
        for (const Installed& s : songs) {
            MapCard card;
            try {
                card = parseCard(parseJson(platform::readFile(s.entry.mediaFolder() + "/map-info.json", 2'000'001).value_or("{}")));
            } catch (const Refuse&) {  // Installed from a folder, for example.
                card.bpm = s.entry.bpm, card.mapper = s.mapper;
                for (size_t m = 0; m < 5; ++m)
                    for (size_t d = 0; d < 5; ++d)
                        if (s.entry.modes[m].mask & 1u << d)
                            card.charts.push_back(chartLabel(std::string(MODES[m]), std::string(DIFFS[d])));
            }
            card.id = s.mapId;
            card.title = s.entry.title, card.artist = s.entry.author;
            card.seconds = int(s.entry.duration);
            card.coverUrl = s.entry.mediaFolder() + "/song-cover.png";
            cards.push_back(std::move(card));
        }
    } catch (const Refuse& e) {
        libraryError = e.what();
    }
    selecting = false, marked.clear();
    focusOf[LIBRARY] = std::clamp(focusOf[LIBRARY], 0, std::max(0, int(songs.size()) - 1));
    dirty = true;
}

void App::reloadSetup() {
    std::string latest = setup.plugin.latest, latestApp = setup.latestApp;
    try {
        setup = checkSetup();
    } catch (const Refuse& e) {
        setup = {};
        setup.problem = e.what();
    }
    setup.plugin.latest = latest, setup.latestApp = latestApp;
    if (setup.justFinished) message("OrBeats is ready", "Everything is in place. Pick a map in Discover and install it, then start Beat Saber to play it.", false);
    if (!setupKnown && !setup.ready()) tab = SETTINGS;  // First start.
    setupKnown = true;
    dirty = true;
}

void App::install(const MapCard& card) {
    if (!setup.ready()) {
        dialog = Dialog{"Set up OrBeats first", {"Songs can be installed once the plugin and the song template are in place. It takes a few minutes and is only needed once."}, {},
                        {"Go to Setup", "Not now"}, [this](int choice) { if (!choice) openTab(SETTINGS); }};
        return;
    }
    const Installed* old = installedMap(card.id);
    if (!old && songs.size() >= MAX_SONGS) return message("Your library is full", format("The PS4 can hold %d songs. Remove one first.", int(MAX_SONGS)));
    step = Step::Downloading;
    checks.pause = true;
    worker.run(
        [this, card, replaces = old ? old->entry.id : ""](Http& http) {
            auto pending = std::make_shared<Pending>();
            pending->card = card, pending->replaces = replaces;
            pending->files = download(http, card, [this](size_t done, size_t total) { worker.done = done, worker.total = total; });
            worker.post([this] { step = Step::Converting; });
            try {
                pending->made = convertMap(pending->files);
            } catch (const Refuse& e) {
                checks.add(card.hash, {Fit::No, {e.what()}});
                throw;
            }
            checks.add(card.hash, {pending->made.changes.empty() ? Fit::Full : Fit::Changes, pending->made.changes});
            worker.post([this, pending] {
                if (pending->made.changes.empty()) return save(pending);
                std::vector<std::string> changes = pending->made.changes;
                for (std::string& change : changes) change = sentence(change);
                step = Step::None, checks.pause = false;
                dialog = Dialog{"This map can't be converted 1:1", {"The PS4 version of the game can't play it exactly as it was made. If you install it, OrBeats makes these changes:"}, changes,
                                {"Install with changes", "Cancel"}, [this, pending](int choice) { if (!choice) save(pending); }, true};
            });
        },
        [this](const std::string& error) {
            step = Step::None, checks.pause = false;
            if (!error.empty()) message("This map can't be installed", sentence(error));
        });
}

void App::save(std::shared_ptr<Pending> pending) {
    step = Step::Saving;
    checks.pause = true;
    worker.run(
        [this, pending](Http&) {
            Prepared song = prepareSong(pending->files, pending->made, readTemplate(), pending->card.details, pending->card.hash);
            installSong(song, pending->replaces);
            worker.post([this] {
                step = Step::None, checks.pause = false, mapJustInstalled = true, mapFocus = 0;
                newerHash.clear();
                reloadLibrary();
            });
        },
        [this](const std::string& error) {
            step = Step::None, checks.pause = false;
            reloadLibrary();
            message("This map can't be installed", sentence(error));
        });
}

void App::remove(const std::vector<Installed>& chosen) {
    std::vector<std::string> ids, titles;
    size_t bytes = 0;
    for (const Installed& s : chosen) ids.push_back(s.entry.id), titles.push_back(s.entry.title), bytes += sizeOf(s.entry);
    const bool one = chosen.size() == 1;
    std::string what = one ? "Remove this song?" : format("Remove %zu songs?", chosen.size());
    std::string text = (one ? "“" + titles[0] + "”" : chosen.size() == songs.size() ? "All your songs" : "These songs") + " will be deleted from this PS4, which frees " + megabytes(bytes) +
                       ". You can install " + (one ? "it" : "them") + " again later.";
    dialog = Dialog{what, {text}, one || chosen.size() == songs.size() ? std::vector<std::string>{} : titles, {one ? "Remove" : format("Remove %zu songs", chosen.size()), "Cancel"},
                    [this, ids](int choice) {
                        if (choice) return;
                        step = Step::Removing, removing = ids.size();
                        worker.run(
                            [this, ids](Http&) {
                                removeSongs(ids);
                                worker.post([this] {
                                    step = Step::None;
                                    reloadLibrary();
                                    if (mapFromLibrary) map.reset();
                                    mapFocus = 0, mapJustInstalled = false;
                                });
                            },
                            [this](const std::string& error) {
                                step = Step::None;
                                reloadLibrary();
                                message("Nothing was removed", sentence(error));
                            });
                    },
                    true};
}

void App::setUp() {
    settingUp = true;
    worker.run(
        [this, state = setup](Http& http) mutable {
            installPlugin(&http, state);
            if (state.songTemplate == Template::Missing) requestTemplate();
            worker.post([this] {
                settingUp = false, focusOf[SETTINGS] = 0;
                reloadSetup();
                reloadLibrary();
            });
        },
        [this](const std::string& error) {
            settingUp = false;
            reloadSetup();
            message("Setup did not finish", sentence(error));
        });
}

void App::checkUpdates() {
    checkingUpdates = true;
    updateError.clear();
    worker.run(
        [this](Http& http) {
            SetupState state;
            fetchLatest(http, state);
            worker.post([this, state] {
                setup.plugin.latest = state.plugin.latest, setup.latestApp = state.latestApp;
                checkingUpdates = false, updatesChecked = true;
            });
        },
        [this](const std::string& error) { checkingUpdates = false, updateError = error; });
}

std::vector<App::Action> App::mapActions() {
    std::vector<Action> out;
    const Installed* mine = installedMap(map->id);
    if (!mine && mapFromLibrary && size_t(focusOf[LIBRARY]) < songs.size()) mine = &songs[size_t(focusOf[LIBRARY])];
    if (!mine && verdictOf(*map).fit == Fit::No) return {{"Back", [this] { map.reset(); }}};
    if (!mine) out.push_back({"Install", [this] { install(MapCard(*map)); }, true});
    else if (!newerHash.empty()) out.push_back({"Update", [this] { install(MapCard(*map)); }, true});
    if (mine) out.push_back({"Remove", [this, song = *mine] { remove({song}); }});
    out.push_back({"Back", [this] { map.reset(); }});
    return out;
}

std::vector<App::Action> App::setupActions() {
    if (!setup.pluginReady()) return {{setup.plugin.installed.empty() ? "Install the plugin" : "Update the plugin", [this] { setUp(); }, true}};
    if (setup.songTemplate == Template::Missing) return {{"Prepare the song template", [this] { setUp(); }, true}};
    return {{"Check again", [this] { reloadSetup(); }, true}};
}

std::vector<App::Row> App::settingRows() {
    std::string offer = setup.plugin.offer(), text;
    if (checkingUpdates) text = "Looking for a new version…";
    else if (!updateError.empty()) text = "Updates could not be checked. " + updateError;
    else if (!offer.empty()) text = "Plugin " + offer + " is available. Your songs stay installed.";
    else if (isNewer(setup.latestApp, APP_VERSION)) text = "OrBeats " + setup.latestApp + " is available on github.com/Wkrotik/Orbeats.";
    else text = std::string(updatesChecked ? "Up to date: " : "") + "OrBeats " APP_VERSION ", plugin " + setup.plugin.installed;
    Action update = offer.empty() ? Action{"Check for updates", [this] { if (!checkingUpdates) checkUpdates(); }} : Action{"Update the plugin", [this] { setUp(); }, true};
    return {{"Discover", "Hide maps that can't be installed", "Maps that need mods, or charts the PS4 version doesn't have.", &Settings::hideUnsupported, {}},
            {"In Beat Saber", "Your songs", "Adds the OrBeats pack with your installed songs.", &Settings::songs, {}},
            {"", "ScoreSaber scores", "Shows the world's best scores for your songs.", &Settings::scoresaber, {}},
            {"", "Skip the health warning", "Goes straight to the menu when the game starts.", &Settings::skipHealthWarning, {}},
            {"", "Hide the shop banner", "Removes the advertisement for music packs from the main menu.", &Settings::hidePromotion, {}},
            {"Updates", offer.empty() ? "OrBeats" : "New plugin", text, nullptr, update}};
}

// ---- Drawing -----------------------------------------------------------------------------------

bool App::draw(Canvas& c) {
    if (!dirty) return false;
    dirty = false;
    c.clip = {0, 0, Canvas::W, Canvas::H};
    c.fill(c.clip, BACKGROUND);
    drawHeader(c);
    if (map) drawMap(c);
    else if (tab == DISCOVER) drawDiscover(c);
    else if (tab == LIBRARY) drawLibrary(c);
    else if (setup.ready()) drawSettings(c);
    else drawSetup(c);
    if (dialog) drawDialog(c);
    covers.endFrame();
    return true;
}

int App::drawKey(Canvas& c, Button button, int x, int y) {  // Returns its width. y is the centre.
    if (button == L1 || button == R1) {
        const char* label = moveInUse ? (button == L1 ? "SELECT" : "START") : button == L1 ? "L1" : "R1";
        int width = Canvas::measure(bold, 20, label) + 22;
        c.outline({x, y - 16, width, 32}, MUTED, 8, 2);
        c.text(bold, 20, x + 11, y + 7, label, INK);
        return width;
    }
    float cx = float(x) + 18, cy = float(y);
    c.ring(cx, cy, 18, 0, RAISED);
    if (button == CROSS) c.line(cx - 7, cy - 7, cx + 7, cy + 7, 3, 0xFF8FB8F0), c.line(cx + 7, cy - 7, cx - 7, cy + 7, 3, 0xFF8FB8F0);
    else if (button == CIRCLE) c.ring(cx, cy, 9.5f, 3, 0xFFF08C8C);
    else if (button == SQUARE) c.outline({x + 10, y - 8, 16, 16}, 0xFFE3A3D0, 1, 3);
    else if (button == TRIANGLE)
        c.line(cx, cy - 9, cx - 9, cy + 6, 3, 0xFF7FD6B8), c.line(cx, cy - 9, cx + 9, cy + 6, 3, 0xFF7FD6B8), c.line(cx - 9, cy + 6, cx + 9, cy + 6, 3, 0xFF7FD6B8);
    return 36;
}

void App::drawHints(Canvas& c, const std::vector<std::pair<Button, std::string>>& hints) {
    int x = MARGIN;
    if (moveInUse) x += c.text(medium, 26, x, 1035, "Hold the Move button and turn your wrist to browse", MUTED) + 44;
    for (auto& [button, label] : hints) {
        x += drawKey(c, button, x, 1026) + 12;
        x += c.text(medium, 26, x, 1035, label, MUTED) + 44;
    }
}

void App::drawSpinner(Canvas& c, float x, float y, float radius) {
    c.ring(x, y, radius + 2.5f, 5, RAISED);
    c.arc(x, y, radius, 5, float(now - std::floor(now)), 0.28f, BLUE);
}

void App::drawHeader(Canvas& c) {
    c.picture(headerLogo, MARGIN, 60);
    int x = 470;
    x += drawKey(c, L1, x, 88) + 34;
    const char* const NAMES[] = {"Discover", "Library", setup.ready() ? "Settings" : "Setup"};
    for (int i = 0; i < 3; ++i) {
        bool here = i == tab;
        int width = c.text(here ? bold : medium, 34, x, 100, NAMES[i], here ? INK : MUTED);
        if (here) c.fill({x, 118, width, 5}, BLUE, 2);
        if (i == SETTINGS && !setup.ready()) c.ring(float(x + width + 14), 78, 6, 0, AMBER);
        x += width + 52;
    }
    drawKey(c, R1, x - 14, 88);
    std::string right = format("%zu of %d songs", songs.size(), int(MAX_SONGS));
    c.text(medium, 28, Canvas::W - MARGIN - Canvas::measure(medium, 28, right), 98, right, MUTED);
}

// Told apart by their shape as well as their colour: a check, an i and a bar.
void App::drawBadge(Canvas& c, float x, float y, float radius, Fit fit) {
    if (fit == Fit::Unknown) return;
    const float u = radius / 16;
    c.ring(x, y, radius + 3 * u, 0, BACKGROUND);
    c.ring(x, y, radius, 0, fit == Fit::Full ? GREEN : fit == Fit::Changes ? AMBER : 0xFF85858E);
    if (fit == Fit::Full) c.line(x - 7 * u, y, x - 2 * u, y + 6 * u, 4 * u, BACKGROUND), c.line(x - 2 * u, y + 6 * u, x + 7 * u, y - 6 * u, 4 * u, BACKGROUND);
    else if (fit == Fit::Changes) c.ring(x, y - 7 * u, 2.6f * u, 0, BACKGROUND), c.line(x, y - 1 * u, x, y + 8 * u, 4 * u, BACKGROUND);
    else c.line(x - 7 * u, y, x + 7 * u, y, 4 * u, BACKGROUND);
}

void App::drawCover(Canvas& c, const std::string& address, int x, int y, int size) {
    if (auto picture = covers.get(address, size)) return c.picture(*picture, x, y, 12);
    c.fill({x, y, size, size}, PANEL, 12);
}

void App::drawGrid(Canvas& c, Rect area, const std::vector<Card>& list) {
    c.clip = area.grown(12);
    c.clip.y = area.y - 8, c.clip.h = area.h + 8;
    int scroll = int(std::lround(scrollOf[tab]));
    for (int pass = 0; pass < 2; ++pass)  // Covers just below the screen are loaded early, but after the visible ones.
        for (int i = 0; i < int(list.size()); ++i) {
            const Card& card = list[size_t(i)];
            int x = area.x + i % COLUMNS * (COVER + GAP), y = area.y + i / COLUMNS * ROW - scroll;
            bool visible = y < area.bottom() && y + ROW > area.y;
            if (pass) {
                if (!visible && y >= area.bottom() && y < area.bottom() + ROW) covers.get(card.cover, COVER);
                continue;
            }
            if (!visible) continue;
            drawCover(c, card.cover, x, y, COVER);
            const float bx = float(x + COVER - 30), by = float(y + 30);
            if (card.marked) {
                if (*card.marked) c.fill({x, y, COVER, COVER}, 0x554A9DFF, 12);
                c.ring(bx, by, 22, 0, BACKGROUND);
                c.ring(bx, by, 19, *card.marked ? 0.f : 3.f, *card.marked ? BLUE : INK);
                if (*card.marked) c.line(bx - 8, by, bx - 2, by + 7, 5, ON_BLUE), c.line(bx - 2, by + 7, bx + 8, by - 7, 5, ON_BLUE);
            } else {
                drawBadge(c, bx, by, 17, card.fit);
            }
            if (card.installed) {
                int width = Canvas::measure(bold, 21, "Installed") + 28;
                c.fill({x + 12, y + COVER - 48, width, 36}, 0xF0151517, 10);
                c.text(bold, 21, x + 26, y + COVER - 23, "Installed", INK);
            }
            bool here = i == focus();
            if (here) c.outline(Rect{x, y, COVER, COVER}.grown(8), BLUE, 19, 5);
            c.text(bold, 27, x, y + COVER + 40, card.title, here ? INK : 0xFFDADADD, COVER);
            c.text(medium, 23, x, y + COVER + 72, card.line, MUTED, COVER);
        }
    c.clip = {0, 0, Canvas::W, Canvas::H};
}

void App::drawEmpty(Canvas& c, const std::string& title, const std::string& text) {
    c.text(bold, 40, (Canvas::W - Canvas::measure(bold, 40, title)) / 2, 540, title, INK);
    int y = 594;
    for (const std::string& line : Canvas::wrap(medium, 28, text, 1000)) c.text(medium, 28, (Canvas::W - Canvas::measure(medium, 28, line)) / 2, y, line, MUTED), y += 40;
}

void App::drawDiscover(Canvas& c) {
    Rect box{MARGIN, 160, 850, 68};
    c.fill(box, PANEL, 14);
    drawKey(c, TRIANGLE, box.x + 20, box.y + 34);
    c.text(medium, 29, box.x + 74, box.y + 44, query.text.empty() ? "Search songs, artists and mappers" : query.text, query.text.empty() ? MUTED : INK, box.w - 100);
    int x = box.right() + 40;
    x += drawKey(c, SQUARE, x, box.y + 34) + 18;
    for (int i = 0; i < int(std::size(SORTS)); ++i) {
        bool on = i == query.sort || (query.sort == 3 && query.text.empty() && i == 0);
        int width = Canvas::measure(medium, 27, SORTS[i].label);
        if (on) c.fill({x, box.y + 8, width + 36, 52}, RAISED, 12);
        c.text(medium, 27, x + 18, box.y + 44, SORTS[i].label, on ? INK : MUTED);
        x += width + 40;
    }
    std::vector<Card> list;
    std::vector<MapCard> soon;  // Checked first: what is on the screen, then the next rows.
    const size_t top = size_t(scrollOf[DISCOVER]) / size_t(ROW) * COLUMNS;
    for (size_t i = 0; i < shown.size(); ++i) {
        const MapCard& m = found[shown[i]];
        list.push_back({m.title, m.mapper.empty() ? m.artist : m.artist + " · " + m.mapper, m.coverUrl, installedMap(m.id) != nullptr, verdictOf(m).fit, {}});
        if (i >= top && i < top + 6 * COLUMNS && m.playable) soon.push_back({"", "", "", "", m.hash, m.downloadUrl, "", 0, 0, m.seconds, 0, 0, {}, {}, true, {}});
    }
    checks.want(soon);
    if (!list.empty()) drawGrid(c, {MARGIN, TOP, WIDTH, BOTTOM - TOP}, list);
    else if (!searchError.empty()) drawEmpty(c, "BeatSaver can't be reached", searchError);
    else if (searching || !searchEnded) drawSpinner(c, Canvas::W / 2, 580, 30);
    else if (!found.empty()) drawEmpty(c, "No supported maps found", "These maps can't be installed on the PS4. To see them anyway, change it in Settings.");
    else drawEmpty(c, "No maps found", "Try another word, or fewer words.");
    std::vector<std::pair<Button, std::string>> hints{{CROSS, list.empty() && !searchError.empty() ? "Try again" : "Open"}, {TRIANGLE, "Search"}, {SQUARE, "Change order"}};
    if (!query.text.empty()) hints.push_back({CIRCLE, "Clear search"});
    drawHints(c, hints);
    if (list.empty() || moveInUse) return;
    // What the badges mean, from right to left.
    x = Canvas::W - MARGIN;
    for (auto [fit, label] : {std::pair(Fit::No, "Not supported"), std::pair(Fit::Changes, "With changes"), std::pair(Fit::Full, "Plays fully")}) {
        if (fit == Fit::No && settings.hideUnsupported) continue;
        x -= Canvas::measure(medium, 24, label);
        c.text(medium, 24, x, 1034, label, MUTED);
        x -= 28, drawBadge(c, float(x), 1026, 13, fit), x -= 40;
    }
    if (searching) drawSpinner(c, float(x), 1026, 13);
}

void App::drawLibrary(Canvas& c) {
    size_t bytes = 0, chosen = 0;
    std::vector<Card> list;
    for (size_t i = 0; i < songs.size(); ++i) {
        bytes += sizeOf(songs[i].entry);
        Card card{cards[i].title, cards[i].artist + " · " + megabytes(sizeOf(songs[i].entry)), cards[i].coverUrl, false, Fit::Unknown, {}};
        if (selecting) card.marked = contains(marked, songs[i].entry.id);
        if (selecting && *card.marked) chosen += sizeOf(songs[i].entry);
        list.push_back(card);
    }
    if (!libraryError.empty()) return drawEmpty(c, "Your library can't be read", libraryError);
    if (list.empty()) return drawEmpty(c, "No songs yet", "Find maps in Discover. Everything you install shows up here and in Beat Saber.");
    c.text(bold, 44, MARGIN, 208, selecting ? marked.empty() ? "Select songs" : plural(marked.size(), "song") + " selected" : "Your songs", INK);
    std::string right = selecting ? megabytes(chosen) + " of " + megabytes(bytes) : plural(songs.size(), "song") + " · " + megabytes(bytes);
    c.text(medium, 28, Canvas::W - MARGIN - Canvas::measure(medium, 28, right), 206, right, MUTED);
    drawGrid(c, {MARGIN, TOP, WIDTH, BOTTOM - TOP}, list);
    if (step == Step::Removing) {
        drawSpinner(c, MARGIN + 14, 1026, 13);
        c.text(medium, 26, MARGIN + 46, 1035, "Removing " + plural(removing, "song"), INK);
    } else if (!selecting) {
        drawHints(c, {{CROSS, "Open"}, {SQUARE, "Select songs"}});
    } else {
        std::vector<std::pair<Button, std::string>> hints{{CROSS, "Select"}, {TRIANGLE, marked.size() == songs.size() ? "Select none" : "Select all"}};
        if (!marked.empty()) hints.push_back({SQUARE, "Remove"});
        hints.push_back({CIRCLE, "Done"});
        drawHints(c, hints);
    }
}

int App::drawButton(Canvas& c, int x, int y, const std::string& label, bool focused, bool main) {
    int width = Canvas::measure(bold, 30, label) + 76;
    Rect r{x, y, width, 74};
    c.fill(r, main ? BLUE : RAISED, 14);
    c.text(bold, 30, x + 38, y + 47, label, main ? ON_BLUE : INK);
    if (focused) c.outline(r.grown(7), main ? INK : BLUE, 20, 4);
    return width;
}

void App::drawMap(Canvas& c) {
    const MapCard& m = *map;
    const Installed* mine = installedMap(m.id);
    if (!mine && mapFromLibrary && size_t(focusOf[LIBRARY]) < songs.size()) mine = &songs[size_t(focusOf[LIBRARY])];
    drawCover(c, m.coverUrl, MARGIN, 190, 480);
    int x = MARGIN + 480 + 64, width = Canvas::W - MARGIN - x, y = 236;
    for (const std::string& line : Canvas::wrap(bold, 56, m.title, width, 2)) c.text(bold, 56, x, y, line, INK, width), y += 66;
    c.text(medium, 34, x, y, m.artist, INK, width), y += 46;
    if (!m.mapper.empty()) c.text(medium, 28, x, y, "Mapped by " + m.mapper, MUTED, width), y += 44;
    std::vector<std::string> facts;
    if (m.seconds) facts.push_back(format("%d:%02d", m.seconds / 60, m.seconds % 60));
    if (m.bpm > 0) facts.push_back(format("%.0f BPM", m.bpm));
    if (m.upvotes + m.downvotes) facts.push_back(format("%.0f%% liked · ", m.rating * 100) + plural(size_t(m.upvotes + m.downvotes), "vote"));
    c.text(medium, 28, x, y, join(facts, " · "), MUTED, width), y += 34;
    int cx = x;
    for (size_t i = 0; i < m.charts.size(); ++i) {
        int w = Canvas::measure(medium, 25, m.charts[i]) + 58;
        if (cx + w > x + width) cx = x, y += 58;
        if (y > 560) break;  // A few maps have more charts than fit.
        c.fill({cx, y, w, 46}, PANEL, 12);
        c.ring(float(cx + 24), float(y + 23), 7, 0, difficultyColor(m.charts[i]));
        c.text(medium, 25, cx + 42, y + 32, m.charts[i], INK);
        cx += w + 14;
    }
    y = std::max(y + 104, 596);
    const Verdict verdict = verdictOf(m);
    if (!mine || !newerHash.empty()) {
        if (m.playable && !m.hash.empty()) checks.want({m});
        if (verdict.fit == Fit::Unknown) {
            drawSpinner(c, float(x + 18), float(y - 12), 13);
            c.text(medium, 29, x + 52, y - 2, "Checking how it works on the PS4", MUTED);
        } else {
            drawBadge(c, float(x + 18), float(y - 12), 17, verdict.fit);
            c.text(bold, 30, x + 52, y - 2, verdict.fit == Fit::Full ? "Plays fully on the PS4" : verdict.fit == Fit::Changes ? "Plays with changes" : "Not supported on the PS4", INK);
        }
        y += 40;
    }

    if (step != Step::None) {
        static const char* const LABELS[] = {"", "Downloading", "Converting for the PS4", "Saving", "Removing"};
        size_t done = worker.done, total = worker.total;
        std::string label = LABELS[int(step)];
        if (step == Step::Downloading && total) label += " " + megabytes(done) + " of " + megabytes(total);
        drawSpinner(c, float(x + 26), float(y + 34), 22);
        c.text(bold, 32, x + 74, y + 45, label, INK);
        if (step == Step::Downloading && total) {
            c.fill({x, y + 92, 820, 12}, RAISED, 6);
            c.fill({x, y + 92, std::max(12, int(820 * (double(done) / double(total)))), 12}, BLUE, 6);
        }
        drawHints(c, step == Step::Downloading ? std::vector<std::pair<Button, std::string>>{{CIRCLE, "Cancel"}} : std::vector<std::pair<Button, std::string>>{});
        return;
    }
    int bx = x, index = 0;
    auto actions = mapActions();
    mapFocus = std::clamp(mapFocus, 0, int(actions.size()) - 1);
    for (const Action& a : actions) bx += drawButton(c, bx, y, a.label, index == mapFocus, a.main) + 28, ++index;
    y += 130;
    auto note = [&](const std::string& text, Color color) {
        for (const std::string& line : Canvas::wrap(medium, 28, text, width)) c.text(medium, 28, x, y, line, color), y += 40;
        y += 10;
    };
    if (mapJustInstalled) note("Installed. You'll find it in Beat Saber the next time you start the game.", GREEN);
    else if (mine && !newerHash.empty()) note("Installed. BeatSaver has a newer version of this map.", AMBER);
    else if (mine) note("Installed, " + megabytes(sizeOf(mine->entry)) + ".", GREEN);
    if (mine && !mine->changes.empty()) note("Changed for the PS4: " + join(mine->changes, "; ") + ".", MUTED);
    if (!mine || !newerHash.empty()) {
        if (verdict.fit == Fit::Changes) note("What changes:", INK), y -= 6;
        for (size_t i = 0; i < verdict.notes.size() && y < 960; ++i) {
            if (y > 900 && i + 1 < verdict.notes.size()) {
                note(format("And %zu more, shown before the map is installed.", verdict.notes.size() - i), MUTED);
                break;
            }
            if (verdict.fit == Fit::Changes) c.ring(float(x + 8), float(y - 10), 5, 0, AMBER);
            int indent = verdict.fit == Fit::Changes ? 34 : 0;
            for (const std::string& line : Canvas::wrap(medium, 27, sentence(verdict.notes[i]), width - indent, 3)) c.text(medium, 27, x + indent, y, line, MUTED), y += 38;
            y += 6;
        }
    }
    drawHints(c, {{CROSS, "Select"}, {CIRCLE, "Back"}});
}

void App::drawSetup(Canvas& c) {
    const PluginState& p = setup.plugin;
    const bool installed = setup.pluginReady();
    c.text(bold, 44, MARGIN, 208, "Set up OrBeats", INK);
    c.text(medium, 29, MARGIN, 254, "Two steps, only needed once.", MUTED);

    int y = 296;
    auto row = [&](int number, bool done, bool active, const std::string& title, const std::vector<std::string>& lines) {
        int height = 92 + int(lines.size()) * 40;
        c.fill({MARGIN, y, WIDTH, height}, PANEL, 18);
        float cx = MARGIN + 58, cy = float(y + 52);
        if (done) {
            c.ring(cx, cy, 24, 0, GREEN);
            c.line(cx - 10, cy, cx - 3, cy + 8, 5, BACKGROUND), c.line(cx - 3, cy + 8, cx + 11, cy - 8, 5, BACKGROUND);
        } else {
            c.ring(cx, cy, 24, active ? 0 : 3, active ? BLUE : MUTED);
            c.text(bold, 28, int(cx) - 8, int(cy) + 10, format("%d", number), active ? ON_BLUE : MUTED);
        }
        c.text(bold, 34, MARGIN + 112, y + 63, title, INK);
        int ly = y + 107;
        for (const std::string& line : lines) c.text(medium, 28, MARGIN + 112, ly, line, MUTED, WIDTH - 150), ly += 40;
        y += height + 22;
    };
    std::string state = installed ? "Version " + p.installed + " is installed." :
                        p.installed.empty() ? "Adds your songs to Beat Saber. It runs through GoldHEN's plugin loader." :
                        p.fits ? "Version " + p.installed + " is installed but turned off, or listed together with an older part." :
                        "Version " + p.installed + " is too old for this app. Your songs stay installed.";
    row(1, installed, !installed, "The OrBeats plugin", {state});
    if (setup.songTemplate == Template::Ready) row(2, true, false, "Song template", {"Copied from your own game."});
    else if (setup.songTemplate == Template::Requested && installed)
        row(2, false, true, "Open Beat Saber once",
            {"New songs are built from a copy of one of the game's own songs, which only the game can open.", "1.  Close this app and start Beat Saber.",
             "2.  Wait until the PS4 shows the message “OrBeats is ready”. It takes a few seconds.", "3.  Close Beat Saber and open OrBeats again.",
             "No message? Check that plugins are turned on in GoldHEN's settings."});
    else row(2, false, installed, "Open Beat Saber once", {"New songs are built from a copy of one of the game's own songs. The plugin makes it the next time Beat Saber starts."});

    y += 12;
    if (settingUp) {
        drawSpinner(c, MARGIN + 28, float(y + 38), 22);
        c.text(bold, 32, MARGIN + 76, y + 49, "Installing", INK);
    } else {
        int x = MARGIN, index = 0;
        auto actions = setupActions();
        focus() = std::clamp(focus(), 0, int(actions.size()) - 1);
        for (const Action& a : actions) x += drawButton(c, x, y, a.label, index == focus(), a.main) + 28, ++index;
    }
    y += 128;
    for (const std::string& line : Canvas::wrap(medium, 28, setup.problem, WIDTH)) c.text(medium, 28, MARGIN, y, line, RED), y += 40;
    drawHints(c, {{CROSS, "Select"}});
    std::string version = "OrBeats " APP_VERSION;
    c.text(medium, 24, Canvas::W - MARGIN - Canvas::measure(medium, 24, version), 1035, version, MUTED);
}

void App::drawSettings(Canvas& c) {
    auto rows = settingRows();
    focus() = std::clamp(focus(), 0, int(rows.size()) - 1);
    constexpr int HEIGHT = 92;
    int y = 172;
    for (int i = 0; i < int(rows.size()); ++i) {
        const Row& row = rows[size_t(i)];
        if (!row.group.empty()) c.text(bold, 27, MARGIN, y + 28, row.group, MUTED), y += 46;
        Rect box{MARGIN, y, WIDTH, HEIGHT};
        c.fill(box, PANEL, 16);
        c.text(bold, 30, box.x + 32, y + 40, row.title, INK);
        c.text(medium, 25, box.x + 32, y + 73, row.text, MUTED, WIDTH - 480);
        const int right = box.right() - 32, middle = y + HEIGHT / 2;
        if (row.field) {
            const bool on = settings.*row.field;
            Rect knob{right - 84, middle - 23, 84, 46};
            c.fill(knob, on ? BLUE : RAISED, 23);
            c.ring(float(on ? knob.right() - 23 : knob.x + 23), float(middle), 17, 0, on ? ON_BLUE : MUTED);
            const char* word = on ? "On" : "Off";
            c.text(medium, 27, knob.x - 20 - Canvas::measure(medium, 27, word), middle + 10, word, on ? INK : MUTED);
        } else if (settingUp || checkingUpdates) {
            drawSpinner(c, float(right - 24), float(middle), 17);
        } else {
            int width = Canvas::measure(bold, 27, row.action.label) + 56;
            c.fill({right - width, middle - 28, width, 56}, row.action.main ? BLUE : RAISED, 13);
            c.text(bold, 27, right - width + 28, middle + 10, row.action.label, row.action.main ? ON_BLUE : INK);
        }
        if (i == focus()) c.outline(box.grown(5), BLUE, 21, 4);
        y += HEIGHT + (i + 1 < int(rows.size()) && rows[size_t(i) + 1].group.empty() ? 12 : 22);
    }
    if (!setup.problem.empty()) c.text(medium, 26, MARGIN, y + 20, setup.problem, RED, WIDTH);
    drawHints(c, {{CROSS, rows[size_t(focus())].field ? "Turn on or off" : "Select"}});
    std::string note = "Changes for Beat Saber apply the next time you start it.";
    if (!moveInUse) c.text(medium, 24, Canvas::W - MARGIN - Canvas::measure(medium, 24, note), 1035, note, MUTED);
}

void App::drawDialog(Canvas& c) {
    Dialog& d = *dialog;
    c.fill({0, 0, Canvas::W, Canvas::H}, 0xB0000000);
    constexpr int W = 1180, PAD = 60, SHOWN = 11;
    std::vector<std::pair<std::string, bool>> lines;  // Text, starts a point.
    std::vector<std::string> head;
    for (const std::string& p : d.paragraphs)
        for (const std::string& line : Canvas::wrap(medium, 29, p, W - 2 * PAD)) head.push_back(line);
    for (const std::string& p : d.points) {
        bool first = true;
        for (const std::string& line : Canvas::wrap(medium, 29, p, W - 2 * PAD - 34)) lines.push_back({line, first}), first = false;
    }
    int count = int(lines.size()), visible = std::min(count, SHOWN);
    d.scroll = std::clamp(d.scroll, 0, count - visible);
    int height = PAD + 46 + 24 + int(head.size()) * 42 + (visible ? 20 + visible * 42 : 0) + 34 + 74 + PAD;
    Rect box{(Canvas::W - W) / 2, (Canvas::H - height) / 2, W, height};
    c.fill(box, PANEL, 24);
    c.outline(box, LINE, 24, 2);
    int x = box.x + PAD, y = box.y + PAD + 36;
    c.text(bold, 42, x, y, d.title, d.warning ? AMBER : INK, W - 2 * PAD), y += 60;
    for (const std::string& line : head) c.text(medium, 29, x, y, line, MUTED), y += 42;
    if (visible) {
        y += 20;
        for (int i = d.scroll; i < d.scroll + visible; ++i, y += 42) {
            if (lines[size_t(i)].second) c.ring(float(x + 8), float(y - 10), 5, 0, AMBER);
            c.text(medium, 29, x + 34, y, lines[size_t(i)].first, INK);
        }
        if (count > visible) {  // Scroll bar.
            int track = visible * 42, thumb = track * visible / count, top = y - track - 32;
            c.fill({box.right() - 30, top, 6, track}, RAISED, 3);
            c.fill({box.right() - 30, top + (track - thumb) * d.scroll / (count - visible), 6, thumb}, MUTED, 3);
        }
    }
    y = box.bottom() - PAD - 74;
    for (int i = 0; i < int(d.buttons.size()); ++i) x += drawButton(c, x, y, d.buttons[size_t(i)], i == d.focus, i == 0 && d.buttons.size() > 1) + 28;
}

}  // namespace orb
