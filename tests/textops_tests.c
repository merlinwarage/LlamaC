/* textops_tests.c - portable tests for the text helpers (whitespace-tolerant edit, log folding, diff, BM25)
   Build: cl /nologo /W3 /utf-8 tests\textops_tests.c   (or: cc -std=c99 tests/textops_tests.c -lm) */
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stddef.h>
#include <math.h>
#include <ctype.h>
#include "../src/util.h"
#include "../src/prompts.h"
#include "../src/regex.h"
#include "../src/textops.h"

static int fails, runs;
#define CHECK(c)                                                    \
    do                                                              \
    {                                                               \
        runs++;                                                     \
        if (!(c))                                                   \
        {                                                           \
            fails++;                                                \
            printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c);     \
        }                                                           \
    } while (0)

static void t_ws_replace(void)
{
    int cnt, line;
    char *r;
    /* indentation differs: the file uses 8 spaces, old_text 4; new_text gets the file's indentation */
    r = tx_ws_replace("int f(void)\n{\n        int a = 1;\n        return a;\n}\n",
                      "    int a = 1;\n    return a;", "    int a = 2;\n    if (a)\n        a++;\n    return a;", 0, &cnt, &line);
    CHECK(r && cnt == 1 && line == 3);
    CHECK(r && !strcmp(r, "int f(void)\n{\n        int a = 2;\n        if (a)\n            a++;\n        return a;\n}\n"));
    free(r);
    /* trailing spaces and inner whitespace width */
    r = tx_ws_replace("x  =   1;   \ny = 2;\n", "x = 1;", "x = 3;", 0, &cnt, &line);
    CHECK(r && !strcmp(r, "x = 3;\ny = 2;\n"));
    free(r);
    /* ambiguous without replace_all, both replaced with it */
    r = tx_ws_replace("a();\nb();\n  a();\n", "a();", "c();", 0, &cnt, &line);
    CHECK(!r && cnt == 2);
    r = tx_ws_replace("a();\nb();\n  a();\n", "a();", "c();", 1, &cnt, &line);
    CHECK(r && cnt == 2 && !strcmp(r, "c();\nb();\n  c();\n"));
    free(r);
    /* CRLF file keeps CRLF */
    r = tx_ws_replace("one\r\n  two\r\nthree\r\n", "two\nthree", "TWO\nTHREE", 0, &cnt, &line);
    CHECK(r && !strcmp(r, "one\r\n  TWO\r\n  THREE\r\n"));
    free(r);
    /* blank edge lines of old_text are ignored, and the same number dropped from new_text */
    r = tx_ws_replace("p\nq\nr\n", "\nq\n", "\nQ\n", 0, &cnt, &line);
    CHECK(r && !strcmp(r, "p\nQ\nr\n"));
    free(r);
    /* no match */
    r = tx_ws_replace("a();\n  b(1);\nc();\n", "b(1);", "", 0, &cnt, &line); /* deleting a line takes its break */
    CHECK(r && !strcmp(r, "a();\nc();\n"));
    free(r);
    r = tx_ws_replace("a();\r\n    b(1);", "b(1);", "", 0, &cnt, &line); /* the last line: the break before it */
    CHECK(r && !strcmp(r, "a();"));
    free(r);
    r = tx_ws_replace("abc\n", "abd", "x", 0, &cnt, &line);
    CHECK(!r && cnt == 0);
    /* whitespace inside a token must still differ */
    r = tx_ws_replace("ab\n", "a b", "x", 0, &cnt, &line);
    CHECK(!r && cnt == 0);
}

static void t_fold(void)
{
    char *r = tx_fold("\x1b[31mred\x1b[0m\nx\nx\nx\nprogress 10%\rprogress 100%\nwarning C4996: 'strcpy' may be unsafe in file\nok\nwarning C4996: 'strcpy' may be unsafe in file\n");
    CHECK(strstr(r, "red\n") == r);
    CHECK(strstr(r, "[previous line repeated 2 more times]") != NULL);
    CHECK(strstr(r, "progress 10%") == NULL && strstr(r, "progress 100%") != NULL);
    CHECK(strstr(r, "[1 repeated line omitted]") != NULL);
    free(r);
    r = tx_fold("first line\r\r\nsecond\r\n"); /* CRLF through a text-mode stream: line ends, not rewrites */
    CHECK(!strcmp(r, "first line\nsecond\n"));
    free(r);
}

static void t_diff(void)
{
    char *d = tx_diff("a\nb\nc\nd\ne\nf\ng\n", "a\nb\nc\nD\ne\nf\ng\n", 4000);
    CHECK(strstr(d, "1 line(s) removed, 1 added") != NULL);
    CHECK(strstr(d, "- d\n+ D\n") != NULL);
    CHECK(strstr(d, "  b\n  c\n") != NULL); /* context */
    free(d);
    d = tx_diff("same\n", "same\n", 4000);
    CHECK(strstr(d, "0 line(s) removed, 0 added") != NULL);
    free(d);
    d = tx_diff("", "new\nfile\n", 4000);
    CHECK(strstr(d, "+ new\n+ file\n") != NULL);
    free(d);
}

