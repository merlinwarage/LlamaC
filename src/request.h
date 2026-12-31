/* request.h - llama-server request body builder (portable) */
#ifndef LLAMAC_REQUEST_H
#define LLAMAC_REQUEST_H

static int g_nslots; /* llama-server slots (/props total_slots), 0 = unknown or not llama.cpp (written by http.h models_apply) */
static volatile long g_ag_shared; /* a sub-agent just used the chat's only slot (research.h): the next chat request's timings say
                                   whether the server's prompt cache brought the chat back (worker.h) */

/* ======================= request builder ======================= */
static const char *role_name(int r) { return r == ROLE_USER ? "user" : r == ROLE_ASSIST ? "assistant"
                                                                   : r == ROLE_TOOL     ? "tool"
                                                                                        : "system"; }
/* Set by the caller before build_request(): the context size the request has to fit (0 = unknown, no fitting). */
static int g_req_lim;
static double g_cpt = 3.0;                      /* characters per token, calibrated from server timings */
static size_t g_req_media; /* bytes of base64 images / audio in it: not text, kept out of the chars-per-token calibration */
static size_t g_req_chars;                      /* characters of the last request's messages + tools */
static int g_req_fit_elided, g_req_fit_clipped; /* what fitting did to the last request (status line) */
static int g_req_fit_dropped;

/* head (2/3) + tail (1/3) of s, at most cap bytes, UTF-8 safe */
static void put_clipped(SB *o, const char *s, size_t cap)
{
    size_t n = strlen(s), h, t;
    if (n <= cap)
    {
        sb_add(o, s, n);
        return;
    }
    h = tx_cut(s, n, cap * 2 / 3);
    t = n - (cap - h);
    while (t < n && ((unsigned char)s[t] & 0xC0) == 0x80)
        t++;
    sb_add(o, s, h);
    sb_printf(o, FIT_CLIP_FMT, (unsigned long long)(t - h));
    sb_puts(o, s + t);
}
static void put_msg_content(SB *s, Node *m, const char *suffix)
{
    int media = 0;
    for (int i = 0; i < m->na; i++)
        if (m->att[i].kind != ATT_TEXT)
            media = 1;
    SB t = {0};
    sb_puts(&t, m->content);
    for (int i = 0; i < m->na; i++)
        if (m->att[i].kind == ATT_TEXT)
        {
            sb_puts(&t, "\n\n--- File: ");
            sb_puts(&t, m->att[i].name);
            sb_puts(&t, " ---\n");
            sb_puts(&t, m->att[i].elided ? ATT_STUB : m->att[i].data);
        }
    if (suffix)
        sb_puts(&t, suffix);
    if (!media)
    {
        sb_json(s, sbs(&t));
        free(t.p);
        return;
    }
    sb_puts(s, "[{\"type\":\"text\",\"text\":");
    sb_json(s, sbs(&t));
    sb_putc(s, '}');
    free(t.p);
    for (int i = 0; i < m->na; i++)
    {
        Att *a = &m->att[i];
        if (a->kind == ATT_IMAGE)
        {
            sb_puts(s, ",{\"type\":\"image_url\",\"image_url\":{\"url\":");
            sb_json(s, a->data);
            g_req_media += strlen(a->data);
            sb_puts(s, "}}");
        }
        else if (a->kind == ATT_AUDIO)
        {
            sb_puts(s, ",{\"type\":\"input_audio\",\"input_audio\":{\"data\":");
            sb_json(s, a->data);
            g_req_media += strlen(a->data);
            sb_printf(s, ",\"format\":\"%s\"}}", strstr(a->mime, "wav") ? "wav" : "mp3");
        }
    }
    sb_putc(s, ']');
}
/* the arguments (JSON text) of the call that produced tool result p[i], from the assistant message before it;
   malloc'd, NULL when not found */
static char *tool_call_args(Conv *c, const int *p, int i)
{
    Node *m = &c->n[p[i]];
    char *args = NULL;
    for (int k = i - 1; k >= 0; k--)
    {
        Node *x = &c->n[p[k]];
        if (x->role != ROLE_ASSIST)
            continue;
        if (x->tcalls && m->tcid)
        {
            J *a = json_parse(x->tcalls);
            for (J *e = a ? a->child : NULL; e && !args; e = e->next)
            {
                const char *id = j_str(j_get(e, "id")), *s;
                if (id && !strcmp(id, m->tcid) && (s = j_str(j_get(j_get(e, "function"), "arguments"))) != NULL)
                    args = xstrdup(s);
            }
            j_free(a);
        }
        break;
    }
    return args;
}
/* Does the stub of m keep a brief of its output? run_command results of at least STUB_CMD_MIN characters that are
   command results ("exit code:"): the stub then stays far smaller than the result (tx_cmd_brief <= TX_BRIEF_MAX), so
   the size estimates below never turn negative. Shorter results get the plain stub. */
#define STUB_CMD_MIN 2000
static int tool_stub_cmd(const Node *m)
{
    size_t body;
    return m->role == ROLE_TOOL && m->elided != 2 && m->tname && !strcmp(m->tname, "run_command") && m->content &&
           strlen(m->content) >= STUB_CMD_MIN && tx_cmd_status(m->content, &body) >= 0;
}
/* Short replacement for an old tool result: names the call so the model can repeat it if it needs the data.
   elided 2: the same call was made again later, so its newer result is in the context. */
static void tool_stub(SB *o, Conv *c, const int *p, int i)
{
    Node *m = &c->n[p[i]];
    char *args = tool_call_args(c, p, i);
    size_t lines = 1, n = strlen(m->content);
    for (const char *q = m->content; *q; q++)
        lines += *q == '\n';
    sb_puts(o, FIT_STUB_HEAD);
    sb_puts(o, m->tname && *m->tname ? m->tname : "a tool");
    if (args)
    {
        size_t al = tx_cut(args, strlen(args), 200);
        sb_putc(o, '(');
        sb_add(o, args, al);
        if (al < strlen(args))
            sb_puts(o, "...");
        sb_putc(o, ')');
    }
    if (m->elided == 2)
        sb_printf(o, FIT_STUB_AGAIN_FMT,
                  (unsigned long long)lines, (unsigned long long)n);
    else
        sb_printf(o, FIT_STUB_FMT,
                  (unsigned long long)lines, (unsigned long long)n);
    if (tool_stub_cmd(m))
    { /* a long command result keeps its exit code and failure lines: the model may still need them */
        sb_puts(o, FIT_STUB_CMD);
        tx_cmd_brief(o, m->content);
    }
    free(args);
}
/* about how many characters tool_stub writes for m (the context estimates of elision and fitting) */
static size_t tool_stub_est(const Node *m)
{
    size_t e = 250;
    if (tool_stub_cmd(m))
    {
        SB b = {0};
        tx_cmd_brief(&b, m->content);
        e += sizeof FIT_STUB_CMD - 1 + b.n;
        free(b.p);
    }
    return e;
}
/* read-only built-in tools: a later call with the same arguments returns the same or newer data, so the earlier
   result is redundant. Not MCP tools (a repeated call may mean "next page"), not research (a new report each time). */
static int tool_repeatable(const char *nm)
{
    static const char *const R[] = {"read_file", "list_directory", "grep", "search_files", "glob", "find_symbol",
                                    "compare_lines", "read_guide", "system_info", "summarize_file", "mcp_tools"};
    for (size_t k = 0; nm && k < sizeof R / sizeof *R; k++)
        if (!strcmp(nm, R[k]))
            return 1;
    return 0;
}
/* "name\x1F" + the arguments without blanks outside strings ({"path": "a"} and {"path":"a"} are the same call) */
static char *tool_call_key(const char *nm, const char *args)
{
    SB o = {0};
    int q = 0;
    sb_puts(&o, nm);
    sb_putc(&o, '\x1F');
    for (const char *s = args; *s; s++)
    {
        if (q)
        {
            sb_putc(&o, *s);
            if (*s == '\\' && s[1])
                sb_putc(&o, *++s);
            else if (*s == '"')
                q = 0;
        }
        else if (*s == '"')
        {
            q = 1;
            sb_putc(&o, *s);
        }
        else if (!isspace((unsigned char)*s))
            sb_putc(&o, *s);
    }
    return o.p;
}
/* Repeated calls: how many times the call of tool result node t (normally the leaf) was made in the current task -
   since the last user message the user typed before the task (mid-task messages do not start a new one) - with the
   same arguments AND exactly the same result, this one included. Results replaced by a "removed to save context"
   stub (elided 1) do not count: the model could no longer see them, so calling again was right. A result that
   changed (a file edited in between, a command whose output moved on) is not a repeat. */
