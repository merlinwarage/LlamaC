/* mcp.c - MCP tools and JSON-RPC transport.

   Tool results are compact JSON with empty fields left out: every byte goes into the client model's context. */
#define _CRT_SECURE_NO_WARNINGS
#include <winsock2.h>
#include <ws2tcpip.h>
#include "util.h"
#include "mcp.h"
#include "store.h"
#include <stdio.h>

#define SERVER_VERSION "2.0"

/* ---------- tool definitions ---------- */

#define S_STR "{\"type\":\"string\"}"
#define S_INT "{\"type\":\"integer\"}"
#define S_COL "{\"type\":\"string\",\"enum\":[\"backlog\",\"in_progress\",\"blocked\",\"done\"]}"
#define S_PRIO "{\"type\":\"string\",\"enum\":[\"none\",\"low\",\"medium\",\"high\"]}"
#define OBJ(props, req) "{\"type\":\"object\",\"properties\":{" props "}" req "}"
#define REQ(x) ",\"required\":[" x "]"

static const char *const TOOLS[][3] = {
    { "list_projects", "List projects with their task counts; one is active (the default for other tools).", "{\"type\":\"object\",\"properties\":{}}" },
    { "create_project", "Create a project.", OBJ("\"name\":" S_STR ",\"description\":" S_STR, REQ("\"name\"")) },
    { "update_project", "Rename a project or change its description.", OBJ("\"id\":" S_INT ",\"name\":" S_STR ",\"description\":" S_STR, REQ("\"id\"")) },
    { "delete_project", "Delete a project that has no tasks.", OBJ("\"id\":" S_INT, REQ("\"id\"")) },
    { "set_active_project", "Make a project the active one.", OBJ("\"id\":" S_INT, REQ("\"id\"")) },
    { "list_tasks", "List tasks, optionally only one project's and/or one column's.", OBJ("\"projectId\":" S_INT ",\"column\":" S_COL, "") },
    { "get_board", "One project's tasks grouped by column (default: the active project).", OBJ("\"projectId\":" S_INT, "") },
    { "create_task", "Create a task (default: backlog of the active project).",
      OBJ("\"title\":" S_STR ",\"description\":" S_STR ",\"projectId\":" S_INT ",\"column\":" S_COL ",\"priority\":" S_PRIO ",\"blockedReason\":" S_STR, REQ("\"title\"")) },
    { "move_task", "Move a task to the end of a column. Sets startedAt, blockedAt or doneAt.", OBJ("\"id\":" S_INT ",\"column\":" S_COL, REQ("\"id\",\"column\"")) },
    { "update_task", "Change a task's fields or project. Dates are \"YYYY-MM-DD HH:MM:SS\"; \"\" clears one.",
      OBJ("\"id\":" S_INT ",\"title\":" S_STR ",\"description\":" S_STR ",\"priority\":" S_PRIO ",\"blockedReason\":" S_STR ",\"projectId\":" S_INT
          ",\"createdAt\":" S_STR ",\"startedAt\":" S_STR ",\"blockedAt\":" S_STR ",\"doneAt\":" S_STR, REQ("\"id\"")) },
    { "delete_task", "Delete a task.", OBJ("\"id\":" S_INT, REQ("\"id\"")) },
};
#define NTOOLS ((int)(sizeof TOOLS / sizeof TOOLS[0]))

/* "" or "YYYY-MM-DD HH:MM:SS": the done column is ordered by these strings */
static int date_ok(const char *s)
{
    static const char pat[] = "dddd-dd-dd dd:dd:dd";
    int i;
    if (!*s) return 1;
    for (i = 0; pat[i]; i++)
        if (pat[i] == 'd' ? !(s[i] >= '0' && s[i] <= '9') : s[i] != pat[i]) return 0;
    return s[i] == 0;
}

static void tools_list(JB *b)
{
    int i;
    jb_put(b, "{\"tools\":[");
    for (i = 0; i < NTOOLS; i++) {
        if (i) jb_put(b, ",");
        jb_put(b, "{\"name\":");
        jb_escaped(b, TOOLS[i][0]);
        jb_put(b, ",\"description\":");
        jb_escaped(b, TOOLS[i][1]);
        jb_put(b, ",\"inputSchema\":");
        jb_put(b, TOOLS[i][2]);
        jb_put(b, "}");
    }
    jb_put(b, "]}");
}

/* ---------- results ---------- */

