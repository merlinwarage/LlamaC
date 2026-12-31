/* toolcall_tests.c - portable tests for tool-call handling: where invalid JSON arguments go wrong (tc_json_err),
   the narrow repairs (tc_args_fix), tool name normalisation and suggestions (tc_norm_name, tc_suggest), tool calls
   recovered from the reply text (tc_from_text), the repeated-call count (request.h tool_repeat_count), and for MCP
   servers loaded on demand: which ones (mcp_lazy_plan), the tool query (mcp_query_score) and the argument check
   against a tool's schema (tc_schema_check).
   Build: cl /nologo /W3 /utf-8 tests\toolcall_tests.c */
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
#include "../src/prompts.h"
#include "../src/chat_tree.h"
#include "../src/regex.h"
#include "../src/textops.h"
#include "../src/tools_core.h"
#include "../src/request.h"

static char *tools_schema_build(void) { return NULL; }
static int mem_tools_sent(const Cfg *g) { return g->tools_on && g->toolset != 2; }
static char *mem_digest_for(const char *q)
{
    (void)q;
    return NULL;
}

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

static void t_json_err(void)
{
    const char *why = NULL;
    CHECK(tc_json_err("{\"a\": 1, \"b\": [1, 2, {\"c\": null}]}", &why) == -1);
    CHECK(tc_json_err("  \"x\"  ", &why) == -1);
    CHECK(tc_json_err("{\"a\": \"line\nbreak\"}", &why) == -1); /* raw newline: json.h accepts it */
    CHECK(tc_json_err("{\"a\": 1,}", &why) == 8 && strstr(why, "trailing comma"));
    CHECK(tc_json_err("[1, 2,]", &why) == 6 && strstr(why, "trailing comma"));
    /* strtod reads these, JSON has no such numbers: the error must point at them, not call the text valid */
    CHECK(tc_json_err("{\"t\": NaN}", &why) == 6 && strstr(why, "not a JSON value"));
    CHECK(tc_json_err("{\"t\": Infinity}", &why) == 6);
    CHECK(tc_json_err("[0x1F]", &why) >= 0);
    CHECK(tc_json_err("[-1.5e3, 0, 12]", &why) == -1);
    CHECK(tc_json_err("{\"text\": \"say \"hi\" now\"}", &why) == 15 && strstr(why, "not escaped"));
    CHECK(tc_json_err("{\"path\": \"a.c\", \"content\": \"abc", &why) == 31 && strstr(why, "cut off"));
    CHECK(tc_json_err("{\"path\": \"a.c\"", &why) == 14 && strstr(why, "missing '}'"));
    CHECK(tc_json_err("{\"pattern\": \"\\d+\"}", &why) == 13 && strstr(why, "invalid escape"));
    CHECK(tc_json_err("{\"all\": True}", &why) == 8 && strstr(why, "Python"));
    CHECK(tc_json_err("{'path': 'a'}", &why) == 1 && strstr(why, "single quotes"));
    CHECK(tc_json_err("{\"a\": 1} extra", &why) == 9 && strstr(why, "extra text"));
    CHECK(tc_json_err("{\"a\" 1}", &why) == 5 && strstr(why, "':'"));
    CHECK(tc_json_err("", &why) == 0 && strstr(why, "cut off"));
    CHECK(tc_json_err("{\"a\": \"x\\", &why) >= 0 && strstr(why, "cut off"));
    CHECK(tc_json_err("{\"a\": \"\\u12G4\"}", &why) >= 0 && strstr(why, "\\u"));
}
static void t_args_fix(void)
{
    char *f;
    J *j;
    f = tc_args_fix("{\"pattern\": \"\\d+\\s*(\\w)\"}");
    j = f ? json_parse_strict(f) : NULL;
    CHECK(j && !strcmp(j_str(j_get(j, "pattern")), "\\d+\\s*(\\w)"));
    j_free(j);
    free(f);
    f = tc_args_fix("{\"a\": \"x\\n\\\"q\\\" \\u00e9\", \"b\": [1, 2,], }");
    j = f ? json_parse_strict(f) : NULL;
    CHECK(j && !strcmp(j_str(j_get(j, "a")), "x\n\"q\" \xC3\xA9") && j_get(j, "b") && j_get(j, "b")->child);
    j_free(j);
    free(f);
    f = tc_args_fix("{\"all\": True, \"x\": None, \"y\": False, \"s\": \"True story\", \"TrueName\": 1}");
    CHECK(f && !strcmp(f, "{\"all\": true, \"x\": null, \"y\": false, \"s\": \"True story\", \"TrueName\": 1}"));
    free(f);
    CHECK(tc_args_fix("{\"a\": 1}") == NULL);                      /* nothing to repair */
    CHECK(tc_args_fix("{\"a\": \"cut off") == NULL);               /* not repaired: meaning unknown */
    CHECK(tc_args_fix("{\"text\": \"say \"hi\" now\"}") == NULL); /* not repaired */
    f = tc_args_fix("{\"a\": \"tail\\");                           /* a backslash at the very end stays */
    CHECK(f == NULL);
}
static void t_names(void)
{
    char b[128];
    const char *names[] = {"read_file", "list_directory", "edit_file", "run_command", "grep", "glob", "write_file", "update_plan", "github__search_issues"};
    int n = (int)(sizeof names / sizeof *names);
    tc_norm_name("functions.Read-File", b, sizeof b);
    CHECK(!strcmp(b, "read_file"));
    tc_norm_name(" `default_api:grep` ", b, sizeof b);
    CHECK(!strcmp(b, "grep"));
    tc_norm_name("github__search_issues", b, sizeof b);
    CHECK(!strcmp(b, "github__search_issues"));
    CHECK(tc_suggest("bash", names, n) == 3);
    CHECK(tc_suggest("str_replace_editor", names, n) == 2);
    CHECK(tc_suggest("Read", names, n) == 0);
    CHECK(tc_suggest("readfile", names, n) == 0);
    CHECK(tc_suggest("gerp", names, n) == 4);
    CHECK(tc_suggest("directory", names, n) == 1);
    CHECK(tc_suggest("TodoWrite", names, n) == 7);
    CHECK(tc_suggest("search_issues", names, n) == 8);
    CHECK(tc_suggest("web_fetch", names, n) == -1);
    CHECK(tc_suggest("ab", names, n) == -1);
    CHECK(tc_lev("kitten", "sitting", 5) == 3);
    CHECK(tc_lev("abc", "abcdefgh", 2) == 3);
}
static void t_from_text(void)
{
    char *calls = NULL;
    size_t keep = 0;
    J *a;
    const char *s1 = "I will read it.\n\n<tool_call>\n{\"name\": \"read_file\", \"arguments\": {\"path\": \"a.c\", \"offset\": 5}}\n</tool_call>\n";
    CHECK(tc_from_text(s1, "t", &calls, &keep) == 1);
    CHECK(keep == strlen("I will read it."));
    a = json_parse(calls);
    CHECK(a && a->child && !strcmp(j_str(j_get(a->child, "id")), "t1"));
    CHECK(a && a->child && !strcmp(j_str(j_get(j_get(a->child, "function"), "name")), "read_file"));
    {
        J *x = a && a->child ? json_parse_strict(j_str(j_get(j_get(a->child, "function"), "arguments"))) : NULL;
        CHECK(x && !strcmp(j_str(j_get(x, "path")), "a.c") && j_num(j_get(x, "offset"), 0) == 5);
        j_free(x);
    }
    j_free(a);
    free(calls);
    { /* Qwen XML style, two calls, a number, a multi-line value, the last closing tag missing */
        const char *s2 = "<tool_call>\n<function=read_file>\n<parameter=path>\nsrc/a.c\n</parameter>\n<parameter=limit>\n40\n</parameter>\n</function>\n</tool_call>\n"
                         "<tool_call>\n<function=write_file>\n<parameter=path>\nb.txt\n</parameter>\n<parameter=content>\nline 1\nline 2\n</parameter>\n</function>\n";
        CHECK(tc_from_text(s2, "c", &calls, &keep) == 2 && keep == 0);
        a = json_parse(calls);
        if (a && a->child && a->child->next)
        {
            J *x = json_parse_strict(j_str(j_get(j_get(a->child, "function"), "arguments")));
            J *y = json_parse_strict(j_str(j_get(j_get(a->child->next, "function"), "arguments")));
            CHECK(x && !strcmp(j_str(j_get(x, "path")), "src/a.c") && j_get(x, "limit") && j_get(x, "limit")->t == J_NUM);
            CHECK(y && !strcmp(j_str(j_get(y, "content")), "line 1\nline 2"));
            CHECK(!strcmp(j_str(j_get(a->child->next, "id")), "c2"));
            j_free(x);
            j_free(y);
        }
        else
            CHECK(0);
        j_free(a);
        free(calls);
    }
    { /* arguments as a JSON string, "parameters" instead of "arguments" */
        const char *s3 = "<tool_call>{\"name\": \"grep\", \"arguments\": \"{\\\"pattern\\\": \\\"x\\\"}\"}</tool_call>";
        const char *s4 = "<tool_call>{\"name\": \"glob\", \"parameters\": {\"pattern\": \"*.c\"}}</tool_call>";
        CHECK(tc_from_text(s3, "c", &calls, &keep) == 1 && strstr(calls, "pattern"));
        free(calls);
        CHECK(tc_from_text(s4, "c", &calls, &keep) == 1 && strstr(calls, "*.c"));
        free(calls);
    }
    /* not calls: text after the block, an example in a code block, a broken block, no name */
    CHECK(tc_from_text("<tool_call>{\"name\": \"grep\", \"arguments\": {}}</tool_call>\nThen I will look.", "c", &calls, &keep) == 0 && !calls);
    CHECK(tc_from_text("Example:\n```\n<tool_call>{\"name\": \"grep\", \"arguments\": {}}</tool_call>\n", "c", &calls, &keep) == 0);
    CHECK(tc_from_text("<tool_call>{\"name\": \"grep\", \"arguments\": {</tool_call>", "c", &calls, &keep) == 0);
    CHECK(tc_from_text("<tool_call>{\"arguments\": {}}</tool_call>", "c", &calls, &keep) == 0);
    CHECK(tc_from_text("No calls here.", "c", &calls, &keep) == 0);
    CHECK(tc_from_text("````\n```\n<tool_call>{\"name\": \"grep\", \"arguments\": {}}</tool_call>", "c", &calls, &keep) == 0); /* ``` does not close ```` */
    { /* an example earlier in the text, a real call at the end */
        const char *s5 = "Format:\n```\n<tool_call>{\"name\":\"x\"}</tool_call>\n```\nNow:\n<tool_call>{\"name\": \"glob\", \"arguments\": {}}</tool_call>";
        CHECK(tc_from_text(s5, "c", &calls, &keep) == 1 && keep == (size_t)(strstr(s5, "\n<tool_call>{\"name\": \"glob") - s5));
        free(calls);
    }
}
/* user -> (assistant calls read_file a.c -> tool result) x n */
static int call(Conv *c, int at, const char *id, const char *name, const char *args, const char *res)
{
    char calls[400];
    int a = node_add(c, at, ROLE_ASSIST), t;
    snprintf(calls, sizeof calls, "[{\"id\":\"%s\",\"type\":\"function\",\"function\":{\"name\":\"%s\",\"arguments\":\"%s\"}}]", id, name, args);
    setstr(&c->n[a].content, "");
    setstr(&c->n[a].tcalls, calls);
    t = node_add(c, a, ROLE_TOOL);
    setstr(&c->n[t].content, res);
    setstr(&c->n[t].tcid, id);
    setstr(&c->n[t].tname, name);
    c->leaf = t;
    return t;
}
static void t_repeat(void)
{
    Conv *c = conv_new();
    int u = node_add(c, c->root, ROLE_USER), t1, t2, t3, t4, t5, u2, t6, m, t7;
    setstr(&c->n[u].content, "Fix it");
    t1 = call(c, u, "a1", "read_file", "{\\\"path\\\":\\\"a.c\\\"}", "line 1");
    CHECK(tool_repeat_count(c, t1) == 1);
    t2 = call(c, t1, "a2", "read_file", "{\\\"path\\\": \\\"a.c\\\"}", "line 1"); /* blanks outside strings do not matter */
    CHECK(tool_repeat_count(c, t2) == 2);
    t3 = call(c, t2, "a3", "read_file", "{\\\"path\\\":\\\"a.c\\\"}", "line 1");
    CHECK(tool_repeat_count(c, t3) == 3);
    { /* the note on the 3rd result does not stop the 4th from counting it */
        SB s = {0};
        sb_puts(&s, c->n[t3].content);
        sb_printf(&s, TOOL_REPEAT_NOTE, 3);
        free(c->n[t3].content);
        c->n[t3].content = s.p;
    }
    t4 = call(c, t3, "a4", "read_file", "{\\\"path\\\":\\\"a.c\\\"}", "line 1");
    CHECK(tool_repeat_count(c, t4) == 4);
    t5 = call(c, t4, "a5", "read_file", "{\\\"path\\\":\\\"a.c\\\"}", "line 1 changed"); /* other result: not a repeat */
    CHECK(tool_repeat_count(c, t5) == 1);
    c->n[t1].elided = 1; /* a stub the model could not read: calling again was right */
    t6 = call(c, t5, "a6", "read_file", "{\\\"path\\\":\\\"a.c\\\"}", "line 1");
    CHECK(tool_repeat_count(c, t6) == 4);
    t6 = call(c, t6, "a7", "read_file", "{\\\"path\\\":\\\"b.c\\\"}", "line 1"); /* other arguments */
    CHECK(tool_repeat_count(c, t6) == 1);
    m = node_add(c, t6, ROLE_USER); /* sent while it worked: the same task */
    setstr(&c->n[m].content, "also b");
    c->n[m].mid = 1;
    t7 = call(c, m, "a8", "read_file", "{\\\"path\\\":\\\"a.c\\\"}", "line 1");
    CHECK(tool_repeat_count(c, t7) == 5);
    u2 = node_add(c, t7, ROLE_USER); /* a new task */
    setstr(&c->n[u2].content, "Next");
    t7 = call(c, u2, "a9", "read_file", "{\\\"path\\\":\\\"a.c\\\"}", "line 1");
    CHECK(tool_repeat_count(c, t7) == 1);
    CHECK(tool_repeat_count(c, u2) == 0);
    conv_free(c);
}

