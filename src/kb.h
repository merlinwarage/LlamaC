/* kb.h - knowledge folder: text folding, chunking and trigram search (portable, no Windows APIs)
   The documents of the knowledge folder are cut into chunks of about KB_CHUNK bytes at paragraph and heading
   boundaries. A search folds the query and every chunk the same way (lower case, Latin accents removed, anything
   that is not a letter or digit is a word break), cuts both into character trigrams per word ("  ab", " abc",
   ..., "yz ") and ranks the chunks with BM25 over the trigrams. Word forms (Hungarian suffixes), typos and parts of
   words still match, in any language, with no model. A small index (kb_index, built once by the scan thread) tells a
   search which chunks can contain a query word at all; only those are read. Without it every chunk is read. */
#ifndef LLAMAC_KB_H
#define LLAMAC_KB_H

#define KB_CHUNK 1200  /* bytes per chunk, aimed at */
#define KB_MIN 300     /* a heading starts a new chunk once the current one has this many bytes */
#define KB_QMAX 256    /* unique query trigrams used (of a long pasted message: the first ones) */
#define KB_MINCOV 0.5  /* a chunk must contain this share of the query (idf-weighted) to count as a match */
#define KB_MINCOV2 0.3 /* the same for message + previous message: the earlier topic's words outweigh a follow-up's */
#define KB_RELMIN 0.25 /* ... and score at least this share of the best match */

typedef struct
{
    char *path; /* relative to the folder, UTF-8 */
    char *text; /* extracted text, owned */
    size_t len;
} KbDoc;
typedef struct
{
    int doc, line; /* line: 1-based line of the chunk's start in the document text */
    size_t a, b;   /* the chunk: text[a, b) */
    size_t ha, hb; /* the heading above it: text[ha, hb); ha == hb: none (or the chunk starts with it) */
} KbChunk;
typedef struct
{
    KbDoc *d;
    int nd, capd;
    KbChunk *c;
    int nc, capc;
    size_t bytes;
    /* search index (kb_index; ws NULL = none): the distinct words and the chunks as lists of them, see kb_index */
    unsigned *vt;
    size_t *vo;
    int nv;
    unsigned char *ws;
    size_t *wo;
    int *clen;
    long long ctot;
} Kb;
typedef struct
{
    int chunk;
    double score, cov; /* cov: idf-weighted share of the query's trigrams found in the chunk, 0..1 */
} KbHit;

/* ---------- folding ---------- */
/* Latin-1 U+00C0..U+00FF and Latin Extended-A U+0100..U+017F to their base letters (' ' = not a letter) */
static const char kb_l1[] = "aaaaaaaceeeeiiiidnooooo ouuuuyts"
                            "aaaaaaaceeeeiiiidnooooo ouuuuyty";
static const char kb_la[] = "aaaaaa"
                            "cccccccc"
                            "dddd"
                            "eeeeeeeeee"
                            "gggggggg"
                            "hhhh"
                            "iiiiiiiiii"
                            "ii"
                            "jj"
                            "kkk"
                            "llllllllll"
                            "nnnnnnn"
                            "nn"
                            "oooooo"
                            "oo"
                            "rrrrrr"
                            "ssssssss"
                            "tttttt"
                            "uuuuuuuuuuuu"
                            "ww"
                            "yyy"
                            "zzzzzz"
                            "s";
/* a code point folded for matching; 0 = word break */
static unsigned kb_fold(unsigned c)
{
    if (c < 0x80)
    {
        if (c >= 'A' && c <= 'Z')
            return c + 32;
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ? c : 0;
    }
    if (c < 0xC0)
        return 0; /* C1 controls, no-break space, Latin-1 punctuation and signs */
    if (c < 0x100)
        return kb_l1[c - 0xC0] == ' ' ? 0 : (unsigned char)kb_l1[c - 0xC0];
    if (c < 0x180)
        return (unsigned char)kb_la[c - 0x100];
    if (c >= 0x391 && c <= 0x3A9)
        return c + 0x20; /* Greek capitals */
    if (c >= 0x400 && c <= 0x40F)
        return c + 0x50; /* Cyrillic capitals */
    if (c >= 0x410 && c <= 0x42F)
        return c + 0x20;
    if ((c >= 0x2000 && c <= 0x2BFF) || (c >= 0x3000 && c <= 0x303F) || (c >= 0xFE30 && c <= 0xFE4F) ||
        (c >= 0xFF00 && c <= 0xFF0F) || (c >= 0xFF1A && c <= 0xFF20) || (c >= 0xE000 && c <= 0xF8FF) || c == 0xFEFF)
        return 0; /* punctuation, symbols, arrows, box drawing, CJK punctuation, private use, BOM */
    return c;
}
/* decodes the UTF-8 character at s[*i] (moving *i past it); a broken byte is 0 */
static unsigned u_dec(const char *s, size_t n, size_t *i)
{
    const unsigned char *p = (const unsigned char *)s + *i;
    unsigned c = p[0];
    size_t l = 1;
    if (c >= 0xC0 && c < 0xF8)
    {
        l = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
        if (*i + l > n)
            l = 1, c = 0;
        else
        {
            c &= 0x3F >> (l - 1);
            for (size_t k = 1; k < l; k++)
            {
                if ((p[k] & 0xC0) != 0x80)
                {
                    l = 1;
                    c = 0;
                    break;
                }
                c = (c << 6) | (p[k] & 0x3F);
            }
        }
    }
    else if (c >= 0x80)
        c = 0; /* a stray continuation byte */
    *i += l;
    return c;
}
/* decodes the UTF-8 character at s[*i] (moving *i past it) and folds it */
static unsigned kb_next(const char *s, size_t n, size_t *i) { return kb_fold(u_dec(s, n, i)); }

