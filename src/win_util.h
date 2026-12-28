/* win_util.h - Win32 helpers: UTF-8/UTF-16, file IO, base64 */
#ifndef LLAMAC_WIN_UTIL_H
#define LLAMAC_WIN_UTIL_H

/* ---------- helpers ---------- */
static wchar_t *w_from(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = (wchar_t *)malloc((size_t)n * 2);
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}
static char *u_from(const wchar_t *w)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    char *s = (char *)malloc((size_t)n);
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL);
    return s;
}
static char *get_text(HWND h)
{
    int n = GetWindowTextLengthW(h);
    wchar_t *w = (wchar_t *)malloc((size_t)(n + 1) * 2);
    GetWindowTextW(h, w, n + 1);
    char *u = u_from(w);
    free(w);
    return u;
}
/* a main-window control by id; the composer controls live in the copilot panel while it hosts them */
static HWND B(int id)
{
    HWND w = GetDlgItem(hMain, id);
    if (!w && hPanel)
        w = GetDlgItem(hPanel, id);
    return w;
}
/* owner for dialogs and menus opened from the composer or the chat view: the copilot panel while it shows them */
static HWND owner_wnd(void) { return (g_cp_on && hPanel && IsWindowVisible(hPanel)) ? hPanel : hMain; }
static void set_status(const char *s)
{
    wchar_t *w = w_from(s);
    SetWindowTextW(hStatus, w);
    free(w);
}
/* text, attachments or the working state changed: look at the Send button once the current message is handled (a
   queued message goes through the input box: updating at once would switch the layout back and forth) */
static void send_btn_kick(void) { PostMessageW(hMain, WM_APP_SENDST, 0, 0); }
static long long now_ms(void) { return (long long)time(NULL) * 1000; }
/* the whole file, NUL-terminated; NULL when it cannot be opened or read, there is no memory, or it is larger than
   max bytes - then *len is its size (> max), so the caller can tell "too large" from "unreadable" (*len 0) */
