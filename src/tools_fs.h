/* tools_fs.h - File tools limited to one root folder: list, read, search, grep, glob, write, edit, move, delete, mkdir;
   plus the optional run_command shell tool (NOT sandboxed, always asks unless auto-approve is on) */
#ifndef LLAMAC_TOOLS_FS_H
#define LLAMAC_TOOLS_FS_H

static char *fs_err(const char *m)
{
    SB s = {0};
    sb_puts(&s, "Error: ");
    sb_puts(&s, m);
    return s.p;
}

static int fs_final(const wchar_t *p, wchar_t *out, DWORD cap)
{
    HANDLE h = CreateFileW(p, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    DWORD n = GetFinalPathNameByHandleW(h, out, cap, VOLUME_NAME_DOS);
    CloseHandle(h);
    if (!n || n >= cap)
        return 0;
    if (!wcsncmp(out, L"\\\\?\\UNC\\", 8))
    {
        wmemmove(out + 2, out + 8, wcslen(out + 8) + 1);
        out[0] = out[1] = L'\\';
    }
    else if (!wcsncmp(out, L"\\\\?\\", 4))
        wmemmove(out, out + 4, wcslen(out + 4) + 1);
    return 1;
}

static int fs_inside(const wchar_t *root, const wchar_t *p)
{
    size_t rl = wcslen(root);
    if (_wcsnicmp(root, p, rl) != 0)
        return 0;
    return p[rl] == 0 || p[rl] == L'\\' || (rl && root[rl - 1] == L'\\');
}

static void fs_trim(wchar_t *p)
{
    while (wcslen(p) > 3 && p[wcslen(p) - 1] == L'\\')
        p[wcslen(p) - 1] = 0;
}

/* a relative root (e.g. ".\") is taken from the exe folder, like the Browse button and the KV folder do; the process's
   current folder depends on how llamac was started (shortcut, autostart, command line) */
static int fs_root(wchar_t *rfull, wchar_t *rfinal)
{
    wchar_t *w = w_from(G.fsroot), base[MAX_PATH], tmp[MAX_PATH * 2];
    DWORD n;
    if (PathIsRelativeW(w) && w[0] != L'\\')
    {
        GetModuleFileNameW(NULL, base, MAX_PATH);
        if (wcsrchr(base, L'\\'))
            *wcsrchr(base, L'\\') = 0;
        _snwprintf(tmp, MAX_PATH * 2, L"%ls\\%ls", base, w);
    }
    else
        _snwprintf(tmp, MAX_PATH * 2, L"%ls", w);
    tmp[MAX_PATH * 2 - 1] = 0;
    free(w);
    n = GetFullPathNameW(tmp, MAX_PATH, rfull, NULL);
    if (!n || n >= MAX_PATH)
        return 0;
    fs_trim(rfull);
    if (!rfinal)
        return 1; /* only the full path wanted (fs_rel): no open of the root per file */
    if (!fs_final(rfull, rfinal, MAX_PATH))
        return 0;
    fs_trim(rfinal);
    return 1;
}

/* "outside the root" error that names the root, so the model can correct the path at once. Per thread: read-only
   tools run in parallel. */
static const char *fs_outside(const wchar_t *root, const char *what)
{
    static __declspec(thread) char buf[MAX_PATH * 3 + 300];
    char *r = u_from(root);
    snprintf(buf, sizeof buf, "%s %s. Only files inside it can be read or written: use a path relative to it (e.g. notes.txt or docs\\plan.md). "
                              "If the user wants a place outside it, tell them it is not reachable.",
             what, r);
    free(r);
    return buf;
}
static const char *fs_resolve(const char *rel, wchar_t *out)
{
    wchar_t rfull[MAX_PATH], rfinal[MAX_PATH], joined[MAX_PATH * 2], full[MAX_PATH], tmp[MAX_PATH], fin[MAX_PATH];
    if (!G.fsroot[0])
        return "the file tools root folder is not set (the user chooses it with the folder button in the main window)";
    if (!fs_root(rfull, rfinal))
        return "the configured root folder does not exist";
    wchar_t *wp = w_from(rel && *rel ? rel : ".");
    int jn = PathIsRelativeW(wp) ? _snwprintf(joined, MAX_PATH * 2, L"%ls\\%ls", rfull, wp) : _snwprintf(joined, MAX_PATH * 2, L"%ls", wp);
    joined[MAX_PATH * 2 - 1] = 0;
    free(wp);
    if (jn < 0 || jn >= MAX_PATH * 2)
        return "invalid or too long path"; /* cut, it could name another (shorter) path after ".." are resolved */
    DWORD n = GetFullPathNameW(joined, MAX_PATH, full, NULL);
    if (!n || n >= MAX_PATH)
        return "invalid or too long path";
    if (!fs_inside(rfull, full))
        return fs_outside(rfull, "path is outside the root folder");
    wcscpy(tmp, full);
    for (;;)
    {
        if (fs_final(tmp, fin, MAX_PATH))
            break;
        {   /* a link whose target does not exist: creating the path would create the target, maybe outside */
            DWORD at = GetFileAttributesW(tmp); /* does not follow links */
            if (at != INVALID_FILE_ATTRIBUTES && (at & FILE_ATTRIBUTE_REPARSE_POINT))
                return "path goes through a link whose target does not exist";
        }
        size_t L = wcslen(tmp);
        wchar_t *sl = wcsrchr(tmp, L'\\');
        if (L <= 3 || !sl)
            return "path is not accessible";
        if (sl - tmp <= 2)
            tmp[3] = 0;
        else
            *sl = 0;
    }
    fs_trim(fin);
    if (!fs_inside(rfinal, fin))
        return fs_outside(rfull, "path resolves (through a link) outside the root folder");
    wcscpy(out, full);
    return NULL;
}

/* the system-message note on where the file tools work; NULL when no file tool is sent */
static char *fs_env_text(void)
{
    wchar_t rfull[MAX_PATH], rfinal[MAX_PATH];
    int any = 0, shell = 0, edit = 0, write = 0, search = 0, plan = 0, ask = 0, agent = 0;
    char *r;
    SB o = {0};
    if (!G.tools_on || !G.fsroot[0] || !fs_root(rfull, rfinal))
        return NULL;
    tl_enter();
    for (int i = 0; i < g_ntools; i++)
        if (g_tools[i].kind == 0 && tool_in_set(&g_tools[i]))
        {
            const char *n = g_tools[i].rname;
            if (!strcmp(n, "read_file") || !strcmp(n, "write_file") || !strcmp(n, "list_directory") || !strcmp(n, "edit_file"))
                any = 1;
            if (!strcmp(n, "run_command"))
                any = shell = 1;
            if (!strcmp(n, "edit_file"))
                edit = 1;
            if (!strcmp(n, "write_file") || !strcmp(n, "edit_file") || !strcmp(n, "copy_lines"))
                write = 1;
            if (!strcmp(n, "grep") || !strcmp(n, "glob") || !strcmp(n, "find_symbol"))
                search = 1;
            if (!strcmp(n, "update_plan"))
                plan = 1;
            if (!strcmp(n, "ask_user"))
                ask = 1;
            if (!strcmp(n, "agent"))
                agent = 1;
        }
    tl_leave();
    if (!any)
        return NULL;
    r = u_from(rfull);
    sb_puts(&o, ENV_ROOT_HEAD);
    sb_puts(&o, r);
    sb_puts(&o, ENV_REL_A);
    sb_puts(&o, r);
    sb_puts(&o, ENV_REL_B);
    sb_puts(&o, ENV_SAVE);
    sb_puts(&o, ENV_OTHER);
    if (shell)
        sb_puts(&o, ENV_SHELL);
    if (G.workrules)
    { /* how to work: the method coding harnesses give their models (setting workrules). Only lines for tools in the
         request; nothing that changes per request (the text is part of the cached prefix). */
        sb_puts(&o, WORK_HEAD);
        sb_puts(&o, search ? WORK_SEARCH : ".\n");
        sb_puts(&o, WORK_SEEN);
        if (write)
            sb_puts(&o, WORK_FOCUS);
        if (edit)
            sb_puts(&o, WORK_EDIT);
        if (write && shell)
            sb_puts(&o, WORK_CHECK);
        if (shell)
            sb_puts(&o, WORK_CMD);
        if (write && G.verify[0])
        {
            sb_puts(&o, WORK_VERIFY_A);
            sb_puts(&o, G.verify);
            sb_puts(&o, WORK_VERIFY_B);
        }
        if (plan)
            sb_puts(&o, WORK_PLAN);
        if (agent)
        {
            sb_puts(&o, WORK_AGENT_A);
            if (shell)
                sb_puts(&o, WORK_AGENT_B);
            sb_puts(&o, WORK_AGENT_C);
        }
        sb_puts(&o, ask ? WORK_GO_ASK
                        : WORK_GO);
        sb_puts(&o, WORK_REPORT);
    }
    free(r);
    return o.p;
}
static char *fs_rel(const wchar_t *full)
{
    wchar_t rfull[MAX_PATH];
    const wchar_t *p = full;
    if (fs_root(rfull, NULL) && fs_inside(rfull, full))
    {
        p = full + wcslen(rfull);
        while (*p == L'\\')
            p++;
    }
    if (!*p)
        return xstrdup(".");
    return u_from(p);
}

static void fs_mkdirs(wchar_t *d)
{
    if (wcslen(d) <= 3)
        return; /* "C:" or "C:\\": the drive itself (the loop would start past the end) */
    for (wchar_t *p = d + 3; *p; p++)
        if (*p == L'\\')
        {
            *p = 0;
            CreateDirectoryW(d, NULL);
            *p = L'\\';
        }
    CreateDirectoryW(d, NULL);
}

static int fs_isdir(const wchar_t *p)
{
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}
static int fs_isfile(const wchar_t *p)
{
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
/* binary = a NUL in the first 8 KB (enough to tell text from binary for reading and searching) */
static int fs_binary(const unsigned char *b, size_t len)
{
    for (size_t i = 0; i < len && i < 8192; i++)
        if (!b[i])
            return 1;
    return 0;
}
/* a source file the outline and the scope labels understand (by extension); *py = Python rules */
static int fs_code_ext(const wchar_t *fn, int *py)
{
    static const wchar_t *const X[] = {L"c", L"h", L"cc", L"cpp", L"cxx", L"hpp", L"hh", L"hxx", L"inl", L"cs", L"java",
                                       L"js", L"jsx", L"mjs", L"cjs", L"ts", L"tsx", L"mts", L"cts", L"go", L"rs", L"php",
                                       L"kt", L"kts", L"swift", L"scala", L"m", L"mm", L"rb", L"lua", L"dart", NULL};
    const wchar_t *d = wcsrchr(fn, L'.');
    *py = d && !wcschr(d, L'\\') && (!_wcsicmp(d, L".py") || !_wcsicmp(d, L".pyw") || !_wcsicmp(d, L".pyi"));
    if (!d || *py || wcschr(d, L'\\'))
        return *py;
    for (int i = 0; X[i]; i++)
        if (!_wcsicmp(d + 1, X[i]))
            return 1;
    return 0;
}
#define FS_SCOPE_MAX (4u * 1024 * 1024) /* no labels for bigger files (~10 ms per MB, on every page or edit) */
/* scope labels for the text of file fn (textops.h tx_scope_build); 0 and an empty S for other files.
   R: compiled patterns to use (a grep over many files), or NULL to compile them for this call */
static int fs_scope_rx(TxOutRx *R, const wchar_t *fn, const char *t, size_t n, TxScope *S)
{
    TxOutRx own;
    int py, k = 0;
    S->e = NULL;
    S->n = 0;
    if (n > FS_SCOPE_MAX || !fs_code_ext(fn, &py) || (!R && !tx_out_init(R = &own)))
        return 0;
    k = tx_scope_build(R, t, n, py, S);
    if (R == &own)
        tx_out_free(&own);
    return k;
}
static int fs_scope(const wchar_t *fn, const char *t, size_t n, TxScope *S) { return fs_scope_rx(NULL, fn, t, n, S); }
/* " (in Scope.name)" for line ln of S, or "" */
static void fs_scope_note(const TxScope *S, int ln, char *buf, size_t cap)
{
    char lb[200];
    buf[0] = 0;
    if (tx_scope_of(S, ln, lb, sizeof lb))
        snprintf(buf, cap, " (in %s)", lb);
}
/* a NUL anywhere (memchr runs at memory speed). The tools that write or compare use this: they treat the text as a
   C string, and a NUL after the first 8 KB made edit_file / multi_edit write the file back cut at it. */
static int fs_has_nul(const unsigned char *b, size_t len)
{
    return len && memchr(b, 0, len) != NULL;
}

static char *fs_list(J *a)
{
    wchar_t p[MAX_PATH], pat[MAX_PATH + 4];
    const char *e = fs_resolve(j_str(j_get(a, "path")), p);
    if (e)
        return fs_err(e);
    if (!fs_isdir(p))
        return fs_err("not a directory");
    _snwprintf(pat, MAX_PATH + 4, L"%ls\\*", p);
    pat[MAX_PATH + 3] = 0;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat, &fd);
    SB s = {0};
    int cnt = 0;
    if (h != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L".."))
                continue;
            if (cnt++ >= 500)
            {
                sb_puts(&s, "... (more entries not shown)\n");
                break;
            }
            char *n = u_from(fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            {
                sb_puts(&s, "[dir] ");
                sb_puts(&s, n);
                sb_putc(&s, '\n');
            }
            else
            {
                char sz[48];
                snprintf(sz, sizeof sz, " (%llu bytes)\n", ((unsigned long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow);
                sb_puts(&s, "[file] ");
                sb_puts(&s, n);
                sb_puts(&s, sz);
            }
            free(n);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (!cnt)
        sb_puts(&s, "(empty directory)");
    return s.p ? s.p : xstrdup("");
}

#define FS_READ_PAGE 400 /* lines returned when read_file gets no limit */
static char *fs_read(J *a)
{
    wchar_t p[MAX_PATH];
    const char *e = fs_resolve(j_str(j_get(a, "path")), p);
    if (e)
        return fs_err(e);
    if (!fs_isfile(p))
        return fs_err("not a file");
    size_t len;
    unsigned char *b = read_file(p, &len);
    if (!b)
        return fs_err("cannot read the file (or it is larger than 100 MB)");
    if (doc_kind(j_str(j_get(a, "path"))))
    { /* PDF / DOCX / XLSX: their text, then offset/limit as for any text file */
        char derr[300], *dt = doc_text(j_str(j_get(a, "path")), b, len, derr, sizeof derr);
        free(b);
        if (!dt)
            return fs_err(derr);
        b = (unsigned char *)dt;
        len = strlen(dt);
    }
    else if (fs_binary(b, len))
    {
        free(b);
        return fs_err("binary files are not supported (PDF, DOCX and XLSX are read as text)");
    }
    else
        for (unsigned char *z = b; (z = (unsigned char *)memchr(z, 0, len - (size_t)(z - b))) != NULL; z++)
            *z = '?'; /* a stray NUL in a text file (logs): the rest of the file stays readable */
    char *t = (char *)b;
    if (len >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF)
        t += 3;
    int off = (int)j_num(j_get(a, "offset"), 1), lim = (int)j_num(j_get(a, "limit"), 0), total = 1, paged = 0, lcap = 0;
    const char *st = t, *en;
    for (const char *q = t; *q; q++)
        total += *q == '\n';
    if (*t && t[strlen(t) - 1] == '\n')
        total--; /* the break ends the last line, it does not start another: "of 11" for 10 lines, offset 11 gave "(empty file)" */
    if (off > total)
    { /* an empty result made a model retry offsets past the end again and again (LlamaC Loop test) */
        char m[160];
        free(b);
        snprintf(m, sizeof m, "Offset %d is past the end of the file: it has %d lines. Nothing more to read.", off, total);
        return xstrdup(m);
    }
    if (lim <= 0 && total > FS_READ_PAGE)
    { /* no range given: one page, so a big file does not flood the context of a small model */
        lim = FS_READ_PAGE;
        paged = 1;
    }
    if (loop_on() && ctx_lim() > 0)
    { /* LlamaC Loop: one read may not take more than the line budget (models ignored the advice and read 1000 lines,
         then had no room left to write them out before the handoff) */
        int ll = loop_lines(ctx_lim());
        if (lim > ll || (lim <= 0 && total - (off > 1 ? off : 1) + 1 > ll))
        {
            lim = ll;
            lcap = 1;
        }
    }
    if (off > 1)
    {
        int ln = 1;
        while (*st && ln < off)
        {
            if (*st == '\n')
                ln++;
            st++;
        }
    }
    if (lim > 0)
    {
        int k = 0;
        en = st;
        while (*en && k < lim)
        {
            if (*en == '\n')
                k++;
            en++;
        }
    }
    else
        en = st + strlen(st);
    size_t n = (size_t)(en - st);
    int trunc = 0;
    const size_t CAP = 100000;
    if (n > CAP)
    {
        n = CAP;
        trunc = 1;
        while (n && ((unsigned char)st[n] & 0xC0) == 0x80)
            n--;
    }
    SB s = {0};
    char where[240] = "";
    if (off > 1)
    { /* a window into a source file: say which definition it starts in (eval runs grepped "^class" to find out) */
        TxScope sc;
        char lb[200];
        if (fs_scope(p, t, strlen(t), &sc) && tx_scope_of(&sc, off, lb, sizeof lb))
            snprintf(where, sizeof where, ", starting in %s", lb);
        tx_scope_free(&sc);
    }
    if (j_get(a, "line_numbers") && j_get(a, "line_numbers")->num != 0)
        tx_numbered(&s, st, n, off > 1 ? off : 1);
    else
        sb_add(&s, st, n);
    if (trunc)
        sb_puts(&s, "\n[truncated at 100000 characters; use offset/limit to read further]");
    else if (lim > 0 && *en)
    {
        sb_printf(&s, "\n[%s lines %d-%d of %d%s; use offset/limit to read further", paged || lcap ? "showing" : "read",
                  off > 1 ? off : 1, (off > 1 ? off : 1) + lim - 1, total, where);
        if (lcap)
            sb_printf(&s, ". LlamaC Loop: at most %d lines per read - save what you need from them before reading on", lim);
        sb_putc(&s, ']');
    }
    else if (off > 1 || lim > 0)
        sb_printf(&s, "\n[lines %d-%d of %d%s: end of file]", off > 1 ? off : 1, total, total, where);
    free(b);
    return s.p ? s.p : xstrdup("(empty file)");
}

typedef struct
{
    SB out;
    int matches, maxm, files, content;
    const char *q;
    const wchar_t *pat;
    wchar_t root[MAX_PATH];
} FsSearch;

/* folders no search looks into (search_files, grep, glob, find_symbol alike) */
static int fs_skipdir(const wchar_t *n)
{
    static const wchar_t *skip[] = {L".git", L".hg", L".svn", L"node_modules", L".vs", L"__pycache__"};
    for (size_t i = 0; i < sizeof skip / sizeof skip[0]; i++)
        if (!_wcsicmp(n, skip[i]))
            return 1;
    return 0;
}
static void fs_walk(FsSearch *S, const wchar_t *dir, int depth)
{
    wchar_t pat[MAX_PATH + 4];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    if (depth > 10 || S->matches >= S->maxm || S->files > 20000 || g_stop)
        return;
    _snwprintf(pat, MAX_PATH + 4, L"%ls\\*", dir);
    pat[MAX_PATH + 3] = 0;
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do
    {
        wchar_t full[MAX_PATH];
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L".."))
            continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
            continue;
        if ((unsigned)_snwprintf(full, MAX_PATH, L"%ls\\%ls", dir, fd.cFileName) >= MAX_PATH) /* -1, or no room for the NUL */
            continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            if (fs_skipdir(fd.cFileName))
                continue;
            fs_walk(S, full, depth + 1);
            continue;
        }
        S->files++;
        if (!PathMatchSpecW(fd.cFileName, S->pat))
            continue;
        {
            char *rel = fs_rel(full);
            if (!S->content)
            {
                sb_puts(&S->out, rel);
                sb_putc(&S->out, '\n');
                S->matches++;
            }
            else if (fd.nFileSizeHigh == 0 && fd.nFileSizeLow <= 2u * 1024 * 1024)
            {
                size_t len;
                unsigned char *b = read_file(full, &len);
                if (b && !fs_binary(b, len))
                {
                    char *ln = (char *)b;
                    int no = 1;
                    while (*ln && S->matches < S->maxm)
                    {
                        char *nl = strchr(ln, '\n');
                        size_t L = nl ? (size_t)(nl - ln) : strlen(ln);
                        if (nl)
                            *nl = 0;
                        if (L && ln[L - 1] == '\r')
                            ln[L - 1] = 0;
                        if (StrStrIA(ln, S->q))
                        {
                            char nb[24];
                            size_t cut = strlen(ln);
                            if (cut > 200)
                            {
                                cut = 200;
                                while (cut && ((unsigned char)ln[cut] & 0xC0) == 0x80)
                                    cut--;
                            }
                            snprintf(nb, sizeof nb, ":%d: ", no);
                            sb_puts(&S->out, rel);
                            sb_puts(&S->out, nb);
                            sb_add(&S->out, ln, cut);
                            sb_putc(&S->out, '\n');
                            S->matches++;
                        }
                        if (!nl)
                            break;
                        ln = nl + 1;
                        no++;
                    }
                }
                free(b);
            }
            free(rel);
        }
    } while (FindNextFileW(h, &fd) && S->matches < S->maxm && !g_stop);
    FindClose(h);
}

