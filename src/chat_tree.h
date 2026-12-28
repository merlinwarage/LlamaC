/* chat_tree.h - Conversation tree: nodes, attachments, paths (portable) */
#ifndef LLAMAC_CHAT_TREE_H
#define LLAMAC_CHAT_TREE_H

/* ======================= chat tree ======================= */
enum
{
    ROLE_USER,
    ROLE_ASSIST,
    ROLE_SYS,
    ROLE_ROOT,
    ROLE_TOOL
};
enum
{
    ATT_IMAGE,
    ATT_TEXT,
    ATT_AUDIO
};
typedef struct
{
    int kind;
    char *name, *data, *mime;
    int elided; /* text attachment: a stub is sent instead of the text (request.h ctx_elide); saved as "llamacElided" */
    int elnew;  /* elided since the last request was sent (memory only, request.h elide_pending) */
} Att;
/* one uncertain token of an assistant answer (memory only, not saved): byte range in `content`, its probability
   and the alternatives the model considered, "token\x1Fprob\x1E..." */
typedef struct
{
    int off, len;
    float p;
    char *alts;
} TokInfo;
typedef struct
{
    char id[40];
    int parent, role;
    char *content, *reasoning;
    int *kids, nk, capk;
    Att *att;
    int na;
    long long ts;
    int think_open;
    char *tcalls;       /* assistant: OpenAI tool_calls array as JSON text (NULL = none) */
    char *tcid, *tname; /* tool result: tool_call_id and tool name */
    int elided;         /* tool result: replaced by a short stub in requests (context saving); saved */
    int elnew;          /* the elided value set since the last request was sent (memory only, request.h elide_pending) */
    TokInfo *tk;        /* assistant: uncertain tokens (Token confidence setting), memory only */
    int ntk, captk;
    int trunc;          /* assistant: generation stopped at max_tokens (memory only) */
    char *model;        /* assistant: the model that generated it (saved as "model"; NULL = unknown) */
    int loop;           /* LlamaC Loop (loop.h), saved as "llamacLoop": system = handoff note of a new session,
                           user = message written by the loop (handoff request, continue, nudge), not by the user */
    int mid;            /* user: sent while the model worked, between two tool rounds (saved as "llamacMid"). The task
                           goes on: the reasoning of the turn is still sent back (request.h keep_reasoning) */
    char *xnotes;       /* LlamaC Loop system node: every saved note in full ("- first\n  more\n", loop.h). The note
                           shows older ones by their first line; read_note returns the rest. Saved as
                           "llamacLoopNotes", never sent */
    char *remind;       /* user: the Reminder setting as it was sent with this message (saved as "llamacRemind"); sent
                           with it in every later request too, so the cached prompt stays the same (NULL = none) */
    char *root;         /* user: the file tools' root folder (full path) when this message was sent, saved as
                           "llamacRoot" (NULL = no file tools then, or an older chat). When it differs from the one of
                           the previous user message, the request adds ROOT_CHANGED_FMT to this message (request.h) */
    char *undone;       /* user: the files whose changes the user undid before sending this message ("- path" lines,
                           from Conv.undone), saved as "llamacUndone"; sent with it as UNDONE_FMT (request.h) */
    char *diff;         /* tool result of a file change: what it changed (textops.h tx_udiff, made when the tool ran);
                           shown as the diff card (render.h), saved as "llamacDiff", never sent with the chat (only
                           the self-check's code review gets it: tools_core.h crit_changes) */
    char *orig;         /* compression summary node: the original prompt in full, as the user gave it (typed text and long
                           pastes, node_prompt), for the chat-list "Copy original prompt" only. Saved as
                           "llamacOrigPrompt", never sent; NULL = same as `reasoning` */
    int tin, tout, tcache; /* assistant: prompt tokens (cached part included), generated tokens and the cached part, as
                              the server reported them for the request(s) that wrote this reply. Saved as "timings" in
                              the WebUI's form: prompt_n = new (tin - tcache), cache_n, predicted_n */
    long long tms;         /* assistant: how long its request ran, ms (saved "llamacWorkMs"; a WebUI chat without it:
                              prompt_ms + predicted_ms). The sidebar's work time and token counts add these up */
    int diff_open;      /* diff card of a long diff opened by a click (memory only) */
    int draft_open;     /* assistant draft before a self-check (render.h render_draft): 0 = automatic (folded once a
                           revision follows), 1 opened, 2 closed by a click (memory only) */
    int fitm;           /* tool result: what request fitting did to it last time (request.h fit_plan): 0 sent, 1 stub,
                           2 clipped to fitcap. Memory only; reused so the cached prefix stays the same */
    size_t fitcap;
} Node;
typedef struct
{
    char id[40];
    char *name;
    long long mod;
    Node *n;
    int cnt, cap, root, leaf;
    int dirty; /* needs to be written to its chat file */
    int loop_part;                  /* LlamaC Loop: session number of a long task (0 = not part of one) */
    char loop_prev[40], loop_next[40]; /* chat ids of the previous / next session ("" = none) */
    int loop_stall;                    /* sessions in a row before this one that saved nothing (loop_progress) */
    int lmark;                         /* marked in the sidebar for deleting several (memory only) */
    int fit_thin;                      /* the last request left out earlier turns' reasoning to fit (memory only) */
    char *prompt; /* the saved prompt this chat uses (presets.h; saved "llamacPrompt"): its name, "" = no prompt,
                     NULL = not chosen yet (pinned to the last one picked when the chat is first shown) */
    int tsov;     /* 1 + tool set chosen with the Tools button for this chat, over its prompt's (saved "llamacToolset";
                     0 = none) */
    char *tooloff;  /* built-in tools switched off in the Tools list for this chat ("|a|b|", saved "llamacToolsOff"):
                       replaces the global list and the prompt's; NULL = none (only while the chat owns its tool set) */
    int act;      /* made by a ready-made action on selected text (selact.h; saved "llamacAction"): conv_act_bare */
    int bare;     /* conv_act_bare of what is shown or generated now (presets.h prompt_sync; memory only): the request
                     has no saved prompt, tools or memories */
    char *digest; /* memory digest in this chat's system message (saved "llamacDigest"; "" = none, NULL = not made yet).
                     Made once (request.h digest_cached): a later memory_save, a restart or another chat must not
                     change the system message - that made the server reprocess the whole chat (measured). */
    long long cache_req, cache_hit, cache_tot; /* requests and prompt tokens: reused from the server's cache / all
                                                  (this session, memory only; the context view shows them) */
    char *undone;     /* files the user undid in the "files changed" window since the last message ("- path" lines): the
                         next message tells the model (Node.undone). Saved "llamacUndone"; NULL = none */
    char gid[40];     /* conv_list.h conv_gid: LlamaC Loop task key, valid while gid_gen == g_gid_gen (memory only) */
    unsigned gid_gen;
} Conv;
/* bumped whenever the set of chats or a LlamaC Loop link changes: every cached task key (Conv.gid) is then made
   again. The sidebar asks for it per row on every paint and every 90 ms while working; walking the chain with a
   linear id search each time was O(chain x chats) per call. */
