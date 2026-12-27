// Choosing several cards of a grid, to do something with all of them. The same on every page.
#pragma once
#include <set>

#include "kit.h"

namespace orb {

struct Selection {
    bool on = false;
    std::set<std::string> marked;  // Ids of cards.

    // What the page has at the moment. A card that can't be chosen has no place in `ids`.
    struct Cards {
        std::vector<std::string> ids;
        std::string focused;  // Its id, also when it can't be chosen.
    };
    void start(const Cards& cards);  // With the focused card, if it can be chosen.
    void stop() { on = false, marked.clear(); }
    void keep(const std::vector<std::string>& ids);  // Forgets the others: a check can find out that a map does not work, for example.
    std::optional<bool> mark(const std::string& id, bool possible) const;  // For GridCard::marked.

    // True when the button was meant for the selection. Square runs `act`.
    bool press(uint32_t button, const Cards& cards, const std::function<void()>& act);
    void draw(Kit& kit, Canvas& c, const char* word, const std::string& right) const;  // In place of the bar.
    // `act` names what Square does. `why`: the reason why the focused card can't be chosen, or empty.
    void drawHints(Kit& kit, Canvas& c, const Cards& cards, const std::string& act, const std::string& why) const;

private:
    bool all(const Cards& cards) const { return !cards.ids.empty() && marked.size() == cards.ids.size(); }
};

}  // namespace orb
