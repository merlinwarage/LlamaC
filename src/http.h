/* http.h - WinHTTP URL parsing and requests */
#ifndef LLAMAC_HTTP_H
#define LLAMAC_HTTP_H

/* ---------- HTTP ---------- */
/* Reply size limits: a server that never ends a line (or a body) must not grow the heap until llamac dies.
   HTTP_MAX_LINE: one unfinished SSE line, or a whole non-streamed answer (/models, /props). HTTP_MAX_ERR: the body
   of a non-200 answer (only its message is shown). */
#define HTTP_MAX_LINE ((size_t)64 << 20)
#define HTTP_MAX_ERR ((size_t)1 << 20)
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
    if (snprintf(full, sizeof full, "%s%.*s%s", strstr(base, "://") ? "" : "http://", (int)bl, base, ep) >= (int)sizeof full)
        return 0; /* cut: it would name another path (callers say "invalid server URL") */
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
/* compat = PROV_*: a cloud API goes through the system proxy; llama-server and Ollama are local / LAN servers */
static DWORD http_access(int compat) { return prov_proxy(compat) ? WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY : WINHTTP_ACCESS_TYPE_NO_PROXY; }
#ifndef WINHTTP_OPTION_IPV6_FAST_FALLBACK
#define WINHTTP_OPTION_IPV6_FAST_FALLBACK 140 /* Windows 10 1903+; an older one refuses it and works as before */
#endif
/* every WinHTTP session. "localhost" is ::1 first, then 127.0.0.1, and llama-server / Ollama listen on 127.0.0.1 only:
   each new connection waited 2 s for ::1 to fail (measured), so nearly every message, as the server closes idle
   connections. With the option IPv4 is tried a moment later without waiting: 40 ms. An IPv6-only server still works. */
static HINTERNET http_open(const wchar_t *agent, DWORD access)
{
    HINTERNET s = WinHttpOpen(agent, access, NULL, NULL, 0);
    DWORD on = 1;
    if (s)
        WinHttpSetOption(s, WINHTTP_OPTION_IPV6_FAST_FALLBACK, &on, sizeof on);
    return s;
}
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
    HINTERNET ses = http_open(L"llamac/1.0", http_access(compat)), con = NULL, req = NULL;
    SB out = {0};
    int ok = 0;
    wchar_t *hd = auth_headers(key, body != NULL);
    char *safe = priv_out(url, body, NULL); /* privacy_ui.h */
    if (safe)
        body = safe;
    DWORD bl = body ? (DWORD)strlen(body) : 0;
    if (!ses)
    {
        free(hd);
        free(safe);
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
        int big = 0;
        while ((rd = WinHttpReadData(req, tmp, sizeof tmp, &got)) != FALSE && got)
        {
            if (out.n + got > (st == 200 ? HTTP_MAX_LINE : HTTP_MAX_ERR))
            {
                big = 1;
                break;
            }
            sb_add(&out, tmp, got);
        }
        ok = (st == 200 && rd && !big);
        if (st == 200 && big && err)
            snprintf(err, es, "the answer is larger than %u MB", (unsigned)(HTTP_MAX_LINE >> 20));
        else if (st == 200 && !rd && err)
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
        free(safe);
        return NULL;
    }
    if (!out.p)
    {
        free(safe);
        return xstrdup("");
    }
    if (safe)
        priv_restore_json(&out.p);
    free(safe);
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
    int compat; /* PROV_* */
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
static const char *conn_ep_chat(const Conn *c) { return prov_ep_chat(c->compat); }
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
/* The model combo shows short names (config.h model_short: a .gguf path as its file name); the full ids are kept
   here, in the combo's order (no CBS_SORT): item i is g_mids[i]. */
