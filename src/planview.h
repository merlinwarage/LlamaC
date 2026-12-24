/* planview.h - the plan card: the chat's latest update_plan checklist, docked above the composer so it stays in view
   while the chat scrolls. Header: chevron, "Plan", a progress bar, "3 / 7", the current step (when folded), close.
   Rows: a status icon (pending ring, a spinning arc for the step in progress, a green check that pops in when a step
   is done, with a short green flash of its row) and the step text. Shown while the plan has open steps, or was
   updated in the current turn (a finished plan of an earlier task goes away); x hides it until the plan changes.
   Memory only. */
#ifndef LLAMAC_PLANVIEW_H
#define LLAMAC_PLANVIEW_H

#define PV_HEAD 38    /* header row height */
#define PV_ROW 26     /* step row height */
#define PV_MAXROWS 6  /* more steps scroll (wheel) */
#define PV_POP_MS 900 /* check pop + row flash */
typedef struct
{
    char st; /* ' ' pending, '~' in progress, 'x' done (loop.h LoopItem) */
    char *text;
    double pop; /* qpc ms when it became done here (animation), 0 = none */
} PvItem;
static HWND hPlan;
static PvItem g_pv[LOOP_MAX_PLAN];
static int g_pvn, g_pv_vis, g_pv_open = 1, g_pv_scroll, g_pv_h, g_pv_hot, g_pv_timer, g_pv_turn;
static unsigned long long g_pv_sig, g_pv_hide_sig;
static double g_pv_prog = -1, g_pv_t; /* the progress bar as drawn (eases to the real value) */
static Conv *g_pv_conv;
static int g_pv_cnt = -1, g_pv_leaf = -1;
static const char *g_pv_tc;
static HFONT g_pv_fstrike;
static int g_pv_wacc, g_pv_down; /* wheel delta not yet scrolled (touchpads send small steps); a press on the header */
typedef struct
{ /* a drawn icon that does not move (pending, done, paused): drawn once per state and colours */
    char st;
    int dark;
    COLORREF bg, acc, dim;
    HBITMAP bm;
} PvIcon;
#define PV_ICONS 8
static PvIcon g_pv_ic[PV_ICONS];
static int g_pv_icn;

static int pv_done(void)
{
    int d = 0;
    for (int i = 0; i < g_pvn; i++)
        d += g_pv[i].st == 'x';
    return d;
}
static int pv_working(void) { return busy && cur && cur == genConv; }
static int pv_height(void)
{
    int rows = g_pvn < PV_MAXROWS ? g_pvn : PV_MAXROWS;
    if (!g_pv_vis)
        return 0;
    return PV_HEAD + (g_pv_open ? rows * PV_ROW + 8 : 0);
}
/* the latest plan on the chat's path: the last update_plan call, else the plan carried in a LlamaC Loop note or a
   compression summary's exact record (first node). *in_turn: the plan was written after the latest turn start. */
