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
static void lt_hide(void);      /* conv_ui.h: the row tooltip */

/* The current chat's row (a task's header when the chat is one of its sessions) is taller and shows a stats line:
   work time and tokens in / out. It grows and shrinks over LX_MS (at once when Windows animations are off). The
   list is LBS_OWNERDRAWVARIABLE: WM_MEASUREITEM asks row_h at every rebuild, lx_apply sets the heights while the
   animation runs. Rows are keyed by chat id or task id, not by number: the list is rebuilt often. */
#define LROW_H 40     /* a row */
#define LROW_XH 22    /* what the current chat's row adds: its stats line */
#define LX_MS 160     /* grow / shrink time */
#define LX_TIMER 0x4C58 /* hList timers: the animation frames (15 ms) and */
#define LX_SEC 0x4C59   /* the stats line's clock (1 s) */
typedef struct
{
    char key[48]; /* lx_key; "" = none */
    int from, to; /* extra height */
    ULONGLONG t0; /* start (0 = finished: `to`) */
} LxAnim;
static LxAnim g_lx[2]; /* [0] the current chat's row (growing or grown), [1] the row it left (shrinking) */
static int g_lx_timer, g_lx_sec;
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
    UFind f;
    ufind_init(&f, q);
    if (ufind(&f, c->name, strlen(c->name), NULL, NULL))
        return 1;
    for (int i = 0; i < c->cnt; i++)
        if (c->n[i].content && ufind(&f, c->n[i].content, strlen(c->n[i].content), NULL, NULL))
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
    GetClientRect(hList, &cr);
    return cr.bottom / LROW_H > 1 ? cr.bottom / LROW_H : 1;
}

/* ---------- the current chat's taller row ---------- */
static void lx_key(int row, char *k, size_t n)
{
    if (row < 0 || row >= nmap)
        k[0] = 0;
    else if (lrows[row].kind == LR_GROUP)
        snprintf(k, n, "g%s", lrows[row].gid);
    else
        snprintf(k, n, "c%s", convs[lmap[row]]->id);
}
static int lx_h(const LxAnim *a, ULONGLONG now)
{
    double p, e;
    if (!a->key[0])
        return 0;
    if (!a->t0)
        return a->to;
    p = (double)(now - a->t0) / LX_MS;
    if (p >= 1)
        return a->to;
    e = 1 - (1 - p) * (1 - p) * (1 - p); /* ease-out */
    return a->from + (int)((a->to - a->from) * e + (a->to > a->from ? 0.5 : -0.5));
}
/* extra height of a row now (0 = a plain row) */
static int row_xh(int row)
{
    char k[48];
    ULONGLONG now = GetTickCount64();
    lx_key(row, k, sizeof k);
    for (int i = 0; k[0] && i < 2; i++)
        if (!strcmp(k, g_lx[i].key))
            return lx_h(&g_lx[i], now);
    return 0;
}
static int row_is_cur(int row) /* the current chat's row (grown or growing) */
{
    char k[48];
    lx_key(row, k, sizeof k);
    return k[0] && !strcmp(k, g_lx[0].key);
}
static int row_h(int row) { return LROW_H + row_xh(row); }
/* the list's rows in place, and the strip under the last one (rows got shorter: nothing else paints it) */
static void list_inval_all(void)
{
    RECT r, cr;
    GetClientRect(hList, &cr);
    InvalidateRect(hList, NULL, FALSE);
    if (nmap && SendMessageW(hList, LB_GETITEMRECT, (WPARAM)(nmap - 1), (LPARAM)&r) != LB_ERR && r.bottom < cr.bottom)
    {
        cr.top = r.bottom > 0 ? r.bottom : 0;
        InvalidateRect(hList, &cr, TRUE);
    }
    else if (!nmap)
        InvalidateRect(hList, NULL, TRUE);
}
/* gives every row its height now; 1 = one changed */
static int lx_apply(void)
{
    int ch = 0;
    for (int i = 0; i < nmap; i++)
    {
        int h = row_h(i);
        if ((int)SendMessageW(hList, LB_GETITEMHEIGHT, (WPARAM)i, 0) != h)
        {
            SendMessageW(hList, LB_SETITEMHEIGHT, (WPARAM)i, h);
            ch = 1;
        }
    }
    if (ch)
        list_inval_all();
    return ch;
}
/* timer LX_TIMER */
static void lx_tick(void)
{
    ULONGLONG now = GetTickCount64();
    lx_apply();
    for (int i = 0; i < 2; i++)
        if (g_lx[i].t0 && now - g_lx[i].t0 >= LX_MS)
            g_lx[i].t0 = 0;
    if (!g_lx[0].t0 && !g_lx[1].t0)
    {
        g_lx[1].key[0] = 0; /* shrunk: a plain row again */
        KillTimer(hList, LX_TIMER);
        g_lx_timer = 0;
    }
}
static int lx_motion(void)
{
    BOOL on = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0);
    return on != FALSE;
}
/* the current chat's row is now `key` ("" = not listed, e.g. a search left it out) */
static void lx_set(const char *key)
{
    ULONGLONG now = GetTickCount64();
    int h0, hk;
    if (!strcmp(key, g_lx[0].key))
    { /* the same row; after a rebuild its height must still match (a measure that missed it would stay) */
        lx_apply();
        return;
    }
    h0 = lx_h(&g_lx[0], now);
    hk = !strcmp(key, g_lx[1].key) ? lx_h(&g_lx[1], now) : 0; /* back to the row that is still shrinking */
    g_lx[1] = g_lx[0];
    g_lx[1].from = h0;
    g_lx[1].to = 0;
    g_lx[1].t0 = now;
    snprintf(g_lx[0].key, sizeof g_lx[0].key, "%s", key);
    g_lx[0].from = hk;
    g_lx[0].to = LROW_XH;
    g_lx[0].t0 = now;
    if (!lx_motion())
    {
        g_lx[0].t0 = 0;
        g_lx[1].key[0] = 0;
    }
    lx_apply();
    if ((g_lx[0].t0 || g_lx[1].t0) && !g_lx_timer)
        g_lx_timer = (int)SetTimer(hList, LX_TIMER, 15, NULL);
}
/* the stats line's clock: from a request's start (actions.h start_gen_px) until no request runs (lx_sec_tick) */
static void lx_sec_start(void)
{
    if (!g_lx_sec && hList)
        g_lx_sec = (int)SetTimer(hList, LX_SEC, 1000, NULL);
}
/* the current chat's row grows: its task's header when it is a session of one. After every rebuild and when a click
   picks another chat (main_window.h LBN_SELCHANGE: no rebuild) */
