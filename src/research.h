/* research.h - the agent tool: a sub-agent with its own context that works with a fixed set of tools and returns a
   report. The main model gives a self-contained task and a kind; the sub-agent runs its own tool loop on this tool
   thread and only its final report enters the conversation, so the raw file contents and command output never fill
   the main context. Kinds: research (read-only: files, MCP), review (reads, run_command when the chat has it: a
   second look at a change, changes nothing itself), check (runs the given commands; llamac appends each command's
   exit code and failure lines copied from the output, tx_cmd_digest), critique and code_review (the self-check
   llamac adds after a final answer, setting critique; code_review when the turn changed files: never offered to the
   model, run by the tool runner). Same server, model, sampling and thinking
   settings as the chat. Exists only where provider.h prov_subagents says so (llama.cpp: once /props gave the slot
   count); with 2+ slots pinned to its own (prov_sub_slot), with one it shares the chat's (saved / restored with the
   per-chat KV cache, else the server's prompt cache restores the chat). Runs on a tool-runner thread, never in a parallel batch (it uses g_req, the cancel handle
   Stop closes). The tool was called "research" before 2026-12-17 (config.h tooloff_migrate). */
#ifndef LLAMAC_RESEARCH_H
#define LLAMAC_RESEARCH_H

#define RS_MAXROUNDS 16 /* tool rounds, then the report is asked for */
#define AG_CMDS_MAX 4000 /* bytes of copied command results in a report */
enum
{
    AG_RESEARCH,
    AG_REVIEW,
    AG_CHECK,
    AG_CRITIQUE, /* the self-check (setting critique): not in the tool's schema, run only by the tool runner for a
                    call_crit_ id (t_ag_crit); reads files only when there is a root folder, else no tools */
    AG_CODEREV   /* the self-check of a turn that changed files (tools_core.h crit_code): the same rules */
};
static const char *const AG_KIND[] = {"research", "review", "check", CRIT_KIND, CRIT_KIND_CODE, NULL};
static int ag_selfcheck(int kind) { return kind == AG_CRITIQUE || kind == AG_CODEREV; }
/* built-in tools each kind gets (when registered and not switched off in the Tools dialog; run_command only when the
   chat's tool set has it); MCP tools: research only, those the chat's tool set sends. Nothing that changes files, asks
   the user or calls the model itself (summarize_file would overwrite the saved KV slot). */
static const char *const RS_TOOLS[] = {"list_directory", "read_file", "search_files", "grep", "glob", "find_symbol",
                                       "get_datetime", "memory_search", "memory_list", "read_guide", NULL};
static const char *const RV_TOOLS[] = {"list_directory", "read_file", "search_files", "grep", "glob", "find_symbol",
                                       "compare_lines", "read_guide", "run_command", NULL};
static const char *const CK_TOOLS[] = {"run_command", "read_file", "grep", "glob", "list_directory", "find_symbol", NULL};
static __declspec(thread) int t_ag_kind; /* the kind the running agent call has (tools_schema_filter takes no context) */
/* run_command exists and the chat's tool set and Tools list allow it (caller holds tl_enter) */
static int ag_cmd_ok_locked(void)
{
    for (int i = 0; i < g_ntools; i++)
        if (g_tools[i].kind == 0 && !strcmp(g_tools[i].rname, "run_command"))
            return tool_in_set(&g_tools[i]);
    return 0;
}
/* sent to the sub-agent; MCP servers loaded on demand come as mcp_tools / mcp_call, like in the chat */
static int rs_keep(const Tool *t)
{
    const char *const *list = t_ag_kind == AG_CHECK ? CK_TOOLS : t_ag_kind == AG_REVIEW || ag_selfcheck(t_ag_kind) ? RV_TOOLS : RS_TOOLS;
    if (ag_selfcheck(t_ag_kind) && !G.fsroot[0])
        return 0; /* nothing to read: it reasons on its own */
    if (t->kind == 0)
    {
        if (t_ag_kind == AG_RESEARCH && (!strcmp(t->rname, "mcp_tools") || !strcmp(t->rname, "mcp_call")))
            return !name_in_list(G.tooloff, t->name);
        if (!strcmp(t->rname, "run_command"))
            return str_in(t->rname, list) && tool_in_set(t);
        return str_in(t->rname, list) && !name_in_list(G.tooloff, t->name);
    }
    return t_ag_kind == AG_RESEARCH && toolset_allows(G.toolset, t) && !mcp_srv_lazy(t->srv);
}
/* what the sub-agent may run: what it was sent, and (research) the tools of MCP servers loaded on demand by their
   full name. rname gets the tool's real name ("" = unknown). */
