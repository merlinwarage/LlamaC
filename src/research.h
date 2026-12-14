/* research.h - research: a sub-agent with its own context that investigates with read-only tools and returns a report
   The main model gives a self-contained task; the sub-agent runs its own tool loop (search, read, follow references)
   on this tool thread and only its final report enters the conversation, so the raw file contents never fill the
   main context. Same server, model, sampling and thinking settings as the chat. Runs on a tool-runner thread, never
   in a parallel batch (it uses g_req, the cancel handle Stop closes, and the KV slot like summarize_file). */
#ifndef LLAMAC_RESEARCH_H
#define LLAMAC_RESEARCH_H

#define RS_MAXROUNDS 16 /* tool rounds, then the report is asked for */
/* built-in tools the sub-agent gets (when registered and not switched off in the Tools dialog); MCP tools: those the
   chat's tool set sends. Nothing that changes files, asks the user or calls the model itself (summarize_file would
   overwrite the saved KV slot). */
static const char *const RS_TOOLS[] = {"list_directory", "read_file", "search_files", "grep", "glob", "find_symbol",
                                       "get_datetime", "memory_search", "memory_list", "read_guide", NULL};
/* sent to the sub-agent; MCP servers loaded on demand come as mcp_tools / mcp_call, like in the chat */
static int rs_keep(const Tool *t)
{
    if (t->kind == 0)
        return (str_in(t->rname, RS_TOOLS) || !strcmp(t->rname, "mcp_tools") || !strcmp(t->rname, "mcp_call")) &&
               !name_in_list(G.tooloff, t->name);
    return toolset_allows(G.toolset, t) && !mcp_srv_lazy(t->srv);
}
/* what the sub-agent may run: what it was sent, and the tools of MCP servers loaded on demand by their full name */
static int rs_allowed(const char *name)
{
    int ok = 0, i;
    tl_enter();
    i = tool_index_locked(name); /* "Read_File", "functions.grep": resolved as tool_execute_x runs them */
    if (i >= 0)
        ok = rs_keep(&g_tools[i]) || (g_tools[i].kind == 1 && toolset_allows(G.toolset, &g_tools[i]));
    tl_leave();
    return ok;
}

