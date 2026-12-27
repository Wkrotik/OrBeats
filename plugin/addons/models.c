// Custom Models: your own sabers, notes, stages and character in songs and in the menu, picked in the Mods page. Visual only.
// The app converts models for the PC to .bsm files and puts them into the folders of folders.h.
// What a stage hides, and how sabers are coloured, follows the PC mods CustomPlatforms and CustomSabersLite.
// SPDX-License-Identifier: GPL-3.0-only
#define ADDON "MODELS"
#include "base.h"
#include "body.h"
#include "motion.h"
#include "particles.h"

#define CHOICE "models.txt"
#define CHOICE_STAGES "stages.txt"
#define CHOICE_BODY "character.txt"
#define CHOICE_NOTES "notes.txt"
enum { SABER, STAGE, CHARACTER, NOTES, KINDS };
enum { LAYER_SABER = 12, LAYER_STAGE = 14 };  // the layers of the game's own sabers and stages
enum { LAYER_AVATAR = 10, LAYER_OUTSIDE = 3 };  // the headset sees the first. The second is free in the game and seen by no camera

struct color { float r, g, b, a; };

// ---------------------------------------------------------------- game functions and fields

#define METHODS(X) \
    X(obj_destroy, "UnityEngine.Object", "Destroy", 1) \
    X(obj_flags, "UnityEngine.Object", "set_hideFlags", 1) \
    X(obj_name, "UnityEngine.Object", "get_name", 0) \
    X(all_of_type, "UnityEngine.Resources", "FindObjectsOfTypeAll", 1) \
    X(shader_id, "UnityEngine.Shader", "PropertyToID", 1) \
    X(mat_new, "UnityEngine.Material", "CreateWithShader", 2) \
    X(mat_keywords, "UnityEngine.Material", "set_shaderKeywords", 1) \
    X(mat_queue, "UnityEngine.Material", "set_renderQueue", 1) \
    X(mat_color, "UnityEngine.Material", "set_color", 1) \
    X(mat_float, "UnityEngine.Material", "SetFloatImpl", 2) \
    X(mat_tex, "UnityEngine.Material", "SetTextureImpl", 2) \
    X(tex_new, "UnityEngine.Texture2D", ".ctor", 2) \
    X(tex_white, "UnityEngine.Texture2D", "get_whiteTexture", 0) \
    X(tex_load, "UnityEngine.ImageConversion", "LoadImage", 2) \
    X(tex_sharp, "UnityEngine.Texture", "set_anisoLevel", 1) \
    X(mesh_new, "UnityEngine.Mesh", ".ctor", 0) \
    X(mesh_pos, "UnityEngine.Mesh", "set_vertices", 1) \
    X(mesh_uv, "UnityEngine.Mesh", "set_uv", 1) \
    X(mesh_colors, "UnityEngine.Mesh", "set_colors32", 1) \
    X(mesh_idx, "UnityEngine.Mesh", "set_triangles", 1) \
    X(mesh_bounds, "UnityEngine.Mesh", "RecalculateBounds", 0) \
    X(filter_original, "UnityEngine.MeshFilter", "get_sharedMesh", 0) \
    X(filter_mesh, "UnityEngine.MeshFilter", "set_sharedMesh", 1) \
    X(rend_mat, "UnityEngine.Renderer", "set_sharedMaterial", 1) \
    X(go_new, "UnityEngine.GameObject", ".ctor", 1) \
    X(rend_enable, "UnityEngine.Renderer", "set_enabled", 1) \
    X(go_add, "UnityEngine.GameObject", "AddComponent", 1) \
    X(go_active, "UnityEngine.GameObject", "SetActive", 1) \
    X(go_layer, "UnityEngine.GameObject", "set_layer", 1) \
    X(go_tr, "UnityEngine.GameObject", "get_transform", 0) \
    X(enable, "UnityEngine.Behaviour", "set_enabled", 1) \
    X(comp_tr, "UnityEngine.Component", "get_transform", 0) \
    X(comp_go, "UnityEngine.Component", "get_gameObject", 0) \
    X(comp_children, "UnityEngine.Component", "GetComponentsInChildren", 2) \
    X(tr_parent, "UnityEngine.Transform", "SetParent", 2) \
    X(tr_get_parent, "UnityEngine.Transform", "get_parent", 0) \
    X(tr_find, "UnityEngine.Transform", "Find", 1) \
    X(tr_count, "UnityEngine.Transform", "get_childCount", 0) \
    X(tr_child, "UnityEngine.Transform", "GetChild", 1) \
    X(tr_world, "UnityEngine.Transform", "get_localToWorldMatrix_Injected", 1) \
    X(tr_local, "UnityEngine.Transform", "get_worldToLocalMatrix_Injected", 1) \
    X(tr_pos, "UnityEngine.Transform", "get_position_Injected", 1) \
    X(go_shown, "UnityEngine.GameObject", "get_activeInHierarchy", 0) \
    X(go_on, "UnityEngine.GameObject", "get_activeSelf", 0) \
    X(go_scene, "UnityEngine.GameObject", "get_scene_Injected", 1) \
    X(go_get_layer, "UnityEngine.GameObject", "get_layer", 0) \
    X(mesh_set_bounds, "UnityEngine.Mesh", "set_bounds_Injected", 1) \
    X(mesh_dynamic, "UnityEngine.Mesh", "MarkDynamic", 0) \
    X(cam_main, "UnityEngine.Camera", "get_main", 0) \
    X(frame, "UnityEngine.Time", "get_frameCount", 0) \
    X(cam_mask, "UnityEngine.Camera", "get_cullingMask", 0) \
    X(cam_set_mask, "UnityEngine.Camera", "set_cullingMask", 1) \
    X(mesh_weights, "UnityEngine.Mesh", "set_boneWeights", 1) \
    X(mesh_bind, "UnityEngine.Mesh", "set_bindposes", 1) \
    X(skin_mesh, "UnityEngine.SkinnedMeshRenderer", "set_sharedMesh", 1) \
    X(skin_bones, "UnityEngine.SkinnedMeshRenderer", "set_bones", 1) \
    X(skin_always, "UnityEngine.SkinnedMeshRenderer", "set_updateWhenOffscreen", 1) \
    X(tr_rot, "UnityEngine.Transform", "get_rotation_Injected", 1) \
    X(tr_place, "UnityEngine.Transform", "SetPositionAndRotation_Injected", 2) \
    X(tr_place_in, "UnityEngine.Transform", "SetLocalPositionAndRotation_Injected", 2) \
    X(tr_scale, "UnityEngine.Transform", "set_localScale_Injected", 1) \
    X(hand_node, "VRController", "get_node", 0) \
    X(saber_type, "Saber", "get_saberType", 0) \
    X(saber_color, "ColorManager", "ColorForSaberType", 1)
#define X(id, cls, name, argc) static BsMethod *m_##id;
METHODS(X)
#undef X
#define CALL(id, ret, types, ...) BS_CODE(m_##id, ret, BS_ARGS types)(__VA_ARGS__, m_##id)
#define BS_ARGS(...) __VA_ARGS__
#define CALL_STATIC(id, ret) ((ret (*)(const BsMethod *))*(void *const *)m_##id)(m_##id)