static int rs_allowed(const char *name, char *rname, size_t rn)
{
    int ok = 0, i;
    rname[0] = 0;
    tl_enter();
    i = tool_index_locked(name); /* "Read_File", "functions.grep": resolved as tool_execute_x runs them */
    if (i >= 0)
    {
        ok = rs_keep(&g_tools[i]) || (t_ag_kind == AG_RESEARCH && g_tools[i].kind == 1 && toolset_allows(G.toolset, &g_tools[i]));
        snprintf(rname, rn, "%s", g_tools[i].rname);
    }
    tl_leave();
    return ok;
}

typedef struct
{
    SB content, reasoning;
    TcSet tc;
    char fin[32];
    long ntok, nreason;
    long ptok, ctok, gtok; /* the server's counts: prompt (cached part included), cached part, generated (0 = none) */
} RsOut;
/* the self-check critic's tokens so far, all its requests (the tool thread adds, evalrun.h writes them to out.json):
   requests, prompt tokens (cached part included), the cached part, generated tokens */
static volatile LONG64 g_crit_req, g_crit_ptok, g_crit_ctok, g_crit_gtok;
static void rs_out_free(RsOut *o)
{
    free(o->content.p);
    free(o->reasoning.p);
    tcs_reset(&o->tc);
    memset(o, 0, sizeof *o);
}
/* one streamed request; closing g_req (Stop) cancels it. 1 = complete, 0 = error in err */
static int rs_stream(const char *body, RsOut *o, const char *what, char *err, size_t es)
{
    SB buf = {0};
    Url u;
    HINTERNET ses = NULL, con = NULL, req = NULL;
    wchar_t *hd = NULL;
    DWORD status = 0, sz = sizeof status, got, last = GetTickCount();
    char tmp[8192];
    int ok = 0;
    Conn cc; /* one copy of server, key and type for the whole request (Settings may change meanwhile) */
    err[0] = 0;
    conn_get(&cc);
    char *safe = priv_out(cc.url, body, NULL); /* privacy_ui.h */
    if (safe)
        body = safe;
    if (!url_parse(cc.url, conn_ep_chat(&cc), &u))
    {
        snprintf(err, es, "invalid server URL");
        conn_wipe(&cc);
        free(safe);
        return 0;
    }
    ses = WinHttpOpen(L"llamac/1.0", http_access(cc.compat), NULL, NULL, 0);
    if (ses)
    {
        WinHttpSetTimeouts(ses, 5000, 5000, 30000, 900000); /* a long prompt and long thinking before the first token */
        con = WinHttpConnect(ses, u.host, u.port, 0);
    }
    if (con)
        req = WinHttpOpenRequest(con, L"POST", u.path, NULL, NULL, NULL, u.secure ? WINHTTP_FLAG_SECURE : 0);
    if (!req)
    {
        snprintf(err, es, "cannot connect to %s", cc.url);
        goto done;
    }
    InterlockedExchangePointer((PVOID volatile *)&g_req, req);
    if (g_stop)
        goto done;
    hd = auth_headers(cc.key, 1);
    if (!WinHttpSendRequest(req, hd, (DWORD)-1, (LPVOID)body, (DWORD)strlen(body), (DWORD)strlen(body), 0) || !WinHttpReceiveResponse(req, NULL))
    {
        if (!g_stop)
        {
            DWORD e = GetLastError();
            snprintf(err, es, e == ERROR_WINHTTP_TIMEOUT ? "no reply in time (timeout)" : "cannot connect to the server: %s (error %lu)",
                     *winhttp_err(e) ? winhttp_err(e) : "network error", (unsigned long)e);
        }
        goto done;
    }
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &status, &sz, NULL);
    for (;;)
    {
        char *start, *nl, *look;
        size_t seen;
        if (!WinHttpReadData(req, tmp, sizeof tmp, &got))
        { /* a lost connection is not the end of the stream: never run tool calls with cut-off arguments */
            if (!g_stop && !err[0])
                snprintf(err, es, "connection lost during the sub-agent's reply");
            goto done;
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
                J *tcs = j_get(d, "tool_calls");
                if (em)
                    snprintf(err, es, "%.300s", em);
                if (c && *c)
                    sb_puts(&o->content, c), o->ntok++;
                if (rc && *rc)
                    sb_puts(&o->reasoning, rc), o->nreason++;
                if (tcs && tcs->t == J_ARR)
                    tcs_delta(&o->tc, tcs);
                if (fr)
                    snprintf(o->fin, sizeof o->fin, "%s", fr);
                { /* token counts, read as worker.h does: an API / Ollama's usage first (Ollama's timings count the
                     whole prompt as new), else llama-server's timings (prompt_n = processed, cache_n = reused) */
                    J *tm = j_get(r, "timings"), *us = j_get(r, "usage");
                    if (cc.compat && us && us->t == J_OBJ && j_num(j_get(us, "prompt_tokens"), 0) > 0)
                    {
                        o->ptok = (long)j_num(j_get(us, "prompt_tokens"), 0);
                        o->ctok = (long)j_num(j_get(j_get(us, "prompt_tokens_details"), "cached_tokens"), 0);
                        o->gtok = (long)j_num(j_get(us, "completion_tokens"), 0);
                    }
                    else if (tm && tm->t == J_OBJ && !(cc.compat && o->ptok))
                    {
                        o->ctok = (long)j_num(j_get(tm, "cache_n"), 0);
                        o->ptok = (long)j_num(j_get(tm, "prompt_n"), 0) + o->ctok;
                        o->gtok = (long)j_num(j_get(tm, "predicted_n"), 0);
                    }
                }
                j_free(r);
            }
        }
        {
            size_t rest = (size_t)(buf.p + buf.n - start);
            memmove(buf.p, start, rest);
            buf.n = rest;
            buf.p[rest] = 0;
            if (rest > HTTP_MAX_LINE)
            { /* a line that never ends: never run tool calls with cut-off arguments */
                if (!err[0])
                    snprintf(err, es, "the server sent a line over 64 MB without a line break");
                goto done;
            }
        }
        if (GetTickCount() - last > 1500)
        {
            char st[240];
            last = GetTickCount();
            snprintf(st, sizeof st, "%s: %ld thinking + %ld answer tokens ...", what, o->nreason, o->ntok);
            post_msg(MSG_STATUS, st);
        }
    }
    if (status != 200 && !g_stop)
    {
        J *r = json_parse(sbs(&buf));
        const char *m = j_str(j_get(j_get(r, "error"), "message"));
        snprintf(err, es, "HTTP %lu: %.300s", (unsigned long)status, m ? m : sbs(&buf));
        j_free(r);
    }
    ok = status == 200 && !err[0] && !g_stop;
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
    conn_wipe(&cc);
    free(hd);
    free(buf.p);
    free(safe);
    if (g_stop && !err[0])
        snprintf(err, es, "stopped by the user");
    return ok;
}

