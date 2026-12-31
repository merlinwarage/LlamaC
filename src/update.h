/* update.h - App update from the GitHub releases (Win32 side; update_core.h has the portable part).
   At start (setting updcheck, default on) a background thread asks api.github.com for the latest release; nothing
   but a generic User-Agent ("LlamaC/<version>") is sent. A newer one shows the Update button in the header and a
   status line; Settings > Updates > Check now asks at once. "Update now" downloads the release zip, checks its size and
   the SHA-256 digest GitHub lists for it, takes ONLY llamac.exe and README.md out of it (the zip's data\ folder is
   never used), and swaps the exe: the running llamac.exe is renamed to llamac.exe.old (Windows allows renaming a
   running program), the new one put in its place, README.md next to it rewritten. The new process is started with
   --wait-pid <pid> --updated <old version>; it waits until this one has saved everything and exited, then deletes
   llamac.exe.old. Not a code signature: the trust is GitHub's HTTPS plus its digest. */
#ifndef LLAMAC_UPDATE_H
#define LLAMAC_UPDATE_H

static UpdRel g_upd;              /* the newer release found (valid while g_upd_have) */
static int g_upd_have;            /* 1 = show the Update button */
static volatile LONG g_upd_run;   /* a check or download is running */
static char g_upd_from[32];       /* --updated <version>: shown once after the restart */

static const char *upd_cur(void)
{
    static char v[32];
    if (!v[0])
    {
        char *u = u_from(LLAMAC_VERSION);
        snprintf(v, sizeof v, "%s", u ? u : "0");
        free(u);
    }
    return v;
}
/* Settings is modal: a dialog opened while it is up must be owned by it, or closing the dialog re-enables hMain */
static HWND upd_owner(void) { return hSet && IsWindow(hSet) && IsWindowVisible(hSet) ? hSet : owner_wnd(); }
static void upd_post_status(const char *s)
{
    char *c = xstrdup(s);
    if (!PostMessageW(hMain, WM_APP_KB, 0, (LPARAM)c)) /* WM_APP_KB: set_status + free */
        free(c);
}

/* GET an https URL into out (at most max bytes). progress: status line "Downloading ... N%". 1 = HTTP 200. */
static int upd_get(const char *url, const wchar_t *accept, size_t max, SB *out, const char *what, char *err, size_t es)
{
    Url u;
    HINTERNET ses = NULL, con = NULL, req = NULL;
    wchar_t agent[64], hdr[200];
    int ok = 0;
    err[0] = 0;
    if (!url_parse(url, "", &u) || !u.secure)
    {
        snprintf(err, es, "not an https address: %.200s", url);
        return 0;
    }
    _snwprintf(agent, 64, L"LlamaC/%ls", LLAMAC_VERSION);
    agent[63] = 0;
    _snwprintf(hdr, 200, L"Accept: %ls\r\nX-GitHub-Api-Version: 2022-11-28\r\n", accept);
    hdr[199] = 0;
    ses = http_open(agent, http_access(PROV_OPENAI)); /* GitHub is a cloud service like an API: the system proxy applies */
    if (ses)
    {
        WinHttpSetTimeouts(ses, 10000, 15000, 15000, 30000);
        con = WinHttpConnect(ses, u.host, u.port, 0);
    }
    if (con)
        req = WinHttpOpenRequest(con, L"GET", u.path, NULL, NULL, NULL, WINHTTP_FLAG_SECURE);
    /* redirects (the asset URL answers 302 to GitHub's file host) are followed by WinHTTP; https -> http is refused */
    if (req && WinHttpSendRequest(req, hdr, (DWORD)-1, NULL, 0, 0, 0) && WinHttpReceiveResponse(req, NULL))
    {
        DWORD st = 0, sz = sizeof st, got, total = 0, tl = sizeof total;
        char tmp[16384];
        int last = -1;
        WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &st, &sz, NULL);
        if (!WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, NULL, &total, &tl, NULL))
            total = 0;
        for (;;)
        {
            if (!WinHttpReadData(req, tmp, sizeof tmp, &got))
            {
                snprintf(err, es, "the connection was lost during the download");
                st = 0;
                break;
            }
            if (!got)
                break;
            if (out->n + got > max)
            {
                snprintf(err, es, "the answer is larger than expected (over %zu bytes)", max);
                st = 0;
                break;
            }
            sb_add(out, tmp, got);
            if (what && total > 0)
            {
                int pct = (int)(out->n * 100 / total);
                if (pct / 10 != last / 10)
                {
                    char s[200];
                    last = pct;
                    snprintf(s, sizeof s, "Downloading %s ... %d%%", what, pct > 100 ? 100 : pct);
                    upd_post_status(s);
                }
            }
        }
        ok = st == 200;
        if (!ok && !err[0])
        {
            J *r = out->p ? json_parse(out->p) : NULL;
            const char *m = j_str(j_get(r, "message"));
            snprintf(err, es, "GitHub answered HTTP %lu%s%.200s", (unsigned long)st, m ? ": " : "", m ? m : "");
            if (st == 403 || st == 429)
                snprintf(err + strlen(err), es - strlen(err), " (too many requests from this network; try again later)");
            j_free(r);
        }
    }
    else
    {
        DWORD e = GetLastError();
        snprintf(err, es, "cannot reach GitHub: error %lu %s", (unsigned long)e, winhttp_err(e));
    }
    if (req)
        WinHttpCloseHandle(req);
    if (con)
        WinHttpCloseHandle(con);
    if (ses)
        WinHttpCloseHandle(ses);
    return ok;
}

