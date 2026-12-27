#include "models.h"

#include <algorithm>
#include <set>

#include "image.h"
#include "library.h"
#include "chosen_models.h"
#include "platform.h"

namespace orb {

using namespace platform;

static const std::string FOLDERS[] = {ORB_SABERS, ORB_STAGES, ORB_CHARACTERS, ORB_NOTES};
static_assert(std::size(FOLDERS) == MODEL_KINDS);
static constexpr size_t LONGEST = 60, MOST = 500;  // The plugin takes 63 bytes and 512 files.

std::string modelFileName(const std::string& name) {
    std::string out;
    for (char c : name) {
        if (uint8_t(c) < 32 || c == 127) continue;
        out += strchr("/\\:*?\"<>|", c) ? ' ' : c;
    }
    while (!out.empty() && (out[0] == '.' || out[0] == ' ')) out.erase(0, 1);
    while (out.size() > LONGEST) out = clip(out, codepoints(out) - 1);
    out = trim(out);
    return out.empty() ? "Model" : out;
}
static std::string pathOf(int kind, const std::string& file, const char* ending) { return FOLDERS[kind] + "/" + file + ending; }

std::vector<OwnModel> loadModels() {
    std::vector<OwnModel> out;
    std::set<std::pair<int, std::string>> converted;
    std::vector<std::pair<int, std::string>> originals;
    for (int kind = 0; kind < MODEL_KINDS; ++kind)
        for (const std::string& name : listFolder(FOLDERS[kind])) {
            if (name[0] == '.') continue;
            if (isModel(name)) originals.push_back({kind, name});
            if (!endsWith(name, ".bsm")) continue;
            OwnModel model;
            model.kind = kind, model.file = name.substr(0, name.size() - 4), model.name = model.file;
            try {
                const auto start = readStart(FOLDERS[kind] + "/" + name, 4096, model.bytes);
                if (!start) continue;
                const ModelInfo info = readModel(*start);
                if (!info.name.empty()) model.name = info.name;
                model.author = info.author;
                if (auto raw = readFile(pathOf(kind, model.file, ".info"), 65536)) {
                    const Value more = parseJson(*raw);
                    model.id = more.textOr("id", ""), model.name = more.textOr("name", model.name), model.author = more.textOr("author", model.author);
                    for (const Value& what : more.get("missing", EMPTY_LIST).items()) model.missing.push_back(what.str());
                }
            } catch (const Refuse& e) {  // The game leaves a damaged file out. Here it can be removed.
                platform::log(name + ": " + e.what());
            }
            if (exists(pathOf(kind, model.file, ".png"))) model.picture = pathOf(kind, model.file, ".png");
            converted.emplace(kind, model.file);
            out.push_back(std::move(model));
        }
    for (const auto& [kind, name] : originals) {
        OwnModel model;
        model.kind = kind, model.name = name.substr(0, name.find_last_of('.')), model.file = modelFileName(model.name), model.original = FOLDERS[kind] + "/" + name;
        if (converted.count({kind, model.file})) continue;
        readStart(model.original, 1, model.bytes);
        out.push_back(std::move(model));
    }
    std::sort(out.begin(), out.end(), [](const OwnModel& a, const OwnModel& b) {
        const std::string x = lower(a.name), y = lower(b.name);
        return x != y ? x < y : a.file < b.file;
    });
    return out;
}

static void store(int kind, const std::string& file, const ModelFile& made, const Value& facts, const Bytes& picture) {
    for (const char* folder : {ORB_HOME, ORB_HOME "/models"}) makeFolder(folder);
    if (!makeFolder(FOLDERS[kind])) throw Refuse("The PS4 could not create the folder " + FOLDERS[kind] + ".");
    const std::string info = pathOf(kind, file, ".info"), png = pathOf(kind, file, ".png");
    try {
        replaceFile(info, writeJson(facts));
        if (picture.empty()) removeFile(png);
        else replaceFile(png, picture);
        replaceFile(pathOf(kind, file, ".bsm"), made.data);  // Last: this is what the game looks for.
    } catch (...) {
        if (!exists(pathOf(kind, file, ".bsm"))) removeFile(info), removeFile(png);
        throw;
    }
}
static Value factsOf(const std::string& id, const std::string& name, const std::string& author, const std::vector<std::string>& missing) {
    return Object{{"id", id}, {"name", name}, {"author", author}, {"missing", Array(missing.begin(), missing.end())}};
}

std::string installModel(const ModelCard& card, const ModelFile& made, const Bytes& picture) {
    std::string file;
    size_t same = 0;
    std::set<std::string> taken;
    for (const OwnModel& own : loadModels()) {
        if (own.kind != made.kind || !own.original.empty()) continue;
        if (own.id == card.id) file = own.file;  // Again: in its place.
        taken.insert(lower(own.file)), ++same;
    }
    if (file.empty()) {
        if (same >= MOST) throw Refuse(format("There is room for %zu of these. Remove one first.", MOST));
        file = modelFileName(card.name);
        for (int n = 2; taken.count(lower(file)); ++n) {
            const std::string end = format(" %d", n);
            std::string start = modelFileName(card.name);
            while (start.size() + end.size() > LONGEST) start = clip(start, codepoints(start) - 1);
            file = start + end;
        }
    }
    Bytes png;
    try {
        if (!picture.empty()) png = encodePng(squareImage(decodeImage(picture), 512));
    } catch (const Refuse& e) {  // It is only a picture.
        platform::log("no picture for " + card.name + ": " + e.what());
    }
    store(made.kind, file, made, factsOf(card.id, card.name, card.author, made.missing), png);
    return file;
}

std::string convertOwnModel(const OwnModel& model) {
    auto original = readFile(model.original, 400'000'000);
    if (!original) throw Refuse("The file is gone.");
    const ModelFile made = convertModel(model.original.substr(model.original.find_last_of('/') + 1), *original);
    if (made.kind != model.kind) throw Refuse("Move this file to " + FOLDERS[made.kind] + " before converting it.");
    // Several originals can have the same base name (or the same first 60 bytes).
    if (exists(pathOf(made.kind, model.file, ".bsm"))) throw Refuse("a converted model with this name already exists");
    store(made.kind, model.file, made, factsOf("", made.name.empty() ? model.name : made.name, made.author, made.missing), "");
    return model.file;
}

void removeModel(const OwnModel& model) {
    if (!model.original.empty()) {
        if (!removeFile(model.original)) throw Refuse("The PS4 could not delete " + model.original + ".");
        return;
    }
    if (!removeFile(pathOf(model.kind, model.file, ".bsm"))) throw Refuse("The PS4 could not delete " + model.file + ".");
    for (const char* ending : {".info", ".png"}) removeFile(pathOf(model.kind, model.file, ending));
    forgetModel(model.kind, model.file);
}

}  // namespace orb
