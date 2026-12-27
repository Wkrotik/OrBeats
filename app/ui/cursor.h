// The pointer of a PS Move. It is drawn over the finished picture and taken away again, so moving it costs no new picture.
#pragma once
#include <cmath>

#include "kit.h"

namespace orb {

class Cursor {
public:
    bool moved(const Pointer& p) const { return p.on != shown.on || (p.on && (std::fabs(p.x - shown.x) >= 0.5f || std::fabs(p.y - shown.y) >= 0.5f)); }
    void draw(Canvas& c, const Pointer& p) {
        shown = p;
        if (!p.on) return;
        const int left = std::max(0, int(p.x) - SIZE), top = std::max(0, int(p.y) - SIZE);
        area = {left, top, std::min(Canvas::W, int(p.x) + SIZE) - left, std::min(Canvas::H, int(p.y) + SIZE) - top};
        below.clear();
        for (int y = area.y; y < area.bottom(); ++y) below.insert(below.end(), at(c, y), at(c, y) + area.w);
        const Color color = p.hand ? 0xFF4A9DFF : 0xFFFF5562;  // As the sabers.
        c.ring(p.x, p.y, 17, 0, 0x50000000), c.ring(p.x, p.y, 13, 4, color), c.ring(p.x, p.y, 4, 0, 0xFFFFFFFF);
    }
    void erase(Canvas& c) {
        if (!shown.on) return;
        for (int y = area.y, i = 0; y < area.bottom(); ++y, i += area.w) std::copy_n(below.begin() + i, area.w, at(c, y));
    }

private:
    static constexpr int SIZE = 22;
    std::vector<uint32_t>::iterator at(Canvas& c, int y) const { return c.pixels.begin() + y * Canvas::W + area.x; }
    Pointer shown;
    Rect area;
    std::vector<uint32_t> below;
};

}  // namespace orb