#define TOOL_REPEAT_MIN 3
static int tool_repeat_count(Conv *c, int t)
{
    int *p, n = conv_path(c, &p), i = -1, start = 0, cnt = 1;
    char *a, *key;
    Node *m;
    size_t lm;
    for (int k = 0; k < n; k++)
        if (p[k] == t)
            i = k;
    if (i < 0 || c->n[t].role != ROLE_TOOL || !c->n[t].tname || !c->n[t].content)
    {
        free(p);
        return 0;
    }
    m = &c->n[t];
    lm = strlen(m->content);
    for (int k = i - 1; k >= 0; k--)
        if (turn_start(&c->n[p[k]])) /* a message sent mid-task and LlamaC Loop nudges go on with the task */
        {
            start = k + 1;
            break;
        }
    a = tool_call_args(c, p, i);
    if (!a)
    {
        free(p);
        return 0;
    }
    key = tool_call_key(m->tname, a);
    free(a);
    for (int k = start; k < i; k++)
    {
        Node *x = &c->n[p[k]];
        char *xa, *xk;
        if (x->role != ROLE_TOOL || x->elided == 1 || !x->tname || strcmp(x->tname, m->tname) || !x->content || strncmp(x->content, m->content, lm) ||
            (x->content[lm] && strncmp(x->content + lm, TOOL_REPEAT_HEAD, sizeof TOOL_REPEAT_HEAD - 1))) /* an earlier note does not count */
            continue;
        xa = tool_call_args(c, p, k);
        if (!xa)
            continue;
        xk = tool_call_key(x->tname, xa);
        cnt += !strcmp(xk, key);
        free(xk);
        free(xa);
    }
    free(key);
    free(p);
    return cnt;
}
/* Tier 1 of compression (compact.h compact_elide): marks, once, what the model no longer needs in full.
   - a tool result (>= 600 chars) before the latest user message -> stub (Node.elided 1);
   - a result of a tool_repeatable call made again later on the path with the same arguments, in ANY turn (also the
     current one, where an agent run re-reads files) -> stub that points to the newer result (elided 2);
   - a knowledge passage ("knowledge: ..." attachment) of a user message before the latest one -> stub (Att.elided);
     kb_attach attaches it again when a later message matches it.
   Saved with the chat, so every later request sends the same text (the server's cache) until the next compression.
   Returns the characters saved; apply 0 = only count them (nothing is marked). */
/* Can `newer` (a later result of the same call) stand in for `older`? Not when it is an error, a refusal or the
   LlamaC Loop gate's "Not run", and not when it was cut to fit the free context (the per-call cap shrinks as the
   context fills) while the older one was complete: the stub would point to text that is not there. */
static int tool_result_usable(const char *newer, const char *older)
{
    static const char CUT[] = "\n[output cut at ";
    if (!newer || !*newer || !strncmp(newer, "Error", 5) || !strncmp(newer, "Not run", 7) || !strncmp(newer, "The user denied", 15))
        return 0;
    return !strstr(newer, CUT) || strstr(older, CUT) != NULL;
}
static size_t ctx_elide_x(Conv *c, int apply)
{
    int *p, n = conv_path(c, &p), lastu = -1;
    size_t saved = 0;
    char **key = (char **)calloc((size_t)n + 1, sizeof(char *));
    for (int i = 0; i < n; i++)
    {
        Node *m = &c->n[p[i]];
        if (turn_start(m)) /* a message sent mid-task does not end the task: its results stay */
            lastu = i;
        if (m->role == ROLE_TOOL && tool_repeatable(m->tname))
        {
            char *a = tool_call_args(c, p, i);
            if (a)
                key[i] = tool_call_key(m->tname, a);
            free(a);
        }
    }
    for (int i = 0; i < n; i++)
    {
        Node *m = &c->n[p[i]];
        if (m->role == ROLE_TOOL && !m->elided)
        {
            size_t L = strlen(m->content);
            int mark = 0;
            if (key[i] && L >= 400)
                for (int j = i + 1; j < n && !mark; j++)
                    if (key[j] && !strcmp(key[i], key[j]) && tool_result_usable(c->n[p[j]].content, m->content))
                        mark = 2;
            if (!mark && i < lastu && L >= 600)
                mark = 1;
            if (mark)
            {
                saved += L - tool_stub_est(m);
                if (apply)
                    m->elided = m->elnew = mark;
            }
        }
        else if (m->role == ROLE_USER && i < lastu)
            for (int a = 0; a < m->na; a++)
            {
                Att *t = &m->att[a];
                size_t L = strlen(t->data);
                if (t->kind == ATT_TEXT && !t->elided && !strncmp(t->name, "knowledge: ", 11) && L > sizeof ATT_STUB + 100)
                {
                    saved += L - sizeof ATT_STUB;
                    if (apply)
                        t->elided = t->elnew = 1;
                }
            }
    }
    for (int i = 0; i < n; i++)
        free(key[i]);
    free(key);
    free(p);
    if (saved && apply)
        c->dirty = 1;
    return saved;
}
static size_t ctx_elide(Conv *c) { return ctx_elide_x(c, 1); }
/* Stubs set by ctx_elide since the last request was sent (elnew): the server's cache still holds those results in
   full. op 0 = count them, -1 = take them back for a moment (elided 0), 1 = set them again. Returns their characters.
   build_summary_request sends them in full, so its prompt is the cached one; build_request (a real send) clears elnew. */
static size_t elide_pending(Conv *c, int op)
{
    size_t ch = 0;
    for (int i = 0; i < c->cnt; i++)
    {
        Node *m = &c->n[i];
        if (m->elnew)
        {
            ch += strlen(m->content) - (strlen(m->content) > tool_stub_est(m) ? tool_stub_est(m) : 0);
            if (op)
                m->elided = op > 0 ? m->elnew : 0;
        }
        for (int a = 0; a < m->na; a++)
            if (m->att[a].elnew)
            {
                ch += strlen(m->att[a].data);
                if (op)
                    m->att[a].elided = op > 0;
            }
    }
    return ch;
}
static char *tools_schema_build(void); /* defined in tools.h: JSON array for the "tools" request field, or NULL */
/* AGENTS.md text for the system message, after the system prompt; NULL = none. Filled before each request by
   sys_extra_refresh() (skills.h); the same file contents give the same text, so the KV prefix stays valid. */
static char *g_agents_txt;
/* Where the file tools work (the root folder's full path), right after the system prompt; NULL = no file tools.
   Without it models guess Documents or the program folder. Filled by sys_extra_refresh() like g_agents_txt. */
static char *g_env_txt;
/* that root folder's full path alone, set together with g_env_txt (NULL = no file tools): stamped on the user message
   a request is sent for (Node.root), so a later switch of the root shows in the chat (ROOT_CHANGED_FMT) */
static char *g_root_txt;
/* LlamaC Loop (loop.h): how the work is carried over, after AGENTS.md; NULL = loop off. g_req_notools = the next
   request sends tool_choice "none" (the handoff notes: the tools stay in the prompt, so its cache stays valid) */
static const char *g_loop_txt;
static int g_req_notools;
static const char *g_req_tail_user; /* build_summary_request: a user message after the chat's messages (NULL = none) */
/* 1 = the server's chat template takes reasoning_effort and accepts "off" (Qwen4): the Think button off then sends
   reasoning_effort "off" next to enable_thinking false. llama-server fills a missing one from its defaults
   (enable_thinking true, reasoning_effort high), and that template raises "Conflicting thinking settings" when
   only one of the two says off (checked 2026-12-10, b13101). Set by models_apply from /props. */
