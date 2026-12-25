/* loop_ui.h - LlamaC Loop, UI side (setting `loop`; the note itself is built by loop.h)
   - Before a generation (start_gen_px -> loop_gen_hook): when the prompt passes loop_pct % of the context and the
     session did some work, an auto user message (Node.loop) asks the model for handoff notes, in the same context
     (the server's prompt cache stays valid, only the notes are generated). Tools stay in the request (removing them
     would change the cached prefix); tool calls in that reply are dropped.
   - After a reply (main_window.h msg_done -> loop_after_reply): handoff reply -> new chat "<name> - part N+1" with
     the note and a "continue" message, generation starts there. A reply without tool calls while the update_plan
     checklist has open items -> a "continue" nudge (3 in a row at most). The Max tool rounds limit counts per
     session: reaching it hands off as well.
   - Fallback: no usable notes -> g_loop_fail_conv = that chat, it continues in place with the normal compression. */
#ifndef LLAMAC_LOOP_UI_H
#define LLAMAC_LOOP_UI_H

static int loop_part(Conv *c) { return c->loop_part > 0 ? c->loop_part : 1; }
static void loop_open_chat(const char *id)
{
    for (int i = 0; i < nconv; i++)
        if (!strcmp(convs[i]->id, id))
        {
            select_conv(convs[i]);
            return;
        }
    set_status(g_chats_loading ? "Still loading the chat list - try again in a moment." : "That session of the task was deleted.");
}
/* asks the model in c for handoff notes after node `parent`; stops the loop at the session limit */
static void loop_handoff(Conv *c, int parent)
{
    char msg[2400], st[300];
    int lim = ctx_lim(), words = lim / 40, u;
    if (words < 250)
        words = 250;
    if (words > 1000)
        words = 1000;
    if (cur != c)
        select_conv(c);
    if (loop_part(c) >= G.loop_max)
    {
        snprintf(st, sizeof st, "LlamaC Loop stopped: %d sessions used (Settings > Max sessions). Send a message to go on in this chat.", G.loop_max);
        c->leaf = parent;
        g_loop_fail_conv = c; /* going on here: compression keeps it inside the context */
        g_loop_fail_left = -1;
        set_busy(0);
        refresh_list();
        render_all();
        save_all();
        set_status(st);
        return;
    }
    if (c->loop_stall >= 1 && !loop_progress(c))
    { /* the second session in a row that only read: another one would do the same */
        c->leaf = parent;
        g_loop_fail_conv = c; /* no handoff for the next 3 tool rounds if you send a message */
        g_loop_fail_left = 3;
        set_busy(0);
        refresh_list();
        render_all();
        save_all();
        set_status("LlamaC Loop stopped: 2 sessions in a row filled the context by reading and saved nothing. Ask for smaller steps and send a message to go on.");
        return;
    }
    u = node_add(c, parent, ROLE_USER);
    snprintf(msg, sizeof msg, LOOP_HANDOFF, words);
    setstr(&c->n[u].content, msg);
    c->n[u].loop = 1;
    c->dirty = 1;
    g_loop_phase = 1;
    g_loop_conv = c;
    g_loop_parent = parent;
    start_gen_px(u, 1, NULL);
    snprintf(st, sizeof st, "LlamaC Loop: context at %d%% - the model writes handoff notes for session %d ...", G.loop_pct, loop_part(c) + 1);
    set_status(st);
}
/* start_gen_px: 1 = the loop took this generation over */
static int loop_gen_hook(int parent, int lim, int est)
{
    static Conv *warned;
    Node *pn;
    if (parent < 0 || parent >= cur->cnt)
        return 0;
    pn = &cur->n[parent];
    if (pn->role == ROLE_USER && !pn->loop)
        g_loop_nudges = 0; /* the user's own message */
    if (g_loop_phase || !loop_owns(cur) || lim <= 0 || est <= loop_trigger(lim))
        return 0;
    if (pn->role == ROLE_USER) /* a message is answered first; the handoff comes after its tool rounds */
        return 0;
    if (loop_rounds(cur) < 2)
    { /* over the mark right at the start: the system prompt, tools and note leave too little room for work */
        if (warned != cur)
        {
            char st[300];
            warned = cur;
            snprintf(st, sizeof st, "LlamaC Loop: the prompt is over %d%% of the context before any work - system prompt, tools and handoff note are too large for this context. Going on without a handoff.", G.loop_pct);
            set_status(st);
        }
        return 0;
    }
    loop_handoff(cur, parent);
    return 1;
}
/* the handoff notes are in: new chat, the note as its first node, continue there */
static void loop_new_session(Conv *old, const char *notes)
{
    LoopState st;
    SB doc = {0}, us = {0};
    char *xnotes;
    int part = loop_part(old) + 1, s, u;
    char title[300], msg[1200], stx[200];
    Conv *c;
    undone_fresh(old);
    loop_scan(old, &st);
    loop_undone(&st, old->undone); /* undone, and the model was not told yet: the new session's first message does */
    { /* saved notes in full: ~0.1 bytes per token of context (~3%); older ones by their first line + read_note */
        size_t fcap = (size_t)ctx_lim() / 10;
        loop_doc(&st, notes, part, &doc, &us, fcap < 2000 ? 2000 : fcap);
    }
    xnotes = st.notes.n ? xstrdup(sbs(&st.notes)) : NULL;
    loop_free(&st);
    c = conv_new();
    setstr(&c->prompt, conv_prompt(old)); /* the task goes on with the same prompt and tool set */
    c->tsov = old->tsov;
    if (old->tooloff)
        c->tooloff = xstrdup(old->tooloff);
    loop_title(old->name, part, title, sizeof title);
    setstr(&c->name, title);
    c->loop_part = part;
    snprintf(c->loop_prev, sizeof c->loop_prev, "%s", old->id);
    if (!old->loop_part)
        old->loop_part = 1;
    snprintf(old->loop_next, sizeof old->loop_next, "%s", c->id);
    old->dirty = 1;
    gid_touch(); /* a new session joins the task */
    s = node_add(c, c->root, ROLE_SYS);
    setstr(&c->n[s].content, sbs(&doc));
    setstr(&c->n[s].reasoning, sbs(&us));
    c->n[s].xnotes = xnotes; /* every saved note in full, for read_note and the next handoff */
    c->n[s].loop = 1;
    u = node_add(c, s, ROLE_USER);
    c->loop_stall = loop_progress(old) ? 0 : old->loop_stall + 1;
    snprintf(msg, sizeof msg, LOOP_CONTINUE, part);
    if (c->loop_stall) /* the session before saved nothing: say how much to read at once */
        snprintf(msg + strlen(msg), sizeof msg - strlen(msg), LOOP_STALL, loop_lines(ctx_lim()));
    setstr(&c->n[u].content, msg);
    if (old->undone)
        c->n[u].undone = xstrdup(old->undone);
    c->n[u].loop = 1;
    c->leaf = u;
    free(doc.p);
    free(us.p);
    convs_add(c);
    queue_move(old, c);
    if (G.kvslot) /* nobody continues the old session: its KV cache is not saved (hundreds of MB per file) */
        snprintf(g_slot_conv, sizeof g_slot_conv, "%s", c->id);
    g_loop_nudges = 0;
    select_conv(c);
    save_all();
    start_gen(u);
    snprintf(stx, sizeof stx, "LlamaC Loop: session %d started with a fresh context.", part);
    set_status(stx);
}
/* main_window.h MSG_TOOLRESULT: tool result node t was added. When more than the line budget (~50 bytes a line) has been read
   since the last save, a reminder goes at its end - where the model looks, unlike the system note it ignored in tests */