/* what the sub-agent does now, on the agent call's line in the chat (toolview.h TState.prog): the call id is the
   one the runner is running on this thread */
static void ag_prog(const char *text)
{
    SB m = {0};
    if (!t_tool_id || !*t_tool_id)
        return;
    sb_printf(&m, "p\t%.63s\t", t_tool_id);
    sb_add(&m, text, tx_cut(text, strlen(text), 200));
    post_msg(MSG_TOOLSTATE, m.p);
    free(m.p);
}
/* the first string argument of a call, shortened, for the steps line: read_file(src/a.h) */
static void rs_step(SB *steps, const char *name, const char *args)
{
    J *a = json_parse(args);
    const char *v = NULL;
    for (J *c = a ? a->child : NULL; c && !v; c = c->next)
        if (c->t == J_STR && c->str && *c->str)
            v = c->str;
    if (steps->n < 900)
    {
        sb_puts(steps, steps->n ? ", " : "");
        sb_puts(steps, name);
        if (v)
        {
            size_t L = tx_cut(v, strlen(v), 60);
            sb_putc(steps, '(');
            sb_add(steps, v, L);
            sb_puts(steps, L < strlen(v) ? "...)" : ")");
        }
    }
    j_free(a);
}
static char *agent_call(J *a)
{
    const char *task = j_str(j_get(a, "task")), *where = j_str(j_get(a, "paths")), *ks = j_str(j_get(a, "kind"));
    char *tools, err[400] = "", *report = NULL, slotconv[40] = "";
    int lim = ctx_lim() > 0 ? ctx_lim() : 8192, slot, restore = 0, shared = 0, sent = 0, kvsave = 0, nskip = 0, rounds = 0, ncalls = 0, final = 0, compat = cfg_compat(&G), kind = -1, cmd_ok;
    size_t budget, cap, rmark = 0;
    SB msgs = {0}, sys = {0}, user = {0}, steps = {0}, out = {0}, cmds = {0};
    if (!task || !*task)
        return xstrdup("Error: 'task' is required: say what to do, with the names, paths and commands the sub-agent needs.");
    for (int k = 0; AG_KIND[k]; k++)
        if (!ks || !*ks ? k == AG_RESEARCH : !_stricmp(ks, AG_KIND[k]))
            kind = k;
    if (kind < 0 || ag_selfcheck(kind) != (t_ag_crit != 0)) /* the self-check kinds only as llamac's own call, and that
                                                               call only as one of them (it skips the Tools list) */
        return xstrdup("Error: 'kind' must be research, review or check.");
    if (!prov_subagents(G.provider, g_nslots))
    {
        return xstrdup("Error: the server's slot count is not known yet (it did not answer /props). Do the work yourself with your own tools.");
    }
    tl_enter();
    cmd_ok = ag_cmd_ok_locked();
    tl_leave();
    if (kind != AG_RESEARCH && !ag_selfcheck(kind) && !G.fsroot[0])
        return xstrdup(kind == AG_CHECK ? "Error: kind check runs commands in the file tools root folder, and no root folder is chosen (the user can choose one with the folder button in the main window). Run what you can yourself."
                                        : "Error: kind review reads files, and no file tools root folder is chosen (the user can choose one with the folder button in the main window). Use research for questions the MCP tools can answer.");
    if (kind == AG_CHECK && !cmd_ok)
        return xstrdup("Error: kind check runs commands, and run_command is not available in this chat (tool set, Tools list or Settings). Use research or review.");
    t_ag_kind = kind;
    tools = tools_schema_filter(rs_keep);
    if (!tools && !ag_selfcheck(kind)) /* the critic also works without tools: it reasons about the answer */
        return xstrdup("Error: the sub-agent has no tools to work with (the user can choose a file tools root folder with the folder button in the main window).");
    { /* its whole conversation has to fit the context with room for the report */
        double b = (lim * 0.8 - 3000) * g_cpt;
        budget = b < 12000 ? 12000 : (size_t)b;
        cap = budget / 5;
        if (cap > TOOL_MAX_RESULT)
            cap = TOOL_MAX_RESULT;
        if (cap < 4000)
            cap = 4000;
    }
    if (kind == AG_REVIEW)
    {
        sb_puts(&sys, RV_SYS);
        if (cmd_ok)
            sb_puts(&sys, RV_SYS_CMD);
        sb_puts(&sys, RV_SYS_REPORT);
    }
    else if (kind == AG_CRITIQUE)
    {
        sb_puts(&sys, CQ_SYS);
        if (tools)
            sb_puts(&sys, CQ_SYS_TOOLS);
        sb_puts(&sys, CQ_SYS_REPORT);
    }
    else if (kind == AG_CODEREV)
    {
        sb_puts(&sys, CR_SYS);
        if (tools)
            sb_puts(&sys, CR_SYS_TOOLS);
        if (tools && cmd_ok)
            sb_puts(&sys, CR_SYS_CMD);
        sb_puts(&sys, CR_SYS_REPORT);
    }
    else
        sb_puts(&sys, kind == AG_CHECK ? CK_SYS : RS_SYS);
    if (G.fsroot[0] && tools)
    {
        wchar_t rfull[MAX_PATH];
        if (fs_root(rfull, NULL))
        {
            char *r = u_from(rfull);
            sb_puts(&sys, "\n# Files\nYour file tools work inside this folder: ");
            sb_puts(&sys, r);
            sb_puts(&sys, ". Give paths relative to it.");
            free(r);
        }
    }
    if (tools)
        sb_printf(&sys, "\nYou have at most %d tool rounds.", RS_MAXROUNDS);
    sb_puts(&user, task);
    if (where && *where)
    {
        sb_puts(&user, "\n\nStart with: ");
        sb_puts(&user, where);
    }
    else if (j_get(a, "paths") && j_get(a, "paths")->t == J_ARR)
    { /* the schema asks for a string; a list of paths was dropped without a word */
        int np = 0;
        for (J *e = j_get(a, "paths")->child; e; e = e->next)
            if (j_str(e) && *j_str(e))
            {
                sb_puts(&user, np++ ? ", " : "\n\nStart with: ");
                sb_puts(&user, j_str(e));
            }
    }
    sb_puts(&msgs, "[{\"role\":\"system\",\"content\":");
    sb_json(&msgs, sbs(&sys));
    sb_puts(&msgs, "},{\"role\":\"user\",\"content\":");
    sb_json(&msgs, sbs(&user));
    sb_putc(&msgs, '}');
    slot = prov_sub_slot(G.provider, g_nslots); /* its own slot with 2+: the chat's (slot 0) keeps its KV cache */
    if (slot < 0 && !compat)
    { /* one slot, shared with the chat: with the per-chat KV cache, slot 0 is saved now and restored afterwards (that
         cache is saved under the chat's name on a chat switch: it must not be the sub-agent's); otherwise the
         server's RAM prompt cache brings the chat's prompt back, and worker.h reports it when it did not */
        snprintf(slotconv, sizeof slotconv, "%s", G.kvslot ? g_slot_conv : ""); /* the UI may change g_slot_conv */
        if (slotconv[0] && slot_action("save", slotconv))
        {
            post_msg(MSG_KVSAVED, slotconv);
            restore = 1;
        }
        else
        {
            shared = 1;
            kvsave = slotconv[0] != 0; /* the save failed: the slot is overwritten without a copy */
        }
    }
    for (;;)
    {
        RsOut o;
        char what[120], *body, *calls;
        const char *content;
        memset(&o, 0, sizeof o);
        if (!final && (rounds >= RS_MAXROUNDS || msgs.n > budget * 3 / 4))
        { /* out of rounds or context: the report now, from what it has */
            final = 1;
            sb_puts(&msgs, ",{\"role\":\"user\",\"content\":\"" RS_FORCE_REPORT "\"}");
        }
        sb_putc(&msgs, ']');
        body = build_sub_request(&G, msgs.p, tools, final, slot);
        msgs.p[--msgs.n] = 0;
        if (final)
            snprintf(what, sizeof what, "Agent (%s): writing the report", AG_KIND[kind]);
        else
            snprintf(what, sizeof what, "Agent (%s): step %d", AG_KIND[kind], rounds + 1);
        ag_prog(strchr(what, ':') + 2);
        post_msg(MSG_STATUS, what);
        sent = 1;
        if (!rs_stream(body, &o, what, err, sizeof err))
        {
            int lim_named = 0;
            free(body);
            rs_out_free(&o);
            if (!final && !g_stop && rmark && api_ctx_overflow(err, &lim_named))
            { /* the last round's results did not fit: drop them and ask for the report from what came before */
                msgs.n = rmark;
                msgs.p[msgs.n] = 0;
                final = 1;
                err[0] = 0;
                sb_puts(&msgs, ",{\"role\":\"user\",\"content\":\"" RS_FORCE_REPORT "\"}");
                continue;
            }
            break;
        }
        free(body);
        if (ag_selfcheck(kind))
        { /* what the self-check costs (eval out.json) */
            InterlockedIncrement64(&g_crit_req);
            InterlockedExchangeAdd64(&g_crit_ptok, o.ptok);
            InterlockedExchangeAdd64(&g_crit_ctok, o.ctok);
            InterlockedExchangeAdd64(&g_crit_gtok, o.gtok);
        }
        if (!o.fin[0])
        { /* the stream ended without a finish_reason: the server closed the connection mid-reply. Neither its text
             (a fragment) nor its calls (maybe cut) are used. */
            snprintf(err, sizeof err, "the server closed the connection before the reply was complete");
            rs_out_free(&o);
            break;
        }
        if (!final && !strcmp(o.fin, "length"))
            tcs_drop_cut(&o.tc); /* a call cut at the token limit never runs */
        calls = final ? NULL : tcs_build(&o.tc);
        /* a masked request: the sub-agent's tools and its report get the real values back (privacy_ui.h) */
        priv_restore_json(&calls);
        if (priv_restore(&o.content.p))
        {
            o.content.n = strlen(o.content.p);
            o.content.cap = o.content.n + 1;
        }
        content = sbs(&o.content);
        content = loop_notes(content); /* reasoning_format none: inline thinking, up to the LAST </think> */
        if (!calls)
        {
            if (*content)
                report = xstrdup(content);
            else if (!final)
            { /* neither a call nor text: ask once more for the report */
                final = 1;
                sb_puts(&msgs, ",{\"role\":\"user\",\"content\":\"" RS_REPORT_NOW "\"}");
                rs_out_free(&o);
                continue;
            }
            else
                snprintf(err, sizeof err, o.nreason ? "the sub-agent spent its reply on thinking (finish_reason %s)" : "the sub-agent returned an empty report (finish_reason %s)",
                         o.fin[0] ? o.fin : "?");
            rs_out_free(&o);
            break;
        }
        /* the assistant turn with its calls, then one result per call */
        rmark = msgs.n;
        sb_puts(&msgs, ",{\"role\":\"assistant\",\"content\":");
        if (*content)
            sb_json(&msgs, content);
        else
            sb_puts(&msgs, "null");
        if (!compat && G.keepthink > 0 && o.reasoning.n) /* its plan across its own rounds (request.h keep_reasoning) */
        {
            sb_puts(&msgs, ",\"reasoning_content\":");
            sb_json(&msgs, sbs(&o.reasoning));
        }
        sb_puts(&msgs, ",\"tool_calls\":");
        sb_puts(&msgs, calls);
        sb_putc(&msgs, '}');
        rounds++;
        {
            J *arr = json_parse(calls);
            int left = 0;
            for (J *c = arr ? arr->child : NULL; c; c = c->next)
                left++;
            for (J *c = arr ? arr->child : NULL; c; c = c->next, left--)
            {
                const char *id = j_str(j_get(c, "id")), *nm = j_str(j_get(j_get(c, "function"), "name")),
                           *ar = j_str(j_get(j_get(c, "function"), "arguments"));
                char *res, st[240], rn[64];
                if (!nm)
                    nm = "";
                if (!ar)
                    ar = "{}";
                snprintf(st, sizeof st, "Agent (%s) step %d: %.150s ...", AG_KIND[kind], rounds, nm);
                post_msg(MSG_STATUS, st);
                {
                    SB p = {0};
                    sb_printf(&p, "step %d: ", rounds);
                    {
                        SB one = {0};
                        rs_step(&one, nm, ar);
                        sb_puts(&p, sbs(&one));
                        free(one.p);
                    }
                    ag_prog(sbs(&p));
                    free(p.p);
                }
                if (g_stop)
                    res = xstrdup("Stopped by the user.");
                else if (!rs_allowed(nm, rn, sizeof rn))
                    res = xstrdup(kind == AG_RESEARCH ? "Error: this tool is not available to the research sub-agent (read-only tools only)."
                                                      : "Error: this tool is not available to this sub-agent.");
                else
                {
                    res = tool_execute_x(nm, ar, 1);
                    if (!res)
                        res = xstrdup("Error: the tool returned nothing.");
                    if (!strcmp(rn, "run_command") && cmds.n >= AG_CMDS_MAX)
                        nskip++;
                    else if (!strcmp(rn, "run_command"))
                    { /* the command and what it printed, copied for the report */
                        J *ca = json_parse(ar);
                        const char *cl = j_str(j_get(ca, "command"));
                        size_t L;
                        if (!cl || !*cl)
                            cl = "?";
                        L = strlen(cl);
                        sb_puts(&cmds, "- ");
                        sb_add(&cmds, cl, tx_cut(cl, L, 200));
                        sb_puts(&cmds, L > 200 ? "...\n" : "\n");
                        if (tx_cmd_digest(&cmds, res, AG_CMDS_MAX / 2) < 0)
                            sb_puts(&cmds, "  (not run)\n");
                        j_free(ca);
                    }
                }
                ncalls++;
                rs_step(&steps, nm, ar);
                { /* each result gets its share of what is left of the budget, so one round cannot overflow the context */
                    size_t room = budget * 9 / 10 > msgs.n ? (budget * 9 / 10 - msgs.n) / (size_t)(left > 0 ? left : 1) : 0, c1 = cap;
                    if (room < c1)
                        c1 = room < 1500 ? 1500 : room;
                    res = tool_cap(res, c1, rn[0] ? rn : nm); /* the real name: run_command keeps its tail (the errors) */
                }
                utf8_sanitize(res);
                sb_puts(&msgs, ",{\"role\":\"tool\",\"tool_call_id\":");
                sb_json(&msgs, id ? id : "");
                sb_puts(&msgs, ",\"content\":");
                sb_json(&msgs, res);
                sb_putc(&msgs, '}');
                free(res);
            }
            j_free(arr);
        }
        free(calls);
        rs_out_free(&o);
        if (g_stop)
        {
            snprintf(err, sizeof err, "stopped by the user");
            break;
        }
    }
    if (restore && !slot_action("restore", slotconv))
        slot_lost(slotconv);
    else if (kvsave && sent)
        slot_lost(slotconv);
    if (shared && sent)
        g_ag_shared = 1;
    if (report)
    {
        static const char *const tail[] = {"Check what you rely on with read_file before you change code.",
                                           "Check a finding in the code before you act on it.",
                                           "The command results below were copied from the output by llamac.",
                                           ""};
        sb_printf(&out, "Agent report (%s sub-agent, %d tool round%s, %d call%s", AG_KIND[kind], rounds, rounds == 1 ? "" : "s", ncalls, ncalls == 1 ? "" : "s");
        if (steps.n)
        {
            sb_puts(&out, ": ");
            sb_puts(&out, sbs(&steps));
            if (steps.n >= 900)
                sb_puts(&out, ", ...");
        }
        if (ag_selfcheck(kind))
            sb_puts(&out, ")."); /* its note (CQ_TAIL / CR_TAIL) goes after the report: what the model does next */
        else
            sb_printf(&out, "). %s", kind == AG_RESEARCH && !G.fsroot[0] ? "Check what you rely on before you act on it." : tail[kind]);
    }
    else if (ag_selfcheck(kind)) /* main_window.h msg_tools_done: no revision follows, the draft stands */
        sb_printf(&out, "Error: the self-check failed: %s.", err[0] ? err : "unknown error");
    else
        sb_printf(&out, "Error: the %s sub-agent failed after %d tool round%s: %s. %s", AG_KIND[kind], rounds, rounds == 1 ? "" : "s",
                  err[0] ? err : "unknown error", g_stop ? "" : "Do the work yourself with your own tools (do not call agent again for it).");
    if (kind != AG_RESEARCH)
    { /* what the commands printed, whatever the report says (also after a failure: it may have run some); before the
         report, because the main runner keeps the head of a long result */
        if (cmds.n)
        {
            sb_puts(&out, "\n\n## Command results (copied from the output by llamac)\n");
            sb_puts(&out, sbs(&cmds));
            if (nskip)
                sb_printf(&out, "(%d later command%s not shown)\n", nskip, nskip == 1 ? "" : "s");
        }
        else if (kind == AG_CHECK)
            sb_puts(&out, "\n\n## Command results (copied from the output by llamac)\nNo command was run.\n");
    }
    if (report)
    {
        sb_puts(&out, kind != AG_RESEARCH && cmds.n ? "\n## Report\n" : "\n\n");
        sb_puts(&out, report);
        if (ag_selfcheck(kind) && !crit_verdict_ok(report)) /* OK: the turn ends here (main_window.h msg_tools_done) */
            sb_puts(&out, kind == AG_CODEREV ? "\n\n---\n" CR_TAIL : "\n\n---\n" CQ_TAIL);
    }
    free(report);
    free(tools);
    free(msgs.p);
    free(sys.p);
    free(user.p);
    free(steps.p);
    free(cmds.p);
    return out.p;
}
/* registers the agent tool with the other built-in tools (tools on), so its place in the tools array is the same on
   every launch; tools.h tool_in_set leaves it out of the request while sub-agents are not possible (provider.h
   prov_subagents: llama.cpp before /props gave the slot count) or it has nothing to work with (no root folder and no
   MCP tools: without a root folder only research works, with the MCP tools). tool_add keeps an existing entry, so the
   tool order (and the server's cached prompt prefix) stays. */