static char *fs_search(J *a)
{
    wchar_t p[MAX_PATH], rfinal[MAX_PATH];
    const char *e = fs_resolve(j_str(j_get(a, "path")), p);
    if (e)
        return fs_err(e);
    if (!fs_isdir(p))
        return fs_err("not a directory");
    FsSearch S;
    memset(&S, 0, sizeof S);
    const char *pat = j_str(j_get(a, "pattern")), *q = j_str(j_get(a, "query"));
    wchar_t *wpat = w_from(pat && *pat ? pat : "*");
    S.pat = wpat;
    S.q = q;
    S.content = (q && *q);
    S.maxm = (int)j_num(j_get(a, "max_results"), 100);
    if (S.maxm < 1)
        S.maxm = 1;
    if (S.maxm > 500)
        S.maxm = 500;
    fs_root(S.root, rfinal);
    fs_walk(&S, p, 0);
    if (S.matches >= S.maxm)
        sb_puts(&S.out, "[result limit reached; narrow the search]\n");
    free(wpat);
    if (!S.out.n)
    {
        free(S.out.p);
        return xstrdup("No matches.");
    }
    return S.out.p;
}

#pragma comment(lib, "advapi32.lib")
static void fs_diag(const wchar_t *p, SB *o)
{
    HANDLE tok = NULL, h;
    DWORD len = 0, il = 0, perr = 0;
    TOKEN_ELEVATION el;
    wchar_t user[128] = L"?", dir[MAX_PATH], probe[MAX_PATH + 40];
    DWORD ul = 128;
    char *u8, b[300];
    int probe_ok;
    memset(&el, 0, sizeof el);
    GetUserNameW(user, &ul);
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok))
    {
        DWORD rl = 0;
        GetTokenInformation(tok, TokenElevation, &el, sizeof el, &rl);
        GetTokenInformation(tok, TokenIntegrityLevel, NULL, 0, &len);
        if (len)
        {
            TOKEN_MANDATORY_LABEL *tl = (TOKEN_MANDATORY_LABEL *)malloc(len);
            if (tl && GetTokenInformation(tok, TokenIntegrityLevel, tl, len, &len))
                il = *GetSidSubAuthority(tl->Label.Sid, (DWORD)(*GetSidSubAuthorityCount(tl->Label.Sid) - 1));
            free(tl);
        }
        CloseHandle(tok);
    }
    wcscpy(dir, p);
    {
        wchar_t *sl = wcsrchr(dir, L'\\');
        if (sl)
            *sl = 0;
    }
    _snwprintf(probe, MAX_PATH + 40, L"%ls\\~llamac_probe.tmp", dir);
    probe[MAX_PATH + 39] = 0;
    h = CreateFileW(probe, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    probe_ok = (h != INVALID_HANDLE_VALUE);
    if (probe_ok)
        CloseHandle(h);
    else
        perr = GetLastError();
    u8 = u_from(user);
    snprintf(b, sizeof b, " [diag: user=%s elevated=%lu integrity=0x%lX probe_file_in_folder=%s(%lu) target_attrs=0x%lX]",
             u8, (unsigned long)el.TokenIsElevated, (unsigned long)il, probe_ok ? "ok" : "FAILED", (unsigned long)perr, (unsigned long)GetFileAttributesW(p));
    free(u8);
    sb_puts(o, b);
}
static char *fs_crlf(const char *s)
{
    SB o = {0};
    for (; *s; s++)
    {
        if (*s == '\n' && (o.n == 0 || o.p[o.n - 1] != '\r'))
            sb_putc(&o, '\r');
        sb_putc(&o, *s);
    }
    return o.p ? o.p : xstrdup("");
}
/* the line breaks of the start of file p: 1 CRLF, 0 LF, -1 none seen (missing, empty, one line) */
static int fs_eol_style(const wchar_t *p)
{
    char b[65536];
    DWORD got = 0;
    int crlf = 0, lf = 0;
    HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE)
        return -1;
    if (!ReadFile(f, b, sizeof b, &got, NULL))
        got = 0;
    CloseHandle(f);
    for (DWORD i = 0; i < got; i++)
        if (b[i] == '\n')
            (i && b[i - 1] == '\r') ? crlf++ : lf++;
    return crlf + lf == 0 ? -1 : crlf > lf;
}
/* s with every line break as "\r\n" (crlf) or "\n"; NULL when s already has only that kind */
static char *fs_eol_to(const char *s, int crlf)
{
    SB o = {0};
    int change = 0;
    for (const char *q = s; *q && !change; q++)
        if (*q == '\n')
            change = crlf ? (q == s || q[-1] != '\r') : (q > s && q[-1] == '\r');
    if (!change)
        return NULL;
    if (crlf)
        return fs_crlf(s);
    for (; *s; s++)
        if (!(*s == '\r' && s[1] == '\n'))
            sb_putc(&o, *s);
    return o.p ? o.p : xstrdup("");
}

