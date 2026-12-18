/*
 * kanban - dependency-free Kanban board with stdio MCP support.
 *
 *  - Acts as an MCP server over newline-delimited JSON-RPC on stdio.
 *  - Console and Win32 UIs support local task management.
 *
 * Build: cl /std:c11 /W3 /D_CRT_SECURE_NO_WARNINGS json.c kanban.c /Fe:kanban.exe gdi32.lib user32.lib /link /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup
 */
#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <io.h>
#include <conio.h>
#include "json.h"

#define PROTO_VERSION "2024-11-05"
#define MAX_COLS 4
#define MAX_LINE 65536
#define MENU_PROJECT_ADD 21
#define MENU_PROJECT_EDIT 22
#define ID_PROJECT_LIST 201
#define ID_PROJECT_ADD 202
#define ID_PROJECT_EDIT 203
#define ID_PROJECT_DELETE 204

/* ---------------- store ---------------- */

static const char *COL_NAMES[MAX_COLS] = { "backlog", "in_progress", "blocked", "done" };

typedef struct Project {
    int id;
    char *name, *desc;
    char created_at[32], updated_at[32];
} Project;
static Project *g_projects = NULL;
static int g_nprojects = 0, g_project_cap = 0, g_next_project_id = 1, g_active_project_id = 1;

typedef struct Task {
    int id;
    int project_id;
    char *title, *desc, *log;
    char *blocked_reason;
    int col;              /* index into COL_NAMES */
    int prio;             /* 0 none, 1 low, 2 medium, 3 high */
    char updated[32], created_at[32], started_at[32], blocked_at[32], done_at[32];
} Task;

static Task *g_tasks = NULL;
static int g_ntasks = 0, g_cap = 0, g_next_id = 1;
static CRITICAL_SECTION g_cs;      /* store */
static CRITICAL_SECTION g_io_cs;   /* stdout / conns writes */
static const char *g_file = NULL;
static char g_default_file[32768];
static FILETIME g_seen_file_time;
static int g_seen_file_time_valid = 0;
static volatile int g_running = 1;

