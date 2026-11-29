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
        t0 = clock();
        int n = kb_search(k, "how does the request fitting shorten old tool results", h, 4, KB_MINCOV);
        printf("timing: %d docs, %d chunks, %.1f MB: search %.0f ms, %d hits\n", k->nd, k->nc, k->bytes / 1048576.0,
               (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC, n);
        for (int i = 0; i < n; i++)
            printf("  %.2f cov %.2f  %s:%d\n", h[i].score, h[i].cov, k->d[k->c[h[i].chunk].doc].path, k->c[h[i].chunk].line);
        kb_free(k);
    }
    printf("%d checks, %d failed\n", runs, fails);
    return fails ? 1 : 0;
}
