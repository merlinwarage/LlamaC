/* queueview.h - messages written while the model works: the card above the composer that lists them (actions.h g_q), and
   what the Send button does (send_mode). Each row: the text on one line, its files, Edit (back into the input box;
   a click on the row does the same) and x (remove). Hosted by the copilot panel like the question card (askview.h). */
#ifndef LLAMAC_QUEUEVIEW_H
#define LLAMAC_QUEUEVIEW_H

#define QV_HEAD 30
#define QV_ROW 28
#define QV_MAXROWS 4  /* more messages scroll (wheel) */
#define QV_CP_MAXH 100 /* most px in the copilot panel */
static HWND hQueue;
static int g_qv_rows, g_qv_scroll, g_qv_wacc;
static int g_qv_hot = -1, g_qv_down = -1; /* row * 4 + 0 text, 1 Edit, 2 x; -1 = none */

/* the card's height for the room there is, 0 = not shown; sets the number of rows */
static int qv_measure(int maxh)
{
    int r = g_qn < QV_MAXROWS ? g_qn : QV_MAXROWS;
    while (r > 0 && QV_HEAD + r * QV_ROW + 8 > maxh)
        r--;
    g_qv_rows = r;
    if (g_qv_scroll > g_qn - r)
        g_qv_scroll = g_qn - r;
    if (g_qv_scroll < 0)
        g_qv_scroll = 0;
    return r ? QV_HEAD + r * QV_ROW + 8 : 0;
}
/* the queue changed (actions.h) */
static void queue_changed(void)
{
    if (!hQueue)
        return;
    g_qv_hot = g_qv_down = -1;
    g_qv_scroll = g_qn; /* the newest in view (qv_measure clamps it) */
    layout();
    if (g_follow)
        SendMessageW(hChat, WM_VSCROLL, SB_BOTTOM, 0); /* the chat view got smaller or larger */
    InvalidateRect(hQueue, NULL, FALSE);
    send_btn_kick();
}
static void qv_rects(int i, int W, RECT *row, RECT *ed, RECT *x)
{
    int y = QV_HEAD + (i - g_qv_scroll) * QV_ROW;
    SetRect(row, 6, y, W - 6, y + QV_ROW);
    SetRect(x, W - 38, y + 2, W - 12, y + QV_ROW - 2);
    SetRect(ed, W - 86, y + 2, W - 42, y + QV_ROW - 2);
}
static int qv_hit(int px, int py)
{
    RECT rc, row, ed, x;
    POINT p = {px, py};
    GetClientRect(hQueue, &rc);
    for (int i = g_qv_scroll; i < g_qn && i < g_qv_scroll + g_qv_rows; i++)
    {
        qv_rects(i, rc.right, &row, &ed, &x);
        if (PtInRect(&row, p))
            return i * 4 + (PtInRect(&x, p) ? 2 : PtInRect(&ed, p) ? 1 : 0);
    }
    return -1;
}
static void qv_text(HDC dc, const char *s, RECT *r, COLORREF col, HFONT f, UINT fl)
{
    wchar_t *w = w_from(s);
    SelectObject(dc, f);
    SetTextColor(dc, col);
    DrawTextW(dc, w, -1, r, fl | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    free(w);
}
/* one line for the row: white space collapsed, the first part of a long message */
static void qv_line(SB *o, const QItem *q)
{
    size_t n = 0;
    int sp = 0;
    if (q->cv != cur)
        sb_printf(o, "[%.60s] ", q->cv && q->cv->name ? q->cv->name : "another chat");
    for (const char *p = q->text; *p; p++)
    {
        if (*p == ' ' || *p == '\r' || *p == '\n' || *p == '\t')
        {
            sp = n > 0;
            continue;
        }
        if (n > 600 && ((unsigned char)*p & 0xC0) != 0x80)
            break; /* wider than any window: DrawText adds the "..." */
        if (sp)
            sb_putc(o, ' ');
        sp = 0;
        sb_putc(o, *p);
        n++;
    }
    if (q->natt)
        sb_printf(o, "%s(%d file%s)", n ? "  " : "", q->natt, q->natt > 1 ? "s" : "");
}
static void qv_paint(HWND h)
{
    PAINTSTRUCT ps;
    HDC wdc = BeginPaint(h, &ps), dc;
    RECT rc, r;
    HBITMAP bm;
    HGDIOBJ ob;
    char t[80];
    GetClientRect(h, &rc);
    if (rc.right <= 0 || rc.bottom <= 0)
    {
        EndPaint(h, &ps);
        return;
    }
    dc = CreateCompatibleDC(wdc);
    bm = CreateCompatibleBitmap(wdc, rc.right, rc.bottom);
    ob = SelectObject(dc, bm);
    FillRect(dc, &rc, hbrBg);
    SetBkMode(dc, TRANSPARENT);
    rrect(dc, &rc, 16, cSurf, cBorder);
    snprintf(t, sizeof t, g_qn > 1 ? "Queued (%d)" : "Queued", g_qn);
    SetRect(&r, 14, 2, 110, QV_HEAD);
    qv_text(dc, t, &r, cFg, hFontB, DT_LEFT);
    SetRect(&r, 110, 2, rc.right - 14, QV_HEAD);
    qv_text(dc, "Sent one at a time: after the current step, or when the reply is complete", &r, cDim, hFontS, DT_LEFT | DT_END_ELLIPSIS);
    for (int i = g_qv_scroll; i < g_qn && i < g_qv_scroll + g_qv_rows; i++)
    {
        RECT row, ed, x;
        SB s = {0};
        int hot = g_qv_hot >= 0 && g_qv_hot / 4 == i ? g_qv_hot % 4 : -1;
        COLORREF bg = cSurf;
        qv_rects(i, rc.right, &row, &ed, &x);
        if (hot >= 0)
        {
            bg = blend(cSurf, cFg, 6);
            rrect(dc, &row, 10, bg, bg);
        }
        snprintf(t, sizeof t, "%d", i + 1);
        SetRect(&r, 14, row.top, 32, row.bottom);
        qv_text(dc, t, &r, cAccent, hFontS, DT_LEFT);
        qv_line(&s, &g_q[i]);
        SetRect(&r, 34, row.top, ed.left - 8, row.bottom);
        qv_text(dc, sbs(&s), &r, cFg, hFont, DT_LEFT | DT_END_ELLIPSIS);
        free(s.p);
        if (hot == 1)
            rrect(dc, &ed, 8, blend(bg, cFg, 10), blend(bg, cFg, 10));
        qv_text(dc, "Edit", &ed, hot == 1 ? cFg : cDim, hFontS, DT_CENTER);
        if (hot == 2)
            rrect(dc, &x, 8, blend(bg, cFg, 10), blend(bg, cFg, 10));
        qv_text(dc, "\xE2\x9C\x95", &x, hot == 2 ? cErr : cDim, hFont, DT_CENTER);
    }
    if (g_qn > g_qv_rows)
    { /* a thin scroll indicator */
        int th = g_qv_rows * QV_ROW, sh = th * g_qv_rows / g_qn, sy = QV_HEAD + (th - sh) * g_qv_scroll / (g_qn - g_qv_rows);
        RECT sb = {rc.right - 6, sy, rc.right - 3, sy + sh};
        rrect(dc, &sb, 3, blend(cSurf, cDim, 50), blend(cSurf, cDim, 50));
    }
    BitBlt(wdc, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, ob);
    DeleteObject(bm);
    DeleteDC(dc);
    EndPaint(h, &ps);
}
static LRESULT CALLBACK QueueProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m)
    {
    case WM_PAINT:
        qv_paint(h);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_MOUSEMOVE:
    {
        int hot = qv_hit(GET_X_LPARAM(l), GET_Y_LPARAM(l));
        if (hot != g_qv_hot)
        {
            TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, h, 0};
            TrackMouseEvent(&t);
            g_qv_hot = hot;
            InvalidateRect(h, NULL, FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        g_qv_hot = -1;
        InvalidateRect(h, NULL, FALSE);
        return 0;
    case WM_SETCURSOR:
        SetCursor(LoadCursorW(NULL, g_qv_hot >= 0 ? IDC_HAND : IDC_ARROW));
        return TRUE;
    case WM_LBUTTONDOWN:
        g_qv_down = qv_hit(GET_X_LPARAM(l), GET_Y_LPARAM(l));
        return 0;
    case WM_LBUTTONUP:
    { /* the queue may have moved up between press and release: queue_changed cleared g_qv_down then */
        int k = qv_hit(GET_X_LPARAM(l), GET_Y_LPARAM(l)), d = g_qv_down;
        g_qv_down = -1;
        if (k < 0 || k != d)
            return 0;
        if (k % 4 == 2)
        {
            queue_free(k / 4);
            queue_changed();
            set_status("Removed from the queue.");
        }
        else
            queue_take(k / 4);
        return 0;
    }
    case WM_MOUSEWHEEL:
        if (g_qn > g_qv_rows)
        {
            int k;
            g_qv_wacc += GET_WHEEL_DELTA_WPARAM(w);
            k = g_qv_wacc / WHEEL_DELTA;
            g_qv_wacc -= k * WHEEL_DELTA;
            g_qv_scroll -= k;
            if (g_qv_scroll > g_qn - g_qv_rows)
                g_qv_scroll = g_qn - g_qv_rows;
            if (g_qv_scroll < 0)
                g_qv_scroll = 0;
            InvalidateRect(h, NULL, FALSE);
            return 0;
        }
        return SendMessageW(hChat, m, w, l); /* the chat scrolls instead */
    }
    return DefWindowProcW(h, m, w, l);
}
static void queue_create(HWND parent)
{
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = QueueProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = L"LCQueue";
    RegisterClassExW(&wc);
    hQueue = CreateWindowExW(0, L"LCQueue", L"", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 10, 10, parent, NULL, wc.hInstance, NULL);
}

/* ---------- the Send button ---------- */
/* what a click does now (SM_*, win_base.h). While the model works and something is written or attached, Send queues it
   (or answers the model's question) and a Stop button of its own appears next to it: a draft never hides Stop */
static int send_mode(void)
{
    int text = 0;
    if (!busy)
        return SM_SEND;
    if (g_srv_wait)
        return SM_STOP; /* the text in the box is the message being sent */
    if (GetWindowTextLengthW(hInput) > 0)
    {
        char *t = get_text(hInput);
        text = t[strspn(t, " \r\n\t")] != 0;
        free(t);
    }
    if (text && ak_on() && g_av_kind == AK_QUESTION)
        return SM_ANSWER;
    return text || npend ? SM_QUEUE : SM_STOP;
}
/* WM_APP_SENDST (send_btn_kick): 1 = the Stop button came or went, so the input box has another width */
static int send_btn_update(void)
{
    static const wchar_t *const name[] = {L"Send", L"Stop", L"Queue", L"Answer"};
    static const char *const tip[] = {
        "Send (Enter). Shift+Enter starts a new line.",
        "Stop the model. Write a message to queue it instead (Enter).",
        "Queue this message (Enter): the model gets it after its current step, or when the reply is complete.",
        "Send this as the answer to the model's question (Enter)."};
    int m = send_mode(), two = SM_TWO(m), was = SM_TWO(g_send_mode);
    HWND b = B(IDC_SEND);
    if (!b || m == g_send_mode)
        return 0;
    g_send_mode = m;
    SetWindowTextW(b, name[m]);
    main_tip(b, tip[m]);
    InvalidateRect(b, NULL, FALSE);
    if (two == was)
        return 0;
    if (!two && GetFocus() == B(IDC_STOP))
        SetFocus(hInput); /* a hidden button would keep the keyboard */
    layout();
    return 1;
}
static DWORD g_q_click; /* when the button last queued or answered */
static void send_click(void)
{
    int m = send_mode();
    if (m == SM_QUEUE || m == SM_ANSWER)
    {
        if (m == SM_QUEUE)
            act_queue();
        else
            ak_send_typed();
        g_q_click = GetTickCount();
        SetFocus(hInput); /* write on */
    }
    else if (m == SM_STOP && g_q_click && GetTickCount() - g_q_click < GetDoubleClickTime())
        ; /* the second click of a double click: the button has just become Stop */
    else
        do_send();
}

#endif /* LLAMAC_QUEUEVIEW_H */