static void pv_scan(Conv *c, LoopState *st, int *in_turn)
{
    int *p, n = conv_path(c, &p), last = -1, at = -1;
    memset(st, 0, sizeof *st);
    for (int i = 0; i < n; i++)
        if (turn_start(&c->n[p[i]]))
            last = i;
    for (int i = n - 1; i >= 0 && at < 0; i--)
    {
        Node *m = &c->n[p[i]];
        if (m->role == ROLE_ASSIST && m->tcalls && strstr(m->tcalls, "update_plan"))
        {
            loop_tcalls(st, m->tcalls);
            if (st->have_plan)
                at = i;
            else
            {
                loop_free(st);
                memset(st, 0, sizeof *st);
            }
        }
    }
    if (at < 0 && n > 0 && c->n[p[0]].role == ROLE_SYS)
    {
        loop_scan_range(c, p, 1, st);
        at = 0;
    }
    *in_turn = at > last;
    free(p);
}
static void pv_timer_on(void)
{
    if (!g_pv_timer && hPlan)
    {
        g_pv_t = qpc_ms();
        g_pv_timer = (int)SetTimer(hPlan, 1, 16, NULL);
    }
}
static void layout(void); /* main_window.h */
static void plan_layout_changed(void)
{ /* the card appeared, went or changed height: the chat view gets the rest; a followed chat stays at the bottom */
    layout();
    if (g_follow)
        SendMessageW(hChat, WM_VSCROLL, SB_BOTTOM, 0);
}
/* after every render_all: reads the plan again when the chat's path changed */
static void plan_refresh(void)
{
    LoopState st;
    int turn = 0, h0 = g_pv_h, v0 = g_pv_vis, newconv;
    unsigned long long sig = 1469598103934665603ULL;
    const char *tc;
    if (hQueue && g_qn)
        InvalidateRect(hQueue, NULL, FALSE); /* its rows name the chat when another one is shown */
    if (!hPlan)
        return;
    tc = cur && cur->leaf >= 0 && cur->leaf < cur->cnt ? cur->n[cur->leaf].tcalls : NULL;
    newconv = cur != g_pv_conv;
    if (!newconv && cur && cur->cnt == g_pv_cnt && cur->leaf == g_pv_leaf && tc == g_pv_tc)
        goto show; /* nothing new on the path: only the working state or copilot hosting may have changed */
    g_pv_conv = cur;
    g_pv_cnt = cur ? cur->cnt : -1;
    g_pv_leaf = cur ? cur->leaf : -1;
    g_pv_tc = tc;
    memset(&st, 0, sizeof st);
    if (cur)
        pv_scan(cur, &st, &turn);
    for (int i = 0; i < st.nplan; i++)
    {
        sig = (sig ^ (unsigned char)st.plan[i].st) * 1099511628211ULL;
        for (const char *q = st.plan[i].text; *q; q++)
            sig = (sig ^ (unsigned char)*q) * 1099511628211ULL;
    }
    if (sig != g_pv_sig || newconv)
    {
        double now = qpc_ms();
        PvItem old[LOOP_MAX_PLAN];
        int on = g_pvn, cur_i = -1;
        memcpy(old, g_pv, sizeof(PvItem) * (size_t)on);
        for (int i = 0; i < st.nplan; i++)
        {
            g_pv[i].st = st.plan[i].st;
            g_pv[i].text = xstrdup(st.plan[i].text);
            g_pv[i].pop = 0;
            for (int k = 0; k < on && !newconv; k++)
                if (!strcmp(old[k].text, g_pv[i].text))
                { /* the same step: done just now -> the check pops in; a running pop goes on */
                    g_pv[i].pop = st.plan[i].st == 'x' && old[k].st != 'x' ? now : old[k].st == 'x' ? old[k].pop : 0;
                    break;
                }
            if (g_pv[i].st == '~' && cur_i < 0)
                cur_i = i;
        }
        for (int k = 0; k < on; k++)
            free(old[k].text);
        g_pvn = st.nplan;
        g_pv_sig = sig;
        if (cur_i < 0)
            for (int i = 0; i < g_pvn && cur_i < 0; i++)
                if (g_pv[i].st == ' ')
                    cur_i = i;
        g_pv_scroll = cur_i > 1 ? cur_i - 1 : 0; /* the current step in view, one done step above it */
        if (g_pv_scroll > g_pvn - PV_MAXROWS)
            g_pv_scroll = g_pvn > PV_MAXROWS ? g_pvn - PV_MAXROWS : 0;
        if (newconv || g_pv_prog < 0)
            g_pv_prog = g_pvn ? (double)pv_done() / g_pvn : 0;
    }
    loop_free(&st);
    g_pv_turn = turn;
show:
    g_pv_vis = g_pvn > 0 && !g_cp_on && g_pv_sig != g_pv_hide_sig && (pv_done() < g_pvn || g_pv_turn);
    g_pv_h = pv_height();
    if (g_pv_vis)
    {
        InvalidateRect(hPlan, NULL, FALSE);
        pv_timer_on();
    }
    if (g_pv_h != h0 || g_pv_vis != v0)
        plan_layout_changed();
}

/* ---------- drawing ---------- */
static void pv_pen_line(HDC dc, int x1, int y1, int x2, int y2)
{
    MoveToEx(dc, x1, y1, NULL);
    LineTo(dc, x2, y2);
}
/* a status icon, drawn 4x larger and shrunk with HALFTONE (smooth edges in GDI). age: ms since it became done (pop),
   ang: spinner angle in degrees (< 0: not spinning) */
