/* compact.h - automatic session compression when free context is low
   Tier 1 (instant, no model call): old tool results - before the latest user message - are replaced by short stubs
   in requests (Node.elided). Tier 2 (only if tier 1 was not enough): the model summarizes the older part of the
   conversation. Both run once at the trigger point, so llama-server's prompt cache is invalidated once, not on
   every turn. With "Prepare compression early" the work starts while the user is idle, a bit before the limit;
   such an early summary is cancelled when the user sends a message that still fits. */
#ifndef LLAMAC_COMPACT_H
#define LLAMAC_COMPACT_H

/* The transcript is snapshotted on the UI thread (c->n may be realloc'ed by the UI while a
   background thread runs), so the worker thread never touches the Conv. */
typedef struct
{
    Conv *c;
    int keep; /* first node that stays; it is re-parented under the summary */
    char *txt;
    char *rec; /* exact record of the summarized part (loop.h loop_record), appended to the summary; NULL = none */
    char *body; /* the summary request in the chat's own context (build_summary_request); NULL = transcript only */
} CJob;

/* last attempt: after a failure the same conversation is not retried until its path grows by
   CRETRY nodes, so a server that cannot summarize is not hit after every turn */
#define CRETRY 6
static Conv *g_clast_conv;
static int g_clast_n, g_clast_fail;
/* why compact_start did not start a summary ("" = it did, or it was not asked): shown, never skipped silently
   (compact_maybe, main_window.h done_status, the context view's Compress now) */
static char g_cskip[240];
/* g_compact_early (the running summary was started early) and g_ccancel are declared in actions.h */
static volatile HINTERNET g_creq; /* the summary request, closed to cancel it */
static void compact_clip(SB *o, const char *s, size_t cap)
{
    size_t n = strlen(s), h, t, ts;
    if (n <= cap)
    {
        sb_add(o, s, n);
        return;
    }
    h = cap * 2 / 3;
    t = cap - h;
    while (h && ((unsigned char)s[h] & 0xC0) == 0x80)
        h--;
    ts = n - t;
    while (ts < n && ((unsigned char)s[ts] & 0xC0) == 0x80)
        ts++;
    sb_add(o, s, h);
    sb_puts(o, "\n[... clipped ...]\n");
    sb_add(o, s + ts, n - ts);
}
/* cap: most bytes per message and attachment; tcap: per tool result (cut first when the transcript is too long) */
static void compact_transcript(SB *o, Conv *c, const int *ids, int k, size_t cap, size_t tcap)
{
    for (int i = 0; i < k; i++)
    {
        Node *m = &c->n[ids[i]];
        if (m->role == ROLE_ROOT)
            continue;
        sb_puts(o, m->role == ROLE_SYS ? "earlier summary" : role_name(m->role));
        sb_puts(o, ": ");
        if (m->role == ROLE_SYS)
        { /* whole (a summary is short); its exact record is left out: it is carried over word for word anyway */
            const char *rec = strstr(m->content, LOOP_H_RECORD);
            size_t L = rec ? (size_t)(rec - m->content) : strlen(m->content);
            sb_add(o, m->content, tx_cut(m->content, L, 24000));
        }
        else if (m->role == ROLE_TOOL && m->elided == 2)
            tool_stub(o, c, ids, i); /* the same call follows: "repeated later" (a clipped copy read as a cut-off result) */
        else
            compact_clip(o, m->content, m->role == ROLE_TOOL ? (m->elided ? 400 : tcap) : cap);
        if (m->role == ROLE_USER && m->undone && *m->undone) /* else the summary reports undone changes as made */
            sb_printf(o, UNDONE_FMT, m->undone);
        sb_putc(o, '\n');
        if (m->tcalls && *m->tcalls)
        {
            sb_puts(o, "[tool calls: ");
            compact_clip(o, m->tcalls, 600);
            sb_puts(o, "]\n");
        }
        for (int a = 0; a < m->na; a++)
            if (m->att[a].kind == ATT_TEXT)
            {
                sb_puts(o, "[file ");
                sb_puts(o, m->att[a].name);
                sb_puts(o, "]\n");
                if (!m->att[a].elided)
                    compact_clip(o, m->att[a].data, cap);
                sb_putc(o, '\n');
            }
    }
}
static size_t compact_tlen(Conv *c, const int *ids, int k, size_t cap, size_t tcap)
{
    SB t = {0};
    size_t n;
    compact_transcript(&t, c, ids, k, cap, tcap);
    n = t.n;
    free(t.p);
    return n;
}
/* Tier 1: old tool results, results of calls repeated later, old knowledge passages (request.h ctx_elide).
   Returns the characters saved. */
