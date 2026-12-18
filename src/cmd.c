/* cmd.c - parser for the command language. Designed to be forgiving: small models add bullets,
 * quotes, markdown, wrong case, colons and so on. */
#include "cmd.h"
#include <ctype.h>

void cmd_free(cmd *c)
{
    if (!c) return;
    free(c->text);
    prop_free(c->pr);
    free(c);
}

void cmdparser_init(cmdparser *cp, cmd_sink sink, void *user)
{
    memset(cp, 0, sizeof *cp);
    cp->sink = sink;
    cp->user = user;
}

static cmd *cmd_new(cmd_type t)
{
    cmd *c = xcalloc(1, sizeof *c);
    c->type = t;
    return c;
}

static void emit(cmdparser *cp, cmd *c)
{
    cp->count++;
    cp->sink(c, cp->user);
}

static const char *k_words[] = {
    "SAY", "THINK", "EMOTE", "POSE", "ANIM", "WALK", "FACE", "LOOK", "WAIT", "JUMP", "WEAR", "COLOR",
    "PROP", "PLACE", "REMOVE", "USE", "DROP", "GETUP", "WAKE", "MOVE", "END", NULL
};

static int word_index(const char *w)
{
    for (int i = 0; k_words[i]; i++) if (str_ieq(w, k_words[i])) return i;
    /* synonyms */
    if (str_ieq(w, "SPEAK") || str_ieq(w, "TALK") || str_ieq(w, "SAYS") || str_ieq(w, "SAID")) return 0;
    if (str_ieq(w, "THOUGHT") || str_ieq(w, "THINKS")) return 1;
    if (str_ieq(w, "EMOTION") || str_ieq(w, "FEEL") || str_ieq(w, "MOOD")) return 2;
    if (str_ieq(w, "ANIMATE") || str_ieq(w, "ACTION") || str_ieq(w, "DO") || str_ieq(w, "PLAY")) return 4;
    if (str_ieq(w, "GO") || str_ieq(w, "RUN") || str_ieq(w, "GOTO")) return 5;
    if (str_ieq(w, "TURN")) return 6;
    if (str_ieq(w, "GAZE")) return 7;
    if (str_ieq(w, "SLEEP")) return 3;   /* bare SLEEP -> POSE sleep (see case 3) */
    if (str_ieq(w, "WEARS") || str_ieq(w, "EQUIP") || str_ieq(w, "DRESS")) return 10;
    if (str_ieq(w, "CREATE") || str_ieq(w, "DEFINE") || str_ieq(w, "OBJECT")) return 12;
    if (str_ieq(w, "SPAWN") || str_ieq(w, "PUT")) return 13;
    if (str_ieq(w, "DELETE") || str_ieq(w, "DESPAWN")) return 14;
    if (str_ieq(w, "INTERACT")) return 15;
    if (str_ieq(w, "RELEASE")) return 16;
    if (str_ieq(w, "STANDUP") || str_ieq(w, "STAND")) return 17;
    return -1;
}

/* split a string into at most n whitespace separated words (in place); returns count, rest = text after n words */
static int split_words(char *s, char **w, int n, char **rest)
{
    int c = 0;
    while (*s && c < n) {
        while (*s && isspace((unsigned char)*s)) s++;
        if (!*s) break;
        w[c++] = s;
        while (*s && !isspace((unsigned char)*s)) s++;
        if (*s) *s++ = 0;
    }
    while (*s && isspace((unsigned char)*s)) s++;
    if (rest) *rest = s;
    return c;
}

