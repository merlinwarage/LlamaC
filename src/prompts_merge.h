/* prompts_merge.h - new versions of the shipped prompts into the user's prompts.json (portable; presets.h
   prompts_ship_merge is the file side).
   The updater replaces llamac.exe and README.md only, also the one in versions already out there. So the exe carries the
   shipped list (res\llamac.rc, resource 3 = dist\data\prompts.json) and merges it when it first starts:
   - a prompt the user did not change is replaced in place, a new one is added at the end;
   - one the user changed stays, and the new version is added after it as "[v5.10.0] Name";
   - prompts of the user's own, and prompts no longer shipped, are never touched;
   - a shipped prompt the user deleted does not come back.
   "Did not change" = its content is what was shipped before: the record of the last merge (prompts.shipped.json, name ->
   hash) or, without one, PM_BEFORE, every version shipped before the merge existed. PM_BEFORE is complete: never add to it. */
#ifndef LLAMAC_PROMPTS_MERGE_H
#define LLAMAC_PROMPTS_MERGE_H

/* what a prompt stores besides name and text: presets.h PROF_KEYS */
static const char *const PM_KEYS[] = {"remind", "toolset", "temp", "top_k", "top_p", "min_p", "rbud", "kwargs", "tooloff", "skillon", NULL};
#define PM_HASH 17
typedef struct
{
    int replaced, added, versions; /* unchanged ones replaced, new names added, "[v...] Name" added */
} PmRes;
static const char *const PM_BEFORE[][2] = {
    {"Agentic", "01dc8971246e5cd0"},
    {"Audit", "644769760cc66eb5"},
    {"Brainstorming", "0256ba3a94c36bc1"},
    {"Brainstorming", "97350de678ca7af4"},
    {"Brainstorming", "b30d72189fa32fb6"},
    {"Code review", "0906f7d22b75ad82"},
    {"Code review", "23db70beafd7d282"},
    {"Code review", "b2947390a25a2396"},
    {"Codebase Ideas", "1edd012795245f91"},
    {"Coding", "a4315aee2e7f5624"},
    {"Coding", "d29e3b883892b8a3"},
    {"Coding + Kanban", "bdd376ee3906916a"},
    {"Coding + Kanban", "fea31948fbff68a8"},
    {"Coding + Working Rules OFF", "c83cfe919fe173e7"},
    {"Coding + Working Rules OFF", "e4dfd1527dd2c643"},
    {"Coding + Working Rules ON", "4483b2497ead3f3c"},
    {"Coding + Working Rules ON", "9b7ec9392fcbdfc2"},
    {"Concise answers", "32a1fced344a7d62"},
    {"Concise answers", "9f02c736d7e982f2"},
    {"Data analyst", "08bf2ac056cd05ce"},
    {"Data analyst", "916e8093c67043d3"},
    {"Data analyst", "9e1e3d2c55e860bf"},
    {"Debugging", "0276d7d9b91b0f7f"},
    {"Debugging", "ce6a37edf64e0897"},
    {"Debugging", "d14d6f96975b838e"},
    {"Default", "11ec99cfa6e6f58a"},
    {"Default", "c9d5becb11b95811"},
    {"Default", "e0819b9d25718b74"},
    {"Default", "f192dc8449dabc39"},
    {"Email / business", "2bab097a55ce7613"},
    {"Email / business", "8d1315534da5f1c3"},
    {"Explain / tutor", "0b11fb336b87f93a"},
    {"Explain / tutor", "cf63d3240e6d93aa"},
    {"Explain / tutor", "eff376e42f4be409"},
    {"Magyar", "8faab8250e627d97"},
    {"Proactive Implementation", "3e2a43a1ff73fc2b"},
    {"Prompt engineer", "122dbf9d4ff461bb"},
    {"Prompt engineer", "8c8361d09ddaa085"},
    {"Shell / sysadmin", "0ba0c5e93a664a40"},
    {"Shell / sysadmin", "31699b03dc21df40"},
    {"Shell / sysadmin", "8408dc8dbe2e6856"},
    {"Shell / sysadmin", "ad189c3734e0324c"},
    {"Split Code", "0c0e7a904f55fcf4"},
    {"Split Code", "13eaa41b4ff663d9"},
    {"Summarizer", "9834f3cd30cd6bb8"},
    {"Summarizer", "e805d74151bf86b5"},
    {"Technical writer", "4ce562bd49adb280"},
    {"Technical writer", "650bc1b25f9490c9"},
    {"Translator HU/EN", "3680dff191289e4b"},
    {"Translator HU/EN", "3ef447240e315def"},
    {"Writing editor", "0e0a05b341c5fc78"},
    {"Writing editor", "85a3c41dbcb1f89b"},
    {NULL, NULL}};