static void loop_tool_result(Conv *c, int t)
{
    int lim = ctx_lim();
    size_t b;
    if (!loop_owns(c) || lim <= 0 || g_loop_phase || t < 0 || t >= c->cnt)
        return;
    if (c->n[t].content && !strncmp(c->n[t].content, "Not run: LlamaC Loop", 20))
        return; /* the read gate's own refusal (LOOP_GATE_FMT) says "save first" already: kept in every later request */
    b = loop_unsaved_bytes(c);
    if (b > (size_t)loop_lines(lim) * 50)
    {
        char m[400];
        snprintf(m, sizeof m, LOOP_UNSAVED, (int)(b / 1024));
        appstr(&c->n[t].content, m);
    }
}
/* main_window.h msg_done, before the tool round of the reply that ends the path runs: past 1.6 x the soft limit of
   unsaved reading, reading tools (read_file, grep, search_files, find_symbol, summarize_file, MCP) answer "save first"
   instead of running (tools.h tool_execute). A save in the same round counts (loop_unsaved_bytes then stops at it). */
static void loop_gate_tools(Conv *c)
{
    int lim = ctx_lim();
    size_t b, gate;
    InterlockedExchange(&g_loop_noread, 0);
    if (!loop_owns(c) || lim <= 0 || g_loop_phase)
        return;
    gate = (size_t)loop_lines(lim) * 80; /* ~10k tokens at 32k context: room left for the notes before the mark */
    b = loop_unsaved_bytes(c);
    if (b > gate)
    {
        g_loop_unsaved_kb = (int)(b / 1024);
        g_loop_gate_kb = (int)(gate / 1024);
        InterlockedExchange(&g_loop_noread, 1);
        set_status("LlamaC Loop: much read without saving - reading tools wait until the model saves something.");
    }
}
/* main_window.h, a reply is complete (msg_done). *cont = tool calls will run; rlim = the tool round limit dropped
   them. Returns 1 when it started a generation (stays busy). */
