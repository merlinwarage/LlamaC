/* privacy_ui.h - when privacy.h is used (setting pcheck, default on): requests to a server on the internet, and
   Ollama's cloud models. Two layers:
   - priv_confirm (actions.h do_send): a message that would bring a new value out is asked about: mask it, send it
     unchanged, or do not send.
   - priv_out (every place that sends a request body): what was not allowed is masked. This also covers what arrives
     without a send: tool results, compression, helper agents, the system prompt and memory.
   The stored chat keeps the real values; replies are restored (priv_restore*). The choices last until LlamaC exits.
   Not covered: images and audio, MCP servers, commands, web requests made by tools. */
#ifndef LLAMAC_PRIVACY_UI_H
#define LLAMAC_PRIVACY_UI_H

static PrivTab g_priv;
static SRWLOCK g_priv_lk = SRWLOCK_INIT; /* the worker, compression and tool threads mask and restore too */

/* does a request to url leave the local network? model: the request's model name (Ollama "-cloud" models do) */
static int priv_remote(const char *url, const char *model)
{
    size_t n = model ? strlen(model) : 0;
    if (!G.pcheck)
        return 0;
    if (n > 6 && (!strcmp(model + n - 6, "-cloud") || !strcmp(model + n - 6, ":cloud")))
        return 1;
    return url_public(url);
}
/* the body to send instead of `body` (the caller frees it), NULL = send `body` itself. masked: how many values */
static char *priv_out(const char *url, const char *body, int *masked)
{
    SB o = {0};
    const char *m;
    char model[256] = "";
    int n;
    if (masked)
        *masked = 0;
    if (!body || !*body || !G.pcheck)
        return NULL;
    if (!url_public(url))
    { /* a local server; the model name stands after the messages, so look from the end */
        for (m = body + strlen(body); m > body && !(*m == '"' && !strncmp(m, "\"model\":\"", 9)); m--)
            ;
        if (m > body)
        {
            size_t L = strcspn(m + 9, "\"");
            if (L < sizeof model)
                memcpy(model, m + 9, L), model[L] = 0;
        }
        if (!priv_remote(url, model))
            return NULL;
    }
    AcquireSRWLockExclusive(&g_priv_lk);
    n = priv_json(&g_priv, body, strlen(body), &o, 0, 0);
    ReleaseSRWLockExclusive(&g_priv_lk);
    if (!n)
    {
        free(o.p);
        return NULL;
    }
    if (masked)
        *masked = n;
    return o.p;
}
/* like priv_out, but with a table of its own: for requests whose values never come back and must not count as a
   choice for the chat (embeddings) */
static char *priv_out_once(const char *url, const char *model, const char *body)
{
    PrivTab t;
    SB o = {0};
    int n;
    if (!priv_remote(url, model))
        return NULL;
    memset(&t, 0, sizeof t);
    n = priv_json(&t, body, strlen(body), &o, 0, 0);
    priv_free(&t);
    if (!n)
    {
        free(o.p);
        return NULL;
    }
    return o.p;
}
/* puts the real values back into a reply: *s is replaced when it held a placeholder. json: *s is a JSON text (tool
   call arguments), so the values are escaped. Returns 1 when something changed. */
static int priv_restore_x(char **s, int json)
{
    SB o = {0};
    int n;
    if (!*s || !strstr(*s, "PRIVATE_"))
        return 0;
    AcquireSRWLockShared(&g_priv_lk);
    n = json ? priv_json(&g_priv, *s, strlen(*s), &o, 1, 0) : priv_unmask(&g_priv, *s, strlen(*s), &o);
    ReleaseSRWLockShared(&g_priv_lk);
    if (!n)
    {
        free(o.p);
        return 0;
    }
    free(*s);
    *s = o.p;
    return 1;
}
static int priv_restore(char **s) { return priv_restore_x(s, 0); }
static int priv_restore_json(char **s) { return priv_restore_x(s, 1); }

