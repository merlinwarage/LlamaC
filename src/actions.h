/* actions.h - Chat actions: send, regenerate, edit, delete, branch */
#ifndef LLAMAC_ACTIONS_H
#define LLAMAC_ACTIONS_H

static void sys_extra_refresh(void); /* skills.h: root folder note + AGENTS.md for the system message, before each request */
/* LlamaC Loop: the full saved notes of the chat being generated (its handoff node's xnotes), for read_note on the tool
   threads; set on the UI thread before each request */
static SRWLOCK g_loop_arch_lk = SRWLOCK_INIT;
static char *g_loop_arch;
static void loop_arch_set(Conv *c)
{
    int *p, n = conv_path(c, &p);
    const char *x = (n > 0 && c->n[p[0]].role == ROLE_SYS && c->n[p[0]].loop) ? c->n[p[0]].xnotes : NULL;
    AcquireSRWLockExclusive(&g_loop_arch_lk);
    if (!x || !*x)
    {
        free(g_loop_arch);
        g_loop_arch = NULL;
    }
    else if (!g_loop_arch || strcmp(g_loop_arch, x))
    {
        free(g_loop_arch);
        g_loop_arch = xstrdup(x);
    }
    ReleaseSRWLockExclusive(&g_loop_arch_lk);
    free(p);
}

/* ---------- working animation (main timer 6) ----------
   While the model works (generating, tools, compression) the status line shows the Thinking header's animation: a
   cycling glyph with a pulsing colour, a highlight sweeping over the text and the seconds since the work began. The
   sidebar row of the chat that works gets a pulsing accent bar (selected or not). The status STATIC is owner-drawn
   (SS_OWNERDRAW): its text is still its window text (set_status / get_text), its colours come from the parent's
   WM_CTLCOLORSTATIC, so it looks as before in the main window and in the copilot panel. */
#define ACT_TICK 90
static int g_act_timer, g_act_frame;
static int g_prog_shown; /* the status shows prompt progress (main_window.h MSG_PROGRESS) */
static DWORD g_act_t0;
static int act_on(void) { return busy || g_compacting; }
/* the colour of the working chat's bar on background bg: green faded in and out, ~1.4 s per cycle (green, not the
   accent, so a working chat is told apart from the selected one; user request 2026-12-12) */
