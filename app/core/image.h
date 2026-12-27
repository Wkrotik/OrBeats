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

struct Texture {  // With transparency, for models.
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;
};
Texture decodePicture(std::string_view file);
Texture fitPicture(const Texture& in, int width, int height);  // Smooth, and clear pixels do not bleed into the others.
Texture shrinkPicture(Texture in, int most);                   // Until both sides are at most this.
Bytes encodePng(const Texture& picture);

}  // namespace orb
