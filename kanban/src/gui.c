/* gui.c - the board window: owner-drawn sidebar, header, columns and cards on an anti-aliased back buffer.

   Motion: every card has an animated position that eases toward its layout position, so moves, reorders, drops and
   changes made by MCP clients slide into place; hover highlights fade; column and board scrolling glide. One timer
   runs only while something is moving. The board file is watched, so changes from other processes show at once. */
#include "util.h"
#include "gui.h"
#include "gfx.h"
#include "store.h"
#include <windowsx.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <math.h>

/* ---------- metrics (in 96-dpi units, scaled by S()) ---------- */

#define SIDE_W 236
#define HDR_H 92
#define PAD 20
#define GAP 14
#define COL_MIN 260
#define COL_MAX 360
#define COL_HDR 50
#define CARD_INSET 10
#define CARD_GAP 8
#define ROW_H 38
#define LIST_TOP 92

enum { T_ANIM = 1, T_SYNC, T_POLL, T_FADE };
enum { M_EDIT = 100, M_DELETE, M_COL0 = 110, M_PRIO0 = 120, M_PROJ0 = 1000, M_PEDIT = 200, M_PDELETE };

/* ---------- theme ---------- */

typedef struct Theme {
    int dark;
    COLORREF bg, side, col, card, card_hi, border, fg, dim, faint, accent, accent_fg, danger, prio[4], colc[MAX_COLS];
    float shadow;
} Theme;
static Theme T;

static void theme_load(void)
{
    DWORD light = 0, n = sizeof light;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme",
                 RRF_RT_REG_DWORD, NULL, &light, &n);
    T.dark = !light;
    if (T.dark) { /* LlamaC's dark palette */
        T.bg = RGB(15, 15, 18);
        T.side = RGB(20, 20, 24);
        T.col = RGB(24, 24, 28);
        T.card = RGB(36, 36, 42);
        T.card_hi = RGB(46, 46, 54);
        T.border = RGB(50, 50, 60);
        T.fg = RGB(236, 236, 240);
        T.dim = RGB(150, 150, 165);
        T.faint = RGB(100, 100, 116);
        T.accent = RGB(99, 102, 241);
        T.danger = RGB(248, 113, 113);
        T.prio[1] = RGB(52, 211, 153);
        T.prio[2] = RGB(251, 191, 36);
        T.prio[3] = RGB(248, 113, 113);
        T.colc[0] = RGB(148, 163, 184);
        T.colc[1] = RGB(129, 140, 248);
        T.colc[2] = RGB(248, 113, 113);
        T.colc[3] = RGB(52, 211, 153);
        T.shadow = .55f;
    } else {
        T.bg = RGB(255, 255, 255);
        T.side = RGB(246, 246, 249);
        T.col = RGB(241, 242, 246);
        T.card = RGB(255, 255, 255);
        T.card_hi = RGB(250, 250, 255);
        T.border = RGB(220, 222, 230);
        T.fg = RGB(24, 24, 32);
        T.dim = RGB(110, 112, 128);
        T.faint = RGB(160, 162, 176);
        T.accent = RGB(79, 70, 229);
        T.danger = RGB(220, 38, 38);
        T.prio[1] = RGB(5, 150, 105);
        T.prio[2] = RGB(217, 119, 6);
        T.prio[3] = RGB(220, 38, 38);
        T.colc[0] = RGB(100, 116, 139);
        T.colc[1] = RGB(99, 102, 241);
        T.colc[2] = RGB(220, 38, 38);
        T.colc[3] = RGB(5, 150, 105);
        T.shadow = .13f;
    }
    T.prio[0] = T.faint;
    T.accent_fg = RGB(255, 255, 255);
}

/* ---------- window state ---------- */

static HWND g_hMain;
static HINSTANCE g_inst;
static Surf g_surf;
static HDC g_mdc; /* measuring */
static int g_dpi = 96;
static HFONT fApp, fTitle, fHead, fCardT, fBody, fSmall, fTiny;
static HICON g_icon_big, g_icon_sm;
static HANDLE g_watch = INVALID_HANDLE_VALUE;
static unsigned g_seen_gen;
static int g_nproj_seen; /* projects at the last layout (read under the lock there): the sidebar scroll range */

static int S(float v) { return (int)floorf(v * g_dpi / 96.f + .5f); }
static float SF(float v) { return v * g_dpi / 96.f; }

