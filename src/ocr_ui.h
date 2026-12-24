/* ocr_ui.h - scanned PDFs: hooks Windows OCR (pdfocr.h) into doc_text (docs.h). Settings: ocr, ocrlang.
   The recognition runs on a thread of its own (its COM mode must not depend on the caller's); the UI thread keeps
   painting while it waits, with the windows disabled. */
#ifndef LLAMAC_OCR_UI_H
#define LLAMAC_OCR_UI_H

#define OCR_MAXPAGES 50

typedef struct
{
    const unsigned char *pdf;
    size_t len;
    wchar_t lang[32];
    volatile LONG page, of; /* progress, read by the waiting thread */
    int pages, total;
    char *text;
    char err[300];
} OcrJob;

static void ocr_progress(int i, int of, void *arg)
{
    OcrJob *j = (OcrJob *)arg;
    InterlockedExchange(&j->of, of);
    InterlockedExchange(&j->page, i);
}
static DWORD WINAPI ocr_thread(LPVOID arg)
{
    OcrJob *j = (OcrJob *)arg;
    j->text = pdf_ocr(j->pdf, j->len, j->lang, OCR_MAXPAGES, &j->pages, &j->total, ocr_progress, j, NULL, j->err, sizeof j->err);
    return 0;
}
/* waits for t, saying which page is read */
static void ocr_wait_thread(HANDLE t, OcrJob *j)
{
    int ui = GetWindowThreadProcessId(hMain, NULL) == GetCurrentThreadId(), was_main = 0, was_panel = 0;
    LONG shown = 0;
    HWND focus = ui ? GetFocus() : NULL;
    if (ui)
    { /* no input meanwhile: a second send or drop would run inside this one */
        was_main = !EnableWindow(hMain, FALSE);
        if (hPanel)
            was_panel = !EnableWindow(hPanel, FALSE);
    }
    for (;;)
    {
        DWORD w = ui ? MsgWaitForMultipleObjects(1, &t, FALSE, 200, QS_ALLINPUT) : WaitForSingleObject(t, 500);
        LONG p = j->page;
        if (w == WAIT_OBJECT_0)
            break;
        if (p != shown)
        {
            char st[120];
            shown = p;
            snprintf(st, sizeof st, "Scanned PDF: reading page %ld of %ld (OCR) ...", p, j->of);
            if (ui)
                set_status(st);
            else
                post_msg(MSG_STATUS, st);
        }
        if (ui)
        {
            MSG m;
            while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE))
            {
                if (m.message == WM_QUIT)
                {
                    PostQuitMessage((int)m.wParam); /* for the main loop, once the page is done */
                    WaitForSingleObject(t, INFINITE);
                    return;
                }
                TranslateMessage(&m);
                DispatchMessageW(&m);
            }
        }
    }
    if (ui)
    {
        if (was_main)
            EnableWindow(hMain, TRUE);
        if (was_panel)
            EnableWindow(hPanel, TRUE);
        if (focus && IsWindow(focus) && GetFocus() != focus && GetAncestor(focus, GA_ROOT) == GetActiveWindow())
            SetFocus(focus); /* disabling its window took it away */
        if (shown)
            set_status("");
    }
}
/* the last results: read_file pages through a long text with one call per part, and each call reads the PDF again */
#define OCR_KEEP 4
#define OCR_KEEP_MS 120000 /* an error or a remark (a language can be installed meanwhile) */
static struct
{
    unsigned long long hash;
    size_t len;
    wchar_t lang[32];
    char *text; /* NULL: err says why there is none */
    char err[300];
    DWORD at;
    int brief;
} g_ocr_keep[OCR_KEEP];
static int g_ocr_next;
static SRWLOCK g_ocr_lk = SRWLOCK_INIT;

/* 1 = known: *out (malloc'd, may be NULL) and err */
static int ocr_kept(unsigned long long hash, size_t len, const wchar_t *lang, char **out, char *err, size_t es)
{
    int found = 0;
    AcquireSRWLockShared(&g_ocr_lk);
    for (int i = 0; i < OCR_KEEP && !found; i++)
        if (g_ocr_keep[i].len == len && g_ocr_keep[i].hash == hash && !wcscmp(g_ocr_keep[i].lang, lang) &&
            (!g_ocr_keep[i].brief || GetTickCount() - g_ocr_keep[i].at < OCR_KEEP_MS))
        {
            found = 1;
            *out = g_ocr_keep[i].text ? xstrdup(g_ocr_keep[i].text) : NULL;
            if (!*out)
                snprintf(err, es, "%s", g_ocr_keep[i].err);
        }
    ReleaseSRWLockShared(&g_ocr_lk);
    return found;
}
static void ocr_keep(unsigned long long hash, size_t len, const wchar_t *lang, const char *text, const char *err, int brief)
{
    AcquireSRWLockExclusive(&g_ocr_lk);
    int i = g_ocr_next++ % OCR_KEEP;
    free(g_ocr_keep[i].text);
    g_ocr_keep[i].hash = hash;
    g_ocr_keep[i].len = len;
    wcscpy(g_ocr_keep[i].lang, lang);
    g_ocr_keep[i].text = text ? xstrdup(text) : NULL;
    snprintf(g_ocr_keep[i].err, sizeof g_ocr_keep[i].err, "%s", err);
    g_ocr_keep[i].at = GetTickCount();
    g_ocr_keep[i].brief = brief;
    ReleaseSRWLockExclusive(&g_ocr_lk);
}
/* docs.h g_pdf_ocr: the recognised text of a scanned PDF, NULL with the reason (err "" = switched off) */
static char *ocr_pdf_text(const unsigned char *pdf, size_t len, char *err, size_t es)
{
    OcrJob *j;
    HANDLE t;
    char *out = NULL;
    unsigned long long hash;
    err[0] = 0;
    if (!G.ocr || !(j = (OcrJob *)calloc(1, sizeof *j)))
        return NULL;
    j->pdf = pdf;
    j->len = len;
    MultiByteToWideChar(CP_UTF8, 0, G.ocrlang, -1, j->lang, 31);
    hash = kv_hash((const char *)pdf, len);
    if (ocr_kept(hash, len, j->lang, &out, err, es))
    {
        free(j);
        return out;
    }
    t = CreateThread(NULL, 0, ocr_thread, j, 0, NULL);
    if (t)
    {
        ocr_wait_thread(t, j);
        CloseHandle(t);
    }
    if (j->text)
    {
        SB s = {0};
        sb_puts(&s, "[Scanned PDF: the text below was recognised by OCR and may contain errors.]\n");
        if (j->err[0])
            sb_printf(&s, "[%s.]\n", j->err);
        sb_puts(&s, j->text);
        if (j->total > OCR_MAXPAGES)
            sb_printf(&s, "\n[OCR read the first %d of %d pages.]\n", OCR_MAXPAGES, j->total);
        out = s.p;
    }
    else
        snprintf(err, es, "%s", j->err[0] ? j->err : "OCR could not start");
    if (out || j->err[0])
        ocr_keep(hash, len, j->lang, out, err, j->err[0] != 0);
    free(j->text);
    free(j);
    return out;
}

#endif /* LLAMAC_OCR_UI_H */
