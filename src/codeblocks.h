/* codeblocks.h - Code blocks with Copy/Download links, link hit-testing */
#ifndef LLAMAC_CODEBLOCKS_H
#define LLAMAC_CODEBLOCKS_H

#ifdef LLAMAC_PROFILE
static double g_paint_ms;
#endif
static const char *ext_for(const char *lang)
{
    static const struct
    {
        const char *l, *e;
    } M[] = {
        {"python", "py"},
        {"py", "py"},
        {"javascript", "js"},
        {"js", "js"},
        {"jsx", "jsx"},
        {"typescript", "ts"},
        {"ts", "ts"},
        {"tsx", "tsx"},
        {"c", "c"},
        {"h", "h"},
        {"cpp", "cpp"},
        {"c++", "cpp"},
        {"cc", "cpp"},
        {"hpp", "hpp"},
        {"cs", "cs"},
        {"csharp", "cs"},
        {"java", "java"},
        {"go", "go"},
        {"golang", "go"},
        {"rust", "rs"},
        {"rs", "rs"},
        {"kotlin", "kt"},
        {"swift", "swift"},
        {"php", "php"},
        {"ruby", "rb"},
        {"bash", "sh"},
        {"sh", "sh"},
        {"shell", "sh"},
        {"zsh", "sh"},
        {"powershell", "ps1"},
        {"ps1", "ps1"},
        {"json", "json"},
        {"yaml", "yml"},
        {"yml", "yml"},
        {"toml", "toml"},
        {"sql", "sql"},
        {"html", "html"},
        {"xml", "xml"},
        {"css", "css"},
        {"markdown", "md"},
        {"md", "md"},
        {"dockerfile", "Dockerfile"},
        {"lua", "lua"},
        {"dart", "dart"},
        {"scala", "scala"},
    };
    for (size_t i = 0; i < sizeof M / sizeof M[0]; i++)
        if (!strcmp(M[i].l, lang))
            return M[i].e;
    return "txt";
}

