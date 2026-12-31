/* ctxview.h - "What is in the context" window: token counts per part of the request (server tokenizer),
   the largest tool results, per-model statistics, and buttons to shorten old tool results or compress now. */
#ifndef LLAMAC_CTXVIEW_H
#define LLAMAC_CTXVIEW_H

enum
{
    IDC_CV_TEXT = 100,
    IDC_CV_ELIDE,
    IDC_CV_COMPRESS,
    IDC_CV_CLOSE
};
static HWND hCtxView;
static void ctxview_fill(HWND e);

/* tokens in s by the server's tokenizer; falls back to the calibrated estimate when /tokenize fails */
static int count_tokens(const char *s, int *exact)
{
    SB b = {0};
    char *r;
    int n = -1;
    if (!*s)
        return 0;
    if (cfg_compat(&G))
        *exact = 0; /* /tokenize is llama-server's: an OpenAI-compatible API has none */
    if (!*exact) /* an earlier call failed (server unreachable): estimate the rest instead of waiting out each timeout */
        return (int)(strlen(s) / g_cpt);
    sb_puts(&b, "{\"content\":");
    sb_json(&b, s);
    sb_puts(&b, ",\"add_special\":false}");
    r = http_req_t(L"POST", "/tokenize", b.p, 30000);
    free(b.p);
    if (r)
    {
        J *j = json_parse(r);
        J *t = j_get(j, "tokens");
        if (t && t->t == J_ARR)
        {
            n = 0;
            for (J *c = t->child; c; c = c->next)
                n++;
        }
        j_free(j);
        free(r);
    }
    if (n < 0)
    {
        *exact = 0;
        n = (int)(strlen(s) / g_cpt);
    }
    return n;
}
static void cv_bar(SB *o, const char *label, int tok, int total, const char *note)
{
    int w = total > 0 ? (int)((long long)tok * 30 / total) : 0;
    sb_printf(o, "%-20s %8d  ", label, tok);
    for (int i = 0; i < 30; i++)
        sb_puts(o, i < w ? "\xE2\x96\x88" : (i == 0 && tok > 0 ? "\xE2\x96\x8F" : " "));
    if (note && *note)
    {
        sb_puts(o, "  ");
        sb_puts(o, note);
    }
    sb_putc(o, '\n');
}
static void ctxview_fill(HWND e)
{
    SB o = {0}, sys = {0}, usr = {0}, asst = {0}, tcall = {0}, tres = {0}, att = {0}, summ = {0};
    int *p, n, lim = ctx_lim(), exact = 1, ntool = 0, nel = 0, ntl = 0;
    char *tl, *dig, note[160];
    int big[5] = {-1, -1, -1, -1, -1};
    int cv_lastu = -1;
    int t_sys, t_agm, t_dig, t_sum, t_tools, t_usr, t_asst, t_tcall, t_tres, t_att, total;
    if (!cur)
        return;
    set_status("Counting tokens with the server's tokenizer ...");
    n = conv_path(cur, &p);
    sb_puts(&sys, sys_txt());
    sys_extra_refresh();
    if (g_env_txt)
    { /* the root folder note is counted with the system prompt */
        sb_puts(&sys, "\n\n");
        sb_puts(&sys, g_env_txt);
    }
    dig = !G.mem_on || cur->bare ? NULL : cur->digest ? (cur->digest[0] ? xstrdup(cur->digest) : NULL) : mem_digest_for(n ? cur->n[p[0]].content : "");
    tl = tools_schema_build();
    if (tl)
        for (const char *q = tl; *q; q++)
            ntl += !strncmp(q, "\"function\":{", 12);
    for (int i = 0; i < n; i++)
        if (turn_start(&cur->n[p[i]])) /* the same turn rule as the request (request.h keep_reasoning) */
            cv_lastu = i;
    for (int i = 0; i < n; i++)
    {
        Node *m = &cur->n[p[i]];
        if (m->role == ROLE_SYS)
        {
            sb_puts(&summ, m->content);
            sb_puts(&summ, m->reasoning);
            continue;
        }
        if (m->role == ROLE_USER)
        {
            sb_puts(&usr, m->content);
            if (m->remind)
                sb_puts(&usr, m->remind); /* the reminder stays with each message it was sent with */
            if (m->undone && *m->undone)
                sb_printf(&usr, UNDONE_FMT, m->undone);
        }
        else if (m->role == ROLE_ASSIST)
        {
            sb_puts(&asst, m->content);
            if (keep_reasoning(&G, m, i, cv_lastu, 0)) /* sent back with the message (request.h) */
                sb_puts(&asst, m->reasoning);
            if (m->tcalls)
                sb_puts(&tcall, m->tcalls);
        }
        else if (m->role == ROLE_TOOL)
        {
            ntool++;
            if (m->elided)
            {
                SB t = {0};
                nel++;
                tool_stub(&t, cur, p, i);
                sb_puts(&tres, sbs(&t));
                free(t.p);
            }
            else
            {
                sb_puts(&tres, m->content);
                for (int k = 0; k < 5; k++)
                    if (big[k] < 0 || strlen(m->content) > strlen(cur->n[big[k]].content))
                    {
                        memmove(big + k + 1, big + k, (size_t)(4 - k) * sizeof(int));
                        big[k] = p[i];
                        break;
                    }
            }
        }
        for (int a = 0; a < m->na; a++)
            if (m->att[a].kind == ATT_TEXT)
                sb_puts(&att, m->att[a].elided ? ATT_STUB : m->att[a].data);
    }
    t_sys = count_tokens(sbs(&sys), &exact);
    t_agm = g_agents_txt ? count_tokens(g_agents_txt, &exact) : 0;
    t_dig = dig ? count_tokens(dig, &exact) : 0;
    t_sum = count_tokens(sbs(&summ), &exact);
    t_tools = tl ? count_tokens(tl, &exact) : 0;
    t_usr = count_tokens(sbs(&usr), &exact);
    t_asst = count_tokens(sbs(&asst), &exact);
    t_tcall = count_tokens(sbs(&tcall), &exact);
    t_tres = count_tokens(sbs(&tres), &exact);
    t_att = count_tokens(sbs(&att), &exact);
    total = t_sys + t_agm + t_dig + t_sum + t_tools + t_usr + t_asst + t_tcall + t_tres + t_att;
    sb_printf(&o, "Context of \"%.80s\"  -  %s\r\n\r\n", cur->name, exact ? "counted by the server's tokenizer" : "ESTIMATED (/tokenize failed)");
    if (lim > 0)
        sb_printf(&o, "Context size %d   |   compression starts at %d   |   reply reserve %d\r\n\r\n", lim, ctx_trigger(lim), reply_reserve(&G, lim));
    else
        sb_puts(&o, "Context size unknown (server not reachable?)\r\n\r\n");
    cv_bar(&o, "System prompt", t_sys, total, "");
    cv_bar(&o, "AGENTS.md", t_agm, total, G.agentsmd ? "" : "off in Settings");
    cv_bar(&o, "Memory digest", t_dig, total, "");
    cv_bar(&o, "Summary", t_sum, total, "");
    snprintf(note, sizeof note, "%d tool(s), tool set: %s", ntl, toolset_name(G.toolset));
    cv_bar(&o, "Tool definitions", t_tools, total, note);
    cv_bar(&o, "User messages", t_usr, total, G.remind[0] ? "incl. reminders" : "");
    cv_bar(&o, "Assistant replies", t_asst, total, "");
    cv_bar(&o, "Tool calls", t_tcall, total, "");
    snprintf(note, sizeof note, "%d result(s), %d already shortened", ntool, nel);
    cv_bar(&o, "Tool results", t_tres, total, note);
    cv_bar(&o, "Attachments (text)", t_att, total, "");
    sb_puts(&o, "--------------------------------------------------------------------\r\n");
    sb_printf(&o, "%-20s %8d", "Total content", total);
    if (lim > 0)
        sb_printf(&o, "   (%d%% of the context)", (int)((long long)total * 100 / lim));
    sb_puts(&o, "\r\nThe chat template adds a few tokens per message on top of this.\r\n");
    if (cur == g_meas_conv && g_last_prompt_n > 0)
    {
        sb_printf(&o, "Last request measured by the server: %d prompt + %d generated tokens", g_last_prompt_n, g_last_pred_n);
        if (g_last_cache_n >= 0)
            sb_printf(&o, ", %d of the prompt reused from the server's cache (%d%%)", g_last_cache_n,
                      (int)((long long)g_last_cache_n * 100 / g_last_prompt_n));
        sb_puts(&o, ".\r\n");
    }
    if (cur->cache_req > 0 && cur->cache_tot > 0)
        sb_printf(&o, "Prompt cache in this chat since start: %lld request(s), %lld%% of %lld prompt tokens reused, %lld processed anew.\r\n"
                      "(A low share means the start of the prompt changes between requests: compression, fitting, an edited message.)\r\n",
                  cur->cache_req, cur->cache_hit * 100 / cur->cache_tot, cur->cache_tot, cur->cache_tot - cur->cache_hit);
    if (lim > 0 && !G.compact_pct && pred_reserve(G.model, lim) > 0)
        sb_printf(&o, "Longest recent reply of this model (+1/8, used for the reply reserve when larger): %d tokens.\r\n",
                  pred_reserve(G.model, lim));
    if (big[0] >= 0)
    {
        sb_puts(&o, "\r\nLargest tool results still sent in full:\r\n");
        for (int k = 0; k < 5 && big[k] >= 0; k++)
        {
            Node *m = &cur->n[big[k]];
            sb_printf(&o, "  ~%6d tok  %s\r\n", (int)(strlen(m->content) / g_cpt), m->tname ? m->tname : "tool");
        }
    }
    sb_puts(&o, "\r\nModel: ");
    sb_puts(&o, G.model[0] ? G.model : "(none selected)");
    sb_puts(&o, "\r\n");
    {
        SB r = {0};
        ms_report(&r);
        for (const char *q = sbs(&r); *q; q++)
        {
            if (*q == '\n')
                sb_putc(&o, '\r');
            sb_putc(&o, *q);
        }
        free(r.p);
    }
    {
        wchar_t *w = w_from(sbs(&o));
        SetWindowTextW(e, w);
        free(w);
    }
    set_status(exact ? "Context counted" : "Context estimated (the server's /tokenize did not answer)");
    free(o.p);
    free(sys.p);
    free(usr.p);
    free(asst.p);
    free(tcall.p);
    free(tres.p);
    free(att.p);
    free(summ.p);
    free(dig);
    free(tl);
    free(p);
}
static LRESULT CALLBACK CtxProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_ERASEBKGND)
        return erase_bg(h, (HDC)w);
    switch (m)
    {
    case WM_SIZE:
    {
        int W = LOWORD(l), H = HIWORD(l);
        MoveWindow(GetDlgItem(h, IDC_CV_TEXT), 10, 10, W - 20, H - 62, TRUE);
        MoveWindow(GetDlgItem(h, IDC_CV_ELIDE), 10, H - 42, 220, 32, TRUE);
        MoveWindow(GetDlgItem(h, IDC_CV_COMPRESS), 240, H - 42, 150, 32, TRUE);
        MoveWindow(GetDlgItem(h, IDC_CV_CLOSE), W - 100, H - 42, 90, 32, TRUE);
        return 0;
    }
    case WM_COMMAND:
        if (HIWORD(w) != BN_CLICKED)
            break;
        if (LOWORD(w) == IDC_CV_ELIDE && cur)
        {
            size_t s = compact_elide(cur);
            char st[160];
            if (s && cur == g_meas_conv && g_last_prompt_n > (int)(s / g_cpt))
                g_last_prompt_n -= (int)(s / g_cpt);
            snprintf(st, sizeof st, s ? "Old tool results shortened (about %d tokens)" : "No old tool results to shorten (only results before your latest message are)", (int)(s / g_cpt));
            if (s)
                save_all();
            ctxview_fill(GetDlgItem(h, IDC_CV_TEXT));
            set_status(st);
            InvalidateRect(hMain, NULL, FALSE);
        }
        else if (LOWORD(w) == IDC_CV_COMPRESS && cur)
        {
            if (busy || g_compacting)
                set_status("Busy - try again when the current reply or compression has finished");
            else
            {
                int on = G.autocompact;
                G.autocompact = 1; /* an explicit request works even with auto-compression off */
                g_clast_fail = 0;
                g_cskip[0] = 0;
                compact_start(cur, 0, est_tokens(cur));
                G.autocompact = on;
                if (!g_compacting)
                    set_status(g_cskip[0] ? g_cskip : "Nothing to compress yet");
                DestroyWindow(h);
            }
        }
        else if (LOWORD(w) == IDC_CV_CLOSE)
            DestroyWindow(h);
        return 0;
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC:
        SetTextColor((HDC)w, cFg);
        SetBkColor((HDC)w, cSurf);
        return (LRESULT)hbrSurf;
    case WM_CLOSE:
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        hCtxView = NULL;
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static void act_context(void)
{
    static int reg = 0;
    static HFONT mono;
    RECT r;
    HWND e;
    if (hCtxView)
    {
        ctxview_fill(GetDlgItem(hCtxView, IDC_CV_TEXT));
        SetForegroundWindow(hCtxView);
        return;
    }
    if (!reg)
    {
        WNDCLASSEXW wc;
        memset(&wc, 0, sizeof wc);
        wc.cbSize = sizeof wc;
        wc.lpfnWndProc = CtxProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
        wc.hbrBackground = NULL; /* erase_bg */
        wc.lpszClassName = L"LCCtx";
        RegisterClassExW(&wc);
        mono = CreateFontW(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Consolas");
        reg = 1;
    }
    GetWindowRect(hMain, &r);
    hCtxView = CreateWindowExW(0, L"LCCtx", L"What is in the context", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                               r.left + 100, r.top + 80, 860, 620, hMain, NULL, GetModuleHandleW(NULL), NULL);
    e = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
                        0, 0, 10, 10, hCtxView, (HMENU)IDC_CV_TEXT, NULL, NULL);
    SendMessageW(e, WM_SETFONT, (WPARAM)mono, TRUE);
    {
        HWND b1 = CreateWindowExW(0, L"BUTTON", L"Shorten old tool results", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 10, 10, hCtxView, (HMENU)IDC_CV_ELIDE, NULL, NULL);
        HWND b2 = CreateWindowExW(0, L"BUTTON", L"Compress now", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 10, 10, hCtxView, (HMENU)IDC_CV_COMPRESS, NULL, NULL);
        HWND b3 = CreateWindowExW(0, L"BUTTON", L"Close", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 10, 10, hCtxView, (HMENU)IDC_CV_CLOSE, NULL, NULL);
        SendMessageW(b1, WM_SETFONT, (WPARAM)hFont, TRUE);
        SendMessageW(b2, WM_SETFONT, (WPARAM)hFont, TRUE);
        SendMessageW(b3, WM_SETFONT, (WPARAM)hFont, TRUE);
    }
    apply_frame(hCtxView);
    {
        RECT cr;
        GetClientRect(hCtxView, &cr);
        SendMessageW(hCtxView, WM_SIZE, 0, MAKELPARAM(cr.right, cr.bottom));
    }
    ctxview_fill(e);
}

#endif /* LLAMAC_CTXVIEW_H */
