/* conv_list.h - Sidebar conversation list.
   The sessions of a LlamaC Loop task (chats linked by loop_prev / loop_next) are one row with a chevron, opened
   accordion style into "[1] Session 1", "[2] Session 2" ... rows. Chats can be marked (Ctrl / Shift + click, Ctrl+A,
   Ctrl+Space; Conv.lmark) for deleting several at once; the hovered row has a delete button. Mouse, keys, menu and
   deletion are in conv_ui.h (they need the generation, compression and loop state). */
#ifndef LLAMAC_CONV_LIST_H
#define LLAMAC_CONV_LIST_H

enum
{
    LR_CHAT,  /* a chat (also a loop session whose siblings were deleted) */
    LR_GROUP, /* the header of a LlamaC Loop task; lmap points at its newest session */
    LR_SESS   /* one session of an open task */
};
typedef struct
{
    int kind;
    int n;        /* LR_GROUP: sessions in the task */
    int open;     /* LR_GROUP: its sessions are listed below it */
    char gid[40]; /* LR_GROUP / LR_SESS: id of the task's first session (the group key) */
    Conv *c;      /* convs[lmap[row]] at build time; only COMPARED by the next build (convs may have changed, the chat
                     may be freed: lmap is stale then) */
} LRow;
static LRow *lrows;             /* parallel to lmap / nmap */
static char g_lexp[4096];       /* "|gid|...|": open task groups (memory only) */
static int g_lhot = -1, g_lhotz; /* row under the mouse, and its zone (LZ_*) */
static int g_lanchor = -1;      /* row a Shift+click range starts from */
enum
{
    LZ_BODY,
    LZ_CHEVRON, /* open / close a task group */
    LZ_BOX,     /* the mark box (shown while anything is marked) */
    LZ_DEL      /* the delete button of the hovered row */
};

