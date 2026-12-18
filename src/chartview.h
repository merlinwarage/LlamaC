/* chartview.h - a ```chart block in a reply drawn as a picture in the chat: chart_core.h lays it out, GDI draws it
   (shapes at 4x, box-filtered down for smooth edges; text at 1x with ClearType), WIC makes a PNG and
   ITextRange2::InsertImage puts it in. Invalid JSON stays a code block with the reason under it. */
#ifndef LLAMAC_CHARTVIEW_H
#define LLAMAC_CHARTVIEW_H

#define CHV_SS 4 /* supersampling factor of the shapes */

/* the categorical palette, fixed order (validated adjacent pairs, light and dark steps of the same hues) */
static const COLORREF CHV_PAL[2][8] = {
    {RGB(0x25, 0x7d, 0xe0), RGB(0xf4, 0x72, 0x30), RGB(0x00, 0xb8, 0x94), RGB(0xf2, 0xa6, 0x00), RGB(0xee, 0x7f, 0xac),
     RGB(0x00, 0x8a, 0x17), RGB(0x6a, 0x4c, 0xe2), RGB(0xec, 0x46, 0x47)},
    {RGB(0x33, 0x8c, 0xed), RGB(0xe7, 0x66, 0x24), RGB(0x00, 0xa8, 0x88), RGB(0xd2, 0x8e, 0x05), RGB(0xe2, 0x4d, 0x8b),
     RGB(0x0a, 0xac, 0x23), RGB(0x98, 0x87, 0xef), RGB(0xeb, 0x62, 0x63)}};

static COLORREF chv_color(int role, int dark)
{
    switch (role)
    {
    case CR_FG:
        return cFg;
    case CR_DIM:
        return cDim;
    case CR_GRID:
        return dark ? RGB(0x2c, 0x2c, 0x33) : RGB(0xe7, 0xe7, 0xea);
    case CR_AXIS:
        return dark ? RGB(0x4a, 0x4a, 0x55) : RGB(0xc2, 0xc2, 0xc8);
    case CR_BG:
        return cBg;
    default:
        return CHV_PAL[dark ? 1 : 0][(role - CR_S0) & 7];
    }
}
static COLORREF chv_mix(COLORREF a, COLORREF b, double t) /* a * (1 - t) + b * t */
{
    return RGB((int)(GetRValue(a) * (1 - t) + GetRValue(b) * t + 0.5), (int)(GetGValue(a) * (1 - t) + GetGValue(b) * t + 0.5),
               (int)(GetBValue(a) * (1 - t) + GetBValue(b) * t + 0.5));
}

typedef struct
{
    HDC dc;
    HFONT fn, fb; /* text, title */
} ChvCtx;
static double chv_tw(void *ctx, const char *s, int big)
{
    ChvCtx *c = (ChvCtx *)ctx;
    wchar_t *w = w_from(s);
    SIZE sz = {0};
    HGDIOBJ o = SelectObject(c->dc, big ? c->fb : c->fn);
    GetTextExtentPoint32W(c->dc, w, (int)wcslen(w), &sz);
    SelectObject(c->dc, o);
    free(w);
    return sz.cx;
}

