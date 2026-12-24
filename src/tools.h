/* tools.h - Tool registry, approval dialog, executor and the tool-runner thread */
#ifndef LLAMAC_TOOLS_H
#define LLAMAC_TOOLS_H

/* kind: 0 built-in file tool, 1 MCP tool.  ro: read-only built-in (runs without asking).  allow: approved without asking. */
typedef struct
{
    char name[72];
    char *desc, *schema;
    int kind, srv, ro, allow;
    char rname[128];
} Tool;
static Tool *g_tools;
static int g_ntools, g_captools;
static CRITICAL_SECTION g_tl;
static INIT_ONCE g_tl_init = INIT_ONCE_STATIC_INIT;
#define TOOL_MAX_RESULT 60000

static char *fs_call(const char *tool, J *args);                 /* tools_fs.h */
static char *fs_preview(const char *tool, J *args);              /* tools_fs.h: diff for the approval dialog */
static void *fs_snap(const char *tool, J *args);                 /* tools_fs.h: the file before a change */
static char *fs_snap_diff(void *snap, const char *res);          /* tools_fs.h: what the change did (Node.diff) */
static __declspec(thread) char *t_tool_diff; /* the diff of the last file change this thread ran (the runner takes it) */
static __declspec(thread) const char *t_tool_id; /* the call id the runner is running on this thread (call lines) */
static void tool_state_post(const char *id, int ended, const char *res); /* below */
static char *fs_run_cmd(const char *cmd, const char *cwdrel, int tmo, int need_shell); /* tools_fs.h */
static char *guide_call(J *args);                                /* below */
static char *skill_call(J *args);                                /* skills.h */
static void skills_register(void);                               /* skills.h */
static char *sysinfo_call(void);                                 /* tools_extra.h */
static char *plan_call(J *a);
static char *note_call(J *a);      /* tools_extra.h: save_note (LlamaC Loop) */
static char *read_note_call(J *a); /* tools_extra.h: read_note (LlamaC Loop) */
static char *ask_call(J *a);
static char *shot_call(J *a);
static void extra_register(void);
static char *mcp_call_tool(int srv, const char *rname, J *args); /* mcp.h */
static char *mem_call(const char *tool, J *args);
static char *agent_call(J *args); /* research.h: the agent tool (sub-agents) */
static __declspec(thread) int t_ag_crit; /* the runner runs llamac's own self-check call: kind critique allowed */
static void agent_register(void);
static char *date_call(void);      /* below */
static void mem_register(void);    /* memory.h */
static void fs_register(void);     /* tools_fs.h */
static void mcp_start_async(void); /* mcp.h */
static int mcp_srv_lazy(int srv);    /* mcp.h: 1 = this server's tools are loaded on demand (mcp_tools / mcp_call) */
static void mcp_lazy_refresh(void);  /* mcp.h: decides which servers load on demand, (re)registers mcp_tools / mcp_call */
static char *mcp_tools_call(J *a);   /* mcp.h */
static char *mcp_meta_call(J *a);    /* mcp.h */
static const char *mcp_srv_label(int srv, const char *fallback); /* mcp.h: the server's name as in mcp.json */
static int g_mcp_started;

static void tl_enter(void)
{
    cs_once(&g_tl_init, &g_tl);
    EnterCriticalSection(&g_tl);
}
static void tl_leave(void) { LeaveCriticalSection(&g_tl); }

static void tool_add(const char *name, const char *desc, const char *schema, int kind, int srv, const char *rname, int ro, int allow)
{
    tl_enter();
    for (int i = 0; i < g_ntools; i++)
        if (!strcmp(g_tools[i].name, name))
        {
            tl_leave();
            return;
        }
    if (g_ntools == g_captools)
    {
        g_captools = g_captools ? g_captools * 2 : 32;
        g_tools = (Tool *)realloc(g_tools, (size_t)g_captools * sizeof(Tool));
    }
    Tool *t = &g_tools[g_ntools++];
    memset(t, 0, sizeof *t);
    strncpy(t->name, name, sizeof t->name - 1);
    t->desc = xstrdup(desc ? desc : "");
    t->schema = xstrdup(schema && *schema ? schema : "{\"type\":\"object\",\"properties\":{}}");
    t->kind = kind;
    t->srv = srv;
    t->ro = ro;
    t->allow = allow;
    strncpy(t->rname, rname ? rname : name, sizeof t->rname - 1);
    tl_leave();
}
/* srv < 0: remove every tool of this kind; otherwise only tools of that MCP server */
static void tools_clear(int kind, int srv)
{
    tl_enter();
    int k = 0;
    for (int i = 0; i < g_ntools; i++)
    {
        if (g_tools[i].kind == kind && (srv < 0 || g_tools[i].srv == srv))
        {
            free(g_tools[i].desc);
            free(g_tools[i].schema);
        }
        else
            g_tools[k++] = g_tools[i];
    }
    g_ntools = k;
    tl_leave();
}
/* removes one tool, so a tool whose description depends on the user's choices can be registered again */
static void tool_del(const char *name)
{
    tl_enter();
    for (int i = 0; i < g_ntools; i++)
        if (!strcmp(g_tools[i].name, name))
        {
            free(g_tools[i].desc);
            free(g_tools[i].schema);
            memmove(&g_tools[i], &g_tools[i + 1], (size_t)(g_ntools - i - 1) * sizeof(Tool));
            g_ntools--;
            break;
        }
    tl_leave();
}
static int tools_count(int kind)
{
    int n = 0;
    tl_enter();
    for (int i = 0; i < g_ntools; i++)
        if (g_tools[i].kind == kind)
            n++;
    tl_leave();
    return n;
}

/* name lists "|a|b|" (built-in tools switched off by the user) */
static int name_in_list(const char *list, const char *name)
{
    char k[96];
    snprintf(k, sizeof k, "|%s|", name);
    return strstr(list, k) != NULL;
}
static void name_list_set(char *list, size_t cap, const char *name, int in)
{
    char k[96], *at;
    snprintf(k, sizeof k, "|%s|", name);
    while ((at = strstr(list, k)) != NULL) /* remove, keeping the leading '|' */
        memmove(at, at + strlen(k) - 1, strlen(at + strlen(k) - 1) + 1);
    if (!strcmp(list, "|"))
        list[0] = 0;
    if (in && strlen(list) + strlen(k) < cap)
    {
        if (!list[0])
            strcpy(list, k);
        else
            strcat(list, k + 1);
    }
}
/* Tool sets (setting toolset; the number is what is saved, the table order is the order shown). Fewer tool
   definitions mean fewer tokens per request and fewer wrong tool choices, which matters most for small models.
   MCP tools stay in every set but None, since the user configured them on purpose (the MCP button switches servers).
   Built-in tools the user switched off in the Tools dialog are never sent, in any set. */
