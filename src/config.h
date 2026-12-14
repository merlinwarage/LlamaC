/* config.h - Settings struct, field table, serialisation (portable) */
#ifndef LLAMAC_CONFIG_H
#define LLAMAC_CONFIG_H

/* ======================= settings ======================= */
typedef struct
{
    char url[256], key[256], model[512], sys[4096], sysname[80], stop[256], custom[2048], kwargs[512], rfmt[24];
    /* sampling overrides are strings: EMPTY = "not set -> use the llama-server value" */
    char temp[24], top_k[24], top_p[24], min_p[24], rep[24], pres[24], freq[24], dry[24], maxtok[24], seed[24];
    int dark, thoughts, stats, smartpaste;
    char fsroot[512], toolmax[24];           /* file-tool root folder, max tool rounds per message */
    int tools_on, fswrite, autoappr, mem_on; /* enable tools, allow file writes, auto-approve every call */
    int ctx_limit;                           /* 0 = unknown/disabled */
    int autocompact;                         /* 1 = compress when free context is low */
    int compact_pct;                         /* compress at this % of the context, 0 = auto */
    int shell;                               /* 1 = offer the run_command tool (runs commands as the user) */
    int fade;                                /* 1 = fade-in animation for streamed text */
    int smooth;                              /* 1 = the view glides to the bottom while a reply streams */
    int kb;                                  /* 1 = attach matching passages from the knowledge folder (kb_ui.h) */
    char kbdir[512];                         /* the knowledge folder (relative = exe folder) */
    int kbtop;                               /* most passages per message, 0 = 4 */
    char remind[1024];                       /* appended to the latest user message at send time, kept with it (Node.remind) */
    char verify[512];                        /* command run after a tool round that changed files */
    char rbud[24];                           /* reasoning budget override (reasoning_budget_tokens), empty = not sent */
    int toolset;                             /* 0 all, 1 chat, 2 none, 3 coding, 4 research, 5 writing (tools.h TOOLSETS) */
    int kvslot;                              /* 1 = save/restore the server KV cache per chat (--slot-save-path) */
    int logprobs;                            /* 1 = request token probabilities (only possible without tools) */
    int precompact;                          /* 1 = prepare compression while idle, before the limit is reached */
    int budget;                              /* 1 = fit each request into the context (elide / clip old tool output) */
    int sumbud;                              /* reasoning budget for the compression summary, 0 = not sent */
    char kvdir[512];                         /* the server's --slot-save-path as seen from here (relative = exe folder) */
    int kvmax;                               /* GB the llamac-*.bin files in kvdir may use, 0 = no limit */
    char mcpoff[1024];                       /* MCP servers switched off in the input box menu: "|name|name|" */
    int shot;                                /* 1 = offer the screenshot tool (asks every time) */
    char tooloff[1024];                      /* built-in tools switched off in the Tools dialog: "|name|name|" */
    int agentsmd;                            /* 1 = add AGENTS.md (root folder, %USERPROFILE%\.agents) to the system prompt */
    int workrules;                           /* 1 = add the working rules for file tasks to the system prompt (tools_fs.h) */
    int keepthink;                           /* reasoning sent back: 0 none, 1 auto (all when the template keeps old reasoning, else this turn), 2 all (request.h) */
    char skillon[1024];                      /* skills switched ON in the Skills dialog (new ones start off): "|name|name|" */
    int nothink;                             /* 1 = thinking switched off in the input box: chat_template_kwargs enable_thinking false */
    char effort[16];                         /* reasoning effort picked in the Think menu ("" = the model's default; request.h) */
    int copilot;                             /* 1 = copilot mode: tray icon, global hotkey, floating panel */
    char cphk[48];                           /* copilot hotkey, e.g. "Ctrl+Shift+Space" */
    int cpx, cpy, cpw, cpup;                 /* copilot panel: left, anchored edge y, width (0 = not placed yet), 1 = grows upwards */
    int provider;                            /* PROV_*: 0 llama.cpp (llama-server), 1 OpenAI-compatible API, 2 Ollama */
    char urls[2048];                         /* OpenAI-compatible base URLs offered in Settings, "a|b|c", last used first */
    char llurl[256];                         /* the llama-server URL, kept while an API is used ("" = not set yet) */
    char olurl[256];                         /* the Ollama URL, kept while another provider is used ("" = not set yet) */
    char keys[4096];                         /* API key per server URL, "url\tkey\n" lines, newest first. NOT in FIELDS:
                                                storage.h saves it encrypted (keysenc=), never in clear text */
    int loop;                                /* 1 = LlamaC Loop: long tasks continue in fresh sessions (loop.h) */
    int loop_pct;                            /* handoff to a new session at this % of the context (30-90) */
    int loop_max;                            /* most sessions of one task, then the loop stops */
    int updcheck;                            /* 1 = ask GitHub for a newer release at start (update.h) */
    char updskip[32];                        /* version the user chose to skip ("4.4.0"): no reminder at start */
    int ptc;                                 /* 1 = parallel_tool_calls: several tool calls in one reply (llama-server,
                                                when its template supports them; request.h g_ptc_caps) */
    int mcplazy;                             /* 1 = large MCP servers are loaded on demand (mcp_tools / mcp_call, mcp.h) */
} Cfg;
/* kind: 0 text, 1 number override (string, empty = server default), 2 integer, 3 checkbox */
typedef struct
{
    const char *key, *label;
    int kind;
    size_t off, size;
    const char *rkey, *pkey;
} Field;
#define FLD(k, l, t, m, rk, pk) {k, l, t, offsetof(Cfg, m), sizeof(((Cfg *)0)->m), rk, pk}
static const Field FIELDS[] = {
    FLD("provider", "Provider", 2, provider, NULL, NULL),
    FLD("urls", NULL, 0, urls, NULL, NULL), /* no own control: the list of the Server URL box in OpenAI-compatible mode */
    FLD("llurl", NULL, 0, llurl, NULL, NULL), /* no own control: the Server URL box in llama-server mode */
    FLD("olurl", NULL, 0, olurl, NULL, NULL), /* no own control: the Server URL box in Ollama mode */
    FLD("url", "Server URL", 0, url, NULL, NULL),
    FLD("key", "API key", 0, key, NULL, NULL),
    FLD("model", "Model", 0, model, NULL, NULL),
    FLD("sys", "System prompt", 0, sys, NULL, NULL),
    FLD("sysname", NULL, 0, sysname, NULL, NULL), /* name of the selected saved prompt */
    FLD("kwargs", "Jinja template kwargs (JSON)", 0, kwargs, NULL, NULL),
    FLD("rfmt", "Reasoning format (auto/none/deepseek)", 0, rfmt, NULL, NULL),
    FLD("stop", "Stop strings (separate with |)", 0, stop, NULL, NULL),
    FLD("custom", "Extra request JSON  {\"k\":v}", 0, custom, NULL, NULL),
    FLD("dark", "Dark theme", 3, dark, NULL, NULL),
    FLD("thoughts", "Show reasoning blocks", 3, thoughts, NULL, NULL),
    FLD("stats", "Show generation speed", 3, stats, NULL, NULL),
    FLD("smartpaste", "Long paste becomes attachment", 3, smartpaste, NULL, NULL),
    FLD("tools", "Enable tools (file access + MCP)", 3, tools_on, NULL, NULL),
    FLD("mem", "Long-term memory (saved facts)", 3, mem_on, NULL, NULL),
    FLD("fsroot", "File tools root folder", 0, fsroot, NULL, NULL),
    FLD("fswrite", "Allow file write / edit tools", 3, fswrite, NULL, NULL),
    FLD("shell", "Allow shell command tool (NOT sandboxed)", 3, shell, NULL, NULL),
    FLD("fade", "Fade-in animation while streaming", 3, fade, NULL, NULL),
    FLD("smooth", "Smooth scrolling while streaming", 3, smooth, NULL, NULL),
    FLD("kb", "Use the knowledge folder", 3, kb, NULL, NULL),
    FLD("kbdir", "Knowledge folder", 0, kbdir, NULL, NULL),
    FLD("kbtop", "Passages per message", 2, kbtop, NULL, NULL),
    FLD("autoappr", "Auto-approve ALL tool calls (unsafe)", 3, autoappr, NULL, NULL),
    FLD("toolmax", "Max tool rounds per message", 0, toolmax, NULL, NULL),
    FLD("loop", "LlamaC Loop (long tasks in fresh sessions)", 3, loop, NULL, NULL),
    FLD("looppct", "Loop handoff at % of context", 2, loop_pct, NULL, NULL),
    FLD("loopmax", "Loop max sessions", 2, loop_max, NULL, NULL),
    FLD("temp", "Temperature", 1, temp, "temperature", "temperature"),
    FLD("top_k", "Top K", 1, top_k, "top_k", "top_k"),
    FLD("top_p", "Top P", 1, top_p, "top_p", "top_p"),
    FLD("min_p", "Min P", 1, min_p, "min_p", "min_p"),
    FLD("rep", "Repeat penalty", 1, rep, "repeat_penalty", "repeat_penalty"),
    FLD("pres", "Presence penalty", 1, pres, "presence_penalty", "presence_penalty"),
    FLD("freq", "Frequency penalty", 1, freq, "frequency_penalty", "frequency_penalty"),
    FLD("dry", "DRY multiplier", 1, dry, "dry_multiplier", "dry_multiplier"),
    FLD("maxtok", "Max tokens", 1, maxtok, "max_tokens", "n_predict"),
    FLD("seed", "Seed", 1, seed, "seed", "seed"),
    FLD("ctxlimit", "Context limit (tokens, 0 = server)", 2, ctx_limit, NULL, NULL), /* int: kind 1 would write text into it */
    FLD("autocompact", "Auto-compress when context is low", 3, autocompact, NULL, NULL),
    FLD("compactpct", "Compress at % of context (0 = auto)", 2, compact_pct, NULL, NULL),
    FLD("rbud", "Reasoning budget", 1, rbud, "reasoning_budget_tokens", NULL),
    FLD("remind", "Reminder", 0, remind, NULL, NULL),
    FLD("verify", "Verify command", 0, verify, NULL, NULL),
    FLD("toolset", "Tool set", 2, toolset, NULL, NULL),
    FLD("kvslot", "Keep KV cache per chat (server needs --slot-save-path)", 3, kvslot, NULL, NULL),
    FLD("logprobs", "Token confidence shading (only without tools)", 3, logprobs, NULL, NULL),
    FLD("precompact", "Prepare compression early, while idle", 3, precompact, NULL, NULL),
    FLD("budget", "Fit requests into the context", 3, budget, NULL, NULL),
    FLD("sumbud", "Summary reasoning budget (tokens, 0 = none)", 2, sumbud, NULL, NULL),
    FLD("kvdir", "KV slot folder", 0, kvdir, NULL, NULL),
    FLD("kvmax", "KV folder limit (GB)", 2, kvmax, NULL, NULL),
    FLD("mcpoff", NULL, 0, mcpoff, NULL, NULL), /* no settings control: set from the MCP button */
    FLD("shot", "Allow screenshot tool (asks every time)", 3, shot, NULL, NULL),
    FLD("tooloff", NULL, 0, tooloff, NULL, NULL), /* no settings control: the Tools dialog */
    FLD("skillon", NULL, 0, skillon, NULL, NULL), /* no settings control: the Skills dialog */
    FLD("agentsmd", "Load AGENTS.md into the system prompt", 3, agentsmd, NULL, NULL),
    FLD("workrules", "Working rules for file tasks in the system prompt", 3, workrules, NULL, NULL),
    FLD("keepthink", "Send reasoning back (0 off, 1 auto, 2 all)", 2, keepthink, NULL, NULL),
    FLD("nothink", NULL, 2, nothink, NULL, NULL), /* no settings control: the Think button in the input box */
    FLD("effort", NULL, 0, effort, NULL, NULL),   /* no settings control: the Think button's menu */
    FLD("copilot", "Copilot mode (tray icon + floating panel)", 3, copilot, NULL, NULL),
    FLD("cphk", "Copilot hotkey", 0, cphk, NULL, NULL),
    FLD("cpx", NULL, 2, cpx, NULL, NULL), /* no settings control: where the panel was left */
    FLD("cpy", NULL, 2, cpy, NULL, NULL),
    FLD("cpw", NULL, 2, cpw, NULL, NULL),
    FLD("cpup", NULL, 2, cpup, NULL, NULL),
    FLD("updcheck", "Check for updates at start", 3, updcheck, NULL, NULL),
    FLD("updskip", NULL, 0, updskip, NULL, NULL), /* no settings control: "Skip this version" in the update dialog */
    FLD("ptc", "Several tool calls per reply", 3, ptc, NULL, NULL),
    FLD("mcplazy", "Load large MCP servers on demand", 3, mcplazy, NULL, NULL),
};
#define NFIELDS ((int)(sizeof FIELDS / sizeof FIELDS[0]))

