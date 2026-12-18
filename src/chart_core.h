/* chart_core.h - charts from a ```chart block in a reply (portable): the JSON spec -> a layout of drawing ops in
   pixels. chartview.h draws the ops with GDI and puts the picture into the chat. Needs util.h and json.h. */
#ifndef LLAMAC_CHART_CORE_H
#define LLAMAC_CHART_CORE_H

#define CH_MAXS 8    /* series: one palette slot each, never cycled */
#define CH_MAXC 500 /* categories */

enum
{
    CH_BAR,
    CH_LINE,
    CH_PIE
};

typedef struct
{
    char *name;
    double *y; /* NaN: a gap */
    int n;
} ChSeries;

typedef struct
{
    int type, stacked;
    char *title, *subtitle, *xlabel, *ylabel, *unit;
    char **cat;
    int ncat;
    ChSeries s[CH_MAXS];
    int ns;
} ChSpec;

static void ch_free(ChSpec *c)
{
    free(c->title);
    free(c->subtitle);
    free(c->xlabel);
    free(c->ylabel);
    free(c->unit);
    for (int i = 0; i < c->ncat; i++)
        free(c->cat[i]);
    free(c->cat);
    for (int i = 0; i < c->ns; i++)
    {
        free(c->s[i].name);
        free(c->s[i].y);
    }
    memset(c, 0, sizeof *c);
}

/* the first key of names[] that o has */
static J *ch_key(J *o, const char *const *names)
{
    for (; *names; names++)
    {
        J *v = j_get(o, *names);
        if (v)
            return v;
    }
    return NULL;
}
static int ch_count(J *a)
{
    int n = 0;
    if (a && a->t == J_ARR)
        for (J *c = a->child; c; c = c->next)
            n++;
    return n;
}
/* 1 number, 2 null (a gap), 0 not a number. Numeric strings count ("12.5"), as models write them. */
static int ch_val(J *v, double *out)
{
    if (!v || v->t == J_NULL)
    {
        *out = NAN;
        return 2;
    }
    if (v->t == J_NUM && isfinite(v->num))
    {
        *out = v->num;
        return 1;
    }
    if (v->t == J_STR && v->str[0])
    {
        char *e;
        double d = strtod(v->str, &e);
        while (*e == ' ')
            e++;
        if (!*e && isfinite(d))
        {
            *out = d;
            return 1;
        }
    }
    return 0;
}
static char *ch_text(J *v)
{
    char b[64];
    if (!v)
        return NULL;
    if (v->t == J_STR)
        return xstrdup(v->str);
    if (v->t == J_NUM)
    {
        snprintf(b, sizeof b, "%g", v->num);
        return xstrdup(b);
    }
    return NULL;
}

static const char *const CH_K_LABELS[] = {"labels", "categories", "x", NULL};
static const char *const CH_K_VALUES[] = {"values", "data", "y", NULL};
static const char *const CH_K_NAME[] = {"name", "label", NULL};
static const char *const CH_K_TYPE[] = {"type", "kind", NULL};
static const char *const CH_K_XLABEL[] = {"x_label", "xlabel", "x_title", NULL};
static const char *const CH_K_YLABEL[] = {"y_label", "ylabel", "y_title", NULL};
static const char *const CH_K_SUBTITLE[] = {"subtitle", "description", NULL};
#define CH_PI 3.14159265358979323846

/* one series from an array of numbers */
static int ch_series(ChSpec *c, J *name, J *vals, char *err, size_t errn)
{
    ChSeries *s;
    int n = ch_count(vals), i = 0;
    if (c->ns == CH_MAXS)
    {
        snprintf(err, errn, "more than %d series", CH_MAXS);
        return 0;
    }
    if (!n)
    {
        snprintf(err, errn, "series %d has no values", c->ns + 1);
        return 0;
    }
    if (n > CH_MAXC)
    {
        snprintf(err, errn, "series %d has too many values (%d)", c->ns + 1, n);
        return 0;
    }
    s = &c->s[c->ns++];
    s->name = ch_text(name);
    s->n = n;
    s->y = (double *)malloc((size_t)n * sizeof(double));
    for (J *v = vals->child; v; v = v->next, i++)
        if (!ch_val(v, &s->y[i]))
        {
            snprintf(err, errn, "series %d, value %d is not a number", c->ns, i + 1);
            return 0;
        }
    return 1;
}

/* Parse the body of a ```chart block. Lenient about the shape (models write several): {"type", "title", "labels",
   "series": [{"name", "values"}]}, a single "values" array, Chart.js ({"data": {"labels", "datasets": [{"label",
   "data"}]}, "options": {"plugins": {"title": {"text"}}}}). 1 = ok; 0 = err says why (shown under the code). */
