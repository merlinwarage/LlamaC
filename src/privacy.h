/* privacy.h - finds identifiers and secrets in outgoing text and swaps them for placeholders (portable, no Windows
   APIs). Used for requests that leave the local network (privacy_ui.h decides when).

   A value found once gets one entry: masked ("[PRIVATE_EMAIL_1]") or allowed (sent as it is). The same value always
   gets the same placeholder, so an unchanged history produces the same request bytes. Replies are restored with
   priv_unmask, so the stored chat keeps the real values.

   Pattern matching only: names, addresses and health details are NOT recognised. */
#ifndef LLAMAC_PRIVACY_H
#define LLAMAC_PRIVACY_H

enum
{
    PK_KEY, /* private key block, API key / token */
    PK_SECRET, /* the value of password=..., api_key: ... */
    PK_EMAIL,
    PK_IBAN,
    PK_CARD,
    PK_TAJ,
    PK_TAXID,
    PK_IDCARD,
    PK_PHONE,
    PK_COUNT
};
static const char *const PRIV_TAG[PK_COUNT] = {"KEY", "SECRET", "EMAIL", "IBAN", "CARD", "TAJ", "TAXID", "IDCARD", "PHONE"};
static const char *const PRIV_NAME[PK_COUNT] = {"key or token", "password or secret", "e-mail address", "bank account (IBAN)",
                                                "payment card number", "TAJ number", "tax ID", "ID card number",
                                                "phone number"};
typedef struct
{
    size_t at, len;
    int kind;
} PrivHit;

static int pv_dig(char c) { return c >= '0' && c <= '9'; }
static int pv_up(char c) { return c >= 'A' && c <= 'Z'; }
static int pv_alnum(char c) { return pv_dig(c) || pv_up(c) || (c >= 'a' && c <= 'z'); }
static int pv_word(char c) { return pv_alnum(c) || c == '_' || (unsigned char)c >= 0x80; }
static int pv_tok(char c) { return pv_alnum(c) || c == '_' || c == '-'; }
static int pv_ieq(const char *s, size_t n, const char *lit)
{
    size_t i = 0;
    for (; lit[i]; i++)
    {
        char c;
        if (i >= n)
            return 0;
        c = s[i];
        if (pv_up(c))
            c = (char)(c + 32);
        if (c != lit[i])
            return 0;
    }
    return 1;
}
/* the digit run ends here: not followed by a letter, a digit or ".5" / ",5" */
static int pv_num_end(const char *s, size_t n, size_t i)
{
    if (i >= n)
        return 1;
    if (pv_word(s[i]))
        return 0;
    return !((s[i] == '.' || s[i] == ',' || s[i] == '-') && i + 1 < n && pv_dig(s[i + 1]));
}

/* ---------- check digits ---------- */
static int priv_taj_ok(const char *d) /* 9 digits: 1..8 weighted 3,7,3,7.. mod 10 = the 9th */
{
    int s = 0, any = 0;
    for (int i = 0; i < 8; i++)
    {
        s += (d[i] - '0') * ((i & 1) ? 7 : 3);
        any |= d[i] != '0';
    }
    return any && s % 10 == d[8] - '0';
}
static int priv_taxid_ok(const char *d) /* Hungarian tax ID: starts with 8; sum of digit i * i (1..9) mod 11 = the 10th */
{
    int s = 0;
    for (int i = 0; i < 9; i++)
        s += (d[i] - '0') * (i + 1);
    return d[0] == '8' && s % 11 == d[9] - '0';
}
static int priv_luhn_ok(const char *d, int nd)
{
    int s = 0;
    for (int i = 0; i < nd; i++)
    {
        int v = d[nd - 1 - i] - '0';
        if (i & 1)
            v = v * 2 > 9 ? v * 2 - 9 : v * 2;
        s += v;
    }
    return s % 10 == 0;
}
static int priv_iban_ok(const char *c, int nc) /* letters and digits without blanks; ISO 13616 mod 97 */
{
    int r = 0;
    if (nc < 15 || nc > 34)
        return 0;
    for (int k = 0; k < nc; k++)
    {
        char ch = c[(k + 4) % nc];
        if (pv_dig(ch))
            r = (r * 10 + ch - '0') % 97;
        else
            r = (r * 100 + ch - 'A' + 10) % 97;
    }
    return r == 1;
}