static int g_effort_off;
/* /props -> g_effort_off: chat_template_caps.supports_reasoning_effort, "off" not in reasoning_effort_rejected, and
   the template text names 'off' (a template with other levels only, e.g. low/medium/high, may raise on it) */
static int props_effort_off(J *props)
{
    J *caps = j_get(props, "chat_template_caps"), *se, *rej;
    const char *tp = j_str(j_get(props, "chat_template"));
    if (!caps || !(se = j_get(caps, "supports_reasoning_effort")) || se->num == 0)
        return 0;
    if ((rej = j_get(caps, "reasoning_effort_rejected")) && rej->t == J_ARR)
        for (J *c = rej->child; c; c = c->next)
            if (j_str(c) && !strcmp(j_str(c), "off"))
                return 0;
    return tp && (strstr(tp, "'off'") || strstr(tp, "\"off\""));
}
/* Reasoning effort (the Think button's menu, setting effort). From llama-server's /props: g_effort_caps = the chat
   template takes reasoning_effort, g_effort_levels = the levels it accepts, "|low|high|xhigh|" ("" = not listed).
   Levels not listed by the server: low / medium / high. */
static int g_effort_caps;
static int g_keep_caps; /* /props chat_template_caps.supports_preserve_reasoning: the template renders the reasoning of
                           earlier replies (Qwen4), so leaving it out later changes the prompt (request.h keep_reasoning) */
static int g_ptc_caps; /* /props chat_template_caps.supports_parallel_tool_calls: parallel_tool_calls may be sent */
static char g_effort_levels[128];
#define EFFORT_STD "|low|medium|high|"
/* ---- effort levels when /props lists none (Bonsai: supports_reasoning_effort but no reasoning_effort_levels; the
   built-in low|medium|high then offered "high", which its template rejects, and not its default "xhigh") ---- */
static int effort_rank(const char *w, size_t n)
{ /* menu order: weakest first; unknown words last, in the order found */
    static const char *const R[] = {"minimal", "low", "medium", "high", "xhigh", "max", NULL};
    for (int i = 0; R[i]; i++)
        if (strlen(R[i]) == n && !strncmp(w, R[i], n))
            return i;
    return 100;
}
/* adds word w[0..n) to the "|a|b|" list out (no duplicates, no off / none / default, kept in effort_rank order) */
static void effort_list_add(char *out, size_t cap, const char *w, size_t n)
{
    char k[24], *p, tmp[128];
    int r;
    if (!n || n > 12 || (n == 3 && !strncmp(w, "off", 3)) || (n == 4 && !strncmp(w, "none", 4)) || (n == 7 && !strncmp(w, "default", 7)) ||
        (n == 3 && !strncmp(w, "and", 3)) || (n == 2 && !strncmp(w, "or", 2)))
        return;
    snprintf(k, sizeof k, "|%.*s|", (int)n, w);
    if (strstr(out, k))
        return;
    r = effort_rank(w, n);
    for (p = out[0] ? out + 1 : out; *p;)
    { /* insert before the first entry ranked higher */
        char *e = strchr(p, '|');
        if (!e || effort_rank(p, (size_t)(e - p)) > r)
            break;
        p = e + 1;
    }
    if (!out[0])
    {
        if (strlen(k) < cap)
            strcpy(out, k);
        return;
    }
    if (strlen(out) + n + 1 >= cap || strlen(out) + n + 1 >= sizeof tmp)
        return;
    snprintf(tmp, sizeof tmp, "%.*s%.*s|%s", (int)(p - out), out, (int)n, w, p);
    strcpy(out, tmp);
}
static size_t effort_word(const char *s)
{
    size_t n = 0;
    while ((s[n] >= 'a' && s[n] <= 'z') || s[n] == '_' || (n && s[n] >= '0' && s[n] <= '9'))
        n++;
    return n;
}
/* the levels a Jinja chat template compares reasoning_effort with: "reasoning_effort|default('xhigh')",
   "x_reasoning_effort == 'low'", "... reasoning_effort not in ('xhigh', 'medium', 'low')". Into out as "|a|b|";
   returns how many (0: none found, the caller keeps its fallback) */
static int effort_levels_from_template(const char *t, char *out, size_t cap)
{
    int k = 0;
    out[0] = 0;
    for (const char *p = t; p && (p = strstr(p, "reasoning_effort")) != NULL;)
    {
        const char *s = p + 16;
        p = s;
        while ((*s >= 'a' && *s <= 'z') || *s == '_')
            s++; /* reasoning_effort_x */
        while (*s == ' ')
            s++;
        if (!strncmp(s, "|default(", 9))
            s += 9;
        else if ((s[0] == '=' || s[0] == '!') && s[1] == '=')
            s += 2;
        else if (!strncmp(s, "in ", 3) || !strncmp(s, "not in ", 7))
        {
            s += s[0] == 'n' ? 7 : 3;
            while (*s == ' ')
                s++;
            if (*s != '(' && *s != '[')
                continue;
            for (s++; *s && *s != ')' && *s != ']' && *s != '%' && *s != '\n'; s++)
                if ((*s == '\'' || *s == '"') && effort_word(s + 1) && s[1 + effort_word(s + 1)] == *s)
                {
                    effort_list_add(out, cap, s + 1, effort_word(s + 1));
                    k++;
                    s += effort_word(s + 1) + 1;
                }
            continue;
        }
        else
            continue;
        while (*s == ' ')
            s++;
        if ((*s == '\'' || *s == '"') && effort_word(s + 1) && s[1 + effort_word(s + 1)] == *s)
        {
            effort_list_add(out, cap, s + 1, effort_word(s + 1));
            k++;
        }
    }
    return out[0] ? k : 0;
}
/* a server error that names the accepted levels: "Unexpected reasoning effort high. Supported types are xhigh
   (default), medium, and low." (llama-server, a template's raise_exception). Into out as "|a|b|"; 1 when it named
   at least two */
static int effort_levels_from_error(const char *msg, char *out, size_t cap)
{
    const char *s = NULL, *q;
    int c = 0;
    out[0] = 0;
    if (!msg || (!strstr(msg, "reasoning effort") && !strstr(msg, "reasoning_effort") && !strstr(msg, "Reasoning effort")))
        return 0;
    for (q = msg; (q = strstr(q, "upported")) != NULL; q++)
        s = q; /* the last one: the message may quote the template source before it */
    if (!s || !(q = strstr(s, " are")) || q - s > 40 || (q[4] != ' ' && q[4] != ':'))
        return 0; /* "Supported types are x", "Supported values are: 'x'" */
    for (s = q + 4; *s && *s != '.' && *s != '\n'; s++)
    { /* words that start here: "xhigh (default), medium, and low", 'low', "low" */
        size_t L = effort_word(s);
        if (L && !((s[-1] >= 'a' && s[-1] <= 'z') || s[-1] == '_'))
        {
            effort_list_add(out, cap, s, L);
            s += L - 1;
        }
    }
    for (const char *z = out; *z; z++)
        c += *z == '|';
    return c >= 3; /* "|a|b|": two levels or more */
}
/* levels a server error named, for one model (so a refresh of /props does not bring the wrong list back) */
static char g_effort_learned[128], g_effort_lmodel[256];
static void effort_learned_apply(const char *model)
{
    if (g_effort_caps && !g_effort_levels[0] && g_effort_learned[0] && model && !strcmp(model, g_effort_lmodel))
        strcpy(g_effort_levels, g_effort_learned);
}
static void props_effort(J *props)
{
    J *caps = j_get(props, "chat_template_caps"), *se = j_get(caps, "supports_reasoning_effort"), *lv = j_get(caps, "reasoning_effort_levels");
    g_effort_off = props_effort_off(props);
    g_effort_caps = se && se->num != 0;
    {
        J *pt = j_get(caps, "supports_parallel_tool_calls"), *pr = j_get(caps, "supports_preserve_reasoning");
        g_ptc_caps = pt && pt->num != 0;
        g_keep_caps = pr && pr->num != 0;
    }
    g_effort_levels[0] = 0;
    if (g_effort_caps && lv && lv->t == J_ARR)
        for (J *c = lv->child; c; c = c->next)
        {
            const char *v = j_str(c);
            size_t L = strlen(g_effort_levels);
            if (!v || !*v || strlen(v) > 12 || strchr(v, '|') || !strcmp(v, "off") || !strcmp(v, "none"))
                continue; /* off is the menu's own item */
            if (L + strlen(v) + 3 < sizeof g_effort_levels)
                snprintf(g_effort_levels + L, sizeof g_effort_levels - L, "%s%s|", L ? "" : "|", v);
        }
    if (g_effort_caps && !g_effort_levels[0] && j_str(j_get(props, "chat_template")))
        effort_levels_from_template(j_str(j_get(props, "chat_template")), g_effort_levels, sizeof g_effort_levels);
}
static void effort_reset(void) /* OpenAI-compatible mode or no /props */
{
    g_effort_off = g_effort_caps = g_ptc_caps = g_keep_caps = 0;
    g_effort_levels[0] = 0;
}
/* the levels the Think menu offers now, "|a|b|c|" */
static const char *effort_levels(const Cfg *g)
{
    return !cfg_compat(g) && g_effort_caps && g_effort_levels[0] ? g_effort_levels : EFFORT_STD;
}
static int bar_has(const char *list, const char *name)
{
    char k[40];
    snprintf(k, sizeof k, "|%s|", name);
    return strstr(list, k) != NULL;
}
/* How the chosen level is sent: 0 not at all, 1 chat_template_kwargs reasoning_effort (the template takes it),
   2 reasoning_budget_tokens (llama-server, a template without levels; the Think budget setting wins when set),
   3 top-level reasoning_effort (OpenAI-compatible API, Ollama, Strata); -1 = this server does not offer the level (not sent). */
