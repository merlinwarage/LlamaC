/* update_core.h - App update, the portable part (needs util.h, json.h, inflate.h, docs.h): version compare, the
   GitHub "latest release" answer, SHA-256 and CRC-32, and taking llamac.exe and README.md out of the release zip
   with checks. The network, the file swap and the restart are in update.h. Tests: tests/update_tests.c. */
#ifndef LLAMAC_UPDATE_CORE_H
#define LLAMAC_UPDATE_CORE_H

#define UPD_REPO "merlinwarage/LlamaC"
#define UPD_API "https://api.github.com/repos/" UPD_REPO "/releases/latest"
#define UPD_DL_PREFIX "https://github.com/" UPD_REPO "/releases/download/" /* assets must come from here */
#define UPD_MAX_ZIP (64u * 1024 * 1024)

/* "v4.3.0" / "4.3" / "4.3.0-beta" -> up to 4 numbers; a missing part is 0, a suffix is ignored */
static void upd_ver_parse(const char *s, long v[4])
{
    v[0] = v[1] = v[2] = v[3] = 0;
    if (!s)
        return;
    while (*s == ' ' || *s == 'v' || *s == 'V')
        s++;
    for (int i = 0; i < 4 && *s >= '0' && *s <= '9'; i++)
    {
        long n = 0;
        while (*s >= '0' && *s <= '9')
        {
            if (n < 100000000)
                n = n * 10 + (*s - '0');
            s++;
        }
        v[i] = n;
        if (*s != '.')
            break;
        s++;
    }
}
/* <0: a older than b, 0 same, >0 newer */
static int upd_ver_cmp(const char *a, const char *b)
{
    long x[4], y[4];
    upd_ver_parse(a, x);
    upd_ver_parse(b, y);
    for (int i = 0; i < 4; i++)
        if (x[i] != y[i])
            return x[i] < y[i] ? -1 : 1;
    return 0;
}
/* "v4.3.0" -> "4.3.0" */
static const char *upd_ver_bare(const char *tag)
{
    while (tag && (*tag == 'v' || *tag == 'V'))
        tag++;
    return tag ? tag : "";
}

/* ---------- the latest release ---------- */
typedef struct
{
    char tag[64], page[300];
    char asset[160], url[600], sha[65]; /* sha: lower-case hex of the asset's sha256 digest, "" = none given */
    double size;
    char *notes; /* release body, malloc'd */
} UpdRel;
static void upd_rel_free(UpdRel *r)
{
    if (!r)
        return;
    free(r->notes);
    r->notes = NULL;
}
static int upd_ends(const char *s, const char *suf)
{
    size_t a = strlen(s), b = strlen(suf);
    if (a < b)
        return 0;
    for (size_t i = 0; i < b; i++)
        if (tolower((unsigned char)s[a - b + i]) != tolower((unsigned char)suf[i]))
            return 0;
    return 1;
}
/* GET /releases/latest answer -> r. 0 with err when it is not a usable release. The zip asset is the one with
   "64" in its name (llamac-v4.3.0_w32_64.zip), else the first .zip; it must be on this repository's download path. */
