// Models: sabers, stages, characters and notes from BeatMods, and the ones on this PS4.
#pragma once
#include "kit.h"
#include "chosen_models.h"
#include "models.h"

namespace orb {

class ModelsPage : public Page {
public:
    explicit ModelsPage(Kit& kit) : Page(kit) {}
    void press(uint32_t button) override;
    void draw(Canvas& c) override;
    void update(double seconds) override;
    void opened() override;
    void left() override;
    void reload() override;
    std::vector<BarItem> views() override;
    bool holds() const override { return step != Step::None; }
    std::string status() const override { return plural(own.size(), "model"); }

private:
    enum class Step { None, Downloading, Converting };
    struct Finder {  // A search on BeatMods, one for each kind.
        std::string text;
        std::vector<ModelCard> found;
        int nextPage = 0;
        bool loading = false, ended = false;
        std::string error;
        std::atomic<int> number{0};
        Grid grid;
    };
    struct Detail {  // The open page of a model: from BeatMods, on this PS4, or both.
        std::optional<ModelCard> card;
        std::optional<OwnModel> mine;
        bool justInstalled = false;
    };

    std::vector<BarItem> bar();
    void openKind(int next);
    void startSearch(Finder& f);
    void loadMore(Finder& f, int which);
    const OwnModel* installed(const std::string& id) const;
    std::vector<const OwnModel*> shelf() const;  // Of the open kind.
    std::vector<Action> actions();
    void use(const OwnModel& model, bool on);
    void install(const ModelCard& card);
    void convert(const OwnModel& model);
    void finish(const std::string& file);
    void failed(const std::string& title, const std::string& error);
    void remove(const OwnModel& model);
    void drawDetail(Canvas& c);

    int kind = SABER;
    bool browsing = true;
    Bar top;
    Finder finders[MODEL_KINDS];
    Grid shelves[MODEL_KINDS];
    std::vector<OwnModel> own;
    ChosenModels chosen;
    std::optional<Detail> detail;
    int focus = 0;
    Step step = Step::None;
};

}  // namespace orb
