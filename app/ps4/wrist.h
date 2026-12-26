// Turns the wrist movement of a PS Move into arrow presses, while its Move button is held.
#pragma once
#include <algorithm>
#include <cmath>

#include "app.h"

namespace orb::ps4 {

class Wrist {
public:
    // Acceleration in g and rotation in radians per second, both as the controller reports them.
    // Returns an arrow for one frame, then nothing for at least one frame, so every arrow counts as a new press.
    uint32_t turn(bool held, const float accel[3], const float gyro[3], double seconds) {
        if (!held) {
            sideways = upward = 0, rest = false;
            return 0;
        }
        // The axis along the controller has little gravity while it points at the screen. The one with the most is "up".
        const int up = std::fabs(accel[1]) > std::fabs(accel[2]) ? 1 : 2;
        sideways -= double(accel[up] < 0 ? -gyro[up] : gyro[up]) * seconds;
        upward += double(gyro[0]) * seconds;
        if (rest) return rest = false, 0;
        const bool across = std::fabs(sideways) > std::fabs(upward);
        double& angle = across ? sideways : upward;
        if (std::fabs(angle) < STEP) return 0;
        const uint32_t arrow = across ? (angle > 0 ? RIGHT : LEFT) : (angle > 0 ? UP : DOWN);
        angle -= std::copysign(STEP, angle);
        (across ? upward : sideways) = 0;  // Hands never turn along one axis only.
        rest = true;
        return arrow;
    }

private:
    static constexpr double STEP = 0.21;  // About 12 degrees.
    double sideways = 0, upward = 0;
    bool rest = false;
};

}  // namespace orb::ps4