/* ---------- server type ----------
   llama-server: the URL is the server root and the paths start with /v1; the request may carry llama-server's own
   fields (timings, progress, slots, sampling extras, template kwargs) and its own endpoints are used (/props,
   /tokenize, /slots, /apply-template).
   OpenAI-compatible: the URL is the API base INCLUDING its version path, as OpenAI's SDKs take it, e.g.
   https://api.openai.com/v1, https://generativelanguage.googleapis.com/v1beta/openai or https://api.anthropic.com/v1.
   Only OpenAI Chat Completions fields are sent: cloud APIs answer unknown fields with an error. */
/* Providers (saved numbers: never reorder). Ollama speaks the OpenAI wire format too (its /v1 endpoints), so it takes
   every "compat" path (no llama-server fields, /props, slots, tokenize, template); what is Ollama's own is checked with
   cfg_ollama: its URL is the server address like llama-server's (paths /v1/...), its context size comes from /api/ps
   or /api/show (http.h), it gets max_tokens (it ignores max_completion_tokens: measured, 0.40.6) and no proxy. */
enum
{
    PROV_LLAMA,
    PROV_OPENAI,
    PROV_OLLAMA
};
/* nonzero (the PROV_* value) = the OpenAI wire format: an API or Ollama */
static int cfg_compat(const Cfg *g) { return g->provider; }
static int cfg_ollama(const Cfg *g) { return g->provider == PROV_OLLAMA; }
/* the URL is an API base including its version path (only PROV_OPENAI) */
static const char *ep_chat(const Cfg *g) { return g->provider == PROV_OPENAI ? "/chat/completions" : "/v1/chat/completions"; }
static const char *ep_models(const Cfg *g) { return g->provider == PROV_OPENAI ? "/models" : "/v1/models"; }
/* request keys an OpenAI-compatible API accepts (llama-server's top_k, min_p, repeat_penalty, dry_multiplier and
   reasoning_budget_tokens are not among them) */
