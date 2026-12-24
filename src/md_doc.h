/* md_doc.h - markdown to HTML (for the clipboard) and to a Word document (.docx); portable, no Windows APIs.
   Covers what models write: headings, paragraphs, bold / italic / strike / code, links, bullet and numbered lists
   (nested), tables, fenced code, quotes and rules. A .docx is a ZIP of XML parts, written here uncompressed. */
#ifndef LLAMAC_MD_DOC_H
#define LLAMAC_MD_DOC_H

enum
{
    MDF_BOLD = 1,
    MDF_ITAL = 2,
    MDF_STRIKE = 4,
    MDF_CODE = 8
};
typedef struct
{
    SB o;
    int docx;
    /* open lists, outermost first */
    int ndepth, ind[9], ord[9];
    /* docx: link targets (relationship rIdL<n>) and numbered lists that each start at their own number */
    SB rels;
    int nlink;
    int nnum;
    SB nums; /* their <w:num> elements */
    int numid[9]; /* docx: the w:numId of the open list at each depth (1 = bullets) */
} MdDoc;

/* ---------- text ---------- */
static void mdd_esc(MdDoc *d, const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++)
    {
        unsigned char c = (unsigned char)s[i];
        if (c == '&')
            sb_puts(&d->o, "&amp;");
        else if (c == '<')
            sb_puts(&d->o, "&lt;");
        else if (c == '>')
            sb_puts(&d->o, "&gt;");
        else if (c == '"')
            sb_puts(&d->o, "&quot;");
        else if (c == 0xEF && i + 2 < n && (unsigned char)s[i + 1] == 0xBF && (unsigned char)s[i + 2] >= 0xBE)
            i += 2; /* U+FFFE / U+FFFF: not allowed in XML */
        else if (c >= 0x20 || c == '\t' || c == '\n')
            sb_putc(&d->o, (char)c);
    }
}
/* one piece of text in one style */
static void mdd_run(MdDoc *d, const char *s, size_t n, int f)
{
    if (!n)
        return;
    if (!d->docx)
    {
        if (f & MDF_BOLD)
            sb_puts(&d->o, "<b>");
        if (f & MDF_ITAL)
            sb_puts(&d->o, "<i>");
        if (f & MDF_STRIKE)
            sb_puts(&d->o, "<s>");
        if (f & MDF_CODE)
            sb_puts(&d->o, "<code style=\"font-family:Consolas,monospace\">");
        mdd_esc(d, s, n);
        if (f & MDF_CODE)
            sb_puts(&d->o, "</code>");
        if (f & MDF_STRIKE)
            sb_puts(&d->o, "</s>");
        if (f & MDF_ITAL)
            sb_puts(&d->o, "</i>");
        if (f & MDF_BOLD)
            sb_puts(&d->o, "</b>");
        return;
    }
    sb_puts(&d->o, "<w:r><w:rPr>");
    if (f & MDF_CODE)
        sb_puts(&d->o, "<w:rStyle w:val=\"CodeChar\"/>");
    if (f & MDF_BOLD)
        sb_puts(&d->o, "<w:b/>");
    if (f & MDF_ITAL)
        sb_puts(&d->o, "<w:i/>");
    if (f & MDF_STRIKE)
        sb_puts(&d->o, "<w:strike/>");
    sb_puts(&d->o, "</w:rPr><w:t xml:space=\"preserve\">");
    mdd_esc(d, s, n);
    sb_puts(&d->o, "</w:t></w:r>");
}
static void mdd_br(MdDoc *d) { sb_puts(&d->o, d->docx ? "<w:r><w:br/></w:r>" : "<br>\n"); }
static int mdd_url_ok(const char *u, size_t n)
{
    return (n > 7 && !memcmp(u, "http://", 7)) || (n > 8 && !memcmp(u, "https://", 8)) || (n > 7 && !memcmp(u, "mailto:", 7));
}
static int mdd_isalnum(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (unsigned char)c >= 0x80; }
/* the closing `mark` for an opener at s[i]: its offset, n = none */
static size_t mdd_close(const char *s, size_t n, size_t from, const char *mark, size_t ml)
{
    for (size_t j = from + 1; j + ml <= n; j++)
    {
        if (s[j] == '`' && mark[0] != '`')
        { /* a code span hides what is inside */
            const char *e = (const char *)memchr(s + j + 1, '`', n - j - 1);
            if (e)
            {
                j = (size_t)(e - s);
                continue;
            }
        }
        if (ml == 1 && s[j] == mark[0] && j + 1 < n && s[j + 1] == mark[0])
        { /* a double mark (opening or closing): not the end of a single one */
            j++;
            continue;
        }
        if (!memcmp(s + j, mark, ml) && s[j - 1] != ' ' && (mark[0] != '_' || j + ml >= n || !mdd_isalnum(s[j + ml])))
        {
            if (ml == 2 && j + 2 < n && s[j + 2] == mark[0])
                j++; /* "***": the first closes the italics inside */
            return j;
        }
    }
    return n;
}
/* the length of a <br> / <br/> / <br /> at s, 0 = none */
static size_t mdd_br_tag(const char *s, size_t n)
{
    size_t i = 3;
    if (n < 4 || s[0] != '<' || (s[1] | 32) != 'b' || (s[2] | 32) != 'r')
        return 0;
    while (i < n && s[i] == ' ')
        i++;
    if (i < n && s[i] == '/')
        i++;
    return i < n && s[i] == '>' ? i + 1 : 0;
}
static void mdd_inline(MdDoc *d, const char *s, size_t n, int f, int depth)
{
    size_t i = 0, plain = 0;
#define MD_FLUSH(to) mdd_run(d, s + plain, (to) - plain, f)
    while (i < n)
    {
        char c = s[i];
        if (c == '\\' && i + 1 < n && strchr("\\`*_{}[]()#+-.!|~>", s[i + 1]))
        {
            MD_FLUSH(i);
            plain = i + 1;
            i += 2;
            continue;
        }
        if (c == '<')
        { /* the line breaks models write into table cells; other tags stay text */
            size_t bl = mdd_br_tag(s + i, n - i);
            if (bl)
            {
                MD_FLUSH(i);
                mdd_br(d);
                i = plain = i + bl;
                continue;
            }
        }
        if (c == '`')
        {
            size_t ml = 1, j;
            while (i + ml < n && s[i + ml] == '`')
                ml++;
            for (j = i + ml; j + ml <= n; j++)
                if (!memcmp(s + j, s + i, ml) && (j + ml == n || s[j + ml] != '`'))
                    break;
            if (j + ml <= n && j > i + ml)
            {
                MD_FLUSH(i);
                mdd_run(d, s + i + ml, j - i - ml, f | MDF_CODE);
                i = plain = j + ml;
                continue;
            }
            i += ml;
            continue;
        }
        if (depth < 6 && (c == '*' || c == '_' || c == '~') && i + 1 < n)
        {
            size_t ml = s[i + 1] == c ? 2 : 1, e;
            int add = c == '~' ? MDF_STRIKE : ml == 2 ? MDF_BOLD : MDF_ITAL;
            if ((c != '~' || ml == 2) && i + ml < n && s[i + ml] != ' ' && (c != '_' || !i || !mdd_isalnum(s[i - 1])))
            {
                char mark[3] = {c, ml == 2 ? c : 0, 0};
                e = mdd_close(s, n, i + ml, mark, ml);
                if (e < n)
                {
                    MD_FLUSH(i);
                    mdd_inline(d, s + i + ml, e - i - ml, f | add, depth + 1);
                    i = plain = e + ml;
                    continue;
                }
            }
            i += ml;
            continue;
        }
        if (c == '[' && depth < 6)
        {
            const char *rb = (const char *)memchr(s + i + 1, ']', n - i - 1);
            if (rb && rb + 1 < s + n && rb[1] == '(')
            {
                const char *u = rb + 2, *rp = (const char *)memchr(u, ')', (size_t)(s + n - u));
                if (rp && mdd_url_ok(u, (size_t)(rp - u)))
                {
                    MD_FLUSH(i);
                    if (d->docx)
                    {
                        d->nlink++;
                        sb_printf(&d->rels, "<Relationship Id=\"rIdL%d\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/hyperlink\" TargetMode=\"External\" Target=\"", d->nlink);
                        {
                            SB keep = d->o;
                            d->o = d->rels;
                            mdd_esc(d, u, (size_t)(rp - u));
                            d->rels = d->o;
                            d->o = keep;
                        }
                        sb_puts(&d->rels, "\"/>");
                        sb_printf(&d->o, "<w:hyperlink r:id=\"rIdL%d\">", d->nlink);
                        sb_puts(&d->o, "<w:r><w:rPr><w:rStyle w:val=\"Hyperlink\"/></w:rPr><w:t xml:space=\"preserve\">");
                        mdd_esc(d, s + i + 1, (size_t)(rb - s - i - 1));
                        sb_puts(&d->o, "</w:t></w:r></w:hyperlink>");
                    }
                    else
                    {
                        sb_puts(&d->o, "<a href=\"");
                        mdd_esc(d, u, (size_t)(rp - u));
                        sb_puts(&d->o, "\">");
                        mdd_inline(d, s + i + 1, (size_t)(rb - s - i - 1), f, depth + 1);
                        sb_puts(&d->o, "</a>");
                    }
                    i = plain = (size_t)(rp - s) + 1;
                    continue;
                }
            }
        }
        i++;
    }
    MD_FLUSH(n);
#undef MD_FLUSH
}

