// Mods page: left of the main menu, as on PC and Quest, with a button for every add-on and every other plugin that has
// settings (settings.h). A button opens them. Made of copies of the game's own controls.
// Layout and behaviour follow BeatSaberMarkupLanguage: https://github.com/monkeymanboy/BeatSaberMarkupLanguage
// SPDX-License-Identifier: GPL-3.0-only
#define ADDON "PAGE"
#include "base.h"
#include "mods.h"

struct vec2 { float x, y; };

#define METHODS(X) \
    X(clone, "UnityEngine.Object", "Internal_CloneSingleWithParent", 3) \
    X(remove, "UnityEngine.Object", "DestroyImmediate", 1) \
    X(all_of_type, "UnityEngine.Resources", "FindObjectsOfTypeAll", 1) \
    X(get_name, "UnityEngine.Object", "get_name", 0) \
    X(go_active, "UnityEngine.GameObject", "SetActive", 1) \
    X(go_tr, "UnityEngine.GameObject", "get_transform", 0) \
    X(go_new, "UnityEngine.GameObject", ".ctor", 1) \
    X(go_add, "UnityEngine.GameObject", "AddComponent", 1) \
    X(go_layer, "UnityEngine.GameObject", "set_layer", 1) \
    X(tr_attach, "UnityEngine.Transform", "SetParent", 2) \
    X(material, "UnityEngine.UI.Graphic", "set_material", 1) \
    X(can_hit, "UnityEngine.UI.Graphic", "set_raycastTarget", 1) \
    X(comp_tr, "UnityEngine.Component", "get_transform", 0) \
    X(comp_go, "UnityEngine.Component", "get_gameObject", 0) \
    X(comp_children, "UnityEngine.Component", "GetComponentsInChildren", 2) \
    X(tr_parent, "UnityEngine.Transform", "get_parent", 0) \
    X(tr_find, "UnityEngine.Transform", "Find", 1) \
    X(anchor_min, "UnityEngine.RectTransform", "set_anchorMin", 1) \
    X(anchor_max, "UnityEngine.RectTransform", "set_anchorMax", 1) \
    X(pivot, "UnityEngine.RectTransform", "set_pivot", 1) \
    X(position, "UnityEngine.RectTransform", "set_anchoredPosition", 1) \
    X(size, "UnityEngine.RectTransform", "set_sizeDelta", 1) \
    X(text, "TMPro.TMP_Text", "set_text", 1) \
    X(text_fit, "TMPro.TMP_Text", "set_enableAutoSizing", 1) \
    X(text_min, "TMPro.TMP_Text", "set_fontSizeMin", 1) \
    X(text_max, "TMPro.TMP_Text", "set_fontSizeMax", 1) \
    X(text_wrap, "TMPro.TMP_Text", "set_enableWordWrapping", 1) \
    X(text_cut, "TMPro.TMP_Text", "set_overflowMode", 1) \
    X(set_on, "UnityEngine.UI.Toggle", "SetIsOnWithoutNotify", 1) \
    X(raycaster, "HMUI.ViewController", "get_graphicRaycaster", 0) \
    X(set_left, "HMUI.FlowCoordinator", "SetLeftScreenViewController", 2) \
    X(prompt_init, "SimpleDialogPromptViewController", "Init", 6)
#define X(id, cls, name, argc) static BsMethod *m_##id;
METHODS(X)
#undef X
#define CALL(id, ret, types, ...) BS_CODE(m_##id, ret, BS_ARGS types)(__VA_ARGS__, m_##id)
#define BS_ARGS(...) __VA_ARGS__

#define FIELDS(X) \
    X(main_menu, "MainFlowCoordinator", "_mainMenuViewController") \
    X(prompt, "MainFlowCoordinator", "_simpleDialogPromptViewController") \
    X(left, "HMUI.FlowCoordinator", "_providedLeftScreenViewController") \
    X(physics, "VRUIControls.VRGraphicRaycaster", "_physicsRaycaster") \
    X(buttons, "SimpleDialogPromptViewController", "_buttons") \
    X(clicked, "SimpleDialogPromptViewController/<>c__DisplayClass5_0", "buttonNum") \
    X(clicked_on, "SimpleDialogPromptViewController/<>c__DisplayClass5_0", "<>4__this") \
    X(dec, "StepValuePicker", "_decButton") \
    X(inc, "StepValuePicker", "_incButton") \
    X(value, "StepValuePicker", "_valueText")
#define X(id, cls, name) static int f_##id;
FIELDS(X)
#undef X

