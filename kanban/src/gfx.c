/* gfx.c - anti-aliased shapes on a DIB section (see gfx.h). Every shape uses a signed distance function: coverage of
   a pixel = how far its centre is inside the edge, clamped to one pixel. Interiors take a fast path. */
#include "gfx.h"
#include <math.h>

#define CLAMP01(v) ((v) < 0.f ? 0.f : (v) > 1.f ? 1.f : (v))

void surf_resize(Surf *s, HDC ref, int w, int h)
{
    BITMAPINFO bi;
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (s->dc && s->w >= w && s->h >= h) { s->w = w; s->h = h; surf_clip(s, NULL); return; }
    surf_free(s);
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h; /* top-down */
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    s->dc = CreateCompatibleDC(ref);
    s->bm = CreateDIBSection(ref, &bi, DIB_RGB_COLORS, (void **)&s->px, NULL, 0);
    s->old = SelectObject(s->dc, s->bm);
    s->w = s->st = w;
    s->h = h;
    SetBkMode(s->dc, TRANSPARENT);
    surf_clip(s, NULL);
}

void surf_free(Surf *s)
{
    if (s->dc) {
        SelectObject(s->dc, s->old);
        DeleteObject(s->bm);
        DeleteDC(s->dc);
    }
    memset(s, 0, sizeof *s);
}

static int stride(const Surf *s) { return s->st; }

void surf_clip(Surf *s, const RECT *r)
{
    RECT full = { 0, 0, s->w, s->h };
    if (r) IntersectRect(&s->clip, r, &full);
    else s->clip = full;
    if (s->dc) {
        HRGN rg = CreateRectRgnIndirect(&s->clip);
        SelectClipRgn(s->dc, rg);
        DeleteObject(rg);
    }
}

COLORREF mix(COLORREF a, COLORREF b, float t)
{
    t = CLAMP01(t);
    return RGB((int)(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * t + .5f),
               (int)(GetGValue(a) + (GetGValue(b) - GetGValue(a)) * t + .5f),
               (int)(GetBValue(a) + (GetBValue(b) - GetBValue(a)) * t + .5f));
}

COLORREF shade(COLORREF c, int d)
{
    int r = GetRValue(c) + d, g = GetGValue(c) + d, b = GetBValue(c) + d;
    r = r < 0 ? 0 : r > 255 ? 255 : r;
    g = g < 0 ? 0 : g > 255 ? 255 : g;
    b = b < 0 ? 0 : b > 255 ? 255 : b;
    return RGB(r, g, b);
}

static __inline void blend(DWORD *p, COLORREF c, float a)
{
    DWORD d = *p;
    int ia = (int)(a * 256.f + .5f), na;
    if (ia <= 0) return;
    if (ia >= 256) { *p = ((DWORD)GetRValue(c) << 16) | ((DWORD)GetGValue(c) << 8) | GetBValue(c); return; }
    na = 256 - ia;
    *p = ((((d >> 16) & 255) * na + GetRValue(c) * ia) >> 8) << 16 |
         ((((d >> 8) & 255) * na + GetGValue(c) * ia) >> 8) << 8 |
         (((d & 255) * na + GetBValue(c) * ia) >> 8);
}

/* pixel bounds of [x0,x1) x [y0,y1) grown by m, clipped */
static int span(const Surf *s, float x0, float y0, float x1, float y1, float m, int *ix0, int *iy0, int *ix1, int *iy1)
{
    *ix0 = (int)floorf(x0 - m);
    *iy0 = (int)floorf(y0 - m);
    *ix1 = (int)ceilf(x1 + m);
    *iy1 = (int)ceilf(y1 + m);
    if (*ix0 < s->clip.left) *ix0 = s->clip.left;
    if (*iy0 < s->clip.top) *iy0 = s->clip.top;
    if (*ix1 > s->clip.right) *ix1 = s->clip.right;
    if (*iy1 > s->clip.bottom) *iy1 = s->clip.bottom;
    GdiFlush(); /* pending GDI text must land before we touch the pixels */
    return *ix0 < *ix1 && *iy0 < *iy1;
}

static __inline float rr_dist(float px, float py, float cx, float cy, float hw, float hh, float r)
{
    float qx = fabsf(px - cx) - (hw - r), qy = fabsf(py - cy) - (hh - r);
    float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0, in = qx > qy ? qx : qy;
    return sqrtf(ox * ox + oy * oy) + (in < 0 ? in : 0) - r;
}

void fill_rect(Surf *s, float x0, float y0, float x1, float y1, COLORREF c, float alpha)
{
    fill_rrect(s, x0, y0, x1, y1, 0, c, alpha);
}

void fill_rrect(Surf *s, float x0, float y0, float x1, float y1, float rad, COLORREF c, float alpha)
{
    int ix0, iy0, ix1, iy1, x, y, st;
    float cx = (x0 + x1) * .5f, cy = (y0 + y1) * .5f, hw = (x1 - x0) * .5f, hh = (y1 - y0) * .5f;
    if (hw <= 0 || hh <= 0 || alpha <= 0) return;
    if (rad > hw) rad = hw;
    if (rad > hh) rad = hh;
    if (!span(s, x0, y0, x1, y1, 1, &ix0, &iy0, &ix1, &iy1)) return;
    st = stride(s);
    for (y = iy0; y < iy1; y++) {
        DWORD *row = s->px + (size_t)y * st;
        float fy = y + .5f;
        int straight = fy > y0 + rad + 1 && fy < y1 - rad - 1 && fy > y0 + 1 && fy < y1 - 1;
        for (x = ix0; x < ix1; x++) {
            float fx = x + .5f, cov;
            if (fx > x0 + 1 && fx < x1 - 1 && (straight || (fx > x0 + rad + 1 && fx < x1 - rad - 1 && fy > y0 + 1 && fy < y1 - 1)))
                cov = 1;
            else
                cov = CLAMP01(.5f - rr_dist(fx, fy, cx, cy, hw, hh, rad));
            if (cov > 0) blend(row + x, c, cov * alpha);
        }
    }
}