static const struct
{
    int id;
    const char *name, *desc;
} TOOLSETS[] = {
    {0, "All", "every available tool"},
    {6, "General", "read, search and write files and documents, summaries, helper agents, memory - no commands"},
    {3, "Coding", "find, read, edit and write files, run commands, plan, helper agents"},
    {4, "Research", "read and search files, summaries, helper agents, memory, guides - nothing is changed"},
    {5, "Writing", "read and write documents, summaries, plan - no shell"},
    {1, "Chat", "date, memory, guides, MCP"},
    {2, "None", "no tools"},
};
#define NTOOLSETS ((int)(sizeof TOOLSETS / sizeof TOOLSETS[0]))
static const char *toolset_name(int set)
{
    for (int i = 0; i < NTOOLSETS; i++)
        if (TOOLSETS[i].id == set)
            return TOOLSETS[i].name;
    return "All";
}
static int str_in(const char *s, const char *const *list)
{
    for (int i = 0; list[i]; i++)
        if (!strcmp(s, list[i]))
            return 1;
    return 0;
}
static int toolset_allows(int set, const Tool *t) /* the tool set alone, ignoring the Tools dialog's off list */
{
    static const char *const chat[] = {"get_datetime", "read_guide", "use_skill", "ask_user", NULL};
    static const char *const coding[] = {"list_directory", "read_file", "grep", "glob", "find_symbol", "edit_file", "multi_edit", "write_file",
                                         "copy_lines", "compare_lines", "run_command", "update_plan", "ask_user", "agent", "read_guide",
                                         "use_skill", NULL};
    static const char *const research[] = {"list_directory", "read_file", "search_files", "grep", "glob", "find_symbol", "summarize_file",
                                           "agent", "get_datetime", "read_guide", "use_skill", "ask_user", "update_plan", NULL};
    /* everyday work for non-programmers: documents, notes, the web through MCP; no shell, no code tools, nothing that
       moves or deletes files */
    static const char *const general[] = {"list_directory", "read_file", "search_files", "grep", "glob", "summarize_file", "write_file",
                                          "edit_file", "agent", "get_datetime", "read_guide", "use_skill", "ask_user", "update_plan", NULL};
    static const char *const writing[] = {"list_directory", "read_file", "search_files", "glob", "summarize_file", "write_file", "edit_file",
                                          "get_datetime", "read_guide", "use_skill", "ask_user", "update_plan", NULL};
    const char *n = t->rname;
    if (set == 2)
        return 0;
    if (set == 0 || t->kind != 0)
        return 1;
    if (!strcmp(n, "mcp_tools") || !strcmp(n, "mcp_call")) /* MCP servers loaded on demand: in every set, like MCP tools */
        return 1;
    if (G.loop && (!strcmp(n, "update_plan") || !strcmp(n, "save_note") || !strcmp(n, "read_note"))) /* LlamaC Loop: checklist + notes */
        return 1;
    switch (set)
    {
    case 1:
        return str_in(n, chat) || !strncmp(n, "memory_", 7);
    case 3:
        return str_in(n, coding);
    case 4:
        return str_in(n, research) || !strncmp(n, "memory_", 7);
    case 5:
        return str_in(n, writing);
    case 6:
        return str_in(n, general) || !strncmp(n, "memory_", 7);
    }
    return 1;
}
/* MCP tools a research sub-agent could use (research.h rs_keep): the agent tool without a root folder (caller holds
   tl_enter) */
static int ag_mcp_any_locked(void)
{
    for (int i = 0; i < g_ntools; i++)
        if (g_tools[i].kind == 1 ? !mcp_srv_lazy(g_tools[i].srv)
                                 : !strcmp(g_tools[i].rname, "mcp_tools") && !name_in_list(G.tooloff, g_tools[i].name))
            return 1;
    return 0;
}
/* sent with the request: tool set minus the Tools dialog's off list, minus the tools of MCP servers loaded on demand
   (reached through mcp_tools / mcp_call; a direct call by their full name still runs: toolset_allows) */
static int tool_in_set(const Tool *t)
{
    if (t->kind == 0 && name_in_list(G.tooloff, t->name))
        return 0;
    if (t->kind == 0 && !strcmp(t->rname, "agent") &&
        (!prov_subagents(G.provider, g_nslots) || (!G.fsroot[0] && !ag_mcp_any_locked())))
        return 0; /* sub-agents not possible (yet) with this server, or nothing to work with: research.h */
    if (t->kind == 1 && mcp_srv_lazy(t->srv))
        return 0;
    return toolset_allows(G.toolset, t);
}
/* "tools" array of the tools keep() accepts (NULL = none) */
static char *tools_schema_filter(int (*keep)(const Tool *))
{
    int any = 0;
    mcp_lazy_refresh(); /* before the lock: it may register or remove mcp_tools / mcp_call */
    tl_enter();
    if (!g_ntools)
    {
        tl_leave();
        return NULL;
    }
    SB s = {0};
    sb_putc(&s, '[');
    for (int i = 0; i < g_ntools; i++)
    {
        Tool *t = &g_tools[i];
        if (!keep(t))
            continue;
        if (any++)
            sb_putc(&s, ',');
        sb_puts(&s, "{\"type\":\"function\",\"function\":{\"name\":");
        sb_json(&s, t->name);
        sb_puts(&s, ",\"description\":");
        sb_json(&s, t->desc);
        sb_puts(&s, ",\"parameters\":");
        sb_puts(&s, t->schema);
        sb_puts(&s, "}}");
    }
    sb_putc(&s, ']');
    tl_leave();
    if (!any)
    {
        free(s.p);
        return NULL;
    }
    return s.p;
}
/* "tools" array for the chat completion request (NULL = send no tools) */
static char *tools_schema_build(void)
{
    if (!G.tools_on || G.toolset == 2)
        return NULL;
    return tools_schema_filter(tool_in_set);
}

/* ---------- the question card: tool approvals and ask_user ----------
   A tool thread fills an AskCard and waits; the UI thread shows it docked above the composer (askview.h) and answers.
   The UI copies what it shows, and writes the answer only under g_ak_lk while g_ak still points at the card, so the
   thread may give up (Stop) and free the card at any time. Before, these were TaskDialogs: modal, and owned by a
   window on another thread. */
