// Sabers, stages and characters on BeatMods: searching and downloading them.
#pragma once
#include "http.h"
#include "model.h"

namespace orb {

struct ModelCard {
    std::string id, name, author, description, pictureUrl, fileUrl, md5;
    int kind = SABER;
    size_t bytes = 0;
    std::vector<std::string> tags;
};
inline constexpr int MODELS_ON_A_PAGE = 60;
std::vector<ModelCard> searchModels(Http& http, int kind, const std::string& text, int page, bool& last);  // Newest first. Without models for adults.
std::vector<ModelCard> parseModels(const Value& reply);
Bytes downloadModel(Http& http, const ModelCard& card, const Http::Progress& progress);  // Checked against its hash.

}  // namespace orb