/* ---------- finding a typed text (chat search) ----------
   Case is ignored for Latin, Greek and Cyrillic letters. A plain letter in the typed text also finds its accented
   forms ("arajanlat" finds the accented Hungarian word); a typed accented letter finds only itself. Everything else
   (spaces, punctuation) must match as typed. */
static unsigned u_lower(unsigned c)
{
    if (c < 0x80)
        return c >= 'A' && c <= 'Z' ? c + 32 : c;
    if ((c >= 0xC0 && c <= 0xDE && c != 0xD7) || (c >= 0x391 && c <= 0x3A9) || (c >= 0x410 && c <= 0x42F))
        return c + 0x20;
    if (c >= 0x400 && c <= 0x40F)
        return c + 0x50;
    if (c == 0x130)
        return 'i';
    if (c == 0x178)
        return 0xFF;
    if ((c >= 0x100 && c <= 0x137) || (c >= 0x14A && c <= 0x177))
        return c | 1; /* pairs: even upper, odd lower */
    if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E))
        return (c & 1) ? c + 1 : c; /* pairs: odd upper */
    return c;
}
#define UF_MAX 256
typedef struct
{
    unsigned q[UF_MAX];
    int n;
    unsigned char first[256]; /* bytes a match can start with: the others are skipped without decoding */
} UFind;
static void ufind_init(UFind *f, const char *needle)
{
    size_t i = 0, n = strlen(needle);
    f->n = 0;
    while (i < n && f->n < UF_MAX)
        f->q[f->n++] = u_lower(u_dec(needle, n, &i));
    for (unsigned c = 0; c < 256; c++) /* a letter also finds its accented forms, 0 (a broken byte) other broken ones */
        f->first[c] = f->n && (c < 0x80 ? u_lower(c) == f->q[0]
                                        : !f->q[0] || (c >= 0xC0 && (f->q[0] >= 0x80 || (f->q[0] >= 'a' && f->q[0] <= 'z'))));
}
static int u_same(unsigned q, unsigned h)
{
    h = u_lower(h);
    return h == q || (q >= 'a' && q <= 'z' && h >= 0xC0 && kb_fold(h) == q);
}
/* the first match in hay[0, n): 1 and its byte offset and length; an empty needle never matches */
static int ufind(const UFind *f, const char *hay, size_t n, size_t *at, size_t *len)
{
    size_t i = 0;
    if (!f->n)
        return 0;
    while (i < n)
    {
        size_t start, j;
        int k = 1;
        while (i < n && !f->first[(unsigned char)hay[i]])
            i++;
        if (i >= n)
            break;
        start = i;
        if (!u_same(f->q[0], u_dec(hay, n, &i)))
            continue;
        for (j = i; k < f->n && j < n; k++)
            if (!u_same(f->q[k], u_dec(hay, n, &j)))
                break;
        if (k == f->n)
        {
            if (at)
                *at = start;
            if (len)
                *len = j - start;
            return 1;
        }
    }
    return 0;
}
static unsigned kb_h3(unsigned a, unsigned b, unsigned c)
{
    unsigned h = 2166136261u;
    h = (h ^ a) * 16777619u;
    h = (h ^ (b + 0x9E3779B9u)) * 16777619u;
    h = (h ^ (c + 0x7F4A7C15u)) * 16777619u;
    return h ? h : 1; /* 0 marks an empty slot in the query table */
}
/* kb_fold of 0..127 (checked by kb_tests): the per-byte fast path of kb_count and kb_tri */
static const unsigned char kb_asc[128] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 0, 0, 0, 0, 0, 0,
    0, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111,
    112, 113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 0, 0, 0, 0, 0,
    0, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111,
    112, 113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 0, 0, 0, 0, 0,
};
/* kb_tri and counting in one pass, without the hash array: adds 1 to row[j] for each occurrence of query trigram j
   (tab / slot: kb_qwords' table) in s[0, n); returns the trigram count (= kb_tri's). This loop is nearly all of a
   search's time, so ASCII takes a table and the hash is inlined. */
#define KB_EMIT(h)                                  \
    do                                              \
    {                                               \
        unsigned h_ = (h), s_ = h_ & 1023;          \
        k++;                                        \
        while (tab[s_] && tab[s_] != h_)            \
            s_ = (s_ + 1) & 1023;                   \
        if (tab[s_] && row[slot[s_]] < 65535)       \
            row[slot[s_]]++;                        \
    } while (0)