typedef HRESULT(WINAPI *PFN_TDI)(const TASKDIALOGCONFIG *, int *, int *, BOOL *); /* update.h still uses TaskDialogs */
enum
{
    AK_APPROVE = 1,
    AK_QUESTION = 2
};
enum
{
    AK_NONE = -1, /* no answer (Stop, closed) */
    AK_DENY = 0,
    AK_ONCE = 1,
    AK_ALWAYS = 2,
    AK_TYPED = 100 /* question: the text typed in the composer */
};
#define AK_MAXOPT 8
typedef struct
{
    int kind;
    char title[240]; /* "Run this command?" */
    char sub[400];   /* the line under it: the tool, a warning */
    int warn;        /* sub in the warning colour */
    char *body;      /* the command, the diff preview, the arguments, or the question */
    int mono;        /* body in the code font; "+ " / "- " lines coloured like a diff */
    char *opts[AK_MAXOPT];
    int nopt;
    int choice;   /* the answer: AK_* or an option index */
    char *answer; /* question: the chosen or typed text (malloc'ed) */
    HANDLE ev;
    LONG id;
} AskCard;
static AskCard *g_ak;                   /* the card shown; NULL = none */
static SRWLOCK g_ak_lk = SRWLOCK_INIT;  /* g_ak and the answer fields */
static SRWLOCK g_ak_one = SRWLOCK_INIT; /* one card at a time (a tool thread holds it while it waits) */
static volatile LONG g_ak_seq;
#define WM_APP_ASK (WM_APP + 3) /* wParam 1: a card is waiting, 0: it went (main_window.h -> askview.h ak_sync) */
/* tool thread: shows the card and waits for the answer; Stop (g_stop) ends the wait with AK_NONE */
static int ak_wait(AskCard *c)
{
    int r;
    if (!hMain || !IsWindow(hMain))
        return AK_NONE; /* --tool test mode: no window */
    AcquireSRWLockExclusive(&g_ak_one);
    c->ev = CreateEventW(NULL, TRUE, FALSE, NULL);
    c->choice = AK_NONE;
    c->answer = NULL;
    c->id = InterlockedIncrement(&g_ak_seq);
    AcquireSRWLockExclusive(&g_ak_lk);
    g_ak = c;
    ReleaseSRWLockExclusive(&g_ak_lk);
    PostMessageW(hMain, WM_APP_ASK, 1, 0);
    while (c->ev && WaitForSingleObject(c->ev, 100) == WAIT_TIMEOUT)
        if (g_stop)
            break;
    AcquireSRWLockExclusive(&g_ak_lk);
    g_ak = NULL;
    r = c->choice;
    ReleaseSRWLockExclusive(&g_ak_lk);
    PostMessageW(hMain, WM_APP_ASK, 0, 0);
    if (c->ev)
        CloseHandle(c->ev);
    ReleaseSRWLockExclusive(&g_ak_one);
    return r;
}

/* ---------- approval ---------- */
static int ask_approval(const Tool *t, const char *args, int *always)
{
    AskCard c;
    int r;
    J *aj = json_parse(args);
    *always = 0;
    memset(&c, 0, sizeof c);
    c.kind = AK_APPROVE;
    if (g_ev_on)
    { /* automatic test run: nobody to ask */
        j_free(aj);
        return 0;
    }
    if (!t->kind && !strcmp(t->rname, "run_command"))
    {
        const char *cm = j_str(j_get(aj, "command")), *cw = j_str(j_get(aj, "cwd"));
        snprintf(c.title, sizeof c.title, "Run this command?");
        snprintf(c.sub, sizeof c.sub, "run_command in %.200s  \xC2\xB7  runs as you, not sandboxed", cw && *cw ? cw : "the root folder");
        c.warn = 1;
        c.body = xstrdup(cm ? cm : "(no command given)");
        c.mono = 1;
    }
    else if (!t->kind && !strcmp(t->rname, "screenshot"))
    {
        const char *wn = j_str(j_get(aj, "window"));
        SB b = {0};
        snprintf(c.title, sizeof c.title, "Show the model a screenshot?");
        snprintf(c.sub, sizeof c.sub, "The image goes to the model and is saved in this chat: check that nothing confidential is visible");
        c.warn = 1;
        if (wn && *wn)
            sb_printf(&b, "The window whose title contains \"%s\".", wn);
        else
            sb_puts(&b, "Your whole primary screen.");
        c.body = b.p;
    }
    else if (!t->kind && (!strcmp(t->rname, "edit_file") || !strcmp(t->rname, "write_file") || !strcmp(t->rname, "delete_file") || !strcmp(t->rname, "multi_edit")))
    { /* what would change, instead of raw JSON */
        const char *pth = j_str(j_get(aj, "path"));
        char *pv = aj ? fs_preview(t->rname, aj) : NULL;
        snprintf(c.title, sizeof c.title, "%s %.200s?", !strcmp(t->rname, "delete_file") ? "Delete" : !strcmp(t->rname, "write_file") ? "Write" : "Edit",
                 pth ? pth : "(no path given)");
        snprintf(c.sub, sizeof c.sub, "%s  \xC2\xB7  file access%s", t->rname,
                 pv && !strncmp(pv, "WARNING", 7) ? "" : "  \xC2\xB7  a checkpoint is kept first (Edit last offers to restore)");
        c.body = pv ? pv : xstrdup("(no preview)");
        c.mono = 1;
    }
    else
    {
        size_t al = strlen(args);
        const char *us = t->kind ? strstr(t->name, "__") : NULL;
        if (t->kind)
        {
            snprintf(c.title, sizeof c.title, "Run %.150s?", us ? us + 2 : t->name);
            snprintf(c.sub, sizeof c.sub, "MCP server %.*s", us ? (int)(us - t->name) : (int)strlen(t->name), t->name);
        }
        else
        {
            snprintf(c.title, sizeof c.title, "Run %.150s?", t->name);
            snprintf(c.sub, sizeof c.sub, "%s  \xC2\xB7  file access", t->name);
        }
        if (al > 8000)
            al = tx_cut(args, al, 8000);
        c.body = (char *)malloc(al + 32);
        if (c.body)
        {
            memcpy(c.body, args, al);
            strcpy(c.body + al, al < strlen(args) ? "\n..." : "");
        }
        c.mono = 1;
    }
    j_free(aj);
    r = ak_wait(&c);
    free(c.body);
    free(c.answer);
    if (r == AK_ALWAYS)
        *always = 1;
    return r == AK_ONCE || r == AK_ALWAYS;
}
static int tool_allowed(const Tool *t, const char *args)
{
    int always = 0;
    if (t->allow || ((G.autoappr || t->ro) && !(t->kind == 0 && !strcmp(t->rname, "screenshot"))))
        return 1; /* a screenshot asks even with auto-approve: the screen can show anything */
    if (!ask_approval(t, args, &always))
        return 0;
    if (always)
    {
        tl_enter();
        for (int i = 0; i < g_ntools; i++)
            if (!strcmp(g_tools[i].name, t->name))
                g_tools[i].allow = 1;
        tl_leave();
    }
    return 1;
}