static int ch_parse(const char *src, size_t n, ChSpec *c, char *err, size_t errn)
{
    static const char *const k_series[] = {"series", "datasets", NULL};
    char *txt = xstrndup(src, n);
    J *root = json_parse_strict(txt), *o, *t, *sv, *lab;
    const char *ty;
    int ok = 0;
    free(txt);
    memset(c, 0, sizeof *c);
    err[0] = 0;
    if (!root || root->t != J_OBJ)
    {
        snprintf(err, errn, "not a JSON object");
        goto done;
    }
    o = root;
    t = j_get(root, "data");
    if (t && t->t == J_OBJ) /* Chart.js: labels and datasets one level down */
        o = t;
    ty = j_str(ch_key(root, CH_K_TYPE));
    if (!ty || !strcmp(ty, "bar") || !strcmp(ty, "column") || !strcmp(ty, "columns") || !strcmp(ty, "stacked_bar"))
        c->type = CH_BAR;
    else if (!strcmp(ty, "line") || !strcmp(ty, "area"))
        c->type = CH_LINE;
    else if (!strcmp(ty, "pie") || !strcmp(ty, "donut") || !strcmp(ty, "doughnut"))
        c->type = CH_PIE;
    else
    {
        snprintf(err, errn, "unknown type \"%.40s\" (bar, line or pie)", ty);
        goto done;
    }
    t = j_get(root, "stacked");
    c->stacked = c->type == CH_BAR && ((t && t->t == J_BOOL && t->num != 0) || (ty && !strcmp(ty, "stacked_bar")));
    c->title = ch_text(j_get(root, "title"));
    if (!c->title) /* Chart.js options.plugins.title.text */
        c->title = ch_text(j_get(j_get(j_get(j_get(root, "options"), "plugins"), "title"), "text"));
    c->subtitle = ch_text(ch_key(root, CH_K_SUBTITLE));
    c->xlabel = ch_text(ch_key(root, CH_K_XLABEL));
    c->ylabel = ch_text(ch_key(root, CH_K_YLABEL));
    c->unit = ch_text(j_get(root, "unit"));
    if (c->unit && strlen(c->unit) > 4)
    { /* a long "unit" is an axis title */
        if (!c->ylabel)
            c->ylabel = c->unit;
        else
            free(c->unit);
        c->unit = NULL;
    }

    lab = ch_key(o, CH_K_LABELS);
    if (lab && lab->t == J_ARR)
    {
        int nl = ch_count(lab), i = 0;
        if (nl > CH_MAXC)
        {
            snprintf(err, errn, "too many labels (%d)", nl);
            goto done;
        }
        c->cat = (char **)calloc((size_t)(nl ? nl : 1), sizeof(char *));
        for (J *v = lab->child; v; v = v->next)
        {
            char *t = ch_text(v);
            c->cat[i++] = t ? t : xstrdup("");
        }
        c->ncat = nl;
    }

    sv = ch_key(o, k_series);
    if (!sv)
        sv = ch_key(o, CH_K_VALUES);
    if (sv && sv->t == J_ARR && sv->child && sv->child->t == J_OBJ && j_get(sv->child, "value") && !c->ncat)
    { /* one value per object: [{"label": "A", "value": 30}, ...] - the labels come with them */
        int nl = ch_count(sv), i = 0;
        J *vals = (J *)calloc(1, sizeof(J));
        J **tail = &vals->child;
        if (nl > CH_MAXC)
        {
            free(vals);
            snprintf(err, errn, "too many values (%d)", nl);
            goto done;
        }
        vals->t = J_ARR;
        c->cat = (char **)calloc((size_t)nl, sizeof(char *));
        for (J *x = sv->child; x; x = x->next)
        {
            char *t = ch_text(ch_key(x, CH_K_NAME));
            J *v = j_get(x, "value"), *cp = (J *)calloc(1, sizeof(J));
            c->cat[i++] = t ? t : xstrdup("");
            if (v)
            {
                cp->t = v->t;
                cp->num = v->num;
                cp->str = v->str ? xstrdup(v->str) : NULL;
            }
            *tail = cp;
            tail = &cp->next;
        }
        c->ncat = nl;
        i = ch_series(c, NULL, vals, err, errn);
        j_free(vals);
        if (!i)
            goto done;
    }
    else if (sv && sv->t == J_ARR && sv->child && sv->child->t == J_OBJ)
    {
        for (J *s = sv->child; s; s = s->next)
        {
            J *v = ch_key(s, CH_K_VALUES);
            if (!v || v->t != J_ARR)
            {
                snprintf(err, errn, "series %d has no \"values\" array", c->ns + 1);
                goto done;
            }
            if (!ch_series(c, ch_key(s, CH_K_NAME), v, err, errn))
                goto done;
        }
    }
    else if (sv && sv->t == J_ARR)
    {
        if (!ch_series(c, ch_key(root, CH_K_NAME), sv, err, errn))
            goto done;
    }
    else
    {
        snprintf(err, errn, "no \"series\" or \"values\"");
        goto done;
    }

    {
        int n0 = c->s[0].n;
        if (c->ncat && c->ncat != n0)
        {
            snprintf(err, errn, "%d labels but %d values", c->ncat, n0);
            goto done;
        }
        for (int i = 1; i < c->ns; i++)
            if (c->s[i].n != n0)
            {
                snprintf(err, errn, "series 1 has %d values, series %d has %d", n0, i + 1, c->s[i].n);
                goto done;
            }
        if (!c->ncat)
        { /* no labels: 1, 2, 3 ... */
            c->cat = (char **)calloc((size_t)n0, sizeof(char *));
            for (int i = 0; i < n0; i++)
            {
                char b[16];
                snprintf(b, sizeof b, "%d", i + 1);
                c->cat[i] = xstrdup(b);
            }
            c->ncat = n0;
        }
    }
    if (c->type == CH_PIE)
    {
        double sum = 0;
        if (c->ns != 1)
        {
            snprintf(err, errn, "a pie takes one series, not %d", c->ns);
            goto done;
        }
        for (int i = 0; i < c->s[0].n; i++)
        {
            double v = c->s[0].y[i];
            if (isnan(v))
                c->s[0].y[i] = 0;
            else if (v < 0)
            {
                snprintf(err, errn, "a pie cannot show a negative value (%g)", v);
                goto done;
            }
            else
                sum += v;
        }
        if (sum <= 0)
        {
            snprintf(err, errn, "the pie values add up to 0");
            goto done;
        }
    }
    ok = 1;
done:
    j_free(root);
    if (!ok)
        ch_free(c);
    return ok;
}