static int compat_key(const char *rkey)
{
    static const char *const ok[] = {"temperature", "top_p", "presence_penalty", "frequency_penalty", "max_tokens", "seed", NULL};
    for (int i = 0; ok[i]; i++)
        if (!strcmp(ok[i], rkey))
            return 1;
    return 0;
}
static int fidx(const char *key)
{
    for (int i = 0; i < NFIELDS; i++)
        if (!strcmp(FIELDS[i].key, key))
            return i;
    return -1;
}
/* Does the setting `key` reach the server with provider `prov`? Settings greys out the ones that do not. Sampling
   fields: compat_key's list (put_gen_params). The others are left out of compat requests in request.h / actions.h
   (reasoning_format, chat_template_kwargs, reasoning replay, KV slots, the summary's reasoning budget,
   parallel_tool_calls, logprobs). */
static int cfg_key_used(const char *key, int prov)
{
    static const char *const llama_only[] = {"rfmt", "kwargs", "keepthink", "kvslot", "kvdir", "kvmax", "sumbud", "ptc", "logprobs", NULL};
    int fi;
    if (prov == PROV_LLAMA || !key)
        return 1;
    for (int i = 0; llama_only[i]; i++)
        if (!strcmp(llama_only[i], key))
            return 0;
    fi = fidx(key);
    if (fi >= 0 && FIELDS[fi].kind == 1 && FIELDS[fi].rkey)
        return compat_key(FIELDS[fi].rkey);
    return 1;
}

