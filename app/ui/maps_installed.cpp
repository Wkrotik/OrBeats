#include "maps_page.h"

#include <algorithm>

#include "game_files.h"
#include "platform.h"

namespace orb {

using namespace look;


const Installed* MapsPage::installedMap(const std::string& mapId) const {
    auto song = songOfMap.find(mapId);
    return song == songOfMap.end() ? nullptr : &songs[song->second];
}

Selection::Cards MapsPage::installedCards() {
    Selection::Cards out;
    for (size_t i : listed()) out.ids.push_back(songs[i].entry.id);
    if (const Installed* song = focusedSong()) out.focused = song->entry.id;
    return out;
}

void MapsPage::pressInstalled(uint32_t button) {
    const int count = int(listed().size());
    if (!selection.on && !top.active && count && button == SQUARE) button = OPTIONS;
    if (selection.press(button, installedCards(), [this] { songMenu(); })) return void(top.active &= !selection.on);
    if (!selection.on && top.press(button, bar(), shelf.focus < COLUMNS, !count)) return;
    if (button == CROSS && !selection.on && focusedSong()) openMap(focusedSong()->card, true);
    else shelf.move(button, count);
}

void MapsPage::reload() {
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
    selection.stop();
    // The packs, with the one that was shown still open.
    const std::string open = packs[size_t(packShown)].name;
    const bool own = packs[size_t(packShown)].own;
    packs = {{"All songs", {}, false}}, packShown = 0;
    for (size_t i = 0; i < songs.size(); ++i) packs[0].songs.push_back(i);
    const std::vector<Installed> oldestFirst(songs.rbegin(), songs.rend());
    playlists = loadPlaylists(oldestFirst);
    for (const Pack& pack : choosePacks(oldestFirst, playlists, kit.settings.automaticPacks)) {
        Shown shown{pack.name, {}, pack.own()};
        for (const Installed* song : pack.songs) shown.songs.push_back(songs.size() - 1 - size_t(song - oldestFirst.data()));
        if (shown.name == open && shown.own == own) packShown = int(packs.size());
        packs.push_back(std::move(shown));
    }
    applyList();
    shelf.focus = std::clamp(shelf.focus, 0, std::max(0, int(listed().size()) - 1));
    kit.dirty = true;
}

void MapsPage::showPack(int number) {
    if (number == packShown) return;
    packShown = number;
    applyList();
    shelf.focus = 0, shelf.scroll = 0;
}

// ---- Playlists ---------------------------------------------------------------------------------

void MapsPage::songMenu() {
    std::vector<Installed> chosen;
    std::vector<std::string> maps;
    for (size_t i : listed())
        if (selection.marked.count(songs[i].entry.id)) chosen.push_back(songs[i]), maps.push_back(playlistRef(songs[i]));
    const Shown& pack = packs[size_t(packShown)];
    std::vector<Action> rows{{"Add to a playlist", [this, maps] { choosePlaylist(maps); }}};
    auto edited = [this, name = pack.name](auto change) {
        std::vector<Playlist> lists = playlists;
        for (size_t i = 0; i < lists.size(); ++i)
            if (lists[i].name == name) {
                change(lists, i);
                break;
            }
        return lists;
    };
    if (pack.own) {
        rows.push_back({"Take out of “" + pack.name + "”", [this, edited, maps, name = pack.name] {
                            changePlaylists(edited([&](std::vector<Playlist>& lists, size_t at) {
                                                auto& all = lists[at].maps;
                                                all.erase(std::remove_if(all.begin(), all.end(), [&](const std::string& m) { return contains(maps, m); }), all.end());
                                                if (all.empty()) lists.erase(lists.begin() + long(at));
                                            }), name);
                        }});
        rows.push_back({"Rename this playlist", [this, edited, name = pack.name] {
                            nameKeyboard("Name of the playlist", name, [this, edited](const std::string& typed) {
                                for (const Playlist& other : playlists)
                                    if (other.name == typed) return;
                                changePlaylists(edited([&](std::vector<Playlist>& lists, size_t at) { lists[at].name = typed; }), typed);
                            });
                        }});
        rows.push_back({"Delete this playlist, keep the songs", [this, edited] { changePlaylists(edited([](std::vector<Playlist>& lists, size_t at) { lists.erase(lists.begin() + long(at)); }), ""); }});
    }
    rows.push_back({"Remove from this PS4", [this, chosen] { remove(chosen); }});
    kit.menu(plural(chosen.size(), "song") + " selected", rows);
}

bool MapsPage::askForPlaylists(std::function<void()> proceed) {
    return loaders.ask(kit, {"playlists", "PlaylistManager", "Beat Saber doesn't show your playlists until you install PlaylistManager, the mod for them."},
                       [this](bool busy) { step = busy ? Step::Downloading : Step::None; }, proceed);
}

void MapsPage::choosePlaylist(const std::vector<std::string>& maps) {
    if (askForPlaylists([this, maps] { choosePlaylist(maps); })) return;
    auto add = [this, maps](const std::string& name) {
        std::vector<Playlist> lists = playlists;
        auto at = std::find_if(lists.begin(), lists.end(), [&](const Playlist& p) { return p.name == name; });
        if (at == lists.end()) {
            if (lists.size() >= MAX_PLAYLISTS) return;
            at = lists.insert(lists.end(), Playlist{name, {}, ""});
        }
        for (const std::string& key : maps)
            if (!key.empty() && !contains(at->maps, key)) at->maps.push_back(key);
        if (!at->maps.empty()) changePlaylists(lists, name);
    };
    auto create = [this, add] { nameKeyboard("Name of the new playlist", "", add); };
    if (playlists.empty()) return create();
    std::vector<Action> rows;
    for (const Playlist& list : playlists) rows.push_back({list.name, [add, name = list.name] { add(name); }});
    if (playlists.size() < MAX_PLAYLISTS) rows.push_back({"New playlist", create});
    kit.menu("Add to a playlist", rows);
}

void MapsPage::nameKeyboard(const std::string& title, const std::string& text, std::function<void(const std::string&)> use) {
    kit.keyboard = Kit::Keyboard{title, text, [use](const std::string& typed) {
                                     if (const std::string name = playlistName(typed); !name.empty()) use(name);
                                 }};
}

void MapsPage::forget(const std::vector<std::string>& maps) {  // Of songs that were removed.
    std::vector<Playlist> lists;
    for (Playlist list : playlists) {
        list.maps.erase(std::remove_if(list.maps.begin(), list.maps.end(), [&](const std::string& m) { return contains(maps, m); }), list.maps.end());
        if (!list.maps.empty()) lists.push_back(std::move(list));
    }
    try {
        savePlaylists(lists, songs);
    } catch (const Refuse&) {  // The songs are gone from the packs anyway.
    }
}

void MapsPage::changePlaylists(std::vector<Playlist> lists, const std::string& show) {
    try {
        savePlaylists(lists, songs);
    } catch (const Refuse& e) {
        return kit.message("The playlist could not be saved", sentence(e.what()));
    }
    reload();
    int number = 0;
    for (size_t i = 1; i < packs.size(); ++i)
        if (packs[i].own && packs[i].name == show) number = int(i);
    showPack(number);
    kit.worker.run([](Http&) { updateGame(); }, {});
}

// ---- Drawing -----------------------------------------------------------------------------------

void MapsPage::drawInstalled(Canvas& c) {
    size_t bytes = 0, chosen = 0;
    std::vector<GridCard> list;
    for (size_t i : listed()) {
        const Installed& song = songs[i];
        const size_t size = songBytes(song.entry);
        const bool on = selection.marked.count(song.entry.id);
        bytes += size, chosen += on ? size : 0;
        list.emplace_back();
        if (!shelf.onScreen(list.size() - 1)) continue;
        list.back() = {song.card.title, song.card.artist + " · " + megabytes(size), song.card.coverUrl, "", Fit::Unknown, selection.mark(song.entry.id, true)};
    }
    const std::string right = selection.on ? megabytes(chosen) + " of " + megabytes(bytes) : list.empty() ? "" : plural(list.size(), "song") + " · " + megabytes(bytes);
    if (selection.on) selection.draw(kit, c, "song", right);
    else top.draw(kit, c, bar(), right);
    if (!libraryError.empty()) return kit.empty(c, "Your songs can't be read", libraryError);
    if (list.empty() && songList.filter) return kit.empty(c, "No matching songs", "Press Square and choose All maps to clear the filter.");
    if (list.empty()) return kit.empty(c, "No songs yet", "Find maps under Browse. Everything you install shows up here and in Beat Saber.");
    shelf.draw(kit, c, list, !top.active);
    if (step == Step::Removing) {
        kit.spinner(c, MARGIN + 14, 1026, 13);
        c.text(kit.medium, 26, MARGIN + 46, 1035, "Removing " + plural(removing, "song"), INK);
    } else if (selection.on) {
        selection.drawHints(kit, c, installedCards(), "Playlist or remove", "");
    } else {
        Hints hints{{CROSS, "Open"}, {OPTIONS, "Select several"}};
        if (top.active) hints.push_back({SQUARE, "Order and filter"});
        if (packs.size() > 1) hints.push_back({TRIANGLE, "Choose a pack"});
        kit.hints(c, hints);
    }
}

}  // namespace orb
