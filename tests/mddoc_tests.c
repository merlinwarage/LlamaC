/* mddoc_tests.c - portable tests for md_doc.h: markdown to HTML and to .docx (read back with docs.h).
   Build: cl /nologo /W3 /utf-8 tests\mddoc_tests.c      Run: mddoc_tests.exe [out.docx]  (writes the sample) */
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
#include "../src/md_doc.h"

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

static void html(const char *md, const char *want, int line)
{
    char *h = mdd_html(md);
    runs++;
    if (!strstr(h, want))
    {
        fails++;
        printf("FAIL line %d: %s\n  got: %s\n  want: %s\n", line, md, h, want);
    }
    free(h);
}
#define H(md, want) html(md, want, __LINE__)

int main(int argc, char **argv)
{
    H("# Title", "<h1>Title</h1>");
    H("a **bold** and *it* and `x<y`", "<p>a <b>bold</b> and <i>it</i> and <code style=\"font-family:Consolas,monospace\">x&lt;y</code></p>");
    H("**a *b* c**", "<b>a </b><b><i>b</i></b><b> c</b>");
    H("snake_case_name and 2 * 3 * 4", "<p>snake_case_name and 2 * 3 * 4</p>");
    H("~~old~~", "<s>old</s>");
    H("***both*** x", "<p><b><i>both</i></b> x</p>");
    H("**a *b*** c", "<p><b>a </b><b><i>b</i></b> c</p>");
    H("*a **b***", "<p><i>a </i><b><i>b</i></b></p>");
    H("a<br>b<BR />c <b>", "<p>a<br>\nb<br>\nc &lt;b&gt;</p>");
    H("| A |\n|---|\n| x<br/>y |", "x<br>\ny</td>");
    H("\\*not\\*", "<p>*not*</p>");
    H("[site](https://x.hu/a?b=1&c=2)", "<a href=\"https://x.hu/a?b=1&amp;c=2\">site</a>");
    H("[x](javascript:alert)", "<p>[x](javascript:alert)</p>");
    H("<script>", "&lt;script&gt;");
    H("line one\nline two", "<p>line one<br>\nline two</p>");
    H("- a\n- b\n  - c\n- d", "<ul><li>a</li>\n<li>b<ul><li>c</li></ul>\n</li>\n<li>d</li></ul>");
    H("3. a\n4. b", "<ol start=\"3\"><li>a</li>\n<li>b</li></ol>");
    H("> q1\n> q2", "q1<br>\nq2</blockquote>");
    H("```c\nint a = 1 < 2;\n\n  b();\n```\nafter", "int a = 1 &lt; 2;\n\n  b();</pre>\n<p>after</p>");
    H("```\nnot closed", "not closed</pre>");
    H("| A | B |\n|---|:-:|\n| 1 | `a|b` |\n| 2 \\| 3 | |\n\nx", "</tr>\n</table>\n<p>x</p>");
    H("| A | B |\n|---|---|\n| 1 | `a|b` |", "<code style=\"font-family:Consolas,monospace\">a|b</code></td></tr>");
    H("a | b but no table", "<p>a | b but no table</p>");
    H("---", "<hr>");
    H("\xC3\x81rv\xC3\xADz", "<p>\xC3\x81rv\xC3\xADz</p>");

    { /* a code block cut off is closed with its own fence */
        static const char *const C[][2] = {{"a\n```c\nx", "```\n"}, {"```\nx\n```\n", ""}, {"~~~~\n```\n~~~", "~~~~\n"},
                                           {"`a` ``` b", ""}, {"  ```\nx\n  ```\n```py", "```\n"}};
        for (int i = 0; i < 5; i++)
        {
            SB o = {0};
            mdd_close_fence(C[i][0], &o);
            CHECK(!strcmp(sbs(&o), C[i][1]));
            free(o.p);
        }
    }
    { /* more than 200 numbered lists stay numbered */
        MdDoc d;
        SB s = {0};
        size_t len;
        char *z;
        memset(&d, 0, sizeof d);
        d.docx = 1;
        for (int i = 0; i < 300; i++)
            sb_puts(&s, "text\n\n2. a\n3. b\n\n");
        mdd_add(&d, s.p);
        CHECK(d.nnum == 300 && strstr(d.o.p, "<w:numId w:val=\"301\"/>") && strstr(d.nums.p, "<w:num w:numId=\"301\">"));
        z = mdd_docx(&d, &len);
        CHECK(z && len);
        free(z);
        free(s.p);
    }
    { /* .docx: the parts are readable and keep the text, lists restart, links become relationships */
        MdDoc d;
        size_t len = 0;
        char err[200] = "", *z, *t;
        memset(&d, 0, sizeof d);
        d.docx = 1;
        mdd_add(&d, "# Jelent\xC3\xA9s\n\nSz\xC3\xB6veg **f\xC3\xA9lk\xC3\xB6v\xC3\xA9r** & [link](https://example.org/x)\x01.\n\n"
                   "1. egy\n2. kett\xC5\x91\n\ntext\n\n1. \xC3\xBAjra\n\n| A | B |\n|---|---|\n| c1 | c2 |\n\n```\ncode line\n```\n- bullet");
        CHECK(d.nnum == 2 && d.nlink == 1);
        z = mdd_docx(&d, &len);
        CHECK(z && len > 1000 && !memcmp(z, "PK\3\4", 4));
        if (argc > 1)
        {
            FILE *f = fopen(argv[1], "wb");
            if (f)
                fwrite(z, 1, len, f), fclose(f);
        }
        t = docx_text((const unsigned char *)z, len, err, sizeof err);
        CHECK(t != NULL);
        if (t)
        {
            CHECK(strstr(t, "Jelent\xC3\xA9s") && strstr(t, "f\xC3\xA9lk\xC3\xB6v\xC3\xA9r & link"));
            CHECK(strstr(t, "kett\xC5\x91") && strstr(t, "c1") && strstr(t, "c2") && strstr(t, "code line") && strstr(t, "bullet"));
            CHECK(!strchr(t, '\x01'));
        }
        free(t);
        free(z);
    }
    printf("%d checks, %d failed\n", runs, fails);
    return fails ? 1 : 0;
}