static void cfg_defaults(Cfg *g)
{
    memset(g, 0, sizeof *g);
    strcpy(g->url, "http://127.0.0.1:8080");
    /* kept when an older settings file has no urls= line */
    strcpy(g->urls, "https://api.openai.com/v1|https://generativelanguage.googleapis.com/v1beta/openai|"
                    "https://api.anthropic.com/v1|https://openrouter.ai/api/v1");
    g->dark = 1;
    g->thoughts = 1;
    g->stats = 1;
    g->smartpaste = 1;
    g->tools_on = 1;
    strcpy(g->toolmax, "25");
    g->fade = 1;
    g->smooth = 1;
    g->kb = 1;
    g->kbtop = 4;
    g->mem_on = 1;
    g->agentsmd = 1;
    g->workrules = 1;
    g->keepthink = 1;
    g->ctx_limit = 0;
    g->autocompact = 1;
    g->precompact = 1;
    g->budget = 1;
    g->sumbud = 1024;
    g->loop_pct = 70;
    g->loop_max = 20;
    g->kvmax = 10;
    g->updcheck = 1;
    g->mcplazy = 1;
    strcpy(g->cphk, "Ctrl+Shift+Space");
}
/* default_generation_settings.params from GET /props -> out[NFIELDS] ("" = unknown) */
static void srv_parse(J *props, char out[][32])
{
    J *dgs = j_get(props, "default_generation_settings"), *params = j_get(dgs, "params");
    if (!params)
        params = dgs;
    for (int i = 0; i < NFIELDS; i++)
    {
        out[i][0] = 0;
        if (FIELDS[i].kind != 1 || !FIELDS[i].pkey)
            continue;
        J *v = j_get(params, FIELDS[i].pkey);
        if (v && v->t == J_NUM)
        {
            double d = v->num;
            if (!strcmp(FIELDS[i].key, "seed") && d > 2147483647.0)
                d = -1;
            fmt_num(out[i], d);
        }
    }
}
static void esc_to(SB *o, const char *s)
{
    for (; *s; s++)
    {
        if (*s == '\\')
            sb_puts(o, "\\\\");
        else if (*s == '\n')
            sb_puts(o, "\\n");
        else if (*s != '\r')
            sb_putc(o, *s);
    }
}
static void unesc_to(char *dst, size_t cap, const char *s)
{
    size_t n = 0;
    for (; *s && n + 1 < cap; s++)
    {
        if (*s == '\\' && s[1] == 'n')
        {
            dst[n++] = '\n';
            s++;
        }
        else if (*s == '\\' && s[1] == '\\')
        {
            dst[n++] = '\\';
            s++;
        }
        else
            dst[n++] = *s;
    }
    dst[n] = 0;
}
/* puts url first in the "a|b|c" list (removing an earlier copy); entries that no longer fit are dropped from the end.
   Empty urls and urls containing '|' are ignored. */
