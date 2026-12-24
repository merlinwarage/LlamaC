/* privacy_tests.c - portable tests for the outgoing-data check (privacy.h): patterns, masking, restoring.
   Build: cl /nologo /W3 /utf-8 tests\privacy_tests.c
   Every identifier below is made up (the check digits are computed to pass). Keys are written in two pieces
   ("ghp_" "abc"): GitHub refuses a push with anything that looks like a real one. */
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
#include "../src/privacy.h"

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

/* the first hit of s is `want` of kind k (want NULL: no hit) */
static void hit(const char *s, int k, const char *want, int line)
{
    PrivHit h = {0};
    int got = priv_next(s, strlen(s), 0, &h);
    int ok = want ? got && h.kind == k && h.len == strlen(want) && !memcmp(s + h.at, want, h.len) : !got;
    runs++;
    if (!ok)
    {
        fails++;
        printf("FAIL line %d: \"%s\" -> %s %.*s\n", line, s, got ? PRIV_TAG[h.kind] : "nothing", got ? (int)h.len : 0,
               got ? s + h.at : "");
    }
}
#define HIT(s, k, w) hit(s, k, w, __LINE__)
#define NONE(s) hit(s, 0, NULL, __LINE__)

int main(void)
{
    CHECK(priv_taj_ok("123456788") && !priv_taj_ok("123456789") && !priv_taj_ok("000000000"));

    HIT("TAJ: 123 456 788.", PK_TAJ, "123 456 788");
    HIT("123-456-788", PK_TAJ, "123-456-788");
    HIT("(123456788)", PK_TAJ, "123456788");
    HIT("123456788 2026-12-24", PK_TAJ, "123456788");
    NONE("123456789");
    NONE("v1.123456788");
    NONE("id=123456788ab");
    NONE("price 123456788.50");

    HIT("tax 8123456786 ok", PK_TAXID, "8123456786");
    NONE("8123456781");
    HIT("card 4111 1111 1111 1111 12/27", PK_CARD, "4111 1111 1111 1111");
    HIT("4111111111111111", PK_CARD, "4111111111111111");
    NONE("4111 1111 1111 1112");
    HIT("IBAN HU42 1177 3016 1111 1018 0000 0000.", PK_IBAN, "HU42 1177 3016 1111 1018 0000 0000");
    HIT("GB82WEST12345698765432", PK_IBAN, "GB82WEST12345698765432");
    NONE("GB82WEST12345698765433");
    HIT("ID 123456AB", PK_IDCARD, "123456AB");

    HIT("call +36 30 123 4567 today", PK_PHONE, "+36 30 123 4567");
    HIT("tel: 06-1-234-5678", PK_PHONE, "06-1-234-5678");
    HIT("(06 30) 123-4567", PK_PHONE, "06 30) 123-4567");
    HIT("06301234567", PK_PHONE, "06301234567");
    NONE("06-12-2026 10:11");
    NONE("2026-12-24 06:12:00");
    NONE("@@ -1,2 +1,3 @@");

    HIT("mail jane.doe+x@corp.co.uk, thanks", PK_EMAIL, "jane.doe+x@corp.co.uk");
    NONE("npm i @types/node@20.1");
    NONE("user@example.com");
    NONE("__attribute__ @ 3.14");

    HIT("key sk-" "abcdefghijklmnopqrstuvwx1234", PK_KEY, "sk-" "abcdefghijklmnopqrstuvwx1234");
    HIT("AKIA" "ABCDEFGHIJKLMNOP", PK_KEY, "AKIA" "ABCDEFGHIJKLMNOP");
    NONE("task-scheduler-for-the-nightly-build-jobs");
    HIT("-----BEGIN RSA " "PRIVATE KEY-----\nMIIabc\n-----END RSA PRIVATE KEY-----\nrest", PK_KEY,
        "-----BEGIN RSA " "PRIVATE KEY-----\nMIIabc\n-----END RSA PRIVATE KEY-----");
    NONE("-----BEGIN CERTIFICATE-----");

    HIT("password = Hunter2!x", PK_SECRET, "Hunter2!x");
    HIT("DB_PASSWORD=s3cretpw", PK_SECRET, "s3cretpw");
    HIT("{\"api_key\": \"abcd-efgh\"}", PK_SECRET, "abcd-efgh");
    HIT("jelsz\xC3\xB3: Titok123", PK_SECRET, "Titok123");
    NONE("password = read_password(stdin)");
    NONE("token = os.environ");
    NONE("max_token=4096");
    NONE("password: $PASSWORD");
    NONE("enter the password: then wait");

    /* a TAJ number may start with 06; other notations of secrets */
    HIT("TAJ 061234563", PK_TAJ, "061234563");
    HIT("AWS_SECRET_ACCESS_KEY=/abC1defGhijklmnopqrstuvwxyz0123456789AB", PK_SECRET, "/abC1defGhijklmnopqrstuvwxyz0123456789AB");
    HIT("secret_key: \"ab12cd34\"", PK_SECRET, "ab12cd34");
    HIT("passphrase = \"correct horse battery\"", PK_SECRET, "correct horse battery");
    HIT("Authorization: Bearer abcdef0123456789XYZ", PK_SECRET, "abcdef0123456789XYZ");
    HIT("hf_" "abcdefghijklmnopqrstuvwxyz012345", PK_KEY, "hf_" "abcdefghijklmnopqrstuvwxyz012345");
    HIT("\"password\": \"Xy{9!abc\"", PK_SECRET, "Xy{9!abc");
    /* source code and configuration are no secrets */
    NONE("git clone git@github.com:user/repo.git");
    NONE("img/icon@2x.png logo@dark.svg");
    NONE("class=\"sk-loading-spinner-container-wide\"");
    NONE("{\"token\": \"string\", \"password\": \"string\"}");
    NONE("\"password\": \"Your password\"");
    NONE("PWD=/home/user1/work");
    NONE("pwd = C:\\work\\p1");
    NONE("token = tokens[i2]; token = tok->next1;");
    NONE("Authorization: Bearer {token}");
    NONE("url = \"x\"; password=\"ab{name1}\"");
    HIT("say \\njane@corp.hu", PK_EMAIL, "jane@corp.hu");

    { /* masking: same value, same placeholder; allowed values stay; restore */
        PrivTab t = {0};
        SB a = {0}, b = {0};
        const char *s = "a@corp.hu, b@corp.hu and a@corp.hu, TAJ 123456788";
        CHECK(priv_mask(&t, s, strlen(s), &a) == 4);
        CHECK(!strcmp(a.p, "[PRIVATE_EMAIL_1], [PRIVATE_EMAIL_2] and [PRIVATE_EMAIL_1], TAJ [PRIVATE_TAJ_1]"));
        CHECK(priv_unmask(&t, a.p, a.n, &b) == 4 && !strcmp(b.p, s));
        t.e[0].allow = 1;
        a.n = 0;
        CHECK(priv_mask(&t, s, strlen(s), &a) == 2);
        CHECK(!strcmp(a.p, "a@corp.hu, [PRIVATE_EMAIL_2] and a@corp.hu, TAJ [PRIVATE_TAJ_1]"));
        b.n = 0;
        CHECK(priv_unmask(&t, "[PRIVATE_EMAIL_9] [PRIVATE_", 27, &b) == 0 && !strcmp(b.p, "[PRIVATE_EMAIL_9] [PRIVATE_"));
        free(a.p);
        free(b.p);
        priv_free(&t);
    }
    { /* JSON: only changed strings are rewritten, escapes and nested arguments survive, data: URLs are skipped */
        PrivTab t = {0};
        SB a = {0}, b = {0};
        const char *s = "{\"seed\":123456788,\"m\":[{\"content\":\"x\\ny a@corp.hu \\u00e9\"},{\"url\":\"data:image/png;base64,+36301234567\"},"
                        "{\"arguments\":\"{\\\"to\\\":\\\"b@corp.hu\\\",\\\"t\\\":\\\"q\\\\nz\\\"}\"}]}";
        const char *want = "{\"seed\":123456788,\"m\":[{\"content\":\"x\\ny [PRIVATE_EMAIL_1] \xC3\xA9\"},{\"url\":\"data:image/png;base64,+36301234567\"},"
                           "{\"arguments\":\"{\\\"to\\\":\\\"[PRIVATE_EMAIL_2]\\\",\\\"t\\\":\\\"q\\\\nz\\\"}\"}]}";
        CHECK(priv_json(&t, s, strlen(s), &a, 0, 0) == 2);
        CHECK(a.p && !strcmp(a.p, want));
        CHECK(priv_json(&t, a.p, a.n, &b, 1, 0) == 2);
        CHECK(b.p && strstr(b.p, "a@corp.hu") && strstr(b.p, "b@corp.hu") && !strstr(b.p, "PRIVATE"));
        a.n = 0;
        CHECK(priv_json(&t, "{\"a\":\"plain\\/text\"}", 20, &a, 0, 0) == 0 && !strcmp(a.p, "{\"a\":\"plain\\/text\"}"));
        free(a.p);
        free(b.p);
        priv_free(&t);
    }
    { /* a restored secret with quotes stays valid JSON */
        PrivTab t = {0};
        SB a = {0};
        priv_add(&t, "p\"q\\r1!", 7, PK_SECRET, 0);
        const char *s = "[{\"arguments\":\"{\\\"v\\\":\\\"[PRIVATE_SECRET_1]\\\"}\"}]";
        CHECK(priv_json(&t, s, strlen(s), &a, 1, 0) == 1);
        CHECK(a.p && !strcmp(a.p, "[{\"arguments\":\"{\\\"v\\\":\\\"p\\\\\\\"q\\\\\\\\r1!\\\"}\"}]"));
        free(a.p);
        priv_free(&t);
    }
    { /* one value under two kinds has one placeholder, and it comes back */
        PrivTab t = {0};
        SB a = {0}, b = {0};
        const char *s = "password=ghp_" "abcdefghijklmnopqrst1234 and ghp_" "abcdefghijklmnopqrst1234";
        CHECK(priv_mask(&t, s, strlen(s), &a) == 2 && t.n == 1);
        CHECK(priv_unmask(&t, a.p, a.n, &b) == 2 && !strcmp(b.p, s));
        free(a.p);
        free(b.p);
        priv_free(&t);
    }
    { /* many values: all of them come back */
        PrivTab t = {0};
        SB s = {0}, a = {0}, b = {0};
        for (int i = 0; i < 6000; i++)
            sb_printf(&s, "u%d@corp.hu ", i);
        CHECK(priv_mask(&t, s.p, s.n, &a) == 6000 && t.n == 6000 && strstr(a.p, "[PRIVATE_EMAIL_6000]"));
        CHECK(priv_unmask(&t, a.p, a.n, &b) == 6000 && !strcmp(b.p, s.p));
        free(s.p);
        free(a.p);
        free(b.p);
        priv_free(&t);
    }
    { /* what models make of a placeholder */
        static const char *const C[][2] = {
            {"PRIVATE_EMAIL_1.", "a@corp.hu."},
            {"\\[PRIVATE_EMAIL_1\\]", "a@corp.hu"},
            {"[PRIVATE_EMAIL_1](mailto:[PRIVATE_EMAIL_1])", "[a@corp.hu](mailto:a@corp.hu)"},
            {"[PRIVATE_EMAIL_1] (x)", "a@corp.hu (x)"},
            {"[PRIVATE_EMAIL_12] MY_PRIVATE_EMAIL_1 PRIVATE_EMAIL_1x", "[PRIVATE_EMAIL_12] MY_PRIVATE_EMAIL_1 PRIVATE_EMAIL_1x"},
            {"os.getenv(PRIVATE_KEY_1) [PRIVATE_KEY_1]", "os.getenv(PRIVATE_KEY_1) kk"}};
        PrivTab t = {0};
        priv_add(&t, "a@corp.hu", 9, PK_EMAIL, 0);
        priv_add(&t, "kk", 2, PK_KEY, 0);
        for (int i = 0; i < 6; i++)
        {
            SB b = {0};
            priv_unmask(&t, C[i][0], strlen(C[i][0]), &b);
            CHECK(!strcmp(sbs(&b), C[i][1]));
            free(b.p);
        }
        priv_free(&t);
    }
    { /* JSON inside a string: what only its key gives away, bare numbers, and text that only starts like JSON */
        PrivTab t = {0};
        SB a = {0}, b = {0};
        const char *s = "{\"m\":[{\"arguments\":\"{\\\"password\\\":\\\"hunter\\\",\\\"taj\\\":123456788,\\\"n\\\":\\\"a@corp.hu\\\"}\"},"
                        "{\"content\":\"{\\\"taj\\\":123456788}\"},{\"content\":\"[note] \\\"x\\\" a@corp.hu, TAJ 123456788\"}]}";
        const char *want = "{\"m\":[{\"arguments\":\"{\\\"password\\\":\\\"[PRIVATE_SECRET_1]\\\",\\\"taj\\\":\\\"[PRIVATE_TAJ_1]\\\",\\\"n\\\":\\\"[PRIVATE_EMAIL_1]\\\"}\"},"
                           "{\"content\":\"{\\\"taj\\\":[PRIVATE_TAJ_1]}\"},{\"content\":\"[note] \\\"x\\\" [PRIVATE_EMAIL_1], TAJ [PRIVATE_TAJ_1]\"}]}";
        CHECK(priv_json(&t, s, strlen(s), &a, 0, 0) == 6);
        CHECK(a.p && !strcmp(a.p, want));
        a.n = 0;
        CHECK(priv_json(&t, want, strlen(want), &a, 0, 0) == 0); /* masked text is not masked again */
        priv_free(&t);
        /* an allowed value stays, also next to an escape */
        priv_add(&t, "Hunter22", 8, PK_SECRET, 1);
        priv_add(&t, "a@corp.hu", 9, PK_EMAIL, 1);
        s = "[{\"arguments\":\"{\\\"c\\\":\\\"password=Hunter22\\\\na@corp.hu\\\"}\"}]";
        a.n = 0;
        CHECK(priv_json(&t, s, strlen(s), &a, 0, 0) == 0 && !strcmp(a.p, s));
        priv_free(&t);
        free(a.p);
        free(b.p);
    }
    { /* audio (base64 without a data: prefix) is not touched; "data: ..." is text */
        PrivTab t = {0};
        SB s = {0}, a = {0};
        sb_puts(&s, "{\"data\":\"");
        for (int i = 0; i < 300; i++)
            sb_puts(&s, "ab+36301234567/");
        sb_puts(&s, "\"}");
        CHECK(priv_json(&t, s.p, s.n, &a, 0, 0) == 0 && !strcmp(a.p, s.p));
        a.n = 0;
        CHECK(priv_json(&t, "[\"data: a@corp.hu\"]", 19, &a, 0, 0) == 1);
        free(s.p);
        free(a.p);
        priv_free(&t);
    }
    printf("%d checks, %d failed\n", runs, fails);
    return fails ? 1 : 0;
}
