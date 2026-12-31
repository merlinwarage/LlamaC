/* tools_core.h - Tool-call helpers: JSON dump, streamed tool_calls accumulator, UTF-8 sanitiser (portable) */
#ifndef LLAMAC_TOOLS_CORE_H
#define LLAMAC_TOOLS_CORE_H

/* serialise a JSON DOM node back to text */
static void j_dump(SB *s, J *j)
{
    if (!j)
    {
        sb_puts(s, "null");
        return;
    }
    switch (j->t)
    {
    case J_NULL:
        sb_puts(s, "null");
        break;
    case J_BOOL:
        sb_puts(s, j->num != 0 ? "true" : "false");
        break;
    case J_NUM:
    {
        char b[40];
        fmt_num(b, j->num);
        sb_puts(s, b);
        break;
    }
    case J_STR:
        sb_json(s, j->str ? j->str : "");
        break;
    case J_ARR:
        sb_putc(s, '[');
        for (J *c = j->child; c; c = c->next)
        {
            if (c != j->child)
                sb_putc(s, ',');
            j_dump(s, c);
        }
        sb_putc(s, ']');
        break;
    case J_OBJ:
        sb_putc(s, '{');
        for (J *c = j->child; c; c = c->next)
        {
            if (c != j->child)
                sb_putc(s, ',');
            sb_json(s, c->key ? c->key : "");
            sb_putc(s, ':');
            j_dump(s, c);
        }
        sb_putc(s, '}');
        break;
    }
}

/* replace invalid UTF-8 bytes with '?' (llama-server rejects invalid UTF-8 in JSON bodies) */
static void utf8_sanitize(char *s)
{
    unsigned char *p = (unsigned char *)s;
    while (*p)
    {
        int n = *p < 0x80 ? 1 : (*p >= 0xC2 && *p <= 0xDF) ? 2
                            : (*p >= 0xE0 && *p <= 0xEF)   ? 3
                            : (*p >= 0xF0 && *p <= 0xF4)   ? 4
                                                           : 0;
        int ok = n > 0;
        for (int i = 1; ok && i < n; i++)
            if ((p[i] & 0xC0) != 0x80)
                ok = 0;
        if (ok && n == 3)
        {
            if (p[0] == 0xE0 && p[1] < 0xA0)
                ok = 0;
            if (p[0] == 0xED && p[1] >= 0xA0)
                ok = 0;
        }
        if (ok && n == 4)
        {
            if (p[0] == 0xF0 && p[1] < 0x90)
                ok = 0;
            if (p[0] == 0xF4 && p[1] >= 0x90)
                ok = 0;
        }
        if (ok)
            p += n;
        else
            *p++ = '?';
    }
}

/* accumulates delta.tool_calls fragments of one streamed response. g_tcs serves the worker thread (tc_*); the research
   sub-agent (research.h) keeps its own TcSet on its tool thread (tcs_*). */
#define MAXTC 16
typedef struct
{
    char id[80];
    char name[128];
    SB args;
    int used;
} TcAcc;
typedef struct
{
    TcAcc a[MAXTC];
    int n;
} TcSet;
static TcSet g_tcs;
static void tcs_reset(TcSet *t)
{
    for (int i = 0; i < MAXTC; i++)
        free(t->a[i].args.p);
    memset(t, 0, sizeof *t);
}
static void tcs_delta(TcSet *t, J *arr)
{
    for (J *e = arr ? arr->child : NULL; e; e = e->next)
    {
        J *ix = j_get(e, "index");
        const char *id = j_str(j_get(e, "id"));
        int idx = ix ? (int)ix->num : -1;
        if (idx < 0)
            idx = (id && *id) ? t->n : (t->n ? t->n - 1 : 0);
        if (idx < 0 || idx >= MAXTC)
            continue;
        TcAcc *a = &t->a[idx];
        a->used = 1;
        if (idx + 1 > t->n)
            t->n = idx + 1;
        if (id && *id && !a->id[0])
        {
            strncpy(a->id, id, sizeof a->id - 1);
        }
        J *fn = j_get(e, "function");
        const char *nm = j_str(j_get(fn, "name"));
        if (nm && *nm && !a->name[0])
            strncpy(a->name, nm, sizeof a->name - 1);
        J *ar = j_get(fn, "arguments");
        if (ar && ar->t == J_STR && ar->str)
            sb_puts(&a->args, ar->str);
        else if (ar && ar->t == J_OBJ)
        {
            a->args.n = 0;
            j_dump(&a->args, ar);
        }
    }
}
/* final OpenAI-style tool_calls array as JSON text, or NULL when the model made no call */
static char *tcs_build(TcSet *t)
{
    SB s = {0};
    int n = 0;
    sb_putc(&s, '[');
    for (int i = 0; i < t->n; i++)
    {
        TcAcc *a = &t->a[i];
        char gen[40];
        if (!a->used || !a->name[0])
            continue;
        if (n++)
            sb_putc(&s, ',');
        if (!a->id[0])
        {
            mkid(gen);
            snprintf(a->id, sizeof a->id, "call_%s", gen);
        }
        sb_puts(&s, "{\"id\":");
        sb_json(&s, a->id);
        sb_puts(&s, ",\"type\":\"function\",\"function\":{\"name\":");
        sb_json(&s, a->name);
        sb_puts(&s, ",\"arguments\":");
        sb_json(&s, a->args.n ? sbs(&a->args) : "{}");
        sb_puts(&s, "}}");
    }
    sb_putc(&s, ']');
    if (!n)
    {
        free(s.p);
        return NULL;
    }
    return s.p;
}
static void tc_reset(void) { tcs_reset(&g_tcs); }
static void tc_delta(J *arr) { tcs_delta(&g_tcs, arr); }
static char *tc_build(void) { return tcs_build(&g_tcs); }
static int tc_count(const char *json)
{
    J *a = json_parse(json);
    int n = 0;
    if (a && a->t == J_ARR)
        for (J *c = a->child; c; c = c->next)
            n++;
    j_free(a);
    return n;
}

/* ---------- SKILL.md front matter (Agent Skills format) ----------
   A "---" line, "key: value" lines, a "---" line, then the body. Only name and description are read. A value may be
   plain, "double" or 'single' quoted, a > or | block, or go on over more-indented lines (all joined with spaces).
   Returns the offset of the body; 0 without front matter (name and desc are then empty). */
static int fm_fence(const char *p, const char *e)
{
    while (e > p && (e[-1] == '\r' || e[-1] == ' ' || e[-1] == '\t'))
        e--;
    return e - p == 3 && !strncmp(p, "---", 3);
}
/* appends one line's piece of a value; q: the open quote character (0 = plain), cleared when the quote closes */
static void fm_piece(SB *v, const char *p, const char *e, char *q)
{
    while (p < e && (*p == ' ' || *p == '\t'))
        p++;
    while (e > p && (e[-1] == '\r' || e[-1] == ' ' || e[-1] == '\t'))
        e--;
    if (p == e)
        return;
    if (v->n && v->p[v->n - 1] != ' ')
        sb_putc(v, ' ');
    if (!*q)
    {
        sb_add(v, p, (size_t)(e - p));
        return;
    }
    for (; p < e; p++)
    {
        if (*p == *q)
        {
            if (*q == '\'' && p + 1 < e && p[1] == '\'')
            { /* '' is a quote inside single quotes */
                sb_putc(v, '\'');
                p++;
                continue;
            }
            *q = 0;
            return; /* anything after the closing quote is not part of the value */
        }
        if (*q == '"' && *p == '\\' && p + 1 < e)
        {
            char c = *++p;
            sb_putc(v, c == 'n' || c == 't' ? ' ' : c);
            continue;
        }
        sb_putc(v, *p);
    }
}
static void fm_out(SB *v, char *out, size_t cap)
{
    size_t n = v->n;
    while (n && v->p[n - 1] == ' ')
        n--;
    if (n >= cap)
    {
        n = cap - 1;
        while (n && ((unsigned char)v->p[n] & 0xC0) == 0x80)
            n--;
    }
    if (n)
        memcpy(out, v->p, n);
    out[n] = 0;
    free(v->p);
}
static size_t skill_frontmatter(const char *s, char *name, size_t ncap, char *desc, size_t dcap)
{
    const char *p = s, *e, *body = NULL;
    SB v[2] = {{0}, {0}}; /* name, description */
    char q[2] = {0, 0};
    int cur = -1;
    name[0] = desc[0] = 0;
    if (!strncmp(p, "\xEF\xBB\xBF", 3))
        p += 3;
    e = strchr(p, '\n');
    if (!e || !fm_fence(p, e))
        return 0;
    p = e + 1;
    while (*p)
    {
        e = strchr(p, '\n');
        if (!e)
            e = p + strlen(p);
        if (fm_fence(p, e))
        {
            body = *e ? e + 1 : e;
            break;
        }
        if (*p == ' ' || *p == '\t')
        { /* continuation of the last key's value */
            if (cur >= 0)
                fm_piece(&v[cur], p, e, &q[cur]);
        }
        else if (*p != '#' && *p != '\r' && p != e)
        {
            const char *c = (const char *)memchr(p, ':', (size_t)(e - p)), *k = p, *ke = c;
            cur = -1;
            if (c)
            {
                while (ke > k && (ke[-1] == ' ' || ke[-1] == '\t'))
                    ke--;
                if (ke - k == 4 && !strncmp(k, "name", 4))
                    cur = 0;
                else if (ke - k == 11 && !strncmp(k, "description", 11))
                    cur = 1;
            }
            if (cur >= 0)
            {
                const char *a = c + 1, *ae = e;
                while (a < ae && (*a == ' ' || *a == '\t'))
                    a++;
                while (ae > a && (ae[-1] == '\r' || ae[-1] == ' ' || ae[-1] == '\t'))
                    ae--;
                v[cur].n = 0; /* a repeated key: the last one counts */
                q[cur] = 0;
                if (a < ae && (*a == '>' || *a == '|') && ae - a <= 3)
                    ; /* block scalar: the indented lines below are the value */
                else if (a < ae && (*a == '"' || *a == '\''))
                {
                    q[cur] = *a;
                    fm_piece(&v[cur], a + 1, ae, &q[cur]);
                }
                else
                    fm_piece(&v[cur], a, ae, &q[cur]);
            }
        }
        p = *e ? e + 1 : e;
    }
    if (!body)
    { /* no closing fence: not front matter */
        free(v[0].p);
        free(v[1].p);
        return 0;
    }
    fm_out(&v[0], name, ncap);
    fm_out(&v[1], desc, dcap);
    return (size_t)(body - s);
}