/* what the prompt sends, as a hash: text (without CRs and trailing white space, which an edit box changes) and the
   stored values that are not empty; not its name */
static void pm_hash(J *p, char *hex)
{
    SB s = {0};
    char full[65], nb[40];
    const char *t = j_str(j_get(p, "text"));
    for (; t && *t; t++)
        if (*t != '\r')
            sb_putc(&s, *t);
    while (s.n && strchr(" \t\n", s.p[s.n - 1]))
        s.n--;
    for (int i = 0; PM_KEYS[i]; i++)
    {
        J *v = j_get(p, PM_KEYS[i]);
        char *c;
        if (v && v->t == J_NUM)
            fmt_num(nb, v->num);
        c = xstrdup(v && v->t == J_NUM ? nb : j_str(v) ? j_str(v) : "");
        if (!strcmp(PM_KEYS[i], "tooloff"))
            tooloff_migrate(c); /* as sysp_load does */
        if (*c)
        {
            sb_putc(&s, 1);
            sb_puts(&s, PM_KEYS[i]);
            sb_putc(&s, 2);
            sb_puts(&s, c);
        }
        free(c);
    }
    sha256_buf((const unsigned char *)(s.p ? s.p : ""), s.n, full);
    memcpy(hex, full, PM_HASH - 1);
    hex[PM_HASH - 1] = 0;
    free(s.p);
}
static int pm_before(const char *name, const char *hex)
{
    for (int i = 0; PM_BEFORE[i][0]; i++)
        if (!strcmp(PM_BEFORE[i][0], name) && !strcmp(PM_BEFORE[i][1], hex))
            return 1;
    return 0;
}
static void pm_write(SB *o, J *v)
{
    char nb[40];
    int n = 0;
    switch (v->t)
    {
    case J_STR:
        sb_json(o, v->str);
        break;
    case J_NUM:
        fmt_num(nb, v->num);
        sb_puts(o, nb);
        break;
    case J_BOOL:
        sb_puts(o, v->num ? "true" : "false");
        break;
    case J_ARR:
    case J_OBJ:
        sb_putc(o, v->t == J_ARR ? '[' : '{');
        for (J *c = v->child; c; c = c->next)
        {
            if (n++)
                sb_puts(o, ", ");
            if (v->t == J_OBJ)
            {
                sb_json(o, c->key ? c->key : "");
                sb_puts(o, ": ");
            }
            pm_write(o, c);
        }
        sb_putc(o, v->t == J_ARR ? ']' : '}');
        break;
    default:
        sb_puts(o, "null");
    }
}
static J *pm_find(J *list, const char *name)
{
    for (J *c = list ? list->child : NULL; c; c = c->next)
        if (j_str(j_get(c, "name")) && !_stricmp(j_str(j_get(c, "name")), name))
            return c;
    return NULL;
}
static J *pm_parse(const char *s, JT t) /* NULL unless it is a value of type t; a UTF-8 BOM is skipped */
{
    J *j;
    if (!s)
        return NULL;
    if (!strncmp(s, "\xEF\xBB\xBF", 3))
        s += 3;
    j = json_parse(s);
    if (j && j->t != t)
    {
        j_free(j);
        j = NULL;
    }
    return j;
}
/* user = the text of prompts.json (NULL or blank: no file, then nothing is added), ship = the shipped list, rec = the
   record of the last merge or NULL, ver = "5.10.0". Returns the new text of prompts.json, NULL = leave the file as it
   is. *recout = the record to save when the file is written (or needs no change), NULL = nothing to save: already
   merged, or a list that cannot be read. */
