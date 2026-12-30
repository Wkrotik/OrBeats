#include "app.h"

#include "game_files.h"
#include "mods.h"

namespace orb {

using namespace look;

App::App()
    : logo(toPicture(decodeImage(asset("header.png")))), kit(worker, quiet), upkeep(kit), first(kit, upkeep), maps(kit), models(kit), mods(kit), settings(kit, upkeep),
      sections{{"Maps", &maps}, {"Models", &models}, {"Mods", &mods}, {"Settings", &settings}} {
    upkeep.done = [this](bool fresh) {
        for (Section& s : sections) s.page->reload();
        worker.run([](Http&) { updateGame(); }, {});
        if (!ready()) return;
        openSection(0);
        if (!fresh || (provided("songs") && provided("playlists") && provided("settings"))) return;
        kit.dialog = Dialog{"OrBeats is ready", {"By itself it changes nothing in Beat Saber: everything else is a mod, and you decide which ones you want. Recommended to start with:"},
                            {"SongCore: adds the songs you install, in a tab of their own.", "PlaylistManager: shows your playlists there, and changes them.", "Mod Settings: a page next to the main menu for the options of your mods."},
                            {"Install all three", "Choose mods myself", "Not now"}, [this](int choice) {
                                if (choice == 1) openSection(2);
                                if (choice) return;
                                worker.run(
                                    [this](Http& http) {
                                        installProviders(http, {"songs", "playlists", "settings"});
                                        worker.post([this] {
                                            mods.reload();
                                            kit.message("You're all set", "Pick a map and install it, then start Beat Saber. If your songs or the Mods page are missing there, turn on plugins in GoldHEN's settings.", false);
                                        });
                                    },
                                    [this](const std::string& why) { if (!why.empty()) kit.message("The mods can't be installed", sentence(why) + " You can try again under Mods."); });
                            }};
    };
    upkeep.removed = [this] {
        for (Section& s : sections) s.page->left(), s.page->reload();
    };
    upkeep.show = [this] { openSection(int(std::size(sections)) - 1); };
    upkeep.start();
    maps.start();
    if (ready()) worker.run([](Http&) { updateGame(); }, {});  // The first start after an update of the app.
}

bool App::working(bool pictures) { return worker.busy() || quiet.busy() || (pictures && (kit.covers.loading() || page().loading())); }

void App::update(uint32_t held, double seconds) {
    kit.now += seconds;
    uint32_t fresh = held & ~before;
    before = held;
    if (fresh & ARROWS) repeatAt = kit.now + 0.38;
    else if (held & ARROWS && kit.now >= repeatAt) fresh |= held & ARROWS, repeatAt = kit.now + 0.085;
    for (uint32_t bit = 1; bit <= OPTIONS; bit <<= 1)
        if (fresh & bit) press(bit), kit.dirty = true;
    kit.dirty |= worker.collect();
    kit.dirty |= quiet.collect();
    if (upkeep.hasNews() && ready() && kit.now > 1 && !kit.dialog && !kit.keyboard && !page().holds()) upkeep.tellNews();
    kit.scrollDialog(seconds);
    page().update(seconds);
    kit.dirty |= kit.covers.changed();
}

void App::press(uint32_t button) {
    if (kit.dialog) return kit.pressDialog(button);
    if (kit.keyboard) return;
    if (!ready() || page().holds()) return page().press(button);
    if (button == L1) return openSection(section - 1);
    if (button == R1) return openSection(section + 1);
    if (button == L2 || button == R2) return openView(button == L2 ? -1 : 1);
    page().press(button);
}
void App::openSection(int next) {
    if (next < 0 || next >= int(std::size(sections))) return;
    if (next != section) page().left();
    section = next;
    page().opened();
}

void App::openView(int step) {
    const auto views = page().views();
    for (int i = 0; i < int(views.size()) && !views[size_t(i)].key; ++i) {
        if (!views[size_t(i)].on) continue;
        const int to = i + step;
        if (to >= 0 && to < int(views.size()) && !views[size_t(to)].key) views[size_t(to)].run();
        return;
    }
}

void App::point(const Pointer& pointer, bool click) {
    kit.dirty |= pointer.on != kit.pointer.on;
    kit.pointer = pointer;
    if (!pointer.on || kit.keyboard) return;
    kit.aim();
    const Spot* there = click ? kit.pointedAt() : nullptr;
    if (!there) return;
    const Spot spot = *there;
    kit.spots.clear();  // What they point to may be gone after this.
    kit.dirty = true;
    if (spot.run) spot.run();
    else press(spot.press);
}

void App::typed(const std::optional<std::string>& text) {
    const auto open = std::move(kit.keyboard);
    kit.keyboard.reset();
    before = ~0u;  // The button that closed the keyboard must not press anything here.
    kit.dirty = true;
    if (open && text && open->use) open->use(*text);
}

bool App::draw(Canvas& c) {
    if (!kit.dirty) return false;
    kit.dirty = false;
    c.clip = {0, 0, Canvas::W, Canvas::H};
    c.fill(c.clip, BACKGROUND);
    kit.spots.clear(), kit.bar = nullptr;
    drawHeader(c);
    page().draw(c);
    if (kit.dialog) kit.drawDialog(c);
    kit.covers.endFrame();
    return true;
}

void App::drawHeader(Canvas& c) {
    c.picture(logo, MARGIN, 60);
    if (!ready()) return;
    int x = 470;
    x += kit.key(c, L1, x, 88) + 34;
    for (int i = 0; i < int(std::size(sections)); ++i) {
        const bool here = i == section;
        const int width = c.text(here ? kit.bold : kit.medium, 34, x, 100, sections[i].name, here ? INK : MUTED);
        if (here) c.fill({x, 118, width, 5}, BLUE, 2);
        if (sections[i].page->attention()) c.ring(float(x + width + 14), 78, 6, 0, AMBER);
        kit.spots.push_back({{x - 20, 60, width + 40, 70}, 0, [this, i] { if (!page().holds()) openSection(i); }});
        x += width + 52;
    }
    kit.key(c, R1, x - 14, 88);
    const std::string right = page().status();
    c.text(kit.medium, 28, Canvas::W - MARGIN - Canvas::measure(kit.medium, 28, right), 98, right, MUTED);
}

}  // namespace orb
