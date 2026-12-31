/* presets.h - saved prompts (data\prompts.json) and the prompt each chat uses (the Prompt button in the input box).
   A saved prompt is a name, its text and some stored settings (PROF_KEYS). Settings only edits them; a chat names
   the one it uses (Conv.prompt, saved "llamacPrompt"), picked with the Prompt button. What the shown chat sends:
   - the prompt's text as the system message ("" = no prompt, or a prompt that no longer exists);
   - every setting the prompt stores with a value; for the others the global value from Settings (g_pbase), never
     a value left over from the prompt of another chat (picking presets in Settings used to leave them behind);
   - tool off list and skills: the global list plus the prompt's, so a prompt can switch tools off, never back on;
   - the tool set: a set picked with the Tools button for this chat (Conv.tsov), else the prompt's, else the global;
   - when the chat owns its tool set (picked for it, or set by its prompt), ticks in the Tools list are the chat's
     own too (Conv.tooloff, replacing the lists above): a prompt with tool set All plus a few tools ticked per chat.
   G holds those effective values for the shown chat (prompt_sync); cfg_save writes the global ones (prof_base_put).
   Needs storage.h (data_path, save_fail), win_util.h (B, set_status), theme.h (main_tip), http.h (g_conn_lk). */
#ifndef LLAMAC_PRESETS_H
#define LLAMAC_PRESETS_H

static const char *const PROF_KEYS[] = {"remind", "toolset", "temp", "top_k", "top_p", "min_p", "rbud", "kwargs", "tooloff", "skillon"};
#define NPK ((int)(sizeof PROF_KEYS / sizeof PROF_KEYS[0]))
#define PK_REMIND 0 /* indexes in PROF_KEYS */
#define PK_TOOLSET 1
#define PK_TOOLOFF 8
#define PK_SKILLON 9
typedef struct
{
    char name[80];
    char *text;
    char *vals[NPK]; /* NULL = not stored in this prompt; "" = stored empty (also means: use the global value) */
} SysPrompt;
static SysPrompt *sysP;
static int nSysP;
static unsigned g_sysp_gen = 1; /* bumped when the saved prompts change (prompt_sync compares) */
static char *g_pbase[NPK];      /* the global values of PROF_KEYS (Settings, Tools / Skills dialogs), as text */
static unsigned g_pbase_gen;    /* 0 = not taken yet (cfg_save then writes G as it is) */
static int g_sysp_bad;          /* prompts.json exists but is not a readable JSON array: it is never overwritten */
static char *g_sys_legacy;      /* the old global system prompt while it could not be stored in prompts.json */
static void tools_btn_update(void);  /* tools_dlg.h */
static const char *toolset_name(int set); /* tools.h */
static void skills_btn_update(void); /* skills.h */