static void clean_text(char *t)
{
    /* strip wrapping quotes / asterisks / underscores */
    size_t n = strlen(t);
    while (n >= 2 && ((t[0] == '"' && t[n - 1] == '"') || (t[0] == '\'' && t[n - 1] == '\'') ||
                      (t[0] == '*' && t[n - 1] == '*') || (t[0] == '`' && t[n - 1] == '`'))) {
        memmove(t, t + 1, n - 2);
        t[n - 2] = 0;
        n -= 2;
    }
    /* typographic quotes (UTF-8) */
    if (n >= 6 && (unsigned char)t[0] == 0xE2 && (unsigned char)t[1] == 0x80 && ((unsigned char)t[2] == 0x9C || (unsigned char)t[2] == 0x9E) &&
        (unsigned char)t[n - 3] == 0xE2 && (unsigned char)t[n - 2] == 0x80 && ((unsigned char)t[n - 1] == 0x9D || (unsigned char)t[n - 1] == 0x9C)) {
        memmove(t, t + 3, n - 6);
        t[n - 6] = 0;
    }
}

static void finish_prop(cmdparser *cp)
{
    if (!cp->cur) return;
    prop_finalize(cp->cur);
    cmd *c = cmd_new(C_PROP);
    c->pr = cp->cur;
    c->num[0] = cp->cur_has_x ? cp->cur_x : -1.0f;      /* percent of the screen width, -1 = not given */
    c->num[1] = cp->cur_scale;
    cp->cur = NULL;
    emit(cp, c);
}

static float parse_pct(const char *s, bool *ok)
{
    char *end;
    double d = strtod(s, &end);
    *ok = end != s;
    return (float)d;
}