static unsigned char *read_file_max(const wchar_t *path, size_t *len, unsigned long long max)
{
    HANDLE f = CreateFileW(path, GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, 0, NULL);
    LARGE_INTEGER sz;
    unsigned char *b;
    size_t total = 0;
    *len = 0;
    if (f == INVALID_HANDLE_VALUE)
        return NULL;
    if (!GetFileSizeEx(f, &sz) || sz.QuadPart < 0)
    { /* not a disk file (a device, a pipe): its size is unknown */
        CloseHandle(f);
        return NULL;
    }
    if ((unsigned long long)sz.QuadPart > max)
    {
        *len = (size_t)sz.QuadPart;
        CloseHandle(f);
        return NULL;
    }
    b = (unsigned char *)malloc((size_t)sz.QuadPart + 1);
    if (!b)
    {
        CloseHandle(f);
        return NULL;
    }
    while (total < (size_t)sz.QuadPart)
    { /* ReadFile takes a DWORD: read large files in parts */
        size_t want = (size_t)sz.QuadPart - total;
        DWORD got = 0;
        if (want > 0x40000000)
            want = 0x40000000;
        if (!ReadFile(f, b + total, (DWORD)want, &got, NULL) || !got)
            break;
        total += got;
    }
    CloseHandle(f);
    b[total] = 0;
    *len = total;
    return b;
}
static unsigned char *read_file(const wchar_t *path, size_t *len) { return read_file_max(path, len, 100ULL * 1024 * 1024); }
static int write_file(const wchar_t *path, const char *d, size_t len)
{
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE)
        return 0;
    DWORD w = 0;
    BOOL ok = WriteFile(f, d, (DWORD)len, &w, NULL);
    CloseHandle(f);
    return ok && w == len;
}
/* write <path>.tmp, then replace <path>: a crash or full disk never leaves a half-written file */
static int write_atomic(const wchar_t *path, const char *d, size_t n)
{
    wchar_t tmp[MAX_PATH + 8];
    int tn = _snwprintf(tmp, MAX_PATH + 8, L"%ls.tmp", path);
    if (tn < 0 || tn >= MAX_PATH + 8)
        return 0; /* a cut name would be another file */
    if (!write_file(tmp, d, n))
    {
        DeleteFileW(tmp);
        return 0;
    }
    if (MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return 1;
    DeleteFileW(tmp);
    return 0;
}
/* the path of a file next to llamac.exe -> p (MAX_PATH); 1 when that file exists, 0 when not (p is still set), -1 when
   the path does not fit (p is not usable) */
static int beside_exe(const wchar_t *name, wchar_t *p)
{
    DWORD n = GetModuleFileNameW(NULL, p, MAX_PATH), a;
    wchar_t *s = n && n < MAX_PATH ? wcsrchr(p, L'\\') : NULL;
    if (!s || (size_t)(s - p) + wcslen(name) + 2 > MAX_PATH)
        return -1;
    wcscpy(s + 1, name);
    a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
/* starts such a program with its own folder as the current one; 1 = started */
static int start_beside(HWND owner, const wchar_t *exe)
{
    wchar_t dir[MAX_PATH];
    wcscpy(dir, exe);
    *wcsrchr(dir, L'\\') = 0;
    return (INT_PTR)ShellExecuteW(owner, L"open", exe, NULL, dir, SW_SHOWNORMAL) > 32;
}
static char *b64(const unsigned char *d, size_t len)
{
    DWORD n = 0;
    CryptBinaryToStringA(d, (DWORD)len, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, NULL, &n);
    char *s = (char *)malloc(n + 1);
    CryptBinaryToStringA(d, (DWORD)len, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, s, &n);
    s[n] = 0;
    return s;
}
/* HBITMAP -> PNG (WIC) in a new memory stream, NULL on failure. COM must be initialised on the calling thread.
   Used by the paste / screenshot data URLs (attachments.h) and the chart pictures (chartview.h). */
static IStream *hbm_png_stream(HBITMAP hb)
{
    IWICImagingFactory *fac = NULL;
    IWICBitmap *bmp = NULL;
    IWICBitmapEncoder *enc = NULL;
    IWICBitmapFrameEncode *frm = NULL;
    IPropertyBag2 *props = NULL;
    IStream *st = NULL;
    int ok = hb && SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&fac)) &&
             SUCCEEDED(IWICImagingFactory_CreateBitmapFromHBITMAP(fac, hb, NULL, WICBitmapIgnoreAlpha, &bmp)) &&
             SUCCEEDED(CreateStreamOnHGlobal(NULL, TRUE, &st)) &&
             SUCCEEDED(IWICImagingFactory_CreateEncoder(fac, &GUID_ContainerFormatPng, NULL, &enc)) &&
             SUCCEEDED(IWICBitmapEncoder_Initialize(enc, st, WICBitmapEncoderNoCache)) &&
             SUCCEEDED(IWICBitmapEncoder_CreateNewFrame(enc, &frm, &props)) &&
             SUCCEEDED(IWICBitmapFrameEncode_Initialize(frm, props)) &&
             SUCCEEDED(IWICBitmapFrameEncode_WriteSource(frm, (IWICBitmapSource *)bmp, NULL)) &&
             SUCCEEDED(IWICBitmapFrameEncode_Commit(frm)) && SUCCEEDED(IWICBitmapEncoder_Commit(enc));
    if (props)
        IPropertyBag2_Release(props);
    if (frm)
        IWICBitmapFrameEncode_Release(frm);
    if (enc)
        IWICBitmapEncoder_Release(enc);
    if (bmp)
        IWICBitmap_Release(bmp);
    if (fac)
        IWICImagingFactory_Release(fac);
    if (!ok && st)
    {
        IStream_Release(st);
        st = NULL;
    }
    return st;
}

#endif /* LLAMAC_WIN_UTIL_H */
