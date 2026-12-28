/* runner.h - The header's Llama-Runner button (Win32 side; update_core.h has the portable part, lr_*). A click starts
   LlamaRunner.exe from llamac.exe's folder. When it is not there, a thread asks GitHub for the latest release, downloads
   its zip, checks it as an app update is checked (size, SHA-256) and unpacks it without its top folder next to
   llamac.exe; then the program is started. Files already there are kept (LlamaC's README.md, an old config\) and
   Llama-Runner's own go next to them as *-LRUNNER.* (a whole folder like docs\ as docs-LRUNNER\); only runtime\ is replaced, and LlamaRunner.exe is written last: after a failure or a kill the next click installs again.
   Uses update.h's network and file helpers. */
#ifndef LLAMAC_RUNNER_H
#define LLAMAC_RUNNER_H

static int g_lr_run; /* an install is running (UI thread only) */
typedef struct
{
    wchar_t exe[MAX_PATH]; /* where LlamaRunner.exe goes */
    UpdRel r;
    int ok;
    char err[600];
} LrJob;

/* dir\rel (rel with '/') -> p; 0 = too long (room is left for ".new") */
static int lr_path(const wchar_t *dir, const char *rel, wchar_t *p)
{
    wchar_t *w = w_from(rel);
    int n = w ? _snwprintf(p, MAX_PATH, L"%ls\\%ls", dir, w) : -1;
    free(w);
    if (n < 0 || n >= MAX_PATH - 4)
        return 0;
    for (; *p; p++)
        if (*p == L'/')
            *p = L'\\';
    return 1;
}
/* creates the folders of dir\a\b\c after dir (last: c too) */
static void lr_mkdirs(const wchar_t *dir, wchar_t *p, int last)
{
    for (wchar_t *s = p + wcslen(dir) + 1; *s; s++)
        if (*s == L'\\')
        {
            *s = 0;
            CreateDirectoryW(p, NULL);
            *s = L'\\';
        }
    if (last)
        CreateDirectoryW(p, NULL);
}
/* <p>.new, then renamed: no half-written file under the real name */
static int lr_write(const wchar_t *p, const char *d, size_t n, const char *rel, char *err, size_t es)
{
    wchar_t nw[MAX_PATH + 8];
    DWORD e;
    _snwprintf(nw, MAX_PATH + 8, L"%ls.new", p);
    nw[MAX_PATH + 7] = 0;
    if (write_file(nw, d, n) && upd_move(nw, p))
        return 1;
    e = GetLastError();
    DeleteFileW(nw);
    snprintf(err, es, "cannot write %s (Windows error %lu)", rel, (unsigned long)e);
    return 0;
}
/* the zip's entry name, checked; NULL = damaged */
static char *lr_get(const unsigned char *z, size_t n, const char *name, size_t *len, char *err, size_t es)
{
    unsigned crc = 0, usz = 0;
    char *d = zip_get_n(z, n, name, len, &crc, &usz);
    if (d && *len == usz && upd_crc32((const unsigned char *)d, *len) == crc)
        return d;
    free(d);
    snprintf(err, es, "%s in the zip is damaged", name);
    return NULL;
}
/* p holds exactly these bytes */
static int lr_same(const wchar_t *p, const char *d, size_t len)
{
    size_t on = 0;
    unsigned char *old = read_file(p, &on);
    int same = old && on == len && !memcmp(old, d, len);
    free(old);
    return same;
}
/* the folder rel (or a file of that name) exists next to llamac.exe and holds anything that is not this release's: what an
   install that stopped half way left there does not count */