/* ---------- blocks ---------- */
static void mdd_para(MdDoc *d, const char *style, const char *extra)
{
    sb_puts(&d->o, "<w:p><w:pPr>");
    if (style)
        sb_printf(&d->o, "<w:pStyle w:val=\"%s\"/>", style);
    if (extra)
        sb_puts(&d->o, extra);
    sb_puts(&d->o, "</w:pPr>");
}
static void mdd_heading(MdDoc *d, int level, const char *s, size_t n)
{
    if (d->docx)
    {
        char st[16];
        snprintf(st, sizeof st, "Heading%d", level > 4 ? 4 : level);
        mdd_para(d, st, NULL);
        mdd_inline(d, s, n, 0, 0);
        sb_puts(&d->o, "</w:p>");
        return;
    }
    sb_printf(&d->o, "<h%d>", level);
    mdd_inline(d, s, n, 0, 0);
    sb_printf(&d->o, "</h%d>\n", level);
}
/* closes lists deeper than `keep` levels */
static void mdd_lists_close(MdDoc *d, int keep)
{
    while (d->ndepth > keep)
    {
        d->ndepth--;
        if (!d->docx)
            sb_puts(&d->o, d->ord[d->ndepth] ? "</li></ol>\n" : "</li></ul>\n");
    }
}
static void mdd_item(MdDoc *d, int indent, int ordered, int start, const char *s, size_t n)
{
    int lv = 0;
    while (lv < d->ndepth && indent >= d->ind[lv] + 2)
        lv++;
    if (lv > 8)
        lv = 8;
    mdd_lists_close(d, lv + 1);
    if (d->ndepth == lv + 1 && d->ord[lv] != ordered)
        mdd_lists_close(d, lv);
    if (d->ndepth <= lv)
    {
        lv = d->ndepth;
        d->ind[lv] = indent;
        d->ord[lv] = ordered;
        d->ndepth = lv + 1;
        d->numid[lv] = 1;
        if (ordered && d->docx)
        {
            d->numid[lv] = ++d->nnum + 1;
            sb_printf(&d->nums, "<w:num w:numId=\"%d\"><w:abstractNumId w:val=\"1\"/>", d->numid[lv]);
            sb_printf(&d->nums, "<w:lvlOverride w:ilvl=\"%d\"><w:startOverride w:val=\"%d\"/></w:lvlOverride></w:num>", lv, start);
        }
        if (!d->docx)
        {
            if (ordered && start != 1)
                sb_printf(&d->o, "<ol start=\"%d\"><li>", start);
            else
                sb_puts(&d->o, ordered ? "<ol><li>" : "<ul><li>");
        }
    }
    else if (!d->docx)
        sb_puts(&d->o, "</li>\n<li>");
    if (d->docx)
    {
        char num[120];
        snprintf(num, sizeof num, "<w:numPr><w:ilvl w:val=\"%d\"/><w:numId w:val=\"%d\"/></w:numPr>", lv, d->numid[lv]);
        mdd_para(d, "ListParagraph", num);
        mdd_inline(d, s, n, 0, 0);
        sb_puts(&d->o, "</w:p>");
    }
    else
        mdd_inline(d, s, n, 0, 0);
}
static void mdd_code(MdDoc *d, const char *s, size_t n)
{
    if (!d->docx)
    {
        sb_puts(&d->o, "<pre style=\"font-family:Consolas,monospace;background:#f3f3f3;padding:6px\">");
        mdd_esc(d, s, n);
        sb_puts(&d->o, "</pre>\n");
        return;
    }
    for (size_t a = 0;;)
    {
        size_t e = a;
        while (e < n && s[e] != '\n')
            e++;
        mdd_para(d, "Code", NULL);
        mdd_run(d, s + a, e - a, 0);
        sb_puts(&d->o, "</w:p>");
        if (e >= n)
            break;
        a = e + 1;
    }
}
static int mdd_blank(const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (s[i] != ' ' && s[i] != '\t')
            return 0;
    return 1;
}
/* a table's |---|:--:| line */
static int mdd_sep_row(const char *s, size_t n)
{
    int dash = 0, bar = 0;
    for (size_t i = 0; i < n; i++)
    {
        if (s[i] == '-')
            dash = 1;
        else if (s[i] == '|')
            bar = 1;
        else if (s[i] != ':' && s[i] != ' ' && s[i] != '\t')
            return 0;
    }
    return dash && bar;
}
static void mdd_row(MdDoc *d, const char *s, size_t n, int head)
{
    size_t i = 0, a;
    while (i < n && (s[i] == ' ' || s[i] == '\t'))
        i++;
    while (n > i && (s[n - 1] == ' ' || s[n - 1] == '\t'))
        n--;
    if (i < n && s[i] == '|')
        i++;
    if (n > i && s[n - 1] == '|' && !(n > 1 && s[n - 2] == '\\'))
        n--;
    sb_puts(&d->o, d->docx ? "<w:tr>" : "<tr>");
    for (a = i;; i++)
    {
        if (i < n && s[i] == '\\')
        {
            i++;
            continue;
        }
        if (i < n && s[i] == '`')
        {
            const char *e = (const char *)memchr(s + i + 1, '`', n - i - 1);
            if (e)
                i = (size_t)(e - s);
            continue;
        }
        if (i >= n || s[i] == '|')
        {
            size_t x = a, y = i > n ? n : i;
            while (x < y && s[x] == ' ')
                x++;
            while (y > x && s[y - 1] == ' ')
                y--;
            if (d->docx)
            {
                sb_puts(&d->o, "<w:tc><w:tcPr><w:tcW w:w=\"0\" w:type=\"auto\"/></w:tcPr><w:p>");
                mdd_inline(d, s + x, y - x, head ? MDF_BOLD : 0, 0);
                sb_puts(&d->o, "</w:p></w:tc>");
            }
            else
            {
                sb_puts(&d->o, head ? "<th style=\"border:1px solid #999;padding:3px 8px;text-align:left\">" : "<td style=\"border:1px solid #999;padding:3px 8px\">");
                mdd_inline(d, s + x, y - x, 0, 0);
                sb_puts(&d->o, head ? "</th>" : "</td>");
            }
            if (i >= n)
                break;
            a = i + 1;
        }
    }
    sb_puts(&d->o, d->docx ? "</w:tr>" : "</tr>\n");
}
/* the number of cells of a table's header line (bars inside code spans or escaped do not count) */
static int mdd_cols(const char *s, size_t n)
{
    int c = 1;
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t'))
        n--;
    for (size_t i = 0; i < n; i++)
    {
        if (s[i] == '\\')
            i++;
        else if (s[i] == '`')
        {
            const char *e = (const char *)memchr(s + i + 1, '`', n - i - 1);
            if (e)
                i = (size_t)(e - s);
        }
        else if (s[i] == '|' && i && i + 1 < n)
            c++;
    }
    return c;
}
/* the line at s[*p] without its end; moves *p past it */
static const char *mdd_line(const char *s, size_t n, size_t *p, size_t *len)
{
    size_t a = *p, e = a;
    while (e < n && s[e] != '\n')
        e++;
    *p = e < n ? e + 1 : e;
    if (e > a && s[e - 1] == '\r')
        e--;
    *len = e - a;
    return s + a;
}
static int mdd_list_mark(const char *l, size_t n, int *indent, int *ordered, int *start, size_t *text)
{
    size_t i = 0;
    *indent = 0;
    for (; i < n && (l[i] == ' ' || l[i] == '\t'); i++)
        *indent += l[i] == '\t' ? 4 : 1;
    *ordered = 0;
    *start = 1;
    if (i + 1 < n && strchr("-*+", l[i]) && l[i + 1] == ' ')
        i += 2;
    else
    {
        size_t j = i;
        int v = 0;
        while (j < n && j - i < 6 && l[j] >= '0' && l[j] <= '9')
            v = v * 10 + l[j++] - '0';
        if (j == i || j + 1 >= n || (l[j] != '.' && l[j] != ')') || l[j + 1] != ' ')
            return 0;
        *ordered = 1;
        *start = v;
        i = j + 2;
    }
    *text = i;
    return 1;
}
/* adds the markdown text s to the document */
static void mdd_add(MdDoc *d, const char *s)
{
    size_t n = strlen(s), p = 0;
    int in_par = 0, quote = 0;
#define MD_END_PAR()                                               \
    do                                                             \
    {                                                              \
        if (in_par)                                                \
            sb_puts(&d->o, d->docx ? "</w:p>" : quote ? "</blockquote>\n" : "</p>\n"); \
        in_par = 0;                                                \
    } while (0)
    while (p < n)
    {
        size_t len, q, text;
        const char *l = mdd_line(s, n, &p, &len), *t = l;
        size_t tl = len;
        int indent, ordered, start, h = 0;
        while (tl && (*t == ' ' || *t == '\t'))
            t++, tl--;
        if (!tl)
        {
            MD_END_PAR();
            continue;
        }
        if (tl >= 3 && (!memcmp(t, "```", 3) || !memcmp(t, "~~~", 3)))
        { /* fenced code: to the next line that starts with the same fence, or the end */
            SB code = {0};
            size_t fl = 3, lead = len - tl;
            int first = 1;
            while (fl < tl && t[fl] == t[0])
                fl++;
            MD_END_PAR();
            mdd_lists_close(d, 0);
            while (p < n)
            {
                size_t cl, k = 0, m = 0;
                const char *c = mdd_line(s, n, &p, &cl);
                while (k < cl && (c[k] == ' ' || c[k] == '\t'))
                    k++;
                while (k + m < cl && c[k + m] == t[0])
                    m++;
                if (m >= fl && mdd_blank(c + k + m, cl - k - m))
                    break;
                for (k = 0; k < cl && k < lead && c[k] == ' '; k++)
                    ;
                if (!first)
                    sb_putc(&code, '\n');
                sb_add(&code, c + k, cl - k);
                first = 0;
            }
            mdd_code(d, sbs(&code), code.n);
            free(code.p);
            continue;
        }
        while (h < 6 && (size_t)h < tl && t[h] == '#')
            h++;
        if (h && (size_t)h < tl && t[h] == ' ')
        {
            MD_END_PAR();
            mdd_lists_close(d, 0);
            mdd_heading(d, h, t + h + 1, tl - h - 1);
            continue;
        }
        if (tl >= 3 && (t[0] == '-' || t[0] == '*' || t[0] == '_'))
        {
            size_t c = 0, k;
            for (k = 0; k < tl && (t[k] == t[0] || t[k] == ' '); k++)
                c += t[k] == t[0];
            if (k == tl && c >= 3)
            {
                MD_END_PAR();
                mdd_lists_close(d, 0);
                sb_puts(&d->o, d->docx ? "<w:p><w:pPr><w:pBdr><w:bottom w:val=\"single\" w:sz=\"6\" w:space=\"1\" w:color=\"999999\"/></w:pBdr></w:pPr></w:p>" : "<hr>\n");
                continue;
            }
        }
        if (memchr(t, '|', tl))
        {
            size_t p2 = p, sl;
            const char *sep = p < n ? mdd_line(s, n, &p2, &sl) : NULL;
            if (sep && mdd_sep_row(sep, sl))
            {
                MD_END_PAR();
                mdd_lists_close(d, 0);
                sb_puts(&d->o, d->docx ? "<w:tbl><w:tblPr><w:tblStyle w:val=\"TableGrid\"/><w:tblW w:w=\"0\" w:type=\"auto\"/></w:tblPr>"
                                       : "<table style=\"border-collapse:collapse\">\n");
                if (d->docx)
                { /* the column grid Word requires: the text width (A4, 2 cm margins) shared out */
                    int nc = mdd_cols(t, tl);
                    sb_puts(&d->o, "<w:tblGrid>");
                    for (int c = 0; c < nc; c++)
                        sb_printf(&d->o, "<w:gridCol w:w=\"%d\"/>", 9638 / nc);
                    sb_puts(&d->o, "</w:tblGrid>");
                }
                mdd_row(d, t, tl, 1);
                p = p2;
                for (q = p; q < n; q = p)
                {
                    const char *r = mdd_line(s, n, &q, &sl);
                    if (mdd_blank(r, sl) || !memchr(r, '|', sl))
                        break;
                    mdd_row(d, r, sl, 0);
                    p = q;
                }
                sb_puts(&d->o, d->docx ? "</w:tbl><w:p/>" : "</table>\n");
                continue;
            }
        }
        if (mdd_list_mark(l, len, &indent, &ordered, &start, &text))
        {
            MD_END_PAR();
            mdd_item(d, indent, ordered, start, l + text, len - text);
            continue;
        }
        if (d->ndepth && len > tl)
        { /* an indented line continues the list item */
            if (d->docx)
            {
                mdd_para(d, "ListParagraph", NULL);
                mdd_inline(d, t, tl, 0, 0);
                sb_puts(&d->o, "</w:p>");
            }
            else
            {
                mdd_br(d);
                mdd_inline(d, t, tl, 0, 0);
            }
            continue;
        }
        mdd_lists_close(d, 0);
        {
            int isq = t[0] == '>';
            if (isq)
            {
                t++, tl--;
                if (tl && *t == ' ')
                    t++, tl--;
            }
            if (in_par && isq != quote)
                MD_END_PAR();
            if (!in_par)
            {
                quote = isq;
                if (d->docx)
                    mdd_para(d, isq ? "Quote" : NULL, NULL);
                else
                    sb_puts(&d->o, isq ? "<blockquote style=\"border-left:3px solid #999;margin-left:0;padding-left:8px\">" : "<p>");
                in_par = 1;
            }
            else
                mdd_br(d);
            mdd_inline(d, t, tl, 0, 0);
        }
    }
    MD_END_PAR();
    mdd_lists_close(d, 0);
#undef MD_END_PAR
}

