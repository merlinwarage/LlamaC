/* toolview.h - how tool calls look in the chat: one line per call (a verb, its target, a live status), and the
   diff card of a file change (Node.diff, made by tools_fs.h fs_snap_diff when the tool ran) */
#ifndef LLAMAC_TOOLVIEW_H
#define LLAMAC_TOOLVIEW_H

static COLORREF blend(COLORREF a, COLORREF b, int pct); /* render.h */
static COLORREF tv_green(void) { return G.dark ? RGB(74, 222, 128) : RGB(22, 163, 74); }
static COLORREF tv_red(void) { return G.dark ? RGB(248, 113, 113) : RGB(220, 38, 38); }
static COLORREF tv_amber(void) { return G.dark ? RGB(251, 191, 36) : RGB(217, 119, 6); }

/* ---------- per-call state from the runner (tools.h tool_state_post, MSG_TOOLSTATE) ----------
   Results reach the chat only when the whole round has finished (the verify command is added to the last change),
   so the runner reports each call's start and end separately. Memory only: a ring of the latest calls. */
typedef struct
{
    char id[64];
    char st; /* 's' running, 'o' done, 'x' error, 'd' denied */
    double t0, t1;
    char prog[120]; /* what a running agent call does now ("p\tid\ttext"), shown after its time */
    const Conv *c; /* the chat and assistant message it ran for: a server may reuse ids ("0", "1" in every reply), */
    int node;      /* another message's call must not show this state */
} TState;
#define TSTATE_MAX 256
static TState g_ts[TSTATE_MAX];
static int g_ts_n, g_ts_pos;
static TState *tstate_find(const char *id, const Conv *c, int node)
{
    if (!id || !*id || !c)
        return NULL; /* no chat (deleted: conv_delete clears its entries to NULL) */
    for (int i = 0; i < g_ts_n; i++)
        if (g_ts[i].c == c && g_ts[i].node == node && !strcmp(g_ts[i].id, id))
            return &g_ts[i];
    return NULL;
}
static void tstate_note(const char *msg)
{
    char id[64];
    const char *t = strchr(msg, '\t'), *e;
    TState *s;
    size_t n;
    if (!t)
        return;
    e = strchr(t + 1, '\t');
    n = e ? (size_t)(e - t - 1) : strlen(t + 1);
    if (n >= sizeof id)
        n = sizeof id - 1;
    memcpy(id, t + 1, n);
    id[n] = 0;
    s = tstate_find(id, genConv, genNode); /* the runner works for the message being generated */
    if (msg[0] == 's')
    {
        if (!s)
        {
            s = &g_ts[g_ts_pos];
            g_ts_pos = (g_ts_pos + 1) % TSTATE_MAX;
            if (g_ts_n < TSTATE_MAX)
                g_ts_n++;
            snprintf(s->id, sizeof s->id, "%s", id);
            s->c = genConv;
            s->node = genNode;
        }
        s->st = 's';
        s->t0 = qpc_ms();
        s->t1 = 0;
        s->prog[0] = 0;
    }
    else if (msg[0] == 'p' && s && e && s->st == 's')
    { /* research.h ag_prog: one line, cut at a character boundary */
        size_t L = tx_cut(e + 1, strlen(e + 1), sizeof s->prog - 1);
        memcpy(s->prog, e + 1, L);
        s->prog[L] = 0;
        for (char *q = s->prog; *q; q++)
            if (*q == '\n' || *q == '\r' || *q == '\t')
                *q = ' ';
    }
    else if (msg[0] == 'e' && s && e)
    {
        s->st = e[1] ? e[1] : 'o';
        s->t1 = qpc_ms();
    }
}

