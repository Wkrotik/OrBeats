#include "image.h"

#include <algorithm>
#include <cmath>
#include <memory>

#include "platform.h"
#include "miniz.h"
#include "stb_image.h"

namespace orb {

// EXIF orientation 1..8, or 1 when there is none.
static int orientation(std::string_view jpeg) {
    size_t at = 2;
    while (at + 10 < jpeg.size() && uint8_t(jpeg[at]) == 0xFF && uint8_t(jpeg[at + 1]) != 0xDA) {
        size_t size = swapEnd(readLe<uint16_t>(jpeg, at + 2));
        if (uint8_t(jpeg[at + 1]) == 0xE1 && jpeg.substr(at + 4, 6) == std::string_view("Exif\0\0", 6)) {
            std::string_view tiff = jpeg.substr(at + 10, size > 8 ? size - 8 : 0);
            bool big = startsWith(tiff, "MM");
            auto u16 = [&](size_t p) { return big ? swapEnd(readLe<uint16_t>(tiff, p)) : readLe<uint16_t>(tiff, p); };
            auto u32 = [&](size_t p) { return big ? swapEnd(readLe<uint32_t>(tiff, p)) : readLe<uint32_t>(tiff, p); };
            size_t directory = u32(4);
            for (int i = 0, n = u16(directory); i < n; ++i)
                if (u16(directory + 2 + size_t(i) * 12) == 0x0112) return std::clamp<int>(u16(directory + 10 + size_t(i) * 12), 1, 8);
            return 1;
        }
        at += 2 + size;
    }
    return 1;
}

// stb_image writes a global failure string in the GIF header even with failure strings disabled.
static platform::Mutex gifLock;

Image decodeImage(std::string_view file) {
    bool jpeg = startsWith(file, "\xFF\xD8"), png = startsWith(file, "\x89PNG"), gif = startsWith(file, "GIF8");
    if ((!jpeg && !png && !gif) || file.size() > 32 << 20) throw Refuse("the cover is not a supported PNG, JPEG or GIF image");
    auto* data = reinterpret_cast<const uint8_t*>(file.data());
    int w = 0, h = 0, channels = 0;
    std::optional<platform::Locked> lock;
    if (gif) lock.emplace(gifLock);
    if (!stbi_info_from_memory(data, int(file.size()), &w, &h, &channels) || w < 1 || h < 1 || std::max(w, h) > 4096)
        throw Refuse("the cover image is damaged or larger than 4096 pixels");
    std::unique_ptr<uint8_t, void (*)(void*)> pixels(stbi_load_from_memory(data, int(file.size()), &w, &h, &channels, 3), stbi_image_free);
    lock.reset();
    if (!pixels) throw Refuse("the cover image is damaged");
    int turn = 1;
    try {
        if (jpeg) turn = orientation(file);
    } catch (const Refuse&) {  // Damaged camera data does not matter.
    }
    Image out;
    bool swap = turn >= 5;
    out.width = swap ? h : w, out.height = swap ? w : h;
    out.rgb.resize(size_t(w) * size_t(h) * 3);
    for (int y = 0; y < out.height; ++y)
        for (int x = 0; x < out.width; ++x) {
            int sx = swap ? y : x, sy = swap ? x : y;
            if (turn == 2 || turn == 3 || turn == 7 || turn == 8) sx = w - 1 - sx;
            if (turn == 3 || turn == 4 || turn == 6 || turn == 7) sy = h - 1 - sy;
            std::copy_n(pixels.get() + (size_t(sy) * size_t(w) + size_t(sx)) * 3, 3, &out.rgb[(size_t(y) * size_t(out.width) + size_t(x)) * 3]);
        }
    return out;
}

Image squareImage(const Image& in, int size) {
    int side = std::min(in.width, in.height), left = (in.width - side) / 2, top = (in.height - side) / 2;
    // One set of Lanczos weights serves both directions, because source and target are square.
    double scale = double(side) / size, reach = 3 * std::max(1.0, scale);
    struct Span {
        int from;
        std::vector<float> weights;
    };
    std::vector<Span> spans;
    for (int i = 0; i < size; ++i) {
        double centre = (i + 0.5) * scale;
        int from = std::max(0, int(centre - reach + 0.5)), to = std::min(side, int(centre + reach + 0.5));
        Span span{from, {}};
        float sum = 0;
        for (int s = from; s < to; ++s) {
            double x = (s + 0.5 - centre) / std::max(1.0, scale), a = M_PI * x;
            float weight = std::fabs(x) >= 3 ? 0 : x == 0 ? 1 : float(3 * std::sin(a) * std::sin(a / 3) / (a * a));
            span.weights.push_back(weight), sum += weight;
        }
        for (float& weight : span.weights) weight /= sum;
        spans.push_back(std::move(span));
    }
    std::vector<float> rows(size_t(size) * size_t(side) * 3);
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < size; ++x)
            for (int c = 0; c < 3; ++c) {
                const uint8_t* source = &in.rgb[(size_t(y + top) * size_t(in.width) + size_t(left + spans[size_t(x)].from)) * 3 + size_t(c)];
                float sum = 0;
                for (float weight : spans[size_t(x)].weights) sum += weight * *source, source += 3;
                rows[(size_t(y) * size_t(size) + size_t(x)) * 3 + size_t(c)] = sum;
            }
    Image out{size, size, std::vector<uint8_t>(size_t(size) * size_t(size) * 3)};
    std::vector<float> line(size_t(size) * 3);
    for (int y = 0; y < size; ++y) {
        std::fill(line.begin(), line.end(), 0.f);
        const float* source = &rows[size_t(spans[size_t(y)].from) * size_t(size) * 3];
        for (float weight : spans[size_t(y)].weights) {
            for (size_t i = 0; i < line.size(); ++i) line[i] += weight * source[i];
            source += line.size();
        }
        for (size_t i = 0; i < line.size(); ++i) out.rgb[size_t(y) * line.size() + i] = uint8_t(std::clamp(line[i] + 0.5f, 0.f, 255.f));
    }
    return out;
}

