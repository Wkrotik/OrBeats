// The app's screens. The same code runs on the PS4 and, for tests, on a computer.
#pragma once
#include "beatsaver.h"
#include "playlists.h"
#include "settings.h"
#include "setup.h"
#include "worker.h"

namespace orb {

enum Button : uint32_t { UP = 1, DOWN = 2, LEFT = 4, RIGHT = 8, CROSS = 16, CIRCLE = 32, SQUARE = 64, TRIANGLE = 128, L1 = 256, R1 = 512 };

class App {
public:
    App();
    ~App();
    void update(uint32_t held, double seconds);  // Every frame, with the buttons that are down.
    bool draw(Canvas& canvas);                   // False when the picture on screen is still right.
    bool working(bool pictures = true);                              // Something is loading or being installed.

    // The system keyboard belongs to the platform: open it when this is set, then call typed().
    struct Keyboard {
        std::string title, text;
    };
    std::optional<Keyboard> keyboard;
    void typed(const std::optional<std::string>& text);
    void useMove(bool on) { dirty |= on != moveInUse, moveInUse = on; }  // Which controller the hints are for.
    void message(const std::string& title, const std::string& text, bool warning = true);

private:
    enum Tab { DISCOVER, LIBRARY, SETTINGS };  // The last one is "Setup" until everything is in place.
    struct Dialog {
        std::string title;
        std::vector<std::string> paragraphs, points;  // Points are drawn as a list.
        std::vector<std::string> buttons;             // The first one is focused.
        std::function<void(int)> chosen;              // Circle chooses the last button.
        bool warning = false, menu = false;           // A menu shows its buttons as a list.
        int focus = 0, scroll = 0;
    };
    struct Pending {  // A converted map that waits for the player's agreement or for saving.
        MapCard card;
        Files files;
        Converted made;
        std::string replaces;
    };
    enum class Step { None, Downloading, Converting, Saving, Removing, Batch };
    struct Action {
        std::string label;
        std::function<void()> run;
        bool main = false;
    };

    // Moving around
    void press(uint32_t button);
    void openTab(int next);
    void openMap(const MapCard& card);
    void openPlaylist(const ListCard& card);
    void closePlaylist();
    bool showsLists() const { return query.sort == PLAYLISTS && !openList; }
    int resultCount() const { return int(showsLists() ? results.lists.size() : results.shown.size()); }
    bool onScreen(size_t card) const;  // Or just below it, so that its picture is there in time.
    void moveInGrid(uint32_t button, int count);
    int& focus() { return focusOf[tab]; }
    std::vector<Action> mapActions();
    std::vector<Action> setupActions();
    struct Row {  // Of the Settings page.
        std::string group, title, text;
        bool Settings::*field = nullptr;  // A switch, or
        Action action;                    // a button.
    };
    std::vector<Row> settingRows();
    static std::vector<Rect> settingBoxes(const std::vector<Row>& rows);  // From the top of the page.
    void flip(bool Settings::*field);

    // Compatibility
    bool playable(const MapCard& card) const;
    Verdict verdictOf(const MapCard& card);
    void refreshShown();

    // Work
    void startSearch();
    void loadMore();
    void reloadLibrary();
    void reloadSetup();
    bool needsSetup();
    std::shared_ptr<Pending> prepare(Http& http, const MapCard& card, bool mods);  // On the worker's thread.
    void install(const MapCard& card);
    void askInstallAll();
    void installAll(bool onlyFull);
    struct Batch;
    void finishBatch(const Batch& batch);
    void lookForNews();
    void tellNews();
    void save(std::shared_ptr<Pending> pending);
    void remove(const std::vector<Installed>& chosen);
    void showPack(int number);
    void songMenu();
    void choosePlaylist(const std::vector<std::string>& maps);
    void nameKeyboard(const std::string& title, const std::string& text, std::function<void(const std::string&)> named);
    void forget(const std::vector<std::string>& maps);
    void changePlaylists(std::vector<Playlist> lists, const std::string& show);
    void setUp();
    void checkUpdates();
    const Installed* installedMap(const std::string& mapId) const;

