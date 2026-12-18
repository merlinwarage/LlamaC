#define _CRT_SECURE_NO_WARNINGS
#include "json.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

static char *xstr(const char *s) {
    size_t n = strlen(s) + 1;
    char *r = (char *)malloc(n);
    if (r) memcpy(r, s, n);
    return r;
}

JVal *json_new(JType t) {
    JVal *v = (JVal *)calloc(1, sizeof(JVal));
    if (v) v->t = t;
    return v;
}
JVal *json_str(const char *s) { JVal *v = json_new(JV_STR); if (v) v->s = xstr(s ? s : ""); return v; }
JVal *json_num(double n)      { JVal *v = json_new(JV_NUM); if (v) v->n = n; return v; }
JVal *json_bool(int b)        { JVal *v = json_new(JV_BOOL); if (v) v->b = !!b; return v; }

void json_free(JVal *v) {
    int i;
    if (!v) return;
    free(v->s);
    for (i = 0; i < v->nitems; i++) {
        if (v->t == JV_OBJ) free(v->pairs[i].key);
        json_free(v->items[i]);
    }
    free(v->items);
    free(v->pairs);
    free(v);
}

JVal *json_obj_set(JVal *obj, const char *key, JVal *v) {
    int i;
    if (!obj || obj->t != JV_OBJ) { json_free(v); return NULL; }
    for (i = 0; i < obj->npairs; i++) {
        if (strcmp(obj->pairs[i].key, key) == 0) {
            json_free(obj->items[i]);
            obj->items[i] = v;
            return v;
        }
    }
    obj->pairs = (JPair *)realloc(obj->pairs, sizeof(JPair) * (obj->npairs + 1));
    obj->items = (JVal **)realloc(obj->items, sizeof(JVal *) * (obj->npairs + 1));
    obj->pairs[obj->npairs].key = xstr(key);
    obj->pairs[obj->npairs].val = v;
    obj->items[obj->npairs] = v;
    obj->npairs++;
    return v;
}

JVal *json_arr_push(JVal *arr, JVal *v) {
    if (!arr || arr->t != JV_ARR) { json_free(v); return NULL; }
    arr->items = (JVal **)realloc(arr->items, sizeof(JVal *) * (arr->nitems + 1));
    arr->items[arr->nitems++] = v;
    return v;
}

const JVal *json_get(const JVal *obj, const char *key) {
    int i;
    if (!obj || obj->t != JV_OBJ) return NULL;
    for (i = 0; i < obj->npairs; i++)
        if (strcmp(obj->pairs[i].key, key) == 0) return obj->pairs[i].val;
    return NULL;
}
const char *jstr(const JVal *obj, const char *key, const char *def) {
    const JVal *v = json_get(obj, key);
    return (v && v->t == JV_STR) ? v->s : def;
}
double jnum(const JVal *obj, const char *key, double def) {
    const JVal *v = json_get(obj, key);
    return (v && v->t == JV_NUM) ? v->n : def;
}

/* ---------- parser ---------- */

typedef struct { const char *p, *end; } P;

static void pws(P *p) {
    while (p->p < p->end && (*p->p == ' ' || *p->p == '\t' || *p->p == '\n' || *p->p == '\r')) p->p++;
}

static unsigned hex4(P *p) {
    unsigned v = 0; int i;
    for (i = 0; i < 4 && p->p < p->end; i++) {
        char c = *p->p++;
        v <<= 4;
        if (c >= '0' && c <= '9') v |= (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') v |= (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v |= (unsigned)(c - 'A' + 10);
    }
    return v;
}

static char *pstr(P *p) { /* p->p at opening quote */
    size_t cap = 64, len = 0;
    char *s = (char *)malloc(cap);
    p->p++; /* skip " */
    while (p->p < p->end && *p->p != '"') {
        char c;
        if (len + 8 >= cap) { cap *= 2; s = (char *)realloc(s, cap); }
        if (*p->p == '\\') {
            char e;
            p->p++;
            e = (p->p < p->end) ? *p->p++ : 0;
            switch (e) {
            case 'n': c = '\n'; break;
            case 't': c = '\t'; break;
            case 'r': c = '\r'; break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            case '/': c = '/'; break;
            case '"': c = '"'; break;
            case '\\': c = '\\'; break;
            case 'u': {
                unsigned cp = hex4(p);
                if (cp >= 0xD800 && cp <= 0xDBFF && p->p + 1 < p->end && p->p[0] == '\\' && p->p[1] == 'u') {
                    P q = *p; q.p += 2; /* low surrogate digits start after the \u */
                    {
                        unsigned lo = hex4(&q);
                        if (lo >= 0xDC00 && lo <= 0xDFFF) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); p->p = q.p; }
                    }
                }
                if (cp < 0x80) { s[len++] = (char)cp; }
                else if (cp < 0x800) { s[len++] = (char)(0xC0 | (cp >> 6)); s[len++] = (char)(0x80 | (cp & 63)); }
                else if (cp < 0x10000) { s[len++] = (char)(0xE0 | (cp >> 12)); s[len++] = (char)(0x80 | ((cp >> 6) & 63)); s[len++] = (char)(0x80 | (cp & 63)); }
                else { s[len++] = (char)(0xF0 | (cp >> 18)); s[len++] = (char)(0x80 | ((cp >> 12) & 63)); s[len++] = (char)(0x80 | ((cp >> 6) & 63)); s[len++] = (char)(0x80 | (cp & 63)); }
                continue;
            }
            default: c = e; break;
            }
            s[len++] = c;
        } else {
            s[len++] = *p->p++;
        }
    }
    if (p->p < p->end) p->p++; /* skip closing quote */
    s[len] = 0;
    return s;
}