/* MCP servers loaded on demand: which ones (tools_core.h mcp_lazy_plan) */
static void t_lazy_plan(void)
{
    /* the user's servers, measured 2026-12-12: exa, playwright, two llamarunner bridges */
    size_t b[4] = {2562, 21118, 1567, 2176}, b0[4] = {0, 0, 0, 0};
    int f[4] = {-1, -1, -1, -1}, lz[4];
    mcp_lazy_plan(b, f, 4, 0, lz); /* no budget (context unknown): only the large one */
    CHECK(!lz[0] && lz[1] && !lz[2] && !lz[3]);
    mcp_lazy_plan(b, f, 4, 26112 * 35 / 100, lz); /* 26k context: the rest (6305 bytes) fits 9139 */
    CHECK(!lz[0] && lz[1] && !lz[2] && !lz[3]);
    mcp_lazy_plan(b, f, 4, 8192 * 35 / 100, lz); /* 8k context, budget 2867: largest first, never under 2000 bytes */
    CHECK(lz[0] && lz[1] && lz[3] && !lz[2]);
    mcp_lazy_plan(b, f, 4, 100, lz); /* nothing left that may move: stops */
    CHECK(lz[0] && lz[1] && lz[3] && !lz[2]);
    f[1] = 0; /* "onDemand": false */
    f[2] = 1; /* "onDemand": true, small as it is */
    mcp_lazy_plan(b, f, 4, 0, lz);
    CHECK(!lz[0] && !lz[1] && lz[2] && !lz[3]);
    mcp_lazy_plan(b, f, 4, 8192 * 35 / 100, lz); /* a forced-off server is never moved by the budget */
    CHECK(!lz[1] && lz[2] && lz[0] && lz[3]);
    mcp_lazy_plan(b0, f, 4, 0, lz); /* servers not running */
    CHECK(!lz[0] && !lz[1] && !lz[2] && !lz[3]);
    {
        size_t e[2] = {5000, 5000};
        int fe[2] = {-1, -1}, le[2];
        mcp_lazy_plan(e, fe, 2, 6000, le); /* a tie: the first one, always the same */
        CHECK(le[0] && !le[1]);
    }
    CHECK(mcp_query_score("browser_navigate", "Navigate to a URL", "navigate url") == 2);
    CHECK(mcp_query_score("browser_click", "Perform click on a web page", "NAVIGATE to url") == 0); /* "to" counts as a word but is in neither */
    CHECK(mcp_query_score("browser_click", "Click", "click, x") == 1); /* 1-letter words ignored */
    CHECK(mcp_query_score("a", NULL, "") == 0);
}
/* mcp_call arguments against the tool's schema (tools_core.h tc_schema_check) */
static int sc_run(const char *schema, const char *args, char *out, size_t cap, int *fixed)
{
    J *s = json_parse(schema), *a = json_parse(args);
    SB e = {0}, d = {0};
    int bad;
    *fixed = 0;
    bad = tc_schema_check(s, a, &e, fixed);
    j_dump(&d, a);
    snprintf(out, cap, "%s|%s", d.p ? d.p : "", e.p ? e.p : "");
    free(e.p);
    free(d.p);
    j_free(s);
    j_free(a);
    return bad;
}
static void t_schema(void)
{
    const char *S = "{\"type\":\"object\",\"properties\":{\"url\":{\"type\":\"string\"},\"n\":{\"type\":\"integer\"},\"x\":{\"type\":\"number\"},"
                    "\"on\":{\"type\":\"boolean\"},\"tags\":{\"type\":\"array\",\"items\":{\"type\":\"string\"}},\"opt\":{\"type\":\"object\"},"
                    "\"mode\":{\"type\":\"string\",\"enum\":[\"fast\",\"slow\"]},\"may\":{\"type\":[\"string\",\"null\"]}},"
                    "\"required\":[\"url\"],\"additionalProperties\":false}";
    char o[1000];
    int fx;
    CHECK(sc_run(S, "{\"url\":\"a\"}", o, sizeof o, &fx) == 0 && fx == 0);
    CHECK(sc_run(S, "{\"url\":\"a\",\"n\":3,\"x\":1.5,\"on\":true,\"tags\":[\"t\"],\"opt\":{},\"mode\":\"fast\",\"may\":null}", o, sizeof o, &fx) == 0 && fx == 0);
    CHECK(sc_run(S, "{}", o, sizeof o, &fx) == 1 && strstr(o, "\"url\" is missing"));
    CHECK(sc_run(S, "{\"url\":\"a\",\"bogus\":1}", o, sizeof o, &fx) == 1 && strstr(o, "\"bogus\" is not a parameter"));
    /* text that means the right type is converted */
    CHECK(sc_run(S, "{\"url\":\"a\",\"n\":\" 42 \",\"x\":\"-1.5\",\"on\":\"false\",\"tags\":\"[\\\"a\\\",\\\"b\\\"]\",\"opt\":\"{\\\"k\\\":1}\"}", o, sizeof o, &fx) == 0);
    CHECK(fx == 5 && strstr(o, "\"n\":42") && strstr(o, "\"x\":-1.5") && strstr(o, "\"on\":false") && strstr(o, "\"tags\":[\"a\",\"b\"]") &&
          strstr(o, "\"opt\":{\"k\":1}"));
    CHECK(sc_run(S, "{\"url\":7}", o, sizeof o, &fx) == 0 && fx == 1 && strstr(o, "\"url\":\"7\""));
    /* not certain: refused with the reason */
    CHECK(sc_run(S, "{\"url\":\"a\",\"n\":\"4.5\"}", o, sizeof o, &fx) == 1 && strstr(o, "\"n\" must be integer, not a string"));
    CHECK(sc_run(S, "{\"url\":\"a\",\"n\":4.5}", o, sizeof o, &fx) == 1 && strstr(o, "\"n\" must be integer, not a number"));
    CHECK(sc_run(S, "{\"url\":\"a\",\"on\":\"yes\"}", o, sizeof o, &fx) == 1);
    CHECK(sc_run(S, "{\"url\":\"a\",\"x\":\"inf\"}", o, sizeof o, &fx) == 1); /* would be sent as null */
    CHECK(sc_run(S, "{\"url\":\"a\",\"x\":\"NaN\"}", o, sizeof o, &fx) == 1);
    CHECK(sc_run(S, "{\"url\":\"a\",\"n\":\"0x10\"}", o, sizeof o, &fx) == 1);
    CHECK(sc_run(S, "{\"url\":\"a\",\"tags\":\"a,b\"}", o, sizeof o, &fx) == 1 && strstr(o, "must be array, not a string"));
    CHECK(sc_run(S, "{\"url\":\"a\",\"mode\":\"medium\"}", o, sizeof o, &fx) == 1 && strstr(o, "one of: \"fast\", \"slow\""));
    CHECK(sc_run(S, "{\"url\":\"a\",\"may\":5}", o, sizeof o, &fx) == 0 && fx == 1); /* string or null: 5 -> "5" */
    CHECK(sc_run(S, "{\"url\":\"a\",\"may\":[1]}", o, sizeof o, &fx) == 1 && strstr(o, "must be string or null, not an array"));
    CHECK(sc_run(S, "{\"url\":null}", o, sizeof o, &fx) == 1);
    CHECK(sc_run(S, "[1]", o, sizeof o, &fx) == 1 && strstr(o, "one JSON object"));
    CHECK(sc_run(S, "{\"n\":\"x\",\"bogus\":1}", o, sizeof o, &fx) == 3); /* every problem at once */
    /* schemas that say little: nothing to refuse */
    CHECK(sc_run("{\"type\":\"object\"}", "{\"any\":1}", o, sizeof o, &fx) == 0);
    CHECK(sc_run("{\"type\":\"object\",\"properties\":{\"a\":{\"type\":\"string\"}}}", "{\"b\":1}", o, sizeof o, &fx) == 0); /* extra allowed */
    CHECK(sc_run("{\"type\":\"object\",\"properties\":{\"a\":{}}}", "{\"a\":[1,{}]}", o, sizeof o, &fx) == 0);
    CHECK(sc_run("not json", "{\"a\":1}", o, sizeof o, &fx) == 0);
}

