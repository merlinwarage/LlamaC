/* update_tests.c - portable tests for update_core.h (version compare, release JSON, SHA-256, CRC-32, zip checks)
   Build: cl /nologo /W3 /utf-8 tests\update_tests.c
   Run:   update_tests.exe [release.zip sha256hex]   (optional: also unpacks a real release zip) */
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stddef.h>
#include <math.h>
#include <ctype.h>
#include "../src/util.h"
#include "../src/json.h"
#include "../src/inflate.h"
#include "../src/docs.h"
#include "../src/update_core.h"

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

static void t_ver(void)
{
    CHECK(upd_ver_cmp("v4.3.0", "4.3.0") == 0);
    CHECK(upd_ver_cmp("v4.4.0", "4.3.0") > 0);
    CHECK(upd_ver_cmp("4.3.0", "v4.10.0") < 0);
    CHECK(upd_ver_cmp("v4.3", "4.3.0") == 0);
    CHECK(upd_ver_cmp("v5", "4.99.99") > 0);
    CHECK(upd_ver_cmp("4.3.1", "4.3.0") > 0);
    CHECK(upd_ver_cmp("4.3.0-beta", "4.3.0") == 0); /* suffix ignored (latest never names a prerelease) */
    CHECK(upd_ver_cmp("", "0") == 0);
    CHECK(!strcmp(upd_ver_bare("v4.3.0"), "4.3.0"));
}

