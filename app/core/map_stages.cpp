#include "map_stages.h"

#include <algorithm>

#include "models.h"
#include "pictures.h"
#include "platform.h"

namespace orb {

void updateMapStages() {
    Bytes text;
    for (const Installed& song : loadInstalled())
        if (!song.stage.empty()) text += song.entry.id + " " + modelFileName(song.stage) + "\n";
    try {
        if (text.empty()) platform::removeFile(ORB_MAP_STAGES);
        else if (platform::readFile(ORB_MAP_STAGES, 1 << 20).value_or("") != text) replaceFile(ORB_MAP_STAGES, text);
    } catch (const Refuse& e) {
        platform::log(std::string("the stages of maps were not updated: ") + e.what());
    }
}

bool hasStage(const std::string& name) { return platform::exists(std::string(ORB_STAGES "/") + modelFileName(name) + ".bsm"); }

bool getStage(Http& http, const std::string& name) {
    if (hasStage(name)) return true;
    try {
        bool last = false;
        const std::vector<ModelCard> found = searchModels(http, STAGE, name, 0, last);
        const auto card = std::find_if(found.begin(), found.end(), [&](const ModelCard& m) { return lower(trim(m.name)) == lower(name); });
        if (card == found.end()) return platform::log("no stage called " + name), false;
        Bytes picture;
        const ModelFile made = convertModel(card->fileUrl.substr(card->fileUrl.find_last_of('/') + 1), downloadModel(http, *card, {}));
        try {
            if (!card->pictureUrl.empty()) picture = fetchPicture(http, card->pictureUrl);
        } catch (const Refuse&) {  // The stage works without it.
        }
        installModel(*card, made, picture);
        return hasStage(name);
    } catch (const Refuse& e) {
        platform::log("the stage " + name + " was not installed: " + e.what());
    } catch (const std::bad_alloc&) {
        platform::log("the stage " + name + " needs more memory than there is");
    }
    return false;
}

}  // namespace orb