static HBITMAP chv_dib(HDC dc, int w, int h, unsigned char **bits)
{
    BITMAPINFO bi;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h; /* top-down */
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    return CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)bits, NULL, 0);
}
static void chv_fill(HDC dc, int x0, int y0, int x1, int y1, COLORREF c)
{
    RECT r;
    HBRUSH b = CreateSolidBrush(c);
    SetRect(&r, x0, y0, x1, y1);
    FillRect(dc, &r, b);
    DeleteObject(b);
}
/* the shapes of the layout, at CHV_SS times the size, shifted by (ox, oy) pixels */
static void chv_shapes(HDC dc, const ChOps *o, double ox, double oy, double u, int dark)
{
    const double S = CHV_SS;
    SetArcDirection(dc, AD_CLOCKWISE);
    for (int i = 0; i < o->n; i++)
    {
        const ChOp *p = &o->op[i];
        COLORREF col = chv_color(p->role, dark);
        HBRUSH br;
        HPEN pen;
        HGDIOBJ ob, op;
        LOGBRUSH lb;
        if (p->k == CO_TEXT)
            continue;
        if (p->k == CO_RECT)
        {
            int x0 = (int)((p->x + ox) * S + 0.5), x1 = (int)((p->x + p->w + ox) * S + 0.5), y0 = (int)((p->y + oy) * S + 0.5),
                y1 = (int)((p->y + p->h + oy) * S + 0.5), rr = (int)(4 * u * S + 0.5);
            if (rr > (x1 - x0) / 2)
                rr = (x1 - x0) / 2;
            if (y1 <= y0)
                continue;
            if (!p->flag || rr < 2)
            {
                chv_fill(dc, x0, y0, x1, y1, col);
                continue;
            }
            br = CreateSolidBrush(col);
            ob = SelectObject(dc, br);
            op = SelectObject(dc, GetStockObject(NULL_PEN));
            if (p->flag == 1)
            { /* rounded top, square base: a round rect reaching below the base, the overhang cut by the clip */
                HRGN clip = CreateRectRgn(x0, y0, x1, y1);
                SelectClipRgn(dc, clip);
                RoundRect(dc, x0, y0, x1 + 1, y1 + 2 * rr + 1, 2 * rr, 2 * rr);
                SelectClipRgn(dc, NULL);
                DeleteObject(clip);
            }
            else if (p->flag == 2)
            {
                HRGN clip = CreateRectRgn(x0, y0, x1, y1);
                SelectClipRgn(dc, clip);
                RoundRect(dc, x0, y0 - 2 * rr, x1 + 1, y1 + 1, 2 * rr, 2 * rr);
                SelectClipRgn(dc, NULL);
                DeleteObject(clip);
            }
            else
                RoundRect(dc, x0, y0, x1 + 1, y1 + 1, 2 * rr, 2 * rr);
            SelectObject(dc, op);
            SelectObject(dc, ob);
            DeleteObject(br);
        }
        else if (p->k == CO_LINE)
        {
            double x0 = p->x + ox, y0 = p->y + oy, x1 = p->x2 + ox, y1 = p->y2 + oy;
            if (p->w <= 1.5 * u && (y0 == y1 || x0 == x1))
            { /* a hairline on whole pixels: sharp, not a blurred 2 px grey */
                if (y0 == y1)
                {
                    int y = (int)floor(y0);
                    chv_fill(dc, (int)(x0 * S + 0.5), y * CHV_SS, (int)(x1 * S + 0.5), (y + 1) * CHV_SS, col);
                }
                else
                {
                    int x = (int)floor(x0);
                    chv_fill(dc, x * CHV_SS, (int)(y0 * S + 0.5), (x + 1) * CHV_SS, (int)(y1 * S + 0.5), col);
                }
                continue;
            }
            lb.lbStyle = BS_SOLID;
            lb.lbColor = col;
            lb.lbHatch = 0;
            pen = ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_FLAT, (DWORD)(p->w * S + 0.5), &lb, 0, NULL);
            op = SelectObject(dc, pen);
            MoveToEx(dc, (int)(x0 * S + 0.5), (int)(y0 * S + 0.5), NULL);
            LineTo(dc, (int)(x1 * S + 0.5), (int)(y1 * S + 0.5));
            SelectObject(dc, op);
            DeleteObject(pen);
        }
        else if (p->k == CO_DOT)
        {
            double cx = (p->x + ox) * S, cy = (p->y + oy) * S;
            op = SelectObject(dc, GetStockObject(NULL_PEN));
            if (p->h > 0)
            { /* the surface ring keeps the dot legible on a line */
                double r = (p->w + p->h) * S;
                br = CreateSolidBrush(cBg);
                ob = SelectObject(dc, br);
                Ellipse(dc, (int)(cx - r + 0.5), (int)(cy - r + 0.5), (int)(cx + r + 0.5) + 1, (int)(cy + r + 0.5) + 1);
                SelectObject(dc, ob);
                DeleteObject(br);
            }
            {
                double r = p->w * S;
                br = CreateSolidBrush(col);
                ob = SelectObject(dc, br);
                Ellipse(dc, (int)(cx - r + 0.5), (int)(cy - r + 0.5), (int)(cx + r + 0.5) + 1, (int)(cy + r + 0.5) + 1);
                SelectObject(dc, ob);
                DeleteObject(br);
            }
            SelectObject(dc, op);
        }
        else if (p->k == CO_WEDGE)
        {
            double cx = (p->x + ox) * S, cy = (p->y + oy) * S, r = p->w * S, R = r * 2;
            br = CreateSolidBrush(col);
            ob = SelectObject(dc, br);
            op = SelectObject(dc, GetStockObject(NULL_PEN));
            Pie(dc, (int)(cx - r + 0.5), (int)(cy - r + 0.5), (int)(cx + r + 0.5) + 1, (int)(cy + r + 0.5) + 1,
                (int)(cx + sin(p->x2) * R), (int)(cy - cos(p->x2) * R), (int)(cx + sin(p->y2) * R), (int)(cy - cos(p->y2) * R));
            SelectObject(dc, op);
            SelectObject(dc, ob);
            DeleteObject(br);
        }
        else if (p->k == CO_PATH && p->np >= 2)
        {
            POINT *pt = (POINT *)malloc((size_t)p->np * sizeof(POINT));
            double ymin = 1e300;
            for (int j = 0; j < p->np; j++)
            {
                pt[j].x = (LONG)((p->pts[2 * j] + ox) * S + 0.5);
                pt[j].y = (LONG)((p->pts[2 * j + 1] + oy) * S + 0.5);
                if (pt[j].y < ymin)
                    ymin = pt[j].y;
            }
            if (p->flag == 1)
            { /* the wash: the series colour fading out towards the baseline, clipped to the area under the line */
                HRGN rg = CreatePolygonRgn(pt, p->np, WINDING);
                TRIVERTEX v[2];
                GRADIENT_RECT gr = {0, 1};
                COLORREF a = chv_mix(cBg, col, dark ? 0.30 : 0.20), b = cBg;
                int xmin = pt[0].x, xmax = pt[0].x;
                for (int j = 1; j < p->np; j++)
                    xmin = pt[j].x < xmin ? pt[j].x : xmin, xmax = pt[j].x > xmax ? pt[j].x : xmax;
                SelectClipRgn(dc, rg);
                v[0].x = xmin, v[0].y = (LONG)ymin, v[0].Red = (COLOR16)(GetRValue(a) << 8), v[0].Green = (COLOR16)(GetGValue(a) << 8),
                v[0].Blue = (COLOR16)(GetBValue(a) << 8), v[0].Alpha = 0;
                v[1].x = xmax + 1, v[1].y = (LONG)((p->y2 + oy) * S + 0.5) + 1, v[1].Red = (COLOR16)(GetRValue(b) << 8),
                v[1].Green = (COLOR16)(GetGValue(b) << 8), v[1].Blue = (COLOR16)(GetBValue(b) << 8), v[1].Alpha = 0;
                GradientFill(dc, v, 2, &gr, 1, GRADIENT_FILL_RECT_V);
                SelectClipRgn(dc, NULL);
                DeleteObject(rg);
            }
            else
            {
                lb.lbStyle = BS_SOLID;
                lb.lbColor = col;
                lb.lbHatch = 0;
                pen = ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND | PS_JOIN_ROUND, (DWORD)(p->w * S + 0.5), &lb, 0, NULL);
                op = SelectObject(dc, pen);
                Polyline(dc, pt, p->np);
                SelectObject(dc, op);
                DeleteObject(pen);
            }
            free(pt);
        }
    }
}

