/* selact.h - actions on the text selected in another program (copilot mode, second hotkey): copy it, pick an action
   from a menu, the answer streams in the copilot panel; Paste back puts it where the selection was.
   The ready-made actions run without tools, saved prompt, memories, reminder and knowledge passages (they would
   disturb a translation or a correction): Conv.act, chat_tree.h conv_act_bare. After the answer (Translate:
   after the translation) the chat is an ordinary one. "With a saved prompt" uses that prompt and its tool set. */
#ifndef LLAMAC_SELACT_H
#define LLAMAC_SELACT_H

#define SEL_MAXCHARS 200000

static HWND g_sel_src;        /* the window the selection came from */
static char g_sel_chat[40];   /* the chat made for it */

/* ---------- the clipboard of the user is put back ---------- */
typedef struct
{
    UINT fmt;
    HGLOBAL h;
} ClipFmt;
#define CLIP_FMTS 64
static int clip_keep(ClipFmt *k)
{
    int n = 0;
    if (!OpenClipboard(hMain))
        return 0;
    for (UINT f = EnumClipboardFormats(0); f && n < CLIP_FMTS; f = EnumClipboardFormats(f))
    {
        HANDLE h;
        SIZE_T sz;
        HGLOBAL c;
        if (f == CF_BITMAP || f == CF_METAFILEPICT || f == CF_ENHMETAFILE || f == CF_PALETTE || f == CF_OWNERDISPLAY ||
            f == CF_DSPBITMAP || f == CF_DSPMETAFILEPICT || f == CF_DSPENHMETAFILE)
            continue; /* not memory blocks (a picture also comes as CF_DIB) */
        h = GetClipboardData(f);
        sz = h ? GlobalSize(h) : 0;
        if (!sz || sz > 64u * 1024 * 1024 || !(c = GlobalAlloc(GMEM_MOVEABLE, sz)))
            continue;
        {
            void *from = GlobalLock(h), *to = GlobalLock(c);
            if (from && to)
                memcpy(to, from, sz);
            GlobalUnlock(h);
            GlobalUnlock(c);
        }
        k[n].fmt = f;
        k[n++].h = c;
    }
    CloseClipboard();
    return n;
}
static void clip_back(ClipFmt *k, int n)
{
    int open = OpenClipboard(hMain);
    if (open)
        EmptyClipboard();
    for (int i = 0; i < n; i++)
        if (!open || !SetClipboardData(k[i].fmt, k[i].h))
            GlobalFree(k[i].h);
    if (open)
        CloseClipboard();
}

/* Ctrl + key, once the user has let go of the hotkey's own modifiers; 0 = they are still held */
static int sel_send_keys(WORD vk, DWORD flags)
{
    INPUT in[4];
    for (int i = 0;; i++)
    {
        if (!((GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN) | GetAsyncKeyState(VK_MENU) |
               GetAsyncKeyState(VK_CONTROL) | GetAsyncKeyState(VK_SHIFT)) & 0x8000))
            break;
        if (i >= 200)
            return 0;
        Sleep(10);
    }
    memset(in, 0, sizeof in);
    for (int i = 0; i < 4; i++)
        in[i].type = INPUT_KEYBOARD;
    in[0].ki.wVk = in[3].ki.wVk = VK_CONTROL;
    in[1].ki.wVk = in[2].ki.wVk = vk;
    in[1].ki.dwFlags = flags;
    in[2].ki.dwFlags = flags | KEYEVENTF_KEYUP;
    in[3].ki.dwFlags = KEYEVENTF_KEYUP;
    return SendInput(4, in, sizeof(INPUT)) == 4;
}
/* waits, still answering messages SENT to this thread. After clip_back (or a Copy) LlamaC owns the clipboard, and
   another program's EmptyClipboard then waits for our answer to WM_DESTROYCLIPBOARD: with Sleep it could not copy
   while we wait for that copy. */