static int effort_mode(const Cfg *g)
{
    if (g->nothink || !g->effort[0])
        return 0;
    if (!bar_has(effort_levels(g), g->effort))
        return -1;
    if (prov_effort_field(g->provider))
        return 3;
    if (g_effort_caps)
        return 1;
    return g->rbud[0] ? 0 : 2;
}
/* thinking budget standing in for a level when the template has no reasoning_effort */
static int effort_budget(const char *lv)
{
    return !strcmp(lv, "low") ? 1024 : !strcmp(lv, "medium") ? 4096 : !strcmp(lv, "high") ? 16384 : 32768;
}
static char *mem_digest_for(const char *query); /* memory.h */
static int mem_tools_sent(const Cfg *g);        /* memory.h: the request has memory_save and memory_search */
/* The memory digest is kept PER CHAT and saved with it (Conv.digest): a memory_save, a restart or a switch to another
   chat must not change the system prompt, because that invalidates llama-server's KV prefix cache for the whole
   history (measured 2026-12-12: "remember X", restart, continue -> everything after the digest reprocessed). It is
   chosen by relevance to the chat's first request, so it is made again only while the chat has its first exchange
   (c->cnt <= 3), and when it names the memory tools but they are not sent any more, or the other way round (tools or
   tool set switched: the tools array changes then anyway). A ready-made action (Conv.bare) gets none. */
static char *digest_cached(Conv *c, const Cfg *g, const char *query)
{
    if (!g->mem_on || c->bare)
        return NULL;
    if (!c->digest || c->cnt <= 3 ||
        (strstr(c->digest, "call memory_save") || strstr(c->digest, "use memory_search to find")) != mem_tools_sent(g))
    {
        char *d = mem_digest_for(query);
        if (!d)
            d = xstrdup("");
        if (!c->digest || strcmp(c->digest, d))
            c->dirty = 1;
        free(c->digest);
        c->digest = d;
    }
    return c->digest[0] ? xstrdup(c->digest) : NULL;
}
static size_t node_chars(Node *m)
{
    size_t n = strlen(m->content) + (m->tcalls ? strlen(m->tcalls) : 0) + 16;
    for (int a = 0; a < m->na; a++)
        if (m->att[a].kind == ATT_TEXT)
            n += (m->att[a].elided ? sizeof ATT_STUB : strlen(m->att[a].data)) + strlen(m->att[a].name) + 20;
    if (m->remind)
        n += strlen(m->remind) + 26;
    if (m->undone)
        n += strlen(m->undone) + sizeof UNDONE_FMT;
    return n;
}
/* The longest recent replies of the current model (generated tokens incl. reasoning, the last PRED_N): the reply
   reserve grows to fit them, so a model that thinks or writes long is not cut off at the end of the context.
   Only grows the fixed reserve, never shrinks it. Saved per model (modelstats.h sets the hooks; the tests leave them
   NULL): a restart or a model switch keeps what the model is known to need. */
#define PRED_N 8
static int g_pred[PRED_N], g_pred_i;
static char g_pred_model[sizeof ((Cfg *)0)->model];
/* a model's saved recent reply lengths, oldest first: the count read */
static int (*g_pred_load)(const char *model, int *v, int n);
/* save them (v oldest first, n values) */
static void (*g_pred_save)(const char *model, const int *v, int n);
static void pred_note(const char *model, int n)
{
    if (strcmp(model, g_pred_model))
    {
        memset(g_pred, 0, sizeof g_pred);
        g_pred_i = 0;
        snprintf(g_pred_model, sizeof g_pred_model, "%s", model);
        if (g_pred_load && *model)
            g_pred_i = g_pred_load(model, g_pred, PRED_N);
    }
    if (n > 0)
    {
        int v[PRED_N], k = 0;
        g_pred[g_pred_i++ % PRED_N] = n;
        for (int i = 0; i < PRED_N; i++)
        { /* oldest first: the next note replaces the oldest after a load as well */
            int x = g_pred[(g_pred_i + i) % PRED_N];
            if (x > 0)
                v[k++] = x;
        }
        if (g_pred_save && *model)
            g_pred_save(model, v, k);
    }
}
/* tokens to keep free for the reply judged by the recent replies: the longest + 1/8, at most half the context (a
   model that thinks for half of it needs that much: ctx_trigger leaves at most half too); 0 = no measurement for
   this model. Read-only (any thread): another model's values are read from the saved ones, not cached. */
static int pred_reserve(const char *model, int lim)
{
    int m = 0, tmp[PRED_N];
    const int *v = g_pred;
    if (strcmp(model, g_pred_model))
    {
        if (!g_pred_load || !*model)
            return 0;
        memset(tmp, 0, sizeof tmp);
        g_pred_load(model, tmp, PRED_N);
        v = tmp;
    }
    for (int i = 0; i < PRED_N; i++)
        if (v[i] > m)
            m = v[i];
    m += m / 8;
    return m < lim / 2 ? m : lim / 2;
}
/* a reply with finish_reason "length" ran out of context rather than into Max tokens: prompt + reply reached the
   context size (within 1/64 of it, at least 256 tokens: the server's own count differs a little from ours).
   maxtok = the Max tokens setting, 0 = none: a reply that reached it was cut there. */
static int reply_ctx_full(int prompt, int pred, int lim, int maxtok)
{
    int slack = lim / 64 > 256 ? lim / 64 : 256;
    if (prompt <= 0 || pred <= 0 || lim <= 0 || (maxtok > 0 && pred >= maxtok))
        return 0;
    return prompt + pred >= lim - slack;
}
/* what to note for the reserve after a reply that ran out of context: it needed more than it got (half again) */
static int pred_ctx_full(int pred) { return pred + pred / 2; }
/* tokens the server will need for the reply: max_tokens if set, else max(1/8 of the context, 2048, the recent
   replies), at most half */
