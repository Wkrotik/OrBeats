#include "loaders.h"

#include "mods.h"

namespace orb {

bool Loaders::ask(Kit& kit, const Loader& loader, std::function<void(bool)> busy, std::function<void()> proceed) {
    if (without.count(loader.capability) || provided(loader.capability)) return false;
    kit.dialog = Dialog{loader.name + " is not installed", {loader.missing}, {}, {"Install it and continue", "Continue without it", "Cancel"}, [this, &kit, loader, busy, proceed](int choice) {
                            if (choice == 1) without.insert(loader.capability), proceed();
                            if (choice) return;
                            busy(true);
                            kit.worker.run(
                                [&kit, loader, busy, proceed](Http& http) {
                                    installProviders(http, {loader.capability});
                                    kit.worker.post([busy, proceed] { busy(false), proceed(); });
                                },
                                [&kit, loader, busy](const std::string& why) {
                                    busy(false);
                                    if (!why.empty()) kit.message(loader.name + " can't be installed", sentence(why));
                                });
                        }, true};
    return true;
}

}  // namespace orb
