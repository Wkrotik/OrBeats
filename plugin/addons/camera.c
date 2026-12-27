// Camera: a second view for the TV, smooth first person or anywhere on the stage, while the headset stays as it is.
// Port of https://github.com/kinsi55/CS_BeatSaber_Camera2, Copyright (c) 2021 Kinsi, MIT licence. Reads its camera files.
// The game already has a smooth camera in every scene, switched off. This mod switches it on, moves it, and gives it the TV.
// SPDX-License-Identifier: GPL-3.0-only
#define ADDON "CAMERA"
#include "base.h"
#include "camera.h"

#define FOLDER ORB_CAMERA
#define CHOICE ORB_CHOSEN "/camera.txt"
enum { MENU, SONG };

#define METHODS(X) \
    X(name, "UnityEngine.Object", "get_name", 0) \
    X(enable, "UnityEngine.Behaviour", "set_enabled", 1) \
    X(transform, "UnityEngine.Component", "get_transform", 0) \
    X(place, "UnityEngine.Transform", "SetPositionAndRotation", 2) \
    X(head_pos, "MainCamera", "get_position", 0) \
    X(head_rot, "MainCamera", "get_rotation", 0) \
    X(init, "SmoothCamera", "Init", 6) \
    X(delta, "UnityEngine.Time", "get_deltaTime", 0) \
    X(fov, "UnityEngine.Camera", "set_fieldOfView", 1) \
    X(mask, "UnityEngine.Camera", "get_cullingMask", 0) \
    X(set_mask, "UnityEngine.Camera", "set_cullingMask", 1) \
    X(msaa, "UnityEngine.Camera", "set_allowMSAA", 1) \
    X(target, "UnityEngine.Camera", "set_targetTexture", 1) \
    X(new_picture, "UnityEngine.RenderTexture", "GetTemporary", 4) \
    X(is_made, "UnityEngine.RenderTexture", "IsCreated", 0) \
    X(texture, "UnityEngine.UI.RawImage", "set_texture", 1) \
    X(clone, "UnityEngine.Object", "Internal_CloneSingleWithParent", 3)
#define X(id, cls, name, argc) static BsMethod *m_##id;
METHODS(X)
#undef X
#define FIELDS(X) \
    X(smooth, "SmoothCameraController", "_smoothCamera") \
    X(camera, "SmoothCamera", "_camera") \
    X(main, "SmoothCamera", "_mainCamera") \
    X(song_time, "AudioTimeSyncController", "_songTime")
#define X(id, cls, name) static int f_##id;
FIELDS(X)
#undef X

static struct cam_config g_config[2];
static struct cam_script g_script[2];
static bool g_on[2], g_has_script[2];
static struct bs_pick g_pick[2] = {  // the camera file for each; none: the TV shows the headset
    { .folder = FOLDER, .ending = ".json", .none = ORB_HEADSET }, { .folder = FOLDER, .ending = ".json", .none = ORB_HEADSET },
};
static void *g_self, *g_song;       // the camera of the last frame; the clock of the last song started
static int g_scene;
static float g_time;
static struct cam_pose g_smooth;
static struct cam_pose g_tv = { .rot = { 0, 0, 0, 1 }, .fov = 60 };  // where the camera of the menu is now
enum { BODY = 1 << 3 | 1 << 10 };   // custom characters: the face is on layer 3 and the rest on 10

static void (*o_start)(void *, const BsMethod *);
static void (*o_late)(void *, const BsMethod *);
static void (*o_song)(void *, float, const BsMethod *);

// ---------------------------------------------------------------- files

// Read at every song start, so an edited file works without restarting the game.
static void load(int scene) {
    static struct json_reader reader;
    static char text[256 * 1024];
    char path[160];
    g_on[scene] = g_has_script[scene] = false;
    if (!g_pick[scene].now[0]) return;
    snprintf(path, sizeof(path), FOLDER "/%s.json", g_pick[scene].now);
    if (!bs_read_text(path, text, sizeof(text))) { bs_log("%s: cannot be read", path); return; }
    struct cam_config *c = &g_config[scene];
    const char *why = cam_load(c, &reader, text);
    if (why) { bs_log("%s: %s", path, why); return; }
    g_on[scene] = true;
    bs_log("%s: %s person, FOV %d", path, c->third ? "third" : "first", (int)c->fov);
    if (!c->third || !c->nscripts || (scene == MENU && !c->script_in_menu)) return;
    char file[160];
    snprintf(file, sizeof(file), FOLDER "/MovementScripts/%s.json", c->script[sceKernelGetProcessTime() % c->nscripts]);
    why = bs_read_text(file, text, sizeof(text)) ? cam_script_load(&g_script[scene], &reader, text) : "cannot be read";
    if (why) bs_log("%s: %s", file, why); else g_has_script[scene] = true;
}

