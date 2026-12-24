/* kb_tests.c - portable tests for the knowledge folder core (kb.h): folding, chunking, trigram search.
   Build: cl /nologo /W3 /utf-8 tests\kb_tests.c      Run: kb_tests.exe [file.txt ...]  (files: a timing run) */
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stddef.h>
#include <math.h>
#include <time.h>
#include "../src/util.h"
#include "../src/kb.h"

static int fails, runs;
#define CHECK(c)                                                \
    do                                                          \
    {                                                           \
        runs++;                                                 \
        if (!(c))                                               \
        {                                                       \
            fails++;                                            \
            printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); \
        }                                                       \
    } while (0)

static Kb *kb_new(void) { return (Kb *)calloc(1, sizeof(Kb)); }
/* path of the best hit, or "" */
static const char *top(Kb *k, const char *q)
{
    KbHit h[4];
    int n = kb_search(k, q, h, 4, KB_MINCOV);
    return n ? k->d[k->c[h[0].chunk].doc].path : "";
}
static int nhits(Kb *k, const char *q)
{
    KbHit h[8];
    return kb_search(k, q, h, 8, KB_MINCOV);
}
/* the same hits (chunks, scores, coverage: bit for bit) with and without the index; k has none on entry and exit */
static int same_hits(Kb *k, const char *q, double mincov)
{
    KbHit a[16], b[16];
    int na = kb_search(k, q, a, 16, mincov), nb, ok;
    if (!kb_index(k))
        return 0;
    nb = kb_search(k, q, b, 16, mincov);
    kb_unindex(k);
    ok = na == nb;
    for (int i = 0; ok && i < na; i++)
        ok = a[i].chunk == b[i].chunk && !memcmp(&a[i].score, &b[i].score, sizeof(double)) &&
             !memcmp(&a[i].cov, &b[i].cov, sizeof(double));
    if (!ok)
        printf("  differs: \"%s\" %.1f: %d vs %d hits\n", q, mincov, na, nb);
    return ok;
}
/* for an indexed k: the same hits without the index (k keeps it) */
static int same_hits_idx(Kb *k, const char *q)
{
    Kb t = *k;
    KbHit a[16], b[16];
    int na = kb_search(k, q, a, 16, KB_MINCOV), nb, ok;
    t.ws = NULL;
    nb = kb_search(&t, q, b, 16, KB_MINCOV);
    ok = na == nb;
    for (int i = 0; ok && i < na; i++)
        ok = a[i].chunk == b[i].chunk && !memcmp(&a[i].score, &b[i].score, sizeof(double));
    return ok;
}
static char *rep(const char *s, int n)
{
    SB o = {0};
    for (int i = 0; i < n; i++)
        sb_puts(&o, s);
    return o.p;
}