/* ---------- code blocks: language header, Copy / Download links in a footer bar ---------- */
typedef struct
{
    char *text;
    char lang[24];
} CodeBlk;
static CodeBlk *blks;
static int nblk, capblk;
typedef struct
{
    LONG a, b;
    int blk, act; /* act: 0 copy, 1 download, 2 think toggle, 3 open url, 4 uncertain token (blk = node), 5 open chat (LlamaC Loop),
                    6 source of a knowledge passage (blk = node) */
    char *url;    /* act 3: the URL, act 5: the chat id */
    int tok;      /* act 4: index into the node's TokInfo, act 6: of the attachment */
} LinkR;
static void act_branch_token(int node, int tok, const char *alt); /* actions.h */
static void loop_open_chat(const char *id);                        /* loop_ui.h */
static void kb_src_menu(int node, int att);                        /* kb_ui.h: passage, document, Explorer */
static int chart_save(int b);                                      /* chartview.h: Save image of a chart; 0 = not a valid chart */
static LinkR *links;
static int nlinks, caplinks;
typedef struct
{
    LONG a, b, hs;
    int collapsed, node;
    int kind; /* 0: the node's think_open (thinking, tool result), 1: its diff_open (toolview.h diff card), 2: its
                 draft_open (self-check draft, render.h render_draft) */
} Think;
static Think *thinks;
static int nthink, capthink;
static int g_rnode = -1;
static void blocks_clear(void)
{
    for (int i = 0; i < nblk; i++)
        free(blks[i].text);
    nblk = 0;
    for (int i = 0; i < nlinks; i++)
        free(links[i].url);
    nlinks = 0;
    nthink = 0;
}
static LinkR *link_new(LONG a, LONG b, int blk, int act)
{
    if (nlinks == caplinks)
    {
        caplinks = caplinks ? caplinks * 2 : 16;
        links = (LinkR *)realloc(links, (size_t)caplinks * sizeof(LinkR));
    }
    LinkR *k = &links[nlinks++];
    k->a = a;
    k->b = b;
    k->blk = blk;
    k->act = act;
    k->url = NULL;
    k->tok = 0;
    return k;
}
/* inserts a link keeping `links` sorted by position (link_at binary-searches it); 0 when it would overlap one */
static int link_insert(LONG a, LONG b, int blk, int act, int tok)
{
    int i = nlinks;
    while (i > 0 && links[i - 1].a >= b)
        i--;
    if (i > 0 && links[i - 1].b > a)
        return 0;
    if (i < nlinks && links[i].a < b)
        return 0;
    link_new(0, 0, 0, 0); /* grows the array; the new last slot is overwritten by the shift */
    memmove(&links[i + 1], &links[i], (size_t)(nlinks - 1 - i) * sizeof(LinkR));
    links[i].a = a;
    links[i].b = b;
    links[i].blk = blk;
    links[i].act = act;
    links[i].url = NULL;
    links[i].tok = tok;
    return 1;
}
/* click on a shaded token: what else the model considered there; picking one continues the answer from it */
static void token_menu(int node, int tok)
{
    HMENU m;
    POINT pt;
    int cmd, k = 0;
    char *alts[8];
    TokInfo *t;
    wchar_t hdr[120];
    if (!cur || node < 0 || node >= cur->cnt || tok < 0 || tok >= cur->n[node].ntk)
        return;
    t = &cur->n[node].tk[tok];
    m = CreatePopupMenu();
    _snwprintf(hdr, 120, L"Model was %d%% sure here. Continue with:", (int)(t->p * 100 + 0.5f));
    hdr[119] = 0;
    AppendMenuW(m, MF_STRING | MF_GRAYED, 0, hdr);
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    for (char *s = t->alts; *s && k < 8;)
    {
        char *f = strchr(s, '\x1F'), *e = f ? strchr(f, '\x1E') : NULL;
        SB lab = {0};
        wchar_t *w;
        int same;
        if (!f || !e)
            break;
        alts[k] = xstrndup(s, (size_t)(f - s));
        same = (int)strlen(alts[k]) == t->len && !strncmp(alts[k], cur->n[node].content + t->off, (size_t)t->len);
        for (const char *q = alts[k]; *q; q++) /* make whitespace visible in the menu */
        {
            if (*q == '\n')
                sb_puts(&lab, "\xE2\x8F\x8E");
            else if (*q == ' ')
                sb_puts(&lab, "\xC2\xB7");
            else if (*q == '\t')
                sb_puts(&lab, "\xE2\x86\x92");
            else if (*q == '&')
                sb_puts(&lab, "&&");
            else
                sb_putc(&lab, *q);
        }
        sb_printf(&lab, "\t%.0f%%%s", atof(f + 1) * 100, same ? "  (chosen)" : "");
        w = w_from(sbs(&lab));
        AppendMenuW(m, MF_STRING | (same ? MF_GRAYED : 0), (UINT_PTR)(1000 + k), w);
        free(w);
        free(lab.p);
        k++;
        s = e + 1;
    }
    if (!k)
        AppendMenuW(m, MF_STRING | MF_GRAYED, 0, L"(no alternatives recorded)");
    GetCursorPos(&pt);
    cmd = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, owner_wnd(), NULL);
    DestroyMenu(m);
    if (cmd >= 1000 && cmd < 1000 + k)
        act_branch_token(node, tok, alts[cmd - 1000]);
    for (int i = 0; i < k; i++)
        free(alts[i]);
}
/* current end of the RichEdit text (where the next re_add lands) */
static LONG re_pos(void)
{
    CHARRANGE cr;
    SendMessageW(hChat, EM_SETSEL, (WPARAM)-1, (LPARAM)-1);
    SendMessageW(hChat, EM_EXGETSEL, 0, (LPARAM)&cr);
    return cr.cpMin;
}
/* only web / mail links are opened; anything else (file paths, custom schemes) is ignored */
static int url_ok(const char *u, size_t n)
{
    return (n > 7 && !_strnicmp(u, "http://", 7)) || (n > 8 && !_strnicmp(u, "https://", 8)) || (n > 7 && !_strnicmp(u, "mailto:", 7));
}
static void url_link(LONG a, LONG b, const char *u, size_t n)
{
    if (b <= a || !url_ok(u, n))
        return;
    LinkR *k = link_new(a, b, -1, 3);
    k->url = (char *)malloc(n + 1);
    memcpy(k->url, u, n);
    k->url[n] = 0;
}
static void url_open(const char *u)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, u, -1, NULL, 0);
    if (n <= 0)
        return;
    wchar_t *w = (wchar_t *)malloc((size_t)n * sizeof(wchar_t));
    MultiByteToWideChar(CP_UTF8, 0, u, -1, w, n);
    ShellExecuteW(hMain, L"open", w, NULL, NULL, SW_SHOWNORMAL);
    free(w);
}
/* a small link on the line under a code block or chart (Copy / Download, Copy data / Save image) */
static void re_link(const char *txt, int blk, int act)
{
    int sv = re_pt;
    re_pt = 9;
    re_track = 1;
    re_add(txt, strlen(txt), cDim, CFE_UNDERLINE, FACE);
    re_track = 0;
    re_pt = sv;
    link_new(re_s, re_e, blk, act);
}
/* LlamaC Loop: a link to another session (chat id) of the same task */
static void loop_link(const char *id, const char *txt)
{
    LinkR *k;
    re_track = 1;
    re_add(txt, strlen(txt), cAccent, CFE_UNDERLINE, FACE);
    re_track = 0;
    k = link_new(re_s, re_e, -1, 5);
    k->url = xstrdup(id);
}
static int code_cols(void)
{
    static int dpi_c, cols_c, colw_c;
    HDC dc = GetDC(hChat);
    int dpi = GetDeviceCaps(dc, LOGPIXELSY);
    if (dpi != dpi_c || g_colw != colw_c)
    {
        HFONT f = CreateFontW(-MulDiv(PT, dpi, 72), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, MONO);
        HGDIOBJ old = SelectObject(dc, f);
        SIZE sz = {0};
        GetTextExtentPoint32W(dc, L"0000000000", 10, &sz);
        SelectObject(dc, old);
        DeleteObject(f);
        double cwid = sz.cx > 0 ? sz.cx / 10.0 : 8.0;
        cols_c = (int)((g_colw - 16) / cwid) - 3; /* -3 = the two pad spaces + safety */
        if (cols_c < 30)
            cols_c = 30;
        dpi_c = dpi;
        colw_c = g_colw;
    }
    ReleaseDC(hChat, dc);
    return cols_c;
}
/* display width of the UTF-8 char at s in a monospace font: 0 (combining / joiner / variation selector),
   2 (CJK, fullwidth, emoji - drawn by a fallback font about two cells wide) or 1; *len = its byte length */
