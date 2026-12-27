// Moving parts and particles of models, checked without a PS4.
#include "../../addons/motion.h"
#include "../../addons/particles.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static bool near(float a, float b) { return fabsf(a - b) < 2e-3f; }
static struct particle p[BSM_ALIVE];
static struct v3 past[BSM_ALIVE][BSM_PAST], pos[BSM_ALIVE * BSM_PAST * 2];
static float uv[BSM_ALIVE * BSM_PAST * 2][2];
static uint8_t color[BSM_ALIVE * BSM_PAST * 2][4];
static int32_t idx[BSM_ALIVE * BSM_PAST * 6];
static const struct m44 ONE = { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 } };

static struct bsm_emitter plain(void) {
    struct bsm_emitter e = { .node = -1, .mat = 0, .trail = -1, .flags = BSM_LOOPS, .alive = 50, .own = 1, .duration = 1, .rate = 10, .life = { 2, 2 }, .speed = { 1, 1 },
                             .size = { 0.1f, 0.1f }, .limit = -1, .tiles = { 1, 1 }, .rounds = 1, .arc = 2 * (float)M_PI, .shell = 1 };
    for (int i = 0; i < 3; i++) e.at[i * 5] = e.spot[i * 5] = 1;
    for (int i = 0; i < 8; i++) e.tint[i / 4][i % 4] = 1;
    for (int r = 0; r < BSM_FX_ROWS; r++) { e.grow[r] = 1; for (int k = 0; k < 4; k++) e.color[r][k] = 1; }
    for (int r = 0; r < BSM_PAST; r++) { e.wide[r] = 0.01f; for (int k = 0; k < 4; k++) e.shine[r][k] = 1; }
    return e;
}
static struct cloud fresh(void) { memset(p, 0, sizeof(p)); return (struct cloud){ .p = p, .seed = 7 }; }
static int alive(const struct bsm_emitter *e) { int n = 0; for (uint32_t i = 0; i < e->alive; i++) n += p[i].age < p[i].life; return n; }
static void run(const struct bsm_emitter *e, struct cloud *c, const struct m44 *node, int frames) { for (int i = 0; i < frames; i++) cloud_step(e, c, node, 0.01f); }

