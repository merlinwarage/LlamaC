/* main_window.h - Main window procedure, layout, WinMain */
#ifndef LLAMAC_MAIN_WINDOW_H
#define LLAMAC_MAIN_WINDOW_H

/* ---------- main window ---------- */
static int g_gauge_last = -1;
/* width of a text button in the actions row */
static int act_w(int id)
{
    wchar_t t[64];
    SIZE sz = {0};
    HDC dc = GetDC(hMain);
    HGDIOBJ old = SelectObject(dc, hFontS);
    GetWindowTextW(B(id), t, 64);
    GetTextExtentPoint32W(dc, t, (int)wcslen(t), &sz);
    SelectObject(dc, old);
    ReleaseDC(hMain, dc);
    return sz.cx + 20;
}
/* the input box grows with its text (1 to 6 lines); longer text scrolls, with a scroll bar only then (an EDIT with
   WS_VSCROLL shows the bar even when the text fits; themed with the window in theme.h) */
static int g_inbar; /* the input box's scroll bar is shown */
static void input_autosize(void)
{
    int lines = (int)SendMessageW(hInput, EM_GETLINECOUNT, 0, 0), want;
    if ((lines > 6) != g_inbar)
    { /* first: the bar takes width, so the text wraps again (more lines with it, never fewer: no back and forth) */
        g_inbar = lines > 6;
        ShowScrollBar(hInput, SB_VERT, g_inbar);
        lines = (int)SendMessageW(hInput, EM_GETLINECOUNT, 0, 0);
    }
    if (lines < 1)
        lines = 1;
    if (lines > 6)
        lines = 6;
    want = lines * g_lineH + 26;
    if (want < DOCK_H)
        want = DOCK_H;
    if (want != g_boxH)
    {
        g_boxH = want;
        layout();
    }
}
static LRESULT CALLBACK InputProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (skac_key(m, w))
        return 0; /* the "/name" skill popup took the key (skills.h) */
    if (ak_input_key(m, w))
        return 0; /* the approval / question card took it: Enter answers, Esc denies (askview.h) */
    if (m == WM_KEYDOWN && w == VK_ESCAPE && g_cp_on)
    { /* Esc hides the copilot panel */
        cp_hide();
        return 0;
    }
    if (m == WM_KEYDOWN && w == VK_UP && g_qn && GetWindowTextLengthW(h) == 0)
    { /* Up in the empty box: the newest queued message comes back for editing */
        queue_take(g_qn - 1);
        return 0;
    }
    if (m == WM_CHAR && w == 27 && g_cp_on)
        return 0; /* no beep for the Esc above */
    if (m == WM_CHAR)
    {
        if (w == L'\r' && !(GetKeyState(VK_SHIFT) & 0x8000))
        { /* while the model is busy, Enter queues the message instead of stopping */
            PostMessageW(hMain, WM_COMMAND, busy ? IDC_QUEUE : IDC_SEND, 0);
            return 0;
        }
        if (w == 1)
        {
            SendMessageW(h, EM_SETSEL, 0, (LPARAM)-1);
            return 0;
        }
    }
    if (m == WM_DROPFILES)
    { /* dropped on the input box itself: the main window handler attaches the files */
        SendMessageW(hMain, WM_DROPFILES, w, l);
        return 0;
    }
    if (m == WM_PASTE && paste_special())
        return 0; /* copied files or an image became attachments */
    if (m == WM_PASTE && G.smartpaste && OpenClipboard(h))
    {
        HANDLE g = GetClipboardData(CF_UNICODETEXT);
        if (g)
        {
            const wchar_t *t = (const wchar_t *)GlobalLock(g);
            if (t && wcslen(t) > 2000)
            {
                char *u = u_from(t);
                int added = pend_add(ATT_TEXT, PASTE_ATT_NAME, u, "text/plain");
                free(u);
                GlobalUnlock(g);
                CloseClipboard();
                if (added)
                    return 0;
                return CallWindowProcW(oldInput, h, m, w, l); /* 16 attachments already: pasted into the box, not lost */
            }
            if (t)
                GlobalUnlock(g);
        }
        CloseClipboard();
    }
    if (m == WM_SETTEXT)
    { /* a multi-line edit sends no EN_CHANGE for text set by code (Edit last, queue, Send): resize the box here */
        LRESULT r = CallWindowProcW(oldInput, h, m, w, l);
        PostMessageW(hMain, WM_COMMAND, MAKEWPARAM(IDC_INPUT, EN_CHANGE), (LPARAM)h);
        attach_badge_refresh();
        return r;
    }
    return CallWindowProcW(oldInput, h, m, w, l);
}
/* the header's Kanban button (like the cog, with kanban.exe's icon): shown when kanban.exe is next to llamac.exe
   (kanban_check: at start and on each click) */