static unsigned g_gid_gen = 1;

/* What a chat (or a LlamaC Loop task: every session added) used: the sidebar's stats line and tooltip. */
typedef struct
{
    long long tin, tout, tcache, ms; /* tokens in (prompt, cached included), out, cached part; work time ms */
    long long created, last;         /* first and last message time, ms since 1970 (0 = none) */
    long long mts;                   /* time of the reply `model` comes from */
    const char *model;               /* the first model that replied (points into the chat: use before it changes) */
} ConvUse;
static void conv_use_add(const Conv *c, ConvUse *u)
{
    for (int i = 0; c && i < c->cnt; i++)
    {
        const Node *n = &c->n[i];
        if (n->ts > 0 && (!u->created || n->ts < u->created))
            u->created = n->ts; /* the root counts: it is made with the chat */
        if (n->role != ROLE_ROOT && n->ts > u->last)
            u->last = n->ts;
        if (n->role != ROLE_ASSIST)
            continue;
        u->tin += n->tin;
        u->tout += n->tout;
        u->tcache += n->tcache;
        u->ms += n->tms;
        if (n->model && *n->model && (!u->model || n->ts < u->mts))
        {
            u->model = n->model;
            u->mts = n->ts;
        }
    }
}
/* "45s", "12m 40s", "1h 05m", "2d 3h" */
static void fmt_dur(long long ms, char *b, size_t n)
{
    long long s = ms < 0 ? 0 : ms / 1000;
    if (s < 60)
        snprintf(b, n, "%llds", s);
    else if (s < 3600)
        snprintf(b, n, "%lldm %02llds", s / 60, s % 60);
    else if (s < 86400)
        snprintf(b, n, "%lldh %02lldm", s / 3600, s / 60 % 60);
    else
        snprintf(b, n, "%lldd %lldh", s / 86400, s / 3600 % 24);
}
/* "950", "9.4k", "182k", "1.2M", "34M" */
static void fmt_tok(long long t, char *b, size_t n)
{
    double v;
    if (t < 1000)
    {
        snprintf(b, n, "%lld", t < 0 ? 0 : t);
        return;
    }
    if (t < 999500)
    {
        v = t / 1000.0;
        snprintf(b, n, v < 9.95 ? "%.1fk" : "%.0fk", v);
        return;
    }
    v = t / 1000000.0;
    snprintf(b, n, v < 9.95 ? "%.1fM" : "%.0fM", v);
}
static void gid_touch(void) { g_gid_gen++; }