/* ---------- numbers ---------- */

/* a 1-2-5 step near x (Heckbert's nice numbers) */
static double ch_nice(double x, int round)
{
    double e = floor(log10(x)), f = x / pow(10, e), nf;
    if (round)
        nf = f < 1.5 ? 1 : f < 3 ? 2
                       : f < 7   ? 5
                                 : 10;
    else
        nf = f <= 1 ? 1 : f <= 2 ? 2
                      : f <= 5   ? 5
                                 : 10;
    return nf * pow(10, e);
}
/* ticks covering [lo, hi]: *t0 + k * *step, k = 0 .. *nt - 1 */
static void ch_ticks(double lo, double hi, int maxt, double *t0, double *step, int *nt)
{
    double r, st, a, b;
    if (maxt < 2)
        maxt = 2;
    if (!(hi > lo))
    {
        double d = fabs(lo) > 0 ? fabs(lo) * 0.5 : 1;
        lo -= d;
        hi += d;
    }
    r = ch_nice(hi - lo, 0);
    st = ch_nice(r / (maxt - 1), 1);
    a = floor(lo / st + 1e-9) * st;
    b = ceil(hi / st - 1e-9) * st;
    *t0 = a;
    *step = st;
    *nt = (int)floor((b - a) / st + 0.5) + 1;
}
/* "1,250", "12.5K", "3.2M"; decimals as the step needs */
static void ch_fmt(double v, double step, int compact, char *b, size_t bn)
{
    const char *suf = "";
    double d = v, s = step;
    int dec;
    if (compact)
    {
        double m = fabs(compact == 3 ? 1e9 : compact == 2 ? 1e6
                                                           : 1e3);
        suf = compact == 3 ? "B" : compact == 2 ? "M"
                                                : "K";
        d = v / m;
        s = step / m;
    }
    dec = s > 0 && s < 1 ? (int)ceil(-log10(s) - 1e-9) : 0;
    if (dec > 6)
        dec = 6;
    if (fabs(d) < 1e-12)
        d = 0;
    if (!compact && dec == 0 && fabs(d) >= 1000)
    { /* thousands separator */
        char t[48];
        int k = snprintf(t, sizeof t, "%.0f", fabs(d)), lead = k % 3;
        size_t j = 0;
        if (d < 0 && j + 1 < bn)
            b[j++] = '-';
        for (int i = 0; i < k && j + 2 < bn; i++)
        {
            if (i && (i - lead) % 3 == 0)
                b[j++] = ',';
            b[j++] = t[i];
        }
        b[j] = 0;
        return;
    }
    snprintf(b, bn, "%.*f%s", dec, d, suf);
}
/* the compact unit an axis reaching m uses: 0 none, 1 K, 2 M, 3 B */
static int ch_compact(double m)
{
    m = fabs(m);
    return m >= 1e9 ? 3 : m >= 1e6 ? 2
                      : m >= 1e4   ? 1
                                   : 0;
}
/* a data value as a label: up to 2 decimals, trailing zeros dropped */
static void ch_fmt_val(double v, char *b, size_t bn)
{
    int c = ch_compact(v);
    char *p;
    if (c)
    {
        double m = c == 3 ? 1e9 : c == 2 ? 1e6
                                         : 1e3;
        snprintf(b, bn, "%.1f%s", v / m, c == 3 ? "B" : c == 2 ? "M"
                                                                : "K");
        p = strchr(b, '.');
        if (p && p[1] == '0')
            memmove(p, p + 2, strlen(p + 2) + 1);
        return;
    }
    snprintf(b, bn, "%.2f", v);
    p = b + strlen(b) - 1;
    while (p > b && *p == '0')
        *p-- = 0;
    if (*p == '.')
        *p = 0;
    if (!strcmp(b, "-0"))
        strcpy(b, "0");
}

