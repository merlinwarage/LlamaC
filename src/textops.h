/* textops.h - portable text helpers for the file tools and the chat view (needs util.h, regex.h) */
#ifndef LLAMAC_TEXTOPS_H
#define LLAMAC_TEXTOPS_H

static size_t tx_cut(const char *s, size_t len, size_t cap)
{
    if (len <= cap)
        return len;
    while (cap && ((unsigned char)s[cap] & 0xC0) == 0x80)
        cap--;
    return cap;
}
/* "     7<TAB>text" per line; numbering starts at 'first' */
static void tx_numbered(SB *o, const char *s, size_t n, int first)
{
    size_t i = 0;
    int no = first;
    while (i < n)
    {
        size_t j = i;
        while (j < n && s[j] != '\n')
            j++;
        sb_printf(o, "%6d\t", no++);
        sb_add(o, s + i, j - i - (j > i && s[j - 1] == '\r')); /* CRLF files: no stray \r per line */
        if (j < n)
            sb_putc(o, '\n');
        i = j + 1;
    }
}
static int tx_line_of(const char *s, size_t off)
{
    int no = 1;
    for (size_t i = 0; i < off && s[i]; i++)
        if (s[i] == '\n')
            no++;
    return no;
}
/* numbered lines from..to (1-based, inclusive); long lines are shortened */
static void tx_snippet(SB *o, const char *text, int from, int to)
{
    const char *p = text;
    int no = 1;
    if (from < 1)
        from = 1;
    while (*p && no <= to)
    {
        const char *e = strchr(p, '\n');
        size_t L = e ? (size_t)(e - p) : strlen(p);
        if (no >= from)
        {
            size_t l2 = L, c;
            if (l2 && p[l2 - 1] == '\r')
                l2--;
            c = tx_cut(p, l2, 200);
            sb_printf(o, "%6d\t", no);
            sb_add(o, p, c);
            if (c < l2)
                sb_puts(o, " ...");
            sb_putc(o, '\n');
        }
        no++;
        if (!e)
            break;
        p = e + 1;
    }
}
/* old_text not found: line where its first non-blank line does occur (0 = nowhere) */
static int tx_first_line_hint(const char *hay, const char *needle)
{
    const char *p = needle;
    while (*p)
    {
        const char *e = strchr(p, '\n');
        size_t L = e ? (size_t)(e - p) : strlen(p);
        const char *a = p, *b = p + L;
        while (a < b && (*a == ' ' || *a == '\t' || *a == '\r'))
            a++;
        while (b > a && (b[-1] == ' ' || b[-1] == '\t' || b[-1] == '\r'))
            b--;
        if (b - a >= 3)
        {
            char *t = xstrndup(a, (size_t)(b - a));
            const char *hit = strstr(hay, t);
            free(t);
            return hit ? tx_line_of(hay, (size_t)(hit - hay)) : 0;
        }
        if (!e)
            break;
        p = e + 1;
    }
    return 0;
}
/* scope labels: the named definitions of a source file with their line ranges (built by tx_scope_build, below) */
typedef struct
{
    int first, last;
    char name[80];
} TxScopeE;
typedef struct
{
    TxScopeE *e;
    int n;
} TxScope;
static void tx_scope_free(TxScope *S)
{
    free(S->e);
    S->e = NULL;
    S->n = 0;
}
/* "Outer.inner" of the definitions whose range holds line ln, into buf; 0 when the line is in none */
static int tx_scope_of(const TxScope *S, int ln, char *buf, size_t cap)
{
    size_t k = 0;
    if (!cap)
        return 0;
    buf[0] = 0;
    if (!S)
        return 0;
    for (int i = 0; i < S->n && S->e[i].first <= ln; i++)
        if (ln <= S->e[i].last)
        {
            size_t L = strlen(S->e[i].name);
            if (k + L + 2 >= cap)
                break;
            if (k)
                buf[k++] = '.';
            memcpy(buf + k, S->e[i].name, L);
            k += L;
            buf[k] = 0;
        }
    return k > 0;
}
/* grep one buffer. "rel:LINE: text" for matches ("rel:LINE [Scope.name]: text" with sc), "rel-LINE- text" for
   context, "--" between groups. sc: scope labels for the hits, or NULL. Returns matching lines (0 with a
   "not searched" line when memory runs out). */
static int tx_grep_buf(SB *out, const char *rel, const char *buf, size_t len, Rx *rx, int ctx, int max_matches, const TxScope *sc)
{
    int nl = 1, matches = 0, last = 0, k = 0;
    size_t *st;
    char *hit;
    if (ctx < 0)
        ctx = 0;
    if (ctx > 5)
        ctx = 5;
    for (size_t i = 0; i < len; i++)
        if (buf[i] == '\n')
            nl++;
    st = (size_t *)malloc(((size_t)nl + 1) * sizeof(size_t));
    hit = (char *)calloc((size_t)nl + 1, 1);
    if (!st || !hit)
    { /* out of memory: one named file may be up to 1 GB (9 bytes per line here) */
        free(st);
        free(hit);
        sb_printf(out, "%s: not searched: too many lines for the memory available\n", rel);
        return 0;
    }
    st[0] = 0;
    for (size_t i = 0; i < len; i++)
        if (buf[i] == '\n')
            st[++k] = i + 1;
    if (len && buf[len - 1] == '\n')
        nl--; /* the final break ends the last line (as read_file counts): no empty "line" after it as context or match */
    else
        st[nl] = len + 1;
    for (int i = 0; i < nl && matches < max_matches; i++)
    {
        size_t L = st[i + 1] - 1 - st[i];
        if (L && buf[st[i] + L - 1] == '\r')
            L--;
        if (rx_search(rx, buf + st[i], L))
        {
            hit[i] = 1;
            matches++;
        }
    }
    for (int i = 0; i < nl; i++)
    {
        int lo = i - ctx < 0 ? 0 : i - ctx, hi = i + ctx >= nl ? nl - 1 : i + ctx, show = 0;
        for (int q = lo; q <= hi && !show; q++)
            if (hit[q])
                show = 1;
        if (!show)
            continue;
        if (ctx && last && i > last)
            sb_puts(out, "--\n"); /* separates context groups; without context every line is its own hit */
        {
            size_t L = st[i + 1] - 1 - st[i], c;
            if (L && buf[st[i] + L - 1] == '\r')
                L--;
            c = tx_cut(buf + st[i], L, 300);
            sb_puts(out, rel);
            if (hit[i] && sc)
            {
                char lb[200];
                if (tx_scope_of(sc, i + 1, lb, sizeof lb))
                    sb_printf(out, ":%d [%s]: ", i + 1, lb);
                else
                    sb_printf(out, ":%d: ", i + 1);
            }
            else
                sb_printf(out, hit[i] ? ":%d: " : "-%d- ", i + 1);
            sb_add(out, buf + st[i], c);
            if (c < L)
                sb_puts(out, " ...");
            sb_putc(out, '\n');
        }
        last = i + 1;
    }
    free(st);
    free(hit);
    return matches;
}

/* ---------- code fences (CommonMark rules, indentation accepted as before: models indent fences in list items) ----------
   An opening fence is 3+ backticks or 3+ tildes, then an info string (the language; after backticks it may not
   contain a backtick). The block ends at a line of the SAME character, at least as long, with only blanks after it -
   so a ```` block can show ``` lines, and "```python" inside a block does not end it. */
/* line s[0..n) without its line break: the fence length (its character in *ch) or 0 */
static int tx_fence_open(const char *s, size_t n, char *ch)
{
    size_t a = 0, k;
    while (a < n && (s[a] == ' ' || s[a] == '\t'))
        a++;
    if (a >= n || (s[a] != '`' && s[a] != '~'))
        return 0;
    for (k = a; k < n && s[k] == s[a]; k++)
        ;
    if (k - a < 3)
        return 0;
    if (s[a] == '`' && memchr(s + k, '`', n - k))
        return 0; /* "```a``` b": inline code, not a fence */
    *ch = s[a];
    return (int)(k - a);
}
static int tx_fence_close(const char *s, size_t n, char ch, int len)
{
    size_t a = 0, k;
    while (a < n && (s[a] == ' ' || s[a] == '\t'))
        a++;
    for (k = a; k < n && s[k] == ch; k++)
        ;
    if ((int)(k - a) < len)
        return 0;
    while (k < n && (s[k] == ' ' || s[k] == '\t' || s[k] == '\r'))
        k++;
    return k == n;
}

/* ---------- streaming markdown ----------
   md_render() works line by line, except for ``` fences (a block up to the closing fence) and tables (consecutive lines
   starting with '|'). So text can be rendered as final markdown as soon as these units are complete.
   Returns the end offset of the last complete unit inside s[from..n), or 'from' when there is none.
   Only lines that already ended with '\n' are considered; s[from] must not be inside a fence. */
static size_t tx_block_end(const char *s, size_t from, size_t n)
{
    size_t i = from, best = from, tstart = (size_t)-1;
    int fence = 0, fence_line;
    char fch = 0;
    while (i < n)
    {
        const char *nlp = (const char *)memchr(s + i, '\n', n - i);
        size_t e, a;
        int table_line;
        char ch;
        if (!nlp)
            break;
        e = (size_t)(nlp - s);
        a = i;
        while (a < e && (s[a] == ' ' || s[a] == '\t'))
            a++;
        if (fence)
        {
            if (tx_fence_close(s + i, e - i, fch, fence))
            {
                fence = 0;
                best = e + 1;
            }
            i = e + 1;
            continue;
        }
        fence_line = tx_fence_open(s + i, e - i, &ch);
        table_line = (a < e && s[a] == '|');
        if (tstart != (size_t)-1 && !table_line)
        {
            best = i; /* the table above is complete */
            tstart = (size_t)-1;
        }
        if (fence_line)
        {
            fence = fence_line;
            fch = ch;
        }
        else if (table_line)
        {
            if (tstart == (size_t)-1)
                tstart = i;
        }
        else
            best = e + 1;
        i = e + 1;
    }
    return best;
}

