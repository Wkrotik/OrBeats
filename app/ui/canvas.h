// Software drawing for the 1920 x 1080 screen. Pixels are 0xAARRGGBB.
#pragma once
#include <memory>

#include "image.h"

struct stbtt_fontinfo;

namespace orb {

using Color = uint32_t;
struct Rect {
    int x = 0, y = 0, w = 0, h = 0;
    Rect grown(int by) const { return {x - by, y - by, w + by * 2, h + by * 2}; }
    int right() const { return x + w; }
    int bottom() const { return y + h; }
};

struct Picture {
    int width = 0, height = 0;
    std::vector<uint32_t> pixels;
};
Picture toPicture(const Image& image);

// One weight of the app's font, with other fonts for letters that it lacks.
class Font {
public:
    explicit Font(Bytes file);
    ~Font();
    struct Glyph {
        int x = 0, y = 0, w = 0, h = 0;  // Relative to the pen position on the baseline.
        float advance = 0;
        std::vector<uint8_t> coverage;
    };
    const Glyph& glyph(int size, int codepoint);
    float kerning(int size, int left, int right);

private:
    struct Face {
        Bytes data;
        std::unique_ptr<stbtt_fontinfo> info;
    };
    static bool open(Face& face);
    std::vector<Face> faces;
    std::vector<std::string> waiting;  // Fallback files that have not been needed yet.
    std::map<std::pair<int, int>, Glyph> cache;
};

class Canvas {
public:
    static constexpr int W = 1920, H = 1080;
    std::vector<uint32_t> pixels = std::vector<uint32_t>(size_t(W) * H);
    Rect clip{0, 0, W, H};

    void fill(Rect r, Color color, int radius = 0);
    void outline(Rect r, Color color, int radius, int width);
    void line(float x0, float y0, float x1, float y1, float width, Color color);
    void ring(float cx, float cy, float radius, float width, Color color);  // A width of 0 fills the circle.
    void arc(float cx, float cy, float radius, float width, float turn, float length, Color color);  // Angles in turns.
    void picture(const Picture& p, int x, int y, int radius = 0);
    // The baseline is at y. Text that is wider than `width` ends with an ellipsis. Returns the drawn width.
    int text(Font& font, int size, int x, int y, std::string_view text, Color color, int width = 100000);
    static int measure(Font& font, int size, std::string_view text);
    static std::vector<std::string> wrap(Font& font, int size, const std::string& text, int width, size_t maxLines = 100);

private:
    void blend(int x, int y, Color color, int alpha);  // Alpha up to 255.
};

}  // namespace orb