/* ---------- the matchers: the length of a match at s[i], 0 = none ---------- */
static size_t pv_private_key(const char *s, size_t n, size_t i)
{
    size_t j, k;
    if (n - i < 11 || memcmp(s + i, "-----BEGIN ", 11))
        return 0;
    for (j = i + 11; j + 16 <= n && j < i + 80; j++)
        if (!memcmp(s + j, "PRIVATE KEY", 11))
            break;
    if (j + 16 > n || j >= i + 80)
        return 0;
    for (k = j + 11; k + 9 <= n; k++)
        if (!memcmp(s + k, "-----END ", 9))
        {
            for (k += 9; k + 5 <= n; k++)
                if (!memcmp(s + k, "-----", 5))
                    return k + 5 - i;
            break;
        }
    return n - i; /* no end line: everything after it is key material */
}
static size_t pv_api_key(const char *s, size_t n, size_t i)
{
    static const struct
    {
        const char *pre;
        int min;
    } P[] = {{"sk-", 20}, {"ghp_", 20}, {"gho_", 20}, {"ghs_", 20}, {"github_pat_", 20}, {"AKIA", 16}, {"AIza", 30},
             {"xoxb-", 10}, {"xoxp-", 10}, {"xoxa-", 10}, {"glpat-", 16}, {"hf_", 30}, {"gsk_", 30}, {"npm_", 30},
             {"sk_live_", 16}, {"rk_live_", 16}, {NULL, 0}};
    for (int p = 0; P[p].pre; p++)
    {
        size_t L = strlen(P[p].pre), j;
        int dig = p != 0; /* "sk-loading-spinner-container" is a CSS class: an sk- key has digits */
        if (n - i < L || memcmp(s + i, P[p].pre, L))
            continue;
        for (j = i + L; j < n && pv_tok(s[j]); j++)
            dig |= pv_dig(s[j]);
        if (dig && j - i - L >= (size_t)P[p].min)
            return j - i;
    }
    if (n - i > 40 && !memcmp(s + i, "eyJ", 3))
    { /* a JSON web token: three base64url parts, the second also starts with eyJ */
        size_t j = i, part = 0, start = i;
        while (part < 3)
        {
            while (j < n && pv_tok(s[j]))
                j++;
            if (j - start < 8 || (part == 1 && memcmp(s + start, "eyJ", 3)))
                return 0;
            if (++part == 3)
                return j - i;
            if (j >= n || s[j] != '.')
                return 0;
            start = ++j;
        }
    }
    return 0;
}
/* "password = hunter2!", "api_key": "...", "Authorization: Bearer ..." - *val is where the value starts. Source code and
   configuration are full of these words, so what looks like code, a path, a label or a type name is left alone. */