static void t_drop_cut(void)
{ /* finish_reason "length": complete calls stay, the cut one (and one cut right after its name) is removed */
    TcSet t;
    char *b;
    memset(&t, 0, sizeof t);
    t.n = 4;
    t.a[0].used = t.a[1].used = t.a[2].used = t.a[3].used = 1;
    strcpy(t.a[0].name, "read_file");
    sb_puts(&t.a[0].args, "{\"path\": \"a.txt\"}");
    strcpy(t.a[1].name, "grep");
    sb_puts(&t.a[1].args, "{\"pattern\": \"\\d+\"}"); /* repairable escape: complete */
    strcpy(t.a[2].name, "write_file");
    sb_puts(&t.a[2].args, "{\"path\": \"big.txt\", \"content\": \"line 1\\nline");
    strcpy(t.a[3].name, "get_datetime"); /* name only: cut before its arguments */
    CHECK(tcs_drop_cut(&t) == 2);
    b = tcs_build(&t);
    CHECK(b && strstr(b, "read_file") && strstr(b, "grep") && !strstr(b, "write_file") && !strstr(b, "get_datetime"));
    free(b);
    tcs_reset(&t);
    { /* \u at the very end: no read past the terminator */
        char *f = tc_args_fix("{\"a\": \"\\u1");
        CHECK(f == NULL || f != NULL);
        free(f);
    }
}
static void t_streamed_calls(void)
{
    TcSet t = {0};
    J *d1 = json_parse("[{\"index\":0,\"id\":\"call-a\",\"function\":{\"name\":\"read_file\",\"arguments\":\"{\\\"path\\\":\"}},"
                       "{\"index\":1,\"id\":\"call-b\",\"function\":{\"name\":\"grep\",\"arguments\":\"{\\\"pattern\\\":\"}}]");
    J *d2 = json_parse("[{\"index\":1,\"function\":{\"arguments\":\"\\\"needle\\\"}\"}},"
                       "{\"index\":0,\"function\":{\"arguments\":\"\\\"src/a.c\\\"}\"}}]");
    char *b;
    J *calls;
    CHECK(d1 && d2);
    tcs_delta(&t, d1);
    tcs_delta(&t, d2);
    b = tcs_build(&t);
    calls = b ? json_parse_strict(b) : NULL;
    CHECK(calls && calls->t == J_ARR && calls->child && calls->child->next && !calls->child->next->next);
    if (calls && calls->child && calls->child->next && !calls->child->next->next)
    {
        J *a = calls->child, *c = a->next;
        J *af = j_get(a, "function"), *cf = j_get(c, "function");
        const char *aid = j_str(j_get(a, "id")), *aname = j_str(j_get(af, "name")), *aargs = j_str(j_get(af, "arguments"));
        const char *cid = j_str(j_get(c, "id")), *cname = j_str(j_get(cf, "name")), *cargs = j_str(j_get(cf, "arguments"));
        J *aa = aargs ? json_parse_strict(aargs) : NULL, *ca = cargs ? json_parse_strict(cargs) : NULL;
        CHECK(aid && aname && !strcmp(aid, "call-a") && !strcmp(aname, "read_file"));
        CHECK(aa && !strcmp(j_str(j_get(aa, "path")), "src/a.c"));
        CHECK(cid && cname && !strcmp(cid, "call-b") && !strcmp(cname, "grep"));
        CHECK(ca && !strcmp(j_str(j_get(ca, "pattern")), "needle"));
        j_free(aa);
        j_free(ca);
    }
    else
        CHECK(0);
    free(b);
    j_free(calls);
    j_free(d1);
    j_free(d2);
    tcs_reset(&t);
}
static void t_numbers(void)
{ /* numbers keep their value through j_dump (MCP arguments are re-serialised) */
    J *j = json_parse_strict("{\"price\": 12345.67, \"lat\": 47.4979123, \"t\": 1734012345.5, \"n\": 0.1, \"i\": 42, \"big\": 12345678901234567890}");
    SB o = {0};
    j_dump(&o, j);
    CHECK(strstr(sbs(&o), "12345.67") && strstr(sbs(&o), "47.4979123") && strstr(sbs(&o), "1734012345.5") && strstr(sbs(&o), ":0.1") &&
          strstr(sbs(&o), ":42"));
    {
        J *k = json_parse_strict(sbs(&o));
        CHECK(k && j_num(j_get(k, "big"), 0) == j_num(j_get(j, "big"), 1));
        j_free(k);
    }
    free(o.p);
    j_free(j);
}
static void t_cmd_multiline(void)
{ /* cmd.exe /c runs only the first line of a command */
    CHECK(!tc_cmd_multiline("dir /b"));
    CHECK(!tc_cmd_multiline("python test.py\n"));
    CHECK(!tc_cmd_multiline("git status\r\n  \n"));
    CHECK(!tc_cmd_multiline(NULL));
    CHECK(tc_cmd_multiline("python -c \"\nimport os\nprint(os.getcwd())\""));
    CHECK(tc_cmd_multiline("cd src\r\nbuild.bat"));
}
static void t_cmd_unix(void)
{ /* bash / Linux commands are refused; cmd.exe and PowerShell commands are not */
    char b[1200];
    CHECK(!tc_cmd_bash("dir /b && type a.txt 2>&1", b, sizeof b) && !b[0]);
    { /* read_file cut to fit keeps where to go on */
        SB o = {0};
        const char *r1 = "l10\nl11\nl12\nl13\n[showing lines 10-13 of 99; use offset/limit to read further]";
        CHECK(tool_cap_read(&o, r1, strlen(r1), 10) && strstr(o.p, "l10\nl11\n[output cut") == o.p &&
              strstr(o.p, "lines 10-11 of 99 shown; continue with offset=12"));
        free(o.p);
        o.p = NULL;
        o.n = o.cap = 0;
        r1 = "a\nb\nc\nd\ne";
        CHECK(tool_cap_read(&o, r1, strlen(r1), 5) && strstr(o.p, "lines 1-2 of 5 shown; continue with offset=3"));
        free(o.p);
        o.p = NULL;
        o.n = o.cap = 0;
        r1 = "averyveryverylongline\nb\n";
        CHECK(!tool_cap_read(&o, r1, strlen(r1), 10) && !o.p); /* one long line: the plain cut */
    }
    CHECK(!tc_cmd_bash("python -m unittest discover -s tests 2>&1 | findstr FAIL", b, sizeof b));
    CHECK(!tc_cmd_bash("cd /d src && build.bat", b, sizeof b));
    CHECK(!tc_cmd_bash("set PATH=C:\\tools;%PATH% && build.bat", b, sizeof b) && !b[0]); /* ';' inside a list */
    CHECK(tc_cmd_bash("cd src; dir", b, sizeof b) && strstr(b, "cmd1 && cmd2"));
    CHECK(!tc_cmd_bash("git rm old.c && git status", b, sizeof b));
    CHECK(!tc_cmd_bash("powershell -NoProfile -Command \"Remove-Item x; ls\"", b, sizeof b));
    CHECK(!tc_cmd_bash("python -c \"import os; print(os.listdir('.'))\"", b, sizeof b));
    CHECK(!tc_cmd_bash("curl -s http://host/tmp/x", b, sizeof b));
    CHECK(!tc_cmd_bash("find \"TODO\" src\\a.c", b, sizeof b));
    CHECK(!tc_cmd_bash(NULL, b, sizeof b));
    CHECK(tc_cmd_bash("rm -rf tmp && ls", b, sizeof b) && strstr(b, "rm -> del <file> / rmdir /s /q <folder>; ls -> dir"));
    CHECK(!strncmp(b, "Error: run_command runs Windows cmd.exe, not bash: Linux commands are refused. Nothing was run. Replace rm", 105));
    CHECK(tc_cmd_bash("git status --short 2>&1 | head -20", b, sizeof b) && strstr(b, "head -> findstr /n"));
    CHECK(tc_cmd_bash("python a.py ship TAPE 5; echo done", b, sizeof b) && strstr(b, "cmd1 && cmd2") && !strstr(b, "Replace;"));
    CHECK(tc_cmd_bash("mkdir -p a/b && cd a", b, sizeof b) && strstr(b, "mkdir -p -> mkdir"));
    CHECK(tc_cmd_bash("python cli.py --file /tmp/demo.csv list", b, sizeof b) && strstr(b, "/tmp -> a folder"));
    CHECK(tc_cmd_bash("python x.py && echo \"exit: $?\"", b, sizeof b) && strstr(b, "%ERRORLEVEL%"));
    CHECK(tc_cmd_bash("del x 2>/dev/null", b, sizeof b) && strstr(b, "/dev/null -> nul"));
    CHECK(tc_cmd_bash("(cat a.txt)", b, sizeof b) && strstr(b, "cat -> type"));
    CHECK(tc_cmd_bash("find . -name \"*.py\"", b, sizeof b) && strstr(b, "dir /s /b"));
    CHECK(tc_cmd_bash("bash -c \"make test\"", b, sizeof b) && strstr(b, "bash -> cmd.exe or PowerShell"));
}
static void t_slash_note(void)
{ /* "/tmp/x" for a file tool means <root>\tmp\x */
    char b[480];
    J *a = json_parse("{\"path\":\"/tmp/circ/a.py\",\"content\":\"x\"}");
    CHECK(tc_slash_note(a, b, sizeof b) && strstr(b, "\"/tmp/circ/a.py\" is tmp/circ/a.py inside it"));
    j_free(a);
    a = json_parse("{\"from\":\"src/a.c\",\"to\":[\"src/b.c\",\"/out/c.c\"]}");
    CHECK(tc_slash_note(a, b, sizeof b) && strstr(b, "out/c.c inside"));
    j_free(a);
    a = json_parse("{\"path\":\"src/a.c\",\"pattern\":\"/x/\"}");
    CHECK(!tc_slash_note(a, b, sizeof b) && !b[0]);
    j_free(a);
    a = json_parse("{\"path\":\"/\"}");
    CHECK(!tc_slash_note(a, b, sizeof b));
    j_free(a);
    a = json_parse("{\"path\":\"//server/share\"}");
    CHECK(!tc_slash_note(a, b, sizeof b));
    j_free(a);
}
/* names models use for a sub-agent reach the agent tool; the old tool name too */
static void t_alias_agent(void)
{
    static const char *const n[] = {"task", "research", "dispatch_agent", "subagent", "sub_agent", "delegate", NULL};
    for (int i = 0; n[i]; i++)
        CHECK(tc_alias(n[i]) && !strcmp(tc_alias(n[i]), "agent"));
    CHECK(tc_alias("agent") == NULL);
}