static int reply_reserve(const Cfg *g, int lim)
{
    double mt = g->maxtok[0] ? atof(g->maxtok) : 0;
    int r = mt > 0 ? (int)mt : lim / 8;
    if (!(mt > 0) && r < 2048)
        r = 2048;
    if (!(mt > 0) && pred_reserve(g->model, lim) > r)
        r = pred_reserve(g->model, lim);
    if (r > lim / 2)
        r = lim / 2;
    return r;
}
/* Fitting ("context compiler"): when the request would not fit, decide per path node what to send, in order of
   least loss: (1) stub old tool results from earlier turns, oldest first; (2) stub tool results of the current
   turn except the newest two; (3) clip the remaining large tool results; (4) leave out whole early turns.
   mode[i]: 0 send, 1 stub, 2 clip to cap[i], 3 leave out. over = request size - budget (may be <= 0).
   Cache-friendly: (a) the stubs and clips of the previous request (Node.fitm) are applied first, so a request a
   little larger or smaller than the last one sends the same text; one is released (newest first) only when the
   request still has `slack` room with that result sent in full. So it only holds back what the previous request
   held back, at most one result + slack more than needed; (b) clip sizes are multiples of FIT_Q, so a
   budget that moves a little (chars per token are recalibrated after every reply) gives the same clipped text. */
#define FIT_Q 2048
static void fit_plan(Conv *c, const int *p, int n, int i0, long long over, long long slack, char *mode, size_t *cap)
{
    int lastu = -1, ntool = 0, seen = 0;
    long long seeded = 0;
    for (int i = i0; i < n; i++)
    {
        if (turn_start(&c->n[p[i]])) /* the current turn includes messages sent mid-task: never dropped or stubbed first */
            lastu = i;
        if (c->n[p[i]].role == ROLE_TOOL)
            ntool++;
    }
    for (int i = i0; i < n; i++)
    {
        Node *m = &c->n[p[i]];
        size_t L;
        if (m->role != ROLE_TOOL || m->elided || !m->fitm)
            continue;
        L = strlen(m->content);
        if (m->fitm == 1 && L >= 600)
        {
            mode[i] = 1;
            seeded += (long long)L - (long long)tool_stub_est(m);
        }
        else if (m->fitm == 2 && m->fitcap >= 4000 && m->fitcap < L)
        {
            mode[i] = 2;
            cap[i] = m->fitcap;
            seeded += (long long)(L - m->fitcap);
        }
    }
    for (int last = n; seeded > 0;)
    { /* hysteresis: an earlier decision is released (newest first) only when the request still has `slack` room
         after sending that result in full; so a request that grows and shrinks a little keeps the same text */
        int j = -1;
        long long sv;
        for (int i = last - 1; i >= i0 && j < 0; i--)
            if (mode[i] == 1 || mode[i] == 2)
                j = i;
        if (j < 0)
            break;
        sv = mode[j] == 1 ? (long long)strlen(c->n[p[j]].content) - (long long)tool_stub_est(&c->n[p[j]]) : (long long)(strlen(c->n[p[j]].content) - cap[j]);
        if (seeded - sv - over < slack)
            break;
        mode[j] = 0;
        cap[j] = 0;
        seeded -= sv;
        last = j;
    }
    over -= seeded;
    for (int pass = 0; pass < 2 && over > 0; pass++)
    {
        seen = 0;
        for (int i = i0; i < n && over > 0; i++)
        {
            Node *m = &c->n[p[i]];
            size_t L;
            if (m->role != ROLE_TOOL)
                continue;
            seen++;
            if (mode[i] || m->elided)
                continue;
            if (pass == 0 && i > lastu)
                continue;
            if (pass == 1 && seen > ntool - 2)
                continue;
            L = strlen(m->content);
            if (L < 600)
                continue;
            mode[i] = 1;
            over -= (long long)L - (long long)tool_stub_est(m);
        }
    }
    while (over > 0)
    { /* clip the largest remaining tool result */
        int best = -1;
        size_t bl = 0;
        for (int i = i0; i < n; i++)
        {
            Node *m = &c->n[p[i]];
            size_t L = mode[i] == 2 ? cap[i] : strlen(m->content);
            if (m->role == ROLE_TOOL && !m->elided && (mode[i] == 0 || mode[i] == 2) && L > 4000 && L > bl)
                best = i, bl = L;
        }
        if (best < 0)
            break;
        {
            size_t want = bl - (size_t)(over < (long long)bl ? over : (long long)bl);
            want -= want % FIT_Q;
            if (want < 4000)
                want = 4000;
            mode[best] = 2;
            cap[best] = want;
            over -= (long long)(bl - want);
        }
    }
    if (over > 0)
    { /* leave out early turns: always up to a user message, never the current turn. A node counts as what it would
         have sent, as the caller's total counted it: a tool result already stubbed by elision (m->elided) as its
         stub, not its full text (counted in full, the cut looked large and too few turns were left out) */
        int k = i0;
        long long cut = 0;
#define FIT_SENT(k_)                                                                                                 \
    ((long long)(mode[k_] == 1                                                                  ? tool_stub_est(&c->n[p[k_]]) \
                 : mode[k_] == 2                                                                ? cap[k_]                     \
                 : c->n[p[k_]].role == ROLE_TOOL && c->n[p[k_]].elided ? tool_stub_est(&c->n[p[k_]])                       \
                                                                                                : node_chars(&c->n[p[k_]])))
        while (k < lastu && cut < over)
        {
            cut += FIT_SENT(k);
            k++;
            while (k < lastu && c->n[p[k]].role != ROLE_USER)
            {
                cut += FIT_SENT(k);
                k++;
            }
        }
#undef FIT_SENT
        for (int i = i0; i < k; i++)
            mode[i] = 3;
        g_req_fit_dropped = k - i0;
    }
    for (int i = i0; i < n; i++)
    { /* remembered for the next request; counted for the status line */
        Node *m = &c->n[p[i]];
        if (m->role != ROLE_TOOL)
            continue;
        m->fitm = mode[i] == 1 || mode[i] == 2 ? mode[i] : 0;
        m->fitcap = mode[i] == 2 ? cap[i] : 0;
        g_req_fit_elided += mode[i] == 1;
        g_req_fit_clipped += mode[i] == 2;
    }
}
/* Does this assistant message carry its reasoning back (setting keepthink: 0 none, 1 after the last user message =
   the current tool loop, 2 all)? Thinking models plan in their reasoning; without it they lose the plan after every
   tool round. The chat template still decides what it renders (Qwen3 keeps only the current turn, Qwen4 with
   preserve_thinking all), and the server's cache holds the reasoning it generated, so sending it back also keeps the
   cached prefix. thin = the request is over budget: mode 2 falls back to 1. llama-server only: an OpenAI-style API
   may reject the field. */
/* keepthink 1 = auto: every reply when the template renders earlier replies' reasoning (g_keep_caps), else this turn.
   With such a template, reasoning sent during a tool loop and left out at the next user message changed the prompt
   at the turn's first reply: measured 2026-12-12 (Qwen4): 4257 tokens reprocessed (13.1 s) vs 29 with all kept, for
   1% more context. Over the fit budget, `thin` still falls back to this turn only. */
