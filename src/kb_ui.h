/* kb_ui.h - knowledge folder: background indexing, extracted-text cache, passages attached when a message is sent.
   kb.h does the matching. A scan walks the folder (setting kbdir), extracts the text of new or changed files
   (PDF / DOCX / XLSX through doc_text, any other non-binary file as it is) into data\kb\<id>.txt and keeps
   data\kb\index.txt (size, time, id, state, path per file), so unchanged files are not read again; then it builds a
   new Kb and swaps it in under g_kb_cs. Scans run on their own thread: at startup, after Settings, and when a
   message is sent and the last scan is over KB_RESCAN_MS old (new files count from the next message on). */
#ifndef LLAMAC_KB_UI_H
#define LLAMAC_KB_UI_H

#define KB_RESCAN_MS 60000
#define KB_MAXFILES 20000
#define KB_MAXFILE (50LL * 1024 * 1024)
#define KB_MAXHITS 12

static Kb *g_kb;                    /* the index in use; NULL = none */
static wchar_t g_kb_root[MAX_PATH]; /* the folder g_kb was built from */
static wchar_t g_kb_want[MAX_PATH]; /* the folder the next scan reads */
static CRITICAL_SECTION g_kb_cs;    /* guards g_kb, g_kb_root, g_kb_want */
static INIT_ONCE g_kb_init = INIT_ONCE_STATIC_INIT;
static volatile LONG g_kb_running, g_kb_again;
static volatile DWORD g_kb_done; /* tick of the last finished scan, 0 = none yet */

static void kb_lock_init(void)
{
    cs_once(&g_kb_init, &g_kb_cs);
}
/* ---------- meaning search (kb_vec.h): the embeddings server and the passage vectors ---------- */
typedef struct
{
    int on;
    char url[256], key[256], model[128], ep[24];
    int compat;             /* PROV_*: PROV_OPENAI goes through the system proxy */
    unsigned long long sig; /* of server + model: vectors of another one are not comparable */
} KvConf;
static KvConf g_kv_want;   /* copied from the settings on the UI thread; guarded by g_kb_cs */
static float *g_vec;       /* g_vec_nc rows of g_vec_dim, one per chunk of g_vec_kb (guarded by g_kb_cs) */
static const Kb *g_vec_kb; /* the index they belong to; compared only */
static int g_vec_nc, g_vec_dim, g_vec_full; /* full: every chunk has a vector */
static unsigned long long g_vec_sig;
#define KV_RETRY_MS 120000 /* after a failure: until the next try, doubled each time up to half an hour */
static volatile LONG g_kv_wait; /* ms from g_kv_failed until a rescan tries again, 0 = the last scan was fine */
static DWORD g_kv_failed;
static volatile LONG g_kv_reset; /* a query vector had another length than the cached ones: embed everything again */

/* UI thread: the settings as they are now */
static void kv_conf(KvConf *c)
{
    const char *u = G.kbemburl[0] ? G.kbemburl : G.url;
    int same = !G.kbemburl[0] || !strcmp(G.kbemburl, G.url);
    SB s = {0};
    memset(c, 0, sizeof *c);
    c->on = G.kb && G.kbemb && u[0];
    if (!c->on)
        return;
    snprintf(c->url, sizeof c->url, "%s", u);
    snprintf(c->model, sizeof c->model, "%s", G.kbembmodel);
    if (same)
        snprintf(c->key, sizeof c->key, "%s", G.key);
    else if (!keymap_get(G.keys, u, c->key, sizeof c->key))
        c->key[0] = 0;
    c->compat = same ? G.provider : url_public(u) ? PROV_OPENAI : PROV_LLAMA;
    snprintf(c->ep, sizeof c->ep, "%s", (same && G.provider == PROV_OPENAI) || strstr(u, "/v1") ? "/embeddings" : "/v1/embeddings");
    sb_printf(&s, "%s|%s", c->url, c->model);
    c->sig = kv_hash(s.p, s.n);
    free(s.p);
}
/* the vectors of n texts, each cut to at most `cut` bytes (unit length, malloc'd). Any thread. */
static int kv_request(const KvConf *c, char *const *text, int n, size_t cut, float **out, int *dim, DWORD ms, char *err, size_t es)
{
    SB b = {0};
    char *safe, *r;
    int ok;
    sb_puts(&b, "{");
    if (c->model[0])
    {
        sb_puts(&b, "\"model\":");
        sb_json(&b, c->model);
        sb_puts(&b, ",");
    }
    sb_puts(&b, "\"input\":[");
    for (int i = 0; i < n; i++)
    {
        char *t = xstrndup(text[i], kv_cut(text[i], cut));
        if (i)
            sb_putc(&b, ',');
        sb_json(&b, t);
        free(t);
    }
    sb_puts(&b, "]}");
    safe = priv_out_once(c->url, c->model, b.p); /* privacy_ui.h: a server on the internet gets masked text */
    r = http_req_cfg(c->url, c->key, c->compat, L"POST", c->ep, safe ? safe : b.p, ms, err, es);
    free(safe);
    free(b.p);
    if (!r)
        return 0;
    ok = kv_parse(r, n, out, dim);
    free(r);
    if (!ok)
        snprintf(err, es, "the server's answer holds no embeddings (is it an embedding model?)");
    return ok;
}

