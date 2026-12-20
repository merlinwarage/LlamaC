/* mcp_stdio.h - MCP over stdio: child process, pipes, newline-delimited JSON-RPC */
#ifndef LLAMAC_MCP_STDIO_H
#define LLAMAC_MCP_STDIO_H

/* append one command-line argument, quoted for CreateProcess. forcmd: the line goes through cmd.exe (npx & co. are
   .cmd files), which treats & | < > ^ ( ) as operators outside quotes, and a batch file's %* splits on , ; = - so
   such arguments are quoted too ("https://host/sse?a=1&b=2" ran "b=2" as a second command). %VAR% still expands:
   cmd has no escape for it inside quotes. */
static void mcp_wq_x(SB *s, const char *a, int forcmd)
{
    size_t bs = 0, k;
    if (*a && !strpbrk(a, forcmd ? " \t\"&|<>^(),;=" : " \t\""))
    {
        sb_puts(s, a);
        return;
    }
    sb_putc(s, '"');
    for (; *a; a++)
    {
        if (*a == '\\')
        {
            bs++;
            continue;
        }
        if (*a == '"')
        {
            for (k = 0; k < bs * 2 + 1; k++)
                sb_putc(s, '\\');
            sb_putc(s, '"');
            bs = 0;
            continue;
        }
        for (k = 0; k < bs; k++)
            sb_putc(s, '\\');
        bs = 0;
        sb_putc(s, *a);
    }
    for (k = 0; k < bs * 2; k++)
        sb_putc(s, '\\');
    sb_putc(s, '"');
}
static void mcp_wq(SB *s, const char *a) { mcp_wq_x(s, a, 0); }
static void mcp_wadd(wchar_t **o, size_t *len, size_t *cap, const wchar_t *s, size_t n)
{
    if (*len + n + 1 > *cap)
    {
        while (*len + n + 1 > *cap)
            *cap *= 2;
        *o = (wchar_t *)realloc(*o, *cap * sizeof(wchar_t));
    }
    memcpy(*o + *len, s, n * sizeof(wchar_t));
    *len += n;
}
/* parent environment + the "env" object of the server config */
static wchar_t *mcp_envblock(J *env)
{
    wchar_t *keys[64], *o, *pe;
    size_t nk = 0, len = 0, cap = 8192;
    if (!env || env->t != J_OBJ || !env->child)
        return NULL;
    o = (wchar_t *)malloc(cap * sizeof(wchar_t));
    for (J *e = env->child; e && nk < 64; e = e->next)
        if (e->key && e->t == J_STR)
            keys[nk++] = w_from(e->key);
    pe = GetEnvironmentStringsW();
    if (pe)
    {
        for (wchar_t *q = pe; *q; q += wcslen(q) + 1)
        {
            int skip = 0;
            for (size_t i = 0; i < nk && !skip; i++)
            {
                size_t kl = wcslen(keys[i]);
                if (kl && !_wcsnicmp(q, keys[i], kl) && q[kl] == L'=')
                    skip = 1;
            }
            if (!skip)
                mcp_wadd(&o, &len, &cap, q, wcslen(q) + 1);
        }
        FreeEnvironmentStringsW(pe);
    }
    for (J *e = env->child; e; e = e->next)
    {
        if (!e->key || e->t != J_STR)
            continue;
        SB kv = {0};
        sb_puts(&kv, e->key);
        sb_putc(&kv, '=');
        sb_puts(&kv, e->str ? e->str : "");
        wchar_t *w = w_from(sbs(&kv));
        mcp_wadd(&o, &len, &cap, w, wcslen(w) + 1);
        free(w);
        free(kv.p);
    }
    mcp_wadd(&o, &len, &cap, L"", 1); /* block terminator */
    for (size_t i = 0; i < nk; i++)
        free(keys[i]);
    return o;
}