static int loop_after_reply(Conv *c, int node, int *cont, int rlim)
{
    int err = g_loop_err, open, lim, est, u, r;
    char next[320], st[300];
    g_loop_err = 0;
    if (!c)
        return 0;
    if (c == g_loop_fail_conv && *cont && g_loop_fail_left > 0 && --g_loop_fail_left == 0)
        g_loop_fail_conv = NULL; /* a few tool rounds after a failed handoff: the loop tries again */
    if (g_loop_phase && c == g_loop_conv)
    { /* the handoff reply */
        const char *notes = "";
        g_loop_phase = 0;
        g_loop_conv = NULL;
        if (node >= 0 && node < c->cnt)
        {
            Node *n = &c->n[node];
            free(n->tcalls); /* "no tools now": calls made anyway are not run */
            n->tcalls = NULL;
            notes = loop_notes(n->content);
        }
        *cont = 0;
        if (g_stop)
            return 0;
        if (!err && strlen(notes) >= 80)
        {
            loop_new_session(c, notes);
            return 1;
        }
        g_loop_fail_conv = c; /* compression keeps it going; the loop tries again after 3 tool rounds */
        g_loop_fail_left = 3;
        set_status(err ? "LlamaC Loop: the handoff request failed; going on in this chat, another try in 3 tool rounds."
                       : "LlamaC Loop: no usable handoff notes; going on in this chat, another try in 3 tool rounds.");
        if (err || g_loop_parent < 0 || g_loop_parent >= c->cnt)
            return 0;
        if (cur != c)
            select_conv(c);
        start_gen_ex(g_loop_parent, 1); /* from before the handoff request: it stays as a side branch */
        return 1;
    }
    if (g_stop || err || !loop_owns(c))
    {
        g_loop_nudges = 0;
        return 0;
    }
    if (*cont)
    {
        g_loop_nudges = 0; /* working */
        return 0;
    }
    if (queue_for(c) >= 0) /* the user's queued message goes first */
        return 0;
    if (rlim)
    { /* Max tool rounds counts per session: go on in the next one */
        loop_handoff(c, c->leaf);
        return 1;
    }
    open = loop_plan_open(c, next, sizeof next);
    if (open <= 0)
    {
        if (open == 0 && c->loop_part > 0)
            set_status("LlamaC Loop: every plan item is done.");
        g_loop_nudges = 0;
        return 0;
    }
    if (g_loop_nudges >= 3)
    {
        snprintf(st, sizeof st, "LlamaC Loop stopped: the model stopped 3 times in a row with %d open plan item(s). Send a message to go on.", open);
        set_status(st);
        g_loop_nudges = 0;
        return 0;
    }
    lim = ctx_lim();
    est = est_tokens(c);
    if (lim > 0 && est > loop_trigger(lim) && loop_rounds(c) >= 2)
    {
        loop_handoff(c, c->leaf);
        return 1;
    }
    if (cur != c)
        select_conv(c);
    g_loop_nudges++;
    {
        SB m = {0};
        sb_printf(&m, LOOP_NUDGE, next);
        u = node_add(c, c->leaf, ROLE_USER);
        setstr(&c->n[u].content, sbs(&m));
        free(m.p);
    }
    c->n[u].loop = 1;
    c->dirty = 1;
    r = g_toolround; /* a nudge is not a new message: the round limit counts per session */
    start_gen(u);
    g_toolround = r;
    snprintf(st, sizeof st, "LlamaC Loop: %d plan item(s) still open - asked the model to continue (%d/3).", open, g_loop_nudges);
    set_status(st);
    return 1;
}

#endif /* LLAMAC_LOOP_UI_H */