static int upd_parse(const char *json, UpdRel *r, char *err, size_t es)
{
    J *j = json ? json_parse(json) : NULL, *as, *pick = NULL;
    const char *t;
    memset(r, 0, sizeof *r);
    err[0] = 0;
    if (!j || j->t != J_OBJ)
    {
        snprintf(err, es, "GitHub sent an answer that is not a release");
        j_free(j);
        return 0;
    }
    t = j_str(j_get(j, "tag_name"));
    if (!t || !*t || strlen(t) >= sizeof r->tag)
    {
        t = j_str(j_get(j, "message")); /* rate limit, not found ... */
        snprintf(err, es, "no release found%s%.200s", t ? ": " : "", t ? t : "");
        j_free(j);
        return 0;
    }
    snprintf(r->tag, sizeof r->tag, "%s", t);
    t = j_str(j_get(j, "html_url"));
    snprintf(r->page, sizeof r->page, "%s", t && !strncmp(t, "https://github.com/", 19) ? t : "https://github.com/" UPD_REPO "/releases");
    t = j_str(j_get(j, "body"));
    r->notes = xstrdup(t ? t : "");
    as = j_get(j, "assets");
    for (int pass = 0; pass < 2 && !pick; pass++)
        for (J *a = as && as->t == J_ARR ? as->child : NULL; a && !pick; a = a->next)
        {
            const char *nm = j_str(j_get(a, "name"));
            if (nm && upd_ends(nm, ".zip") && (pass || strstr(nm, "64")))
                pick = a;
        }
    if (pick)
    {
        const char *nm = j_str(j_get(pick, "name")), *u = j_str(j_get(pick, "browser_download_url")), *d = j_str(j_get(pick, "digest"));
        snprintf(r->asset, sizeof r->asset, "%s", nm);
        if (u && !strncmp(u, UPD_DL_PREFIX, strlen(UPD_DL_PREFIX)) && strlen(u) < sizeof r->url && !strchr(u, '"'))
            snprintf(r->url, sizeof r->url, "%s", u);
        r->size = j_num(j_get(pick, "size"), 0);
        if (d && !strncmp(d, "sha256:", 7) && strlen(d + 7) == 64)
        {
            int ok = 1;
            for (int i = 0; i < 64; i++)
            {
                char c = (char)tolower((unsigned char)d[7 + i]);
                if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
                    ok = 0;
                r->sha[i] = c;
            }
            r->sha[64] = 0;
            if (!ok)
                r->sha[0] = 0;
        }
    }
    j_free(j);
    return 1;
}
/* the release body (Markdown) as plain text for a dialog: no **, no #, at most max bytes, cut at a line end */
static char *upd_notes_text(const char *md, size_t max)
{
    SB o = {0};
    const char *p = md ? md : "";
    while (*p && o.n < max)
    {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p), k = 0;
        while (n && (p[n - 1] == '\r' || p[n - 1] == ' '))
            n--;
        while (k < n && p[k] == '#')
            k++;
        while (k < n && p[k] == ' ' && k && p[k - 1] == '#')
            k++;
        if (o.n + (n - k) + 1 > max && o.n)
        {
            sb_puts(&o, "...\n");
            break;
        }
        if (!(n == k && o.n && o.p[o.n - 1] == '\n' && o.n >= 2 && o.p[o.n - 2] == '\n')) /* no double blank lines */
        {
            for (size_t i = k; i < n; i++)
            {
                if (p[i] == '*' && i + 1 < n && p[i + 1] == '*')
                {
                    i++;
                    continue;
                }
                if (p[i] == '-' && i == k && i + 1 < n && p[i + 1] == ' ')
                {
                    sb_puts(&o, "\xE2\x80\xA2"); /* bullet */
                    continue;
                }
                sb_putc(&o, p[i]);
            }
            sb_putc(&o, '\n');
        }
        p += n;
        while (*p && *p != '\n')
            p++;
        if (*p)
            p++;
    }
    while (o.n && (o.p[o.n - 1] == '\n'))
        o.p[--o.n] = 0;
    return o.p ? o.p : xstrdup("");
}