/* ---------- tool calls: what went wrong, narrow repairs, recovering calls written as text ----------
   A small model that gets "invalid arguments" or "unknown tool" without saying why tends to send the same call
   again. These helpers let tools.h answer with the place and the reason, repair only what has one meaning, and
   point to the tool that was probably meant. */

/* JSON check that follows json.h's parser (raw control characters inside strings are accepted there too).
   tc_json_err returns the byte offset of the first problem and a reason, or -1 when s is one valid JSON value. */
typedef struct
{
    const char *s, *p, *why;
} TcJs;
static void tcj_ws(TcJs *c)
{
    while (*c->p == ' ' || *c->p == '\t' || *c->p == '\n' || *c->p == '\r')
        c->p++;
}
static int tcj_str(TcJs *c)
{
    c->p++;
    while (*c->p && *c->p != '"')
    {
        if (*c->p == '\\')
        {
            const char *e = c->p + 1;
            if (!*e)
            {
                c->p = e;
                break;
            }
            if (strchr("nrtbf/\\\"", *e))
                c->p += 2;
            else if (*e == 'u')
            {
                for (int i = 1; i <= 4; i++)
                    if (!isxdigit((unsigned char)e[i]))
                    {
                        c->why = "invalid \\u escape (it needs 4 hex digits)";
                        return 0;
                    }
                c->p += 6;
            }
            else
            {
                c->why = "invalid escape: a backslash inside a string must be written as \\\\";
                return 0;
            }
        }
        else
            c->p++;
    }
    if (!*c->p)
    {
        c->why = "the text ends inside a string (the call was probably cut off)";
        return 0;
    }
    c->p++;
    return 1;
}
/* the text strtod took is a JSON-style number: starts with '-' or a digit, only digits, sign, point and exponent.
   strtod also reads "NaN", "Infinity" and hex "0x1F", which no JSON parser here accepts. */
static int tc_numtext(const char *b, const char *e)
{
    if (e <= b || !(*b == '-' || (*b >= '0' && *b <= '9')))
        return 0;
    for (const char *q = b; q < e; q++)
        if (!((*q >= '0' && *q <= '9') || *q == '-' || *q == '+' || *q == '.' || *q == 'e' || *q == 'E'))
            return 0;
    return 1;
}
static int tcj_val(TcJs *c, int depth)
{
    tcj_ws(c);
    if (depth > 64)
    {
        c->why = "nested too deeply";
        return 0;
    }
    if (!*c->p)
    {
        c->why = "the text ends where a value should follow (the call was probably cut off)";
        return 0;
    }
    if (*c->p == '{' || *c->p == '[')
    {
        int obj = *c->p == '{';
        char close = obj ? '}' : ']';
        c->p++;
        tcj_ws(c);
        if (*c->p == close)
        {
            c->p++;
            return 1;
        }
        for (;;)
        {
            int str;
            tcj_ws(c);
            if (*c->p == close)
            {
                c->why = obj ? "a comma before '}' (trailing comma)" : "a comma before ']' (trailing comma)";
                return 0;
            }
            if (obj)
            {
                if (*c->p == '\'')
                {
                    c->why = "a key in single quotes: JSON needs double quotes";
                    return 0;
                }
                if (*c->p != '"')
                {
                    c->why = *c->p ? "expected a key in double quotes" : "the text ends inside an object (missing '}': the call was probably cut off)";
                    return 0;
                }
                if (!tcj_str(c))
                    return 0;
                tcj_ws(c);
                if (*c->p != ':')
                {
                    c->why = "expected ':' after the key";
                    return 0;
                }
                c->p++;
                tcj_ws(c);
            }
            str = *c->p == '"';
            if (!tcj_val(c, depth + 1))
                return 0;
            tcj_ws(c);
            if (*c->p == ',')
            {
                c->p++;
                continue;
            }
            if (*c->p == close)
            {
                c->p++;
                return 1;
            }
            if (!*c->p)
                c->why = obj ? "the text ends inside an object (missing '}': the call was probably cut off)"
                             : "the text ends inside a list (missing ']': the call was probably cut off)";
            else if (str)
                c->why = "expected ',' or a closing bracket after a string - probably a double quote inside the string that is not escaped (write \\\")";
            else
                c->why = obj ? "expected ',' or '}'" : "expected ',' or ']'";
            return 0;
        }
    }
    if (*c->p == '"')
        return tcj_str(c);
    if (*c->p == '\'')
    {
        c->why = "a string in single quotes: JSON needs double quotes";
        return 0;
    }
    if (!strncmp(c->p, "true", 4) || !strncmp(c->p, "null", 4))
    {
        c->p += 4;
        return 1;
    }
    if (!strncmp(c->p, "false", 5))
    {
        c->p += 5;
        return 1;
    }
    if (!strncmp(c->p, "True", 4) || !strncmp(c->p, "False", 5) || !strncmp(c->p, "None", 4))
    {
        c->why = "True / False / None are Python: JSON writes true / false / null";
        return 0;
    }
    {
        char *e;
        (void)strtod(c->p, &e);
        if (e == c->p || !tc_numtext(c->p, e))
        {
            c->why = "not a JSON value (expected a string in double quotes, a number, true, false, null, an object or a list)";
            return 0;
        }
        c->p = e;
        return 1;
    }
}
static long tc_json_err(const char *s, const char **why)
{
    TcJs c;
    c.s = c.p = s;
    c.why = NULL;
    if (tcj_val(&c, 0))
    {
        tcj_ws(&c);
        if (!*c.p)
            return -1;
        c.why = "extra text after the end of the JSON value";
    }
    *why = c.why ? c.why : "invalid JSON";
    return (long)(c.p - s);
}

/* Repairs that have only one meaning: a backslash before a character that is no JSON escape ("\d" in a regex ->
   "\\d"), a comma right before '}' or ']', Python's True / False / None outside strings. Not repaired: cut-off
   text, unescaped quotes, single quotes (what was meant is not certain). Returns the repaired text (malloc'd) or
   NULL when nothing was changed. */
static char *tc_args_fix(const char *s)
{
    SB o = {0};
    int q = 0, changed = 0;
    for (const char *p = s; *p; p++)
    {
        if (q)
        {
            if (*p == '\\')
            {
                const char *e = p + 1;
                int ok = *e && strchr("nrtbf/\\\"", *e);
                if (*e == 'u')
                {
                    ok = 1;
                    for (int i = 1; i <= 4; i++)
                        if (!isxdigit((unsigned char)e[i]))
                        {
                            ok = 0;
                            break; /* stop at the first non-hex character: it may be the terminating NUL */
                        }
                }
                if (ok)
                {
                    sb_putc(&o, *p);
                    sb_putc(&o, *++p);
                }
                else if (*e)
                {
                    sb_puts(&o, "\\\\");
                    changed = 1;
                }
                else
                    sb_putc(&o, *p);
                continue;
            }
            if (*p == '"')
                q = 0;
            sb_putc(&o, *p);
            continue;
        }
        if (*p == '"')
            q = 1;
        else if (*p == ',')
        {
            const char *e = p + 1;
            while (*e == ' ' || *e == '\t' || *e == '\n' || *e == '\r')
                e++;
            if (*e == '}' || *e == ']')
            {
                changed = 1;
                continue;
            }
        }
        else if ((p == s || (!isalnum((unsigned char)p[-1]) && p[-1] != '_')) && (!strncmp(p, "True", 4) || !strncmp(p, "None", 4) || !strncmp(p, "False", 5)))
        {
            int L = *p == 'F' ? 5 : 4;
            if (!isalnum((unsigned char)p[L]) && p[L] != '_')
            {
                sb_puts(&o, *p == 'T' ? "true" : *p == 'F' ? "false" : "null");
                p += L - 1;
                changed = 1;
                continue;
            }
        }
        sb_putc(&o, *p);
    }
    if (!changed)
    {
        free(o.p);
        return NULL;
    }
    return o.p ? o.p : xstrdup("");
}
/* A reply cut at Max tokens (finish_reason "length"): only calls whose arguments are complete JSON stay. A cut call
   must never run: its file content or command is missing its end, and a "bad arguments" answer makes the model
   repeat the same oversized call until the round limit. A call with no arguments at all was cut right after its
   name. Returns how many calls were removed. */
