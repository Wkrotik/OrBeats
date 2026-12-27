// What the app's sections share: dialogs, the keyboard, settings, background work, and the parts that pages are made of.
#pragma once
#include "settings.h"
#include "worker.h"

namespace orb {

enum Button : uint32_t { UP = 1, DOWN = 2, LEFT = 4, RIGHT = 8, CROSS = 16, CIRCLE = 32, SQUARE = 64, TRIANGLE = 128, L1 = 256, R1 = 512, L2 = 1024, R2 = 2048, OPTIONS = 4096 };
constexpr uint32_t ARROWS = UP | DOWN | LEFT | RIGHT;

namespace look {
constexpr Color BACKGROUND = 0xFF151517, PANEL = 0xFF1F1F22, RAISED = 0xFF2D2D31, INK = 0xFFF5F5F6, MUTED = 0xFFAAAAB1, LINE = 0xFF34343A;
constexpr Color BLUE = 0xFF4A9DFF, ON_BLUE = 0xFF06121F, RED = 0xFFFF7480, AMBER = 0xFFF3BE62, GREEN = 0xFF6FD6A0;
constexpr int MARGIN = 96, WIDTH = Canvas::W - 2 * MARGIN;
constexpr int COLUMNS = 6, COVER = 263, GAP = 30, ROW = COVER + 108;
constexpr int TOP = 262, BOTTOM = 984, ROWS_TOP = 158;  // Of the scrolling area: a grid, or a list of options.
}  // namespace look

std::string megabytes(size_t bytes);
std::string plural(size_t n, const char* word);
std::string sentence(std::string text);  // Converter reasons start in lower case and have no full stop.
Bytes asset(const char* name);

struct Action {
    std::string label;
    std::function<void()> run;
    bool main = false;
};
struct Dialog {
    std::string title;
    std::vector<std::string> paragraphs, points;  // Points are drawn as a list.
    std::vector<std::string> buttons;             // The first one is focused.
    std::function<void(int)> chosen;              // Circle chooses the last button.
    bool warning = false, menu = false;           // A menu shows its buttons as a list.
    int focus = 0, scroll = 0;
};
// Something on the screen that can be pointed at. Drawing a page makes the list of them.
struct Bar;
struct Spot {
    Rect area;
    uint32_t press = 0;           // What a click does: this button, after the focus was moved here,
    std::function<void()> run;    // or this.
    int* focus = nullptr;
    int value = 0;
    Bar* bar = nullptr;           // The spot is in this bar.
};
struct Pointer {
    bool on = false;
    float x = 0, y = 0;
    int hand = 0;
};
using Hints = std::vector<std::pair<Button, std::string>>;

struct Kit {
    Kit(Worker& worker, Worker& quiet);

    Worker &worker, &quiet;  // For what the player waits for, and for what nobody waits for.
    Font medium, bold;
    Covers covers;
    double now = 0;
    bool dirty = true, moveInUse = false;

    // Pointing with a PS Move
    Pointer pointer;
    std::vector<Spot> spots;
    Bar* bar = nullptr;  // The one on the screen.
    void spot(Rect area, uint32_t press, int* focus = nullptr, int value = 0) { spots.push_back({area, press, {}, focus, value, nullptr}); }
    const Spot* pointedAt() const;
    void aim();                                        // Moves the focus to what is under the pointer.
    double edge(int top, int bottom) const;            // -1 to 1: how fast to scroll an area while the pointer is at its upper or lower end.
    void scrollDialog(double seconds);

    // Settings. Everyone who depends on one hears about its change.
    Settings settings;
    void flip(bool Settings::*field);
    std::vector<std::function<void(bool Settings::*)>> onSetting;

    // Dialogs and the system's keyboard.
    std::optional<Dialog> dialog;
    void message(const std::string& title, const std::string& text, bool warning = true);
    void menu(const std::string& title, std::vector<Action> rows, int focus = 0);  // Circle closes it.
    void pressDialog(uint32_t button);
    struct Keyboard {
        std::string title, text;
        std::function<void(const std::string&)> use;
    };
    std::optional<Keyboard> keyboard;

