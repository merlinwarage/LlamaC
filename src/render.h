/* render.h - Thinking blocks, streaming flush, render_all, render_switch (a chat switch in slices) */
#ifndef LLAMAC_RENDER_H
#define LLAMAC_RENDER_H

/* the session number of the linked chat `id` (a deleted session in between leaves a gap), else `def` */
static int loop_part_of(const char *id, int def)
{
    for (int i = 0; i < nconv; i++)
        if (!strcmp(convs[i]->id, id))
            return convs[i]->loop_part > 0 ? convs[i]->loop_part : 1;
    return def;
}
static COLORREF blend(COLORREF a, COLORREF b, int pct)
{
    return RGB(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * pct / 100, GetGValue(a) + (GetGValue(b) - GetGValue(a)) * pct / 100,
               GetBValue(a) + (GetBValue(b) - GetBValue(a)) * pct / 100);
}
/* ---------- collapsible blocks: thinking, tool results ----------
   "> label" header (a click toggles it, think_toggle in codeblocks.h; the open state is the node's think_open), then
   the body, hidden while collapsed. code: body in the code font (tool output); note: an extra italic line in the body. */
static void render_fold(const char *label, const char *txt, size_t n, int code, const char *note)
{
    int open = (g_rnode >= 0 && cur && g_rnode < cur->cnt && cur->n[g_rnode].think_open);
    char hdr[240];
    LONG a;
    snprintf(hdr, sizeof hdr, "%s %s", open ? "\xE2\x96\xBE" : "\xE2\x96\xB8", label);
    if (nthink == capthink)
    {
        capthink = capthink ? capthink * 2 : 8;
        thinks = (Think *)realloc(thinks, (size_t)capthink * sizeof(Think));
    }
    int id = nthink++;
    Think *t = &thinks[id];
    t->node = g_rnode;
    t->kind = 0;
    t->collapsed = !open;
    re_track = 1;
    re_add(hdr, strlen(hdr), cDim, CFE_BOLD, FACE);
    re_track = 0;
    t->hs = re_s;
    link_new(re_s, re_e, id, 2);
    re_nl();
    re_track = 1;
    if (code)
        re_code(txt, n, cDim, 0);
    else
        re_add(txt, n, cDim, CFE_ITALIC, FACE);
    a = re_s;
    if (note)
        re_add(note, strlen(note), cDim, CFE_ITALIC, FACE);
    re_track = 0;
    t->a = a;
    t->b = re_e;
    re_nl();
    if (t->collapsed)
        set_hidden(t->a, t->b + 1, 1);
}
static void render_think(const char *txt, size_t n)
{
    char label[64];
    if (!n)
        return;
    snprintf(label, sizeof label, "Thinking (%u chars)", (unsigned)n);
    render_fold(label, txt, n, 0, NULL);
    re_nl(); /* a blank line between the block and the answer */
}

/* ---------- streaming: coalesce tokens, flush on a timer ---------- */
static SB g_pend;
static int g_pend_kind = -1, g_timer_on;
static size_t gl[2], gc[2];
static void app_amort(char **d, size_t *len, size_t *cap, const char *s)
{
    size_t b = strlen(s);
    if (*len + b + 1 > *cap)
    {
        size_t c = *cap ? *cap : 64;
        while (c < *len + b + 1)
            c *= 2;
        *d = (char *)realloc(*d, c);
        *cap = c;
    }
    memcpy(*d + *len, s, b + 1);
    *len += b;
}
/* offset of the end of the chat text (where the next re_add() writes) */
static LONG re_len(void)
{
    CHARRANGE cr;
    SendMessageW(hChat, EM_SETSEL, (WPARAM)-1, (LPARAM)-1);
    SendMessageW(hChat, EM_EXGETSEL, 0, (LPARAM)&cr);
    return cr.cpMin;
}

/* ---------- fade-in ----------
   New text is inserted in the background colour and then recoloured towards its own colour (the answer: cFg,
   reasoning in the live thinking box: cDim) in a few steps. Only the last ~240 ms of text is touched, so the cost
   stays small and constant. Ranges are chat offsets: an edit before them (the live thinking header is rewritten,
   lines are cut from the top of its box) must move them with fade_del / fade_ins. */