static int g_kanban;
static void kanban_check(void) /* sets g_kanban and loads the icon (theme.h g_kanban_ico) once */
{
    wchar_t p[MAX_PATH];
    g_kanban = beside_exe(L"kanban.exe", p) > 0;
    if (!g_kanban && g_kanban_ico)
    {
        DestroyIcon(g_kanban_ico);
        g_kanban_ico = NULL;
    }
    else if (g_kanban && !g_kanban_ico && PrivateExtractIconsW(p, 0, KANBAN_ICO, KANBAN_ICO, &g_kanban_ico, NULL, 1, 0) != 1)
        g_kanban_ico = NULL; /* no icon in the file: the button shows a board glyph */
}
#define CHAT_TOP_GAP 10 /* px between the header line and the chat view: the first message touched the line */
static void layout(void)
{
    RECT rc;
    skac_follow(); /* the "/name" popup follows the input box */
    if (g_cp_on)
    { /* the composer and the chat view are in the copilot panel */
        if (hPlan)
            ShowWindow(hPlan, SW_HIDE); /* not in the panel (the question card is: copilot.h cp_layout) */
        cp_relayout();
        return;
    }
    GetClientRect(hMain, &rc);
    int W = rc.right, H = rc.bottom;
    if (W < 100 || H < 100)
        return;
    int sw = sbVisible ? 272 : 0, x0 = sw, Wr = W - sw;
    SetRect(&rcSide, 0, 0, sw, H);
    int vis = sbVisible ? SW_SHOW : SW_HIDE;
    ShowWindow(hSearch, vis);
    ShowWindow(hList, vis);
    ShowWindow(B(IDC_NEW), vis);
    if (sbVisible)
    {
        MoveWindow(B(IDC_NEW), 14, 58, sw - 28, 40, TRUE);
        SetRect(&rcSearch, 14, 108, sw - 14, 144);
        MoveWindow(hSearch, rcSearch.left + 14, rcSearch.top + 8, sw - 28 - 28, 22, TRUE);
        MoveWindow(hList, 6, 154, sw - 12, H - 154 - 8, TRUE);
    }
    SetRect(&rcHead, x0, 0, W, 60);
    {
        /* right to left: the cog (menu: Settings, Export, Import, Template), Copilot, Update, Llama-Runner, Kanban, refresh
           next to the model */
        const int ids[] = {IDC_SET, IDC_CP_FLOAT, IDC_UPDATE, IDC_RUNNER, IDC_KANBAN, IDC_REFRESH};
        const int wd[] = {38, 84, 80, 38, 38, 38};
        int x = W - 14;
        /* Copilot: back to the floating panel, only in copilot mode; Update: only when a newer release was found */
        ShowWindow(B(IDC_CP_FLOAT), G.copilot ? SW_SHOW : SW_HIDE);
        ShowWindow(B(IDC_UPDATE), g_upd_have ? SW_SHOW : SW_HIDE);
        ShowWindow(B(IDC_KANBAN), g_kanban ? SW_SHOW : SW_HIDE);
        for (int i = 0; i < 6; i++)
        {
            if ((ids[i] == IDC_CP_FLOAT && !G.copilot) || (ids[i] == IDC_UPDATE && !g_upd_have) || (ids[i] == IDC_KANBAN && !g_kanban))
                continue;
            x -= wd[i];
            MoveWindow(B(ids[i]), x, 12, wd[i], 36, TRUE);
            x -= 6;
        }
        x -= 250;
        MoveWindow(hModel, x, 17, 250, 300, TRUE);
        { /* the root folder, left of the model list: as wide as its name, within 96..180 */
            HWND rb = B(IDC_ROOTBTN);
            wchar_t t[MAX_PATH];
            SIZE sz = {0, 0};
            HDC dc = GetDC(hMain);
            HGDIOBJ o = SelectObject(dc, hFontS);
            int rw;
            GetWindowTextW(rb, t, MAX_PATH);
            GetTextExtentPoint32W(dc, t, (int)wcslen(t), &sz);
            SelectObject(dc, o);
            ReleaseDC(hMain, dc);
            rw = sz.cx + (hFontIcon ? 10 + 18 + 6 : 12) + 12;
            rw = rw < 96 ? 96 : rw > 180 ? 180 : rw;
            x -= 6 + rw;
            MoveWindow(rb, x, 17, rw, 28, TRUE);
        }
        SetRect(&rcTitle, x0 + 22, 0, x - 12, 59); /* above the header line at y 59: its fill erased the line */
    }
    int cw = Wr - 48;
    if (cw < 300)
        cw = 300;
    int left = x0 + (Wr - cw) / 2;
    g_colw = cw;
    /* bottom dock, from the bottom up: status line + gauge, composer row (button group | input | Send), actions row,
       then a divider line above which the chat ends */
    int statusH = 20, actH = 30, boxH = g_boxH;
    int yStatus = H - statusH - 6, yBox = yStatus - 8 - boxH, yRow = yBox + boxH - DOCK_H, yAct = yBox - 8 - actH;
    g_ydock = yAct - 7;
    { /* at the bottom of the chat area, in the column: the approval / question card (askview.h) right above the dock,
         the plan card (planview.h) above it */
        int ah = ak_measure(cw + 12, g_ydock - 60 - CHAT_TOP_GAP - 140), agap = ah ? ah + 12 : 0, ph = pv_height();
        int qh = qv_measure(g_ydock - 60 - CHAT_TOP_GAP - agap - 120), top = agap + (qh ? qh + 12 : 0); /* the queue between them */
        if (ph && g_ydock - ph - top - 70 - CHAT_TOP_GAP < 120)
            ph = 0; /* a very low window: no room */
        MoveWindow(hChat, x0, 60 + CHAT_TOP_GAP, Wr, g_ydock - 60 - CHAT_TOP_GAP - (ph ? ph + 12 : 0) - top, TRUE); /* a gap below the header line */
        if (hAsk)
        {
            if (ah)
                MoveWindow(hAsk, left - 6, g_ydock - ah - 8, cw + 12, ah, TRUE);
            ShowWindow(hAsk, ah ? SW_SHOWNA : SW_HIDE);
        }
        if (hQueue)
        {
            if (qh)
                MoveWindow(hQueue, left - 6, g_ydock - top + 4, cw + 12, qh, TRUE);
            ShowWindow(hQueue, qh ? SW_SHOWNA : SW_HIDE);
        }
        if (hPlan)
        {
            if (ph)
                MoveWindow(hPlan, left - 6, g_ydock - top - ph - 8, cw + 12, ph, TRUE);
            ShowWindow(hPlan, ph ? SW_SHOWNA : SW_HIDE);
        }
    }
    {
        int m = (Wr - cw) / 2;
        SendMessageW(hChat, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELONG(m, m));
    }
    { /* actions row: [Regenerate Edit last Edit reply] | [< >] | [Copy] ...... [Delete msg Delete chat] */
        const int lids[] = {IDC_REGEN, IDC_EDIT, IDC_EDITREPLY, 0, IDC_PREV, IDC_NEXT, 0, IDC_COPY};
        int x = left - 6, dv = 0;
        g_actdiv_y = yAct + actH / 2;
        for (int i = 0; i < 8; i++)
        {
            int wdt;
            if (!lids[i])
            { /* a divider between groups */
                g_actdiv[dv++] = x + 6;
                x += 13;
                continue;
            }
            wdt = (lids[i] == IDC_PREV || lids[i] == IDC_NEXT) ? 30 : act_w(lids[i]);
            MoveWindow(B(lids[i]), x, yAct + 2, wdt, actH - 4, TRUE);
            x += wdt + 2;
        }
        {
            int w2 = act_w(IDC_DELC), w1 = act_w(IDC_DELM), xr = left + cw + 6;
            MoveWindow(B(IDC_DELC), xr - w2, yAct + 2, w2, actH - 4, TRUE);
            MoveWindow(B(IDC_DELM), xr - w2 - 2 - w1, yAct + 2, w1, actH - 4, TRUE);
        }
    }
    { /* composer row: [+ | Think | P | T | S | M] [input .........] [Send] - all DOCK_H tall; the input grows upwards.
         Left to right in override order: the prompt may set the tool set, the Tools button overrides it for the chat;
         the three tool buttons stay last, so nb 3 (tools off) hides them as one group. copilot.h cp_move: the same. */
        int nb = G.tools_on ? 6 : 3, gw = nb * 42 + 2, sw2 = SM_TWO(g_send_mode) ? DOCK_H + 8 : 0;
        const int gids[] = {IDC_ATTACH, IDC_THINKBTN, IDC_PROMPTBTN, IDC_TOOLSBTN, IDC_SKILLSBTN, IDC_MCPBTN};
        SetRect(&rcTools, left, yRow, left + gw, yRow + DOCK_H);
        for (int i = 0; i < nb; i++)
            MoveWindow(B(gids[i]), left + 3 + i * 42, yRow + 4, 38, DOCK_H - 8, TRUE);
        SetRect(&rcBox, left + gw + 8, yBox, left + cw - DOCK_H - 8 - sw2, yBox + boxH);
        MoveWindow(hInput, rcBox.left + 14, yBox + 13, rcBox.right - rcBox.left - 28, boxH - 24, TRUE);
        MoveWindow(B(IDC_SEND), left + cw - DOCK_H, yRow, DOCK_H, DOCK_H, TRUE);
        MoveWindow(B(IDC_STOP), left + cw - 2 * DOCK_H - 8, yRow, DOCK_H, DOCK_H, TRUE); /* while a message is written during a reply */
        ShowWindow(B(IDC_STOP), sw2 ? SW_SHOWNA : SW_HIDE);
    }
    MoveWindow(hStatus, left + 4, yStatus + 1, cw - 190 - (g_fchip > 0 ? FCHIP_W + 8 : 0), 18, TRUE);
    SetRect(&rcGauge, left + cw - 176, yStatus + 1, left + cw, yStatus + 19);
    SetRectEmpty(&rcFiles);
    if (g_fchip > 0) /* filesview.h: "N files changed" */
        SetRect(&rcFiles, rcGauge.left - 8 - FCHIP_W, rcGauge.top, rcGauge.left - 8, rcGauge.bottom);
    rs_place(); /* render.h: the loading overlay stays over the chat */
    RedrawWindow(hMain, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
}
/* how full the context is: measured tokens of the last request (plus anything added since) / context size */
static void paint_gauge(HDC dc)
{
    /* an OpenAI-compatible API: every chat has at least the character estimate (est_tokens), marked "~" */
    int lim = ctx_lim(), used = (cur && (cur == g_meas_conv || cfg_compat(&G))) ? est_tokens(cur) : -1, rough = used >= 0 && g_est_rough;
    RECT r = rcGauge, f;
    wchar_t t[64];
    COLORREF col = cAccent;
    if (cur && cur->leaf == cur->root && !(busy && cur == genConv))
        used = rough = 0; /* empty chat */
    if (used < 0 && cur && cur == g_meas_conv)
        used = g_gauge_last; /* between the start of a request and its first timings */
    if (cur == g_meas_conv && used >= 0)
        g_gauge_last = used;
    FillRect(dc, &rcGauge, hbrBg);
    rrect(dc, &r, 8, cSurf, cBorder);
    if (lim > 0 && used >= 0)
    {
        int trig = ctx_trigger(lim), w = (int)((long long)(r.right - r.left - 4) * (used > lim ? lim : used) / lim);
        if (used > trig)
            col = cErr;
        else if (used > trig * 85 / 100)
            col = RGB(245, 158, 11);
        f = r;
        InflateRect(&f, -2, -2);
        f.right = f.left + w;
        if (w > 0)
            rrect(dc, &f, 6, col, col);
        _snwprintf(t, 64, rough ? L"ctx ~%d.%dk / %dk" : L"ctx %d.%dk / %dk", used / 1000, used % 1000 / 100, lim / 1000);
    }
    else if (used > 0)
        _snwprintf(t, 64, L"ctx %d.%dk", used / 1000, used % 1000 / 100); /* size unknown (API without a Context limit): the count only */
    else
        _snwprintf(t, 64, lim > 0 ? L"ctx ? / %dk" : L"ctx ?", lim / 1000);
    t[63] = 0;
    SelectObject(dc, hFont);
    SetTextColor(dc, cFg);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, t, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}
static void paint_main(HWND h)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    RECT r;
    SetBkMode(dc, TRANSPARENT);
    if (sbVisible)
    {
        FillRect(dc, &rcSide, hbrPanel);
        RECT line = {rcSide.right - 1, 0, rcSide.right, rcSide.bottom};
        HBRUSH lb = CreateSolidBrush(cBorder);
        FillRect(dc, &line, lb);
        SelectObject(dc, hFontT);
        SetTextColor(dc, cFg);
        RECT t = {18, 16, rcSide.right - 10, 50};
        DrawTextW(dc, L"LlamaC", -1, &t, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, hFont);
        SetTextColor(dc, cAccent);
        RECT t2 = {104, 22, rcSide.right - 10, 50};
        DrawTextW(dc, L"native", -1, &t2, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, hFont);
        SetTextColor(dc, cDim);
        RECT tv = {14, 22, rcSide.right - 16, 50};
        DrawTextW(dc, L"v" LLAMAC_VERSION, -1, &tv, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        rrect(dc, &rcSearch, 16, cSurf, cBorder);
        DeleteObject(lb);
    }
    FillRect(dc, &rcTitle, hbrBg);
    r = rcHead;
    r.top = r.bottom - 1;
    {
        HBRUSH lb = CreateSolidBrush(cBorder);
        FillRect(dc, &r, lb);
        DeleteObject(lb);
    }
    if (cur)
    {
        wchar_t *w = w_from(cur->name);
        SelectObject(dc, hFontB);
        SetTextColor(dc, cFg);
        DrawTextW(dc, w, -1, &rcTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        free(w);
    }
    { /* the bottom dock */
        HBRUSH lb = CreateSolidBrush(cBorder);
        RECT dl = {rcHead.left, g_ydock, rcHead.right, g_ydock + 1};
        FillRect(dc, &dl, lb);
        for (int i = 0; i < 2; i++)
        { /* group dividers in the actions row */
            RECT v = {g_actdiv[i], g_actdiv_y - 7, g_actdiv[i] + 1, g_actdiv_y + 7};
            FillRect(dc, &v, lb);
        }
        rrect(dc, &rcTools, 14, cSurf, cBorder);
        for (int i = 1; i < (G.tools_on ? 6 : 3); i++)
            { /* thin separators between + / P / Think / T / S / M */
                RECT v = {rcTools.left + 1 + i * 42, rcTools.top + 12, rcTools.left + 2 + i * 42, rcTools.bottom - 12};
                FillRect(dc, &v, lb);
            }
        DeleteObject(lb);
    }
    rrect(dc, &rcBox, 14, cSurf, cBorder);
    paint_gauge(dc);
    paint_files_chip(dc);
    EndPaint(h, &ps);
}
/* the header's cog: Settings, Export, Import, Template (they were four buttons) */
/* ---------- the file tools root folder (header button left of the model list) ----------
   Was a Settings field until 2026-12-16. Changing it here does what Settings' OK did for it: save, register the
   tools again (file tools come and go with it), restart MCP servers that run in it. */
static void root_btn_update(void)
{
    HWND b = B(IDC_ROOTBTN);
    wchar_t rfull[MAX_PATH], *name = L"No folder";
    char tip[MAX_PATH * 3 + 300], *u = NULL;
    int have = G.fsroot[0] && fs_root(rfull, NULL), missing = 0;
    if (!b)
        return;
    if (have)
    {
        wchar_t *sl = wcsrchr(rfull, L'\\');
        name = sl && sl[1] ? sl + 1 : rfull; /* "C:\\" stays whole */
        missing = GetFileAttributesW(rfull) == INVALID_FILE_ATTRIBUTES;
        u = u_from(rfull);
    }
    SetWindowTextW(b, name);
    if (!have)
        snprintf(tip, sizeof tip, "File tools root folder: none, so the model has no file tools.\nClick to choose one.");
    else
        snprintf(tip, sizeof tip, "File tools root folder: %s\nThe file tools work only inside it.%s%s\nClick to change it.", u ? u : G.fsroot,
                 missing ? "\nThis folder does not exist." : "", G.tools_on ? "" : "\nTools are off (Settings > Enable tools).");
    free(u);
    main_tip(b, tip);
    InvalidateRect(b, NULL, FALSE);
}
static void root_set(const char *path)
{
    char old[sizeof G.fsroot];
    snprintf(old, sizeof old, "%s", G.fsroot);
    AcquireSRWLockExclusive(&g_conn_lk);
    snprintf(G.fsroot, sizeof G.fsroot, "%s", path);
    path_clean(G.fsroot);
    ReleaseSRWLockExclusive(&g_conn_lk);
    if (!strcmp(old, G.fsroot))
        return;
    cfg_save();
    tools_apply_settings(); /* the file tools exist only with a root folder; project skills come from it */
    if (g_mcp_started && !g_mcp_reload)
    { /* MCP servers without a "cwd" run in the root folder: restart them in the new one */
        int any = 0;
        for (int i = 0; i < g_nsrv; i++)
            any |= g_srv[i] && g_srv[i]->nocwd && !g_srv[i]->off;
        if (any)
            mcp_start_async();
    }
    root_btn_update();
    layout();
    InvalidateRect(hMain, &rcTitle, FALSE);
    tools_btn_update();
    skills_btn_update();
    {
        char st[sizeof G.fsroot + 80];
        if (G.fsroot[0])
            snprintf(st, sizeof st, "File tools root folder: %s", G.fsroot);
        else
            snprintf(st, sizeof st, "No root folder: the file tools are off");
        set_status(st);
    }
}
static void act_root(void)
{
    enum
    {
        R_PICK = 1,
        R_OPEN,
        R_CLEAR
    };
    HWND b = B(IDC_ROOTBTN);
    HMENU m = CreatePopupMenu();
    RECT br;
    wchar_t rfull[MAX_PATH] = L"";
    int have = G.fsroot[0] && fs_root(rfull, NULL), exists = have && GetFileAttributesW(rfull) != INVALID_FILE_ATTRIBUTES, cmd, wk = act_on();
    AppendMenuW(m, MF_STRING | (wk ? MF_GRAYED : 0), R_PICK, wk ? L"Choose folder...  (after the reply)" : L"Choose folder...");
    AppendMenuW(m, MF_STRING | (exists ? 0 : MF_GRAYED), R_OPEN, L"Open in Explorer");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING | (have && !wk ? 0 : MF_GRAYED), R_CLEAR, L"No root folder (file tools off)");
    GetWindowRect(b, &br);
    cmd = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_LEFTALIGN | TPM_TOPALIGN, br.left, br.bottom + 2, 0, hMain, NULL);
    DestroyMenu(m);
    if (cmd == R_PICK && !act_on())
    {
        wchar_t path[MAX_PATH];
        wcsncpy(path, exists ? rfull : L"", MAX_PATH - 1);
        path[MAX_PATH - 1] = 0;
        if (pick_folder(hMain, L"Root folder for the file tools", path, MAX_PATH))
        {
            char *u = u_from(path);
            if (u && strlen(u) < sizeof G.fsroot)
                root_set(u);
            else if (u)
                set_status("That folder path is too long for the root folder");
            free(u);
        }
    }
    else if (cmd == R_OPEN && exists)
        ShellExecuteW(hMain, L"open", rfull, NULL, NULL, SW_SHOWNORMAL);
    else if (cmd == R_CLEAR && !act_on())
        root_set("");
}
static void act_cog(void)
{
    HWND b = B(IDC_SET);
    HMENU m = CreatePopupMenu();
    RECT br;
    int cmd;
    AppendMenuW(m, MF_STRING, IDC_SET, L"Settings...");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING | (cur ? 0 : MF_GRAYED), IDC_EXP, L"Export this chat...");
    AppendMenuW(m, MF_STRING | (cur ? 0 : MF_GRAYED), IDC_SAVEANS, L"Save last answer...");
    AppendMenuW(m, MF_STRING | (busy ? MF_GRAYED : 0), IDC_IMP, busy ? L"Import chats...  (after the reply)" : L"Import chats...");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING | (g_fchip > 0 ? 0 : MF_GRAYED), IDC_FILES, g_fchip > 0 ? L"Files changed in this chat..." : L"Files changed in this chat  (none)");
    AppendMenuW(m, MF_STRING | (cur && !cfg_compat(&G) ? 0 : MF_GRAYED), IDC_TEMPLATE,
                cfg_compat(&G) ? L"Prompt template  (llama.cpp and Strata only)" : L"Prompt template");
    GetWindowRect(b, &br);
    cmd = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_RIGHTALIGN | TPM_TOPALIGN, br.right, br.bottom + 2, 0, hMain, NULL);
    DestroyMenu(m);
    if (cmd == IDC_SET)
        show_settings();
    else if (cmd == IDC_EXP)
        act_export();
    else if (cmd == IDC_SAVEANS)
        act_save_answer();
    else if (cmd == IDC_IMP)
        act_import();
    else if (cmd == IDC_FILES)
        act_files();
    else if (cmd == IDC_TEMPLATE)
        act_template();
}
/* ---------- worker messages (WM_APP_MSG) ----------
   Worker and tool threads post a Msg (worker.h post_msg); app_msg runs the handler of its kind on the UI thread and
   frees it. Kinds: win_base.h MSG_*. */