static void agent_register(void)
{
    if (!G.tools_on)
    {
        tool_del("agent");
        return;
    }
    tool_add("agent",
             "Delegate work to a sub-agent with its own context (the same model). Only its short report enters this "
             "conversation, so the files and command output it reads do not fill your context. It cannot see this "
             "conversation: give a complete task with the names, paths and commands it needs. Kinds: "
             "research = answer a question: how something works, where it is handled, what uses it; "
             "review = a second look at a change you made: name the files and what the change must do; it reports defects "
             "with path:line; "
             "check = run a build or test command and get the result: exit code and the failure lines. "
             "No kind changes files: make the changes yourself. Its report is a summary, not the exact text: read code you "
             "will edit yourself (edit_file needs the exact lines). "
             "Slower than one call: for a single known file or a short command, do it yourself.",
             "{\"type\":\"object\",\"properties\":{\"kind\":{\"type\":\"string\",\"enum\":[\"research\",\"review\",\"check\"],"
             "\"description\":\"research (default), review or check\"},\"task\":{\"type\":\"string\",\"description\":\"What "
             "to do, self-contained (the sub-agent sees only this): the question, the change to review, or the commands to run\"},"
             "\"paths\":{\"type\":\"string\",\"description\":\"Files or folders to start from, if known (optional)\"}},"
             "\"required\":[\"task\"]}",
             0, 0, "agent", 1, 0);
}

#endif /* LLAMAC_RESEARCH_H */
