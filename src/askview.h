/* askview.h - the question card: a tool approval or an ask_user question, docked above the composer in the style of
   the plan card (planview.h), instead of a modal Windows dialog. A tool thread waits for it (tools.h ak_wait).
   Approval: title ("Run this command?", "Edit src/a.c?"), the tool and a warning, the command / diff / arguments in
   a scrollable code box, then [Allow once] [Always allow] [Deny] (Alt+Y, Alt+A, Alt+N or Esc).
   Question: the question, the offered answers as rows (click, Alt+1..8, or Up / Down and Enter in an empty
   composer); text typed in the composer + Enter is sent as the answer; Esc closes it without an answer.
   The border pulses while it waits. In copilot mode the card is hosted by the floating panel (copilot.h). */
#ifndef LLAMAC_ASKVIEW_H
#define LLAMAC_ASKVIEW_H

#define AK_HEAD 56   /* header: badge, title, the line under it */
#define AK_BODY 260  /* approval: most body px shown, the rest scrolls */
#define AK_QBODY 200 /* question: the same */
#define AK_OPT 32    /* an answer row */
#define AK_FOOT 54   /* approval buttons */
#define AK_HINT 30   /* question: the hint row */
#define AK_CP_MAXH 380 /* most px the card takes in the copilot panel */
typedef struct
{
    int y, h; /* in the body, before scrolling */
    char st;  /* ' ' text, '+' added, '-' removed, '@' dim (hunk / counts), '!' warning */
} AkLine;
static HWND hAsk;
static LONG g_av_id; /* the card shown (AskCard.id); 0 = none */
static int g_av_kind, g_av_warn, g_av_mono, g_av_nl, g_av_nopt;
static wchar_t *g_av_title, *g_av_sub, **g_av_ln, *g_av_opt[AK_MAXOPT];
static AkLine *g_av_li;
static int g_av_w = -1, g_av_maxh, g_av_h, g_av_bodyh, g_av_bodyvis, g_av_scroll, g_av_wacc;
static int g_av_sel, g_av_hot, g_av_down; /* hot / down: 0 none, 1-3 buttons, 10+i answer i */
static int g_av_eat;                      /* the WM_CHAR after a key the card took (Enter, Esc) */
static RECT g_av_btn[3];
static HFONT g_ak_fmono;
static int g_ak_timer;
static void layout(void);  /* main_window.h */
static void cp_show(void); /* copilot.h */

