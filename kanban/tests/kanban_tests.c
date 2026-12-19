/* kanban_tests.c - headless tests for the JSON code, the store and the MCP layer. build.bat runs them first. */
#define _CRT_SECURE_NO_WARNINGS
#include "../src/util.h"
#include "../src/json.h"
#include "../src/store.h"
#include "../src/mcp.h"
#include <stdio.h>

static int g_fail, g_run;
#define CHECK(c) do { g_run++; if (!(c)) { g_fail++; printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

static wchar_t g_file[MAX_PATH];

static char *rpc(const char *line) { return mcp_handle(line); }

/* calls a tool through JSON-RPC and returns the result text (unescaped) */
static char *tool(const char *name, const char *args_json, int *is_error)
{
    char line[8192], *resp, *text = NULL;
    JVal *r;
    _snprintf(line, sizeof line, "{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"tools/call\",\"params\":{\"name\":\"%s\",\"arguments\":%s}}", name, args_json);
    line[sizeof line - 1] = 0;
    resp = rpc(line);
    r = json_parse(resp);
    if (r) {
        const JVal *res = json_get(r, "result"), *c = json_get(res, "content");
        if (c && c->t == JV_ARR && c->nitems) text = xstrdup(jstr(c->items[0], "text", ""));
        if (is_error) *is_error = json_get(res, "isError") != NULL;
    }
    json_free(r);
    free(resp);
    return text ? text : xstrdup("");
}

static int has(const char *hay, const char *needle) { return hay && strstr(hay, needle) != NULL; }

static void write_text(const wchar_t *path, const char *s)
{
    FILE *f = _wfopen(path, L"wb");
    fputs(s, f);
    fclose(f);
}

static void t_json(void)
{
    JVal *v;
    JB b;
    CHECK(json_parse("{\"a\":1} x") == NULL);           /* trailing garbage */
    CHECK(json_parse("[1,2,") == NULL);
    CHECK(json_parse("\"abc") == NULL);                 /* unterminated */
    CHECK(json_parse("inf") == NULL);
    {
        char deep[200];
        memset(deep, '[', 100); deep[100] = 0;
        CHECK(json_parse(deep) == NULL);                /* depth limit, no stack overflow */
    }
    v = json_parse("\xEF\xBB\xBF{\"s\":\"\\u00e1\\ud83d\\ude00\",\"n\":-1.5e2,\"id\":\"12\"}");
    CHECK(v != NULL);
    CHECK(!strcmp(jstr(v, "s", ""), "\xC3\xA1\xF0\x9F\x98\x80"));
    CHECK(jnum(v, "n", 0) == -150);
    CHECK(jnum(v, "id", 0) == 12);                      /* numeric strings are accepted as ids */
    jb_init(&b);
    jb_print(&b, v, 0);
    CHECK(!strcmp(b.buf, "{\"s\":\"\xC3\xA1\xF0\x9F\x98\x80\",\"n\":-150,\"id\":\"12\"}"));
    jb_free(&b);
    json_free(v);
    v = json_parse("{\"a\":[1,{\"b\":2}]}");
    jb_init(&b);
    jb_print(&b, v, 2);
    CHECK(!strcmp(b.buf, "{\n  \"a\": [\n    1,\n    {\n      \"b\": 2\n    }\n  ]\n}"));
    jb_free(&b);
    json_free(v);
}

static void t_rpc(void)
{
    char *r;
    r = rpc("{\"jsonrpc\":\"2.0\",\"id\":\"abc\",\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-06-18\"}}");
    CHECK(has(r, "\"id\":\"abc\""));                    /* string ids are echoed */
    CHECK(has(r, "\"protocolVersion\":\"2025-06-18\""));
    free(r);
    CHECK(rpc("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}") == NULL);
    r = rpc("{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/list\"}");
    CHECK(has(r, "\"name\":\"get_board\"") && has(r, "\"name\":\"delete_task\""));
    CHECK(json_parse(r) != NULL);
    free(r);
    r = rpc("{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"nope\"}");
    CHECK(has(r, "-32601"));
    free(r);
    r = rpc("{bad json");
    CHECK(has(r, "-32700") && has(r, "\"id\":null"));
    free(r);
}