/* "/agent kind task": the kind word, research by default, the user's skill "agent" first, no task = -1 */
static void t_agent_cmd(void)
{
    char k[16];
    const char *task;
    SB o = {0};
    J *a, *f, *args;
    CHECK(agent_cmd_parse("/agent review the change in a.c", 0, k, sizeof k, &task) == 1 && !strcmp(k, "review") &&
          !strcmp(task, "the change in a.c"));
    CHECK(agent_cmd_parse("/Agent CHECK  build.bat", 0, k, sizeof k, &task) == 1 && !strcmp(k, "check") && !strcmp(task, "build.bat"));
    CHECK(agent_cmd_parse("/agent where is the parser?", 0, k, sizeof k, &task) == 1 && !strcmp(k, "research") &&
          !strcmp(task, "where is the parser?"));
    CHECK(agent_cmd_parse("/agent\nresearch\nhow it works", 0, k, sizeof k, &task) == 1 && !strcmp(k, "research") &&
          !strcmp(task, "how it works"));
    CHECK(agent_cmd_parse("/agent where is it", 1, k, sizeof k, &task) == 0 && task == NULL); /* the user's skill */
    CHECK(agent_cmd_parse("/agent research where is it", 1, k, sizeof k, &task) == 1 && !strcmp(task, "where is it"));
    CHECK(agent_cmd_parse("/agent", 0, k, sizeof k, &task) == -1 && task == NULL);
    CHECK(agent_cmd_parse("/agent review   ", 0, k, sizeof k, &task) == -1);
    CHECK(agent_cmd_parse("/agent", 1, k, sizeof k, &task) == 0); /* the skill, which needs no text */
    CHECK(agent_cmd_parse("/agents list", 0, k, sizeof k, &task) == 0);
    CHECK(agent_cmd_parse("/age", 0, k, sizeof k, &task) == 0);
    CHECK(agent_cmd_parse("agent review x", 0, k, sizeof k, &task) == 0);
    CHECK(agent_cmd_parse("/agent reviewer x", 0, k, sizeof k, &task) == 1 && !strcmp(k, "research") && !strcmp(task, "reviewer x"));
    CHECK(agent_cmd_parse(NULL, 0, k, sizeof k, &task) == 0);
    agent_cmd_calls(&o, "call_user_1", "check", "run \"t.bat\"\nthen\\report");
    a = json_parse(o.p);
    CHECK(a && a->t == J_ARR && a->child && !a->child->next);
    f = a ? j_get(a->child, "function") : NULL;
    CHECK(f && !strcmp(j_str(j_get(f, "name")), "agent") && !strcmp(j_str(j_get(a->child, "id")), "call_user_1"));
    args = f ? json_parse(j_str(j_get(f, "arguments"))) : NULL;
    CHECK(args && !strcmp(j_str(j_get(args, "kind")), "check") && !strcmp(j_str(j_get(args, "task")), "run \"t.bat\"\nthen\\report"));
    CHECK(tc_count(o.p) == 1);
    j_free(args);
    j_free(a);
    free(o.p);
}