int main(void) {
    // Keys: half a turn around y while it goes 2 m up, in one second.
    float keys[2 * BSM_KEY] = { 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0, 2, 0, 0, 1, 0, 0, 1, 3, 1 };
    struct bsm_node n = { .up = -1, .count = 2, .length = 1, .after = BSM_AGAIN };
    struct motion m = motion_at(&n, keys, 3.5);
    assert(near(m.place[1], 1) && near(m.turn[1], sqrtf(0.5f)) && near(m.turn[3], sqrtf(0.5f)) && near(m.size[1], 2));
    n.after = BSM_ONCE; assert(near(motion_at(&n, keys, 9).place[1], 2));
    n.after = BSM_BACK; assert(near(motion_at(&n, keys, 1.25).place[1], 1.5f) && near(motion_at(&n, keys, 2.25).place[1], 0.5f));
    assert(near(motion_at(&n, keys, -1).place[1], 0));
    n.count = 1; assert(near(motion_at(&n, keys, 5).place[1], 0));

    // Ten a second that live two seconds are twenty at a time, and they fly one metre a second along z.
    struct bsm_emitter e = plain();
    struct cloud c = fresh();
    run(&e, &c, &ONE, 500);
    assert(alive(&e) >= 19 && alive(&e) <= 21);
    for (int i = 0; i < 50; i++) if (p[i].age < p[i].life) assert(near(p[i].at.z, p[i].age) && near(p[i].at.x, 0));
    // A prewarmed one starts with all of them.
    e.flags |= BSM_WARM; c = fresh(); run(&e, &c, &ONE, 1);
    assert(alive(&e) >= 18 && alive(&e) <= 21);
    // A burst comes once a round, and only once without a loop.
    e = plain(); e.rate = 0; e.nburst = 1; e.burst[0] = (struct bsm_burst){ 0, 5, 1, 0 }; e.life[0] = e.life[1] = 90;
    c = fresh(); run(&e, &c, &ONE, 1); assert(alive(&e) == 5);
    run(&e, &c, &ONE, 249); assert(alive(&e) == 15);
    e.flags = 0; c = fresh(); run(&e, &c, &ONE, 250); assert(alive(&e) == 5);
    e.burst[0].time = 0.5f; e.delay = 1; c = fresh(); run(&e, &c, &ONE, 140); assert(alive(&e) == 0); run(&e, &c, &ONE, 20); assert(alive(&e) == 5);

    // In the world they stay where they were made; otherwise they come along.
    struct m44 there = ONE;
    e = plain(); e.speed[0] = e.speed[1] = 0; e.flags |= BSM_IN_WORLD;
    c = fresh(); run(&e, &c, &there, 50); there.m[12] = 3; run(&e, &c, &there, 1);
    cloud_draw(&e, &c, &ONE, (struct v3){ 0, 0, 5 }, pos, uv, color);
    assert(near((pos[0].x + pos[3].x) / 2, 0));
    e.flags = BSM_LOOPS; cloud_draw(&e, &c, &ONE, (struct v3){ 0, 0, 5 }, pos, uv, color);
    assert(near((pos[0].x + pos[3].x) / 2, 3) && near(v3_len(v3_sub(pos[0], pos[1])), 0.1f) && near(v3_len(v3_sub(pos[0], pos[2])), 0.1f));
    // The size of what it hangs on counts, unless the system only knows its own.
    there.m[0] = there.m[5] = there.m[10] = 2;
    e.sizes = BSM_ALL_SIZES; c = fresh(); run(&e, &c, &there, 20); assert(near(p[0].size, 0.2f));
    e.sizes = BSM_OWN_SIZE; c = fresh(); run(&e, &c, &there, 20); assert(near(p[0].size, 0.1f));

    // Every shape keeps to its bounds.
    for (uint32_t shape = 0; shape <= BSM_DONUT; shape++) {
        e = plain(); e.shape = shape; e.radius = 0.5f; e.ring = 0.1f; e.angle = 0.4f; e.height = 1; e.rate = 500; e.alive = 200; e.speed[0] = e.speed[1] = 0;
        c = fresh(); run(&e, &c, &ONE, 60);
        assert(alive(&e) == 200);
        for (int i = 0; i < 200; i++) assert(v3_len(p[i].at) < 0.88f);
    }
    // Gravity, a push over life, circling and the speed limit.
    e = plain(); e.speed[0] = e.speed[1] = 0; e.fall[0] = e.fall[1] = 1; e.rate = 100; c = fresh(); run(&e, &c, &ONE, 101);
    float low = 0; for (int i = 0; i < 50; i++) low = fminf(low, p[i].at.y);
    assert(low < -4 && low > -5.2f);
    e.limit = 1; e.brake = 1; c = fresh(); run(&e, &c, &ONE, 101); low = 0; for (int i = 0; i < 50; i++) low = fminf(low, p[i].at.y);
    assert(low < -0.9f && low > -1.1f);
    e = plain(); e.shape = BSM_CIRCLE; e.shell = 0; e.radius = 1; e.speed[0] = e.speed[1] = 0; e.orbit[2] = 1; e.noise = 0; c = fresh(); run(&e, &c, &ONE, 100);
    for (int i = 0; i < 50; i++) if (p[i].age < p[i].life && p[i].age > 0.1f) assert(fabsf(v3_len(p[i].at) - 1) < 0.02f && near(v3_len(p[i].moved), 1));

    // Pictures from a sheet, colours over life, and trails.
    e = plain(); e.tiles[0] = 2; e.tiles[1] = 2; e.frames[0] = 3; e.frames[1] = 3; e.color[0][3] = 0;
    c = fresh(); run(&e, &c, &ONE, 30); cloud_draw(&e, &c, &ONE, (struct v3){ 0, 1, 5 }, pos, uv, color);
    assert(near(uv[0][0], 0.5f) && near(uv[0][1], 0) && near(uv[3][0], 1) && near(uv[3][1], 0.5f) && color[0][0] == 255 && color[0][3] > 0);
    assert(cloud_shape(50, idx) == 300 && idx[299] == 199);
    e = plain(); e.trail = 0; e.lasts = 0.5f; c = fresh(); c.past = past; run(&e, &c, &ONE, 250);
    cloud_draw_trails(&e, &c, &ONE, (struct v3){ 5, 0, 1 }, pos, color);
    for (int i = 0; i < 50; i++) if (p[i].age < p[i].life && p[i].age > 1.2f) {
        struct v3 *t = pos + i * BSM_PAST * 2;
        assert(near(t[0].z, p[i].at.z) && fabsf(p[i].at.z - t[BSM_PAST * 2 - 1].z - 0.95f) < 0.1f && near(fabsf(t[0].y - t[1].y), 0.01f));
    }
    int count = cloud_trail_shape(50, idx, uv), top = 0;
    for (int i = 0; i < count; i++) if (idx[i] > top) top = idx[i];
    assert(count == 50 * (BSM_PAST - 1) * 6 && top == 50 * BSM_PAST * 2 - 1);

    // Any numbers that a file may have end in finite points.
    srand(3);
    for (int round = 0; round < 3000; round++) {
        e = plain();
        for (float *v = e.at; v < (float *)&e.wide_as_size; v++) if (rand() % 4 == 0) *v = (float)(rand() % 20001 - 10000) * (rand() % 3 ? 0.001f : 1);
        e.shape = rand() % 8; e.look = rand() % 6; e.sizes = rand() % 3; e.flags = rand() % 16; e.nburst = rand() % 5; e.alive = 1 + rand() % 60; e.trail = 0;
        e.duration = fabsf(e.duration) + 0.01f; e.life[0] = fabsf(e.life[0]) + 0.01f; e.life[1] = e.life[0] + fabsf(e.life[1]); e.tiles[0] = 1 + rand() % 9; e.tiles[1] = 1 + rand() % 9;
        c = fresh(); c.past = past;
        run(&e, &c, &there, 12);
        cloud_draw(&e, &c, &ONE, (struct v3){ 0, 1, 0 }, pos, uv, color);
        cloud_draw_trails(&e, &c, &ONE, (struct v3){ 0, 1, 0 }, pos, color);
    }
    puts("motion: all good");
}