/* the fence that ends a code block still open at the end of md (a reply cut off inside it), so that what is appended
   next is not taken for code; nothing when none is open */
static void mdd_close_fence(const char *md, SB *o)
{
    size_t n = strlen(md), p = 0, fl = 0;
    char f = 0;
    while (p < n)
    {
        size_t len, k = 0, m = 0;
        const char *l = mdd_line(md, n, &p, &len);
        while (k < len && (l[k] == ' ' || l[k] == '\t'))
            k++;
        if (k == len || (f ? l[k] != f : l[k] != '`' && l[k] != '~'))
            continue;
        while (k + m < len && l[k + m] == l[k])
            m++;
        if (!f && m >= 3)
            f = l[k], fl = m;
        else if (f && m >= fl && mdd_blank(l + k + m, len - k - m))
            f = 0;
    }
    for (size_t i = 0; f && i < fl; i++)
        sb_putc(o, f);
    if (f)
        sb_putc(o, '\n');
}

/* ---------- HTML ---------- */
static char *mdd_html(const char *md)
{
    MdDoc d;
    memset(&d, 0, sizeof d);
    mdd_add(&d, md);
    return d.o.p ? d.o.p : xstrdup("");
}

/* ---------- .docx ---------- */
static void zip_le(SB *o, unsigned v, int bytes)
{
    for (int i = 0; i < bytes; i++)
        sb_putc(o, (char)((v >> (8 * i)) & 255));
}
typedef struct
{
    SB z, dir;
    int n;
} ZipW;
static void zip_add(ZipW *w, const char *name, const char *data, size_t len)
{
    unsigned crc = upd_crc32((const unsigned char *)data, len), off = (unsigned)w->z.n;
    size_t nl = strlen(name);
    zip_le(&w->z, 0x04034b50u, 4);
    zip_le(&w->z, 20, 2);
    zip_le(&w->z, 0x0800, 2); /* names are UTF-8 */
    zip_le(&w->z, 0, 2);      /* stored */
    zip_le(&w->z, 0, 2);
    zip_le(&w->z, 0x21, 2); /* 1980-01-01 */
    zip_le(&w->z, crc, 4);
    zip_le(&w->z, (unsigned)len, 4);
    zip_le(&w->z, (unsigned)len, 4);
    zip_le(&w->z, (unsigned)nl, 2);
    zip_le(&w->z, 0, 2);
    sb_add(&w->z, name, nl);
    sb_add(&w->z, data, len);
    zip_le(&w->dir, 0x02014b50u, 4);
    zip_le(&w->dir, 20, 2);
    zip_le(&w->dir, 20, 2);
    zip_le(&w->dir, 0x0800, 2);
    zip_le(&w->dir, 0, 2);
    zip_le(&w->dir, 0, 2);
    zip_le(&w->dir, 0x21, 2);
    zip_le(&w->dir, crc, 4);
    zip_le(&w->dir, (unsigned)len, 4);
    zip_le(&w->dir, (unsigned)len, 4);
    zip_le(&w->dir, (unsigned)nl, 2);
    zip_le(&w->dir, 0, 2);
    zip_le(&w->dir, 0, 2);
    zip_le(&w->dir, 0, 2);
    zip_le(&w->dir, 0, 2);
    zip_le(&w->dir, 0, 4);
    zip_le(&w->dir, off, 4);
    sb_add(&w->dir, name, nl);
    w->n++;
}
static void zip_end(ZipW *w)
{
    unsigned off = (unsigned)w->z.n;
    sb_add(&w->z, w->dir.p, w->dir.n);
    zip_le(&w->z, 0x06054b50u, 4);
    zip_le(&w->z, 0, 2);
    zip_le(&w->z, 0, 2);
    zip_le(&w->z, (unsigned)w->n, 2);
    zip_le(&w->z, (unsigned)w->n, 2);
    zip_le(&w->z, (unsigned)w->dir.n, 4);
    zip_le(&w->z, off, 4);
    zip_le(&w->z, 0, 2);
    free(w->dir.p);
}
#define DX_NS "xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\""
#define DX_XML "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
#define DX_PSTYLE(id, name, ppr, rpr) \
    "<w:style w:type=\"paragraph\" w:styleId=\"" id "\"><w:name w:val=\"" name "\"/><w:basedOn w:val=\"Normal\"/><w:qFormat/>" \
    "<w:pPr>" ppr "</w:pPr><w:rPr>" rpr "</w:rPr></w:style>"
