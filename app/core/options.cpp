#include "options.h"

#include "library.h"
#include "platform.h"

namespace orb {

using namespace platform;

static std::string ownFolder() {
    const int player = playerId();
    return ORB_IS_PROFILE(player) ? format(ORB_CHOSEN_OWN, unsigned(player)) : ORB_CHOSEN;
}

std::string readOption(const std::string& name) {
    for (std::string folder = ownFolder();; folder = ORB_CHOSEN) {
        try {
            if (auto text = readFile(folder + "/" + name, 128); text && !text->empty()) return *text;  // Two 63-byte picks and newlines, as in bs_picks_load.
        } catch (const Refuse& e) {
            log(folder + "/" + name + " was not used: " + e.what());
        }
        if (folder == ORB_CHOSEN) break;
    }
    return "";
}

void writeOption(const std::string& name, const std::string& text) {
    for (const std::string& folder : {HOME, std::string(ORB_CHOSEN), ownFolder()})
        if (!makeFolder(folder)) throw Refuse("The PS4 could not create the folder " + folder + ".");
    replaceFile(ownFolder() + "/" + name, text);
}

std::vector<std::string> optionFolders() {
    std::vector<std::string> out{ORB_CHOSEN};
    for (const std::string& name : listFolder(ORB_CHOSEN)) {
        if (name.size() != 8 || name.find_first_not_of("0123456789abcdef") != name.npos) continue;
        if (name > "000000ff" && name <= "7fffffff") out.push_back(ORB_CHOSEN "/" + name);  // Positive profile IDs, as in ORB_IS_PROFILE.
    }
    return out;
}

}  // namespace orb
