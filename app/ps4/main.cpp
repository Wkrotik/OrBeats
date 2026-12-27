// The PS4 app: screen, controller and system keyboard around ui/app.cpp.
#include <cstddef>

#include <orbis/CommonDialog.h>
#include <orbis/ImeDialog.h>
#include <orbis/Pad.h>
#include <orbis/SystemService.h>
#include <orbis/UserService.h>
#include <orbis/VideoOut.h>

#include <algorithm>
#include <cstring>

#include "aim.h"
#include "app.h"
#include "cursor.h"
#include "platform.h"
#include "system.h"

using namespace orb;
using namespace orb::ps4;
using platform::log;

namespace {

// Stops the app with a readable message instead of a crash report.
[[noreturn]] void giveUp(const std::string& why) {
    log("stopped: " + why);
    static OrbisNotificationRequest note;
    memset(&note, 0, sizeof note);
    note.targetId = -1;
    strncpy(note.message, ("OrBeats: " + why).c_str(), sizeof note.message - 1);
    sceKernelSendNotificationRequest(0, &note, sizeof note, 0);
    sceKernelUsleep(6'000'000);
    try {
        Module system("libSceSystemService", ORBIS_SYSMODULE_INTERNAL_SYSTEM_SERVICE);
        decltype(&::sceSystemServiceLoadExec) leave;
        system.bind("sceSystemServiceLoadExec", leave);
        leave("exit", nullptr);
    } catch (const std::exception&) {
    }
    for (;;) sceKernelUsleep(1'000'000);
}

void check(int code, const char* what) {
    if (code < 0) throw Refuse(format("The PS4 could not %s (error 0x%08x).", what, unsigned(code)));
}

class Screen {
public:
    Screen() {
        ORB_LOOKUP(library, sceVideoOutOpen);
        ORB_LOOKUP(library, sceVideoOutSetBufferAttribute);
        ORB_LOOKUP(library, sceVideoOutRegisterBuffers);
        ORB_LOOKUP(library, sceVideoOutSetFlipRate);
        ORB_LOOKUP(library, sceVideoOutSubmitFlip);
        ORB_LOOKUP(library, sceVideoOutGetFlipStatus);
        check(video = sceVideoOutOpen(255, 0, 0, nullptr), "open the screen");
        constexpr size_t ALIGN = 2 << 20, SIZE = (size_t(Canvas::W) * Canvas::H * 4 + ALIGN - 1) / ALIGN * ALIGN;
        off_t at = 0;
        void* memory = nullptr;
        check(sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), SIZE * 2, ALIGN, 3, &at), "get memory for the screen");
        check(sceKernelMapDirectMemory(&memory, SIZE * 2, 0x33, 0, at, ALIGN), "get memory for the screen");
        buffers[0] = memory, buffers[1] = static_cast<char*>(memory) + SIZE;
        memset(memory, 0, SIZE * 2);
        OrbisVideoOutBufferAttribute attribute;
        memset(&attribute, 0, sizeof attribute);
        sceVideoOutSetBufferAttribute(&attribute, 0x80000000, 1, 0, Canvas::W, Canvas::H, Canvas::W);
        check(sceVideoOutRegisterBuffers(video, 0, buffers, 2, &attribute), "set up the screen");
        check(sceVideoOutSetFlipRate(video, 0), "set up the screen");
    }
    void show(const uint32_t* pixels) {  // Returns when the picture is on screen.
        memcpy(buffers[next], pixels, size_t(Canvas::W) * Canvas::H * 4);
        check(sceVideoOutSubmitFlip(video, next, 1, ++sequence), "update the screen");
        for (int i = 0; i < 2000; ++i) {
            OrbisVideoOutFlipStatus status;
            memset(&status, 0, sizeof status);
            check(sceVideoOutGetFlipStatus(video, &status), "update the screen");
            if (int64_t(status.flipArg) >= sequence) break;
            sceKernelUsleep(500);
        }
        next ^= 1;
    }

private:
    Module library{"libSceVideoOut", ORBIS_SYSMODULE_INTERNAL_VIDEO_OUT};
    ORB_BIND(library, sceVideoOutOpen);
    ORB_BIND(library, sceVideoOutSetBufferAttribute);
    ORB_BIND(library, sceVideoOutRegisterBuffers);
    ORB_BIND(library, sceVideoOutSetFlipRate);
    ORB_BIND(library, sceVideoOutSubmitFlip);
    ORB_BIND(library, sceVideoOutGetFlipStatus);
    int video = -1, next = 0;
    int64_t sequence = 0;
    void* buffers[2] = {};
};

