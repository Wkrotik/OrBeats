#include "home.h"

#include "library.h"
#include "platform.h"
#include "settings.h"

namespace orb {

using namespace platform;

static const std::string FORMER_GAME = "/data/GoldHEN/AFR/CUSA12878", FORMER_MODS = "/data/bsmods";

// Moves a file, or a folder with everything in it. What is there already stays, and so does the older one next to it.
static void move(const std::string& from, const std::string& to) {
    removeFolder(to);  // Only when it is empty.
    if (!exists(from)) return;
    if (!exists(to)) {
        if (!renameFile(from, to)) throw Refuse("The PS4 could not move " + from + " to " + to + ". Nothing is lost: try again.");
        return;
    }
    for (const std::string& name : listFolder(from))
        if (name != "." && name != "..") move(from + "/" + name, to + "/" + name);
    removeFolder(from);
}

// Up to 0.8 the files were in four places. Songs, models, camera files, replays and everything that was chosen come along. Moving within the disk takes no
// time and no space. If it is interrupted, the next try goes on where it stopped. Other files in these folders are not OrBeats' and stay.
void moveIntoOneFolder() {
    if (auto former = readFile(FORMER_GAME + "/additive/library.bin", MAX_LIST_BYTES + 1)) decodeLibrary(*former);  // A damaged list stays where it is.
    for (const char* folder : {ORB_HOME, ORB_HOME "/models", ORB_CHOSEN, ORB_LOGS})
        if (!makeFolder(folder)) throw Refuse("The PS4 could not create the folder " + std::string(folder) + ".");
    const std::string plugin = FORMER_GAME + "/settings.json";
    if (exists(plugin)) saveSettings(loadFormerSettings(plugin)), removeFile(plugin);
    const std::pair<std::string, std::string> moves[] = {
        {FORMER_GAME + "/additive", ORB_SONGS}, {FORMER_MODS + "/sabers", ORB_SABERS}, {FORMER_MODS + "/platforms", ORB_STAGES}, {FORMER_MODS + "/characters", ORB_CHARACTERS},
        {FORMER_MODS + "/camera", ORB_CAMERA}, {FORMER_MODS + "/replays", ORB_REPLAYS}, {FORMER_MODS + "/custom-models.txt", ORB_CHOSEN "/models.txt"},
        {FORMER_MODS + "/character.txt", ORB_CHOSEN "/character.txt"}, {FORMER_MODS + "/camera.txt", ORB_CHOSEN "/camera.txt"}, {FORMER_MODS + "/replay.txt", ORB_CHOSEN "/replay.txt"}};
    for (const auto& [from, to] : moves) move(from, to);
    for (const char* folder : {ORB_SONGS, ORB_SABERS, ORB_STAGES, ORB_CHARACTERS, ORB_NOTES})
        if (!makeFolder(folder)) throw Refuse("The PS4 could not create the folder " + std::string(folder) + ".");
}

void removeFormerFiles() {
    for (const char* name : {"/bs_log.txt", "/log.txt", "/log-previous.txt", "/mods-log.txt", "/start-times.txt", "/game_data_requests.txt", "/game_data_status.txt",
                             "/template-request.txt", "/template-source.bundle"})  // Up to 0.8081 songs were built from a copy of one of the game's own.
        removeFile(FORMER_GAME + name);
    for (const std::string& path : {BASE + "/companion-protocol.json", BASE + "/template.bundle", HOME + "/log.txt", HOME + "/log-previous.txt"}) removeFile(path);
    removeFolder(FORMER_GAME);
    removeFolder(FORMER_MODS);
}

void removeTree(const std::string& path) {
    for (const std::string& name : listFolder(path))
        if (name != "." && name != ".." && !removeFile(path + "/" + name)) removeTree(path + "/" + name);
    removeFolder(path);
}
void removeOneFolder() {
    removeTree(HOME);
    if (exists(HOME)) throw Refuse("Some files in " + HOME + " could not be deleted. Delete the folder with a file manager.");
}

}  // namespace orb
