/* mcp.h - MCP client core: server config (mcp.json), JSON-RPC, tool discovery and tool calls */
#ifndef LLAMAC_MCP_H
#define LLAMAC_MCP_H

#define MCP_MAX_SRV 32
typedef struct McpSrv
{
    char name[64];
    int kind; /* 0 = stdio, 1 = HTTP (Streamable HTTP) */
    int timeout_ms, auto_all;
    char *auto_list;       /* auto_list: "\nname1\nname2\n" */
    CRITICAL_SECTION lock; /* one request at a time per server */
    LONG next_id;
    char proto[24];
    /* stdio */
    HANDLE job, hproc, hin, hout, hrd, ev;
    CRITICAL_SECTION wlock;
    volatile LONG want_id, dead;
    char *volatile resp;
    wchar_t *cmdline, *cwd, *env;
    int nocwd; /* mcp.json gives no "cwd": started in the root folder (when set), restarted when it changes */
    /* http */
    Url u;
    HINTERNET hses;
    char *hdrs;
    char sid[200];
    /* state for the MCP button in the input box */
    volatile LONG off;  /* switched off by the user (not started, no tools) */
    volatile LONG busy; /* being started or stopped */
    int going_on;       /* while busy: 1 starting, 0 stopping */
    int ok, ntools;
    char err[200];
    /* loaded on demand (mcp_lazy_refresh): size of its tool definitions as sent, mcp.json "onDemand" (-1 not set,
       0 false, 1 true), the first line of its initialize "instructions" (for the catalog), the current decision */
    size_t defbytes;
    int force;
    char info[160];
    volatile LONG lazy;
} McpSrv;
static McpSrv *g_srv[MCP_MAX_SRV];
static volatile int g_nsrv;
static volatile LONG g_booting;
static volatile LONG g_mcp_reload; /* a full reload frees and rebuilds g_srv: the menu must not read it meanwhile */

static char *mcp_stdio_exchange(McpSrv *s, long id, const char *msg, int timeout_ms, int cancel, char *err, size_t es);
static char *mcp_http_exchange(McpSrv *s, long id, const char *msg, int timeout_ms, int cancel, char *err, size_t es);
static int mcp_stdio_open(McpSrv *s, J *cfg, char *err, size_t es);
static int mcp_http_open(McpSrv *s, J *cfg, char *err, size_t es);
static void mcp_srv_stop(McpSrv *s);

/* one JSON-RPC request; returns the raw JSON-RPC response message (malloc) or NULL with err filled */
static char *mcp_rpc(McpSrv *s, const char *method, const char *params, int timeout_ms, int cancel, char *err, size_t es)
{
    SB m = {0};
    char *res;
    long id;
    EnterCriticalSection(&s->lock);
    id = (long)++s->next_id;
    err[0] = 0;
    sb_printf(&m, "{\"jsonrpc\":\"2.0\",\"id\":%ld,\"method\":", id);
    sb_json(&m, method);
    if (params)
    {
        sb_puts(&m, ",\"params\":");
        sb_puts(&m, params);
    }
    sb_putc(&m, '}');
    res = s->kind == 0 ? mcp_stdio_exchange(s, id, sbs(&m), timeout_ms, cancel, err, es) : mcp_http_exchange(s, id, sbs(&m), timeout_ms, cancel, err, es);
    free(m.p);
    LeaveCriticalSection(&s->lock);
    return res;
}
static void mcp_notify(McpSrv *s, const char *method)
{
    SB m = {0};
    char err[128];
    char *r;
    EnterCriticalSection(&s->lock);
    sb_puts(&m, "{\"jsonrpc\":\"2.0\",\"method\":");
    sb_json(&m, method);
    sb_putc(&m, '}');
    r = s->kind == 0 ? mcp_stdio_exchange(s, 0, sbs(&m), 5000, 0, err, sizeof err) : mcp_http_exchange(s, 0, sbs(&m), 10000, 0, err, sizeof err);
    free(r);
    free(m.p);
    LeaveCriticalSection(&s->lock);
}
/* returns the response if it is a JSON-RPC response with this id (used for SSE / line parsing) */
static char *mcp_match_response(const char *json, long id)
{
    J *r = json_parse(json);
    char *out = NULL;
    if (r && r->t == J_OBJ && !j_get(r, "method"))
    {
        J *i = j_get(r, "id");
        if (i && i->t == J_NUM && (long)i->num == id)
            out = xstrdup(json);
    }
    j_free(r);
    return out;
}

static void mcp_sanitize_name(char *dst, size_t cap, const char *src)
{
    size_t n = 0;
    for (; *src && n + 1 < cap; src++)
        dst[n++] = (isalnum((unsigned char)*src) || *src == '_' || *src == '-') ? *src : '_';
    dst[n] = 0;
}
static int mcp_autoapproved(McpSrv *s, const char *tool)
{
    char key[200];
    if (s->auto_all)
        return 1;
    if (!s->auto_list)
        return 0;
    snprintf(key, sizeof key, "\n%s\n", tool);
    return strstr(s->auto_list, key) != NULL;
}