static int tcs_drop_cut(TcSet *t)
{
    int dropped = 0;
    for (int i = 0; i < t->n; i++)
    {
        TcAcc *a = &t->a[i];
        J *j = NULL;
        if (!a->used || !a->name[0])
            continue;
        if (a->args.n)
        {
            char *fx;
            j = json_parse_strict(sbs(&a->args));
            if (!j && (fx = tc_args_fix(sbs(&a->args))) != NULL)
            {
                j = json_parse_strict(fx);
                free(fx);
            }
        }
        if (j)
        {
            j_free(j);
            continue;
        }
        a->used = 0;
        dropped++;
    }
    return dropped;
}

/* "Read-File", "functions.read_file", "default_api:read_file", " `read_file` " -> "read_file" */
static void tc_norm_name(const char *in, char *out, size_t cap)
{
    const char *b = in, *e, *d;
    size_t n = 0;
    while (*b == ' ' || *b == '"' || *b == '\'' || *b == '`')
        b++;
    e = b + strlen(b);
    while (e > b && (e[-1] == ' ' || e[-1] == '"' || e[-1] == '\'' || e[-1] == '`'))
        e--;
    for (d = e; d > b; d--)
        if (d[-1] == '.' || d[-1] == ':' || d[-1] == '/')
            break;
    if (d < e)
        b = d;
    for (; b < e && n + 1 < cap; b++)
        out[n++] = *b == '-' || *b == ' ' ? '_' : (char)tolower((unsigned char)*b);
    out[n] = 0;
}
/* the llamac tool other agents' names for it usually mean (normalized name in), or NULL. Their arguments differ, so
   the call is never run under the other name: the error names the tool instead. */
static const char *tc_alias(const char *n)
{
    static const char *const A[] = {
        "bash", "run_command", "shell", "run_command", "sh", "run_command", "cmd", "run_command", "exec", "run_command",
        "execute", "run_command", "execute_command", "run_command", "run", "run_command", "terminal", "run_command",
        "run_shell_command", "run_command", "run_terminal_cmd", "run_command", "powershell", "run_command",
        "str_replace", "edit_file", "str_replace_editor", "edit_file", "str_replace_based_edit_tool", "edit_file",
        "replace", "edit_file", "replace_in_file", "edit_file", "edit", "edit_file", "apply_patch", "edit_file",
        "patch", "edit_file", "search_replace", "edit_file", "multiedit", "multi_edit",
        "read", "read_file", "cat", "read_file", "view", "read_file", "open", "read_file", "open_file", "read_file",
        "view_file", "read_file", "get_file", "read_file", "read_text_file", "read_file", "file_read", "read_file",
        "write", "write_file", "create", "write_file", "create_file", "write_file", "write_to_file", "write_file",
        "save_file", "write_file", "file_write", "write_file",
        "ls", "list_directory", "list", "list_directory", "list_dir", "list_directory", "list_files", "list_directory",
        "dir", "list_directory", "directory_tree", "list_directory", "tree", "list_directory",
        "search", "grep", "grep_search", "grep", "ripgrep", "grep", "rg", "grep", "search_code", "grep", "codebase_search", "grep",
        "find", "glob", "find_files", "glob", "file_search", "glob", "find_file", "glob",
        "mkdir", "create_directory", "make_directory", "create_directory", "create_dir", "create_directory",
        "rm", "delete_file", "delete", "delete_file", "remove", "delete_file", "remove_file", "delete_file",
        "mv", "move_path", "move", "move_path", "rename", "move_path", "rename_file", "move_path", "move_file", "move_path",
        "todo_write", "update_plan", "todowrite", "update_plan", "plan", "update_plan", "write_todos", "update_plan", "todo", "update_plan",
        "ask", "ask_user", "ask_followup_question", "ask_user", "ask_question", "ask_user",
        "date", "get_datetime", "time", "get_datetime", "now", "get_datetime", "current_time", "get_datetime", "get_time", "get_datetime",
        "task", "agent", "research", "agent", "dispatch_agent", "agent", "subagent", "agent", "sub_agent", "agent", "delegate", "agent",
        NULL};
    for (int i = 0; A[i]; i += 2)
        if (!strcmp(A[i], n))
            return A[i + 1];
    return NULL;
}
/* edit distance, stops counting above lim (returns lim + 1) */
static int tc_lev(const char *a, const char *b, int lim)
{
    int la = (int)strlen(a), lb = (int)strlen(b), *r, best;
    if (la - lb > lim || lb - la > lim || la > 200 || lb > 200)
        return lim + 1;
    r = (int *)malloc(sizeof(int) * (size_t)(lb + 1));
    for (int j = 0; j <= lb; j++)
        r[j] = j;
    for (int i = 1; i <= la; i++)
    {
        int diag = r[0], rowmin;
        r[0] = rowmin = i;
        for (int j = 1; j <= lb; j++)
        {
            int up = r[j], v = diag + (a[i - 1] != b[j - 1]);
            if (up + 1 < v)
                v = up + 1;
            if (r[j - 1] + 1 < v)
                v = r[j - 1] + 1;
            r[j] = v;
            diag = up;
            if (v < rowmin)
                rowmin = v;
        }
        if (rowmin > lim)
        {
            free(r);
            return lim + 1;
        }
    }
    best = r[lb];
    free(r);
    return best;
}
/* index of the name in names[] the model probably meant by `name` (unknown), or -1: a known other name for it
   (tc_alias), then the nearest by edit distance (at most 2, or a quarter of the length), then a name that contains
   it as a whole word part ("directory" -> "list_directory") */
static int tc_suggest(const char *name, const char *const *names, int n)
{
    char nn[128], tn[128];
    const char *al;
    int best = -1, bd = 1000, lim;
    tc_norm_name(name, nn, sizeof nn);
    if (!nn[0])
        return -1;
    al = tc_alias(nn);
    for (int i = 0; al && i < n; i++)
        if (!strcmp(names[i], al))
            return i;
    lim = (int)strlen(nn) / 4;
    if (lim < 2)
        lim = 2;
    for (int i = 0; i < n; i++)
    {
        int d;
        tc_norm_name(names[i], tn, sizeof tn);
        d = tc_lev(nn, tn, lim);
        if (d <= lim && d < bd)
        {
            bd = d;
            best = i;
        }
    }
    if (best >= 0 || strlen(nn) < 3)
        return best;
    for (int i = 0; i < n; i++)
    {
        const char *f;
        tc_norm_name(names[i], tn, sizeof tn);
        f = strstr(tn, nn);
        if (f && (f == tn || f[-1] == '_') && (!f[strlen(nn)] || f[strlen(nn)] == '_'))
            return i;
    }
    return -1;
}

/* Tool calls the server left in the reply text (its parser did not recognise them), at the END of the reply:
     <tool_call>{"name": "read_file", "arguments": {...}}</tool_call>                         (Hermes / Qwen 2.5 style)
     <tool_call><function=read_file><parameter=path>a.c</parameter></function></tool_call>    (Qwen 3 / Qwen 4 style)
   one or more, with only blanks after them; the closing </tool_call> may be missing at the very end (a stop string).
   Not inside a code block (an example the model shows). Returns the number of calls and puts an OpenAI tool_calls
   array (arguments as JSON text; ids idpfx + 1, 2, ...) in *calls and the length of the text before them in *keep; 0 when there are none.
   The caller checks the tool names. */