static int board_file_time(FILETIME *out) {
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExA(g_file, GetFileExInfoStandard, &data) ||
        (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return 0;
    *out = data.ftLastWriteTime;
    return 1;
}

static char *xstr(const char *s) { size_t n = strlen(s) + 1; char *r = (char *)malloc(n); if (r) memcpy(r, s, n); return r; }

static void now_str(char *out, size_t n) {
    SYSTEMTIME t; GetLocalTime(&t);
    sprintf(out, "%04d-%02d-%02d %02d:%02d:%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
}

static Task *find_task(int id) {
    int i;
    for (i = 0; i < g_ntasks; i++) if (g_tasks[i].id == id) return &g_tasks[i];
    return NULL;
}

static Project *find_project(int id) {
    int i;
    for (i = 0; i < g_nprojects; i++) if (g_projects[i].id == id) return &g_projects[i];
    return NULL;
}

static void ensure_project(void) {
    Project *p;
    if (g_nprojects) return;
    if (g_project_cap < 1) { g_project_cap = 8; g_projects = (Project *)realloc(g_projects, sizeof(Project) * g_project_cap); }
    p = &g_projects[g_nprojects++]; memset(p, 0, sizeof(*p));
    p->id = g_next_project_id = g_active_project_id = 1; g_next_project_id = 2;
    p->name = xstr("My project"); p->desc = xstr("");
    now_str(p->created_at, sizeof(p->created_at)); strcpy(p->updated_at, p->created_at);
}

static void sort_done_desc(void) {
    int i, j;
    for (i = 0; i < g_ntasks; i++) if (g_tasks[i].col == 3)
        for (j = i + 1; j < g_ntasks; j++) if (g_tasks[j].col == 3 && strcmp(g_tasks[j].done_at, g_tasks[i].done_at) > 0) {
            Task tmp = g_tasks[i]; g_tasks[i] = g_tasks[j]; g_tasks[j] = tmp;
        }
}

static int save_board(void) {
    JB b; int i;
    JVal *root = json_new(JV_OBJ), *arr = json_new(JV_ARR), *projects = json_new(JV_ARR);
    json_obj_set(root, "next_id", json_num(g_next_id));
    json_obj_set(root, "next_project_id", json_num(g_next_project_id));
    json_obj_set(root, "active_project_id", json_num(g_active_project_id));
    for (i = 0; i < g_nprojects; i++) {
        JVal *p = json_new(JV_OBJ);
        json_obj_set(p, "id", json_num(g_projects[i].id));
        json_obj_set(p, "name", json_str(g_projects[i].name));
        json_obj_set(p, "description", json_str(g_projects[i].desc));
        json_obj_set(p, "createdAt", json_str(g_projects[i].created_at));
        json_obj_set(p, "updatedAt", json_str(g_projects[i].updated_at));
        json_arr_push(projects, p);
    }
    json_obj_set(root, "projects", projects);
    json_obj_set(root, "tasks", arr);
    for (i = 0; i < g_ntasks; i++) {
        JVal *t = json_new(JV_OBJ);
        json_obj_set(t, "id", json_num(g_tasks[i].id));
        json_obj_set(t, "projectId", json_num(g_tasks[i].project_id));
        json_obj_set(t, "title", json_str(g_tasks[i].title));
        json_obj_set(t, "desc", json_str(g_tasks[i].desc));
        json_obj_set(t, "column", json_str(COL_NAMES[g_tasks[i].col]));
        json_obj_set(t, "prio", json_num(g_tasks[i].prio));
        json_obj_set(t, "log", json_str(g_tasks[i].log));
        json_obj_set(t, "updated", json_str(g_tasks[i].updated));
        json_obj_set(t, "blockedReason", json_str(g_tasks[i].blocked_reason));
        json_obj_set(t, "createdAt", json_str(g_tasks[i].created_at));
        json_obj_set(t, "startedAt", json_str(g_tasks[i].started_at));
        json_obj_set(t, "blockedAt", json_str(g_tasks[i].blocked_at));
        json_obj_set(t, "doneAt", json_str(g_tasks[i].done_at));
        json_arr_push(arr, t);
    }
    jb_init(&b);
    jb_print(&b, root, 0);
    FILE *f = fopen(g_file, "w");
    if (f) {
        int ok = fwrite(b.buf, 1, b.len, f) == (size_t)b.len;
        if (fclose(f) != 0) ok = 0;
        if (ok) {
        g_seen_file_time_valid = board_file_time(&g_seen_file_time);
        json_free(root);
        jb_free(&b);
        return 1;
        }
    }
    json_free(root);
    jb_free(&b);
    return 0;
}

static int load_board(void) {
    FILE *f = fopen(g_file, "r");
    JB b; size_t got;
    JVal *root, *arr, *projects;
    int i, migrated = 0;
    if (!f) return 0;
    jb_init(&b);
    while ((got = fread(b.buf + b.len, 1, b.cap - b.len - 1, f)) > 0) {
        b.len += (int)got;
        b.buf[b.len] = 0;
        if (b.len + 1 >= b.cap) { b.cap *= 2; b.buf = (char *)realloc(b.buf, b.cap); }
    }
    fclose(f);
    root = json_parse(b.buf);
    jb_free(&b);
    if (!root) return 0;
    for (i = 0; i < g_ntasks; i++) {
        free(g_tasks[i].title); free(g_tasks[i].desc); free(g_tasks[i].log); free(g_tasks[i].blocked_reason);
    }
    g_ntasks = 0;
    for (i = 0; i < g_nprojects; i++) { free(g_projects[i].name); free(g_projects[i].desc); }
    g_nprojects = 0;
    g_next_id = 1;
    g_next_id = (int)jnum(root, "next_id", 1);
    g_next_project_id = (int)jnum(root, "next_project_id", 1);
    g_active_project_id = (int)jnum(root, "active_project_id", 1);
    projects = (JVal *)json_get(root, "projects");
    if (!projects || projects->t != JV_ARR) migrated = 1;
    if (projects && projects->t == JV_ARR) for (i = 0; i < projects->nitems; i++) {
        JVal *v = projects->items[i]; Project *p;
        if (g_nprojects >= g_project_cap) { g_project_cap = g_project_cap ? g_project_cap * 2 : 8; g_projects = (Project *)realloc(g_projects, sizeof(Project) * g_project_cap); }
        p = &g_projects[g_nprojects++]; memset(p, 0, sizeof(*p));
        p->id = (int)jnum(v, "id", g_next_project_id++);
        p->name = xstr(jstr(v, "name", "Untitled project")); p->desc = xstr(jstr(v, "description", ""));
        strcpy(p->created_at, jstr(v, "createdAt", "")); strcpy(p->updated_at, jstr(v, "updatedAt", ""));
        if (p->id >= g_next_project_id) g_next_project_id = p->id + 1;
    }
    if (g_nprojects == 0) {
        Project *p;
        g_project_cap = g_project_cap ? g_project_cap : 8; g_projects = (Project *)realloc(g_projects, sizeof(Project) * g_project_cap);
        p = &g_projects[g_nprojects++]; memset(p, 0, sizeof(*p)); p->id = 1; p->name = xstr("My project"); p->desc = xstr("");
        now_str(p->created_at, sizeof(p->created_at)); strcpy(p->updated_at, p->created_at); g_next_project_id = 2; g_active_project_id = 1;
    }
    if (!find_project(g_active_project_id)) g_active_project_id = g_projects[0].id;
    arr = (JVal *)json_get(root, "tasks");
    if (arr && arr->t == JV_ARR) {
        for (i = 0; i < arr->nitems; i++) {
            JVal *t = arr->items[i];
            Task *tk;
            int c = 0;
            const char *cn = jstr(t, "column", "backlog");
            while (c < MAX_COLS && strcmp(cn, COL_NAMES[c]) != 0) c++;
            if (g_ntasks >= g_cap) { g_cap = g_cap ? g_cap * 2 : 16; g_tasks = (Task *)realloc(g_tasks, sizeof(Task) * g_cap); }
            tk = &g_tasks[g_ntasks++];
            memset(tk, 0, sizeof(*tk));
            tk->id = (int)jnum(t, "id", g_next_id);
            if (!json_get(t, "projectId")) migrated = 1;
            tk->project_id = (int)jnum(t, "projectId", g_projects[0].id);
            if (!find_project(tk->project_id)) tk->project_id = g_projects[0].id;
            tk->title = xstr(jstr(t, "title", ""));
            tk->desc = xstr(jstr(t, "desc", ""));
            tk->log = xstr(jstr(t, "log", ""));
            tk->blocked_reason = xstr(jstr(t, "blockedReason", ""));
            tk->col = c < MAX_COLS ? c : 0;
            tk->prio = (int)jnum(t, "prio", 0);
            strcpy(tk->updated, jstr(t, "updated", ""));
            strcpy(tk->created_at, jstr(t, "createdAt", ""));
            strcpy(tk->started_at, jstr(t, "startedAt", ""));
            strcpy(tk->blocked_at, jstr(t, "blockedAt", ""));
            strcpy(tk->done_at, jstr(t, "doneAt", ""));
            if (!tk->created_at[0]) strcpy(tk->created_at, tk->updated);
            if (tk->id >= g_next_id) g_next_id = tk->id + 1;
        }
    }
    json_free(root);
    if (migrated) save_board();
    g_seen_file_time_valid = board_file_time(&g_seen_file_time);
    return 1;
}

static int reload_board_if_changed(void) {
    FILETIME current;
    if (!board_file_time(&current)) return 0;
    if (g_seen_file_time_valid && CompareFileTime(&current, &g_seen_file_time) == 0) return 0;
    return load_board();
}

/* ---------------- connections (MCP clients) ---------------- */

typedef struct Conn {
    SOCKET s;
    int stdio;
    struct Conn *next;
} Conn;

static Conn *g_conns = NULL;
static CRITICAL_SECTION g_conn_cs;

static void conn_add(Conn *c) {
    EnterCriticalSection(&g_conn_cs);
    c->next = g_conns;
    g_conns = c;
    LeaveCriticalSection(&g_conn_cs);
}
static void conn_del(Conn *c) {
    Conn **pp = &g_conns;
    EnterCriticalSection(&g_conn_cs);
    while (*pp && *pp != c) pp = &(*pp)->next;
    if (*pp) *pp = c->next;
    LeaveCriticalSection(&g_conn_cs);
}

static void send_line(Conn *c, const char *text) {
    if (c->stdio) {
        EnterCriticalSection(&g_io_cs);
        fputs(text, stdout);
        fputc('\n', stdout);
        fflush(stdout);
        LeaveCriticalSection(&g_io_cs);
    } else {
        const char *p = text;
        int left = (int)strlen(text);
        EnterCriticalSection(&g_io_cs);
        while (left > 0) {
            int n = send(c->s, p, left, 0);
            if (n <= 0) break;
            p += n; left -= n;
        }
        if (left == 0) send(c->s, "\n", 1, 0);
        LeaveCriticalSection(&g_io_cs);
    }
}

static void broadcast(const char *text) {
    Conn *c;
    EnterCriticalSection(&g_conn_cs);
    for (c = g_conns; c; c = c->next) send_line(c, text);
    LeaveCriticalSection(&g_conn_cs);
}

static void notify_changed(const char *reason) {
    JB b;
    jb_init(&b);
    jb_put(&b, "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/kanban/changed\",\"params\":{\"reason\":");
    jb_escaped(&b, reason);
    jb_put(&b, "}}");
    broadcast(b.buf);
    jb_free(&b);
}

/* ---------------- tools ---------------- */

static int prio_from(const JVal *a) { /* "low"|"medium"|"high" or 0..3 */
    const JVal *v = json_get(a, "priority");
    if (!v) return 0;
    if (v->t == JV_NUM) { int p = (int)v->n; return p < 0 ? 0 : (p > 3 ? 3 : p); }
    if (v->t == JV_STR) {
        if (!strcmp(v->s, "low")) return 1;
        if (!strcmp(v->s, "medium") || !strcmp(v->s, "med")) return 2;
        if (!strcmp(v->s, "high")) return 3;
    }
    return 0;
}

static JVal *task_to_json(const Task *t) {
    JVal *o = json_new(JV_OBJ);
    json_obj_set(o, "id", json_num(t->id));
    json_obj_set(o, "projectId", json_num(t->project_id));
    { Project *p = find_project(t->project_id); if (p) json_obj_set(o, "projectName", json_str(p->name)); }
    json_obj_set(o, "title", json_str(t->title));
    json_obj_set(o, "desc", json_str(t->desc));
    json_obj_set(o, "column", json_str(COL_NAMES[t->col]));
    json_obj_set(o, "prio", json_num(t->prio));
    json_obj_set(o, "log", json_str(t->log));
    json_obj_set(o, "updated", json_str(t->updated));
    json_obj_set(o, "blockedReason", json_str(t->blocked_reason));
    json_obj_set(o, "createdAt", json_str(t->created_at));
    json_obj_set(o, "startedAt", json_str(t->started_at));
    json_obj_set(o, "blockedAt", json_str(t->blocked_at));
    json_obj_set(o, "doneAt", json_str(t->done_at));
    return o;
}

static JVal *project_to_json(const Project *p) {
    JVal *o = json_new(JV_OBJ);
    json_obj_set(o, "id", json_num(p->id)); json_obj_set(o, "name", json_str(p->name));
    json_obj_set(o, "description", json_str(p->desc)); json_obj_set(o, "createdAt", json_str(p->created_at));
    json_obj_set(o, "updatedAt", json_str(p->updated_at)); json_obj_set(o, "active", json_bool(p->id == g_active_project_id));
    return o;
}

static void move_task_locked(int id, int col, const char *who) {
    Task *t = find_task(id);
    if (!t || t->col == col) return;
    t->col = col;
    if (col == 1 && !t->started_at[0]) now_str(t->started_at, sizeof(t->started_at));
    if (col == 2) now_str(t->blocked_at, sizeof(t->blocked_at));
    if (col == 3) now_str(t->done_at, sizeof(t->done_at));
    now_str(t->updated, sizeof(t->updated));
    sort_done_desc();
    save_board();
    notify_changed(who);
}

/* Move a task to slot `slot` (0-based) within column `col`, reordering the array. */
static void reorder_locked(int id, int col, int slot) {
    Task *t = find_task(id);
    Task tmp;
    int from, pos, i, seen = 0;
    if (!t) return;
    tmp = *t; /* removal below shifts other tasks over `t`, so keep a copy */
    from = (int)(t - g_tasks);
    memmove(&g_tasks[from], &g_tasks[from + 1], sizeof(Task) * (g_ntasks - from - 1));
    g_ntasks--;
    for (i = 0; i < g_ntasks; i++)
        if (g_tasks[i].col == col && g_tasks[i].project_id == g_active_project_id) { if (seen++ == slot) { pos = i; goto ins; } }
    pos = g_ntasks; /* end of column */
ins:
    if (g_ntasks >= g_cap) { g_cap = g_cap ? g_cap * 2 : 16; g_tasks = (Task *)realloc(g_tasks, sizeof(Task) * g_cap); }
    memmove(&g_tasks[pos + 1], &g_tasks[pos], sizeof(Task) * (g_ntasks - pos));
    g_tasks[pos] = tmp;
    g_ntasks++;
    t = &g_tasks[pos];
    t->col = col;
    now_str(t->updated, sizeof(t->updated));
    sort_done_desc();
    save_board();
    notify_changed("move");
}

/* Returns malloc'd text for tools/call content. */
static char *call_tool(const char *name, const JVal *a) {
    JB b;
    jb_init(&b);
    if (strcmp(name, "list_projects") == 0) {
        int i; JVal *arr = json_new(JV_ARR);
        EnterCriticalSection(&g_cs);
        for (i = 0; i < g_nprojects; i++) json_arr_push(arr, project_to_json(&g_projects[i]));
        LeaveCriticalSection(&g_cs); jb_print(&b, arr, 2); json_free(arr);
    } else if (strcmp(name, "create_project") == 0) {
        const char *nm = jstr(a, "name", NULL), *desc = jstr(a, "description", ""); Project *p; int id;
        if (!nm || !*nm) { jb_put(&b, "{\"error\":\"name required\"}"); return b.buf; }
        EnterCriticalSection(&g_cs);
        if (g_nprojects >= g_project_cap) { g_project_cap = g_project_cap ? g_project_cap * 2 : 8; g_projects = (Project *)realloc(g_projects, sizeof(Project) * g_project_cap); }
        p = &g_projects[g_nprojects++]; memset(p, 0, sizeof(*p)); p->id = g_next_project_id++;
        p->name = xstr(nm); p->desc = xstr(desc); now_str(p->created_at, sizeof(p->created_at)); strcpy(p->updated_at, p->created_at);
        id = p->id; save_board(); LeaveCriticalSection(&g_cs); notify_changed("project_create");
        sprintf(b.buf, "{\"id\":%d}", id);
    } else if (strcmp(name, "update_project") == 0) {
        int id = (int)jnum(a, "id", 0); const char *nm = jstr(a, "name", NULL), *desc = jstr(a, "description", NULL); Project *p;
        EnterCriticalSection(&g_cs); p = find_project(id);
        if (!p) jb_put(&b, "{\"error\":\"no such project\"}");
        else {
            if (nm) { free(p->name); p->name = xstr(nm); }
            if (desc) { free(p->desc); p->desc = xstr(desc); }
            now_str(p->updated_at, sizeof(p->updated_at)); save_board(); jb_put(&b, "{\"ok\":true}");
        }
        LeaveCriticalSection(&g_cs); if (p && (nm || desc)) notify_changed("project_update");
    } else if (strcmp(name, "delete_project") == 0) {
        int id = (int)jnum(a, "id", 0), i, has_tasks = 0, ok = 0; Project *p;
        EnterCriticalSection(&g_cs); p = find_project(id);
        if (p) for (i = 0; i < g_ntasks; i++) if (g_tasks[i].project_id == id) { has_tasks = 1; break; }
        if (!p) jb_put(&b, "{\"error\":\"no such project\"}");
        else if (has_tasks) jb_put(&b, "{\"error\":\"project still has tasks; move or delete them first\"}");
        else if (g_nprojects == 1) jb_put(&b, "{\"error\":\"cannot delete the last project\"}");
        else {
            i = (int)(p - g_projects); free(p->name); free(p->desc); memmove(&g_projects[i], &g_projects[i+1], sizeof(Project) * (g_nprojects-i-1)); g_nprojects--;
            if (g_active_project_id == id) g_active_project_id = g_projects[0].id;
            ok = save_board(); jb_put(&b, ok ? "{\"ok\":true}" : "{\"error\":\"could not save board file\"}");
        }
        LeaveCriticalSection(&g_cs); if (ok) notify_changed("project_delete");
    } else if (strcmp(name, "set_active_project") == 0) {
        int id = (int)jnum(a, "id", 0); Project *p;
        EnterCriticalSection(&g_cs); p = find_project(id);
        if (!p) jb_put(&b, "{\"error\":\"no such project\"}");
        else { g_active_project_id = id; save_board(); jb_put(&b, "{\"ok\":true}"); }
        LeaveCriticalSection(&g_cs); if (p) notify_changed("project_select");
    } else if (strcmp(name, "list_tasks") == 0) {
        int i, pid = (int)jnum(a, "projectId", 0);
        JVal *arr = json_new(JV_ARR);
        EnterCriticalSection(&g_cs);
        for (i = 0; i < g_ntasks; i++) if (!pid || g_tasks[i].project_id == pid) json_arr_push(arr, task_to_json(&g_tasks[i]));
        LeaveCriticalSection(&g_cs);
        jb_print(&b, arr, 2);
        json_free(arr);
    } else if (strcmp(name, "get_board") == 0) {
        int i, c, pid = (int)jnum(a, "projectId", g_active_project_id);
        JVal *root = json_new(JV_OBJ);
        EnterCriticalSection(&g_cs);
        { Project *p = find_project(pid); if (!p) { LeaveCriticalSection(&g_cs); json_free(root); jb_put(&b, "{\"error\":\"no such project\"}"); return b.buf; }
          json_obj_set(root, "project", project_to_json(p)); }
        for (c = 0; c < MAX_COLS; c++) {
            JVal *arr = json_new(JV_ARR);
            for (i = 0; i < g_ntasks; i++) if (g_tasks[i].project_id == pid && g_tasks[i].col == c) json_arr_push(arr, task_to_json(&g_tasks[i]));
            json_obj_set(root, COL_NAMES[c], arr);
        }
        LeaveCriticalSection(&g_cs);
        jb_print(&b, root, 2);
        json_free(root);
    } else if (strcmp(name, "create_task") == 0) {
        const char *title = jstr(a, "title", NULL);
        const char *desc = jstr(a, "description", "");
        const char *cn = jstr(a, "column", "backlog");
        int col = 0, id, prio = 0, project_id = (int)jnum(a, "projectId", g_active_project_id);
        Task *t;
        while (cn && col < MAX_COLS && strcmp(cn, COL_NAMES[col]) != 0) col++;
        prio = prio_from(a);
        if (!title || !*title) { jb_put(&b, "{\"error\":\"title required\"}"); return b.buf; }
        if (!cn || col >= MAX_COLS) { jb_put(&b, "{\"error\":\"unknown column\"}"); return b.buf; }
        EnterCriticalSection(&g_cs);
        if (!find_project(project_id)) { LeaveCriticalSection(&g_cs); jb_put(&b, "{\"error\":\"no such project\"}"); return b.buf; }
        if (g_ntasks >= g_cap) { g_cap = g_cap ? g_cap * 2 : 16; g_tasks = (Task *)realloc(g_tasks, sizeof(Task) * g_cap); }
        t = &g_tasks[g_ntasks++];
        memset(t, 0, sizeof(*t));
        t->id = g_next_id++;
        t->project_id = project_id;
        t->title = xstr(title);
        t->desc = xstr(desc);
        t->log = xstr("");
        t->blocked_reason = xstr(jstr(a, "blockedReason", ""));
        t->col = col;
        t->prio = prio;
        now_str(t->updated, sizeof(t->updated));
        strcpy(t->created_at, t->updated);
        if (col == 1) strcpy(t->started_at, t->updated);
        if (col == 2) strcpy(t->blocked_at, t->updated);
        if (col == 3) strcpy(t->done_at, t->updated);
        id = t->id;
        sort_done_desc();
        save_board();
        LeaveCriticalSection(&g_cs);
        notify_changed("create");
        sprintf(b.buf, "{\"id\":%d,\"column\":\"%s\"}", id, COL_NAMES[col]);
    } else if (strcmp(name, "move_task") == 0) {
        int id = (int)jnum(a, "id", 0);
        const char *cn = jstr(a, "column", NULL);
        int col = 0;
        while (cn && col < MAX_COLS && strcmp(cn, COL_NAMES[col]) != 0) col++;
        if (!cn || col >= MAX_COLS) {
            jb_put(&b, "{\"error\":\"unknown column\"}");
        } else {
            int existed;
            EnterCriticalSection(&g_cs);
            existed = find_task(id) != NULL;
            move_task_locked(id, col, "move");
            LeaveCriticalSection(&g_cs);
            jb_put(&b, existed ? "{\"ok\":true}" : "{\"error\":\"no such task\"}");
        }
    } else if (strcmp(name, "update_task") == 0) {
        int id = (int)jnum(a, "id", 0);
        const char *title = jstr(a, "title", NULL);
        const char *desc = jstr(a, "description", NULL);
        int prio = prio_from(a);
        Task *t;
        EnterCriticalSection(&g_cs);
        t = find_task(id);
        if (!t) jb_put(&b, "{\"error\":\"no such task\"}");
        else {
            if (json_get(a, "projectId") && !find_project((int)jnum(a, "projectId", 0))) {
                jb_put(&b, "{\"error\":\"no such project\"}"); LeaveCriticalSection(&g_cs); return b.buf;
            }
            if (title) { free(t->title); t->title = xstr(title); }
            if (desc) { free(t->desc); t->desc = xstr(desc); }
            if (json_get(a, "projectId")) {
                int pid = (int)jnum(a, "projectId", 0);
                t->project_id = pid;
            }
            if (json_get(a, "blockedReason")) { free(t->blocked_reason); t->blocked_reason = xstr(jstr(a, "blockedReason", "")); }
            if (json_get(a, "createdAt")) strcpy(t->created_at, jstr(a, "createdAt", ""));
            if (json_get(a, "startedAt")) strcpy(t->started_at, jstr(a, "startedAt", ""));
            if (json_get(a, "blockedAt")) strcpy(t->blocked_at, jstr(a, "blockedAt", ""));
            if (json_get(a, "doneAt")) strcpy(t->done_at, jstr(a, "doneAt", ""));
            if (json_get(a, "priority")) t->prio = prio;
            now_str(t->updated, sizeof(t->updated));
            save_board();
            jb_put(&b, "{\"ok\":true}");
        }
        LeaveCriticalSection(&g_cs);
        if (t && (title || desc || json_get(a, "projectId") || json_get(a, "priority") || json_get(a, "blockedReason") || json_get(a, "createdAt") || json_get(a, "startedAt") || json_get(a, "blockedAt") || json_get(a, "doneAt"))) notify_changed("update");
    } else if (strcmp(name, "delete_task") == 0) {
        int id = (int)jnum(a, "id", 0);
        int i, ok = 0;
        EnterCriticalSection(&g_cs);
        for (i = 0; i < g_ntasks; i++) {
            if (g_tasks[i].id == id) {
                free(g_tasks[i].title); free(g_tasks[i].desc); free(g_tasks[i].log); free(g_tasks[i].blocked_reason);
                memmove(&g_tasks[i], &g_tasks[i + 1], sizeof(Task) * (g_ntasks - i - 1));
                g_ntasks--;
                ok = 1;
                break;
            }
        }
        if (ok && !save_board()) { ok = 0; jb_put(&b, "{\"error\":\"could not save board file\"}"); }
        LeaveCriticalSection(&g_cs);
        if (ok) notify_changed("delete");
        if (strncmp(b.buf, "{\"error\":", 9) != 0) sprintf(b.buf, "{\"ok\":%s}", ok ? "true" : "false");
    } else {
        jb_put(&b, "{\"error\":\"unknown tool\"}");
    }
    return b.buf;
}

static void tools_list(JB *b) {
    /* name, description, inputSchema */
    const char *defs[] = {
        "list_projects", "List projects.", "{}",
        "create_project", "Create a project.", "{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\",\"minLength\":1},\"description\":{\"type\":\"string\"}},\"required\":[\"name\"]}",
        "update_project", "Update project name or description.", "{\"type\":\"object\",\"properties\":{\"id\":{\"type\":\"integer\",\"minimum\":1},\"name\":{\"type\":\"string\",\"minLength\":1},\"description\":{\"type\":\"string\"}},\"required\":[\"id\"]}",
        "delete_project", "Delete an empty project.", "{\"type\":\"object\",\"properties\":{\"id\":{\"type\":\"integer\",\"minimum\":1}},\"required\":[\"id\"]}",
        "set_active_project", "Select the active project for board tools and task creation.", "{\"type\":\"object\",\"properties\":{\"id\":{\"type\":\"integer\",\"minimum\":1}},\"required\":[\"id\"]}",
        "list_tasks", "List tasks across projects; optionally filter by projectId.", "{\"type\":\"object\",\"properties\":{\"projectId\":{\"type\":\"integer\"}}}",
        "get_board", "Board grouped by column for a project (defaults to the active project).", "{\"type\":\"object\",\"properties\":{\"projectId\":{\"type\":\"integer\"}}}",
        "create_task", "Create a task. priority: low|medium|high.",
        "{\"type\":\"object\",\"properties\":{\"title\":{\"type\":\"string\"},\"projectId\":{\"type\":\"integer\"},\"description\":{\"type\":\"string\"},\"column\":{\"type\":\"string\",\"enum\":[\"backlog\",\"in_progress\",\"blocked\",\"done\"]},\"priority\":{\"type\":\"string\",\"enum\":[\"low\",\"medium\",\"high\"]},\"blockedReason\":{\"type\":\"string\"},\"createdAt\":{\"type\":\"string\"},\"startedAt\":{\"type\":\"string\"},\"blockedAt\":{\"type\":\"string\"},\"doneAt\":{\"type\":\"string\"}},\"required\":[\"title\"]}",
        "move_task", "Move a task to another column. ",
        "{\"type\":\"object\",\"properties\":{\"id\":{\"type\":\"integer\"},\"column\":{\"type\":\"string\",\"enum\":[\"backlog\",\"in_progress\",\"blocked\",\"done\"]}},\"required\":[\"id\",\"column\"]}",
        "update_task", "Update task fields, blocked reason, and lifecycle dates.",
        "{\"type\":\"object\",\"properties\":{\"id\":{\"type\":\"integer\",\"minimum\":1},\"projectId\":{\"type\":\"integer\"},\"title\":{\"type\":\"string\",\"minLength\":1},\"description\":{\"type\":\"string\"},\"priority\":{\"type\":\"string\",\"enum\":[\"none\",\"low\",\"medium\",\"high\"]},\"blockedReason\":{\"type\":\"string\"},\"createdAt\":{\"type\":\"string\"},\"startedAt\":{\"type\":\"string\"},\"blockedAt\":{\"type\":\"string\"},\"doneAt\":{\"type\":\"string\"}},\"required\":[\"id\"]}",
        "delete_task", "Delete a task by id.",
        "{\"type\":\"object\",\"properties\":{\"id\":{\"type\":\"integer\"}},\"required\":[\"id\"]}",
    };
    int i;
    jb_put(b, "{\"tools\":[");
    for (i = 0; i < 11; i++) {
        if (i) jb_put(b, ",");
        jb_put(b, "{\"name\":");
        jb_escaped(b, defs[i * 3]);
        jb_put(b, ",\"description\":");
        jb_escaped(b, defs[i * 3 + 1]);
        jb_put(b, ",\"inputSchema\":");
        jb_put(b, defs[i * 3 + 2]);
        jb_put(b, "}");
    }
    jb_put(b, "]}");
}

/* ---------------- JSON-RPC dispatch ---------------- */

static void send_result(Conn *c, long id, JVal *result) {
    JB b;
    jb_init(&b);
    jb_put(&b, "{\"jsonrpc\":\"2.0\",\"id\":");
    { char t[32]; sprintf(t, "%ld", id); jb_put(&b, t); }
    jb_put(&b, ",\"result\":");
    jb_print(&b, result, 0);
    jb_put(&b, "}");
    send_line(c, b.buf);
    jb_free(&b);
    json_free(result);
}

static void send_error(Conn *c, long id, int code, const char *msg) {
    JB b;
    jb_init(&b);
    jb_put(&b, "{\"jsonrpc\":\"2.0\",\"id\":");
    { char t[32]; sprintf(t, "%ld", id); jb_put(&b, t); }
    jb_put(&b, ",\"error\":{\"code\":");
    { char t[16]; sprintf(t, "%d", code); jb_put(&b, t); }
    jb_put(&b, ",\"message\":");
    jb_escaped(&b, msg);
    jb_put(&b, "}}");
    send_line(c, b.buf);
    jb_free(&b);
}

static void handle_message(Conn *c, const char *line) {
    JVal *m = json_parse(line);
    const JVal *idv, *mv;
    long id = -1;
    if (!m) { send_error(c, -1, -32700, "parse error"); return; }
    idv = json_get(m, "id");
    if (idv && idv->t == JV_NUM) id = (long)idv->n;
    mv = json_get(m, "method");
    if (!mv || mv->t != JV_STR) { json_free(m); return; } /* response to our client calls: ignore here */

    if (strcmp(mv->s, "initialize") == 0) {
        JVal *res = json_new(JV_OBJ);
        json_obj_set(res, "protocolVersion", json_str(PROTO_VERSION));
        {
            JVal *caps = json_new(JV_OBJ);
            json_obj_set(caps, "tools", json_new(JV_OBJ));
            json_obj_set(res, "capabilities", caps);
        }
        {
            JVal *si = json_new(JV_OBJ);
            json_obj_set(si, "name", json_str("kanban"));
            json_obj_set(si, "version", json_str("1.0"));
            json_obj_set(res, "serverInfo", si);
        }
        send_result(c, id, res);
    } else if (strcmp(mv->s, "ping") == 0) {
        JVal *res = json_new(JV_OBJ);
        send_result(c, id, res);
    } else if (strcmp(mv->s, "tools/list") == 0) {
        JB b;
        jb_init(&b);
        tools_list(&b);
        {
            JVal *res = json_parse(b.buf);
            jb_free(&b);
            send_result(c, id, res);
        }
    } else if (strcmp(mv->s, "tools/call") == 0) {
        const JVal *pr = json_get(m, "params");
        const JVal *nm = json_get(pr, "name");
        const JVal *ar = json_get(pr, "arguments");
        char *text;
        JVal *res = json_new(JV_OBJ);
        JVal *content = json_new(JV_ARR);
        JVal *item = json_new(JV_OBJ);
        if (!nm || nm->t != JV_STR) {
            json_free(res); json_free(content); json_free(item);
            send_error(c, id, -32602, "missing tool name");
            json_free(m);
            return;
        }
        text = call_tool(nm->s, ar);
        json_obj_set(item, "type", json_str("text"));
        json_obj_set(item, "text", json_str(text));
        if (strncmp(text, "{\"error\":", 9) == 0) json_obj_set(res, "isError", json_bool(1));
        free(text);
        json_arr_push(content, item);
        json_obj_set(res, "content", content);
        send_result(c, id, res);
    } else if (mv->s[0] == 'n') {
        /* notification: no response */
    } else {
        send_error(c, id, -32601, "method not found");
    }
    json_free(m);
}

/* ---------------- transports ---------------- */

static void serve_stream(int is_stdio, SOCKET s) {
    char buf[MAX_LINE];
    int acc = 0;
    Conn c;
    buf[0] = 0;
    c.stdio = is_stdio;
    c.s = s;
    conn_add(&c);
    for (;;) {
        if (is_stdio) {
            if (!fgets(buf + acc, MAX_LINE - acc, stdin)) {
                if (buf[0]) handle_message(&c, buf); /* final line without trailing newline */
                break;
            }
        } else {
            int n = recv(s, buf + acc, MAX_LINE - acc, 0);
            if (n <= 0) {
                if (acc > 0 && buf[0]) handle_message(&c, buf);
                break;
            }
            acc += n;
            buf[acc] = 0;
        }
        {
            char *nl;
            while ((nl = strchr(buf, '\n')) != NULL) {
                *nl = 0;
                if (nl - 1 >= buf && nl[-1] == '\r') nl[-1] = 0;
                if (*buf) handle_message(&c, buf);
                {
                    int rest = (int)(strlen(nl + 1));
                    memmove(buf, nl + 1, rest + 1);
                }
            }
        }
        acc = (int)strlen(buf); /* keep only the incomplete tail for the next read */
    }
    conn_del(&c);
    if (!is_stdio) closesocket(s);
}

static int g_have_port; /* with a TCP listener open, stdin EOF must not kill the process */
static DWORD WINAPI serve_stdio(LPVOID arg) { (void)arg; serve_stream(1, INVALID_SOCKET); if (!g_have_port) ExitProcess(0); return 0; }

static DWORD WINAPI tcp_client(LPVOID arg) {
    SOCKET s = *(SOCKET *)arg;
    free(arg);
    serve_stream(0, s);
    return 0;
}

static DWORD WINAPI tcp_accept(LPVOID arg) {
    SOCKET ls = *(SOCKET *)arg;
    for (;;) {
        SOCKET cs = accept(ls, NULL, NULL);
        struct Th { SOCKET s; } *th;
        if (cs == INVALID_SOCKET) break;
        th = (struct Th *)malloc(sizeof(struct Th));
        th->s = cs;
        CreateThread(NULL, 0, tcp_client, th, 0, NULL);
    }
    return 0;
}

/* ---------------- UI ---------------- */

static int g_sel = 0;

static void enable_vt(void) {
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode;
    if (GetConsoleMode(h, &mode)) SetConsoleMode(h, mode | 0x0004);
}

static void draw(void) {
    int i, c;
    printf("\033[H\033[2J");
    printf(" KANBAN  (up/down select, left/right move, n new, d delete, q quit)\n\n");
    for (c = 0; c < MAX_COLS; c++) {
        printf("| %-28s", COL_NAMES[c]);
    }
    printf("|\n");
    for (i = 0; i < g_ntasks; i++) {
        printf("|");
        for (c = 0; c < MAX_COLS; c++) {
            if (g_tasks[i].col == c) {
                char t[26];
                sprintf(t, "%s#%d %.18s", (i == g_sel) ? ">" : " ", g_tasks[i].id, g_tasks[i].title);
                printf(" %-27s", t);
            } else {
                printf(" %-28s", "");
            }
        }
        printf("|\n");
    }
    printf("\n %d task(s). Local workspace\n", g_ntasks);
    fflush(stdout);
}

static void ui_prompt(const char *what, char *out, int n) {
    printf("%s: ", what);
    fflush(stdout);
    if (!fgets(out, n, stdin)) out[0] = 0;
    { char *nl = strchr(out, '\n'); if (nl) *nl = 0; }
}

static void ui_loop(void) {
    enable_vt();
    for (;;) {
        int ch;
        draw();
        ch = _getch();
        if (ch == 'q' || ch == 'Q') break;
        else if (ch == 224 || ch == 0) {
            ch = _getch(); /* arrow key */
            if (ch == 72 && g_sel > 0) g_sel--;
            else if (ch == 80 && g_sel < g_ntasks - 1) g_sel++;
            else if ((ch == 75 || ch == 77) && g_ntasks > 0) {
                int dir = (ch == 77) ? 1 : -1;
                EnterCriticalSection(&g_cs);
                move_task_locked(g_tasks[g_sel].id, (g_tasks[g_sel].col + dir + MAX_COLS) % MAX_COLS, "ui");
                LeaveCriticalSection(&g_cs);
            }
        } else if ((ch == 'd' || ch == 'D') && g_ntasks > 0) {
            EnterCriticalSection(&g_cs);
            {
                free(g_tasks[g_sel].title); free(g_tasks[g_sel].desc); free(g_tasks[g_sel].log);
                memmove(&g_tasks[g_sel], &g_tasks[g_sel + 1], sizeof(Task) * (g_ntasks - g_sel - 1));
                g_ntasks--;
                if (g_sel >= g_ntasks && g_sel > 0) g_sel--;
                save_board();
            }
            LeaveCriticalSection(&g_cs);
            notify_changed("delete");
        } else if (ch == 'n' || ch == 'N') {
            char title[256] = "";
            ui_prompt("title", title, sizeof(title));
            if (title[0]) {
                JVal *a = json_new(JV_OBJ);
                json_obj_set(a, "title", json_str(title));
                free(call_tool("create_task", a));
                json_free(a);
                if (g_sel >= g_ntasks) g_sel = g_ntasks ? g_ntasks - 1 : 0;
            }
        }
    }
}

/* ---------------- GUI (native Win32, dark theme) ---------------- */

#define C_BG    RGB(15, 18, 26)
#define C_COL   RGB(25, 30, 41)
#define C_CARD  RGB(34, 41, 54)
#define C_CARDH RGB(43, 52, 68)
#define C_TEXT  RGB(235, 239, 247)
#define C_SUB   RGB(148, 160, 180)
#define C_ACC   RGB(113, 180, 255)
#define C_DROP  RGB(26, 48, 65)
#define C_HI    RGB(255, 112, 132)
#define C_MED   RGB(255, 190, 92)
#define C_LO    RGB(100, 203, 169)

#define GUI_HDR  76
#define GUI_M    20
#define GUI_GAP  16
#define GUI_COL_MIN 250
#define GUI_COL_MAX 390
#define MENU_DELETE  11
#define MENU_EDIT    12

static HWND g_hMain, g_hDlg, g_hProjects;
static HFONT g_fTitle, g_fBody, g_fSub;
static HBRUSH g_brCol, g_brCard;
static int g_drag = -1;     /* task id under drag, -1 none */
static int g_dragX, g_dragY;
static int g_hover = -1;    /* task id under mouse, -1 none */
static int g_dropCol = -1;  /* column highlighted while dragging */
static int g_menuId = -1;   /* task id the popup menu targets */
static int g_addCol;        /* column the add-task dialog targets */
static int g_editId = -1;   /* task being edited in the dialog, -1 = new task */
static int g_scrollX;
static int g_scrollY[MAX_COLS];
static int g_projectEditId = -2;
#define GUI_SIDE 190

static void gui_refresh_projects(void) {
    int i, selected = -1;
    if (!g_hProjects) return;
    EnterCriticalSection(&g_cs);
    SendMessageA(g_hProjects, LB_RESETCONTENT, 0, 0);
    for (i = 0; i < g_nprojects; i++) {
        int row = (int)SendMessageA(g_hProjects, LB_ADDSTRING, 0, (LPARAM)g_projects[i].name);
        SendMessageA(g_hProjects, LB_SETITEMDATA, row, (LPARAM)g_projects[i].id);
        if (g_projects[i].id == g_active_project_id) selected = row;
    }
    if (selected >= 0) SendMessageA(g_hProjects, LB_SETCURSEL, selected, 0);
    LeaveCriticalSection(&g_cs);
}

static int card_h(const Task *t) { return (t->desc && *t->desc) ? 58 : 40; }

static void board_layout(RECT win, RECT cols[MAX_COLS]) {
    int i;
    int w = win.right - win.left - GUI_SIDE, h = win.bottom - win.top;
    int cw = (w - 2 * GUI_M - (MAX_COLS - 1) * GUI_GAP) / MAX_COLS;
    if (cw < GUI_COL_MIN) cw = GUI_COL_MIN;
    if (cw > GUI_COL_MAX) cw = GUI_COL_MAX;
    for (i = 0; i < MAX_COLS; i++) {
        cols[i].left = GUI_SIDE + GUI_M + i * (cw + GUI_GAP) - g_scrollX;
        cols[i].right = cols[i].left + cw;
        cols[i].top = GUI_HDR;
        cols[i].bottom = h - GUI_M;
    }
}

/* Fill b with the rects of every card, in column then vertical order. Returns count. */
static int card_layout(RECT win, RECT cols[MAX_COLS], RECT *rc, int *ti) {
    int c, i, n = 0;
    for (c = 0; c < MAX_COLS; c++) {
        int y = cols[c].top + 44 - g_scrollY[c];
        for (i = 0; i < g_ntasks; i++) {
            if (g_tasks[i].col != c || g_tasks[i].project_id != g_active_project_id) continue;
            rc[n].left = cols[c].left + 8;
            rc[n].right = cols[c].right - 8;
            rc[n].top = y;
            rc[n].bottom = y + card_h(&g_tasks[i]);
            ti[n] = i;
            n++;
            y += card_h(&g_tasks[i]) + 8;
        }
    }
    return n;
}

/* Rect of the delete "x" button drawn in a card's top-right corner. */
static RECT gui_del_rect(RECT r) { RECT d = { r.right - 26, r.top + 5, r.right - 8, r.top + 23 }; return d; }

/* Insertion slot (0-based) for a card dropped at y in column c, given the card layout. */
static int drop_slot(const RECT *rc, const int *ti, int n, int c, int y) {
    int i, slot = 0;
    for (i = 0; i < n; i++) {
        if (g_tasks[ti[i]].col != c || g_tasks[ti[i]].project_id != g_active_project_id) continue;
        if (y < (rc[i].top + rc[i].bottom) / 2) break;
        slot++;
    }
    return slot;
}

static void draw_card(HDC dc, RECT r, const Task *t, int hover) {
    RECT tr;
    HBRUSH br = CreateSolidBrush(hover ? C_CARDH : C_CARD);
    HPEN pen = CreatePen(PS_SOLID, 1, hover ? C_ACC : RGB(48, 58, 74));
    HGDIOBJ ob = SelectObject(dc, br);
    HGDIOBJ op = SelectObject(dc, pen);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, 10, 10);
    if (t->col == 1) {
        HBRUSH ab = CreateSolidBrush(C_ACC);
        RECT sr = { r.left, r.top + 6, r.left + 4, r.bottom - 6 };
        FillRect(dc, &sr, ab);
        DeleteObject(ab);
    }
    SelectObject(dc, ob); SelectObject(dc, op);
    DeleteObject(br); DeleteObject(pen);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, C_TEXT);
    tr = r; tr.left += 16; tr.right -= 32; tr.top += 10; tr.bottom -= 10;
    SelectObject(dc, g_fBody);
    DrawTextA(dc, t->title, -1, &tr, DT_LEFT | DT_TOP | DT_END_ELLIPSIS | DT_NOPREFIX | DT_SINGLELINE);
    if (t->desc && *t->desc) {
        RECT dr = tr; dr.top += 22;
        SelectObject(dc, g_fSub);
        SetTextColor(dc, C_SUB);
        DrawTextA(dc, t->desc, -1, &dr, DT_LEFT | DT_TOP | DT_END_ELLIPSIS | DT_NOPREFIX | DT_SINGLELINE);
    }
    if (t->prio) { /* priority dot, bottom-left */
        COLORREF pc = t->prio == 3 ? C_HI : (t->prio == 2 ? C_MED : C_LO);
        HBRUSH pb = CreateSolidBrush(pc);
        HPEN pp = CreatePen(PS_SOLID, 1, pc);
        HGDIOBJ o1 = SelectObject(dc, pb), o2 = SelectObject(dc, pp);
        { RECT d = { r.left + 10, r.bottom - 16, r.left + 18, r.bottom - 8 };
          Ellipse(dc, d.left, d.top, d.right, d.bottom); }
        SelectObject(dc, o1); SelectObject(dc, o2);
        DeleteObject(pb); DeleteObject(pp);
    }
    {
        char tag[24];
        sprintf(tag, "#%d", t->id);
        RECT gr = { r.right - 52, r.bottom - 18, r.right - 10, r.bottom - 4 };
        SetTextColor(dc, C_SUB);
        DrawTextA(dc, tag, -1, &gr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }
    { /* delete x, top-right */
        RECT d = gui_del_rect(r);
        HPEN xp = CreatePen(PS_SOLID, 2, hover ? C_HI : RGB(96, 101, 112));
        HGDIOBJ ox = SelectObject(dc, xp);
        MoveToEx(dc, d.left + 4, d.top + 4, NULL); LineTo(dc, d.right - 4, d.bottom - 4);
        MoveToEx(dc, d.right - 4, d.top + 4, NULL); LineTo(dc, d.left + 4, d.bottom - 4);
        SelectObject(dc, ox); DeleteObject(xp);
    }
}

static void paint_board(HDC dc, RECT win) {
    RECT cols[MAX_COLS], rc[512];
    int ti[512];
    int i, n, cnt[MAX_COLS];
    HGDIOBJ of;
    memset(cnt, 0, sizeof(cnt));
    FillRect(dc, &win, (HBRUSH)GetStockObject(BLACK_BRUSH));
    {
        HBRUSH bg = CreateSolidBrush(C_BG);
        FillRect(dc, &win, bg);
        DeleteObject(bg);
    }
    board_layout(win, cols);
    of = SelectObject(dc, g_fTitle);
    SetBkMode(dc, TRANSPARENT);

    EnterCriticalSection(&g_cs);
    n = card_layout(win, cols, rc, ti);
    for (i = 0; i < n; i++) cnt[g_tasks[ti[i]].col]++;
    for (i = 0; i < MAX_COLS; i++) {
        RECT c = cols[i], hdr = { c.left, c.top, c.right, c.top + 44 };
        int drop = (g_drag >= 0 && g_dropCol == i);
        HBRUSH cb = CreateSolidBrush(drop ? C_DROP : C_COL);
        HPEN cp = CreatePen(PS_SOLID, 1, drop ? C_ACC : RGB(39, 47, 62));
        HGDIOBJ o1 = SelectObject(dc, cb), o2 = SelectObject(dc, cp);
        RoundRect(dc, c.left, c.top, c.right, c.bottom, 12, 12);
        SelectObject(dc, o1); SelectObject(dc, o2);
        DeleteObject(cb); DeleteObject(cp);
        SelectObject(dc, g_fBody);
        SetTextColor(dc, drop ? C_ACC : C_TEXT);
        { RECT h = hdr; h.left += 16;
          DrawTextA(dc, COL_NAMES[i], -1, &h, DT_LEFT | DT_VCENTER | DT_SINGLELINE); }
        { char k[24]; sprintf(k, "%d tasks", cnt[i]);
          RECT kr = { c.right - 90, hdr.top, c.right - 42, hdr.bottom };
          SetTextColor(dc, C_SUB);
          DrawTextA(dc, k, -1, &kr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE); }
        { RECT pl = { c.right - 34, hdr.top + 9, c.right - 12, hdr.bottom - 9 };
          HBRUSH pb = CreateSolidBrush(RGB(42, 57, 78));
          HPEN pp = CreatePen(PS_SOLID, 1, RGB(54, 74, 99));
          HGDIOBJ ob = SelectObject(dc, pb), op = SelectObject(dc, pp);
          RoundRect(dc, pl.left, pl.top, pl.right, pl.bottom, 8, 8);
          SelectObject(dc, ob); SelectObject(dc, op); DeleteObject(pb); DeleteObject(pp);
          SelectObject(dc, g_fBody); SetTextColor(dc, C_ACC);
          DrawTextA(dc, "+", -1, &pl, DT_CENTER | DT_VCENTER | DT_SINGLELINE); }
        if (cnt[i] == 0) {
            RECT e = { c.left + 18, c.top + 66, c.right - 18, c.top + 112 };
            SelectObject(dc, g_fSub); SetTextColor(dc, C_SUB);
            DrawTextA(dc, "Nothing here yet\nUse + to add a task", -1, &e,
                DT_CENTER | DT_VCENTER | DT_WORDBREAK | DT_NOPREFIX);
        }
    }
    /* Board identity and live status */
    SelectObject(dc, g_fTitle);
    SetTextColor(dc, C_TEXT);
    { RECT t = { GUI_M, 9, GUI_SIDE - 12, 39 };
      DrawTextA(dc, "PROJECTS", -1, &t, DT_LEFT | DT_VCENTER | DT_SINGLELINE); }
    { RECT t = { GUI_SIDE + GUI_M, 9, GUI_SIDE + 340, 39 }; Project *p = find_project(g_active_project_id);
      DrawTextA(dc, p ? p->name : "My project", -1, &t, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS); }
    SelectObject(dc, g_fSub);
    SetTextColor(dc, C_SUB);
    { char s[256]; RECT r = { GUI_SIDE + GUI_M, 39, win.right - GUI_M, 62 };
      int project_tasks = 0, q; for (q = 0; q < g_ntasks; q++) if (g_tasks[q].project_id == g_active_project_id) project_tasks++;
      sprintf(s, "%d tasks   |   %s", project_tasks, g_file ? g_file : "kanban.json");
      DrawTextA(dc, s, -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS); }
    if (g_drag >= 0 && g_dropCol >= 0) { /* yellow insertion line while dragging */
        int slot = drop_slot(rc, ti, n, g_dropCol, g_dragY);
        int y = -1, k, seen = 0;
        for (k = 0; k < n; k++) {
            if (g_tasks[ti[k]].col != g_dropCol) continue;
            if (seen++ == slot) { y = rc[k].top - 5; break; }
        }
        if (y < 0)
            for (k = n - 1; k >= 0; k--)
                if (g_tasks[ti[k]].col == g_dropCol) { y = rc[k].bottom + 5; break; }
        if (y >= 0) {
            HPEN dp = CreatePen(PS_SOLID, 3, C_ACC);
            HGDIOBJ od = SelectObject(dc, dp);
            MoveToEx(dc, cols[g_dropCol].left + 10, y, NULL);
            LineTo(dc, cols[g_dropCol].right - 10, y);
            SelectObject(dc, od); DeleteObject(dp);
        }
    }
    for (i = 0; i < n; i++) {
        const Task *t = &g_tasks[ti[i]];
        int hov = (g_drag < 0 && g_hover == t->id);
        int c = t->col;
        RECT body = { cols[c].left + 1, cols[c].top + 44, cols[c].right - 1, cols[c].bottom - 1 };
        int saved = SaveDC(dc);
        IntersectClipRect(dc, body.left, body.top, body.right, body.bottom);
        if (g_drag == t->id) { RestoreDC(dc, saved); continue; } /* ghost drawn on top instead */
        draw_card(dc, rc[i], t, hov);
        RestoreDC(dc, saved);
    }
    if (g_drag >= 0) {
        Task *t = find_task(g_drag);
        if (t) {
            int h = card_h(t);
            RECT gr = { g_dragX - 110, g_dragY - h / 2, g_dragX + 110, g_dragY + h / 2 };
            draw_card(dc, gr, t, 1);
        }
    }
    LeaveCriticalSection(&g_cs);
}

static int gui_hit(POINT p, int *ti, RECT *cr) {
    RECT win, cols[MAX_COLS], rc[512];
    int idx[512];
    int n, i;
    GetClientRect(g_hMain, &win);
    board_layout(win, cols);
    n = card_layout(win, cols, rc, idx);
    for (i = 0; i < n; i++) {
        RECT body = { cols[g_tasks[idx[i]].col].left + 1, cols[g_tasks[idx[i]].col].top + 44,
                        cols[g_tasks[idx[i]].col].right - 1, cols[g_tasks[idx[i]].col].bottom - 1 };
        if (PtInRect(&body, p) && PtInRect(&rc[i], p)) { *ti = idx[i]; if (cr) *cr = rc[i]; return 1; }
    }
    return 0;
}

static int gui_col_at(POINT p) {
    RECT win, cols[MAX_COLS];
    int i;
    GetClientRect(g_hMain, &win);
    board_layout(win, cols);
    for (i = 0; i < MAX_COLS; i++) if (PtInRect(&cols[i], p)) return i;
    return -1;
}

static LRESULT CALLBACK gui_dlg_proc(HWND, UINT, WPARAM, LPARAM);

static void gui_project_dialog(int editId) {
    WNDCLASSEXA wc; Project *p = NULL;
    if (g_hDlg) { SetForegroundWindow(g_hDlg); return; }
    memset(&wc, 0, sizeof(wc)); wc.cbSize = sizeof(wc); wc.lpfnWndProc = gui_dlg_proc;
    wc.hInstance = GetModuleHandleA(NULL); wc.hCursor = LoadCursor(NULL, IDC_ARROW); wc.hbrBackground = g_brCol; wc.lpszClassName = "KanbanDlg";
    RegisterClassExA(&wc);
    g_hDlg = CreateWindowExA(WS_EX_DLGMODALFRAME, "KanbanDlg", editId >= 0 ? "Edit project" : "New project",
        WS_POPUP | WS_CAPTION | WS_SYSMENU, 0, 0, 440, 265, NULL, NULL, wc.hInstance, NULL);
    CreateWindowExA(0, "STATIC", "PROJECT NAME", WS_CHILD | WS_VISIBLE, 24, 18, 372, 18, g_hDlg, NULL, wc.hInstance, NULL);
    CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", NULL, WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 24, 40, 372, 30, g_hDlg, (HMENU)101, wc.hInstance, NULL);
    CreateWindowExA(0, "STATIC", "DESCRIPTION", WS_CHILD | WS_VISIBLE, 24, 82, 372, 18, g_hDlg, NULL, wc.hInstance, NULL);
    CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", NULL, WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, 24, 104, 372, 70, g_hDlg, (HMENU)102, wc.hInstance, NULL);
    CreateWindowExA(0, "BUTTON", editId >= 0 ? "Save changes" : "Add project", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP, 220, 195, 176, 36, g_hDlg, (HMENU)1, wc.hInstance, NULL);
    CreateWindowExA(0, "BUTTON", "Cancel", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP, 112, 195, 96, 36, g_hDlg, (HMENU)2, wc.hInstance, NULL);
    g_projectEditId = editId;
    if (editId >= 0) {
        EnterCriticalSection(&g_cs); p = find_project(editId);
        if (p) { SetWindowTextA(GetDlgItem(g_hDlg, 101), p->name); SetWindowTextA(GetDlgItem(g_hDlg, 102), p->desc); }
        LeaveCriticalSection(&g_cs);
    }
    { RECT mr; GetWindowRect(g_hMain, &mr); SetWindowPos(g_hDlg, NULL, (mr.left+mr.right)/2-220, (mr.top+mr.bottom)/2-132, 0, 0, SWP_NOSIZE|SWP_NOZORDER); }
    { HWND child = GetWindow(g_hDlg, GW_CHILD); while (child) { SendMessageA(child, WM_SETFONT, (WPARAM)g_fBody, TRUE); child = GetWindow(child, GW_HWNDNEXT); } }
    ShowWindow(g_hDlg, SW_SHOW); SetForegroundWindow(g_hDlg);
}

static void gui_add_dialog(int col, int editId) {
    WNDCLASSEXA wc;
    HWND cb;
    if (g_hDlg) { SetForegroundWindow(g_hDlg); return; }
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = gui_dlg_proc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = g_brCol;
    wc.lpszClassName = "KanbanDlg";
    RegisterClassExA(&wc);
    g_hDlg = CreateWindowExA(WS_EX_DLGMODALFRAME, "KanbanDlg", editId >= 0 ? "Edit task" : "New task",
        WS_POPUP | WS_CAPTION | WS_SYSMENU, 0, 0, 440, 390, NULL, NULL, wc.hInstance, NULL);
    CreateWindowExA(0, "STATIC", "TITLE", WS_CHILD | WS_VISIBLE, 24, 18, 372, 18, g_hDlg, NULL, wc.hInstance, NULL);
    CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", NULL, WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                    24, 40, 372, 30, g_hDlg, (HMENU)101, wc.hInstance, NULL);
    CreateWindowExA(0, "STATIC", "DESCRIPTION", WS_CHILD | WS_VISIBLE, 24, 84, 372, 18, g_hDlg, NULL, wc.hInstance, NULL);
    CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", NULL, WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL,
                    24, 106, 372, 92, g_hDlg, (HMENU)102, wc.hInstance, NULL);
    CreateWindowExA(0, "STATIC", "PRIORITY", WS_CHILD | WS_VISIBLE, 24, 216, 372, 18, g_hDlg, NULL, wc.hInstance, NULL);
    cb = CreateWindowExA(0, "COMBOBOX", NULL, WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
                         24, 238, 190, 220, g_hDlg, (HMENU)103, wc.hInstance, NULL);
    SendMessageA(cb, CB_ADDSTRING, 0, (LPARAM)"None");
    SendMessageA(cb, CB_ADDSTRING, 0, (LPARAM)"Low");
    SendMessageA(cb, CB_ADDSTRING, 0, (LPARAM)"Medium");
    SendMessageA(cb, CB_ADDSTRING, 0, (LPARAM)"High");
    SendMessageA(cb, CB_SETCURSEL, 0, 0);
    CreateWindowExA(0, "BUTTON", editId >= 0 ? "Save changes" : "Add task", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                    220, 300, 176, 36, g_hDlg, (HMENU)1, wc.hInstance, NULL);
    CreateWindowExA(0, "BUTTON", "Cancel", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                    112, 300, 96, 36, g_hDlg, (HMENU)2, wc.hInstance, NULL);
    g_projectEditId = -2;
    g_addCol = col;
    g_editId = editId;
    if (editId >= 0) { /* prefill for editing */
        Task *t;
        EnterCriticalSection(&g_cs);
        t = find_task(editId);
        if (t) {
            SetWindowTextA(GetDlgItem(g_hDlg, 101), t->title);
            SetWindowTextA(GetDlgItem(g_hDlg, 102), t->desc && *t->desc ? t->desc : "");
            SendMessageA(cb, CB_SETCURSEL, t->prio, 0);
        }
        LeaveCriticalSection(&g_cs);
    }
    { RECT mr; int x, y;
      GetWindowRect(g_hMain, &mr);
      x = (mr.left + mr.right) / 2 - 220;
      y = (mr.top + mr.bottom) / 2 - 195;
      SetWindowPos(g_hDlg, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER); }
    {
        HWND child = GetWindow(g_hDlg, GW_CHILD);
        while (child) {
            int id = GetDlgCtrlID(child);
            SendMessageA(child, WM_SETFONT, (WPARAM)(id == 101 || id == 102 || id == 103 ? g_fBody : g_fSub), TRUE);
            child = GetWindow(child, GW_HWNDNEXT);
        }
        SendMessageA(GetDlgItem(g_hDlg, 1), WM_SETFONT, (WPARAM)g_fBody, TRUE);
        SendMessageA(GetDlgItem(g_hDlg, 2), WM_SETFONT, (WPARAM)g_fBody, TRUE);
    }
    ShowWindow(g_hDlg, SW_SHOW);
    SetForegroundWindow(g_hDlg);
}