static void sel_wait(DWORD ms)
{
    DWORD start = GetTickCount(), gone;
    MSG m;
    while ((gone = GetTickCount() - start) < ms)
        if (MsgWaitForMultipleObjectsEx(0, NULL, ms - gone, QS_SENDMESSAGE, MWMO_INPUTAVAILABLE) == WAIT_OBJECT_0)
            PeekMessageW(&m, NULL, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
}
/* the selected text of the foreground window (UTF-8, caller frees), NULL = none. Ctrl+Insert, not Ctrl+C: in a
   terminal Ctrl+C without a selection would stop the running program. */
static char *sel_grab(void)
{
    ClipFmt keep[CLIP_FMTS];
    int n = clip_keep(keep), got = 0;
    DWORD seq = GetClipboardSequenceNumber();
    char *out = NULL;
    if (sel_send_keys(VK_INSERT, KEYEVENTF_EXTENDEDKEY))
        for (int i = 0; i < 60 && !got; i++)
        {
            sel_wait(10);
            got = GetClipboardSequenceNumber() != seq;
        }
    if (got)
    {
        for (int i = 0; i < 20 && !out; i++)
        { /* the program may still be writing it */
            if (OpenClipboard(hMain))
            {
                HANDLE h = GetClipboardData(CF_UNICODETEXT);
                const wchar_t *w = h ? (const wchar_t *)GlobalLock(h) : NULL;
                if (w && *w && wcsnlen(w, SEL_MAXCHARS + 1) <= SEL_MAXCHARS)
                    out = u_from(w);
                if (w)
                    GlobalUnlock(h);
                CloseClipboard();
                if (h)
                    break;
            }
            sel_wait(10);
        }
        clip_back(keep, n);
    }
    else
        for (int i = 0; i < n; i++)
            GlobalFree(keep[i].h); /* nothing was copied: the clipboard is untouched */
    return out;
}

/* ---------- the chat of an action ---------- */
/* sends `msg` as the first message of a new chat. prompt: the saved prompt to use ("" = none: a ready-made action) */
static void sel_send(const char *title, const char *msg, const char *sel, const char *prompt)
{
    char name[120], *draft;
    Att mine[16];
    int nmine = npend;
    size_t n = strlen(sel);
    wchar_t *w;
    new_chat();
    if (!cur)
        return;
    if (*prompt)
        setstr(&cur->prompt, prompt);
    cur->act = !*prompt; /* its prompt stays the usual one, used after the answer (presets.h conv_prompt_now) */
    if (n > 40)
    {
        n = 40;
        while (n && ((unsigned char)sel[n] & 0xC0) == 0x80)
            n--;
    }
    snprintf(name, sizeof name, "%.40s: %.*s", title, (int)n, sel);
    for (char *c = name; *c; c++)
        if (*c == '\r' || *c == '\n' || *c == '\t')
            *c = ' ';
    setstr(&cur->name, name);
    snprintf(g_sel_chat, sizeof g_sel_chat, "%s", cur->id);
    cp_show();
    draft = get_text(hInput); /* what was typed and attached stays for the next message */
    memcpy(mine, pend, sizeof(Att) * (size_t)nmine);
    npend = 0;
    w = w_from(msg);
    SetWindowTextW(hInput, w);
    free(w);
    g_send_literal = 1; /* selected text such as "/agent ..." is no command */
    g_send_nocheck = 1; /* the draft is put back right after: this send cannot wait for a server check */
    do_send();
    g_send_nocheck = 0;
    g_send_literal = 0;
    if (g_send_res != SEND_REFUSED || *draft)
    { /* sent; or cancelled, and what the user had typed is worth more than the action's text */
        if (g_send_res == SEND_REFUSED)
            set_status("Not sent.");
        pend_clear();
        memcpy(pend, mine, sizeof(Att) * (size_t)nmine);
        npend = nmine;
        w = w_from(draft);
        SetWindowTextW(hInput, w);
        free(w);
    }
    else
    { /* cancelled: the action's text stays in the box, the files with it */
        for (int i = 0; i < nmine; i++)
            if (npend < 16)
                pend[npend++] = mine[i];
    }
    attach_badge_refresh();
    free(draft);
}
/* the hotkey: copy the selection of the foreground window and offer the actions */
static void sel_hotkey(void)
{
    static const struct
    {
        const wchar_t *item;
        const char *title, *ask;
    } ACT[] = {{L"Fix &spelling and grammar", "Fix", SEL_FIX},
               {L"&Translate...", "Translate", SEL_TRANSLATE},
               {L"S&ummarize", "Summary", SEL_SUM},
               {L"E&xplain", "Explain", SEL_EXPLAIN},
               {L"Make it &formal", "Formal", SEL_FORMAL},
               {L"Draft a &reply", "Reply", SEL_REPLY}};
    enum
    {
        NACT = sizeof ACT / sizeof ACT[0],
        CMD_ASK = 50,
        CMD_PROMPT = 100
    };
    static int in_menu;
    HWND src = GetForegroundWindow();
    DWORD pid = 0;
    HMENU m, sub = NULL;
    POINT pt;
    char *sel;
    int cmd;
    if (in_menu || !src || !IsWindowEnabled(hMain) || !IsWindowEnabled(owner_wnd()))
        return; /* a dialog is open (Settings, the question before a cloud send): the chat must not change under it */
    GetWindowThreadProcessId(src, &pid);
    if (pid == GetCurrentProcessId())
        return; /* LlamaC's own windows: the text is already here */
    in_menu = 1;
    sel = sel_grab();
    if (sel)
    {
        const char *p = sel;
        while (*p == ' ' || *p == '\r' || *p == '\n' || *p == '\t')
            p++;
        if (!*p)
        {
            free(sel);
            sel = NULL;
        }
    }
    m = CreatePopupMenu();
    if (!sel)
        AppendMenuW(m, MF_STRING | MF_GRAYED, 0, L"No text selected");
    else if (busy)
        AppendMenuW(m, MF_STRING | MF_GRAYED, 0, L"LlamaC is still answering");
    else
    {
        for (int i = 0; i < NACT; i++)
            AppendMenuW(m, MF_STRING, (UINT_PTR)(i + 1), ACT[i].item);
        AppendMenuW(m, MF_SEPARATOR, 0, NULL);
        if (nSysP)
        {
            sub = CreatePopupMenu();
            for (int i = 0; i < nSysP && i < 40; i++)
            {
                wchar_t *w = w_from(sysP[i].name);
                AppendMenuW(sub, MF_STRING, (UINT_PTR)(CMD_PROMPT + i), w);
                free(w);
            }
            AppendMenuW(m, MF_POPUP, (UINT_PTR)sub, L"With a saved &prompt");
        }
        AppendMenuW(m, MF_STRING, CMD_ASK, L"&Ask about it...");
    }
    GetCursorPos(&pt);
    SetForegroundWindow(hMain); /* otherwise the menu does not close when clicking elsewhere */
    cmd = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hMain, NULL);
    PostMessageW(hMain, WM_NULL, 0, 0);
    DestroyMenu(m);
    in_menu = 0;
    if (!cmd)
    {
        if (IsWindow(src))
            SetForegroundWindow(src);
        free(sel);
        return;
    }
    g_sel_src = src;
    if (sel && !busy)
    {
        if (cmd >= 1 && cmd <= NACT)
        {
            SB s = {0};
            sb_printf(&s, "%s\n\n%s", ACT[cmd - 1].ask, sel);
            sel_send(ACT[cmd - 1].title, s.p, sel, "");
            free(s.p);
        }
        else if (cmd >= CMD_PROMPT && cmd < CMD_PROMPT + nSysP)
        {
            char pname[80];
            snprintf(pname, sizeof pname, "%s", sysP[cmd - CMD_PROMPT].name);
            sel_send(pname, sel, sel, pname);
        }
        else if (cmd == CMD_ASK)
        { /* the selection waits as a pasted-text attachment; the user types the question */
            new_chat();
            if (cur)
            {
                snprintf(g_sel_chat, sizeof g_sel_chat, "%s", cur->id);
                cp_show();
                if (npend < 16)
                {
                    pend[npend].kind = ATT_TEXT;
                    pend[npend].name = xstrdup(PASTE_ATT_NAME);
                    pend[npend].data = xstrdup(sel);
                    pend[npend].mime = xstrdup("text/plain");
                    pend[npend].elided = pend[npend].elnew = 0;
                    npend++;
                    attach_badge_refresh();
                    set_status("The selected text is attached: type your question.");
                }
            }
        }
    }
    free(sel);
}

