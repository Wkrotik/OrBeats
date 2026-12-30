// Gives a package to the PS4's installer and prints the answer. Built for the PS4; tests/run_ps4_program.cpp plays the installer.
#include <unistd.h>

#include "platform.h"
#include "util.h"

int main() {
    try {
        orb::platform::installPackage("/data/pkg/OrBeats-9.9.9.pkg", "IV0000-ORBT00001_00-ORBEATSPS4APP000", "OrBeats Manager 9.9.9");
        orb::platform::log("result taken");
    } catch (const orb::Refuse& e) {
        orb::platform::log(std::string("result refused: ") + e.what());
    }
    _exit(0);
}
