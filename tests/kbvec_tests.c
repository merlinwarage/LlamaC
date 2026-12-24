/* kbvec_tests.c - portable tests for kb_vec.h: vector cache, response parsing, similarity and merging.
   Build: cl /nologo /W3 /utf-8 tests\kbvec_tests.c */
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stddef.h>
#include <math.h>
#include "../src/util.h"
#include "../src/json.h"
#include "../src/kb_vec.h"

static int fails, runs;
#define CHECK(c)                                                \
    do                                                          \
    {                                                           \
        runs++;                                                 \
        if (!(c))                                               \
        {                                                       \
            fails++;                                            \
            printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); \
        }                                                       \
    } while (0)

int main(void)
{
    { /* response: out of order, unit length; a missing or odd row fails the whole batch */
        float *v[2];
        int dim = 0;
        CHECK(kv_parse("{\"data\":[{\"index\":1,\"embedding\":[0,5]},{\"index\":0,\"embedding\":[3,4]}]}", 2, v, &dim));
        CHECK(dim == 2 && fabs(v[0][0] - 0.6) < 1e-6 && fabs(v[0][1] - 0.8) < 1e-6 && v[1][1] == 1.0f);
        free(v[0]);
        free(v[1]);
        CHECK(!kv_parse("{\"data\":[{\"index\":0,\"embedding\":[1,2]}]}", 2, v, &dim) && !v[0] && !v[1]);
        CHECK(!kv_parse("{\"data\":[{\"embedding\":[1,2]},{\"embedding\":[1,2,3]}]}", 2, v, &dim));
        CHECK(!kv_parse("{\"error\":{\"message\":\"x\"}}", 1, v, &dim));
        CHECK(!kv_parse("not json", 1, v, &dim));
    }
    { /* cache: round trip, lookup, broken files ignored */
        KvSet s = {0}, t = {0};
        float a[3] = {1, 0, 0}, b[3] = {0, 1, 0}, two[2] = {1, 0};
        size_t len = 0;
        char *f;
        CHECK(kv_add(&s, 42, a, 3) && kv_add(&s, 7, b, 3) && !kv_add(&s, 9, two, 2));
        kv_sort(&s);
        CHECK(kv_find(&s, 7) && kv_find(&s, 7)[1] == 1.0f && kv_find(&s, 42)[0] == 1.0f && !kv_find(&s, 8));
        f = kv_save(&s, &len);
        CHECK(len == 12 + 2 * (8 + 12));
        kv_load(&t, f, len);
        CHECK(t.n == 2 && t.dim == 3 && kv_find(&t, 42) && kv_find(&t, 42)[0] == 1.0f);
        kv_free(&t);
        kv_load(&t, f, len - 1);
        CHECK(t.n == 0);
        kv_load(&t, "junk", 4);
        CHECK(t.n == 0);
        free(f);
        kv_free(&s);
        kv_free(&t);
    }
    { /* pruning keeps what is asked for; a dimension that is no multiple of 4 */
        KvSet s = {0};
        float a[5] = {1, 2, 3, 4, 5};
        unsigned long long keep[2] = {3, 77};
        for (int i = 0; i < 9; i++)
            a[0] = (float)i, kv_add(&s, (unsigned long long)i, a, 5);
        kv_sort(&s);
        kv_drop_stale(&s, keep, 2);
        CHECK(s.n == 1 && kv_find(&s, 3) && kv_find(&s, 3)[0] == 3.0f && !kv_find(&s, 4));
        kv_drop_stale(&s, keep + 1, 1);
        CHECK(s.n == 1); /* nothing would be left: kept as it is */
        a[0] = 1;
        CHECK(kv_dot(a, a, 5) == 55.0f);
        kv_free(&s);
    }
    { /* similarity: threshold, the 0.10 window, unembedded rows */
        float v[] = {1, 0, /**/ 0.96f, 0.28f, /**/ 0.6f, 0.8f, /**/ 0, 0};
        float q[2] = {1, 0};
        int out[4];
        double best = 0;
        CHECK(kv_top(v, 4, 2, q, 0.5, out, 4, &best) == 2 && out[0] == 0 && out[1] == 1 && fabs(best - 1.0) < 1e-6);
        CHECK(kv_top(v + 4, 2, 2, q, 0.5, out, 4, &best) == 1 && out[0] == 0);
        CHECK(kv_top(v + 6, 1, 2, q, 0.5, out, 4, &best) == 0);
        CHECK(kv_top(v, 0, 2, q, 0.5, out, 4, &best) == 0);
    }
    { /* merge: what both found first, then by rank */
        int a[] = {5, 6, 7}, b[] = {7, 8}, out[8];
        CHECK(kv_merge(a, 3, b, 2, out, 8) == 4 && out[0] == 7 && out[1] == 5 && out[2] == 6 && out[3] == 8);
        CHECK(kv_merge(a, 3, NULL, 0, out, 2) == 2 && out[0] == 5 && out[1] == 6);
        CHECK(kv_merge(NULL, 0, b, 2, out, 8) == 2 && out[0] == 7);
    }
    { /* cuts at a character boundary */
        CHECK(kv_cut("a\xC3\xA9z", 2) == 1 && kv_cut("abc", 10) == 3);
        CHECK(kv_hash("a", 1) != kv_hash("b", 1));
    }
    printf("%d checks, %d failed\n", runs, fails);
    return fails ? 1 : 0;
}