#define FIELDS(X) \
    X(saber_colors, "SaberModelController", "_colorManager") \
    X(saber_trail, "SaberModelController", "_saberTrail") \
    X(trail_time, "SaberTrail", "_trailDuration") \
    X(light_colors, "LightWithIdManager", "_colors") \
    X(rings, "TrackLaneRingsManager", "_rings") \
    X(handle_colors, "SetSaberGlowColor", "_colorManager") \
    X(cut_saber, "NoteCutInfo", "saberType") \
    X(head_pos, "PlayerTransforms", "_headWorldPos") \
    X(head_rot, "PlayerTransforms", "_headWorldRot") \
    X(level_key, "StandardLevelScenesTransitionSetupDataSO", "<beatmapKey>k__BackingField") \
    X(key_kind, "BeatmapKey", "beatmapCharacteristic") \
    X(key_level, "BeatmapKey", "levelId") \
    X(note_colors, "ColorNoteVisuals", "_colorManager") \
    X(note_arrows, "ColorNoteVisuals", "_arrowMeshRenderers") \
    X(note_circles, "ColorNoteVisuals", "_circleMeshRenderers") \
    X(note_data, "NoteController", "_noteData") \
    X(note_look, "GameNoteController", "_noteVisualModifierType") \
    X(note_kind, "GameNoteController", "_gameplayType") \
    X(link_look, "BurstSliderGameNoteController", "_noteVisualModifierType") \
    X(data_color, "NoteData", "<colorType>k__BackingField") \
    X(data_way, "NoteData", "<cutDirection>k__BackingField") \
    X(kind_turns, "BeatmapCharacteristicSO", "_containsRotationEvents")
#define X(id, cls, name) static int f_##id;
FIELDS(X)
#undef X

#define CLASSES(X) \
    X(shader, "UnityEngine.Shader") X(material, "UnityEngine.Material") X(texture, "UnityEngine.Texture2D") X(mesh, "UnityEngine.Mesh") \
    X(go, "UnityEngine.GameObject") X(filter, "UnityEngine.MeshFilter") X(renderer, "UnityEngine.MeshRenderer") \
    X(controller, "VRController") X(handle_glow, "SetSaberGlowColor") X(menu_env, "MenuEnvironmentManager") X(ring_manager, "TrackLaneRingsManager") X(vec3, "UnityEngine.Vector3") X(vec2, "UnityEngine.Vector2") \
    X(skinned, "UnityEngine.SkinnedMeshRenderer") X(transform, "UnityEngine.Transform") X(matrix, "UnityEngine.Matrix4x4") \
    X(weight, "UnityEngine.BoneWeight") X(player, "PlayerTransforms") X(setup, "StandardLevelScenesTransitionSetupDataSO") \
    X(note_game, "GameNoteController") X(note_link, "BurstSliderGameNoteController") \
    X(color32, "UnityEngine.Color32") X(int, "System.Int32") X(byte, "System.Byte") X(string, "System.String")
#define X(id, cls) static BsClass *k_##id;
CLASSES(X)
#undef X

static int array_len(void *a) { return a ? BS_FIELD(int, a, 0x18) : 0; }
#define ITEMS(type, a) (&BS_FIELD(type, a, 0x20))

static void *type_of(BsClass *k) { return il2cpp_type_get_object(il2cpp_class_get_type(k)); }

static void *array_of(BsClass *k, size_t count, const void *data, size_t size) {
    void *a = il2cpp_array_new(k, count);
    if (a && data) memcpy(ITEMS(char, a), data, count * size);
    return a;
}

static void name_of(void *obj, char *out, size_t size) {
    void *s = obj ? CALL(obj_name, void *, (void *), obj) : NULL;
    size_t n = 0;
    if (s) for (int len = BS_FIELD(int, s, 0x10); n < size - 1 && (int)n < len; n++) out[n] = (char)BS_FIELD(uint16_t, s, 0x14 + 2 * n);
    out[n] = 0;
}

static void *component_children(void *component, BsClass *k) {
    return CALL(comp_children, void *, (void *, void *, bool), component, type_of(k), true);
}

// ---------------------------------------------------------------- files and what is chosen

static struct bs_pick g_pick[KINDS] = {
    { .folder = ORB_SABERS, .ending = ".bsm", .none = ORB_DEFAULT },
    { .folder = ORB_STAGES, .ending = ".bsm", .none = ORB_DEFAULT, .more = { ORB_ANY_STAGE } },
    { .folder = ORB_CHARACTERS, .ending = ".bsm", .none = ORB_NO_CHARACTER },
    { .folder = ORB_NOTES, .ending = ".bsm", .none = ORB_DEFAULT },
};
static struct bs_pick g_no_more;  // the choice of notes is the only one in its file
static struct bs_pick g_unseen;  // not a file: "hidden" when the headset does not show the character

// As on PC, there can be another stage in the menu and in songs that turn the player around.
static struct bs_pick g_stage_menu = { .folder = ORB_STAGES, .ending = ".bsm", .none = ORB_AS_IN_SONGS, .more = { ORB_NO_STAGE, ORB_ANY_STAGE } };
static struct bs_pick g_stage_turn = { .folder = ORB_STAGES, .ending = ".bsm", .none = ORB_AS_IN_SONGS, .more = { ORB_NO_STAGE, ORB_ANY_STAGE } };
static char g_stage_now[BS_NAME];  // The one for where the player is. Empty: the game's own.