static const char *tcx_ws(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')
        p++;
    return p;
}
/* a <parameter=...> value: one line break after the tag and one before the closing tag belong to the format */
static void tcx_param(SB *o, const char *v, size_t n)
{
    char *t;
    J *j;
    if (n && v[0] == '\n')
        v++, n--;
    else if (n > 1 && v[0] == '\r' && v[1] == '\n')
        v += 2, n -= 2;
    if (n && v[n - 1] == '\n')
        n--;
    if (n && v[n - 1] == '\r')
        n--;
    t = xstrndup(v, n);
    j = n && n <= 40 && !memchr(v, '\n', n) ? json_parse_strict(t) : NULL;
    if (j && (j->t == J_NUM || j->t == J_BOOL || j->t == J_NULL))
        sb_puts(o, t); /* a number, true / false or null: what the schema most likely asks for */
    else if (n && (v[0] == '{' || v[0] == '[') && (j = (j ? j : json_parse_strict(t))) != NULL && (j->t == J_OBJ || j->t == J_ARR))
        sb_puts(o, t);
    else
        sb_json(o, t);
    j_free(j);
    free(t);
}
/* one block starting at p ("<tool_call>"): name and arguments JSON into o / nm; returns the end, or NULL */
static const char *tcx_block(const char *p, SB *args, char *nm, size_t nmcap)
{
    const char *b = tcx_ws(p + 11), *end = strstr(b, "</tool_call>"), *stop = end ? end : b + strlen(b);
    if (!strncmp(b, "<function=", 10))
    {
        const char *ne = strchr(b + 10, '>'), *q, *fe;
        size_t L;
        int any = 0;
        if (!ne || ne > stop)
            return NULL;
        L = (size_t)(ne - (b + 10));
        if (!L || L >= nmcap)
            return NULL;
        memcpy(nm, b + 10, L);
        nm[L] = 0;
        fe = strstr(ne, "</function>");
        if (!fe || fe > stop)
            return NULL;
        sb_putc(args, '{');
        for (q = ne + 1;;)
        {
            const char *pn, *pe, *ve;
            q = tcx_ws(q);
            if (q >= fe)
                break;
            if (strncmp(q, "<parameter=", 11))
                return NULL;
            pn = q + 11;
            pe = strchr(pn, '>');
            if (!pe || pe > fe)
                return NULL;
            ve = strstr(pe + 1, "</parameter>");
            if (!ve || ve > fe)
                return NULL;
            if (any++)
                sb_putc(args, ',');
            {
                char *k = xstrndup(pn, (size_t)(pe - pn));
                sb_json(args, k);
                free(k);
            }
            sb_putc(args, ':');
            tcx_param(args, pe + 1, (size_t)(ve - (pe + 1)));
            q = ve + 12;
        }
        sb_putc(args, '}');
        b = fe + 11;
    }
    else if (*b == '{')
    {
        const char *e = stop;
        char *t;
        J *j, *a;
        const char *n;
        while (e > b && e[-1] != '}')
            e--;
        if (e <= b)
            return NULL;
        t = xstrndup(b, (size_t)(e - b));
        j = json_parse_strict(t);
        free(t);
        n = j ? j_str(j_get(j, "name")) : NULL;
        a = j ? j_get(j, "arguments") : NULL;
        if (!a && j)
            a = j_get(j, "parameters");
        if (!n || !*n || strlen(n) >= nmcap || (a && a->t != J_OBJ && a->t != J_STR))
        {
            j_free(j);
            return NULL;
        }
        strcpy(nm, n);
        if (!a)
            sb_puts(args, "{}");
        else if (a->t == J_STR)
            sb_puts(args, a->str);
        else
            j_dump(args, a);
        j_free(j);
        b = e;
    }
    else
        return NULL;
    b = tcx_ws(b);
    if (end && b == end)
        return end + 12;
    return *b ? NULL : b; /* no closing tag: only at the very end */
}
static int tc_from_text(const char *s, const char *idpfx, char **calls, size_t *keep)
{
    const char *at = s;
    *calls = NULL;
    *keep = 0;
    while ((at = strstr(at, "<tool_call>")) != NULL)
    {
        SB out = {0};
        int n = 0, fence = 0;
        char fch = 0, ch;
        const char *p = at;
        for (const char *l = s; l < at;)
        { /* inside a code block: an example, not a call (textops.h fence rules, as the chat view renders it) */
            const char *e = strchr(l, '\n');
            size_t len = (size_t)((e && e < at ? e : at) - l);
            int k;
            if (fence)
                fence = tx_fence_close(l, len, fch, fence) ? 0 : fence;
            else if ((k = tx_fence_open(l, len, &ch)) != 0)
            {
                fence = k;
                fch = ch;
            }
            if (!e)
                break;
            l = e + 1;
        }
        if (!fence)
        {
            sb_putc(&out, '[');
            for (;;)
            {
                SB a = {0};
                char nm[128];
                const char *e = tcx_block(p, &a, nm, sizeof nm);
                if (!e)
                {
                    free(a.p);
                    n = 0;
                    break;
                }
                if (n)
                    sb_putc(&out, ',');
                n++;
                sb_printf(&out, "{\"id\":\"%s%d\",\"type\":\"function\",\"function\":{\"name\":", idpfx, n);
                sb_json(&out, nm);
                sb_puts(&out, ",\"arguments\":");
                sb_json(&out, a.p ? a.p : "{}");
                sb_puts(&out, "}}");
                free(a.p);
                p = tcx_ws(e);
                if (!*p)
                    break;
                if (strncmp(p, "<tool_call>", 11))
                {
                    n = 0;
                    break;
                }
            }
        }
        if (n)
        {
            sb_putc(&out, ']');
            *calls = out.p;
            while (at > s && (at[-1] == ' ' || at[-1] == '\n' || at[-1] == '\r' || at[-1] == '\t'))
                at--;
            *keep = (size_t)(at - s);
            return n;
        }
        free(out.p);
        at += 11;
    }
    return 0;
}

/* ---------- MCP servers loaded on demand (mcp.h mcp_lazy_refresh) ----------
   A large server's tool definitions are not sent with every request; the model gets a short catalog (server and
   tool names) and two tools: mcp_tools (the definitions it needs) and mcp_call (runs one). That saves context and,
   with many tools, wrong tool choices; it costs one extra model turn when the server is first used in a chat. */
/* ---------- imported MCP schemas: drop what only costs tokens ----------
   "$schema" (a URL zod-based servers put on every tool) and "title"s that a generator derived from a name ("query"
   -> "Query", "search" -> "searchArguments"). A title that says more than its name is kept. ~9% of the Playwright
   server's definitions. Deterministic: the same server always gives the same tools array (cached prefix). */
/* a character that counts in a name: ASCII letters and digits, and every byte of a non-ASCII (UTF-8) character */
static int mcp_name_sig(unsigned char c) { return isalnum(c) || c >= 0x80; }
static int mcp_name_norm_eq(const char *title, const char *name, const char *suffix)
{ /* letters and digits only, ASCII case ignored: "Query Text" == "query_text"; name + suffix ("searchArguments").
     Non-ASCII bytes must match exactly, and something must match: "Name" is not the title of "_" */
    const char *n = name;
    int same = 0;
    for (const char *t = title;; t++)
    {
        while (*t && !mcp_name_sig((unsigned char)*t))
            t++;
        while (*n && !mcp_name_sig((unsigned char)*n))
            n++;
        if (!*n && suffix)
        {
            n = suffix;
            suffix = NULL;
            while (*n && !mcp_name_sig((unsigned char)*n))
                n++;
        }
        if (!*t || !*n)
            return same && !*t && !*n && !suffix;
        if ((unsigned char)*t >= 0x80 || (unsigned char)*n >= 0x80 ? *t != *n : tolower((unsigned char)*t) != tolower((unsigned char)*n))
            return 0;
        same++;
        n++;
    }
}
static void mcp_j_del(J *o, J *victim)
{
    for (J **pp = &o->child; *pp; pp = &(*pp)->next)
        if (*pp == victim)
        {
            *pp = victim->next;
            victim->next = NULL;
            j_free(victim);
            return;
        }
}
/* sc: a schema object; name: the tool (top level) or the property it describes */
static void mcp_schema_clean(J *sc, const char *name, int top)
{
    static const char *const sfx[] = {"Arguments", "Args", "Input", "Params", "Parameters", "Request"};
    J *t, *props;
    if (!sc || sc->t != J_OBJ)
        return;
    if (top && (t = j_get(sc, "$schema")) != NULL)
        mcp_j_del(sc, t);
    if (name && (t = j_get(sc, "title")) != NULL && t->t == J_STR)
    {
        int auto_title = mcp_name_norm_eq(t->str, name, NULL);
        for (int i = 0; top && !auto_title && i < (int)(sizeof sfx / sizeof *sfx); i++)
            auto_title = mcp_name_norm_eq(t->str, name, sfx[i]);
        if (auto_title)
            mcp_j_del(sc, t);
    }
    if ((props = j_get(sc, "properties")) != NULL && props->t == J_OBJ)
        for (J *p = props->child; p; p = p->next)
            mcp_schema_clean(p, p->key, 0);
    if ((t = j_get(sc, "items")) != NULL)
        mcp_schema_clean(t, NULL, 0);
    if ((t = j_get(sc, "additionalProperties")) != NULL)
        mcp_schema_clean(t, NULL, 0);
    for (int i = 0; i < 3; i++) /* the variants: a title of their own is kept (nothing to compare it with) */
        if ((t = j_get(sc, i == 0 ? "anyOf" : i == 1 ? "oneOf" : "allOf")) != NULL && t->t == J_ARR)
            for (J *e = t->child; e; e = e->next)
                mcp_schema_clean(e, NULL, 0);
    for (int i = 0; i < 2; i++) /* definitions are found by key ($ref), never by title: "Address": {"title": "Address"} */
        if ((t = j_get(sc, i ? "definitions" : "$defs")) != NULL && t->t == J_OBJ)
            for (J *p = t->child; p; p = p->next)
                mcp_schema_clean(p, p->key, 0);
}
#define MCP_LAZY_SRV_BYTES 8000 /* auto: a server whose definitions are larger is loaded on demand */
#define MCP_LAZY_MIN_BYTES 2000 /* the context budget never moves a smaller one: the catalog and the extra turn cost
                                   about what it saves */
/* bytes[i]: size of server i's tool definitions (0 = not running); force[i]: -1 auto, 0 always sent, 1 always on
   demand; budget: most bytes of MCP definitions one request may carry (0 = no limit). Sets lazy[i] = 1 for the servers
   to load on demand: always forced ones, auto ones over MCP_LAZY_SRV_BYTES, then the largest auto ones until the rest
   fits the budget. Depends on its inputs only, so the tool list stays the same from request to request (the server's
   cached prompt prefix); never decide this from the chars-per-token estimate, which changes after every reply. */
static void mcp_lazy_plan(const size_t *bytes, const int *force, int n, size_t budget, int *lazy)
{
    size_t total = 0;
    for (int i = 0; i < n; i++)
    {
        lazy[i] = bytes[i] && (force[i] == 1 || (force[i] < 0 && bytes[i] >= MCP_LAZY_SRV_BYTES));
        if (!lazy[i])
            total += bytes[i];
    }
    while (budget && total > budget)
    {
        int big = -1;
        for (int i = 0; i < n; i++)
            if (!lazy[i] && force[i] < 0 && bytes[i] >= MCP_LAZY_MIN_BYTES && (big < 0 || bytes[i] > bytes[big]))
                big = i;
        if (big < 0)
            break;
        lazy[big] = 1;
        total -= bytes[big];
    }
}
/* mcp_tools query: how many of its words (2+ characters, ASCII case ignored) occur in the tool's name or description */
static int mcp_query_score(const char *name, const char *desc, const char *q)
{
    int hits = 0;
    while (q && *q)
    {
        size_t n = 0;
        char w[64];
        while (*q && !isalnum((unsigned char)*q) && (unsigned char)*q < 0x80)
            q++;
        while (q[n] && (isalnum((unsigned char)q[n]) || (unsigned char)q[n] >= 0x80))
            n++;
        if (!n)
            break;
        if (n >= 2 && n < sizeof w)
        {
            memcpy(w, q, n);
            w[n] = 0;
            hits += tx_has_words(name, w) || tx_has_words(desc ? desc : "", w);
        }
        q += n;
    }
    return hits;
}