static void t_udiff(void)
{
    char *d = tx_udiff("a.c", "1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n", "1\n2\n3\n4\nFIVE\n6\n7\n8\n9\n10\n", 3, 48000, 0, 0);
    CHECK(!strncmp(d, "a.c\n+1 -1 \n", 11));
    CHECK(strstr(d, "@@ -2,7 +2,7 @@\n 2\n 3\n 4\n-5\n+FIVE\n 6\n 7\n 8\n") != NULL);
    free(d);
    d = tx_udiff("n.txt", "", "x\ny\n", 3, 48000, 1, 0); /* a new file: only additions, from the top */
    CHECK(!strncmp(d, "n.txt\n+2 -0 n\n@@ -0,0 +1,2 @@\n+x\n+y\n", 36));
    free(d);
    d = tx_udiff("s", "a\r\nb\r\n", "a\r\nb\r\n", 3, 48000, 0, 0); /* no change: header only, CR dropped */
    CHECK(!strcmp(d, "s\n+0 -0 \n"));
    free(d);
    /* two changes far apart: two hunks; close ones: one */
    {
        SB a = {0}, b = {0};
        for (int i = 1; i <= 40; i++)
        {
            sb_printf(&a, "line %d\n", i);
            sb_printf(&b, i == 5 || i == 30 ? "LINE %d\n" : "line %d\n", i);
        }
        d = tx_udiff("p", sbs(&a), sbs(&b), 3, 48000, 0, 0);
        CHECK(strstr(d, "@@ -2,7 +2,7 @@") != NULL);
        CHECK(strstr(d, "@@ -27,7 +27,7 @@") != NULL);
        free(d);
        d = tx_udiff("p", sbs(&a), sbs(&b), 3, 10, 0, 0); /* cut after the first hunk: counts stay exact */
        CHECK(!strncmp(d, "p\n+2 -2 t\n", 10));
        CHECK(strstr(d, "@@ -27") == NULL);
        free(d);
        free(a.p);
        free(b.p);
    }
    { /* a long file (middle over the full LCS table): edits far apart stay two small hunks (band LCS) */
        SB a = {0}, b = {0};
        for (int i = 1; i <= 4000; i++)
        {
            sb_printf(&a, "row %d\n", i);
            if (i == 10)
                sb_puts(&b, "new A\nnew B\n"); /* 2 inserted: the rest of B is shifted */
            if (i == 3990)
                sb_puts(&b, "CHANGED\n");
            else
                sb_printf(&b, "row %d\n", i);
        }
        d = tx_udiff("big", sbs(&a), sbs(&b), 3, 48000, 0, 0);
        CHECK(!strncmp(d, "big\n+3 -1 \n", 11));
        CHECK(strstr(d, "@@ -7,6 +7,8 @@\n") != NULL);
        CHECK(strstr(d, "@@ -3987,7 +3989,7 @@\n row 3987\n row 3988\n row 3989\n-row 3990\n+CHANGED\n") != NULL);
        free(d);
        free(a.p);
        free(b.p);
    }
    d = tx_udiff("del", "x\ny\n", "", 3, 48000, 0, 1);
    CHECK(strstr(d, "+0 -2 d\n@@ -1,2 +0,0 @@\n-x\n-y\n") != NULL);
    free(d);
}

static void t_bm25(void)
{
    const char *docs[] = {"Prefers PowerShell over Bash for Windows scripts", "Works on the LlamaC native Win32 client in C",
                          "Likes hiking in the mountains", "Uses llama-server with a Qwen3 model"};
    double s[4];
    tx_bm25("how do I write a powershell script", docs, 4, s);
    CHECK(s[0] > 0 && s[0] > s[1] && s[0] > s[2] && s[0] > s[3]);
    tx_bm25("fix the LlamaC client", docs, 4, s);
    CHECK(s[1] > s[0] && s[1] > s[2]);
    tx_bm25("zzz", docs, 4, s);
    CHECK(s[0] == 0 && s[1] == 0);
}

static void t_symbols(void)
{
    struct
    {
        const char *name, *line;
        int want;
    } T[] = {
        {"fs_edit", "static char *fs_edit(J *a)", 1},
        {"fs_edit", "static char *fs_edit(J *a);", 2},
        {"fs_edit", "    res = fs_edit(a);", 0},
        {"fs_edit", "    return fs_edit(a);", 0},
        {"fs_edit", "    if (fs_edit(a))", 0},
        {"fs_edit", "        printf(\"%d\", fs_edit(a));", 0},
        {"Node", "typedef struct Node", 1},
        {"Node", "} Node;", 1},
        {"MAX_PATH", "#define MAX_PATH 260", 1},
        {"parse", "def parse(self, text):", 1},
        {"Parser", "class Parser(Base):", 1},
        {"handler", "export async function handler(req, res) {", 1},
        {"render", "  render() {", 1},
        {"render", "  async render(props: Props): Promise<void> {", 1},
        {"render", "  render();", 0},
        {"Config", "export interface Config {", 1},
        {"Config", "type Config = {", 1},
        {"apiUrl", "export const apiUrl = 'x';", 1},
        {"onClick", "const onClick = async (e) => {", 1},
        {"onClick", "  onClick: function () {", 1},
        {"Serve", "func (s *Server) Serve(l net.Listener) error {", 1},
        {"Serve", "func Serve(addr string) {", 1},
        {"run", "pub(crate) async fn run(&self) -> Result<()> {", 1},
        {"Thing", "pub struct Thing {", 1},
        {"Save", "    public static async Task<int> Save(string path)", 1},
        {"Save", "    var n = await Save(path);", 0},
        {"main", "main(int argc, char **argv)", 1},
    };
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++)
    {
        Rx rx[SYM_NRX];
        int got;
        CHECK(tx_sym_compile(rx, T[i].name));
        got = tx_sym_line(rx, T[i].line, strlen(T[i].line));
        if (got != T[i].want)
            printf("  symbol %s in \"%s\": got %d, want %d\n", T[i].name, T[i].line, got, T[i].want);
        CHECK(got == T[i].want);
        for (int k = 0; k < SYM_NRX; k++)
            rx_free(&rx[k]);
    }
    CHECK(!tx_sym_name_ok("a b"));
    CHECK(!tx_sym_name_ok("x.*"));
    CHECK(tx_sym_name_ok("$scope"));
}