static void saber_value(char *out, size_t size) { bs_pick_value(&g_pick[SABER], out, size); }
static void stage_value(char *out, size_t size) { bs_pick_value(&g_pick[STAGE], out, size); }
static int g_menu_wait;  // frames until the menu shows what is picked
static void step(int what, int direction) {
    bs_pick_step(&g_pick[what], direction);
    bs_picks_save(CHOICE, &g_pick[SABER], &g_pick[STAGE]);
    g_menu_wait = 2;  // at once: one frame to take the old one away, then the new one
}
static void saber_step(int direction) { step(SABER, direction); }
static void stage_step(int direction) { step(STAGE, direction); }
static void stages_step(struct bs_pick *p, int direction) {
    bs_pick_step(p, direction);
    bs_picks_save(CHOICE_STAGES, &g_stage_menu, &g_stage_turn);
    g_menu_wait = 2;
}
static void menu_stage_value(char *out, size_t size) { bs_pick_value(&g_stage_menu, out, size); }
static void menu_stage_step(int direction) { stages_step(&g_stage_menu, direction); }
static void turn_stage_value(char *out, size_t size) { bs_pick_value(&g_stage_turn, out, size); }
static void turn_stage_step(int direction) { stages_step(&g_stage_turn, direction); }
static void notes_value(char *out, size_t size) { bs_pick_value(&g_pick[NOTES], out, size); }
static void notes_step(int direction) {  // the next song shows them
    bs_pick_step(&g_pick[NOTES], direction);
    bs_picks_save(CHOICE_NOTES, &g_pick[NOTES], &g_no_more);
}
static void character_remove(void);
static void character_value(char *out, size_t size) { bs_pick_value(&g_pick[CHARACTER], out, size); }
static void character_step(int direction) {
    if (direction) bs_pick_step(&g_pick[CHARACTER], direction);
    bs_picks_save(CHOICE_BODY, &g_pick[CHARACTER], &g_unseen);
    character_remove();  // the next frame shows the new one
}
static void seen_value(char *out, size_t size) { snprintf(out, size, g_unseen.now[0] ? "Off" : "On"); }
static void seen_step(int direction) {
    (void)direction;
    strcpy(g_unseen.now, g_unseen.now[0] ? "" : "hidden");
    character_step(0);
}
void models_defaults(void) {
    g_pick[NOTES].now[0] = 0;
    bs_picks_save(CHOICE_NOTES, &g_pick[NOTES], &g_no_more);
    g_pick[SABER].now[0] = g_pick[STAGE].now[0] = g_stage_menu.now[0] = g_stage_turn.now[0] = 0;
    g_pick[CHARACTER].now[0] = g_unseen.now[0] = 0;
    bs_picks_save(CHOICE, &g_pick[SABER], &g_pick[STAGE]);
    bs_picks_save(CHOICE_STAGES, &g_stage_menu, &g_stage_turn);
    character_step(0);  // Save and remove the old character as for an ordinary change.
    g_menu_wait = 2;
}
BS_SETTINGS(models_settings, ORB_MOD_MODELS, { ORB_SABERS_ROW, saber_value, saber_step, false }, { ORB_NOTES_ROW, notes_value, notes_step, false }, { ORB_STAGE_ROW, stage_value, stage_step, false },
            { ORB_MENU_STAGE_ROW, menu_stage_value, menu_stage_step, false }, { ORB_TURN_STAGE_ROW, turn_stage_value, turn_stage_step, false },
            { ORB_CHARACTER_ROW, character_value, character_step, false }, { ORB_BODY_ROW, seen_value, seen_step, true });

// ---------------------------------------------------------------- models

// Memory outside of the game's own heap, which is nearly full.
struct room { void *at; size_t size; };
static bool room_get(struct room *r, size_t size) {
    r->size = (size + 0x3FFF) & ~(size_t)0x3FFF;
    r->at = NULL;
    if (sceKernelMmap(0, r->size, 3, 0x1000 | 0x2, -1, 0, &r->at) >= 0 && r->at) return true;
    r->at = NULL;
    return false;
}
static void room_free(struct room *r) {
    if (r->at) sceKernelMunmap(r->at, r->size);
    r->at = NULL;
}

struct model {
    char name[BS_NAME];
    struct bsm b;                 // its pointers into the file are only valid while loading
    void *mat[2][BSM_MAT];        // one set per hand, because each hand has its colour
    void *mesh[BSM_MESH];
    void *kept[BSM_TEX + 2 * BSM_MAT + BSM_MESH];
    uint32_t handle[BSM_TEX + 2 * BSM_MAT + BSM_MESH];
    int nkept;
    struct room keys;             // of the moving parts
    bool colored[2];              // notes: this hand has its colours,
    struct color now[2];          // and these are they
};
static struct model g_model[KINDS];
static unsigned g_stage_loads;  // The menu keeps its stage during a song. When another one was loaded, its parts are gone.

// Keeps an object when the game changes scenes.
static void *keep(struct model *m, void *obj) {
    CALL(obj_flags, void, (void *, int), obj, 32);  // DontUnloadUnusedAsset
    m->kept[m->nkept] = obj;
    m->handle[m->nkept++] = il2cpp_gchandle_new(obj, false);
    return obj;
}

static void moving_forget(const struct model *m);
static void model_free(struct model *m) {
    moving_forget(m);
    room_free(&m->keys);
    for (int i = 0; i < m->nkept; i++) {
        if (bs_alive(m->kept[i])) CALL(obj_destroy, void, (void *), m->kept[i]);
        il2cpp_gchandle_free(m->handle[i]);
    }
    memset(m, 0, sizeof(*m));
}

// The game's shader for sprites and particles: texture x vertex colour x colour, not lit, any kind of blending.
// Of its many variants the game contains only those it uses, and this keyword list is one of them.
static void *particle_shader(void) {
    static void *shader;
    if (bs_alive(shader)) return shader;
    void *all = CALL(all_of_type, void *, (void *), type_of(k_shader));
    for (int i = 0; i < array_len(all); i++) {
        char name[64];
        void *s = ITEMS(void *, all)[i];
        name_of(s, name, sizeof(name));
        if (strcmp(name, "Custom/CustomParticles")) continue;
        il2cpp_gchandle_new(s, false);
        return shader = s;
    }
    bs_log("NOT FOUND shader Custom/CustomParticles among %d", array_len(all));
    return NULL;
}

static void set_float(void *mat, const char *name, float value) {
    int id = CALL(shader_id, int, (void *), il2cpp_string_new(name));
    CALL(mat_float, void, (void *, int, float), mat, id, value);
}

static void *make_material(const struct bsm_mat *m, void *shader, void *tex) {
    void *mat = il2cpp_object_new(k_material);
    CALL(mat_new, void, (void *, void *), mat, shader);
    static const char *const words[] = { "A", "DISTORTION_TARGET_MAIN", "TEXTURE_COLOR", "VERTEX_COLOR", "_DISSOLVE_GRID_NONE",
                                         "_MASK2BLEND_MULTIPLY", "_MASKBLEND_MULTIPLY", "__SOURCE_" };
    enum { WORDS = sizeof(words) / sizeof(*words) };
    void *list = il2cpp_array_new(k_string, WORDS);
    for (int i = 0; i < WORDS; i++) BS_SET_ITEM(list, i, il2cpp_string_new(words[i]));
    CALL(mat_keywords, void, (void *, void *), mat, list);
    // The shader multiplies the colour by alpha itself. The alpha that reaches the screen is how much it glows.
    bool solid = m->kind == BSM_MATTE || m->kind == BSM_GLOW, glows = m->glow > 0 && m->kind != BSM_MATTE;
    set_float(mat, "_BlendSrcFactor", 1);
    set_float(mat, "_BlendDstFactor", solid ? 0 : m->kind == BSM_ADD ? 1 : 10);  // 10: one minus alpha
    set_float(mat, "_BlendSrcFactorA", glows);
    set_float(mat, "_BlendDstFactorA", solid ? 0 : m->kind == BSM_ADD ? 1 : 10);
    set_float(mat, "_CustomZWrite", solid);
    set_float(mat, "_CullMode", (float)(m->custom >> 4 & 3));
    CALL(mat_queue, void, (void *, int), mat, solid ? 2000 : 3000);
    int id = CALL(shader_id, int, (void *), il2cpp_string_new("_MainTex"));
    CALL(mat_tex, void, (void *, int, void *), mat, id, tex);
    return mat;
}

static void set_color(void *mat, const struct bsm_mat *m, struct color c) {
    if (m->kind == BSM_MATTE) c.a = 1;
    if (m->kind == BSM_GLOW) {  // alpha is the glow here, so undo what it does to the colour
        c.a = m->glow > 0.05f ? m->glow : 1;
        c.r /= c.a; c.g /= c.a; c.b /= c.a;
    }
    CALL(mat_color, void, (void *, struct color), mat, c);
}