/* status text from the scan thread: shown by the UI thread (WM_APP_KB) */
static void kb_post(const char *fmt, ...)
{
    char *p = (char *)malloc(400);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(p, 400, fmt, ap);
    va_end(ap);
    p[399] = 0;
    if (!PostMessageW(hMain, WM_APP_KB, 0, (LPARAM)p))
        free(p);
}
/* the knowledge folder as a full path (a relative setting starts at the exe folder); 0 when unset or missing */
static int kb_folder(wchar_t *out)
{
    wchar_t *w, base[MAX_PATH], tmp[MAX_PATH * 2];
    DWORD n;
    out[0] = 0;
    if (!G.kbdir[0])
        return 0;
    w = w_from(G.kbdir);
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
    n = GetFullPathNameW(tmp, MAX_PATH, out, NULL);
    if (!n || n >= MAX_PATH)
        return out[0] = 0, 0;
    fs_trim(out);
    return fs_isdir(out);
}

/* ---------- the scan (own thread) ---------- */
typedef struct
{
    char *rel;
    wchar_t *full;
    long long size, mtime;
} KbFile;
typedef struct
{
    char *rel;
    long long size, mtime;
    char id[17];
    int st; /* 0 = text cached in <id>.txt, 1 = nothing to index (binary, unreadable, too large) */
} KbEnt;
static int kb_file_cmp(const void *a, const void *b) { return strcmp(((const KbFile *)a)->rel, ((const KbFile *)b)->rel); }
static int kb_ent_cmp(const void *a, const void *b) { return strcmp(((const KbEnt *)a)->rel, ((const KbEnt *)b)->rel); }
static void kb_fid(const char *rel, char *id)
{
    unsigned long long h = 1469598103934665603ULL;
    for (const unsigned char *p = (const unsigned char *)rel; *p; p++)
        h = (h ^ *p) * 1099511628211ULL;
    snprintf(id, 17, "%016llx", h);
}
static void kb_walk(const wchar_t *root, const wchar_t *dir, int depth, KbFile **fs, int *n, int *cap)
{
    wchar_t pat[MAX_PATH + 4];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    if (depth > 10 || *n >= KB_MAXFILES)
        return;
    _snwprintf(pat, MAX_PATH + 4, L"%ls\\*", dir);
    pat[MAX_PATH + 3] = 0;
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do
    {
        wchar_t full[MAX_PATH];
        long long size = ((long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        if (fd.cFileName[0] == L'.' || (fd.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)))
            continue; /* ".", "..", .git and other dot folders, hidden and system files, links */
        if ((unsigned)_snwprintf(full, MAX_PATH, L"%ls\\%ls", dir, fd.cFileName) >= MAX_PATH) /* -1, or no room for the NUL */
            continue;
        full[MAX_PATH - 1] = 0;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            if (_wcsicmp(fd.cFileName, L"node_modules"))
                kb_walk(root, full, depth + 1, fs, n, cap);
            continue;
        }
        if (size > KB_MAXFILE || *n >= KB_MAXFILES || fd.cFileName[0] == L'~')
            continue; /* ~$name.docx: Office lock files */
        if (*n == *cap)
        {
            *cap = *cap ? *cap * 2 : 256;
            *fs = (KbFile *)realloc(*fs, (size_t)*cap * sizeof(KbFile));
        }
        (*fs)[*n].rel = u_from(full + wcslen(root) + 1);
        (*fs)[*n].full = _wcsdup(full);
        (*fs)[*n].size = size;
        (*fs)[*n].mtime = ((long long)fd.ftLastWriteTime.dwHighDateTime << 32) | fd.ftLastWriteTime.dwLowDateTime;
        (*n)++;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}
/* data\kb\index.txt: "llamac-kb 1\t<folder>" then "size\tmtime\tid\tstate\tpath" per file; entries of another folder
   are not used (their cache files are deleted) */
static KbEnt *kb_manifest(const wchar_t *dir, const char *root8, int *n)
{
    wchar_t p[MAX_PATH];
    size_t len;
    char *b, *s, *e;
    KbEnt *v = NULL;
    int cap = 0, ok = 0;
    *n = 0;
    _snwprintf(p, MAX_PATH, L"%ls\\index.txt", dir);
    p[MAX_PATH - 1] = 0;
    b = (char *)read_file(p, &len);
    if (!b)
        return NULL;
    for (s = b; *s; s = e)
    {
        char *ln = s, *f[5];
        int k = 0;
        e = strchr(s, '\n');
        e = e ? (*e = 0, e + 1) : s + strlen(s);
        if (ln == b)
        { /* the header */
            ok = !strncmp(ln, "llamac-kb 1\t", 12) && !strcmp(ln + 12, root8);
            if (!ok)
                break;
            continue;
        }
        for (f[k++] = ln; k < 5 && (ln = strchr(ln, '\t')) != NULL;)
            *ln++ = 0, f[k++] = ln;
        if (k < 5 || strlen(f[2]) != 16)
            continue;
        if (*n == cap)
        {
            cap = cap ? cap * 2 : 256;
            v = (KbEnt *)realloc(v, (size_t)cap * sizeof(KbEnt));
        }
        v[*n].size = _atoi64(f[0]);
        v[*n].mtime = _atoi64(f[1]);
        memcpy(v[*n].id, f[2], 17);
        v[*n].st = atoi(f[3]);
        v[*n].rel = xstrdup(f[4]);
        (*n)++;
    }
    free(b);
    if (!ok)
    { /* another folder (or an unreadable index): its cached texts go */
        WIN32_FIND_DATAW fd;
        HANDLE h;
        _snwprintf(p, MAX_PATH, L"%ls\\*.txt", dir);
        p[MAX_PATH - 1] = 0;
        h = FindFirstFileW(p, &fd);
        if (h != INVALID_HANDLE_VALUE)
        {
            do
            {
                wchar_t f[MAX_PATH];
                _snwprintf(f, MAX_PATH, L"%ls\\%ls", dir, fd.cFileName);
                f[MAX_PATH - 1] = 0;
                DeleteFileW(f);
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
    }
    return v;
}
static int kv_still(const wchar_t *root, const KvConf *c)
{
    int ok;
    EnterCriticalSection(&g_kb_cs);
    ok = !_wcsicmp(g_kb_want, root) && g_kv_want.on && g_kv_want.sig == c->sig;
    LeaveCriticalSection(&g_kb_cs);
    return ok;
}
static void kv_cache_save(const KvSet *s, const wchar_t *file)
{
    size_t len;
    char *b = kv_save(s, &len);
    if (b)
        write_atomic(file, b, len);
    free(b);
}
/* the server took the request and refused this text (too long, odd characters); everything else - no connection, a
   wrong key, no such model, overload - would hit the next text too */
static int kv_refused(const char *err)
{
    int st = strncmp(err, "HTTP ", 5) ? 0 : atoi(err + 5);
    return st == 400 || st == 413 || st == 422 || st == 500 || !strncmp(err, "the server's answer", 19);
}
/* passages without a cached vector are sent to the embeddings server, then the vectors of the installed index `kb`
   are installed. hash / todo: one per chunk; todo[i] is the passage text when it has no cached vector (taken).
   A passage the server refuses gets a vector of zeros (never found by meaning, the word search still has it); three
   in a row mean that the server is the problem. */
static void kv_embed(const wchar_t *root, const Kb *kb, int nc, const unsigned long long *hash, char **todo,
                     KvSet *cache, const wchar_t *file, const KvConf *c)
{
    static char last_err[200]; /* the same failure is reported once, not at every rescan */
    int need = 0, done = 0, saved = 0, at = 0, good = 0, row = 0, nskip = 0, stop = 0;
    int *skip = (int *)malloc((size_t)(nc ? nc : 1) * sizeof(int));
    DWORD tp = GetTickCount();
    char err[200] = "";
    float *m = NULL;
    for (int i = 0; i < nc; i++)
        need += todo[i] != NULL;
    while (skip && !stop && done < need && kv_still(root, c))
    {
        char *text[16];
        int idx[16], n = 0, dim = 0;
        float *out[16];
        while (n < 16 && at < nc)
        {
            if (todo[at])
                idx[n] = at, text[n++] = todo[at];
            at++;
        }
        if (!n)
            break;
        if (kv_request(c, text, n, KV_MAXTEXT, out, &dim, 180000, err, sizeof err))
        {
            for (int i = 0; i < n; i++)
            {
                stop |= !kv_add(cache, hash[idx[i]], out[i], dim);
                free(out[i]);
            }
            good += n;
            row = 0;
        }
        else
        { /* one input longer than the model takes fails the whole batch: one at a time, shorter when refused */
            stop = !kv_refused(err);
            for (int i = 0; i < n && !stop && kv_still(root, c); i++)
            {
                int ok = 0;
                for (size_t cut = KV_MAXTEXT; cut >= 750 && !ok && !stop; cut /= 2)
                    if (kv_request(c, &text[i], 1, cut, out, &dim, 180000, err, sizeof err))
                    {
                        ok = 1;
                        stop = !kv_add(cache, hash[idx[i]], out[0], dim);
                        free(out[0]);
                    }
                    else
                        stop = !kv_refused(err);
                if (ok)
                    good++, row = 0;
                else if (!stop)
                {
                    skip[nskip++] = idx[i];
                    stop = ++row == 3;
                }
            }
            if (!stop)
                err[0] = 0;
        }
        if (stop)
        {
            if (cache->dim && dim && dim != cache->dim)
            { /* another model behind the same address: the old vectors cannot be compared with its vectors */
                snprintf(err, sizeof err, "the server uses another embedding model now, the passages are read again");
                kv_free(cache);
                DeleteFileW(file);
                nskip = 0;
            }
            break;
        }
        done += n;
        if (done - saved >= 256 && done - saved >= cache->n / 4) /* the whole file is written: not too often */
        {
            saved = done;
            kv_cache_save(cache, file);
        }
        if (GetTickCount() - tp > 400)
        {
            tp = GetTickCount();
            kb_post("Meaning search: %d of %d passages ...", done, need);
        }
    }
    if (good && row < 3 && nskip)
    {
        float *zero = (float *)calloc((size_t)cache->dim, sizeof(float));
        for (int i = 0; zero && i < nskip; i++)
            kv_add(cache, hash[skip[i]], zero, cache->dim);
        free(zero);
    }
    else if (nskip && !err[0])
        snprintf(err, sizeof err, "the server refused the passages");
    free(skip);
    kv_sort(cache);
    if (cache->n > 2 * nc + 1000)
    {
        kv_drop_stale(cache, hash, nc);
        saved = -1;
    }
    if (cache->n && (need || saved < 0))
        kv_cache_save(cache, file);
    if (err[0])
    {
        g_kv_failed = GetTickCount();
        InterlockedExchange(&g_kv_wait, !g_kv_wait ? KV_RETRY_MS : g_kv_wait < 900000 ? g_kv_wait * 2 : 1800000);
        if (strcmp(err, last_err))
            kb_post("Meaning search: %.200s - the word search is used.", err);
        snprintf(last_err, sizeof last_err, "%s", err);
    }
    else
    {
        InterlockedExchange(&g_kv_wait, 0);
        last_err[0] = 0;
    }
    if (!cache->dim || !kv_still(root, c))
        return;
    m = (float *)calloc((size_t)nc * (size_t)cache->dim, sizeof(float));
    if (m)
    {
        int have = 0;
        float *old = NULL;
        for (int i = 0; i < nc; i++)
        {
            const float *v = kv_find(cache, hash[i]);
            if (v)
            {
                memcpy(m + (size_t)i * (size_t)cache->dim, v, (size_t)cache->dim * sizeof(float));
                have++;
            }
        }
        EnterCriticalSection(&g_kb_cs);
        if (g_kb == kb)
        {
            old = g_vec;
            g_vec = m;
            g_vec_kb = kb;
            g_vec_nc = nc;
            g_vec_dim = cache->dim;
            g_vec_sig = c->sig;
            g_vec_full = have == nc;
            m = NULL;
        }
        LeaveCriticalSection(&g_kb_cs);
        free(old);
        free(m);
        if (need && have == nc)
            kb_post("Meaning search ready: %d passages.", nc);
    }
}
/* the folder is still the one to index (not switched, feature not turned off) */
static int kb_wanted(const wchar_t *root)
{
    int ok;
    EnterCriticalSection(&g_kb_cs);
    ok = !_wcsicmp(g_kb_want, root);
    LeaveCriticalSection(&g_kb_cs);
    return ok;
}
static void kb_scan(const wchar_t *root)
{
    wchar_t dir[MAX_PATH], p[MAX_PATH];
    char *root8 = u_from(root);
    KbFile *fs = NULL;
    KbEnt *en;
    int nf = 0, cf = 0, ne = 0, changed = 0, done = 0, bad = 0;
    unsigned char *seen;
    Kb *nk = (Kb *)calloc(1, sizeof(Kb)), *old;
    SB man = {0};
    KvConf kc;
    DWORD t0 = GetTickCount(), tp = t0;
    data_path(L"kb", dir);
    CreateDirectoryW(dir, NULL);
    en = kb_manifest(dir, root8, &ne);
    if (en)
        qsort(en, (size_t)ne, sizeof(KbEnt), kb_ent_cmp);
    seen = (unsigned char *)calloc((size_t)ne + 1, 1);
    kb_walk(root, root, 0, &fs, &nf, &cf);
    qsort(fs, (size_t)nf, sizeof(KbFile), kb_file_cmp);
    sb_printf(&man, "llamac-kb 1\t%s\n", root8);
    for (int i = 0; i < nf; i++)
    { /* changed files first counted, for the progress line */
        KbEnt key, *e;
        key.rel = fs[i].rel;
        e = en ? (KbEnt *)bsearch(&key, en, (size_t)ne, sizeof(KbEnt), kb_ent_cmp) : NULL;
        if (e)
            seen[e - en] = 1;
        if (!e || e->size != fs[i].size || e->mtime != fs[i].mtime)
            changed++;
    }
    { /* nothing new, changed or gone since the index in use was built: keep it (no re-read of every cached text) */
        int gone = 0, keep;
        for (int i = 0; i < ne; i++)
            gone += !seen[i];
        EnterCriticalSection(&g_kb_cs);
        kc = g_kv_want;
        keep = g_kb && !_wcsicmp(g_kb_root, root) && !changed && !gone &&
               (!kc.on || (g_vec_kb == g_kb && g_vec_sig == kc.sig && g_vec_full) ||
                (g_kv_wait && GetTickCount() - g_kv_failed < (DWORD)g_kv_wait)); /* the server failed a moment ago */
        LeaveCriticalSection(&g_kb_cs);
        if (kc.on && InterlockedExchange(&g_kv_reset, 0))
        {
            _snwprintf(p, MAX_PATH, L"%ls\\vec-%016llx.bin", dir, kc.sig);
            p[MAX_PATH - 1] = 0;
            DeleteFileW(p);
            keep = 0;
        }
        if (keep)
            goto out;
    }
    for (int i = 0; i < nf; i++)
    {
        KbEnt key, *e;
        char id[17], *text = NULL;
        size_t len;
        key.rel = fs[i].rel;
        e = en ? (KbEnt *)bsearch(&key, en, (size_t)ne, sizeof(KbEnt), kb_ent_cmp) : NULL;
        if (!(i & 31) && !kb_wanted(root))
            goto out; /* folder switched or feature off: no manifest write, no cache deletion, no swap */
        kb_fid(fs[i].rel, id);
        _snwprintf(p, MAX_PATH, L"%ls\\%hs.txt", dir, id);
        p[MAX_PATH - 1] = 0;
        if (e && e->size == fs[i].size && e->mtime == fs[i].mtime)
        { /* unchanged: the cached text (state 1: nothing to index) */
            if (!e->st && !(text = (char *)read_file(p, &len)))
                e = NULL; /* the cache file is gone: read the file again */
            else if (text && G.ocr && doc_kind(fs[i].rel) == 1 && strstr(text, PDF_SCANNED) && !strstr(text, PDF_OCR_NOTE))
            { /* cached before OCR could read it */
                free(text);
                text = NULL;
                e = NULL;
            }
        }
        else
            e = NULL;
        if (!e)
        {
            unsigned char *b = read_file(fs[i].full, &len);
            if (b && doc_kind(fs[i].rel))
            {
                char err[300];
                text = doc_text(fs[i].rel, b, len, err, sizeof err);
                free(b);
            }
            else if (b && !fs_binary(b, len))
                text = (char *)b;
            else
                free(b);
            if (text && !write_file(p, text, strlen(text)))
                fs[i].size = -1; /* not cached: the size never matches, so it is read again next time */
            if (!text && doc_kind(fs[i].rel))
                bad++;
            done++;
            if (GetTickCount() - tp > 400)
            {
                tp = GetTickCount();
                kb_post("Knowledge folder: reading %d of %d new or changed files...", done, changed);
            }
        }
        sb_printf(&man, "%lld\t%lld\t%s\t%d\t%s\n", fs[i].size, fs[i].mtime, id, text ? 0 : 1, fs[i].rel);
        if (text)
            kb_add_doc(nk, fs[i].rel, text); /* takes the text */
    }
    for (int i = 0; i < ne; i++)
    { /* files gone from the folder: their cached text too */
        if (!seen[i] && !en[i].st)
        {
            _snwprintf(p, MAX_PATH, L"%ls\\%hs.txt", dir, en[i].id);
            p[MAX_PATH - 1] = 0;
            DeleteFileW(p);
        }
    }
    {
        wchar_t tmp[MAX_PATH];
        _snwprintf(p, MAX_PATH, L"%ls\\index.txt", dir);
        _snwprintf(tmp, MAX_PATH, L"%ls\\index.tmp", dir);
        p[MAX_PATH - 1] = tmp[MAX_PATH - 1] = 0;
        if (write_file(tmp, sbs(&man), man.n))
            MoveFileExW(tmp, p, MOVEFILE_REPLACE_EXISTING);
    }
    kb_index(nk); /* none (no memory, text of mostly unique tokens): searches read the text */
    {
        int nd = nk->nd, nc = nk->nc;
        double mb = nk->bytes / 1048576.0;
        unsigned long long *hash = NULL;
        char **todo = NULL;
        KvSet cache = {0};
        wchar_t vf[MAX_PATH];
        const Kb *installed = nk;
        if (kc.on && nc)
        { /* copied now: after the install the index is the UI thread's to replace */
            size_t len = 0;
            char *b;
            _snwprintf(vf, MAX_PATH, L"%ls\\vec-%016llx.bin", dir, kc.sig);
            vf[MAX_PATH - 1] = 0;
            b = (char *)read_file_max(vf, &len, 1ULL << 30);
            if (b)
                kv_load(&cache, b, len);
            free(b);
            hash = (unsigned long long *)calloc((size_t)nc, sizeof *hash);
            todo = (char **)calloc((size_t)nc, sizeof *todo);
            for (int i = 0; hash && todo && i < nc; i++)
            {
                char *t = kb_passage(nk, i);
                hash[i] = kv_hash(t, strlen(t));
                if (kv_find(&cache, hash[i]))
                    free(t);
                else
                    todo[i] = t;
            }
        }
        old = NULL;
        EnterCriticalSection(&g_kb_cs);
        if (!_wcsicmp(g_kb_want, root))
        { /* still wanted: install it */
            old = g_kb;
            g_kb = nk;
            g_vec_kb = NULL; /* the next index can get the address of the freed one */
            wcscpy(g_kb_root, root);
            nk = NULL;
        }
        LeaveCriticalSection(&g_kb_cs);
        kb_free(old);
        if (!nk)
            kb_post("Knowledge folder: %d documents, %d passages (%.1f MB of text)%s%s", nd, nc, mb,
                    bad ? ", some documents unreadable" : "", nf >= KB_MAXFILES ? ", file limit reached (20000)" : "");
        if (!nk && hash && todo)
            kv_embed(root, installed, nc, hash, todo, &cache, vf, &kc);
        for (int i = 0; todo && i < nc; i++)
            free(todo[i]);
        free(todo);
        free(hash);
        kv_free(&cache);
    }
out:
    kb_free(nk);
    for (int i = 0; i < ne; i++)
        free(en[i].rel);
    for (int i = 0; i < nf; i++)
    {
        free(fs[i].rel);
        free(fs[i].full);
    }
    free(fs);
    free(en);
    free(seen);
    free(man.p);
    free(root8);
}
static DWORD WINAPI kb_thread(LPVOID arg)
{
    (void)arg;
    for (;;)
    {
        wchar_t root[MAX_PATH];
        InterlockedExchange(&g_kb_again, 0);
        EnterCriticalSection(&g_kb_cs);
        wcscpy(root, g_kb_want);
        LeaveCriticalSection(&g_kb_cs);
        if (root[0])
            kb_scan(root);
        g_kb_done = GetTickCount();
        if (g_kb_again)
            continue;
        InterlockedExchange(&g_kb_running, 0);
        /* a request that came after the check above saw "running" and started nothing: take it */
        if (!g_kb_again || InterlockedExchange(&g_kb_running, 1))
            break;
    }
    return 0;
}

/* ---------- UI thread ---------- */
/* (re)index the knowledge folder in the background; a scan already running starts over when it is done */
static void kb_scan_async(void)
{
    wchar_t r[MAX_PATH];
    kb_lock_init();
    if (!G.kb || !G.kbdir[0])
        return;
    if (!kb_folder(r))
    {
        set_status("Knowledge folder not found - check Settings > Knowledge folder");
        return;
    }
    KvConf kc;
    kv_conf(&kc);
    EnterCriticalSection(&g_kb_cs);
    wcscpy(g_kb_want, r);
    g_kv_want = kc;
    LeaveCriticalSection(&g_kb_cs);
    InterlockedExchange(&g_kb_again, 1);
    if (!InterlockedExchange(&g_kb_running, 1))
    {
        HANDLE h = CreateThread(NULL, 0, kb_thread, NULL, 0, NULL);
        if (h)
            CloseHandle(h);
        else
            InterlockedExchange(&g_kb_running, 0);
    }
}
static DWORD g_kv_qfail; /* tick of the last message whose vector could not be got (UI thread), 0 = none */
/* Settings OK: index the (new) folder, or drop the index when the feature is off */
static void kb_settings_apply(void)
{
    kb_lock_init();
    InterlockedExchange(&g_kv_wait, 0); /* try the server again now */
    g_kv_qfail = 0;
    if (!G.kb || !G.kbdir[0] || !G.kbemb)
    {
        float *v;
        EnterCriticalSection(&g_kb_cs);
        v = g_vec;
        g_vec = NULL;
        g_vec_kb = NULL;
        g_vec_nc = g_vec_full = 0;
        LeaveCriticalSection(&g_kb_cs);
        free(v);
    }
    if (G.kb && G.kbdir[0])
        kb_scan_async();
    else
    {
        Kb *old;
        EnterCriticalSection(&g_kb_cs);
        old = g_kb;
        g_kb = NULL;
        g_kb_root[0] = 0;
        g_kb_want[0] = 0; /* a scan still running stops and installs nothing */
        LeaveCriticalSection(&g_kb_cs);
        kb_free(old);
    }
}
static void kb_att_name(const Kb *k, int chunk, char *name, size_t ns)
{
    const KbChunk *c = &k->c[chunk];
    snprintf(name, ns, "knowledge: %.240s, line %d", k->d[c->doc].path, c->line);
}
/* the passage is already attached to an earlier message of this branch: it is in the context, do not send it twice
   (one left out by compression, Att.elided, is not in the context: it may be attached again) */
static int kb_att_on_path(const Conv *cv, int u, const char *name)
{
    for (int p = cv->n[u].parent; p >= 0; p = cv->n[p].parent)
        for (int a = 0; a < cv->n[p].na; a++)
            if (cv->n[p].att[a].kind == ATT_TEXT && !cv->n[p].att[a].elided && !strcmp(cv->n[p].att[a].name, name))
                return 1;
    return 0;
}
/* do_send: the passages that match the message are attached to it (stored with it, so a regenerate or a later
   request sends the same text and the server's prompt cache stays valid). The message is searched alone; when that
   attaches nothing and the message is a follow-up (kb_is_followup: "what if that fails?" names no topic), it is
   searched again together with the previous user message. Passages already attached earlier in the branch are
   skipped. Returns how many were attached. */
static int kb_attach(Conv *cv, int u, const char *text)
{
    KbHit h[2][KB_MAXHITS];
    wchar_t r[MAX_PATH];
    int nh[2] = {0, 0}, n = 0, top = G.kbtop > 0 ? (G.kbtop < KB_MAXHITS ? G.kbtop : KB_MAXHITS) : 4, used[2 * KB_MAXHITS], nu = 0;
    const char *prev = NULL;
    char *both = NULL;
    if (!G.kb || !G.kbdir[0] || !text || !*text || (*text == '/' && !g_send_literal) || !cv || u < 0 || u >= cv->cnt)
        return 0;
    kb_lock_init();
    if (!g_kb_running && (!g_kb_done || GetTickCount() - g_kb_done > KB_RESCAN_MS))
        kb_scan_async(); /* picks up new and changed files for the next message */
    if (!kb_folder(r))
        return 0;
    for (int p = cv->n[u].parent; p >= 0 && !prev; p = cv->n[p].parent)
        if (cv->n[p].role == ROLE_USER && cv->n[p].content && cv->n[p].content[0] && cv->n[p].content[0] != '/')
            prev = cv->n[p].content;
    g_send_note[0] = 0;
    if (prev)
    { /* the current message first: its words come first within the query's word limit */
        SB q = {0};
        sb_puts(&q, text);
        sb_puts(&q, "\n");
        sb_add(&q, prev, strlen(prev) < 4000 ? strlen(prev) : 4000);
        both = q.p;
    }
    KvConf kc;
    float *qv = NULL;
    int qdim = 0, rescan = 0;
    kv_conf(&kc);
    if (kc.on)
    { /* the message's vector, asked for now (a short wait); a follow-up is embedded with the message before it */
        int ready;
        EnterCriticalSection(&g_kb_cs);
        ready = g_vec && g_vec_kb == g_kb && g_vec_sig == kc.sig && !_wcsicmp(g_kb_root, r);
        LeaveCriticalSection(&g_kb_cs);
        if (ready && g_kv_qfail && GetTickCount() - g_kv_qfail < 60000) /* a send must not wait for it every time */
            snprintf(g_send_note, sizeof g_send_note, "Meaning search: the server failed a moment ago, word search used.");
        else if (ready)
        {
            char *q = (char *)(both && kb_is_followup(text) ? both : text), err[120] = "";
            g_kv_qfail = 0;
            if (!kv_request(&kc, &q, 1, KV_MAXTEXT, &qv, &qdim, 8000, err, sizeof err))
            {
                g_kv_qfail = GetTickCount() | 1;
                snprintf(g_send_note, sizeof g_send_note, "Meaning search failed (%s): word search used.", err);
            }
        }
    }
    EnterCriticalSection(&g_kb_cs);
    if (g_kb && !_wcsicmp(g_kb_root, r))
    {
        /* more candidates than needed: some may be attached already */
        nh[0] = kb_search(g_kb, text, h[0], KB_MAXHITS, KB_MINCOV);
        for (int s = 0; s < 2; s++)
        {
            if (s == 1)
            { /* a follow-up that found nothing new by itself: search it together with the previous message */
                if (n || !both || !kb_is_followup(text))
                    break;
                nh[1] = kb_search(g_kb, both, h[1], KB_MAXHITS, KB_MINCOV2);
            }
            int found[2 * KB_MAXHITS], nfound = nh[s];
            for (int i = 0; i < nh[s]; i++)
                found[i] = h[s][i].chunk;
            if (!s && qv && g_vec && g_vec_kb == g_kb && g_vec_dim == qdim && g_vec_nc == g_kb->nc)
            { /* the passages found by meaning join the ones found by words */
                int lex[KB_MAXHITS], sem[KB_MAXHITS], ns;
                double best = 0;
                memcpy(lex, found, sizeof(int) * (size_t)nh[0]);
                ns = kv_top(g_vec, g_vec_nc, qdim, qv, (G.kbsim > 0 ? G.kbsim : 50) / 100.0, sem, KB_MAXHITS, &best);
                nfound = kv_merge(lex, nh[0], sem, ns, found, 2 * KB_MAXHITS);
                snprintf(g_send_note, sizeof g_send_note, "Knowledge by meaning: best similarity %d%%.", (int)(best * 100 + 0.5));
            }
            else if (!s && qv && g_vec && g_vec_kb == g_kb && g_vec_dim != qdim)
            {
                snprintf(g_send_note, sizeof g_send_note, "The embeddings server uses another model now: reading the passages again.");
                InterlockedExchange(&g_kv_reset, 1);
                rescan = 1;
            }
            for (int i = 0; i < nfound && n < top; i++)
            {
                char name[300], *ps;
                int c = found[i], dup = 0;
                for (int j = 0; j < nu && !dup; j++)
                    dup = used[j] == c;
                if (dup)
                    continue;
                used[nu++] = c;
                kb_att_name(g_kb, c, name, sizeof name);
                if (kb_att_on_path(cv, u, name))
                    continue;
                ps = kb_passage(g_kb, c);
                att_add(&cv->n[u], ATT_TEXT, name, ps, "text/plain");
                free(ps);
                n++;
            }
        }
    }
    LeaveCriticalSection(&g_kb_cs);
    if (rescan)
        kb_scan_async();
    free(qv);
    free(both);
    return n;
}

/* a click on "knowledge: file, line" under a message (codeblocks.h link act 6): the passage as it was attached, its
   document, or the document's folder. The menu's message loop can change the shown chat: everything is copied first */
static void shell_show(HWND owner, const wchar_t *full) /* the file selected in an Explorer window */
{
    wchar_t ex[MAX_PATH + 16], arg[MAX_PATH + 16];
    UINT l = GetWindowsDirectoryW(ex, MAX_PATH);
    if (!l || l >= MAX_PATH)
        return;
    wcscat(ex, L"\\explorer.exe");
    _snwprintf(arg, MAX_PATH + 16, L"/select,\"%ls\"", full); /* a Windows path holds no quote */
    arg[MAX_PATH + 15] = 0;
    ShellExecuteW(owner, L"open", ex, arg, NULL, SW_SHOWNORMAL);
}
static void kb_src_menu(int node, int att)
{
    enum { S_TEXT = 1, S_OPEN, S_SHOW };
    char rel[300], *name, *text;
    wchar_t root[MAX_PATH], full[MAX_PATH] = L"", *wr;
    int found = 0, cmd, n;
    HMENU m;
    POINT pt;
    if (!cur || node < 0 || node >= cur->cnt || att < 0 || att >= cur->n[node].na ||
        !kb_att_path(cur->n[node].att[att].name, rel, sizeof rel))
        return;
    name = xstrdup(cur->n[node].att[att].name);
    text = xstrdup(cur->n[node].att[att].data ? cur->n[node].att[att].data : "");
    wr = w_from(rel);
    for (wchar_t *q = wr; *q; q++)
        if (*q == L'/')
            *q = L'\\';
    if (kb_folder(root))
    {
        n = _snwprintf(full, MAX_PATH, L"%ls%ls%ls", root, root[wcslen(root) - 1] == L'\\' ? L"" : L"\\", wr);
        if (n > 0 && n < MAX_PATH)
        {
            DWORD at = GetFileAttributesW(full);
            found = at != INVALID_FILE_ATTRIBUTES && !(at & FILE_ATTRIBUTE_DIRECTORY);
        }
    }
    free(wr);
    m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, S_TEXT, L"Show the passage");
    AppendMenuW(m, MF_STRING | (found && kb_open_ok(rel) ? 0 : MF_GRAYED), S_OPEN,
                !found ? L"Open the document  (not in the knowledge folder)" : kb_open_ok(rel) ? L"Open the document" : L"Open the document  (for this file type, use Explorer)");
    AppendMenuW(m, MF_STRING | (found ? 0 : MF_GRAYED), S_SHOW, L"Show it in Explorer");
    GetCursorPos(&pt);
    cmd = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, owner_wnd(), NULL);
    DestroyMenu(m);
    if (cmd == S_TEXT)
    {
        wchar_t *t = w_from(name);
        show_text(t, text);
        free(t);
    }
    else if (cmd == S_OPEN)
    {
        if ((INT_PTR)ShellExecuteW(owner_wnd(), L"open", full, NULL, NULL, SW_SHOWNORMAL) <= 32)
            set_status("Windows could not open the document (no program for this file type?)");
    }
    else if (cmd == S_SHOW)
        shell_show(owner_wnd(), full);
    free(name);
    free(text);
}

#endif /* LLAMAC_KB_UI_H */
