#include "chosen_models.h"

#include "library.h"
#include "options.h"
#include "platform.h"

namespace orb {

static const char *const MODELS = "models.txt", *const CHARACTER = "character.txt", *const STAGES = "stages.txt", *const BLOCKS = "notes.txt";

struct TwoLines {
    std::string first, second;
    std::string text() const { return first + "\n" + second + "\n"; }
};
static TwoLines parse(const std::string& text) {
    const size_t end = text.find('\n');
    if (end == text.npos) return {};
    return {text.substr(0, end), text.substr(end + 1, text.find('\n', end + 1) - end - 1)};
}

void forgetModel(int kind, const std::string& file) {
    auto forget = [&](const std::string& path, bool first, bool second) {
        try {
            TwoLines lines = parse(platform::readFile(path, 128).value_or(""));
            first = first && lines.first == file, second = second && lines.second == file;
            if (first) lines.first.clear();
            if (second) lines.second.clear();
            if (first || second) replaceFile(path, lines.text());
        } catch (const Refuse& e) {  // The game shows its own for a model that is gone.
            platform::log(path + " was not changed: " + e.what());
        }
    };
    for (const std::string& folder : optionFolders()) {
        if (kind == 3) forget(folder + "/" + BLOCKS, true, false);
        else if (kind == 2) forget(folder + "/" + CHARACTER, true, false);
        else forget(folder + "/" + MODELS, kind == 0, kind == 1);
        if (kind == 1) forget(folder + "/" + STAGES, true, true);  // In the menu, and in songs that turn.
    }
}

}  // namespace orb
