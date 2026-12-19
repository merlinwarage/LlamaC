/* json.c - minimal JSON tree, parser and serializer */
#define _CRT_SECURE_NO_WARNINGS
#include "json.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define MAX_DEPTH 64

static void *jrealloc(void *p, size_t n)
{
    void *r = realloc(p, n ? n : 1);
    if (!r) abort();
    return r;
}
static char *jdup(const char *s)
{
    size_t n = strlen(s) + 1;
    return (char *)memcpy(jrealloc(NULL, n), s, n);
}

JVal *json_new(JType t)
{
    JVal *v = (JVal *)calloc(1, sizeof(JVal));
    if (!v) abort();
    v->t = t;
    return v;
}
JVal *json_str(const char *s) { JVal *v = json_new(JV_STR); v->s = jdup(s ? s : ""); return v; }
JVal *json_num(double n)      { JVal *v = json_new(JV_NUM); v->n = n; return v; }
JVal *json_bool(int b)        { JVal *v = json_new(JV_BOOL); v->b = !!b; return v; }

void json_free(JVal *v)
{
    int i;
    if (!v) return;
    for (i = 0; i < v->nitems; i++) {
        if (v->keys) free(v->keys[i]);
        json_free(v->items[i]);
    }
    free(v->s);
    free(v->items);
    free(v->keys);
    free(v);
}

static void grow(JVal *v)
{
    if (v->nitems < v->cap) return;
    v->cap = v->cap ? v->cap * 2 : 8;
    v->items = (JVal **)jrealloc(v->items, sizeof(JVal *) * v->cap);
    if (v->t == JV_OBJ) v->keys = (char **)jrealloc(v->keys, sizeof(char *) * v->cap);
}

static void obj_add(JVal *obj, char *key_owned, JVal *v)
{
    grow(obj);
    obj->keys[obj->nitems] = key_owned;
    obj->items[obj->nitems++] = v;
}

JVal *json_obj_set(JVal *obj, const char *key, JVal *v)
{
    int i;
    if (!obj || obj->t != JV_OBJ) { json_free(v); return NULL; }
    for (i = 0; i < obj->nitems; i++)
        if (strcmp(obj->keys[i], key) == 0) {
            json_free(obj->items[i]);
            obj->items[i] = v;
            return v;
        }
    obj_add(obj, jdup(key), v);
    return v;
}

JVal *json_arr_push(JVal *arr, JVal *v)
{
    if (!arr || arr->t != JV_ARR) { json_free(v); return NULL; }
    grow(arr);
    arr->items[arr->nitems++] = v;
    return v;
}

const JVal *json_get(const JVal *obj, const char *key)
{
    int i;
    if (!obj || obj->t != JV_OBJ) return NULL;
    for (i = obj->nitems - 1; i >= 0; i--) /* last duplicate wins, like most parsers */
        if (strcmp(obj->keys[i], key) == 0) return obj->items[i];
    return NULL;
}
const char *jstr(const JVal *obj, const char *key, const char *def)
{
    const JVal *v = json_get(obj, key);
    return (v && v->t == JV_STR) ? v->s : def;
}
double jnum(const JVal *obj, const char *key, double def)
{
    const JVal *v = json_get(obj, key);
    if (v && v->t == JV_NUM) return v->n;
    if (v && v->t == JV_STR && v->s[0]) { /* models sometimes send ids as strings: "12" */
        char *e;
        double d = strtod(v->s, &e);
        if (*e == 0) return d;
    }
    return def;
}

/* ---------- parser ---------- */

typedef struct { const char *p, *end; int depth; } P;

static void pws(P *p)
{
    while (p->p < p->end && (*p->p == ' ' || *p->p == '\t' || *p->p == '\n' || *p->p == '\r')) p->p++;
}

static int hex4(P *p, unsigned *out)
{
    unsigned v = 0;
    int i;
    if (p->end - p->p < 4) return 0;
    for (i = 0; i < 4; i++) {
        char c = *p->p++;
        v <<= 4;
        if (c >= '0' && c <= '9') v |= (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') v |= (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v |= (unsigned)(c - 'A' + 10);
        else return 0;
    }
    *out = v;
    return 1;
}

/* length of the valid UTF-8 sequence at s (lead byte >= 0x80), 0 = invalid (overlong, surrogate, > U+10FFFF, cut) */
static int utf8_seq(const unsigned char *s, const unsigned char *end)
{
    unsigned c = s[0], cp;
    int n, i;
    if (c >= 0xC2 && c <= 0xDF) n = 2, cp = c & 0x1F;
    else if (c >= 0xE0 && c <= 0xEF) n = 3, cp = c & 0x0F;
    else if (c >= 0xF0 && c <= 0xF4) n = 4, cp = c & 0x07;
    else return 0;
    if (end - s < n) return 0;
    for (i = 1; i < n; i++) {
        if ((s[i] & 0xC0) != 0x80) return 0;
        cp = (cp << 6) | (s[i] & 0x3F);
    }
    if ((n == 3 && (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF))) || (n == 4 && (cp < 0x10000 || cp > 0x10FFFF))) return 0;
    return n;
}

