/* worker.h - Streaming worker thread (SSE) */
#ifndef LLAMAC_WORKER_H
#define LLAMAC_WORKER_H

/* ---------- streaming worker ---------- */
typedef struct
{
    char *body;
    char url[256];
    char key[256];
    int base_off;                     /* bytes already in the answer (prefill): token offsets start here */
    char save_id[40], restore_id[40]; /* KV cache per chat: save the slot for one chat, restore it for another */
    int compat;                       /* OpenAI-compatible API (cfg_compat): its paths, usage instead of timings */
    double cpt;                       /* chars per token at the start (estimate when the API sends no usage) */
} Job;
static int g_w_off;   /* worker: bytes of answer content received so far (for token offsets) */
#define TOK_KEEP 0.9f /* tokens at least this likely are not kept (they are never shaded) */

static int g_last_prompt_n, g_last_pred_n; /* file-scope in worker.h */
static int g_last_cache_n = -1;            /* prompt tokens reused from the server's cache (-1 = not reported) */
static int g_w_compat;                     /* the running job talks to an OpenAI-compatible API */
static DWORD g_w_t0;                       /* tick of the job's first streamed output (speed from usage, which has no timings) */
static int g_w_cut;                        /* worker: 1 = finish_reason "length", 2 = the server sent an error inside the stream */
static volatile LONG g_w_dropped;          /* tool calls of the last reply not run because they were cut (read by the UI at MSG_DONE) */
/* A server without per-token timings (APIs, Ollama, and Strata: it sends timings + usage once,
   in the last chunk): streamed characters / cpt give a live speed
   estimate (about one post per second) until real counts arrive, and the final figure when they never do. The estimate is status text only: it never sets
   g_last_prompt_n / g_last_pred_n (they drive compression and the cpt calibration). */
static double g_w_cpt;
static size_t g_w_chars; /* content + reasoning + tool-call argument bytes streamed */
static int g_w_usage;    /* real counts arrived (timings or the usage chunk) */
static int g_w_timed;    /* prompt + generated tokens of the timings seen in this reply, 0 = none */
static DWORD g_w_tlast;  /* tick of the last estimate posted */
/* llama-server sends timings with EVERY token (timings_per_token): the status line and gauge follow at most every
   200 ms (a status text change and a gauge repaint per token cost the UI thread); the last text waits in g_w_stb and
   is posted before MSG_DONE. g_last_* stay exact per token. */