static void set_if(JVal *o, const char *key, const char *s)
{
    if (s && *s) json_obj_set(o, key, json_str(s));
}

/* with_col / with_project: get_board groups by both, so it leaves them out */
static JVal *task_json(Board *b, const Task *t, int with_col, int with_project)
{
    JVal *o = json_new(JV_OBJ);
    json_obj_set(o, "id", json_num(t->id));
    json_obj_set(o, "title", json_str(t->title));
    if (with_col) json_obj_set(o, "column", json_str(COL_NAMES[t->col]));
    if (with_project) {
        Project *p = project_find(b, t->project_id);
        json_obj_set(o, "projectId", json_num(t->project_id));
        if (p) json_obj_set(o, "project", json_str(p->name));
    }
    if (t->prio) json_obj_set(o, "priority", json_str(PRIO_NAMES[t->prio]));
    set_if(o, "description", t->desc);
    set_if(o, "blockedReason", t->blocked_reason);
    set_if(o, "log", t->log);
    set_if(o, "createdAt", t->created_at);
    set_if(o, "startedAt", t->started_at);
    set_if(o, "blockedAt", t->blocked_at);
    set_if(o, "doneAt", t->done_at);
    return o;
}

static JVal *project_json(Board *b, const Project *p)
{
    JVal *o = json_new(JV_OBJ);
    json_obj_set(o, "id", json_num(p->id));
    json_obj_set(o, "name", json_str(p->name));
    set_if(o, "description", p->desc);
    json_obj_set(o, "tasks", json_num(project_task_count(b, p->id)));
    if (p->id == b->active_project_id) json_obj_set(o, "active", json_bool(1));
    return o;
}

static char *dump(JVal *v)
{
    JB out;
    jb_init(&out);
    jb_print(&out, v, 0);
    json_free(v);
    return jb_take(&out);
}

static char *err(const char *msg, int *is_error)
{
    JB out;
    *is_error = 1;
    jb_init(&out);
    jb_put(&out, "{\"error\":");
    jb_escaped(&out, msg);
    jb_put(&out, "}");
    return jb_take(&out);
}

static char *ok_task(Board *b, int id)
{
    Task *t = task_find(b, id);
    JVal *o = json_new(JV_OBJ);
    json_obj_set(o, "ok", json_bool(1));
    if (t) json_obj_set(o, "task", task_json(b, t, 1, 1));
    return dump(o);
}

/* priority argument: "none|low|medium|high" or 0..3; -1 = absent, -2 = invalid */
static int prio_arg(const JVal *a)
{
    const JVal *v = json_get(a, "priority");
    if (!v || v->t == JV_NULL) return -1;
    if (v->t == JV_NUM) return v->n < 0 ? 0 : v->n > 3 ? 3 : (int)v->n;
    if (v->t == JV_STR) { int p = prio_from_name(v->s); return p < 0 ? -2 : p; }
    return -2;
}

static int has(const JVal *a, const char *key)
{
    const JVal *v = json_get(a, key);
    return v && v->t != JV_NULL;
}

/* project argument: explicit id, else the active project; 0 if the explicit one does not exist */
static int project_arg(Board *b, const JVal *a)
{
    int id = has(a, "projectId") ? (int)jnum(a, "projectId", 0) : b->active_project_id;
    return project_find(b, id) ? id : 0;
}

