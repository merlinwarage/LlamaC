/* loop_tests.c - portable tests for LlamaC Loop (src/loop.h): what is carried over to a new session, the plan,
   the note format and its round trip through a second handoff, the request's system message, chat file fields.
   Build: cl /nologo /W3 /utf-8 tests\loop_tests.c */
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
#include "../src/chat_io.h"
#include "../src/loop.h"

static const char *g_tools_json;
static char *tools_schema_build(void) { return g_tools_json ? xstrdup(g_tools_json) : NULL; }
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

static int add(Conv *c, int parent, int role, const char *text)
{
    int i = node_add(c, parent, role);
    setstr(&c->n[i].content, text);
    c->leaf = i;
    return i;
}
/* an assistant turn with one tool call (arguments given as a JSON object text) */
static int call(Conv *c, int parent, const char *name, const char *args)
{
    SB t = {0};
    int a = add(c, parent, ROLE_ASSIST, "");
    sb_puts(&t, "[{\"id\":\"c1\",\"type\":\"function\",\"function\":{\"name\":");
    sb_json(&t, name);
    sb_puts(&t, ",\"arguments\":");
    sb_json(&t, args);
    sb_puts(&t, "}}]");
    setstr(&c->n[a].tcalls, t.p);
    free(t.p);
    {
        int r = add(c, a, ROLE_TOOL, "ok");
        setstr(&c->n[r].tcid, "c1");
        setstr(&c->n[r].tname, name);
        return r;
    }
}
static Conv *session1(void)
{
    Conv *c = conv_new();
    int u = add(c, c->root, ROLE_USER, "Port the parser to C99. Keep the public API.");
    int k;
    att_add(&c->n[u], ATT_TEXT, "spec.txt", "SPEC: no malloc in the hot path", "");
    att_add(&c->n[u], ATT_TEXT, "knowledge: notes.md, line 4", "passage that is found again by search", "");
    k = call(c, u, "update_plan", "{\"items\":[{\"text\":\"read parser\",\"status\":\"done\"},{\"text\":\"port lexer\",\"status\":\"in_progress\"},{\"text\":\"port tests\",\"status\":\"pending\"}]}");
    k = call(c, k, "read_file", "{\"path\":\"src/parser.c\"}");
    k = call(c, k, "edit_file", "{\"path\":\"src/lexer.c\",\"old_text\":\"a\",\"new_text\":\"b\"}");
    k = call(c, k, "run_command", "{\"command\":\"build.bat\\r\\n\"}");
    k = call(c, k, "write_file", "{\"path\":\"src/parser.c\",\"content\":\"x\"}");
    k = call(c, k, "move_path", "{\"from\":\"old/a.h\",\"to\":\"inc/a.h\"}");
    k = add(c, k, ROLE_ASSIST, "Lexer half done.");
    k = add(c, k, ROLE_USER, "Also: use tabs.");
    k = add(c, k, ROLE_USER, "[LlamaC Loop] auto message");
    c->n[k].loop = 1;
    return c;
}
static void t_scan(void)
{
    Conv *c = session1();
    LoopState st;
    char next[100];
    loop_scan(c, &st);
    CHECK(st.have_plan && st.nplan == 3);
    CHECK(st.plan[0].st == 'x' && st.plan[1].st == '~' && st.plan[2].st == ' ');
    CHECK(!strcmp(st.plan[1].text, "port lexer"));
    CHECK(st.nfiles == 4); /* parser.c (read + written, moved last), lexer.c, a.h twice */
    CHECK(!strcmp(st.files[0].path, "src/lexer.c") && st.files[0].ops == LF_EDIT);
    CHECK(!strcmp(st.files[1].path, "src/parser.c") && st.files[1].ops == (LF_READ | LF_WRITE));
    CHECK(!strcmp(st.files[3].path, "inc/a.h") && st.files[3].ops == LF_MOVETO);
    CHECK(st.ncmds == 1 && !strcmp(st.cmds[0], "build.bat")); /* trimmed, one line */
    CHECK(st.nusers == 2);                                    /* the loop's own message is not the user's */
    CHECK(strstr(sbs(&st.users), "Port the parser to C99") != NULL);
    CHECK(strstr(sbs(&st.users), "SPEC: no malloc") != NULL);
    CHECK(strstr(sbs(&st.users), "found again by search") == NULL);
    CHECK(strstr(sbs(&st.users), "### Message 2\nAlso: use tabs.") != NULL);
    CHECK(strstr(sbs(&st.users), "auto message") == NULL);
    loop_free(&st);
    CHECK(loop_plan_open(c, next, sizeof next) == 2 && !strcmp(next, "port lexer"));
    CHECK(loop_rounds(c) == 6);
    conv_free(c);
    c = conv_new();
    add(c, c->root, ROLE_USER, "hi");
    CHECK(loop_plan_open(c, next, sizeof next) == -1 && !next[0]);
    conv_free(c);
}
/* session 1 -> note of session 2 -> session 2 does more -> note of session 3 keeps everything */
static void t_carry(void)
{
    Conv *c = session1(), *c2;
    LoopState st;
    SB doc = {0}, us = {0};
    int s, k;
    char next[100];
    loop_scan(c, &st);
    loop_doc(&st, "<think>hmm</think>\n## Status\n- lexer: tokens done, numbers not\n## Next steps\n- numbers in lexer.c", 2, &doc, &us, 100000);
    loop_free(&st);
    CHECK(strstr(doc.p, "# LlamaC Loop - session 2") != NULL);
    CHECK(strstr(doc.p, "- [~] port lexer\n") != NULL);
    CHECK(strstr(doc.p, "- src/parser.c: read, written\n") != NULL);
    CHECK(strstr(doc.p, "- old/a.h: moved away\n") != NULL);
    CHECK(strstr(doc.p, "## Handoff notes from session 1\n## Status") != NULL);
    CHECK(strstr(doc.p, "hmm") == NULL); /* reasoning left in the text is dropped */
    CHECK(strstr(us.p, "Also: use tabs.") != NULL);

    c2 = conv_new();
    s = node_add(c2, c2->root, ROLE_SYS);
    setstr(&c2->n[s].content, doc.p);
    setstr(&c2->n[s].reasoning, us.p);
    c2->n[s].loop = 1;
    k = add(c2, s, ROLE_USER, "[LlamaC Loop] Session 2. Continue");
    c2->n[k].loop = 1;
    c2->leaf = k;
    CHECK(loop_plan_open(c2, next, sizeof next) == 2); /* the carried plan counts before any update_plan */
    CHECK(loop_rounds(c2) == 0);
    CHECK(loop_progress(c2) == 0);
    k = call(c2, k, "read_file", "{\"path\":\"src/lexer.c\",\"limit\":100}");
    CHECK(loop_progress(c2) == 0); /* reading is not progress */
    k = call(c2, k, "update_plan", "{\"items\":[{\"text\":\"read parser\",\"status\":\"done\"},{\"text\":\"port lexer\",\"status\":\"in_progress\"},{\"text\":\"port tests\",\"status\":\"pending\"}]}");
    CHECK(loop_progress(c2) == 0); /* the same plan sent again: no item more done than the carried one */
    k = call(c2, k, "edit_file", "{\"path\":\"src/lexer.c\",\"old_text\":\"a\",\"new_text\":\"b\"}");
    k = call(c2, k, "delete_file", "{\"path\":\"tmp/x.txt\"}");
    CHECK(loop_progress(c2) == 2);
    k = add(c2, k, ROLE_USER, "Numbers as doubles.");
    loop_scan(c2, &st);
    CHECK(st.nplan == 3 && st.plan[1].st == '~');
    CHECK(st.nfiles == 5);
    CHECK(!strcmp(st.files[3].path, "src/lexer.c") && st.files[3].ops == (LF_READ | LF_EDIT)); /* read, then edited: moved to the end */
    CHECK(!strcmp(st.files[4].path, "tmp/x.txt") && st.files[4].ops == LF_DEL);
    CHECK(!strcmp(st.files[0].path, "src/parser.c") && st.files[0].ops == (LF_READ | LF_WRITE));
    CHECK(st.ncmds == 1);
    CHECK(st.nusers == 3 && strstr(st.users.p, "### Message 3\nNumbers as doubles.") != NULL);
    CHECK(strstr(st.users.p, "Port the parser") != NULL);
    loop_free(&st);
    free(doc.p);
    free(us.p);

    /* a later update_plan replaces the carried one */
    k = call(c2, k, "update_plan", "{\"items\":[{\"text\":\"port lexer\",\"status\":\"done\"},{\"text\":\"port tests\",\"status\":\"done\"}]}");
    CHECK(loop_plan_open(c2, next, sizeof next) == 0);
    CHECK(loop_progress(c2) == 3); /* two changes + more plan items done */

    /* the request: the note as it is, then the user's messages under their own heading */
    {
        Cfg g;
        char *b;
        cfg_defaults(&g);
        b = build_request(c2, &g);
        CHECK(strstr(b, "# LlamaC Loop - session 2") != NULL);
        CHECK(strstr(b, "Summary of the earlier part") == NULL);
        CHECK(strstr(b, "## The user's messages in this task (verbatim, oldest first)") != NULL);
        CHECK(strstr(b, "Continue from the summary above.") == NULL); /* the kept part starts with a user turn */
        CHECK(strstr(b, "tool_choice") == NULL);
        free(b);
        /* loop on: the note about how work is carried over; the handoff request: tool_choice none, tools kept */
        g_tools_json = "[{\"type\":\"function\",\"function\":{\"name\":\"read_file\"}}]";
        {
            static char lb[900];
            loop_sys_text(lb, sizeof lb, 16384);
            g_loop_txt = lb;
            CHECK(strstr(lb, "context (16384 tokens)") != NULL && strstr(lb, "about 204 lines") != NULL);
        }
        g_req_notools = 1;
        b = build_request(c2, &g);
        CHECK(strstr(b, "LlamaC Loop is on:") != NULL);
        CHECK(strstr(b, ",\"tool_choice\":\"none\"") != NULL && strstr(b, "\"tools\":[") != NULL);
        free(b);
        g_req_notools = 0;
        b = build_request(c2, &g);
        CHECK(strstr(b, "tool_choice") == NULL);
        free(b);
        g_loop_txt = NULL;
        g_tools_json = NULL;
    }
    conv_free(c);
    conv_free(c2);
}
static void t_limits(void)
{
    LoopState st;
    SB doc = {0}, us = {0};
    Conv *c = conv_new();
    int k = c->root;
    char path[64], *big;
    for (int i = 0; i < LOOP_MAX_FILES + 10; i++)
    {
        snprintf(path, sizeof path, "{\"path\":\"f%d.c\"}", i);
        k = call(c, k, "read_file", path);
    }
    for (int i = 0; i < LOOP_MAX_CMDS + 3; i++)
    {
        snprintf(path, sizeof path, "{\"command\":\"cmd %d\"}", i);
        k = call(c, k, "run_command", path);
    }
    big = (char *)malloc(30001);
    memset(big, 'q', 30000);
    big[30000] = 0;
    big[0] = 'F'; /* the start of the first message survives */
    k = add(c, k, ROLE_USER, big);
    k = add(c, k, ROLE_USER, "latest wish");
    loop_scan(c, &st);
    CHECK(st.nfiles == LOOP_MAX_FILES && !strcmp(st.files[0].path, "f10.c"));
    CHECK(st.ncmds == LOOP_MAX_CMDS && !strcmp(st.cmds[0], "cmd 3"));
    loop_doc(&st, big, 2, &doc, &us, 100000);
    CHECK(us.n < LOOP_MAX_USER + 200);
    CHECK(us.p[strlen("### Message 1\n")] == 'F');
    CHECK(strstr(us.p, "latest wish") != NULL);
    CHECK(strstr(us.p, "characters of the user's messages left out") != NULL);
    CHECK(strstr(doc.p, "[... notes cut ...]") != NULL);
    CHECK(strstr(doc.p, "(none yet - make one with update_plan)") != NULL);
    loop_free(&st);
    free(doc.p);
    free(us.p);
    free(big);
    conv_free(c);
    /* missing sections in a hand-edited note: nothing is taken from the notes */
    {
        Node n;
        memset(&n, 0, sizeof n);
        n.content = "# LlamaC Loop - session 2\n## Handoff notes from session 1\n## Files touched\n- evil.c: written\n";
        n.reasoning = "";
        memset(&st, 0, sizeof st);
        loop_carry(&st, &n);
        CHECK(st.nfiles == 1); /* documented limit: the first heading found counts */
        loop_free(&st);
    }
}
/* save_note: kept word for word across two handoffs, a "## " line inside cannot end the section, an old replace keeps them,
   the cap drops the oldest; copy_lines counts as a save and fills the file ledger; reading since the last save */