static void t_tools(void)
{
    int e;
    char *r;
    r = tool("list_projects", "{}", &e);
    CHECK(!e && has(r, "\"name\":\"My project\"") && has(r, "\"active\":true"));
    free(r);

    r = tool("create_task", "{\"title\":\"\xC3\xA1rv\xC3\xADzt\xC5\xB1r\xC5\x91\",\"priority\":\"high\"}", &e);
    CHECK(!e && has(r, "\"id\":1") && has(r, "\"priority\":\"high\"") && has(r, "\"column\":\"backlog\""));
    free(r);
    r = tool("create_task", "{\"title\":\"b\",\"column\":\"in progress\"}", &e); /* lenient column names */
    CHECK(!e && has(r, "\"column\":\"in_progress\"") && has(r, "startedAt"));
    free(r);
    r = tool("create_task", "{\"title\":\"c\",\"priority\":\"urgent\"}", &e);
    CHECK(e && has(r, "priority"));
    free(r);
    r = tool("create_task", "{\"title\":\"\"}", &e);
    CHECK(e);
    free(r);

    r = tool("move_task", "{\"id\":1,\"column\":\"done\"}", &e);
    CHECK(!e && has(r, "doneAt"));
    free(r);
    r = tool("move_task", "{\"id\":99,\"column\":\"done\"}", &e);
    CHECK(e && has(r, "no such task"));
    free(r);
    r = tool("update_task", "{\"id\":\"2\",\"blockedReason\":\"waiting\",\"priority\":\"none\",\"startedAt\":\"\"}", &e);
    CHECK(!e && has(r, "waiting") && !has(r, "priority") && !has(r, "startedAt"));
    free(r);

    r = tool("get_board", "{}", &e);
    CHECK(!e && has(r, "\"done\":[{\"id\":1") && has(r, "\"in_progress\":[{\"id\":2") && !has(r, "\"column\""));
    CHECK(!has(r, "\n"));                               /* compact: no pretty-printing */
    free(r);

    r = tool("create_project", "{\"name\":\"Second\"}", &e);
    CHECK(!e && has(r, "\"id\":2"));
    free(r);
    r = tool("update_task", "{\"id\":2,\"projectId\":2}", &e);
    CHECK(!e && has(r, "\"projectId\":2"));
    free(r);
    r = tool("list_tasks", "{\"projectId\":2}", &e);
    CHECK(!e && has(r, "\"id\":2") && !has(r, "\"id\":1,"));
    free(r);
    r = tool("list_tasks", "{\"column\":\"done\"}", &e);
    CHECK(!e && has(r, "\"id\":1") && !has(r, "\"id\":2"));
    free(r);
    r = tool("delete_project", "{\"id\":2}", &e);
    CHECK(e && has(r, "still has tasks"));
    free(r);
    r = tool("delete_task", "{\"id\":2}", &e);
    CHECK(!e);
    free(r);
    r = tool("delete_project", "{\"id\":2}", &e);
    CHECK(!e);
    free(r);
    r = tool("delete_project", "{\"id\":1}", &e);
    CHECK(e); /* has a task, and is the last project */
    free(r);
}

static void t_order(void)
{
    Board *b = store_begin();
    int a, c, d, i, order[3], n = 0;
    a = task_add(b, b->active_project_id, COL_BACKLOG, "A", "", 0, "")->id;
    c = task_add(b, b->active_project_id, COL_BACKLOG, "C", "", 0, "")->id;
    d = task_add(b, b->active_project_id, COL_BACKLOG, "D", "", 0, "")->id;
    task_place(b, d, COL_BACKLOG, 0);                   /* D to the top */
    for (i = 0; i < b->ntasks; i++)
        if (b->tasks[i].col == COL_BACKLOG && n < 3) order[n++] = b->tasks[i].id;
    CHECK(n == 3 && order[0] == d && order[1] == a && order[2] == c);
    task_place(b, d, COL_BACKLOG, 2);                   /* slot counts the other tasks: D after C */
    for (n = 0, i = 0; i < b->ntasks; i++)
        if (b->tasks[i].col == COL_BACKLOG && n < 3) order[n++] = b->tasks[i].id;
    CHECK(order[0] == a && order[1] == c && order[2] == d);
    CHECK(store_end());
}

static void t_external_change(void)
{
    int e;
    char *r;
    /* another process rewrites the file: the next call must see it, and new ids must not collide */
    Sleep(20);
    write_text(g_file, "{\"next_id\":50,\"next_project_id\":2,\"active_project_id\":1,\"projects\":[{\"id\":1,\"name\":\"P\"}],"
                       "\"tasks\":[{\"id\":49,\"projectId\":1,\"title\":\"outside\",\"column\":\"blocked\"}]}");
    r = tool("get_board", "{}", &e);
    CHECK(!e && has(r, "outside"));
    free(r);
    r = tool("create_task", "{\"title\":\"new\"}", &e);
    CHECK(!e && has(r, "\"id\":50"));
    free(r);

    /* a broken file is never overwritten */
    Sleep(20);
    write_text(g_file, "{\"tasks\":[ broken");
    r = tool("create_task", "{\"title\":\"x\"}", &e);
    CHECK(e && has(r, "not valid JSON"));
    free(r);
    {
        FILE *f = _wfopen(g_file, L"rb");
        char buf[64] = { 0 };
        fread(buf, 1, sizeof buf - 1, f);
        fclose(f);
        CHECK(!strcmp(buf, "{\"tasks\":[ broken"));
    }
    /* an old board without projects is migrated */
    Sleep(20);
    write_text(g_file, "{\"next_id\":3,\"tasks\":[{\"id\":1,\"title\":\"old\",\"column\":\"done\",\"doneAt\":\"2026-01-01 10:00:00\"},"
                       "{\"id\":2,\"title\":\"newer\",\"column\":\"done\",\"doneAt\":\"2026-02-01 10:00:00\"}]}");
    r = tool("get_board", "{}", &e);
    CHECK(!e && has(r, "\"done\":[{\"id\":2"));       /* done tasks newest first */
    free(r);
}