// ---------------------------------------------------------------- the TV

// The engine makes a picture for the TV alone only when a build setting is on while it starts. Beat Saber has it off, and
// then every later call quietly does nothing. With it on, the engine also opens the second screen while VR starts, and VR
// fails if the PS4 refuses. So that part is held back, and tv() opens it later, where a refusal is harmless.
static uint8_t *g_open_at_start;

void camera_early_end(void) { *g_open_at_start = 0; }  // the engine has set its own start values by now

bool camera_early(int game) {
    // Internal_SetSocialScreenEnabled of this version of the engine: the address of the value is taken from its code.
    static const uint8_t code[] = { 0x85, 0xFF, 0x0F, 0x95, 0xC0, 0x45, 0x31, 0xF6, 0x38, 0x05 };
    enum { AT = 0x5F89A7 };
    OrbisKernelModule handles[256];
    OrbisKernelModuleInfo engine = { .size = sizeof(engine) };
    size_t count = 0;
    int *setting = NULL;
    int32_t distance;
    if (sceKernelDlsym(game, "g_SocialScreenEnabled", (void **)&setting) != 0 || !setting) { bs_log("the TV setting is not in this game"); return false; }
    if (sceKernelGetModuleList(handles, 256, &count) != 0 || !count || sceKernelGetModuleInfo(handles[0], &engine) != 0) { bs_log("the engine was not found"); return false; }
    const uint8_t *at = (const uint8_t *)engine.segmentInfo[0].address + AT;
    if (engine.segmentInfo[0].size < AT + 64 || memcmp(at, code, sizeof(code))) { bs_log("the engine looks different, the TV stays as it is"); return false; }
    memcpy(&distance, at + sizeof(code), 4);
    g_open_at_start = (uint8_t *)at + sizeof(code) + 4 + distance;
    bs_log("TV setting %d -> 1, %d ms after the start", *setting, (int)(sceKernelGetProcessTime() / 1000));
    *setting = 1;
    return true;
}

// The TV either mirrors the headset, or shows the cameras that belong to no eye. Looked up by name: a missing call gives NULL.
static void tv(bool own_view, int fps) {
#define VR "UnityEngine.PS4.VR.PlayStationVRSettings::"
    void (*show)(bool) = il2cpp_resolve_icall("UnityEngine.XR.XRSettings::set_showDeviceView(System.Boolean)");
    void (*mode)(int) = il2cpp_resolve_icall(VR "Internal_SetSocialScreenMode(UnityEngine.PS4.VR.PlayStationVRSocialScreenMode)");
    int (*get_mode)(void) = il2cpp_resolve_icall(VR "Internal_GetSocialScreenMode()");
    bool (*enabled)(void) = il2cpp_resolve_icall(VR "Internal_GetSocialScreenEnabled()");
    int (*enable)(bool) = il2cpp_resolve_icall(VR "Internal_SetSocialScreenEnabled(System.Boolean)");
    void (*rate)(int) = il2cpp_resolve_icall(VR "set_socialScreenOutputMode(UnityEngine.PS4.VR.PlayStationVRSocialScreenOutputMode)");
    if (!show || !mode) { bs_log("this game cannot give the TV its own view"); return; }
    int was = get_mode ? get_mode() : -1, was_on = enabled ? enabled() : -1, error = 0;
    if (own_view && fps > 0 && rate) rate(fps <= 30 ? 0 : 2);  // 30 Hz, or 60 Hz that may fall back to 30; read when opened
    if (own_view && was_on == 0 && enable) error = enable(true);
    own_view = own_view && !error && enabled && enabled();
    mode(own_view);
    show(!own_view);
    bs_log("TV %s: mode %d -> %d, output %d -> %d, error %#x", own_view ? "own view" : "mirror", was, get_mode ? get_mode() : -1, was_on, enabled ? enabled() : -1, error);
}

// ---------------------------------------------------------------- the camera

// Every menu scene calls its headset camera MenuMainCamera.
static int scene_of(void *smooth) {
    void *s = BS_CODE(m_name, void *, void *)(BS_FIELD(void *, smooth, f_main), m_name);
    return s && BS_FIELD(int, s, 0x10) > 0 && BS_FIELD(uint16_t, s, 0x14 + 2) == 'e' ? MENU : SONG;  // MEnu... or MAin...: the second letter tells
}