static void t_sha(void)
{
    char h[65];
    sha256_buf((const unsigned char *)"", 0, h);
    CHECK(!strcmp(h, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    sha256_buf((const unsigned char *)"abc", 3, h);
    CHECK(!strcmp(h, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    {
        const char *m = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"; /* 56 bytes: padding spills into a 2nd block */
        sha256_buf((const unsigned char *)m, strlen(m), h);
        CHECK(!strcmp(h, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
    }
    { /* a million 'a', fed in odd pieces */
        Sha256 s;
        static unsigned char a[1000];
        memset(a, 'a', sizeof a);
        sha256_init(&s);
        for (int i = 0; i < 1000; i++)
        {
            sha256_add(&s, a, 333);
            sha256_add(&s, a, 667);
        }
        sha256_hex(&s, h);
        CHECK(!strcmp(h, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"));
    }
    CHECK(upd_crc32((const unsigned char *)"123456789", 9) == 0xCBF43926u);
}

static void t_parse(void)
{
    UpdRel r;
    char err[300];
    const char *ok = "{\"tag_name\":\"v4.4.0\",\"html_url\":\"https://github.com/merlinwarage/LlamaC/releases/tag/v4.4.0\","
                     "\"body\":\"## What's new\\r\\n\\r\\n\\r\\n### Added\\r\\n- **Search**: in Settings.\\r\\n\","
                     "\"assets\":[{\"name\":\"llamac-src.zip\",\"browser_download_url\":\"https://github.com/merlinwarage/LlamaC/releases/download/v4.4.0/llamac-src.zip\"},"
                     "{\"name\":\"llamac-v4.4.0_w32_64.zip\",\"size\":477407,\"digest\":\"sha256:D1BE4205EAFE53EFC6FC220A56375ACB1EB007E277B468BB62B5904451BF6AF8\","
                     "\"browser_download_url\":\"https://github.com/merlinwarage/LlamaC/releases/download/v4.4.0/llamac-v4.4.0_w32_64.zip\"}]}";
    CHECK(upd_parse(ok, &r, err, sizeof err));
    CHECK(!strcmp(r.tag, "v4.4.0"));
    CHECK(!strcmp(r.asset, "llamac-v4.4.0_w32_64.zip")); /* the one with 64, not the first zip */
    CHECK(strstr(r.url, "/v4.4.0/llamac-v4.4.0_w32_64.zip") != NULL);
    CHECK(!strcmp(r.sha, "d1be4205eafe53efc6fc220a56375acb1eb007e277b468bb62b5904451bf6af8"));
    CHECK(r.size == 477407);
    {
        char *n = upd_notes_text(r.notes, 2000);
        CHECK(n && !strcmp(n, "What's new\n\nAdded\n\xE2\x80\xA2 Search: in Settings."));
        free(n);
    }
    upd_rel_free(&r);
    /* a download URL outside this repository is not taken; a bad digest is dropped */
    CHECK(upd_parse("{\"tag_name\":\"v9\",\"assets\":[{\"name\":\"x64.zip\",\"digest\":\"sha256:zz\","
                    "\"browser_download_url\":\"https://evil.example/merlinwarage/LlamaC/releases/download/x64.zip\"}]}",
                    &r, err, sizeof err));
    CHECK(r.url[0] == 0 && r.sha[0] == 0 && !strcmp(r.page, "https://github.com/merlinwarage/LlamaC/releases"));
    upd_rel_free(&r);
    /* rate limit answer */
    CHECK(!upd_parse("{\"message\":\"API rate limit exceeded for 1.2.3.4.\"}", &r, err, sizeof err));
    CHECK(strstr(err, "rate limit") != NULL);
    upd_rel_free(&r);
    CHECK(!upd_parse("not json", &r, err, sizeof err));
    upd_rel_free(&r);
    {
        char *n = upd_notes_text("line one\nline two\nline three\n", 20);
        CHECK(n && !strcmp(n, "line one\nline two\n..."));
        free(n);
    }
}

/* a stored (method 0) zip with the given entries */
static void zput16(SB *s, unsigned v)
{
    unsigned char b[2] = {(unsigned char)v, (unsigned char)(v >> 8)};
    sb_add(s, (char *)b, 2);
}
static void zput32(SB *s, unsigned v)
{
    zput16(s, v & 0xffff);
    zput16(s, v >> 16);
}
static SB mkzip(int n, const char **names, const char **data, const size_t *lens, unsigned crc_xor)
{
    SB z = {0}, cd = {0};
    unsigned offs[8];
    for (int i = 0; i < n; i++)
    {
        unsigned crc = upd_crc32((const unsigned char *)data[i], lens[i]) ^ (i == 0 ? crc_xor : 0);
        offs[i] = (unsigned)z.n;
        zput32(&z, 0x04034b50), zput16(&z, 20), zput16(&z, 0), zput16(&z, 0), zput32(&z, 0), zput32(&z, crc);
        zput32(&z, (unsigned)lens[i]), zput32(&z, (unsigned)lens[i]), zput16(&z, (unsigned)strlen(names[i])), zput16(&z, 0);
        sb_puts(&z, names[i]);
        sb_add(&z, data[i], lens[i]);
        zput32(&cd, 0x02014b50), zput16(&cd, 20), zput16(&cd, 20), zput16(&cd, 0), zput16(&cd, 0), zput32(&cd, 0), zput32(&cd, crc);
        zput32(&cd, (unsigned)lens[i]), zput32(&cd, (unsigned)lens[i]), zput16(&cd, (unsigned)strlen(names[i])), zput16(&cd, 0);
        zput16(&cd, 0), zput16(&cd, 0), zput16(&cd, 0), zput32(&cd, 0), zput32(&cd, offs[i]);
        sb_puts(&cd, names[i]);
    }
    {
        unsigned cdo = (unsigned)z.n;
        sb_add(&z, cd.p, cd.n);
        zput32(&z, 0x06054b50), zput16(&z, 0), zput16(&z, 0), zput16(&z, (unsigned)n), zput16(&z, (unsigned)n);
        zput32(&z, (unsigned)cd.n), zput32(&z, cdo), zput16(&z, 0);
    }
    free(cd.p);
    return z;
}

static void t_unpack(void)
{
    static char pe[70000];
    const char *names[3] = {"data/settings.v2.txt", "llamac.exe", "README.md"};
    const char *data[3];
    size_t lens[3];
    UpdRel r;
    char err[300], *exe, *rd;
    size_t en, rn;
    memset(pe, 0, sizeof pe);
    pe[0] = 'M', pe[1] = 'Z', pe[0x3C] = (char)0x80;
    memcpy(pe + 0x80, "PE\0\0\x64\x86", 6);
    data[0] = "dark=0\n", lens[0] = 7;
    data[1] = pe, lens[1] = sizeof pe;
    data[2] = "# LlamaC\n", lens[2] = 9;
    {
        SB z = mkzip(3, names, data, lens, 0);
        memset(&r, 0, sizeof r);
        strcpy(r.asset, "t.zip");
        r.size = (double)z.n;
        CHECK(!upd_unpack((unsigned char *)z.p, z.n, &r, &exe, &en, &rd, &rn, err, sizeof err) && strstr(err, "no SHA-256"));
        sha256_buf((unsigned char *)z.p, z.n, r.sha);
        CHECK(upd_unpack((unsigned char *)z.p, z.n, &r, &exe, &en, &rd, &rn, err, sizeof err));
        CHECK(exe && en == sizeof pe && !memcmp(exe, pe, en));
        CHECK(rd && rn == 9 && !memcmp(rd, "# LlamaC\n", 9));
        free(exe), free(rd);
        r.sha[0] = r.sha[0] == '0' ? '1' : '0'; /* another file than GitHub lists */
        CHECK(!upd_unpack((unsigned char *)z.p, z.n, &r, &exe, &en, &rd, &rn, err, sizeof err) && strstr(err, "checksum mismatch"));
        r.size = 5;
        CHECK(!upd_unpack((unsigned char *)z.p, z.n, &r, &exe, &en, &rd, &rn, err, sizeof err) && strstr(err, "GitHub lists 5"));
        free(z.p);
    }
    { /* not x64 */
        SB z;
        pe[0x84] = 0x4c, pe[0x85] = 0x01; /* i386 */
        z = mkzip(3, names, data, lens, 0);
        memset(&r, 0, sizeof r);
        sha256_buf((unsigned char *)z.p, z.n, r.sha);
        CHECK(!upd_unpack((unsigned char *)z.p, z.n, &r, &exe, &en, &rd, &rn, err, sizeof err) && strstr(err, "64-bit"));
        free(z.p);
        pe[0x84] = 0x64, pe[0x85] = (char)0x86;
    }
    { /* bad CRC of the exe; no README is fine */
        const char *n2[1] = {"llamac.exe"};
        const char *d2[1] = {pe};
        size_t l2[1] = {sizeof pe};
        SB z = mkzip(1, n2, d2, l2, 0x10);
        memset(&r, 0, sizeof r);
        sha256_buf((unsigned char *)z.p, z.n, r.sha);
        CHECK(!upd_unpack((unsigned char *)z.p, z.n, &r, &exe, &en, &rd, &rn, err, sizeof err) && strstr(err, "damaged"));
        free(z.p);
        z = mkzip(1, n2, d2, l2, 0);
        sha256_buf((unsigned char *)z.p, z.n, r.sha);
        CHECK(upd_unpack((unsigned char *)z.p, z.n, &r, &exe, &en, &rd, &rn, err, sizeof err) && exe && !rd);
        free(exe);
        free(z.p);
    }
    { /* no exe at all */
        SB z = mkzip(1, names + 2, data + 2, lens + 2, 0);
        memset(&r, 0, sizeof r);
        sha256_buf((unsigned char *)z.p, z.n, r.sha);
        CHECK(!upd_unpack((unsigned char *)z.p, z.n, &r, &exe, &en, &rd, &rn, err, sizeof err) && strstr(err, "not in"));
        free(z.p);
    }
}

/* Llama-Runner's zip: its top folder, what each entry is, bad paths */
static void t_runner(void)
{
    const char *names[6] = {"Llama-Runner/", "Llama-Runner/config/", "Llama-Runner/config/models.ini", "Llama-Runner/LlamaRunner.exe",
                            "Llama-Runner/runtime/a/b.dll", "other.txt"};
    const char *data[6] = {"", "", "x", "y", "z", "o"};
    const size_t lens[6] = {0, 0, 1, 1, 1, 1};
    char top[100], rel[100], nm[100], err[200];
    SB z = mkzip(6, names, data, lens, 0);
    UpdRel r;
    CHECK(lr_top((unsigned char *)z.p, z.n, top, sizeof top) && !strcmp(top, "Llama-Runner/"));
    CHECK(zip_name_at((unsigned char *)z.p, z.n, 5, nm, sizeof nm) == 1 && !strcmp(nm, "other.txt"));
    CHECK(zip_name_at((unsigned char *)z.p, z.n, 6, nm, sizeof nm) == 0);
    CHECK(zip_name_at((unsigned char *)z.p, z.n, 2, nm, 8) == -1);      /* the name does not fit */
    CHECK(zip_name_at((unsigned char *)z.p, z.n - 30, 0, nm, sizeof nm) == -1); /* cut */
    free(z.p);
    z = mkzip(1, names + 5, data + 5, lens + 5, 0);
    CHECK(!lr_top((unsigned char *)z.p, z.n, top, sizeof top));
    free(z.p);
    strcpy(top, "Llama-Runner/");
    CHECK(lr_entry("Llama-Runner/", top, rel, sizeof rel) == LR_SKIP);
    CHECK(lr_entry("other.txt", top, rel, sizeof rel) == LR_SKIP);
    CHECK(lr_entry("Llama-Runner/config/", top, rel, sizeof rel) == LR_DIR && !strcmp(rel, "config"));
    CHECK(lr_entry("Llama-Runner/README.md", top, rel, sizeof rel) == LR_KEEP && !strcmp(rel, "README.md"));
    CHECK(lr_entry("Llama-Runner/llamac.exe", top, rel, sizeof rel) == LR_KEEP);
    CHECK(lr_entry("Llama-Runner/runtime/a/b.dll", top, rel, sizeof rel) == LR_PROG && !strcmp(rel, "runtime/a/b.dll"));
    CHECK(lr_entry("Llama-Runner/llamarunner.EXE", top, rel, sizeof rel) == LR_MAIN);
    CHECK(lr_entry("Llama-Runner/sub/LlamaRunner.exe", top, rel, sizeof rel) == LR_KEEP);
    CHECK(lr_entry("LlamaRunner.exe", "", rel, sizeof rel) == LR_MAIN);
    CHECK(lr_entry("Llama-Runner/../evil.dll", top, rel, sizeof rel) == LR_BAD);
    CHECK(lr_entry("Llama-Runner/runtime/..\\..\\evil.dll", top, rel, sizeof rel) == LR_BAD);
    CHECK(lr_entry("Llama-Runner/C:/evil.dll", top, rel, sizeof rel) == LR_BAD);
    CHECK(lr_entry("Llama-Runner//evil.dll", top, rel, sizeof rel) == LR_BAD);
    CHECK(lr_entry("Llama-Runner/llamac.exe.", top, rel, sizeof rel) == LR_BAD); /* Windows drops the dot */
    CHECK(lr_entry("Llama-Runner/config/models.ini", top, rel, 10) == LR_BAD);
    CHECK(lr_alt("README.md", rel, sizeof rel) && !strcmp(rel, "README-LRUNNER.md"));
    CHECK(lr_alt("config/mcp.json.example", rel, sizeof rel) && !strcmp(rel, "config/mcp.json-LRUNNER.example"));
    CHECK(lr_alt("a.b/LICENSE", rel, sizeof rel) && !strcmp(rel, "a.b/LICENSE-LRUNNER"));
    CHECK(lr_alt("a/.version", rel, sizeof rel) && !strcmp(rel, "a/.version-LRUNNER"));
    CHECK(!lr_alt("README.md", rel, 12));
    CHECK(lr_free_dir("docs/a.png", 0, rel, sizeof rel) && !strcmp(rel, "docs"));
    CHECK(lr_free_dir("docs", 1, rel, sizeof rel) && !lr_free_dir("LICENSE", 0, rel, sizeof rel));
    CHECK(!lr_free_dir("config/a.ini", 0, rel, sizeof rel) && !lr_free_dir("runtime", 1, rel, sizeof rel) &&
          !lr_free_dir("llama-server/chat-templates/x", 0, rel, sizeof rel));
    CHECK(lr_dir_alt("docs/b/a.png", rel, sizeof rel) && !strcmp(rel, "docs-LRUNNER/b/a.png"));
    CHECK(lr_dir_alt("docs", rel, sizeof rel) && !strcmp(rel, "docs-LRUNNER"));
    /* the release answer of that repository; an asset of another one is not taken */
    CHECK(upd_parse_repo("{\"tag_name\":\"v11.4.0\",\"assets\":[{\"name\":\"llama-runner-v11.4.0_x64.zip\",\"browser_download_url\":"
                         "\"https://github.com/merlinwarage/Llama-Runner/releases/download/v11.4.0/llama-runner-v11.4.0_x64.zip\"}]}",
                         LR_REPO, &r, err, sizeof err));
    CHECK(strstr(r.url, "llama-runner-v11.4.0_x64.zip") && !strcmp(r.page, "https://github.com/merlinwarage/Llama-Runner/releases"));
    upd_rel_free(&r);
    CHECK(upd_parse_repo("{\"tag_name\":\"v1\",\"assets\":[{\"name\":\"x64.zip\",\"browser_download_url\":"
                         "\"https://github.com/merlinwarage/LlamaC/releases/download/v1/x64.zip\"}]}", LR_REPO, &r, err, sizeof err) && !r.url[0]);
    upd_rel_free(&r);
}

/* a real release zip (deflated entries): update_tests.exe llamac-v4.3.0_w32_64.zip <sha256> */
static void t_real(const char *path, const char *sha)
{
    FILE *f = fopen(path, "rb");
    SB z = {0};
    char buf[65536], err[300], *exe, *rd;
    size_t n, en, rn;
    UpdRel r;
    if (!f)
    {
        printf("cannot open %s\n", path);
        fails++;
        return;
    }
    while ((n = fread(buf, 1, sizeof buf, f)) > 0)
        sb_add(&z, buf, n);
    fclose(f);
    memset(&r, 0, sizeof r);
    snprintf(r.sha, sizeof r.sha, "%s", sha);
    r.size = (double)z.n;
    CHECK(upd_unpack((unsigned char *)z.p, z.n, &r, &exe, &en, &rd, &rn, err, sizeof err));
    printf("real zip: %s, llamac.exe %zu bytes, README.md %zu bytes %s\n", err[0] ? err : "ok", en, rn, rd ? "" : "(none)");
    free(exe);
    free(rd);
    free(z.p);
}

int main(int argc, char **argv)
{
    t_ver();
    t_sha();
    t_parse();
    t_unpack();
    t_runner();
    if (argc == 3)
        t_real(argv[1], argv[2]);
    printf("%d checks, %d failed\n", runs, fails);
    return fails != 0;
}