#define CLASSES(X) \
    X(prompt, "SimpleDialogPromptViewController") \
    X(button, "UnityEngine.UI.Button") \
    X(tmp, "TMPro.TextMeshProUGUI") \
    X(go, "UnityEngine.GameObject") \
    X(image, "UnityEngine.UI.RawImage") \
    X(material, "UnityEngine.Material") \
    X(localized, "BGLib.Polyglot.LocalizedTextMeshProUGUI") \
    X(stepper, "NamedIntListSettingsController") \
    X(picker, "StepValuePicker") \
    X(switch, "HMUI.AnimatedSwitchView") \
    X(toggle, "HMUI.ToggleWithCallbacks")
#define X(id, name) static BsClass *k_##id;
CLASSES(X)
#undef X

static void *str(const char *text) { return il2cpp_string_new(text); }
static int array_len(void *a) { return a ? BS_FIELD(int, a, 0x18) : 0; }
static void *item(void *a, int i) { return i < array_len(a) ? BS_FIELD(void *, a, 0x20 + 8 * i) : NULL; }
static void *type_of(BsClass *k) { return il2cpp_type_get_object(il2cpp_class_get_type(k)); }
static void *go_of(void *comp) { return CALL(comp_go, void *, (void *), comp); }
static void *tr_of(void *comp) { return CALL(comp_tr, void *, (void *), comp); }
static void *inside(void *comp, BsClass *k) { return item(CALL(comp_children, void *, (void *, void *, bool), comp, type_of(k), true), 0); }
static void set_text(void *tmp, const char *text) { CALL(text, void, (void *, void *), tmp, str(text)); }

static bool is_named(void *obj, const char *want) {
    void *s = CALL(get_name, void *, (void *), obj);
    int len = (int)strlen(want), i = 0;
    if (!s || BS_FIELD(int, s, 0x10) != len) return false;
    while (i < len && BS_FIELD(uint16_t, s, 0x14 + 2 * i) == (uint8_t)want[i]) i++;
    return i == len;
}

// ---------------------------------------------------------------- the loaded mods that have settings

// shortcut: 18 mods and 7 settings per mod are shown, the rest is left out and logged; add scrolling when someone has more
enum { MAX_MODS = 18, MAX_ROWS = 7 };
static const struct bs_settings *g_mod[MAX_MODS];
static int g_mods, g_own;  // OrBeats' own come first

static void add_mod(const struct bs_settings *mod) {
    for (int i = 0; i < g_mods; i++) if (g_mod[i] == mod) return;
    if (g_mods == MAX_MODS) { bs_log("NOT SHOWN %s: too many mods", mod->title); return; }
    int at = g_mods++;
    for (; at > g_own && strcmp(g_mod[at - 1]->title, mod->title) > 0; at--) g_mod[at] = g_mod[at - 1];
    g_mod[at] = mod;
}

static void find_mods(void) {
    const struct bs_settings *mod;
    g_mods = g_own = 0;
    for (int i = 0; (mod = bs_own_settings(i)); i++) g_own = g_mods + 1, add_mod(mod);
    for (int i = 0; (mod = mods_settings(i)); i++) add_mod(mod);
    // Other plugins. The system's list of modules does not have them (2026-12-27), but their handles answer.
    for (int h = 0; h < 1024; h++)
        if (mod = NULL, sceKernelDlsym(h, BS_SETTINGS_NAME, (void **)&mod) == 0 && mod && bs_is_settings(mod)) add_mod(mod);
}

// ---------------------------------------------------------------- the page

enum { OWN = 3, RESET = -2 };  // the copied window has three buttons itself; they stay hidden, and ours come after them
struct row { int mod; const struct bs_setting *setting; void *go, *name, *text, *view, *toggle, *image; };  // text for < value >, image for a picture, the others for a switch
struct click { int open; struct row *row; int step; };  // a row's button, or one that opens a mod's settings (-1: the list)
static struct row g_row[MAX_MODS * (MAX_ROWS + 1)];  // and a picture each
static struct click g_click[OWN + MAX_MODS + 2 + 2 * MAX_MODS * MAX_ROWS];
static void *g_click_button[sizeof(g_click) / sizeof(*g_click)], *g_mod_go[MAX_MODS], *g_back_go, *g_reset_go;
static int g_rows, g_clicks, g_open = -1;
static void *g_page, *g_owner;
static uint32_t g_handle, g_array_handle;

