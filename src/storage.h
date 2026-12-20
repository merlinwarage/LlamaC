/* storage.h - Data dir, settings (API key protected with DPAPI) and per-chat persistence */
#ifndef LLAMAC_STORAGE_H
#define LLAMAC_STORAGE_H

/* ---------- persistence ---------- */
static void data_path(const wchar_t *file, wchar_t *out)
{
    _snwprintf(out, MAX_PATH, L"%ls\\%ls", dataDir, file);
    out[MAX_PATH - 1] = 0;
}
static int dir_writable(const wchar_t *dir)
{
    wchar_t t[MAX_PATH];
    _snwprintf(t, MAX_PATH, L"%ls\\.probe", dir);
    t[MAX_PATH - 1] = 0;
    HANDLE f = CreateFileW(t, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (f == INVALID_HANDLE_VALUE)
        return 0;
    CloseHandle(f);
    return 1;
}
/* data folder: <exe folder>\data if writable, else %APPDATA%\llamac, else %TEMP%\llamac */
static void init_data_dir(void)
{
    wchar_t base[MAX_PATH], p[MAX_PATH];
    GetModuleFileNameW(NULL, base, MAX_PATH);
    wchar_t *s = wcsrchr(base, L'\\');
    if (s)
        *s = 0;
    _snwprintf(p, MAX_PATH, L"%ls\\data", base);
    p[MAX_PATH - 1] = 0;
    CreateDirectoryW(p, NULL);
    if (dir_writable(p))
    {
        wcscpy(dataDir, p);
        return;
    }
    if (GetEnvironmentVariableW(L"APPDATA", base, MAX_PATH))
    {
        _snwprintf(p, MAX_PATH, L"%ls\\llamac", base);
        p[MAX_PATH - 1] = 0;
        CreateDirectoryW(p, NULL);
        if (dir_writable(p))
        {
            wcscpy(dataDir, p);
            return;
        }
    }
    GetTempPathW(MAX_PATH, base);
    _snwprintf(p, MAX_PATH, L"%ls\\llamac", base);
    p[MAX_PATH - 1] = 0;
    CreateDirectoryW(p, NULL);
    wcscpy(dataDir, p);
#ifndef LLAMAC_TOOLTEST /* --tool / --run (eval) never show a dialog */
    { /* the last resort: Windows' cleanup may empty it, so say so at every start that lands here */
        wchar_t m[MAX_PATH + 400];
        _snwprintf(m, MAX_PATH + 400, L"LlamaC cannot write in the data folder next to llamac.exe or in %%APPDATA%%, so your chats and settings "
                                     L"are kept in the temporary folder:\n\n%ls\n\nWindows may clean that folder. Move llamac.exe to a folder you can "
                                     L"write to (and copy what is in this folder into its data folder).", p);
        m[MAX_PATH + 399] = 0;
        MessageBoxW(NULL, m, L"LlamaC", MB_OK | MB_ICONWARNING);
    }
#endif
}
/* the last save failure, for the exit check (WM_CLOSE asks before closing: the status line is gone a moment later) */
static char g_save_err[500];
static void save_note(const char *m)
{
    snprintf(g_save_err, sizeof g_save_err, "%s", m);
    set_status(m);
}
static void save_fail(const char *what)
{
    char b[500];
    DWORD e = GetLastError();
    char *d = u_from(dataDir);
    snprintf(b, sizeof b, "Could not save %s (Windows error %lu) in %s", what, e, d);
    free(d);
    save_note(b);
}
/* write <path>.tmp, then replace <path>: a crash or full disk never leaves a half-written file */
static int write_atomic(const wchar_t *path, const char *d, size_t n)
{
    wchar_t tmp[MAX_PATH + 8];
    int tn = _snwprintf(tmp, MAX_PATH + 8, L"%ls.tmp", path);
    if (tn < 0 || tn >= MAX_PATH + 8)
        return 0; /* a cut name would be another file */
    if (!write_file(tmp, d, n))
    {
        DeleteFileW(tmp);
        return 0;
    }
    if (MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return 1;
    DeleteFileW(tmp);
    return 0;
}

/* ---------- API key: Windows DPAPI (bound to this Windows user; useless if the data folder is copied elsewhere) ---------- */
static const char DPAPI_ENT[] = "llamac-key-v1";
static char *dpapi_enc(const char *plain)
{
    DATA_BLOB in, ent, out;
    char *s;
    in.pbData = (BYTE *)plain;
    in.cbData = (DWORD)strlen(plain);
    ent.pbData = (BYTE *)DPAPI_ENT;
    ent.cbData = (DWORD)(sizeof DPAPI_ENT - 1);
    if (!CryptProtectData(&in, L"llamac API key", &ent, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &out))
        return NULL;
    s = b64(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return s;
}
static int dpapi_dec(const char *text, char *dst, size_t cap)
{
    DWORD n = 0;
    BYTE *bin;
    DATA_BLOB in, ent, out;
    int ok;
    size_t m;
    if (!CryptStringToBinaryA(text, 0, CRYPT_STRING_BASE64, NULL, &n, NULL, NULL) || !n)
        return 0;
    bin = (BYTE *)malloc(n);
    if (!CryptStringToBinaryA(text, 0, CRYPT_STRING_BASE64, bin, &n, NULL, NULL))
    {
        free(bin);
        return 0;
    }
    in.pbData = bin;
    in.cbData = n;
    ent.pbData = (BYTE *)DPAPI_ENT;
    ent.cbData = (DWORD)(sizeof DPAPI_ENT - 1);
    ok = CryptUnprotectData(&in, NULL, &ent, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &out);
    free(bin);
    if (!ok)
        return 0;
    m = out.cbData < cap - 1 ? out.cbData : cap - 1;
    memcpy(dst, out.pbData, m);
    dst[m] = 0;
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return 1;
}
static void prof_base_put(Cfg *g); /* presets.h: the global values of what a chat's prompt can set */
static void cfg_save(void)
{
    wchar_t p[MAX_PATH];
    Cfg *g2 = (Cfg *)malloc(sizeof *g2);
    char *t;
    SB o = {0};
    data_path(L"settings.v2.txt", p);
    memcpy(g2, &G, sizeof *g2);
    prof_base_put(g2); /* G holds the shown chat's prompt values: the file keeps the global ones */
    g2->key[0] = 0; /* never written in clear text */
    t = cfg_serialize(g2);
    free(g2);
    sb_puts(&o, t);
    free(t);
    if (G.key[0])
    {
        char *e = dpapi_enc(G.key);
        if (e)
        {
            sb_puts(&o, "keyenc=");
            sb_puts(&o, e);
            sb_putc(&o, '\n');
            free(e);
        }
        else
            save_note("Could not encrypt the API key with Windows DPAPI - it was NOT saved");
    }
    if (G.keys[0])
    { /* the keys of every server URL, one encrypted blob */
        char *e = dpapi_enc(G.keys);
        if (e)
        {
            sb_puts(&o, "keysenc=");
            sb_puts(&o, e);
            sb_putc(&o, '\n');
            free(e);
        }
        else
            save_note("Could not encrypt the API keys with Windows DPAPI - they were NOT saved");
    }
    if (!write_atomic(p, sbs(&o), o.n))
        save_fail("settings");
    free(o.p);
}

/* ---------- chats: one file per conversation (data\chats\<id>.json); only changed chats are rewritten ---------- */
static int g_legacy; /* chats.json (single-file format of <= 1.5.x) was loaded and still has to be migrated */
static void chats_dir(wchar_t *out)
{
    _snwprintf(out, MAX_PATH, L"%ls\\chats", dataDir);
    out[MAX_PATH - 1] = 0;
}
static void conv_file(const Conv *c, wchar_t *out)
{
    wchar_t id[48];
    int k = 0;
    for (const char *p = c->id; *p && k < 44; p++)
        id[k++] = (isalnum((unsigned char)*p) || *p == '-' || *p == '_') ? (wchar_t)*p : L'_';
    id[k] = 0;
    _snwprintf(out, MAX_PATH, L"%ls\\chats\\%ls.json", dataDir, id);
    out[MAX_PATH - 1] = 0;
}
/* a chat file can be much larger than other files (base64 images and audio): 100 MB, the limit of read_file, made a
   chat with ~25 screenshots disappear at the next start without a word. Larger files are still saved (nothing is
   lost) but cannot be loaded again: the user is told when that happens. */
#define CHAT_MAX_BYTES (1024ULL * 1024 * 1024)
static SB g_load_fail; /* "file (reason)\n" for chat files that could not be loaded at start-up */
static int g_load_nfail, g_big_warned;
static void load_fail_note(const wchar_t *file, const char *why)
{
    char *f = u_from(file);
    if (g_load_nfail < 12)
        sb_printf(&g_load_fail, "%s (%s)\n", f, why);
    g_load_nfail++;
    free(f);
}
/* WM_APP_INIT: the chats that are not in the list, and where their files are */
static void load_fail_show(void)
{
    SB m = {0};
    char *d;
    wchar_t *w;
    if (!g_load_nfail)
        return;
    d = u_from(dataDir);
    sb_printf(&m, "%d chat file%s could not be loaded and %s not in the chat list:\n\n", g_load_nfail, g_load_nfail > 1 ? "s" : "",
              g_load_nfail > 1 ? "are" : "is");
    sb_puts(&m, sbs(&g_load_fail));
    if (g_load_nfail > 12)
        sb_printf(&m, "... and %d more\n", g_load_nfail - 12);
    sb_puts(&m, "\nThe files were not changed. They are in ");
    sb_puts(&m, d);
    sb_puts(&m, "\\chats");
    w = w_from(sbs(&m));
    MessageBoxW(owner_wnd(), w, L"llamac - chats not loaded", MB_OK | MB_ICONWARNING);
    free(w);
    free(m.p);
    free(d);
    free(g_load_fail.p);
    memset(&g_load_fail, 0, sizeof g_load_fail);
    g_load_nfail = 0;
}
static int save_one(Conv *c)
{
    wchar_t p[MAX_PATH], d[MAX_PATH];
    SB s = {0};
    int ok;
    chats_dir(d);
    CreateDirectoryW(d, NULL);
    conv_json(&s, c);
    conv_file(c, p);
    ok = write_atomic(p, sbs(&s), s.n);
    if (ok && s.n > CHAT_MAX_BYTES && !g_big_warned)
    { /* saved, but too large to be loaded again: say so while the user can still remove attachments */
        g_big_warned = 1;
        set_status("This chat is over 1 GB (attachments): it is saved, but could not be loaded after a restart. "
                   "Remove large attachments or continue in a new chat.");
    }
    free(s.p);
    if (ok)
        c->dirty = 0;
    return ok;
}
/* 1 = the chat's file is gone (or was never written); 0 = it is still there and the chat comes back at the next start */
static int conv_file_delete(const Conv *c)
{
    wchar_t p[MAX_PATH];
    conv_file(c, p);
    return DeleteFileW(p) || GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND;
}
/* The chat being viewed and the chat being generated are the only ones that can have changed. */
static void save_all(void)
{
    int fail = 0;
    if (cur)
        cur->dirty = 1;
    if (genConv)
        genConv->dirty = 1;
    for (int i = 0; i < nconv; i++)
        if (convs[i]->dirty && !save_one(convs[i]))
            fail = 1;
    if (fail)
    {
        save_fail("chats");
        return;
    }
    if (g_legacy)
    { /* every chat now has its own file: retire the old single file (kept as a backup) */
        wchar_t a[MAX_PATH], b[MAX_PATH];
        data_path(L"chats.json", a);
        data_path(L"chats.json.bak", b);
        if (MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING))
            g_legacy = 0;
    }
}
static void convs_add(Conv *c)
{
    convs = (Conv **)realloc(convs, (size_t)(nconv + 1) * sizeof *convs);
    convs[nconv++] = c;
    c->dirty = 1;
    gid_touch();
}
static void load_conv_json(const char *text)
{
    J *r = json_parse(text);
    Conv *c = r ? conv_from_json(r, 0) : NULL;
    if (c)
        convs_add(c);
    j_free(r);
}
/* ---------- chat loading: start-up reads only the newest chat file; the rest are read and parsed on a thread and
   handed to the UI thread in batches (WM_APP_CHATS -> conv_ui.h chats_take), which alone adds them to convs. A cold
   start once took ~10 s with every chat read before the window showed. ---------- */
typedef struct ChatFile
{
    wchar_t name[MAX_PATH];
    unsigned long long t; /* last write time: newest first */
} ChatFile;
#define CHAT_BATCH 32
typedef struct ChatBatch
{
    int n, nf, done;
    Conv *v[CHAT_BATCH];
    int vf[CHAT_BATCH]; /* v[i] came from g_cl_files[vf[i]] (still allocated when the batch is taken) */
    struct
    {
        wchar_t name[MAX_PATH];
        const char *why;
    } f[8];
} ChatBatch;
static ChatFile *g_cl_files;
static int g_cl_n, g_cl_next, g_cl_found;
static volatile LONG g_chats_loading; /* 1 while the loader runs: the chat list is not complete yet */
static int chatfile_newer(const void *a, const void *b)
{
    unsigned long long x = ((const ChatFile *)a)->t, y = ((const ChatFile *)b)->t;
    return x < y ? 1 : x > y ? -1 : 0;
}
/* reads and parses one chat file (any thread: no shared state); *out NULL -> the reason */
static const char *chat_file_load(const wchar_t *name, Conv **out)
{
    wchar_t fp[MAX_PATH];
    size_t len = 0;
    unsigned char *b;
    *out = NULL;
    _snwprintf(fp, MAX_PATH, L"%ls\\chats\\%ls", dataDir, name);
    fp[MAX_PATH - 1] = 0;
    if ((b = read_file_max(fp, &len, CHAT_MAX_BYTES)) == NULL)
        return len > CHAT_MAX_BYTES ? "larger than 1 GB" : "cannot be read or not enough memory";
    {
        J *r = json_parse((char *)b);
        *out = r ? conv_from_json(r, 0) : NULL;
        j_free(r);
    }
    free(b);
    return *out ? NULL : len ? "not a valid chat file - damaged?" : "empty file";
}
static ChatBatch *chats_batch(void)
{
    ChatBatch *b;
    while ((b = (ChatBatch *)calloc(1, sizeof *b)) == NULL)
        Sleep(50); /* out of memory for a moment: the chats must still arrive */
    return b;
}
/* hands a batch to the UI thread; a full message queue is waited out, a closed window frees it */
static void chats_post(HWND to, ChatBatch *b)
{
    while (!PostMessageW(to, WM_APP_CHATS, 0, (LPARAM)b))
    {
        if (!IsWindow(to))
        {
            for (int i = 0; i < b->n; i++)
                conv_free(b->v[i]);
            free(b);
            return;
        }
        Sleep(20);
    }
}
static DWORD WINAPI chats_loader(LPVOID arg)
{
    HWND to = (HWND)arg;
    ChatBatch *b = chats_batch();
    DWORD t0 = GetTickCount();
    for (int i = g_cl_next; i < g_cl_n; i++)
    {
        Conv *c;
        const char *why = chat_file_load(g_cl_files[i].name, &c);
        if (c)
        {
            b->vf[b->n] = i;
            b->v[b->n++] = c;
        }
        else
        {
            wcscpy(b->f[b->nf].name, g_cl_files[i].name);
            b->f[b->nf++].why = why;
        }
        if (b->n == CHAT_BATCH || b->nf == 8 || GetTickCount() - t0 > 150)
        { /* hand over what is ready: the list fills while the rest loads */
            chats_post(to, b);
            b = chats_batch();
            t0 = GetTickCount();
        }
    }
    b->done = 1;
    chats_post(to, b);
    return 0;
}
/* WM_APP_INIT: the other chat files, in the background */
static void chats_load_start(HWND to)
{
    HANDLE th;
    if (g_cl_next >= g_cl_n)
        return;
    g_chats_loading = 1;
    th = CreateThread(NULL, 0, chats_loader, to, 0, NULL);
    if (th)
        CloseHandle(th);
    else
        chats_loader(to); /* no thread: read them all now; the batches still arrive through chats_take */
}
static void load_all(void)
{
    wchar_t p[MAX_PATH], pat[MAX_PATH];
    size_t len;
    unsigned char *b;
    int migrate_key = 0;
    data_path(L"settings.v2.txt", p);
    if ((b = read_file(p, &len)) != NULL)
    {
        char enc[2048] = "", *encs = NULL;
        char *k = strstr((char *)b, "keysenc=");
        while (k && k != (char *)b && k[-1] != '\n')
            k = strstr(k + 1, "keysenc=");
        if (k)
            encs = xstrndup(k + 8, strcspn(k + 8, "\r\n")); /* longer than enc[]: copied before cfg_parse too */
        k = strstr((char *)b, "keyenc=");
        while (k && k != (char *)b && k[-1] != '\n')
            k = strstr(k + 1, "keyenc=");
        if (k)
        {
            size_t n = strcspn(k + 7, "\r\n");
            if (n < sizeof enc)
            {
                memcpy(enc, k + 7, n);
                enc[n] = 0;
            }
        }
        cfg_parse(&G, (char *)b); /* destroys the buffer: 'enc' was copied first */
        if (enc[0])
        {
            if (!dpapi_dec(enc, G.key, sizeof G.key))
                G.key[0] = 0; /* other Windows user or machine: the key has to be entered again */
        }
        else if (G.key[0])
            migrate_key = 1; /* plain-text key from an older version: re-save it encrypted */
        if (key_clean(G.key))
            migrate_key = 1; /* invisible characters pasted with the key: save it cleaned */
        if (encs && !dpapi_dec(encs, G.keys, sizeof G.keys))
            G.keys[0] = 0; /* other Windows user or machine */
        free(encs);
        if (G.key[0] && G.url[0])
        { /* the key in use belongs to the URL in use (also: the one key of a version before per-URL keys) */
            char have[256];
            if (!keymap_get(G.keys, G.url, have, sizeof have) || strcmp(have, G.key))
            {
                keymap_set(G.keys, sizeof G.keys, G.url, G.key);
                migrate_key = 1;
            }
        }
        free(b);
    }
    if (migrate_key)
        cfg_save();

    _snwprintf(pat, MAX_PATH, L"%ls\\chats\\*.json", dataDir); /* bounded: a long data folder could overrun with wcscat */
    pat[MAX_PATH - 1] = 0;
    {
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW(pat, &fd);
        int cap = 0, nf = 0, i;
        if (h != INVALID_HANDLE_VALUE)
        {
            do
            {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                    continue;
                if (nf == cap)
                {
                    cap = cap ? cap * 2 : 64;
                    g_cl_files = (ChatFile *)realloc(g_cl_files, (size_t)cap * sizeof *g_cl_files);
                }
                wcsncpy(g_cl_files[nf].name, fd.cFileName, MAX_PATH - 1);
                g_cl_files[nf].name[MAX_PATH - 1] = 0;
                g_cl_files[nf].t = ((unsigned long long)fd.ftLastWriteTime.dwHighDateTime << 32) | fd.ftLastWriteTime.dwLowDateTime;
                nf++;
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        g_cl_found = nf;
        if (nf)
            qsort(g_cl_files, (size_t)nf, sizeof *g_cl_files, chatfile_newer);
        /* the newest file now (the chat shown first); the rest by chats_load_start once the window is up */
        for (i = 0; i < nf && !nconv; i++)
        {
            Conv *c;
            const char *why = chat_file_load(g_cl_files[i].name, &c);
            if (c)
            {
                convs_add(c);
                c->dirty = 0;
            }
            else
                load_fail_note(g_cl_files[i].name, why);
        }
        g_cl_next = i;
        g_cl_n = nf;
    }
    data_path(L"chats.json", p);
    if (!nconv && (b = read_file_max(p, &len, CHAT_MAX_BYTES)) != NULL) /* no chat loaded: every file was tried */
    { /* first start after updating from the single-file format */
        J *r = json_parse((char *)b);
        if (r && r->t == J_ARR)
        {
            for (J *e = r->child; e; e = e->next)
            {
                Conv *c = conv_from_json(e, 0);
                if (c)
                    convs_add(c); /* dirty: gets its own file on the first save */
            }
            g_legacy = 1;
        }
        j_free(r);
        free(b);
    }
}

#endif /* LLAMAC_STORAGE_H */
