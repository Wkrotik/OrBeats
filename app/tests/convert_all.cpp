// Converts every map in /data/maps and prints checksums. Built for the PS4 and for this computer;
// both must print the same (see tests/compare_builds.sh).
#include <unistd.h>

#include <algorithm>

#include "beatsaver.h"
#include "library.h"
#include "platform.h"

using namespace orb;

int main() {
    Bytes songTemplate = platform::readFile("/data/template.bundle", 1 << 28).value();
    auto names = platform::listFolder("/data/maps");
    std::sort(names.begin(), names.end());
    for (const std::string& name : names) {
        if (!endsWith(name, ".zip")) continue;
        std::string line = "result " + name + " ";
        try {
            Files files = unzip(platform::readFile("/data/maps/" + name, 1 << 28).value());
            Converted made = convertMap(files);
            Prepared song = prepareSong(files, made, songTemplate, {}, mapHash(files));
            line += sha256(song.bundle).substr(0, 16) + " " + sha256(song.cover).substr(0, 16) + " " + sha256(encodeLibrary({song.entry})).substr(0, 16) + " " +
                    sha256(song.preview).substr(0, 16) + " " + join(made.changes, "; ");
        } catch (const Refuse& e) {
            line += std::string("refused: ") + e.what();
        }
        platform::log(line);
    }
    _exit(0);
}
