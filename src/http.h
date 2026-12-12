/* http.h - WinHTTP URL parsing and requests */
#ifndef LLAMAC_HTTP_H
#define LLAMAC_HTTP_H

/* ---------- HTTP ---------- */
typedef struct
{
    wchar_t host[256], path[1024];
    INTERNET_PORT port;
    int secure;
} Url;
static int url_crack(const char *full, Url *u)
{
    wchar_t *w = w_from(full);
    URL_COMPONENTS uc;
    memset(&uc, 0, sizeof uc);
    uc.dwStructSize = sizeof uc;
    uc.lpszHostName = u->host;
    uc.dwHostNameLength = 256;
    uc.lpszUrlPath = u->path;
    uc.dwUrlPathLength = 1024;
    BOOL ok = WinHttpCrackUrl(w, 0, 0, &uc);
    free(w);
    if (!ok)
        return 0;
    u->port = uc.nPort;
    u->secure = (uc.nScheme == INTERNET_SCHEME_HTTPS);
    return 1;
}
/* base (the server URL in the settings, trailing '/' dropped) + endpoint path */
static int url_parse(const char *base, const char *ep, Url *u)
{
    char full[700];
    size_t bl = strlen(base);
    while (bl && base[bl - 1] == '/')
        bl--;
    snprintf(full, sizeof full, "%s%.*s%s", strstr(base, "://") ? "" : "http://", (int)bl, base, ep);
    return url_crack(full, u);
}
/* a URL used exactly as written (MCP over HTTP): "/mcp" and "/mcp/" can be different routes, and the path holds
   the query, so "?token=abc" must stay last (url_parse(url, "/") sent "/mcp/" and "?token=abc/"). Empty path = "/". */
static int url_parse_exact(const char *url, Url *u)
{
    char full[700];
    if (snprintf(full, sizeof full, "%s%s", strstr(url, "://") ? "" : "http://", url) >= (int)sizeof full || !url_crack(full, u))
        return 0;
    if (!u->path[0])
        wcscpy(u->path, L"/");
    return 1;
}
/* llama-server is reached directly (usually this PC or the LAN). An OpenAI-compatible API is usually a cloud
   service: Windows' proxy settings apply (direct when none is set), as they do in a browser. */
#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4 /* Windows 8.1+ */
#endif
static DWORD http_access(int compat) { return compat ? WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY : WINHTTP_ACCESS_TYPE_NO_PROXY; }
/* what a WinHTTP / Win32 error code means, for status messages ("" when not one of these) */
static const char *winhttp_err(DWORD e)
{
    switch (e)
    {
    case 12002: return "timeout";
    case 12005: case 12006: return "invalid URL";
    case 12007: return "host name not found (check the URL, DNS or proxy)";
    case 12029: return "cannot connect (server down, wrong port, or a firewall / proxy blocks it)";
    case 12030: return "connection aborted";
    case 12031: return "connection reset";
    case 12152: return "invalid reply from the server";
    case 12153: case 87: return "invalid request header - check the API key for invisible or non-ASCII characters";
    case 12157: case 12175: return "secure connection (TLS) failed - a proxy or antivirus may intercept HTTPS";
    case 12178: return "proxy auto-configuration failed";
    case 12180: return "proxy auto-detection failed";
    default: return "";
    }
}
static wchar_t *auth_headers(const char *key, int json)
{
    SB h = {0};
    if (json)
        sb_puts(&h, "Content-Type: application/json\r\n");
    if (key[0])
    {
        sb_puts(&h, "Authorization: Bearer ");
        sb_puts(&h, key);
        sb_puts(&h, "\r\n");
    }
    wchar_t *w = w_from(sbs(&h));
    free(h.p);
    return w;
}
/* err (optional) receives why the request failed: connect error, timeout, or HTTP status + server message.
   Takes the server explicitly, so a background thread can use a copy of the settings. */