static void t_long_line(void)
{
    /* one message far longer than any fixed buffer */
    size_t n = 300000, i;
    char *desc = (char *)malloc(n + 1), *line, *resp;
    for (i = 0; i < n; i++) desc[i] = (char)('a' + i % 26);
    desc[n] = 0;
    line = (char *)malloc(n + 256);
    sprintf(line, "{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"tools/call\",\"params\":{\"name\":\"create_task\",\"arguments\":{\"title\":\"long\",\"description\":\"%s\"}}}", desc);
    resp = rpc(line);
    CHECK(has(resp, "\"id\":9") && !has(resp, "isError"));
    free(resp);
    free(line);
    free(desc);
}

/* review fixes 2026-12-19 */
static void t_review(void)
{
    int e;
    char *r;
    JVal *v;
    /* JSON-RPC: a request without a method gets an error, a response to us gets nothing; unknown version -> latest */
    r = rpc("{\"jsonrpc\":\"2.0\",\"id\":5}");
    CHECK(has(r, "-32600") && has(r, "\"id\":5"));
    free(r);
    CHECK(rpc("{\"jsonrpc\":\"2.0\",\"id\":6,\"result\":{}}") == NULL);
    r = rpc("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2099-01-01\"}}");
    CHECK(has(r, "\"protocolVersion\":\"2025-06-18\""));
    free(r);
    /* invalid UTF-8 becomes U+FFFD (lone byte, overlong, cut sequence); valid text is untouched */
    v = json_parse("{\"a\":\"x\xFFy\",\"b\":\"\xC0\xAF\",\"c\":\"\xE2\x82\",\"d\":\"\xE2\x82\xAC\"}");
    CHECK(v != NULL);
    CHECK(!strcmp(jstr(v, "a", ""), "x\xEF\xBF\xBDy"));
    CHECK(!strcmp(jstr(v, "b", ""), "\xEF\xBF\xBD\xEF\xBF\xBD"));
    CHECK(!strcmp(jstr(v, "c", ""), "\xEF\xBF\xBD\xEF\xBF\xBD"));
    CHECK(!strcmp(jstr(v, "d", ""), "\xE2\x82\xAC"));
    json_free(v);
    /* next_id 0 in a hand-edited file: ids still start at 1 */
    Sleep(20);
    write_text(g_file, "{\"next_id\":0,\"next_project_id\":0,\"active_project_id\":1,\"projects\":[{\"id\":1,\"name\":\"P\"}],\"tasks\":[]}");
    r = tool("create_task", "{\"title\":\"first\"}", &e);
    CHECK(!e && has(r, "\"id\":1"));
    free(r);
    /* dates are checked before anything changes */
    r = tool("create_task", "{\"title\":\"dated\"}", &e);
    CHECK(!e);
    free(r);
    r = tool("update_task", "{\"id\":2,\"title\":\"renamed\",\"doneAt\":\"yesterday\"}", &e);
    CHECK(e && has(r, "YYYY-MM-DD"));
    free(r);
    r = tool("get_board", "{}", &e);
    CHECK(!e && has(r, "dated") && !has(r, "renamed"));
    free(r);
    r = tool("update_task", "{\"id\":2,\"doneAt\":\"2026-03-01 08:00:00\"}", &e);
    CHECK(!e && has(r, "2026-03-01 08:00:00"));
    free(r);
    /* a failed save is reported and dropped: it must not reappear with the next successful save */
    SetFileAttributesW(g_file, FILE_ATTRIBUTE_READONLY);
    r = tool("create_task", "{\"title\":\"lost\"}", &e);
    CHECK(e && has(r, "could not save"));
    free(r);
    r = tool("get_board", "{}", &e);
    CHECK(!e && !has(r, "lost"));
    free(r);
    SetFileAttributesW(g_file, FILE_ATTRIBUTE_NORMAL);
    r = tool("create_task", "{\"title\":\"kept\"}", &e);
    CHECK(!e);
    free(r);
    r = tool("get_board", "{}", &e);
    CHECK(!e && has(r, "kept") && !has(r, "lost"));
    free(r);
}

int main(void)
{
    wchar_t dir[MAX_PATH];
    GetTempPathW(MAX_PATH, dir);
    _snwprintf(g_file, MAX_PATH, L"%skanban-test-%lu.json", dir, GetCurrentProcessId());
    DeleteFileW(g_file);
    t_json();
    CHECK(store_open(g_file));
    t_rpc();
    t_tools();
    t_order();
    t_external_change();
    t_long_line();
    t_review();
    store_close();
    DeleteFileW(g_file);
    printf("kanban tests: %d checks, %d failed\n", g_run, g_fail);
    return g_fail ? 1 : 0;
}
