/* checkpoint.h - File checkpoints tied to the chat tree.
   Before a write tool changes a file, its previous content (or the fact that it did not exist) is saved under
   data\checkpoints\<chat id>\, keyed by the tool call id. Editing an earlier message (going back in the chat)
   can then restore every file the abandoned part of the conversation changed. */
#ifndef LLAMAC_CHECKPOINT_H
#define LLAMAC_CHECKPOINT_H

#define CP_MAX_FILE (20u * 1024 * 1024) /* larger files are not checkpointed */
/* set by the tool runner for the call being executed (write tools run one at a time) */
static char g_cp_conv[40], g_cp_tcid[96];
static CRITICAL_SECTION g_cp_cs;
static INIT_ONCE g_cp_init = INIT_ONCE_STATIC_INIT;
static void cp_lock(void)
{
    cs_once(&g_cp_init, &g_cp_cs);
    EnterCriticalSection(&g_cp_cs);
}
static void cp_dir(const char *conv_id, wchar_t *out)
{
    wchar_t id[48];
    int k = 0;
    for (const char *p = conv_id; *p && k < 44; p++)
        id[k++] = (isalnum((unsigned char)*p) || *p == '-' || *p == '_') ? (wchar_t)*p : L'_';
    id[k] = 0;
    _snwprintf(out, MAX_PATH, L"%ls\\checkpoints\\%ls", dataDir, id);
    out[MAX_PATH - 1] = 0;
}
/* ---------- what a file looked like after the model's change ----------
   after.txt: "<bin name>\t<state>\n" per index entry, written when the tool call ended. Comparing it with the file's
   next known state shows a change made by somebody else (the user, a formatter), which a restore would overwrite. A
   file of its own, so an older llamac still reads index.txt; an entry without a line (made by an older version) is "unknown". */