/* ---------- executor ---------- */
/* sub = called by the research sub-agent (research.h): its reads are what the LlamaC Loop read gate asks for (they
   stay out of the main context), so the gate does not apply */
/* the tool the model named: the exact name, else the only tool whose name is the same written differently
   ("Read_File", "functions.read_file", "read-file"); -1 when none */
static int tool_index_locked(const char *name)
{
    char nn[128], tn[128];
    int hit = -1;
    for (int i = 0; i < g_ntools; i++)
        if (!strcmp(g_tools[i].name, name))
            return i;
    tc_norm_name(name, nn, sizeof nn);
    for (int i = 0; nn[0] && i < g_ntools; i++)
    {
        tc_norm_name(g_tools[i].name, tn, sizeof tn);
        if (!strcmp(tn, nn))
        {
            if (hit >= 0)
                return -1; /* two tools would fit: not certain */
            hit = i;
        }
    }
    return hit;
}
/* "Error: there is no tool named ..." / "... is not available in this chat", with the tool the model probably meant
   and the names it can call (the tools sent with the request: tool set minus the Tools dialog's off list) */
static char *tool_unknown_msg(const char *name, int outset)
{
    SB o = {0};
    const char **names;
    int n = 0, s, mcp = 0;
    tl_enter();
    names = (const char **)calloc((size_t)g_ntools + 1, sizeof(char *));
    for (int i = 0; i < g_ntools; i++)
        if (tool_in_set(&g_tools[i]))
            names[n++] = g_tools[i].name;
    s = outset ? -1 : tc_suggest(name, names, n);
    if (outset)
        sb_printf(&o, "Error: the tool \"%.100s\" is not available in this chat (tool set: %s), so nothing was run.", name, toolset_name(G.toolset));
    else
        sb_printf(&o, "Error: there is no tool named \"%.100s\", so nothing was run.", name);
    if (s >= 0)
        sb_printf(&o, " Did you mean \"%s\"? Check its parameters in its description: they may differ from what you sent.", names[s]);
    else if (!outset)
    { /* a tool of an MCP server loaded on demand, named without its server prefix */
        char nn[128], tn[128];
        tc_norm_name(name, nn, sizeof nn);
        for (int i = 0; nn[0] && i < g_ntools; i++)
        {
            tc_norm_name(g_tools[i].rname, tn, sizeof tn);
            if (g_tools[i].kind == 1 && mcp_srv_lazy(g_tools[i].srv) && !strcmp(tn, nn))
            {
                char sv[80];
                snprintf(sv, sizeof sv, "%.*s", (int)(strstr(g_tools[i].name, "__") ? strstr(g_tools[i].name, "__") - g_tools[i].name : 0), g_tools[i].name);
                sb_printf(&o, " \"%s\" is a tool of an MCP server loaded on demand: call mcp_call with {\"server\": \"%s\", \"tool\": \"%s\", "
                              "\"arguments\": {...}} (mcp_tools gives its parameters).", g_tools[i].rname, mcp_srv_label(g_tools[i].srv, sv), g_tools[i].rname);
                break;
            }
        }
    }
    if (!n)
        sb_puts(&o, " No tools are available in this chat: answer without tools.");
    else
    {
        sb_puts(&o, " Tools you can call: ");
        for (int i = 0, k = 0; i < n; i++)
        {
            if (o.n > 1800 && strstr(names[i], "__"))
            {
                mcp++;
                continue;
            }
            sb_puts(&o, k++ ? ", " : "");
            sb_puts(&o, names[i]);
        }
        if (mcp)
            sb_printf(&o, " and %d more MCP tools", mcp);
        sb_putc(&o, '.');
    }
    free((void *)names);
    tl_leave();
    return o.p;
}
/* arguments that are not valid JSON: where and why, so the model can send the call again correctly */
static char *tool_badargs_msg(const char *name, const char *args)
{
    SB o = {0};
    const char *why = NULL;
    long at = tc_json_err(args, &why);
    size_t n = strlen(args);
    if (at < 0)
    { /* valid JSON, but not an object */
        sb_printf(&o, "Error: the arguments of %.100s must be one JSON object such as {\"name\": value}, so nothing was run. Send the call again.", name);
        return o.p;
    }
    sb_printf(&o, "Error: the arguments of this %.100s call are not valid JSON, so nothing was run. At character %ld of %llu: %s. Near: ", name, at,
              (unsigned long long)n, why);
    {
        size_t b = (size_t)at > 40 ? (size_t)at - 40 : 0, e = (size_t)at + 30 < n ? (size_t)at + 30 : n;
        while (b > 0 && ((unsigned char)args[b] & 0xC0) == 0x80)
            b--;
        while (e < n && ((unsigned char)args[e] & 0xC0) == 0x80)
            e++;
        sb_puts(&o, b ? "..." : "");
        for (size_t i = b; i < e; i++)
        {
            if (i == (size_t)at)
                sb_puts(&o, " >>HERE<< ");
            if (args[i] == '\n')
                sb_puts(&o, "\\n");
            else if (args[i] == '\r' || args[i] == '\t')
                sb_putc(&o, ' ');
            else
                sb_putc(&o, args[i]);
        }
        if ((size_t)at >= e)
            sb_puts(&o, " >>HERE<< (end)");
        sb_puts(&o, e < n ? "..." : "");
    }
    sb_puts(&o, "\nSend the whole call again with the arguments as one complete JSON object. Inside strings write \\\" for a double "
                "quote, \\\\ for a backslash and \\n for a line break. For a long file write it in parts (write_file, then edits).");
    return o.p;
}
static char *tool_execute_x(const char *name, const char *args, int sub)
{
    Tool t;
    int idx, fixed = 0;
    J *a;
    char *res;
    tl_enter();
    idx = tool_index_locked(name);
    if (idx >= 0)
        t = g_tools[idx];
    tl_leave();
    if (idx < 0)
    {
        ms_note(MS_UNKNOWN);
        return tool_unknown_msg(name, 0);
    }
    if (!G.tools_on)
        return xstrdup("Error: tools are disabled in Settings");
    if (t.kind == 0 && name_in_list(G.tooloff, t.name))
        return xstrdup("Error: the user has switched this tool off. Do not call it again; continue without it.");
    if (!sub && !toolset_allows(G.toolset, &t))
    { /* not sent with the request (a name the model knows from elsewhere): the tool set is the user's limit, e.g.
         Research = nothing is changed. The research sub-agent checks its own list (research.h rs_allowed). */
        ms_note(MS_OUTSET);
        return tool_unknown_msg(t.name, 1);
    }
    if (g_loop_noread && !sub && (t.kind != 0 || !strcmp(t.rname, "mcp_call") || !strcmp(t.rname, "read_file") || !strcmp(t.rname, "grep") || !strcmp(t.rname, "search_files") ||
                          !strcmp(t.rname, "find_symbol") || !strcmp(t.rname, "summarize_file")))
    { /* LlamaC Loop read gate (loop_ui.h loop_gate_tools): models ignored "save first" advice and read until the handoff */
        char m[600];
        snprintf(m, sizeof m, LOOP_GATE_FMT, g_loop_unsaved_kb, g_loop_gate_kb);
        return xstrdup(m);
    }
    /* the arguments are repaired BEFORE the approval: the dialog shows exactly what will run (it used to parse the
       raw text leniently and show "(missing)" for a call that then ran with repaired arguments) */
    a = (args && *args) ? json_parse_strict(args) : NULL;
    if (!a && args && *args)
    { /* repairs with one meaning only (tools_core.h tc_args_fix) */
        char *fx = tc_args_fix(args);
        if (fx && (a = json_parse_strict(fx)) != NULL)
            fixed = 1;
        free(fx);
    }
    if (a && a->t == J_STR && a->str)
    { /* the object sent as a JSON string ("{\"path\": ...}"): encoded twice */
        J *in = json_parse_strict(a->str);
        j_free(a);
        a = NULL;
        if (in && in->t == J_OBJ)
        {
            a = in;
            fixed = 1;
        }
        else
            j_free(in);
    }
    if (a && a->t != J_OBJ)
    {
        j_free(a);
        a = NULL;
    }
    if (a && t.kind == 0 && t.schema)
    { /* "true" / "401" for a boolean / number parameter: what the model meant (tools_core.h tc_coerce_scalars) */
        J *sch = json_parse(t.schema);
        if (tc_coerce_scalars(sch, a))
            fixed = 1; /* the approval card shows the converted arguments */
        j_free(sch);
    }
    if (a && fixed)
        ms_note(MS_ARGFIX);
    if (!a && args && *args && strcmp(args, "{}"))
    {
        wchar_t debug_path[MAX_PATH];
        ms_note_tool(t.rname, NULL, 1);
        data_path(L"last_invalid_tool_args.json", debug_path); /* for the user (Settings > data folder); the model gets the reason */
        write_file(debug_path, args, strlen(args));
        return tool_badargs_msg(t.name, args); /* nothing would run: no approval needed */
    }
    if (t.kind == 0 && !strcmp(t.rname, "run_command") && a && tc_cmd_multiline(j_str(j_get(a, "command"))))
    { /* refused before the approval: cmd.exe would run the first line only and drop the rest silently */
        j_free(a);
        return xstrdup("Error: run_command runs ONE line: cmd.exe drops everything after the first line break, without an error. "
                       "Nothing was run. Put it on one line (python -c \"import x; print(x.y)\", cmd1 && cmd2), "
                       "or save longer code to a file and run the file (python check.py).");
    }
    if (t.kind == 0 && !strcmp(t.rname, "run_command") && a)
    { /* Windows only: a bash / Linux command is refused before the approval (tools_core.h tc_cmd_bash) */
        char err[1200];
        if (tc_cmd_bash(j_str(j_get(a, "command")), err, sizeof err))
        {
            j_free(a);
            return xstrdup(err);
        }
    }
    {
        int ok;
        DWORD t0 = GetTickCount();
        if (fixed && a)
        {
            SB fa = {0};
            j_dump(&fa, a);
            ok = tool_allowed(&t, sbs(&fa));
            free(fa.p);
        }
        else
            ok = tool_allowed(&t, args ? args : "");
        if (!ok)
        {
            j_free(a);
            return xstrdup("The user denied this tool call.");
        }
        if (!sub && t_tool_id && GetTickCount() - t0 > 250)
            tool_state_post(t_tool_id, 0, NULL); /* the user approved: the call line's time starts now */
    }
    if (t.kind == 0 && !strcmp(t.rname, "get_datetime"))
        res = date_call();
    else if (t.kind == 0 && !strncmp(t.rname, "memory_", 7))
        res = mem_call(t.rname, a);
    else if (t.kind == 0 && !strcmp(t.rname, "read_guide"))
        res = guide_call(a);
    else if (t.kind == 0 && !strcmp(t.rname, "use_skill"))
        res = skill_call(a);
    else if (t.kind == 0 && !strcmp(t.rname, "system_info"))
        res = sysinfo_call();
    else if (t.kind == 0 && !strcmp(t.rname, "update_plan"))
        res = plan_call(a);
    else if (t.kind == 0 && !strcmp(t.rname, "save_note"))
        res = note_call(a);
    else if (t.kind == 0 && !strcmp(t.rname, "read_note"))
        res = read_note_call(a);
    else if (t.kind == 0 && !strcmp(t.rname, "ask_user"))
        res = ask_call(a);
    else if (t.kind == 0 && !strcmp(t.rname, "screenshot"))
        res = shot_call(a);
    else if (t.kind == 0 && !strcmp(t.rname, "agent"))
        res = agent_call(a);
    else if (t.kind == 0 && !strcmp(t.rname, "mcp_tools"))
        res = mcp_tools_call(a);
    else if (t.kind == 0 && !strcmp(t.rname, "mcp_call"))
        res = mcp_meta_call(a); /* asks for the MCP tool it runs, like a direct call */
    else if (t.kind == 0)
    {
        void *snap = sub ? NULL : fs_snap(t.rname, a); /* a file change: the diff view shows what it did */
        char note[480];
        res = fs_call(t.rname, a);
        free(t_tool_diff);
        t_tool_diff = fs_snap_diff(snap, res);
        if (res && a && tc_slash_note(a, note, sizeof note))
        { /* "/tmp/x" went to <root>\tmp\x: say so (tools_core.h tc_slash_note) */
            SB s = {0};
            sb_printf(&s, "%s\n%s", res, note);
            free(res);
            res = s.p;
        }
    }
    else
        res = mcp_call_tool(t.srv, t.rname, a);
    if (!res)
        res = xstrdup("Error: unknown tool");
    ms_note_tool(t.rname, res, 0);
    j_free(a);
    return res ? res : xstrdup("");
}
static char *tool_execute(const char *name, const char *args) { return tool_execute_x(name, args, 0); }
/* A reply that ends with tool calls written as text (the server's parser missed them, tools_core.h tc_from_text):
   they become the reply's tool calls and leave its text, when every name is a tool the request offered. UI thread,
   at the end of a reply that has no tool calls. Returns the number of calls. */