static size_t compact_elide(Conv *c) { return ctx_elide(c); }
static char *llm_stream(const char *body, volatile HINTERNET *hslot, volatile LONG *cancel, const char *what, char *err, size_t es);
/* the finish_reason of this thread's last llm_stream ("length" = cut at max_tokens; "" = none came) */
static __declspec(thread) char t_llm_fin[32];
/* One streaming completion without tools, used for summaries (compression, summarize_file). Streaming, so closing
   the request stops generation on the server and progress can be shown. Closing *hslot cancels it; *cancel tells the
   caller it was cancelled. id_slot >= 0 pins a server slot. Returns the text, or NULL with the reason in err. */
static char *llm_complete(const char *system, const char *user, int max_tokens, int id_slot, volatile HINTERNET *hslot,
                          volatile LONG *cancel, const char *what, char *err, size_t es)
{
    SB body = {0};
    char *out;
    sb_puts(&body, "{\"messages\":[{\"role\":\"system\",\"content\":");
    sb_json(&body, system);
    sb_puts(&body, "},{\"role\":\"user\",\"content\":");
    sb_json(&body, user);
    /* Reasoning models think before the summary: measured ~2100 reasoning + ~700 summary tokens for an 8k-token
       transcript (Qwen3 27B). A reasoning budget (llama-server reasoning_budget_tokens) caps the thinking; thinking
       is not forced off, since some models answer enable_thinking:false with an empty reply. */
    if (cfg_compat(&G))
        /* OpenAI-compatible API: standard fields only. No temperature: current Claude models reject values below 1
           and OpenAI's reasoning models accept only the default; max_tokens is deprecated there */
        sb_printf(&body, "}],\"stream\":true,\"%s\":%d", prov_maxtok_key(G.provider), max_tokens);
    else
        sb_printf(&body, "}],\"stream\":true,\"max_tokens\":%d,\"temperature\":0.2", max_tokens);
    if (id_slot >= 0 && !cfg_compat(&G))
        sb_printf(&body, ",\"id_slot\":%d", id_slot);
    if (G.sumbud > 0 && !cfg_compat(&G))
        sb_printf(&body, ",\"reasoning_budget_tokens\":%d", G.sumbud);
    if (G.kwargs[0] && !cfg_compat(&G))
    {
        J *k = json_parse_strict(G.kwargs);
        if (k && k->t == J_OBJ)
            sb_printf(&body, ",\"chat_template_kwargs\":%s", G.kwargs);
        j_free(k);
    }
    if (G.model[0])
    {
        sb_puts(&body, ",\"model\":");
        sb_json(&body, G.model);
    }
    sb_putc(&body, '}');
    out = llm_stream(body.p, hslot, cancel, what, err, es);
    free(body.p);
    return out;
}
/* POST a streaming chat request (body: complete JSON), collect the answer; see llm_complete */
static char *llm_stream(const char *body, volatile HINTERNET *hslot, volatile LONG *cancel, const char *what, char *err, size_t es)
{
    SB content = {0}, buf = {0};
    Url u;
    HINTERNET ses = NULL, con = NULL, req = NULL;
    wchar_t *hd = NULL;
    DWORD status = 0, sz = sizeof status, got, last = GetTickCount();
    DWORD blen;
    char *safe = NULL;
    char tmp[8192], *out = NULL;
    long ntok = 0, nreason = 0, pn = 0, cn = 0;
    char fin[32] = "";
    Conn cc; /* one copy of server, key and type for the whole request (Settings may change meanwhile) */
    err[0] = 0;
    conn_get(&cc);
    safe = priv_out(cc.url, body, NULL); /* privacy_ui.h */
    if (safe)
        body = safe;
    blen = (DWORD)strlen(body);
    if (!url_parse(cc.url, conn_ep_chat(&cc), &u))
    {
        snprintf(err, es, "invalid server URL");
        conn_wipe(&cc);
        free(safe);
        return NULL;
    }
    ses = WinHttpOpen(L"llamac/1.0", http_access(cc.compat), NULL, NULL, 0);
    if (ses)
    {
        WinHttpSetTimeouts(ses, 5000, 5000, 30000, 900000); /* a slow model can think for minutes before the first summary token */
        con = WinHttpConnect(ses, u.host, u.port, 0);
    }
    if (con)
        req = WinHttpOpenRequest(con, L"POST", u.path, NULL, NULL, NULL, u.secure ? WINHTTP_FLAG_SECURE : 0);
    if (!req)
    {
        snprintf(err, es, "cannot connect to %s", cc.url);
        goto done;
    }
    InterlockedExchangePointer((PVOID volatile *)hslot, req);
    if (*cancel)
        goto done;
    hd = auth_headers(cc.key, 1);
    if (!WinHttpSendRequest(req, hd, (DWORD)-1, (LPVOID)body, blen, blen, 0) || !WinHttpReceiveResponse(req, NULL))
    {
        if (!*cancel)
        {
            DWORD e = GetLastError();
            if (e == ERROR_WINHTTP_TIMEOUT)
                snprintf(err, es, "no reply in time (timeout)");
            else
                snprintf(err, es, "cannot connect to %s: %s (error %lu)", cc.url, *winhttp_err(e) ? winhttp_err(e) : "network error", (unsigned long)e);
        }
        goto done;
    }
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &status, &sz, NULL);
    for (;;)
    {
        char *start, *nl, *look;
        size_t seen;
        if (!WinHttpReadData(req, tmp, sizeof tmp, &got))
        { /* a dropped connection is not the end of the stream: a cut-off summary must not replace the chat */
            if (!*cancel && !err[0])
                snprintf(err, es, "connection lost before the summary was complete");
            break;
        }
        if (!got)
            break;
        if (status != 200)
        {
            if (buf.n + got > HTTP_MAX_ERR)
                break; /* the error message is near the start */
            sb_add(&buf, tmp, got);
            continue;
        }
        seen = buf.n; /* the kept rest of the last read has no line break: search only the new bytes (a long line was rescanned per 8 KB) */
        sb_add(&buf, tmp, got);
        start = buf.p;
        look = buf.p + seen;
        while ((nl = (char *)memchr(look, '\n', (size_t)(buf.p + buf.n - look))) != NULL)
        {
            char *ln = start;
            *nl = 0;
            start = look = nl + 1;
            while (*ln == ' ')
                ln++;
            if (strncmp(ln, "data:", 5))
                continue;
            ln += 5;
            while (*ln == ' ')
                ln++;
            {
                J *r = json_parse(ln), *ch = j_idx(j_get(r, "choices"), 0), *d = j_get(ch, "delta");
                const char *c = j_str(j_get(d, "content")), *rc = delta_reasoning(d), *fr = j_str(j_get(ch, "finish_reason"));
                const char *em = j_str(j_get(j_get(r, "error"), "message"));
                J *tm = j_get(r, "timings"); /* llama-server, with timings_per_token (the in-chat summary request) */
                if (tm && j_get(tm, "prompt_n"))
                {
                    pn = (long)j_num(j_get(tm, "prompt_n"), 0);
                    cn = (long)j_num(j_get(tm, "cache_n"), 0);
                }
                if (em)
                    snprintf(err, es, "%.300s", em);
                if (c && *c)
                    sb_puts(&content, c), ntok++;
                if (rc && *rc)
                    nreason++;
                if (fr)
                    snprintf(fin, sizeof fin, "%s", fr);
                j_free(r);
            }
        }
        {
            size_t rest = (size_t)(buf.p + buf.n - start);
            memmove(buf.p, start, rest);
            buf.n = rest;
            buf.p[rest] = 0;
            if (rest > HTTP_MAX_LINE)
            { /* a line that never ends: a cut-off summary must not replace the chat */
                if (!err[0])
                    snprintf(err, es, "the server sent a line over 64 MB without a line break");
                break;
            }
        }
        if (GetTickCount() - last > 1500)
        {
            char st[200];
            last = GetTickCount();
            if (pn + cn > 0)
                snprintf(st, sizeof st, "%s: %ld thinking + %ld answer tokens so far (prompt %ld tokens, %ld from cache) ...",
                         what, nreason, ntok, pn + cn, cn);
            else
                snprintf(st, sizeof st, "%s: %ld thinking + %ld answer tokens so far ...", what, nreason, ntok);
            post_msg(MSG_STATUS, st);
        }
    }
    if (status != 200 && !*cancel)
    {
        J *r = json_parse(sbs(&buf));
        const char *m = j_str(j_get(j_get(r, "error"), "message"));
        snprintf(err, es, "HTTP %lu: %.300s", (unsigned long)status, m ? m : sbs(&buf));
        j_free(r);
    }