/* the "/" popup: the kind word being typed after "/agent " */
static void t_agent_kindword(void)
{
    char p[16];
    size_t e = 0;
    CHECK(agent_cmd_kindword("/agent ", 7, p, sizeof p, &e) == 1 && !*p && e == 7);
    CHECK(agent_cmd_kindword("/agent re", 9, p, sizeof p, &e) == 1 && !strcmp(p, "re") && e == 9);
    CHECK(agent_cmd_kindword("/Agent  Rev a.c", 9, p, sizeof p, &e) == 1 && !strcmp(p, "Rev") && e == 11);
    CHECK(agent_cmd_kindword("/agent review a.c", 16, p, sizeof p, &e) == 0); /* the caret is in the task */
    CHECK(agent_cmd_kindword("/agent", 6, p, sizeof p, &e) == 0);
    CHECK(agent_cmd_kindword("/agent re", 3, p, sizeof p, &e) == 0); /* in the first word */
    CHECK(agent_cmd_kindword("/agents re", 10, p, sizeof p, &e) == 0);
    CHECK(agent_cmd_kindword("/agent src/a.c", 10, p, sizeof p, &e) == 0); /* a path */
    CHECK(agent_cmd_kindword("/agent averyveryverylongword", 28, p, sizeof p, &e) == 0);
    CHECK(agent_cmd_kindword("", 0, p, sizeof p, &e) == 0);
}

