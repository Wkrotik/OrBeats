#include "chosen_models.h"

#include "library.h"
#include "platform.h"

namespace orb {

using namespace platform;

static const char *const MODELS = ORB_CHOSEN "/models.txt", *const CHARACTER = ORB_CHOSEN "/character.txt", *const BLOCKS = ORB_CHOSEN "/notes.txt";

struct TwoLines {
    std::string first, second;
};
static TwoLines readLines(const std::string& path) {
    try {
        const std::string text = readFile(path, 4096).value_or("");
        const size_t end = text.find('\n');
        if (end != text.npos) return {text.substr(0, end), text.substr(end + 1, text.find('\n', end + 1) - end - 1)};
    } catch (const Refuse& e) {
        platform::log(path + " was not used: " + e.what());
    }
    return {};
}

ChosenModels loadChosenModels() {
    const TwoLines models = readLines(MODELS);
    return {models.first, models.second, readLines(CHARACTER).first, readLines(BLOCKS).first};
}

void saveChosenModels(const ChosenModels& chosen) {
    if (!makeFolder(HOME) || !makeFolder(ORB_CHOSEN)) throw Refuse("The PS4 could not create the folder " ORB_CHOSEN ".");
    const std::string hidden = readLines(CHARACTER).second;  // Whether the headset shows the body. Only the game changes that.
    for (const auto& [path, text] : {std::pair<const char*, std::string>{MODELS, chosen.saber + "\n" + chosen.stage + "\n"}, {CHARACTER, chosen.character + "\n" + hidden + "\n"}, {BLOCKS, chosen.notes + "\n\n"}})
        if (readFile(path, 4096).value_or("") != text) replaceFile(path, text);
}

}  // namespace orb