/* ---------- a call's label: verb, target, detail ---------- */
static void tv_val(SB *o, const char *s, size_t cap)
{ /* one line of a value, cut to cap bytes with an ellipsis */
    size_t n = 0, k;
    if (!s)
        return;
    while (*s == ' ' || *s == '\n' || *s == '\r' || *s == '\t')
        s++;
    while (s[n] && s[n] != '\n' && s[n] != '\r')
        n++;
    k = tx_cut(s, n, cap);
    for (size_t i = 0; i < k; i++)
        sb_putc(o, s[i] == '\t' ? ' ' : s[i]);
    if (k < n || s[n])
        sb_puts(o, "\xE2\x80\xA6");
}
static const char *tv_s(J *a, const char *k) { return j_str(j_get(a, k)); }
static int tv_n(J *a, const char *k, int def)
{
    J *v = j_get(a, k);
    if (v && v->t == J_NUM)
        return (int)v->num;
    if (v && v->t == J_STR && v->str && *v->str)
        return atoi(v->str);
    return def;
}
/* verb (a short word), target (path, pattern, command: shown in the code font) and a dim detail */
static void tv_label(const char *nm, J *a, SB *verb, SB *tgt, SB *det)
{
    static const struct
    {
        const char *tool, *verb, *key;
    } T[] = {
        {"list_directory", "List", "path"}, {"glob", "Glob", "pattern"}, {"find_symbol", "Find", "name"},
        {"summarize_file", "Summarize", "path"}, {"edit_file", "Edit", "path"}, {"delete_file", "Delete", "path"},
        {"create_directory", "New folder", "path"}, {"run_command", "Run", "command"}, {"agent", "Agent", "task"}, {"research", "Research", "task"},
        {"read_guide", "Guide", "name"}, {"use_skill", "Skill", "name"}, {"ask_user", "Ask", "question"},
        {"screenshot", "Screenshot", "window"}, {"save_note", "Note", "text"}, {"memory_save", "Remember", "text"},
        {"memory_search", "Recall", "query"}, {"memory_list", "Memories", "category"}, {"memory_delete", "Forget", "id"},
        {"get_datetime", "Date & time", ""}, {"update_plan", "Plan", ""}, {"system_info", "System info", ""}, {"mcp_tools", "MCP tools", "server"},
    };
    if (!nm)
        nm = "?";
    if (!strcmp(nm, "agent") && tv_s(a, "kind") && !strcmp(tv_s(a, "kind"), "critique"))
    { /* the self-check (setting critique): its task holds the whole answer, not worth a line */
        sb_puts(verb, "Self-check");
        sb_puts(det, "a helper agent checks the answer above");
        return;
    }
    if (!strcmp(nm, "agent") && tv_s(a, "kind") && !strcmp(tv_s(a, "kind"), CRIT_KIND_CODE))
    { /* the self-check of a turn that changed files */
        sb_puts(verb, "Self-check");
        sb_puts(det, "a helper agent reviews the file changes above");
        return;
    }
    if (!strcmp(nm, "read_file"))
    {
        int off = tv_n(a, "offset", 0), lim = tv_n(a, "limit", 0);
        sb_puts(verb, "Read");
        tv_val(tgt, tv_s(a, "path"), 160);
        if (off > 0 || lim > 0)
        {
            if (off < 1)
                off = 1;
            if (lim > 0)
                sb_printf(det, "lines %d\xE2\x80\x93%d", off, off + lim - 1);
            else
                sb_printf(det, "from line %d", off);
        }
        return;
    }
    if (!strcmp(nm, "find_symbol") && !(tv_s(a, "name") && *tv_s(a, "name")))
    { /* without a name: the outline of a file or folder */
        const char *pth = tv_s(a, "path");
        sb_puts(verb, "Outline");
        tv_val(tgt, pth && *pth ? pth : ".", 160);
        return;
    }
    if (!strcmp(nm, "grep") || !strcmp(nm, "search_files"))
    {
        const char *pat = tv_s(a, "pattern"), *q = tv_s(a, "query"), *pth = tv_s(a, "path"), *inc = tv_s(a, "include");
        sb_puts(verb, !strcmp(nm, "grep") ? "Grep" : "Search");
        tv_val(tgt, pat ? pat : q, 100);
        if (pat && q && *q)
        {
            sb_puts(det, "containing \"");
            tv_val(det, q, 60);
            sb_puts(det, "\" ");
        }
        if (pth && *pth && strcmp(pth, "."))
        {
            sb_puts(det, "in ");
            tv_val(det, pth, 80);
        }
        if (inc && *inc)
        {
            sb_puts(det, det->n ? ", " : "");
            tv_val(det, inc, 40);
        }
        return;
    }
    if (!strcmp(nm, "write_file"))
    {
        J *ap = j_get(a, "append");
        sb_puts(verb, ap && ap->num != 0 ? "Append" : "Write");
        tv_val(tgt, tv_s(a, "path"), 160);
        return;
    }
    if (!strcmp(nm, "multi_edit"))
    {
        J *ed = j_get(a, "edits");
        int k = 0;
        for (J *c = ed && ed->t == J_ARR ? ed->child : NULL; c; c = c->next)
            k++;
        sb_puts(verb, "Edit");
        tv_val(tgt, tv_s(a, "path"), 160);
        if (k)
            sb_printf(det, "%d edit%s", k, k > 1 ? "s" : "");
        return;
    }
    if (!strcmp(nm, "copy_lines") || !strcmp(nm, "compare_lines"))
    {
        int s = tv_n(a, "start", 0), e = tv_n(a, "end", 0);
        J *mv = j_get(a, "move");
        sb_puts(verb, nm[1] == 'o' && nm[2] == 'p' ? (mv && mv->num != 0 ? "Move" : "Copy") : "Compare");
        tv_val(tgt, tv_s(a, "from"), 120);
        if (s > 0 && e >= s)
            sb_printf(det, "lines %d\xE2\x80\x93%d ", s, e);
        if (tv_s(a, "to"))
        {
            sb_puts(det, nm[1] == 'o' && nm[2] == 'p' ? "\xE2\x86\x92 " : "with ");
            tv_val(det, tv_s(a, "to"), 100);
        }
        return;
    }
    if (!strcmp(nm, "move_path"))
    {
        sb_puts(verb, "Move");
        tv_val(tgt, tv_s(a, "from"), 120);
        sb_puts(det, "\xE2\x86\x92 ");
        tv_val(det, tv_s(a, "to"), 120);
        return;
    }
    if (!strcmp(nm, "run_command"))
    {
        const char *cw = tv_s(a, "cwd");
        sb_puts(verb, "Run");
        tv_val(tgt, tv_s(a, "command"), 160);
        if (cw && *cw && strcmp(cw, "."))
        {
            sb_puts(det, "in ");
            tv_val(det, cw, 60);
        }
        return;
    }
    if (!strcmp(nm, "mcp_call"))
    {
        sb_puts(verb, "MCP");
        tv_val(tgt, tv_s(a, "tool"), 80);
        if (tv_s(a, "server"))
        {
            sb_puts(det, "on ");
            tv_val(det, tv_s(a, "server"), 60);
        }
        return;
    }
    if (!strcmp(nm, "read_note"))
    {
        sb_puts(verb, "Read notes");
        return;
    }
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++)
        if (!strcmp(nm, T[i].tool))
        {
            sb_puts(verb, T[i].verb);
            if (*T[i].key)
                tv_val(tgt, tv_s(a, T[i].key), 160);
            return;
        }
    {
        const char *u = strstr(nm, "__");
        SB args = {0};
        if (u && u > nm)
        { /* an MCP tool: server__tool */
            sb_add(verb, u + 2, tx_cut(u + 2, strlen(u + 2), 40));
            sb_puts(det, "on ");
            sb_add(det, nm, (size_t)(u - nm) > 40 ? 40 : (size_t)(u - nm));
        }
        else
            sb_add(verb, nm, tx_cut(nm, strlen(nm), 40));
        if (a)
            j_dump(&args, a);
        if (args.n > 2)
            tv_val(tgt, sbs(&args), 120);
        free(args.p);
    }
}