static int ak_on(void) { return g_av_id != 0; }
static void ak_clear(void)
{
    free(g_av_title);
    free(g_av_sub);
    for (int i = 0; i < g_av_nl; i++)
        free(g_av_ln[i]);
    free(g_av_ln);
    free(g_av_li);
    for (int i = 0; i < g_av_nopt; i++)
        free(g_av_opt[i]);
    g_av_title = g_av_sub = NULL;
    g_av_ln = NULL;
    g_av_li = NULL;
    g_av_nl = g_av_nopt = 0;
    g_av_id = 0;
    g_av_kind = 0;
    g_av_w = -1;
    g_av_hot = g_av_down = 0;
    if (g_ak_timer && hAsk)
        KillTimer(hAsk, 1);
    g_ak_timer = 0;
}
/* the body, one entry per line; a diff preview's lines get their colours */
static void ak_set_body(const char *b, int mono)
{
    int n = 1, k = 0;
    for (const char *p = b; *p; p++)
        n += *p == '\n';
    g_av_ln = (wchar_t **)calloc((size_t)n, sizeof(wchar_t *));
    g_av_li = (AkLine *)calloc((size_t)n, sizeof(AkLine));
    if (!g_av_ln || !g_av_li)
        return;
    for (const char *p = b;; k++)
    {
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        char *u = (char *)malloc(len + 1);
        if (len && p[len - 1] == '\r')
            len--;
        if (u)
        {
            memcpy(u, p, len);
            u[len] = 0;
        }
        g_av_ln[k] = w_from(u ? u : "");
        g_av_li[k].st = ' ';
        if (mono && u)
        {
            if (!strncmp(u, "+ ", 2))
                g_av_li[k].st = '+';
            else if (!strncmp(u, "- ", 2))
                g_av_li[k].st = '-';
            else if (!strncmp(u, "@@", 2) || strstr(u, " line(s) removed, ") || !strcmp(u, "..."))
                g_av_li[k].st = '@';
            else if (!strncmp(u, "WARNING", 7) || !strncmp(u, "(the tool will report an error", 30))
                g_av_li[k].st = '!';
        }
        free(u);
        if (!e)
            break;
        p = e + 1;
    }
    g_av_nl = k + 1;
    while (g_av_nl > 1 && !g_av_ln[g_av_nl - 1][0])
    { /* the preview's last line break: no blank rows at the end of the code box */
        free(g_av_ln[g_av_nl - 1]);
        g_av_ln[--g_av_nl] = NULL;
    }
}
static void ak_attention(void)
{
    HWND own;
    if (G.copilot && !IsWindowVisible(hMain) && !(hPanel && IsWindowVisible(hPanel)))
        cp_show(); /* in the tray: the card would never be seen */
    own = owner_wnd();
    if (GetForegroundWindow() != GetAncestor(own, GA_ROOT))
    {
        FLASHWINFO f = {sizeof f, own, FLASHW_ALL | FLASHW_TIMERNOFG, 0, 0};
        FlashWindowEx(&f); /* in the taskbar until LlamaC is in front */
    }
}
static void ak_relayout(void)
{
    g_av_w = -1;
    layout(); /* main window, or the copilot panel (layout -> cp_relayout) */
}
/* WM_APP_ASK: show the card a tool thread waits on, or remove the one that is gone */
static void ak_sync(void)
{
    int was = g_av_id != 0, fresh = 0;
    AcquireSRWLockShared(&g_ak_lk);
    if (g_ak && g_ak->id != g_av_id)
    {
        ak_clear();
        g_av_id = g_ak->id;
        g_av_kind = g_ak->kind;
        g_av_warn = g_ak->warn;
        g_av_mono = g_ak->mono;
        g_av_title = w_from(g_ak->title);
        g_av_sub = w_from(g_ak->sub);
        ak_set_body(g_ak->body ? g_ak->body : "", g_ak->mono);
        for (int i = 0; i < g_ak->nopt && i < AK_MAXOPT; i++)
            g_av_opt[g_av_nopt++] = w_from(g_ak->opts[i]);
        g_av_sel = 0;
        g_av_scroll = 0;
        fresh = 1;
    }
    else if (!g_ak && g_av_id)
        ak_clear();
    ReleaseSRWLockShared(&g_ak_lk);
    if (fresh || was != (g_av_id != 0))
        ak_relayout();
    if (fresh)
    {
        if (!g_ak_timer && hAsk)
            g_ak_timer = (int)SetTimer(hAsk, 1, 50, NULL); /* the waiting pulse */
        ak_attention();
    }
}
/* the user answered: the waiting tool thread goes on; the card goes at once */
static void ak_answer(int choice, const char *text)
{
    AcquireSRWLockExclusive(&g_ak_lk);
    if (g_ak && g_ak->id == g_av_id && g_ak->choice == AK_NONE)
    {
        g_ak->choice = choice;
        if (text)
            g_ak->answer = xstrdup(text);
        SetEvent(g_ak->ev);
    }
    ReleaseSRWLockExclusive(&g_ak_lk);
    ak_clear();
    ak_relayout();
}
static void ak_pick(int i)
{ /* an offered answer */
    char *u;
    if (g_av_kind != AK_QUESTION || i < 0 || i >= g_av_nopt)
        return;
    u = u_from(g_av_opt[i]);
    ak_answer(i, u);
    free(u);
}
static void ak_button(int b)
{ /* 1 allow once, 2 always, 3 deny */
    if (g_av_kind == AK_APPROVE && b >= 1 && b <= 3)
        ak_answer(b == 1 ? AK_ONCE : b == 2 ? AK_ALWAYS : AK_DENY, NULL);
}