#define CP_STATE 48
static wchar_t g_cp_tpath[4][MAX_PATH]; /* files the running call recorded (tool runner thread only) */
static char g_cp_tbin[4][64];
static int g_cp_nt;
static void cp_touch(const wchar_t *path, const char *bin)
{
    if (g_cp_nt >= 4) /* no tool changes more than 2 files: the rest would be "unknown" */
        return;
    wcsncpy(g_cp_tpath[g_cp_nt], path, MAX_PATH - 1);
    g_cp_tpath[g_cp_nt][MAX_PATH - 1] = 0;
    snprintf(g_cp_tbin[g_cp_nt++], 64, "%s", bin);
}
/* "-" = no such file, "<size>:<FNV-1a 64>" = its content, "?" = cannot be told (locked, a folder, over 100 MB) */
static void cp_state(const wchar_t *path, char *out)
{
    DWORD at = GetFileAttributesW(path);
    size_t len = 0;
    unsigned char *b;
    unsigned long long h = 14695981039346656037ULL;
    strcpy(out, "?");
    if (at == INVALID_FILE_ATTRIBUTES)
    {
        DWORD e = GetLastError();
        if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND)
            strcpy(out, "-");
        return;
    }
    if ((at & FILE_ATTRIBUTE_DIRECTORY) || !(b = read_file(path, &len)))
        return;
    for (size_t i = 0; i < len; i++)
        h = (h ^ b[i]) * 1099511628211ULL;
    free(b);
    snprintf(out, CP_STATE, "%llx:%016llx", (unsigned long long)len, h);
}
/* the tool call ended: note how it left the files it recorded */
static void cp_call_done(void)
{
    wchar_t dir[MAX_PATH], f[MAX_PATH];
    SB s = {0};
    for (int i = 0; i < g_cp_nt; i++)
    {
        char st[CP_STATE];
        cp_state(g_cp_tpath[i], st);
        sb_printf(&s, "%s\t%s\n", g_cp_tbin[i], st);
    }
    g_cp_nt = 0;
    if (!s.p)
        return;
    cp_lock();
    cp_dir(g_cp_conv, dir);
    if (_snwprintf(f, MAX_PATH, L"%ls\\after.txt", dir) > 0)
    {
        HANDLE h;
        DWORD w;
        f[MAX_PATH - 1] = 0;
        h = CreateFileW(f, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h != INVALID_HANDLE_VALUE)
        {
            WriteFile(h, s.p, (DWORD)s.n, &w, NULL);
            CloseHandle(h);
        }
    }
    LeaveCriticalSection(&g_cp_cs);
    free(s.p);
}
/* call before changing `path` (absolute). No-op outside a tool call. */
static void cp_record(const wchar_t *path)
{
    wchar_t dir[MAX_PATH], bin[MAX_PATH], idx[MAX_PATH], base[MAX_PATH];
    static unsigned seq;
    int existed;
    size_t len = 0;
    unsigned char *b = NULL;
    char name[64], *up;
    SB line = {0};
    if (!g_cp_conv[0] || !g_cp_tcid[0])
        return;
    existed = GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES && !(GetFileAttributesW(path) & FILE_ATTRIBUTE_DIRECTORY);
    if (existed)
    {
        WIN32_FILE_ATTRIBUTE_DATA fa;
        if (GetFileAttributesExW(path, GetFileExInfoStandard, &fa) && (fa.nFileSizeHigh || fa.nFileSizeLow > CP_MAX_FILE))
            return;
        b = read_file(path, &len);
        if (!b)
            return;
    }
    cp_lock();
    _snwprintf(base, MAX_PATH, L"%ls\\checkpoints", dataDir);
    base[MAX_PATH - 1] = 0;
    CreateDirectoryW(base, NULL);
    cp_dir(g_cp_conv, dir);
    CreateDirectoryW(dir, NULL);
    snprintf(name, sizeof name, "%llx-%x.bin", (unsigned long long)time(NULL), ++seq);
    {
        wchar_t *wn = w_from(name);
        _snwprintf(bin, MAX_PATH, L"%ls\\%ls", dir, wn);
        bin[MAX_PATH - 1] = 0;
        free(wn);
    }
    if (existed && !write_file(bin, (const char *)b, len))
    {
        LeaveCriticalSection(&g_cp_cs);
        free(b);
        return;
    }
    up = u_from(path);
    sb_puts(&line, g_cp_tcid);
    sb_putc(&line, '\t');
    sb_puts(&line, name);
    sb_printf(&line, "\t%d\t", existed);
    sb_puts(&line, up);
    sb_putc(&line, '\n');
    free(up);
    _snwprintf(idx, MAX_PATH, L"%ls\\index.txt", dir);
    idx[MAX_PATH - 1] = 0;
    {
        HANDLE f = CreateFileW(idx, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        DWORD w;
        if (f != INVALID_HANDLE_VALUE)
        {
            if (WriteFile(f, line.p, (DWORD)line.n, &w, NULL))
                cp_touch(path, name);
            CloseHandle(f);
        }
    }
    LeaveCriticalSection(&g_cp_cs);
    free(line.p);
    free(b);
}
typedef struct
{
    char *tcid, *bin, *path;
    int existed;
} CpEnt;
static int cp_load(const char *conv_id, CpEnt **out, char **raw)
{
    wchar_t dir[MAX_PATH], idx[MAX_PATH];
    size_t len;
    int n = 0, cap = 0;
    CpEnt *e = NULL;
    char *b;
    *out = NULL;
    *raw = NULL;
    cp_dir(conv_id, dir);
    _snwprintf(idx, MAX_PATH, L"%ls\\index.txt", dir);
    idx[MAX_PATH - 1] = 0;
    b = (char *)read_file(idx, &len);
    if (!b)
        return 0;
    for (char *ln = b; ln && *ln;)
    {
        char *nl = strchr(ln, '\n'), *f[4];
        int k = 0;
        if (nl)
            *nl = 0;
        f[0] = ln;
        for (char *q = ln; *q && k < 3; q++)
            if (*q == '\t')
            {
                *q = 0;
                f[++k] = q + 1;
            }
        if (k == 3)
        {
            if (n == cap)
            {
                cap = cap ? cap * 2 : 16;
                e = (CpEnt *)realloc(e, (size_t)cap * sizeof(CpEnt));
            }
            e[n].tcid = f[0];
            e[n].bin = f[1];
            e[n].existed = atoi(f[2]);
            e[n].path = f[3];
            n++;
        }
        ln = nl ? nl + 1 : NULL;
    }
    *out = e;
    *raw = b;
    return n;
}
static int cp_in(const char *tcid, char **ids, int nids)
{
    for (int i = 0; i < nids; i++)
        if (!strcmp(ids[i], tcid))
            return 1;
    return 0;
}
/* ---------- what a restore would do, for the question before it ---------- */
enum
{
    CP_SAME = 0,    /* as the model left it (or already as it was before) */
    CP_CHANGED = 1, /* somebody else changed it after a change of the model */
    CP_UNKNOWN = 2  /* cannot be told: an entry without a recorded state, or an unreadable file */
};
typedef struct
{
    char *path; /* UTF-8, absolute */
    int state;
} CpFile;
static void cp_bin_path(const wchar_t *dir, const char *bin, wchar_t *out)
{
    wchar_t *wb = w_from(bin);
    _snwprintf(out, MAX_PATH, L"%ls\\%ls", dir, wb);
    out[MAX_PATH - 1] = 0;
    free(wb);
}
/* the recorded state after entry `bin`, "?" when there is none; txt = after.txt or NULL */
static void cp_after(const char *txt, const char *bin, char *out)
{
    size_t bl = strlen(bin);
    strcpy(out, "?");
    for (const char *p = txt; p && *p;)
    {
        const char *nl = strchr(p, '\n');
        if (!strncmp(p, bin, bl) && p[bl] == '\t')
        {
            size_t l = nl ? (size_t)(nl - p) - bl - 1 : strlen(p + bl + 1);
            if (l && l < CP_STATE)
            {
                memcpy(out, p + bl + 1, l);
                out[l] = 0;
            }
            return;
        }
        p = nl ? nl + 1 : NULL;
    }
}
/* the files these tool calls changed, in the order of their first change; returns their number, *out is freed with
   cp_files_free. foreign (may be NULL, one per index entry): 1 = the entry's backup holds somebody else's change,
   made between two changes of the model: that content exists nowhere else */
static int cp_files(const char *conv_id, CpEnt *e, int n, char **ids, int nids, CpFile **out, char *foreign)
{
    wchar_t dir[MAX_PATH], f[MAX_PATH];
    size_t al;
    char *after;
    int cnt = 0;
    CpFile *r = (CpFile *)calloc((size_t)n + 1, sizeof(CpFile));
    *out = r;
    if (!r)
        return 0;
    cp_dir(conv_id, dir);
    cp_bin_path(dir, "after.txt", f);
    after = (char *)read_file(f, &al);
    for (int i = 0; i < n; i++)
    {
        char first[CP_STATE], prev[CP_STATE], now[CP_STATE];
        int last = i, dup = 0, st = CP_SAME;
        wchar_t *wp;
        if (!cp_in(e[i].tcid, ids, nids))
            continue;
        for (int j = 0; j < i && !dup; j++)
            dup = cp_in(e[j].tcid, ids, nids) && !_stricmp(e[j].path, e[i].path);
        if (dup)
            continue;
        strcpy(first, "-");
        if (e[i].existed)
        {
            cp_bin_path(dir, e[i].bin, f);
            cp_state(f, first);
        }
        cp_after(after, e[i].bin, prev);
        for (int j = i + 1; j < n; j++)
        { /* the model's next change must have found the file as its last one left it */
            char before[CP_STATE] = "-";
            if (!cp_in(e[j].tcid, ids, nids) || _stricmp(e[j].path, e[i].path))
                continue;
            if (strcmp(e[j].tcid, e[last].tcid)) /* two steps of one call: only the call's end is recorded */
            {
                if (e[j].existed)
                {
                    cp_bin_path(dir, e[j].bin, f);
                    cp_state(f, before);
                }
                if (prev[0] == '?' || before[0] == '?')
                    st = st == CP_CHANGED ? st : CP_UNKNOWN;
                else if (strcmp(prev, before))
                    st = CP_CHANGED;
                if (foreign && e[j].existed && strcmp(prev, before))
                    foreign[j] = 1;
            }
            cp_after(after, e[j].bin, prev);
            last = j;
        }
        wp = w_from(e[i].path);
        cp_state(wp, now);
        free(wp);
        if (now[0] == '?' || (prev[0] == '?' && strcmp(now, first)))
            st = st == CP_CHANGED ? st : CP_UNKNOWN;
        else if (strcmp(now, prev) && strcmp(now, first))
            st = CP_CHANGED;
        r[cnt].path = xstrdup(e[i].path);
        r[cnt++].state = st;
    }
    free(after);
    return cnt;
}
static void cp_files_free(CpFile *f, int n)
{
    for (int i = 0; i < n; i++)
        free(f[i].path);
    free(f);
}
static int cp_plan(const char *conv_id, char **ids, int nids, CpFile **out)
{
    CpEnt *e;
    char *raw;
    int n = cp_load(conv_id, &e, &raw), cnt = cp_files(conv_id, e, n, ids, nids, out, NULL);
    free(e);
    free(raw);
    return cnt;
}
/* a new folder name for the versions a restore replaces: <chat>\before-restore-<time> */
#define CP_KEEP L"before-restore-"
static void cp_keep_dir(const char *conv_id, wchar_t *out)
{
    wchar_t dir[MAX_PATH];
    SYSTEMTIME t;
    GetLocalTime(&t);
    cp_dir(conv_id, dir);
    for (int k = 0; k < 100; k++)
    {
        wchar_t sfx[8] = L"";
        if (k)
            _snwprintf(sfx, 8, L"-%d", k + 1);
        _snwprintf(out, MAX_PATH, L"%ls\\" CP_KEEP L"%04d%02d%02d-%02d%02d%02d%ls", dir, t.wYear, t.wMonth, t.wDay,
                   t.wHour, t.wMinute, t.wSecond, sfx);
        out[MAX_PATH - 1] = 0;
        if (GetFileAttributesW(out) == INVALID_FILE_ATTRIBUTES)
            return;
    }
}
/* copies src into the keep folder as "<nr> <name of orig>" and notes it in its files.txt; 0 = could not */
static int cp_keep(const wchar_t *keep, int nr, const wchar_t *src, const char *orig, const char *what)
{
    wchar_t to[MAX_PATH], f[MAX_PATH], *wo = w_from(orig);
    const wchar_t *base = wcsrchr(wo, L'\\') ? wcsrchr(wo, L'\\') + 1 : wo, *ext = wcsrchr(base, L'.');
    int n, ok;
    HANDLE h;
    CreateDirectoryW(keep, NULL);
    n = _snwprintf(to, MAX_PATH, L"%ls\\%03d %ls", keep, nr, base);
    if (n < 0 || n >= MAX_PATH)
        n = _snwprintf(to, MAX_PATH, L"%ls\\%03d%ls", keep, nr, ext && wcslen(ext) < 12 ? ext : L"");
    ok = n > 0 && n < MAX_PATH && CopyFileW(src, to, TRUE);
    if (ok)
    {
        SetFileAttributesW(to, FILE_ATTRIBUTE_NORMAL); /* a read-only copy could not be deleted with the chat */
        n = _snwprintf(f, MAX_PATH, L"%ls\\files.txt", keep);
        h = n > 0 && n < MAX_PATH ? CreateFileW(f, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL)
                                  : INVALID_HANDLE_VALUE;
        if (h != INVALID_HANDLE_VALUE)
        {
            SB s = {0};
            DWORD w;
            sb_printf(&s, "%03d  %s  (%s)\r\n", nr, orig, what);
            WriteFile(h, s.p, (DWORD)s.n, &w, NULL);
            CloseHandle(h);
            free(s.p);
        }
    }
    free(wo);
    return ok;
}
/* Restores the files changed by these tool calls (newest change undone first, so every file ends at its oldest
   saved state) and drops their entries. Every version it replaces is copied into the folder `keep` first (cp_keep_dir;
   created when needed): the file as it is now, and somebody else's version saved between two changes of the model. A
   file whose copy cannot be made is left alone. Returns the number of restore steps that failed; *saved = copies made. */
static int cp_restore(const char *conv_id, char **ids, int nids, const wchar_t *keep_dir, int *done, int *saved)
{
    wchar_t dir[MAX_PATH], idx[MAX_PATH];
    CpEnt *e;
    CpFile *fl;
    char *raw;
    int n = cp_load(conv_id, &e, &raw), bad = 0, nf, nr = 0;
    SB keep = {0};
    char *ok = (char *)calloc((size_t)n + 1, 1);      /* restored: its backup and index entry can go */
    char *foreign = (char *)calloc((size_t)n + 1, 1); /* cp_files */
    char *skip = (char *)calloc((size_t)n + 1, 1);    /* the current version could not be copied: not touched */
    *done = *saved = 0;
    cp_dir(conv_id, dir);
    nf = cp_files(conv_id, e, n, ids, nids, &fl, foreign);
    if (!fl || !ok || !foreign || !skip)
    { /* out of memory: nothing is touched */
        free(ok);
        free(foreign);
        free(skip);
        cp_files_free(fl, nf);
        free(e);
        free(raw);
        return 1;
    }
    for (int k = 0; k < nf; k++)
    {
        wchar_t *wp = w_from(fl[k].path);
        char now[CP_STATE];
        int kept = 1;
        cp_state(wp, now);
        if (now[0] != '-')
        {
            kept = cp_keep(keep_dir, nr + 1, wp, fl[k].path, "before the restore");
            nr += kept;
        }
        for (int i = 0; i < n && kept; i++)
            if (foreign[i] && !_stricmp(e[i].path, fl[k].path))
            {
                wchar_t bin[MAX_PATH];
                cp_bin_path(dir, e[i].bin, bin);
                kept = cp_keep(keep_dir, nr + 1, bin, e[i].path, "found by a later change of the model");
                nr += kept;
            }
        for (int i = 0; i < n && !kept; i++)
            if (!_stricmp(e[i].path, fl[k].path))
                skip[i] = 1;
        free(wp);
    }
    *saved = nr;
    cp_files_free(fl, nf);
    for (int i = n - 1; i >= 0; i--)
    {
        wchar_t *wp, bin[MAX_PATH];
        if (!cp_in(e[i].tcid, ids, nids))
            continue;
        if (skip[i])
        {
            bad++;
            continue;
        }
        wp = w_from(e[i].path);
        cp_bin_path(dir, e[i].bin, bin);
        if (e[i].existed)
        {
            size_t len;
            unsigned char *d = read_file(bin, &len);
            wchar_t par[MAX_PATH];
            wcsncpy(par, wp, MAX_PATH - 1);
            par[MAX_PATH - 1] = 0;
            {
                wchar_t *sl = wcsrchr(par, L'\\');
                if (sl && sl > par + 2) /* a file in a drive root ("C:\\a.txt") has no folders to create */
                {
                    *sl = 0;
                    for (wchar_t *q = par + 3; *q; q++) /* create missing parents */
                        if (*q == L'\\')
                        {
                            *q = 0;
                            CreateDirectoryW(par, NULL);
                            *q = L'\\';
                        }
                    CreateDirectoryW(par, NULL);
                }
            }
            /* in place, as the tool wrote it: a temp + rename would replace a symlink by a plain file and change hard
               links / the file's ACL; an interrupted restore keeps its backup and entry (below) and can be run again */
            if (d && write_file(wp, (const char *)d, len))
                ok[i] = 1;
            else
                bad++;
            free(d);
        }
        else if (DeleteFileW(wp) || GetLastError() == ERROR_FILE_NOT_FOUND)
            ok[i] = 1;
        else
            bad++;
        if (ok[i])
        { /* a failed restore (file locked, folder read-only) keeps its backup and entry for another try */
            (*done)++;
            DeleteFileW(bin);
        }
        free(wp);
    }
    for (int i = 0; i < n; i++)
        if (!cp_in(e[i].tcid, ids, nids) || !ok[i])
            sb_printf(&keep, "%s\t%s\t%d\t%s\n", e[i].tcid, e[i].bin, e[i].existed, e[i].path);
    free(ok);
    free(foreign);
    free(skip);
    _snwprintf(idx, MAX_PATH, L"%ls\\index.txt", dir);
    idx[MAX_PATH - 1] = 0;
    if (keep.n)
        write_atomic(idx, keep.p, keep.n);
    else
    {
        DeleteFileW(idx);
        cp_bin_path(dir, "after.txt", idx);
        DeleteFileW(idx);
    }
    free(keep.p);
    free(e);
    free(raw);
    return bad;
}
/* deletes the files of a folder and the folder; sub: also its before-restore-* folders */
static void cp_rmdir(const wchar_t *dir, int sub)
{
    wchar_t pat[MAX_PATH], f[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int n = _snwprintf(pat, MAX_PATH, L"%ls\\*", dir);
    if (n < 0 || n >= MAX_PATH)
        return;
    h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE)
    {
        do
        {
            n = _snwprintf(f, MAX_PATH, L"%ls\\%ls", dir, fd.cFileName);
            if (n < 0 || n >= MAX_PATH)
                continue; /* a cut name would be another file */
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                DeleteFileW(f);
            else if (sub && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && !wcsncmp(fd.cFileName, CP_KEEP, wcslen(CP_KEEP)))
                cp_rmdir(f, 0);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(dir);
}
/* chat deleted: drop its checkpoints */
static void cp_delete_conv(const char *conv_id)
{
    wchar_t dir[MAX_PATH];
    cp_dir(conv_id, dir);
    cp_rmdir(dir, 1);
}

#endif /* LLAMAC_CHECKPOINT_H */