/* find_symbol without a name: the outline of one file */
static void out_check(const char *src, int py, const char *want, int want_lines)
{
    TxOutRx R;
    SB o = {0};
    int nl = 0, cut = 0;
    CHECK(tx_out_init(&R));
    tx_outline(&R, &o, src, strlen(src), py, "", 100, &nl, &cut);
    if (strcmp(sbs(&o), want) || nl != want_lines)
        printf("  outline (%d lines):\n%s  want (%d lines):\n%s", nl, sbs(&o), want_lines, want);
    CHECK(!strcmp(sbs(&o), want));
    CHECK(nl == want_lines && !cut);
    tx_out_free(&R);
    free(o.p);
}
static void scope_check(const char *src, int py, int ln, const char *want)
{
    TxOutRx R;
    TxScope S;
    char b[200];
    CHECK(tx_out_init(&R));
    tx_scope_build(&R, src, strlen(src), py, &S);
    tx_scope_of(&S, ln, b, sizeof b);
    if (strcmp(b, want))
        printf("  scope of line %d: got \"%s\", want \"%s\"\n", ln, b, want);
    CHECK(!strcmp(b, want));
    tx_scope_free(&S);
    tx_out_free(&R);
}
static void t_outline(void)
{
    TxOutRx R;
    SB o = {0};
    int nl, cut;
    out_check("/* header */\n"
              "#include <stdio.h>\n"
              "#define MAXN 10\n"
              "#define SQ(x) \\\n"
              "    ((x) * (x))\n"
              "typedef struct\n"
              "{\n"
              "    const char *name;\n"
              "    struct Item *next;\n"
              "} Item;\n"
              "static int helper(int a);\n"
              "\n"
              "static int helper(int a)\n"
              "{\n"
              "    const int k = 2;\n"
              "#ifdef DEBUG\n"
              "    printf(\"x /* \");\n"
              "#endif\n"
              "    return a * k;\n"
              "}\n"
              "\n"
              "/* old\n"
              "int fake(void) {\n"
              "*/\n"
              "int main(int argc,\n"
              "         char **argv)\n"
              "{\n"
              "    init();\n"
              "cleanup:\n"
              "    return 0;\n"
              "}\n",
              0,
              "L3: #define MAXN 10\n"
              "L4-5: #define SQ(x) \\\n"
              "L6-10: typedef struct ... } Item;\n"
              "L11: static int helper(int a);  (declaration)\n"
              "L13-20: static int helper(int a)\n"
              "L25-31: int main(int argc,\n",
              31);
    out_check("import os\n"
              "\n"
              "@dataclass\n"
              "class Item(Base):\n"
              "    \"\"\"Doc.\n"
              "\n"
              "def not_this(): pass\n"
              "    \"\"\"\n"
              "    name: str = ''\n"
              "\n"
              "    @property\n"
              "    def size(self):\n"
              "        def inner():\n"
              "            return 1\n"
              "        return inner()\n"
              "\n"
              "    async def load(self,\n"
              "                   path):\n"
              "        pass\n"
              "\n"
              "# comment\n"
              "def main():\n"
              "    x = '''\n"
              "text at column 0\n"
              "'''\n"
              "    return x\n"
              "\n"
              "if __name__ == '__main__':\n"
              "    main()\n",
              1,
              "L3-19: class Item(Base):\n"
              "  L11-15: def size(self):\n"
              "  L17-19: async def load(self,\n"
              "L22-26: def main():\n",
              29);
    out_check("import x from 'y'\n"
              "export const API = 'u'\n"
              "export class Store {\n"
              "  constructor(a) {\n"
              "    this.a = a\n"
              "  }\n"
              "  async load() {\n"
              "    const t = `\n"
              "}\n"
              "`\n"
              "    return t\n"
              "  }\n"
              "}\n"
              "function helper(x) {\n"
              "  return x\n"
              "}\n"
              "init()\n"
              "const onClick = async (e) => {\n"
              "  go(e)\n"
              "}\n",
              0,
              "L2: export const API = 'u'\n"
              "L3-13: export class Store {\n"
              "  L4-6: constructor(a) {\n"
              "  L7-12: async load() {\n"
              "L14-16: function helper(x) {\n"
              "L18-20: const onClick = async (e) => {\n",
              20);
    out_check("namespace app {\n"
              "class Box : public Base {\n"
              "public:\n"
              "    Box();\n"
              "    int size() const;\n"
              "private:\n"
              "    int n_;\n"
              "};\n"
              "int Box::size() const\n"
              "{\n"
              "    return n_;\n"
              "}\n"
              "}\n",
              0,
              "L1: namespace app {\n"
              "L2-8: class Box : public Base {\n"
              "  L5: int size() const;  (declaration)\n"
              "L9-12: int Box::size() const\n",
              13);
    out_check("package main\r\n"
              "type Server struct {\r\n"
              "\tAddr string\r\n"
              "}\r\n"
              "func (s *Server) Serve() error {\r\n"
              "\treturn nil\r\n"
              "}",
              0,
              "L2-4: type Server struct {\n"
              "L5-7: func (s *Server) Serve() error {\n",
              7);
    out_check("Plain text, no code here.\nJust words.\n", 0, "", 2);
    out_check("#define A 1 /* x\n   y: z */\nint f(void);\n", 0, "L1: #define A 1 /* x\nL3: int f(void);  (declaration)\n", 3);
    /* scope labels: the defined name per language, nesting, lines outside every definition */
    scope_check("class Item(Base):\n    def size(self):\n        return 1\n\ndef main():\n    pass\n", 1, 3, "Item.size");
    scope_check("class Item(Base):\n    def size(self):\n        return 1\n\ndef main():\n    pass\n", 1, 5, "main");
    scope_check("class Item(Base):\n    def size(self):\n        return 1\n\ndef main():\n    pass\n", 1, 4, "");
    scope_check("int Box::size() const\n{\n    return n_;\n}\n", 0, 3, "Box::size");
    scope_check("func (s *Server) Serve() error {\n\treturn nil\n}\n", 0, 2, "Serve");
    scope_check("impl<'a> Client<'a> {\n    pub(crate) fn run(&self) {\n        go();\n    }\n}\n", 0, 3, "Client.run");
    scope_check("typedef struct\n{\n    int n;\n} Item;\n", 0, 3, "Item");
    scope_check("struct Foo *make_foo(void)\n{\n    return 0;\n}\n", 0, 3, "make_foo");
    scope_check("export const onClick = async (e) => {\n  go(e)\n}\n", 0, 2, "onClick");
    scope_check("export class Store {\n  async load(): Promise<void> {\n    x()\n  }\n}\n", 0, 3, "Store.load");
    scope_check("#define SQ(x) \\\n    ((x) * (x))\n", 0, 2, "SQ");
    scope_check("namespace App {\n    public class Repo {\n        public static async Task<int> Save(string path)\n        {\n"
                "            return 1;\n        }\n    }\n}\n", 0, 5, "App.Repo.Save");
    { /* grep hits carry the label, context lines do not */
        const char *src = "class Item(Base):\n    def size(self):\n        return 1\n";
        TxScope S;
        Rx rx;
        CHECK(tx_out_init(&R));
        tx_scope_build(&R, src, strlen(src), 1, &S);
        CHECK(rx_compile(&rx, "return", 0));
        tx_grep_buf(&o, "f.py", src, strlen(src), &rx, 1, 10, &S);
        CHECK(!strcmp(sbs(&o), "f.py-2-     def size(self):\nf.py:3 [Item.size]:         return 1\n"));
        if (strcmp(sbs(&o), "f.py-2-     def size(self):\nf.py:3 [Item.size]:         return 1\n"))
            printf("  grep with scope:\n%s", sbs(&o));
        rx_free(&rx);
        tx_scope_free(&S);
        tx_out_free(&R);
        free(o.p);
        o.p = NULL, o.n = o.cap = 0;
    }
    /* the entry limit */
    CHECK(tx_out_init(&R));
    tx_outline(&R, &o, "int a(void);\nint b(void);\nint c(void);\n", 39, 0, "  ", 2, &nl, &cut);
    CHECK(cut && !strcmp(sbs(&o), "  L1: int a(void);  (declaration)\n  L2: int b(void);  (declaration)\n"));
    tx_out_free(&R);
    free(o.p);
}