static void (*o_activate)(void *, bool, bool, bool, const BsMethod *);
static void (*o_change)(void *, void *, void *, int, const BsMethod *);
static void (*o_button)(void *, const BsMethod *);
static void (*o_switch)(void *, bool, const BsMethod *);
static const BsMethod *g_switch_method;

// The few settings that the game reads only when it starts: a word about it appears next to one that was changed, and goes away when it is changed back.
static void name_row(struct row *r, const char *value) {
    static struct { const struct bs_setting *setting; char value[8]; } first[8];
    char label[128];
    int i = 0;
    while (i < 8 && first[i].setting && first[i].setting != r->setting) i++;
    if (i < 8 && !first[i].setting) first[i].setting = r->setting, snprintf(first[i].value, sizeof(first[i].value), "%s", value);
    snprintf(label, sizeof(label), "%s%s", r->setting->name, i < 8 && strcmp(first[i].value, value) ? " <size=75%><color=#FFD42A>from the next start</color></size>" : "");
    set_text(r->name, label);
}

static void refresh(struct row *r) {
    if (r->image) { r->setting->picture(r->image); return; }
    char value[96] = "";
    r->setting->value(value, sizeof(value));
    if (r->setting->at_start && r->name) name_row(r, value);
    if (r->text) { set_text(r->text, value); return; }
    bool on = !strcmp(value, "On");
    CALL(set_on, void, (void *, bool), r->toggle, on);
    o_switch(r->view, on, g_switch_method);  // moves the knob
}

static void show(int mod) {
    g_open = mod;
    CALL(prompt_init, void, (void *, void *, void *, void *, void *, void *, void *), g_page, str(mod < 0 ? "MODS" : g_mod[mod]->title),
         str(g_mods ? "" : "None of your installed mods have settings"), NULL, NULL, NULL, NULL);
    for (int i = 0; i < g_mods; i++) CALL(go_active, void, (void *, bool), g_mod_go[i], mod < 0);
    CALL(go_active, void, (void *, bool), g_back_go, mod >= 0);
    CALL(go_active, void, (void *, bool), g_reset_go, mod >= 0 && bs_defaults(g_mod[mod], false));
    for (int i = 0; i < g_rows; i++) {
        if (g_row[i].mod == mod) refresh(&g_row[i]);
        CALL(go_active, void, (void *, bool), g_row[i].go, g_row[i].mod == mod);
    }
}

// Sizes are the game's: a side screen is 120 x 80. x counts from the middle, y down from the top.
static void place(void *tr, float x, float y, float w, float h) {
    CALL(anchor_min, void, (void *, struct vec2), tr, (struct vec2){ 0.5f, 1 });
    CALL(anchor_max, void, (void *, struct vec2), tr, (struct vec2){ 0.5f, 1 });
    CALL(pivot, void, (void *, struct vec2), tr, (struct vec2){ 0.5f, 0.5f });
    CALL(position, void, (void *, struct vec2), tr, (struct vec2){ x, -y });
    CALL(size, void, (void *, struct vec2), tr, (struct vec2){ w, h });
}

// Long texts get smaller, then are cut off with dots.
static void fit(void *tmp) {
    CALL(text_wrap, void, (void *, bool), tmp, false);
    CALL(text_min, void, (void *, float), tmp, 2);
    CALL(text_max, void, (void *, float), tmp, 4);
    CALL(text_fit, void, (void *, bool), tmp, true);
    CALL(text_cut, void, (void *, int), tmp, 1);
}

static void on_click(void *button, struct click what) {
    g_click_button[g_clicks] = button;
    g_click[g_clicks++] = what;
}

static void *add_button(void *from, void *page_tr, const char *text, float x, float y, int open) {
    void *go = CALL(clone, void *, (void *, void *, bool), go_of(from), page_tr, false), *tr = CALL(go_tr, void *, (void *), go);
    place(tr, x, y, 35, 9);
    void *tmp = inside(tr, k_tmp);
    if (tmp) { fit(tmp); set_text(tmp, text); }
    on_click(inside(tr, k_button), (struct click){ open, NULL, 0 });
    return go;
}

// The game's own rows, copied from its settings. For a switch: one that no code of the game is attached to.
static void *find_row(bool is_switch) {
    void *all = CALL(all_of_type, void *, (void *), type_of(is_switch ? k_switch : k_stepper));
    for (int i = 0; i < array_len(all); i++) {
        void *tr = tr_of(item(all, i));
        if (is_switch) tr = CALL(tr_parent, void *, (void *), tr);
        if (tr && is_named(tr, is_switch ? "EnableFPSCounterSetting" : "AntialiasingLevel")) return go_of(tr);
    }
    bs_log("NOT FOUND the game's %s row", is_switch ? "switch" : "value");
    return NULL;
}