/* stats, token info, progress and tool states arrive while text streams: they must not force a flush (it would bypass
   pacing, fade and live markdown) */
static int msg_flushes(int kind) { return kind != MSG_STATS && kind < MSG_UNCERTAIN; }

static int g_run_err; /* the run's last request failed (app_msg) */
/* nothing runs any more: the next queued message goes out; after Stop or a failed request all of them go back into the
   box instead (sending the next one would most likely fail too) */
static void queue_idle(void)
{
    if (busy || !g_qn || g_compacting)
        return;
    if (g_stop || g_run_err)
        queue_restore();
    else
        queue_flush(NULL);
}

/* MSG_CONTENT / MSG_REASONING of the reply being generated */
static void msg_stream(HWND h, Msg *g)
{
    Node *n = &genConv->n[genNode];
    app_amort(g->kind ? &n->reasoning : &n->content, &gl[g->kind], &gc[g->kind], g->text);
    if (g_prog_shown)
    { /* the prompt is read: without the live speed line the progress text would stay up during the reply */
        g_prog_shown = 0;
        if (!G.stats)
            set_status(g->kind ? "Thinking..." : "Generating...");
    }
    if (g->kind == MSG_REASONING && !g_think_t0)
        g_think_t0 = GetTickCount();
    if (cur == genConv && g->kind == MSG_REASONING && !G.thoughts && !g_lt.on && genPhase != 2)
    { /* reasoning hidden: only the animated "Thinking" line */
        ScrollKeep k;
        flush_stream();
        keep_begin(&k);
        lt_begin(NULL);
        keep_end(&k);
    }
    if (cur == genConv && (g->kind == MSG_CONTENT || G.thoughts))
    {
        if (g_pend.n && g_pend_kind != g->kind)
            flush_stream();
        g_pend_kind = g->kind;
        sb_puts(&g_pend, g->text);
        pace_arrival();
        if (!g_timer_on)
        {
            SetTimer(h, 1, flush_interval(), NULL);
            g_timer_on = 1;
        }
    }
}

/* MSG_UNCERTAIN: uncertain token of the answer, "off\tlen\tp\talternatives" */
static void msg_uncertain(char *a)
{
    if (genConv && genNode < genConv->cnt)
    {
        char *b = strchr(a, '\t'), *c = b ? strchr(b + 1, '\t') : NULL, *d = c ? strchr(c + 1, '\t') : NULL;
        int off = atoi(a), len = d ? atoi(b + 1) : 0;
        if (d && off >= 0 && len >= 0 && (size_t)off + (size_t)len <= gl[0]) /* gl[0]: its length (app_amort), no strlen per token */
            tk_add(&genConv->n[genNode], off, len, (float)atof(c + 1), d + 1);
    }
}

/* MSG_PROGRESS: prompt processing progress, "processed\ttotal\tcache\tms" */
static void msg_progress(const char *t)
{
    int pr = 0, tot = 0, ca = 0, ms = 0;
    char st[200];
    sscanf(t, "%d\t%d\t%d\t%d", &pr, &tot, &ca, &ms);
    if (tot > 0 && pr < tot)
    {
        snprintf(st, sizeof st, "Reading the prompt: %d%%  (%d of %d tokens, %d from cache)%s", (int)((long long)pr * 100 / tot), pr, tot, ca,
                 tot - ca > 2000 ? "  -  a long prompt takes a while" : "");
        set_status(st);
        g_prog_shown = 1;
    }
}

/* MSG_ERROR: the request failed. An API that refused the prompt as too long: learn the size, then (MSG_DONE)
   compress and send once more */
static void msg_error(const char *t)
{
    char b[700];
    int ovl = 0;
    snprintf(b, sizeof b, "\n[Error] %s\n", t);
    g_loop_err = 1; /* no handoff / nudge after a failed request */
    ev_note_err(t);
    if (cfg_compat(&G) && !g_stop && api_ctx_overflow(t, &ovl))
    {
        int guess = (int)(g_req_chars / g_cpt * 0.9); /* no size in the message: 90% of the refused prompt */
        if (ovl || guess >= 1000)
            ms_ctx_learn(ovl ? ovl : guess, ovl != 0);
        g_ovf_lim = ovl ? ovl : guess;
        if (G.ctx_limit > 0)
            snprintf(b, sizeof b, "\n[Error] %.500s\nThe prompt is too long for this model: lower Settings > Context limit "
                                  "(now %d).\n", t, G.ctx_limit);
        else if (g_ovf_retry || g_loop_phase || cur != genConv)
            snprintf(b, sizeof b, "\n[Error] %.500s\nStill too long after fitting it to %d tokens: set Settings > Context "
                                  "limit lower.\n", t, ctx_lim());
        else
            g_ovf_pending = 1; /* no error line: MSG_DONE sends again */
    }
    if (!cfg_compat(&G) && G.effort[0] && !G.nothink)
    { /* the template rejected the effort level and named the ones it takes: offer those from now on */
        char lv[128];
        if (effort_levels_from_error(t, lv, sizeof lv))
        {
            size_t L = strlen(b);
            strcpy(g_effort_learned, lv);
            snprintf(g_effort_lmodel, sizeof g_effort_lmodel, "%s", G.model);
            strcpy(g_effort_levels, lv);
            g_effort_caps = 1;
            think_btn_update();
            {
                SB sh = {0}; /* "|low|medium|xhigh|" -> "low, medium, xhigh" */
                for (const char *z = lv + 1; *z; z++)
                    if (*z != '|')
                        sb_putc(&sh, *z);
                    else if (z[1])
                        sb_puts(&sh, ", ");
                snprintf(b + L, sizeof b - L, "This model accepts reasoning effort %s only: the Think menu now offers those. "
                                              "Pick one (or On) and send again.\n", sbs(&sh));
                free(sh.p);
            }
        }
    }
    if (cur == genConv && !g_ovf_pending)
    {
        ScrollKeep k;
        keep_begin(&k);
        lt_end();
        re_add(b, strlen(b), cErr, 0, FACE);
        keep_end(&k);
    }
    set_status(g_ovf_pending ? "The prompt is too long for this model: compressing, then sending again ..." : t);
    if (!g_stop && prov_watched(G.provider) && !g_ev_on)
        srv_check(); /* restarted, another model, a smaller context? (silent when nothing changed) */
}

/* ----- MSG_DONE, the reply is finished: the steps below run in this order (msg_done) ----- */

/* done_measure: the reply ran out of context (finish_reason "length" without reaching Max tokens; request.h
   reply_ctx_full). done_status says so instead of "cut at Max tokens". */
static int g_done_full, g_done_used; /* g_done_used: prompt + reply tokens of that request */
/* measurements of the finished request: silent-drop check, calibration, reply reserve, eval and cache counters */
static void done_measure(Node *n)
{
    int sd = !g_stop ? drop_check(genConv) : 0; /* the server left out part of the prompt silently */
    g_done_full = !g_stop && !sd && n->trunc &&
                  reply_ctx_full(g_last_prompt_n, g_last_pred_n, ctx_lim(), G.maxtok[0] ? (int)atof(G.maxtok) : 0);
    g_done_used = g_last_prompt_n + g_last_pred_n;
    if (g_last_prompt_n > 0 || g_last_pred_n > 0)
    { /* what this request used, kept with the reply (the sidebar's stats); before drop_apply changes the count */
        n->tin += g_last_prompt_n;
        n->tout += g_last_pred_n;
        n->tcache += g_last_cache_n > 0 ? g_last_cache_n : 0;
    }
    if (g_req_t0)
    {
        n->tms += (long long)(GetTickCount64() - g_req_t0);
        g_req_t0 = 0;
    }
    use_touch(); /* the sidebar's stats line sums again (conv_list.h row_use_cached) */
    genConv->dirty = 1;
    if (!g_stop)
    {
        ms_note_gen(g_last_prompt_n, sd ? 0 : g_job_chars, g_done_full ? 2 : n->trunc != 0); /* a cut prompt must not calibrate */
        /* reply reserve (request.h pred_reserve); a reply that ran out of context needed more than it got. Before
           done_compact_check: its threshold (ctx_trigger) leaves that room */
        pred_note(G.model, g_done_full ? pred_ctx_full(g_last_pred_n) : g_last_pred_n);
    }
    ev_note_gen(g_last_prompt_n, g_last_cache_n, g_last_pred_n);
    if (g_last_prompt_n > 0 && g_last_cache_n >= 0)
    { /* how much of the prompt the server reused: shown in the context view */
        genConv->cache_req++;
        genConv->cache_hit += g_last_cache_n;
        genConv->cache_tot += g_last_prompt_n;
    }
    if (sd)
        drop_apply(sd); /* learn the smaller size; the measurement becomes the real prompt size */
}
/* run the reply's tool calls? 1 = yes; Stop or the round limit drops them (*rlim = 1 for the limit) */
static int done_tool_calls(Node *n, int *rlim)
{
    int maxr = atoi(G.toolmax);
    if (maxr <= 0)
        maxr = 10;
    if (!g_stop && !g_loop_phase)
        tool_text_calls(n); /* calls the server left in the text (not in a handoff: tool_choice none) */
    if (!n->tcalls || !*n->tcalls)
        return 0;
    if (g_stop)
    {
        free(n->tcalls);
        n->tcalls = NULL;
        return 0;
    }
    if (g_toolround >= maxr)
    {
        free(n->tcalls);
        n->tcalls = NULL;
        *rlim = 1;
        set_status("Tool round limit reached (Settings > Max tool rounds)");
        return 0;
    }
    return 1;
}
/* compress after the reply when the context is over the mark (or prepare early while idle) */
static void done_compact_check(int cont)
{
    int lim = ctx_lim(), used = g_last_prompt_n + g_last_pred_n;
    if (G.autocompact && lim > 0 && !g_stop && !loop_owns(genConv)) /* the loop decides before the next generation */
    {
        int trig = ctx_trigger(lim);
        if (used > trig)
            compact_maybe(genConv, used, trig, 0);
        else if (!cont && G.precompact && used > trig * 85 / 100)
            compact_maybe(genConv, used, trig * 85 / 100, 1); /* idle now: prepare early */
    }
}
/* an empty reply without tool calls (error, Stop before the first token) is taken out of the tree */
static void done_drop_empty(Node *n, int cont)
{
    if (!cont && !n->content[0] && !n->reasoning[0])
    {
        Node *pn = &genConv->n[n->parent];
        for (int k = 0; k < pn->nk; k++)
            if (pn->kids[k] == genNode)
            {
                memmove(&pn->kids[k], &pn->kids[k + 1], (size_t)(pn->nk - k - 1) * sizeof(int));
                pn->nk--;
                break;
            }
        if (genConv->leaf == genNode)
            genConv->leaf = n->parent;
    }
}
/* the self-check call with its full task, for the runner only (crit_attach): the reply node keeps a short one */
static char *g_crit_calls;
/* start the tool round of the reply; stays busy until the tools finish (MSG_TOOLSDONE) */
static void done_run_tools(void)
{
    int lim = ctx_lim();
    size_t cap = 60000;
    if (!g_crit_calls)
        g_toolround++; /* llamac's own self-check is not one of the user's Max tool rounds */
    set_status("Running tools...");
    if (lim > 0)
    { /* each result may use at most ~40% of the free context, shared between the calls */
        long long fr = (long long)lim - g_last_prompt_n - g_last_pred_n - reply_reserve(&G, lim);
        int nc = tc_count(genConv->n[genNode].tcalls);
        cap = fr > 0 ? (size_t)(fr * 0.4 * g_cpt / (nc > 0 ? nc : 1)) : 4000;
    }
    loop_gate_tools(genConv); /* LlamaC Loop: reading waits for a save when much is unsaved */
    tool_run_start(g_crit_calls ? g_crit_calls : genConv->n[genNode].tcalls, cap, genConv->id);
    free(g_crit_calls);
    g_crit_calls = NULL;
}
/* the reply n ran out of context (g_done_full): why, what LlamaC does about it (compression started, or why not;
   the room it now keeps for this model's replies) and what to do: Regenerate (Continue would run out at once) */
