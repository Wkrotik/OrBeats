#include "options.h"

#include "library.h"
#include "platform.h"

namespace orb {

using namespace platform;

std::vector<std::string> optionFolders() {
    std::vector<std::string> out{ORB_CHOSEN};
    for (const std::string& name : listFolder(ORB_CHOSEN)) {
        if (name.size() != 8 || name.find_first_not_of("0123456789abcdef") != name.npos) continue;
        if (name > "000000ff" && name <= "7fffffff") out.push_back(ORB_CHOSEN "/" + name);  // Positive profile IDs, as in ORB_IS_PROFILE.
    }
    return out;
}

}  // namespace orb
