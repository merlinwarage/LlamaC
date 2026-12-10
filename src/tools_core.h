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

#endif /* LLAMAC_TOOLS_CORE_H */
