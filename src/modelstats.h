/* modelstats.h - Per-model statistics (data\model_stats.json).
   Tracks how a model behaves with this client - tool calls, invalid tool arguments, edit_file misses and
   whitespace-tolerant matches, replies cut at max_tokens - and calibrates characters per token from the server's
   prompt token counts, which the request fitting and the context estimates use. */
#ifndef LLAMAC_MODELSTATS_H
#define LLAMAC_MODELSTATS_H

typedef struct
{
    char *model;
    double cpt; /* characters per prompt token (0 = not calibrated) */
    long ncal, calls, badargs, edits, editmiss, editfuzzy, gens, lenstops;
    long unknown, outset, argfix, repeats, textcalls; /* see ms_note */
    int ctxlim; /* context size an OpenAI-compatible API's "too long" error taught (0 = none; ms_ctx_learn) */
    long ctxfull; /* replies that ran out of context (request.h reply_ctx_full; not counted in lenstops) */
    int pred[PRED_N], npred; /* recent reply lengths, oldest first (request.h pred_note: the reply reserve) */
} MStat;
/* ms_note: unknown tool name, a tool outside the chat's tool set, arguments repaired before parsing (tools_core.h
   tc_args_fix), the same call with the same result for the 3rd time in a task (request.h tool_repeat_count), tool
   calls taken from the reply text because the server did not parse them (tools_core.h tc_from_text) */
