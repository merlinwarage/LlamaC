/* checkpoint.h - File checkpoints tied to the chat tree.
   Before a write tool changes a file, its previous content (or the fact that it did not exist) is saved under
   data\checkpoints\<chat id>\, keyed by the tool call id. Editing an earlier message (going back in the chat)
   can then restore every file the abandoned part of the conversation changed; the "files changed" window
   (filesview.h) shows them all and undoes single files. */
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
   file of its own, so an older llamac still reads index.txt; an entry without a line (made by an older version) is "unknown".
   "=<bin>\t<bin of the call's first entry>\n": which entries one call made; two files (a move) are undone together.
   "<<bin>\t<state>\n": the state of the backup itself, so the list of changed files need not read every backup (the
   first read of a new file takes ~7 ms here, virus scan: 7 s for 1000 changes, measured). */
#define CP_STATE 48
static wchar_t g_cp_tpath[4][MAX_PATH]; /* files the running call recorded (tool runner thread only) */
static char g_cp_tbin[4][64], g_cp_tstate[4][CP_STATE];
static int g_cp_nt;
static void cp_touch(const wchar_t *path, const char *bin, const char *before)
{
    if (g_cp_nt >= 4) /* no tool changes more than 2 files: the rest would be "unknown" */
        return;
    wcsncpy(g_cp_tpath[g_cp_nt], path, MAX_PATH - 1);
    g_cp_tpath[g_cp_nt][MAX_PATH - 1] = 0;
    snprintf(g_cp_tstate[g_cp_nt], CP_STATE, "%s", before);
    snprintf(g_cp_tbin[g_cp_nt++], 64, "%s", bin);
}
static void cp_hash(const unsigned char *b, size_t len, char *out)
{
    unsigned long long h = 14695981039346656037ULL;
    for (size_t i = 0; i < len; i++)
        h = (h ^ b[i]) * 1099511628211ULL;
    snprintf(out, CP_STATE, "%llx:%016llx", (unsigned long long)len, h);
}
/* "-" = no such file, "<size>:<FNV-1a 64>" = its content, "?" = cannot be told (locked, a folder, over 100 MB) */
static void cp_state(const wchar_t *path, char *out)
{
    DWORD at = GetFileAttributesW(path);
    size_t len = 0;
    unsigned char *b;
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
    cp_hash(b, len, out);
    free(b);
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
        sb_printf(&s, "=%s\t%s\n", g_cp_tbin[i], g_cp_tbin[0]);
        sb_printf(&s, "<%s\t%s\n", g_cp_tbin[i], g_cp_tstate[i]);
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
    char name[64], before[CP_STATE] = "-", *up;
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
        cp_hash(b, len, before);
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
                cp_touch(path, name, before);
            CloseHandle(f);
        }
    }
    LeaveCriticalSection(&g_cp_cs);
    free(line.p);
    free(b);
}
/* The chats whose checkpoints are looked at together, oldest first: one chat, or the sessions of a LlamaC Loop task
   (filesview.h), which are one long chat to the user */