static int mcp_handshake(McpSrv *s, int idx, char *err, size_t es, int *ntools)
{
    char *raw = mcp_rpc(s, "initialize", "{\"protocolVersion\":\"2025-06-18\",\"capabilities\":{},\"clientInfo\":{\"name\":\"llamac\",\"version\":\"1.0\"}}", 60000, 0, err, es);
    J *r;
    char cursor[512] = "";
    if (!raw)
        return 0;
    r = json_parse(raw);
    free(raw);
    if (!r || j_get(r, "error"))
    {
        const char *m = r ? j_str(j_get(j_get(r, "error"), "message")) : NULL;
        snprintf(err, es, "initialize failed: %.200s", m ? m : "invalid response");
        j_free(r);
        return 0;
    }
    {
        const char *pv = j_str(j_get(j_get(r, "result"), "protocolVersion")), *in = j_str(j_get(j_get(r, "result"), "instructions"));
        if (pv)
            strncpy(s->proto, pv, sizeof s->proto - 1);
        s->info[0] = 0;
        if (in)
        { /* first line, for the on-demand catalog (one line per server) */
            size_t n = strcspn(in, "\r\n");
            n = tx_cut(in, n, 150);
            snprintf(s->info, sizeof s->info, "%.*s", (int)n, in);
        }
    }
    j_free(r);
    mcp_notify(s, "notifications/initialized");
    for (int page = 0; page < 20; page++)
    {
        SB pr = {0};
        J *res, *arr;
        const char *nc;
        if (cursor[0])
        {
            sb_puts(&pr, "{\"cursor\":");
            sb_json(&pr, cursor);
            sb_putc(&pr, '}');
        }
        else
            sb_puts(&pr, "{}");
        raw = mcp_rpc(s, "tools/list", sbs(&pr), 30000, 0, err, es);
        free(pr.p);
        if (!raw)
            return 0;
        r = json_parse(raw);
        free(raw);
        if (!r || j_get(r, "error"))
        {
            const char *m = r ? j_str(j_get(j_get(r, "error"), "message")) : NULL;
            snprintf(err, es, "tools/list failed: %.200s", m ? m : "invalid response");
            j_free(r);
            return 0;
        }
        res = j_get(r, "result");
        arr = j_get(res, "tools");
        for (J *t = arr ? arr->child : NULL; t; t = t->next)
        {
            const char *nm = j_str(j_get(t, "name")), *ds = j_str(j_get(t, "description"));
            J *sc = j_get(t, "inputSchema");
            char sn[24], tn[80], full[72];
            SB sj = {0}, dsc = {0};
            if (!nm || !*nm)
                continue;
            mcp_sanitize_name(sn, sizeof sn, s->name);
            mcp_sanitize_name(tn, sizeof tn, nm);
            snprintf(full, sizeof full, "%.20s__%.40s", sn, tn);
            if (sc && sc->t == J_OBJ)
            {
                mcp_schema_clean(sc, nm, 1); /* tools_core.h: "$schema", generated titles */
                j_dump(&sj, sc);
            }
            sb_puts(&dsc, "[");
            sb_puts(&dsc, s->name);
            sb_puts(&dsc, "] ");
            sb_puts(&dsc, ds ? ds : "");
            tool_add(full, sbs(&dsc), sj.p ? sbs(&sj) : NULL, 1, idx, nm, 0, mcp_autoapproved(s, nm));
            s->defbytes += strlen(full) + dsc.n + (sj.p ? sj.n : 34) + 60; /* as tools_schema_filter writes it */
            free(sj.p);
            free(dsc.p);
            (*ntools)++;
        }
        nc = j_str(j_get(res, "nextCursor"));
        cursor[0] = 0;
        if (nc && *nc)
            strncpy(cursor, nc, sizeof cursor - 1);
        j_free(r);
        if (!cursor[0])
            break;
    }
    return 1;
}

static char *mcp_call_tool(int srv, const char *rname, J *args)
{
    McpSrv *s = (srv >= 0 && srv < g_nsrv) ? g_srv[srv] : NULL;
    char err[300] = "";
    SB pr = {0}, out = {0};
    char *raw;
    J *r, *res, *content;
    if (!s)
        return xstrdup("Error: MCP server is not available (try Settings > Reload MCP)");
    if (s->off || s->busy)
        return xstrdup("Error: this MCP server is switched off");
    sb_puts(&pr, "{\"name\":");
    sb_json(&pr, rname);
    sb_puts(&pr, ",\"arguments\":");
    if (args)
        j_dump(&pr, args);
    else
        sb_puts(&pr, "{}");
    sb_putc(&pr, '}');
    raw = mcp_rpc(s, "tools/call", sbs(&pr), s->timeout_ms, 1, err, sizeof err);
    free(pr.p);
    if (!raw)
    {
        sb_puts(&out, "Error: MCP call failed: ");
        sb_puts(&out, err[0] ? err : "no response");
        return out.p;
    }
    r = json_parse(raw);
    free(raw);
    if (!r)
        return xstrdup("Error: invalid response from the MCP server");
    if (j_get(r, "error"))
    {
        J *e = j_get(r, "error");
        const char *m = j_str(j_get(e, "message"));
        char code[40];
        snprintf(code, sizeof code, "%d", (int)j_num(j_get(e, "code"), 0));
        sb_puts(&out, "Error: MCP error ");
        sb_puts(&out, code);
        sb_puts(&out, ": ");
        sb_puts(&out, m ? m : "");
        j_free(r);
        return out.p;
    }
    res = j_get(r, "result");
    content = j_get(res, "content");
    if (j_get(res, "isError") && j_get(res, "isError")->num != 0)
        sb_puts(&out, "Error: ");
    int first = 1;
    for (J *c = content ? content->child : NULL; c; c = c->next)
    {
        const char *ty = j_str(j_get(c, "type")), *tx = j_str(j_get(c, "text"));
        if (!first)
            sb_putc(&out, '\n');
        first = 0;
        if (ty && !strcmp(ty, "text") && tx)
            sb_puts(&out, tx);
        else if (ty && !strcmp(ty, "image"))
        {
            sb_puts(&out, "[image omitted: ");
            sb_puts(&out, j_str(j_get(c, "mimeType")) ? j_str(j_get(c, "mimeType")) : "unknown type");
            sb_putc(&out, ']');
        }
        else if (ty && !strcmp(ty, "audio"))
            sb_puts(&out, "[audio omitted]");
        else if (ty && !strcmp(ty, "resource"))
        {
            J *rs = j_get(c, "resource");
            const char *t2 = j_str(j_get(rs, "text")), *uri = j_str(j_get(rs, "uri"));
            if (t2)
                sb_puts(&out, t2);
            else
            {
                sb_puts(&out, "[resource: ");
                sb_puts(&out, uri ? uri : "?");
                sb_putc(&out, ']');
            }
        }
        else if (ty && !strcmp(ty, "resource_link"))
        {
            sb_puts(&out, "[resource link: ");
            sb_puts(&out, j_str(j_get(c, "uri")) ? j_str(j_get(c, "uri")) : "?");
            sb_putc(&out, ']');
        }
        else if (tx)
            sb_puts(&out, tx);
    }
    if ((!content || !content->child) && j_get(res, "structuredContent"))
        j_dump(&out, j_get(res, "structuredContent"));
    j_free(r);
    return out.p ? out.p : xstrdup("(no output)");
}

/* ---------- MCP servers loaded on demand (setting mcplazy; tools_core.h mcp_lazy_plan) ----------
   Their tools stay registered (approval, model stats and a direct call by full name work as before) but are not sent:
   tool_in_set leaves them out and two built-in tools stand for them. mcp_tools returns the definitions the model
   asks for; mcp_call checks the arguments against the real schema, asks for approval like a direct call and runs it.
   The tools array changes only when the servers, their sizes, the setting or the context size change: adding the
   definitions to the tools array mid-chat would make the server process the whole prompt again. */
/* mcp_tools without a selection: when all definitions together are larger, the answer lists names and one-line summaries
   and the model asks again for the ones it needs. Measured 2026-12-12: a small model asked for all 25 playwright tools
   and got 19 KB (~5k tokens) of definitions to open one page; larger models name the tool and are not affected. A
   small server (a few tools) still gets everything at once. */