/* ---------- tool call lines ----------
   "  [status]  [ Verb ]  target  detail   [time]". While a call runs, the status glyph spins, a highlight sweeps over
   the target and the time counts up (main timer 6, actions.h act_tick -> tanim_tick). Every live edit replaces text
   with text of the SAME length, so no offset recorded elsewhere (links, folds, g_rd, fades) moves. */
#define TV_SLOT 10  /* characters kept for the time at the end of a live line: 3 blanks + "10m 05s" */
#define TV_PSLOT 72 /* characters kept after it for what a running agent call does (TState.prog) */
typedef struct
{
    LONG g, ta, tb, ts; /* status glyph, target range, time slot */
    LONG ps;            /* progress slot (agent calls), -1 = none */
    unsigned ph;        /* hash of the progress text shown in it */
    int node;           /* the assistant message of the call */
    char id[64];
    char last;          /* state shown last */
    int fin;
} TAnim;
static TAnim *g_ta;
static int g_nta, g_capta;
static const int *g_rpath; /* render_node: the path, so a call finds its result below it */
static int g_rpi, g_rpn;
static void tanim_clear(void) { g_nta = 0; }
static void tanim_trunc(LONG off)
{ /* render_all re-renders from off: entries there are gone */
    while (g_nta > 0 && g_ta[g_nta - 1].g >= off)
        g_nta--;
}
/* the result node of call id below path index i (NULL = none yet) */
static Node *tv_result(const char *id)
{
    if (!cur || !g_rpath || !id || !*id)
        return NULL;
    for (int k = g_rpi + 1; k < g_rpn && k <= g_rpi + 96; k++)
    {
        Node *m = &cur->n[g_rpath[k]];
        if (m->role == ROLE_TOOL && m->tcid && !strcmp(m->tcid, id))
            return m;
        if (m->role == ROLE_USER && turn_start(m))
            break;
    }
    return NULL;
}
static char tv_res_state(const char *res)
{
    if (!res)
        return 'o';
    if (!strncmp(res, "The user denied", 15))
        return 'd';
    if (!strncmp(res, "Error", 5) || !strncmp(res, "Not run", 7))
        return 'x';
    return 'o';
}
/* state of a call: 'p' waiting, 's' running, 'o' / 'x' / 'd' ended, '-' never ran (stopped) */
static int tv_rnode(void) { return g_rpath ? g_rpath[g_rpi] : -1; } /* the message whose calls are rendered */
static char tv_state(const char *id, int live, double *ms)
{
    TState *s = tstate_find(id, cur, tv_rnode());
    Node *r = tv_result(id);
    *ms = s && s->t1 > s->t0 ? s->t1 - s->t0 : -1;
    if (s && s->st != 's')
        return s->st;
    if (r)
        return tv_res_state(r->content);
    if (s && live)
        return 's';
    return live ? 'p' : '-';
}
static void tv_time(char *b, size_t n, double ms)
{
    if (ms < 50)
        b[0] = 0; /* unknown, or too quick to be worth a number */
    else if (ms < 10000)
        snprintf(b, n, "%.1fs", ms / 1000.0);
    else if (ms < 60000)
        snprintf(b, n, "%.0fs", ms / 1000.0);
    else
        snprintf(b, n, "%dm %02ds", (int)(ms / 60000), (int)(ms / 1000) % 60);
}
static const wchar_t TV_SPIN[] = L"\x2722\x2733\x2736\x273B\x273D\x273B\x2736\x2733"; /* as the Thinking header */
static wchar_t tv_glyph(char st, int frame)
{
    switch (st)
    {
    case 'o':
        return 0x2713; /* check mark */
    case 'x':
        return 0x2717; /* ballot x */
    case 'd':
        return 0x2298; /* circled slash */
    case 's':
        return TV_SPIN[frame % 8];
    case 'p':
        return 0x25CB; /* white circle */
    default:
        return 0x2013; /* en dash */
    }
}
static COLORREF tv_gcol(char st, int frame)
{
    int tri = frame % 12 < 6 ? frame % 12 : 12 - frame % 12;
    return st == 'o' ? tv_green() : st == 'x' ? tv_red() : st == 'd' ? tv_amber() : st == 's' ? blend(cDim, cAccent, 45 + tri * 55 / 6)
                                                                                                    : cDim;
}
static void tv_add_w(const wchar_t *w, COLORREF col, DWORD eff, const wchar_t *face)
{
    char b[16];
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, b, sizeof b, NULL, NULL);
    if (n > 1)
        re_add(b, (size_t)(n - 1), col, eff, face);
}
/* one call line; live = the calls of the message being generated (may still run) */
static void tv_call_line(const char *id, const char *nm, J *a, int live, const char *extra)
{
    SB v = {0}, t = {0}, d = {0};
    double ms;
    char st = tv_state(id, live, &ms), tm[24];
    wchar_t gw[2] = {tv_glyph(st, 0), 0};
    LONG g, ta = -1, tb = -1, ts = -1, ps = -1;
    COLORREF pill = blend(cBg, cAccent, G.dark ? 22 : 12);
    tv_label(nm, a, &v, &t, &d);
    if (extra)
    {
        if (d.n)
            sb_puts(&d, "  ");
        sb_puts(&d, extra);
    }
    re_add("  ", 2, cDim, 0, FACE);
    re_track = 1;
    tv_add_w(gw, tv_gcol(st, 0), CFE_BOLD, L"Segoe UI Symbol");
    re_track = 0;
    g = re_s;
    re_add("  ", 2, cDim, 0, FACE);
    re_bg = pill;
    re_add(" ", 1, cAccent, 0, FACE);
    re_add(sbs(&v), v.n, G.dark ? blend(cAccent, cFg, 45) : cAccent, CFE_BOLD, FACE);
    re_add(" ", 1, cAccent, 0, FACE);
    re_bg = CLR_INVALID;
    if (t.n)
    {
        re_add("  ", 2, cDim, 0, FACE);
        re_track = 1;
        re_add(sbs(&t), t.n, st == 's' || st == 'p' ? cDim : cFg, 0, MONO);
        re_track = 0;
        ta = re_s;
        tb = re_e;
    }
    if (d.n)
    {
        re_add("  ", 2, cDim, 0, FACE);
        re_add(sbs(&d), d.n, cDim, 0, FACE);
    }
    if (st == 's' || st == 'p')
    { /* a slot for the running time, written by the ticks */
        char slot[TV_SLOT + 1];
        memset(slot, ' ', TV_SLOT);
        slot[TV_SLOT] = 0;
        re_track = 1;
        re_add(slot, TV_SLOT, cDim, 0, FACE);
        re_track = 0;
        ts = re_s;
        if (nm && (!strcmp(nm, "agent") || (tc_alias(nm) && !strcmp(tc_alias(nm), "agent"))))
        { /* and one for the sub-agent's current step */
            char ps_[TV_PSLOT + 1];
            memset(ps_, ' ', TV_PSLOT);
            ps_[TV_PSLOT] = 0;
            re_track = 1;
            re_add(ps_, TV_PSLOT, cDim, 0, FACE);
            re_track = 0;
            ps = re_s;
        }
    }
    else
    {
        tv_time(tm, sizeof tm, ms);
        if (tm[0])
        {
            char b[40];
            snprintf(b, sizeof b, "   %s", tm);
            re_add(b, strlen(b), cDim, 0, FACE);
        }
    }
    re_nl();
    if (st == 's' || st == 'p')
    {
        TAnim *e;
        if (g_nta == g_capta)
        {
            g_capta = g_capta ? g_capta * 2 : 16;
            g_ta = (TAnim *)realloc(g_ta, (size_t)g_capta * sizeof(TAnim));
        }
        e = &g_ta[g_nta++];
        memset(e, 0, sizeof *e);
        e->g = g;
        e->ta = ta;
        e->tb = tb;
        e->ts = ts;
        e->ps = ps;
        e->ph = 0;
        e->last = st;
        e->node = tv_rnode();
        snprintf(e->id, sizeof e->id, "%s", id ? id : "");
    }
    free(v.p);
    free(t.p);
    free(d.p);
}
static void tv_color(LONG a, LONG b, COLORREF col)
{
    CHARFORMAT2W cf;
    memset(&cf, 0, sizeof cf);
    cf.cbSize = sizeof cf;
    cf.dwMask = CFM_COLOR;
    cf.crTextColor = col;
    SendMessageW(hChat, EM_SETSEL, (WPARAM)a, (LPARAM)b);
    SendMessageW(hChat, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
}
static void tv_replace(LONG a, const wchar_t *w)
{
    SendMessageW(hChat, EM_SETSEL, (WPARAM)a, (LPARAM)(a + (LONG)wcslen(w)));
    SendMessageW(hChat, EM_REPLACESEL, FALSE, (LPARAM)w);
}
/* main timer 6 (and once when the work ended): animates the live call lines; 1 while any still runs */
static int tanim_tick(int frame)
{
    ScrollKeep k;
    int any = 0, edit = 0;
    LONG len;
    if (!g_nta || cur != g_rd_conv || g_rs_on)
        return 0;
    for (int i = 0; i < g_nta; i++)
        if (!g_ta[i].fin)
            edit = 1;
    if (!edit)
        return 0;
    len = (LONG)GetWindowTextLengthW(hChat);
    if (busy && cur == genConv)
    { /* only calls still waiting to run, already shown as waiting: nothing to change, so no edit (each one froze the
         view and reset the caret every frame while the model wrote its calls) */
        int chg = 0;
        for (int i = 0; i < g_nta && !chg; i++)
        {
            TAnim *e = &g_ta[i];
            TState *s;
            if (e->fin || e->g >= len)
                continue;
            s = tstate_find(e->id, cur, e->node);
            chg = (s ? s->st : 'p') != 'p' || e->last != 'p';
        }
        if (!chg)
            return 1;
    }
    keep_begin(&k);
    for (int i = 0; i < g_nta; i++)
    {
        TAnim *e = &g_ta[i];
        TState *s = tstate_find(e->id, cur, e->node);
        char st = s ? s->st : 'p';
        wchar_t gw[2];
        if (e->fin || e->g >= len)
            continue;
        if (st == 'p' && !(busy && cur == genConv))
            st = '-'; /* stopped before it ran */
        if (st == 's' && !(busy && cur == genConv))
            st = '-';
        gw[0] = tv_glyph(st, frame);
        gw[1] = 0;
        if (st != 'p' || e->last != 'p')
        {
            tv_replace(e->g, gw);
            tv_color(e->g, e->g + 1, tv_gcol(st, frame));
        }
        if (e->ta >= 0 && e->tb > e->ta)
        {
            if (st == 's')
            { /* a highlight sweeps over the target, with a pause between sweeps */
                LONG n = e->tb - e->ta, span = n + 10, pos = (LONG)(frame * 3 % (int)span) - 3;
                tv_color(e->ta, e->tb, cDim);
                for (LONG c = pos - 2; c <= pos + 2; c++)
                    if (c >= 0 && c < n)
                    {
                        LONG dd = c > pos ? c - pos : pos - c;
                        tv_color(e->ta + c, e->ta + c + 1, blend(cDim, G.dark ? RGB(255, 255, 255) : cAccent, 100 - (int)dd * 35));
                    }
            }
            else if (st != 'p')
                tv_color(e->ta, e->tb, st == '-' ? cDim : cFg);
        }
        if (e->ts >= 0 && (st == 's' || st != 'p'))
        {
            char tm[24];
            wchar_t sl[TV_SLOT + 1];
            int q = 0;
            tv_time(tm, sizeof tm, st == 's' ? qpc_ms() - s->t0 : s && s->t1 > s->t0 ? s->t1 - s->t0 : -1);
            sl[q++] = L' ';
            sl[q++] = L' ';
            sl[q++] = L' ';
            for (int c = 0; tm[c] && q < TV_SLOT; c++)
                sl[q++] = (wchar_t)tm[c];
            while (q < TV_SLOT)
                sl[q++] = L' ';
            sl[TV_SLOT] = 0;
            tv_replace(e->ts, sl);
        }
        if (e->ps >= 0)
        { /* the sub-agent's step while it runs; blank once it ended (the slot keeps its length) */
            const char *pt = st == 's' && s ? s->prog : "";
            unsigned h = 2166136261u;
            for (const char *q = pt; *q; q++)
                h = (h ^ (unsigned char)*q) * 16777619u;
            h += st == 's';
            if (h != e->ph)
            {
                wchar_t sl[TV_PSLOT + 1], *w = w_from(pt);
                int q = 0, cut = 0;
                if (*pt)
                    sl[q++] = L' ', sl[q++] = L' ';
                for (int c = 0; w && w[c]; c++)
                {
                    if (q >= TV_PSLOT || (IS_HIGH_SURROGATE(w[c]) && q + 1 >= TV_PSLOT))
                    { /* full: never half a character */
                        cut = 1;
                        break;
                    }
                    sl[q++] = w[c];
                }
                if (cut)
                { /* an ellipsis as the last character, never after half a surrogate pair */
                    if (q >= TV_PSLOT)
                        q = TV_PSLOT - 1;
                    if (q > 0 && IS_HIGH_SURROGATE(sl[q - 1]))
                        q--;
                    sl[q++] = 0x2026;
                }
                while (q < TV_PSLOT)
                    sl[q++] = L' ';
                sl[TV_PSLOT] = 0;
                free(w);
                tv_replace(e->ps, sl);
                tv_color(e->ps, e->ps + TV_PSLOT, cDim);
                e->ph = h;
            }
        }
        e->last = st;
        if (st == 's' || st == 'p')
            any = 1;
        else
            e->fin = 1;
    }
    keep_end(&k);
    return any;
}

/* ---------- update_plan: the checklist under its call line ---------- */
static void tv_plan(const char *id, J *a, int live)
{
    J *items = j_get(a, "items");
    int n = 0, done = 0;
    const char *now = NULL;
    char sum[160];
    for (J *it = items ? items->child : NULL; it; it = it->next)
    {
        const char *st = tv_s(it, "status");
        n++;
        done += st && !strcmp(st, "done");
        if (st && !strcmp(st, "in_progress") && !now)
            now = tv_s(it, "text");
    }
    snprintf(sum, sizeof sum, "%d of %d done", done, n);
    tv_call_line(id, "update_plan", NULL, live, sum);
    for (J *it = items ? items->child : NULL; it; it = it->next)
    {
        const char *st = tv_s(it, "status"), *tx = tv_s(it, "text");
        int dn = st && !strcmp(st, "done"), ip = st && !strcmp(st, "in_progress");
        SB l = {0};
        if (!tx)
            continue;
        re_add("            ", 12, cDim, 0, FACE);
        tv_add_w(dn ? L"\x2714" : ip ? L"\x25B6" : L"\x25CB", dn ? tv_green() : ip ? cAccent : cDim, 0, L"Segoe UI Symbol");
        sb_puts(&l, "  ");
        tv_val(&l, tx, 300);
        sb_putc(&l, '\n');
        re_add(l.p, l.n, dn ? cDim : ip ? cFg : cDim, ip ? CFE_BOLD : dn ? CFE_STRIKEOUT : 0, FACE);
        free(l.p);
    }
}
/* the tool calls of an assistant message */
static void tv_calls(const char *json, int live)
{
    J *arr = json_parse(json);
    for (J *c = arr ? arr->child : NULL; c; c = c->next)
    {
        J *fn = j_get(c, "function"), *a = NULL;
        const char *nm = j_str(j_get(fn, "name")), *ar = j_str(j_get(fn, "arguments")), *id = j_str(j_get(c, "id"));
        J *ao = j_get(fn, "arguments");
        if (ar)
            a = json_parse(ar);
        else if (ao && ao->t == J_OBJ)
        { /* some servers send an object */
            SB s = {0};
            j_dump(&s, ao);
            a = json_parse(sbs(&s));
            free(s.p);
        }
        if (nm && !strcmp(nm, "update_plan") && j_get(a, "items") && j_get(a, "items")->t == J_ARR)
            tv_plan(id, a, live);
        else
            tv_call_line(id, nm, a && a->t == J_OBJ ? a : NULL, live, NULL);
        j_free(a);
    }
    j_free(arr);
}

/* ---------- diff card ----------
   Header bar (file, +added -removed), then the hunks: line number, sign and the line, syntax-highlighted on a red or
   green row; the changed words of a replaced line get a stronger tint. Rows are padded to the column width like
   code blocks, wrapped rows continue under the text. Long diffs show TV_PEEK rows, the rest behind a fold. */
#define TV_PEEK 40
#define TV_FOLD_OVER 60
typedef struct
{
    char op;
    const char *s;
    size_t n;
    int ln, es, ee; /* line number; changed bytes es..ee (-1 = no emphasis) */
} DLine;
static int tv_wordc(unsigned char c) { return isalnum(c) || c == '_' || c >= 0x80; }
static void tv_emph(DLine *x, DLine *y)
{ /* the changed middle of a replaced line, at word bounds; none when most of the line changed */
    size_t p = 0, s = 0, la = x->n, lb = y->n, ea, eb;
    while (p < la && p < lb && x->s[p] == y->s[p])
        p++;
    while (s < la - p && s < lb - p && x->s[la - 1 - s] == y->s[lb - 1 - s])
        s++;
    while (p > 0 && ((p < la && tv_wordc((unsigned char)x->s[p]) && tv_wordc((unsigned char)x->s[p - 1])) ||
                     (p < lb && tv_wordc((unsigned char)y->s[p]) && tv_wordc((unsigned char)y->s[p - 1]))))
        p--;
    ea = la - s;
    eb = lb - s;
    while (ea < la && eb < lb && ea > p && eb > p &&
           ((tv_wordc((unsigned char)x->s[ea]) && tv_wordc((unsigned char)x->s[ea - 1])) ||
            (tv_wordc((unsigned char)y->s[eb]) && tv_wordc((unsigned char)y->s[eb - 1]))))
        ea++, eb++;
    if (ea < p)
        ea = p;
    if (eb < p)
        eb = p;
    if ((ea - p) * 10 > la * 7 || (eb - p) * 10 > lb * 7 || (ea == p && eb == p))
        return; /* (almost) the whole line: the row colour says it */
    x->es = (int)p;
    x->ee = (int)ea;
    y->es = (int)p;
    y->ee = (int)eb;
}
static int tv_cols(const char *s)
{ /* display columns of UTF-8 text in the code font */
    int c = 0;
    size_t n = strlen(s), len;
    for (size_t i = 0; i < n; i += len)
        c += u8_cw((const unsigned char *)s + i, n - i, &len);
    return c;
}
static void tv_piece(const char *s, size_t n, COLORREF bg, const char *lang)
{
    if (!n)
        return;
    re_codebg = bg;
    highlight(s, n, lang);
    re_codebg = CLR_INVALID;
}
static void tv_pad(int k, COLORREF bg)
{
    char sp[256];
    while (k > 0)
    {
        int m = k > 255 ? 255 : k;
        memset(sp, ' ', (size_t)m);
        re_code_bg(sp, (size_t)m, cDim, 0, bg);
        k -= m;
    }
}
/* one diff line as one or more rows of `w` columns */
static void tv_row(const DLine *l, int nw, int w, const char *lang)
{
    COLORREF tint = l->op == '+' ? tv_green() : l->op == '-' ? tv_red() : 0;
    COLORREF bg = l->op == ' ' ? cCodeBg : blend(cCodeBg, tint, G.dark ? 20 : 14);
    COLORREF em = blend(cCodeBg, tint, G.dark ? 42 : 34);
    char g[32];
    int cw = w + 2 - nw - 5, col = 0, emph = 0; /* rows are w + 2 wide, as code blocks */
    SB pc = {0};
    if (cw < 10)
        cw = 10;
    snprintf(g, sizeof g, " %*d ", nw, l->ln);
    re_code_bg(g, strlen(g), blend(cDim, bg, 25), 0, bg);
    re_code_bg(l->op == ' ' ? "  " : l->op == '+' ? "+ " : "- ", 2, l->op == ' ' ? cDim : tint, CFE_BOLD, bg);
    for (size_t i = 0; i <= l->n;)
    {
        int e = l->es >= 0 && (int)i >= l->es && (int)i < l->ee;
        size_t len = 1;
        int c = 0;
        if (i < l->n)
            c = l->s[i] == '\t' ? 4 - col % 4 : u8_cw((const unsigned char *)l->s + i, l->n - i, &len);
        if (i == l->n || e != emph || (col + c > cw && col > 0))
        { /* the piece so far ends: end of line, emphasis starts / ends, or the row is full */
            tv_piece(pc.p, pc.n, emph ? em : bg, lang);
            pc.n = 0;
            emph = e;
            if (i == l->n)
                break;
            if (col + c > cw && col > 0)
            {
                tv_pad(cw - col + 1, bg);
                re_nl();
                tv_pad(nw + 4, bg); /* a wrapped row: no number, no sign */
                col = 0;
            }
        }
        if (l->s[i] == '\t')
            for (int k = 0; k < c; k++)
                sb_putc(&pc, ' ');
        else
            sb_add(&pc, l->s + i, len);
        col += c;
        i += len;
    }
    free(pc.p);
    tv_pad(cw - col + 1, bg);
    re_nl();
}
static const char *tv_lang(const char *path)
{
    static char ext[16];
    const char *dot = strrchr(path, '.'), *sl = strrchr(path, '/'), *bs = strrchr(path, '\\');
    size_t k = 0;
    if (!dot || (sl && sl > dot) || (bs && bs > dot))
        return "";
    for (dot++; *dot && k < sizeof ext - 1; dot++)
        ext[k++] = (char)tolower((unsigned char)*dot);
    ext[k] = 0;
    return ext;
}
/* the card; node = the tool result node (its diff_open state) */
static void tv_diff_card(const char *diff, int node)
{
    const char *nl = strchr(diff, '\n'), *nl2, *p, *lang;
    char path[400], line2[64], flags[8] = "", hdr[600];
    int adds = 0, dels = 0, nd = 0, cap = 0, w = code_cols(), tot = w + 2, nw = 2, maxln = 0;
    DLine *L = NULL;
    if (!nl)
        return;
    snprintf(path, sizeof path, "%.*s", (int)tx_cut(diff, (size_t)(nl - diff), 399), diff);
    nl2 = strchr(nl + 1, '\n');
    if (!nl2)
        return;
    snprintf(line2, sizeof line2, "%.*s", (int)(nl2 - nl - 1) > 63 ? 63 : (int)(nl2 - nl - 1), nl + 1);
    if (sscanf(line2, "+%d -%d %7s", &adds, &dels, flags) < 3)
        flags[0] = 0;
    lang = tv_lang(path);
    { /* parse the hunks into lines with numbers */
        int ol = 0, nlno = 0;
        for (p = nl2 + 1; *p;)
        {
            const char *e = strchr(p, '\n');
            size_t n = e ? (size_t)(e - p) : strlen(p);
            if (n >= 2 && p[0] == '@' && p[1] == '@')
            {
                int a = 0, b = 0;
                sscanf(p, "@@ -%d,%*d +%d", &a, &b);
                ol = a;
                nlno = b;
                if (nd)
                { /* a gap between hunks */
                    if (nd == cap)
                        L = (DLine *)realloc(L, (size_t)(cap = cap ? cap * 2 : 64) * sizeof(DLine));
                    L[nd].op = '@';
                    L[nd].s = p;
                    L[nd].n = 0;
                    L[nd].ln = b;
                    L[nd].es = L[nd].ee = -1;
                    nd++;
                }
            }
            else if (n >= 1 && (p[0] == ' ' || p[0] == '-' || p[0] == '+'))
            {
                if (nd == cap)
                    L = (DLine *)realloc(L, (size_t)(cap = cap ? cap * 2 : 64) * sizeof(DLine));
                L[nd].op = p[0];
                L[nd].s = p + 1;
                L[nd].n = n - 1;
                L[nd].es = L[nd].ee = -1;
                if (p[0] == '-')
                    L[nd].ln = ol++;
                else if (p[0] == '+')
                    L[nd].ln = nlno++;
                else
                {
                    L[nd].ln = nlno++;
                    ol++;
                }
                if (L[nd].ln > maxln)
                    maxln = L[nd].ln;
                nd++;
            }
            if (!e)
                break;
            p = e + 1;
        }
    }
    for (int i = 0; i < nd;)
    { /* pair the lines of a replaced block for word emphasis */
        int a = i, b, c;
        while (a < nd && L[a].op != '-')
            a++;
        b = a;
        while (b < nd && L[b].op == '-')
            b++;
        c = b;
        while (c < nd && L[c].op == '+')
            c++;
        if (a >= nd)
            break;
        for (int k = 0; k < b - a && k < c - b; k++)
            tv_emph(&L[a + k], &L[b + k]);
        i = c > a ? c : a + 1;
    }
    for (int v = maxln; v >= 100 && nw < 7; v /= 10)
        nw++; /* digits of the largest line number, at least 2 */
    { /* header bar: pencil, file, badges, +a -d at the right */
        const char *badge = strchr(flags, 'n') ? "  new file" : strchr(flags, 'd') ? "  deleted" : "";
        int used, maxc = tot > 40 ? tot - 24 - (int)strlen(badge) : 16;
        COLORREF hb = cCodeHdr;
        if (tv_cols(path) > maxc)
        { /* keep the end of the path, cut at a character (UTF-8 boundary), by display columns (CJK names are wider) */
            const char *q = path + strlen(path);
            int c = 1; /* the ellipsis */
            while (q > path)
            {
                const char *b = q - 1;
                size_t len;
                int cw;
                while (b > path && ((unsigned char)*b & 0xC0) == 0x80)
                    b--;
                cw = u8_cw((const unsigned char *)b, (size_t)(q - b), &len);
                if (c + cw > maxc)
                    break;
                c += cw;
                q = b;
            }
            snprintf(hdr, sizeof hdr, " \xE2\x80\xA6%s", q);
        }
        else
            snprintf(hdr, sizeof hdr, " %s", path);
        /* only characters of the code font in the bar: a fallback font's glyph has an unknown width, and the bar must
           end where the rows end */
        re_code_bg("  ", 2, cAccent, CFE_BOLD, hb);
        re_code_bg(hdr, strlen(hdr), cFg, CFE_BOLD, hb);
        if (*badge)
            re_code_bg(badge, strlen(badge), strchr(flags, 'n') ? tv_green() : tv_red(), CFE_ITALIC, hb);
        used = 2 + tv_cols(hdr) + tv_cols(badge);
        {
            char a[24], d[24];
            snprintf(a, sizeof a, "+%d", adds);
            snprintf(d, sizeof d, "  -%d ", dels);
            used += tv_cols(a) + tv_cols(d);
            tv_pad(tot > used ? tot - used : 1, hb);
            re_code_bg(a, strlen(a), tv_green(), CFE_BOLD, hb);
            re_code_bg(d, strlen(d), tv_red(), CFE_BOLD, hb);
        }
        re_nl();
    }
    {
        int peek = nd > TV_FOLD_OVER ? TV_PEEK : nd, fold = -1;
        for (int i = 0; i < nd; i++)
        {
            if (i == peek)
            { /* the rest behind a fold: "Show N more lines" */
                int open = cur && node >= 0 && node < cur->cnt && cur->n[node].diff_open;
                char lb[80];
                Think *t;
                snprintf(lb, sizeof lb, "%s Show %d more lines", open ? "\xE2\x96\xBE" : "\xE2\x96\xB8", nd - peek);
                if (nthink == capthink)
                {
                    capthink = capthink ? capthink * 2 : 8;
                    thinks = (Think *)realloc(thinks, (size_t)capthink * sizeof(Think));
                }
                fold = nthink++;
                t = &thinks[fold];
                t->node = node;
                t->kind = 1;
                t->collapsed = !open;
                re_bg = cCodeHdr;
                re_track = 1;
                re_add(" ", 1, cAccent, 0, MONO);
                re_add(lb, strlen(lb), cAccent, CFE_BOLD, FACE);
                re_track = 0;
                re_bg = CLR_INVALID;
                t->hs = re_s;
                link_new(re_s, re_e, fold, 2);
                re_nl();
                t->a = re_pos();
            }
            if (L[i].op == '@')
            {
                char gap[48];
                snprintf(gap, sizeof gap, " %*s \xC2\xB7\xC2\xB7\xC2\xB7", nw, ""); /* code-font dots: a fallback glyph has another width */
                re_code_bg(gap, strlen(gap), cDim, 0, cCodeBg);
                tv_pad(tot - nw - 5, cCodeBg);
                re_nl();
                continue;
            }
            tv_row(&L[i], nw, w, lang);
        }
        if (strchr(flags, 't'))
        {
            const char *m = " \xE2\x80\xA6 more changes not shown (diff too long)";
            re_code_bg(m, strlen(m), cDim, CFE_ITALIC, cCodeBg);
            re_nl();
        }
        if (fold >= 0)
        {
            Think *t = &thinks[fold];
            t->b = re_pos() - 1;
            if (t->collapsed)
                set_hidden(t->a, t->b + 1, 1);
        }
    }
    free(L);
}

#endif /* LLAMAC_TOOLVIEW_H */