/* ---------- layout ---------- */
static HFONT ak_body_font(void)
{
    if (!g_ak_fmono)
        g_ak_fmono = CreateFontW(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, MONO);
    return g_av_mono ? g_ak_fmono : hFont;
}
#define AK_TFLAGS (DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX | DT_EXPANDTABS)
static int ak_body_max(void) { return g_av_kind == AK_APPROVE ? AK_BODY : AK_QBODY; }
static int ak_tail_h(void) { return g_av_kind == AK_APPROVE ? AK_FOOT : g_av_nopt * AK_OPT + AK_HINT; }
/* height of the card at width w, at most maxh (the body shrinks and scrolls first); also lays the body out */
static int ak_measure(int w, int maxh)
{
    HDC dc;
    HGDIOBJ of;
    int y = 0, fixed, tw = w - 44, minb;
    if (!ak_on())
        return 0;
    if (w == g_av_w && maxh == g_av_maxh)
        return g_av_h;
    dc = GetDC(hMain);
    of = SelectObject(dc, ak_body_font());
    for (int i = 0; i < g_av_nl && g_av_li; i++)
    {
        RECT r = {0, 0, tw > 40 ? tw : 40, 0};
        DrawTextW(dc, g_av_ln[i][0] ? g_av_ln[i] : L" ", -1, &r, AK_TFLAGS | DT_CALCRECT);
        g_av_li[i].y = y;
        g_av_li[i].h = r.bottom;
        y += r.bottom;
    }
    minb = g_av_nl && g_av_li ? g_av_li[0].h * (g_av_nl > 1 ? 2 : 1) : 0;
    SelectObject(dc, of);
    ReleaseDC(hMain, dc);
    g_av_bodyh = y;
    g_av_bodyvis = y < ak_body_max() ? y : ak_body_max();
    fixed = AK_HEAD + 8 + 10 + ak_tail_h() + (g_av_mono ? 12 : 0);
    if (fixed + g_av_bodyvis > maxh)
    { /* a low window: fewer body lines, the rest scrolls */
        g_av_bodyvis = maxh - fixed;
        if (g_av_bodyvis < minb)
            g_av_bodyvis = minb < g_av_bodyh ? minb : g_av_bodyh;
    }
    if (g_av_scroll > g_av_bodyh - g_av_bodyvis)
        g_av_scroll = g_av_bodyh - g_av_bodyvis > 0 ? g_av_bodyh - g_av_bodyvis : 0;
    g_av_w = w;
    g_av_maxh = maxh;
    g_av_h = fixed + g_av_bodyvis;
    return g_av_h;
}
static int ak_body_y(void) { return AK_HEAD + 8 + (g_av_mono ? 6 : 0); }
static int ak_tail_y(void) { return ak_body_y() + g_av_bodyvis + 10 + (g_av_mono ? 6 : 0); }
/* the approval buttons: label + key hint, left to right */
static void ak_btn_layout(HDC dc, int W)
{
    static const wchar_t *const lb[3] = {L"Allow once", L"Always allow", L"Deny"}, *const kh[3] = {L"Alt+Y", L"Alt+A", L"Esc"};
    int x = 16, y = ak_tail_y() + (AK_FOOT - 34) / 2 - 2;
    (void)W;
    for (int i = 0; i < 3; i++)
    {
        SIZE a = {0}, b = {0};
        SelectObject(dc, i == 0 ? hFontB : hFont);
        GetTextExtentPoint32W(dc, lb[i], (int)wcslen(lb[i]), &a);
        SelectObject(dc, hFontS);
        GetTextExtentPoint32W(dc, kh[i], (int)wcslen(kh[i]), &b);
        SetRect(&g_av_btn[i], x, y, x + a.cx + b.cx + 40, y + 34);
        x = g_av_btn[i].right + 8;
    }
}
static int ak_hit(int x, int y)
{
    POINT pt = {x, y};
    RECT rc;
    GetClientRect(hAsk, &rc);
    if (g_av_kind == AK_APPROVE)
    {
        for (int i = 0; i < 3; i++)
            if (PtInRect(&g_av_btn[i], pt))
                return i + 1;
    }
    else if (g_av_kind == AK_QUESTION)
    {
        int y0 = ak_tail_y();
        if (y >= y0 && y < y0 + g_av_nopt * AK_OPT && x >= 10 && x < rc.right - 10)
            return 10 + (y - y0) / AK_OPT;
    }
    return 0;
}