/* ---------- paste back ---------- */
static int sel_paste_ready(void) { return g_sel_src && cur && g_sel_chat[0] && !strcmp(cur->id, g_sel_chat); }
static void sel_paste(void)
{
    const char *ans = NULL;
    wchar_t cls[80] = L"";
    if (!sel_paste_ready())
        return;
    if (busy)
    {
        set_status("Wait until the answer is complete.");
        return;
    }
    for (int i = cur->leaf; i >= 0 && cur->n[i].role != ROLE_ROOT && !ans; i = cur->n[i].parent)
        if (cur->n[i].role == ROLE_ASSIST && cur->n[i].content && *cur->n[i].content)
            ans = cur->n[i].content;
    if (!ans)
    {
        set_status("No answer to paste yet.");
        return;
    }
    if (sel_translate_chat(cur, cur->leaf) && strstr(ans, SEL_LANG_Q))
    { /* still the question, not a translation: it must not replace the selection */
        set_status("Type the language first, then paste the translation back.");
        return;
    }
    while (*ans == '\n' || *ans == '\r')
        ans++;
    clip_put(ans, "The answer is on the clipboard: paste it with Ctrl+V.");
    if (IsWindow(g_sel_src))
        GetClassNameW(g_sel_src, cls, 80);
    if (!cls[0] || !wcscmp(cls, L"ConsoleWindowClass") || !wcscmp(cls, L"CASCADIA_HOSTING_WINDOW_CLASS") ||
        !wcscmp(cls, L"mintty") || !wcscmp(cls, L"PuTTY") || !wcscmp(cls, L"VirtualConsoleClass"))
        return; /* gone, or a terminal (pasted lines would run): the user pastes */
    cp_hide();
    SetForegroundWindow(g_sel_src);
    for (int i = 0; i < 30 && GetForegroundWindow() != g_sel_src; i++)
        Sleep(10);
    if (GetForegroundWindow() != g_sel_src)
    {
        cp_show();
        set_status("The program did not come forward. The answer is on the clipboard: paste it with Ctrl+V.");
        return;
    }
    Sleep(50);
    sel_send_keys('V', 0);
}

#endif /* LLAMAC_SELACT_H */