static int keep_mode(const Cfg *g)
{
    return g->keepthink == 1 && g_keep_caps ? 2 : g->keepthink;
}
static int keep_reasoning(const Cfg *g, const Node *m, int i, int lastu, int thin)
{
    if (m->role != ROLE_ASSIST || !m->reasoning[0] || g->keepthink <= 0 || cfg_compat(g))
        return 0;
    return i > lastu || (keep_mode(g) >= 2 && !thin);
}
static void build_messages(SB *s, Conv *c, const Cfg *g, size_t tools_chars)
{
    int thin = 0;
    int first = 1;
    int *p;
    int n;
    int tools_left = 0, i0 = 0, lastu = -1, lastt = -1, nimg = 0; /* lastt: the user message that started this turn */
    Att *imgs[16];
    char *md, *mode;
    size_t *cap;
    const char *query = "";
    SB sy = {0}, rem = {0};
    size_t start = s->n;
    g_req_media = 0;
    n = conv_path(c, &p);
    for (int i = 0; i < n; i++)
        if (c->n[p[i]].role == ROLE_USER)
        {
            query = c->n[p[i]].content;
            break;
        }
    if (n > 0 && c->n[p[0]].role == ROLE_SYS && c->n[p[0]].reasoning[0])
        query = c->n[p[0]].reasoning; /* the original prompt kept by a compression summary */
    md = digest_cached(c, g, query);
    mode = (char *)calloc((size_t)n + 1, 1);
    cap = (size_t *)calloc((size_t)n + 1, sizeof(size_t));
    g_req_fit_elided = g_req_fit_clipped = g_req_fit_dropped = 0;
    sb_puts(s, "\"messages\":[");
    sb_puts(&sy, sys_txt());
    if (g_env_txt && *g_env_txt)
    {
        if (sy.n)
            sb_puts(&sy, "\n\n");
        sb_puts(&sy, g_env_txt);
    }
    if (g_agents_txt && *g_agents_txt)
    {
        if (sy.n)
            sb_puts(&sy, "\n\n");
        sb_puts(&sy, g_agents_txt);
    }
    if (g_loop_txt && *g_loop_txt)
    {
        if (sy.n)
            sb_puts(&sy, "\n\n");
        sb_puts(&sy, g_loop_txt);
    }
    if (g->charts)
    {
        if (sy.n)
            sb_puts(&sy, "\n\n");
        sb_puts(&sy, SYS_CHARTS);
    }
    if (md)
    {
        if (sy.n)
            sb_puts(&sy, "\n\n");
        sb_puts(&sy, md);
        free(md);
    }
    /* A compression summary is always the first node of the path (a child of root). It is merged into the
       one system message: many chat templates reject a second system message or one that is not first. */
    if (n > 0 && c->n[p[0]].role == ROLE_SYS)
    {
        if (sy.n)
            sb_puts(&sy, "\n\n");
        if (c->n[p[0]].loop) /* LlamaC Loop handoff: the note describes itself (loop.h) */
            sb_puts(&sy, c->n[p[0]].content);
        else
        {
            sb_puts(&sy, SYS_SUMMARY_HEAD);
            sb_puts(&sy, c->n[p[0]].content);
        }
        if (c->n[p[0]].reasoning[0])
        {
            sb_puts(&sy, c->n[p[0]].loop ? SYS_LOOP_USERS_HEAD
                                         : SYS_ORIG_PROMPT_HEAD);
            sb_puts(&sy, c->n[p[0]].reasoning);
        }
        i0 = 1;
    }
    for (int i = i0; i < n; i++)
        if (c->n[p[i]].role == ROLE_USER)
        {
            lastu = i;
            if (turn_start(&c->n[p[i]])) /* a message sent between tool rounds or by the Loop: the turn goes on */
                lastt = i;
        }
    if (g->remind[0] && lastu >= 0 && !c->n[p[lastu]].remind && !g_req_tail_user) /* not in the summary request: it
                                                                                  repeats the last request as sent */
    { /* at the end of the latest message, where small models follow instructions best. Stored with the message
         (Node.remind) and sent with it from then on: dropping it from the previous message when the next one comes
         changed the prompt there, so the server processed everything after it again */
        c->n[p[lastu]].remind = xstrdup(g->remind);
        c->dirty = 1;
    }
    if (g_root_txt && *g_root_txt && lastu >= 0 && !c->n[p[lastu]].root && !g_req_tail_user)
    { /* the root folder this message is sent with, kept like the reminder: the note it may bring stays the same */
        c->n[p[lastu]].root = xstrdup(g_root_txt);
        c->dirty = 1;
    }
    if (g->budget && g_req_lim > 0)
    {
        long long total = (long long)sy.n + (long long)tools_chars, budget, rold = 0, slack;
        for (int i = i0; i < n; i++)
        {
            Node *m = &c->n[p[i]];
            total += m->role == ROLE_TOOL && m->elided ? (long long)tool_stub_est(m) : (long long)node_chars(m);
            if (keep_reasoning(g, m, i, lastt, 0))
            {
                long long r = (long long)strlen(m->reasoning) + 24;
                total += r;
                if (!keep_reasoning(g, m, i, lastt, 1))
                    rold += r; /* earlier turns' reasoning: the first thing left out when over budget */
            }
        }
        budget = (long long)((g_req_lim - reply_reserve(g, g_req_lim)) * g_cpt);
        slack = budget / 10; /* hysteresis: a decision that saved context stays until there is this much room */
        if (rold && (total > budget || (c->fit_thin && total > budget - slack)))
        {
            thin = 1;
            total -= rold;
        }
        c->fit_thin = thin;
        fit_plan(c, p, n, i0, total - budget, slack, mode, cap); /* also when it fits: releases or keeps the earlier plan */
    }
    if (g_req_fit_dropped)
        sb_printf(&sy, "%s" FIT_DROPPED_FMT, sy.n ? "\n\n" : "", g_req_fit_dropped);
    if (sy.n)
    {
        sb_puts(s, "{\"role\":\"system\",\"content\":");
        sb_json(s, sbs(&sy));
        sb_putc(s, '}');
        first = 0;
    }
    free(sy.p);
    {
        int j = i0; /* the kept part may start with an assistant turn (cut inside a tool loop); templates that
                       require user/assistant alternation need a user turn first */
        while (j < n && mode[j] == 3)
            j++;
        if (i0 || j > i0)
        {
            while (j < n && c->n[p[j]].role == ROLE_ASSIST && !c->n[p[j]].content[0] && !(c->n[p[j]].tcalls && *c->n[p[j]].tcalls))
                j++;
            if (j < n && c->n[p[j]].role != ROLE_USER)
            {
                if (!first)
                    sb_putc(s, ',');
                first = 0;
                sb_puts(s, "{\"role\":\"user\",\"content\":\"" SYS_CONTINUE "\"}");
            }
        }
    }
    const char *rprev = NULL, *rold = NULL; /* root folder of the previous user message that had one / before this one */
    int seen_tool = 0;
    for (int i = i0; i < n; i++)
    {
        Node *m = &c->n[p[i]];
        int tc = 0, rchg = 0;
        /* root folder switch: this user message was sent with another root than the previous one that had one, after
           tool results. Tracked over dropped turns too, so fitting never moves the note. */
        if (m->role == ROLE_TOOL)
            seen_tool = 1;
        else if (m->role == ROLE_USER && m->root)
        {
            rchg = seen_tool && rprev && strcmp(rprev, m->root) != 0;
            rold = rprev;
            rprev = m->root;
        }
        if (mode[i] == 3)
            continue;
        if (m->role == ROLE_TOOL)
        { /* only valid directly after an assistant tool_calls message */
            if (tools_left <= 0)
                continue;
            tools_left--;
            if (!first)
                sb_putc(s, ',');
            first = 0;
            sb_puts(s, "{\"role\":\"tool\",\"tool_call_id\":");
            sb_json(s, m->tcid ? m->tcid : "");
            sb_puts(s, ",\"content\":");
            if (m->elided || mode[i] == 1)
            {
                SB t = {0};
                tool_stub(&t, c, p, i);
                sb_json(s, sbs(&t));
                free(t.p);
            }
            else if (mode[i] == 2)
            {
                SB t = {0};
                if (m->tname && !strcmp(m->tname, "run_command"))
                    tx_clip_cmd(&t, m->content, cap[i]); /* same rule as when the result was first capped */
                else
                    put_clipped(&t, m->content, cap[i]);
                sb_json(s, sbs(&t));
                free(t.p);
            }
            else
                sb_json(s, m->content);
            sb_putc(s, '}');
            if (!m->elided && mode[i] != 1)
                for (int k = 0; k < m->na && nimg < 16; k++)
                    if (m->att[k].kind == ATT_IMAGE)
                        imgs[nimg++] = &m->att[k];
            if (tools_left == 0 && nimg)
            { /* tool messages carry text only: images from tools (screenshots) follow as a user message */
                sb_puts(s, ",{\"role\":\"user\",\"content\":[{\"type\":\"text\",\"text\":\"Image returned by the tool call above:\"}");
                for (int k = 0; k < nimg; k++)
                {
                    sb_puts(s, ",{\"type\":\"image_url\",\"image_url\":{\"url\":");
                    sb_json(s, imgs[k]->data);
                    g_req_media += strlen(imgs[k]->data);
                    sb_puts(s, "}}");
                }
                sb_puts(s, "]}");
                nimg = 0;
            }
            continue;
        }
        tools_left = 0;
        if (m->role == ROLE_ASSIST && m->tcalls && *m->tcalls)
        { /* send tool_calls only when every call has a result */
            int need = tc_count(m->tcalls), have = 0;
            while (i + 1 + have < n && c->n[p[i + 1 + have]].role == ROLE_TOOL)
                have++;
            if (need > 0 && have >= need)
            {
                tc = 1;
                tools_left = need;
            }
        }
        if (m->role == ROLE_SYS) /* a summary is only valid as the first node, merged above */
            continue;
        if (m->role == ROLE_ASSIST && !m->content[0] && !tc)
            continue;
        if (!first)
            sb_putc(s, ',');
        first = 0;
        sb_printf(s, "{\"role\":\"%s\",\"content\":", role_name(m->role));
        if (tc && !m->content[0])
            sb_puts(s, "null");
        else
        {
            rem.n = 0;
            if (rchg)
                sb_printf(&rem, ROOT_CHANGED_FMT, m->root, rold);
            if (m->role == ROLE_USER && m->undone && *m->undone) /* set when the message was sent (do_send), never later */
                sb_printf(&rem, UNDONE_FMT, m->undone);
            if (m->role == ROLE_USER && m->remind && *m->remind)
                sb_printf(&rem, "\n\n<reminder>\n%s\n</reminder>", m->remind);
            put_msg_content(s, m, rem.n ? sbs(&rem) : NULL);
        }
        if (keep_reasoning(g, m, i, lastt, thin))
        {
            sb_puts(s, ",\"reasoning_content\":");
            sb_json(s, m->reasoning);
        }
        if (tc)
        {
            sb_puts(s, ",\"tool_calls\":");
            sb_puts(s, m->tcalls);
        }
        sb_putc(s, '}');
    }
    if (g_req_tail_user)
    { /* build_summary_request: one more user message after the chat */
        if (!first)
            sb_putc(s, ',');
        sb_puts(s, "{\"role\":\"user\",\"content\":");
        sb_json(s, g_req_tail_user);
        sb_putc(s, '}');
    }
    free(p);
    free(mode);
    free(cap);
    free(rem.p);
    sb_putc(s, ']');
    g_req_chars = s->n - start + tools_chars - (g_req_media < s->n - start ? g_req_media : 0);
}
/* POST /apply-template body: renders the server's Jinja chat template without inference */
/* /apply-template body for the Template button: messages AND tools exactly as the next request sends them (it used
   to leave the tools out: a smaller request, so fitting released its stubs and clips). Nothing lasting changes:
   fitting's remembered decisions (Node.fitm / fitcap, Conv.fit_thin) and the request counters are put back, so the
   next real request is fitted as if the button had not been pressed and the server's cached prefix still matches. */