/* compare_lines core: a and b as text ('\n' separated, a final break optional); b may hold several parts split at '|' */
static int g_whole; /* compare as if no source range was given */
static char *cmp_run(const char *a, int a1, const char *b, int maxrep)
{
    char *bb = xstrdup(b), *pa = xstrdup(a);
    TxLine *A, *B = NULL;
    TxPart pt[4];
    int an, bn = 0, np = 0;
    SB o = {0};
    A = tx_lines(pa, &an);
    if (an && !A[an - 1].n && strlen(pa) && pa[strlen(pa) - 1] == '\n')
        an--;
    for (char *s = bb, *e; s; s = e ? e + 1 : NULL)
    { /* parts named f, g, h */
        e = strchr(s, '|');
        if (e)
            *e = 0;
        pt[np].first = 1;
        pt[np].name = np == 0 ? "f" : np == 1 ? "g" : "h";
        {
            int c;
            TxLine *L = tx_lines(s, &c);
            if (c && !L[c - 1].n && (!*s || s[strlen(s) - 1] == '\n'))
                c--; /* the empty "line" after the final break (or of an empty text) */
            pt[np].at = bn;
            B = (TxLine *)realloc(B, (size_t)(bn + c + 1) * sizeof(TxLine));
            memcpy(B + bn, L, (size_t)c * sizeof(TxLine));
            bn += c;
            free(L);
        }
        np++;
    }
    tx_cmp_report(&o, A, an, a1, B, bn, pt, np, maxrep, g_whole);
    free(A);
    free(B);
    free(bb);
    free(pa);
    return o.p;
}
static void t_compare(void)
{
    char *r;
    r = cmp_run("a\nb\nc\n", 1, "a\nb\nc\n", 10);
    CHECK(r && !strncmp(r, "IDENTICAL: all 3 source lines", 29));
    free(r);
    /* the duplicated line of the LlamaC Loop snake test */
    r = cmp_run("let last=0;\nfunction frame(now){\n  requestAnimationFrame(frame);\n  draw();\n}\n", 1158,
                "let last=0;\nfunction frame(now){\nfunction frame(now){\n  requestAnimationFrame(frame);\n  draw();\n}\n", 10);
    CHECK(r && strstr(r, "DIFFERENT: 5 of 5 source lines match in order; 0 missing, 1 extra, 0 changed") == r);
    CHECK(r && strstr(r, "- extra: 1 line(s) not in the source at f line 3: \"function frame(now){\"\n"));
    free(r);
    r = cmp_run("one\ntwo\nthree\nfour\nfive\n", 10, "one\ntwo\nfour\nfive\n", 10);
    CHECK(r && strstr(r, "- missing: source line 12 is not in the copy (place: before f line 3): \"three\"\n"));
    free(r);
    r = cmp_run("one\ntwo\nthree\nfour\n", 1, "one\ntwo\n", 10);
    CHECK(r && strstr(r, "- missing: source lines 3-4 (2 lines) are not in the copy (place: after its last line): \"three\" ... \"four\"\n"));
    free(r);
    r = cmp_run("if (a) {\n  x = 1;\n}\n", 1, "if (a) {\n    x  = 1;\n}\n", 10);
    CHECK(r && strstr(r, "- changed: source line 2 \"x = 1;\" is f line 2 \"x  = 1;\" (only spaces / tabs differ)\n"));
    free(r);
    r = cmp_run("if (a) {\n  x = 1;\n}\n", 1, "if (a) {\n  x = 2;\n}\n", 10);
    CHECK(r && strstr(r, "- changed: source line 2 \"x = 1;\" is f line 2 \"x = 2;\"\n"));
    free(r);
    /* an appended copy inside a larger file */
    r = cmp_run("p\nq\nr\n", 40, "<html>\n<head>\np\nq\nr\n</html>\n", 10);
    CHECK(r && strstr(r, "IDENTICAL BLOCK: all 3 source lines are in the copy, in order, at f line 3 to f line 5. The copy also has 2 other line(s) before and 1 after them.\n") == r);
    free(r);
    /* blocks in another order (a split grouped by topic) */
    r = cmp_run("Alpha\nBravo\nCharlie\nDelta\nEcho\nFoxtrot\nGolf\nHotel\n", 1, "Alpha\nBravo\nFoxtrot\nGolf\nHotel\nCharlie\nDelta\nEcho\n", 10);
    CHECK(r && strstr(r, "SAME LINES, OTHER ORDER: all 8 source lines") == r);
    CHECK(r && strstr(r, "- moved: source lines 6-8 (3 lines) are in the copy, but at another place: f line 3: \"Foxtrot\" ... \"Hotel\"\n"));
    free(r);
    /* several files one after another: positions are named per file */
    r = cmp_run("a1\na2\na3\nb1\nb2\nb3\n", 100, "a1\na2\na3\n|b1\nX\nb2\nb3\n", 10);
    CHECK(r && strstr(r, "- extra: 1 line(s) not in the source at g line 2: \"X\"\n"));
    free(r);
    r = cmp_run("a1\na2\na3\nb1\nb2\nb3\n", 1, "a1\na2\na3\n|b1\nb2\nb3\n", 10);
    CHECK(r && !strncmp(r, "IDENTICAL:", 10));
    free(r);
    /* blank lines do not mislead the resync */
    r = cmp_run("x\n\ny\n\nz\n", 1, "x\n\n\ny\n\nz\n", 10);
    CHECK(r && strstr(r, "1 extra") && strstr(r, "- extra: 1 line(s) not in the source at f line 3: \"\"\n"));
    free(r);
    /* the list is capped */
    r = cmp_run("a\nb\nc\nd\ne\nf\n", 1, "a\nB\nc\nD\ne\nF\n", 2);
    CHECK(r && strstr(r, "- ... and 1 more difference(s).\n") && strstr(r, "3 changed"));
    free(r);
    /* the whole source against one part: the copy is found in it */
    g_whole = 1;
    r = cmp_run("l1\nl2\nl3\nl4\nl5\nl6\nl7\nl8\nl9\nl10\n", 1, "l4\nl5\nl6\nl7\n", 10);
    CHECK(r && !strcmp(r, "COPY OF A BLOCK: the copy (4 lines) is exactly source lines 4-7, in order; the other 6 source line(s) are not in it.\n"));
    free(r);
    g_whole = 0; /* with a range given, the same is a defect */
    r = cmp_run("l1\nl2\nl3\nl4\nl5\nl6\nl7\nl8\nl9\nl10\n", 1, "l4\nl5\nl6\nl7\n", 10);
    CHECK(r && strstr(r, "DIFFERENT: 4 of 10") == r && strstr(r, "- missing: source lines 8-10 (3 lines)"));
    free(r);
    /* ... and with a defect inside: the start is still found */
    r = cmp_run("{\n}\nl1\n}\nl4\nl5\nl6\nl7\nl8\n}\nl9\nl10\n", 1, "l4\nl5\nl5\nl6\nl7\n", 10);
    CHECK(r && strstr(r, "- missing: source lines 1-4 (4 lines)") && strstr(r, "- extra: 1 line(s) not in the source at f line 3: \"l5\""));
    free(r);
    /* a blank line at another place is not "moved" (blank lines repeat everywhere) */
    r = cmp_run("\nx1\nx2\nx3\n", 1, "x1\nx2\nx3\n\n", 10);
    CHECK(r && strstr(r, "1 missing, 1 extra, 0 changed, 0 moved"));
    free(r);
    /* an empty copy */
    r = cmp_run("a\nb\n", 1, "", 10);
    CHECK(r && strstr(r, "0 of 2 source lines match") && strstr(r, "2 missing"));
    free(r);
}