/* ---------- drawing ---------- */
/* a round badge with a glyph, drawn 4x and shrunk with HALFTONE (smooth edges in GDI), like the plan card's icons */
static void ak_badge(HDC dc, int cx, int cy, COLORREF col, COLORREF bg, const wchar_t *glyph)
{
    const int S = 24, K = 4, B = S * K;
    HDC m = CreateCompatibleDC(dc);
    HBITMAP bm = CreateCompatibleBitmap(dc, B, B);
    HGDIOBJ ob = SelectObject(m, bm);
    HBRUSH bb = CreateSolidBrush(bg), cb = CreateSolidBrush(col);
    RECT r = {0, 0, B, B}, g = {cx - S / 2, cy - S / 2, cx + S / 2, cy + S / 2};
    HGDIOBJ op, obr;
    FillRect(m, &r, bb);
    op = SelectObject(m, GetStockObject(NULL_PEN));
    obr = SelectObject(m, cb);
    Ellipse(m, 0, 0, B, B);
    SelectObject(m, op);
    SelectObject(m, obr);
    SetStretchBltMode(dc, HALFTONE);
    SetBrushOrgEx(dc, 0, 0, NULL);
    StretchBlt(dc, g.left, g.top, S, S, m, 0, 0, B, B, SRCCOPY);
    SelectObject(m, ob);
    DeleteObject(bm);
    DeleteDC(m);
    DeleteObject(bb);
    DeleteObject(cb);
    SelectObject(dc, hFontB);
    SetTextColor(dc, RGB(255, 255, 255));
    DrawTextW(dc, glyph, -1, &g, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}
/* the code box: in the light theme cCodeBg is almost the card's own grey (243 vs 240), so it is white there */
static COLORREF ak_codebg(void) { return G.dark ? cCodeBg : cBg; }
static COLORREF ak_amber(void) { return G.dark ? RGB(251, 191, 36) : RGB(217, 119, 6); }
static void ak_paint(HWND h)
{
    PAINTSTRUCT ps;
    HDC wdc = BeginPaint(h, &ps), dc;
    RECT rc, r;
    HBITMAP bm, ob;
    int W, H, by, ty;
    COLORREF sub = cSurf, acc = g_av_warn ? ak_amber() : cAccent, ln;
    double ph = fmod(qpc_ms(), 1600.0) / 1600.0;
    GetClientRect(h, &rc);
    W = rc.right;
    H = rc.bottom;
    if (W <= 0 || H <= 0 || !ak_on())
    {
        EndPaint(h, &ps);
        return;
    }
    dc = CreateCompatibleDC(wdc);
    bm = CreateCompatibleBitmap(wdc, W, H);
    ob = (HBITMAP)SelectObject(dc, bm);
    FillRect(dc, &rc, hbrBg);
    SetBkMode(dc, TRANSPARENT);
    ln = blend(cBorder, acc, 35 + (int)(45 * (0.5 - 0.5 * cos(ph * 2 * 3.14159)))); /* the waiting pulse */
    rrect(dc, &rc, 16, sub, ln);
    { /* a second line inside makes the border 2 px */
        RECT in = rc;
        HGDIOBJ obr = SelectObject(dc, GetStockObject(NULL_BRUSH));
        HPEN p = CreatePen(PS_SOLID, 1, ln);
        HGDIOBJ op = SelectObject(dc, p);
        InflateRect(&in, -1, -1);
        RoundRect(dc, in.left, in.top, in.right, in.bottom, 14, 14);
        SelectObject(dc, op);
        SelectObject(dc, obr);
        DeleteObject(p);
    }
    /* header */
    ak_badge(dc, 28, AK_HEAD / 2, acc, sub, g_av_kind == AK_APPROVE ? L"!" : L"?");
    {
        int right = W - 16;
        if (genConv && genConv != cur && genConv->name)
        { /* the waiting chat is not the one shown */
            wchar_t t[120], *nm = w_from(genConv->name);
            RECT cr = {W / 2, 8, W - 16, 30};
            _snwprintf(t, 120, L"in “%.60ls”", nm ? nm : L"");
            t[119] = 0;
            free(nm);
            SelectObject(dc, hFontS);
            SetTextColor(dc, cDim);
            DrawTextW(dc, t, -1, &cr, DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX | DT_CALCRECT);
            cr.left = W - 16 - (cr.right - cr.left);
            cr.right = W - 16;
            cr.top = 8;
            cr.bottom = 30;
            DrawTextW(dc, t, -1, &cr, DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
            right = cr.left - 10;
        }
        SetRect(&r, 50, 8, right, 30);
        SelectObject(dc, hFontB);
        SetTextColor(dc, cFg);
        DrawTextW(dc, g_av_title ? g_av_title : L"", -1, &r, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        if (g_av_sub && *g_av_sub)
        {
            SetRect(&r, 50, 29, W - 16, 49);
            SelectObject(dc, hFontS);
            SetTextColor(dc, g_av_warn ? ak_amber() : cDim);
            DrawTextW(dc, g_av_sub, -1, &r, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
        else if (g_av_kind == AK_QUESTION)
        {
            SetRect(&r, 50, 29, W - 16, 49);
            SelectObject(dc, hFontS);
            SetTextColor(dc, cDim);
            DrawTextW(dc, L"It waits for your answer", -1, &r, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        }
    }
    { /* the line under the header */
        HBRUSH lb = CreateSolidBrush(blend(sub, cBorder, 60));
        RECT line = {12, AK_HEAD - 1, W - 12, AK_HEAD};
        FillRect(dc, &line, lb);
        DeleteObject(lb);
    }
    /* body */
    by = ak_body_y();
    if (g_av_mono && g_av_bodyvis > 0)
    { /* a code box */
        RECT cb = {12, by - 6, W - 12, by + g_av_bodyvis + 6};
        rrect(dc, &cb, 10, ak_codebg(), blend(ak_codebg(), cBorder, 50));
    }
    if (g_av_bodyvis > 0 && g_av_li)
    {
        HRGN clip = CreateRectRgn(13, by, W - 13, by + g_av_bodyvis);
        SelectClipRgn(dc, clip);
        SelectObject(dc, ak_body_font());
        for (int i = 0; i < g_av_nl; i++)
        {
            AkLine *li = &g_av_li[i];
            int y = by + li->y - g_av_scroll;
            COLORREF fg = g_av_mono ? cCode : cFg;
            if (y + li->h < by || y > by + g_av_bodyvis)
                continue;
            if (li->st == '+' || li->st == '-')
            {
                RECT bg = {13, y, W - 13, y + li->h};
                HBRUSH b = CreateSolidBrush(blend(ak_codebg(), li->st == '+' ? tv_green() : cErr, G.dark ? 22 : 16));
                FillRect(dc, &bg, b);
                DeleteObject(b);
                fg = cFg;
            }
            else if (li->st == '@')
                fg = cDim;
            else if (li->st == '!')
                fg = ak_amber();
            SetRect(&r, 22, y, W - 22, y + li->h);
            SetTextColor(dc, fg);
            DrawTextW(dc, g_av_ln[i][0] ? g_av_ln[i] : L" ", -1, &r, AK_TFLAGS);
        }
        SelectClipRgn(dc, NULL);
        DeleteObject(clip);
        if (g_av_bodyh > g_av_bodyvis)
        { /* a thin scroll indicator; the wheel scrolls */
            int sh = g_av_bodyvis * g_av_bodyvis / g_av_bodyh, sy = by + (g_av_bodyvis - sh) * g_av_scroll / (g_av_bodyh - g_av_bodyvis);
            RECT sb = {W - 19, sy, W - 16, sy + (sh < 12 ? 12 : sh)};
            rrect(dc, &sb, 3, blend(ak_codebg(), cDim, 60), blend(ak_codebg(), cDim, 60));
        }
    }
    /* tail */
    ty = ak_tail_y();
    if (g_av_kind == AK_APPROVE)
    {
        static const wchar_t *const lb[3] = {L"Allow once", L"Always allow", L"Deny"}, *const kh[3] = {L"Alt+Y", L"Alt+A", L"Esc"};
        ak_btn_layout(dc, W);
        for (int i = 0; i < 3; i++)
        {
            RECT b = g_av_btn[i], t = b, k = b;
            int hot = g_av_hot == i + 1, down = hot && g_av_down == i + 1;
            COLORREF bg, fg, kf;
            if (i == 0)
            {
                bg = cAccent;
                if (hot)
                    bg = adj(bg, 22);
                if (down)
                    bg = adj(bg, -28);
                fg = RGB(255, 255, 255);
                kf = blend(bg, fg, 70);
                rrect(dc, &b, 14, bg, bg);
            }
            else
            {
                bg = hot ? adj(sub, G.dark ? 14 : -6) : sub;
                if (down)
                    bg = adj(bg, G.dark ? 14 : -10);
                fg = hot ? (i == 2 ? cErr : cFg) : cFg;
                kf = cDim;
                rrect(dc, &b, 14, bg, cBorder);
            }
            t.left += 14;
            SelectObject(dc, i == 0 ? hFontB : hFont);
            SetTextColor(dc, fg);
            DrawTextW(dc, lb[i], -1, &t, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            k.right -= 12;
            SelectObject(dc, hFontS);
            SetTextColor(dc, kf);
            DrawTextW(dc, kh[i], -1, &k, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
        { /* what "Always" means, only when it fits whole (the copilot panel is narrow) */
            static const wchar_t note[] = L"Always = this tool, until LlamaC restarts";
            RECT n = {g_av_btn[2].right + 16, g_av_btn[2].top, W - 16, g_av_btn[2].bottom};
            SIZE sz = {0};
            SelectObject(dc, hFontS);
            GetTextExtentPoint32W(dc, note, (int)wcslen(note), &sz);
            if (sz.cx <= n.right - n.left)
            {
                SetTextColor(dc, cDim);
                DrawTextW(dc, note, -1, &n, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
        }
    }
    else
    {
        wchar_t hint[160];
        for (int i = 0; i < g_av_nopt; i++)
        {
            int y = ty + i * AK_OPT, hot = g_av_hot == 10 + i, sel = g_av_sel == i;
            RECT row = {10, y + 2, W - 10, y + AK_OPT - 2}, chip = {20, y + 7, 40, y + AK_OPT - 7};
            wchar_t num[4];
            if (hot || sel)
            {
                COLORREF rb = blend(sub, cAccent, hot ? (G.dark ? 20 : 12) : (G.dark ? 11 : 7));
                rrect(dc, &row, 10, rb, rb);
            }
            rrect(dc, &chip, 8, sel || hot ? cAccent : blend(sub, cBorder, 80), sel || hot ? cAccent : blend(sub, cBorder, 80));
            _snwprintf(num, 4, L"%d", i + 1);
            num[3] = 0;
            SelectObject(dc, hFontXS);
            SetTextColor(dc, sel || hot ? RGB(255, 255, 255) : cDim);
            DrawTextW(dc, num, -1, &chip, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SetRect(&r, 50, y, W - 20, y + AK_OPT);
            SelectObject(dc, sel ? hFontB : hFont);
            SetTextColor(dc, cFg);
            DrawTextW(dc, g_av_opt[i], -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
        if (g_av_nopt)
            _snwprintf(hint, 160, L"Click an answer or press Alt+1-%d (Enter in the empty box: the marked one)  ·  or type your own below and press Enter  ·  Esc: no answer",
                       g_av_nopt);
        else
            _snwprintf(hint, 160, L"Type your answer in the box below and press Enter  ·  Esc: no answer");
        hint[159] = 0;
        SetRect(&r, 20, ty + g_av_nopt * AK_OPT, W - 16, ty + g_av_nopt * AK_OPT + AK_HINT - 4);
        SelectObject(dc, hFontS);
        {
            SIZE sz = {0};
            GetTextExtentPoint32W(dc, hint, (int)wcslen(hint), &sz);
            if (sz.cx > r.right - r.left)
            { /* narrow (copilot panel): the short form, so "Esc" is not cut off */
                if (g_av_nopt)
                    _snwprintf(hint, 160, L"Click or Alt+1-%d  \u00B7  or type below + Enter  \u00B7  Esc: no answer", g_av_nopt);
                else
                    _snwprintf(hint, 160, L"Type below + Enter  \u00B7  Esc: no answer");
                hint[159] = 0;
            }
        }
        SetTextColor(dc, cDim);
        DrawTextW(dc, hint, -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    BitBlt(wdc, 0, 0, W, H, dc, 0, 0, SRCCOPY);
    SelectObject(dc, ob);
    DeleteObject(bm);
    DeleteDC(dc);
    EndPaint(h, &ps);
}

/* ---------- keys ---------- */
/* the text in the input box is the answer to the question; 0 = the box is empty */
static int ak_send_typed(void)
{
    char *t = get_text(hInput), *s = t, *e;
    int sent;
    while (*s == ' ' || *s == '\r' || *s == '\n' || *s == '\t')
        s++;
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\r' || e[-1] == '\n' || e[-1] == '\t'))
        *--e = 0;
    sent = *s != 0;
    if (sent)
    {
        SetWindowTextW(hInput, L"");
        ak_answer(AK_TYPED, s);
    }
    free(t);
    return sent;
}
/* InputProc (main_window.h), after the "/name" popup: Enter answers a question (typed text, else the marked answer),
   Up / Down in an empty box mark another answer, Esc denies / closes */
static int ak_input_key(UINT m, WPARAM w)
{
    if (m == WM_CHAR && g_av_eat && (WPARAM)g_av_eat == w)
    {
        g_av_eat = 0;
        return 1;
    }
    if (!ak_on() || m != WM_KEYDOWN)
        return 0;
    if (w == VK_ESCAPE)
    {
        g_av_eat = 27;
        if (g_av_kind == AK_APPROVE)
            ak_button(3);
        else
            ak_answer(AK_NONE, NULL);
        return 1;
    }
    if (g_av_kind != AK_QUESTION)
        return 0;
    if (w == VK_RETURN && !(GetKeyState(VK_SHIFT) & 0x8000))
    {
        g_av_eat = '\r';
        if (!ak_send_typed() && g_av_nopt)
            ak_pick(g_av_sel);
        return 1;
    }
    if ((w == VK_UP || w == VK_DOWN) && g_av_nopt && GetWindowTextLengthW(hInput) == 0)
    {
        g_av_sel = (g_av_sel + (w == VK_DOWN ? 1 : g_av_nopt - 1)) % g_av_nopt;
        InvalidateRect(hAsk, NULL, FALSE);
        return 1;
    }
    return 0;
}
/* the message loop (main_window.h wWinMain): Alt+Y / A / N and Alt+1..8 anywhere in LlamaC's windows; Esc in the
   chat view or on the card. 1 = taken */
static int ak_loop_key(const MSG *msg)
{
    HWND root;
    if (!ak_on() || (msg->message != WM_SYSKEYDOWN && msg->message != WM_KEYDOWN))
        return 0;
    root = GetAncestor(msg->hwnd, GA_ROOT);
    if (root != hMain && !(hPanel && root == hPanel))
        return 0; /* Settings and other dialogs keep their keys */
    if (msg->message == WM_SYSKEYDOWN)
    {
        WPARAM k = msg->wParam;
        if (g_av_kind == AK_APPROVE && (k == 'Y' || k == 'A' || k == 'N'))
        {
            ak_button(k == 'Y' ? 1 : k == 'A' ? 2 : 3);
            return 1;
        }
        if (g_av_kind == AK_QUESTION && k >= '1' && k < (WPARAM)('1' + g_av_nopt))
        {
            ak_pick((int)(k - '1'));
            return 1;
        }
        return 0;
    }
    if (msg->wParam == VK_ESCAPE && (msg->hwnd == hChat || msg->hwnd == hAsk))
    {
        if (g_av_kind == AK_APPROVE)
            ak_button(3);
        else
            ak_answer(AK_NONE, NULL);
        return 1;
    }
    return 0;
}

static LRESULT CALLBACK AskProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m)
    {
    case WM_PAINT:
        ak_paint(h);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_TIMER:
        if (w == 1)
        {
            if (ak_on() && IsWindowVisible(h))
                InvalidateRect(h, NULL, FALSE);
            else if (!ak_on())
            {
                KillTimer(h, 1);
                g_ak_timer = 0;
            }
        }
        return 0;
    case WM_MOUSEMOVE:
    {
        int hot = ak_hit(GET_X_LPARAM(l), GET_Y_LPARAM(l));
        if (hot != g_av_hot)
        {
            TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, h, 0};
            TrackMouseEvent(&t);
            g_av_hot = hot;
            InvalidateRect(h, NULL, FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        g_av_hot = 0;
        InvalidateRect(h, NULL, FALSE);
        return 0;
    case WM_SETCURSOR:
        SetCursor(LoadCursorW(NULL, g_av_hot ? IDC_HAND : IDC_ARROW));
        return TRUE;
    case WM_LBUTTONDOWN:
        g_av_down = ak_hit(GET_X_LPARAM(l), GET_Y_LPARAM(l));
        InvalidateRect(h, NULL, FALSE);
        return 0;
    case WM_LBUTTONUP:
    {
        int hit = ak_hit(GET_X_LPARAM(l), GET_Y_LPARAM(l)), down = g_av_down;
        g_av_down = 0;
        InvalidateRect(h, NULL, FALSE);
        if (!hit || hit != down)
            return 0; /* a press that began elsewhere is not a click */
        if (hit >= 10)
            ak_pick(hit - 10);
        else
            ak_button(hit);
        if (IsWindowVisible(hInput))
            SetFocus(hInput);
        return 0;
    }
    case WM_MOUSEWHEEL:
        if (g_av_bodyh > g_av_bodyvis)
        {
            int k, s, step = g_av_li && g_av_nl ? g_av_li[0].h * 3 : 48;
            g_av_wacc += GET_WHEEL_DELTA_WPARAM(w);
            k = g_av_wacc / WHEEL_DELTA; /* whole notches; a touchpad's small steps add up */
            g_av_wacc -= k * WHEEL_DELTA;
            s = g_av_scroll - k * step;
            if (s > g_av_bodyh - g_av_bodyvis)
                s = g_av_bodyh - g_av_bodyvis;
            if (s < 0)
                s = 0;
            if (s != g_av_scroll)
            {
                g_av_scroll = s;
                InvalidateRect(h, NULL, FALSE);
            }
            return 0;
        }
        return SendMessageW(hChat, m, w, l); /* the chat scrolls instead */
    }
    return DefWindowProcW(h, m, w, l);
}
static void ak_create(HWND parent)
{
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = AskProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = L"LCAsk";
    RegisterClassExW(&wc);
    hAsk = CreateWindowExW(0, L"LCAsk", L"", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 10, 10, parent, NULL, wc.hInstance, NULL);
}

#endif /* LLAMAC_ASKVIEW_H */