static char *fs_write(J *a)
{
    const char *path = j_str(j_get(a, "path")), *content = j_str(j_get(a, "content"));
    wchar_t p[MAX_PATH], d[MAX_PATH];
    const char *e;
    int app = j_get(a, "append") && j_get(a, "append")->num != 0, ok, eol = -1, joined = 0;
    char *conv = NULL;
    if (!path || !content)
        return fs_err("'path' and 'content' are required");
    if ((e = fs_resolve(path, p)) != NULL)
        return fs_err(e);
    if (fs_isdir(p))
    {
        char m[400];
        char *rel = fs_rel(p);
        snprintf(m, sizeof m, "path is a directory (%.250s). Append a filename, e.g. %.250s\\file.txt", rel, rel);
        free(rel);
        return fs_err(m);
    }
    wcscpy(d, p);
    {
        wchar_t *sl = wcsrchr(d, L'\\');
        if (sl)
        {
            *sl = 0;
            fs_mkdirs(d);
        }
    }
    cp_record(p);
    if (app && (eol = fs_eol_style(p)) >= 0 && (conv = fs_eol_to(content, eol)) != NULL)
        content = conv; /* appended lines take the file's line breaks: a mixed file confuses edits and diffs (eval 2026-12-14) */
    if (app && *content != '\n' && *content != '\r')
    { /* the file's last byte: appended text that does not start with a line break joins its last line. Not changed
         (a file written in parts may be cut mid-line on purpose), only said, so a glued line is not a surprise */
        HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        LARGE_INTEGER sz;
        char last = '\n';
        DWORD r = 0;
        if (f != INVALID_HANDLE_VALUE)
        {
            if (GetFileSizeEx(f, &sz) && sz.QuadPart > 0)
            {
                LARGE_INTEGER at;
                at.QuadPart = sz.QuadPart - 1;
                if (!SetFilePointerEx(f, at, NULL, FILE_BEGIN) || !ReadFile(f, &last, 1, &r, NULL) || r != 1)
                    last = '\n';
            }
            CloseHandle(f);
        }
        joined = last != '\n';
    }
    if (app)
    {
        HANDLE f = CreateFileW(p, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        DWORD w = 0;
        ok = f != INVALID_HANDLE_VALUE && WriteFile(f, content, (DWORD)strlen(content), &w, NULL) && w == strlen(content);
        if (f != INVALID_HANDLE_VALUE)
            CloseHandle(f);
    }
    else
    {
        HANDLE f = CreateFileW(p, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        DWORD w = 0;
        ok = f != INVALID_HANDLE_VALUE && WriteFile(f, content, (DWORD)strlen(content), &w, NULL) && w == strlen(content);
        if (f != INVALID_HANDLE_VALUE)
            CloseHandle(f);
    }
    if (!ok)
    {
        DWORD err = GetLastError();
        SB m = {0};
        char t[120], *r;
        snprintf(t, sizeof t, "could not write the file (Win32 error %lu)", (unsigned long)err);
        sb_puts(&m, t);
        fs_diag(p, &m);
        r = fs_err(sbs(&m));
        free(m.p);
        free(conv);
        return r;
    }
    {
        char *rel = fs_rel(p), msg[400];
        snprintf(msg, sizeof msg, "%s %llu bytes to %.250s%s%s", app ? "Appended" : "Wrote", (unsigned long long)strlen(content), rel,
                 conv ? (eol ? " (line breaks written as CRLF, like the rest of the file)" : " (line breaks written as LF, like the rest of the file)") : "",
                 joined ? ". The file did not end with a line break: the text continues its last line" : "");
        free(rel);
        free(conv);
        return xstrdup(msg);
    }
}

static int fs_count(const char *h, const char *n)
{
    int c = 0;
    size_t nl = strlen(n);
    for (const char *p = h; (p = strstr(p, n)) != NULL; p += nl)
        c++;
    return c;
}

static char *fs_edit(J *a)
{
    const char *path = j_str(j_get(a, "path")), *oldt = j_str(j_get(a, "old_text")), *newt = j_str(j_get(a, "new_text"));
    wchar_t p[MAX_PATH];
    const char *e;
    int all = j_get(a, "replace_all") && j_get(a, "replace_all")->num != 0;
    if (!path || !oldt || !newt)
        return fs_err("'path', 'old_text' and 'new_text' are required");
    if (!*oldt)
        return fs_err("'old_text' must not be empty (use write_file to create files)");
    if ((e = fs_resolve(path, p)) != NULL)
        return fs_err(e);
    if (!fs_isfile(p))
        return fs_err("not a file");
    size_t len;
    unsigned char *b = read_file(p, &len);
    if (!b)
        return fs_err("cannot read the file");
    if (fs_has_nul(b, len))
    {
        free(b);
        return fs_err("binary file (it contains NUL bytes): not edited");
    }
    char *o2 = NULL;
    const char *so = oldt, *sn = newt;
    int cnt = fs_count((char *)b, so);
    if (!cnt && strstr((char *)b, "\r\n") && strchr(oldt, '\n'))
    {
        o2 = fs_crlf(oldt);
        so = o2;
        cnt = fs_count((char *)b, so);
    }
    char *res = NULL;
    if (!cnt)
    { /* small models often get indentation or trailing spaces wrong: retry ignoring whitespace */
        int wcnt = 0, wline = 0;
        char *nt = tx_ws_replace((char *)b, oldt, newt, all, &wcnt, &wline);
        if (nt)
        {
            cp_record(p);
            if (write_atomic(p, nt, strlen(nt)) || write_file(p, nt, strlen(nt)))
            {
                SB m = {0};
                char *rel = fs_rel(p), note[240];
                int added = 1;
                TxScope sc;
                for (const char *z = newt; *z; z++)
                    added += *z == '\n';
                if (added > 20)
                    added = 20;
                fs_scope(p, nt, strlen(nt), &sc);
                fs_scope_note(&sc, wline, note, sizeof note);
                tx_scope_free(&sc);
                sb_printf(&m, "Replaced %d occurrence(s) in ", wcnt);
                sb_puts(&m, rel);
                sb_printf(&m, " (matched ignoring whitespace differences; indentation adjusted to the file). Result around line %d%s:\n", wline, note);
                tx_snippet(&m, nt, wline - 2, wline + added + 1);
                free(rel);
                res = m.p;
            }
            else
            {
                char m[160];
                snprintf(m, sizeof m, "could not write the file (Win32 error %lu)", (unsigned long)GetLastError());
                res = fs_err(m);
            }
            free(nt);
        }
        else if (wcnt > 1)
        {
            char m[220];
            snprintf(m, sizeof m, "old_text was not found exactly, and ignoring whitespace it matches %d places; add more surrounding context or set replace_all", wcnt);
            res = fs_err(m);
        }
        else
        {
            int hint = tx_first_line_hint((char *)b, oldt);
            SB m = {0};
            if (hint)
            {
                sb_printf(&m, "old_text was not found. Its first line does occur at line %d, so a later line differs. The file currently has there:\n", hint);
                tx_snippet(&m, (char *)b, hint, hint + 12);
                sb_puts(&m, "Copy old_text from these lines exactly (without the line numbers).");
            }
            else
                sb_puts(&m, "old_text was not found: not even its first line exists in the file. Re-read the file with read_file (or use grep) and copy the text exactly.");
            res = fs_err(sbs(&m));
            free(m.p);
        }
    }
    else if (cnt > 1 && !all)
    {
        char m[200];
        snprintf(m, sizeof m, "old_text matches %d places; add more surrounding context or set replace_all", cnt);
        res = fs_err(m);
    }
    else
    {
        size_t first_off;
        SB o = {0};
        o.p = tx_replace((char *)b, so, sn, all, &first_off);
        o.n = strlen(o.p);
        cp_record(p);
        if (write_atomic(p, sbs(&o), o.n) || write_file(p, sbs(&o), o.n))
        {
            SB m = {0};
            char *rel = fs_rel(p), note[240];
            int line = tx_line_of(sbs(&o), first_off == (size_t)-1 ? 0 : first_off), added = 1;
            TxScope sc;
            for (const char *z = sn; *z; z++)
                if (*z == '\n')
                    added++;
            if (added > 20)
                added = 20;
            fs_scope(p, sbs(&o), o.n, &sc);
            fs_scope_note(&sc, line, note, sizeof note);
            tx_scope_free(&sc);
            sb_printf(&m, "Replaced %d occurrence(s) in ", all ? cnt : 1);
            sb_puts(&m, rel);
            sb_printf(&m, ". Result around line %d%s:\n", line, note);
            tx_snippet(&m, sbs(&o), line - 2, line + added + 1);
            free(rel);
            res = m.p;
        }
        else
        {
            DWORD err = GetLastError();
            char m[300];
            snprintf(m, sizeof m, "could not write the file (Win32 error %lu)", err);
            res = fs_err(m);
        }
        free(o.p);
    }
    free(b);
    free(o2);
    return res;
}

static char *fs_mkdir(J *a)
{
    const char *path = j_str(j_get(a, "path"));
    wchar_t p[MAX_PATH];
    const char *e;
    if (!path)
        return fs_err("'path' is required");
    if ((e = fs_resolve(path, p)) != NULL)
        return fs_err(e);
    fs_mkdirs(p);
    return fs_isdir(p) ? xstrdup("Directory is available") : fs_err("could not create the directory");
}

/* ---------- recursive file walker, grep, glob ---------- */
typedef int (*FsFileCb)(const wchar_t *full, const WIN32_FIND_DATAW *fd, void *ctx);
/* calls cb for every regular file below dir; returns 0 when cb asked to stop or the file budget ran out */
static int fs_each(const wchar_t *dir, int depth, FsFileCb cb, void *ctx, int *budget)
{
    wchar_t pat[MAX_PATH + 4];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int go = 1;
    if (depth > 12)
        return 1;
    _snwprintf(pat, MAX_PATH + 4, L"%ls\\*", dir);
    pat[MAX_PATH + 3] = 0;
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return 1;
    do
    {
        wchar_t full[MAX_PATH];
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L".."))
            continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
            continue;
        if ((unsigned)_snwprintf(full, MAX_PATH, L"%ls\\%ls", dir, fd.cFileName) >= MAX_PATH) /* -1, or no room for the NUL */
            continue;
        full[MAX_PATH - 1] = 0;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            if (fs_skipdir(fd.cFileName))
                continue;
            go = fs_each(full, depth + 1, cb, ctx, budget);
        }
        else if (--*budget < 0)
            go = 0;
        else
            go = cb(full, &fd, ctx);
    } while (go && FindNextFileW(h, &fd));
    FindClose(h);
    return go;
}

/* calls cb once for the file p (a path given as a file instead of a folder) */
static void fs_each_one(const wchar_t *p, FsFileCb cb, void *ctx)
{
    WIN32_FIND_DATAW fd;
    HANDLE fh = FindFirstFileW(p, &fd);
    if (fh == INVALID_HANDLE_VALUE)
        return;
    FindClose(fh);
    cb(p, &fd, ctx);
}

typedef struct
{
    SB out;
    Rx rx;
    wchar_t *inc;
    int ctx, maxm, matches, nfiles, big; /* big: files over 2 MB not searched */
    int one;   /* path named one file: no size limit beyond read_file's, no include filter */
    int rstate; /* scope patterns R: 0 not compiled yet, 1 ready, -1 failed */
    TxOutRx R;
} FsGrep;
/* a grep / find_symbol / outline "include": a file-name pattern ("*.py") is matched against the file name as before;
   one with a folder in it (a "src/" prefix, a "**" folder wildcard) against the file's path from the root folder, with
   any folders in front allowed (so it also works relative to the searched folder). The bare file name never matched such a pattern:
   the search said "No matches." and the model concluded the code was not there */
