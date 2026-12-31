/* request_tests.c - portable tests for the request builder: tool-result stubs, the reminder, context fitting.
   Build: cl /nologo /W3 /utf-8 tests\request_tests.c   Writes the built bodies to the folder given as argv[1]
   (optional) so they can be sent to a real llama-server. */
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

static const char *g_tools_json = NULL;
static char *tools_schema_build(void) { return g_tools_json ? xstrdup(g_tools_json) : NULL; }
static const char *g_test_dig; /* what the memory digest stub returns (NULL = no memory) */
static int mem_tools_sent(const Cfg *g) { return g->tools_on && g->toolset != 2; }
static char *mem_digest_for(const char *q)
{
    (void)q;
    return g_test_dig ? xstrdup(g_test_dig) : NULL;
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

static int add(Conv *c, int parent, int role, const char *text)
{
    int i = node_add(c, parent, role);
    setstr(&c->n[i].content, text);
    c->leaf = i;
    return i;
}
static char *big(char ch, size_t n)
{
    char *s = (char *)malloc(n + 1);
    memset(s, ch, n);
    s[n] = 0;
    return s;
}
/* user asks, assistant calls read_file, tool returns `size` chars, assistant answers; repeated `turns` times */
static Conv *agent_chat(int turns, size_t size)
{
    Conv *c = conv_new();
    int at = c->root;
    for (int t = 0; t < turns; t++)
    {
        char id[32], calls[200], q[64];
        char *r = big((char)('a' + t % 26), size);
        int tn;
        snprintf(q, sizeof q, "Question %d", t);
        at = add(c, at, ROLE_USER, q);
        snprintf(id, sizeof id, "call_%d", t);
        snprintf(calls, sizeof calls, "[{\"id\":\"%s\",\"type\":\"function\",\"function\":{\"name\":\"read_file\",\"arguments\":\"{\\\"path\\\":\\\"f%d.c\\\"}\"}}]", id, t);
        at = add(c, at, ROLE_ASSIST, "");
        setstr(&c->n[at].tcalls, calls);
        tn = add(c, at, ROLE_TOOL, r);
        setstr(&c->n[tn].tcid, id);
        setstr(&c->n[tn].tname, "read_file");
        at = add(c, tn, ROLE_ASSIST, "Answer.");
        free(r);
    }
    return c;
}
static const char *g_out;
static void dump(const char *name, const char *body)
{
    char p[512];
    FILE *f;
    if (!g_out)
        return;
    snprintf(p, sizeof p, "%s/%s.json", g_out, name);
    f = fopen(p, "wb");
    if (f)
    {
        fwrite(body, 1, strlen(body), f);
        fclose(f);
    }
}
static int valid_json(const char *s)
{
    J *j = json_parse_strict(s);
    int ok = j != NULL;
    j_free(j);
    return ok;
}

static void t_plain(Cfg *g)
{
    Conv *c = agent_chat(3, 2000);
    char *b;
    g_req_lim = 0;
    b = build_request(c, g);
    CHECK(valid_json(b));
    CHECK(strstr(b, "\"return_progress\":true") != NULL);
    CHECK(strstr(b, "Earlier result of") == NULL);
    dump("plain", b);
    free(b);
    conv_free(c);
}
/* the charts section (setting charts) is in the system message only while on, after the system prompt */
static void t_charts(Cfg *g)
{
    Conv *c = agent_chat(1, 100);
    char *b, *sys, *ch;
    sys_txt_set("SYSPROMPT");
    g_req_lim = 0;
    g->charts = 1;
    b = build_request(c, g);
    sys = strstr(b, "SYSPROMPT");
    ch = strstr(b, "# Charts\\nA ```chart code block is drawn");
    CHECK(valid_json(b) && sys && ch && sys < ch);
    CHECK(strstr(b, "{\\\"type\\\": \\\"bar\\\"") != NULL); /* the example, escaped once in the JSON string */
    free(b);
    g->charts = 0;
    b = build_request(c, g);
    CHECK(strstr(b, "# Charts") == NULL);
    free(b);
    sys_txt_set("");
    conv_free(c);
}
/* a system prompt of any length is sent whole (it was cut at 4095 bytes) */
static void t_long_sys(Cfg *g)
{
    Conv *c = agent_chat(1, 100);
    size_t n = 60000;
    char *t = (char *)malloc(n + 1), *b;
    memset(t, 'x', n);
    memcpy(t, "SYSHEAD", 7);
    memcpy(t + n - 7, "SYSTAIL", 7);
    t[n] = 0;
    sys_txt_set(t);
    g_req_lim = 0;
    b = build_request(c, g);
    CHECK(valid_json(b) && strstr(b, t) != NULL);
    free(b);
    sys_txt_set("");
    b = build_request(c, g);
    CHECK(strstr(b, "SYSHEAD") == NULL);
    free(b);
    free(t);
    conv_free(c);
}
/* AGENTS.md text joins the one system message, after the system prompt */
static void t_agents(Cfg *g)
{
    Conv *c = agent_chat(1, 100);
    char *b, *sys, *agm, *env;
    sys_txt_set("SYSPROMPT");
    g_agents_txt = xstrdup("# Project instructions\nRun build.bat");
    g_env_txt = xstrdup("# File access\nROOTNOTE");
    g_req_lim = 0;
    b = build_request(c, g);
    sys = strstr(b, "SYSPROMPT");
    agm = strstr(b, "Run build.bat");
    env = strstr(b, "ROOTNOTE");
    CHECK(valid_json(b));
    CHECK(sys && agm && env && sys < env && env < agm); /* system prompt, root folder note, AGENTS.md */
    free(g_env_txt);
    g_env_txt = NULL;
    CHECK(strstr(b, "SYSPROMPT\\n\\n# File access") != NULL); /* JSON-escaped in the body */
    CHECK(strstr(b, "ROOTNOTE\\n\\n# Project instructions") != NULL);
    CHECK(strstr(agm + 1, "Run build.bat") == NULL); /* once */
    free(b);
    free(g_agents_txt);
    g_agents_txt = NULL;
    sys_txt_set("");
    conv_free(c);
}
static void t_elided(Cfg *g)
{
    Conv *c = agent_chat(3, 2000);
    char *b;
    for (int i = 0; i < c->cnt; i++)
        if (c->n[i].role == ROLE_TOOL && !strcmp(c->n[i].tcid, "call_0"))
            c->n[i].elided = 1;
    g_req_lim = 0;
    b = build_request(c, g);
    CHECK(valid_json(b));
    CHECK(strstr(b, "Earlier result of read_file({\\\"path\\\":\\\"f0.c\\\"})") != NULL);
    CHECK(strstr(b, "2000 characters") != NULL);
    CHECK(strstr(b, "aaaaaaaaaa") == NULL); /* call_0's content is gone */
    CHECK(strstr(b, "bbbbbbbbbb") != NULL);
    dump("elided", b);
    free(b);
    conv_free(c);
}
static void t_reminder(Cfg *g)
{
    Conv *c = agent_chat(2, 100);
    char *b, *first, *last;
    strcpy(g->remind, "Answer briefly.");
    g_req_lim = 0;
    b = build_request(c, g);
    CHECK(valid_json(b));
    first = strstr(b, "<reminder>");
    last = strstr(b, "Question 1");
    CHECK(first && last && first > last);                    /* on the latest user message */
    CHECK(first && strstr(first + 1, "<reminder>") == NULL); /* only once */
    dump("reminder", b);
    /* the next message: the earlier one keeps its reminder, so the request before it is unchanged (prompt cache) */
    {
        char *b2, *e1 = strstr(b, "],\"stream\"");
        add(c, c->leaf, ROLE_USER, "Question 2");
        b2 = build_request(c, g);
        CHECK(valid_json(b2));
        CHECK(e1 && !strncmp(b2, b, (size_t)(e1 - b)));                        /* same prefix */
        CHECK(strstr(b2, "<reminder>") && strstr(strstr(b2, "<reminder>") + 1, "<reminder>")); /* twice */
        free(b2);
        g->remind[0] = 0; /* switched off: the stored ones are still sent, the new message gets none */
        add(c, c->leaf, ROLE_ASSIST, "ok");
        add(c, c->leaf, ROLE_USER, "Question 3");
        b2 = build_request(c, g);
        CHECK(!strncmp(b2, b, (size_t)(e1 - b)));
        CHECK(strstr(b2, "Question 3\"") != NULL);
        free(b2);
    }
    free(b);
    g->remind[0] = 0;
    conv_free(c);
}
static int count_of(const char *s, const char *w)
{
    int k = 0;
    for (const char *q = s; (q = strstr(q, w)) != NULL; q += strlen(w))
        k++;
    return k;
}
/* root folder switched mid-chat: the next message carries one note naming both folders; earlier messages and the
   cached prefix stay as they were; no note without earlier tool results or without a known earlier root */
static void t_rootnote(Cfg *g)
{
    Conv *c = agent_chat(1, 100);
    char *b, *b2, *b3, *e, *note, *qb;
    int u0 = 1, u1, u2;
    g_req_lim = 0;
    g_root_txt = "C:\\A";
    b = build_request(c, g); /* turn 0 under A: stamped, no note */
    CHECK(c->n[u0].role == ROLE_USER && c->n[u0].root && !strcmp(c->n[u0].root, "C:\\A"));
    CHECK(strstr(b, "<note>") == NULL);
    add(c, c->leaf, ROLE_USER, "Question B");
    u1 = c->leaf;
    g_root_txt = "C:\\B";
    strcpy(g->remind, "Be brief.");
    b2 = build_request(c, g);
    CHECK(valid_json(b2));
    CHECK(c->n[u1].root && !strcmp(c->n[u1].root, "C:\\B") && !strcmp(c->n[u0].root, "C:\\A")); /* older stays */
    e = strstr(b, "],\"stream\"");
    CHECK(e && !strncmp(b2, b, (size_t)(e - b))); /* the earlier messages are unchanged: cached prefix */
    note = strstr(b2, "<note>The root folder of your file tools is now C:\\\\B (it was C:\\\\A).");
    qb = strstr(b2, "Question B");
    CHECK(note && qb && note > qb && count_of(b2, "<note>") == 1);              /* after the new message's text */
    CHECK(note && strstr(b2, "<reminder>") && strstr(b2, "<reminder>") > note); /* before the reminder */
    dump("rootnote", b2);
    b3 = build_request(c, g); /* the same chat again: the same bytes (the note is rebuilt from saved roots) */
    CHECK(!strcmp(b2, b3));
    free(b3);
    /* the next message under B gets none; the old note stays on its message */
    add(c, c->leaf, ROLE_ASSIST, "ok");
    add(c, c->leaf, ROLE_USER, "Question B2");
    b3 = build_request(c, g);
    CHECK(count_of(b3, "<note>") == 1 && strstr(b3, "Question B2\\n\\n<reminder>"));
    free(b3);
    /* A -> no file tools -> back to A: no note; then B again after a message without a root: the note names B and A */
    add(c, c->leaf, ROLE_ASSIST, "ok");
    g_root_txt = NULL;
    add(c, c->leaf, ROLE_USER, "No tools");
    u2 = c->leaf;
    b3 = build_request(c, g);
    CHECK(!c->n[u2].root && count_of(b3, "<note>") == 1);
    free(b3);
    add(c, c->leaf, ROLE_ASSIST, "ok");
    g_root_txt = "C:\\A";
    add(c, c->leaf, ROLE_USER, "Back to A");
    b3 = build_request(c, g);
    CHECK(count_of(b3, "<note>") == 2 && strstr(b3, "now C:\\\\A (it was C:\\\\B)"));
    free(b3);
    free(b);
    free(b2);
    conv_free(c);
    /* no tool results before the switch: nothing to warn about */
    c = conv_new();
    add(c, c->root, ROLE_USER, "hi");
    g_root_txt = "C:\\A";
    free(build_request(c, g));
    add(c, c->leaf, ROLE_ASSIST, "hello");
    add(c, c->leaf, ROLE_USER, "again");
    g_root_txt = "C:\\B";
    b = build_request(c, g);
    CHECK(strstr(b, "<note>") == NULL && c->n[c->leaf].root);
    free(b);
    conv_free(c);
    /* an older chat (no saved roots): no note on the first message sent with one */
    c = agent_chat(1, 100);
    add(c, c->leaf, ROLE_USER, "after the update");
    b = build_request(c, g);
    CHECK(strstr(b, "<note>") == NULL && !c->n[1].root && c->n[c->leaf].root);
    free(b);
    conv_free(c);
    g_root_txt = NULL;
    g->remind[0] = 0;
}
/* compression summary in the chat's own context: the same messages as the last request, then the instruction */
static void t_summary_req(Cfg *g)
{
    Conv *c = agent_chat(3, 2000);
    char *main_b, *sum_b, *e;
    int leaf;
    strcpy(g->remind, "Be brief.");
    strcpy(g->temp, "0.7");
    g_tools_json = "[{\"type\":\"function\",\"function\":{\"name\":\"read_file\",\"parameters\":{}}}]";
    g_req_lim = 0;
    main_b = build_request(c, g); /* the last request (ends with the answer of turn 3) */
    add(c, c->leaf, ROLE_USER, "Next question, just sent");
    leaf = c->leaf;
    CHECK(ctx_elide(c) > 0 && elide_pending(c, 0) > 0); /* tier 1 after the last request: stubs not sent yet */
    sum_b = build_summary_request(c, g, "SUMMARIZE NOW", 3000, 1024);
    CHECK(valid_json(sum_b));
    CHECK(c->leaf == leaf); /* restored */
    e = strstr(main_b, "],\"stream\"");
    CHECK(e && !strncmp(sum_b, main_b, (size_t)(e - main_b))); /* the cached prompt, byte for byte */
    {
        const char *tail = ",{\"role\":\"user\",\"content\":\"SUMMARIZE NOW\"}]";
        CHECK(e && !strncmp(sum_b + (e - main_b), tail, strlen(tail)));
    }
    CHECK(strstr(sum_b, "just sent") == NULL); /* the unanswered message is left out */
    CHECK(strstr(sum_b, "\"tool_choice\":\"none\"") && strstr(sum_b, "\"tools\":"));
    CHECK(strstr(sum_b, "\"temperature\":0.2") && !strstr(sum_b, "0.7"));
    CHECK(strstr(sum_b, "\"max_tokens\":3000") && strstr(sum_b, "\"reasoning_budget_tokens\":1024"));
    CHECK(strstr(main_b, "max_tokens") == NULL);
    CHECK(strstr(sum_b, "Earlier result of") == NULL); /* the pending stubs are sent in full, as cached */
    free(main_b);
    main_b = build_request(c, g); /* the chat itself is unchanged: the next request has no instruction */
    CHECK(strstr(main_b, "SUMMARIZE") == NULL && strstr(main_b, "just sent") != NULL);
    CHECK(strstr(main_b, "Earlier result of") != NULL); /* the stubs stayed */
    CHECK(elide_pending(c, 0) == 0);                     /* sent now */
    free(main_b);
    free(sum_b);
    g_tools_json = NULL;
    g->remind[0] = 0;
    g->temp[0] = 0;
    conv_free(c);
}
/* the summary build leaves the chat as it was: no fitting plan made for its prompt, no reminder stamped on an older
   message that was sent without one, and Summary budget 0 sends no budget (not the main chat's) */
static void t_summary_keep(Cfg *g)
{
    Conv *c = agent_chat(10, 9000);
    char *main_b, *sum_b, *e;
    int fitted = 0, stamped = 0;
    main_b = build_request(c, g); /* the last request: no budget, no reminder */
    add(c, c->leaf, ROLE_USER, "Next question, just sent");
    strcpy(g->remind, "Be brief.");
    g_root_txt = "C:\\work"; /* the root folder is stamped like the reminder */
    strcpy(g->rbud, "8192");
    g->budget = 1;
    g_cpt = 3.0;
    g_req_lim = 16384; /* 90k chars cannot fit: a real request would make a fitting plan */
    c->dirty = 0;
    sum_b = build_summary_request(c, g, "SUMMARIZE NOW", 3000, 0);
    CHECK(valid_json(sum_b));
    for (int i = 0; i < c->cnt; i++)
    {
        fitted |= c->n[i].fitm != 0 || c->n[i].fitcap != 0;
        stamped |= c->n[i].remind != NULL || c->n[i].root != NULL;
    }
    CHECK(!fitted && !stamped && !c->fit_thin && !c->dirty);
    CHECK(strstr(sum_b, "reasoning_budget_tokens") == NULL);
    CHECK(strstr(sum_b, "Be brief.") == NULL);
    e = strstr(main_b, "],\"stream\"");
    free(main_b);
    main_b = build_request(c, g); /* the real next request does both */
    for (int i = 0; i < c->cnt; i++)
    {
        fitted |= c->n[i].fitm != 0;
        stamped |= c->n[i].remind != NULL && c->n[i].root != NULL;
    }
    CHECK(fitted && stamped && strstr(main_b, "\"reasoning_budget_tokens\":8192"));
    (void)e;
    free(main_b);
    free(sum_b);
    g->remind[0] = 0;
    g_root_txt = NULL;
    g->rbud[0] = 0;
    g->budget = 0;
    g_req_lim = 0;
    conv_free(c);
}
/* tier 1 counted without marking (compact_maybe: the summary request is built before the stubs) */
static void t_elide_dry(void)
{
    Conv *c = agent_chat(3, 2000);
    size_t a;
    int any = 0;
    c->dirty = 0;
    a = ctx_elide_x(c, 0);
    for (int i = 0; i < c->cnt; i++)
        any |= c->n[i].elided;
    CHECK(a > 0 && !any && !c->dirty);
    CHECK(ctx_elide(c) == a);
    conv_free(c);
}
static void t_fit(Cfg *g)
{
    /* 10 turns with 9000-char tool results = 90k chars; a 16k-token context at 3 chars/token cannot hold it */
    Conv *c = agent_chat(10, 9000);
    char *b;
    g->budget = 1;
    g_cpt = 3.0;
    g_req_lim = 16384;
    b = build_request(c, g);
    CHECK(valid_json(b));
    CHECK(g_req_fit_elided > 0);
    CHECK(strlen(b) < (size_t)((16384 - reply_reserve(g, 16384)) * 3.0) + 2000);
    CHECK(strstr(b, "jjjjjjjjjj") != NULL); /* the newest result is kept */
    CHECK(strstr(b, "Question 0") != NULL); /* stubs were enough: no turn left out */
    dump("fit", b);
    free(b);
    /* one huge result in the current turn: it gets clipped */
    {
        Conv *d = agent_chat(1, 200000);
        g_req_lim = 16384;
        b = build_request(d, g);
        CHECK(valid_json(b));
        CHECK(g_req_fit_clipped == 1);
        CHECK(strstr(b, "characters left out to fit the context") != NULL);
        CHECK(strlen(b) < 50000);
        dump("fit_clip", b);
        free(b);
        conv_free(d);
    }
    /* tiny context: early turns are left out, starting at a user message */
    g_req_lim = 2048;
    b = build_request(c, g);
    CHECK(valid_json(b));
    CHECK(g_req_fit_dropped > 0);
    CHECK(strstr(b, "were left out of this request") != NULL);
    dump("fit_drop", b);
    free(b);
    g_req_lim = 0;
    conv_free(c);
}
static void t_logprobs(Cfg *g)
{
    Conv *c = conv_new();
    char *b;
    add(c, c->root, ROLE_USER, "Hi");
    g->logprobs = 1;
    g_tools_json = NULL;
    b = build_request(c, g);
    CHECK(strstr(b, "\"logprobs\":true") != NULL);
    free(b);
    g_tools_json = "[{\"type\":\"function\",\"function\":{\"name\":\"x\",\"description\":\"d\",\"parameters\":{\"type\":\"object\",\"properties\":{}}}}]";
    b = build_request(c, g);
    CHECK(strstr(b, "\"logprobs\"") == NULL); /* not allowed together with tools */
    CHECK(valid_json(b));
    free(b);
    g_tools_json = NULL;
    g->logprobs = 0;
    conv_free(c);
}
static void t_prefill(Cfg *g)
{
    Conv *c = conv_new();
    char *b;
    int u = add(c, c->root, ROLE_USER, "Count to ten.");
    add(c, u, ROLE_ASSIST, "1, 2, 3, 4,");
    b = build_request(c, g);
    CHECK(valid_json(b));
    CHECK(strstr(b, "{\"role\":\"assistant\",\"content\":\"1, 2, 3, 4,\"}]") != NULL); /* last message: continued */
    dump("prefill", b);
    free(b);
    conv_free(c);
}

/* a screenshot attached to a tool result goes to the model as a user message right after the tool results */
static void t_tool_image(Cfg *g)
{
    Conv *c = conv_new();
    char *b, *tool, *img;
    int u = add(c, c->root, ROLE_USER, "Look at my screen"), a, t1, t2;
    a = add(c, u, ROLE_ASSIST, "");
    setstr(&c->n[a].tcalls, "[{\"id\":\"c1\",\"type\":\"function\",\"function\":{\"name\":\"screenshot\",\"arguments\":\"{}\"}},"
                            "{\"id\":\"c2\",\"type\":\"function\",\"function\":{\"name\":\"system_info\",\"arguments\":\"{}\"}}]");
    t1 = add(c, a, ROLE_TOOL, "Screenshot of the primary screen, 10 x 10 pixels; the image follows.");
    setstr(&c->n[t1].tcid, "c1");
    setstr(&c->n[t1].tname, "screenshot");
    att_add(&c->n[t1], ATT_IMAGE, "screenshot.png", "data:image/png;base64,AAAA", "image/png");
    t2 = add(c, t1, ROLE_TOOL, "OS: Windows");
    setstr(&c->n[t2].tcid, "c2");
    setstr(&c->n[t2].tname, "system_info");
    g_req_lim = 0;
    b = build_request(c, g);
    CHECK(valid_json(b));
    tool = strstr(b, "\"tool_call_id\":\"c2\"");
    img = strstr(b, "\"image_url\":{\"url\":\"data:image/png;base64,AAAA\"}");
    CHECK(tool && img && img > tool); /* after the last tool result of the round, not between them */
    CHECK(strstr(b, "{\"role\":\"user\",\"content\":[{\"type\":\"text\",\"text\":\"Image returned by the tool call above:\"}") != NULL);
    dump("tool_image", b);
    free(b);
    c->n[t1].elided = 1; /* an old, shortened result does not send its image again */
    b = build_request(c, g);
    CHECK(strstr(b, "image_url") == NULL);
    free(b);
    conv_free(c);
}

/* Think button off: enable_thinking false, merged with the user's kwargs, which cannot turn it back on */
static void t_nothink(Cfg *g)
{
    Conv *c = agent_chat(1, 100);
    char *b;
    g_req_lim = 0;
    b = build_request(c, g);
    CHECK(strstr(b, "enable_thinking") == NULL); /* default: nothing sent */
    free(b);
    g->nothink = 1;
    b = build_request(c, g);
    CHECK(valid_json(b));
    CHECK(strstr(b, "\"chat_template_kwargs\":{\"enable_thinking\":false}") != NULL);
    free(b);
    strcpy(g->kwargs, "{\"enable_thinking\":true,\"x\":{\"y\":[1,\"z\"]}}");
    b = build_request(c, g);
    CHECK(valid_json(b));
    CHECK(strstr(b, "\"chat_template_kwargs\":{\"enable_thinking\":false,\"x\":{\"y\":[1,\"z\"]}}") != NULL);
    dump("nothink", b);
    free(b);
    g->nothink = 0;
    b = build_request(c, g);
    CHECK(strstr(b, "\"chat_template_kwargs\":{\"enable_thinking\":true,") != NULL); /* the user's kwargs as before */
    free(b);
    g->kwargs[0] = 0;
    conv_free(c);
}

/* OpenAI-compatible API (Settings > Server type): only standard Chat Completions fields, even with every
   llama-server option set; the same settings still reach llama-server unchanged */
static void t_compat(Cfg *g)
{
    Conv *c = agent_chat(1, 100);
    Cfg h = *g;
    char *b;
    g_req_lim = 0;
    strcpy(h.temp, "0.7");
    strcpy(h.top_k, "40");
    strcpy(h.top_p, "0.9");
    strcpy(h.min_p, "0.05");
    strcpy(h.rep, "1.1");
    strcpy(h.dry, "0.8");
    strcpy(h.rbud, "512");
    strcpy(h.maxtok, "2048");
    strcpy(h.seed, "7");
    strcpy(h.rfmt, "deepseek");
    strcpy(h.kwargs, "{\"x\":1}");
    strcpy(h.model, "gpt-test");
    h.kvslot = h.logprobs = h.nothink = 1;
    b = build_request(c, &h); /* llama-server: its own fields are sent */
    CHECK(valid_json(b));
    CHECK(strstr(b, "\"timings_per_token\":true") != NULL);
    CHECK(strstr(b, "\"top_k\":40") != NULL);
    CHECK(strstr(b, "\"max_tokens\":2048") != NULL);
    CHECK(strstr(b, "\"id_slot\":0") != NULL);
    free(b);
    h.kvslot = 0; /* no per-chat KV cache: pinned only when there are sub-agent slots */
    b = build_request(c, &h);
    CHECK(strstr(b, "id_slot") == NULL);
    free(b);
    g_nslots = 2;
    b = build_request(c, &h);
    CHECK(strstr(b, "\"id_slot\":0") != NULL);
    free(b);
    g_nslots = 0;
    h.kvslot = 1;
    h.provider = 1;
    CHECK(!strcmp(ep_chat(&h), "/chat/completions") && !strcmp(ep_models(&h), "/models"));
    b = build_request(c, &h);
    CHECK(valid_json(b));
    CHECK(strstr(b, "\"stream_options\":{\"include_usage\":true}") != NULL);
    CHECK(strstr(b, "\"model\":\"gpt-test\"") != NULL);
    CHECK(strstr(b, "\"temperature\":0.7") != NULL);
    CHECK(strstr(b, "\"top_p\":0.9") != NULL);
    CHECK(strstr(b, "\"seed\":7") != NULL);
    CHECK(strstr(b, "\"max_completion_tokens\":2048") != NULL);
    CHECK(strstr(b, "\"max_tokens\"") == NULL);
    CHECK(strstr(b, "\"tools\"") == NULL || strstr(b, "\"logprobs\"") == NULL);
    {
        static const char *const gone[] = {"timings_per_token", "return_progress", "id_slot", "top_k", "min_p", "repeat_penalty",
                                           "dry_multiplier", "reasoning_budget_tokens", "reasoning_format", "chat_template_kwargs",
                                           "enable_thinking", "\"logprobs\"", NULL};
        for (int i = 0; gone[i]; i++)
            if (strstr(b, gone[i]))
            {
                printf("  compat body still has %s\n", gone[i]);
                CHECK(0);
            }
    }
    dump("compat", b);
    free(b);
    conv_free(c);
}

/* the Server URL list of OpenAI-compatible mode (G.urls): last used first, no duplicates, bounded */
/* Ollama: the server address; "/v1" or "/api" copied from its docs is dropped (the paths add /v1/...) */
static void t_ollama_url(void)
{
    const char *in[] = {"http://127.0.0.1:11434", "http://127.0.0.1:11434/", "http://127.0.0.1:11434/v1", "http://127.0.0.1:11434/v1/",
                        "http://127.0.0.1:11434/api", "http://myapi", "http://host/sub/v1"};
    const char *out[] = {"http://127.0.0.1:11434", "http://127.0.0.1:11434", "http://127.0.0.1:11434", "http://127.0.0.1:11434",
                         "http://127.0.0.1:11434", "http://myapi", "http://host/sub"};
    Cfg g;
    for (int i = 0; i < 7; i++)
    {
        char u[128];
        snprintf(u, sizeof u, "%s", in[i]);
        ollama_url_clean(u);
        CHECK(!strcmp(u, out[i]));
    }
    memset(&g, 0, sizeof g);
    g.provider = PROV_OLLAMA;
    CHECK(cfg_compat(&g) && cfg_ollama(&g) && !strcmp(ep_chat(&g), "/v1/chat/completions") && !strcmp(ep_models(&g), "/v1/models"));
    CHECK(!strcmp(cfg_olurl(&g), "http://127.0.0.1:11434"));
    strcpy(g.url, "http://box:11434");
    CHECK(!strcmp(cfg_olurl(&g), "http://box:11434")); /* the URL in use while Ollama is the provider */
    g.provider = PROV_STRATA;
    CHECK(!cfg_compat(&g) && !cfg_ollama(&g) && !strcmp(cfg_sturl(&g), "http://box:11434"));
    CHECK(!strcmp(cfg_llurl(&g), "http://127.0.0.1:8080") && !strcmp(cfg_olurl(&g), "http://127.0.0.1:11434"));
    g.provider = PROV_OPENAI;
    CHECK(!strcmp(cfg_sturl(&g), "http://127.0.0.1:8080"));
    CHECK(!cfg_ollama(&g) && !strcmp(ep_chat(&g), "/chat/completions"));
    CHECK(!strcmp(cfg_olurl(&g), "http://127.0.0.1:11434")); /* an API's URL is not Ollama's */
}
/* provider.h: the rules per provider in one place */
/* model list text: a .gguf path shows as its file name, other ids stay whole */
static void t_model_short(void)
{
    char b[64];
    model_short("C:\\models\\Qwen3-27B-Q4_K_M.gguf", b, sizeof b);
    CHECK(!strcmp(b, "Qwen3-27B-Q4_K_M"));
    model_short("/home/u/models/gemma-3.GGUF", b, sizeof b);
    CHECK(!strcmp(b, "gemma-3"));
    model_short("models/x.gguf", b, sizeof b);
    CHECK(!strcmp(b, "x"));
    model_short("D:\\llm\\mistral", b, sizeof b);
    CHECK(!strcmp(b, "mistral"));
    model_short("openai/gpt-4o", b, sizeof b);
    CHECK(!strcmp(b, "openai/gpt-4o"));
    model_short("hf.co/unsloth/Qwen3-GGUF:Q4_K_M", b, sizeof b);
    CHECK(!strcmp(b, "hf.co/unsloth/Qwen3-GGUF:Q4_K_M"));
    model_short("qwen3:8b", b, sizeof b);
    CHECK(!strcmp(b, "qwen3:8b"));
    model_short("C:\\models\\", b, sizeof b);
    CHECK(!strcmp(b, "C:\\models\\"));
    model_short("C:\\m\\abcdefghij.gguf", b, 5);
    CHECK(!strcmp(b, "abcd"));
}
static void t_provider(void)
{
    /* sub-agents: llama.cpp once the slot count is known (one slot is enough: the prompt cache restores the chat), the
       others always; pin both the chat (0) and the sub-agent (1) or neither */
    CHECK(!prov_subagents(PROV_LLAMA, 0) && prov_subagents(PROV_LLAMA, 1) && prov_subagents(PROV_LLAMA, 2));
    CHECK(prov_subagents(PROV_OPENAI, 0) && prov_subagents(PROV_OLLAMA, 0));
    CHECK(prov_chat_slot(PROV_LLAMA, 1, 0) == -1 && prov_chat_slot(PROV_LLAMA, 1, 1) == 0 && prov_chat_slot(PROV_LLAMA, 4, 0) == 0);
    CHECK(prov_chat_slot(PROV_OPENAI, 4, 1) == -1 && prov_chat_slot(PROV_OLLAMA, 0, 1) == -1);
    CHECK(prov_sub_slot(PROV_LLAMA, 1) == -1 && prov_sub_slot(PROV_LLAMA, 2) == 1 && prov_sub_slot(PROV_OLLAMA, 2) == -1);
    { /* the tool renamed research -> agent: off lists of older versions */
        char a[64] = "|grep|research|run_command|", b[64] = "|research|", c[64] = "|researcher|", d[64] = "";
        tooloff_migrate(a), tooloff_migrate(b), tooloff_migrate(c), tooloff_migrate(d);
        CHECK(!strcmp(a, "|grep|agent|run_command|") && !strcmp(b, "|agent|") && !strcmp(c, "|researcher|") && !d[0]);
        tooloff_migrate(NULL);
    }
    /* context size: the setting wins; llama.cpp = n_ctx; Ollama = n_ctx, else learned, else the fallback; an API =
       learned below the default, else the default */
    CHECK(prov_ctx_lim(PROV_LLAMA, 0, 32768, 9000) == 32768);
    CHECK(prov_ctx_lim(PROV_LLAMA, 0, 0, 9000) == 0);
    CHECK(prov_ctx_lim(PROV_OPENAI, 12000, 0, 9000) == 12000 && prov_ctx_lim(PROV_OLLAMA, 12000, 8192, 0) == 12000);
    CHECK(prov_ctx_lim(PROV_OLLAMA, 0, 8192, 5000) == 8192);
    CHECK(prov_ctx_lim(PROV_OLLAMA, 0, 0, 5000) == 5000);
    CHECK(prov_ctx_lim(PROV_OLLAMA, 0, 0, 0) == OLLAMA_CTX_FALLBACK);
    CHECK(prov_ctx_lim(PROV_OPENAI, 0, 0, 0) == API_CTX_DEFAULT);
    CHECK(prov_ctx_lim(PROV_OPENAI, 0, 0, 128000) == 128000);
    CHECK(prov_ctx_lim(PROV_OPENAI, 0, 0, 1000000) == API_CTX_DEFAULT); /* a learned size above the default is not used */
    CHECK(prov_ctx_lim(PROV_OPENAI, 0, 4096, 0) == API_CTX_DEFAULT);    /* an API's n_ctx (none) is never read */
    /* connection and request rules */
    CHECK(prov_proxy(PROV_OPENAI) && !prov_proxy(PROV_LLAMA) && !prov_proxy(PROV_OLLAMA));
    CHECK(!prov_watched(PROV_OPENAI) && prov_watched(PROV_LLAMA) && prov_watched(PROV_OLLAMA));
    CHECK(!prov_autopick(PROV_OPENAI) && prov_autopick(PROV_LLAMA) && prov_autopick(PROV_OLLAMA));
    CHECK(!strcmp(prov_maxtok_key(PROV_OPENAI), "max_completion_tokens") && !strcmp(prov_maxtok_key(PROV_OLLAMA), "max_tokens") &&
          !strcmp(prov_maxtok_key(PROV_LLAMA), "max_tokens"));
    CHECK(!strcmp(prov_ep_chat(PROV_LLAMA), "/v1/chat/completions") && !strcmp(prov_ep_models(PROV_OLLAMA), "/v1/models") &&
          !strcmp(prov_ep_chat(PROV_OPENAI), "/chat/completions"));
    CHECK(prov_sends_param(PROV_LLAMA, "top_k") && !prov_sends_param(PROV_OLLAMA, "top_k") && !prov_sends_param(PROV_OPENAI, "min_p") &&
          prov_sends_param(PROV_OPENAI, "temperature") && prov_sends_param(PROV_OLLAMA, "seed"));
    /* Strata: llama-server's dialect with its own exceptions */
    CHECK(PROV_STRATA == 3 && !prov_compat(PROV_STRATA) && !prov_compat(PROV_LLAMA) && prov_compat(PROV_OPENAI) == PROV_OPENAI &&
          prov_compat(PROV_OLLAMA) == PROV_OLLAMA);
    CHECK(!prov_subagents(PROV_STRATA, 0) && prov_subagents(PROV_STRATA, 1));
    CHECK(prov_chat_slot(PROV_STRATA, 4, 1) == -1 && prov_sub_slot(PROV_STRATA, 4) == -1);
    CHECK(prov_ctx_lim(PROV_STRATA, 0, 65536, 9000) == 65536 && prov_ctx_lim(PROV_STRATA, 0, 0, 9000) == 0);
    CHECK(!prov_proxy(PROV_STRATA) && prov_watched(PROV_STRATA) && prov_autopick(PROV_STRATA));
    CHECK(!strcmp(prov_maxtok_key(PROV_STRATA), "max_tokens") && !strcmp(prov_ep_chat(PROV_STRATA), "/v1/chat/completions") &&
          !strcmp(prov_ep_models(PROV_STRATA), "/v1/models"));
    CHECK(prov_sends_param(PROV_STRATA, "top_k") && prov_sends_param(PROV_STRATA, "reasoning_budget_tokens") &&
          !prov_sends_param(PROV_STRATA, "dry_multiplier"));
    /* Ollama model names */
    CHECK(ollama_same("qwen", "qwen:latest") && ollama_same("qwen:latest", "qwen") && ollama_same("a:7b", "a:7b"));
    CHECK(!ollama_same("qwen", "qwen:7b") && !ollama_same("qwen2", "qwen:latest"));
}
/* Settings greys out what a provider does not get: the same lists put_gen_params / build_request use */
static void t_key_used(void)
{
    const char *llama_only[] = {"top_k", "min_p", "rep", "dry", "rbud", "rfmt", "kwargs", "keepthink", "kvslot", "kvdir", "kvmax", "sumbud", "ptc", "logprobs"};
    const char *all[] = {"temp", "top_p", "pres", "freq", "maxtok", "seed", "stop", "custom", "sys", "ctxlimit"};
    for (int p = PROV_LLAMA; p <= PROV_OLLAMA; p++)
    {
        for (size_t i = 0; i < sizeof llama_only / sizeof *llama_only; i++)
            CHECK(cfg_key_used(llama_only[i], p) == (p == PROV_LLAMA));
        for (size_t i = 0; i < sizeof all / sizeof *all; i++)
            CHECK(cfg_key_used(all[i], p));
    }
    for (size_t i = 0; i < sizeof all / sizeof *all; i++)
        CHECK(cfg_key_used(all[i], PROV_STRATA));
    for (size_t i = 0; i < sizeof llama_only / sizeof *llama_only; i++)
    {
        const char *k = llama_only[i];
        CHECK(cfg_key_used(k, PROV_STRATA) == (strcmp(k, "dry") && strcmp(k, "rfmt") && strcmp(k, "ptc") && strcmp(k, "logprobs")));
    }
}
/* what a Strata request carries, next to the same chat for llama.cpp */
static void t_strata_request(Cfg *g0)
{
    Cfg *g = (Cfg *)malloc(sizeof *g);
    Conv *c = conv_new();
    int u = node_add(c, c->root, ROLE_USER), a, caps = g_effort_caps, slots = g_nslots;
    char *b;
    *g = *g0;
    setstr(&c->n[u].content, "hi");
    c->leaf = u;
    strcpy(g->dry, "0.5"), strcpy(g->top_k, "40"), strcpy(g->maxtok, "64"), strcpy(g->rfmt, "deepseek"), strcpy(g->effort, "low");
    g->logprobs = 1, g->nothink = 0, g->kvslot = 1, g_nslots = 1, g_effort_caps = 0;
    g->provider = PROV_STRATA;
    b = build_request(c, g);
    CHECK(strstr(b, "\"return_progress\":true") && strstr(b, "\"top_k\":40") && strstr(b, "\"max_tokens\":64") &&
          strstr(b, "\"reasoning_effort\":\"low\""));
    CHECK(!strstr(b, "timings_per_token") && !strstr(b, "dry_multiplier") && !strstr(b, "reasoning_format") && !strstr(b, "logprobs") &&
          !strstr(b, "id_slot") && !strstr(b, "reasoning_budget_tokens") && !strstr(b, "continue_final_message"));
    free(b);
    g->nothink = 1;
    b = build_request(c, g);
    CHECK(strstr(b, "\"chat_template_kwargs\":{\"enable_thinking\":false") && !strstr(b, "\"reasoning_effort\""));
    free(b);
    a = node_add(c, u, ROLE_ASSIST);
    setstr(&c->n[a].content, "Once upon");
    c->leaf = a;
    b = build_request(c, g);
    CHECK(strstr(b, "\"continue_final_message\":true") != NULL);
    free(b);
    g->provider = PROV_LLAMA;
    b = build_request(c, g);
    CHECK(!strstr(b, "continue_final_message") && strstr(b, "timings_per_token") && strstr(b, "dry_multiplier"));
    free(b);
    g_effort_caps = caps, g_nslots = slots;
    conv_free(c);
    free(g);
}
/* Ollama gets max_tokens (it ignores max_completion_tokens), an API max_completion_tokens */
static void t_ollama_maxtok(Cfg *g)
{
    Conv *c = conv_new();
    int u = node_add(c, c->root, ROLE_USER);
    char *b;
    setstr(&c->n[u].content, "hi");
    c->leaf = u;
    strcpy(g->maxtok, "64");
    g->provider = PROV_OLLAMA;
    b = build_request(c, g);
    CHECK(strstr(b, "\"max_tokens\":64") && !strstr(b, "max_completion_tokens") && strstr(b, "include_usage"));
    free(b);
    g->provider = PROV_OPENAI;
    b = build_request(c, g);
    CHECK(strstr(b, "\"max_completion_tokens\":64") != NULL);
    free(b);
    g->provider = PROV_LLAMA;
    g->maxtok[0] = 0;
    conv_free(c);
}
static void t_urls(void)
{
    char l[64] = "a/v1|b/v1|c/v1";
    url_list_add(l, sizeof l, "b/v1");
    CHECK(!strcmp(l, "b/v1|a/v1|c/v1"));
    url_list_add(l, sizeof l, "new/v1");
    CHECK(!strcmp(l, "new/v1|b/v1|a/v1|c/v1"));
    url_list_add(l, sizeof l, "");
    url_list_add(l, sizeof l, "x|y");
    CHECK(!strcmp(l, "new/v1|b/v1|a/v1|c/v1"));
    {
        char s[16] = "aaaa|bbbb|cccc"; /* 15 bytes with the NUL: adding "dddd" must drop from the end */
        url_list_add(s, sizeof s, "dddd");
        CHECK(!strcmp(s, "dddd|aaaa|bbbb"));
    }
    {
        Cfg d;
        cfg_defaults(&d);
        CHECK(strstr(d.urls, "https://api.openai.com/v1") == d.urls);
        CHECK(strstr(d.urls, "|https://openrouter.ai/api/v1") != NULL);
        /* llama-server URL: saved one, else the URL while in llama-server mode, else the default */
        strcpy(d.url, "http://10.0.0.5:9000");
        CHECK(!strcmp(cfg_llurl(&d), "http://10.0.0.5:9000"));
        d.provider = 1;
        CHECK(!strcmp(cfg_llurl(&d), "http://127.0.0.1:8080"));
        strcpy(d.llurl, "http://10.0.0.5:9000");
        CHECK(!strcmp(cfg_llurl(&d), "http://10.0.0.5:9000"));
    }
}

/* API key per server URL (G.keys): set, replace, remove, never mixed up between URLs, bounded */
static void t_keymap(void)
{
    char m[128] = "", k[64];
    keymap_set(m, sizeof m, "https://a/v1", "ka");
    keymap_set(m, sizeof m, "https://b/v1", "kb");
    CHECK(keymap_get(m, "https://a/v1", k, sizeof k) && !strcmp(k, "ka"));
    CHECK(keymap_get(m, "https://b/v1", k, sizeof k) && !strcmp(k, "kb"));
    CHECK(!keymap_get(m, "https://a/v", k, sizeof k) && !k[0]); /* a prefix is another URL */
    CHECK(!keymap_get(m, "https://c/v1", k, sizeof k) && !k[0]);
    keymap_set(m, sizeof m, "https://a/v1", "ka2"); /* replaced and moved first */
    CHECK(!strcmp(m, "https://a/v1\tka2\nhttps://b/v1\tkb\n"));
    keymap_set(m, sizeof m, "https://b/v1", ""); /* emptied box: removed */
    CHECK(!strcmp(m, "https://a/v1\tka2\n"));
    keymap_set(m, sizeof m, "bad\turl", "k");
    keymap_set(m, sizeof m, "u", "bad\nkey");
    CHECK(!strcmp(m, "https://a/v1\tka2\n"));
    {
        char s[40] = "";
        keymap_set(s, sizeof s, "u1", "0123456789"); /* 14 bytes per entry */
        keymap_set(s, sizeof s, "u2", "0123456789");
        keymap_set(s, sizeof s, "u3", "0123456789"); /* 42 > 40: the oldest (u1) goes */
        CHECK(keymap_get(s, "u3", k, sizeof k) && keymap_get(s, "u2", k, sizeof k) && !keymap_get(s, "u1", k, sizeof k));
    }
}

/* keepthink: reasoning goes back as reasoning_content (1 = after the last user message, 2 = all; over budget 2 -> 1) */
static void t_keepthink(Cfg *g)
{
    Conv *c = agent_chat(2, 100);
    Cfg h = *g;
    int *p, n, k = 0;
    char *b, *old = big('o', 25000);
    n = conv_path(c, &p); /* u0 a0(tc) t0 a0 u1 a1(tc) t1 a1 */
    for (int i = 0; i < n; i++)
        if (c->n[p[i]].role == ROLE_ASSIST)
        {
            char t[16];
            snprintf(t, sizeof t, "THINK_%d", k++);
            setstr(&c->n[p[i]].reasoning, k <= 2 ? old : t);
            if (k <= 2)
                memcpy(c->n[p[i]].reasoning, t, strlen(t)); /* marker at the start of the big text */
        }
    free(p);
    g_req_lim = 0;
    h.provider = 0;
    h.keepthink = 1;
    b = build_request(c, &h);
    CHECK(valid_json(b));
    CHECK(!strstr(b, "THINK_0") && !strstr(b, "THINK_1"));
    CHECK(strstr(b, "\"reasoning_content\":\"THINK_2\"") && strstr(b, "\"reasoning_content\":\"THINK_3\""));
    dump("keepthink1", b);
    free(b);
    h.keepthink = 2;
    b = build_request(c, &h);
    CHECK(valid_json(b));
    CHECK(strstr(b, "THINK_0") && strstr(b, "THINK_1") && strstr(b, "THINK_2") && strstr(b, "THINK_3"));
    free(b);
    h.budget = 1; /* 50k chars of old reasoning cannot fit 16k tokens at 3 chars/token: left out, nothing else */
    g_cpt = 3.0;
    g_req_lim = 16384;
    b = build_request(c, &h);
    CHECK(valid_json(b));
    CHECK(!strstr(b, "THINK_0") && !strstr(b, "THINK_1") && strstr(b, "THINK_2") && strstr(b, "THINK_3"));
    CHECK(g_req_fit_elided == 0 && g_req_fit_dropped == 0);
    free(b);
    g_req_lim = 0;
    h.keepthink = 0;
    b = build_request(c, &h);
    CHECK(!strstr(b, "reasoning_content"));
    free(b);
    h.keepthink = 2;
    h.provider = 1; /* OpenAI-compatible API: never */
    b = build_request(c, &h);
    CHECK(!strstr(b, "reasoning_content"));
    free(b);
    free(old);
}
/* keepthink 1 = auto: all reasoning when /props says the template keeps earlier replies' reasoning (Qwen4) */
static void t_keepauto(Cfg *g)
{
    Conv *c = agent_chat(2, 100);
    Cfg h = *g;
    int *p, n, k = 0;
    char *b;
    n = conv_path(c, &p);
    for (int i = 0; i < n; i++)
        if (c->n[p[i]].role == ROLE_ASSIST)
        {
            char t[16];
            snprintf(t, sizeof t, "THINK_%d", k++);
            setstr(&c->n[p[i]].reasoning, t);
        }
    free(p);
    g_req_lim = 0;
    h.provider = 0;
    h.keepthink = 1;
    {
        J *pr = json_parse("{\"chat_template_caps\":{\"supports_preserve_reasoning\":true}}");
        props_effort(pr);
        j_free(pr);
    }
    CHECK(g_keep_caps == 1);
    b = build_request(c, &h);
    CHECK(strstr(b, "THINK_0") && strstr(b, "THINK_1") && strstr(b, "THINK_2") && strstr(b, "THINK_3"));
    free(b);
    effort_reset();
    CHECK(g_keep_caps == 0);
    b = build_request(c, &h);
    CHECK(!strstr(b, "THINK_0") && !strstr(b, "THINK_1") && strstr(b, "THINK_2"));
    free(b);
    h.keepthink = 0; /* off stays off */
    g_keep_caps = 1;
    b = build_request(c, &h);
    CHECK(!strstr(b, "reasoning_content"));
    free(b);
    g_keep_caps = 0;
    conv_free(c);
}
/* the memory digest is made once per chat and kept: a later memory change does not change the system message */
static void t_digest(Cfg *g)
{
    Conv *c = conv_new();
    Cfg h = *g;
    char *b;
    int u, a;
    h.mem_on = 1;
    h.tools_on = 1;
    h.provider = 0;
    g_req_lim = 0;
    g_test_dig = "## Long-term memory\n(nothing saved yet)\nWhen you learn ... call memory_save immediately\n";
    u = add(c, c->root, ROLE_USER, "remember teal");
    b = build_request(c, &h);
    CHECK(strstr(b, "(nothing saved yet)") != NULL);
    free(b);
    a = add(c, u, ROLE_ASSIST, "saved");
    u = add(c, a, ROLE_USER, "next question");
    g_test_dig = "## Long-term memory\n- [profile] teal\nWhen you learn ... call memory_save immediately\n"; /* memory_save happened */
    b = build_request(c, &h);
    CHECK(strstr(b, "(nothing saved yet)") && !strstr(b, "[profile] teal")); /* same system message */
    free(b);
    CHECK(c->digest && strstr(c->digest, "(nothing saved yet)"));
    { /* the tool set None sends no memory tools: the digest that names them is made again without them */
        Cfg h2 = h;
        char *was = xstrdup(c->digest);
        h2.toolset = 2;
        g_test_dig = "## Long-term memory\n- [profile] none set\n";
        b = build_request(c, &h2);
        CHECK(strstr(b, "[profile] none set") && !strstr(b, "memory_save"));
        free(b);
        g_test_dig = "## Long-term memory\n- [profile] other\n";
        b = build_request(c, &h2);
        CHECK(strstr(b, "[profile] none set") != NULL); /* and then kept */
        free(b);
        free(c->digest);
        c->digest = was;
        c->bare = 1; /* a ready-made action: no memories, and the chat's digest is left as it is */
        b = build_request(c, &h2);
        CHECK(!strstr(b, "Long-term memory") && c->digest == was);
        free(b);
        c->bare = 0;
    }
    h.tools_on = 0; /* the digest's last sentence names memory_save: made again when tools are switched off */
    g_test_dig = "## Long-term memory\n- [profile] teal\n";
    b = build_request(c, &h);
    CHECK(strstr(b, "[profile] teal") != NULL);
    free(b);
    h.mem_on = 0;
    b = build_request(c, &h);
    CHECK(!strstr(b, "Long-term memory"));
    free(b);
    g_test_dig = NULL;
    conv_free(c);
}
/* Think off with a template that takes reasoning_effort (Qwen4): both kwargs say off; other templates unchanged */
static void t_effort(Cfg *g)
{
    static const char *const props[] = {
        /* Qwen4-like (from b13101's /props, shortened) */
        "{\"chat_template\":\"{%- if reasoning_effort == 'off' -%}x{%- endif -%}\",\"chat_template_caps\":{\"supports_reasoning_effort\":true,"
        "\"reasoning_effort_levels\":[\"low\",\"high\",\"xhigh\"],\"reasoning_effort_rejected\":[\"minimal\",\"medium\",\"max\"]}}",
        /* levels without off in the template text */
        "{\"chat_template\":\"Reasoning: {{ reasoning_effort }}\",\"chat_template_caps\":{\"supports_reasoning_effort\":true}}",
        /* off rejected by the server's probe */
        "{\"chat_template\":\"'off'\",\"chat_template_caps\":{\"supports_reasoning_effort\":true,\"reasoning_effort_rejected\":[\"off\"]}}",
        /* no reasoning_effort support / older server without caps */
        "{\"chat_template\":\"'off'\",\"chat_template_caps\":{\"supports_reasoning_effort\":false}}",
        "{\"chat_template\":\"'off'\"}"};
    static const int want[] = {1, 0, 0, 0, 0};
    Conv *c = agent_chat(1, 100);
    Cfg h = *g;
    char *b;
    for (int i = 0; i < 5; i++)
    {
        J *r = json_parse(props[i]);
        CHECK(props_effort_off(r) == want[i]);
        j_free(r);
    }
    g_req_lim = 0;
    h.provider = 0;
    h.nothink = 1;
    strcpy(h.kwargs, "{\"reasoning_effort\":\"high\",\"x\":1}");
    g_effort_off = 1;
    b = build_request(c, &h);
    CHECK(valid_json(b));
    CHECK(strstr(b, "\"chat_template_kwargs\":{\"enable_thinking\":false,\"reasoning_effort\":\"off\",\"x\":1}") != NULL);
    free(b);
    g_effort_off = 0; /* other templates: as before, the user's kwargs pass through */
    b = build_request(c, &h);
    CHECK(strstr(b, "\"chat_template_kwargs\":{\"enable_thinking\":false,\"reasoning_effort\":\"high\",\"x\":1}") != NULL);
    free(b);
    g_effort_off = 1;
    h.nothink = 0; /* Think on: nothing added */
    b = build_request(c, &h);
    CHECK(strstr(b, "\"off\"") == NULL);
    free(b);
    g_effort_off = 0;
}
/* Think menu levels (setting effort): kwargs when the template takes reasoning_effort, a thinking budget when it does
   not, top-level reasoning_effort for OpenAI-compatible APIs */
static void t_levels(Cfg *g)
{
    Conv *c = agent_chat(1, 100);
    Cfg h = *g;
    char *b;
    J *r = json_parse("{\"chat_template\":\"'off'\",\"chat_template_caps\":{\"supports_reasoning_effort\":true,"
                      "\"reasoning_effort_levels\":[\"low\",\"high\",\"xhigh\",\"off\"],\"reasoning_effort_rejected\":[\"medium\"]}}");
    props_effort(r);
    j_free(r);
    CHECK(g_effort_caps == 1 && g_effort_off == 1);
    CHECK(!strcmp(g_effort_levels, "|low|high|xhigh|")); /* off is the menu's own item */
    g_req_lim = 0;
    h.provider = 0;
    h.nothink = 0;
    strcpy(h.kwargs, "{\"reasoning_effort\":\"low\",\"x\":1}");
    strcpy(h.effort, "xhigh");
    CHECK(effort_mode(&h) == 1);
    b = build_request(c, &h);
    CHECK(valid_json(b));
    CHECK(strstr(b, "\"chat_template_kwargs\":{\"enable_thinking\":true,\"reasoning_effort\":\"xhigh\",\"x\":1}") != NULL);
    CHECK(strstr(b, "reasoning_budget_tokens") == NULL);
    free(b);
    strcpy(h.effort, "medium"); /* not offered by this template: not sent, the user's kwargs as they are */
    CHECK(effort_mode(&h) == -1);
    b = build_request(c, &h);
    CHECK(strstr(b, "\"chat_template_kwargs\":{\"reasoning_effort\":\"low\",\"x\":1}") != NULL);
    free(b);
    h.nothink = 1; /* Off wins over a level */
    strcpy(h.effort, "xhigh");
    CHECK(effort_mode(&h) == 0);
    b = build_request(c, &h);
    CHECK(strstr(b, "\"enable_thinking\":false,\"reasoning_effort\":\"off\",\"x\":1}") != NULL);
    free(b);
    h.nothink = 0;
    h.kwargs[0] = 0;
    r = json_parse("{\"chat_template\":\"x\"}"); /* a template without reasoning_effort: a thinking budget */
    props_effort(r);
    j_free(r);
    CHECK(g_effort_caps == 0 && !strcmp(effort_levels(&h), EFFORT_STD));
    strcpy(h.effort, "medium");
    CHECK(effort_mode(&h) == 2);
    b = build_request(c, &h);
    CHECK(valid_json(b));
    CHECK(strstr(b, "\"reasoning_budget_tokens\":4096") != NULL);
    CHECK(strstr(b, "chat_template_kwargs") == NULL);
    free(b);
    strcpy(h.rbud, "500"); /* Settings > Think budget wins */
    b = build_request(c, &h);
    CHECK(strstr(b, "\"reasoning_budget_tokens\":500") != NULL && strstr(b, "4096") == NULL);
    free(b);
    h.rbud[0] = 0;
    h.provider = 1; /* OpenAI-compatible: top-level reasoning_effort, standard levels */
    CHECK(effort_mode(&h) == 3);
    b = build_request(c, &h);
    CHECK(valid_json(b));
    CHECK(strstr(b, "\"reasoning_effort\":\"medium\"") != NULL);
    CHECK(strstr(b, "chat_template_kwargs") == NULL && strstr(b, "reasoning_budget_tokens") == NULL);
    free(b);
    strcpy(h.effort, "xhigh");
    CHECK(effort_mode(&h) == -1);
    effort_reset();
}
/* a message sent between tool rounds (Node.mid) keeps the turn going: the reasoning before it is still sent back */
static void t_mid(Cfg *g)
{
    Conv *c = conv_new();
    Cfg h = *g;
    int at = add(c, c->root, ROLE_USER, "Fix the bug");
    char *b;
    at = add(c, at, ROLE_ASSIST, "");
    setstr(&c->n[at].reasoning, "PLAN_A");
    setstr(&c->n[at].tcalls, "[{\"id\":\"c1\",\"type\":\"function\",\"function\":{\"name\":\"read_file\",\"arguments\":\"{}\"}}]");
    at = add(c, at, ROLE_TOOL, "file text");
    setstr(&c->n[at].tcid, "c1");
    at = add(c, at, ROLE_USER, "also check the tests");
    g_req_lim = 0;
    h.provider = 0;
    h.keepthink = 1;
    c->n[at].mid = 0; /* an ordinary new message: a new turn, the old reasoning stays home */
    b = build_request(c, &h);
    CHECK(valid_json(b) && strstr(b, "PLAN_A") == NULL);
    free(b);
    c->n[at].mid = 1;
    b = build_request(c, &h);
    CHECK(valid_json(b) && strstr(b, "\"reasoning_content\":\"PLAN_A\"") != NULL);
    CHECK(strstr(b, "\"role\":\"tool\"") < strstr(b, "also check the tests")); /* after the tool result */
    free(b);
    conv_free(c);
}
/* a message sent while the model works (mid) does not start a new turn for tier 1 or fitting either: the task's
   results before it are not stubbed as "an earlier turn", and fitting never drops the task's own user message */
static Conv *mid_chat(int mid)
{
    Conv *c = conv_new();
    char *r = big('r', 3000), *q = big('q', 3000);
    int at = add(c, c->root, ROLE_USER, "Fix the bug in a.c");
    at = add(c, at, ROLE_ASSIST, "");
    setstr(&c->n[at].tcalls, "[{\"id\":\"c1\",\"type\":\"function\",\"function\":{\"name\":\"read_file\",\"arguments\":\"{\\\"path\\\":\\\"a.c\\\"}\"}}]");
    at = add(c, at, ROLE_TOOL, r);
    setstr(&c->n[at].tcid, "c1");
    setstr(&c->n[at].tname, "read_file");
    at = add(c, at, ROLE_USER, "also check the tests");
    c->n[at].mid = mid;
    at = add(c, at, ROLE_ASSIST, "");
    setstr(&c->n[at].tcalls, "[{\"id\":\"c2\",\"type\":\"function\",\"function\":{\"name\":\"read_file\",\"arguments\":\"{\\\"path\\\":\\\"t.c\\\"}\"}}]");
    at = add(c, at, ROLE_TOOL, q);
    setstr(&c->n[at].tcid, "c2");
    setstr(&c->n[at].tname, "read_file");
    free(r);
    free(q);
    return c;
}
static void t_midturn(Cfg *g)
{
    Conv *c;
    int *p, n;
    Cfg h = *g;
    char *b;
    c = mid_chat(1);
    ctx_elide_x(c, 1);
    n = conv_path(c, &p);
    CHECK(c->n[p[2]].role == ROLE_TOOL && c->n[p[2]].elided == 0); /* the task's own read stays */
    free(p);
    conv_free(c);
    c = mid_chat(0); /* an ordinary new message: the earlier turn's result is stubbed as before */
    ctx_elide_x(c, 1);
    n = conv_path(c, &p);
    CHECK(c->n[p[2]].elided == 1);
    free(p);
    conv_free(c);
    (void)n;
    /* fitting far over the budget: the task message is never dropped while the turn goes on */
    c = mid_chat(1);
    h.provider = 0;
    h.budget = 1;
    g_cpt = 3.0;
    g_req_lim = 1200; /* tiny: stubs and clips cannot make it fit */
    b = build_request(c, &h);
    CHECK(valid_json(b) && strstr(b, "Fix the bug in a.c") != NULL && g_req_fit_dropped == 0);
    free(b);
    g_req_lim = 0;
    conv_free(c);
}
/* the Template button's body: the same messages and tools as the next request, and fitting's remembered decisions
   are unchanged afterwards (it used to be built without the tools: smaller, so stubs were released) */
static void t_template(Cfg *g)
{
    Conv *c = agent_chat(6, 6000);
    Cfg h = *g;
    char *b, *tb, *tools = big('x', 9000);
    int fm[256], same = 1, nfit = 0, thin;
    size_t fc[256];
    {
        char *d = big('x', 8800);
        snprintf(tools, 9001, "[{\"type\":\"function\",\"function\":{\"name\":\"t\",\"description\":\"%s\"}}]", d);
        free(d);
    }
    CHECK(valid_json(tools));
    g_tools_json = tools;
    h.provider = 0;
    h.budget = 1;
    g_cpt = 3.0;
    g_req_lim = 9000; /* over budget with the tools: some results are stubbed or clipped */
    b = build_request(c, &h);
    for (int i = 0; i < c->cnt && i < 256; i++)
    {
        fm[i] = c->n[i].fitm;
        fc[i] = c->n[i].fitcap;
        nfit += fm[i] != 0;
    }
    thin = c->fit_thin;
    CHECK(nfit > 0);
    tb = build_template_body(c, &h);
    CHECK(valid_json(tb) && strstr(tb, "\"tools\":[") != NULL);
    for (int i = 0; i < c->cnt && i < 256; i++)
        same &= c->n[i].fitm == fm[i] && c->n[i].fitcap == fc[i];
    CHECK(same && c->fit_thin == thin);
    { /* and the messages are the ones the real request sends */
        const char *m1 = strstr(b, "\"messages\":"), *m2 = strstr(tb, "\"messages\":");
        const char *e1 = m1 ? strstr(m1, "],\"stream\"") : NULL, *e2 = m2 ? strstr(m2, "],\"tools\"") : NULL;
        CHECK(e1 && e2 && e1 - m1 == e2 - m2 && !memcmp(m1, m2, (size_t)(e1 - m1)));
    }
    free(b);
    free(tb);
    g_tools_json = NULL;
    g_req_lim = 0;
    free(tools);
    conv_free(c);
}
/* elided 2 ("its newer result follows below") only when the newer result can stand in for the older one */
static int rr_add(Conv *c, int at, const char *id, const char *res)
{
    char calls[200];
    snprintf(calls, sizeof calls, "[{\"id\":\"%s\",\"type\":\"function\",\"function\":{\"name\":\"read_file\",\"arguments\":\"{\\\"path\\\":\\\"a.c\\\"}\"}}]", id);
    at = add(c, at, ROLE_ASSIST, "");
    setstr(&c->n[at].tcalls, calls);
    at = add(c, at, ROLE_TOOL, res);
    setstr(&c->n[at].tcid, id);
    setstr(&c->n[at].tname, "read_file");
    return at;
}
static void t_repeat_stub(void)
{
    static const char *const later[] = {"Error: cannot read the file", "Not run: LlamaC Loop - about 40 KB read since your last save",
                                        "The user denied this tool call.", NULL};
    char *full = big('f', 3000), *cut = big('f', 1200);
    int *p, n, first;
    Conv *c;
    snprintf(cut + 1100, 100, "\n[output cut at 1100 of 3000 characters to fit the free context]");
    for (int k = 0; k < 5; k++)
    { /* one turn: read a.c, then the same call again with an unusable answer (k 0-3), or a usable one (k 4) */
        const char *again = k < 3 ? later[k] : k == 3 ? cut : full;
        c = conv_new();
        first = rr_add(c, add(c, c->root, ROLE_USER, "go"), "c1", full);
        rr_add(c, first, "c2", again);
        ctx_elide_x(c, 1);
        CHECK(c->n[first].elided == (k == 4 ? 2 : 0));
        n = conv_path(c, &p);
        free(p);
        conv_free(c);
    }
    (void)n;
    { /* an unusable newest copy does not hide a usable one in between */
        c = conv_new();
        first = rr_add(c, add(c, c->root, ROLE_USER, "go"), "c1", full);
        rr_add(c, rr_add(c, first, "c2", full), "c3", "Error: gone");
        ctx_elide_x(c, 1);
        CHECK(c->n[first].elided == 2);
        conv_free(c);
    }
    free(full);
    free(cut);
}
/* the research sub-agent's request */
static void t_subreq(Cfg *g)
{
    Cfg h = *g;
    char *b;
    const char *msgs = "[{\"role\":\"system\",\"content\":\"S\"},{\"role\":\"user\",\"content\":\"T\"}]";
    const char *tools = "[{\"type\":\"function\",\"function\":{\"name\":\"grep\",\"parameters\":{\"type\":\"object\"}}}]";
    h.provider = 0;
    strcpy(h.temp, "0.3");
    b = build_sub_request(&h, msgs, tools, 0, 1);
    CHECK(valid_json(b));
    CHECK(strstr(b, "\"tools\":[") && strstr(b, "\"id_slot\":1") && strstr(b, "\"temperature\":0.3"));
    CHECK(strstr(b, "tool_choice") == NULL && strstr(b, "timings_per_token") == NULL);
    free(b);
    b = build_sub_request(&h, msgs, tools, 1, -1);
    CHECK(valid_json(b));
    CHECK(strstr(b, "\"tool_choice\":\"none\"") && !strstr(b, "id_slot"));
    free(b);
    h.provider = 1;
    b = build_sub_request(&h, msgs, NULL, 0, 1);
    CHECK(valid_json(b));
    CHECK(strstr(b, "include_usage") && !strstr(b, "id_slot") && !strstr(b, "\"tools\""));
    free(b);
}
/* an assistant turn with one tool call; the result has `size` chars of ch */
static int call_r(Conv *c, int parent, const char *id, const char *name, const char *args, char ch, size_t size)
{
    SB t = {0};
    int a = add(c, parent, ROLE_ASSIST, ""), r;
    char *b = big(ch, size);
    sb_printf(&t, "[{\"id\":\"%s\",\"type\":\"function\",\"function\":{\"name\":\"%s\",\"arguments\":", id, name);
    sb_json(&t, args);
    sb_puts(&t, "}}]");
    setstr(&c->n[a].tcalls, t.p);
    free(t.p);
    r = add(c, a, ROLE_TOOL, b);
    free(b);
    setstr(&c->n[r].tcid, id);
    setstr(&c->n[r].tname, name);
    return r;
}
/* tier 1 (ctx_elide): repeated read-only calls in any turn, old results, old knowledge passages */
static void t_ctx_elide(Cfg *g)
{
    Conv *c = conv_new();
    int u1 = add(c, c->root, ROLE_USER, "Q1"), u2, k, r_a1, r_a2, r_b, r_mcp1, r_mcp2, r_small, r_grep1, r_grep2, r_a3;
    char *b;
    att_add(&c->n[u1], ATT_TEXT, "knowledge: guide.md, line 4", "kkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkkk", "");
    att_add(&c->n[u1], ATT_TEXT, "spec.txt", "the user's own file: never left out ssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssssss", "");
    r_a1 = call_r(c, u1, "c1", "read_file", "{\"path\":\"a.c\"}", 'a', 3000);
    r_mcp1 = call_r(c, r_a1, "c2", "srv__next_page", "{}", 'm', 3000);
    k = add(c, r_mcp1, ROLE_ASSIST, "Done.");
    u2 = add(c, k, ROLE_USER, "Q2");
    att_add(&c->n[u2], ATT_TEXT, "knowledge: guide.md, line 90", "the newest passage stays nnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnn", "");
    r_mcp2 = call_r(c, u2, "c3", "srv__next_page", "{}", 'M', 3000);
    r_grep1 = call_r(c, r_mcp2, "c4", "grep", "{\"pattern\":\"x\", \"path\":\"src\"}", 'g', 3000);
    r_a2 = call_r(c, r_grep1, "c5", "read_file", "{\"path\":\"a.c\"}", 'A', 3000);   /* same call as c1 */
    r_b = call_r(c, r_a2, "c6", "read_file", "{\"path\":\"b.c\"}", 'b', 3000);      /* other arguments */
    r_small = call_r(c, r_b, "c7", "read_file", "{\"path\":\"b.c\"}", 'z', 100);    /* repeats c6 */
    r_grep2 = call_r(c, r_small, "c8", "grep", "{\"path\":\"src\",\"pattern\":\"x\"}", 'G', 3000); /* other order: kept */
    r_a3 = call_r(c, r_grep2, "c9", "read_file", "{ \"path\" : \"a.c\" }", 'Q', 3000); /* blanks differ: same call */
    CHECK(ctx_elide(c) > 0);
    CHECK(c->n[r_a1].elided == 2);    /* an older turn, but a newer copy exists: points to it */
    CHECK(c->n[r_mcp1].elided == 1);  /* older turn: the usual stub */
    CHECK(c->n[r_mcp2].elided == 0);  /* MCP in the current turn: never deduplicated */
    CHECK(c->n[r_a2].elided == 2);    /* current turn: repeated by c9 */
    CHECK(c->n[r_b].elided == 2);     /* repeated by c7 (even a short newer result) */
    CHECK(c->n[r_small].elided == 0); /* the newest copy */
    CHECK(c->n[r_grep1].elided == 0 && c->n[r_grep2].elided == 0);
    CHECK(c->n[r_a3].elided == 0);
    CHECK(c->n[u1].att[0].elided == 1 && c->n[u1].att[1].elided == 0 && c->n[u2].att[0].elided == 0);
    CHECK(ctx_elide(c) == 0); /* once */
    g_req_lim = 0;
    b = build_request(c, g);
    CHECK(valid_json(b));
    CHECK(strstr(b, "the same call was made again later") != NULL);
    CHECK(strstr(b, "aaaaaaaaaa") == NULL && strstr(b, "AAAAAAAAAA") == NULL && strstr(b, "QQQQQQQQQQ") != NULL);
    CHECK(strstr(b, "kkkkkkkkkk") == NULL && strstr(b, "Passage left out") != NULL);
    CHECK(strstr(b, "never left out") != NULL && strstr(b, "newest passage stays") != NULL);
    CHECK(strstr(b, "MMMMMMMMMM") != NULL);
    dump("ctx_elide", b);
    free(b);
    conv_free(c);
}
/* the stub of a long old run_command result keeps its exit code and failure lines; short ones get the plain stub; the
   size estimate counts exactly the kept part */
static void t_stub_cmd(Cfg *g)
{
    Conv *c = conv_new();
    int u1 = add(c, c->root, ROLE_USER, "Build it"), a, r_long, r_short, u2;
    SB out = {0}, st = {0};
    char *b, *kept;
    int path[8];
    sb_puts(&out, "exit code: 2\n");
    for (int i = 0; i < 120; i++)
        sb_printf(&out, "compiling unit %d ok\n", i);
    sb_puts(&out, "src/a.c(5): error C2065: 'x': undeclared identifier\nBUILD FAILED\n");
    r_long = call_r(c, u1, "c1", "run_command", "{\"command\":\"build.bat\"}", 'x', 10);
    setstr(&c->n[r_long].content, out.p);
    r_short = call_r(c, r_long, "c2", "run_command", "{\"command\":\"dir\"}", 'x', 10);
    setstr(&c->n[r_short].content, "exit code: 1\nshort output that is still over six hundred characters "
                                    "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"
                                    "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"
                                    "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"
                                    "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"
                                    "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx");
    a = add(c, r_short, ROLE_ASSIST, "It failed.");
    u2 = add(c, a, ROLE_USER, "Fix it");
    (void)u2;
    CHECK(ctx_elide(c) > 0 && c->n[r_long].elided == 1 && c->n[r_short].elided == 1);
    g_req_lim = 0;
    b = build_request(c, g);
    CHECK(valid_json(b));
    CHECK(strstr(b, "Kept from it:\\nexit code: 2\\n  src/a.c(5): error C2065: 'x': undeclared identifier\\n  BUILD FAILED\\n") != NULL);
    CHECK(strstr(b, "compiling unit 7") == NULL); /* the rest is gone */
    CHECK(strstr(strstr(b, "Kept from it:") + 1, "Kept from it:") == NULL); /* only the long one */
    free(b);
    { /* the estimate: 250 + exactly the kept part */
        int n = 0;
        for (int k = r_long; k >= 0 && n < 8; k = c->n[k].parent)
            path[n++] = k;
        for (int i = 0; i < n / 2; i++)
        {
            int t = path[i];
            path[i] = path[n - 1 - i];
            path[n - 1 - i] = t;
        }
        tool_stub(&st, c, path, n - 1);
        kept = strstr(st.p, "\nKept from it:");
        CHECK(kept && tool_stub_est(&c->n[r_long]) == 250 + strlen(kept));
        CHECK(tool_stub_est(&c->n[r_short]) == 250);
    }
    free(st.p);
    free(out.p);
    conv_free(c);
}
/* request fitting keeps its earlier decisions while the request stays near the budget (the cached prefix) */
static void t_fit_sticky(Cfg *g)
{
    Conv *c = agent_chat(10, 9000);
    char *b1, *b2, *b3, *b4;
    int st1 = 0, st2 = 0;
    g->budget = 1;
    g_req_lim = 16384;
    g_cpt = 3.0;
    b1 = build_request(c, g);
    st1 = g_req_fit_elided;
    CHECK(st1 > 0);
    /* chars per token recalibrated after a reply (3.0 -> 3.36): a fresh plan needs one stub less (another prefix) */
    for (int i = 0; i < c->cnt; i++)
        c->n[i].fitm = 0;
    g_cpt = 3.36;
    b2 = build_request(c, g);
    CHECK(g_req_fit_elided == st1 - 1);
    free(b2);
    /* with the plan of 3.0 remembered, 3.36 sends the same text as 3.0 */
    for (int i = 0; i < c->cnt; i++)
        c->n[i].fitm = 0;
    g_cpt = 3.0;
    free(build_request(c, g));
    g_cpt = 3.36;
    b2 = build_request(c, g);
    st2 = g_req_fit_elided;
    CHECK(st2 == st1 && !strcmp(b1, b2));
    g_cpt = 6.0; /* plenty of room now: stubs are released, newest first */
    b3 = build_request(c, g);
    CHECK(g_req_fit_elided < st1);
    CHECK(strstr(b3, "ffffffffff") != NULL);
    g_cpt = 3.0;
    b4 = build_request(c, g); /* fresh plan again: the same as the first */
    CHECK(!strcmp(b1, b4));
    free(b1), free(b2), free(b3), free(b4);
    conv_free(c);
    /* clip sizes are multiples of FIT_Q: a little more room gives the same text */
    {
        Conv *d = agent_chat(1, 200000);
        size_t cp1;
        g_cpt = 3.0;
        b1 = build_request(d, g);
        for (int i = 0; i < d->cnt; i++)
            if (d->n[i].role == ROLE_TOOL)
                cp1 = d->n[i].fitcap;
        CHECK(g_req_fit_clipped == 1 && cp1 % FIT_Q == 0);
        g_cpt = 3.05; /* more room: the remembered clip is kept */
        b2 = build_request(d, g);
        CHECK(!strcmp(b1, b2));
        free(b2);
        for (int i = 0; i < d->cnt; i++)
            d->n[i].fitm = 0; /* no memory: the rounding alone keeps the text for small changes */
        g_cpt = 2.97;
        b2 = build_request(d, g);
        CHECK(!strcmp(b1, b2));
        free(b1), free(b2);
        conv_free(d);
    }
    g_req_lim = 0;
    g_cpt = 3.0;
}
/* the reply reserve grows with the model's long replies, never below the fixed one */
static void t_pred(Cfg *g)
{
    int base;
    strcpy(g->model, "m1");
    pred_note("m1", 0);
    base = reply_reserve(g, 32768);
    CHECK(base == 4096 && pred_reserve("m1", 32768) == 0);
    pred_note("m1", 1000);
    CHECK(reply_reserve(g, 32768) == base); /* short replies: no change */
    pred_note("m1", 8000);
    CHECK(pred_reserve("m1", 32768) == 9000 && reply_reserve(g, 32768) == 9000);
    pred_note("m1", 50000);
    CHECK(reply_reserve(g, 32768) == 32768 / 2); /* at most half the context */
    for (int i = 0; i < PRED_N; i++)
        pred_note("m1", 100); /* the long ones age out */
    CHECK(reply_reserve(g, 32768) == base);
    pred_note("m1", 8000);
    CHECK(pred_reserve("m2", 32768) == 0); /* another model */
    strcpy(g->maxtok, "2000");
    CHECK(reply_reserve(g, 32768) == 2000); /* max_tokens set: the server stops there */
    g->maxtok[0] = 0;
    pred_note("other", 0);
    g->model[0] = 0;
}
/* saved reply lengths: a model switch / restart loads them, every note saves them oldest first */
static int t_ps_v[PRED_N], t_ps_n;
static char t_ps_model[64];
static int t_ps_load(const char *model, int *v, int n)
{
    if (strcmp(model, t_ps_model))
        return 0;
    for (int i = 0; i < t_ps_n && i < n; i++)
        v[i] = t_ps_v[i];
    return t_ps_n < n ? t_ps_n : n;
}
static void t_ps_save(const char *model, const int *v, int n)
{
    snprintf(t_ps_model, sizeof t_ps_model, "%s", model);
    memcpy(t_ps_v, v, (size_t)n * sizeof *v);
    t_ps_n = n;
}
static void t_pred_saved(void)
{
    g_pred_load = t_ps_load;
    g_pred_save = t_ps_save;
    t_ps_model[0] = 0;
    pred_note("ps1", 5000);
    pred_note("ps1", 7000);
    CHECK(!strcmp(t_ps_model, "ps1") && t_ps_n == 2 && t_ps_v[0] == 5000 && t_ps_v[1] == 7000);
    pred_note("ps2", 0); /* another model: ps1's values are read from the saved ones */
    CHECK(pred_reserve("ps1", 65536) == 7000 + 7000 / 8 && pred_reserve("ps2", 65536) == 0);
    pred_note("ps1", 0); /* back (or a restart): loaded */
    CHECK(pred_reserve("ps1", 65536) == 7875);
    for (int i = 0; i < PRED_N - 1; i++)
        pred_note("ps1", 100);
    CHECK(t_ps_n == PRED_N && t_ps_v[0] == 7000 && t_ps_v[PRED_N - 1] == 100); /* 5000 was the oldest: gone */
    pred_note("ps1", 100);
    CHECK(pred_reserve("ps1", 65536) == 112); /* 7000 aged out too */
    g_pred_load = NULL;
    g_pred_save = NULL;
    pred_note("other", 0);
}
/* finish_reason "length": out of context, or Max tokens */
static void t_ctx_full(void)
{
    CHECK(reply_ctx_full(40000, 25500, 65536, 0));   /* ran into the context */
    CHECK(!reply_ctx_full(20000, 4096, 65536, 0));   /* cut by the server's own limit, far from the context */
    CHECK(!reply_ctx_full(40000, 25500, 65536, 25500)); /* reached Max tokens */
    CHECK(reply_ctx_full(40000, 25000, 65536, 30000));  /* Max tokens set but not reached */
    CHECK(reply_ctx_full(3000, 900, 4096, 0));       /* small context: 256 tokens slack */
    CHECK(!reply_ctx_full(0, 900, 4096, 0) && !reply_ctx_full(3000, 900, 0, 0));
    CHECK(pred_ctx_full(20000) == 30000);
}
/* API "prompt too long" errors: recognised, limit read where the message names it */
static void t_overflow(void)
{
    int lim;
    CHECK(api_ctx_overflow("This model's maximum context length is 128000 tokens. However, your messages resulted in 130512 tokens. "
                           "Please reduce the length of the messages.", &lim) && lim == 128000);
    CHECK(api_ctx_overflow("This endpoint's maximum context length is 131072 tokens. However, you requested about 158914 tokens "
                           "(126914 of text input, 32000 in the output).", &lim) && lim == 131072);
    CHECK(api_ctx_overflow("prompt is too long: 210000 tokens > 200000 maximum", &lim) && lim == 200000);
    CHECK(api_ctx_overflow("The input token count (1200000) exceeds the maximum number of tokens allowed (1048576).", &lim) &&
          lim == 1048576);
    CHECK(api_ctx_overflow("Input exceeds the context window of 1,000,000 tokens", &lim) && lim == 1000000);
    CHECK(api_ctx_overflow("HTTP 400: context_length_exceeded", &lim) && lim == 0); /* recognised, no number */
    CHECK(api_ctx_overflow("the request exceeds the available context size, try increasing it", &lim) && lim == 0);
    CHECK(api_ctx_overflow("request (8451 tokens) exceeds the available context size (8192 tokens), try increasing it", &lim) &&
          lim == 8192); /* Ollama 0.40.6 /v1 (measured) */
    /* not the context */
    CHECK(!api_ctx_overflow("Request too large for gpt-4o in organization org-x on tokens per min (TPM): Limit 30000, "
                            "Requested 45000.", &lim));
    CHECK(!api_ctx_overflow("max_tokens is too large: 50000. This model supports at most 16384 completion tokens", &lim));
    CHECK(!api_ctx_overflow("Incorrect API key provided", &lim) && lim == 0);
    CHECK(!api_ctx_overflow("", &lim) && !api_ctx_overflow(NULL, &lim));
}
/* fitting clips command output like tool_cap: the end and the first failure line stay */
static void t_fit_cmd(Cfg *g)
{
    Conv *c = conv_new();
    SB log = {0};
    int u = add(c, c->root, ROLE_USER, "build it"), r;
    char *b;
    for (int i = 0; i < 6000; i++)
    {
        if (i == 3000)
            sb_puts(&log, "parser.c(77): error C2143: syntax error: missing ';'\n");
        sb_printf(&log, "compiling unit %d ok\n", i);
    }
    sb_puts(&log, "BUILD FAILED\n");
    r = call_r(c, u, "c1", "run_command", "{\"command\":\"build.bat\"}", 'x', 1);
    setstr(&c->n[r].content, log.p);
    g->budget = 1;
    g_cpt = 3.0;
    g_req_lim = 16384;
    b = build_request(c, g);
    CHECK(valid_json(b) && g_req_fit_clipped == 1);
    CHECK(strstr(b, "error C2143") != NULL);
    CHECK(strstr(b, "BUILD FAILED") != NULL && strstr(b, "compiling unit 0 ok") != NULL);
    free(b);
    free(log.p);
    g_req_lim = 0;
    conv_free(c);
}
/* parallel_tool_calls: only with the setting on, tools sent, llama-server whose template supports it, and not with
   tool_choice none */
static void t_ptc(Cfg *g0)
{
    Cfg g = *g0;
    Conv *c = agent_chat(1, 100);
    char *b;
    g_tools_json = "[{\"type\":\"function\",\"function\":{\"name\":\"read_file\",\"parameters\":{}}}]";
    g.ptc = 1;
    g_ptc_caps = 1;
    b = build_request(c, &g);
    CHECK(strstr(b, "\"parallel_tool_calls\":true") != NULL);
    free(b);
    b = build_sub_request(&g, "[]", g_tools_json, 0, -1);
    CHECK(strstr(b, "\"parallel_tool_calls\":true") != NULL);
    free(b);
    b = build_sub_request(&g, "[]", g_tools_json, 1, -1); /* the final report: tool_choice none */
    CHECK(!strstr(b, "parallel_tool_calls"));
    free(b);
    g_req_notools = 1;
    b = build_request(c, &g);
    CHECK(!strstr(b, "parallel_tool_calls") && strstr(b, "\"tool_choice\":\"none\""));
    free(b);
    g_req_notools = 0;
    g_ptc_caps = 0; /* the template does not support it */
    b = build_request(c, &g);
    CHECK(!strstr(b, "parallel_tool_calls"));
    free(b);
    g_ptc_caps = 1;
    g.provider = 1; /* OpenAI-compatible: their default already allows several calls */
    b = build_request(c, &g);
    CHECK(!strstr(b, "parallel_tool_calls"));
    free(b);
    g.provider = 0;
    g.ptc = 0;
    b = build_request(c, &g);
    CHECK(!strstr(b, "parallel_tool_calls"));
    free(b);
    g_tools_json = NULL;
    b = build_request(c, g0); /* no tools */
    CHECK(!strstr(b, "parallel_tool_calls"));
    free(b);
    g_ptc_caps = 0;
    conv_free(c);
}

static void t_effort_levels(void)
{ /* levels from a template that /props does not list (Bonsai), and from the error a wrong level gets */
    char o[128];
    const char *bonsai =
        "{%- set reasoning_instructions = '' %}\n{%- if enable_thinking is undefined or enable_thinking is true %}\n"
        "    {%- set resolved_reasoning_effort = reasoning_effort|default('xhigh') %}\n"
        "    {%- if resolved_reasoning_effort not in ('xhigh', 'medium', 'low') %}\n"
        "        {{- raise_exception('Unexpected reasoning effort ' ~ reasoning_effort ~ '. Supported types are xhigh (default), medium, and low.') }}\n"
        "    {%- endif %}\n    {%- if resolved_reasoning_effort == 'xhigh' %}\n"
        "    {%- elif resolved_reasoning_effort == 'low' %}\n    {%- endif %}\n{%- endif %}\n";
    CHECK(effort_levels_from_template(bonsai, o, sizeof o) > 0 && !strcmp(o, "|low|medium|xhigh|"));
    CHECK(effort_levels_from_template("{% if reasoning_effort == \"high\" %}x{% elif reasoning_effort in [\"low\", \"off\"] %}", o, sizeof o) &&
          !strcmp(o, "|low|high|"));
    CHECK(!effort_levels_from_template("{% if message.role == 'assistant' %}{{ reasoning_effort }}{% endif %}", o, sizeof o) && !o[0]);
    CHECK(effort_levels_from_error("\n------------\nWhile executing CallExpression at line 49, column 28 in source:\n...', 'low') %}\xe2\x86\xb5"
                                   "        {{- raise_exception('Unexpected reasoning effort ' ~ reason...\n          ^\nError: Jinja Exception: "
                                   "Unexpected reasoning effort high. Supported types are xhigh (default), medium, and low.", o, sizeof o) &&
          !strcmp(o, "|low|medium|xhigh|"));
    CHECK(!effort_levels_from_error("Unexpected reasoning effort high.", o, sizeof o));
    CHECK(!effort_levels_from_error("Supported types are a, b and c.", o, sizeof o)); /* not about reasoning effort */
    CHECK(effort_levels_from_error("Invalid reasoning_effort 'x'. Supported values are: 'low', 'medium' or 'high'", o, sizeof o) &&
          !strcmp(o, "|low|medium|high|"));
}
static void t_node_prompt(void)
{ /* the original prompt: the typed text and every long paste, never a file the user attached */
    Conv *c = conv_new();
    int u = add(c, c->root, ROLE_USER, "Fix this:");
    SB s = {0};
    att_add(&c->n[u], ATT_TEXT, PASTE_ATT_NAME, "long pasted text", "text/plain");
    att_add(&c->n[u], ATT_TEXT, "spec.txt", "a file", "text/plain");
    att_add(&c->n[u], ATT_TEXT, PASTE_ATT_NAME, "second paste", "text/plain");
    node_prompt(&s, &c->n[u]);
    CHECK(!strcmp(sbs(&s), "Fix this:\n\nlong pasted text\n\nsecond paste"));
    free(s.p);
    s.p = NULL;
    s.n = s.cap = 0;
    setstr(&c->n[u].content, "");
    node_prompt(&s, &c->n[u]); /* only a paste: no blank lines before it */
    CHECK(!strcmp(sbs(&s), "long pasted text\n\nsecond paste"));
    free(s.p);
    conv_free(c);
}
/* Settings values: range checks (load and Settings OK), whole-number check, key over plain http */
static void t_settings_checks(void)
{
    Cfg d;
    cfg_defaults(&d);
    d.ctx_limit = 500;
    d.compact_pct = 10;
    d.kbtop = 99;
    d.keepthink = 7;
    d.loop_pct = 95;
    d.loop_max = -3;
    d.kvmax = -1;
    cfg_clamp(&d);
    CHECK(d.ctx_limit == 0 && d.compact_pct == 30 && d.kbtop == 12 && d.keepthink == 2);
    CHECK(d.loop_pct == 90 && d.loop_max == 20 && d.kvmax == 0);
    d.compact_pct = 0;
    d.ctx_limit = 65536;
    d.kbtop = -2;
    d.keepthink = -1;
    cfg_clamp(&d);
    CHECK(d.compact_pct == 0 && d.ctx_limit == 65536 && d.kbtop == 0 && d.keepthink == 0);
    CHECK(cfg_int_ok("") && cfg_int_ok("  ") && cfg_int_ok("0") && cfg_int_ok(" 65536 ") && cfg_int_ok("-5") && cfg_int_ok("+7"));
    CHECK(!cfg_int_ok("abc") && !cfg_int_ok("12a") && !cfg_int_ok("1 2") && !cfg_int_ok("-") && !cfg_int_ok("1.5"));
    CHECK(!cfg_int_ok("1234567890")); /* would overflow int */
    /* exposed: not https and a public host */
    CHECK(url_key_exposed("http://api.openai.com/v1"));
    CHECK(url_key_exposed("api.openai.com/v1")); /* no scheme = http */
    CHECK(url_key_exposed("http://8.8.8.8:8080"));
    CHECK(url_key_exposed("http://[2001:db8::1]:8080/v1"));
    CHECK(url_key_exposed("http://user:pw@example.com/v1"));
    CHECK(url_key_exposed("http://172.32.0.1"));
    CHECK(!url_key_exposed("https://api.openai.com/v1"));
    CHECK(!url_key_exposed("HTTPS://openrouter.ai/api/v1"));
    CHECK(!url_key_exposed("http://127.0.0.1:8080"));
    CHECK(!url_key_exposed("http://localhost:11434"));
    CHECK(!url_key_exposed("192.168.0.26:11434"));
    CHECK(!url_key_exposed("http://10.1.2.3"));
    CHECK(!url_key_exposed("http://172.20.0.5:8080"));
    CHECK(!url_key_exposed("http://100.101.1.2:8080")); /* carrier / VPN range */
    CHECK(!url_key_exposed("http://[::1]:8080"));
    CHECK(!url_key_exposed("http://[fe80::1]:8080"));
    CHECK(!url_key_exposed("http://[fd00::5]/v1"));
    CHECK(!url_key_exposed("http://gpu-box:8080")); /* a LAN name without a dot */
    CHECK(!url_key_exposed("http://gpu.local:8080"));
    CHECK(!url_key_exposed("http://srv.home.arpa"));
    CHECK(!url_key_exposed(""));
    CHECK(url_key_exposed("http://[fd::1]:8080"));      /* 00fd::1: not a private (ULA) address */
    CHECK(url_key_exposed("http://[fe8::1]/v1"));       /* 0fe8::1: not link-local */
    CHECK(!url_key_exposed("http://[FD12:3456::1]/v1")); /* case ignored */
    CHECK(!url_key_exposed("http://[::ffff:10.0.0.1]:8080"));
    CHECK(url_key_exposed("http://[::ffff:8.8.8.8]:8080"));
}
/* file changes the user undid: said once, with the message sent after it, and the same bytes from then on */
static void t_undone(Cfg *g)
{
    Conv *c = agent_chat(1, 100);
    char *b, *b2, *b3, *e, *note, *q;
    size_t ch;
    g_req_lim = 0;
    b = build_request(c, g);
    CHECK(!strstr(b, "The user undid"));
    add(c, c->leaf, ROLE_USER, "Go on");
    ch = node_chars(&c->n[c->leaf]);
    setstr(&c->n[c->leaf].undone, "- src\\app.c\n- new.txt" UNDONE_GONE "\n");
    CHECK(node_chars(&c->n[c->leaf]) > ch + 200); /* counted when fitting */
    strcpy(g->remind, "Be brief.");
    b2 = build_request(c, g);
    CHECK(valid_json(b2));
    e = strstr(b, "],\"stream\"");
    CHECK(e && !strncmp(b2, b, (size_t)(e - b))); /* the cached prefix stays */
    note = strstr(b2, "<note>The user undid your changes to these files.");
    q = strstr(b2, "Go on");
    CHECK(note && q && note > q && strstr(note, "- src\\\\app.c\\n- new.txt (you had created it") && strstr(note, "<reminder>"));
    add(c, c->leaf, ROLE_ASSIST, "ok");
    add(c, c->leaf, ROLE_USER, "Next");
    b3 = build_request(c, g);
    CHECK(count_of(b3, "The user undid") == 1 && strstr(b3, "Next\\n\\n<reminder>"));
    e = strstr(b2, "],\"stream\"");
    CHECK(e && !strncmp(b3, b2, (size_t)(e - b2)));
    g->remind[0] = 0;
    free(b);
    free(b2);
    free(b3);
    conv_free(c);
}
int main(int argc, char **argv)
{
    t_effort_levels();
    t_node_prompt();
    Cfg g;
    cfg_defaults(&g);
    g_out = argc > 1 ? argv[1] : NULL;
    t_charts(&g);
    g.charts = 0; /* the other tests measure request sizes without it */
    t_plain(&g);
    t_elided(&g);
    t_agents(&g);
    t_long_sys(&g);
    t_reminder(&g);
    t_rootnote(&g);
    t_undone(&g);
    t_fit(&g);
    t_logprobs(&g);
    t_prefill(&g);
    t_tool_image(&g);
    t_nothink(&g);
    t_compat(&g);
    t_keepthink(&g);
    t_keepauto(&g);
    t_midturn(&g);
    t_template(&g);
    t_repeat_stub();
    t_digest(&g);
    t_effort(&g);
    t_levels(&g);
    t_subreq(&g);
    t_mid(&g);
    t_ctx_elide(&g);
    t_stub_cmd(&g);
    t_fit_sticky(&g);
    t_pred(&g);
    t_pred_saved();
    t_ctx_full();
    t_fit_cmd(&g);
    t_summary_req(&g);
    t_summary_keep(&g);
    t_elide_dry();
    t_urls();
    t_settings_checks();
    t_keymap();
    t_ptc(&g);
    t_overflow();
    t_ollama_url();
    t_ollama_maxtok(&g);
    t_strata_request(&g);
    t_key_used();
    t_provider();
    t_model_short();
    printf("%d checks, %d failed\n", runs, fails);
    return fails != 0;
}
