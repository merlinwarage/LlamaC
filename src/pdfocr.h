/* pdfocr.h - text of scanned PDFs (pages that are pictures): Windows' own PDF renderer and OCR, through their COM
   interfaces. No third-party code. Needs Windows 10+ with an OCR language installed (Settings > Time & language).
   Standalone: needs only windows.h before it. Any thread. */
#ifndef LLAMAC_PDFOCR_H
#define LLAMAC_PDFOCR_H

#include <roapi.h>
#include <asyncinfo.h>
#include <winstring.h>
#include <shcore.h>
#include <shlwapi.h>
#pragma warning(push, 0) /* the generated WinRT headers are not /W3 clean */
#include <windows.storage.streams.h>
#include <windows.data.pdf.h>
#include <windows.graphics.imaging.h>
#include <windows.media.ocr.h>
#include <windows.globalization.h>
#pragma warning(pop)
#pragma comment(lib, "runtimeobject.lib")
#pragma comment(lib, "shcore.lib")
#pragma comment(lib, "shlwapi.lib")

#define OCR_PAGE_WAIT_MS 60000

/* interface ids (the headers declare them without a definition to link) */
static const GUID OCR_IID_STREAM = {0x905a0fe1, 0xbc53, 0x11df, {0x8c, 0x49, 0x00, 0x1e, 0x4f, 0xc6, 0x86, 0xda}};
static const GUID OCR_IID_PDFSTATICS = {0x433a0b5f, 0xc007, 0x4788, {0x90, 0xf2, 0x08, 0x14, 0x3d, 0x92, 0x25, 0x99}};
static const GUID OCR_IID_DECSTATICS = {0x438ccb26, 0xbcef, 0x4e95, {0xba, 0xd6, 0x23, 0xa8, 0x22, 0xe5, 0x8d, 0x01}};
static const GUID OCR_IID_FRAMESB = {0xfe287c9a, 0x420c, 0x4963, {0x87, 0xad, 0x69, 0x14, 0x36, 0xe0, 0x83, 0x83}};
static const GUID OCR_IID_OCRSTATICS = {0x5bffa85a, 0x3384, 0x3540, {0x99, 0x40, 0x69, 0x91, 0x20, 0xd4, 0x28, 0xa8}};
static const GUID OCR_IID_LANGFACTORY = {0x9b0252ac, 0x0c27, 0x44f8, {0xb7, 0x92, 0x97, 0x93, 0xfb, 0x66, 0xc6, 0x3e}};
static const GUID OCR_IID_ASYNCINFO = {0x00000036, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};

#define OCR_REL(p)                                   \
    do                                               \
    {                                                \
        if (p)                                       \
            ((IUnknown *)(p))->lpVtbl->Release((IUnknown *)(p)); \
        (p) = NULL;                                  \
    } while (0)

/* waits for an IAsyncAction / IAsyncOperation; 1 = completed */
static int ocr_wait(void *op, volatile LONG *cancel)
{
    IAsyncInfo *info = NULL;
    AsyncStatus st = Started;
    DWORD t0 = GetTickCount();
    if (!op || FAILED(((IUnknown *)op)->lpVtbl->QueryInterface((IUnknown *)op, &OCR_IID_ASYNCINFO, (void **)&info)))
        return 0;
    while (SUCCEEDED(info->lpVtbl->get_Status(info, &st)) && st == Started)
    {
        if ((cancel && *cancel) || GetTickCount() - t0 > OCR_PAGE_WAIT_MS)
        {
            info->lpVtbl->Cancel(info);
            break;
        }
        Sleep(5);
    }
    OCR_REL(info);
    return st == Completed;
}
static void *ocr_factory(const wchar_t *cls, const GUID *iid)
{
    HSTRING h = NULL;
    void *p = NULL;
    if (FAILED(WindowsCreateString(cls, (UINT32)wcslen(cls), &h)))
        return NULL;
    if (FAILED(RoGetActivationFactory(h, iid, &p)))
        p = NULL;
    WindowsDeleteString(h);
    return p;
}
/* an engine for `lang` ("hu", "en-US"), or with "" for the user's languages; *other = 1: lang is not installed, the
   user's languages are used */