/* ---------- SHA-256 (FIPS 180-4) ---------- */
typedef struct
{
    unsigned int h[8];
    unsigned char b[64];
    unsigned long long len;
    unsigned nb;
} Sha256;
#define SHA_ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))
static void sha256_block(Sha256 *s, const unsigned char *p)
{
    static const unsigned int K[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
        0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
        0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
        0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
        0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
        0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    unsigned int w[64], a, b, c, d, e, f, g, h;
    for (int i = 0; i < 16; i++)
        w[i] = (unsigned int)p[i * 4] << 24 | (unsigned int)p[i * 4 + 1] << 16 | (unsigned int)p[i * 4 + 2] << 8 | p[i * 4 + 3];
    for (int i = 16; i < 64; i++)
    {
        unsigned int s0 = SHA_ROR(w[i - 15], 7) ^ SHA_ROR(w[i - 15], 18) ^ (w[i - 15] >> 3);
        unsigned int s1 = SHA_ROR(w[i - 2], 17) ^ SHA_ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = s->h[0], b = s->h[1], c = s->h[2], d = s->h[3], e = s->h[4], f = s->h[5], g = s->h[6], h = s->h[7];
    for (int i = 0; i < 64; i++)
    {
        unsigned int t1 = h + (SHA_ROR(e, 6) ^ SHA_ROR(e, 11) ^ SHA_ROR(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
        unsigned int t2 = (SHA_ROR(a, 2) ^ SHA_ROR(a, 13) ^ SHA_ROR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g, g = f, f = e, e = d + t1, d = c, c = b, b = a, a = t1 + t2;
    }
    s->h[0] += a, s->h[1] += b, s->h[2] += c, s->h[3] += d, s->h[4] += e, s->h[5] += f, s->h[6] += g, s->h[7] += h;
}
static void sha256_init(Sha256 *s)
{
    static const unsigned int H0[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    memset(s, 0, sizeof *s);
    memcpy(s->h, H0, sizeof H0);
}
static void sha256_add(Sha256 *s, const unsigned char *p, size_t n)
{
    s->len += n;
    while (n)
    {
        size_t k = 64 - s->nb < n ? 64 - s->nb : n;
        memcpy(s->b + s->nb, p, k);
        s->nb += (unsigned)k, p += k, n -= k;
        if (s->nb == 64)
        {
            sha256_block(s, s->b);
            s->nb = 0;
        }
    }
}
/* hex: 65 bytes */
static void sha256_hex(Sha256 *s, char *hex)
{
    unsigned long long bits = s->len * 8;
    unsigned char pad = 0x80, z = 0, lb[8];
    sha256_add(s, &pad, 1);
    while (s->nb != 56)
        sha256_add(s, &z, 1);
    for (int i = 0; i < 8; i++)
        lb[i] = (unsigned char)(bits >> (56 - 8 * i));
    sha256_add(s, lb, 8);
    for (int i = 0; i < 32; i++)
        snprintf(hex + i * 2, 3, "%02x", (s->h[i / 4] >> (24 - 8 * (i % 4))) & 0xff);
}
static void sha256_buf(const unsigned char *p, size_t n, char *hex)
{
    Sha256 s;
    sha256_init(&s);
    sha256_add(&s, p, n);
    sha256_hex(&s, hex);
}

static unsigned upd_crc32(const unsigned char *p, size_t n)
{
    unsigned c = 0xFFFFFFFFu;
    while (n--)
    {
        c ^= *p++;
        for (int k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1)));
    }
    return ~c;
}

/* a 64-bit Windows program: MZ, a PE header, machine x64, a sane size */
static int upd_is_pe64(const unsigned char *p, size_t n)
{
    size_t pe;
    if (n < 64 * 1024 || p[0] != 'M' || p[1] != 'Z')
        return 0;
    pe = zr32(p + 0x3C);
    if (pe + 6 > n || memcmp(p + pe, "PE\0\0", 4))
        return 0;
    return zr16(p + pe + 4) == 0x8664;
}

/* The downloaded zip: size and SHA-256 as GitHub listed them, then llamac.exe (CRC, size, x64 program) and
   README.md (optional) taken out. Nothing else in the zip is used. 1 = ok. */
static int upd_unpack(const unsigned char *z, size_t n, const UpdRel *r, char **exe, size_t *exen, char **readme, size_t *rdn,
                      char *err, size_t es)
{
    char hex[65];
    unsigned crc = 0, usz = 0;
    *exe = *readme = NULL;
    *exen = *rdn = 0;
    if (r->size > 0 && (double)n != r->size)
    {
        snprintf(err, es, "the download is %zu bytes, GitHub lists %.0f", n, r->size);
        return 0;
    }
    if (!r->sha[0])
    {
        snprintf(err, es, "the release gives no SHA-256 checksum for %s, so the download cannot be checked", r->asset);
        return 0;
    }
    sha256_buf(z, n, hex);
    if (strcmp(hex, r->sha))
    {
        snprintf(err, es, "checksum mismatch: the download is not the file GitHub lists (sha256 %.16s..., expected %.16s...)", hex, r->sha);
        return 0;
    }
    *exe = zip_get_n(z, n, "llamac.exe", exen, &crc, &usz);
    if (!*exe)
    {
        snprintf(err, es, "llamac.exe is not in %s", r->asset);
        return 0;
    }
    if (*exen != usz || upd_crc32((const unsigned char *)*exe, *exen) != crc || !upd_is_pe64((const unsigned char *)*exe, *exen))
    {
        snprintf(err, es, "llamac.exe in %s is damaged or not a 64-bit Windows program", r->asset);
        free(*exe);
        *exe = NULL;
        return 0;
    }
    *readme = zip_get_n(z, n, "README.md", rdn, &crc, &usz);
    if (*readme && (*rdn != usz || upd_crc32((const unsigned char *)*readme, *rdn) != crc))
    { /* optional: a damaged README is left out, the program is still updated */
        free(*readme);
        *readme = NULL;
        *rdn = 0;
    }
    return 1;
}

#endif /* LLAMAC_UPDATE_CORE_H */