static DWORD g_w_stt;
static int g_w_stp;
static char g_w_stb[420];
static void post_msg(int kind, const char *text)
{
    Msg *m = (Msg *)malloc(sizeof *m);
    m->kind = kind;
    m->text = xstrdup(text);
    if (!PostMessageW(hMain, WM_APP_MSG, 0, (LPARAM)m))
    { /* window gone or queue full: the payload is not delivered, so it is freed here */
        free(m->text);
        free(m);
    }
}
static void est_post(int final)
{
    char b[160];
    double secs = g_w_t0 ? (GetTickCount() - g_w_t0) / 1000.0 : 0;
    int n = (int)(g_w_chars / (g_w_cpt >= 1.2 ? g_w_cpt : 3.0) + 0.5), k;
    if (!g_w_chars)
        return;
    k = snprintf(b, sizeof b, "generated ~%d tok", n);
    if (secs > 0.2 && k > 0)
        k += snprintf(b + k, sizeof b - (size_t)k, " @ ~%.1f t/s", n / secs);
    if (final && k > 0)
        snprintf(b + k, sizeof b - (size_t)k, " ");
    post_msg(MSG_STATS, b);
}
/* " @ N t/s" of a timings field, "" when the server measured none (Strata: null for a fully cached prompt) */
static const char *rate_str(char *o, size_t os, J *t, const char *key)
{
    double v = j_num(j_get(t, key), 0);
    o[0] = 0;
    if (v > 0)
        snprintf(o, os, " @ %.1f t/s", v);
    return o;
}
static void handle_line(char *ln)
{
    while (*ln == ' ')
        ln++;
    if (strncmp(ln, "data:", 5))
        return;
    ln += 5;
    while (*ln == ' ')
        ln++;
    if (!strncmp(ln, "[DONE]", 6))
        return;
    J *r = json_parse(ln);
    if (!r)
        return;
    J *err = j_get(r, "error");
    if (err && err->t != J_NULL)
    {
        const char *m = j_str(j_get(err, "message"));
        g_w_cut = 2; /* the reply is not reliable: its tool calls are not run */
        post_msg(MSG_ERROR, m ? m : "Server error");
        j_free(r);
        return;
    }
    J *ch0 = j_idx(j_get(r, "choices"), 0), *d = j_get(ch0, "delta");
    const char *c = j_str(j_get(d, "content")), *rc = delta_reasoning(d);
    {
        J *pp = j_get(r, "prompt_progress"); /* return_progress: one update per prompt batch */
        if (pp)
        {
            char b[80];
            snprintf(b, sizeof b, "%d\t%d\t%d\t%d", (int)j_num(j_get(pp, "processed"), 0), (int)j_num(j_get(pp, "total"), 0),
                     (int)j_num(j_get(pp, "cache"), 0), (int)j_num(j_get(pp, "time_ms"), 0));
            post_msg(MSG_PROGRESS, b);
        }
    }
    {
        const char *fr = j_str(j_get(ch0, "finish_reason"));
        if (fr && !strcmp(fr, "length"))
        {
            g_w_cut = 1;
            post_msg(MSG_LENGTH, "");
        }
    }
    if (!g_w_t0 && ((rc && *rc) || (c && *c) || j_get(d, "tool_calls")))
        g_w_t0 = GetTickCount();
    if (rc && *rc)
        post_msg(MSG_REASONING, rc);
    if (c && *c)
    {
        J *lp = j_get(j_get(ch0, "logprobs"), "content");
        post_msg(MSG_CONTENT, c);
        if (lp && lp->t == J_ARR)
        { /* token probabilities ride on the delta the token produced; offsets count from the answer start */
            int off = g_w_off;
            for (J *t = lp->child; t; t = t->next)
            {
                const char *tok = j_str(j_get(t, "token"));
                double l = j_num(j_get(t, "logprob"), 0), pr = l < -50 ? 0 : exp(l);
                int len = tok ? (int)strlen(tok) : 0;
                if (tok && pr < TOK_KEEP)
                {
                    SB m = {0};
                    sb_printf(&m, "%d\t%d\t%.4f\t", off, len, pr);
                    for (J *a = j_get(t, "top_logprobs") ? j_get(t, "top_logprobs")->child : NULL; a; a = a->next)
                    {
                        const char *at = j_str(j_get(a, "token"));
                        double al = j_num(j_get(a, "logprob"), -99);
                        if (!at || strchr(at, '\x1E') || strchr(at, '\x1F'))
                            continue;
                        sb_puts(&m, at);
                        sb_printf(&m, "\x1F%.4f\x1E", al < -50 ? 0 : exp(al));
                    }
                    post_msg(MSG_UNCERTAIN, sbs(&m));
                    free(m.p);
                }
                off += len;
            }
        }
        g_w_off += (int)strlen(c);
    }
    {
        J *tcs = j_get(d, "tool_calls");
        if (tcs && tcs->t == J_ARR)
        {
            for (J *e = tcs->child; e; e = e->next)
            {
                const char *a = j_str(j_get(j_get(e, "function"), "arguments"));
                if (a)
                    g_w_chars += strlen(a);
            }
            tc_delta(tcs);
        }
    }
    if (c)
        g_w_chars += strlen(c);
    if (rc)
        g_w_chars += strlen(rc);
    J *t = j_get(r, "timings");
    if (t && t->t != J_OBJ)
        t = NULL;
    if (!t && !g_w_usage && g_w_t0 && GetTickCount() - (g_w_tlast ? g_w_tlast : g_w_t0) >= 1000)
    { /* live estimate, a second after the first token and then about once a second: nothing per token (llama-server's
         first token already brings timings, so it never gets here) */
        g_w_tlast = GetTickCount();
        est_post(0);
    }
    if (t)
    {
        char b[420], r1[40], r2[40];
        int pn = (int)j_num(j_get(t, "prompt_n"), 0);
        int cn = (int)j_num(j_get(t, "cache_n"), 0); // reused from KV cache
        int gn = (int)j_num(j_get(t, "predicted_n"), 0);
        int total_prompt = pn + cn;
        J *us = g_w_compat ? j_get(r, "usage") : NULL;
        if (us && us->t == J_OBJ && j_num(j_get(us, "prompt_tokens"), 0) > 0)
        { /* an OpenAI-style server that also sends timings (Ollama): its prompt_n is the WHOLE prompt (measured: 1840
             with 1839 cached), so the totals come from usage, the cached part from prompt_tokens_details */
            total_prompt = (int)j_num(j_get(us, "prompt_tokens"), 0);
            cn = (int)j_num(j_get(j_get(us, "prompt_tokens_details"), "cached_tokens"), 0);
            if (cn > total_prompt)
                cn = total_prompt;
            pn = total_prompt - cn;
            if (j_num(j_get(us, "completion_tokens"), 0) > 0)
                gn = (int)j_num(j_get(us, "completion_tokens"), 0);
        }
        if (g_nctx > 0)
        {
            int used = total_prompt + gn, free_ctx = g_nctx - used;
            if (free_ctx < 0)
                free_ctx = 0;
            snprintf(b, sizeof b,
                     "prompt %d tok (%d new, %d cached)%s   |   generated %d tok%s   |   ctx %d / %d (%d free)",
                     total_prompt, pn, cn, rate_str(r1, sizeof r1, t, "prompt_per_second"),
                     gn, rate_str(r2, sizeof r2, t, "predicted_per_second"),
                     used, g_nctx, free_ctx);
        }
        else
        {
            snprintf(b, sizeof b,
                     "prompt %d tok (%d new, %d cached)%s   |   generated %d tok%s",
                     total_prompt, pn, cn, rate_str(r1, sizeof r1, t, "prompt_per_second"),
                     gn, rate_str(r2, sizeof r2, t, "predicted_per_second"));
        }
        {
            int dn = (int)j_num(j_get(t, "draft_n"), 0), da = (int)j_num(j_get(t, "draft_n_accepted"), 0);
            if (dn > 0) /* speculative decoding is on: how many drafted tokens the model accepted */
                snprintf(b + strlen(b), sizeof b - strlen(b), "   |   draft %d%% accepted", da * 100 / dn);
        }
        if (g_ag_shared && !g_w_compat)
        { /* the first chat request after a sub-agent used its only slot: processed again means the prompt cache did
             not hold the chat (research.h) */
            g_ag_shared = 0;
            if (pn > 4096 && pn * 2 > total_prompt)
                snprintf(b + strlen(b), sizeof b - strlen(b), "   |   sub-agent replaced the cache: %d tokens again (raise llama-server --cache-ram, or Strata --conversation-cache-mib)", pn);
        }
        g_last_prompt_n = total_prompt;
        g_last_pred_n = gn;
        g_last_cache_n = cn;
        g_w_usage = 1; /* real counts: no estimate over them (Ollama's /v1 sends timings with its usage chunk) */
        g_w_timed = total_prompt + gn;
        snprintf(g_w_stb, sizeof g_w_stb, "%s", b);
        if (!g_w_stt || GetTickCount() - g_w_stt >= 200 || j_get(j_idx(j_get(r, "choices"), 0), "finish_reason"))
        {
            g_w_stt = GetTickCount();
            g_w_stp = 0;
            post_msg(MSG_STATS, g_w_stb);
        }
        else
            g_w_stp = 1;
    }
    else if ((t = j_get(r, "usage")) != NULL && t->t == J_OBJ)
    { /* OpenAI-compatible API: stream_options.include_usage sends the counts in a last chunk (choices empty). Also a
         llama.cpp-style server that reports usage but no timings */
        char b[300];
        int pn = (int)j_num(j_get(t, "prompt_tokens"), 0), gn = (int)j_num(j_get(t, "completion_tokens"), 0);
        double secs = g_w_t0 ? (GetTickCount() - g_w_t0) / 1000.0 : 0;
        /* Strata as an API: timings on the finish chunk, then the same counts as usage: the line with the speeds stays */
        if ((pn > 0 || gn > 0) && !(g_w_timed > 0 && g_w_timed == pn + gn))
        {
            int n = snprintf(b, sizeof b, "prompt %d tok   |   generated %d tok", pn, gn);
            g_w_usage = 1;
            if (secs > 0.2 && n > 0)
                snprintf(b + n, sizeof b - (size_t)n, " @ %.1f t/s", gn / secs);
            g_last_prompt_n = pn;
            g_last_pred_n = gn;
            { /* OpenAI style: prompt_tokens_details.cached_tokens when the API reports it */
                J *ct = j_get(j_get(t, "prompt_tokens_details"), "cached_tokens");
                g_last_cache_n = ct && ct->t == J_NUM ? (int)ct->num : -1;
            }
            post_msg(MSG_STATS, b);
        }
    }
    j_free(r);
}
/* KV cache per chat (llama-server --slot-save-path): save slot 0 under one chat's name, load another's.
   Only chats saved before are restored (the UI keeps that list), so the server is not asked for missing files.
   A failed action is reported; the prompt is then simply processed as usual. Returns 1 on success. */