static size_t kb_count(const char *s, size_t n, const unsigned *tab, const short *slot, unsigned short *row)
{
    const unsigned char *p = (const unsigned char *)s;
    size_t i = 0, k = 0;
    unsigned p1 = 0, p2 = 0;
    int word = 0;
    while (i < n)
    {
        unsigned x = p[i] < 0x80 ? kb_asc[p[i++]] : kb_next(s, n, &i);
        if (!x)
        {
            if (word)
                KB_EMIT(kb_h3(p1, p2, 0));
            word = 0;
            continue;
        }
        if (!word)
            p1 = p2 = 0, word = 1;
        KB_EMIT(kb_h3(p1, p2, x));
        p1 = p2;
        p2 = x;
    }
    if (word)
        KB_EMIT(kb_h3(p1, p2, 0));
    return k;
}
#undef KB_EMIT
/* the trigram hashes of s[0, n) into out (room for 2 * n + 2 is always enough); returns their count */
static size_t kb_tri(const char *s, size_t n, unsigned *out)
{
    size_t i = 0, k = 0;
    unsigned p1 = 0, p2 = 0;
    int word = 0;
    while (i < n)
    {
        unsigned x = (unsigned char)s[i] < 0x80 ? kb_asc[(unsigned char)s[i++]] : kb_next(s, n, &i);
        if (!x)
        {
            if (word)
                out[k++] = kb_h3(p1, p2, 0); /* "yz " */
            word = 0;
            continue;
        }
        if (!word)
            p1 = p2 = 0, word = 1;
        out[k++] = kb_h3(p1, p2, x);
        p1 = p2;
        p2 = x;
    }
    if (word)
        out[k++] = kb_h3(p1, p2, 0);
    return k;
}

/* ---------- documents and chunks ---------- */
static void kb_free(Kb *k)
{
    if (!k)
        return;
    for (int i = 0; i < k->nd; i++)
    {
        free(k->d[i].path);
        free(k->d[i].text);
    }
    free(k->d);
    free(k->c);
    free(k->vt);
    free(k->vo);
    free(k->ws);
    free(k->wo);
    free(k->clen);
    free(k);
}
static void kb_add_chunk(Kb *k, int doc, size_t a, size_t b, int line, size_t ha, size_t hb)
{
    KbChunk *c;
    while (b > a && (k->d[doc].text[b - 1] == '\n' || k->d[doc].text[b - 1] == ' '))
        b--;
    if (b <= a)
        return;
    if (k->nc == k->capc)
    {
        k->capc = k->capc ? k->capc * 2 : 256;
        k->c = (KbChunk *)realloc(k->c, (size_t)k->capc * sizeof(KbChunk));
    }
    c = &k->c[k->nc++];
    c->doc = doc;
    c->a = a;
    c->b = b;
    c->line = line;
    c->ha = ha;
    c->hb = hb;
}
static int kb_is_head(const char *s, size_t a, size_t b)
{
    while (a < b && s[a] == ' ')
        a++;
    if (a >= b || s[a] != '#')
        return 0;
    while (a < b && s[a] == '#')
        a++;
    return a < b && s[a] == ' ';
}
/* where to cut a long run [a, b) so the first part is at most max bytes: a line end, else a sentence end, else a
   space, else any UTF-8 boundary */
static size_t kb_cut(const char *s, size_t a, size_t b, size_t max)
{
    size_t lim = a + max, i;
    if (b <= lim)
        return b;
    for (i = lim; i > a + max / 2; i--)
        if (s[i - 1] == '\n')
            return i;
    for (i = lim; i > a + max / 2; i--)
        if ((s[i - 1] == ' ' || s[i - 1] == '\n') && i >= 2 && (s[i - 2] == '.' || s[i - 2] == '?' || s[i - 2] == '!'))
            return i;
    for (i = lim; i > a + max / 2; i--)
        if (s[i - 1] == ' ')
            return i;
    i = lim;
    while (i > a + 1 && ((unsigned char)s[i] & 0xC0) == 0x80)
        i--;
    return i;
}
/* cuts document `doc` into chunks: blocks (runs of non-blank lines) are gathered up to KB_CHUNK bytes; a heading
   line starts a new chunk once the current one has KB_MIN bytes; a block longer than 1.5 * KB_CHUNK is cut on its own */