static void url_list_add(char *list, size_t cap, const char *url)
{
    SB o = {0};
    size_t ul = strlen(url);
    if (!ul || strchr(url, '|') || ul + 1 > cap)
        return;
    sb_puts(&o, url);
    for (const char *p = list; *p;)
    {
        const char *e = strchr(p, '|');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        if (n && !(n == ul && !strncmp(p, url, n)) && o.n + 1 + n + 1 <= cap)
        {
            sb_putc(&o, '|');
            sb_add(&o, p, n);
        }
        p += n + (e ? 1 : 0);
    }
    snprintf(list, cap, "%s", sbs(&o));
    free(o.p);
}
/* the llama-server URL: the saved one, else the current URL while in llama-server mode, else the default */
static const char *cfg_llurl(const Cfg *g)
{
    return g->llurl[0] ? g->llurl : g->provider == 0 && g->url[0] ? g->url : "http://127.0.0.1:8080";
}
/* the Ollama URL: the saved one, else the current URL while in Ollama mode, else Ollama's default address */
static const char *cfg_olurl(const Cfg *g)
{
    return g->olurl[0] ? g->olurl : g->provider == PROV_OLLAMA && g->url[0] ? g->url : "http://127.0.0.1:11434";
}
/* An Ollama URL is the server address: a "/v1" (or "/v1/", "/api") copied from Ollama's OpenAI docs is dropped, the
   paths add it (else ".../v1/v1/chat/completions") */
static void ollama_url_clean(char *u)
{
    size_t n = strlen(u);
    while (n && (u[n - 1] == '/' || u[n - 1] == ' '))
        u[--n] = 0;
    if (n >= 3 && (!strcmp(u + n - 3, "/v1") || !strcmp(u + n - 3, "api")))
    {
        if (u[n - 3] == '/')
            u[n - 3] = 0;
        else if (n >= 4 && u[n - 4] == '/')
            u[n - 4] = 0;
    }
}
/* key map "url\tkey\n...": the key stored for url into out (1), or "" (0) */
static int keymap_get(const char *map, const char *url, char *out, size_t cap)
{
    size_t ul = strlen(url);
    if (cap)
        out[0] = 0;
    if (!ul)
        return 0;
    for (const char *p = map; *p;)
    {
        const char *tab = strchr(p, '\t'), *nl = strchr(p, '\n');
        if (!nl)
            nl = p + strlen(p);
        if (tab && tab < nl && (size_t)(tab - p) == ul && !strncmp(p, url, ul))
        {
            snprintf(out, cap, "%.*s", (int)(nl - tab - 1), tab + 1);
            return 1;
        }
        p = *nl ? nl + 1 : nl;
    }
    return 0;
}
/* stores key for url first in the map (an empty key removes the entry); old entries that no longer fit are dropped */
static void keymap_set(char *map, size_t cap, const char *url, const char *key)
{
    SB o = {0};
    size_t ul = strlen(url);
    if (!ul || strpbrk(url, "\t\r\n") || strpbrk(key, "\t\r\n"))
        return;
    if (*key && ul + 1 + strlen(key) + 2 <= cap)
    {
        sb_puts(&o, url);
        sb_putc(&o, '\t');
        sb_puts(&o, key);
        sb_putc(&o, '\n');
    }
    for (const char *p = map; *p;)
    {
        const char *nl = strchr(p, '\n'), *tab = strchr(p, '\t');
        size_t n = nl ? (size_t)(nl - p) : strlen(p);
        int same = tab && tab < p + n && (size_t)(tab - p) == ul && !strncmp(p, url, ul);
        if (n && !same && o.n + n + 2 <= cap)
        {
            sb_add(&o, p, n);
            sb_putc(&o, '\n');
        }
        p += n + (nl ? 1 : 0);
    }
    snprintf(map, cap, "%s", sbs(&o));
    free(o.p);
}
/* API keys are printable ASCII. A key copied from a web page can carry invisible characters (zero-width space, no-break
   space, BOM, line break); WinHTTP then refuses the Authorization header and the request fails before it is sent.
   Keeps only 0x21-0x7E; returns how many bytes were removed. */