/* what building a request changes in the chat and the request counters: the fitting plan (Node.fitm / fitcap,
   Conv.fit_thin), the counters g_req_fit_* / g_req_chars / g_req_media, and a reminder stamped on the latest user
   message. A request that is not the next real one (the Template preview, the in-chat summary) puts them back:
   otherwise the next real request starts from a plan made for another prompt and an older message keeps a reminder
   it was never sent with (or a root folder: Node.root) - both change the prompt the server has cached. */
typedef struct
{
    int thin, fe, fc, fd, dirty, cnt;
    size_t rc, rm;
    int *fm;
    size_t *fcap;
    unsigned char *norem; /* per node: bit 0 had no reminder, bit 1 no root folder (both stamped like each other) */
} ReqKeep;
static void req_keep(Conv *c, ReqKeep *k)
{
    k->thin = c->fit_thin;
    k->fe = g_req_fit_elided;
    k->fc = g_req_fit_clipped;
    k->fd = g_req_fit_dropped;
    k->rc = g_req_chars;
    k->rm = g_req_media;
    k->dirty = c->dirty;
    k->cnt = c->cnt;
    k->fm = (int *)malloc(((size_t)c->cnt + 1) * sizeof(int));
    k->fcap = (size_t *)malloc(((size_t)c->cnt + 1) * sizeof(size_t));
    k->norem = (unsigned char *)malloc((size_t)c->cnt + 1);
    for (int i = 0; k->fm && k->fcap && k->norem && i < c->cnt; i++)
    {
        k->fm[i] = c->n[i].fitm;
        k->fcap[i] = c->n[i].fitcap;
        k->norem[i] = (unsigned char)((c->n[i].remind == NULL) | (c->n[i].root == NULL) << 1);
    }
}
static void req_unkeep(Conv *c, ReqKeep *k)
{
    for (int i = 0; k->fm && k->fcap && k->norem && i < k->cnt && i < c->cnt; i++)
    {
        c->n[i].fitm = k->fm[i];
        c->n[i].fitcap = k->fcap[i];
        if ((k->norem[i] & 1) && c->n[i].remind)
        {
            free(c->n[i].remind);
            c->n[i].remind = NULL;
        }
        if ((k->norem[i] & 2) && c->n[i].root)
        {
            free(c->n[i].root);
            c->n[i].root = NULL;
        }
    }
    free(k->fm);
    free(k->fcap);
    free(k->norem);
    c->fit_thin = k->thin;
    c->dirty = k->dirty;
    g_req_fit_elided = k->fe;
    g_req_fit_clipped = k->fc;
    g_req_fit_dropped = k->fd;
    g_req_chars = k->rc;
    g_req_media = k->rm;
}
static char *build_template_body(Conv *c, const Cfg *g)
{
    SB s = {0};
    char *tl = tools_schema_build();
    ReqKeep k;
    req_keep(c, &k);
    sb_putc(&s, '{');
    build_messages(&s, c, g, tl ? strlen(tl) : 0);
    if (tl)
    {
        sb_puts(&s, ",\"tools\":");
        sb_puts(&s, tl);
        free(tl);
    }
    sb_putc(&s, '}');
    req_unkeep(c, &k);
    return s.p;
}
/* model, sampling overrides, reasoning format, thinking / effort, stop strings and the custom JSON: the part of a
   chat request that is the same for the main chat and the research sub-agent. Only values SET in the client. */
static void put_gen_params(SB *s, const Cfg *g)
{
    int compat = cfg_compat(g);
    if (g->model[0])
    {
        sb_puts(s, ",\"model\":");
        sb_json(s, g->model);
    }
    for (int i = 0; i < NFIELDS; i++)
    {
        const Field *f = &FIELDS[i];
        const char *v = (const char *)g + f->off;
        char *e, nb[40];
        if (f->kind != 1 || !f->rkey || !*v || !prov_sends_param(g->provider, f->rkey))
            continue;
        double d = strtod(v, &e);
        if (e == v || !isfinite(d))
            continue;
        if (!strcmp(f->rkey, "max_tokens") && d <= 0)
            continue;
        if (!strcmp(f->rkey, "seed") && d < 0)
            continue;
        fmt_num(nb, d);
        sb_printf(s, ",\"%s\":%s", !strcmp(f->rkey, "max_tokens") ? prov_maxtok_key(g->provider) : f->rkey, nb);
    }
    if (g->rfmt[0] && cfg_key_used("rfmt", g->provider))
    {
        sb_puts(s, ",\"reasoning_format\":");
        sb_json(s, g->rfmt);
    }
    {
        int em = effort_mode(g);
        J *k = g->kwargs[0] && !compat ? json_parse_strict(g->kwargs) : NULL;
        if (!compat && (g->nothink || em == 1))
        { /* Think off (enable_thinking false) or a level the template takes, merged with the user's kwargs (which
             may not override them). chat_template_kwargs reach llama-server's Jinja template only. */
            int drop_eff = g->nothink ? g_effort_off : 1;
            sb_puts(s, ",\"chat_template_kwargs\":{\"enable_thinking\":");
            if (g->nothink)
                sb_puts(s, g_effort_off ? "false,\"reasoning_effort\":\"off\"" : "false");
            else
            { /* both, so the server fills neither from its defaults */
                sb_puts(s, "true,\"reasoning_effort\":");
                sb_json(s, g->effort);
            }
            if (k && k->t == J_OBJ)
                for (J *c = k->child; c; c = c->next)
                    if (c->key && strcmp(c->key, "enable_thinking") && !(drop_eff && !strcmp(c->key, "reasoning_effort")))
                    {
                        sb_putc(s, ',');
                        sb_json(s, c->key);
                        sb_putc(s, ':');
                        j_dump(s, c);
                    }
            sb_putc(s, '}');
        }
        else if (k && k->t == J_OBJ)
            sb_printf(s, ",\"chat_template_kwargs\":%s", g->kwargs);
        j_free(k);
        if (em == 2)
            sb_printf(s, ",\"reasoning_budget_tokens\":%d", effort_budget(g->effort));
        else if (em == 3)
        {
            sb_puts(s, ",\"reasoning_effort\":");
            sb_json(s, g->effort);
        }
    }
    if (g->stop[0])
    {
        char tmp[sizeof g->stop];
        int any = 0;
        snprintf(tmp, sizeof tmp, "%s", g->stop);
        sb_puts(s, ",\"stop\":[");
        for (char *t = tmp, *e; t; t = e)
        { /* not strtok: the research sub-agent builds its request on a tool thread */
            e = strchr(t, '|');
            if (e)
                *e++ = 0;
            if (!*t)
                continue;
            if (any)
                sb_putc(s, ',');
            sb_json(s, t);
            any = 1;
        }
        sb_putc(s, ']');
    }
    {
        const char *a = g->custom;
        while (*a == ' ' || *a == '\n')
            a++;
        size_t len = strlen(a);
        while (len && (a[len - 1] == ' ' || a[len - 1] == '\n'))
            len--;
        if (len > 2 && a[0] == '{' && a[len - 1] == '}')
        {
            sb_putc(s, ',');
            sb_add(s, a + 1, len - 2);
        }
    }
}
/* parallel_tool_calls (setting ptc, default off): llama-server passes it to the chat template and its tool-call
   parser; only sent when the template supports it (g_ptc_caps). Measured 2026-12-11 (b13145, Qwen4 35B-A3B, the
   tests/eval tasks): the model already made several calls per reply without it (47 calls in 45 requests; with it
   44 in 43, 11/11 passed both ways), so no gain shown there. Not sent to OpenAI-compatible APIs: their default is
   already several calls. The calls of one reply that are all read-only run at the same time (tools.h). */