static int u8_cw(const unsigned char *s, size_t n, size_t *len)
{
    unsigned cp = s[0];
    size_t l = cp < 0x80 ? 1 : cp >= 0xF0 ? 4 : cp >= 0xE0 ? 3 : cp >= 0xC0 ? 2 : 1;
    if (l > n)
        l = 1;
    if (l > 1)
    {
        cp &= 0x3F >> (l - 1);
        for (size_t k = 1; k < l; k++)
            cp = (cp << 6) | (s[k] & 0x3F);
    }
    *len = l;
    if ((cp >= 0x300 && cp <= 0x36F) || cp == 0x200B || cp == 0x200D || (cp >= 0xFE00 && cp <= 0xFE0F))
        return 0;
    if ((cp >= 0x1100 && cp <= 0x115F) || (cp >= 0x2600 && cp <= 0x27BF) || (cp >= 0x2E80 && cp <= 0xA4CF) ||
        (cp >= 0xAC00 && cp <= 0xD7A3) || (cp >= 0xF900 && cp <= 0xFAFF) || (cp >= 0xFE30 && cp <= 0xFE4F) ||
        (cp >= 0xFF00 && cp <= 0xFF60) || (cp >= 0xFFE0 && cp <= 0xFFE6) || (cp >= 0x1F300 && cp <= 0x1FAFF) || cp >= 0x20000)
        return 2;
    return 1;
}
/* Pads every line to the visible width so the block background is a clean rectangle. Lines longer than
   that are wrapped here: left to RichEdit, a line padded past the edge wraps its padding onto a ragged
   extra row. Copy / Download use the original text, so the wrapping is display-only. */
