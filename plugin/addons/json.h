// Small JSON reader. Works inside the given text, which it changes. Allows comments and trailing commas.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define JSON_NODES 4096  // shortcut: fixed size, raise it if a real config is refused as too large
struct json { char type; char *key, *str; double num; struct json *child, *next; };  // type: { [ s n t f 0
struct json_reader { char *at; int used, depth; struct json nodes[JSON_NODES]; };

static void json_space(struct json_reader *r) {
    for (;;) {
        while (*r->at && strchr(" \t\r\n", *r->at)) r->at++;
        if (r->at[0] == '/' && r->at[1] == '/') { while (*r->at && *r->at != '\n') r->at++; }
        else if (r->at[0] == '/' && r->at[1] == '*') {
            char *end = strstr(r->at + 2, "*/");
            r->at = end ? end + 2 : r->at + strlen(r->at);
        } else return;
    }
}

static int json_hex4(const char *s, unsigned *out) {
    *out = 0;
    for (int i = 0; i < 4; i++) {
        char c = s[i];
        int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (v < 0) return 0;
        *out = *out * 16 + v;
    }
    return 1;
}

// Decodes a string in place; the result is never longer than the source.
static char *json_string(struct json_reader *r) {
    if (*r->at != '"') return NULL;
    char *in = r->at + 1, *start = in, *out = in;
    while (*in && *in != '"') {
        if (*in != '\\') { *out++ = *in++; continue; }
        char c = in[1];
        const char *from = "\"\\/bfnrt", *to = "\"\\/\b\f\n\r\t", *p = c ? strchr(from, c) : NULL;
        if (p) { *out++ = to[p - from]; in += 2; continue; }
        unsigned u, low;
        if (c != 'u' || !json_hex4(in + 2, &u)) return NULL;
        in += 6;
        if (u >= 0xD800 && u < 0xDC00) {
            if (in[0] != '\\' || in[1] != 'u' || !json_hex4(in + 2, &low) || low < 0xDC00 || low > 0xDFFF) return NULL;
            u = 0x10000 + ((u - 0xD800) << 10) + (low - 0xDC00);
            in += 6;
        } else if (u >= 0xDC00 && u < 0xE000) return NULL;
        if (!u) return NULL;
        if (u < 0x80) *out++ = (char)u;
        else if (u < 0x800) { *out++ = (char)(0xC0 | u >> 6); *out++ = (char)(0x80 | (u & 63)); }
        else if (u < 0x10000) { *out++ = (char)(0xE0 | u >> 12); *out++ = (char)(0x80 | (u >> 6 & 63)); *out++ = (char)(0x80 | (u & 63)); }
        else { *out++ = (char)(0xF0 | u >> 18); *out++ = (char)(0x80 | (u >> 12 & 63)); *out++ = (char)(0x80 | (u >> 6 & 63)); *out++ = (char)(0x80 | (u & 63)); }
    }
    if (*in != '"') return NULL;
    r->at = in + 1;
    *out = 0;
    return start;
}

static struct json *json_value(struct json_reader *r) {
    if (r->used == JSON_NODES || r->depth > 32) return NULL;
    struct json *v = &r->nodes[r->used++];
    memset(v, 0, sizeof(*v));
    json_space(r);
    char c = *r->at;
    if (c == '{' || c == '[') {
        char end = c == '{' ? '}' : ']';
        struct json **tail = &v->child;
        v->type = c;
        r->at++;
        r->depth++;
        for (;;) {
            json_space(r);
            if (*r->at == end) break;
            char *key = NULL;
            if (c == '{') {
                if (!(key = json_string(r))) return NULL;
                json_space(r);
                if (*r->at++ != ':') return NULL;
            }
            struct json *child = json_value(r);
            if (!child) return NULL;
            child->key = key;
            *tail = child;
            tail = &child->next;
            json_space(r);
            if (*r->at == ',') r->at++; else if (*r->at != end) return NULL;
        }
        r->at++;
        r->depth--;
        return v;
    }
    if (c == '"') { v->type = 's'; return (v->str = json_string(r)) ? v : NULL; }
    if (!strncmp(r->at, "true", 4)) { v->type = 't'; r->at += 4; return v; }
    if (!strncmp(r->at, "false", 5)) { v->type = 'f'; r->at += 5; return v; }
    if (!strncmp(r->at, "null", 4)) { v->type = '0'; r->at += 4; return v; }
    char *end;
    if (!strchr("-0123456789", c) || !c) return NULL;
    v->type = 'n';
    v->num = strtod(r->at, &end);
    if (end == r->at) return NULL;
    r->at = end;
    return v;
}

// The parsed text, or NULL; then r->at is where reading stopped.
static struct json *json_parse(struct json_reader *r, char *text) {
    r->used = r->depth = 0;
    r->at = !strncmp(text, "\xEF\xBB\xBF", 3) ? text + 3 : text;
    struct json *v = json_value(r);
    if (v) json_space(r);
    return v && !*r->at ? v : NULL;
}

static struct json *json_get(struct json *object, const char *key) {
    for (struct json *v = object && object->type == '{' ? object->child : NULL; v; v = v->next)
        if (!strcasecmp(v->key, key)) return v->type == '0' ? NULL : v;
    return NULL;
}
static inline double json_num(struct json *object, const char *key, double other) {
    struct json *v = json_get(object, key);
    return v && v->type == 'n' ? v->num : other;
}
static int json_true(struct json *object, const char *key, int other) {
    struct json *v = json_get(object, key);
    return v && (v->type == 't' || v->type == 'f') ? v->type == 't' : other;
}
