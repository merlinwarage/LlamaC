/* gfx.h - a 32-bit DIB back buffer with anti-aliased shapes (rounded rects, soft shadows, lines, circles).
   Shapes are drawn straight into the pixels; text is drawn with GDI on the same DC. Coordinates are pixels. */
#ifndef KANBAN_GFX_H
#define KANBAN_GFX_H

#include "util.h"

typedef struct Surf {
    HDC dc;
    HBITMAP bm;
    HGDIOBJ old;
    DWORD *px; /* top-down rows, 0x00RRGGBB */
    int w, h, st; /* st = row stride in pixels (the buffer can be wider than w) */
    RECT clip; /* shapes and text are clipped to it */
} Surf;

void surf_resize(Surf *s, HDC ref, int w, int h); /* keeps the buffer when it is big enough */
void surf_free(Surf *s);
void surf_clip(Surf *s, const RECT *r);           /* NULL = whole surface */

COLORREF mix(COLORREF a, COLORREF b, float t);    /* t = 0 -> a, 1 -> b */
COLORREF shade(COLORREF c, int d);                /* lighter (d > 0) or darker */

void fill_rect(Surf *s, float x0, float y0, float x1, float y1, COLORREF c, float alpha);
void fill_rrect(Surf *s, float x0, float y0, float x1, float y1, float rad, COLORREF c, float alpha);
/* a filled rounded rect with a 1px border (border == fill for none) */
void box(Surf *s, float x0, float y0, float x1, float y1, float rad, COLORREF fill, COLORREF border);
/* soft drop shadow under a rounded rect: blur radius and y offset in pixels */
void shadow(Surf *s, float x0, float y0, float x1, float y1, float rad, float blur, float oy, float alpha);
void line_aa(Surf *s, float x0, float y0, float x1, float y1, float width, COLORREF c, float alpha);
void circle(Surf *s, float cx, float cy, float r, COLORREF c, float alpha);

/* An icon drawn with the same shapes (the app has no resource file). size in pixels. */
HICON make_app_icon(int size, COLORREF accent);

#endif
