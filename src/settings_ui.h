/* settings_ui.h - Settings dialog */
#ifndef LLAMAC_SETTINGS_UI_H
#define LLAMAC_SETTINGS_UI_H

static void layout(void);          /* main_window.h */
static void root_btn_update(void); /* main_window.h: the header's root folder button */
/* ---------- settings window (values left empty = use llama-server's own) ---------- */
static HWND hSet, setCtl[NFIELDS];
static HWND hUrlEdit, hUrlCombo; /* Server URL: plain box for llama.cpp, Ollama and Strata, editable list of APIs */
/* the provider the dialog shows, and the plain box's URL of each provider using it (swapped on a switch) */
static int s_prov;
static char s_url_ll[sizeof G.llurl], s_url_ol[sizeof G.olurl], s_url_st[sizeof G.sturl]; /* all the same size */
static char *s_url_of(int prov) { return prov == PROV_OLLAMA ? s_url_ol : prov == PROV_STRATA ? s_url_st : s_url_ll; }
/* API key per URL while the dialog is open: the key box follows the shown URL. s_keyurl = the URL the key box
   belongs to now; s_keys = the map with what was typed for other URLs in this dialog (written to G.keys on OK). */
static char s_keys[sizeof G.keys], s_keyurl[sizeof G.url];
static int setDone;
/* stored text uses \n; the edit control needs \r\n */
static wchar_t *sys_to_edit(const char *u)
{
    SB c = {0};
    wchar_t *w;
    for (; *u; u++)
    {
        if (*u == '\r')
            continue;
        if (*u == '\n')
            sb_putc(&c, '\r');
        sb_putc(&c, *u);
    }
    w = w_from(c.p ? sbs(&c) : "");
    free(c.p);
    return w;
}
static void strip_cr(char *s)
{
    char *d = s;
    for (; *s; s++)
        if (*s != '\r')
            *d++ = *s;
    *d = 0;
}

/* ---------- saved prompts: Settings only edits them; the Prompt button in the input box picks the one each chat uses
   (presets.h). The editor: name combo, Save, Delete, the text, the prompt's tool set (hSysTools) and its reminder
   (hSysRem; non-empty replaces the Global reminder). The other values a prompt stores (sampling, thinking budget,
   kwargs, tools off, skills) stay as they are in prompts.json; picking a prompt here applies nothing. */
static HWND hSysEdit, hSysCombo, hSysTools, hSysRem;
static Cfg *s_view; /* what the page shows: G with the global values of what a chat's prompt can set (prof_base_put) */

/* a control's text, blanks around it trimmed (caller frees); "" without the control */
static char *sysp_trimmed(HWND c)
{
    char *t = c ? get_text(c) : xstrdup(""), *s = t, *e;
    while (*s == ' ' || *s == '\t')
        s++;
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t'))
        *--e = 0;
    memmove(t, s, strlen(s) + 1);
    return t;
}
static char *sysp_combo_name(void) { return sysp_trimmed(hSysCombo); }
static void sysp_fill_combo(const char *sel)
{
    SendMessageW(hSysCombo, CB_RESETCONTENT, 0, 0);
    for (int i = 0; i < nSysP; i++)
    {
        wchar_t *w = w_from(sysP[i].name);
        SendMessageW(hSysCombo, CB_ADDSTRING, 0, (LPARAM)w);
        free(w);
    }
    int k = sel ? sysp_find(sel) : -1;
    if (k >= 0)
        SendMessageW(hSysCombo, CB_SETCURSEL, (WPARAM)k, 0);
    else
    {
        wchar_t *w = w_from(sel ? sel : "");
        SetWindowTextW(hSysCombo, w);
        free(w);
    }
}
/* the editor's tool set combo: item data -1 = the global setting, else the saved set number */
static void sysp_tools_fill(HWND cb)
{
    SendMessageW(cb, CB_SETITEMDATA, (WPARAM)SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)L"Tool set: the global setting"), (LPARAM)-1);
    for (int i = 0; i < NTOOLSETS; i++)
    {
        char t[160];
        wchar_t *w;
        snprintf(t, sizeof t, "Tool set: %s", TOOLSETS[i].name);
        w = w_from(t);
        SendMessageW(cb, CB_SETITEMDATA, (WPARAM)SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)w), (LPARAM)TOOLSETS[i].id);
        free(w);
    }
}
static int sysp_ts(const SysPrompt *p) { return p->vals[PK_TOOLSET] && p->vals[PK_TOOLSET][0] ? atoi(p->vals[PK_TOOLSET]) : -1; }
static const char *sysp_rem(const SysPrompt *p) { return p->vals[PK_REMIND] ? p->vals[PK_REMIND] : ""; }
static void sysp_on_select(void)
{
    int k = (int)SendMessageW(hSysCombo, CB_GETCURSEL, 0, 0);
    wchar_t *w;
    if (k < 0 || k >= nSysP)
        return;
    w = sys_to_edit(sysP[k].text);
    SetWindowTextW(hSysEdit, w);
    free(w);
    if (hSysTools)
        ts_combo_set(hSysTools, sysp_ts(&sysP[k]));
    if (hSysRem)
    {
        w = w_from(sysp_rem(&sysP[k]));
        SetWindowTextW(hSysRem, w);
        free(w);
    }
}
/* the editor's text, tool set and reminder under the name in the box (a new prompt or a changed one). quiet (OK): no
   message, and an unnamed or empty new prompt is not made. 1 = stored or nothing to store */