static char **g_mids;
static int g_nmids, g_cmids;
static void model_list_clear(void)
{
    for (int i = 0; i < g_nmids; i++)
        free(g_mids[i]);
    g_nmids = 0;
    SendMessageW(hModel, CB_RESETCONTENT, 0, 0);
}
/* adds a model id to the combo; returns its index, -1 when out of memory */
static int model_list_add(const char *id)
{
    char lab[512];
    wchar_t *w;
    int idx;
    if (g_nmids == g_cmids)
    {
        int nc = g_cmids ? g_cmids * 2 : 32;
        char **nm = (char **)realloc(g_mids, (size_t)nc * sizeof *nm);
        if (!nm)
            return -1;
        g_mids = nm;
        g_cmids = nc;
    }
    model_short(id, lab, sizeof lab);
    w = w_from(lab);
    idx = (int)SendMessageW(hModel, CB_ADDSTRING, 0, (LPARAM)w);
    free(w);
    if (idx < 0)
        return -1;
    if (idx != g_nmids)
    { /* never happens without CBS_SORT; keep the two in step anyway */
        SendMessageW(hModel, CB_DELETESTRING, (WPARAM)idx, 0);
        return -1;
    }
    g_mids[g_nmids++] = xstrdup(id);
    return idx;
}
static const char *model_id_at(int idx) { return idx >= 0 && idx < g_nmids ? g_mids[idx] : NULL; }
/* the combo's tooltip: the full id when the list shows a shorter name */
static void model_tip_update(void)
{
    const char *id = model_id_at((int)SendMessageW(hModel, CB_GETCURSEL, 0, 0));
    char lab[512], tip[700];
    if (id)
        model_short(id, lab, sizeof lab);
    if (id && strcmp(lab, id))
        snprintf(tip, sizeof tip, "Model: %.600s", id);
    else
        snprintf(tip, sizeof tip, "Model");
    main_tip(hModel, tip);
}
/* Copy combo item `idx` into G.model (the full id, not the short name shown). */
static void model_from_combo(int idx)
{
    const char *id = model_id_at(idx);
    if (!id)
        return;
    strncpy(G.model, id, sizeof G.model - 1);
    G.model[sizeof G.model - 1] = 0;
    model_tip_update();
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
    int compat;           /* PROV_* */
    char *models, *props; /* response bodies, NULL = failed */
    char err[400];        /* why the model list failed */
    int quiet;            /* a server check (srv_check): applied and reported only when something changed */
    /* Ollama: the model the context size is for (the chosen one, else the first listed), its context size (0 =
       unknown), vision (-1 unknown), and preload = load it first when the size is unknown (a send waits anyway) */
    char model[256];
    int octx, ovis, preload;
} ModelsJob;
static volatile LONG g_models_gen;
/* Ollama's context size for model m: the running model's context_length (/api/ps: what it was really loaded with),
   else num_ctx from its Modelfile parameters (/api/show); vision from /api/show capabilities. Names are compared with
   provider.h ollama_same. */
