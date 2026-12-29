// The saber effects, checked without a PS4.
#include "fx.h"
#include <assert.h>
#include <stdio.h>

static bool near(float a, float b) { return fabsf(a - b) < 1e-3f; }
static struct track k;
static struct bsm_fx f;
static struct sparks p;
static struct v3 pos[FX_VERTS];
static uint8_t color[FX_VERTS][4];
static int32_t idx[FX_ROWS * BSM_FX_COLS * 6 + FX_SPARKS * 6];
static float uv[FX_VERTS][2];

int main(void) {
    struct m44 one = { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 } }, m = one;
    const float red[3] = { 1, 0.5f, 0 };
    for (int i = 0; i <= 200; i++) { m.m[12] = i / 100.0f; track_add(&k, 5 + i / 100.0, &m); }  // 1 m/s along x, 100 frames a second
    assert(k.count == FX_TRACK && near(track_point(&k, 0, (struct v3){ 0, 0, 1 }).x, 2));
    assert(near(track_point(&k, 0.255f, (struct v3){ 0, 0, 1 }).x, 1.745f) && near(track_point(&k, 99, (struct v3){ 0, 0, 1 }).x, 0.73f));

    // Frames 1/90 s apart, seen up to 3 ms late, and every 50th is missed: evenly spaced again, without drifting away.
    struct fx_clock clock = { 0 };
    double real = 100, before = 0;
    for (int i = 0; i < 2000; i++) {
        const int frames = i % 50 == 49 ? 2 : 1;
        real += frames / 90.0;
        double late = (i * 7919 % 100) * 3e-5, t = fx_time(&clock, real + late);
        if (i > 300) assert(fabs((t - before) - frames / 90.0) < 0.0006 && fabs(t - real) < 0.004);
        before = t;
    }
    assert(fx_time(&clock, real + 5) == real + 5);  // After a break it goes on from there.

    // A full turn in a tenth of a second is round: no corner of the trail is sharper than 8 degrees.
    static struct track turning;
    for (int i = 0; i <= 90; i++) {
        const float a = (float)i / 90 * 6.2831853f * 10;
        const struct m44 at = { { 1, 0, 0, 0, 0, cosf(a), sinf(a), 0, 0, -sinf(a), cosf(a), 0, 0, 0, 0, 1 } };
        track_add(&turning, 1 + i / 90.0, &at);
    }
    f = (struct bsm_fx){ .kind = BSM_BLADE, .length = 0.15f, .to = { 0, 0, 1 } };
    fx_trail(&f, &turning, &one, (struct v3){ 0, 5, 0 }, red, 1, 1, pos, color);
    for (int r = 1; r < FX_ROWS - 1; r++) {
        const struct v3 a = pos[r * BSM_FX_COLS - 1], b = pos[(r + 1) * BSM_FX_COLS - 1];
        assert(fabsf(v3_len(b) - 1) < 0.02f && acosf(fminf(1, (a.y * b.y + a.z * b.z) / v3_len(a) / v3_len(b))) < 0.14f);
    }

    f = (struct bsm_fx){ .kind = BSM_BLADE, .length = 0.5f, .to = { 0, 0, 1 } };
    for (int r = 0; r < BSM_FX_ROWS; r++) {
        f.scale[r] = 1 - r / 15.0f;
        for (int c = 0; c < BSM_FX_COLS; c++) f.color[r][c][3] = 1, f.color[r][c][2] = 0.2f, f.color[r][c][4] = 1 - r / 15.0f;
    }
    fx_trail(&f, &k, &one, (struct v3){ 0, 5, 0 }, red, 0.5f, 1, pos, color);
    int last = FX_ROWS * BSM_FX_COLS - 1;
    assert(near(pos[0].x, 2) && near(pos[0].z, 0) && near(pos[7].z, 1) && near(pos[last].x, 1.5f));
    assert(near(pos[last - 7].z, 1));  // narrows towards the tip
    assert(color[0][0] == 255 && color[0][1] == 128 && color[0][2] == 51 && color[0][3] == 128 && color[last][3] == 0);

    f.kind = BSM_TIP; f.width = 0.1f;
    fx_trail(&f, &k, &one, (struct v3){ 1, 5, 1 }, red, 1, 1, pos, color);  // seen from above: as wide as it says, lying flat
    assert(near(fabsf(pos[7].z - pos[0].z), 0.1f) && near(pos[0].y, pos[7].y) && near(pos[0].x, 2));

    struct bsm_driver d = { .type = BSM_SPEED, .from = 0, .to = 10 };
    for (int r = 0; r < BSM_FX_ROWS; r++) d.alpha[r] = r / 15.0f, d.scale[r] = 1;
    float state = 0, alpha = 1, scale = 1;
    struct fx_input in = { .speed = 5, .time = 7.25, .dt = 0.01f };
    fx_drive(&d, &state, &in, &alpha, &scale);
    assert(near(alpha, 0.5f) && near(scale, 1));
    d.rise = 5; in.speed = 10; alpha = 1;
    fx_drive(&d, &state, &in, &alpha, &scale);
    assert(alpha > 0.51f && alpha < 0.7f);  // slowed down
    d.type = BSM_LOOP; d.to = 0.5f; alpha = 1;
    fx_drive(&d, &state, &in, &alpha, &scale);
    assert(near(alpha, 0.5f));

    f = (struct bsm_fx){ .kind = BSM_SPARKS, .trigger = BSM_CUT, .length = 0.1f, .width = 0.01f, .from = { 0, 0, 0.9f }, .to = { 0, 0, 1 }, .count = 100,
                         .share = 0.5f, .period = 0.05f, .life = { 0.2f, 0.3f }, .mass = { 0.5f, 0.5f }, .inertia = 0.5f, .damping = 1 };
    in.dt = 0.01f;
    int alive = 0;
    sparks_step(&f, &p, &k, &in, 1, false);
    for (int i = 0; i < FX_SPARKS; i++) alive += p.s[i].age < p.s[i].life;
    assert(!alive);
    for (int n = 0; n < 6; n++) sparks_step(&f, &p, &k, &in, 1, n == 0);
    for (int i = 0; i < FX_SPARKS; i++) if (p.s[i].age < p.s[i].life) { alive++; assert(p.s[i].way.x > 0.4f && p.s[i].way.x < 0.51f); }
    assert(alive >= 49 && alive <= 51);
    sparks_draw(&f, &p, &one, (struct v3){ 0, 5, 0 }, red, pos, color);
    for (int n = 0; n < 40; n++) sparks_step(&f, &p, &k, &in, 1, false);
    alive = 0;
    for (int i = 0; i < FX_SPARKS; i++) alive += p.s[i].age < p.s[i].life;
    assert(!alive);

    for (int kind = 0; kind < 3; kind++) {
        f.kind = kind;
        int n = fx_shape(&f, idx, uv), top = kind == BSM_SPARKS ? FX_SPARKS * 4 : FX_ROWS * BSM_FX_COLS, max = 0;
        for (int i = 0; i < n; i++) if (idx[i] > max) max = idx[i];
        assert(n % 3 == 0 && max == top - 1);
    }
    track_add(&k, 60, &one);  // hidden for a while: starts over
    assert(k.count == 1 && near(track_point(&k, 0.2f, (struct v3){ 0, 0, 1 }).x, 0));
    puts("fx: all good");
    return 0;
}
