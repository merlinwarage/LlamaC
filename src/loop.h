/* loop.h - LlamaC Loop, portable part: a long task continues in fresh sessions (new chats).
   Near the context limit the working model writes handoff notes (in its own context, so the server's prompt cache is
   reused), then a new chat starts with one system note. What must not drift is NOT left to the model's summary: the
   user's messages are carried verbatim, the latest update_plan checklist, the files touched and the recent commands
   come from the tool log. The note is the content of a ROLE_SYS node with loop = 1 (merged into the system message by
   request.h); the user's messages are in its `reasoning` field. The next handoff reads both back (loop_scan).
   The UI side (trigger, nudges, new chat) is loop_ui.h. */
#ifndef LLAMAC_LOOP_H
#define LLAMAC_LOOP_H

#define LOOP_MAX_USER 12000 /* bytes of the user's messages carried over (first one and the latest kept) */
#define LOOP_MAX_ATT 4000   /* bytes of one text attachment of a user message */
#define LOOP_MAX_FILES 60
#define LOOP_MAX_CMDS 8
#define LOOP_MAX_PLAN 40
#define LOOP_MAX_NOTES 12000 /* bytes of the model's handoff notes */
#define LOOP_H_PLAN "## Plan"
#define LOOP_H_FILES "## Files touched"
#define LOOP_H_CMDS "## Recent commands"
#define LOOP_H_NOTES "## Handoff notes"
#define LOOP_H_SAVED "## Saved notes"
#define LOOP_H_RECORD "## Exact record" /* compression summary: loop_record */
#define LOOP_COPIED " (copied from "

enum
{
    LF_READ = 1,
    LF_WRITE = 2,
    LF_EDIT = 4,
    LF_DEL = 8,
    LF_MOVEFROM = 16,
    LF_MOVETO = 32
};
static const char *const LOOP_OPS[] = {"read", "written", "edited", "deleted", "moved away", "moved here"};
typedef struct
{
    char st; /* ' ' pending, '~' in progress, 'x' done */
    char *text;
} LoopItem;
typedef struct
{
    char *path;
    unsigned ops;
    char *src;   /* copy_lines into this file: "a.html lines 12-179, 283-300" (NULL: none) */
    char *lfrom; /* source of the last copy, and its last line: a following range is merged into it */
    int lend;
} LoopFile;
typedef struct
{
    LoopItem plan[LOOP_MAX_PLAN];
    int nplan, have_plan;
    LoopFile files[LOOP_MAX_FILES];
    int nfiles;
    char *cmds[LOOP_MAX_CMDS];
    int ncmds;
    SB users; /* the user's messages, "### Message k" blocks */
    int nusers;
    int saves; /* tool calls that saved something: write / edit / copy / delete / move, create_directory, run_command, save_note */
    SB notes;  /* save_note entries: "- first line\n  further lines\n" (indented, so a "## " inside cannot end the section) */
    int nnotes;
} LoopState;

static const char *LOOP_HANDOFF =
    "[LlamaC Loop] The context window is nearly full, so this session ends here. The task continues in a fresh session that "
    "will NOT see this conversation. It gets automatically: the user's messages, your latest update_plan checklist, your "
    "save_note notes, the list of files touched and the recent commands. Everything else must be in your notes. Do not "
    "call any tools now. Write "
    "handoff notes for your successor with exactly these sections:\n"
    "## Status\nWhat is finished and what is in progress - exactly where you stopped, including half-done edits.\n"
    "## Next steps\nThe very next action first, concretely (file, function, command).\n"
    "## Decisions\nOne line each, the rule with its reason: \"do not X because Y\", \"use only X because Y\"; approaches that "
    "failed with how they failed. Keep the earlier sessions' decisions that still hold.\n"
    "## Already used\nWhat the finished work contains that later steps must stay consistent with or must not repeat: names, "
    "values, choices, interfaces (list them all, briefly).\n"
    "## Findings\nFacts learned that are not obvious from the files: causes, how things work, results of builds and tests, exact error messages. "
    "Tag each: [VERIFIED: how - command, test or what you saw], [UNCHECKED] or [HYPOTHESIS]. Never state a guess as a fact; "
    "keep a tag from the previous notes unless you checked it this session.\n"
    "Be exact with paths, names and numbers; keep every not, only, before, unless and because. Dense bullet points, at most "
    "%d words. Do not repeat the user's request, nor what your saved notes, the checklist, the files touched or the commands "
    "already say: refer to a saved note in a few words instead.";
/* tags and rule+reason (2026-12-12): the model-written sections are rewritten every session, so a guess could become a
   fact ("might be a race" -> "race") and a rule could lose the reason that keeps it from being broken later.
   Order: the short, most used sections first - an over-long reply is cut at the end (LOOP_MAX_NOTES; never seen in a
   13-session chat, the word limit keeps it well under). No repeats of the carried sections: they come word for word
   anyway, a paraphrase only costs tokens and can drift from them. */
/* measured: "re-read the files you will change" made every session start with a 400-line read of the source file, and
   a model that then read on had no room left to write - sessions saved nothing. Hence: check cheaply. */