/* ---------- conversation list ---------- */
static int cmp_mod(const void *a, const void *b)
{
    long long x = (*(Conv *const *)a)->mod, y = (*(Conv *const *)b)->mod;
    return x < y ? 1 : x > y ? -1
                             : 0;
}
static int conv_match(Conv *c, const char *q)
{
    if (StrStrIA(c->name, q))
        return 1;
    for (int i = 0; i < c->cnt; i++)
        if (StrStrIA(c->n[i].content, q))
            return 1;
    return 0;
}
static Conv *conv_find_id(const char *id)
{
    if (!id || !*id)
        return NULL;
    for (int i = 0; i < nconv; i++)
        if (!strcmp(convs[i]->id, id))
            return convs[i];
    return NULL;
}
static int conv_in_loop(const Conv *c) { return c->loop_part > 0 || c->loop_prev[0] || c->loop_next[0]; }
/* the group key: the id of the earliest session still there */
static const char *conv_gid(Conv *c)
{
    Conv *r = c, *p;
    if (c->gid_gen == g_gid_gen)
        return c->gid;
    for (int guard = 0; guard < 1000 && r->loop_prev[0] && (p = conv_find_id(r->loop_prev)) != NULL && p != c; guard++)
        r = p;
    snprintf(c->gid, sizeof c->gid, "%s", r->id);
    c->gid_gen = g_gid_gen;
    return c->gid;
}
static int lexp_has(const char *gid)
{
    char k[48];
    snprintf(k, sizeof k, "|%s|", gid);
    return strstr(g_lexp, k) != NULL;
}
static void lexp_set(const char *gid, int on)
{
    char k[48], *p;
    snprintf(k, sizeof k, "|%s|", gid);
    p = strstr(g_lexp, k);
    if (on && !p)
    {
        if (!g_lexp[0])
            snprintf(g_lexp, sizeof g_lexp, "|");
        if (strlen(g_lexp) + strlen(k) < sizeof g_lexp)
            strcat(g_lexp, k + 1);
    }
    else if (!on && p)
        memmove(p, p + strlen(k) - 1, strlen(p + strlen(k) - 1) + 1);
}
/* "Task - part 3" -> "Task" */
static void conv_base_name(const char *name, char *out, size_t n)
{
    const char *s = strstr(name, " - part ");
    size_t L = s ? (size_t)(s - name) : strlen(name);
    snprintf(out, n, "%.*s", (int)(L < n ? L : n - 1), name);
}
static int cmp_part(const void *a, const void *b)
{
    int x = (*(Conv *const *)a)->loop_part, y = (*(Conv *const *)b)->loop_part;
    return (x ? x : 1) - (y ? y : 1);
}
/* the chats a row stands for (a header: every session of its task); returns the count, *out is malloc'd */
static int row_convs(int row, Conv ***out)
{
    int k = 0;
    *out = NULL;
    if (row < 0 || row >= nmap)
        return 0;
    *out = (Conv **)malloc((size_t)(nconv + 1) * sizeof(Conv *));
    if (lrows[row].kind != LR_GROUP)
        (*out)[k++] = convs[lmap[row]];
    else
        for (int i = 0; i < nconv; i++)
            if (conv_in_loop(convs[i]) && !strcmp(conv_gid(convs[i]), lrows[row].gid))
                (*out)[k++] = convs[i];
    return k;
}
static int marks_count(void)
{
    int n = 0;
    for (int i = 0; i < nconv; i++)
        n += convs[i]->lmark != 0;
    return n;
}
/* 1 = every chat of the row is marked, 2 = some are */
static int row_marked(int row)
{
    Conv **v;
    int n = row_convs(row, &v), m = 0;
    for (int i = 0; i < n; i++)
        m += v[i]->lmark != 0;
    free(v);
    return !m ? 0 : m == n ? 1
                           : 2;
}
static int list_page_rows(void)
{
    RECT cr;
    int ih = (int)SendMessageW(hList, LB_GETITEMHEIGHT, 0, 0);
    GetClientRect(hList, &cr);
    return ih > 0 && cr.bottom / ih > 1 ? cr.bottom / ih : 1;
}
/* Rebuilds the rows. The list stays where the user scrolled while the current chat is the same (it is rebuilt after
   every reply and tool round: it used to jump back to the current chat each time, so the list could not be browsed
   while a task ran). It follows the current chat only when that is new, or was on screen and would leave it (sent:
   the chat moves to the top). The anchor is the chat in the top row, not the row number: a chat moving to the top
   would otherwise shift what is shown. */