#define MCP_TOOLS_ALL_MAX 4000
static int mcp_srv_lazy(int srv)
{
    McpSrv *s = (!g_mcp_reload && srv >= 0 && srv < g_nsrv) ? g_srv[srv] : NULL;
    return s && s->lazy;
}
static const char *mcp_srv_label(int srv, const char *fallback)
{
    McpSrv *s = (!g_mcp_reload && srv >= 0 && srv < g_nsrv) ? g_srv[srv] : NULL;
    return s ? s->name : fallback;
}
/* the server the model named: exact, case ignored, or as sanitised in tool names; no name = the only on-demand one */
static int mcp_srv_pick(const char *name)
{
    int n = g_mcp_reload ? 0 : g_nsrv, one = -1, k = 0;
    char a[80], b[80];
    if (!name || !*name)
    {
        for (int i = 0; i < n; i++)
            if (g_srv[i] && g_srv[i]->lazy)
            {
                one = i;
                k++;
            }
        return k == 1 ? one : -1;
    }
    for (int i = 0; i < n; i++)
        if (g_srv[i] && !strcmp(g_srv[i]->name, name))
            return i;
    for (int i = 0; i < n; i++)
        if (g_srv[i] && !_stricmp(g_srv[i]->name, name))
            return i;
    mcp_sanitize_name(a, sizeof a, name);
    for (int i = 0; i < n; i++)
    {
        if (!g_srv[i])
            continue;
        mcp_sanitize_name(b, sizeof b, g_srv[i]->name);
        if (!_stricmp(a, b))
            return i;
    }
    return -1;
}
static void mcp_lazy_names(SB *o, const char *pre)
{
    int n = g_mcp_reload ? 0 : g_nsrv, k = 0;
    for (int i = 0; i < n; i++)
        if (g_srv[i] && g_srv[i]->lazy)
        {
            sb_puts(o, k++ ? ", " : pre);
            sb_puts(o, g_srv[i]->name);
        }
}
/* decides which servers load on demand and keeps mcp_tools / mcp_call registered to match (re-registered only when
   their text changes, so the tool order and the cached prompt prefix stay). Called before every tools array. */