static void gui_delete_task(int id) {
    JVal *a = json_new(JV_OBJ);
    char *result;
    json_obj_set(a, "id", json_num(id));
    result = call_tool("delete_task", a);
    if (result && strncmp(result, "{\"error\":", 9) == 0) {
        char msg[512];
        sprintf(msg, "The task was removed from the board but could not be saved to:\n%s", g_file);
        MessageBoxA(g_hMain, msg, "Kanban save failed", MB_OK | MB_ICONERROR);
    }
    free(result);
    json_free(a);
}

static LRESULT CALLBACK gui_dlg_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: {
        RECT r;
        GetClientRect(h, &r);
        FillRect((HDC)w, &r, g_brCol);
        return 1;
    }
    case WM_DRAWITEM: {
        DRAWITEMSTRUCT *di = (DRAWITEMSTRUCT *)l;
        int primary = di->CtlID == 1;
        COLORREF fill = primary ? C_ACC : C_CARDH;
        COLORREF ink = primary ? C_BG : C_TEXT;
        HBRUSH br = CreateSolidBrush(fill);
        HPEN pen = CreatePen(PS_SOLID, 1, primary ? C_ACC : RGB(67, 78, 96));
        HGDIOBJ ob = SelectObject(di->hDC, br), op = SelectObject(di->hDC, pen);
        RECT r = di->rcItem;
        if (di->itemState & ODS_SELECTED) OffsetRect(&r, 1, 1);
        RoundRect(di->hDC, r.left, r.top, r.right, r.bottom, 9, 9);
        SetBkMode(di->hDC, TRANSPARENT);
        SetTextColor(di->hDC, ink);
        DrawTextA(di->hDC, di->CtlID == 1 ? (g_projectEditId != -2 ? (g_projectEditId >= 0 ? "Save changes" : "Add project") : (g_editId >= 0 ? "Save changes" : "Add task")) : "Cancel",
                  -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        if (di->itemState & ODS_FOCUS) {
            InflateRect(&r, -4, -4);
            DrawFocusRect(di->hDC, &r);
        }
        SelectObject(di->hDC, ob); SelectObject(di->hDC, op);
        DeleteObject(br); DeleteObject(pen);
        return TRUE;
    }
    case WM_COMMAND:
        if (LOWORD(w) == 1) {
            char title[256], desc[512];
            JVal *a = json_new(JV_OBJ);
            GetWindowTextA(GetDlgItem(h, 101), title, sizeof(title));
            GetWindowTextA(GetDlgItem(h, 102), desc, sizeof(desc));
            if (g_projectEditId != -2) {
                if (title[0]) {
                    json_obj_set(a, "name", json_str(title)); json_obj_set(a, "description", json_str(desc));
                    if (g_projectEditId >= 0) {
                        char *res; json_obj_set(a, "id", json_num(g_projectEditId)); res = call_tool("update_project", a); free(res);
                    } else {
                        char *res; int new_id = 0; res = call_tool("create_project", a);
                        if (res) sscanf(res, "{\"id\":%d}", &new_id); free(res);
                        if (new_id) { JVal *sel = json_new(JV_OBJ); json_obj_set(sel, "id", json_num(new_id)); res = call_tool("set_active_project", sel); free(res); json_free(sel); }
                    }
                }
                json_free(a); DestroyWindow(h); gui_refresh_projects(); InvalidateRect(g_hMain, NULL, FALSE); return 0;
            }
            if (title[0]) {
                int sel = (int)SendMessage(GetDlgItem(h, 103), CB_GETCURSEL, 0, 0);
                json_obj_set(a, "title", json_str(title));
                if (desc[0]) json_obj_set(a, "description", json_str(desc));
                json_obj_set(a, "priority", json_str(sel == 1 ? "low" : (sel == 2 ? "medium" : (sel == 3 ? "high" : "none"))));
                if (g_editId >= 0) {
                    json_obj_set(a, "id", json_num(g_editId));
                    free(call_tool("update_task", a));
                } else {
                    json_obj_set(a, "column", json_str(COL_NAMES[g_addCol]));
                    free(call_tool("create_task", a));
                }
            }
            json_free(a);
            DestroyWindow(h);
            return 0;
        }
        if (LOWORD(w) == 2) { DestroyWindow(h); return 0; }
        break;
    case WM_CLOSE:
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        g_hDlg = NULL;
        g_projectEditId = -2;
        return 0;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
        SetTextColor((HDC)w, C_TEXT);
        SetBkMode((HDC)w, OPAQUE);
        SetBkColor((HDC)w, m == WM_CTLCOLORSTATIC ? C_COL : C_CARD);
        return (LRESULT)(m == WM_CTLCOLORSTATIC ? g_brCol : g_brCard);
    }
    return DefWindowProcA(h, m, w, l);
}

