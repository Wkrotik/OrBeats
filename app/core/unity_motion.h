// The animations of PC models: what an Animator or Animation plays by itself, as keys for each part it moves.
#pragma once
#include "model_parts.h"
#include "unity.h"

namespace orb {

using Key = std::array<float, BSM_KEY>;  // Place, rotation, size.
struct Movement {
    std::vector<Key> keys;
    double length = 1;  // Seconds from the first to the last key.
    unsigned after = BSM_AGAIN;
    bool appears = false;  // It also switches the part on or off.
};

// One clip. Its curves are looked up by the hash of the part's path below the animated object.
class Clip {
public:
    explicit Clip(const Value& clip);
    bool loops() const { return after != BSM_ONCE; }
    std::set<uint32_t> parts() const;  // Which parts it moves.
    // `rest`: where the part is without the animation. `speed`: of the clip.
    Movement of(uint32_t part, const Key& rest, double speed) const;
    bool others = false;  // It also changes something that cannot be shown, like colours.

private:
    struct Point {
        double time;
        std::array<double, 4> c;  // c0 t³ + c1 t² + c2 t + c3 from its time on.
    };
    struct Curve {
        std::vector<Point> points;
        double at(double time) const;
    };
    struct Part {
        std::array<Curve, 3> place, angles, size;
        std::array<Curve, 4> turn;
        Curve shown;
        unsigned has = 0;
    };
    enum { PLACE = 1, TURN = 2, SIZE = 4, ANGLES = 8, SHOWN = 16 };
    void packed(const Value& clip);
    void legacy(const Value& clip);
    std::map<uint32_t, Part> all;
    double start = 0, stop = 1;
    unsigned after = BSM_AGAIN;
};

uint32_t pathHash(const std::string& path);  // As in Unity's files.
Quat fromAngles(double x, double y, double z);   // From Unity's angles, in degrees.
double smooth(double t0, double v0, double out, double t1, double v1, double in, double t);  // Between two keys of a curve with slopes.

}  // namespace orb