static const char DX_STYLES[] = DX_XML "<w:styles " DX_NS ">"
    "<w:docDefaults><w:rPrDefault><w:rPr><w:rFonts w:ascii=\"Calibri\" w:hAnsi=\"Calibri\" w:cs=\"Calibri\" w:eastAsia=\"Calibri\"/>"
    "<w:sz w:val=\"22\"/></w:rPr></w:rPrDefault><w:pPrDefault><w:pPr><w:spacing w:after=\"120\"/></w:pPr></w:pPrDefault></w:docDefaults>"
    "<w:style w:type=\"paragraph\" w:default=\"1\" w:styleId=\"Normal\"><w:name w:val=\"Normal\"/><w:qFormat/></w:style>"
    DX_PSTYLE("Heading1", "heading 1", "<w:keepNext/><w:spacing w:before=\"240\"/><w:outlineLvl w:val=\"0\"/>", "<w:b/><w:sz w:val=\"32\"/>")
    DX_PSTYLE("Heading2", "heading 2", "<w:keepNext/><w:spacing w:before=\"200\"/><w:outlineLvl w:val=\"1\"/>", "<w:b/><w:sz w:val=\"28\"/>")
    DX_PSTYLE("Heading3", "heading 3", "<w:keepNext/><w:outlineLvl w:val=\"2\"/>", "<w:b/><w:sz w:val=\"24\"/>")
    DX_PSTYLE("Heading4", "heading 4", "<w:keepNext/><w:outlineLvl w:val=\"3\"/>", "<w:b/><w:i/>")
    DX_PSTYLE("ListParagraph", "List Paragraph", "<w:spacing w:after=\"40\"/>", "")
    DX_PSTYLE("Quote", "Quote", "<w:ind w:left=\"567\"/>", "<w:i/><w:color w:val=\"555555\"/>")
    DX_PSTYLE("Code", "Code", "<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"F3F3F3\"/><w:spacing w:after=\"0\"/>",
              "<w:rFonts w:ascii=\"Consolas\" w:hAnsi=\"Consolas\" w:cs=\"Consolas\"/><w:noProof/><w:sz w:val=\"19\"/>")
    "<w:style w:type=\"character\" w:styleId=\"CodeChar\"><w:name w:val=\"Code Char\"/><w:rPr>"
    "<w:rFonts w:ascii=\"Consolas\" w:hAnsi=\"Consolas\" w:cs=\"Consolas\"/><w:noProof/></w:rPr></w:style>"
    "<w:style w:type=\"character\" w:styleId=\"Hyperlink\"><w:name w:val=\"Hyperlink\"/><w:rPr><w:color w:val=\"0563C1\"/><w:u w:val=\"single\"/></w:rPr></w:style>"
    "<w:style w:type=\"table\" w:styleId=\"TableGrid\"><w:name w:val=\"Table Grid\"/><w:tblPr><w:tblBorders>"
    "<w:top w:val=\"single\" w:sz=\"4\" w:color=\"999999\"/><w:left w:val=\"single\" w:sz=\"4\" w:color=\"999999\"/>"
    "<w:bottom w:val=\"single\" w:sz=\"4\" w:color=\"999999\"/><w:right w:val=\"single\" w:sz=\"4\" w:color=\"999999\"/>"
    "<w:insideH w:val=\"single\" w:sz=\"4\" w:color=\"999999\"/><w:insideV w:val=\"single\" w:sz=\"4\" w:color=\"999999\"/>"
    "</w:tblBorders></w:tblPr></w:style></w:styles>";
