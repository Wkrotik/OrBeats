#include "models_page.h"

#include <algorithm>
#include <set>

#include "pictures.h"
#include "platform.h"

namespace orb {

using namespace look;

static const char *const KINDS[] = {"Sabers", "Stages", "Characters", "Notes"}, *const ONE[] = {"saber", "stage", "character", "note model"};
static_assert(std::size(KINDS) == MODEL_KINDS && std::size(ONE) == MODEL_KINDS);

// Unity's effects that the plugin can't show, by the tags that people give their models.
static std::string knownGaps(const ModelCard& card) {
    static const std::pair<const char*, const char*> GAPS[] = {{"DynamicBones", "swinging parts"}, {"Cloth", "swinging cloth"},
                                                               {"Sounds", "sounds"}, {"Reactive", "effects that follow the music"}, {"AudioLink", "effects that follow the music"}};
    std::vector<std::string> out;
    for (auto [tag, words] : GAPS)
        if (contains(card.tags, std::string(tag)) && !contains(out, std::string(words))) out.push_back(words);
    return join(out, ", ");
}

// ---- Moving around -----------------------------------------------------------------------------

void ModelsPage::reload() {
    own = loadModels();
    chosen = loadChosenModels();
    if (detail && detail->card) {
        const OwnModel* mine = installed(detail->card->id);
        detail->mine = mine ? std::optional(*mine) : std::nullopt;
    }
    kit.dirty = true;
}
void ModelsPage::opened() {
    reload();
    if (!finders[kind].number) startSearch(finders[kind]);
}
void ModelsPage::left() { detail.reset(), top.active = false; }
void ModelsPage::openKind(int next) {
    kind = next;
    if (browsing && !finders[kind].number) startSearch(finders[kind]);
}
const OwnModel* ModelsPage::installed(const std::string& id) const {
    for (const OwnModel& model : own)
        if (!id.empty() && model.id == id) return &model;
    return nullptr;
}
std::vector<const OwnModel*> ModelsPage::shelf() const {
    std::vector<const OwnModel*> out;
    for (const OwnModel& model : own)
        if (model.kind == kind) out.push_back(&model);
    return out;
}

std::vector<BarItem> ModelsPage::views() {
    if (detail) return {};
    return bar();
}
std::vector<BarItem> ModelsPage::bar() {
    std::vector<BarItem> out{{"Browse", [this] { browsing = true, openKind(kind); }, browsing}, {"Installed", [this] { browsing = false; }, !browsing}};
    out.push_back({KINDS[kind], [this] {
                       std::vector<Action> rows;
                       for (int i = 0; i < MODEL_KINDS; ++i) rows.push_back({KINDS[i], [this, i] { openKind(i); }});
                       kit.menu("Show", rows, kind);
                   }, false, SQUARE});
    if (!browsing) return out;
    Finder& f = finders[kind];
    out.push_back({f.text.empty() ? format("Search %ss by name", ONE[kind]) : f.text, [this, &f] {
                       kit.keyboard = Kit::Keyboard{"Search BeatMods", f.text, [this, &f](const std::string& typed) {
                                                        if (trim(typed) != f.text) f.text = trim(typed), startSearch(f);
                                                    }};
                   }, false, TRIANGLE, 640, f.text.empty()});
    return out;
}

void ModelsPage::update(double seconds) {
    Finder& f = finders[kind];
    if (browsing && f.error.empty() && f.grid.focus + 3 * COLUMNS >= int(f.found.size())) loadMore(f, kind);
    (browsing ? f.grid : shelves[kind]).update(kit, seconds);
    if (step != Step::None || (browsing && f.loading)) kit.dirty = true;  // Spinners turn.
}

void ModelsPage::press(uint32_t button) {
    if (step != Step::None) {
        if (button == CIRCLE && step == Step::Downloading) kit.worker.cancel = true;
        return;
    }
    if (detail) {
        const auto all = actions();
        if (button == CIRCLE) detail.reset();
        else if (button == LEFT) focus = std::max(0, focus - 1);
        else if (button == RIGHT) focus = std::min(int(all.size()) - 1, focus + 1);
        else if (button == CROSS) all[size_t(std::clamp(focus, 0, int(all.size()) - 1))].run();
        return;
    }
    Finder& f = finders[kind];
    const auto mine = shelf();
    Grid& grid = browsing ? f.grid : shelves[kind];
    const int count = int(browsing ? f.found.size() : mine.size());
    grid.focus = std::clamp(grid.focus, 0, std::max(0, count - 1));
    if (top.press(button, bar(), grid.focus < COLUMNS, !count)) return;
    if (button == CROSS && browsing && !count && !f.error.empty()) return startSearch(f);
    if (button == CROSS && count) {
        focus = 0;
        if (browsing) {
            const ModelCard& card = f.found[size_t(grid.focus)];
            const OwnModel* have = installed(card.id);
            detail = Detail{card, have ? std::optional(*have) : std::nullopt};
        } else {
            detail = Detail{std::nullopt, *mine[size_t(grid.focus)]};
        }
    } else if (button == CIRCLE && browsing && !f.text.empty()) {
        f.text.clear(), startSearch(f);
    } else {
        grid.move(button, count);
    }
    if (!f.error.empty() && button == DOWN) f.error.clear();
}

// ---- Work --------------------------------------------------------------------------------------

void ModelsPage::startSearch(Finder& f) {
    f.found.clear(), f.nextPage = 0, f.loading = f.ended = false, f.error.clear(), f.grid = {};
    ++f.number;
    loadMore(f, int(&f - finders));
}
void ModelsPage::loadMore(Finder& f, int which) {
    if (f.loading || f.ended) return;
    f.loading = true;
    const int number = f.number;
    kit.worker.run(
        [this, &f, which, number, text = f.text, page = f.nextPage](Http& http) {
            if (number != f.number) return;
            bool last = false;
            auto part = searchModels(http, which, text, page, last);
            kit.worker.post([&f, number, page, last, part = std::move(part)] {
                if (number != f.number) return;
                std::set<std::string> known;
                for (const ModelCard& card : f.found) known.insert(card.id);
                for (const ModelCard& card : part)
                    if (known.insert(card.id).second) f.found.push_back(card);
                f.nextPage = page + 1, f.ended = last, f.loading = false;
            });
        },
        [&f, number](const std::string& error) {
            if (number == f.number) f.loading = false, f.error = error.empty() ? "The search was stopped." : error;
        });
}

std::vector<Action> ModelsPage::actions() {
    std::vector<Action> out;
    if (detail->mine) {
        const OwnModel mine = *detail->mine;
        if (!mine.original.empty()) out.push_back({"Convert for the PS4", [this, mine] { convert(mine); }, true});
        else if (chosen.of(mine.kind) == mine.file) out.push_back({"Stop using it", [this, mine] { use(mine, false); }});
        else out.push_back({"Use in Beat Saber", [this, mine] { use(mine, true); }, true});
        out.push_back({"Remove", [this, mine] { remove(mine); }});
    } else {
        out.push_back({"Install", [this, card = *detail->card] { install(card); }, true});
    }
    out.push_back({"Back", [this] { detail.reset(); }});
    return out;
}

void ModelsPage::use(const OwnModel& model, bool on) {
    try {
        ChosenModels changed = loadChosenModels();
        changed.of(model.kind) = on ? model.file : "";
        saveChosenModels(changed);
        chosen = changed;
    } catch (const Refuse& e) {
        return kit.message("The choice could not be saved", sentence(e.what()));
    }
    if (on && !kit.settings.customModels) kit.flip(&Settings::customModels);  // Nobody chooses a model to not see it.
}

void ModelsPage::finish(const std::string& file) {
    step = Step::None, focus = 0;
    reload();
    for (const OwnModel& model : own)
        if (model.kind == kind && model.file == file && model.original.empty() && detail) detail->mine = model, detail->justInstalled = true;
}
void ModelsPage::failed(const std::string& title, const std::string& error) {
    step = Step::None;
    reload();
    if (!error.empty()) kit.message(title, sentence(error));
}

void ModelsPage::install(const ModelCard& card) {
    step = Step::Downloading;
    kit.worker.run(
        [this, card](Http& http) {
            const Bytes file = downloadModel(http, card, [this](size_t done, size_t total) { kit.worker.done = done, kit.worker.total = total; });
            Bytes picture;
            try {
                if (!card.pictureUrl.empty()) picture = fetchPicture(http, card.pictureUrl);
            } catch (const Refuse&) {  // The model works without it.
            }
            kit.worker.post([this] { step = Step::Converting; });
            const ModelFile made = convertModel(card.fileUrl.substr(card.fileUrl.find_last_of('/') + 1), file);
            const std::string name = installModel(card, made, picture);
            kit.worker.post([this, name] { finish(name); });
        },
        [this](const std::string& error) { failed("This model can't be installed", error); });
}
void ModelsPage::convert(const OwnModel& model) {
    step = Step::Converting;
    kit.worker.run(
        [this, model](Http&) {
            const std::string name = convertOwnModel(model);
            kit.worker.post([this, name] { finish(name); });
        },
        [this](const std::string& error) { failed("This model can't be converted", error); });
}

void ModelsPage::remove(const OwnModel& model) {
    kit.dialog = Dialog{format("Remove this %s?", ONE[model.kind]), {"“" + model.name + "” will be deleted from this PS4, which frees " + megabytes(model.bytes) + "." + (model.id.empty() ? " You copied it here yourself, so OrBeats can't get it back." : " You can install it again later.")},
                        {}, {"Remove", "Cancel"}, [this, model](int choice) {
                            if (choice) return;
                            try {
                                removeModel(model);
                            } catch (const Refuse& e) {
                                kit.message("Nothing was removed", sentence(e.what()));
                            }
                            const bool card = detail && detail->card;
                            reload();
                            if (!card) detail.reset();
                            else detail->justInstalled = false;
                            focus = 0;
                        }, true};
}

// ---- Drawing -----------------------------------------------------------------------------------

void ModelsPage::draw(Canvas& c) {
    if (detail) return drawDetail(c);
    Finder& f = finders[kind];
    const auto mine = shelf();
    Grid& grid = browsing ? f.grid : shelves[kind];
    const std::string& inUse = chosen.of(kind);
    std::vector<GridCard> list;
    if (browsing)
        for (const ModelCard& card : f.found) {
            list.emplace_back();
            if (!grid.onScreen(list.size() - 1)) continue;
            const OwnModel* have = installed(card.id);
            list.back() = {card.name, card.author, card.pictureUrl, !have ? "" : inUse == have->file ? "In use" : "Installed", Fit::Unknown, {}};
        }
    else
        for (const OwnModel* model : mine) {
            list.emplace_back();
            if (!grid.onScreen(list.size() - 1)) continue;
            list.back() = {model->name, model->author.empty() ? megabytes(model->bytes) : model->author, model->picture, !model->original.empty() ? "Not converted" : inUse == model->file ? "In use" : "", Fit::Unknown, {}};
        }
    top.draw(kit, c, bar(), "");
    if (!list.empty()) grid.draw(kit, c, list, !top.active);
    else if (!browsing) kit.empty(c, format("No %ss yet", ONE[kind]), "Find some under Browse. What you install shows up here and on the Mods page in Beat Saber.");
    else if (!f.error.empty()) kit.empty(c, "BeatMods can't be reached", f.error);
    else if (f.loading || !f.ended) kit.spinner(c, Canvas::W / 2, 580, 30);
    else kit.empty(c, "Nothing found", "Try another word, or a part of the name.");
    Hints hints{{CROSS, browsing && list.empty() && !f.error.empty() ? "Try again" : "Open"}, {SQUARE, "Model type"}};
    if (browsing) hints.push_back({TRIANGLE, "Search"});
    if (browsing && !f.text.empty()) hints.push_back({CIRCLE, "Clear search"});
    kit.hints(c, hints);
    if (browsing && f.loading && !list.empty()) kit.spinner(c, Canvas::W - MARGIN - 14, 1026, 13);
}

void ModelsPage::drawDetail(Canvas& c) {
    const Detail& d = *detail;
    const int kind_ = d.mine ? d.mine->kind : d.card->kind;
    const std::string name = d.card ? d.card->name : d.mine->name, author = d.card ? d.card->author : d.mine->author;
    kit.cover(c, d.card ? d.card->pictureUrl : d.mine->picture, MARGIN, 190, 480);
    const int x = MARGIN + 480 + 64, width = Canvas::W - MARGIN - x;
    int y = 236;
    for (const std::string& line : Canvas::wrap(kit.bold, 56, name, width, 2)) c.text(kit.bold, 56, x, y, line, INK, width), y += 66;
    if (!author.empty()) c.text(kit.medium, 34, x, y, "By " + author, INK, width), y += 46;
    std::string facts = std::string(1, char(toupper(ONE[kind_][0]))) + (ONE[kind_] + 1);
    if (const size_t bytes = d.mine ? d.mine->bytes : d.card->bytes) facts += " · " + megabytes(bytes);
    c.text(kit.medium, 28, x, y, facts, MUTED, width), y += 48;
    if (d.card)
        for (const std::string& line : Canvas::wrap(kit.medium, 27, d.card->description, width, 4)) c.text(kit.medium, 27, x, y, line, MUTED), y += 38;
    y = std::max(y + 20, 520);
    if (step != Step::None) {
        const size_t done = kit.worker.done, total = kit.worker.total;
        const bool loading = step == Step::Downloading;
        kit.spinner(c, float(x + 26), float(y + 34), 22);
        c.text(kit.bold, 32, x + 74, y + 45, loading ? "Downloading" + (total ? " " + megabytes(done) + " of " + megabytes(total) : "") : "Converting for the PS4", INK);
        if (loading && total) kit.progress(c, {x, y + 92, 820, 12}, double(done) / double(total));
        return kit.hints(c, loading ? Hints{{CIRCLE, "Cancel"}} : Hints{});
    }
    kit.buttons(c, x, y, actions(), focus);
    y += 130;
    auto note = [&](const std::string& text, Color color) {
        for (const std::string& line : Canvas::wrap(kit.medium, 28, text, width)) c.text(kit.medium, 28, x, y, line, color), y += 40;
        y += 10;
    };
    if (d.mine && !d.mine->original.empty()) note("You copied this file here. The PS4 needs it converted first. Your file stays as it is.", MUTED);
    else if (d.mine && chosen.of(kind_) == d.mine->file) note("In use. You can also change it on the Mods page in Beat Saber.", GREEN);
    else if (d.mine) note(d.justInstalled ? "Installed. Use it now, or choose it later on the Mods page in Beat Saber." : "Installed.", GREEN);
    if (d.mine && !d.mine->missing.empty()) note("Not shown on the PS4: " + join(d.mine->missing, ", ") + ".", MUTED);
    if (const std::string gaps = d.card && !d.mine ? knownGaps(*d.card) : ""; !gaps.empty()) note("It will look a little different: the PS4 can't show its " + gaps + ".", AMBER);
    kit.hints(c, {{CROSS, "Select"}, {CIRCLE, "Back"}});
}

}  // namespace orb
