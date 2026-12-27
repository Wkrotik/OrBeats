#include "app.h"

#include <algorithm>
#include <cmath>

#include "pack_cover.h"

namespace orb {

namespace {

constexpr Color BACKGROUND = 0xFF151517, PANEL = 0xFF1F1F22, RAISED = 0xFF2D2D31, INK = 0xFFF5F5F6, MUTED = 0xFFAAAAB1, LINE = 0xFF34343A;
constexpr Color BLUE = 0xFF4A9DFF, ON_BLUE = 0xFF06121F, RED = 0xFFFF7480, AMBER = 0xFFF3BE62, GREEN = 0xFF6FD6A0;
constexpr int MARGIN = 96, WIDTH = Canvas::W - 2 * MARGIN;
constexpr int COLUMNS = 6, COVER = 263, GAP = 30, ROW = COVER + 108;
constexpr int TOP = 262, BOTTOM = 984, SETTINGS_TOP = 158;  // Of the scrolling area.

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
    checks.useMods(settings.mods);
    reloadLibrary();
    reloadSetup();
    startSearch();
    if (setup.ready()) worker.run([](Http&) { updatePacks(); }, {});  // The first start after an update of the app.
    lookForNews();
}
App::~App() = default;

bool App::working(bool pictures) { return worker.busy() || quiet.busy() || (pictures && (covers.loading() || checks.working())); }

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
    dirty |= quiet.collect();
    if (newsToTell && now > 1 && tab == DISCOVER && !dialog && !keyboard && !map && step == Step::None) tellNews();
    if (!map) player.stop();
    dirty |= player.state() != Player::Silent;
    dirty |= covers.changed();
    if (checks.changed()) refreshShown(), dirty = true;
    // More for scrolling on. Of a playlist, everything that can be installed.
    if (tab == DISCOVER && results.error.empty() && (openList && results.found.size() < MAX_SONGS ? true : focus() + 3 * COLUMNS >= resultCount())) loadMore();

    int row = tab == SETTINGS ? 0 : focus() / COLUMNS;
    double wanted = std::max(0, (row + 1) * ROW - 22 - (BOTTOM - TOP)), low = row * ROW, &at = scrollOf[tab];
    if (tab == SETTINGS && setup.ready()) {
        const auto rows = settingRows();
        const auto boxes = settingBoxes(rows);
        const size_t here = size_t(std::clamp(focus(), 0, int(boxes.size()) - 1));
        wanted = std::max(0, boxes[here].bottom() + 14 - (BOTTOM - SETTINGS_TOP)), low = rows[here].group.empty() ? boxes[here].y - 14 : boxes[here].y - 50;
    }
    double target = at < wanted ? wanted : at > low ? low : at, step_ = (target - at) * std::min(1.0, seconds * 16);
    if (std::fabs(target - at) < 0.6) step_ = target - at;
    if (step_ != 0) at += step_, dirty = true;
    if (step != Step::None || settingUp || results.loading || checkingUpdates) dirty = true;  // Spinners turn.
}

