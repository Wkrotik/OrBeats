// Camera2's camera files and movement scripts: reads them and works out where the camera is. Plain C, tested without a PS4.
// Ported from https://github.com/kinsi55/CS_BeatSaber_Camera2, Copyright (c) 2021 Kinsi, MIT licence.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include "json.h"

enum { CAM_SCRIPTS = 8, CAM_FRAMES = 512 };
#define CAM_RAD 0.017453292f

struct vec { float x, y, z; };
struct quat { float x, y, z, w; };
struct cam_pose { struct vec pos; struct quat rot; float fov; };

struct cam_config {
    bool third, pivot, from_origin, script_in_menu, no_msaa;
    float fov, smooth_pos, smooth_rot;
    struct vec pos, rot;
    float limit[6][2];        // position x y z, rotation x y z: lowest and highest
    unsigned hide, keep;      // layers taken away; layers left over when everything else is hidden
    int fps, nscripts;
    char script[CAM_SCRIPTS][64];
};

struct cam_frame { struct cam_pose to; float start, arrive, end; bool eased; };
struct cam_script { bool sync, loop; int count; float length; struct cam_frame frame[CAM_FRAMES]; };

static const char cam_default[] =
    "{\n  \"type\": \"FirstPerson\",\n  \"FOV\": 75,\n  \"antiAliasing\": 1,\n"
    "  \"visibleObjects\": { \"Walls\": \"Visible\", \"Debris\": true, \"UI\": true, \"Floor\": true, \"CutParticles\": true, \"Notes\": \"Visible\", \"Sabers\": true },\n"
    "  \"FPSLimiter\": { \"fpsLimit\": 30 },\n"
    "  \"Smoothfollow\": { \"position\": 10, \"rotation\": 4, \"limits\": { \"rot_z\": \"0:0\" } },\n"
    "  \"targetPos\": { \"x\": 0, \"y\": 0, \"z\": 0 },\n  \"targetRot\": { \"x\": 0, \"y\": 0, \"z\": 0 },\n"
    "  \"MovementScript\": { \"scriptList\": [], \"fromOrigin\": true, \"enableInMenu\": false }\n}\n";

static const char cam_default_third[] =
    "{\n  \"type\": \"Positionable\",\n  \"FOV\": 60,\n  \"antiAliasing\": 1,\n  \"FPSLimiter\": { \"fpsLimit\": 30 },\n"
    "  \"targetPos\": { \"x\": 0.9, \"y\": 2, \"z\": -2 },\n  \"targetRot\": { \"x\": 8, \"y\": -15, \"z\": 0 },\n"
    "  \"MovementScript\": { \"scriptList\": [], \"fromOrigin\": true, \"enableInMenu\": false }\n}\n";

// ---------------------------------------------------------------- maths, with Unity's conventions