class Controller {
public:
    int32_t user = -1;
    Controller() {
        decltype(&::sceUserServiceInitialize) start;
        decltype(&::sceUserServiceGetInitialUser) initialUser;
        users.bind("sceUserServiceInitialize", start), users.bind("sceUserServiceGetInitialUser", initialUser);
        start(nullptr);  // Reports an error when it is already running.
        check(initialUser(&user), "find the active player");
        decltype(&::scePadInit) startPads;
        decltype(&::scePadOpen) open;
        pads.bind("scePadInit", startPads), pads.bind("scePadOpen", open), pads.bind("scePadReadState", scePadReadState);
        check(startPads(), "use the controller");
        check(pad = open(user, 0, 0, nullptr), "use the controller");
    }
    uint32_t held() const {
        OrbisPadData data;
        memset(&data, 0, sizeof data);
        if (scePadReadState(pad, &data) < 0 || !data.connected) return 0;
        static const std::pair<uint32_t, uint32_t> MAP[] = {
            {ORBIS_PAD_BUTTON_UP, UP},         {ORBIS_PAD_BUTTON_DOWN, DOWN},     {ORBIS_PAD_BUTTON_LEFT, LEFT},         {ORBIS_PAD_BUTTON_RIGHT, RIGHT}, {ORBIS_PAD_BUTTON_CROSS, CROSS},
            {ORBIS_PAD_BUTTON_CIRCLE, CIRCLE}, {ORBIS_PAD_BUTTON_SQUARE, SQUARE}, {ORBIS_PAD_BUTTON_TRIANGLE, TRIANGLE}, {ORBIS_PAD_BUTTON_L1, L1},       {ORBIS_PAD_BUTTON_R1, R1},
            {ORBIS_PAD_BUTTON_L2, L2},         {ORBIS_PAD_BUTTON_R2, R2}, {ORBIS_PAD_BUTTON_OPTIONS, OPTIONS}};
        if (data.buttons & 0x80000000u) return 0;  // The system menu has the controller.
        uint32_t out = 0;
        for (auto [theirs, ours] : MAP)
            if (data.buttons & theirs) out |= ours;
        int x = data.leftStick.x - 128, y = data.leftStick.y - 128;
        if (std::max(std::abs(x), std::abs(y)) > 80) out |= std::abs(x) > std::abs(y) ? (x < 0 ? LEFT : RIGHT) : (y < 0 ? UP : DOWN);
        return out;
    }

private:
    Module users{"libSceUserService", ORBIS_SYSMODULE_INTERNAL_USER_SERVICE}, pads{"libScePad", ORBIS_SYSMODULE_INTERNAL_PAD};
    ORB_BIND(pads, scePadReadState);
    int pad = -1;
};

// PS Move, one or two. Optional: without them, or if the system refuses, the normal controller does everything.
class MoveControllers {
public:
    explicit MoveControllers(int32_t player) : user(player) {
        try {
            Module move("libSceMove", ORBIS_SYSMODULE_MOVE, true);
            move.bind("sceMoveInit", start), move.bind("sceMoveOpen", open), move.bind("sceMoveReadStateLatest", read);
            int code = start();
            log(format("move: 0x%08x", unsigned(code)));
            available = code >= 0;
        } catch (const Refuse& e) {
            log(e.what());
        }
    }
    Pointer pointer;     // Of the hand that was used last.
    bool click = false;  // Its trigger was just pulled.
    uint32_t held(double seconds) {
        uint32_t out = 0;
        click = false;
        for (int i = 0; available && i < 2; ++i) {
            Hand& hand = hands[i];
            if (hand.handle < 0) {
                if ((hand.wait -= seconds) > 0) continue;
                hand.wait = 3;
                int code = open(user, 0, i);
                if (code != hand.handle) log(format("move %d: 0x%08x", i + 1, unsigned(code)));
                hand.handle = code;
                if (code < 0) continue;
            }
            Data data;
            memset(&data, 0, sizeof data);
            if (read(hand.handle, &data) != 0) continue;  // 1: not connected.
            static const std::pair<uint32_t, uint32_t> MAP[] = {{0x40, CROSS}, {0x20, CIRCLE}, {0x80, SQUARE}, {0x10, TRIANGLE}, {0x01, L1}, {0x08, R1}};
            for (auto [theirs, ours] : MAP)
                if (data.buttons & theirs) out |= ours;
            const uint32_t fresh = data.buttons & ~hand.before;
            hand.before = data.buttons;
            if (fresh & MOVE) hand.aim.centre();
            hand.aim.turn(data.accel, data.gyro, seconds);
            if (fresh) pointer.on = true, pointer.hand = i;  // Any of its buttons makes it the one that points.
            if (pointer.hand == i) {
                pointer.x = hand.aim.x, pointer.y = hand.aim.y;
                click |= fresh & TRIGGER;
            }
            if (fresh & MOVE && notes++ < 20)
                log(format("move %d: accel %.2f %.2f %.2f, gyro %.2f %.2f %.2f", i + 1, double(data.accel[0]), double(data.accel[1]), double(data.accel[2]),
                           double(data.gyro[0]), double(data.gyro[1]), double(data.gyro[2])));
        }
        return out;
    }

private:
    enum : uint32_t { TRIGGER = 0x02, MOVE = 0x04 };
    struct Data {
        float accel[3], gyro[3];
        uint16_t buttons, trigger;
        uint8_t rest[100];  // Extension port, time and temperature, with room to spare.
    };
    struct Hand {
        int handle = -1;
        double wait = 0;
        uint32_t before = 0;
        Aim aim;
    };
    int (*start)() = nullptr;
    int (*open)(int32_t user, int32_t type, int32_t index) = nullptr;
    int (*read)(int32_t handle, Data* data) = nullptr;
    int32_t user;
    bool available = false;
    int notes = 0;
    Hand hands[2];
};

