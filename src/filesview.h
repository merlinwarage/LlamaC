/* filesview.h - "Files changed in this chat": every file the model's file tools changed in the shown chat (its
   checkpoints, checkpoint.h), each with one combined diff (before the chat's first change -> now) and undo, for one
   file or all. The main window shows "N files changed" left of the context gauge; that and the cog menu open it.
   What the checkpoints do not have is not listed, and the window says so: run_command, MCP tools, moved folders,
   files over 20 MB. The sessions of a LlamaC Loop task share one list (user decision 2026-12-25). */
#ifndef LLAMAC_FILESVIEW_H
#define LLAMAC_FILESVIEW_H

enum
{
    IDC_FV_LIST = 100,
    IDC_FV_DIFF,
    IDC_FV_UNDO,
    IDC_FV_ALL,
    IDC_FV_OPEN,
    IDC_FV_SHOW,
    IDC_FV_REFRESH
};
#define FV_DIFF_CAP 400000 /* bytes of one file's diff */
#define FV_LEFT 330        /* width of the file list */
#define FV_ROW 46
#define FV_TOP 62    /* header height */
#define FV_INFO 28   /* the line about the selected file, over its diff */
#define FV_BOTTOM 84 /* message line and buttons */
typedef struct
{
    int adds, dels;
    int kind;   /* 0 a diff, 1 not text or too large, 2 only line endings differ, 3 as it was before, 4 it or its backup cannot be read */
    int gone;   /* not there now */
    char *diff; /* tx_udiff, NULL unless kind 0 */
} FvInfo;
typedef struct
{
    char op; /* ' ' '+' '-', '@' a gap between hunks, 'm' a message */
    int ln;
    wchar_t *s;
} FvLine;
static HWND hFiles;
static CpFile *g_fv;
static FvInfo *g_fvi;
static int g_fvn;
static FvLine *g_fvl; /* the selected file's diff */
static int g_fvln, g_fvnw;
static char g_fv_conv[40];             /* what it shows: files_key */
static int g_fv_sess;                  /* how many sessions that is */
static unsigned long long g_fv_stamp;  /* its index when the list was made */
static char g_fv_msg[400];             /* over the buttons: what the last undo did, or why not */
static HFONT g_fv_mono;
static int g_fv_dark;                  /* the theme it was drawn with */
static int g_fv_cw = 8, g_fv_lh = 18;  /* mono character width, row height */

/* ---------- "N files changed" in the main window ---------- */
#define FCHIP_W 126
static int g_fchip;                     /* the number shown */
static char g_fchip_conv[40];
static unsigned long long g_fchip_stamp;
static void files_view_fill(void);
/* this chat, or all sessions of its LlamaC Loop task, oldest first. free(cs->id); the ids point into the chats, so not
   across anything that handles messages */
static Conv **files_set_of(Conv *c, CpSet *cs)
{
    Conv **v = (Conv **)malloc((size_t)(nconv + 1) * sizeof *v);
    int n = 0;
    cs->n = 0;
    cs->id = (const char **)malloc((size_t)(nconv + 1) * sizeof *cs->id);
    if (!v || !cs->id || !c)
        return v;
    if (conv_in_loop(c))
    {
        const char *g = conv_gid(c);
        for (int i = 0; i < nconv; i++)
            if (conv_in_loop(convs[i]) && !strcmp(conv_gid(convs[i]), g))
                v[n++] = convs[i];
        qsort(v, (size_t)n, sizeof *v, cmp_part);
    }
    if (!n)
        v[n++] = c;
    for (int i = 0; i < n; i++)
        cs->id[i] = v[i]->id;
    cs->n = n;
    return v;
}
static Conv **files_set(CpSet *cs) { return files_set_of(cur, cs); }
/* before the pending undo note goes out: a file that has changes again (Regenerate, another session of the task) is not
   as it was before the model's first change. fv_undo notes only files without any entry left */