static int mcp_stdio_write(McpSrv *s, const char *json)
{
    DWORD w = 0;
    int ok;
    EnterCriticalSection(&s->wlock);
    ok = s->hin && WriteFile(s->hin, json, (DWORD)strlen(json), &w, NULL) && w == strlen(json) && WriteFile(s->hin, "\n", 1, &w, NULL);
    LeaveCriticalSection(&s->wlock);
    return ok;
}
static void mcp_on_line(McpSrv *s, const char *line)
{
    J *r = json_parse(line), *id, *meth;
    if (!r)
        return;
    id = j_get(r, "id");
    meth = j_get(r, "method");
    if (id && !meth)
    { /* response to one of our requests */
        if (id->t == J_NUM && (LONG)id->num == s->want_id)
        { /* stored as "<id>\n<line>": a late reply to a request that timed out can pass this check just before the
             next request starts; mcp_stdio_exchange drops it by the id it carries */
            SB v = {0};
            char *old;
            sb_printf(&v, "%ld\n", (long)(LONG)id->num);
            sb_puts(&v, line);
            old = (char *)InterlockedExchangePointer((PVOID volatile *)&s->resp, v.p);
            free(old);
            SetEvent(s->ev);
        }
    }
    else if (id && meth)
    { /* server -> client request: answer ping, refuse the rest */
        SB o = {0};
        const char *m = j_str(meth);
        sb_puts(&o, "{\"jsonrpc\":\"2.0\",\"id\":");
        j_dump(&o, id);
        if (m && !strcmp(m, "ping"))
            sb_puts(&o, ",\"result\":{}}");
        else
            sb_puts(&o, ",\"error\":{\"code\":-32601,\"message\":\"Method not supported by this client\"}}");
        mcp_stdio_write(s, sbs(&o));
        free(o.p);
    }
    j_free(r);
}
static DWORD WINAPI mcp_reader(LPVOID arg)
{
    McpSrv *s = (McpSrv *)arg;
    SB buf = {0};
    char tmp[65536];
    DWORD got;
    size_t scan = 0; /* bytes of buf already searched for a newline: a long line is not rescanned on every read */
    while (ReadFile(s->hout, tmp, sizeof tmp, &got, NULL) && got)
    {
        char *start, *nl;
        sb_add(&buf, tmp, got);
        start = buf.p;
        while ((nl = (char *)memchr(buf.p + scan, '\n', buf.n - scan)) != NULL)
        {
            *nl = 0;
            if (nl > start && nl[-1] == '\r')
                nl[-1] = 0;
            if (*start == '{')
                mcp_on_line(s, start);
            start = nl + 1;
            scan = (size_t)(start - buf.p);
        }
        {
            size_t rest = (size_t)(buf.p + buf.n - start);
            memmove(buf.p, start, rest);
            buf.n = rest;
            buf.p[rest] = 0;
            scan = rest;
        }
        if (buf.n > 64u * 1024 * 1024)
        { /* one message over 64 MB: dropped (the HTTP transport caps at 32 MB) */
            buf.n = scan = 0;
            buf.p[0] = 0;
        }
    }
    free(buf.p);
    InterlockedExchange(&s->dead, 1);
    SetEvent(s->ev);
    return 0;
}