static int key_clean(char *s)
{
    char *w = s;
    int cut = 0;
    for (const char *r = s; *r; r++)
        if ((unsigned char)*r > 0x20 && (unsigned char)*r < 0x7F)
            *w++ = *r;
        else
            cut++;
    *w = 0;
    return cut;
}
/* folder paths: drop surrounding blanks and quotes (Explorer's "Copy as path" adds quotes) */
static void path_clean(char *s)
{
    size_t n;
    char *a = s;
    while (*a == ' ' || *a == '\t' || *a == '"')
        a++;
    n = strlen(a);
    while (n && (a[n - 1] == ' ' || a[n - 1] == '\t' || a[n - 1] == '"'))
        n--;
    memmove(s, a, n);
    s[n] = 0;
}
static void field_set(Cfg *g, const Field *f, const char *v)
{
    char *base = (char *)g + f->off;
    if (f->kind <= 1)
        unesc_to(base, f->size, v);
    else
        *(int *)base = atoi(v);
}
static void field_get(Cfg *g, const Field *f, SB *o)
{
    char *base = (char *)g + f->off;
    if (f->kind <= 1)
        esc_to(o, base);
    else
        sb_printf(o, "%d", *(int *)base);
}
static char *cfg_serialize(Cfg *g)
{
    SB o = {0};
    for (int i = 0; i < NFIELDS; i++)
    {
        sb_printf(&o, "%s=", FIELDS[i].key);
        field_get(g, &FIELDS[i], &o);
        sb_putc(&o, '\n');
    }
    return o.p;
}
static void cfg_parse(Cfg *g, char *txt)
{
    for (char *ln = strtok(txt, "\n"); ln; ln = strtok(NULL, "\n"))
    {
        char *eq = strchr(ln, '=');
        size_t ll = strlen(ln);
        if (ll && ln[ll - 1] == '\r')
            ln[ll - 1] = 0; /* a settings file saved with CRLF line ends (edited by hand) */
        if (!eq)
            continue;
        *eq = 0;
        for (int i = 0; i < NFIELDS; i++)
            if (!strcmp(FIELDS[i].key, ln))
                field_set(g, &FIELDS[i], eq + 1);
    }
    /* older versions stored ctxlimit as clipped text (e.g. "200" for 20000): no real context is that small */
    if (g->ctx_limit < 1024)
        g->ctx_limit = 0;
    if (g->compact_pct < 0)
        g->compact_pct = 0;
    if (g->toolset < 0 || g->toolset > 5)
        g->toolset = 0;
    if (g->provider < PROV_LLAMA || g->provider > PROV_OLLAMA)
        g->provider = PROV_LLAMA;
    if (g->sumbud < 0)
        g->sumbud = 0;
    if (g->kvmax < 0)
        g->kvmax = 0;
    if (g->loop_pct <= 0)
        g->loop_pct = 70;
    if (g->loop_pct < 30)
        g->loop_pct = 30;
    if (g->loop_pct > 90)
        g->loop_pct = 90;
    if (g->loop_max <= 0)
        g->loop_max = 20;
    path_clean(g->fsroot);
    path_clean(g->kvdir);
}

#endif /* LLAMAC_CONFIG_H */
