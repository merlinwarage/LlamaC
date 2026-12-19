/* store.c - board model, board file, cross-process transactions (see store.h) */
#define _CRT_SECURE_NO_WARNINGS
#include "store.h"
#include "json.h"
#include <ctype.h>
#include <stdio.h>
#include <wchar.h>

const char *const COL_NAMES[MAX_COLS] = { "backlog", "in_progress", "blocked", "done" };
const char *const COL_TITLES[MAX_COLS] = { "Backlog", "In progress", "Blocked", "Done" };
const char *const PRIO_NAMES[4] = { "none", "low", "medium", "high" };

Board g_board;

static CRITICAL_SECTION g_cs;
static HANDLE g_mutex;   /* named after the file: serialises every process that opens it */
static wchar_t *g_path, *g_tmp;
/* what the file looked like when last read or written: time, size and file id (a MoveFileEx replace gives a new id,
   so two saves within the mtime resolution of FAT or a network share are still told apart) */
typedef struct { FILETIME t; ULONGLONG size, idx; DWORD vol; } Stamp;
static Stamp g_seen;
static int g_seen_valid;
static __declspec(thread) int g_depth; /* this thread's transaction nesting */

const wchar_t *store_path(void) { return g_path; }

/* ---------- small model helpers ---------- */

Task *task_find(Board *b, int id)
{
    int i;
    for (i = 0; i < b->ntasks; i++)
        if (b->tasks[i].id == id) return &b->tasks[i];
    return NULL;
}

Project *project_find(Board *b, int id)
{
    int i;
    for (i = 0; i < b->nprojects; i++)
        if (b->projects[i].id == id) return &b->projects[i];
    return NULL;
}

static int name_eq(const char *a, const char *b) /* case-insensitive, '-' and ' ' match '_' */
{
    for (; *a && *b; a++, b++) {
        char x = (*a == '-' || *a == ' ') ? '_' : (char)tolower((unsigned char)*a);
        char y = (*b == '-' || *b == ' ') ? '_' : (char)tolower((unsigned char)*b);
        if (x != y) return 0;
    }
    return *a == *b;
}

int col_from_name(const char *s)
{
    int i;
    if (!s) return -1;
    for (i = 0; i < MAX_COLS; i++)
        if (name_eq(s, COL_NAMES[i])) return i;
    if (name_eq(s, "todo") || name_eq(s, "to_do")) return COL_BACKLOG;
    if (name_eq(s, "doing") || name_eq(s, "inprogress")) return COL_PROGRESS;
    return -1;
}

int prio_from_name(const char *s)
{
    int i;
    if (!s) return -1;
    for (i = 0; i < 4; i++)
        if (name_eq(s, PRIO_NAMES[i])) return i;
    if (name_eq(s, "med")) return 2;
    return -1;
}

static void touch(Board *b) { b->dirty = 1; b->gen++; }

static void free_task(Task *t) { free(t->title); free(t->desc); free(t->log); free(t->blocked_reason); }
static void free_project(Project *p) { free(p->name); free(p->desc); }

static void board_clear(Board *b)
{
    int i;
    for (i = 0; i < b->ntasks; i++) free_task(&b->tasks[i]);
    for (i = 0; i < b->nprojects; i++) free_project(&b->projects[i]);
    b->ntasks = b->nprojects = 0;
    b->next_id = b->next_project_id = b->active_project_id = 1;
}

static Project *project_push(Board *b)
{
    Project *p;
    if (b->nprojects >= b->project_cap) {
        b->project_cap = b->project_cap ? b->project_cap * 2 : 8;
        b->projects = (Project *)xrealloc(b->projects, sizeof(Project) * b->project_cap);
    }
    p = &b->projects[b->nprojects++];
    memset(p, 0, sizeof *p);
    return p;
}

static Task *task_push(Board *b)
{
    Task *t;
    if (b->ntasks >= b->task_cap) {
        b->task_cap = b->task_cap ? b->task_cap * 2 : 32;
        b->tasks = (Task *)xrealloc(b->tasks, sizeof(Task) * b->task_cap);
    }
    t = &b->tasks[b->ntasks++];
    memset(t, 0, sizeof *t);
    return t;
}

/* Every board has at least one project, and the active one exists. */
static void board_fix(Board *b)
{
    if (!b->nprojects) {
        Project *p = project_push(b);
        p->id = b->next_project_id > 1 ? b->next_project_id : 1;
        b->next_project_id = p->id + 1;
        p->name = xstrdup("My project");
        p->desc = xstrdup("");
        now_str(p->created_at, TS_LEN);
        strcpy(p->updated_at, p->created_at);
    }
    if (!project_find(b, b->active_project_id)) b->active_project_id = b->projects[0].id;
}