/* ---------- layout ---------- */

enum
{
    CO_RECT,  /* x y w h; flag 1: round the top (the data end), 2: round the bottom */
    CO_LINE,  /* x y -> x2 y2, width w */
    CO_DOT,   /* centre x y, radius w; ring h > 0: a surface ring of that width around it */
    CO_WEDGE, /* centre x y, radius w, angles x2 -> y2 (radians, clockwise from 12 o'clock) */
    CO_PATH,  /* pts[np] (x, y pairs); flag 0: a line of width w, 1: a wash fill fading down to y2 */
    CO_TEXT   /* anchor x, top y, text t; flag: 0 left 1 centre 2 right, + CF_BIG (the title font) */
};
#define CF_BIG 4
enum
{
    CR_FG,
    CR_DIM,
    CR_GRID,
    CR_AXIS,
    CR_BG,
    CR_S0 = 8 /* + series / slice slot */
};
typedef struct
{
    int k, role, flag, np;
    double x, y, w, h, x2, y2;
    double *pts;
    char *t;
} ChOp;
typedef struct
{
    ChOp *op;
    int n, cap;
    double W, H; /* W as asked, H from the layout */
} ChOps;
/* text width in pixels; big = the title font */
typedef double (*ChMeasure)(void *ctx, const char *s, int big);
typedef struct
{
    double u, lh, bh; /* u: pixels per 1/96 inch; lh / bh: line height of the text / title font */
    ChMeasure tw;
    void *ctx;
} ChFont;

static void ch_ops_free(ChOps *o)
{
    for (int i = 0; i < o->n; i++)
    {
        free(o->op[i].t);
        free(o->op[i].pts);
    }
    free(o->op);
    memset(o, 0, sizeof *o);
}
static ChOp *ch_op(ChOps *o, int k, int role)
{
    ChOp *p;
    if (o->n == o->cap)
    {
        o->cap = o->cap ? o->cap * 2 : 64;
        o->op = (ChOp *)realloc(o->op, (size_t)o->cap * sizeof(ChOp));
    }
    p = &o->op[o->n++];
    memset(p, 0, sizeof *p);
    p->k = k;
    p->role = role;
    return p;
}
static void ch_rect(ChOps *o, double x, double y, double w, double h, int role, int flag)
{
    ChOp *p = ch_op(o, CO_RECT, role);
    p->x = x, p->y = y, p->w = w, p->h = h, p->flag = flag;
}
static void ch_line(ChOps *o, double x, double y, double x2, double y2, double w, int role)
{
    ChOp *p = ch_op(o, CO_LINE, role);
    p->x = x, p->y = y, p->x2 = x2, p->y2 = y2, p->w = w;
}
static void ch_dot(ChOps *o, double x, double y, double r, double ring, int role)
{
    ChOp *p = ch_op(o, CO_DOT, role);
    p->x = x, p->y = y, p->w = r, p->h = ring;
}
static void ch_text_op(ChOps *o, double x, double y, const char *t, int flag, int role)
{
    ChOp *p = ch_op(o, CO_TEXT, role);
    p->x = x, p->y = y, p->t = xstrdup(t), p->flag = flag;
}
/* at most max characters (UTF-8), "…" for the rest */
static char *ch_clip(const char *s, int max)
{
    const unsigned char *p = (const unsigned char *)s;
    int n = 0;
    while (*p && n < max)
    {
        p++;
        while ((*p & 0xC0) == 0x80)
            p++;
        n++;
    }
    if (!*p)
        return xstrdup(s);
    {
        size_t k = (size_t)((const char *)p - s);
        char *r = (char *)malloc(k + 4);
        memcpy(r, s, k);
        memcpy(r + k, "\xE2\x80\xA6", 4);
        return r;
    }
}
/* the value as a label, with the unit ("%" sticks to the number, others after a space) */
static void ch_val_text(const ChSpec *c, double v, char *b, size_t bn)
{
    size_t n;
    ch_fmt_val(v, b, bn);
    n = strlen(b);
    if (c->unit && c->unit[0])
        snprintf(b + n, bn - n, "%s%s", strcmp(c->unit, "%") ? " " : "", c->unit);
}
static const char *ch_sname(const ChSpec *c, int i, char *b, size_t bn)
{
    if (c->s[i].name && c->s[i].name[0])
        return c->s[i].name;
    snprintf(b, bn, "Series %d", i + 1);
    return b;
}

