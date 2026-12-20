/* evalrun.h - Developer test mode, only in builds with /DLLAMAC_TOOLTEST:
     llamac.exe --run <prompt.txt> <out.json> [seconds]
   Sends the prompt as a user message in a new chat (a line "=== next turn ===" splits it into turns: each is sent in
   the same chat when the one before has finished) with the saved settings, with the window hidden, waits until the
   task is finished (no generation, no tool round, no compression a send waits for), writes what happened as JSON
   and exits. Meant for a COPY of the exe with its own data\ folder: tests/eval/run_eval.py makes one per run, writes
   the settings and checks the result. ask_user is answered "not available"; approvals need autoappr=1 in the
   settings (screenshot always asks: keep shot=0). The real code path runs: request building, fitting, compression,
   the LlamaC Loop, tool rounds. */
#ifndef LLAMAC_EVALRUN_H
#define LLAMAC_EVALRUN_H

#ifdef LLAMAC_TOOLTEST
#define EV_TIMER 9
static wchar_t g_ev_out[MAX_PATH];
#define EV_RUNNING (g_ev_out[0] != 0) /* an --run eval: WM_CLOSE never asks */
static char *g_ev_prompt;
static int g_ev_tmo = 600, g_ev_state, g_ev_idle, g_ev_errs, g_ev_gens;
static long long g_ev_ptok, g_ev_ctok, g_ev_gtok;
static DWORD g_ev_t0, g_ev_tstop;
static SB g_ev_errtxt;
#define EV_TURNS 16
#define EV_TURN_SEP "\n=== next turn ===\n"
static char *g_ev_turn[EV_TURNS];
static int g_ev_nturn, g_ev_cur;
static DWORD g_ev_tturn[EV_TURNS]; /* when each turn was sent */
static int g_ev_peak, g_ev_tpeak[EV_TURNS]; /* largest prompt of the run / of each turn (tokens): what the context held */