static __x_ABI_CWindows_CMedia_COcr_CIOcrEngine *ocr_engine(const wchar_t *lang, int *other)
{
    __x_ABI_CWindows_CMedia_COcr_CIOcrEngineStatics *st = ocr_factory(L"Windows.Media.Ocr.OcrEngine", &OCR_IID_OCRSTATICS);
    __x_ABI_CWindows_CMedia_COcr_CIOcrEngine *e = NULL;
    if (!st)
        return NULL;
    if (lang && *lang)
    {
        __x_ABI_CWindows_CGlobalization_CILanguageFactory *lf = ocr_factory(L"Windows.Globalization.Language", &OCR_IID_LANGFACTORY);
        __x_ABI_CWindows_CGlobalization_CILanguage *l = NULL;
        HSTRING h = NULL;
        if (lf && SUCCEEDED(WindowsCreateString(lang, (UINT32)wcslen(lang), &h)) && SUCCEEDED(lf->lpVtbl->CreateLanguage(lf, h, &l)))
            st->lpVtbl->TryCreateFromLanguage(st, l, &e);
        WindowsDeleteString(h);
        OCR_REL(l);
        OCR_REL(lf);
    }
    if (!e)
    {
        *other = lang && *lang;
        st->lpVtbl->TryCreateFromUserProfileLanguages(st, &e);
    }
    OCR_REL(st);
    return e;
}
/* the lines of one rendered page (a picture in the stream), appended to out with CRLF-free "\n" ends */
static int ocr_picture(__x_ABI_CWindows_CStorage_CStreams_CIRandomAccessStream *pic,
                       __x_ABI_CWindows_CGraphics_CImaging_CIBitmapDecoderStatics *decs,
                       __x_ABI_CWindows_CMedia_COcr_CIOcrEngine *eng, wchar_t **out, size_t *n, size_t *cap, volatile LONG *cancel)
{
    __FIAsyncOperation_1_Windows__CGraphics__CImaging__CBitmapDecoder *dop = NULL;
    __x_ABI_CWindows_CGraphics_CImaging_CIBitmapDecoder *dec = NULL;
    __x_ABI_CWindows_CGraphics_CImaging_CIBitmapFrameWithSoftwareBitmap *fr = NULL;
    __FIAsyncOperation_1_Windows__CGraphics__CImaging__CSoftwareBitmap *bop = NULL;
    __x_ABI_CWindows_CGraphics_CImaging_CISoftwareBitmap *bmp = NULL;
    __FIAsyncOperation_1_Windows__CMedia__COcr__COcrResult *rop = NULL;
    __x_ABI_CWindows_CMedia_COcr_CIOcrResult *res = NULL;
    __FIVectorView_1_Windows__CMedia__COcr__COcrLine *lines = NULL;
    unsigned count = 0;
    int ok = 0;
    pic->lpVtbl->Seek(pic, 0);
    if (FAILED(decs->lpVtbl->CreateAsync(decs, pic, &dop)) || !ocr_wait(dop, cancel) || FAILED(dop->lpVtbl->GetResults(dop, &dec)))
        goto done;
    if (FAILED(dec->lpVtbl->QueryInterface(dec, &OCR_IID_FRAMESB, (void **)&fr)) ||
        FAILED(fr->lpVtbl->GetSoftwareBitmapAsync(fr, &bop)) || !ocr_wait(bop, cancel) || FAILED(bop->lpVtbl->GetResults(bop, &bmp)))
        goto done;
    if (FAILED(eng->lpVtbl->RecognizeAsync(eng, bmp, &rop)) || !ocr_wait(rop, cancel) || FAILED(rop->lpVtbl->GetResults(rop, &res)))
        goto done;
    if (FAILED(res->lpVtbl->get_Lines(res, &lines)) || FAILED(lines->lpVtbl->get_Size(lines, &count)))
        goto done;
    ok = 1;
    for (unsigned i = 0; i < count; i++)
    {
        __x_ABI_CWindows_CMedia_COcr_CIOcrLine *ln = NULL;
        HSTRING h = NULL;
        if (SUCCEEDED(lines->lpVtbl->GetAt(lines, i, &ln)) && SUCCEEDED(ln->lpVtbl->get_Text(ln, &h)))
        {
            UINT32 len = 0;
            const wchar_t *s = WindowsGetStringRawBuffer(h, &len);
            if (*n + len + 2 > *cap)
            {
                size_t c = (*n + len + 2) * 2;
                wchar_t *p = (wchar_t *)realloc(*out, c * sizeof(wchar_t));
                if (p)
                    *out = p, *cap = c;
            }
            if (*n + len + 2 <= *cap)
            {
                memcpy(*out + *n, s, len * sizeof(wchar_t));
                *n += len;
                (*out)[(*n)++] = L'\n';
            }
            WindowsDeleteString(h);
        }
        OCR_REL(ln);
    }
done:
    OCR_REL(lines);
    OCR_REL(res);
    OCR_REL(rop);
    OCR_REL(bmp);
    OCR_REL(bop);
    OCR_REL(fr);
    OCR_REL(dec);
    OCR_REL(dop);
    return ok;
}
/* the recognised text of at most maxpages pages (UTF-8, "[page N]" before each; malloc'd). NULL: err says why.
   err with a text: a remark on it. pages / total: how many were read, how many the file has. progress(done, of, arg) before each page. */