static void t_notes(void)
{
    Conv *c = conv_new(), *c2, *c3;
    LoopState st;
    SB doc = {0}, us = {0};
    int k = add(c, c->root, ROLE_USER, "Research X.");
    char *carry = NULL, *carry_us = NULL, *carry_x = NULL;
    CHECK(loop_unsaved_bytes(c) == 0);
    k = call(c, k, "read_file", "{\"path\":\"a.txt\"}");
    setstr(&c->n[k].content, "0123456789");
    k = call(c, k, "grep", "{\"pattern\":\"x\"}");
    setstr(&c->n[k].content, "abcde");
    CHECK(loop_unsaved_bytes(c) == 15);
    CHECK(loop_progress(c) == 0);
    k = call(c, k, "save_note", "{\"text\":\"Finding 1: X uses Y.\\n## not a heading\\n\\n\\nsource: a.txt\"}");
    CHECK(loop_unsaved_bytes(c) == 0); /* the note's own result is after the save */
    CHECK(loop_progress(c) == 1);
    k = call(c, k, "copy_lines", "{\"from\":\"big.html\",\"start\":1,\"end\":9,\"to\":\"js/a.js\"}");
    loop_scan(c, &st);
    CHECK(st.nnotes == 1);
    CHECK(!strcmp(sbs(&st.notes), "- Finding 1: X uses Y.\n  ## not a heading\n  source: a.txt\n"));
    CHECK(st.nfiles == 3 && !strcmp(st.files[2].path, "js/a.js") && st.files[2].ops == LF_WRITE && st.files[1].ops == LF_READ);
    CHECK(st.saves == 2);
    loop_doc(&st, "notes of session 1, long enough", 2, &doc, &us, 100000);
    carry_x = xstrdup(sbs(&st.notes)); /* loop_new_session keeps every note in full in the handoff node */
    loop_free(&st);
    CHECK(strstr(doc.p, LOOP_H_SAVED " (save_note, word for word, oldest first)\n- [1] Finding 1: X uses Y.\n  ## not a heading\n") != NULL);
    carry = doc.p;
    carry_us = us.p;
    /* session 2: the note comes back, a second one is added */
    c2 = conv_new();
    k = add(c2, c2->root, ROLE_SYS, carry);
    setstr(&c2->n[k].reasoning, carry_us);
    setstr(&c2->n[k].xnotes, carry_x);
    c2->n[k].loop = 1;
    k = add(c2, k, ROLE_USER, "continue");
    c2->n[k].loop = 1;
    k = call(c2, k, "save_note", "{\"text\":\"Finding 2\"}");
    loop_scan(c2, &st);
    CHECK(st.nnotes == 2 && strstr(sbs(&st.notes), "  source: a.txt\n- Finding 2\n") != NULL);
    CHECK(!strncmp(sbs(&st.notes), carry_x, strlen(carry_x)) && !strstr(sbs(&st.notes), "[1]")); /* from xnotes, not the shown note */
    memset(&doc, 0, sizeof doc);
    memset(&us, 0, sizeof us);
    loop_doc(&st, "notes of session 2, long enough", 3, &doc, &us, 20); /* tiny cap: the older one by its first line */
    CHECK(loop_note_count(sbs(&st.notes)) == 2);
    {
        char *t1 = loop_note_text(sbs(&st.notes), 1), *t2 = loop_note_text(sbs(&st.notes), 2);
        CHECK(t1 && !strcmp(t1, "Finding 1: X uses Y.\n## not a heading\nsource: a.txt")); /* read_note's text: as written */
        CHECK(t2 && !strcmp(t2, "Finding 2"));
        CHECK(!loop_note_text(sbs(&st.notes), 3) && !loop_note_text(sbs(&st.notes), 0));
        free(t1);
        free(t2);
    }
    loop_free(&st);
    CHECK(strstr(doc.p, "(Older notes are shown by their first line only: read_note") != NULL);
    CHECK(strstr(doc.p, "- [1] Finding 1: X uses Y. ... (") != NULL && strstr(doc.p, "read_note 1)\n") != NULL);
    CHECK(strstr(doc.p, "## not a heading") == NULL && strstr(doc.p, "- [2] Finding 2\n") != NULL);
    free(doc.p);
    free(us.p);
    { /* many old notes: the oldest by number only; a short one-line note is shown whole, without "read_note" */
        LoopState m;
        memset(&m, 0, sizeof m);
        for (int i = 1; i <= 40; i++)
        {
            char t[400];
            snprintf(t, sizeof t, "%s %d\n%0300d", i == 39 ? "short" : "Note number", i, i);
            loop_note(&m, i == 39 ? "short 39" : t);
        }
        memset(&doc, 0, sizeof doc);
        memset(&us, 0, sizeof us);
        loop_doc(&m, "notes of session 9, long enough", 10, &doc, &us, 2000);
        CHECK(strstr(doc.p, "- [1-") != NULL && strstr(doc.p, "older notes: read_note with their numbers\n") != NULL);
        CHECK(strstr(doc.p, "- [39] short 39\n") != NULL && strstr(doc.p, "- [40] Note number 40\n  000") != NULL);
        CHECK(strstr(doc.p, "- [1] ") == NULL && strstr(doc.p, "Note number 1\n") == NULL);
        CHECK(doc.n < 2000 + 2000 / 2 + 1500); /* full part + headlines + the fixed sections */
        loop_free(&m);
        free(doc.p);
        free(us.p);
    }
    /* an old replace=true call is a plain note: nothing earlier is dropped */
    k = call(c2, k, "save_note", "{\"text\":\"All findings: 1 and 2\",\"replace\":true}");
    loop_scan(c2, &st);
    CHECK(st.nnotes == 3 && strstr(sbs(&st.notes), "Finding 1: X uses Y.") != NULL &&
          strstr(sbs(&st.notes), "- Finding 2\n- All findings: 1 and 2\n") != NULL);
    loop_free(&st);
    /* a session that only reads: no progress */
    c3 = conv_new();
    k = add(c3, c3->root, ROLE_SYS, carry);
    c3->n[k].loop = 1;
    k = call(c3, k, "read_file", "{\"path\":\"a.txt\"}");
    CHECK(loop_progress(c3) == 0);
    free(carry);
    free(carry_us);
    free(carry_x);
    conv_free(c);
    conv_free(c2);
    conv_free(c3);
}
/* a compression summary (fallback) on top: its stored prompt still counts as the user's first message */
/* copy_lines ranges are carried in "Files touched" (for compare_lines in the next session); tool-call markup written
   as text into the notes is removed */