static void undone_fresh(Conv *c)
{
    CpSet cs;
    CpIdx x;
    Conv **v;
    int n;
    if (!c->undone)
        return;
    v = files_set_of(c, &cs);
    n = cp_load(&cs, &x);
    for (int i = 0; i < n && c->undone; i++)
    {
        const char *p = root_rel(x.e[i].path);
        if (undone_del(&c->undone, p, strlen(p)))
            c->dirty = 1;
    }
    cp_idx_free(&x);
    free(cs.id);
    free(v);
}
/* the same for every session of a task: going from one to another keeps the window as it is */
static const char *files_key(void) { return !cur ? "" : conv_in_loop(cur) ? conv_gid(cur) : cur->id; }
static void files_view_theme(void)
{
    static const int ids[] = {IDC_FV_LIST, IDC_FV_DIFF};
    g_fv_dark = G.dark;
    for (int i = 0; i < 2; i++)
        SetWindowTheme(GetDlgItem(hFiles, ids[i]), G.dark ? L"DarkMode_Explorer" : L"Explorer", NULL);
    apply_frame(hFiles);
    RedrawWindow(hFiles, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN);
}
/* after every rebuild of the chat view (render.h rd_end): the index is read again only when it changed */
static void files_chip_update(void)
{
    CpSet cs;
    Conv **v = files_set(&cs);
    unsigned long long st = cp_stamp(&cs);
    const char *id = files_key();
    int n = g_fchip;
    if (st != g_fchip_stamp || strcmp(id, g_fchip_conv))
    {
        n = st ? cp_count(&cs) : 0;
        g_fchip_stamp = st;
        snprintf(g_fchip_conv, sizeof g_fchip_conv, "%s", id);
    }
    if (n != g_fchip)
    {
        int vis = (n > 0) != (g_fchip > 0);
        g_fchip = n;
        if (vis && !g_cp_on)
            layout(); /* the status line makes room for it */
        else
            InvalidateRect(hMain, &rcFiles, FALSE);
    }
    if (hFiles && g_fv_dark != G.dark)
        files_view_theme();
    n = cs.n;
    free(cs.id);
    free(v);
    if (hFiles && (st != g_fv_stamp || n != g_fv_sess || strcmp(id, g_fv_conv)))
    {
        if (strcmp(id, g_fv_conv))
            g_fv_msg[0] = 0;
        files_view_fill();
    }
}
static void paint_files_chip(HDC dc)
{
    wchar_t t[64];
    RECT r = rcFiles;
    if (g_fchip <= 0 || IsRectEmpty(&r))
        return;
    FillRect(dc, &r, hbrBg);
    rrect(dc, &r, 8, cSurf, cBorder);
    _snwprintf(t, 64, g_fchip == 1 ? L"%d file changed" : L"%d files changed", g_fchip);
    t[63] = 0;
    SelectObject(dc, hFont);
    SetTextColor(dc, cFg);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, t, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}

