/* provider.h - what differs between llama.cpp, an OpenAI-compatible API, Ollama and Strata (portable)
   Every provider rule lives here as a function of the provider number, so a new difference is added in one place.
   Code that builds requests or talks to servers keeps its own small branches, but asks these functions for the
   rule. Settings greys out what a provider does not get (config.h cfg_key_used -> settings_ui.h prov_dim).

   llama.cpp (llama-server): the URL is the server root, paths start with /v1; requests may carry llama-server's own
   fields (timings, progress, slots, sampling extras, template kwargs) and its own endpoints are used (/props,
   /tokenize, /slots, /apply-template).
   OpenAI-compatible API: the URL is the API base INCLUDING its version path, as OpenAI's SDKs take it
   (https://api.openai.com/v1, https://generativelanguage.googleapis.com/v1beta/openai, https://api.anthropic.com/v1).
   Only OpenAI Chat Completions fields are sent: cloud APIs answer unknown fields with an error.
   Ollama: the OpenAI wire format too (its /v1 endpoints), so it takes every "compat" path; its URL is the server
   address like llama-server's, its context size comes from /api/ps or /api/show (http.h ollama_fetch), it gets
   max_tokens (it ignores max_completion_tokens: measured, 0.40.6) and no proxy.
   Strata (its own engine, no llama.cpp code; checked by reading 0.2.44's server): speaks llama-server's dialect, so it
   takes the llama.cpp paths (prov_compat 0): /props, /tokenize, /slots save + restore, prompt progress, template kwargs,
   thinking budget. The differences are rules below: speeds only in the last chunk, no id_slot, no /apply-template,
   reasoning_effort as a request field, a partial answer continues only with continue_final_message. */
#ifndef LLAMAC_PROVIDER_H
#define LLAMAC_PROVIDER_H

/* saved numbers (settings "provider" = the Settings combo index): never reorder */
enum
{
    PROV_LLAMA,
    PROV_OPENAI,
    PROV_OLLAMA,
    PROV_STRATA
};
#define PROV_COUNT 4

/* OpenAI-compatible APIs report no context size: with Context limit 0 the client works with this one (compression
   starts ~15% below it, at ~400k) or with a smaller size the API's own "too long" error taught (modelstats.h) */
#define API_CTX_DEFAULT 470000
/* Ollama before its context size is known (a send loads the model and reads it first, so this is only used when that
   failed): small on purpose, Ollama's own default is small and it drops old messages silently when over it */
#define OLLAMA_CTX_FALLBACK 4096

/* nonzero (the PROV_* value) = only the OpenAI wire format; 0 = llama-server's dialect (llama.cpp, Strata) */
static int prov_compat(int p) { return p == PROV_OPENAI || p == PROV_OLLAMA ? p : 0; }

/* ---------- endpoints and connection ---------- */
/* the API URL already holds the version path; llama.cpp and Ollama are reached at the server root */
static const char *prov_ep_chat(int p) { return p == PROV_OPENAI ? "/chat/completions" : "/v1/chat/completions"; }
static const char *prov_ep_models(int p) { return p == PROV_OPENAI ? "/models" : "/v1/models"; }
/* a cloud API goes through Windows' proxy settings (direct when none is set), as a browser does; llama.cpp and Ollama
   are local / LAN servers, reached directly */
static int prov_proxy(int p) { return p == PROV_OPENAI; }
/* the server is watched (a check before sending, n_ctx changes reported) and its first listed model is picked when
   none is set: not for an API (it lists hundreds, some expensive; a paid model is never switched silently) */
static int prov_watched(int p) { return p != PROV_OPENAI; }
static int prov_autopick(int p) { return p != PROV_OPENAI; }

/* ---------- what a request carries ---------- */
/* a sampling field (request key) sent with provider p: everything to llama.cpp; the OpenAI format has no top_k,
   min_p, repeat_penalty, dry_multiplier or reasoning_budget_tokens; Strata has no DRY */
