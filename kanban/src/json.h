/* json.h - minimal JSON tree, parser and serializer (UTF-8 in, UTF-8 out) */
#ifndef KANBAN_JSON_H
#define KANBAN_JSON_H

#include <stddef.h>

typedef enum { JV_NULL, JV_BOOL, JV_NUM, JV_STR, JV_ARR, JV_OBJ } JType;

typedef struct JVal JVal;

struct JVal {
    JType t;
    int b;          /* JV_BOOL */
    double n;       /* JV_NUM */
    char *s;        /* JV_STR */
    JVal **items;   /* JV_ARR elements, JV_OBJ values (parallel to keys) */
    char **keys;    /* JV_OBJ */
    int nitems, cap;
};

JVal *json_new(JType t);
JVal *json_str(const char *s);
JVal *json_num(double n);
JVal *json_bool(int b);
void  json_free(JVal *v);

JVal *json_obj_set(JVal *obj, const char *key, JVal *v); /* add or replace; takes ownership of v */
JVal *json_arr_push(JVal *arr, JVal *v);                 /* takes ownership of v */

const JVal *json_get(const JVal *obj, const char *key);  /* NULL if absent or obj is not an object */
const char *jstr(const JVal *obj, const char *key, const char *def);
double      jnum(const JVal *obj, const char *key, double def);

JVal *json_parse(const char *text); /* NULL on any syntax error, trailing garbage or nesting deeper than 64 */

/* growable string buffer + serializer */
typedef struct { char *buf; size_t len, cap; } JB;
void  jb_init(JB *b);
void  jb_free(JB *b);
char *jb_take(JB *b); /* hands the malloc'd string to the caller */
void  jb_put(JB *b, const char *s);
void  jb_putn(JB *b, const char *s, size_t n);
void  jb_printf(JB *b, const char *fmt, ...);
void  jb_escaped(JB *b, const char *s); /* a quoted JSON string */
void  jb_print(JB *b, const JVal *v, int indent); /* indent 0 = compact */

#endif