void App::press(uint32_t button) {
    if (dialog) {
        int last = int(dialog->buttons.size()) - 1;
        if (button == (dialog->menu ? UP : LEFT)) dialog->focus = std::max(0, dialog->focus - 1);
        else if (button == (dialog->menu ? DOWN : RIGHT)) dialog->focus = std::min(last, dialog->focus + 1);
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
    if (step != Step::None) {  // Only downloads can be stopped.
        if (button == CIRCLE && (step == Step::Downloading || step == Step::Batch)) worker.cancel = true;
        return;
    }
    if (settingUp) return;
    if (button == L1) return openTab(tab - 1);
    if (button == R1) return openTab(tab + 1);
    if (map) {
        auto actions = mapActions();
        int count = int(actions.size());
        if (button == CIRCLE) map.reset();
        else if (button == TRIANGLE && !map->previewUrl.empty()) player.state() == Player::Loading || player.state() == Player::Playing ? player.stop() : player.play(map->previewUrl);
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
        const int count = int(listed().size());
        if (button == TRIANGLE && !selecting) return showPack(packShown + 1 < int(packs.size()) ? packShown + 1 : 0);
        if (button & (UP | DOWN | LEFT | RIGHT) || focus() >= count) return moveInGrid(button, count);
        const std::string& id = focusedSong()->entry.id;
        if (!selecting) {
            if (button == CROSS) mapFromLibrary = true, openMap(focusedSong()->card);
            else if (button == SQUARE) selecting = true, marked = {id};
        } else if (button == CROSS) {
            if (!marked.erase(id)) marked.insert(id);
        } else if (button == TRIANGLE) {
            bool all = int(marked.size()) == count;
            marked.clear();
            if (!all)
                for (size_t i : listed()) marked.insert(songs[i].entry.id);
        } else if (button == SQUARE && !marked.empty()) {
            songMenu();
        } else if (button == CIRCLE) {
            selecting = false, marked.clear();
        }
        return;
    }
    const int count = resultCount();
    if (button == CROSS && !count && !results.error.empty()) startSearch();
    else if (button == CROSS && focus() < count) {
        if (showsLists()) openPlaylist(results.lists[size_t(focus())]);
        else mapFromLibrary = false, openMap(results.found[results.shown[size_t(focus())]]);
    } else if (openList && button == CIRCLE) closePlaylist();
    else if (openList && button == SQUARE) askInstallAll();
    else if (!openList && button == TRIANGLE) keyboard = Keyboard{showsLists() ? "Search playlists on BeatSaver" : "Search BeatSaver", query.text};
    else if (!openList && button == SQUARE) {
        do query.sort = (query.sort + 1) % int(std::size(SORTS));
        while (query.sort == BEST_MATCH && query.text.empty());
        startSearch();
    } else if (!openList && button == CIRCLE && !query.text.empty()) query.text.clear(), startSearch();
    else moveInGrid(button, count);
    if (!results.error.empty() && button == DOWN) results.error.clear();  // Tries to load more once more.
}

void App::typed(const std::optional<std::string>& text) {
    keyboard.reset();
    before = ~0u;  // The button that closed the keyboard must not press anything here.
    dirty = true;
    if (auto use = std::move(named)) {
        named = nullptr;
        if (text) use(*text);
        return;
    }
    if (!text || trim(*text) == query.text) return;
    query.text = trim(*text);
    if (query.sort != PLAYLISTS) query.sort = query.text.empty() ? 0 : BEST_MATCH;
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

void App::openPlaylist(const ListCard& card) {
    behind = std::move(results);
    behind.focus = focusOf[DISCOVER], behind.scroll = scrollOf[DISCOVER];
    openList = card;
    startSearch();
}
void App::closePlaylist() {
    openList.reset();
    results = std::move(behind);
    results.loading = false, ++searchNumber;  // Whatever is still on its way is not wanted any more.
    focusOf[DISCOVER] = results.focus, scrollOf[DISCOVER] = results.scroll;
}

void App::message(const std::string& title, const std::string& text, bool warning) {
    dialog = Dialog{title, {text}, {}, {"OK"}, {}, warning};
    dirty = true;
}

const Installed* App::installedMap(const std::string& mapId) const {
    auto song = songOfMap.find(mapId);
    return song == songOfMap.end() ? nullptr : &songs[song->second];
}

// ---- Work --------------------------------------------------------------------------------------

void App::startSearch() {
    results = {};
    focusOf[DISCOVER] = 0, scrollOf[DISCOVER] = 0;
    ++searchNumber;
    loadMore();
}

void App::loadMore() {
    if (results.loading || results.ended) return;
    results.loading = true;
    int number = searchNumber;
    worker.run(
        [this, number, wanted = query, list = openList ? openList->id : "", page = results.nextPage](Http& http) {
            if (number != searchNumber) return;  // Another search was started meanwhile.
            auto part = std::make_shared<Results>();
            if (!list.empty()) {
                part->found = listMaps(http, list, page, part->ended);
            } else if (wanted.sort == PLAYLISTS) {
                part->lists = searchLists(http, wanted.text, page, part->ended);
            } else {
                part->found = search(http, wanted, page);
                part->ended = part->found.empty();
                if (!page)
                    if (auto exact = mapByKey(http, wanted.text)) part->found.insert(part->found.begin(), std::move(*exact));
            }
            worker.post([this, number, part, page] {
                if (number != searchNumber) return;
                std::set<std::string> known;  // Something new can move the others to the next page.
                for (const MapCard& m : results.found) known.insert(m.id);
                for (const ListCard& l : results.lists) known.insert(l.id);
                for (MapCard& m : part->found)
                    if (known.insert(m.id).second) results.found.push_back(std::move(m));
                for (ListCard& l : part->lists)
                    if (known.insert(l.id).second) results.lists.push_back(std::move(l));
                results.nextPage = page + 1, results.ended = part->ended, results.loading = false;
                refreshShown();
            });
        },
        [this, number](const std::string& error) {
            if (number == searchNumber) results.loading = false, results.error = error;
        });
}

// ---- Compatibility -----------------------------------------------------------------------------

bool App::playable(const MapCard& card) const { return settings.mods ? card.playableWithMods : card.playable; }
Verdict App::verdictOf(const MapCard& card) {
    // BeatSaver knows which difficulties rely on mods that change what is played.
    if (!playable(card)) return {Fit::No, {"every difficulty needs " + (card.mods.empty() ? "mods" : join(card.mods, ", ")) + (card.playableWithMods ? ". You can turn on \"Maps with mods\" in Settings" : ", which the PS4 can't run")}};
    return checks.find(card.hash).value_or(Verdict{});
}

void App::refreshShown() {
    // Nothing disappears from under the player's eyes: maps on the screen and above it stay where they are.
    size_t seen = size_t(int(scrollOf[DISCOVER]) / ROW + (BOTTOM - TOP) / ROW + 2) * COLUMNS;
    std::vector<size_t>& shown = results.shown;
    shown.resize(std::min(shown.size(), std::max(seen, size_t(focusOf[DISCOVER]) + 1)));
    for (size_t i = shown.empty() ? 0 : shown.back() + 1; i < results.found.size(); ++i)
        if (!settings.hideUnsupported || verdictOf(results.found[i]).fit != Fit::No) shown.push_back(i);
}

void App::flip(bool Settings::*field) {
    settings.*field = !(settings.*field);
    try {
        saveSettings(settings);
    } catch (const Refuse& e) {
        settings.*field = !(settings.*field);
        return message("The setting could not be saved", sentence(e.what()));
    }
    if (field == &Settings::automaticPacks) reloadLibrary(), worker.run([](Http&) { updatePacks(); }, {});
    if (field == &Settings::mods) {
        checks.useMods(settings.mods);
        long need = std::count_if(songs.begin(), songs.end(), [](const Installed& s) { return s.entry.mods != 0; });
        if (need && !settings.mods) message("Songs that need mods", format("%ld of your songs use%s mods. Beat Saber leaves %s out until you turn Mods on again.", need, need == 1 ? "s" : "", need == 1 ? "it" : "them"));
    }
    if ((field == &Settings::hideUnsupported || field == &Settings::mods) && !showsLists()) results.shown.clear(), focusOf[DISCOVER] = 0, scrollOf[DISCOVER] = 0, refreshShown();
}

// ---- Library and setup -------------------------------------------------------------------------

void App::reloadLibrary() {
    songs.clear(), songOfMap.clear();
    libraryError.clear();
    try {
        songs = loadInstalled();
        std::reverse(songs.begin(), songs.end());  // Newest first.
        for (size_t i = 0; i < songs.size(); ++i)
            if (!songs[i].mapId.empty()) songOfMap.emplace(songs[i].mapId, i);
    } catch (const Refuse& e) {
        libraryError = e.what();
    }
    selecting = false, marked.clear();
    // The packs, with the one that was shown still open.
    const std::string open = packs.empty() ? "" : packs[size_t(packShown)].name;
    const bool own = !packs.empty() && packs[size_t(packShown)].own;
    packs = {{"All songs", {}, false}}, packShown = 0;
    for (size_t i = 0; i < songs.size(); ++i) packs[0].songs.push_back(i);
    playlists = loadPlaylists();
    const std::vector<Installed> oldestFirst(songs.rbegin(), songs.rend());
    for (const Pack& pack : choosePacks(oldestFirst, playlists, settings.automaticPacks)) {
        Shown view{pack.name, {}, pack.own};
        for (const Installed* song : pack.songs) view.songs.push_back(songs.size() - 1 - size_t(song - oldestFirst.data()));
        if (view.name == open && view.own == own) packShown = int(packs.size());
        packs.push_back(std::move(view));
    }
    focusOf[LIBRARY] = std::clamp(focusOf[LIBRARY], 0, std::max(0, int(listed().size()) - 1));
    dirty = true;
}

void App::showPack(int number) {
    if (number == packShown) return;
    packShown = number;
    focusOf[LIBRARY] = 0, scrollOf[LIBRARY] = 0;
}

// ---- Playlists ---------------------------------------------------------------------------------

void App::songMenu() {
    std::vector<Installed> chosen;
    std::vector<std::string> maps;
    for (size_t i : listed())
        if (marked.count(songs[i].entry.id)) chosen.push_back(songs[i]), maps.push_back(songs[i].mapId);
    const Shown& view = packs[size_t(packShown)];
    std::vector<Action> rows{{"Add to a playlist", [this, maps] { choosePlaylist(maps); }}};
    auto edited = [this, name = view.name](auto change) {
        std::vector<Playlist> lists = playlists;
        for (size_t i = 0; i < lists.size(); ++i)
            if (lists[i].name == name) {
                change(lists, i);
                break;
            }
        return lists;
    };
    if (view.own) {
        rows.push_back({"Take out of “" + view.name + "”", [this, edited, maps, name = view.name] {
                            changePlaylists(edited([&](std::vector<Playlist>& lists, size_t at) {
                                                auto& all = lists[at].maps;
                                                all.erase(std::remove_if(all.begin(), all.end(), [&](const std::string& m) { return contains(maps, m); }), all.end());
                                                if (all.empty()) lists.erase(lists.begin() + long(at));
                                            }), name);
                        }});
        rows.push_back({"Rename this playlist", [this, edited, name = view.name] {
                            nameKeyboard("Name of the playlist", name, [this, edited](const std::string& typed) {
                                for (const Playlist& other : playlists)
                                    if (other.name == typed) return;
                                changePlaylists(edited([&](std::vector<Playlist>& lists, size_t at) { lists[at].name = typed; }), typed);
                            });
                        }});
        rows.push_back({"Delete this playlist, keep the songs", [this, edited] { changePlaylists(edited([](std::vector<Playlist>& lists, size_t at) { lists.erase(lists.begin() + long(at)); }), ""); }});
    }
    rows.push_back({"Remove from this PS4", [this, chosen] { remove(chosen); }});
    rows.push_back({"Cancel", {}});
    Dialog menu{plural(chosen.size(), "song") + " selected", {}, {}, {}, [rows](int choice) { if (auto run = rows[size_t(choice)].run) run(); }, false, true};
    for (const Action& row : rows) menu.buttons.push_back(row.label);
    dialog = std::move(menu);
}

void App::choosePlaylist(const std::vector<std::string>& maps) {
    auto add = [this, maps](const std::string& name) {
        std::vector<Playlist> lists = playlists;
        auto at = std::find_if(lists.begin(), lists.end(), [&](const Playlist& p) { return p.name == name; });
        if (at == lists.end()) {
            if (lists.size() >= MAX_PLAYLISTS) return;
            at = lists.insert(lists.end(), Playlist{name, {}});
        }
        for (const std::string& key : maps)
            if (!key.empty() && !contains(at->maps, key)) at->maps.push_back(key);
        if (!at->maps.empty()) changePlaylists(lists, name);
    };
    auto create = [this, add] { nameKeyboard("Name of the new playlist", "", add); };
    if (playlists.empty()) return create();
    std::vector<std::string> names, rows;
    for (const Playlist& list : playlists) names.push_back(list.name), rows.push_back(list.name);
    if (names.size() < MAX_PLAYLISTS) rows.push_back("New playlist");
    rows.push_back("Cancel");
    dialog = Dialog{"Add to a playlist", {}, {}, rows, [names, add, create, last = int(rows.size()) - 1](int choice) {
                        if (choice < int(names.size())) add(names[size_t(choice)]);
                        else if (choice != last) create();
                    }, false, true};
}

void App::nameKeyboard(const std::string& title, const std::string& text, std::function<void(const std::string&)> use) {
    keyboard = Keyboard{title, text};
    named = [use](const std::string& typed) {
        if (const std::string name = playlistName(typed); !name.empty()) use(name);
    };
}

void App::forget(const std::vector<std::string>& maps) {  // Of songs that were removed.
    std::vector<Playlist> lists;
    for (Playlist list : playlists) {
        list.maps.erase(std::remove_if(list.maps.begin(), list.maps.end(), [&](const std::string& m) { return contains(maps, m); }), list.maps.end());
        if (!list.maps.empty()) lists.push_back(std::move(list));
    }
    try {
        savePlaylists(lists);
    } catch (const Refuse&) {  // The songs are gone from the packs anyway.
    }
}

void App::changePlaylists(std::vector<Playlist> lists, const std::string& show) {
    try {
        savePlaylists(lists);
    } catch (const Refuse& e) {
        return message("The playlist could not be saved", sentence(e.what()));
    }
    reloadLibrary();
    int number = 0;
    for (size_t i = 1; i < packs.size(); ++i)
        if (packs[i].own && packs[i].name == show) number = int(i);
    showPack(number);
    worker.run([](Http&) { updatePacks(); }, {});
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
    if (!setupKnown && !setup.ready()) tab = SETTINGS;  // First start.
    setupKnown = true;
    dirty = true;
}

bool App::needsSetup() {
    if (setup.ready()) return false;
    dialog = Dialog{"Set up OrBeats first", {"Beat Saber needs the OrBeats plugin to show your songs. Installing it takes a moment."}, {},
                    {"Go to Setup", "Not now"}, [this](int choice) { if (!choice) openTab(SETTINGS); }};
    return true;
}

std::shared_ptr<App::Pending> App::prepare(Http& http, const MapCard& card, bool mods) {
    auto pending = std::make_shared<Pending>();
    pending->card = card;
    pending->files = download(http, card, [this](size_t done, size_t total) { worker.done = done, worker.total = total; });
    worker.post([this] { if (step == Step::Downloading) step = Step::Converting; });
    try {
        pending->made = convertMap(pending->files, mods);
    } catch (const Refuse& e) {
        checks.add(card.hash, {Fit::No, {e.what()}});
        throw;
    }
    checks.add(card.hash, {pending->made.changes.empty() ? Fit::Full : Fit::Changes, pending->made.changes});
    return pending;
}

void App::install(const MapCard& card) {
    if (needsSetup()) return;
    const Installed* old = installedMap(card.id);
    if (!old && songs.size() >= MAX_SONGS) return message("Your library is full", format("There is room for %d songs. Remove one first.", int(MAX_SONGS)));
    step = Step::Downloading;
    checks.pause = true;
    worker.run(
        [this, card, mods = settings.mods, replaces = old ? old->entry.id : ""](Http& http) {
            auto pending = prepare(http, card, mods);
            pending->replaces = replaces;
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

// ---- Whole playlists ---------------------------------------------------------------------------

void App::askInstallAll() {
    if (results.found.empty() || (!results.ended && results.found.size() < MAX_SONGS) || needsSetup()) return;
    size_t mine = 0, full = 0, changed = 0, never = 0;
    for (const MapCard& card : results.found) {
        if (installedMap(card.id)) ++mine;
        else if (Fit fit = verdictOf(card).fit; fit == Fit::Full) ++full;
        else if (fit == Fit::Changes) ++changed;
        else if (fit == Fit::No) ++never;
    }
    const size_t open = results.found.size() - mine - never, room = MAX_SONGS - std::min(MAX_SONGS, songs.size());
    if (!open) return message("Nothing to install", mine ? "You already have every map of this playlist that works on the PS4." : "None of these maps work on the PS4.", false);
    if (!room) return message("Your library is full", format("There is room for %d songs. Remove some first.", int(MAX_SONGS)));
    std::vector<std::string> facts;
    if (mine) facts.push_back(plural(mine, "map") + (mine == 1 ? " is" : " are") + " installed already.");
    if (never) facts.push_back(plural(never, "map") + " can't be installed.");
    if (changed) facts.push_back(plural(changed, "map") + (changed == 1 ? " plays" : " play") + " with changes.");
    if (size_t unknown = open - full - changed) facts.push_back(plural(unknown, "map") + (unknown == 1 ? " is" : " are") + " not checked yet. OrBeats finds out on the way and skips what doesn't work.");
    if (open > room) facts.push_back(format("There is only room for %zu more.", room));
    const bool choice = open != full;
    std::vector<std::string> buttons{"Install " + plural(open, "map")};
    if (choice) buttons.push_back("Only what plays fully");
    buttons.push_back("Cancel");
    dialog = Dialog{"Install this playlist?", {"Its songs also become a playlist of yours, which is a pack in Beat Saber. A long one takes a while, and you can stop at any time."}, facts, buttons,
                    [this, choice](int chosen) {
                        if (chosen == 0 || (choice && chosen == 1)) installAll(chosen == 1);
                    }};
}

void App::installAll(bool onlyFull) {
    batch = {};
    batch.name = playlistName(openList->name);
    auto cards = std::make_shared<std::vector<MapCard>>();
    const size_t room = MAX_SONGS - songs.size();
    for (const MapCard& card : results.found) {
        batch.maps.push_back(card.id);
        if (installedMap(card.id) || verdictOf(card).fit == Fit::No) continue;
        if (cards->size() < room) cards->push_back(card);
        else ++batch.beyond;
    }
    batch.total = cards->size();
    step = Step::Batch;
    checks.pause = true;
    worker.run(
        [this, cards, onlyFull, mods = settings.mods, result = std::make_shared<Batch>(batch)](Http& http) {
            try {
                for (const MapCard& card : *cards) {
                    if (worker.cancel) throw Cancelled();
                    worker.done = worker.total = 0;
                    worker.post([this, at = result->at, title = card.title] { batch.at = at, batch.title = title; });
                    std::string why;
                    try {
                        std::shared_ptr<Pending> pending;
                        for (int tries = 1; !pending; ++tries) {
                            try {
                                pending = prepare(http, card, mods);
                            } catch (const NoConnection& e) {
                                if (tries == 3) {
                                    result->stopped = e.what();
                                    break;
                                }
                                for (int i = 0; i < 20 && !worker.cancel; ++i) platform::sleepMs(100);
                            }
                        }
                        if (!pending) break;
                        const bool full = pending->made.changes.empty();
                        if (full || !onlyFull) {
                            Prepared song = prepareSong(pending->files, pending->made, card.details, card.hash);
                            pending->files.clear();
                            try {
                                installSong(song, "");
                            } catch (const Refuse& e) {  // The disk is full, for example: the next one would fail as well.
                                result->stopped = e.what();
                                break;
                            }
                            ++(full ? result->full : result->changed);
                        } else {
                            why = "it would play with changes";
                        }
                    } catch (const Refuse& e) {
                        why = e.what();
                    } catch (const std::bad_alloc&) {
                        why = "it needs more memory than the PS4 has";
                    }
                    if (!why.empty()) result->left.push_back(card.title + ": " + sentence(why)), platform::log("left out " + card.id + ": " + why);
                    ++result->at;
                }
            } catch (const Cancelled&) {
                result->cancelled = true;
            }
            worker.post([this, result] { finishBatch(*result); });
        },
        [this](const std::string& error) {
            step = Step::None, checks.pause = false;
            reloadLibrary();
            message("The playlist can't be installed", sentence(error));
        });
}

void App::finishBatch(const Batch& result) {
    step = Step::None, checks.pause = false;
    reloadLibrary();
    std::vector<Playlist> lists = playlists;
    auto mine = std::find_if(lists.begin(), lists.end(), [&](const Playlist& p) { return p.name == result.name; });
    std::vector<std::string> keys;
    for (const std::string& id : result.maps)
        if (installedMap(id) && (mine == lists.end() || !contains(mine->maps, id))) keys.push_back(id);
    const size_t installed = result.full + result.changed;
    bool listed_ = mine != lists.end();
    if (!result.name.empty() && !keys.empty() && (listed_ || lists.size() < MAX_PLAYLISTS)) {
        if (!listed_) mine = lists.insert(lists.end(), Playlist{result.name, {}});
        mine->maps.insert(mine->maps.end(), keys.begin(), keys.end());
        listed_ = true;
        const int before_ = packShown;
        changePlaylists(lists, result.name);
        if (tab != LIBRARY && before_ < int(packs.size())) showPack(before_);
    } else if (installed) {
        worker.run([](Http&) { updatePacks(); }, {});
    }
    if (dialog) return;  // The playlist could not be saved.
    std::vector<std::string> text;
    if (installed) {
        text.push_back((listed_ ? "You'll find " + std::string(installed == 1 ? "it" : "them") + " in your playlist “" + result.name + "”, which is a pack in Beat Saber the next time you start the game."
                                : format("You already have %zu playlists, so these songs are only under All songs.", MAX_PLAYLISTS)));
        if (result.changed) text.push_back(plural(result.changed, "map") + (result.changed == 1 ? " plays" : " play") + " with changes. The page of a song shows which.");
    }
    if (!result.stopped.empty()) text.push_back(sentence(result.stopped) + " You can install the rest later from the same playlist.");
    if (result.beyond) text.push_back(format("Your library is full, so %zu more did not fit.", result.beyond));
    if (!result.left.empty()) text.push_back("Not installed:");
    if (text.empty()) text.push_back("Nothing was changed.");
    std::string title = installed ? plural(installed, "map") + " installed" : "No maps were installed";
    if (result.cancelled || !result.stopped.empty()) title = format("Stopped: %zu of %zu maps installed", installed, result.total);
    dialog = Dialog{title, text, result.left, {"OK"}, {}, !result.stopped.empty()};
}

void App::save(std::shared_ptr<Pending> pending) {
    step = Step::Saving;
    checks.pause = true;
    worker.run(
        [this, pending](Http&) {
            Prepared song = prepareSong(pending->files, pending->made, pending->card.details, pending->card.hash);
            installSong(song, pending->replaces);
            updatePacks();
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
    std::vector<std::string> ids, titles, maps;
    size_t bytes = 0;
    for (const Installed& s : chosen) ids.push_back(s.entry.id), maps.push_back(s.mapId), titles.push_back(s.entry.title), bytes += sizeOf(s.entry);
    const bool one = chosen.size() == 1;
    std::string what = one ? "Remove this song?" : format("Remove %zu songs?", chosen.size());
    std::string text = (one ? "“" + titles[0] + "”" : chosen.size() == songs.size() ? "All your songs" : "These songs") + " will be deleted from this PS4, which frees " + megabytes(bytes) +
                       ". You can install " + (one ? "it" : "them") + " again later.";
    dialog = Dialog{what, {text}, one || chosen.size() == songs.size() ? std::vector<std::string>{} : titles, {one ? "Remove" : format("Remove %zu songs", chosen.size()), "Cancel"},
                    [this, ids, maps](int choice) {
                        if (choice) return;
                        step = Step::Removing, removing = ids.size();
                        worker.run(
                            [this, ids, maps](Http&) {
                                removeSongs(ids);
                                updatePacks();
                                worker.post([this, maps] {
                                    step = Step::None;
                                    forget(maps);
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
            worker.post([this, first = !setup.ready()] {
                settingUp = false, focusOf[SETTINGS] = 0;
                reloadSetup();
                reloadLibrary();
                if (!first || !setup.ready()) return;
                openTab(DISCOVER);
                message("OrBeats is ready", "Pick a map and install it, then start Beat Saber. Your songs have a tab of their own in the song selection. If they are missing there, turn on plugins in GoldHEN's settings.", false);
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

// ---- New versions ------------------------------------------------------------------------------

void App::lookForNews() {
    news = loadNews();
    if (isNewer(news.app, APP_VERSION)) setup.latestApp = news.app, newsToTell = news.told != news.app;
    const int64_t today = platform::unixTime();
    if (news.checked <= today && today - news.checked < 20 * 3600) return;
    quiet.run(
        [this, today](Http& http) {
            SetupState state;
            fetchLatest(http, state);
            quiet.post([this, today, latest = state.latestApp] {
                news.checked = today, news.app = latest;
                if (isNewer(latest, APP_VERSION)) setup.latestApp = latest, newsToTell = news.told != latest;
                try {
                    saveNews(news);
                } catch (const Refuse&) {  // It asks again next time.
                }
            });
        },
        {});  // Offline: nobody asked for it.
}

void App::tellNews() {
    newsToTell = false;
    news.told = setup.latestApp;
    try {
        saveNews(news);
    } catch (const Refuse&) {
    }
    message("OrBeats " + setup.latestApp + " is available", "You have " APP_VERSION ". Get the new package from github.com/Wkrotik/Orbeats and install it over this one. Your songs stay.", false);
}

std::vector<App::Action> App::mapActions() {
    std::vector<Action> out;
    const Installed* mine = installedMap(map->id);
    if (!mine && mapFromLibrary) mine = focusedSong();
    if (!mine && verdictOf(*map).fit == Fit::No) return {{"Back", [this] { map.reset(); }}};
    if (!mine) out.push_back({"Install", [this] { install(MapCard(*map)); }, true});
    else if (!newerHash.empty()) out.push_back({"Update", [this] { install(MapCard(*map)); }, true});
    if (mine) out.push_back({"Remove", [this, song = *mine] { remove({song}); }});
    out.push_back({"Back", [this] { map.reset(); }});
    return out;
}

std::vector<App::Action> App::setupActions() {
    return {{setup.plugin.installed.empty() ? "Install the plugin" : "Update the plugin", [this] { setUp(); }, true}};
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
            {"In Beat Saber", "Your songs", "Adds your installed songs to the game.", &Settings::songs, {}},
            {"", "Tab for your songs", "Shows them in a tab of their own. When this is off, they are a pack next to the game's packs.", &Settings::ownTab, {}},
            {"", "Packs by music style", "Adds packs such as Rock or K-Pop, when BeatSaver knows the style, and one with your newest songs.", &Settings::automaticPacks, {}},
            {"", "ScoreSaber scores", "Shows the world's best scores for your songs.", &Settings::scoresaber, {}},
            {"", "Skip the health warning", "Goes straight to the menu when the game starts.", &Settings::skipHealthWarning, {}},
            {"", "Hide the shop banner", "Removes the advertisement for music packs from the main menu.", &Settings::hidePromotion, {}},
            {"", "Maps with mods (experimental)", "Plays maps for Noodle Extensions, Mapping Extensions and Chroma. Heavy ones can crash the game.", &Settings::mods, {}},
            {"Add-ons", "Mods page", "A page next to the main menu, where you choose your models, the camera and more while you play.", &Settings::modsPage, {}},
            {"", "Custom sabers, stages and characters", "Uses the models in /data/bsmods. You choose them on the Mods page.", &Settings::customModels, {}},
            {"", "Replays", "Records the songs you finish. A Replay button next to Play shows them again.", &Settings::replays, {}},
            {"", "Camera for the TV", "Gives the TV a smooth or third-person view of its own. This can lower the frame rate.", &Settings::camera, {}},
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
        if (i == SETTINGS && (!setup.ready() || isNewer(setup.latestApp, APP_VERSION))) c.ring(float(x + width + 14), 78, 6, 0, AMBER);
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

bool App::onScreen(size_t card) const {
    const int y = int(card) / COLUMNS * ROW - int(scrollOf[tab]);
    return y + ROW > 0 && y < BOTTOM - TOP + ROW;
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
    const bool lists = showsLists();
    if (openList) {
        std::string right = openList->owner.empty() ? "" : "by " + openList->owner + " · ";
        right += plural(results.ended || openList->maps < 0 ? results.found.size() : size_t(openList->maps), "map");
        if (size_t hidden = results.found.size() - results.shown.size(); hidden && results.ended) right += format(", %zu hidden", hidden);
        const int width = Canvas::measure(medium, 28, right);
        c.text(medium, 28, Canvas::W - MARGIN - width, 206, right, MUTED);
        c.text(bold, 44, MARGIN, 208, openList->name, INK, WIDTH - width - 50);
    } else {
        Rect box{MARGIN, 160, 850, 68};
        c.fill(box, PANEL, 14);
        drawKey(c, TRIANGLE, box.x + 20, box.y + 34);
        const char* empty = lists ? "Search playlists" : "Search songs, artists and mappers";
        c.text(medium, 29, box.x + 74, box.y + 44, query.text.empty() ? empty : query.text, query.text.empty() ? MUTED : INK, box.w - 100);
        int x = box.right() + 40;
        x += drawKey(c, SQUARE, x, box.y + 34) + 18;
        for (int i = 0; i < int(std::size(SORTS)); ++i) {
            if (i == BEST_MATCH && query.text.empty()) continue;
            int width = Canvas::measure(medium, 27, SORTS[i].label);
            if (i == query.sort) c.fill({x, box.y + 8, width + 36, 52}, RAISED, 12);
            c.text(medium, 27, x + 18, box.y + 44, SORTS[i].label, i == query.sort ? INK : MUTED);
            x += width + 40;
        }
    }
    std::vector<Card> list;
    std::vector<MapCard> soon;  // Checked first: what is on the screen, then the next rows.
    const size_t top = size_t(scrollOf[DISCOVER]) / size_t(ROW) * COLUMNS;
    for (size_t i = 0; i < results.lists.size() && lists; ++i) {
        const ListCard& l = results.lists[i];
        const std::string count = l.maps < 0 ? "" : plural(size_t(l.maps), "map");
        list.push_back(onScreen(i) ? Card{l.name, count + (count.empty() || l.owner.empty() ? "" : " · ") + l.owner, l.coverUrl, false, Fit::Unknown, {}} : Card{});
    }
    for (size_t i = 0; i < results.shown.size() && !lists; ++i) {
        const MapCard& m = results.found[results.shown[i]];
        list.emplace_back();
        if (onScreen(i)) list.back() = {m.title, m.mapper.empty() ? m.artist : m.artist + " · " + m.mapper, m.coverUrl, installedMap(m.id) != nullptr, verdictOf(m).fit, {}};
        if (i >= top && i < top + 6 * COLUMNS && playable(m)) soon.emplace_back(), soon.back().hash = m.hash, soon.back().downloadUrl = m.downloadUrl, soon.back().seconds = m.seconds;
    }
    checks.want(soon);
    if (!list.empty()) drawGrid(c, {MARGIN, TOP, WIDTH, BOTTOM - TOP}, list);
    else if (!results.error.empty()) drawEmpty(c, "BeatSaver can't be reached", results.error);
    else if (results.loading || !results.ended) drawSpinner(c, Canvas::W / 2, 580, 30);
    else if (!results.found.empty()) drawEmpty(c, "No supported maps found", "These maps can't be installed on the PS4. To see them anyway, change it in Settings.");
    else if (openList) drawEmpty(c, "This playlist is empty", "Its maps are no longer on BeatSaver.");
    else drawEmpty(c, lists ? "No playlists found" : "No maps found", "Try another word, or fewer words.");
    if (step == Step::Batch) {
        const bool stopping = worker.cancel;
        const size_t done = worker.done, total = worker.total;
        drawSpinner(c, MARGIN + 14, 1026, 13);
        int x = MARGIN + 46;
        x += c.text(bold, 26, x, 1035, stopping ? "Stopping after this map" : format("Installing %zu of %zu", batch.at + 1, batch.total), INK) + 20;
        c.text(medium, 26, x, 1035, batch.title, MUTED, 1240 - x);
        const double part = (double(batch.at) + (total ? 0.6 * double(done) / double(total) : 0)) / double(std::max<size_t>(1, batch.total));
        c.fill({1270, 1021, 360, 10}, RAISED, 5);
        c.fill({1270, 1021, std::max(10, int(360 * std::min(1.0, part))), 10}, BLUE, 5);
        if (!stopping) x = 1680, x += drawKey(c, CIRCLE, x, 1026) + 12, c.text(medium, 26, x, 1035, "Stop", MUTED);
        return;
    }
    std::vector<std::pair<Button, std::string>> hints{{CROSS, list.empty() && !results.error.empty() ? "Try again" : "Open"}};
    if (openList) {
        if (!results.found.empty() && (results.ended || results.found.size() >= MAX_SONGS)) hints.push_back({SQUARE, "Install all"});
        hints.push_back({CIRCLE, "Back"});
    } else {
        hints.push_back({TRIANGLE, "Search"}), hints.push_back({SQUARE, "Change order"});
        if (!query.text.empty()) hints.push_back({CIRCLE, "Clear search"});
    }
    drawHints(c, hints);
    if (!list.empty() && !moveInUse && !lists) drawLegend(c);
    else if (!list.empty() && results.loading) drawSpinner(c, Canvas::W - MARGIN - 14, 1026, 13);
}

void App::drawLegend(Canvas& c) {  // What the badges mean, from right to left.
    int x = Canvas::W - MARGIN;
    for (auto [fit, label] : {std::pair(Fit::No, "Not supported"), std::pair(Fit::Changes, "With changes"), std::pair(Fit::Full, "Plays fully")}) {
        if (fit == Fit::No && settings.hideUnsupported) continue;
        x -= Canvas::measure(medium, 24, label);
        c.text(medium, 24, x, 1034, label, MUTED);
        x -= 28, drawBadge(c, float(x), 1026, 13, fit), x -= 40;
    }
    if (results.loading) drawSpinner(c, float(x), 1026, 13);
}

void App::drawLibrary(Canvas& c) {
    size_t bytes = 0, chosen = 0;
    std::vector<Card> list;
    for (size_t i : listed()) {
        const Installed& song = songs[i];
        const size_t size = sizeOf(song.entry);
        const bool on = selecting && marked.count(song.entry.id);
        bytes += size, chosen += on ? size : 0;
        list.emplace_back();
        if (!onScreen(list.size() - 1)) continue;
        list.back() = {song.card.title, song.card.artist + " · " + megabytes(size), song.card.coverUrl, false, Fit::Unknown, {}};
        if (selecting) list.back().marked = on;
    }
    if (!libraryError.empty()) return drawEmpty(c, "Your library can't be read", libraryError);
    if (list.empty()) return drawEmpty(c, "No songs yet", "Find maps in Discover. Everything you install shows up here and in Beat Saber.");
    std::string right = selecting ? megabytes(chosen) + " of " + megabytes(bytes) : plural(list.size(), "song") + " · " + megabytes(bytes);
    const int rightWidth = Canvas::measure(medium, 28, right);
    c.text(medium, 28, Canvas::W - MARGIN - rightWidth, 206, right, MUTED);
    if (selecting) {
        c.text(bold, 44, MARGIN, 208, marked.empty() ? "Select songs" : plural(marked.size(), "song") + " selected", INK);
    } else if (packs.size() == 1) {
        c.text(bold, 44, MARGIN, 208, "Your songs", INK);
    } else {  // The packs, as in the game. The row moves along so that the open one is always visible.
        const Rect area{MARGIN, 160, WIDTH - rightWidth - 40, 68};
        std::vector<int> widths;
        int before_ = 0, all = 0;
        for (size_t i = 0; i < packs.size(); ++i) {
            widths.push_back(std::min(420, Canvas::measure(bold, 29, packs[i].name)) + 40);
            if (int(i) < packShown) before_ += widths.back() + 8;
            all += widths.back() + 8;
        }
        const int here = widths[size_t(packShown)], next = size_t(packShown) + 1 < packs.size() ? 90 : 0;
        int x = area.x - std::clamp(before_ + here + next - area.w, 0, std::max(0, all - area.w));
        c.clip = area;
        for (size_t i = 0; i < packs.size(); ++i) {
            const bool on = int(i) == packShown;
            if (on) c.fill({x, area.y + 6, widths[i], 54}, RAISED, 13);
            c.text(on ? bold : medium, 29, x + 20, area.y + 43, packs[i].name, on ? INK : MUTED, 420);
            x += widths[i] + 8;
        }
        c.clip = {0, 0, Canvas::W, Canvas::H};
    }
    drawGrid(c, {MARGIN, TOP, WIDTH, BOTTOM - TOP}, list);
    if (step == Step::Removing) {
        drawSpinner(c, MARGIN + 14, 1026, 13);
        c.text(medium, 26, MARGIN + 46, 1035, "Removing " + plural(removing, "song"), INK);
    } else if (!selecting) {
        std::vector<std::pair<Button, std::string>> hints{{CROSS, "Open"}, {SQUARE, "Select songs"}};
        if (packs.size() > 1) hints.push_back({TRIANGLE, "Next pack"});
        drawHints(c, hints);
    } else {
        std::vector<std::pair<Button, std::string>> hints{{CROSS, "Select"}, {TRIANGLE, marked.size() == list.size() ? "Select none" : "Select all"}};
        if (!marked.empty()) hints.push_back({SQUARE, "Playlist or remove"});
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

void App::drawPreview(Canvas& c, int x, int y, int width) {
    const Player::State state = player.state();
    if (state == Player::Silent) return;
    if (state == Player::Failed) return void(c.text(medium, 25, x, y + 24, "This preview can't be played.", MUTED, width));
    if (state == Player::Loading) drawSpinner(c, float(x + 14), float(y + 14), 11);
    else c.fill({x, y + 9, 5, 12}, BLUE, 2), c.fill({x + 9, y, 5, 28}, BLUE, 2), c.fill({x + 18, y + 6, 5, 18}, BLUE, 2);
    c.fill({x + 42, y + 10, width - 42, 8}, RAISED, 4);
    if (state == Player::Playing) c.fill({x + 42, y + 10, std::max(8, int((width - 42) * player.position())), 8}, BLUE, 4);
}

void App::drawMap(Canvas& c) {
    const MapCard& m = *map;
    const Installed* mine = installedMap(m.id);
    if (!mine && mapFromLibrary) mine = focusedSong();
    drawCover(c, m.coverUrl, MARGIN, 190, 480);
    drawPreview(c, MARGIN, 696, 480);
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
        if (playable(m) && !m.hash.empty()) checks.want({m});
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
        static const char* const LABELS[] = {"", "Downloading", "Converting for the PS4", "Saving", "Removing", ""};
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
    std::vector<std::pair<Button, std::string>> hints{{CROSS, "Select"}};
    if (!m.previewUrl.empty()) hints.push_back({TRIANGLE, player.state() == Player::Loading || player.state() == Player::Playing ? "Stop" : "Listen"});
    hints.push_back({CIRCLE, "Back"});
    drawHints(c, hints);
}

void App::drawSetup(Canvas& c) {
    const PluginState& p = setup.plugin;
    c.text(bold, 44, MARGIN, 208, "Set up OrBeats", INK);
    std::string state = p.installed.empty() ? "Beat Saber needs the OrBeats plugin to show your songs. GoldHEN loads it when the game starts." :
                        p.fits ? "Version " + p.installed + " of the plugin is turned off, or listed together with an older part." :
                        "Version " + p.installed + " of the plugin is too old for this app. Your songs stay installed.";
    c.text(medium, 30, MARGIN, 262, state, MUTED, WIDTH);
    int y = 316;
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

std::vector<Rect> App::settingBoxes(const std::vector<Row>& rows) {
    std::vector<Rect> out;
    int y = 14;
    for (const Row& row : rows) {
        if (!row.group.empty()) y += out.empty() ? 36 : 55;
        out.push_back({MARGIN, y, WIDTH, 80});
        y += 91;
    }
    return out;
}

void App::drawSettings(Canvas& c) {
    auto rows = settingRows();
    focus() = std::clamp(focus(), 0, int(rows.size()) - 1);
    const auto boxes = settingBoxes(rows);
    c.clip = {MARGIN - 20, SETTINGS_TOP, WIDTH + 40, BOTTOM - SETTINGS_TOP};
    const int top = SETTINGS_TOP - int(std::lround(scrollOf[SETTINGS]));
    for (int i = 0; i < int(rows.size()); ++i) {
        const Row& row = rows[size_t(i)];
        Rect box = boxes[size_t(i)];
        box.y += top;
        const int y = box.y;
        if (!row.group.empty()) c.text(bold, 27, MARGIN, y - 18, row.group, MUTED);
        c.fill(box, PANEL, 16);
        c.text(bold, 30, box.x + 32, y + 35, row.title, INK);
        c.text(medium, 25, box.x + 32, y + 66, row.text, MUTED, WIDTH - 480);
        const int right = box.right() - 32, middle = y + box.h / 2;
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
    }
    c.clip = {0, 0, Canvas::W, Canvas::H};
    if (const int end = boxes.back().bottom() + 14, area = BOTTOM - SETTINGS_TOP; end > area) {  // Scroll bar.
        const int thumb = area * area / end;
        c.fill({Canvas::W - 56, SETTINGS_TOP, 6, area}, PANEL, 3);
        c.fill({Canvas::W - 56, SETTINGS_TOP + int((area - thumb) * std::min(1.0, scrollOf[SETTINGS] / (end - area))), 6, thumb}, RAISED, 3);
    }
    if (!setup.problem.empty()) c.text(medium, 26, MARGIN, 1072, setup.problem, RED, WIDTH);
    drawHints(c, {{CROSS, rows[size_t(focus())].field ? "Turn on or off" : "Select"}});
    std::string note = "Changes for Beat Saber apply the next time you start it.";
    if (!moveInUse) c.text(medium, 24, Canvas::W - MARGIN - Canvas::measure(medium, 24, note), 1035, note, MUTED);
}

void App::drawDialog(Canvas& c) {
    Dialog& d = *dialog;
    c.fill({0, 0, Canvas::W, Canvas::H}, 0xB0000000);
    if (d.menu) return drawMenu(c);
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

void App::drawMenu(Canvas& c) {
    const Dialog& d = *dialog;
    constexpr int W = 860, PAD = 50, HEIGHT = 74, SHOWN = 10;
    const int count = int(d.buttons.size()), visible = std::min(count, SHOWN), first = std::clamp(d.focus - SHOWN / 2, 0, count - visible);
    const int height = PAD + 84 + visible * HEIGHT + PAD - 10;
    const Rect box{(Canvas::W - W) / 2, (Canvas::H - height) / 2, W, height};
    c.fill(box, PANEL, 24);
    c.outline(box, LINE, 24, 2);
    c.text(bold, 42, box.x + PAD, box.y + PAD + 36, d.title, INK, W - 2 * PAD);
    int y = box.y + PAD + 84;
    for (int i = first; i < first + visible; ++i, y += HEIGHT) {
        const bool here = i == d.focus;
        if (here) c.fill({box.x + PAD - 24, y, W - 2 * PAD + 48, HEIGHT - 8}, BLUE, 14);
        c.text(here ? bold : medium, 31, box.x + PAD, y + 44, d.buttons[size_t(i)], here ? ON_BLUE : INK, W - 2 * PAD);
    }
    if (count > visible) {
        const int track = visible * HEIGHT - 8, thumb = track * visible / count, from = box.y + PAD + 84;
        c.fill({box.right() - 18, from, 6, track}, RAISED, 3);
        c.fill({box.right() - 18, from + (track - thumb) * first / (count - visible), 6, thumb}, MUTED, 3);
    }
}

}  // namespace orb