static size_t pv_secret(const char *s, size_t n, size_t i, size_t *val)
{
    static const struct
    {
        const char *w;
        int pw; /* 1 a password: people choose words, keys and tokens have digits; 2 several words are no label */
    } KW[] = {{"password", 1}, {"passwd", 1}, {"passphrase", 2}, {"pwd", 1}, {"jelsz\xC3\xB3", 1}, {"jelszo", 1},
              {"api_key", 0}, {"apikey", 0}, {"api-key", 0}, {"secret_access_key", 0}, {"secret_key", 0}, {"client_secret", 0},
              {"secret", 0}, {"access_key", 0}, {"access_token", 0}, {"token", 0}, {NULL, 0}};
    static const char *const WORD[] = {"string", "text", "password", "null", "none", "true", "false", "undefined", NULL};
    if (pv_ieq(s + i, n - i, "bearer "))
    {
        size_t j = i + 7, e;
        int dig = 0;
        for (e = j; e < n && (pv_tok(s[e]) || strchr(".~+/=", s[e])) && s[e]; e++)
            dig |= pv_dig(s[e]);
        if (!dig || e - j < 16)
            return 0;
        *val = j;
        return e - j;
    }
    for (int k = 0; KW[k].w; k++)
    {
        size_t j = i + strlen(KW[k].w), e;
        char q = 0;
        int letter = 0, digit = 0, sym = 0, dash = 0, blank = 0, other = 0, brace = 0, path;
        if (!pv_ieq(s + i, n - i, KW[k].w))
            continue;
        if (j < n && (s[j] == '"' || s[j] == '\''))
            j++; /* a quoted key name */
        while (j < n && (s[j] == ' ' || s[j] == '\t'))
            j++;
        if (j >= n || (s[j] != ':' && s[j] != '='))
            continue; /* "secret_key" also starts with "secret" */
        j++;
        while (j < n && (s[j] == ' ' || s[j] == '\t'))
            j++;
        if (j < n && (s[j] == '"' || s[j] == '\''))
            q = s[j++];
        if (j >= n || strchr("$%<{[*(=", s[j]) || (j + 2 < n && s[j + 1] == ':' && (s[j + 2] == '\\' || s[j + 2] == '/')))
            return 0; /* a variable, a placeholder or a path */
        path = s[j] == '/' || s[j] == '~';
        for (e = j; e < n && s[e] != '\n' && s[e] != '\r'; e++)
        {
            if (q ? s[e] == q : (s[e] == ' ' || s[e] == '\t' || s[e] == ',' || s[e] == ';' || s[e] == '"'))
                break;
            if (e - j > 200 || (brace && s[e] == '}') || (!q && (s[e] == '(' || s[e] == ')')) ||
                (s[e] == '[' && pv_ieq(s + e, n - e, "[private_")))
                return 0; /* code: password = read_password(); a template: "x{name}"; masked already */
            brace |= s[e] == '{';
            if (q && s[e] == '\\' && e + 1 < n && s[e + 1] != '\n')
            { /* an escaped quote does not end it */
                e++;
                sym = 1;
            }
            else if (pv_dig(s[e]))
                digit = 1;
            else if (pv_alnum(s[e]))
                letter = 1;
            else if (strchr("!@#%^&*+=~?", s[e]))
                sym = 1;
            else if (s[e] == '-')
                dash = 1;
            else if (s[e] == ' ')
                blank = 1;
            else
                other = other || strchr("[]>|", s[e]) ? 1 : other; /* tok->next, tokens[i] */
        }
        if (e - j < 4 || (blank && !digit && !sym && KW[k].pw != 2) || (path && (KW[k].pw || e - j < 30)))
            return 0; /* too short, a label ("password": "Your password") or a path (a long base64 key can start with /) */
        if (KW[k].pw)
        {
            if (!q && !(letter && (digit || sym)))
                return 0; /* "password: then wait" */
            for (int w = 0; WORD[w]; w++)
                if (e - j == strlen(WORD[w]) && pv_ieq(s + j, e - j, WORD[w]))
                    return 0;
        }
        else if (q ? !digit && !sym && !dash : !digit || !letter || other || e - j < 8)
            return 0; /* "token": "string", token = str+len */
        *val = j;
        return e - j;
    }
    return 0;
}
static int pv_local(char c) { return pv_alnum(c) || c == '.' || c == '_' || c == '%' || c == '+' || c == '-'; }
/* at the '@' at s[i]: the whole address (*from = its start) */
static size_t pv_email(const char *s, size_t n, size_t i, size_t floor, size_t *from)
{
    static const char *const IMG[] = {"png", "jpg", "jpeg", "gif", "svg", "webp", NULL};
    size_t a = i, e = i + 1, dot = 0, tld = 0;
    while (a > floor && pv_local(s[a - 1]))
        a--;
    if (a > 0 && s[a - 1] == '\\' && strchr("nrtbf", s[a]) && a + 1 < i)
        a++; /* the letter of an escape in source code or JSON text: "\njane@corp.hu" */
    else if (a > 0 && s[a - 1] == '\\' && s[a] == 'u' && a + 5 < i)
        a += 5; /* a \u escape */
    while (e < n && (pv_alnum(s[e]) || s[e] == '-' || s[e] == '.'))
        e++;
    while (e > i + 1 && (s[e - 1] == '.' || s[e - 1] == '-'))
        e--;
    for (size_t j = i + 1; j < e; j++)
        if (s[j] == '.')
            dot = j;
    if (a == i || !dot || dot == i + 1)
        return 0;
    for (size_t j = dot + 1; j < e; j++, tld++)
        if (pv_dig(s[j]))
            return 0;
    if (tld < 2)
        return 0;
    if (i - a == 3 && !memcmp(s + a, "git", 3))
        return 0; /* git@github.com:user/repo */
    if (pv_dig(s[i + 1]) && s[i + 2] == 'x' && s[i + 3] == '.')
        return 0; /* icon@2x.png */
    for (int k = 0; IMG[k]; k++)
        if (tld == strlen(IMG[k]) && pv_ieq(s + dot + 1, tld, IMG[k]))
            return 0; /* logo@dark.svg */
    if ((e - i - 1 >= 11 && pv_ieq(s + i + 1, n - i - 1, "example.")) || pv_ieq(s + i + 1, n - i - 1, "users.noreply."))
        return 0; /* documentation and no-reply addresses */
    *from = a;
    return e - a;
}
static size_t pv_iban(const char *s, size_t n, size_t i)
{
    char c[40];
    int nc = 0;
    size_t j = i, best = 0;
    if (n - i < 15 || !pv_up(s[i]) || !pv_up(s[i + 1]) || !pv_dig(s[i + 2]) || !pv_dig(s[i + 3]))
        return 0;
    while (j < n && nc < 34)
    {
        if (pv_up(s[j]) || pv_dig(s[j]))
            c[nc++] = s[j++];
        else if (s[j] == ' ' && nc % 4 == 0 && j + 1 < n && (pv_up(s[j + 1]) || pv_dig(s[j + 1])))
            j++;
        else
            break;
        if ((j >= n || !pv_word(s[j])) && priv_iban_ok(c, nc))
            best = j - i;
    }
    return best;
}
/* digits in the given groups ("333" = 3-3-3) with one blank or '-' between them: the end, 0 = not this shape.
   The digits go to d. */