/* self-check (setting critique, tools_core.h crit_*) */
static int t_node(Conv *c, int parent, int role, const char *content, const char *tcalls, const char *tcid)
{
    int i = c->cnt++;
    Node *n = &c->n[i];
    memset(n, 0, sizeof *n);
    n->parent = parent;
    n->role = role;
    n->content = xstrdup(content);
    n->reasoning = xstrdup("");
    n->tcalls = tcalls ? xstrdup(tcalls) : NULL;
    n->tcid = tcid ? xstrdup(tcid) : NULL;
    return i;
}
static void t_crit(void)
{
    Conv c;
    Node nodes[16];
    SB o = {0}, calls = {0};
    int r, u, a1, t1, d, t2, v;
    memset(&c, 0, sizeof c);
    c.n = nodes;
    r = t_node(&c, -1, ROLE_ROOT, "", NULL, NULL);
    c.root = r;
    CHECK(crit_id("call_crit_18f") && !crit_id("call_user_1") && !crit_id(NULL));
    agent_cmd_calls(&calls, "call_crit_1a", "critique", "task");
    CHECK(crit_call_in(calls.p) && !crit_call_in("[{\"id\":\"call_user_1\"}]") && !crit_call_in(NULL));
    CHECK(!strcmp(crit_answer("<think>plan</think>\n\n The answer"), "The answer"));
    CHECK(!strcmp(crit_answer("<think>still thinking"), ""));
    CHECK(!strcmp(crit_answer("\n plain"), "plain"));
    CHECK(reply_think_only("", "We need to output the tool call."));
    CHECK(reply_think_only(" \n", "thinking"));
    CHECK(reply_think_only("<think>still thinking", ""));
    CHECK(reply_think_only("<think>done</think>\n", NULL));
    CHECK(!reply_think_only("The answer", "thinking"));
    CHECK(!reply_think_only("<think>x</think>The answer", ""));
    CHECK(!reply_think_only("", "")); /* nothing at all: an empty reply, not this case */
    CHECK(!reply_think_only(NULL, NULL));
    CHECK(crit_nochange("Checked: no changes."));
    CHECK(crit_nochange("**checked: No changes**"));
    CHECK(crit_nochange("<think>x</think>Checked: no changes."));
    CHECK(!crit_nochange("Checked: two changes."));
    CHECK(!crit_nochange("The corrected answer: 42"));
    CHECK(!crit_nochange(""));
    /* the verdict: OK with no problems ends the turn without a revision request */
    CHECK(crit_verdict_ok("Agent report (critique sub-agent, 0 tool rounds, 0 calls).\n\n## Verdict\nOK\n## Problems\nnone"));
    CHECK(crit_verdict_ok("## Verdict\n**OK**\n\n## Problems\n- None.\n"));
    CHECK(crit_verdict_ok("## Verdict\nOK - the count is right.\n"));        /* no Problems section */
    CHECK(crit_verdict_ok("## Verdict\nok\n## Problems\nNo problems found."));
    CHECK(!crit_verdict_ok("## Verdict\nPROBLEMS\n## Problems\n1. 0 is wrong: 93 lines match."));
    CHECK(!crit_verdict_ok("## Verdict\nOK\n## Problems\n1. The total is 93, not 91.")); /* contradicts itself: revise */
    CHECK(!crit_verdict_ok("## Verdict\nOKAY\n"));
    CHECK(!crit_verdict_ok("no verdict at all"));
    CHECK(!crit_verdict_ok(NULL));
    CHECK(crit_verdict_ok("## Command results (copied from the output by llamac)\n- x\n  ## Verdict PROBLEMS\n## Report\n## Verdict\nOK\n## Problems\nnone"));
    /* user -> assistant(read_file) -> tool -> draft(self-check call) -> its result -> revision */
    u = t_node(&c, r, ROLE_USER, "What is 6*7? See a.txt", NULL, NULL);
    a1 = t_node(&c, u, ROLE_ASSIST, "", "[{\"id\":\"c1\",\"type\":\"function\",\"function\":{\"name\":\"read_file\",\"arguments\":\"{\\\"path\\\":\\\"a.txt\\\"}\"}}]", NULL);
    t1 = t_node(&c, a1, ROLE_TOOL, "six times seven", NULL, "c1");
    d = t_node(&c, t1, ROLE_ASSIST, "<think>hm</think>It is 41.", NULL, NULL);
    CHECK(crit_turn_user(&c, d) == u);
    CHECK(!crit_in_turn(&c, d)); /* not checked yet */
    crit_task(&o, &c, d, 4000, 0);
    CHECK(strstr(o.p, CQ_TASK_USER "What is 6*7? See a.txt") != NULL);
    CHECK(strstr(o.p, CQ_TASK_STEPS "read_file(a.txt)") != NULL);
    CHECK(strstr(o.p, CQ_TASK_ANSWER "It is 41.") != NULL);
    CHECK(!strstr(o.p, "<think>"));
    free(o.p);
    memset(&o, 0, sizeof o);
    c.n[d].tcalls = xstrdup(calls.p);
    t2 = t_node(&c, d, ROLE_TOOL, "report", NULL, "call_crit_1a");
    v = t_node(&c, t2, ROLE_ASSIST, "It is 42.", NULL, NULL);
    CHECK(crit_in_turn(&c, v)); /* the revision is never checked again */
    CHECK(crit_in_turn(&c, d));
    {
        int u2 = t_node(&c, v, ROLE_USER, "and 7*7?", NULL, NULL), a3 = t_node(&c, u2, ROLE_ASSIST, "49", NULL, NULL);
        CHECK(!crit_in_turn(&c, a3)); /* a new message: checked again */
        c.n[u2].mid = 1; /* sent mid-task: still the same turn */
        CHECK(crit_in_turn(&c, a3));
        CHECK(crit_turn_user(&c, a3) == u);
        c.n[u2].mid = 0;
        c.n[u2].loop = 1; /* a LlamaC Loop "continue" nudge: also the same turn */
        CHECK(crit_in_turn(&c, a3));
        CHECK(crit_turn_user(&c, a3) == u);
    }
    { /* a Loop session that starts with the Loop's own message: that one stands for the user's */
        int s = t_node(&c, r, ROLE_USER, "Continue the task.", NULL, NULL), a4 = t_node(&c, s, ROLE_ASSIST, "Done.", NULL, NULL);
        c.n[s].loop = 1;
        CHECK(crit_turn_user(&c, a4) == s);
        CHECK(!crit_in_turn(&c, a4));
    }
    /* a long answer is cut to the budget, UTF-8 safe */
    {
        char big[3001];
        memset(big, 'x', 3000);
        big[3000] = 0;
        free(c.n[d].content);
        c.n[d].content = xstrdup(big);
        crit_task(&o, &c, d, 600, 0);
        CHECK(o.n < 2600 && strstr(o.p, "more characters cut]") != NULL);
        free(o.p);
    }
    { /* a call without "arguments", and one with an object (an imported chat): listed by name, no crash */
        memset(&o, 0, sizeof o);
        free(c.n[a1].tcalls);
        c.n[a1].tcalls = xstrdup("[{\"id\":\"c1\",\"type\":\"function\",\"function\":{\"name\":\"get_datetime\"}},"
                                 "{\"id\":\"c2\",\"type\":\"function\",\"function\":{\"name\":\"grep\",\"arguments\":{\"pattern\":\"x\"}}}]");
        crit_task(&o, &c, d, 4000, 0);
        CHECK(strstr(o.p, CQ_TASK_STEPS "get_datetime, grep") != NULL);
        free(o.p);
    }
    { /* built-in tools: "true" / "401" where the schema asks for a boolean / number become that; nothing else */
        J *sch = json_parse("{\"type\":\"object\",\"properties\":{\"append\":{\"type\":\"boolean\"},\"offset\":{\"type\":\"integer\"},"
                            "\"path\":{\"type\":\"string\"},\"either\":{\"type\":[\"string\",\"number\"]},\"half\":{\"type\":\"integer\"}}}");
        J *ar = json_parse("{\"append\":\"true\",\"offset\":\"401\",\"path\":\"12\",\"either\":\"7\",\"half\":\"1.5\",\"other\":\"3\"}");
        CHECK(tc_coerce_scalars(sch, ar) == 2);
        CHECK(j_get(ar, "append")->t == J_BOOL && j_get(ar, "append")->num == 1);
        CHECK(j_get(ar, "offset")->t == J_NUM && j_get(ar, "offset")->num == 401);
        CHECK(j_get(ar, "path")->t == J_STR && j_get(ar, "either")->t == J_STR); /* text allowed: kept */
        CHECK(j_get(ar, "half")->t == J_STR && j_get(ar, "other")->t == J_STR); /* not an integer / not in the schema */
        CHECK(tc_coerce_scalars(NULL, ar) == 0 && tc_coerce_scalars(sch, NULL) == 0);
        j_free(sch);
        j_free(ar);
    }
    { /* a result over the cap keeps its CQ_TAIL: the report is cut, not the instruction after it */
        SB big = {0};
        char *res;
        for (int i = 0; i < 600; i++)
            sb_puts(&big, "## Problems line ");
        sb_puts(&big, "\n\n---\n" CQ_TAIL);
        res = crit_cap(big.p, 4000);
        CHECK(strlen(res) <= 4000);
        CHECK(strlen(res) >= sizeof CQ_TAIL && !strcmp(res + strlen(res) - (sizeof CQ_TAIL - 1), CQ_TAIL));
        CHECK(strstr(res, CQ_CUT_NOTE) != NULL);
        free(res);
        memset(&big, 0, sizeof big);
        for (int i = 0; i < 600; i++)
            sb_puts(&big, "## Problems line ");
        sb_puts(&big, "\n\n---\n" CR_TAIL); /* a code review's */
        res = crit_cap(big.p, 4000);
        CHECK(strlen(res) <= 4000);
        CHECK(strlen(res) >= sizeof CR_TAIL && !strcmp(res + strlen(res) - (sizeof CR_TAIL - 1), CR_TAIL));
        free(res);
        res = crit_cap(xstrdup("short report"), 4000); /* under the cap: as it was */
        CHECK(!strcmp(res, "short report"));
        free(res);
    }
    free(calls.p);
    for (int i = 0; i < c.cnt; i++)
    {
        free(c.n[i].content);
        free(c.n[i].reasoning);
        free(c.n[i].tcalls);
        free(c.n[i].tcid);
    }
}

