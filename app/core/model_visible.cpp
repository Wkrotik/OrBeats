// Finds the parts of a stage that can be seen from where players and cameras are.
#include <algorithm>
#include <cmath>

#include "model_parts.h"

namespace orb {
namespace {

constexpr int SIDE = 768;       // Pixels of each of the six directions, a little finer than the headset.
constexpr float NEAR = 0.05f;
constexpr Point EYES[] = {{0, 1.7f, 0}, {-1.5f, 1.2f, 0}, {1.5f, 1.2f, 0}, {0, 2.3f, 1.2f}, {0, 0.6f, -1}, {-3, 2.5f, -3}, {3, 2.5f, -3}, {0, 4, -6}};

struct Spot { float x, y, z; };  // In pixels, and the distance along the view.

class Room {
    std::vector<float> depth = std::vector<float>(size_t(SIDE) * SIDE * 6);  // One over the distance, so 0 is nothing.
    Point eye{};

    // Calls `each` with the pixels of the triangle until it says stop. Triangles between the pixels give the one nearest to their middle.
    template <class F>
    static bool pixels(const Spot* s, F each) {
        const float area = (s[1].x - s[0].x) * (s[2].y - s[0].y) - (s[2].x - s[0].x) * (s[1].y - s[0].y);
        auto [left, right] = std::minmax({s[0].x, s[1].x, s[2].x});
        auto [top, bottom] = std::minmax({s[0].y, s[1].y, s[2].y});
        if (right < 0 || bottom < 0 || left >= SIDE || top >= SIDE) return false;
        const int x0 = int(std::max(left, 0.f)), x1 = int(std::min(right, SIDE - 1.f)), y0 = int(std::max(top, 0.f)), y1 = int(std::min(bottom, SIDE - 1.f));
        bool any = false;
        if (std::fabs(area) > 1e-6f)
            for (int y = y0; y <= y1; ++y)
                for (int x = x0; x <= x1; ++x) {
                    const float px = float(x) + 0.5f, py = float(y) + 0.5f;
                    const float a = ((s[1].x - px) * (s[2].y - py) - (s[2].x - px) * (s[1].y - py)) / area;
                    const float b = ((s[2].x - px) * (s[0].y - py) - (s[0].x - px) * (s[2].y - py)) / area;
                    if (a < 0 || b < 0 || a + b > 1) continue;
                    any = true;
                    if (each(y * SIDE + x, a / s[0].z + b / s[1].z + (1 - a - b) / s[2].z)) return true;
                }
        if (any) return false;
        const int x = std::clamp(int((s[0].x + s[1].x + s[2].x) / 3), 0, SIDE - 1), y = std::clamp(int((s[0].y + s[1].y + s[2].y) / 3), 0, SIDE - 1);
        return each(y * SIDE + x, (1 / s[0].z + 1 / s[1].z + 1 / s[2].z) / 3);
    }
    // Cuts the triangle at the eye's plane and gives what is left to `each`.
    template <class F>
    bool seen(const Point* p, F each) const {
        for (int face = 0; face < 6; ++face) {
            const size_t axis = size_t(face / 2), right = (axis + 1) % 3, up = (axis + 2) % 3;
            Point in[3];
            int outside[4] = {};
            for (int i = 0; i < 3; ++i) {
                const float z = (p[i][axis] - eye[axis]) * (face & 1 ? -1.f : 1.f);
                in[i] = {p[i][right] - eye[right], p[i][up] - eye[up], z};
                outside[0] += in[i][0] > z, outside[1] += in[i][0] < -z, outside[2] += in[i][1] > z, outside[3] += in[i][1] < -z;
            }
            if (outside[0] == 3 || outside[1] == 3 || outside[2] == 3 || outside[3] == 3) continue;
            Point cut[4];
            int n = 0;
            for (int i = 0; i < 3; ++i) {
                const Point &a = in[i], &b = in[(i + 1) % 3];
                if (a[2] >= NEAR) cut[n++] = a;
                if ((a[2] >= NEAR) == (b[2] >= NEAR)) continue;
                const float t = (NEAR - a[2]) / (b[2] - a[2]);
                cut[n++] = {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, NEAR};
            }
            Spot s[4];
            for (int i = 0; i < n; ++i) s[i] = {(cut[i][0] / cut[i][2] + 1) * SIDE / 2, (cut[i][1] / cut[i][2] + 1) * SIDE / 2, cut[i][2]};
            for (int i = 2; i < n; ++i) {
                const Spot t[3] = {s[0], s[i - 1], s[i]};
                if (pixels(t, [&](int at, float close) { return each(size_t(face) * SIDE * SIDE + size_t(at), close); })) return true;
            }
        }
        return false;
    }

public:
    void enter(const Point& at) {
        eye = at;
        std::fill(depth.begin(), depth.end(), 0.f);
    }
    void draw(const Point* p) {
        seen(p, [&](size_t at, float close) { return depth[at] = std::max(depth[at], close), false; });
    }
    bool sees(const Point* p) const {  // With some room, because heads move between the places that are tried.
        return seen(p, [&](size_t at, float close) { return close >= depth[at] * 0.97f; });
    }
};

}  // namespace

void dropHidden(std::map<PartKey, Part>& parts, const std::vector<Material>& materials) {
    std::map<PartKey, std::vector<bool>> visible;
    Room room;
    for (const Point& eye : EYES) {
        room.enter(eye);
        auto each = [&](auto what) {
            for (auto& [key, p] : parts) {
                if (key.node >= 0) continue;  // It moves.
                std::vector<bool>& mine = visible[key];
                mine.resize(p.triangles.size() / 3);
                const unsigned cull = materials[size_t(key.material)].custom >> 4 & 3;
                const bool solid = materials[size_t(key.material)].kind == BSM_MATTE || materials[size_t(key.material)].kind == BSM_GLOW;
                for (size_t i = 0; i < mine.size(); ++i) {
                    const Point t[3] = {p.pos[p.triangles[i * 3]], p.pos[p.triangles[i * 3 + 1]], p.pos[p.triangles[i * 3 + 2]]};
                    if (cull) {
                        const Vec a = toVec(t[0]), front = cross(minus(toVec(t[1]), a), minus(toVec(t[2]), a));
                        if ((dot(front, minus(toVec(eye), a)) > 0) != (cull == 2)) continue;
                    }
                    what(t, solid, mine, i);
                }
            }
        };
        each([&](const Point* t, bool solid, std::vector<bool>&, size_t) { if (solid) room.draw(t); });
        each([&](const Point* t, bool, std::vector<bool>& mine, size_t i) { if (!mine[i] && room.sees(t)) mine[i] = true; });
    }
    for (auto& [key, p] : parts) {
        if (key.node >= 0) continue;
        const std::vector<bool>& mine = visible[key];
        std::vector<uint32_t> kept;
        for (size_t i = 0; i < mine.size(); ++i)
            if (mine[i]) kept.insert(kept.end(), {p.triangles[i * 3], p.triangles[i * 3 + 1], p.triangles[i * 3 + 2]});
        p = withTriangles(p, kept);
    }
}

}  // namespace orb
