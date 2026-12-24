/* kb_vec.h - meaning search of the knowledge folder: passage vectors from an embeddings server, their cache file,
   similarity and the merge with the word search (portable; kb_ui.h does the requests and the files). */
#ifndef LLAMAC_KB_VEC_H
#define LLAMAC_KB_VEC_H

#define KV_MAXDIM 8192
#define KV_MAXTEXT 6000 /* bytes of a passage or query that are embedded (embedding models have short inputs) */

typedef struct
{
    int dim, n, cap;
    unsigned long long *key; /* hash of the text */
    float *v;                /* n * dim, each of length 1 */
    int sorted;              /* key[0, sorted) is in order */
    int *ord;
} KvSet;

static unsigned long long kv_hash(const char *s, size_t n)
{
    unsigned long long h = 1469598103934665603ULL;
    for (size_t i = 0; i < n; i++)
        h = (h ^ (unsigned char)s[i]) * 1099511628211ULL;
    return h;
}
/* the text cut at a UTF-8 boundary */
static size_t kv_cut(const char *s, size_t max)
{
    size_t n = strlen(s);
    if (n <= max)
        return n;
    n = max;
    while (n && ((unsigned char)s[n] & 0xC0) == 0x80)
        n--;
    return n;
}
static void kv_free(KvSet *s)
{
    free(s->key);
    free(s->v);
    free(s->ord);
    memset(s, 0, sizeof *s);
}
static void kv_unit(float *v, int dim)
{
    double s = 0;
    for (int i = 0; i < dim; i++)
        s += (double)v[i] * v[i];
    if (s <= 0)
        return;
    s = 1.0 / sqrt(s);
    for (int i = 0; i < dim; i++)
        v[i] = (float)(v[i] * s);
}
static float kv_dot(const float *a, const float *b, int dim)
{
    float s[4] = {0, 0, 0, 0}, r;
    int i = 0;
    for (; i + 4 <= dim; i += 4)
    { /* four sums: one is a chain of additions that each wait for the one before */
        s[0] += a[i] * b[i];
        s[1] += a[i + 1] * b[i + 1];
        s[2] += a[i + 2] * b[i + 2];
        s[3] += a[i + 3] * b[i + 3];
    }
    r = s[0] + s[1] + s[2] + s[3];
    for (; i < dim; i++)
        r += a[i] * b[i];
    return r;
}
/* adds a vector; 0 = another length than the set's, or no memory */
static int kv_add(KvSet *s, unsigned long long key, const float *v, int dim)
{
    if (dim <= 0 || dim > KV_MAXDIM || (s->dim && dim != s->dim))
        return 0;
    if (s->n == s->cap)
    {
        int cap = s->cap ? s->cap * 2 : 128;
        unsigned long long *k = (unsigned long long *)realloc(s->key, (size_t)cap * sizeof *k);
        float *nv;
        if (!k)
            return 0;
        s->key = k;
        nv = (float *)realloc(s->v, (size_t)cap * (size_t)dim * sizeof *nv);
        if (!nv)
            return 0;
        s->v = nv;
        s->cap = cap;
    }
    s->dim = dim;
    s->key[s->n] = key;
    memcpy(s->v + (size_t)s->n * (size_t)dim, v, (size_t)dim * sizeof *v);
    s->n++;
    return 1;
}
static const KvSet *g_kv_sorting; /* qsort has no context argument (only one thread sorts: the scan) */
static int kv_ord_cmp(const void *a, const void *b)
{
    unsigned long long x = g_kv_sorting->key[*(const int *)a], y = g_kv_sorting->key[*(const int *)b];
    return x < y ? -1 : x > y;
}
/* after the last kv_add of a batch: makes kv_find able to see everything */
static void kv_sort(KvSet *s)
{
    int *o = (int *)realloc(s->ord, (size_t)(s->n ? s->n : 1) * sizeof(int));
    if (!o)
        return;
    s->ord = o;
    for (int i = 0; i < s->n; i++)
        o[i] = i;
    g_kv_sorting = s;
    qsort(o, (size_t)s->n, sizeof(int), kv_ord_cmp);
    s->sorted = s->n;
}
static const float *kv_find(const KvSet *s, unsigned long long key)
{
    int a = 0, b = s->sorted;
    while (a < b)
    {
        int m = (a + b) / 2;
        unsigned long long k = s->key[s->ord[m]];
        if (k == key)
            return s->v + (size_t)s->ord[m] * (size_t)s->dim;
        if (k < key)
            a = m + 1;
        else
            b = m;
    }
    return NULL;
}
/* drops the vectors of texts that are not among the n of hash (changed and deleted files leave them behind). s must
   be sorted; it is sorted afterwards. */
