/* conv_ui.h - Sidebar list behaviour (the rows and their drawing are conv_list.h): open / close a LlamaC Loop task,
   mark chats (Ctrl+click toggles, Shift+click a range, Ctrl+A all, Ctrl+Space the selected row, Esc clears), delete
   one chat, a task's sessions or every marked chat (Delete key, the row's delete button, the menu, Delete chat). */
#ifndef LLAMAC_CONV_UI_H
#define LLAMAC_CONV_UI_H

static int g_ltrack; /* WM_MOUSELEAVE requested */

/* the "chats not loaded" box once the background loading has ended: a modal box must not catch keys typed into the
   composer (Enter would dismiss it unread), so it waits until there was no input for 1.5 s (main timer LF_TIMER) */
#define LF_TIMER 10
static void load_fail_when_idle(void)
{
    LASTINPUTINFO li;
    li.cbSize = sizeof li;
    if (!g_load_nfail)
    {
        KillTimer(hMain, LF_TIMER);
        return;
    }
    if (GetLastInputInfo(&li) && GetTickCount() - li.dwTime < 1500)
    {
        SetTimer(hMain, LF_TIMER, 500, NULL);
        return;
    }
    KillTimer(hMain, LF_TIMER); /* before the box: its message loop would run the timer again */
    load_fail_show();
}

/* WM_APP_CHATS: chats read by the background loader (storage.h); only here are they added to convs */
static void chats_take(ChatBatch *b)
{
    int added = 0;
    for (int i = 0; i < b->n; i++)
    {
        Conv *c = b->v[i];
        if (conv_find_id(c->id))
        { /* a copied chat file ("x - Copy.json"): two chats with one id would overwrite each other's file */
            load_fail_note(g_cl_files[b->vf[i]].name, "same chat id as another file (a copy?) - not shown");
            conv_free(c);
            continue;
        }
        convs_add(c);
        c->dirty = 0;
        if (!c->prompt)
        { /* what prompts_init does for the chats loaded before it */
            c->prompt = xstrdup(g_pin_sys);
            c->dirty = 1;
        }
        added++;
    }
    for (int i = 0; i < b->nf; i++)
        load_fail_note(b->f[i].name, b->f[i].why);
    if (added)
        refresh_list();
    if (b->done)
    {
        g_chats_loading = 0;
        free(g_cl_files);
        g_cl_files = NULL;
        g_cl_n = g_cl_next = 0;
        if (cur && ((cur->loop_prev[0] && loop_part_of(cur->loop_prev, cur->loop_part - 1) != cur->loop_part - 1) ||
                    (cur->loop_next[0] && loop_part_of(cur->loop_next, (cur->loop_part > 0 ? cur->loop_part : 1) + 1) !=
                                              (cur->loop_part > 0 ? cur->loop_part : 1) + 1)))
        { /* a session link was shown with its expected number and the linked chat says otherwise: rebuild (the
             "Open session" link is in the first node, which an incremental render keeps) */
            g_rd_conv = NULL;
            render_switch();
        }
        files_chip_update(); /* a LlamaC Loop task: its other sessions are here now */
        if (!g_ev_on)
            load_fail_when_idle();
    }
    free(b);
}

/* a chat that may not go now: the reply, the loop or the compression working on it, or a message queued for it */
static int conv_in_use(const Conv *c)
{
    return queue_for(c) >= 0 || (busy && (c == genConv || c == g_loop_conv || (g_wait_gen && c == g_wait_conv) || (g_compacting && c == g_clast_conv)));
}
/* deletes one chat: its file, checkpoints, KV file and every pointer to it (no question, no list refresh).
   0 = its file could not be deleted (the chat is gone from the list, but comes back at the next start) */