static COLORREF act_pulse(COLORREF bg)
{
    DWORD t = GetTickCount() % 1400, tri = t < 700 ? t : 1400 - t;
    return blend(bg, G.dark ? RGB(74, 222, 128) : RGB(22, 163, 74), (int)(25 + tri * 75 / 700));
}
/* sidebar: background of row i as draw_list_item paints it, and its accent bar */
static COLORREF list_row_bg(int i, int sel) { return row_bg(i, sel, row_marked(i)); }
static void list_bar_rect(const LGeo *g, RECT *bar) { SetRect(bar, g->pill.left + 2, g->pill.top + 9, g->pill.left + 5, g->pill.bottom - 9); }
static int conv_working(const Conv *c) { return busy && c && c == genConv; }
/* repaints only the bars of the working chat's rows (direct paint: no flicker of the whole row) */
static void list_pulse_paint(void)
{
    HDC dc;
    RECT cr;
    if (!busy || !genConv || !IsWindowVisible(hList))
        return;
    GetClientRect(hList, &cr);
    dc = GetDC(hList);
    for (int i = 0; i < nmap; i++)
    {
        RECT r, bar, x;
        LGeo g;
        HBRUSH b;
        if (convs[lmap[i]] != genConv || SendMessageW(hList, LB_GETITEMRECT, (WPARAM)i, (LPARAM)&r) == LB_ERR)
            continue;
        list_geo(i, &r, &g);
        list_bar_rect(&g, &bar);
        if (!IntersectRect(&x, &bar, &cr))
            continue;
        b = CreateSolidBrush(act_pulse(list_row_bg(i, SendMessageW(hList, LB_GETSEL, (WPARAM)i, 0) > 0)));
        FillRect(dc, &bar, b);
        DeleteObject(b);
    }
    ReleaseDC(hList, dc);
}
/* starts the animation when work begins (set_busy(1), compression start); the tick stops it */
static void act_kick(void)
{
    if (g_act_timer)
        return;
    g_act_t0 = GetTickCount();
    g_act_frame = 0;
    g_act_timer = (int)SetTimer(hMain, 6, ACT_TICK, NULL);
    InvalidateRect(hStatus, NULL, FALSE);
}
/* timer 6: 0 = stopped (the timer is killed by the caller) */
static int act_tick(void)
{
    if (!act_on())
    {
        tanim_tick(g_act_frame);              /* the call lines show how their calls ended */
        InvalidateRect(hStatus, NULL, FALSE); /* plain text again */
        InvalidateRect(hList, NULL, FALSE);   /* the bar back to normal */
        return 0;
    }
    g_act_frame++;
    InvalidateRect(hStatus, NULL, FALSE);
    list_pulse_paint();
    tanim_tick(g_act_frame);
    return 1;
}
/* WM_DRAWITEM of the status line */
static void draw_status(const DRAWITEMSTRUCT *d)
{
    static const wchar_t frames[] = L"\x2722\x2733\x2736\x273B\x273D\x273B\x2736\x2733"; /* as the Thinking header */
    static HFONT gfont;
    RECT rc = d->rcItem, r;
    int W = rc.right - rc.left, H = rc.bottom - rc.top, n;
    HDC dc;
    HBITMAP bm, ob;
    HBRUSH br;
    HFONT f = (HFONT)SendMessageW(d->hwndItem, WM_GETFONT, 0, 0), of;
    COLORREF fg;
    wchar_t t[600];
    if (W <= 0 || H <= 0)
        return;
    dc = CreateCompatibleDC(d->hDC);
    bm = CreateCompatibleBitmap(d->hDC, W, H);
    ob = (HBITMAP)SelectObject(dc, bm);
    br = (HBRUSH)SendMessageW(GetParent(d->hwndItem), WM_CTLCOLORSTATIC, (WPARAM)dc, (LPARAM)d->hwndItem);
    fg = GetTextColor(dc);
    SetRect(&r, 0, 0, W, H);
    FillRect(dc, &r, br ? br : hbrBg);
    SetBkMode(dc, TRANSPARENT);
    of = (HFONT)SelectObject(dc, f ? f : hFont);
    n = GetWindowTextW(d->hwndItem, t, 600 - 8);
    if (!act_on())
    {
        SetTextColor(dc, fg);
        DrawTextW(dc, t, n, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    else
    {
        int fr = g_act_frame, nfr = (int)(sizeof frames / sizeof frames[0]) - 1, tri = fr % 16 < 8 ? fr % 16 : 16 - fr % 16;
        int x = 0, sweep, cyc, fit = 0, ext[600];
        DWORD secs = (GetTickCount() - g_act_t0) / 1000;
        wchar_t tm[32];
        SIZE sz, tz;
        TEXTMETRICW tmx;
        if (!gfont)
        {
            LOGFONTW lf;
            GetObjectW(f ? f : hFont, sizeof lf, &lf);
            lf.lfWeight = FW_BOLD;
            wcscpy(lf.lfFaceName, L"Segoe UI Symbol");
            gfont = CreateFontIndirectW(&lf);
        }
        SelectObject(dc, gfont);
        SetTextColor(dc, blend(fg, cAccent, 40 + tri * 60 / 8));
        GetTextExtentPoint32W(dc, &frames[fr % nfr], 1, &sz);
        DrawTextW(dc, &frames[fr % nfr], 1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        x = sz.cx + 6;
        SelectObject(dc, f ? f : hFont);
        GetTextMetricsW(dc, &tmx);
        if (secs >= 60)
            _snwprintf(tm, 32, L"   %lum %02lus", (unsigned long)(secs / 60), (unsigned long)(secs % 60));
        else
            _snwprintf(tm, 32, L"   %lus", (unsigned long)secs);
        tm[31] = 0;
        GetTextExtentPoint32W(dc, tm, (int)wcslen(tm), &tz);
        /* the text: as much as fits before the time, "..." when cut */
        GetTextExtentExPointW(dc, t, n, W - x - tz.cx, &fit, ext, &sz);
        if (fit < n)
        {
            int ew;
            SIZE es;
            GetTextExtentPoint32W(dc, L"\x2026", 1, &es);
            ew = W - x - tz.cx - es.cx;
            fit = 0;
            GetTextExtentExPointW(dc, t, n, ew > 0 ? ew : 0, &fit, ext, &sz);
            t[fit] = 0x2026;
            n = fit + 1;
            ext[fit] = (fit ? ext[fit - 1] : 0) + es.cx;
        }
        /* each character in its colour: a highlight moves over the text, with a pause between sweeps */
        cyc = n + 14;
        sweep = (fr * 2) % cyc - 3;
        for (int i = 0; i < n; i++)
        {
            int dd = i > sweep ? i - sweep : sweep - i, pct = dd >= 4 ? 0 : 100 - dd * 30, cx = x + (i ? ext[i - 1] : 0);
            int u = (IS_HIGH_SURROGATE(t[i]) && i + 1 < n) ? 2 : 1; /* a surrogate pair is one character */
            SetTextColor(dc, pct ? blend(fg, cFg, pct) : fg);
            ExtTextOutW(dc, cx, (H - tmx.tmHeight) / 2, 0, NULL, &t[i], (UINT)u, NULL);
            i += u - 1;
        }
        SetTextColor(dc, fg);
        ExtTextOutW(dc, x + (n ? ext[n - 1] : 0), (H - tmx.tmHeight) / 2, 0, NULL, tm, (int)wcslen(tm), NULL);
    }
    SelectObject(dc, of);
    BitBlt(d->hDC, rc.left, rc.top, W, H, dc, 0, 0, SRCCOPY);
    SelectObject(dc, ob);
    DeleteObject(bm);
    DeleteDC(dc);
}

/* ---------- chat actions ---------- */
/* one run = from the user's send to the end of its last reply, tool round or Loop session (main_window.h run_ended) */
static ULONGLONG g_run_t0, g_run_t1; /* it began / the app was last idle (GetTickCount64) */
static void set_busy(int b)
{
    ULONGLONG now = GetTickCount64();
    if (b && !busy && (!g_run_t0 || now - g_run_t1 > 1000)) /* idle for a moment within a run (a queued message): the same run */
        g_run_t0 = now;
    else if (!b)
        g_run_t1 = now;
    busy = b;
    send_btn_kick(); /* Send / Stop / Queue */
    InvalidateRect(B(IDC_SEND), NULL, FALSE);
    if (b)
    {
        SendMessageW(hChat, EM_HIDESELECTION, TRUE, 0); /* a search hit may be shown (render.h chat_find_jump) */
        act_kick();
    }
    else
    {
        prompt_sync(0); /* the shown chat may have changed while the reply was worked on */
        static const wchar_t *const prog[] = {L"Generating", L"Thinking...", L"Reading the prompt", L"Running tool"};
        wchar_t t[64];
        InvalidateRect(hList, NULL, FALSE); /* the working chat's bar back to normal at once */
        GetWindowTextW(hStatus, t, 64);
        for (int i = 0; i < 4; i++) /* a progress text left over (stats off: no speed line replaces it); errors stay */
            if (!wcsncmp(t, prog[i], wcslen(prog[i])))
            {
                SetWindowTextW(hStatus, g_stop ? L"Stopped" : L"Done");
                break;
            }
    }
}
/* The Think button in the input box opens a menu: Off (enable_thinking false, plus reasoning_effort "off" when the
   template takes it: g_effort_off), On (the model's default: nothing sent) or a reasoning effort level (setting
   effort; request.h effort_mode says how it is sent). */
static void think_btn_update(void)
{
    HWND b = B(IDC_THINKBTN);
    int em = effort_mode(&G);
    wchar_t t[24];
    char tip[400];
    if (!b)
        return;
    if (G.nothink)
        wcscpy(t, L"\x273B\toff");
    else if (em > 0)
        _snwprintf(t, 24, L"\x273B\t%hs", !strcmp(G.effort, "medium") ? "med" : G.effort); /* glyph with a level badge */
    else
        wcscpy(t, L"\x273B\ton");
    t[23] = 0;
    SetWindowTextW(b, t);
    if (G.nothink && cfg_compat(&G)) /* never claim a switch that is not sent (request.h: chat_template_kwargs is llama-server only) */
        snprintf(tip, sizeof tip, "Thinking OFF is not sent to this provider: its OpenAI-style API has no standard off switch, so the model thinks as it is set up. Choose On or a low effort level. Click to choose.");
    else if (G.nothink)
        snprintf(tip, sizeof tip, "Thinking is OFF: requests send enable_thinking = false%s. Click to choose.", g_effort_off ? " and reasoning_effort = off" : "");
    else if (em == 1 || em == 3)
        snprintf(tip, sizeof tip, "Reasoning effort: %s (sent as reasoning_effort). Click to choose.", G.effort);
    else if (em == 2)
        snprintf(tip, sizeof tip, "Reasoning effort: %s. This model's template has no effort levels, so thinking is limited to %d tokens (reasoning_budget_tokens). Click to choose.",
                 G.effort, effort_budget(G.effort));
    else if (em == -1)
        snprintf(tip, sizeof tip, "Thinking is ON (the model's default). The chosen effort \"%s\" is not offered by this model, so it is not sent. Click to choose.", G.effort);
    else
        snprintf(tip, sizeof tip, "Thinking is ON (the model's default effort). Click to choose a reasoning effort or turn thinking off.");
    main_tip(b, tip);
    InvalidateRect(b, NULL, FALSE);
}
static void act_think(void)
{
    HWND b = B(IDC_THINKBTN);
    HMENU m = CreatePopupMenu();
    RECT br;
    char lv[8][16], st[300];
    int n = 0, cmd, em = effort_mode(&G), compat = cfg_compat(&G), budget = !prov_effort_field(G.provider) && !g_effort_caps;
    const char *list = effort_levels(&G);
    for (const char *p = list + 1; *p && n < 8;)
    { /* "|low|high|xhigh|" -> lv[] */
        const char *e = strchr(p, '|');
        if (!e)
            break;
        snprintf(lv[n++], sizeof lv[0], "%.*s", (int)(e - p), p);
        p = e + 1;
    }
    AppendMenuW(m, MF_STRING | (G.nothink ? MF_CHECKED : 0) | (compat ? MF_GRAYED : 0), 1,
                compat ? L"Off - not available for this provider (no standard switch)" : L"Off - no thinking");
    AppendMenuW(m, MF_STRING | (!G.nothink && em <= 0 ? MF_CHECKED : 0), 2, L"On - the model's default effort");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    for (int i = 0; i < n; i++)
    {
        wchar_t w[120];
        char lbl[120];
        int on = !G.nothink && !strcmp(G.effort, lv[i]) && em != -1;
        if (budget)
            snprintf(lbl, sizeof lbl, "Effort: %s  (thinking budget %d tokens)", lv[i], effort_budget(lv[i]));
        else
            snprintf(lbl, sizeof lbl, "Effort: %s", lv[i]);
        MultiByteToWideChar(CP_UTF8, 0, lbl, -1, w, 120);
        AppendMenuW(m, MF_STRING | (on ? MF_CHECKED : 0) | (budget && G.rbud[0] ? MF_GRAYED : 0), 10 + i, w);
    }
    if (budget && G.rbud[0])
        AppendMenuW(m, MF_STRING | MF_GRAYED, 0, L"(Settings > Think budget is set: it limits thinking instead)");
    else if (budget)
        AppendMenuW(m, MF_STRING | MF_GRAYED, 0, L"(this model's template has no effort levels: a thinking budget is used)");
    GetWindowRect(b, &br);
    cmd = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, br.left, br.top - 2, 0, owner_wnd(), NULL);
    DestroyMenu(m);
    if (!cmd)
        return;
    if (cmd == 1)
    {
        G.nothink = 1;
        snprintf(st, sizeof st, "Thinking off: the next request sends enable_thinking = false%s.", g_effort_off ? " and reasoning_effort = off" : "");
    }
    else if (cmd == 2)
    {
        G.nothink = 0;
        G.effort[0] = 0;
        snprintf(st, sizeof st, "Thinking on with the model's default effort: nothing about thinking is sent.");
    }
    else if (cmd >= 10 && cmd < 10 + n)
    {
        G.nothink = 0;
        snprintf(G.effort, sizeof G.effort, "%s", lv[cmd - 10]);
        if (budget)
            snprintf(st, sizeof st, "Reasoning effort %s: the next request limits thinking to %d tokens (reasoning_budget_tokens).", G.effort, effort_budget(G.effort));
        else
            snprintf(st, sizeof st, "Reasoning effort %s: the next request sends reasoning_effort = %s.", G.effort, G.effort);
    }
    else
        return;
    cfg_save();
    think_btn_update();
    set_status(st);
}
static int g_toolround; /* tool rounds used for the current user message */
/* A generation requested while compression runs waits for it, so the request is built from the
   compressed conversation instead of the full one that is about to overflow. */
static int g_wait_gen, g_wait_parent, g_wait_cont;
static char *g_wait_prefill;
static Conv *g_wait_conv;
static int compact_maybe(Conv *c, int est, int threshold, int early); /* compact.h */
static void compact_cancel(void);
static int g_compact_early;
static volatile LONG g_ccancel;
/* LlamaC Loop (loop_ui.h): phase 1 = the running generation writes the handoff notes of g_loop_conv (asked after
   node g_loop_parent); g_loop_fail_conv = the loop gave up on that chat (compression takes over); nudges = "continue"
   messages in a row without a tool call; err = the running generation ended with an error */
static int g_loop_phase, g_loop_parent, g_loop_nudges, g_loop_err;
static Conv *g_loop_conv, *g_loop_fail_conv;
static int g_loop_fail_left; /* tool rounds until the loop tries g_loop_fail_conv again; -1 = not again (limit) */
/* read gate for the tool round about to run (set on the UI thread before tool_run_start, read by tool threads) */
static volatile LONG g_loop_noread;
static int g_loop_unsaved_kb, g_loop_gate_kb;
static int loop_gen_hook(int parent, int lim, int est); /* loop_ui.h */
static int loop_on(void) { return G.loop && G.tools_on && G.toolset != 2; }
static int loop_owns(Conv *c) { return loop_on() && c && c != g_loop_fail_conv; }
static int loop_trigger(int lim) { return (int)((long long)lim * G.loop_pct / 100); }
static size_t g_job_chars;  /* request size of the running generation (token calibration) */
static char g_slot_conv[40]; /* chat whose KV cache is in server slot 0 (KV cache per chat) */
/* chats whose KV cache was saved on the server (data\kvslots.txt, one id per line): only these are restored */
static SB g_kv_ids;
static int g_kv_loaded;
/* The KV slot folder (G.kvdir, the server's --slot-save-path when it runs on this PC; relative = exe folder).
   With it, a restore is only asked for when the file exists, deleting a chat deletes its file, and old files are
   removed above G.kvmax GB. Only files named llamac-*.bin are ever deleted. 0 = no folder set / not found. */
static int kv_dir(wchar_t *out)
{
    wchar_t *w, base[MAX_PATH], tmp[MAX_PATH * 2];
    if (!G.kvdir[0])
        return 0;
    w = w_from(G.kvdir);
    if (PathIsRelativeW(w))
    {
        GetModuleFileNameW(NULL, base, MAX_PATH);
        {
            wchar_t *s = wcsrchr(base, L'\\');
            if (s)
                *s = 0;
        }
        _snwprintf(tmp, MAX_PATH * 2, L"%ls\\%ls", base, w);
    }
    else
        _snwprintf(tmp, MAX_PATH * 2, L"%ls", w);
    tmp[MAX_PATH * 2 - 1] = 0;
    free(w);
    if (!GetFullPathNameW(tmp, MAX_PATH, out, NULL))
        return 0;
    {
        DWORD a = GetFileAttributesW(out);
        return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
    }
}
/* the file the worker's slot_action() names for this chat (same character mapping) */
static int kv_file(const char *id, wchar_t *out)
{
    wchar_t dir[MAX_PATH];
    char name[120];
    size_t k = 0;
    if (!kv_dir(dir))
        return 0;
    k = (size_t)snprintf(name, sizeof name, "llamac-");
    for (const char *p = id; *p && k < 100; p++)
        name[k++] = (isalnum((unsigned char)*p) || *p == '-') ? *p : '_';
    snprintf(name + k, sizeof name - k, ".bin");
    {
        wchar_t *wn = w_from(name);
        _snwprintf(out, MAX_PATH, L"%ls\\%ls", dir, wn);
        out[MAX_PATH - 1] = 0;
        free(wn);
    }
    return 1;
}
static void kv_forget(const char *id);
/* keep the llamac-*.bin files under G.kvmax GB: oldest first, never the one just saved */
static void kv_prune(const char *keep_id)
{
    wchar_t dir[MAX_PATH], pat[MAX_PATH], keep[MAX_PATH] = L"", keep2[MAX_PATH] = L"";
    WIN32_FIND_DATAW fd;
    HANDLE h;
    struct
    {
        wchar_t name[MAX_PATH];
        unsigned long long size, time;
    } *f = NULL;
    int n = 0, cap = 0, removed = 0;
    unsigned long long total = 0, limit = (unsigned long long)G.kvmax << 30;
    if (!G.kvmax || !kv_dir(dir))
        return;
    if (keep_id)
        kv_file(keep_id, keep);
    if (g_slot_conv[0]) /* the chat going into the slot: the worker may be restoring its file right now */
        kv_file(g_slot_conv, keep2);
    _snwprintf(pat, MAX_PATH, L"%ls\\llamac-*.bin", dir);
    pat[MAX_PATH - 1] = 0;
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do
    {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            continue;
        if (n == cap)
        {
            cap = cap ? cap * 2 : 16;
            f = realloc(f, (size_t)cap * sizeof *f);
        }
        _snwprintf(f[n].name, MAX_PATH, L"%ls\\%ls", dir, fd.cFileName);
        f[n].name[MAX_PATH - 1] = 0;
        f[n].size = ((unsigned long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        f[n].time = ((unsigned long long)fd.ftLastWriteTime.dwHighDateTime << 32) | fd.ftLastWriteTime.dwLowDateTime;
        total += f[n].size;
        n++;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    while (total > limit)
    {
        int old = -1;
        for (int i = 0; i < n; i++)
            if (f[i].size && _wcsicmp(f[i].name, keep) && _wcsicmp(f[i].name, keep2) && (old < 0 || f[i].time < f[old].time))
                old = i;
        if (old < 0)
            break;
        if (DeleteFileW(f[old].name))
        { /* the chat id is the file name between "llamac-" and ".bin" */
            wchar_t *b = wcsrchr(f[old].name, L'\\'), *dot = wcsrchr(f[old].name, L'.');
            if (b && dot && dot > b + 8)
            {
                char *u;
                *dot = 0;
                u = u_from(b + 8);
                kv_forget(u);
                free(u);
            }
            removed++;
        }
        total -= f[old].size;
        f[old].size = 0;
    }
    free(f);
    if (removed)
    {
        char st[160];
        snprintf(st, sizeof st, "KV slot folder: removed %d old saved cache(s) to stay under %d GB", removed, G.kvmax);
        set_status(st);
    }
}
/* is the chat in data\kvslots.txt? */
static int kv_listed(const char *id)
{
    size_t L = strlen(id);
    if (!g_kv_loaded)
    {
        wchar_t p[MAX_PATH];
        size_t n;
        char *b;
        g_kv_loaded = 1;
        data_path(L"kvslots.txt", p);
        b = (char *)read_file(p, &n);
        if (b)
        {
            sb_putc(&g_kv_ids, '\n');
            sb_add(&g_kv_ids, b, n);
            free(b);
        }
    }
    for (const char *q = sbs(&g_kv_ids); (q = strstr(q, id)) != NULL; q += L)
        if ((q == g_kv_ids.p || q[-1] == '\n') && (q[L] == '\n' || q[L] == '\r' || !q[L]))
            return 1;
    return 0;
}
/* can this chat's KV cache be restored? With the slot folder visible the file itself decides, else the list */
static int kv_known(const char *id)
{
    wchar_t f[MAX_PATH];
    if (kv_file(id, f))
        return GetFileAttributesW(f) != INVALID_FILE_ATTRIBUTES;
    return kv_listed(id);
}
static void kv_save_list(void)
{
    wchar_t p[MAX_PATH];
    const char *s = sbs(&g_kv_ids);
    while (*s == '\n')
        s++;
    data_path(L"kvslots.txt", p);
    write_atomic(p, s, strlen(s));
}
static void kv_mark(const char *id)
{
    kv_prune(id);
    if (!*id || kv_listed(id))
        return;
    if (g_kv_ids.n && g_kv_ids.p[g_kv_ids.n - 1] != '\n')
        sb_putc(&g_kv_ids, '\n');
    sb_puts(&g_kv_ids, id);
    sb_putc(&g_kv_ids, '\n');
    kv_save_list();
}
static void kv_forget(const char *id)
{
    SB o = {0};
    const char *s;
    if (!kv_listed(id))
        return;
    s = sbs(&g_kv_ids);
    for (;;)
    {
        const char *e = strchr(s, '\n');
        size_t L = e ? (size_t)(e - s) : strlen(s);
        if (L && !(L == strlen(id) && !strncmp(s, id, L)))
        {
            sb_add(&o, s, L);
            sb_putc(&o, '\n');
        }
        if (!e)
            break;
        s = e + 1;
    }
    free(g_kv_ids.p);
    g_kv_ids = o;
    kv_save_list();
}
/* messages sent while the model is busy wait here: each joins the task after a tool round, or is sent when the reply is
   complete (queue_flush: one at a time) */
typedef struct
{
    char *text;
    Att att[16];
    int natt;
    Conv *cv; /* the chat it was written in */
} QItem;
#define QMAX 8
static QItem g_q[QMAX]; /* oldest first */
static int g_qn;
static void queue_changed(void); /* queueview.h: the card above the composer */
/* the first queued message of chat c (NULL: of any chat), -1 = none */
static int queue_for(const Conv *c)
{
    for (int i = 0; i < g_qn; i++)
        if (!c || g_q[i].cv == c)
            return i;
    return -1;
}
/* LlamaC Loop: the task goes on in another session, so do the messages queued for it */
static void queue_move(const Conv *from, Conv *to)
{
    for (int i = 0; i < g_qn; i++)
        if (g_q[i].cv == from)
            g_q[i].cv = to;
}
/* The last measured generation: its timings (g_last_prompt_n + g_last_pred_n) cover the path up to and
   including g_meas_node. Invalidated after a compression, which changes the prompt. */
static Conv *g_meas_conv;
static int g_meas_node = -1;
/* compress once the prompt passes this. Auto leaves room for the reply (reasoning models need thousands
   of tokens): max(15%, 4096 tokens, the recent replies of this model), at most half the context. */
static int ctx_trigger(int lim)
{
    int pct = G.compact_pct;
    if (pct > 0)
    {
        if (pct < 30)
            pct = 30;
        if (pct > 95)
            pct = 95;
        return (int)((long long)lim * pct / 100);
    }
    int r = lim * 15 / 100;
    if (r < 4096)
        r = 4096;
    if (pred_reserve(G.model, lim) > r)
        r = pred_reserve(G.model, lim); /* a reply as long as the recent ones must fit after the prompt */
    if (r > lim / 2)
        r = lim / 2;
    return lim - r;
}
static int g_est_rough; /* est_tokens: 1 = its last answer was a character estimate, not a measurement */
/* characters of what a request for c's path sends (messages, attachments, system prompt) / chars per token: the
   OpenAI-compatible fallback when the API reported no usage for this path. Leaves out the tools array and the
   system additions (root folder note, AGENTS.md, memory digest), so it reads a little low. */
static int est_rough(Conv *c)
{
    int *p, n = conv_path(c, &p);
    size_t ch = strlen(G.sys);
    for (int i = 0; i < n; i++)
    {
        Node *m = &c->n[p[i]];
        if (m->role == ROLE_SYS && i == 0)
            ch += strlen(m->content) + (m->reasoning ? strlen(m->reasoning) : 0); /* summary / Loop note + its prompt */
        else
            ch += strlen(m->content);
        if (m->tcalls)
            ch += strlen(m->tcalls);
        for (int a = 0; a < m->na; a++)
            ch += m->att[a].kind == ATT_TEXT ? strlen(m->att[a].data) : 3000;
    }
    free(p);
    g_est_rough = 1;
    return (int)(ch / g_cpt);
}
/* tokens the next request will use: measured part + ~3 chars/token for what was added since
   (tool results, a new user message). -1 = no usable measurement for this path (OpenAI-compatible APIs: the
   character estimate instead, so compression still has a number when the API sends no usage).
   Regenerate: the measured reply is not on the path, but the message it answered is - its prompt count still holds
   (without the reply), so a reply that ran out of context is checked before it is sent again. */
static int est_tokens(Conv *c)
{
    int *p, n, at = -1, pred = g_last_pred_n;
    size_t ch = 0;
    g_est_rough = 0;
    if (c != g_meas_conv || g_meas_node < 0 || g_meas_node >= c->cnt || g_last_prompt_n <= 0)
        return c && cfg_compat(&G) ? est_rough(c) : -1;
    n = conv_path(c, &p);
    for (int i = 0; i < n; i++)
        if (p[i] == g_meas_node)
            at = i;
    if (at < 0)
        for (int i = 0; i < n; i++)
            if (p[i] == c->n[g_meas_node].parent)
            {
                at = i;
                pred = 0; /* the reply measured with it is not sent */
            }
    for (int i = at < 0 ? n : at + 1; i < n; i++)
    {
        Node *m = &c->n[p[i]];
        ch += strlen(m->content);
        if (m->tcalls)
            ch += strlen(m->tcalls);
        for (int a = 0; a < m->na; a++)
            ch += m->att[a].kind == ATT_TEXT ? strlen(m->att[a].data) : 3000; /* image/audio: rough */
    }
    free(p);
    if (at < 0)
        return cfg_compat(&G) ? est_rough(c) : -1;
    return g_last_prompt_n + pred + (int)(ch / g_cpt);
}
/* the context size compression and fitting work with: the Context limit setting, else the server's n_ctx; an
   OpenAI-compatible API reports none, so API_CTX_DEFAULT (compresses at ~400k) or the smaller size its "too long"
   error taught for this model (modelstats.h ms_ctx_learn) */
static int ctx_lim(void)
{
    int learned = 0;
    if (G.ctx_limit <= 0 && cfg_compat(&G) && !(G.provider == PROV_OLLAMA && g_nctx > 0))
        learned = ms_ctxlim(); /* looked up only when the rule uses it (ctx_lim runs on every gauge paint) */
    return prov_ctx_lim(G.provider, G.ctx_limit, g_nctx, learned);
}
/* an OpenAI-compatible API refused the prompt as too long (MSG_ERROR): MSG_DONE compresses and sends once
   more (g_ovf_retry: only once per send; a second refusal is shown as the error) */
static int g_ovf_pending, g_ovf_retry, g_ovf_lim;

/* ---------- silent drops ----------
   Some servers fit a too-long chat into their context by leaving out older messages WITHOUT an error (measured with
   Ollama 0.40.6: the prompt stayed at 6575 tokens while each message added ~1.6k). The reply then misses earlier
   context and compression never starts, because the reported size looks fine. Two signs, OpenAI-style servers only
   (llama-server answers a too-long prompt with an error):
   (A) the same chat's request grew by >= 2000 characters (>= 300 tokens by chars per token), but the reported
       prompt grew by less than 40% of that;
   (B) the model's characters per token are calibrated (>= 3 replies) and the server read < 75% of the tokens the
       request should have (and >= 1000 fewer).
   Then: no calibration from this reply, the smaller size is learned for the model (ms_ctx_learn, a guess: only
   lowers), the measurement becomes the estimated real size (so the post-reply check compresses), Ollama re-reads
   its context size, and the status says so. */
static char g_sd_id[40];  /* chat of the last measured request */
static int g_sd_pn;       /* its reported prompt tokens */
static size_t g_sd_chars; /* its request characters */
static int g_sd_expect;   /* drop_check: the tokens the request should have had */
static char g_sd_note[400];
static int drop_check(Conv *c)
{
    int pn = g_last_prompt_n, hit = 0, same;
    size_t ch = g_job_chars; /* 0 with images / audio: not comparable */
    if (!cfg_compat(&G) || !c || pn <= 0 || !ch)
        return 0;
    same = !strcmp(g_sd_id, c->id);
    g_sd_expect = (int)(ch / g_cpt);
    if (same && ch >= g_sd_chars + 2000)
    { /* the request grew: the reported prompt must grow with it. A new message gets in while older ones are left out,
         so the count still rises a little (measured: +40 tokens for a ~1650-token message); 40% leaves room for an
         uncalibrated chars-per-token value that is off by 2x */
        int grow = (int)((ch - g_sd_chars) / g_cpt);
        if (grow >= 300 && pn - g_sd_pn < grow * 2 / 5)
            hit = 1;
    }
    if (!hit && ms_ncal() >= 3 && pn < g_sd_expect * 3 / 4 && g_sd_expect - pn >= 1000)
        hit = 2;
    snprintf(g_sd_id, sizeof g_sd_id, "%s", c->id);
    g_sd_pn = pn;
    g_sd_chars = ch;
    return hit;
}
static void drop_apply(int how)
{
    int read = g_last_prompt_n, lim = read + g_last_pred_n;
    (void)how;
    ms_ctx_learn(lim, 0);
    if (g_sd_expect > read)
        g_last_prompt_n = g_sd_expect; /* the real size: est_tokens, the gauge and the post-reply check use it */
    g_sd_pn = g_last_prompt_n;    /* the next request is compared with the real size, not the cut one */
    if (cfg_ollama(&G))
    {
        g_nctx = 0; /* its size was wrong or unknown: read again (the next send loads the model if needed) */
        srv_check();
    }
    snprintf(g_sd_note, sizeof g_sd_note,
             "The server seems to have left out older messages: it read %d tokens of a ~%d-token chat, so this reply may "
             "have missed earlier context. LlamaC now works with ~%d tokens for this model and compresses earlier "
             "(Settings > Context limit sets the size exactly).",
             read, g_sd_expect, ctx_lim());
}
/* prefill: the answer starts with this text and the model continues it (llama-server assistant prefill) */
/* "a sub-agent used the chat's only slot" (research.h g_ag_shared) is about the chat it ran in: another chat's
   request would be reported for a cache miss that is not the sub-agent's. Called before every request of a chat and
   before a "/agent" call (main_window.h agent_cmd_start), which runs before that chat's next request. */
static void ag_shared_owner(const Conv *c)
{
    static char owner[40];
    if (strcmp(owner, c->id))
    {
        g_ag_shared = 0;
        snprintf(owner, sizeof owner, "%s", c->id);
    }
}
static int g_send_literal; /* the next do_send takes a leading '/' as text: no skill, no /agent (selact.h) */
static char g_send_note[200]; /* added to the next "Generating..." status (kb_ui.h: the search by meaning) */
static void start_gen_px(int parent, int cont, const char *prefill)
{
    int lim = ctx_lim(), est;
    if (!cont)
        g_follow = 1; /* a new message (send, regenerate, edit): show it and follow the reply */
    prompt_sync(0); /* the chat's prompt, tool set and sampling (not between tool rounds: busy) */
    cur->leaf = parent;
    est = est_tokens(cur);
    g_loop_err = 0;
    if (loop_gen_hook(parent, lim, est))
        return; /* LlamaC Loop: handoff to a new session instead (or the loop stopped) */
    if (g_compacting && g_compact_early && !g_ccancel && (lim <= 0 || est < 0 || est <= ctx_trigger(lim)))
        compact_cancel(); /* an early summary is not needed yet: the user's message goes first */
    if (!g_compacting && G.autocompact && lim > 0 && est > ctx_trigger(lim) && !g_loop_phase &&
        !(loop_owns(cur) && est <= loop_trigger(lim))) /* the loop hands off first; compression is its fallback */
        /* a big tool result or attachment can push the next prompt over the limit before any generation
           reports its usage, so check the estimate before sending */
        compact_maybe(cur, est, ctx_trigger(lim), 0); /* tier 1, then a summary if still needed */
    if (g_compacting && !g_ccancel)
    {
        g_wait_gen = 1;
        g_wait_conv = cur;
        g_wait_parent = parent;
        g_wait_cont = cont;
        free(g_wait_prefill);
        g_wait_prefill = prefill ? xstrdup(prefill) : NULL;
        cur->leaf = parent;
        set_busy(1); /* Stop cancels the wait and the compression (do_send) */
        render_all();
        set_status("Waiting for context compression to finish (Stop cancels) ...");
        return;
    }
    g_last_prompt_n = g_last_pred_n = 0; /* only this generation's timings may trigger compression */
    g_last_cache_n = -1;
    if (!cont)
        g_toolround = 0;
    int a = node_add(cur, parent, ROLE_ASSIST);
    if (prefill)
        setstr(&cur->n[a].content, prefill);
    if (G.model[0])
        setstr(&cur->n[a].model, G.model); /* shown in the message header, saved with the chat */
    cur->dirty = 1;
    g_meas_conv = cur;
    g_meas_node = a;
    cur->leaf = a;
    Job *j = (Job *)calloc(1, sizeof *j);
    g_req_lim = lim;
    g_cpt = ms_cpt();
    sys_extra_refresh();
    loop_arch_set(cur);
    g_req_notools = g_loop_phase == 1; /* LlamaC Loop handoff notes: tool_choice "none" */
    j->body = build_request(cur, &G);
    g_req_notools = 0;
    int masked = 0;
    {
        char *safe = priv_out(G.url, j->body, &masked); /* privacy_ui.h: the stored chat is not changed */
        if (safe)
        {
            free(j->body);
            j->body = safe;
        }
    }
    /* a request with images / audio is not used for calibration: their tokens are in prompt_n but their base64 is
       not in the character count (measured: one 1280x800 image moved 2.48 to 1.80 chars per token) */
    g_job_chars = g_req_media ? 0 : g_req_chars;
    j->base_off = prefill ? (int)strlen(prefill) : 0;
    gl[0] = strlen(cur->n[a].content); /* streamed text is appended after the prefill */
    gc[0] = gl[0] + 1;
    j->compat = cfg_compat(&G);
    j->cpt = g_cpt; /* the worker's speed estimate when an API sends no usage */
    ag_shared_owner(cur);
    if (G.kvslot && !j->compat && strcmp(g_slot_conv, cur->id))
    { /* slot 0 holds another chat's cache: save it under that chat, load this chat's if it was ever saved */
        snprintf(j->save_id, sizeof j->save_id, "%s", g_slot_conv);
        if (kv_known(cur->id))
            snprintf(j->restore_id, sizeof j->restore_id, "%s", cur->id);
        snprintf(g_slot_conv, sizeof g_slot_conv, "%s", cur->id);
    }
    if (g_req_fit_elided || g_req_fit_clipped || g_req_fit_dropped)
    {
        char st[200];
        snprintf(st, sizeof st, "Fitted into the context: %d old tool result(s) shortened, %d clipped, %d message(s) left out",
                 g_req_fit_elided, g_req_fit_clipped, g_req_fit_dropped);
        set_status(st);
    }
    strncpy(j->url, G.url, 255);
    strncpy(j->key, G.key, 255);
    genConv = cur;
    genNode = a;
    genPhase = 0;
    g_gen_live = 1;
    g_req_t0 = GetTickCount64();
    use_touch();     /* the sidebar's stats: genConv may be another chat now (conv_list.h row_use_cached) */
    lx_sec_start();  /* and its work time counts each second */
    g_think_t0 = 0;
    g_stop = 0;
    gl[1] = 0;
    gc[1] = 1;
    set_busy(1);
    cur->mod = now_ms();
    render_all();
    if (!g_req_fit_elided && !g_req_fit_clipped && !g_req_fit_dropped)
    {
        char st[400], m[80] = "";
        if (masked)
            snprintf(m, sizeof m, " %d private value(s) masked in what was sent.", masked);
        snprintf(st, sizeof st, "%s%s%s%s", cont ? "Generating (after tool results)..." : "Generating...", m,
                 g_send_note[0] ? " " : "", g_send_note);
        set_status(st);
    }
    g_send_note[0] = 0;
    HANDLE h = CreateThread(NULL, 0, worker, j, 0, NULL);
    if (h)
        CloseHandle(h);
    else
    { /* the worker's own failure path: error, then done (removes the empty reply, ends busy) */
        post_msg(MSG_ERROR, "Could not start the request thread (out of memory?)");
        post_msg(MSG_DONE, "");
        free(j->body);
        SecureZeroMemory(j->key, sizeof j->key);
        free(j);
    }
}
static void start_gen_ex(int parent, int cont) { start_gen_px(parent, cont, NULL); }
static void start_gen(int parent) { start_gen_ex(parent, 0); }
static void do_send(void);
static int g_srv_wait, g_send_nocheck; /* described at do_send */
static void queue_drop(int i) /* the slot only: its text and files went elsewhere */
{
    memmove(&g_q[i], &g_q[i + 1], (size_t)(g_qn - i - 1) * sizeof(QItem));
    g_qn--;
}
static void queue_free(int i)
{
    free(g_q[i].text);
    for (int k = 0; k < g_q[i].natt; k++)
    {
        free(g_q[i].att[k].name);
        free(g_q[i].att[k].data);
        free(g_q[i].att[k].mime);
    }
    queue_drop(i);
}
/* Enter (or Send) while the model is busy: keep the message and its attachments until the model can take them */
static void act_queue(void)
{
    char *t, *s, st[160];
    QItem *q;
    if (!busy)
    { /* the reply ended between the key and this message: nothing would ever send it from the queue */
        do_send();
        return;
    }
    if (g_srv_wait)
        return; /* Enter again while the server is checked: the text in the box is already being sent */
    t = get_text(hInput);
    s = t + strspn(t, " \r\n\t");
    if (!*s && !npend)
    {
        free(t);
        return;
    }
    if (g_qn >= QMAX)
    {
        free(t);
        snprintf(st, sizeof st, "%d messages are queued already: this one stays in the box.", QMAX);
        set_status(st);
        return;
    }
    q = &g_q[g_qn++];
    q->text = t;
    memcpy(q->att, pend, sizeof(Att) * (size_t)npend); /* the queue takes over the attachments */
    q->natt = npend;
    q->cv = cur ? cur : genConv;
    npend = 0;
    attach_badge_refresh();
    SetWindowTextW(hInput, L"");
    set_status("Queued. Stop puts queued messages back into the box.");
    queue_changed();
}
/* the message's attachments go (back) into pend; what does not fit (16) is freed, not leaked. Returns how many */
static int queue_att_to_pend(QItem *q)
{
    int lost = 0;
    for (int i = 0; i < q->natt; i++)
        if (npend < 16)
            pend[npend++] = q->att[i];
        else
        {
            free(q->att[i].name);
            free(q->att[i].data);
            free(q->att[i].mime);
            lost++;
        }
    q->natt = 0;
    return lost;
}
/* queued message(s) back into the input box, in front of what was typed there meanwhile; the caret goes to the end */
static void queue_to_box(int from, int n)
{
    char *have = get_text(hInput), st[160];
    SB b = {0};
    int lost = 0;
    wchar_t *w;
    for (int i = 0; i < n; i++)
    {
        const char *t = g_q[from].text;
        if (b.n && *t)
            sb_puts(&b, "\r\n\r\n");
        sb_puts(&b, t);
        lost += queue_att_to_pend(&g_q[from]);
        queue_free(from);
    }
    if (have[strspn(have, " \r\n\t")])
    {
        if (b.n)
            sb_puts(&b, "\r\n\r\n");
        sb_puts(&b, have);
    }
    w = w_from(sbs(&b));
    SetWindowTextW(hInput, w);
    SendMessageW(hInput, EM_SETSEL, wcslen(w), wcslen(w));
    SendMessageW(hInput, EM_SCROLLCARET, 0, 0);
    free(w);
    free(b.p);
    free(have);
    attach_badge_refresh();
    if (lost)
    {
        snprintf(st, sizeof st, "%d file(s) of the queued messages were left out: at most 16 per message.", lost);
        set_status(st);
    }
    queue_changed();
}
/* Stop, or a failed request: everything queued goes back into the box, nothing is sent by itself */
static void queue_restore(void)
{
    if (g_qn)
        queue_to_box(0, g_qn);
}
/* the card's Edit, or Up in an empty box: one message back into the box */
static void queue_take(int i)
{
    if (i < 0 || i >= g_qn)
        return;
    if (npend + g_q[i].natt > 16)
    {
        set_status("Its files do not fit: at most 16 attachments per message. Send or remove the ones waiting first.");
        return;
    }
    queue_to_box(i, 1);
    SetFocus(hInput);
}
static int skill_attach(Node *u, const char *text); /* skills.h: "/name" attaches a skill */
static int agent_cmd_check(const char *text, char *kind, size_t kn, const char **task); /* main_window.h: "/agent" */
static void agent_cmd_start(int u, const char *kind, const char *task);
static const char *agent_cmd_why(const char *kind); /* main_window.h: why "/agent kind" cannot run now, NULL = it can */
static int g_send_plain; /* the next do_send sends the text alone: no reminder, no knowledge passages (selact.h) */
/* node i is in a chat of the "Translate..." action (its first user message starts with SEL_TRANSLATE): the user's
   replies there ("German") go out alone too - matching passages or the Reminder would disturb the translation */
static int sel_translate_chat(const Conv *c, int i)
{
    int first = -1;
    for (; i >= 0 && i < c->cnt && i != c->root; i = c->n[i].parent)
        if (c->n[i].role == ROLE_USER)
            first = i;
    return first >= 0 && c->n[first].content && !strncmp(c->n[first].content, SEL_TRANSLATE, sizeof SEL_TRANSLATE - 1);
}
static int g_send_mid; /* the next do_send joins a running task between tool rounds (main_window.h MSG_TOOLSDONE) */
/* what the last do_send did with the text: SEND_REFUSED = not sent, the text is still in the box and g_send_why says
   why ("/agent" without a task, the agent not available); SEND_AGENT = a "/agent" call started */
enum
{
    SEND_OK,
    SEND_REFUSED,
    SEND_AGENT
};
static int g_send_res;
static char g_send_why[400];
/* a send waits for the server check (http.h srv_check_due): Send shows Stop meanwhile; the text stays in the box until
   the check answers, then do_send runs again (g_send_nocheck) - or, when the server cannot be reached, nothing is
   sent and the text stays there */
static Conv *g_srv_wait_conv; /* g_srv_wait, g_send_nocheck: above, at the queue */
static int kb_attach(Conv *c, int u, const char *text); /* kb_ui.h: matching passages of the knowledge folder */
/* sends the first queued message (of chat c; NULL: of any), in the chat it was written in. Called when the app becomes
   idle and between tool rounds. Returns g_send_res of the send (SEND_OK when nothing was queued) */
static int queue_flush(const Conv *c)
{
    int qi = queue_for(c);
    DWORD ca = 0, cb = 0;
    char *keep;
    wchar_t *w;
    Att mine[16]; /* files attached after queueing belong to the next message, not to the queued one */
    int nmine;
    if (busy || qi < 0 || g_compacting)
        return SEND_OK;
    if (g_q[qi].cv && g_q[qi].cv != cur)
        select_conv(g_q[qi].cv); /* the user looked at another chat meanwhile: it must not get this message */
    SendMessageW(hInput, EM_GETSEL, (WPARAM)&ca, (LPARAM)&cb);
    keep = get_text(hInput); /* whatever was typed meanwhile stays in the box */
    nmine = npend;
    memcpy(mine, pend, sizeof(Att) * (size_t)npend);
    npend = 0;
    w = w_from(g_q[qi].text);
    SetWindowTextW(hInput, w);
    free(w);
    queue_att_to_pend(&g_q[qi]);
    queue_free(qi);
    queue_changed();
    g_send_nocheck = 1; /* the box is put back right after: this send cannot wait (the reply just came anyway) */
    do_send();
    g_send_nocheck = 0;
    if (g_send_res == SEND_REFUSED)
    { /* not sent: the queued message (and its files) stays in the box, with what was typed and attached meanwhile */
        for (int i = 0; i < nmine; i++)
            if (npend < 16)
                pend[npend++] = mine[i];
            else
            {
                free(mine[i].name);
                free(mine[i].data);
                free(mine[i].mime);
            }
        attach_badge_refresh();
        if (*keep)
        {
            char *q = get_text(hInput);
            SB b = {0};
            sb_puts(&b, q);
            sb_puts(&b, "\r\n");
            sb_puts(&b, keep);
            w = w_from(b.p);
            SetWindowTextW(hInput, w);
            free(w);
            free(b.p);
            free(q);
        }
        free(keep);
        return SEND_REFUSED;
    }
    pend_clear(); /* normally empty: do_send copied and cleared them */
    memcpy(pend, mine, sizeof(Att) * (size_t)nmine);
    npend = nmine;
    attach_badge_refresh();
    w = w_from(keep);
    SetWindowTextW(hInput, w);
    SendMessageW(hInput, EM_SETSEL, ca, cb); /* the user may be typing: the caret stays where it was */
    SendMessageW(hInput, EM_SCROLLCARET, 0, 0);
    free(w);
    free(keep);
    return g_send_res;
}
/* the Stop button while something runs */
static void act_stop(void)
{
    if (!busy)
        return;
    if (g_srv_wait)
    { /* while the server is checked: the message was not sent, it is still in the box */
        g_srv_wait = 0;
        set_busy(0);
        set_status("Cancelled: the message is still in the box.");
        return;
    }
    if (g_wait_gen)
    {
        g_wait_gen = 0;
        free(g_wait_prefill);
        g_wait_prefill = NULL;
        compact_cancel();
        set_busy(0);
        set_status("Cancelled (the compression was stopped too)");
        queue_restore();
        return;
    }
    stop_gen(); /* the reply's end puts queued messages back into the box (main_window.h queue_idle) */
}
static void undone_fresh(Conv *c); /* filesview.h: takes files changed again out of the pending undo note */
/* going back before a message that told the model about undone file changes: the next one has to tell it again */
static void undone_again(const Node *m)
{
    if (m->role != ROLE_USER || !m->undone || !*m->undone)
        return;
    undone_add(&cur->undone, m->undone); /* a copy: the old branch keeps its message as it was sent */
    cur->dirty = 1;
}
static void do_send(void)
{
    g_send_res = SEND_OK;
    if (busy)
    {
        act_stop();
        return;
    }
    if (!cur)
        new_chat();
    char *txt = get_text(hInput);
    char *t = txt;
    size_t l;
    while (*t == ' ' || *t == '\r' || *t == '\n' || *t == '\t')
        t++;
    l = strlen(t);
    while (l && (t[l - 1] == ' ' || t[l - 1] == '\r' || t[l - 1] == '\n' || t[l - 1] == '\t'))
        t[--l] = 0;
    if (!*t && !npend)
    {
        free(txt);
        return;
    }
    if (!g_send_mid && !g_send_nocheck && srv_send_due())
    { /* llama-server may have been restarted with another model or context size: read /props first (Ollama: its
         context size, loading the model when it is not known yet) */
        free(txt);
        g_srv_wait = 1;
        g_srv_wait_conv = cur;
        set_busy(1);
        set_status(cfg_ollama(&G) && g_nctx <= 0 ? "Loading the model in Ollama ..." : "Checking the server ...");
        srv_check_send();
        return;
    }
    char akind[16];
    const char *atask = NULL;
    int acmd = g_send_literal ? 0 : agent_cmd_check(t, akind, sizeof akind, &atask); /* "/agent kind task": run the agent call directly */
    if (acmd < 0)
    {
        g_send_res = SEND_REFUSED;
        free(txt);
        return;
    }
    if (acmd)
        g_send_res = SEND_AGENT;
    int u = node_add(cur, cur->leaf, ROLE_USER);
    setstr(&cur->n[u].content, t);
    cur->n[u].mid = g_send_mid;
    for (int i = 0; i < npend; i++)
        att_add(&cur->n[u], pend[i].kind, pend[i].name, pend[i].data, pend[i].mime);
    if (!acmd)
    {
        if (!g_send_literal)
            skill_attach(&cur->n[u], t);
        if (!g_send_plain && !sel_translate_chat(cur, u))
            kb_attach(cur, u, t);
        else
            cur->n[u].remind = xstrdup(""); /* set, so the request does not stamp the Reminder on it */
    }
    if (!g_ev_on && !priv_confirm(cur, u))
    { /* cancelled: the node goes (it is the newest one), the text and the files stay where they were */
        node_drop_last(cur);
        g_send_note[0] = 0; /* a note of the search for this message */
        g_send_res = SEND_REFUSED;
        snprintf(g_send_why, sizeof g_send_why, "Not sent: the message is still in the box.");
        set_status(g_send_why);
        free(txt);
        return;
    }
    undone_fresh(cur);
    if (cur->undone)
    { /* file changes the user undid since the last message: this one tells the model, and keeps saying it */
        free(cur->n[u].undone);
        cur->n[u].undone = cur->undone;
        cur->undone = NULL;
    }
    if (!strcmp(cur->name, "New chat"))
    {
        const char *src = *t ? t : (npend ? pend[0].name : "Chat");
        char title[64];
        size_t n = strlen(src);
        if (n > 50)
        {
            n = 50;
            while (n && ((unsigned char)src[n] & 0xC0) == 0x80)
                n--;
        }
        memcpy(title, src, n);
        title[n] = 0;
        for (char *c = title; *c; c++)
            if (*c == '\n' || *c == '\r')
                *c = ' ';
        setstr(&cur->name, title);
    }
    pend_clear();
    SetWindowTextW(hInput, L"");
    refresh_list();
    if (acmd)
        agent_cmd_start(u, akind, atask); /* atask points into txt */
    else
        start_gen(u);
    free(txt);
}
/* WM_APP_MODELS of the newest check while a send waits for it */
static void srv_wait_end(void)
{
    char st[400];
    g_srv_wait = 0;
    set_busy(0);
    if (cur != g_srv_wait_conv)
    {
        set_status("Not sent: another chat was opened meanwhile. The message is still in the box.");
        return;
    }
    if (!g_srv_ok)
    {
        if (g_srv_retry)
            snprintf(st, sizeof st, "Server not reachable (%.200s) - the message is still in the box. Trying again in %d s.", g_srv_err, g_srv_retry);
        else
            snprintf(st, sizeof st, "Server check failed (%.250s) - the message is still in the box.", g_srv_err);
        set_status(st);
        return;
    }
    g_send_nocheck = 1;
    do_send();
    g_send_nocheck = 0;
    if (g_srv_note[0] && busy)
        set_status(g_srv_note); /* over "Generating...": it stays until the reply's own status replaces it */
}
static void act_regen(void)
{
    if (busy || !cur || cur->leaf == cur->root)
        return;
    Node *l = &cur->n[cur->leaf];
    if (l->role == ROLE_ASSIST)
        start_gen(l->parent);
    else if (l->role == ROLE_USER || l->role == ROLE_TOOL)
        start_gen(cur->leaf);
}
/* a path as shown and as the model's tools name it: relative to the root folder when it is inside */
static const char *root_rel(const char *p)
{
    size_t rl = strlen(G.fsroot);
    if (rl && !_strnicmp(p, G.fsroot, rl) && (p[rl] == '\\' || G.fsroot[rl - 1] == '\\'))
        p += rl + (p[rl] == '\\');
    return p;
}
/* the files of a question before a restore (changed by somebody else first, at most 12) and what that means.
   Returns 1 when some hold (or may hold) changes the model did not make */
static int restore_list(SB *s, const CpFile *f, int n)
{
    static const int order[] = {CP_CHANGED, CP_UNKNOWN, CP_SAME};
    int nc[3] = {0}, shown = 0;
    for (int i = 0; i < n; i++)
        nc[f[i].state]++;
    for (int k = 0; k < 3; k++)
        for (int i = 0; i < n && shown < 12; i++)
        {
            const char *p = root_rel(f[i].path);
            size_t L;
            if (f[i].state != order[k])
                continue;
            L = strlen(p);
            sb_puts(s, "\n  ");
            if (L > 70)
            { /* its end says more */
                p += L - 67;
                while (((unsigned char)*p & 0xC0) == 0x80)
                    p++;
                sb_puts(s, "...");
            }
            sb_puts(s, p);
            sb_puts(s, f[i].state == CP_CHANGED ? "   - CHANGED SINCE" : f[i].state == CP_UNKNOWN ? "   - may have changed since" : "");
            shown++;
        }
    if (n > shown)
        sb_printf(s, "\n  ... and %d more", n - shown);
    if (nc[CP_CHANGED])
        sb_printf(s, "\n\n%d of them changed after the model's edit (by you or another program). Restoring undoes those changes too.", nc[CP_CHANGED]);
    if (nc[CP_UNKNOWN])
        sb_printf(s, "\n\nFor %d of them LlamaC cannot tell whether somebody else changed them too.", nc[CP_UNKNOWN]);
    return nc[CP_CHANGED] || nc[CP_UNKNOWN];
}
/* the question of Edit last; returns what restore_list does */
static int restore_question(SB *s, const CpFile *f, int n, const char *keep)
{
    int warn;
    sb_printf(s, "The model changed %d file(s) after this message:\n", n);
    warn = restore_list(s, f, n);
    sb_printf(s, "\n\nRestore them to how they were before that message?\n\nYes: the current versions are copied first, to\n%s\nNo: the files stay as they are.", keep);
    return warn;
}
static void act_edit(void)
{
    if (busy || !cur)
        return;
    int *p;
    int n = conv_path(cur, &p), u = -1;
    for (int i = n - 1; i >= 0; i--)
        if (cur->n[p[i]].role == ROLE_USER)
        {
            u = p[i];
            break;
        }
    free(p);
    if (u < 0)
        return;
    SB rst = {0}; /* what a restore did: shown at the end, over the "Editing" hint */
    { /* going back before tool calls that changed files: offer to restore those files */
        int *pp, np = conv_path(cur, &pp), nids = 0, at = -1;
        char **ids = (char **)calloc((size_t)np + 1, sizeof(char *));
        for (int i = 0; i < np; i++)
            if (pp[i] == u)
                at = i;
        for (int i = at < 0 ? np : at; i < np; i++)
            if (cur->n[pp[i]].role == ROLE_TOOL && cur->n[pp[i]].tcid)
                ids[nids++] = cur->n[pp[i]].tcid;
        if (nids)
        {
            CpFile *fl;
            CpPick pk = {ids, nids, 0, 0};
            const char *id1 = cur->id; /* this chat only: going back within a session of a LlamaC Loop task */
            CpSet cs = {&id1, 1};
            int nf, warn;
            char *in = (char *)calloc((size_t)cur->cnt + 1, 1);
            for (int i = at < 0 ? np : at; i < np && in; i++)
                in[pp[i]] = 1;
            for (int i = 0; i < cur->cnt && in && !pk.since; i++)
                if (!in[i] && cur->n[i].role == ROLE_TOOL && cur->n[i].tcid)
                    for (int k = 0; k < nids && !pk.since; k++)
                        if (!strcmp(ids[k], cur->n[i].tcid)) /* the server uses its call ids again: only what came after */
                            pk.since = cur->n[u].ts / 1000;  /* the message, not the same ids of earlier replies */
            free(in);
            nf = cp_plan(&cs, &pk, &fl);
            if (nf > 0)
            {
                wchar_t keep[MAX_PATH], *q;
                char *kd;
                SB s = {0};
                cp_keep_dir(cur->id, keep);
                kd = u_from(keep);
                warn = restore_question(&s, fl, nf, kd);
                q = w_from(sbs(&s));
                if (MessageBoxW(hMain, q, L"llamac - restore files", MB_YESNO | (warn ? MB_ICONWARNING | MB_DEFBUTTON2 : MB_ICONQUESTION)) == IDYES)
                {
                    int done = 0, saved = 0, bad = cp_restore(&cs, &pk, keep, &done, &saved);
                    sb_printf(&rst, "Restored %d file change(s)", done);
                    if (bad)
                        sb_printf(&rst, ", %d FAILED (file open or read-only?)", bad);
                    if (saved)
                    { /* the path inside the data folder: the whole one does not fit the status line (the question showed it) */
                        const char *in = strstr(kd, "\\checkpoints\\");
                        sb_printf(&rst, ". Replaced versions: %s in the data folder", in ? in + 1 : kd);
                    }
                }
                free(q);
                free(kd);
                free(s.p);
            }
            cp_files_free(fl, nf);
        }
        free(ids);
        free(pp);
    }
    Node *m = &cur->n[u];
    wchar_t *w = w_from(m->content);
    pend_clear();
    for (int k = 0; k < m->na; k++)
        pend_add(m->att[k].kind, m->att[k].name, m->att[k].data, m->att[k].mime);
    undone_again(m);
    cur->leaf = m->parent;
    render_all();
    SetWindowTextW(hInput, w);
    free(w);
    SetFocus(hInput);
    SendMessageW(hInput, EM_SETSEL, (WPARAM)-1, (LPARAM)-1);
    if (!busy)
        set_status(rst.p ? rst.p : "Editing: your next send creates a new branch");
    free(rst.p);
}
static void act_delmsg(void)
{
    if (busy || !cur || cur->leaf == cur->root)
        return;
    int l = cur->leaf, p = cur->n[l].parent;
    Node *pn = &cur->n[p];
    undone_again(&cur->n[l]);
    for (int k = 0; k < pn->nk; k++)
        if (pn->kids[k] == l)
        {
            memmove(&pn->kids[k], &pn->kids[k + 1], (size_t)(pn->nk - k - 1) * sizeof(int));
            pn->nk--;
            break;
        }
    cur->leaf = p;
    cur->mod = now_ms();
    render_all();
    save_all();
}
static void act_nav(int dir)
{
    if (busy || !cur)
        return;
    for (int i = cur->leaf; i >= 0 && cur->n[i].role != ROLE_ROOT; i = cur->n[i].parent)
    {
        Node *pn = &cur->n[cur->n[i].parent];
        if (pn->nk > 1)
        {
            int k = 0;
            while (pn->kids[k] != i)
                k++;
            k = (k + dir + pn->nk) % pn->nk;
            cur->leaf = deepest(cur, pn->kids[k]);
            render_all();
            save_all();
            return;
        }
    }
    set_status("No branches yet (edit a message or regenerate to create one)");
}
static void clip_put(const char *utf8, const char *okmsg);
/* adds the formatted form of a markdown text to the open clipboard ("HTML Format", its byte offsets in a header):
   Word, Outlook and other editors paste it, plain-text programs take the CF_UNICODETEXT next to it */
static void clip_add_html(const char *md)
{
    static const char HEAD[] = "Version:0.9\r\nStartHTML:%010u\r\nEndHTML:%010u\r\nStartFragment:%010u\r\nEndFragment:%010u\r\n";
    static const char A[] = "<html><head><meta charset=\"utf-8\"></head><body><!--StartFragment-->", Z[] = "<!--EndFragment--></body></html>";
    char *h = mdd_html(md), head[128];
    UINT cf = RegisterClipboardFormatW(L"HTML Format");
    unsigned hl = (unsigned)snprintf(head, sizeof head, HEAD, 0u, 0u, 0u, 0u), frag, fend;
    SB s = {0};
    HGLOBAL g;
    frag = hl + (unsigned)(sizeof A - 1);
    fend = frag + (unsigned)strlen(h);
    snprintf(head, sizeof head, HEAD, hl, fend + (unsigned)(sizeof Z - 1), frag, fend);
    sb_puts(&s, head);
    sb_puts(&s, A);
    sb_puts(&s, h);
    sb_puts(&s, Z);
    g = cf ? GlobalAlloc(GMEM_MOVEABLE, s.n + 1) : NULL;
    if (g)
    {
        memcpy(GlobalLock(g), s.p, s.n + 1);
        GlobalUnlock(g);
        if (!SetClipboardData(cf, g))
            GlobalFree(g);
    }
    free(h);
    free(s.p);
}
static void act_copy(void)
{
    if (!cur)
        return;
    for (int i = cur->leaf; i >= 0 && cur->n[i].role != ROLE_ROOT; i = cur->n[i].parent)
        if (cur->n[i].role == ROLE_ASSIST)
        {
            const char *md = cur->n[i].content ? cur->n[i].content : "";
            clip_put(md, "Copied last response (formatted for Word / Outlook, Markdown elsewhere)"); /* CRLF line breaks, like every other copy */
            if (*md && OpenClipboard(hMain))
            { /* clip_put emptied it and put the text: this adds the second format */
                clip_add_html(md);
                CloseClipboard();
            }
            return;
        }
}
/* ---------- chat list context menu: rename / copy original prompt ---------- */
static wchar_t g_ren_buf[256];
static int g_ren_done, g_ren_ok;
static LRESULT CALLBACK RenProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_ERASEBKGND)
        return erase_bg(h, (HDC)w);
    switch (m)
    {
    case WM_COMMAND:
        if (HIWORD(w) != BN_CLICKED)
            break; /* edit-control notifications (EN_*) must not close the dialog */
        if (LOWORD(w) == IDOK)
        {
            GetWindowTextW(GetDlgItem(h, 100), g_ren_buf, 256);
            g_ren_ok = 1;
            g_ren_done = 1;
            return 0;
        }
        if (LOWORD(w) == IDCANCEL)
        {
            g_ren_done = 1;
            return 0;
        }
        break;
    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)w, cFg);
        SetBkColor((HDC)w, cSurf);
        return (LRESULT)hbrSurf;
    case WM_CLOSE:
        g_ren_done = 1;
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
/* modal single-line input; returns a malloc'ed UTF-8 string, or NULL when cancelled */
static char *ask_name(const char *init)
{
    static int reg = 0;
    if (!reg)
    {
        WNDCLASSEXW wc;
        memset(&wc, 0, sizeof wc);
        wc.cbSize = sizeof wc;
        wc.lpfnWndProc = RenProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
        wc.hbrBackground = NULL; /* erase_bg */
        wc.lpszClassName = L"LCRen";
        RegisterClassExW(&wc);
        reg = 1;
    }
    RECT r;
    GetWindowRect(hMain, &r);
    HWND h = CreateWindowExW(WS_EX_DLGMODALFRAME, L"LCRen", L"Rename chat", WS_POPUP | WS_CAPTION | WS_SYSMENU, r.left + 120, r.top + 120, 420, 130, hMain, NULL, GetModuleHandleW(NULL), NULL);
    wchar_t *wi = w_from(init);
    HWND e = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", wi, WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 12, 12, 380, 24, h, (HMENU)100, NULL, NULL);
    HWND b1 = CreateWindowExW(0, L"BUTTON", L"OK", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, 222, 48, 80, 26, h, (HMENU)(INT_PTR)IDOK, NULL, NULL);
    HWND b2 = CreateWindowExW(0, L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 312, 48, 80, 26, h, (HMENU)(INT_PTR)IDCANCEL, NULL, NULL);
    free(wi);
    SendMessageW(e, WM_SETFONT, (WPARAM)hFont, TRUE);
    SendMessageW(b1, WM_SETFONT, (WPARAM)hFont, TRUE);
    SendMessageW(b2, WM_SETFONT, (WPARAM)hFont, TRUE);
    SendMessageW(e, EM_SETLIMITTEXT, 200, 0);
    apply_frame(h);
    g_ren_done = g_ren_ok = 0;
    EnableWindow(hMain, FALSE);
    ShowWindow(h, SW_SHOW);
    SetFocus(e);
    SendMessageW(e, EM_SETSEL, 0, -1);
    MSG msg;
    while (!g_ren_done && GetMessageW(&msg, NULL, 0, 0) > 0)
    {
        if (msg.message == WM_KEYDOWN && (msg.wParam == VK_RETURN || msg.wParam == VK_ESCAPE) && GetAncestor(msg.hwnd, GA_ROOT) == h)
        {
            SendMessageW(h, WM_COMMAND, msg.wParam == VK_RETURN ? IDOK : IDCANCEL, 0);
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    EnableWindow(hMain, TRUE);
    DestroyWindow(h);
    SetForegroundWindow(hMain);
    return g_ren_ok ? u_from(g_ren_buf) : NULL;
}
/* ---------- multi-line text editor (edit a reply before continuing it) ---------- */
static int g_atx_done, g_atx_ok;
static char *g_atx_out;
static LRESULT CALLBACK AskTxtProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_ERASEBKGND)
        return erase_bg(h, (HDC)w);
    switch (m)
    {
    case WM_SIZE:
    {
        int W = LOWORD(l), H = HIWORD(l);
        MoveWindow(GetDlgItem(h, 100), 10, 10, W - 20, H - 62, TRUE);
        MoveWindow(GetDlgItem(h, IDOK), W - 300, H - 42, 190, 32, TRUE);
        MoveWindow(GetDlgItem(h, IDCANCEL), W - 100, H - 42, 90, 32, TRUE);
        return 0;
    }
    case WM_COMMAND:
        if (HIWORD(w) != BN_CLICKED)
            break;
        if (LOWORD(w) == IDOK)
        {
            g_atx_out = get_text(GetDlgItem(h, 100));
            g_atx_ok = 1;
            g_atx_done = 1;
            return 0;
        }
        if (LOWORD(w) == IDCANCEL)
        {
            g_atx_done = 1;
            return 0;
        }
        break;
    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)w, cFg);
        SetBkColor((HDC)w, cSurf);
        return (LRESULT)hbrSurf;
    case WM_CLOSE:
        g_atx_done = 1;
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
/* returns the edited text (malloc'ed UTF-8, \n line ends) or NULL when cancelled */
static char *ask_text(const wchar_t *title, const wchar_t *okLabel, const char *init)
{
    static int reg = 0;
    RECT r;
    HWND h, e, ow;
    MSG msg;
    SB c = {0};
    wchar_t *wi;
    if (!reg)
    {
        WNDCLASSEXW wc;
        memset(&wc, 0, sizeof wc);
        wc.cbSize = sizeof wc;
        wc.lpfnWndProc = AskTxtProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
        wc.hbrBackground = NULL; /* erase_bg */
        wc.lpszClassName = L"LCAskTxt";
        RegisterClassExW(&wc);
        reg = 1;
    }
    ow = owner_wnd();
    GetWindowRect(ow, &r);
    if (ow != hMain)
    { /* the copilot panel can sit at a screen edge: centre on its monitor */
        MONITORINFO mi = {sizeof mi};
        GetMonitorInfoW(MonitorFromWindow(ow, MONITOR_DEFAULTTONEAREST), &mi);
        r.left = (mi.rcWork.left + mi.rcWork.right - 820) / 2 - 80;
        r.top = (mi.rcWork.top + mi.rcWork.bottom - 560) / 2 - 70;
    }
    h = CreateWindowExW(WS_EX_DLGMODALFRAME | (ow != hMain ? WS_EX_TOPMOST : 0), L"LCAskTxt", title, WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME,
                        r.left + 80, r.top + 70, 820, 560, ow, NULL, GetModuleHandleW(NULL), NULL);
    for (const char *p = init; *p; p++)
    {
        if (*p == '\r')
            continue;
        if (*p == '\n')
            sb_putc(&c, '\r');
        sb_putc(&c, *p);
    }
    wi = w_from(sbs(&c));
    free(c.p);
    e = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", wi, WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN,
                        10, 10, 780, 450, h, (HMENU)100, NULL, NULL);
    free(wi);
    SendMessageW(e, EM_SETLIMITTEXT, 0, 0);
    SendMessageW(e, WM_SETFONT, (WPARAM)hFont, TRUE);
    {
        HWND b1 = CreateWindowExW(0, L"BUTTON", okLabel, WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 10, 10, h, (HMENU)(INT_PTR)IDOK, NULL, NULL);
        HWND b2 = CreateWindowExW(0, L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 10, 10, h, (HMENU)(INT_PTR)IDCANCEL, NULL, NULL);
        SendMessageW(b1, WM_SETFONT, (WPARAM)hFont, TRUE);
        SendMessageW(b2, WM_SETFONT, (WPARAM)hFont, TRUE);
    }
    {
        RECT cr;
        GetClientRect(h, &cr);
        SendMessageW(h, WM_SIZE, 0, MAKELPARAM(cr.right, cr.bottom));
    }
    apply_frame(h);
    g_atx_done = g_atx_ok = 0;
    g_atx_out = NULL;
    EnableWindow(ow, FALSE);
    ShowWindow(h, SW_SHOW);
    SetFocus(e);
    SendMessageW(e, EM_SETSEL, (WPARAM)-1, (LPARAM)-1);
    SendMessageW(e, EM_SCROLLCARET, 0, 0);
    while (!g_atx_done && GetMessageW(&msg, NULL, 0, 0) > 0)
    {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE && GetAncestor(msg.hwnd, GA_ROOT) == h)
        {
            g_atx_done = 1;
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    EnableWindow(ow, TRUE);
    DestroyWindow(h);
    SetForegroundWindow(ow);
    if (!g_atx_ok)
        return NULL;
    {
        char *d = g_atx_out, *q = g_atx_out;
        for (; *q; q++)
            if (*q != '\r')
                *d++ = *q;
        *d = 0;
    }
    return g_atx_out;
}
/* Edit the last reply and let the model continue from the edited text (a new branch beside the original).
   Correcting one wrong step is cheaper than regenerating, and works well with small models. Also continues
   a reply that was cut off at max tokens. */
static void act_edit_reply(void)
{
    int a = -1;
    char *t;
    if (busy || !cur)
        return;
    for (int i = cur->leaf; i >= 0 && cur->n[i].role != ROLE_ROOT; i = cur->n[i].parent)
        if (cur->n[i].role == ROLE_ASSIST)
        {
            a = i;
            break;
        }
    if (a < 0 || (cur->n[a].tcalls && *cur->n[a].tcalls) || cur->n[a].parent < 0)
    {
        set_status("No reply to edit (replies that call tools cannot be continued)");
        return;
    }
    t = ask_text(L"Edit the reply - the model continues from the end of this text", L"Continue from here", cur->n[a].content);
    if (!t)
        return;
    {
        size_t L = strlen(t);
        while (L && (t[L - 1] == ' ' || t[L - 1] == '\n' || t[L - 1] == '\t'))
            t[--L] = 0; /* trailing whitespace would make the next token start oddly */
    }
    if (!*t)
    {
        free(t);
        return;
    }
    start_gen_px(cur->n[a].parent, 0, t);
    free(t);
}
/* Confidence view: the user picked another token for an uncertain position. The answer is kept up to that token,
   the alternative is put in its place, and the model continues from there as a new branch. */
static void act_branch_token(int node, int tok, const char *alt)
{
    Node *m;
    SB pre = {0};
    if (busy || !cur || node < 0 || node >= cur->cnt)
        return;
    m = &cur->n[node];
    if (tok < 0 || tok >= m->ntk || m->parent < 0 || m->tk[tok].off > (int)strlen(m->content))
        return;
    sb_add(&pre, m->content, (size_t)m->tk[tok].off);
    sb_puts(&pre, alt);
    start_gen_px(m->parent, 0, sbs(&pre));
    free(pre.p);
}
/* the prompt that started the chat: the first user message with its long pastes, or the one stored in a compression
   summary (its full copy `orig` when there is one). Allocated: the caller frees it. */
static char *conv_orig_prompt(Conv *c)
{
    SB s = {0};
    for (int i = c->leaf; i >= 0; i = c->n[i].parent)
        if (c->n[i].parent == c->root || c->n[i].parent < 0)
        {
            if (c->n[i].role == ROLE_SYS)
                sb_puts(&s, c->n[i].orig ? c->n[i].orig : c->n[i].reasoning ? c->n[i].reasoning : "");
            else if (c->n[i].role == ROLE_USER)
                node_prompt(&s, &c->n[i]);
            break;
        }
    return s.p ? s.p : xstrdup("");
}
static void clip_put(const char *utf8, const char *okmsg)
{
    SB s = {0};
    for (const char *p = utf8; *p; p++)
    {
        if (*p == '\r')
            continue;
        if (*p == '\n')
            sb_putc(&s, '\r');
        sb_putc(&s, *p);
    }
    wchar_t *w = w_from(sbs(&s));
    size_t sz = (wcslen(w) + 1) * 2;
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, sz);
    if (g && OpenClipboard(hMain))
    {
        memcpy(GlobalLock(g), w, sz);
        GlobalUnlock(g);
        EmptyClipboard();
        SetClipboardData(CF_UNICODETEXT, g);
        CloseClipboard();
        set_status(okmsg);
    }
    else if (g)
        GlobalFree(g);
    free(w);
    free(s.p);
}
/* the shown branch as a document: who said what, no tool output or reasoning */
static void chat_markdown(const Conv *c, SB *o)
{
    int *p, n = conv_path((Conv *)c, &p);
    sb_printf(o, "# %s\n", c->name);
    for (int i = 0; i < n; i++)
    {
        const Node *m = &c->n[p[i]];
        const char *who = m->role == ROLE_USER ? "You" : m->role == ROLE_ASSIST ? "Assistant" : NULL;
        if (!who || m->loop || (!(m->content && *m->content) && !m->na))
            continue;
        if (m->role == ROLE_ASSIST && m->model && *m->model)
            sb_printf(o, "\n## %s (%s)\n\n", who, m->model);
        else
            sb_printf(o, "\n## %s\n\n", who);
        if (m->content && *m->content)
        {
            sb_puts(o, m->content);
            sb_putc(o, '\n');
            mdd_close_fence(m->content, o);
        }
        for (int a = 0; a < m->na; a++)
            sb_printf(o, "\n*Attached: %s*\n", m->att[a].name);
    }
    free(p);
}
/* writes the markdown text to f, as it is or (docx) as a Word document; 1 = written */
static int save_markdown(const wchar_t *f, const char *md, int docx)
{
    if (!docx)
        return write_atomic(f, md, strlen(md));
    MdDoc d;
    size_t len = 0;
    char *z;
    int ok;
    memset(&d, 0, sizeof d);
    d.docx = 1;
    mdd_add(&d, md);
    z = mdd_docx(&d, &len);
    ok = write_atomic(f, z, len);
    free(z);
    return ok;
}
static void save_failed_status(void)
{
    char st[200];
    snprintf(st, sizeof st, "Could not write the file (Windows error %lu): nothing was saved.", GetLastError());
    set_status(st);
}
/* "Save last answer": the newest reply as a Word or Markdown file */
static void act_save_answer(void)
{
    wchar_t f[MAX_PATH] = L"answer.docx";
    OPENFILENAMEW o;
    const char *md = NULL;
    if (!cur)
        return;
    for (int i = cur->leaf; i >= 0 && cur->n[i].role != ROLE_ROOT && !md; i = cur->n[i].parent)
        if (cur->n[i].role == ROLE_ASSIST && cur->n[i].content && *cur->n[i].content)
            md = cur->n[i].content;
    if (!md)
    {
        set_status("No answer to save yet");
        return;
    }
    memset(&o, 0, sizeof o);
    o.lStructSize = sizeof o;
    o.hwndOwner = hMain;
    o.lpstrFile = f;
    o.nMaxFile = MAX_PATH;
    o.lpstrFilter = L"Word document (*.docx)\0*.docx\0Markdown (*.md)\0*.md\0";
    o.lpstrDefExt = L"docx";
    o.Flags = OFN_OVERWRITEPROMPT;
    {
        char *text = xstrdup(md); /* the dialog pumps messages: the chat may change meanwhile */
        if (GetSaveFileNameW(&o))
        {
            if (save_markdown(f, text, o.nFilterIndex != 2))
                set_status("Answer saved");
            else
                save_failed_status();
        }
        free(text);
    }
}
static void act_export(void)
{
    if (!cur)
        return;
    wchar_t f[MAX_PATH] = L"conversation";
    OPENFILENAMEW o;
    memset(&o, 0, sizeof o);
    o.lStructSize = sizeof o;
    o.hwndOwner = hMain;
    o.lpstrFile = f;
    o.nMaxFile = MAX_PATH;
    o.lpstrFilter = L"Chat, can be imported again (*.json)\0*.json\0Word document (*.docx)\0*.docx\0Markdown (*.md)\0*.md\0";
    o.lpstrDefExt = L"json"; /* a name without extension gets the chosen type's */
    o.Flags = OFN_OVERWRITEPROMPT;
    if (!GetSaveFileNameW(&o))
        return;
    SB s = {0};
    if (o.nFilterIndex == 2 || o.nFilterIndex == 3)
    {
        chat_markdown(cur, &s);
        if (save_markdown(f, sbs(&s), o.nFilterIndex == 2))
            set_status(o.nFilterIndex == 2 ? "Exported as a Word document" : "Exported as Markdown");
        else
            save_failed_status();
        free(s.p);
        return;
    }
    sb_putc(&s, '[');
    conv_json(&s, cur);
    sb_putc(&s, ']');
    if (write_atomic(f, sbs(&s), s.n)) /* atomic: a failed write never destroys an earlier export at that name */
        set_status("Exported (WebUI-compatible JSON)");
    else
    {
        char st[200];
        snprintf(st, sizeof st, "Could not write the export file (Windows error %lu): nothing was exported.", GetLastError());
        set_status(st);
    }
    free(s.p);
}
static void act_import(void)
{
    if (busy)
        return;
    wchar_t f[MAX_PATH] = L"";
    OPENFILENAMEW o;
    memset(&o, 0, sizeof o);
    o.lStructSize = sizeof o;
    o.hwndOwner = hMain;
    o.lpstrFile = f;
    o.nMaxFile = MAX_PATH;
    o.lpstrFilter = L"JSON\0*.json\0";
    o.Flags = OFN_FILEMUSTEXIST;
    if (!GetOpenFileNameW(&o))
        return;
    size_t len;
    unsigned char *b = read_file_max(f, &len, CHAT_MAX_BYTES); /* an export of a chat with attachments can be large */
    if (!b)
    {
        set_status(len > CHAT_MAX_BYTES ? "Import: the file is larger than 1 GB" : "Import: the file cannot be read");
        return;
    }
    J *r = json_parse((char *)b);
    int added = 0, n = 0;
    if (r)
    { /* all chats first: their Loop links are remapped to the new ids before they join the list */
        int cnt = 0;
        for (J *e = r->t == J_ARR ? r->child : r; e; e = r->t == J_ARR ? e->next : NULL)
            cnt++;
        Conv **v = (Conv **)calloc((size_t)cnt + 1, sizeof(Conv *));
        const char **old = (const char **)calloc((size_t)cnt + 1, sizeof(char *));
        for (J *e = r->t == J_ARR ? r->child : r; v && old && e; e = r->t == J_ARR ? e->next : NULL)
        {
            Conv *c = conv_from_json(e, 1);
            if (c)
            {
                old[n] = j_str(j_get(j_get(e, "conv"), "id"));
                v[n++] = c;
            }
        }
        if (v && old)
        {
            conv_relink(v, old, n);
            for (int i = 0; i < n; i++)
            {
                convs_add(v[i]);
                cur = v[i];
                added++;
            }
        }
        free(v);
        free((void *)old);
    }
    j_free(r);
    free(b);
    if (added)
    {
        refresh_list();
        render_all();
        save_all();
        set_status("Imported");
    }
    else
        set_status("Import failed: unrecognised file");
}

#endif /* LLAMAC_ACTIONS_H */