static int fs_inc_ok(const wchar_t *full, const WIN32_FIND_DATAW *fd, const wchar_t *inc)
{
    char *pu, *ru;
    const char *pp;
    int ok;
    SB any = {0};
    if (!wcschr(inc, L'/') && !wcschr(inc, L'\\'))
        return PathMatchSpecW(fd->cFileName, inc);
    pu = u_from(inc);
    ru = fs_rel(full);
    for (char *q = pu; *q; q++)
        if (*q == '\\')
            *q = '/';
    for (char *q = ru; *q; q++)
        if (*q == '\\')
            *q = '/';
    pp = pu;
    while (pp[0] == '.' && pp[1] == '/')
        pp += 2;
    while (*pp == '/')
        pp++;
    sb_puts(&any, "**/");
    sb_puts(&any, pp);
    ok = glob_match(any.p, ru);
    free(any.p);
    free(pu);
    free(ru);
    return ok;
}
static int fs_grep_cb(const wchar_t *full, const WIN32_FIND_DATAW *fd, void *c)
{
    FsGrep *S = (FsGrep *)c;
    size_t len;
    unsigned char *b;
    if (g_stop)
        return 0;
    if (!S->one && S->inc && !fs_inc_ok(full, fd, S->inc))
        return 1;
    if (!S->one && (fd->nFileSizeHigh || fd->nFileSizeLow > 2u * 1024 * 1024))
    {
        S->big++;
        return 1;
    }
    b = read_file(full, &len);
    if (!b)
        return 1;
    if (!fs_binary(b, len))
    {
        char *rel = fs_rel(full);
        const char *t = (const char *)b;
        int m;
        if (len >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF)
        {
            t += 3;
            len -= 3;
        }
        TxScope sc = {0};
        int py;
        if (fs_code_ext(full, &py))
        { /* source file: the hits get scope labels; built only when the file has a hit */
            SB tmp = {0};
            m = tx_grep_buf(&tmp, rel, t, len, &S->rx, S->ctx, S->maxm - S->matches, NULL);
            if (m && !S->rstate)
                S->rstate = tx_out_init(&S->R) ? 1 : -1; /* compiled once per grep, on the first file with a hit */
            if (m && S->rstate > 0 && fs_scope_rx(&S->R, full, t, len, &sc))
                m = tx_grep_buf(&S->out, rel, t, len, &S->rx, S->ctx, S->maxm - S->matches, &sc);
            else if (tmp.n)
                sb_add(&S->out, tmp.p, tmp.n);
            tx_scope_free(&sc);
            free(tmp.p);
        }
        else
            m = tx_grep_buf(&S->out, rel, t, len, &S->rx, S->ctx, S->maxm - S->matches, NULL);
        if (m)
        {
            S->matches += m;
            S->nfiles++;
        }
        free(rel);
    }
    free(b);
    return S->matches < S->maxm;
}
static char *fs_grep(J *a)
{
    wchar_t p[MAX_PATH];
    const char *e, *pat = j_str(j_get(a, "pattern")), *inc = j_str(j_get(a, "include"));
    int lit = j_get(a, "literal") && j_get(a, "literal")->num != 0, ic = j_get(a, "ignore_case") && j_get(a, "ignore_case")->num != 0;
    int budget = 50000;
    FsGrep S;
    char *res, *esc = NULL;
    const char *use = pat;
    if (!pat || !*pat)
        return fs_err("'pattern' is required");
    if ((e = fs_resolve(j_str(j_get(a, "path")), p)) != NULL)
        return fs_err(e);
    memset(&S, 0, sizeof S);
    if (!fs_isdir(p))
    { /* a file: models pass one as often as a folder (eval runs 2026-12-11: "not a directory" cost a round) */
        if (!fs_isfile(p))
            return fs_err("no such file or folder");
        S.one = 1;
    }
    if (lit)
    {
        SB x = {0};
        for (const char *q = pat; *q; q++)
        {
            if (strchr("\\.^$*+?()[]{}|", *q))
                sb_putc(&x, '\\');
            sb_putc(&x, *q);
        }
        esc = x.p;
        use = esc ? esc : "";
    }
    if (!rx_compile(&S.rx, use, ic))
    {
        char m[400];
        snprintf(m, sizeof m, "invalid pattern: %.120s%s", S.rx.err,
                 strstr(pat, "(?=") || strstr(pat, "(?!") || strstr(pat, "(?<") || strstr(pat, "(?i")
                     ? ". Lookahead (?= (?!, lookbehind (?<= (?<! and inline flags such as (?i) are not supported: use ignore_case, "
                       "or two simpler searches"
                     : "");
        rx_free(&S.rx);
        free(esc);
        return fs_err(m);
    }
    free(esc);
    S.inc = (inc && *inc) ? w_from(inc) : NULL;
    S.ctx = (int)j_num(j_get(a, "context"), 0);
    S.maxm = (int)j_num(j_get(a, "max_results"), 100);
    if (S.maxm < 1)
        S.maxm = 1;
    if (S.maxm > 500)
        S.maxm = 500;
    if (S.one)
        fs_each_one(p, fs_grep_cb, &S);
    else
        fs_each(p, 0, fs_grep_cb, &S, &budget);
    if (S.matches >= S.maxm)
        sb_puts(&S.out, "[result limit reached; narrow the pattern, path or include]\n");
    if (!S.out.n)
        res = xstrdup("No matches.");
    else
    {
        SB h = {0};
        sb_printf(&h, "%d matching line(s) in %d file(s)\n", S.matches, S.nfiles);
        sb_puts(&h, sbs(&S.out));
        res = h.p;
    }
    if (S.big || budget < 0)
    { /* said, not skipped silently: "No matches." read as "not in the code" */
        SB h = {0};
        sb_puts(&h, res);
        if (res[strlen(res) - 1] != '\n')
            sb_putc(&h, '\n');
        if (S.big)
            sb_printf(&h, "[%d file(s) over 2 MB were not searched; give one of them as path to search it]\n", S.big);
        if (budget < 0)
            sb_puts(&h, "[stopped after 50000 files; give a narrower path]\n");
        free(res);
        res = h.p;
    }
    free(S.out.p);
    free(S.inc);
    rx_free(&S.rx);
    if (S.rstate > 0)
        tx_out_free(&S.R);
    return res;
}

typedef struct
{
    SB out;
    char pat[512];
    wchar_t base[MAX_PATH];
    int n, maxm;
} FsGlob;
static int fs_glob_cb(const wchar_t *full, const WIN32_FIND_DATAW *fd, void *c)
{
    FsGlob *S = (FsGlob *)c;
    const wchar_t *r = full + wcslen(S->base);
    char *u;
    (void)fd;
    if (g_stop)
        return 0;
    while (*r == L'\\')
        r++;
    u = u_from(r);
    for (char *q = u; *q; q++)
        if (*q == '\\')
            *q = '/';
    if (glob_match(S->pat, u))
    {
        char *rel = fs_rel(full);
        sb_puts(&S->out, rel);
        sb_putc(&S->out, '\n');
        free(rel);
        S->n++;
    }
    free(u);
    return S->n < S->maxm;
}
static char *fs_glob(J *a)
{
    wchar_t p[MAX_PATH];
    const char *e, *pat = j_str(j_get(a, "pattern"));
    int budget = 50000;
    FsGlob S;
    char *res;
    if (!pat || !*pat)
        return fs_err("'pattern' is required");
    if (strlen(pat) >= sizeof S.pat)
        return fs_err("pattern is too long");
    if ((e = fs_resolve(j_str(j_get(a, "path")), p)) != NULL)
        return fs_err(e);
    if (!fs_isdir(p))
        return fs_err("not a directory");
    memset(&S, 0, sizeof S);
    strcpy(S.pat, pat);
    for (char *q = S.pat; *q; q++)
        if (*q == '\\')
            *q = '/';
    wcscpy(S.base, p);
    S.maxm = (int)j_num(j_get(a, "max_results"), 200);
    if (S.maxm < 1)
        S.maxm = 1;
    if (S.maxm > 500)
        S.maxm = 500;
    fs_each(p, 0, fs_glob_cb, &S, &budget);
    if (S.n >= S.maxm)
        sb_puts(&S.out, "[result limit reached; narrow the pattern]\n");
    if (!S.out.n)
    {
        free(S.out.p);
        return xstrdup("No matching files.");
    }
    res = S.out.p;
    return res;
}

/* ---------- move / delete ---------- */
static char *fs_move(J *a)
{
    const char *from = j_str(j_get(a, "from")), *to = j_str(j_get(a, "to")), *e;
    wchar_t pf[MAX_PATH], pt[MAX_PATH], d[MAX_PATH];
    if (!from || !to)
        return fs_err("'from' and 'to' are required");
    if ((e = fs_resolve(from, pf)) != NULL || (e = fs_resolve(to, pt)) != NULL)
        return fs_err(e);
    if (GetFileAttributesW(pf) == INVALID_FILE_ATTRIBUTES)
        return fs_err("source does not exist");
    if (GetFileAttributesW(pt) != INVALID_FILE_ATTRIBUTES)
        return fs_err("destination already exists");
    wcscpy(d, pt);
    {
        wchar_t *sl = wcsrchr(d, L'\\');
        if (sl)
        {
            *sl = 0;
            fs_mkdirs(d);
        }
    }
    if (fs_isfile(pf))
    {
        cp_record(pf);
        cp_record(pt); /* did not exist: restoring deletes it */
    }
    if (!MoveFileExW(pf, pt, MOVEFILE_COPY_ALLOWED))
    {
        char m[120];
        snprintf(m, sizeof m, "could not move (Win32 error %lu)", (unsigned long)GetLastError());
        return fs_err(m);
    }
    return xstrdup("Moved.");
}
static char *fs_delete(J *a)
{
    const char *path = j_str(j_get(a, "path")), *e;
    wchar_t p[MAX_PATH];
    if (!path)
        return fs_err("'path' is required");
    if ((e = fs_resolve(path, p)) != NULL)
        return fs_err(e);
    if (!fs_isfile(p))
        return fs_err("not a file (folders cannot be deleted with this tool)");
    cp_record(p);
    if (!DeleteFileW(p))
    {
        char m[120];
        snprintf(m, sizeof m, "could not delete (Win32 error %lu)", (unsigned long)GetLastError());
        return fs_err(m);
    }
    return xstrdup("Deleted.");
}

/* ---------- run_command ---------- */
static void fs_drain(HANDLE rd, SB *raw)
{
    DWORD avail = 0, got;
    char buf[8192];
    while (PeekNamedPipe(rd, NULL, 0, NULL, &avail, NULL) && avail)
    {
        if (!ReadFile(rd, buf, sizeof buf, &got, NULL) || !got)
            break;
        if (raw->n < 8u * 1024 * 1024) /* keep reading so the child never blocks, but cap memory */
            sb_add(raw, buf, got);
    }
}
/* runs cmd.exe /c <cmd> in <cwdrel> (relative to the root). need_shell: the model's run_command (needs the
   setting); 0 = the user's own verify command. Returns the exit code and the folded output. */
static char *fs_run_cmd(const char *cmd, const char *cwdrel, int tmo, int need_shell)
{
    const char *e;
    wchar_t cwd[MAX_PATH], sys[MAX_PATH], exe[MAX_PATH], *wc, *cl;
    int timed_out = 0, cancelled = 0, utf8ok;
    SECURITY_ATTRIBUTES sa;
    HANDLE rd = NULL, wr = NULL, nul, job;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    SB raw = {0}, res = {0};
    DWORD t0, code = 0;
    size_t L;
    char *text;
    if (need_shell && !G.shell)
        return fs_err("the shell tool is disabled in Settings");
    if (!cmd || !*cmd)
        return fs_err("'command' is required");
    if (strlen(cmd) > 8000)
        return fs_err("command is too long");
    if ((e = fs_resolve(cwdrel, cwd)) != NULL)
        return fs_err(e);
    if (!fs_isdir(cwd))
        return fs_err("cwd is not a directory");
    if (tmo < 1)
        tmo = 1;
    if (tmo > 600)
        tmo = 600;
    if (!GetSystemDirectoryW(sys, MAX_PATH))
        return fs_err("cannot locate the system folder");
    _snwprintf(exe, MAX_PATH, L"%ls\\cmd.exe", sys);
    exe[MAX_PATH - 1] = 0;
    wc = w_from(cmd);
    L = wcslen(wc) + 40;
    cl = (wchar_t *)malloc(L * sizeof(wchar_t));
    _snwprintf(cl, L, L"cmd.exe /d /s /c \"%ls\"", wc);
    cl[L - 1] = 0;
    free(wc);
    memset(&sa, 0, sizeof sa);
    sa.nLength = sizeof sa;
    sa.bInheritHandle = TRUE;
    if (!CreatePipe(&rd, &wr, &sa, 0))
    {
        free(cl);
        return fs_err("cannot create a pipe");
    }
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdInput = nul != INVALID_HANDLE_VALUE ? nul : NULL;
    si.hStdOutput = wr;
    si.hStdError = wr;
    memset(&pi, 0, sizeof pi);
    if (!CreateProcessW(exe, cl, NULL, NULL, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, NULL, cwd, &si, &pi))
    {
        char m[160];
        snprintf(m, sizeof m, "cannot start cmd.exe (Win32 error %lu)", (unsigned long)GetLastError());
        CloseHandle(rd);
        CloseHandle(wr);
        if (nul != INVALID_HANDLE_VALUE)
            CloseHandle(nul);
        free(cl);
        return fs_err(m);
    }
    free(cl);
    job = CreateJobObjectW(NULL, NULL); /* the whole process tree dies with the job */
    if (job)
    {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION jl;
        memset(&jl, 0, sizeof jl);
        jl.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &jl, sizeof jl);
        AssignProcessToJobObject(job, pi.hProcess);
    }
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    CloseHandle(wr);
    if (nul != INVALID_HANDLE_VALUE)
        CloseHandle(nul);
    t0 = GetTickCount();
    for (;;)
    {
        int alive = WaitForSingleObject(pi.hProcess, 0) == WAIT_TIMEOUT;
        fs_drain(rd, &raw);
        if (!alive)
            break;
        if (g_stop)
        {
            cancelled = 1;
            break;
        }
        if (GetTickCount() - t0 > (DWORD)tmo * 1000u)
        {
            timed_out = 1;
            break;
        }
        Sleep(20);
    }
    if (timed_out || cancelled)
    {
        if (job)
            TerminateJobObject(job, 1);
        else
            TerminateProcess(pi.hProcess, 1);
    }
    WaitForSingleObject(pi.hProcess, 2000);
    fs_drain(rd, &raw);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    if (job)
        CloseHandle(job);
    CloseHandle(rd);

    /* console programs usually write the OEM code page; keep the bytes if they already are valid UTF-8 */
    utf8ok = raw.n == 0 || MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, raw.p, (int)raw.n, NULL, 0) > 0;
    if (utf8ok)
        text = raw.p ? raw.p : xstrdup("");
    else
    {
        int wn = MultiByteToWideChar(CP_OEMCP, 0, raw.p, (int)raw.n, NULL, 0);
        wchar_t *w = (wchar_t *)malloc(((size_t)wn + 1) * sizeof(wchar_t));
        MultiByteToWideChar(CP_OEMCP, 0, raw.p, (int)raw.n, w, wn);
        w[wn] = 0;
        text = u_from(w);
        free(w);
        free(raw.p);
    }
    if (timed_out)
        sb_printf(&res, "[killed: timeout after %d s]\n", tmo);
    else if (cancelled)
        sb_puts(&res, "[killed: cancelled by the user]\n");
    sb_printf(&res, "exit code: %lu\n", (unsigned long)code);
    { /* ANSI colours, progress redraws and repeated warnings cost tokens and say nothing new */
        char *f = tx_fold(text);
        free(text);
        text = f;
    }
    L = strlen(text);
    if (L > 52000)
    { /* build and test errors are at the end: keep the head and a long tail */
        size_t h = tx_cut(text, L, 10000), t = L - 40000;
        while (t < L && ((unsigned char)text[t] & 0xC0) == 0x80)
            t++;
        sb_add(&res, text, h);
        sb_printf(&res, "\n[... %llu bytes omitted ...]\n", (unsigned long long)(t - h));
        sb_puts(&res, text + t);
    }
    else
        sb_puts(&res, text);
    free(text);
    return res.p;
}
static char *fs_run(J *a)
{
    return fs_run_cmd(j_str(j_get(a, "command")), j_str(j_get(a, "cwd")), (int)j_num(j_get(a, "timeout_seconds"), 60), 1);
}