static int conv_delete(Conv *c)
{
    int ok;
    for (int i = 0; i < nconv; i++)
        if (convs[i] == c)
        {
            memmove(&convs[i], &convs[i + 1], (size_t)(nconv - i - 1) * sizeof *convs);
            nconv--;
            break;
        }
    for (int i = 0; i < nconv; i++)
    { /* a LlamaC Loop task stays one chain: its neighbours link past the deleted session */
        Conv *o = convs[i];
        if (!strcmp(o->loop_next, c->id))
        {
            snprintf(o->loop_next, sizeof o->loop_next, "%s", c->loop_next);
            o->dirty = 1;
        }
        if (!strcmp(o->loop_prev, c->id))
        {
            snprintf(o->loop_prev, sizeof o->loop_prev, "%s", c->loop_prev);
            o->dirty = 1;
        }
    }
    ok = conv_file_delete(c);
    cp_delete_conv(c->id);
    {
        wchar_t kf[MAX_PATH];
        if (kv_file(c->id, kf)) /* the server has no API for this: only possible with the folder set */
            DeleteFileW(kf);
    }
    kv_forget(c->id);
    if (!strcmp(g_slot_conv, c->id))
        g_slot_conv[0] = 0;
    if (g_compacting && c == g_clast_conv)
        compact_cancel(); /* its result is matched by the Conv pointer, which a new chat can reuse */
    if (g_clast_conv == c)
        g_clast_conv = NULL;
    if (g_meas_conv == c)
        g_meas_conv = NULL;
    if (g_loop_fail_conv == c)
        g_loop_fail_conv = NULL;
    if (g_loop_conv == c)
    {
        g_loop_conv = NULL;
        g_loop_phase = 0;
    }
    if (g_wait_conv == c)
        g_wait_conv = NULL;
    if (g_cp_exconv == c)
        g_cp_exconv = NULL;
    if (g_rs_on && g_rj.conv == c)
        rs_abort(); /* render.h: a half built switch to it would go on reading freed nodes */
    if (cur == c)
        cur = NULL;
    if (genConv == c) /* it keeps the last generating chat after the reply: save_all would write into freed memory */
        genConv = NULL;
    for (int i = 0; i < g_ts_n; i++)
        if (g_ts[i].c == c)
            g_ts[i].c = NULL; /* toolview.h: a new chat at the same address would show this chat's call times */
    gid_touch(); /* the chat and its loop links are gone: task keys change */
    conv_free(c);
    return ok;
}
static void list_inval(int row)
{
    RECT r;
    if (row >= 0 && row < nmap && SendMessageW(hList, LB_GETITEMRECT, (WPARAM)row, (LPARAM)&r) != LB_ERR)
        InvalidateRect(hList, &r, FALSE);
}
/* the row under the mouse after the list scrolled under a still cursor (no WM_MOUSEMOVE comes) */
static void list_hot_update(void)
{
    POINT p;
    RECT cr;
    int z = LZ_BODY, row = -1;
    GetCursorPos(&p);
    ScreenToClient(hList, &p);
    GetClientRect(hList, &cr);
    if (g_ltrack && PtInRect(&cr, p))
        row = list_hit(p.x, p.y, &z);
    if (row != g_lhot || z != g_lhotz)
    {
        list_inval(g_lhot);
        g_lhot = row;
        g_lhotz = z;
        list_inval(row);
    }
}
/* Scrolls by whole rows at once. The LISTBOX's own wheel and arrow scrolling animates when Windows' "smooth-scroll
   list boxes" effect is on (the default) and blocks the UI thread meanwhile: measured 150-310 ms per wheel notch
   with 300 chats, so fast wheeling queued up and lagged. Painting the 16 visible rows takes ~1 ms. */