static size_t pv_shape(const char *s, size_t n, size_t i, const char *shape, char *d)
{
    size_t j = i;
    int nd = 0;
    for (int g = 0; shape[g]; g++)
    {
        if (g)
        {
            if (j >= n || (s[j] != ' ' && s[j] != '-'))
                return 0;
            j++;
        }
        for (int k = 0; k < shape[g] - '0'; k++, j++)
        {
            if (j >= n || !pv_dig(s[j]))
                return 0;
            d[nd++] = s[j];
        }
    }
    return pv_num_end(s, n, j) ? j : 0;
}
/* an international ('+') or Hungarian ("06 ...") phone number */
static size_t pv_phone(const char *s, size_t n, size_t i)
{
    char d[24];
    int nd = 0, ng = 1, g1 = 0, plus = s[i] == '+';
    size_t j = i + (plus ? 1 : 0), end = j;
    if (j >= n || (plus ? s[j] < '1' || s[j] > '9' : s[j] != '0'))
        return 0;
    while (j < n && nd < 16)
    {
        if (pv_dig(s[j]))
        {
            d[nd++] = s[j++];
            end = j;
            if (ng == 2)
                g1++;
        }
        else if ((s[j] == ' ' || s[j] == '-' || s[j] == '/' || s[j] == '(' || s[j] == ')') && j > i + 1 && nd < 11)
        {
            size_t k = j + 1;
            if (k < n && (s[k] == ' ' || s[k] == '(') && (s[j] == ')' || s[k] == '('))
                k++;
            if (k >= n || !pv_dig(s[k]))
                break;
            j = k;
            ng++;
        }
        else
            break;
    }
    if (!pv_num_end(s, n, end))
        return 0;
    if (plus)
        return nd >= 9 && nd <= 15 ? end - i : 0;
    if (nd < 10 || nd > 11 || d[1] != '6')
        return 0;
    if (ng > 1 && g1 != (d[2] == '1' ? 1 : 2))
        return 0; /* the area code: 1 (Budapest) or two digits; "06-12-2026" is a date */
    return end - i;
}
/* digit runs: payment cards, TAJ, tax ID, ID card, phone */
static size_t pv_number(const char *s, size_t n, size_t i, int *kind)
{
    static const char *const CARD[] = {"4444", "44443", "465", NULL};
    char d[24];
    size_t e, L;
    int nd = 0;
    if (s[i] == '+' || (i + 1 < n && s[i] == '0' && s[i + 1] == '6'))
    {
        *kind = PK_PHONE;
        if ((L = pv_phone(s, n, i)) != 0 || s[i] == '+')
            return L; /* else: a TAJ number can start with 06 too */
    }
    for (e = i; e < n && pv_dig(s[e]) && nd < 20; e++)
        d[nd++] = s[e];
    if (nd == 6 && e + 2 <= n && pv_up(s[e]) && pv_up(s[e + 1]) && (e + 2 == n || !pv_word(s[e + 2])))
    {
        *kind = PK_IDCARD;
        return e + 2 - i;
    }
    if (pv_num_end(s, n, e))
    {
        if (nd == 9 && priv_taj_ok(d))
            return *kind = PK_TAJ, e - i;
        if (nd == 10 && priv_taxid_ok(d))
            return *kind = PK_TAXID, e - i;
        if (nd >= 13 && nd <= 19 && d[0] >= '3' && d[0] <= '6' && priv_luhn_ok(d, nd))
            return *kind = PK_CARD, e - i;
    }
    if ((L = pv_shape(s, n, i, "333", d)) != 0 && priv_taj_ok(d))
        return *kind = PK_TAJ, L - i;
    for (int k = 0; CARD[k]; k++)
    {
        int len = 0;
        for (const char *c = CARD[k]; *c; c++)
            len += *c - '0';
        if ((L = pv_shape(s, n, i, CARD[k], d)) != 0 && d[0] >= '3' && d[0] <= '6' && priv_luhn_ok(d, len))
            return *kind = PK_CARD, L - i;
    }
    return 0;
}
/* the next hit at or after `from`: 1 and *h */
static int priv_next(const char *s, size_t n, size_t from, PrivHit *h)
{
    for (size_t i = from; i < n; i++)
    {
        char c = s[i], prev = i ? s[i - 1] : 0;
        size_t L = 0, a = i, val = 0;
        int kind = 0;
        if (c == '@')
        {
            if ((L = pv_email(s, n, i, from, &a)) != 0)
                kind = PK_EMAIL;
        }
        else if (c == '-')
        {
            if ((L = pv_private_key(s, n, i)) != 0)
                kind = PK_KEY;
        }
        else if (c == '+')
        {
            if (!pv_word(prev) && prev != '+')
                L = pv_number(s, n, i, &kind);
        }
        else if (pv_dig(c))
        {
            if (!pv_word(prev) && !((prev == '.' || prev == ',') && i >= 2 && pv_dig(s[i - 2])))
                L = pv_number(s, n, i, &kind);
        }
        else if (pv_alnum(c) || (unsigned char)c >= 0x80)
        {
            if (!pv_alnum(prev))
            {
                if (prev != '_' && prev != '-' && (L = pv_api_key(s, n, i)) != 0)
                    kind = PK_KEY;
                else if (pv_up(c) && !pv_word(prev) && (L = pv_iban(s, n, i)) != 0)
                    kind = PK_IBAN;
                else if ((L = pv_secret(s, n, i, &val)) != 0)
                    kind = PK_SECRET, a = val;
            }
        }
        if (L)
        {
            h->at = a;
            h->len = L;
            h->kind = kind;
            return 1;
        }
    }
    return 0;
}