/* ---------- approval preview: what a write tool would change, as a diff (NULL = nothing to show) ---------- */
/* ---------- multi_edit: several replacements in one file, all or nothing ---------- */
/* one edit on text: exact (also with CRLF line ends), else ignoring whitespace. New text, or NULL with err. */
static char *fs_apply_one(const char *text, const char *oldt, const char *newt, int all, int *line, int *fuzzy, char *err, size_t es)
{
    char *o2 = NULL, *res = NULL;
    const char *so = oldt;
    int cnt;
    *fuzzy = 0;
    *line = 0;
    if (!*oldt)
    {
        snprintf(err, es, "old_text is empty");
        return NULL;
    }
    cnt = fs_count(text, so);
    if (!cnt && strstr(text, "\r\n") && strchr(oldt, '\n'))
    {
        o2 = fs_crlf(oldt);
        so = o2;
        cnt = fs_count(text, so);
    }
    if (cnt > 1 && !all)
        snprintf(err, es, "old_text matches %d places; add surrounding lines or set replace_all", cnt);
    else if (cnt)
    {
        size_t first;
        res = tx_replace(text, so, newt, all, &first);
        *line = tx_line_of(res, first);
    }
    else
    {
        int wc = 0;
        res = tx_ws_replace(text, oldt, newt, all, &wc, line);
        if (res)
            *fuzzy = 1;
        else if (wc > 1)
            snprintf(err, es, "old_text matches %d places when whitespace is ignored; add surrounding lines or set replace_all", wc);
        else
        {
            int hint = tx_first_line_hint(text, oldt);
            if (hint)
                snprintf(err, es, "old_text not found; its first line occurs at line %d, so a later line differs", hint);
            else
                snprintf(err, es, "old_text not found");
        }
    }
    free(o2);
    return res;
}
/* what fs_multi_apply did per edit (for the result): line when applied, lines added (new - old), fuzzy match */
typedef struct
{
    int line, delta, fuzzy;
} FsEditAt;
#define FS_EDIT_REPORT 64
/* applies every edit of the "edits" array in order; the new text, or NULL with err naming the failing edit.
   at (optional, FS_EDIT_REPORT entries): per edit where it went; *nat = how many were recorded */
static char *fs_multi_apply(const char *text, J *edits, FsEditAt *at, int *nat, char *err, size_t es)
{
    char *cur = xstrdup(text);
    int k = 0;
    if (!edits || edits->t != J_ARR || !edits->child)
    {
        snprintf(err, es, "'edits' must be a non-empty array of {old_text, new_text}");
        free(cur);
        return NULL;
    }
    for (J *e = edits->child; e; e = e->next, k++)
    {
        const char *ot = j_str(j_get(e, "old_text")), *nt = j_str(j_get(e, "new_text"));
        int all = j_get(e, "replace_all") && j_get(e, "replace_all")->num != 0, line, fz;
        char e1[300], *nx;
        if (!ot || !nt)
        {
            snprintf(err, es, "edit %d: old_text and new_text are required. No change was made.", k + 1);
            free(cur);
            return NULL;
        }
        nx = fs_apply_one(cur, ot, nt, all, &line, &fz, e1, sizeof e1);
        if (!nx)
        {
            snprintf(err, es, "edit %d: %s. No change was made; fix that edit and send all edits again.", k + 1, e1);
            free(cur);
            return NULL;
        }
        if (at && k < FS_EDIT_REPORT)
        { /* lines the edit added, counted on the texts (exact for whitespace-tolerant matches; replace_all: all occurrences) */
            int d = 0;
            for (const char *z = nx; *z; z++)
                d += *z == '\n';
            for (const char *z = cur; *z; z++)
                d -= *z == '\n';
            at[k].line = line, at[k].delta = d, at[k].fuzzy = fz;
            *nat = k + 1;
        }
        free(cur);
        cur = nx;
    }
    return cur;
}
static char *fs_multi_edit(J *a)
{
    const char *path = j_str(j_get(a, "path")), *e;
    wchar_t p[MAX_PATH];
    size_t len;
    unsigned char *b;
    char err[400], *nt;
    FsEditAt at[FS_EDIT_REPORT];
    int nat = 0;
    if (!path)
        return fs_err("'path' is required");
    if ((e = fs_resolve(path, p)) != NULL)
        return fs_err(e);
    if (!fs_isfile(p))
        return fs_err("not a file");
    b = read_file(p, &len);
    if (!b)
        return fs_err("cannot read the file");
    if (fs_has_nul(b, len))
    {
        free(b);
        return fs_err("binary file (it contains NUL bytes): not edited");
    }
    nt = fs_multi_apply((char *)b, j_get(a, "edits"), at, &nat, err, sizeof err);
    free(b);
    if (!nt)
        return fs_err(err);
    cp_record(p);
    if (!write_atomic(p, nt, strlen(nt)) && !write_file(p, nt, strlen(nt)))
    {
        snprintf(err, sizeof err, "could not write the file (Win32 error %lu)", (unsigned long)GetLastError());
        free(nt);
        return fs_err(err);
    }
    { /* per edit: its line in the FINAL file (later edits above it moved it), scope and a few lines, so the model
         sees the result without reading the file again (eval runs re-read or grepped after every multi_edit) */
        SB m = {0};
        char *rel = fs_rel(p);
        TxScope sc;
        int shown = 0;
        J *ed = j_get(a, "edits")->child;
        fs_scope(p, nt, strlen(nt), &sc);
        sb_puts(&m, "Applied all edits to ");
        sb_puts(&m, rel);
        sb_puts(&m, ":\n");
        for (int k = 0; k < nat; k++, ed = ed ? ed->next : NULL)
        {
            int ln = at[k].line, nl = 1;
            const char *ntx = ed ? j_str(j_get(ed, "new_text")) : NULL;
            char note[240];
            for (int j = k + 1; j < nat; j++)
                if (at[j].line < ln)
                    ln += at[j].delta;
            for (const char *z = ntx ? ntx : ""; *z; z++)
                nl += *z == '\n';
            fs_scope_note(&sc, ln, note, sizeof note);
            sb_printf(&m, "edit %d: line %d%s%s", k + 1, ln, note, at[k].fuzzy ? " (matched ignoring whitespace)" : "");
            if (shown < 60)
            { /* the new lines with one line before, at most 6 per edit and 60 in all */
                int to = ln + (nl < 5 ? nl : 5) - 1;
                sb_puts(&m, ":\n");
                tx_snippet(&m, nt, ln - 1, to);
                shown += to - ln + 2;
            }
            else
                sb_putc(&m, '\n');
        }
        tx_scope_free(&sc);
        free(rel);
        free(nt);
        return m.p;
    }
}

/* ---------- find_symbol: where a name is defined ---------- */
typedef struct
{
    SB out;
    int matches, maxm, nfiles;
    Rx rx[SYM_NRX];
    const char *name;
    wchar_t *inc;
    int one; /* path named one file: no include filter, no size limit beyond read_file's */
} FsSym;
static int fs_sym_cb(const wchar_t *full, const WIN32_FIND_DATAW *fd, void *c)
{
    FsSym *S = (FsSym *)c;
    size_t len, nl = strlen(S->name);
    unsigned char *b;
    if (g_stop)
        return 0;
    if (!S->one && S->inc && !fs_inc_ok(full, fd, S->inc))
        return 1;
    if (!S->one && (fd->nFileSizeHigh || fd->nFileSizeLow > 2u * 1024 * 1024))
        return 1;
    b = read_file(full, &len);
    if (!b)
        return 1;
    if (!fs_binary(b, len))
    {
        const char *t = (const char *)b, *hit;
        char *rel = NULL;
        int found = 0;
        /* only lines that contain the name are checked against the patterns */
        for (const char *q = t; (hit = strstr(q, S->name)) != NULL && S->matches < S->maxm;)
        {
            const char *ls = hit, *le = hit;
            int kind;
            while (ls > t && ls[-1] != '\n')
                ls--;
            while (*le && *le != '\n')
                le++;
            kind = tx_sym_line(S->rx, ls, (size_t)(le - ls));
            if (kind)
            {
                size_t L = (size_t)(le - ls), cut;
                if (L && ls[L - 1] == '\r')
                    L--;
                cut = tx_cut(ls, L, 220);
                if (!rel)
                    rel = fs_rel(full);
                sb_printf(&S->out, "%s:%d: ", rel, tx_line_of(t, (size_t)(ls - t)));
                sb_add(&S->out, ls, cut);
                sb_puts(&S->out, cut < L ? " ..." : "");
                sb_puts(&S->out, kind == 2 ? "   (declaration)\n" : "\n");
                S->matches++;
                found = 1;
            }
            q = *le ? le + 1 : le;
            if (!*q)
                break;
        }
        (void)nl;
        S->nfiles += found;
        free(rel);
    }
    free(b);
    return S->matches < S->maxm;
}
/* ---------- find_symbol without a name: outline of a file or a folder (textops.h tx_outline) ---------- */
#define FS_OUT_FILE_MAX 600    /* entries for one file */
#define FS_OUT_DIR_MAX 400     /* entries for a folder */
#define FS_OUT_DIR_BYTES 24000 /* a folder's outline stops after the file that passes this */
typedef struct
{
    SB out;
    TxOutRx R;
    wchar_t *inc;
    int one, nfiles, nent, maxe, cut;
} FsOut;
static int fs_out_cb(const wchar_t *full, const WIN32_FIND_DATAW *fd, void *c)
{
    FsOut *S = (FsOut *)c;
    size_t len;
    unsigned char *b;
    int py, code = fs_code_ext(fd->cFileName, &py);
    if (g_stop)
        return 0;
    if (!S->one && ((S->inc ? !fs_inc_ok(full, fd, S->inc) : !code) || fd->nFileSizeHigh || fd->nFileSizeLow > 2u * 1024 * 1024))
        return 1; /* a folder: source files only (unless include says otherwise), as find_symbol skips big files */
    b = read_file(full, &len);
    if (!b)
        return 1;
    if (!fs_binary(b, len))
    {
        SB f = {0};
        int nl, cut, k = tx_outline(&S->R, &f, (const char *)b, len, py, S->one ? "" : "  ", S->maxe - S->nent, &nl, &cut);
        if (k)
        {
            char *rel = fs_rel(full);
            sb_printf(&S->out, "%s (%d lines)\n", rel, nl);
            sb_puts(&S->out, sbs(&f));
            free(rel);
            S->nfiles++;
            S->nent += k;
        }
        if (cut || (!S->one && S->out.n > FS_OUT_DIR_BYTES))
            S->cut = 1;
        free(f.p);
    }
    free(b);
    return !S->cut;
}
static char *fs_outline(J *a)
{
    const char *inc = j_str(j_get(a, "include")), *e;
    wchar_t p[MAX_PATH];
    FsOut S;
    int budget = 50000;
    SB h = {0};
    if ((e = fs_resolve(j_str(j_get(a, "path")), p)) != NULL)
        return fs_err(e);
    if (!fs_isdir(p) && !fs_isfile(p))
        return fs_err("no such file or folder");
    memset(&S, 0, sizeof S);
    if (!tx_out_init(&S.R))
        return fs_err("could not build the search patterns");
    if (fs_isdir(p))
    {
        S.maxe = FS_OUT_DIR_MAX;
        S.inc = (inc && *inc) ? w_from(inc) : NULL;
        fs_each(p, 0, fs_out_cb, &S, &budget);
    }
    else
    {
        S.one = 1;
        S.maxe = FS_OUT_FILE_MAX;
        fs_each_one(p, fs_out_cb, &S);
    }
    if (!S.nent)
        sb_puts(&h, S.one ? "No definitions found in this file (not source code, or a language the outline does not know). "
                            "read_file pages through it; grep finds lines."
                          : "No definitions found in the source files here. Name one file as path, or set include for other file types.");
    else
    {
        sb_printf(&h, "%d definition(s)%s. Line ranges are approximate (taken from indentation); read one with read_file "
                      "offset=<first> limit=<last-first+1>. Members are indented under their class.\n",
                  S.nent, S.one ? "" : " by file");
        sb_puts(&h, sbs(&S.out));
        if (S.cut)
            sb_puts(&h, S.one ? "[outline cut; find_symbol with a name or grep finds the rest]\n"
                              : "[outline cut; outline a subfolder or one file, or narrow include]\n");
    }
    tx_out_free(&S.R);
    free(S.inc);
    free(S.out.p);
    return h.p;
}