static void list_scroll(int rows)
{
    int top = (int)SendMessageW(hList, LB_GETTOPINDEX, 0, 0), t = top + rows;
    if (t < 0)
        t = 0;
    if (t > nmap - 1)
        t = nmap - 1; /* the list clamps further, to the last full page */
    if (t != top && t >= 0)
    {
        SendMessageW(hList, LB_SETTOPINDEX, (WPARAM)t, 0);
        list_hot_update();
    }
}
/* WM_MOUSEWHEEL: the system's lines per notch; touchpads send small deltas, so they are summed */
static void list_wheel(int delta)
{
    static int acc;
    UINT lines = 3;
    int n;
    SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
    if (lines == WHEEL_PAGESCROLL || (int)lines > list_page_rows())
        lines = (UINT)list_page_rows();
    if (!lines)
        return;
    if ((acc > 0 && delta < 0) || (acc < 0 && delta > 0))
        acc = 0; /* direction changed */
    acc += delta;
    n = acc * (int)lines / WHEEL_DELTA;
    acc -= n * WHEEL_DELTA / (int)lines;
    list_scroll(-n);
}
/* the marks changed: boxes on every row, the Delete chat button's text, a hint in the status line */
static void marks_changed(void)
{
    int n = marks_count();
    wchar_t t[64];
    if (n)
        _snwprintf(t, 64, L"Delete %d chat%s", n, n == 1 ? L"" : L"s");
    else
        wcscpy(t, L"Delete chat");
    SetWindowTextW(B(IDC_DELC), t);
    layout();
    InvalidateRect(hList, NULL, FALSE);
    if (!busy)
    {
        char s[200];
        if (n)
            snprintf(s, sizeof s, "%d chat%s selected - Delete removes %s, Esc clears the selection", n, n == 1 ? "" : "s",
                     n == 1 ? "it" : "them");
        else
            s[0] = 0;
        set_status(s);
    }
}
static void marks_clear(void)
{
    for (int i = 0; i < nconv; i++)
        convs[i]->lmark = 0;
}
static void mark_row(int row, int on)
{
    Conv **v;
    int n = row_convs(row, &v);
    for (int i = 0; i < n; i++)
        v[i]->lmark = on;
    free(v);
}
/* deletes the chats v[0..n) after asking (group: the sessions of one task); chats in use are kept */
static void convs_delete(Conv **v, int n, int group)
{
    int keep = 0, del = 0, had_cur = 0, dfail = 0;
    wchar_t q[300];
    char st[200];
    if (g_chats_loading)
    { /* a LlamaC Loop session's neighbours are relinked on delete: they may not be loaded yet */
        set_status("Still loading the chat list - try again in a moment.");
        return;
    }
    for (int i = 0; i < n; i++)
        keep += conv_in_use(v[i]);
    if (n - keep <= 0)
    {
        set_status("That chat is in use: stop the reply first.");
        return;
    }
    if (group)
        _snwprintf(q, 300, L"Delete all %d sessions of this LlamaC Loop task?%ls", n - keep, keep ? L"\n(The session in use is kept.)" : L"");
    else if (n == 1)
        _snwprintf(q, 300, L"Delete this conversation?");
    else
        _snwprintf(q, 300, L"Delete %d conversations?%ls", n - keep, keep ? L"\n(The chat in use is kept.)" : L"");
    q[299] = 0;
    if (MessageBoxW(owner_wnd(), q, L"llamac", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return;
    for (int i = 0; i < n; i++)
        if (!conv_in_use(v[i]))
        {
            had_cur |= v[i] == cur;
            dfail += !conv_delete(v[i]);
            del++;
        }
    marks_clear();
    if (!nconv)
        convs_add(conv_new());
    qsort(convs, (size_t)nconv, sizeof(Conv *), cmp_mod);
    g_lhot = g_lanchor = -1;
    if (had_cur || !cur)
    {
        select_conv(convs[0]);
        stats_reset();
    }
    else
        refresh_list();
    files_chip_update(); /* a deleted session takes its checkpoints with it */
    save_all();
    marks_changed();
    if (del > 1 || keep)
    {
        snprintf(st, sizeof st, "Deleted %d chat%s%s", del, del == 1 ? "" : "s", keep ? "; the one in use was kept" : "");
        set_status(st);
    }
    if (dfail)
    {
        snprintf(st, sizeof st, "%d chat file%s could not be deleted (in use or write-protected): %s back at the next start. "
                 "Delete %s again then.", dfail, dfail == 1 ? "" : "s", dfail == 1 ? "it comes" : "they come", dfail == 1 ? "it" : "them");
        set_status(st);
    }
}
static void row_delete(int row)
{
    Conv **v;
    int n = row_convs(row, &v);
    if (n)
        convs_delete(v, n, lrows[row].kind == LR_GROUP);
    free(v);
}
static void marked_delete(void)
{
    Conv **v = (Conv **)malloc((size_t)(nconv + 1) * sizeof(Conv *));
    int n = 0;
    for (int i = 0; i < nconv; i++)
        if (convs[i]->lmark)
            v[n++] = convs[i];
    if (n)
        convs_delete(v, n, 0);
    free(v);
}
/* the Delete chat button (Ctrl+Shift+D): the marked chats, else the current one */
static void act_delconv(void)
{
    if (marks_count())
        marked_delete();
    else if (cur)
    {
        Conv *one = cur; /* convs_delete clears cur */
        convs_delete(&one, 1, 0);
    }
}
static void group_toggle(int row)
{
    if (row < 0 || row >= nmap || !lrows[row].gid[0])
        return;
    lexp_set(lrows[row].gid, !(lrows[row].kind == LR_GROUP ? lrows[row].open : 1));
    refresh_list();
}

/* ---------- chat list context menu ---------- */
enum
{
    IDM_RENAME = 9001,
    IDM_COPYPROMPT,
    IDM_TOGGLE,
    IDM_MARK,
    IDM_MARKALL,
    IDM_DEL,
    IDM_DELMARKED
};
static char *trim_name(char *t)
{
    size_t l;
    while (*t == ' ')
        t++;
    l = strlen(t);
    while (l && t[l - 1] == ' ')
        t[--l] = 0;
    return t;
}
/* a row by what it shows, not its index: the list is rebuilt while a menu or dialog waits (chats arriving from the
   loader, the search timer); -1 = gone */
typedef struct
{
    int kind;
    Conv *c;
    char gid[40];
} RowKey;
static RowKey row_key(int r)
{
    RowKey k;
    k.kind = lrows[r].kind;
    k.c = convs[lmap[r]];
    snprintf(k.gid, sizeof k.gid, "%s", lrows[r].gid);
    return k;
}
static int row_find(const RowKey *k)
{
    for (int r = 0; r < nmap; r++)
        if (lrows[r].kind == k->kind && (k->kind == LR_GROUP ? !strcmp(lrows[r].gid, k->gid) : convs[lmap[r]] == k->c))
            return r;
    return -1;
}
static void conv_menu(int item, int x, int y)
{
    Conv *c;
    HMENU m;
    int cmd, grp, mk, nm = marks_count();
    wchar_t t[80];
    if (item < 0 || item >= nmap)
        return;
    c = convs[lmap[item]];
    grp = lrows[item].kind == LR_GROUP;
    mk = row_marked(item);
    m = CreatePopupMenu();
    if (grp)
    {
        AppendMenuW(m, MF_STRING, IDM_TOGGLE, lrows[item].open ? L"Collapse" : L"Show sessions");
        AppendMenuW(m, MF_STRING, IDM_RENAME, L"Rename task...");
    }
    else
    {
        AppendMenuW(m, MF_STRING, IDM_RENAME, L"Rename...");
        char *op = conv_orig_prompt(c);
        AppendMenuW(m, MF_STRING | (op[0] ? 0 : MF_GRAYED), IDM_COPYPROMPT, L"Copy original prompt");
        free(op);
    }
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, IDM_MARK, mk == 1 ? L"Unselect\tCtrl+click" : L"Select\tCtrl+click");
    AppendMenuW(m, MF_STRING, IDM_MARKALL, L"Select all\tCtrl+A");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    if (nm && mk)
    {
        _snwprintf(t, 80, L"Delete %d selected chat%ls\tDel", nm, nm == 1 ? L"" : L"s");
        AppendMenuW(m, MF_STRING, IDM_DELMARKED, t);
    }
    else if (grp)
    {
        _snwprintf(t, 80, L"Delete all %d sessions", lrows[item].n);
        AppendMenuW(m, MF_STRING, IDM_DEL, t);
    }
    else
        AppendMenuW(m, MF_STRING, IDM_DEL, L"Delete chat\tDel");
    {
        RowKey key = row_key(item);
        cmd = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, x, y, 0, hMain, NULL);
        DestroyMenu(m);
        if (cmd && (item = row_find(&key)) < 0)
            return;
    }
    if (cmd == IDM_COPYPROMPT)
    {
        char *op = conv_orig_prompt(c);
        clip_put(op, "Original prompt copied");
        free(op);
    }
    else if (cmd == IDM_TOGGLE)
        group_toggle(item);
    else if (cmd == IDM_MARK)
    {
        mark_row(item, mk != 1);
        g_lanchor = item;
        marks_changed();
    }
    else if (cmd == IDM_MARKALL)
    {
        for (int r = 0; r < nmap; r++)
            mark_row(r, 1);
        marks_changed();
    }
    else if (cmd == IDM_DELMARKED)
        marked_delete();
    else if (cmd == IDM_DEL)
        row_delete(item);
    else if (cmd == IDM_RENAME)
    {
        char base[600], *nm2, *tn;
        if (grp)
            conv_base_name(c->name, base, sizeof base);
        else
            snprintf(base, sizeof base, "%s", c->name);
        {
            RowKey key = row_key(item);
            nm2 = ask_name(base);
            if (!nm2)
                return;
            if ((item = row_find(&key)) < 0)
            {
                free(nm2);
                return;
            }
        }
        tn = trim_name(nm2);
        if (*tn && grp)
        { /* every session: "Name", "Name - part 2", ... (the loop's own naming) */
            Conv **v;
            int n = row_convs(item, &v);
            for (int i = 0; i < n; i++)
            {
                char nn[700];
                if (v[i]->loop_part > 1)
                    loop_title(tn, v[i]->loop_part, nn, sizeof nn);
                else
                    snprintf(nn, sizeof nn, "%s", tn);
                setstr(&v[i]->name, nn);
                v[i]->dirty = 1;
            }
            free(v);
        }
        else if (*tn)
        {
            setstr(&c->name, tn);
            c->dirty = 1;
        }
        if (*tn)
        {
            refresh_list();
            save_all();
        }
        free(nm2);
    }
}