/* wWinMain: 1 when the command line asks for a run (g_ev_on set), -1 when it does but the prompt is unreadable */
static int ev_args(void)
{
    int argc = 0;
    size_t n = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv || argc < 4 || wcscmp(argv[1], L"--run"))
        return 0;
    g_ev_prompt = (char *)read_file(argv[2], &n);
    if (!g_ev_prompt)
        return -1;
    if (!strncmp(g_ev_prompt, "\xEF\xBB\xBF", 3))
        memmove(g_ev_prompt, g_ev_prompt + 3, strlen(g_ev_prompt + 3) + 1);
    for (char *q = g_ev_prompt, *z; q && g_ev_nturn < EV_TURNS; q = z ? z + strlen(EV_TURN_SEP) : NULL)
    {
        z = strstr(q, EV_TURN_SEP);
        if (z)
            *z = 0;
        g_ev_turn[g_ev_nturn++] = q;
    }
    wcsncpy(g_ev_out, argv[3], MAX_PATH - 1);
    if (argc > 4 && _wtoi(argv[4]) > 0)
        g_ev_tmo = _wtoi(argv[4]);
    g_ev_on = 1;
    G.copilot = 0;  /* no tray, no hotkey, no panel */
    G.updcheck = 0; /* no GitHub request */
    return 1;
}
static void ev_note_gen(int prompt_n, int cache_n, int pred_n)
{
    g_ev_gens++;
    g_ev_ptok += prompt_n > 0 ? prompt_n : 0;
    if (prompt_n > g_ev_peak)
        g_ev_peak = prompt_n;
    if (g_ev_cur > 0 && g_ev_cur <= EV_TURNS && prompt_n > g_ev_tpeak[g_ev_cur - 1])
        g_ev_tpeak[g_ev_cur - 1] = prompt_n;
    g_ev_ctok += cache_n > 0 ? cache_n : 0;
    g_ev_gtok += pred_n > 0 ? pred_n : 0;
}
static void ev_note_err(const char *t)
{
    g_ev_errs++;
    if (g_ev_errtxt.n < 2000)
    {
        sb_puts(&g_ev_errtxt, g_ev_errtxt.n ? "\n" : "");
        sb_puts(&g_ev_errtxt, t ? t : "");
    }
}
static int ev_is_err(const char *r)
{
    return r && (!strncmp(r, "Error", 5) || !strncmp(r, "Not run", 7) || !strncmp(r, "The user denied", 15));
}
static void ev_clip(SB *o, const char *s, size_t cap)
{
    size_t n = strlen(s ? s : "");
    char *t;
    if (n <= cap)
    {
        sb_json(o, s ? s : "");
        return;
    }
    t = xstrndup(s, tx_cut(s, n, cap));
    sb_json(o, t);
    free(t);
}
static void ev_finish(const char *status)
{
    SB o = {0};
    Conv *last = NULL;
    int calls = 0, terrs = 0, summaries = 0, first = 1, checks = 0;
    KillTimer(hMain, EV_TIMER);
    g_ev_state = 3;
    for (int i = 0; i < nconv; i++)
        if (!last || convs[i]->mod > last->mod || (convs[i]->mod == last->mod && convs[i]->loop_part > last->loop_part))
            last = convs[i];
    sb_puts(&o, "{\"status\":");
    sb_json(&o, status);
    sb_printf(&o, ",\"elapsed_ms\":%lu,\"model\":", (unsigned long)(GetTickCount() - g_ev_t0));
    sb_json(&o, G.model);
    sb_printf(&o, ",\"requests\":%d,\"prompt_tokens\":%lld,\"cache_tokens\":%lld,\"gen_tokens\":%lld,\"errors\":%d,\"error_text\":", g_ev_gens,
              g_ev_ptok, g_ev_ctok, g_ev_gtok, g_ev_errs);
    sb_json(&o, g_ev_errtxt.p ? g_ev_errtxt.p : "");
    sb_puts(&o, ",\"steps\":[");
    for (int ci = 0; ci < nconv; ci++)
    {
        Conv *c = convs[ci];
        int turn = 0;
        for (int i = 0; i < c->cnt; i++)
        {
            Node *m = &c->n[i];
            J *arr;
            if (turn_start(m))
                turn++;
            if (m->role == ROLE_SYS && !m->loop && m->content && *m->content)
                summaries++;
            if (m->role != ROLE_ASSIST || !m->tcalls || !*m->tcalls)
                continue;
            arr = json_parse(m->tcalls);
            for (J *e = arr ? arr->child : NULL; e; e = e->next)
            {
                const char *id = j_str(j_get(e, "id")), *nm = j_str(j_get(j_get(e, "function"), "name")),
                           *ar = j_str(j_get(j_get(e, "function"), "arguments")), *res = NULL;
                if (crit_id(id))
                { /* llamac's own self-check (setting critique), not a call the model made */
                    checks++;
                    continue;
                }
                for (int k = 0; id && k < c->cnt && !res; k++)
                    if (c->n[k].role == ROLE_TOOL && c->n[k].tcid && !strcmp(c->n[k].tcid, id))
                        res = c->n[k].content ? c->n[k].content : "";
                calls++;
                terrs += ev_is_err(res);
                sb_puts(&o, first ? "\n{\"tool\":" : ",\n{\"tool\":");
                first = 0;
                sb_json(&o, nm ? nm : "");
                sb_printf(&o, ",\"chat\":%d,\"turn\":%d,\"args\":", ci, turn);
                ev_clip(&o, ar, 400);
                sb_puts(&o, ",\"result\":");
                ev_clip(&o, res ? res : "(no result)", 400);
                sb_printf(&o, ",\"error\":%s,\"repeat_note\":%s}", ev_is_err(res) ? "true" : "false",
                          res && strstr(res, TOOL_REPEAT_HEAD) ? "true" : "false");
            }
            j_free(arr);
        }
    }
    sb_puts(&o, "],\"turn_ms\":[");
    for (int k = 0; k < g_ev_cur; k++)
        sb_printf(&o, "%s%lu", k ? "," : "", (unsigned long)((k + 1 < g_ev_cur ? g_ev_tturn[k + 1] : GetTickCount()) - g_ev_tturn[k]));
    sb_puts(&o, "],\"turn_peak\":[");
    for (int k = 0; k < g_ev_cur && k < EV_TURNS; k++)
        sb_printf(&o, "%s%d", k ? "," : "", g_ev_tpeak[k]);
    sb_printf(&o, "],\"peak_prompt\":%d", g_ev_peak);
    sb_printf(&o, ",\"tool_calls\":%d,\"tool_errors\":%d,\"chats\":%d,\"summaries\":%d,\"self_checks\":%d", calls, terrs, nconv, summaries, checks);
    /* the self-check critic's own requests (research.h); not in requests / prompt_tokens above, which are the chat's */
    sb_printf(&o, ",\"critic_requests\":%lld,\"critic_prompt_tokens\":%lld,\"critic_cache_tokens\":%lld,\"critic_gen_tokens\":%lld",
              (long long)g_crit_req, (long long)g_crit_ptok, (long long)g_crit_ctok, (long long)g_crit_gtok);
    ms_lock();
    {
        MStat *s = G.model[0] ? ms_find_locked(G.model, 0) : NULL;
        if (s)
            sb_printf(&o, ",\"bad_args\":%ld,\"arg_fixes\":%ld,\"unknown_tools\":%ld,\"outside_set\":%ld,\"repeats\":%ld,\"text_calls\":%ld,"
                          "\"edits\":%ld,\"edit_miss\":%ld,\"edit_fuzzy\":%ld,\"len_stops\":%ld",
                      s->badargs, s->argfix, s->unknown, s->outset, s->repeats, s->textcalls, s->edits, s->editmiss, s->editfuzzy, s->lenstops);
    }
    ms_unlock();
    sb_puts(&o, ",\"final\":");
    {
        const char *fin = "";
        if (last)
        {
            int *p, n = conv_path(last, &p);
            for (int i = n - 1; i >= 0; i--) /* "Checked: no changes." after a self-check: the answer is the draft above */
                if (last->n[p[i]].role == ROLE_ASSIST && last->n[p[i]].content && last->n[p[i]].content[0] &&
                    !(crit_nochange(last->n[p[i]].content) && i >= 2 && crit_id(last->n[p[i - 1]].tcid)))
                {
                    fin = last->n[p[i]].content;
                    break;
                }
            free(p);
        }
        sb_json(&o, fin);
    }
    sb_puts(&o, "}\n");
    write_file(g_ev_out, o.p, o.n);
    free(o.p);
    PostMessageW(hMain, WM_CLOSE, 0, 0);
}
/* end of WM_APP_INIT: the server's props are needed before the first request (models_apply), so they are read
   here synchronously, then the timer sends the prompt and watches for the end */