static void *make_mesh(const struct bsm_mesh *s, const struct bsm_body *body) {
    void *mesh = il2cpp_object_new(k_mesh);
    CALL(mesh_new, void, (void *), mesh);
    CALL(mesh_pos, void, (void *, void *), mesh, array_of(k_vec3, s->nvert, s->pos, 12));
    CALL(mesh_uv, void, (void *, void *), mesh, array_of(k_vec2, s->nvert, s->uv, 8));
    CALL(mesh_colors, void, (void *, void *), mesh, array_of(k_color32, s->nvert, s->color, 4));
    CALL(mesh_idx, void, (void *, void *), mesh, array_of(k_int, s->nidx, s->idx, 4));
    CALL(mesh_bounds, void, (void *), mesh);
    if (!s->skin) return mesh;
    void *weights = il2cpp_array_new(k_weight, s->nvert), *bind = il2cpp_array_new(k_matrix, BSM_BONES);
    struct weight { float share[4]; int32_t bone[4]; } *w = (void *)ITEMS(char, weights);
    struct m44 *m = (void *)ITEMS(char, bind);
    for (uint32_t i = 0; i < s->nvert; i++)
        for (int j = 0; j < 4; j++) { w[i].bone[j] = s->skin[i][j]; w[i].share[j] = s->skin[i][4 + j] / 255.0f; }
    for (int i = 0; i < BSM_BONES; i++)
        m[i] = (struct m44){ { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -body->rest[i][0], -body->rest[i][1], -body->rest[i][2], 1 } };
    CALL(mesh_weights, void, (void *, void *), mesh, weights);
    CALL(mesh_bind, void, (void *, void *), mesh, bind);
    return mesh;
}

static const char *model_build(struct model *m, int what, const uint8_t *data, size_t len) {
    const char *wrong = bsm_read(&m->b, data, len);
    if (wrong) return wrong;
    if ((int)m->b.kind != what) return "this file belongs in another folder: sabers, notes, stages or characters";
    void *shader = particle_shader(), *tex[BSM_TEX];
    void *white = CALL_STATIC(tex_white, void *);
    if (!shader || !white) return "the game's shader is not loaded";
    for (uint32_t i = 0; i < m->b.ntex; i++) {
        tex[i] = il2cpp_object_new(k_texture);
        CALL(tex_new, void, (void *, int, int), tex[i], 2, 2);
        keep(m, tex[i]);
        void *png = array_of(k_byte, m->b.tex[i].size, m->b.tex[i].png, 1);
        if (!CALL(tex_load, bool, (void *, void *), tex[i], png)) return "a texture does not open";
        CALL(tex_sharp, void, (void *, int), tex[i], 8);  // Blades and floors are seen at flat angles, where pictures blur without it.
    }
    for (int hand = 0; hand < (what == SABER || what == NOTES ? 2 : 1); hand++) {
        for (uint32_t i = 0; i < m->b.nmat; i++) {
            const struct bsm_mat *s = &m->b.mat[i];
            m->mat[hand][i] = keep(m, make_material(s, shader, s->tex < 0 ? white : tex[s->tex]));
            set_color(m->mat[hand][i], s, (struct color){ s->color[0], s->color[1], s->color[2], s->color[3] });
        }
    }
    for (uint32_t i = 0; i < m->b.nmesh; i++) m->mesh[i] = keep(m, make_mesh(&m->b.mesh[i], &m->b.body));
    for (uint32_t i = 0; what == CHARACTER && i < m->b.nmat; i++) {  // hair and clothes with holes have to hide what is behind them
        if (m->b.mat[i].kind != BSM_BLEND) continue;
        set_float(m->mat[0][i], "_CustomZWrite", 1);
        CALL(mat_queue, void, (void *, int), m->mat[0][i], 2450);
    }
    for (uint32_t i = 0; i < m->b.nfx; i++)
        for (int hand = 0; hand < (what == SABER || what == NOTES ? 2 : 1); hand++) CALL(mat_queue, void, (void *, int), m->mat[hand][m->b.fx[i].mat], (int)m->b.fx[i].queue);
    if (m->b.nkey) {
        size_t size = m->b.nkey * BSM_KEY * sizeof(float);
        if (!room_get(&m->keys, size)) return "not enough memory";
        m->b.key = memcpy(m->keys.at, m->b.key, size);
    }
    return NULL;
}

static void sabers_remove(void);
static void notes_forget(void);

// The chosen model, or NULL for the game's own. The file is mapped, because the game's own heap is nearly full.
static struct model *chosen(int what) {
    struct model *m = &g_model[what];
    const char *now = what == STAGE ? g_stage_now : g_pick[what].now;
    if (!now[0]) return NULL;
    if (!strcmp(m->name, now)) return m;
    if (what == STAGE) g_stage_loads++;
    if (what == SABER) sabers_remove();
    if (what == NOTES) notes_forget();
    model_free(m);
    char path[160];
    snprintf(path, sizeof(path), "%s/%s.bsm", g_pick[what].folder, now);
    int fd = sceKernelOpen(path, 0, 0);
    int64_t size = fd < 0 ? -1 : sceKernelLseek(fd, 0, 2);
    const char *wrong = fd < 0 ? "cannot open it" : size <= 0 || size > 64 << 20 ? "empty, or larger than 64 MB" : NULL;
    void *data = NULL;
    size_t room = (size_t)(size + 0x3FFF) & ~(size_t)0x3FFF, len = 0;
    if (!wrong && (sceKernelMmap(0, room, 3, 0x1000 | 0x2, -1, 0, &data) < 0 || !data)) wrong = "not enough memory";
    if (!wrong) {
        int64_t n;
        sceKernelLseek(fd, 0, 0);
        while (len < (size_t)size && (n = (int64_t)sceKernelRead(fd, (char *)data + len, size - len)) > 0) len += n;
        wrong = model_build(m, what, data, len);
        sceKernelMunmap(data, room);
    }
    if (fd >= 0) sceKernelClose(fd);
    if (wrong) { bs_log("NOT USED %s: %s", path, wrong); model_free(m); return NULL; }
    strcpy(m->name, now);
    bs_log("loaded %s: %u textures, %u materials, %u meshes, %u effects, %u moving parts, %u kinds of particles", path, m->b.ntex, m->b.nmat, m->b.nmesh, m->b.nfx, m->b.nnode, m->b.nemitter);
    return m;
}

static void *new_object(const char *name, void *parent, int layer) {
    void *go = il2cpp_object_new(k_go);
    CALL(go_new, void, (void *, void *), go, il2cpp_string_new(name));
    CALL(go_layer, void, (void *, int), go, layer);
    CALL(tr_parent, void, (void *, void *, bool), CALL(go_tr, void *, (void *), go), parent, false);
    return go;
}