    // Drawing
    void drawHeader(Canvas& c);
    void drawDiscover(Canvas& c);
    void drawLibrary(Canvas& c);
    void drawSetup(Canvas& c);
    void drawSettings(Canvas& c);
    void drawBadge(Canvas& c, float x, float y, float radius, Fit fit);
    void drawMap(Canvas& c);
    void drawDialog(Canvas& c);
    void drawMenu(Canvas& c);
    struct Card {
        std::string title, line, cover;
        bool installed = false;
        Fit fit = Fit::Unknown;
        std::optional<bool> marked;  // While songs are being selected.
    };
    void drawGrid(Canvas& c, Rect area, const std::vector<Card>& cards);
    void drawCover(Canvas& c, const std::string& address, int x, int y, int size);
    int drawButton(Canvas& c, int x, int y, const std::string& label, bool focused, bool main);
    void drawLegend(Canvas& c);
    void drawPreview(Canvas& c, int x, int y, int width);
    void drawHints(Canvas& c, const std::vector<std::pair<Button, std::string>>& hints);
    int drawKey(Canvas& c, Button button, int x, int y);
    void drawSpinner(Canvas& c, float x, float y, float radius);
    void drawEmpty(Canvas& c, const std::string& title, const std::string& text);

    Font medium, bold;
    Picture headerLogo;
    Covers covers;
    Checks checks;
    Player player;

    double now = 0, repeatAt = 0;
    uint32_t before = 0;
    bool dirty = true, moveInUse = false;

    Tab tab = DISCOVER;
    int focusOf[3] = {};
    double scrollOf[3] = {};  // Follows the focus smoothly.
    std::optional<Dialog> dialog;

    Search query;
    struct Results {
        std::vector<MapCard> found;
        std::vector<size_t> shown;    // The ones on the page: without maps that are hidden.
        std::vector<ListCard> lists;  // Instead of maps, when playlists are searched.
        int nextPage = 0;
        bool loading = false, ended = false;
        std::string error;
        int focus = 0;  // Only while an open playlist covers these results.
        double scroll = 0;
    };
    Results results, behind;
    std::optional<ListCard> openList;  // A playlist from BeatSaver. Its maps are the results; the lists wait behind it.
    std::atomic<int> searchNumber{0};

    std::vector<Installed> songs;
    std::map<std::string, size_t> songOfMap;
    std::string libraryError;
    bool selecting = false;
    std::set<std::string> marked;  // Ids of the selected songs.
    std::vector<Playlist> playlists;
    struct Shown {
        std::string name;
        std::vector<size_t> songs;
        bool own = false;
    };
    std::vector<Shown> packs;  // As in the game. The first one has all songs.
    int packShown = 0;
    std::vector<size_t>& listed() { return packs[size_t(packShown)].songs; }
    const Installed* focusedSong() { return size_t(focusOf[LIBRARY]) < listed().size() ? &songs[listed()[size_t(focusOf[LIBRARY])]] : nullptr; }
    std::function<void(const std::string&)> named;  // Takes what is typed, instead of the search.
    size_t removing = 0;

    std::optional<MapCard> map;  // The open map page.
    bool mapFromLibrary = false, mapJustInstalled = false;
    std::string newerHash;       // BeatSaver has another version of the open, installed map.
    int mapFocus = 0;
    Step step = Step::None;
    struct Batch {  // All maps of a playlist.
        std::string name, title;                  // Of the playlist, and of the song it is at.
        size_t at = 0, total = 0, full = 0, changed = 0, beyond = 0;  // `beyond`: there was no room for these.
        std::vector<std::string> maps, left;      // Everything in the playlist, and what was not installed: "title: reason".
        std::string stopped;                      // Why it ended early.
        bool cancelled = false;
    };
    Batch batch;

    Settings settings;
    SetupState setup;
    bool setupKnown = false, settingUp = false, checkingUpdates = false, updatesChecked = false;
    std::string updateError;
    News news;
    bool newsToTell = false;

    Worker quiet;   // For what nobody waits for.
    Worker worker;  // The last one, so that it ends first: a running job still uses the others.
};

}  // namespace orb