static int tool_text_calls(Node *n)
{
    char *calls = NULL;
    size_t keep = 0;
    int k, ok = 1;
    J *arr;
    if (!n->content || !G.tools_on || G.toolset == 2 || (n->tcalls && *n->tcalls))
        return 0;
    {
        static unsigned seq;
        char pfx[48];
        snprintf(pfx, sizeof pfx, "call_text_%llx_%x_", (unsigned long long)now_ms(), ++seq); /* ids unique in the chat */
        k = tc_from_text(n->content, pfx, &calls, &keep);
    }
    if (!k)
        return 0;
    arr = json_parse(calls);
    if (!arr || arr->t != J_ARR || !arr->child)
        ok = 0;
    tl_enter();
    for (J *c = arr ? arr->child : NULL; c; c = c->next)
    {
        const char *nm = j_str(j_get(j_get(c, "function"), "name"));
        int i = nm ? tool_index_locked(nm) : -1;
        if (i < 0 || !(tool_in_set(&g_tools[i]) || (g_tools[i].kind == 1 && mcp_srv_lazy(g_tools[i].srv) && toolset_allows(G.toolset, &g_tools[i]))))
            ok = 0;
    }
    tl_leave();
    j_free(arr);
    if (!ok)
    { /* an unknown name: more likely text about tools than a call */
        free(calls);
        return 0;
    }
    n->content[keep] = 0;
    free(n->tcalls);
    n->tcalls = calls;
    ms_note(MS_TEXTCALL);
    return k;
}
/* the registered name a call's name resolves to, as tool_execute runs it ("Write_File", "functions.edit_file" ->
   edit_file); else the name as sent. The runner's checks (read-only batch, verify after a change, result cap) must
   use it: with the raw name a rescued write_file call was run but not verified. */