/* c: the server to use (the worker passes its job's copy); NULL = the current settings (tool threads) */
static int slot_action_c(const Conn *c, const char *action, const char *conv_id)
{
    char ep[80], body[120], err[300], st[400];
    char *r;
    int ok;
    snprintf(ep, sizeof ep, "/slots/0?action=%s", action);
    snprintf(body, sizeof body, "{\"filename\":\"llamac-");
    for (const char *p = conv_id; *p && strlen(body) < 100; p++)
    {
        size_t L = strlen(body);
        body[L] = (isalnum((unsigned char)*p) || *p == '-') ? *p : '_';
        body[L + 1] = 0;
    }
    strcat(body, ".bin\"}");
    r = c ? http_req_cfg(c->url, c->key, c->compat, L"POST", ep, body, 180000, err, sizeof err)
          : http_req_x(L"POST", ep, body, 180000, err, sizeof err);
    ok = r != NULL;
    if (r)
    {
        J *j = json_parse(r);
        int n = (int)j_num(j_get(j, !strcmp(action, "save") ? "n_saved" : "n_restored"), -1);
        double ms = j_num(j_get(j_get(j, "timings"), !strcmp(action, "save") ? "save_ms" : "restore_ms"), 0);
        snprintf(st, sizeof st, !strcmp(action, "save") ? "KV cache of the previous chat saved (%d tokens, %.1f s)" : "KV cache of this chat restored (%d tokens, %.1f s)", n, ms / 1000);
        post_msg(MSG_STATUS, st);
        j_free(j);
        free(r);
    }
    else if (strstr(err, "501"))
        post_msg(MSG_STATUS, "KV cache per chat: the server was not started with --slot-save-path");
    else
    {
        snprintf(st, sizeof st, "KV cache per chat: %s failed (%.300s) - the prompt is processed normally", action, err);
        post_msg(MSG_STATUS, st);
    }
    return ok;
}
static int slot_action(const char *action, const char *conv_id) { return slot_action_c(NULL, action, conv_id); }
/* A tool thread (agent, summarize_file) used the single slot 0 for its own prompt and could not put the chat's KV cache
   back (the save or the restore failed): the UI then stops treating slot 0 as that chat's, so a chat switch does not
   save the tool's cache under the chat's name, and the chat's next request restores its saved file first. */