done:
    {
        HINTERNET h = (HINTERNET)InterlockedExchangePointer((PVOID volatile *)hslot, NULL);
        if (h)
            WinHttpCloseHandle(h);
    }
    if (con)
        WinHttpCloseHandle(con);
    if (ses)
        WinHttpCloseHandle(ses);
    conn_wipe(&cc);
    free(hd);
    free(buf.p);
    snprintf(t_llm_fin, sizeof t_llm_fin, "%s", fin);
    if (*cancel)
    {
        snprintf(err, es, "cancelled");
        free(content.p);
        free(safe);
        return NULL;
    }
    {
        const char *s = sbs(&content), *e = strstr(s, "</think>"); /* reasoning_format "none": inline thinking */
        if (e)
            s = e + 8;
        while (*s && isspace((unsigned char)*s))
            s++;
        if (*s && !err[0])
        {
            out = xstrdup(s);
            priv_restore(&out);
        }
        else if (!err[0])
            snprintf(err, es, nreason ? "the model used its whole token budget on reasoning (finish_reason %s)" : "the model returned an empty summary (finish_reason %s)", fin[0] ? fin : "?");
    }
    free(content.p);
    free(safe);
    return out;
}
static char *compact_summarize(const char *transcript, char *err, size_t es)
{
    SB t = {0};
    char *r;
    sb_puts(&t, SUM_TRANSCRIPT_HEAD);
    sb_puts(&t, transcript);
    sb_puts(&t, SUM_TRANSCRIPT_END);
    r = llm_complete(SUMMARY_PROMPT, sbs(&t), 6144, prov_sub_slot(G.provider, g_nslots), &g_creq, &g_ccancel, "Compressing older messages", err, es);
    free(t.p);
    return r;
}
static DWORD WINAPI compact_worker(LPVOID arg)
{
    CJob *j = (CJob *)arg;
    char err[400] = "";
    char *sum = NULL;
    if (j->body)
    { /* in the chat's context (cached prompt); its answer may carry a tool call written as text: loop_notes_clean */
        char *raw = llm_stream(j->body, &g_creq, &g_ccancel, "Compressing older messages", err, sizeof err);
        if (raw)
        {
            SB cl = {0};
            loop_notes_clean(&cl, loop_notes(raw));
            if (!strcmp(t_llm_fin, "length")) /* cut at its token limit: facts at the end would be lost (as for a
                                                  dropped connection, a cut-off summary must not replace the chat) */
                snprintf(err, sizeof err, "the in-chat summary was cut at its token limit");
            else if (cl.n >= 80)
                sum = xstrdup(cl.p);
            else
                snprintf(err, sizeof err, "the in-chat summary was too short");
            free(cl.p);
            free(raw);
        }
        if (!sum && !g_ccancel)
        { /* a server or template that refuses it, or no usable answer: the separate transcript request */
            char st[520];
            snprintf(st, sizeof st, "In-chat summary failed (%s): summarizing a transcript instead ...", err);
            post_msg(MSG_STATUS, st);
            err[0] = 0;
        }
    }
    if (!sum && !g_ccancel)
        sum = compact_summarize(j->txt, err, sizeof err);
    if (!sum && g_ccancel)
        snprintf(err, sizeof err, "cancelled");
    if (sum)
    {
        SB m = {0};
        sb_printf(&m, "%llu\n%d\n", (unsigned long long)(size_t)j->c, j->keep);
        sb_puts(&m, sum);
        if (j->rec)
        { /* identifiers word for word, whatever the model kept (the model's text never contains this heading:
             compact_transcript leaves the earlier record out) */
            char *old = strstr(m.p, LOOP_H_RECORD);
            if (old)
                m.n = (size_t)(old - m.p);
            while (m.n && (m.p[m.n - 1] == '\n' || m.p[m.n - 1] == ' '))
                m.n--;
            m.p[m.n] = 0;
            sb_puts(&m, "\n\n");
            sb_puts(&m, j->rec);
        }
        post_msg(MSG_COMPACTED, sbs(&m));
        free(m.p);
        free(sum);
    }
    else
    { /* "!reason" = failed */
        char m[420];
        snprintf(m, sizeof m, "!%s", err[0] ? err : "unknown error");
        post_msg(MSG_COMPACTED, m);
    }
    free(j->txt);
    free(j->rec);
    free(j->body);
    free(j);
    return 0;
}
/* Stop, or a message sent while an early summary runs: close the request (the server stops generating) */
static void compact_cancel(void)
{
    HINTERNET h;
    if (!g_compacting)
        return;
    InterlockedExchange(&g_ccancel, 1);
    h = (HINTERNET)InterlockedExchangePointer((PVOID volatile *)&g_creq, NULL);
    if (h)
        WinHttpCloseHandle(h);
}
/* est: tokens of the chat's next request (est_tokens), -1 = unknown. With room after it for the summary, the summary
   is asked for in the chat's own context (build_summary_request: the server's cached prompt is reused, nothing is
   clipped); else, with an OpenAI-compatible API, or when that request fails, from a separate transcript. */
