// The notes of the fake game: a few of each kind, used again and again as in the real one. Part of addons_game.cpp.
struct Note { Object *go, *controller, *visuals; };
static std::vector<Note> pool;
static const char* const NOTE_CLASS[] = {"GameNoteController", "BurstSliderGameNoteController", "BombNoteController"};
enum { NOTE, LINK, BOMB };
static int noteCount = 12;  // A map that shows its notes long before they come has many more. This game frees nothing, so not too many.

static void make_notes(Object* parent) {
    pool.clear();
    for (int i = 0; i < noteCount; ++i) {
        const int kind = i % 3;
        Note one{};
        one.go = make("Note", parent), one.controller = add(one.go, NOTE_CLASS[kind]);
        Object* body = make(kind == BOMB ? "Mesh" : "NoteCube", one.go);
        add(body, "UnityEngine.MeshRenderer"), n(add(body, "UnityEngine.MeshFilter")).material = body;
        if (kind != BOMB) {
            one.visuals = add(one.go, "ColorNoteVisuals");
            at<Object*>(one.visuals, field("ColorNoteVisuals", "_colorManager")) = new_object(cls("ColorManager"));
            for (const char* list : {"_arrowMeshRenderers", "_circleMeshRenderers"}) {
                Array* all = new_array(cls("UnityEngine.MeshRenderer"), 1);
                items(all)[0] = add(make(list, body), "UnityEngine.MeshRenderer");
                at<Array*>(one.visuals, field("ColorNoteVisuals", list)) = all;
            }
        }
        pool.push_back(one);
    }
}

static void init_note(const Note& one, int color, int way, int gameplay = 0, int look = 0) {
    Object* data = new_object(cls("NoteData"));
    at<int>(data, field("NoteData", "<colorType>k__BackingField")) = color, at<int>(data, field("NoteData", "<cutDirection>k__BackingField")) = way;
    at<Object*>(one.controller, field("NoteController", "_noteData")) = data;
    const char* kind = one.controller->cls->path.c_str();
    if (!one.visuals) return call("BombNoteController", "Init", one.controller, data, (void*)nullptr);
    if (!strcmp(kind, NOTE_CLASS[NOTE])) at<int>(one.controller, field(kind, "_gameplayType")) = gameplay;
    at<int>(one.controller, field(kind, "_noteVisualModifierType")) = look;
    call("ColorNoteVisuals", "HandleNoteControllerDidInit", one.visuals, one.controller);
}
static void any_note() { init_note(pool[size_t(rand()) % pool.size()], rand() % 3 - (rand() % 9 == 0), rand() % 10, rand() % 4, rand() % 6 ? 0 : 1 + rand() % 2); }

// What the player sees of a note: "game", or how many meshes of ours, with "flat" for a squeezed one.
static string note_shows(const Note& one) {
    Object* body = child(one.go, one.visuals ? "NoteCube" : "Mesh");
    string out = n(part(body, "UnityEngine.MeshFilter")).material ? "game" : "";
    for (Object* t : n(tr(body)).children)
        if (Object* go = n(t).go; n(go).name == "CustomNote" && n(go).active) out += std::to_string(n(tr(go)).children.size()) + (n(tr(go)).scale.y < 1 ? "flat" : "");
    return out;
}
static bool arrow_shown(const Note& one) { return n(items(at<Array*>(one.visuals, field("ColorNoteVisuals", "_arrowMeshRenderers")))[0]).enabled; }

// The test's model has: left arrow 1 mesh, right arrow 2, left dot 3, bomb 4. It takes the game's arrows away.
static void check_notes(bool custom) {
    const Note &a = pool[0], &link = pool[1], &bomb = pool[2], &ghost = pool[3];
    auto shows = [&](const Note& one, const char* ours) { return note_shows(one) == (custom ? ours : "game") && (!one.visuals || arrow_shown(one) == !custom); };
    for (int again = 0; again < 2; ++again) {
        init_note(a, 0, 1), need(shows(a, "1"));
        init_note(a, 1, 1), need(shows(a, "2"));
        init_note(a, 0, 8), need(shows(a, "3"));
        init_note(a, 1, 8), need(shows(a, "2"));     // It has no right dot.
        init_note(a, 0, 1, 2), need(shows(a, "1"));  // Nor heads of chains.
        init_note(link, 0, 1), need(shows(link, "3flat"));
        init_note(link, 1, 1), need(shows(link, "2flat"));
        init_note(bomb, -1, 9), need(shows(bomb, "4"));
    }
    for (int look : {1, 2}) {
        init_note(ghost, 0, 1), need(shows(ghost, "1"));
        init_note(ghost, 0, 1, 0, look), need(note_shows(ghost) == "game" && arrow_shown(ghost));
        init_note(link, 1, 1, 0, look), need(note_shows(link) == "game" && arrow_shown(link));
        init_note(link, 0, 1), need(shows(link, "3flat"));
    }
    init_note(a, -1, 1), need(note_shows(a) == "game" && arrow_shown(a));
}