int main(int argc, char **argv)
{
    /* the tables are as long as the ranges they cover */
    CHECK(sizeof kb_l1 - 1 == 64);
    CHECK(sizeof kb_la - 1 == 128);
    /* folding */
    CHECK(kb_fold('A') == 'a' && kb_fold('7') == '7' && kb_fold('-') == 0);
    CHECK(kb_fold(0xC1) == 'a' && kb_fold(0xE9) == 'e' && kb_fold(0xF6) == 'o' && kb_fold(0xFC) == 'u'); /* Á é ö ü */
    CHECK(kb_fold(0x150) == 'o' && kb_fold(0x151) == 'o' && kb_fold(0x170) == 'u' && kb_fold(0x171) == 'u'); /* Ő ő Ű ű */
    CHECK(kb_fold(0x160) == 's' && kb_fold(0x17E) == 'z' && kb_fold(0x142) == 'l');                       /* Š ž ł */
    { /* finding a typed text (chat search) */
        UFind f;
        size_t at, len;
#define FINDS(needle, hay) (ufind_init(&f, needle), ufind(&f, hay, strlen(hay), &at, &len))
        CHECK(FINDS("árajánlat", "Árajánlat kérése"));
        CHECK(at == 0 && len == strlen("Árajánlat"));
        CHECK(FINDS("őszi", "Őszi ütemterv"));
        CHECK(FINDS("ŰRLAP", "egy űrlap"));
        CHECK(FINDS("arajanlat", "Az árajánlat"));
        CHECK(at == 3 && len == strlen("árajánlat"));
        CHECK(!FINDS("árajánlat", "arajanlat")); /* a typed accent is meant */
        CHECK(!FINDS("kör", "kór"));
        CHECK(FINDS("a.b (c)", "x A.B (C) y"));
        CHECK(!FINDS("a b", "a-b"));
        CHECK(FINDS("łódź", "ŁÓDŹ") && FINDS("ωμέγα", "ΩΜέγα") && FINDS("мир", "МИР"));
        CHECK(!FINDS("", "abc") && !FINDS("abcd", "abc") && !FINDS("x", ""));
        CHECK(!FINDS("é", "\xC3")); /* a cut character */
        CHECK(FINDS("1)", "a(b) 11)") && at == 6 && FINDS("i", "x\xC4\xB0") && at == 1); /* capital dotted I */
#undef FINDS
    }
    {
        int ok = 1;
        for (unsigned c = 0; c < 128; c++)
            ok &= kb_asc[c] == kb_fold(c);
        CHECK(ok); /* the ASCII fast path folds like kb_fold */
    }
    CHECK(kb_fold(0xD7) == 0 && kb_fold(0x2014) == 0 && kb_fold(0x410) == 0x430 && kb_fold(0x4E2D) == 0x4E2D);
    {
        unsigned t1[64], t2[64];
        size_t a = kb_tri("Árvíztűrő", strlen("Árvíztűrő"), t1), b = kb_tri("arvizturo", 9, t2);
        CHECK(a == 10 && a == b && !memcmp(t1, t2, a * sizeof(unsigned)));
        CHECK(kb_tri("a, b", 4, t1) == 4); /* per word: "  a", " a " and "  b", " b " */
        CHECK(kb_tri("", 0, t1) == 0 && kb_tri(" -- ", 4, t1) == 0);
    }
    /* chunking */
    {
        Kb *k = kb_new();
        char *para = rep("Lorem ipsum dolor sit amet, consectetur adipiscing elit. ", 6); /* 342 bytes */
        SB d = {0};
        sb_puts(&d, "# Intro\n\n");
        for (int i = 0; i < 6; i++)
            sb_printf(&d, "%s\n\n", para);
        sb_puts(&d, "# Second part\n\nShort.\n");
        kb_add_doc(k, "a.md", d.p);
        CHECK(k->nc >= 3);
        for (int i = 0; i < k->nc; i++)
        {
            CHECK(k->c[i].b - k->c[i].a <= KB_CHUNK * 3 / 2 + KB_MIN);
            CHECK(k->c[i].b > k->c[i].a);
        }
        CHECK(k->c[0].line == 1 && !strncmp(k->d[0].text + k->c[0].a, "# Intro", 7));
        { /* the last chunk starts at "# Second part" (enough text before it) and has no heading in front */
            KbChunk *l = &k->c[k->nc - 1];
            CHECK(!strncmp(k->d[0].text + l->a, "# Second part", 13) && l->hb == l->ha);
            CHECK(l->line == 1 + 2 + 6 * 2);
        }
        { /* a middle chunk carries "# Intro" as its heading */
            char *p = kb_passage(k, 1);
            CHECK(!strncmp(p, "# Intro\n...\n", 12));
            free(p);
        }
        free(para);
        kb_free(k);
    }
    {
        Kb *k = kb_new(); /* one huge paragraph is cut at sentence ends */
        char *big = rep("This is a sentence of the long paragraph. ", 100); /* 4300 bytes */
        kb_add_doc(k, "big.txt", big);
        CHECK(k->nc >= 4);
        for (int i = 0; i < k->nc; i++)
            CHECK(k->c[i].b - k->c[i].a <= KB_CHUNK);
        CHECK(k->d[0].text[k->c[0].b - 1] == '.');
        kb_free(k);
    }
    {
        Kb *k = kb_new(); /* \r\n, BOM and empty documents */
        kb_add_doc(k, "crlf.txt", xstrdup("\xEF\xBB\xBFline one\r\nline two\r\n"));
        kb_add_doc(k, "empty.txt", xstrdup(""));
        kb_add_doc(k, "blank.txt", xstrdup("\n\n  \n"));
        CHECK(k->nd == 3 && k->nc == 1);
        CHECK(!strcmp(k->d[0].text, "line one\nline two\n"));
        kb_free(k);
    }
    /* search */
    {
        Kb *k = kb_new();
        kb_add_doc(k, "hr/szabadsag.md", xstrdup("# Szabadság\n\nA munkavállalókat évente 25 nap fizetett szabadság illeti meg. "
                                                   "A szabadságot a vezetővel egyeztetni kell, legalább két héttel előre."));
        kb_add_doc(k, "it/vpn.md", xstrdup("# VPN access\n\nTo connect from home, install the client and sign in with your "
                                            "company account. The VPN gateway rejects personal devices."));
        kb_add_doc(k, "it/printer.md", xstrdup("# Printers\n\nThe second floor printer needs a badge. Toner is in the storage "
                                                "room next to the kitchen."));
        kb_add_doc(k, "kitchen.md", xstrdup("# Kitchen rules\n\nClean the coffee machine on Fridays. Do not leave dishes in "
                                             "the sink overnight."));
        CHECK(!strcmp(top(k, "Hány nap szabadság jár?"), "hr/szabadsag.md"));
        CHECK(!strcmp(top(k, "hany nap szabadsag jar"), "hr/szabadsag.md")); /* typed without accents */
        CHECK(!strcmp(top(k, "szabadságomat mikor kell egyeztetni?"), "hr/szabadsag.md")); /* other word forms */
        CHECK(!strcmp(top(k, "How do I connect to the VPN from home?"), "it/vpn.md"));
        CHECK(!strcmp(top(k, "where is the toner"), "it/printer.md"));
        CHECK(!strcmp(top(k, "coffee machine cleaning"), "kitchen.md"));
        CHECK(nhits(k, "ok") == 0 && nhits(k, "hi") == 0);                             /* too short to search */
        CHECK(nhits(k, "Write me a poem about the ocean waves at sunset") == 0);       /* nothing relevant */
        CHECK(nhits(k, "Mi a különbség a TCP és az UDP protokoll között?") == 0);
        {
            KbHit h[8];
            int n = kb_search(k, "VPN printer toner kitchen", h, 8, 0.0); /* mincov 0: everything that matches */
            CHECK(n >= 2);
            for (int i = 1; i < n; i++)
                CHECK(h[i - 1].score >= h[i].score);
            CHECK(kb_search(k, "VPN printer toner kitchen", h, 1, 0.0) == 1);
        }
        kb_free(k);
    }
    CHECK(kb_search(NULL, "anything at all", NULL, 4, 0.5) == 0);
    { /* a follow-up without topic words: found only together with the previous message (kb_attach's second search) */
        Kb *k = kb_new();
        KbHit h[8];
        int n, found = 0;
        kb_add_doc(k, "it/vpn.md", xstrdup("# VPN access\n\nTo connect from home, install the WireGuard client and sign in "
                                            "with your company account."));
        kb_add_doc(k, "it/vpn-troubleshooting.md", xstrdup("# VPN troubleshooting\n\nIf the VPN connection keeps dropping, "
                                                            "restart the WireGuard client and check the clock."));
        kb_add_doc(k, "it/printer.md", xstrdup("# Printers\n\nThe second floor printer needs a badge."));
        kb_add_doc(k, "kitchen.md", xstrdup("# Kitchen rules\n\nClean the coffee machine on Fridays."));
        kb_add_doc(k, "hr/leave.md", xstrdup("# Leave\n\nEmployees get 25 days of paid leave per year."));
        CHECK(kb_search(k, "What if that fails?", h, 8, KB_MINCOV) == 0);
        n = kb_search(k, "What if that fails?\nHow do I set up the VPN at home?", h, 8, KB_MINCOV2);
        for (int i = 0; i < n; i++)
            found |= !strcmp(k->d[k->c[h[i].chunk].doc].path, "it/vpn-troubleshooting.md");
        CHECK(found);
        CHECK(n >= 1 && !strcmp(k->d[k->c[h[0].chunk].doc].path, "it/vpn.md"));
        for (int i = 0; i < n; i++) /* nothing off-topic comes along */
            CHECK(strncmp(k->d[k->c[h[i].chunk].doc].path, "it/vpn", 6) == 0);
        kb_free(k);
    }
    { /* the index changes nothing but speed: a generated folder (fixed seed), many queries, three coverage levels */
        static const char *const V[] = {"vpn", "printer", "toner", "szabadság", "szabadságot", "munkavállaló", "kitchen",
                                        "coffee", "machine", "wireguard", "client", "account", "badge", "storage", "leave",
                                        "employees", "árvíztűrő", "tükörfúrógép", "connection", "dropping", "restart",
                                        "clock", "invoice", "számla", "határidő", "deadline", "server", "backup",
                                        "restore", "network", "switch", "firewall", "policy", "travel", "expense",
                                        "report", "meeting", "room", "parking", "garage", "key", "office", "2026",
                                        "42", "q3", "budget", "tervezés", "jóváhagyás", "approval", "the", "and", "of"};
        static const char *const Q[] = {"How do I connect to the VPN from home?", "where is the toner", "szabadságomat mikor",
                                        "árvíztűrő tükörfúrógép", "invoice deadline számla határidő", "backup restore server",
                                        "parking garage key office", "budget 2026 q3 approval", "travel expense report policy",
                                        "firewall network switch", "nothing here at all zebra", "hány nap jár",
                                        "coffee", "meeting room", "the and of", "42", "employees leave policy 2026",
                                        "What if that fails?\nHow do I set up the VPN at home?", "wireguard clock dropping"};
        Kb *k = kb_new();
        unsigned x = 12345;
        int bad = 0;
        for (int d = 0; d < 60; d++)
        {
            SB t = {0};
            char name[32];
            int words = 50 + (int)((x = x * 1103515245u + 12345u) >> 16) % 900;
            for (int w = 0; w < words; w++)
            {
                x = x * 1103515245u + 12345u;
                sb_puts(&t, V[(x >> 16) % (sizeof V / sizeof *V)]);
                sb_puts(&t, (x >> 8) % 11 == 0 ? ".\n\n" : (x >> 8) % 37 == 1 ? "\n# Heading\n" : " ");
            }
            snprintf(name, sizeof name, "d%02d.txt", d);
            kb_add_doc(k, name, t.p ? t.p : xstrdup(""));
        }
        CHECK(k->nc > 100);
        for (int i = 0; i < (int)(sizeof Q / sizeof *Q); i++)
        {
            bad += !same_hits(k, Q[i], KB_MINCOV);
            bad += !same_hits(k, Q[i], KB_MINCOV2);
            bad += !same_hits(k, Q[i], 0.0);
        }
        CHECK(bad == 0);
        CHECK(kb_index(k) && k->ws && k->ctot > 0); /* kb_free releases an index too */
        kb_free(k);
        k = kb_new();
        CHECK(!kb_index(k) && !k->ws); /* empty folder: no index, searches find nothing */
        CHECK(kb_search(k, "vpn", NULL, 4, 0.5) == 0);
        kb_free(k);
    }
    { /* 20000 distinct words: word numbers of 1, 2 and 3 bytes */
        Kb *k = kb_new();
        unsigned x = 777;
        int bad = 0;
        char q[96];
        for (int d = 0; d < 40; d++)
        {
            SB t = {0};
            char name[32];
            for (int w = 0; w < 1000; w++)
            {
                char wd[32];
                x = x * 1103515245u + 12345u;
                snprintf(wd, sizeof wd, "%s%d%s", (x >> 8) % 3 ? "alfa" : "bravó", d * 500 + w % 500,
                         (x >> 16) % 9 == 0 ? ".\n\n" : " ");
                sb_puts(&t, wd);
            }
            snprintf(name, sizeof name, "w%02d.txt", d);
            kb_add_doc(k, name, t.p);
        }
        CHECK(kb_index(k) && k->nv > 16384);
        kb_unindex(k);
        for (int i = 0; i < 40; i++)
        {
            snprintf(q, sizeof q, "alfa%d bravo%d alfa%d", i * 497, i * 503 % 20000, 19999 - i * 7);
            bad += !same_hits(k, q, KB_MINCOV);
            bad += !same_hits(k, q, 0.0);
        }
        CHECK(bad == 0);
        kb_free(k);
    }
    { /* mostly unique tokens (2 MB of hex): no index, searches read the text */
        Kb *k = kb_new();
        SB t = {0};
        unsigned x = 99;
        char tok[40], last[40] = "";
        KbHit h[4];
        while (t.n < 2u * 1024 * 1024)
        {
            x = x * 1103515245u + 12345u;
            snprintf(tok, sizeof tok, "%08x%08x", x, x * 2654435761u);
            sb_puts(&t, tok);
            sb_puts(&t, t.n % 1000 < 17 ? "\n\n" : " ");
            if (t.n > 1024 * 1024 && !last[0])
                strcpy(last, tok);
        }
        kb_add_doc(k, "hex.txt", t.p);
        CHECK(!kb_index(k) && !k->ws);
        CHECK(kb_search(k, last, h, 4, KB_MINCOV) >= 1);
        kb_free(k);
    }
    /* which messages are follow-ups (only those are searched with the previous message) */
    CHECK(kb_is_followup("What if that fails?"));
    CHECK(kb_is_followup("and for part-timers?"));
    CHECK(kb_is_followup("És ha nem megy?"));
    CHECK(kb_is_followup("Mi a helyzet ezzel?"));
    CHECK(kb_is_followup("Akkor hány nap marad?"));
    CHECK(!kb_is_followup("Thanks!"));
    CHECK(!kb_is_followup("Write a haiku about autumn"));
    CHECK(!kb_is_followup("Where is the toner?"));
    CHECK(!kb_is_followup("Köszönöm szépen"));
    CHECK(!kb_is_followup("Can you write a long detailed report about that topic with sections intro body and summary please"));
    CHECK(!kb_is_followup(""));

    /* optional timing run over real files */
    if (argc > 1)
    {
        Kb *k = kb_new();
        clock_t t0;
        KbHit h[4];
        for (int i = 1; i < argc; i++)
        {
            FILE *f = fopen(argv[i], "rb");
            long n;
            char *b;
            if (!f)
                continue;
            fseek(f, 0, SEEK_END);
            n = ftell(f);
            fseek(f, 0, SEEK_SET);
            b = (char *)malloc((size_t)n + 1);
            b[fread(b, 1, (size_t)n, f)] = 0;
            fclose(f);
            kb_add_doc(k, argv[i], b);
        }
        static const char *const TQ[] = {"how does the request fitting shorten old tool results", "KV cache slot restore",
                                         "settings dialog search box", "what is the default context limit", "the and of"};
        int n = 0;
        double t_scan = 0, t_idx = 0;
        for (int i = 0; i < 5; i++)
        {
            t0 = clock();
            n = kb_search(k, TQ[i], h, 4, KB_MINCOV);
            t_scan += (double)(clock() - t0);
        }
        t0 = clock();
        CHECK(kb_index(k));
        printf("timing: %d docs, %d chunks, %.1f MB: index built in %.0f ms, %d distinct words, %.1f MB\n", k->nd, k->nc,
               k->bytes / 1048576.0, (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC, k->nv,
               ((double)k->wo[k->nc] + (double)k->vo[k->nv] * 4 + (double)k->nv * 8 + (double)k->nc * 12) / 1048576.0);
        for (int i = 0; i < 5; i++)
        {
            t0 = clock();
            n = kb_search(k, TQ[i], h, 4, KB_MINCOV);
            t_idx += (double)(clock() - t0);
            printf("  \"%s\": %.0f ms\n", TQ[i], (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC);
            CHECK(same_hits_idx(k, TQ[i]));
        }
        printf("  average of 5 queries: %.1f ms without the index, %.1f ms with it\n",
               t_scan * 1000.0 / CLOCKS_PER_SEC / 5, t_idx * 1000.0 / CLOCKS_PER_SEC / 5);
        n = kb_search(k, TQ[0], h, 4, KB_MINCOV);
        for (int i = 0; i < n; i++)
            printf("  %.2f cov %.2f  %s:%d\n", h[i].score, h[i].cov, k->d[k->c[h[i].chunk].doc].path, k->c[h[i].chunk].line);
        kb_free(k);
    }
    { /* the source of an attached passage: the path from its name, nothing outside the folder */
        char p[300];
        CHECK(kb_att_path("knowledge: hr\\leave.pdf, line 12", p, sizeof p) && !strcmp(p, "hr\\leave.pdf"));
        CHECK(kb_att_path("knowledge: a, line 3, line 7.txt, line 1", p, sizeof p) && !strcmp(p, "a, line 3, line 7.txt"));
        CHECK(kb_att_path("knowledge: \xC3\xA9ves terv.docx, line 1", p, sizeof p) && !strcmp(p, "\xC3\xA9ves terv.docx"));
        CHECK(kb_att_path("knowledge: ..a/b..c.txt, line 1", p, sizeof p));
        static const char *const bad[] = {"notes.txt", "knowledge: a.txt", "knowledge: a.txt, line ", "knowledge: a.txt, line 1x",
                                          "knowledge: , line 1", "knowledge: ..\\a.txt, line 1", "knowledge: x\\..\\..\\a.txt, line 1",
                                          "knowledge: x\\.. \\a.txt, line 1", "knowledge: C:\\a.txt, line 1", "knowledge: C:a.txt, line 1",
                                          "knowledge: \\\\srv\\s\\a.txt, line 1", "knowledge: /a.txt, line 1", "knowledge: a.txt:s, line 1",
                                          "knowledge: a\\, line 1", "knowledge: a.bat., line 1", "knowledge: a\"b.txt, line 1", ""};
        for (int i = 0; i < (int)(sizeof bad / sizeof bad[0]); i++)
            CHECK(!kb_att_path(bad[i], p, sizeof p));
        CHECK(!kb_att_path("knowledge: abcdef, line 1", p, 6));
        CHECK(kb_open_ok("a\\b.PDF") && kb_open_ok("x.md") && kb_open_ok("x.xlsx"));
        CHECK(!kb_open_ok("x.bat") && !kb_open_ok("x.js") && !kb_open_ok("x") && !kb_open_ok("x.pdf.lnk") && !kb_open_ok("d.pdf\\x"));
    }
    printf("%d checks, %d failed\n", runs, fails);
    return fails ? 1 : 0;
}