static void slot_lost(const char *conv_id)
{
    if (conv_id && *conv_id)
        post_msg(MSG_KVSLOT, conv_id);
}
static void stop_gen(void)
{
    g_stop = 1;
    HINTERNET h = (HINTERNET)InterlockedExchangePointer((PVOID volatile *)&g_req, NULL);
    if (h)
        WinHttpCloseHandle(h);
}
static DWORD WINAPI worker(LPVOID arg)
{
    Job *j = (Job *)arg;
    Url u;
    HINTERNET ses = NULL, con = NULL, req = NULL;
    SB buf = {0};
    wchar_t *hd = NULL;
    DWORD status = 0, sz = sizeof status, got;
    char tmp[8192];
    size_t blen = strlen(j->body);
    int lost = 0; /* the connection broke mid-stream (not Stop): the reply is incomplete */
    tc_reset();
    g_w_off = j->base_off;
    g_w_compat = j->compat;
    g_w_t0 = 0;
    g_w_cut = 0;
    g_w_cpt = j->cpt;
    g_w_chars = 0;
    g_w_usage = 0;
    g_w_timed = 0;
    g_w_tlast = 0;
    g_w_stt = 0;
    g_w_stp = 0;
    {
        Conn jc; /* the job's own copy of the server: the settings may change while it runs */
        snprintf(jc.url, sizeof jc.url, "%s", j->url);
        snprintf(jc.key, sizeof jc.key, "%s", j->key);
        jc.compat = j->compat;
        if (j->save_id[0] && !j->compat)
        {
            post_msg(MSG_STATUS, "Saving the KV cache of the previous chat ...");
            if (slot_action_c(&jc, "save", j->save_id))
                post_msg(MSG_KVSAVED, j->save_id); /* the UI remembers that this chat can be restored */
        }
        if (j->restore_id[0] && !j->compat && !g_stop)
        {
            post_msg(MSG_STATUS, "Restoring this chat's KV cache ...");
            if (!slot_action_c(&jc, "restore", j->restore_id))
                post_msg(MSG_KVFAIL, j->restore_id); /* file gone (e.g. deleted by hand): stop asking for it */
        }
        conn_wipe(&jc);
    }
    if (!url_parse(j->url, prov_ep_chat(j->compat), &u))
    {
        post_msg(MSG_ERROR, "Invalid server URL");
        goto done;
    }
    ses = WinHttpOpen(L"llamac/1.0", http_access(j->compat), NULL, NULL, 0);
    if (!ses)
    {
        post_msg(MSG_ERROR, "WinHttpOpen failed");
        goto done;
    }
    WinHttpSetTimeouts(ses, 5000, 5000, 30000, 0);
    con = WinHttpConnect(ses, u.host, u.port, 0);
    if (con)
        req = WinHttpOpenRequest(con, L"POST", u.path, NULL, NULL, NULL, u.secure ? WINHTTP_FLAG_SECURE : 0);
    if (!req)
    {
        post_msg(MSG_ERROR, "Cannot connect to server");
        goto done;
    }
    InterlockedExchangePointer((PVOID volatile *)&g_req, req);
    if (g_stop)
        goto done; /* Stop pressed during the KV save / restore or the connect: g_req was not published yet */
    hd = auth_headers(j->key, 1);
    if (!WinHttpSendRequest(req, hd, (DWORD)-1, j->body, (DWORD)blen, (DWORD)blen, 0) || !WinHttpReceiveResponse(req, NULL))
    {
        DWORD e = GetLastError();
        if (!g_stop)
        {
            char m[300];
            const char *why = winhttp_err(e);
            snprintf(m, sizeof m, "Connection to the server failed: %s (error %lu)", *why ? why : "network error", (unsigned long)e);
            post_msg(MSG_ERROR, m);
        }
        goto done;
    }
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &status, &sz, NULL);
    for (;;)
    {
        /* ask what has arrived and read only that: a synchronous WinHttpReadData waits until its buffer is FULL,
           so 8 KB reads delivered SSE events in bursts (measured with a 25 ms-per-event mock: the first 86 events
           came together after 2.2 s) */
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(req, &avail))
        {
            lost = !g_stop;
            break;
        }
        if (!avail)
            break; /* end of the response */
        if (!WinHttpReadData(req, tmp, avail < sizeof tmp ? avail : (DWORD)sizeof tmp, &got))
        {
            lost = !g_stop;
            break;
        }
        if (!got)
            break;
        if (status != 200)
        {
            if (buf.n + got > HTTP_MAX_ERR)
                break; /* the error message is near the start; the rest is not shown */
            sb_add(&buf, tmp, got);
            continue;
        }
        size_t seen = buf.n; /* the kept rest of the last read has no line break: search only the new bytes (a long line was rescanned per 8 KB) */
        sb_add(&buf, tmp, got);
        char *start = buf.p, *look = buf.p + seen, *nl;
        while ((nl = (char *)memchr(look, '\n', (size_t)(buf.p + buf.n - look))) != NULL)
        {
            *nl = 0;
            handle_line(start);
            start = look = nl + 1;
        }
        size_t rest = (size_t)(buf.p + buf.n - start);
        memmove(buf.p, start, rest);
        buf.n = rest;
        buf.p[rest] = 0;
        if (rest > HTTP_MAX_LINE)
        { /* a line that never ends: an error like a lost connection (no tool calls run) */
            lost = 2;
            break;
        }
    }
    if (status == 200)
    {
        if (buf.n && lost != 2)
            handle_line(buf.p);
        if (!g_w_usage)
            est_post(1); /* the server sent no counts: the final figure is the estimate */
        if (lost == 2)
            post_msg(MSG_ERROR, "The server sent a reply line over 64 MB without a line break - the reply is incomplete");
        else if (lost)
            post_msg(MSG_ERROR, "Connection to the server was lost - the reply is incomplete");
    }
    else if (!g_stop)
    {
        J *r = json_parse(sbs(&buf));
        const char *m = r ? j_str(j_get(j_get(r, "error"), "message")) : NULL;
        char e[600];
        snprintf(e, sizeof e, "HTTP %lu: %.500s", status, m ? m : sbs(&buf));
        post_msg(MSG_ERROR, e);
        j_free(r);
    }