// Gives a camera of the game the picked file, or switches it off.
static void apply(void *smooth, int scene) {
    load(scene);
    g_self = NULL;
    if (!g_on[scene]) tv(false, 0);
    BS_CODE(m_enable, void, void *, bool)(smooth, g_on[scene], m_enable);
    if (!g_on[scene]) return;
    const struct cam_config *c = &g_config[scene];
    void *camera = BS_FIELD(void *, smooth, f_camera);
    const struct vec zero = { 0, 0, 0 };
    BS_CODE(m_init, void, void *, float, float, float, bool, struct vec, struct vec)(smooth, c->fov, 1, 1, false, zero, zero, m_init);
    int mask = BS_CODE(m_mask, int, void *)(camera, m_mask);
    mask = c->third ? mask | BODY : mask & ~BODY;  // from the player's own eyes they would be in the way
    BS_CODE(m_set_mask, void, void *, int)(camera, (int)((unsigned)mask & ~c->hide & c->keep), m_set_mask);
    BS_CODE(m_msaa, void, void *, bool)(camera, !c->no_msaa, m_msaa);
}

static void *g_menu;  // the camera of the menu, to show a new pick at once

// ---- The small screen on the Mods page: a copy of the menu's TV camera that draws into a picture. It hangs under the image,
// so it costs nothing while the page is not open. Two pictures take turns: the camera may see the page itself.

static void *g_screen, *g_image, *g_picture[2];

static void screen_fill(void *image) {
    static uint32_t handle[2];
    if ((bs_alive(g_screen) && g_image == image) || !bs_alive(g_menu)) return;
    for (int i = 0; i < 2 && !g_picture[i]; i++) {
        // A format without alpha: the game keeps glow strength there, mostly 0, and the menu would draw that as see-through.
        enum { RGB111110_FLOAT = 22 };
        void *p = ((void *(*)(int, int, int, int, const BsMethod *))*(void *const *)m_new_picture)(640, 360, 24, RGB111110_FLOAT, m_new_picture);
        if (!p) { bs_log("the small screen has no picture"); return; }
        il2cpp_gchandle_new(p, false);
        g_picture[i] = p;
    }
    void *under = BS_CODE(m_transform, void *, void *)(image, m_transform);
    void *smooth = BS_CODE(m_clone, void *, void *, void *, bool)(g_menu, under, false, m_clone);  // copies its whole object
    if (!smooth) { bs_log("the small screen has no camera"); return; }
    for (int i = 0; i < 2; i++) if (handle[i]) il2cpp_gchandle_free(handle[i]);
    handle[0] = il2cpp_gchandle_new(smooth, false);
    handle[1] = il2cpp_gchandle_new(image, false);
    g_screen = smooth;
    g_image = image;
    BS_CODE(m_target, void, void *, void *)(BS_FIELD(void *, smooth, f_camera), g_picture[0], m_target);  // never the TV
    BS_CODE(m_enable, void, void *, bool)(smooth, true, m_enable);
    bs_log("small screen made");
}

static void screen_frame(void) {
    static unsigned frame;
    void *camera = BS_FIELD(void *, g_screen, f_camera), *main = BS_FIELD(void *, g_screen, f_main);
    bool draw = ++frame % 2 && bs_alive(g_menu) && bs_alive(main);  // every second frame is enough for a small picture
    BS_CODE(m_enable, void, void *, bool)(camera, draw, m_enable);
    if (!draw) return;
    struct cam_pose at = g_tv;
    int mask = BS_CODE(m_mask, int, void *)(BS_FIELD(void *, g_menu, f_camera), m_mask);
    if (!g_on[MENU]) {  // the TV shows the headset
        at = (struct cam_pose){ BS_CODE(m_head_pos, struct vec, void *)(main, m_head_pos), BS_CODE(m_head_rot, struct quat, void *)(main, m_head_rot), 80 };
        mask &= ~BODY;
    }
    BS_CODE(m_set_mask, void, void *, int)(camera, mask, m_set_mask);
    BS_CODE(m_place, void, void *, struct vec, struct quat)(BS_CODE(m_transform, void *, void *)(g_screen, m_transform), at.pos, at.rot, m_place);
    BS_CODE(m_fov, void, void *, float)(camera, at.fov, m_fov);
    if (frame == 121) bs_log("small screen: picture made %d %d, at %.1f %.1f %.1f, objects %#x", BS_CODE(m_is_made, bool, void *)(g_picture[0], m_is_made),
                             BS_CODE(m_is_made, bool, void *)(g_picture[1], m_is_made), at.pos.x, at.pos.y, at.pos.z, mask);
    int next = frame / 2 % 2;
    BS_CODE(m_texture, void, void *, void *)(g_image, g_picture[!next], m_texture);
    BS_CODE(m_target, void, void *, void *)(camera, g_picture[next], m_target);
}