// Takes the space between the rows and the Back button.
static void add_picture(void *page_tr, int mod, const struct bs_setting *setting, float top) {
    void *go = il2cpp_object_new(k_go), *all = CALL(all_of_type, void *, (void *), type_of(k_material)), *look = NULL;
    for (int i = 0; i < array_len(all) && !look; i++) if (is_named(item(all, i), "UINoGlow")) look = item(all, i);
    if (!look) { bs_log("NOT SHOWN %s: no UINoGlow material", setting->name); return; }  // others would light up the menu
    CALL(go_new, void, (void *, void *), go, str(setting->name));
    void *image = CALL(go_add, void *, (void *, void *), go, type_of(k_image)), *tr = CALL(go_tr, void *, (void *), go);
    CALL(go_layer, void, (void *, int), go, 5);
    CALL(tr_attach, void, (void *, void *, bool), tr, page_tr, false);
    CALL(material, void, (void *, void *), image, look);
    CALL(can_hit, void, (void *, bool), image, false);
    float h = 68 - top;
    place(tr, 0, top + h / 2, h * 16 / 9, h);
    g_row[g_rows++] = (struct row){ .mod = mod, .setting = setting, .go = go, .image = image };
}

static void add_row(void *from, void *page_tr, int mod, const struct bs_setting *setting, float y) {
    struct row *r = &g_row[g_rows];
    void *go = CALL(clone, void *, (void *, void *, bool), from, page_tr, false), *tr = CALL(go_tr, void *, (void *), go), *old;
    *r = (struct row){ .mod = mod, .setting = setting, .go = go };
    // These would write the game's own setting and name into the row.
    if ((old = inside(tr, k_stepper))) CALL(remove, void, (void *), old);
    if ((old = inside(tr, k_localized))) CALL(remove, void, (void *), old);
    void *name = CALL(tr_find, void *, (void *, void *), tr, str("NameText")), *tmp = name ? inside(name, k_tmp) : NULL;
    if (tmp) { fit(tmp); set_text(tmp, setting->name); }
    r->name = tmp;
    place(tr, 0, y, 106, 7);
    if (setting->is_switch) {
        r->view = inside(tr, k_switch);
        r->toggle = inside(tr, k_toggle);  // the view itself looks for it only when it is first shown
    } else {
        void *picker = inside(tr, k_picker);
        r->text = BS_FIELD(void *, picker, f_value);
        fit(r->text);
        CALL(size, void, (void *, struct vec2), tr_of(picker), (struct vec2){ 58, 0 });  // file names are longer than numbers
        if (name) CALL(size, void, (void *, struct vec2), name, (struct vec2){ -60, 0 });
        on_click(BS_FIELD(void *, picker, f_dec), (struct click){ 0, r, -1 });
        on_click(BS_FIELD(void *, picker, f_inc), (struct click){ 0, r, 1 });
    }
    g_rows++;
}

