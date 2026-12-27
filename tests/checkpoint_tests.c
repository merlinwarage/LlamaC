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
#include "../src/prompts.h"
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
static const char *g_ids[] = {"c1", "c2", "c3"};
static const CpSet one = {g_ids, 1}, task = {g_ids, 3}; /* one chat; the three sessions of a LlamaC Loop task */
static const char *g_mconv = "c1";                      /* the chat the model works in */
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
    strcpy(g_cp_conv, g_mconv);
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
    CpPick pk = {ids, n, 0};
    int c = cp_plan(&one, &pk, &f), r = c == 1 ? f[0].state : -1;
    cp_files_free(f, c);
    return r;
}
static int restore(char **ids, int n, int *saved)
{
    int done;
    CpPick pk = {ids, n, 0};
    cp_keep_dir("c1", keepd);
    return cp_restore(&one, &pk, keepd, &done, saved);
}
/* the "files changed" window: undo every change of these files, whatever calls made them */
static int undo(char **paths, int n, int *saved)
{
    int done;
    CpPick pk = {paths, n, 1};
    cp_keep_dir("c1", keepd);
    return cp_restore(&one, &pk, keepd, &done, saved);
}
/* a move by one call; s = the text of the destination */
static void model_move(const char *id, const wchar_t *from, const wchar_t *to, const char *s)
{
    strcpy(g_cp_conv, g_mconv);
    strcpy(g_cp_tcid, id);
    cp_record(from);
    cp_record(to);
    DeleteFileW(from);
    put(to, s);
    cp_call_done();
    g_cp_tcid[0] = g_cp_conv[0] = 0;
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
    CpPick pa = {a, 3, 0};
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
    CHECK(cp_plan(&one, &pa, &f) == 0); /* the entries are used up */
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
    strcpy(g_cp_conv, g_mconv);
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
    n = cp_plan(&one, &pa, &f);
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
        CHECK(cp_restore(&one, &pa, blocked, &done, &saved) == 1 && !done && !saved && is(fA, "mine"));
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

    { /* ---- the whole chat, file by file ---- */
        char *ua = u_from(fA), *ub = u_from(fB), *pa1[1], *pb1[1], *both[2];
        unsigned long long st0;
        pa1[0] = both[0] = ua;
        pb1[0] = both[1] = ub;
        CHECK(cp_all(&one, &f) == 0 && cp_count(&one) == 0 && cp_stamp(&one) == 0);
        cp_files_free(f, 0);

        /* a server that calls every call "0": undoing one file must not touch the other */
        put(fA, "a0");
        model("0", fA, "a1");
        model("0", fB, "b1");
        model("0", fA, "a2");
        st0 = cp_stamp(&one);
        CHECK(st0 && cp_count(&one) == 2);
        n = cp_all(&one, &f);
        CHECK(n == 2 && !strcmp(f[0].path, ua) && !strcmp(f[1].path, ub));
        CHECK(n == 2 && f[0].existed && !f[1].existed && !f[0].asis && !f[1].asis && f[0].link != f[1].link);
        cp_files_free(f, n);
        CHECK(!undo(pa1, 1, &saved) && is(fA, "a0") && is(fB, "b1") && saved == 1 && kept("a2"));
        CHECK(cp_count(&one) == 1 && cp_stamp(&one) != st0);
        CHECK(!undo(pb1, 1, &saved) && is(fB, NULL) && kept("b1")); /* the model had created it */
        CHECK(cp_count(&one) == 0);
        fresh();

        /* as before again: listed, nothing to undo */
        put(fA, "a0");
        model("t1", fA, "a1");
        model("t2", fA, "a0");
        n = cp_all(&one, &f);
        CHECK(n == 1 && f[0].asis && f[0].state == CP_SAME);
        cp_files_free(f, n);
        put(fA, "mine"); /* then the user changed it */
        n = cp_all(&one, &f);
        CHECK(n == 1 && !f[0].asis && f[0].state == CP_CHANGED);
        cp_files_free(f, n);
        fresh();

        /* a move ties its two files together, also with an edit before and after it */
        put(fA, "a0");
        model("t1", fA, "a1");
        model_move("t2", fA, fB, "a1");
        model("t3", fB, "a2");
        n = cp_all(&one, &f);
        CHECK(n == 2 && f[0].link == f[1].link);
        cp_files_free(f, n);
        CHECK(!undo(both, 2, &saved) && is(fA, "a0") && is(fB, NULL) && kept("a2"));
        CHECK(cp_count(&one) == 0);
        fresh();

        /* the same without the link line (an older llamac wrote the entries) */
        put(fA, "a0");
        model_move("t1", fA, fB, "a0");
        {
            wchar_t d[MAX_PATH], af[MAX_PATH];
            cp_dir("c1", d);
            cp_bin_path(d, "after.txt", af);
            CHECK(DeleteFileW(af));
        }
        n = cp_all(&one, &f);
        CHECK(n == 2 && f[0].link == f[1].link);
        cp_files_free(f, n);
        fresh();

        /* a server that uses one id for every call: the user's edit between two calls is still seen, and kept */
        put(fA, "a0");
        model("0", fA, "a1");
        put(fA, "a1 + mine");
        model("0", fA, "a2");
        n = cp_all(&one, &f);
        CHECK(n == 1 && f[0].state == CP_CHANGED);
        cp_files_free(f, n);
        CHECK(!undo(pa1, 1, &saved) && is(fA, "a0") && saved == 2 && kept("a1 + mine"));
        fresh();

        { /* ---- a LlamaC Loop task: three sessions, one list ---- */
            CpPick pk = {pa1, 1, 1};
            int done;
            unsigned long long s1, s2;
            put(fA, "a0");
            model("0", fA, "a1");
            s1 = cp_stamp(&task);
            CHECK(s1 && cp_count(&task) == 1);
            g_mconv = "c2";
            model("0", fA, "a2");
            model("0", fB, "b1");
            s2 = cp_stamp(&task);
            CHECK(s2 != s1 && cp_count(&task) == 2 && cp_count(&one) == 1);
            g_mconv = "c3";
            model("0", fA, "a3");
            n = cp_all(&task, &f);
            CHECK(n == 2 && !strcmp(f[0].path, ua) && f[0].existed && f[0].state == CP_SAME && f[0].link != f[1].link);
            CHECK(n == 2 && is(f[0].bin, "a0")); /* the diff starts before the first session's change */
            cp_files_free(f, n);
            cp_keep_dir("c3", keepd);
            CHECK(!cp_restore(&task, &pk, keepd, &done, &saved) && done == 3 && saved == 1);
            CHECK(is(fA, "a0") && is(fB, "b1") && kept("a3"));
            n = cp_all(&task, &f); /* the other file's entry in session 2 is still there */
            CHECK(n == 1 && !strcmp(f[0].path, ub) && f[0].state == CP_SAME);
            cp_files_free(f, n);
            CHECK(cp_count(&one) == 0);

            /* the user went on in session 1 after session 3: the time decides, not the session number */
            cp_delete_conv("c2");
            DeleteFileW(fB);
            model("t1", fA, "x1");
            Sleep(1100);
            g_mconv = "c1";
            model("t2", fA, "x2");
            n = cp_all(&task, &f);
            CHECK(n == 1 && f[0].state == CP_SAME && is(f[0].bin, "a0"));
            cp_files_free(f, n);
            cp_keep_dir("c3", keepd);
            CHECK(!cp_restore(&task, &pk, keepd, &done, &saved) && done == 2 && is(fA, "a0"));

            /* moved in one session, edited in the next: undone together */
            model_move("t3", fA, fB, "a0");
            g_mconv = "c2";
            model("t4", fB, "b2");
            n = cp_all(&task, &f);
            CHECK(n == 2 && f[0].link == f[1].link);
            cp_files_free(f, n);
            pk.v = both;
            pk.n = 2;
            cp_keep_dir("c3", keepd);
            CHECK(!cp_restore(&task, &pk, keepd, &done, &saved) && done == 3 && is(fA, "a0") && is(fB, NULL));
            CHECK(cp_stamp(&task) == 0);
            g_mconv = "c1";
            cp_delete_conv("c2");
            cp_delete_conv("c3");
        }
        fresh();

        { /* the shown session has no checkpoints yet (just after a handoff): the copies need its folder */
            CpPick pk = {pa1, 1, 1};
            int done;
            wchar_t d[MAX_PATH];
            put(fA, "a0");
            model("t1", fA, "a1");
            cp_dir("c3", d);
            CHECK(GetFileAttributesW(d) == INVALID_FILE_ATTRIBUTES);
            cp_keep_dir("c3", keepd);
            CHECK(!cp_restore(&task, &pk, keepd, &done, &saved) && done == 1 && saved == 1 && is(fA, "a0") && kept("a1"));
            cp_delete_conv("c3");
            CHECK(GetFileAttributesW(d) == INVALID_FILE_ATTRIBUTES);
        }
        fresh();

        { /* a backup in the middle is gone (antivirus): the oldest one is what counts */
            wchar_t bin[MAX_PATH];
            CpIdx x;
            put(fA, "a0");
            model("t1", fA, "a1");
            model("t2", fA, "a2");
            CHECK(cp_load(&one, &x) == 2);
            cp_chat_file(&one, 0, x.e[1].bin, bin);
            cp_idx_free(&x);
            CHECK(DeleteFileW(bin));
            CHECK(!undo(pa1, 1, &saved) && is(fA, "a0") && kept("a2") && cp_count(&one) == 0);
            fresh();
            /* the oldest one is gone: the file is not touched, not even with a newer backup */
            put(fA, "a0");
            model("t1", fA, "a1");
            model("t2", fA, "a2");
            CHECK(cp_load(&one, &x) == 2);
            cp_chat_file(&one, 0, x.e[0].bin, bin);
            cp_idx_free(&x);
            CHECK(DeleteFileW(bin));
            CHECK(undo(pa1, 1, &saved) == 2 && is(fA, "a2") && cp_load(&one, &x) == 2);
            cp_idx_free(&x);
        }
        fresh();

        { /* the list needs no backup's content (thousands of files on a long task): the state is in after.txt */
            wchar_t bin[MAX_PATH], af[MAX_PATH];
            unsigned long long s1;
            CpIdx x;
            put(fA, "a0");
            model("t1", fA, "a1");
            put(fA, "a1 + mine");
            model("t2", fA, "a2");
            CHECK(cp_load(&one, &x) == 2);
            cp_chat_file(&one, 0, x.e[1].bin, bin);
            cp_state(bin, (char *)memset(af, 0, sizeof af));
            CHECK(x.e[1].before && !strcmp(x.e[1].before, (char *)af)); /* the same as reading it */
            cp_idx_free(&x);
            /* without those lines (made by an older version) the result is the same */
            n = cp_all(&one, &f);
            CHECK(n == 1 && f[0].state == CP_CHANGED && !f[0].asis);
            cp_files_free(f, n);
            cp_chat_file(&one, 0, "after.txt", af);
            {
                size_t len;
                char *t = (char *)read_file(af, &len);
                SB o = {0};
                for (char *l = t; l && *l;)
                {
                    char *nl = strchr(l, '\n');
                    if (*l != '<')
                        sb_add(&o, l, (size_t)(nl + 1 - l));
                    l = nl + 1;
                }
                CHECK(o.n && o.n < len);
                s1 = cp_stamp(&one);
                Sleep(20);
                put(af, sbs(&o));
                CHECK(cp_stamp(&one) != s1); /* a call that ended after the list was made: it is made again */
                free(o.p);
                free(t);
            }
            n = cp_all(&one, &f);
            CHECK(n == 1 && f[0].state == CP_CHANGED && !f[0].asis);
            cp_files_free(f, n);
            CHECK(!undo(pa1, 1, &saved) && is(fA, "a0") && saved == 2 && kept("a1 + mine"));
        }
        fresh();

        { /* Edit last with a server that calls every call "0": only the calls since that message */
            char *id0[] = {"0"};
            CpPick pk = {id0, 1, 0};
            int done;
            put(fA, "a0");
            model("0", fA, "a1");
            Sleep(1100);
            pk.since = (long long)time(NULL);
            model("0", fA, "a2");
            n = cp_plan(&one, &pk, &f);
            CHECK(n == 1 && f[0].state == CP_SAME);
            cp_files_free(f, n);
            cp_keep_dir("c1", keepd);
            CHECK(!cp_restore(&one, &pk, keepd, &done, &saved) && done == 1 && is(fA, "a1") && kept("a2"));
            CHECK(cp_count(&one) == 1);
        }
        fresh();
        free(ua);
        free(ub);
    }

    { /* cleanup */
        wchar_t d[MAX_PATH];
        swprintf(d, MAX_PATH, L"%ls\\checkpoints", work);
        RemoveDirectoryW(d);
        CHECK(RemoveDirectoryW(work));
    }
    printf("%d checks, %d failed\n", runs, fails);
    return fails ? 1 : 0;
}