typedef struct
{
    SB content, reasoning;
    TcSet tc;
    char fin[32];
    long ntok, nreason;
} RsOut;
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
    if (!url_parse(cc.url, conn_ep_chat(&cc), &u))
    {
        snprintf(err, es, "invalid server URL");
        conn_wipe(&cc);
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
        char *start, *nl;
        if (!WinHttpReadData(req, tmp, sizeof tmp, &got))
        { /* a lost connection is not the end of the stream: never run tool calls with cut-off arguments */
            if (!g_stop && !err[0])
                snprintf(err, es, "connection lost during the sub-agent's reply");
            goto done;
        }
        if (!got)
            break;
        sb_add(&buf, tmp, got);
        if (status != 200)
            continue;
        start = buf.p;
        while ((nl = (char *)memchr(start, '\n', (size_t)(buf.p + buf.n - start))) != NULL)
        {
            char *ln = start;
            *nl = 0;
            start = nl + 1;
            while (*ln == ' ')
                ln++;
            if (strncmp(ln, "data:", 5))
                continue;
            ln += 5;
            while (*ln == ' ')
                ln++;
            {
                J *r = json_parse(ln), *ch = j_idx(j_get(r, "choices"), 0), *d = j_get(ch, "delta");
                const char *c = j_str(j_get(d, "content")), *rc = j_str(j_get(d, "reasoning_content")), *fr = j_str(j_get(ch, "finish_reason"));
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
                j_free(r);
            }
        }
        {
            size_t rest = (size_t)(buf.p + buf.n - start);
            memmove(buf.p, start, rest);
            buf.n = rest;
            buf.p[rest] = 0;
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
    if (g_stop && !err[0])
        snprintf(err, es, "stopped by the user");
    return ok;
}

static const char *RS_SYS =
    "You are a research sub-agent. Another assistant gave you the task below. It cannot see your work, only your final "
    "report, so the report must stand on its own.\n"
    "# How to work\n"
    "- Find the right places first (grep, glob, find_symbol, search_files, list_directory), then read only the parts that "
    "matter (read_file with offset/limit) and follow the references that the task depends on.\n"
    "- Never guess: report only what you have seen in a file or tool result. Several tool calls in one turn are fine.\n"
    "- Stop calling tools as soon as you can answer.\n"
    "# Report (your last message, no tool call)\n"
    "## Answer\nThe direct answer to the task.\n"
    "## Evidence\npath:line references with short exact quotes (or the sources you used).\n"
    "## Not verified\nWhat you could not find or confirm (or \"nothing\").\n"
    "Dense and exact: names, paths, signatures, numbers the other assistant will need. At most about 600 words unless "
    "the task asks for more.";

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
static char *research_call(J *a)
{
    const char *task = j_str(j_get(a, "task")), *where = j_str(j_get(a, "paths"));
    char *tools, err[400] = "", *report = NULL;
    int lim = ctx_lim() > 0 ? ctx_lim() : 8192, slot = -1, restore = 0, rounds = 0, ncalls = 0, final = 0, compat = cfg_compat(&G);
    size_t budget, cap;
    SB msgs = {0}, sys = {0}, user = {0}, steps = {0}, out = {0};
    if (!task || !*task)
        return xstrdup("Error: 'task' is required: say what to find out, with the context the sub-agent needs.");
    tools = tools_schema_filter(rs_keep);
    if (!tools)
        return xstrdup("Error: the research sub-agent has no tools to work with (set a file tools root folder in Settings).");
    { /* its whole conversation has to fit the context with room for the report */
        double b = (lim * 0.8 - 3000) * g_cpt;
        budget = b < 12000 ? 12000 : (size_t)b;
        cap = budget / 5;
        if (cap > TOOL_MAX_RESULT)
            cap = TOOL_MAX_RESULT;
        if (cap < 4000)
            cap = 4000;
    }
    sb_puts(&sys, RS_SYS);
    if (G.fsroot[0])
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
    sb_printf(&sys, "\nYou have at most %d tool rounds.", RS_MAXROUNDS);
    sb_puts(&user, task);
    if (where && *where)
    {
        sb_puts(&user, "\n\nStart with: ");
        sb_puts(&user, where);
    }
    sb_puts(&msgs, "[{\"role\":\"system\",\"content\":");
    sb_json(&msgs, sbs(&sys));
    sb_puts(&msgs, "},{\"role\":\"user\",\"content\":");
    sb_json(&msgs, sbs(&user));
    sb_putc(&msgs, '}');
    if (G.kvslot && !compat)
    { /* keep the chat's KV cache: another slot, or save slot 0 and restore it afterwards (as summarize_file) */
        if (g_nslots > 1)
            slot = 1;
        else if (g_slot_conv[0] && slot_action("save", g_slot_conv))
        {
            post_msg(MSG_KVSAVED, g_slot_conv);
            restore = 1;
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
            sb_puts(&msgs, ",{\"role\":\"user\",\"content\":\"Stop investigating now (tool rounds or context used up) and write your report from what you found.\"}");
        }
        sb_putc(&msgs, ']');
        body = build_sub_request(&G, msgs.p, tools, final, slot);
        msgs.p[--msgs.n] = 0;
        snprintf(what, sizeof what, final ? "Research: writing the report" : "Research: step %d", rounds + 1);
        post_msg(MSG_STATUS, what);
        if (!rs_stream(body, &o, what, err, sizeof err))
        {
            free(body);
            rs_out_free(&o);
            break;
        }
        free(body);
        if (!final && !strcmp(o.fin, "length"))
            tcs_drop_cut(&o.tc); /* a call cut at the token limit never runs */
        calls = final ? NULL : tcs_build(&o.tc);
        content = sbs(&o.content);
        content = loop_notes(content); /* reasoning_format none: inline thinking, up to the LAST </think> */
        if (!calls)
        {
            if (*content)
                report = xstrdup(content);
            else if (!final)
            { /* neither a call nor text: ask once more for the report */
                final = 1;
                sb_puts(&msgs, ",{\"role\":\"user\",\"content\":\"Write your report now.\"}");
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
            for (J *c = arr ? arr->child : NULL; c; c = c->next)
            {
                const char *id = j_str(j_get(c, "id")), *nm = j_str(j_get(j_get(c, "function"), "name")),
                           *ar = j_str(j_get(j_get(c, "function"), "arguments"));
                char *res, st[240];
                if (!nm)
                    nm = "";
                if (!ar)
                    ar = "{}";
                snprintf(st, sizeof st, "Research step %d: %.150s ...", rounds, nm);
                post_msg(MSG_STATUS, st);
                if (g_stop)
                    res = xstrdup("Stopped by the user.");
                else if (!rs_allowed(nm))
                    res = xstrdup("Error: this tool is not available to the research sub-agent (read-only tools only).");
                else
                    res = tool_execute_x(nm, ar, 1);
                ncalls++;
                rs_step(&steps, nm, ar);
                res = tool_cap(res, cap, nm);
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
    if (restore)
        slot_action("restore", g_slot_conv);
    if (report)
    {
        sb_printf(&out, "Research report (sub-agent, %d tool round%s, %d call%s", rounds, rounds == 1 ? "" : "s", ncalls, ncalls == 1 ? "" : "s");
        if (steps.n)
        {
            sb_puts(&out, ": ");
            sb_puts(&out, sbs(&steps));
            if (steps.n >= 900)
                sb_puts(&out, ", ...");
        }
        sb_puts(&out, "). Check what you rely on with read_file before you change code.\n\n");
        sb_puts(&out, report);
    }
    else
        sb_printf(&out, "Error: research failed after %d tool round%s: %s", rounds, rounds == 1 ? "" : "s", err[0] ? err : "unknown error");
    free(report);
    free(tools);
    free(msgs.p);
    free(sys.p);
    free(user.p);
    free(steps.p);
    return out.p;
}
static void research_register(void)
{ /* tool_add keeps an existing entry, so the tool order (and the server's cached prompt prefix) stays */
    if (!G.tools_on || !G.fsroot[0])
    {
        tool_del("research");
        return;
    }
    tool_add("research",
             "Delegate an investigation to a research sub-agent with its own context: it searches and reads files with read-only "
             "tools and returns only a short report with path:line evidence, so the raw file contents stay out of this "
             "conversation. Use it for questions that need many reads (how does X work, where is Y handled, what uses Z, "
             "which files matter for a change). It cannot see this conversation: give a complete task with the names and "
             "context it needs. Slower than one read: for a single known file, read it yourself.",
             "{\"type\":\"object\",\"properties\":{\"task\":{\"type\":\"string\",\"description\":\"What to find out, self-contained "
             "(the sub-agent sees only this)\"},\"paths\":{\"type\":\"string\",\"description\":\"Files or folders to start from, "
             "if known (optional)\"}},\"required\":[\"task\"]}",
             0, 0, "research", 1, 0);
}

#endif /* LLAMAC_RESEARCH_H */