static char *http_req_cfg(const char *url, const char *key, int compat, const wchar_t *method, const char *ep, const char *body,
                          DWORD recv_ms, char *err, size_t es)
{
    Url u;
    if (err && es)
        err[0] = 0;
    if (!url_parse(url, ep, &u))
    {
        if (err)
            snprintf(err, es, "invalid server URL");
        return NULL;
    }
    HINTERNET ses = WinHttpOpen(L"llamac/1.0", http_access(compat), NULL, NULL, 0), con = NULL, req = NULL;
    SB out = {0};
    int ok = 0;
    wchar_t *hd = auth_headers(key, body != NULL);
    DWORD bl = body ? (DWORD)strlen(body) : 0;
    if (!ses)
    {
        free(hd);
        return NULL;
    }
    WinHttpSetTimeouts(ses, 1500, 1500, 5000, (int)recv_ms);
    con = WinHttpConnect(ses, u.host, u.port, 0);
    if (con)
        req = WinHttpOpenRequest(con, method, u.path, NULL, NULL, NULL, u.secure ? WINHTTP_FLAG_SECURE : 0);
    if (req && WinHttpSendRequest(req, hd, (DWORD)-1, (LPVOID)body, bl, bl, 0) && WinHttpReceiveResponse(req, NULL))
    {
        DWORD st = 0, sz = sizeof st, got;
        char tmp[4096];
        WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &st, &sz, NULL);
        BOOL rd;
        while ((rd = WinHttpReadData(req, tmp, sizeof tmp, &got)) != FALSE && got)
            sb_add(&out, tmp, got);
        ok = (st == 200 && rd);
        if (st == 200 && !rd && err)
        { /* the connection broke inside the body: a cut /models or /props must not read as an empty answer */
            DWORD e = GetLastError();
            snprintf(err, es, "the connection was lost while reading the answer: %s (error %lu)", *winhttp_err(e) ? winhttp_err(e) : "network error", (unsigned long)e);
        }
        else if (!ok && err)
        { /* llama-server / OpenAI style: {"error":{"message":"..."}} */
            J *r = out.p ? json_parse(out.p) : NULL;
            const char *m = j_str(j_get(j_get(r, "error"), "message"));
            snprintf(err, es, "HTTP %lu: %.300s", (unsigned long)st, m ? m : out.p ? out.p : "");
            j_free(r);
        }
    }
    else if (err)
    {
        DWORD e = GetLastError();
        if (!con || !req)
            snprintf(err, es, "cannot connect to %s", url);
        else if (e == ERROR_WINHTTP_TIMEOUT)
            snprintf(err, es, "no reply within %lu s (timeout)", (unsigned long)(recv_ms / 1000));
        else if (e == ERROR_WINHTTP_CANNOT_CONNECT)
            snprintf(err, es, "cannot connect to %s (server not running?)", url);
        else
            snprintf(err, es, "network error %lu %s", (unsigned long)e, winhttp_err(e));
    }
    if (req)
        WinHttpCloseHandle(req);
    if (con)
        WinHttpCloseHandle(con);
    WinHttpCloseHandle(ses);
    free(hd);
    if (!ok)
    {
        free(out.p);
        return NULL;
    }
    if (!out.p)
        return xstrdup("");
    return out.p;
}
/* the server in the settings (UI thread) */
/* the server URL, API key and server type, copied together. Settings OK fills a copy of the settings and swaps it into
   G under this lock (settings_ui.h), so a request starting on the worker, a tool thread or the summary thread never
   sees a half-written URL, an uncleaned key, or the key of one host with the URL of another. Only the UI thread writes G. */
static SRWLOCK g_conn_lk = SRWLOCK_INIT;
typedef struct
{
    char url[sizeof G.url];
    char key[sizeof G.key];
    int compat;
} Conn;
static void conn_get(Conn *c)
{
    AcquireSRWLockShared(&g_conn_lk);
    memcpy(c->url, G.url, sizeof c->url);
    memcpy(c->key, G.key, sizeof c->key);
    c->compat = cfg_compat(&G);
    ReleaseSRWLockShared(&g_conn_lk);
}
static void conn_wipe(Conn *c) { SecureZeroMemory(c->key, sizeof c->key); }
static const char *conn_ep_chat(const Conn *c) { return c->compat ? "/chat/completions" : "/v1/chat/completions"; }
static char *http_req_x(const wchar_t *method, const char *ep, const char *body, DWORD recv_ms, char *err, size_t es)
{
    Conn c;
    char *r;
    conn_get(&c);
    r = http_req_cfg(c.url, c.key, c.compat, method, ep, body, recv_ms, err, es);
    conn_wipe(&c);
    return r;
}
static char *http_req_t(const wchar_t *method, const char *ep, const char *body, DWORD recv_ms)
{
    return http_req_x(method, ep, body, recv_ms, NULL, 0);
}
static char *http_req(const wchar_t *method, const char *ep, const char *body)
{
    return http_req_t(method, ep, body, 15000);
}
/* Copy combo item `idx` into G.model; buffer sized from the real length (long model names overflowed a fixed one). */
static void model_from_combo(int idx)
{
    LRESULT n = SendMessageW(hModel, CB_GETLBTEXTLEN, (WPARAM)idx, 0);
    if (n == CB_ERR || n < 0)
        return;
    wchar_t *w = (wchar_t *)malloc(((size_t)n + 1) * sizeof(wchar_t));
    if (!w)
        return;
    SendMessageW(hModel, CB_GETLBTEXT, (WPARAM)idx, (LPARAM)w);
    char *u = u_from(w);
    free(w);
    if (u)
    {
        strncpy(G.model, u, sizeof G.model - 1);
        G.model[sizeof G.model - 1] = 0;
        free(u);
    }
}
/* ---------- model list and server properties, fetched in the background ----------
   At start-up, after Settings and on the refresh button. A server that does not answer (remote, or not started)
   used to freeze the window for up to the request timeouts. The thread works on a copy of the settings; the UI
   thread applies the result (combo, n_ctx, vision, status). Each refresh has a number: a late answer of an older
   one (e.g. before the URL was changed) is dropped. */