/* ---------- tool arguments checked against the tool's JSON schema (mcp_call) ----------
   Top-level parameters only: required ones present, types, string enums, unknown names when the schema forbids them.
   Values that are the right thing written as text are converted in place ("5" for a number, "true" for a boolean,
   "[...]" for an array): models write those often, and the meaning is certain. */
static int tcsc_is(J *v, const char *ty)
{
    if (!strcmp(ty, "string"))
        return v->t == J_STR;
    if (!strcmp(ty, "number"))
        return v->t == J_NUM;
    if (!strcmp(ty, "integer"))
        return v->t == J_NUM && v->num == (double)(long long)v->num;
    if (!strcmp(ty, "boolean"))
        return v->t == J_BOOL;
    if (!strcmp(ty, "array"))
        return v->t == J_ARR;
    if (!strcmp(ty, "object"))
        return v->t == J_OBJ;
    if (!strcmp(ty, "null"))
        return v->t == J_NULL;
    return 1; /* a type this check does not know */
}
static int tcsc_match(J *v, J *ty)
{
    if (j_str(ty))
        return tcsc_is(v, ty->str);
    if (ty && ty->t == J_ARR)
    {
        for (J *x = ty->child; x; x = x->next)
            if (j_str(x) && tcsc_is(v, x->str))
                return 1;
        return 0;
    }
    return 1;
}
/* the value converted to type ty when its text means exactly that; 1 = converted */
static int tcsc_coerce1(J *v, const char *ty)
{
    if (v->t == J_STR && v->str && (!strcmp(ty, "number") || !strcmp(ty, "integer")))
    {
        char *e;
        double d;
        const char *s = v->str;
        while (*s == ' ')
            s++;
        if (!*s)
            return 0;
        d = strtod(s, &e);
        if (!tc_numtext(s, e))
            return 0; /* "NaN", "inf", "0x10": strtod reads them, JSON has no such numbers */
        while (*e == ' ')
            e++;
        if (*e || (!strcmp(ty, "integer") && d != (double)(long long)d))
            return 0;
        free(v->str);
        v->str = NULL;
        v->t = J_NUM;
        v->num = d;
        return 1;
    }
    if (v->t == J_STR && v->str && !strcmp(ty, "boolean") && (!strcmp(v->str, "true") || !strcmp(v->str, "false")))
    {
        v->num = !strcmp(v->str, "true");
        free(v->str);
        v->str = NULL;
        v->t = J_BOOL;
        return 1;
    }
    if (v->t == J_STR && v->str && (!strcmp(ty, "array") || !strcmp(ty, "object")))
    {
        J *in = json_parse_strict(v->str);
        if (!in || in->t != (!strcmp(ty, "array") ? J_ARR : J_OBJ))
        {
            j_free(in);
            return 0;
        }
        free(v->str);
        v->str = NULL;
        v->t = in->t;
        v->child = in->child;
        in->child = NULL;
        j_free(in);
        return 1;
    }
    if (v->t == J_NUM && !strcmp(ty, "string"))
    {
        char b[40];
        fmt_num(b, v->num);
        v->str = xstrdup(b);
        v->t = J_STR;
        return 1;
    }
    return 0;
}
static int tcsc_coerce(J *v, J *ty)
{
    if (j_str(ty))
        return tcsc_coerce1(v, ty->str);
    for (J *x = ty && ty->t == J_ARR ? ty->child : NULL; x; x = x->next)
        if (j_str(x) && tcsc_coerce1(v, x->str))
            return 1;
    return 0;
}
static const char *tcsc_name(J *v)
{
    static const char *const N[] = {"null", "a boolean", "a number", "a string", "an array", "an object"};
    return N[v->t];
}
static void tcsc_types(SB *o, J *ty)
{
    if (j_str(ty))
    {
        sb_puts(o, ty->str);
        return;
    }
    for (J *x = ty && ty->t == J_ARR ? ty->child : NULL; x; x = x->next)
        if (j_str(x))
        {
            sb_puts(o, x->str);
            sb_puts(o, x->next ? " or " : "");
        }
}
/* built-in tools (tools.h tool_execute_x): "5" for a number / integer and "true" / "false" for a boolean converted in
   place, top-level parameters only, where the schema asks for exactly that. The tools read these with j_num / ->num,
   which give the default for text: {"append":"true"} overwrote the file, {"offset":"401"} read lines 1-400 again,
   {"timeout_seconds":"300"} stopped a build at 60 s. Nothing else is changed. Returns the number converted. */
static int tc_coerce_scalars(J *schema, J *args)
{
    J *props = j_get(schema, "properties");
    int n = 0;
    if (!args || args->t != J_OBJ || !props || props->t != J_OBJ)
        return 0;
    for (J *a = args->child; a; a = a->next)
    {
        J *ty = a->key && a->t == J_STR ? j_get(j_get(props, a->key), "type") : NULL;
        const char *t1 = NULL;
        if (j_str(ty))
            t1 = ty->str;
        else if (ty && ty->t == J_ARR)
            for (J *x = ty->child; x; x = x->next)
            {
                if (j_str(x) && !strcmp(x->str, "string"))
                {
                    t1 = NULL; /* text is allowed as it is */
                    break;
                }
                if (j_str(x) && (!strcmp(x->str, "number") || !strcmp(x->str, "integer") || !strcmp(x->str, "boolean")) && !t1)
                    t1 = x->str;
            }
        if (t1 && (!strcmp(t1, "number") || !strcmp(t1, "integer") || !strcmp(t1, "boolean")) && tcsc_coerce1(a, t1))
            n++;
    }
    return n;
}
/* problems found (0 = the arguments fit), one "- ..." line each in err; *fixed counts conversions */
static int tc_schema_check(J *schema, J *args, SB *err, int *fixed)
{
    J *props = j_get(schema, "properties"), *req = j_get(schema, "required"), *ap = j_get(schema, "additionalProperties");
    int bad = 0;
    if (!args || args->t != J_OBJ)
    {
        sb_puts(err, "- the arguments must be one JSON object\n");
        return 1;
    }
    for (J *r = req && req->t == J_ARR ? req->child : NULL; r; r = r->next)
        if (j_str(r) && !j_get(args, r->str))
        {
            sb_printf(err, "- the required parameter \"%s\" is missing\n", r->str);
            bad++;
        }
    for (J *a = args->child; a; a = a->next)
    {
        J *ps = a->key ? j_get(props, a->key) : NULL, *ty, *en;
        if (!ps)
        {
            if (a->key && props && props->t == J_OBJ && ap && ap->t == J_BOOL && !ap->num)
            {
                sb_printf(err, "- \"%s\" is not a parameter of this tool\n", a->key);
                bad++;
            }
            continue;
        }
        ty = j_get(ps, "type");
        if (ty && !tcsc_match(a, ty))
        {
            if (a->t != J_NULL && tcsc_coerce(a, ty))
                (*fixed)++;
            else
            {
                sb_printf(err, "- \"%s\" must be ", a->key);
                tcsc_types(err, ty);
                sb_printf(err, ", not %s\n", tcsc_name(a));
                bad++;
                continue;
            }
        }
        en = j_get(ps, "enum");
        if (en && en->t == J_ARR && a->t == J_STR)
        {
            int ok = 0;
            for (J *x = en->child; x && !ok; x = x->next)
                ok = j_str(x) && !strcmp(x->str, a->str);
            if (!ok && en->child)
            {
                sb_printf(err, "- \"%s\" must be one of: ", a->key);
                for (J *x = en->child; x; x = x->next)
                {
                    j_dump(err, x);
                    sb_puts(err, x->next ? ", " : "\n");
                }
                bad++;
            }
        }
    }
    return bad;
}

/* run_command: 1 when the command has a line break followed by more text. cmd.exe /c reads only the first line and
   drops the rest without an error, so `python -c "<newline>..."` ran nothing and printed nothing (exit 0): eval runs
   2026-12-14 lost 3-6 rounds per task probing why. Trailing line breaks and blank lines are harmless. */
static int tc_cmd_multiline(const char *cmd)
{
    const char *nl = cmd ? strpbrk(cmd, "\r\n") : NULL;
    if (!nl)
        return 0;
    for (; *nl; nl++)
        if (!isspace((unsigned char)*nl))
            return 1;
    return 0;
}
/* 1 when s starts with the word w (ASCII case ignored), followed by an end, a blank or a separator */
static int tc_word_at(const char *s, const char *w)
{
    size_t n = strlen(w);
    for (size_t i = 0; i < n; i++)
        if (tolower((unsigned char)s[i]) != w[i])
            return 0;
    return !s[n] || strchr(" \t\"'&|;()<>", s[n]) != NULL;
}
/* run_command: llamac is Windows only and runs cmd.exe, so a command written for bash / Linux is refused before it
   runs (and before the approval). cmd.exe has no rm / sed / head, ';' does not chain commands (it reaches the program
   as text: "ship TAPE 5; echo" ran "ship" with "5;"), and /tmp, $?, /dev/null mean nothing; Git for Windows puts some
   of those tools on PATH on some machines, so a run could half work. Eval 2026-12-14: 6-12 of ~65 calls per session
   were bash commands, although the tool description and the work rules both say cmd.exe. bash / sh / wsl calls are
   refused too (Linux commands). 1 with the error text in buf; 0 for a cmd.exe or PowerShell command. */