static void mcp_lazy_refresh(void)
{
    size_t bytes[MCP_MAX_SRV];
    int force[MCP_MAX_SRV], lazy[MCP_MAX_SRV], n = g_mcp_reload ? 0 : g_nsrv, any = 0, lim = ctx_lim(), same = 0;
    SB d = {0}, en = {0}, s1 = {0}, s2 = {0};
    for (int i = 0; i < n; i++)
    {
        McpSrv *s = g_srv[i];
        bytes[i] = (G.mcplazy && G.tools_on && G.toolset != 2 && s && s->ok && !s->off && !s->busy) ? s->defbytes : 0;
        force[i] = s ? s->force : -1;
    }
    /* budget: about 10% of the context in tokens, at ~3.5 bytes per token of tool definitions (measured 2.6-3.9) */
    mcp_lazy_plan(bytes, force, n, lim > 0 ? (size_t)lim * 35 / 100 : 0, lazy);
    tl_enter();
    for (int i = 0; i < n; i++)
        if (g_srv[i])
        {
            InterlockedExchange(&g_srv[i]->lazy, lazy[i]);
            any |= lazy[i];
        }
    if (!any)
    {
        tool_del("mcp_tools");
        tool_del("mcp_call");
        tl_leave();
        return;
    }
    sb_puts(&d, "Get the definitions of MCP tools that are loaded on demand: they are not in your tool list. To use one, first call "
                "mcp_tools with its server (and the names of the tools you need) to learn their parameters, then run the tool with "
                "mcp_call. Servers and their tools:");
    for (int i = 0; i < n; i++)
    {
        int nt = 0, shown = 0;
        size_t start;
        if (!lazy[i])
            continue;
        sb_puts(&en, en.n ? "," : "");
        sb_json(&en, g_srv[i]->name);
        for (int k = 0; k < g_ntools; k++)
            nt += g_tools[k].kind == 1 && g_tools[k].srv == i;
        sb_printf(&d, "\n- %s", g_srv[i]->name);
        if (g_srv[i]->info[0])
            sb_printf(&d, ": %s", g_srv[i]->info);
        sb_printf(&d, " (%d tool%s): ", nt, nt == 1 ? "" : "s");
        start = d.n;
        for (int k = 0; k < g_ntools; k++)
            if (g_tools[k].kind == 1 && g_tools[k].srv == i)
            {
                if (d.n - start > 700)
                    break;
                sb_puts(&d, shown++ ? ", " : "");
                sb_puts(&d, g_tools[k].rname);
            }
        if (shown < nt)
            sb_printf(&d, " and %d more (find them with query)", nt - shown);
    }
    sb_printf(&s1, "{\"type\":\"object\",\"properties\":{\"server\":{\"type\":\"string\",\"enum\":[%s]},"
                   "\"tools\":{\"type\":\"array\",\"items\":{\"type\":\"string\"},\"description\":\"names of the tools you need; leave out for all\"},"
                   "\"query\":{\"type\":\"string\",\"description\":\"words to find tools by name or description (servers with many tools)\"}},"
                   "\"required\":[\"server\"]}",
              sbs(&en));
    sb_printf(&s2, "{\"type\":\"object\",\"properties\":{\"server\":{\"type\":\"string\",\"enum\":[%s]},"
                   "\"tool\":{\"type\":\"string\",\"description\":\"the tool's name as mcp_tools lists it\"},"
                   "\"arguments\":{\"type\":\"object\",\"description\":\"the tool's parameters, as mcp_tools describes them\"}},"
                   "\"required\":[\"server\",\"tool\",\"arguments\"]}",
              sbs(&en));
    for (int k = 0; k < g_ntools; k++)
        if (g_tools[k].kind == 0 && !strcmp(g_tools[k].name, "mcp_tools"))
            same = !strcmp(g_tools[k].desc, sbs(&d)) && !strcmp(g_tools[k].schema, sbs(&s1));
    if (!same)
    {
        tool_del("mcp_tools");
        tool_del("mcp_call");
        tool_add("mcp_tools", sbs(&d), sbs(&s1), 0, 0, "mcp_tools", 1, 0);
        tool_add("mcp_call", "Run a tool of an MCP server that is loaded on demand (see mcp_tools). Get the tool's parameters with mcp_tools first; "
                             "arguments = those parameters as one JSON object. The user may be asked to approve the call.",
                 sbs(&s2), 0, 0, "mcp_call", 0, 1); /* allow: the approval is asked for the MCP tool it runs (mcp_meta_call) */
    }
    tl_leave();
    free(d.p);
    free(en.p);
    free(s1.p);
    free(s2.p);
}
typedef struct
{
    char *name, *rname, *desc, *schema;
    int score;
} McpDef;
/* copies of server idx's tool definitions (its description without the "[server] " prefix) */
static int mcp_defs(int idx, McpDef **out)
{
    int n = 0;
    McpDef *d;
    tl_enter();
    d = (McpDef *)calloc((size_t)g_ntools + 1, sizeof *d);
    for (int k = 0; k < g_ntools; k++)
        if (g_tools[k].kind == 1 && g_tools[k].srv == idx)
        {
            const char *ds = g_tools[k].desc, *rb = ds[0] == '[' ? strstr(ds, "] ") : NULL;
            d[n].name = xstrdup(g_tools[k].name);
            d[n].rname = xstrdup(g_tools[k].rname);
            d[n].desc = xstrdup(rb ? rb + 2 : ds);
            d[n].schema = xstrdup(g_tools[k].schema);
            n++;
        }
    tl_leave();
    *out = d;
    return n;
}
static void mcp_defs_free(McpDef *d, int n)
{
    for (int i = 0; i < n; i++)
    {
        free(d[i].name);
        free(d[i].rname);
        free(d[i].desc);
        free(d[i].schema);
    }
    free(d);
}
/* the definition the model means: its own name, the full name, or the same written differently */
static int mcp_def_find(McpDef *d, int n, const char *want)
{
    char a[128], b[128];
    for (int i = 0; i < n; i++)
        if (!strcmp(d[i].rname, want) || !strcmp(d[i].name, want))
            return i;
    tc_norm_name(want, a, sizeof a);
    for (int i = 0; a[0] && i < n; i++)
    {
        tc_norm_name(d[i].rname, b, sizeof b);
        if (!strcmp(a, b))
            return i;
        tc_norm_name(d[i].name, b, sizeof b);
        if (!strcmp(a, b))
            return i;
    }
    return -1;
}
static void mcp_def_names(SB *o, McpDef *d, int n)
{
    for (int i = 0; i < n; i++)
    {
        if (o->n > 3000)
        {
            sb_printf(o, " and %d more", n - i);
            break;
        }
        sb_puts(o, i ? ", " : "");
        sb_puts(o, d[i].rname);
    }
}
static char *mcp_srv_err(const char *name)
{
    SB o = {0}, l = {0};
    mcp_lazy_names(&l, "");
    if (name && *name)
        sb_printf(&o, "Error: there is no MCP server named \"%.80s\" among those loaded on demand, so nothing was run.", name);
    else
        sb_puts(&o, "Error: \"server\" is missing, so nothing was run.");
    if (l.n)
        sb_printf(&o, " Servers loaded on demand: %s.", sbs(&l));
    else
        sb_puts(&o, " No MCP server is loaded on demand now: call the MCP tools in your tool list directly.");
    free(l.p);
    return o.p;
}
static char *mcp_tools_call(J *a)
{
    const char *sv = j_str(j_get(a, "server")), *q = j_str(j_get(a, "query"));
    J *want = j_get(a, "tools");
    int idx = mcp_srv_pick(sv), n, picked = 0, compact = 0;
    McpDef *d;
    SB o = {0}, miss = {0};
    char *sel;
    McpSrv *s;
    if (idx < 0)
        return mcp_srv_err(sv);
    s = g_srv[idx];
    if (!s->ok || s->off || s->busy)
        return xstrdup("Error: this MCP server is not running (the user can start it with the MCP button)");
    n = mcp_defs(idx, &d);
    sel = (char *)calloc((size_t)n + 1, 1);
    if (want && want->t == J_STR && want->str && *want->str)
    { /* "a, b" written as one string */
        char *t = xstrdup(want->str), *ctx = NULL;
        for (char *w = strtok_s(t, ", ", &ctx); w; w = strtok_s(NULL, ", ", &ctx))
        {
            int i = mcp_def_find(d, n, w);
            if (i >= 0)
            {
                picked += !sel[i];
                sel[i] = 1;
            }
            else
                sb_printf(&miss, "%s%s", miss.n ? ", " : "", w);
        }
        free(t);
    }
    else if (want && want->t == J_ARR)
        for (J *w = want->child; w; w = w->next)
        {
            int i = j_str(w) ? mcp_def_find(d, n, w->str) : -1;
            if (i >= 0)
            {
                picked += !sel[i];
                sel[i] = 1;
            }
            else if (j_str(w))
                sb_printf(&miss, "%s%s", miss.n ? ", " : "", w->str);
        }
    if (!picked && q && *q)
    { /* query: the best matches, at most 12 */
        int best = 0;
        for (int i = 0; i < n; i++)
        {
            d[i].score = mcp_query_score(d[i].rname, d[i].desc, q);
            if (d[i].score > best)
                best = d[i].score;
        }
        for (int sc = best; sc > 0 && picked < 12; sc--)
            for (int i = 0; i < n && picked < 12; i++)
                if (d[i].score == sc && !sel[i])
                {
                    picked++;
                    sel[i] = 1;
                }
        if (!picked)
            sb_printf(&miss, "nothing matches the query \"%.100s\"", q);
    }
    if (!picked && !miss.n)
    { /* everything, unless it is too large for one answer */
        size_t tot = 0;
        for (int i = 0; i < n; i++)
        {
            sel[i] = 1;
            tot += strlen(d[i].desc) + strlen(d[i].schema) + 40;
        }
        picked = n;
        compact = tot > MCP_TOOLS_ALL_MAX;
    }
    sb_printf(&o, "MCP server %s: ", s->name);
    if (miss.n)
    {
        sb_printf(&o, "not found: %s. Its tools: ", sbs(&miss));
        mcp_def_names(&o, d, n);
        sb_puts(&o, ".\n");
    }
    if (picked && compact)
    {
        sb_printf(&o, "%d tools. Call mcp_tools again with the names of the tools you need (tools) to get their parameters, "
                      "then run one with mcp_call. The tools:\n", n);
        for (int i = 0; i < n; i++)
        {
            size_t L = strcspn(d[i].desc, "\r\n");
            const char *dot = strstr(d[i].desc, ". ");
            if (dot && (size_t)(dot - d[i].desc) < L)
                L = (size_t)(dot - d[i].desc) + 1;
            sb_printf(&o, "- %s: ", d[i].rname);
            sb_add(&o, d[i].desc, tx_cut(d[i].desc, L, 140));
            sb_putc(&o, '\n');
        }
    }
    else if (picked)
    {
        sb_printf(&o, "%d of %d tools. Run one with mcp_call: {\"server\": \"%s\", \"tool\": \"<name>\", \"arguments\": {<its parameters>}}.\n",
                  picked, n, s->name);
        for (int i = 0; i < n; i++)
            if (sel[i])
                sb_printf(&o, "\n## %s\n%s\nParameters (JSON schema): %s\n", d[i].rname, d[i].desc, d[i].schema);
    }
    free(sel);
    free(miss.p);
    mcp_defs_free(d, n);
    return o.p;
}
static char *mcp_meta_call(J *a)
{
    const char *sv = j_str(j_get(a, "server")), *tn = j_str(j_get(a, "tool"));
    int idx, n, i, bad, fixed = 0;
    McpDef *d;
    J *ar, *own = NULL, *sch;
    SB o = {0}, er = {0}, at = {0};
    Tool t;
    if (!tn)
        tn = j_str(j_get(a, "name"));
    if (!tn || !*tn)
        return xstrdup("Error: mcp_call needs \"tool\": the tool's name as mcp_tools lists it. Nothing was run.");
    idx = mcp_srv_pick(sv);
    if (idx < 0 && strstr(tn, "__"))
    { /* the full name "server__tool" */
        char sn[80];
        snprintf(sn, sizeof sn, "%.*s", (int)(strstr(tn, "__") - tn), tn);
        idx = mcp_srv_pick(sn);
    }
    if (idx < 0)
        return mcp_srv_err(sv);
    n = mcp_defs(idx, &d);
    i = mcp_def_find(d, n, tn);
    if (i < 0)
    {
        sb_printf(&o, "Error: the MCP server %s has no tool named \"%.100s\", so nothing was run. Its tools: ", g_srv[idx]->name, tn);
        mcp_def_names(&o, d, n);
        sb_puts(&o, ".");
        mcp_defs_free(d, n);
        return o.p;
    }
    /* the tool's arguments: an object; the object written as a JSON string; or the parameters put next to server/tool */
    ar = j_get(a, "arguments");
    if (!ar)
        ar = j_get(a, "args") ? j_get(a, "args") : j_get(a, "parameters") ? j_get(a, "parameters") : j_get(a, "input");
    if (ar && ar->t == J_STR)
    {
        own = json_parse_strict(ar->str ? ar->str : "");
        if (!own && ar->str)
        {
            char *fx = tc_args_fix(ar->str);
            own = fx ? json_parse_strict(fx) : NULL;
            free(fx);
        }
        if (own && own->t == J_OBJ)
            fixed++;
        ar = own;
    }
    else if (!ar || ar->t == J_NULL)
    {
        SB e = {0};
        int k = 0;
        sb_putc(&e, '{');
        for (J *c = a->child; c; c = c->next)
            if (c->key && strcmp(c->key, "server") && strcmp(c->key, "tool") && strcmp(c->key, "name") && strcmp(c->key, "arguments"))
            {
                sb_puts(&e, k++ ? "," : "");
                sb_json(&e, c->key);
                sb_putc(&e, ':');
                j_dump(&e, c);
            }
        sb_putc(&e, '}');
        own = json_parse(sbs(&e));
        free(e.p);
        ar = own;
    }
    if (!ar || ar->t != J_OBJ)
    {
        sb_printf(&o, "Error: \"arguments\" of mcp_call must be one JSON object with the parameters of %s, so nothing was run. Its parameters "
                      "(JSON schema): %s",
                  d[i].rname, d[i].schema);
        goto done;
    }
    sch = json_parse(d[i].schema);
    bad = tc_schema_check(sch, ar, &er, &fixed);
    j_free(sch);
    if (bad)
    {
        ms_note(MS_BADARGS);
        sb_printf(&o, "Error: the arguments do not fit the parameters of %s (server %s), so nothing was run:\n%sIts parameters (JSON schema): "
                      "%s\nSend mcp_call again with corrected arguments.",
                  d[i].rname, g_srv[idx]->name, sbs(&er), d[i].schema);
        goto done;
    }
    if (fixed)
        ms_note(MS_ARGFIX);
    tl_enter();
    {
        int k = tool_index_locked(d[i].name);
        if (k >= 0)
            t = g_tools[k];
        tl_leave();
        if (k < 0)
        {
            sb_puts(&o, "Error: this MCP tool is not available any more (the server was stopped or reloaded)");
            goto done;
        }
    }
    j_dump(&at, ar);
    if (!tool_allowed(&t, sbs(&at)))
    {
        sb_puts(&o, "The user denied this tool call.");
        goto done;
    }
    {
        char *r = mcp_call_tool(t.srv, t.rname, ar);
        sb_puts(&o, r);
        free(r);
    }
done:
    free(at.p);
    free(er.p);
    j_free(own);
    mcp_defs_free(d, n);
    return o.p ? o.p : xstrdup("(no output)");
}