static char *pdf_ocr(const unsigned char *pdf, size_t len, const wchar_t *lang, int maxpages, int *pages, int *total,
                     void (*progress)(int, int, void *), void *arg, volatile LONG *cancel, char *err, size_t es)
{
    HRESULT ro = RoInitialize(RO_INIT_MULTITHREADED);
    IStream *mem = NULL;
    __x_ABI_CWindows_CStorage_CStreams_CIRandomAccessStream *src = NULL;
    __x_ABI_CWindows_CData_CPdf_CIPdfDocumentStatics *pds = NULL;
    __x_ABI_CWindows_CGraphics_CImaging_CIBitmapDecoderStatics *decs = NULL;
    __FIAsyncOperation_1_Windows__CData__CPdf__CPdfDocument *lop = NULL;
    __x_ABI_CWindows_CData_CPdf_CIPdfDocument *doc = NULL;
    __x_ABI_CWindows_CMedia_COcr_CIOcrEngine *eng = NULL;
    wchar_t *out = NULL;
    size_t n = 0, cap = 0;
    unsigned count = 0, read;
    char *u = NULL;
    int other = 0;
    *pages = *total = 0;
    err[0] = 0;
    if (len > 100u * 1024 * 1024 || !(mem = SHCreateMemStream(pdf, (UINT)len)) ||
        FAILED(CreateRandomAccessStreamOverStream(mem, BSOS_DEFAULT, &OCR_IID_STREAM, (void **)&src)))
    {
        snprintf(err, es, "the file could not be opened for OCR");
        goto done;
    }
    pds = ocr_factory(L"Windows.Data.Pdf.PdfDocument", &OCR_IID_PDFSTATICS);
    decs = ocr_factory(L"Windows.Graphics.Imaging.BitmapDecoder", &OCR_IID_DECSTATICS);
    if (!pds || !decs)
    {
        snprintf(err, es, "this Windows has no PDF renderer");
        goto done;
    }
    if (!(eng = ocr_engine(lang, &other)))
    {
        snprintf(err, es, "no OCR language is installed (Windows Settings > Time & language > Language, add one with optical character recognition)");
        goto done;
    }
    if (FAILED(pds->lpVtbl->LoadFromStreamAsync(pds, src, &lop)) || !ocr_wait(lop, cancel) || FAILED(lop->lpVtbl->GetResults(lop, &doc)) ||
        FAILED(doc->lpVtbl->get_PageCount(doc, &count)))
    {
        snprintf(err, es, "Windows could not open the PDF (protected or damaged)");
        goto done;
    }
    *total = (int)count;
    read = count < (unsigned)maxpages ? count : (unsigned)maxpages;
    for (unsigned i = 0; i < read && !(cancel && *cancel); i++)
    {
        __x_ABI_CWindows_CData_CPdf_CIPdfPage *page = NULL;
        __x_ABI_CWindows_CData_CPdf_CIPdfPageRenderOptions *opt = NULL;
        __x_ABI_CWindows_CStorage_CStreams_CIRandomAccessStream *pic = NULL;
        __x_ABI_CWindows_CFoundation_CIAsyncAction *act = NULL;
        HSTRING on = NULL, pn = NULL;
        IInspectable *oi = NULL, *pi = NULL;
        static const wchar_t OPT[] = L"Windows.Data.Pdf.PdfPageRenderOptions", PIC[] = L"Windows.Storage.Streams.InMemoryRandomAccessStream";
        __x_ABI_CWindows_CFoundation_CSize sz = {0, 0};
        if (progress)
            progress((int)i + 1, (int)read, arg);
        WindowsCreateString(OPT, (UINT32)wcslen(OPT), &on);
        WindowsCreateString(PIC, (UINT32)wcslen(PIC), &pn);
        if (SUCCEEDED(doc->lpVtbl->GetPage(doc, i, &page)) && SUCCEEDED(RoActivateInstance(pn, &pi)) &&
            SUCCEEDED(pi->lpVtbl->QueryInterface(pi, &OCR_IID_STREAM, (void **)&pic)) && SUCCEEDED(RoActivateInstance(on, &oi)))
        {
            static const GUID IID_OPT = {0x3c98056f, 0xb7cf, 0x4c29, {0x9a, 0x04, 0x52, 0xd9, 0x02, 0x67, 0xf4, 0x25}};
            if (SUCCEEDED(oi->lpVtbl->QueryInterface(oi, &IID_OPT, (void **)&opt)))
            { /* about 200 dpi of an A4 page, inside the OCR engine's largest picture */
                page->lpVtbl->get_Size(page, &sz);
                {
                    double w = sz.Width > 0 ? sz.Width * 2.1 : 1654, h = sz.Height > 0 ? sz.Height * 2.1 : 2339;
                    double f = w > h ? (w > 2500 ? 2500 / w : 1) : (h > 2500 ? 2500 / h : 1);
                    opt->lpVtbl->put_DestinationWidth(opt, (UINT32)(w * f));
                }
                if (SUCCEEDED(page->lpVtbl->RenderWithOptionsToStreamAsync(page, pic, opt, &act)) && ocr_wait(act, cancel))
                {
                    wchar_t head[32];
                    int hl = swprintf(head, 32, L"[page %u]\n", i + 1);
                    if (n + (size_t)hl + 1 > cap)
                    {
                        size_t c = (n + (size_t)hl + 1) * 2 + 1024;
                        wchar_t *p = (wchar_t *)realloc(out, c * sizeof(wchar_t));
                        if (p)
                            out = p, cap = c;
                    }
                    if (n + (size_t)hl + 1 <= cap)
                    {
                        size_t before = n;
                        memcpy(out + n, head, (size_t)hl * sizeof(wchar_t));
                        n += (size_t)hl;
                        if (ocr_picture(pic, decs, eng, &out, &n, &cap, cancel) && n > before + (size_t)hl)
                            (*pages)++;
                        else
                            n = before; /* nothing on the page */
                    }
                }
            }
        }
        WindowsDeleteString(on);
        WindowsDeleteString(pn);
        OCR_REL(act);
        OCR_REL(opt);
        OCR_REL(oi);
        OCR_REL(pic);
        OCR_REL(pi);
        OCR_REL(page);
    }
    if (cancel && *cancel)
        snprintf(err, es, "cancelled");
    else if (!*pages)
        snprintf(err, es, "OCR found no text on the pages");
    else
    {
        int bytes = WideCharToMultiByte(CP_UTF8, 0, out, (int)n, NULL, 0, NULL, NULL);
        u = (char *)malloc((size_t)bytes + 1);
        if (u)
        {
            WideCharToMultiByte(CP_UTF8, 0, out, (int)n, u, bytes, NULL, NULL);
            u[bytes] = 0;
            if (other)
                snprintf(err, es, "OCR language \"%ls\" is not installed in Windows, the Windows languages were used", lang);
        }
    }
done:
    free(out);
    OCR_REL(doc);
    OCR_REL(lop);
    OCR_REL(eng);
    OCR_REL(decs);
    OCR_REL(pds);
    OCR_REL(src);
    OCR_REL(mem);
    if (SUCCEEDED(ro))
        RoUninitialize();
    return u;
}

#endif /* LLAMAC_PDFOCR_H */
