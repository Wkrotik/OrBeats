#include "selection.h"

namespace orb {

using namespace look;

void Selection::start(const Cards& cards) {
    if (cards.ids.empty()) return;
    on = true, marked.clear();
    if (contains(cards.ids, cards.focused)) marked = {cards.focused};
}
void Selection::keep(const std::vector<std::string>& ids) {
    std::set<std::string> left;
    for (const std::string& id : ids)
        if (marked.count(id)) left.insert(id);
    marked = std::move(left);
}
std::optional<bool> Selection::mark(const std::string& id, bool possible) const {
    return on && possible ? std::optional(marked.count(id) > 0) : std::nullopt;
}

bool Selection::press(uint32_t button, const Cards& cards, const std::function<void()>& act) {
    if (!on) {
        if (button != OPTIONS) return false;
        start(cards);
        return true;
    }
    if (button == CIRCLE || button == OPTIONS) {
        stop();
    } else if (button == CROSS) {
        if (contains(cards.ids, cards.focused) && !marked.erase(cards.focused)) marked.insert(cards.focused);
    } else if (button == TRIANGLE) {
        const bool none = all(cards);
        marked.clear();
        if (!none) marked.insert(cards.ids.begin(), cards.ids.end());
    } else if (button == SQUARE) {
        if (!marked.empty()) act();
    } else {
        return false;
    }
    return true;
}

void Selection::draw(Kit& kit, Canvas& c, const char* word, const std::string& right) const {
    c.text(kit.bold, 44, MARGIN, 208, marked.empty() ? format("Select %ss", word) : plural(marked.size(), word) + " selected", INK);
    c.text(kit.medium, 28, Canvas::W - MARGIN - Canvas::measure(kit.medium, 28, right), 206, right, MUTED);
}
void Selection::drawHints(Kit& kit, Canvas& c, const Cards& cards, const std::string& act, const std::string& why) const {
    Hints hints;
    if (contains(cards.ids, cards.focused)) hints.push_back({CROSS, marked.count(cards.focused) ? "Leave out" : "Select"});
    if (!cards.ids.empty()) hints.push_back({TRIANGLE, all(cards) ? "Select none" : "Select all"});
    if (!marked.empty()) hints.push_back({SQUARE, act});
    hints.push_back({CIRCLE, "Done"});
    kit.hints(c, hints);
    if (!why.empty()) kit.note(c, why);
}

}  // namespace orb