static Conv *g_rd_conv;  /* render.h: conversation currently shown in the chat view */
static unsigned g_ctr;
/* atomic: the background chat loader (storage.h) makes nodes while the UI thread does */
static void mkid(char *out) { snprintf(out, 40, "%llx-%lx", (unsigned long long)time(NULL), (unsigned long)_InterlockedIncrement((volatile long *)&g_ctr)); }
static void kid_add(Conv *c, int parent, int i)
{
    Node *p = &c->n[parent];
    if (p->nk == p->capk)
    {
        p->capk = p->capk ? p->capk * 2 : 2;
        p->kids = (int *)realloc(p->kids, (size_t)p->capk * sizeof(int));
    }
    p->kids[p->nk++] = i;
}
/* a user message that starts a new turn: not one sent while the model worked (Node.mid) and not one the LlamaC Loop
   wrote (handoff request, continue, nudge: Node.loop) - the task goes on across those. The one rule for "the current
   turn" in request.h (reasoning replay, tier 1, fitting, repeat note) and the context view. */
static int turn_start(const Node *m) { return m->role == ROLE_USER && !m->mid && !m->loop; }
static int node_add(Conv *c, int parent, int role)
{
    if (c->cnt == c->cap)
    {
        c->cap = c->cap ? c->cap * 2 : 16;
        c->n = (Node *)realloc(c->n, (size_t)c->cap * sizeof(Node));
    }
    int i = c->cnt++;
    Node *n = &c->n[i];
    memset(n, 0, sizeof *n);
    mkid(n->id);
    n->parent = parent;
    n->role = role;
    n->content = xstrdup("");
    n->reasoning = xstrdup("");
    n->ts = (long long)time(NULL) * 1000;
    if (parent >= 0)
        kid_add(c, parent, i);
    return i;
}
static void att_add(Node *n, int kind, const char *name, const char *data, const char *mime)
{
    n->att = (Att *)realloc(n->att, (size_t)(n->na + 1) * sizeof(Att));
    Att *a = &n->att[n->na++];
    a->kind = kind;
    a->name = xstrdup(name ? name : "file");
    a->data = xstrdup(data ? data : "");
    a->mime = xstrdup(mime ? mime : "");
    a->elided = a->elnew = 0;
}
/* takes the newest node out again (it has no replies yet) */
static void node_drop_last(Conv *c)
{
    Node *n;
    if (c->cnt <= 0 || c->n[c->cnt - 1].nk)
        return;
    n = &c->n[--c->cnt];
    if (n->parent >= 0)
    {
        Node *p = &c->n[n->parent];
        if (p->nk && p->kids[p->nk - 1] == c->cnt)
            p->nk--;
    }
    free(n->content);
    free(n->reasoning);
    free(n->kids);
    free(n->remind);
    free(n->root);
    free(n->undone);
    for (int k = 0; k < n->na; k++)
    {
        free(n->att[k].name);
        free(n->att[k].data);
        free(n->att[k].mime);
    }
    free(n->att);
}
static Conv *conv_new(void)
{
    Conv *c = (Conv *)calloc(1, sizeof(Conv));
    mkid(c->id);
    c->name = xstrdup("New chat");
    c->mod = (long long)time(NULL) * 1000;
    c->root = node_add(c, -1, ROLE_ROOT);
    c->leaf = c->root;
    c->dirty = 1;
    return c;
}
static void conv_free(Conv *c)
{
    if (g_rd_conv == c)
        g_rd_conv = NULL;
    for (int i = 0; i < c->cnt; i++)
    {
        Node *n = &c->n[i];
        free(n->content);
        free(n->reasoning);
        free(n->kids);
        free(n->tcalls);
        free(n->tcid);
        free(n->tname);
        free(n->model);
        free(n->remind);
        free(n->root);
        free(n->undone);
        free(n->xnotes);
        free(n->diff);
        free(n->orig);
        for (int k = 0; k < n->ntk; k++)
            free(n->tk[k].alts);
        free(n->tk);
        for (int k = 0; k < n->na; k++)
        {
            free(n->att[k].name);
            free(n->att[k].data);
            free(n->att[k].mime);
        }
        free(n->att);
    }
    free(c->n);
    free(c->name);
    free(c->digest);
    free(c->undone);
    free(c->prompt);
    free(c->tooloff);
    free(c);
}
static void tk_clear(Node *n)
{
    for (int k = 0; k < n->ntk; k++)
        free(n->tk[k].alts);
    n->ntk = 0;
}
static void tk_add(Node *n, int off, int len, float p, const char *alts)
{
    if (n->ntk == n->captk)
    {
        n->captk = n->captk ? n->captk * 2 : 64;
        n->tk = (TokInfo *)realloc(n->tk, (size_t)n->captk * sizeof(TokInfo));
    }
    n->tk[n->ntk].off = off;
    n->tk[n->ntk].len = len;
    n->tk[n->ntk].p = p;
    n->tk[n->ntk].alts = xstrdup(alts ? alts : "");
    n->ntk++;
}
static void kid_remove(Conv *c, int parent, int i)
{
    Node *p = &c->n[parent];
    for (int k = 0; k < p->nk; k++)
        if (p->kids[k] == i)
        {
            memmove(&p->kids[k], &p->kids[k + 1], (size_t)(p->nk - k - 1) * sizeof(int));
            p->nk--;
            return;
        }
}
static int deepest(Conv *c, int i)
{
    while (c->n[i].nk)
        i = c->n[i].kids[c->n[i].nk - 1];
    return i;
}
static int conv_path(Conv *c, int **out)
{
    int n = 0, i, g;
    for (i = c->leaf, g = 0; i >= 0 && c->n[i].role != ROLE_ROOT && g <= c->cnt; i = c->n[i].parent, g++)
        n++;
    int *a = (int *)malloc((size_t)(n + 1) * sizeof(int));
    int k = n;
    for (i = c->leaf, g = 0; i >= 0 && k > 0 && c->n[i].role != ROLE_ROOT; i = c->n[i].parent, g++)
        a[--k] = i;
    *out = a;
    return n;
}