/* ---------- lifecycle ---------- */
static void mcp_srv_free(McpSrv *s)
{
    if (!s)
        return;
    mcp_srv_stop(s);
    if (s->hses)
        WinHttpCloseHandle(s->hses);
    free(s->cmdline);
    free(s->cwd);
    free(s->env);
    free(s->hdrs);
    free(s->auto_list);
    DeleteCriticalSection(&s->lock);
    DeleteCriticalSection(&s->wlock);
    free(s);
}
static void mcp_stop_all(void)
{
    int n = g_nsrv;
    g_nsrv = 0;
    for (int i = 0; i < n; i++)
    {
        mcp_srv_free(g_srv[i]);
        g_srv[i] = NULL;
    }
}
/* ---------- servers switched off from the input box (G.mcpoff = "|a|b|", saved in settings, mcp.json untouched) ---------- */
static int mcp_is_off(const char *name)
{
    char k[80];
    snprintf(k, sizeof k, "|%s|", name);
    return strstr(G.mcpoff, k) != NULL;
}
static void mcp_set_off(const char *name, int off)
{
    char k[80], *at;
    snprintf(k, sizeof k, "|%s|", name);
    while ((at = strstr(G.mcpoff, k)) != NULL) /* remove (keeps the leading '|') */
        memmove(at, at + strlen(k) - 1, strlen(at + strlen(k) - 1) + 1);
    if (!strcmp(G.mcpoff, "|"))
        G.mcpoff[0] = 0;
    if (off && strlen(G.mcpoff) + strlen(k) < sizeof G.mcpoff)
    {
        if (!G.mcpoff[0])
            strcpy(G.mcpoff, k);
        else
            strcat(G.mcpoff, k + 1);
    }
    cfg_save();
}
/* back to a never-opened state, so the same slot (and tool index) can be opened again */
static void mcp_srv_reset(McpSrv *s)
{
    mcp_srv_stop(s);
    if (s->hses)
    {
        WinHttpCloseHandle(s->hses);
        s->hses = NULL;
    }
    free(s->cmdline);
    free(s->cwd);
    free(s->env);
    free(s->hdrs);
    s->cmdline = s->cwd = s->env = NULL;
    s->hdrs = NULL;
    s->sid[0] = 0;
    InterlockedExchange(&s->dead, 0);
    s->ok = s->ntools = 0;
    s->err[0] = 0;
    s->defbytes = 0;
    s->info[0] = 0;
    InterlockedExchange(&s->lazy, 0);
}
/* the entry's "timeout" and "autoApprove", read at every start: switching a server on again reads its edited entry,
   and a tool taken out of autoApprove must ask again (they were read only at Reload) */