static int sysp_store(HWND h, int quiet)
{
    char *nm = sysp_combo_name(), *tx, *rem, v[16];
    int k, ts = hSysTools ? ts_combo_get(hSysTools) : -1;
    if (!*nm)
    {
        free(nm);
        if (quiet)
            return 1;
        MessageBoxW(h, L"Type a name for this prompt in the box first.", L"Save prompt", MB_OK | MB_ICONINFORMATION);
        SetFocus(hSysCombo);
        return 0;
    }
    tx = get_text(hSysEdit);
    strip_cr(tx);
    rem = sysp_trimmed(hSysRem);
    k = sysp_find(nm);
    if ((k >= 0 && !strcmp(sysP[k].text, tx) && sysp_ts(&sysP[k]) == ts && !strcmp(sysp_rem(&sysP[k]), rem)) ||
        (k < 0 && quiet && !*tx && !*rem))
    { /* unchanged, or a name typed without text */
        free(rem);
        free(tx);
        free(nm);
        return 1;
    }
    if (k < 0 && (k = sysp_add(nm, "")) < 0)
    {
        free(rem);
        free(tx);
        free(nm);
        return 0;
    }
    snprintf(sysP[k].name, sizeof sysP[k].name, "%s", nm);
    free(sysP[k].text);
    sysP[k].text = tx;
    free(sysP[k].vals[PK_TOOLSET]);
    snprintf(v, sizeof v, "%d", ts);
    sysP[k].vals[PK_TOOLSET] = ts < 0 ? NULL : xstrdup(v);
    if (*rem || sysP[k].vals[PK_REMIND]) /* emptied: kept as "" (= the global reminder), never added to a prompt without it */
    {
        free(sysP[k].vals[PK_REMIND]);
        sysP[k].vals[PK_REMIND] = rem;
    }
    else
        free(rem);
    sysp_save();
    sysp_fill_combo(sysP[k].name);
    free(nm);
    return 1;
}
/* OK: edits made in the editor are kept, as Save would; text without a name stops OK. 0 = stay in the dialog */
static int sysp_commit(HWND h)
{
    char *nm, *tx, *rem;
    int empty;
    if (!hSysCombo || !hSysEdit)
        return 1;
    nm = sysp_combo_name();
    tx = get_text(hSysEdit);
    rem = sysp_trimmed(hSysRem);
    empty = !*nm && (*tx || *rem);
    free(nm);
    free(tx);
    free(rem);
    if (empty)
    {
        MessageBoxW(h, L"The prompt text or reminder has no name, so it would be lost. Type a name in the box above it (then OK saves it), or clear them.",
                    L"Saved prompts", MB_OK | MB_ICONINFORMATION);
        SetFocus(hSysCombo);
        return 0;
    }
    return sysp_store(h, 1);
}
static void sysp_on_delete(HWND h)
{
    char *nm = sysp_combo_name();
    int k = sysp_find(nm);
    free(nm);
    if (k < 0)
        return;
    wchar_t q[220], *wn = w_from(sysP[k].name);
    _snwprintf(q, 220, L"Delete the saved prompt \"%ls\"? Chats that use it then send no system prompt until you pick another.", wn);
    q[219] = 0;
    free(wn);
    if (MessageBoxW(h, q, L"Delete prompt", MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    free(sysP[k].text);
    for (int i = 0; i < NPK; i++)
        free(sysP[k].vals[i]);
    memmove(sysP + k, sysP + k + 1, (nSysP - k - 1) * sizeof *sysP);
    nSysP--;
    sysp_save();
    sysp_fill_combo("");
    SetWindowTextW(hSysEdit, L"");
    if (hSysTools)
        ts_combo_set(hSysTools, -1);
    if (hSysRem)
        SetWindowTextW(hSysRem, L"");
}

/* Windows folder dialog; path is the start folder on entry and the choice on return. 1 = chosen. */
static int pick_folder(HWND owner, const wchar_t *title, wchar_t *path, size_t cap)
{
    IFileOpenDialog *d = NULL;
    IShellItem *it = NULL;
    int ok = 0;
    HRESULT hc = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (SUCCEEDED(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog, (void **)&d)))
    {
        DWORD o = 0;
        IFileOpenDialog_GetOptions(d, &o);
        IFileOpenDialog_SetOptions(d, o | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        IFileOpenDialog_SetTitle(d, title);
        if (path[0])
        {
            IShellItem *f = NULL;
            if (SUCCEEDED(SHCreateItemFromParsingName(path, NULL, &IID_IShellItem, (void **)&f)))
            {
                IFileOpenDialog_SetFolder(d, f);
                IShellItem_Release(f);
            }
        }
        if (SUCCEEDED(IFileOpenDialog_Show(d, owner)) && SUCCEEDED(IFileOpenDialog_GetResult(d, &it)))
        {
            PWSTR s = NULL;
            if (SUCCEEDED(IShellItem_GetDisplayName(it, SIGDN_FILESYSPATH, &s)))
            {
                wcsncpy(path, s, cap - 1);
                path[cap - 1] = 0;
                CoTaskMemFree(s);
                ok = 1;
            }
            IShellItem_Release(it);
        }
        IFileOpenDialog_Release(d);
    }
    if (SUCCEEDED(hc))
        CoUninitialize();
    return ok;
}

/* ---------- dialog layout ----------
   One scrolling page of sections; the list on the left names them, highlights the one in view and glides to the one
   clicked. Each setting is a card: title and a short description on the left, the control on the right, or under
   the text for wide values (URLs, folders, JSON, the system prompt). The full explanation stays in the tooltip of the
   card and of its control. '#' = section (label, desc = subtitle, icon = Segoe Fluent Icons / MDL2 glyph), '!' = an
   action card with buttons. Fields not listed here get no control and OK keeps their value. */
typedef struct
{
    const char *key, *label, *desc, *tip;
    unsigned icon;
} SItem;
static const SItem SLAY[] = {
    {"#", "Connection", "Where the chat is sent.", NULL, 0xE774},
    {"provider", "Provider", "llama.cpp, Ollama, Strata, or an OpenAI-compatible API. A cloud API receives the whole chat.",
     "llama.cpp (llama-server): everything works (context size from /props, KV cache per chat, token shading, Template, reasoning settings). "
     "Ollama: a local Ollama server; the context size comes from Ollama (the model is loaded before the first message), the llama.cpp-only features are off. "
     "Strata: a local Strata server; context size, thinking switch, KV cache per chat and most sampling fields work as with llama.cpp. Not used: DRY, reasoning format, parallel tool calls, token shading. The speed is an estimate (~) while the reply runs and exact at its end. "
     "OpenAI-compatible API: OpenAI, Gemini, Claude, vLLM, LM Studio and others - only standard request fields are sent, the llama.cpp features are off; compression starts at ~400k tokens unless Context limit is set. "
     "A cloud API receives everything in the chat: attachments, file tool results, knowledge passages. Do not use it for data that must not leave the company."},
    {"url", "Server URL", "llama.cpp / Ollama / Strata: the server address. API: the base URL with the version path, e.g. https://api.openai.com/v1.",
     "llama.cpp: its address, e.g. http://127.0.0.1:8080 (models from /v1/models, context size and sampling defaults from /props). "
     "Ollama: its address, e.g. http://127.0.0.1:11434 (without /v1). "
     "Strata: its address, e.g. http://127.0.0.1:8080, or the port it was started with (without /v1). "
     "OpenAI-compatible API: the base URL including the version path, as in the provider's docs: https://api.openai.com/v1, https://generativelanguage.googleapis.com/v1beta/openai, https://api.anthropic.com/v1 (requests go to <URL>/chat/completions, the model list to <URL>/models). In that mode the box lists API addresses: pick one or type another; the one saved with OK moves to the top (the list is the urls= line in settings.v2.txt)."},
    {"key", "API key", "Kept per server URL, stored encrypted for your Windows account.",
     "Sent as 'Authorization: Bearer <key>'. llama-server: only when started with --api-key. Cloud APIs: the API key from the provider's console. "
     "A key is kept per Server URL: picking another URL (or switching Provider) shows that URL's key, or an empty box. Stored encrypted for your Windows account."},
    {"pcheck", "Check data sent to internet servers", "Asks before identifiers or secrets leave your network, and can mask them.",
     "Applies when the server address is on the internet (and to Ollama's cloud models); a server on this PC or your network is never checked. "
     "Recognised by pattern: TAJ and tax ID numbers, ID card numbers, IBANs, payment cards, e-mail addresses, phone numbers, private keys, API keys and passwords written as password=... "
     "When you send, you choose: mask them or send them unchanged. What arrives later without a send (tool results, helper agents) is masked. Your chat keeps the real values. "
     "It is an aid, not a guarantee: names, addresses, health details, images and audio are not checked, and neither is what MCP servers or commands send."},
    {"model", "Model", "Normally picked in the main window. Type one if the server does not list its models.",
     "Model name sent with each request. Normally chosen in the list at the top of the main window; type one here when the server does not list its models (the name from the provider's docs, e.g. gpt-4.1 or claude-opus-5-5)."},

    {"#", "Prompts", "Saved prompts. The Prompt button in the input box picks one for each chat; here you write and edit them.", NULL, 0xE8BD},
    {"sys", "Saved prompts", "Pick a prompt to edit it, or type a new name. Save (or OK) stores the text, its tool set and its reminder.",
     "Kept in data\\prompts.json. A chat sends its prompt's text as the system message, with the prompt's tool set; the prompt's reminder, when it has one, replaces the Global reminder. Other values a prompt stores (sampling, thinking budget, kwargs, tools switched off) are kept as they are; what a prompt does not set comes from the settings on this page."},
    {"remind", "Global reminder", "Added to the end of your message when it is sent and kept with it; not shown. A prompt's own reminder replaces it.",
     "A few words added to the end of your message when it is sent, e.g. 'Answer in Hungarian. Keep it short.' Small models follow instructions at the end of the context better than ones at the start. It stays with each message it was sent with (not shown), so the server's prompt cache stays valid; a few tokens per message. "
     "Used by chats whose prompt has no reminder of its own: a prompt's reminder (Saved prompts above) replaces this one, it is not added to it."},

    {"#", "Sampling", "Empty = the server's value (shown grey in the box).", NULL, 0xE9E9},
    {"temp", "Temperature", "Lower is focused and repeatable, higher is more varied.", "Randomness. Lower = focused and repeatable, higher = more varied. Empty = server value (shown grey in the box)."},
    {"top_k", "Top K", "Sample only from the K most likely tokens. 0 = off.", "Sample only from the K most likely tokens. 0 = off."},
    {"top_p", "Top P", "Sample from the smallest set of tokens whose probabilities add up to P. 1 = off.", "Sample from the smallest set of tokens whose probabilities add up to P. 1 = off."},
    {"min_p", "Min P", "Drop tokens less likely than P x the most likely one. 0 = off.", "Drop tokens less likely than P x the most likely token. 0 = off."},
    {"rep", "Repeat penalty", "Lowers the chance of recently used tokens. 1 = off.", "Repeat penalty: lowers the chance of recently used tokens. 1 = off."},
    {"pres", "Presence penalty", "Lowers the chance of any token that already appeared. 0 = off.", "Presence penalty: lowers the chance of any token that already appeared. 0 = off."},
    {"freq", "Frequency penalty", "Grows with how often a token appeared. 0 = off.", "Frequency penalty: grows with how often a token appeared. 0 = off."},
    {"dry", "DRY multiplier", "Penalizes repeating whole sequences. 0 = off.", "DRY multiplier: penalizes repeating whole sequences. 0 = off."},
    {"maxtok", "Max tokens", "Most tokens generated per reply. Empty or 0 = not sent.", "Most tokens generated per reply. Empty, 0 or negative = not sent (server value applies)."},
    {"seed", "Seed", "A fixed seed gives repeatable output. Empty = random.", "Random seed for repeatable output. Empty or negative = not sent (random)."},
    {"rbud", "Thinking budget", "Most tokens a reasoning model may think per reply. Empty = not sent.", "Reasoning budget: most tokens a reasoning model may think per reply (reasoning_budget_tokens, needs a recent llama-server). Empty = not sent."},
    {"!reset", "Reset sampling", "Clear every value above, so all of them come from the server again.", "Clear all sampling overrides, so every value comes from llama-server again. Takes effect with OK."},

    {"#", "Request & template", "What the chat template and the request body get besides the messages.", NULL, 0xE943},
    {"keepthink", "Reasoning back", "Send earlier reasoning back: 0 never, 1 auto, 2 every reply.",
     "Sends the model's reasoning back with its earlier replies (llama-server only). 1 = auto: every reply when the server reports that the chat template keeps old reasoning (e.g. Qwen4) - leaving it out later would make the server reprocess the whole previous turn - otherwise only the current turn, so the model keeps its plan across tool calls. 2 = every reply always. 0 = never (older behaviour). Reasoning is dropped first when a request would not fit."},
    {"rfmt", "Reasoning format", "auto, none or deepseek. Empty = the server's setting.",
     "Sent as reasoning_format: auto, none or deepseek. Empty = server setting. Decides whether the model's thinking arrives separately (shown as a Thinking block) or inline in the answer."},
    {"stop", "Stop strings", "Generation stops at any of these. Separate them with |.", "Generation stops when one of these appears. Separate several with |, e.g.  </answer>|###"},
    {"kwargs", "Template kwargs", "A JSON object for the chat template, e.g. {\"enable_thinking\": false}.",
     "JSON object passed to the server's Jinja chat template as chat_template_kwargs, e.g. {\"enable_thinking\": false}. Ignored unless it is a valid JSON object. Also sent with the compression summary request."},
    {"custom", "Extra request JSON", "Fields added to every chat request, e.g. {\"n_probs\": 0}.",
     "Extra fields added to every chat request, written as a JSON object, e.g. {\"n_probs\": 0}. For server options that have no setting here."},

    {"#", "Context & compression", "Keeping long chats inside the model's context.", NULL, 0xEC4A},
    {"ctxlimit", "Context limit", "Tokens that compression and fitting work with. 0 = the server's n_ctx; with an API, 470k (compresses at ~400k).",
     "Context size in tokens that compression and fitting work with. 0 = the server's n_ctx (from /props). An OpenAI-compatible API "
     "reports no size: 0 then means 470k (compression starts at ~400k), or the smaller size the API named when it refused a prompt as "
     "too long (learned per model; then the chat is compressed and sent again once). Set it lower to compress earlier."},
    {"autocompact", "Auto-compress", "Near the limit, shorten old tool results first, then summarize older messages.",
     "When the conversation nears the context limit: first old tool results are shortened (instant), and only if that is not enough the model summarizes the older messages. The originals stay in the previous branch (<)."},
    {"compactpct", "Compress at %", "Percent of the context limit (30-95). 0 = auto.",
     "Start compressing when the prompt reaches this % of the context limit (30-95). 0 = auto: keeps max(15%, 4096 tokens) free for the reply."},
    {"precompact", "Compress early", "Prepare the compression while you read, not when you send.",
     "After a reply, when the context is above 85% of the compression point, compress while you read instead of when you send. Sending a message that still fits cancels it."},
    {"sumbud", "Summary budget", "Thinking tokens allowed before the summary is written. 0 = no limit.",
     "Most tokens a reasoning model may think before writing the compression summary (reasoning_budget_tokens; needs a recent llama-server). Makes compression much faster. 0 = no limit."},
    {"budget", "Fit requests into the context", "Shorten or leave out old parts of a request that would not fit. Nothing is deleted.",
     "If a request would not fit, old tool results are shortened, large ones clipped and, as a last resort, early messages left out of that request - instead of a server error. Nothing is deleted from the chat."},
    {"kvslot", "KV cache per chat", "Save and restore the server's cache when you switch chats (needs --slot-save-path).",
     "Saves the server's KV cache when you switch chats and restores it when you come back, so a long chat is not processed again (seconds instead of minutes). Start llama-server with --slot-save-path <folder>. Uses slot 0."},
    {"kvdir", "KV slot folder", "The server's --slot-save-path, when it runs on this PC: files are checked and pruned.",
     "Optional: the server's --slot-save-path folder when llama-server runs on this PC: a full path such as I:\\AI\\llama-server\\slot-save, or one relative to the folder of llamac.exe such as llama-server\\slot-save. Then a chat's file is checked before restoring, deleted with the chat, and old files are removed above the limit. Only llamac-*.bin files are deleted."},
    {"kvmax", "KV folder limit (GB)", "Space the saved caches may use; the oldest go first. 0 = no limit.",
     "Most space the saved KV caches (llamac-*.bin) may use in the KV slot folder; the oldest are deleted first. A 27B model needs about 0.5-1 GB per chat. 0 = no limit."},

    {"#", "Knowledge folder", "Passages from your documents, found by their words and attached to your messages.", NULL, 0xE8F1},
    {"kb", "Use the knowledge folder", "Search the folder when you send, and attach the best passages.",
     "When you send a message, the knowledge folder is searched for passages that match it (by its words, no model needed; accents and word endings do not matter) and the best ones are attached to the message, shown as 'knowledge: file, line'. Works with any model. Nothing is attached when nothing matches well. Messages starting with / are not searched."},
    {"kbdir", "Folder", "PDF, DOCX, XLSX and text files, subfolders included.",
     "Folder with your documents: PDF, DOCX, XLSX and any text file, subfolders included (hidden files and dot folders are skipped). Indexed in the background at start, after Settings, and at most once a minute when you send; the extracted text is cached in data\\kb, so only new and changed files are read again. A relative path starts at the folder of llamac.exe."},
    {"kbtop", "Passages per message", "About 300 tokens each. 0 = 4, at most 12.",
     "Most passages attached to one message, each about 1200 characters (roughly 300 tokens). Fewer = less context used. 0 = 4, at most 12."},

    {"kbemb", "Search by meaning too", "Finds passages that say the same in other words or another language. Needs an embedding model.",
     "Besides the word search, passages are compared by meaning with an embedding model, so a question finds synonyms and text in another language. "
     "llama.cpp: a llama-server started with --embeddings and an embedding model (usually a second one next to the chat server). Ollama: pull an embedding model, e.g. bge-m3 or nomic-embed-text. OpenAI-compatible APIs: a model such as text-embedding-3-small. "
     "Every passage of the folder is sent to the embeddings server once: with a server on the internet your documents leave the network. When that server cannot be reached, the word search alone is used."},
    {"kbemburl", "Embeddings server", "Empty = the chat server above.",
     "Address of the server with the embedding model, e.g. http://127.0.0.1:8081. Empty = the Server URL of the Connection section. An API key saved for this address is used (enter it once as Server URL to save one)."},
    {"kbembmodel", "Embedding model", "Its name, e.g. bge-m3. llama-server needs none.",
     "The model name sent with embedding requests. Required by Ollama and by APIs; llama-server serves the one it was started with. Changing it reads the folder's passages again."},
    {"kbsim", "Least similarity (%)", "A passage below this is not attached by meaning. 50 suits many models.",
     "How similar a passage must be to the message to be attached by meaning (cosine similarity in percent). The right value depends on the model: raise it when unrelated passages appear, lower it when expected ones are missing. The status line shows the best similarity of each search."},

    {"#", "Scanned documents", "PDFs whose pages are pictures.", NULL, 0xE8A5},
    {"ocr", "Read scanned PDFs (OCR)", "Windows recognises the text on this PC. Nothing is sent anywhere for it.",
     "A PDF without text (a scan) is read with Windows' own text recognition, for attachments, the file tools and the knowledge folder. It runs on this PC, about half a second a page, at most 50 pages. Recognised text can contain errors: check names and numbers against the original. PDFs that mix text pages and scanned pages are read as text only."},
    {"ocrlang", "OCR language", "e.g. hu or en-US. Empty = your Windows languages.",
     "The language of the scanned documents. It needs the matching Windows language feature (Settings > Time & language > Language & region: add the language with optical character recognition). Empty = the first of your Windows languages that has it."},

    {"#", "Tools & memory", "What the model may do on its own.", NULL, 0xE90F},
    {"tools", "Enable tools", "Files, memory and MCP servers. Read-only tools run without asking.",
     "Lets the model call tools: file tools (need a root folder: the folder button left of the model list), memory and MCP servers. Read-only tools run without asking."},
    {"toolset", "Tool set", "Which tools the model gets when the chat's prompt does not choose a tool set. The Tools button in the input box switches it too.",
     "Which tools the model gets; the Tools button in the input box switches it too. All: every tool. General: read, search and write files and documents, summaries, helper agents, memory, no commands. Coding: files, search, edit, shell, plan, helper agents. Research: read-only files, summaries, helper agents, memory. Writing: read and write documents, no shell. Chat: date, memory, guides and MCP. None: no tools at all (needed for token confidence shading). Smaller sets mean fewer tool definitions (often 1-3k tokens less per request) and fewer wrong tool choices. Tools unticked in the Tools list stay off in every set; MCP tools are in every set but None."},
    {"fswrite", "Write tools", "Write, edit, move and delete files. Each call asks unless auto-approve is on.",
     "Adds write_file, edit_file, create_directory, move_path and delete_file. Each call asks for approval unless auto-approve is on."},
    {"shell", "Shell commands", "run_command in cmd.exe, starting in the root folder. Not sandboxed.",
     "Adds run_command: runs cmd.exe commands starting in the root folder. A command can reach anything your Windows account can."},
    {"autoappr", "Auto-approve every call", "Runs all tool calls without asking, writes and shell commands included.",
     "Runs every tool call without asking, including writes, deletes and shell commands."},
    {"verify", "Verify command", "Runs after each tool round that changed files, e.g. build.bat or npm test.",
     "Run after every tool round that changed files, e.g. build.bat or npm test (cmd.exe, in the root folder, 5 min limit). Its result is added to the tool result, so the model sees build errors at once. Runs without asking: it is your own command."},
    {"critique", "Self-check answers", "A helper agent checks each final answer and its file changes once; the model corrects what is wrong.",
     "After each final answer, a helper agent (the same model, its own context) gets your message and the answer and looks for real errors: wrong facts or numbers, broken logic or code, parts left unanswered. With a root folder it can read the files (and run commands where the chat allows them). When the model changed files for your message, the helper reviews those changes instead: it gets their diffs, reads the files and what depends on them, and the model then fixes the problems it confirms. When it finds nothing, the answer stands and the status line says so. When it finds a problem, the model writes the corrected answer, which replaces the draft (folded above it), or keeps its answer with \"Checked: no changes.\" Once per message; with LlamaC Loop on, when the task is finished (not while the loop goes on). Makes answers slower: the helper's requests, and one more for a correction. Needs tools on and a tool set other than None; with llama.cpp, the server's slot count (/props)."},
    {"toolmax", "Max tool rounds", "Tool rounds for one message before it is stopped. Empty or 0 = 10.",
     "How many tool-call rounds the model may do for one message before it is stopped. Empty or 0 = 10. With LlamaC Loop on: per session; reaching it starts the next session."},
    {"ptc", "Several tool calls per reply", "Sends parallel_tool_calls. Many models do this already without it.",
     "Sends parallel_tool_calls, which tells the server that one reply may hold several tool calls. Whether it changes anything depends on the model, its chat template and the llama-server build: with Qwen4 on llama-server b13145, the model already made several calls per reply without it, and the test tasks showed no difference. Read-only calls of one reply run at the same time either way. Only sent when the server's chat template supports it (/props). Needs no extra server slots: llamac runs the tools, not the server."},
    {"shot", "Screenshot tool", "The model can ask to see the screen or a window. Asks every time.",
     "Adds the screenshot tool: the model can ask to see the screen or a window (needs a vision model). Every screenshot asks first, even with auto-approve, because the screen can show anything, including personal or confidential data."},
    {"workrules", "Working rules", "A short \"How to work\" section for file tasks in the system prompt.",
     "Adds a short \"How to work\" section to the root folder note while file tools are on: read before changing, check changes with the build or tests, keep a plan, keep going until done, finish with a report of what changed and what was verified. Only the lines for tools that are on. Turn it off if your own system prompt already says this."},
    {"agentsmd", "AGENTS.md", "Your own and the project's AGENTS.md in the system prompt.",
     "Adds AGENTS.md to the system prompt when it exists: %USERPROFILE%\\.agents\\AGENTS.md (your rules for every project) and AGENTS.md in the root folder (the project's rules: build and test commands, conventions). Read again before every request; costs its tokens in every request: click the context gauge to see how many."},
    {"mem", "Long-term memory", "Saved facts about you go into the system prompt.",
     "Saved facts about you are added to the system prompt - the ones that match the chat's first message first. With tools on, the model can save and search them (memory_save / memory_search)."},
    {"!mcp", "MCP servers", "Tools from local programs or HTTP servers (data\\mcp.json).",
     "Edit the MCP server list (data\\mcp.json): local programs (stdio) or HTTP servers whose tools the model can call. Reload restarts them and loads their tools again."},
    {"mcplazy", "Load large MCP servers on demand", "Their tool list is fetched only when the model needs it. Saves context.",
     "A server with large tool definitions (over about 8 KB, e.g. a browser server with 25 tools: about 5000 tokens) is not sent with every request. The model gets its server and tool names and fetches the definitions it needs with mcp_tools, then runs them with mcp_call. More servers go this way, largest first, while all MCP definitions together would take over about 10% of the context. Costs one extra step the first time a server is used in a chat. In mcp.json, \"onDemand\": true or false on a server overrides this. Off: every MCP tool is sent with every request, as before."},

    {"#", "LlamaC Loop", "Tasks far larger than the context, worked through in fresh sessions.", NULL, 0xE895},
    {"loop", "LlamaC Loop", "Near the limit the model writes handoff notes and the work goes on in a new chat.",
     "For tasks far larger than the context window. Near the limit the model writes handoff notes, then the work continues in a new chat (\"... - part 2\") that starts with an empty context. "
     "Carried over exactly, not summarized: your messages, the update_plan checklist, the files touched and the recent commands. "
     "When the model stops while its checklist has open items, it is told to continue (3 times in a row at most without a tool call). Stop ends the loop. Needs tools and a known context size."},
    {"looppct", "Handoff at %", "Percent of the context (30-90). The rest is room for the notes. Default 70.",
     "Start the handoff when the prompt reaches this % of the context (30-90). The rest is room for the handoff notes. Default 70."},
    {"loopmax", "Max sessions", "Then the loop stops and waits for you. Default 20.", "Most sessions (chats) one task may use; then the loop stops and waits for you. Default 20."},

    {"#", "Display", NULL, NULL, 0xE790},
    {"dark", "Dark theme", "Dark colours in every window.", "Dark colour theme."},
    {"thoughts", "Reasoning blocks", "Show thinking and tool results as collapsible blocks.",
     "Show the model's reasoning as a collapsible Thinking block above the answer, and tool results as collapsible blocks (click to open). Off hides both; the tool calls stay visible."},
    {"stats", "Generation stats", "Tokens, speed and context use in the status bar.", "Status bar shows prompt / generated tokens, speed and context use while generating."},
    {"charts", "Charts in replies", "The model may answer with bar, line and pie charts when numbers call for one.",
     "Tells the model (a short section in the system prompt) that it can add a bar, line or pie chart when its answer compares numbers, shows a trend or splits a whole. LlamaC draws the chart in the reply; Copy data and Save image are under it. Off: the section is not sent; charts the model writes anyway are still drawn."},
    {"fade", "Fade-in", "Streamed text fades in instead of appearing at once.", "Streamed text fades in instead of appearing at once."},
    {"smooth", "Smooth follow", "The view glides down while a reply streams.", "While a reply streams, the view glides down as lines are added instead of jumping a line at a time."},
    {"smartpaste", "Long paste as attachment", "More than 2000 characters become pasted-text.txt.",
     "Pasting more than 2000 characters into the input adds them as an attachment (pasted-text.txt) instead of filling the box."},
    {"logprobs", "Token confidence shading", "Shade the words the model was unsure about. Only in requests without tools.",
     "Shades words the model was unsure about; click one to see what else it considered and continue the answer from another choice. llama-server allows this only in requests without tools: set Tool set to None (e.g. in a profile)."},

    {"#", "Copilot", "A small floating panel from the tray, on a hotkey.", NULL, 0xE8A7},
    {"copilot", "Copilot mode", "LlamaC stays in the tray; the hotkey shows a floating panel.",
     "LlamaC lives in the tray. The hotkey (or a click on the tray icon) shows a small floating panel with the input box; it shows only the latest exchange and grows with the answer. Open app in the panel or the tray menu brings back this window. Closing this window keeps LlamaC in the tray; Exit is in the tray menu."},
    {"cphk", "Hotkey", "e.g. Ctrl+Shift+Space, Win+Alt+L or F9.",
     "Shows / hides the copilot panel from anywhere, e.g. Ctrl+Shift+Space, Win+Alt+L or F9. Modifiers: Ctrl, Alt, Shift, Win; keys: A-Z, 0-9, F1-F24, Space, Insert, Home, End, PageUp, PageDown, Pause. Avoid Ctrl+Alt combinations on keyboards with AltGr."},

    {"selhk", "Selected-text hotkey", "Actions on text selected in any program. Empty = off.",
     "With Copilot mode on: select text in any program and press this hotkey to get a menu (fix spelling and grammar, translate, summarize, explain, formal rewrite, draft a reply, a saved prompt, or your own question). The answer appears in the panel; Paste back puts it where the selection was. "
     "The text is copied with Ctrl+Insert and your clipboard is restored afterwards (Windows clipboard history, when on, still keeps a copy). Programs running as administrator cannot be copied from. The ready-made actions use no tools, saved prompt, memories, reminder or knowledge folder; after the answer (Translate: after the translation) the chat is an ordinary one again."},

    {"#", "Updates", "New versions from the LlamaC releases on GitHub.", NULL, 0xE777},
    {"updcheck", "Check for updates at start", "Asks GitHub in the background. Nothing is downloaded until you choose Update.",
     "At start LlamaC asks api.github.com for the latest release of merlinwarage/LlamaC (only a generic 'LlamaC/<version>' user agent is sent). "
     "When there is a newer one, an Update button appears at the top. Updating downloads the release zip, checks it against the SHA-256 that GitHub lists, "
     "replaces llamac.exe and README.md, and restarts LlamaC. Nothing else is changed: the data folder, chats and settings stay as they are."},
    {"!update", "Check for updates", NULL,
     "Ask GitHub now for the latest release and show what is new. Works also when the check at start is off, and offers a version you skipped."},
    {NULL, NULL, NULL, NULL, 0}};

/* what the page paints: cards (title, description), section headers, the frames around edit boxes. Content
   coordinates (scroll position 0); painting subtracts setScrollY. */
typedef struct
{
    RECT rc, tr, dr, lr;
    wchar_t *title, *desc;
    const wchar_t *lab; /* a label left of a control inside the card (lr), e.g. "Reminder" in the prompt editor */
    HWND tgl;         /* a click anywhere on the card flips its switch */
    const SItem *it;  /* what the search looks in */
    int sec, hid, dy; /* its section; hidden by the search; dy = move of the last re-layout */
    int off;          /* not sent with the chosen provider (cfg_key_used): greyed, controls disabled */
} SCard;
typedef struct
{
    int y, dh, hid;
    wchar_t *title, *desc;
    unsigned icon;
    const SItem *it;
} SSec;
typedef struct
{
    RECT rc;
    HWND ed;
    int card;
} SFrame;
typedef struct
{ /* every control on the page, with its card: the search hides and moves them with it */
    HWND h;
    int card, x, y; /* content coordinates */
} SCtl;
#define S_MAXCARD 96
#define S_MAXSEC 16
#define S_MAXFR 48
#define S_MAXCTL 160
static SCard sCard[S_MAXCARD];
static SSec sSec[S_MAXSEC];
static SFrame sFr[S_MAXFR];
static SCtl sCtl[S_MAXCTL];
static int nCard, nSec, nFr, nCtl;
static HWND hSetPage, hSetNav, hSetTip, hSetSearch;
static HFONT sfSec, sfNavT, sfIcon;
static COLORREF cCard, cCardLn;
static int setScrollY, setContentH, setPageH;
static wchar_t sQuery[128]; /* the search text, for "No settings match" */
static int sNavRow[S_MAXSEC], nNavRow; /* list row -> section (sections without a match are left out) */
#define SNAV_W 248   /* left list */
#define SPAGE_W 800  /* the scrolling page, scroll bar included */
#define SCARD_X 28   /* card margin left (right: 28 + the scroll bar) */
#define SBAR_H 64    /* OK / Cancel row under the page */
#define SNAV_Y0 116  /* the list window starts under the title and the search box (painted by the dialog) */
#define SNAV_TOP 4   /* first list row, in the list window */
#define SNAV_ROW 40
static const RECT SSRCH_RC = {12, 70, SNAV_W - 12, 106}; /* the search box frame, dialog coordinates */
static void tip_add(HWND tt, HWND ctl, const char *tip)
{
    if (!tt || !ctl || !tip)
        return;
    wchar_t *w = w_from(tip);
    TOOLINFOW ti;
    memset(&ti, 0, sizeof ti);
    ti.cbSize = TTTOOLINFOW_V2_SIZE; /* accepted by Common Controls v5 and v6; sizeof ti only by v6 */
    ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
    ti.hwnd = hSet;
    ti.uId = (UINT_PTR)ctl;
    ti.lpszText = w;
    SendMessageW(tt, TTM_ADDTOOLW, 0, (LPARAM)&ti);
    free(w); /* the tooltip keeps its own copy */
}
/* the tooltip of a card's free area: a rectangle of the page, moved by setpage_tips when the page scrolls */
static void tip_card(int i, const char *tip)
{
    TOOLINFOW ti;
    wchar_t *w;
    if (!hSetTip || !tip)
        return;
    w = w_from(tip);
    memset(&ti, 0, sizeof ti);
    ti.cbSize = TTTOOLINFOW_V2_SIZE;
    ti.uFlags = TTF_SUBCLASS;
    ti.hwnd = hSetPage;
    ti.uId = 1000 + (UINT_PTR)i;
    ti.rect = sCard[i].rc;
    ti.lpszText = w;
    SendMessageW(hSetTip, TTM_ADDTOOLW, 0, (LPARAM)&ti);
    free(w);
}
static void setpage_tips(void)
{
    TOOLINFOW ti;
    if (!hSetTip)
        return;
    for (int i = 0; i < nCard; i++)
    {
        memset(&ti, 0, sizeof ti);
        ti.cbSize = TTTOOLINFOW_V2_SIZE;
        ti.hwnd = hSetPage;
        ti.uId = 1000 + (UINT_PTR)i;
        ti.rect = sCard[i].rc;
        if (sCard[i].hid)
            SetRectEmpty(&ti.rect); /* left out by the search */
        OffsetRect(&ti.rect, 0, -setScrollY);
        SendMessageW(hSetTip, TTM_NEWTOOLRECTW, 0, (LPARAM)&ti);
    }
}
/* The key box follows the URL: what it holds is kept for the URL it belonged to, and the key saved for the new URL
   (or nothing) is shown. Runs when a URL is picked, when a URL box loses the focus (not per keystroke: half-typed
   URLs would get entries), when Server type changes, and on OK - so a key is never sent to a host it was not
   entered for. */
static void key_follow(const char *url)
{
    int fk = fidx("key");
    char *box, found[sizeof G.key];
    wchar_t *w;
    if (fk < 0 || !setCtl[fk] || !url || !strcmp(url, s_keyurl))
        return;
    box = get_text(setCtl[fk]);
    key_clean(box);
    if (s_keyurl[0])
        keymap_set(s_keys, sizeof s_keys, s_keyurl, box); /* an emptied box removes the key of that URL */
    free(box);
    keymap_get(s_keys, url, found, sizeof found);
    w = w_from(found);
    SetWindowTextW(setCtl[fk], w);
    free(w);
    SecureZeroMemory(found, sizeof found);
    snprintf(s_keyurl, sizeof s_keyurl, "%s", url);
}
/* the URL in the shown box */
static void key_follow_shown(void)
{
    int fi = fidx("url");
    char *t;
    if (fi < 0 || !setCtl[fi])
        return;
    t = get_text(setCtl[fi]);
    path_clean(t);
    key_follow(t);
    free(t);
}
/* 1 = the control's card is left out by the search */
static int sctl_hidden(HWND h)
{
    for (int i = 0; i < nCtl; i++)
        if (sCtl[i].h == h)
            return sCtl[i].card >= 0 && sCtl[i].card < nCard && sCard[sCtl[i].card].hid;
    return 0;
}
/* Grey out the cards whose setting the chosen provider does not get (llama.cpp-only sampling, template kwargs,
   KV slots ...) and disable their controls. Values stay as they are and are saved: they apply again with llama.cpp. */
static void prov_dim(int prov)
{
    for (int i = 0; i < nCard; i++)
    {
        const char *k = sCard[i].it ? sCard[i].it->key : NULL;
        sCard[i].off = k && k[0] != '#' && k[0] != '!' && !cfg_key_used(k, prov);
    }
    for (int i = 0; i < nCtl; i++)
        if (sCtl[i].card >= 0 && sCtl[i].card < nCard)
            EnableWindow(sCtl[i].h, !sCard[sCtl[i].card].off);
    if (hSetPage)
        InvalidateRect(hSetPage, NULL, FALSE);
}
/* the plain URL box's text into the slot of the provider shown (llama.cpp, Ollama or Strata) */
static void url_keep(void)
{
    char *t;
    if (!hUrlEdit || s_prov == PROV_OPENAI)
        return;
    t = get_text(hUrlEdit);
    path_clean(t);
    snprintf(s_url_of(s_prov), sizeof s_url_ll, "%s", t);
    free(t);
}
/* Provider changed in the dialog: show the URL box of that provider (each provider keeps its own URL; llama.cpp,
   Ollama and Strata share the plain box, their texts are swapped) and its key */
static void url_show(int prov)
{
    int fi = fidx("url");
    HWND from, to;
    if (fi < 0 || !hUrlEdit || !hUrlCombo || prov == s_prov)
        return;
    url_keep();
    if (prov != PROV_OPENAI)
    {
        wchar_t *w = w_from(s_url_of(prov));
        SetWindowTextW(hUrlEdit, w);
        free(w);
    }
    s_prov = prov;
    from = prov == PROV_OPENAI ? hUrlEdit : hUrlCombo;
    to = prov == PROV_OPENAI ? hUrlCombo : hUrlEdit;
    if (setCtl[fi] != to)
    {
        ShowWindow(from, SW_HIDE);
        ShowWindow(to, sctl_hidden(to) ? SW_HIDE : SW_SHOW); /* a search may have hidden the Server URL card */
        setCtl[fi] = to;
    }
    InvalidateRect(hSetPage, NULL, FALSE); /* the painted frame belongs to the edit box only */
    key_follow_shown();
    {   /* a model name of another provider does not exist on this one: start empty */
        int fm = fidx("model");
        if (fm >= 0 && setCtl[fm])
            SetWindowTextW(setCtl[fm], L"");
    }
}

/* ---------- toggle switch (class LCToggle) ----------
   Stands in for a check box: answers BM_GETCHECK / BM_SETCHECK, so the OK code reads it like one. Click or Space
   flips it, the knob slides (140 ms). The track is drawn 4x larger and shrunk with HALFTONE: smooth edges in GDI. */
#define TGW 92
#define TGH 28
#define TG_FLIP (WM_USER + 40)
typedef struct
{
    int on;
    double pos, from, t0; /* knob 0 (off) .. 1 (on) */
} Tgl;
static void tgl_paint(HWND h, HDC dc0)
{
    Tgl *t = (Tgl *)GetWindowLongPtrW(h, GWLP_USERDATA);
    RECT cr;
    const int S = 4, tw = 40, th = 20;
    int w, hh, tx, ty, pct;
    HDC m, s;
    HBITMAP bm, sb;
    HGDIOBJ om, os;
    HBRUSH br;
    GetClientRect(h, &cr);
    w = cr.right, hh = cr.bottom;
    tx = w - tw - 4, ty = (hh - th) / 2;
    pct = (int)(t->pos * 100 + 0.5);
    m = CreateCompatibleDC(dc0);
    bm = CreateCompatibleBitmap(dc0, w, hh);
    om = SelectObject(m, bm);
    br = CreateSolidBrush(cCard);
    FillRect(m, &cr, br);
    DeleteObject(br);
    { /* the track and the knob, 4x */
        RECT sr = {0, 0, tw * S, th * S};
        COLORREF acc = IsWindowEnabled(h) ? cAccent : blend(cCard, cDim, 60); /* disabled: no accent colour */
        COLORREF fill = blend(cCard, acc, pct), line = blend(cDim, acc, pct), knob = blend(cDim, IsWindowEnabled(h) ? RGB(255, 255, 255) : cCard, pct);
        HPEN pen = CreatePen(PS_INSIDEFRAME, S + S / 2, line);
        HBRUSH bf = CreateSolidBrush(fill), bk = CreateSolidBrush(knob), bc = CreateSolidBrush(cCard);
        int kr = (int)((6 + t->pos) * S), kx = (int)((10 + t->pos * (tw - 20)) * S), ky = th * S / 2;
        s = CreateCompatibleDC(dc0);
        sb = CreateCompatibleBitmap(dc0, tw * S, th * S);
        os = SelectObject(s, sb);
        FillRect(s, &sr, bc);
        SelectObject(s, pen);
        SelectObject(s, bf);
        RoundRect(s, 0, 0, tw * S, th * S, th * S, th * S);
        SelectObject(s, GetStockObject(NULL_PEN));
        SelectObject(s, bk);
        Ellipse(s, kx - kr, ky - kr, kx + kr + 1, ky + kr + 1);
        SetStretchBltMode(m, HALFTONE);
        SetBrushOrgEx(m, 0, 0, NULL);
        StretchBlt(m, tx, ty, tw, th, s, 0, 0, tw * S, th * S, SRCCOPY);
        SelectObject(s, os);
        DeleteObject(sb);
        DeleteDC(s);
        DeleteObject(pen);
        DeleteObject(bf);
        DeleteObject(bk);
        DeleteObject(bc);
    }
    {
        RECT r = {0, 0, tx - 10, hh};
        SetBkMode(m, TRANSPARENT);
        SetTextColor(m, IsWindowEnabled(h) ? cFg : cDim);
        SelectObject(m, hFont);
        DrawTextW(m, t->on ? L"On" : L"Off", -1, &r, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    if (GetFocus() == h && !(SendMessageW(h, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS))
    {
        HPEN p = CreatePen(PS_SOLID, 1, cFg);
        HGDIOBJ ob = SelectObject(m, GetStockObject(NULL_BRUSH)), op = SelectObject(m, p);
        RoundRect(m, tx - 3, ty - 3, tx + tw + 3, ty + th + 3, th + 6, th + 6);
        SelectObject(m, ob);
        SelectObject(m, op);
        DeleteObject(p);
    }
    BitBlt(dc0, 0, 0, w, hh, m, 0, 0, SRCCOPY);
    SelectObject(m, om);
    DeleteObject(bm);
    DeleteDC(m);
}
static LRESULT CALLBACK TglProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    Tgl *t = (Tgl *)GetWindowLongPtrW(h, GWLP_USERDATA);
    switch (m)
    {
    case WM_NCCREATE:
        t = (Tgl *)calloc(1, sizeof *t);
        if (!t)
            return FALSE;
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)t);
        break;
    case WM_NCDESTROY:
        free(t);
        SetWindowLongPtrW(h, GWLP_USERDATA, 0);
        break;
    case WM_ENABLE:
        InvalidateRect(h, NULL, FALSE);
        return 0;
    case BM_GETCHECK:
        return t && t->on ? BST_CHECKED : BST_UNCHECKED;
    case BM_SETCHECK:
        t->on = w == BST_CHECKED;
        t->pos = t->on;
        InvalidateRect(h, NULL, FALSE);
        return 0;
    case TG_FLIP:
        t->on = !t->on;
        t->from = t->pos;
        t->t0 = qpc_ms();
        SetTimer(h, 1, 10, NULL);
        SendMessageW(GetParent(h), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(h), BN_CLICKED), (LPARAM)h);
        return 0;
    case WM_TIMER:
    {
        double k = (qpc_ms() - t->t0) / 140.0;
        if (k >= 1)
        {
            k = 1;
            KillTimer(h, 1);
        }
        k = 1 - (1 - k) * (1 - k) * (1 - k); /* ease out */
        t->pos = t->from + (t->on - t->from) * k;
        InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    case WM_LBUTTONDOWN:
        SetFocus(h);
        SendMessageW(h, TG_FLIP, 0, 0);
        return 0;
    case WM_KEYDOWN:
        if (w == VK_SPACE)
        {
            SendMessageW(h, TG_FLIP, 0, 0);
            return 0;
        }
        break;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        InvalidateRect(h, NULL, FALSE);
        break;
    case WM_UPDATEUISTATE:
    {
        LRESULT r = DefWindowProcW(h, m, w, l);
        InvalidateRect(h, NULL, FALSE);
        return r;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        tgl_paint(h, dc);
        EndPaint(h, &ps);
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}

/* ---------- the scrolling page ----------
   The cards sit on a child window (class LCSetPage) right of the list; the OK / Cancel row stays below it. The page
   passes the messages of its controls on to the dialog (SetProc), so they work as before. Scrolling glides: the
   wheel moves a target that the view eases towards (200 ms, ease out); a click in the list glides to its section
   (ease in-out, longer for longer ways). The scroll bar thumb moves the view at once. */
static double sScrFrom, sScrTo, sScrT0, sScrDur;
static int sScrAnim, sScrInOut;
static int sNavAct, sNavHot = -1, sNavLock = -1; /* lock: the section clicked stays highlighted until the user scrolls */
static double sNavPill, sNavPillT;
static int setpage_max(void)
{
    int m = setContentH - setPageH;
    return m < 0 ? 0 : m;
}
/* the list rows: the sections that have cards left after the search */
static void nav_rows(void)
{
    nNavRow = 0;
    for (int i = 0; i < nSec; i++)
        if (!sSec[i].hid)
            sNavRow[nNavRow++] = i;
}
static int nav_row(int sec)
{
    for (int r = 0; r < nNavRow; r++)
        if (sNavRow[r] == sec)
            return r;
    return -1;
}
/* the section under list y, -1 = none */
static int nav_hit(int y)
{
    int r;
    if (y < SNAV_TOP)
        return -1;
    r = (y - SNAV_TOP) / SNAV_ROW;
    return r < nNavRow ? sNavRow[r] : -1;
}
static void nav_sync(void)
{
    int a = -1, max = setpage_max();
    if (sNavLock >= 0 && !sSec[sNavLock].hid)
        a = sNavLock;
    else if (max > 0 && setScrollY >= max - 2 && nNavRow)
        a = sNavRow[nNavRow - 1]; /* at the end: the last section, even when its header cannot reach the top */
    else
        for (int r = 0; r < nNavRow; r++)
            if (a < 0 || sSec[sNavRow[r]].y <= setScrollY + 96)
                a = sNavRow[r];
    if (a != sNavAct && hSetNav)
    {
        sNavAct = a;
        sNavPillT = qpc_ms();
        SetTimer(hSetNav, 1, 10, NULL); /* the accent pill slides to the new row */
        InvalidateRect(hSetNav, NULL, FALSE);
    }
}
static void setpage_apply(int y)
{
    SCROLLINFO si;
    int max = setpage_max();
    if (y > max)
        y = max;
    if (y < 0)
        y = 0;
    if (y == setScrollY || !hSetPage)
        return;
    ScrollWindowEx(hSetPage, 0, setScrollY - y, NULL, NULL, NULL, NULL, SW_SCROLLCHILDREN | SW_INVALIDATE);
    setScrollY = y;
    memset(&si, 0, sizeof si);
    si.cbSize = sizeof si;
    si.fMask = SIF_POS;
    si.nPos = y;
    SetScrollInfo(hSetPage, SB_VERT, &si, TRUE);
    UpdateWindow(hSetPage);
    setpage_tips();
    nav_sync();
}
/* glide to y; dur 0 = jump */
static void setpage_glide(double y, double dur, int inout)
{
    int max = setpage_max();
    if (y > max)
        y = max;
    if (y < 0)
        y = 0;
    if (!hSetPage)
        return;
    if (dur <= 0)
    {
        if (sScrAnim)
            KillTimer(hSetPage, 1);
        sScrAnim = 0;
        setpage_apply((int)y);
        return;
    }
    sScrFrom = setScrollY;
    sScrTo = y;
    sScrT0 = qpc_ms();
    sScrDur = dur;
    sScrInOut = inout;
    if (!sScrAnim)
    {
        sScrAnim = 1;
        SetTimer(hSetPage, 1, 10, NULL);
    }
}
static void setpage_tick(void)
{
    double k = (qpc_ms() - sScrT0) / sScrDur, e;
    if (k >= 1)
        k = 1;
    e = sScrInOut ? (k < 0.5 ? 4 * k * k * k : 1 - pow(-2 * k + 2, 3) / 2) : 1 - pow(1 - k, 3);
    setpage_apply((int)floor(sScrFrom + (sScrTo - sScrFrom) * e + 0.5));
    if (k >= 1)
    {
        sScrAnim = 0;
        KillTimer(hSetPage, 1);
    }
}
/* the user scrolls: the highlight follows the view again */
static void setpage_user(double y, double dur)
{
    sNavLock = -1;
    setpage_glide(y, dur, 0);
    if (dur <= 0)
        nav_sync();
}
/* a control that got the focus (Tab) is scrolled into view */
static void setpage_show(HWND f)
{
    RECT rc;
    if (!f || !hSetPage || setContentH <= setPageH || !IsChild(hSetPage, f))
        return;
    while (GetParent(f) && GetParent(f) != hSetPage)
        f = GetParent(f); /* the edit inside a combo box: the combo */
    GetWindowRect(f, &rc);
    MapWindowPoints(NULL, hSetPage, (POINT *)&rc, 2);
    if (rc.top < 24)
        setpage_user(setScrollY + rc.top - 24, 180);
    else if (rc.bottom > setPageH - 24)
        setpage_user(setScrollY + rc.bottom - setPageH + 24, 180);
}
static void setpage_wheel(WPARAM w)
{ /* about 100 px per notch; touchpads send smaller steps, each moves the target a little */
    double base = sScrAnim ? sScrTo : setScrollY;
    setpage_user(base - GET_WHEEL_DELTA_WPARAM(w) * 100.0 / WHEEL_DELTA, 200);
}
static void nav_go(int i)
{
    double y, d;
    if (i < 0 || i >= nSec || sSec[i].hid)
        return;
    y = sSec[i].y - 20;
    d = fabs(y - setScrollY);
    sNavLock = i;
    nav_sync();
    setpage_glide(y, 260 + (d / 8 < 260 ? d / 8 : 260), 1);
}
static void setpage_paint(HDC dc, const RECT *clip)
{
    RECT cr;
    int sy = setScrollY;
    GetClientRect(hSetPage, &cr);
    FillRect(dc, clip, hbrPanel);
    SetBkMode(dc, TRANSPARENT);
    if (sQuery[0] && !nNavRow)
    { /* the search found nothing */
        RECT r = {SCARD_X + 2, 28, cr.right - 28, 120};
        wchar_t t[200];
        _snwprintf(t, 200, L"No settings match “%ls”.", sQuery);
        t[199] = 0;
        SelectObject(dc, sfSec);
        SetTextColor(dc, cFg);
        DrawTextW(dc, t, -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        r.top += 40;
        SelectObject(dc, hFontS);
        SetTextColor(dc, cDim);
        DrawTextW(dc, L"The search looks in the names, descriptions and tooltips of the settings. Esc clears it.", -1, &r, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
    }
    for (int i = 0; i < nSec; i++)
    {
        RECT r = {SCARD_X + 2, sSec[i].y - sy, cr.right - 28, sSec[i].y - sy + 30};
        if (sSec[i].hid || r.top > clip->bottom || r.bottom + 4 + sSec[i].dh < clip->top)
            continue;
        SelectObject(dc, sfSec);
        SetTextColor(dc, cFg);
        DrawTextW(dc, sSec[i].title, -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
        if (sSec[i].desc)
        {
            RECT d = {r.left, r.bottom + 2, r.right, r.bottom + 2 + sSec[i].dh};
            SelectObject(dc, hFontS);
            SetTextColor(dc, cDim);
            DrawTextW(dc, sSec[i].desc, -1, &d, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
        }
    }
    for (int i = 0; i < nCard; i++)
    {
        SCard *c = &sCard[i];
        RECT r = c->rc, t = c->tr, d = c->dr;
        OffsetRect(&r, 0, -sy);
        if (c->hid || r.top > clip->bottom || r.bottom < clip->top)
            continue;
        OffsetRect(&t, 0, -sy);
        OffsetRect(&d, 0, -sy);
        rrect(dc, &r, 10, cCard, cCardLn);
        SelectObject(dc, hFont);
        SetTextColor(dc, c->off ? cDim : cFg);
        DrawTextW(dc, c->title, -1, &t, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        if (c->lab)
        {
            RECT lr = c->lr;
            OffsetRect(&lr, 0, -sy);
            DrawTextW(dc, c->lab, -1, &lr, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        }
        if (c->desc || c->off)
        {
            SelectObject(dc, hFontS);
            SetTextColor(dc, cDim);
            DrawTextW(dc, c->off ? (s_prov == PROV_OLLAMA ? L"Not used with Ollama: llama.cpp only." : s_prov == PROV_STRATA ? L"Not used with Strata: llama.cpp only." : L"Not used with an API: llama.cpp only.") : c->desc,
                      -1, &d, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
        }
    }
    for (int i = 0; i < nFr; i++)
    { /* edit boxes: a rounded field, the focused one with an accent line at the bottom */
        RECT r = sFr[i].rc;
        OffsetRect(&r, 0, -sy);
        if (r.top > clip->bottom || r.bottom < clip->top || !IsWindowVisible(sFr[i].ed))
            continue;
        rrect(dc, &r, 8, cSurf, cBorder);
        if (GetFocus() == sFr[i].ed)
        {
            RECT b = {r.left + 4, r.bottom - 2, r.right - 4, r.bottom};
            HBRUSH ab = CreateSolidBrush(cAccent);
            FillRect(dc, &b, ab);
            DeleteObject(ab);
        }
    }
}
static LRESULT CALLBACK SetPageProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m)
    {
    case WM_ERASEBKGND:
        if (WindowFromDC((HDC)w) != h)
        { /* a themed child (combo box) asks for the background behind it */
            RECT r;
            GetClipBox((HDC)w, &r);
            setpage_paint((HDC)w, &r);
        }
        return 1;
    case WM_PRINTCLIENT:
    {
        RECT r;
        GetClientRect(h, &r);
        setpage_paint((HDC)w, &r);
        return 0;
    }
    case WM_PAINT:
    { /* double-buffered: only the update rectangle, drawn off screen and copied */
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps), md;
        RECT u = ps.rcPaint;
        int pw = u.right - u.left, ph = u.bottom - u.top;
        if (pw > 0 && ph > 0)
        {
            HBITMAP bm = CreateCompatibleBitmap(dc, pw, ph);
            HGDIOBJ ob;
            md = CreateCompatibleDC(dc);
            ob = SelectObject(md, bm);
            SetViewportOrgEx(md, -u.left, -u.top, NULL);
            setpage_paint(md, &u);
            SetViewportOrgEx(md, 0, 0, NULL);
            BitBlt(dc, u.left, u.top, pw, ph, md, 0, 0, SRCCOPY);
            SelectObject(md, ob);
            DeleteObject(bm);
            DeleteDC(md);
        }
        EndPaint(h, &ps);
        return 0;
    }
    case WM_TIMER:
        if (w == 1)
            setpage_tick();
        return 0;
    case WM_LBUTTONDOWN:
    { /* a click on a card with a switch flips it, as in Windows Settings */
        POINT p = {GET_X_LPARAM(l), GET_Y_LPARAM(l) + setScrollY};
        for (int i = 0; i < nCard; i++)
            if (sCard[i].tgl && !sCard[i].hid && IsWindowEnabled(sCard[i].tgl) && PtInRect(&sCard[i].rc, p))
            {
                SetFocus(sCard[i].tgl);
                SendMessageW(sCard[i].tgl, TG_FLIP, 0, 0);
                break;
            }
        return 0;
    }
    case WM_COMMAND:
        if (HIWORD(w) == EN_SETFOCUS || HIWORD(w) == EN_KILLFOCUS)
            for (int i = 0; i < nFr; i++)
                if (sFr[i].ed == (HWND)l)
                {
                    RECT r = sFr[i].rc;
                    OffsetRect(&r, 0, -setScrollY);
                    InvalidateRect(h, &r, FALSE);
                }
        return SendMessageW(GetParent(h), m, w, l);
    case WM_NOTIFY:
    case WM_DRAWITEM:
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
        return SendMessageW(GetParent(h), m, w, l);
    case WM_MOUSEWHEEL:
        setpage_wheel(w);
        return 0;
    case WM_VSCROLL:
    {
        SCROLLINFO si;
        double y = sScrAnim ? sScrTo : setScrollY;
        memset(&si, 0, sizeof si);
        si.cbSize = sizeof si;
        si.fMask = SIF_TRACKPOS;
        GetScrollInfo(h, SB_VERT, &si);
        switch (LOWORD(w))
        {
        case SB_LINEUP:
            setpage_user(y - 60, 150);
            break;
        case SB_LINEDOWN:
            setpage_user(y + 60, 150);
            break;
        case SB_PAGEUP:
            setpage_user(y - (setPageH - 60), 240);
            break;
        case SB_PAGEDOWN:
            setpage_user(y + (setPageH - 60), 240);
            break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION:
            setpage_user(si.nTrackPos, 0);
            break;
        case SB_TOP:
            setpage_user(0, 300);
            break;
        case SB_BOTTOM:
            setpage_user(setContentH, 300);
            break;
        }
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}
/* a closed combo box does not take the wheel: the page scrolls (else scrolling over it changed its value) */
static LRESULT CALLBACK SetComboSub(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR ref)
{
    (void)id;
    (void)ref;
    if (m == WM_MOUSEWHEEL && !SendMessageW(h, CB_GETDROPPEDSTATE, 0, 0))
    {
        setpage_wheel(w);
        return 0;
    }
    return DefSubclassProc(h, m, w, l);
}

/* ---------- the section list (class LCSetNav) ---------- */
static void nav_paint(HWND h, HDC dc)
{
    RECT cr;
    COLORREF sel = G.dark ? adj(cPanel, 14) : adj(cPanel, -10), hov = G.dark ? adj(cPanel, 7) : adj(cPanel, -5);
    int focus = GetFocus() == h && !(SendMessageW(h, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS);
    GetClientRect(h, &cr);
    FillRect(dc, &cr, hbrPanel);
    SetBkMode(dc, TRANSPARENT); /* the "Settings" title and the search box are above this window (SetProc) */
    for (int row = 0; row < nNavRow; row++)
    {
        int i = sNavRow[row];
        RECT r = {12, SNAV_TOP + row * SNAV_ROW + 2, cr.right - 12, SNAV_TOP + (row + 1) * SNAV_ROW - 2}, ic, tx;
        wchar_t g[2] = {(wchar_t)sSec[i].icon, 0};
        if (i == sNavAct)
            rrect(dc, &r, 8, sel, sel);
        else if (i == sNavHot)
            rrect(dc, &r, 8, hov, hov);
        if (focus && i == sNavAct)
        {
            HPEN p = CreatePen(PS_SOLID, 1, cFg);
            HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH)), op = SelectObject(dc, p);
            RoundRect(dc, r.left, r.top, r.right, r.bottom, 8, 8);
            SelectObject(dc, ob);
            SelectObject(dc, op);
            DeleteObject(p);
        }
        SetRect(&ic, r.left + 14, r.top, r.left + 36, r.bottom);
        SetRect(&tx, r.left + 46, r.top, r.right - 6, r.bottom);
        SetTextColor(dc, cFg);
        if (sSec[i].icon && sfIcon)
        {
            SelectObject(dc, sfIcon);
            DrawTextW(dc, g, 1, &ic, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
        SelectObject(dc, i == sNavAct ? hFontB : hFont);
        DrawTextW(dc, sSec[i].title, -1, &tx, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    }
    if (nav_row(sNavAct) >= 0)
    { /* the accent pill at the left edge of the highlighted row */
        RECT p = {12, (int)sNavPill - 8, 15, (int)sNavPill + 8};
        rrect(dc, &p, 3, cAccent, cAccent);
    }
}
static LRESULT CALLBACK SetNavProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m)
    {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps), md;
        RECT cr;
        HBITMAP bm;
        HGDIOBJ ob;
        GetClientRect(h, &cr);
        md = CreateCompatibleDC(dc);
        bm = CreateCompatibleBitmap(dc, cr.right, cr.bottom);
        ob = SelectObject(md, bm);
        nav_paint(h, md);
        BitBlt(dc, 0, 0, cr.right, cr.bottom, md, 0, 0, SRCCOPY);
        SelectObject(md, ob);
        DeleteObject(bm);
        DeleteDC(md);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_TIMER:
    { /* the pill eases to the highlighted row (time constant 40 ms) */
        int row = nav_row(sNavAct);
        double now = qpc_ms(), dt = now - sNavPillT, target = SNAV_TOP + row * SNAV_ROW + SNAV_ROW / 2.0;
        sNavPillT = now;
        if (row < 0)
        { /* nothing highlighted (the search found nothing) */
            KillTimer(h, 1);
            InvalidateRect(h, NULL, FALSE);
            return 0;
        }
        sNavPill += (target - sNavPill) * (1 - exp(-dt / 40.0));
        if (fabs(target - sNavPill) < 0.5)
        {
            sNavPill = target;
            KillTimer(h, 1);
        }
        InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    case WM_MOUSEMOVE:
    {
        int i = nav_hit(GET_Y_LPARAM(l));
        if (i != sNavHot)
        {
            TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, h, 0};
            TrackMouseEvent(&t);
            sNavHot = i;
            InvalidateRect(h, NULL, FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        sNavHot = -1;
        InvalidateRect(h, NULL, FALSE);
        return 0;
    case WM_SETCURSOR:
    {
        POINT p;
        GetCursorPos(&p);
        ScreenToClient(h, &p);
        SetCursor(LoadCursorW(NULL, nav_hit(p.y) >= 0 ? IDC_HAND : IDC_ARROW));
        return TRUE;
    }
    case WM_LBUTTONDOWN:
        nav_go(nav_hit(GET_Y_LPARAM(l)));
        return 0;
    case WM_MOUSEWHEEL:
        setpage_wheel(w);
        return 0;
    case WM_GETDLGCODE:
        return DLGC_WANTARROWS;
    case WM_KEYDOWN:
        if ((w == VK_UP || w == VK_DOWN || w == VK_HOME || w == VK_END) && nNavRow)
        {
            int r = w == VK_HOME ? 0 : w == VK_END ? nNavRow - 1 : nav_row(sNavAct) + (w == VK_UP ? -1 : 1);
            nav_go(sNavRow[r < 0 ? 0 : r >= nNavRow ? nNavRow - 1 : r]);
            return 0;
        }
        break;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        InvalidateRect(h, NULL, FALSE);
        break;
    case WM_UPDATEUISTATE:
    {
        LRESULT r = DefWindowProcW(h, m, w, l);
        InvalidateRect(h, NULL, FALSE);
        return r;
    }
    }
    return DefWindowProcW(h, m, w, l);
}
/* buttons on the cards: quiet, rounded, the card colour around them */
static void sbtn_draw(DRAWITEMSTRUCT *d)
{
    HDC dc = d->hDC;
    RECT r = d->rcItem;
    int pressed = (d->itemState & ODS_SELECTED) != 0, hot = d->hwndItem == hHot;
    int focus = (d->itemState & ODS_FOCUS) && !(d->itemState & ODS_NOFOCUSRECT);
    COLORREF bg = cSurf;
    HBRUSH pb = CreateSolidBrush(cCard);
    wchar_t t[64];
    if (hot)
        bg = adj(cSurf, G.dark ? 10 : -6);
    if (pressed)
        bg = adj(cSurf, G.dark ? 18 : -12);
    FillRect(dc, &r, pb);
    DeleteObject(pb);
    rrect(dc, &r, 8, bg, focus ? cFg : cBorder);
    GetWindowTextW(d->hwndItem, t, 64);
    SelectObject(dc, hFont);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, cFg);
    DrawTextW(dc, t, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}

/* ---------- search ----------
   A card stays when every word typed occurs in its name, description, tooltip or key, or in its section's name and
   subtitle (so "sampling" keeps the whole section). The page is laid out again with the cards left, in the same
   order and spacing as when it was built; the list shows only the sections that still have cards. */
static int scard_match(int ci, const char *q)
{
    const SItem *it = sCard[ci].it, *si = sSec[sCard[ci].sec].it;
    const char *parts[8];
    int fi = it && it->key[0] != '!' ? fidx(it->key) : -1, r;
    SB h = {0};
    parts[0] = si ? si->label : NULL, parts[1] = si ? si->desc : NULL;
    parts[2] = it ? it->label : NULL, parts[3] = it ? it->desc : NULL, parts[4] = it ? it->tip : NULL;
    parts[5] = it && it->key[0] != '!' ? it->key : NULL, parts[6] = fi >= 0 ? FIELDS[fi].label : NULL;
    parts[7] = it && !strcmp(it->key, "!update") ? "version update github release" : NULL;
    for (int i = 0; i < 8; i++)
        if (parts[i])
        {
            sb_puts(&h, parts[i]);
            sb_putc(&h, '\n');
        }
    r = tx_has_words(sbs(&h), q);
    free(h.p);
    return r;
}
static void setpage_filter(void)
{
    char *q = get_text(hSetSearch);
    int y = 28, first = 1;
    SCROLLINFO si;
    GetWindowTextW(hSetSearch, sQuery, 128);
    for (int i = 0; i < nCard; i++)
        sCard[i].hid = !scard_match(i, q);
    free(q);
    /* positions: as in show_settings, without the cards left out */
    for (int s = 0; s < nSec; s++)
    {
        int any = 0;
        for (int i = 0; i < nCard; i++)
            if (sCard[i].sec == s && !sCard[i].hid)
                any = 1;
        sSec[s].hid = !any;
        if (!any)
            continue;
        if (!first)
            y += 30;
        first = 0;
        sSec[s].y = y;
        y += 32 + (sSec[s].desc ? sSec[s].dh + 4 : 0) + 8;
        for (int i = 0; i < nCard; i++)
        {
            SCard *c = &sCard[i];
            if (c->sec != s || c->hid)
                continue;
            c->dy = y - c->rc.top;
            OffsetRect(&c->rc, 0, c->dy);
            OffsetRect(&c->tr, 0, c->dy);
            OffsetRect(&c->dr, 0, c->dy);
            OffsetRect(&c->lr, 0, c->dy);
            y += c->rc.bottom - c->rc.top + 6;
        }
    }
    for (int i = 0; i < nCard; i++)
        if (sCard[i].hid)
            sCard[i].dy = 0;
    setContentH = y + 28;
    if (sScrAnim)
        KillTimer(hSetPage, 1);
    sScrAnim = 0;
    setScrollY = 0; /* the controls are placed for the top of the page */
    SendMessageW(hSetPage, WM_SETREDRAW, FALSE, 0);
    for (int i = 0; i < nFr; i++)
        if (sFr[i].card >= 0)
            OffsetRect(&sFr[i].rc, 0, sCard[sFr[i].card].dy);
    for (int i = 0; i < nCtl; i++)
    {
        SCtl *k = &sCtl[i];
        int hid = k->card >= 0 && sCard[k->card].hid, fu = fidx("url");
        if (k->card >= 0)
            k->y += sCard[k->card].dy;
        if ((k->h == hUrlEdit || k->h == hUrlCombo) && fu >= 0 && k->h != setCtl[fu])
            hid = 1; /* the URL box of the other server type stays hidden */
        SetWindowPos(k->h, NULL, k->x, k->y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | (hid ? SWP_HIDEWINDOW : SWP_SHOWWINDOW));
    }
    memset(&si, 0, sizeof si);
    si.cbSize = sizeof si;
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS | SIF_DISABLENOSCROLL;
    si.nMax = setContentH - 1;
    si.nPage = (UINT)setPageH;
    SetScrollInfo(hSetPage, SB_VERT, &si, TRUE);
    SendMessageW(hSetPage, WM_SETREDRAW, TRUE, 0);
    RedrawWindow(hSetPage, NULL, NULL, RDW_ERASE | RDW_FRAME | RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    setpage_tips();
    nav_rows();
    sNavLock = -1;
    nav_sync();
    InvalidateRect(hSetNav, NULL, FALSE);
}
/* Enter in the search box: to the first control left on the page */
static void setpage_first(void)
{
    for (int i = 0; i < nCtl; i++)
        if (IsWindowVisible(sCtl[i].h) && IsWindowEnabled(sCtl[i].h) && (GetWindowLongW(sCtl[i].h, GWL_STYLE) & WS_TABSTOP))
        {
            SetFocus(sCtl[i].h);
            return;
        }
}
static void setsearch_paint(HDC dc)
{
    RECT t = {24, 22, SNAV_W - 12, 64}, fr = SSRCH_RC;
    SetBkMode(dc, TRANSPARENT);
    SelectObject(dc, sfNavT);
    SetTextColor(dc, cFg);
    DrawTextW(dc, L"Settings", -1, &t, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
    rrect(dc, &fr, 8, cSurf, cBorder);
    if (GetFocus() == hSetSearch)
    {
        RECT b = {fr.left + 4, fr.bottom - 2, fr.right - 4, fr.bottom};
        HBRUSH ab = CreateSolidBrush(cAccent);
        FillRect(dc, &b, ab);
        DeleteObject(ab);
    }
    if (sfIcon)
    {
        RECT ic = {fr.left + 8, fr.top, fr.left + 32, fr.bottom};
        SelectObject(dc, sfIcon);
        SetTextColor(dc, cDim);
        DrawTextW(dc, L"\xE721", 1, &ic, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX); /* magnifier */
    }
}

static void cp_apply(void);              /* copilot.h */
static void upd_check_start(int manual); /* update.h */
static const char *upd_cur(void);        /* update.h: this version, "4.3.0" */
static LRESULT CALLBACK SetProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m)
    {
    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        setsearch_paint(dc);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_MOUSEWHEEL: /* over the button row: the page scrolls */
        setpage_wheel(w);
        return 0;
    case WM_ERASEBKGND:
    {
        RECT r, ln;
        GetClientRect(h, &r);
        FillRect((HDC)w, &r, hbrPanel);
        SetRect(&ln, SNAV_W, setPageH, r.right, setPageH + 1); /* above the OK / Cancel row */
        {
            HBRUSH b = CreateSolidBrush(cCardLn);
            FillRect((HDC)w, &ln, b);
            DeleteObject(b);
        }
        return 1;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
        if (m == WM_CTLCOLORSTATIC && GetParent((HWND)l) == hSetPage)
        { /* a disabled edit box (setting not sent with this provider) inside its painted field */
            wchar_t cls[8];
            if (GetClassNameW((HWND)l, cls, 8) && !lstrcmpiW(cls, L"Edit"))
            {
                SetTextColor((HDC)w, cDim);
                SetBkColor((HDC)w, cSurf);
                return (LRESULT)hbrSurf;
            }
        }
        SetTextColor((HDC)w, cFg);
        SetBkColor((HDC)w, cPanel);
        return (LRESULT)hbrPanel;
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
        SetTextColor((HDC)w, cFg);
        SetBkColor((HDC)w, cSurf);
        return (LRESULT)hbrSurf;
    case WM_DRAWITEM:
    {
        DRAWITEMSTRUCT *d = (DRAWITEMSTRUCT *)l;
        if (GetParent(d->hwndItem) == hSetPage)
            sbtn_draw(d);
        else
            draw_btn(d);
        return TRUE;
    }
    case WM_COMMAND:
        if (LOWORD(w) == IDC_SETSEARCH)
        {
            if (HIWORD(w) == EN_CHANGE)
                setpage_filter();
            else if (HIWORD(w) == EN_SETFOCUS || HIWORD(w) == EN_KILLFOCUS)
                InvalidateRect(h, &SSRCH_RC, FALSE); /* the accent line under the focused box */
        }
        else if (LOWORD(w) == IDC_UPDCHECK)
            upd_check_start(1);
        else if (LOWORD(w) == IDC_PROVIDER)
        {
            if (HIWORD(w) == CBN_SELCHANGE)
            {
                int p = (int)SendMessageW((HWND)l, CB_GETCURSEL, 0, 0);
                url_show(p);
                prov_dim(p);
            }
        }
        else if (LOWORD(w) == IDC_URLCOMBO && HIWORD(w) == CBN_SELCHANGE)
        { /* the edit part is updated after this notification: take the picked item */
            int s = (int)SendMessageW((HWND)l, CB_GETCURSEL, 0, 0);
            LRESULT n = s >= 0 ? SendMessageW((HWND)l, CB_GETLBTEXTLEN, (WPARAM)s, 0) : CB_ERR;
            if (n != CB_ERR && n > 0)
            {
                wchar_t *wt = (wchar_t *)calloc((size_t)n + 1, sizeof(wchar_t));
                char *t;
                SendMessageW((HWND)l, CB_GETLBTEXT, (WPARAM)s, (LPARAM)wt);
                t = u_from(wt);
                free(wt);
                key_follow(t);
                free(t);
            }
        }
        else if ((LOWORD(w) == IDC_URLCOMBO && HIWORD(w) == CBN_KILLFOCUS) || (LOWORD(w) == IDC_URLEDIT && HIWORD(w) == EN_KILLFOCUS))
            key_follow_shown(); /* a URL typed by hand: its key once the box is left */
        else if (LOWORD(w) == IDC_SYSLIST)
        {
            if (HIWORD(w) == CBN_SELCHANGE)
                sysp_on_select();
        }
        else if (LOWORD(w) == IDC_SYSSAVE)
            sysp_store(h, 0);
        else if (LOWORD(w) == IDC_SYSDEL)
            sysp_on_delete(h);
        else if (LOWORD(w) == IDC_BROWSE_KV || LOWORD(w) == IDC_BROWSE_KB)
        {
            int bw = LOWORD(w), fi = fidx(bw == IDC_BROWSE_KV ? "kvdir" : "kbdir");
            if (fi >= 0 && setCtl[fi])
            {
                char *cv = get_text(setCtl[fi]);
                wchar_t path[MAX_PATH] = L"";
                path_clean(cv);
                if (*cv)
                { /* start in the current folder; a relative one is taken from the exe folder */
                    wchar_t *wc = w_from(cv), base[MAX_PATH], tmp[MAX_PATH * 2];
                    if (PathIsRelativeW(wc))
                    {
                        GetModuleFileNameW(NULL, base, MAX_PATH);
                        if (wcsrchr(base, L'\\'))
                            *wcsrchr(base, L'\\') = 0;
                        _snwprintf(tmp, MAX_PATH * 2, L"%ls\\%ls", base, wc);
                        tmp[MAX_PATH * 2 - 1] = 0;
                        GetFullPathNameW(tmp, MAX_PATH, path, NULL);
                    }
                    else
                        GetFullPathNameW(wc, MAX_PATH, path, NULL);
                    free(wc);
                }
                free(cv);
                if (pick_folder(h, bw == IDC_BROWSE_KV ? L"KV slot folder (llama-server --slot-save-path)" : L"Knowledge folder (documents to search when you send a message)", path, MAX_PATH))
                    SetWindowTextW(setCtl[fi], path);
            }
        }
        else if (LOWORD(w) == IDC_MCPEDIT)
        {
            mcp_edit_config(h);
        }
        else if (LOWORD(w) == IDC_MCPRELOAD)
        {
            mcp_start_async();
        }
        else if (LOWORD(w) == IDC_RESET)
        {
            if (MessageBoxW(h, L"Clear every sampling override, so all values come from the server again?\n\nNothing is saved until OK: Cancel keeps the current values.",
                            L"Reset sampling", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
                return 0;
            for (int i = 0; i < NFIELDS; i++)
                if (FIELDS[i].kind == 1 && setCtl[i])
                    SetWindowTextW(setCtl[i], L"");
        }
        else if (LOWORD(w) == IDOK)
        {
            int cp_was = G.copilot, lmax0 = G.loop_max;
            if (!sysp_commit(h)) /* the prompt editor's unsaved text: kept, or OK waits for a name */
                break;
            char conn0[1100]; /* server type, URL, key and model before: a change asks the server again */
            snprintf(conn0, sizeof conn0, "%d|%s|%s|%s", G.provider, G.url, G.key, G.model);
            key_follow_shown(); /* a URL changed without leaving its box (Enter): the key box must match it */
            Cfg *n = (Cfg *)malloc(sizeof *n); /* the new settings are made in a copy and swapped in at once under
                                                 g_conn_lk: requests on other threads read URL / key with conn_get */
            if (!n)
                break;
            *n = G;
            int bad = -1; /* an integer field whose text is not a whole number: OK refuses, the field gets the focus */
            for (int i = 0; i < NFIELDS && bad < 0; i++)
            {
                const Field *f = &FIELDS[i];
                if (!f->label || !setCtl[i] || !strcmp(f->key, "sys")) /* not in the layout: keep the stored value; the
                                                                           prompt box is the saved prompts' editor */
                    continue;
                if (f->kind == 3)
                    *(int *)((char *)n + f->off) = (SendMessageW(setCtl[i], BM_GETCHECK, 0, 0) == BST_CHECKED);
                else if (!strcmp(f->key, "toolset"))
                    n->toolset = ts_combo_get(setCtl[i]);
                else if (!strcmp(f->key, "provider"))
                {
                    int s = (int)SendMessageW(setCtl[i], CB_GETCURSEL, 0, 0);
                    n->provider = s >= 0 && s < PROV_COUNT ? s : PROV_LLAMA;
                }
                else
                {
                    char *t = get_text(setCtl[i]);
                    if (!strcmp(f->key, "sys"))
                        strip_cr(t);
                    if (f->kind <= 1) /* the edit box holds the real text; \\ and \n escaping is only for the file. Cut
                                         at a character boundary: 4095 accented or CJK characters exceed the bytes */
                        snprintf((char *)n + f->off, f->size, "%.*s", (int)tx_cut(t, strlen(t), f->size - 1), t);
                    else if (f->kind == 2 && !cfg_int_ok(t))
                        bad = i;
                    else
                        field_set(n, f, t);
                    free(t);
                }
            }
            if (bad >= 0)
            {
                wchar_t *lab = w_from(FIELDS[bad].label), m[400];
                _snwprintf(m, 400, L"%ls: type a whole number (for example 0).", lab ? lab : L"This field");
                m[399] = 0;
                free(lab);
                SecureZeroMemory(n, sizeof *n);
                free(n);
                MessageBoxW(h, m, L"Settings", MB_OK | MB_ICONINFORMATION);
                SetFocus(setCtl[bad]);
                setpage_show(setCtl[bad]);
                break;
            }
            {   /* values out of range are set to the nearest allowed one (as when the file is loaded), and said */
                int was[NFIELDS];
                SB adj = {0};
                for (int i = 0; i < NFIELDS; i++)
                    was[i] = FIELDS[i].kind == 2 ? *(int *)((char *)n + FIELDS[i].off) : 0;
                cfg_clamp(n);
                for (int i = 0; i < NFIELDS; i++)
                {
                    int now = FIELDS[i].kind == 2 ? *(int *)((char *)n + FIELDS[i].off) : 0;
                    if (now != was[i] && FIELDS[i].label && setCtl[i])
                    {
                        wchar_t wv[16];
                        sb_printf(&adj, "\n%s: %d -> %d", FIELDS[i].label, was[i], now);
                        _snwprintf(wv, 16, L"%d", now);
                        wv[15] = 0;
                        SetWindowTextW(setCtl[i], wv); /* the box shows it too, if OK stops later (http-key question) */
                    }
                }
                if (adj.n)
                {
                    SB m8 = {0};
                    sb_puts(&m8, "These values were outside the allowed range and were changed:");
                    sb_puts(&m8, adj.p);
                    wchar_t *m = w_from(sbs(&m8));
                    if (m)
                        MessageBoxW(h, m, L"Settings", MB_OK | MB_ICONINFORMATION);
                    free(m);
                    free(m8.p);
                }
                free(adj.p);
            }
            path_clean(n->kvdir);
            path_clean(n->kbdir);
            path_clean(n->url); /* pasted with blanks or quotes around it */
            path_clean(n->model);
            int keycut = key_clean(n->key); /* invisible characters copied with a key made every request fail */
            if (n->provider == PROV_OLLAMA || n->provider == PROV_STRATA)
                ollama_url_clean(n->url); /* ".../v1" from their OpenAI docs: the paths add it */
            /* meaning search newly sends the whole knowledge folder to a server on the internet: ask */
            {
                const char *eu = n->kbemburl[0] ? n->kbemburl : n->url, *old = G.kbemburl[0] ? G.kbemburl : G.url;
                if (n->kb && n->kbemb && n->kbdir[0] && url_public(eu) && (!G.kbemb || !G.kb || strcmp(eu, old) || strcmp(n->kbdir, G.kbdir)))
                {
                    wchar_t *u = w_from(eu), msg[900];
                    _snwprintf(msg, 900, L"Meaning search sends the text of every document in the knowledge folder to this server on the internet:\n\n%ls\n\nUse it only for documents you are allowed to share with that provider. Continue?", u);
                    msg[899] = 0;
                    free(u);
                    if (MessageBoxW(h, msg, L"LlamaC", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
                        n->kbemb = 0;
                }
            }
            if (n->key[0] && (strcmp(n->url, G.url) || strcmp(n->key, G.key)) && url_key_exposed(n->url))
            { /* any provider: a key sent over http:// to a public host can be read on the way (asked when the URL
                 or the key changes; this PC and private networks are not asked) */
                wchar_t *wu = w_from(n->url), m[1400];
                int yes;
                _snwprintf(m, 1400, L"The API key would be sent unencrypted to\n\n%.300ls\n\nThis address does not start with https://, so anyone on the network path can read the key. "
                                    L"Use https:// if the server offers it.\n\nSave with this address anyway?", wu ? wu : L"");
                m[1399] = 0;
                free(wu);
                yes = MessageBoxW(h, m, L"Settings", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES;
                if (!yes)
                {
                    HWND ue = n->provider == PROV_OPENAI ? hUrlCombo : hUrlEdit;
                    SecureZeroMemory(n, sizeof *n);
                    free(n);
                    if (ue)
                    {
                        SetFocus(ue);
                        setpage_show(ue);
                    }
                    break;
                }
            }
            if (n->provider == PROV_OPENAI)
                url_list_add(n->urls, sizeof n->urls, n->url); /* offered first next time */
            if (hUrlEdit)
            { /* the llama.cpp, Ollama and Strata URLs, also while another provider is used */
                url_keep();
                ollama_url_clean(s_url_ol);
                ollama_url_clean(s_url_st);
                snprintf(n->llurl, sizeof n->llurl, "%s", s_url_ll);
                snprintf(n->olurl, sizeof n->olurl, "%s", s_url_ol);
                snprintf(n->sturl, sizeof n->sturl, "%s", s_url_st);
            }
            memcpy(n->keys, s_keys, sizeof n->keys);
            keymap_set(n->keys, sizeof n->keys, n->url, n->key); /* the key of the URL in use (empty: removed) */
            SecureZeroMemory(s_keys, sizeof s_keys);
            for (int k = 0; k < NPK; k++)
            { /* what a chat's prompt can set and the page has no control for: the global value, not the prompt's */
                int fi = fidx(PROF_KEYS[k]);
                if (fi >= 0 && (!FIELDS[fi].label || !setCtl[fi]))
                    pf_set(n, fi, g_pbase[k] ? g_pbase[k] : "");
            }
            prof_base_take(n); /* the page's values are the global ones; G gets the shown chat's prompt over them */
            AcquireSRWLockExclusive(&g_conn_lk);
            G = *n;
            ReleaseSRWLockExclusive(&g_conn_lk);
            SecureZeroMemory(n, sizeof *n);
            free(n);
            cfg_save();
            if (G.loop_max > lmax0 && g_loop_fail_left < 0)
                g_loop_fail_conv = NULL; /* stopped at Max sessions: a higher limit lets the loop go on in that chat */
            tools_apply_settings();
            kb_settings_apply(); /* knowledge folder: index it now, or drop the index when it was switched off */
            cp_apply(); /* copilot mode: tray icon and hotkey on / off */
            if (!cp_was && G.copilot) /* just turned on: go to the panel now, not only after the tray (posted: it runs
                                         once this dialog is gone and the main window is active again) */
                PostMessageW(hMain, WM_COMMAND, IDC_CP_FLOAT, 0);
            root_btn_update(); /* dim, and its tip, while tools are off */
            layout(); /* the MCP and Tools buttons in the input box come and go with "Enable tools" */
            mcp_btn_update();
            tools_btn_update();
            skills_btn_update();
            set_theme();
            render_all();
            {
                char conn1[1100];
                snprintf(conn1, sizeof conn1, "%d|%s|%s|%s", G.provider, G.url, G.key, G.model);
                if (strcmp(conn0, conn1))
                    refresh_models(); /* the model list, and with llama-server the context size and defaults */
            }
            if (keycut)
            { /* after refresh_models, whose status would replace it */
                char st[160];
                snprintf(st, sizeof st, "API key: %d invisible or non-ASCII character(s) removed (copied with the key)", keycut);
                set_status(st);
            }
            DestroyWindow(h);
        }
        else if (LOWORD(w) == IDCANCEL)
            DestroyWindow(h);
        return 0;
    case DM_GETDEFID:
        return MAKELONG(IDOK, DC_HASDEFID);
    case WM_CLOSE:
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        hSysEdit = hSysCombo = hSysTools = hSysRem = NULL;
        free(s_view);
        s_view = NULL;
        prompt_sync(1); /* edited prompts or global values: the shown chat follows */
        hUrlEdit = hUrlCombo = NULL;
        SecureZeroMemory(s_keys, sizeof s_keys); /* Cancel: the typed keys go */
        s_keyurl[0] = 0;
        hSetPage = hSetNav = hSetTip = hSetSearch = NULL;
        sQuery[0] = 0;
        for (int i = 0; i < nCard; i++)
        {
            free(sCard[i].title);
            free(sCard[i].desc);
        }
        for (int i = 0; i < nSec; i++)
        {
            free(sSec[i].title);
            free(sSec[i].desc);
        }
        nCard = nSec = nFr = nCtl = nNavRow = 0;
        sScrAnim = 0;
        setDone = 1;
        return 0;
    case WM_NCDESTROY: /* the children are gone: nothing paints with these any more */
        if (sfSec)
            DeleteObject(sfSec);
        if (sfNavT)
            DeleteObject(sfNavT);
        if (sfIcon)
            DeleteObject(sfIcon);
        sfSec = sfNavT = sfIcon = NULL;
        break;
    }
    return DefWindowProcW(h, m, w, l);
}

/* ---------- building the page ---------- */
static int set_below(const char *k)
{ /* wide values: the control goes under the text, the card's full width */
    return !strcmp(k, "sys") || !strcmp(k, "url") || !strcmp(k, "kvdir") || !strcmp(k, "kbdir") || !strcmp(k, "kwargs") || !strcmp(k, "custom");
}
static int set_ctl_w(const SItem *it, const Field *f)
{ /* width of a control right of the text */
    if (!strcmp(it->key, "!reset"))
        return 100;
    if (!strcmp(it->key, "!mcp"))
        return 130 + 8 + 96;
    if (!strcmp(it->key, "!update"))
        return 130;
    if (!strcmp(it->key, "sys"))
        return 220 + 8 + 70 + 8 + 76; /* profile picker, Save, Delete */
    if (f->kind == 3)
        return TGW;
    if (!strcmp(f->key, "provider") || !strcmp(f->key, "toolset"))
        return 300;
    if (!strcmp(f->key, "rfmt"))
        return 160;
    if (!strcmp(f->key, "cphk") || !strcmp(f->key, "selhk"))
        return 220;
    if (f->kind == 1 || f->kind == 2)
        return 120;
    return 300;
}
static void set_font(HWND c) { SendMessageW(c, WM_SETFONT, (WPARAM)hFont, FALSE); }
/* a control of the card being built (nCard - 1), where it is on the page: the search moves and hides it */
static HWND sctl_add(HWND c)
{
    RECT r;
    if (!c || nCtl >= S_MAXCTL)
        return c;
    GetWindowRect(c, &r);
    MapWindowPoints(NULL, hSetPage, (POINT *)&r, 2);
    sCtl[nCtl].h = c;
    sCtl[nCtl].card = nCard - 1;
    sCtl[nCtl].x = r.left;
    sCtl[nCtl].y = r.top + setScrollY;
    nCtl++;
    return c;
}
/* an edit box without a border inside a painted rounded field */
static HWND set_field(HWND pg, int x, int y, int w, int h, const wchar_t *text, int multi, int id)
{
    HWND e;
    DWORD st = WS_CHILD | WS_VISIBLE | WS_TABSTOP | (multi ? WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN : ES_AUTOHSCROLL);
    e = CreateWindowExW(0, L"EDIT", text ? text : L"", st, x + 9, multi ? y + 6 : y + (h - 20) / 2, w - (multi ? 12 : 18), multi ? h - 12 : 20, pg, (HMENU)(INT_PTR)id, NULL, NULL);
    set_font(e);
    if (multi && G.dark)
        SetWindowTheme(e, L"DarkMode_Explorer", NULL);
    if (nFr < S_MAXFR)
    {
        SetRect(&sFr[nFr].rc, x, y, x + w, y + h);
        sFr[nFr].card = nCard - 1;
        sFr[nFr++].ed = e;
    }
    return sctl_add(e);
}
static HWND set_combo(HWND pg, int x, int ymid, int w, DWORD kind, int id)
{ /* a combo box centred on ymid (its height comes from the font) */
    RECT r;
    HWND c = CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | WS_TABSTOP | WS_VSCROLL | kind, x, ymid, w, 300, pg, (HMENU)(INT_PTR)id, NULL, NULL);
    set_font(c);
    SetWindowTheme(c, G.dark ? L"DarkMode_CFD" : L"CFD", NULL);
    SetWindowSubclass(c, SetComboSub, 7, 0);
    GetWindowRect(c, &r);
    SetWindowPos(c, NULL, x, ymid - (r.bottom - r.top) / 2, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    return sctl_add(c);
}
static HWND set_btn(HWND pg, const wchar_t *t, int id, int x, int y, int w, int h)
{
    HWND b = mkbtn(pg, t, id);
    MoveWindow(b, x, y, w, h, FALSE);
    return sctl_add(b);
}
static void show_settings(void)
{
    static int reg = 0;
    if (!reg)
    {
        WNDCLASSEXW wc;
        memset(&wc, 0, sizeof wc);
        wc.cbSize = sizeof wc;
        wc.lpfnWndProc = SetProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
        wc.lpszClassName = L"LCSet";
        RegisterClassExW(&wc);
        wc.lpfnWndProc = SetPageProc;
        wc.lpszClassName = L"LCSetPage";
        RegisterClassExW(&wc);
        wc.lpfnWndProc = SetNavProc;
        wc.lpszClassName = L"LCSetNav";
        RegisterClassExW(&wc);
        wc.lpfnWndProc = TglProc;
        wc.lpszClassName = L"LCToggle";
        wc.hCursor = LoadCursorW(NULL, IDC_HAND);
        RegisterClassExW(&wc);
        reg = 1;
    }
    sysp_load(); /* edited by hand meanwhile */
    free(s_view);
    if ((s_view = (Cfg *)malloc(sizeof *s_view)) == NULL)
        return;
    *s_view = G;
    prof_base_put(s_view);
    cCard = G.dark ? adj(cPanel, 9) : cBg;
    cCardLn = G.dark ? adj(cPanel, 20) : adj(cBorder, 14);
    sfSec = CreateFontW(-21, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    sfNavT = CreateFontW(-27, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    { /* category icons: Segoe Fluent Icons (Windows 11), else Segoe MDL2 Assets (Windows 10), else none */
        static const wchar_t *const faces[] = {L"Segoe Fluent Icons", L"Segoe MDL2 Assets"};
        HDC dc = GetDC(NULL);
        sfIcon = NULL;
        for (int i = 0; i < 2 && !sfIcon; i++)
        {
            wchar_t got[LF_FACESIZE] = L"";
            HFONT f = CreateFontW(-16, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, faces[i]);
            HGDIOBJ o = SelectObject(dc, f);
            GetTextFaceW(dc, LF_FACESIZE, got);
            SelectObject(dc, o);
            if (!wcscmp(got, faces[i]))
                sfIcon = f;
            else
                DeleteObject(f);
        }
        ReleaseDC(NULL, dc);
    }
    /* size: the list, the page and the button row; at most 860 px or 88% of the work area high */
    int CW = SNAV_W + SPAGE_W, CH, x, yw, sbw = GetSystemMetrics(SM_CXVSCROLL);
    RECT wr = {0, 0, 100, 100}, r;
    DWORD st = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    MONITORINFO mi;
    AdjustWindowRectEx(&wr, st, FALSE, WS_EX_DLGMODALFRAME);
    memset(&mi, 0, sizeof mi);
    mi.cbSize = sizeof mi;
    GetMonitorInfoW(MonitorFromWindow(hMain, MONITOR_DEFAULTTONEAREST), &mi);
    CH = (mi.rcWork.bottom - mi.rcWork.top) * 88 / 100 - (wr.bottom - wr.top - 100);
    if (CH > 860)
        CH = 860;
    if (CH < 560)
        CH = 560;
    setPageH = CH - SBAR_H;
    setScrollY = 0;
    sScrAnim = 0;
    SetRect(&wr, 0, 0, CW, CH);
    AdjustWindowRectEx(&wr, st, FALSE, WS_EX_DLGMODALFRAME);
    GetWindowRect(hMain, &r);
    x = r.left + 60;
    yw = r.top + 40;
    if (yw + (wr.bottom - wr.top) > mi.rcWork.bottom)
        yw = mi.rcWork.bottom - (wr.bottom - wr.top);
    if (yw < mi.rcWork.top)
        yw = mi.rcWork.top;
    if (x + (wr.right - wr.left) > mi.rcWork.right)
        x = mi.rcWork.right - (wr.right - wr.left);
    if (x < mi.rcWork.left)
        x = mi.rcWork.left;
    hSet = CreateWindowExW(WS_EX_DLGMODALFRAME, L"LCSet", L"Settings", st | WS_CLIPCHILDREN, x, yw, wr.right - wr.left, wr.bottom - wr.top, hMain, NULL, GetModuleHandleW(NULL), NULL);
    apply_frame(hSet);
    /* the search box first: Tab order = creation order (search, list, page, OK, Cancel) */
    hSetSearch = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, SSRCH_RC.left + 34, SSRCH_RC.top + 8,
                                 SSRCH_RC.right - 8 - (SSRCH_RC.left + 34), 20, hSet, (HMENU)(INT_PTR)IDC_SETSEARCH, GetModuleHandleW(NULL), NULL);
    set_font(hSetSearch);
    SendMessageW(hSetSearch, EM_SETCUEBANNER, TRUE, (LPARAM)L"Search settings");
    SendMessageW(hSetSearch, EM_SETLIMITTEXT, 120, 0);
    hSetNav = CreateWindowExW(0, L"LCSetNav", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, SNAV_Y0, SNAV_W, CH - SNAV_Y0, hSet, NULL, GetModuleHandleW(NULL), NULL);
    HWND pg = hSetPage = CreateWindowExW(WS_EX_CONTROLPARENT, L"LCSetPage", L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_VSCROLL,
                                         SNAV_W, 0, SPAGE_W, setPageH, hSet, NULL, GetModuleHandleW(NULL), NULL);
    if (G.dark)
        SetWindowTheme(pg, L"DarkMode_Explorer", NULL);
    nCard = nSec = nFr = nCtl = 0;
    sQuery[0] = 0;
    memset(setCtl, 0, sizeof setCtl);
    /* tooltips: hover a card or its control for the full explanation */
    HWND tt = hSetTip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP,
                                        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, hSet, NULL, NULL, NULL);
    if (tt)
    {
        SendMessageW(tt, TTM_SETMAXTIPWIDTH, 0, 380);
        SendMessageW(tt, TTM_SETDELAYTIME, TTDT_AUTOPOP, 30000);
        SendMessageW(tt, TTM_SETDELAYTIME, TTDT_INITIAL, 700);
        if (G.dark)
            SetWindowTheme(tt, L"DarkMode_Explorer", NULL);
    }
    HDC mdc = GetDC(pg);
    const int cw = SPAGE_W - sbw - SCARD_X - 28, cx = SCARD_X, cr = cx + cw;
    int y = 28;
    for (const SItem *it = SLAY; it->key; it++)
    {
        if (it->key[0] == '#')
        { /* section: title, optional subtitle */
            SSec *s;
            if (nSec >= S_MAXSEC)
                continue;
            s = &sSec[nSec++];
            if (nSec > 1)
                y += 30;
            s->y = y;
            s->title = w_from(it->label);
            s->desc = it->desc ? w_from(it->desc) : NULL;
            s->icon = it->icon;
            s->it = it;
            s->hid = 0;
            s->dh = 0;
            y += 32;
            if (s->desc)
            {
                RECT q = {0, 0, cw - 4, 0};
                SelectObject(mdc, hFontS);
                DrawTextW(mdc, s->desc, -1, &q, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
                s->dh = q.bottom;
                y += s->dh + 4;
            }
            y += 8;
            continue;
        }
        int fi = it->key[0] == '!' ? -1 : fidx(it->key);
        if (it->key[0] != '!' && (fi < 0 || !FIELDS[fi].label))
            continue;
        if (nCard >= S_MAXCARD)
            break;
        const Field *f = fi >= 0 ? &FIELDS[fi] : NULL;
        int isSys = f && !strcmp(f->key, "sys"), below = f && set_below(f->key);
        int ctlw = set_ctl_w(it, f), textw = (below && !isSys) ? cw - 36 : cw - 36 - ctlw - 24, dh = 0, th, ch, rowY = 0, rowH = 0, ty, mid;
        SCard *c = &sCard[nCard];
        memset(c, 0, sizeof *c);
        c->title = w_from(it->label ? it->label : f->label);
        c->it = it;
        c->sec = nSec - 1;
        if (!strcmp(it->key, "!update"))
        { /* says which version this is */
            char d[200];
            snprintf(d, sizeof d, "You have %s. Updates come from the LlamaC releases on GitHub.", upd_cur());
            c->desc = w_from(d);
        }
        else
            c->desc = it->desc ? w_from(it->desc) : NULL;
        if (c->desc)
        {
            RECT q = {0, 0, textw, 0};
            SelectObject(mdc, hFontS);
            DrawTextW(mdc, c->desc, -1, &q, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
            dh = q.bottom;
        }
        th = 20 + (dh ? 3 + dh : 0);
        if (below)
        {
            rowH = isSys ? 170 : 34;
            rowY = y + 16 + th + 12;
            ch = 16 + th + 12 + rowH + 16 + (isSys ? 44 + 44 : 0); /* the prompt editor: tool set, reminder under the text */
            ty = y + 16;
        }
        else
        {
            ch = th + 32;
            if (ch < 62)
                ch = 62;
            ty = y + (ch - th) / 2;
        }
        SetRect(&c->rc, cx, y, cr, y + ch);
        SetRect(&c->tr, cx + 18, ty, cx + 18 + textw, ty + 20);
        SetRect(&c->dr, cx + 18, ty + 23, cx + 18 + textw, ty + 23 + dh);
        nCard++;
        tip_card(nCard - 1, it->tip);
        mid = below ? rowY + rowH / 2 : y + ch / 2;
        int rx = cr - 18 - ctlw, fw = cw - 36; /* right control x; full width under the text */
        if (!f)
        { /* action cards */
            if (!strcmp(it->key, "!reset"))
                tip_add(tt, set_btn(pg, L"Reset", IDC_RESET, rx, mid - 16, 100, 32), it->tip);
            else if (!strcmp(it->key, "!update"))
                tip_add(tt, set_btn(pg, L"Check now", IDC_UPDCHECK, rx, mid - 16, 130, 32), it->tip);
            else if (!strcmp(it->key, "!mcp"))
            {
                tip_add(tt, set_btn(pg, L"Edit servers...", IDC_MCPEDIT, rx, mid - 16, 130, 32), "Edit the MCP server list (data\\mcp.json): local programs (stdio) or HTTP servers whose tools the model can call.");
                tip_add(tt, set_btn(pg, L"Reload", IDC_MCPRELOAD, rx + 138, mid - 16, 96, 32), "Restart the MCP servers and load their tools again, e.g. after editing the list.");
            }
            y += ch + 6;
            continue;
        }
        if (f->kind == 3)
        {
            setCtl[fi] = c->tgl = sctl_add(CreateWindowExW(0, L"LCToggle", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP, rx, mid - TGH / 2, TGW, TGH, pg, NULL, NULL, NULL));
            SendMessageW(setCtl[fi], BM_SETCHECK, *(int *)((char *)s_view + f->off) ? BST_CHECKED : BST_UNCHECKED, 0);
            tip_add(tt, setCtl[fi], it->tip);
            y += ch + 6;
            continue;
        }
        SB v = {0};
        if (f->kind <= 1)
            sb_puts(&v, (const char *)s_view + f->off); /* real text, not the file's escaped form */
        else
            field_get(s_view, f, &v);
        wchar_t *wv = isSys ? w_from("") : w_from(sbs(&v));
        if (isSys)
        { /* saved-prompt picker right of the title: [ name combo v ] [Save] [Delete]; the prompt under the text */
            int py = ty + 10;
            hSysCombo = set_combo(pg, rx, py, 220, CBS_DROPDOWN | CBS_AUTOHSCROLL, IDC_SYSLIST);
            SendMessageW(hSysCombo, CB_LIMITTEXT, (WPARAM)(sizeof G.sysname - 1), 0);
            SendMessageW(hSysCombo, CB_SETCUEBANNER, 0, (LPARAM)L"Saved prompts / new name");
            sysp_fill_combo(conv_prompt(cur)); /* the shown chat's prompt first */
            ShowWindow(hSysCombo, SW_SHOW);
            set_btn(pg, L"Save", IDC_SYSSAVE, rx + 228, py - 15, 70, 30);
            set_btn(pg, L"Delete", IDC_SYSDEL, rx + 306, py - 15, 76, 30);
            tip_add(tt, hSysCombo, "Pick a saved prompt to edit it, or type a new name and press Save to store the text below under it. The Prompt button in the input box picks the prompt of each chat.");
            hSysEdit = setCtl[fi] = set_field(pg, cx + 18, rowY, fw, rowH, wv, 1, 0);
            SendMessageW(setCtl[fi], EM_SETLIMITTEXT, 0x7FFFFFF0, 0); /* no limit: the user decides how long a prompt is */
            SendMessageW(setCtl[fi], EM_SETCUEBANNER, TRUE, (LPARAM)L"Instructions sent to the model as the system message of the chats that use this prompt");
            hSysTools = set_combo(pg, cx + 18, rowY + rowH + 26, 330, CBS_DROPDOWNLIST, IDC_SYSTOOLS);
            sysp_tools_fill(hSysTools);
            ts_combo_set(hSysTools, -1);
            ShowWindow(hSysTools, SW_SHOW);
            tip_add(tt, hSysTools, "The tool set of chats that use this prompt. \"The global setting\": the Tool set setting below. Saved with Save or OK.");
            { /* "Reminder [ box ]" under the tool set */
                int ry = rowY + rowH + 54, lw = 90;
                c->lab = L"Reminder";
                SetRect(&c->lr, cx + 18, ry, cx + 18 + lw, ry + 34);
                hSysRem = set_field(pg, cx + 18 + lw, ry, fw - lw, 34, L"", 0, 0);
                SendMessageW(hSysRem, EM_SETLIMITTEXT, (WPARAM)(sizeof G.remind - 1), 0);
                SendMessageW(hSysRem, EM_SETCUEBANNER, TRUE, (LPARAM)L"Empty: the Global reminder below");
                tip_add(tt, hSysRem, "Added to the end of your message in chats that use this prompt, instead of the Global reminder below (not added to it). Empty: the Global reminder. Saved with Save or OK.");
            }
            sysp_on_select();
        }
        else if (!strcmp(f->key, "toolset"))
        {
            setCtl[fi] = set_combo(pg, rx, mid, ctlw, CBS_DROPDOWNLIST, IDC_TOOLSET);
            ts_combo_fill(setCtl[fi]);
            ts_combo_set(setCtl[fi], s_view->toolset);
            ShowWindow(setCtl[fi], SW_SHOW);
        }
        else if (!strcmp(f->key, "provider"))
        {
            setCtl[fi] = set_combo(pg, rx, mid, ctlw, CBS_DROPDOWNLIST, IDC_PROVIDER);
            /* item index = PROV_* (saved numbers) */
            SendMessageW(setCtl[fi], CB_ADDSTRING, 0, (LPARAM)L"llama.cpp (llama-server)");
            SendMessageW(setCtl[fi], CB_ADDSTRING, 0, (LPARAM)L"OpenAI-compatible API (OpenAI, Gemini, Claude ...)");
            SendMessageW(setCtl[fi], CB_ADDSTRING, 0, (LPARAM)L"Ollama");
            SendMessageW(setCtl[fi], CB_ADDSTRING, 0, (LPARAM)L"Strata");
            SendMessageW(setCtl[fi], CB_SETCURSEL, (WPARAM)G.provider, 0);
            ShowWindow(setCtl[fi], SW_SHOW);
        }
        else if (!strcmp(f->key, "url"))
        { /* two controls in one place: the box for llama.cpp, Ollama and Strata (each its own URL, swapped), an editable list of
             API base URLs (G.urls) for OpenAI-compatible APIs; url_show() swaps them when Provider changes */
            wchar_t *wl;
            s_prov = G.provider;
            snprintf(s_url_ll, sizeof s_url_ll, "%s", cfg_llurl(&G));
            snprintf(s_url_ol, sizeof s_url_ol, "%s", cfg_olurl(&G));
            snprintf(s_url_st, sizeof s_url_st, "%s", cfg_sturl(&G));
            wl = w_from(s_url_of(G.provider)); /* each provider keeps its own URL */
            hUrlEdit = set_field(pg, cx + 18, rowY, fw, rowH, wl, 0, IDC_URLEDIT);
            free(wl);
            ShowWindow(hUrlEdit, SW_HIDE);
            hUrlCombo = set_combo(pg, cx + 18, mid, fw, CBS_DROPDOWN | CBS_AUTOHSCROLL, IDC_URLCOMBO);
            SendMessageW(hUrlCombo, CB_LIMITTEXT, (WPARAM)(sizeof G.url - 1), 0);
            for (const char *p = G.urls; *p;)
            {
                const char *e = strchr(p, '|');
                size_t n = e ? (size_t)(e - p) : strlen(p);
                if (n)
                {
                    char *one = xstrndup(p, n);
                    wchar_t *wo = w_from(one);
                    SendMessageW(hUrlCombo, CB_ADDSTRING, 0, (LPARAM)wo);
                    free(wo);
                    free(one);
                }
                p += n + (e ? 1 : 0);
            }
            if (G.provider == PROV_OPENAI)
                SetWindowTextW(hUrlCombo, wv);
            else if (SendMessageW(hUrlCombo, CB_GETCOUNT, 0, 0) > 0)
                SendMessageW(hUrlCombo, CB_SETCURSEL, 0, 0); /* the API used last */
            setCtl[fi] = G.provider == PROV_OPENAI ? hUrlCombo : hUrlEdit;
            /* the key box shows G.key, which belongs to G.url */
            memcpy(s_keys, G.keys, sizeof s_keys);
            snprintf(s_keyurl, sizeof s_keyurl, "%s", G.url);
            tip_add(tt, G.provider == PROV_OPENAI ? hUrlEdit : hUrlCombo, it->tip); /* the shown one gets it below */
            ShowWindow(setCtl[fi], SW_SHOW);
        }
        else if (!strcmp(f->key, "kvdir") || !strcmp(f->key, "kbdir"))
        { /* folder: field + Browse (the folder picker) */
            int bid = !strcmp(f->key, "kvdir") ? IDC_BROWSE_KV : IDC_BROWSE_KB;
            setCtl[fi] = set_field(pg, cx + 18, rowY, fw - 108, rowH, wv, 0, 0);
            tip_add(tt, set_btn(pg, L"Browse...", bid, cx + 18 + fw - 100, rowY + 1, 100, rowH - 2), "Choose the folder");
        }
        else if (below)
            setCtl[fi] = set_field(pg, cx + 18, rowY, fw, rowH, wv, 0, 0);
        else
            setCtl[fi] = set_field(pg, rx, mid - 17, ctlw, 34, wv, 0, 0);
        if (f->kind == 1)
        {
            char cue[80];
            snprintf(cue, sizeof cue, "%s%s", srvdef[fi][0] ? "server: " : "server default", srvdef[fi]);
            wchar_t *wc = w_from(cue);
            SendMessageW(setCtl[fi], EM_SETCUEBANNER, TRUE, (LPARAM)wc);
            free(wc);
        }
        tip_add(tt, setCtl[fi], it->tip);
        free(wv);
        free(v.p);
        y += ch + 6;
    }
    ReleaseDC(pg, mdc);
    setContentH = y + 28;
    {
        SCROLLINFO si;
        memset(&si, 0, sizeof si);
        si.cbSize = sizeof si;
        si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS | SIF_DISABLENOSCROLL;
        si.nMax = setContentH - 1;
        si.nPage = (UINT)setPageH;
        SetScrollInfo(pg, SB_VERT, &si, TRUE);
    }
    prov_dim(G.provider);
    mkbtn(hSet, L"OK", IDOK);
    mkbtn(hSet, L"Cancel", IDCANCEL);
    MoveWindow(GetDlgItem(hSet, IDOK), CW - 220, setPageH + (SBAR_H - 34) / 2, 96, 34, TRUE);
    MoveWindow(GetDlgItem(hSet, IDCANCEL), CW - 116, setPageH + (SBAR_H - 34) / 2, 96, 34, TRUE);
    nav_rows();
    sNavAct = 0;
    sNavHot = sNavLock = -1;
    sNavPill = SNAV_TOP + SNAV_ROW / 2.0;
    setDone = 0;
    EnableWindow(hMain, FALSE);
    ShowWindow(hSet, SW_SHOW);
    SetFocus(hSetNav);
    MSG msg;
    HWND lastFocus = GetFocus();
    while (!setDone && GetMessageW(&msg, NULL, 0, 0) > 0)
    {
        if (msg.message == WM_KEYDOWN && (msg.hwnd == hSet || IsChild(hSet, msg.hwnd)))
        {
            if (msg.wParam == 'F' && GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_MENU) >= 0)
            { /* Ctrl+F: to the search box */
                SetFocus(hSetSearch);
                SendMessageW(hSetSearch, EM_SETSEL, 0, -1);
                continue;
            }
            if (msg.hwnd == hSetSearch && msg.wParam == VK_ESCAPE && GetWindowTextLengthW(hSetSearch) > 0)
            { /* Esc clears the search first; the next one closes the dialog */
                SetWindowTextW(hSetSearch, L"");
                continue;
            }
            if (msg.hwnd == hSetSearch && msg.wParam == VK_RETURN)
            { /* not OK: to the first setting found */
                setpage_first();
                continue;
            }
        }
        if (!IsDialogMessageW(hSet, &msg))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!setDone && GetFocus() != lastFocus)
            setpage_show(lastFocus = GetFocus()); /* Tab to a field outside the visible part: glide it in */
    }
    EnableWindow(hMain, TRUE);
    SetForegroundWindow(hMain);
}

#endif /* LLAMAC_SETTINGS_UI_H */