static void compact_start(Conv *c, int early, int est)
{
    CJob *j;
    HANDLE h;
    int *p, n, cut, k;
    SB t = {0};
    size_t limit;
    if (g_compacting || !G.autocompact || ctx_lim() <= 0) /* the setting counts when /props failed */
        return;
    n = conv_path(c, &p);
    if (n < 8)
    {
        snprintf(g_cskip, sizeof g_cskip, "Compression skipped: the chat has %d messages, too few to summarize (8 needed). "
                                          "What is sent is shortened to fit instead.", n);
        free(p);
        return;
    }
    if (g_clast_fail && c == g_clast_conv && n < g_clast_n + CRETRY)
    {
        snprintf(g_cskip, sizeof g_cskip, "Compression skipped: the last attempt in this chat failed; the next one comes "
                                          "after %d more message(s). What is sent is shortened to fit meanwhile.", g_clast_n + CRETRY - n);
        free(p);
        return;
    }
    /* Cut before a user message so assistant tool_calls never get separated from their results.
       A long agent run may have no user message after the cut point: then cut before an assistant
       message instead - its tool results follow it, so the pairing still holds. */
    cut = n * 7 / 10;
    for (k = cut; k < n && c->n[p[k]].role != ROLE_USER; k++)
        ;
    if (k >= n)
        for (k = cut; k < n && c->n[p[k]].role != ROLE_ASSIST; k++)
            ;
    if (k >= n || k < 4)
    {
        snprintf(g_cskip, sizeof g_cskip, "Compression skipped: no place to cut the chat (too few messages before the "
                                          "recent part). What is sent is shortened to fit instead.");
        free(p);
        return;
    }
    /* keep the request well inside the server context (half the window) */
    limit = (size_t)(ctx_lim() * g_cpt / 2); /* not g_nctx: an OpenAI-compatible API has none (it was 0 there) */
    compact_transcript(&t, c, p, k, 6000, 6000);
    if (t.n > limit)
    { /* too long: tool results are cut first, as little as needed (the largest per-result size that fits), then
         all messages; never below the old fixed 800 bytes each */
        size_t lo, hi, best, cap = 6000;
        free(t.p);
        memset(&t, 0, sizeof t);
        if (compact_tlen(c, p, k, 6000, 800) <= limit)
            for (lo = 800, hi = 6000, best = 800; lo <= hi;)
            {
                size_t mid = (lo + hi) / 2;
                if (compact_tlen(c, p, k, 6000, mid) <= limit)
                    best = mid, lo = mid + 1;
                else
                    hi = mid - 1;
            }
        else
        {
            for (lo = 800, hi = 6000, best = 800; lo <= hi;)
            {
                size_t mid = (lo + hi) / 2;
                if (compact_tlen(c, p, k, mid, 800) <= limit)
                    best = mid, lo = mid + 1;
                else
                    hi = mid - 1;
            }
            cap = best;
            best = 800;
        }
        compact_transcript(&t, c, p, k, cap, best);
    }
    if (t.n > limit)
    { /* many short messages: clip the whole transcript (keeps its start and its most recent part) */
        SB t2 = {0};
        compact_clip(&t2, t.p, limit);
        free(t.p);
        t = t2;
    }
    g_clast_conv = c;
    g_clast_n = n;
    j = (CJob *)calloc(1, sizeof *j);
    j->c = c;
    j->keep = p[k];
    j->txt = t.p ? t.p : xstrdup("");
    {
        LoopState ls;
        SB r = {0};
        loop_scan_range(c, p, k, &ls);
        loop_record(&ls, &r);
        loop_free(&ls);
        j->rec = r.p; /* NULL when nothing to record */
    }
    if (!cfg_compat(&G) && est > 0)
    { /* room for the instruction (~300 tokens) and the summary: thinking (Summary budget) + ~900 answer tokens.
         The request sends results stubbed since the last request in full (elide_pending): est did not count them */
        int room = ctx_lim() - est - (int)(elide_pending(c, 0) / g_cpt) - 400, need = 1500 + (G.nothink ? 0 : G.sumbud > 0 ? G.sumbud : 2048);
        if (room >= need)
            j->body = build_summary_request(c, &G, SUMMARY_IN_CHAT, room < 6144 ? room : 6144, G.sumbud);
    }
    free(p);
    g_compacting = 1;
    act_kick(); /* the status line's working animation */
    g_compact_early = early;
    InterlockedExchange(&g_ccancel, 0);
    set_status(early ? "Preparing context compression while idle (sending a message cancels it) ..."
                     : "Compressing older messages to free context ...");
    h = CreateThread(NULL, 0, compact_worker, j, 0, NULL);
    if (h)
        CloseHandle(h);
    else
    {
        g_compacting = 0;
        free(j->txt);
        free(j->rec);
        free(j->body);
        free(j);
    }
}
/* The context passed `threshold` tokens (est = estimated prompt size): tier 1 first; tier 2 only if the
   estimate is still above it. Returns 1 when a summary was started. Tier 1 is counted first and applied after the
   summary request is built: its stubs change the prompt, and the in-chat summary must match the server's cache
   (it also sees those results in full). */
static int compact_maybe(Conv *c, int est, int threshold, int early)
{
    size_t saved;
    int tok;
    g_cskip[0] = 0;
    if (g_compacting || !G.autocompact)
        return 0;
    saved = ctx_elide_x(c, 0);
    tok = (int)(saved / g_cpt);
    if (est - tok > threshold)
        compact_start(c, early, est);
    if (early)
        g_cskip[0] = 0; /* preparing while idle: nothing is needed yet, so nothing to report */
    if (saved)
    {
        compact_elide(c);
        if (c == g_meas_conv && g_last_prompt_n > tok)
            g_last_prompt_n -= tok; /* keep est_tokens() in line with what the next request will send */
        if (!g_compacting)
        {
            char st[480];
            snprintf(st, sizeof st, "Context: old or repeated tool results and old knowledge passages shortened (about %d tokens saved).%s%s",
                     tok, g_cskip[0] ? " " : "", g_cskip);
            set_status(st);
        }
        save_all();
    }
    else if (g_cskip[0])
        set_status(g_cskip);
    return g_compacting;
}

#endif /* LLAMAC_COMPACT_H */