void box(Surf *s, float x0, float y0, float x1, float y1, float rad, COLORREF fill, COLORREF border)
{
    if (border == fill) { fill_rrect(s, x0, y0, x1, y1, rad, fill, 1); return; }
    fill_rrect(s, x0, y0, x1, y1, rad, border, 1);
    fill_rrect(s, x0 + 1, y0 + 1, x1 - 1, y1 - 1, rad > 1 ? rad - 1 : 0, fill, 1);
}

void shadow(Surf *s, float x0, float y0, float x1, float y1, float rad, float blur, float oy, float alpha)
{
    int ix0, iy0, ix1, iy1, x, y, st;
    float sy0 = y0 + oy, sy1 = y1 + oy;
    float cx = (x0 + x1) * .5f, cy = (sy0 + sy1) * .5f, hw = (x1 - x0) * .5f, hh = (sy1 - sy0) * .5f;
    if (blur < 1) blur = 1;
    if (!span(s, x0, sy0, x1, sy1, blur, &ix0, &iy0, &ix1, &iy1)) return;
    st = stride(s);
    for (y = iy0; y < iy1; y++) {
        DWORD *row = s->px + (size_t)y * st;
        float fy = y + .5f;
        for (x = ix0; x < ix1; x++) {
            float fx = x + .5f, d, t;
            /* the opaque card covers this pixel anyway */
            if (fx > x0 + 2 && fx < x1 - 2 && fy > y0 + rad && fy < y1 - rad) continue;
            d = rr_dist(fx, fy, cx, cy, hw, hh, rad);
            if (d >= blur) continue;
            t = CLAMP01((d + blur * .35f) / (blur * 1.35f));
            t = 1 - t;
            blend(row + x, RGB(0, 0, 0), alpha * t * t);
        }
    }
}

void line_aa(Surf *s, float x0, float y0, float x1, float y1, float width, COLORREF c, float alpha)
{
    int ix0, iy0, ix1, iy1, x, y, st;
    float dx = x1 - x0, dy = y1 - y0, len2 = dx * dx + dy * dy, hw = width * .5f;
    if (!span(s, min(x0, x1), min(y0, y1), max(x0, x1), max(y0, y1), hw + 1, &ix0, &iy0, &ix1, &iy1)) return;
    st = stride(s);
    for (y = iy0; y < iy1; y++)
        for (x = ix0; x < ix1; x++) {
            float px = x + .5f - x0, py = y + .5f - y0, h = len2 > 0 ? (px * dx + py * dy) / len2 : 0, ex, ey, d;
            h = CLAMP01(h);
            ex = px - dx * h;
            ey = py - dy * h;
            d = sqrtf(ex * ex + ey * ey) - hw;
            if (d < .5f) blend(s->px + (size_t)y * st + x, c, alpha * CLAMP01(.5f - d));
        }
}

void circle(Surf *s, float cx, float cy, float r, COLORREF c, float alpha)
{
    fill_rrect(s, cx - r, cy - r, cx + r, cy + r, r, c, alpha);
}

HICON make_app_icon(int size, COLORREF accent)
{
    Surf s;
    HDC screen = GetDC(NULL);
    ICONINFO ii;
    HBITMAP mask;
    HICON ic;
    float k = size / 32.f;
    int i, st;
    memset(&s, 0, sizeof s);
    surf_resize(&s, screen, size, size);
    memset(s.px, 0, (size_t)stride(&s) * size * 4);
    box(&s, 1 * k, 1 * k, 31 * k, 31 * k, 7 * k, accent, accent);
    /* three columns of cards */
    fill_rrect(&s, 7 * k, 8 * k, 12 * k, 24 * k, 1.5f * k, RGB(255, 255, 255), 1);
    fill_rrect(&s, 13.5f * k, 8 * k, 18.5f * k, 19 * k, 1.5f * k, RGB(255, 255, 255), .85f);
    fill_rrect(&s, 20 * k, 8 * k, 25 * k, 14 * k, 1.5f * k, RGB(255, 255, 255), .7f);
    /* alpha from coverage: anything not black belongs to the badge */
    st = stride(&s);
    for (i = 0; i < size * size; i++) {
        DWORD *p = s.px + (size_t)(i / size) * st + i % size;
        float x = (i % size) + .5f, y = (i / size) + .5f;
        float a = CLAMP01(.5f - rr_dist(x, y, 16 * k, 16 * k, 15 * k, 15 * k, 7 * k));
        int ia = (int)(a * 255);
        /* premultiplied colours: scale the pixel by its alpha */
        *p = ((DWORD)ia << 24) | ((((*p >> 16) & 255) * ia / 255) << 16) | ((((*p >> 8) & 255) * ia / 255) << 8) | ((*p & 255) * ia / 255);
    }
    mask = CreateBitmap(size, size, 1, 1, NULL);
    ii.fIcon = TRUE;
    ii.xHotspot = ii.yHotspot = 0;
    ii.hbmMask = mask;
    ii.hbmColor = s.bm;
    SelectObject(s.dc, s.old); /* a bitmap must not be selected while it becomes an icon */
    ic = CreateIconIndirect(&ii);
    SelectObject(s.dc, s.bm);
    DeleteObject(mask);
    surf_free(&s);
    ReleaseDC(NULL, screen);
    return ic;
}