static char *fs_find_symbol(J *a)
{
    const char *name = j_str(j_get(a, "name")), *inc = j_str(j_get(a, "include")), *e;
    wchar_t p[MAX_PATH];
    FsSym S;
    int budget = 50000;
    char *res;
    if (!name || !*name)
        return fs_outline(a);
    if (!tx_sym_name_ok(name))
        return fs_err("'name' must be one identifier, e.g. parse_args or UserService (no dots or patterns; use grep for those)");
    if ((e = fs_resolve(j_str(j_get(a, "path")), p)) != NULL)
        return fs_err(e);
    if (!fs_isdir(p) && !fs_isfile(p))
        return fs_err("no such file or folder");
    memset(&S, 0, sizeof S);
    S.name = name;
    S.maxm = 50;
    if (!tx_sym_compile(S.rx, name))
        return fs_err("could not build the search patterns");
    S.inc = (inc && *inc) ? w_from(inc) : NULL;
    if (fs_isdir(p))
        fs_each(p, 0, fs_sym_cb, &S, &budget);
    else
    { /* a file: models pass one as often as a folder (as grep) */
        S.one = 1;
        fs_each_one(p, fs_sym_cb, &S);
    }
    if (!S.out.n)
    {
        SB m = {0};
        sb_printf(&m, "No definition of %s found. It may be defined outside the root folder (library) or generated; grep finds its uses.", name);
        res = m.p;
    }
    else
    {
        SB h = {0};
        sb_printf(&h, "%d definition(s) of %s:\n", S.matches, name);
        sb_puts(&h, sbs(&S.out));
        if (S.matches >= S.maxm)
            sb_puts(&h, "[result limit reached; narrow path or include]\n");
        res = h.p;
    }
    for (int i = 0; i < SYM_NRX; i++)
        rx_free(&S.rx[i]);
    free(S.inc);
    free(S.out.p);
    return res;
}

/* ---------- summarize_file: a separate model call, only the summary enters the conversation ---------- */
static char *fs_summarize(J *a)
{
    const char *path = j_str(j_get(a, "path")), *focus = j_str(j_get(a, "focus")), *e;
    wchar_t p[MAX_PATH];
    size_t len, chunk, parts, done = 0;
    unsigned char *b;
    char *text, err[400] = "", *rel, *out = NULL;
    int lim, slot = -1, restore = 0, kvsave = 0, sent = 0, lines = 1;
    char slotconv[40] = "";
    SB sys = {0}, sums = {0};
    if (!path)
        return fs_err("'path' is required");
    if ((e = fs_resolve(path, p)) != NULL)
        return fs_err(e);
    if (!fs_isfile(p))
        return fs_err("not a file");
    b = read_file(p, &len);
    if (!b)
        return fs_err("cannot read the file (or it is larger than 100 MB)");
    if (doc_kind(path))
    {
        text = doc_text(path, b, len, err, sizeof err);
        free(b);
        if (!text)
            return fs_err(err);
    }
    else if (fs_binary(b, len))
    {
        free(b);
        return fs_err("binary files are not supported");
    }
    else
        text = (char *)b;
    len = strlen(text);
    for (const char *q = text; *q; q++)
        lines += *q == '\n';
    rel = fs_rel(p);
    /* one part has to fit the context with room for the reply */
    lim = g_req_lim > 0 ? g_req_lim : g_nctx > 0 ? g_nctx : 8192;
    { /* small contexts make this negative: a negative double cast to size_t is undefined (huge on x64 -> 0 parts) */
        double cb = (lim - 2500 - (G.sumbud > 0 ? G.sumbud : 2048)) * g_cpt * 0.75;
        chunk = cb < 4000 ? 4000 : (size_t)cb;
    }
    parts = (len + chunk - 1) / chunk;
    if (parts > 12)
        parts = 12; /* longer files: the first 12 parts; the result says so */
    sb_puts(&sys, "You summarize a document for another assistant that cannot see it. Keep what someone working with the document needs: "
                  "its purpose and structure, key facts, names, numbers, dates, definitions, file paths, function or section names, "
                  "decisions and open issues. Dense bullet points, no commentary, do not invent anything.");
    if (focus && *focus)
    {
        sb_puts(&sys, " Focus especially on: ");
        sb_puts(&sys, focus);
    }
    slot = prov_sub_slot(G.provider, g_nslots); /* with 2+ slots its own, like a sub-agent: the chat's slot keeps its cache */
    if (slot < 0 && G.kvslot && !cfg_compat(&G))
    { /* one slot: save slot 0 and restore it afterwards */
        snprintf(slotconv, sizeof slotconv, "%s", g_slot_conv); /* the UI may change g_slot_conv */
        if (slotconv[0] && slot_action("save", slotconv))
        {
            post_msg(MSG_KVSAVED, slotconv);
            restore = 1;
        }
        else
            kvsave = slotconv[0] != 0; /* the save failed: the slot is overwritten without a copy */
    }
    for (size_t i = 0; i < parts && !g_stop; i++)
    {
        size_t a0 = done, a1 = a0 + chunk < len ? a0 + chunk : len;
        SB u = {0};
        char what[200], *r;
        while (a1 < len && a1 > a0 + chunk / 2 && text[a1] != '\n') /* end the part at a line break */
            a1--;
        while (a1 < len && a1 > a0 && ((unsigned char)text[a1] & 0xC0) == 0x80) /* never inside a UTF-8 character */
            a1--;
        snprintf(what, sizeof what, "Summarizing %.120s (part %u of %u)", rel, (unsigned)(i + 1), (unsigned)parts);
        post_msg(MSG_STATUS, what);
        sb_printf(&u, "Document: %s%s\n-----\n", rel, parts > 1 ? " (one part of it)" : "");
        sb_add(&u, text + a0, a1 - a0);
        sb_puts(&u, parts > 1 ? "\n-----\nSummarize this part in at most 300 words." : "\n-----\nSummarize the document in at most 500 words.");
        sent = 1;
        r = llm_complete(sbs(&sys), sbs(&u), 1500 + (G.sumbud > 0 ? G.sumbud : 4096), slot, &g_req, &g_stop, what, err, sizeof err);
        free(u.p);
        if (!r)
            break;
        if (parts > 1)
            sb_printf(&sums, "### Part %u (lines %d-%d)\n", (unsigned)(i + 1), tx_line_of(text, a0), tx_line_of(text, a1));
        sb_puts(&sums, r);
        sb_putc(&sums, '\n');
        free(r);
        done = a1;
    }
    if (!err[0] && parts > 1 && !g_stop)
    { /* combine the part summaries */
        SB u = {0};
        sb_printf(&u, "Partial summaries of %s:\n\n", rel);
        sb_puts(&u, sbs(&sums));
        sb_puts(&u, "\nCombine them into one summary of at most 600 words. Keep the line ranges where useful.");
        out = llm_complete(sbs(&sys), sbs(&u), 1500 + (G.sumbud > 0 ? G.sumbud : 4096), slot, &g_req, &g_stop, "Combining the summaries", err, sizeof err);
        free(u.p);
    }
    else if (!err[0] && !g_stop)
        out = xstrdup(sbs(&sums));
    if (restore && !slot_action("restore", slotconv))
        slot_lost(slotconv);
    else if (kvsave && sent) /* the slot was used without a copy */
        slot_lost(slotconv);
    free(sys.p);
    free(sums.p);
    {
        SB m = {0};
        if (out)
        {
            sb_printf(&m, "Summary of %s (%d lines, ~%d tokens%s). Use read_file with offset/limit for exact text.\n\n", rel, lines,
                      (int)(len / g_cpt), done < len ? "; only the first part was summarized, the file is very long" : "");
            sb_puts(&m, out);
        }
        else
        {
            sb_puts(&m, "Error: the summary failed: ");
            sb_puts(&m, g_stop ? "cancelled" : err[0] ? err : "unknown error");
        }
        free(out);
        free(rel);
        free(text);
        return m.p;
    }
}

/* ---------- the chat's diff view (Node.diff) ----------
   fs_snap takes the file a change tool is about to write (as it is before the call), fs_snap_diff compares it with
   the file after the call: the diff of what really happened (CRLF, fuzzy matches, appends), not of the arguments.
   Text files up to FS_SNAP_MAX only; NULL = nothing to show (an error, no change, binary, too large). */