static void hk_start(void *self, const BsMethod *method) {
    static uint32_t handle;
    void *smooth = BS_FIELD(void *, self, f_smooth);
    if (smooth && smooth == g_screen) return;
    if (!smooth || !BS_FIELD(void *, smooth, f_main) || !BS_FIELD(void *, smooth, f_camera)) { o_start(self, method); return; }
    int scene = scene_of(smooth);
    if (scene == MENU) {
        if (handle) il2cpp_gchandle_free(handle);
        handle = il2cpp_gchandle_new(smooth, false);
        g_menu = smooth;
    }
    apply(smooth, scene);
}

static void menu_value(char *out, size_t size) { bs_pick_value(&g_pick[MENU], out, size); }
static void song_value(char *out, size_t size) { bs_pick_value(&g_pick[SONG], out, size); }
static void menu_step(int direction) {
    bs_pick_step(&g_pick[MENU], direction);
    bs_picks_save(CHOICE, &g_pick[MENU], &g_pick[SONG]);
    if (bs_alive(g_menu)) apply(g_menu, MENU);
}
static void song_step(int direction) { bs_pick_step(&g_pick[SONG], direction); bs_picks_save(CHOICE, &g_pick[MENU], &g_pick[SONG]); }
BS_SETTINGS(camera_settings, ORB_MOD_CAMERA, { ORB_CAMERA_MENU_ROW, menu_value, menu_step, false }, { ORB_CAMERA_SONG_ROW, song_value, song_step, false },
            { .name = "TV now", .value = menu_value, .picture = screen_fill, .is_picture = true });

// Takes the place of the game's own following, which has no offset, limits or scripts.
static void hk_late(void *self, const BsMethod *method) {
    if (self == g_screen) { screen_frame(); return; }
    void *main = BS_FIELD(void *, self, f_main), *camera = BS_FIELD(void *, self, f_camera);
    bool fresh = self != g_self;
    if (fresh && main) { g_self = self; g_scene = scene_of(self); g_time = 0; }
    if (!main || !camera || !g_on[g_scene]) { o_late(self, method); return; }
    const struct cam_config *c = &g_config[g_scene];
    if (fresh) tv(true, c->fps);
    float dt = ((float (*)(const BsMethod *))*(void *const *)m_delta)(m_delta);
    struct cam_pose at;
    if (c->third) {
        const struct cam_script *s = g_has_script[g_scene] ? &g_script[g_scene] : NULL;
        g_time += dt;
        if (s && s->sync && g_scene == SONG) g_time = bs_alive(g_song) ? BS_FIELD(float, g_song, f_song_time) : 0;
        at = cam_place(c, s, g_time);
    } else {
        struct vec pos = BS_CODE(m_head_pos, struct vec, void *)(main, m_head_pos);
        struct quat rot = BS_CODE(m_head_rot, struct quat, void *)(main, m_head_rot);
        at = cam_follow(c, &g_smooth, pos, rot, dt, fresh);
    }
    if (self == g_menu) g_tv = at;
    void *transform = BS_CODE(m_transform, void *, void *)(self, m_transform);
    BS_CODE(m_place, void, void *, struct vec, struct quat)(transform, at.pos, at.rot, m_place);
    BS_CODE(m_fov, void, void *, float)(camera, at.fov, m_fov);
}

static void hk_song(void *self, float offset, const BsMethod *method) {
    static uint32_t handle;
    if (handle) il2cpp_gchandle_free(handle);
    handle = il2cpp_gchandle_new(self, false);
    g_song = self;
    o_song(self, offset, method);
}

bool camera_start(void) {
    if (!g_open_at_start) { bs_log("the TV setting was not changed at the start"); return false; }
    if (!bs_picks_load(CHOICE, &g_pick[MENU], &g_pick[SONG])) for (int i = 0; i < 2; i++) strcpy(g_pick[i].now, ORB_FIRST_PERSON);
    bool ok = true;
#define X(id, cls, name, argc) ok &= (m_##id = bs_method(cls, name, argc)) != NULL;
    METHODS(X)
#undef X
#define X(id, cls, name) ok &= (f_##id = bs_field(cls, name)) >= 0;
    FIELDS(X)
#undef X
    if (!ok) return false;
    if (bs_folder(FOLDER)) {  // first time: files to start from
        bs_folder(FOLDER "/MovementScripts");
        bs_write_text(FOLDER "/" ORB_FIRST_PERSON ".json", cam_default);
        bs_write_text(FOLDER "/" ORB_THIRD_PERSON ".json", cam_default_third);
    }
    return bs_hook("AudioTimeSyncController", "StartSong", 1, (void *)hk_song, (void **)&o_song) &&
           bs_hook("SmoothCamera", "LateUpdate", 0, (void *)hk_late, (void **)&o_late) &&
           bs_hook("SmoothCameraController", "Start", 0, (void *)hk_start, (void **)&o_start);
}