static char *run_tool(Board *b, const char *name, const JVal *a, int *is_error)
{
    int i;
    if (!strcmp(name, "list_projects")) {
        JVal *arr = json_new(JV_ARR);
        for (i = 0; i < b->nprojects; i++) json_arr_push(arr, project_json(b, &b->projects[i]));
        return dump(arr);
    }
    if (!strcmp(name, "create_project")) {
        const char *nm = jstr(a, "name", "");
        if (!*nm) return err("name required", is_error);
        return dump(project_json(b, project_add(b, nm, jstr(a, "description", ""))));
    }
    if (!strcmp(name, "update_project") || !strcmp(name, "delete_project") || !strcmp(name, "set_active_project")) {
        int id = (int)jnum(a, "id", 0);
        Project *p = project_find(b, id);
        if (!p) return err("no such project", is_error);
        if (name[0] == 'u') {
            const char *nm = jstr(a, "name", NULL);
            if (nm && !*nm) return err("name cannot be empty", is_error);
            project_set(b, p, nm, jstr(a, "description", NULL));
            return dump(project_json(b, project_find(b, id)));
        }
        if (name[0] == 's') {
            project_activate(b, id);
            return xstrdup("{\"ok\":true}");
        }
        switch (project_delete(b, id)) {
        case -2: return err("project still has tasks; move or delete them first", is_error);
        case -3: return err("cannot delete the last project", is_error);
        }
        return xstrdup("{\"ok\":true}");
    }
    if (!strcmp(name, "list_tasks") || !strcmp(name, "get_board")) {
        int pid = has(a, "projectId") || name[0] == 'g' ? project_arg(b, a) : 0, col = -1, c;
        if ((has(a, "projectId") || name[0] == 'g') && !pid) return err("no such project", is_error);
        if (has(a, "column") && (col = col_from_name(jstr(a, "column", ""))) < 0) return err("unknown column", is_error);
        if (name[0] == 'l') {
            JVal *arr = json_new(JV_ARR);
            for (i = 0; i < b->ntasks; i++) {
                const Task *t = &b->tasks[i];
                if ((!pid || t->project_id == pid) && (col < 0 || t->col == col)) json_arr_push(arr, task_json(b, t, col < 0, !pid));
            }
            return dump(arr);
        } else {
            JVal *root = json_new(JV_OBJ);
            json_obj_set(root, "project", project_json(b, project_find(b, pid)));
            for (c = 0; c < MAX_COLS; c++) {
                JVal *arr = json_obj_set(root, COL_NAMES[c], json_new(JV_ARR));
                for (i = 0; i < b->ntasks; i++)
                    if (b->tasks[i].project_id == pid && b->tasks[i].col == c) json_arr_push(arr, task_json(b, &b->tasks[i], 0, 0));
            }
            return dump(root);
        }
    }
    if (!strcmp(name, "create_task")) {
        const char *title = jstr(a, "title", "");
        int col = has(a, "column") ? col_from_name(jstr(a, "column", "")) : COL_BACKLOG, prio = prio_arg(a), pid = project_arg(b, a);
        if (!*title) return err("title required", is_error);
        if (col < 0) return err("unknown column", is_error);
        if (prio == -2) return err("priority must be none, low, medium or high", is_error);
        if (!pid) return err("no such project", is_error);
        return ok_task(b, task_add(b, pid, col, title, jstr(a, "description", ""), prio < 0 ? 0 : prio, jstr(a, "blockedReason", ""))->id);
    }
    if (!strcmp(name, "move_task")) {
        int id = (int)jnum(a, "id", 0), col = col_from_name(jstr(a, "column", ""));
        Task *t = task_find(b, id);
        if (!t) return err("no such task", is_error);
        if (col < 0) return err("unknown column", is_error);
        if (t->col != col) task_place(b, id, col, -1);
        return ok_task(b, id);
    }
    if (!strcmp(name, "update_task")) {
        static const char *const dates[] = { "createdAt", "startedAt", "blockedAt", "doneAt" };
        int id = (int)jnum(a, "id", 0), prio = prio_arg(a), pid = has(a, "projectId") ? project_arg(b, a) : -1;
        const char *title = jstr(a, "title", NULL);
        Task *t = task_find(b, id);
        if (!t) return err("no such task", is_error);
        if (title && !*title) return err("title cannot be empty", is_error);
        if (prio == -2) return err("priority must be none, low, medium or high", is_error);
        if (!pid) return err("no such project", is_error);
        for (i = 0; i < 4; i++)
            if (json_get(a, dates[i]) && !date_ok(jstr(a, dates[i], "?")))
                return err("dates are \"YYYY-MM-DD HH:MM:SS\" (or \"\" to clear one)", is_error);
        if (title || has(a, "description") || has(a, "blockedReason"))
            task_set_text(b, t, title, jstr(a, "description", NULL), jstr(a, "blockedReason", NULL));
        if (prio >= 0) task_set_prio(b, t, prio);
        if (pid > 0) task_move_project(b, t, pid);
        for (i = 0; i < 4; i++)
            if (json_get(a, dates[i]) && (t = task_find(b, id)) != NULL) {
                char *f = i == 0 ? t->created_at : i == 1 ? t->started_at : i == 2 ? t->blocked_at : t->done_at;
                task_set_date(b, t, f, jstr(a, dates[i], ""));
            }
        return ok_task(b, id);
    }
    if (!strcmp(name, "delete_task")) {
        if (!task_delete(b, (int)jnum(a, "id", 0))) return err("no such task", is_error);
        return xstrdup("{\"ok\":true}");
    }
    return err("unknown tool", is_error);
}