/* ---------- line tables ---------- */
typedef struct
{
    const char *s;
    size_t n;     /* length without the line break */
} TxLine;
/* splits s into lines (a trailing '\r' is not part of a line); caller frees the array */
static TxLine *tx_lines(const char *s, int *count)
{
    int n = 1, k = 0;
    TxLine *L;
    for (const char *p = s; *p; p++)
        if (*p == '\n')
            n++;
    L = (TxLine *)malloc((size_t)n * sizeof(TxLine));
    for (const char *p = s;; )
    {
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        L[k].s = p;
        L[k].n = (len && p[len - 1] == '\r') ? len - 1 : len;
        k++;
        if (!e)
            break;
        p = e + 1;
    }
    *count = k;
    return L;
}
static int tx_blank(const TxLine *l)
{
    for (size_t i = 0; i < l->n; i++)
        if (l->s[i] != ' ' && l->s[i] != '\t')
            return 0;
    return 1;
}
/* equal when compared without leading/trailing whitespace and with inner whitespace runs as one space */
static int tx_ws_eq(const TxLine *a, const TxLine *b)
{
    size_t i = 0, j = 0;
    while (i < a->n && (a->s[i] == ' ' || a->s[i] == '\t'))
        i++;
    while (j < b->n && (b->s[j] == ' ' || b->s[j] == '\t'))
        j++;
    for (;;)
    {
        int ea, eb;
        size_t i2 = i, j2 = j;
        while (i2 < a->n && (a->s[i2] == ' ' || a->s[i2] == '\t'))
            i2++;
        while (j2 < b->n && (b->s[j2] == ' ' || b->s[j2] == '\t'))
            j2++;
        ea = i2 >= a->n;
        eb = j2 >= b->n;
        if (ea || eb)
            return ea && eb;
        if ((i2 > i) != (j2 > j)) /* whitespace on one side only */
            return 0;
        i = i2;
        j = j2;
        if (a->s[i] != b->s[j])
            return 0;
        i++;
        j++;
    }
}
static size_t tx_indent(const TxLine *l)
{
    size_t i = 0;
    while (i < l->n && (l->s[i] == ' ' || l->s[i] == '\t'))
        i++;
    return i;
}

/* ---------- line comparison (compare_lines) ----------
   Source lines a[] against copy lines b[] (one file, a block of it, or several files one after another), exact per
   line (line breaks not compared). A greedy diff: equal lines advance both sides; at a mismatch a changed line is
   tried first (the lines after it agree again), then the nearest resync in either direction (an extra block in b or
   a missing block of a), confirmed by the next 2 lines (3 when farther than 3 lines away). A missing block that is
   found word for word as an extra block elsewhere is reported as moved. Written for the LlamaC Loop test: a model
   checked a split with 30 small reads per session and still had to re-check, while a duplicated
   "function frame(now){" line (the game would not start) was found only in the 7th verifying session. */
#define TX_CMP_WIN 5000 /* farthest resync (lines); farther moves come out as changed lines */
#define TX_CMP_MAXD 500 /* differences before the comparison gives up */
typedef struct
{
    int at;           /* first index of this part in b[] */
    int first;        /* its line number in its file */
    const char *name; /* file name for messages */
} TxPart;
typedef struct
{
    char kind; /* 'x' extra lines in b, 'm' source lines missing from b, 'c' changed line, 'v' moved block, 0 = consumed */
    int i, n;  /* a lines [i, i+n) */
    int j, k;  /* b lines [j, j+k) ('v': where the block is) */
} TxDiff;
typedef struct
{
    int same, extra, missing, changed, moved; /* lines */
    int lead, trail;                          /* extra lines before the first / after the last source line */
    int mlead, mtrail;                        /* source lines missing before the first / after the last copied line */
    int stopped;                              /* too many differences: the rest was not compared */
} TxCmpStat;
static int tx_leq(const TxLine *x, const TxLine *y) { return x->n == y->n && !memcmp(x->s, y->s, x->n); }
/* the next `need` lines of a from i and of b from j agree, or both sides end together after at least one */
static int tx_run(const TxLine *a, int an, int i, const TxLine *b, int bn, int j, int need)
{
    for (int k = 0; k < need; k++)
    {
        if (i + k >= an || j + k >= bn)
            return k > 0 && i + k >= an && j + k >= bn;
        if (!tx_leq(&a[i + k], &b[j + k]))
            return 0;
    }
    return 1;
}
static int tx_runlen(const TxLine *a, int an, int i, const TxLine *b, int bn, int j)
{
    int k = 0;
    while (i + k < an && j + k < bn && tx_leq(&a[i + k], &b[j + k]))
        k++;
    return k;
}
/* a block worth calling "moved": not only blank lines and brackets (those repeat everywhere) */
static int tx_solid(const TxLine *l, int n)
{
    for (int r = 0; r < n; r++)
    {
        int c = 0;
        for (size_t q = 0; q < l[r].n; q++)
            c += l[r].s[q] != ' ' && l[r].s[q] != '\t';
        if (c >= 4)
            return 1;
    }
    return 0;
}
/* the differences (caller frees); *nd = their count */
static TxDiff *tx_cmp(const TxLine *a, int an, const TxLine *b, int bn, int *nd, TxCmpStat *st)
{
    TxDiff *d = NULL;
    int n = 0, cap = 0, i = 0, j = 0;
    memset(st, 0, sizeof *st);
    if (an && bn && !tx_leq(&a[0], &b[0]))
    { /* the start: the longest agreeing run decides (the copy is a block of the source, or the block is inside the
         copy), not the nearest one - a whole source file against one part of a split starts hundreds of lines apart */
        int ka = 0, ra = 0, kb = 0, rb = 0;
        for (int k = 1; k < an; k++)
            if (tx_leq(&a[k], &b[0]))
            {
                int r = tx_runlen(a, an, k, b, bn, 0);
                if (r > ra)
                    ra = r, ka = k;
            }
        for (int k = 1; k < bn; k++)
            if (tx_leq(&a[0], &b[k]))
            {
                int r = tx_runlen(a, an, 0, b, bn, k);
                if (r > rb)
                    rb = r, kb = k;
            }
        if (ra >= 2 || (ra && ka + ra == an) || rb >= 2 || (rb && kb + rb == bn))
        {
            d = (TxDiff *)malloc(16 * sizeof(TxDiff));
            cap = 16;
            memset(&d[0], 0, sizeof d[0]);
            if (ra >= rb)
                d[0].kind = 'm', d[0].n = ka, i = ka;
            else
                d[0].kind = 'x', d[0].k = kb, j = kb;
            n = 1;
        }
    }
    while (i < an || j < bn)
    {
        TxDiff e;
        if (i < an && j < bn && tx_leq(&a[i], &b[j]))
        {
            i++, j++, st->same++;
            continue;
        }
        if (n >= TX_CMP_MAXD)
        {
            st->stopped = 1;
            break;
        }
        memset(&e, 0, sizeof e);
        e.i = i;
        e.j = j;
        if (i >= an)
            e.kind = 'x', e.k = bn - j;
        else if (j >= bn)
            e.kind = 'm', e.n = an - i;
        else if ((i + 1 >= an && j + 1 >= bn) || tx_run(a, an, i + 1, b, bn, j + 1, 2))
            e.kind = 'c', e.n = 1, e.k = 1;
        else
        {
            int lim = an - i > bn - j ? an - i : bn - j;
            e.kind = 'c', e.n = 1, e.k = 1; /* no resync found: a changed line */
            if (lim > TX_CMP_WIN)
                lim = TX_CMP_WIN;
            for (int k = 1; k < lim; k++)
            {
                int need = k <= 3 ? 2 : 3;
                if (j + k < bn && tx_run(a, an, i, b, bn, j + k, need))
                {
                    e.kind = 'x', e.n = 0, e.k = k;
                    break;
                }
                if (i + k < an && tx_run(a, an, i + k, b, bn, j, need))
                {
                    e.kind = 'm', e.n = k, e.k = 0;
                    break;
                }
            }
        }
        if (n == cap)
        {
            cap = cap ? cap * 2 : 16;
            d = (TxDiff *)realloc(d, (size_t)cap * sizeof(TxDiff));
        }
        d[n++] = e;
        i += e.n;
        j += e.k;
    }
    for (int p = 0; p < n; p++) /* a missing block found word for word among the extra lines: moved */
        if (d[p].kind == 'm' && tx_solid(&a[d[p].i], d[p].n))
            for (int q = 0; q < n; q++)
                if (d[q].kind == 'x' && d[q].k >= d[p].n)
                {
                    int off, hit = -1;
                    for (off = 0; off + d[p].n <= d[q].k && hit < 0; off++)
                    {
                        int r = 0;
                        while (r < d[p].n && tx_leq(&a[d[p].i + r], &b[d[q].j + off + r]))
                            r++;
                        if (r == d[p].n)
                            hit = off;
                    }
                    if (hit < 0)
                        continue;
                    d[p].kind = 'v';
                    d[p].j = d[q].j + hit;
                    d[p].k = d[p].n;
                    if (d[q].k == d[p].n)
                        d[q].kind = 0;
                    else if (hit == 0) /* the rest of the extra block stays extra */
                        d[q].j += d[p].n, d[q].k -= d[p].n;
                    else if (hit + d[p].n == d[q].k)
                        d[q].k -= d[p].n;
                    else
                        d[q].k = hit; /* lines after the moved block inside it: not reported again (rare) */
                    break;
                }
    for (int p = 0; p < n; p++)
    {
        if (d[p].kind == 'x')
        {
            st->extra += d[p].k;
            if (d[p].j == 0 && d[p].i == 0)
                st->lead = d[p].k;
            else if (d[p].i >= an && d[p].j + d[p].k == bn)
                st->trail = d[p].k;
        }
        else if (d[p].kind == 'm')
        {
            st->missing += d[p].n;
            if (d[p].i == 0 && d[p].j == 0)
                st->mlead = d[p].n;
            else if (d[p].j >= bn && d[p].i + d[p].n == an)
                st->mtrail = d[p].n;
        }
        else if (d[p].kind == 'c')
            st->changed++;
        else if (d[p].kind == 'v')
            st->moved += d[p].n;
    }
    *nd = n;
    return d;
}
static void tx_q(SB *o, const TxLine *l)
{ /* a line for a message: quoted, indentation dropped, at most 100 bytes */
    size_t s = tx_indent(l), n = l->n - s;
    size_t c = tx_cut(l->s + s, n, 100);
    sb_putc(o, '"');
    sb_add(o, l->s + s, c);
    sb_puts(o, c < n ? "...\"" : "\"");
}
static void tx_where(SB *o, const TxPart *pt, int np, int j)
{ /* "js/loop.js line 3" for index j of b[] */
    int p = 0;
    while (p + 1 < np && pt[p + 1].at <= j)
        p++;
    sb_printf(o, "%s line %d", pt[p].name, pt[p].first + j - pt[p].at);
}
/* the verdict and the differences; a1 = line number of a[0] in the source; maxrep = most differences listed;
   whole = the source range was not given (then a copy of one block of it is the expected answer, not a defect) */
