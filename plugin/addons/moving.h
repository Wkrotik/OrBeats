// Puts the moving parts and particles of a model into the game and moves them every frame. Part of models.c.
// SPDX-License-Identifier: GPL-3.0-only

struct sheet { struct held mesh, pos, uv, color; };  // a mesh that is written anew every frame
struct moving {
    const struct model *m;   // NULL: not in use
    struct held root, node[BSM_NODES];
    struct cloud cloud[BSM_EMITTERS];
    struct sheet quads[BSM_EMITTERS], trails[BSM_EMITTERS];
    struct room memory;
    double start, last;
    int hand;
};
static struct moving g_moving[10];  // eight sabers, the stage of the song and that of the menu

static void sheet_free(struct sheet *s) {
    if (bs_alive(s->mesh.obj)) CALL(obj_destroy, void, (void *), s->mesh.obj);
    hold(&s->mesh, NULL); hold(&s->pos, NULL); hold(&s->uv, NULL); hold(&s->color, NULL);
}

static void sheet_make(struct sheet *s, void *root, void *mat, int layer, int vertices, int indices, const int32_t *idx, const float (*uv)[2]) {
    void *mesh = il2cpp_object_new(k_mesh);
    hold(&s->mesh, mesh);
    hold(&s->pos, il2cpp_array_new(k_vec3, vertices));
    hold(&s->uv, array_of(k_vec2, vertices, uv, 8));
    hold(&s->color, il2cpp_array_new(k_color32, vertices));
    CALL(mesh_new, void, (void *), mesh);
    CALL(mesh_dynamic, void, (void *), mesh);
    CALL(mesh_pos, void, (void *, void *), mesh, s->pos.obj);
    CALL(mesh_uv, void, (void *, void *), mesh, s->uv.obj);
    CALL(mesh_colors, void, (void *, void *), mesh, s->color.obj);
    CALL(mesh_idx, void, (void *, void *), mesh, array_of(k_int, indices, idx, 4));
    float bounds[6] = { 0, 0, 0, 200, 200, 200 };  // it moves too much to measure it every frame
    CALL(mesh_set_bounds, void, (void *, float *), mesh, bounds);
    void *go = new_object("Particles", root, layer);
    CALL(filter_mesh, void, (void *, void *), CALL(go_add, void *, (void *, void *), go, type_of(k_filter)), mesh);
    CALL(rend_mat, void, (void *, void *), CALL(go_add, void *, (void *, void *), go, type_of(k_renderer)), mat);
}

static void moving_free(struct moving *v) {
    if (!v->m) return;
    for (int i = 0; i < BSM_EMITTERS; i++) { sheet_free(&v->quads[i]); sheet_free(&v->trails[i]); }
    for (int i = 0; i < BSM_NODES; i++) if (v->node[i].obj) hold(&v->node[i], NULL);
    hold(&v->root, NULL);
    room_free(&v->memory);
    memset(v, 0, sizeof(*v));
}
static void moving_forget(const struct model *m) { for (int i = 0; i < 10; i++) if (g_moving[i].m == m) moving_free(&g_moving[i]); }

static void node_place(void *tr, const struct motion *at) {
    CALL(tr_place_in, void, (void *, const float *, const float *), tr, at->place, at->turn);
    CALL(tr_scale, void, (void *, const struct v3 *), tr, (const struct v3 *)at->size);
}