static Conv *g_list_cur;    /* cur at the last rebuild */
static unsigned g_list_qh; /* hash of the search text at the last rebuild */
static void refresh_list(void)
{
    char *q;
    char(*gid)[40];
    unsigned char *done;
    Conv **mem;
    unsigned qh = 2166136261u;
    int sel = -1, selh = -1, cap, top = (int)SendMessageW(hList, LB_GETTOPINDEX, 0, 0), page = list_page_rows();
    int cs = (int)SendMessageW(hList, LB_GETCURSEL, 0, 0), csok = cs >= 0 && cs < nmap;
    int same = cur == g_list_cur || (csok && lrows[cs].c == cur); /* the list's selection: picked by click / key */
    int seen = csok && cs >= top && cs < top + page;               /* the current chat's row was on screen */
    Conv *anchor = top > 0 && top < nmap ? lrows[top].c : NULL;
    g_list_cur = cur;
    qsort(convs, (size_t)nconv, sizeof(Conv *), cmp_mod);
    q = get_text(hSearch);
    for (const char *s = q; *s; s++)
        qh = (qh ^ (unsigned char)*s) * 16777619u;
    if (qh != g_list_qh)
        same = 0; /* another search: from the first hit */
    g_list_qh = qh;
    SendMessageW(hList, WM_SETREDRAW, FALSE, 0);
    SendMessageW(hList, LB_RESETCONTENT, 0, 0);
    free(lmap);
    free(lrows);
    cap = nconv * 2 + 2;
    lmap = (int *)malloc((size_t)cap * sizeof(int));
    lrows = (LRow *)calloc((size_t)cap, sizeof(LRow));
    nmap = 0;
    gid = (char(*)[40])calloc((size_t)nconv + 1, 40);
    done = (unsigned char *)calloc((size_t)nconv + 1, 1);
    mem = (Conv **)malloc((size_t)(nconv + 1) * sizeof(Conv *));
    for (int i = 0; i < nconv; i++)
        if (conv_in_loop(convs[i]))
            snprintf(gid[i], 40, "%s", conv_gid(convs[i]));
#define LADD(kind_, ci_)                                                     \
    do                                                                       \
    {                                                                        \
        SendMessageW(hList, LB_ADDSTRING, 0, (LPARAM)L"");                   \
        lmap[nmap] = (ci_);                                                  \
        lrows[nmap].kind = (kind_);                                          \
        lrows[nmap].c = convs[ci_];                                          \
        nmap++;                                                              \
    } while (0)
    for (int i = 0; i < nconv; i++)
    {
        int nm = 0, hit = 0, newest = i;
        if (done[i])
            continue;
        if (!gid[i][0])
        {
            if (q[0] && !conv_match(convs[i], q))
                continue;
            if (convs[i] == cur)
                sel = nmap;
            LADD(LR_CHAT, i);
            continue;
        }
        for (int j = i; j < nconv; j++) /* the most recent session comes first (sorted by mod): the rest follow */
            if (!done[j] && !strcmp(gid[j], gid[i]))
            {
                done[j] = 1;
                mem[nm++] = convs[j];
                if (!q[0] || conv_match(convs[j], q))
                    hit++;
                if (convs[j]->loop_part > convs[newest]->loop_part)
                    newest = j;
            }
        if (q[0] && !hit)
            continue;
        if (nm == 1)
        {
            if (convs[i] == cur)
                sel = nmap;
            LADD(LR_CHAT, i);
            continue;
        }
        {
            int h = nmap, open = q[0] || lexp_has(gid[i]);
            LADD(LR_GROUP, newest);
            lrows[h].n = nm;
            lrows[h].open = open;
            snprintf(lrows[h].gid, sizeof lrows[h].gid, "%s", gid[i]);
            for (int k = 0; k < nm; k++)
                if (mem[k] == cur)
                    selh = h;
            if (!open)
                continue;
            qsort(mem, (size_t)nm, sizeof(Conv *), cmp_part);
            for (int k = 0; k < nm; k++)
            {
                int ci = 0;
                if (q[0] && !conv_match(mem[k], q))
                    continue;
                while (ci < nconv && convs[ci] != mem[k])
                    ci++;
                if (mem[k] == cur)
                    sel = nmap;
                snprintf(lrows[nmap].gid, sizeof lrows[nmap].gid, "%s", gid[i]);
                LADD(LR_SESS, ci);
            }
        }
    }
#undef LADD
    free(gid);
    free(done);
    free(mem);
    free(q);
    if (sel < 0)
        sel = selh; /* the current chat is a session of a closed task: its header */
    if (sel >= 0)
        SendMessageW(hList, LB_SETCURSEL, (WPARAM)sel, 0);
    if (same && nmap)
    { /* back to where the user was (top 0 stays 0, also when the selection is further down); a top-row chat that is
         gone (deleted) keeps the row number; the list clamps to its last page */
        int t = anchor ? top : 0;
        for (int i = 0; anchor && i < nmap; i++)
            if (lrows[i].c == anchor)
            {
                t = i;
                break;
            }
        if (t >= nmap)
            t = nmap - 1;
        if (!(seen && sel >= 0 && (sel < t || sel >= t + page)))
            SendMessageW(hList, LB_SETTOPINDEX, (WPARAM)t, 0);
    }
    if (g_lhot >= nmap)
        g_lhot = -1;
    if (g_lanchor >= nmap)
        g_lanchor = -1;
    SendMessageW(hList, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(hList, NULL, FALSE);
}
static void select_conv(Conv *c)
{
    cur = c;
    if (c && conv_in_loop(c) && c->loop_next[0] && conv_find_id(c->loop_next))
        lexp_set(conv_gid(c), 1); /* an earlier session (a link, a deletion): show where it is */
    refresh_list();
    render_switch(); /* render.h: at once, or behind the loading overlay */
}
/* the speed / token line and the gauge described the previous chat: clear them (not while a reply streams) */
static void stats_reset(void)
{
    if (!busy)
        set_status("");
    InvalidateRect(hMain, &rcGauge, FALSE);
}
static void new_chat(void)
{
    if (busy)
        return;
    Conv *c = conv_new();
    convs_add(c);
    select_conv(c);
    stats_reset();
    SetFocus(hInput);
}

/* ---------- row geometry (drawing and hit tests share it) ---------- */
typedef struct
{
    RECT pill, box, chev, del, text;
    int boxon, chevon;
} LGeo;
static void list_geo(int row, const RECT *r, LGeo *g)
{
    int x;
    memset(g, 0, sizeof *g);
    SetRect(&g->pill, r->left + 6, r->top + 2, r->right - 6, r->bottom - 2);
    x = g->pill.left + 14 + (row >= 0 && row < nmap && lrows[row].kind == LR_SESS ? 16 : 0);
    g->boxon = marks_count() > 0;
    if (g->boxon)
    {
        int cy = (r->top + r->bottom) / 2;
        SetRect(&g->box, x, cy - 7, x + 14, cy + 7);
        x += 22;
    }
    if (row >= 0 && row < nmap && lrows[row].kind == LR_GROUP)
    {
        g->chevon = 1;
        SetRect(&g->chev, x - 4, g->pill.top, x + 16, g->pill.bottom);
        x += 18;
    }
    SetRect(&g->del, g->pill.right - 30, g->pill.top + 6, g->pill.right - 6, g->pill.bottom - 6);
    SetRect(&g->text, x, g->pill.top, g->pill.right - 10, g->pill.bottom);
}
/* the row and zone at a point of the list's client area (-1: none) */
static int list_hit(int x, int y, int *zone)
{
    RECT r;
    LGeo g;
    POINT p = {x, y};
    DWORD it = (DWORD)SendMessageW(hList, LB_ITEMFROMPOINT, 0, MAKELPARAM(x, y));
    int row = (int)LOWORD(it);
    *zone = LZ_BODY;
    if (HIWORD(it) || row < 0 || row >= nmap || SendMessageW(hList, LB_GETITEMRECT, (WPARAM)row, (LPARAM)&r) == LB_ERR)
        return -1;
    list_geo(row, &r, &g);
    if (PtInRect(&g.del, p))
        *zone = LZ_DEL;
    else if (g.boxon && p.x < g.box.right + 4)
        *zone = LZ_BOX;
    else if (g.chevon && p.x < g.chev.right)
        *zone = LZ_CHEVRON;
    return row;
}
static COLORREF act_pulse(COLORREF bg);  /* actions.h: the working chat's pulsing bar */
static int conv_working(const Conv *c);  /* actions.h */
static void draw_list_item(DRAWITEMSTRUCT *d)
{
    HDC dc = d->hDC;
    RECT r = d->rcItem;
    LGeo g;
    Conv *c;
    LRow *lr;
    int sel, hot, mk, cur_in = 0;
    wchar_t *w;
    char name[600], right[80] = "";
    FillRect(dc, &r, hbrPanel);
    if ((int)d->itemID < 0 || (int)d->itemID >= nmap)
        return;
    c = convs[lmap[d->itemID]];
    lr = &lrows[d->itemID];
    list_geo((int)d->itemID, &r, &g);
    sel = (d->itemState & ODS_SELECTED) != 0;
    hot = (int)d->itemID == g_lhot;
    mk = row_marked((int)d->itemID);
    if (lr->kind == LR_GROUP && cur && conv_in_loop(cur) && !strcmp(conv_gid(cur), lr->gid))
        cur_in = cur->loop_part ? cur->loop_part : 1;
    if (mk == 1)
        rrect(dc, &g.pill, 12, blend(cPanel, cAccent, 22), blend(cPanel, cAccent, 45));
    else if (sel)
        rrect(dc, &g.pill, 12, cSurf, cSurf);
    else if (hot)
        rrect(dc, &g.pill, 12, blend(cPanel, cSurf, 55), blend(cPanel, cSurf, 55));
    if (sel || conv_working(c))
    { /* the accent bar; it pulses on the chat that is working (actions.h list_pulse_paint animates it) */
        RECT bar = {g.pill.left + 2, g.pill.top + 9, g.pill.left + 5, g.pill.bottom - 9};
        COLORREF bg = mk == 1 ? blend(cPanel, cAccent, 22) : sel ? cSurf : hot ? blend(cPanel, cSurf, 55) : cPanel;
        HBRUSH ab = CreateSolidBrush(conv_working(c) ? act_pulse(bg) : cAccent);
        FillRect(dc, &bar, ab);
        DeleteObject(ab);
    }
    SetBkMode(dc, TRANSPARENT);
    SelectObject(dc, hFont);
    if (g.boxon)
    {
        rrect(dc, &g.box, 4, mk == 1 ? cAccent : mk == 2 ? blend(cPanel, cAccent, 50) : cPanel, mk ? cAccent : cDim);
        if (mk == 1)
        {
            SetTextColor(dc, RGB(255, 255, 255));
            DrawTextW(dc, L"\x2713", 1, &g.box, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
    }
    if (g.chevon)
    {
        SetTextColor(dc, cDim);
        DrawTextW(dc, lr->open ? L"\x25BE" : L"\x25B8", 1, &g.chev, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    if (lr->kind == LR_GROUP)
    {
        conv_base_name(c->name, name, sizeof name);
        if (cur_in && !lr->open && cur != c) /* an earlier session is open: which one (numbers may have gaps) */
            snprintf(right, sizeof right, "session %d", cur_in);
        else
            snprintf(right, sizeof right, "%d sessions", lr->n);
    }
    else if (lr->kind == LR_SESS)
        snprintf(name, sizeof name, "Session %d%s", c->loop_part ? c->loop_part : 1, c->loop_next[0] && conv_find_id(c->loop_next) ? "" : " (latest)");
    else
        snprintf(name, sizeof name, "%s", c->name);
    if (lr->kind != LR_GROUP && conv_in_loop(c))
    { /* the [n] flag */
        wchar_t fl[16];
        RECT fr = g.text;
        SIZE sz;
        _snwprintf(fl, 16, L"[%d]", c->loop_part ? c->loop_part : 1);
        SetTextColor(dc, cAccent);
        DrawTextW(dc, fl, -1, &fr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        GetTextExtentPoint32W(dc, fl, (int)wcslen(fl), &sz);
        g.text.left += sz.cx + 6;
    }
    if (hot)
    { /* delete button */
        if (g_lhotz == LZ_DEL)
            rrect(dc, &g.del, 8, blend(cPanel, cErr, 25), blend(cPanel, cErr, 25));
        SetTextColor(dc, g_lhotz == LZ_DEL ? cErr : cDim);
        DrawTextW(dc, L"\x2715", 1, &g.del, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        g.text.right = g.del.left - 4;
    }
    if (right[0])
    {
        wchar_t *rw = w_from(right);
        SIZE sz;
        RECT rr = g.text;
        SelectObject(dc, hFontS);
        GetTextExtentPoint32W(dc, rw, (int)wcslen(rw), &sz);
        SetTextColor(dc, cDim);
        DrawTextW(dc, rw, -1, &rr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        g.text.right -= sz.cx + 8;
        free(rw);
        SelectObject(dc, hFont);
    }
    w = w_from(name);
    SetTextColor(dc, sel || mk == 1 ? cFg : cDim);
    DrawTextW(dc, w, -1, &g.text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    free(w);
}

#endif /* LLAMAC_CONV_LIST_H */
