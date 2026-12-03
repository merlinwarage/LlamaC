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
static int url_parse(const char *base, const char *ep, Url *u)
{
    char full[700];
    size_t bl = strlen(base);
    while (bl && base[bl - 1] == '/')
        bl--;
    snprintf(full, sizeof full, "%s%.*s%s", strstr(base, "://") ? "" : "http://", (int)bl, base, ep);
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
/* err (optional) receives why the request failed: connect error, timeout, or HTTP status + server message */
static char *http_req_x(const wchar_t *method, const char *ep, const char *body, DWORD recv_ms, char *err, size_t es)
{
    Url u;
    if (err && es)
        err[0] = 0;
    if (!url_parse(G.url, ep, &u))
    {
        if (err)
            snprintf(err, es, "invalid server URL");
        return NULL;
    }
    HINTERNET ses = WinHttpOpen(L"llamac/1.0", http_access(cfg_compat(&G)), NULL, NULL, 0), con = NULL, req = NULL;
    SB out = {0};
    int ok = 0;
    wchar_t *hd = auth_headers(G.key, body != NULL);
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
        while (WinHttpReadData(req, tmp, sizeof tmp, &got) && got)
            sb_add(&out, tmp, got);
        ok = (st == 200);
        if (!ok && err)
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
            snprintf(err, es, "cannot connect to %s", G.url);
        else if (e == ERROR_WINHTTP_TIMEOUT)
            snprintf(err, es, "no reply within %lu s (timeout)", (unsigned long)(recv_ms / 1000));
        else if (e == ERROR_WINHTTP_CANNOT_CONNECT)
            snprintf(err, es, "cannot connect to %s (server not running?)", G.url);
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
static void refresh_models(void)
{
    char *b;
    J *r;
    int sel = -1, cnt = 0, compat = cfg_compat(&G);
    char info[600], err[400];
    SendMessageW(hModel, CB_RESETCONTENT, 0, 0);
    memset(srvdef, 0, sizeof srvdef);
    if (compat)
    { /* no /props: the context size comes from Settings > Context limit; images are assumed to be understood */
        g_nctx = 0;
        g_vision = 1;
        g_nslots = 0;
        setstr(&g_tmpl, "");
    }
    b = http_req_x(L"GET", ep_models(&G), NULL, 15000, err, sizeof err);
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
    free(b);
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
    if (sel < 0 && cnt > 0)
    {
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
                 G.ctx_limit > 0 ? "context limit from Settings" : "set Settings > Context limit for compression and fitting");
        free(host);
        set_status(info);
        return;
    }
    snprintf(info, sizeof info, "Connected  |  %d model(s)", cnt);
    b = http_req(L"GET", "/props", NULL);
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
        srv_parse(r, srvdef);
        snprintf(info + strlen(info), sizeof info - strlen(info), "  |  n_ctx %d%s%s", (int)nctx, vis ? "  |  vision" : "", aud ? "  |  audio" : "");
        snprintf(info + strlen(info), sizeof info - strlen(info), "  |  server defaults: temp %s, top_k %s, top_p %s, min_p %s, repeat %s",
                 srvdef[fidx("temp")][0] ? srvdef[fidx("temp")] : "?", srvdef[fidx("top_k")][0] ? srvdef[fidx("top_k")] : "?",
                 srvdef[fidx("top_p")][0] ? srvdef[fidx("top_p")] : "?", srvdef[fidx("min_p")][0] ? srvdef[fidx("min_p")] : "?",
                 srvdef[fidx("rep")][0] ? srvdef[fidx("rep")] : "?");
        j_free(r);
        free(b);
    }
    set_status(info);
}

#endif /* LLAMAC_HTTP_H */