static void lx_follow(void)
{
    char k[48] = "";
    for (int i = 0; cur && i < nmap && !k[0]; i++)
        if ((lrows[i].kind == LR_GROUP && conv_in_loop(cur) && !strcmp(lrows[i].gid, conv_gid(cur))) ||
            (lrows[i].kind == LR_CHAT && convs[lmap[i]] == cur))
            lx_key(i, k, sizeof k);
    lx_set(k);
}
/* what a row's chats used, without the running request; *hasgen = genConv is one of them */
static void row_use_base(int row, ConvUse *u, int *nchats, int *hasgen)
{
    Conv **v;
    int n = row_convs(row, &v);
    memset(u, 0, sizeof *u);
    *hasgen = 0;
    for (int i = 0; i < n; i++)
    {
        conv_use_add(v[i], u);
        if (v[i] == genConv)
            *hasgen = 1;
    }
    if (nchats)
        *nchats = n;
    free(v);
}
static int req_running(void) { return g_gen_live && g_req_t0; } /* a chat request runs: its work time counts */
/* what a row's chats used; the running request counts while it runs (the tooltip) */
static void row_use(int row, ConvUse *u, int *nchats)
{
    int hg;
    row_use_base(row, u, nchats, &hg);
    if (hg && req_running())
        u->ms += (long long)(GetTickCount64() - g_req_t0);
}
/* The stats line repaints on every animation frame (15 ms) and every second while a request runs; a big LlamaC Loop
   task is thousands of nodes. Its sums are kept per row key until g_use_gen changes: refresh_list (every rebuild),
   done_measure (counts added to a reply) and start_gen_px (another working chat). */