typedef struct
{
    LONG gen;
    char url[256], key[256];
    int compat;
    char *models, *props; /* response bodies, NULL = failed */
    char err[400];        /* why the model list failed */
} ModelsJob;
static volatile LONG g_models_gen;
static void models_fetch(ModelsJob *j)
{
    j->models = http_req_cfg(j->url, j->key, j->compat, L"GET", j->compat ? "/models" : "/v1/models", NULL, 15000, j->err, sizeof j->err);
    if (j->models && !j->compat)
        j->props = http_req_cfg(j->url, j->key, 0, L"GET", "/props", NULL, 15000, NULL, 0);
}
static void models_job_free(ModelsJob *j)
{
    if (!j)
        return;
    free(j->models);
    free(j->props);
    SecureZeroMemory(j->key, sizeof j->key);
    free(j);
}
static void models_apply(ModelsJob *j)
{
    char *b;
    J *r;
    int sel = -1, cnt = 0, compat = j->compat;
    char info[600], *err = j->err;
    SendMessageW(hModel, CB_RESETCONTENT, 0, 0);
    memset(srvdef, 0, sizeof srvdef);
    effort_reset(); /* known only from llama-server's /props */
    if (compat)
    { /* no /props: the context size comes from Settings > Context limit; images are assumed to be understood */
        g_nctx = 0;
        g_vision = 1;
        g_nslots = 0;
        setstr(&g_tmpl, "");
    }
    b = j->models; /* the job keeps ownership; freed by the caller */
    if (!b && compat && G.model[0])
    { /* some APIs do not list models for this key: the model typed in Settings is used as it is */
        wchar_t *w = w_from(G.model);
        SendMessageW(hModel, CB_SETCURSEL, (WPARAM)SendMessageW(hModel, CB_ADDSTRING, 0, (LPARAM)w), 0);
        free(w);
        snprintf(info, sizeof info, "Model list not available (%.200s) - using the model from Settings: %.100s", err, G.model);
        set_status(info);
        return;
    }
    if (!b)
    {
        snprintf(info, sizeof info, "Server not reachable - check Settings > Server URL (and API key). %.300s", err);
        set_status(info);
        return;
    }
    r = json_parse(b);
    J *d = j_get(r, "data");
    for (J *m = d ? d->child : NULL; m; m = m->next)
    {
        const char *id = j_str(j_get(m, "id"));
        if (!id)
            continue;
        wchar_t *w = w_from(id);
        int idx = (int)SendMessageW(hModel, CB_ADDSTRING, 0, (LPARAM)w);
        free(w);
        if (!strcmp(id, G.model))
            sel = idx;
        cnt++;
    }
    if (sel < 0 && compat && G.model[0])
    { /* not in the list (the list may be partial): keep the model chosen in Settings, never switch a paid API silently */
        wchar_t *w = w_from(G.model);
        sel = (int)SendMessageW(hModel, CB_ADDSTRING, 0, (LPARAM)w);
        free(w);
    }
    if (sel < 0 && cnt > 0 && !compat)
    { /* llama-server: usually one model; an API lists hundreds (some expensive): there the user picks one */
        sel = 0;
        model_from_combo(0);
    }
    if (sel >= 0)
        SendMessageW(hModel, CB_SETCURSEL, (WPARAM)sel, 0);
    j_free(r);
    if (compat)
    { /* name the host: what is sent goes there */
        Url u;
        char *host = url_parse(G.url, "", &u) ? u_from(u.host) : NULL;
        snprintf(info, sizeof info, "Connected to %.120s (OpenAI-compatible API)  |  %d model(s)  |  %s", host ? host : G.url, cnt,
                 !G.model[0] ? "choose a model in the list above"
                 : G.ctx_limit > 0 ? "context limit from Settings" : "set Settings > Context limit for compression and fitting");
        free(host);
        set_status(info);
        return;
    }
    snprintf(info, sizeof info, "Connected  |  %d model(s)", cnt);
    b = j->props;
    if (b)
    {
        r = json_parse(b);
        double nctx = j_num(j_get(j_get(r, "default_generation_settings"), "n_ctx"), 0);
        g_nctx = (int)nctx;
        J *mod = j_get(r, "modalities");
        int vis = mod && j_get(mod, "vision") && j_get(mod, "vision")->num != 0;
        g_vision = vis;
        g_nslots = (int)j_num(j_get(r, "total_slots"), 0);
        int aud = mod && j_get(mod, "audio") && j_get(mod, "audio")->num != 0;
        const char *tp = j_str(j_get(r, "chat_template"));
        setstr(&g_tmpl, tp ? tp : "");
        props_effort(r); /* g_effort_off, levels for the Think menu */
        srv_parse(r, srvdef);
        snprintf(info + strlen(info), sizeof info - strlen(info), "  |  n_ctx %d%s%s", (int)nctx, vis ? "  |  vision" : "", aud ? "  |  audio" : "");
        snprintf(info + strlen(info), sizeof info - strlen(info), "  |  server defaults: temp %s, top_k %s, top_p %s, min_p %s, repeat %s",
                 srvdef[fidx("temp")][0] ? srvdef[fidx("temp")] : "?", srvdef[fidx("top_k")][0] ? srvdef[fidx("top_k")] : "?",
                 srvdef[fidx("top_p")][0] ? srvdef[fidx("top_p")] : "?", srvdef[fidx("min_p")][0] ? srvdef[fidx("min_p")] : "?",
                 srvdef[fidx("rep")][0] ? srvdef[fidx("rep")] : "?");
        j_free(r);
    }
    set_status(info);
}