static void tool_canon(const char *name, char *out, size_t n)
{
    int i;
    tl_enter();
    i = tool_index_locked(name);
    snprintf(out, n, "%s", i >= 0 ? g_tools[i].name : name);
    tl_leave();
}
static int tool_is_ro(const char *name)
{
    int ro = 0, i;
    tl_enter();
    i = tool_index_locked(name);
    if (i >= 0)
        ro = g_tools[i].kind == 0 && g_tools[i].ro;
    tl_leave();
    return ro;
}
static int tool_changes_files(const char *name)
{
    static const char *w[] = {"write_file", "edit_file", "multi_edit", "move_path", "delete_file", "create_directory", "copy_lines", NULL};
    for (int i = 0; w[i]; i++)
        if (!strcmp(name, w[i]))
            return 1;
    return 0;
}

/* ---------- runner thread: executes the calls of one assistant message, posts results to the UI thread ---------- */
typedef struct
{
    char *calls;
    size_t cap;    /* most characters one result may have (sized to the free context) */
    char conv[40]; /* chat id, for file checkpoints */
} TRun;
typedef struct
{
    const char *nm, *ar, *id;
    char *res;
} TPar;
/* the chat's tool call lines (render.h tanim_*): "s\tid" when a call starts, "e\tid\t<o|x|d>" when it ended (ok, error,
   denied); MSG_TOOLSTATE */
static void tool_state_post(const char *id, int ended, const char *res)
{
    char m[200];
    if (!id || !*id)
        return;
    if (!ended)
        snprintf(m, sizeof m, "s\t%.150s", id);
    else
        snprintf(m, sizeof m, "e\t%.150s\t%c", id, !res ? 'x' : !strncmp(res, "The user denied", 15) ? 'd' : !strncmp(res, "Error", 5) || !strncmp(res, "Not run", 7) ? 'x' : 'o');
    post_msg(MSG_TOOLSTATE, m);
}
static DWORD WINAPI tool_par_thread(LPVOID p)
{
    TPar *t = (TPar *)p;
    t->res = tool_execute(t->nm, t->ar);
    tool_state_post(t->id, 1, t->res);
    return 0;
}
/* keeps a result within cap: command output keeps its end and the first failure line of the middle (tx_clip_cmd),
   everything else its beginning */