/* ---------- row tooltip ----------
   Hovering a row other than the current chat's for LT_WAIT ms shows what that chat (a task: all its sessions) used,
   in a themed popup right of the list. Not for a task's session rows (the header has the sum), not over the delete
   button; a click, wheel, scroll, key or the list's rebuild hides it. */
#define LT_TIMER 0x4C54 /* hList timer */
#define LT_WAIT 500
#define LT_ROWS 9
static HWND g_ltip;
static int g_ltip_row = -1, g_ltip_wait = -1; /* the row shown, the row waited for */
static struct
{
    char title[300];
    int n;
    const char *lab[LT_ROWS];
    char val[LT_ROWS][160];
} g_ltd;
static void lt_hide(void)
{
    if (g_ltip_wait >= 0 && hList)
        KillTimer(hList, LT_TIMER);
    g_ltip_wait = -1;
    if (g_ltip_row >= 0 && g_ltip)
        ShowWindow(g_ltip, SW_HIDE);
    g_ltip_row = -1;
}
static void lt_date(long long ms, char *b, size_t n)
{
    time_t t = (time_t)(ms / 1000);
    struct tm tm;
    if (ms <= 0 || localtime_s(&tm, &t))
        snprintf(b, n, "\xE2\x80\x94");
    else
        strftime(b, n, "%Y-%m-%d %H:%M", &tm);
}
static void lt_add(const char *lab, const char *val)
{
    if (g_ltd.n < LT_ROWS)
    {
        g_ltd.lab[g_ltd.n] = lab;
        snprintf(g_ltd.val[g_ltd.n++], sizeof g_ltd.val[0], "%s", val);
    }
}
static void lt_build(int row)
{
    ConvUse u;
    Conv *c = convs[lmap[row]];
    char a[64], b[64], v[160];
    int n;
    row_use(row, &u, &n);
    memset(&g_ltd, 0, sizeof g_ltd);
    if (lrows[row].kind == LR_GROUP)
        conv_base_name(c->name, g_ltd.title, sizeof g_ltd.title);
    else
        snprintf(g_ltd.title, sizeof g_ltd.title, "%s", c->name);
    lt_date(u.created, a, sizeof a);
    lt_add("Created", a);
    lt_date(u.last, a, sizeof a);
    lt_add("Last message", a);
    if (u.created > 0 && u.last > u.created)
    {
        fmt_dur(u.last - u.created, a, sizeof a);
        lt_add("Time span", a);
    }
    if (u.ms > 0)
        fmt_dur(u.ms, a, sizeof a);
    else
        snprintf(a, sizeof a, "\xE2\x80\x94");
    lt_add("Work time", a);
    if (u.tin > 0 || u.tout > 0)
    {
        fmt_tok(u.tin, a, sizeof a);
        if (u.tcache > 0)
        {
            fmt_tok(u.tcache, b, sizeof b);
            snprintf(v, sizeof v, "%s  (%s cached)", a, b);
        }
        else
            snprintf(v, sizeof v, "%s", a);
        lt_add("Tokens in", v);
        fmt_tok(u.tout, a, sizeof a);
        lt_add("Tokens out", a);
    }
    else
        lt_add("Tokens", "not recorded");
    if (u.model)
        model_short(u.model, v, sizeof v);
    else
        snprintf(v, sizeof v, "\xE2\x80\x94");
    lt_add("Model", v);
    if (lrows[row].kind == LR_GROUP)
    {
        snprintf(v, sizeof v, "%d", n);
        lt_add("Sessions", v);
    }
}
#define LT_PAD 12
#define LT_LINE 20
#define LT_GAP 16
#define LT_MAXW 420
/* sizes of the popup's parts (measure and paint share them) */
static void lt_metrics(HDC dc, int *labw, int *w, int *h)
{
    SIZE sz;
    wchar_t *t;
    int valw = 0, tw;
    *labw = 0;
    SelectObject(dc, hFontS);
    for (int i = 0; i < g_ltd.n; i++)
    {
        t = w_from(g_ltd.lab[i]);
        GetTextExtentPoint32W(dc, t, (int)wcslen(t), &sz);
        if (sz.cx > *labw)
            *labw = sz.cx;
        free(t);
        t = w_from(g_ltd.val[i]);
        GetTextExtentPoint32W(dc, t, (int)wcslen(t), &sz);
        if (sz.cx > valw)
            valw = sz.cx;
        free(t);
    }
    SelectObject(dc, hFontB);
    t = w_from(g_ltd.title);
    GetTextExtentPoint32W(dc, t, (int)wcslen(t), &sz);
    free(t);
    tw = sz.cx;
    *w = *labw + LT_GAP + valw;
    if (tw > *w)
        *w = tw;
    *w += 2 * LT_PAD;
    if (*w > LT_MAXW)
        *w = LT_MAXW;
    *h = LT_PAD + 22 + 9 + g_ltd.n * LT_LINE + LT_PAD - 2;
}
static LRESULT CALLBACK LTipProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m)
    {
    case WM_NCHITTEST:
        return HTTRANSPARENT;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT r, t;
        int labw, tw, th, y;
        COLORREF bg = cSurf, line = blend(cSurf, cFg, 16);
        wchar_t *s;
        HPEN pen;
        HGDIOBJ op;
        GetClientRect(h, &r);
        rrect(dc, &r, 10, bg, line);
        SetBkMode(dc, TRANSPARENT);
        lt_metrics(dc, &labw, &tw, &th);
        SelectObject(dc, hFontB);
        SetTextColor(dc, cFg);
        SetRect(&t, LT_PAD, LT_PAD - 2, r.right - LT_PAD, LT_PAD + 20);
        s = w_from(g_ltd.title);
        DrawTextW(dc, s, -1, &t, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        free(s);
        y = LT_PAD + 26;
        pen = CreatePen(PS_SOLID, 1, line);
        op = SelectObject(dc, pen);
        MoveToEx(dc, LT_PAD, y, NULL);
        LineTo(dc, r.right - LT_PAD, y);
        SelectObject(dc, op);
        DeleteObject(pen);
        y += 5;
        SelectObject(dc, hFontS);
        for (int i = 0; i < g_ltd.n; i++, y += LT_LINE)
        {
            SetRect(&t, LT_PAD, y, LT_PAD + labw, y + LT_LINE);
            SetTextColor(dc, cDim);
            s = w_from(g_ltd.lab[i]);
            DrawTextW(dc, s, -1, &t, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            free(s);
            SetRect(&t, LT_PAD + labw + LT_GAP, y, r.right - LT_PAD, y + LT_LINE);
            SetTextColor(dc, cFg);
            s = w_from(g_ltd.val[i]);
            DrawTextW(dc, s, -1, &t, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            free(s);
        }
        EndPaint(h, &ps);
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}
static void lt_show(int row)
{
    RECT ir, lr;
    POINT p;
    HDC dc;
    HRGN rg;
    MONITORINFO mi = {sizeof mi};
    int labw, w, hh, x, y;
    if (row < 0 || row >= nmap || SendMessageW(hList, LB_GETITEMRECT, (WPARAM)row, (LPARAM)&ir) == LB_ERR)
        return;
    if (!g_ltip)
    {
        static int reg;
        if (!reg)
        {
            WNDCLASSW wc = {0};
            wc.lpfnWndProc = LTipProc;
            wc.hInstance = GetModuleHandleW(NULL);
            wc.hCursor = LoadCursor(NULL, IDC_ARROW);
            wc.lpszClassName = L"LCTip";
            RegisterClassW(&wc);
            reg = 1;
        }
        g_ltip = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"LCTip", L"", WS_POPUP, 0, 0, 10, 10, hMain, NULL, GetModuleHandleW(NULL), NULL);
        if (!g_ltip)
            return;
    }
    lt_build(row);
    dc = GetDC(g_ltip);
    lt_metrics(dc, &labw, &w, &hh);
    ReleaseDC(g_ltip, dc);
    GetWindowRect(hList, &lr);
    p.x = ir.left;
    p.y = ir.top;
    ClientToScreen(hList, &p);
    x = lr.right + 8;
    y = p.y;
    GetMonitorInfoW(MonitorFromWindow(hMain, MONITOR_DEFAULTTONEAREST), &mi);
    if (x + w > mi.rcWork.right)
        x = mi.rcWork.right - w;
    if (y + hh > mi.rcWork.bottom)
        y = mi.rcWork.bottom - hh;
    if (y < mi.rcWork.top)
        y = mi.rcWork.top;
    SetWindowPos(g_ltip, HWND_TOP, x, y, w, hh, SWP_NOACTIVATE);
    rg = CreateRoundRectRgn(0, 0, w + 1, hh + 1, 10, 10);
    SetWindowRgn(g_ltip, rg, FALSE); /* the window owns the region now */
    InvalidateRect(g_ltip, NULL, FALSE);
    ShowWindow(g_ltip, SW_SHOWNOACTIVATE);
    g_ltip_row = row;
}
/* the mouse is over (row, zone): wait for that row's tooltip, or hide the one shown */
static void lt_hover(int row, int z)
{
    int want = row >= 0 && row < nmap && z != LZ_DEL && lrows[row].kind != LR_SESS && !row_is_cur(row) ? row : -1;
    if (want == g_ltip_row && want >= 0)
        return;
    if (g_ltip_row >= 0)
    {
        ShowWindow(g_ltip, SW_HIDE);
        g_ltip_row = -1;
    }
    if (want == g_ltip_wait)
        return;
    g_ltip_wait = want;
    if (want >= 0)
        SetTimer(hList, LT_TIMER, LT_WAIT, NULL);
    else
        KillTimer(hList, LT_TIMER);
}
/* timer LX_SEC: the current chat's work time counts while its request runs */
static void lx_sec_tick(void)
{
    RECT r;
    LGeo g;
    if (!req_running())
    { /* no request runs: no clock until the next one (lx_sec_start); the finished reply's refresh_list repaints */
        KillTimer(hList, LX_SEC);
        g_lx_sec = 0;
        return;
    }
    if (IsIconic(hMain) || !IsWindowVisible(hList))
        return;
    for (int i = 0; i < nmap; i++)
        if (row_is_cur(i))
        {
            if (row_live(i) && SendMessageW(hList, LB_GETITEMRECT, (WPARAM)i, (LPARAM)&r) != LB_ERR)
            {
                list_geo(i, &r, &g);
                InvalidateRect(hList, &g.stats, FALSE);
            }
            break;
        }
}

/* ---------- mouse and keys ---------- */
static LRESULT CALLBACK ListSub(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR ref)
{
    (void)id;
    (void)ref;
    switch (m)
    {
    case WM_MOUSEMOVE:
    {
        int z, row = list_hit((short)LOWORD(l), (short)HIWORD(l), &z);
        if (row != g_lhot || z != g_lhotz)
        {
            list_inval(g_lhot);
            g_lhot = row;
            g_lhotz = z;
            list_inval(row);
        }
        lt_hover(row, z);
        if (!g_ltrack)
        {
            TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, h, 0};
            TrackMouseEvent(&t);
            g_ltrack = 1;
        }
        break;
    }
    case WM_TIMER:
        if (w == LX_TIMER)
            lx_tick();
        else if (w == LX_SEC)
            lx_sec_tick();
        else if (w == LT_TIMER)
        {
            int r = g_ltip_wait;
            KillTimer(h, LT_TIMER);
            g_ltip_wait = -1;
            if (r >= 0 && r == g_lhot && g_lhotz != LZ_DEL && g_ltrack && GetForegroundWindow() == hMain)
                lt_show(r);
        }
        else
            break;
        return 0;
    case WM_MOUSEWHEEL:
        lt_hide();
        list_wheel(GET_WHEEL_DELTA_WPARAM(w));
        return 0;
    case WM_RBUTTONDOWN:
        lt_hide();
        break;
    case WM_LBUTTONUP:
    case WM_CAPTURECHANGED:
    {
        LRESULT r = DefSubclassProc(h, m, w, l);
        lx_follow(); /* a click picked another chat: its row grows now (main_window.h LBN_SELCHANGE) */
        return r;
    }
    case WM_VSCROLL:
        lt_hide();
        if (LOWORD(w) == SB_LINEUP || LOWORD(w) == SB_LINEDOWN)
        { /* scroll bar arrows: animated too (206 ms measured) */
            list_scroll(LOWORD(w) == SB_LINEUP ? -1 : 1);
            return 0;
        }
        if (LOWORD(w) == SB_PAGEUP || LOWORD(w) == SB_PAGEDOWN)
        {
            list_scroll(LOWORD(w) == SB_PAGEUP ? -list_page_rows() : list_page_rows());
            return 0;
        }
        break; /* thumb drag: not animated */
    case WM_MOUSELEAVE:
        lt_hide();
        g_ltrack = 0;
        list_inval(g_lhot);
        g_lhot = -1;
        break;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
    {
        int z, row = list_hit((short)LOWORD(l), (short)HIWORD(l), &z), ctrl = (w & MK_CONTROL) != 0, shift = (w & MK_SHIFT) != 0;
        lt_hide();
        if (row < 0)
            break;
        if (z == LZ_DEL)
        {
            row_delete(row);
            return 0;
        }
        if (z == LZ_CHEVRON || (m == WM_LBUTTONDBLCLK && lrows[row].kind == LR_GROUP && !ctrl && !shift))
        {
            group_toggle(row);
            return 0;
        }
        if (shift)
        { /* a range from the anchor (the last clicked row, else the selected one) */
            int a = g_lanchor >= 0 ? g_lanchor : (int)SendMessageW(h, LB_GETCURSEL, 0, 0), lo, hi;
            if (a < 0 || a >= nmap)
                a = row;
            if (!ctrl)
                marks_clear();
            lo = a < row ? a : row;
            hi = a < row ? row : a;
            for (int r = lo; r <= hi; r++)
                mark_row(r, 1);
            marks_changed();
            SetFocus(h);
            return 0;
        }
        if (ctrl || z == LZ_BOX)
        {
            int s = (int)SendMessageW(h, LB_GETCURSEL, 0, 0);
            if (!marks_count() && ctrl && s >= 0 && s != row)
                mark_row(s, 1); /* like Explorer: Ctrl+click adds to the selected chat */
            mark_row(row, row_marked(row) != 1);
            g_lanchor = row;
            marks_changed();
            SetFocus(h);
            return 0;
        }
        if (marks_count())
        {
            marks_clear();
            marks_changed();
        }
        g_lanchor = row;
        break;
    }
    case WM_KEYDOWN:
    {
        int s = (int)SendMessageW(h, LB_GETCURSEL, 0, 0), ctrl = GetKeyState(VK_CONTROL) < 0;
        lt_hide();
        if (w == VK_DELETE)
        {
            if (marks_count())
                marked_delete();
            else if (s >= 0)
                row_delete(s);
            return 0;
        }
        if (w == VK_ESCAPE && marks_count())
        {
            marks_clear();
            marks_changed();
            return 0;
        }
        if (ctrl && w == 'A')
        {
            for (int r = 0; r < nmap; r++)
                mark_row(r, 1);
            marks_changed();
            return 0;
        }
        if (ctrl && w == VK_SPACE && s >= 0)
        {
            mark_row(s, row_marked(s) != 1);
            g_lanchor = s;
            marks_changed();
            return 0;
        }
        if ((w == VK_RIGHT || w == VK_LEFT) && s >= 0 && s < nmap && lrows[s].gid[0])
        { /* Right opens a task, Left closes it (also from one of its sessions) */
            int open = lrows[s].kind == LR_GROUP ? lrows[s].open : 1;
            if ((w == VK_RIGHT) != open)
                group_toggle(s);
            return 0;
        }
        break;
    }
    case WM_CHAR:
        if (GetKeyState(VK_CONTROL) < 0 && (w == 1 || w == ' '))
            return 0; /* Ctrl+A / Ctrl+Space: handled above, no type-ahead */
        break;
    case WM_NCDESTROY:
        RemoveWindowSubclass(h, ListSub, 3);
        break;
    }
    return DefSubclassProc(h, m, w, l);
}

#endif /* LLAMAC_CONV_UI_H */