static const char *LOOP_CONTINUE =
    "[LlamaC Loop] Session %d. Continue the task from the handoff note in the system message. Check the state cheaply "
    "first: the plan and the notes say what is done; use list_directory, and read only the lines your next step needs "
    "(offset/limit) - not whole files; to verify a copy, use compare_lines with the ranges in Files touched. Then do the "
    "next step and save its result at once. Keep the checklist current "
    "with update_plan. When everything is done, mark every item done and give the final answer.";
static const char *LOOP_STALL =
    "\n\nWarning: the previous session filled its context by reading and saved nothing. Read at most about %d lines at "
    "a time and save each result right after reading it (a file, or save_note).";
/* in the system message of every request while the loop is on (request.h g_loop_txt): without it a model read a
   59 KB file part by part "to have everything" before writing anything, and lost it all at the handoff */
static const char *LOOP_SYS_FMT =
    "LlamaC Loop is on: when the context (%d tokens) fills up, this task continues in a fresh session that sees only "
    "your handoff notes, the user's messages, your update_plan checklist and the list of files touched - not this "
    "conversation. So keep an update_plan checklist with exact positions (for example \"copy lines 401-600\"), and work "
    "in small steps that save their result at once: read at most about %d lines, then save what you got from them - "
    "write the file (copy_lines copies line ranges exactly, if you have it), or save_note for findings, sources and "
    "conclusions - and go on. What you have only read is lost at a handoff. To check that copied text is exact, use "
    "compare_lines (if you have it): one call per file, or one for all parts of a split, instead of reading both sides.";
/* appended to a tool result when much has been read since the last save (loop_ui.h loop_tool_result) */
static const char *LOOP_UNSAVED =
    "\n\n[LlamaC Loop: about %d KB read since your last save. Save your results now (write the output file, or "
    "save_note for findings) before reading more - unsaved reading is lost at the handoff.]";
static const char *LOOP_NUDGE =
    "[LlamaC Loop] The plan still has open items (next: \"%s\"). Continue working on them. If they are already done, call "
    "update_plan and mark them done; if you are blocked, say why.";

static void loop_free(LoopState *st)
{
    for (int i = 0; i < st->nplan; i++)
        free(st->plan[i].text);
    for (int i = 0; i < st->nfiles; i++)
    {
        free(st->files[i].path);
        free(st->files[i].src);
        free(st->files[i].lfrom);
    }
    for (int i = 0; i < st->ncmds; i++)
        free(st->cmds[i]);
    free(st->users.p);
    free(st->notes.p);
    memset(st, 0, sizeof *st);
}
/* one save_note entry. Notes are only ever appended: there was a replace=true ("condense all earlier notes into this
   one"), dropped 2026-12-12 - older notes are shown by their first line only, so a model condensing them wiped text it
   had not seen, and the archive (xnotes) with it. The headline view bounds the size instead. An old call with
   replace in a chat is read as a plain note. */