/* p->p at the opening quote; NULL on a malformed or unterminated string. Invalid UTF-8 (a board saved as ANSI by an
   editor) becomes U+FFFD: what we store and send is always valid UTF-8. */
static char *pstr(P *p)
{
    size_t cap = 32, len = 0;
    char *s = (char *)jrealloc(NULL, cap);
    p->p++;
    for (;;) {
        unsigned char c;
        if (p->p >= p->end) { free(s); return NULL; }
        c = (unsigned char)*p->p++;
        if (c == '"') break;
        if (len + 8 >= cap) { cap *= 2; s = (char *)jrealloc(s, cap); }
        if (c >= 0x80) {
            int n = utf8_seq((const unsigned char *)p->p - 1, (const unsigned char *)p->end);
            if (n) {
                memcpy(s + len, p->p - 1, (size_t)n);
                len += (size_t)n;
                p->p += n - 1;
            } else {
                memcpy(s + len, "\xEF\xBF\xBD", 3);
                len += 3;
            }
            continue;
        }
        if (c != '\\') { s[len++] = (char)c; continue; }
        if (p->p >= p->end) { free(s); return NULL; }
        c = (unsigned char)*p->p++;
        switch (c) {
        case 'n': s[len++] = '\n'; break;
        case 't': s[len++] = '\t'; break;
        case 'r': s[len++] = '\r'; break;
        case 'b': s[len++] = '\b'; break;
        case 'f': s[len++] = '\f'; break;
        case '/': case '"': case '\\': s[len++] = (char)c; break;
        case 'u': {
            unsigned cp, lo;
            if (!hex4(p, &cp)) { free(s); return NULL; }
            if (cp >= 0xD800 && cp <= 0xDBFF && p->end - p->p >= 6 && p->p[0] == '\\' && p->p[1] == 'u') {
                P q = *p;
                q.p += 2;
                if (hex4(&q, &lo) && lo >= 0xDC00 && lo <= 0xDFFF) {
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    p->p = q.p;
                }
            }
            if (cp >= 0xD800 && cp <= 0xDFFF) cp = 0xFFFD; /* lone surrogate */
            if (cp < 0x80) s[len++] = (char)cp;
            else if (cp < 0x800) { s[len++] = (char)(0xC0 | (cp >> 6)); s[len++] = (char)(0x80 | (cp & 63)); }
            else if (cp < 0x10000) { s[len++] = (char)(0xE0 | (cp >> 12)); s[len++] = (char)(0x80 | ((cp >> 6) & 63)); s[len++] = (char)(0x80 | (cp & 63)); }
            else { s[len++] = (char)(0xF0 | (cp >> 18)); s[len++] = (char)(0x80 | ((cp >> 12) & 63)); s[len++] = (char)(0x80 | ((cp >> 6) & 63)); s[len++] = (char)(0x80 | (cp & 63)); }
            break;
        }
        default: free(s); return NULL;
        }
    }
    s[len] = 0;
    return s;
}

static JVal *pval(P *p);

static JVal *pobj(P *p)
{
    JVal *o = json_new(JV_OBJ);
    p->p++;
    pws(p);
    if (p->p < p->end && *p->p == '}') { p->p++; return o; }
    for (;;) {
        char *k;
        JVal *v;
        pws(p);
        if (p->p >= p->end || *p->p != '"' || !(k = pstr(p))) break;
        pws(p);
        if (p->p >= p->end || *p->p != ':') { free(k); break; }
        p->p++;
        if (!(v = pval(p))) { free(k); break; }
        obj_add(o, k, v);
        pws(p);
        if (p->p < p->end && *p->p == ',') { p->p++; continue; }
        if (p->p < p->end && *p->p == '}') { p->p++; return o; }
        break;
    }
    json_free(o);
    return NULL;
}

static JVal *parr(P *p)
{
    JVal *a = json_new(JV_ARR);
    p->p++;
    pws(p);
    if (p->p < p->end && *p->p == ']') { p->p++; return a; }
    for (;;) {
        JVal *v = pval(p);
        if (!v) break;
        json_arr_push(a, v);
        pws(p);
        if (p->p < p->end && *p->p == ',') { p->p++; continue; }
        if (p->p < p->end && *p->p == ']') { p->p++; return a; }
        break;
    }
    json_free(a);
    return NULL;
}