#define FS_SNAP_MAX (2u << 20)
#define FS_DIFF_CAP 32000
typedef struct
{
    wchar_t p[MAX_PATH];
    char *path, *old;
    int had, del;
} FsSnap;
static char *fs_snap_read(const wchar_t *p, int *had)
{
    WIN32_FILE_ATTRIBUTE_DATA fa;
    size_t len = 0;
    unsigned char *b;
    *had = 0;
    if (!GetFileAttributesExW(p, GetFileExInfoStandard, &fa) || (fa.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        return NULL;
    *had = 1;
    if (fa.nFileSizeHigh || fa.nFileSizeLow > FS_SNAP_MAX)
        return NULL;
    b = read_file(p, &len);
    if (b && fs_has_nul(b, len))
    {
        free(b);
        return NULL;
    }
    if (b && len >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF)
        memmove(b, b + 3, len - 2); /* the BOM is not a change worth showing */
    return b ? (char *)b : xstrdup("");
}
static void *fs_snap(const char *tool, J *a)
{
    const char *path = j_str(j_get(a, !strcmp(tool, "copy_lines") ? "to" : "path"));
    FsSnap *s;
    if (!path || !*path || (strcmp(tool, "write_file") && strcmp(tool, "edit_file") && strcmp(tool, "multi_edit") &&
                            strcmp(tool, "copy_lines") && strcmp(tool, "delete_file")))
        return NULL;
    s = (FsSnap *)calloc(1, sizeof *s);
    if (fs_resolve(path, s->p))
    {
        free(s);
        return NULL;
    }
    s->path = xstrdup(path);
    s->old = fs_snap_read(s->p, &s->had);
    s->del = !strcmp(tool, "delete_file");
    if (s->had && !s->old)
    { /* binary or too large: no diff */
        free(s->path);
        free(s);
        return NULL;
    }
    return s;
}
static char *fs_snap_diff(void *snap, const char *res)
{
    FsSnap *s = (FsSnap *)snap;
    char *now = NULL, *d = NULL;
    int has = 0;
    if (!s)
        return NULL;
    if (res && strncmp(res, "Error", 5) && strncmp(res, "The user denied", 15) && strncmp(res, "Not run", 7))
    {
        now = fs_snap_read(s->p, &has);
        if (!has || now) /* gone (deleted), or a readable text file */
        {
            const char *a = s->old ? s->old : "", *b = now ? now : "";
            if (strcmp(a, b))
                d = tx_udiff(s->path, a, b, 3, FS_DIFF_CAP, !s->had, s->del && !has);
            if (d && !strstr(d, "\n@@ "))
            { /* only line endings or the final line break changed: no card (it would be empty) */
                free(d);
                d = NULL;
            }
        }
    }
    free(now);
    free(s->old);
    free(s->path);
    free(s);
    return d;
}

static char *fs_preview(const char *tool, J *a)
{
    const char *path = j_str(j_get(a, "path"));
    wchar_t p[MAX_PATH];
    size_t len = 0;
    unsigned char *b = NULL;
    char *d = NULL;
    SB o = {0};
    if (!path || fs_resolve(path, p))
        return NULL;
    if (!strcmp(tool, "multi_edit"))
    {
        char err[400], *nt;
        b = fs_isfile(p) ? read_file(p, &len) : NULL;
        if (!b)
            return xstrdup("(the file cannot be read)");
        nt = fs_multi_apply((char *)b, j_get(a, "edits"), NULL, NULL, err, sizeof err);
        if (nt)
        {
            d = tx_diff((char *)b, nt, 3000);
            free(nt);
        }
        else
        {
            sb_puts(&o, "(the tool will report an error: ");
            sb_puts(&o, err);
            sb_puts(&o, ")\n");
        }
        free(b);
        if (d)
        {
            sb_puts(&o, d);
            free(d);
        }
        return o.p;
    }
    if (fs_isfile(p))
        b = read_file(p, &len);
    {
        WIN32_FILE_ATTRIBUTE_DATA fa;
        if (GetFileAttributesExW(p, GetFileExInfoStandard, &fa) && !(fa.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
            (fa.nFileSizeHigh || fa.nFileSizeLow > CP_MAX_FILE))
            sb_puts(&o, "WARNING: the file is larger than 20 MB, so NO checkpoint is kept: this cannot be undone.\n");
    }
    if (b && fs_has_nul(b, len))
    {
        free(b);
        return o.p; /* NULL, or the no-checkpoint warning */
    }
    if (!strcmp(tool, "edit_file"))
    {
        const char *oldt = j_str(j_get(a, "old_text")), *newt = j_str(j_get(a, "new_text"));
        int all = j_get(a, "replace_all") && j_get(a, "replace_all")->num != 0, line = 0, fz = 0;
        char e1[400] = "old_text does not match the file as it is now";
        if (b && oldt && newt && *oldt)
        { /* the matching fs_edit does (exact, CRLF, then ignoring whitespace): the diff shows what will be written */
            char *nt = fs_apply_one((char *)b, oldt, newt, all, &line, &fz, e1, sizeof e1);
            if (nt)
            {
                d = tx_diff((char *)b, nt, 2500);
                free(nt);
            }
        }
        if (!d)
        {
            sb_puts(&o, "(the tool will report an error: ");
            sb_puts(&o, e1);
            sb_puts(&o, ")\n");
        }
    }
    else if (!strcmp(tool, "write_file"))
    {
        const char *content = j_str(j_get(a, "content"));
        int app = j_get(a, "append") && j_get(a, "append")->num != 0;
        if (content)
        {
            SB t = {0};
            if (!fs_isfile(p))
                sb_puts(&o, "New file.\n");
            if (app && b)
                sb_add(&t, (char *)b, len);
            sb_puts(&t, content);
            d = tx_diff(b ? (char *)b : "", sbs(&t), 2500);
            free(t.p);
        }
    }
    else if (!strcmp(tool, "delete_file") && b)
    {
        int lines = 1;
        for (size_t i = 0; i < len; i++)
            lines += b[i] == '\n';
        sb_printf(&o, "Deletes the file (%d lines, %llu bytes).%s\n", lines, (unsigned long long)len,
                  len <= CP_MAX_FILE ? " A checkpoint is kept: editing an earlier message can restore it." : "");
    }
    if (d)
    {
        sb_puts(&o, d);
        free(d);
    }
    free(b);
    return o.p;
}

/* copy_lines: lines start..end (1-based, inclusive) of one text file to the end of another (or over it), byte for byte.
   Splitting or moving code then costs a few tokens instead of retyping it (LlamaC Loop test: a 59 KB file had to be
   read and typed out again through a 16k context). A missing final line break is added, so later appends start on a
   new line; a destination without one at its end gets one first. move = cut and paste: the lines are then removed from
   the source (session eval: without it every run improvised the delete - a python script, or the whole block retyped
   as old_text - and the longest thinking of the session went into planning it). */
static void fs_line_at(SB *o, const unsigned char *b, size_t from, size_t to)
{ /* one line of b[from, to) for the result, trimmed, at most 100 bytes */
    while (from < to && (b[from] == ' ' || b[from] == '\t'))
        from++;
    while (to > from && (b[to - 1] == '\n' || b[to - 1] == '\r' || b[to - 1] == ' ' || b[to - 1] == '\t'))
        to--;
    sb_puts(o, "\"");
    sb_add(o, (const char *)b + from, tx_cut((const char *)b + from, to - from, 100));
    sb_puts(o, to - from > 100 ? "...\"" : "\"");
}
static char *fs_copy(J *a)
{
    const char *from = j_str(j_get(a, "from")), *to = j_str(j_get(a, "to")), *e;
    int s = (int)j_num(j_get(a, "start"), 0), en = (int)j_num(j_get(a, "end"), 0), total = 1, ln = 1, app, dlines = 0;
    J *ap = j_get(a, "append"), *mv = j_get(a, "move");
    int move = mv && mv->num != 0, rest = 0, src_ok = 1;
    wchar_t ps[MAX_PATH], pd[MAX_PATH], dir[MAX_PATH];
    SB left = {0};
    unsigned char *b, *db = NULL;
    size_t len, dlen = 0, i0 = 0, sp = (size_t)-1, ep, q;
    const char *nl;
    SB out = {0}, m = {0};
    HANDLE f;
    DWORD w = 0;
    int ok;
    app = !ap || ap->num != 0; /* default: append */
    if (!from || !to || s < 1 || en < s)
        return fs_err("'from', 'to', 'start' and 'end' are required (lines are 1-based, start <= end)");
    if ((e = fs_resolve(from, ps)) != NULL || (e = fs_resolve(to, pd)) != NULL)
        return fs_err(e);
    if (!fs_isfile(ps))
        return fs_err("'from' is not a file");
    if (fs_isdir(pd))
        return fs_err("'to' is a directory: give a file name");
    if (!_wcsicmp(ps, pd))
        return fs_err("'from' and 'to' are the same file");
    b = read_file(ps, &len);
    if (!b)
        return fs_err("cannot read the source file (or it is larger than 100 MB)");
    if (fs_has_nul(b, len))
    {
        free(b);
        return fs_err("the source is not a text file");
    }
    if (len >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF)
        i0 = 3; /* the BOM stays out of the copy */
    for (q = i0; q < len; q++)
        total += b[q] == '\n';
    if (len > i0 && b[len - 1] == '\n')
        total--; /* a final break ends the last line (as compare_lines counts) */
    if (s > total)
    {
        char t[160];
        free(b);
        snprintf(t, sizeof t, "start line %d is past the end of the source: it has %d lines", s, total);
        return fs_err(t);
    }
    if (en > total)
        en = total;
    if (s == 1)
        sp = i0;
    ep = len;
    for (q = i0; q < len; q++)
        if (b[q] == '\n')
        {
            ln++;
            if (ln == s)
                sp = q + 1;
            if (ln == en + 1)
            {
                ep = q + 1;
                break;
            }
        }
    if (sp == (size_t)-1 || sp >= ep)
    {
        free(b);
        return fs_err("those lines are empty");
    }
    nl = memchr(b + sp, '\r', ep - sp) ? "\r\n" : "\n";
    if (app && fs_isfile(pd) && (db = read_file(pd, &dlen)) != NULL)
    {
        for (q = 0; q < dlen; q++)
            dlines += db[q] == '\n';
        if (dlen && db[dlen - 1] != '\n')
        {
            sb_puts(&out, nl); /* the destination's last line was not ended */
            dlines++;
        }
    }
    sb_add(&out, (const char *)b + sp, ep - sp);
    if (b[ep - 1] != '\n')
        sb_puts(&out, nl);
    dlines += en - s + 1;
    {
        wchar_t *sl;
        wcscpy(dir, pd);
        sl = wcsrchr(dir, L'\\');
        if (sl)
        {
            *sl = 0;
            fs_mkdirs(dir);
        }
    }
    cp_record(pd);
    f = CreateFileW(pd, app ? FILE_APPEND_DATA : GENERIC_WRITE, FILE_SHARE_READ, NULL, app ? OPEN_ALWAYS : CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok = f != INVALID_HANDLE_VALUE && WriteFile(f, out.p, (DWORD)out.n, &w, NULL) && w == out.n;
    if (f != INVALID_HANDLE_VALUE)
        CloseHandle(f);
    if (!ok)
    {
        char t[120];
        snprintf(t, sizeof t, "could not write the destination (Win32 error %lu)", (unsigned long)GetLastError());
        free(b);
        free(db);
        free(out.p);
        return fs_err(t);
    }
    if (move)
    { /* the source without the copied lines */
        sb_add(&left, (const char *)b, sp);
        sb_add(&left, (const char *)b + ep, len - ep);
        if (!left.p)
            left.p = xstrdup("");
        for (q = i0; q < left.n; q++)
            rest += left.p[q] == '\n';
        if (left.n > i0 && left.p[left.n - 1] != '\n')
            rest++;
        cp_record(ps);
        src_ok = write_atomic(ps, left.p, left.n) || write_file(ps, left.p, left.n);
    }
    {
        char *rs = fs_rel(ps), *rd = fs_rel(pd);
        size_t l1 = sp;
        while (l1 < ep && b[l1] != '\n')
            l1++;
        q = ep - 1;
        while (q > sp && b[q - 1] != '\n')
            q--;
        if (move && !src_ok)
            sb_printf(&m, "Error: lines %d-%d were copied to %s, but %s could not be rewritten (Win32 error %lu): it still has them. "
                          "Remove them from %s before going on.\n", s, en, rd, rs, (unsigned long)GetLastError(), rs);
        sb_printf(&m, "%s lines %d-%d of %s (%d lines, %llu bytes) to %s (%s; it now has %d lines).\nFirst line: ", move && src_ok ? "Moved" : "Copied",
                  s, en, rs, en - s + 1, (unsigned long long)(ep - sp), rd, app ? "appended" : "overwritten", dlines);
        fs_line_at(&m, b, sp, l1);
        sb_puts(&m, "\nLast line: ");
        fs_line_at(&m, b, q, ep);
        if (move && src_ok)
        { /* the seam left in the source: blank lines doubled or a lost line show here */
            sb_printf(&m, "\nRemoved from %s, which now has %d lines (later lines moved up by %d). Around the place:\n", rs, rest, en - s + 1);
            tx_snippet(&m, left.p + i0, s - 2, s + 1);
        }
        free(rs);
        free(rd);
    }
    free(b);
    free(db);
    free(out.p);
    free(left.p);
    return m.p;
}

/* compare_lines: is a copy exact? Lines start..end of `from` against `to`: one file, a block of it (to_start / to_end),
   or several files one after another (the parts of a split, in order). One call instead of reading both sides: in the
   LlamaC Loop split test six sessions went on small verifying reads (diff and report: textops.h tx_cmp_report). */
#define FS_CMP_MAXF 64
typedef struct
{
    unsigned char *buf;
    TxLine *L;
    int n, crlf;
    char *rel;
} FsCmpFile;
static void fs_cmp_free(FsCmpFile *f)
{
    free(f->buf);
    free(f->L);
    free(f->rel);
    memset(f, 0, sizeof *f);
}
static int fs_cmp_load(const char *rel, FsCmpFile *f, char *err, size_t en)
{
    wchar_t p[MAX_PATH];
    const char *e = fs_resolve(rel, p);
    size_t len, i0 = 0;
    memset(f, 0, sizeof *f);
    if (e)
    {
        snprintf(err, en, "%s: %s", rel, e);
        return 0;
    }
    if (!fs_isfile(p))
    {
        snprintf(err, en, "%s is not a file", rel);
        return 0;
    }
    f->buf = read_file(p, &len);
    if (!f->buf)
    {
        snprintf(err, en, "cannot read %s (or it is larger than 100 MB)", rel);
        return 0;
    }
    if (fs_has_nul(f->buf, len))
    {
        snprintf(err, en, "%s is not a text file", rel);
        fs_cmp_free(f);
        return 0;
    }
    if (len >= 3 && f->buf[0] == 0xEF && f->buf[1] == 0xBB && f->buf[2] == 0xBF)
        i0 = 3;
    f->crlf = memchr(f->buf, '\r', len) != NULL;
    f->L = tx_lines((const char *)f->buf + i0, &f->n);
    if (f->n && !f->L[f->n - 1].n && (len == i0 || f->buf[len - 1] == '\n'))
        f->n--; /* the empty "line" after the final break (or of an empty file) */
    f->rel = fs_rel(p);
    return 1;
}
static char *fs_compare(J *a)
{
    const char *from = j_str(j_get(a, "from")), *names[FS_CMP_MAXF];
    J *to = j_get(a, "to"), *parsed = NULL;
    int s = (int)j_num(j_get(a, "start"), 0), en = (int)j_num(j_get(a, "end"), 0);
    int ts = (int)j_num(j_get(a, "to_start"), 0), te = (int)j_num(j_get(a, "to_end"), 0), nf = 0, bn = 0, crlf = 0, ok = 1;
    FsCmpFile src, *fl = NULL;
    TxPart pt[FS_CMP_MAXF];
    TxLine *B = NULL;
    char err[700] = "";
    SB o = {0};
    if (to && to->t == J_STR && to->str[0] == '[')
    { /* a list sent as a JSON string */
        parsed = json_parse(to->str);
        if (parsed && parsed->t == J_ARR)
            to = parsed;
    }
    if (!from || !to)
        ok = 0, snprintf(err, sizeof err, "'from' and 'to' are required");
    else if (to->t == J_STR)
        names[nf++] = to->str;
    else if (to->t == J_ARR)
    {
        for (J *e = to->child; e && ok; e = e->next)
            if (e->t != J_STR || nf == FS_CMP_MAXF)
                ok = 0, snprintf(err, sizeof err, "'to' must be a file name or a list of at most %d file names", FS_CMP_MAXF);
            else
                names[nf++] = e->str;
    }
    else
        ok = 0, snprintf(err, sizeof err, "'to' must be a file name or a list of file names");
    if (ok && !nf)
        ok = 0, snprintf(err, sizeof err, "'to' is empty");
    if (ok && (ts || te) && nf > 1)
        ok = 0, snprintf(err, sizeof err, "to_start / to_end work only with one file in 'to'");
    if (!ok)
    {
        j_free(parsed);
        return fs_err(err);
    }
    if (!fs_cmp_load(from, &src, err, sizeof err))
    {
        j_free(parsed);
        return fs_err(err);
    }
    if (s < 1)
        s = 1;
    if (en < 1 || en > src.n)
        en = src.n;
    if (s > src.n || s > en)
    {
        if (src.n)
            snprintf(err, sizeof err, "start line %d is past the end of %s: it has %d lines", s, src.rel, src.n);
        else
            snprintf(err, sizeof err, "%s is empty", src.rel);
        fs_cmp_free(&src);
        j_free(parsed);
        return fs_err(err);
    }
    fl = (FsCmpFile *)calloc((size_t)nf, sizeof(FsCmpFile));
    for (int k = 0; k < nf && ok; k++)
    {
        int f0 = 0, f1;
        if (!fs_cmp_load(names[k], &fl[k], err, sizeof err))
        {
            ok = 0;
            break;
        }
        f1 = fl[k].n;
        if (ts || te)
        {
            if (ts > fl[k].n)
            {
                snprintf(err, sizeof err, "to_start %d is past the end of %s: it has %d lines", ts, fl[k].rel, fl[k].n);
                ok = 0;
                break;
            }
            f0 = ts > 1 ? ts - 1 : 0;
            if (te >= 1 && te < f1)
                f1 = te;
            if (f1 < f0)
                f1 = f0;
        }
        crlf |= fl[k].n && fl[k].crlf != src.crlf;
        pt[k].at = bn;
        pt[k].first = f0 + 1;
        pt[k].name = fl[k].rel;
        B = (TxLine *)realloc(B, (size_t)(bn + (f1 - f0) + 1) * sizeof(TxLine));
        memcpy(B + bn, fl[k].L + f0, (size_t)(f1 - f0) * sizeof(TxLine));
        bn += f1 - f0;
    }
    if (ok)
    {
        sb_printf(&o, "Source: %s lines %d-%d (%d lines). Copy: ", src.rel, s, en, en - s + 1);
        for (int k = 0; k < nf; k++)
        {
            int c = (k + 1 < nf ? pt[k + 1].at : bn) - pt[k].at;
            if (k)
                sb_puts(&o, " + ");
            if (ts || te)
                sb_printf(&o, "%s lines %d-%d", fl[k].rel, pt[k].first, pt[k].first + c - 1);
            else
                sb_printf(&o, "%s (%d lines)", fl[k].rel, c);
        }
        sb_puts(&o, nf > 1 ? ", one after another.\n" : ".\n");
        if (!bn)
            sb_puts(&o, "The copy is empty.\n");
        tx_cmp_report(&o, src.L + s - 1, en - s + 1, s, B, bn, pt, nf, 15, !j_get(a, "start") && !j_get(a, "end"));
        if (crlf)
            sb_puts(&o, "Note: the line endings differ (CRLF / LF); they are not compared.\n");
    }
    for (int k = 0; k < nf; k++)
        fs_cmp_free(&fl[k]);
    free(fl);
    free(B);
    fs_cmp_free(&src);
    j_free(parsed);
    if (!ok)
    {
        free(o.p);
        return fs_err(err);
    }
    return o.p;
}

static char *fs_call(const char *tool, J *a)
{
    if (!strcmp(tool, "copy_lines"))
        return fs_copy(a);
    if (!strcmp(tool, "compare_lines"))
        return fs_compare(a);
    if (!strcmp(tool, "list_directory"))
        return fs_list(a);
    if (!strcmp(tool, "read_file"))
        return fs_read(a);
    if (!strcmp(tool, "search_files"))
        return fs_search(a);
    if (!strcmp(tool, "write_file"))
        return fs_write(a);
    if (!strcmp(tool, "edit_file"))
        return fs_edit(a);
    if (!strcmp(tool, "create_directory"))
        return fs_mkdir(a);
    if (!strcmp(tool, "grep"))
        return fs_grep(a);
    if (!strcmp(tool, "glob"))
        return fs_glob(a);
    if (!strcmp(tool, "move_path"))
        return fs_move(a);
    if (!strcmp(tool, "delete_file"))
        return fs_delete(a);
    if (!strcmp(tool, "run_command"))
        return fs_run(a);
    if (!strcmp(tool, "multi_edit"))
        return fs_multi_edit(a);
    if (!strcmp(tool, "find_symbol"))
        return fs_find_symbol(a);
    if (!strcmp(tool, "summarize_file"))
        return fs_summarize(a);
    return fs_err("unknown file tool");
}

static void fs_register(void)
{
    tools_clear(0, -1);
    if (!G.tools_on || !G.fsroot[0])
        return;
    tool_add("list_directory", "List the files and folders in a directory inside the allowed root folder.",
             "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\",\"description\":\"Directory relative to the root folder. Default: the root.\"}}}", 0, 0, "list_directory", 1, 0);
    tool_add("read_file", "Read a text file inside the allowed root folder. Without offset/limit it returns the first 400 lines and says how many the file has; read further parts with offset/limit. Set line_numbers to get numbered lines (never copy the numbers into edit_file).",
             "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\",\"description\":\"File path relative to the root folder\"},\"offset\":{\"type\":\"integer\",\"description\":\"First line to read (1-based)\"},\"limit\":{\"type\":\"integer\",\"description\":\"Maximum number of lines\"},\"line_numbers\":{\"type\":\"boolean\",\"description\":\"Prefix every line with its line number\"}},\"required\":[\"path\"]}", 0, 0, "read_file", 1, 0);
    tool_add("search_files", "Find files by name pattern and optionally search their text for a string (case-insensitive). For regular expressions use grep.",
             "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\",\"description\":\"Start directory relative to the root folder. Default: the root.\"},\"pattern\":{\"type\":\"string\",\"description\":\"File name wildcard, e.g. *.c or *.h;*.c. Default: *\"},\"query\":{\"type\":\"string\",\"description\":\"Text to look for inside files. Omit to just list matching files.\"},\"max_results\":{\"type\":\"integer\",\"description\":\"Default 100, max 500\"}}}", 0, 0, "search_files", 1, 0);
    tool_add("grep", "Search file contents with a regular expression (supports . ^ $ * + ? {n,m} | ( ) [a-z] \\d \\w \\s \\b; no back-references). Returns path:line: text, with optional context lines. Skips .git and node_modules.",
             "{\"type\":\"object\",\"properties\":{\"pattern\":{\"type\":\"string\",\"description\":\"Regular expression\"},\"path\":{\"type\":\"string\",\"description\":\"Folder to search (with its subfolders) or one file, relative to the root folder. Default: the root.\"},\"include\":{\"type\":\"string\",\"description\":\"File name wildcard(s), e.g. *.c;*.h\"},\"ignore_case\":{\"type\":\"boolean\",\"description\":\"Case-insensitive match. Default false.\"},\"literal\":{\"type\":\"boolean\",\"description\":\"Treat pattern as plain text, not a regex\"},\"context\":{\"type\":\"integer\",\"description\":\"Lines of context around each match, 0-5. Default 0.\"},\"max_results\":{\"type\":\"integer\",\"description\":\"Maximum matching lines. Default 100, max 500.\"}},\"required\":[\"pattern\"]}", 0, 0, "grep", 1, 0);
    tool_add("glob", "Find files by path pattern: * and ? match inside one folder name, ** matches any number of folders. Example: src/**/*.h. A pattern without / matches file names at any depth, e.g. *.c.",
             "{\"type\":\"object\",\"properties\":{\"pattern\":{\"type\":\"string\",\"description\":\"Glob pattern\"},\"path\":{\"type\":\"string\",\"description\":\"Start directory relative to the root folder. Default: the root.\"},\"max_results\":{\"type\":\"integer\",\"description\":\"Default 200, max 500\"}},\"required\":[\"pattern\"]}", 0, 0, "glob", 1, 0);
    tool_add("find_symbol", "Find where a function, class, type, macro or constant is defined (not its uses). Returns path:line: text. Quicker than grep for finding code. "
                            "Without name: an outline of a file or folder, every definition with its line range, so you read only the part you need.",
             "{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\",\"description\":\"Exact identifier. Leave out for an outline of path.\"},\"path\":{\"type\":\"string\",\"description\":\"File or start directory. Default: the root.\"},\"include\":{\"type\":\"string\",\"description\":\"File wildcard(s), e.g. *.c;*.h\"}}}", 0, 0, "find_symbol", 1, 0);
    tool_add("summarize_file", "Summarize a long file (also PDF, DOCX, XLSX) in a separate model call; only the summary enters this conversation, saving context. Use read_file for exact text.",
             "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"},\"focus\":{\"type\":\"string\",\"description\":\"What to pay attention to (optional)\"}},\"required\":[\"path\"]}", 0, 0, "summarize_file", 1, 0);
    tool_add("compare_lines", "Check that copied text is exact, without reading it: compares lines start..end of the source file 'from' "
                              "(default: all) with 'to' - one file, a block of it (to_start / to_end), or a list of files taken one "
                              "after another (the parts of a split, in order). Answers IDENTICAL, IDENTICAL BLOCK (the lines are in "
                              "the file with other lines around them), SAME LINES, OTHER ORDER, or DIFFERENT with every missing, "
                              "extra, changed or moved line and where it is. Use it after copy_lines and after edits that must "
                              "keep lines unchanged, instead of reading both files.",
             "{\"type\":\"object\",\"properties\":{\"from\":{\"type\":\"string\",\"description\":\"Source file\"},"
             "\"start\":{\"type\":\"integer\",\"description\":\"First source line (default 1)\"},\"end\":{\"type\":\"integer\",\"description\":\"Last source line (default: the end)\"},"
             "\"to\":{\"description\":\"The copy: a file, or a list of files compared as one text in this order\",\"anyOf\":[{\"type\":\"string\"},{\"type\":\"array\",\"items\":{\"type\":\"string\"}}]},"
             "\"to_start\":{\"type\":\"integer\",\"description\":\"Only with one file: first line of the block to compare (default 1)\"},"
             "\"to_end\":{\"type\":\"integer\",\"description\":\"Only with one file: last line of the block (default: the end)\"}},"
             "\"required\":[\"from\",\"to\"]}",
             0, 0, "compare_lines", 1, 0);
    if (G.fswrite)
    {
    tool_add("multi_edit", "Apply several replacements to one file in one call, in order, all or nothing. Each works like edit_file.",
             "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"},\"edits\":{\"type\":\"array\",\"items\":{\"type\":\"object\",\"properties\":{\"old_text\":{\"type\":\"string\"},\"new_text\":{\"type\":\"string\"},\"replace_all\":{\"type\":\"boolean\"}},\"required\":[\"old_text\",\"new_text\"]}}},\"required\":[\"path\",\"edits\"]}", 0, 0, "multi_edit", 0, 0);
    tool_add("write_file", "Create or overwrite a text file (parent folders are created). Set append to add to the end instead. Prefer edit_file for changes to existing files.",
             "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"},\"content\":{\"type\":\"string\"},\"append\":{\"type\":\"boolean\"}},\"required\":[\"path\",\"content\"]}", 0, 0, "write_file", 0, 0);
    tool_add("edit_file", "Replace an exact piece of text in an existing file. old_text must match exactly once (include enough surrounding lines to make it unique) unless replace_all is true. Returns the edited region so you can verify it.",
             "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"},\"old_text\":{\"type\":\"string\"},\"new_text\":{\"type\":\"string\"},\"replace_all\":{\"type\":\"boolean\"}},\"required\":[\"path\",\"old_text\",\"new_text\"]}", 0, 0, "edit_file", 0, 0);
    tool_add("copy_lines", "Copy or move lines start..end (1-based, inclusive) of a text file into another file, byte for byte, without retyping them: "
                           "for splitting a file or moving code exactly. To move code, set move to true: the lines are removed from the source "
                           "in the same call, exactly (no edit to delete them, no compare_lines check needed). Appends to the destination (created if missing) unless append is false. "
                           "The result shows the first and last copied line, so check the boundaries there; compare_lines "
                           "checks a finished copy or split in one call.",
             "{\"type\":\"object\",\"properties\":{\"from\":{\"type\":\"string\",\"description\":\"Source file\"},\"start\":{\"type\":\"integer\"},\"end\":{\"type\":\"integer\"},"
             "\"to\":{\"type\":\"string\",\"description\":\"Destination file\"},\"append\":{\"type\":\"boolean\",\"description\":\"Default true; false overwrites the destination\"},"
             "\"move\":{\"type\":\"boolean\",\"description\":\"Default false; true deletes the lines from the source after copying\"}},"
             "\"required\":[\"from\",\"start\",\"end\",\"to\"]}",
             0, 0, "copy_lines", 0, 0);
    tool_add("create_directory", "Create a directory (and missing parents) inside the root folder.",
             "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}},\"required\":[\"path\"]}", 0, 0, "create_directory", 0, 0);
    tool_add("move_path", "Move or rename a file or folder inside the root folder. Fails if the destination exists.",
             "{\"type\":\"object\",\"properties\":{\"from\":{\"type\":\"string\"},\"to\":{\"type\":\"string\"}},\"required\":[\"from\",\"to\"]}", 0, 0, "move_path", 0, 0);
    tool_add("delete_file", "Delete one file inside the root folder (not folders).",
             "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}},\"required\":[\"path\"]}", 0, 0, "delete_file", 0, 0);
    }
    if (G.shell)
    tool_add("run_command", "Run a Windows shell command (cmd.exe) in a folder inside the root folder and return its exit code and output. Windows commands only: Linux / bash commands (rm, ls, cat, grep, head, sed, mkdir -p, ';' between commands, /tmp) are refused. Use it to build, run tests, run git, etc. The command can reach outside the root folder. Long output keeps its beginning and its end.",
             "{\"type\":\"object\",\"properties\":{\"command\":{\"type\":\"string\",\"description\":\"One command line, e.g. cargo test or git status. No line breaks: cmd.exe runs the first line only.\"},\"cwd\":{\"type\":\"string\",\"description\":\"Start folder relative to the root folder. Default: the root.\"},\"timeout_seconds\":{\"type\":\"integer\",\"description\":\"Default 60, max 600. The process tree is killed on timeout.\"}},\"required\":[\"command\"]}", 0, 0, "run_command", 0, 0);
}

#endif /* LLAMAC_TOOLS_FS_H */
