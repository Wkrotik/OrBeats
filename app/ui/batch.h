// Installing several things at once: what is on the screen meanwhile, and what is told about it afterwards.
#pragma once
#include "kit.h"
#include "parallel.h"

namespace orb {

struct Batch {
    std::vector<std::string> titles;  // Of everything that is to be installed.
    size_t at = 0, done = 0;          // The one that is on the screen, and how many are installed.
    std::vector<std::string> left;    // What was not installed: "title: reason".
    std::string stopped;              // Why it ended early.
    bool cancelled = false;

    void draw(Kit& kit, Canvas& c) const;  // In place of the hints.
    std::string title(const char* word) const;            // "3 maps installed"
    std::vector<std::string> remarks(const char* where) const;  // `where` the rest can be installed later.
};

// The steps for one thing, see Pipeline. `fetch` and `make` throw Refuse for what has to be left out.
struct BatchSteps {
    std::function<void(Http&, size_t, const Http::Progress&)> fetch;
    std::function<void(size_t)> make;
    std::function<void(Http&, size_t, Pipeline&)> store;
};
struct EndBatch : Refuse {  // For `store`: the next ones would fail as well.
    using Refuse::Refuse;
};
// `shown` is kept up to date for drawing. `finished` runs on the UI thread, always.
void runBatch(Kit& kit, Batch& shown, std::vector<std::string> titles, size_t makers, BatchSteps steps, std::function<void(const Batch&)> finished);

}  // namespace orb