typedef struct
{
    const char **id;
    int n;
} CpSet;
typedef struct
{
    char *tcid, *bin, *path;
    int existed;
    int chat; /* in the CpSet */
    const char *before, *after, *call; /* from after.txt, NULL = not recorded: the backup's state, the file's state after
                                          the change, the first entry of the same call */
} CpEnt;
typedef struct
{
    CpEnt *e; /* in the order the changes were made */
    int n;
    char **raw; /* the texts e points into, 2 per chat */
    int nraw;
} CpIdx;
static void cp_bin_path(const wchar_t *dir, const char *bin, wchar_t *out)
{
    wchar_t *wb = w_from(bin);
    _snwprintf(out, MAX_PATH, L"%ls\\%ls", dir, wb);
    out[MAX_PATH - 1] = 0;
    free(wb);
}
static void cp_chat_file(const CpSet *cs, int chat, const char *name, wchar_t *out)
{
    wchar_t dir[MAX_PATH];
    cp_dir(cs->id[chat], dir);
    cp_bin_path(dir, name, out);
}
static void cp_idx_free(CpIdx *x)
{
    for (int i = 0; i < x->nraw; i++)
        free(x->raw[i]);
    free(x->raw);
    free(x->e);
    memset(x, 0, sizeof *x);
}
/* after.txt into the entries e[0..n) of its chat. Its lines are in their order, so each one is found at once */
static void cp_after(char *t, CpEnt *e, int n)
{
    int at = 0;
    for (char *nl; t && *t && n; t = nl)
    {
        char *bin = t + (*t == '=' || *t == '<'), *v = strchr(t, '\t');
        const char **to;
        int k = 0;
        if ((nl = strchr(t, '\n')) != NULL)
            *nl++ = 0;
        if (!v || (nl && v >= nl))
            continue;
        *v++ = 0;
        while (k < n && strcmp(e[(at + k) % n].bin, bin))
            k++;
        if (k == n)
            continue; /* undone meanwhile */
        at = (at + k) % n;
        to = *t == '=' ? &e[at].call : *t == '<' ? &e[at].before : &e[at].after;
        if (!*to && *v && strcmp(v, "?") && strlen(v) < CP_STATE)
            *to = v;
    }
}
/* reads the indexes; returns the number of entries. Free with cp_idx_free */
static int cp_load(const CpSet *cs, CpIdx *x)
{
    int cap = 0, m = 0, *pos, *end;
    CpEnt *e = NULL, *o;
    memset(x, 0, sizeof *x);
    x->raw = (char **)calloc((size_t)cs->n * 2 + 1, sizeof(char *));
    pos = (int *)calloc((size_t)cs->n * 2 + 1, sizeof(int));
    if (!x->raw || !pos)
    {
        free(pos);
        cp_idx_free(x);
        return 0;
    }
    end = pos + cs->n;
    x->nraw = cs->n * 2;
    for (int c = 0; c < cs->n; c++)
    {
        wchar_t f[MAX_PATH];
        size_t len;
        char *b;
        pos[c] = m;
        cp_chat_file(cs, c, "index.txt", f);
        b = x->raw[c * 2] = (char *)read_file(f, &len);
        if (b)
        {
            cp_chat_file(cs, c, "after.txt", f);
            x->raw[c * 2 + 1] = (char *)read_file(f, &len);
        }
        for (char *ln = b; ln && *ln;)
        {
            char *nl = strchr(ln, '\n'), *f4[4];
            int k = 0;
            if (nl)
                *nl = 0;
            f4[0] = ln;
            for (char *q = ln; *q && k < 3; q++)
                if (*q == '\t')
                {
                    *q = 0;
                    f4[++k] = q + 1;
                }
            if (k == 3)
            {
                if (m == cap)
                {
                    cap = cap ? cap * 2 : 16;
                    e = (CpEnt *)realloc(e, (size_t)cap * sizeof(CpEnt));
                }
                e[m].tcid = f4[0];
                e[m].bin = f4[1];
                e[m].existed = atoi(f4[2]);
                e[m].path = f4[3];
                e[m].chat = c;
                e[m].before = e[m].after = e[m].call = NULL;
                m++;
            }
            ln = nl ? nl + 1 : NULL;
        }
        end[c] = m;
        cp_after(x->raw[c * 2 + 1], e + pos[c], m - pos[c]);
    }
    if (cs->n > 1 && m > 1 && (o = (CpEnt *)malloc((size_t)m * sizeof(CpEnt))) != NULL)
    { /* merged by time (the start of a backup's name): the user can go on in an earlier session. Each chat's own order
         stays as it is */
        for (int k = 0; k < m; k++)
        {
            int best = -1;
            unsigned long long bt = 0;
            for (int c = 0; c < cs->n; c++)
                if (pos[c] < end[c])
                {
                    unsigned long long tm = strtoull(e[pos[c]].bin, NULL, 16);
                    if (best < 0 || tm < bt)
                    {
                        best = c;
                        bt = tm;
                    }
                }
            o[k] = e[pos[best]++];
        }
        free(e);
        e = o;
    }
    free(pos);
    x->e = e;
    x->n = m;
    return m;
}
/* which entries are meant: those of these tool calls, or (by_path) every entry of these files in the set. Paths, not
   ids, for single files: some servers use the same call ids ("0", "1") in every reply; for them `since` (seconds,
   0 = any time) leaves out older calls */