/* ---------- the table of values ---------- */
typedef struct
{
    char *val;
    int kind, no, allow;
} PrivEnt;
typedef struct
{
    PrivEnt *e;
    int n, cap;
    int *ht, hcap; /* hash of the value -> entry number + 1; a power of two, at most half full */
    int count[PK_COUNT];
} PrivTab;

static unsigned priv_hash(const char *v, size_t len)
{
    unsigned h = 2166136261u;
    for (size_t i = 0; i < len; i++)
        h = (h ^ (unsigned char)v[i]) * 16777619u;
    return h;
}
static PrivEnt *priv_find(const PrivTab *t, const char *v, size_t len)
{
    if (!t->hcap)
        return NULL;
    for (unsigned k = priv_hash(v, len) & (unsigned)(t->hcap - 1); t->ht[k]; k = (k + 1) & (unsigned)(t->hcap - 1))
    {
        PrivEnt *x = &t->e[t->ht[k] - 1];
        if (!strncmp(x->val, v, len) && !x->val[len])
            return x;
    }
    return NULL;
}
static void priv_index(PrivTab *t, int i)
{
    unsigned k = priv_hash(t->e[i].val, strlen(t->e[i].val)) & (unsigned)(t->hcap - 1);
    while (t->ht[k])
        k = (k + 1) & (unsigned)(t->hcap - 1);
    t->ht[k] = i + 1;
}
/* the entry of a value; a new one is masked, or allowed with `allow` */
static PrivEnt *priv_add(PrivTab *t, const char *v, size_t len, int kind, int allow)
{
    PrivEnt *x = priv_find(t, v, len);
    if (x)
        return x;
    if (t->n == t->cap)
    {
        t->cap = t->cap ? t->cap * 2 : 32;
        t->e = (PrivEnt *)realloc(t->e, (size_t)t->cap * sizeof *t->e);
        free(t->ht);
        t->hcap = t->cap * 2;
        t->ht = (int *)calloc((size_t)t->hcap, sizeof *t->ht);
        for (int i = 0; i < t->n; i++)
            priv_index(t, i);
    }
    x = &t->e[t->n++];
    x->val = xstrndup(v, len);
    x->kind = kind;
    x->allow = allow;
    x->no = ++t->count[kind];
    priv_index(t, t->n - 1);
    return x;
}
static void priv_free(PrivTab *t)
{
    for (int i = 0; i < t->n; i++)
        free(t->e[i].val);
    free(t->e);
    free(t->ht);
    memset(t, 0, sizeof *t);
}
/* the placeholder of an entry. Its own kind, not that of the hit: one value can be found as a password here and as a
   key there, and has one placeholder */