done:
    {
        HINTERNET h = (HINTERNET)InterlockedExchangePointer((PVOID volatile *)&g_req, NULL);
        if (h)
            WinHttpCloseHandle(h);
    }
    if (con)
        WinHttpCloseHandle(con);
    if (ses)
        WinHttpCloseHandle(ses);
    free(hd);
    free(buf.p);
    free(j->body);
    SecureZeroMemory(j->key, sizeof j->key);
    free(j);
    {
        /* never run tool calls with cut-off arguments: Stop, a lost connection or a server error drop them all, a reply
           cut at Max tokens keeps only the complete ones */
        char *tj = NULL;
        int dropped = 0;
        if (g_stop || lost || g_w_cut == 2)
            ;
        else
        {
            if (g_w_cut == 1)
                dropped = tcs_drop_cut(&g_tcs);
            tj = tc_build();
        }
        InterlockedExchange(&g_w_dropped, dropped);
        if (tj)
        {
            post_msg(MSG_TOOLCALLS, tj);
            free(tj);
        }
    }
    if (g_w_stp)
    { /* the last speed / context line that the 200 ms throttle held back */
        g_w_stp = 0;
        post_msg(MSG_STATS, g_w_stb);
    }
    post_msg(MSG_DONE, "");
    return 0;
}

#endif /* LLAMAC_WORKER_H */
