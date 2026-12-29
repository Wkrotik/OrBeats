// What the converters of the different kinds of models share.
#pragma once
#include <array>
#include <cmath>
#include <memory>
#include <optional>
#include <set>
#include <tuple>
#include <unordered_map>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"  // The mod uses all of it.
#include "bsm.h"
#pragma clang diagnostic pop
#include "image.h"
#include "model.h"

namespace orb {

using Vec = std::array<double, 3>;
using Mat = std::array<double, 12>;  // Three rows of four.
using Quat = std::array<double, 4>;
struct Axes {
    Vec x, y, z;
};
inline constexpr Mat IDENTITY{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
inline constexpr std::array<double, 4> WHITE{1, 1, 1, 1};

inline double dot(const Vec& a, const Vec& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline Vec plus(const Vec& a, const Vec& b, double s = 1) { return {a[0] + b[0] * s, a[1] + b[1] * s, a[2] + b[2] * s}; }
inline Vec minus(const Vec& a, const Vec& b) { return plus(a, b, -1); }
inline Vec times(const Vec& a, double s) { return {a[0] * s, a[1] * s, a[2] * s}; }
inline Vec cross(const Vec& a, const Vec& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
inline Vec unit(const Vec& v) {
    double n = std::sqrt(dot(v, v));
    return n > 1e-12 ? times(v, 1 / n) : Vec{0, 1, 0};
}
inline Vec aside(const Vec& a, const Vec& b) { return unit(minus(a, times(b, dot(a, b)))); }  // What of `a` is at right angles to `b`.
inline Vec point(const Mat& m, const Vec& v) {
    return {m[0] * v[0] + m[1] * v[1] + m[2] * v[2] + m[3], m[4] * v[0] + m[5] * v[1] + m[6] * v[2] + m[7], m[8] * v[0] + m[9] * v[1] + m[10] * v[2] + m[11]};
}
inline Vec place(const Mat& m) { return {m[3], m[7], m[11]}; }
Mat mul(const Mat& a, const Mat& b);
Mat trs(const Vec& p, const Quat& q, const Vec& s);
Mat around(const Vec& p, const Vec& axis, double angle);  // Turns around a line through `p`.
Axes turnOf(const Mat& m);                                // Only the rotation.
Quat quatOf(const Axes& axes);
struct NormalMatrix {  // Right for uneven scale. A negative determinant means that the shape is mirrored.
    Vec rows[3];
    double det;
    explicit NormalMatrix(const Mat& m);
    Vec operator()(const Vec& n) const;
};

using Point = std::array<float, 3>;
using Uv = std::array<float, 2>;
using Color = std::array<uint8_t, 4>;
using Skin = std::array<uint8_t, 8>;  // Four bones and their weights.
inline Point toPoint(const Vec& v) { return {float(v[0]), float(v[1]), float(v[2])}; }
inline Vec toVec(const Point& p) { return {p[0], p[1], p[2]}; }
Color toColor(double r, double g, double b, double a);
double shade(const Vec& normal);  // The game does not light the models, so shapes that do not glow get light from above in their colours.

struct Shape {
    std::vector<Point> pos, normal;
    std::vector<Uv> uv;
    std::vector<std::vector<uint32_t>> triangles;  // One list for each material.
    // Of characters:
    std::vector<std::array<int, 4>> joints;
    std::vector<std::array<float, 4>> weights;
    std::vector<Mat> bind;
};
void outward(Shape& shape);  // Turns every triangle to face the way its normals do. Unity: clockwise is the front.

struct Part {
    std::vector<Point> pos, normal;
    std::vector<Uv> uv;
    std::vector<Color> color;
    std::vector<Skin> skin;
    std::vector<uint32_t> triangles;
};
struct Material {
    int kind = BSM_MATTE, tex = -1;
    unsigned custom = 0, light = 0;
    double glow = 0;
    std::array<double, 4> color = WHITE;
    bool operator==(const Material& o) const { return kind == o.kind && tex == o.tex && custom == o.custom && light == o.light && glow == o.glow && color == o.color; }
};

struct PartKey {
    int hand, material, node = -1;  // `node`: the moving part that it hangs on.
    bool operator<(const PartKey& o) const { return std::tie(hand, material, node) < std::tie(o.hand, o.material, o.node); }
};

Part withTriangles(const Part& p, const std::vector<uint32_t>& triangles);  // Without the vertices that these do not need.
void dropHidden(std::map<PartKey, Part>& parts, const std::vector<Material>& materials);  // model_visible.cpp, for stages.

struct Model {
    int kind = SABER;
    unsigned hide = 0;
    double trail = -1;  // Seconds that the game's own trail lasts. -1: as in the game, 0: none.
    std::string name, author;
    std::vector<Texture> pictures;
    std::vector<Material> materials;
    std::map<PartKey, Part> parts;
    std::vector<bsm_fx> effects;
    std::vector<bsm_node> nodes;            // What moves by itself. Their keys are in `keys`.
    std::vector<std::array<float, BSM_KEY>> keys;
    std::vector<bsm_emitter> emitters;
    bsm_body body{};
    std::set<std::string> missing;
    size_t vertices = 0;

    int side() const { return kind == CHARACTER || kind == NOTES ? 512 : 1024; }  // Largest side of a picture.
    int material(const Material& m);                         // Its number. Equal ones share one.
    int effectMaterial(int look, int tex, double glow);      // One of its own, white, because an effect brings its colours itself.
    int picture(Texture p, bool solid);
    void count(size_t more);  // Refuses models that would need too much memory.
};

// The bones of a character, as in body.h of the mod Custom Models.
enum Bone { HIPS, SPINE, CHEST, NECK, HEAD, SHOULDER, ARM, FOREARM, HAND, R_SHOULDER, R_ARM, R_FOREARM, R_HAND, THIGH, CALF, FOOT, R_THIGH, R_CALF, R_FOOT, BONES };
// What both kinds of characters share. Every bone's own rotation is dropped: the plugin turns bones from the rest pose.
struct Body {
    struct Node {
        Mat at = IDENTITY;
        int64_t up = 0;
        std::vector<int64_t> kids;
    };
    struct Hold {
        Axes turn;
        Vec at;
    };
    using Weights = std::vector<std::pair<int, double>>;  // By our bones.
    Model& model;
    std::map<int64_t, Node> nodes;                 // Every bone of the file.
    std::vector<std::pair<int64_t, int>> bones;    // Which of them are ours. The first one for a bone is the bone itself.

    explicit Body(Model& m) : model(m) {}
    int boneOf(int64_t node) const;  // -1 if it is not ours itself.
    int64_t nodeOf(int bone) const;  // 0 if there is none.
    int ours(int64_t node) const;    // The nearest of ours above it.
    void finish(const std::array<Hold, 3>& hold, bool legs);
    // Adds a shape that is in its rest pose.
    void put(const Shape& shape, const std::vector<Skin>& skin, const std::vector<uint32_t>& triangles, bool flip, int material, const Uv& scale, const Uv& offset);
    static Skin pack(const Weights& weights);

private:
    void fist(int64_t hand, int64_t fore, const Vec& grip, bool left);
};
// Moves every vertex the way its bones are.
void pose(Shape& shape, const std::vector<Mat>& joints);

using ColorOf = std::array<double, 5>;  // Red, green, blue, share of the saber's colour, opacity.
void convertUnity(Model& model, std::string_view file, std::string_view questRoot = {});
void convertVrm(Model& model, std::string_view file);
void convertPreset(Model& model, std::string_view file);

}  // namespace orb
