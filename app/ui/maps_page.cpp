#include "maps_page.h"

#include "map_mods.h"

#include <algorithm>
#include <cmath>

#include "game_files.h"
#include "map_stages.h"
#include "quest_catalog.h"
#include "platform.h"

namespace orb {

using namespace look;

static Color difficultyColor(const std::string& chart) {
    static const std::pair<const char*, Color> SHADES[] = {{"Easy", 0xFF6FD6A0}, {"Normal", 0xFF74BDFF}, {"Hard", 0xFFFFB060}, {"Expert", 0xFFFF858F}, {"Expert+", 0xFFD3A2FF}};
    for (auto [name, color] : SHADES)
        if (chart == name || endsWith(chart, std::string(" ") + name)) return color;
    return MUTED;
}

MapsPage::MapsPage(Kit& shared) : Page(shared) {
    kit.onSetting.push_back([this](bool Settings::*field) { changed(field); });
}
void MapsPage::start() {
    checks.useMods(mapMods = installedMapMods());
    reload();
    startSearch(finders[0]);
}
void MapsPage::opened() {
    if (const unsigned now = installedMapMods(); now != mapMods) checks.useMods(mapMods = now), showAgain();  // One was installed or removed in Mods.
}
bool MapsPage::loading() { return checks.working(); }

// ---- Moving around -----------------------------------------------------------------------------

void MapsPage::left() {
    map.reset(), player.stop();
    selection.stop(), top.active = false;
}
void MapsPage::openView(View next) {
    if (next == view) return;
    view = next, selection.stop();
    if (view == LISTS && !finder().number) startSearch(finder());
}

std::vector<BarItem> MapsPage::views() {
    if (map || selection.on || (view != INSTALLED && finder().openList)) return {};
    auto tabs = bar();
    tabs.resize(3);  // Shoulder buttons change views, never trigger a pack action.
    return tabs;
}
std::vector<BarItem> MapsPage::bar() {
    std::vector<BarItem> out;
    const std::pair<View, const char*> VIEWS[] = {{BROWSE, "Browse"}, {LISTS, "Playlists"}, {INSTALLED, "Installed"}};
    for (auto [which, label] : VIEWS) out.push_back({label, [this, to = which] { openView(to); }, which == view});
    if (view == INSTALLED) {
        if (packs.size() > 1)
            out.push_back({packs[size_t(packShown)].name, [this] {
                               std::vector<Action> rows;
                               for (size_t i = 0; i < packs.size(); ++i) rows.push_back({packs[i].name, [this, i] { showPack(int(i)); }});
                               kit.menu("Show a pack", rows, packShown);
                           }, false, TRIANGLE});
        if (!songs.empty()) out.push_back({songList.filter ? SongList::filters[songList.filter] : SongList::orders[songList.order], [this] {
            std::vector<Action> rows;
            auto refresh = [this] { applyList(); shelf.focus = shelf.scroll = 0; kit.dirty = true; };
            for (int i = 0; i < int(std::size(SongList::orders)); ++i)
                rows.push_back({SongList::orders[i], [this, i, refresh] { songList.order = i; refresh(); }});
            rows.push_back({std::string("Filter: ") + SongList::filters[songList.filter], [this, refresh] {
                std::vector<Action> choices;
                for (int i = 0; i < int(std::size(SongList::filters)); ++i)
                    choices.push_back({SongList::filters[i], [this, i, refresh] { songList.filter = i; refresh(); }});
                kit.menu("Filter installed songs", choices, songList.filter);
            }});
            kit.menu("Order and filter", rows, songList.order);
        }, false, SQUARE});
        if (listed().size() > 1) out.push_back({"Random song", [this] {
            uint32_t seed = 0;
            if (!platform::randomBytes(&seed, sizeof(seed))) seed = uint32_t(platform::milliseconds());
            int pick = quest::pickSong(int(listed().size()), seed);
            if (pick < 0) return;
            shelf.focus = pick;
            top.active = false;
            kit.dirty = true;
        }});
        return out;
    }
    Finder& f = finder();
    const char* empty = view == LISTS ? "Search playlists" : "Search songs, artists and mappers";
    out.push_back({f.query.text.empty() ? empty : f.query.text, [this, &f] {
                       kit.keyboard = Kit::Keyboard{view == LISTS ? "Search playlists on BeatSaver" : "Search BeatSaver", f.query.text, [this, &f](const std::string& typed) {
                                                        if (trim(typed) == f.query.text) return;
                                                        f.query.text = trim(typed);
                                                        f.query.sort = f.query.text.empty() ? 0 : BEST_MATCH;
                                                        startSearch(f);
                                                    }};
                   }, false, TRIANGLE, 640, f.query.text.empty()});
    if (view == BROWSE)
        out.push_back({f.query.filter ? SEARCH_FILTERS[f.query.filter] : SORTS[f.query.sort].label, [this, &f] {
                           std::vector<Action> rows;
                           int at = 0;
                           for (int i = 0; i < int(std::size(SORTS)); ++i) {
                               if (i == BEST_MATCH && f.query.text.empty()) continue;
                               if (i == f.query.sort) at = int(rows.size());
                               rows.push_back({SORTS[i].label, [this, &f, i] { f.query.sort = i, startSearch(f); }});
                           }
                           rows.push_back({std::string("Filter: ") + SEARCH_FILTERS[f.query.filter], [this, &f] {
                               std::vector<Action> filters;
                               for (int i = 0; i < int(std::size(SEARCH_FILTERS)); ++i)
                                   filters.push_back({SEARCH_FILTERS[i], [this, &f, i] { f.query.filter = i, startSearch(f); }});
                               kit.menu("Filter maps", filters, f.query.filter);
                           }});
                           kit.menu("Order and filter", rows, at);
                       }, false, SQUARE});
    return out;
}

void MapsPage::update(double seconds) {
    Finder& f = finder();
    if (!map) player.stop();
    kit.dirty |= player.state() != Player::Silent;
    if (checks.changed()) {
        refreshShown(finders[0]), refreshShown(finders[1]), kit.dirty = true;
        if (view != INSTALLED && selection.on) selection.keep(foundCards().ids);
    }
    // More for scrolling on. Of a playlist, everything that can be installed.
    if (view != INSTALLED && f.results.error.empty() && (f.openList && f.results.found.size() < MAX_SONGS ? true : f.results.grid.focus + 3 * COLUMNS >= resultCount())) loadMore(f);
    (view == INSTALLED ? shelf : f.results.grid).update(kit, seconds);
    if (step != Step::None || (view != INSTALLED && f.results.loading)) kit.dirty = true;  // Spinners turn.
}

void MapsPage::press(uint32_t button) {
    if (step != Step::None) {  // Only downloads can be stopped.
        if (button == CIRCLE && (step == Step::Downloading || step == Step::Batch)) kit.worker.cancel = true;
        return;
    }
    if (map) pressMap(button);
    else if (view == INSTALLED) pressInstalled(button);
    else pressFinder(button);
}

void MapsPage::pressMap(uint32_t button) {
    const auto actions = mapActions();
    const int count = int(actions.size());
    if (button == CIRCLE) map.reset();
    else if (button == TRIANGLE && !map->previewUrl.empty()) player.state() == Player::Loading || player.state() == Player::Playing ? player.stop() : player.play(map->previewUrl);
    else if (button == LEFT) mapFocus = std::max(0, mapFocus - 1);
    else if (button == RIGHT) mapFocus = std::min(count - 1, mapFocus + 1);
    else if (button == CROSS && count) actions[size_t(std::clamp(mapFocus, 0, count - 1))].run();
}

void MapsPage::pressFinder(uint32_t button) {
    Finder& f = finder();
    const int count = resultCount();
    if (!showsLists() && (selection.on || button == OPTIONS)) {
        const auto cards = foundCards();
        const auto install = [&] {
            std::vector<MapCard> chosen;
            for (const MapCard& card : f.results.found)
                if (selection.marked.count(card.id)) chosen.push_back(card);
            askInstall(chosen, "");
        };
        if (selection.press(button, cards, install)) return void(top.active &= !selection.on);
        return f.results.grid.move(button, count);
    }
    if (!f.openList && top.press(button, bar(), f.results.grid.focus < COLUMNS, !count)) return;
    const int at = f.results.grid.focus;
    if (button == CROSS && !count && !f.results.error.empty()) startSearch(f);
    else if (button == CROSS && at < count) {
        if (showsLists()) openPlaylist(f.results.lists[size_t(at)]);
        else openMap(f.results.found[f.results.shown[size_t(at)]], false);
    } else if (f.openList && button == CIRCLE) closePlaylist();
    else if (f.openList && button == SQUARE) {
        if (!f.results.found.empty() && (f.results.ended || f.results.found.size() >= MAX_SONGS)) askInstall(f.results.found, playlistName(f.openList->name));
    }
    else if (!f.openList && button == CIRCLE && (!f.query.text.empty() || f.query.filter)) f.query = {}, startSearch(f);
    else f.results.grid.move(button, count);
    if (!f.results.error.empty() && button == DOWN) f.results.error.clear();  // Tries to load more once more.
}

Selection::Cards MapsPage::foundCards() {
    const Results& results = finder().results;
    Selection::Cards out;
    for (size_t i : results.shown)
        if (canChoose(results.found[i])) out.ids.push_back(results.found[i].id);
    if (size_t(results.grid.focus) < results.shown.size()) out.focused = results.found[results.shown[size_t(results.grid.focus)]].id;
    return out;
}

void MapsPage::openMap(const MapCard& card, bool fromLibrary) {
    map = card;
    mapFromLibrary = fromLibrary;
    mapFocus = 0;
    mapJustInstalled = false;
    newerHash.clear();
    const Installed* mine = installedMap(card.id);
    if (!mapFromLibrary) {
        if (mine && mine->mapHash != card.hash) newerHash = card.hash;
        return;
    }
    if (card.id.empty()) return;
    kit.worker.run(
        [this, id = card.id](Http& http) {
            MapCard latest = parseCard(parseJson(http.get("https://api.beatsaver.com/maps/id/" + id, 2'000'000)));
            kit.worker.post([this, latest] {
                const Installed* song = installedMap(latest.id);
                if (map && map->id == latest.id && song && song->mapHash != latest.hash) map = latest, newerHash = latest.hash;
            });
        },
        [](const std::string&) {});  // Offline: the installed song is still shown.
}

void MapsPage::openPlaylist(const ListCard& card) {
    Finder& f = finder();
    f.behind = std::move(f.results);
    f.openList = card;
    startSearch(f);
}
void MapsPage::closePlaylist() {
    Finder& f = finder();
    f.openList.reset();
    f.results = std::move(f.behind);
    f.results.loading = false, ++f.number;  // Whatever is still on its way is not wanted any more.
}

void MapsPage::startSearch(Finder& f) {
    f.results = {};
    ++f.number;
    loadMore(f);
}

void MapsPage::loadMore(Finder& f) {
    if (f.results.loading || f.results.ended) return;
    f.results.loading = true;
    int number = f.number;
    kit.worker.run(
        [this, &f, lists = &f == &finders[1], number, wanted = f.query, list = f.openList ? f.openList->id : "", page = f.results.nextPage](Http& http) {
            if (number != f.number) return;  // Another search was started meanwhile.
            auto part = std::make_shared<Results>();
            if (!list.empty()) {
                part->found = listMaps(http, list, page, part->ended);
            } else if (lists) {
                part->lists = searchLists(http, wanted.text, page, part->ended);
            } else {
                part->found = search(http, wanted, page);
                part->ended = part->found.empty();
                if (!page && !wanted.filter)
                    if (auto exact = mapByKey(http, wanted.text)) part->found.insert(part->found.begin(), std::move(*exact));
            }
            kit.worker.post([this, &f, number, part, page] {
                if (number != f.number) return;
                std::set<std::string> known;  // Something new can move the others to the next page.
                for (const MapCard& m : f.results.found) known.insert(m.id);
                for (const ListCard& l : f.results.lists) known.insert(l.id);
                for (MapCard& m : part->found)
                    if (known.insert(m.id).second) f.results.found.push_back(std::move(m));
                for (ListCard& l : part->lists)
                    if (known.insert(l.id).second) f.results.lists.push_back(std::move(l));
                f.results.nextPage = page + 1, f.results.ended = part->ended, f.results.loading = false;
                refreshShown(f);
            });
        },
        [&f, number](const std::string& error) {
            if (number == f.number) f.results.loading = false, f.results.error = error;
        });
}

// ---- Compatibility -----------------------------------------------------------------------------

bool MapsPage::playable(const MapCard& card) const { return !missingMods(card, mapMods); }
Verdict MapsPage::verdictOf(const MapCard& card) {
    // BeatSaver knows which difficulties rely on mods that change what is played.
    const unsigned missing = missingMods(card, mapMods);
    if (missing == NO_MOD) return {Fit::No, {"every difficulty needs " + (card.mods.empty() ? "a mod" : join(card.mods, ", ")) + ", which the PS4 can't run"}};
    if (missing) return {Fit::No, {"it needs " + mapModNames(missing) + ". You can install that in Mods"}};
    return checks.find(card.hash).value_or(Verdict{});
}

void MapsPage::refreshShown(Finder& f) {
    // Nothing disappears from under the player's eyes: maps on the screen and above it stay where they are.
    size_t seen = size_t(int(f.results.grid.scroll) / ROW + (BOTTOM - TOP) / ROW + 2) * COLUMNS;
    std::vector<size_t>& shown = f.results.shown;
    shown.resize(std::min(shown.size(), std::max(seen, size_t(f.results.grid.focus) + 1)));
    for (size_t i = shown.empty() ? 0 : shown.back() + 1; i < f.results.found.size(); ++i)
        if (!kit.settings.hideUnsupported || verdictOf(f.results.found[i]).fit != Fit::No) shown.push_back(i);
}

void MapsPage::changed(bool Settings::*field) {
    if (field == &Settings::automaticPacks) reload(), kit.worker.run([](Http&) { updateGame(); }, {});
    if (field == &Settings::hideUnsupported) showAgain();
}
void MapsPage::showAgain() {
    for (Finder& f : finders) f.results.shown.clear(), f.results.grid = {}, refreshShown(f);
}

std::vector<Action> MapsPage::mapActions() {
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

// ---- Drawing -----------------------------------------------------------------------------------

void MapsPage::draw(Canvas& c) {
    if (map) drawMap(c);
    else if (view == INSTALLED) drawInstalled(c);
    else drawFinder(c);
}

void MapsPage::drawFinder(Canvas& c) {
    Finder& f = finder();
    const bool lists = showsLists();
    if (selection.on) {
        selection.draw(kit, c, "map", plural(f.results.found.size(), "map") + (f.results.ended ? "" : " so far"));
    } else if (f.openList) {
        std::string right = f.openList->owner.empty() ? "" : "by " + f.openList->owner + " · ";
        right += plural(f.results.ended || f.openList->maps < 0 ? f.results.found.size() : size_t(f.openList->maps), "map");
        if (size_t hidden = f.results.found.size() - f.results.shown.size(); hidden && f.results.ended) right += format(", %zu hidden", hidden);
        const int width = Canvas::measure(kit.medium, 28, right);
        c.text(kit.medium, 28, Canvas::W - MARGIN - width, 206, right, MUTED);
        c.text(kit.bold, 44, MARGIN, 208, f.openList->name, INK, WIDTH - width - 50);
    } else {
        top.draw(kit, c, bar(), "");
    }
    std::vector<GridCard> list;
    std::vector<MapCard> soon;  // Checked first: what is on the screen, then the next rows.
    const size_t first = size_t(f.results.grid.scroll) / size_t(ROW) * COLUMNS;
    for (size_t i = 0; i < f.results.lists.size() && lists; ++i) {
        const ListCard& l = f.results.lists[i];
        const std::string count = l.maps < 0 ? "" : plural(size_t(l.maps), "map");
        list.push_back(f.results.grid.onScreen(i) ? GridCard{l.name, count + (count.empty() || l.owner.empty() ? "" : " · ") + l.owner, l.coverUrl, "",  Fit::Unknown, {}} : GridCard{});
    }
    for (size_t i = 0; i < f.results.shown.size() && !lists; ++i) {
        const MapCard& m = f.results.found[f.results.shown[i]];
        list.emplace_back();
        if (f.results.grid.onScreen(i)) list.back() = {m.title, m.mapper.empty() ? m.artist : m.artist + " · " + m.mapper, m.coverUrl, installedMap(m.id) ? "Installed" : "", verdictOf(m).fit, selection.mark(m.id, selection.on && canChoose(m))};
        if (i >= first && i < first + 6 * COLUMNS && playable(m)) soon.emplace_back(), soon.back().hash = m.hash, soon.back().downloadUrl = m.downloadUrl, soon.back().seconds = m.seconds;
    }
    checks.want(soon);
    if (!list.empty()) f.results.grid.draw(kit, c, list, !top.active || f.openList);
    else if (!f.results.error.empty()) kit.empty(c, "BeatSaver can't be reached", f.results.error);
    else if (f.results.loading || !f.results.ended) kit.spinner(c, Canvas::W / 2, 580, 30);
    else if (!f.results.found.empty()) kit.empty(c, "No supported maps found", "These maps can't be installed on the PS4. To see them anyway, change it in Settings.");
    else if (f.openList) kit.empty(c, "This playlist is empty", "Its maps are no longer on BeatSaver.");
    else kit.empty(c, lists ? "No playlists found" : "No maps found", "Try another word, or fewer words.");
    if (step == Step::Batch) return batch.draw(kit, c);
    if (selection.on) {
        const auto cards = foundCards();
        const MapCard* here = list.empty() ? nullptr : &f.results.found[f.results.shown[std::min(size_t(f.results.grid.focus), list.size() - 1)]];
        const char* why = !here || canChoose(*here) ? "" : installedMap(here->id) ? "Already installed" : playable(*here) ? "Can't be installed on the PS4" : "Needs a mod, see its page";
        return selection.drawHints(kit, c, cards, "Install " + plural(selection.marked.size(), "map"), why);
    }
    Hints hints{{CROSS, list.empty() && !f.results.error.empty() ? "Try again" : "Open"}};
    if (f.openList) {
        if (!f.results.found.empty() && (f.results.ended || f.results.found.size() >= MAX_SONGS)) hints.push_back({SQUARE, "Install all"});
        hints.push_back({CIRCLE, "Back"});
    } else {
        hints.push_back({TRIANGLE, "Search"}), lists ? void() : hints.push_back({SQUARE, "Order and filter"});
        if (!f.query.text.empty() || f.query.filter) hints.push_back({CIRCLE, "Clear search"});
    }
    if (!lists && !list.empty()) hints.push_back({OPTIONS, "Select several"});
    kit.hints(c, hints);
    if (!list.empty() && !kit.moveInUse && !lists) drawLegend(c);
    else if (!list.empty() && f.results.loading) kit.spinner(c, Canvas::W - MARGIN - 14, 1026, 13);
}

void MapsPage::drawLegend(Canvas& c) {  // What the badges mean, from right to left.
    int x = Canvas::W - MARGIN;
    for (auto [fit, label] : {std::pair(Fit::No, "Not supported"), std::pair(Fit::Changes, "With changes"), std::pair(Fit::Full, "Plays fully")}) {
        if (fit == Fit::No && kit.settings.hideUnsupported) continue;
        x -= Canvas::measure(kit.medium, 24, label);
        c.text(kit.medium, 24, x, 1034, label, MUTED);
        x -= 28, kit.badge(c, float(x), 1026, 13, fit), x -= 40;
    }
    if (finder().results.loading) kit.spinner(c, float(x), 1026, 13);
}

void MapsPage::drawPreview(Canvas& c, int x, int y, int width) {
    const Player::State state = player.state();
    if (state == Player::Silent) return;
    if (state == Player::Failed) return void(c.text(kit.medium, 25, x, y + 24, "This preview can't be played.", MUTED, width));
    if (state == Player::Loading) kit.spinner(c, float(x + 14), float(y + 14), 11);
    else c.fill({x, y + 9, 5, 12}, BLUE, 2), c.fill({x + 9, y, 5, 28}, BLUE, 2), c.fill({x + 18, y + 6, 5, 18}, BLUE, 2);
    c.fill({x + 42, y + 10, width - 42, 8}, RAISED, 4);
    if (state == Player::Playing) c.fill({x + 42, y + 10, std::max(8, int((width - 42) * player.position())), 8}, BLUE, 4);
}

void MapsPage::drawMap(Canvas& c) {
    const MapCard& m = *map;
    const Installed* mine = installedMap(m.id);
    if (!mine && mapFromLibrary) mine = focusedSong();
    kit.cover(c, m.coverUrl, MARGIN, 190, 480);
    drawPreview(c, MARGIN, 696, 480);
    int x = MARGIN + 480 + 64, width = Canvas::W - MARGIN - x, y = 236;
    for (const std::string& line : Canvas::wrap(kit.bold, 56, m.title, width, 2)) c.text(kit.bold, 56, x, y, line, INK, width), y += 66;
    c.text(kit.medium, 34, x, y, m.artist, INK, width), y += 46;
    if (!m.mapper.empty()) c.text(kit.medium, 28, x, y, "Mapped by " + m.mapper, MUTED, width), y += 44;
    std::vector<std::string> facts;
    if (m.seconds) facts.push_back(quest::SecondsToString(m.seconds, m.seconds >= 3600));
    if (m.bpm > 0) facts.push_back(format("%.0f BPM", m.bpm));
    if (m.upvotes + m.downvotes) facts.push_back(format("%.0f%% liked · ", m.rating * 100) + plural(size_t(m.upvotes + m.downvotes), "vote"));
    c.text(kit.medium, 28, x, y, join(facts, " · "), MUTED, width), y += 34;
    int cx = x;
    for (size_t i = 0; i < m.charts.size(); ++i) {
        int w = Canvas::measure(kit.medium, 25, m.charts[i]) + 58;
        if (cx + w > x + width) cx = x, y += 58;
        if (y > 560) break;  // A few maps have more charts than fit.
        c.fill({cx, y, w, 46}, PANEL, 12);
        c.ring(float(cx + 24), float(y + 23), 7, 0, difficultyColor(m.charts[i]));
        c.text(kit.medium, 25, cx + 42, y + 32, m.charts[i], INK);
        cx += w + 14;
    }
    y = std::max(y + 104, 596);
    const Verdict verdict = verdictOf(m);
    if (!mine || !newerHash.empty()) {
        if (playable(m) && !m.hash.empty()) checks.want({m});
        if (verdict.fit == Fit::Unknown) {
            kit.spinner(c, float(x + 18), float(y - 12), 13);
            c.text(kit.medium, 29, x + 52, y - 2, "Checking how it works on the PS4", MUTED);
        } else {
            kit.badge(c, float(x + 18), float(y - 12), 17, verdict.fit);
            c.text(kit.bold, 30, x + 52, y - 2, verdict.fit == Fit::Full ? "Plays fully on the PS4" : verdict.fit == Fit::Changes ? "Plays with changes" : "Not supported on the PS4", INK);
        }
        y += 40;
    }

    if (step != Step::None) {
        static const char* const LABELS[] = {"", "Downloading", "Converting for the PS4", "Saving", "Removing", ""};
        size_t done = kit.worker.done, total = kit.worker.total;
        std::string label = LABELS[int(step)];
        if (step == Step::Downloading && total) label += " " + megabytes(done) + " of " + megabytes(total);
        kit.spinner(c, float(x + 26), float(y + 34), 22);
        c.text(kit.bold, 32, x + 74, y + 45, label, INK);
        if (step == Step::Downloading && total) {
            kit.progress(c, {x, y + 92, 820, 12}, double(done) / double(total));
        }
        kit.hints(c, step == Step::Downloading ? Hints{{CIRCLE, "Cancel"}} : Hints{});
        return;
    }
    kit.buttons(c, x, y, mapActions(), mapFocus);
    y += 130;
    auto note = [&](const std::string& text, Color color) {
        for (const std::string& line : Canvas::wrap(kit.medium, 28, text, width)) c.text(kit.medium, 28, x, y, line, color), y += 40;
        y += 10;
    };
    if (mapJustInstalled) note("Installed. You'll find it in Beat Saber the next time you start the game.", GREEN);
    else if (mine && !newerHash.empty()) note("Installed. BeatSaver has a newer version of this map.", AMBER);
    else if (mine) note("Installed, " + megabytes(songBytes(mine->entry)) + ".", GREEN);
    if (mine && !mine->stage.empty()) note("It asks for the stage “" + mine->stage + "”" + (hasStage(mine->stage) ? ", which is installed." : ", which BeatMods does not have. Your own choice is shown."), MUTED);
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
            for (const std::string& line : Canvas::wrap(kit.medium, 27, sentence(verdict.notes[i]), width - indent, 3)) c.text(kit.medium, 27, x + indent, y, line, MUTED), y += 38;
            y += 6;
        }
    }
    Hints hints{{CROSS, "Select"}};
    if (!m.previewUrl.empty()) hints.push_back({TRIANGLE, player.state() == Player::Loading || player.state() == Player::Playing ? "Stop" : "Listen"});
    hints.push_back({CIRCLE, "Back"});
    kit.hints(c, hints);
}

}  // namespace orb