char *mcp_call(const char *name, const JVal *args, int *is_error)
{
    Board *b;
    char *res;
    *is_error = 0;
    if (!(b = store_begin())) return err("the board file is not valid JSON; fix or remove it", is_error);
    res = run_tool(b, name, args, is_error);
    if (!store_end()) {
        free(res);
        res = err("could not save the board file", is_error);
    }
    return res;
}

/* ---------- JSON-RPC ---------- */

static void rpc_head(JB *b, const JVal *id)
{
    jb_put(b, "{\"jsonrpc\":\"2.0\",\"id\":");
    if (id && (id->t == JV_NUM || id->t == JV_STR)) jb_print(b, id, 0);
    else jb_put(b, "null");
}

static char *rpc_error(const JVal *id, int code, const char *msg)
{
    JB b;
    jb_init(&b);
    rpc_head(&b, id);
    jb_printf(&b, ",\"error\":{\"code\":%d,\"message\":", code);
    jb_escaped(&b, msg);
    jb_put(&b, "}}");
    return jb_take(&b);
}

char *mcp_handle(const char *line)
{
    JVal *m = json_parse(line);
    const JVal *id, *method;
    const char *mn;
    JB b;
    if (!m) return rpc_error(NULL, -32700, "parse error");
    if (m->t != JV_OBJ) { json_free(m); return rpc_error(NULL, -32600, "invalid request"); }
    id = json_get(m, "id");
    method = json_get(m, "method");
    if (!method || method->t != JV_STR) {
        char *r = id && !json_get(m, "result") && !json_get(m, "error") ? rpc_error(id, -32600, "invalid request: no method")
                                                                          : NULL; /* a response to us: we never ask */
        json_free(m);
        return r;
    }
    mn = method->s;
    if (!id) { json_free(m); return NULL; } /* notification (notifications/initialized, cancelled, ...) */

    jb_init(&b);
    rpc_head(&b, id);
    if (!strcmp(mn, "initialize")) {
        static const char *const known[] = { "2024-11-05", "2025-03-26", "2025-06-18" };
        const char *want = jstr(json_get(m, "params"), "protocolVersion", ""), *ver = known[2]; /* unknown: our latest */
        int i;
        for (i = 0; i < 3; i++)
            if (!strcmp(want, known[i])) ver = known[i];
        jb_printf(&b, ",\"result\":{\"protocolVersion\":\"%s\",\"capabilities\":{\"tools\":{}},"
                      "\"serverInfo\":{\"name\":\"kanban\",\"version\":\"" SERVER_VERSION "\"}}}", ver);
    } else if (!strcmp(mn, "ping")) {
        jb_put(&b, ",\"result\":{}}");
    } else if (!strcmp(mn, "tools/list")) {
        jb_put(&b, ",\"result\":");
        tools_list(&b);
        jb_put(&b, "}");
    } else if (!strcmp(mn, "tools/call")) {
        const JVal *pr = json_get(m, "params");
        const char *name = jstr(pr, "name", NULL);
        int is_error = 0;
        char *text;
        if (!name) {
            jb_free(&b);
            b.buf = rpc_error(id, -32602, "missing tool name");
            json_free(m);
            return b.buf;
        }
        text = mcp_call(name, json_get(pr, "arguments"), &is_error);
        jb_put(&b, ",\"result\":{\"content\":[{\"type\":\"text\",\"text\":");
        jb_escaped(&b, text);
        jb_put(&b, is_error ? "}],\"isError\":true}}" : "}]}}");
        free(text);
    } else {
        jb_free(&b);
        b.buf = rpc_error(id, -32601, "method not found");
    }
    json_free(m);
    return b.buf;
}

/* ---------- transports ---------- */

typedef int (*ReadFn)(void *ctx, char *buf, int cap);  /* bytes read, <= 0 at the end */
typedef void (*WriteFn)(void *ctx, const char *s, int n);

#define MAX_LINE (64u * 1024 * 1024) /* a longer message is refused (it would only grow the buffer until abort) */

static void send_line(WriteFn wr, void *ctx, char *resp)
{
    wr(ctx, resp, (int)strlen(resp));
    wr(ctx, "\n", 1);
    free(resp);
}

/* Reads newline-delimited messages of any length up to MAX_LINE and answers each one. Each stream has its own
   thread, the only one writing to it. strict (TCP): the first line that is not a JSON object closes the connection,
   so a web page cannot use the port (a browser's request starts with "POST / HTTP/1.1"). */