/* read_file cut to fit: the cut also took its "[showing lines a-b of T ...]" footer, so the model did not know where
   to go on. Cut at a line end and say which lines it got and the offset that continues (0 = not handled: tools.h
   tool_cap makes the plain cut) */
static int tool_cap_read(SB *o, const char *res, size_t n, size_t cap)
{
    const char *f = NULL, *q;
    int a = 0, b = 0, tot = 0, k = 0;
    size_t keep;
    for (q = res; (q = strstr(q, "\n[")) != NULL; q++)
        if (!strncmp(q, "\n[showing lines ", sizeof "\n[showing lines " - 1) || !strncmp(q, "\n[read lines ", sizeof "\n[read lines " - 1) ||
            !strncmp(q, "\n[lines ", sizeof "\n[lines " - 1))
            f = q;
    if (f && n - (size_t)(f - res) > 600)
        f = NULL; /* that text was in the file, not llamac's footer */
    if (!f)
    { /* no footer: read_file gave the whole file from line 1 (offset or limit always add one; the 100000-character
         cut adds its own note: left to the plain cut) */
        if (strstr(res, "\n[truncated at 100000 characters"))
            return 0;
        a = 1;
        for (size_t i = 0; i < n; i++)
            tot += res[i] == '\n';
        tot += n && res[n - 1] != '\n';
    }
    else if (sscanf(strchr(f, 'l') + 6, "%d-%d of %d", &a, &b, &tot) != 3 || a < 1)
        return 0;
    keep = tx_cut(res, n, cap);
    while (keep && res[keep - 1] != '\n')
        keep--;
    if (keep < cap / 2)
        return 0; /* one very long line: the plain cut below */
    for (size_t i = 0; i < keep; i++)
        k += res[i] == '\n';
    sb_add(o, res, keep);
    sb_printf(o, "[output cut to fit the free context: lines %d-%d of %d shown; continue with offset=%d and a smaller limit]",
              a, a + k - 1, tot, a + k);
    (void)b;
    return 1;
}
static int tc_cmd_bash(const char *cmd, char *buf, size_t cap)
{
    static const char *const U[] = {"rm", "sed", "head", "tail", "cat", "ls", "touch", "diff", "printf", "export", "which",
                                    "cp", "mv", "chmod", "grep", "awk", "wc", "pwd", "xargs", "source", "bash", "sh", "wsl", NULL};
    static const char *const W[] = {/* the Windows way for each word of U, same order */
                                    "del <file> / rmdir /s /q <folder>", "findstr or python -c", "findstr /n or read_file",
                                    "read_file with offset", "type", "dir", "type nul > <file>", "fc or compare_lines",
                                    "echo or write_file", "set", "where", "copy", "move", "attrib", "findstr or the grep tool",
                                    "python -c", "find /c /v \"\"", "cd", "a for loop or python", "call", "cmd.exe or PowerShell",
                                    "cmd.exe or PowerShell", "cmd.exe or PowerShell"};
    static const char *const PS[] = {"powershell", "pwsh", NULL}; /* Windows shells with their own syntax */
    int found[4], nf = 0, semi = 0, mkp = 0, fnd = 0, seg = 1;
    char q = 0;
    SB o = {0};
    if (!cmd || !cap)
        return 0;
    buf[0] = 0;
    while (*cmd == ' ' || *cmd == '\t')
        cmd++;
    for (int i = 0; PS[i]; i++)
        if (tc_word_at(cmd, PS[i]) || (!strncmp(cmd, PS[i], strlen(PS[i])) && !strncmp(cmd + strlen(PS[i]), ".exe", 4)))
            return 0;
    for (const char *s = cmd; *s; s++)
    {
        if (q)
        {
            if (*s == q)
                q = 0;
            continue;
        }
        if (seg)
        { /* the first word of a command in the line */
            while (*s == ' ' || *s == '\t' || *s == '(')
                s++;
            seg = 0;
            for (int i = 0; U[i] && nf < 4; i++)
                if (tc_word_at(s, U[i]))
                {
                    int dup = 0;
                    for (int k = 0; k < nf; k++)
                        dup |= found[k] == i;
                    if (!dup)
                        found[nf++] = i;
                }
            if (tc_word_at(s, "mkdir") && !strncmp(s + 5, " -p", 3))
                mkp = 1;
            if (tc_word_at(s, "find") && s[4] == ' ' && (s[5] == '.' || s[5] == '/' || s[5] == '-'))
                fnd = 1; /* find . -name x (Windows find searches text: find "x" file) */
            if (!*s)
                break;
        }
        if (*s == '"' || *s == '\'')
            q = *s;
        else if (*s == ';' && (!s[1] || s[1] == ' ' || s[1] == '\t' || (s > cmd && (s[-1] == ' ' || s[-1] == '\t'))))
            semi = seg = 1; /* "a; b" / "a ;b": a bash separator. "set PATH=C:\a;C:\b" or "echo a;b" (no blank) is a
                               list inside one argument, valid in cmd.exe, and must not refuse the command */
        else if (*s == '|' || (*s == '&' && s > cmd && s[-1] != '>' && s[-1] != '<'))
        {
            if (s[1] == *s)
                s++;
            seg = 1;
        }
    }
    for (int k = 0; k < nf; k++)
        sb_printf(&o, "; %s -> %s", U[found[k]], W[found[k]]);
    if (mkp)
        sb_puts(&o, "; mkdir -p -> mkdir (it creates the parent folders by itself)");
    if (fnd)
        sb_puts(&o, "; find . -name -> dir /s /b <pattern>, or the glob tool");
    if (semi)
        sb_puts(&o, "; cmd1; cmd2 -> cmd1 && cmd2 (';' does not separate commands in cmd.exe)");
    {
        const char *t = cmd;
        int tmp = 0;
        while (!tmp && (t = strstr(t, "/tmp")) != NULL)
        { /* /tmp as a path start, not inside a URL or another path */
            tmp = (t == cmd || strchr(" \t\"'=(", t[-1])) && (!t[4] || strchr("/\\ \t\"'", t[4]));
            t += 4;
        }
        if (tmp)
            sb_puts(&o, "; /tmp -> a folder inside the root folder (/tmp is \\tmp on the current drive here)");
    }
    if (strstr(cmd, "$?") || strstr(cmd, "$("))
        sb_puts(&o, "; $? -> %ERRORLEVEL% ($(...) is not expanded)");
    if (strstr(cmd, "/dev/null"))
        sb_puts(&o, "; /dev/null -> nul");
    if (!o.n)
        return 0;
    snprintf(buf, cap, "Error: run_command runs Windows cmd.exe, not bash: Linux commands are refused. Nothing was run. "
                       "Replace%s. For more than one line use python -c \"...\", a script file, or powershell -NoProfile -Command \"...\"; "
                       "read_file, grep, glob and compare_lines need no command.", o.p + 1); /* o.p starts with ";" */
    free(o.p);
    return 1;
}
/* a file tool path written as a Unix absolute path ("/tmp/x.py"): it is read inside the root folder (tmp\x.py),
   which models did not expect (eval 2026-12-14: Python was then run as if the files were in /tmp). The note for
   the first such path among "path", "from" and "to" (a list too) into buf; 0 when there is none. */
static int tc_slash_note(J *a, char *buf, size_t cap)
{
    static const char *const K[] = {"path", "from", "to", NULL};
    if (!cap)
        return 0;
    buf[0] = 0;
    for (int i = 0; K[i]; i++)
    {
        J *v = j_get(a, K[i]);
        for (J *e = v && v->t == J_ARR ? v->child : v; e; e = v->t == J_ARR ? e->next : NULL)
        {
            const char *p = e->t == J_STR ? e->str : NULL;
            if (p && p[0] == '/' && p[1] && p[1] != '/')
            {
                snprintf(buf, cap, "Note: paths are relative to the root folder: \"%.200s\" is %.200s inside it, not a system folder.", p, p + 1);
                return 1;
            }
        }
    }
    return 0;
}

/* ---------- "/agent kind task": the user's own delegation (main_window.h agent_cmd_*) ----------
   The first word decides: research, review or check (any case) is the kind and the rest the task. Without one the
   task is research - unless the user has a skill called "agent" (skill_agent): "/agent ..." is then that skill, and
   the built-in command needs the kind word. 1 = the command (kind gets "research" / "review" / "check", *task points
   into text, trailing blanks included), 0 = not this command, -1 = the command without a task. */
