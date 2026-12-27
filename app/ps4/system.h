// System libraries of the PS4: loaded and looked up at run time, so a missing one gives an error instead of a crash.
#pragma once
#include <orbis/Sysmodule.h>
#include <orbis/libkernel.h>

#include "json.h"

namespace orb::ps4 {

class Module {
public:
    Module(const char* name, uint32_t internalId, bool isPublic = false);  // Throws Refuse with the error code.
    template <class F>
    void bind(const char* symbol, F& function) const {
        function = reinterpret_cast<F>(find(symbol));
    }

private:
    void* find(const char* symbol) const;
    const char* name;
    int32_t handle = -1;
};
#define ORB_BIND(module, function) decltype(&::function) function = nullptr
#define ORB_LOOKUP(module, function) (module).bind(#function, function)

void startLog();
bool openData();    // Makes sure that /data can be written.
void setPlayer(int id);  // The profile that started the app.
void startNetwork();  // Called with the first connection.

}  // namespace orb::ps4
