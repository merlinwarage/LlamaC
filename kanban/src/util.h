/* util.h - small helpers shared by every module (strings, time, UTF-8 <-> UTF-16) */
#ifndef KANBAN_UTIL_H
#define KANBAN_UTIL_H

#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Timestamps are "YYYY-MM-DD HH:MM:SS" local time; 32 bytes leaves room for anything a client sends. */
#define TS_LEN 32

static __inline char *xstrdup(const char *s)
{
    size_t n = strlen(s ? s : "") + 1;
    char *r = (char *)malloc(n);
    if (!r) abort();
    memcpy(r, s ? s : "", n);
    return r;
}

static __inline void *xrealloc(void *p, size_t n)
{
    void *r = realloc(p, n ? n : 1);
    if (!r) abort();
    return r;
}

/* Bounded copy that always terminates (strings from the file or an MCP client may be any length). */
static __inline void scopy(char *dst, size_t cap, const char *src)
{
    size_t n = strlen(src ? src : "");
    if (n >= cap) n = cap - 1;
    memcpy(dst, src ? src : "", n);
    dst[n] = 0;
}

static __inline void now_str(char *out, size_t n)
{
    SYSTEMTIME t;
    GetLocalTime(&t);
    _snprintf(out, n, "%04d-%02d-%02d %02d:%02d:%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    out[n - 1] = 0;
}

/* malloc'd UTF-16 copy of a UTF-8 string */
static __inline wchar_t *u8to16(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s ? s : "", -1, NULL, 0);
    wchar_t *w = (wchar_t *)xrealloc(NULL, sizeof(wchar_t) * (n > 0 ? n : 1));
    if (n <= 0 || !MultiByteToWideChar(CP_UTF8, 0, s ? s : "", -1, w, n)) w[0] = 0;
    return w;
}

/* malloc'd UTF-8 copy of a UTF-16 string */
static __inline char *u16to8(const wchar_t *w)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, w ? w : L"", -1, NULL, 0, NULL, NULL);
    char *s = (char *)xrealloc(NULL, n > 0 ? n : 1);
    if (n <= 0 || !WideCharToMultiByte(CP_UTF8, 0, w ? w : L"", -1, s, n, NULL, NULL)) s[0] = 0;
    return s;
}

#endif