static void kb_chunk_doc(Kb *k, int doc)
{
    const char *s = k->d[doc].text;
    size_t n = k->d[doc].len, i = 0, ca = 0, ce = 0, ha = 0, hb = 0, cha = 0, chb = 0, lpos = 0;
    int have = 0, lno = 1, cl = 1;
#define KB_LINE_AT(pos)                 \
    do                                  \
    {                                   \
        for (; lpos < (pos); lpos++)    \
            if (s[lpos] == '\n')        \
                lno++;                  \
    } while (0)
    while (i < n)
    {
        size_t ba, bb;
        int head;
        while (i < n && (s[i] == '\n' || s[i] == ' ' || s[i] == '\t'))
            i++; /* blank lines */
        if (i >= n)
            break;
        ba = i;
        while (i < n && s[i] != '\n')
            i++;
        head = kb_is_head(s, ba, i);
        if (!head) /* a block: lines up to the next blank one (or heading) */
            while (i < n)
            {
                size_t j = i + 1, e;
                while (j < n && (s[j] == ' ' || s[j] == '\t'))
                    j++;
                if (j >= n || s[j] == '\n')
                    break;
                e = j;
                while (e < n && s[e] != '\n')
                    e++;
                if (kb_is_head(s, j, e))
                    break;
                i = e;
            }
        bb = i;
        if (have && ((head && ce - ca >= KB_MIN) || (bb - ca > KB_CHUNK && ce - ca >= KB_MIN) || bb - ba > KB_CHUNK * 3 / 2))
        {
            kb_add_chunk(k, doc, ca, ce, cl, cha, chb);
            have = 0;
        }
        if (bb - ba > KB_CHUNK * 3 / 2)
        { /* a long block: its own chunks */
            size_t p = ba;
            while (p < bb)
            {
                size_t q = kb_cut(s, p, bb, KB_CHUNK);
                KB_LINE_AT(p);
                kb_add_chunk(k, doc, p, q, lno, ha, hb);
                p = q;
                while (p < bb && (s[p] == ' ' || s[p] == '\n'))
                    p++;
            }
            continue;
        }
        if (!have)
        {
            ca = ba;
            KB_LINE_AT(ca);
            cl = lno;
            cha = head ? 0 : ha; /* a chunk starting with its heading needs no heading in front */
            chb = head ? 0 : hb;
            have = 1;
        }
        ce = bb;
        if (head)
            ha = ba, hb = bb;
    }
    if (have)
        kb_add_chunk(k, doc, ca, ce, cl, cha, chb);
#undef KB_LINE_AT
}
/* adds a document (text is taken over; \r and a BOM are removed) and cuts it into chunks */
static void kb_add_doc(Kb *k, const char *path, char *text)
{
    size_t r = 0, w = 0;
    KbDoc *d;
    if (!text)
        return;
    if ((unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF)
        r = 3;
    for (; text[r]; r++)
        if (text[r] != '\r')
            text[w++] = text[r] == '\t' ? ' ' : text[r];
    text[w] = 0;
    if (k->nd == k->capd)
    {
        k->capd = k->capd ? k->capd * 2 : 64;
        k->d = (KbDoc *)realloc(k->d, (size_t)k->capd * sizeof(KbDoc));
    }
    d = &k->d[k->nd++];
    d->path = xstrdup(path);
    d->text = text;
    d->len = w;
    k->bytes += w;
    kb_chunk_doc(k, k->nd - 1);
}

/* ---------- search ---------- */
/* ---------- index ---------- */
/* Trigrams never cross a word, so a chunk's trigrams are those of its words. The index (kb_index, built once by the
   scan thread) keeps every distinct word of the folder once, as its trigram hashes (vt from vo[i] to vo[i + 1]), and
   each chunk as the numbers of its words (varint bytes ws from wo[c] to wo[c + 1]) with its trigram count (clen). A
   search looks at each distinct word once (which query trigrams it has) and adds them up per chunk: one lookup per
   word instead of decoding and hashing every byte. The counts are the ones reading the text gives, so the hits are
   the same (kb_tests checks it bit for bit). */
#define KB_VDIV 2 /* no index when the distinct words' trigrams would take over 1/KB_VDIV of the text size (+ 4 MB):
                     text of mostly unique tokens (hex, base64) gains nothing from it */
static void kb_unindex(Kb *k)
{
    free(k->vt);
    free(k->vo);
    free(k->ws);
    free(k->wo);
    free(k->clen);
    k->vt = NULL;
    k->vo = NULL;
    k->ws = NULL;
    k->wo = NULL;
    k->clen = NULL;
    k->nv = 0;
    k->ctot = 0;
}
/* grows *p to hold at least need elements of es bytes; 0 = no memory (*p unchanged) */
static int kb_grow(void **p, size_t *cap, size_t need, size_t es)
{
    size_t nc;
    void *np;
    if (need <= *cap)
        return 1;
    nc = *cap ? *cap : 1024;
    while (nc < need)
        nc *= 2;
    np = realloc(*p, nc * es);
    if (!np)
        return 0;
    *p = np;
    *cap = nc;
    return 1;
}
typedef struct
{
    unsigned long long *hk; /* word table: hash of the trigram list (0 = empty slot) -> word number hv */
    int *hv;
    size_t hcap, vtcap, vocap, nvt, vmax;
} KbIdx;
/* the number of the word with trigrams t[0, n), added when new; -1 = no memory or too many distinct words */
static int kb_word_id(Kb *k, KbIdx *X, const unsigned *t, size_t n)
{
    unsigned long long h = 1469598103934665603ull;
    size_t s;
    int id;
    for (size_t i = 0; i < n; i++)
        h = (h ^ t[i]) * 1099511628211ull;
    if (!h)
        h = 1;
    s = (size_t)h & (X->hcap - 1);
    for (; X->hk[s]; s = (s + 1) & (X->hcap - 1))
        if (X->hk[s] == h)
        {
            int v = X->hv[s];
            if (k->vo[v + 1] - k->vo[v] == n && !memcmp(k->vt + k->vo[v], t, n * sizeof(unsigned)))
                return v;
        }
    if (X->nvt + n > X->vmax || k->nv >= 0x7FFFFFF0 || !kb_grow((void **)&k->vt, &X->vtcap, X->nvt + n, sizeof(unsigned)) ||
        !kb_grow((void **)&k->vo, &X->vocap, (size_t)k->nv + 2, sizeof(size_t)))
        return -1;
    memcpy(k->vt + X->nvt, t, n * sizeof(unsigned));
    X->nvt += n;
    id = k->nv++;
    k->vo[id] = X->nvt - n;
    k->vo[id + 1] = X->nvt;
    X->hk[s] = h;
    X->hv[s] = id;
    if (2 * (size_t)k->nv > X->hcap)
    { /* keep the table at most half full */
        size_t nc = X->hcap * 2;
        unsigned long long *nk = (unsigned long long *)calloc(nc, sizeof(unsigned long long));
        int *nv = (int *)malloc(nc * sizeof(int));
        if (!nk || !nv)
        {
            free(nk);
            free(nv);
            return -1;
        }
        for (size_t i = 0; i < X->hcap; i++)
            if (X->hk[i])
            {
                size_t t2 = (size_t)X->hk[i] & (nc - 1);
                while (nk[t2])
                    t2 = (t2 + 1) & (nc - 1);
                nk[t2] = X->hk[i];
                nv[t2] = X->hv[i];
            }
        free(X->hk);
        free(X->hv);
        X->hk = nk;
        X->hv = nv;
        X->hcap = nc;
    }
    return id;
}
/* Builds the search index of k (after the last kb_add_doc; the scan thread does it before installing the folder).
   Memory: 1-3 bytes per word of text plus the distinct words. Returns 1 when built; 0 without memory or for text of
   mostly unique tokens (then there is no index and kb_search reads the text). */
static int kb_index(Kb *k)
{
    KbIdx X = {0};
    unsigned *wt = NULL; /* the current word's trigrams */
    size_t wcap = 0, wscap = 0, nws = 0;
    int ok = 1;
    kb_unindex(k);
    if (!k->nc)
        return 0;
    X.vmax = (k->bytes / KB_VDIV + 4194304) / sizeof(unsigned);
    X.hcap = 65536;
    X.hk = (unsigned long long *)calloc(X.hcap, sizeof(unsigned long long));
    X.hv = (int *)malloc(X.hcap * sizeof(int));
    k->wo = (size_t *)malloc(((size_t)k->nc + 1) * sizeof(size_t));
    k->clen = (int *)malloc((size_t)k->nc * sizeof(int));
    if (!X.hk || !X.hv || !k->wo || !k->clen)
        ok = 0;
    for (int c = 0; ok && c < k->nc; c++)
    { /* the words of the chunk, as kb_tri cuts them */
        const KbChunk *ch = &k->c[c];
        const char *s = k->d[ch->doc].text + ch->a;
        size_t n = ch->b - ch->a, i = 0, wn = 0;
        unsigned p1 = 0, p2 = 0;
        long long m = 0;
        int word = 0;
        k->wo[c] = nws;
        while (ok && (i < n || word))
        {
            unsigned x = 0;
            int id;
            if (i < n)
                x = (unsigned char)s[i] < 0x80 ? kb_asc[(unsigned char)s[i++]] : kb_next(s, n, &i);
            if (!x && !word)
                continue;
            if (!kb_grow((void **)&wt, &wcap, wn + 2, sizeof(unsigned)))
            {
                ok = 0;
                break;
            }
            if (x)
            {
                if (!word)
                    p1 = p2 = 0, word = 1, wn = 0;
                wt[wn++] = kb_h3(p1, p2, x);
                p1 = p2;
                p2 = x;
                continue;
            }
            word = 0;
            wt[wn++] = kb_h3(p1, p2, 0); /* "yz " */
            m += (long long)wn;
            id = kb_word_id(k, &X, wt, wn);
            if (id < 0 || !kb_grow((void **)&k->ws, &wscap, nws + 5, 1))
            {
                ok = 0;
                break;
            }
            for (unsigned v = (unsigned)id;; v >>= 7)
            {
                k->ws[nws++] = (unsigned char)(v < 0x80 ? v : (v & 0x7F) | 0x80);
                if (v < 0x80)
                    break;
            }
        }
        if (ok)
        {
            k->clen[c] = (int)m;
            k->ctot += m;
        }
    }
    free(wt);
    free(X.hk);
    free(X.hv);
    if (!ok || !k->nv)
    {
        kb_unindex(k);
        return 0;
    }
    k->wo[k->nc] = nws;
    { /* give back the spare room */
        unsigned char *w2 = (unsigned char *)realloc(k->ws, nws);
        unsigned *v2 = (unsigned *)realloc(k->vt, X.nvt * sizeof(unsigned));
        if (w2)
            k->ws = w2;
        if (v2)
            k->vt = v2;
    }
    return 1;
}

static int kb_hit_cmp(const void *a, const void *b)
{
    double x = ((const KbHit *)a)->score, y = ((const KbHit *)b)->score;
    return x < y ? 1 : x > y ? -1 : 0;
}
/* very common words (folded) that say nothing about a document: English and Hungarian, 3+ letters */
static const char *const kb_stop[] = {
    "the", "and", "for", "are", "but", "not", "you", "all", "any", "can", "had", "her", "was", "one", "our", "out",
    "has", "his", "how", "its", "may", "now", "see", "who", "did", "get", "him", "let", "say", "she", "too", "use",
    "what", "when", "where", "which", "while", "with", "will", "from", "that", "this", "they", "them", "then",
    "than", "there", "their", "these", "those", "have", "been", "were", "would", "could", "should", "about", "into",
    "your", "more", "some", "such", "only", "also", "just", "very", "does", "here", "like", "why", "please",
    "hogy", "nem", "egy", "van", "vagy", "meg", "mar", "csak", "mint", "ami", "aki", "amely", "ezt", "azt", "ennek",
    "annak", "kell", "lesz", "volt", "nincs", "mert", "mit", "hany", "milyen", "melyik", "hol", "mikor", "miert",
    "hogyan", "lehet", "illetve", "pedig", "sem", "sok", "nagyon", "itt", "ott", "az", "ezek", "azok", "kerem",
    NULL};
static int kb_is_stop(const unsigned *w, int n)
{
    char a[16];
    if (n >= (int)sizeof a)
        return 0;
    for (int i = 0; i < n; i++)
        if (w[i] >= 0x80)
            return 0;
        else
            a[i] = (char)w[i];
    a[n] = 0;
    for (int i = 0; kb_stop[i]; i++)
        if (!strcmp(a, kb_stop[i]))
            return 1;
    return 0;
}
#define KB_WMAX 48    /* query words used */
#define KB_WMATCH 0.6 /* a word is in a chunk when this share of its trigrams is: other word forms still count */
typedef struct
{
    short t[34]; /* its trigrams: indices into the query's unique trigrams */
    int nt, df;
    double idf;
} KbWord;
/* the query's words: folded, without stopwords and 1-2 letter words (numbers of 2+ digits stay); each with its
   trigrams, which are also collected (unique) into qh / the lookup table tab+slot. Returns the word count. */
static int kb_qwords(const char *q, KbWord *W, unsigned *qh, int *nq, unsigned *tab, short *slot)
{
    size_t n = strlen(q), i = 0;
    unsigned w[33];
    int nw = 0, L = 0, digit = 0;
    for (;;)
    {
        unsigned x = i < n ? kb_next(q, n, &i) : 0;
        if (x)
        {
            if (L < 32)
                w[L++] = x;
            digit |= x >= '0' && x <= '9';
            continue;
        }
        if (L && (L >= 3 || (digit && L >= 2)) && !kb_is_stop(w, L) && nw < KB_WMAX)
        {
            KbWord *d = &W[nw];
            unsigned p1 = 0, p2 = 0;
            d->nt = 0;
            for (int j = 0; j <= L && *nq < KB_QMAX; j++)
            {
                unsigned c = j < L ? w[j] : 0, h = kb_h3(p1, p2, c), s = h & 1023;
                while (tab[s] && tab[s] != h)
                    s = (s + 1) & 1023;
                if (!tab[s])
                {
                    tab[s] = h;
                    slot[s] = (short)*nq;
                    qh[(*nq)++] = h;
                }
                d->t[d->nt++] = slot[s];
                p1 = p2;
                p2 = c;
            }
            { /* the same word twice counts once */
                int dup = 0;
                for (int v = 0; v < nw && !dup; v++)
                    dup = W[v].nt == d->nt && !memcmp(W[v].t, d->t, (size_t)d->nt * sizeof(short));
                if (!dup && d->nt)
                    nw++;
            }
        }
        L = 0;
        digit = 0;
        if (i >= n)
            break;
    }
    return nw;
}
static int kb_wmatch(const KbWord *w, const unsigned short *row)
{
    int m = 0;
    for (int j = 0; j < w->nt; j++)
        m += row[w->t[j]] > 0;
    return m >= w->nt * KB_WMATCH;
}
/* the best chunks for query q, at most maxk, best first. Ranked by BM25 over the trigrams of the query's words.
   A chunk counts only when it contains a query word that is not common in the folder (in at most half of the
   chunks) and at least mincov of the query words that occur in the folder at all (idf-weighted): words of the
   question itself ("how many", "jár") are usually in no document and do not count against it. Returns the count:
   0 also when the query has no word to search for ("ok", "thanks"). */
static int kb_search(const Kb *k, const char *q, KbHit *out, int maxk, double mincov)
{
    unsigned qh[KB_QMAX], tab[1024];
    short slot[1024];
    KbWord W[KB_WMAX];
    unsigned short *tf;
    double idf[KB_QMAX], avg = 0, k1 = 1.2, bb = 0.75, best = 0, known = 0;
    int nq = 0, nw, *df, *clen_own = NULL, *cand, ncand = 0, nh = 0, r = 0;
    const int *clen;
    KbHit *all;
    unsigned char *wm;
    if (!k || !k->nc || maxk <= 0)
        return 0;
    memset(tab, 0, sizeof tab);
    nw = kb_qwords(q, W, qh, &nq, tab, slot);
    if (!nw)
        return 0;
    cand = (int *)malloc((size_t)k->nc * sizeof(int)); /* the chunks with a query trigram; rows of tf / wm follow it */
    df = (int *)calloc((size_t)nq, sizeof(int));
    if (!k->ws)
        clen_own = (int *)malloc((size_t)k->nc * sizeof(int));
    clen = k->ws ? k->clen : clen_own;
    if (!cand || !df || !clen)
    {
        free(cand);
        free(df);
        free(clen_own);
        return 0;
    }
    if (k->ws)
    { /* index: which query trigrams each distinct word has (co[v] = 1 + start of its list in cl, -1 ends a list;
         0 = none), then per chunk the sum over its words */
        unsigned *co = (unsigned *)calloc((size_t)k->nv, sizeof(unsigned));
        short *cl = NULL;
        size_t ncl = 0, clcap = 0, tfcap = 0;
        int ok = co != NULL;
        tf = NULL;
        for (int v = 0; ok && v < k->nv; v++)
        {
            size_t st = ncl;
            for (size_t i = k->vo[v]; ok && i < k->vo[v + 1]; i++)
            {
                unsigned h = k->vt[i], s = h & 1023;
                while (tab[s] && tab[s] != h)
                    s = (s + 1) & 1023;
                if (tab[s])
                {
                    ok = kb_grow((void **)&cl, &clcap, ncl + 2, sizeof(short));
                    if (ok)
                        cl[ncl++] = slot[s];
                }
            }
            if (ok && ncl > st)
            {
                cl[ncl++] = -1;
                co[v] = (unsigned)st + 1;
            }
        }
        for (int c = 0; ok && c < k->nc; c++)
        {
            const unsigned char *p = k->ws + k->wo[c], *e = k->ws + k->wo[c + 1];
            unsigned short *row;
            int any = 0;
            if (!kb_grow((void **)&tf, &tfcap, (size_t)ncand + 1, (size_t)nq * sizeof(unsigned short)))
            {
                ok = 0;
                break;
            }
            row = tf + (size_t)ncand * (size_t)nq;
            memset(row, 0, (size_t)nq * sizeof(unsigned short));
            while (p < e)
            {
                unsigned v = 0, sh = 0, b;
                do
                {
                    b = *p++;
                    v |= (b & 0x7F) << sh;
                    sh += 7;
                } while (b & 0x80);
                if (co[v])
                    for (const short *t = cl + co[v] - 1; *t >= 0; t++)
                        if (row[*t] < 65535)
                            row[*t]++;
            }
            for (int j = 0; j < nq; j++)
                if (row[j])
                {
                    df[j]++;
                    any = 1;
                }
            if (any)
                cand[ncand++] = c;
        }
        free(co);
        free(cl);
        if (!ok)
        {
            free(tf);
            free(cand);
            free(df);
            return 0;
        }
        if (!tf)
            tf = (unsigned short *)malloc(sizeof(unsigned short)); /* no chunk has a query trigram */
        avg = (double)k->ctot;
    }
    else
    { /* no index: read every chunk */
        for (int c = 0; c < k->nc; c++)
            cand[ncand++] = c;
        tf = (unsigned short *)calloc((size_t)ncand * (size_t)nq, sizeof(unsigned short));
        for (int x = 0; tf && x < ncand; x++)
        {
            const KbChunk *ch = &k->c[x];
            unsigned short *row = tf + (size_t)x * (size_t)nq;
            size_t m = kb_count(k->d[ch->doc].text + ch->a, ch->b - ch->a, tab, slot, row);
            clen_own[x] = (int)m;
            avg += (double)m;
            for (int j = 0; j < nq; j++)
                if (row[j])
                    df[j]++;
        }
    }
    if (!tf)
    {
        free(cand);
        free(df);
        free(clen_own);
        return 0;
    }
    avg /= k->nc;
    if (avg < 1)
        avg = 1;
    for (int j = 0; j < nq; j++)
        idf[j] = log(1.0 + ((double)k->nc - df[j] + 0.5) / (df[j] + 0.5));
    wm = (unsigned char *)calloc((size_t)(ncand ? ncand : 1) * (size_t)nw, 1); /* word v is in chunk cand[x] */
    all = (KbHit *)malloc((size_t)(ncand ? ncand : 1) * sizeof(KbHit));
    if (!wm || !all)
    {
        free(wm);
        free(all);
        free(tf);
        free(cand);
        free(df);
        free(clen_own);
        return 0;
    }
    for (int v = 0; v < nw; v++)
        W[v].df = 0;
    for (int x = 0; x < ncand; x++)
        for (int v = 0; v < nw; v++)
            if (kb_wmatch(&W[v], tf + (size_t)x * (size_t)nq))
            {
                wm[(size_t)x * (size_t)nw + v] = 1;
                W[v].df++;
            }
    for (int v = 0; v < nw; v++)
    {
        W[v].idf = log(1.0 + ((double)k->nc - W[v].df + 0.5) / (W[v].df + 0.5));
        if (W[v].df)
            known += W[v].idf;
    }
    for (int x = 0; x < ncand; x++)
    {
        int c = cand[x];
        const unsigned short *row = tf + (size_t)x * (size_t)nq;
        const unsigned char *m = wm + (size_t)x * (size_t)nw;
        double sc = 0, cov = 0, norm = k1 * (1 - bb + bb * clen[c] / avg);
        int rare = 0;
        for (int v = 0; v < nw; v++)
            if (m[v])
            {
                cov += W[v].idf;
                rare |= W[v].df * 2 <= k->nc || W[v].df == 1;
            }
        cov = known > 0 ? cov / known : 0;
        if (!rare || cov < mincov)
            continue;
        for (int j = 0; j < nq; j++)
            if (row[j])
                sc += idf[j] * row[j] * (k1 + 1) / (row[j] + norm);
        if (sc > 0)
        {
            all[nh].chunk = c;
            all[nh].score = sc;
            all[nh].cov = cov;
            nh++;
        }
    }
    qsort(all, (size_t)nh, sizeof(KbHit), kb_hit_cmp);
    if (nh)
        best = all[0].score;
    for (int i = 0; i < nh && r < maxk; i++)
        if (all[i].score >= best * KB_RELMIN)
            out[r++] = all[i];
    free(all);
    free(wm);
    free(tf);
    free(cand);
    free(df);
    free(clen_own);
    return r;
}
/* a short message that points back to the conversation ("and for part-timers?", "what if that fails?", "és ha
   nem megy?"): its topic is in the previous message. Keyword search cannot tell what "that" means, so the previous
   message is searched only for such messages; otherwise "thanks" or "write a haiku" after a question about the VPN
   would get VPN passages. Up to 12 words, one of them a word that refers back (English, Hungarian; folded). */
static int kb_is_followup(const char *s)
{
    static const char *const ref[] = {"it", "its", "that", "this", "these", "those", "they", "them", "there", "then",
                                      "also", "and", "else", "same", "ez", "az", "ezt", "azt", "ezek", "azok", "ennek",
                                      "annak", "erre", "arra", "ebben", "abban", "ezzel", "azzal", "errol", "arrol",
                                      "akkor", "es", "meg", "hat", NULL};
    size_t n = strlen(s), i = 0;
    char w[16];
    int L = 0, ascii = 1, words = 0, hit = 0;
    for (;;)
    {
        unsigned x = i < n ? kb_next(s, n, &i) : 0;
        if (x)
        {
            if (x >= 0x80)
                ascii = 0;
            else if (L < (int)sizeof w - 1)
                w[L++] = (char)x;
            else
                ascii = 0; /* too long to be one of them */
            continue;
        }
        if (L || !ascii)
        {
            words++;
            w[L] = 0;
            for (int k = 0; ascii && ref[k] && !hit; k++)
                hit = !strcmp(w, ref[k]);
        }
        L = 0;
        ascii = 1;
        if (i >= n)
            break;
    }
    return hit && words <= 12;
}
/* the text attached for a hit: the heading above the chunk (when it does not start with it), then the chunk */
static char *kb_passage(const Kb *k, int c)
{
    const KbChunk *ch = &k->c[c];
    const char *t = k->d[ch->doc].text;
    SB o = {0};
    if (ch->hb > ch->ha)
    {
        sb_add(&o, t + ch->ha, ch->hb - ch->ha);
        sb_puts(&o, "\n...\n");
    }
    sb_add(&o, t + ch->a, ch->b - ch->a);
    return o.p ? o.p : xstrdup("");
}

/* ---------- the source of an attached passage ---------- */
#define KB_ATT_PRE "knowledge: "
/* "knowledge: <path>, line N" (kb_ui.h kb_att_name) -> the path inside the folder; 0 = not such a name. Chats can be
   imported, so the path is not trusted: only a plain relative one passes (no drive, stream, root, "." or "..") */
static int kb_att_path(const char *name, char *path, size_t n)
{
    size_t pl = strlen(KB_ATT_PRE), L;
    const char *e = NULL, *q;
    if (!name || strncmp(name, KB_ATT_PRE, pl))
        return 0;
    name += pl;
    for (q = name; (q = strstr(q, ", line ")) != NULL; q += 7)
        e = q; /* the last one: a file name may hold the same words */
    if (!e || e[7] < '0' || e[7] > '9')
        return 0;
    for (q = e + 7; *q; q++)
        if (*q < '0' || *q > '9')
            return 0;
    L = (size_t)(e - name);
    if (!L || L >= n)
        return 0;
    memcpy(path, name, L);
    path[L] = 0;
    for (q = path; *q;)
    { /* each part of the path */
        size_t k = strcspn(q, "\\/");
        if (!k || q[k - 1] == '.' || q[k - 1] == ' ') /* Windows drops these at a name's end: "..", ".. " */
            return 0;
        for (size_t i = 0; i < k; i++)
            if ((unsigned char)q[i] < 32 || strchr(":*?\"<>|", q[i]))
                return 0;
        q += k;
        if (*q && !*++q)
            return 0;
    }
    return 1;
}
/* may a click open this file with its program? Documents only: the folder may also hold scripts (.bat, .js, .ps1),
   which opening would run */
static int kb_open_ok(const char *path)
{
    static const char *const ok[] = {"pdf", "docx", "xlsx", "txt", "md", "csv", "log"};
    const char *d = strrchr(path, '.');
    char x[8];
    size_t i = 0;
    if (!d || strlen(d + 1) >= sizeof x)
        return 0;
    for (d++; *d; d++)
        x[i++] = (char)(*d >= 'A' && *d <= 'Z' ? *d + 32 : *d);
    x[i] = 0;
    for (i = 0; i < sizeof ok / sizeof ok[0]; i++)
        if (!strcmp(x, ok[i]))
            return 1;
    return 0;
}

#endif /* LLAMAC_KB_H */