// An object that is remembered between frames. The handle keeps its address from being used again.
struct held { void *obj; uint32_t handle; };
static void hold(struct held *h, void *obj) {
    if (h->handle) il2cpp_gchandle_free(h->handle);
    h->obj = obj;
    h->handle = obj ? il2cpp_gchandle_new(obj, false) : 0;
}
static bool shown(void *component) { return bs_alive(component) && CALL(go_shown, bool, (void *), CALL(comp_go, void *, (void *), component)); }

#include "moving.h"

static void *show_model(struct model *m, void *parent, int hand, int layer) {
    void *root = CALL(go_tr, void *, (void *), new_object("CustomModel", parent, layer));
    static void *nodes[BSM_NODES];
    moving_start(m, root, hand, layer, nodes);
    for (uint32_t i = 0; i < m->b.nmesh; i++) {
        const struct bsm_mesh *s = &m->b.mesh[i];
        if (s->hand && (int)s->hand != hand + 1) continue;
        void *go = new_object("Mesh", m->b.mesh_node[i] < 0 ? root : nodes[m->b.mesh_node[i]], layer);
        CALL(filter_mesh, void, (void *, void *), CALL(go_add, void *, (void *, void *), go, type_of(k_filter)), m->mesh[i]);
        CALL(rend_mat, void, (void *, void *), CALL(go_add, void *, (void *, void *), go, type_of(k_renderer)), m->mat[hand][s->mat]);
    }
    return root;
}

static void hide_component(void *component) {
    if (bs_alive(component)) CALL(go_active, void, (void *, bool), CALL(comp_go, void *, (void *), component), false);
}

#include "notes.h"

static struct held g_lights, g_menu_lights;  // the light managers of the level being played and of the menu
static void *g_last_lights;                  // the one that is running

// ---------------------------------------------------------------- the character

static struct held g_body, g_bone[BSM_BONES], g_player;  // our character with its bones; the game's own idea of the player
static struct held g_hands[2][2];     // [in a song][right]: what the hands are in the menu and in a song
static struct body_state g_body_state;
static bool g_body_failed;            // asked once per scene, or the log would fill up

static void character_remove(void) {
    if (bs_alive(g_body.obj)) CALL(obj_destroy, void, (void *), CALL(comp_go, void *, (void *), g_body.obj));
    hold(&g_body, NULL);
    g_body_failed = false;
}

static void character_make(const struct model *m) {
    hold(&g_body, CALL(go_tr, void *, (void *), new_object("CustomCharacter", NULL, LAYER_OUTSIDE)));
    void *bones = il2cpp_array_new(k_transform, BSM_BONES);
    for (int i = 0; i < BSM_BONES; i++) {
        hold(&g_bone[i], CALL(go_tr, void *, (void *), new_object("Bone", g_body.obj, LAYER_OUTSIDE)));
        BS_SET_ITEM(bones, i, g_bone[i].obj);
    }
    for (uint32_t i = 0; i < m->b.nmesh; i++) {
        // The face would be in front of the player's own eyes.
        void *go = new_object("Mesh", g_body.obj, m->b.mesh[i].hand || g_unseen.now[0] ? LAYER_OUTSIDE : LAYER_AVATAR);
        void *skin = CALL(go_add, void *, (void *, void *), go, type_of(k_skinned));
        CALL(skin_mesh, void, (void *, void *), skin, m->mesh[i]);
        CALL(skin_bones, void, (void *, void *), skin, bones);
        CALL(skin_always, void, (void *, bool), skin, true);
        CALL(rend_mat, void, (void *, void *), skin, m->mat[0][m->b.mesh[i].mat]);
    }
    bs_log("character is %s", m->name);
}

static struct bsm_pose pose_of(void *component) {
    struct bsm_pose at;
    void *tr = CALL(comp_tr, void *, (void *), component);
    CALL(tr_pos, void, (void *, struct v3 *), tr, (struct v3 *)at.p);
    CALL(tr_rot, void, (void *, float *), tr, at.q);
    return at;
}

// Finds the player in a song that has just started. A replay writes the recorded head there, so the character plays it too.
static void character_scene(bool song) {
    hold(&g_player, NULL);
    g_body_failed = false;
    void *all = song ? CALL(all_of_type, void *, (void *), type_of(k_player)) : NULL;
    for (int i = 0; i < array_len(all); i++) if (shown(ITEMS(void *, all)[i])) hold(&g_player, ITEMS(void *, all)[i]);
}

// Once per frame, after the hands have moved. `camera` is the headset.
static void character_draw(void *camera, bool song, double now) {
    static double before;
    float dt = (float)(now - before);
    before = now;
    if (!g_pick[CHARACTER].now[0] || g_body_failed) return;
    void *left = g_hands[song][0].obj, *right = g_hands[song][1].obj;
    if (!bs_alive(camera) || !shown(left) || !shown(right)) return;  // paused or loading: it stands still
    struct bsm_pose in[3] = { pose_of(camera), pose_of(left), pose_of(right) };
    struct v3 eye = v3_of(in[0].p);
    if (bs_alive(g_player.obj)) {
        memcpy(in[0].p, &BS_FIELD(float, g_player.obj, f_head_pos), 12);
        memcpy(in[0].q, &BS_FIELD(float, g_player.obj, f_head_rot), 16);
    }
    struct model *m = chosen(CHARACTER);
    if (!m) { g_body_failed = true; return; }
    if (!shown(g_body.obj)) { character_remove(); character_make(m); }  // it goes away with the scene it was made in
    struct body_bone bone[BSM_BONES];
    float size = body_solve(&m->b.body, &g_body_state, in, dt, bone);
    CALL(tr_scale, void, (void *, const struct v3 *), g_body.obj, &(struct v3){ size, size, size });
    for (int i = 0; i < BSM_BONES; i++) CALL(tr_place, void, (void *, const struct v3 *, const struct quat4 *), g_bone[i].obj, &bone[i].p, &bone[i].q);
    // Seen from outside, as in a third person replay, the headset has to show the face too.
    bool outside = v3_len(v3_sub(eye, v3_of(in[0].p))) > 0.4f;
    int mask = CALL(cam_mask, int, (void *), camera), want = outside ? mask | 1 << LAYER_OUTSIDE : mask & ~(1 << LAYER_OUTSIDE);
    if (mask != want) CALL(cam_set_mask, void, (void *, int), camera, want);
}

// ---------------------------------------------------------------- sabers and their effects

struct live_fx { struct held mesh, pos, color; float state[BSM_DRIVERS]; struct sparks *sparks; };
static struct live {  // one saber that is on show
    struct held root;
    int hand;
    float color[3], speed;
    struct track track;
    struct live_fx fx[BSM_FX];
} g_live[8];  // two each in the song, in its pause menu and in the main menu, and two to spare
static struct sparks g_sparks[8][2];
static bool g_cut[2];  // this hand has just cut a note

static void live_free(struct live *l) {
    if (bs_alive(l->root.obj)) CALL(obj_destroy, void, (void *), CALL(comp_go, void *, (void *), l->root.obj));
    hold(&l->root, NULL);
    for (int i = 0; i < BSM_FX; i++) {
        if (bs_alive(l->fx[i].mesh.obj)) CALL(obj_destroy, void, (void *), l->fx[i].mesh.obj);
        hold(&l->fx[i].mesh, NULL); hold(&l->fx[i].pos, NULL); hold(&l->fx[i].color, NULL);
    }
    memset(l, 0, sizeof(*l));
}