static void done_status_full(const Node *n)
{
    char st[900];
    int lim = ctx_lim(), room = reply_reserve(&G, lim), pct = G.compact_pct, k;
    const char *what = *crit_answer(n->content) ? "writing its answer" : "thinking";
    k = snprintf(st, sizeof st, "The reply ran out of context (%d tokens used) while the model was %s, not at Max tokens. ",
                 g_done_used, what);
    if (k < 0 || k >= (int)sizeof st)
        k = 0;
    if (g_compacting)
        k += snprintf(st + k, sizeof st - k, "Compressing older messages; then Regenerate. ");
    else if (!G.autocompact)
        k += snprintf(st + k, sizeof st - k, "Automatic compression is off (Settings); Regenerate shortens what is sent. ");
    else if (g_cskip[0])
        k += snprintf(st + k, sizeof st - k, "%s Regenerate. ", g_cskip);
    else
        k += snprintf(st + k, sizeof st - k, "Regenerate. ");
    if (k > 0 && k < (int)sizeof st)
        k += snprintf(st + k, sizeof st - k, "Now %d tokens stay free for this model's replies.", room);
    if (k > 0 && k < (int)sizeof st && pct > 0 && lim - lim * pct / 100 < room)
        k += snprintf(st + k, sizeof st - k, " Compress at %d%% (Settings) leaves only %d: set it lower, or 0 = auto.",
                      pct, lim - lim * pct / 100);
    else if (k > 0 && k < (int)sizeof st && !strcmp(what, "thinking"))
        snprintf(st + k, sizeof st - k, " A lower thinking effort also helps.");
    set_status(st);
}
/* what the status line says about the finished reply: cut tool call, cut reply, thinking without an answer, silently
   dropped messages */
static void done_status(int cont, int think_only)
{
    LONG dropped = InterlockedExchange(&g_w_dropped, 0);
    if (g_done_full)
    { /* also when a tool call was cut by it: Max tokens is not the cause. Busy = LlamaC Loop went on: its status */
        if (!cont && !busy && genConv && genNode < genConv->cnt)
            done_status_full(&genConv->n[genNode]);
    }
    else if (!cont && dropped && !g_stop)
        set_status("A tool call was cut at Max tokens and was not run. Raise Max tokens in Settings, or ask for "
                   "smaller steps (e.g. write a long file in parts).");
    else if (!cont && genConv && genNode < genConv->cnt && genConv->n[genNode].trunc && !g_stop)
        set_status("The reply was cut at Max tokens. Edit reply -> Continue from here lets the model go on.");
    else if (think_only && !busy)
        set_status("The model ended its turn inside its thinking (no answer, no tool call). Regenerate, or send "
                   "\"continue\".");
    if (g_sd_note[0])
    { /* drop_apply: the server left out older messages without an error */
        set_status(g_sd_note);
        g_sd_note[0] = 0;
    }
}
/* MSG_ERROR found the prompt too long for an API: the empty reply is gone (done_drop_empty), so the leaf is the
   message it answered. Send it again with the smaller size - start_gen_px compresses first (the character estimate
   is over the new mark) and fitting trims the rest. Once per send. */
static void done_overflow_retry(void)
{
    if (g_ovf_pending)
    {
        g_ovf_pending = 0;
        if (!busy && !g_stop && genConv && cur == genConv)
        {
            int parent = genConv->leaf;
            g_ovf_retry = 1;
            start_gen_ex(parent, genConv->n[parent].role == ROLE_TOOL);
            if (busy && g_compacting)
            {
                char st[200];
                snprintf(st, sizeof st, "The prompt was too long for this model (limit ~%d tokens): compressing, then sending again ...",
                         g_ovf_lim);
                set_status(st);
            }
        }
    }
    else
        g_ovf_retry = 0; /* a reply came back (or a failure that is not an overflow): the next send may retry again */
}
/* ----- self-check (setting critique) -----
   A final answer (no tool calls) gets one agent call of kind critique, added by llamac as the reply's own tool call
   (id CRIT_ID_PFX..., tools.h runs it outside the Tools list, tool set and approvals); kind code_review when the turn
   changed files: it gets their diffs, and the model then fixes what holds. Its report ends with CQ_TAIL / CR_TAIL,
   and msg_tools_done starts the model's next reply as after any tool round: a revision (the draft then folds,
   render.h render_draft) or CRIT_NOCHANGE. Once per user message (crit_in_turn). Appended only: earlier messages
   and the cached prefix stay as they are. */
static char g_crit_note[200]; /* why it was skipped: the status line after msg_done */
/* the reply n is a final answer that gets its self-check (when available: crit_avail). LlamaC Loop: msg_done asks
   only when the loop does not go on; never for the handoff reply */
static int crit_due(const Node *n, int rlim)
{
    return G.critique && !g_stop && !rlim && genConv && n->role == ROLE_ASSIST && !n->trunc && *crit_answer(n->content) &&
           queue_for(genConv) < 0 && !g_loop_phase && !crit_in_turn(genConv, genNode);
}
/* the self-check can run now; else *why says why (G is the working chat's while busy: prompt_sync waits). Tool set
   None sends no "tools", and some APIs refuse tool calls in the history without them. */
static int crit_avail(const char **why)
{
    const char *w = !G.tools_on                           ? "tools are off (Settings)"
                    : G.toolset == 2                      ? "this chat's tool set is None"
                    : !prov_subagents(G.provider, g_nslots) ? "the server's slot count is not known yet (it did not answer /props)"
                                                          : NULL;
    if (why)
        *why = w;
    return !w;
}
/* 1 = the call was added to n (run it as the reply's tool round) */
static int crit_attach(Node *n, int rlim)
{
    SB task = {0}, calls = {0}, stub = {0};
    char id[64];
    const char *why, *kind;
    int lim = ctx_lim(), code;
    if (!crit_due(n, rlim))
        return 0;
    if (!crit_avail(&why))
    { /* never silently: the setting is on and the answer was not checked */
        snprintf(g_crit_note, sizeof g_crit_note, "Self-check skipped: %s.", why);
        return 0;
    }
    if (g_compacting && g_compact_early && !g_ccancel && (lim <= 0 || est_tokens(genConv) < 0 || est_tokens(genConv) <= ctx_trigger(lim)))
        compact_cancel(); /* an early summary is not needed yet and would share the slot with the critic (as agent_cmd_start) */
    code = G.fsroot[0] && crit_code(genConv, genNode); /* the turn changed files: review the changes */
    kind = code ? CRIT_KIND_CODE : CRIT_KIND;
    crit_task(&task, genConv, genNode, (size_t)((lim > 0 ? lim : 8192) * 0.35 * g_cpt), code); /* agent_call's budget: 0.8 */
    snprintf(id, sizeof id, CRIT_ID_PFX "%llx", (unsigned long long)now_ms());
    agent_cmd_calls(&calls, id, kind, task.p);
    free(g_crit_calls);
    g_crit_calls = calls.p; /* the runner gets the full task (done_run_tools) */
    agent_cmd_calls(&stub, id, kind, code ? CR_CALL_TASK : CQ_CALL_TASK); /* the history a short one: the full task
                                                  would repeat the message and the answer in every later request */
    setstr(&n->tcalls, stub.p);
    free(task.p);
    free(stub.p);
    ag_shared_owner(genConv); /* the agent's "replaced the cache" note belongs to this chat's next request */
    return 1;
}
/* the final reply n of a turn that had a self-check: the draft folds, so render from the draft on (the revision may
   have used tools first, so the draft can be further up) */
static void crit_revised(Node *n)
{
    if (cur != genConv)
        return;
    for (int i = n->parent; i >= 0 && i < genConv->cnt && i != genConv->root; i = genConv->n[i].parent)
    {
        const Node *m = &genConv->n[i];
        if (crit_turn_start(m))
            return;
        if (m->role == ROLE_ASSIST && crit_call_in(m->tcalls))
        {
            rd_from_node(i);
            return;
        }
    }
}
static void msg_done(HWND h)
{
    int cont = 0, rlim = 0, looped, handoff, think_only = 0;
    g_done_full = 0; /* done_measure sets it for this reply */
    g_gen_live = 0; /* the next render_all() shows the reply as finished (no live thinking block) */
    if (g_timer_on)
    {
        KillTimer(h, 1);
        g_timer_on = 0;
    }
    if (genConv && genNode < genConv->cnt)
    {
        Node *n = &genConv->n[genNode];
        { /* a masked request: the reply names placeholders; the chat (and the tools) get the real values */
            int back = priv_restore(&n->content);
            back |= priv_restore(&n->reasoning);
            back |= priv_restore_json(&n->tcalls);
            if (back)
            {
                for (int k = 0; k < n->ntk; k++)
                    free(n->tk[k].alts); /* token offsets no longer fit */
                n->ntk = 0;
                rd_from_node(genNode);
            }
        }
        done_measure(n);
        cont = done_tool_calls(n, &rlim);
        /* thought, then ended the turn: no answer, no tool call (also none in the text). Not after an error (msg_error;
           loop_after_reply clears g_loop_err, so read it here), Stop, a cut reply or dropped calls */
        think_only = !cont && !rlim && !g_stop && !g_loop_err && !n->trunc && reply_think_only(n->content, n->reasoning);
        if (!cont)
            crit_revised(n);
        /* a self-check follows: no early summary now (it would share the slot with the critic and be cancelled at once
           by crit_attach); the turn's end prepares it (msg_tools_done, or this after the revision) */
        done_compact_check(cont || (crit_due(n, rlim) && crit_avail(NULL)));
        g_cpt = ms_cpt();
        done_drop_empty(n, cont);
    }
    handoff = g_loop_phase && genConv == g_loop_conv; /* loop_after_reply clears it: the handoff notes are no answer */
    /* LlamaC Loop: handoff reply -> new session, open plan items -> continue (starts a generation) */
    looped = loop_after_reply(genConv, genNode, &cont, rlim);
    /* self-check: only a reply that ends the task (the Loop does not go on with it) is a final answer */
    if (!looped && !cont && !handoff && genConv && genNode < genConv->cnt && crit_attach(&genConv->n[genNode], rlim))
        cont = 1; /* runs as this reply's tool round */
    if (genConv)
        genConv->mod = now_ms();
    if (looped)
        ; /* busy with the next generation */
    else if (cont)
        done_run_tools();
    else
        set_busy(0);
    refresh_list();
    render_all();
    save_all();
    ms_save();
    if (g_crit_note[0])
    { /* before done_status: its warnings (cut reply, dropped messages) matter more and replace this */
        set_status(g_crit_note);
        g_crit_note[0] = 0;
    }
    done_status(cont, think_only);
    done_overflow_retry();
    queue_idle();
    InvalidateRect(hMain, &rcGauge, FALSE);
}