void cmdparser_line(cmdparser *cp, const char *line_in)
{
    char buf[1024];
    str_copy(buf, sizeof buf, line_in);
    char *line = str_trim(buf);
    /* strip bullets, numbering, quote markers */
    for (;;) {
        if (*line == '-' || *line == '*' || *line == '>' || *line == '#') { line++; while (*line == ' ') line++; continue; }
        if (isdigit((unsigned char)*line)) {
            char *q = line;
            while (isdigit((unsigned char)*q)) q++;
            if ((*q == '.' || *q == ')') && q[1] == ' ') { line = q + 2; continue; }
        }
        break;
    }
    if (!*line) return;
    if (strncmp(line, "```", 3) == 0) return;

    char *w[2];
    char tmp[1024];
    str_copy(tmp, sizeof tmp, line);
    char *rest;
    int nw = split_words(tmp, w, 1, &rest);
    if (nw == 0) return;
    char kw[48];
    str_copy(kw, sizeof kw, w[0]);
    size_t kl = strlen(kw);
    while (kl && (kw[kl - 1] == ':' || kw[kl - 1] == ',' || kw[kl - 1] == '*')) kw[--kl] = 0;
    char *kwp = kw;
    while (*kwp == '*' || *kwp == '[') kwp++;
    kl = strlen(kwp);
    if (kl && kwp[kl - 1] == ']') kwp[kl - 1] = 0;
    int idx = word_index(kwp);

    /* inside a PROP block: everything that is not a top-level command is a drawing line */
    if (cp->cur) {
        if (idx == 20) { finish_prop(cp); return; }                  /* END */
        if (idx < 0) {
            if (!prop_parse_line(cp->cur, line)) { cp->unknown++; LOGD("prop: ignoring '%s'", line); }
            return;
        }
        finish_prop(cp);        /* a real command: the block ended without END */
    }

    if (idx < 0) {
        /* drawing lines outside of a block are ignored (they would need a PROP header) */
        cp->unknown++;
        LOGD("cmd: ignoring '%s'", line);
        return;
    }

    char t2[1024];
    str_copy(t2, sizeof t2, rest);
    char *args[8];
    char *tail = NULL;

    switch (idx) {
    case 0: case 1: {                                  /* SAY / THINK */
        clean_text(t2);
        if (!t2[0]) return;
        cmd *c = cmd_new(idx == 0 ? C_SAY : C_THINK);
        if (strlen(t2) > 400) { t2[400] = 0; }
        c->text = xstrdup(t2);
        emit(cp, c);
        return;
    }
    case 2: {                                          /* EMOTE */
        int n = split_words(t2, args, 1, &tail);
        if (n < 1) return;
        cmd *c = cmd_new(C_EMOTE);
        str_copy(c->arg[0], sizeof c->arg[0], args[0]);
        emit(cp, c);
        return;
    }
    case 3: {                                          /* POSE (also: bare "SLEEP") */
        int n = split_words(t2, args, 1, &tail);
        cmd *c = cmd_new(C_POSE);
        str_copy(c->arg[0], sizeof c->arg[0], n >= 1 ? args[0] : "sleep");
        emit(cp, c);
        return;
    }
    case 4: {                                          /* ANIM name [loops] */
        int n = split_words(t2, args, 2, &tail);
        if (n < 1) return;
        cmd *c = cmd_new(C_ANIM);
        str_copy(c->arg[0], sizeof c->arg[0], args[0]);
        c->flag = n >= 2 ? atoi(args[1]) : 1;
        if (c->flag < 1) c->flag = 1;
        emit(cp, c);
        return;
    }
    case 5: {                                          /* WALK target [run] */
        int n = split_words(t2, args, 2, &tail);
        if (n < 1) return;
        cmd *c = cmd_new(C_WALK);
        str_copy(c->arg[0], sizeof c->arg[0], args[0]);
        size_t l = strlen(c->arg[0]);
        if (l && (c->arg[0][l - 1] == '%')) c->arg[0][l - 1] = 0;
        if (str_istarts(c->arg[0], "x=")) memmove(c->arg[0], c->arg[0] + 2, strlen(c->arg[0]) - 1);
        c->flag = (n >= 2 && (str_ieq(args[1], "run") || str_ieq(args[1], "fast") || str_ieq(args[1], "quick") || str_ieq(args[1], "sprint"))) ||
                  str_ieq(kwp, "RUN");
        emit(cp, c);
        return;
    }
    case 6: {                                          /* FACE */
        int n = split_words(t2, args, 1, &tail);
        if (n < 1) return;
        cmd *c = cmd_new(C_FACE);
        str_copy(c->arg[0], sizeof c->arg[0], args[0]);
        emit(cp, c);
        return;
    }
    case 7: {                                          /* LOOK mouse|none|<prop>|<x%> <y%> */
        int n = split_words(t2, args, 2, &tail);
        if (n < 1) return;
        cmd *c = cmd_new(C_LOOK);
        str_copy(c->arg[0], sizeof c->arg[0], args[0]);
        if (n >= 2) str_copy(c->arg[1], sizeof c->arg[1], args[1]);
        emit(cp, c);
        return;
    }
    case 8: {                                          /* WAIT seconds */
        int n = split_words(t2, args, 1, &tail);
        cmd *c = cmd_new(C_WAIT);
        c->num[0] = n >= 1 ? clampf((float)atof(args[0]), 0.0f, 30.0f) : 1.0f;
        emit(cp, c);
        return;
    }
    case 9: emit(cp, cmd_new(C_JUMP)); return;
    case 10: {                                         /* WEAR slot style [c1] [c2] */
        int n = split_words(t2, args, 4, &tail);
        if (n < 2) return;
        cmd *c = cmd_new(C_WEAR);
        str_copy(c->arg[0], sizeof c->arg[0], args[0]);
        str_copy(c->arg[1], sizeof c->arg[1], args[1]);
        c->num[0] = c->num[1] = 0;
        char col[2][40] = { "", "" };
        if (n >= 3) str_copy(col[0], sizeof col[0], args[2]);
        if (n >= 4) str_copy(col[1], sizeof col[1], args[3]);
        /* store colors in the text field as "c1|c2" */
        char both[100];
        snprintf(both, sizeof both, "%s|%s", col[0], col[1]);
        c->text = xstrdup(both);
        emit(cp, c);
        return;
    }
    case 11: {                                         /* COLOR slot c1 [c2] */
        int n = split_words(t2, args, 3, &tail);
        if (n < 2) return;
        cmd *c = cmd_new(C_COLOR);
        str_copy(c->arg[0], sizeof c->arg[0], args[0]);
        str_copy(c->arg[1], sizeof c->arg[1], args[1]);
        if (n >= 3) str_copy(c->arg[2], sizeof c->arg[2], args[2]);
        emit(cp, c);
        return;
    }
    case 12: {                                         /* PROP name [at=..] [scale=..] */
        int n = split_words(t2, args, 6, &tail);
        if (n < 1) return;
        cp->cur = prop_new(args[0]);
        cp->cur_x = 50;
        cp->cur_has_x = false;
        cp->cur_scale = 1.0f;
        for (int i = 1; i < n; i++) {
            char *eq = strchr(args[i], '=');
            if (!eq) continue;
            *eq = 0;
            bool ok;
            float v = parse_pct(eq + 1, &ok);
            if (!ok) continue;
            if (str_ieq(args[i], "at") || str_ieq(args[i], "x")) { cp->cur_x = v; cp->cur_has_x = true; }
            else if (str_ieq(args[i], "scale") || str_ieq(args[i], "size")) cp->cur_scale = clampf(v, 0.2f, 4.0f);
        }
        /* a tail like "at 70" (without '=') */
        if (!cp->cur_has_x && n >= 3 && str_ieq(args[1], "at")) {
            bool ok;
            float v = parse_pct(args[2], &ok);
            if (ok) { cp->cur_x = v; cp->cur_has_x = true; }
        }
        return;
    }
    case 13: {                                         /* PLACE name x [scale] */
        int n = split_words(t2, args, 3, &tail);
        if (n < 1) return;
        cmd *c = cmd_new(C_PLACE);
        str_copy(c->arg[0], sizeof c->arg[0], args[0]);
        if (n >= 2) str_copy(c->arg[1], sizeof c->arg[1], args[1]);
        c->num[0] = n >= 3 ? clampf((float)atof(args[2]), 0.2f, 4.0f) : 0.0f;
        emit(cp, c);
        return;
    }
    case 14: {                                         /* REMOVE name|all */
        int n = split_words(t2, args, 1, &tail);
        if (n < 1) return;
        cmd *c = cmd_new(C_REMOVE);
        str_copy(c->arg[0], sizeof c->arg[0], args[0]);
        emit(cp, c);
        return;
    }
    case 15: {                                         /* USE prop mode */
        int n = split_words(t2, args, 2, &tail);
        if (n < 1) return;
        cmd *c = cmd_new(C_USE);
        str_copy(c->arg[0], sizeof c->arg[0], args[0]);
        str_copy(c->arg[1], sizeof c->arg[1], n >= 2 ? args[1] : "sit");
        emit(cp, c);
        return;
    }
    case 16: emit(cp, cmd_new(C_DROP)); return;
    case 17: emit(cp, cmd_new(C_GETUP)); return;
    case 18: {                                         /* WAKE seconds */
        int n = split_words(t2, args, 1, &tail);
        cmd *c = cmd_new(C_WAKE);
        c->num[0] = n >= 1 ? clampf((float)atof(args[0]), 5.0f, 3600.0f) : 60.0f;
        emit(cp, c);
        return;
    }
    case 19: {                                         /* MOVE prop x [y]  (nudge a prop) */
        int n = split_words(t2, args, 3, &tail);
        if (n < 2) return;
        cmd *c = cmd_new(C_MOVE);
        str_copy(c->arg[0], sizeof c->arg[0], args[0]);
        str_copy(c->arg[1], sizeof c->arg[1], args[1]);
        emit(cp, c);
        return;
    }
    default: return;                                   /* stray END */
    }
}

void cmdparser_flush(cmdparser *cp) { finish_prop(cp); }