    // Drawing
    int key(Canvas& c, Button button, int x, int y);  // Returns its width. y is the centre.
    void hints(Canvas& c, const Hints& hints);
    void note(Canvas& c, const std::string& text);    // Next to the hints, on the right.
    void spinner(Canvas& c, float x, float y, float radius);
    void progress(Canvas& c, Rect bar, double part);
    void badge(Canvas& c, float x, float y, float radius, Fit fit);
    void cover(Canvas& c, const std::string& address, int x, int y, int size);
    void empty(Canvas& c, const std::string& title, const std::string& text);
    int button(Canvas& c, int x, int y, const std::string& label, bool focused, bool main);
    void buttons(Canvas& c, int x, int y, const std::vector<Action>& actions, int& focus);
    void drawDialog(Canvas& c);

private:
    void drawMenu(Canvas& c);
    Rect dialogList;           // The part that scrolls.
    double dialogStep = 0;
};

// The row above a grid: the views of a section, a search box and other choices. Up from the first row of the grid gets there.
struct BarItem {
    std::string label;
    std::function<void()> run;
    bool on = false;        // The view that is open.
    uint32_t key = 0;       // The button that does the same from anywhere on the page.
    int box = 0;            // The width of a search box, or 0.
    bool faint = false;
};
struct Bar {
    bool active = false;
    int focus = 0;
    bool press(uint32_t button, const std::vector<BarItem>& items, bool atTop, bool gridEmpty);  // True when the button was meant for the bar.
    void draw(Kit& kit, Canvas& c, const std::vector<BarItem>& items, const std::string& right);
};

struct GridCard {
    std::string title, line, cover, tag;  // `tag` is a word on the picture, such as "Installed".
    Fit fit = Fit::Unknown;
    std::optional<bool> marked;           // While several are being selected.
};
struct Grid {
    int focus = 0;
    double scroll = 0;  // Follows the focus smoothly, or the pointer at an edge.
    int height = 0;     // Of everything, when it was last drawn.
    void move(uint32_t button, int count);
    void update(Kit& kit, double seconds);
    bool onScreen(size_t card) const;  // Or just below it, so that its picture is there in time.
    void draw(Kit& kit, Canvas& c, const std::vector<GridCard>& cards, bool focused);
};

// A list of switches, choices and buttons, as in Mods and Settings.
struct OptionRow {
    std::string group, title, text;
    std::optional<bool> on;            // A switch,
    std::string value;                 // or a choice that Left and Right change,
    std::function<void(int)> step;
    Action action;                     // or a button. For a switch and a choice: what Cross does, if there is something.
    bool indented = false, busy = false;
};
struct Options {
    int focus = 0;
    double scroll = 0;
    void press(uint32_t button, const std::vector<OptionRow>& rows);
    void update(Kit& kit, const std::vector<OptionRow>& rows, double seconds);
    void draw(Kit& kit, Canvas& c, const std::vector<OptionRow>& rows);
};

// One section of the app.
class Page {
public:
    explicit Page(Kit& shared) : kit(shared) {}
    virtual ~Page() = default;
    virtual void press(uint32_t button) = 0;
    virtual void draw(Canvas& c) = 0;
    virtual void update(double) {}
    virtual void opened() {}                             // The player came here.
    virtual void left() {}
    virtual void reload() {}                             // The files on the PS4 may have changed, for example after setting up.
    virtual std::vector<BarItem> views() { return {}; }  // What L2 and R2 switch between, while that makes sense.
    virtual bool holds() const { return false; }         // Something is running that the player waits for on this page.
    virtual bool loading() { return false; }             // Pictures and checks, for tests.
    virtual std::string status() const { return ""; }    // On the right of the header.
    virtual bool attention() const { return false; }     // A dot next to its name.

protected:
    Kit& kit;
};

}  // namespace orb