/* The chart as a bitmap w pixels wide (the card with its padding included); *ph gets the height. scale: 1 for the
   chat, 2 for a saved picture. NULL on failure. */
static HBITMAP chv_render(const ChSpec *c, int w, double scale, int *ph)
{
    HDC sdc = GetDC(hChat), dc = CreateCompatibleDC(sdc);
    int dpi = GetDeviceCaps(sdc, LOGPIXELSY), dark = G.dark != 0, h, W, H;
    double u = dpi / 96.0 * scale, pad = 18 * u;
    ChvCtx cx;
    ChFont f;
    ChOps o;
    TEXTMETRICW tm;
    HBITMAP big = NULL, out = NULL;
    unsigned char *bb = NULL, *ob = NULL;
    HGDIOBJ old;
    cx.dc = dc;
    cx.fn = CreateFontW(-(int)(9 * dpi * scale / 72 + 0.5), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, FACE);
    cx.fb = CreateFontW(-(int)(11.5 * dpi * scale / 72 + 0.5), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, FACE);
    f.u = u;
    f.tw = chv_tw;
    f.ctx = &cx;
    old = SelectObject(dc, cx.fn);
    GetTextMetricsW(dc, &tm);
    f.lh = tm.tmHeight;
    SelectObject(dc, cx.fb);
    GetTextMetricsW(dc, &tm);
    f.bh = tm.tmHeight;
    SelectObject(dc, old);
    ch_layout(c, w - 2 * pad, &f, &o);
    W = w;
    H = (int)ceil(o.H + 2 * pad);
    h = H;
    if (W > 0 && H > 0 && (big = chv_dib(sdc, W * CHV_SS, H * CHV_SS, &bb)) != NULL && (out = chv_dib(sdc, W, H, &ob)) != NULL)
    {
        int bw = W * CHV_SS, bh = H * CHV_SS;
        double rr = 10 * u * CHV_SS;
        /* the card: the chat background with a hairline border and rounded corners */
        old = SelectObject(dc, big);
        chv_fill(dc, 0, 0, bw, bh, cBg);
        {
            HBRUSH b = CreateSolidBrush(dark ? chv_mix(cBg, cBorder, 0.55) : cBorder), b2 = CreateSolidBrush(cBg);
            HGDIOBJ ob2 = SelectObject(dc, b), op2 = SelectObject(dc, GetStockObject(NULL_PEN));
            int t = (int)(u * CHV_SS + 0.5);
            RoundRect(dc, 0, 0, bw + 1, bh + 1, (int)(2 * rr), (int)(2 * rr));
            SelectObject(dc, b2);
            RoundRect(dc, t, t, bw - t + 1, bh - t + 1, (int)(2 * (rr - t)), (int)(2 * (rr - t)));
            SelectObject(dc, op2);
            SelectObject(dc, ob2);
            DeleteObject(b);
            DeleteObject(b2);
        }
        chv_shapes(dc, &o, pad, pad, u, dark);
        GdiFlush();
        /* box filter CHV_SS x CHV_SS -> 1 */
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++)
            {
                unsigned s0 = 0, s1 = 0, s2 = 0;
                for (int j = 0; j < CHV_SS; j++)
                {
                    const unsigned char *q = bb + ((size_t)(y * CHV_SS + j) * bw + (size_t)x * CHV_SS) * 4;
                    for (int i = 0; i < CHV_SS; i++, q += 4)
                        s0 += q[0], s1 += q[1], s2 += q[2];
                }
                {
                    unsigned char *d = ob + ((size_t)y * W + x) * 4;
                    d[0] = (unsigned char)(s0 / (CHV_SS * CHV_SS));
                    d[1] = (unsigned char)(s1 / (CHV_SS * CHV_SS));
                    d[2] = (unsigned char)(s2 / (CHV_SS * CHV_SS));
                    d[3] = 255;
                }
            }
        /* text at 1x, ClearType on the final pixels */
        SelectObject(dc, out);
        SetBkMode(dc, TRANSPARENT);
        for (int i = 0; i < o.n; i++)
        {
            const ChOp *p = &o.op[i];
            wchar_t *t;
            SIZE sz = {0};
            int al = p->flag & 3, x;
            if (p->k != CO_TEXT)
                continue;
            t = w_from(p->t);
            SelectObject(dc, p->flag & CF_BIG ? cx.fb : cx.fn);
            GetTextExtentPoint32W(dc, t, (int)wcslen(t), &sz);
            x = (int)(p->x + pad + 0.5) - (al == 1 ? sz.cx / 2 : al == 2 ? sz.cx
                                                                         : 0);
            SetTextColor(dc, chv_color(p->role, dark));
            TextOutW(dc, x, (int)(p->y + pad + 0.5), t, (int)wcslen(t));
            free(t);
        }
        GdiFlush();
        SelectObject(dc, old);
    }
    if (big)
        DeleteObject(big);
    ch_ops_free(&o);
    DeleteObject(cx.fn);
    DeleteObject(cx.fb);
    DeleteDC(dc);
    ReleaseDC(hChat, sdc);
    *ph = h;
    return out;
}