static JVal *pval(P *p) {
    pws(p);
    if (p->p >= p->end) return NULL;
    switch (*p->p) {
    case '{': {
        JVal *o = json_new(JV_OBJ);
        p->p++;
        pws(p);
        if (p->p < p->end && *p->p == '}') { p->p++; return o; }
        for (;;) {
            char *k; JVal *v;
            pws(p);
            if (p->p >= p->end || *p->p != '"') { json_free(o); return NULL; }
            k = pstr(p);
            pws(p);
            if (p->p >= p->end || *p->p != ':') { free(k); json_free(o); return NULL; }
            p->p++;
            v = pval(p);
            if (!v) { free(k); json_free(o); return NULL; }
            json_obj_set(o, k, v);
            free(k);
            pws(p);
            if (p->p < p->end && *p->p == ',') { p->p++; continue; }
            if (p->p < p->end && *p->p == '}') { p->p++; return o; }
            json_free(o); return NULL;
        }
    }
    case '[': {
        JVal *a = json_new(JV_ARR);
        p->p++;
        pws(p);
        if (p->p < p->end && *p->p == ']') { p->p++; return a; }
        for (;;) {
            JVal *v = pval(p);
            if (!v) { json_free(a); return NULL; }
            json_arr_push(a, v);
            pws(p);
            if (p->p < p->end && *p->p == ',') { p->p++; continue; }
            if (p->p < p->end && *p->p == ']') { p->p++; return a; }
            json_free(a); return NULL;
        }
    }
    case '"': {
        JVal *v = json_new(JV_STR);
        v->s = pstr(p);
        return v;
    }
    case 't': if (p->end - p->p >= 4 && memcmp(p->p, "true", 4) == 0) { p->p += 4; return json_bool(1); } return NULL;
    case 'f': if (p->end - p->p >= 5 && memcmp(p->p, "false", 5) == 0) { p->p += 5; return json_bool(0); } return NULL;
    case 'n': if (p->end - p->p >= 4 && memcmp(p->p, "null", 4) == 0) { p->p += 4; return json_new(JV_NULL); } return NULL;
    default: {
        char *ep;
        double d = strtod(p->p, &ep);
        if (ep == p->p) return NULL;
        p->p = ep;
        return json_num(d);
    }
    }
}

JVal *json_parse(const char *text) {
    P p;
    if (!text) return NULL;
    p.p = text;
    p.end = text + strlen(text);
    return pval(&p);
}

/* ---------- builder ---------- */

void jb_init(JB *b) { b->cap = 256; b->len = 0; b->buf = (char *)malloc(b->cap); b->buf[0] = 0; }
void jb_free(JB *b) { free(b->buf); b->buf = NULL; b->len = b->cap = 0; }

static void jb_need(JB *b, int n) {
    while (b->len + n + 1 > b->cap) {
        b->cap *= 2;
        b->buf = (char *)realloc(b->buf, b->cap);
    }
}
void jb_put(JB *b, const char *s) { int n = (int)strlen(s); jb_need(b, n); memcpy(b->buf + b->len, s, n); b->len += n; b->buf[b->len] = 0; }
void jb_putn(JB *b, const char *s, int n) { jb_need(b, n); memcpy(b->buf + b->len, s, n); b->len += n; b->buf[b->len] = 0; }

void jb_escaped(JB *b, const char *s) {
    jb_put(b, "\"");
    for (; *s; s++) {
        switch (*s) {
        case '"': jb_put(b, "\\\""); break;
        case '\\': jb_put(b, "\\\\"); break;
        case '\n': jb_put(b, "\\n"); break;
        case '\r': jb_put(b, "\\r"); break;
        case '\t': jb_put(b, "\\t"); break;
        default:
            if ((unsigned char)*s < 0x20) { char t[8]; sprintf(t, "\\u%04x", (unsigned char)*s); jb_put(b, t); }
            else jb_putn(b, s, 1);
        }
    }
    jb_put(b, "\"");
}

static void jb_pad(JB *b, int indent, int level) {
    int i;
    if (!indent) return;
    jb_put(b, "\n");
    for (i = 0; i < indent * level; i++) jb_put(b, " ");
}

void jb_print(JB *b, const JVal *v, int indent) {
    int i;
    if (!v) { jb_put(b, "null"); return; }
    switch (v->t) {
    case JV_NULL: jb_put(b, "null"); break;
    case JV_BOOL: jb_put(b, v->b ? "true" : "false"); break;
    case JV_NUM: {
        char t[40];
        if (v->n == floor(v->n) && fabs(v->n) < 1e15) sprintf(t, "%lld", (long long)v->n);
        else sprintf(t, "%g", v->n);
        jb_put(b, t);
        break;
    }
    case JV_STR: jb_escaped(b, v->s ? v->s : ""); break;
    case JV_ARR:
        jb_put(b, "[");
        for (i = 0; i < v->nitems; i++) {
            if (i) jb_put(b, ",");
            jb_pad(b, indent, indent ? (int)(v->nitems ? 1 : 0) + 1 : 0);
            jb_print(b, v->items[i], indent);
        }
        if (indent && v->nitems) jb_pad(b, indent, 0);
        jb_put(b, "]");
        break;
    case JV_OBJ:
        jb_put(b, "{");
        for (i = 0; i < v->npairs; i++) {
            if (i) jb_put(b, ",");
            if (indent) jb_pad(b, indent, 1);
            jb_escaped(b, v->pairs[i].key);
            jb_put(b, ":");
            if (indent) jb_put(b, " ");
            jb_print(b, v->items[i], indent);
        }
        if (indent && v->npairs) jb_pad(b, indent, 0);
        jb_put(b, "}");
        break;
    }
}