static int ptc_on(const Cfg *g) { return g->ptc && cfg_key_used("ptc", g->provider) && g_ptc_caps; }
/* Only parameters SET in the client are sent; all others fall back to llama-server's own values. g = the settings
   that shape the prompt (messages, fitting), gp = the generation parameters (normally the same) */
static char *build_request_x(Conv *c, const Cfg *g, const Cfg *gp)
{
    SB s = {0};
    char *tl = tools_schema_build();
    int compat = cfg_compat(g); /* OpenAI-compatible API: standard fields only (config.h) */
    sb_putc(&s, '{');
    build_messages(&s, c, g, tl ? strlen(tl) : 0);
    if (compat) /* the token counts arrive in one last chunk (usage), there are no per-token timings */
        sb_puts(&s, ",\"stream\":true,\"stream_options\":{\"include_usage\":true}");
    else
        sb_puts(&s, prov_live_timings(g->provider) ? ",\"stream\":true,\"timings_per_token\":true,\"return_progress\":true"
                                                   : ",\"stream\":true,\"return_progress\":true");
    if (tl)
    {
        sb_puts(&s, ",\"tools\":");
        sb_puts(&s, tl);
        free(tl);
        if (g_req_notools) /* measured (b12436, Qwen3 27B): no tool call, prompt cache reused */
            sb_puts(&s, ",\"tool_choice\":\"none\"");
        else if (ptc_on(g))
            sb_puts(&s, ",\"parallel_tool_calls\":true");
    }
    else if (gp->logprobs && cfg_key_used("logprobs", g->provider)) /* llama-server rejects logprobs together with tools in streaming mode */
        sb_puts(&s, ",\"logprobs\":true,\"top_logprobs\":5");
    if (prov_chat_slot(g->provider, g_nslots, g->kvslot) >= 0) /* the per-chat KV cache's slot; with sub-agent slots: never theirs */
        sb_printf(&s, ",\"id_slot\":%d", prov_chat_slot(g->provider, g_nslots, g->kvslot));
    if (prov_continue_field(g->provider) && !g_req_tail_user && c->leaf >= 0 && c->n[c->leaf].role == ROLE_ASSIST &&
        c->n[c->leaf].content[0] && !(c->n[c->leaf].tcalls && *c->n[c->leaf].tcalls))
        sb_puts(&s, ",\"continue_final_message\":true"); /* the reply starts with a given text (start_gen_px prefill) */
    put_gen_params(&s, gp);
    sb_putc(&s, '}');
    if (!g_req_tail_user) /* a real request: the stubs set so far are in it (elide_pending) */
        for (int i = 0; i < c->cnt; i++)
        {
            c->n[i].elnew = 0;
            for (int a = 0; a < c->n[i].na; a++)
                c->n[i].att[a].elnew = 0;
        }
    return s.p;
}
static char *build_request(Conv *c, const Cfg *g) { return build_request_x(c, g, g); }

/* Compression summary in the chat's own context (compact.h, llama-server): the chat's request as the last one was
   sent - same system message, tools, messages, so the server's prompt cache covers all of it - followed by `instr`
   as a user message, with tool_choice none. The summarizer sees every message in full, and only the instruction
   and the summary are processed. User messages at the end of the path (just sent, not yet answered) are left out:
   the cache holds the request before them, and they stay verbatim after the summary anyway. Tier-1 stubs set
   since the last request (elide_pending) are left out the same way. Only parameters that
   do not change the prompt differ: temperature 0.2, max_tokens, the summary's reasoning budget, no logprobs. */
static char *build_summary_request(Conv *c, const Cfg *g, const char *instr, int max_tokens, int rbud)
{
    Cfg *gp = (Cfg *)malloc(sizeof *gp);
    int leaf = c->leaf;
    char *b;
    *gp = *g;
    snprintf(gp->temp, sizeof gp->temp, "0.2");
    snprintf(gp->maxtok, sizeof gp->maxtok, "%d", max_tokens);
    if (rbud > 0)
        snprintf(gp->rbud, sizeof gp->rbud, "%d", rbud);
    else
        gp->rbud[0] = 0; /* 0 = no limit, as the transcript summary (compact.h): not the main chat's budget */
    gp->logprobs = 0;
    while (c->leaf >= 0 && c->n[c->leaf].role == ROLE_USER && c->n[c->leaf].parent >= 0 && c->n[c->leaf].parent != c->root)
        c->leaf = c->n[c->leaf].parent;
    g_req_tail_user = instr;
    g_req_notools = 1;
    elide_pending(c, -1); /* stubs not sent yet: the cache holds those results in full */
    {
        ReqKeep k;
        req_keep(c, &k);
        b = build_request_x(c, g, gp);
        req_unkeep(c, &k);
    }
    elide_pending(c, 1);
    g_req_notools = 0;
    g_req_tail_user = NULL;
    c->leaf = leaf;
    free(gp);
    return b;
}

/* Request of the research sub-agent (research.h): its own messages (a JSON array), the tools it may use (NULL =
   none), tool_choice none for the final report, a pinned slot (id_slot >= 0, llama-server only). */
static char *build_sub_request(const Cfg *g, const char *msgs, const char *tools, int notools, int id_slot)
{
    SB s = {0};
    int compat = cfg_compat(g);
    sb_puts(&s, "{\"messages\":");
    sb_puts(&s, msgs);
    sb_puts(&s, compat ? ",\"stream\":true,\"stream_options\":{\"include_usage\":true}" : ",\"stream\":true");
    if (tools)
    {
        sb_puts(&s, ",\"tools\":");
        sb_puts(&s, tools);
        if (notools)
            sb_puts(&s, ",\"tool_choice\":\"none\"");
        else if (ptc_on(g))
            sb_puts(&s, ",\"parallel_tool_calls\":true");
    }
    if (id_slot >= 0 && !compat)
        sb_printf(&s, ",\"id_slot\":%d", id_slot);
    put_gen_params(&s, g);
    sb_putc(&s, '}');
    return s.p;
}

#endif /* LLAMAC_REQUEST_H */
