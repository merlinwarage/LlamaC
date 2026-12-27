/* chat_io.h - WebUI-compatible chat export/import (portable) */
#ifndef LLAMAC_CHAT_IO_H
#define LLAMAC_CHAT_IO_H

/* ======================= (de)serialisation, WebUI-compatible export ======================= */
static void att_json(SB *s, Att *a)
{
    if (a->kind == ATT_IMAGE)
    {
        sb_puts(s, "{\"type\":\"imageFile\",\"name\":");
        sb_json(s, a->name);
        sb_puts(s, ",\"base64Url\":");
        sb_json(s, a->data);
    }
    else if (a->kind == ATT_TEXT)
    {
        sb_puts(s, "{\"type\":\"textFile\",\"name\":");
        sb_json(s, a->name);
        sb_puts(s, ",\"content\":");
        sb_json(s, a->data);
        if (a->elided)
            sb_puts(s, ",\"llamacElided\":1"); /* ignored by the WebUI */
    }
    else
    {
        sb_puts(s, "{\"type\":\"audioFile\",\"name\":");
        sb_json(s, a->name);
        sb_puts(s, ",\"base64Data\":");
        sb_json(s, a->data);
        sb_puts(s, ",\"mimeType\":");
        sb_json(s, a->mime);
    }
    sb_putc(s, '}');
}
static void conv_json(SB *s, Conv *c)
{
    char *mark = (char *)calloc((size_t)c->cnt, 1);
    int *st = (int *)malloc((size_t)c->cnt * sizeof(int));
    int sp = 0, firstm = 1;
    st[sp++] = c->root;
    mark[c->root] = 1;
    while (sp)
    {
        int i = st[--sp];
        for (int k = 0; k < c->n[i].nk; k++)
        {
            int j = c->n[i].kids[k];
            if (!mark[j])
            {
                mark[j] = 1;
                st[sp++] = j;
            }
        }
    }
    sb_puts(s, "{\"conv\":{\"id\":");
    sb_json(s, c->id);
    sb_puts(s, ",\"name\":");
    sb_json(s, c->name);
    sb_printf(s, ",\"lastModified\":%lld,\"currNode\":", c->mod);
    sb_json(s, c->n[c->leaf].id);
    if (c->loop_part > 0)
    { /* LlamaC Loop: session number and the neighbouring sessions (ignored by the WebUI) */
        sb_printf(s, ",\"llamacLoopPart\":%d,\"llamacLoopPrev\":", c->loop_part);
        sb_json(s, c->loop_prev);
        sb_puts(s, ",\"llamacLoopNext\":");
        sb_json(s, c->loop_next);
        if (c->loop_stall > 0)
            sb_printf(s, ",\"llamacLoopStall\":%d", c->loop_stall);
    }
    if (c->prompt)
    { /* the saved prompt this chat uses, and a tool set picked for it (presets.h; ignored by the WebUI) */
        sb_puts(s, ",\"llamacPrompt\":");
        sb_json(s, c->prompt);
    }
    if (c->tsov > 0)
        sb_printf(s, ",\"llamacToolset\":%d", c->tsov - 1);
    if (c->act)
        sb_puts(s, ",\"llamacAction\":1");
    if (c->tooloff)
    {
        sb_puts(s, ",\"llamacToolsOff\":");
        sb_json(s, c->tooloff);
    }
    if (c->digest && c->digest[0])
    { /* the memory digest its system message was sent with (request.h digest_cached; ignored by the WebUI) */
        sb_puts(s, ",\"llamacDigest\":");
        sb_json(s, c->digest);
    }
    if (c->undone && *c->undone)
    { /* undone file changes the model has not been told about yet */
        sb_puts(s, ",\"llamacUndone\":");
        sb_json(s, c->undone);
    }
    sb_puts(s, "},\"messages\":[");
    for (int i = 0; i < c->cnt; i++)
    {
        Node *m = &c->n[i];
        if (!mark[i])
            continue;
        if (!firstm)
            sb_putc(s, ',');
        firstm = 0;
        sb_puts(s, "{\"id\":");
        sb_json(s, m->id);
        sb_puts(s, ",\"convId\":");
        sb_json(s, c->id);
        sb_printf(s, ",\"type\":\"%s\",\"timestamp\":%lld,\"role\":\"%s\",\"content\":", m->role == ROLE_ROOT ? "root" : "text", m->ts, role_name(m->role));
        sb_json(s, m->content);
        sb_puts(s, ",\"parent\":");
        if (m->parent >= 0)
            sb_json(s, c->n[m->parent].id);
        else
            sb_puts(s, "null");
        sb_puts(s, ",\"reasoningContent\":");
        sb_json(s, m->reasoning);
        if (m->model && *m->model)
        { /* the WebUI keeps the generating model per message under the same key */
            sb_puts(s, ",\"model\":");
            sb_json(s, m->model);
        }
        if (m->tin > 0 || m->tout > 0) /* llamac's own key: the WebUI's "timings" without its times (prompt_ms,
                                          predicted_ms, which llamac does not keep) could show a broken speed there */
            sb_printf(s, ",\"llamacTokens\":{\"in\":%d,\"cache\":%d,\"out\":%d}", m->tin, m->tcache, m->tout);
        if (m->tms > 0)
            sb_printf(s, ",\"llamacWorkMs\":%lld", m->tms);
        sb_puts(s, ",\"children\":[");
        for (int k = 0; k < m->nk; k++)
        {
            if (k)
                sb_putc(s, ',');
            sb_json(s, c->n[m->kids[k]].id);
        }
        sb_puts(s, "]");
        if (m->loop)
            sb_puts(s, ",\"llamacLoop\":1");
        if (m->mid)
            sb_puts(s, ",\"llamacMid\":1");
        if (m->xnotes && *m->xnotes)
        {
            sb_puts(s, ",\"llamacLoopNotes\":");
            sb_json(s, m->xnotes);
        }
        if (m->orig && *m->orig)
        {
            sb_puts(s, ",\"llamacOrigPrompt\":");
            sb_json(s, m->orig);
        }
        if (m->diff && *m->diff)
        {
            sb_puts(s, ",\"llamacDiff\":");
            sb_json(s, m->diff);
        }
        if (m->remind && *m->remind)
        {
            sb_puts(s, ",\"llamacRemind\":");
            sb_json(s, m->remind);
        }
        if (m->root && *m->root)
        {
            sb_puts(s, ",\"llamacRoot\":");
            sb_json(s, m->root);
        }
        if (m->undone && *m->undone)
        {
            sb_puts(s, ",\"llamacUndone\":");
            sb_json(s, m->undone);
        }
        if (m->na)
        {
            sb_puts(s, ",\"extra\":[");
            for (int k = 0; k < m->na; k++)
            {
                if (k)
                    sb_putc(s, ',');
                att_json(s, &m->att[k]);
            }
            sb_putc(s, ']');
        }
        if (m->tcalls && *m->tcalls)
        {
            sb_puts(s, ",\"toolCalls\":");
            sb_json(s, m->tcalls);
        }
        if (m->role == ROLE_TOOL)
        {
            sb_puts(s, ",\"toolCallId\":");
            sb_json(s, m->tcid ? m->tcid : "");
            sb_puts(s, ",\"toolName\":");
            sb_json(s, m->tname ? m->tname : "");
            if (m->elided)
                sb_printf(s, ",\"llamacElided\":%d", m->elided); /* 2 = the same call was repeated later */
        }
        sb_putc(s, '}');
    }
    sb_puts(s, "]}");
    free(mark);
    free(st);
}
static int role_from(const char *r)
{
    if (!r)
        return ROLE_USER;
    if (!strcmp(r, "assistant"))
        return ROLE_ASSIST;
    if (!strcmp(r, "system"))
        return ROLE_SYS;
    if (!strcmp(r, "tool"))
        return ROLE_TOOL;
    return ROLE_USER;
}
/* Import gives chats new ids: LlamaC Loop links between the imported chats follow them (old[i] = v[i]'s id in the
   file); a link to a chat that was not imported is dropped - it would tie the copy to the original task's sessions. */