/* PNG bytes of the chart; *n gets the size. NULL on failure. */
static unsigned char *chv_png(const ChSpec *c, int w, double scale, size_t *n, int *ph)
{
    HBITMAP hb = chv_render(c, w, scale, ph);
    unsigned char *r = NULL;
    IStream *st;
    HRESULT hc;
    *n = 0;
    if (!hb)
        return NULL;
    hc = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if ((st = hbm_png_stream(hb)) != NULL)
    {
        HGLOBAL g;
        STATSTG ss;
        if (SUCCEEDED(IStream_Stat(st, &ss, STATFLAG_NONAME)) && SUCCEEDED(GetHGlobalFromStream(st, &g)))
        {
            const void *d = GlobalLock(g);
            if (d)
            {
                *n = (size_t)ss.cbSize.QuadPart;
                r = (unsigned char *)malloc(*n);
                memcpy(r, d, *n);
                GlobalUnlock(g);
            }
        }
        IStream_Release(st);
    }
    if (SUCCEEDED(hc))
        CoUninitialize();
    DeleteObject(hb);
    return r;
}

/* recent pictures: a re-render (theme switch excluded) does not draw them again */
typedef struct
{
    unsigned long long key;
    unsigned char *png;
    size_t n;
    int w, h;
} ChvCache;
static ChvCache g_chv[24];
static int g_chv_next;
static unsigned long long chv_key(const char *s, size_t n, int w)
{
    unsigned long long h = 1469598103934665603ULL;
    for (size_t i = 0; i < n; i++)
        h = (h ^ (unsigned char)s[i]) * 1099511628211ULL;
    h ^= (unsigned long long)w * 0x9E3779B97F4A7C15ULL;
    h ^= (unsigned long long)(G.dark ? 1 : 2) << 60;
    {
        HDC dc = GetDC(hChat);
        h += (unsigned long long)GetDeviceCaps(dc, LOGPIXELSY) << 40;
        ReleaseDC(hChat, dc);
    }
    return h;
}