static DWORD WINAPI models_thread(LPVOID arg)
{
    ModelsJob *j = (ModelsJob *)arg;
    models_fetch(j);
    if (!PostMessageW(hMain, WM_APP_MODELS, 0, (LPARAM)j))
        models_job_free(j); /* window gone */
    return 0;
}
static ModelsJob *models_job_new(void)
{
    ModelsJob *j = (ModelsJob *)calloc(1, sizeof *j);
    if (!j)
        return NULL;
    j->gen = InterlockedIncrement(&g_models_gen);
    snprintf(j->url, sizeof j->url, "%s", G.url);
    snprintf(j->key, sizeof j->key, "%s", G.key);
    j->compat = cfg_compat(&G);
    return j;
}
/* WM_APP_MODELS: only the newest refresh is applied */
static void models_done(ModelsJob *j)
{
    if (j && j->gen == g_models_gen)
        models_apply(j);
    models_job_free(j);
}
/* refresh in the background; the status line says where it connects */
static void refresh_models(void)
{
    ModelsJob *j = models_job_new();
    HANDLE h;
    char st[400];
    Url u;
    char *host;
    if (!j)
        return;
    host = url_parse(j->url, "", &u) ? u_from(u.host) : NULL;
    snprintf(st, sizeof st, "Connecting to %.200s ...", host ? host : j->url);
    free(host);
    set_status(st);
    h = CreateThread(NULL, 0, models_thread, j, 0, NULL);
    if (h)
        CloseHandle(h);
    else
    { /* no thread: do it here, as before */
        models_fetch(j);
        models_done(j);
    }
}
/* the same, waiting for the answer (developer tool test mode needs n_ctx before it runs a tool) */
static void refresh_models_sync(void)
{
    ModelsJob *j = models_job_new();
    if (!j)
        return;
    models_fetch(j);
    models_done(j);
}

#endif /* LLAMAC_HTTP_H */
