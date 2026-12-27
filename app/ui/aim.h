// Where a PS Move points on the screen, from its own sensors. Without the camera nobody knows where it is, so it starts in the middle, and the
// Move button puts it back there. Pushing against an edge of the screen corrects it, too.
#pragma once
#include <algorithm>
#include <cmath>

#include "canvas.h"

namespace orb {

class Aim {
public:
    float x = Canvas::W / 2.f, y = Canvas::H / 2.f;

    void centre() { x = Canvas::W / 2.f, y = Canvas::H / 2.f; }

    // Acceleration in g and rotation in radians per second, both as the controller reports them. True when the pointer moved.
    bool turn(const float accel[3], const float gyro[3], double seconds) {
        for (int i = 0; i < 3; ++i)
            if (!std::isfinite(accel[i]) || !std::isfinite(gyro[i])) return false;
        learnRest(gyro, seconds);
        const float w[3] = {gyro[0] - rest[0], gyro[1] - rest[1], gyro[2] - rest[2]};
        for (int i = 0; i < 3; ++i) up[i] += (accel[i] - up[i]) * float(std::min(1.0, seconds * 8));
        const float length = std::hypot(up[0], up[1], up[2]), side = std::hypot(up[0], up[1]);
        if (length < 0.3f || side < 0.2f) return false;  // Falling, or pointing straight up or down.
        // However the hand is rolled: left and right turn around gravity, up and down around the level axis across the controller.
        const float yaw = -(w[0] * up[0] + w[1] * up[1] + w[2] * up[2]) / length, pitch = (w[0] * up[1] - w[1] * up[0]) / side;
        const float speed = std::hypot(yaw, pitch), steady = speed / (speed + 0.035f);  // A hand at rest still trembles.
        const float dx = yaw * steady * PIXELS * float(seconds), dy = -pitch * steady * PIXELS * float(seconds);
        const float oldX = x, oldY = y;
        x = std::clamp(x + dx, 0.f, float(Canvas::W - 1)), y = std::clamp(y + dy, 0.f, float(Canvas::H - 1));
        return x != oldX || y != oldY;
    }

private:
    static constexpr float PIXELS = 2600;  // For one radian: 42 degrees are the width of the screen.
    float up[3] = {0, 1, 0}, rest[3] = {}, last[3] = {};
    double still = 0;

    // The sensors report a little rotation even when nothing moves. It is learned whenever the controller lies still.
    void learnRest(const float gyro[3], double seconds) {
        bool calm = true;
        for (int i = 0; i < 3; ++i) calm &= std::fabs(gyro[i]) < 0.12f && std::fabs(gyro[i] - last[i]) < 0.02f, last[i] = gyro[i];
        still = calm ? still + seconds : 0;
        if (still > 0.4)
            for (int i = 0; i < 3; ++i) rest[i] += (gyro[i] - rest[i]) * float(std::min(1.0, seconds * 3));
    }
};

}  // namespace orb
