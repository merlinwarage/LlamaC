/* checkpoint_tests.c - tests for checkpoint.h on real files in %TEMP%: what a restore would overwrite, and that every
   version it replaces is copied first. Windows only (unlike the other tests).
   Build: cl /nologo /W3 /utf-8 tests\checkpoint_tests.c */
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stddef.h>
#include <time.h>
#include <math.h>
#include <ctype.h>
#include <wchar.h>
#include "../src/util.h"
#include "../src/json.h"
#include "../src/provider.h"
#include "../src/config.h"
#include "../src/chat_tree.h"
#include "../src/win_base.h"
#include "../src/win_util.h"
#include "../src/checkpoint.h"
#pragma comment(linker, "/ENTRY:mainCRTStartup") /* win_base.h asks for a window program */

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

static wchar_t work[MAX_PATH], fA[MAX_PATH], fB[MAX_PATH], keepd[MAX_PATH];
static void put(const wchar_t *p, const char *s) { CHECK(write_file(p, s, strlen(s))); }
static int is(const wchar_t *p, const char *s)
{ /* s NULL: the file must not exist */
    size_t n;
    char *b = (char *)read_file(p, &n);
    int r = s ? b && !strcmp(b, s) : !b && GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES;
    free(b);
    return r;
}
/* a tool call of the model: s NULL deletes the file */
static void model(const char *id, const wchar_t *p, const char *s)
{
    strcpy(g_cp_conv, "c1");
    strcpy(g_cp_tcid, id);
    cp_record(p);
    if (s)
        put(p, s);
    else
        DeleteFileW(p);
    cp_call_done();
    g_cp_tcid[0] = g_cp_conv[0] = 0;
}
static int plan1(char **ids, int n)
{ /* the state of the only file, -1 when it is not exactly one */
    CpFile *f;
    int c = cp_plan("c1", ids, n, &f), r = c == 1 ? f[0].state : -1;
    cp_files_free(f, c);
    return r;
}
static int restore(char **ids, int n, int *saved)
{
    int done;
    cp_keep_dir("c1", keepd);
    return cp_restore("c1", ids, n, keepd, &done, saved);
}
/* the keep folder has a copy with this content */
static int kept(const char *s)
{
    wchar_t pat[MAX_PATH], f[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int r = 0;
    _snwprintf(pat, MAX_PATH, L"%ls\\0*", keepd);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    do
    {
        _snwprintf(f, MAX_PATH, L"%ls\\%ls", keepd, fd.cFileName);
        r |= is(f, s);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return r;
}
static void fresh(void)
{
    wchar_t d[MAX_PATH];
    cp_delete_conv("c1");
    cp_dir("c1", d);
    CHECK(GetFileAttributesW(d) == INVALID_FILE_ATTRIBUTES); /* the keep folders went too */
    SetFileAttributesW(fA, FILE_ATTRIBUTE_NORMAL);
    DeleteFileW(fA);
    DeleteFileW(fB);
}

int main(void)
{
    char *a[] = {"t1", "t2", "t3"}, *b[] = {"t2"};
    int saved, n;
    CpFile *f;
    GetTempPathW(MAX_PATH - 60, work);
    swprintf(work + wcslen(work), 50, L"llamac-cp-test-%lu", GetCurrentProcessId());
    CreateDirectoryW(work, NULL);
    wcscpy(dataDir, work);
    swprintf(fA, MAX_PATH, L"%ls\\\x00E1rv\x00EDz a.txt", work); /* accents and a space */
    swprintf(fB, MAX_PATH, L"%ls\\b.txt", work);

    /* only the model changed it, twice */
    put(fA, "v0");
    model("t1", fA, "v1");
    model("t2", fA, "v2");
    CHECK(plan1(a, 3) == CP_SAME);
    CHECK(!restore(a, 3, &saved) && is(fA, "v0") && saved == 1 && kept("v2"));
    CHECK(cp_plan("c1", a, 3, &f) == 0); /* the entries are used up */
    cp_files_free(f, 0);
    fresh();

    /* the user edited it afterwards: said before, copied, restored */
    put(fA, "v0");
    model("t1", fA, "v1");
    put(fA, "v1 + mine");
    CHECK(plan1(a, 3) == CP_CHANGED);
    CHECK(!restore(a, 3, &saved) && is(fA, "v0") && kept("v1 + mine"));
    fresh();

    /* the user edited it between two changes of the model: that version is only in a backup */
    put(fA, "v0");
    model("t1", fA, "v1");
    put(fA, "v1 + mine");
    model("t2", fA, "v2");
    CHECK(plan1(a, 3) == CP_CHANGED);
    CHECK(plan1(b, 1) == CP_SAME); /* going back only to the user's version loses nothing */
    CHECK(!restore(a, 3, &saved) && is(fA, "v0") && saved == 2 && kept("v1 + mine") && kept("v2"));
    fresh();

    /* back to a later message: the earlier entry stays and still matches */
    put(fA, "v0");
    model("t1", fA, "v1");
    model("t2", fA, "v2");
    CHECK(!restore(b, 1, &saved) && is(fA, "v1"));
    CHECK(plan1(a, 3) == CP_SAME);
    CHECK(!restore(a, 3, &saved) && is(fA, "v0"));
    fresh();

    /* the user already put the old text back: nothing is lost */
    put(fA, "v0");
    model("t1", fA, "v1");
    put(fA, "v0");
    CHECK(plan1(a, 3) == CP_SAME);
    fresh();

    /* checkpoints of an older version: no recorded states */
    put(fA, "v0");
    model("t1", fA, "v1");
    cp_dir("c1", keepd);
    wcscat(keepd, L"\\after.txt");
    CHECK(DeleteFileW(keepd));
    CHECK(plan1(a, 3) == CP_UNKNOWN);
    CHECK(!restore(a, 3, &saved) && is(fA, "v0") && kept("v1"));
    fresh();

    /* a file the model created, then the user worked on it: the restore deletes it, the copy stays */
    model("t1", fA, "new");
    CHECK(plan1(a, 3) == CP_SAME);
    put(fA, "new + mine");
    CHECK(plan1(a, 3) == CP_CHANGED);
    CHECK(!restore(a, 3, &saved) && is(fA, NULL) && kept("new + mine"));
    fresh();

    /* the model deleted it, the user made a new one */
    put(fA, "v0");
    model("t1", fA, NULL);
    CHECK(plan1(a, 3) == CP_SAME);
    put(fA, "again");
    CHECK(plan1(a, 3) == CP_CHANGED);
    CHECK(!restore(a, 3, &saved) && is(fA, "v0") && kept("again"));
    fresh();

    /* a move = two files in one call; and two steps on one file in one call */
    put(fA, "v0");
    strcpy(g_cp_conv, "c1");
    strcpy(g_cp_tcid, "t1");
    cp_record(fA);
    cp_record(fB);
    CHECK(MoveFileW(fA, fB));
    cp_call_done();
    strcpy(g_cp_tcid, "t2");
    cp_record(fB);
    put(fB, "half");
    cp_record(fB);
    put(fB, "full");
    cp_call_done();
    g_cp_tcid[0] = g_cp_conv[0] = 0;
    n = cp_plan("c1", a, 3, &f);
    CHECK(n == 2 && f[0].state == CP_SAME && f[1].state == CP_SAME);
    cp_files_free(f, n);
    CHECK(!restore(a, 3, &saved) && is(fA, "v0") && is(fB, NULL));
    fresh();

    /* the copy cannot be made (a file is in the folder's place): the file is not touched and can be restored later */
    put(fA, "v0");
    model("t1", fA, "v1");
    put(fA, "mine");
    {
        int done;
        wchar_t blocked[MAX_PATH];
        cp_keep_dir("c1", keepd);
        wcscpy(blocked, keepd);
        put(blocked, "x");
        CHECK(cp_restore("c1", a, 3, blocked, &done, &saved) == 1 && !done && !saved && is(fA, "mine"));
        DeleteFileW(blocked);
    }
    CHECK(plan1(a, 3) == CP_CHANGED);
    CHECK(!restore(a, 3, &saved) && is(fA, "v0") && kept("mine"));
    fresh();

    /* locked by another program: unknown, not touched */
    put(fA, "v0");
    model("t1", fA, "v1");
    {
        HANDLE h = CreateFileW(fA, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
        CHECK(plan1(a, 3) == CP_UNKNOWN);
        CHECK(restore(a, 3, &saved) == 1 && !saved);
        CloseHandle(h);
    }
    CHECK(is(fA, "v1") && !restore(a, 3, &saved) && is(fA, "v0"));
    fresh();

    /* a read-only file: the restore fails, its copy can still be deleted with the chat (fresh checks) */
    put(fA, "v0");
    model("t1", fA, "v1");
    SetFileAttributesW(fA, FILE_ATTRIBUTE_READONLY);
    CHECK(restore(a, 3, &saved) == 1 && saved == 1 && is(fA, "v1"));
    fresh();

    /* an empty file and one that never existed are different states */
    put(fA, "");
    model("t1", fA, "v1");
    CHECK(!restore(a, 3, &saved) && is(fA, ""));
    fresh();

    { /* cleanup */
        wchar_t d[MAX_PATH];
        swprintf(d, MAX_PATH, L"%ls\\checkpoints", work);
        RemoveDirectoryW(d);
        CHECK(RemoveDirectoryW(work));
    }
    printf("%d checks, %d failed\n", runs, fails);
    return fails ? 1 : 0;
}
