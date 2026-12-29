// Models: sabers, stages, characters and notes from BeatMods, and the ones on this PS4.
#pragma once
#include "loaders.h"
#include "batch.h"
#include "models.h"
#include "selection.h"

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
    enum class Step { None, Downloading, Converting, Batch };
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
    };

    std::vector<BarItem> bar();
    void openKind(int next);
    void startSearch(Finder& f);
    void loadMore(Finder& f, int which);
    const OwnModel* installed(const std::string& id) const;
    std::vector<const OwnModel*> shelf() const;  // Of the open kind.
    Selection::Cards cards() const;
    std::vector<Action> actions();
    void withLoader(std::function<void()> proceed);  // Asks first when no mod shows this kind.
    Loaders loaders;
    void install(const ModelCard& card);
    void convert(const OwnModel& model);
    void finish(const std::string& file);
    void useSelected();  // Installs, converts or removes them.
    void runAll(std::vector<std::string> titles, size_t makers, BatchSteps steps);
    void installAll(const std::vector<ModelCard>& models);
    void convertAll(const std::vector<OwnModel>& models);
    void removeAll(const std::vector<OwnModel>& models);
    void failed(const std::string& title, const std::string& error);
    void remove(const OwnModel& model);
    void drawDetail(Canvas& c);

    int kind = SABER;
    bool browsing = true;
    Bar top;
    Finder finders[MODEL_KINDS];
    Grid shelves[MODEL_KINDS];
    Selection selection;
    std::vector<OwnModel> own;
    std::optional<Detail> detail;
    int focus = 0;
    Step step = Step::None;
    Batch batch;
};

}  // namespace orb