static unsigned g_use_gen = 1;
static struct
{
    char key[48];
    unsigned gen;
    int hasgen;
    ConvUse u; /* model left NULL: it points into a chat */
} g_use_c;
static void use_touch(void) { g_use_gen++; }
/* row_use for the stats line; 1 = the row's work time is counting now */
static int row_use_cached(int row, ConvUse *u)
{
    char k[48];
    lx_key(row, k, sizeof k);
    if (!k[0] || g_use_c.gen != g_use_gen || strcmp(k, g_use_c.key))
    {
        row_use_base(row, &g_use_c.u, NULL, &g_use_c.hasgen);
        g_use_c.u.model = NULL;
        snprintf(g_use_c.key, sizeof g_use_c.key, "%s", k);
        g_use_c.gen = g_use_gen;
    }
    *u = g_use_c.u;
    if (g_use_c.hasgen && req_running())
    {
        u->ms += (long long)(GetTickCount64() - g_req_t0);
        return 1;
    }
    return 0;
}
static int row_live(int row) /* the row's work time is counting */
{
    ConvUse u;
    return req_running() && genConv && row_use_cached(row, &u);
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
    lt_hide(); /* its row number may mean another chat now */
    use_touch(); /* chats added, deleted, or a reply finished: the stats line sums again */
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
        lmap[nmap] = (ci_);                                                  \
        lrows[nmap].kind = (kind_);                                          \
        lrows[nmap].c = convs[ci_];                                          \
        nmap++; /* first: WM_MEASUREITEM asks row_h(nmap - 1) */             \
        SendMessageW(hList, LB_ADDSTRING, 0, (LPARAM)L"");                   \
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
            lrows[h].n = nm; /* before LADD: WM_MEASUREITEM keys the row by its gid (row_h) */
            lrows[h].open = open;
            snprintf(lrows[h].gid, sizeof lrows[h].gid, "%s", gid[i]);
            LADD(LR_GROUP, newest);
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
    lx_follow();
    SendMessageW(hList, WM_SETREDRAW, TRUE, 0);
    list_inval_all();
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
    RECT pill, box, chev, del, text, stats; /* stats: the current chat's second line (xh > 0) */
    int boxon, chevon, xh;
} LGeo;
static void list_geo(int row, const RECT *r, LGeo *g)
{
    int x, bandb, cy;
    memset(g, 0, sizeof *g);
    g->xh = r->bottom - r->top - LROW_H;
    if (g->xh < 0)
        g->xh = 0;
    bandb = r->top + LROW_H - 2 - g->xh * 6 / LROW_XH; /* the name's band moves up a little as the row grows */
    cy = (r->top + 2 + bandb) / 2;
    SetRect(&g->pill, r->left + 6, r->top + 2, r->right - 6, r->bottom - 2);
    x = g->pill.left + 14 + (row >= 0 && row < nmap && lrows[row].kind == LR_SESS ? 16 : 0);
    g->boxon = marks_count() > 0;
    if (g->boxon)
    {
        SetRect(&g->box, x, cy - 7, x + 14, cy + 7);
        x += 22;
    }
    if (row >= 0 && row < nmap && lrows[row].kind == LR_GROUP)
    {
        g->chevon = 1;
        SetRect(&g->chev, x - 4, g->pill.top, x + 16, bandb);
        x += 18;
    }
    SetRect(&g->del, g->pill.right - 30, cy - 12, g->pill.right - 6, cy + 12);
    SetRect(&g->text, x, g->pill.top, g->pill.right - 10, bandb);
    SetRect(&g->stats, x, bandb - 4, g->pill.right - 10, bandb + 16);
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
/* a row's background (mk: row_marked); the current chat's task header gets a light one while not selected */
static COLORREF row_bg(int row, int sel, int mk)
{
    return mk == 1 ? blend(cPanel, cAccent, 22) : sel ? cSurf : row == g_lhot ? blend(cPanel, cSurf, 55) : row_is_cur(row) ? blend(cPanel, cSurf, 40) : cPanel;
}
/* the current chat's stats line: work time, tokens in / out (a task: all its sessions) */
static void draw_row_stats(HDC dc, int row, const LGeo *g, COLORREF bg)
{
    ConvUse u;
    char a[32], b[32], c[32], t[128];
    wchar_t *w;
    int sv;
    if (g->xh < 4)
        return;
    row_use_cached(row, &u);
    if (!u.ms && !u.tin && !u.tout)
        snprintf(t, sizeof t, "No usage recorded yet");
    else
    {
        fmt_dur(u.ms, a, sizeof a);
        fmt_tok(u.tin, b, sizeof b);
        fmt_tok(u.tout, c, sizeof c);
        snprintf(t, sizeof t, "%s   \xC2\xB7   \xE2\x86\x91 %s in   \xE2\x86\x93 %s out", a, b, c);
    }
    w = w_from(t);
    sv = SaveDC(dc);
    IntersectClipRect(dc, g->pill.left, g->pill.top, g->pill.right, g->pill.bottom - 1); /* revealed as it grows */
    SelectObject(dc, hFontS);
    SetTextColor(dc, blend(bg, cDim, g->xh >= LROW_XH ? 100 : g->xh * 100 / LROW_XH)); /* and faded in */
    DrawTextW(dc, w, -1, (RECT *)&g->stats, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    RestoreDC(dc, sv);
    free(w);
}
static int conv_working(const Conv *c);  /* actions.h */
static void draw_list_item(DRAWITEMSTRUCT *d)
{
    HDC dc = d->hDC;
    RECT r = d->rcItem;
    LGeo g;
    Conv *c;
    LRow *lr;
    int sel, hot, mk, cur_in = 0;
    COLORREF bg;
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
    bg = row_bg((int)d->itemID, sel, mk);
    if (mk == 1)
        rrect(dc, &g.pill, 12, bg, blend(cPanel, cAccent, 45));
    else if (bg != cPanel)
        rrect(dc, &g.pill, 12, bg, bg);
    if (sel || conv_working(c))
    { /* the accent bar; it pulses on the chat that is working (actions.h list_pulse_paint animates it) */
        RECT bar = {g.pill.left + 2, g.pill.top + 9, g.pill.left + 5, g.pill.bottom - 9};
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
    SetTextColor(dc, sel || mk == 1 || g.xh ? cFg : cDim);
    DrawTextW(dc, w, -1, &g.text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    free(w);
    if (g.xh)
        draw_row_stats(dc, (int)d->itemID, &g, bg);
}

#endif /* LLAMAC_CONV_LIST_H */