static int agent_cmd_parse(const char *text, int skill_agent, char *kind, size_t kn, const char **task)
{
    static const char *const K[] = {"research", "review", "check", NULL};
    const char *p, *w;
    size_t wl;
    int k = -1;
    *task = NULL;
    if (kn)
        kind[0] = 0;
    if (!text || text[0] != '/')
        return 0;
    for (size_t i = 0; i < 5; i++)
        if (tolower((unsigned char)text[1 + i]) != "agent"[i])
            return 0;
    p = text + 6;
    if (*p && !isspace((unsigned char)*p))
        return 0; /* "/agents", "/agent-x": another name */
    while (isspace((unsigned char)*p))
        p++;
    for (w = p; *p && !isspace((unsigned char)*p); p++)
        ;
    wl = (size_t)(p - w);
    for (int i = 0; K[i] && k < 0; i++)
        if (wl == strlen(K[i]))
        {
            size_t j = 0;
            while (j < wl && tolower((unsigned char)w[j]) == K[i][j])
                j++;
            if (j == wl)
                k = i;
        }
    if (k < 0)
    {
        if (skill_agent)
            return 0;
        k = 0;
        p = w; /* no kind word: all of it is the task */
    }
    while (isspace((unsigned char)*p))
        p++;
    snprintf(kind, kn, "%s", K[k]);
    if (!*p)
        return -1;
    *task = p;
    return 1;
}
/* autocomplete of the kind: text is "/agent " and the caret (a byte offset) stands in or right before the second
   word. 1 = pre gets that word (letters only, maybe ""), *end the offset after it */
static int agent_cmd_kindword(const char *text, size_t caret, char *pre, size_t pn, size_t *end)
{
    size_t a = 6, b;
    if (_strnicmp(text, "/agent", 6) || !isspace((unsigned char)text[6]))
        return 0;
    while (isspace((unsigned char)text[a]))
        a++;
    for (b = a; isalpha((unsigned char)text[b]); b++)
        ;
    if ((text[b] && !isspace((unsigned char)text[b])) || caret < 7 || caret > b || b - a >= pn)
        return 0;
    memcpy(pre, text + a, b - a);
    pre[b - a] = 0;
    *end = b;
    return 1;
}
/* the tool_calls array of that one agent call */
static void agent_cmd_calls(SB *o, const char *id, const char *kind, const char *task)
{
    SB a = {0};
    sb_puts(&a, "{\"kind\":");
    sb_json(&a, kind);
    sb_puts(&a, ",\"task\":");
    sb_json(&a, task);
    sb_putc(&a, '}');
    sb_puts(o, "[{\"id\":");
    sb_json(o, id);
    sb_puts(o, ",\"type\":\"function\",\"function\":{\"name\":\"agent\",\"arguments\":");
    sb_json(o, a.p);
    sb_puts(o, "}}]");
    free(a.p);
}

/* ---------- self-check (setting critique, main_window.h crit_attach) ----------
   llamac adds one agent call of kind critique to a final answer (the draft); the tool runner runs it by its id, so
   the model's own calls can never use that kind. Then the model answers once more: a revision, or CRIT_NOCHANGE.
   When the turn changed files (crit_code), the kind is code_review: the changes are reviewed with their diffs. */
#define CRIT_ID_PFX "call_crit_"
#define CRIT_KIND "critique"
#define CRIT_KIND_CODE "code_review"
static int crit_id(const char *id) { return id && !strncmp(id, CRIT_ID_PFX, sizeof CRIT_ID_PFX - 1); }
/* an assistant's tool_calls (JSON text) hold the self-check call */
static int crit_call_in(const char *tcalls) { return tcalls && strstr(tcalls, "\"" CRIT_ID_PFX) != NULL; }
/* the answer part of a reply: after the last </think> (reasoning_format none keeps thinking in the content); ""
   while a <think> block is still open */
static const char *crit_answer(const char *s)
{
    const char *p, *e = NULL;
    if (!s)
        return "";
    for (p = s; (p = strstr(p, "</think>")) != NULL; p += 8)
        e = p + 8;
    if (e)
        s = e;
    else if (strstr(s, "<think>"))
        return "";
    while (*s == ' ' || *s == '\n' || *s == '\r' || *s == '\t')
        s++;
    return s;
}
/* 1 = a reply that thought but wrote no answer (reasoning field or a <think> block in the text, nothing after it).
   The caller checks the rest: no tool calls, not cut, no error, no Stop (main_window.h msg_done status line) */
static int reply_think_only(const char *content, const char *reasoning)
{
    return ((reasoning && *reasoning) || (content && strstr(content, "<think>"))) && !*crit_answer(content);
}
/* the reply after a self-check kept the draft: it starts with CRIT_NOCHANGE (case, emphasis, final period aside) */
static int crit_nochange(const char *s)
{
    const char *m = CRIT_NOCHANGE;
    s = crit_answer(s);
    while (*s == '*' || *s == '_' || *s == '"' || *s == '`')
        s++;
    for (size_t i = 0; m[i] && m[i] != '.'; i++)
        if (tolower((unsigned char)s[i]) != tolower((unsigned char)m[i]))
            return 0;
    return 1;
}
/* the first non-empty line after the LAST `head` line in s, with markdown marks and blanks in front skipped; NULL
   = no such heading */
static const char *crit_after(const char *s, const char *head)
{
    const char *p = NULL, *q;
    for (q = s; q && (q = strstr(q, head)) != NULL; q += strlen(head))
        p = q + strlen(head);
    if (!p)
        return NULL;
    while (*p && strchr(" \t\r\n*_-#>`:", *p))
        p++;
    return p;
}
/* the critic's report says the answer is right: "## Verdict" OK and "## Problems" none (or no such section). Then
   llamac ends the turn itself (no revision request) and the report gets no CQ_TAIL: the model was asked nothing. */
static int crit_verdict_ok(const char *report)
{
    const char *v, *pr;
    if (!report || (v = crit_after(report, "## Verdict")) == NULL)
        return 0;
    if (_strnicmp(v, "ok", 2) || isalnum((unsigned char)v[2]))
        return 0; /* PROBLEMS, or a word that only starts with "ok" */
    pr = crit_after(report, "## Problems");
    return !pr || !*pr || !_strnicmp(pr, "none", 4) || !_strnicmp(pr, "no ", 3) || !_strnicmp(pr, "nothing", 7);
}
/* a message the user typed to start a turn: not one sent mid-task, not one the LlamaC Loop wrote (its "continue"
   nudges and handoff requests belong to the turn they continue) */
static int crit_turn_start(const Node *m) { return m->role == ROLE_USER && !m->mid && !m->loop; }
/* the user message that started node a's turn; in a Loop session that starts with Loop messages only, the nearest
   user message of any kind; -1 = none */
static int crit_turn_user(const Conv *c, int a)
{
    int any = -1;
    for (int i = a; i >= 0 && i < c->cnt && i != c->root; i = c->n[i].parent)
    {
        if (crit_turn_start(&c->n[i]))
            return i;
        if (c->n[i].role == ROLE_USER && any < 0)
            any = i;
    }
    return any;
}
/* node a's turn already had its self-check (one per user message: the revision is never checked again) */
static int crit_in_turn(const Conv *c, int a)
{
    for (int i = a; i >= 0 && i < c->cnt && i != c->root; i = c->n[i].parent)
    {
        if (crit_turn_start(&c->n[i]))
            return 0;
        if (c->n[i].role == ROLE_ASSIST && crit_call_in(c->n[i].tcalls))
            return 1;
    }
    return 0;
}
/* a self-check result over the tool result cap (tools.h runner): the report is cut and its CQ_TAIL / CR_TAIL kept (tool_cap
   keeps only the beginning, so the instruction at the end was lost in a nearly full context). Takes res, returns the
   result (res itself when it fits). At most cap bytes while cap leaves 1000 for the report. */
static char *crit_cap(char *res, size_t cap)
{
    size_t n = strlen(res), tl = 0, keep;
    const char *t = strstr(res, "\n\n---\n" CQ_TAIL);
    SB o = {0};
    if (!t)
        t = strstr(res, "\n\n---\n" CR_TAIL);
    if (n <= cap)
        return res;
    if (t)
        tl = n - (size_t)(t - res);
    keep = cap > tl + sizeof CQ_CUT_NOTE + 1000 ? cap - tl - (sizeof CQ_CUT_NOTE - 1) : 1000;
    sb_add(&o, res, tx_cut(res, n - tl, keep));
    sb_puts(&o, CQ_CUT_NOTE);
    if (t)
        sb_puts(&o, t);
    free(res);
    return o.p;
}
/* s, cut to at most cap bytes (UTF-8 safe) with a note on what was cut */
static void crit_put(SB *o, const char *s, size_t cap)
{
    size_t n = strlen(s), k = tx_cut(s, n, cap);
    sb_add(o, s, k);
    if (k < n)
        sb_printf(o, "\n[... %llu more characters cut]", (unsigned long long)(n - k));
}
/* the tools the assistant called between user message u and its answer a: "read_file(a.c), run_command(make)" */
static void crit_steps(SB *o, const Conv *c, int u, int a)
{
    int *ids = NULL, n = 0, cap = 0;
    for (int i = a; i >= 0 && i < c->cnt && i != u; i = c->n[i].parent)
        if (c->n[i].role == ROLE_ASSIST && c->n[i].tcalls && *c->n[i].tcalls)
        {
            if (n == cap)
            {
                cap = cap ? cap * 2 : 16;
                ids = (int *)realloc(ids, (size_t)cap * sizeof(int));
            }
            ids[n++] = i;
        }
    for (int k = n - 1; k >= 0 && o->n < 1500; k--)
    {
        J *arr = json_parse(c->n[ids[k]].tcalls);
        for (J *call = arr ? arr->child : NULL; call; call = call->next)
        {
            J *f = j_get(call, "function"), *args;
            const char *nm = j_str(j_get(f, "name")), *v = NULL, *as = j_str(j_get(f, "arguments"));
            args = as ? json_parse(as) : NULL; /* missing, or an object (an imported chat): no argument shown */
            for (J *x = args ? args->child : NULL; x && !v; x = x->next)
                if (x->t == J_STR && x->str && *x->str)
                    v = x->str;
            sb_puts(o, o->n ? ", " : "");
            sb_puts(o, nm ? nm : "?");
            if (v)
            {
                size_t L = tx_cut(v, strlen(v), 60);
                sb_putc(o, '(');
                sb_add(o, v, L);
                sb_puts(o, L < strlen(v) ? "...)" : ")");
            }
            j_free(args);
        }
        j_free(arr);
    }
    free(ids);
}
/* the tool results between user message u and answer a that changed a file (Node.diff), oldest first: *ids (free it),
   returns how many */