static void sabers_remove(void) { for (int i = 0; i < 8; i++) if (g_live[i].root.obj) live_free(&g_live[i]); }

static void live_fx_start(struct live_fx *x, const struct bsm_fx *f, void *root, void *mat, int layer) {
    static int32_t idx[FX_ROWS * BSM_FX_COLS * 6 > FX_SPARKS * 6 ? FX_ROWS * BSM_FX_COLS * 6 : FX_SPARKS * 6];
    static float uv[FX_VERTS][2];
    int nidx = fx_shape(f, idx, uv), n = f->kind == BSM_SPARKS ? FX_SPARKS * 4 : FX_ROWS * BSM_FX_COLS;
    void *mesh = il2cpp_object_new(k_mesh);
    hold(&x->mesh, mesh);
    hold(&x->pos, il2cpp_array_new(k_vec3, n));
    hold(&x->color, il2cpp_array_new(k_color32, n));
    CALL(mesh_new, void, (void *), mesh);
    CALL(mesh_dynamic, void, (void *), mesh);
    CALL(mesh_pos, void, (void *, void *), mesh, x->pos.obj);
    CALL(mesh_uv, void, (void *, void *), mesh, array_of(k_vec2, n, uv, 8));
    CALL(mesh_colors, void, (void *, void *), mesh, x->color.obj);
    CALL(mesh_idx, void, (void *, void *), mesh, array_of(k_int, nidx, idx, 4));
    float bounds[6] = { 0, 0, 0, 100, 100, 100 };  // it moves too much to measure it every frame
    CALL(mesh_set_bounds, void, (void *, float *), mesh, bounds);
    void *go = new_object("Effect", root, layer);
    CALL(filter_mesh, void, (void *, void *), CALL(go_add, void *, (void *, void *), go, type_of(k_filter)), mesh);
    CALL(rend_mat, void, (void *, void *), CALL(go_add, void *, (void *, void *), go, type_of(k_renderer)), mat);
}

// Puts the model with its effects on a saber or controller. `colors` is the game's ColorManager.
static void show_saber(struct model *m, void *parent, int hand, void *colors, int layer) {
    struct color c = hand ? (struct color){ 0.157f, 0.557f, 0.824f, 1 } : (struct color){ 0.784f, 0.078f, 0.078f, 1 };
    if (colors) c = CALL(saber_color, struct color, (void *, int), colors, hand);
    for (uint32_t i = 0; i < m->b.nmat; i++) {
        const struct bsm_mat *s = &m->b.mat[i];
        if (s->custom & 1) set_color(m->mat[hand][i], s, (struct color){ c.r, c.g, c.b, s->color[3] });
    }
    void *root = show_model(m, parent, hand, layer);
    int n = 0;
    while (n < 8 && bs_alive(g_live[n].root.obj)) n++;
    if (n == 8) { bs_log("too many sabers, this one has no effects"); return; }
    struct live *l = &g_live[n];
    live_free(l);
    hold(&l->root, root);
    l->hand = hand;
    l->color[0] = c.r; l->color[1] = c.g; l->color[2] = c.b;
    memset(g_sparks[n], 0, sizeof(g_sparks[n]));
    int pools = 0;
    for (uint32_t i = 0; i < m->b.nfx; i++) {
        const struct bsm_fx *f = &m->b.fx[i];
        if (f->hand && (int)f->hand != hand + 1) continue;
        if (f->kind == BSM_SPARKS && pools == 2) continue;
        if (f->kind == BSM_SPARKS) l->fx[i].sparks = &g_sparks[n][pools++];
        live_fx_start(&l->fx[i], f, root, m->mat[hand][f->mat], layer);
    }
}

static void live_draw(struct live *l, double now, struct v3 eye) {
    const struct model *m = &g_model[SABER];
    struct track *k = &l->track;
    struct m44 world, local;
    CALL(tr_world, void, (void *, struct m44 *), l->root.obj, &world);
    CALL(tr_local, void, (void *, struct m44 *), l->root.obj, &local);
    double before = k->count ? k->t[k->newest] : now;
    track_add(k, now, &world);
    struct fx_input in = { .time = now, .dt = k->count > 1 ? (float)(now - before) : 0 };
    if (in.dt > 0) {
        float speed = v3_len(v3_sub(track_point(k, 0, (struct v3){ 0, 0, 1 }), track_point(k, in.dt, (struct v3){ 0, 0, 1 }))) / in.dt;
        l->speed += (speed - l->speed) * 0.5f;  // one uneven frame must not flicker
    }
    in.speed = l->speed;
    for (uint32_t i = 0; i < m->b.nfx; i++) {
        struct live_fx *x = &l->fx[i];
        const struct bsm_fx *f = &m->b.fx[i];
        if (!bs_alive(x->mesh.obj)) continue;
        float alpha = 1, scale = 1;
        for (uint32_t d = 0; d < f->ndriver; d++) fx_drive(&f->driver[d], &x->state[d], &in, &alpha, &scale);
        struct v3 *pos = ITEMS(struct v3, x->pos.obj);
        uint8_t (*color)[4] = (void *)ITEMS(uint8_t, x->color.obj);
        if (x->sparks) {
            sparks_step(f, x->sparks, k, &in, alpha, g_cut[l->hand]);
            sparks_draw(f, x->sparks, &local, eye, l->color, pos, color);
        } else fx_trail(f, k, &local, eye, l->color, alpha, scale, pos, color);
        CALL(mesh_pos, void, (void *, void *), x->mesh.obj, x->pos.obj);
        CALL(mesh_colors, void, (void *, void *), x->mesh.obj, x->color.obj);
    }
}

// Once per frame, after the controllers have moved.
static void sabers_draw(void) {
    static int last;
    int frame = CALL_STATIC(frame, int);
    if (frame == last) return;
    last = frame;
    struct v3 eye = { 0, 1.7f, 0 };
    void *camera = CALL_STATIC(cam_main, void *);
    if (bs_alive(camera)) CALL(tr_pos, void, (void *, struct v3 *), CALL(comp_tr, void *, (void *), camera), &eye);
    double now = sceKernelGetProcessTime() / 1e6;
    for (int i = 0; i < 8; i++) {
        struct live *l = &g_live[i];
        if (!l->root.obj) continue;
        if (!bs_alive(l->root.obj)) live_free(l);
        else if (shown(l->root.obj)) live_draw(l, now, eye);
    }
    all_moving_draw(now, eye);
    character_draw(camera, g_last_lights == g_lights.obj, now);
    g_cut[0] = g_cut[1] = false;
}

static void (*o_cut)(void *, void *, void *, int, int, const BsMethod *);
static void hk_cut(void *self, void *info, void *note, int sparkles, int explosions, const BsMethod *method) {
    g_cut[BS_FIELD(int, info, f_cut_saber - 0x10) == 1] = true;  // offsets of a struct count its object header
    o_cut(self, info, note, sparkles, explosions, method);
}

static void (*o_saber_init)(void *, void *, void *, struct color, const BsMethod *);