static void mcp_entry_opts(McpSrv *s, J *e)
{
    J *aa = j_get(e, "autoApprove"), *to = j_get(e, "timeout");
    s->timeout_ms = (to && to->t == J_NUM && to->num >= 1) ? (int)(to->num * 1000) : 60000;
    s->auto_all = aa && aa->t == J_BOOL && aa->num != 0;
    free(s->auto_list);
    s->auto_list = NULL;
    if (aa && aa->t == J_ARR)
    {
        SB l = {0};
        sb_putc(&l, '\n');
        for (J *x = aa->child; x; x = x->next)
            if (j_str(x))
            {
                sb_puts(&l, j_str(x));
                sb_putc(&l, '\n');
            }
        s->auto_list = l.p;
    }
}
/* opens server slot idx from its mcp.json entry and loads its tools; the result is kept in s->ok / ntools / err */
static int mcp_open_one(McpSrv *s, int idx, J *e)
{
    int opened, nt = 0;
    char err[300] = "";
    J *od = j_get(e, "onDemand");
    s->force = (od && od->t == J_BOOL) ? (od->num != 0) : -1;
    s->defbytes = 0;
    mcp_entry_opts(s, e);
    if (j_str(j_get(e, "url")))
    {
        s->kind = 1;
        opened = mcp_http_open(s, e, err, sizeof err);
    }
    else if (j_str(j_get(e, "command")))
    {
        s->kind = 0;
        opened = mcp_stdio_open(s, e, err, sizeof err);
    }
    else
    {
        snprintf(err, sizeof err, "needs \"command\" (stdio) or \"url\" (HTTP)");
        opened = 0;
    }
    if (opened && mcp_handshake(s, idx, err, sizeof err, &nt))
    {
        s->ok = 1;
        s->ntools = nt;
        return 1;
    }
    tools_clear(1, idx);
    mcp_srv_stop(s);
    snprintf(s->err, sizeof s->err, "%s", err[0] ? err : "failed");
    return 0;
}
static char *mcp_connect_all(void)
{
    wchar_t p[MAX_PATH];
    size_t len;
    unsigned char *b;
    J *r, *srvs;
    SB fail = {0};
    int ok = 0, total = 0;
    char sum[1200];
    data_path(L"mcp.json", p);
    b = read_file(p, &len);
    if (!b)
        return xstrdup("MCP: no mcp.json yet (Settings > Edit MCP servers)");
    r = json_parse((char *)b);
    free(b);
    srvs = j_get(r, "mcpServers");
    if (!srvs)
        srvs = j_get(r, "servers");
    if (!srvs || srvs->t != J_OBJ)
    {
        j_free(r);
        return xstrdup("MCP: mcp.json is invalid or has no \"mcpServers\" object");
    }
    for (J *e = srvs->child; e && g_nsrv < MCP_MAX_SRV; e = e->next)
    {
        McpSrv *s;
        int idx;
        J *dis = j_get(e, "disabled");
        if (!e->key || e->t != J_OBJ || (dis && dis->num != 0))
            continue;
        s = (McpSrv *)calloc(1, sizeof *s);
        InitializeCriticalSection(&s->lock);
        InitializeCriticalSection(&s->wlock);
        strncpy(s->name, e->key, sizeof s->name - 1);
        s->force = -1;
        mcp_entry_opts(s, e); /* also before it is started: a server switched off keeps its timeout for the menu */
        idx = g_nsrv;
        g_srv[g_nsrv++] = s;

        if (mcp_is_off(s->name))
        { /* switched off in the input box: keep the slot, do not start it */
            s->off = 1;
            continue;
        }
        if (mcp_open_one(s, idx, e))
        {
            ok++;
            total += s->ntools;
        }
        else
        {
            if (fail.n)
                sb_puts(&fail, "; ");
            sb_puts(&fail, s->name);
            sb_puts(&fail, ": ");
            sb_puts(&fail, s->err);
        }
    }
    j_free(r);
    snprintf(sum, sizeof sum, "MCP: %d server(s) connected, %d tool(s)%s%.700s", ok, total, fail.n ? "  |  failed: " : "", fail.n ? sbs(&fail) : "");
    free(fail.p);
    return xstrdup(sum);
}
static DWORD WINAPI mcp_boot(LPVOID arg)
{
    char *sum;
    (void)arg;
    mcp_stop_all();
    tools_clear(1, -1);
    sum = mcp_connect_all();
    post_msg(MSG_STATUS, sum);
    free(sum);
    InterlockedExchange(&g_mcp_reload, 0);
    InterlockedExchange(&g_booting, 0);
    post_msg(MSG_MCP, ""); /* update the MCP button */
    return 0;
}
/* ---------- switching one server on or off (MCP button in the input box) ---------- */
static DWORD WINAPI mcp_toggle_thread(LPVOID arg)
{
    int idx = (int)(INT_PTR)arg;
    McpSrv *s = g_srv[idx];
    char st[400];
    if (s->off)
    { /* switch on: read its entry from mcp.json again (it may have been edited) */
        wchar_t p[MAX_PATH];
        size_t len;
        unsigned char *b;
        J *r = NULL, *e = NULL, *srvs;
        data_path(L"mcp.json", p);
        b = read_file(p, &len);
        if (b)
        {
            r = json_parse((char *)b);
            free(b);
        }
        srvs = j_get(r, "mcpServers");
        if (!srvs)
            srvs = j_get(r, "servers");
        e = j_get(srvs, s->name);
        mcp_srv_reset(s);
        if (e && e->t == J_OBJ && mcp_open_one(s, idx, e))
            snprintf(st, sizeof st, "MCP: %s started, %d tool(s)", s->name, s->ntools);
        else
            snprintf(st, sizeof st, "MCP: %s could not start: %.300s", s->name, e ? s->err : "not in mcp.json any more");
        InterlockedExchange(&s->off, 0);
        j_free(r);
    }
    else
    { /* switch off: remove its tools and stop its process */
        tools_clear(1, idx);
        InterlockedExchange(&s->off, 1);
        mcp_srv_reset(s);
        snprintf(st, sizeof st, "MCP: %s stopped", s->name);
    }
    InterlockedExchange(&s->busy, 0);
    InterlockedExchange(&g_booting, 0);
    post_msg(MSG_STATUS, st);
    post_msg(MSG_MCP, "");
    return 0;
}
static int mcp_toggle(int idx)
{
    McpSrv *s;
    HANDLE h;
    if (idx < 0 || idx >= g_nsrv || !(s = g_srv[idx]))
        return 0;
    if (busy)
    {
        set_status("Stop the current generation before switching MCP servers");
        return 0;
    }
    if (InterlockedExchange(&g_booting, 1))
    {
        set_status("MCP: wait until the servers have finished starting");
        return 0;
    }
    mcp_set_off(s->name, !s->off);
    s->going_on = s->off != 0;
    InterlockedExchange(&s->busy, 1);
    set_status(s->off ? "MCP: starting the server ..." : "MCP: stopping the server ...");
    h = CreateThread(NULL, 0, mcp_toggle_thread, (LPVOID)(INT_PTR)idx, 0, NULL);
    if (h)
        CloseHandle(h);
    else
    {
        InterlockedExchange(&s->busy, 0);
        InterlockedExchange(&g_booting, 0);
    }
    return 1;
}
/* "MCP 2/3": servers running / servers in mcp.json that are not disabled there */
static void mcp_btn_update(void)
{
    int on = 0, n = g_mcp_reload ? 0 : g_nsrv;
    wchar_t t[32];
    HWND b = B(IDC_MCPBTN);
    if (!b)
        return;
    for (int i = 0; i < n; i++)
        if (g_srv[i] && !g_srv[i]->off && g_srv[i]->ok)
            on++;
    if (n)
        _snwprintf(t, 32, L"M\t%d/%d", on, n); /* drawn as an M glyph with a count badge */
    else
        wcscpy(t, L"M");
    t[31] = 0;
    SetWindowTextW(b, t);
    {
        char tip[160];
        if (n)
            snprintf(tip, sizeof tip, "MCP servers: %d of %d running. Click to switch servers on or off.", on, n);
        else
            snprintf(tip, sizeof tip, "MCP servers: none configured. Click to edit mcp.json.");
        main_tip(b, tip);
    }
    ShowWindow(b, G.tools_on ? SW_SHOW : SW_HIDE);
    InvalidateRect(b, NULL, FALSE);
}
static void mcp_edit_config(HWND owner);
/* the menu: every server of mcp.json with a check mark; it reopens after each click so several can be switched */
static void mcp_menu(void)
{
    HWND b = B(IDC_MCPBTN);
    RECT br;
    for (;;)
    {
        HMENU m;
        wchar_t p[MAX_PATH];
        size_t len;
        unsigned char *raw;
        J *r = NULL, *srvs = NULL;
        int cmd, k = 0, map[MCP_MAX_SRV * 2];
        mcp_lazy_refresh(); /* the "on demand" marks as the next request would have them */
        m = CreatePopupMenu();
        data_path(L"mcp.json", p);
        raw = read_file(p, &len);
        if (raw)
        {
            r = json_parse((char *)raw);
            free(raw);
            srvs = j_get(r, "mcpServers");
            if (!srvs)
                srvs = j_get(r, "servers");
        }
        for (J *e = srvs && srvs->t == J_OBJ ? srvs->child : NULL; e && k < MCP_MAX_SRV * 2; e = e->next)
        {
            J *dis = j_get(e, "disabled");
            int idx = -1;
            SB lab = {0};
            wchar_t *w;
            UINT fl = MF_STRING;
            if (!e->key)
                continue;
            for (int i = 0; !g_mcp_reload && i < g_nsrv; i++)
                if (g_srv[i] && !strcmp(g_srv[i]->name, e->key))
                    idx = i;
            sb_puts(&lab, e->key);
            sb_putc(&lab, '\t');
            if (dis && dis->num != 0)
            {
                sb_puts(&lab, "disabled in mcp.json");
                fl |= MF_GRAYED;
            }
            else if (idx < 0)
            {
                sb_puts(&lab, g_mcp_reload ? "starting ..." : "not loaded - use Reload");
                fl |= MF_GRAYED;
            }
            else
            {
                McpSrv *s = g_srv[idx];
                if (s->busy)
                {
                    sb_puts(&lab, s->going_on ? "starting ..." : "stopping ...");
                    fl |= MF_GRAYED;
                }
                else if (s->off)
                    sb_puts(&lab, "off");
                else if (s->ok)
                    sb_printf(&lab, "%d tool%s%s", s->ntools, s->ntools == 1 ? "" : "s", s->lazy ? ", on demand" : "");
                else
                {
                    sb_puts(&lab, "failed: ");
                    sb_add(&lab, s->err, tx_cut(s->err, strlen(s->err), 60));
                }
                if (!s->off)
                    fl |= MF_CHECKED;
            }
            w = w_from(sbs(&lab));
            map[k] = idx;
            AppendMenuW(m, fl, (UINT_PTR)(2000 + k), w);
            free(w);
            free(lab.p);
            k++;
        }
        j_free(r);
        if (!k)
            AppendMenuW(m, MF_STRING | MF_GRAYED, 0, L"No MCP servers in mcp.json");
        AppendMenuW(m, MF_SEPARATOR, 0, NULL);
        AppendMenuW(m, MF_STRING | (g_booting ? MF_GRAYED : 0), 1901, L"Reload all servers");
        AppendMenuW(m, MF_STRING, 1902, L"Edit mcp.json ...");
        GetWindowRect(b, &br);
        cmd = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, br.left, br.top - 2, 0, owner_wnd(), NULL);
        DestroyMenu(m);
        if (cmd == 1901)
        {
            mcp_start_async();
            return;
        }
        if (cmd == 1902)
        {
            mcp_edit_config(hMain);
            return;
        }
        if (cmd < 2000 || cmd >= 2000 + k || map[cmd - 2000] < 0)
            return; /* closed */
        if (!mcp_toggle(map[cmd - 2000]))
            return;
        /* reopen so more servers can be switched; it shows the one just clicked as starting / stopping */
    }
}
static void mcp_start_async(void)
{
    HANDLE h;
    if (busy)
    {
        set_status("Stop the current generation before reloading MCP servers");
        return;
    }
    if (InterlockedExchange(&g_booting, 1))
        return;
    InterlockedExchange(&g_mcp_reload, 1);
    g_mcp_started = 1;
    set_status("MCP: connecting to servers ...");
    h = CreateThread(NULL, 0, mcp_boot, NULL, 0, NULL);
    if (h)
        CloseHandle(h);
    else
    { /* the server list was never cleared: show it again */
        InterlockedExchange(&g_mcp_reload, 0);
        g_booting = 0;
        set_status("MCP: could not start the loader thread");
    }
}
/* Settings button: create a template mcp.json when missing and open it in Notepad */
/* ---------- built-in mcp.json editor ---------- */
static HWND g_meWnd, g_meEdit;
static int g_meDone;
static HFONT g_meFont;
static wchar_t g_mePath[MAX_PATH];