static JVal *pval(P *p)
{
    JVal *r = NULL;
    pws(p);
    if (p->p >= p->end || ++p->depth > MAX_DEPTH) return NULL;
    switch (*p->p) {
    case '{': r = pobj(p); break;
    case '[': r = parr(p); break;
    case '"': {
        char *s = pstr(p);
        if (s) { r = json_new(JV_STR); r->s = s; }
        break;
    }
    case 't': if (p->end - p->p >= 4 && !memcmp(p->p, "true", 4)) { p->p += 4; r = json_bool(1); } break;
    case 'f': if (p->end - p->p >= 5 && !memcmp(p->p, "false", 5)) { p->p += 5; r = json_bool(0); } break;
    case 'n': if (p->end - p->p >= 4 && !memcmp(p->p, "null", 4)) { p->p += 4; r = json_new(JV_NULL); } break;
    default:
        if (*p->p == '-' || (*p->p >= '0' && *p->p <= '9')) { /* strtod alone would also take "inf", "0x1F", ... */
            char *ep;
            double d = strtod(p->p, &ep);
            if (ep != p->p && ep <= p->end) { p->p = ep; r = json_num(d); }
        }
    }
    p->depth--;
    return r;
}

JVal *json_parse(const char *text)
{
    P p;
    JVal *v;
    if (!text) return NULL;
    p.p = text;
    p.end = text + strlen(text);
    p.depth = 0;
    if (p.end - p.p >= 3 && !memcmp(p.p, "\xEF\xBB\xBF", 3)) p.p += 3; /* UTF-8 BOM from Notepad edits */
    v = pval(&p);
    pws(&p);
    if (v && p.p != p.end) { json_free(v); return NULL; }
    return v;
}

/* ---------- builder ---------- */

void jb_init(JB *b) { b->cap = 256; b->len = 0; b->buf = (char *)jrealloc(NULL, b->cap); b->buf[0] = 0; }
void jb_free(JB *b) { free(b->buf); b->buf = NULL; b->len = b->cap = 0; }
char *jb_take(JB *b) { char *s = b->buf; b->buf = NULL; b->len = b->cap = 0; return s; }

static void jb_need(JB *b, size_t n)
{
    if (b->len + n + 1 <= b->cap) return;
    while (b->len + n + 1 > b->cap) b->cap *= 2;
    b->buf = (char *)jrealloc(b->buf, b->cap);
}
void jb_putn(JB *b, const char *s, size_t n) { jb_need(b, n); memcpy(b->buf + b->len, s, n); b->len += n; b->buf[b->len] = 0; }
void jb_put(JB *b, const char *s) { jb_putn(b, s, strlen(s)); }

void jb_printf(JB *b, const char *fmt, ...)
{
    char t[512];
    int n;
    va_list ap;
    va_start(ap, fmt);
    n = _vsnprintf(t, sizeof t, fmt, ap);
    va_end(ap);
    if (n < 0 || n >= (int)sizeof t) n = (int)sizeof t - 1;
    jb_putn(b, t, (size_t)n);
}

void jb_escaped(JB *b, const char *s)
{
    const char *run = s;
    jb_put(b, "\"");
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        const char *rep = NULL;
        char t[8];
        if (c == '"') rep = "\\\"";
        else if (c == '\\') rep = "\\\\";
        else if (c == '\n') rep = "\\n";
        else if (c == '\r') rep = "\\r";
        else if (c == '\t') rep = "\\t";
        else if (c < 0x20) { sprintf(t, "\\u%04x", c); rep = t; }
        if (!rep) continue;
        jb_putn(b, run, (size_t)(s - run));
        jb_put(b, rep);
        run = s + 1;
    }
    jb_putn(b, run, (size_t)(s - run));
    jb_put(b, "\"");
}

static void jb_nl(JB *b, int indent, int depth)
{
    int i;
    if (!indent) return;
    static const char sp[] = "\n                                                                ";
    jb_put(b, "\n");
    for (i = indent * depth; i > 0; i -= 64) jb_put(b, sp + 1 + 64 - (i < 64 ? i : 64)); /* up to 64 spaces a call */
}

static void jb_print_d(JB *b, const JVal *v, int indent, int depth)
{
    int i;
    if (!v) { jb_put(b, "null"); return; }
    switch (v->t) {
    case JV_NULL: jb_put(b, "null"); break;
    case JV_BOOL: jb_put(b, v->b ? "true" : "false"); break;
    case JV_NUM:
        if (v->n == floor(v->n) && fabs(v->n) < 1e15) jb_printf(b, "%lld", (long long)v->n);
        else if (v->n != v->n || fabs(v->n) > 1.7e308) jb_put(b, "null"); /* NaN / inf are not JSON */
        else jb_printf(b, "%.17g", v->n);
        break;
    case JV_STR: jb_escaped(b, v->s ? v->s : ""); break;
    case JV_ARR:
    case JV_OBJ:
        jb_put(b, v->t == JV_ARR ? "[" : "{");
        for (i = 0; i < v->nitems; i++) {
            if (i) jb_put(b, ",");
            jb_nl(b, indent, depth + 1);
            if (v->t == JV_OBJ) {
                jb_escaped(b, v->keys[i]);
                jb_put(b, indent ? ": " : ":");
            }
            jb_print_d(b, v->items[i], indent, depth + 1);
        }
        if (v->nitems) jb_nl(b, indent, depth);
        jb_put(b, v->t == JV_ARR ? "]" : "}");
        break;
    }
}

void jb_print(JB *b, const JVal *v, int indent) { jb_print_d(b, v, indent, 0); }