/* MSG_TOOLRESULT: "id\nname\n[\x02DIFF <len>\n<diff>][\x01IMAGE <dataurl>\n]result" -> a tool node under the leaf */
static void msg_tool_result(char *id)
{
    char *nm = strchr(id, '\n'), *res = NULL;
    if (nm)
    {
        *nm++ = 0;
        res = strchr(nm, '\n');
    }
    if (res && genConv)
    {
        *res++ = 0;
        int t = node_add(genConv, genConv->leaf, ROLE_TOOL);
        Node *tn = &genConv->n[t];
        if (!strncmp(res, "\x02" "DIFF ", 6))
        { /* the diff of a file change (tools.h): "\x02DIFF <len>\n<diff>" before the result */
            char *e = NULL;
            unsigned long dl = strtoul(res + 6, &e, 10);
            if (e && *e == '\n' && strlen(e + 1) >= dl)
            {
                free(tn->diff);
                tn->diff = xstrndup(e + 1, dl);
                res = e + 1 + dl;
            }
        }
        if (!strncmp(res, "\x01IMAGE ", 7) && strchr(res, '\n'))
        { /* screenshot: the image is attached to the tool result */
            char *nl2 = strchr(res, '\n');
            *nl2 = 0;
            att_add(tn, ATT_IMAGE, "screenshot.png", res + 7, "image/png");
            res = nl2 + 1;
        }
        setstr(&tn->content, res);
        setstr(&tn->tcid, id);
        setstr(&tn->tname, nm);
        genConv->leaf = t;
        {
            int rc = tool_repeat_count(genConv, t); /* the same call with the same result again */
            if (rc >= TOOL_REPEAT_MIN)
            {
                SB m = {0};
                sb_puts(&m, tn->content);
                sb_printf(&m, TOOL_REPEAT_NOTE, rc);
                free(tn->content);
                tn->content = m.p;
                ms_note(MS_REPEAT);
            }
        }
        loop_tool_result(genConv, t); /* LlamaC Loop: "save before reading more" when much is unsaved */
        if (cur == genConv)
            render_all();
    }
}

/* MSG_TOOLSDONE: all tools of this round finished */
/* ----- "/agent kind task": the user delegates (actions.h do_send) -----
   The agent call goes into the chat as if the model had made it and runs as a tool round; after it the model answers
   from the report (msg_tools_done), so nothing depends on the model choosing to delegate. */

/* why "/agent kind" cannot run in this chat, NULL = it can (also the "/" popup, skills.h) */
static const char *agent_cmd_why(const char *kind)
{
    const char *why = NULL;
    int i, ok;
    tl_enter();
    i = G.tools_on ? tool_index_locked("agent") : -1;
    ok = i >= 0 && tool_in_set(&g_tools[i]);
    if (i < 0)
        why = "the tools are off (Settings)";
    else if (!ok)
        why = !prov_subagents(G.provider, g_nslots)       ? "the server's slot count is not known yet (it did not answer /props)"
              : name_in_list(G.tooloff, g_tools[i].name)   ? "it is switched off in the Tools list"
              : !toolset_allows(G.toolset, &g_tools[i])    ? "this chat's tool set does not include it"
                                                           : "there is no file tools root folder and no MCP tool to work with";
    else if (strcmp(kind, "research") && !G.fsroot[0]) /* the checks agent_call makes: refused here, nothing sent */
        why = "review and check need a file tools root folder (research works with the MCP tools)";
    else if (!strcmp(kind, "check") && !ag_cmd_ok_locked())
        why = "check runs commands, and run_command is not available in this chat (tool set, Tools list or Settings)";
    tl_leave();
    return why;
}
/* 1 = run it (kind, *task set), 0 = not this command (send the text as usual), -1 = refused: the status line says
   why and the text stays in the box */
static int agent_cmd_check(const char *text, char *kind, size_t kn, const char **task)
{
    char st[400];
    const char *why;
    int r = agent_cmd_parse(text, 0, kind, kn, task);
    if (r && (r = agent_cmd_parse(text, skill_exists("agent"), kind, kn, task)) == 0)
        return 0; /* the user's skill called "agent" */
    if (!r)
        return 0;
    if (r < 0)
    {
        snprintf(g_send_why, sizeof g_send_why, "Usage: /agent research|review|check <task> - say what the sub-agent should do (the message is still in the box).");
        set_status(g_send_why);
        return -1;
    }
    prompt_sync(0); /* the chat's tool set */
    why = agent_cmd_why(kind);
    if (why)
    {
        snprintf(st, sizeof st, "/agent is not available: %s. The message is still in the box.", why);
        snprintf(g_send_why, sizeof g_send_why, "%s", st);
        set_status(st);
        return -1;
    }
    return 1;
}
/* the user message u is in the chat: add the agent call under it and run it */
static void agent_cmd_start(int u, const char *kind, const char *task)
{
    SB calls = {0};
    char id[64];
    int a, lim = ctx_lim(), est = est_tokens(cur);
    size_t cap = 60000;
    snprintf(id, sizeof id, "call_user_%llx", (unsigned long long)now_ms());
    agent_cmd_calls(&calls, id, kind, task);
    if (g_compacting && g_compact_early && !g_ccancel && (lim <= 0 || est < 0 || est <= ctx_trigger(lim)))
        compact_cancel(); /* an early summary is not needed yet (as in start_gen) */
    ag_shared_owner(cur); /* the agent's "replaced the cache" note belongs to this chat's next request */
    g_follow = 1;
    a = node_add(cur, u, ROLE_ASSIST);
    setstr(&cur->n[a].tcalls, calls.p);
    if (G.model[0])
        setstr(&cur->n[a].model, G.model);
    cur->leaf = a;
    cur->dirty = 1;
    cur->mod = now_ms();
    genConv = cur;
    genNode = a;
    genPhase = 0;
    g_gen_live = 0;
    g_stop = 0;
    g_toolround = 1;
    if (lim > 0 && est >= 0)
    { /* the share of the free context a tool result may use (done_run_tools) */
        long long fr = (long long)lim - est - reply_reserve(&G, lim);
        cap = fr > 0 ? (size_t)(fr * 0.4 * g_cpt) : 4000;
    }
    set_busy(1);
    render_all();
    set_status("Running the agent ...");
    loop_gate_tools(cur);
    tool_run_start(calls.p, cap, cur->id);
    free(calls.p);
}

static void msg_tools_done(void)
{
    int sr;
    if (g_stop || !genConv)
    {
        set_busy(0);
        refresh_list();
        render_all();
        save_all();
        queue_restore();
    }
    else if (genConv->leaf >= 0 && genConv->n[genConv->leaf].role == ROLE_TOOL && crit_id(genConv->n[genConv->leaf].tcid) &&
             (!strncmp(genConv->n[genConv->leaf].content, "Error", 5) || crit_verdict_ok(genConv->n[genConv->leaf].content)))
    { /* the self-check failed, or found no problem: nothing to revise, the draft stays the answer (no request) */
        char st[300];
        const char *ec = genConv->n[genConv->leaf].content;
        if (strncmp(ec, "Error", 5))
            snprintf(st, sizeof st, "Self-check: no problems found.");
        else
            snprintf(st, sizeof st, "%.290s", strlen(ec) > 7 ? ec + 7 : ec); /* "Error: the self-check ..." */
        st[0] = (char)toupper((unsigned char)st[0]);
        done_compact_check(0); /* the turn ends here: the early summary msg_done left out for the critic */
        set_busy(0);
        refresh_list();
        render_all();
        save_all();
        set_status(st);
        queue_idle();
    }
    else if (queue_for(genConv) >= 0 && !g_compacting && !g_loop_phase)
    { /* a message queued while the model worked: it joins the task now, between two tool rounds, as a
         user message after the tool results (instead of waiting for the end of the whole task) */
        Conv *wc = genConv; /* the working chat */
        save_all();
        set_busy(0);
        g_send_mid = 1;
        sr = queue_flush(wc); /* do_send: the user node under the last tool result, then the next generation */
        g_send_mid = 0;
        if (!busy && wc == cur) /* nothing was sent (empty, or refused: it is back in the box): the task goes on */
        {
            start_gen_ex(wc->leaf, 1);
            if (sr == SEND_REFUSED)
                set_status(g_send_why);
        }
        else if (busy && sr != SEND_AGENT) /* a "/agent" call shows its own status */
            set_status("Your message was added between two tool rounds: the model reads it now.");
    }
    else
    {
        if (cur != genConv)
            select_conv(genConv);
        save_all();
        start_gen_ex(genConv->leaf, 1);
    }
}

/* ----- MSG_COMPACTED ----- */

/* the generation that waited for the compression (g_wait_*): send it now, with the compressed chat or (cancelled)
   the uncompressed one - fitting keeps that inside the context. need_busy: only while still busy (cancelled) */
static void compact_resume(int need_busy)
{
    int alive = 0;
    if (!g_wait_gen)
        return;
    g_wait_gen = 0;
    for (int i = 0; i < nconv; i++)
        if (convs[i] == g_wait_conv)
            alive = 1;
    if (alive && g_wait_parent < g_wait_conv->cnt && (!need_busy || busy))
    {
        char *pf = g_wait_prefill;
        g_wait_prefill = NULL;
        if (cur != g_wait_conv)
            select_conv(g_wait_conv);
        start_gen_px(g_wait_parent, g_wait_cont, pf);
        free(pf);
    }
    else
        set_busy(0);
}
/* a summary "conv\nkeep\nsummary": a new ROLE_SYS node under the root takes the kept node; the original prefix stays a
   sibling branch. 1 = applied */
static int compact_apply(const char *text)
{
    char *nl1 = strchr(text, '\n'), *nl2 = nl1 ? strchr(nl1 + 1, '\n') : NULL;
    if (nl2)
    {
        Conv *tc = (Conv *)(size_t)strtoull(text, NULL, 10);
        int keep = atoi(nl1 + 1), alive = 0;
        for (int i = 0; i < nconv; i++)
            if (convs[i] == tc)
                alive = 1;
        if (alive && keep > 0 && keep < tc->cnt && tc->n[keep].parent >= 0)
        {
            int s = node_add(tc, tc->root, ROLE_SYS);
            Node *kn;
            Node *op;
            setstr(&tc->n[s].content, nl2 + 1);
            { /* keep the original prompt: the summary node's `reasoning` field holds it for the model, its
                 `orig` field the full one (with long pastes) for the copy only; both inherited when an earlier
                 summary is compressed again */
                int t = keep;
                while (tc->n[t].parent >= 0 && tc->n[t].parent != tc->root)
                    t = tc->n[t].parent;
                const char *orig = tc->n[t].role == ROLE_SYS    ? tc->n[t].reasoning
                                   : tc->n[t].role == ROLE_USER ? tc->n[t].content
                                                                : "";
                SB o = {0}, u = {0};
                compact_clip(&o, orig, 20000);
                setstr(&tc->n[s].reasoning, o.p ? o.p : "");
                if (tc->n[t].role == ROLE_SYS && tc->n[t].orig)
                    sb_puts(&u, tc->n[t].orig);
                else if (tc->n[t].role == ROLE_USER)
                    node_prompt(&u, &tc->n[t]);
                if (u.p && strcmp(u.p, sbs(&o))) /* kept only when it differs: a paste, or clipped */
                    setstr(&tc->n[s].orig, u.p);
                free(o.p);
                free(u.p);
            }
            kn = &tc->n[keep];
            op = &tc->n[kn->parent];
            for (int k = 0; k < op->nk; k++)
                if (op->kids[k] == keep)
                {
                    memmove(op->kids + k, op->kids + k + 1, (size_t)(op->nk - k - 1) * sizeof(int));
                    op->nk--;
                    break;
                }
            kn->parent = s;
            kid_add(tc, s, keep);
            tc->mod = now_ms();
            tc->dirty = 1;
            if (cur == tc)
                render_all();
            save_all();
            return 1;
        }
    }
    return 0;
}
static void msg_compacted(const char *text)
{
    if (!strcmp(text, "!cancelled"))
    { /* Stop, or the user's message went first: not a failure, may run again later */
        g_compacting = 0;
        g_clast_fail = 0;
        set_status(g_compact_early ? "Early compression cancelled: your message went first." : "Compression cancelled.");
        compact_resume(1);
        queue_idle();
        return;
    }
    {
        int ok = 0;
        const char *why = text && text[0] == '!' ? text + 1 : "the conversation changed while summarizing";
        if (text && *text && text[0] != '!')
            ok = compact_apply(text);
        g_compacting = 0;
        g_clast_fail = !ok;
        if (ok)
            g_meas_conv = NULL; /* the prompt shrank: the old measurement no longer applies */
        if (ok)
            set_status("Context compressed.");
        else
        {
            char sb2[520];
            snprintf(sb2, sizeof sb2, "Context compression failed: %.420s - will retry after a few more messages.", why);
            set_status(sb2);
        }
        compact_resume(0);
        queue_idle();
        InvalidateRect(hMain, &rcGauge, FALSE);
    }
}