static int prov_sends_param(int p, const char *rkey)
{
    static const char *const ok[] = {"temperature", "top_p", "presence_penalty", "frequency_penalty", "max_tokens", "seed", NULL};
    if (p == PROV_LLAMA)
        return 1;
    if (p == PROV_STRATA)
        return strcmp(rkey, "dry_multiplier") != 0;
    for (int i = 0; ok[i]; i++)
        if (!strcmp(ok[i], rkey))
            return 1;
    return 0;
}
/* the reply-length field: OpenAI deprecated max_tokens (o-series models reject it) and max_completion_tokens is also
   what Claude's compatibility layer documents; Ollama ignores max_completion_tokens and honours max_tokens */
static const char *prov_maxtok_key(int p) { return p == PROV_OPENAI ? "max_completion_tokens" : "max_tokens"; }
/* settings (keys) provider p does not get, of those only llama.cpp gets in full: reasoning_format,
   chat_template_kwargs, reasoning replay, KV slots, the summary's reasoning budget, parallel_tool_calls, logprobs.
   Strata ignores reasoning_format and parallel_tool_calls, and most of its engines refuse a request with logprobs
   (HTTP 400). Keep in step with the compat branches of request.h, compact.h and actions.h (test t_key_used) */
static int prov_llama_only(int p, const char *key)
{
    static const char *const all[] = {"rfmt", "ptc", "logprobs", "kwargs", "keepthink", "kvslot", "kvdir", "kvmax", "sumbud", NULL};
    static const char *const strata[] = {"rfmt", "ptc", "logprobs", NULL};
    const char *const *only = p == PROV_STRATA ? strata : all;
    if (p == PROV_LLAMA)
        return 0;
    for (int i = 0; only[i]; i++)
        if (!strcmp(only[i], key))
            return 1;
    return 0;
}

/* the server sends timings with every token when asked (timings_per_token); Strata sends them once, at the end */
static int prov_live_timings(int p) { return p == PROV_LLAMA; }
/* a reasoning level goes as the top-level field reasoning_effort: APIs, Ollama, and Strata (its /props does not say
   whether the model takes levels; it maps low / medium / high to what the model has) */
static int prov_effort_field(int p) { return p != PROV_LLAMA; }
/* a trailing assistant message is continued only when the request says so (llama-server does it by itself) */
static int prov_continue_field(int p) { return p == PROV_STRATA; }
/* POST /apply-template exists (the Template button's rendered prompt) */
static int prov_apply_template(int p) { return p == PROV_LLAMA; }

/* ---------- sub-agents and server slots (agent tool, research.h) ---------- */
/* nslots = llama-server's slots (/props total_slots; 0 = unknown, always 0 for the others). The chat waits for its
   sub-agent, so one slot is enough: the sub-agent's prompt replaces the chat's in that slot, and llama-server's RAM
   prompt cache (--cache-ram, on by default, 8 GB) brings the chat's back on its next request (measured 2026-12-17,
   Nemotron-3.5-Bolt-E4B, -np 1: a 55k-token chat came back with 2 tokens processed). User decision 2026-12-17: on with
   any known slot count. llama.cpp and Strata (which parks conversations in RAM the same way) before /props was read (0):
   off. Ollama and APIs: always on. */
static int prov_subagents(int p, int nslots) { return prov_compat(p) || nslots > 0; }
/* a streamed delta's thinking text: llama-server (and vLLM, DeepSeek) send "reasoning_content", Ollama's /v1 and
   OpenRouter "reasoning" (worker.h, compact.h, research.h); NULL = none */
static const char *delta_reasoning(J *d)
{
    const char *rc = j_str(j_get(d, "reasoning_content"));
    return rc ? rc : j_str(j_get(d, "reasoning"));
}
/* the slot a request is pinned to (id_slot), -1 = none. The chat: slot 0 with the per-chat KV cache (it saves and
   restores that slot) or whenever there are sub-agent slots, so a sub-agent never lands in the chat's slot; a
   sub-agent: slot 1. Pin both or neither: a pinned sub-agent next to a floating chat could take the chat's slot.
   Strata has no id_slot: it chooses the slot by what it holds. */
static int prov_chat_slot(int p, int nslots, int kvslot) { return p == PROV_LLAMA && (kvslot || nslots > 1) ? 0 : -1; }
static int prov_sub_slot(int p, int nslots) { return p == PROV_LLAMA && nslots > 1 ? 1 : -1; }