static void t_copies(void)
{
    Conv *c = conv_new(), *c2;
    LoopState st;
    SB doc = {0}, us = {0};
    int k = add(c, c->root, ROLE_USER, "split it");
    int s;
    k = call(c, k, "copy_lines", "{\"from\":\"game.html\",\"start\":12,\"end\":179,\"to\":\"css/style.css\",\"append\":false}");
    k = call(c, k, "copy_lines", "{\"from\":\"game.html\",\"start\":283,\"end\":300,\"to\":\"js/a.js\"}");
    k = call(c, k, "copy_lines", "{\"from\":\"game.html\",\"start\":301,\"end\":320,\"to\":\"js/a.js\"}"); /* merged */
    k = call(c, k, "copy_lines", "{\"from\":\"game.html\",\"start\":400,\"end\":410,\"to\":\"js/a.js\"}");
    k = call(c, k, "copy_lines", "{\"from\":\"lib.js\",\"start\":1,\"end\":5,\"to\":\"js/a.js\"}");
    k = call(c, k, "copy_lines", "{\"from\":\"game.html\",\"start\":500,\"end\":510,\"to\":\"js/b.js\"}");
    k = call(c, k, "copy_lines", "{\"from\":\"game.html\",\"start\":600,\"end\":610,\"to\":\"js/b.js\",\"append\":false}"); /* overwritten */
    loop_scan(c, &st);
    loop_doc(&st, "<tool_call>\n<function=save_note>\n<parameter=text>\nTASK: split game.html\n  - css done\n</parameter>\n</function>\n</tool_call>", 2, &doc, &us, 100000);
    loop_free(&st);
    CHECK(strstr(doc.p, "- css/style.css: written (copied from game.html lines 12-179)\n") != NULL);
    CHECK(strstr(doc.p, "- js/a.js: written (copied from game.html lines 283-320, 400-410; lib.js lines 1-5)\n") != NULL);
    CHECK(strstr(doc.p, "- js/b.js: written (copied from game.html lines 600-610)\n") != NULL);
    CHECK(strstr(doc.p, "- game.html: read\n") != NULL);
    CHECK(strstr(doc.p, "tool_call") == NULL && strstr(doc.p, "parameter") == NULL && strstr(doc.p, "function=") == NULL);
    CHECK(strstr(doc.p, "from session 1\nTASK: split game.html\n  - css done") != NULL);
    /* session 2 carries the ranges and adds one; the note of session 3 has both */
    c2 = conv_new();
    s = node_add(c2, c2->root, ROLE_SYS);
    setstr(&c2->n[s].content, doc.p);
    c2->n[s].loop = 1;
    k = add(c2, s, ROLE_USER, "[LlamaC Loop] continue");
    c2->n[k].loop = 1;
    k = call(c2, k, "copy_lines", "{\"from\":\"game.html\",\"start\":700,\"end\":720,\"to\":\"js/c.js\"}");
    k = call(c2, k, "edit_file", "{\"path\":\"js/a.js\",\"old_text\":\"a\",\"new_text\":\"b\"}");
    loop_scan(c2, &st);
    free(doc.p);
    free(us.p);
    memset(&doc, 0, sizeof doc);
    memset(&us, 0, sizeof us);
    loop_doc(&st, "notes of session 2, long enough", 3, &doc, &us, 100000);
    loop_free(&st);
    CHECK(strstr(doc.p, "- css/style.css: written (copied from game.html lines 12-179)\n") != NULL);
    CHECK(strstr(doc.p, "- js/a.js: written, edited (copied from game.html lines 283-320, 400-410; lib.js lines 1-5)\n") != NULL);
    CHECK(strstr(doc.p, "- js/c.js: written (copied from game.html lines 700-720)\n") != NULL);
    free(doc.p);
    free(us.p);
    conv_free(c);
    conv_free(c2);
    {
        SB o = {0};
        loop_notes_clean(&o, "a\n\n\n\n<parameter=x>b</parameter>\n   \n  c\n");
        CHECK(o.p && !strcmp(o.p, "a\n\nb\n\n  c"));
        free(o.p);
    }
}
static void t_after_compression(void)
{
    Conv *c = conv_new();
    LoopState st;
    int s = add(c, c->root, ROLE_SYS, "summary text"), k;
    setstr(&c->n[s].reasoning, "Original task");
    k = add(c, s, ROLE_USER, "later wish");
    (void)k;
    loop_scan(c, &st);
    CHECK(st.nusers == 2);
    CHECK(strstr(sbs(&st.users), "### Message 1\nOriginal task") != NULL);
    CHECK(strstr(sbs(&st.users), "### Message 2\nlater wish") != NULL);
    loop_free(&st);
    conv_free(c);
}
static void t_title(void)
{
    char t[300];
    loop_title("Port parser", 2, t, sizeof t);
    CHECK(!strcmp(t, "Port parser - part 2"));
    loop_title("Port parser - part 2", 3, t, sizeof t);
    CHECK(!strcmp(t, "Port parser - part 3"));
    CHECK(!strcmp(loop_notes("  \n notes"), "notes"));
    CHECK(!strcmp(loop_notes("<think>a</think>x<think>b</think> y"), "y"));
}
/* changes the user undid: gone from "files touched", said with the user's message; a later edit counts again */
static void t_undone(void)
{
    Conv *c = conv_new();
    LoopState st;
    int k = add(c, c->root, ROLE_USER, "go");
    k = add(c, k, ROLE_ASSIST, "");
    setstr(&c->n[k].tcalls, "[{\"id\":\"0\",\"type\":\"function\",\"function\":{\"name\":\"write_file\",\"arguments\":\"{\\\"path\\\":\\\"src/a.c\\\",\\\"content\\\":\\\"x\\\"}\"}},"
                             "{\"id\":\"1\",\"type\":\"function\",\"function\":{\"name\":\"write_file\",\"arguments\":\"{\\\"path\\\":\\\"b.c\\\",\\\"content\\\":\\\"x\\\"}\"}}]");
    c->leaf = k;
    loop_scan(c, &st);
    CHECK(st.nfiles == 2);
    loop_undone(&st, "- b.c\n"); /* not told yet (Conv.undone) */
    CHECK(st.nfiles == 1 && !strcmp(st.files[0].path, "src/a.c"));
    loop_free(&st);
    k = add(c, k, ROLE_USER, "next");
    setstr(&c->n[k].undone, "- src\\a.c" UNDONE_GONE "\n");
    c->leaf = k;
    loop_scan(c, &st);
    CHECK(st.nfiles == 1 && !strcmp(st.files[0].path, "b.c"));
    CHECK(strstr(sbs(&st.users), "next\n\n<note>The user undid your changes") && strstr(sbs(&st.users), "- src\\a.c (you had created it"));
    loop_free(&st);
    k = add(c, k, ROLE_ASSIST, "");
    setstr(&c->n[k].tcalls, c->n[2].tcalls);
    c->leaf = k;
    loop_scan(c, &st);
    CHECK(st.nfiles == 2);
    loop_undone(&st, "- SRC\\a.c\n"); /* Windows names: the case does not matter */
    CHECK(st.nfiles == 1);
    loop_free(&st);
    /* told with a message the loop wrote: the session after the next one hears of it too */
    k = add(c, k, ROLE_USER, "continue");
    c->n[k].loop = 1;
    setstr(&c->n[k].undone, "- b.c\n");
    c->leaf = k;
    loop_scan(c, &st);
    CHECK(st.nfiles == 1 && strstr(sbs(&st.users), "- b.c\n") && !strstr(sbs(&st.users), "continue"));
    loop_free(&st);
    conv_free(c);
}
/* the note's lines: one per path, the newest counts */
static void t_undone_note(void)
{
    char *u = NULL;
    undone_add(&u, "- a.c\n- b.c\n");
    CHECK(u && !strcmp(u, "- a.c\n- b.c\n"));
    undone_add(&u, "- A.c" UNDONE_GONE "\n");
    CHECK(!strcmp(u, "- b.c\n- A.c" UNDONE_GONE "\n"));
    CHECK(!undone_del(&u, "c", 1) && !undone_del(&u, "a.cc", 4) && !undone_del(&u, "", 0));
    CHECK(undone_del(&u, "a.c", 3) && !strcmp(u, "- b.c\n"));
    CHECK(undone_del(&u, "b.c", 3) && !u && !undone_del(&u, "b.c", 3));
    for (int i = 0; i < 50; i++)
    {
        char l[32];
        snprintf(l, sizeof l, "- f%d\n", i);
        undone_add(&u, l);
    }
    CHECK(strstr(u, "- f39\n" UNDONE_MORE) && !strstr(u, "- f40\n") && !strcmp(strstr(u, UNDONE_MORE), UNDONE_MORE));
    undone_add(&u, "- f3\n"); /* there already: still listed, once */
    CHECK(strstr(u, "- f3\n") && !strstr(strstr(u, "- f3\n") + 1, "- f3\n") && strstr(u, UNDONE_MORE));
    free(u);
}
/* chat file: node flag and the session links survive a save and load */
static void t_io(void)
{
    Conv *c = conv_new(), *d;
    SB s = {0};
    J *o;
    int k = add(c, c->root, ROLE_SYS, "note");
    c->n[k].loop = 1;
    setstr(&c->n[k].xnotes, "- a\n  b\n- c\n"); /* every saved note in full (read_note), never sent */
    setstr(&c->n[k].orig, "typed\n\npasted"); /* full original prompt of a summary, for the copy only */
    k = add(c, k, ROLE_USER, "go");
    c->n[k].mid = 1; /* a message sent between tool rounds (not a loop flag, but the same file format) */
    c->loop_part = 3;
    c->loop_stall = 1;
    strcpy(c->loop_prev, "p-1");
    strcpy(c->loop_next, "n-1");
    c->undone = xstrdup("- a.c\n"); /* undone file changes the model does not know of yet, and those a message told */
    setstr(&c->n[k].undone, "- b.c\n");
    c->digest = xstrdup("## Long-term memory\n- fact\n"); /* kept with the chat: the system message survives a restart */
    conv_json(&s, c);
    o = json_parse(s.p);
    d = conv_from_json(o, 0);
    CHECK(d && d->loop_part == 3 && !strcmp(d->loop_prev, "p-1") && !strcmp(d->loop_next, "n-1") && d->loop_stall == 1);
    CHECK(d && d->digest && !strcmp(d->digest, "## Long-term memory\n- fact\n"));
    CHECK(d && d->undone && !strcmp(d->undone, "- a.c\n") && d->n[2].undone && !strcmp(d->n[2].undone, "- b.c\n") && !d->n[1].undone);
    CHECK(d && d->n[1].loop == 1 && d->n[2].loop == 0);
    CHECK(d && d->n[1].xnotes && !strcmp(d->n[1].xnotes, "- a\n  b\n- c\n") && !d->n[2].xnotes);
    CHECK(d && d->n[2].mid == 1 && d->n[1].mid == 0);
    CHECK(d && d->n[1].orig && !strcmp(d->n[1].orig, "typed\n\npasted") && !d->n[2].orig);
    j_free(o);
    free(s.p);
    conv_free(c);
    if (d)
        conv_free(d);
    c = conv_new();
    add(c, c->root, ROLE_USER, "plain");
    memset(&s, 0, sizeof s);
    conv_json(&s, c);
    CHECK(strstr(s.p, "llamacLoop") == NULL && strstr(s.p, "llamacMid") == NULL && strstr(s.p, "llamacAction") == NULL); /* nothing added to ordinary chats */
    free(s.p);
    conv_free(c);
}
/* a chat of a ready-made action on selected text: which replies run without tools and memories */
static void t_act_bare(void)
{
    Conv *c = conv_new(), *d;
    SB s = {0};
    J *o;
    int u, a, u2, s1;
    u = add(c, c->root, ROLE_USER, SEL_EXPLAIN "\n\nVRAM");
    CHECK(!conv_act_bare(c, u)); /* an ordinary chat with the same text */
    c->act = 1;
    CHECK(conv_act_bare(c, c->root) && conv_act_bare(c, u));
    a = add(c, u, ROLE_ASSIST, "memory");
    u2 = add(c, a, ROLE_USER, "more");
    CHECK(!conv_act_bare(c, a) && !conv_act_bare(c, u2)); /* answered: tools are back */
    CHECK(conv_act_bare(c, u));                           /* the answer made again */
    CHECK(!conv_act_bare(c, -1) && !conv_act_bare(c, c->cnt));
    conv_json(&s, c);
    o = json_parse(s.p);
    d = conv_from_json(o, 0);
    CHECK(d && d->act == 1 && d->tsov == 0 && !d->bare);
    j_free(o);
    free(s.p);
    if (d)
        conv_free(d);
    c->tsov = 1; /* a tool set picked for the chat wins */
    CHECK(!conv_act_bare(c, u));
    conv_free(c);
    c = conv_new();
    c->act = 1;
    u = add(c, c->root, ROLE_USER, SEL_TRANSLATE "\n\nGood morning");
    a = add(c, u, ROLE_ASSIST, SEL_LANG_Q);
    u2 = add(c, a, ROLE_USER, "German");
    CHECK(conv_act_bare(c, a) && conv_act_bare(c, u2)); /* only names the language */
    a = add(c, u2, ROLE_ASSIST, "Guten Morgen");
    CHECK(!conv_act_bare(c, a) && !conv_act_bare(c, add(c, a, ROLE_USER, "shorter"))); /* translated: ordinary */
    CHECK(conv_act_bare(c, u2) && sel_translate_chat(c, a));                              /* translated again */
    a = add(c, u2, ROLE_ASSIST, SEL_LANG_Q); /* it asked once more */
    CHECK(conv_act_bare(c, a) && conv_act_bare(c, add(c, a, ROLE_USER, "German!")));
    s1 = add(c, c->root, ROLE_SYS, "summary"); /* compressed: the summary keeps the first message */
    setstr(&c->n[s1].reasoning, SEL_TRANSLATE "\n\nGood morning");
    u2 = add(c, s1, ROLE_USER, "French");
    CHECK(conv_act_bare(c, u2));
    conv_free(c);
}
/* compression summary: the exact record of the summarized part (compact.h), parsed back by the next scan */
static void t_record(void)
{
    Conv *c = session1(), *d;
    LoopState st;
    SB r = {0}, sum = {0};
    int *p, n = conv_path(c, &p), s, k;
    loop_scan_range(c, p, n, &st);
    loop_record(&st, &r);
    loop_free(&st);
    free(p);
    CHECK(r.p && !strncmp(r.p, LOOP_H_RECORD, strlen(LOOP_H_RECORD)));
    CHECK(strstr(sbs(&r), "- [~] port lexer") != NULL);
    CHECK(strstr(sbs(&r), "- src/parser.c: read, written") != NULL);
    CHECK(strstr(sbs(&r), "- inc/a.h: moved here") != NULL);
    CHECK(strstr(sbs(&r), LOOP_H_CMDS) && strstr(sbs(&r), "- build.bat\n"));
    CHECK(strstr(sbs(&r), "SPEC: no malloc") == NULL); /* user messages are not part of it (kept in reasoning) */
    /* a summary node with the record, then new work: the scan has both */
    d = conv_new();
    sb_puts(&sum, "## Goal\nPort the parser.\n## Plan\n- [ ] the model's own words, not parsed\n\n");
    sb_puts(&sum, r.p);
    s = add(d, d->root, ROLE_SYS, sum.p);
    setstr(&d->n[s].reasoning, "Port the parser to C99.");
    k = add(d, s, ROLE_USER, "go on");
    k = call(d, k, "read_file", "{\"path\":\"src/new.c\"}");
    (void)k;
    loop_scan(d, &st);
    CHECK(st.nfiles == 5 && !strcmp(st.files[4].path, "src/new.c"));
    CHECK(st.have_plan && st.nplan == 3 && st.plan[1].st == '~');
    CHECK(st.ncmds == 1 && !strcmp(st.cmds[0], "build.bat"));
    CHECK(st.nusers == 2);
    loop_free(&st);
    /* nothing to record: no text */
    {
        Conv *e = conv_new();
        SB x = {0};
        int *q, m;
        add(e, e->root, ROLE_USER, "hi");
        m = conv_path(e, &q);
        loop_scan_range(e, q, m, &st);
        loop_record(&st, &x);
        CHECK(x.n == 0);
        loop_free(&st);
        free(q);
        conv_free(e);
    }
    free(r.p);
    free(sum.p);
    conv_free(c);
    conv_free(d);
}
/* repeated-call stubs (elided 2) and left-out knowledge passages survive a save and load */
static void t_io_elided(void)
{
    Conv *c = conv_new(), *d;
    SB s = {0};
    J *o;
    int u = add(c, c->root, ROLE_USER, "q"), t;
    att_add(&c->n[u], ATT_TEXT, "knowledge: a.md, line 1", "passage", "");
    att_add(&c->n[u], ATT_TEXT, "spec.txt", "spec", "");
    c->n[u].att[0].elided = 1;
    setstr(&c->n[u].remind, "Be brief.");
    setstr(&c->n[u].root, "C:\\work\\\xc3\xa1"); /* the root folder it was sent with, non-ASCII */
    t = call(c, u, "read_file", "{\"path\":\"a\"}");
    c->n[t].elided = 2;
    t = call(c, t, "read_file", "{\"path\":\"b\"}");
    c->n[t].elided = 1;
    setstr(&c->n[t].diff, "b\n+1 -0 n\n@@ -0,0 +1,1 @@\n+\"quoted\"\ttab\n"); /* the diff card's data */
    conv_json(&s, c);
    o = json_parse(s.p);
    d = conv_from_json(o, 0);
    CHECK(d && d->n[u].na == 2 && d->n[u].att[0].elided == 1 && d->n[u].att[1].elided == 0);
    CHECK(d && !strcmp(d->n[u].att[0].data, "passage")); /* the text itself is kept in the file */
    CHECK(d && d->n[3].elided == 2 && d->n[5].elided == 1);
    CHECK(d && d->n[u].remind && !strcmp(d->n[u].remind, "Be brief.") && !d->n[3].remind); /* stored reminder */
    CHECK(d && d->n[u].root && !strcmp(d->n[u].root, c->n[u].root) && !d->n[3].root); /* stored root folder */
    CHECK(d && d->n[5].diff && !strcmp(d->n[5].diff, c->n[t].diff) && !d->n[3].diff); /* the diff survives, only where set */
    j_free(o);
    free(s.p);
    conv_free(c);
    if (d)
        conv_free(d);
}
static void t_cfg(void)
{
    Cfg g;
    char buf[200];
    cfg_defaults(&g);
    CHECK(g.loop == 0 && g.loop_pct == 70 && g.loop_max == 20);
    strcpy(buf, "loop=1\nlooppct=5\nloopmax=0\n");
    cfg_parse(&g, buf);
    CHECK(g.loop == 1 && g.loop_pct == 30 && g.loop_max == 20);
    strcpy(buf, "looppct=99\nloopmax=50\n");
    cfg_parse(&g, buf);
    CHECK(g.loop_pct == 90 && g.loop_max == 50);
}
/* import: Loop links between imported chats follow their new ids, links to chats not imported are dropped */
static void t_relink(void)
{
    Conv *a = conv_new(), *b = conv_new(), *c = conv_new();
    Conv *v[3] = {a, b, c};
    const char *old[3] = {"old-a", "old-b", "old-c"};
    strcpy(a->id, "new-a");
    strcpy(b->id, "new-b");
    strcpy(c->id, "new-c");
    strcpy(a->loop_prev, "elsewhere"); /* the original task's earlier session, not imported */
    strcpy(a->loop_next, "old-b");
    strcpy(b->loop_prev, "old-a");
    strcpy(b->loop_next, "old-x"); /* the original's next session, not imported */
    conv_relink(v, old, 3);
    CHECK(!a->loop_prev[0] && !strcmp(a->loop_next, "new-b"));
    CHECK(!strcmp(b->loop_prev, "new-a") && !b->loop_next[0]);
    CHECK(!c->loop_prev[0] && !c->loop_next[0]);
    conv_free(a);
    conv_free(b);
    conv_free(c);
}
static void t_path(void)
{ /* the record shows paths as the file tools resolve them */
    const char *in[] = {"/tmp/circ/a.py", "./src\\a.c", "src/a.c", "//srv/x", "\\tmp\\x", "/", NULL};
    const char *want[] = {"tmp/circ/a.py", "src/a.c", "src/a.c", "//srv/x", "/tmp/x", "/", NULL};
    for (int i = 0; in[i]; i++)
    {
        char *p = loop_path(in[i]);
        CHECK(!strcmp(p, want[i]));
        free(p);
    }
}
static void t_copy_move(void)
{ /* copy_lines with move edits the source: it is in "Files touched" as edited, not only read */
    Conv *c = conv_new();
    LoopState st;
    int k = add(c, c->root, ROLE_USER, "move the CSV code");
    k = call(c, k, "copy_lines", "{\"from\":\"inv.py\",\"start\":5,\"end\":9,\"to\":\"csvio.py\",\"move\":true}");
    k = call(c, k, "copy_lines", "{\"from\":\"b.py\",\"start\":1,\"end\":2,\"to\":\"c.py\",\"move\":false}");
    loop_scan(c, &st);
    CHECK(st.nfiles == 4);
    CHECK(!strcmp(st.files[0].path, "inv.py") && st.files[0].ops == LF_EDIT);
    CHECK(!strcmp(st.files[2].path, "b.py") && st.files[2].ops == LF_READ);
    CHECK(st.saves == 2);
    loop_free(&st);
    conv_free(c);
}
/* sidebar stats: token counts and work time survive a save and load (WebUI "timings" form), a WebUI chat's own
   timings are read, the aggregate adds sessions up and keeps the first model; the formatters */