static char *tool_cap(char *res, size_t cap, const char *name)
{
    size_t n = strlen(res);
    SB o = {0};
    if (n <= cap)
        return res;
    if (!strcmp(name, "run_command"))
        tx_clip_cmd(&o, res, cap);
    else if (!strcmp(name, "read_file") && tool_cap_read(&o, res, n, cap))
        ;
    else
    {
        sb_add(&o, res, tx_cut(res, n, cap));
        sb_printf(&o, "\n[output cut at %llu of %llu characters to fit the free context; request a smaller part (offset/limit, a narrower pattern or path)]",
                  (unsigned long long)cap, (unsigned long long)n);
    }
    free(res);
    return o.p;
}
static DWORD WINAPI tool_runner(LPVOID arg)
{
    TRun *r = (TRun *)arg;
    J *arr = json_parse(r->calls);
    int n = 0, allro = 1, lastw = -1, vdone = -1;
    const char **ids, **nms, **ars;
    char **res, **dif, (*cn)[128];
    for (J *c = arr ? arr->child : NULL; c; c = c->next)
        n++;
    ids = (const char **)calloc((size_t)n + 1, sizeof(char *));
    nms = (const char **)calloc((size_t)n + 1, sizeof(char *));
    ars = (const char **)calloc((size_t)n + 1, sizeof(char *));
    res = (char **)calloc((size_t)n + 1, sizeof(char *));
    dif = (char **)calloc((size_t)n + 1, sizeof(char *));
    cn = (char(*)[128])calloc((size_t)n + 1, 128);
    if (!ids || !nms || !ars || !res || !dif || !cn)
    { /* out of memory: no call runs (as when the thread cannot start, tool_run_start) */
        free((void *)ids);
        free((void *)nms);
        free((void *)ars);
        free(res);
        free(dif);
        free(cn);
        j_free(arr);
        free(r->calls);
        free(r);
        post_msg(MSG_STATUS, "Out of memory: the tool calls were not run");
        post_msg(MSG_TOOLSDONE, "");
        return 0;
    }
    {
        int i = 0;
        for (J *c = arr ? arr->child : NULL; c; c = c->next, i++)
        {
            ids[i] = j_str(j_get(c, "id"));
            nms[i] = j_str(j_get(j_get(c, "function"), "name"));
            ars[i] = j_str(j_get(j_get(c, "function"), "arguments"));
            if (!nms[i])
                nms[i] = "";
            if (!ars[i])
                ars[i] = "{}";
            tool_canon(nms[i], cn[i], 128);
            if (!tool_is_ro(cn[i]) || !strcmp(cn[i], "summarize_file") || !strcmp(cn[i], "agent"))
                allro = 0; /* summarize_file and agent are read-only but use the shared g_req handle (and the KV slot) */
        }
    }
    if (n > 1 && allro)
    { /* read-only calls do not depend on each other and never ask: run them at the same time */
        TPar *tp = (TPar *)calloc((size_t)n, sizeof(TPar));
        HANDLE *th = (HANDLE *)calloc((size_t)n, sizeof(HANDLE));
        char st[120];
        snprintf(st, sizeof st, "Running %d read-only tools in parallel ...", n);
        post_msg(MSG_STATUS, st);
        for (int i = 0; i < n; i++)
        {
            tp[i].nm = nms[i];
            tp[i].ar = ars[i];
            tp[i].id = ids[i];
            tool_state_post(ids[i], 0, NULL);
            th[i] = CreateThread(NULL, 0, tool_par_thread, &tp[i], 0, NULL);
            if (!th[i])
                tool_par_thread(&tp[i]);
        }
        for (int i = 0; i < n; i++)
            if (th[i])
            {
                WaitForSingleObject(th[i], INFINITE);
                CloseHandle(th[i]);
            }
        for (int i = 0; i < n; i++)
            res[i] = tp[i].res;
        free(tp);
        free(th);
    }
    else
    {
        snprintf(g_cp_conv, sizeof g_cp_conv, "%s", r->conv);
        for (int i = 0; i < n && !g_stop; i++)
        {
            char st[200];
            snprintf(st, sizeof st, "Running tool: %.150s ...", nms[i]);
            post_msg(MSG_STATUS, st);
            snprintf(g_cp_tcid, sizeof g_cp_tcid, "%s", ids[i] ? ids[i] : "");
            tool_state_post(ids[i], 0, NULL);
            t_tool_id = ids[i];
            if (crit_id(ids[i]) && !strcmp(cn[i], "agent"))
            { /* the self-check llamac added (setting critique): its own switch, so the Tools list, the tool set
                 and approvals do not apply */
                J *ca = json_parse(ars[i]);
                t_ag_crit = 1;
                res[i] = agent_call(ca);
                t_ag_crit = 0;
                j_free(ca);
            }
            else
                res[i] = tool_execute(nms[i], ars[i]);
            t_tool_id = NULL;
            dif[i] = t_tool_diff;
            t_tool_diff = NULL;
            tool_state_post(ids[i], 1, res[i]);
            cp_call_done(); /* checkpoint.h: how the call left the files it changed */
            g_cp_tcid[0] = 0;
            if (tool_changes_files(cn[i]) && strncmp(res[i], "Error", 5) && strncmp(res[i], "The user denied", 15))
                lastw = i;
        }
        g_cp_conv[0] = 0;
    }
    if (lastw >= 0 && G.verify[0] && G.fsroot[0] && !g_stop)
    { /* the user's verify command (build, tests, lint) checks the change; its output goes back to the model */
        char *out, st[300];
        SB m = {0};
        snprintf(st, sizeof st, "Verifying: %.250s ...", G.verify);
        post_msg(MSG_STATUS, st);
        out = fs_run_cmd(G.verify, NULL, 300, 0);
        { /* capped here, not by the loop below: that one keeps a file tool's BEGINNING and cut the check's errors
             (at the end) when the free context was small. The change's own result gets at most half the cap; the
             check keeps its end and first failure line (as run_command), up to 6000 and at least 1500 characters,
             so a tight context may go over the cap by that much. */
            char *w = tool_cap(res[lastw], r->cap / 2, cn[lastw]);
            size_t room;
            sb_puts(&m, w);
            free(w);
            sb_puts(&m, "\n\n[Automatic check after this change - ");
            sb_puts(&m, G.verify);
            sb_puts(&m, "]\n");
            room = r->cap > m.n + 1500 ? r->cap - m.n : 1500;
            if (!tx_cmd_passed(&m, out)) /* a pass: its status and last lines; a failure: what the model needs to fix it */
                tx_clip_cmd(&m, out, room > 6000 ? 6000 : room);
        }
        free(out);
        res[lastw] = m.p;
        vdone = lastw;
    }
    for (int i = 0; i < n; i++)
    {
        SB m = {0};
        if (!res[i])
            break; /* stopped before this call ran */
        char *img = NULL;
        if (!strncmp(res[i], "\x01IMAGE ", 7) && strchr(res[i], '\n'))
        { /* an image result: the image is kept apart, only the text is capped */
            char *nl = strchr(res[i], '\n'), *tx = xstrdup(nl + 1);
            img = xstrndup(res[i], (size_t)(nl - res[i]));
            free(res[i]);
            res[i] = tx;
        }
        if (i != vdone) /* the self-check's report keeps its closing instruction (tools_core.h crit_cap) */
            res[i] = crit_id(ids[i]) && !strcmp(cn[i], "agent") ? crit_cap(res[i], r->cap) : tool_cap(res[i], r->cap, cn[i]);
        utf8_sanitize(res[i]);
        sb_puts(&m, ids[i] ? ids[i] : "");
        sb_putc(&m, '\n');
        sb_puts(&m, nms[i]);
        sb_putc(&m, '\n');
        if (dif[i])
        { /* the diff view's data goes with the result, length-prefixed (it has line breaks) */
            utf8_sanitize(dif[i]);
            sb_printf(&m, "\x02" "DIFF %u\n", (unsigned)strlen(dif[i]));
            sb_puts(&m, dif[i]);
        }
        if (img)
        {
            sb_puts(&m, img);
            sb_putc(&m, '\n');
            free(img);
        }
        sb_puts(&m, res[i]);
        post_msg(MSG_TOOLRESULT, sbs(&m));
        free(m.p);
        free(res[i]);
    }
    for (int i = 0; i < n; i++)
        free(dif[i]);
    free(dif);
    free((void *)ids);
    free((void *)nms);
    free((void *)ars);
    free(res);
    free(cn);
    j_free(arr);
    free(r->calls);
    free(r);
    post_msg(MSG_TOOLSDONE, "");
    return 0;
}
/* cap: most characters per result; conv_id: chat the calls belong to (file checkpoints) */
static void tool_run_start(const char *calls, size_t cap, const char *conv_id)
{
    TRun *r = (TRun *)calloc(1, sizeof *r);
    if (!r || !(r->calls = xstrdup(calls)))
    {
        free(r);
        post_msg(MSG_STATUS, "Out of memory: the tool calls were not run");
        post_msg(MSG_TOOLSDONE, "");
        return;
    }
    r->cap = cap > TOOL_MAX_RESULT ? TOOL_MAX_RESULT : cap < 4000 ? 4000 : cap;
    snprintf(r->conv, sizeof r->conv, "%s", conv_id ? conv_id : "");
    HANDLE h = CreateThread(NULL, 0, tool_runner, r, 0, NULL);
    if (h)
        CloseHandle(h);
    else
    {
        free(r->calls);
        free(r);
        post_msg(MSG_TOOLSDONE, "");
    }
}