static void sysp_free(void)
{
    for (int i = 0; i < nSysP; i++)
    {
        free(sysP[i].text);
        for (int k = 0; k < NPK; k++)
            free(sysP[i].vals[k]);
    }
    free(sysP);
    sysP = NULL;
    nSysP = 0;
}
static void sysp_load(void)
{
    wchar_t p[MAX_PATH];
    size_t n;
    sysp_free();
    g_sysp_gen++;
    g_sysp_bad = 0;
    data_path(L"prompts.json", p);
    char *d = (char *)read_file(p, &n);
    if (!d)
    { /* missing is fine (no prompts yet); present but unreadable must not be replaced by an empty list */
        g_sysp_bad = GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES;
        return;
    }
    const char *s = d;
    if ((unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF)
        s += 3; /* UTF-8 BOM from a text editor */
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n')
        s++;
    J *a = *s ? json_parse(s) : NULL, *c;
    g_sysp_bad = *s && (!a || a->t != J_ARR); /* an empty file holds nothing to lose */
    free(d);
    if (a && a->t == J_ARR)
    {
        int cnt = 0;
        for (c = a->child; c; c = c->next)
            cnt++;
        sysP = (SysPrompt *)calloc(cnt ? cnt : 1, sizeof *sysP);
        for (c = a->child; c; c = c->next)
        {
            const char *nm = j_str(j_get(c, "name")), *tx = j_str(j_get(c, "text"));
            if (!nm || !*nm)
                continue;
            snprintf(sysP[nSysP].name, sizeof sysP[nSysP].name, "%s", nm);
            sysP[nSysP].text = xstrdup(tx ? tx : "");
            for (int k = 0; k < NPK; k++)
            {
                J *v = j_get(c, PROF_KEYS[k]);
                char nb[40];
                sysP[nSysP].vals[k] = NULL;
                if (v && v->t == J_STR)
                {
                    sysP[nSysP].vals[k] = xstrdup(v->str);
                    if (!strcmp(PROF_KEYS[k], "tooloff"))
                        tooloff_migrate(sysP[nSysP].vals[k]);
                }
                else if (v && v->t == J_NUM)
                {
                    fmt_num(nb, v->num);
                    sysP[nSysP].vals[k] = xstrdup(nb);
                }
            }
            nSysP++;
        }
    }
    j_free(a);
}
/* the message when prompts.json cannot be read (shown at start and on every save attempt) */
static void sysp_bad_msg(HWND owner)
{
    wchar_t m[MAX_PATH + 300];
    swprintf(m, sizeof m / sizeof *m,
             L"prompts.json in %s could not be read (it is not a valid JSON list), so LlamaC did not load or change "
             L"your saved prompts.\n\nFix the file in a text editor (or rename it to start a new list), then restart "
             L"LlamaC.",
             dataDir);
    MessageBoxW(owner, m, L"LlamaC: saved prompts", MB_OK | MB_ICONWARNING);
}
/* 1 = written; 0 = not (the file could not be read when loaded, or the write failed) */
static int sysp_save(void)
{
    wchar_t p[MAX_PATH];
    SB o = {0};
    if (g_sysp_bad)
    {
        sysp_bad_msg(GetActiveWindow());
        return 0;
    }
    g_sysp_gen++;
    sb_puts(&o, "[\n");
    for (int i = 0; i < nSysP; i++)
    {
        sb_puts(&o, "  {\"name\": ");
        sb_json(&o, sysP[i].name);
        sb_puts(&o, ", \"text\": ");
        sb_json(&o, sysP[i].text);
        for (int k = 0; k < NPK; k++)
            if (sysP[i].vals[k])
            {
                sb_printf(&o, ", \"%s\": ", PROF_KEYS[k]);
                sb_json(&o, sysP[i].vals[k]);
            }
        sb_puts(&o, i + 1 < nSysP ? "},\n" : "}\n");
    }
    sb_puts(&o, "]\n");
    data_path(L"prompts.json", p);
    int ok = write_atomic(p, o.p, strlen(o.p));
    if (!ok)
        save_fail("prompts.json");
    free(o.p);
    return ok;
}
/* same text, except CRs and trailing white space (an edit box gives CRLF) */
static int sysp_text_eq(const char *a, const char *b)
{
    for (;;)
    {
        while (*a == '\r')
            a++;
        while (*b == '\r')
            b++;
        if (*a != *b)
            break;
        if (!*a)
            return 1;
        a++;
        b++;
    }
    while (*a == ' ' || *a == '\t' || *a == '\r' || *a == '\n')
        a++;
    while (*b == ' ' || *b == '\t' || *b == '\r' || *b == '\n')
        b++;
    return !*a && !*b;
}
static int sysp_find(const char *name)
{
    for (int i = 0; i < nSysP; i++)
        if (!_stricmp(sysP[i].name, name))
            return i;
    return -1;
}
/* a new prompt at the end (name and text copied); its index */
static int sysp_add(const char *name, const char *text)
{
    SysPrompt *n = (SysPrompt *)realloc(sysP, (size_t)(nSysP + 1) * sizeof *sysP);
    if (!n)
        return -1;
    sysP = n;
    memset(&sysP[nSysP], 0, sizeof sysP[nSysP]);
    snprintf(sysP[nSysP].name, sizeof sysP[nSysP].name, "%s", name);
    sysP[nSysP].text = xstrdup(text);
    return nSysP++;
}

/* ---------- global values of the profile keys ---------- */
/* a field's value as raw text (prompts.json and the Settings controls hold raw text, not the file's escaping) */
static char *pf_get(const Cfg *g, int fi)
{
    const Field *f = &FIELDS[fi];
    char b[24];
    if (f->kind <= 1)
        return xstrdup((const char *)g + f->off);
    snprintf(b, sizeof b, "%d", *(const int *)((const char *)g + f->off));
    return xstrdup(b);
}
static void pf_set(Cfg *g, int fi, const char *v)
{
    const Field *f = &FIELDS[fi];
    if (f->kind <= 1)
        snprintf((char *)g + f->off, f->size, "%.*s", (int)tx_cut(v, strlen(v), f->size - 1), v);
    else
        *(int *)((char *)g + f->off) = atoi(v);
}
/* g's values become the global ones (after loading the settings, Settings OK) */
static void prof_base_take(const Cfg *g)
{
    for (int k = 0; k < NPK; k++)
    {
        free(g_pbase[k]);
        g_pbase[k] = pf_get(g, fidx(PROF_KEYS[k]));
    }
    g_pbase_gen++;
}
static void prof_base_set(int k, const char *v)
{
    free(g_pbase[k]);
    g_pbase[k] = xstrdup(v ? v : "");
    g_pbase_gen++;
}
/* the global values into g (what cfg_save writes, what Settings shows); the system prompt lives in the prompts */
static void prof_base_put(Cfg *g)
{
    if (!g_pbase_gen)
        return;
    for (int k = 0; k < NPK; k++)
        pf_set(g, fidx(PROF_KEYS[k]), g_pbase[k] ? g_pbase[k] : "");
    /* moved into prompts.json; kept in the settings while it could not be (so it is never lost) */
    snprintf(g->sys, sizeof g->sys, "%s", g_sys_legacy ? g_sys_legacy : "");
}
/* "|a|b|" lists: a plus the names of b it lacks, into out */
static void pf_union(char *out, size_t cap, const char *a, const char *b)
{
    snprintf(out, cap, "%s", a && *a ? a : "|");
    for (const char *p = b; p && *p;)
    {
        const char *e;
        char k[100];
        while (*p == '|')
            p++;
        if (!*p)
            break;
        e = strchr(p, '|');
        if (!e)
            e = p + strlen(p);
        if ((size_t)(e - p) < sizeof k - 3)
        {
            snprintf(k, sizeof k, "|%.*s|", (int)(e - p), p);
            if (!strstr(out, k) && strlen(out) + strlen(k) < cap)
                strcat(out, k + 1);
        }
        p = e;
    }
    if (!strcmp(out, "|"))
        out[0] = 0;
}

/* ---------- the prompt of a chat ---------- */
/* its name ("" = none); a chat that has not chosen yet gets the last one picked */
static const char *conv_prompt(Conv *c)
{
    if (!c)
        return G.sysname;
    if (!c->prompt)
        c->prompt = xstrdup(G.sysname);
    return c->prompt;
}
/* the one in use now: none while a ready-made action runs (Conv.bare), the chat's own after its answer */
static const char *conv_prompt_now(Conv *c) { return c && c->bare ? "" : conv_prompt(c); }
static SysPrompt *conv_preset(Conv *c)
{
    const char *nm = conv_prompt_now(c);
    int k = *nm ? sysp_find(nm) : -1;
    return k >= 0 ? &sysP[k] : NULL;
}
/* the tool set is the chat's own: picked for it, chosen by its prompt, or None for a ready-made action (the Tools button then changes only it) */
static int conv_owns_toolset(Conv *c)
{
    SysPrompt *p = c ? conv_preset(c) : NULL;
    return c && (c->tsov > 0 || c->bare || c->tooloff || (p && p->vals[PK_TOOLSET] && p->vals[PK_TOOLSET][0]));
}
/* G = the global values with c's prompt over them */
static void prompt_apply(Conv *c)
{
    SysPrompt *p = conv_preset(c);
    char lst[1024];
    if (!g_pbase_gen)
        return;
    AcquireSRWLockExclusive(&g_conn_lk);
    for (int k = 0; k < NPK; k++)
    {
        int fi = fidx(PROF_KEYS[k]);
        const char *bv = g_pbase[k] ? g_pbase[k] : "", *pv = p ? p->vals[k] : NULL;
        if (!strcmp(PROF_KEYS[k], "tooloff") || !strcmp(PROF_KEYS[k], "skillon"))
        {
            pf_union(lst, sizeof lst, bv, pv);
            pf_set(&G, fi, lst);
        }
        else
            pf_set(&G, fi, pv && *pv ? pv : bv);
    }
    if (c && c->tsov > 0)
        G.toolset = c->tsov - 1;
    else if (c && c->bare)
        G.toolset = 2; /* None */
    if (c && c->tooloff)
        pf_set(&G, fidx("tooloff"), c->tooloff);
    ReleaseSRWLockExclusive(&g_conn_lk);
    sys_txt_set(p ? p->text : "");
}
/* short label under the P glyph: the first word of the name, at most 6 characters */
static void prompt_badge(const char *nm, wchar_t *out, int cap)
{
    wchar_t *w = w_from(nm);
    int n = 0;
    while (w[n] && w[n] != L' ' && w[n] != L'/' && w[n] != L'+')
        n++;
    if (n > 6)
        _snwprintf(out, cap, L"%.5ls\x2026", w);
    else
        _snwprintf(out, cap, L"%.*ls", n, w);
    out[cap - 1] = 0;
    free(w);
}
static void prompt_btn_update(void)
{
    HWND b = B(IDC_PROMPTBTN);
    const char *nm;
    SysPrompt *p;
    wchar_t t[40], bd[16];
    char tip[400];
    if (!b)
        return;
    nm = conv_prompt_now(cur);
    p = conv_preset(cur);
    if (*nm)
    {
        prompt_badge(nm, bd, 16);
        _snwprintf(t, 40, L"P\t%ls", bd);
    }
    else
        _snwprintf(t, 40, L"P");
    t[39] = 0;
    SetWindowTextW(b, t);
    if (!*nm)
        snprintf(tip, sizeof tip, "Prompt: none (this chat sends no system prompt). Click to pick a saved prompt for this chat.");
    else if (!p)
        snprintf(tip, sizeof tip, "Prompt \"%.80s\" no longer exists: this chat sends no system prompt. Click to pick another.", nm);
    else
        snprintf(tip, sizeof tip, "Prompt: %.80s (tool set %s). Click to pick another saved prompt for this chat; Settings edits them.", nm,
                 toolset_name(G.toolset));
    main_tip(b, tip);
    InvalidateRect(b, NULL, FALSE);
}
/* bring G and the buttons in line with the shown chat's prompt: when the chat, its prompt, the saved prompts or the
   global values changed (or force). Not while a reply is worked on: its tool rounds keep the values they began with. */
static void prompt_sync(int force)
{
    static Conv *s_conv;
    static unsigned s_sig;
    unsigned h = 2166136261u;
    const char *nm;
    if (!g_pbase_gen || (busy && !force))
        return;
    nm = conv_prompt(cur);
    if (cur && !(busy && cur == genConv)) /* its reply is being written (Settings closed: force): that stays as it began */
        cur->bare = conv_act_bare(cur, cur->leaf);
    for (const char *q = nm; *q; q++)
        h = (h ^ (unsigned char)*q) * 16777619u;
    h = (h ^ (cur ? (unsigned)cur->tsov * 2 + (unsigned)cur->bare : 0u)) * 16777619u;
    for (const char *q = cur && cur->tooloff ? cur->tooloff : "-"; *q; q++)
        h = (h ^ (unsigned char)*q) * 16777619u;
    h = (h ^ g_sysp_gen) * 16777619u;
    h = (h ^ g_pbase_gen) * 16777619u;
    if (!force && s_conv == cur && s_sig == h)
        return;
    s_conv = cur;
    s_sig = h;
    prompt_apply(cur);
    prompt_btn_update();
    tools_btn_update();
    skills_btn_update();
}
/* at start, after load_all: the saved prompts, the move from one global prompt to prompts per chat, the global
   values; chats from before have their prompt pinned to the one in use, so nothing changes for them */
static char g_pm_note[200]; /* what the merge did, for the first status after start (update.h upd_after_models) */
/* the first start of a new version: its prompts (resource 3) into prompts.json, prompts_merge.h has the rules. The old
   file is kept as prompts.before-<version>.json. Not in developer builds: an eval's own prompts.json stays as given. */
static void prompts_ship_merge(void)
{
#ifndef LLAMAC_TOOLTEST
    wchar_t p[MAX_PATH], rp[MAX_PATH], bn[80], bp[MAX_PATH];
    HRSRC h = FindResourceW(NULL, MAKEINTRESOURCEW(3), MAKEINTRESOURCEW(10)); /* RT_RCDATA */
    HGLOBAL m = h ? LoadResource(NULL, h) : NULL;
    const char *d = m ? (const char *)LockResource(m) : NULL;
    size_t n = 0;
    char *user, *old, *txt, *rec = NULL, *ship, *ver;
    PmRes r;
    if (!d || g_sysp_bad)
        return;
    ship = (char *)malloc((size_t)SizeofResource(NULL, h) + 1);
    if (!ship)
        return;
    memcpy(ship, d, SizeofResource(NULL, h));
    ship[SizeofResource(NULL, h)] = 0;
    data_path(L"prompts.json", p);
    data_path(L"prompts.shipped.json", rp);
    user = (char *)read_file(p, &n);
    old = (char *)read_file(rp, &n);
    ver = u_from(LLAMAC_VERSION);
    txt = pm_merge(user, ship, old, ver, &rec, &r);
    if (txt)
    {
        _snwprintf(bn, 80, L"prompts.before-%ls.json", LLAMAC_VERSION);
        bn[79] = 0;
        data_path(bn, bp);
        if (!CopyFileW(p, bp, FALSE) || !write_atomic(p, txt, strlen(txt)))
        { /* nothing changed: tried again at the next start */
            free(rec);
            rec = NULL;
        }
        else
        {
            snprintf(g_pm_note, sizeof g_pm_note, "Prompts updated: %d replaced, %d new", r.replaced, r.added);
            if (r.versions)
                snprintf(g_pm_note + strlen(g_pm_note), sizeof g_pm_note - strlen(g_pm_note),
                         ", %d added as \"[v%s] ...\" next to the ones you changed", r.versions, ver);
            sysp_load();
        }
    }
    if (rec)
        write_atomic(rp, rec, strlen(rec));
    free(rec);
    free(txt);
    free(user);
    free(old);
    free(ship);
    free(ver);
#endif
}
static char g_pin_sys[sizeof G.sysname]; /* the prompt chats without one get pinned to (conv_ui.h chats_take) */
static void prompts_init(void)
{
    int save = 0, stored = 1;
    sysp_load();
    if (G.sys[0])
    { /* settings of a version with one global system prompt: keep its text as a saved prompt (unless one has it).
         The file is written only when it was read: an unreadable prompts.json (hand-edit typo) is never replaced. */
        int k = G.sysname[0] ? sysp_find(G.sysname) : -1;
        if (k < 0 || !sysp_text_eq(sysP[k].text, G.sys))
        {
            k = -1;
            for (int i = 0; i < nSysP && k < 0; i++)
                if (sysp_text_eq(sysP[i].text, G.sys))
                    k = i;
        }
        if (k < 0)
        {
            char nm[80] = "My prompt";
            wchar_t p[MAX_PATH], bak[MAX_PATH + 8];
            for (int i = 2; sysp_find(nm) >= 0; i++)
                snprintf(nm, sizeof nm, "My prompt %d", i);
            k = sysp_add(nm, G.sys);
            data_path(L"prompts.json", p);
            swprintf(bak, sizeof bak / sizeof *bak, L"%s.bak", p);
            if (!g_sysp_bad && GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES)
                CopyFileW(p, bak, FALSE); /* the list as it was before the move */
            stored = k >= 0 && !g_sysp_bad && sysp_save();
        }
        if (k >= 0)
            snprintf(G.sysname, sizeof G.sysname, "%s", sysP[k].name);
        if (stored)
            save = 1;
        else
            g_sys_legacy = xstrdup(G.sys); /* used this session; the settings keep it until the move succeeds */
    }
    else if (!g_sysp_bad && G.sysname[0] && sysp_find(G.sysname) < 0)
        G.sysname[0] = 0; /* names no saved prompt (none was sent before the move): new chats start without one */
    if (stored) /* after the move above: it finds the old global prompt by its text */
        prompts_ship_merge();
#ifndef LLAMAC_TOOLTEST
    if (g_sysp_bad)
        sysp_bad_msg(NULL);
#endif
    prof_base_take(&G);
    snprintf(g_pin_sys, sizeof g_pin_sys, "%s", G.sysname); /* the same pin for chats the loader adds later */
    for (int i = 0; i < nconv; i++)
        if (!convs[i]->prompt)
        { /* saved now: a pin kept only in memory would follow the next pick after a restart */
            convs[i]->prompt = xstrdup(G.sysname);
            convs[i]->dirty = 1;
        }
    if (save)
        cfg_save(); /* "sys" is now kept in prompts.json */
    prompt_apply(cur);
}
/* the Prompt button in the input box: pick the saved prompt of the shown chat */
static void act_prompt(void)
{
    HWND b = B(IDC_PROMPTBTN);
    HMENU m;
    RECT br;
    int cmd;
    const char *now;
    char name[80], st[300];
    if (!cur)
        return;
    if (busy)
    {
        set_status("Pick the prompt when the reply has finished.");
        return;
    }
    now = conv_prompt_now(cur);
    m = CreatePopupMenu();
    for (int i = 0; i < nSysP; i++)
    {
        wchar_t *w = w_from(sysP[i].name);
        AppendMenuW(m, MF_STRING | (!_stricmp(now, sysP[i].name) ? MF_CHECKED : 0), 100 + i, w);
        free(w);
    }
    if (nSysP)
        AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING | (!*now ? MF_CHECKED : 0), 2, L"No prompt");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, 1, L"Edit prompts in Settings ...");
    GetWindowRect(b, &br);
    cmd = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, br.left, br.top - 2, 0, owner_wnd(), NULL);
    DestroyMenu(m);
    if (cmd == 1)
    {
        PostMessageW(hMain, WM_COMMAND, IDC_SET, 0); /* lParam 0: Settings directly */
        return;
    }
    if (cmd == 2)
        name[0] = 0;
    else if (cmd >= 100 && cmd < 100 + nSysP)
        snprintf(name, sizeof name, "%s", sysP[cmd - 100].name);
    else
        return;
    if (!strcmp(now, name))
        return;
    setstr(&cur->prompt, name);
    cur->tsov = 0; /* a tool set or tool ticks picked for the old prompt do not carry over */
    cur->act = 0;  /* nor does "no tools" of a ready-made action */
    free(cur->tooloff);
    cur->tooloff = NULL;
    cur->dirty = 1;
    snprintf(G.sysname, sizeof G.sysname, "%s", name); /* new chats start with it */
    cfg_save();
    prompt_sync(1);
    snprintf(st, sizeof st, "%s%.80s for this chat (tool set %s).%s", *name ? "Prompt: " : "", *name ? name : "No prompt",
             toolset_name(G.toolset),
             cur->leaf != cur->root ? " The next reply reads the whole chat again (its system message changed)." : "");
    set_status(st);
}

#endif /* LLAMAC_PRESETS_H */
