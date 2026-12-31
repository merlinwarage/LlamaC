/* prompts_tests.c - tests for prompts_merge.h (new versions of the shipped prompts into the user's prompts.json)
   Build: cl /nologo /W3 /utf-8 tests\prompts_tests.c
   Run:   prompts_tests.exe [prompts.json]   (with a file: prints the hash of each of its prompts, as in PM_BEFORE) */
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stddef.h>
#include <time.h>
#include <math.h>
#include <ctype.h>
#include "../src/util.h"
#include "../src/json.h"
#include "../src/provider.h"
#include "../src/config.h"
#include "../src/inflate.h"
#include "../src/docs.h"
#include "../src/update_core.h"
#include "../src/prompts_merge.h"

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

static PmRes R;
static char *g_rec; /* the record between two merges, like prompts.shipped.json */
/* one start of a version: the new text of the user's file (the old one when nothing is written) */
static char *start(char *user, const char *ship, const char *ver)
{
    char *rec, *t = pm_merge(user, ship, g_rec, ver, &rec, &R);
    if (rec)
    {
        free(g_rec);
        g_rec = rec;
    }
    if (!t)
        return user;
    free(user);
    return t;
}
static void fresh(void)
{
    free(g_rec);
    g_rec = NULL;
}
/* the text of prompt k as it stands in the file, "" = no such prompt */
static const char *txt(const char *file, const char *name)
{
    static char b[4][400];
    static int k;
    J *j = json_parse(file), *p = pm_find(j, name);
    char *o = b[k++ & 3];
    snprintf(o, 400, "%s", p && j_str(j_get(p, "text")) ? j_str(j_get(p, "text")) : "");
    j_free(j);
    return o;
}
static int count(const char *file)
{
    J *j = json_parse(file);
    int n = 0;
    for (J *c = j ? j->child : NULL; c; c = c->next)
        n++;
    j_free(j);
    return j ? n : -1;
}
#define V1 "[{\"name\":\"Summarizer\",\"text\":\"sum 1\",\"toolset\":\"4\"},{\"name\":\"Audit\",\"text\":\"audit 1\"}]"
#define V2 "[{\"name\":\"Summarizer\",\"text\":\"sum 2\",\"toolset\":\"4\"},{\"name\":\"Audit\",\"text\":\"audit 1\"},{\"name\":\"New\",\"text\":\"new 2\"}]"
#define V3 "[{\"name\":\"Summarizer\",\"text\":\"sum 3\",\"toolset\":\"4\"},{\"name\":\"Audit\",\"text\":\"audit 3\"},{\"name\":\"New\",\"text\":\"new 2\"}]"