/* legend rows (dot + name) across width W from y; returns the height used */
static double ch_legend(ChOps *o, const ChSpec *c, const ChFont *f, double W, double y)
{
    double x = 0, r = 4 * f->u, gap = 7 * f->u, sep = 20 * f->u, h = f->lh, row = f->lh * 1.3;
    char b[16];
    for (int i = 0; i < c->ns; i++)
    {
        const char *nm = ch_sname(c, i, b, sizeof b);
        double w = 2 * r + gap + f->tw(f->ctx, nm, 0);
        if (x > 0 && x + w > W)
        {
            x = 0;
            y += row;
            h += row;
        }
        ch_dot(o, x + r, y + f->lh / 2, r, 0, CR_S0 + i);
        ch_text_op(o, x + 2 * r + gap, y, nm, 0, CR_DIM);
        x += w + sep;
    }
    return h;
}

/* the pie, drawn as a donut: the total in the hole, a legend with value and share beside it (below when narrow) */
static void ch_layout_pie(ChOps *o, const ChSpec *c, const ChFont *f, double W, double top)
{
    const ChSeries *s = &c->s[0];
    double u = f->u, sum = 0, D, r, ri, cx, cy, a = 0, vals[CH_MAXS], namew = 0, valw = 0, pctw = 0, lw, lx, ly, row = f->lh * 1.55;
    const char *names[CH_MAXS];
    char vt[CH_MAXS][48], pt[CH_MAXS][16], b[64];
    int n = s->n, k, below, pct_unit = c->unit && !strcmp(c->unit, "%");
    for (int i = 0; i < n; i++)
        sum += s->y[i];
    /* more than 8 slices: the first 7 and "Other" (a 9th colour would be generated: never) */
    k = n > CH_MAXS ? CH_MAXS : n;
    for (int i = 0; i < k; i++)
    {
        vals[i] = s->y[i];
        names[i] = c->cat[i];
    }
    if (n > CH_MAXS)
    {
        vals[CH_MAXS - 1] = 0;
        for (int i = CH_MAXS - 1; i < n; i++)
            vals[CH_MAXS - 1] += s->y[i];
        names[CH_MAXS - 1] = "Other";
    }
    for (int i = 0; i < k; i++)
    {
        double pct = vals[i] / sum * 100, w;
        ch_val_text(c, vals[i], vt[i], sizeof vt[i]);
        if (pct > 0 && pct < 1)
            snprintf(pt[i], sizeof pt[i], "<1%%");
        else
            snprintf(pt[i], sizeof pt[i], "%.0f%%", pct);
        if ((w = f->tw(f->ctx, names[i] ? names[i] : "", 0)) > namew)
            namew = w;
        if (!pct_unit && (w = f->tw(f->ctx, vt[i], 0)) > valw)
            valw = w;
        if ((w = f->tw(f->ctx, pt[i], 0)) > pctw)
            pctw = w;
    }
    /* values already in % would show twice: then only the share (and no total) */
    lw = 8 * u + 8 * u + namew + 24 * u + (pct_unit ? 0 : valw + 14 * u) + pctw;
    D = W * 0.38;
    if (D > 210 * u)
        D = 210 * u;
    if (D < 130 * u)
        D = 130 * u;
    below = D + 36 * u + lw > W; /* no room beside the ring */
    r = D / 2;
    ri = r * 0.64;
    cx = below ? W / 2 : r;
    cy = top + r;
    for (int i = 0; i < k; i++)
    {
        double sw = vals[i] / sum * 2 * CH_PI;
        if (vals[i] <= 0)
            continue;
        if (sw >= 2 * CH_PI - 1e-9)
            ch_dot(o, cx, cy, r, 0, CR_S0 + i);
        else
        {
            ChOp *p = ch_op(o, CO_WEDGE, CR_S0 + i);
            p->x = cx, p->y = cy, p->w = r, p->x2 = a, p->y2 = a + sw;
        }
        a += sw;
    }
    a = 0;
    for (int i = 0; i < k; i++) /* the 2 px surface gap between slices */
    {
        if (vals[i] <= 0 || vals[i] >= sum)
            continue;
        ch_line(o, cx + sin(a) * ri * 0.9, cy - cos(a) * ri * 0.9, cx + sin(a) * (r + u), cy - cos(a) * (r + u), 2 * u, CR_BG);
        a += vals[i] / sum * 2 * CH_PI;
    }
    ch_dot(o, cx, cy, ri, 0, CR_BG); /* the hole, with the total in it when it fits */
    ch_val_text(c, sum, b, sizeof b);
    if (!pct_unit && f->tw(f->ctx, b, 1) < ri * 1.6)
    {
        ch_text_op(o, cx, cy - (f->bh + f->lh) / 2, b, 1 | CF_BIG, CR_FG);
        ch_text_op(o, cx, cy - (f->bh + f->lh) / 2 + f->bh, "Total", 1, CR_DIM);
    }
    if (below)
    {
        lx = (W - lw) / 2;
        if (lx < 0)
            lx = 0;
        ly = top + D + 16 * u;
    }
    else
    {
        lx = D + 36 * u;
        ly = cy - (k * row - (row - f->lh)) / 2;
        if (ly < top)
            ly = top;
    }
    for (int i = 0; i < k; i++)
    {
        double xr = lx + lw;
        ch_dot(o, lx + 4 * u, ly + f->lh / 2, 4 * u, 0, CR_S0 + i);
        ch_text_op(o, lx + 16 * u, ly, names[i] ? names[i] : "", 0, CR_FG);
        if (!pct_unit)
            ch_text_op(o, xr - pctw - 14 * u, ly, vt[i], 2, CR_DIM);
        ch_text_op(o, xr, ly, pt[i], 2, CR_FG);
        ly += row;
    }
    o->H = top + D > ly - (row - f->lh) ? top + D : ly - (row - f->lh);
}