static void hk_saber_init(void *self, void *parent, void *saber, struct color tint, const BsMethod *method) {
    void *colors = BS_FIELD(void *, self, f_saber_colors), *trail = BS_FIELD(void *, self, f_saber_trail);
    struct model *m = colors && saber ? chosen(SABER) : NULL;
    if (m && trail && m->b.trail > 0) BS_FIELD(float, trail, f_trail_time) = m->b.trail;  // read when the trail starts
    if (m && trail && m->b.trail == 0) CALL(enable, void, (void *, bool), trail, false);
    o_saber_init(self, parent, saber, tint, method);
    if (!saber) return;
    int hand = CALL(saber_type, int, (void *), saber) == 1;
    hold(&g_hands[1][hand], saber);
    if (!m) return;
    void *tr = CALL(comp_tr, void *, (void *), self);
    static const char *const own[] = { "BasicSaber", "FakeGlow0", "FakeGlow1" };  // the trail stays
    for (int i = 0; i < 3; i++) hide_component(CALL(tr_find, void *, (void *, void *), tr, il2cpp_string_new(own[i])));
    show_saber(m, tr, hand, colors, LAYER_SABER);
    bs_log("saber %d is %s", hand, m->name);
}

// The controllers of the menu and of the pause menu: the model takes the place of the game's handle.
static void menu_sabers(void) {
    struct model *m = chosen(SABER);
    void *all = CALL(all_of_type, void *, (void *), type_of(k_controller));
    int count = 0;
    for (int i = 0; i < array_len(all); i++) {
        void *one = ITEMS(void *, all)[i], *tr = CALL(comp_tr, void *, (void *), one);
        void *handle = CALL(tr_find, void *, (void *, void *), tr, il2cpp_string_new("MenuHandle"));
        int scene = 0;
        CALL(go_scene, void, (void *, int *), CALL(comp_go, void *, (void *), one), &scene);
        if (!handle || !scene) continue;  // without a scene it is only a template
        int right = CALL(hand_node, int, (void *), one) == 5;  // XRNode.RightHand
        if (shown(one)) hold(&g_hands[0][right], one);
        if (CALL(tr_find, void *, (void *, void *), tr, il2cpp_string_new("CustomModel"))) continue;
        void *go = CALL(comp_go, void *, (void *), handle);
        CALL(go_active, void, (void *, bool), go, !m);
        if (!m) continue;
        void *glows = component_children(handle, k_handle_glow);
        void *colors = array_len(glows) ? BS_FIELD(void *, ITEMS(void *, glows)[0], f_handle_colors) : NULL;
        show_saber(m, tr, right, colors, CALL(go_get_layer, int, (void *), go));
        count++;
    }
    if (count) bs_log("menu: %d controllers are %s", count, m->name);
}

// ---------------------------------------------------------------- stages

static int g_stage_wait;        // frames until the stage is put in
static bool g_stage_shown;
static void (*o_lights_update)(void *, const BsMethod *);
static void (*o_light_color)(void *, int, struct color, const BsMethod *);

static void stage_light(int id, struct color c) {
    struct model *m = &g_model[STAGE];
    for (uint32_t i = 0; i < m->b.nmat; i++)
        if (m->b.mat[i].light == (uint32_t)id + 1) CALL(mat_color, void, (void *, struct color), m->mat[0][i], c);
}

static void hide_stage(void *env, uint32_t hide) {
    int hidden = 0;
    for (int i = 0, n = CALL(tr_count, int, (void *), env); i < n; i++) {
        void *child = CALL(tr_child, void *, (void *, int), env, i);
        char name[64];
        name_of(child, name, sizeof(name));
        int part = stage_part(name);
        if (part == PART_KEEP || !(hide >> part & 1)) continue;
        if (part == PART_PLATFORM) {  // its own box collider and the feet marks stay
            for (int j = 0, k = CALL(tr_count, int, (void *), child); j < k; j++) {
                void *one = CALL(tr_child, void *, (void *, int), child, j);
                name_of(one, name, sizeof(name));
                if (strcmp(name, "Feet")) hide_component(one);
            }
            continue;
        }
        void *managers = component_children(child, k_ring_manager);  // rings can live outside their manager
        for (int j = 0; j < array_len(managers); j++) {
            void *rings = BS_FIELD(void *, ITEMS(void *, managers)[j], f_rings);
            for (int k = 0; k < array_len(rings); k++) hide_component(ITEMS(void *, rings)[k]);
        }
        if (array_len(component_children(child, k_renderer))) { hide_component(child); hidden++; }
    }
    bs_log("stage: %d parts of the game's stage hidden (%#x)", hidden, hide);
}

static void stage_colors(void *lights) {
    void *colors = BS_FIELD(void *, lights, f_light_colors);  // Nullable<Color>[]: 4 bytes "has a value", then the colour
    for (int i = 0; i < array_len(colors); i++) {
        const char *c = ITEMS(char, colors) + 20 * i;
        if (*c) stage_light(i, *(const struct color *)(c + 4));
    }
}

static void *stage_of(void *lights) { return CALL(tr_get_parent, void *, (void *), CALL(comp_tr, void *, (void *), lights)); }

// What the map asks for. False when it asks for nothing, or that stage is not there.
static bool stage_of_map(void *level, char out[BS_NAME]) {
    static char text[32768];
    char id[96], path[192];
    int n = 0;
    if (!level || !bs_read_text(ORB_MAP_STAGES, text, sizeof(text))) return false;
    for (int len = BS_FIELD(int, level, 0x10); n < len && n < (int)sizeof(id) - 2; n++) id[n] = (char)BS_FIELD(uint16_t, level, 0x14 + 2 * n);
    if (!n) return false;
    id[n++] = ' ', id[n] = 0;
    for (char *line = text; line && *line; line = strchr(line, '\n'), line += line != NULL) {
        if (strncmp(line, id, (size_t)n)) continue;
        size_t len = strcspn(line + n, "\n");
        if (!len || len >= BS_NAME) return false;
        memcpy(out, line + n, len);
        out[len] = 0;
        snprintf(path, sizeof(path), ORB_STAGES "/%s.bsm", out);
        int fd = sceKernelOpen(path, 0, 0);
        if (fd < 0) { bs_log("this map asks for the stage %s, which is not installed", out); return false; }
        sceKernelClose(fd);
        return true;
    }
    return false;
}

// Follows CustomPlatforms: what a map asks for comes first, then the choice for this kind of song.
static void stage_choose(bool song) {
    struct bs_pick *p = song ? &g_pick[STAGE] : &g_stage_menu;
    char asked[BS_NAME];
    void *all = song ? CALL(all_of_type, void *, (void *), type_of(k_setup)) : NULL;
    for (int i = 0; i < array_len(all); i++) {
        char *key = &BS_FIELD(char, ITEMS(void *, all)[i], f_level_key);  // offsets of a struct count its object header
        void *kind = BS_FIELD(void *, key, f_key_kind - 0x10), *level = BS_FIELD(void *, key, f_key_level - 0x10);
        if (!kind || !level) continue;
        if (stage_of_map(level, asked)) { strcpy(g_stage_now, asked); return; }
        if (BS_FIELD(bool, kind, f_kind_turns)) p = &g_stage_turn;
        break;
    }
    if (!p->now[0]) p = &g_pick[STAGE];  // "As in songs"
    if (!strcmp(p->now, ORB_ANY_STAGE)) { if (!bs_pick_any(p, g_stage_now)) g_stage_now[0] = 0; }
    else strcpy(g_stage_now, strcmp(p->now, ORB_NO_STAGE) ? p->now : "");
}