static void t_unchanged(void)
{
    char *u;
    fresh();
    u = start(xstrdup(V1), V1, "1.0.0"); /* a new install: nothing to do, but remembered */
    CHECK(!strcmp(u, V1) && g_rec);
    u = start(u, V2, "2.0.0");
    CHECK(R.replaced == 1 && R.added == 1 && R.versions == 0 && count(u) == 3);
    CHECK(!strcmp(txt(u, "Summarizer"), "sum 2") && !strcmp(txt(u, "New"), "new 2") && strstr(u, "\"toolset\": \"4\""));
    {
        char *again = xstrdup(u);
        u = start(u, V2, "2.0.0"); /* every other start: nothing */
        CHECK(!strcmp(u, again) && !R.replaced && !R.added && !R.versions);
        free(again);
    }
    free(u);
}
static void t_changed(void)
{
    char *u, *a, *b;
    fresh();
    u = start(xstrdup(V1), V1, "1.0.0");
    free(u);
    u = xstrdup("[{\"name\":\"Mine\",\"text\":\"my own\",\"note\":[1,true,null]},{\"name\":\"Summarizer\",\"text\":\"MY sum\",\"toolset\":\"4\"},{\"name\":\"Audit\",\"text\":\"audit 1\"}]");
    u = start(u, V2, "5.10.0");
    CHECK(R.versions == 1 && R.replaced == 0 && R.added == 1 && count(u) == 5);
    CHECK(!strcmp(txt(u, "Mine"), "my own") && !strcmp(txt(u, "Summarizer"), "MY sum") && !strcmp(txt(u, "[v5.10.0] Summarizer"), "sum 2"));
    CHECK(strstr(u, "\"note\": [1, true, null]") != NULL); /* keys LlamaC does not know stay */
    a = strstr(u, "\"Summarizer\""), b = strstr(u, "[v5.10.0] Summarizer");
    CHECK(a && b && a < b && b < strstr(u, "\"Audit\"")); /* right after the user's */
    u = start(u, V2, "5.10.1"); /* the same list in the next version: not offered again */
    CHECK(count(u) == 5);
    u = start(u, V3, "5.11.0");
    CHECK(count(u) == 6 && !strcmp(txt(u, "[v5.11.0] Summarizer"), "sum 3") && !strcmp(txt(u, "[v5.10.0] Summarizer"), "sum 2") &&
          !strcmp(txt(u, "Summarizer"), "MY sum") && !strcmp(txt(u, "Audit"), "audit 3"));
    free(u);
    /* only the tool set or the reminder changed: that is a change too */
    fresh();
    free(start(xstrdup(V1), V1, "1.0.0"));
    u = start(xstrdup("[{\"name\":\"Summarizer\",\"text\":\"sum 1\",\"toolset\":\"0\"}]"), V2, "2.0.0");
    CHECK(R.versions == 1 && strstr(u, "\"toolset\": \"0\""));
    free(u);
}
static void t_deleted(void)
{
    char *u;
    fresh();
    free(start(xstrdup(V1), V1, "1.0.0"));
    u = start(xstrdup("[{\"name\":\"Audit\",\"text\":\"audit 1\"}]"), V3, "3.0.0");
    CHECK(count(u) == 2 && !*txt(u, "Summarizer") && !strcmp(txt(u, "Audit"), "audit 3") && !strcmp(txt(u, "New"), "new 2"));
    u = start(u, V1, "4.0.0"); /* no longer shipped: "New" stays */
    CHECK(!strcmp(txt(u, "New"), "new 2") && strstr(g_rec, "\"New\""));
    free(u);
    fresh();
    u = start(xstrdup("[]"), V1, "1.0.0"); /* no record, empty list */
    CHECK(count(u) == 2);
    free(u);
}
static void t_safe(void)
{
    char *rec;
    fresh();
    CHECK(!pm_merge("[{\"name\":\"a\",", V1, NULL, "1.0.0", &rec, &R) && !rec); /* cannot be read: not touched, tried again */
    CHECK(!pm_merge("{\"name\":\"a\"}", V1, NULL, "1.0.0", &rec, &R) && !rec);
    CHECK(!pm_merge(V1, "oops", NULL, "1.0.0", &rec, &R) && !rec);
    CHECK(!pm_merge(V1, "[]", NULL, "1.0.0", &rec, &R) && !rec);
    CHECK(!pm_merge(NULL, V1, NULL, "1.0.0", &rec, &R) && rec); /* no prompts file: none is made */
    free(rec);
    { /* a damaged record counts as none; BOM; CRLF and trailing blanks from an editor are no change */
        char *t = pm_merge("\xEF\xBB\xBF[{\"name\":\"summarizer\",\"text\":\"a\\r\\nb \\n\"}]", "[{\"name\":\"Summarizer\",\"text\":\"a\\nb\"}]", "{bad", "1.0.0", &rec, &R);
        CHECK(!t && rec);
        free(rec);
    }
}
static void t_before(void)
{ /* no record: what was shipped before the merge existed is known by PM_BEFORE */
    int n = 0;
    for (; PM_BEFORE[n][0]; n++)
        if (strlen(PM_BEFORE[n][1]) != PM_HASH - 1)
            break;
    CHECK(n > 40 && !PM_BEFORE[n][0]);
}
static char *slurp(const char *path)
{
    FILE *f = fopen(path, "rb");
    SB s = {0};
    char b[8192];
    size_t n;
    if (!f)
        return NULL;
    while ((n = fread(b, 1, sizeof b, f)) > 0)
        sb_add(&s, b, n);
    fclose(f);
    return s.p;
}
int main(int argc, char **argv)
{
    if (argc == 2)
    {
        char *t = slurp(argv[1]), h[PM_HASH];
        J *j = pm_parse(t, J_ARR);
        for (J *c = j ? j->child : NULL; c; c = c->next)
            pm_hash(c, h), printf("%s\t%s\n", j_str(j_get(c, "name")), h);
        return !j;
    }
    t_unchanged();
    t_changed();
    t_deleted();
    t_safe();
    t_before();
    printf("%d checks, %d failed\n", runs, fails);
    return fails != 0;
}
