#include "beatmods.h"

#include <mbedtls/md5.h>

namespace orb {

static const std::string SITE = "https://beatmods.com/";
static const char* const TYPES[] = {"saber_saber", "platform_plat", "avatar_avatar", "note_bloq"};
static_assert(std::size(TYPES) == MODEL_KINDS);
static constexpr size_t LARGEST = 150'000'000;  // The largest one there had 94 MB at the end of 2026.

static std::string md5(std::string_view data) {
    unsigned char hash[16];
    if (mbedtls_md5(reinterpret_cast<const unsigned char*>(data.data()), data.size(), hash)) throw Refuse("The download could not be checked.");
    std::string out;
    for (unsigned char byte : hash) out += format("%02x", byte);
    return out;
}
static std::string address(const std::string& text) {  // The site's addresses have spaces and other letters in them as they are.
    if (!startsWith(text, SITE)) return "";
    std::string out = SITE;
    for (char c : text.substr(SITE.size())) {
        if (isalnum(uint8_t(c)) || strchr("/._~-", c)) out += c;
        else out += format("%%%02X", unsigned(uint8_t(c)));
    }
    return out;
}
static std::string plain(const std::string& text) {  // One line without control characters.
    std::string out;
    for (char c : withoutTags(text))
        if (uint8_t(c) > 32 && c != 127) out += c;
        else if (!out.empty() && out.back() != ' ') out += ' ';
    return trim(out);
}

std::vector<ModelCard> parseModels(const Value& reply) {
    std::vector<ModelCard> out;
    for (const Value& row : reply.at("assets").items()) {
        try {
            ModelCard card;
            const std::string type = row.textOr("type", "");
            for (card.kind = 0; card.kind < MODEL_KINDS && type != TYPES[card.kind];) ++card.kind;
            for (const Value& tag : row.get("tags", EMPTY_LIST).items()) card.tags.push_back(tag.str());
            if (card.kind == MODEL_KINDS || contains(card.tags, std::string("NSFW")) || row.textOr("status", "verified") != "verified") continue;
            card.id = std::to_string(row.at("id").whole());
            card.name = plain(row.at("name").str()), card.description = plain(row.textOr("description", ""));
            if (startsWith(card.description, "This asset was imported from the old ModelSaber")) card.description.clear();
            card.author = plain(row.at("uploader").textOr("displayName", row.at("uploader").textOr("username", "")));
            card.fileUrl = address(row.at("downloadUrl").str()), card.md5 = lower(row.at("fileHash").str());
            card.bytes = size_t(std::max<int64_t>(0, row.at("fileSize").whole()));
            for (const Value& url : row.get("iconUrls", EMPTY_LIST).items()) {
                const std::string name = lower(url.str());
                for (const char* end : {".png", ".jpg", ".jpeg", ".gif"})
                    if (card.pictureUrl.empty() && endsWith(name, end)) card.pictureUrl = address(url.str());
            }
            if (!card.fileUrl.empty() && isModel(card.fileUrl) && !card.name.empty()) out.push_back(std::move(card));
        } catch (const Refuse&) {  // One entry that looks different does not hide the others.
        }
    }
    return out;
}

std::vector<ModelCard> searchModels(Http& http, int kind, const std::string& text, int page, bool& last) {
    if (kind < 0 || kind >= MODEL_KINDS) throw Refuse("Unknown kind of model.");
    std::string url = SITE + format("api/v3/assets?type=%s&page=%d&limit=%d", TYPES[kind], page + 1, MODELS_ON_A_PAGE);
    if (!text.empty()) url += "&name=" + urlEncode(text);
    const Value reply = parseJson(http.get(url, 8'000'000));
    last = reply.at("total").whole() <= int64_t(page + 1) * MODELS_ON_A_PAGE || reply.at("assets").items().empty();
    return parseModels(reply);
}

Bytes downloadModel(Http& http, const ModelCard& card, const Http::Progress& progress) {
    Bytes file = http.get(card.fileUrl, LARGEST, progress);
    if (md5(file) != card.md5) throw Refuse("The download was damaged on the way. Try again.");
    return file;
}

}  // namespace orb