/* the self-check of a turn that changed files (tools_core.h crit_code, crit_changes): only this turn's diffs, oldest
   first, each file listed once, a deleted file without its content, a small budget shared between the changes */
static void t_crit_code(void)
{
    Conv c;
    Node nodes[24];
    SB o = {0};
    int r, u, a0, t0, d0, u2, a1, t1, t2, t3, t4, d, *ids, k;
    const char *p, *q;
    memset(&c, 0, sizeof c);
    c.n = nodes;
    r = t_node(&c, -1, ROLE_ROOT, "", NULL, NULL);
    c.root = r;
    u = t_node(&c, r, ROLE_USER, "first", NULL, NULL);
    a0 = t_node(&c, u, ROLE_ASSIST, "", "[]", NULL);
    t0 = t_node(&c, a0, ROLE_TOOL, "ok", NULL, "c0");
    c.n[t0].diff = xstrdup("old.c\n+1 -0 \n@@ -1,0 +1,1 @@\n+earlier turn\n");
    d0 = t_node(&c, t0, ROLE_ASSIST, "done", NULL, NULL);
    CHECK(crit_code(&c, d0));
    u2 = t_node(&c, d0, ROLE_USER, "fix a.c", NULL, NULL);
    a1 = t_node(&c, u2, ROLE_ASSIST, "", "[]", NULL);
    CHECK(!crit_code(&c, a1)); /* the earlier turn's change does not count */
    t1 = t_node(&c, a1, ROLE_TOOL, "ok", NULL, "c1");
    CHECK(!crit_code(&c, t1)); /* a tool result without a diff */
    c.n[t1].diff = xstrdup("src/a.c\n+1 -1 \n@@ -1,1 +1,1 @@\n-one\n+two\n");
    t2 = t_node(&c, t1, ROLE_TOOL, "ok", NULL, "c2");
    c.n[t2].diff = xstrdup("new.c\n+1 -0 n\n@@ -0,0 +1,1 @@\n+int x;\n");
    t3 = t_node(&c, t2, ROLE_TOOL, "ok", NULL, "c3");
    c.n[t3].diff = xstrdup("gone.txt\n+0 -1 d\n@@ -1,1 +0,0 @@\n-secret line\n");
    t4 = t_node(&c, t3, ROLE_TOOL, "ok", NULL, "c4");
    c.n[t4].diff = xstrdup("SRC/a.c\n+1 -1 t\n@@ -1,1 +1,1 @@\n-two\n+three\n");
    d = t_node(&c, t4, ROLE_ASSIST, "Fixed.", NULL, NULL);
    CHECK(crit_code(&c, d));
    k = crit_diffs(&c, u2, d, &ids);
    CHECK(k == 4 && ids[0] == t1 && ids[3] == t4);
    free(ids);
    crit_task(&o, &c, d, 8000, 1);
    CHECK(strstr(o.p, CR_TASK_FILES "- src/a.c\n- new.c (new)\n- gone.txt (deleted)\n" CR_TASK_DIFFS) != NULL);
    p = strstr(o.p, "### src/a.c\n@@ -1,1 +1,1 @@\n-one\n+two\n");
    q = strstr(o.p, "### SRC/a.c\n@@ -1,1 +1,1 @@\n-two\n+three\n[this change is longer");
    CHECK(p && q && p < q);
    CHECK(strstr(o.p, "### gone.txt (deleted)\n") && !strstr(o.p, "secret line"));
    CHECK(!strstr(o.p, "earlier turn") && !strstr(o.p, "more change(s)"));
    CHECK(strstr(o.p, CQ_TASK_ANSWER "Fixed.") != NULL);
    free(o.p);
    memset(&o, 0, sizeof o);
    crit_task(&o, &c, d, 8000, 0); /* the plain self-check: as before */
    CHECK(!strstr(o.p, CR_TASK_FILES) && !strstr(o.p, "+two"));
    free(o.p);
    memset(&o, 0, sizeof o);
    { /* one big change does not push the others out; a tiny budget says how many are missing */
        char *big = (char *)malloc(20001);
        SB b = {0};
        memset(big, 'y', 20000);
        big[20000] = 0;
        sb_puts(&b, "src/a.c\n+1 -0 \n@@ -1,0 +1,1 @@\n+");
        sb_puts(&b, big);
        free(big);
        free(c.n[t1].diff);
        c.n[t1].diff = b.p;
        crit_task(&o, &c, d, 8000, 1);
        CHECK(o.n < 9000 && strstr(o.p, "+int x;") && strstr(o.p, "+three") && strstr(o.p, "more characters cut]"));
        free(o.p);
        memset(&o, 0, sizeof o);
        crit_task(&o, &c, d, 900, 1);
        CHECK(strstr(o.p, "[2 more change(s) not shown here") != NULL && strstr(o.p, "- new.c (new)") != NULL);
        free(o.p);
    }
    /* created and deleted in the same turn */
    free(c.n[t4].diff);
    c.n[t4].diff = xstrdup("new.c\n+0 -1 d\n@@ -1,1 +0,0 @@\n-int x;\n");
    memset(&o, 0, sizeof o);
    crit_task(&o, &c, d, 8000, 1);
    CHECK(strstr(o.p, "- new.c (created, then deleted)\n") != NULL);
    free(o.p);
    for (int i = 0; i < c.cnt; i++)
    {
        free(c.n[i].content);
        free(c.n[i].reasoning);
        free(c.n[i].tcalls);
        free(c.n[i].tcid);
        free(c.n[i].diff);
    }
}