/* node i is in a chat of the "Translate..." action: its first user message starts with SEL_TRANSLATE (or the copy of
   it a compression summary keeps) */
static int sel_translate_chat(const Conv *c, int i)
{
    const char *t = NULL;
    for (; i >= 0 && i < c->cnt && i != c->root; i = c->n[i].parent)
        if (c->n[i].role == ROLE_USER)
            t = c->n[i].content;
        else if (c->n[i].role == ROLE_SYS && c->n[i].reasoning && c->n[i].reasoning[0])
            t = c->n[i].reasoning;
    return t && !strncmp(t, SEL_TRANSLATE, sizeof SEL_TRANSLATE - 1);
}
/* ... and the translation is not there yet at node i: only the question for the language was answered, node i is the
   reply that names it (the second message), or the model has asked again */
static int sel_translate_open(const Conv *c, int i)
{
    int users = 0, last = -1;
    if (!sel_translate_chat(c, i))
        return 0;
    for (int k = i; k >= 0 && k < c->cnt && k != c->root; k = c->n[k].parent)
        if (c->n[k].role == ROLE_USER || c->n[k].role == ROLE_SYS) /* a summary stands for the first message */
            users++;
        else if (c->n[k].role == ROLE_ASSIST && last < 0)
            last = k;
    return users < 2 || (users == 2 && c->n[i].role == ROLE_USER) ||
           (last >= 0 && c->n[last].content && strstr(c->n[last].content, SEL_LANG_Q));
}
/* a reply to node i is the ready-made action itself, which runs "bare": no saved prompt, tools, memories, reminder or
   knowledge passages (they disturb a correction, and a small model writes tool calls into it). That is the reply to
   the chat's first message, in a Translate chat up to the translation, also when it is made again; later messages are
   an ordinary chat. A tool set picked for the chat (tsov) ends it. */
static int conv_act_bare(const Conv *c, int i)
{
    if (!c->act || c->tsov > 0 || i < 0 || i >= c->cnt)
        return 0;
    return i == c->root || (c->n[i].role == ROLE_USER && c->n[i].parent == c->root) || sel_translate_open(c, i);
}

/* name of the attachment a long paste becomes (main_window.h, Long paste as attachment setting) */
#define PASTE_ATT_NAME "pasted-text.txt"
/* a user message as the user wrote it: its text, then every long paste that became an attachment. Files the user
   attached are not part of it. Used for the original prompt (chat-list copy, compression summary). */
static void node_prompt(SB *o, const Node *m)
{
    sb_puts(o, m->content ? m->content : "");
    for (int i = 0; i < m->na; i++)
        if (m->att[i].kind == ATT_TEXT && m->att[i].data && m->att[i].name && !strcmp(m->att[i].name, PASTE_ATT_NAME))
        {
            if (o->p && o->p[0])
                sb_puts(o, "\n\n");
            sb_puts(o, m->att[i].data);
        }
}

#endif /* LLAMAC_CHAT_TREE_H */
