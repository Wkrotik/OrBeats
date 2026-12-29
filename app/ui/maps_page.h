// Maps: BeatSaver's maps, playlists that people made there, and the installed songs.
#pragma once
#include "song_list.h"
#include "batch.h"
#include "beatsaver.h"
#include "kit.h"
#include "library.h"
#include "loaders.h"
#include "playlists.h"
#include "selection.h"

namespace orb {

inline size_t songBytes(const Entry& e) { return size_t(e.bundle.bytes) + e.cover.bytes + e.preview.bytes; }

class MapsPage : public Page {
public:
    explicit MapsPage(Kit& kit);
    void start();  // Once, when everything is ready to work.
    void press(uint32_t button) override;
    void draw(Canvas& c) override;
    void update(double seconds) override;
    void opened() override;
    void left() override;
    void reload() override;
    std::vector<BarItem> views() override;
    bool holds() const override { return step != Step::None; }
    bool loading() override;
    std::string status() const override { return format("%zu of %d songs", songs.size(), int(MAX_SONGS)); }

private:
    enum View { BROWSE, LISTS, INSTALLED };
    enum class Step { None, Downloading, Converting, Saving, Removing, Batch };
    struct Pending {  // A converted map that waits for the player's agreement or for saving.
        MapCard card;
        Files files;
        Converted made;
        std::string replaces;
    };
    struct Results {
        std::vector<MapCard> found;
        std::vector<size_t> shown;    // The ones on the page: without maps that are hidden.
        std::vector<ListCard> lists;  // Instead of maps, when playlists are searched.
        int nextPage = 0;
        bool loading = false, ended = false;
        std::string error;
        Grid grid;
    };
    struct Finder {  // A search on BeatSaver, for maps or for playlists.
        Search query;
        Results results, behind;
        std::optional<ListCard> openList;  // A playlist from BeatSaver. Its maps are the results; the lists wait behind it.
        std::atomic<int> number{0};        // Of the search. Replies to an older one are not wanted.
    };
    struct Several {  // Maps that are installed together.
        std::string list;               // The playlist that they become, or empty.
        std::vector<std::string> maps;  // Everything in it, also what is installed already.
        size_t beyond = 0;              // There was no room for these.
        size_t changed = 0;             // Installed with changes.
    };
    struct Shown {
        std::string name;
        std::vector<size_t> songs;
        bool own = false;
    };

    // maps_page.cpp: moving around, searching, and the page of one map
    void openView(View next);
    std::vector<BarItem> bar();
    void pressFinder(uint32_t button);
    void pressMap(uint32_t button);
    Finder& finder() { return finders[view == LISTS]; }
    bool showsLists() { return view == LISTS && !finder().openList; }
    int resultCount() { return int(showsLists() ? finder().results.lists.size() : finder().results.shown.size()); }
    void openMap(const MapCard& card, bool fromLibrary);
    void openPlaylist(const ListCard& card);
    void closePlaylist();
    void startSearch(Finder& f);
    void loadMore(Finder& f);
    void refreshShown(Finder& f);
    bool askForSongs(std::function<void()> proceed);  // True when it asks first: without SongCore the game doesn't show installed songs.
    bool askForPlaylists(std::function<void()> proceed);  // The same without PlaylistManager.
    Loaders loaders;
    void changed(bool Settings::*field);
    void showAgain();  // After something changed what can be installed.
    unsigned mapMods = 0;  // Those that are installed: bits of map_mods.h.
    bool playable(const MapCard& card) const;
    Verdict verdictOf(const MapCard& card);
    bool canChoose(const MapCard& card) { return !installedMap(card.id) && verdictOf(card).fit != Fit::No; }
    Selection::Cards foundCards();
    std::vector<Action> mapActions();
    void drawFinder(Canvas& c);
    void drawMap(Canvas& c);
    void drawLegend(Canvas& c);
    void drawPreview(Canvas& c, int x, int y, int width);

    // maps_install.cpp: installing and removing
    Converted convert(const MapCard& card, const Files& files, unsigned mods);  // On any thread. Remembers how well the map works.
    void install(const MapCard& card);
    void askInstall(const std::vector<MapCard>& cards, const std::string& list);  // `list`: see Several.
    void installAll(const std::vector<MapCard>& cards, const std::string& list, bool onlyFull);
    void finishAll(const Several& several, const Batch& result);
    void save(std::shared_ptr<Pending> pending);
    void remove(const std::vector<Installed>& chosen);

    // maps_installed.cpp: the installed songs and the player's playlists
    Selection::Cards installedCards();
    void pressInstalled(uint32_t button);
    void drawInstalled(Canvas& c);
    void showPack(int number);
    void songMenu();
    void choosePlaylist(const std::vector<std::string>& maps);
    void nameKeyboard(const std::string& title, const std::string& text, std::function<void(const std::string&)> named);
    void forget(const std::vector<std::string>& maps);
    void changePlaylists(std::vector<Playlist> lists, const std::string& show);
    const Installed* installedMap(const std::string& mapId) const;
    SongList songList;
    std::vector<size_t> visibleSongs;
    const std::vector<size_t>& listed() const { return visibleSongs; }
    void applyList() { visibleSongs = songList.apply(songs, packs[size_t(packShown)].songs); }
    const Installed* focusedSong() { return size_t(shelf.focus) < listed().size() ? &songs[listed()[size_t(shelf.focus)]] : nullptr; }

    View view = BROWSE;
    Selection selection;  // Of maps while searching, of songs in Installed.
    Bar top;
    Checks checks;
    Player player;
    Finder finders[2];  // Maps, playlists.

    std::vector<Installed> songs;
    std::map<std::string, size_t> songOfMap;
    std::string libraryError;
    Grid shelf;
    std::vector<Playlist> playlists;
    std::vector<Shown> packs{{"All songs", {}, false}};  // As in the game. The first one has all songs.
    int packShown = 0;
    size_t removing = 0;

    std::optional<MapCard> map;  // The open map page.
    bool mapFromLibrary = false, mapJustInstalled = false;
    std::string newerHash;       // BeatSaver has another version of the open, installed map.
    int mapFocus = 0;
    Step step = Step::None;
    Batch batch;
};

}  // namespace orb
