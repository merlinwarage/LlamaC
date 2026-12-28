/* theme.h - Theme colours, DWM frame, owner-drawn buttons/list */
#ifndef LLAMAC_THEME_H
#define LLAMAC_THEME_H

/* ---------- theme / modern look ---------- */
static COLORREF adj(COLORREF c, int d)
{
    int r = GetRValue(c) + d, g = GetGValue(c) + d, b = GetBValue(c) + d;
    r = r < 0 ? 0 : r > 255 ? 255
                            : r;
    g = g < 0 ? 0 : g > 255 ? 255
                            : g;
    b = b < 0 ? 0 : b > 255 ? 255
                            : b;
    return RGB(r, g, b);
}
static void apply_frame(HWND h)
{
    BOOL d = G.dark;
    int corner = 2;
    COLORREF cap = cPanel, tx = cFg, bd = cBorder;
    DwmSetWindowAttribute(h, 20, &d, sizeof d);
    DwmSetWindowAttribute(h, 33, &corner, sizeof corner);
    DwmSetWindowAttribute(h, 34, &bd, sizeof bd);
    DwmSetWindowAttribute(h, 35, &cap, sizeof cap);
    DwmSetWindowAttribute(h, 36, &tx, sizeof tx);
    if (g_icon) /* every top-level window of the app comes through here: give it the app icon */
    {
        SendMessageW(h, WM_SETICON, ICON_BIG, (LPARAM)g_icon);
        SendMessageW(h, WM_SETICON, ICON_SMALL, (LPARAM)g_icon_sm);
    }
}
static void set_theme(void)
{
    HBRUSH o1 = hbrBg, o2 = hbrPanel, o3 = hbrSurf;
    if (G.dark)
    {
        cBg = RGB(15, 15, 18);
        cPanel = RGB(24, 24, 28);
        cSurf = RGB(36, 36, 42);
        cBorder = RGB(58, 58, 68);
        cFg = RGB(236, 236, 240);
        cDim = RGB(150, 150, 165);
        cAccent = RGB(99, 102, 241);
        cUser = RGB(165, 180, 252);
        cAsst = RGB(110, 231, 183);
        cCode = RGB(253, 224, 140);
        cCodeBg = RGB(30, 30, 38);
        cCodeHdr = RGB(44, 44, 58);
        cType = RGB(45, 212, 191);
        cKw = RGB(192, 132, 252);
        cStr = RGB(134, 239, 172);
        cCom = RGB(120, 120, 140);
        cNum = RGB(251, 146, 60);
        cFn = RGB(125, 211, 252);
    }
    else
    {
        cBg = RGB(255, 255, 255);
        cPanel = RGB(244, 244, 247);
        cSurf = RGB(240, 241, 245);
        cBorder = RGB(214, 216, 224);
        cFg = RGB(24, 24, 32);
        cDim = RGB(110, 112, 128);
        cAccent = RGB(79, 70, 229);
        cUser = RGB(67, 56, 202);
        cAsst = RGB(5, 122, 85);
        cCode = RGB(154, 52, 18);
        cCodeBg = RGB(243, 244, 248);
        cCodeHdr = RGB(228, 231, 240);
        cType = RGB(15, 118, 110);
        cKw = RGB(126, 34, 206);
        cStr = RGB(21, 128, 61);
        cCom = RGB(113, 113, 130);
        cNum = RGB(194, 65, 12);
        cFn = RGB(3, 105, 161);
    }
    hbrBg = CreateSolidBrush(cBg);
    hbrPanel = CreateSolidBrush(cPanel);
    hbrSurf = CreateSolidBrush(cSurf);
    if (hMain)
    {
        const wchar_t *t = G.dark ? L"DarkMode_Explorer" : L"Explorer";
        SetClassLongPtrW(hMain, GCLP_HBRBACKGROUND, (LONG_PTR)hbrBg);
        SendMessageW(hChat, EM_SETBKGNDCOLOR, 0, (LPARAM)cBg);
        SetWindowTheme(hList, t, NULL);
        SetWindowTheme(hChat, t, NULL);
        SetWindowTheme(hInput, t, NULL);
        SetWindowTheme(hModel, G.dark ? L"DarkMode_CFD" : L"CFD", NULL);
        apply_frame(hMain);
        RedrawWindow(hMain, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }
    if (o1)
        DeleteObject(o1);
    if (o2)
        DeleteObject(o2);
    if (o3)
        DeleteObject(o3);
}
/* WM_ERASEBKGND for the secondary windows: their classes are registered once, and set_theme deletes the brush a
   class would have kept (only the main class is updated), so they paint with the current one */
static LRESULT erase_bg(HWND h, HDC dc)
{
    RECT r;
    GetClientRect(h, &r);
    FillRect(dc, &r, hbrBg);
    return 1;
}
static void rrect(HDC dc, const RECT *r, int rad, COLORREF fill, COLORREF line)
{
    HBRUSH b = CreateSolidBrush(fill);
    HPEN p = CreatePen(PS_SOLID, 1, line);
    HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, p);
    RoundRect(dc, r->left, r->top, r->right, r->bottom, rad, rad);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(b);
    DeleteObject(p);
}
/* the bottom dock: composer buttons (+, T, S, M) are glyphs with an optional count badge ("T\t18/22"), Send is an
   arrow / stop square, the actions row is small quiet text; Delete buttons turn red on hover */