// A copy of the game's message window. The game makes new menus after some changes, then so does this.
static bool make_page(void *menu) {
    if (bs_alive(g_page) && g_owner == menu) return true;
    void *prompt = BS_FIELD(void *, menu, f_prompt);
    if (!bs_alive(prompt)) { bs_log("NOT FOUND the window to copy"); return false; }
    void *parent = CALL(tr_parent, void *, (void *), tr_of(prompt));
    void *go = CALL(clone, void *, (void *, void *, bool), go_of(prompt), parent ? parent : tr_of(menu), false);
    CALL(go_active, void, (void *, bool), go, false);  // nothing in it may start before it is complete
    void *tr = CALL(go_tr, void *, (void *), go), *page = inside(tr, k_prompt);
    void *own = page ? BS_FIELD(void *, page, f_buttons) : NULL;
    if (array_len(own) != OWN) { bs_log("REFUSED: the copied window looks different"); return false; }

    find_mods();
    g_rows = g_clicks = 0;
    for (int i = 0; i < OWN; i++) on_click(item(own, i), (struct click){ -1, NULL, 0 });
    void *look = item(own, 1);
    for (int i = 0; i < g_mods; i++) g_mod_go[i] = add_button(look, tr, g_mod[i]->title, (float)(i % 3 - 1) * 37, 18 + (float)(i / 3) * 11, i);
    g_back_go = add_button(look, tr, "Back", 0, 74, -1);
    g_reset_go = add_button(look, tr, "Reset to defaults", 38, 74, RESET);
    void *from[2] = { find_row(false), find_row(true) };
    for (int m = 0; m < g_mods; m++) {
        int n = 0;
        for (const struct bs_setting *s = g_mod[m]->list; s->name; s++) {
            if (s->is_picture) { add_picture(tr, m, s, 16 + (float)n * 8); break; }
            if (n == MAX_ROWS || !from[s->is_switch]) { bs_log("NOT SHOWN %s: %s", g_mod[m]->title, s->name); continue; }
            add_row(from[s->is_switch], tr, m, s, 18 + (float)n++ * 8);
        }
    }

    // The window itself connects every button in this list when it first opens.
    void *list = il2cpp_array_new(k_button, g_clicks);
    if (g_handle) { il2cpp_gchandle_free(g_handle); il2cpp_gchandle_free(g_array_handle); }
    g_handle = il2cpp_gchandle_new(page, false);
    g_array_handle = il2cpp_gchandle_new(list, false);
    for (int i = 0; i < g_clicks; i++) BS_SET_ITEM(list, i, g_click_button[i]);
    BS_SET(page, f_buttons, list);
    // The game gives this to its own windows at start; without it the copy cannot be pointed at.
    void *had = CALL(raycaster, void *, (void *), prompt), *needs = CALL(raycaster, void *, (void *), page);
    if (had && needs) BS_SET(needs, f_physics, BS_FIELD(void *, had, f_physics));
    g_page = page;
    g_owner = menu;
    g_open = -1;
    bs_log("page made: %d mods, %d settings, %d buttons (raycaster %p)", g_mods, g_rows, g_clicks, needs ? BS_FIELD(void *, needs, f_physics) : NULL);
    return true;
}

static void hk_button(void *self, const BsMethod *method) {
    if (!g_page || BS_FIELD(void *, self, f_clicked_on) != g_page) { o_button(self, method); return; }
    int i = BS_FIELD(int, self, f_clicked);
    if (i < OWN || i >= g_clicks) return;
    if (g_click[i].open == RESET) {
        if (g_open >= 0 && bs_defaults(g_mod[g_open], true)) show(g_open);
        return;
    }
    if (!g_click[i].row) { show(g_click[i].open); return; }
    g_click[i].row->setting->step(g_click[i].step);
    refresh(g_click[i].row);
}

static void hk_switch(void *self, bool on, const BsMethod *method) {
    o_switch(self, on, method);
    if (!bs_alive(g_page)) return;
    for (int i = 0; i < g_rows; i++) {
        if (g_row[i].view != self) continue;
        g_row[i].setting->step(1);
        refresh(&g_row[i]);
    }
}

static void hk_activate(void *self, bool first, bool added, bool enabling, const BsMethod *method) {
    o_activate(self, first, added, enabling, method);
    if (!first || !make_page(self)) return;
    show(g_open);
    BS_SET(self, f_left, g_page);
}

// The game empties the side screens here on every change, so the page is put back for the main menu.
static void hk_change(void *self, void *from, void *to, int animation, const BsMethod *method) {
    o_change(self, from, to, animation, method);
    if (!to || to != BS_FIELD(void *, self, f_main_menu) || !make_page(self)) return;
    show(g_open);
    CALL(set_left, void, (void *, void *, int), self, g_page, animation);
}

bool page_start(void) {
    bool ok = true;
#define X(id, cls, name, argc) ok &= (m_##id = bs_method(cls, name, argc)) != NULL;
    METHODS(X)
#undef X
#define X(id, cls, name) ok &= (f_##id = bs_field(cls, name)) >= 0;
    FIELDS(X)
#undef X
#define X(id, name) ok &= (k_##id = bs_class(name)) != NULL;
    CLASSES(X)
#undef X
    g_switch_method = bs_method("HMUI.AnimatedSwitchView", "HandleOnValueChanged", 1);
    if (!ok || !g_switch_method) return false;
    return bs_hook("SimpleDialogPromptViewController/<>c__DisplayClass5_0", "<DidActivate>b__0", 0, (void *)hk_button, (void **)&o_button)
        && bs_hook("HMUI.AnimatedSwitchView", "HandleOnValueChanged", 1, (void *)hk_switch, (void **)&o_switch)
        && bs_hook("MainFlowCoordinator", "TopViewControllerWillChange", 3, (void *)hk_change, (void **)&o_change)
        && bs_hook("MainFlowCoordinator", "DidActivate", 3, (void *)hk_activate, (void **)&o_activate);
}