/* ---------- context size ---------- */
/* the size compression and fitting work with. setting = Context limit (0 = none), nctx = the server's size (llama.cpp and
   Strata: /props n_ctx, Ollama /api/ps or /api/show; 0 = unknown), learned = the size an API's "too long" error or a silent
   drop taught for this model (0 = none) */
static int prov_ctx_lim(int p, int setting, int nctx, int learned)
{
    if (setting > 0)
        return setting;
    if (!prov_compat(p))
        return nctx;
    if (p == PROV_OLLAMA)
        return nctx > 0 ? nctx : learned > 0 ? learned : OLLAMA_CTX_FALLBACK;
    return learned > 0 && learned < API_CTX_DEFAULT ? learned : API_CTX_DEFAULT;
}
/* Is an API error a "the prompt does not fit the context" error? 1 = yes; *limit = the context size named in the
   message (0 = none found). Wording differs per provider, so this is best effort: phrases about the context /
   prompt length, never rate limits ("tokens per min") or the reply size ("max_tokens is too large"). */
static int api_ctx_overflow(const char *msg, int *limit)
{
    static const char *const hit[] = {"context length", "context_length", "context window", "context size", "context limit",
                                      "maximum context", "prompt is too long", "input token count", "too many tokens",
                                      "maximum number of tokens", "exceeds the context", "input is too long"};
    /* the number after these is the limit ("maximum context length is 128000 tokens", "...allowed (1048576)") */
    static const char *const before[] = {"context length is", "context length of", "context window is", "context window of",
                                         "context size is", "context size of", "context limit is", "context limit of",
                                         "maximum number of tokens allowed", "maximum context length",
                                         "available context size"}; /* Ollama: "...exceeds the available context size (8192 tokens)" */
    char *l;
    int is = 0;
    *limit = 0;
    if (!msg || !*msg)
        return 0;
    l = xstrdup(msg);
    for (char *p = l; *p; p++)
        *p = (char)tolower((unsigned char)*p);
    for (size_t i = 0; i < sizeof hit / sizeof *hit && !is; i++)
        is = strstr(l, hit[i]) != NULL;
    if (is && (strstr(l, "per min") || strstr(l, "rate limit") || strstr(l, "tpm")))
        is = 0; /* "Request too large ... tokens per min (TPM)": a rate limit, not the context */
    if (is)
    {
        for (size_t i = 0; i < sizeof before / sizeof *before && !*limit; i++)
        {
            const char *p = strstr(l, before[i]);
            if (!p)
                continue;
            p += strlen(before[i]);
            while (*p == ' ' || *p == '(' || *p == ':' || *p == '=' || *p == '~')
                p++;
            if (isdigit((unsigned char)*p))
            {
                long long v = 0;
                for (; isdigit((unsigned char)*p) || (*p == ',' && isdigit((unsigned char)p[1])); p++)
                    if (*p != ',' && v < 1000000000)
                        v = v * 10 + (*p - '0');
                if (v >= 1000 && v <= 100000000)
                    *limit = (int)v;
            }
        }
        if (!*limit)
        { /* Anthropic style: "prompt is too long: 210000 tokens > 200000 maximum" */
            const char *g = strstr(l, "> "), *m = g ? strstr(g, " maximum") : NULL;
            if (m)
            {
                long long v = 0;
                const char *p = g + 2;
                for (; p < m && (isdigit((unsigned char)*p) || *p == ','); p++)
                    if (*p != ',' && v < 1000000000)
                        v = v * 10 + (*p - '0');
                if (p == m && v >= 1000 && v <= 100000000)
                    *limit = (int)v;
            }
        }
    }
    free(l);
    return is;
}

/* ---------- Ollama ---------- */
/* Ollama names a model "name:tag" and /v1/models lists that form; ":latest" is matched both ways */
static int ollama_same(const char *a, const char *b)
{
    size_t la = strlen(a), lb = strlen(b);
    if (!strcmp(a, b))
        return 1;
    if (la + 7 == lb && !strncmp(a, b, la) && !strcmp(b + la, ":latest"))
        return 1;
    return lb + 7 == la && !strncmp(a, b, lb) && !strcmp(a + lb, ":latest");
}
/* An Ollama (or Strata) URL is the server address: a "/v1" (or "/v1/", "/api") copied from its OpenAI docs is dropped, the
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

#endif /* LLAMAC_PROVIDER_H */
