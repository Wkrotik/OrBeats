// Puts the chosen model on the notes, chains and bombs of a song. Part of models.c.
// Which part stands in for one that a model does not have follows the PC mod CustomNotes (MIT, Copyright (c) 2019 Kyle1413).
// SPDX-License-Identifier: GPL-3.0-only

enum { DIRECTION_ANY = 8, GAMEPLAY_CHAIN_HEAD = 2, NOTES_KNOWN = 160 };
enum { FLAT_RIGHT = BSM_BOMB + 1, SLOTS };  // Slots are numbered like the parts. 0 is the flat one of the left hand.

// The game uses its notes again and again, so each one keeps the parts that it has had.
struct dressed { struct held controller, body, filter, original, part[SLOTS]; bool custom; };
static struct dressed g_dressed[NOTES_KNOWN];
static bool g_notes_full;

// A pooled controller can come back with a modifier, or with a colour the model does not cover.
static void undress(struct dressed *d) {
    if (!d || !d->custom) return;
    if (bs_alive(d->filter.obj) && bs_alive(d->original.obj)) CALL(filter_mesh, void, (void *, void *), d->filter.obj, d->original.obj);
    for (int i = 0; i < SLOTS; i++) if (bs_alive(d->part[i].obj)) CALL(go_active, void, (void *, bool), d->part[i].obj, false);
    d->custom = false;
}

static void notes_forget(void) {
    for (int i = 0; i < NOTES_KNOWN; i++) {
        struct dressed *d = &g_dressed[i];
        if (!d->controller.obj) continue;
        undress(d);
        for (int j = 0; j < SLOTS; j++) {
            if (bs_alive(d->part[j].obj)) CALL(obj_destroy, void, (void *), d->part[j].obj);
            hold(&d->part[j], NULL);
        }
        hold(&d->original, NULL);
        hold(&d->filter, NULL);
        hold(&d->body, NULL);
        hold(&d->controller, NULL);
    }
    g_notes_full = false;
}

static struct dressed *dressed_of(void *controller, const char *name) {
    for (int i = 0; i < NOTES_KNOWN; i++) {
        struct dressed *d = &g_dressed[i];
        if (d->controller.obj == controller) return d;
        if (d->controller.obj) continue;
        if (!name) return NULL;
        void *body = CALL(tr_find, void *, (void *, void *), CALL(comp_tr, void *, (void *), controller), il2cpp_string_new(name));
        if (!body) return NULL;
        void *go = CALL(comp_go, void *, (void *), body);
        void *own = component_children(body, k_filter);
        for (int j = 0; j < array_len(own); j++) {
            void *filter = ITEMS(void *, own)[j];
            if (CALL(comp_go, void *, (void *), filter) != go) continue;
            void *mesh = CALL(filter_original, void *, (void *), filter);
            if (!bs_alive(mesh)) return NULL;
            hold(&d->controller, controller);
            hold(&d->body, body);
            hold(&d->filter, filter);
            hold(&d->original, mesh);
            return d;
        }
        return NULL;
    }
    if (!g_notes_full) { g_notes_full = true; bs_log("more notes at once than expected, some stay the game's own"); }
    return NULL;
}

static bool notes_have(const struct model *m, uint32_t part) {
    for (uint32_t i = 0; i < m->b.nmesh; i++) if (m->b.mesh[i].hand == part) return true;
    return false;
}

// The part to show for this kind of note, or 0. `flat`: a whole note stands in for a link of a chain.
static uint32_t notes_part(const struct model *m, uint32_t kind, uint32_t right, bool dot, bool *flat) {
    uint32_t order[4] = { 0, 0, 0, 0 };
    int n = 0;
    *flat = false;
    if (kind == BSM_BOMB) return notes_have(m, BSM_BOMB) ? BSM_BOMB : 0;
    if (kind != BSM_ARROW) order[n++] = kind + right;
    if (dot || kind == BSM_CHAIN_LINK) order[n++] = BSM_DOT + right;
    order[n++] = BSM_ARROW + right;
    for (int i = 0; i < n; i++)
        if (notes_have(m, order[i])) { *flat = kind == BSM_CHAIN_LINK && i > 0; return order[i]; }
    return 0;
}

static void renderers_hide(void *list) {
    for (int i = 0; i < array_len(list); i++) if (bs_alive(ITEMS(void *, list)[i])) CALL(rend_enable, void, (void *, bool), ITEMS(void *, list)[i], false);
}