/* ---------- get_datetime: current local date/time (models cannot know it; read-only, runs without asking) ---------- */
static char *date_call(void)
{
    static const char *wd[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    SYSTEMTIME lt, ut;
    TIME_ZONE_INFORMATION tz;
    DWORD r = GetTimeZoneInformation(&tz);
    LONG bias = tz.Bias + (r == TIME_ZONE_ID_DAYLIGHT ? tz.DaylightBias : tz.StandardBias); /* minutes, UTC = local + bias */
    char out[300], sign = bias <= 0 ? '+' : '-';
    GetLocalTime(&lt);
    GetSystemTime(&ut);
    if (bias < 0)
        bias = -bias;
    snprintf(out, sizeof out, "Local date: %04d-%02d-%02d (%s)\nLocal time: %02d:%02d:%02d\nUTC offset: %c%02ld:%02ld\nISO 8601: %04d-%02d-%02dT%02d:%02d:%02d%c%02ld:%02ld\nUTC: %04d-%02d-%02dT%02d:%02d:%02dZ",
             lt.wYear, lt.wMonth, lt.wDay, wd[lt.wDayOfWeek % 7], lt.wHour, lt.wMinute, lt.wSecond,
             sign, bias / 60, bias % 60,
             lt.wYear, lt.wMonth, lt.wDay, lt.wHour, lt.wMinute, lt.wSecond, sign, bias / 60, bias % 60,
             ut.wYear, ut.wMonth, ut.wDay, ut.wHour, ut.wMinute, ut.wSecond);
    return xstrdup(out);
}
static void date_register(void)
{
    if (!G.tools_on)
        return;
    tool_add("get_datetime", "Get the current local date, weekday, time and UTC offset from the user's computer. Call it whenever the answer depends on today's date or the time; never guess the date.",
             "{\"type\":\"object\",\"properties\":{}}", 0, 0, "get_datetime", 1, 0);
}

/* ---------- guides: data\guides\*.md, read on demand ----------
   Long instructions (coding rules, style guides, project notes) cost tokens in every request when they sit in the
   system prompt. As guides only their names and one-line descriptions are sent; the model reads one when needed. */
static int guide_name_ok(const char *n)
{
    if (!n || !*n || strlen(n) > 60)
        return 0;
    for (const char *p = n; *p; p++)
        if (!(isalnum((unsigned char)*p) || *p == '-' || *p == '_' || *p == ' ' || *p == '.'))
            return 0;
    return strstr(n, "..") == NULL;
}
static char *guide_call(J *a)
{
    const char *nm = j_str(j_get(a, "name"));
    wchar_t rel[120], p[MAX_PATH];
    wchar_t *wn;
    size_t len;
    char *b;
    if (!guide_name_ok(nm))
        return xstrdup("Error: unknown guide name");
    wn = w_from(nm);
    _snwprintf(rel, 120, L"guides\\%ls.md", wn);
    rel[119] = 0;
    free(wn);
    data_path(rel, p);
    b = (char *)read_file(p, &len);
    if (!b)
        return xstrdup("Error: no guide with that name");
    return b;
}
static void guides_register(void)
{
    wchar_t pat[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    SB d = {0}, en = {0};
    int n = 0;
    if (!G.tools_on)
        return;
    data_path(L"guides\\*.md", pat);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    sb_puts(&d, "Read one of the user's guides: longer instructions to follow for a kind of task. Read the matching guide before starting such a task. Available:");
    do
    {
        char *nm, *b, *dot;
        wchar_t p[MAX_PATH];
        size_t len;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            continue;
        nm = u_from(fd.cFileName);
        dot = strrchr(nm, '.');
        if (dot)
            *dot = 0;
        if (!guide_name_ok(nm))
        {
            free(nm);
            continue;
        }
        {
            wchar_t rel[MAX_PATH];
            _snwprintf(rel, MAX_PATH, L"guides\\%ls", fd.cFileName);
            rel[MAX_PATH - 1] = 0;
            data_path(rel, p);
        }
        b = (char *)read_file(p, &len);
        sb_puts(&d, "\n- ");
        sb_puts(&d, nm);
        if (b)
        { /* first non-empty line, without heading marks, is the description */
            char *s = b, *e;
            while (*s == '\n' || *s == '\r' || *s == ' ' || *s == '#')
                s++;
            e = s;
            while (*e && *e != '\n' && *e != '\r')
                e++;
            if (e > s)
            {
                sb_puts(&d, ": ");
                sb_add(&d, s, tx_cut(s, (size_t)(e - s), 160));
            }
            free(b);
        }
        sb_puts(&en, n++ ? "," : "");
        sb_json(&en, nm);
        free(nm);
    } while (FindNextFileW(h, &fd) && n < 40);
    FindClose(h);
    if (n)
    {
        SB sc = {0};
        sb_puts(&sc, "{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\",\"enum\":[");
        sb_puts(&sc, sbs(&en));
        sb_puts(&sc, "]}},\"required\":[\"name\"]}");
        tool_add("read_guide", sbs(&d), sbs(&sc), 0, 0, "read_guide", 1, 0);
        free(sc.p);
    }
    free(d.p);
    free(en.p);
}

static void tools_apply_settings(void)
{
    fs_register();
    mem_register();
    date_register();
    guides_register();
    skills_register();
    extra_register();
    agent_register();
    if (G.tools_on && !g_mcp_started)
        mcp_start_async();
}
static void tools_startup(void)
{
    fs_register();
    mem_register();
    date_register();
    guides_register();
    skills_register();
    extra_register();
    agent_register();
    if (G.tools_on)
        mcp_start_async();
}

#endif /* LLAMAC_TOOLS_H */