static void tx_cmp_report(SB *o, const TxLine *a, int an, int a1, const TxLine *b, int bn, const TxPart *pt, int np, int maxrep, int whole)
{
    TxCmpStat st;
    int nd, shown = 0, real = 0;
    TxDiff *d = tx_cmp(a, an, b, bn, &nd, &st);
    for (int p = 0; p < nd; p++)
        real += d[p].kind != 0;
    if (!real)
        sb_printf(o, "IDENTICAL: all %d source lines are in the copy, in order, and it has no other lines.\n", an);
    else if (!st.missing && !st.changed && !st.moved && !st.stopped && st.extra == st.lead + st.trail)
    {
        sb_printf(o, "IDENTICAL BLOCK: all %d source lines are in the copy, in order, at ", an);
        tx_where(o, pt, np, st.lead);
        sb_printf(o, " to ");
        tx_where(o, pt, np, st.lead + an - 1);
        sb_printf(o, ". The copy also has %d other line(s) before and %d after them.\n", st.lead, st.trail);
    }
    else if (whole && bn && !st.extra && !st.changed && !st.moved && !st.stopped && st.missing == st.mlead + st.mtrail)
    {
        sb_printf(o, "COPY OF A BLOCK: the copy (%d lines) is exactly source lines %d-%d, in order; the other %d source line(s) "
                     "are not in it.\n", bn, a1 + st.mlead, a1 + st.mlead + bn - 1, st.missing);
        real = 0; /* nothing else to list */
    }
    else if (!st.missing && !st.changed && !st.extra && !st.stopped)
        sb_printf(o, "SAME LINES, OTHER ORDER: all %d source lines are in the copy and it has no other lines, but %d line(s) are "
                     "at another place than in the source (fine if the new order was intended).\n", an, st.moved);
    else
        sb_printf(o, "DIFFERENT: %d of %d source lines match in order; %d missing, %d extra, %d changed, %d moved (lines).%s\n",
                  st.same, an, st.missing, st.extra, st.changed, st.moved,
                  st.stopped ? " Too many differences: the comparison stopped early." : "");
    for (int p = 0; p < nd && real; p++)
    {
        const TxDiff *e = &d[p];
        if (!e->kind)
            continue;
        if (shown == maxrep)
        {
            int rest = 0;
            for (int q = p; q < nd; q++)
                rest += d[q].kind != 0;
            sb_printf(o, "- ... and %d more difference(s).\n", rest);
            break;
        }
        shown++;
        if (e->kind == 'x')
        {
            sb_printf(o, "- extra: %d line(s) not in the source at ", e->k);
            tx_where(o, pt, np, e->j);
            sb_puts(o, ": ");
            tx_q(o, &b[e->j]);
            if (e->k > 1)
            {
                sb_puts(o, " ... ");
                tx_q(o, &b[e->j + e->k - 1]);
            }
        }
        else if (e->kind == 'm' || e->kind == 'v')
        {
            if (e->n > 1)
                sb_printf(o, "- %s: source lines %d-%d (%d lines) are ", e->kind == 'm' ? "missing" : "moved", a1 + e->i, a1 + e->i + e->n - 1, e->n);
            else
                sb_printf(o, "- %s: source line %d is ", e->kind == 'm' ? "missing" : "moved", a1 + e->i);
            if (e->kind == 'v')
            {
                sb_puts(o, "in the copy, but at another place: ");
                tx_where(o, pt, np, e->j);
                sb_puts(o, ": ");
            }
            else if (e->j < bn)
            {
                sb_puts(o, "not in the copy (place: before ");
                tx_where(o, pt, np, e->j);
                sb_puts(o, "): ");
            }
            else
                sb_puts(o, "not in the copy (place: after its last line): ");
            tx_q(o, &a[e->i]);
            if (e->n > 1)
            {
                sb_puts(o, " ... ");
                tx_q(o, &a[e->i + e->n - 1]);
            }
        }
        else
        {
            sb_printf(o, "- changed: source line %d ", a1 + e->i);
            tx_q(o, &a[e->i]);
            sb_puts(o, " is ");
            tx_where(o, pt, np, e->j);
            sb_puts(o, " ");
            tx_q(o, &b[e->j]);
            if (tx_ws_eq(&a[e->i], &b[e->j]))
                sb_puts(o, " (only spaces / tabs differ)");
        }
        sb_putc(o, '\n');
    }
    free(d);
}

/* ---------- exact edit ---------- */
/* the line break used where text has a match at hit: the first one from hit on, else the last one before it.
   1 = CRLF, 0 = LF or none */
static int tx_eol_at(const char *text, const char *hit)
{
    const char *n = strchr(hit, '\n');
    if (!n)
        for (n = hit; n > text && n[-1] != '\n'; n--)
            ;
    if (n && *n != '\n')
        n = n > text ? n - 1 : NULL;
    return n && n > text && n[-1] == '\r';
}
/* text with the first (or, all, every) exact occurrence of so replaced by sn. sn's line breaks are written like the
   one at that place in text, so a CRLF file stays CRLF when new_text has more lines than old_text. *first = offset
   of the first replacement in the result, (size_t)-1 when so does not occur. Never NULL. */
static char *tx_replace(const char *text, const char *so, const char *sn, int all, size_t *first)
{
    SB o = {0};
    const char *q = text, *hit;
    size_t ol = strlen(so);
    *first = (size_t)-1;
    while (ol && (hit = strstr(q, so)) != NULL)
    {
        int crlf = tx_eol_at(text, hit);
        sb_add(&o, q, (size_t)(hit - q));
        if (*first == (size_t)-1)
            *first = o.n;
        for (const char *s = sn; *s; s++)
            if (*s == '\n')
                sb_puts(&o, crlf ? "\r\n" : "\n");
            else if (!(*s == '\r' && s[1] == '\n'))
                sb_putc(&o, *s);
        q = hit + ol;
        if (!all)
            break;
    }
    sb_puts(&o, q);
    return o.p ? o.p : xstrdup("");
}

/* ---------- whitespace-tolerant edit ----------
   Used when old_text does not occur exactly. Lines are compared ignoring indentation, trailing spaces and the
   width of inner whitespace; blank lines at the start and end of old_text are ignored. new_text is re-indented by
   the difference between old_text's and the file's indentation of the first matched line. Returns the new file
   text, or NULL: *count = number of matches (0 = none, >1 and !all = ambiguous). *line = first matched line. */
static char *tx_ws_replace(const char *hay, const char *oldt, const char *newt, int all, int *count, int *line)
{
    int nh, no, nn, a = 0, b, na = 0, nb, k, hits = 0;
    TxLine *H = tx_lines(hay, &nh), *O = tx_lines(oldt, &no), *N;
    int *at = NULL;
    char *out = NULL;
    int crlf = strstr(hay, "\r\n") != NULL;
    *count = 0;
    *line = 0;
    b = no;
    while (a < b && tx_blank(&O[a]))
        a++;
    while (b > a && tx_blank(&O[b - 1]))
        b--;
    k = b - a;
    if (k <= 0)
    {
        free(H);
        free(O);
        return NULL;
    }
    at = (int *)malloc((size_t)(nh + 1) * sizeof(int));
    for (int i = 0; i + k <= nh;)
    {
        int ok = 1;
        for (int j = 0; j < k && ok; j++)
            ok = tx_ws_eq(&H[i + j], &O[a + j]);
        if (ok)
        {
            at[hits++] = i;
            i += k; /* no overlapping matches */
        }
        else
            i++;
    }
    *count = hits;
    if (!hits || (hits > 1 && !all))
    {
        free(H);
        free(O);
        free(at);
        return NULL;
    }
    *line = at[0] + 1;
    N = tx_lines(newt, &nn);
    nb = nn;
    /* drop as many blank edge lines from new_text as old_text had */
    while (na < a && na < nb && tx_blank(&N[na]))
        na++;
    for (int t = no - b; t > 0 && nb > na && tx_blank(&N[nb - 1]); t--)
        nb--;
    {
        SB o = {0};
        size_t pos = 0;
        const char *eol = crlf ? "\r\n" : "\n";
        size_t oi = tx_indent(&O[a]);
        int del = !strchr(newt, '\n');
        for (int j = na; j < nb && del; j++)
            del = tx_blank(&N[j]);
        for (int m = 0; m < hits; m++)
        {
            const TxLine *f = &H[at[m]], *l = &H[at[m] + k - 1];
            size_t fi = tx_indent(f), start = (size_t)(f->s - hay), end = (size_t)(l->s - hay) + l->n;
            if (del)
            { /* new_text "": the lines go with their line break (an exact edit_file match does that too); a blank
                 line was left in their place */
                if (hay[end] == '\r' && hay[end + 1] == '\n')
                    end += 2;
                else if (hay[end] == '\n')
                    end++;
                else if (start > pos && hay[start - 1] == '\n')
                    start -= 1 + (start - 1 > pos && hay[start - 2] == '\r'); /* the last line: the break before it */
            }
            sb_add(&o, hay + pos, start - pos);
            for (int j = na; j < nb; j++)
            {
                const TxLine *x = &N[j];
                size_t xi = tx_indent(x);
                if (j > na)
                    sb_puts(&o, eol);
                if (!tx_blank(x) && xi >= oi)
                { /* replace old_text's base indentation with the file's */
                    sb_add(&o, f->s, fi);
                    sb_add(&o, x->s + oi, x->n - oi);
                }
                else
                    sb_add(&o, x->s, x->n);
            }
            pos = end;
        }
        sb_puts(&o, hay + pos);
        out = o.p ? o.p : xstrdup("");
    }
    free(H);
    free(O);
    free(N);
    free(at);
    return out;
}

/* ---------- log folding for command output ----------
   Removes ANSI escape sequences and carriage-return progress redraws, folds runs of identical lines and drops
   repeats of long lines seen before (the same compiler warning printed for every file). Caller frees. */