// `name`: the object with the game's own shape. False when that shape stays.
static bool dress(struct model *m, void *controller, const char *name, uint32_t kind, uint32_t right, bool dot) {
    bool flat;
    uint32_t part = notes_part(m, kind, right, dot, &flat);
    struct dressed *d = dressed_of(controller, part ? name : NULL);
    if (!part) { undress(d); return false; }
    if (!d || !bs_alive(d->body.obj) || !bs_alive(d->filter.obj)) return false;
    void *body = d->body.obj;
    int slot = !flat ? (int)part : right ? FLAT_RIGHT : 0;
    void *go = CALL(comp_go, void *, (void *), body);
    if (!bs_alive(d->part[slot].obj)) {
        int layer = CALL(go_get_layer, int, (void *), go);
        void *root = new_object("CustomNote", body, layer);
        hold(&d->part[slot], root);
        void *tr = CALL(go_tr, void *, (void *), root);
        if (flat) CALL(tr_scale, void, (void *, const struct v3 *), tr, &(struct v3){ 1, 0.25f, 1 });
        for (uint32_t i = 0; i < m->b.nmesh; i++) {
            if (m->b.mesh[i].hand != part) continue;
            void *mesh = new_object("Mesh", tr, layer);
            CALL(filter_mesh, void, (void *, void *), CALL(go_add, void *, (void *, void *), mesh, type_of(k_filter)), m->mesh[i]);
            CALL(rend_mat, void, (void *, void *), CALL(go_add, void *, (void *, void *), mesh, type_of(k_renderer)), m->mat[right][m->b.mesh[i].mat]);
        }
    }
    if (!d->custom) CALL(filter_mesh, void, (void *, void *), d->filter.obj, NULL);
    d->custom = true;
    for (int i = 0; i < SLOTS; i++) if (bs_alive(d->part[i].obj)) CALL(go_active, void, (void *, bool), d->part[i].obj, i == slot);
    return true;
}

// Loaded when a song starts and not at its first note, which would be felt.
static struct model *notes_ready(void) {
    struct model *m = &g_model[NOTES];
    return m->name[0] && !strcmp(m->name, g_pick[NOTES].now) ? m : NULL;
}
static void notes_scene(void) {
    notes_forget();
    if (chosen(NOTES)) bs_log("notes are %s", g_model[NOTES].name);
}

static void notes_color(struct model *m, uint32_t right, void *colors) {
    if (!colors) return;
    struct color c = CALL(saber_color, struct color, (void *, int), colors, (int)right);
    if (m->colored[right] && !memcmp(&m->now[right], &c, sizeof(c))) return;
    m->now[right] = c, m->colored[right] = true;
    float strong = m->b.trail < 0 ? 1 : m->b.trail;
    for (uint32_t i = 0; i < m->b.nmat; i++) {
        const struct bsm_mat *s = &m->b.mat[i];
        if (s->custom & 1) set_color(m->mat[right][i], s, (struct color){ c.r * strong, c.g * strong, c.b * strong, s->color[3] });
    }
}

static void (*o_note_init)(void *, void *, const BsMethod *);
static void hk_note_init(void *self, void *controller, const BsMethod *method) {
    o_note_init(self, controller, method);
    struct model *m = notes_ready();
    if (!m || !controller) return;
    BsClass *k = *(BsClass **)controller;
    uint32_t kind = BSM_ARROW;
    if (k != k_note_link && k != k_note_game) return;
    void *data = BS_FIELD(void *, controller, f_note_data);
    int color = data ? BS_FIELD(int, data, f_data_color) : -1;
    if ((color != 0 && color != 1) || BS_FIELD(int, controller, (k == k_note_link ? f_link_look : f_note_look))) {
        undress(dressed_of(controller, NULL));  // Leave ghost notes and disappearing arrows to the game.
        return;
    }
    if (k == k_note_link) kind = BSM_CHAIN_LINK;
    else if (BS_FIELD(int, controller, f_note_kind) == GAMEPLAY_CHAIN_HEAD) kind = BSM_CHAIN_HEAD;
    notes_color(m, (uint32_t)color, BS_FIELD(void *, self, f_note_colors));
    if (!dress(m, controller, "NoteCube", kind, (uint32_t)color, BS_FIELD(int, data, f_data_way) == DIRECTION_ANY)) return;
    if (!(m->b.hide & 1)) return;
    renderers_hide(BS_FIELD(void *, self, f_note_arrows));
    renderers_hide(BS_FIELD(void *, self, f_note_circles));
}

static void (*o_bomb_init)(void *, void *, void *, const BsMethod *);
static void hk_bomb_init(void *self, void *data, void *spawn, const BsMethod *method) {
    o_bomb_init(self, data, spawn, method);
    struct model *m = notes_ready();
    if (m) dress(m, self, "Mesh", BSM_BOMB, 0, false);
}