// The PS4's own on-screen keyboard.
class SystemKeyboard {
public:
    SystemKeyboard() {
        try {
            Module common("libSceCommonDialog", ORBIS_SYSMODULE_INTERNAL_COMMON_DIALOG);
            decltype(&::sceCommonDialogInitialize) start;
            common.bind("sceCommonDialogInitialize", start);
            log(format("system dialogs: 0x%08x", unsigned(start())));
            Module ime("libSceImeDialog", ORBIS_SYSMODULE_IME_DIALOG, true);
            ime.bind("sceImeDialogInit", sceImeDialogInit), ime.bind("sceImeDialogGetStatus", sceImeDialogGetStatus);
            ime.bind("sceImeDialogGetResult", sceImeDialogGetResult), ime.bind("sceImeDialogTerm", sceImeDialogTerm);
        } catch (const Refuse& e) {
            problem = e.what();
            log(problem);
        }
    }
    bool isOpen() const { return open; }
    void show(int32_t user, const Kit::Keyboard& request) {
        if (!problem.empty()) throw Refuse(problem);
        memset(text, 0, sizeof text), memset(title, 0, sizeof title);
        toUtf16(request.text, text, LIMIT), toUtf16(request.title, title, 63);
        OrbisImeDialogSetting setting;
        memset(&setting, 0, sizeof setting);
        setting.userId = uint32_t(user);
        setting.maxTextLength = LIMIT;
        setting.inputTextBuffer = reinterpret_cast<wchar_t*>(text);  // The system uses 16-bit characters here.
        setting.title = reinterpret_cast<wchar_t*>(title);
        setting.enterLabel = ORBIS_BUTTON_LABEL_SEARCH;
        setting.posx = Canvas::W / 2, setting.posy = Canvas::H / 2;
        setting.horizontalAlignment = ORBIS_H_CENTER, setting.verticalAlignment = ORBIS_V_CENTER;
        int code = sceImeDialogInit(&setting, nullptr);
        log(format("keyboard: 0x%08x", unsigned(code)));
        check(code, "open its keyboard");
        open = true;
    }
    // True when the player is done; `out` stays empty when they cancelled.
    bool finished(std::optional<std::string>& out) {
        if (sceImeDialogGetStatus() == ORBIS_DIALOG_STATUS_RUNNING) return false;
        OrbisDialogResult result;
        memset(&result, 0, sizeof result);
        sceImeDialogGetResult(&result);
        if (result.endstatus == ORBIS_DIALOG_OK) out = fromUtf16(text);
        sceImeDialogTerm();
        open = false;
        return true;
    }

private:
    static constexpr int LIMIT = 100;
    uint16_t text[LIMIT + 1], title[64];
    bool open = false;
    std::string problem;
    decltype(&::sceImeDialogInit) sceImeDialogInit = nullptr;
    decltype(&::sceImeDialogGetStatus) sceImeDialogGetStatus = nullptr;
    decltype(&::sceImeDialogGetResult) sceImeDialogGetResult = nullptr;
    decltype(&::sceImeDialogTerm) sceImeDialogTerm = nullptr;

