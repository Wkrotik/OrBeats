// Cover images: decode PNG/JPEG, crop to a square, resize, write PNG.
#pragma once
#include "util.h"

namespace orb {

struct Image {
    int width = 0, height = 0;
    std::vector<uint8_t> rgb;  // Three bytes per pixel.
    bool empty() const { return rgb.empty(); }
};
Image decodeImage(std::string_view file);         // Applies the camera rotation of JPEG files. Throws Refuse.
Image squareImage(const Image& image, int size);  // Centre crop and smooth resize.
Bytes encodePng(const Image& image);

}  // namespace orb