static void mcp_ed_layout(HWND h)
{
    RECT r;
    GetClientRect(h, &r);
    MoveWindow(g_meEdit, 12, 12, r.right - 24, r.bottom - 12 - 62, TRUE);
    MoveWindow(GetDlgItem(h, IDOK), r.right - 190, r.bottom - 48, 80, 34, TRUE);
    MoveWindow(GetDlgItem(h, IDCANCEL), r.right - 100, r.bottom - 48, 80, 34, TRUE);
}

static int mcp_ed_save(HWND h)
{
    char *t = get_text(g_meEdit), *o;
    size_t n = 0, i;
    J *chk;
    if (!t)
        return 0;
    o = (char *)malloc(strlen(t) + 1);
    for (i = 0; t[i]; i++)
        if (t[i] != '\r')
            o[n++] = t[i]; /* store with plain \n */
    o[n] = 0;
    free(t);
    chk = json_parse(o);
    if (!chk && MessageBoxW(h, L"This is not valid JSON. Save anyway?", L"llamac - mcp.json", MB_YESNO | MB_ICONWARNING) != IDYES)
    {
        free(o);
        return 0;
    }
    j_free(chk);
    if (!write_file(g_mePath, o, n))
    {
        MessageBoxW(h, L"Could not write mcp.json.", L"llamac - mcp.json", MB_OK | MB_ICONERROR);
        free(o);
        return 0;
    }
    free(o);
    set_status("mcp.json saved - choose Reload all servers in the MCP menu to apply");
    return 1;
}

