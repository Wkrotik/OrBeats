// Reads model files with the mod's own reader, then every shortened version and thousands of damaged ones.
// Usage: bsm-test file.bsm [more.bsm ...]
#include "model_color.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static struct bsm b;

static uint8_t *load(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    assert(f);
    fseek(f, 0, SEEK_END);
    *len = ftell(f);
    rewind(f);
    uint8_t *data = malloc(*len);
    assert(fread(data, 1, *len, f) == *len);
    fclose(f);
    return data;
}

static void check_colors(void) {
    struct bsm_mat m = { BSM_GLOW, -1, 1, 0, 0.02f, { 0.25f, 0.75f, 0, 0.3f } };
    struct color blue = { 0.125f, 0.25f, 0.5f, 1 }, red = { 1, 0, 0, 1 };
    struct color c = hand_tint(&m, note_tint(blue, 4));
    assert(c.r == 0.25f && c.g == 0.5f && c.b == 1 && c.a == 0.3f);
    assert(note_tint(red, 0.3f).r == 0.3f && note_tint(red, -1).r == 1);
    m.custom |= 102u << BSM_FIXED_SHIFT;  // 40% fixed, 60% live, for either hand.
    c = hand_tint(&m, red);
    assert(fabsf(c.r - 0.7f) < 1e-6f && fabsf(c.g - 0.3f) < 1e-6f && c.b == 0);
    c = shader_tint(&m, hand_tint(&m, blue));
    assert(c.a == 0.05f && fabsf(c.b * c.a - 0.3f) < 1e-6f);
    // Bliss uses 60% fixed white; its two hands must remain distinct.
    struct bsm_mat white = { BSM_GLOW, -1, 1 | (153u << BSM_FIXED_SHIFT), 0, 1, { 1, 1, 1, 0 } };
    c = model_shader_tint(&white, red, BALANCED_TONE);
    assert(fabsf(c.g * c.a - 0.25f) < 1e-6f && c.a == 0.45f && fabsf(c.r * c.a - 1) < 1e-6f);
    c = model_shader_tint(&white, blue, VIVID_TONE);
    assert(fabsf(c.b * c.a - 1) < 1e-6f && c.b == 4 * c.r);
    c = model_shader_tint(&white, red, ORIGINAL_TONE);
    assert(c.g == 0.6f && c.a == 1);
    c = model_shader_tint(&white, red, SOFT_TONE);
    assert(c.a == 0.15f && fabsf(c.r * c.a - 0.7f) < 1e-6f);
    c = model_shader_tint(&white, (struct color){4, 1, 0, 1}, LOW_BLOOM_TONE);
    assert(c.a == .05f && fabsf(c.r * c.a - .8f) < 1e-6f && c.r == 4*c.g && !c.b);
    c = model_shader_tint(&white, (struct color){0, 0, 0, 1}, LOW_BLOOM_TONE);
    assert(!c.r && !c.g && !c.b);
    m.kind = BSM_BLEND;
    c = model_shader_tint(&m, red, LOW_BLOOM_TONE);
    assert(fabsf(c.g - .3f) < 1e-6f && c.a == .3f);
    assert(shader_tint(&m, hand_tint(&m, red)).a == 0.3f);
}

int main(int argc, char **argv) {
    check_colors();
    assert(stage_part("BasicGameHUD") == PART_KEEP && stage_part("PlayersPlace") == PART_PLATFORM);
    assert(stage_part("SmallTrackLaneRings") == PART_SMALL_RINGS && stage_part("BigTrackLaneRing(Clone)") == PART_BIG_RINGS);
    assert(stage_part("DoubleColorLaserR (1)") == PART_DOUBLE_LASERS && stage_part("RotatingLasersPair") == PART_ROTATING_LASERS);
    assert(stage_part("FrontLights") == PART_BACK_LASERS && stage_part("TrackMirror") == PART_HIGHWAY);
    assert(stage_part("NearBuildingLeft (1)") == PART_TOWERS && stage_part("LightGroup12") == PART_TRACK_LIGHTS);
    for (int a = 1; a < argc; a++) {
        size_t len;
        uint8_t *data = load(argv[a], &len);
        const char *wrong = bsm_read(&b, data, len);
        if (wrong) { printf("%s: %s\n", argv[a], wrong); return 1; }
        printf("%s: ok, %u textures, %u materials, %u meshes, %u effects, %u moving parts, %u emitters\n", argv[a], b.ntex, b.nmat, b.nmesh, b.nfx, b.nnode, b.nemitter);
        uint32_t nfx = b.nfx, moves = b.nnode;
        if (b.kind == 2) {  // The last four numbers are how the right hand is turned. Nothing is turned by "0 0 0 0".
            uint8_t *bad = malloc(len);
            memcpy(bad, data, len);
            memset(bad + len - 16, 0, 16);
            assert(bsm_read(&b, bad, len) && !bsm_read(&b, data, len));
            free(bad);
        }
        if (b.kind == 3 && b.nmesh) {
            // Clone one mesh. A note with more than 16 copies is too expensive to put on every block.
            size_t start = (const uint8_t *)b.mesh[0].pos - data - 16, size = 16 + b.mesh[0].nvert * 24 + b.mesh[0].nidx * 4;
            uint8_t *many = malloc(start + 17 * size);
            memcpy(many, data, start);
            for (int j = 0; j < 17; j++) memcpy(many + start + j * size, data + start, size);
            ((uint32_t *)many)[5] = 16;
            assert(!bsm_read(&b, many, start + 16 * size));
            ((uint32_t *)many)[5] = 17;
            assert(bsm_read(&b, many, start + 17 * size) && !bsm_read(&b, data, len));
            free(many);
        }
        if (len < 20000) {  // each on its own allocation, so that reading one byte too far is caught
            for (size_t n = 0; n < len; n += n < len - 300 && len > 2000 ? 7 : 1) {
                uint8_t *cut = malloc(n ? n : 1);
                memcpy(cut, data, n);
                const char *bad = bsm_read(&b, cut, n);
                assert(bad || (nfx && !b.nfx) || (moves && !b.nnode));  // cut off exactly where the effects or movements begin: a file without them
                free(cut);
            }
            srand(1);
            for (int i = 0; i < 20000; i++) {
                uint8_t *bad = malloc(len);
                memcpy(bad, data, len);
                for (int j = 0; j < 3; j++) bad[rand() % (j ? len : 256 < len ? 256 : len)] = (uint8_t)rand();
                bsm_read(&b, bad, len);  // may be accepted or refused, but must not read outside the file
                free(bad);
            }
        }
        free(data);
    }
    puts("bsm: all good");
    return 0;
}