/* the picture at the insertion point (re_at, or the end); its offset, -1 on failure */
static LONG chv_insert(const unsigned char *png, size_t n, int w, int h, const char *alt)
{
    static const GUID iid_r2 = {0xC241F5E2, 0x7206, 0x11D8, {0xA2, 0xC7, 0x00, 0xA0, 0xD1, 0xD6, 0xC6, 0xB3}}; /* IID_ITextRange2 */
    ITextDocument *d = re_tdoc();
    ITextRange *r = NULL;
    ITextRange2 *r2 = NULL;
    IStream *st;
    CHARRANGE cr;
    HRESULT hr = E_FAIL;
    int dpi;
    HDC dc;
    if (!d || !(st = SHCreateMemStream(png, (UINT)n)))
        return -1;
    SendMessageW(hChat, EM_SETSEL, (WPARAM)re_at, (LPARAM)re_at); /* -1, -1 = the end */
    SendMessageW(hChat, EM_EXGETSEL, 0, (LPARAM)&cr);
    dc = GetDC(hChat);
    dpi = GetDeviceCaps(dc, LOGPIXELSX);
    ReleaseDC(hChat, dc);
    if (SUCCEEDED(d->lpVtbl->Range(d, cr.cpMin, cr.cpMin, &r)) && SUCCEEDED(r->lpVtbl->QueryInterface(r, &iid_r2, (void **)&r2)))
    {
        wchar_t *wa = w_from(alt && *alt ? alt : "chart");
        BSTR b = SysAllocString(wa);
        /* TOM refuses to change a read-only control (E_ACCESSDENIED): writable only for this call */
        SendMessageW(hChat, EM_SETREADONLY, FALSE, 0);
        hr = r2->lpVtbl->InsertImage(r2, MulDiv(w, 2540, dpi), MulDiv(h, 2540, dpi), 0, TA_BOTTOM, b, st);
        SendMessageW(hChat, EM_SETREADONLY, TRUE, 0);
        SysFreeString(b);
        free(wa);
    }
    if (r2)
        r2->lpVtbl->Release(r2);
    if (r)
        r->lpVtbl->Release(r);
    IStream_Release(st);
    if (SUCCEEDED(hr) && re_at >= 0)
        re_at++;
    return SUCCEEDED(hr) ? cr.cpMin : -1;
}

/* a small link under the picture (Copy data / Save image) */
static void chv_link(const char *txt, int blk, int act)
{
    int sv = re_pt;
    re_pt = 9;
    re_track = 1;
    re_add(txt, strlen(txt), cDim, CFE_UNDERLINE, FACE);
    re_track = 0;
    re_pt = sv;
    link_new(re_s, re_e, blk, act);
}