static int crit_diffs(const Conv *c, int u, int a, int **ids)
{
    int n = 0, k = 0;
    *ids = NULL;
    for (int pass = 0; pass < 2; pass++)
    {
        if (pass)
        {
            if (!n)
                return 0;
            *ids = (int *)malloc((size_t)n * sizeof(int));
            k = n;
        }
        for (int i = a; i >= 0 && i < c->cnt && i != c->root && i != u; i = c->n[i].parent)
            if (c->n[i].role == ROLE_TOOL && c->n[i].diff && *c->n[i].diff)
            {
                if (pass)
                    (*ids)[--k] = i;
                else
                    n++;
            }
    }
    return n;
}
/* answer a's turn changed files: its self-check reviews the changes (the caller checks that there is a root folder).
   Only what has a diff counts: not a moved file, a binary one, or what run_command or an MCP tool wrote */
static int crit_code(const Conv *c, int a)
{
    int *ids, n = crit_diffs(c, crit_turn_user(c, a), a, &ids);
    free(ids);
    return n > 0;
}
/* a Node.diff (textops.h tx_udiff): the length of its path (the first line), its flags line ("+A -D flags", up to
   *fn bytes) and the hunks after it */
static size_t crit_diff_head(const char *d, const char **fl, size_t *fn, const char **hunks)
{
    size_t pn = strcspn(d, "\r\n");
    *fl = d[pn] ? d + pn + strspn(d + pn, "\r\n") : d + pn;
    *fn = strcspn(*fl, "\r\n");
    *hunks = *fl + *fn;
    if (**hunks)
        *hunks += strspn(*hunks, "\r\n");
    return pn;
}
static int crit_diff_flag(const char *fl, size_t fn, char f)
{
    while (fn && fl[fn - 1] != ' ')
        if (fl[--fn] == f)
            return 1;
    return 0;
}
/* the changed files (each once) and their diffs, about cap bytes: every diff gets an equal share of what is left, so
   one big new file does not push the others out. A deleted file is only named. */
static void crit_changes(SB *o, const Conv *c, const int *ids, int n, size_t cap)
{
    size_t end = o->n + cap, start;
    int left = 0;
    sb_puts(o, CR_TASK_FILES);
    for (int i = 0; i < n; i++)
    {
        const char *d = c->n[ids[i]].diff, *fl, *h;
        size_t fn, pn = crit_diff_head(d, &fl, &fn, &h);
        int seen = 0, isnew = crit_diff_flag(fl, fn, 'n'), gone = crit_diff_flag(fl, fn, 'd');
        for (int k = 0; k < n; k++)
        {
            const char *e = c->n[ids[k]].diff, *fl2, *h2;
            size_t fn2, pn2 = crit_diff_head(e, &fl2, &fn2, &h2);
            if (k == i || pn2 != pn || _strnicmp(d, e, pn))
                continue;
            if (k < i)
                seen = 1;
            else
                gone = crit_diff_flag(fl2, fn2, 'd'); /* how the last change left it */
        }
        if (seen)
            continue;
        sb_puts(o, "- ");
        sb_add(o, d, pn);
        sb_puts(o, isnew && gone ? " (created, then deleted)\n" : isnew ? " (new)\n" : gone ? " (deleted)\n" : "\n");
    }
    sb_puts(o, CR_TASK_DIFFS);
    start = o->n;
    for (int i = 0; i < n; i++)
    {
        const char *d = c->n[ids[i]].diff, *fl, *h;
        size_t fn, pn = crit_diff_head(d, &fl, &fn, &h), room = end > o->n ? (end - o->n) / (size_t)(n - i) : 0;
        if (crit_diff_flag(fl, fn, 'd'))
        {
            sb_puts(o, "### ");
            sb_add(o, d, pn);
            sb_puts(o, " (deleted)\n");
            continue;
        }
        if (room < 300 && o->n > start)
        {
            left++;
            continue;
        }
        sb_puts(o, "### ");
        sb_add(o, d, pn);
        sb_putc(o, '\n');
        crit_put(o, h, room > 300 ? room : 300);
        if (o->p[o->n - 1] != '\n')
            sb_putc(o, '\n');
        if (crit_diff_flag(fl, fn, 't'))
            sb_puts(o, "[this change is longer: read the file]\n");
    }
    if (left)
        sb_printf(o, CR_DIFFS_LEFT_FMT, left);
}
/* the critic's task for answer a: the user's message (text attachments included), the tools used, with code the
   changes (at most half of cap), the answer; about cap bytes in all (the answer gets what the rest leaves) */
static void crit_task(SB *o, const Conv *c, int a, size_t cap, int code)
{
    int u = crit_turn_user(c, a);
    SB q = {0}, st = {0};
    if (u >= 0)
    {
        const Node *un = &c->n[u];
        sb_puts(&q, un->content ? un->content : "");
        for (int k = 0; k < un->na; k++)
            if (un->att[k].kind == ATT_TEXT && un->att[k].data)
                sb_printf(&q, "\n\n[attached file: %s]\n%s", un->att[k].name ? un->att[k].name : "?", un->att[k].data);
            else
                sb_printf(&q, "\n\n[attached: %s (not shown here)]", un->att[k].name ? un->att[k].name : "?");
    }
    sb_puts(o, CQ_TASK_USER);
    crit_put(o, q.n ? q.p : "(not available)", cap / 3);
    crit_steps(&st, c, u, a);
    if (st.n)
    {
        sb_puts(o, CQ_TASK_STEPS);
        sb_puts(o, st.p);
    }
    if (code)
    {
        int *ids, n = crit_diffs(c, u, a, &ids);
        if (n)
            crit_changes(o, c, ids, n, cap / 2);
        free(ids);
    }
    sb_puts(o, CQ_TASK_ANSWER);
    crit_put(o, crit_answer(c->n[a].content), cap > o->n + 2000 ? cap - o->n : 2000);
    free(q.p);
    free(st.p);
}

/* ---------- the working rules (setting workrules; texts in prompts.h) ---------- */
static int wr_has(const char *tools, const char *name)
{
    char k[80];
    snprintf(k, sizeof k, "|%s|", name);
    return strstr(tools, k) != NULL;
}
/* appends the rules for the built-in tools of the request, tools = "|name|name|"; verify = the Verify command or "".
   Nothing that changes per request: the text is part of the cached prefix */
static void work_rules(SB *o, const char *tools, const char *verify)
{
    static const char *const S[] = {"grep", "glob", "find_symbol"};
    const char *found[3];
    char list[80] = "";
    int n = 0, shell = wr_has(tools, "run_command"), code = wr_has(tools, "find_symbol") || shell,
        write = wr_has(tools, "write_file") || wr_has(tools, "edit_file") || wr_has(tools, "multi_edit") || wr_has(tools, "copy_lines");
    for (int i = 0; i < 3; i++)
        if (wr_has(tools, S[i]))
            found[n++] = S[i];
    if (!wr_has(tools, "grep") && n < 3 && wr_has(tools, "search_files")) /* the text search of a set without grep */
        found[n++] = "search_files";
    for (int i = 0; i < n; i++)
    {
        size_t L = strlen(list);
        snprintf(list + L, sizeof list - L, "%s%s", !i ? "" : i == n - 1 ? " or " : ", ", found[i]);
    }
    sb_puts(o, WORK_HEAD);
    if (!n)
        sb_puts(o, ".\n");
    else if (code)
        sb_printf(o, WORK_SEARCH_CODE, list);
    else
        sb_printf(o, WORK_SEARCH_FILES, list);
    sb_puts(o, WORK_SEEN);
    if (write)
    {
        sb_puts(o, WORK_QUESTION);
        sb_puts(o, code ? WORK_FOCUS : WORK_FOCUS_TEXT);
        sb_puts(o, WORK_USERS);
    }
    if (wr_has(tools, "edit_file"))
        sb_puts(o, WORK_EDIT);
    if (write && shell)
        sb_puts(o, WORK_CHECK);
    if (shell)
        sb_puts(o, WORK_CMD);
    if (write && *verify)
    {
        sb_puts(o, WORK_VERIFY_A);
        sb_puts(o, verify);
        sb_puts(o, WORK_VERIFY_B);
    }
    if (wr_has(tools, "update_plan"))
        sb_puts(o, WORK_PLAN);
    if (wr_has(tools, "agent"))
    {
        sb_puts(o, WORK_AGENT_A);
        if (shell)
            sb_puts(o, WORK_AGENT_B);
        sb_puts(o, WORK_AGENT_C);
    }
    sb_puts(o, wr_has(tools, "ask_user") ? WORK_GO_ASK : WORK_GO);
    sb_puts(o, write ? WORK_REPORT : WORK_REPORT_READ);
}

#endif /* LLAMAC_TOOLS_CORE_H */