static HFONT mkfont(float size, int weight)
{
    return CreateFontW(-S(size), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
}

static void fonts_make(void)
{
    HFONT *all[] = { &fApp, &fTitle, &fHead, &fCardT, &fBody, &fSmall, &fTiny };
    int i;
    /* a font selected into a DC cannot be deleted (DeleteObject fails, the font leaks): select a stock one first */
    if (g_mdc) SelectObject(g_mdc, GetStockObject(DEFAULT_GUI_FONT));
    if (g_surf.dc) SelectObject(g_surf.dc, GetStockObject(DEFAULT_GUI_FONT));
    for (i = 0; i < 7; i++)
        if (*all[i]) DeleteObject(*all[i]);
    fApp = mkfont(17, FW_BOLD);
    fTitle = mkfont(22, FW_BOLD);
    fHead = mkfont(14, FW_SEMIBOLD);
    fCardT = mkfont(14, FW_SEMIBOLD);
    fBody = mkfont(14, FW_NORMAL);
    fSmall = mkfont(12.5f, FW_NORMAL);
    fTiny = mkfont(11.5f, FW_SEMIBOLD);
}

static void icons_make(void)
{ /* the new icons go on the window and its class before the old ones are destroyed */
    HICON ob = g_icon_big, os = g_icon_sm;
    g_icon_big = make_app_icon(S(32), T.accent);
    g_icon_sm = make_app_icon(S(16), T.accent);
    if (g_hMain) {
        SendMessageW(g_hMain, WM_SETICON, ICON_BIG, (LPARAM)g_icon_big);
        SendMessageW(g_hMain, WM_SETICON, ICON_SMALL, (LPARAM)g_icon_sm);
        SetClassLongPtrW(g_hMain, GCLP_HICON, (LONG_PTR)g_icon_big);
        SetClassLongPtrW(g_hMain, GCLP_HICONSM, (LONG_PTR)g_icon_sm);
    }
    if (ob) DestroyIcon(ob);
    if (os) DestroyIcon(os);
}

static void apply_frame(HWND h)
{
    BOOL dark = T.dark;
    int corner = 2; /* round */
    COLORREF cap = T.side, tx = T.fg, bd = T.border;
    if (FAILED(DwmSetWindowAttribute(h, 20, &dark, sizeof dark))) DwmSetWindowAttribute(h, 19, &dark, sizeof dark);
    DwmSetWindowAttribute(h, 33, &corner, sizeof corner);
    DwmSetWindowAttribute(h, 34, &bd, sizeof bd);
    DwmSetWindowAttribute(h, 35, &cap, sizeof cap);
    DwmSetWindowAttribute(h, 36, &tx, sizeof tx);
    SendMessageW(h, WM_SETICON, ICON_BIG, (LPARAM)g_icon_big);
    SendMessageW(h, WM_SETICON, ICON_SMALL, (LPARAM)g_icon_sm);
}

/* Dark popup menus: uxtheme's unnamed SetPreferredAppMode / FlushMenuThemes (Windows 10 1903+); ignored elsewhere. */
static void menus_theme(void)
{
    typedef int(WINAPI * SetMode)(int);
    typedef void(WINAPI * Flush)(void);
    HMODULE ux = GetModuleHandleW(L"uxtheme.dll");
    SetMode set = ux ? (SetMode)(void *)GetProcAddress(ux, MAKEINTRESOURCEA(135)) : NULL;
    Flush flush = ux ? (Flush)(void *)GetProcAddress(ux, MAKEINTRESOURCEA(136)) : NULL;
    OSVERSIONINFOW v;
    typedef LONG(WINAPI * RtlVer)(OSVERSIONINFOW *);
    RtlVer rv = (RtlVer)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
    memset(&v, 0, sizeof v);
    v.dwOSVersionInfoSize = sizeof v;
    if (!rv || rv(&v) != 0 || v.dwBuildNumber < 18362) return;
    if (set) set(T.dark ? 2 : 3); /* ForceDark / ForceLight */
    if (flush) flush();
}

/* ---------- text ---------- */

static int text_w(HFONT f, const wchar_t *s, int n)
{
    SIZE z;
    SelectObject(g_mdc, f);
    GetTextExtentPoint32W(g_mdc, s, n < 0 ? (int)wcslen(s) : n, &z);
    return z.cx;
}

static int line_h(HFONT f)
{
    TEXTMETRICW tm;
    SelectObject(g_mdc, f);
    GetTextMetricsW(g_mdc, &tm);
    return tm.tmHeight;
}

static void text(HFONT f, const wchar_t *s, int x, int y, int w, int h, COLORREF c, UINT fmt)
{
    RECT r = { x, y, x + w, y + h };
    SelectObject(g_surf.dc, f);
    SetTextColor(g_surf.dc, c);
    DrawTextW(g_surf.dc, s, -1, &r, fmt | DT_NOPREFIX | DT_SINGLELINE);
}

static void text8(HFONT f, const char *s, int x, int y, int w, int h, COLORREF c, UINT fmt)
{
    wchar_t *ws = u8to16(s);
    text(f, ws, x, y, w, h, c, fmt);
    free(ws);
}

/* Word-wraps s into at most maxl lines of width w; the last line gets an ellipsis if text is left over.
   Draws at (x, y) when draw is set. Returns the block height. */
static int wrap(HFONT f, const char *s8, int x, int y, int w, int maxl, COLORREF c, int draw)
{
    wchar_t *s = u8to16(s8), *p = s;
    int lh = line_h(f), n = 0;
    HDC dc = draw ? g_surf.dc : g_mdc;
    SelectObject(dc, f);
    SelectObject(g_mdc, f);
    if (draw) SetTextColor(dc, c);
    while (*p && n < maxl) {
        int len = 0, fit = 0, take, end;
        SIZE z;
        while (p[len] && p[len] != L'\n') len++;
        GetTextExtentExPointW(g_mdc, p, len, w, &fit, NULL, &z);
        if (fit >= len) take = len;
        else {
            take = fit;
            while (take > 0 && p[take] != L' ') take--;
            if (take == 0) take = fit > 0 ? fit : 1;
        }
        end = take;
        if (n == maxl - 1 && (take < len || p[len])) { /* last allowed line: the rest, ellipsized */
            wchar_t buf[512];
            int k = 0, j;
            for (j = 0; p[j] && k < 500; j++) buf[k++] = p[j] == L'\n' ? L' ' : p[j];
            buf[k] = 0;
            if (take == len && p[len]) { buf[len < 500 ? len : 500] = 0; wcscat(buf, L" \x2026"); }
            if (draw) {
                RECT r = { x, y + n * lh, x + w, y + (n + 1) * lh };
                DrawTextW(dc, buf, -1, &r, DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
            }
            n++;
            break;
        }
        if (draw) {
            RECT r = { x, y + n * lh, x + w, y + (n + 1) * lh };
            DrawTextW(dc, p, end, &r, DT_SINGLELINE | DT_NOPREFIX);
        }
        n++;
        p += take;
        while (*p == L' ') p++;
        if (take == len && *p == L'\n') p++;
    }
    free(s);
    return n * lh;
}

static const char *short_date(const char *ts, char *out) /* "2026-12-18 ..." -> "Dec 18" */
{
    static const char *const mon[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    int y, m, d;
    out[0] = 0;
    if (sscanf(ts, "%d-%d-%d", &y, &m, &d) == 3 && m >= 1 && m <= 12) sprintf(out, "%s %d", mon[m - 1], d);
    return out;
}

/* ---------- layout and animation ---------- */

typedef struct Card {
    int idx, id, col;
    float x, y, w, h; /* target, in board content coordinates (x from the board's left, y from the column body top) */
    float ny;         /* y without the drag gap: drop slots are measured on it, so the gap cannot make them flicker */
    float ax, ay, hv; /* animated position, hover 0..1 */
} Card;

static Card *g_cards;
static int g_ncards, g_cards_cap;
static float *g_hcache;
static int g_hcache_n;
static unsigned g_hcache_key;
static float g_colw, g_content_w, g_col_content[MAX_COLS], g_gap_y;
static int g_col_count[MAX_COLS];
static float g_sx, g_tx, g_sy[MAX_COLS], g_ty[MAX_COLS], g_side_s, g_side_t;
static int g_lay_valid, g_lay_proj = -1;
static LARGE_INTEGER g_last_tick;
static int g_hover_id = -1;

typedef enum { H_NONE, H_CARD, H_CARD_DEL, H_COL_ADD, H_COL, H_PROJECT, H_NEW_PROJECT, H_NEW_TASK, H_VBAR, H_HBAR, H_SIDE } HitKind;
typedef struct Hit { HitKind kind; int id, col; } Hit;
static Hit g_hot;

static struct {
    int pending, active, id, col_from, slot_from, col, slot;
    POINT down;
    float grab_x, grab_y, gx, gy, w, h;
} D;

static struct { int active, col; float grab, start; } g_bar; /* scrollbar thumb drag; col -1 = horizontal */

/* geometry of the visible board, in client pixels */
static RECT client_rc(void) { RECT r; GetClientRect(g_hMain, &r); return r; }
static float board_left(void) { return (float)S(SIDE_W) - g_sx; }
static float col_x(int c) { return SF(PAD) + c * (g_colw + SF(GAP)); }
static RECT col_rect(int c)
{
    RECT cr = client_rc(), r;
    r.left = (int)(board_left() + col_x(c));
    r.right = (int)(r.left + g_colw);
    r.top = S(HDR_H);
    r.bottom = cr.bottom - S(PAD);
    return r;
}
static RECT body_rect(int c)
{
    RECT r = col_rect(c);
    r.top += S(COL_HDR);
    r.bottom -= S(6);
    return r;
}
static float body_top(int c) { return (float)body_rect(c).top - g_sy[c]; }

static float card_height(const Task *t, float w)
{
    int iw = (int)(w - SF(28)), h = S(12);
    h += wrap(fCardT, t->title[0] ? t->title : "(untitled)", 0, 0, iw - S(18), 3, 0, 0);
    if (t->desc[0]) h += S(4) + wrap(fSmall, t->desc, 0, 0, iw, 2, 0, 0);
    if (t->col == COL_BLOCKED && t->blocked_reason[0]) h += S(6) + wrap(fSmall, t->blocked_reason, 0, 0, iw - S(12), 2, 0, 0);
    h += S(10) + S(20) + S(10);
    return (float)h;
}

static Card *card_by_id(int id)
{
    int i;
    for (i = 0; i < g_ncards; i++)
        if (g_cards[i].id == id) return &g_cards[i];
    return NULL;
}

static void anim_kick(void);

/* Recomputes target positions. Called with the store read lock held. Keeps animation state by task id. */
static void layout(void)
{
    Board *b = &g_board;
    RECT cr = client_rc();
    float avail = (float)(cr.right - S(SIDE_W)) - 2 * SF(PAD) - (MAX_COLS - 1) * SF(GAP), y[MAX_COLS], ny[MAX_COLS];
    unsigned key;
    int i, c, n = 0, proj_changed = g_lay_proj != b->active_project_id, first = !g_lay_valid, placed[MAX_COLS], gap_done;
    Card *old = g_cards;
    int nold = g_ncards;

    g_colw = avail / MAX_COLS;
    if (g_colw < SF(COL_MIN)) g_colw = SF(COL_MIN);
    if (g_colw > SF(COL_MAX)) g_colw = SF(COL_MAX);
    g_colw = floorf(g_colw);
    g_content_w = 2 * SF(PAD) + MAX_COLS * g_colw + (MAX_COLS - 1) * SF(GAP);

    key = b->gen * 2654435761u ^ (unsigned)g_colw * 40503u ^ (unsigned)g_dpi;
    if (key != g_hcache_key || g_hcache_n < b->ntasks) {
        g_hcache = (float *)xrealloc(g_hcache, sizeof(float) * (b->ntasks + 1));
        g_hcache_n = b->ntasks;
        for (i = 0; i < b->ntasks; i++) g_hcache[i] = -1;
        g_hcache_key = key;
    }

    g_cards = (Card *)xrealloc(NULL, sizeof(Card) * (b->ntasks + 1));
    g_cards_cap = b->ntasks + 1;
    for (c = 0; c < MAX_COLS; c++) { y[c] = ny[c] = SF(4); g_col_count[c] = placed[c] = 0; }
    gap_done = !D.active;
    for (i = 0; i < b->ntasks; i++) {
        const Task *t = &b->tasks[i];
        Card *k;
        int j, found = 0;
        if (t->project_id != b->active_project_id) continue;
        g_col_count[t->col]++;
        if (D.active && t->id == D.id) continue;
        c = t->col;
        if (!gap_done && c == D.col && placed[c] == D.slot) { /* the gap where the dragged card would land */
            g_gap_y = y[c];
            y[c] += D.h + SF(CARD_GAP);
            gap_done = 1;
        }
        if (g_hcache[i] < 0) g_hcache[i] = card_height(t, g_colw - 2 * SF(CARD_INSET));
        k = &g_cards[n++];
        memset(k, 0, sizeof *k);
        k->idx = i;
        k->id = t->id;
        k->col = c;
        k->x = col_x(c) + SF(CARD_INSET);
        k->y = y[c];
        k->ny = ny[c];
        k->w = g_colw - 2 * SF(CARD_INSET);
        k->h = g_hcache[i];
        y[c] += k->h + SF(CARD_GAP);
        ny[c] += k->h + SF(CARD_GAP);
        placed[c]++;
        k->ax = k->x;
        k->ay = k->y;
        if (!proj_changed)
            for (j = 0; j < nold; j++)
                if (old[j].id == k->id) {
                    k->ax = old[j].ax;
                    k->ay = old[j].ay;
                    k->hv = old[j].hv;
                    found = 1;
                    break;
                }
        if (!proj_changed && !first && !found) k->ay += SF(14); /* a new card rises into place */
    }
    if (!gap_done) {
        g_gap_y = y[D.col];
        y[D.col] += D.h + SF(CARD_GAP);
    }
    g_ncards = n;
    free(old);
    for (c = 0; c < MAX_COLS; c++) g_col_content[c] = y[c] + SF(8);
    if (proj_changed) {
        memset(g_sy, 0, sizeof g_sy);
        memset(g_ty, 0, sizeof g_ty);
    }
    g_lay_proj = b->active_project_id;
    g_nproj_seen = b->nprojects;
    g_lay_valid = 1;
    g_seen_gen = b->gen;
    anim_kick();
}

static void clamp_scroll(void)
{
    RECT cr = client_rc();
    float maxx = g_content_w - (float)(cr.right - S(SIDE_W));
    int c;
    if (maxx < 0) maxx = 0;
    if (g_tx > maxx) g_tx = maxx;
    if (g_tx < 0) g_tx = 0;
    for (c = 0; c < MAX_COLS; c++) {
        RECT br = body_rect(c);
        float maxy = g_col_content[c] - (float)(br.bottom - br.top);
        if (maxy < 0) maxy = 0;
        if (g_ty[c] > maxy) g_ty[c] = maxy;
        if (g_ty[c] < 0) g_ty[c] = 0;
    }
    {
        float maxs = (g_nproj_seen * SF(ROW_H)) - (float)(cr.bottom - S(LIST_TOP) - S(96));
        if (maxs < 0) maxs = 0;
        if (g_side_t > maxs) g_side_t = maxs;
        if (g_side_t < 0) g_side_t = 0;
    }
}

static void relayout(void)
{
    store_read_lock();
    layout();
    store_read_unlock();
    clamp_scroll();
    InvalidateRect(g_hMain, NULL, FALSE);
}

static int g_anim_on;
static void anim_kick(void)
{
    if (g_anim_on || !g_hMain) return;
    g_anim_on = 1;
    QueryPerformanceCounter(&g_last_tick);
    SetTimer(g_hMain, T_ANIM, 8, NULL);
}

static int ease(float *v, float target, float k, float eps)
{
    float d = target - *v;
    if (fabsf(d) <= eps) { *v = target; return 0; }
    *v += d * k;
    return 1;
}

/* One animation step; stops the timer when everything has arrived. */
static void drag_update(POINT p);

static void anim_tick(void)
{
    LARGE_INTEGER now, f;
    float dt, k, kh;
    int i, c, moving = 0;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&f);
    dt = (float)(now.QuadPart - g_last_tick.QuadPart) / (float)f.QuadPart;
    g_last_tick = now;
    if (dt > .1f) dt = .1f;
    k = 1 - expf(-dt / .075f);  /* cards and scrolling: ~75 ms time constant */
    kh = 1 - expf(-dt / .06f);  /* hover */

    if (D.active) { /* auto-scroll near the edges while dragging */
        POINT p;
        RECT cr = client_rc(), br = body_rect(D.col);
        float sp = SF(900) * dt;
        float ty0 = g_ty[D.col], tx0 = g_tx;
        GetCursorPos(&p);
        ScreenToClient(g_hMain, &p);
        if (p.y < br.top + S(36)) g_ty[D.col] -= sp;
        else if (p.y > br.bottom - S(36)) g_ty[D.col] += sp;
        if (p.x < S(SIDE_W) + S(36)) g_tx -= sp;
        else if (p.x > cr.right - S(36)) g_tx += sp;
        clamp_scroll();
        if (g_ty[D.col] != ty0 || g_tx != tx0) { /* scrolled (not just held at an edge it cannot pass) */
            moving = 1;
            drag_update(p); /* the cursor stands still, the column moves under it: the drop slot follows */
        }
    }
    for (i = 0; i < g_ncards; i++) {
        Card *cd = &g_cards[i];
        int hov = !D.active && cd->id == g_hover_id;
        moving |= ease(&cd->ax, cd->x, k, .25f);
        moving |= ease(&cd->ay, cd->y, k, .25f);
        moving |= ease(&cd->hv, hov ? 1.f : 0.f, kh, .01f);
    }
    for (c = 0; c < MAX_COLS; c++) moving |= ease(&g_sy[c], g_ty[c], k, .3f);
    moving |= ease(&g_sx, g_tx, k, .3f);
    moving |= ease(&g_side_s, g_side_t, k, .3f);
    InvalidateRect(g_hMain, NULL, FALSE);
    if (!moving) {
        KillTimer(g_hMain, T_ANIM);
        g_anim_on = 0;
    }
}

/* screen rect of a card from its animated position */
static void card_screen(const Card *cd, float *x0, float *y0)
{
    *x0 = board_left() + cd->ax;
    *y0 = body_top(cd->col) + cd->ay;
}

/* ---------- hit testing ---------- */

static RECT new_task_btn(void)
{
    RECT cr = client_rc(), r;
    r.right = cr.right - S(PAD);
    r.left = r.right - S(118);
    r.top = S(22);
    r.bottom = r.top + S(36);
    return r;
}
static RECT new_project_btn(void)
{
    RECT cr = client_rc(), r;
    r.left = S(12);
    r.right = S(SIDE_W) - S(12);
    r.bottom = cr.bottom - S(44);
    r.top = r.bottom - S(36);
    return r;
}
static RECT col_add_btn(int c)
{
    RECT r = col_rect(c), b;
    b.right = r.right - S(10);
    b.left = b.right - S(28);
    b.top = r.top + S(11);
    b.bottom = b.top + S(28);
    return b;
}
static RECT project_row(int i)
{
    RECT r;
    r.left = S(10);
    r.right = S(SIDE_W) - S(10);
    r.top = S(LIST_TOP) + (int)(i * SF(ROW_H) - g_side_s);
    r.bottom = r.top + S(ROW_H) - S(2);
    return r;
}
static RECT list_clip(void)
{
    RECT r = { 0, S(LIST_TOP), S(SIDE_W), new_project_btn().top - S(8) };
    return r;
}
static RECT card_del_rect(float x0, float y0, float w)
{
    RECT r;
    r.right = (int)(x0 + w) - S(8);
    r.left = r.right - S(22);
    r.top = (int)y0 + S(8);
    r.bottom = r.top + S(22);
    return r;
}

/* vertical thumb of column c (empty rect if it does not scroll) */
static RECT vthumb(int c)
{
    RECT br = body_rect(c), t = { 0, 0, 0, 0 };
    float vh = (float)(br.bottom - br.top), ch = g_col_content[c];
    if (ch <= vh + 1) return t;
    t.right = br.right - S(4);
    t.left = t.right - S(5);
    t.top = br.top + (int)(g_sy[c] / ch * vh);
    t.bottom = t.top + (int)(vh * vh / ch);
    if (t.bottom - t.top < S(24)) t.bottom = t.top + S(24);
    return t;
}
static RECT hthumb(void)
{
    RECT cr = client_rc(), t = { 0, 0, 0, 0 };
    float vw = (float)(cr.right - S(SIDE_W));
    if (g_content_w <= vw + 1) return t;
    t.bottom = cr.bottom - S(5);
    t.top = t.bottom - S(5);
    t.left = S(SIDE_W) + (int)(g_sx / g_content_w * vw);
    t.right = t.left + (int)(vw * vw / g_content_w);
    return t;
}

static Hit hit_test(POINT p)
{
    Hit h = { H_NONE, -1, -1 };
    int i, c;
    RECT r;
    if (p.x < S(SIDE_W)) {
        RECT lc = list_clip();
        r = new_project_btn();
        if (PtInRect(&r, p)) { h.kind = H_NEW_PROJECT; return h; }
        if (PtInRect(&lc, p)) {
            store_read_lock(); /* a --port client thread may change the list */
            for (i = 0; i < g_board.nprojects; i++) {
                r = project_row(i);
                if (PtInRect(&r, p)) { h.kind = H_PROJECT; h.id = g_board.projects[i].id; break; }
            }
            store_read_unlock();
            if (h.kind == H_PROJECT) return h;
        }
        h.kind = H_SIDE;
        return h;
    }
    r = new_task_btn();
    if (PtInRect(&r, p)) { h.kind = H_NEW_TASK; return h; }
    r = hthumb();
    if (r.right > r.left) {
        InflateRect(&r, 0, S(4));
        if (PtInRect(&r, p)) { h.kind = H_HBAR; return h; }
    }
    for (c = 0; c < MAX_COLS; c++) {
        RECT cr = col_rect(c), br = body_rect(c);
        if (!PtInRect(&cr, p)) continue;
        h.col = c;
        r = col_add_btn(c);
        if (PtInRect(&r, p)) { h.kind = H_COL_ADD; return h; }
        r = vthumb(c);
        if (r.right > r.left) {
            InflateRect(&r, S(3), 0);
            if (PtInRect(&r, p)) { h.kind = H_VBAR; return h; }
        }
        if (PtInRect(&br, p))
            for (i = g_ncards - 1; i >= 0; i--) {
                Card *cd = &g_cards[i];
                float x0, y0;
                if (cd->col != c) continue;
                card_screen(cd, &x0, &y0);
                if (p.x >= x0 && p.x < x0 + cd->w && p.y >= y0 && p.y < y0 + cd->h) {
                    RECT d = card_del_rect(x0, y0, cd->w);
                    h.kind = PtInRect(&d, p) ? H_CARD_DEL : H_CARD;
                    h.id = cd->id;
                    return h;
                }
            }
        h.kind = H_COL;
        return h;
    }
    return h;
}

/* ---------- painting ---------- */

static void draw_x(float cx, float cy, float r, float w, COLORREF c, float a)
{
    line_aa(&g_surf, cx - r, cy - r, cx + r, cy + r, w, c, a);
    line_aa(&g_surf, cx - r, cy + r, cx + r, cy - r, w, c, a);
}
static void draw_plus(float cx, float cy, float r, float w, COLORREF c, float a)
{
    line_aa(&g_surf, cx - r, cy, cx + r, cy, w, c, a);
    line_aa(&g_surf, cx, cy - r, cx, cy + r, w, c, a);
}

static void button(RECT r, const wchar_t *label, int primary, int hot)
{
    COLORREF fill = primary ? (hot ? shade(T.accent, 18) : T.accent) : (hot ? mix(T.side, T.card_hi, .9f) : mix(T.side, T.card, .55f));
    COLORREF ink = primary ? T.accent_fg : (hot ? T.fg : T.dim);
    float cy = (r.top + r.bottom) * .5f;
    int tw = text_w(fHead, label, -1), total = tw + S(18), x = (r.left + r.right - total) / 2;
    if (primary && T.dark) shadow(&g_surf, (float)r.left, (float)r.top, (float)r.right, (float)r.bottom, SF(9), SF(10), SF(3), .35f);
    box(&g_surf, (float)r.left, (float)r.top, (float)r.right, (float)r.bottom, SF(9), fill, primary ? fill : mix(fill, T.border, .6f));
    draw_plus(x + SF(5), cy, SF(5), SF(1.7f), ink, 1);
    text(fHead, label, x + S(18), r.top, tw + S(4), r.bottom - r.top, ink, DT_LEFT | DT_VCENTER);
}

static void draw_card(const Task *t, float x0, float y0, float w, float h, float hv, int ghost, int del_hot)
{
    float x1 = x0 + w, y1 = y0 + h, r = SF(9);
    COLORREF fill = mix(T.card, T.card_hi, hv), bd = mix(T.border, mix(T.border, T.accent, .6f), ghost ? 1.f : hv);
    int ix = (int)x0 + S(14), iw = (int)w - S(28), y = (int)y0 + S(12);
    char date[16];
    const char *when;
    wchar_t idbuf[16];

    shadow(&g_surf, x0, y0, x1, y1, r, ghost ? SF(22) : SF(5) + SF(5) * hv, ghost ? SF(10) : SF(1.5f) + SF(2) * hv, T.shadow * (ghost ? 1.5f : 1.f));
    box(&g_surf, x0, y0, x1, y1, r, fill, bd);
    if (t->prio) fill_rrect(&g_surf, x0 + SF(5), y0 + SF(12), x0 + SF(8), y1 - SF(12), SF(1.5f), T.prio[t->prio], .95f);

    y += wrap(fCardT, t->title[0] ? t->title : "(untitled)", ix, y, iw - S(18), 3, t->col == COL_DONE ? T.dim : T.fg, 1);
    if (t->desc[0]) {
        y += S(4);
        y += wrap(fSmall, t->desc, ix, y, iw, 2, T.dim, 1);
    }
    if (t->col == COL_BLOCKED && t->blocked_reason[0]) {
        y += S(6);
        circle(&g_surf, ix + SF(4), y + SF(8), SF(3), T.danger, 1);
        y += wrap(fSmall, t->blocked_reason, ix + S(12), y, iw - S(12), 2, T.danger, 1);
    }

    /* footer: priority chip, date, id */
    {
        int fy = (int)y1 - S(10) - S(20), fx = ix;
        if (t->prio) {
            const wchar_t *lbl = t->prio == 3 ? L"High" : t->prio == 2 ? L"Medium" : L"Low";
            int tw = text_w(fTiny, lbl, -1), cw = tw + S(22);
            COLORREF pc = T.prio[t->prio];
            fill_rrect(&g_surf, (float)fx, (float)fy, (float)(fx + cw), (float)(fy + S(20)), SF(10), mix(fill, pc, T.dark ? .16f : .11f), 1);
            circle(&g_surf, fx + SF(9), fy + SF(10), SF(3), pc, 1);
            text(fTiny, lbl, fx + S(15), fy, tw + S(4), S(20), pc, DT_LEFT | DT_VCENTER);
            fx += cw + S(8);
        }
        when = t->col == COL_DONE ? t->done_at : t->col == COL_BLOCKED ? t->blocked_at : t->col == COL_PROGRESS ? t->started_at : t->created_at;
        if (!when[0]) when = t->created_at;
        if (short_date(when, date)[0]) {
            const char *pre = t->col == COL_DONE ? "Done " : t->col == COL_PROGRESS ? "Started " : t->col == COL_BLOCKED ? "Blocked " : "";
            char full[40];
            sprintf(full, "%s%s", pre, date);
            text8(fSmall, full, fx, fy, (int)x1 - S(50) - fx, S(20), T.faint, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        }
        swprintf(idbuf, 16, L"#%d", t->id);
        text(fSmall, idbuf, (int)x1 - S(64), fy, S(50), S(20), T.faint, DT_RIGHT | DT_VCENTER);
    }
    if (hv > .02f && !ghost) { /* delete button fades in with the hover */
        RECT d = card_del_rect(x0, y0, w);
        float cx = (d.left + d.right) * .5f, cy = (d.top + d.bottom) * .5f;
        if (del_hot) circle(&g_surf, cx, cy, SF(11), mix(fill, T.danger, .18f), hv);
        draw_x(cx, cy, SF(4), SF(1.6f), del_hot ? T.danger : T.dim, hv);
    }
}

static void paint_sidebar(RECT cr)
{
    Board *b = &g_board;
    RECT lc = list_clip(), r;
    int i;
    wchar_t label[64];
    fill_rect(&g_surf, 0, 0, SF(SIDE_W), (float)cr.bottom, T.side, 1);
    fill_rect(&g_surf, SF(SIDE_W) - 1, 0, SF(SIDE_W), (float)cr.bottom, mix(T.side, T.border, .7f), 1);

    /* app mark + name */
    {
        float x = SF(20), y = SF(24), s = SF(24);
        box(&g_surf, x, y, x + s, y + s, SF(6), T.accent, T.accent);
        fill_rrect(&g_surf, x + s * .22f, y + s * .25f, x + s * .38f, y + s * .75f, SF(1.2f), RGB(255, 255, 255), 1);
        fill_rrect(&g_surf, x + s * .42f, y + s * .25f, x + s * .58f, y + s * .6f, SF(1.2f), RGB(255, 255, 255), .85f);
        fill_rrect(&g_surf, x + s * .62f, y + s * .25f, x + s * .78f, y + s * .44f, SF(1.2f), RGB(255, 255, 255), .7f);
        text(fApp, L"Kanban", S(54), S(20), S(150), S(32), T.fg, DT_LEFT | DT_VCENTER);
    }
    text(fTiny, L"PROJECTS", S(22), S(66), S(150), S(20), T.faint, DT_LEFT | DT_VCENTER);

    surf_clip(&g_surf, &lc);
    for (i = 0; i < b->nprojects; i++) {
        const Project *p = &b->projects[i];
        int active = p->id == b->active_project_id, hot = g_hot.kind == H_PROJECT && g_hot.id == p->id, n = project_task_count(b, p->id);
        r = project_row(i);
        if (r.bottom < lc.top || r.top > lc.bottom) continue;
        if (active || hot) box(&g_surf, (float)r.left, (float)r.top, (float)r.right, (float)r.bottom, SF(8), active ? mix(T.side, T.card, .9f) : mix(T.side, T.card, .5f), active ? mix(T.card, T.border, .5f) : mix(T.side, T.card, .5f));
        if (active) fill_rrect(&g_surf, (float)r.left + SF(1), (float)r.top + SF(10), (float)r.left + SF(4), (float)r.bottom - SF(10), SF(1.5f), T.accent, 1);
        swprintf(label, 64, L"%d", n);
        text8(fBody, p->name, r.left + S(14), r.top, r.right - r.left - S(58), r.bottom - r.top, active ? T.fg : mix(T.dim, T.fg, hot ? .7f : .25f), DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        {
            int tw = text_w(fTiny, label, -1) + S(14);
            RECT pr = { r.right - S(10) - tw, r.top + S(9), r.right - S(10), r.bottom - S(9) };
            fill_rrect(&g_surf, (float)pr.left, (float)pr.top, (float)pr.right, (float)pr.bottom, SF(9), active ? mix(T.card, T.accent, .22f) : mix(T.side, T.card, .9f), 1);
            text(fTiny, label, pr.left, pr.top, pr.right - pr.left, pr.bottom - pr.top, active ? T.fg : T.dim, DT_CENTER | DT_VCENTER);
        }
    }
    surf_clip(&g_surf, NULL);

    button(new_project_btn(), L"New project", 0, g_hot.kind == H_NEW_PROJECT);
    {
        const wchar_t *path = store_path(), *slash = path ? wcsrchr(path, L'\\') : NULL;
        text(fSmall, slash ? slash + 1 : L"kanban.json", S(22), cr.bottom - S(36), S(SIDE_W) - S(34), S(24), T.faint, DT_LEFT | DT_VCENTER | DT_PATH_ELLIPSIS);
    }
}

static void paint_header(RECT cr)
{
    Board *b = &g_board;
    Project *p = project_find(b, b->active_project_id);
    int x = S(SIDE_W) + S(PAD), done = 0, total = 0, i;
    RECT nb = new_task_btn();
    int right = nb.left - S(24) - S(170);
    for (i = 0; i < b->ntasks; i++)
        if (b->tasks[i].project_id == b->active_project_id) {
            total++;
            done += b->tasks[i].col == COL_DONE;
        }
    text8(fTitle, p ? p->name : "", x, S(18), right - x, S(34), T.fg, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    if (b->load_error)
        text(fSmall, L"The board file is not valid JSON. Changes are off until it is fixed or removed.", x, S(54), cr.right - x - S(PAD), S(22), T.danger, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    else if (p && p->desc[0])
        text8(fSmall, p->desc, x, S(54), right - x, S(22), T.dim, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);

    if (right > x + S(120)) { /* progress */
        float px0 = (float)(nb.left - S(24) - S(150)), px1 = (float)(nb.left - S(24)), py = SF(46);
        wchar_t s[64];
        swprintf(s, 64, L"%d of %d done", done, total);
        text(fSmall, s, (int)px0, S(20), (int)(px1 - px0), S(20), T.dim, DT_LEFT | DT_VCENTER);
        fill_rrect(&g_surf, px0, py, px1, py + SF(6), SF(3), mix(T.bg, T.border, .8f), 1);
        if (total && done) fill_rrect(&g_surf, px0, py, px0 + (px1 - px0) * done / total, py + SF(6), SF(3), T.colc[COL_DONE], 1);
    }
    button(nb, L"New task", 1, g_hot.kind == H_NEW_TASK);
}

static void paint_columns(RECT cr)
{
    Board *b = &g_board;
    RECT area = { S(SIDE_W), S(HDR_H) - S(4), cr.right, cr.bottom };
    int c, i;
    for (c = 0; c < MAX_COLS; c++) {
        RECT r = col_rect(c), br = body_rect(c), ab = col_add_btn(c), vis;
        int target = D.active && D.col == c, add_hot = g_hot.kind == H_COL_ADD && g_hot.col == c;
        wchar_t *title = u8to16(COL_TITLES[c]), cnt[16];
        if (!IntersectRect(&vis, &r, &area)) { free(title); continue; }
        surf_clip(&g_surf, &area);
        box(&g_surf, (float)r.left, (float)r.top, (float)r.right, (float)r.bottom, SF(12), target ? mix(T.col, T.accent, T.dark ? .07f : .05f) : T.col,
            target ? mix(T.border, T.accent, .7f) : mix(T.col, T.border, T.dark ? .45f : .7f));
        circle(&g_surf, r.left + SF(20), r.top + SF(25), SF(4), T.colc[c], 1);
        text(fHead, title, r.left + S(32), r.top, S(160), S(50), T.fg, DT_LEFT | DT_VCENTER);
        {
            int tx = r.left + S(32) + text_w(fHead, title, -1) + S(8), tw;
            swprintf(cnt, 16, L"%d", g_col_count[c]);
            tw = text_w(fTiny, cnt, -1) + S(14);
            fill_rrect(&g_surf, (float)tx, r.top + SF(16), (float)(tx + tw), r.top + SF(34), SF(9), mix(T.col, T.card, .9f), 1);
            text(fTiny, cnt, tx, r.top + S(16), tw, S(18), T.dim, DT_CENTER | DT_VCENTER);
        }
        if (add_hot) fill_rrect(&g_surf, (float)ab.left, (float)ab.top, (float)ab.right, (float)ab.bottom, SF(7), mix(T.col, T.accent, .25f), 1);
        draw_plus((ab.left + ab.right) * .5f, (ab.top + ab.bottom) * .5f, SF(5.5f), SF(1.7f), add_hot ? T.fg : T.dim, 1);
        free(title);

        IntersectRect(&vis, &br, &area);
        surf_clip(&g_surf, &vis);
        if (target) { /* the gap the dragged card drops into */
            float x0 = board_left() + col_x(c) + SF(CARD_INSET), y0 = body_top(c) + g_gap_y;
            box(&g_surf, x0, y0, x0 + g_colw - 2 * SF(CARD_INSET), y0 + D.h, SF(9), mix(T.col, T.accent, .08f), mix(T.col, T.accent, .45f));
        } else if (!g_col_count[c]) {
            text(fSmall, L"No tasks", br.left, br.top + S(10), br.right - br.left, S(40), T.faint, DT_CENTER | DT_VCENTER);
        }
        for (i = 0; i < g_ncards; i++) {
            Card *cd = &g_cards[i];
            float x0, y0;
            if (cd->col != c) continue;
            card_screen(cd, &x0, &y0);
            if (y0 > vis.bottom || y0 + cd->h < vis.top) continue;
            draw_card(&b->tasks[cd->idx], x0, y0, cd->w, cd->h, cd->hv, 0, g_hot.kind == H_CARD_DEL && g_hot.id == cd->id);
        }
        { /* column scrollbar */
            RECT t = vthumb(c);
            if (t.right > t.left) {
                int hot = (g_hot.kind == H_VBAR && g_hot.col == c) || (g_bar.active && g_bar.col == c);
                fill_rrect(&g_surf, (float)t.left, (float)t.top, (float)t.right, (float)t.bottom, SF(2.5f), hot ? T.dim : mix(T.col, T.dim, .45f), 1);
            }
        }
        surf_clip(&g_surf, NULL);
    }
    {
        RECT t = hthumb();
        if (t.right > t.left) {
            int hot = g_hot.kind == H_HBAR || (g_bar.active && g_bar.col < 0);
            fill_rrect(&g_surf, (float)t.left, (float)t.top, (float)t.right, (float)t.bottom, SF(2.5f), hot ? T.dim : mix(T.bg, T.dim, .4f), 1);
        }
    }
}

static void paint(HDC dc)
{
    RECT cr = client_rc();
    surf_resize(&g_surf, dc, cr.right, cr.bottom);
    store_read_lock();
    if (!g_lay_valid || g_seen_gen != g_board.gen) {
        layout();
        clamp_scroll();
    }
    fill_rect(&g_surf, 0, 0, (float)cr.right, (float)cr.bottom, T.bg, 1);
    paint_columns(cr);
    fill_rect(&g_surf, SF(SIDE_W), 0, (float)cr.right, SF(HDR_H) - SF(4), T.bg, 1); /* cards scrolled under the header */
    paint_header(cr);
    paint_sidebar(cr);
    if (D.active) {
        Task *t = task_find(&g_board, D.id);
        if (t) draw_card(t, D.gx, D.gy, D.w, D.h, 1, 1, 0);
    }
    store_read_unlock();
    GdiFlush();
    BitBlt(dc, 0, 0, cr.right, cr.bottom, g_surf.dc, 0, 0, SRCCOPY);
}

/* ---------- edits ---------- */

static Board *edit_begin(void)
{
    Board *b = store_begin();
    if (!b)
        MessageBoxW(g_hMain, L"The board file is not valid JSON, so changes are off.\nFix or remove the file, then try again.", L"Kanban", MB_OK | MB_ICONWARNING);
    return b;
}

static void edit_end(void)
{
    if (!store_end()) MessageBoxW(g_hMain, L"The board could not be saved. Is the file read-only or locked?", L"Kanban", MB_OK | MB_ICONERROR);
    relayout();
}

static int confirm(const wchar_t *msg)
{
    return MessageBoxW(g_hMain, msg, L"Kanban", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES;
}

static void delete_task_ask(int id)
{
    Board *b;
    Task *t;
    wchar_t msg[400], *title;
    store_read_lock();
    t = task_find(&g_board, id);
    title = u8to16(t ? t->title : "");
    store_read_unlock();
    swprintf(msg, 400, L"Delete task #%d \x201C%.200ls\x201D?", id, title);
    free(title);
    if (!confirm(msg) || !(b = edit_begin())) return;
    task_delete(b, id);
    edit_end();
}

static void delete_project_ask(int id)
{
    Board *b;
    Project *p;
    wchar_t msg[400], *name;
    int n, np;
    store_read_lock();
    p = project_find(&g_board, id);
    name = u8to16(p ? p->name : "");
    n = project_task_count(&g_board, id);
    np = g_board.nprojects;
    store_read_unlock();
    if (n) {
        swprintf(msg, 400, L"\x201C%.200ls\x201D still has %d task%s. Move or delete them first.", name, n, n == 1 ? L"" : L"s");
        MessageBoxW(g_hMain, msg, L"Kanban", MB_OK | MB_ICONINFORMATION);
    } else if (np == 1) {
        MessageBoxW(g_hMain, L"The last project cannot be deleted.", L"Kanban", MB_OK | MB_ICONINFORMATION);
    } else {
        swprintf(msg, 400, L"Delete project \x201C%.200ls\x201D?", name);
        if (confirm(msg) && (b = edit_begin()) != NULL) {
            project_delete(b, id);
            edit_end();
        }
    }
    free(name);
}

static void select_project(int id)
{
    Board *b = edit_begin();
    if (!b) return;
    project_activate(b, id);
    edit_end();
}

/* ---------- editor dialog (task or project) ---------- */

typedef struct Dlg {
    HWND h, title, desc, reason;
    int project; /* 1 = project editor */
    int id;      /* -1 = new */
    int col, prio, hot, err, alpha;
    RECT f_title, f_desc, f_reason, seg_prio, seg_col, b_save, b_cancel, b_del;
    Surf s;
    HBRUSH field_br;
    char *o_title, *o_desc, *o_reason; /* the values the dialog opened with */
    int o_col, o_prio;
} Dlg;
static Dlg G;

enum { DH_NONE, DH_SAVE, DH_CANCEL, DH_DEL, DH_PRIO0 = 10, DH_COL0 = 20 };

static RECT seg_part(RECT r, int i, int n)
{
    RECT p = r;
    int w = (r.right - r.left) / n;
    p.left = r.left + i * w;
    p.right = i == n - 1 ? r.right : p.left + w;
    return p;
}

static int dlg_hit(POINT p)
{
    int i;
    if (PtInRect(&G.b_save, p)) return DH_SAVE;
    if (PtInRect(&G.b_cancel, p)) return DH_CANCEL;
    if (G.id >= 0 && PtInRect(&G.b_del, p)) return DH_DEL;
    if (!G.project)
        for (i = 0; i < 4; i++) {
            RECT a = seg_part(G.seg_prio, i, 4), b = seg_part(G.seg_col, i, 4);
            if (PtInRect(&a, p)) return DH_PRIO0 + i;
            if (PtInRect(&b, p)) return DH_COL0 + i;
        }
    return DH_NONE;
}

static void dlg_field(RECT f, HWND edit, int err)
{
    int focus = GetFocus() == edit;
    COLORREF bd = err ? T.danger : focus ? T.accent : mix(T.card, T.border, .9f);
    box(&G.s, (float)f.left, (float)f.top, (float)f.right, (float)f.bottom, SF(8), T.dark ? mix(T.bg, T.card, .55f) : T.card, bd);
    if (focus && !err) {
        /* a soft accent ring */
        box(&G.s, (float)f.left - SF(2), (float)f.top - SF(2), (float)f.right + SF(2), (float)f.bottom + SF(2), SF(10), T.col, mix(T.col, T.accent, .35f));
        box(&G.s, (float)f.left, (float)f.top, (float)f.right, (float)f.bottom, SF(8), T.dark ? mix(T.bg, T.card, .55f) : T.card, bd);
    }
}

static void dlg_label(const wchar_t *s, RECT f)
{
    SelectObject(G.s.dc, fTiny);
    SetTextColor(G.s.dc, T.dim);
    {
        RECT r = { f.left + S(2), f.top - S(22), f.right, f.top - S(4) };
        DrawTextW(G.s.dc, s, -1, &r, DT_LEFT | DT_BOTTOM | DT_SINGLELINE | DT_NOPREFIX);
    }
}

static void dlg_segments(RECT r, const wchar_t *const *labels, int n, int sel, int hot_base, const COLORREF *dots)
{
    int i;
    box(&G.s, (float)r.left, (float)r.top, (float)r.right, (float)r.bottom, SF(9), mix(T.col, T.bg, .4f), mix(T.col, T.border, .8f));
    for (i = 0; i < n; i++) {
        RECT p = seg_part(r, i, n);
        int on = i == sel, hot = G.hot == hot_base + i;
        InflateRect(&p, -S(3), -S(3));
        if (on) {
            shadow(&G.s, (float)p.left, (float)p.top, (float)p.right, (float)p.bottom, SF(7), SF(4), SF(1), T.shadow * .8f);
            box(&G.s, (float)p.left, (float)p.top, (float)p.right, (float)p.bottom, SF(7), T.card_hi, mix(T.card_hi, T.border, .8f));
        } else if (hot)
            fill_rrect(&G.s, (float)p.left, (float)p.top, (float)p.right, (float)p.bottom, SF(7), mix(T.col, T.card, .6f), 1);
        {
            int tw = text_w(fTiny, labels[i], -1) + (dots ? S(12) : 0), x = (p.left + p.right - tw) / 2;
            RECT tr = { x + (dots ? S(12) : 0), p.top, p.right, p.bottom };
            if (dots) circle(&G.s, x + SF(3.5f), (p.top + p.bottom) * .5f, SF(3.5f), dots[i], on ? 1.f : .7f);
            SelectObject(G.s.dc, fTiny);
            SetTextColor(G.s.dc, on ? T.fg : hot ? mix(T.dim, T.fg, .6f) : T.dim);
            DrawTextW(G.s.dc, labels[i], -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
    }
}

static void dlg_button(RECT r, const wchar_t *label, int kind, int hot) /* kind 0 ghost, 1 primary, 2 danger */
{
    COLORREF fill, ink;
    if (kind == 1) { fill = hot ? shade(T.accent, 18) : T.accent; ink = T.accent_fg; }
    else if (kind == 2) { fill = hot ? mix(T.col, T.danger, .18f) : T.col; ink = T.danger; }
    else { fill = hot ? mix(T.col, T.card_hi, .9f) : mix(T.col, T.card, .5f); ink = T.fg; }
    box(&G.s, (float)r.left, (float)r.top, (float)r.right, (float)r.bottom, SF(9), fill, kind == 1 ? fill : mix(fill, T.border, kind == 2 ? .3f : .6f));
    SelectObject(G.s.dc, fHead);
    SetTextColor(G.s.dc, ink);
    DrawTextW(G.s.dc, label, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}

static void dlg_paint(HDC dc)
{
    static const wchar_t *const prios[] = { L"None", L"Low", L"Medium", L"High" };
    static const wchar_t *const cols[] = { L"Backlog", L"In progress", L"Blocked", L"Done" };
    RECT cr;
    GetClientRect(G.h, &cr);
    surf_resize(&G.s, dc, cr.right, cr.bottom);
    fill_rect(&G.s, 0, 0, (float)cr.right, (float)cr.bottom, T.col, 1);
    fill_rect(&G.s, 0, 0, (float)cr.right, 1, mix(T.col, T.border, .9f), 1);
    fill_rect(&G.s, 0, (float)cr.bottom - 1, (float)cr.right, (float)cr.bottom, mix(T.col, T.border, .9f), 1);
    fill_rect(&G.s, 0, 0, 1, (float)cr.bottom, mix(T.col, T.border, .9f), 1);
    fill_rect(&G.s, (float)cr.right - 1, 0, (float)cr.right, (float)cr.bottom, mix(T.col, T.border, .9f), 1);
    {
        const wchar_t *head = G.project ? (G.id >= 0 ? L"Edit project" : L"New project") : (G.id >= 0 ? L"Edit task" : L"New task");
        RECT r = { S(24), S(18), cr.right - S(24), S(50) };
        SelectObject(G.s.dc, fApp);
        SetTextColor(G.s.dc, T.fg);
        DrawTextW(G.s.dc, head, -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        if (!G.project && G.id >= 0) {
            wchar_t sub[32];
            swprintf(sub, 32, L"#%d", G.id);
            SelectObject(G.s.dc, fSmall);
            SetTextColor(G.s.dc, T.faint);
            DrawTextW(G.s.dc, sub, -1, &r, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        }
    }
    dlg_label(G.project ? L"NAME" : L"TITLE", G.f_title);
    dlg_field(G.f_title, G.title, G.err);
    dlg_label(L"DESCRIPTION", G.f_desc);
    dlg_field(G.f_desc, G.desc, 0);
    if (!G.project) {
        dlg_label(L"PRIORITY", G.seg_prio);
        dlg_segments(G.seg_prio, prios, 4, G.prio, DH_PRIO0, T.prio);
        dlg_label(L"COLUMN", G.seg_col);
        dlg_segments(G.seg_col, cols, 4, G.col, DH_COL0, T.colc);
        dlg_label(L"BLOCKED REASON", G.f_reason);
        dlg_field(G.f_reason, G.reason, 0);
    }
    if (G.id >= 0) dlg_button(G.b_del, L"Delete", 2, G.hot == DH_DEL);
    dlg_button(G.b_cancel, L"Cancel", 0, G.hot == DH_CANCEL);
    dlg_button(G.b_save, G.id >= 0 ? L"Save" : G.project ? L"Add project" : L"Add task", 1, G.hot == DH_SAVE);
    GdiFlush();
    BitBlt(dc, 0, 0, cr.right, cr.bottom, G.s.dc, 0, 0, SRCCOPY);
}

static char *edit_text(HWND e)
{
    int n = GetWindowTextLengthW(e);
    wchar_t *w = (wchar_t *)xrealloc(NULL, sizeof(wchar_t) * (n + 1));
    char *s;
    GetWindowTextW(e, w, n + 1);
    s = u16to8(w);
    free(w);
    { /* trim */
        char *a = s, *z;
        while (*a == ' ' || *a == '\t' || *a == '\r' || *a == '\n') a++;
        memmove(s, a, strlen(a) + 1);
        z = s + strlen(s);
        while (z > s && (z[-1] == ' ' || z[-1] == '\t' || z[-1] == '\r' || z[-1] == '\n')) *--z = 0;
    }
    return s;
}

static void dlg_close(void)
{
    if (!G.h) return;
    EnableWindow(g_hMain, TRUE);
    DestroyWindow(G.h);
    SetForegroundWindow(g_hMain);
}

static void dlg_save(void)
{
    char *title = edit_text(G.title), *desc = edit_text(G.desc), *reason = G.reason ? edit_text(G.reason) : NULL;
    Board *b;
    if (!title[0]) {
        G.err = 1;
        SetFocus(G.title);
        InvalidateRect(G.h, NULL, FALSE);
        MessageBeep(MB_ICONWARNING);
    } else if ((b = edit_begin()) != NULL) {
        if (G.project) {
            Project *p = G.id >= 0 ? project_find(b, G.id) : NULL;
            const char *nt = strcmp(title, G.o_title) ? title : NULL, *nd = strcmp(desc, G.o_desc) ? desc : NULL;
            if (G.id < 0) project_activate(b, project_add(b, title, desc)->id);
            else if (p && (nt || nd)) project_set(b, p, nt, nd);
        } else if (G.id < 0) {
            task_add(b, b->active_project_id, G.col, title, desc, G.prio, reason);
        } else {
            Task *t = task_find(b, G.id);
            if (t) { /* compared with what the dialog opened with, not with the task now: a change an MCP client
                        made meanwhile (moved it to done, say) stays unless the user changed that field too */
                const char *nt = strcmp(title, G.o_title) ? title : NULL, *nd = strcmp(desc, G.o_desc) ? desc : NULL,
                           *nr = strcmp(reason, G.o_reason) ? reason : NULL;
                if (nt || nd || nr) task_set_text(b, t, nt, nd, nr);
                if (G.prio != G.o_prio && t->prio != G.prio) task_set_prio(b, t, G.prio);
                if (G.col != G.o_col && t->col != G.col) task_place(b, G.id, G.col, -1);
            }
        }
        edit_end();
        dlg_close();
    }
    free(title);
    free(desc);
    free(reason);
}

static LRESULT CALLBACK dlg_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        dlg_paint(dc);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_TIMER:
        if (w == T_FADE) {
            G.alpha += 40;
            if (G.alpha >= 255) { G.alpha = 255; KillTimer(h, T_FADE); }
            SetLayeredWindowAttributes(h, 0, (BYTE)G.alpha, LWA_ALPHA);
        }
        return 0;
    case WM_NCHITTEST: {
        LRESULT r = DefWindowProcW(h, m, w, l);
        POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        ScreenToClient(h, &p);
        if (r == HTCLIENT && p.y < S(56) && dlg_hit(p) == DH_NONE) return HTCAPTION; /* drag by the heading */
        return r;
    }
    case WM_MOUSEMOVE: {
        POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        int hot = dlg_hit(p);
        if (hot != G.hot) {
            TRACKMOUSEEVENT tme = { sizeof tme, TME_LEAVE, h, 0 };
            G.hot = hot;
            TrackMouseEvent(&tme);
            SetCursor(LoadCursor(NULL, hot ? IDC_HAND : IDC_ARROW));
            InvalidateRect(h, NULL, FALSE);
        }
        return 0;
    }
    case WM_SETCURSOR:
        if (LOWORD(l) == HTCLIENT && G.hot) { SetCursor(LoadCursor(NULL, IDC_HAND)); return TRUE; }
        break;
    case WM_MOUSELEAVE:
        G.hot = DH_NONE;
        InvalidateRect(h, NULL, FALSE);
        return 0;
    case WM_LBUTTONDOWN: {
        POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        int hit = dlg_hit(p);
        if (hit == DH_SAVE) dlg_save();
        else if (hit == DH_CANCEL) dlg_close();
        else if (hit == DH_DEL) {
            int id = G.id, proj = G.project;
            dlg_close();
            if (proj) delete_project_ask(id);
            else delete_task_ask(id);
        } else if (hit >= DH_PRIO0 && hit < DH_PRIO0 + 4) { G.prio = hit - DH_PRIO0; InvalidateRect(h, NULL, FALSE); }
        else if (hit >= DH_COL0 && hit < DH_COL0 + 4) { G.col = hit - DH_COL0; InvalidateRect(h, NULL, FALSE); }
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(w) == IDOK) { dlg_save(); return 0; }
        if (LOWORD(w) == IDCANCEL) { dlg_close(); return 0; }
        if (HIWORD(w) == EN_SETFOCUS || HIWORD(w) == EN_KILLFOCUS) InvalidateRect(h, NULL, FALSE);
        if (HIWORD(w) == EN_CHANGE && G.err && (HWND)l == G.title) { G.err = 0; InvalidateRect(h, NULL, FALSE); }
        return 0;
    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)w, T.fg);
        SetBkColor((HDC)w, T.dark ? mix(T.bg, T.card, .55f) : T.card);
        return (LRESULT)G.field_br;
    case WM_CLOSE:
        dlg_close();
        return 0;
    case WM_DESTROY:
        surf_free(&G.s);
        if (G.field_br) DeleteObject(G.field_br);
        free(G.o_title);
        free(G.o_desc);
        free(G.o_reason);
        memset(&G, 0, sizeof G);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static HWND mk_edit(RECT f, DWORD style, const char *text8v, const wchar_t *cue)
{
    int multi = (style & ES_MULTILINE) != 0, lh = line_h(fBody);
    int y = multi ? f.top + S(8) : (f.top + f.bottom - lh) / 2;
    int hh = multi ? f.bottom - f.top - S(16) : lh;
    wchar_t *t = u8to16(text8v);
    HWND e = CreateWindowExW(0, L"EDIT", t, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, f.left + S(12), y, f.right - f.left - S(20), hh, G.h, NULL, g_inst, NULL);
    free(t);
    SendMessageW(e, WM_SETFONT, (WPARAM)fBody, FALSE);
    SendMessageW(e, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0);
    if (cue) SendMessageW(e, EM_SETCUEBANNER, TRUE, (LPARAM)cue);
    SetWindowTheme(e, T.dark ? L"DarkMode_Explorer" : L"Explorer", NULL);
    return e;
}

static void dialog_open(int project, int id, int col)
{
    static int registered;
    RECT mr;
    int w = S(480), h, x, y, top = S(84);
    const char *t0 = "", *d0 = "", *r0 = "";
    if (G.h) { SetForegroundWindow(G.h); return; }
    if (!registered) {
        WNDCLASSEXW wc;
        memset(&wc, 0, sizeof wc);
        wc.cbSize = sizeof wc;
        wc.lpfnWndProc = dlg_proc;
        wc.hInstance = g_inst;
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        wc.lpszClassName = L"KanbanEditor";
        wc.style = CS_DROPSHADOW;
        RegisterClassExW(&wc);
        registered = 1;
    }
    memset(&G, 0, sizeof G);
    G.project = project;
    G.id = id;
    G.col = col;
    store_read_lock();
    if (project && id >= 0) {
        Project *p = project_find(&g_board, id);
        if (p) t0 = p->name, d0 = p->desc;
    } else if (!project && id >= 0) {
        Task *t = task_find(&g_board, id);
        if (t) t0 = t->title, d0 = t->desc, r0 = t->blocked_reason, G.col = t->col, G.prio = t->prio;
    }
    t0 = xstrdup(t0);
    d0 = xstrdup(d0);
    r0 = xstrdup(r0);
    store_read_unlock();

    /* layout */
    SetRect(&G.f_title, S(24), top, w - S(24), top + S(40));
    top += S(40) + S(30);
    SetRect(&G.f_desc, S(24), top, w - S(24), top + (project ? S(96) : S(118)));
    top = G.f_desc.bottom + S(30);
    if (!project) {
        SetRect(&G.seg_prio, S(24), top, w - S(24), top + S(36));
        top += S(36) + S(30);
        SetRect(&G.seg_col, S(24), top, w - S(24), top + S(36));
        top += S(36) + S(30);
        SetRect(&G.f_reason, S(24), top, w - S(24), top + S(40));
        top += S(40);
    }
    top += S(24);
    SetRect(&G.b_save, w - S(24) - S(128), top, w - S(24), top + S(38));
    SetRect(&G.b_cancel, G.b_save.left - S(10) - S(96), top, G.b_save.left - S(10), top + S(38));
    SetRect(&G.b_del, S(24), top, S(24) + S(96), top + S(38));
    h = top + S(38) + S(22);

    GetWindowRect(g_hMain, &mr);
    x = (mr.left + mr.right - w) / 2;
    y = (mr.top + mr.bottom - h) / 2;
    G.h = CreateWindowExW(WS_EX_LAYERED | WS_EX_CONTROLPARENT, L"KanbanEditor", project ? L"Project" : L"Task", WS_POPUP | WS_CLIPCHILDREN, x, y, w, h,
                          g_hMain, NULL, g_inst, NULL);
    G.field_br = CreateSolidBrush(T.dark ? mix(T.bg, T.card, .55f) : T.card);
    apply_frame(G.h);
    G.title = mk_edit(G.f_title, ES_AUTOHSCROLL, t0, project ? L"Project name" : L"What needs doing?");
    G.desc = mk_edit(G.f_desc, ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN, d0, NULL);
    if (!project) G.reason = mk_edit(G.f_reason, ES_AUTOHSCROLL, r0, L"Why is it blocked? (shown on blocked cards)");
    G.o_title = (char *)t0; /* kept: dlg_save writes only what differs from these */
    G.o_desc = (char *)d0;
    G.o_reason = (char *)r0;
    G.o_col = G.col;
    G.o_prio = G.prio;
    SetLayeredWindowAttributes(G.h, 0, 0, LWA_ALPHA);
    EnableWindow(g_hMain, FALSE);
    ShowWindow(G.h, SW_SHOW);
    SetFocus(G.title);
    SendMessageW(G.title, EM_SETSEL, 0, -1);
    G.alpha = 0;
    SetTimer(G.h, T_FADE, 10, NULL);
}

/* ---------- menus ---------- */

static void card_menu(int id, POINT sp)
{
    HMENU m = CreatePopupMenu(), mc = CreatePopupMenu(), mp = CreatePopupMenu(), mj = CreatePopupMenu();
    Task *t;
    int i, cmd, col = 0, prio = 0, pid = 0, nproj = 0;
    int ids[64];
    store_read_lock();
    t = task_find(&g_board, id);
    if (t) col = t->col, prio = t->prio, pid = t->project_id;
    for (i = 0; i < MAX_COLS; i++) {
        wchar_t *s = u8to16(COL_TITLES[i]);
        AppendMenuW(mc, MF_STRING | (i == col ? MF_CHECKED | MF_DISABLED : 0), M_COL0 + i, s);
        free(s);
    }
    for (i = 0; i < 4; i++) AppendMenuW(mp, MF_STRING | (i == prio ? MF_CHECKED : 0), M_PRIO0 + i, i == 0 ? L"None" : i == 1 ? L"Low" : i == 2 ? L"Medium" : L"High");
    for (i = 0; i < g_board.nprojects && nproj < 64; i++) {
        wchar_t *s = u8to16(g_board.projects[i].name);
        ids[nproj] = g_board.projects[i].id;
        AppendMenuW(mj, MF_STRING | (ids[nproj] == pid ? MF_CHECKED | MF_DISABLED : 0), M_PROJ0 + nproj, s);
        nproj++;
        free(s);
    }
    store_read_unlock();
    if (!t) { DestroyMenu(m); DestroyMenu(mc); DestroyMenu(mp); DestroyMenu(mj); return; }
    AppendMenuW(m, MF_STRING, M_EDIT, L"Edit\u2026\tDouble-click");
    AppendMenuW(m, MF_POPUP, (UINT_PTR)mc, L"Move to");
    AppendMenuW(m, MF_POPUP, (UINT_PTR)mp, L"Priority");
    if (nproj > 1) AppendMenuW(m, MF_POPUP, (UINT_PTR)mj, L"Move to project");
    else DestroyMenu(mj);
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, M_DELETE, L"Delete\u2026");
    cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, sp.x, sp.y, 0, g_hMain, NULL);
    DestroyMenu(m);
    if (cmd == M_EDIT) dialog_open(0, id, col);
    else if (cmd == M_DELETE) delete_task_ask(id);
    else if (cmd) {
        Board *b = edit_begin();
        if (!b) return;
        t = task_find(b, id);
        if (t) {
            if (cmd >= M_COL0 && cmd < M_COL0 + MAX_COLS) task_place(b, id, cmd - M_COL0, -1);
            else if (cmd >= M_PRIO0 && cmd < M_PRIO0 + 4) task_set_prio(b, t, cmd - M_PRIO0);
            else if (cmd >= M_PROJ0 && cmd < M_PROJ0 + nproj && project_find(b, ids[cmd - M_PROJ0])) task_move_project(b, t, ids[cmd - M_PROJ0]);
        }
        edit_end();
    }
}

static void project_menu(int id, POINT sp)
{
    HMENU m = CreatePopupMenu();
    int cmd;
    AppendMenuW(m, MF_STRING, M_PEDIT, L"Edit\u2026\tDouble-click");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, M_PDELETE, L"Delete\u2026");
    cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, sp.x, sp.y, 0, g_hMain, NULL);
    DestroyMenu(m);
    if (cmd == M_PEDIT) dialog_open(1, id, 0);
    else if (cmd == M_PDELETE) delete_project_ask(id);
}

/* ---------- drag and drop ---------- */

/* drop slot in column c for a card whose top is at screen y gy: count the other cards whose middle is above its middle */
static int drop_slot(int c, float gy)
{
    int i, slot = 0;
    float mid = gy + D.h / 2 - body_top(c);
    if (c == COL_DONE) return D.col_from == COL_DONE ? D.slot_from : 0; /* done is ordered by date */
    for (i = 0; i < g_ncards; i++)
        if (g_cards[i].col == c && g_cards[i].ny + g_cards[i].h / 2 < mid) slot++;
    return slot;
}

static int col_near(POINT p) /* the column under x, or the nearest one */
{
    int c, best = 0;
    float bd = 1e9f;
    for (c = 0; c < MAX_COLS; c++) {
        RECT r = col_rect(c);
        float d = p.x < r.left ? (float)(r.left - p.x) : p.x > r.right ? (float)(p.x - r.right) : 0;
        if (d < bd) bd = d, best = c;
    }
    return best;
}

static void drag_update(POINT p)
{
    int c, s;
    D.gx = p.x - D.grab_x;
    D.gy = p.y - D.grab_y;
    c = col_near(p);
    s = drop_slot(c, D.gy);
    if (c != D.col || s != D.slot) {
        D.col = c;
        D.slot = s;
        relayout();
    }
    InvalidateRect(g_hMain, NULL, FALSE);
    anim_kick();
}

static void drag_start(void)
{
    Card *cd = card_by_id(D.id);
    int i, slot = 0;
    if (!cd) { D.pending = 0; return; }
    D.active = 1;
    D.w = cd->w;
    D.h = cd->h;
    D.col_from = D.col = cd->col;
    for (i = 0; i < g_ncards && g_cards[i].id != D.id; i++)
        if (g_cards[i].col == cd->col) slot++;
    D.slot_from = D.slot = slot;
    relayout();
}

static void drag_end(int drop)
{
    int id = D.id, col = D.col, slot = D.slot, from = D.col_from, same = col == D.col_from && slot == D.slot_from;
    float gx = D.gx, gy = D.gy;
    memset(&D, 0, sizeof D);
    if (GetCapture() == g_hMain) ReleaseCapture();
    if (drop && !same) {
        Board *b = edit_begin();
        if (b) {
            if (task_find(b, id)) task_place(b, id, col, col == COL_DONE && from != COL_DONE ? 0 : slot);
            edit_end(); /* a failed save is reported (and dropped by the store) */
        }
    }
    store_read_lock();
    layout();
    store_read_unlock();
    clamp_scroll();
    {
        Card *cd = card_by_id(id);
        if (cd && drop) { /* fly from where it was let go */
            cd->ax = gx - board_left();
            cd->ay = gy - body_top(cd->col);
            cd->hv = 1;
        }
    }
    anim_kick();
    InvalidateRect(g_hMain, NULL, FALSE);
}

/* ---------- main window ---------- */

static void set_hot(Hit h)
{
    if (h.kind == g_hot.kind && h.id == g_hot.id && h.col == g_hot.col) return;
    g_hot = h;
    g_hover_id = (h.kind == H_CARD || h.kind == H_CARD_DEL) ? h.id : -1;
    anim_kick();
    InvalidateRect(g_hMain, NULL, FALSE);
}

static void dpi_changed(int dpi)
{
    g_dpi = dpi;
    if (G.s.dc) SelectObject(G.s.dc, GetStockObject(DEFAULT_GUI_FONT)); /* the editor's surface: frees the old font */
    fonts_make();
    if (G.h) { /* an open editor's fields keep the old (deleted) font otherwise */
        SendMessageW(G.title, WM_SETFONT, (WPARAM)fBody, TRUE);
        SendMessageW(G.desc, WM_SETFONT, (WPARAM)fBody, TRUE);
        if (G.reason) SendMessageW(G.reason, WM_SETFONT, (WPARAM)fBody, TRUE);
    }
    icons_make();
    apply_frame(g_hMain);
    g_lay_valid = 0;
    g_hcache_key = 0;
}

static void placement_save(void)
{
    WINDOWPLACEMENT wp;
    wp.length = sizeof wp;
    if (GetWindowPlacement(g_hMain, &wp))
        RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\LlamaC\\Kanban", L"Placement", REG_BINARY, &wp, sizeof wp);
}

static void placement_load(void)
{
    WINDOWPLACEMENT wp;
    DWORD n = sizeof wp;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\LlamaC\\Kanban", L"Placement", RRF_RT_REG_BINARY, NULL, &wp, &n) == ERROR_SUCCESS && n == sizeof wp) {
        wp.length = sizeof wp;
        if (wp.showCmd == SW_SHOWMINIMIZED) wp.showCmd = SW_SHOWNORMAL;
        SetWindowPlacement(g_hMain, &wp);
    } else
        ShowWindow(g_hMain, SW_SHOW);
}

static void sync_now(void)
{
    store_sync();
    if (g_board.gen != g_seen_gen) relayout();
}

static LRESULT CALLBACK main_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        paint(dc);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_SIZE:
        g_lay_valid = 0;
        InvalidateRect(h, NULL, FALSE);
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mm = (MINMAXINFO *)l;
        mm->ptMinTrackSize.x = S(760);
        mm->ptMinTrackSize.y = S(480);
        return 0;
    }
    case WM_DPICHANGED: {
        RECT *r = (RECT *)l;
        dpi_changed(HIWORD(w));
        SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    case WM_SETTINGCHANGE:
        if (l && !lstrcmpW((const wchar_t *)l, L"ImmersiveColorSet")) {
            theme_load();
            menus_theme();
            icons_make();
            apply_frame(h);
            InvalidateRect(h, NULL, FALSE);
        }
        return 0;
    case WM_TIMER:
        if (w == T_ANIM) anim_tick();
        else if (w == T_SYNC) { KillTimer(h, T_SYNC); sync_now(); }
        else if (w == T_POLL) sync_now();
        return 0;
    case WM_MOUSEMOVE: {
        POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        if (g_bar.active) {
            float d;
            if (g_bar.col < 0) {
                RECT cr = client_rc();
                d = (p.x - g_bar.grab) * g_content_w / (float)(cr.right - S(SIDE_W));
                g_tx = g_sx = g_bar.start + d;
            } else {
                RECT br = body_rect(g_bar.col);
                d = (p.y - g_bar.grab) * g_col_content[g_bar.col] / (float)(br.bottom - br.top);
                g_ty[g_bar.col] = g_sy[g_bar.col] = g_bar.start + d;
            }
            clamp_scroll();
            g_sx = g_tx;
            if (g_bar.col >= 0) g_sy[g_bar.col] = g_ty[g_bar.col];
            InvalidateRect(h, NULL, FALSE);
            return 0;
        }
        if (D.pending && !D.active && (abs(p.x - D.down.x) > S(4) || abs(p.y - D.down.y) > S(4))) drag_start();
        if (D.active) { drag_update(p); return 0; }
        {
            TRACKMOUSEEVENT tme = { sizeof tme, TME_LEAVE, h, 0 };
            TrackMouseEvent(&tme);
        }
        set_hot(hit_test(p));
        return 0;
    }
    case WM_MOUSELEAVE: {
        Hit none = { H_NONE, -1, -1 };
        if (!D.active && !g_bar.active) set_hot(none);
        return 0;
    }
    case WM_SETCURSOR:
        if (LOWORD(l) == HTCLIENT) {
            HitKind k = g_hot.kind;
            SetCursor(LoadCursor(NULL, D.active ? IDC_SIZEALL : (k == H_CARD_DEL || k == H_COL_ADD || k == H_PROJECT || k == H_NEW_PROJECT || k == H_NEW_TASK) ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_LBUTTONDOWN: {
        POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        Hit ht = hit_test(p);
        set_hot(ht);
        switch (ht.kind) {
        case H_CARD: {
            Card *cd = card_by_id(ht.id);
            float x0, y0;
            if (!cd) break;
            card_screen(cd, &x0, &y0);
            memset(&D, 0, sizeof D);
            D.pending = 1;
            D.id = ht.id;
            D.down = p;
            D.grab_x = p.x - x0;
            D.grab_y = p.y - y0;
            SetCapture(h);
            break;
        }
        case H_CARD_DEL: delete_task_ask(ht.id); break;
        case H_COL_ADD: dialog_open(0, -1, ht.col); break;
        case H_NEW_TASK: dialog_open(0, -1, COL_BACKLOG); break;
        case H_NEW_PROJECT: dialog_open(1, -1, 0); break;
        case H_PROJECT: select_project(ht.id); break;
        case H_VBAR:
        case H_HBAR:
            g_bar.active = 1;
            g_bar.col = ht.kind == H_HBAR ? -1 : ht.col;
            g_bar.grab = (float)(ht.kind == H_HBAR ? p.x : p.y);
            g_bar.start = ht.kind == H_HBAR ? g_tx : g_ty[ht.col];
            SetCapture(h);
            break;
        default: break;
        }
        return 0;
    }
    case WM_LBUTTONUP:
        if (g_bar.active) { g_bar.active = 0; ReleaseCapture(); InvalidateRect(h, NULL, FALSE); }
        if (D.active) drag_end(1);
        else if (D.pending) { memset(&D, 0, sizeof D); ReleaseCapture(); }
        return 0;
    case WM_CAPTURECHANGED:
        if (D.active && (HWND)l != h) drag_end(0);
        g_bar.active = 0;
        return 0;
    case WM_LBUTTONDBLCLK: {
        POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        Hit ht = hit_test(p);
        if (ht.kind == H_CARD) dialog_open(0, ht.id, 0);
        else if (ht.kind == H_PROJECT) dialog_open(1, ht.id, 0);
        else if (ht.kind == H_COL) dialog_open(0, -1, ht.col);
        return 0;
    }
    case WM_RBUTTONUP: {
        POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) }, sp = p;
        Hit ht = hit_test(p);
        ClientToScreen(h, &sp);
        if (ht.kind == H_CARD || ht.kind == H_CARD_DEL) card_menu(ht.id, sp);
        else if (ht.kind == H_PROJECT) project_menu(ht.id, sp);
        return 0;
    }
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: {
        POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        float d = -(float)GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA * SF(96);
        Hit ht;
        ScreenToClient(h, &p);
        ht = hit_test(p);
        if (m == WM_MOUSEHWHEEL) g_tx -= d;
        else if (p.x < S(SIDE_W)) g_side_t += d;
        else if (ht.col >= 0 && !(GET_KEYSTATE_WPARAM(w) & MK_SHIFT)) g_ty[ht.col] += d;
        else g_tx += d;
        clamp_scroll();
        anim_kick();
        return 0;
    }
    case WM_KEYDOWN:
        if (w == VK_ESCAPE && D.active) drag_end(0);
        else if (w == 'N' && GetKeyState(VK_CONTROL) < 0) dialog_open(GetKeyState(VK_SHIFT) < 0, -1, COL_BACKLOG);
        else if (w == VK_F5) sync_now();
        return 0;
    case WM_CLOSE:
        placement_save();
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void watch_start(void)
{
    const wchar_t *path = store_path();
    wchar_t dir[MAX_PATH * 4], *slash;
    if (!path || wcslen(path) >= MAX_PATH * 4) return;
    wcscpy(dir, path);
    slash = wcsrchr(dir, L'\\');
    if (!slash) return;
    *slash = 0;
    if (wcslen(dir) == 2) wcscat(dir, L"\\"); /* "C:" -> "C:\" */
    g_watch = FindFirstChangeNotificationW(dir, FALSE, FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_SIZE);
}

int gui_run(void)
{
    WNDCLASSEXW wc;
    typedef UINT(WINAPI * DpiFor)(HWND);
    DpiFor dpi_for = (DpiFor)(void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
    HDC sdc = GetDC(NULL);
    g_inst = GetModuleHandleW(NULL);
    g_dpi = GetDeviceCaps(sdc, LOGPIXELSY);
    ReleaseDC(NULL, sdc);
    g_mdc = CreateCompatibleDC(NULL);
    theme_load();
    menus_theme();
    fonts_make();
    icons_make();

    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = main_proc;
    wc.hInstance = g_inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = L"KanbanBoard";
    wc.style = CS_DBLCLKS;
    wc.hIcon = g_icon_big;
    wc.hIconSm = g_icon_sm;
    RegisterClassExW(&wc);
    g_hMain = CreateWindowExW(0, L"KanbanBoard", L"Kanban", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, S(1360), S(820), NULL, NULL, g_inst, NULL);
    if (!g_hMain) return 1;
    if (dpi_for) {
        int d = (int)dpi_for(g_hMain);
        if (d && d != g_dpi) {
            dpi_changed(d);
            SetWindowPos(g_hMain, NULL, 0, 0, S(1360), S(820), SWP_NOMOVE | SWP_NOZORDER);
        }
    }
    apply_frame(g_hMain);
    placement_load();
    UpdateWindow(g_hMain);
    watch_start();
    SetTimer(g_hMain, T_POLL, 2000, NULL);

    for (;;) {
        MSG msg;
        DWORD r = MsgWaitForMultipleObjects(g_watch != INVALID_HANDLE_VALUE, &g_watch, FALSE, INFINITE, QS_ALLINPUT);
        if (g_watch != INVALID_HANDLE_VALUE && r == WAIT_OBJECT_0) {
            if (!FindNextChangeNotification(g_watch)) { /* the folder is gone: T_POLL still notices changes */
                FindCloseChangeNotification(g_watch);
                g_watch = INVALID_HANDLE_VALUE;
            }
            SetTimer(g_hMain, T_SYNC, 60, NULL); /* settle: a save is a write and a rename */
            continue;
        }
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                if (g_watch != INVALID_HANDLE_VALUE) FindCloseChangeNotification(g_watch);
                return (int)msg.wParam;
            }
            if (G.h && msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN && GetKeyState(VK_CONTROL) < 0) {
                dlg_save(); /* Ctrl+Enter saves, even from the description */
                continue;
            }
            if (G.h && IsDialogMessageW(G.h, &msg)) continue;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
}
