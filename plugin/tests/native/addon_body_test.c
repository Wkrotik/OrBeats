// The body of a character, checked without a PS4: the hands stay on the sabers and the bones stay whole, whatever the player does.
// Usage: body-test character.bsm
#include "body.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static struct bsm b;
static uint32_t file[1 << 16];
static struct v3 bone_end(const struct body_bone *bone, int from, int to, float s) {
    return v3_add(bone[from].p, q_turn(bone[from].q, v3_sub(v3_of(b.body.rest[to]), v3_of(b.body.rest[from]))), s);
}
static float apart(struct v3 a, struct v3 b_) { return v3_len(v3_sub(a, b_)); }
static float random_in(float lo, float hi) { return lo + (hi - lo) * (rand() / (float)RAND_MAX); }

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *f = fopen(argv[1], "rb");
    assert(f);
    size_t len = fread(file, 1, sizeof(file), f);
    fclose(f);
    assert(!bsm_read(&b, (const uint8_t *)file, len) && b.kind == 2 && b.body.legs);
    struct body_state st = { 0 };
    struct body_bone bone[BSM_BONES];
    struct bsm_pose in[3] = { { { 0, 1.7f, 0 }, { 0, 0, 0, 1 } }, { { -0.25f, 1.1f, 0.3f }, { 0, 0, 0, 1 } }, { { 0.25f, 1.1f, 0.3f }, { 0, 0, 0, 1 } } };
    float s = 0;
    for (int i = 0; i < 100; i++) s = body_solve(&b.body, &st, in, 0.01f, bone);
    assert(fabsf(s - 1.7f / b.body.at[0].p[1]) < 1e-3f);                                          // as tall as the player
    assert(fabsf(bone[FOOT].p.y - b.body.rest[FOOT][1] * s) < 0.02f && fabsf(bone[HIPS].p.y - b.body.rest[HIPS][1] * s) < 0.03f);  // stands straight
    assert(bone[FOREARM].p.y < bone[ARM].p.y && bone[FOREARM].p.x < -0.1f && bone[R_FOREARM].p.x > 0.1f);  // the elbows hang down, each on its side
    assert(q_turn(bone[HAND].q, (struct v3){ -1, 0, 0 }).y < -0.5f);                               // the knuckles are under the saber
    in[0].p[1] = 1.1f;
    for (int i = 0; i < 100; i++) s = body_solve(&b.body, &st, in, 0.01f, bone);
    assert(fabsf(s - 1.7f / b.body.at[0].p[1]) < 0.02f);                                            // ducking does not shrink it
    assert(bone[CALF].p.z > bone[THIGH].p.z + 0.05f && bone[HIPS].p.z < bone[NECK].p.z - 0.05f && bone[FOOT].p.y < 0.2f * s);  // knees forward, hips back
    in[0].p[0] = 2; in[1].p[0] += 2; in[2].p[0] += 2;                                               // walks to the side
    for (int i = 0; i < 300; i++) body_solve(&b.body, &st, in, 0.01f, bone);
    assert(fabsf(bone[FOOT].p.x - 2) < 0.6f && fabsf(bone[R_FOOT].p.x - 2) < 0.6f);
    srand(1);
    for (int i = 0; i < 200000; i++) {
        for (int j = 0; j < 3; j++) {
            for (int k = 0; k < 3; k++) in[j].p[k] = random_in(-1.5f, 1.5f) + (k == 1) * 1.2f;
            struct quat4 q = q_unit((struct quat4){ random_in(-1, 1), random_in(-1, 1), random_in(-1, 1), random_in(-1, 1) });
            memcpy(in[j].q, &q, 16);
        }
        if (i % 1000 == 0) memcpy(in[1].p, in[0].p, 12);                                            // a saber inside the head
        if (i % 1000 == 1) memset(in, 0, sizeof(in));                                               // no tracking at all
        s = body_solve(&b.body, &st, in, i % 7 ? 0.01f : 5, bone);
        for (int j = 0; j < BSM_BONES; j++) {
            const float *v = &bone[j].p.x;
            float n = 0;
            for (int k = 0; k < 7; k++) assert(isfinite(v[k]) && fabsf(v[k]) < 20);
            for (int k = 3; k < 7; k++) n += v[k] * v[k];
            assert(fabsf(n - 1) < 1e-3f);
        }
        for (int j = 0; j < 2; j++) {
            struct quat4 q = q_unit((struct quat4){ in[1 + j].q[0], in[1 + j].q[1], in[1 + j].q[2], in[1 + j].q[3] });
            const struct bsm_pose *hold = &b.body.at[1 + j];
            struct v3 grip = v3_add(bone[HAND + 4 * j].p, q_turn(bone[HAND + 4 * j].q, v3_sub(v3_of(hold->p), v3_of(b.body.rest[HAND + 4 * j]))), s);
            assert(apart(grip, v3_of(in[1 + j].p)) < 1e-3f);                                        // the saber is in the fist
            struct v3 way = q_turn(q_mul(bone[HAND + 4 * j].q, (struct quat4){ hold->q[0], hold->q[1], hold->q[2], hold->q[3] }), (struct v3){ 0, 0, 1 });
            assert(apart(way, q_turn(q, (struct v3){ 0, 0, 1 })) < 2e-3f);                          // and points where it does
            assert(apart(bone_end(bone, THIGH + 3 * j, CALF + 3 * j, s), bone[CALF + 3 * j].p) < 5e-3f);
            assert(apart(bone_end(bone, CALF + 3 * j, FOOT + 3 * j, s), bone[FOOT + 3 * j].p) < 0.05f);
        }
        assert(apart(bone_end(bone, HIPS, NECK, s), bone[NECK].p) < s);
        assert(apart(bone_end(bone, NECK, HEAD, s), bone[HEAD].p) < 2e-3f);
    }
    // Seen from a place that is high up and turned a quarter to the right: two metres to its right is the world's -z.
    struct bsm_pose at = { { 100, 51, 798 }, { 0, sqrtf(.5f), 0, sqrtf(.5f) } };
    body_into((struct v3){ 100, 50, 800 }, (struct quat4){ 0, sqrtf(.5f), 0, sqrtf(.5f) }, &at);
    assert(apart(v3_of(at.p), (struct v3){ 2, 1, 0 }) < 1e-3f && fabsf(at.q[3]) > 0.999f);
    puts("body: all good");
    return 0;
}