static void stage_start(void *lights) {
    void *env = stage_of(lights);
    stage_choose(true);
    struct model *m = chosen(STAGE);
    if (!m) return;
    hide_stage(env, m->b.hide);
    show_model(m, env, 0, LAYER_STAGE);
    g_stage_shown = true;
    stage_colors(lights);
    bs_log("stage is %s", m->name);
}

// ---------------------------------------------------------------- the menu

static struct held g_menu_env, g_menu_stage;  // the game's menu surroundings, and our stage in them
static char g_menu_stage_name[BS_NAME];
static unsigned g_menu_stage_load;
static uint64_t g_menu_hidden;                // which children of the surroundings are hidden

static void *menu_env(void) {
    if (bs_alive(g_menu_env.obj)) return g_menu_env.obj;
    g_menu_hidden = 0;
    void *all = CALL(all_of_type, void *, (void *), type_of(k_menu_env));
    for (int i = 0; i < array_len(all); i++) {
        void *one = ITEMS(void *, all)[i], *env = CALL(tr_find, void *, (void *, void *), CALL(comp_tr, void *, (void *), one), il2cpp_string_new("DefaultMenuEnvironment"));
        int scene = 0;
        CALL(go_scene, void, (void *, int *), CALL(comp_go, void *, (void *), one), &scene);
        if (env && scene) { hold(&g_menu_env, env); return env; }
    }
    return NULL;
}

static void menu_stage(void *lights) {
    void *env = menu_env();
    if (!env) return;
    stage_choose(false);
    struct model *m = chosen(STAGE);
    if (!m || !bs_alive(g_menu_stage.obj) || strcmp(g_menu_stage_name, m->name) || g_menu_stage_load != g_stage_loads) {
        if (bs_alive(g_menu_stage.obj)) CALL(obj_destroy, void, (void *), CALL(comp_go, void *, (void *), g_menu_stage.obj));
        hold(&g_menu_stage, NULL);
        for (int i = 0, n = CALL(tr_count, int, (void *), env); i < n && i < 64; i++) {
            void *child = CALL(tr_child, void *, (void *, int), env, i), *go = CALL(comp_go, void *, (void *), child);
            char name[64];
            name_of(child, name, sizeof(name));
            if (g_menu_hidden >> i & 1) CALL(go_active, void, (void *, bool), go, true);
            g_menu_hidden &= ~(1ull << i);
            // our own old stage, on its way out; and the floor stays for a stage that has none
            if (!m || !strcmp(name, "CustomModel") || (!strcmp(name, "BasicMenuGround") && !(m->b.hide >> PART_PLATFORM & 1))) continue;
            if (!CALL(go_on, bool, (void *), go)) continue;
            CALL(go_active, void, (void *, bool), go, false);
            g_menu_hidden |= 1ull << i;
        }
        if (!m) return;
        hold(&g_menu_stage, show_model(m, env, 0, CALL(go_get_layer, int, (void *), CALL(comp_go, void *, (void *), env))));
        strcpy(g_menu_stage_name, m->name);
        g_menu_stage_load = g_stage_loads;
        bs_log("menu: stage is %s", m->name);
    }
    for (uint32_t i = 0; i < m->b.nmat; i++)  // the last song has left its colours
        set_color(m->mat[0][i], &m->b.mat[i], (struct color){ m->b.mat[i].color[0], m->b.mat[i].color[1], m->b.mat[i].color[2], m->b.mat[i].color[3] });
    stage_colors(lights);
}

static void menu_frame(void *lights) {
    if (!g_menu_wait) return;
    if (--g_menu_wait == 1) sabers_remove();  // Unity takes them away at the end of the frame
    if (!g_menu_wait) { menu_sabers(); menu_stage(lights); character_scene(false); }
}

static void hk_lights_update(void *self, const BsMethod *method) {
    o_lights_update(self, method);
    if (self != g_lights.obj && self != g_menu_lights.obj) {
        char name[64];
        name_of(stage_of(self), name, sizeof(name));
        bool song = !strcmp(name, "Environment");
        hold(song ? &g_lights : &g_menu_lights, self);
        if (song) {
            g_stage_wait = 3;  // every other object has started and made its rings by then
            g_stage_shown = false;
        }
    }
    if (self == g_menu_lights.obj) {
        if (g_last_lights != self) { notes_forget(); g_menu_wait = 5; }  // the menu has just come (back)
        menu_frame(self);
    } else if (g_stage_wait && !--g_stage_wait) {
        stage_start(self);
        menu_sabers();
        notes_scene();
        character_scene(true);
    }
    g_last_lights = self;
    sabers_draw();
}

static void hk_light_color(void *self, int id, struct color c, const BsMethod *method) {
    o_light_color(self, id, c, method);
    if (self == g_last_lights && (self == g_lights.obj ? g_stage_shown : bs_alive(g_menu_stage.obj))) stage_light(id, c);
}

bool models_start(void) {
    bs_picks_load(CHOICE, &g_pick[SABER], &g_pick[STAGE]);
    bool ok = true;
#define X(id, cls, name, argc) ok &= (m_##id = bs_method(cls, name, argc)) != NULL;
    METHODS(X)
#undef X
#define X(id, cls, name) ok &= (f_##id = bs_field(cls, name)) >= 0;
    FIELDS(X)
#undef X
#define X(id, cls) ok &= (k_##id = bs_class(cls)) != NULL;
    CLASSES(X)
#undef X
    if (!ok) return false;
    bs_picks_load(CHOICE_BODY, &g_pick[CHARACTER], &g_unseen);
    bs_picks_load(CHOICE_NOTES, &g_pick[NOTES], &g_no_more);
    bs_picks_load(CHOICE_STAGES, &g_stage_menu, &g_stage_turn);
    for (int i = 0; i < KINDS; i++) bs_folder(g_pick[i].folder);
    return bs_hook("NoteCutCoreEffectsSpawner", "SpawnNoteCutEffect", 4, (void *)hk_cut, (void **)&o_cut)
        && bs_hook("SaberModelController", "Init", 3, (void *)hk_saber_init, (void **)&o_saber_init)
        && bs_hook("ColorNoteVisuals", "HandleNoteControllerDidInit", 1, (void *)hk_note_init, (void **)&o_note_init)
        && bs_hook("BombNoteController", "Init", 2, (void *)hk_bomb_init, (void **)&o_bomb_init)
        && bs_hook("LightWithIdManager", "SetColorForId", 2, (void *)hk_light_color, (void **)&o_light_color)
        && bs_hook("LightWithIdManager", "LateUpdate", 0, (void *)hk_lights_update, (void **)&o_lights_update);
}
