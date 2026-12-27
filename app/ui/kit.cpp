#include "kit.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace orb {

using namespace look;

std::string megabytes(size_t bytes) { return format(bytes < 9'950'000 ? "%.1f MB" : "%.0f MB", double(bytes) / 1e6); }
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

Kit::Kit(Worker& work, Worker& silent) : worker(work), quiet(silent), medium(asset("archivo-medium.ttf")), bold(asset("archivo-bold.ttf")), settings(loadSettings()) {}

void Kit::flip(bool Settings::*field) {
    settings.*field = !(settings.*field);
    dirty = true;
    try {
        saveSettings(settings);
    } catch (const Refuse& e) {
        settings.*field = !(settings.*field);
        return message("The setting could not be saved", sentence(e.what()));
    }
    for (auto& changed : onSetting) changed(field);
}

// ---- Dialogs -----------------------------------------------------------------------------------

void Kit::message(const std::string& title, const std::string& text, bool warning) {
    dialog = Dialog{title, {text}, {}, {"OK"}, {}, warning};
    dirty = true;
}
void Kit::menu(const std::string& title, std::vector<Action> rows, int focus) {
    Dialog out{title, {}, {}, {}, [rows](int choice) { if (auto run = rows[size_t(choice)].run) run(); }, false, true};
    out.focus = focus;
    for (const Action& row : rows) out.buttons.push_back(row.label);
    dialog = std::move(out);
    dirty = true;
}
void Kit::pressDialog(uint32_t pressed) {
    int last = int(dialog->buttons.size()) - 1;
    if (pressed == (dialog->menu ? UP : LEFT)) dialog->focus = std::max(0, dialog->focus - 1);
    else if (pressed == (dialog->menu ? DOWN : RIGHT)) dialog->focus = std::min(last, dialog->focus + 1);
    else if (pressed == UP) dialog->scroll = std::max(0, dialog->scroll - 1);
    else if (pressed == DOWN) ++dialog->scroll;
    else if (pressed == CROSS || pressed == CIRCLE) {
        const bool closes = dialog->menu && pressed == CIRCLE;
        auto chosen = std::move(dialog->chosen);
        int choice = pressed == CROSS ? dialog->focus : last;
        dialog.reset();
        if (chosen && !closes) chosen(choice);
    }
}

// ---- Pointing ----------------------------------------------------------------------------------

const Spot* Kit::pointedAt() const {
    if (!pointer.on) return nullptr;
    const int x = int(pointer.x), y = int(pointer.y);
    for (size_t i = spots.size(); i--;)  // The last one is on top.
        if (const Rect& r = spots[i].area; x >= r.x && x < r.right() && y >= r.y && y < r.bottom()) return &spots[i];
    return nullptr;
}
void Kit::aim() {
    const Spot* spot = pointedAt();
    if (!spot || !spot->focus) return;
    if (*spot->focus != spot->value) *spot->focus = spot->value, dirty = true;
    if (bar && bar->active != (spot->bar == bar)) bar->active = !bar->active, dirty = true;
}
double Kit::edge(int top, int bottom) const {
    constexpr float DEEP = 80;
    if (!pointer.on || pointer.y < float(top) || pointer.y > float(bottom)) return 0;
    if (pointer.y > float(bottom) - DEEP) return (pointer.y - float(bottom) + DEEP) / DEEP;
    if (pointer.y < float(top) + DEEP) return -(float(top) + DEEP - pointer.y) / DEEP;
    return 0;
}
void Kit::scrollDialog(double seconds) {
    if (!dialog || !dialogList.h) return;
    dialogStep += edge(dialogList.y, dialogList.bottom()) * seconds * 9;
    if (const int steps = int(dialogStep)) dialogStep -= steps, dialog->scroll = std::max(0, dialog->scroll + steps), dirty = true;
}

// ---- Parts -------------------------------------------------------------------------------------