static char *pm_merge(const char *user, const char *ship, const char *rec, const char *ver, char **recout, PmRes *r)
{
    J *u = NULL, *s = pm_parse(ship, J_ARR), *old = pm_parse(rec, J_OBJ), *names = j_get(old, "prompts");
    SB out = {0}, ro = {0}, all = {0};
    char hex[PM_HASH], list[65];
    const char *w = user;
    int blank, n = 0;
    memset(r, 0, sizeof *r);
    *recout = NULL;
    if (w && !strncmp(w, "\xEF\xBB\xBF", 3))
        w += 3;
    while (w && (*w == ' ' || *w == '\t' || *w == '\r' || *w == '\n'))
        w++;
    blank = !w || !*w;
    if (!s || !s->child || (!blank && (u = pm_parse(user, J_ARR)) == NULL))
        goto done;
    for (J *p = s->child; p; p = p->next)
    {
        pm_hash(p, hex);
        sb_puts(&all, j_str(j_get(p, "name")) ? j_str(j_get(p, "name")) : "");
        sb_puts(&all, hex);
    }
    sha256_buf((const unsigned char *)all.p, all.n, list);
    if (j_str(j_get(old, "list")) && !strcmp(j_str(j_get(old, "list")), list))
        goto done; /* this list is merged already: every other start */
    sb_puts(&ro, "{\"list\": ");
    sb_json(&ro, list);
    sb_puts(&ro, ", \"prompts\": {");
    for (J *c = names ? names->child : NULL; c; c = c->next) /* shipped once, not any more: still known */
        if (c->key && j_str(c) && !pm_find(s, c->key))
        {
            sb_puts(&ro, n++ ? ", " : "");
            sb_json(&ro, c->key);
            sb_puts(&ro, ": ");
            sb_json(&ro, c->str);
        }
    for (J *p = s->child, *next; p; p = next)
    {
        const char *nm = j_str(j_get(p, "name")), *was;
        char uh[PM_HASH], vn[80];
        J *m;
        next = p->next;
        if (!nm || !*nm)
            continue;
        pm_hash(p, hex);
        was = j_str(j_get(names, nm));
        sb_puts(&ro, n++ ? ", " : "");
        sb_json(&ro, nm);
        sb_puts(&ro, ": ");
        sb_json(&ro, hex);
        if (blank)
            continue;
        m = pm_find(u, nm);
        if (m)
            pm_hash(m, uh);
        if (m ? !strcmp(uh, hex) : was != NULL)
            continue; /* the same already, or deleted by the user since the last merge */
        if (m && (was ? !strcmp(uh, was) : pm_before(nm, uh)))
        { /* as it was shipped: the new one takes its place */
            J tmp = *m;
            J *mn = m->next;
            *m = *p;
            m->next = mn;
            tmp.next = NULL;
            *p = tmp; /* freed with the shipped list */
            p->next = next;
            r->replaced++;
            continue;
        }
        if (m)
        { /* changed by the user: the new version goes after it, once, and only when there is something new */
            J *q;
            snprintf(vn, sizeof vn, "[v%s] %s", ver, nm);
            if ((was ? !strcmp(was, hex) : pm_before(nm, hex)) || pm_find(u, vn))
                continue;
            q = (J *)calloc(1, sizeof *q);
            if (!q)
                continue;
            *q = *p;
            q->next = m->next;
            m->next = q;
            memset(p, 0, sizeof *p); /* its content moved to q */
            p->next = next;
            q = j_get(q, "name");
            free(q->str);
            q->str = xstrdup(vn);
            r->versions++;
            continue;
        }
        { /* new */
            J *q = (J *)calloc(1, sizeof *q), **at = &u->child;
            if (!q)
                continue;
            *q = *p;
            q->next = NULL;
            memset(p, 0, sizeof *p);
            p->next = next;
            while (*at)
                at = &(*at)->next;
            *at = q;
            r->added++;
        }
    }
    sb_puts(&ro, "}}\n");
    *recout = ro.p;
    ro.p = NULL;
    if (r->replaced + r->added + r->versions)
    {
        sb_puts(&out, "[\n");
        for (J *c = u->child; c; c = c->next)
        {
            sb_puts(&out, "  ");
            pm_write(&out, c);
            sb_puts(&out, c->next ? ",\n" : "\n");
        }
        sb_puts(&out, "]\n");
    }
done:
    free(all.p);
    free(ro.p);
    j_free(u);
    j_free(s);
    j_free(old);
    return out.p;
}

#endif /* LLAMAC_PROMPTS_MERGE_H */