Bytes encodePng(const Image& image) {
    size_t size = 0;
    void* png = tdefl_write_image_to_png_file_in_memory_ex(image.rgb.data(), image.width, image.height, 3, &size, 6, MZ_FALSE);
    if (!png) throw std::bad_alloc();
    Bytes out(static_cast<char*>(png), size);
    mz_free(png);
    return out;
}

Texture decodePicture(std::string_view file) {
    std::optional<platform::Locked> lock;
    if (startsWith(file, "GIF8")) lock.emplace(gifLock);
    auto* data = reinterpret_cast<const uint8_t*>(file.data());
    int w = 0, h = 0, channels = 0;
    if (file.size() > 64 << 20 || !stbi_info_from_memory(data, int(file.size()), &w, &h, &channels) || w < 1 || h < 1 || std::max(w, h) > 8192)
        throw Refuse("not a PNG or JPEG picture");
    std::unique_ptr<uint8_t, void (*)(void*)> pixels(stbi_load_from_memory(data, int(file.size()), &w, &h, &channels, 4), stbi_image_free);
    if (!pixels) throw Refuse("a damaged picture");
    return {w, h, {pixels.get(), pixels.get() + size_t(w) * size_t(h) * 4}};
}

Texture fitPicture(const Texture& in, int width, int height) {
    if (width == in.width && height == in.height) return in;
    struct Span {
        int from;
        std::vector<float> weights;
    };
    auto spans = [](int source, int size) {  // Cubic, and wider when shrinking.
        std::vector<Span> out;
        double scale = double(source) / size, wide = std::max(1.0, scale);
        for (int i = 0; i < size; ++i) {
            double centre = (i + 0.5) * scale;
            int from = std::max(0, int(centre - 2 * wide + 0.5)), to = std::min(source, int(centre + 2 * wide + 0.5));
            Span span{from, {}};
            float sum = 0;
            for (int s = from; s < to; ++s) {
                double x = std::fabs((s + 0.5 - centre) / wide);
                float weight = float(x < 1 ? (1.5 * x - 2.5) * x * x + 1 : x < 2 ? ((-0.5 * x + 2.5) * x - 4) * x + 2 : 0);
                span.weights.push_back(weight), sum += weight;
            }
            for (float& weight : span.weights) weight /= sum;
            out.push_back(std::move(span));
        }
        return out;
    };
    std::vector<Span> across = spans(in.width, width), down = spans(in.height, height);
    std::vector<float> rows(size_t(width) * size_t(in.height) * 4), line(size_t(in.width) * 4);
    for (int y = 0; y < in.height; ++y) {
        const uint8_t* source = &in.rgba[size_t(y) * line.size()];
        for (size_t i = 0; i < line.size(); i += 4) {
            float a = source[i + 3];
            for (size_t c = 0; c < 3; ++c) line[i + c] = source[i + c] * a / 255;
            line[i + 3] = a;
        }
        float* out = &rows[size_t(y) * size_t(width) * 4];
        for (const Span& span : across) {
            const float* from = &line[size_t(span.from) * 4];
            for (float w : span.weights) {
                for (int c = 0; c < 4; ++c) out[c] += w * from[c];
                from += 4;
            }
            out += 4;
        }
    }
    Texture out{width, height, std::vector<uint8_t>(size_t(width) * size_t(height) * 4)};
    std::vector<float> sum(size_t(width) * 4);
    for (int y = 0; y < height; ++y) {
        std::fill(sum.begin(), sum.end(), 0.f);
        const float* from = &rows[size_t(down[size_t(y)].from) * sum.size()];
        for (float w : down[size_t(y)].weights) {
            for (size_t i = 0; i < sum.size(); ++i) sum[i] += w * from[i];
            from += sum.size();
        }
        uint8_t* to = &out.rgba[size_t(y) * sum.size()];
        for (size_t i = 0; i < sum.size(); i += 4) {
            float a = std::clamp(sum[i + 3], 0.f, 255.f);
            for (size_t c = 0; c < 3; ++c) to[i + c] = a < 0.5f ? 0 : uint8_t(std::clamp(sum[i + c] * 255 / a + 0.5f, 0.f, 255.f));
            to[i + 3] = uint8_t(a + 0.5f);
        }
    }
    return out;
}

Texture shrinkPicture(Texture in, int most) {
    int large = std::max(in.width, in.height);
    if (large <= most) return in;
    auto side = [&](int n) { return std::max(1, int(double(n) * most / large + 0.5)); };
    return fitPicture(in, side(in.width), side(in.height));
}

Bytes encodePng(const Texture& picture) {
    size_t size = 0;
    void* png = tdefl_write_image_to_png_file_in_memory_ex(picture.rgba.data(), picture.width, picture.height, 4, &size, 6, MZ_FALSE);
    if (!png) throw std::bad_alloc();
    Bytes out(static_cast<char*>(png), size);
    mz_free(png);
    return out;
}

}  // namespace orb