    static void toUtf16(const std::string& in, uint16_t* out, int limit) {
        for (size_t at = 0; at < in.size() && limit > 0;) {
            uint8_t first = uint8_t(in[at]);
            int extra = first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : first >= 0xC0 ? 1 : 0;
            uint32_t c = extra ? first & (0x3Fu >> extra) : first;
            for (++at; extra-- && at < in.size(); ++at) c = c << 6 | (uint8_t(in[at]) & 0x3F);
            if (c < 0x10000) *out++ = uint16_t(c), --limit;
            else if (limit > 1) *out++ = uint16_t(0xD7C0 + (c >> 10)), *out++ = uint16_t(0xDC00 | (c & 0x3FF)), limit -= 2;
            else break;
        }
    }
    static std::string fromUtf16(const uint16_t* in) {
        std::string out;
        while (uint32_t c = *in++) {
            if (c >= 0xD800 && c < 0xDC00 && *in >= 0xDC00 && *in < 0xE000) c = 0x10000 + ((c - 0xD800) << 10) + (*in++ - 0xDC00u);
            if (c < 0x80) out += char(c);
            else if (c < 0x800) out += char(0xC0 | c >> 6), out += char(0x80 | (c & 0x3F));
            else if (c < 0x10000) out += char(0xE0 | c >> 12), out += char(0x80 | (c >> 6 & 0x3F)), out += char(0x80 | (c & 0x3F));
            else out += char(0xF0 | c >> 18), out += char(0x80 | (c >> 12 & 0x3F)), out += char(0x80 | (c >> 6 & 0x3F)), out += char(0x80 | (c & 0x3F));
        }
        return out;
    }
};

[[noreturn]] void run() {
    bool data = openData();
    if (data) startLog();
    Screen screen;
    {
        auto file = platform::readFile(platform::resource("splash.png"), 8 << 20);
        if (!file) throw Refuse("The app is damaged. Install it again.");
        Picture splash = toPicture(decodeImage(*file));
        if (splash.width != Canvas::W || splash.height != Canvas::H) throw Refuse("The app is damaged. Install it again.");
        screen.show(splash.pixels.data());
    }
    Module system("libSceSystemService", ORBIS_SYSMODULE_INTERNAL_SYSTEM_SERVICE);
    decltype(&::sceSystemServiceHideSplashScreen) hideSplash;
    system.bind("sceSystemServiceHideSplashScreen", hideSplash);
    log(format("start picture: 0x%08x", unsigned(hideSplash())));
    if (!data) throw Refuse("The app cannot open the PS4's data folder. Start GoldHEN, then open the app again.");

    Controller controller;
    setPlayer(controller.user);
    MoveControllers moves(controller.user);
    SystemKeyboard keyboard;
    App app;
    Canvas canvas;
    Cursor cursor;
    log("ready");
    uint64_t before = sceKernelGetProcessTime();
    for (;;) {
        uint64_t now = sceKernelGetProcessTime();
        double seconds = std::min(double(now - before) / 1e6, 0.1);
        before = now;
        uint32_t pad = controller.held(), move = moves.held(seconds);
        if (pad) moves.pointer.on = false;
        if (pad || move || moves.click) app.useMove(!pad);
        app.point(moves.pointer, moves.click && !app.keyboard());
        app.update(app.keyboard() ? 0 : pad | move, seconds);
        if (app.keyboard()) {
            std::optional<std::string> text;
            try {
                if (!keyboard.isOpen()) keyboard.show(controller.user, *app.keyboard());
                else if (keyboard.finished(text)) app.typed(text);
            } catch (const Refuse& e) {
                app.typed(std::nullopt);
                app.message("The keyboard did not open", e.what());
            }
        }
        // The system draws its keyboard over our picture, so that needs a steady stream of frames.
        if (app.draw(canvas) || keyboard.isOpen() || cursor.moved(moves.pointer)) {
            cursor.draw(canvas, moves.pointer);
            screen.show(canvas.pixels.data());
            cursor.erase(canvas);
        } else {
            sceKernelUsleep(12'000);
        }
    }
}

}  // namespace

int main() {
    try {
        run();
    } catch (const std::bad_alloc&) {
        giveUp("The PS4 ran out of memory.");
    } catch (const std::exception& e) {
        giveUp(e.what());
    }
}