typedef struct
{
    char **v;
    int n, by_path;
    long long since;
} CpPick;
static int cp_want(const CpEnt *e, const CpPick *pk) /* pk NULL: all */
{
    if (!pk)
        return 1;
    if (pk->since && (long long)strtoull(e->bin, NULL, 16) < pk->since) /* a backup's name starts with its time */
        return 0;
    for (int i = 0; i < pk->n; i++)
        if (pk->by_path ? !_stricmp(pk->v[i], e->path) : !strcmp(pk->v[i], e->tcid))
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
    wchar_t bin[MAX_PATH]; /* the backup of its content before the first of these changes */
    int existed;  /* it was there then */
    int asis;     /* it is now as it was then: nothing to undo */
    int link;     /* cp_all: files with the same number are undone together */
} CpFile;
/* the state of an entry's backup: recorded, else (made by an older version) read from it */
static void cp_before(const CpSet *cs, const CpEnt *e, char *out)
{
    wchar_t f[MAX_PATH];
    if (!e->existed)
        strcpy(out, "-");
    else if (e->before)
        strcpy(out, e->before);
    else
    {
        cp_chat_file(cs, e->chat, e->bin, f);
        cp_state(f, out);
        if (out[0] == '-') /* the backup is gone, not the file */
            strcpy(out, "?");
    }
}
/* were both entries recorded by one call? By the "=" lines: a server may use the same id for every call. Entries
   without them (an older version): by the id */
static int cp_same_call(const CpEnt *a, const CpEnt *b)
{
    if (a->chat != b->chat || strcmp(a->tcid, b->tcid))
        return 0;
    return !a->call || !b->call || !strcmp(a->call, b->call);
}
/* the files these tool calls changed, in the order of their first change; returns their number, *out is freed with
   cp_files_free. foreign (may be NULL, one per index entry): 1 = the entry's backup holds somebody else's change,
   made between two changes of the model: that content exists nowhere else */