static int ollama_ps_ctx(ModelsJob *j, const char *m)
{
    char *b = http_req_cfg(j->url, j->key, j->compat, L"GET", "/api/ps", NULL, 15000, NULL, 0);
    J *r = b ? json_parse(b) : NULL;
    int n = 0;
    for (J *e = j_get(r, "models") ? j_get(r, "models")->child : NULL; e && !n; e = e->next)
    {
        const char *nm = j_str(j_get(e, "name")), *md = j_str(j_get(e, "model"));
        if ((nm && ollama_same(nm, m)) || (md && ollama_same(md, m)))
            n = (int)j_num(j_get(e, "context_length"), 0);
    }
    j_free(r);
    free(b);
    return n;
}
static void ollama_fetch(ModelsJob *j)
{
    J *r = json_parse(j->models), *d = j_get(r, "data");
    const char *first = NULL, *m = NULL;
    SB body = {0};
    char *b;
    for (J *e = d ? d->child : NULL; e; e = e->next)
    {
        const char *id = j_str(j_get(e, "id"));
        if (id && !first)
            first = id;
        if (id && j->model[0] && ollama_same(id, j->model))
            m = id;
    }
    if (!m)
        m = first; /* models_apply picks the first one too (a local server: no cost) */
    j->ovis = -1;
    if (m)
    {
        snprintf(j->model, sizeof j->model, "%s", m);
        sb_puts(&body, "{\"model\":");
        sb_json(&body, m);
        sb_putc(&body, '}');
        b = http_req_cfg(j->url, j->key, j->compat, L"POST", "/api/show", body.p, 15000, NULL, 0);
        if (b)
        {
            J *s = json_parse(b), *caps = j_get(s, "capabilities");
            const char *pa = j_str(j_get(s, "parameters")), *nc = pa ? strstr(pa, "num_ctx") : NULL;
            if (nc)
                j->octx = atoi(nc + 7 + strspn(nc + 7, " \t"));
            if (caps && caps->t == J_ARR)
            {
                j->ovis = 0;
                for (J *c = caps->child; c; c = c->next)
                    if (j_str(c) && !strcmp(j_str(c), "vision"))
                        j->ovis = 1;
            }
            j_free(s);
            free(b);
        }
        {
            int ps = ollama_ps_ctx(j, m);
            if (!ps && !j->octx && j->preload)
            { /* not loaded and no num_ctx: load it now (the send waits for that anyway), then ask again */
                SB lb = {0};
                sb_puts(&lb, "{\"model\":");
                sb_json(&lb, m);
                sb_putc(&lb, '}');
                free(http_req_cfg(j->url, j->key, j->compat, L"POST", "/api/generate", lb.p, 300000, NULL, 0));
                free(lb.p);
                ps = ollama_ps_ctx(j, m);
            }
            if (ps > 0)
                j->octx = ps;
        }
    }
    free(body.p);
    j_free(r);
}
static void models_fetch(ModelsJob *j)
{
    j->models = http_req_cfg(j->url, j->key, j->compat, L"GET", prov_ep_models(j->compat), NULL, 15000, j->err,
                             sizeof j->err);
    if (j->models && !j->compat)
        j->props = http_req_cfg(j->url, j->key, 0, L"GET", "/props", NULL, 15000, NULL, 0);
    if (j->models && j->compat == PROV_OLLAMA)
        ollama_fetch(j);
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
    int sel = -1, cnt = 0, compat = j->compat, strata = 0; /* strata: a listed model names Strata as its owner */
    char info[600], *err = j->err;
    model_list_clear();
    memset(srvdef, 0, sizeof srvdef);
    if (compat || j->props)
        effort_reset(); /* known only from llama-server's /props; a failed /props keeps them, as it keeps n_ctx and the
                           slot count (cleared, Think Off lost reasoning_effort "off" and the replay mode changed) */
    if (compat)
    { /* no /props: the context size comes from Settings > Context limit (Ollama: from /api/ps or /api/show);
         images are assumed to be understood unless Ollama says otherwise */
        g_nctx = compat == PROV_OLLAMA ? j->octx : 0;
        g_vision = compat == PROV_OLLAMA && j->ovis >= 0 ? j->ovis : 1;
        g_nslots = 0;
        setstr(&g_tmpl, "");
    }
    b = j->models; /* the job keeps ownership; freed by the caller */
    if (!b && compat && G.model[0])
    { /* some APIs do not list models for this key: the model typed in Settings is used as it is */
        SendMessageW(hModel, CB_SETCURSEL, (WPARAM)model_list_add(G.model), 0);
        model_tip_update();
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
        int idx = model_list_add(id);
        if (idx < 0)
            continue;
        if (!strcmp(id, G.model))
            sel = idx;
        if (j_str(j_get(m, "owned_by")) && !strcmp(j_str(j_get(m, "owned_by")), "strata"))
            strata = 1;
        cnt++;
    }
    if (sel < 0 && compat == PROV_OLLAMA && G.model[0])
    { /* Ollama lists "name:tag": a model saved as "name" is "name:latest" */
        for (int i = 0; i < g_nmids && sel < 0; i++)
            if (ollama_same(g_mids[i], G.model))
            {
                sel = i;
                model_from_combo(i);
            }
    }
    if (sel < 0 && !prov_autopick(compat) && G.model[0])
    { /* not in the list (the list may be partial): keep the model chosen in Settings, never switch a paid API silently */
        sel = model_list_add(G.model);
    }
    if (sel < 0 && cnt > 0 && prov_autopick(compat))
    { /* llama-server: usually one model; Ollama: local models, no cost; an API lists hundreds (some expensive): there
         the user picks one */
        sel = 0;
        model_from_combo(0);
    }
    if (sel >= 0)
        SendMessageW(hModel, CB_SETCURSEL, (WPARAM)sel, 0);
    model_tip_update();
    j_free(r);
    if (compat == PROV_OLLAMA)
    {
        if (j->octx > 0)
            snprintf(info, sizeof info, "Connected to Ollama  |  %d model(s)  |  n_ctx %d%s", cnt, j->octx, j->ovis > 0 ? "  |  vision" : "");
        else
            snprintf(info, sizeof info, "Connected to Ollama  |  %d model(s)  |  context size known once the model is loaded", cnt);
        set_status(info);
        return;
    }
    if (compat)
    { /* name the host: what is sent goes there */
        Url u;
        char *host = url_parse(G.url, "", &u) ? u_from(u.host) : NULL;
        snprintf(info, sizeof info, "Connected to %.120s (OpenAI-compatible API)  |  %d model(s)  |  %s", host ? host : G.url, cnt,
                 !G.model[0] ? "choose a model in the list above"
                 : G.ctx_limit > 0 ? "context limit from Settings" : "compresses at ~400k tokens (Settings > Context limit)");
        free(host);
        set_status(info);
        return;
    }
    snprintf(info, sizeof info, "Connected%s  |  %d model(s)%s", G.provider == PROV_STRATA ? " to Strata" : "", cnt,
             strata && G.provider == PROV_LLAMA ? "  |  this is a Strata server: choose Settings > Provider > Strata" : "");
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
        props_effort(r);              /* g_effort_off, levels for the Think menu (from the template when /props lists none) */
        effort_learned_apply(G.model); /* or the levels an error of this model named */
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
static ModelsJob *models_job_new(int quiet)
{
    ModelsJob *j = (ModelsJob *)calloc(1, sizeof *j);
    if (!j)
        return NULL;
    j->quiet = quiet;
    j->gen = InterlockedIncrement(&g_models_gen);
    snprintf(j->url, sizeof j->url, "%s", G.url);
    snprintf(j->key, sizeof j->key, "%s", G.key);
    j->compat = cfg_compat(&G);
    snprintf(j->model, sizeof j->model, "%s", G.model);
    return j;
}
/* ---------- server watch ----------
   llama-server can be restarted with another model or context size at any time. A send checks the server first when
   the last check is older than SRV_SEND_MS (actions.h do_send waits for it: a few ms on a LAN, connect timeout 1.5 s),
   so compression and fitting use the real n_ctx; activating the window and a failed request check too. A check that
   finds nothing changed applies nothing and says nothing (the model box is not rebuilt). While the server cannot be
   reached (connection error or 5xx, e.g. "Loading model"), it is asked again after 3, 6, 12, 24, then every 30 s. */
#define SRV_TIMER 7         /* main window timer: the next retry */
#define SRV_SEND_MS 15000   /* a send checks first when the last check is older */
#define SRV_ACTIVE_MS 60000 /* activating the window checks when the last check is older */
static int g_srv_ok;        /* the last check reached the server */
static DWORD g_srv_t;       /* GetTickCount of the last check that reached it */
static unsigned long long g_srv_sig; /* what was applied: model ids, n_ctx, slots, model path, template, modalities */
static int g_srv_retry;     /* seconds of the retry scheduled now (0 = none) */
static char g_srv_err[200]; /* why the last check failed */
static char g_srv_note[600]; /* "The server changed: ..." of the last check (a waiting send shows it again over "Generating") */
static unsigned long long srv_fnv(unsigned long long h, const char *s)
{
    for (; s && *s; s++)
        h = (h ^ (unsigned char)*s) * 1099511628211ULL;
    return (h ^ 0xFF) * 1099511628211ULL; /* a separator: "ab"+"c" differs from "a"+"bc" */
}
/* not the bodies themselves: llama-server's /v1/models has "created" = the time of the request */
static unsigned long long models_sig(const ModelsJob *j)
{
    unsigned long long h = 1469598103934665603ULL;
    char nb[64];
    J *r = json_parse(j->models), *d = j_get(r, "data");
    for (J *m = d ? d->child : NULL; m; m = m->next)
        h = srv_fnv(h, j_str(j_get(m, "id")));
    j_free(r);
    if (j->props)
    {
        J *p = json_parse(j->props), *mod = j_get(p, "modalities");
        snprintf(nb, sizeof nb, "%d/%d/%d/%d", (int)j_num(j_get(j_get(p, "default_generation_settings"), "n_ctx"), 0),
                 (int)j_num(j_get(p, "total_slots"), 0), mod && j_get(mod, "vision") && j_get(mod, "vision")->num != 0,
                 mod && j_get(mod, "audio") && j_get(mod, "audio")->num != 0);
        h = srv_fnv(h, nb);
        h = srv_fnv(h, j_str(j_get(p, "model_path")));
        h = srv_fnv(h, j_str(j_get(p, "chat_template")));
        j_free(p);
    }
    if (j->compat == PROV_OLLAMA)
    { /* Ollama: the chosen model's context size (it can be reloaded with another num_ctx) and vision */
        snprintf(nb, sizeof nb, "%d/%d", j->octx, j->ovis);
        h = srv_fnv(h, nb);
    }
    return h;
}
/* connection errors and 5xx come back by themselves; a 4xx (wrong key, wrong path) or a bad URL does not */
static int srv_retryable(const char *err)
{
    if (!strncmp(err, "invalid server URL", 18))
        return 0;
    return strncmp(err, "HTTP ", 5) != 0 || !strncmp(err, "HTTP 5", 6);
}
static void srv_retry_stop(void)
{
    if (g_srv_retry)
        KillTimer(hMain, SRV_TIMER);
    g_srv_retry = 0;
}
static void srv_retry_next(void)
{
    g_srv_retry = !g_srv_retry ? 3 : g_srv_retry >= 15 ? 30 : g_srv_retry * 2;
    SetTimer(hMain, SRV_TIMER, (UINT)g_srv_retry * 1000, NULL);
}
static void srv_result(ModelsJob *j)
{
    int was = g_srv_ok, compat = j->compat;
    char st[600];
    g_srv_note[0] = 0;
    if (j->models)
    {
        unsigned long long sig = models_sig(j);
        int on = g_nctx;
        char om[sizeof G.model];
        g_srv_ok = 1;
        g_srv_t = GetTickCount();
        g_srv_err[0] = 0;
        srv_retry_stop();
        if (j->quiet && was && sig == g_srv_sig)
            return; /* nothing changed: the model box and the status line stay as they are */
        memcpy(om, G.model, sizeof om);
        models_apply(j);
        if (j->quiet && was && g_srv_sig)
        { /* the server changed under us: say what changed (models_apply's status says the rest) */
            SB t = {0};
            if (strcmp(om, G.model))
                sb_printf(&t, "model %.120s -> %.120s", om[0] ? om : "(none)", G.model[0] ? G.model : "(none)");
            if (prov_watched(compat) && on != g_nctx)
                sb_printf(&t, "%sn_ctx %d -> %d", t.n ? ", " : "", on, g_nctx);
            if (compat == PROV_OLLAMA && on <= 0 && g_nctx > 0 && !strcmp(om, G.model))
                snprintf(st, sizeof st, "Ollama loaded %.120s with a %d-token context.", G.model, g_nctx); /* first load, not a change */
            else
                snprintf(st, sizeof st, "The server changed%s%s - the next request uses the new settings.", t.n ? ": " : " (model list or template)",
                         t.n ? t.p : "");
            free(t.p);
            set_status(st);
            snprintf(g_srv_note, sizeof g_srv_note, "%s", st);
        }
        g_srv_sig = sig;
        return;
    }
    g_srv_ok = 0;
    snprintf(g_srv_err, sizeof g_srv_err, "%s", j->err[0] ? j->err : "no answer");
    if (!j->quiet || !was)
        models_apply(j); /* as before: the model box is emptied, the status says why */
    if (srv_retryable(g_srv_err))
    {
        srv_retry_next();
        snprintf(st, sizeof st, "Server not reachable (%.200s) - trying again in %d s. Settings > Server URL if this goes on.", g_srv_err, g_srv_retry);
        set_status(st);
    }
    else if (j->quiet && was)
    { /* it answered, but refused (wrong key, path): the model box stays, the status says why */
        snprintf(st, sizeof st, "Server check failed: %.300s", g_srv_err);
        set_status(st);
    }
}
/* WM_APP_MODELS: only the newest refresh is applied; 1 = this was it (a send waiting for the check may go on) */
static int models_done(ModelsJob *j)
{
    int newest = j && j->gen == g_models_gen;
    if (newest)
        srv_result(j);
    models_job_free(j);
    return newest;
}
static void models_start(ModelsJob *j)
{
    HANDLE h = CreateThread(NULL, 0, models_thread, j, 0, NULL);
    if (h)
        CloseHandle(h);
    else
    { /* no thread: do it here, as before */
        models_fetch(j);
        PostMessageW(hMain, WM_APP_MODELS, 0, (LPARAM)j); /* the same path as the thread (a waiting send goes on) */
    }
}
/* refresh in the background; the status line says where it connects */
static void refresh_models(void)
{
    ModelsJob *j = models_job_new(0);
    char st[400];
    Url u;
    char *host;
    if (!j)
        return;
    srv_retry_stop(); /* a refresh by hand (or after Settings) starts the retries over */
    host = url_parse(j->url, "", &u) ? u_from(u.host) : NULL;
    snprintf(st, sizeof st, "Connecting to %.200s ...", host ? host : j->url);
    free(host);
    set_status(st);
    models_start(j);
}
/* a quiet check: nothing is shown unless the server changed or cannot be reached */
static void srv_check_x(int preload)
{
    ModelsJob *j = models_job_new(1);
    if (!j)
        return;
    j->preload = preload && j->compat == PROV_OLLAMA;
    if (g_srv_retry)
        KillTimer(hMain, SRV_TIMER); /* this check is the retry; its result schedules the next one */
    models_start(j);
}
static void srv_check(void) { srv_check_x(0); }
/* before a send: Ollama loads the model first when its context size is not known yet (the send waits for the
   load anyway), so compression and fitting know the size before the first request */
static void srv_check_send(void) { srv_check_x(1); }
/* llama-server and Ollama (an API's model list is long and does not change under a chat), never in a --run test.
   (Ollama without a known context size: do_send checks anyway, with srv_check_send) */
static int srv_check_due(DWORD age_ms)
{
    if (!prov_watched(G.provider) || g_ev_on)
        return 0;
    return !g_srv_ok || GetTickCount() - g_srv_t > age_ms;
}
static int srv_send_due(void) { return srv_check_due(SRV_SEND_MS) || (cfg_ollama(&G) && g_nctx <= 0 && !g_ev_on); }
/* the same, waiting for the answer (developer tool test mode needs n_ctx before it runs a tool) */
static void refresh_models_sync(void)
{
    ModelsJob *j = models_job_new(0);
    if (!j)
        return;
    models_fetch(j);
    models_done(j);
}

#endif /* LLAMAC_HTTP_H */
