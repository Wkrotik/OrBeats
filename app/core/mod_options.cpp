#include "mod_options.h"

#include <include/mod_list.h>

#include <algorithm>

#include "library.h"
#include "platform.h"

namespace orb {

using namespace platform;

static const char *const MODELS = ORB_CHOSEN "/models.txt", *const CHARACTER = ORB_CHOSEN "/character.txt", *const CAMERA = ORB_CHOSEN "/camera.txt", *const REPLAY = ORB_CHOSEN "/replay.txt";

static bool readLines(const std::string& path, std::string& first, std::string& second) {
    try {
        const std::string text = readFile(path, 4096).value_or("");
        const size_t end = text.find('\n');
        if (end == text.npos) return false;
        first = text.substr(0, end), second = text.substr(end + 1, text.find('\n', end + 1) - end - 1);
        return true;
    } catch (const Refuse& e) {
        platform::log(path + " was not used: " + e.what());
        return false;
    }
}

ModOptions loadModOptions() {
    ModOptions out;
    std::string hidden, view, rest;
    readLines(MODELS, out.saber, out.stage);
    readLines(CHARACTER, out.character, hidden);
    if (!readLines(CAMERA, out.menuCamera, out.songCamera)) out.menuCamera = out.songCamera = ORB_FIRST_PERSON;
    readLines(REPLAY, view, rest);
    out.seeBody = hidden != "hidden", out.replayThird = view == "third";
    return out;
}

void saveModOptions(const ModOptions& options) {
    if (!makeFolder(HOME) || !makeFolder(ORB_CHOSEN)) throw Refuse("The PS4 could not create the folder " ORB_CHOSEN ".");
    const std::pair<const char*, std::string> files[] = {{MODELS, options.saber + "\n" + options.stage + "\n"},
                                                         {CHARACTER, options.character + "\n" + (options.seeBody ? "" : "hidden") + "\n"},
                                                         {CAMERA, options.menuCamera + "\n" + options.songCamera + "\n"},
                                                         {REPLAY, options.replayThird ? "third\n" : "first\n"}};
    for (const auto& [path, text] : files)
        if (readFile(path, 4096).value_or("") != text) replaceFile(path, text);
}

std::vector<std::string> cameraFiles() {
    std::vector<std::string> out;
    for (const std::string& name : listFolder(ORB_CAMERA))
        if (name[0] != '.' && endsWith(name, ".json")) out.push_back(name.substr(0, name.size() - 5));
    if (out.empty()) out = {ORB_FIRST_PERSON, ORB_THIRD_PERSON};  // The plugin writes these when it first starts.
    std::sort(out.begin(), out.end());
    return out;
}

}  // namespace orb
