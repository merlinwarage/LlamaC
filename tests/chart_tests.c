/* chart_tests.c - portable tests for the ```chart block: spec parsing, ticks, number labels, layout (chart_core.h).
   Build: cl /nologo /W3 /utf-8 tests\chart_tests.c */
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stddef.h>
#include <time.h>
#include <math.h>
#include <ctype.h>
#include "../src/util.h"
#include "../src/json.h"
#include "../src/chart_core.h"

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

static ChSpec C;
static char err[200];
static int parse(const char *s) { return ch_parse(s, strlen(s), &C, err, sizeof err); }

/* 7 px per character, like a small UI font; the title font 10 */
static double tw(void *ctx, const char *s, int big)
{
    (void)ctx;
    return (double)strlen(s) * (big ? 10 : 7);
}
static const ChFont F = {1.0, 16, 22, tw, NULL};

static int count(const ChOps *o, int k)
{
    int n = 0;
    for (int i = 0; i < o->n; i++)
        n += o->op[i].k == k;
    return n;
}
static int has_text(const ChOps *o, const char *t)
{
    for (int i = 0; i < o->n; i++)
        if (o->op[i].k == CO_TEXT && !strcmp(o->op[i].t, t))
            return 1;
    return 0;
}
/* every op inside the picture (text by its anchor and measured width) */
static int inside(const ChOps *o)
{
    for (int i = 0; i < o->n; i++)
    {
        const ChOp *p = &o->op[i];
        double x0 = p->x, x1 = p->x, y0 = p->y, y1 = p->y;
        if (p->k == CO_PATH)
            x0 = x1 = p->pts[0], y0 = y1 = p->pts[1];
        if (p->k == CO_RECT)
            x1 = p->x + p->w, y1 = p->y + p->h;
        else if (p->k == CO_LINE)
            x1 = p->x2, y1 = p->y2;
        else if (p->k == CO_DOT || p->k == CO_WEDGE)
            x0 -= p->w, x1 += p->w, y0 -= p->w, y1 += p->w;
        else if (p->k == CO_PATH)
            for (int j = 0; j < p->np; j++)
            {
                double x = p->pts[2 * j], y = p->pts[2 * j + 1];
                x0 = x < x0 ? x : x0, x1 = x > x1 ? x : x1, y0 = y < y0 ? y : y0, y1 = y > y1 ? y : y1;
            }
        else if (p->k == CO_TEXT)
        {
            double w = tw(NULL, p->t, p->flag & CF_BIG), h = p->flag & CF_BIG ? 22 : 16;
            int al = p->flag & 3;
            x0 = al == 0 ? p->x : al == 1 ? p->x - w / 2
                                          : p->x - w;
            x1 = x0 + w;
            y1 = p->y + h;
        }
        if (x0 < -3 || y0 < -3 || x1 > o->W + 3 || y1 > o->H + 3 || (p->k == CO_RECT && (p->w < 0 || p->h < 0)))
        {
            printf("  outside: op %d kind %d (%.1f,%.1f)-(%.1f,%.1f) in %.0fx%.0f %s\n", i, p->k, x0, y0, x1, y1, o->W, o->H,
                   p->t ? p->t : "");
            return 0;
        }
    }
    return 1;
}