static void kv_drop_stale(KvSet *s, const unsigned long long *hash, int n)
{
    KvSet t = {0};
    char *use = (char *)calloc((size_t)s->n + 1, 1);
    int ok = use != NULL;
    for (int i = 0; ok && i < n; i++)
    {
        const float *v = kv_find(s, hash[i]);
        if (v)
            use[(v - s->v) / s->dim] = 1;
    }
    for (int i = 0; ok && i < s->n; i++)
        if (use[i])
            ok = kv_add(&t, s->key[i], s->v + (size_t)i * (size_t)s->dim, s->dim);
    free(use);
    if (!ok || !t.n)
    {
        kv_free(&t);
        return;
    }
    kv_free(s);
    *s = t;
    kv_sort(s);
}
/* the cache file: "LCV1", dim, count, then per entry the key and dim floats */
static char *kv_save(const KvSet *s, size_t *len)
{
    SB o = {0};
    unsigned u;
    sb_add(&o, "LCV1", 4);
    u = (unsigned)s->dim;
    sb_add(&o, (const char *)&u, 4);
    u = (unsigned)s->n;
    sb_add(&o, (const char *)&u, 4);
    for (int i = 0; i < s->n; i++)
    {
        sb_add(&o, (const char *)&s->key[i], 8);
        sb_add(&o, (const char *)(s->v + (size_t)i * (size_t)s->dim), (size_t)s->dim * 4);
    }
    *len = o.n;
    return o.p;
}
/* a cut or foreign file adds nothing */
static void kv_load(KvSet *s, const char *b, size_t len)
{
    unsigned dim, n;
    size_t rec;
    float *v;
    if (len < 12 || memcmp(b, "LCV1", 4))
        return;
    memcpy(&dim, b + 4, 4);
    memcpy(&n, b + 8, 4);
    if (!dim || dim > KV_MAXDIM)
        return;
    rec = 8 + (size_t)dim * 4;
    if ((len - 12) / rec != n || (len - 12) % rec)
        return;
    v = (float *)malloc((size_t)dim * 4);
    for (unsigned i = 0; v && i < n; i++)
    {
        unsigned long long key;
        memcpy(&key, b + 12 + (size_t)i * rec, 8);
        memcpy(v, b + 12 + (size_t)i * rec + 8, (size_t)dim * 4);
        if (!kv_add(s, key, v, (int)dim))
            break;
    }
    free(v);
    kv_sort(s);
}
/* an /embeddings response {"data":[{"index":0,"embedding":[..]},..]}: fills out[0, want) with unit vectors (each
   malloc'd) of one length (*dim). 1 = all there */
static int kv_parse(const char *resp, int want, float **out, int *dim)
{
    J *r = json_parse(resp), *d = j_get(r, "data");
    int got = 0, pos = 0;
    *dim = 0;
    for (int i = 0; i < want; i++)
        out[i] = NULL;
    for (J *e = d && d->t == J_ARR ? d->child : NULL; e; e = e->next, pos++)
    {
        int idx = (int)j_num(j_get(e, "index"), pos), n = 0, k = 0;
        J *a = j_get(e, "embedding");
        if (idx < 0 || idx >= want || out[idx] || !a || a->t != J_ARR)
            continue;
        for (J *x = a->child; x; x = x->next)
            n++;
        if (n <= 0 || n > KV_MAXDIM || (*dim && n != *dim))
            continue;
        out[idx] = (float *)malloc((size_t)n * sizeof(float));
        if (!out[idx])
            continue;
        for (J *x = a->child; x; x = x->next)
            out[idx][k++] = (float)j_num(x, 0);
        kv_unit(out[idx], n);
        *dim = n;
        got++;
    }
    j_free(r);
    if (got == want)
        return 1;
    for (int i = 0; i < want; i++)
    {
        free(out[i]);
        out[i] = NULL;
    }
    return 0;
}
/* ---------- search ---------- */
/* the most similar passages: similarity at least `min` and within 0.10 of the best. v: nc rows of dim; a row of all
   zeros (not embedded) never matches. Returns how many, best first; *best = the highest similarity seen */
static int kv_top(const float *v, int nc, int dim, const float *q, double min, int *out, int maxk, double *best)
{
    float *sc = (float *)malloc((size_t)(nc ? nc : 1) * sizeof(float));
    int r = 0;
    float top = -2;
    *best = 0;
    if (!sc)
        return 0;
    for (int c = 0; c < nc; c++)
    {
        sc[c] = kv_dot(v + (size_t)c * (size_t)dim, q, dim);
        if (sc[c] > top)
            top = sc[c];
    }
    if (nc)
        *best = top;
    while (r < maxk)
    {
        int at = -1;
        for (int c = 0; c < nc; c++)
            if (sc[c] >= min && sc[c] >= top - 0.10f && (at < 0 || sc[c] > sc[at]))
                at = c;
        if (at < 0)
            break;
        out[r++] = at;
        sc[at] = -3;
    }
    free(sc);
    return r;
}
/* reciprocal rank fusion of two ranked lists of passage numbers (each without repeats): a passage both found comes
   first. Returns how many went to out. */
static int kv_merge(const int *a, int na, const int *b, int nb, int *out, int maxk)
{
    int *id = (int *)malloc((size_t)(na + nb + 1) * sizeof(int)), n = 0, r = 0;
    double *sc = (double *)malloc((size_t)(na + nb + 1) * sizeof(double));
    if (id && sc)
    {
        for (int i = 0; i < na; i++)
        {
            id[n] = a[i];
            sc[n++] = 1.0 / (60 + i);
        }
        for (int i = 0; i < nb; i++)
        {
            int k = 0;
            while (k < n && id[k] != b[i])
                k++;
            if (k == n)
                id[n] = b[i], sc[n++] = 0;
            sc[k] += 1.0 / (60 + i);
        }
        while (r < maxk)
        {
            int at = -1;
            for (int i = 0; i < n; i++)
                if (sc[i] > 0 && (at < 0 || sc[i] > sc[at]))
                    at = i;
            if (at < 0)
                break;
            out[r++] = id[at];
            sc[at] = 0;
        }
    }
    free(id);
    free(sc);
    return r;
}

#endif /* LLAMAC_KB_VEC_H */