static void loop_note(LoopState *st, const char *t)
{
    const char *s = t;
    while (*s == ' ' || *s == '\r' || *s == '\n' || *s == '\t')
        s++;
    if (!*s)
        return;
    sb_puts(&st->notes, "- ");
    for (; *s; s++)
    {
        if (*s == '\r')
            continue;
        if (*s == '\n')
        {
            while (s[1] == '\r' || s[1] == '\n')
                s++; /* blank lines go: every line of an entry is indented */
            if (!s[1])
                break;
            sb_puts(&st->notes, "\n  ");
            continue;
        }
        sb_putc(&st->notes, *s);
    }
    while (st->notes.n && (st->notes.p[st->notes.n - 1] == ' ' || st->notes.p[st->notes.n - 1] == '\n'))
        st->notes.n--;
    sb_putc(&st->notes, '\n');
    st->nnotes++;
}
/* saved notes in the format above: the number of entries, and entry k (1-based) with its "- " and indents */
static int loop_note_count(const char *a)
{
    int n = 0;
    for (const char *s = a; s && *s;)
    {
        n += s[0] == '-' && s[1] == ' ';
        s = strchr(s, '\n');
        if (s)
            s++;
    }
    return n;
}
static int loop_note_span(const char *a, int k, const char **b, size_t *len)
{
    int i = 0;
    for (const char *s = a; s && *s;)
    {
        if (s[0] == '-' && s[1] == ' ')
        {
            const char *e = s;
            for (;;)
            { /* the entry ends before the next line that is not indented */
                e = strchr(e, '\n');
                if (!e)
                {
                    e = s + strlen(s);
                    break;
                }
                e++;
                if (!(e[0] == ' ' && e[1] == ' '))
                    break;
            }
            if (++i == k)
            {
                *b = s;
                *len = (size_t)(e - s);
                return 1;
            }
            s = e;
            continue;
        }
        s = strchr(s, '\n');
        if (s)
            s++;
    }
    return 0;
}
/* entry k as the model wrote it (without "- " and the indents); NULL = no such entry */
static char *loop_note_text(const char *a, int k)
{
    const char *b;
    size_t n;
    SB o = {0};
    if (!loop_note_span(a, k, &b, &n))
        return NULL;
    for (size_t i = 2; i < n; i++)
    {
        if (b[i] == '\n' && i + 2 < n && b[i + 1] == ' ' && b[i + 2] == ' ')
        {
            sb_putc(&o, '\n');
            i += 2;
            continue;
        }
        if (b[i] == '\n' && i + 1 == n)
            break;
        sb_putc(&o, b[i]);
    }
    return o.p ? o.p : xstrdup("");
}
/* one line, at most `cap` bytes (UTF-8 safe), control characters as spaces */
static char *loop_line(const char *s, size_t n, size_t cap)
{
    SB o = {0};
    while (n && (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n'))
        s++, n--;
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n'))
        n--;
    n = tx_cut(s, n, cap);
    for (size_t i = 0; i < n; i++)
        sb_putc(&o, (unsigned char)s[i] < 0x20 ? ' ' : s[i]);
    return o.p ? o.p : xstrdup("");
}
static void loop_plan_clear(LoopState *st)
{
    for (int i = 0; i < st->nplan; i++)
        free(st->plan[i].text);
    st->nplan = 0;
}
static void loop_plan_add(LoopState *st, char s, const char *text, size_t n)
{
    if (st->nplan >= LOOP_MAX_PLAN)
        return;
    char *t = loop_line(text, n, 300);
    if (!*t)
    {
        free(t);
        return;
    }
    st->plan[st->nplan].st = s;
    st->plan[st->nplan].text = t;
    st->nplan++;
    st->have_plan = 1;
}
static LoopFile *loop_file(LoopState *st, const char *path, unsigned op)
{
    char *p;
    int i;
    if (!path || !*path)
        return NULL;
    p = loop_line(path, strlen(path), 400);
    for (i = 0; i < st->nfiles; i++)
        if (!strcmp(st->files[i].path, p))
            break;
    if (i < st->nfiles)
    { /* touched again: move it to the end (the list keeps the most recent) */
        LoopFile f = st->files[i];
        free(p);
        f.ops |= op;
        memmove(&st->files[i], &st->files[i + 1], (size_t)(st->nfiles - i - 1) * sizeof(LoopFile));
        st->files[st->nfiles - 1] = f;
        return &st->files[st->nfiles - 1];
    }
    if (st->nfiles == LOOP_MAX_FILES)
    {
        free(st->files[0].path);
        free(st->files[0].src);
        free(st->files[0].lfrom);
        memmove(&st->files[0], &st->files[1], (size_t)(LOOP_MAX_FILES - 1) * sizeof(LoopFile));
        st->nfiles--;
    }
    memset(&st->files[st->nfiles], 0, sizeof(LoopFile));
    st->files[st->nfiles].path = p;
    st->files[st->nfiles].ops = op;
    return &st->files[st->nfiles++];
}
/* one copy_lines call into f: "from lines s-e", a range that continues the previous one is merged into it */
static void loop_copied(LoopFile *f, const char *from, int s, int e, int append)
{
    SB o = {0};
    char *fr;
    if (!f || !from || !*from || s < 1 || e < s)
        return;
    fr = loop_line(from, strlen(from), 300);
    if (!append)
    {
        free(f->src);
        f->src = NULL;
        free(f->lfrom);
        f->lfrom = NULL;
    }
    if (f->src && f->lfrom && !strcmp(f->lfrom, fr) && f->lend + 1 == s && !strstr(f->src, "; more"))
    { /* "a lines 12-179" + 180-200 -> "a lines 12-200": rewrite the last number */
        char *d = strrchr(f->src, '-');
        if (d)
        {
            sb_add(&o, f->src, (size_t)(d + 1 - f->src));
            sb_printf(&o, "%d", e);
        }
        else
            sb_puts(&o, f->src);
    }
    else if (f->src && strlen(f->src) < 400)
    {
        sb_puts(&o, f->src);
        if (f->lfrom && !strcmp(f->lfrom, fr))
            sb_printf(&o, ", %d-%d", s, e);
        else
            sb_printf(&o, "; %s lines %d-%d", fr, s, e);
    }
    else if (f->src)
    {
        sb_puts(&o, f->src);
        if (!strstr(f->src, "; more"))
            sb_puts(&o, "; more");
    }
    else
        sb_printf(&o, "%s lines %d-%d", fr, s, e);
    free(f->src);
    f->src = o.p;
    free(f->lfrom);
    f->lfrom = fr;
    f->lend = e;
}
static void loop_cmd(LoopState *st, const char *cmd, size_t n)
{
    char *c = loop_line(cmd, n, 240);
    if (!*c)
    {
        free(c);
        return;
    }
    for (int i = 0; i < st->ncmds; i++)
        if (!strcmp(st->cmds[i], c))
        { /* repeated (a build run again): move it to the end */
            free(st->cmds[i]);
            memmove(&st->cmds[i], &st->cmds[i + 1], (size_t)(st->ncmds - i - 1) * sizeof(char *));
            st->ncmds--;
            break;
        }
    if (st->ncmds == LOOP_MAX_CMDS)
    {
        free(st->cmds[0]);
        memmove(&st->cmds[0], &st->cmds[1], (size_t)(LOOP_MAX_CMDS - 1) * sizeof(char *));
        st->ncmds--;
    }
    st->cmds[st->ncmds++] = c;
}
/* the arguments of one tool call (OpenAI: a JSON string; some servers send an object) */
static void loop_call(LoopState *st, const char *name, J *args)
{
    if (!name || !args || args->t != J_OBJ)
        return;
    if (!strcmp(name, "update_plan"))
    {
        J *items = j_get(args, "items");
        if (!items || items->t != J_ARR)
            return;
        loop_plan_clear(st);
        st->have_plan = 1;
        for (J *e = items->child; e; e = e->next)
        {
            const char *s = j_str(j_get(e, "status")), *t = j_str(j_get(e, "text"));
            if (t)
                loop_plan_add(st, s && !strcmp(s, "done") ? 'x' : s && !strcmp(s, "in_progress") ? '~'
                                                                                                    : ' ',
                              t, strlen(t));
        }
    }
    else if (!strcmp(name, "read_file") || !strcmp(name, "summarize_file"))
        loop_file(st, j_str(j_get(args, "path")), LF_READ);
    if (!strcmp(name, "write_file") || !strcmp(name, "edit_file") || !strcmp(name, "multi_edit") || !strcmp(name, "delete_file") ||
        !strcmp(name, "move_path") || !strcmp(name, "create_directory") || !strcmp(name, "run_command") ||
        !strcmp(name, "copy_lines") || !strcmp(name, "save_note"))
        st->saves++;
    if (!strcmp(name, "save_note"))
    {
        const char *t = j_str(j_get(args, "text"));
        if (t)
            loop_note(st, t);
    }
    else if (!strcmp(name, "copy_lines"))
    {
        J *ap = j_get(args, "append");
        loop_file(st, j_str(j_get(args, "from")), LF_READ);
        loop_copied(loop_file(st, j_str(j_get(args, "to")), LF_WRITE), j_str(j_get(args, "from")), (int)j_num(j_get(args, "start"), 0),
                    (int)j_num(j_get(args, "end"), 0), !ap || ap->num != 0);
    }
    else if (!strcmp(name, "write_file"))
        loop_file(st, j_str(j_get(args, "path")), LF_WRITE);
    else if (!strcmp(name, "edit_file") || !strcmp(name, "multi_edit"))
        loop_file(st, j_str(j_get(args, "path")), LF_EDIT);
    else if (!strcmp(name, "delete_file"))
        loop_file(st, j_str(j_get(args, "path")), LF_DEL);
    else if (!strcmp(name, "move_path"))
    {
        loop_file(st, j_str(j_get(args, "from")), LF_MOVEFROM);
        loop_file(st, j_str(j_get(args, "to")), LF_MOVETO);
    }
    else if (!strcmp(name, "run_command"))
    {
        const char *c = j_str(j_get(args, "command"));
        if (c)
            loop_cmd(st, c, strlen(c));
    }
}
static void loop_tcalls(LoopState *st, const char *tcalls)
{
    J *a = json_parse(tcalls);
    if (a && a->t == J_ARR)
        for (J *e = a->child; e; e = e->next)
        {
            J *f = j_get(e, "function"), *ar = j_get(f, "arguments");
            const char *nm = j_str(j_get(f, "name"));
            if (ar && ar->t == J_STR)
            {
                J *o = json_parse(ar->str);
                loop_call(st, nm, o);
                j_free(o);
            }
            else
                loop_call(st, nm, ar);
        }
    j_free(a);
}
/* body of the section whose heading line starts with `head` ("" when missing); ends at the next "## " line */
static const char *loop_sec(const char *doc, const char *head, size_t *len)
{
    size_t hl = strlen(head);
    const char *p = doc, *b, *e;
    *len = 0;
    while (p && *p)
    {
        if (!strncmp(p, head, hl))
            break;
        p = strchr(p, '\n');
        if (p)
            p++;
    }
    if (!p || !*p)
        return "";
    b = strchr(p, '\n');
    if (!b)
        return "";
    b++;
    for (e = b; *e;)
    {
        if (!strncmp(e, "## ", 3))
            break;
        e = strchr(e, '\n');
        e = e ? e + 1 : b + strlen(b);
    }
    *len = (size_t)(e - b);
    return b;
}
/* the plan, files, commands and (saved != 0) saved notes of an earlier handoff note or exact record (doc) */
static void loop_carry_lists(LoopState *st, const char *doc, int saved)
{
    size_t n;
    const char *s = loop_sec(doc, LOOP_H_PLAN, &n), *e = s + n;
    while (s < e)
    {
        const char *nl = memchr(s, '\n', (size_t)(e - s));
        size_t L = nl ? (size_t)(nl - s) : (size_t)(e - s);
        if (L > 6 && !strncmp(s, "- [", 3) && s[4] == ']' && s[5] == ' ')
            loop_plan_add(st, s[3] == 'x' ? 'x' : s[3] == '~' ? '~'
                                                             : ' ',
                          s + 6, L - 6);
        s += L + 1;
    }
    s = loop_sec(doc, LOOP_H_FILES, &n);
    e = s + n;
    while (s < e)
    {
        const char *nl = memchr(s, '\n', (size_t)(e - s));
        size_t L = nl ? (size_t)(nl - s) : (size_t)(e - s);
        if (L > 2 && !strncmp(s, "- ", 2))
        { /* "- path: op, op" (the last ": " separates: a path may hold one) */
            char *ln = xstrndup(s + 2, L - 2), *c = NULL, *q, *cp = strstr(ln, LOOP_COPIED), *src = NULL;
            unsigned ops = 0;
            LoopFile *f;
            if (cp)
            { /* "- path: written (copied from a.html lines 12-179)" */
                char *r = strrchr(cp, ')');
                if (r && r > cp + strlen(LOOP_COPIED))
                    src = xstrndup(cp + strlen(LOOP_COPIED), (size_t)(r - cp - strlen(LOOP_COPIED)));
                *cp = 0;
            }
            for (q = ln; (q = strstr(q, ": ")) != NULL; q++)
                c = q;
            if (c)
            {
                *c = 0;
                for (int k = 0; k < 6; k++)
                    if (strstr(c + 2, LOOP_OPS[k]))
                        ops |= 1u << k;
            }
            f = loop_file(st, ln, ops ? ops : LF_READ);
            if (f && src)
            {
                free(f->src);
                f->src = src;
                src = NULL;
            }
            free(src);
            free(ln);
        }
        s += L + 1;
    }
    s = loop_sec(doc, LOOP_H_CMDS, &n);
    e = s + n;
    while (s < e)
    {
        const char *nl = memchr(s, '\n', (size_t)(e - s));
        size_t L = nl ? (size_t)(nl - s) : (size_t)(e - s);
        if (L > 2 && !strncmp(s, "- ", 2))
            loop_cmd(st, s + 2, L - 2);
        s += L + 1;
    }
    s = loop_sec(doc, LOOP_H_SAVED, &n);
    e = saved ? s + n : s;
    while (s < e)
    { /* entries as written: "- " starts one, "  " continues it; "(...)" lines are remarks */
        const char *nl = memchr(s, '\n', (size_t)(e - s));
        size_t L = nl ? (size_t)(nl - s) : (size_t)(e - s);
        if (L > 2 && (!strncmp(s, "- ", 2) || !strncmp(s, "  ", 2)))
        {
            st->nnotes += s[0] == '-';
            sb_add(&st->notes, s, L);
            sb_putc(&st->notes, '\n');
        }
        s += L + 1;
    }
}
/* everything carried by an earlier handoff note: its lists and the user's messages (reasoning) */
static void loop_carry(LoopState *st, const Node *sys)
{
    int full = sys->xnotes && *sys->xnotes; /* the full saved notes: the note shows older ones by their first line */
    loop_carry_lists(st, sys->content, !full);
    if (full)
    {
        sb_puts(&st->notes, sys->xnotes);
        st->nnotes = loop_note_count(sys->xnotes);
    }
    if (sys->reasoning[0])
    {
        sb_puts(&st->users, sys->reasoning);
        for (const char *q = sys->reasoning; (q = strstr(q, "### Message ")) != NULL; q++)
            st->nusers++;
    }
}
static void loop_user(LoopState *st, const Node *m)
{
    if (st->users.n)
        sb_puts(&st->users, "\n\n");
    sb_printf(&st->users, "### Message %d\n", ++st->nusers);
    sb_puts(&st->users, m->content);
    for (int a = 0; a < m->na; a++)
        if (m->att[a].kind == ATT_TEXT && strncmp(m->att[a].name, "knowledge: ", 11))
        { /* the user's own attachments (a spec, a pasted text); knowledge passages are found again by search */
            size_t L = strlen(m->att[a].data);
            sb_printf(&st->users, "\n[attached file: %s]\n", m->att[a].name);
            sb_add(&st->users, m->att[a].data, tx_cut(m->att[a].data, L, LOOP_MAX_ATT));
            if (L > LOOP_MAX_ATT)
                sb_puts(&st->users, "\n[... rest of the attachment left out ...]");
        }
        else if (m->att[a].kind != ATT_TEXT)
            sb_printf(&st->users, "\n[attached %s: %s - not carried over]\n", m->att[a].kind == ATT_IMAGE ? "image" : "audio", m->att[a].name);
}
/* what is carried over from the first k nodes of the path p of c: an earlier handoff note or compression summary
   (first node), the user's messages, the latest plan, files and commands from the tool calls */
static void loop_scan_range(Conv *c, const int *p, int k, LoopState *st)
{
    memset(st, 0, sizeof *st);
    for (int i = 0; i < k; i++)
    {
        Node *m = &c->n[p[i]];
        if (m->role == ROLE_SYS && i == 0 && m->loop)
            loop_carry(st, m);
        else if (m->role == ROLE_SYS && i == 0)
        { /* a compression summary: its exact record (compact.h), and the earlier prompt(s) in `reasoning` */
            const char *rec = strstr(m->content, LOOP_H_RECORD);
            if (rec)
                loop_carry_lists(st, rec, 1);
            if (m->reasoning[0])
            {
                if (!strstr(m->reasoning, "### Message "))
                    sb_printf(&st->users, "### Message %d\n", ++st->nusers);
                else
                    for (const char *q = m->reasoning; (q = strstr(q, "### Message ")) != NULL; q++)
                        st->nusers++;
                sb_puts(&st->users, m->reasoning);
            }
        }
        else if (m->role == ROLE_USER && !m->loop)
            loop_user(st, m);
        else if (m->role == ROLE_ASSIST && m->tcalls && *m->tcalls)
            loop_tcalls(st, m->tcalls);
    }
}
static void loop_scan(Conv *c, LoopState *st)
{
    int *p, n = conv_path(c, &p);
    loop_scan_range(c, p, n, st);
    free(p);
}
/* Exact record appended to a compression summary (compact.h): the latest plan, files touched, recent commands and
   saved notes of the summarized part, taken from the tool log, so the identifiers survive however the model
   summarizes. Written as the handoff note's sections, so the next compression or a LlamaC Loop handoff parses them
   back (loop_scan_range). Nothing is written when there is nothing to record. */
static void loop_record(LoopState *st, SB *o)
{
    if (!st->nplan && !st->nfiles && !st->ncmds && !st->notes.n)
        return;
    sb_puts(o, LOOP_H_RECORD " (from the tool log, exact; not part of the summary above)\n");
    if (st->nplan)
    {
        sb_puts(o, LOOP_H_PLAN " (the latest update_plan checklist)\n");
        for (int i = 0; i < st->nplan; i++)
            sb_printf(o, "- [%c] %s\n", st->plan[i].st, st->plan[i].text);
    }
    if (st->nfiles)
    {
        sb_puts(o, LOOP_H_FILES " (most recent last)\n");
        for (int i = 0; i < st->nfiles; i++)
        {
            int first = 1;
            sb_printf(o, "- %s: ", st->files[i].path);
            for (int k = 0; k < 6; k++)
                if (st->files[i].ops & (1u << k))
                {
                    sb_printf(o, "%s%s", first ? "" : ", ", LOOP_OPS[k]);
                    first = 0;
                }
            if (st->files[i].src)
                sb_printf(o, LOOP_COPIED "%s)", st->files[i].src);
            sb_putc(o, '\n');
        }
    }
    if (st->ncmds)
    {
        sb_puts(o, LOOP_H_CMDS " (oldest first)\n");
        for (int i = 0; i < st->ncmds; i++)
            sb_printf(o, "- %s\n", st->cmds[i]);
    }
    if (st->notes.n)
    {
        const char *ns = st->notes.p, *q;
        size_t nl = st->notes.n;
        sb_puts(o, LOOP_H_SAVED " (save_note, word for word, oldest first)\n");
        while (nl > LOOP_MAX_NOTES && (q = strstr(ns + 1, "\n- ")) != NULL)
        { /* whole entries from the start */
            nl -= (size_t)(q + 1 - ns);
            ns = q + 1;
        }
        if (ns != st->notes.p)
            sb_puts(o, "(older notes were left out for space)\n");
        sb_add(o, ns, nl);
    }
}
/* open plan items on the path of c: -1 = no plan; *next = the first open item (or NULL) */
static int loop_plan_open(Conv *c, char *next, size_t nn)
{
    LoopState st;
    int open = 0;
    loop_scan(c, &st);
    if (next && nn)
        next[0] = 0;
    if (!st.have_plan)
    {
        loop_free(&st);
        return -1;
    }
    for (int i = 0; i < st.nplan; i++)
        if (st.plan[i].st != 'x')
        {
            if (!open && next && nn)
                snprintf(next, nn, "%s", st.plan[i].text);
            open++;
        }
    loop_free(&st);
    return open;
}
/* tool rounds of this session (after its handoff note): a session that did no work is not handed off again */
static int loop_rounds(Conv *c)
{
    int *p, n = conv_path(c, &p), r = 0;
    for (int i = 0; i < n; i++)
        if (c->n[p[i]].role == ROLE_ASSIST && c->n[p[i]].tcalls && *c->n[p[i]].tcalls)
            r++;
    free(p);
    return r;
}
/* what this session (after its handoff note) achieved: the changes it made, plus 1 when more plan items are done than
   at its start. 0 = it only read: it ran out of context before saving anything */
static int loop_progress(Conv *c)
{
    LoopState a, b;
    int *p, n = conv_path(c, &p), i0 = 0, da = 0, db = 0, prog;
    memset(&a, 0, sizeof a);
    memset(&b, 0, sizeof b);
    if (n > 0 && c->n[p[0]].role == ROLE_SYS && c->n[p[0]].loop)
    {
        loop_carry(&a, &c->n[p[0]]);
        i0 = 1;
    }
    for (int i = i0; i < n; i++)
        if (c->n[p[i]].role == ROLE_ASSIST && c->n[p[i]].tcalls && *c->n[p[i]].tcalls)
            loop_tcalls(&b, c->n[p[i]].tcalls);
    for (int i = 0; i < a.nplan; i++)
        da += a.plan[i].st == 'x';
    for (int i = 0; i < b.nplan; i++)
        db += b.plan[i].st == 'x';
    prog = b.saves + (b.have_plan && db > da);
    loop_free(&a);
    loop_free(&b);
    free(p);
    return prog;
}
/* bytes of tool results since the last call that saved something (or the start of the session): reading that has
   not been turned into a file or a note yet, and is lost at the handoff */
static size_t loop_unsaved_bytes(Conv *c)
{
    int *p, n = conv_path(c, &p);
    size_t b = 0, run = 0; /* run: the results after an assistant turn, counted once its calls are known */
    for (int i = n - 1; i >= 0; i--)
    {
        Node *m = &c->n[p[i]];
        if (m->role == ROLE_SYS)
            break;
        if (m->role == ROLE_TOOL)
        {
            if (!m->tname || strcmp(m->tname, "read_note")) /* a saved note read back is saved already */
                run += strlen(m->content);
            continue;
        }
        if (m->role == ROLE_ASSIST && m->tcalls && *m->tcalls)
        {
            LoopState t;
            int saved;
            memset(&t, 0, sizeof t);
            loop_tcalls(&t, m->tcalls);
            saved = t.saves;
            loop_free(&t);
            if (saved) /* its own results (the save's answer) do not count */
            {
                run = 0;
                break;
            }
        }
        b += run;
        run = 0;
    }
    free(p);
    return b + run;
}
/* lines a model can read in one step and still write out in this context (~15 tokens per line of code, a fifth of
   the context for reading); said in the system note and in the stall warning */
static int loop_lines(int lim)
{
    int l = lim / 80;
    return l < 60 ? 60 : l;
}
/* the system note while the loop is on (request.h g_loop_txt); lim = the context size in tokens */
static void loop_sys_text(char *o, size_t n, int lim) { snprintf(o, n, LOOP_SYS_FMT, lim, loop_lines(lim)); }
/* the model's notes without a reasoning block left in the text */
static const char *loop_notes(const char *s)
{
    const char *t = strstr(s, "</think>");
    while (t)
    {
        s = t + 8;
        t = strstr(s, "</think>");
    }
    while (*s == ' ' || *s == '\r' || *s == '\n' || *s == '\t')
        s++;
    return s;
}
/* the notes without tool-call markup: asked for notes with tool calls off, a model wrote its save_note call as text
   ("<tool_call>\n<function=save_note>\n<parameter=text>\n...", seen 2026-12-05). The tags go, the text inside stays;
   runs of blank lines left by them become one. */
static void loop_notes_clean(SB *o, const char *s)
{
    static const char *const tags[] = {"<tool_call", "</tool_call", "<function=", "</function", "<parameter=", "</parameter", NULL};
    int nl = 0;
    while (*s)
    {
        if (*s == '<')
        {
            int k;
            const char *gt;
            for (k = 0; tags[k]; k++)
                if (!strncmp(s, tags[k], strlen(tags[k])))
                    break;
            if (tags[k] && (gt = strchr(s, '>')) != NULL && gt - s < 120)
            {
                s = gt + 1;
                continue;
            }
        }
        if (*s == '\n' || *s == '\r')
        {
            if (*s == '\n' && ++nl <= 2 && o->n)
                sb_putc(o, '\n');
            s++;
            continue;
        }
        if (nl && (*s == ' ' || *s == '\t') && o->n && o->p[o->n - 1] == '\n')
        { /* indentation is kept; spaces alone on a line are not */
            const char *t = s;
            while (*t == ' ' || *t == '\t')
                t++;
            if (*t == '\n' || *t == '\r' || !*t)
            {
                s = t;
                continue;
            }
        }
        nl = 0;
        sb_putc(o, *s++);
    }
    while (o->n && (o->p[o->n - 1] == '\n' || o->p[o->n - 1] == ' '))
        o->n--;
    sb_putc(o, 0);
    o->n--;
}
/* keeps the start (the first message: the task) and the most recent part */
static void loop_clip(SB *o, const char *s, size_t cap)
{
    size_t n = strlen(s), h, t;
    if (n <= cap)
    {
        sb_add(o, s, n);
        return;
    }
    h = tx_cut(s, n, cap * 2 / 5);
    t = n - (cap - h);
    while (t < n && ((unsigned char)s[t] & 0xC0) == 0x80)
        t++;
    sb_add(o, s, h);
    sb_printf(o, "\n\n[... %llu characters of the user's messages left out ...]\n\n", (unsigned long long)(t - h));
    sb_puts(o, s + t);
}
/* the handoff note of session `part` (content of the new ROLE_SYS node) and the user's messages (its reasoning).
   full_cap: bytes of saved notes shown in full, newest first (the newest always); older notes are shown by their
   first line and a number, and read_note returns their full text (the caller keeps all of them in Node.xnotes).
   Measured 2026-12-12 on a user's 13-session task: saved notes grew from 6.8 to 23.5 KB (two thirds of a 36 KB
   note, under 10% repeated), and the sessions' tool rounds fell from 26-29 to 16-23. */
static void loop_doc(LoopState *st, const char *notes, int part, SB *doc, SB *users, size_t full_cap)
{
    size_t L;
    sb_printf(doc, "# LlamaC Loop - session %d\nThis is a long task that runs in several sessions; each session starts with an "
                   "empty context. This note carries the work over from session %d. The user's messages follow the note.\n\n",
              part, part - 1);
    sb_puts(doc, LOOP_H_PLAN " (your latest update_plan checklist)\n");
    if (!st->nplan)
        sb_puts(doc, "(none yet - make one with update_plan)\n");
    for (int i = 0; i < st->nplan; i++)
        sb_printf(doc, "- [%c] %s\n", st->plan[i].st, st->plan[i].text);
    { /* every section is always written: a missing one would be looked for in the model's notes next time */
        sb_puts(doc, "\n" LOOP_H_FILES " so far (from the tool log, most recent last)\n");
        if (!st->nfiles)
            sb_puts(doc, "(none)\n");
        for (int i = 0; i < st->nfiles; i++)
        {
            int first = 1;
            sb_printf(doc, "- %s: ", st->files[i].path);
            for (int k = 0; k < 6; k++)
                if (st->files[i].ops & (1u << k))
                {
                    sb_printf(doc, "%s%s", first ? "" : ", ", LOOP_OPS[k]);
                    first = 0;
                }
            if (st->files[i].src)
                sb_printf(doc, LOOP_COPIED "%s)", st->files[i].src);
            sb_putc(doc, '\n');
        }
    }
    {
        sb_puts(doc, "\n" LOOP_H_CMDS " (oldest first)\n");
        if (!st->ncmds)
            sb_puts(doc, "(none)\n");
        for (int i = 0; i < st->ncmds; i++)
            sb_printf(doc, "- %s\n", st->cmds[i]);
    }
    {
        const char *ns = sbs(&st->notes), *b;
        int nn = loop_note_count(ns), full = nn + 1, hfrom = 1;
        size_t len, used = 0, hsum = 0;
        sb_puts(doc, "\n" LOOP_H_SAVED " (save_note, word for word, oldest first)\n");
        if (!nn)
            sb_puts(doc, "(none)\n");
        for (int k = nn; k >= 1 && loop_note_span(ns, k, &b, &len); k--)
        { /* in full: the newest, then older ones while they fit */
            if (k < nn && used + len > full_cap)
                break;
            used += len;
            full = k;
        }
        if (full > 1)
        { /* the older ones by their first line; when those lines are many, the oldest by number only */
            for (int k = full - 1; k >= 1 && loop_note_span(ns, k, &b, &len); k--)
            {
                hsum += 180;
                if (hsum > full_cap / 2 + 360)
                {
                    hfrom = k + 1;
                    break;
                }
            }
            sb_puts(doc, "(Older notes are shown by their first line only: read_note with a note's number gives its full text.)\n");
            if (hfrom > 1)
                sb_printf(doc, "- [1-%d] older notes: read_note with their numbers\n", hfrom - 1);
            for (int k = hfrom; k < full && loop_note_span(ns, k, &b, &len); k++)
            {
                const char *t = b + 2, *e = memchr(t, '\n', len - 2);
                size_t L = e ? (size_t)(e - t) : len - 2, c = tx_cut(t, L, 140);
                sb_printf(doc, "- [%d] ", k);
                sb_add(doc, t, c);
                if (c < L || (e && (size_t)(e - b) + 1 < len))
                    sb_printf(doc, " ... (%u bytes: read_note %d)", (unsigned)len, k);
                sb_putc(doc, '\n');
            }
        }
        for (int k = full; k <= nn && loop_note_span(ns, k, &b, &len); k++)
        {
            sb_printf(doc, "- [%d] ", k);
            sb_add(doc, b + 2, len - 2);
            if (len < 3 || b[len - 1] != '\n')
                sb_putc(doc, '\n');
        }
    }
    sb_printf(doc, "\n" LOOP_H_NOTES " from session %d\n", part - 1);
    {
        SB cl = {0};
        loop_notes_clean(&cl, loop_notes(notes));
        notes = sbs(&cl);
        L = strlen(notes);
        sb_add(doc, notes, tx_cut(notes, L, LOOP_MAX_NOTES));
        if (L > LOOP_MAX_NOTES)
            sb_puts(doc, "\n[... notes cut ...]");
        free(cl.p);
    }
    loop_clip(users, sbs(&st->users), LOOP_MAX_USER);
}
/* "Task name - part 3" from "Task name - part 2" or "Task name" */
static void loop_title(const char *old, int part, char *out, size_t n)
{
    const char *s = strstr(old, " - part ");
    size_t L = s ? (size_t)(s - old) : strlen(old);
    if (L > 200)
        L = tx_cut(old, L, 200);
    snprintf(out, n, "%.*s - part %d", (int)L, old, part);
}

#endif /* LLAMAC_LOOP_H */