static void priv_ph(SB *o, const PrivEnt *x) { sb_printf(o, "[PRIVATE_%s_%d]", PRIV_TAG[x->kind], x->no); }
/* appends s with every value that is not allowed replaced; returns how many were replaced. A value not in the table
   yet is added as masked. */
static int priv_mask(PrivTab *t, const char *s, size_t n, SB *o)
{
    size_t pos = 0, scan = 0;
    int masked = 0;
    PrivHit h;
    while (priv_next(s, n, scan, &h))
    {
        PrivEnt *x = priv_add(t, s + h.at, h.len, h.kind, 0);
        scan = h.at + h.len;
        if (x->allow)
            continue;
        sb_add(o, s + pos, h.at - pos);
        priv_ph(o, x);
        pos = scan;
        masked++;
    }
    sb_add(o, s + pos, n - pos);
    return masked;
}
/* appends s with every known placeholder replaced by its value; returns how many. Models drop the brackets or escape
   them for markdown: PRIVATE_EMAIL_1 and \[PRIVATE_EMAIL_1\] count too, and the brackets of a mail / web link with a
   placeholder as its text stay. */
static int priv_unmask(const PrivTab *t, const char *s, size_t n, SB *o)
{
    size_t pos = 0;
    int done = 0;
    for (size_t i = 0; i + 13 <= n; i++)
    {
        size_t j, a, b;
        int kind = 0, no = 0;
        const PrivEnt *x = NULL;
        const char *p = (const char *)memchr(s + i, 'P', n - i);
        if (!p)
            break;
        i = (size_t)(p - s);
        if (n - i < 13 || memcmp(p, "PRIVATE_", 8) || (i && pv_word(s[i - 1])))
            continue;
        for (; kind < PK_COUNT; kind++)
        {
            size_t L = strlen(PRIV_TAG[kind]);
            if (n - i > 8 + L + 1 && !memcmp(p + 8, PRIV_TAG[kind], L) && p[8 + L] == '_' && pv_dig(p[9 + L]))
                break;
        }
        if (kind == PK_COUNT)
            continue;
        for (j = i + 9 + strlen(PRIV_TAG[kind]); j < n && pv_dig(s[j]) && no < 100000000; j++)
            no = no * 10 + s[j] - '0';
        if (j < n && pv_word(s[j]))
            continue;
        for (int k = 0; k < t->n && !x; k++)
            if (t->e[k].kind == kind && t->e[k].no == no && !t->e[k].allow)
                x = &t->e[k];
        if (!x)
            continue;
        a = i;
        b = j;
        if ((kind == PK_KEY || kind == PK_SECRET) && !(i && s[i - 1] == '['))
            continue; /* PRIVATE_KEY_1 is also a likely variable name */
        if (i > pos && s[i - 1] == '[')
        {
            if (j < n && s[j] == ']')
            {
                size_t r = n - j - 1;
                const char *q = s + j + 1;
                if (!(r > 8 && (!memcmp(q, "(mailto:", 8) || !memcmp(q, "(http", 5) || !memcmp(q, "(tel:", 5))))
                    a = i - 1, b = j + 1;
            }
            else if (i > pos + 1 && s[i - 2] == '\\' && j + 1 < n && s[j] == '\\' && s[j + 1] == ']')
                a = i - 2, b = j + 2;
        }
        sb_add(o, s + pos, a - pos);
        sb_puts(o, x->val);
        pos = b;
        i = b - 1;
        done++;
    }
    sb_add(o, s + pos, n - pos);
    return done;
}

