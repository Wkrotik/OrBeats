// Pictures from the network: as little of the file as is needed, and a copy on the PS4 for the next time.
#pragma once
#include "http.h"
#include "image.h"

namespace orb {

// The file, or for an animated GIF only its first picture: those files can have 10 MB and more.
Bytes fetchPicture(Http& http, const std::string& address);
std::optional<Bytes> firstGifPicture(std::string_view start);  // Nothing when `start` ends too early. Throws Refuse for a damaged one.

// Ready pictures, by their address and size. The oldest ones make room for new ones. Any thread may call these.
std::optional<Image> keptPicture(const std::string& address, int size);
void keepPicture(const std::string& address, int size, const Image& image);

}  // namespace orb