/* ----- the end of a long run, told when LlamaC is not in front ----- */
#define RUN_NOTE_MS 15000 /* shorter runs: the user is most likely still looking */
/* after every message handled: the run is over when nothing is generated, run or queued any more */
static void run_ended(void)
{
    ULONGLONG ms;
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    if (busy || !g_run_t0 || g_qn)
        return;
    ms = g_run_t1 - g_run_t0; /* until it became idle: this may be a later message (a run that ended outside app_msg) */
    g_run_t0 = 0;
    if (ms < RUN_NOTE_MS || g_stop || g_ev_on)
        return;
    if (fg)
        GetWindowThreadProcessId(fg, &pid);
    if (pid == GetCurrentProcessId() || (hPanel && IsWindowVisible(hPanel)))
        return; /* in front (also a dialog of it), or the panel, which stays on top */
    if (IsWindowVisible(hMain))
    {
        FLASHWINFO f = {sizeof f, hMain, FLASHW_TRAY, 3, 0}; /* the taskbar button: three flashes, then it stays lit */
        FlashWindowEx(&f);
    }
    else
        cp_tray_note(g_run_err ? L"The request failed. Click to see why." : L"The model has finished. Click to see the answer.");
}
static void app_msg(HWND h, Msg *g)
{
    int kind = g->kind;
    if (g->kind <= MSG_REASONING && genConv && genNode < genConv->cnt)
        msg_stream(h, g);
    else
    {
        if (msg_flushes(g->kind))
            flush_stream();
        switch (g->kind)
        {
        case MSG_STATS:
            if (G.stats)
                set_status(g->text);
            InvalidateRect(hMain, &rcGauge, FALSE);
            break;
        case MSG_UNCERTAIN:
            msg_uncertain(g->text);
            break;
        case MSG_PROGRESS:
            msg_progress(g->text);
            break;
        case MSG_LENGTH:
            if (genConv && genNode < genConv->cnt)
                genConv->n[genNode].trunc = 1;
            break;
        case MSG_KVSAVED:
            kv_mark(g->text); /* this chat's KV cache is now saved on the server */
            break;
        case MSG_KVFAIL:
            kv_forget(g->text); /* its saved KV cache could not be restored */
            break;
        case MSG_KVSLOT: /* a tool used slot 0 and could not put this chat's cache back (worker.h slot_lost) */
            if (!strcmp(g_slot_conv, g->text))
                g_slot_conv[0] = 0;
            break;
        case MSG_MCP:
            mcp_btn_update(); /* MCP servers started / stopped */
            break;
        case MSG_ERROR:
            msg_error(g->text);
            break;
        case MSG_DONE:
            msg_done(h);
            break;
        case MSG_TOOLCALLS: /* tool_calls of the assistant message just streamed */
            if (genConv && genNode < genConv->cnt)
                setstr(&genConv->n[genNode].tcalls, g->text);
            break;
        case MSG_TOOLRESULT:
            msg_tool_result(g->text);
            break;
        case MSG_TOOLSDONE:
            msg_tools_done();
            break;
        case MSG_STATUS:
            set_status(g->text);
            break;
        case MSG_TOOLSTATE: /* a tool call started / ended (tools.h tool_state_post): the call line shows it at once */
            tstate_note(g->text);
            tanim_tick(g_act_frame);
            break;
        case MSG_COMPACTED:
            msg_compacted(g->text);
            break;
        }
    }
    free(g->text);
    free(g);
    if (kind == MSG_ERROR)
        g_run_err = 1;
    if (kind > MSG_STATS)
    {
        queue_idle(); /* also after an end that did not look at the queue, or a queued message that was refused */
        run_ended();
    }
    if (kind == MSG_DONE)
        g_run_err = 0; /* sent again (a prompt too long): that reply counts */
}