#define FADE_STEPS 6
#define FADE_MS 240
#define FADE_MAX 48
typedef struct
{
    LONG a, b;
    DWORD t0;
    int step;
    COLORREF to; /* final colour */
} Fade;
static Fade g_fade[FADE_MAX];
static int g_nfade, g_fade_timer;
static COLORREF fade_col(int step, COLORREF to) /* 0 = background, FADE_STEPS = to; ease-out */
{
    int f = FADE_STEPS * FADE_STEPS - (FADE_STEPS - step) * (FADE_STEPS - step), d = FADE_STEPS * FADE_STEPS;
    int r = GetRValue(cBg) + (GetRValue(to) - GetRValue(cBg)) * f / d;
    int g = GetGValue(cBg) + (GetGValue(to) - GetGValue(cBg)) * f / d;
    int b = GetBValue(cBg) + (GetBValue(to) - GetBValue(cBg)) * f / d;
    return RGB(r, g, b);
}
static void fade_apply(LONG a, LONG b, COLORREF col)
{
    CHARFORMAT2W cf;
    memset(&cf, 0, sizeof cf);
    cf.cbSize = sizeof cf;
    cf.dwMask = CFM_COLOR;
    cf.crTextColor = col;
    SendMessageW(hChat, EM_SETSEL, (WPARAM)a, (LPARAM)b);
    SendMessageW(hChat, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
}
static void fade_clear(void) { g_nfade = 0; }
/* [a,b) of the chat was deleted: ranges behind it move back, ranges in it shrink (empty ones are dropped) */
static void fade_del(LONG a, LONG b)
{
    int n = 0;
    for (int i = 0; i < g_nfade; i++)
    {
        Fade f = g_fade[i];
        f.a = f.a >= b ? f.a - (b - a) : f.a > a ? a : f.a;
        f.b = f.b >= b ? f.b - (b - a) : f.b > a ? a : f.b;
        if (f.b > f.a)
            g_fade[n++] = f;
    }
    g_nfade = n;
}
/* len chars were inserted at at: ranges behind it move on (a range ending at at stays: the text went after it) */
static void fade_ins(LONG at, LONG len)
{
    for (int i = 0; i < g_nfade; i++)
    {
        if (g_fade[i].a >= at)
            g_fade[i].a += len;
        if (g_fade[i].b > at)
            g_fade[i].b += len;
    }
}
static void fade_add(LONG a, LONG b, COLORREF to)
{
    if (b <= a)
        return;
    if (g_nfade == FADE_MAX)
    { /* too many at once: show the oldest one fully */
        fade_apply(g_fade[0].a, g_fade[0].b, g_fade[0].to);
        memmove(g_fade, g_fade + 1, (FADE_MAX - 1) * sizeof(Fade));
        g_nfade--;
    }
    g_fade[g_nfade].a = a;
    g_fade[g_nfade].b = b;
    g_fade[g_nfade].t0 = GetTickCount();
    g_fade[g_nfade].step = 0;
    g_fade[g_nfade].to = to;
    g_nfade++;
    if (!g_fade_timer)
    { /* here, not in flush_step: a flush_stream() outside the ticks must not leave text in the background colour */
        SetTimer(hMain, 3, 33, NULL);
        g_fade_timer = 1;
    }
}
/* advances every fade; returns 1 while any is still running */
static int fade_tick(void)
{
    DWORD now = GetTickCount();
    int n = 0;
    ScrollKeep k;
    if (!g_nfade)
        return 0;
    if (g_rs_on)
        return 1; /* the chat is being rebuilt: no edits in between (render_switch) */
    keep_begin(&k);
    for (int i = 0; i < g_nfade; i++)
    {
        Fade f = g_fade[i];
        int step = (int)((now - f.t0) * FADE_STEPS / FADE_MS);
        if (step > FADE_STEPS)
            step = FADE_STEPS;
        if (step != f.step)
        {
            fade_apply(f.a, f.b, step >= FADE_STEPS ? f.to : fade_col(step, f.to));
            f.step = step;
        }
        if (step < FADE_STEPS)
            g_fade[n++] = f;
    }
    g_nfade = n;
    keep_end(&k);
    return n > 0;
}

/* ---------- live markdown while streaming ----------
   The answer first appears as plain text (fast). As soon as a unit is complete - a line, a closed ``` code block,
   a finished table - the plain text of that unit is replaced by its final markdown rendering. Only the open
   unit at the end stays plain, so there is no big jump when the answer finishes. */
static SB g_live;            /* answer text shown so far (since live tracking began) */
static size_t g_live_done;   /* bytes of g_live already rendered as markdown */
static LONG g_live_off = -1; /* chat offset where the plain tail starts; < 0 = not tracking yet */
static int g_live_stop;      /* <think> tags in the answer: leave everything to the final render */
static void live_reset(void)
{
    g_live.n = 0;
    if (g_live.p)
        g_live.p[0] = 0;
    g_live_done = 0;
    g_live_off = -1;
    g_live_stop = 0;
    fade_clear();
}
static void live_commit(void)
{
    size_t end;
    char *seg;
    int redraw;
    if (g_live_stop || g_live_off < 0 || !g_live.n)
        return;
    end = tx_block_end(g_live.p, g_live_done, g_live.n);
    if (end <= g_live_done)
        return;
    seg = xstrndup(g_live.p + g_live_done, end - g_live_done);
    if (strstr(seg, "think>"))
    { /* render_content() has to see a <think> block as a whole */
        g_live_stop = 1;
        free(seg);
        return;
    }
    fade_clear(); /* the plain tail is replaced: its ranges are gone */
    /* WM_SETREDRAW FALSE clears WS_VISIBLE: when it is already off (a frozen keep_begin, or the view is hidden) the
       caller turns it back on; doing it here showed the jump to the caret the freeze exists to hide */
    redraw = (GetWindowLongW(hChat, GWL_STYLE) & WS_VISIBLE) != 0;
    if (redraw)
        SendMessageW(hChat, WM_SETREDRAW, FALSE, 0);
    SendMessageW(hChat, EM_SETSEL, (WPARAM)g_live_off, (LPARAM)-1);
    SendMessageW(hChat, EM_REPLACESEL, FALSE, (LPARAM)L""); /* drop the plain tail */
    md_render(seg, cFg);
    g_live_off = re_len();
    if (g_live.n > end)
        re_add(g_live.p + end, g_live.n - end, cFg, 0, FACE); /* the open unit stays plain */
    g_live_done = end;
    if (redraw)
    {
        SendMessageW(hChat, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(hChat, NULL, FALSE);
    }
    free(seg);
}

/* ---------- live thinking block (while the model reasons, before the answer starts) ----------
   An animated header line "<spinner> Thinking... 12s" at the end of the chat: a cycling glyph with a pulsing colour
   and a highlight sweeping over the word (timer 4). With "Show reasoning blocks" on, a fixed-height box of LT_LINES
   visual lines follows it: the reasoning text is appended at its end and whole lines are cut from its top, so the
   text scrolls inside the box while the box keeps its height. When the answer starts, the block is replaced by the
   ordinary collapsed thinking block (or just removed when reasoning is hidden).
   Layout: [ha,hb) header text, "\r", [ta,tb) reasoning tail, [tb,pe) padding "\r"s. Nothing follows pe while on. */
#define LT_LINES 6
#define LT_TICK 110
static struct
{
    int on, box, frame, nl; /* nl: the box text ends with a newline (or is empty) */
    LONG ha, hb, ta, tb, pe;
} g_lt;
static DWORD g_think_t0; /* tick of the running generation's first reasoning text, 0 = none yet */
static int g_lt_timer;
static void lt_del(LONG a, LONG b)
{
    if (b <= a)
        return;
    SendMessageW(hChat, EM_SETSEL, (WPARAM)a, (LPARAM)b);
    SendMessageW(hChat, EM_REPLACESEL, FALSE, (LPARAM)L"");
    fade_del(a, b); /* reasoning fading in below moves up */
}
static void lt_color(LONG a, LONG b, COLORREF col)
{
    CHARFORMAT2W cf;
    memset(&cf, 0, sizeof cf);
    cf.cbSize = sizeof cf;
    cf.dwMask = CFM_COLOR;
    cf.crTextColor = col;
    SendMessageW(hChat, EM_SETSEL, (WPARAM)a, (LPARAM)b);
    SendMessageW(hChat, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
}
/* (re)writes the header; the text after it moves by the change in length */
static void lt_header(void)
{
    static const wchar_t frames[] = L"\x2722\x2733\x2736\x273B\x273D\x273B\x2736\x2733"; /* spinner, back and forth */
    static const char word[] = "Thinking\xE2\x80\xA6";                                    /* 9 characters on screen */
    int f = g_lt.frame, nfr = (int)(sizeof frames / sizeof frames[0]) - 1, tri, sweep;
    char gl[8], tm[40];
    wchar_t gw[2];
    LONG old = g_lt.hb, ws;
    DWORD secs = g_think_t0 ? (GetTickCount() - g_think_t0) / 1000 : 0;
    gw[0] = frames[f % nfr];
    gw[1] = 0;
    WideCharToMultiByte(CP_UTF8, 0, gw, -1, gl, sizeof gl, NULL, NULL);
    if (secs >= 60)
        snprintf(tm, sizeof tm, "   %lum %02lus", (unsigned long)(secs / 60), (unsigned long)(secs % 60));
    else
        snprintf(tm, sizeof tm, "   %lus", (unsigned long)secs);
    tri = f % 16 < 8 ? f % 16 : 16 - f % 16; /* 0..8..0: the glyph's colour pulses */
    lt_del(g_lt.ha, g_lt.hb);
    re_at = g_lt.ha;
    re_add(gl, strlen(gl), blend(cDim, cAccent, 40 + tri * 60 / 8), CFE_BOLD, L"Segoe UI Symbol");
    re_add(" ", 1, cDim, 0, FACE);
    ws = re_at;
    re_add(word, strlen(word), cDim, CFE_BOLD, FACE);
    re_add(tm, strlen(tm), cDim, 0, FACE);
    g_lt.hb = re_at;
    re_at = -1;
    fade_ins(g_lt.ha, g_lt.hb - g_lt.ha); /* the new header pushed the box text down */
    sweep = f % 14 - 3; /* a highlight moves over the word, with a pause between sweeps */
    for (int i = 0; i < 9; i++)
    {
        int d = i > sweep ? i - sweep : sweep - i, pct = d >= 3 ? 0 : 100 - d * 40;
        if (pct)
            lt_color(ws + i, ws + i + 1, blend(cDim, cFg, pct));
    }
    g_lt.ta += g_lt.hb - old;
    g_lt.tb += g_lt.hb - old;
    g_lt.pe += g_lt.hb - old;
}
/* keeps the box at LT_LINES visual lines: cut whole lines from the top, pad below the text */
static void lt_fit(void)
{
    LONG l0 = (LONG)SendMessageW(hChat, EM_EXLINEFROMCHAR, 0, (LPARAM)g_lt.ta);
    LONG l1 = (LONG)SendMessageW(hChat, EM_EXLINEFROMCHAR, 0, (LPARAM)g_lt.tb);
    LONG lines = l1 - l0 + 1, want, have;
    if (lines > LT_LINES)
    {
        LONG cut = (LONG)SendMessageW(hChat, EM_LINEINDEX, (WPARAM)(l0 + lines - LT_LINES), 0);
        if (cut > g_lt.ta && cut <= g_lt.tb)
        {
            lt_del(g_lt.ta, cut);
            g_lt.tb -= cut - g_lt.ta;
            g_lt.pe -= cut - g_lt.ta;
            lines = LT_LINES;
        }
    }
    want = LT_LINES - lines + 1; /* the first "\r" ends the text's last line, each further one adds an empty line */
    if (want < 1)
        want = 1;
    have = g_lt.pe - g_lt.tb;
    if (want > have)
    {
        SB pad = {0};
        for (LONG i = have; i < want; i++)
            sb_putc(&pad, '\n');
        re_at = g_lt.pe;
        re_add(pad.p, pad.n, cDim, 0, FACE);
        re_at = -1;
        free(pad.p);
    }
    else if (want < have)
        lt_del(g_lt.tb + want, g_lt.pe);
    g_lt.pe = g_lt.tb + want;
}
/* fade: the text fades in (towards cDim) like the answer does */
static void lt_append(const char *s, size_t n, int fade)
{
    LONG was;
    if (!g_lt.on || !g_lt.box)
        return;
    if (g_lt.ta == g_lt.tb)
        while (n && (*s == '\n' || *s == '\r' || *s == ' '))
            s++, n--; /* no empty lines at the top of the box */
    if (n > 4000)
    { /* only the tail can be visible */
        s += n - 4000;
        n = 4000;
        while (n && ((unsigned char)*s & 0xC0) == 0x80)
            s++, n--;
    }
    if (!n)
        return;
    { /* runs of newlines become one: blank lines would waste the box's few lines */
        SB f = {0};
        for (size_t i = 0; i < n; i++)
        {
            if (s[i] == '\r' || (s[i] == '\n' && g_lt.nl))
                continue;
            g_lt.nl = s[i] == '\n';
            sb_putc(&f, s[i]);
        }
        if (f.n)
        {
            was = g_lt.tb;
            re_at = g_lt.tb;
            re_add(f.p, f.n, fade ? cBg : cDim, CFE_ITALIC, FACE);
            g_lt.tb = re_at;
            re_at = -1;
            g_lt.pe += g_lt.tb - was;
            if (fade)
                fade_add(was, g_lt.tb, cDim);
            lt_fit();
        }
        free(f.p);
    }
}
/* starts the block at the end of the chat; text = reasoning received so far (shown in the box) */
static void lt_begin(const char *text)
{
    if (g_lt.on)
        return;
    memset(&g_lt, 0, sizeof g_lt);
    g_lt.on = 1;
    g_lt.nl = 1;
    g_lt.box = G.thoughts;
    g_lt.ha = g_lt.hb = re_len();
    re_nl();
    g_lt.ta = g_lt.tb = g_lt.pe = re_len();
    if (g_lt.box)
    {
        re_nl();
        g_lt.pe = re_len();
    }
    lt_header();
    if (g_lt.box)
    {
        lt_fit();
        if (text && *text)
            lt_append(text, strlen(text), 0);
    }
    genPhase = 1;
    if (!g_lt_timer)
    {
        SetTimer(hMain, 4, LT_TICK, NULL);
        g_lt_timer = 1;
    }
}
/* the answer starts (or an error / the end arrives): drop the live block, show the normal thinking block instead */
static void lt_end(void)
{
    if (!g_lt.on)
        return;
    g_lt.on = 0;
    if (g_lt.pe != re_len())
        return; /* something was written after it: leave it to the next render_all() */
    lt_del(g_lt.ha, g_lt.pe);
    if (g_lt.box && cur && cur == genConv && genNode < cur->cnt)
    {
        g_rnode = genNode;
        render_think(cur->n[genNode].reasoning, strlen(cur->n[genNode].reasoning));
    }
}
/* timer 4: animate the header; returns 0 when the block is gone */
static int lt_tick(void)
{
    ScrollKeep k;
    if (!g_lt.on)
        return 0;
    keep_begin(&k);
    g_lt.frame++;
    lt_header();
    keep_end(&k);
    return 1;
}

/* show at most maxb bytes of the pending text (never splits a UTF-8 character); the rest waits for the next tick */
static void flush_stream_n(size_t maxb)
{
    size_t n = g_pend.n, emit = n;
    int show = (n && cur && cur == genConv);
    if (emit > maxb)
    {
        emit = maxb;
        while (emit < n && ((unsigned char)g_pend.p[emit] & 0xC0) == 0x80)
            emit++;
    }
    if (show)
    {
        ScrollKeep k;
        keep_begin(&k);
        if (g_pend_kind == MSG_REASONING)
        {
            if (!g_lt.on && genPhase != 2)
                lt_begin(NULL);
            if (g_lt.on)
                lt_append(g_pend.p, emit, G.fade && g_follow && emit < 600); /* scrolled away: no fade repaints */
            else
                re_add(g_pend.p, emit, cDim, CFE_ITALIC, FACE); /* reasoning after the answer began: rare */
        }
        else
        {
            int fade = G.fade && g_follow && emit && emit < 600; /* a big catch-up chunk just appears; scrolled away:
                                                                    no fade (each tick repainted the whole view) */
            lt_end();
            genPhase = 2;
            if (g_live_off < 0)
                g_live_off = re_len();
            re_track = 1;
            re_add(g_pend.p, emit, fade ? cBg : cFg, 0, FACE);
            re_track = 0;
            if (fade)
                fade_add(re_s, re_e, cFg);
            sb_add(&g_live, g_pend.p, emit);
            live_commit();
        }
        keep_end(&k);
    }
    else
        emit = n; /* not the visible chat: drop the pending text */
    if (emit >= g_pend.n)
        g_pend.n = 0;
    else
    {
        memmove(g_pend.p, g_pend.p + emit, g_pend.n - emit);
        g_pend.n -= emit;
    }
    if (g_pend.p)
        g_pend.p[g_pend.n] = 0;
}
static void flush_stream(void) { flush_stream_n((size_t)-1); } /* show everything now */

/* tick scheduler: spaces ticks by the measured cost of a flush so the UI thread never saturates */
static double g_flush_ms;
static UINT flush_interval(void)
{
    double t = g_flush_ms * 3;
    return (UINT)(t < 16 ? 16 : t > 250 ? 250
                                        : t);
}
static double g_rate, g_gap_ms = 300, g_last_arr, g_credit, g_prev_step;
/* ---------- word reveal ----------
   A tick's share of the pending text is moved to a word boundary, so whole words appear: a half word at the end
   of a line would otherwise sit there and then jump to the next line when the rest of it arrives. */
#define WC_FWD 24   /* look this far ahead for the end of the word */
#define WC_LONG 64  /* pending text without any boundary: shorter waits for more, longer is cut anyway */
static int wc_brk(const char *p, size_t n, size_t i) /* a cut before p[i] falls between words */
{
    unsigned char b = (unsigned char)p[i - 1], c = i < n ? (unsigned char)p[i] : 0;
    return b == ' ' || b == '\n' || b == '\t' || c >= 0xE3; /* CJK / emoji (lead 0xE3+): no spaces, any char */
}
static size_t word_cut(const char *p, size_t n, size_t q)
{
    size_t i;
    if (!q || q >= n)
        return q;
    for (i = q; i <= n && i <= q + WC_FWD; i++)
        if (wc_brk(p, n, i))
            return i;
    for (i = q - 1; i > 0; i--)
        if (wc_brk(p, n, i))
            return i;
    return n >= WC_LONG ? q : 0;
}
/* call whenever new text was added to g_pend: reveal the backlog over about one arrival gap */
static void pace_arrival(void)
{
    double now = qpc_ms(), T;
    if (g_last_arr > 0)
    {
        double gap = now - g_last_arr;
        if (gap > 700)
            gap = 700;
        g_gap_ms = g_gap_ms * 0.7 + gap * 0.3;
    }
    g_last_arr = now;
    T = g_gap_ms < 120 ? 120 : g_gap_ms > 700 ? 700
                                              : g_gap_ms;
    g_rate = (double)g_pend.n * 1000.0 / T; /* bytes per second, held until the next arrival */
}
static void flush_step(void)
{
    UINT iv = flush_interval();
    double t0 = qpc_ms(), dt = g_prev_step ? t0 - g_prev_step : (double)iv, ms;
    size_t q;
    g_prev_step = t0;
    if (dt > 100)
        dt = 100;
    g_credit += g_rate * dt / 1000.0;
    q = (size_t)g_credit;
    if (q > g_pend.n)
        q = g_pend.n;
    if (g_pend.n > 4096 && q < g_pend.n / 4)
        q = g_pend.n / 4; /* never fall far behind */
    q = word_cut(g_pend.p, g_pend.n, q);
    g_credit -= (double)q; /* below 0 after rounding up to a word end: the next ticks pay it back */
    if (q >= g_pend.n)
        g_credit = 0;
    else if (g_credit > (double)g_pend.n)
        g_credit = (double)g_pend.n; /* held at a half word: no burst when it completes */
    if (q)
        flush_stream_n(q);
    ms = qpc_ms() - t0;
    g_flush_ms = g_flush_ms * 0.8 + ms * 0.2;
#ifdef LLAMAC_PROFILE
    {
        wchar_t t[160];
        _snwprintf(t, 160, L"tick dt %.0f ms | flush %.1f | paint %.1f | backlog %u B | rate %.0f B/s | gap %.0f ms",
                   dt, ms, g_paint_ms, (unsigned)g_pend.n, g_rate, g_gap_ms);
        SetWindowTextW(hMain, t);
    }
#endif
}

/* <think>...</think> inside the content (reasoning_format = none) is shown as a dim thinking block */
static void render_content(const char *s)
{
    const char *p = s;
    for (;;)
    {
        const char *a = strstr(p, "<think>");
        if (!a)
        {
            md_render(p, cFg);
            return;
        }
        if (a > p)
        {
            char *seg = xstrndup(p, (size_t)(a - p));
            md_render(seg, cFg);
            free(seg);
        }
        const char *b = a + 7, *e = strstr(b, "</think>");
        size_t tl = e ? (size_t)(e - b) : strlen(b);
        if (G.thoughts && tl)
            render_think(b, tl);
        if (!e)
            return;
        p = e + 8;
        while (*p == '\n' || *p == '\r')
            p++;
    }
}
/* ---------- token confidence ----------
   Uncertain tokens (from logprobs) are shaded: the less likely, the stronger. The answer is rendered as markdown,
   so token byte offsets do not map to screen positions directly; each token is searched in the rendered text,
   in order, within the distance its byte offset allows. Tokens that cannot be placed are skipped. */
static int tok_skip(const char *s, int n)
{
    for (int i = 0; i < n; i++)
        if (!strchr(" \t\r\n*_`#|>~-", s[i]))
            return 0;
    return 1; /* whitespace or markdown syntax: not visible as such */
}
static void shade_tokens(int node, LONG a, LONG b)
{
    Node *m = &cur->n[node];
    TEXTRANGEW tr;
    wchar_t *txt;
    LONG len = b - a, pos = 0;
    int prev_end = 0;
    CHARFORMAT2W cf;
    if (!m->ntk || len <= 0)
        return;
    txt = (wchar_t *)malloc(((size_t)len + 1) * sizeof(wchar_t));
    tr.chrg.cpMin = a;
    tr.chrg.cpMax = b;
    tr.lpstrText = txt;
    len = (LONG)SendMessageW(hChat, EM_GETTEXTRANGE, 0, (LPARAM)&tr);
    memset(&cf, 0, sizeof cf);
    cf.cbSize = sizeof cf;
    cf.dwMask = CFM_BACKCOLOR;
    int clen = (int)strlen(m->content); /* once, not per token */
    for (int i = 0; i < m->ntk; i++)
    {
        TokInfo *t = &m->tk[i];
        const char *s;
        int n, wn;
        wchar_t w[64];
        LONG lim, hit = -1;
        if (t->p >= 0.5f || t->off + t->len > clen)
            continue;
        s = m->content + t->off;
        n = t->len;
        while (n && (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r'))
            s++, n--;
        while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\n' || s[n - 1] == '\r'))
            n--;
        if (n <= 0 || tok_skip(s, n))
            continue;
        wn = MultiByteToWideChar(CP_UTF8, 0, s, n, w, 63);
        if (wn <= 0)
            continue;
        lim = pos + (t->off - prev_end) + wn + 8; /* rendered text is never longer than the source */
        if (lim > len)
            lim = len;
        for (LONG k = pos; k + wn <= lim; k++)
            if (!wmemcmp(txt + k, w, (size_t)wn))
            {
                hit = k;
                break;
            }
        if (hit < 0)
            continue;
        cf.crBackColor = blend(cBg, RGB(245, 158, 11), t->p < 0.2f ? 45 : 13); /* < 20%: strong, 20-50%: faint */
        SendMessageW(hChat, EM_SETSEL, (WPARAM)(a + hit), (LPARAM)(a + hit + wn));
        SendMessageW(hChat, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
        link_insert(a + hit, a + hit + wn, node, 4, i);
        pos = hit + wn;
        prev_end = t->off + t->len;
    }
    free(txt);
}
/* ---------- tool calls and tool results ---------- */
/* a model name for the message header: a file path (llama-server lists the .gguf path) becomes its file name */
static const char *model_label(const char *m)
{
    const char *b = m;
    if (strchr(m, '\\') || strstr(m, ".gguf"))
        for (const char *p = m; *p; p++)
            if (*p == '\\' || *p == '/')
                b = p + 1;
    return b;
}
static const char *role_label(int r) { return r == ROLE_USER ? "You" : r == ROLE_ASSIST ? "Assistant"
                                                                   : r == ROLE_TOOL     ? "Tool"
                                                                                        : "System"; }
/* a tool result: a collapsible block like thinking (render_node skips tool nodes while reasoning blocks are hidden) */
static void render_tool_result(Node *m)
{
    char h[240];
    if (m->diff && *m->diff)
    { /* a file change: what it did, as a diff card (shown with the reasoning blocks off too) */
        tv_diff_card(m->diff, g_rnode);
        if (!G.thoughts)
            return;
    }
    size_t full = strlen(m->content), n = full;
    const char *nm = m->tname && *m->tname ? m->tname : "tool";
    if (!full)
    {
        snprintf(h, sizeof h, "\xE2\x96\xB8 %.150s result (empty)\n", nm);
        re_add(h, strlen(h), cDim, CFE_BOLD, FACE);
        re_nl();
        return;
    }
    snprintf(h, sizeof h, "%.150s result (%u chars)%s", nm, (unsigned)full, m->elided ? "   - shortened in requests to save context" : "");
    if (n > 4000)
    {
        n = 4000;
        while (n && ((unsigned char)m->content[n] & 0xC0) == 0x80)
            n--;
    }
    while (n > 1 && (m->content[n - 1] == '\n' || m->content[n - 1] == '\r'))
        n--; /* the block adds its own line end */
    render_fold(h, m->content, n, 1, n < full ? "\n... (shortened in this view; the model received the full result)" : NULL);
}
static void render_tool_calls(const char *json, int live) { tv_calls(json, live); } /* toolview.h */
/* ---------- self-check (setting critique) ----------
   The answer that was checked (the draft) is folded once a revision follows it on the shown path: draft -> its
   self-check result -> the model's next reply, when that reply is not CRIT_NOCHANGE (then the draft IS the answer). */
static int draft_revised(const int *p, int i, int n)
{
    if (i + 2 >= n || cur->n[p[i + 1]].role != ROLE_TOOL || !crit_id(cur->n[p[i + 1]].tcid))
        return 0;
    for (int k = i + 2; k < n; k++)
    { /* the turn's answer after the self-check: the revision may check the critique with tools first */
        const Node *r = &cur->n[p[k]];
        if (crit_turn_start(r))
            return 0;
        if (r->role != ROLE_ASSIST)
            continue;
        if (busy && cur == genConv && p[k] == genNode)
            return 0; /* still being written: the draft stays open until it is done */
        if (*crit_answer(r->content) && !(r->tcalls && *r->tcalls))
            return !crit_nochange(r->content);
    }
    return 0;
}
/* the draft as a collapsible block (Think kind 2, state in Node.draft_open), its body rendered as markdown */
static void render_draft(const char *content)
{
    int open = g_rnode >= 0 && cur && g_rnode < cur->cnt && cur->n[g_rnode].draft_open == 1, id;
    char hdr[160];
    Think *t;
    LONG a;
    snprintf(hdr, sizeof hdr, "%s Draft answer, before the self-check (%u chars)", open ? "\xE2\x96\xBE" : "\xE2\x96\xB8", (unsigned)strlen(content));
    if (nthink == capthink)
    {
        capthink = capthink ? capthink * 2 : 8;
        thinks = (Think *)realloc(thinks, (size_t)capthink * sizeof(Think));
    }
    id = nthink++;
    re_track = 1;
    re_add(hdr, strlen(hdr), cDim, CFE_BOLD, FACE);
    re_track = 0;
    t = &thinks[id];
    t->node = g_rnode;
    t->kind = 2;
    t->collapsed = !open;
    t->hs = re_s;
    link_new(re_s, re_e, id, 2);
    re_nl();
    a = re_len();
    md_render(content, cFg);
    t = &thinks[id]; /* md_render may add folds of its own (charts, code): the array may have moved */
    t->a = a;
    t->b = re_len();
    re_nl();
    if (t->collapsed)
        set_hidden(t->a, t->b + 1, 1);
}
/* ---------- incremental chat view ----------
   Only the last rendered message can change while a chat is open (it streams, then gets Markdown-rendered), so
   render_all() keeps the offset of every rendered message and re-renders from the first message that differs. */
typedef struct
{
    int id;         /* node index */
    LONG off;       /* RichEdit character offset where this message starts */
    int nb, nl, nt; /* code blocks / links / think blocks that existed before it */
} RdNode;
static RdNode *g_rd;
static int g_rdn, g_rdcap, g_rd_key = -1;
static int g_rd_base; /* first path index shown: 0, or in the copilot panel the latest user message */
static void blocks_trunc(int nb, int nl, int nt)
{
    for (int i = nb; i < nblk; i++)
        free(blks[i].text);
    if (nb < nblk)
        nblk = nb;
    for (int i = nl; i < nlinks; i++)
        free(links[i].url);
    if (nl < nlinks)
        nlinks = nl;
    if (nt < nthink)
        nthink = nt;
}
/* the next render_all re-renders from node `id` on (the draft folds once its revision is done) */
static void rd_from_node(int id)
{
    for (int k = 0; k < g_rdn; k++)
        if (g_rd[k].id == id)
        {
            g_rdn = k + 1;
            return;
        }
}
/* tool results are reasoning-like detail: hidden together with the thinking blocks (Show reasoning blocks off) */
static int rd_shown(int node) { return !(cur->n[node].role == ROLE_TOOL && !G.thoughts && !(cur->n[node].diff && *cur->n[node].diff)); }
/* base: first path index shown (render_all). The separator line goes BEFORE a message when a shown one precedes it,
   so a message depends only on what is above it - hidden tool results in between need no re-render of earlier ones */
static void render_node(const int *p, int i, int n, int base)
{
    Node *m = &cur->n[p[i]];
    char hdr[96];
    if (!rd_shown(p[i]))
        return;
    for (int k = i - 1; k >= base; k--)
        if (rd_shown(p[k]))
        {
            re_rule(cBorder);
            break;
        }
    Node *pn = &cur->n[m->parent];
    int pos = 0;
    for (int k = 0; k < pn->nk; k++)
        if (pn->kids[k] == p[i])
            pos = k;
    int summ = (m->role == ROLE_SYS && i == 0); /* compression summary: always the first node */
    if (summ && m->loop)
        snprintf(hdr, sizeof hdr, "\xE2\x97\x8F  LlamaC Loop - session %d", cur->loop_part);
    else
        snprintf(hdr, sizeof hdr, "\xE2\x97\x8F  %s", summ ? "Summary of earlier messages" : m->role == ROLE_USER && m->loop ? "LlamaC Loop"
                                                                      : m->role == ROLE_USER && m->mid ? "You (while it worked)"
                                                                                                       : role_label(m->role));
    if (pn->nk > 1)
        snprintf(hdr + strlen(hdr), sizeof hdr - strlen(hdr), "     \xE2\x80\xB9 %d / %d \xE2\x80\xBA", pos + 1, pn->nk);
    re_add(hdr, strlen(hdr), m->role == ROLE_USER && !m->loop ? cUser : m->role == ROLE_TOOL || summ || m->loop ? cDim
                                                                                         : cAsst,
           CFE_BOLD, FACE);
    if (m->role == ROLE_ASSIST && !summ && m->model && *m->model)
    { /* which model wrote it: a chat can switch models, so per message */
        char mb[300];
        snprintf(mb, sizeof mb, "   %.250s", model_label(m->model));
        re_add(mb, strlen(mb), cDim, 0, FACE);
    }
    re_nl();
    if (summ && m->loop)
    {
        const char *note = "This session continues a long task with an empty context. The model gets this handoff note and your messages so far. ";
        char lb[80];
        re_add(note, strlen(note), cDim, CFE_ITALIC, FACE);
        if (cur->loop_prev[0])
        {
            snprintf(lb, sizeof lb, "Open session %d", loop_part_of(cur->loop_prev, cur->loop_part - 1));
            loop_link(cur->loop_prev, lb);
        }
        re_nl();
    }
    else if (summ)
    {
        const char *note = pn->nk > 1 ? "Older messages were compressed into this summary. Previous branch (\xE2\x80\xB9) shows the originals.\n"
                                      : "Older messages were compressed into this summary.\n";
        re_add(note, strlen(note), cDim, CFE_ITALIC, FACE);
    }
    for (int k = 0; k < m->na; k++)
    {
        char b[300], src[300];
        if (m->att[k].kind == ATT_TEXT && kb_att_path(m->att[k].name, src, sizeof src))
        { /* a knowledge passage: a click shows it and its document (kb_ui.h kb_src_menu) */
            re_add("\xE2\x96\xAB ", 4, cDim, 0, FACE);
            re_track = 1;
            re_add(m->att[k].name, strlen(m->att[k].name), cDim, CFE_UNDERLINE, FACE);
            re_track = 0;
            link_new(re_s, re_e, p[i], 6)->tok = k;
            re_nl();
            continue;
        }
        snprintf(b, sizeof b, "\xE2\x96\xAB %s\n", m->att[k].name);
        re_add(b, strlen(b), cDim, 0, FACE);
    }
    g_rnode = p[i];
    if (g_gen_live && busy && cur == genConv && p[i] == genNode)
    { /* the generating message: still reasoning -> the live block (it is the last node, so the block ends the chat) */
        int reasoning = m->reasoning[0] && !m->content[0] && !(m->tcalls && *m->tcalls);
        genPhase = reasoning ? 1 : m->content[0] ? 2 : 0;
        if (reasoning)
        {
            lt_begin(m->reasoning);
            return;
        }
    }
    /* a summary node keeps the original prompt in `reasoning` (for the chat-list "Copy original prompt"); never shown here */
    if (!summ && G.thoughts)
        render_think(m->reasoning, strlen(m->reasoning));
    if (m->role == ROLE_TOOL)
        render_tool_result(m);
    else
    {
        LONG ca = re_len();
        if (g_gen_live && busy && cur == genConv && p[i] == genNode && i == n - 1 && m->content[0] &&
            !(m->tcalls && *m->tcalls) && !strstr(m->content, "think>"))
        { /* still streaming (a re-render mid-reply: chat switch, copilot toggle): the complete units as markdown, the
             open unit plain, and live tracking resumes from here (render_all called live_reset) - rendering the
             partial text as final closed an open code fence and broke the live markdown for the rest of the reply */
            size_t L = strlen(m->content), e = tx_block_end(m->content, 0, L);
            if (e)
            {
                char *seg = xstrndup(m->content, e);
                md_render(seg, cFg);
                free(seg);
            }
            g_live_off = re_len();
            if (L > e)
                re_add(m->content + e, L - e, cFg, 0, FACE);
            sb_add(&g_live, m->content, L);
            g_live_done = e;
        }
        else if (m->role == ROLE_ASSIST && crit_call_in(m->tcalls) && draft_revised(p, i, n))
            render_draft(crit_answer(m->content)); /* self-check: the revision below replaces it (an inline <think>
                                                      block is left out: no fold inside the fold) */
        else
            render_content(m->content);
        if (m->ntk && !(busy && cur == genConv && p[i] == genNode))
            shade_tokens(p[i], ca, re_len());
        if (m->tcalls && *m->tcalls)
        {
            g_rpath = p; /* toolview.h: each call finds its result below */
            g_rpi = i;
            g_rpn = n;
            render_tool_calls(m->tcalls, busy && cur == genConv && p[i] == genNode);
            g_rpath = NULL;
        }
    }
    if (!(busy && cur == genConv && p[i] == genNode && i == n - 1)) /* still streaming: no closing newline yet */
        re_nl();
    if (i == n - 1 && cur->loop_next[0] && !(busy && cur == genConv))
    { /* LlamaC Loop: the task went on in a new chat (part of the last node, so it moves when a node is added) */
        char lb[80];
        snprintf(lb, sizeof lb, "Continued in session %d \xE2\x86\x92", loop_part_of(cur->loop_next, (cur->loop_part > 0 ? cur->loop_part : 1) + 1));
        re_nl();
        loop_link(cur->loop_next, lb);
        re_nl();
    }
}
static void plan_refresh(void);     /* planview.h: the plan card follows the chat */
static void files_chip_update(void); /* filesview.h: "N files changed" follows the chat */
static void prompt_sync(int force); /* presets.h: G follows the shown chat's prompt */
/* One rebuild of the shown chat, in three parts: rd_begin (what can stay, clear the rest), rd_node (one node of the
   path), rd_end (offsets kept for the next rebuild, scroll, repaint). render_all runs them at once; render_switch
   (another chat was chosen) runs the nodes in slices between messages, behind the loading overlay. */
typedef struct
{
    int *p, n, start, base, key, frozen, i;
    Conv *conv;
    ScrollKeep k;
    size_t wsum, wdone; /* progress: weight (bytes) of the nodes to render, and of those done */
} RdJob;
static int rd_key(void) { return (G.dark ? 1 : 0) | (G.thoughts ? 2 : 0) | (g_cp_on ? 4 : 0) | (g_colw << 3); }
static void rd_begin(RdJob *j)
{
    int *p = NULL, n = 0, start = 0, base = 0;
    memset(j, 0, sizeof *j);
    j->key = rd_key();
    SendMessageW(hChat, EM_HIDESELECTION, TRUE, 0); /* chat_find_jump showed its hit; rendering selects too */
    prompt_sync(0); /* every way of showing another chat ends here */
    g_pend.n = 0;
    if (g_pend.p)
        g_pend.p[0] = 0;
    live_reset(); /* whatever was streamed is re-rendered from the node below */
    g_lt.on = 0;  /* the live thinking block is part of the last message: removed with it, rebuilt by render_node */
    if (cur)
        n = conv_path(cur, &p);
    if (g_cp_on) /* the copilot panel shows only the latest exchange: the last user message and what followed it */
        for (int i = n - 1; i >= 0; i--)
            if (cur->n[p[i]].role == ROLE_USER)
            {
                base = i;
                break;
            }
    if (cur && cur == g_rd_conv && j->key == g_rd_key && base == g_rd_base && n > 0 && g_rdn > 0)
    {
        int d = 0;
        while (d < n && d < g_rdn && g_rd[d].id == p[d])
            d++;
        start = d;
        if (start > n - 1)
            start = n - 1;
        if (start > g_rdn - 1)
            start = g_rdn - 1;
        if (start < 0)
            start = 0;
        if (start < base)
            start = 0; /* a change before the shown exchange: rebuild */
    }
    keep_begin(&j->k);
    SendMessageW(hChat, WM_SETREDRAW, FALSE, 0);
    j->frozen = re_freeze(); /* richtext.h: ~20x cheaper inserts; thawed before the scroll position is set */
    if (start == 0)
    {
        SetWindowTextW(hChat, L"");
        blocks_clear();
        tanim_clear();
        g_rdn = 0;
        {
            PARAFORMAT2 pf;
            memset(&pf, 0, sizeof pf);
            pf.cbSize = sizeof pf;
            pf.dwMask = PFM_LINESPACING;
            pf.bLineSpacingRule = 5;
            pf.dyLineSpacing = 24;
            SendMessageW(hChat, EM_SETPARAFORMAT, 0, (LPARAM)&pf);
        }
        if (cur && n == 0 && !g_cp_on)
        {
            int sv = re_pt;
            re_pt = 20;
            re_nl();
            re_nl();
            re_add(" LlamaC\n", strlen(" LlamaC\n"), cAccent, CFE_BOLD, FACE);
            re_pt = 11;
            re_add("  Ask anything. Drop images or text files to attach them.\n", strlen("  Ask anything. Drop images or text files to attach them.\n"), cDim, 0, FACE);
            re_pt = sv;
        }
    }
    else
    {
        const RdNode *rn = &g_rd[start];
        SendMessageW(hChat, EM_SETSEL, (WPARAM)rn->off, (LPARAM)-1);
        SendMessageW(hChat, EM_REPLACESEL, FALSE, (LPARAM)L"");
        blocks_trunc(rn->nb, rn->nl, rn->nt);
        tanim_trunc(rn->off);
        g_rdn = start;
    }
    if (n > g_rdcap)
    {
        g_rdcap = n + 16;
        g_rd = (RdNode *)realloc(g_rd, (size_t)g_rdcap * sizeof(RdNode));
    }
    j->p = p;
    j->n = n;
    j->start = start;
    j->base = base;
    j->i = start;
    j->conv = cur;
}
static void rd_node(RdJob *j)
{
    int i = j->i, *p = j->p;
    if (j->frozen && g_gen_live && busy && cur == genConv && p[i] == genNode)
    { /* the streaming message (the last): its live thinking box asks for wrapped line numbers (lt_fit) */
        re_thaw(j->frozen);
        j->frozen = 0;
    }
    g_rd[i].id = p[i];
    g_rd[i].off = re_len();
    g_rd[i].nb = nblk;
    g_rd[i].nl = nlinks;
    g_rd[i].nt = nthink;
    if (i >= j->base) /* the nodes before base keep offset 0: nothing of them is shown */
        render_node(p, i, j->n, j->base);
    g_rdn = i + 1;
    j->i = i + 1;
}
/* The sidebar search has text: show its first hit in the chat (selected, a quarter down the view). Looks at the text
   as shown, so a hit inside a folded block or another branch of the chat is not reached. */
static int g_find_jump; /* a chat was picked while searching: jump once its rendering is done (rd_end) */
static void chat_find_jump(void)
{
    char *q = get_text(hSearch), *u;
    GETTEXTLENGTHEX gl_ = {GTL_NUMCHARS | GTL_PRECISE, 1200};
    GETTEXTEX gt;
    UFind f;
    size_t at, len;
    wchar_t *w;
    LONG n;
    g_find_jump = 0;
    n = (LONG)SendMessageW(hChat, EM_GETTEXTLENGTHEX, (WPARAM)&gl_, 0);
    if (!q[0] || n <= 0 || !(w = (wchar_t *)malloc(((size_t)n + 2) * sizeof(wchar_t))))
    {
        free(q);
        return;
    }
    memset(&gt, 0, sizeof gt);
    gt.cb = (DWORD)(((size_t)n + 1) * sizeof(wchar_t));
    gt.flags = GT_DEFAULT; /* a paragraph end is one character, as in the control's positions */
    gt.codepage = 1200;
    w[0] = 0;
    SendMessageW(hChat, EM_GETTEXTEX, (WPARAM)&gt, (LPARAM)w);
    u = u_from(w);
    ufind_init(&f, q);
    if (ufind(&f, u, strlen(u), &at, &len))
    {
        CHARRANGE cr;
        POINT sp, pt;
        RECT rc;
        cr.cpMin = MultiByteToWideChar(CP_UTF8, 0, u, (int)at, NULL, 0);
        cr.cpMax = cr.cpMin + MultiByteToWideChar(CP_UTF8, 0, u + at, (int)len, NULL, 0);
        g_follow = 0;
        g_scroll_prog++;
        if (!busy) /* visible while the focus stays in the list or search box; not while a reply is written */
            SendMessageW(hChat, EM_HIDESELECTION, FALSE, 0);
        SendMessageW(hChat, EM_EXSETSEL, 0, (LPARAM)&cr);
        SendMessageW(hChat, EM_GETSCROLLPOS, 0, (LPARAM)&sp);
        SendMessageW(hChat, EM_POSFROMCHAR, (WPARAM)&pt, cr.cpMin);
        GetClientRect(hChat, &rc);
        sp.y += pt.y - rc.bottom / 4;
        if (sp.y < 0)
            sp.y = 0;
        SendMessageW(hChat, EM_SETSCROLLPOS, 0, (LPARAM)&sp);
        g_scroll_prog--;
    }
    free(u);
    free(w);
    free(q);
}
static void rd_end(RdJob *j)
{
    g_rd_conv = j->conv;
    g_rd_key = j->key;
    g_rd_base = j->base;
    free(j->p);
    j->p = NULL;
    re_thaw(j->frozen);
    SendMessageW(hChat, WM_SETREDRAW, TRUE, 0);
    if (j->start == 0)
    { /* another chat, or a full rebuild: start at the bottom, following */
        g_follow = 1;
        j->k.follow = 1;
        j->k.jump = 1;
        j->k.sel.cpMin = j->k.sel.cpMax = 0;
    }
    j->k.frozen = 0; /* redraw is already back on, the repaint follows */
    keep_end(&j->k); /* the same chat: bottom while following, else the view stays where the user scrolled */
    InvalidateRect(hChat, NULL, TRUE);
    InvalidateRect(hMain, &rcHead, FALSE);
    plan_refresh();
    files_chip_update();
    if (g_find_jump)
        chat_find_jump();
}

/* ---------- chat switch in slices ----------
   A long chat takes a while to build (RichEdit inserts, markdown, code highlighting). Choosing it in the list
   shows it at once when the first RS_FIRST_MS are enough; otherwise the chat area gets an overlay (blank, with
   "Loading chat" and a progress bar once RS_SHOW_MS have passed) and main timer RS_TIMER builds the rest in slices
   that end as soon as a key or mouse button waits. Any other rebuild (render_all) first finishes the pending one,
   or drops it when the chat or the look changed meanwhile; so does every WM_COMMAND (main_window.h). */
#define RS_TIMER 8
#define RS_FIRST_MS 30.0
#define RS_SLICE_MS 60.0
#define RS_SHOW_MS 150.0
#define RS_RATE_FIRST 0.001 /* ms per byte of rd_weight before a slice has measured any: ~1 ms/KB (diff cards, measured) */
#define RS_RATE_MIN 0.0005  /* the least ever assumed */
static RdJob g_rj;
static double g_rs_t0;
static HWND hLoad; /* the overlay over the chat while it loads */
/* about what building a node costs, in bytes of plain text (progress, slice planning) */
static size_t rd_weight(const Conv *c, int id)
{
    const Node *m = &c->n[id];
    size_t w = 200, L;
    if (c != cur || !rd_shown(id))
        return 50;
    if (m->diff && *m->diff)
        w += 4 * strlen(m->diff) + 4000; /* a diff card: highlighted rows */
    if (m->role == ROLE_TOOL && !G.thoughts)
        return w;
    if (G.thoughts && m->reasoning)
        w += strlen(m->reasoning) / 4; /* folded */
    L = m->content ? strlen(m->content) : 0;
    w += m->role == ROLE_TOOL && L > 4000 ? 4000 : L; /* a tool result shows its first 4000 bytes */
    if (m->tcalls)
        w += strlen(m->tcalls);
    return w;
}
static void rs_place(void)
{ /* over the chat, above it in z-order */
    RECT r;
    if (!hLoad || !(GetWindowLongW(hLoad, GWL_STYLE) & WS_VISIBLE)) /* its own flag: the main window may be hidden */
        return;
    GetWindowRect(hChat, &r);
    MapWindowPoints(NULL, GetParent(hChat), (POINT *)&r, 2);
    SetWindowPos(hLoad, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE);
}
static void rs_hide(void)
{
    KillTimer(hMain, RS_TIMER);
    if (hLoad && IsWindowVisible(hLoad))
        ShowWindow(hLoad, SW_HIDE);
}
/* drops a pending switch half done: the next rebuild starts from scratch */
static void rs_abort(void)
{
    if (!g_rs_on)
        return;
    g_rs_on = 0;
    free(g_rj.p);
    g_rj.p = NULL;
    re_thaw(g_rj.frozen);
    SendMessageW(hChat, WM_SETREDRAW, TRUE, 0);
    g_rdn = 0;
    g_rd_conv = NULL;
    rs_hide();
    InvalidateRect(hChat, NULL, TRUE);
}
/* builds nodes for up to ms (with yield: also stops once input waits); 1 while more remains, 0 = done and shown */
static int rs_run(double ms, int yield)
{
    double t0 = qpc_ms(), el = 0;
    size_t wslice = 0; /* bytes built in this slice: their time predicts the next node's */
    while (g_rj.i < g_rj.n)
    {
        size_t w = rd_weight(g_rj.conv, g_rj.p[g_rj.i]);
        double rate = wslice ? el / (double)wslice : RS_RATE_FIRST;
        double est = (rate > RS_RATE_MIN ? rate : RS_RATE_MIN) * (double)w; /* plain text is cheaper per byte than a
                                                                                 diff card: never trust a low rate */
        if ((wslice || !yield) && el + est > ms)
            break; /* a big node would overrun the slice: it starts the next one (the first, before any, goes behind
                      the overlay; a timer slice always builds at least one node) */
        rd_node(&g_rj);
        g_rj.wdone += w;
        wslice += w;
        el = qpc_ms() - t0;
        if (el >= ms || (yield && el >= 4.0 && HIWORD(GetQueueStatus(QS_KEY | QS_MOUSEBUTTON))))
            break;
    }
    if (g_rj.i < g_rj.n)
        return 1;
    g_rs_on = 0;
    rd_end(&g_rj); /* the chat is painted again before the overlay goes: no flash of an empty area */
    rs_hide();
    return 0;
}
/* finishes a pending switch now */
static void rs_settle(void)
{
    if (g_rs_on && g_rj.conv != cur)
        rs_abort();
    else if (g_rs_on)
        rs_run(1e12, 0);
}
static void rs_tick(void)
{
    if (!g_rs_on || g_rj.conv != cur)
    { /* cur changed without a rebuild (cannot happen: every switch goes through render_all / render_switch) */
        rs_abort();
        KillTimer(hMain, RS_TIMER);
        return;
    }
    if (rs_run(RS_SLICE_MS, 1) && hLoad)
        InvalidateRect(hLoad, NULL, FALSE);
}
static LRESULT CALLBACK LoadProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m)
    {
    case WM_SETCURSOR:
        SetCursor(LoadCursorW(NULL, IDC_APPSTARTING));
        return TRUE;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps), md;
        RECT rc;
        HBITMAP bm, ob;
        HBRUSH br;
        int W, H;
        GetClientRect(h, &rc);
        W = rc.right;
        H = rc.bottom;
        if (W > 0 && H > 0)
        {
            md = CreateCompatibleDC(dc);
            bm = CreateCompatibleBitmap(dc, W, H);
            ob = (HBITMAP)SelectObject(md, bm);
            br = CreateSolidBrush(cBg);
            FillRect(md, &rc, br);
            DeleteObject(br);
            if (g_rs_on && qpc_ms() - g_rs_t0 >= RS_SHOW_MS && g_rj.wsum)
            { /* "Loading chat" over a thin bar, a little above the middle */
                int bw = W - 80 < 280 ? W - 80 : 280, bh = 4, x, y = H * 2 / 5;
                double f = (double)g_rj.wdone / (double)g_rj.wsum;
                RECT tr;
                HFONT of;
                HPEN op;
                HBRUSH obr;
                if (bw < 40)
                    bw = 40;
                x = (W - bw) / 2;
                SetBkMode(md, TRANSPARENT);
                SetTextColor(md, cDim);
                of = (HFONT)SelectObject(md, hFont);
                SetRect(&tr, 0, y - 34, W, y - 10);
                DrawTextW(md, L"Loading chat\x2026", -1, &tr, DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
                SelectObject(md, of);
                op = (HPEN)SelectObject(md, GetStockObject(NULL_PEN));
                br = CreateSolidBrush(cBorder);
                obr = (HBRUSH)SelectObject(md, br);
                RoundRect(md, x, y, x + bw + 1, y + bh + 1, bh, bh);
                SelectObject(md, obr);
                DeleteObject(br);
                if (f > 1)
                    f = 1;
                if ((int)(bw * f) >= bh)
                {
                    br = CreateSolidBrush(cAccent);
                    obr = (HBRUSH)SelectObject(md, br);
                    RoundRect(md, x, y, x + (int)(bw * f) + 1, y + bh + 1, bh, bh);
                    SelectObject(md, obr);
                    DeleteObject(br);
                }
                SelectObject(md, op);
            }
            BitBlt(dc, 0, 0, W, H, md, 0, 0, SRCCOPY);
            SelectObject(md, ob);
            DeleteObject(bm);
            DeleteDC(md);
        }
        EndPaint(h, &ps);
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}
static void rs_show(void)
{
    if (!hLoad)
    {
        WNDCLASSEXW wc;
        memset(&wc, 0, sizeof wc);
        wc.cbSize = sizeof wc;
        wc.lpfnWndProc = LoadProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.hCursor = LoadCursorW(NULL, IDC_APPSTARTING);
        wc.lpszClassName = L"LCLoad";
        RegisterClassExW(&wc);
        hLoad = CreateWindowExW(0, L"LCLoad", L"", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 10, 10, GetParent(hChat), NULL, wc.hInstance, NULL);
        if (!hLoad)
            return;
    }
    InvalidateRect(hLoad, NULL, FALSE);
    ShowWindow(hLoad, SW_SHOWNA);
    rs_place();
}

static void render_all(void)
{
    RdJob j;
    if (g_rs_on)
    {
        if (g_rj.conv == cur && g_rj.key == rd_key())
            rs_settle(); /* the switch is done first: what follows only adds to it */
        else
            rs_abort();
    }
    rd_begin(&j);
    while (j.i < j.n)
        rd_node(&j);
    rd_end(&j);
}
/* another chat was chosen: shown at once, or behind the loading overlay while it is built (see above) */
static void render_switch(void)
{
    rs_abort();
    if (g_cp_on || g_ev_on || (busy && cur == genConv))
    { /* the copilot panel shows one exchange; a test run and a streaming chat want the whole render at once */
        render_all();
        return;
    }
    rd_begin(&g_rj);
    for (int i = g_rj.start; i < g_rj.n; i++)
        g_rj.wsum += rd_weight(g_rj.conv, g_rj.p[i]);
    g_rs_on = 1;
    g_rs_t0 = qpc_ms();
    if (g_rj.start == 0)
        g_rd_conv = NULL; /* half built: no other rebuild may take it as done (rs_abort) */
    if (!rs_run(RS_FIRST_MS, 0))
        return;
    rs_show();
    InvalidateRect(hMain, &rcHead, FALSE); /* the new title now */
    plan_refresh();
    SetTimer(hMain, RS_TIMER, USER_TIMER_MINIMUM, NULL);
}

#endif /* LLAMAC_RENDER_H */