/* ---------- check ---------- */
typedef struct
{
    int manual, ok;
    UpdRel r;
    char err[400];
} UpdJob;
static DWORD WINAPI upd_check_thread(LPVOID a)
{
    UpdJob *j = (UpdJob *)a;
    SB o = {0};
    if (upd_get(UPD_API, L"application/vnd.github+json", 2u * 1024 * 1024, &o, NULL, j->err, sizeof j->err))
        j->ok = upd_parse(o.p, &j->r, j->err, sizeof j->err);
    free(o.p);
    if (!PostMessageW(hMain, WM_APP_UPDATE, 0, (LPARAM)j))
    {
        upd_rel_free(&j->r);
        free(j);
    }
    return 0;
}
/* manual: Settings > Check now (says the result either way); else the quiet check at start */
static void upd_check_start(int manual)
{
    UpdJob *j;
    HANDLE t;
    if (InterlockedCompareExchange(&g_upd_run, 1, 0))
    {
        if (manual)
            MessageBoxW(upd_owner(), L"An update check or download is already running.", L"LlamaC update", MB_OK | MB_ICONINFORMATION);
        return;
    }
    j = (UpdJob *)calloc(1, sizeof *j);
    if (!j)
    {
        g_upd_run = 0;
        return;
    }
    j->manual = manual;
    if (manual)
        set_status("Checking GitHub for a newer LlamaC ...");
    t = CreateThread(NULL, 0, upd_check_thread, j, 0, NULL);
    if (t)
        CloseHandle(t);
    else
    {
        free(j);
        g_upd_run = 0;
    }
}