static unsigned long long tx_hash(const char *s, size_t n)
{
    unsigned long long h = 1469598103934665603ULL;
    for (size_t i = 0; i < n; i++)
        h = (h ^ (unsigned char)s[i]) * 1099511628211ULL;
    return h ? h : 1;
}
static char *tx_fold(const char *s)
{
    SB clean = {0}, o = {0};
    unsigned long long *set;
    size_t cap = 4096, used = 0;
    long long dropped = 0;
    /* 1. ANSI escapes and \r redraws */
    for (const char *p = s; *p; p++)
    {
        if (*p == 0x1B && p[1] == '[')
        {
            p += 2;
            while (*p && !((*p >= '@' && *p <= '~')))
                p++;
            if (!*p)
                break;
            continue;
        }
        if (*p == '\r')
        {
            const char *q = p;
            while (*q == '\r')
                q++;
            if (*q == '\n')
            {
                p = q - 1; /* "\r\n" or "\r\r\n" (a CRLF written through a text-mode stream): a line end, not a rewrite */
                continue;
            }
            /* a bare \r rewrites the line: drop what was written since the last \n */
            while (clean.n && clean.p[clean.n - 1] != '\n')
                clean.n--;
            if (clean.p)
                clean.p[clean.n] = 0;
            continue;
        }
        sb_putc(&clean, *p);
    }
    set = (unsigned long long *)calloc(cap, sizeof *set);
    {
        const char *p = sbs(&clean), *prev = NULL;
        size_t prevn = 0;
        int rep = 0;
        for (;;)
        {
            const char *e = strchr(p, '\n');
            size_t n = e ? (size_t)(e - p) : strlen(p);
            int same = prev && n == prevn && !memcmp(p, prev, n);
            if (same)
                rep++;
            else
            {
                if (rep)
                    sb_printf(&o, "[previous line repeated %d more time%s]\n", rep, rep > 1 ? "s" : "");
                rep = 0;
                if (n >= 30)
                {
                    unsigned long long h = tx_hash(p, n);
                    size_t i = (size_t)(h & (cap - 1));
                    int seen = 0;
                    while (set[i])
                    {
                        if (set[i] == h)
                        {
                            seen = 1;
                            break;
                        }
                        i = (i + 1) & (cap - 1);
                    }
                    if (seen)
                    {
                        dropped++;
                        prev = NULL; /* nothing was printed for it */
                        prevn = 0;
                        if (!e)
                            break;
                        p = e + 1;
                        continue;
                    }
                    if (used * 2 < cap)
                    {
                        set[i] = h;
                        used++;
                    }
                }
                sb_add(&o, p, n);
                if (e)
                    sb_putc(&o, '\n');
            }
            prev = p;
            prevn = n;
            if (!e)
                break;
            p = e + 1;
        }
        if (rep)
            sb_printf(&o, "[previous line repeated %d more time%s]\n", rep, rep > 1 ? "s" : "");
    }
    if (dropped)
        sb_printf(&o, "[%lld repeated line%s omitted]\n", dropped, dropped > 1 ? "s" : "");
    free(set);
    free(clean.p);
    return o.p ? o.p : xstrdup("");
}

/* ---------- line diff (for the approval dialog) ----------
   Common prefix/suffix are trimmed; the middle is diffed with an LCS table when it is small enough, otherwise
   shown as removed + added. Output is a unified-style diff with 2 lines of context, at most 'cap' bytes. */
static void tx_diff_line(SB *o, char tag, const TxLine *l)
{
    sb_putc(o, tag);
    sb_putc(o, ' ');
    sb_add(o, l->s, tx_cut(l->s, l->n, 160));
    if (l->n > 160)
        sb_puts(o, " ...");
    sb_putc(o, '\n');
}
/* LCS of A[p..p+m) and B[p..p+n) appended to ops at *pk. Over TX_LCS_CELLS the table covers only a band of diagonals
   around the corner-to-corner path (two edits far apart in a long file keep a diff of two hunks instead of "every line
   removed and added again"); 0 = no band fits or no memory (the caller lists all '-' then all '+'). */
#define TX_LCS_CELLS 4000000LL
static int tx_lcs(const TxLine *A, const TxLine *B, int p, int m, int n, char *ops, int *ai, int *bi, int *pk)
{
    int full = (long long)m * n <= TX_LCS_CELLS, lo = -m, hi = n, W = n + 1, k = *pk, i = 0, j = 0;
    unsigned short *T;
    if (!full)
    {
        int dmin = n < m ? n - m : 0, dmax = n > m ? n - m : 0;
        long long K = (TX_LCS_CELLS / (m + 1) - (dmax - dmin) - 1) / 2;
        if (K < 16 || (m < n ? m : n) > 65535) /* a table value is at most min(m, n) */
            return 0;
        lo = dmin - (int)K;
        hi = dmax + (int)K;
        W = hi - lo + 1;
    }
    T = (unsigned short *)calloc((size_t)(m + 1) * (size_t)W, sizeof *T);
    if (!T)
        return 0;
#define TX_IN(i, j) ((j) >= 0 && (j) <= n && (j) - (i) >= lo && (j) - (i) <= hi)
#define TX_T(i, j) T[(size_t)(i) * (size_t)W + (size_t)(full ? (j) : (j) - (i) - lo)]
#define TX_EQ(i, j) (A[p + (i)].n == B[p + (j)].n && !memcmp(A[p + (i)].s, B[p + (j)].s, A[p + (i)].n))
    for (int r = m - 1; r >= 0; r--)
    {
        int j0 = r + lo < 0 ? 0 : r + lo, j1 = r + hi > n - 1 ? n - 1 : r + hi;
        for (int c = j1; c >= j0; c--)
        {
            int dn = TX_IN(r + 1, c) ? TX_T(r + 1, c) : 0, rt = TX_IN(r, c + 1) ? TX_T(r, c + 1) : 0;
            TX_T(r, c) = TX_EQ(r, c) ? (unsigned short)(TX_T(r + 1, c + 1) + 1) : (unsigned short)(dn > rt ? dn : rt);
        }
    }
    while (i < m || j < n)
    {
        int cd = i < m && TX_IN(i + 1, j), cr = j < n && TX_IN(i, j + 1);
        if (i < m && j < n && TX_EQ(i, j))
            ops[k] = ' ', ai[k] = p + i, bi[k++] = p + j, i++, j++;
        else if (cd && (!cr || TX_T(i + 1, j) >= TX_T(i, j + 1))) /* deletions first */
            ops[k] = '-', ai[k] = p + i, bi[k++] = -1, i++;
        else if (cr)
            ops[k] = '+', ai[k] = -1, bi[k++] = p + j, j++;
        else
            break; /* cannot happen: one move always stays in the band */
    }
    for (; i < m; i++)
        ops[k] = '-', ai[k] = p + i, bi[k++] = -1;
    for (; j < n; j++)
        ops[k] = '+', ai[k] = -1, bi[k++] = p + j;
#undef TX_IN
#undef TX_T
#undef TX_EQ
    free(T);
    *pk = k;
    return 1;
}
/* the line operations turning A into B: ops[k] ' ' keep, '-' delete, '+' add; ai / bi = the line index on each side
   (-1 where none). Common prefix / suffix are trimmed, the middle goes through tx_lcs (all removed + added when
   even a band does not fit). Returns the count; the caller frees the three arrays. */
static int tx_diff_ops(const TxLine *A, int na, const TxLine *B, int nb, char **pops, int **pai, int **pbi)
{
    int p = 0, sa, sb2, nops = 0;
    char *ops;
    int *ai, *bi;
    while (p < na && p < nb && A[p].n == B[p].n && !memcmp(A[p].s, B[p].s, A[p].n))
        p++;
    sa = na;
    sb2 = nb;
    while (sa > p && sb2 > p && A[sa - 1].n == B[sb2 - 1].n && !memcmp(A[sa - 1].s, B[sb2 - 1].s, A[sa - 1].n))
        sa--, sb2--;
    {
        int m = sa - p, n = sb2 - p, total = p + (na - sa) + m + n + 2;
        ops = (char *)malloc((size_t)total);
        ai = (int *)malloc((size_t)total * sizeof(int));
        bi = (int *)malloc((size_t)total * sizeof(int));
        for (int i = 0; i < p; i++)
            ops[nops] = ' ', ai[nops] = i, bi[nops++] = i;
        if (!(m > 0 && n > 0 && tx_lcs(A, B, p, m, n, ops, ai, bi, &nops)))
        {
            for (int i = 0; i < m; i++)
                ops[nops] = '-', ai[nops] = p + i, bi[nops++] = -1;
            for (int j = 0; j < n; j++)
                ops[nops] = '+', ai[nops] = -1, bi[nops++] = p + j;
        }
        for (int i = sa; i < na; i++)
            ops[nops] = ' ', ai[nops] = i, bi[nops++] = sb2 + (i - sa);
    }
    *pops = ops;
    *pai = ai;
    *pbi = bi;
    return nops;
}
/* the hunk ending at the change run that starts at i: changes closer than gap kept lines join one hunk;
   returns the end (exclusive) of the last change in it */
static int tx_hunk_end(const char *ops, int nops, int i, int gap)
{
    int e = i;
    for (;;)
    {
        int q = e, r;
        while (q < nops && ops[q] != ' ')
            q++;
        e = q;
        r = q;
        while (r < nops && ops[r] == ' ' && r - q < gap)
            r++;
        if (r < nops && ops[r] != ' ' && r - q < gap)
        {
            e = r;
            continue;
        }
        return e;
    }
}
static char *tx_diff(const char *a, const char *b, size_t cap)
{
    int na, nb;
    TxLine *A = tx_lines(a, &na), *B = tx_lines(b, &nb);
    SB o = {0};
    char *ops = NULL; /* ' ' keep, '-' del, '+' add */
    int *ai = NULL, *bi = NULL;
    int nops = tx_diff_ops(A, na, B, nb, &ops, &ai, &bi);
    /* hunks with 2 lines of context */
    {
        int i = 0, adds = 0, dels = 0;
        for (int q = 0; q < nops; q++)
            adds += ops[q] == '+', dels += ops[q] == '-';
        sb_printf(&o, "%d line(s) removed, %d added\n", dels, adds);
        while (i < nops)
        {
            int s, e;
            while (i < nops && ops[i] == ' ')
                i++;
            if (i >= nops)
                break;
            s = i - 2 < 0 ? 0 : i - 2;
            e = tx_hunk_end(ops, nops, i, 5); /* extend while the next change is within 4 kept lines */
            e = e + 2 > nops ? nops : e + 2;
            {
                int la = -1, lb = -1;
                for (int q = s; q < e; q++)
                {
                    if (la < 0 && ai[q] >= 0)
                        la = ai[q];
                    if (lb < 0 && bi[q] >= 0)
                        lb = bi[q];
                }
                sb_printf(&o, "@@ line %d @@\n", (lb >= 0 ? lb : la >= 0 ? la : 0) + 1);
            }
            for (int q = s; q < e && o.n < cap; q++)
                tx_diff_line(&o, ops[q], ops[q] == '+' ? &B[bi[q]] : &A[ai[q]]);
            if (o.n >= cap)
            {
                sb_puts(&o, "... (diff shortened)\n");
                break;
            }
            i = e;
        }
    }
    free(ops);
    free(ai);
    free(bi);
    free(A);
    free(B);
    return o.p ? o.p : xstrdup("(no changes)\n");
}
/* A diff for the chat's diff view (Node.diff, render.h): "path\n", "+A -D flags\n" (flags: n new file, d deleted, t cut
   at cap), then unified hunks "@@ -a,n +b,m @@" with ' ' / '-' / '+' lines and ctx lines of context. Lines are kept
   whole up to 2000 bytes (the view wraps them). A CR before a line end is dropped. Exact counts even when cut. */
