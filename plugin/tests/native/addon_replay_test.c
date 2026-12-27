// The replay format and playback, checked without a PS4.
#include "../../addons/replay.h"
#include <assert.h>

static bool near(float a, float b) { return fabsf(a - b) < 1e-4f; }

int main(void) {
    assert(sizeof(struct replay) == 56 && sizeof(struct frame) == 104);
    static struct { struct replay r; struct frame f[10]; } file = { .r = { .mark = { 'B', 'S', 'R', '1' }, .frames = 10 } };
    for (int i = 0; i < 10; i++) {
        float half = i * 0.1f;  // turns around y
        struct pose p = { { (float)i, 0, 0 }, { 0, sinf(half), 0, cosf(half) } };
        if (i % 2) for (int k = 0; k < 4; k++) p.q[k] = -p.q[k];  // the same rotation, written the other way
        file.f[i] = (struct frame){ .t = 1 + i * 0.5f, .head = p, .saber = { p, p }, .local = { 0, 0, 0, (float)i } };
    }
    size_t size = sizeof(file);
    assert(!replay_wrong(&file.r, file.f, size) && replay_wrong(&file.r, file.f, size - 1) && replay_wrong(&file.r, file.f, size - 104) && replay_wrong(&file.r, file.f, 10));
    uint32_t at = 0;
    struct frame g = replay_at(file.f, 10, &at, 2.25f);
    assert(at == 2 && near(g.head.p[0], 2.5f) && near(g.local[3], 2.5f) && near(fabsf(g.saber[1].q[1]), sinf(0.25f)) && near(fabsf(g.saber[1].q[3]), cosf(0.25f)));
    assert(near(replay_at(file.f, 10, &at, 0).head.p[0], 0) && at == 0);     // restarted: goes back
    assert(near(replay_at(file.f, 10, &at, 99).head.p[0], 9) && at == 9);    // after the end: the last one
    assert(near(replay_at(file.f, 10, &at, 1.5f).head.p[0], 1));
    struct pose right = { { 1, 2, 3 }, { 0, sqrtf(0.5f), 0, sqrtf(0.5f) } };  // looks to the right: forward is +x
    pose_offset(&right, (const float[]){ 0, 0.5f, 2 });
    assert(near(right.p[0], 3) && near(right.p[1], 2.5f) && near(right.p[2], 3));
    for (int i = 0; i < 3; i++) {  // choices that the game does not have
        file.r.modifiers[(int[]){ 0, 8, 20 }[i]] = 4;
        assert(replay_wrong(&file.r, file.f, size));
        file.r.modifiers[(int[]){ 0, 8, 20 }[i]] = 1;
        assert(!replay_wrong(&file.r, file.f, size));
    }
    file.r.height = NAN;
    assert(replay_wrong(&file.r, file.f, size));
    file.r.height = 1.7f;
    file.f[5].saber[1].q[3] = 0;  // Damaged. Between two of these, there is no direction to turn to.
    file.f[5].saber[1].q[1] = 0;
    assert(replay_wrong(&file.r, file.f, size));
    file.f[5].saber[1] = file.f[5].saber[0];
    assert(!replay_wrong(&file.r, file.f, size));
    file.f[5].t = 0;
    assert(replay_wrong(&file.r, file.f, size));
    file.f[5].t = NAN;
    assert(replay_wrong(&file.r, file.f, size));
    char a[128], b[128];
    const uint16_t one[] = { 'a', '/', '.', '.', 0x263A }, two[] = { 'a', '/', '.', '.', 0x263B };
    replay_name(a, sizeof(a), one, 5, "Standard", 4);
    replay_name(b, sizeof(b), two, 5, "Standard", 4);
    assert(!strncmp(a, "a____-", 6) && !strchr(a, '/') && !strchr(a, '.') && strcmp(a, b) && strstr(a, "-Standard-4"));
    static const uint16_t longest[500] = { 'x' };
    replay_name(a, sizeof(a), longest, 500, "Standard", 4);
    assert(strlen(a) < 100 && strstr(a, "-Standard-4"));
    puts("replay: all good");
    return 0;
}