/* imported MCP schemas lose "$schema" and generated titles, keep titles that say more (tools_core.h) */
static void t_mcp_schema_clean(void)
{
    J *sc = json_parse("{\"$schema\":\"http://json-schema.org/draft-07/schema#\",\"title\":\"browser_clickArguments\",\"type\":\"object\","
                       "\"properties\":{\"query_text\":{\"title\":\"Query Text\",\"type\":\"string\"},"
                       "\"ref\":{\"title\":\"Element reference from the snapshot\",\"type\":\"string\"},"
                       "\"tags\":{\"type\":\"array\",\"items\":{\"type\":\"object\",\"properties\":{\"name\":{\"title\":\"Name\",\"type\":\"string\"}}}}},"
                       "\"required\":[\"ref\"],\"additionalProperties\":false}");
    SB o = {0};
    CHECK(sc != NULL);
    mcp_schema_clean(sc, "browser_click", 1);
    j_dump(&o, sc);
    CHECK(!strstr(sbs(&o), "$schema"));
    CHECK(!strstr(sbs(&o), "browser_clickArguments"));
    CHECK(!strstr(sbs(&o), "Query Text"));
    CHECK(!strstr(sbs(&o), "\"Name\""));
    CHECK(strstr(sbs(&o), "Element reference from the snapshot") != NULL); /* says more than "ref": kept */
    CHECK(strstr(sbs(&o), "\"additionalProperties\":false") != NULL);
    CHECK(strstr(sbs(&o), "\"required\":[\"ref\"]") != NULL);
    free(o.p);
    j_free(sc);
    CHECK(mcp_name_norm_eq("Search Query", "search_query", NULL));
    CHECK(!mcp_name_norm_eq("Search", "search_query", NULL));
    CHECK(!mcp_name_norm_eq("Search Query X", "search_query", NULL));
    CHECK(mcp_name_norm_eq("webSearchArgs", "web_search", "Args"));
    CHECK(!mcp_name_norm_eq("web_search", "web_search", "Args")); /* with a suffix the suffix must be there */
    /* non-ASCII: compared exactly, never skipped (all-Cyrillic names once compared as two empty strings) */
    CHECK(!mcp_name_norm_eq("\xD0\x9D\xD0\xB0\xD0\xB7\xD0\xB2\xD0\xB0\xD0\xBD\xD0\xB8\xD0\xB5", "\xD0\xBF\xD1\x80", NULL));
    CHECK(mcp_name_norm_eq("\xC3\xA1r", "\xC3\xA1r", NULL));
    CHECK(!mcp_name_norm_eq("--", "_", NULL)); /* nothing to compare: not the same */
    sc = json_parse("{\"type\":\"object\",\"properties\":{\"addr\":{\"anyOf\":[{\"$ref\":\"#/$defs/Address\"},{\"type\":\"null\"}],\"title\":\"Addr\"},"
                    "\"meta\":{\"type\":\"object\",\"additionalProperties\":{\"type\":\"object\",\"properties\":{\"k\":{\"title\":\"K\",\"type\":\"string\"}}}}},"
                    "\"$defs\":{\"Address\":{\"title\":\"Address\",\"type\":\"object\",\"properties\":{\"street_name\":{\"title\":\"Street Name\",\"type\":\"string\"}}},"
                    "\"Other\":{\"title\":\"A different label\",\"type\":\"string\"}}}");
    CHECK(sc != NULL);
    mcp_schema_clean(sc, "save", 1);
    memset(&o, 0, sizeof o);
    j_dump(&o, sc);
    CHECK(!strstr(sbs(&o), "\"Addr\""));
    CHECK(!strstr(sbs(&o), "\"title\":\"Address\""));
    CHECK(!strstr(sbs(&o), "Street Name"));
    CHECK(!strstr(sbs(&o), "\"K\""));
    CHECK(strstr(sbs(&o), "A different label") != NULL);
    CHECK(strstr(sbs(&o), "\"$ref\":\"#/$defs/Address\"") != NULL);
    free(o.p);
    j_free(sc);
}

/* the working rules: no line names a tool that is not in the set, and the lines fit what the set can do */
static void t_work_rules(void)
{
    static const char *const names[] = {"list_directory", "read_file", "search_files", "grep", "glob", "find_symbol", "summarize_file",
                                        "edit_file", "multi_edit", "write_file", "copy_lines", "compare_lines", "run_command",
                                        "update_plan", "ask_user", "agent"};
    enum { N = sizeof names / sizeof *names };
    int bad = 0;
    char *t;
    for (unsigned m = 0; m < 1u << N; m++)
    { /* every combination of tools */
        SB l = {0}, o = {0};
        int write = (m >> 7 & 15) != 0;
        sb_putc(&l, '|');
        for (int i = 0; i < N; i++)
            if (m >> i & 1)
                sb_puts(&l, names[i]), sb_putc(&l, '|');
        work_rules(&o, l.p, "");
        for (int i = 0; i < N; i++)
            if (!(m >> i & 1) && strstr(o.p, names[i]))
                bad++;
        if (!strstr(o.p, "# How to work") || (strstr(o.p, "After changing files") != NULL) != write ||
            (strstr(o.p, "change no files") != NULL) != write || strchr(o.p, '%'))
            bad++;
        free(l.p);
        free(o.p);
    }
    CHECK(bad == 0);
#define RULES(l, v) (memset(&s, 0, sizeof s), work_rules(&s, l, v), t = s.p)
    {
        SB s;
        RULES("|read_file|grep|glob|find_symbol|edit_file|run_command|agent|ask_user|", "build.bat");
        CHECK(strstr(t, "Find code with grep, glob or find_symbol instead") && strstr(t, "by itself (build.bat);") &&
              strstr(t, "kind research") && strstr(t, ", review for") && strstr(t, ", check to run"));
        free(t);
        RULES("|read_file|search_files|grep|glob|edit_file|agent|", ""); /* like General */
        CHECK(strstr(t, "Find files and text with grep or glob instead") && strstr(t, "surrounding text") && !strstr(t, "check to run"));
        free(t);
        RULES("|read_file|search_files|glob|edit_file|", ""); /* like Writing */
        CHECK(strstr(t, "with glob or search_files instead"));
        free(t);
        RULES("|read_file|", "build.bat"); /* read only: the Verify command never runs */
        CHECK(strstr(t, "explain them.\n") && !strstr(t, "build.bat") && strstr(t, "Give the answer first"));
        free(t);
    }
#undef RULES
}
int main(void)
{
    t_work_rules();
    t_mcp_schema_clean();
    t_agent_cmd();
    t_crit();
    t_crit_code();
    t_agent_kindword();
    t_alias_agent();
    t_cmd_multiline();
    t_cmd_unix();
    t_slash_note();
    t_lazy_plan();
    t_schema();
    t_json_err();
    t_args_fix();
    t_drop_cut();
    t_streamed_calls();
    t_numbers();
    t_names();
    t_from_text();
    t_repeat();
    printf("%d checks, %d failed\n", runs, fails);
    return fails != 0;
}