static void pv_icon(HDC dc, int cx, int cy, char st, double age, double ang, COLORREF bg)
{
    const int S = 18, K = 4, B = S * K;
    int still = st == ' ' || (st == '~' && ang < 0) || (st == 'x' && (age < 0 || age >= PV_POP_MS)); /* not while its row flashes (bg changes) */
    HDC m;
    HBITMAP bm, ob;
    HBRUSH bb;
    RECT r = {0, 0, B, B};
    double c = B / 2.0, rad = B * 0.40;
    if (still)
        for (int i = 0; i < g_pv_icn; i++)
        {
            PvIcon *e = &g_pv_ic[i];
            if (e->st == st && e->dark == G.dark && e->bg == bg && e->acc == cAccent && e->dim == cDim)
            {
                HDC t = CreateCompatibleDC(dc);
                HGDIOBJ o = SelectObject(t, e->bm);
                BitBlt(dc, cx - S / 2, cy - S / 2, S, S, t, 0, 0, SRCCOPY);
                SelectObject(t, o);
                DeleteDC(t);
                return;
            }
        }
    m = CreateCompatibleDC(dc);
    bm = CreateCompatibleBitmap(dc, B, B);
    ob = (HBITMAP)SelectObject(m, bm);
    bb = CreateSolidBrush(bg);
    FillRect(m, &r, bb);
    DeleteObject(bb);
    if (st == 'x')
    {
        double u = age >= 0 && age < 350 ? age / 350.0 : 1, sc = u < 1 ? 0.55 + 0.45 * u + 0.28 * sin(3.14159 * u) : 1;
        double R = rad * sc + K * 0.5;
        HBRUSH g = CreateSolidBrush(tv_green());
        HPEN np = (HPEN)SelectObject(m, GetStockObject(NULL_PEN));
        HGDIOBJ og = SelectObject(m, g);
        HPEN wp;
        Ellipse(m, (int)(c - R), (int)(c - R), (int)(c + R), (int)(c + R));
        SelectObject(m, og);
        SelectObject(m, np);
        DeleteObject(g);
        if (u > 0.35)
        { /* the check is drawn once the dot has grown */
            LOGBRUSH lb = {BS_SOLID, G.dark ? RGB(10, 30, 18) : RGB(255, 255, 255), 0};
            POINT pt[3] = {{(int)(c - R * 0.45), (int)(c + R * 0.02)}, {(int)(c - R * 0.12), (int)(c + R * 0.34)}, {(int)(c + R * 0.48), (int)(c - R * 0.30)}};
            wp = ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND | PS_JOIN_ROUND, (DWORD)(R * 0.24), &lb, 0, NULL);
            og = SelectObject(m, wp);
            Polyline(m, pt, 3);
            SelectObject(m, og);
            DeleteObject(wp);
        }
    }
    else
    {
        LOGBRUSH lb = {BS_SOLID, st == '~' ? blend(bg, cAccent, ang >= 0 ? 30 : 100) : blend(bg, cDim, 55), 0};
        HPEN rp = ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND, (DWORD)(K * 2), &lb, 0, NULL);
        HGDIOBJ op = SelectObject(m, rp), obr = SelectObject(m, GetStockObject(NULL_BRUSH));
        Ellipse(m, (int)(c - rad), (int)(c - rad), (int)(c + rad), (int)(c + rad));
        SelectObject(m, op);
        DeleteObject(rp);
        if (st == '~' && ang >= 0)
        { /* a quarter arc runs around the ring */
            double a0 = ang * 3.14159 / 180, a1 = a0 + 1.75;
            LOGBRUSH la = {BS_SOLID, cAccent, 0};
            HPEN ap = ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND, (DWORD)(K * 2.4), &la, 0, NULL);
            op = SelectObject(m, ap);
            SetArcDirection(m, AD_CLOCKWISE);
            Arc(m, (int)(c - rad), (int)(c - rad), (int)(c + rad), (int)(c + rad), (int)(c + rad * cos(a0)), (int)(c + rad * sin(a0)),
                (int)(c + rad * cos(a1)), (int)(c + rad * sin(a1)));
            SelectObject(m, op);
            DeleteObject(ap);
        }
        else if (st == '~')
        { /* not working now: a dot in the ring */
            HBRUSH d = CreateSolidBrush(cAccent);
            HGDIOBJ od = SelectObject(m, d), np = SelectObject(m, GetStockObject(NULL_PEN));
            Ellipse(m, (int)(c - rad * 0.42), (int)(c - rad * 0.42), (int)(c + rad * 0.42), (int)(c + rad * 0.42));
            SelectObject(m, od);
            SelectObject(m, np);
            DeleteObject(d);
        }
        SelectObject(m, obr);
    }
    if (still)
    { /* keep the shrunk icon: the card repaints at 60 fps while a step runs, only the spinner changes */
        PvIcon *e = &g_pv_ic[g_pv_icn < PV_ICONS ? g_pv_icn++ : (int)(GetTickCount() % PV_ICONS)];
        HDC t = CreateCompatibleDC(dc);
        HGDIOBJ o;
        if (e->bm)
            DeleteObject(e->bm);
        e->st = st;
        e->dark = G.dark;
        e->bg = bg;
        e->acc = cAccent;
        e->dim = cDim;
        e->bm = CreateCompatibleBitmap(dc, S, S);
        o = SelectObject(t, e->bm);
        SetStretchBltMode(t, HALFTONE);
        SetBrushOrgEx(t, 0, 0, NULL);
        StretchBlt(t, 0, 0, S, S, m, 0, 0, B, B, SRCCOPY);
        BitBlt(dc, cx - S / 2, cy - S / 2, S, S, t, 0, 0, SRCCOPY);
        SelectObject(t, o);
        DeleteDC(t);
    }
    else
    {
        SetStretchBltMode(dc, HALFTONE);
        SetBrushOrgEx(dc, 0, 0, NULL);
        StretchBlt(dc, cx - S / 2, cy - S / 2, S, S, m, 0, 0, B, B, SRCCOPY);
    }
    SelectObject(m, ob);
    DeleteObject(bm);
    DeleteDC(m);
}
static void pv_text(HDC dc, const char *s, RECT *r, COLORREF col, HFONT f, UINT fl)
{
    wchar_t *w = w_from(s);
    SelectObject(dc, f);
    SetTextColor(dc, col);
    DrawTextW(dc, w, -1, r, fl | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    free(w);
}
static void pv_paint(HWND h)
{
    PAINTSTRUCT ps;
    HDC wdc = BeginPaint(h, &ps), dc;
    RECT rc, card, r;
    HBITMAP bm, ob;
    int W, H, done = pv_done(), all = g_pvn && done == g_pvn, cur_i = -1, work = pv_working();
    double now = qpc_ms();
    wchar_t cnt[32];
    COLORREF sub = cSurf;
    GetClientRect(h, &rc);
    W = rc.right;
    H = rc.bottom;
    if (W <= 0 || H <= 0)
    {
        EndPaint(h, &ps);
        return;
    }
    dc = CreateCompatibleDC(wdc);
    bm = CreateCompatibleBitmap(wdc, W, H);
    ob = (HBITMAP)SelectObject(dc, bm);
    FillRect(dc, &rc, hbrBg);
    SetBkMode(dc, TRANSPARENT);
    card = rc;
    rrect(dc, &card, 16, sub, cBorder);
    for (int i = 0; i < g_pvn && cur_i < 0; i++)
        if (g_pv[i].st == '~')
            cur_i = i;
    /* header */
    SetRect(&r, 12, 0, 28, PV_HEAD);
    pv_text(dc, g_pv_open ? "\xE2\x96\xBE" : "\xE2\x96\xB8", &r, cDim, hFont, DT_CENTER);
    SetRect(&r, 30, 0, 80, PV_HEAD);
    pv_text(dc, "Plan", &r, cFg, hFontB, DT_LEFT);
    {
        RECT tr = {78, PV_HEAD / 2 - 3, 78 + 110, PV_HEAD / 2 + 3}, fr = tr;
        int fw = (int)((tr.right - tr.left) * (g_pv_prog < 0 ? 0 : g_pv_prog) + 0.5);
        COLORREF fc = all ? tv_green() : cAccent;
        rrect(dc, &tr, 6, blend(sub, cBorder, 70), blend(sub, cBorder, 70));
        if (fw >= 4)
        {
            fr.right = fr.left + fw;
            rrect(dc, &fr, 6, fc, fc);
        }
    }
    _snwprintf(cnt, 32, L"%d / %d", done, g_pvn);
    cnt[31] = 0;
    SelectObject(dc, hFont);
    SetTextColor(dc, all ? tv_green() : cDim);
    SetRect(&r, 198, 0, 260, PV_HEAD);
    DrawTextW(dc, cnt, -1, &r, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    if (!g_pv_open || all)
    { /* folded: the step being worked on; all done: say so */
        const char *t = all ? "All steps done" : cur_i >= 0 ? g_pv[cur_i].text : NULL;
        for (int i = 0; i < g_pvn && !t; i++)
            if (g_pv[i].st == ' ')
                t = g_pv[i].text;
        if (t)
        {
            SetRect(&r, 258, 0, W - 40, PV_HEAD);
            pv_text(dc, t, &r, all ? tv_green() : cFg, all ? hFontB : hFont, DT_LEFT | DT_END_ELLIPSIS);
        }
    }
    { /* close: hides the card until the plan changes */
        RECT x = {W - 34, PV_HEAD / 2 - 12, W - 10, PV_HEAD / 2 + 12};
        if (g_pv_hot == 2)
            rrect(dc, &x, 24, blend(sub, cFg, 10), blend(sub, cFg, 10));
        pv_text(dc, "\xE2\x9C\x95", &x, g_pv_hot == 2 ? cFg : cDim, hFont, DT_CENTER);
    }
    if (g_pv_open && g_pvn)
    {
        HRGN clip = CreateRectRgn(1, PV_HEAD, W - 1, H - 4);
        HBRUSH lb = CreateSolidBrush(blend(sub, cBorder, 60));
        RECT line = {12, PV_HEAD - 1, W - 12, PV_HEAD};
        FillRect(dc, &line, lb);
        DeleteObject(lb);
        SelectClipRgn(dc, clip);
        if (!g_pv_fstrike)
            g_pv_fstrike = CreateFontW(-15, 0, 0, 0, FW_NORMAL, 0, 0, TRUE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        for (int i = g_pv_scroll; i < g_pvn && i < g_pv_scroll + PV_MAXROWS; i++)
        {
            PvItem *it = &g_pv[i];
            int y = PV_HEAD + 4 + (i - g_pv_scroll) * PV_ROW;
            double age = it->pop > 0 ? now - it->pop : -1;
            COLORREF rb = sub;
            if (age >= 0 && age < PV_POP_MS)
            { /* a step just done: its row flashes green and fades */
                RECT fl = {6, y + 1, W - 6, y + PV_ROW - 1};
                int pct = (int)(30 * (1 - age / PV_POP_MS));
                rb = blend(sub, tv_green(), pct);
                rrect(dc, &fl, 10, rb, rb);
            }
            else if (i == cur_i)
            {
                RECT fl = {6, y + 1, W - 6, y + PV_ROW - 1};
                rb = blend(sub, cAccent, G.dark ? 12 : 7);
                rrect(dc, &fl, 10, rb, rb);
            }
            pv_icon(dc, 24, y + PV_ROW / 2, it->st, age, it->st == '~' && work ? fmod(now * 0.36, 360.0) : -1, rb);
            SetRect(&r, 42, y, W - 16, y + PV_ROW);
            pv_text(dc, it->text, &r, it->st == 'x' ? cDim : cFg, it->st == 'x' ? g_pv_fstrike : it->st == '~' ? hFontB : hFont,
                    DT_LEFT | DT_END_ELLIPSIS);
        }
        if (g_pvn > PV_MAXROWS)
        { /* a thin scroll indicator */
            int th = H - PV_HEAD - 12, sh = th * PV_MAXROWS / g_pvn, sy = PV_HEAD + 6 + (th - sh) * g_pv_scroll / (g_pvn - PV_MAXROWS);
            RECT sb = {W - 6, sy, W - 3, sy + sh};
            rrect(dc, &sb, 3, blend(sub, cDim, 50), blend(sub, cDim, 50));
        }
        SelectClipRgn(dc, NULL);
        DeleteObject(clip);
    }
    BitBlt(wdc, 0, 0, W, H, dc, 0, 0, SRCCOPY);
    SelectObject(dc, ob);
    DeleteObject(bm);
    DeleteDC(dc);
    EndPaint(h, &ps);
}
/* panel timer 1: progress ease, pops, spinner; stops when nothing moves */
static void pv_tick(HWND h)
{
    double now = qpc_ms(), dt = now - g_pv_t, to = g_pvn ? (double)pv_done() / g_pvn : 0;
    int more = 0;
    g_pv_t = now;
    if (dt > 100)
        dt = 100;
    if (g_pv_prog < 0)
        g_pv_prog = to;
    if (fabs(g_pv_prog - to) > 0.002)
    {
        g_pv_prog += (to - g_pv_prog) * dt / (140.0 + dt);
        more = 1;
    }
    else
        g_pv_prog = to;
    for (int i = 0; i < g_pvn; i++)
        if (g_pv[i].pop > 0 && now - g_pv[i].pop < PV_POP_MS + 50)
            more = 1;
    if (pv_working() && g_pv_open)
        for (int i = 0; i < g_pvn; i++)
            if (g_pv[i].st == '~')
                more = 1;
    if (g_pv_vis)
        InvalidateRect(h, NULL, FALSE);
    if (!more || !g_pv_vis)
    {
        KillTimer(h, 1);
        g_pv_timer = 0;
    }
}
static LRESULT CALLBACK PlanProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m)
    {
    case WM_PAINT:
        pv_paint(h);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_TIMER:
        if (w == 1)
            pv_tick(h);
        return 0;
    case WM_MOUSEMOVE:
    {
        RECT rc;
        int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l), hot;
        GetClientRect(h, &rc);
        hot = y < PV_HEAD ? (x >= rc.right - 36 ? 2 : 1) : 0;
        if (hot != g_pv_hot)
        {
            TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, h, 0};
            TrackMouseEvent(&t);
            g_pv_hot = hot;
            InvalidateRect(h, NULL, FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        g_pv_hot = 0;
        InvalidateRect(h, NULL, FALSE);
        return 0;
    case WM_SETCURSOR:
        SetCursor(LoadCursorW(NULL, g_pv_hot ? IDC_HAND : IDC_ARROW));
        return TRUE;
    case WM_LBUTTONDOWN:
        g_pv_down = GET_Y_LPARAM(l) < PV_HEAD;
        return 0;
    case WM_LBUTTONUP:
    {
        RECT rc;
        GetClientRect(h, &rc);
        if (GET_Y_LPARAM(l) >= PV_HEAD || !g_pv_down)
            return 0; /* a press that began elsewhere (a drag ending here) is not a click */
        g_pv_down = 0;
        if (GET_X_LPARAM(l) >= rc.right - 36)
        {
            g_pv_hide_sig = g_pv_sig;
            g_pv_vis = 0;
            set_status("Plan hidden: it comes back when the plan changes.");
        }
        else
            g_pv_open = !g_pv_open;
        g_pv_h = pv_height();
        plan_layout_changed();
        return 0;
    }
    case WM_MOUSEWHEEL:
        if (g_pv_open && g_pvn > PV_MAXROWS)
        {
            int s, k;
            g_pv_wacc += GET_WHEEL_DELTA_WPARAM(w);
            k = g_pv_wacc / WHEEL_DELTA; /* whole notches; a touchpad's small steps add up */
            g_pv_wacc -= k * WHEEL_DELTA;
            s = g_pv_scroll - k;
            if (s < 0)
                s = 0;
            if (s > g_pvn - PV_MAXROWS)
                s = g_pvn - PV_MAXROWS;
            if (s != g_pv_scroll)
            {
                g_pv_scroll = s;
                InvalidateRect(h, NULL, FALSE);
            }
            return 0;
        }
        return SendMessageW(hChat, m, w, l); /* the chat scrolls instead */
    }
    return DefWindowProcW(h, m, w, l);
}
static void plan_create(HWND parent)
{
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = PlanProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = L"LCPlan";
    RegisterClassExW(&wc);
    hPlan = CreateWindowExW(0, L"LCPlan", L"", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 10, 10, parent, NULL, wc.hInstance, NULL);
}

#endif /* LLAMAC_PLANVIEW_H */