static float cam_clamp(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static float cam_mix(float a, float b, float t) { return a + (b - a) * t; }
static struct vec vec_mix(struct vec a, struct vec b, float t) { return (struct vec){ cam_mix(a.x, b.x, t), cam_mix(a.y, b.y, t), cam_mix(a.z, b.z, t) }; }

static struct quat quat_mul(struct quat a, struct quat b) {
    return (struct quat){ a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y + a.y * b.w + a.z * b.x - a.x * b.z,
                          a.w * b.z + a.z * b.w + a.x * b.y - a.y * b.x, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z };
}

static struct vec quat_turn(struct quat q, struct vec v) {
    struct quat r = quat_mul(quat_mul(q, (struct quat){ v.x, v.y, v.z, 0 }), (struct quat){ -q.x, -q.y, -q.z, q.w });
    return (struct vec){ r.x, r.y, r.z };
}

// Degrees; turns by z, then x, then y.
static struct quat quat_euler(struct vec e) {
    float x = e.x * CAM_RAD / 2, y = e.y * CAM_RAD / 2, z = e.z * CAM_RAD / 2;
    struct quat qx = { sinf(x), 0, 0, cosf(x) }, qy = { 0, sinf(y), 0, cosf(y) }, qz = { 0, 0, sinf(z), cosf(z) };
    return quat_mul(quat_mul(qy, qx), qz);
}

static struct vec euler_of(struct quat q) {
    float s = cam_clamp(2 * (q.w * q.x - q.y * q.z), -1, 1);
    struct vec e = { asinf(s), 0, 0 };
    if (fabsf(s) > 0.99999f) e.y = 2 * atan2f(q.y, q.w);  // looking straight up or down: all of the turn counts as y
    else {
        e.y = atan2f(2 * (q.x * q.z + q.w * q.y), 1 - 2 * (q.x * q.x + q.y * q.y));
        e.z = atan2f(2 * (q.x * q.y + q.w * q.z), 1 - 2 * (q.x * q.x + q.z * q.z));
    }
    return (struct vec){ e.x / CAM_RAD, e.y / CAM_RAD, e.z / CAM_RAD };
}

static struct quat quat_mix(struct quat a, struct quat b, float t, bool slerp) {
    float dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w, u = 1 - t;
    if (dot < 0) { dot = -dot; b = (struct quat){ -b.x, -b.y, -b.z, -b.w }; }
    if (slerp && dot < 0.9995f) {
        float angle = acosf(dot), s = sinf(angle);
        u = sinf(u * angle) / s;
        t = sinf(t * angle) / s;
    }
    struct quat q = { a.x * u + b.x * t, a.y * u + b.y * t, a.z * u + b.z * t, a.w * u + b.w * t };
    float n = sqrtf(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return n > 1e-6f ? (struct quat){ q.x / n, q.y / n, q.z / n, q.w / n } : b;
}

// ---------------------------------------------------------------- files

// Camera Plus files also write numbers as text.
static float cam_num(struct json *o, const char *key, float other) {
    struct json *v = json_get(o, key);
    double d = v && v->type == 'n' ? v->num : v && v->type == 's' ? strtod(v->str, NULL) : other;
    return isfinite(d) && fabs(d) < 1e6 ? (float)d : other;
}
static struct vec cam_vec(struct json *o, const char *key) {
    struct json *v = json_get(o, key);
    return (struct vec){ cam_num(v, "x", 0), cam_num(v, "y", 0), cam_num(v, "z", 0) };
}
static bool cam_word(struct json *o, const char *key, const char *word) {
    struct json *v = json_get(o, key);
    return v && (v->type == 's' ? !strcasecmp(v->str, word) : v->type == 't' && !strcasecmp(word, "true"));
}

// Returns what is wrong with the file, or NULL.
static const char *cam_load(struct cam_config *c, struct json_reader *r, char *text) {
    static const struct { const char *name; unsigned layers; } objects[] = {
        { "Walls", 1u << 11 | 1u << 25 }, { "Notes", 1u << 8 }, { "Debris", 1u << 9 }, { "UI", 1u << 5 }, { "Avatar", 1u << 10 },
        { "Floor", 1u << 4 | 1u << 28 }, { "CutParticles", 1u << 16 }, { "Sabers", 1u << 12 } };
    static const char *const limits[6] = { "pos_x", "pos_y", "pos_z", "rot_x", "rot_y", "rot_z" };
    struct json *o = json_parse(r, text);
    if (!o || o->type != '{') return "not a JSON file, or a comma or bracket is missing";
    memset(c, 0, sizeof(*c));
    if (cam_word(o, "type", "Attached")) return "cameras of the type Attached are not supported";
    c->third = cam_word(o, "type", "Positionable");
    c->fov = cam_clamp(cam_num(o, "FOV", 90), 1, 170);
    c->no_msaa = cam_num(o, "antiAliasing", 2) <= 1;
    c->pos = cam_vec(o, "targetPos");
    c->rot = cam_vec(o, "targetRot");
    c->fps = (int)cam_num(json_get(o, "FPSLimiter"), "fpsLimit", 0);

    struct json *seen = json_get(o, "visibleObjects"), *follow = json_get(o, "Smoothfollow"), *move = json_get(o, "MovementScript");
    for (unsigned i = 0; i < sizeof(objects) / sizeof(*objects); i++) {
        struct json *v = json_get(seen, objects[i].name);
        bool hidden = v && (v->type == 'f' || (v->type == 's' && !strcasecmp(v->str, "Hidden")));
        if (hidden) c->hide |= objects[i].layers; else c->keep |= objects[i].layers;
    }
    if (cam_word(seen, "Walls", "Transparent")) { c->hide |= 1u << 25; c->keep &= ~(1u << 25); }
    if (json_true(seen, "EverythingElse", 1)) c->keep = ~0u;

    c->smooth_pos = cam_clamp(cam_num(follow, "position", 10), 0, 1e6f);
    c->smooth_rot = cam_clamp(cam_num(follow, "rotation", 4), 0, 1e6f);
    c->pivot = json_true(follow, "pivotingOffset", 1);
    for (int i = 0; i < 6; i++) {
        float *lim = c->limit[i];
        lim[0] = -INFINITY; lim[1] = INFINITY;
        struct json *v = json_get(json_get(follow, "limits"), limits[i]);
        if (!v || v->type != 's') continue;
        char *end, *colon = strchr(v->str, ':');  // "lowest:highest", either may be left out
        float lo = strtof(v->str, &end);
        if (end != v->str && !isnan(lo)) lim[0] = lo;
        float hi = colon ? strtof(colon + 1, &end) : 0;
        if (colon && end != colon + 1 && !isnan(hi)) lim[1] = hi;
        if (lim[0] > lim[1]) return "a limit has its lowest above its highest";
    }
    if (json_true(follow, "forceUpright", 0)) c->limit[5][0] = c->limit[5][1] = 0;

    c->from_origin = json_true(move, "fromOrigin", 1);
    c->script_in_menu = json_true(move, "enableInMenu", 0);
    struct json *list = json_get(move, "scriptList");
    for (struct json *v = list && list->type == '[' ? list->child : NULL; v; v = v->next) {
        if (v->type != 's' || c->nscripts == CAM_SCRIPTS) continue;
        if (strlen(v->str) >= sizeof(c->script[0]) || strchr(v->str, '/') || !*v->str || *v->str == '.') return "a wrong movement script name";
        strcpy(c->script[c->nscripts++], v->str);
    }
    return NULL;
}

static const char *cam_add(struct cam_script *s, struct vec pos, struct vec rot, float fov, float duration, float hold, bool eased) {
    if (s->count == CAM_FRAMES) return "too many movements";
    if (duration < 0 || hold < 0) return "a movement with a time below zero";
    float start = s->length;
    s->length = start + duration + hold;
    s->frame[s->count++] = (struct cam_frame){ { pos, quat_euler(rot), fov > 0 ? cam_clamp(fov, 1, 170) : 0 }, start, start + duration, s->length, eased };
    return NULL;
}

// A movement script of Camera2, or of Camera Plus.
static const char *cam_script_load(struct cam_script *s, struct json_reader *r, char *text) {
    struct json *o = json_parse(r, text), *plus = json_get(o, "Movements"), *list = plus ? plus : json_get(o, "frames");
    if (!o) return "not a JSON file, or a comma or bracket is missing";
    if (!list || list->type != '[' || !list->child) return "no movements in it";
    s->count = 0;
    s->length = 0;
    s->loop = plus || json_true(o, "loop", 1);
    s->sync = plus ? !cam_word(o, "ActiveInPauseMenu", "true") : json_true(o, "syncToSong", 0);
    const char *why = NULL;
    for (struct json *m = list->child; m && !why; m = m->next) {
        if (plus) {
            why = cam_add(s, cam_vec(m, "StartPos"), cam_vec(m, "StartRot"), cam_num(json_get(m, "StartPos"), "FOV", 0), 0, 0, false);
            if (!why) why = cam_add(s, cam_vec(m, "EndPos"), cam_vec(m, "EndRot"), cam_num(json_get(m, "EndPos"), "FOV", 0),
                                    cam_num(m, "Duration", 0), cam_num(m, "Delay", 0), cam_word(m, "EaseTransition", "true"));
        } else why = cam_add(s, cam_vec(m, "position"), cam_vec(m, "rotation"), cam_num(m, "FOV", 0),
                             cam_num(m, "duration", 0), cam_num(m, "holdTime", 0), cam_word(m, "transition", "Eased"));
    }
    return why;
}

// ---------------------------------------------------------------- where the camera is

// Where a script is after `t` seconds. `fov` is used until the script sets one.
static struct cam_pose cam_script_at(const struct cam_script *s, float t, float fov) {
    struct cam_pose now = { { 0, 0, 0 }, { 0, 0, 0, 1 }, fov };
    if (t < 0) t = 0;
    if (t > s->length) t = s->loop && s->length > 0 ? fmodf(t, s->length) : s->length;
    for (int i = 0; i < s->count && s->frame[i].start <= t; i++) {
        const struct cam_frame *f = &s->frame[i];
        float to_fov = f->to.fov > 0 ? f->to.fov : now.fov;
        if (t >= f->arrive) { now = f->to; now.fov = to_fov; continue; }
        float p = (t - f->start) / (f->arrive - f->start);
        if (f->eased) p = p < 0.5f ? 4 * p * p * p : 1 - 4 * (1 - p) * (1 - p) * (1 - p);
        return (struct cam_pose){ vec_mix(now.pos, f->to.pos, p), quat_mix(now.rot, f->to.rot, p, false), cam_mix(now.fov, to_fov, p) };
    }
    return now;
}

static float cam_limit_angle(float a, const float *lim) {
    if (a < 0) a += 360;
    return a > 180 ? fmaxf(a, 360 + lim[0]) : fminf(a, lim[1]);
}

// First person: `smooth` follows the head, `snap` puts it there at once. The result has the camera's own offset added.
static struct cam_pose cam_follow(const struct cam_config *c, struct cam_pose *smooth, struct vec pos, struct quat rot, float dt, bool snap) {
    const float (*l)[2] = c->limit;
    pos = (struct vec){ cam_clamp(pos.x, l[0][0], l[0][1]), cam_clamp(pos.y, l[1][0], l[1][1]), cam_clamp(pos.z, l[2][0], l[2][1]) };
    bool limited = false;
    for (int i = 3; i < 6; i++) limited |= isfinite(l[i][0]) || isfinite(l[i][1]);
    if (limited) {
        struct vec e = euler_of(rot);
        rot = quat_euler((struct vec){ cam_limit_angle(e.x, l[3]), cam_limit_angle(e.y, l[4]), cam_limit_angle(e.z, l[5]) });
    }
    smooth->pos = snap ? pos : vec_mix(smooth->pos, pos, cam_clamp(dt * c->smooth_pos, 0, 1));
    smooth->rot = snap ? rot : quat_mix(smooth->rot, rot, cam_clamp(dt * c->smooth_rot, 0, 1), true);
    struct vec off = c->pivot ? quat_turn(smooth->rot, c->pos) : c->pos;
    struct quat turn = quat_euler(c->rot);
    return (struct cam_pose){ { smooth->pos.x + off.x, smooth->pos.y + off.y, smooth->pos.z + off.z },
                              c->pivot ? quat_mul(smooth->rot, turn) : quat_mul(turn, smooth->rot), c->fov };
}

// Third person: a fixed place, or a movement script that starts from it or from the middle of the stage.
static struct cam_pose cam_place(const struct cam_config *c, const struct cam_script *s, float t) {
    struct cam_pose at = { c->pos, quat_euler(c->rot), c->fov };
    if (!s) return at;
    struct cam_pose move = cam_script_at(s, t, c->fov);
    if (c->from_origin) return move;
    struct vec off = quat_turn(at.rot, move.pos);
    return (struct cam_pose){ { at.pos.x + off.x, at.pos.y + off.y, at.pos.z + off.z }, quat_mul(at.rot, move.rot), move.fov };
}