static void ev_start(void)
{
    if (g_ev_on != 1)
        return;
    refresh_models_sync();
    SetTimer(hMain, EV_TIMER, 250, NULL);
}
static void ev_tick(void)
{
    if (g_ev_on != 1)
        return;
    if (g_ev_state == 0)
    {
        wchar_t *w;
        if (G.tools_on && g_booting)
            return; /* MCP servers (the run's mcp.json) still starting: their tools belong in the first request */
        w = w_from(g_ev_turn[0]);
        new_chat();
        SetWindowTextW(hInput, w);
        free(w);
        g_ev_t0 = g_ev_tturn[0] = GetTickCount();
        g_ev_cur = 1;
        g_ev_state = 1;
        do_send();
        return;
    }
    if (g_ev_state == 1)
    {
        if (GetTickCount() - g_ev_t0 > (DWORD)g_ev_tmo * 1000)
        {
            g_ev_state = 2;
            g_ev_tstop = GetTickCount();
            if (busy)
                stop_gen();
            return;
        }
        if (!busy && !g_wait_gen && !g_queue_text)
        {
            if (++g_ev_idle >= 3 && g_ev_cur < g_ev_nturn)
            { /* the next turn, in the same chat */
                wchar_t *w = w_from(g_ev_turn[g_ev_cur]);
                SetWindowTextW(hInput, w);
                free(w);
                g_ev_tturn[g_ev_cur++] = GetTickCount();
                g_ev_idle = 0;
                do_send();
            }
            else if (g_ev_idle >= 3) /* idle for 3 ticks: a tool round or a loop session would have started meanwhile */
                ev_finish("done");
        }
        else
            g_ev_idle = 0;
        return;
    }
    if (g_ev_state == 2 && (!busy || GetTickCount() - g_ev_tstop > 15000))
        ev_finish("timeout");
}
#else
#define EV_RUNNING 0
static void ev_note_gen(int prompt_n, int cache_n, int pred_n)
{
    (void)prompt_n;
    (void)cache_n;
    (void)pred_n;
}
static void ev_note_err(const char *t) { (void)t; }
static void ev_start(void) {}
static void ev_tick(void) {}
#endif

#endif /* LLAMAC_EVALRUN_H */