static void t_usage(void)
{
    Conv *c = conv_new(), *d;
    SB s = {0};
    J *o;
    ConvUse u;
    char b[32];
    int a, k;
    c->n[c->root].ts = 1000;
    k = add(c, c->root, ROLE_USER, "q");
    c->n[k].ts = 2000;
    a = add(c, k, ROLE_ASSIST, "r1");
    c->n[a].ts = 3000;
    c->n[a].tin = 1200;
    c->n[a].tcache = 1000;
    c->n[a].tout = 80;
    c->n[a].tms = 4500;
    setstr(&c->n[a].model, "m-late");
    k = add(c, c->root, ROLE_ASSIST, "r0"); /* another branch, earlier: its model is the first one */
    c->n[k].ts = 2500;
    c->n[k].tin = 300;
    c->n[k].tout = 20;
    setstr(&c->n[k].model, "m-first");
    c->leaf = a;
    conv_json(&s, c);
    CHECK(strstr(s.p, "\"llamacTokens\":{\"in\":1200,\"cache\":1000,\"out\":80}") != NULL);
    CHECK(strstr(s.p, "\"timings\"") == NULL); /* never the WebUI's key without its times */
    CHECK(strstr(s.p, "\"llamacWorkMs\":4500") != NULL);
    o = json_parse(s.p);
    d = conv_from_json(o, 0);
    CHECK(d && d->n[2].tin == 1200 && d->n[2].tcache == 1000 && d->n[2].tout == 80 && d->n[2].tms == 4500);
    CHECK(d && d->n[1].tin == 0 && d->n[1].tms == 0);
    memset(&u, 0, sizeof u);
    conv_use_add(d, &u);
    conv_use_add(c, &u); /* a second session */
    CHECK(u.tin == 3000 && u.tout == 200 && u.tcache == 2000 && u.ms == 9000);
    CHECK(u.created == 1000 && u.last == 3000 && u.model && !strcmp(u.model, "m-first"));
    j_free(o);
    free(s.p);
    conv_free(d);
    conv_free(c);
    o = json_parse("{\"conv\":{\"id\":\"w\",\"name\":\"w\",\"lastModified\":1,\"currNode\":\"b\"},\"messages\":["
                   "{\"id\":\"a\",\"type\":\"root\",\"role\":\"system\",\"content\":\"\",\"parent\":null,\"children\":[\"b\"],\"timestamp\":5},"
                   "{\"id\":\"b\",\"type\":\"text\",\"role\":\"assistant\",\"content\":\"x\",\"parent\":\"a\",\"children\":[],\"timestamp\":6,"
                   "\"timings\":{\"prompt_n\":10,\"prompt_ms\":250.5,\"predicted_n\":7,\"predicted_ms\":749.5}}]}");
    d = conv_from_json(o, 0);
    k = -1;
    for (int i = 0; d && i < d->cnt; i++)
        if (d->n[i].role == ROLE_ASSIST)
            k = i;
    CHECK(d && k >= 0 && d->n[k].tin == 10 && d->n[k].tcache == 0 && d->n[k].tout == 7 && d->n[k].tms == 1000);
    j_free(o);
    if (d)
        conv_free(d);
    /* a chat llamac saved on 2026-12-20 ("timings" with cache_n, llamacWorkMs), and out-of-range numbers */
    o = json_parse("{\"conv\":{\"id\":\"v\",\"name\":\"v\",\"lastModified\":1,\"currNode\":\"b\"},\"messages\":["
                   "{\"id\":\"a\",\"type\":\"root\",\"role\":\"system\",\"content\":\"\",\"parent\":null,\"children\":[\"b\",\"c\"],\"timestamp\":5},"
                   "{\"id\":\"b\",\"type\":\"text\",\"role\":\"assistant\",\"content\":\"x\",\"parent\":\"a\",\"children\":[],\"timestamp\":6,"
                   "\"timings\":{\"prompt_n\":200,\"cache_n\":1000,\"predicted_n\":80},\"llamacWorkMs\":4500},"
                   "{\"id\":\"c\",\"type\":\"text\",\"role\":\"assistant\",\"content\":\"y\",\"parent\":\"a\",\"children\":[],\"timestamp\":7,"
                   "\"llamacTokens\":{\"in\":1e30,\"cache\":0,\"out\":5},\"llamacWorkMs\":1e300}]}");
    d = conv_from_json(o, 0);
    CHECK(d != NULL);
    for (int i = 0; d && i < d->cnt; i++)
        if (d->n[i].role == ROLE_ASSIST && !strcmp(d->n[i].content, "x"))
            CHECK(d->n[i].tin == 1200 && d->n[i].tcache == 1000 && d->n[i].tout == 80 && d->n[i].tms == 4500);
        else if (d->n[i].role == ROLE_ASSIST)
            CHECK(d->n[i].tin == 0 && d->n[i].tout == 0 && d->n[i].tms == 0);
    j_free(o);
    if (d)
        conv_free(d);
    fmt_dur(45000, b, sizeof b);
    CHECK(!strcmp(b, "45s"));
    fmt_dur(760000, b, sizeof b);
    CHECK(!strcmp(b, "12m 40s"));
    fmt_dur(3900000, b, sizeof b);
    CHECK(!strcmp(b, "1h 05m"));
    fmt_dur(183600000, b, sizeof b);
    CHECK(!strcmp(b, "2d 3h"));
    fmt_tok(950, b, sizeof b);
    CHECK(!strcmp(b, "950"));
    fmt_tok(9400, b, sizeof b);
    CHECK(!strcmp(b, "9.4k"));
    fmt_tok(182345, b, sizeof b);
    CHECK(!strcmp(b, "182k"));
    fmt_tok(999700, b, sizeof b);
    CHECK(!strcmp(b, "1.0M"));
    fmt_tok(34000000, b, sizeof b);
    CHECK(!strcmp(b, "34M"));
}
int main(void)
{
    t_usage();
    t_copy_move();
    t_path();
    t_scan();
    t_carry();
    t_limits();
    t_after_compression();
    t_copies();
    t_notes();
    t_title();
    t_undone();
    t_undone_note();
    t_io();
    t_act_bare();
    t_record();
    t_io_elided();
    t_cfg();
    t_relink();
    printf("%d checks, %d failed\n", runs, fails);
    return fails != 0;
}