/* Done tasks newest first; a stable sort over the done slots only, so other columns keep their order. */
static void sort_done(Board *b)
{
    int i, j, n = 0;
    int *slot = (int *)xrealloc(NULL, sizeof(int) * (b->ntasks + 1));
    Task *tmp;
    for (i = 0; i < b->ntasks; i++)
        if (b->tasks[i].col == COL_DONE) slot[n++] = i;
    tmp = (Task *)xrealloc(NULL, sizeof(Task) * (n + 1));
    for (i = 0; i < n; i++) {
        Task t = b->tasks[slot[i]];
        for (j = i; j > 0 && strcmp(tmp[j - 1].done_at, t.done_at) < 0; j--) tmp[j] = tmp[j - 1];
        tmp[j] = t;
    }
    for (i = 0; i < n; i++) b->tasks[slot[i]] = tmp[i];
    free(tmp);
    free(slot);
}

/* ---------- file ---------- */

static int file_stamp(Stamp *s)
{
    BY_HANDLE_FILE_INFORMATION fi;
    HANDLE h = CreateFileW(g_path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    int ok;
    if (h == INVALID_HANDLE_VALUE) return 0;
    ok = GetFileInformationByHandle(h, &fi) && !(fi.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY);
    CloseHandle(h);
    if (!ok) return 0;
    s->t = fi.ftLastWriteTime;
    s->size = ((ULONGLONG)fi.nFileSizeHigh << 32) | fi.nFileSizeLow;
    s->idx = ((ULONGLONG)fi.nFileIndexHigh << 32) | fi.nFileIndexLow;
    s->vol = fi.dwVolumeSerialNumber;
    return 1;
}
static int stamp_eq(const Stamp *a, const Stamp *b)
{
    return CompareFileTime(&a->t, &b->t) == 0 && a->size == b->size && a->idx == b->idx && a->vol == b->vol;
}
static void remember_stamp(void) { g_seen_valid = file_stamp(&g_seen); }

static char *read_all(const wchar_t *path)
{
    FILE *f = _wfopen(path, L"rb");
    char *buf = NULL;
    size_t len = 0, cap = 0, got;
    if (!f) return NULL;
    do {
        if (len + 65536 + 1 > cap) { cap = cap ? cap * 2 : 131072; buf = (char *)xrealloc(buf, cap); }
        got = fread(buf + len, 1, cap - len - 1, f);
        len += got;
    } while (got > 0);
    fclose(f);
    buf[len] = 0;
    return buf;
}

static void field(char *dst, const JVal *o, const char *key) { scopy(dst, TS_LEN, jstr(o, key, "")); }

/* Fills b from the file. Returns 1 ok, 0 no file (b untouched), -1 unreadable (b untouched). */
static int load_file(Board *b)
{
    char *text = read_all(g_path);
    JVal *root;
    const JVal *arr;
    int i;
    if (!text) return GetFileAttributesW(g_path) == INVALID_FILE_ATTRIBUTES ? 0 : -1;
    root = json_parse(text);
    free(text);
    if (!root || root->t != JV_OBJ) { json_free(root); return -1; }

    board_clear(b);
    b->next_id = (int)jnum(root, "next_id", 1);
    b->next_project_id = (int)jnum(root, "next_project_id", 1);
    if (b->next_id < 1) b->next_id = 1; /* a hand-edited 0 gave a task id 0, renumbered at the next load */
    if (b->next_project_id < 1) b->next_project_id = 1;
    b->active_project_id = (int)jnum(root, "active_project_id", 1);
    arr = json_get(root, "projects");
    if (!arr || arr->t != JV_ARR) b->dirty = 1; /* a board from before projects: migrated and saved */
    if (arr && arr->t == JV_ARR)
        for (i = 0; i < arr->nitems; i++) {
            const JVal *v = arr->items[i];
            Project *p;
            int id = (int)jnum(v, "id", 0);
            if (id <= 0 || project_find(b, id)) id = b->next_project_id;
            p = project_push(b);
            p->id = id;
            p->name = xstrdup(jstr(v, "name", "Untitled project"));
            p->desc = xstrdup(jstr(v, "description", ""));
            field(p->created_at, v, "createdAt");
            field(p->updated_at, v, "updatedAt");
            if (p->id >= b->next_project_id) b->next_project_id = p->id + 1;
        }
    board_fix(b);
    arr = json_get(root, "tasks");
    if (arr && arr->t == JV_ARR)
        for (i = 0; i < arr->nitems; i++) {
            const JVal *v = arr->items[i];
            Task *t;
            int id = (int)jnum(v, "id", 0), col = col_from_name(jstr(v, "column", "backlog")), prio = (int)jnum(v, "prio", 0);
            if (id <= 0 || task_find(b, id)) { id = b->next_id; b->dirty = 1; }
            t = task_push(b);
            t->id = id;
            if (!json_get(v, "projectId")) b->dirty = 1;
            t->project_id = (int)jnum(v, "projectId", b->projects[0].id);
            if (!project_find(b, t->project_id)) t->project_id = b->projects[0].id;
            t->col = col < 0 ? COL_BACKLOG : col;
            t->prio = prio < 0 ? 0 : prio > 3 ? 3 : prio;
            t->title = xstrdup(jstr(v, "title", ""));
            t->desc = xstrdup(jstr(v, "desc", ""));
            t->log = xstrdup(jstr(v, "log", ""));
            t->blocked_reason = xstrdup(jstr(v, "blockedReason", ""));
            field(t->updated, v, "updated");
            field(t->created_at, v, "createdAt");
            field(t->started_at, v, "startedAt");
            field(t->blocked_at, v, "blockedAt");
            field(t->done_at, v, "doneAt");
            if (!t->created_at[0]) strcpy(t->created_at, t->updated);
            if (t->id >= b->next_id) b->next_id = t->id + 1;
        }
    json_free(root);
    sort_done(b);
    b->gen++;
    return 1;
}

static char *board_to_text(const Board *b)
{
    JB out;
    JVal *root = json_new(JV_OBJ), *projects = json_new(JV_ARR), *tasks = json_new(JV_ARR);
    int i;
    json_obj_set(root, "next_id", json_num(b->next_id));
    json_obj_set(root, "next_project_id", json_num(b->next_project_id));
    json_obj_set(root, "active_project_id", json_num(b->active_project_id));
    for (i = 0; i < b->nprojects; i++) {
        const Project *p = &b->projects[i];
        JVal *o = json_arr_push(projects, json_new(JV_OBJ));
        json_obj_set(o, "id", json_num(p->id));
        json_obj_set(o, "name", json_str(p->name));
        json_obj_set(o, "description", json_str(p->desc));
        json_obj_set(o, "createdAt", json_str(p->created_at));
        json_obj_set(o, "updatedAt", json_str(p->updated_at));
    }
    json_obj_set(root, "projects", projects);
    for (i = 0; i < b->ntasks; i++) {
        const Task *t = &b->tasks[i];
        JVal *o = json_arr_push(tasks, json_new(JV_OBJ));
        json_obj_set(o, "id", json_num(t->id));
        json_obj_set(o, "projectId", json_num(t->project_id));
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
    }
    json_obj_set(root, "tasks", tasks);
    jb_init(&out);
    jb_print(&out, root, 2);
    jb_put(&out, "\n");
    json_free(root);
    return jb_take(&out);
}

static int write_file(const wchar_t *path, const char *text)
{
    FILE *f = _wfopen(path, L"wb");
    size_t n = strlen(text);
    int ok;
    if (!f) return 0;
    ok = fwrite(text, 1, n, f) == n;
    if (fflush(f) != 0) ok = 0;
    if (fclose(f) != 0) ok = 0;
    return ok;
}

/* Temp file + atomic rename: a reader never sees half a board. If the rename keeps failing (another program holds
   the file open without delete sharing) the file is overwritten in place instead. */
static int save_file(Board *b)
{
    char *text = board_to_text(b);
    int ok = 0, i;
    if (write_file(g_tmp, text)) {
        for (i = 0; i < 10 && !ok; i++) {
            ok = MoveFileExW(g_tmp, g_path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
            if (!ok) Sleep(15);
        }
        if (!ok) {
            DeleteFileW(g_tmp);
            ok = write_file(g_path, text);
        }
    }
    free(text);
    if (ok) {
        b->dirty = 0;
        remember_stamp();
    }
    return ok;
}

/* ---------- transactions ---------- */

static void reload_if_changed(void)
{
    Stamp now;
    int r, tries;
    if (!file_stamp(&now)) return; /* deleted: keep what we have, the next save recreates it */
    if (g_seen_valid && stamp_eq(&now, &g_seen)) return; /* unchanged - also a broken file: not read again until it
                                                             changes (each read cost 3 tries and 90 ms) */
    for (tries = 0; tries < 3; tries++) { /* an old kanban.exe may still write in place: give it a moment */
        r = load_file(&g_board);
        if (r >= 0) break;
        Sleep(30);
    }
    g_board.load_error = r < 0;
    if (r != 0) remember_stamp();
}

/* The named mutex first (it also orders this process's threads: a mutex belongs to a thread), then the critical
   section: waiting for another process never holds g_cs, which the window's paint takes as its read lock. */
static void lock(void)
{
    if (g_depth++ == 0 && g_mutex) {
        DWORD w = WaitForSingleObject(g_mutex, 10000);
        (void)w; /* WAIT_ABANDONED still gives us the mutex; a timeout means a hung peer: carry on */
    }
    EnterCriticalSection(&g_cs);
}

static void unlock(void)
{
    LeaveCriticalSection(&g_cs);
    if (--g_depth == 0 && g_mutex) ReleaseMutex(g_mutex);
}

Board *store_begin(void)
{
    lock();
    if (g_depth == 1) reload_if_changed();
    if (g_board.load_error) { unlock(); return NULL; }
    return &g_board;
}

int store_end(void)
{
    int ok = 1;
    if (g_depth == 1 && g_board.dirty && !g_board.load_error) {
        ok = save_file(&g_board);
        if (!ok) { /* the change was reported as failed: it must not stay in memory and go out with the next save */
            g_seen_valid = 0;
            reload_if_changed();
            if (!g_board.load_error) g_board.dirty = 0;
        }
    }
    unlock();
    return ok;
}

void store_read_lock(void) { EnterCriticalSection(&g_cs); }
void store_read_unlock(void) { LeaveCriticalSection(&g_cs); }

int store_sync(void)
{
    unsigned gen;
    lock();
    gen = g_board.gen;
    if (g_depth == 1) reload_if_changed();
    unlock();
    return gen != g_board.gen;
}

int store_open(const wchar_t *path)
{
    wchar_t full[MAX_PATH * 4], name[96];
    unsigned h = 2166136261u;
    const wchar_t *s;
    DWORD n;
    size_t len;
    InitializeCriticalSection(&g_cs);
    n = GetFullPathNameW(path, MAX_PATH * 4, full, NULL);
    if (!n || n >= MAX_PATH * 4) wcsncpy(full, path, MAX_PATH * 4 - 1), full[MAX_PATH * 4 - 1] = 0;
    len = wcslen(full);
    g_path = (wchar_t *)xrealloc(NULL, sizeof(wchar_t) * (len + 1));
    wcscpy(g_path, full);
    g_tmp = (wchar_t *)xrealloc(NULL, sizeof(wchar_t) * (len + 5));
    wcscpy(g_tmp, full);
    wcscat(g_tmp, L".tmp");
    for (s = full; *s; s++) h = (h ^ (unsigned)towlower(*s)) * 16777619u;
    _snwprintf(name, 96, L"Local\\kanban-board-%08x", h);
    name[95] = 0;
    g_mutex = CreateMutexW(NULL, FALSE, name);

    g_board.next_id = g_board.next_project_id = g_board.active_project_id = 1;
    lock();
    reload_if_changed();
    board_fix(&g_board);
    if (g_board.dirty && !g_board.load_error) save_file(&g_board);
    unlock();
    return !g_board.load_error;
}

void store_close(void)
{
    board_clear(&g_board);
    free(g_board.tasks);
    free(g_board.projects);
    memset(&g_board, 0, sizeof g_board);
    if (g_mutex) CloseHandle(g_mutex);
    g_mutex = NULL;
    free(g_path);
    free(g_tmp);
    g_path = g_tmp = NULL;
    g_seen_valid = 0;
    DeleteCriticalSection(&g_cs);
}

/* ---------- edits ---------- */

Project *project_add(Board *b, const char *name, const char *desc)
{
    Project *p = project_push(b);
    p->id = b->next_project_id++;
    p->name = xstrdup(name);
    p->desc = xstrdup(desc ? desc : "");
    now_str(p->created_at, TS_LEN);
    strcpy(p->updated_at, p->created_at);
    touch(b);
    return p;
}

void project_set(Board *b, Project *p, const char *name, const char *desc)
{
    if (name) { free(p->name); p->name = xstrdup(name); }
    if (desc) { free(p->desc); p->desc = xstrdup(desc); }
    now_str(p->updated_at, TS_LEN);
    touch(b);
}

int project_task_count(Board *b, int project_id)
{
    int i, n = 0;
    for (i = 0; i < b->ntasks; i++)
        if (b->tasks[i].project_id == project_id) n++;
    return n;
}

int project_delete(Board *b, int id)
{
    Project *p = project_find(b, id);
    int i;
    if (!p) return -1;
    if (project_task_count(b, id)) return -2;
    if (b->nprojects == 1) return -3;
    i = (int)(p - b->projects);
    free_project(p);
    memmove(&b->projects[i], &b->projects[i + 1], sizeof(Project) * (b->nprojects - i - 1));
    b->nprojects--;
    if (b->active_project_id == id) b->active_project_id = b->projects[i < b->nprojects ? i : b->nprojects - 1].id;
    touch(b);
    return 0;
}

void project_activate(Board *b, int id)
{
    if (b->active_project_id == id || !project_find(b, id)) return;
    b->active_project_id = id;
    touch(b);
}

static void stamp_col(Task *t, int col)
{
    if (col == COL_PROGRESS && !t->started_at[0]) strcpy(t->started_at, t->updated);
    if (col == COL_BLOCKED) strcpy(t->blocked_at, t->updated);
    if (col == COL_DONE) strcpy(t->done_at, t->updated);
}

Task *task_add(Board *b, int project_id, int col, const char *title, const char *desc, int prio, const char *blocked_reason)
{
    Task *t = task_push(b);
    int id = b->next_id++;
    t->id = id;
    t->project_id = project_id;
    t->col = col;
    t->prio = prio;
    t->title = xstrdup(title);
    t->desc = xstrdup(desc ? desc : "");
    t->log = xstrdup("");
    t->blocked_reason = xstrdup(blocked_reason ? blocked_reason : "");
    now_str(t->updated, TS_LEN);
    strcpy(t->created_at, t->updated);
    stamp_col(t, col);
    sort_done(b);
    touch(b);
    return task_find(b, id);
}

void task_set_text(Board *b, Task *t, const char *title, const char *desc, const char *blocked_reason)
{
    if (title) { free(t->title); t->title = xstrdup(title); }
    if (desc) { free(t->desc); t->desc = xstrdup(desc); }
    if (blocked_reason) { free(t->blocked_reason); t->blocked_reason = xstrdup(blocked_reason); }
    now_str(t->updated, TS_LEN);
    touch(b);
}

void task_set_prio(Board *b, Task *t, int prio)
{
    t->prio = prio < 0 ? 0 : prio > 3 ? 3 : prio;
    now_str(t->updated, TS_LEN);
    touch(b);
}

void task_set_date(Board *b, Task *t, char *fieldp, const char *value)
{
    int resort = fieldp == t->done_at;
    scopy(fieldp, TS_LEN, value);
    now_str(t->updated, TS_LEN);
    if (resort) sort_done(b); /* t may move: callers must not keep using it */
    touch(b);
}

Task *task_place(Board *b, int id, int col, int slot)
{
    Task *t = task_find(b, id), tmp;
    int from, pos = -1, last = -1, seen = 0, i, old_col;
    if (!t) return NULL;
    tmp = *t;
    old_col = tmp.col;
    from = (int)(t - b->tasks);
    memmove(&b->tasks[from], &b->tasks[from + 1], sizeof(Task) * (b->ntasks - from - 1));
    b->ntasks--;
    for (i = 0; i < b->ntasks; i++) {
        if (b->tasks[i].col != col || b->tasks[i].project_id != tmp.project_id) continue;
        if (slot >= 0 && seen++ == slot) { pos = i; break; }
        last = i;
    }
    if (pos < 0) pos = last >= 0 ? last + 1 : b->ntasks;
    memmove(&b->tasks[pos + 1], &b->tasks[pos], sizeof(Task) * (b->ntasks - pos));
    b->tasks[pos] = tmp;
    b->ntasks++;
    t = &b->tasks[pos];
    t->col = col;
    now_str(t->updated, TS_LEN);
    if (col != old_col) stamp_col(t, col);
    sort_done(b);
    touch(b);
    return task_find(b, id);
}

void task_move_project(Board *b, Task *t, int project_id)
{
    if (t->project_id == project_id) return;
    t->project_id = project_id;
    now_str(t->updated, TS_LEN);
    touch(b);
}

int task_delete(Board *b, int id)
{
    Task *t = task_find(b, id);
    int i;
    if (!t) return 0;
    i = (int)(t - b->tasks);
    free_task(t);
    memmove(&b->tasks[i], &b->tasks[i + 1], sizeof(Task) * (b->ntasks - i - 1));
    b->ntasks--;
    touch(b);
    return 1;
}