static void serve(ReadFn rd, WriteFn wr, void *ctx, int strict)
{
    size_t cap = 65536, len = 0, scan = 0;
    char *buf = (char *)xrealloc(NULL, cap);
    int skip = 0; /* inside a line longer than MAX_LINE: dropped up to its newline */
    for (;;) {
        char *nl;
        int n;
        if (cap - len < 32768) { cap *= 2; buf = (char *)xrealloc(buf, cap); }
        n = rd(ctx, buf + len, (int)(cap - len - 1));
        if (n <= 0) break;
        len += (size_t)n;
        buf[len] = 0;
        while ((nl = (char *)memchr(buf + scan, '\n', len - scan)) != NULL) {
            char *start = buf, *resp;
            *nl = 0;
            if (nl > start && nl[-1] == '\r') nl[-1] = 0;
            while (*start == ' ' || *start == '\t') start++;
            if (skip) {
                skip = 0;
                send_line(wr, ctx, rpc_error(NULL, -32600, "message too large"));
            } else if (*start) {
                if (strict && *start != '{') goto done;
                if ((resp = mcp_handle(start)) != NULL) {
                    int bad = strict && strstr(resp, "\"code\":-32700") != NULL;
                    send_line(wr, ctx, resp);
                    if (bad) goto done;
                }
            }
            len -= (size_t)(nl + 1 - buf);
            memmove(buf, nl + 1, len + 1);
            scan = 0;
        }
        scan = len;
        if (len > MAX_LINE) {
            if (strict) goto done;
            skip = 1;
            len = scan = 0;
        }
    }
    if (len && !skip) { /* a last line without a newline */
        char *resp = mcp_handle(buf);
        if (resp) send_line(wr, ctx, resp);
    }
done:
    free(buf);
}

static int stdio_read(void *ctx, char *buf, int cap)
{
    DWORD got = 0;
    (void)ctx;
    if (!ReadFile(GetStdHandle(STD_INPUT_HANDLE), buf, (DWORD)cap, &got, NULL)) return -1;
    return (int)got;
}

static void stdio_write(void *ctx, const char *s, int n)
{
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD w;
    (void)ctx;
    while (n > 0 && WriteFile(h, s, (DWORD)n, &w, NULL) && w > 0) s += w, n -= (int)w;
}

void mcp_serve_stdio(void) { serve(stdio_read, stdio_write, NULL, 0); }

static int tcp_read(void *ctx, char *buf, int cap) { return recv(*(SOCKET *)ctx, buf, cap, 0); }

static void tcp_write(void *ctx, const char *s, int n)
{
    while (n > 0) {
        int w = send(*(SOCKET *)ctx, s, n, 0);
        if (w <= 0) break;
        s += w;
        n -= w;
    }
}

static DWORD WINAPI tcp_client(LPVOID arg)
{
    SOCKET s = (SOCKET)(UINT_PTR)arg;
    serve(tcp_read, tcp_write, &s, 1);
    closesocket(s);
    return 0;
}

static SOCKET g_listen = INVALID_SOCKET;

static DWORD WINAPI tcp_accept(LPVOID arg)
{
    (void)arg;
    for (;;) {
        SOCKET cs = accept(g_listen, NULL, NULL);
        HANDLE th;
        if (cs == INVALID_SOCKET) break;
        th = CreateThread(NULL, 0, tcp_client, (LPVOID)(UINT_PTR)cs, 0, NULL);
        if (th) CloseHandle(th);
        else closesocket(cs);
    }
    return 0;
}

int mcp_listen_tcp(int port)
{
    WSADATA wd;
    struct sockaddr_in sa;
    HANDLE th;
    if (port <= 0 || port > 65535 || WSAStartup(MAKEWORD(2, 2), &wd) != 0) return 0;
    g_listen = socket(AF_INET, SOCK_STREAM, 0);
    if (g_listen == INVALID_SOCKET) return 0;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sa.sin_port = htons((unsigned short)port);
    if (bind(g_listen, (struct sockaddr *)&sa, sizeof sa) != 0 || listen(g_listen, 8) != 0) {
        closesocket(g_listen);
        g_listen = INVALID_SOCKET;
        return 0;
    }
    th = CreateThread(NULL, 0, tcp_accept, NULL, 0, NULL);
    if (th) CloseHandle(th);
    return th != NULL;
}