static int cp_files(const CpSet *cs, const CpEnt *e, int n, const CpPick *pk, CpFile **out, char *foreign)
{
    wchar_t f[MAX_PATH];
    int cnt = 0;
    CpFile *r = (CpFile *)calloc((size_t)n + 1, sizeof(CpFile));
    *out = r;
    if (!r)
        return 0;
    for (int i = 0; i < n; i++)
    {
        char first[CP_STATE], now[CP_STATE];
        const char *prev = e[i].after ? e[i].after : "?";
        int last = i, dup = 0, st = CP_SAME;
        wchar_t *wp;
        if (!cp_want(&e[i], pk))
            continue;
        for (int j = 0; j < i && !dup; j++)
            dup = !_stricmp(e[j].path, e[i].path) && cp_want(&e[j], pk);
        if (dup)
            continue;
        cp_before(cs, &e[i], first);
        for (int j = i + 1; j < n; j++)
        { /* the model's next change must have found the file as its last one left it */
            char before[CP_STATE];
            if (_stricmp(e[j].path, e[i].path) || !cp_want(&e[j], pk))
                continue;
            if (!cp_same_call(&e[j], &e[last])) /* two steps of one call: only the call's end is recorded */
            {
                cp_before(cs, &e[j], before);
                if (prev[0] == '?' || before[0] == '?')
                    st = st == CP_CHANGED ? st : CP_UNKNOWN;
                else if (strcmp(prev, before))
                    st = CP_CHANGED;
                if (foreign && e[j].existed && strcmp(prev, before))
                { /* a backup that is gone cannot be copied, and must not block the restore */
                    cp_chat_file(cs, e[j].chat, e[j].bin, f);
                    foreign[j] = GetFileAttributesW(f) != INVALID_FILE_ATTRIBUTES;
                }
            }
            prev = e[j].after ? e[j].after : "?";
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
        cp_chat_file(cs, e[i].chat, e[i].bin, r[cnt].bin);
        r[cnt].existed = e[i].existed;
        r[cnt].asis = now[0] != '?' && !strcmp(now, first);
        r[cnt].link = cnt;
        r[cnt++].state = st;
    }
    return cnt;
}
static void cp_files_free(CpFile *f, int n)
{
    for (int i = 0; i < n; i++)
        free(f[i].path);
    free(f);
}
static int cp_plan(const CpSet *cs, const CpPick *pk, CpFile **out)
{
    CpIdx x;
    int n = cp_load(cs, &x), cnt = cp_files(cs, x.e, n, pk, out, NULL);
    cp_idx_free(&x);
    return cnt;
}
/* did one tool call record both entries (b right after a in their chat)? Entries made before the "=" lines existed: the
   same call id, backups made one after the other at the same time */
static int cp_linked(const CpEnt *a, const CpEnt *b)
{
    unsigned long long ta, tb;
    unsigned sa, sb;
    if (a->chat != b->chat || strcmp(a->tcid, b->tcid) || !_stricmp(a->path, b->path))
        return 0;
    if (b->call)
        return !strcmp(b->call, a->bin);
    return sscanf(a->bin, "%llx-%x", &ta, &sa) == 2 && sscanf(b->bin, "%llx-%x", &tb, &sb) == 2 && sb == sa + 1 && tb >= ta && tb - ta <= 2;
}
/* every file the tools changed in these chats, in the order of their first change, with link set: undoing only one side
   of a move would lose the text or leave it in both files. Freed with cp_files_free. */
static int cp_all(const CpSet *cs, CpFile **out)
{
    CpIdx x;
    int n = cp_load(cs, &x), cnt = cp_files(cs, x.e, n, NULL, out, NULL);
    for (int i = 1; i < n && cnt > 1; i++)
    {
        int j = i - 1, a = -1, b = -1, lo, hi;
        while (j >= 0 && x.e[j].chat != x.e[i].chat)
            j--; /* the entry before it in the same chat */
        if (j < 0 || !cp_linked(&x.e[j], &x.e[i]))
            continue;
        for (int k = 0; k < cnt; k++)
        {
            if (!_stricmp((*out)[k].path, x.e[j].path))
                a = (*out)[k].link;
            if (!_stricmp((*out)[k].path, x.e[i].path))
                b = (*out)[k].link;
        }
        lo = a < b ? a : b;
        hi = a < b ? b : a;
        for (int k = 0; k < cnt && lo >= 0; k++)
            if ((*out)[k].link == hi)
                (*out)[k].link = lo;
    }
    cp_idx_free(&x);
    return cnt;
}
/* how many files that is; reads only the indexes, never the files themselves */
static int cp_count(const CpSet *cs)
{
    CpIdx x;
    int n = cp_load(cs, &x), cnt = 0;
    for (int i = 0; i < n; i++)
    {
        int j = 0;
        while (j < i && _stricmp(x.e[j].path, x.e[i].path))
            j++;
        cnt += j == i;
    }
    cp_idx_free(&x);
    return cnt;
}
/* changes whenever a tool call recorded a change or ended (size and time of both files), or a chat with checkpoints comes
   or goes; 0 = none has an index */
static unsigned long long cp_stamp(const CpSet *cs)
{
    static const char *const nm[] = {"index.txt", "after.txt"};
    unsigned long long h = 0;
    for (int c = 0; c < cs->n; c++)
        for (int k = 0; k < 2; k++)
        {
            wchar_t f[MAX_PATH];
            WIN32_FILE_ATTRIBUTE_DATA fa;
            cp_chat_file(cs, c, nm[k], f);
            if (!GetFileAttributesExW(f, GetFileExInfoStandard, &fa))
                break; /* no index: nothing recorded */
            if (!h)
                h = 14695981039346656037ULL;
            for (const char *q = cs->id[c]; *q; q++)
                h = (h ^ (unsigned char)*q) * 1099511628211ULL;
            h = (h ^ fa.ftLastWriteTime.dwLowDateTime) * 1099511628211ULL;
            h = (h ^ fa.ftLastWriteTime.dwHighDateTime) * 1099511628211ULL;
            h = (h ^ fa.nFileSizeLow) * 1099511628211ULL;
        }
    return h;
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
    if (!CreateDirectoryW(keep, NULL) && GetLastError() == ERROR_PATH_NOT_FOUND)
    { /* a session of a task that changed nothing itself has no checkpoint folder yet */
        wcscpy(to, keep);
        if (wcsrchr(to, L'\\'))
            *wcsrchr(to, L'\\') = 0;
        CreateDirectoryW(to, NULL);
        CreateDirectoryW(keep, NULL);
    }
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
/* Restores the files of these entries, each to its oldest saved state in one step (the versions between are not written:
   a failure there left a file at one of them), and drops the entries. Every version it replaces is copied into the folder `keep` first (cp_keep_dir;
   created when needed): the file as it is now, and somebody else's version saved between two changes of the model. A
   file whose copy cannot be made is left alone. Returns the number of entries not restored; *saved = copies made. */
static int cp_restore(const CpSet *cs, const CpPick *pk, const wchar_t *keep_dir, int *done, int *saved)
{
    CpIdx x;
    CpEnt *e;
    CpFile *fl;
    int n = cp_load(cs, &x), bad = 0, nf, nr = 0;
    char *ok = (char *)calloc((size_t)n + 1, 1);      /* restored: its backup and index entry can go */
    char *foreign = (char *)calloc((size_t)n + 1, 1); /* cp_files */
    char *skip = (char *)calloc((size_t)n + 1, 1);    /* the current version could not be copied: not touched */
    *done = *saved = 0;
    e = x.e;
    nf = cp_files(cs, e, n, pk, &fl, foreign);
    if (!fl || !ok || !foreign || !skip)
    { /* out of memory: nothing is touched */
        free(ok);
        free(foreign);
        free(skip);
        cp_files_free(fl, nf);
        cp_idx_free(&x);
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
                cp_chat_file(cs, e[i].chat, e[i].bin, bin);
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
        int older = 0, good = 0;
        if (!cp_want(&e[i], pk))
            continue;
        if (skip[i])
        {
            bad++;
            continue;
        }
        for (int j = 0; j < i && !older; j++)
            older = !_stricmp(e[j].path, e[i].path) && cp_want(&e[j], pk);
        if (older)
            continue; /* its oldest entry does it */
        wp = w_from(e[i].path);
        cp_chat_file(cs, e[i].chat, e[i].bin, bin);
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
            good = d && write_file(wp, (const char *)d, len);
            free(d);
        }
        else
            good = DeleteFileW(wp) || GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND;
        for (int j = i; j < n; j++)
        { /* all changes of this file. A failed restore (file locked, folder read-only) keeps its backups and entries for
             another try */
            if (_stricmp(e[j].path, e[i].path) || !cp_want(&e[j], pk))
                continue;
            if (!good)
            {
                bad++;
                continue;
            }
            ok[j] = 1;
            (*done)++;
            cp_chat_file(cs, e[j].chat, e[j].bin, bin);
            DeleteFileW(bin);
        }
        free(wp);
    }
    for (int c = 0; c < cs->n; c++)
    { /* each chat's index without its restored entries; an index nothing was restored from is not written */
        SB keep = {0};
        wchar_t idx[MAX_PATH];
        int used = 0;
        for (int i = 0; i < n; i++)
            if (e[i].chat != c)
                continue;
            else if (ok[i])
                used = 1;
            else
                sb_printf(&keep, "%s\t%s\t%d\t%s\n", e[i].tcid, e[i].bin, e[i].existed, e[i].path);
        if (used)
        {
            cp_chat_file(cs, c, "index.txt", idx);
            if (keep.n)
                write_atomic(idx, keep.p, keep.n);
            else
            {
                DeleteFileW(idx);
                cp_chat_file(cs, c, "after.txt", idx);
                DeleteFileW(idx);
            }
        }
        free(keep.p);
    }
    free(ok);
    free(foreign);
    free(skip);
    cp_idx_free(&x);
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