/* ---------- JSON texts: only the string values are looked at, each decoded ---------- */
static int pv_hex4(const char *p)
{
    int v = 0;
    for (int i = 0; i < 4; i++)
    {
        char c = p[i];
        int d = pv_dig(c) ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0)
            return -1;
        v = v * 16 + d;
    }
    return v;
}
static void pv_put_cp(SB *o, unsigned c)
{
    if (c < 0x80)
        sb_putc(o, (char)c);
    else if (c < 0x800)
    {
        sb_putc(o, (char)(0xC0 | (c >> 6)));
        sb_putc(o, (char)(0x80 | (c & 63)));
    }
    else if (c < 0x10000)
    {
        sb_putc(o, (char)(0xE0 | (c >> 12)));
        sb_putc(o, (char)(0x80 | ((c >> 6) & 63)));
        sb_putc(o, (char)(0x80 | (c & 63)));
    }
    else
    {
        sb_putc(o, (char)(0xF0 | (c >> 18)));
        sb_putc(o, (char)(0x80 | ((c >> 12) & 63)));
        sb_putc(o, (char)(0x80 | ((c >> 6) & 63)));
        sb_putc(o, (char)(0x80 | (c & 63)));
    }
}
/* the text between the quotes of a JSON string, decoded */
static void pv_unesc(const char *s, size_t n, SB *o)
{
    for (size_t i = 0; i < n; i++)
    {
        size_t r = i;
        while (r < n && s[r] != '\\')
            r++;
        sb_add(o, s + i, r - i);
        if (r + 1 >= n)
            break;
        i = r + 1;
        switch (s[i])
        {
        case 'n':
            sb_putc(o, '\n');
            break;
        case 'r':
            sb_putc(o, '\r');
            break;
        case 't':
            sb_putc(o, '\t');
            break;
        case 'b':
            sb_putc(o, '\b');
            break;
        case 'f':
            sb_putc(o, '\f');
            break;
        case 'u':
        {
            int c = i + 4 < n ? pv_hex4(s + i + 1) : -1;
            if (c < 0)
                break;
            i += 4;
            if (c >= 0xD800 && c < 0xDC00 && i + 6 < n && s[i + 1] == '\\' && s[i + 2] == 'u')
            {
                int c2 = pv_hex4(s + i + 3);
                if (c2 >= 0xDC00 && c2 < 0xE000)
                {
                    c = 0x10000 + ((c - 0xD800) << 10) + (c2 - 0xDC00);
                    i += 6;
                }
            }
            pv_put_cp(o, !c || (c >= 0xD800 && c < 0xE000) ? 0xFFFD : (unsigned)c); /* as json.h parse_str */
            break;
        }
        default:
            sb_putc(o, s[i]);
        }
    }
}
/* masks what is left in a valid JSON text after its strings were done one by one: bare numbers, and secrets that only
   the key next to them gives away ("password": "..."). quote: a number's placeholder is written as a string (the
   arguments of a tool call must stay valid JSON, some servers parse them) */