static char *tx_udiff(const char *path, const char *a, const char *b, int ctx, size_t cap, int isnew, int isdel)
{
    int na, nb, nops, adds = 0, dels = 0, cut = 0;
    TxLine *A = tx_lines(a, &na), *B = tx_lines(b, &nb);
    char *ops = NULL;
    int *ai = NULL, *bi = NULL;
    SB h = {0}, o = {0};
    if (!*a)
        na = 0; /* an empty side has no lines (tx_lines gives one empty line) */
    if (!*b)
        nb = 0;
    if (na && nb && !A[na - 1].n && !B[nb - 1].n)
        na--, nb--; /* both end with a line break: not a line of its own */
    else
    {
        if (na && !A[na - 1].n && na > 1)
            na--;
        if (nb && !B[nb - 1].n && nb > 1)
            nb--;
    }
    nops = tx_diff_ops(A, na, B, nb, &ops, &ai, &bi);
    for (int q = 0; q < nops; q++)
        adds += ops[q] == '+', dels += ops[q] == '-';
    for (int i = 0; i < nops;)
    {
        int s, e, la = 0, lb = 0, ca = 0, cb = 0;
        while (i < nops && ops[i] == ' ')
            i++;
        if (i >= nops)
            break;
        if (o.n >= cap)
        {
            cut = 1;
            break;
        }
        s = i - ctx < 0 ? 0 : i - ctx;
        e = tx_hunk_end(ops, nops, i, 2 * ctx + 1);
        e = e + ctx > nops ? nops : e + ctx;
        for (int q = s; q < e; q++)
        {
            if (ai[q] >= 0 && !ca++)
                la = ai[q];
            if (bi[q] >= 0 && !cb++)
                lb = bi[q];
        }
        if (!ca) /* only additions: the line they follow (0 = the top) */
            for (int q = s - 1; q >= 0 && !la; q--)
                if (ai[q] >= 0)
                    la = ai[q] + 1;
        if (!cb)
            for (int q = s - 1; q >= 0 && !lb; q--)
                if (bi[q] >= 0)
                    lb = bi[q] + 1;
        sb_printf(&o, "@@ -%d,%d +%d,%d @@\n", ca ? la + 1 : la, ca, cb ? lb + 1 : lb, cb);
        for (int q = s; q < e; q++)
        {
            const TxLine *l = ops[q] == '+' ? &B[bi[q]] : &A[ai[q]];
            sb_putc(&o, ops[q]);
            sb_add(&o, l->s, tx_cut(l->s, l->n, 2000));
            sb_putc(&o, '\n');
        }
        i = e;
    }
    sb_puts(&h, path ? path : "");
    sb_printf(&h, "\n+%d -%d %s%s%s\n", adds, dels, isnew ? "n" : "", isdel ? "d" : "", cut ? "t" : "");
    if (o.n)
        sb_add(&h, o.p, o.n);
    free(o.p);
    free(ops);
    free(ai);
    free(bi);
    free(A);
    free(B);
    return h.p;
}

/* ---------- BM25 keyword relevance (memory digest and memory_search) ---------- */
#define BM25_MAXT 64
typedef struct
{
    unsigned long long h[BM25_MAXT];
    int n;
} TxTerms;
/* lowercased word hashes; ASCII letters/digits and any UTF-8 byte form words; very short and stop words skipped */
static void tx_terms(const char *s, TxTerms *t)
{
    static const char *stop[] = {"the", "and", "for", "are", "was", "with", "that", "this", "you", "your", "have", "has", "not", "but", "from", "its", "into", "what", "how", "can", "will", "about", "a", "az", "egy", "es", "is", "hogy", "nem", NULL};
    t->n = 0;
    while (*s && t->n < BM25_MAXT)
    {
        char w[48];
        size_t k = 0;
        while (*s && !(isalnum((unsigned char)*s) || ((unsigned char)*s & 0x80)))
            s++;
        while (*s && (isalnum((unsigned char)*s) || ((unsigned char)*s & 0x80)))
        {
            if (k < sizeof w - 1)
                w[k++] = (char)tolower((unsigned char)*s);
            s++;
        }
        w[k] = 0;
        if (k < 2)
            continue;
        {
            int sw = 0;
            for (int i = 0; stop[i]; i++)
                if (!strcmp(stop[i], w))
                    sw = 1;
            if (sw)
                continue;
        }
        t->h[t->n++] = tx_hash(w, k);
    }
}
/* scores[i] = BM25 of document i for the query (0 = no shared term). k1 1.2, b 0.75. */
static void tx_bm25(const char *query, const char *const *docs, int nd, double *scores)
{
    TxTerms q, *D = (TxTerms *)malloc((size_t)(nd ? nd : 1) * sizeof(TxTerms));
    double avg = 0;
    tx_terms(query, &q);
    for (int i = 0; i < nd; i++)
    {
        tx_terms(docs[i], &D[i]);
        avg += D[i].n;
        scores[i] = 0;
    }
    avg = nd ? avg / nd : 1;
    if (avg < 1)
        avg = 1;
    for (int k = 0; k < q.n; k++)
    {
        int df = 0, dup = 0;
        for (int j = 0; j < k; j++)
            if (q.h[j] == q.h[k])
                dup = 1;
        if (dup)
            continue;
        for (int i = 0; i < nd; i++)
            for (int j = 0; j < D[i].n; j++)
                if (D[i].h[j] == q.h[k])
                {
                    df++;
                    break;
                }
        if (!df)
            continue;
        {
            double idf = log(1.0 + (nd - df + 0.5) / (df + 0.5));
            for (int i = 0; i < nd; i++)
            {
                int tf = 0;
                for (int j = 0; j < D[i].n; j++)
                    tf += D[i].h[j] == q.h[k];
                if (tf)
                    scores[i] += idf * tf * 2.2 / (tf + 1.2 * (0.25 + 0.75 * D[i].n / avg));
            }
        }
    }
    free(D);
}

/* ---------- find_symbol: lines that define a name (functions, types, classes, macros, constants) ----------
   Language-agnostic patterns for C/C++, C#, Java, JS/TS, Python, Go, Rust, PHP, Kotlin, Swift. */