static int lr_dir_taken(const unsigned char *z, size_t n, const char *top, const wchar_t *dir, const char *rel)
{
    wchar_t p[MAX_PATH], pat[MAX_PATH + 4];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    DWORD a;
    int taken = 0;
    if (!lr_path(dir, rel, p))
        return 1;
    a = GetFileAttributesW(p);
    if (a == INVALID_FILE_ATTRIBUTES)
        return 0;
    if (!(a & FILE_ATTRIBUTE_DIRECTORY) || (a & FILE_ATTRIBUTE_REPARSE_POINT))
        return 1;
    _snwprintf(pat, MAX_PATH + 4, L"%ls\\*", p);
    pat[MAX_PATH + 3] = 0;
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return 1;
    do
    {
        char sub[600], name[1200], e[700], *u, *d;
        size_t len;
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L".."))
            continue;
        u = u_from(fd.cFileName);
        snprintf(sub, sizeof sub, "%s/%s", rel, u ? u : "");
        free(u);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            taken = lr_dir_taken(z, n, top, dir, sub);
        else
        {
            snprintf(name, sizeof name, "%s%s", top, sub);
            d = lr_get(z, n, name, &len, e, sizeof e);
            taken = !d || !lr_path(dir, sub, p) || !lr_same(p, d, len);
            free(d);
        }
    } while (!taken && FindNextFileW(h, &fd));
    FindClose(h);
    return taken;
}
static int lr_unpack(const unsigned char *z, size_t n, const wchar_t *exe, char *err, size_t es)
{
    wchar_t dir[MAX_PATH], p[MAX_PATH];
    struct
    {
        char name[64];
        int taken;
    } fold[16]; /* the top folders that may be renamed, looked at before anything is written into them */
    int nfold = 0;
    char top[600], name[600], rel[600], fd[64], alt[620], mainf[600] = "", *d, *main_d;
    size_t len, main_n;
    int t, k, ok;
    wcscpy(dir, exe);
    *wcsrchr(dir, L'\\') = 0;
    if (!lr_top(z, n, top, sizeof top))
    {
        snprintf(err, es, LR_EXE " is not in the release's zip");
        return 0;
    }
    for (unsigned i = 0; (t = zip_name_at(z, n, i, name, sizeof name)) != 0; i++) /* every path first: all or nothing */
        if (t < 0 || (k = lr_entry(name, top, rel, sizeof rel)) == LR_BAD)
        {
            snprintf(err, es, "the zip has a file name that cannot be used%s%.200s", t < 0 ? "" : ": ", t < 0 ? "" : name);
            return 0;
        }
        else if (k != LR_SKIP && !lr_path(dir, (k == LR_KEEP || k == LR_DIR) && lr_alt(rel, alt, sizeof alt) ? alt : rel, p)) /* the longest name it may get */
        {
            snprintf(err, es, "the path of LlamaC's folder is too long for %.200s", rel);
            return 0;
        }
        else if (k == LR_MAIN)
            memcpy(mainf, name, sizeof mainf); /* its name as the zip spells it */
    main_d = lr_get(z, n, mainf, &main_n, err, es);
    if (!main_d)
        return 0;
    if (!upd_is_pe64((const unsigned char *)main_d, main_n))
    {
        snprintf(err, es, LR_EXE " in the zip is not a 64-bit Windows program");
        free(main_d);
        return 0;
    }
    ok = 1;
    for (unsigned i = 0; ok && zip_name_at(z, n, i, name, sizeof name) > 0; i++)
    {
        k = lr_entry(name, top, rel, sizeof rel);
        if (k == LR_SKIP || k == LR_MAIN)
            continue;
        if (lr_free_dir(rel, k == LR_DIR, fd, sizeof fd))
        {
            int f = 0;
            while (f < nfold && strcmp(fold[f].name, fd))
                f++;
            if (f == nfold && nfold < 16)
            {
                strcpy(fold[nfold].name, fd);
                fold[nfold++].taken = lr_dir_taken(z, n, top, dir, fd);
            }
            if (f < nfold && fold[f].taken && lr_dir_alt(rel, alt, sizeof alt) && strlen(alt) < sizeof rel)
            { /* the whole folder goes to <folder>-LRUNNER, which is ours: files there are replaced */
                strcpy(rel, alt);
                if (k == LR_KEEP)
                    k = LR_PROG;
            }
        }
        if (!lr_path(dir, rel, p))
        {
            snprintf(err, es, "the path of LlamaC's folder is too long for %.200s", rel);
            ok = 0;
            break;
        }
        lr_mkdirs(dir, p, k == LR_DIR);
        if (k == LR_DIR)
            continue;
        d = lr_get(z, n, name, &len, err, es);
        ok = d != NULL;
        if (ok && k == LR_KEEP && GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES)
        { /* the name is taken: the same content needs nothing, else it is written as <name>-LRUNNER.<ext> */
            if (!lr_same(p, d, len))
                ok = lr_alt(rel, alt, sizeof alt) && lr_path(dir, alt, p) && lr_write(p, d, len, alt, err, es);
        }
        else if (ok)
            ok = lr_write(p, d, len, rel, err, es);
        free(d);
    }
    ok = ok && lr_write(exe, main_d, main_n, LR_EXE, err, es);
    free(main_d);
    return ok;
}
static DWORD WINAPI lr_thread(LPVOID a)
{
    LrJob *j = (LrJob *)a;
    SB o = {0};
    char what[100];
    if (upd_get(LR_API, L"application/vnd.github+json", 2u * 1024 * 1024, &o, NULL, j->err, sizeof j->err) &&
        upd_parse_repo(o.p, LR_REPO, &j->r, j->err, sizeof j->err))
    {
        o.n = 0;
        snprintf(what, sizeof what, "Llama-Runner %s", upd_ver_bare(j->r.tag));
        if (!j->r.url[0])
            snprintf(j->err, sizeof j->err, "the latest release has no Windows download (a .zip asset on GitHub)");
        else if (upd_get(j->r.url, L"application/octet-stream", UPD_MAX_ZIP, &o, what, j->err, sizeof j->err) &&
                 upd_zip_ok((const unsigned char *)o.p, o.n, &j->r, j->err, sizeof j->err))
        {
            upd_post_status("Unpacking Llama-Runner ...");
            j->ok = lr_unpack((const unsigned char *)o.p, o.n, j->exe, j->err, sizeof j->err);
        }
    }
    free(o.p);
    if (!PostMessageW(hMain, WM_APP_UPDATE, 2, (LPARAM)j))
    {
        upd_rel_free(&j->r);
        free(j);
    }
    return 0;
}
static void lr_fail(const char *why, const char *page)
{
    char m[900];
    wchar_t *w;
    snprintf(m, sizeof m, "Llama-Runner could not be installed: %s.\n\nOpen its release page to download it yourself?", why);
    w = w_from(m);
    set_status("Llama-Runner was not installed");
    if (MessageBoxW(upd_owner(), w, L"Llama-Runner", MB_YESNO | MB_ICONWARNING) == IDYES)
    {
        wchar_t *p = w_from(page && page[0] ? page : "https://github.com/" LR_REPO "/releases");
        ShellExecuteW(NULL, L"open", p, NULL, NULL, SW_SHOWNORMAL);
        free(p);
    }
    free(w);
}
static int lr_start(const wchar_t *exe)
{
    if (start_beside(hMain, exe))
        return 1;
    MessageBoxW(upd_owner(), L"Could not start LlamaRunner.exe.", L"Llama-Runner", MB_OK | MB_ICONWARNING);
    return 0;
}
/* WM_APP_UPDATE 2 */
static void lr_done(LrJob *j)
{
    char s[200];
    g_lr_run = 0;
    if (!j->ok)
        lr_fail(j->err, j->r.page);
    else
    {
        int st = lr_start(j->exe);
        snprintf(s, sizeof s, "Llama-Runner %s installed%s", upd_ver_bare(j->r.tag), st ? " and started" : "");
        set_status(s);
    }
    upd_rel_free(&j->r);
    free(j);
}
/* the button */
static void lr_click(void)
{
    wchar_t exe[MAX_PATH], nw[MAX_PATH + 8];
    int have = beside_exe(L"" LR_EXE, exe);
    HANDLE f, t;
    LrJob *j;
    if (g_lr_run) /* before "have": the thread writes the exe a moment before lr_done starts it */
    {
        set_status("Llama-Runner is being installed ...");
        return;
    }
    if (have > 0)
    {
        lr_start(exe);
        return;
    }
    if (have < 0)
    {
        lr_fail("the path of LlamaC's folder is too long", NULL);
        return;
    }
    _snwprintf(nw, MAX_PATH + 8, L"%ls.new", exe);
    nw[MAX_PATH + 7] = 0;
    f = CreateFileW(nw, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL); /* writable? ask before downloading */
    if (f == INVALID_HANDLE_VALUE)
    {
        lr_fail("LlamaC's folder is write-protected (e.g. under Program Files)", NULL);
        return;
    }
    CloseHandle(f);
    DeleteFileW(nw);
    j = (LrJob *)calloc(1, sizeof *j);
    if (!j)
        return;
    wcscpy(j->exe, exe);
    set_status("Downloading Llama-Runner from GitHub ...");
    t = CreateThread(NULL, 0, lr_thread, j, 0, NULL);
    if (t)
    {
        g_lr_run = 1;
        CloseHandle(t);
    }
    else
        free(j);
}

#endif /* LLAMAC_RUNNER_H */