static void t_has_words(void)
{
    const char *h = "Temperature Randomness. Lower = focused and repeatable top_k";
    CHECK(tx_has_words(h, ""));
    CHECK(tx_has_words(h, "   "));
    CHECK(tx_has_words(h, "temp"));
    CHECK(tx_has_words(h, "REPEAT  focus"));
    CHECK(tx_has_words(h, "top_k"));
    CHECK(!tx_has_words(h, "temp hotkey"));
    CHECK(!tx_has_words(h, "temperatures"));
    CHECK(!tx_has_words("", "a"));
}

static void t_clip_cmd(void)
{
    SB log = {0}, o = {0}, o2 = {0};
    const char *e;
    CHECK(tx_err_line("parser.c(77): error C2143: syntax error", 40));
    CHECK(tx_err_line("Traceback (most recent call last):", 34));
    CHECK(tx_err_line("FAILED tests/test_x.py::test_a", 30));
    CHECK(tx_err_line("3 failed, 10 passed", 19));
    CHECK(!tx_err_line("Build succeeded. 0 Error(s)", 27));
    CHECK(!tx_err_line("0 errors, 0 warnings", 20));
    CHECK(!tx_err_line("no failures", 11));
    CHECK(!tx_err_line("cl /Werror main.c", 17)); /* inside a word */
    CHECK(!tx_err_line("terror", 6));
    CHECK(!tx_err_line("compiling unit 7 ok", 19));
    for (int i = 0; i < 4000; i++)
    {
        if (i == 2000)
            sb_puts(&log, "lexer.c(12): fatal error C1083: cannot open include file\n");
        sb_printf(&log, "compiling unit %d ok\n", i);
    }
    sb_puts(&log, "BUILD FAILED\n");
    tx_clip_cmd(&o, log.p, 8000);
    e = strstr(sbs(&o), "lexer.c(12): fatal error C1083");
    CHECK(e != NULL);
    CHECK(e && e[-1] == '\n' && strstr(e, "cannot open include file\n")); /* whole line */
    CHECK(!strncmp(sbs(&o), "compiling unit 0 ok", 19));
    CHECK(strstr(sbs(&o), "BUILD FAILED\n") != NULL);
    CHECK(o.n < 8000 + 200);
    CHECK(strstr(sbs(&o), "unit 1999 ok") != NULL); /* the lines before it */
    tx_clip_cmd(&o2, log.p, 8000);
    CHECK(!strcmp(o.p, o2.p)); /* deterministic */
    free(o.p), free(o2.p);
    memset(&o, 0, sizeof o);
    memset(&o2, 0, sizeof o2);
    /* no failure line: start 1/3 + end, as before */
    {
        SB ok = {0};
        size_t h;
        for (int i = 0; i < 4000; i++)
            sb_printf(&ok, "compiling unit %d ok\n", i);
        tx_clip_cmd(&o, ok.p, 6000);
        h = tx_cut(ok.p, ok.n, 2000);
        CHECK(!strncmp(o.p, ok.p, h));
        CHECK(strstr(o.p, "omitted to fit the context") != NULL);
        CHECK(!strcmp(o.p + o.n - 21, "compiling unit 3999 ok\n" + 2));
        CHECK(o.n < 6000 + 80);
        free(o.p);
        memset(&o, 0, sizeof o);
        tx_clip_cmd(&o, "short", 6000);
        CHECK(!strcmp(o.p, "short"));
        free(o.p);
        free(ok.p);
    }
    free(log.p);
}
/* code fences: backticks or tildes, a closing fence of the same character at least as long, nothing after it */
static void t_fences(void)
{
    char ch = 0;
    CHECK(tx_fence_open("```python", 9, &ch) == 3 && ch == '`');
    CHECK(tx_fence_open("````", 4, &ch) == 4);
    CHECK(tx_fence_open("~~~ c", 5, &ch) == 3 && ch == '~');
    CHECK(tx_fence_open("   ```", 6, &ch) == 3);
    CHECK(tx_fence_open("~~~`x", 5, &ch) == 3); /* a backtick in a tilde fence's info string is allowed */
    CHECK(tx_fence_open("``", 2, &ch) == 0);
    CHECK(tx_fence_open("```a``` b", 9, &ch) == 0); /* inline code */
    CHECK(tx_fence_open("x ```", 5, &ch) == 0);
    CHECK(tx_fence_close("```", 3, '`', 3));
    CHECK(tx_fence_close("  `````  \r", 10, '`', 3));
    CHECK(!tx_fence_close("``", 2, '`', 3));
    CHECK(!tx_fence_close("```python", 9, '`', 3)); /* an info string: not a closing fence */
    CHECK(!tx_fence_close("~~~", 3, '`', 3));
    CHECK(!tx_fence_close("```", 3, '`', 4)); /* shorter than the opening fence */
    {
        const char *a = "a\n````md\n```\ninner\n```\n````\nb\n";
        const char *b = "a\n````md\n```\ninner\n```\n";
        const char *c = "x\n~~~\ncode\n```\n";
        const char *d = "x\n```c\nint a;\n```python\nmore\n```\ny\n";
        CHECK(tx_block_end(a, 0, strlen(a)) == strlen(a));
        CHECK(tx_block_end(b, 0, strlen(b)) == 2); /* the ```` block is still open */
        CHECK(tx_block_end(c, 0, strlen(c)) == 2); /* ``` does not close ~~~ */
        CHECK(tx_block_end(d, 0, strlen(d)) == strlen(d));
    }
}