/* ---------- the question before a send ---------- */
/* adds the values of s to `all`, found the way priv_out finds them. how: 0 a message, 1 tool calls (JSON), 2 a file */
static void priv_collect(const char *s, int how, PrivTab *all, SB *tmp)
{
    if (!s || !*s)
        return;
    tmp->n = 0;
    if (how == 0)
        priv_text(all, s, strlen(s), tmp, 0, 0, 0);
    else if (how == 1)
        priv_json(all, s, strlen(s), tmp, 0, 0);
    else
        priv_mask(all, s, strlen(s), tmp);
}
/* the branch ending at `leaf` is about to be sent: 1 = send (the choice is remembered), 0 = the user cancelled */
static int priv_confirm(Conv *c, int leaf)
{
    typedef HRESULT(WINAPI * PFN_PTDI)(const TASKDIALOGCONFIG *, int *, int *, BOOL *);
    PrivTab found, all;
    SB m = {0}, tmp = {0};
    int choice = 0, shown;
    if (!priv_remote(G.url, G.model))
        return 1;
    memset(&found, 0, sizeof found);
    memset(&all, 0, sizeof all);
    for (int p = leaf; p >= 0; p = c->n[p].parent)
    {
        Node *nd = &c->n[p];
        priv_collect(nd->content, 0, &all, &tmp);
        priv_collect(nd->reasoning, 0, &all, &tmp);
        priv_collect(nd->tcalls, 1, &all, &tmp);
        for (int i = 0; i < nd->na; i++)
            if (nd->att[i].kind == ATT_TEXT)
                priv_collect(nd->att[i].data, 2, &all, &tmp);
    }
    free(tmp.p);
    AcquireSRWLockShared(&g_priv_lk);
    for (int i = 0; i < all.n; i++) /* what no choice covers yet */
        if (!priv_find(&g_priv, all.e[i].val, strlen(all.e[i].val)))
            priv_add(&found, all.e[i].val, strlen(all.e[i].val), all.e[i].kind, 0);
    ReleaseSRWLockShared(&g_priv_lk);
    priv_free(&all);
    if (!found.n)
        return 1;
    sb_puts(&m, "This goes to a server outside your network and contains:\n\n");
    shown = found.n < 8 ? found.n : 8;
    for (int i = 0; i < shown; i++)
    {
        const char *v = found.e[i].val;
        size_t L = strcspn(v, "\r\n"), cut = found.e[i].kind == PK_KEY || found.e[i].kind == PK_SECRET ? 6 : 48;
        if (L > cut)
        {
            L = cut;
            while (L && ((unsigned char)v[L] & 0xC0) == 0x80)
                L--;
        }
        sb_printf(&m, "  - %s: ", PRIV_NAME[found.e[i].kind]);
        sb_add(&m, v, L);
        sb_puts(&m, v[L] ? "...\n" : "\n");
    }
    if (found.n > shown)
        sb_printf(&m, "  ... and %d more\n", found.n - shown);
    sb_puts(&m, "\nMasked, the server gets placeholders such as [PRIVATE_EMAIL_1]; your chat keeps the real values.\n"
                "Only patterns are recognised: names, addresses and health details are not.");
    {
        HMODULE cc = GetModuleHandleW(L"comctl32.dll");
        PFN_PTDI fn = cc ? (PFN_PTDI)GetProcAddress(cc, "TaskDialogIndirect") : NULL;
        wchar_t *wm = w_from(m.p);
        HRESULT hr = E_FAIL;
        if (fn)
        {
            TASKDIALOGCONFIG tc;
            TASKDIALOG_BUTTON btn[2] = {{1001, L"Mask and send"}, {1002, L"Send unchanged"}};
            memset(&tc, 0, sizeof tc);
            tc.cbSize = sizeof tc;
            tc.hwndParent = owner_wnd();
            tc.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW;
            tc.dwCommonButtons = TDCBF_CANCEL_BUTTON;
            tc.pszWindowTitle = L"LlamaC";
            tc.pszMainIcon = TD_WARNING_ICON;
            tc.pszMainInstruction = L"Sensitive data in what you send";
            tc.pszContent = wm;
            tc.pButtons = btn;
            tc.cButtons = 2;
            tc.nDefaultButton = 1001;
            hr = fn(&tc, &choice, NULL, NULL);
        }
        if (FAILED(hr))
        {
            int r = MessageBoxW(owner_wnd(), wm, L"Mask it before sending? (No = send unchanged)", MB_YESNOCANCEL | MB_ICONWARNING);
            choice = r == IDYES ? 1001 : r == IDNO ? 1002 : IDCANCEL;
        }
        free(wm);
    }
    free(m.p);
    if (choice != 1001 && choice != 1002)
    {
        priv_free(&found);
        return 0;
    }
    AcquireSRWLockExclusive(&g_priv_lk);
    for (int i = 0; i < found.n; i++)
        priv_add(&g_priv, found.e[i].val, strlen(found.e[i].val), found.e[i].kind, choice == 1002);
    ReleaseSRWLockExclusive(&g_priv_lk);
    priv_free(&found);
    return 1;
}

#endif /* LLAMAC_PRIVACY_UI_H */