// Makes the places that move, under `root`. The meshes are hung on `nodes`, as many as the model has.
static void moving_start(const struct model *m, void *root, int hand, int layer, void **nodes) {
    const struct bsm *b = &m->b;
    if (!b->nnode && !b->nemitter) return;
    struct moving *v = NULL;
    for (int i = 0; i < 10 && !v; i++) if (!g_moving[i].m) v = &g_moving[i];
    for (uint32_t i = 0; i < b->nnode; i++) {
        const struct bsm_node *n = &b->node[i];
        if (n->hand && (int)n->hand != hand + 1) continue;
        nodes[i] = CALL(go_tr, void *, (void *), new_object("Moving", n->up < 0 ? root : nodes[n->up], layer));
        struct motion at = motion_at(n, b->key, 0);
        node_place(nodes[i], &at);
        if (v) hold(&v->node[i], nodes[i]);
    }
    if (!v) { bs_log("too many models at once, this one stands still"); return; }
    v->m = m;
    v->hand = hand;
    hold(&v->root, root);
    size_t need = 0;
    for (uint32_t i = 0; i < b->nemitter; i++) need += b->emitter[i].alive * (sizeof(struct particle) + (b->emitter[i].trail >= 0 ? sizeof(struct v3[BSM_PAST]) : 0));
    if (!need) return;
    if (!room_get(&v->memory, need)) { bs_log("no memory for particles"); return; }
    char *at = v->memory.at;  // new memory is zero, so every particle is dead
    static int32_t idx[BSM_ALIVE * (BSM_PAST - 1) * 6];
    static float uv[BSM_ALIVE * BSM_PAST * 2][2];
    for (uint32_t i = 0; i < b->nemitter; i++) {
        const struct bsm_emitter *e = &b->emitter[i];
        if (e->hand && (int)e->hand != hand + 1) continue;
        struct cloud *c = &v->cloud[i];
        c->seed = 77 * i + 5 * (unsigned)hand + 1;
        c->p = (struct particle *)at;
        at += e->alive * sizeof(struct particle);
        if (e->trail >= 0) { c->past = (void *)at; at += e->alive * sizeof(struct v3[BSM_PAST]); }
        if (e->mat >= 0) { memset(uv, 0, e->alive * 4 * sizeof(*uv)); sheet_make(&v->quads[i], root, m->mat[hand][e->mat], layer, (int)e->alive * 4, cloud_shape(e->alive, idx), idx, (const float (*)[2])uv); }
        if (e->trail >= 0) { int n = cloud_trail_shape(e->alive, idx, uv); sheet_make(&v->trails[i], root, m->mat[hand][e->trail], layer, (int)e->alive * BSM_PAST * 2, n, idx, (const float (*)[2])uv); }
    }
}

static void moving_draw(struct moving *v, double now, struct v3 eye) {
    const struct bsm *b = &v->m->b;
    if (!v->start || now - v->last > 1) v->start = v->last = now;  // it was hidden: begin anew, as Unity does
    float dt = (float)(now - v->last);
    v->last = now;
    for (uint32_t i = 0; i < b->nnode; i++) {
        if (!v->node[i].obj || (b->node[i].count < 2 && dt > 0)) continue;
        struct motion at = motion_at(&b->node[i], v->m->b.key, now - v->start);
        node_place(v->node[i].obj, &at);
    }
    if (!v->memory.at) return;
    struct m44 local, world;
    CALL(tr_local, void, (void *, struct m44 *), v->root.obj, &local);
    for (uint32_t i = 0; i < b->nemitter; i++) {
        const struct bsm_emitter *e = &b->emitter[i];
        struct cloud *c = &v->cloud[i];
        struct sheet *q = &v->quads[i], *t = &v->trails[i];
        if (!c->p) continue;
        CALL(tr_world, void, (void *, struct m44 *), e->node < 0 ? v->root.obj : v->node[e->node].obj, &world);
        cloud_step(e, c, &world, dt);
        if (bs_alive(q->mesh.obj)) {
            cloud_draw(e, c, &local, eye, ITEMS(struct v3, q->pos.obj), (float (*)[2])ITEMS(float, q->uv.obj), (uint8_t (*)[4])ITEMS(uint8_t, q->color.obj));
            CALL(mesh_pos, void, (void *, void *), q->mesh.obj, q->pos.obj);
            CALL(mesh_colors, void, (void *, void *), q->mesh.obj, q->color.obj);
            CALL(mesh_uv, void, (void *, void *), q->mesh.obj, q->uv.obj);
        }
        if (bs_alive(t->mesh.obj)) {
            cloud_draw_trails(e, c, &local, eye, ITEMS(struct v3, t->pos.obj), (uint8_t (*)[4])ITEMS(uint8_t, t->color.obj));
            CALL(mesh_pos, void, (void *, void *), t->mesh.obj, t->pos.obj);
            CALL(mesh_colors, void, (void *, void *), t->mesh.obj, t->color.obj);
        }
    }
}

// Once per frame.
static void all_moving_draw(double now, struct v3 eye) {
    for (int i = 0; i < 10; i++) {
        struct moving *v = &g_moving[i];
        if (!v->m) continue;
        if (!bs_alive(v->root.obj)) moving_free(v);  // it went away with its scene
        else if (shown(v->root.obj)) moving_draw(v, now, eye);
    }
}