/* ---------- download, check, install, restart ---------- */
typedef struct
{
    UpdRel r; /* notes NULL */
    int ok;
    char *exe, *readme;
    size_t en, rn;
    char err[400];
} UpdDl;
static DWORD WINAPI upd_dl_thread(LPVOID a)
{
    UpdDl *j = (UpdDl *)a;
    SB o = {0};
    char what[200];
    snprintf(what, sizeof what, "LlamaC %s", upd_ver_bare(j->r.tag));
    if (upd_get(j->r.url, L"application/octet-stream", UPD_MAX_ZIP, &o, what, j->err, sizeof j->err))
        j->ok = upd_unpack((const unsigned char *)o.p, o.n, &j->r, &j->exe, &j->en, &j->readme, &j->rn, j->err, sizeof j->err);
    free(o.p);
    if (!PostMessageW(hMain, WM_APP_UPDATE, 1, (LPARAM)j))
    {
        free(j->exe);
        free(j->readme);
        free(j);
    }
    return 0;
}
static void upd_exe_path(wchar_t *exe, wchar_t *nw, wchar_t *old)
{
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    exe[MAX_PATH - 1] = 0;
    _snwprintf(nw, MAX_PATH + 8, L"%ls.new", exe);
    nw[MAX_PATH + 7] = 0;
    _snwprintf(old, MAX_PATH + 8, L"%ls.old", exe);
    old[MAX_PATH + 7] = 0;
}
static int upd_move(const wchar_t *from, const wchar_t *to)
{ /* an antivirus scanning the fresh file may hold it for a moment */
    for (int i = 0; i < 15; i++)
    {
        if (MoveFileExW(from, to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            return 1;
        Sleep(200);
    }
    return 0;
}
static void upd_fail(const char *why)
{
    char m[700];
    wchar_t *w;
    snprintf(m, sizeof m, "The update did not work: %s.\n\nNothing was changed. Open the release page to download it yourself?", why);
    w = w_from(m);
    set_status("Update failed - LlamaC was not changed");
    if (MessageBoxW(upd_owner(), w, L"LlamaC update", MB_YESNO | MB_ICONWARNING) == IDYES)
    {
        wchar_t *p = w_from(g_upd.page[0] ? g_upd.page : "https://github.com/" UPD_REPO "/releases");
        ShellExecuteW(NULL, L"open", p, NULL, NULL, SW_SHOWNORMAL);
        free(p);
    }
    free(w);
}
static int g_upd_closing; /* upd_restart posted WM_CLOSE: it does not ask about a failed save (main_window.h) */
static int g_upd_broken;  /* an install failed half way (upd_install -1): no further update in this session, which
                             would write over the .new file the user needs */
/* the swap failed half way (upd_install -1): LlamaC keeps running, but the next start needs a renamed file. The names
   are the real ones (the exe may have been renamed). */
static void upd_broken(const char *why)
{
    wchar_t exe[MAX_PATH], nw[MAX_PATH + 8], old[MAX_PATH + 8];
    char m[1400], st[600], *fe, *fn, *fo;
    wchar_t *w;
    upd_exe_path(exe, nw, old);
    fe = u_from(wcsrchr(exe, L'\\') ? wcsrchr(exe, L'\\') + 1 : exe);
    fn = u_from(wcsrchr(nw, L'\\') ? wcsrchr(nw, L'\\') + 1 : nw);
    fo = u_from(wcsrchr(old, L'\\') ? wcsrchr(old, L'\\') + 1 : old);
    g_upd_broken = 1;
    snprintf(m, sizeof m, "The update did not work: %s.\n\nThe program folder now has no %s. It holds %s (the version running now) and %s "
                          "(the new version). Before you start LlamaC again, rename one of them to %s (for example after closing your "
                          "antivirus scan of the folder).", why, fe ? fe : "llamac.exe", fo ? fo : "llamac.exe.old", fn ? fn : "llamac.exe.new",
             fe ? fe : "llamac.exe");
    snprintf(st, sizeof st, "Update failed - rename %s or %s to %s before the next start", fo ? fo : "llamac.exe.old", fn ? fn : "llamac.exe.new",
             fe ? fe : "llamac.exe");
    free(fe);
    free(fn);
    free(fo);
    w = w_from(m);
    set_status(st);
    MessageBoxW(upd_owner(), w, L"LlamaC update", MB_OK | MB_ICONERROR);
    free(w);
}
/* llamac.exe swapped, README.md rewritten. 1 = done; 0 = err says why and llamac.exe is as it was; -1 = the swap failed
   half way: no llamac.exe, the folder holds llamac.exe.old (this version) and llamac.exe.new (upd_broken says so). */
static int upd_install(UpdDl *j, int *readme_ok, char *err, size_t es)
{
    wchar_t exe[MAX_PATH], nw[MAX_PATH + 8], old[MAX_PATH + 8], rd[MAX_PATH + 16], *sl;
    DWORD e;
    upd_exe_path(exe, nw, old);
    *readme_ok = 0;
    if (!write_file(nw, j->exe, j->en))
    {
        e = GetLastError();
        DeleteFileW(nw);
        snprintf(err, es, "cannot write in the program folder (Windows error %lu)%s", (unsigned long)e,
                 e == ERROR_ACCESS_DENIED ? " - it is write-protected, e.g. under Program Files" : "");
        return 0;
    }
    DeleteFileW(old); /* left from an earlier update */
    if (!upd_move(exe, old))
    {
        e = GetLastError();
        DeleteFileW(nw);
        snprintf(err, es, "cannot rename the running llamac.exe (Windows error %lu)", (unsigned long)e);
        return 0;
    }
    if (!upd_move(nw, exe))
    {
        e = GetLastError();
        if (!upd_move(old, exe)) /* put the old one back */
        { /* neither is llamac.exe now: keep both files and say so (-1), never "nothing was changed" */
            snprintf(err, es, "cannot put the new llamac.exe in place (Windows error %lu), and the previous one could not be put back "
                              "(Windows error %lu)", (unsigned long)e, (unsigned long)GetLastError());
            return -1;
        }
        DeleteFileW(nw);
        snprintf(err, es, "cannot put the new llamac.exe in place (Windows error %lu)", (unsigned long)e);
        return 0;
    }
    if (j->readme)
    {
        wcscpy(rd, exe);
        sl = wcsrchr(rd, L'\\');
        if (sl)
        {
            wcscpy(sl + 1, L"README.md");
            *readme_ok = write_atomic(rd, j->readme, j->rn);
        }
    }
    return 1;
}
static void upd_restart(void)
{
    wchar_t exe[MAX_PATH], nw[MAX_PATH + 8], old[MAX_PATH + 8], cmd[MAX_PATH + 120];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    upd_exe_path(exe, nw, old);
    _snwprintf(cmd, MAX_PATH + 120, L"\"%ls\" --wait-pid %lu --updated %ls", exe, (unsigned long)GetCurrentProcessId(), LLAMAC_VERSION);
    cmd[MAX_PATH + 119] = 0;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    if (CreateProcessW(exe, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
    {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        g_cp_exit = 1;                        /* copilot mode: really close, not to the tray */
        g_upd_closing = 1;
        PostMessageW(hMain, WM_CLOSE, 0, 0); /* saves the chats and settings; the new process waits for that */
    }
    else
        MessageBoxW(upd_owner(), L"LlamaC was updated. Close it and start it again to use the new version.", L"LlamaC update", MB_OK | MB_ICONINFORMATION);
}
static void upd_download_start(void)
{
    wchar_t exe[MAX_PATH], nw[MAX_PATH + 8], old[MAX_PATH + 8];
    HANDLE f, t;
    UpdDl *j;
    char st[200];
    if (g_upd_broken)
    {
        MessageBoxW(upd_owner(), L"An earlier update in this session stopped half way. Restart LlamaC as described then, and update after that.",
                    L"LlamaC update", MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (busy || g_compacting)
    {
        MessageBoxW(upd_owner(), L"LlamaC is working on a reply. Wait until it has finished (or press Stop), then update.", L"LlamaC update",
                    MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (!g_upd.url[0])
    {
        upd_fail("this release has no Windows download (a .zip asset on GitHub)");
        return;
    }
    upd_exe_path(exe, nw, old);
    f = CreateFileW(nw, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL); /* writable? ask before downloading */
    if (f == INVALID_HANDLE_VALUE)
    {
        upd_fail("the program folder is write-protected (e.g. under Program Files), so llamac.exe cannot be replaced");
        return;
    }
    CloseHandle(f);
    DeleteFileW(nw);
    if (InterlockedCompareExchange(&g_upd_run, 1, 0))
        return;
    j = (UpdDl *)calloc(1, sizeof *j);
    if (!j)
    {
        g_upd_run = 0;
        return;
    }
    j->r = g_upd;
    j->r.notes = NULL;
    snprintf(st, sizeof st, "Downloading LlamaC %s ...", upd_ver_bare(g_upd.tag));
    set_status(st);
    t = CreateThread(NULL, 0, upd_dl_thread, j, 0, NULL);
    if (t)
        CloseHandle(t);
    else
    {
        free(j);
        g_upd_run = 0;
    }
}

/* ---------- the dialog ---------- */
static void upd_dialog(void)
{
    HMODULE cc = GetModuleHandleW(L"comctl32.dll");
    PFN_TDI fn = cc ? (PFN_TDI)GetProcAddress(cc, "TaskDialogIndirect") : NULL;
    char head[120], body[400], upd[500], *notes;
    wchar_t *wh, *wb, *wu, *wn;
    int pressed = 0;
    if (!g_upd.tag[0])
        return;
    snprintf(head, sizeof head, "LlamaC %s is available", upd_ver_bare(g_upd.tag));
    snprintf(body, sizeof body, "You have %s.", upd_cur());
    snprintf(upd, sizeof upd, "Update now\nDownloads %s (%.0f KB) from GitHub, checks its SHA-256, replaces llamac.exe and README.md, "
                              "then restarts LlamaC. Nothing else is changed: your data folder, chats and settings stay as they are.",
             g_upd.asset[0] ? g_upd.asset : "the release", g_upd.size / 1024);
    notes = upd_notes_text(g_upd.notes, 2400);
    if (!strncmp(notes, "What's new\n", 11)) /* the expander already says it */
        memmove(notes, notes + 11 + (notes[11] == '\n'), strlen(notes + 11 + (notes[11] == '\n')) + 1);
    wh = w_from(head), wb = w_from(body), wu = w_from(upd), wn = w_from(notes);
    if (fn)
    {
        TASKDIALOGCONFIG tc;
        TASKDIALOG_BUTTON btn[3] = {{1001, wu}, {1002, L"Open the release page\nRead the full notes on GitHub."},
                                    {1003, L"Skip this version\nNo reminder at start until a newer one comes out."}};
        memset(&tc, 0, sizeof tc);
        tc.cbSize = sizeof tc;
        tc.hwndParent = upd_owner();
        tc.dwFlags = TDF_USE_COMMAND_LINKS | TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW |
                     (notes[0] ? TDF_EXPANDED_BY_DEFAULT : 0);
        tc.dwCommonButtons = TDCBF_CLOSE_BUTTON;
        tc.pszWindowTitle = L"LlamaC update";
        tc.pszMainIcon = TD_INFORMATION_ICON;
        tc.pszMainInstruction = wh;
        tc.pszContent = wb;
        if (notes[0])
        {
            tc.pszExpandedInformation = wn;
            tc.pszExpandedControlText = L"Hide what's new";
            tc.pszCollapsedControlText = L"What's new";
        }
        tc.pButtons = btn;
        tc.cButtons = g_upd_run ? 0 : 3; /* while a download runs: only Close */
        tc.nDefaultButton = 1001;
        if (FAILED(fn(&tc, &pressed, NULL, NULL)))
            pressed = 0;
    }
    else
    {
        SB m = {0};
        wchar_t *wm;
        sb_printf(&m, "%s. %s\n\n%s\n\nUpdate now? (Downloads it, replaces llamac.exe and README.md, restarts.)", head, body, notes);
        wm = w_from(m.p);
        pressed = MessageBoxW(upd_owner(), wm, L"LlamaC update", MB_YESNO | MB_ICONINFORMATION) == IDYES ? 1001 : 0;
        free(wm);
        free(m.p);
    }
    free(wh), free(wb), free(wu), free(wn), free(notes);
    if (pressed == 1001)
        upd_download_start();
    else if (pressed == 1002)
    {
        wchar_t *p = w_from(g_upd.page);
        ShellExecuteW(NULL, L"open", p, NULL, NULL, SW_SHOWNORMAL);
        free(p);
    }
    else if (pressed == 1003)
    {
        snprintf(G.updskip, sizeof G.updskip, "%s", upd_ver_bare(g_upd.tag));
        cfg_save();
        g_upd_have = 0;
        layout();
        set_status("This version is skipped. Settings > Updates > Check now still offers it.");
    }
}

/* ---------- results (WM_APP_UPDATE, UI thread) ---------- */
static void upd_check_done(UpdJob *j)
{
    g_upd_run = 0;
    if (!j->ok)
    {
        if (j->manual)
        {
            char m[500];
            wchar_t *w;
            snprintf(m, sizeof m, "Could not check for updates: %s", j->err);
            w = w_from(m);
            set_status("Update check failed");
            MessageBoxW(upd_owner(), w, L"LlamaC update", MB_OK | MB_ICONWARNING);
            free(w);
        } /* the quiet check at start says nothing: no network is no news */
    }
    else if (upd_ver_cmp(j->r.tag, upd_cur()) > 0)
    {
        int skipped = !strcmp(G.updskip, upd_ver_bare(j->r.tag));
        upd_rel_free(&g_upd);
        g_upd = j->r;
        j->r.notes = NULL;
        g_upd_have = j->manual || !skipped;
        layout(); /* the Update button */
        if (j->manual)
            upd_dialog();
        else if (!skipped)
        {
            char s[200];
            snprintf(s, sizeof s, "LlamaC %s is available - click Update at the top (or Settings > Updates)", upd_ver_bare(j->r.tag));
            set_status(s);
        }
    }
    else if (j->manual)
    {
        char m[300];
        wchar_t *w;
        snprintf(m, sizeof m, "You have the latest version (%s).", upd_cur());
        w = w_from(m);
        set_status("LlamaC is up to date");
        MessageBoxW(upd_owner(), w, L"LlamaC update", MB_OK | MB_ICONINFORMATION);
        free(w);
    }
    upd_rel_free(&j->r);
    free(j);
}
static void upd_dl_done(UpdDl *j)
{
    char err[400];
    int rdok = 0, ir;
    g_upd_run = 0;
    if (!j->ok)
        upd_fail(j->err);
    else if (busy && MessageBoxW(upd_owner(), L"The update is ready, but a reply is being written. Stop it and restart LlamaC now?",
                                 L"LlamaC update", MB_YESNO | MB_ICONQUESTION) != IDYES)
        set_status("Update downloaded but not installed - click Update again when the reply is done");
    else if ((ir = upd_install(j, &rdok, err, sizeof err)) <= 0)
        ir < 0 ? upd_broken(err) : upd_fail(err);
    else
    {
        set_status(rdok || !j->readme ? "Updated - restarting LlamaC ..." : "Updated (README.md could not be written) - restarting LlamaC ...");
        upd_restart();
    }
    free(j->exe);
    free(j->readme);
    free(j);
}
static void upd_msg(WPARAM w, LPARAM l)
{
    if (w == 0)
        upd_check_done((UpdJob *)l);
    else
        upd_dl_done((UpdDl *)l);
}

/* ---------- start-up ---------- */
/* WinMain, before anything is loaded: after an update wait for the old process (it saves its chats on exit), then
   remove llamac.exe.old */
static void upd_startup_args(void)
{
    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    wchar_t exe[MAX_PATH], nw[MAX_PATH + 8], old[MAX_PATH + 8];
    for (int i = 1; argv && i + 1 < argc; i++)
    {
        if (!wcscmp(argv[i], L"--wait-pid"))
        {
            HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, (DWORD)wcstoul(argv[i + 1], NULL, 10));
            if (p)
            {
                WaitForSingleObject(p, 20000);
                CloseHandle(p);
            }
            i++;
        }
        else if (!wcscmp(argv[i], L"--updated"))
        {
            char *u = u_from(argv[i + 1]);
            snprintf(g_upd_from, sizeof g_upd_from, "%s", u ? u : "");
            free(u);
            i++;
        }
    }
    if (argv)
        LocalFree(argv);
    upd_exe_path(exe, nw, old);
    if (GetFileAttributesW(old) != INVALID_FILE_ATTRIBUTES)
        for (int i = 0; i < 10 && !DeleteFileW(old); i++)
            Sleep(200);
    DeleteFileW(nw);
}
/* WM_APP_INIT */
static void upd_init(void)
{
    if (G.updcheck)
        upd_check_start(0);
}
/* WM_APP_MODELS: the first status after start says what the update did (earlier it would be overwritten), and what
   happened to the saved prompts (presets.h prompts_ship_merge; also when the exe was replaced by hand) */
static void upd_after_models(void)
{
    char s[800], *cur;
    if (!g_upd_from[0] && !g_pm_note[0])
        return;
    cur = get_text(hStatus);
    s[0] = 0;
    if (g_upd_from[0])
        snprintf(s, sizeof s, "Updated from %s to %s  |  ", g_upd_from, upd_cur());
    snprintf(s + strlen(s), sizeof s - strlen(s), "%s%s%s", g_pm_note, g_pm_note[0] ? "  |  " : "", cur ? cur : "");
    g_pm_note[0] = 0;
    free(cur);
    set_status(s);
    g_upd_from[0] = 0;
}

#endif /* LLAMAC_UPDATE_H */