/* ---------- the list and the diffs ---------- */
static void fv_lines_free(void)
{
    for (int i = 0; i < g_fvln; i++)
        free(g_fvl[i].s);
    free(g_fvl);
    g_fvl = NULL;
    g_fvln = 0;
}
static void fv_free(void)
{
    for (int i = 0; i < g_fvn; i++)
        free(g_fvi[i].diff);
    free(g_fvi);
    cp_files_free(g_fv, g_fvn);
    g_fvi = NULL;
    g_fv = NULL;
    g_fvn = 0;
}
/* before the chat's first change -> now */
static void fv_info(const CpFile *f, FvInfo *o)
{
    wchar_t *wp = w_from(f->path);
    char *a = NULL, *b, *d;
    int ha = 0, hb = 0, locked = 0;
    DWORD at;
    memset(o, 0, sizeof *o);
    if (f->existed)
        a = fs_snap_read(f->bin, &ha);
    b = fs_snap_read(wp, &hb);
    at = GetFileAttributesW(wp);
    o->gone = at == INVALID_FILE_ATTRIBUTES;
    if (b && !*b && !o->gone)
    { /* empty, or open in another program: that must not look like "everything deleted" */
        char st[CP_STATE];
        cp_state(wp, st);
        locked = st[0] == '?';
    }
    free(wp);
    if (f->asis)
        o->kind = 3;
    else if ((f->existed && !ha) || locked)
        o->kind = 4;
    else if ((ha && !a) || (hb && !b))
        o->kind = 1;
    else
    {
        d = tx_udiff("", a ? a : "", b ? b : "", 3, FV_DIFF_CAP, !f->existed, o->gone);
        if (d && strstr(d, "\n@@ "))
        {
            const char *nl = strchr(d, '\n');
            sscanf(nl + 1, "+%d -%d", &o->adds, &o->dels);
            o->diff = d;
        }
        else
        {
            free(d);
            o->kind = 2;
        }
    }
    free(a);
    free(b);
}
static void fv_line(int *cap, char op, int ln, const char *s, size_t n)
{
    FvLine *l;
    SB o = {0};
    int col = 0;
    if (g_fvln == *cap)
    {
        int c = *cap ? *cap * 2 : 256;
        FvLine *p = (FvLine *)realloc(g_fvl, (size_t)c * sizeof(FvLine));
        if (!p)
            return;
        g_fvl = p;
        *cap = c;
    }
    for (size_t i = 0; i < n; i++)
        if (s[i] == '\t')
            do
                sb_putc(&o, ' ');
            while (++col % 4);
        else
        {
            sb_putc(&o, s[i]);
            col += ((unsigned char)s[i] & 0xC0) != 0x80;
        }
    l = &g_fvl[g_fvln++];
    l->op = op;
    l->ln = ln;
    l->s = w_from(sbs(&o));
    free(o.p);
}
static int fv_sel(void)
{
    int i = hFiles ? (int)SendMessageW(GetDlgItem(hFiles, IDC_FV_LIST), LB_GETCURSEL, 0, 0) : -1;
    return i >= 0 && i < g_fvn ? i : -1;
}
/* the diff of the selected file */
static void fv_show(void)
{
    HWND d = GetDlgItem(hFiles, IDC_FV_DIFF);
    int i = fv_sel(), cap = 0, maxln = 0, any = 0, all = 0;
    size_t maxc = 0;
    fv_lines_free();
    if (i >= 0)
    {
        static const char *const msg[] = {"", "Not a text file, or larger than 2 MB: no diff.", "Only line endings or the final line break differ.",
                                          "The file is as it was before the model changed it.", "The file or its saved version cannot be read now: no diff."};
        const FvInfo *o = &g_fvi[i];
        if (!o->diff)
            fv_line(&cap, 'm', 0, msg[o->kind], strlen(msg[o->kind]));
        else
        {
            const char *p = strchr(strchr(o->diff, '\n') + 1, '\n');
            int ol = 0, nl = 0, hunks = 0;
            const char *flags = strchr(o->diff, '\n') + 1;
            for (p = p ? p + 1 : ""; *p;)
            {
                const char *e = strchr(p, '\n');
                size_t n = e ? (size_t)(e - p) : strlen(p);
                if (n >= 2 && p[0] == '@' && p[1] == '@')
                {
                    sscanf(p, "@@ -%d,%*d +%d", &ol, &nl);
                    if (hunks++)
                        fv_line(&cap, '@', 0, "", 0);
                }
                else if (n)
                {
                    int ln = p[0] == '-' ? ol : nl;
                    fv_line(&cap, p[0], ln, p + 1, n - 1);
                    ol += p[0] != '+';
                    nl += p[0] != '-';
                    if (ln > maxln)
                        maxln = ln;
                }
                p = e ? e + 1 : p + n;
            }
            while (*flags && *flags != '\n' && *flags != 't')
                flags++;
            if (*flags == 't')
                fv_line(&cap, 'm', 0, "... more changes not shown (diff too long)", 42);
        }
        for (int k = 0; k < g_fvn; k++)
            any |= g_fv[k].link == g_fv[i].link && !g_fv[k].asis;
    }
    for (int k = 0; k < g_fvn; k++)
        all |= !g_fv[k].asis;
    g_fvnw = 3;
    for (int v = maxln; v >= 1000; v /= 10)
        g_fvnw++;
    for (int k = 0; k < g_fvln; k++)
        if (wcslen(g_fvl[k].s) > maxc)
            maxc = wcslen(g_fvl[k].s);
    SendMessageW(d, WM_SETREDRAW, FALSE, 0);
    SendMessageW(d, LB_SETCOUNT, (WPARAM)g_fvln, 0);
    SendMessageW(d, LB_SETHORIZONTALEXTENT, (WPARAM)((g_fvnw + 6 + (int)maxc) * g_fv_cw), 0);
    SendMessageW(d, LB_SETTOPINDEX, 0, 0);
    SendMessageW(d, WM_HSCROLL, SB_LEFT, 0);
    SendMessageW(d, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(d, NULL, TRUE);
    EnableWindow(GetDlgItem(hFiles, IDC_FV_UNDO), any);
    EnableWindow(GetDlgItem(hFiles, IDC_FV_ALL), all);
    EnableWindow(GetDlgItem(hFiles, IDC_FV_OPEN), i >= 0 && !g_fvi[i].gone && (g_fvi[i].kind != 1 || kb_open_ok(g_fv[i].path)));
    EnableWindow(GetDlgItem(hFiles, IDC_FV_SHOW), i >= 0 && !g_fvi[i].gone);
    if (IsChild(hFiles, GetFocus()) && !IsWindowEnabled(GetFocus()))
        SetFocus(GetDlgItem(hFiles, IDC_FV_LIST)); /* a disabled button would keep the keyboard */
    InvalidateRect(hFiles, NULL, FALSE);
}
/* reads the shown chat's changes again; the selected file stays selected */
static void files_view_fill(void)
{
    HWND l = GetDlgItem(hFiles, IDC_FV_LIST);
    int i = fv_sel(), sel = 0, top = (int)SendMessageW(l, LB_GETTOPINDEX, 0, 0);
    char *keep = i >= 0 ? xstrdup(g_fv[i].path) : NULL;
    HCURSOR oc = SetCursor(LoadCursorW(NULL, IDC_WAIT));
    CpSet cs;
    Conv **v = files_set(&cs);
    fv_free();
    snprintf(g_fv_conv, sizeof g_fv_conv, "%s", files_key());
    g_fv_stamp = cp_stamp(&cs);
    g_fv_sess = cs.n;
    if (g_fv_stamp)
    {
        g_fvn = cp_all(&cs, &g_fv);
        g_fvi = (FvInfo *)calloc((size_t)g_fvn + 1, sizeof(FvInfo));
        if (!g_fvi)
        {
            cp_files_free(g_fv, g_fvn);
            g_fv = NULL;
            g_fvn = 0;
        }
    }
    for (int k = 0; k < g_fvn; k++)
    {
        fv_info(&g_fv[k], &g_fvi[k]);
        if (keep && !_stricmp(keep, g_fv[k].path))
            sel = k;
    }
    free(keep);
    free(cs.id);
    free(v);
    SendMessageW(l, WM_SETREDRAW, FALSE, 0);
    SendMessageW(l, LB_SETCOUNT, (WPARAM)g_fvn, 0);
    if (g_fvn)
        SendMessageW(l, LB_SETCURSEL, (WPARAM)sel, 0);
    SendMessageW(l, LB_SETTOPINDEX, (WPARAM)top, 0);
    SendMessageW(l, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(l, NULL, TRUE);
    SetCursor(oc);
    fv_show();
}

/* ---------- undo ---------- */
/* the next message tells the model which files are no longer as it left them (request.h UNDONE_FMT) */
static void fv_note(Conv *c, const char *path, int existed)
{
    SB l = {0};
    sb_printf(&l, "- %s%s\n", root_rel(path), existed ? "" : UNDONE_GONE);
    undone_add(&c->undone, l.p);
    free(l.p);
    c->dirty = 1;
}
/* only < 0: every file, else this one and those its text was moved from or to */
static void fv_undo(int only)
{
    char id[40], **v;
    CpSet cs;
    Conv **sess;
    int *ex, n = 0, nf, warn, done = 0, saved = 0, bad;
    unsigned long long st = g_fv_stamp;
    wchar_t keep[MAX_PATH], *q;
    char *kd;
    CpFile *fl;
    CpPick pk = {0};
    SB s = {0};
    if (busy)
    {
        snprintf(g_fv_msg, sizeof g_fv_msg, "Not while the model works: wait for the reply, or stop it, then undo.");
        InvalidateRect(hFiles, NULL, FALSE);
        return;
    }
    if (!cur || strcmp(files_key(), g_fv_conv) || !g_fvn || only >= g_fvn)
        return;
    if (g_chats_loading && conv_in_loop(cur))
    { /* an earlier session may not be there yet: the files would go back only to where a later one found them */
        snprintf(g_fv_msg, sizeof g_fv_msg, "Still loading the other sessions of this task - try again in a moment.");
        InvalidateRect(hFiles, NULL, FALSE);
        return;
    }
    snprintf(id, sizeof id, "%s", g_fv_conv);
    v = (char **)calloc((size_t)g_fvn, sizeof *v); /* copies: the list may be made again while the question is open */
    ex = (int *)calloc((size_t)g_fvn, sizeof *ex);
    if (!v || !ex)
    {
        free(v);
        free(ex);
        return;
    }
    for (int i = 0; i < g_fvn; i++)
    {
        int in = only >= 0 && g_fv[i].link == g_fv[only].link;
        for (int k = 0; only < 0 && k < g_fvn && !in; k++) /* all: a file back to its old state only with its partner */
            in = g_fv[k].link == g_fv[i].link && !g_fv[k].asis;
        if (in)
        {
            ex[n] = g_fv[i].existed;
            v[n++] = xstrdup(g_fv[i].path);
        }
    }
    pk.v = v;
    pk.n = n;
    pk.by_path = 1;
    sess = files_set(&cs);
    nf = cp_plan(&cs, &pk, &fl); /* as the files are now, not when the list was made */
    free(cs.id);
    free(sess);
    cp_keep_dir(cur->id, keep);
    kd = u_from(keep);
    sb_printf(&s, "Undo the model's changes to %d file(s)?\n", nf);
    warn = restore_list(&s, fl, nf);
    if (only >= 0 && nf > 1)
        sb_puts(&s, "\n\nThese files belong together (a file or text was moved between them), so they are undone together.");
    sb_printf(&s, "\n\nYes: each file goes back to how it was before this %s first changed it; a file the model created is deleted. "
                  "The current versions are copied first, to\n%s\nNo: the files stay as they are.", g_fv_sess > 1 ? "task" : "chat", kd);
    cp_files_free(fl, nf);
    q = w_from(sbs(&s));
    if (nf > 0 && MessageBoxW(hFiles, q, L"llamac - undo file changes", MB_YESNO | (warn ? MB_ICONWARNING | MB_DEFBUTTON2 : MB_ICONQUESTION)) == IDYES)
    {
        SB m = {0};
        /* the main window stays usable behind the question: the chats may have changed */
        sess = files_set(&cs);
        if (busy || !cur || strcmp(files_key(), id) || cp_stamp(&cs) != st)
            sb_puts(&m, "Nothing was undone: the chat went on meanwhile. Look at the list again.");
        else
        {
            CpIdx x;
            int ne;
            bad = cp_restore(&cs, &pk, keep, &done, &saved);
            ne = cp_load(&cs, &x);
            for (int i = 0; i < n; i++)
            { /* no entry left = every step of this file worked */
                int left = 0;
                for (int k = 0; k < ne && !left; k++)
                    left = !_stricmp(x.e[k].path, v[i]);
                for (int k = 0; k < cs.n && !left; k++) /* every session has a context of its own: each is told when it goes on */
                    fv_note(sess[k], v[i], ex[i]);
            }
            cp_idx_free(&x);
            save_all();
            sb_printf(&m, "%d change(s) undone", done);
            if (bad)
                sb_printf(&m, ", %d FAILED (file open in another program, or read-only?)", bad);
            if (saved)
            {
                const char *in = strstr(kd, "\\checkpoints\\");
                sb_printf(&m, ". Replaced versions: %s in the data folder", in ? in + 1 : kd);
            }
            if (done)
                sb_puts(&m, ". Your next message tells the model.");
        }
        free(cs.id);
        free(sess);
        snprintf(g_fv_msg, sizeof g_fv_msg, "%.*s", (int)tx_cut(sbs(&m), m.n, sizeof g_fv_msg - 1), sbs(&m));
        set_status(g_fv_msg);
        free(m.p);
        files_chip_update();
        if (hFiles)
            files_view_fill(); /* also when nothing was undone: the files may have changed */
    }
    free(q);
    free(kd);
    free(s.p);
    for (int i = 0; i < n; i++)
        free(v[i]);
    free(v);
    free(ex);
}

/* ---------- the window ---------- */
static void fv_text(HDC dc, HFONT f, COLORREF c, const char *s, RECT r, UINT fl)
{
    wchar_t *w = w_from(s);
    SelectObject(dc, f);
    SetTextColor(dc, c);
    DrawTextW(dc, w, -1, &r, fl | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
    free(w);
}
/* "+12 -3" right-aligned in r; returns the x it starts at */
static int fv_counts(HDC dc, HFONT f, RECT r, int adds, int dels)
{
    wchar_t a[24], d[24];
    SIZE sa, sd;
    _snwprintf(a, 24, L"+%d", adds);
    _snwprintf(d, 24, L"  \x2212%d", dels);
    SelectObject(dc, f);
    GetTextExtentPoint32W(dc, a, (int)wcslen(a), &sa);
    GetTextExtentPoint32W(dc, d, (int)wcslen(d), &sd);
    SetTextColor(dc, tv_red());
    DrawTextW(dc, d, -1, &r, DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    r.right -= sd.cx;
    SetTextColor(dc, tv_green());
    DrawTextW(dc, a, -1, &r, DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    return r.right - sa.cx;
}
static const char *fv_tag(int i, COLORREF *c)
{
    const CpFile *f = &g_fv[i];
    *c = cDim;
    if (f->asis)
        return !f->existed ? "created and removed again" : "as before";
    if (f->state != CP_SAME)
    {
        *c = tv_amber();
        return f->state == CP_CHANGED ? "changed since" : "may have changed since";
    }
    if (g_fvi[i].gone)
    {
        *c = tv_red();
        return "deleted";
    }
    if (!f->existed)
    {
        *c = tv_green();
        return "new file";
    }
    return "";
}
static void fv_draw_row(const DRAWITEMSTRUCT *d)
{
    int i = (int)d->itemID, sel = (d->itemState & ODS_SELECTED) != 0;
    RECT r = d->rcItem, a, b;
    HDC dc = d->hDC;
    const char *p, *base;
    const char *tag;
    COLORREF tc, bg = sel ? blend(cSurf, cAccent, 28) : cBg;
    HBRUSH br = CreateSolidBrush(bg);
    FillRect(dc, &r, br);
    DeleteObject(br);
    if (i < 0 || i >= g_fvn)
        return;
    SetBkMode(dc, TRANSPARENT);
    p = root_rel(g_fv[i].path);
    base = strrchr(p, '\\') ? strrchr(p, '\\') + 1 : p;
    tag = fv_tag(i, &tc);
    SetRect(&a, r.left + 12, r.top + 4, r.right - 12, r.top + 24);
    SetRect(&b, r.left + 12, r.top + 24, r.right - 12, r.bottom - 4);
    if (!g_fvi[i].kind)
        a.right = fv_counts(dc, hFontS, a, g_fvi[i].adds, g_fvi[i].dels) - 8;
    fv_text(dc, hFontB, g_fv[i].asis ? cDim : cFg, base, a, DT_LEFT);
    if (*tag)
    {
        wchar_t *w = w_from(tag);
        SIZE sz;
        SelectObject(dc, hFontS);
        GetTextExtentPoint32W(dc, w, (int)wcslen(w), &sz);
        free(w);
        fv_text(dc, hFontS, tc, tag, b, DT_RIGHT);
        b.right -= sz.cx + 8;
    }
    if (base > p)
    {
        char *dir = xstrndup(p, (size_t)(base - p - 1));
        fv_text(dc, hFontS, cDim, dir, b, DT_LEFT);
        free(dir);
    }
    if (d->itemState & ODS_FOCUS)
    {
        br = CreateSolidBrush(cAccent);
        FrameRect(dc, &r, br);
        DeleteObject(br);
    }
}
static void fv_draw_line(const DRAWITEMSTRUCT *d)
{
    RECT r = d->rcItem, c;
    HDC dc = d->hDC;
    const FvLine *l;
    COLORREF tint, bg;
    HBRUSH br;
    int x = r.left + 4;
    if ((int)d->itemID < 0 || (int)d->itemID >= g_fvln)
        return;
    l = &g_fvl[d->itemID];
    tint = l->op == '+' ? tv_green() : tv_red();
    bg = l->op == '+' || l->op == '-' ? blend(cCodeBg, tint, G.dark ? 20 : 14) : cCodeBg;
    br = CreateSolidBrush(bg);
    GetClientRect(d->hwndItem, &c);
    c.top = r.top;
    c.bottom = r.bottom;
    FillRect(dc, &c, br); /* the visible width: rcItem moves with the horizontal scroll bar */
    DeleteObject(br);
    SetBkMode(dc, TRANSPARENT);
    SelectObject(dc, l->op == 'm' ? hFont : g_fv_mono);
    if (l->op == 'm' || l->op == '@')
    {
        SetTextColor(dc, cDim);
        TextOutW(dc, x + 6, r.top + 1, l->op == 'm' ? l->s : L"\xB7\xB7\xB7", l->op == 'm' ? (int)wcslen(l->s) : 3);
        return;
    }
    {
        wchar_t t[24];
        _snwprintf(t, 24, L"%*d ", g_fvnw, l->ln);
        t[23] = 0;
        SetTextColor(dc, blend(cDim, bg, 25));
        TextOutW(dc, x, r.top + 1, t, (int)wcslen(t));
        x += (g_fvnw + 1) * g_fv_cw;
        if (l->op != ' ')
        {
            t[0] = (wchar_t)l->op;
            SetTextColor(dc, tint);
            TextOutW(dc, x, r.top + 1, t, 1);
        }
        x += 2 * g_fv_cw;
    }
    SetTextColor(dc, cFg);
    TextOutW(dc, x, r.top + 1, l->s, (int)wcslen(l->s));
}
static void fv_draw_btn(const DRAWITEMSTRUCT *d)
{
    int off = (d->itemState & ODS_DISABLED) != 0, hot = d->hwndItem == hHot && !off;
    COLORREF bg = hot ? adj(cSurf, G.dark ? 14 : -6) : cSurf;
    RECT r = d->rcItem;
    wchar_t t[64];
    if (d->itemState & ODS_SELECTED)
        bg = adj(bg, G.dark ? 12 : -10);
    FillRect(d->hDC, &r, hbrBg);
    rrect(d->hDC, &r, 12, bg, (d->itemState & ODS_FOCUS) ? cAccent : cBorder);
    GetWindowTextW(d->hwndItem, t, 64);
    SelectObject(d->hDC, hFont);
    SetBkMode(d->hDC, TRANSPARENT);
    SetTextColor(d->hDC, off ? blend(cDim, cBg, 45) : cFg);
    DrawTextW(d->hDC, t, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}
static void fv_paint(HWND h)
{
    PAINTSTRUCT ps;
    HDC wdc = BeginPaint(h, &ps), dc;
    HBITMAP bm;
    HGDIOBJ ob, of;
    RECT c, r;
    SB t = {0};
    int adds = 0, dels = 0, i = fv_sel(), x;
    GetClientRect(h, &c);
    dc = CreateCompatibleDC(wdc);
    bm = CreateCompatibleBitmap(wdc, c.right > 0 ? c.right : 1, c.bottom > 0 ? c.bottom : 1);
    ob = SelectObject(dc, bm);
    of = SelectObject(dc, hFont);
    FillRect(dc, &c, hbrBg);
    SetBkMode(dc, TRANSPARENT);
    for (int k = 0; k < g_fvn; k++)
        adds += g_fvi[k].adds, dels += g_fvi[k].dels;
    if (g_fvn)
    {
        char nm[160] = "";
        if (cur)
            conv_base_name(cur->name, nm, sizeof nm); /* a task: without " - part N" */
        nm[tx_cut(nm, strlen(nm), 120)] = 0;
        sb_printf(&t, "%d file%s changed in \"%s\"", g_fvn, g_fvn == 1 ? "" : "s", nm);
        if (g_fv_sess > 1)
            sb_printf(&t, "  \xC2\xB7  all %d sessions", g_fv_sess);
    }
    else
        sb_puts(&t, "The model's file tools changed no files in this chat");
    SetRect(&r, 14, 8, c.right - 14, 34);
    x = r.right;
    if (g_fvn)
        x = fv_counts(dc, hFontB, r, adds, dels) - 12;
    r.right = x;
    fv_text(dc, hFontB, cFg, sbs(&t), r, DT_LEFT);
    SetRect(&r, 14, 34, c.right - 14, 54);
    fv_text(dc, hFontS, cDim, "Not listed: changes by run_command and MCP tools, moved folders, files over 20 MB.", r, DT_LEFT);
    if (i >= 0)
    { /* about the selected file, over its diff */
        const CpFile *f = &g_fv[i];
        t.n = 0;
        sb_puts(&t, root_rel(f->path));
        if (f->state == CP_CHANGED && !f->asis)
            sb_puts(&t, "  \xC2\xB7  also changed by you or another program: the diff shows both");
        for (int k = 0, n = 0; k < g_fvn; k++)
            if (k != i && g_fv[k].link == f->link)
                sb_printf(&t, "%s%s", n++ ? ", " : "  \xC2\xB7  undone together with ", root_rel(g_fv[k].path));
        SetRect(&r, FV_LEFT + 20, FV_TOP, c.right - 14, FV_TOP + FV_INFO);
        fv_text(dc, hFontS, cFg, sbs(&t), r, DT_LEFT);
    }
    SetRect(&r, 14, c.bottom - FV_BOTTOM + 4, c.right - 14, c.bottom - FV_BOTTOM + 28);
    fv_text(dc, hFontS, cFg, g_fv_msg, r, DT_LEFT);
    BitBlt(wdc, 0, 0, c.right, c.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, of);
    SelectObject(dc, ob);
    DeleteObject(bm);
    DeleteDC(dc);
    free(t.p);
    EndPaint(h, &ps);
}
static void fv_layout(HWND h, int W, int H)
{
    static const struct { int id, w; } bt[] = {{IDC_FV_UNDO, 130}, {IDC_FV_ALL, 110}, {IDC_FV_OPEN, 80}, {IDC_FV_SHOW, 130}, {IDC_FV_REFRESH, 90}};
    int x = 12, y = H - 46;
    MoveWindow(GetDlgItem(h, IDC_FV_LIST), 12, FV_TOP, FV_LEFT - 6, H - FV_TOP - FV_BOTTOM, TRUE);
    MoveWindow(GetDlgItem(h, IDC_FV_DIFF), FV_LEFT + 16, FV_TOP + FV_INFO, W - FV_LEFT - 28, H - FV_TOP - FV_INFO - FV_BOTTOM, TRUE);
    for (int i = 0; i < 5; i++)
    {
        MoveWindow(GetDlgItem(h, bt[i].id), x, y, bt[i].w, 34, TRUE);
        x += bt[i].w + 8 + (i == 1 ? 12 : 0);
    }
    MoveWindow(GetDlgItem(h, IDCANCEL), W - 102, y, 90, 34, TRUE);
    InvalidateRect(h, NULL, FALSE);
}
/* Open: documents in their program, everything else in Notepad: "open" would RUN a script the model wrote */
static void fv_open(int show)
{
    int i = fv_sel(), ok;
    wchar_t *w;
    if (i < 0)
        return;
    w = w_from(g_fv[i].path);
    if (show)
        shell_show(hFiles, w);
    else
    {
        if (kb_open_ok(g_fv[i].path))
            ok = (INT_PTR)ShellExecuteW(hFiles, L"open", w, NULL, NULL, SW_SHOWNORMAL) > 32;
        else
        {
            wchar_t ex[MAX_PATH + 16], arg[MAX_PATH + 16];
            UINT l = GetWindowsDirectoryW(ex, MAX_PATH);
            if ((ok = l && l < MAX_PATH) != 0)
            {
                wcscat(ex, L"\\notepad.exe");
                _snwprintf(arg, MAX_PATH + 16, L"\"%ls\"", w);
                arg[MAX_PATH + 15] = 0;
                ok = (INT_PTR)ShellExecuteW(hFiles, L"open", ex, arg, NULL, SW_SHOWNORMAL) > 32;
            }
        }
        if (!ok)
        {
            snprintf(g_fv_msg, sizeof g_fv_msg, "Windows could not open the file (no program for this file type?)");
            InvalidateRect(hFiles, NULL, FALSE);
        }
    }
    free(w);
}
static LRESULT CALLBACK FilesProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m)
    {
    case WM_ERASEBKGND:
        return 1; /* fv_paint covers it */
    case WM_PAINT:
        fv_paint(h);
        return 0;
    case WM_SIZE:
        fv_layout(h, LOWORD(l), HIWORD(l));
        return 0;
    case WM_SETFOCUS: /* activated again (also after the undo question) */
        SetFocus(GetDlgItem(h, IDC_FV_LIST));
        return 0;
    case WM_GETMINMAXINFO:
        ((MINMAXINFO *)l)->ptMinTrackSize.x = 760;
        ((MINMAXINFO *)l)->ptMinTrackSize.y = 380;
        return 0;
    case WM_MEASUREITEM:
        ((MEASUREITEMSTRUCT *)l)->itemHeight = (UINT)(((MEASUREITEMSTRUCT *)l)->CtlID == IDC_FV_LIST ? FV_ROW : g_fv_lh);
        return TRUE;
    case WM_DRAWITEM:
    {
        const DRAWITEMSTRUCT *d = (const DRAWITEMSTRUCT *)l;
        if (d->CtlID == IDC_FV_LIST)
            fv_draw_row(d);
        else if (d->CtlID == IDC_FV_DIFF)
            fv_draw_line(d);
        else
            fv_draw_btn(d);
        return TRUE;
    }
    case WM_CTLCOLORLISTBOX:
        if ((HWND)l == GetDlgItem(h, IDC_FV_DIFF))
        {
            SetDCBrushColor((HDC)w, cCodeBg);
            return (LRESULT)GetStockObject(DC_BRUSH);
        }
        return (LRESULT)hbrBg;
    case WM_COMMAND:
        switch (LOWORD(w))
        {
        case IDC_FV_LIST:
            if (HIWORD(w) == LBN_SELCHANGE)
                fv_show();
            break;
        case IDC_FV_UNDO:
            if (fv_sel() >= 0)
                fv_undo(fv_sel());
            break;
        case IDC_FV_ALL:
            fv_undo(-1);
            break;
        case IDC_FV_OPEN:
        case IDC_FV_SHOW:
            fv_open(LOWORD(w) == IDC_FV_SHOW);
            break;
        case IDC_FV_REFRESH:
            g_fv_msg[0] = 0;
            files_view_fill();
            break;
        case IDCANCEL: /* Close, and Esc (main loop: files_view_key) */
            DestroyWindow(h);
            break;
        }
        return 0;
    case WM_CLOSE:
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        hFiles = NULL;
        fv_lines_free();
        fv_free();
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
/* Tab, arrows and Esc inside the window (main loop) */
static int files_view_key(MSG *m) { return hFiles && IsDialogMessageW(hFiles, m); }
static void act_files(void)
{
    static int reg;
    RECT r;
    HWND l;
    HINSTANCE hi = GetModuleHandleW(NULL);
    if (hFiles)
    {
        files_view_fill();
        ShowWindow(hFiles, IsIconic(hFiles) ? SW_RESTORE : SW_SHOW);
        SetForegroundWindow(hFiles);
        return;
    }
    if (!reg)
    {
        WNDCLASSEXW wc;
        HDC dc;
        HGDIOBJ old;
        TEXTMETRICW tm;
        memset(&wc, 0, sizeof wc);
        wc.cbSize = sizeof wc;
        wc.lpfnWndProc = FilesProc;
        wc.hInstance = hi;
        wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
        wc.lpszClassName = L"LCFiles";
        RegisterClassExW(&wc);
        g_fv_mono = CreateFontW(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, MONO);
        dc = GetDC(hMain);
        old = SelectObject(dc, g_fv_mono);
        GetTextMetricsW(dc, &tm);
        g_fv_cw = tm.tmAveCharWidth;
        g_fv_lh = tm.tmHeight + 2;
        SelectObject(dc, old);
        ReleaseDC(hMain, dc);
        reg = 1;
    }
    g_fv_msg[0] = 0;
    GetWindowRect(hMain, &r);
    hFiles = CreateWindowExW(0, L"LCFiles", L"Files changed in this chat", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                             r.left + 60, r.top + 50, 1100, 700, hMain, NULL, hi, NULL);
    if (!hFiles)
        return;
    l = CreateWindowExW(0, L"LISTBOX", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_NODATA | LBS_NOINTEGRALHEIGHT,
                        0, 0, 10, 10, hFiles, (HMENU)(INT_PTR)IDC_FV_LIST, hi, NULL);
    CreateWindowExW(0, L"LISTBOX", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | WS_HSCROLL | LBS_NOSEL | LBS_OWNERDRAWFIXED | LBS_NODATA | LBS_NOINTEGRALHEIGHT,
                        0, 0, 10, 10, hFiles, (HMENU)(INT_PTR)IDC_FV_DIFF, hi, NULL);
    mkbtn(hFiles, L"Undo this file...", IDC_FV_UNDO);
    mkbtn(hFiles, L"Undo all...", IDC_FV_ALL);
    mkbtn(hFiles, L"Open", IDC_FV_OPEN);
    mkbtn(hFiles, L"Show in folder", IDC_FV_SHOW);
    mkbtn(hFiles, L"Refresh", IDC_FV_REFRESH);
    mkbtn(hFiles, L"Close", IDCANCEL);
    files_view_theme();
    GetClientRect(hFiles, &r);
    fv_layout(hFiles, r.right, r.bottom);
    files_view_fill();
    ShowWindow(hFiles, SW_SHOW);
    SetFocus(l);
}

#endif /* LLAMAC_FILESVIEW_H */