static int is_tool_glyph(int id) { return id == IDC_ATTACH || id == IDC_PROMPTBTN || id == IDC_TOOLSBTN || id == IDC_SKILLSBTN || id == IDC_MCPBTN || id == IDC_THINKBTN; }
static int is_action(int id) { return (id >= IDC_REGEN && id <= IDC_COPY && id != IDC_SEND && id != IDC_ATTACH) || id == IDC_DELC || id == IDC_EDITREPLY || (id >= IDC_CP_COPY && id <= IDC_CP_HIDE) || id == IDC_CP_PASTE; }
static void draw_dock_btn_dc(DRAWITEMSTRUCT *d);
static void draw_dock_btn(DRAWITEMSTRUCT *d)
{ /* double-buffered: drawn into a memory bitmap and copied in one step, so no half-drawn state is ever visible */
    DRAWITEMSTRUCT m = *d;
    int w = d->rcItem.right - d->rcItem.left, h = d->rcItem.bottom - d->rcItem.top;
    HDC mdc = CreateCompatibleDC(d->hDC);
    HBITMAP bm = CreateCompatibleBitmap(d->hDC, w > 0 ? w : 1, h > 0 ? h : 1);
    HGDIOBJ old = SelectObject(mdc, bm);
    m.hDC = mdc;
    SetRect(&m.rcItem, 0, 0, w, h);
    draw_dock_btn_dc(&m);
    BitBlt(d->hDC, d->rcItem.left, d->rcItem.top, w, h, mdc, 0, 0, SRCCOPY);
    SelectObject(mdc, old);
    DeleteObject(bm);
    DeleteDC(mdc);
}
static void draw_dock_btn_dc(DRAWITEMSTRUCT *d)
{
    int id = (int)d->CtlID;
    HDC dc = d->hDC;
    RECT r = d->rcItem;
    int pressed = (d->itemState & ODS_SELECTED) != 0, hot = (d->hwndItem == hHot);
    wchar_t t[64], *tab;
    COLORREF par = is_tool_glyph(id) ? cSurf : cBg, bg = par, fg = cDim;
    HBRUSH pb = CreateSolidBrush(par);
    GetWindowTextW(d->hwndItem, t, 64);
    FillRect(dc, &r, pb);
    DeleteObject(pb);
    SetBkMode(dc, TRANSPARENT);
    if (id == IDC_SEND || id == IDC_STOP)
    { /* accent square with an arrow; red with a stop square while generating (Send queues while a message is written) */
        RECT g = r;
        int stop = id == IDC_STOP || (busy && !SM_TWO(g_send_mode));
        bg = stop ? RGB(220, 38, 38) : cAccent;
        if (hot)
            bg = adj(bg, 22);
        if (pressed)
            bg = adj(bg, -28);
        rrect(dc, &r, 14, bg, bg);
        SelectObject(dc, hFontSym);
        SetTextColor(dc, RGB(255, 255, 255));
        DrawTextW(dc, stop ? L"\x25A0" : L"\x27A4", -1, &g, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        return;
    }
    if (hot || pressed)
    {
        bg = is_tool_glyph(id) ? adj(cSurf, G.dark ? 16 : -8) : adj(cBg, G.dark ? 14 : -7);
        if (pressed)
            bg = adj(bg, G.dark ? 10 : -8);
        fg = (id == IDC_DELM || id == IDC_DELC) ? cErr : cFg;
        rrect(dc, &r, 10, bg, bg);
    }
    tab = wcschr(t, L'\t');
    if (is_tool_glyph(id))
    {
        RECT g = r, b = r;
        wchar_t nb[16];
        const wchar_t *badge = NULL;
        if (tab)
        {
            *tab = 0;
            badge = tab + 1;
        }
        else if (id == IDC_ATTACH && npend)
        { /* pending attachments */
            _snwprintf(nb, 16, L"%d", npend);
            nb[15] = 0;
            badge = nb;
        }
        if (badge)
        {
            g.bottom -= 11; /* glyph up, badge below */
            b.top = b.bottom - 17;
        }
        SelectObject(dc, id == IDC_THINKBTN ? hFontSym : hFontI);
        SetTextColor(dc, hot ? cFg : cDim);
        DrawTextW(dc, t, -1, &g, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        if (badge)
        {
            SelectObject(dc, hFontXS);
            SetTextColor(dc, id == IDC_THINKBTN && G.nothink ? cDim : cAccent);
            DrawTextW(dc, badge, -1, &b, DT_CENTER | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
        }
        return;
    }
    SelectObject(dc, (id == IDC_PREV || id == IDC_NEXT) ? hFontSym : hFontS);
    SetTextColor(dc, fg);
    DrawTextW(dc, t, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}
#define KANBAN_ICO 18      /* px: about the cog glyph's size */
static HICON g_kanban_ico; /* the header's Kanban button: kanban.exe's own icon (main_window.h kanban_check) */
static HICON g_runner_ico; /* the Llama-Runner button next to it: llamac.exe's icon resource 2 */
static void draw_btn(DRAWITEMSTRUCT *d)
{
    int id = (int)d->CtlID;
    HDC dc = d->hDC;
    RECT r = d->rcItem;
    int pressed = (d->itemState & ODS_SELECTED) != 0, hot = (d->hwndItem == hHot);
    if ((GetParent(d->hwndItem) == hMain || (hPanel && GetParent(d->hwndItem) == hPanel)) && (id == IDC_SEND || id == IDC_STOP || is_tool_glyph(id) || is_action(id)))
    {
        draw_dock_btn(d);
        return;
    }
    int primary = (id == IDC_NEW || id == IDC_SEND || id == IDOK), danger = (id == IDC_SEND && busy);
    COLORREF par = (id == IDC_ATTACH || id == IDC_SEND || id == IDC_MCPBTN || id == IDC_TOOLSBTN || id == IDC_SKILLSBTN || id == IDC_PROMPTBTN) ? cSurf : (id == IDC_NEW || id == IDOK || id == IDCANCEL || id == IDC_RESET) ? cPanel
                                                                                                                                     : cBg;
    COLORREF bg, fg, ln;
    if (primary)
    {
        bg = danger ? RGB(220, 38, 38) : cAccent;
        if (hot)
            bg = adj(bg, 22);
        if (pressed)
            bg = adj(bg, -28);
        fg = RGB(255, 255, 255);
        ln = bg;
    }
    else
    {
        bg = par;
        fg = cDim;
        ln = par;
        if (hot)
        {
            bg = adj(cSurf, G.dark ? 14 : -6);
            fg = cFg;
            ln = bg;
        }
        if (pressed)
            bg = adj(bg, G.dark ? 14 : -10);
        if (id == IDCANCEL || id == IDC_RESET || id == IDC_ROOTBTN) /* the root folder: framed like the model list next to it */
        {
            ln = cBorder;
        }
    }
    HBRUSH pb = CreateSolidBrush(par);
    FillRect(dc, &r, pb);
    DeleteObject(pb);
    rrect(dc, &r, 14, bg, ln);
    if (id == IDC_ROOTBTN)
    { /* header: folder glyph + the root folder's name (main_window.h root_btn_update sets the text); dim while the
         file tools cannot use it (no folder, or tools off) */
        wchar_t t[MAX_PATH];
        RECT ri = r, rt = r;
        GetWindowTextW(d->hwndItem, t, MAX_PATH);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, hot ? cFg : G.fsroot[0] && G.tools_on ? cFg : cDim);
        ri.left += 10;
        ri.right = ri.left + 18;
        if (hFontIcon)
        {
            SelectObject(dc, hFontIcon);
            DrawTextW(dc, L"", -1, &ri, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            rt.left = ri.right + 6;
        }
        else
            rt.left += 12;
        rt.right -= 10;
        SelectObject(dc, hFontS);
        DrawTextW(dc, t, -1, &rt, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        return;
    }
    HICON ico = id == IDC_KANBAN ? g_kanban_ico : id == IDC_RUNNER ? g_runner_ico : NULL;
    if (ico)
    { /* like the cog, with the program's icon in place of the glyph */
        DrawIconEx(dc, (r.left + r.right - KANBAN_ICO) / 2, (r.top + r.bottom - KANBAN_ICO) / 2, ico, KANBAN_ICO, KANBAN_ICO, 0, NULL, DI_NORMAL);
        return;
    }
    wchar_t t[64];
    GetWindowTextW(d->hwndItem, t, 64);
    SelectObject(dc, id == IDC_NEW || id == IDC_SEND ? hFontB : (id == IDC_SET || id == IDC_REFRESH) && hFontIcon ? hFontIcon : id == IDC_SET || id == IDC_KANBAN ? hFontSym : hFont);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, fg);
    DrawTextW(dc, t, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}
static LRESULT CALLBACK BtnSub(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR ref)
{
    (void)id;
    (void)ref;
    if (m == WM_MOUSEMOVE && hHot != h)
    {
        hHot = h;
        TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, h, 0};
        TrackMouseEvent(&t);
        InvalidateRect(h, NULL, FALSE);
    }
    else if (m == WM_MOUSELEAVE)
    {
        hHot = NULL;
        InvalidateRect(h, NULL, FALSE);
    }
    else if (m == WM_SETCURSOR)
    {
        SetCursor(LoadCursorW(NULL, IDC_HAND));
        return TRUE;
    }
    return DefSubclassProc(h, m, w, l);
}
/* sets (or replaces) the tooltip of a main-window control */
static void main_tip(HWND ctl, const char *text)
{
    TOOLINFOW ti;
    wchar_t *w;
    if (!g_mtt || !ctl)
        return;
    memset(&ti, 0, sizeof ti);
    ti.cbSize = TTTOOLINFOW_V2_SIZE;
    ti.hwnd = hMain;
    ti.uId = (UINT_PTR)ctl;
    SendMessageW(g_mtt, TTM_DELTOOLW, 0, (LPARAM)&ti);
    w = w_from(text);
    ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
    ti.lpszText = w;
    SendMessageW(g_mtt, TTM_ADDTOOLW, 0, (LPARAM)&ti);
    free(w);
}
static HWND mkbtn(HWND par, const wchar_t *t, int id)
{
    HWND b = CreateWindowExW(0, L"BUTTON", t, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 10, 10, par, (HMENU)(INT_PTR)id, NULL, NULL);
    SendMessageW(b, WM_SETFONT, (WPARAM)hFont, TRUE);
    SetWindowSubclass(b, BtnSub, 1, 0);
    return b;
}

#endif /* LLAMAC_THEME_H */