/* A ```chart block (closed fence). Shows the picture, or the code with the reason when it cannot be drawn. */
static void chart_block(const char *code, size_t n)
{
    ChSpec c;
    char err[160];
    int w, id;
    LONG cp;
    if (!ch_parse(code, n, &c, err, sizeof err))
    {
        char note[220];
        code_block("chart", code, n);
        snprintf(note, sizeof note, "Chart not drawn: %s", err);
        re_add(note, strlen(note), cDim, CFE_ITALIC, FACE);
        re_nl();
        return;
    }
    {
        HDC dc = GetDC(hChat);
        int dpi = GetDeviceCaps(dc, LOGPIXELSY);
        ReleaseDC(hChat, dc);
        w = g_colw - 24;
        if (w > MulDiv(720, dpi, 96))
            w = MulDiv(720, dpi, 96);
        if (w < MulDiv(260, dpi, 96))
            w = MulDiv(260, dpi, 96);
    }
    {
        unsigned long long key = chv_key(code, n, w);
        ChvCache *e = NULL;
        for (int i = 0; i < (int)(sizeof g_chv / sizeof g_chv[0]); i++)
            if (g_chv[i].png && g_chv[i].key == key)
                e = &g_chv[i];
        if (!e)
        {
            size_t pn;
            int h;
            unsigned char *png = chv_png(&c, w, 1, &pn, &h);
            if (png)
            {
                e = &g_chv[g_chv_next];
                g_chv_next = (g_chv_next + 1) % (int)(sizeof g_chv / sizeof g_chv[0]);
                free(e->png);
                e->key = key, e->png = png, e->n = pn, e->w = w, e->h = h;
            }
        }
        if (!e || (cp = chv_insert(e->png, e->n, e->w, e->h, c.title)) < 0)
        { /* no picture (TOM or WIC missing): the code, never nothing */
            ch_free(&c);
            code_block("chart", code, n);
            return;
        }
    }
    ch_free(&c);
    re_nl();
    { /* single line spacing for the picture's paragraph: the chat's 1.2 lines (render_all) would put a fifth of
         its height above it; the paragraph after it keeps the chat's spacing */
        PARAFORMAT2 pf;
        memset(&pf, 0, sizeof pf);
        pf.cbSize = sizeof pf;
        pf.dwMask = PFM_LINESPACING;
        pf.bLineSpacingRule = 0;
        SendMessageW(hChat, EM_SETSEL, (WPARAM)cp, (LPARAM)(cp + 1));
        SendMessageW(hChat, EM_SETPARAFORMAT, 0, (LPARAM)&pf);
    }
    /* the data and a picture of it: Copy (act 0) and Download (act 1) of a code block named "chart" */
    if (nblk == capblk)
    {
        capblk = capblk ? capblk * 2 : 8;
        blks = (CodeBlk *)realloc(blks, (size_t)capblk * sizeof(CodeBlk));
    }
    id = nblk++;
    blks[id].text = xstrndup(code, n);
    strcpy(blks[id].lang, "chart");
    chv_link("Copy data", id, 0);
    re_add("   ", 3, cDim, 0, FACE);
    chv_link("Save image", id, 1);
    re_nl();
}

/* Save image: the chart drawn again at twice the size */
static void chart_save(int b)
{
    wchar_t f[MAX_PATH] = L"chart.png";
    OPENFILENAMEW o;
    char *txt;
    ChSpec c;
    char err[160];
    if (b < 0 || b >= nblk)
        return;
    txt = xstrdup(blks[b].text); /* the dialog pumps messages: a render_all meanwhile frees or shifts blks */
    memset(&o, 0, sizeof o);
    o.lStructSize = sizeof o;
    o.hwndOwner = owner_wnd();
    o.lpstrFile = f;
    o.nMaxFile = MAX_PATH;
    o.lpstrFilter = L"PNG image\0*.png\0";
    o.lpstrDefExt = L"png";
    o.Flags = OFN_OVERWRITEPROMPT;
    if (GetSaveFileNameW(&o) && ch_parse(txt, strlen(txt), &c, err, sizeof err))
    {
        HDC dc = GetDC(hChat);
        int dpi = GetDeviceCaps(dc, LOGPIXELSY), h, w;
        size_t n;
        unsigned char *png;
        ReleaseDC(hChat, dc);
        w = g_colw - 24;
        if (w > MulDiv(720, dpi, 96))
            w = MulDiv(720, dpi, 96);
        if (w < MulDiv(260, dpi, 96))
            w = MulDiv(260, dpi, 96);
        png = chv_png(&c, w * 2, 2, &n, &h);
        if (png && write_file(f, (const char *)png, n))
            set_status("Chart saved");
        else
            set_status("Could not write file");
        free(png);
        ch_free(&c);
    }
    free(txt);
}

#endif /* LLAMAC_CHARTVIEW_H */