static LRESULT CALLBACK gui_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND:
        return 1;
    case WM_DRAWITEM: {
        DRAWITEMSTRUCT *di = (DRAWITEMSTRUCT *)l;
        if (di->CtlID == ID_PROJECT_LIST) {
            int text_len = (int)SendMessageA(di->hwndItem, LB_GETTEXTLEN, di->itemID, 0);
            char *label = text_len >= 0 ? (char *)malloc((size_t)text_len + 1) : NULL; RECT r = di->rcItem;
            if (!label) return TRUE;
            int selected = (di->itemState & ODS_SELECTED) != 0;
            HBRUSH br = CreateSolidBrush(selected ? C_CARDH : C_COL);
            HPEN pen = CreatePen(PS_SOLID, 1, selected ? C_ACC : RGB(39, 47, 62));
            HGDIOBJ ob = SelectObject(di->hDC, br), op = SelectObject(di->hDC, pen);
            InflateRect(&r, -2, -2); RoundRect(di->hDC, r.left, r.top, r.right, r.bottom, 9, 9);
            SelectObject(di->hDC, ob); SelectObject(di->hDC, op); DeleteObject(br); DeleteObject(pen);
            SendMessageA(di->hwndItem, LB_GETTEXT, di->itemID, (LPARAM)label);
            SetBkMode(di->hDC, TRANSPARENT); SetTextColor(di->hDC, selected ? C_ACC : C_TEXT);
            r.left += 12; r.right -= 8; SelectObject(di->hDC, g_fBody);
            DrawTextA(di->hDC, label, -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            free(label);
            return TRUE;
        }
        if (di->CtlID == ID_PROJECT_ADD || di->CtlID == ID_PROJECT_EDIT || di->CtlID == ID_PROJECT_DELETE) {
            int primary = di->CtlID == ID_PROJECT_ADD;
            const char *label = di->CtlID == ID_PROJECT_ADD ? "Add" : (di->CtlID == ID_PROJECT_EDIT ? "Edit" : "Delete");
            RECT r = di->rcItem;
            HBRUSH br = CreateSolidBrush(primary ? C_ACC : C_CARDH);
            HPEN pen = CreatePen(PS_SOLID, 1, primary ? C_ACC : RGB(67, 78, 96));
            HGDIOBJ ob = SelectObject(di->hDC, br), op = SelectObject(di->hDC, pen);
            if (di->itemState & ODS_SELECTED) OffsetRect(&r, 1, 1);
            RoundRect(di->hDC, r.left, r.top, r.right, r.bottom, 9, 9);
            SelectObject(di->hDC, ob); SelectObject(di->hDC, op); DeleteObject(br); DeleteObject(pen);
            SetBkMode(di->hDC, TRANSPARENT); SetTextColor(di->hDC, primary ? C_BG : C_TEXT); SelectObject(di->hDC, g_fSub);
            DrawTextA(di->hDC, label, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            if (di->itemState & ODS_FOCUS) { InflateRect(&r, -4, -4); DrawFocusRect(di->hDC, &r); }
            return TRUE;
        }
        break;
    }
    case WM_MEASUREITEM: {
        MEASUREITEMSTRUCT *mi = (MEASUREITEMSTRUCT *)l;
        if (mi->CtlID == ID_PROJECT_LIST) { mi->itemHeight = 38; return TRUE; }
        break;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT win;
        HDC mem; HBITMAP bm, obm;
        GetClientRect(h, &win);
        mem = CreateCompatibleDC(dc);
        bm = CreateCompatibleBitmap(dc, win.right, win.bottom);
        obm = SelectObject(mem, bm);
        paint_board(mem, win);
        BitBlt(dc, 0, 0, win.right, win.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, obm);
        DeleteObject(bm);
        DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_SIZE: {
        RECT r; SCROLLINFO si; int cw, total;
        GetClientRect(h, &r);
        if (g_hProjects) {
            MoveWindow(g_hProjects, 12, GUI_HDR, GUI_SIDE - 24, r.bottom - GUI_HDR - 108, TRUE);
            MoveWindow(GetDlgItem(h, ID_PROJECT_ADD), 12, r.bottom - 88, 52, 32, TRUE);
            MoveWindow(GetDlgItem(h, ID_PROJECT_EDIT), 68, r.bottom - 88, 52, 32, TRUE);
            MoveWindow(GetDlgItem(h, ID_PROJECT_DELETE), 124, r.bottom - 88, 54, 32, TRUE);
        }
        cw = (r.right - GUI_SIDE - 2 * GUI_M - (MAX_COLS - 1) * GUI_GAP) / MAX_COLS;
        if (cw < GUI_COL_MIN) cw = GUI_COL_MIN;
        if (cw > GUI_COL_MAX) cw = GUI_COL_MAX;
        total = 2 * GUI_M + MAX_COLS * cw + (MAX_COLS - 1) * GUI_GAP;
        memset(&si, 0, sizeof(si)); si.cbSize = sizeof(si); si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
        si.nMin = 0; si.nMax = total - 1; si.nPage = r.right - GUI_SIDE; si.nPos = g_scrollX;
        SetScrollInfo(h, SB_HORZ, &si, TRUE);
        return 0;
    }
    case WM_HSCROLL: {
        SCROLLINFO si; int pos;
        memset(&si, 0, sizeof(si)); si.cbSize = sizeof(si); si.fMask = SIF_ALL;
        GetScrollInfo(h, SB_HORZ, &si); pos = si.nPos;
        switch (LOWORD(w)) {
        case SB_LINELEFT: pos -= 48; break; case SB_LINERIGHT: pos += 48; break;
        case SB_PAGELEFT: pos -= (int)si.nPage; break; case SB_PAGERIGHT: pos += (int)si.nPage; break;
        case SB_THUMBTRACK: pos = si.nTrackPos; break;
        }
        si.fMask = SIF_POS; si.nPos = pos; SetScrollInfo(h, SB_HORZ, &si, TRUE);
        GetScrollInfo(h, SB_HORZ, &si); g_scrollX = si.nPos;
        InvalidateRect(h, NULL, FALSE); return 0;
    }
    case WM_MOUSEWHEEL: {
        POINT p; int c;
        GetCursorPos(&p); ScreenToClient(h, &p); c = gui_col_at(p);
        if (c >= 0) { g_scrollY[c] -= GET_WHEEL_DELTA_WPARAM(w) / 3; if (g_scrollY[c] < 0) g_scrollY[c] = 0; InvalidateRect(h, NULL, FALSE); }
        else if (GET_WHEEL_DELTA_WPARAM(w) > 0) SendMessageA(h, WM_HSCROLL, SB_LINELEFT, 0);
        else SendMessageA(h, WM_HSCROLL, SB_LINERIGHT, 0);
        return 0;
    }
    case WM_LBUTTONDOWN: {
        POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        int ti;
        RECT cr;
        if (gui_hit(p, &ti, &cr)) {
            RECT del = gui_del_rect(cr);
            if (PtInRect(&del, p)) { /* delete button on the card */
                gui_delete_task(g_tasks[ti].id);
                InvalidateRect(h, NULL, FALSE);
                return 0;
            }
            g_drag = g_tasks[ti].id;
            g_dragX = p.x; g_dragY = p.y;
            SetCapture(h);
            InvalidateRect(h, NULL, FALSE);
            return 0;
        }
        {   /* "+" button in a column header */
            int c = gui_col_at(p);
            RECT cols[MAX_COLS], win;
            GetClientRect(h, &win);
            board_layout(win, cols);
            if (c >= 0 && p.x >= cols[c].right - 40 && p.y < cols[c].top + 40) {
                gui_add_dialog(c, -1);
                return 0;
            }
        }
        return 0;
    }
    case WM_MOUSEMOVE: {
        POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        int ti;
        g_dragX = p.x; g_dragY = p.y;
        if (g_drag >= 0) {
            g_dropCol = gui_col_at(p);
            InvalidateRect(h, NULL, FALSE);
            return 0;
        }
        {
            int nh = gui_hit(p, &ti, NULL) ? g_tasks[ti].id : -1;
            if (nh != g_hover) { g_hover = nh; InvalidateRect(h, NULL, FALSE); }
        }
        return 0;
    }
    case WM_LBUTTONDBLCLK: {
        POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        int ti; RECT cr;
        if (gui_hit(p, &ti, &cr)) { gui_add_dialog(g_tasks[ti].col, g_tasks[ti].id); return 0; }
        return 0;
    }
    case WM_LBUTTONUP: {
        POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        if (g_drag >= 0) {
            int col = gui_col_at(p);
            ReleaseCapture();
            if (col >= 0) {
                RECT win, cols[MAX_COLS], rc[512];
                int idx[512];
                int n;
                Task *t;
                GetClientRect(h, &win);
                board_layout(win, cols);
                n = card_layout(win, cols, rc, idx);
                EnterCriticalSection(&g_cs);
                t = find_task(g_drag);
                if (t && t->col == col)
                    reorder_locked(g_drag, col, drop_slot(rc, idx, n, col, p.y)); /* reorder in place */
                else
                    move_task_locked(g_drag, col, "move");
                LeaveCriticalSection(&g_cs);
            }
            g_drag = -1;
            g_dropCol = -1;
            InvalidateRect(h, NULL, FALSE);
        }
        return 0;
    }
    case WM_RBUTTONUP: {
        POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        int ti;
        if (gui_hit(p, &ti, NULL)) {
            HMENU mn = CreatePopupMenu();
            g_menuId = g_tasks[ti].id;
            AppendMenuA(mn, MF_STRING, MENU_EDIT, "Edit task");
            AppendMenuA(mn, MF_STRING, MENU_DELETE, "Delete task");
            SetForegroundWindow(h);
            { POINT sp = p; ClientToScreen(h, &sp); /* menu takes screen coords */
              TrackPopupMenu(mn, TPM_RIGHTBUTTON, sp.x, sp.y, 0, h, NULL); }
            DestroyMenu(mn);
        }
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(w) == ID_PROJECT_LIST && HIWORD(w) == LBN_SELCHANGE) {
            int row = (int)SendMessageA(g_hProjects, LB_GETCURSEL, 0, 0);
            if (row >= 0) {
                g_active_project_id = (int)SendMessageA(g_hProjects, LB_GETITEMDATA, row, 0);
                EnterCriticalSection(&g_cs); save_board(); LeaveCriticalSection(&g_cs);
                memset(g_scrollY, 0, sizeof(g_scrollY)); InvalidateRect(h, NULL, FALSE);
            }
        } else if (LOWORD(w) == ID_PROJECT_ADD) gui_project_dialog(-1);
        else if (LOWORD(w) == ID_PROJECT_EDIT) gui_project_dialog(g_active_project_id);
        else if (LOWORD(w) == ID_PROJECT_DELETE) {
            JVal *a = json_new(JV_OBJ); char *res;
            json_obj_set(a, "id", json_num(g_active_project_id)); res = call_tool("delete_project", a);
            if (res && strncmp(res, "{\"error\":", 9) == 0) MessageBoxA(h, res, "Could not delete project", MB_OK | MB_ICONINFORMATION);
            free(res); json_free(a); gui_refresh_projects(); InvalidateRect(h, NULL, FALSE);
        }
        else if (LOWORD(w) == MENU_EDIT && g_menuId >= 0) {
            Task *t;
            int c = 0;
            EnterCriticalSection(&g_cs);
            t = find_task(g_menuId);
            if (t) c = t->col;
            LeaveCriticalSection(&g_cs);
            gui_add_dialog(c, g_menuId);
        }
        else if (LOWORD(w) == MENU_DELETE && g_menuId >= 0) {
            gui_delete_task(g_menuId);
        }
        return 0;
    case WM_TIMER:
        EnterCriticalSection(&g_cs);
        { int changed = reload_board_if_changed();
        LeaveCriticalSection(&g_cs);
        if (changed) gui_refresh_projects(); }
        InvalidateRect(h, NULL, FALSE);
        return 0;
    case WM_CTLCOLORLISTBOX:
        SetTextColor((HDC)w, C_TEXT); SetBkColor((HDC)w, C_COL); return (LRESULT)g_brCol;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(h, m, w, l);
}

static void gui_run(void) {
    WNDCLASSEXA wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = gui_proc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = "KanbanBoard";
    wc.style = CS_DBLCLKS;
    RegisterClassExA(&wc);
    g_fTitle = CreateFontA(-19, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
    g_fBody = CreateFontA(-15, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
    g_fSub = CreateFontA(-12, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
    g_brCol = CreateSolidBrush(C_COL);
    g_brCard = CreateSolidBrush(C_CARD);
    g_hMain = CreateWindowExA(0, "KanbanBoard", "Kanban",
        WS_OVERLAPPEDWINDOW | WS_HSCROLL | WS_CLIPCHILDREN, 60, 60, 1320, 760, NULL, NULL, wc.hInstance, NULL);
    g_hProjects = CreateWindowExA(0, "LISTBOX", NULL,
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS,
        12, GUI_HDR, GUI_SIDE - 24, 500, g_hMain, (HMENU)ID_PROJECT_LIST, wc.hInstance, NULL);
    SendMessageA(g_hProjects, WM_SETFONT, (WPARAM)g_fBody, TRUE);
    CreateWindowExA(0, "BUTTON", "Add", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 12, 600, 52, 32, g_hMain, (HMENU)ID_PROJECT_ADD, wc.hInstance, NULL);
    CreateWindowExA(0, "BUTTON", "Edit", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 68, 600, 52, 32, g_hMain, (HMENU)ID_PROJECT_EDIT, wc.hInstance, NULL);
    CreateWindowExA(0, "BUTTON", "Delete", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 124, 600, 54, 32, g_hMain, (HMENU)ID_PROJECT_DELETE, wc.hInstance, NULL);
    { RECT r; GetClientRect(g_hMain, &r); SendMessageA(g_hMain, WM_SIZE, SIZE_RESTORED, MAKELPARAM(r.right, r.bottom)); }
    gui_refresh_projects();
    ShowWindow(g_hMain, SW_SHOW);
    SetTimer(g_hMain, 1, 900, NULL);
    for (;;) {
        MSG msg;
        if (!GetMessageA(&msg, NULL, 0, 0)) break;
        if (msg.hwnd == g_hDlg && msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            DestroyWindow(g_hDlg);
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    KillTimer(g_hMain, 1);
}

int main(int argc, char **argv) {
    int i, ui = 1, port = 0, gui = 1, file_explicit = 0; /* GUI by default; --no-gui hides it */
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--no-ui") == 0) { ui = 0; gui = 0; }
        else if (strcmp(argv[i], "--gui") == 0) gui = 1;
        else if (strcmp(argv[i], "--no-gui") == 0) gui = 0;
        else if (strcmp(argv[i], "--file") == 0 && i + 1 < argc) { g_file = argv[++i]; file_explicit = 1; }
        else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) port = atoi(argv[++i]);
    }

    if (!file_explicit) {
        char exe_path[32768];
        DWORD n = GetModuleFileNameA(NULL, exe_path, (DWORD)sizeof(exe_path));
        if (n > 0 && n < sizeof(exe_path)) {
            char *slash1 = strrchr(exe_path, '\\');
            char *slash2 = strrchr(exe_path, '/');
            char *slash = slash1 && (!slash2 || slash1 > slash2) ? slash1 : slash2;
            if (slash) {
                size_t dir_len = (size_t)(slash - exe_path + 1);
                if (dir_len + sizeof("kanban.json") <= sizeof(g_default_file)) {
                    memcpy(g_default_file, exe_path, dir_len);
                    memcpy(g_default_file + dir_len, "kanban.json", sizeof("kanban.json"));
                    g_file = g_default_file;
                }
            }
        }
        if (!g_file) g_file = "kanban.json";
    }

    InitializeCriticalSection(&g_cs);
    InitializeCriticalSection(&g_io_cs);
    InitializeCriticalSection(&g_conn_cs);

    load_board();
    ensure_project();

    if (port) {
        SOCKET ls;
        struct sockaddr_in sa;
        WSADATA wd;
        WSAStartup(MAKEWORD(2, 2), &wd);
        ls = socket(AF_INET, SOCK_STREAM, 0);
        sa.sin_family = AF_INET;
        sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        sa.sin_port = htons((unsigned short)port);
        bind(ls, (struct sockaddr *)&sa, sizeof(sa));
        listen(ls, 4);
        g_have_port = 1;
        CreateThread(NULL, 0, tcp_accept, &ls, 0, NULL);
    }

    if (gui) {
        gui_run();
        g_running = 0;
        return 0;
    }
    if (ui && _isatty(_fileno(stdin))) {
        ui_loop();
    } else {
        ui = 0;
        CreateThread(NULL, 0, serve_stdio, NULL, 0, NULL);
        for (;;) Sleep(1000);
    }
    g_running = 0;
    return 0;
}
