/* richtext.h - RichEdit output primitives */
#ifndef LLAMAC_RICHTEXT_H
#define LLAMAC_RICHTEXT_H

/* ---------- rich text output ---------- */
static COLORREF re_bg = CLR_INVALID;
static int re_pt = PT;
static int re_track;
static LONG re_s, re_e;
static LONG re_at = -1; /* >= 0: re_add() inserts here instead of at the end, and moves re_at past the inserted text */
/* chars the text font usually lacks (emoji, symbols, CJK): RichEdit substitutes a fallback font for them,
   and keeps using a different font for the rest of the same insertion (seen with Consolas: the text after an
   emoji came out in Segoe UI). Such runs are inserted separately so the following run gets its own font back. */
static int re_special(const wchar_t *w, int i)
{
    wchar_t c = w[i];
    return (c >= 0xD800 && c <= 0xDFFF) || (c >= 0x2600 && c <= 0x27BF) || (c >= 0x2B00 && c <= 0x2BFF) ||
           (c >= 0x2E80 && c <= 0xD7FF) || (c >= 0xF900 && c <= 0xFAFF) || (c >= 0xFE00 && c <= 0xFE0F) ||
           c == 0x200D || c == 0x20E3;
}
/* 1 if the code font has a glyph for every char of w[0..n). Such a run is inserted with RichEdit's font binding
   (IMF_AUTOFONT) off: with it on, RichEdit put box-drawing bars into Segoe UI Symbol, arrows into Cambria Math and
   the spaces after them into Segoe UI / Calibri, so table and code padding came out narrower and the columns
   shifted (measured 2026-12-18 with a standalone RichEdit test). Runs with a char the font lacks keep the binding,
   so they still get a fallback font. */
static int re_mono_has(const wchar_t *w, int n)
{
    static HDC dc;
    if (!dc)
    {
        dc = CreateCompatibleDC(NULL);
        if (!dc)
            return 0;
        SelectObject(dc, CreateFontW(-16, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, FIXED_PITCH, MONO));
    }
    WORD g[256];
    for (int a = 0; a < n; a += 256)
    {
        int m = n - a < 256 ? n - a : 256;
        if (GetGlyphIndicesW(dc, w + a, m, g, GGI_MARK_NONEXISTING_GLYPHS) == GDI_ERROR)
            return 0;
        for (int i = 0; i < m; i++)
            if (g[i] == 0xFFFF && w[a + i] != L'\r')
                return 0;
    }
    return 1;
}
/* Freezes / thaws the chat's display through its text object model (ITextDocument::Freeze; counted, so calls must
   pair). WM_SETREDRAW FALSE alone still lets the RichEdit do display work for every insert: measured 2026-12-13 with a
   standalone benchmark, 0.17 ms per select + format + insert unfrozen vs 0.008 ms frozen (20000 inserts, layout at
   Unfreeze included); opening a 0.9 MB chat (29000 re_add calls) took 8-10 s. The inserts themselves are unchanged
   (font fallback is the RichEdit's own, so the text looks exactly the same). Queries of text and offsets work while
   frozen; anything that needs the layout (scroll position, EM_POSFROMCHAR) must come after re_thaw. */