static char *pad_code(const char *s, size_t n, size_t *outn, size_t *outw)
{
    size_t w = (size_t)code_cols(), col = 0;
    SB o = {0};
#define PAD_EOL()                  \
    do                             \
    {                              \
        for (; col < w; col++)     \
            sb_putc(&o, ' ');      \
        sb_putc(&o, ' ');          \
        col = 0;                   \
    } while (0)
    sb_putc(&o, ' ');
    for (size_t i = 0; i < n;)
    {
        if (s[i] == '\n')
        {
            PAD_EOL();
            sb_puts(&o, "\n ");
            i++;
            continue;
        }
        if (s[i] == '\r')
        {
            i++;
            continue;
        }
        size_t len = 1;
        int cw = s[i] == '\t' ? 4 : u8_cw((const unsigned char *)s + i, n - i, &len);
        if (col + cw > w && col > 0)
        { /* wrap: the continuation row is padded like any other */
            PAD_EOL();
            sb_puts(&o, "\n ");
        }
        if (s[i] == '\t')
            sb_puts(&o, "    ");
        else
            sb_add(&o, s + i, len);
        col += cw;
        i += len;
    }
    PAD_EOL();
#undef PAD_EOL
    *outn = o.n;
    *outw = w;
    return o.p;
}
static void code_block(const char *lang, const char *code, size_t n)
{
    char hl[64];
    size_t pn, w;
    if (nblk == capblk)
    {
        capblk = capblk ? capblk * 2 : 8;
        blks = (CodeBlk *)realloc(blks, (size_t)capblk * sizeof(CodeBlk));
    }
    int id = nblk++;
    blks[id].text = xstrndup(code, n);
    strncpy(blks[id].lang, lang, 23);
    blks[id].lang[23] = 0;
    char *pc = pad_code(code, n, &pn, &w);
    snprintf(hl, sizeof hl, "  %s", lang[0] ? lang : "code");
    /* header bar as wide as the padded rows (the language); Copy / Download as small links on the line under the
       block (where the reader is after a long one), like the ones under a chart */
    size_t tot = w + 2, hn = strlen(hl), fill = tot > hn ? tot - hn : 0;
    char *sp = (char *)malloc(fill + 1);
    memset(sp, ' ', fill);
    re_code_bg(hl, hn, cDim, CFE_ITALIC, cCodeHdr);
    re_code_bg(sp, fill, cDim, 0, cCodeHdr);
    re_nl();
    highlight(pc, pn, lang);
    re_nl();
    re_link("Copy", id, 0);
    re_add("   ", 3, cDim, 0, FACE);
    re_link("Download", id, 1);
    re_nl();
    free(sp);
    free(pc);
}
static void blk_copy(int b)
{
    if (b < 0 || b >= nblk)
        return;
    SB s = {0};
    for (const char *p = blks[b].text; *p; p++)
    {
        if (*p == '\r')
            continue;
        if (*p == '\n')
            sb_putc(&s, '\r');
        sb_putc(&s, *p);
    }
    wchar_t *w = w_from(sbs(&s));
    size_t sz = (wcslen(w) + 1) * 2;
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, sz);
    if (g && OpenClipboard(hMain))
    {
        memcpy(GlobalLock(g), w, sz);
        GlobalUnlock(g);
        EmptyClipboard();
        SetClipboardData(CF_UNICODETEXT, g);
        CloseClipboard();
        set_status(strcmp(blks[b].lang, "chart") ? "Code copied to clipboard" : "Chart data copied to clipboard");
    }
    else if (g)
        GlobalFree(g);
    free(w);
    free(s.p);
}
static void blk_save(int b)
{
    if (b < 0 || b >= nblk)
        return;
    if (!strcmp(blks[b].lang, "chart") && chart_save(b))
        return; /* a chart block that does not parse is saved as its text below (the image dialog then saved nothing) */
    wchar_t f[MAX_PATH];
    const char *ext = ext_for(blks[b].lang);
    if (!strcmp(ext, "Dockerfile"))
        wcscpy(f, L"Dockerfile");
    else
    {
        wchar_t *we = w_from(ext);
        _snwprintf(f, MAX_PATH, L"snippet.%ls", we);
        f[MAX_PATH - 1] = 0;
        free(we);
    }
    OPENFILENAMEW o;
    memset(&o, 0, sizeof o);
    o.lStructSize = sizeof o;
    o.hwndOwner = owner_wnd();
    o.lpstrFile = f;
    o.nMaxFile = MAX_PATH;
    o.lpstrFilter = L"All files\0*.*\0";
    o.Flags = OFN_OVERWRITEPROMPT;
    {
        char *txt = xstrdup(blks[b].text); /* the dialog pumps messages: a render_all meanwhile frees or shifts blks */
        if (GetSaveFileNameW(&o))
        {
            if (write_file(f, txt, strlen(txt)))
                set_status("Code saved");
            else
                set_status("Could not write file");
        }
        free(txt);
    }
}
static void set_hidden(LONG a, LONG b, int hide)
{
    CHARFORMAT2W cf;
    memset(&cf, 0, sizeof cf);
    cf.cbSize = sizeof cf;
    cf.dwMask = CFM_HIDDEN;
    cf.dwEffects = hide ? CFE_HIDDEN : 0;
    SendMessageW(hChat, EM_SETSEL, (WPARAM)a, (LPARAM)b);
    SendMessageW(hChat, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
}
static void think_toggle(int id)
{
    if (id < 0 || id >= nthink)
        return;
    Think *t = &thinks[id];
    CHARRANGE sv;
    POINT sp;
    SendMessageW(hChat, EM_EXGETSEL, 0, (LPARAM)&sv);
    SendMessageW(hChat, EM_GETSCROLLPOS, 0, (LPARAM)&sp); /* the block opens below the click: the view stays */
    SendMessageW(hChat, WM_SETREDRAW, FALSE, 0);
    t->collapsed = !t->collapsed;
    set_hidden(t->a, t->b + 1, t->collapsed);
    SendMessageW(hChat, EM_SETSEL, (WPARAM)t->hs, (LPARAM)(t->hs + 1));
    SendMessageW(hChat, EM_REPLACESEL, FALSE, (LPARAM)(t->collapsed ? L"\x25B8" : L"\x25BE"));
    SendMessageW(hChat, EM_EXSETSEL, 0, (LPARAM)&sv);
    g_scroll_prog++;
    SendMessageW(hChat, EM_SETSCROLLPOS, 0, (LPARAM)&sp);
    g_scroll_prog--;
    SendMessageW(hChat, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(hChat, NULL, FALSE);
    g_follow = at_bottom(); /* opened at the bottom: the user reads it, streaming must not pull the view away */
    if (cur && t->node >= 0 && t->node < cur->cnt)
    {
        if (t->kind == 1)
            cur->n[t->node].diff_open = !t->collapsed;
        else if (t->kind == 2) /* self-check draft (render.h render_draft) */
            cur->n[t->node].draft_open = t->collapsed ? 2 : 1;
        else
            cur->n[t->node].think_open = !t->collapsed;
    }
}
static int link_at(int x, int y)
{
    if (!nlinks)
        return -1;
    POINTL pt;
    pt.x = x;
    pt.y = y;
    LONG ch = (LONG)SendMessageW(hChat, EM_CHARFROMPOS, 0, (LPARAM)&pt);
    int lo = 0, hi = nlinks - 1;
    while (lo <= hi)
    {
        int mid = (lo + hi) / 2;
        if (ch < links[mid].a)
            hi = mid - 1;
        else if (ch >= links[mid].b)
            lo = mid + 1;
        else
        {
            /* EM_CHARFROMPOS snaps to the nearest char, so confirm the point really is on the link
               (links may wrap over several lines) */
            POINTL p1, p2, pc;
            SendMessageW(hChat, EM_POSFROMCHAR, (WPARAM)&p1, (LPARAM)links[mid].a);
            SendMessageW(hChat, EM_POSFROMCHAR, (WPARAM)&p2, (LPARAM)links[mid].b);
            SendMessageW(hChat, EM_POSFROMCHAR, (WPARAM)&pc, (LPARAM)ch);
            if (y < pc.y || y >= pc.y + 26)
                return -1;
            if (pc.y == p1.y && x < p1.x)
                return -1;
            if (pc.y == p2.y && x > p2.x)
                return -1;
            return mid;
        }
    }
    return -1;
}

static int g_link_down = -1; /* the link under the last left-button press in the chat view */
static LRESULT CALLBACK ChatSub(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR ref)
{
    (void)id;
    (void)ref;

#ifdef LLAMAC_PROFILE
    if (m == WM_PAINT)
    {
        LARGE_INTEGER f, a, b;
        LRESULT r;
        QueryPerformanceFrequency(&f);
        QueryPerformanceCounter(&a);
        r = DefSubclassProc(h, m, w, l);
        QueryPerformanceCounter(&b);
        g_paint_ms = (double)(b.QuadPart - a.QuadPart) * 1000.0 / (double)f.QuadPart;
        return r;
    }
#endif

    if (!g_scroll_prog && (m == WM_MOUSEWHEEL || m == WM_VSCROLL || m == WM_KEYDOWN))
    { /* the user scrolls: up stops following the stream, back at the bottom follows again */
        POINT a, b;
        LRESULT r;
        SendMessageW(h, EM_GETSCROLLPOS, 0, (LPARAM)&a);
        r = DefSubclassProc(h, m, w, l);
        SendMessageW(h, EM_GETSCROLLPOS, 0, (LPARAM)&b);
        if (m == WM_MOUSEWHEEL && GET_WHEEL_DELTA_WPARAM(w) > 0 && a.y > 0)
            g_follow = 0; /* even if the scroll is still animating */
        else if (b.y < a.y)
            g_follow = 0;
        else if (b.y != a.y || m != WM_KEYDOWN)
            g_follow = at_bottom();
        return r;
    }
    if (m == WM_DROPFILES)
    { /* files dropped on the chat view are attached to the next message */
        SendMessageW(hMain, WM_DROPFILES, w, l);
        return 0;
    }
    if (m == WM_SETCURSOR)
    {
        POINT pt;
        GetCursorPos(&pt);
        ScreenToClient(h, &pt);
        if (link_at(pt.x, pt.y) >= 0)
        {
            SetCursor(LoadCursorW(NULL, IDC_HAND));
            return TRUE;
        }
    }
    else if (m == WM_LBUTTONDOWN || m == WM_LBUTTONDBLCLK)
        g_link_down = m == WM_LBUTTONDOWN ? link_at(GET_X_LPARAM(l), GET_Y_LPARAM(l)) : -1;
    else if (m == WM_LBUTTONUP)
    {
        LRESULT r = DefSubclassProc(h, m, w, l);
        int k = link_at(GET_X_LPARAM(l), GET_Y_LPARAM(l));
        CHARRANGE sel = {0, 0};
        SendMessageW(h, EM_EXGETSEL, 0, (LPARAM)&sel);
        if (k != g_link_down || sel.cpMin != sel.cpMax)
            k = -1; /* a click on the link only: a selection dragged onto it, or the second click of a double click,
                       opened the URL (or toggled the block) */
        g_link_down = -1;
        if (k >= 0)
        {
            if (links[k].act == 0)
                blk_copy(links[k].blk);
            else if (links[k].act == 1)
                blk_save(links[k].blk);
            else if (links[k].act == 3)
                url_open(links[k].url);
            else if (links[k].act == 4)
                token_menu(links[k].blk, links[k].tok);
            else if (links[k].act == 5)
                loop_open_chat(links[k].url);
            else if (links[k].act == 6)
                kb_src_menu(links[k].blk, links[k].tok);
            else
                think_toggle(links[k].blk);
        }
        return r;
    }
    return DefSubclassProc(h, m, w, l);
}

#endif /* LLAMAC_CODEBLOCKS_H */