/* regex.h glob_match: the glob tool and include filters (paths relative to the root, '/' separated) */
static void t_glob(void)
{
    CHECK(glob_match("*.c", "src/a.c") && !glob_match("*.c", "src/a.h")); /* no '/': the name only */
    CHECK(glob_match("src/*.c", "src/a.c") && !glob_match("src/*.c", "src/x/a.c"));
    CHECK(glob_match("src/**/*.c", "src/a.c") && glob_match("src/**/*.c", "src/x/y/a.c"));
    CHECK(glob_match("**/*.c", "a.c") && glob_match("**/*.c", "x/a.c"));
    /* "**" at the end: everything below (matched nothing before 2026-12-12) */
    CHECK(glob_match("**", "a.c") && glob_match("**", "x/y/a.c"));
    CHECK(glob_match("src/**", "src/a.c") && glob_match("src/**", "src/x/a.c") && !glob_match("src/**", "lib/a.c"));
    CHECK(glob_match("src/**/", "src/a.c") && !glob_match("src/**", "srcx/a.c"));
    CHECK(glob_match("SRC/A.C", "src/a.c") && glob_match("?.c", "a.c") && !glob_match("?.c", "ab.c"));
    CHECK(!glob_match("*a*a*a*a*a*a*a*a*b", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa")); /* budget, no hang */
}
static void t_numbered(void)
{ /* numbered lines of a CRLF text carry no \r */
    SB o = {0};
    tx_numbered(&o, "a\r\nb\r\nc", 7, 5);
    CHECK(!strcmp(sbs(&o), "     5\ta\n     6\tb\n     7\tc"));
    o.n = 0;
    tx_numbered(&o, "x\n\r\n", 4, 1);
    CHECK(!strcmp(sbs(&o), "     1\tx\n     2\t\n"));
    free(o.p);
}
static void t_replace(void)
{ /* new_text's line breaks follow the file at the matched place */
    size_t f;
    char *r = tx_replace("a\r\nb\r\nc\r\n", "b", "x\ny\nz", 0, &f);
    CHECK(!strcmp(r, "a\r\nx\r\ny\r\nz\r\nc\r\n") && f == 3);
    free(r);
    r = tx_replace("a\nb\nc", "b", "x\r\ny", 0, &f); /* CRLF in new_text, LF file */
    CHECK(!strcmp(r, "a\nx\ny\nc"));
    free(r);
    r = tx_replace("a\r\nb", "b", "x\ny", 0, &f); /* last line: the break before it counts */
    CHECK(!strcmp(r, "a\r\nx\r\ny"));
    free(r);
    r = tx_replace("one", "one", "x\ny", 0, &f); /* no break in the file: LF */
    CHECK(!strcmp(r, "x\ny") && f == 0);
    free(r);
    r = tx_replace("a\nk\r\nk\n", "k", "p\nq", 1, &f); /* mixed file: per place */
    CHECK(!strcmp(r, "a\np\r\nq\r\np\nq\n"));
    free(r);
    r = tx_replace("abc", "zz", "y", 1, &f);
    CHECK(!strcmp(r, "abc") && f == (size_t)-1);
    free(r);
}
/* tx_cmd_digest: short output whole; long output: status lines and failure lines verbatim, the tail when a failure
   has no error line */
static void t_cmd_digest(void)
{
    SB o = {0}, log = {0};
    int c = tx_cmd_digest(&o, "exit code: 0\nTotal: 38.00\n", 4000);
    CHECK(c == 0 && !strcmp(o.p, "exit code: 0\n  Total: 38.00\n")); /* a wrong result with exit 0 is shown */
    free(o.p);
    memset(&o, 0, sizeof o);
    c = tx_cmd_digest(&o, "[killed: timeout after 60 s]\nexit code: 1\nstep 1\n\nstep 2\n", 4000);
    CHECK(c == 1 && !strcmp(o.p, "[killed: timeout after 60 s]\nexit code: 1\n  step 1\n  step 2\n"));
    free(o.p);
    memset(&o, 0, sizeof o);
    /* long pytest output: failure lines only, a repeated one once */
    sb_puts(&log, "exit code: 1\n");
    for (int i = 0; i < 30; i++)
        sb_printf(&log, "test_a.py::test_%d PASSED\n", i);
    sb_puts(&log, "test_a.py::test_x FAILED\nE   AssertionError: 2 != 3\nE   AssertionError: 2 != 3\n1 failed, 30 passed\n");
    c = tx_cmd_digest(&o, log.p, 4000);
    CHECK(c == 1 && !strncmp(o.p, "exit code: 1\n", 13));
    CHECK(strstr(o.p, "  test_a.py::test_x FAILED\n") && strstr(o.p, "  E   AssertionError: 2 != 3\n"));
    CHECK(strstr(strstr(o.p, "AssertionError") + 1, "AssertionError") == NULL);
    CHECK(strstr(o.p, "  1 failed, 30 passed\n") && !strstr(o.p, "PASSED"));
    free(o.p), free(log.p);
    memset(&o, 0, sizeof o);
    memset(&log, 0, sizeof log);
    /* long output, a pass: nothing but the code */
    sb_puts(&log, "exit code: 0\n");
    for (int i = 0; i < 30; i++)
        sb_printf(&log, "compiling unit %d ok\n", i);
    sb_puts(&log, "Build succeeded.\n    0 Error(s)\n");
    c = tx_cmd_digest(&o, log.p, 4000);
    CHECK(c == 0 && !strcmp(o.p, "exit code: 0\n"));
    free(o.p), free(log.p);
    memset(&o, 0, sizeof o);
    memset(&log, 0, sizeof log);
    /* long output, failed without an error line: the last lines */
    sb_puts(&log, "exit code: 3\n");
    for (int i = 0; i < 30; i++)
        sb_printf(&log, "step %d\n", i);
    c = tx_cmd_digest(&o, log.p, 4000);
    CHECK(c == 3 && strstr(o.p, "  step 24\n") && strstr(o.p, "  step 29\n") && !strstr(o.p, "step 23\n"));
    free(o.p), free(log.p);
    memset(&o, 0, sizeof o);
    memset(&log, 0, sizeof log);
    /* many errors: at most TX_DIG_LINES, then a count */
    sb_puts(&log, "exit code: 2\n");
    for (int i = 0; i < 40; i++)
        sb_printf(&log, "src/a.c(%d): error C2065: 'x%d': undeclared identifier\n", i + 1, i);
    c = tx_cmd_digest(&o, log.p, 4000);
    CHECK(c == 2 && strstr(o.p, "(+28 more failure lines)\n") && strstr(o.p, "a.c(12):") && !strstr(o.p, "a.c(13):"));
    free(o.p), free(log.p);
    memset(&o, 0, sizeof o);
    CHECK(tx_cmd_digest(&o, "no status here\nbut short\n", 4000) == -1 && o.n == 0); /* not a command result */
    free(o.p);
}
/* tx_cmd_brief (stub of an old run_command result): status, then up to 3 failure lines of 120 bytes; nothing more on
   a pass; bounded by TX_BRIEF_MAX */
static void t_cmd_brief(void)
{
    SB o = {0}, log = {0};
    CHECK(tx_cmd_brief(&o, "exit code: 0\nTotal: 37.50\n") == 0 && !strcmp(o.p, "exit code: 0\n")); /* a pass: the code */
    free(o.p);
    memset(&o, 0, sizeof o);
    sb_puts(&log, "exit code: 1\n");
    for (int i = 0; i < 20; i++)
        sb_printf(&log, "line %d ok\n", i);
    for (int i = 0; i < 6; i++)
        sb_printf(&log, "src/a.c(%d): error C2065: an identifier that is not declared anywhere in this translation unit "
                        "and also a very long tail of text to go past the cut %d\n", i + 1, i);
    CHECK(tx_cmd_brief(&o, log.p) == 1);
    CHECK(!strncmp(o.p, "exit code: 1\n  src/a.c(1): error", 32) && strstr(o.p, "a.c(3):") && !strstr(o.p, "a.c(4):"));
    CHECK(strstr(o.p, "(+3 more failure lines)\n") && o.n <= TX_BRIEF_MAX);
    for (const char *q = o.p; *q; q = strchr(q, '\n') + 1) /* every line within 2 + 120 bytes */
        CHECK(strcspn(q, "\n") <= 122);
    free(o.p), free(log.p);
    memset(&o, 0, sizeof o);
    memset(&log, 0, sizeof log);
    sb_puts(&log, "exit code: 3\n");
    for (int i = 0; i < 30; i++)
        sb_printf(&log, "step %d\n", i);
    CHECK(tx_cmd_brief(&o, log.p) == 3 && !strcmp(o.p, "exit code: 3\n  step 28\n  step 29\n")); /* no error line: the last 2 */
    free(o.p), free(log.p);
    memset(&o, 0, sizeof o);
    memset(&log, 0, sizeof log);
    sb_puts(&log, "[killed: ");
    for (int i = 0; i < 40; i++)
        sb_puts(&log, "reason ");
    sb_puts(&log, "]\nexit code: 1\nout\n");
    CHECK(tx_cmd_brief(&o, log.p) == 1 && o.n <= 102 && o.p[o.n - 1] == '\n'); /* a long status: cut, bounded */
    free(o.p), free(log.p);
    memset(&o, 0, sizeof o);
    CHECK(tx_cmd_brief(&o, "Error: the user denied this tool call.") == -1 && o.n == 0);
    free(o.p);
}
/* tx_cmd_passed (the Verify command after a change): a pass made short, a failure left to the caller */
static void t_cmd_passed(void)
{
    SB o = {0}, log = {0};
    CHECK(tx_cmd_passed(&o, "exit code: 0\nRan 3 tests\nOK\n") == 1 && !strcmp(o.p, "exit code: 0\nRan 3 tests\nOK\n"));
    free(o.p);
    memset(&o, 0, sizeof o);
    sb_puts(&log, "exit code: 0\n");
    for (int i = 0; i < 40; i++)
        sb_printf(&log, "test_%d (t.T) ... ok\n", i);
    sb_puts(&log, "\n----------------------------------------------------------------------\nRan 40 tests in 0.1s\n\nOK\n");
    CHECK(tx_cmd_passed(&o, log.p) == 1);
    CHECK(!strcmp(o.p, "exit code: 0\n  (the check passed; 45 lines of output, the last ones:)\n"
                       "  test_38 (t.T) ... ok\n  test_39 (t.T) ... ok\n  ----------------------------------------------------------------------\n"
                       "  Ran 40 tests in 0.1s\n  OK\n"));
    free(o.p), free(log.p);
    memset(&o, 0, sizeof o);
    CHECK(tx_cmd_passed(&o, "exit code: 1\nFAILED\n") == 0 && o.n == 0);
    CHECK(tx_cmd_passed(&o, "[killed: timeout after 300 s]\nexit code: 0\nx\n") == 0 && o.n == 0);
    CHECK(tx_cmd_passed(&o, "Error: cmd not found") == 0 && o.n == 0);
    free(o.p);
}

int main(void)
{
    t_replace();
    t_numbered();
    t_fences();
    t_glob();
    t_clip_cmd();
    t_cmd_digest();
    t_cmd_brief();
    t_cmd_passed();
    t_has_words();
    t_compare();
    t_symbols();
    t_outline();
    t_ws_replace();
    t_fold();
    t_diff();
    t_udiff();
    t_bm25();
    printf("%d checks, %d failed\n", runs, fails);
    return fails != 0;
}
