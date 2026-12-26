#include "canvas.h"

#include <algorithm>
#include <cmath>

#include "platform.h"
#include "stb_truetype.h"

namespace orb {

Picture toPicture(const Image& image) {
    Picture out{image.width, image.height, std::vector<uint32_t>(size_t(image.width) * size_t(image.height))};
    for (size_t i = 0; i < out.pixels.size(); ++i)
        out.pixels[i] = 0xFF000000u | uint32_t(image.rgb[i * 3]) << 16 | uint32_t(image.rgb[i * 3 + 1]) << 8 | image.rgb[i * 3 + 2];
    return out;
}

// Reads one character and moves on. Damaged text gives U+FFFD.
static int nextCodepoint(std::string_view text, size_t& at) {
    uint8_t first = uint8_t(text[at++]);
    if (first < 0x80) return first;
    int extra = first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : first >= 0xC0 ? 1 : 0, out = first & (0x3F >> extra);
    if (!extra) return 0xFFFD;
    while (extra--) {
        if (at >= text.size() || (uint8_t(text[at]) & 0xC0) != 0x80) return 0xFFFD;
        out = out << 6 | (uint8_t(text[at++]) & 0x3F);
    }
    return out;
}

// ---- Fonts -------------------------------------------------------------------------------------

bool Font::open(Face& face) {
    auto* data = reinterpret_cast<const unsigned char*>(face.data.data());
    face.info = std::make_unique<stbtt_fontinfo>();
    int offset = face.data.size() > 100 ? stbtt_GetFontOffsetForIndex(data, 0) : -1;
    return offset >= 0 && stbtt_InitFont(face.info.get(), data, offset);
}
Font::Font(Bytes file) : waiting(platform::fallbackFonts()) {
    faces.emplace_back();
    faces.back().data = std::move(file);
    if (!open(faces.back())) throw Refuse("The app is damaged: a font cannot be read.");
}
Font::~Font() = default;

const Font::Glyph& Font::glyph(int size, int codepoint) {
    auto [slot, fresh] = cache.try_emplace({size, codepoint});
    Glyph& g = slot->second;
    if (!fresh) return g;
    size_t face = 0;
    int index = stbtt_FindGlyphIndex(faces[0].info.get(), codepoint);
    while (!index && codepoint > 0x7F && ++face) {
        if (face == faces.size()) {
            if (waiting.empty()) break;
            Face next;
            try {
                if (auto file = platform::readFile(waiting.front(), 64 << 20)) next.data = std::move(*file);
            } catch (const Refuse&) {
            }
            waiting.erase(waiting.begin());
            if (next.data.empty() || !open(next)) {
                --face;
                continue;
            }
            faces.push_back(std::move(next));
        }
        index = stbtt_FindGlyphIndex(faces[face].info.get(), codepoint);
    }
    if (!index) return g;  // Symbols that no font has are left out.
    const stbtt_fontinfo* info = faces[face].info.get();
    float scale = stbtt_ScaleForMappingEmToPixels(info, float(size));
    int advance, bearing, x1, y1;
    stbtt_GetGlyphHMetrics(info, index, &advance, &bearing);
    g.advance = float(advance) * scale;
    stbtt_GetGlyphBitmapBox(info, index, scale, scale, &g.x, &g.y, &x1, &y1);
    g.w = std::max(0, x1 - g.x), g.h = std::max(0, y1 - g.y);
    g.coverage.resize(size_t(g.w) * size_t(g.h));
    if (!g.coverage.empty()) stbtt_MakeGlyphBitmap(info, g.coverage.data(), g.w, g.h, g.w, scale, scale, index);
    return g;
}

float Font::kerning(int size, int left, int right) {
    if (left > 0x24F || right > 0x24F) return 0;
    const stbtt_fontinfo* info = faces[0].info.get();
    return float(stbtt_GetCodepointKernAdvance(info, left, right)) * stbtt_ScaleForMappingEmToPixels(info, float(size));
}

// ---- Shapes ------------------------------------------------------------------------------------

static inline uint32_t mix(uint32_t under, uint32_t over, uint32_t a) {  // a from 0 to 255.
    a += a >> 7;                                                          // To 256, so full cover is exact.
    uint32_t rb = ((under & 0xFF00FF) * (256 - a) + (over & 0xFF00FF) * a) >> 8 & 0xFF00FF;
    uint32_t g = ((under & 0x00FF00) * (256 - a) + (over & 0x00FF00) * a) >> 8 & 0x00FF00;
    return 0xFF000000u | rb | g;
}
void Canvas::blend(int x, int y, Color color, int alpha) {
    if (alpha <= 0 || x < clip.x || y < clip.y || x >= clip.right() || y >= clip.bottom()) return;
    uint32_t& p = pixels[size_t(y) * W + size_t(x)];
    p = mix(p, color, uint32_t(std::min(alpha, 255)) * (color >> 24) / 255);
}

// How much of a pixel lies inside a rounded rectangle, 0 to 1.
static float inside(float px, float py, Rect r, float radius) {
    float hx = float(r.w) / 2, hy = float(r.h) / 2, dx = std::fabs(px - float(r.x) - hx) - hx + radius, dy = std::fabs(py - float(r.y) - hy) - hy + radius;
    float distance = float(std::hypot(std::max(dx, 0.f), std::max(dy, 0.f))) + std::min(std::max(dx, dy), 0.f) - radius;
    return std::clamp(0.5f - distance, 0.f, 1.f);
}

void Canvas::fill(Rect r, Color color, int radius) {
    int x0 = std::max(r.x, clip.x), x1 = std::min(r.right(), clip.right());
    for (int y = std::max(r.y, clip.y); y < std::min(r.bottom(), clip.bottom()); ++y) {
        int edge = y < r.y + radius || y >= r.bottom() - radius ? radius : 0;  // Only the corners need smooth edges.
        int from = std::max(x0, r.x + edge), to = std::min(x1, r.right() - edge);
        for (int x = x0; x < from; ++x) blend(x, y, color, int(inside(float(x) + .5f, float(y) + .5f, r, float(radius)) * 255));
        uint32_t* row = &pixels[size_t(y) * W];
        if (color >> 24 == 255) {
            if (from < to) std::fill(row + from, row + to, color);
        } else {
            for (int x = from; x < to; ++x) row[x] = mix(row[x], color, color >> 24);
        }
        for (int x = std::max(from, to); x < x1; ++x) blend(x, y, color, int(inside(float(x) + .5f, float(y) + .5f, r, float(radius)) * 255));
    }
}

void Canvas::outline(Rect r, Color color, int radius, int width) {
    Rect hole = r.grown(-width);
    float inner = float(std::max(0, radius - width));
    int band = std::max(radius, width);
    for (int y = r.y; y < r.bottom(); ++y)
        for (int x = r.x; x < r.right(); ++x) {
            if (y >= r.y + band && y < r.bottom() - band && x == r.x + width) x = r.right() - width;  // Skip the empty middle.
            float px = float(x) + .5f, py = float(y) + .5f;
            blend(x, y, color, int((inside(px, py, r, float(radius)) - inside(px, py, hole, inner)) * 255));
        }
}

void Canvas::line(float x0, float y0, float x1, float y1, float width, Color color) {
    float dx = x1 - x0, dy = y1 - y0, length = dx * dx + dy * dy, half = width / 2;
    for (int y = int(std::min(y0, y1) - half - 1); y <= int(std::max(y0, y1) + half + 1); ++y)
        for (int x = int(std::min(x0, x1) - half - 1); x <= int(std::max(x0, x1) + half + 1); ++x) {
            float px = float(x) + .5f - x0, py = float(y) + .5f - y0, t = length > 0 ? std::clamp((px * dx + py * dy) / length, 0.f, 1.f) : 0;
            blend(x, y, color, int(std::clamp(half + .5f - float(std::hypot(px - t * dx, py - t * dy)), 0.f, 1.f) * 255));
        }
}

void Canvas::ring(float cx, float cy, float radius, float width, Color color) {
    for (int y = int(cy - radius - 1); y <= int(cy + radius + 1); ++y)
        for (int x = int(cx - radius - 1); x <= int(cx + radius + 1); ++x) {
            float d = float(std::hypot(float(x) + .5f - cx, float(y) + .5f - cy)), cover = std::clamp(radius + .5f - d, 0.f, 1.f);
            if (width > 0) cover = std::min(cover, std::clamp(d - radius + width + .5f, 0.f, 1.f));
            blend(x, y, color, int(cover * 255));
        }
}

void Canvas::arc(float cx, float cy, float radius, float width, float turn, float length, Color color) {
    int steps = 28;
    for (int i = 0; i < steps; ++i) {
        auto point = [&](int n) { return (turn + length * float(n) / float(steps)) * float(2 * M_PI); };
        line(cx + std::cos(point(i)) * radius, cy + std::sin(point(i)) * radius, cx + std::cos(point(i + 1)) * radius, cy + std::sin(point(i + 1)) * radius, width, color);
    }
}

void Canvas::picture(const Picture& p, int left, int top, int radius) {
    Rect r{left, top, p.width, p.height};
    int x0 = std::max(r.x, clip.x), x1 = std::min(r.right(), clip.right());
    if (x0 >= x1) return;
    for (int y = std::max(r.y, clip.y); y < std::min(r.bottom(), clip.bottom()); ++y) {
        const uint32_t* from = &p.pixels[size_t(y - r.y) * size_t(p.width)];
        uint32_t* to = &pixels[size_t(y) * W];
        if (y < r.y + radius || y >= r.bottom() - radius) {
            for (int x = x0; x < x1; ++x) blend(x, y, from[x - r.x], int(inside(float(x) + .5f, float(y) + .5f, r, float(radius)) * 255));
        } else {
            std::copy(from + (x0 - r.x), from + (x1 - r.x), to + x0);
        }
    }
}

// ---- Text --------------------------------------------------------------------------------------

int Canvas::measure(Font& font, int size, std::string_view text) {
    float x = 0;
    int before = 0;
    for (size_t at = 0; at < text.size();) {
        int c = nextCodepoint(text, at);
        if (before) x += font.kerning(size, before, c);
        x += font.glyph(size, c).advance, before = c;
    }
    return int(std::ceil(x));
}

int Canvas::text(Font& font, int size, int left, int y, std::string_view text, Color color, int width) {
    std::string shorter;
    if (measure(font, size, text) > width) {
        shorter = text;
        size_t count = codepoints(text);
        do shorter = trim(orb::clip(std::string(text), --count)) + "…";
        while (count && measure(font, size, shorter) > width);
        text = shorter;
    }
    float x = float(left);
    int before = 0;
    for (size_t at = 0; at < text.size();) {
        int c = nextCodepoint(text, at);
        if (before) x += font.kerning(size, before, c);
        const Font::Glyph& g = font.glyph(size, c);
        int gx = int(std::lround(x)) + g.x, gy = y + g.y;
        if (gx < clip.right() && gx + g.w > clip.x && gy < clip.bottom() && gy + g.h > clip.y)
            for (int row = 0; row < g.h; ++row)
                for (int column = 0; column < g.w; ++column)
                    if (uint8_t a = g.coverage[size_t(row * g.w + column)]) blend(gx + column, gy + row, color, a);
        x += g.advance, before = c;
    }
    return int(std::ceil(x)) - left;
}

std::vector<std::string> Canvas::wrap(Font& font, int size, const std::string& text, int width, size_t maxLines) {
    std::vector<std::string> out;
    std::string line;
    auto finish = [&] { out.push_back(line), line.clear(); };
    for (size_t at = 0; at < text.size();) {
        size_t end = std::min(text.find(' ', at), text.size());
        std::string word = text.substr(at, end - at), longer = line.empty() ? word : line + " " + word;
        at = end + 1;
        if (measure(font, size, longer) <= width) {
            line = longer;
            continue;
        }
        if (!line.empty()) finish();
        while (measure(font, size, word) > width) {  // Very long words and languages without spaces.
            size_t count = codepoints(word);
            std::string part;
            do part = orb::clip(word, --count);
            while (count > 1 && measure(font, size, part) > width);
            out.push_back(part), word.erase(0, part.size());
        }
        line = word;
    }
    if (!line.empty()) finish();
    if (out.size() > maxLines) {
        std::string rest = out[maxLines - 1];
        for (size_t i = maxLines; i < out.size(); ++i) rest += " " + out[i];
        out.resize(maxLines);
        out.back() = rest;  // Drawing cuts it off with an ellipsis.
    }
    return out;
}

}  // namespace orb