enum
{
    MS_UNKNOWN,
    MS_OUTSET,
    MS_ARGFIX,
    MS_REPEAT,
    MS_TEXTCALL,
    MS_BADARGS /* arguments that do not fit the tool's schema (mcp_call): counted as badargs, without a call */
};
static MStat *g_ms;
static int g_nms, g_capms, g_ms_loaded, g_ms_dirty;
static CRITICAL_SECTION g_ms_cs;
static INIT_ONCE g_ms_init = INIT_ONCE_STATIC_INIT;
static void ms_lock(void)
{
    cs_once(&g_ms_init, &g_ms_cs);
    EnterCriticalSection(&g_ms_cs);
}
static void ms_unlock(void) { LeaveCriticalSection(&g_ms_cs); }
static MStat *ms_find_locked(const char *model, int create)
{
    wchar_t p[MAX_PATH];
    if (!g_ms_loaded)
    {
        size_t len;
        char *b;
        g_ms_loaded = 1;
        data_path(L"model_stats.json", p);
        b = (char *)read_file(p, &len);
        if (b)
        {
            J *r = json_parse(b), *a = j_get(r, "models");
            for (J *e = a ? a->child : NULL; e; e = e->next)
            {
                const char *m = j_str(j_get(e, "model"));
                MStat *s;
                if (!m)
                    continue;
                if (g_nms == g_capms)
                {
                    g_capms = g_capms ? g_capms * 2 : 8;
                    g_ms = (MStat *)realloc(g_ms, (size_t)g_capms * sizeof(MStat));
                }
                s = &g_ms[g_nms++];
                memset(s, 0, sizeof *s);
                s->model = xstrdup(m);
                s->cpt = j_num(j_get(e, "cpt"), 0);
                s->ncal = (long)j_num(j_get(e, "ncal"), 0);
                s->calls = (long)j_num(j_get(e, "calls"), 0);
                s->badargs = (long)j_num(j_get(e, "badargs"), 0);
                s->edits = (long)j_num(j_get(e, "edits"), 0);
                s->editmiss = (long)j_num(j_get(e, "editmiss"), 0);
                s->editfuzzy = (long)j_num(j_get(e, "editfuzzy"), 0);
                s->gens = (long)j_num(j_get(e, "gens"), 0);
                s->lenstops = (long)j_num(j_get(e, "lenstops"), 0);
                s->unknown = (long)j_num(j_get(e, "unknown"), 0);
                s->outset = (long)j_num(j_get(e, "outset"), 0);
                s->argfix = (long)j_num(j_get(e, "argfix"), 0);
                s->repeats = (long)j_num(j_get(e, "repeats"), 0);
                s->textcalls = (long)j_num(j_get(e, "textcalls"), 0);
                s->ctxlim = (int)j_num(j_get(e, "ctxlim"), 0);
                s->ctxfull = (long)j_num(j_get(e, "ctxfull"), 0);
                for (J *v = j_get(e, "pred") ? j_get(e, "pred")->child : NULL; v && s->npred < PRED_N; v = v->next)
                {
                    double x = j_num(v, 0);
                    if (x >= 1 && x < 1e8)
                        s->pred[s->npred++] = (int)x;
                }
            }
            j_free(r);
            free(b);
        }
    }
    for (int i = 0; i < g_nms; i++)
        if (!strcmp(g_ms[i].model, model))
            return &g_ms[i];
    if (!create)
        return NULL;
    if (g_nms == g_capms)
    {
        g_capms = g_capms ? g_capms * 2 : 8;
        g_ms = (MStat *)realloc(g_ms, (size_t)g_capms * sizeof(MStat));
    }
    memset(&g_ms[g_nms], 0, sizeof(MStat));
    g_ms[g_nms].model = xstrdup(model);
    return &g_ms[g_nms++];
}
static void ms_save(void)
{
    wchar_t p[MAX_PATH];
    SB o = {0};
    ms_lock();
    if (!g_ms_dirty)
    {
        ms_unlock();
        return;
    }
    sb_puts(&o, "{\"models\":[");
    for (int i = 0; i < g_nms; i++)
    {
        MStat *s = &g_ms[i];
        char num[40];
        sb_puts(&o, i ? ",\n{\"model\":" : "\n{\"model\":");
        sb_json(&o, s->model);
        fmt_num(num, s->cpt);
        sb_printf(&o, ",\"cpt\":%s,\"ncal\":%ld,\"calls\":%ld,\"badargs\":%ld,\"edits\":%ld,\"editmiss\":%ld,\"editfuzzy\":%ld,\"gens\":%ld,\"lenstops\":%ld",
                  num, s->ncal, s->calls, s->badargs, s->edits, s->editmiss, s->editfuzzy, s->gens, s->lenstops);
        sb_printf(&o, ",\"unknown\":%ld,\"outset\":%ld,\"argfix\":%ld,\"repeats\":%ld,\"textcalls\":%ld", s->unknown, s->outset, s->argfix,
                  s->repeats, s->textcalls);
        if (s->ctxlim > 0)
            sb_printf(&o, ",\"ctxlim\":%d", s->ctxlim);
        if (s->ctxfull > 0)
            sb_printf(&o, ",\"ctxfull\":%ld", s->ctxfull);
        if (s->npred > 0)
        {
            sb_puts(&o, ",\"pred\":[");
            for (int k = 0; k < s->npred; k++)
                sb_printf(&o, k ? ",%d" : "%d", s->pred[k]);
            sb_putc(&o, ']');
        }
        sb_puts(&o, "}");
    }
    sb_puts(&o, "\n]}\n");
    g_ms_dirty = 0;
    ms_unlock();
    data_path(L"model_stats.json", p);
    if (!write_atomic(p, o.p, o.n))
    { /* tried again at the next save */
        ms_lock();
        g_ms_dirty = 1;
        ms_unlock();
    }
    free(o.p);
}
/* characters per token for the current model (3.0 until calibrated) */
static double ms_cpt(void)
{
    double c = 3.0;
    ms_lock();
    {
        MStat *s = G.model[0] ? ms_find_locked(G.model, 0) : NULL;
        if (s && s->ncal >= 1 && s->cpt > 0)
            c = s->cpt;
    }
    ms_unlock();
    return c;
}
/* 1 when the current model's characters per token have been measured */
static int ms_known(void)
{
    int k;
    ms_lock();
    {
        MStat *s = G.model[0] ? ms_find_locked(G.model, 0) : NULL;
        k = s && s->ncal >= 1;
    }
    ms_unlock();
    return k;
}
/* a generation finished: calibrate from the prompt size the server measured for the request we built. lenstop:
   1 = cut at Max tokens, 2 = ran out of context */
static void ms_note_gen(int prompt_n, size_t chars, int lenstop)
{
    if (!G.model[0])
        return;
    ms_lock();
    {
        MStat *s = ms_find_locked(G.model, 1);
        s->gens++;
        s->lenstops += lenstop == 1;
        s->ctxfull += lenstop == 2;
        if (prompt_n >= 400 && chars > 0)
        {
            double r = (double)chars / prompt_n;
            if (r > 1.2 && r < 8)
            {
                s->cpt = s->ncal ? s->cpt * 0.8 + r * 0.2 : r;
                s->ncal++;
            }
        }
        g_ms_dirty = 1;
    }
    ms_unlock();
}
/* how many replies calibrated the current model's characters per token */
static long ms_ncal(void)
{
    long k;
    ms_lock();
    {
        MStat *s = G.model[0] ? ms_find_locked(G.model, 0) : NULL;
        k = s ? s->ncal : 0;
    }
    ms_unlock();
    return k;
}
/* context size learned for the current model (0 = none) */
static int ms_ctxlim(void)
{
    int l = 0;
    ms_lock();
    {
        MStat *s = G.model[0] ? ms_find_locked(G.model, 0) : NULL;
        if (s)
            l = s->ctxlim;
    }
    ms_unlock();
    return l;
}
/* an API refused a prompt as too long: exact = the size its message named (replaces what was learned: the provider
   may have changed it), else a guess below the refused prompt (only ever lowers) */