static ITextDocument *re_tdoc(void)
{
    static ITextDocument *doc;
    static HWND of;
    static const GUID iid = {0x8CC497C0, 0xA1DF, 0x11CE, {0x80, 0x98, 0x00, 0xAA, 0x00, 0x47, 0xBE, 0x5D}}; /* IID_ITextDocument */
    if (of != hChat)
    { /* hChat is created once; asked again only if it ever changed */
        IRichEditOle *ole = NULL;
        if (doc)
            doc->lpVtbl->Release(doc);
        doc = NULL;
        of = hChat;
        if (SendMessageW(hChat, EM_GETOLEINTERFACE, 0, (LPARAM)&ole) && ole)
        {
            if (FAILED(ole->lpVtbl->QueryInterface(ole, &iid, (void **)&doc)))
                doc = NULL;
            ole->lpVtbl->Release(ole);
        }
    }
    return doc;
}
static int re_freeze(void) /* 1 = frozen: call re_thaw */
{
    ITextDocument *d = re_tdoc();
    long n;
    return d && SUCCEEDED(d->lpVtbl->Freeze(d, &n));
}
static void re_thaw(int frozen)
{
    ITextDocument *d = re_tdoc();
    long n;
    if (frozen && d)
        d->lpVtbl->Unfreeze(d, &n);
}
static void re_add(const char *s, size_t len, COLORREF col, DWORD eff, const wchar_t *face)
{
    if (!len)
        return;
    int n = MultiByteToWideChar(CP_UTF8, 0, s, (int)len, NULL, 0);
    wchar_t *w = (wchar_t *)malloc((size_t)(n + 1) * 2);
    MultiByteToWideChar(CP_UTF8, 0, s, (int)len, w, n);
    int k = 0;
    for (int i = 0; i < n; i++)
    {
        if (w[i] == L'\r')
            continue;
        w[k++] = (w[i] == L'\n') ? L'\r' : w[i];
    }
    w[k] = 0;
    CHARFORMAT2W cf;
    memset(&cf, 0, sizeof cf);
    cf.cbSize = sizeof cf;
    cf.dwMask = CFM_COLOR | CFM_BOLD | CFM_ITALIC | CFM_UNDERLINE | CFM_STRIKEOUT | CFM_FACE | CFM_SIZE | CFM_BACKCOLOR | CFM_HIDDEN;
    cf.dwEffects = eff;
    cf.crTextColor = col;
    cf.yHeight = re_pt * 20;
    if (re_bg == CLR_INVALID)
        cf.dwEffects |= CFE_AUTOBACKCOLOR;
    else
        cf.crBackColor = re_bg;
    wcsncpy(cf.szFaceName, face, LF_FACESIZE - 1);
    int mono = face == MONO || !wcscmp(face, MONO);
    SendMessageW(hChat, EM_SETSEL, (WPARAM)re_at, (LPARAM)re_at); /* -1, -1 = the end */
    if (re_track)
    {
        CHARRANGE cr;
        SendMessageW(hChat, EM_EXGETSEL, 0, (LPARAM)&cr);
        re_s = cr.cpMin;
    }
    for (int a = 0; a < k;)
    { /* runs of ordinary / special chars, each inserted with the format set again */
        int b = a, sp = re_special(w, a);
        while (b < k && re_special(w, b) == sp)
            b++;
        wchar_t keep = w[b];
        w[b] = 0;
        if (a > 0 && re_at < 0) /* after EM_REPLACESEL the caret is already behind the inserted text */
            SendMessageW(hChat, EM_SETSEL, (WPARAM)-1, (LPARAM)-1);
        SendMessageW(hChat, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
        LRESULT lo = 0;
        int nobind = mono && !sp && re_mono_has(w + a, b - a);
        if (nobind)
        {
            lo = SendMessageW(hChat, EM_GETLANGOPTIONS, 0, 0);
            nobind = (lo & IMF_AUTOFONT) != 0;
            if (nobind)
                SendMessageW(hChat, EM_SETLANGOPTIONS, 0, lo & ~IMF_AUTOFONT);
        }
        SendMessageW(hChat, EM_REPLACESEL, FALSE, (LPARAM)(w + a));
        if (nobind)
            SendMessageW(hChat, EM_SETLANGOPTIONS, 0, lo);
        w[b] = keep;
        a = b;
    }
    if (re_track || re_at >= 0)
    {
        CHARRANGE cr;
        SendMessageW(hChat, EM_EXGETSEL, 0, (LPARAM)&cr);
        re_e = cr.cpMax;
        if (re_at >= 0)
            re_at = cr.cpMax;
    }
    free(w);
}
/* ---------- chat scroll position ----------
   g_follow: the view sticks to the bottom while text streams in. Scrolling up (wheel, scrollbar, keys) clears it,
   scrolling back to the bottom sets it again. Every programmatic change of the chat goes through keep_begin() /
   keep_end(): following -> scroll to the bottom; otherwise the scroll position (and a text selection) is put back.
   Needed because a RichEdit that has the focus (the user clicked into the chat) scrolls to the caret on every
   EM_SETSEL / EM_REPLACESEL, even read-only. Msftedit's EM_GETSCROLLPOS / EM_SETSCROLLPOS are 32-bit (tested). */
static int g_follow = 1;
static int g_scroll_prog; /* > 0 while the app itself scrolls the chat: ChatSub leaves g_follow alone */
typedef struct
{
    POINT pos;
    CHARRANGE sel;
    int follow, frozen, jump; /* jump: go to the bottom at once (another chat, full rebuild), no glide */
} ScrollKeep;
static int g_gen_live; /* a generation is streaming (set by start_gen_px, cleared when it ends) */
static double qpc_ms(void)
{
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
}

/* ---------- smooth follow (glide) ----------
   While a reply streams and the view follows it, the view glides to the bottom in pixel steps (main timer 5)
   instead of jumping a whole line when text wraps. The glide eases towards the moving target; more than a page
   behind (a big catch-up, a code block rendered at once) it jumps. Measured with Msftedit: the scroll range is in
   pixels and 32-bit, the bottom is nMax - nPage (what SB_BOTTOM gives), EM_SETSCROLLPOS does NOT clamp to it,
   and appending at the end does not scroll a RichEdit without the focus. */
#define SC_TAU 60.0 /* ms: time constant of the ease (about 3 * SC_TAU to settle) */
#define SC_TICK 15
static int g_sc_on;    /* timer 5 runs */
static double g_sc_y;  /* glide position, pixels */
static double g_sc_t;  /* qpc ms of the last step */
/* the chat's vertical scroll info; 0 (and si zeroed) while the text fits and the scrollbar is hidden: Msftedit
   then drops WS_VSCROLL but GetScrollInfo keeps returning the last range it had (measured: a long chat followed
   by a short one still reports the long one's nMax), and gliding to that "bottom" scrolls the text out of view */
static int chat_si(SCROLLINFO *si)
{
    memset(si, 0, sizeof *si);
    si->cbSize = sizeof *si;
    si->fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    if (!(GetWindowLongW(hChat, GWL_STYLE) & WS_VSCROLL) || !GetScrollInfo(hChat, SB_VERT, si))
    {
        memset(si, 0, sizeof *si);
        return 0;
    }
    return 1;
}
static LONG sc_bottom(LONG *page)
{
    SCROLLINFO si;
    LONG b;
    chat_si(&si);
    b = si.nMax - (LONG)si.nPage;
    if (page)
        *page = (LONG)si.nPage;
    return b < 0 ? 0 : b;
}
static void sc_stop(void)
{
    if (g_sc_on)
        KillTimer(hMain, 5);
    g_sc_on = 0;
}
static void sc_set(double y)
{
    POINT p;
    SendMessageW(hChat, EM_GETSCROLLPOS, 0, (LPARAM)&p);
    if (p.y != (LONG)y)
    {
        p.y = (LONG)y;
        g_scroll_prog++;
        SendMessageW(hChat, EM_SETSCROLLPOS, 0, (LPARAM)&p);
        g_scroll_prog--;
    }
}
/* the view follows the stream: glide to the bottom, or jump when gliding does not fit.
   from = the position before the edit: an edit can move the view on its own (live_commit deletes the plain tail
   and re-inserts it; the shorter text clamps the position), and gliding from there would bounce. */
static void sc_follow(int jump, LONG from)
{
    LONG page, T = sc_bottom(&page);
    if (!g_sc_on)
        g_sc_y = from;
    if (jump || !G.smooth || !(g_gen_live || g_sc_on) || T <= g_sc_y || T - g_sc_y > page)
    {
        sc_stop();
        SendMessageW(hChat, WM_VSCROLL, SB_BOTTOM, 0);
        return;
    }
    sc_set(g_sc_y); /* hold the glide position; the timer moves on */
    if (!g_sc_on)
    {
        g_sc_on = 1;
        g_sc_t = qpc_ms();
        SetTimer(hMain, 5, SC_TICK, NULL);
    }
}
/* timer 5: one glide step; returns 0 when the glide ended */
static int sc_tick(void)
{
    double now = qpc_ms(), dt = now - g_sc_t;
    LONG T;
    POINT p;
    g_sc_t = now;
    if (!g_sc_on || !g_follow)
    {
        sc_stop();
        return 0;
    }
    if (dt > 100)
        dt = 100;
    SendMessageW(hChat, EM_GETSCROLLPOS, 0, (LPARAM)&p);
    if (p.y != (LONG)g_sc_y)
        g_sc_y = p.y; /* moved by someone else (the user's wheel, which keeps following): continue from there */
    T = sc_bottom(NULL);
    g_sc_y += (T - g_sc_y) * dt / (SC_TAU + dt);
    if (T - g_sc_y < 1.0)
        g_sc_y = T;
    sc_set(g_sc_y);
    if (g_sc_y >= T)
    {
        sc_stop();
        return 0;
    }
    return 1;
}
static int at_bottom(void)
{
    SCROLLINFO si;
    if (g_sc_on)
        return 1; /* gliding down to the bottom counts as there */
    if (!chat_si(&si))
        return 1; /* everything fits */
    return si.nPos + (int)si.nPage >= si.nMax - 8;
}
static int g_rs_on; /* render.h: a chat is being rendered in slices (render_switch): the timers leave the chat alone */
static void keep_begin(ScrollKeep *k)
{
    k->follow = g_follow;
    k->jump = 0;
    SendMessageW(hChat, EM_GETSCROLLPOS, 0, (LPARAM)&k->pos);
    SendMessageW(hChat, EM_EXGETSEL, 0, (LPARAM)&k->sel);
    /* with the focus in the chat, each edit would scroll the view to the caret: no painting until it is put back */
    k->frozen = !k->follow && GetFocus() == hChat;
    if (k->frozen)
        SendMessageW(hChat, WM_SETREDRAW, FALSE, 0);
}
static void keep_end(ScrollKeep *k)
{
    POINT now;
    g_scroll_prog++;
    if (k->sel.cpMax > k->sel.cpMin && k->sel.cpMax <= GetWindowTextLengthW(hChat))
        SendMessageW(hChat, EM_EXSETSEL, 0, (LPARAM)&k->sel); /* the user's selection survives streaming */
    else
        SendMessageW(hChat, EM_SETSEL, (WPARAM)-1, (LPARAM)-1); /* never leave a range of our own selected */
    if (k->follow)
        sc_follow(k->jump, k->pos.y);
    else
    {
        SendMessageW(hChat, EM_GETSCROLLPOS, 0, (LPARAM)&now);
        if (now.x != k->pos.x || now.y != k->pos.y)
            SendMessageW(hChat, EM_SETSCROLLPOS, 0, (LPARAM)&k->pos);
    }
    g_scroll_prog--;
    if (k->frozen)
    {
        SendMessageW(hChat, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(hChat, NULL, FALSE);
    }
}
static void re_nl(void) { re_add("\n", 1, cFg, 0, FACE); }
static COLORREF re_codebg = CLR_INVALID; /* set: re_code (and so highlight) uses this background (toolview.h diff rows) */
static void re_code(const char *s, size_t n, COLORREF fg, DWORD eff)
{
    re_bg = re_codebg != CLR_INVALID ? re_codebg : cCodeBg;
    re_add(s, n, fg, eff, MONO);
    re_bg = CLR_INVALID;
}
static void re_code_bg(const char *s, size_t n, COLORREF fg, DWORD eff, COLORREF bg)
{
    re_bg = bg;
    re_add(s, n, fg, eff, MONO);
    re_bg = CLR_INVALID;
}
static void re_rule(COLORREF col)
{
    int n = (g_colw - 40) / 4;
    if (n < 10)
        n = 10;
    SB s = {0};
    for (int i = 0; i < n; i++)
        sb_puts(&s, HBAR);
    int sv = re_pt;
    re_pt = 5;
    re_add(sbs(&s), s.n, col, 0, MONO);
    re_nl();
    re_pt = sv;
    free(s.p);
}

#endif /* LLAMAC_RICHTEXT_H */