/* Lay out the chart W pixels wide. o->H gets the height. */
static void ch_layout(const ChSpec *c, double W, const ChFont *f, ChOps *o)
{
    double u = f->u, top = 0, lo = INFINITY, hi = -INFINITY, t0, st, plot_h, left, right, bottom, ytop, maxyw = 0, slot,
           zero, endw = 0, ymax_t;
    int nt, compact, every = 1, ncat = c->ncat, labels = 0, ends = 0, nb = 1;
    char b[96], **cl;
    memset(o, 0, sizeof *o);
    o->W = W;
    if (c->title && c->title[0])
    {
        ch_text_op(o, 0, 0, c->title, CF_BIG, CR_FG);
        top += f->bh + 2 * u;
    }
    if (c->subtitle && c->subtitle[0])
    {
        ch_text_op(o, 0, top, c->subtitle, 0, CR_DIM);
        top += f->lh;
    }
    if (top > 0)
        top += 12 * u;
    if (c->type == CH_PIE)
    {
        ch_layout_pie(o, c, f, W, top);
        o->H += 2 * u;
        return;
    }
    if (c->ns >= 2)
        top += ch_legend(o, c, f, W, top) + 12 * u;

    /* the value range */
    for (int i = 0; i < c->ns; i++)
        for (int k = 0; k < c->s[i].n; k++)
        {
            double v = c->s[i].y[k];
            if (isnan(v))
                continue;
            if (v < lo)
                lo = v;
            if (v > hi)
                hi = v;
        }
    if (c->stacked)
    {
        lo = 0, hi = 0;
        for (int k = 0; k < ncat; k++)
        {
            double pos = 0, neg = 0;
            for (int i = 0; i < c->ns; i++)
            {
                double v = c->s[i].y[k];
                if (isnan(v))
                    continue;
                if (v > 0)
                    pos += v;
                else
                    neg += v;
            }
            if (pos > hi)
                hi = pos;
            if (neg < lo)
                lo = neg;
        }
    }
    if (lo > hi) /* only gaps */
        lo = 0, hi = 1;
    if (c->type == CH_BAR || (lo >= 0 && lo < hi * 0.35) || (hi <= 0 && hi > lo * 0.35))
    { /* bars grow from zero; a line keeps zero when it is close anyway */
        if (lo > 0)
            lo = 0;
        if (hi < 0)
            hi = 0;
    }
    plot_h = W * 0.36;
    if (plot_h > 280 * u)
        plot_h = 280 * u;
    if (plot_h < 140 * u)
        plot_h = 140 * u;
    ch_ticks(lo, hi, (int)(plot_h / (f->lh * 2.4)) + 1, &t0, &st, &nt);
    ymax_t = t0 + st * (nt - 1);
    compact = ch_compact(fabs(t0) > fabs(ymax_t) ? t0 : ymax_t);
    for (int i = 0; i < nt; i++)
    {
        double w;
        size_t n;
        ch_fmt(t0 + st * i, st, compact, b, sizeof b);
        n = strlen(b);
        if (c->unit && !strcmp(c->unit, "%"))
            snprintf(b + n, sizeof b - n, "%%");
        w = f->tw(f->ctx, b, 0);
        if (w > maxyw)
            maxyw = w;
    }
    left = maxyw + 12 * u;
    right = W;

    /* category labels: clipped, every k-th when they would touch */
    cl = (char **)malloc((size_t)(ncat ? ncat : 1) * sizeof(char *));
    for (int k = 0; k < ncat; k++)
        cl[k] = ch_clip(c->cat[k], 18);
    if (c->type == CH_LINE)
    {
        /* the value at the end of each line, when they do not collide (then the legend and axis carry it) */
        double ys[CH_MAXS];
        int ok = c->ns <= 4;
        for (int i = 0; ok && i < c->ns; i++)
        {
            double v = c->s[i].y[c->s[i].n - 1];
            if (isnan(v))
                ok = 0;
            else
            {
                double w;
                ys[i] = v;
                ch_val_text(c, v, b, sizeof b);
                w = f->tw(f->ctx, b, 0);
                if (w > endw)
                    endw = w;
            }
        }
        for (int i = 0; ok && i < c->ns; i++)
            for (int j = i + 1; j < c->ns; j++)
                if (fabs(ys[i] - ys[j]) / (ymax_t - t0) * plot_h < f->lh)
                    ok = 0;
        ends = ok;
        if (ends)
            right -= endw + 10 * u;
        if (ncat > 1)
        { /* the points sit on the category positions: room for half of the first and last label */
            double a = f->tw(f->ctx, cl[0], 0) / 2, z = f->tw(f->ctx, cl[ncat - 1], 0) / 2;
            if (a > left)
                left = a;
            if (W - z < right)
                right = W - z;
        }
    }
    if (right < left + 40 * u)
        right = left + 40 * u;
    slot = c->type == CH_LINE && ncat > 1 ? (right - left) / (ncat - 1) : (right - left) / (ncat ? ncat : 1);
    {
        double mw = 0;
        for (int k = 0; k < ncat; k++)
        {
            double w = f->tw(f->ctx, cl[k], 0);
            if (w > mw)
                mw = w;
        }
        every = (int)ceil((mw + 12 * u) / slot);
        if (every < 1)
            every = 1;
    }
    if (c->type == CH_BAR)
    { /* a value on each bar only while they are few and the numbers fit */
        double maxlw = 0, gap = 2 * u, bw;
        nb = c->stacked ? 1 : c->ns;
        bw = (slot * 0.72 - (nb - 1) * gap) / nb;
        if (bw > (nb == 1 ? 32 : 24) * u)
            bw = (nb == 1 ? 32 : 24) * u;
        labels = !c->stacked && ncat * nb <= 24;
        for (int i = 0; labels && i < c->ns; i++)
            for (int k = 0; k < ncat; k++)
            {
                double w;
                if (isnan(c->s[i].y[k]))
                    continue;
                ch_val_text(c, c->s[i].y[k], b, sizeof b);
                w = f->tw(f->ctx, b, 0);
                if (w > maxlw)
                    maxlw = w;
            }
        if (maxlw > (nb == 1 ? slot * 0.9 : bw + gap + 2 * u))
            labels = 0;
    }
    if (c->ylabel && c->ylabel[0])
    {
        ch_text_op(o, 0, top, c->ylabel, 0, CR_DIM);
        top += f->lh + 6 * u;
    }
    ytop = top + (labels ? f->lh + 4 * u : f->lh * 0.5); /* room for the top tick label and a bar's value */
    bottom = ytop + plot_h;
    zero = 0 < t0 ? t0 : 0 > ymax_t ? ymax_t
                                     : 0;
#define YPOS(v) (bottom - ((v) - t0) / (ymax_t - t0) * plot_h)

    /* grid and tick labels; the zero line is the baseline, drawn last */
    for (int i = 0; i < nt; i++)
    {
        double v = t0 + st * i, y = YPOS(v);
        size_t n;
        ch_fmt(v, st, compact, b, sizeof b);
        n = strlen(b);
        if (c->unit && !strcmp(c->unit, "%"))
            snprintf(b + n, sizeof b - n, "%%");
        if (fabs(v - zero) > st * 1e-6)
            ch_line(o, left, y, W, y, u, CR_GRID);
        ch_text_op(o, left - 10 * u, y - f->lh / 2, b, 2, CR_DIM);
    }
    for (int k = 0; k < ncat; k += every)
    {
        double x = c->type == CH_LINE ? (ncat > 1 ? left + k * slot : (left + right) / 2) : left + (k + 0.5) * slot;
        ch_text_op(o, x, bottom + 8 * u, cl[k], 1, CR_DIM);
    }

    if (c->type == CH_BAR)
    {
        double gap = 2 * u, bw = (slot * 0.72 - (nb - 1) * gap) / nb, zy = YPOS(zero);
        if (bw > (nb == 1 ? 32 : 24) * u)
            bw = (nb == 1 ? 32 : 24) * u;
        if (bw < u)
            bw = u;
        for (int k = 0; k < ncat; k++)
        {
            double gw = nb * bw + (nb - 1) * gap, x = left + k * slot + (slot - gw) / 2, pos = 0, neg = 0;
            for (int i = 0; i < c->ns; i++)
            {
                double v = c->s[i].y[k], y0, y1;
                int outer = 1;
                if (isnan(v) || v == 0)
                {
                    if (!c->stacked)
                        x += bw + gap;
                    continue;
                }
                if (c->stacked)
                {
                    double base = v > 0 ? pos : neg;
                    y0 = YPOS(base);
                    y1 = YPOS(base + v);
                    if (v > 0)
                        pos += v;
                    else
                        neg += v;
                    for (int j = i + 1; j < c->ns; j++) /* the data end is rounded only on the outer segment */
                        if (!isnan(c->s[j].y[k]) && c->s[j].y[k] != 0 && (c->s[j].y[k] > 0) == (v > 0))
                            outer = 0;
                    if (base != 0) /* the surface gap between segments */
                        y0 += v > 0 ? -gap / 2 : gap / 2;
                    if (!outer)
                        y1 += v > 0 ? gap / 2 : -gap / 2;
                }
                else
                {
                    y0 = zy;
                    y1 = YPOS(v);
                }
                if (v > 0)
                    ch_rect(o, x, y1, bw, y0 - y1 > 0 ? y0 - y1 : 0, CR_S0 + i, outer ? 1 : 0);
                else
                    ch_rect(o, x, y0, bw, y1 - y0 > 0 ? y1 - y0 : 0, CR_S0 + i, outer ? 2 : 0);
                if (labels)
                {
                    ch_val_text(c, v, b, sizeof b);
                    ch_text_op(o, x + bw / 2, v > 0 ? y1 - f->lh - 3 * u : y1 + 3 * u, b, 1, CR_DIM);
                }
                if (!c->stacked)
                    x += bw + gap;
            }
        }
    }
    else
    {
        int marks = ncat <= 24;
        for (int i = 0; i < c->ns; i++)
        {
            const ChSeries *s = &c->s[i];
            int last = -1;
#define XPOS(k) (ncat > 1 ? left + (k) * slot : (left + right) / 2)
            for (int k = 0; k < s->n;)
            { /* each run of values without a gap is one path */
                int e = k, np;
                ChOp *p;
                if (isnan(s->y[k]))
                {
                    k++;
                    continue;
                }
                while (e < s->n && !isnan(s->y[e]))
                    e++;
                np = e - k;
                if (c->ns == 1 && np > 1)
                { /* one series: a wash under it, fading towards the baseline */
                    p = ch_op(o, CO_PATH, CR_S0 + i);
                    p->flag = 1;
                    p->np = np + 2;
                    p->pts = (double *)malloc((size_t)p->np * 2 * sizeof(double));
                    for (int j = 0; j < np; j++)
                        p->pts[2 * j] = XPOS(k + j), p->pts[2 * j + 1] = YPOS(s->y[k + j]);
                    p->pts[2 * np] = XPOS(e - 1), p->pts[2 * np + 1] = YPOS(zero);
                    p->pts[2 * np + 2] = XPOS(k), p->pts[2 * np + 3] = YPOS(zero);
                    p->y2 = YPOS(zero);
                }
                if (np > 1)
                {
                    p = ch_op(o, CO_PATH, CR_S0 + i);
                    p->w = 2 * u;
                    p->np = np;
                    p->pts = (double *)malloc((size_t)np * 2 * sizeof(double));
                    for (int j = 0; j < np; j++)
                        p->pts[2 * j] = XPOS(k + j), p->pts[2 * j + 1] = YPOS(s->y[k + j]);
                }
                for (int j = k; j < e; j++)
                    if (marks || np == 1)
                        ch_dot(o, XPOS(j), YPOS(s->y[j]), 3.5 * u, 2 * u, CR_S0 + i);
                last = e - 1;
                k = e;
            }
            if (last >= 0 && !marks) /* the end dot */
                ch_dot(o, XPOS(last), YPOS(s->y[last]), 4 * u, 2 * u, CR_S0 + i);
            if (ends)
            {
                double v = s->y[s->n - 1];
                ch_val_text(c, v, b, sizeof b);
                ch_text_op(o, XPOS(s->n - 1) + 10 * u, YPOS(v) - f->lh / 2, b, 0, CR_FG);
            }
#undef XPOS
        }
    }
    ch_line(o, left, YPOS(zero), W, YPOS(zero), u, CR_AXIS);
#undef YPOS
    for (int k = 0; k < ncat; k++)
        free(cl[k]);
    free(cl);
    o->H = bottom + 8 * u + f->lh;
    if (c->xlabel && c->xlabel[0])
    {
        ch_text_op(o, left + (right - left) / 2, o->H + 6 * u, c->xlabel, 1, CR_DIM);
        o->H += f->lh + 6 * u;
    }
    o->H += 2 * u;
}

#endif /* LLAMAC_CHART_CORE_H */