static int priv_mask_rest(PrivTab *t, const char *s, size_t n, SB *o, int quote)
{
    size_t pos = 0, scan = 0, w = 0, open = 0; /* w: read up to here; open: the start of the string it is in */
    int masked = 0, instr = 0;
    PrivHit h;
    while (priv_next(s, n, scan, &h))
    {
        PrivEnt *x;
        for (; w < h.at; w++)
            if (instr && s[w] == '\\')
                w++;
            else if (s[w] == '"')
            {
                instr = !instr;
                open = w + 1;
            }
        scan = h.at + h.len;
        if (instr && (h.kind != PK_SECRET || h.at != open || scan >= n || s[scan] != '"'))
        { /* inside a string: that was looked at decoded, a hit here is an accident of the escapes. On to its end */
            while (w < n && s[w] != '"')
                w += s[w] == '\\' ? 2 : 1;
            if (w >= n)
                break;
            scan = w;
            continue;
        }
        if (!instr && (h.kind == PK_SECRET || h.kind == PK_KEY))
            continue;
        if (instr && memchr(s + h.at, '\\', h.len))
        { /* the table holds the value itself, not its escaped form */
            SB v = {0};
            pv_unesc(s + h.at, h.len, &v);
            x = priv_add(t, sbs(&v), v.n, h.kind, 0);
            free(v.p);
        }
        else
            x = priv_add(t, s + h.at, h.len, h.kind, 0);
        if (x->allow)
            continue;
        sb_add(o, s + pos, h.at - pos);
        if (quote && !instr)
            sb_putc(o, '"');
        priv_ph(o, x);
        if (quote && !instr)
            sb_putc(o, '"');
        pos = scan;
        masked++;
    }
    sb_add(o, s + pos, n - pos);
    return masked;
}
/* a data: URL with base64 content. "data: call me at ..." is text */
static int pv_data_url(const char *s, size_t n)
{
    if (n < 13 || memcmp(s, "data:", 5))
        return 0;
    for (size_t i = 5; i + 8 <= n && i < 120 && s[i] != ' ' && s[i] != ','; i++)
        if (!memcmp(s + i, ";base64,", 8))
            return !memchr(s + i, ' ', n - i);
    return 0;
}
/* base64 (an audio attachment): digits in it are no phone numbers, and a changed byte would break the file */
static int pv_b64(const char *s, size_t n)
{
    if (n < 512)
        return 0;
    for (size_t i = 0; i < 512; i++)
        if (!pv_alnum(s[i]) && s[i] != '+' && s[i] != '/' && s[i] != '=')
            return 0;
    return 1;
}
static int priv_json(PrivTab *t, const char *s, size_t n, SB *o, int un, int depth);
/* masks (or, with un, restores) one text, NUL-terminated at n; a JSON text in it is done string by string, so that a
   value next to an escape is recognised and the text stays valid. args: the text is a tool call's arguments */
static int priv_text(PrivTab *t, const char *s, size_t n, SB *o, int un, int depth, int args)
{
    if (depth < 3 && n > 1 && (s[0] == '{' || s[0] == '['))
    {
        size_t start = o->n;
        if (un)
        {
            int hits = priv_json(t, s, n, o, 1, depth + 1);
            if (hits)
                return hits;
            o->n = start; /* no string of it changed: it may only look like JSON */
        }
        else
        {
            J *j = json_parse_strict(s);
            if (j)
            {
                SB r = {0};
                int hits;
                j_free(j);
                hits = priv_json(t, s, n, &r, 0, depth + 1);
                hits += priv_mask_rest(t, sbs(&r), r.n, o, args);
                free(r.p);
                return hits;
            }
        }
    }
    return un ? priv_unmask(t, s, n, o) : priv_mask(t, s, n, o);
}
/* rewrites a JSON text: each string that the mask (or, with un, the unmask) changes is written again, every other byte
   is copied as it is. Returns the number of replacements. Strings holding base64 data are skipped. */
static int priv_json(PrivTab *t, const char *s, size_t n, SB *o, int un, int depth)
{
    size_t pos = 0;
    int total = 0;
    SB d = {0}, r = {0}; /* reused: a request has thousands of strings */
    for (size_t i = 0; i < n; i++)
    {
        const char *q = (const char *)memchr(s + i, '"', n - i);
        size_t e;
        int hits;
        if (!q)
            break;
        i = (size_t)(q - s);
        for (e = i + 1; e < n && s[e] != '"'; e++)
            if (s[e] == '\\')
                e++;
        if (e >= n)
            break;
        if (pv_data_url(s + i + 1, e - i - 1) || pv_b64(s + i + 1, e - i - 1))
        {
            i = e;
            continue;
        }
        d.n = r.n = 0;
        pv_unesc(s + i + 1, e - i - 1, &d);
        hits = !d.n ? 0 : priv_text(t, d.p, d.n, &r, un, depth, !depth && i >= 12 && !memcmp(s + i - 12, "\"arguments\":", 12));
        if (hits)
        {
            sb_add(o, s + pos, i - pos);
            sb_json(o, sbs(&r));
            pos = e + 1;
            total += hits;
        }
        i = e;
    }
    free(d.p);
    free(r.p);
    sb_add(o, s + pos, n - pos);
    return total;
}

#endif /* LLAMAC_PRIVACY_H */