#define SYM_NRX 6
static int tx_sym_name_ok(const char *n)
{
    size_t k = 0;
    if (!n || !(isalpha((unsigned char)*n) || *n == '_' || *n == '$'))
        return 0;
    for (; n[k]; k++)
        if (!(isalnum((unsigned char)n[k]) || n[k] == '_' || n[k] == '$') || k > 100)
            return 0;
    return 1;
}
/* compiles the definition patterns into rx[SYM_NRX] with nm (a regex) as the name; 0 on failure */
static int tx_sym_compile_rx(Rx *rx, const char *nm)
{
    char pat[1200];
    static const char *const P[SYM_NRX] = {
        /* keyword definitions: def/class/struct/function/fn/func/type/const/let/var..., with modifiers */
        "^\\s*(?:(?:export|default|public|private|protected|internal|static|abstract|final|async|pub(?:\\([a-z]+\\))?|unsafe|inline|extern|virtual|override|sealed|partial|open|data|declare|typedef)\\s+)*"
        "(?:def|class|struct|union|enum|interface|trait|type|typedef|function\\*?|func|fn|fun|module|mod|namespace|record|object|impl|macro_rules!|let|const|var|val|module_function)\\s+\\*?\\s*%s\\b",
        /* C preprocessor */
        "^\\s*#\\s*define\\s+%s\\b",
        /* C-like function or method: a type, then the name and "(" (calls have no type before them) */
        "^\\s*[A-Za-z_][\\w:<>,\\*&\\[\\]\\s]*[\\s\\*&]%s\\s*\\(",
        /* name at the start of the line: GNU style "type\\nname(", JS/TS class methods "name(...) {" */
        "^\\s*(?:(?:async|static|get|set|public|private|protected|override)\\s+)*%s\\s*\\([^;]*\\)\\s*(?::\\s*[^{;]+)?\\{?\\s*$",
        /* the end of "typedef struct { ... } name;" */
        "^\\s*\\}\\s*%s\\s*[;,]",
        /* Go methods, JS/TS assignments of functions */
        "^\\s*(?:func\\s*\\([^)]*\\)\\s*%s\\s*\\(|(?:this\\.|exports\\.|module\\.exports\\.)?%s\\s*[:=]\\s*(?:async\\s+)?(?:function\\b|\\([^)]*\\)\\s*=>|[A-Za-z_$][\\w$]*\\s*=>))",
    };
    for (int i = 0; i < SYM_NRX; i++)
    {
        snprintf(pat, sizeof pat, P[i], nm, nm);
        memset(&rx[i], 0, sizeof rx[i]);
        if (!rx_compile(&rx[i], pat, 0))
        {
            for (int j = 0; j <= i; j++)
                rx_free(&rx[j]);
            return 0;
        }
    }
    return 1;
}
/* compiles the definition patterns for this name into rx[SYM_NRX]; 0 on failure */
static int tx_sym_compile(Rx *rx, const char *name)
{
    char nm[220];
    size_t k = 0;
    for (const char *p = name; *p && k < sizeof nm - 2; p++)
    {
        if (*p == '$')
            nm[k++] = '\\';
        nm[k++] = *p;
    }
    nm[k] = 0;
    return tx_sym_compile_rx(rx, nm);
}
/* 0 = no definition, 1 = definition, 2 = declaration only (a C prototype ending in ';'); *which = the pattern */
static int tx_sym_line_ex(Rx *rx, const char *s, size_t n, int *which)
{
    static const char *const ctl[] = {"if", "for", "while", "switch", "return", "else", "case", "do", "sizeof", "catch", "new",
                                      "throw", "await", "yield", "print", "assert", "goto", "delete", "echo", NULL};
    const char *a = s;
    size_t e = n;
    while (a < s + n && (*a == ' ' || *a == '\t'))
        a++;
    for (int i = 0; ctl[i]; i++)
    {
        size_t L = strlen(ctl[i]);
        if ((size_t)(s + n - a) >= L && !strncmp(a, ctl[i], L) && (a + L == s + n || !(isalnum((unsigned char)a[L]) || a[L] == '_')))
            return 0;
    }
    for (int i = 0; i < SYM_NRX; i++)
        if (rx_search(&rx[i], s, n))
        {
            while (e && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r'))
                e--;
            *which = i;
            return (i == 2 && e && s[e - 1] == ';') ? 2 : 1;
        }
    return 0;
}
static int tx_sym_line(Rx *rx, const char *s, size_t n)
{
    int w;
    return tx_sym_line_ex(rx, s, n, &w);
}

/* ---------- outline: every definition in a source file with its line range (find_symbol without a name) ----------
   No parser: the find_symbol patterns with any name, nesting from indentation. A definition is listed when every
   block around it is a container (class, struct, impl, namespace ...), so statements and locals inside functions are
   skipped. A range ends at the last code line before the next line indented as far or less, or at that line when it
   closes the block ("}", "end"). Approximate by design: the caller says so. */
typedef struct
{
    Rx sym[SYM_NRX], cont, transp, pydef, label, var;
} TxOutRx;
static void tx_out_free(TxOutRx *R)
{
    for (int i = 0; i < SYM_NRX; i++)
        rx_free(&R->sym[i]);
    rx_free(&R->cont);
    rx_free(&R->transp);
    rx_free(&R->pydef);
    rx_free(&R->label);
    rx_free(&R->var);
}
static int tx_out_init(TxOutRx *R)
{
    memset(R, 0, sizeof *R);
    if (!tx_sym_compile_rx(R->sym, "[A-Za-z_$][\\w$]*(?:::~?[A-Za-z_$][\\w$]*)*")) /* C++ "int Box::size()" too */
        return 0;
    if (rx_compile(&R->cont, /* blocks whose members are listed too; "(" = a function returning a struct */
                   "^\\s*(?:(?:export|default|public|private|protected|internal|static|abstract|final|sealed|partial|open|data|declare|typedef|pub(?:\\([a-z]+\\))?|unsafe)\\s+)*"
                   "(?:class|struct|union|interface|trait|impl|namespace|module|mod|object|record|extension)\\b[^(]*$", 0) &&
        rx_compile(&R->transp, "^\\s*(?:extern\\s+\"C(?:\\+\\+)?\"|namespace|export(?:\\s+default)?)\\s*\\{", 0) &&
        rx_compile(&R->pydef, "^\\s*(?:async\\s+)?(?:def|class)\\s+[A-Za-z_]", 0) &&
        rx_compile(&R->label, "^\\s*[A-Za-z_]\\w*(?:\\s+[A-Za-z_]\\w*)?\\s*:\\s*$", 0) && /* public:  cleanup:  else: */
        rx_compile(&R->var, "^\\s*(?:(?:export|public|private|protected|static|pub|readonly|declare)\\s+)*(?:const|let|var|val)\\s", 0))
        return 1;
    tx_out_free(R);
    return 0;
}
/* moves the lexer state *st over one line: 0 code, 1 block comment, 2 """ string, 3 ''' string, 4 `template`.
   py: '#' starts a comment (elsewhere it is a preprocessor line, which may open a block comment) */
static void tx_out_scan(const char *s, size_t n, int *st, int py)
{
    size_t i = 0;
    while (i < n)
    {
        char c = s[i];
        if (*st == 1)
        {
            if (c == '*' && i + 1 < n && s[i + 1] == '/')
                *st = 0, i++;
            i++;
            continue;
        }
        if (*st == 2 || *st == 3)
        {
            char q = *st == 2 ? '"' : '\'';
            if (c == '\\')
                i++;
            else if (c == q && i + 2 < n && s[i + 1] == q && s[i + 2] == q)
                *st = 0, i += 2;
            i++;
            continue;
        }
        if (*st == 4)
        {
            if (c == '\\')
                i++;
            else if (c == '`')
                *st = 0;
            i++;
            continue;
        }
        if ((py && c == '#') || (c == '/' && i + 1 < n && s[i + 1] == '/'))
            return; /* comment to the end of the line */
        if (c == '/' && i + 1 < n && s[i + 1] == '*')
            *st = 1, i++;
        else if ((c == '"' || c == '\'') && i + 2 < n && s[i + 1] == c && s[i + 2] == c)
            *st = c == '"' ? 2 : 3, i += 2;
        else if (c == '`')
            *st = 4;
        else if (c == '"' || c == '\'')
            for (i++; i < n && s[i] != c; i++)
                if (s[i] == '\\')
                    i++;
        i++;
    }
}
typedef struct
{
    int first, last, depth, decl;
    const char *s, *s2; /* the definition line; s2: the closing line of "typedef struct { ... } Name;" */
    size_t n, n2;
} TxOutE;
typedef struct
{
    int ind, line, kind, ent, semi; /* kind 1: container or transparent block; semi: the line ended in ';' */
    const char *s;
    size_t n;
} TxOutK;
/* 1 when the next non-blank line from t + i starts with '{' (GNU style "name(args)" then "{") */
static int tx_out_brace_next(const char *t, size_t i, size_t n)
{
    while (i < n && (t[i] == ' ' || t[i] == '\t' || t[i] == '\r' || t[i] == '\n'))
        i++;
    return i < n && t[i] == '{';
}
static int tx_out_add(TxOutE **E, int *ne, int *cap, int maxe, int *cut, int first, int last, int depth)
{
    if (*ne >= maxe)
    {
        *cut = 1;
        return -1;
    }
    if (*ne == *cap)
    {
        int nc = *cap ? *cap * 2 : 64;
        TxOutE *x = (TxOutE *)realloc(*E, (size_t)nc * sizeof **E);
        if (!x)
        { /* out of memory: keep what was found, as at the entry limit */
            *cut = 1;
            return -1;
        }
        *E = x, *cap = nc;
    }
    memset(&(*E)[*ne], 0, sizeof **E);
    (*E)[*ne].first = first;
    (*E)[*ne].last = last;
    (*E)[*ne].depth = depth;
    return (*ne)++;
}
/* the definitions of t[0..n) in line order (*pe, malloc'd, pointing into t). py: Python rules (def / class only).
   At most maxe entries (*cut = 1 when more were found). Returns the number of entries; *nlines = the text's line
   count (as read_file counts). */
static int tx_out_collect(TxOutRx *R, const char *t, size_t n, int py, int maxe, TxOutE **pe, int *nlines, int *cut)
{
    TxOutE *E = NULL;
    TxOutK K[128];
    int ne = 0, cap = 0, nk = 0, st = 0, ln = 0, last = 0, cont = 0, defent = -1, deco = 0, decoind = -1;
    size_t i = 0;
    *cut = 0;
    while (i < n)
    {
        const char *s = t + i, *nl = (const char *)memchr(s, '\n', n - i), *a;
        size_t L = nl ? (size_t)(nl - s) : n - i, k, m;
        int st0 = st, wascont = cont, ind = 0, closer, blocked = 0, depth = 0, kind = 0, ent = -1, havepop = 0;
        TxOutK popped = {0};
        i += L + 1;
        ln++;
        if (L && s[L - 1] == '\r')
            L--;
        tx_out_scan(s, L, &st, py);
        while (L && (s[L - 1] == ' ' || s[L - 1] == '\t'))
            L--;
        cont = L && s[L - 1] == '\\';
        for (k = 0; k < L && (s[k] == ' ' || s[k] == '\t'); k++)
            ind += s[k] == '\t' ? 4 : 1;
        a = s + k;
        m = L - k;
        if (st0 == 1)
            continue; /* inside a block comment */
        if (st0 || wascont)
        { /* inside a multi-line string, or a continued line ('\\' at the end of the one before) */
            last = ln;
            if (wascont && defent >= 0)
                E[defent].last = ln;
            continue;
        }
        defent = -1;
        if (!m || (m >= 2 && a[0] == '/' && (a[1] == '/' || a[1] == '*')))
            continue;
        if (a[0] == '#')
        { /* comment, preprocessor or attribute: no nesting change; a #define outside any function is listed */
            int w;
            if (py || !tx_sym_line_ex(R->sym, s, L, &w) || w != 1)
                continue;
            for (int j = 0; j < nk; j++)
                if (K[j].kind == 0 && !K[j].semi)
                    blocked = 1;
                else if (K[j].kind == 1 && K[j].ent >= 0)
                    depth++;
            if (!blocked && (defent = tx_out_add(&E, &ne, &cap, maxe, cut, ln, ln, depth)) >= 0)
                E[defent].s = a, E[defent].n = m;
            continue;
        }
        if (a[0] == ')' || a[0] == ']' || a[0] == '{')
        { /* the rest of a signature, or an opening brace on its own line */
            last = ln;
            continue;
        }
        if (a[m - 1] == ':' && !(py && rx_search(&R->pydef, s, L)) && rx_search(&R->label, s, L))
            continue; /* labels and access specifiers (public:) sit at the block's own indentation */
        closer = a[0] == '}' || (m >= 3 && !strncmp(a, "end", 3) && (m == 3 || strchr(");,", a[3]))); /* Ruby, Lua */
        while (nk && K[nk - 1].ind >= ind)
        {
            TxOutK *q = &K[--nk];
            if (q->ent >= 0)
                E[q->ent].last = (closer && q->ind == ind) ? ln : last > E[q->ent].last ? last : E[q->ent].last;
            if (q->ind == ind)
                popped = *q, havepop = 1;
        }
        last = ln;
        for (int j = 0; j < nk; j++)
            if (K[j].kind == 0)
                blocked = 1;
            else if (K[j].ent >= 0)
                depth++;
        if (closer)
        { /* "} Name;" closing an anonymous typedef struct: listed from its opening line */
            int w;
            if (!blocked && !py && havepop && tx_sym_line_ex(R->sym, s, L, &w) && w == 4)
            {
                if (popped.ent >= 0)
                    E[popped.ent].s2 = a, E[popped.ent].n2 = m;
                else if ((ent = tx_out_add(&E, &ne, &cap, maxe, cut, popped.line, ln, depth)) >= 0)
                    E[ent].s = popped.s, E[ent].n = popped.n, E[ent].s2 = a, E[ent].n2 = m;
            }
            ent = -1;
            if (a[m - 1] != '{' || nk == 128)
                continue; /* "} else {" opens a block of its own */
        }
        else if (!blocked)
        {
            int def = 0, ctn = 0, w = -1;
            if (py)
            {
                def = rx_search(&R->pydef, s, L);
                ctn = def && !strncmp(a, "class", 5);
            }
            else
            {
                def = tx_sym_line_ex(R->sym, s, L, &w);
                if (def && w == 3 && a[m - 1] != '{' && !tx_out_brace_next(t, i, n))
                    def = 0; /* "init()" is a call unless a body follows: GNU style C, class methods */
                ctn = rx_search(&R->cont, s, L);
                if (!def && !ctn && rx_search(&R->transp, s, L))
                    kind = 1; /* extern "C" {, namespace { */
            }
            /* members: methods, not fields ("const char *name;", "struct Node *next;"); C++ prototypes stay */
            if ((def || ctn) && !(depth && (rx_search(&R->var, s, L) || (a[m - 1] == ';' && w != 2))) &&
                (ent = tx_out_add(&E, &ne, &cap, maxe, cut, (deco && decoind == ind) ? deco : ln, ln, depth)) >= 0)
            {
                E[ent].s = a, E[ent].n = m;
                E[ent].decl = def == 2 && strncmp(a, "typedef", 7);
                if (ctn)
                    kind = 1;
            }
        }
        if (a[0] == '@')
        { /* decorators and annotations belong to the definition below them */
            if (!deco)
                deco = ln, decoind = ind;
        }
        else
            deco = 0;
        if (nk < 128)
        {
            TxOutK *q = &K[nk++];
            q->ind = ind, q->line = ln, q->kind = kind, q->ent = ent, q->semi = a[m - 1] == ';', q->s = a, q->n = m;
        }
    }
    while (nk)
    {
        TxOutK *q = &K[--nk];
        if (q->ent >= 0 && last > E[q->ent].last)
            E[q->ent].last = last;
    }
    *pe = E;
    *nlines = ln;
    return ne;
}
/* appends the outline of t[0..n) to o: "L<first>-<last>: <definition line>" ("L<n>: " for one line), members two
   spaces deeper per level, every line after pre. Arguments and result as tx_out_collect. */
static int tx_outline(TxOutRx *R, SB *o, const char *t, size_t n, int py, const char *pre, int maxe, int *nlines, int *cut)
{
    TxOutE *E = NULL;
    int ne = tx_out_collect(R, t, n, py, maxe, &E, nlines, cut);
    for (int j = 0; j < ne; j++)
    {
        TxOutE *x = &E[j];
        size_t c = tx_cut(x->s, x->n, x->s2 ? 80 : 160);
        sb_puts(o, pre);
        for (int d = 0; d < x->depth; d++)
            sb_puts(o, "  ");
        if (x->first == x->last)
            sb_printf(o, "L%d: ", x->first);
        else
            sb_printf(o, "L%d-%d: ", x->first, x->last);
        sb_add(o, x->s, c);
        if (c < x->n)
            sb_puts(o, " ...");
        if (x->s2)
        {
            size_t c2 = tx_cut(x->s2, x->n2, 80);
            sb_puts(o, " ... ");
            sb_add(o, x->s2, c2);
        }
        sb_puts(o, x->decl ? "  (declaration)\n" : "\n");
    }
    free(E);
    return ne;
}

/* ---------- scope labels: "SalesReport.rows" for a line (grep hits, edit and read results) ---------- */
static int tx_name_ch(int c) { return isalnum(c) || c == '_' || c == '$'; }
/* the defined name of an outline entry's line: after a naming keyword (class X, def x, fn x, type X), else the last
   identifier before "(", "=", "{", ":", "[" ... ("static int kb_search(" -> kb_search, "int Box::size()" ->
   Box::size, "func (s *Server) Serve(" -> Serve). Empty when none is found. */
static void tx_out_name(const TxOutE *x, char *buf, size_t cap)
{
    static const char *const KW[] = {"class", "struct", "union", "enum", "interface", "trait", "impl", "namespace", "module",
                                     "mod", "object", "record", "type", "def", "function", "fn", "fun", "func", "extension", NULL};
    const char *s = x->s2 ? x->s2 : x->s, *e = s + (x->s2 ? x->n2 : x->n), *kwn = NULL, *last = NULL;
    size_t kwl = 0, lastl = 0;
    int afterkw = 0, cstruct = 0, prevfunc = 0;
    buf[0] = 0;
    if (!cap)
        return;
    if (x->s2 || *s == '#')
    { /* "} Name;" closing a typedef, "#define NAME" */
        if (*s == '#')
            for (s++; s < e && (*s == ' ' || *s == '\t'); s++)
                ;
        s += (*s == 'd' && e - s >= 6 && !strncmp(s, "define", 6)) ? 6 : 0;
        while (s < e && !tx_name_ch((unsigned char)*s))
            s++;
        last = s;
        while (s < e && tx_name_ch((unsigned char)*s))
            s++;
        lastl = (size_t)(s - last);
    }
    else
        while (s < e)
        {
            unsigned char c = (unsigned char)*s;
            if (c == ' ' || c == '\t' || c == '*' || c == '&')
                s++;
            else if (c == '<')
            { /* generics: Task<int>, impl<'a> */
                int d = 0;
                do
                    d += *s == '<' ? 1 : *s == '>' ? -1 : 0;
                while (++s < e && d > 0);
            }
            else if (tx_name_ch(c) || c == '~')
            {
                const char *b = s;
                int k;
                while (s < e && (tx_name_ch((unsigned char)*s) || *s == '~' || (*s == ':' && s + 1 < e && s[1] == ':')))
                    s += (*s == ':') ? 2 : 1;
                for (k = 0; KW[k] && !((size_t)(s - b) == strlen(KW[k]) && !strncmp(b, KW[k], strlen(KW[k]))); k++)
                    ;
                if (KW[k])
                {
                    afterkw = 1;
                    cstruct = k >= 1 && k <= 3; /* struct / union / enum before "(" are a C return type */
                    prevfunc = !strcmp(KW[k], "func");
                    continue;
                }
                if (afterkw && !kwn)
                    kwn = b, kwl = (size_t)(s - b);
                afterkw = prevfunc = 0;
                last = b, lastl = (size_t)(s - b);
            }
            else if (c == '(' && (prevfunc || (lastl == 3 && !strncmp(last, "pub", 3))))
            { /* Go receiver: func (s *Server) Serve( ; Rust pub(crate) */
                int d = 0;
                do
                    d += *s == '(' ? 1 : *s == ')' ? -1 : 0;
                while (++s < e && d > 0);
                prevfunc = 0;
            }
            else
            {
                if (kwn && !(c == '(' && cstruct))
                    last = kwn, lastl = kwl;
                kwn = NULL;
                break;
            }
        }
    if (kwn)
        last = kwn, lastl = kwl;
    if (last && lastl)
    {
        if (lastl >= cap)
            lastl = cap - 1;
        memcpy(buf, last, lastl);
        buf[lastl] = 0;
    }
}
/* the definitions of t[0..n) with their names and ranges; 0 when there are none (S stays empty) */
static int tx_scope_build(TxOutRx *R, const char *t, size_t n, int py, TxScope *S)
{
    TxOutE *E = NULL;
    int nl, cut, ne = tx_out_collect(R, t, n, py, 1 << 20, &E, &nl, &cut);
    S->e = NULL;
    S->n = 0;
    if (ne > 0 && (S->e = (TxScopeE *)malloc((size_t)ne * sizeof *S->e)) != NULL)
    {
        for (int i = 0; i < ne; i++)
        {
            tx_out_name(&E[i], S->e[S->n].name, sizeof S->e[S->n].name);
            if (S->e[S->n].name[0])
            {
                S->e[S->n].first = E[i].first;
                S->e[S->n].last = E[i].last;
                S->n++;
            }
        }
    }
    free(E);
    return S->n;
}

/* Settings search: 1 when every word of q (split at blanks) occurs in hay, ASCII case ignored; an empty q matches */
static int tx_has_words(const char *hay, const char *q)
{
    while (q && *q)
    {
        size_t n = 0, hl;
        int found = 0;
        while (*q == ' ' || *q == '\t')
            q++;
        while (q[n] && q[n] != ' ' && q[n] != '\t')
            n++;
        if (!n)
            break;
        hl = strlen(hay);
        for (size_t i = 0; i + n <= hl && !found; i++)
        {
            size_t k = 0;
            while (k < n && tolower((unsigned char)hay[i + k]) == tolower((unsigned char)q[k]))
                k++;
            found = k == n;
        }
        if (!found)
            return 0;
        q += n;
    }
    return 1;
}

/* Command output: does this line report a failure? error / fail / traceback / exception / fatal / panic / assert /
   undefined reference / segmentation fault at a word start, ASCII case ignored; not after "0 " or "no "
   ("0 errors", "Build succeeded. 0 Error(s)", "no failures"). */
static int tx_err_line(const char *s, size_t n)
{
    static const char *const W[] = {"error", "fail", "traceback", "exception", "fatal", "panic", "assert",
                                    "undefined reference", "segmentation fault"};
    for (size_t i = 0; i < n; i++)
    {
        if (i && isalnum((unsigned char)s[i - 1]))
            continue;
        for (size_t w = 0; w < sizeof W / sizeof *W; w++)
        {
            size_t L = strlen(W[w]), k = 0, b = i;
            if (i + L > n)
                continue;
            while (k < L && tolower((unsigned char)s[i + k]) == W[w][k])
                k++;
            if (k < L)
                continue;
            while (b && s[b - 1] == ' ')
                b--;
            if (b < i && b >= 1 && s[b - 1] == '0' && (b < 2 || !isalnum((unsigned char)s[b - 2])))
                continue;
            if (b < i && b >= 2 && tolower((unsigned char)s[b - 1]) == 'o' && tolower((unsigned char)s[b - 2]) == 'n' &&
                (b < 3 || !isalnum((unsigned char)s[b - 3])))
                continue;
            return 1;
        }
    }
    return 0;
}
/* Command output cut to at most cap bytes (+ the markers): the start (1/3) and the end (the summary and the last
   errors are usually there). When the part left out holds a line reporting a failure (tx_err_line), the first such
   line is kept with up to two lines before it, in 1/4 of cap taken from the end's share: a compiler error in the
   middle of a long build log survives the cut. Deterministic: the same text and cap give the same result. */
static void tx_clip_cmd(SB *o, const char *s, size_t cap)
{
    size_t n = strlen(s), h, t, ws = 0, we = 0;
    if (n <= cap)
    {
        sb_add(o, s, n);
        return;
    }
    h = tx_cut(s, n, cap / 3);
    {
        size_t w = cap / 4, mid_end = n - (cap - h - w), i = h;
        while (i < mid_end && i > 0 && s[i - 1] != '\n')
            i++; /* lines that start inside the part left out */
        while (i < mid_end)
        {
            const char *nl = (const char *)memchr(s + i, '\n', n - i);
            size_t e = nl ? (size_t)(nl - s) : n;
            if (tx_err_line(s + i, e - i))
            {
                size_t b = i;
                for (int back = 0; back < 2 && b > h; back++)
                {
                    size_t q = b - 1;
                    while (q > h && s[q - 1] != '\n')
                        q--;
                    b = q;
                }
                if (i - b > w / 2)
                    b = i; /* long lines before it: the error line itself matters */
                ws = b;
                we = ws + tx_cut(s + ws, n - ws, w);
                {
                    const char *lastnl = NULL;
                    for (const char *q = s + ws + w / 2; q < s + we; q++)
                        if (*q == '\n')
                            lastnl = q;
                    if (lastnl && we < n)
                        we = (size_t)(lastnl - s) + 1; /* end the kept part at a line end */
                }
                break;
            }
            i = e + 1;
        }
    }
    t = n - (cap - h - (we > ws ? we - ws : 0));
    while (t < n && ((unsigned char)s[t] & 0xC0) == 0x80)
        t++;
    sb_add(o, s, h);
    if (we > ws && we < t)
    {
        if (ws > h) /* else the kept lines follow the start directly */
            sb_printf(o, FIT_OMIT_FMT, (unsigned long long)(ws - h));
        sb_add(o, s + ws, we - ws);
        sb_printf(o, FIT_OMIT_FMT, (unsigned long long)(t - we));
    }
    else
    {
        if (we > ws && ws < t)
            t = ws; /* the error is right before the end: one cut */
        sb_printf(o, FIT_OMIT_FMT, (unsigned long long)(t - h));
    }
    sb_puts(o, s + t);
}

/* ---------- command results (run_command, the Verify command): "[killed: ...]" / "exit code: N", then the output ---------- */
/* the status lines at the start of a command result: where the output starts (*body) and the exit code (-1 = no
   "exit code:" line: not a command result) */
static int tx_cmd_status(const char *res, size_t *body)
{
    size_t n = strlen(res), k = 0;
    int code = -1;
    while (k < n && (!strncmp(res + k, "[killed", 7) || !strncmp(res + k, "exit code: ", 11)))
    {
        const char *nl = (const char *)memchr(res + k, '\n', n - k);
        if (!strncmp(res + k, "exit code: ", 11))
            code = atoi(res + k + 11); /* MSVC: INT_MAX on overflow, so an NTSTATUS code still counts as > 0 */
        k = nl ? (size_t)(nl - res) + 1 : n;
    }
    *body = k;
    return code;
}
/* one output line, indented, cut to cap bytes (never inside a UTF-8 character) */
static void tx_cmd_line(SB *o, const char *ln, size_t L, size_t cap)
{
    sb_puts(o, "  ");
    sb_add(o, ln, tx_cut(ln, L, cap));
    sb_putc(o, '\n');
}
/* the last k non-empty lines of s[from, n), each through tx_cmd_line */
static void tx_cmd_tail(SB *o, const char *s, size_t from, size_t n, int k, size_t cap)
{
    size_t st[16], b = n;
    int got = 0;
    if (k > 16)
        k = 16;
    while (b > from && got < k)
    {
        size_t e = b, s0;
        while (e > from && (s[e - 1] == '\n' || s[e - 1] == '\r' || s[e - 1] == ' '))
            e--;
        if (e <= from)
            break;
        s0 = e;
        while (s0 > from && s[s0 - 1] != '\n')
            s0--;
        st[got++] = s0;
        b = s0;
    }
    while (got-- > 0)
        tx_cmd_line(o, s + st[got], strcspn(s + st[got], "\r\n"), cap);
}
/* What a command printed, cut down by code (not retold by a model). The status lines verbatim; then, when the output
   is short (at most TX_DIG_SHORT bytes and TX_DIG_SHORT_L lines) and `whole` is set, every non-empty line (a program
   that exits 0 with a wrong result shows it); else its failure lines (tx_err_line), a repeated line once, at most
   maxl, each cut to linecap bytes, then "(+N more failure lines)"; with no failure line and a non-zero exit code, its
   last `tail` non-empty lines. pass_body 0: nothing after the status lines when the exit code is 0. Stops adding
   lines near cap bytes. Returns the exit code (-1 = not a command result: nothing written). */
#define TX_DIG_LINES 12
#define TX_DIG_LINE 300
#define TX_DIG_TAIL 6
#define TX_DIG_SHORT 800
#define TX_DIG_SHORT_L 10
typedef struct
{
    size_t cap, linecap;
    int maxl, tail, whole, pass_body;
} TxDig;
static int tx_cmd_digest_x(SB *o, const char *res, const TxDig *d)
{
    size_t n = strlen(res), body, i, start = o->n, pl = 0, blines = 0;
    const char *prev = NULL;
    int code = tx_cmd_status(res, &body), shown = 0, more = 0, whole;
    if (code < 0)
        return -1;
    sb_add(o, res, body);
    if (body && res[body - 1] != '\n')
        sb_putc(o, '\n');
    if (code == 0 && !d->pass_body)
        return 0;
    for (size_t q = body; q < n; q++)
        blines += res[q] == '\n';
    blines += n > body && res[n - 1] != '\n';
    whole = d->whole && n - body <= TX_DIG_SHORT && blines <= TX_DIG_SHORT_L;
    for (i = body; i < n;)
    {
        const char *nl = (const char *)memchr(res + i, '\n', n - i);
        size_t e = nl ? (size_t)(nl - res) : n, L = e - i;
        const char *ln = res + i;
        if (L && ln[L - 1] == '\r')
            L--;
        if (whole)
        {
            if (L)
                tx_cmd_line(o, ln, L, d->linecap), shown++;
        }
        else if (L && tx_err_line(ln, L))
        {
            if (!(prev && pl == L && !memcmp(prev, ln, L))) /* the same line again: once */
            {
                if (shown < d->maxl && o->n - start < d->cap)
                    tx_cmd_line(o, ln, L, d->linecap), shown++;
                else
                    more++;
            }
            prev = ln;
            pl = L;
        }
        i = e + 1;
    }
    if (more)
        sb_printf(o, "  (+%d more failure line%s)\n", more, more == 1 ? "" : "s");
    if (!shown && code > 0 && d->tail > 0)
        tx_cmd_tail(o, res, body, n, d->tail, d->linecap); /* failed without a recognisable error line: its last lines */
    return code;
}
/* for a check / review sub-agent's report (research.h): up to 12 failure lines of 300 bytes, short output whole */
static int tx_cmd_digest(SB *o, const char *res, size_t cap)
{
    TxDig d = {cap, TX_DIG_LINE, TX_DIG_LINES, TX_DIG_TAIL, 1, 1};
    return tx_cmd_digest_x(o, res, &d);
}
/* for the stub of an old run_command result (request.h tool_stub): the status line and, when it failed, up to 3
   failure lines (or its last 2 lines) of 120 bytes - what the model may still need, in a few hundred bytes */
#define TX_BRIEF_MAX 520 /* most bytes tx_cmd_brief writes: 2 status lines + "(+N more)" + 3 lines of 120 + indents */
static int tx_cmd_brief(SB *o, const char *res)
{
    TxDig d = {300, 120, 3, 2, 0, 0};
    size_t start = o->n;
    int code;
    { /* status lines longer than usual ("[killed: ...]" with a long reason): cut, nothing else, so the size stays bounded */
        size_t body;
        code = tx_cmd_status(res, &body);
        if (code < 0)
            return -1;
        if (body > 120)
        {
            sb_add(o, res, tx_cut(res, body, 100));
            sb_putc(o, '\n');
            return code;
        }
    }
    code = tx_cmd_digest_x(o, res, &d);
    if (o->n - start > TX_BRIEF_MAX)
    { /* never more than promised (the context estimates count on it) */
        o->n = start + tx_cut(o->p + start, o->n - start, TX_BRIEF_MAX - 1);
        o->p[o->n] = 0;
        sb_putc(o, '\n');
    }
    return code;
}
/* A Verify-command result that passed (exit code 0, not killed), for the model: short output whole; else the status
   line, how many lines were left out and its last TX_PASS_TAIL non-empty lines (test runners end with their summary).
   0 = it did not pass, or is not a command result: nothing written, the caller keeps the full output. */
#define TX_PASS_TAIL 5
static int tx_cmd_passed(SB *o, const char *res)
{
    size_t n = strlen(res), body, lines = 0;
    if (tx_cmd_status(res, &body) != 0 || strstr(res, "[killed") == res)
        return 0;
    for (size_t q = body; q < n; q++)
        lines += res[q] == '\n';
    lines += n > body && res[n - 1] != '\n';
    if (n - body <= TX_DIG_SHORT && lines <= TX_DIG_SHORT_L)
    {
        sb_puts(o, res);
        if (n && res[n - 1] != '\n')
            sb_putc(o, '\n');
        return 1;
    }
    sb_add(o, res, body);
    if (body && res[body - 1] != '\n')
        sb_putc(o, '\n');
    sb_printf(o, "  (the check passed; %llu lines of output, the last ones:)\n", (unsigned long long)lines);
    tx_cmd_tail(o, res, body, n, TX_PASS_TAIL, TX_DIG_LINE);
    return 1;
}

#endif /* LLAMAC_TEXTOPS_H */