static void ms_ctx_learn(int lim, int exact)
{
    if (!G.model[0] || lim < 1000)
        return;
    ms_lock();
    {
        MStat *s = ms_find_locked(G.model, 1);
        if (exact || !s->ctxlim || lim < s->ctxlim)
            s->ctxlim = lim;
        g_ms_dirty = 1;
    }
    ms_unlock();
}
/* request.h g_pred_load / g_pred_save (any thread): the reply reserve's recent reply lengths per model */
static int ms_pred_load(const char *model, int *v, int n)
{
    int k = 0;
    ms_lock();
    {
        MStat *s = ms_find_locked(model, 0);
        if (s)
            for (; k < s->npred && k < n; k++)
                v[k] = s->pred[k];
    }
    ms_unlock();
    return k;
}
static void ms_pred_save(const char *model, const int *v, int n)
{
    ms_lock();
    {
        MStat *s = ms_find_locked(model, 1);
        s->npred = n < PRED_N ? n : PRED_N;
        memcpy(s->pred, v, (size_t)s->npred * sizeof *v);
        g_ms_dirty = 1;
    }
    ms_unlock();
}
/* from the tool runner thread */
static void ms_note_tool(const char *rname, const char *res, int badargs)
{
    if (!G.model[0])
        return;
    ms_lock();
    {
        MStat *s = ms_find_locked(G.model, 1);
        s->calls++;
        s->badargs += badargs != 0;
        if (rname && !strcmp(rname, "edit_file"))
        {
            s->edits++;
            if (res && !strncmp(res, "Error: old_text was not found", 29))
                s->editmiss++;
            if (res && strstr(res, "(matched ignoring whitespace"))
                s->editfuzzy++;
        }
        g_ms_dirty = 1;
    }
    ms_unlock();
}
/* one of the MS_* events (any thread) */
static void ms_note(int what)
{
    if (!G.model[0])
        return;
    ms_lock();
    {
        MStat *s = ms_find_locked(G.model, 1);
        long *f = what == MS_BADARGS ? &s->badargs : what == MS_UNKNOWN ? &s->unknown : what == MS_OUTSET ? &s->outset : what == MS_ARGFIX ? &s->argfix : what == MS_REPEAT ? &s->repeats : &s->textcalls;
        (*f)++;
        g_ms_dirty = 1;
    }
    ms_unlock();
}
static void ms_report(SB *o)
{
    ms_lock();
    {
        MStat *s = G.model[0] ? ms_find_locked(G.model, 0) : NULL;
        if (!s)
            sb_puts(o, "No statistics for this model yet.\n");
        else
        {
            sb_printf(o, "Replies: %ld (cut at max tokens: %ld, ran out of context: %ld)\n", s->gens, s->lenstops, s->ctxfull);
            if (s->npred > 0)
            {
                int m = 0;
                for (int k = 0; k < s->npred; k++)
                    m = s->pred[k] > m ? s->pred[k] : m;
                sb_printf(o, "Longest of the last %d replies: %d tokens (a reply that ran out of context counts half again; "
                             "auto compression keeps room for this)\n", s->npred, m);
            }
            sb_printf(o, "Tool calls: %ld (invalid JSON arguments: %ld, repaired: %ld)\n", s->calls, s->badargs, s->argfix);
            sb_printf(o, "Unknown tool names: %ld, tools outside the tool set: %ld, calls taken from the reply text: %ld\n", s->unknown, s->outset, s->textcalls);
            sb_printf(o, "Same call with the same result 3+ times in a task: %ld\n", s->repeats);
            sb_printf(o, "edit_file: %ld calls, %ld not found, %ld matched only ignoring whitespace\n", s->edits, s->editmiss, s->editfuzzy);
            if (s->ncal)
                sb_printf(o, "Characters per prompt token: %.2f (calibrated from %ld replies)\n", s->cpt, s->ncal);
            else
                sb_puts(o, "Characters per prompt token: 3.00 (default, not calibrated yet)\n");
            if (s->ctxlim > 0)
                sb_printf(o, "Context size learned from the API's error: %d tokens (used while Context limit is 0; "
                             "delete \"ctxlim\" in data\\model_stats.json to forget it)\n", s->ctxlim);
        }
    }
    ms_unlock();
}

#endif /* LLAMAC_MODELSTATS_H */