static LRESULT CALLBACK McpEdProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m)
    {
    case WM_SIZE:
        if (g_meEdit)
            mcp_ed_layout(h);
        return 0;
    case WM_ERASEBKGND:
    {
        RECT r;
        GetClientRect(h, &r);
        FillRect((HDC)w, &r, hbrPanel);
        return 1;
    }
    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)w, cFg);
        SetBkColor((HDC)w, cSurf);
        return (LRESULT)hbrSurf;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
        SetTextColor((HDC)w, cFg);
        SetBkColor((HDC)w, cPanel);
        return (LRESULT)hbrPanel;
    case WM_DRAWITEM:
        draw_btn((DRAWITEMSTRUCT *)l);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(w) == IDOK)
        {
            if (mcp_ed_save(h))
                DestroyWindow(h);
        }
        else if (LOWORD(w) == IDCANCEL)
            DestroyWindow(h);
        return 0;
    case WM_CLOSE:
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        g_meDone = 1;
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void mcp_edit_config(HWND owner)
{
    static int reg = 0;
    size_t len = 0;
    unsigned char *b;
    SB conv = {0};
    wchar_t *wt;
    RECT r;
    DWORD st = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MAXIMIZEBOX;
    MSG msg;
    HWND top = owner ? owner : hMain;

    data_path(L"mcp.json", g_mePath);
    if (GetFileAttributesW(g_mePath) == INVALID_FILE_ATTRIBUTES)
    {
        const char *tpl =
            "{\n  \"mcpServers\": {\n"
            "    \"example-stdio\": {\n      \"command\": \"npx\",\n      \"args\": [\"-y\", \"@modelcontextprotocol/server-everything\"],\n      \"env\": {},\n      \"autoApprove\": [],\n      \"disabled\": true\n    },\n"
            "    \"example-http\": {\n      \"url\": \"http://127.0.0.1:3000/mcp\",\n      \"headers\": { \"Authorization\": \"Bearer TOKEN\" },\n      \"disabled\": true\n    }\n"
            "  }\n}\n";
        write_file(g_mePath, tpl, strlen(tpl));
    }
    if (!reg)
    {
        WNDCLASSEXW wc;
        memset(&wc, 0, sizeof wc);
        wc.cbSize = sizeof wc;
        wc.lpfnWndProc = McpEdProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
        wc.lpszClassName = L"LCMcpEd";
        RegisterClassExW(&wc);
        reg = 1;
        g_meFont = CreateFontW(-15, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, MONO);
    }
    GetWindowRect(top, &r);
    g_meDone = 0;
    g_meWnd = CreateWindowExW(WS_EX_DLGMODALFRAME, L"LCMcpEd", L"MCP servers (mcp.json)", st, r.left + 80, r.top + 60, 860, 620, top, NULL, GetModuleHandleW(NULL), NULL);
    apply_frame(g_meWnd);
    g_meEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | WS_HSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_AUTOHSCROLL | ES_WANTRETURN, 0, 0, 10, 10, g_meWnd, NULL, GetModuleHandleW(NULL), NULL);
    SendMessageW(g_meEdit, WM_SETFONT, (WPARAM)g_meFont, TRUE);
    SendMessageW(g_meEdit, EM_SETLIMITTEXT, 0x7FFFFFF0, 0);
    mkbtn(g_meWnd, L"Save", IDOK);
    mkbtn(g_meWnd, L"Cancel", IDCANCEL);
    SendMessageW(GetDlgItem(g_meWnd, IDOK), WM_SETFONT, (WPARAM)hFont, TRUE);
    SendMessageW(GetDlgItem(g_meWnd, IDCANCEL), WM_SETFONT, (WPARAM)hFont, TRUE);

    b = read_file(g_mePath, &len);
    if (b)
    {
        for (size_t i = 0; i < len; i++)
        { /* \n -> \r\n for the edit control */
            if (b[i] == '\r')
                continue;
            if (b[i] == '\n')
                sb_putc(&conv, '\r');
            sb_putc(&conv, (char)b[i]);
        }
        wt = w_from(conv.p ? sbs(&conv) : "");
        SetWindowTextW(g_meEdit, wt);
        free(wt);
        free(conv.p);
        free(b);
    }
    mcp_ed_layout(g_meWnd);
    EnableWindow(top, FALSE);
    ShowWindow(g_meWnd, SW_SHOW);
    SetFocus(g_meEdit);
    SendMessageW(g_meEdit, EM_SETSEL, 0, 0);
    while (!g_meDone && GetMessageW(&msg, NULL, 0, 0) > 0)
    {
        if (!IsDialogMessageW(g_meWnd, &msg))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    EnableWindow(top, TRUE);
    SetForegroundWindow(top);
    g_meEdit = NULL;
    g_meWnd = NULL;
}

#endif /* LLAMAC_MCP_H */
