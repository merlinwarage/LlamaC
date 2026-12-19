#ifndef JSON_H
#define JSON_H

typedef enum { JV_NULL, JV_BOOL, JV_NUM, JV_STR, JV_ARR, JV_OBJ } JType;

typedef struct JVal JVal;
typedef struct { char *key; JVal *val; } JPair;

struct JVal {
    JType t;
    int b;          /* JV_BOOL */
    double n;       /* JV_NUM */
    char *s;        /* JV_STR */
    JVal **items;   /* JV_ARR: elements, JV_OBJ: values (parallel to pairs) */
    JPair *pairs;   /* JV_OBJ */
    int nitems;
    int npairs;
};

JVal *json_new(JType t);
JVal *json_str(const char *s);
JVal *json_num(double n);
JVal *json_bool(int b);
void  json_free(JVal *v);

JVal *json_obj_set(JVal *obj, const char *key, JVal *v); /* add or replace */
JVal *json_arr_push(JVal *arr, JVal *v);

const JVal *json_get(const JVal *obj, const char *key); /* NULL if absent */
const char *jstr(const JVal *obj, const char *key, const char *def);
double      jnum(const JVal *obj, const char *key, double def);

JVal *json_parse(const char *text); /* NULL on error */

/* Growable string buffer + serializer */
typedef struct { char *buf; int len, cap; } JB;
void jb_init(JB *b);
void jb_free(JB *b);
void jb_put(JB *b, const char *s);
void jb_putn(JB *b, const char *s, int n);
void jb_escaped(JB *b, const char *s); /* string content with quotes/escapes */
void jb_print(JB *b, const JVal *v, int indent);

#endif