/* the document as .docx bytes (*len); the caller frees it. d is emptied */
static char *mdd_docx(MdDoc *d, size_t *len)
{
    ZipW w;
    SB doc = {0}, rels = {0}, num = {0};
    static const char TYPES[] = DX_XML "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
        "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
        "<Override PartName=\"/word/document.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>"
        "<Override PartName=\"/word/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml\"/>"
        "<Override PartName=\"/word/numbering.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.numbering+xml\"/>"
        "</Types>";
    static const char ROOTRELS[] = DX_XML "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"word/document.xml\"/>"
        "</Relationships>";
    memset(&w, 0, sizeof w);
    sb_puts(&doc, DX_XML "<w:document " DX_NS " xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\"><w:body>");
    sb_add(&doc, sbs(&d->o), d->o.n);
    sb_puts(&doc, "<w:sectPr><w:pgSz w:w=\"11906\" w:h=\"16838\"/><w:pgMar w:top=\"1134\" w:right=\"1134\" w:bottom=\"1134\" w:left=\"1134\" w:header=\"708\" w:footer=\"708\" w:gutter=\"0\"/></w:sectPr></w:body></w:document>");
    sb_puts(&rels, DX_XML "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/>"
        "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/numbering\" Target=\"numbering.xml\"/>");
    sb_add(&rels, sbs(&d->rels), d->rels.n);
    sb_puts(&rels, "</Relationships>");
    sb_puts(&num, DX_XML "<w:numbering " DX_NS ">");
    for (int a = 0; a < 2; a++)
    {
        sb_printf(&num, "<w:abstractNum w:abstractNumId=\"%d\">", a);
        for (int lv = 0; lv < 9; lv++)
        {
            sb_printf(&num, "<w:lvl w:ilvl=\"%d\"><w:start w:val=\"1\"/><w:numFmt w:val=\"%s\"/><w:lvlText w:val=\"", lv, a ? "decimal" : "bullet");
            if (a)
                sb_printf(&num, "%%%d.", lv + 1);
            else
                sb_puts(&num, "\xE2\x80\xA2");
            sb_printf(&num, "\"/><w:pPr><w:ind w:left=\"%d\" w:hanging=\"360\"/></w:pPr></w:lvl>", 720 + lv * 360);
        }
        sb_puts(&num, "</w:abstractNum>");
    }
    sb_puts(&num, "<w:num w:numId=\"1\"><w:abstractNumId w:val=\"0\"/></w:num>");
    sb_add(&num, sbs(&d->nums), d->nums.n);
    sb_puts(&num, "</w:numbering>");
    zip_add(&w, "[Content_Types].xml", TYPES, sizeof TYPES - 1);
    zip_add(&w, "_rels/.rels", ROOTRELS, sizeof ROOTRELS - 1);
    zip_add(&w, "word/document.xml", doc.p, doc.n);
    zip_add(&w, "word/_rels/document.xml.rels", rels.p, rels.n);
    zip_add(&w, "word/styles.xml", DX_STYLES, sizeof DX_STYLES - 1);
    zip_add(&w, "word/numbering.xml", num.p, num.n);
    zip_end(&w);
    free(doc.p);
    free(rels.p);
    free(num.p);
    free(d->o.p);
    free(d->rels.p);
    free(d->nums.p);
    memset(d, 0, sizeof *d);
    *len = w.z.n;
    return w.z.p;
}

#endif /* LLAMAC_MD_DOC_H */