static int fs_root(wchar_t *rfull, wchar_t *rfinal); /* tools_fs.h */
static int mcp_stdio_open(McpSrv *s, J *cfg, char *err, size_t es)
{
    SECURITY_ATTRIBUTES sa;
    HANDLE inR = NULL, inW = NULL, outR = NULL, outW = NULL, nul = NULL;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    SB cl = {0};
    wchar_t *wcmd, found[MAX_PATH], *wcl;
    J *args = j_get(cfg, "args");
    const char *cmd = j_str(j_get(cfg, "command")), *cwd = j_str(j_get(cfg, "cwd"));
    int direct, ok;
    memset(&sa, 0, sizeof sa);
    sa.nLength = sizeof sa;
    sa.bInheritHandle = TRUE;
    wcmd = w_from(cmd);
    {
        DWORD n = SearchPathW(NULL, wcmd, L".exe", MAX_PATH, found, NULL);
        direct = (n > 0 && n < MAX_PATH);
    }
    free(wcmd);
    if (direct)
        mcp_wq(&cl, cmd);
    else
    {
        sb_puts(&cl, "cmd.exe /d /s /c \"");
        mcp_wq_x(&cl, cmd, 1);
    } /* npx & co. are .cmd files */
    for (J *a = args ? args->child : NULL; a; a = a->next)
        if (j_str(a))
        {
            sb_putc(&cl, ' ');
            mcp_wq_x(&cl, j_str(a), !direct);
        }
    if (!direct)
        sb_putc(&cl, '"');
    wcl = w_from(sbs(&cl));
    free(cl.p);
    s->env = mcp_envblock(j_get(cfg, "env"));
    s->nocwd = !(cwd && *cwd);
    if (!s->nocwd)
        s->cwd = w_from(cwd);
    else if (G.fsroot[0])
    { /* no "cwd": the root folder, so relative paths in its results (playwright's .playwright-mcp\ files) are the ones
         the file tools reach. Before (2026-12-12), servers ran in llamac's folder: a 1.7B model went looking for the
         console log a navigate result named and wandered through the project instead (find, grep, README ...). */
        wchar_t root[MAX_PATH];
        DWORD at;
        if (fs_root(root, NULL) && (at = GetFileAttributesW(root)) != INVALID_FILE_ATTRIBUTES && (at & FILE_ATTRIBUTE_DIRECTORY))
            s->cwd = _wcsdup(root);
    }
    if (!CreatePipe(&inR, &inW, &sa, 0) || !CreatePipe(&outR, &outW, &sa, 0))
    {
        if (inR)
        { /* the first pipe was made: close it */
            CloseHandle(inR);
            CloseHandle(inW);
        }
        snprintf(err, es, "cannot create pipes");
        free(wcl);
        return 0;
    }
    SetHandleInformation(inW, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(outR, HANDLE_FLAG_INHERIT, 0);
    nul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = inR;
    si.hStdOutput = outW;
    si.hStdError = nul;
    memset(&pi, 0, sizeof pi);
    ok = CreateProcessW(NULL, wcl, NULL, NULL, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT, s->env, s->cwd, &si, &pi);
    free(wcl);
    CloseHandle(inR);
    CloseHandle(outW);
    if (nul != INVALID_HANDLE_VALUE)
        CloseHandle(nul);
    if (!ok)
    {
        snprintf(err, es, "cannot start \"%.100s\" (error %lu)", cmd, GetLastError());
        CloseHandle(inW);
        CloseHandle(outR);
        return 0;
    }
    s->job = CreateJobObjectW(NULL, NULL); /* the whole process tree dies with the job / with llamac */
    if (s->job)
    {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION jl;
        memset(&jl, 0, sizeof jl);
        jl.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(s->job, JobObjectExtendedLimitInformation, &jl, sizeof jl);
        if (!AssignProcessToJobObject(s->job, pi.hProcess))
        { /* no job: mcp_srv_stop then ends the process itself */
            CloseHandle(s->job);
            s->job = NULL;
        }
    }
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    s->hproc = pi.hProcess;
    s->hin = inW;
    s->hout = outR;
    s->ev = CreateEventW(NULL, FALSE, FALSE, NULL);
    s->hrd = CreateThread(NULL, 0, mcp_reader, s, 0, NULL);
    return s->hrd != NULL;
}
static char *mcp_stdio_exchange(McpSrv *s, long id, const char *msg, int timeout_ms, int cancel, char *err, size_t es)
{
    DWORD t0;
    if (!s->hin || s->dead)
    {
        snprintf(err, es, "server process is not running");
        return NULL;
    }
    if (!id)
    {
        return mcp_stdio_write(s, msg) ? xstrdup("") : NULL;
    }
    InterlockedExchange(&s->want_id, (LONG)id); /* first: a reply for the old id is not stored after the clear */
    {
        char *old = (char *)InterlockedExchangePointer((PVOID volatile *)&s->resp, NULL);
        free(old);
    }
    if (!mcp_stdio_write(s, msg))
    {
        snprintf(err, es, "cannot write to the server");
        return NULL;
    }
    t0 = GetTickCount();
    for (;;)
    {
        char *r;
        WaitForSingleObject(s->ev, 100);
        r = (char *)InterlockedExchangePointer((PVOID volatile *)&s->resp, NULL);
        if (r)
        {
            char *nl = strchr(r, '\n');
            if (nl && strtol(r, NULL, 10) == (long)(LONG)id)
            {
                char *v = xstrdup(nl + 1);
                free(r);
                return v;
            }
            free(r); /* an earlier request's late reply: keep waiting for ours */
            continue;
        }
        if (s->dead)
        {
            snprintf(err, es, "server process exited");
            return NULL;
        }
        if (cancel && g_stop)
        {
            snprintf(err, es, "cancelled");
            return NULL;
        }
        if (GetTickCount() - t0 > (DWORD)timeout_ms)
        {
            snprintf(err, es, "timeout after %d s", timeout_ms / 1000);
            return NULL;
        }
    }
}
static void mcp_srv_stop(McpSrv *s)
{
    if (s->hin)
    {
        CloseHandle(s->hin);
        s->hin = NULL;
    } /* EOF on stdin = polite shutdown request */
    if (s->hproc)
    {
        if (WaitForSingleObject(s->hproc, 300) == WAIT_TIMEOUT && !s->job)
            TerminateProcess(s->hproc, 1); /* no job to kill it (none could be made or assigned): it ignored EOF */
        CloseHandle(s->hproc);
        s->hproc = NULL;
    }
    if (s->job)
    {
        CloseHandle(s->job);
        s->job = NULL;
    } /* kills anything still running */
    if (s->hrd)
    {
        if (WaitForSingleObject(s->hrd, 1500) == WAIT_TIMEOUT)
        { /* something outside the job still holds the pipe: unblock the reader before s is freed */
            CancelSynchronousIo(s->hrd);
            WaitForSingleObject(s->hrd, 5000);
        }
        CloseHandle(s->hrd);
        s->hrd = NULL;
    }
    if (s->hout)
    {
        CloseHandle(s->hout);
        s->hout = NULL;
    }
    if (s->ev)
    {
        CloseHandle(s->ev);
        s->ev = NULL;
    }
    free(InterlockedExchangePointer((PVOID volatile *)&s->resp, NULL));
}

#endif /* LLAMAC_MCP_STDIO_H */