int main(void)
{
    ChOps o;
    double t0, st;
    int nt;
    char b[64];

    /* the documented shape */
    CHECK(parse("{\"type\":\"bar\",\"title\":\"Sales\",\"labels\":[\"Q1\",\"Q2\",\"Q3\"],"
                "\"series\":[{\"name\":\"North\",\"values\":[3,5,2]},{\"name\":\"South\",\"values\":[4,1,6.5]}],\"y_label\":\"units\"}"));
    CHECK(C.type == CH_BAR && C.ns == 2 && C.ncat == 3 && !C.stacked);
    CHECK(!strcmp(C.title, "Sales") && !strcmp(C.ylabel, "units") && !strcmp(C.s[1].name, "South"));
    CHECK(C.s[1].y[2] == 6.5 && !strcmp(C.cat[2], "Q3"));
    ch_layout(&C, 600, &F, &o);
    CHECK(count(&o, CO_RECT) == 6 && count(&o, CO_DOT) == 2); /* 6 bars, 2 legend dots */
    CHECK(has_text(&o, "Sales") && has_text(&o, "North") && has_text(&o, "6.5") && has_text(&o, "Q2"));
    CHECK(o.H > 150 && inside(&o));
    ch_ops_free(&o);
    ch_free(&C);

    /* Chart.js shape, numeric strings, a null gap in a line */
    CHECK(parse("{\"type\":\"line\",\"data\":{\"labels\":[\"a\",\"b\",\"c\",\"d\"],\"datasets\":[{\"label\":\"x\",\"data\":[\"1.5\",null,3,4]}]},"
                "\"options\":{\"plugins\":{\"title\":{\"text\":\"T\"}}}}"));
    CHECK(C.type == CH_LINE && C.ns == 1 && !strcmp(C.title, "T") && !strcmp(C.s[0].name, "x"));
    CHECK(C.s[0].y[0] == 1.5 && isnan(C.s[0].y[1]));
    ch_layout(&C, 500, &F, &o);
    CHECK(count(&o, CO_PATH) == 2 && count(&o, CO_DOT) == 3); /* c-d: wash + line; a alone keeps its dot */
    CHECK(!has_text(&o, "x"));                                /* one series: no legend */
    CHECK(has_text(&o, "4"));                                 /* the value at the end of the line */
    CHECK(inside(&o));
    ch_ops_free(&o);
    ch_free(&C);

    /* top-level values, no labels -> 1..n; no type -> bar */
    CHECK(parse("{\"values\":[1,2,3]}"));
    CHECK(C.type == CH_BAR && C.ncat == 3 && !strcmp(C.cat[0], "1"));
    ch_free(&C);

    /* stacked, negatives */
    CHECK(parse("{\"type\":\"bar\",\"stacked\":true,\"labels\":[\"a\",\"b\"],\"series\":[{\"name\":\"p\",\"values\":[2,-1]},{\"name\":\"q\",\"values\":[3,-2]}]}"));
    CHECK(C.stacked);
    ch_layout(&C, 400, &F, &o);
    CHECK(inside(&o));
    {
        int round = 0, square = 0;
        for (int i = 0; i < o.n; i++)
            if (o.op[i].k == CO_RECT && o.op[i].role >= CR_S0 && o.op[i].flag != 3)
                o.op[i].flag ? round++ : square++;
        CHECK(round == 2 && square == 2); /* only the outer segment of each stack has the rounded end */
    }
    ch_ops_free(&o);
    ch_free(&C);

    /* pie: more than 8 slices fold into Other */
    CHECK(parse("{\"type\":\"pie\",\"labels\":[\"a\",\"b\",\"c\",\"d\",\"e\",\"f\",\"g\",\"h\",\"i\",\"j\"],\"values\":[10,9,8,7,6,5,4,3,2,1]}"));
    ch_layout(&C, 600, &F, &o);
    CHECK(count(&o, CO_WEDGE) == 8 && inside(&o));
    CHECK(has_text(&o, "Other") && has_text(&o, "6") && has_text(&o, "11%"));
    CHECK(has_text(&o, "a") && has_text(&o, "10") && has_text(&o, "18%"));
    CHECK(has_text(&o, "55") && has_text(&o, "Total"));
    ch_ops_free(&o);
    ch_layout(&C, 280, &F, &o); /* narrow: the legend goes below the ring */
    CHECK(inside(&o));
    ch_ops_free(&o);
    ch_free(&C);
    CHECK(parse("{\"type\":\"donut\",\"labels\":[\"all\"],\"values\":[5]}"));
    ch_layout(&C, 300, &F, &o);
    CHECK(count(&o, CO_WEDGE) == 0 && count(&o, CO_DOT) == 3 && inside(&o)); /* a full ring, the hole, the legend dot */
    ch_ops_free(&o);
    ch_free(&C);

    /* slices as objects, numeric strings */
    CHECK(parse("{\"type\":\"pie\",\"title\":\"Share\",\"data\":[{\"label\":\"A\",\"value\":30},{\"name\":\"B\",\"value\":\"70\"}]}"));
    CHECK(C.type == CH_PIE && C.ncat == 2 && !strcmp(C.cat[1], "B") && C.s[0].y[1] == 70);
    ch_layout(&C, 600, &F, &o);
    CHECK(has_text(&o, "70") && has_text(&o, "70%") && has_text(&o, "100") && inside(&o));
    ch_ops_free(&o);
    ch_free(&C);
    CHECK(parse("{\"type\":\"pie\",\"unit\":\"%\",\"labels\":[\"A\",\"B\"],\"values\":[30,70]}"));
    ch_layout(&C, 600, &F, &o);
    CHECK(has_text(&o, "70%") && !has_text(&o, "100%") && !has_text(&o, "Total") && inside(&o)); /* no duplicate value, no total */
    {
        int n70 = 0;
        for (int i = 0; i < o.n; i++)
            n70 += o.op[i].k == CO_TEXT && !strcmp(o.op[i].t, "70%");
        CHECK(n70 == 1);
    }
    ch_ops_free(&o);
    ch_free(&C);

    /* unit, subtitle, long unit = axis title */
    CHECK(parse("{\"type\":\"bar\",\"subtitle\":\"by month\",\"unit\":\"%\",\"labels\":[\"a\",\"b\"],\"values\":[12.5,40]}"));
    ch_layout(&C, 500, &F, &o);
    CHECK(has_text(&o, "12.5%") && has_text(&o, "by month") && has_text(&o, "40%") && inside(&o));
    ch_ops_free(&o);
    ch_free(&C);
    CHECK(parse("{\"type\":\"line\",\"unit\":\"EUR\",\"labels\":[\"a\",\"b\"],\"values\":[1,2]}"));
    ch_layout(&C, 500, &F, &o);
    CHECK(has_text(&o, "2 EUR") && inside(&o));
    ch_ops_free(&o);
    ch_free(&C);
    CHECK(parse("{\"type\":\"line\",\"unit\":\"thousand EUR\",\"values\":[1,2]}"));
    CHECK(!C.unit && !strcmp(C.ylabel, "thousand EUR"));
    ch_free(&C);
    CHECK(parse("{\"name\":\"solo\",\"type\":\"line\",\"values\":[1,2]}"));
    CHECK(!strcmp(C.s[0].name, "solo"));
    ch_free(&C);

    /* errors say why */
    CHECK(!parse("not json") && strstr(err, "JSON"));
    CHECK(!parse("{\"type\":\"radar\",\"values\":[1]}") && strstr(err, "radar"));
    CHECK(!parse("{\"labels\":[\"a\",\"b\"],\"values\":[1,2,3]}") && strstr(err, "2 labels but 3 values"));
    CHECK(!parse("{\"series\":[{\"values\":[1,2]},{\"values\":[1]}]}") && strstr(err, "series 2 has 1"));
    CHECK(!parse("{\"values\":[1,\"x\"]}") && strstr(err, "value 2"));
    CHECK(!parse("{\"type\":\"pie\",\"values\":[1,-2]}") && strstr(err, "negative"));
    CHECK(!parse("{\"type\":\"pie\",\"values\":[0,0]}") && strstr(err, "0"));
    CHECK(!parse("{\"type\":\"pie\",\"series\":[{\"values\":[1]},{\"values\":[2]}]}") && strstr(err, "one series"));
    CHECK(!parse("{\"series\":[{\"values\":[1]},{\"values\":[1]},{\"values\":[1]},{\"values\":[1]},{\"values\":[1]},"
                 "{\"values\":[1]},{\"values\":[1]},{\"values\":[1]},{\"values\":[1]}]}") &&
          strstr(err, "more than 8"));
    CHECK(!parse("{\"type\":\"bar\"}") && strstr(err, "values"));
    CHECK(!parse("{\"values\":[]}") && strstr(err, "no values"));
    CHECK(!parse("{\"values\":[1]} trailing"));

    /* ticks: 1-2-5 steps covering the range */
    ch_ticks(0, 97, 6, &t0, &st, &nt);
    CHECK(t0 == 0 && st == 20 && nt == 6);
    ch_ticks(-3.2, 7.9, 6, &t0, &st, &nt);
    CHECK(t0 <= -3.2 && t0 + st * (nt - 1) >= 7.9 && nt >= 3 && nt <= 6);
    ch_ticks(5, 5, 5, &t0, &st, &nt); /* one value */
    CHECK(t0 <= 5 && t0 + st * (nt - 1) >= 5 && nt >= 2);
    ch_ticks(0.001, 0.0042, 5, &t0, &st, &nt);
    CHECK(st == 0.001 && nt >= 4);

    /* labels */
    ch_fmt(2000, 1000, 0, b, sizeof b);
    CHECK(!strcmp(b, "2,000"));
    ch_fmt(-12345678, 1000, 0, b, sizeof b);
    CHECK(!strcmp(b, "-12,345,678"));
    ch_fmt(25000, 5000, 1, b, sizeof b);
    CHECK(!strcmp(b, "25K"));
    ch_fmt(2500000, 500000, 2, b, sizeof b);
    CHECK(!strcmp(b, "2.5M"));
    ch_fmt(0.25, 0.05, 0, b, sizeof b);
    CHECK(!strcmp(b, "0.25"));
    ch_fmt(1e-17, 0.2, 0, b, sizeof b);
    CHECK(!strcmp(b, "0.0"));
    ch_fmt_val(6.5, b, sizeof b);
    CHECK(!strcmp(b, "6.5"));
    ch_fmt_val(3.0, b, sizeof b);
    CHECK(!strcmp(b, "3"));
    ch_fmt_val(-0.001, b, sizeof b);
    CHECK(!strcmp(b, "0"));
    ch_fmt_val(1234567, b, sizeof b);
    CHECK(!strcmp(b, "1.2M"));
    ch_fmt_val(20000, b, sizeof b);
    CHECK(!strcmp(b, "20K"));
    CHECK(ch_compact(9999) == 0 && ch_compact(10000) == 1 && ch_compact(-2e7) == 2);

    /* many categories: labels thinned, no value labels, no dots past 40 points, still inside */
    {
        SB s = {0};
        sb_puts(&s, "{\"type\":\"line\",\"labels\":[");
        for (int i = 0; i < 60; i++)
            sb_printf(&s, "%s\"2026-%02d\"", i ? "," : "", i % 12 + 1);
        sb_puts(&s, "],\"values\":[");
        for (int i = 0; i < 60; i++)
            sb_printf(&s, "%s%d", i ? "," : "", (i * 37) % 100);
        sb_puts(&s, "]}");
        CHECK(parse(sbs(&s)));
        ch_layout(&C, 600, &F, &o);
        CHECK(count(&o, CO_DOT) == 1 && inside(&o)); /* past 24 points only the end dot */
        {
            int labels = 0;
            for (int i = 0; i < o.n; i++)
                labels += o.op[i].k == CO_TEXT && !strncmp(o.op[i].t, "2026-", 5);
            CHECK(labels > 3 && labels < 20);
        }
        ch_ops_free(&o);
        ch_free(&C);
        free(s.p);
    }
    /* a narrow column still fits */
    CHECK(parse("{\"type\":\"bar\",\"title\":\"Narrow\",\"labels\":[\"alpha\",\"beta\"],\"series\":[{\"name\":\"one\",\"values\":[100000,250000]},{\"name\":\"two\",\"values\":[1,2]}]}"));
    ch_layout(&C, 260, &F, &o);
    CHECK(inside(&o));
    ch_ops_free(&o);
    ch_free(&C);

    printf("%d checks, %d failed\n", runs, fails);
    return fails != 0;
}