static int g_insizemove; /* inside the move/size loop: WM_EXITSIZEMOVE re-renders once at the end */
static LRESULT CALLBACK MainProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (g_msgTaskbar && m == g_msgTaskbar)
    { /* Explorer restarted: the tray icon is gone */
        g_cp_tray = 0;
        if (G.copilot)
            cp_tray(1);
        return 0;
    }
    switch (m)
    {
    case WM_HOTKEY:
        if (w == CP_HK_ID)
            cp_toggle(1);
        else if (w == CP_SELHK_ID)
            sel_hotkey();
        return 0;
    case WM_APP_TRAY:
        if (LOWORD(l) == WM_LBUTTONUP)
            cp_toggle(0);
        else if (LOWORD(l) == WM_RBUTTONUP || LOWORD(l) == WM_CONTEXTMENU)
            cp_tray_menu();
        else if (LOWORD(l) == NIN_BALLOONUSERCLICK) /* cp_tray_note */
            cp_show();
        return 0;
    case WM_CREATE:
    {
        hMain = h;
        HINSTANCE hi = GetModuleHandleW(NULL);
        hFont = CreateFontW(-15, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        hFontB = CreateFontW(-15, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        hFontT = CreateFontW(-24, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        hSearch = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 10, 10, h, (HMENU)(INT_PTR)IDC_SEARCH, hi, NULL);
        SendMessageW(hSearch, EM_SETCUEBANNER, TRUE, (LPARAM)L"Search chats  (Ctrl+K)");
        hList = CreateWindowExW(0, L"LISTBOX", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWVARIABLE | LBS_HASSTRINGS, 0, 0, 10, 10, h, (HMENU)(INT_PTR)IDC_LIST, hi, NULL);
        hChat = CreateWindowExW(0, L"RICHEDIT50W", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL, 0, 0, 10, 10, h, (HMENU)(INT_PTR)IDC_CHAT, hi, NULL);
        SendMessageW(hChat, EM_EXLIMITTEXT, 0, 0x7FFFFFF0);
        SendMessageW(hChat, EM_SETBKGNDCOLOR, 0, (LPARAM)cBg);
        SetWindowSubclass(hChat, ChatSub, 2, 0);
        SendMessageW(hChat, EM_SETUNDOLIMIT, 0, 0);
        plan_create(h);
        ak_create(h);
        queue_create(h);
        hInput = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN, 0, 0, 10, 10, h, (HMENU)(INT_PTR)IDC_INPUT, hi, NULL);
        oldInput = (WNDPROC)SetWindowLongPtrW(hInput, GWLP_WNDPROC, (LONG_PTR)InputProc);
        ShowScrollBar(hInput, SB_VERT, FALSE); /* until the text is longer than the box (input_autosize) */
        hStatus = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW, 0, 0, 10, 10, h, (HMENU)(INT_PTR)IDC_STATUS, hi, NULL); /* actions.h draw_status */
        hModel = CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP | CBS_DROPDOWNLIST, 0, 0, 10, 300, h, (HMENU)(INT_PTR)IDC_MODEL, hi, NULL);
        SetWindowSubclass(hList, ListSub, 3, 0); /* conv_ui.h: task groups, marks, delete button */
        {
            HWND c[] = {hSearch, hList, hInput, hStatus, hModel};
            for (int i = 0; i < 5; i++)
                SendMessageW(c[i], WM_SETFONT, (WPARAM)hFont, TRUE);
        }
        SendMessageW(hSearch, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELONG(2, 2));
        SendMessageW(hInput, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELONG(4, 4));
        mkbtn(h, L"+  New chat", IDC_NEW);
        mkbtn(h, L"Copilot", IDC_CP_FLOAT);
        mkbtn(h, L"Update", IDC_UPDATE);
        ShowWindow(B(IDC_UPDATE), SW_HIDE);
        kanban_check();
        mkbtn(h, L"\u25A6", IDC_KANBAN); /* the text shows only when kanban.exe has no icon (theme.h draw_btn) */
        ShowWindow(B(IDC_KANBAN), g_kanban ? SW_SHOW : SW_HIDE);
        g_runner_ico = (HICON)LoadImageW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(2), IMAGE_ICON, KANBAN_ICO, KANBAN_ICO, 0);
        mkbtn(h, L"Llama-Runner", IDC_RUNNER); /* always shown: a click installs a missing Llama-Runner (runner.h) */
        { /* the cog: Segoe Fluent Icons (Windows 11) or MDL2 Assets (Windows 10) "Setting" glyph, else the Unicode gear */
            static const wchar_t *const faces[] = {L"Segoe Fluent Icons", L"Segoe MDL2 Assets"};
            HDC dc = GetDC(h);
            for (int i = 0; i < 2 && !hFontIcon; i++)
            {
                wchar_t got[LF_FACESIZE] = L"";
                HFONT f = CreateFontW(-16, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, faces[i]);
                HGDIOBJ o = SelectObject(dc, f);
                GetTextFaceW(dc, LF_FACESIZE, got);
                SelectObject(dc, o);
                if (!wcscmp(got, faces[i]))
                    hFontIcon = f;
                else
                    DeleteObject(f);
            }
            ReleaseDC(h, dc);
            mkbtn(h, hFontIcon ? L"\uE713" : L"\u2699", IDC_SET);
        }
        mkbtn(h, hFontIcon ? L"\uE72C" : L"\u21BB", IDC_REFRESH); /* Fluent / MDL2 "Refresh", like the cog */
        mkbtn(h, L"", IDC_ROOTBTN); /* the file tools root folder (act_root); its text: root_btn_update */
        mkbtn(h, L"Regenerate", IDC_REGEN);
        mkbtn(h, L"Edit last", IDC_EDIT);
        mkbtn(h, L"Edit reply", IDC_EDITREPLY);
        mkbtn(h, L"Delete msg", IDC_DELM);
        mkbtn(h, L"\u25C0", IDC_PREV);
        mkbtn(h, L"\u25B6", IDC_NEXT);
        mkbtn(h, L"Copy", IDC_COPY);
        mkbtn(h, L"Delete chat", IDC_DELC);
        mkbtn(h, L"+", IDC_ATTACH);
        mkbtn(h, L"MCP", IDC_MCPBTN);
        mkbtn(h, L"Tools", IDC_TOOLSBTN);
        mkbtn(h, L"Skills", IDC_SKILLSBTN);
        mkbtn(h, L"\x273B", IDC_THINKBTN);
        mkbtn(h, L"P", IDC_PROMPTBTN);
        mkbtn(h, L"Send", IDC_SEND);
        ShowWindow(mkbtn(h, L"Stop", IDC_STOP), SW_HIDE);
        hFontS = CreateFontW(-13, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        hFontI = CreateFontW(-17, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        hFontXS = CreateFontW(-10, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        hFontSym = CreateFontW(-16, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI Symbol");
        {
            HDC dc = GetDC(hInput);
            TEXTMETRICW tm;
            HGDIOBJ old = SelectObject(dc, hFont);
            GetTextMetricsW(dc, &tm);
            g_lineH = tm.tmHeight + tm.tmExternalLeading;
            SelectObject(dc, old);
            ReleaseDC(hInput, dc);
        }
        g_mtt = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP, CW_USEDEFAULT, CW_USEDEFAULT,
                                CW_USEDEFAULT, CW_USEDEFAULT, h, NULL, NULL, NULL);
        if (g_mtt)
        {
            SendMessageW(g_mtt, TTM_SETMAXTIPWIDTH, 0, 360);
            if (G.dark)
                SetWindowTheme(g_mtt, L"DarkMode_Explorer", NULL);
        }
        /* header tips (main_tip needs g_mtt: set here, after it exists) */
        main_tip(B(IDC_CP_FLOAT), "Back to the floating copilot panel (the hotkey does the same)");
        main_tip(B(IDC_UPDATE), "A newer LlamaC is available: see what is new and update (replaces llamac.exe and README.md, then restarts)");
        main_tip(B(IDC_SET), "Settings, export or import a chat, prompt template");
        main_tip(B(IDC_REFRESH), "Reconnect: read the model list and the server's properties again");
        main_tip(B(IDC_KANBAN), "Open the Kanban board (kanban.exe next to llamac.exe)");
        main_tip(B(IDC_RUNNER), "Start Llama-Runner (LlamaRunner.exe next to llamac.exe). If it is not there, the latest version is downloaded from GitHub first.");
        root_btn_update();
        main_tip(B(IDC_ATTACH), "Attach files: images, audio, text, PDF, DOCX, XLSX. You can also drop files here or paste with Ctrl+V. With attachments waiting, a click lists them: remove one or all, or add more.");
        main_tip(B(IDC_SEND), "Send (Enter). Shift+Enter starts a new line."); /* send_btn_update changes it */
        main_tip(B(IDC_STOP), "Stop the model. Queued messages go back into the input box.");
        main_tip(B(IDC_DELC), "Delete this chat (Ctrl+Shift+D). To delete several: Ctrl+click or Shift+click them in the list "
                              "(Ctrl+A: all), then press Delete or this button. The x on a row deletes that chat.");
        main_tip(B(IDC_PREV), "Previous branch of this conversation");
        main_tip(B(IDC_NEXT), "Next branch of this conversation");
        main_tip(B(IDC_EDITREPLY), "Edit the last reply and let the model continue from your text");
        main_tip(B(IDC_DELM), "Delete the last message");
        /* drops also work when the app runs elevated (UIPI would otherwise block them from Explorer) */
        ChangeWindowMessageFilterEx(h, WM_DROPFILES, MSGFLT_ALLOW, NULL);
        ChangeWindowMessageFilterEx(h, 0x0049 /* WM_COPYGLOBALDATA */, MSGFLT_ALLOW, NULL);
        DragAcceptFiles(h, TRUE);
        DragAcceptFiles(hInput, TRUE);
        RevokeDragDrop(hChat); /* the RichEdit registers its own OLE drop target, which swallows file drops */
        DragAcceptFiles(hChat, TRUE);
        set_theme();
        PostMessageW(h, WM_APP_INIT, 0, 0);
        {
            wchar_t t[MAX_PATH + 100];
            if (g_upd_from[0]) /* after an update the status line is soon overwritten: the title keeps it */
                _snwprintf(t, MAX_PATH + 100, L"LlamaC  -  updated from %hs to %ls  -  data: %ls", g_upd_from, LLAMAC_VERSION, dataDir);
            else
                _snwprintf(t, MAX_PATH + 100, L"LlamaC  -  data: %ls", dataDir);
            t[MAX_PATH + 99] = 0;
            SetWindowTextW(h, t);
        }
        return 0;
    }
    case WM_APP_ASK: /* a tool thread waits for an approval or an answer, or stopped waiting (askview.h) */
        ak_sync();
        send_btn_kick();
        return 0;
    case WM_APP_SENDST:
        if (send_btn_update())
            input_autosize(); /* the box got wider or narrower */
        return 0;
    case WM_APP_KB:
        set_status((const char *)l);
        free((void *)l);
        return 0;
    case WM_APP_UPDATE:
        if (w == 2)
            lr_done((LrJob *)l);
        else
            upd_msg(w, l);
        return 0;
    case WM_APP_CHATS:
        chats_take((ChatBatch *)l);
        return 0;
    case WM_APP_MODELS:
        if (models_done((ModelsJob *)l) && g_srv_wait)
            srv_wait_end(); /* a send waited for this server check */
        upd_after_models(); /* "Updated from ..." once after an update */
        think_btn_update(); /* the levels the model offers may have changed */
        return 0;
    case WM_APP_INIT:
        layout();
        mcp_btn_update();
        think_btn_update();
        tools_startup();
        tools_btn_update();
        skills_btn_update();
        set_status("Connecting...");
        if (!nconv)
            convs_add(conv_new());
        qsort(convs, (size_t)nconv, sizeof(Conv *), cmp_mod);
        select_conv(convs[0]);
        chats_load_start(h); /* the other chats, on a thread: the window is already usable */
        if (!g_ev_on)
            refresh_models();
        kb_scan_async(); /* knowledge folder: index in the background */
        upd_init();      /* newer release on GitHub? (background, setting updcheck) */
        SetFocus(hInput);
        cp_apply(); /* copilot mode: tray icon and hotkey */
        if (G.copilot)
            cp_show(); /* the main window stays hidden (WinMain did not show it) */
        if (!g_ev_on && !g_chats_loading)
            load_fail_show(); /* chat files that are not in the list (too large, damaged); else when loading ends */
        ev_start(); /* --run test mode: send the prompt */
        return 0;
    case WM_SIZE:
        if (w == SIZE_MINIMIZED && G.copilot)
        { /* copilot mode: minimized = in the tray */
            ShowWindow(h, SW_HIDE);
            return 0;
        }
        if (B(IDC_SEND))
        {
            layout();
            input_autosize(); /* another width wraps the text again: the box's height and scroll bar follow */
        }
        if (!g_insizemove && !busy && w != SIZE_MINIMIZED && g_colw != (g_rd_key >> 3))
            render_all(); /* maximize / restore / snap: no move-size loop, but the column width changed (while a
                             reply streams, the render_all at its end picks the new width up) */
        return 0;
    case WM_ACTIVATEAPP:
        if (w && !busy && g_srv_ok && srv_check_due(SRV_ACTIVE_MS))
            srv_check(); /* back to LlamaC after a while: the server may have been restarted with another model */
        break;
    case WM_ENTERSIZEMOVE:
        g_insizemove = 1;
        return 0;
    case WM_EXITSIZEMOVE:
        g_insizemove = 0;
        if (!busy && g_colw != (g_rd_key >> 3))
            render_all(); /* only when the column width changed: a plain move re-rendered the last message */
        return 0;
    case WM_ERASEBKGND:
    {
        RECT r;
        GetClientRect(h, &r);
        FillRect((HDC)w, &r, hbrBg);
        return 1;
    }
    case WM_PAINT:
        paint_main(h);
        return 0;
    case WM_LBUTTONUP:
    {
        POINT pt = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        if (PtInRect(&rcGauge, pt))
            act_context();
        else if (PtInRect(&rcFiles, pt))
            act_files();
        return 0;
    }
    case WM_SETCURSOR:
    {
        POINT pt;
        GetCursorPos(&pt);
        ScreenToClient(h, &pt);
        if ((HWND)w == h && (PtInRect(&rcGauge, pt) || PtInRect(&rcFiles, pt)))
        {
            SetCursor(LoadCursorW(NULL, IDC_HAND));
            return TRUE;
        }
        break;
    }
    case WM_GETMINMAXINFO:
        ((MINMAXINFO *)l)->ptMinTrackSize.x = 1000;
        ((MINMAXINFO *)l)->ptMinTrackSize.y = 560;
        return 0;
    case WM_MEASUREITEM:
        if (((MEASUREITEMSTRUCT *)l)->CtlType == ODT_LISTBOX && ((MEASUREITEMSTRUCT *)l)->CtlID == IDC_LIST)
        { /* every row as it is added (LBS_OWNERDRAWVARIABLE): the current chat's is taller (conv_list.h) */
            ((MEASUREITEMSTRUCT *)l)->itemHeight = (UINT)row_h((int)((MEASUREITEMSTRUCT *)l)->itemID);
            return TRUE;
        }
        break;
    case WM_DRAWITEM:
    {
        DRAWITEMSTRUCT *d = (DRAWITEMSTRUCT *)l;
        if (d->CtlType == ODT_LISTBOX)
            draw_list_item(d);
        else if (d->CtlType == ODT_BUTTON)
            draw_btn(d);
        else if (d->CtlType == ODT_STATIC && d->hwndItem == hStatus)
            draw_status(d);
        return TRUE;
    }
    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)w, cFg);
        SetBkColor((HDC)w, cSurf);
        return (LRESULT)hbrSurf;
    case WM_CTLCOLORLISTBOX:
        if ((HWND)l == hList)
        {
            SetTextColor((HDC)w, cFg);
            SetBkColor((HDC)w, cPanel);
            return (LRESULT)hbrPanel;
        }
        SetTextColor((HDC)w, cFg);
        SetBkColor((HDC)w, cSurf);
        return (LRESULT)hbrSurf;
    case WM_CTLCOLORSTATIC:
        SetTextColor((HDC)w, cDim);
        SetBkColor((HDC)w, cBg);
        return (LRESULT)hbrBg;
    case WM_CONTEXTMENU:
        if ((HWND)w == hList)
        {
            POINT pt;
            pt.x = (short)LOWORD(l);
            pt.y = (short)HIWORD(l);
            if (l == -1)
            { /* keyboard (Shift+F10 / menu key): at the selected item */
                RECT ir;
                int s = (int)SendMessageW(hList, LB_GETCURSEL, 0, 0);
                if (s < 0 || SendMessageW(hList, LB_GETITEMRECT, (WPARAM)s, (LPARAM)&ir) == LB_ERR)
                    return 0;
                pt.x = ir.left + 20;
                pt.y = ir.bottom;
                ClientToScreen(hList, &pt);
                conv_menu(s, pt.x, pt.y);
            }
            else
            {
                POINT cp = pt;
                ScreenToClient(hList, &cp);
                DWORD r = (DWORD)SendMessageW(hList, LB_ITEMFROMPOINT, 0, MAKELPARAM(cp.x, cp.y));
                if (HIWORD(r) == 0 && (int)LOWORD(r) < nmap)
                    conv_menu((int)LOWORD(r), pt.x, pt.y);
            }
            return 0;
        }
        break;
    case WM_DROPFILES:
    {
        HDROP d = (HDROP)w;
        UINT n = DragQueryFileW(d, 0xFFFFFFFF, NULL, 0);
        for (UINT i = 0; i < n; i++)
        {
            wchar_t f[MAX_PATH];
            DragQueryFileW(d, i, f, MAX_PATH);
            add_file(f);
        }
        DragFinish(d);
        SetFocus(hInput);
        return 0;
    }
    case WM_COMMAND:
    {
        int id = LOWORD(w), nt = HIWORD(w);
        if (id == IDC_LIST && nt == LBN_SELCHANGE)
        {
            int s = (int)SendMessageW(hList, LB_GETCURSEL, 0, 0);
            if (s >= 0 && s < nmap && convs[lmap[s]] == cur && GetWindowTextLengthW(hSearch) > 0)
                chat_find_jump(); /* the shown chat clicked again while searching */
            else if (s >= 0 && s < nmap && convs[lmap[s]] != cur)
            {
                cur = convs[lmap[s]];
                g_find_jump = GetWindowTextLengthW(hSearch) > 0;
                if (GetCapture() != hList) /* a click: after the button is up (ListSub), rows moving under a held
                                              button would let the list pick the row that moved under it */
                    lx_follow(); /* its row grows, the one left shrinks (conv_list.h) */
                render_switch(); /* at once, or behind the loading overlay (render.h) */
                stats_reset();
            }
            return 0;
        }
        if (id == IDC_SEARCH && nt == EN_CHANGE)
        {
            SetTimer(h, 2, 200, NULL);
            return 0;
        }
        if (id == IDC_INPUT)
        {
            if (nt == EN_CHANGE)
            {
                send_btn_update(); /* first: Stop next to Send changes the box's width, so its lines */
                input_autosize();
                skac_update(); /* "/name" skill suggestions */
            }
            return 0;
        }
        if (id == IDC_MODEL && nt == CBN_SELCHANGE)
        {
            int s = (int)SendMessageW(hModel, CB_GETCURSEL, 0, 0);
            if (s >= 0)
            {
                model_from_combo(s);
                cfg_save();
                if (cfg_ollama(&G))
                { /* each Ollama model has its own context size: unknown until the check (the next send loads it) */
                    g_nctx = 0;
                    srv_check();
                    InvalidateRect(hMain, &rcGauge, FALSE);
                }
            }
            return 0;
        }
        if (id != IDC_NEW && id != IDC_DELC)
            rs_settle(); /* render.h: a command acts on the shown chat: a switch still loading is finished first (a new
                            chat drops it in render_switch, deleting it drops it in convs_delete; a cancelled deletion
                            lets it go on loading) */
        switch (id)
        {
        case IDC_NEW:
            new_chat();
            break;
        case IDC_DELC:
            act_delconv();
            break;
        case IDC_EXP:
            act_export();
            break;
        case IDC_IMP:
            act_import();
            break;
        case IDC_SET:
            if (l == (LPARAM)B(IDC_SET))
                act_cog(); /* the cog button: a menu */
            else
                show_settings(); /* posted by code (copilot tray menu, Ctrl+,) */
            break;
        case IDC_UPDATE:
            upd_dialog();
            break;
        case IDC_CP_FLOAT:
            if (G.copilot)
                cp_show(); /* hides this window, the panel takes the chat view and the input box */
            break;
        case IDC_TEMPLATE:
            act_template();
            break;
        case IDC_REFRESH:
            refresh_models();
            break;
        case IDC_KANBAN:
        {
            wchar_t kp[MAX_PATH];
            kanban_check();
            if (!g_kanban || beside_exe(L"kanban.exe", kp) <= 0)
            { /* removed since the start: hide the button */
                layout();
                break;
            }
            if (!start_beside(hMain, kp))
                MessageBoxW(hMain, L"Could not start kanban.exe.", L"LlamaC", MB_OK | MB_ICONWARNING);
            break;
        }
        case IDC_RUNNER:
            lr_click();
            break;
        case IDC_ROOTBTN:
            act_root();
            break;
        case IDC_ATTACH:
        {
            if (npend && !attach_menu())
                break; /* attachments waiting: the menu removes them or asks for more */
            wchar_t f[MAX_PATH] = L"";
            OPENFILENAMEW o;
            memset(&o, 0, sizeof o);
            o.lStructSize = sizeof o;
            o.hwndOwner = owner_wnd();
            o.lpstrFile = f;
            o.nMaxFile = MAX_PATH;
            o.Flags = OFN_FILEMUSTEXIST;
            o.lpstrFilter = L"All supported\0*.png;*.jpg;*.jpeg;*.gif;*.webp;*.mp3;*.wav;*.txt;*.md;*.json;*.csv;*.log;*.c;*.h;*.cpp;*.py;*.ts;*.js;*.html;*.css;*.xml;*.yaml;*.yml\0All files\0*.*\0";
            if (GetOpenFileNameW(&o))
                add_file(f);
            break;
        }
        case IDC_REGEN:
            act_regen();
            break;
        case IDC_EDIT:
            act_edit();
            break;
        case IDC_EDITREPLY:
            act_edit_reply();
            break;
        case IDC_MCPBTN:
            mcp_menu();
            break;
        case IDC_TOOLSBTN:
            act_tools();
            break;
        case IDC_PROMPTBTN:
            act_prompt();
            break;
        case IDC_SKILLSBTN:
            act_skills();
            break;
        case IDC_THINKBTN:
            act_think();
            break;
        case IDC_QUEUE:
            act_queue();
            break;
        case IDC_CONTEXT:
            act_context();
            break;
        case IDC_DELM:
            act_delmsg();
            break;
        case IDC_PREV:
            act_nav(-1);
            break;
        case IDC_NEXT:
            act_nav(1);
            break;
        case IDC_COPY:
            act_copy();
            break;
        case IDC_SEND:
            send_click();
            break;
        case IDC_STOP:
            act_stop();
            SetFocus(hInput);
            break;
        case IDC_FIND:
            if (g_cp_on)
                break; /* Ctrl+K in the copilot panel: the sidebar is in the hidden main window */
            if (!sbVisible)
            {
                sbVisible = 1;
                layout();
            }
            SetFocus(hSearch);
            break;
        case IDC_SIDEBAR:
            if (g_cp_on)
                break;
            sbVisible = !sbVisible;
            layout();
            break;
        }
        return 0;
    }
    case WM_APP_MSG:
        app_msg(h, (Msg *)l);
        return 0;
    case WM_TIMER:
        if (w == 1)
        {
            flush_step();
            if (g_pend.n)
                SetTimer(h, 1, flush_interval(), NULL); /* more waiting: next tick, spaced by the measured cost */
            else
            {
                KillTimer(h, 1);
                g_timer_on = 0;
            }
        }
        else if (w == 3)
        {
            if (!fade_tick())
            {
                KillTimer(h, 3);
                g_fade_timer = 0;
            }
        }
        else if (w == 2)
        {
            KillTimer(h, 2);
            refresh_list();
        }
        else if (w == 5)
            sc_tick(); /* the glide kills its own timer when it ends */
        else if (w == RS_TIMER)
            rs_tick(); /* render.h: the next slice of a chat switch */
        else if (w == LF_TIMER)
            load_fail_when_idle(); /* conv_ui.h */
        else if (w == 9)
            ev_tick(); /* --run test mode */
        else if (w == SRV_TIMER)
        { /* the server could not be reached: ask again (srv_result schedules the next try) */
            KillTimer(h, SRV_TIMER);
            srv_check();
        }
        else if (w == 6)
        {
            if (!act_tick())
            { /* the work ended: status and sidebar bar are plain again */
                KillTimer(h, 6);
                g_act_timer = 0;
            }
        }
        else if (w == 4)
        {
            if (!lt_tick())
            {
                KillTimer(h, 4);
                g_lt_timer = 0;
            }
        }
        return 0;
    case WM_CLOSE:
        if (G.copilot && !g_cp_exit)
        { /* copilot mode: closing the window keeps LlamaC in the tray (Exit is in the tray menu) */
            ShowWindow(h, SW_HIDE);
            return 0;
        }
        if (busy)
            stop_gen();
        compact_cancel();
        g_save_err[0] = 0;
        save_all();
        cfg_save();
        ms_save();
        if (g_save_err[0] && !g_upd_closing && !EV_RUNNING)
        { /* said while the user can still act (free space, a locked file): No keeps LlamaC open. Not when an update
             restarts LlamaC (the new process waits only 20 s for this one) or in an eval run (never a dialog). */
            char m[700];
            wchar_t *wm;
            int close;
            snprintf(m, sizeof m, "%s\n\nClose LlamaC anyway? What was not saved is lost.", g_save_err);
            wm = w_from(m);
            close = MessageBoxW(owner_wnd(), wm ? wm : L"Some data could not be saved. Close LlamaC anyway?", L"LlamaC", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES;
            free(wm);
            if (!close)
            {
                g_cp_exit = 0; /* copilot mode: the next close goes to the tray again */
                return 0;
            }
        }
        DestroyWindow(h);
        return 0;
    case WM_ENDSESSION:
        if (w)
        {
            save_all();
            cfg_save();
        }
        return 0;
    case WM_MOVE:
        skac_follow();
        break;
    case WM_DESTROY:
        cp_tray(0);
        if (g_cp_hk)
            UnregisterHotKey(h, CP_HK_ID);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE hp, PWSTR cl, int show)
{
    (void)hp;
    (void)cl;
    LoadLibraryW(L"Msftedit.dll");
    upd_startup_args(); /* after an update: wait for the old process, remove llamac.exe.old */
    cfg_defaults(&G);
    init_data_dir();
    g_pred_load = ms_pred_load; /* the reply reserve's recent reply lengths are saved per model (request.h) */
    g_pred_save = ms_pred_save;
    load_all();
    g_pdf_ocr = ocr_pdf_text; /* scanned PDFs (docs.h calls it) */
    prompts_init(); /* saved prompts; the global values of what a prompt can set */
    set_theme();
#ifdef LLAMAC_TOOLTEST
    if (ev_args() < 0) /* --run <prompt.txt> <out.json> [seconds] (evalrun.h) */
        return 2;
    /* developer test mode (not in release builds): llamac.exe --tool <name> <args.json> <out.txt>
       runs one built-in tool with the saved settings, without approval dialogs, and writes its result */
    {
        int argc = 0;
        wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (argc == 5 && !wcscmp(argv[1], L"--tool"))
        {
            size_t n = 0;
            char *name = u_from(argv[2]), *args = (char *)read_file(argv[3], &n), *res;
            G.autoappr = 1;
            G.toolset = 0; /* any tool by name, whatever set the settings name */
            fs_register();
            mem_register();
            date_register();
            guides_register();
            skills_register();
            extra_register();
            agent_register();
            refresh_models_sync(); /* context size, vision, slots: needed before the tool runs */
            if (!strcmp(name, "screenshot"))
            { /* bypasses the approval dialog that the tool always shows */
                J *a = json_parse_strict(args ? args : "{}"); /* strict, like tool_execute: bad JSON must not mean "whole screen" */
                g_vision = 1;
                res = a ? shot_call(a) : xstrdup("Error: invalid JSON arguments");
                j_free(a);
            }
            else if (!strcmp(name, "agents_md"))
            { /* not a tool: what is added to the system message after the system prompt */
                SB t = {0};
                sys_extra_refresh();
                sb_puts(&t, g_env_txt ? g_env_txt : "(no root folder note)");
                sb_puts(&t, "\n\n");
                sb_puts(&t, g_agents_txt ? g_agents_txt : "(no AGENTS.md)");
                res = t.p;
            }
            else
                res = tool_execute(name, args ? args : "{}");
            write_file(argv[4], res, strlen(res));
            return 0;
        }
    }
#endif
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = MainProc;
    wc.hInstance = hi;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = hbrBg;
    wc.lpszClassName = L"LlamaC";
    g_icon = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0);
    g_icon_sm = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    if (!g_icon)
        g_icon = LoadIconW(NULL, IDI_APPLICATION);
    if (!g_icon_sm)
        g_icon_sm = g_icon;
    wc.hIcon = g_icon;
    wc.hIconSm = g_icon_sm;
    RegisterClassExW(&wc);
    HWND w = CreateWindowExW(0, L"LlamaC", L"LlamaC", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 1280, 820, NULL, NULL, hi, NULL);
    if (!w)
        return 1;
    ACCEL ac[] = {
        {FVIRTKEY | FCONTROL | FSHIFT, 'N', IDC_NEW},
        {FVIRTKEY | FCONTROL | FSHIFT, 'D', IDC_DELC},
        {FVIRTKEY | FCONTROL, 'K', IDC_FIND},
        {FVIRTKEY | FCONTROL, 'B', IDC_SIDEBAR},
    };
    hAcc = CreateAcceleratorTableW(ac, 4);
    if (!G.copilot && !g_ev_on)
    { /* copilot mode starts in the tray with the panel (WM_APP_INIT); a --run test stays hidden */
        ShowWindow(w, show);
        UpdateWindow(w);
    }
    MSG msg;
    timeBeginPeriod(1);
    while (GetMessageW(&msg, NULL, 0, 0) > 0)
    {
        if (ak_loop_key(&msg))
            continue; /* Alt+Y / A / N, Alt+1..8, Esc for the approval / question card (askview.h) */
        if (files_view_key(&msg))
            continue;
        if (!TranslateAcceleratorW(w, hAcc, &msg))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    timeEndPeriod(1);
    return (int)msg.wParam;
}

#endif /* LLAMAC_MAIN_WINDOW_H */
