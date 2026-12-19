/* store.h - the board: projects and tasks, the board file, and safe sharing between processes.

   The GUI and any number of MCP server processes (one per client) can open the same board file. Every change runs as
   a transaction: store_begin() takes the in-process lock and a named mutex for the file, reloads the file if another
   process changed it, the caller edits g_board, and store_end() saves (write temp file + atomic rename) if anything
   changed. A board file that cannot be parsed is never overwritten: changes fail until it is fixed or removed. */
#ifndef KANBAN_STORE_H
#define KANBAN_STORE_H

#include "util.h"

enum { COL_BACKLOG, COL_PROGRESS, COL_BLOCKED, COL_DONE, MAX_COLS };
extern const char *const COL_NAMES[MAX_COLS];  /* file / MCP names: backlog, in_progress, blocked, done */
extern const char *const COL_TITLES[MAX_COLS]; /* UI labels */
extern const char *const PRIO_NAMES[4];        /* none, low, medium, high */

typedef struct Project {
    int id;
    char *name, *desc;
    char created_at[TS_LEN], updated_at[TS_LEN];
} Project;

typedef struct Task {
    int id, project_id;
    int col;  /* COL_* */
    int prio; /* 0 none, 1 low, 2 medium, 3 high */
    char *title, *desc, *log, *blocked_reason;
    char updated[TS_LEN], created_at[TS_LEN], started_at[TS_LEN], blocked_at[TS_LEN], done_at[TS_LEN];
} Task;

/* Task order in the array is the display order inside each column. Done tasks are kept newest first. */
typedef struct Board {
    Project *projects;
    int nprojects, project_cap, next_project_id, active_project_id;
    Task *tasks;
    int ntasks, task_cap, next_id;
    unsigned gen;   /* bumped on every load or change: the GUI relayouts when it moves */
    int dirty;      /* set by the edit functions, cleared by a successful save */
    int load_error; /* the file exists but is not a valid board: nothing is saved */
} Board;

extern Board g_board;

int  store_open(const wchar_t *path); /* loads (or starts an empty board); 0 if the file exists but is unreadable */
const wchar_t *store_path(void);
void store_close(void);

Board *store_begin(void);   /* lock + reload if the file changed on disk */
int    store_end(void);     /* save if dirty + unlock; 0 if a needed save failed */
int    store_sync(void);    /* reload if changed; returns 1 if the board changed */
/* in-process only (no file check): lets the GUI read g_board while a TCP client thread may edit it */
void   store_read_lock(void);
void   store_read_unlock(void);

/* lookups and edits: call between store_begin and store_end */
Task    *task_find(Board *b, int id);
Project *project_find(Board *b, int id);
int      col_from_name(const char *s);   /* -1 if unknown; accepts "in progress", "in-progress", any case */
int      prio_from_name(const char *s);  /* -1 if unknown; accepts "med" */

Project *project_add(Board *b, const char *name, const char *desc);
void     project_set(Board *b, Project *p, const char *name, const char *desc); /* NULL = keep */
int      project_task_count(Board *b, int project_id);
int      project_delete(Board *b, int id); /* 0 ok, -1 missing, -2 has tasks, -3 last project */
void     project_activate(Board *b, int id);

Task *task_add(Board *b, int project_id, int col, const char *title, const char *desc, int prio, const char *blocked_reason);
void  task_set_text(Board *b, Task *t, const char *title, const char *desc, const char *blocked_reason); /* NULL = keep */
void  task_set_prio(Board *b, Task *t, int prio);
void  task_set_date(Board *b, Task *t, char *field, const char *value);
/* Moves a task to column col, before the slot-th other task of its project in that column (slot < 0: at the end).
   Moving to a new column stamps startedAt / blockedAt / doneAt. Returns the task's new address. */
Task *task_place(Board *b, int id, int col, int slot);
void  task_move_project(Board *b, Task *t, int project_id);
int   task_delete(Board *b, int id);

#endif