static void conv_relink(Conv **v, const char **old, int n)
{
    for (int i = 0; i < n; i++)
    {
        char *l[2] = {v[i]->loop_prev, v[i]->loop_next};
        for (int k = 0; k < 2; k++)
        {
            int f = -1;
            for (int j = 0; l[k][0] && j < n && f < 0; j++)
                if (old[j] && !strcmp(l[k], old[j]))
                    f = j;
            if (f >= 0)
                snprintf(l[k], sizeof v[i]->loop_prev, "%s", v[f]->id);
            else
                l[k][0] = 0;
        }
    }
}
static Conv *conv_from_json(J *o, int newid)
{
    J *cj = j_get(o, "conv"), *ms = j_get(o, "messages");
    if (!cj || !ms || ms->t != J_ARR)
        return NULL;
    Conv *c = (Conv *)calloc(1, sizeof(Conv));
    int m = 0, i = 0;
    const char *s;
    for (J *e = ms->child; e; e = e->next)
        m++;
    const char **pids = (const char **)calloc((size_t)m + 1, sizeof(char *));
    c->root = -1;
    if (!newid && (s = j_str(j_get(cj, "id"))) != NULL)
    {
        strncpy(c->id, s, 39);
        c->id[39] = 0;
    }
    else
        mkid(c->id);
    c->name = xstrdup((s = j_str(j_get(cj, "name"))) ? s : "Imported chat");
    c->mod = (long long)j_num(j_get(cj, "lastModified"), (double)time(NULL) * 1000);
    c->loop_part = (int)j_num(j_get(cj, "llamacLoopPart"), 0);
    if (c->loop_part < 0)
        c->loop_part = 0;
    c->loop_stall = (int)j_num(j_get(cj, "llamacLoopStall"), 0);
    if (c->loop_stall < 0)
        c->loop_stall = 0;
    if ((s = j_str(j_get(cj, "llamacLoopPrev"))) != NULL)
        snprintf(c->loop_prev, sizeof c->loop_prev, "%s", s);
    if ((s = j_str(j_get(cj, "llamacLoopNext"))) != NULL)
        snprintf(c->loop_next, sizeof c->loop_next, "%s", s);
    if ((s = j_str(j_get(cj, "llamacDigest"))) != NULL && *s)
        c->digest = xstrdup(s);
    if ((s = j_str(j_get(cj, "llamacUndone"))) != NULL && *s)
        c->undone = xstrdup(s);
    if ((s = j_str(j_get(cj, "llamacPrompt"))) != NULL)
        c->prompt = xstrdup(s);
    if ((s = j_str(j_get(cj, "llamacToolsOff"))) != NULL)
    {
        c->tooloff = xstrdup(s);
        tooloff_migrate(c->tooloff);
    }
    if (j_get(cj, "llamacToolset"))
    {
        int t = (int)j_num(j_get(cj, "llamacToolset"), -1);
        c->tsov = t >= 0 && t < 100 ? t + 1 : 0;
    }
    c->act = j_num(j_get(cj, "llamacAction"), 0) != 0;
    for (J *e = ms->child; e; e = e->next, i++)
    {
        const char *type = j_str(j_get(e, "type"));
        int isroot = type && !strcmp(type, "root");
        int idx = node_add(c, -1, isroot ? ROLE_ROOT : role_from(j_str(j_get(e, "role"))));
        Node *nd = &c->n[idx];
        if ((s = j_str(j_get(e, "id"))) != NULL)
        {
            strncpy(nd->id, s, 39);
            nd->id[39] = 0;
        }
        if ((s = j_str(j_get(e, "content"))) != NULL)
            setstr(&nd->content, s);
        if ((s = j_str(j_get(e, "reasoningContent"))) != NULL || (s = j_str(j_get(e, "thinking"))) != NULL)
            setstr(&nd->reasoning, s); /* "thinking": the newer WebUI's name for it (import only; export unchanged) */
        if ((s = j_str(j_get(e, "toolCalls"))) != NULL && *s)
            setstr(&nd->tcalls, s);
        if ((s = j_str(j_get(e, "toolCallId"))) != NULL)
            setstr(&nd->tcid, s);
        if ((s = j_str(j_get(e, "toolName"))) != NULL)
            setstr(&nd->tname, s);
        if ((s = j_str(j_get(e, "model"))) != NULL && *s)
            setstr(&nd->model, s);
        if ((s = j_str(j_get(e, "llamacRemind"))) != NULL && *s)
            setstr(&nd->remind, s);
        if ((s = j_str(j_get(e, "llamacRoot"))) != NULL && *s)
            setstr(&nd->root, s);
        if ((s = j_str(j_get(e, "llamacUndone"))) != NULL && *s)
            setstr(&nd->undone, s);
        if ((s = j_str(j_get(e, "llamacLoopNotes"))) != NULL && *s)
            setstr(&nd->xnotes, s);
        if ((s = j_str(j_get(e, "llamacOrigPrompt"))) != NULL && *s)
            setstr(&nd->orig, s);
        if ((s = j_str(j_get(e, "llamacDiff"))) != NULL && *s)
            setstr(&nd->diff, s);
        nd->ts = (long long)j_num(j_get(e, "timestamp"), (double)nd->ts);
        { /* token counts: llamac's "llamacTokens", else the WebUI's "timings" (prompt_n = processed, without the
             cached part; llamac itself saved them so for a day, 2026-12-20) */
            J *lt = j_get(e, "llamacTokens"), *tm = j_get(e, "timings");
            double pn = -1, cn = 0, gn = 0, ms;
            if (lt && lt->t == J_OBJ)
            {
                cn = j_num(j_get(lt, "cache"), 0);
                pn = j_num(j_get(lt, "in"), 0) - cn;
                gn = j_num(j_get(lt, "out"), 0);
            }
            else if (tm && tm->t == J_OBJ)
            {
                pn = j_num(j_get(tm, "prompt_n"), 0);
                cn = j_num(j_get(tm, "cache_n"), 0);
                gn = j_num(j_get(tm, "predicted_n"), 0);
            }
            if (pn >= 0 && cn >= 0 && gn >= 0 && pn + cn < 1e9 && gn < 1e9) /* nonsense stays 0 */
            {
                nd->tin = (int)(pn + cn);
                nd->tcache = (int)cn;
                nd->tout = (int)gn;
            }
            ms = j_num(j_get(e, "llamacWorkMs"), 0);
            if (ms <= 0 && tm && tm->t == J_OBJ) /* a WebUI reply: its prompt and generation times */
                ms = j_num(j_get(tm, "prompt_ms"), 0) + j_num(j_get(tm, "predicted_ms"), 0);
            nd->tms = ms > 0 && ms < 1e11 ? (long long)ms : 0; /* range checked before the cast (out of range is UB) */
        }
        nd->elided = (int)j_num(j_get(e, "llamacElided"), 0) == 2 ? 2 : j_num(j_get(e, "llamacElided"), 0) != 0;
        nd->loop = j_num(j_get(e, "llamacLoop"), 0) != 0;
        nd->mid = j_num(j_get(e, "llamacMid"), 0) != 0;
        pids[idx] = j_str(j_get(e, "parent"));
        if (isroot && c->root < 0)
            c->root = idx;
        for (J *x = (j_get(e, "extra") ? j_get(e, "extra")->child : NULL); x; x = x->next)
        {
            const char *t = j_str(j_get(x, "type")), *nm = j_str(j_get(x, "name"));
            if (!t)
                continue;
            if (!strcmp(t, "imageFile"))
                att_add(nd, ATT_IMAGE, nm, j_str(j_get(x, "base64Url")), "");
            else if (!strcmp(t, "audioFile"))
                att_add(nd, ATT_AUDIO, nm, j_str(j_get(x, "base64Data")), j_str(j_get(x, "mimeType")));
            else if (j_str(j_get(x, "content")))
            {
                att_add(nd, ATT_TEXT, nm, j_str(j_get(x, "content")), "");
                nd->att[nd->na - 1].elided = j_num(j_get(x, "llamacElided"), 0) != 0;
            }
        }
    }
    if (c->root < 0)
        c->root = node_add(c, -1, ROLE_ROOT);
    for (i = 0; i < m; i++)
    {
        if (i == c->root)
            continue;
        int p = c->root;
        if (pids[i] && i > 0 && !strcmp(c->n[i - 1].id, pids[i]))
            p = i - 1; /* the usual case (a linear chat): no O(n^2) scan when loading every chat at start-up */
        else if (pids[i])
            for (int k = 0; k < c->cnt; k++)
                if (!strcmp(c->n[k].id, pids[i]))
                {
                    p = k;
                    break;
                }
        if (p == i)
            p = c->root;
        c->n[i].parent = p;
        kid_add(c, p, i);
    }
    c->leaf = -1;
    if ((s = j_str(j_get(cj, "currNode"))) != NULL)
        for (int k = 0; k < c->cnt; k++)
            if (!strcmp(c->n[k].id, s))
            {
                int x = k, g = 0;
                while (x >= 0 && x != c->root && g++ < c->cnt)
                    x = c->n[x].parent;
                if (x == c->root)
                    c->leaf = k;
                break;
            }
    if (c->leaf < 0)
        c->leaf = deepest(c, c->root);
    free(pids);
    return c;
}

#endif /* LLAMAC_CHAT_IO_H */