int Kit::key(Canvas& c, Button button, int x, int y) {
    if (button >= L1) {
        const char* label = button == L1 ? (moveInUse ? "SELECT" : "L1") : button == R1 ? (moveInUse ? "START" : "R1") : button == L2 ? "L2" : button == R2 ? "R2" : "OPTIONS";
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

void Kit::hints(Canvas& c, const Hints& list) {
    int x = MARGIN;
    if (moveInUse) x += c.text(medium, 26, x, 1035, "Point and pull the trigger. The Move button centres the pointer.", MUTED) + 44;
    for (auto& [which, label] : list) {
        if (moveInUse && which == CROSS) continue;  // That is the trigger.
        const int start = x;
        x += key(c, which, x, 1026) + 12;
        x += c.text(medium, 26, x, 1035, label, MUTED) + 44;
        spot({start - 10, 1000, x - start - 24, 56}, which);
    }
}

void Kit::spinner(Canvas& c, float x, float y, float radius) {
    c.ring(x, y, radius + 2.5f, 5, RAISED);
    c.arc(x, y, radius, 5, float(now - std::floor(now)), 0.28f, BLUE);
}

void Kit::note(Canvas& c, const std::string& text) {
    if (!moveInUse) c.text(medium, 24, Canvas::W - MARGIN - Canvas::measure(medium, 24, text), 1035, text, MUTED);
}
void Kit::progress(Canvas& c, Rect box, double part) {
    c.fill(box, RAISED, box.h / 2);
    c.fill({box.x, box.y, std::max(box.h, int(box.w * std::clamp(part, 0.0, 1.0))), box.h}, BLUE, box.h / 2);
}

// Told apart by their shape as well as their colour: a check, an i and a bar.
void Kit::badge(Canvas& c, float x, float y, float radius, Fit fit) {
    if (fit == Fit::Unknown) return;
    const float u = radius / 16;
    c.ring(x, y, radius + 3 * u, 0, BACKGROUND);
    c.ring(x, y, radius, 0, fit == Fit::Full ? GREEN : fit == Fit::Changes ? AMBER : 0xFF85858E);
    if (fit == Fit::Full) c.line(x - 7 * u, y, x - 2 * u, y + 6 * u, 4 * u, BACKGROUND), c.line(x - 2 * u, y + 6 * u, x + 7 * u, y - 6 * u, 4 * u, BACKGROUND);
    else if (fit == Fit::Changes) c.ring(x, y - 7 * u, 2.6f * u, 0, BACKGROUND), c.line(x, y - 1 * u, x, y + 8 * u, 4 * u, BACKGROUND);
    else c.line(x - 7 * u, y, x + 7 * u, y, 4 * u, BACKGROUND);
}

void Kit::cover(Canvas& c, const std::string& address, int x, int y, int size) {
    if (auto picture = covers.get(address, size)) return c.picture(*picture, x, y, 12);
    c.fill({x, y, size, size}, PANEL, 12);
}

void Kit::empty(Canvas& c, const std::string& title, const std::string& text) {
    c.text(bold, 40, (Canvas::W - Canvas::measure(bold, 40, title)) / 2, 540, title, INK);
    int y = 594;
    for (const std::string& line : Canvas::wrap(medium, 28, text, 1000)) c.text(medium, 28, (Canvas::W - Canvas::measure(medium, 28, line)) / 2, y, line, MUTED), y += 40;
}

int Kit::button(Canvas& c, int x, int y, const std::string& label, bool focused, bool main) {
    int width = Canvas::measure(bold, 30, label) + 76;
    Rect r{x, y, width, 74};
    c.fill(r, main ? BLUE : RAISED, 14);
    c.text(bold, 30, x + 38, y + 47, label, main ? ON_BLUE : INK);
    if (focused) c.outline(r.grown(7), main ? INK : BLUE, 20, 4);
    return width;
}

void Kit::buttons(Canvas& c, int x, int y, const std::vector<Action>& actions, int& focus) {
    focus = std::clamp(focus, 0, std::max(0, int(actions.size()) - 1));
    for (size_t i = 0; i < actions.size(); ++i) {
        const int width = button(c, x, y, actions[i].label, int(i) == focus, actions[i].main);
        spot({x, y, width, 74}, CROSS, &focus, int(i));
        x += width + 28;
    }
}

void Kit::drawDialog(Canvas& c) {
    Dialog& d = *dialog;
    c.fill({0, 0, Canvas::W, Canvas::H}, 0xB0000000);
    spots.clear(), bar = nullptr, dialogList = {};  // Nothing behind it can be pressed.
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
        if (count > visible) dialogList = {box.x, y - 36, W, visible * 42 + 10};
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
    for (int i = 0; i < int(d.buttons.size()); ++i) {
        const int width = button(c, x, y, d.buttons[size_t(i)], i == d.focus, i == 0 && d.buttons.size() > 1);
        spot({x, y, width, 74}, CROSS, &d.focus, i);
        x += width + 28;
    }
}

void Kit::drawMenu(Canvas& c) {
    Dialog& d = *dialog;
    constexpr int W = 860, PAD = 50, HEIGHT = 74, SHOWN = 10;
    const int count = int(d.buttons.size()), visible = std::min(count, SHOWN);
    d.scroll = std::clamp(pointer.on ? d.scroll : d.focus - SHOWN / 2, 0, count - visible);
    const int first = d.scroll;
    const int height = PAD + 84 + visible * HEIGHT + PAD - 10;
    const Rect box{(Canvas::W - W) / 2, (Canvas::H - height) / 2, W, height};
    c.fill(box, PANEL, 24);
    c.outline(box, LINE, 24, 2);
    c.text(bold, 42, box.x + PAD, box.y + PAD + 36, d.title, INK, W - 2 * PAD);
    int y = box.y + PAD + 84;
    if (count > visible) dialogList = {box.x, y, W, visible * HEIGHT};
    if (box.bottom() < 980) key(c, CIRCLE, box.x + PAD, box.bottom() + 40), c.text(medium, 26, box.x + PAD + 48, box.bottom() + 49, "Close", MUTED);
    spot({box.x + PAD - 10, box.bottom() + 12, 160, 56}, CIRCLE);
    for (int i = first; i < first + visible; ++i, y += HEIGHT) {
        const bool here = i == d.focus;
        spot({box.x + PAD - 24, y, W - 2 * PAD + 48, HEIGHT}, CROSS, &d.focus, i);
        if (here) c.fill({box.x + PAD - 24, y, W - 2 * PAD + 48, HEIGHT - 8}, BLUE, 14);
        c.text(here ? bold : medium, 31, box.x + PAD, y + 44, d.buttons[size_t(i)], here ? ON_BLUE : INK, W - 2 * PAD);
    }
    if (count > visible) {
        const int track = visible * HEIGHT - 8, thumb = track * visible / count, from = box.y + PAD + 84;
        c.fill({box.right() - 18, from, 6, track}, RAISED, 3);
        c.fill({box.right() - 18, from + (track - thumb) * first / (count - visible), 6, thumb}, MUTED, 3);
    }
}

// ---- The row above a grid -----------------------------------------------------------------------

bool Bar::press(uint32_t button, const std::vector<BarItem>& items, bool atTop, bool gridEmpty) {
    for (const BarItem& item : items)
        if (item.key == button && item.run) return item.run(), true;
    if (!active) {
        if (!(button == UP && atTop) && !(gridEmpty && button & ARROWS)) return false;
        active = true, focus = 0;
        for (size_t i = 0; i < items.size(); ++i)
            if (items[i].on) focus = int(i);
        if (button == UP || button == DOWN) return true;
    }
    focus = std::clamp(focus, 0, int(items.size()) - 1);
    if (button == LEFT) focus = std::max(0, focus - 1);
    else if (button == RIGHT) focus = std::min(int(items.size()) - 1, focus + 1);
    else if (button == DOWN || button == CIRCLE) active = false;
    else if (button == CROSS && items[size_t(focus)].run) {
        const auto run = items[size_t(focus)].run;  // It may change the items.
        run();
    } else return false;
    return true;
}

void Bar::draw(Kit& kit, Canvas& c, const std::vector<BarItem>& items, const std::string& right) {
    const int width = right.empty() ? 0 : Canvas::measure(kit.medium, 28, right);
    c.text(kit.medium, 28, Canvas::W - MARGIN - width, 206, right, MUTED);
    const int end = Canvas::W - MARGIN - (width ? width + 40 : 0);
    int x = MARGIN;
    kit.bar = this;
    size_t views = 0;  // They come first.
    while (views < items.size() && !items[views].key) ++views;
    const bool keys = views > 1 && !kit.moveInUse;
    if (keys) x += kit.key(c, L2, x, 194) + 14;
    for (size_t i = 0; i < items.size(); ++i) {
        const BarItem& item = items[i];
        if (keys && i == views) x += 6 + kit.key(c, R2, x + 6, 194) + 8;
        const bool separate = item.key || (i && items[i - 1].on != item.on && items[i - 1].key);
        if (separate && i) x += 24;
        const int mark = item.key ? 50 : 0, room = end - x - mark - 44;
        const int text = item.box ? item.box - mark - 44 : std::min(room, Canvas::measure(kit.bold, 29, item.label));
        const Rect box{x, 160, text + mark + 44, 68};
        if (item.on || item.key) c.fill(box, item.on ? RAISED : PANEL, 14);
        if (item.key) kit.key(c, Button(item.key), box.x + 18, box.y + 34);
        c.text(item.on ? kit.bold : kit.medium, 29, box.x + mark + 22, box.y + 44, item.label, item.on || (item.key && !item.faint) ? INK : MUTED, text);
        if (active && int(i) == focus) c.outline(box.grown(5), BLUE, 19, 4);
        kit.spots.push_back({box, CROSS, {}, &focus, int(i), this});
        x = box.right() + 8;
    }
    if (keys && views == items.size()) kit.key(c, R2, x + 6, 194);
}

// ---- Grid --------------------------------------------------------------------------------------

void Grid::move(uint32_t button, int count) {
    if (button == LEFT && focus % COLUMNS) --focus;
    else if (button == RIGHT && focus % COLUMNS < COLUMNS - 1 && focus + 1 < count) ++focus;
    else if (button == UP && focus >= COLUMNS) focus -= COLUMNS;
    else if (button == DOWN && focus / COLUMNS < (count - 1) / COLUMNS) focus = std::min(focus + COLUMNS, count - 1);
}

static void follow(Kit& kit, double& at, double wanted, double low, double seconds) {  // Moves as little as needed: from `wanted` to `low` everything is visible.
    double target = at < wanted ? wanted : at > low ? low : at, step = (target - at) * std::min(1.0, seconds * 16);
    if (std::fabs(target - at) < 0.6) step = target - at;
    if (step != 0) at += step, kit.dirty = true;
}
static bool scrollByPointer(Kit& kit, double& at, int top, int height, double seconds) {  // The focus is under the pointer then, and never moves the page.
    if (!kit.pointer.on) return false;
    const double before = at;
    at = std::clamp(at + (kit.dialog ? 0 : kit.edge(top, BOTTOM)) * seconds * 1300, 0.0, std::max(0.0, double(height - (BOTTOM - top))));
    kit.dirty |= at != before;
    return true;
}
void Grid::update(Kit& kit, double seconds) {
    if (scrollByPointer(kit, scroll, TOP, height, seconds)) return;
    const int row = focus / COLUMNS;
    follow(kit, scroll, std::max(0, (row + 1) * ROW - 22 - (BOTTOM - TOP)), row * ROW, seconds);
}
bool Grid::onScreen(size_t card) const {
    const int y = int(card) / COLUMNS * ROW - int(scroll);
    return y + ROW > 0 && y < BOTTOM - TOP + ROW;
}

void Grid::draw(Kit& kit, Canvas& c, const std::vector<GridCard>& list, bool focused) {
    const Rect area{MARGIN, TOP, WIDTH, BOTTOM - TOP};
    c.clip = area.grown(12);
    c.clip.y = area.y - 8, c.clip.h = area.h + 8;
    const int offset = int(std::lround(scroll));
    height = (int(list.size()) + COLUMNS - 1) / COLUMNS * ROW - 22;
    for (int pass = 0; pass < 2; ++pass)  // Covers just below the screen are loaded early, but after the visible ones.
        for (int i = 0; i < int(list.size()); ++i) {
            const GridCard& card = list[size_t(i)];
            int x = area.x + i % COLUMNS * (COVER + GAP), y = area.y + i / COLUMNS * ROW - offset;
            bool visible = y < area.bottom() && y + ROW > area.y;
            if (pass) {
                if (!visible && y >= area.bottom() && y < area.bottom() + ROW) kit.covers.get(card.cover, COVER);
                continue;
            }
            if (!visible) continue;
            if (const int from = std::max(y, area.y), to = std::min(y + ROW - 22, area.bottom()); to > from) kit.spot({x, from, COVER, to - from}, CROSS, &focus, i);
            kit.cover(c, card.cover, x, y, COVER);
            const float bx = float(x + COVER - 30), by = float(y + 30);
            if (card.marked) {
                if (*card.marked) c.fill({x, y, COVER, COVER}, 0x554A9DFF, 12);
                c.ring(bx, by, 22, 0, BACKGROUND);
                c.ring(bx, by, 19, *card.marked ? 0.f : 3.f, *card.marked ? BLUE : INK);
                kit.badge(c, float(x + 30), by, 17, card.fit);  // Makes room for the mark.
                if (*card.marked) c.line(bx - 8, by, bx - 2, by + 7, 5, ON_BLUE), c.line(bx - 2, by + 7, bx + 8, by - 7, 5, ON_BLUE);
            } else {
                kit.badge(c, bx, by, 17, card.fit);
            }
            if (!card.tag.empty()) {
                int width = Canvas::measure(kit.bold, 21, card.tag) + 28;
                c.fill({x + 12, y + COVER - 48, width, 36}, 0xF0151517, 10);
                c.text(kit.bold, 21, x + 26, y + COVER - 23, card.tag, INK);
            }
            bool here = focused && i == focus;
            if (here) c.outline(Rect{x, y, COVER, COVER}.grown(8), BLUE, 19, 5);
            c.text(kit.bold, 27, x, y + COVER + 40, card.title, here ? INK : 0xFFDADADD, COVER);
            c.text(kit.medium, 23, x, y + COVER + 72, card.line, MUTED, COVER);
        }
    c.clip = {0, 0, Canvas::W, Canvas::H};
}

// ---- Options -----------------------------------------------------------------------------------

static std::vector<Rect> boxesOf(const std::vector<OptionRow>& rows) {  // From the top of the page.
    std::vector<Rect> out;
    int y = 14;
    for (const OptionRow& row : rows) {
        if (!row.group.empty()) y += out.empty() ? 36 : 55;
        const int left = row.indented ? 56 : 0, height = row.text.empty() ? 64 : 80;
        out.push_back({MARGIN + left, y, WIDTH - left, height});
        y += height + 11;
    }
    return out;
}

void Options::press(uint32_t button, const std::vector<OptionRow>& rows) {
    if (rows.empty()) return;
    focus = std::clamp(focus, 0, int(rows.size()) - 1);
    const OptionRow row = rows[size_t(focus)];
    if (button == UP) focus = std::max(0, focus - 1);
    else if (button == DOWN) focus = std::min(int(rows.size()) - 1, focus + 1);
    else if ((button == LEFT || button == RIGHT) && row.step) row.step(button == LEFT ? -1 : 1);
    else if (button == CROSS && row.action.run && !row.busy) row.action.run();
    else if (button == CROSS && row.step) row.step(1);
}
void Options::update(Kit& kit, const std::vector<OptionRow>& rows, double seconds) {
    const auto boxes = boxesOf(rows);
    if (boxes.empty()) return;
    if (scrollByPointer(kit, scroll, ROWS_TOP, boxes.back().bottom() + 14, seconds)) return;
    const size_t here = size_t(std::clamp(focus, 0, int(boxes.size()) - 1));
    follow(kit, scroll, std::max(0, boxes[here].bottom() + 14 - (BOTTOM - ROWS_TOP)), boxes[here].y - (rows[here].group.empty() ? 14 : 50), seconds);
}
void Options::draw(Kit& kit, Canvas& c, const std::vector<OptionRow>& rows) {
    focus = std::clamp(focus, 0, std::max(0, int(rows.size()) - 1));
    const auto boxes = boxesOf(rows);
    if (boxes.empty()) return;
    c.clip = {MARGIN - 20, ROWS_TOP, WIDTH + 40, BOTTOM - ROWS_TOP};
    const int top = ROWS_TOP - int(std::lround(scroll));
    for (size_t i = 0; i < rows.size(); ++i) {
        const OptionRow& row = rows[i];
        Rect box = boxes[i];
        box.y += top;
        if (box.y - 60 > BOTTOM || box.bottom() < ROWS_TOP) continue;
        const int right = box.right() - 32, middle = box.y + box.h / 2;
        const bool here = int(i) == focus;
        if (!row.group.empty()) c.text(kit.bold, 27, MARGIN, box.y - 18, row.group, MUTED);
        kit.spot(box, CROSS, &focus, int(i));
        c.fill(box, PANEL, 16);
        c.text(kit.bold, 30, box.x + 32, row.text.empty() ? middle + 11 : box.y + 35, row.title, INK, box.w - 720);
        c.text(kit.medium, 25, box.x + 32, box.y + 66, row.text, MUTED, box.w - 480);
        if (row.busy) {
            kit.spinner(c, float(right - 24), float(middle), 17);
        } else if (row.on) {
            const Rect knob{right - 84, middle - 23, 84, 46};
            c.fill(knob, *row.on ? BLUE : RAISED, 23);
            c.ring(float(*row.on ? knob.right() - 23 : knob.x + 23), float(middle), 17, 0, *row.on ? ON_BLUE : MUTED);
            const char* word = *row.on ? "On" : "Off";
            c.text(kit.medium, 27, knob.x - 20 - Canvas::measure(kit.medium, 27, word), middle + 10, word, *row.on ? INK : MUTED);
        } else if (row.step) {  // < value >
            const int width = 560, x = right - width;
            c.fill({x, middle - 25, width, 50}, RAISED, 13);
            kit.spot({x, middle - 32, width / 2, 64}, LEFT, &focus, int(i)), kit.spot({x + width / 2, middle - 32, width / 2, 64}, RIGHT, &focus, int(i));
            const Color arrows = here ? BLUE : MUTED;
            for (int side : {0, 1}) {
                const float ax = float(side ? right - 26 : x + 26), d = side ? -8.f : 8.f;
                c.line(ax + d / 2, float(middle - 9), ax - d / 2, float(middle), 4, arrows), c.line(ax - d / 2, float(middle), ax + d / 2, float(middle + 9), 4, arrows);
            }
            const int text = std::min(width - 110, Canvas::measure(kit.medium, 27, row.value));
            c.text(kit.medium, 27, x + (width - text) / 2, middle + 10, row.value, INK, width - 110);
        } else if (!row.action.label.empty()) {
            const int width = Canvas::measure(kit.bold, 27, row.action.label) + 56;
            c.fill({right - width, middle - 25, width, 50}, row.action.main ? BLUE : RAISED, 13);
            c.text(kit.bold, 27, right - width + 28, middle + 10, row.action.label, row.action.main ? ON_BLUE : INK);
        }
        if (here) c.outline(box.grown(5), BLUE, 21, 4);
    }
    c.clip = {0, 0, Canvas::W, Canvas::H};
    if (const int end = boxes.back().bottom() + 14, area = BOTTOM - ROWS_TOP; end > area) {  // Scroll bar.
        const int thumb = area * area / end;
        c.fill({Canvas::W - 56, ROWS_TOP, 6, area}, PANEL, 3);
        c.fill({Canvas::W - 56, ROWS_TOP + int((area - thumb) * std::min(1.0, scroll / (end - area))), 6, thumb}, RAISED, 3);
    }
}

}  // namespace orb
