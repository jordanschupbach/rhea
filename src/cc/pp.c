/* The lexer and preprocessor. A file becomes a list of tokens; directives and
   macros are handled while tokens are taken from the front of that list. */

static int pp_isid(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || (c >= '0' && c <= '9') || c == '$'; }
static int pp_isdigit(int c) { return c >= '0' && c <= '9'; }

/* Joins lines that end in a backslash, and makes the line ends uniform. The
   newlines are put back after the joined line, so that numbers stay right. */
static char *pp_splice(CC *C, const char *s) {
    size_t n = strlen(s);
    char *d = cc_alloc(C, n + 2), *q = d;
    int owed = 0;
    while (*s) {
        if (*s == '\\') {
            const char *e = s + 1;
            while (*e == ' ' || *e == '\t') e++;
            if (*e == '\r' && e[1] == '\n') e++;
            if (*e == '\n') { s = e + 1; owed++; continue; }
        }
        if (*s == '\r') { s++; if (*s == '\n') continue; *q++ = '\n'; continue; }
        if (*s == '\n') { *q++ = '\n'; s++; while (owed) { *q++ = '\n'; owed--; } continue; }
        *q++ = *s++;
    }
    if (q > d && q[-1] != '\n') *q++ = '\n';
    *q = 0;
    return d;
}

static int pp_punct(const char *s, int *len) {
    static const struct { char s[4]; uint8_t k; } tab[] = {
        {"<<=", T_SHLA}, {">>=", T_SHRA}, {"...", T_ELLIPSIS}, {"<<", T_SHL}, {">>", T_SHR}, {"<=", T_LE}, {">=", T_GE},
        {"==", T_EQ}, {"!=", T_NE}, {"&&", T_LAND}, {"||", T_LOR}, {"++", T_INC}, {"--", T_DEC}, {"->", T_ARROW}, {"##", T_PASTE},
        {"+=", T_ADDA}, {"-=", T_SUBA}, {"*=", T_MULA}, {"/=", T_DIVA}, {"%=", T_MODA}, {"&=", T_ANDA}, {"|=", T_ORA}, {"^=", T_XORA}};
    size_t i, n;
    if (strchr("<>.=!&|+-#*/%^", *s))
        for (i = 0; i < sizeof tab / sizeof *tab; i++) if (!strncmp(s, tab[i].s, n = strlen(tab[i].s))) { *len = (int)n; return tab[i].k; }
    *len = 1;
    return (unsigned char)*s;
}

/* The tokens of a whole text; the last one is T_EOF. */
static Tok *pp_lex(CC *C, File *f, const char *s, int line) {
    Tok head, *last = &head, *t;
    int bol = 1, sp = 0;
    const char *b;
    head.next = NULL;
    for (;;) {
        while (*s == ' ' || *s == '\t' || *s == '\f' || *s == '\v') { s++; sp = 1; }
        if (*s == '\n') { s++; line++; bol = 1; sp = 0; continue; }
        if (*s == '/' && s[1] == '/') { while (*s && *s != '\n') s++; continue; }
        t = NEW(C, Tok);
        t->file = f; t->line = line; t->at = t->s = b = s; t->bol = (uint8_t)bol; t->sp = (uint8_t)sp;
        if (*s == '/' && s[1] == '*') {
            for (s += 2; *s && !(*s == '*' && s[1] == '/'); s++) if (*s == '\n') line++;
            if (!*s) cc_error(C, t, "comment without end");
            s += 2;
            sp = 1;
            continue;
        }
        last = last->next = t;
        if (!*s) { t->k = T_EOF; t->bol = 1; return head.next; }
        if (pp_isdigit(*s) || (*s == '.' && pp_isdigit(s[1]))) {
            int sep = 0;
            for (s++; pp_isid(*s) || *s == '.' || ((*s == '+' || *s == '-') && strchr("eEpP", s[-1])) || (C->cxsrc && *s == '\'' && pp_isid(s[1]) && ++sep);) s++;
            t->k = T_NUM;
            if (sep) { /* 1'000 */
                char *q = cc_alloc(C, (size_t)(s - b) + 1), *w = q;
                for (; b < s; b++) if (*b != '\'') *w++ = *b;
                *w = 0;
                t->s = q; t->len = (int)(w - q);
                bol = sp = 0;
                continue;
            }
        } else if (C->cxsrc && (*s == 'R' || ((*s == 'L' || *s == 'U' || *s == 'u') && (s[1] == 'R' || (s[1] == '8' && s[2] == 'R')))) && s[strcspn(s, "R") + 1] == '"') { /* R"x(..)x" */
            const char *d, *e;
            char *q, *w;
            size_t n;
            s = strchr(s, 'R');
            d = s + 2;
            n = strcspn(d, "(");
            for (e = d + n + 1; *e && !(*e == ')' && !strncmp(e + 1, d, n) && e[n + 1] == '"'); e++) {}
            if (n > 16 || !*e) cc_error(C, t, "text without end");
            w = q = cc_alloc(C, (size_t)(s - b) + (size_t)(e - d) * 4 + 4);
            while (b < s) *w++ = *b++;
            *w++ = '"';
            for (b = d + n + 1; b < e; b++) { if (*b == '\n') { *w++ = '\\'; *w++ = 'n'; line++; } else { if (*b == '"' || *b == '\\') *w++ = '\\'; *w++ = *b; } }
            *w++ = '"'; *w = 0;
            s = e + n + 2;
            t->k = T_STR; t->s = q; t->len = (int)(w - q);
            bol = sp = 0;
            continue;
        } else if (C->host && (*s == 'L' || *s == 'U' || *s == 'u') && (s[1] == '"' || s[1] == '\'' || (*s == 'u' && s[1] == '8' && s[2] == '"'))) { /* wide */
            char q;
            s += s[1] == '8' ? 2 : 1;
            for (q = *s++; *s != q; s++) {
                if (*s == '\\' && s[1]) s++;
                if (*s == '\n' || !*s) cc_error(C, t, "text without end");
            }
            s++;
            t->k = q == '"' ? T_STR : T_CHR;
        } else if (pp_isid(*s) || (C->host && (unsigned char)*s >= 128)) {
            while (pp_isid(*s) || (C->host && (unsigned char)*s >= 128)) s++;
            t->k = T_ID;
            t->id = cc_ident(C, b, (int)(s - b));
        } else if (*s == '"' || *s == '\'') {
            for (s++; *s != *b; s++) {
                if (*s == '\\' && s[1]) s++;
                if (*s == '\n' || !*s) break;
            }
            if (*s == *b) { s++; t->k = *b == '"' ? T_STR : T_CHR; }
            else { s = b + 1; t->k = (uint8_t)*b; } /* an apostrophe in skipped text */
        } else {
            int n;
            t->k = (uint8_t)pp_punct(s, &n);
            if ((unsigned char)*s >= 128) t->k = '@';
            s += n;
        }
        t->len = (int)(s - b);
        bol = sp = 0;
    }
}

static Tok *pp_copy(CC *C, Tok *t) {
    Tok *n = NEW(C, Tok);
    *n = *t;
    n->next = NULL;
    return n;
}

static int pp_is(Tok *t, const char *s) { return t->len == (int)strlen(s) && !memcmp(t->s, s, (size_t)t->len); }

/* ---- macros ---- */

static int pp_hidden(Hide *h, Ident *id) { for (; h; h = h->next) if (h->id == id) return 1; return 0; }

static Hide *pp_hideadd(CC *C, Hide *h, Ident *id) {
    Hide *n;
    if (pp_hidden(h, id)) return h;
    n = NEW(C, Hide);
    n->id = id;
    n->next = h;
    return n;
}

static Hide *pp_union(CC *C, Hide *a, Hide *b) { for (; b; b = b->next) a = pp_hideadd(C, a, b->id); return a; }

static Hide *pp_common(CC *C, Hide *a, Hide *b) {
    Hide *r = NULL;
    for (; a; a = a->next) if (pp_hidden(b, a->id)) r = pp_hideadd(C, r, a->id);
    return r;
}

static Tok *pp_text(CC *C, Tok *at, const char *s, int k) { /* a token with a new spelling */
    Tok *t = pp_copy(C, at);
    t->s = s;
    t->len = (int)strlen(s);
    t->k = (uint8_t)k;
    t->id = k == T_ID ? cc_id(C, s) : NULL;
    return t;
}

static Tok *pp_stringize(CC *C, Tok *at, Tok *a) {
    Buf b = {0};
    Tok *t, *r;
    buf_put(&b, "\"", 1);
    for (t = a; t && t->k != T_EOF; t = t->next) {
        int i;
        if (t != a && (t->sp || t->bol)) buf_put(&b, " ", 1);
        for (i = 0; i < t->len; i++) {
            if ((t->k == T_STR || t->k == T_CHR) && (t->s[i] == '"' || t->s[i] == '\\')) buf_put(&b, "\\", 1);
            buf_put(&b, t->s + i, 1);
        }
    }
    buf_put(&b, "\"", 1);
    r = pp_text(C, at, cc_strn(C, b.p, b.n), T_STR);
    free(b.p);
    return r;
}

static Tok *pp_paste(CC *C, Tok *a, Tok *b) {
    char *s = cc_alloc(C, (size_t)(a->len + b->len) + 2);
    Tok *t;
    if (C->cxsrc && (a->k == T_STR || a->k == T_CHR) && b->k == T_ID) { t = NEW(C, Tok); *t = *a; t->next = NULL; t->id = b->id; return t; } /* "text"_suffix */
    memcpy(s, a->s, (size_t)a->len);
    memcpy(s + a->len, b->s, (size_t)b->len);
    s[a->len + b->len] = '\n';
    t = pp_lex(C, a->file, s, a->line);
    if (t->k == T_EOF || t->next->k != T_EOF) cc_error(C, a, "'%.*s' is not one token", a->len + b->len, s);
    t->at = a->at; t->sp = a->sp; t->bol = a->bol; t->hide = a->hide; t->next = NULL;
    return t;
}

static int pp_expand(CC *C);

/* Expands a list that ends with T_EOF completely, on its own. */
static Tok *pp_expandall(CC *C, Tok *l) {
    Tok *save = C->in, head, *last = &head;
    head.next = NULL;
    C->in = l;
    for (;;) {
        while (pp_expand(C)) {}
        last = last->next = pp_copy(C, C->in);
        if (last->k == T_EOF) break;
        C->in = C->in->next;
    }
    C->in = save;
    return head.next;
}

static Tok *pp_append(CC *C, Tok *last, Tok *list, Tok *space) { /* copies up to T_EOF */
    int first = 1;
    for (; list && list->k != T_EOF; list = list->next) {
        last = last->next = pp_copy(C, list);
        if (first && space) { last->sp = space->sp; last->bol = 0; }
        first = 0;
    }
    return last;
}

static int pp_param(Macro *m, Tok *t) {
    int i;
    if (t->k == T_ID) for (i = 0; i < m->nparam; i++) if (m->param[i] == t->id) return i;
    return -1;
}

static Tok *pp_subst(CC *C, Macro *m, Tok *at, Tok **arg, Hide *hide) { /* the replacement, ending with NULL */
    Tok head, *last = &head, *t, **full = NULL;
    int i, n = m->nparam;
    head.next = NULL;
    if (n > 0) full = cc_alloc(C, (size_t)n * sizeof *full);
    for (t = m->body; t && t->k != T_EOF; t = t->next) {
        if (t->k == '#' && n >= 0) {
            if (!t->next || (i = pp_param(m, t->next)) < 0) cc_error(C, t, "'#' is not followed by a parameter");
            last = last->next = pp_stringize(C, at, arg[i]);
            last->sp = t->sp; last->bol = 0;
            t = t->next;
            continue;
        }
        if (t->k == T_PASTE && last != &head && t->next && t->next->k != T_EOF) {
            Tok *r = t->next;
            t = r;
            if (n >= 0 && (i = pp_param(m, r)) >= 0) {
                if (arg[i]->k == T_EOF) { /* nothing: also takes the comma of ", ## __VA_ARGS__" */
                    if (last->k == ',' && m->variadic && i == n - 1) { Tok *q = &head; while (q->next != last) q = q->next; q->next = NULL; last = q; }
                    continue;
                }
                if (last->k == ',' && m->variadic && i == n - 1) { last = pp_append(C, last, arg[i], r); continue; }
                *last = *pp_paste(C, last, arg[i]);
                last = pp_append(C, last, arg[i]->next, NULL);
            } else *last = *pp_paste(C, last, r);
            continue;
        }
        if (n >= 0 && (i = pp_param(m, t)) >= 0) {
            if (t->next && t->next->k == T_PASTE) {
                if (arg[i]->k == T_EOF) { /* an empty left side: the right side stays as it is */
                    Tok *r = t->next->next;
                    if (r && r->k != T_EOF) {
                        int j = pp_param(m, r);
                        if (j >= 0) last = pp_append(C, last, arg[j], r);
                        else { last = last->next = pp_copy(C, r); }
                        t = r;
                    }
                    continue;
                }
                last = pp_append(C, last, arg[i], t);
                continue;
            }
            if (!full[i]) full[i] = pp_expandall(C, arg[i]);
            last = pp_append(C, last, full[i], t);
            continue;
        }
        last = last->next = pp_copy(C, t);
    }
    last->next = NULL;
    for (t = head.next; t; t = t->next) {
        t->hide = pp_union(C, t->hide, hide);
        t->line = at->line; t->file = at->file; t->at = at->at;
    }
    if (head.next) { head.next->sp = at->sp; head.next->bol = at->bol; }
    return head.next;
}

static void pp_pragma(CC *C, Tok *l, File *file);
/* Replaces the macro at the front of C->in, if there is one. */
static int pp_expand(CC *C) {
    Tok *t = C->in, *r, *q, *rest;
    Macro *m;
    char num[32];
    if (t->k != T_ID || !(m = t->id->mac) || pp_hidden(t->hide, t->id)) return 0;
    if (m->special == 4) { /* _Pragma("text") */
        Tok *p = t->next;
        char *w, *d;
        const char *e;
        if (p->k == '(' && p->next->k == T_ID) { /* the text comes from a macro */
            Tok *q, *l = p->next;
            int depth = 0;
            for (q = l; q->k != T_EOF && (q->k != ')' || depth); q = q->next) depth += q->k == '(' ? 1 : q->k == ')' ? -1 : 0;
            if (q->k == ')') { Tok *copy = NULL, **w = &copy; for (; l != q; l = l->next) { *w = pp_copy(C, l); w = &(*w)->next; } *w = pp_copy(C, l); (*w)->k = T_EOF; (*w)->next = NULL; l = pp_expandall(C, copy); if (l->k == T_STR && l->next->k == T_EOF) { p = pp_copy(C, p); l->next = q; p->next = l; } }
        }
        if (p->k != '(' || p->next->k != T_STR || p->next->next->k != ')') return 0;
        d = w = cc_alloc(C, (size_t)p->next->len + 2);
        for (e = p->next->s + 1; e < p->next->s + p->next->len - 1; e++) { if (*e == '\\' && (e[1] == '"' || e[1] == '\\')) e++; *d++ = *e; }
        *d++ = '\n'; *d = 0;
        pp_pragma(C, pp_lex(C, t->file, w, t->line), t->file);
        C->in = p->next->next->next;
        return 1;
    }
    if (m->special) {
        const char *name = C->linename ? C->linename : t->file ? t->file->name : "";
        if (m->special == 1) sprintf(num, "%d", t->line);
        else if (m->special == 3) sprintf(num, "%d", C->counter++);
        if (m->special == 2) {
            char *s = cc_alloc(C, strlen(name) + 3);
            sprintf(s, "\"%s\"", name);
            r = pp_text(C, t, s, T_STR);
        } else r = pp_text(C, t, cc_strn(C, num, strlen(num)), T_NUM);
        r->next = t->next;
        C->in = r;
        return 1;
    }
    if (m->nparam < 0) {
        rest = t->next;
        r = pp_subst(C, m, t, NULL, pp_hideadd(C, t->hide, t->id));
    } else {
        Tok **arg, head, *last;
        int n = 0, depth = 0, want = m->nparam;
        Tok *p = t->next;
        if (p->k != '(') return 0;
        arg = cc_alloc(C, (size_t)(want + 1) * sizeof *arg);
        head.next = NULL;
        last = &head;
        for (p = p->next;; p = p->next) {
            if (p->k == T_EOF) cc_error(C, t, "the arguments of macro '%s' do not end", t->id->s);
            if (!depth && (p->k == ')' || (p->k == ',' && !(m->variadic && n == want - 1)))) {
                last = last->next = NEW(C, Tok);
                last->k = T_EOF;
                if (n < want) arg[n] = head.next;
                n++;
                head.next = NULL;
                last = &head;
                if (p->k == ')') break;
                continue;
            }
            if (p->k == '(') depth++;
            if (p->k == ')') depth--;
            last = last->next = pp_copy(C, p);
            if (last->bol) { last->bol = 0; last->sp = 1; }
        }
        if (want == 0 && n == 1 && p == t->next->next) n = 0;
        if (m->variadic && n == want - 1) { arg[n] = NEW(C, Tok); arg[n++]->k = T_EOF; }
        if (n != want) cc_error(C, t, "macro '%s' takes %d arguments, not %d", t->id->s, want, n);
        rest = p->next;
        r = pp_subst(C, m, t, arg, pp_hideadd(C, pp_common(C, t->hide, p->hide), t->id));
    }
    if (!r) {
        C->in = rest;
        return 1;
    }
    for (q = r; q->next; q = q->next) {}
    q->next = rest;
    C->in = r;
    return 1;
}

/* ---- directives ---- */

static Tok *pp_line(CC *C) { /* takes the rest of the line, ending with T_EOF */
    Tok head, *last = &head;
    while (!C->in->bol && C->in->k != T_EOF) { last = last->next = C->in; C->in = C->in->next; }
    last->next = NEW(C, Tok);
    if (last != &head) *last->next = *last;
    last->next->next = NULL;
    last->next->k = T_EOF;
    last->next->id = NULL;
    return head.next;
}

static void pp_define(CC *C, Tok *t) {
    Macro *m = NEW(C, Macro);
    Ident *id = t->id;
    if (t->k != T_ID) cc_error(C, t, "expected a macro name");
    if (pp_is(t, "defined")) cc_error(C, t, "'defined' cannot be a macro");
    m->nparam = -1;
    t = t->next;
    if (t->k == '(' && !t->sp) {
        Ident *p[128];
        int n = 0;
        t = t->next;
        while (t->k != ')') {
            if (t->k == T_ELLIPSIS) { p[n++] = cc_id(C, "__VA_ARGS__"); m->variadic = 1; }
            else if (t->k == T_ID) p[n++] = t->id;
            else cc_error(C, t, "expected a parameter name");
            t = t->next;
            if (t->k == T_ELLIPSIS && !m->variadic) { m->variadic = 1; t = t->next; }
            if (t->k == ',' && !m->variadic && n < 127) t = t->next;
            else if (t->k != ')') cc_error(C, t, "expected ')'");
        }
        t = t->next;
        m->nparam = n;
        m->param = cc_alloc(C, (size_t)n * sizeof *p + 1);
        memcpy(m->param, p, (size_t)n * sizeof *p);
    }
    m->body = t;
    if (t->k == T_PASTE) cc_error(C, t, "'##' cannot come first");
    id->mac = m;
}

static int64_t pp_expr(CC *C, Tok **pt, int prec, int *uns, int eval);
static int pp_include(CC *C, Tok *at, Tok *t, int next, int ask);
static Node *num_parse(CC *C, Tok *t);
static int chr_parse(CC *C, Tok *t);

static int64_t pp_prim(CC *C, Tok **pt, int *uns, int eval) {
    Tok *t = *pt;
    int64_t v;
    *pt = t->next;
    *uns = 0;
    switch (t->k) {
    case '(': v = pp_expr(C, pt, 0, uns, eval); if ((*pt)->k != ')') cc_error(C, *pt, "expected ')'"); *pt = (*pt)->next; return v;
    case '-': return (int64_t)(0 - (uint64_t)pp_prim(C, pt, uns, eval));
    case '+': return pp_prim(C, pt, uns, eval);
    case '~': return ~pp_prim(C, pt, uns, eval);
    case '!': v = !pp_prim(C, pt, uns, eval); *uns = 0; return v;
    case T_ID: return 0;
    case T_CHR: return chr_parse(C, t);
    case T_NUM: {
        Node *n = num_parse(C, t);
        if (n->op != N_ICONST) cc_error(C, t, "not an integer");
        *uns = n->ty->kind == ULONG;
        return n->i;
    }
    }
    cc_error(C, t, "this is not a valid condition");
    return 0;
}

static int64_t pp_expr(CC *C, Tok **pt, int prec, int *uns, int eval) {
    static const struct { uint8_t k, p; } ops[] = {{'?', 1}, {T_LOR, 2}, {T_LAND, 3}, {'|', 4}, {'^', 5}, {'&', 6}, {T_EQ, 7}, {T_NE, 7},
        {'<', 8}, {'>', 8}, {T_LE, 8}, {T_GE, 8}, {T_SHL, 9}, {T_SHR, 9}, {'+', 10}, {'-', 10}, {'*', 11}, {'/', 11}, {'%', 11}};
    int64_t a = pp_prim(C, pt, uns, eval), b;
    for (;;) {
        Tok *t = *pt;
        size_t i;
        int p = 0, u2, u;
        for (i = 0; i < sizeof ops / sizeof *ops; i++) if (ops[i].k == t->k) p = ops[i].p;
        if (!p || p <= prec - (t->k == '?')) return a;
        *pt = t->next;
        if (t->k == '?') {
            int64_t x = pp_expr(C, pt, 0, &u, eval && a);
            if ((*pt)->k != ':') cc_error(C, *pt, "expected ':'");
            *pt = (*pt)->next;
            b = pp_expr(C, pt, 0, &u2, eval && !a);
            a = a ? x : b;
            *uns = u | u2;
            continue;
        }
        b = pp_expr(C, pt, p, &u2, eval && !(t->k == T_LAND && !a) && !(t->k == T_LOR && a));
        u = *uns | u2;
        if (t->k == T_SHL || t->k == T_SHR) u = *uns;
        *uns = u;
        switch (t->k) {
#define CMP(op) a = u ? (uint64_t)a op (uint64_t)b : a op b; *uns = 0; break
        case T_LOR: a = a || b; *uns = 0; break;
        case T_LAND: a = a && b; *uns = 0; break;
        case '|': a |= b; break;
        case '^': a ^= b; break;
        case '&': a &= b; break;
        case T_EQ: CMP(==);
        case T_NE: CMP(!=);
        case '<': CMP(<);
        case '>': CMP(>);
        case T_LE: CMP(<=);
        case T_GE: CMP(>=);
#undef CMP
        case T_SHL: a = (int64_t)((uint64_t)a << (b & 63)); break;
        case T_SHR: a = u ? (int64_t)((uint64_t)a >> (b & 63)) : a >> (b & 63); break;
        case '+': a = (int64_t)((uint64_t)a + (uint64_t)b); break;
        case '-': a = (int64_t)((uint64_t)a - (uint64_t)b); break;
        case '*': a = (int64_t)((uint64_t)a * (uint64_t)b); break;
        default:
            if (!b) { if (eval) cc_error(C, t, "division by zero"); break; }
            if (u) a = (int64_t)(t->k == '/' ? (uint64_t)a / (uint64_t)b : (uint64_t)a % (uint64_t)b);
            else if (b == -1) a = t->k == '/' ? (int64_t)(0 - (uint64_t)a) : 0;
            else a = t->k == '/' ? a / b : a % b;
        }
    }
}

static void pp_hasinc(CC *C, Tok *t) { /* __has_include(..) becomes 0 or 1 */
    Tok *p, *q;
    for (p = t; p->k != T_EOF; p = p->next) if (C->host && p->k == T_ID && (pp_is(p, "__has_include") || pp_is(p, "__has_include_next")) && p->next->k == '(') {
        q = p->next->next;
        p->s = pp_include(C, p, q, p->len > 13, 1) ? "1" : "0";
        while (q->k != ')' && q->k != T_EOF) q = q->next;
        if (q->k == T_EOF) cc_error(C, p, "expected ')'");
        p->k = T_NUM; p->len = 1;
        p->next = q->next;
    }
}

static int pp_cond(CC *C, Tok *t, Tok *at) {
    Tok *p, *q;
    int u;
    int64_t v;
    pp_hasinc(C, t);
    for (p = t; p->k != T_EOF; p = p->next) if (p->k == T_ID && pp_is(p, "defined")) { /* before the macros are expanded */
        int par = p->next->k == '(';
        q = par ? p->next->next : p->next;
        if (q->k != T_ID) cc_error(C, p, "expected a macro name");
        p->k = T_NUM;
        p->s = q->id->mac ? "1" : "0";
        p->len = 1;
        q = q->next;
        if (par) { if (q->k != ')') cc_error(C, q, "expected ')'"); q = q->next; }
        p->next = q;
    }
    t = pp_expandall(C, t);
    pp_hasinc(C, t); /* a macro may contain it */
    if (t->k == T_EOF) cc_error(C, at, "expected a condition");
    v = pp_expr(C, &t, 0, &u, 1);
    if (t->k != T_EOF) cc_error(C, t, "this does not belong to the condition");
    return v != 0;
}

static void pp_push(CC *C, File *f) { /* the tokens of a file come next */
    Tok *t = pp_lex(C, f, f->buf, 1), *q;
    if (C->ninc == 64) cc_error(C, C->in, "too many nested #includes");
    C->inc[C->ninc].f = f;
    C->inc[C->ninc++].nifs = C->nifs;
    for (q = t; q->k != T_EOF; q = q->next) {}
    q->next = C->in; /* the T_EOF inside the list marks the end of the file */
    C->in = t;
}

static File *pp_newfile(CC *C, const char *name, const char *text) {
    File *f = NEW(C, File);
    f->name = cc_strn(C, name, strlen(name));
    f->buf = pp_splice(C, text);
    f->next = C->files;
    return C->files = f;
}

static int pp_include(CC *C, Tok *at, Tok *t, int next, int ask) { /* next: only in the directories after that of this file; ask: is it there? */
    char name[1024], path[2100];
    int i, quoted = 0;
    size_t n = 0;
    File *f;
    if (t->k != T_STR && t->k != '<') { if (ask) return 0; t = pp_expandall(C, t); }
    if (t->k == T_STR && t->len < 1000) { quoted = 1; n = (size_t)t->len - 2; memcpy(name, t->s + 1, n); }
    else if (t->k == '<') {
        for (t = t->next; t->k != '>'; t = t->next) {
            if (t->k == T_EOF || n + (size_t)t->len > 1000) cc_error(C, at, "expected a file name");
            if (t->sp && n) name[n++] = ' ';
            memcpy(name + n, t->s, (size_t)t->len);
            n += (size_t)t->len;
        }
    } else cc_error(C, at, "expected a file name");
    name[n] = 0;
    for (i = 0; i < C->o->nheaders && !next; i++) if (!strcmp(C->o->headers[i].name, name)) {
        if (ask) return 1;
        for (f = C->files; f; f = f->next) if (!strcmp(f->name, name) && f->once) return 1;
        pp_push(C, pp_newfile(C, name, C->o->headers[i].text));
        return 1;
    }
    for (i = next ? at->file ? at->file->dir : 0 : quoted ? -1 : 0; i < C->nipath + 1; i++) {
        FILE *fp;
        if (name[0] == '/') { if (i > 0) break; strcpy(path, name); }
        else if (i < 0) {
            const char *dir = at->file ? at->file->name : "", *e = strrchr(dir, '/');
            if (!e) continue;
            snprintf(path, sizeof path, "%.*s/%s", (int)(e - dir), dir, name);
        } else if (i == C->nipath) { if (!quoted) break; strcpy(path, name); }
        else snprintf(path, sizeof path, "%s/%s", C->ipath[i], name);
        for (f = C->files; f; f = f->next) if (!strcmp(f->name, path)) break;
        if (f) { if (!f->once && !ask) pp_push(C, f); return 1; }
        if ((fp = fopen(path, "rb")) != NULL) {
            Buf b = {0};
            char tmp[4096];
            if (ask) { int dir = fread(tmp, 1, 1, fp) == 0 && ferror(fp); fclose(fp); if (dir) continue; return 1; }
            while ((n = fread(tmp, 1, sizeof tmp, fp)) > 0) buf_put(&b, tmp, n);
            if (ferror(fp)) { fclose(fp); free(b.p); continue; } /* a directory */
            fclose(fp);
            buf_put(&b, "", 0);
            f = pp_newfile(C, path, b.p);
            f->fromdisk = 1;
            f->dir = i + 1;
            free(b.p);
            pp_push(C, f);
            return 1;
        }
    }
    if (ask) return 0;
    cc_error(C, at, "cannot find header '%s'", name);
    return 0;
}

/* Skips the part of an #if group that is not wanted; stops before the '#' of
   the #elif, #else or #endif that ends it. */
static void pp_skip(CC *C) {
    int depth = 0;
    for (;; C->in = C->in->next) {
        Tok *t = C->in;
        if (t->k == T_EOF) cc_error(C, t, "#if without #endif");
        if (t->k != '#' || !t->bol || t->next->bol) continue;
        t = t->next;
        if (pp_is(t, "if") || pp_is(t, "ifdef") || pp_is(t, "ifndef")) depth++;
        else if (depth ? pp_is(t, "endif") : 0) depth--;
        else if (!depth && (pp_is(t, "else") || pp_is(t, "elif") || pp_is(t, "endif"))) return;
    }
}

/* pack(n), pack(push, n), pack(pop), pack() */
static void pp_pack(CC *C, Tok *l) {
    int n = -1, pop = 0;
    if (l->k != '(') return;
    for (l = l->next; l->k != T_EOF && l->k != ')'; l = l->next) {
        if (pp_is(l, "push")) { if (C->npacks < 32) C->packs[C->npacks++] = C->pack; }
        else if (pp_is(l, "pop")) pop = 1;
        else if (l->k == T_NUM) n = atoi(l->s);
        else if (l->k != ',' && l->k != T_ID) return;
        if (l->k == T_ID && l->next->k == ')' && n < 0) n = -2; /* push alone changes nothing */
    }
    if (pop) { C->pack = C->npacks ? C->packs[--C->npacks] : 0; return; }
    if (n == -2) return;
    if (n > 16 || n & (n - 1 + (n < 0))) n = 0;
    C->pack = n < 0 ? 0 : n;
}
static void pp_pragma(CC *C, Tok *l, File *file) { /* l: what follows #pragma, ending with T_EOF */
    if (l->k == T_ID && pp_is(l, "once") && file) file->once = 1;
    if (l->k == T_ID && (pp_is(l, "push_macro") || pp_is(l, "pop_macro")) && l->next->k == '(' && l->next->next->k == T_STR) {
        Tok *s = l->next->next;
        Ident *id = cc_ident(C, s->s + 1, s->len - 2);
        if (l->len == 10) { SavedMacro *m = NEW(C, SavedMacro); m->id = id; m->mac = id->mac; m->next = C->saved; C->saved = m; }
        else { SavedMacro **p = &C->saved; while (*p && (*p)->id != id) p = &(*p)->next; if (*p) { id->mac = (*p)->mac; *p = (*p)->next; } }
    }
    if (l->k == T_ID && (pp_is(l, "OPENCL") || pp_is(l, "STDC")) && l->next && pp_is(l->next, "FP_CONTRACT") && l->next->next && pp_is(l->next->next, "OFF")) C->nocontract = 1;
    if (C->host && l->k == T_ID && pp_is(l, "pack")) pp_pack(C, l->next);
}

static void pp_directive(CC *C) {
    Tok *at = C->in, *d = at->next, *l;
    int base = C->ninc ? C->inc[C->ninc - 1].nifs : 0, v;
    C->in = d;
    if (d->bol) return; /* a '#' alone */
    C->in = d->next;
    if (pp_is(d, "if") || pp_is(d, "ifdef") || pp_is(d, "ifndef")) {
        l = pp_line(C);
        if (d->len == 2) v = pp_cond(C, l, d);
        else {
            if (l->k != T_ID) cc_error(C, d, "expected a macro name");
            v = (l->id->mac != NULL) == (d->len == 5);
        }
        GROW(C->ifs, C->nifs, C->cifs);
        C->ifs[C->nifs++] = v; /* 1: a part was taken, 2: the #else has come */
        if (!v) pp_skip(C);
    } else if (pp_is(d, "elif") || pp_is(d, "else")) {
        l = pp_line(C);
        if (C->nifs <= base || C->ifs[C->nifs - 1] & 2) cc_error(C, d, "#%.*s without #if", d->len, d->s);
        if (C->ifs[C->nifs - 1]) pp_skip(C);
        else if (d->len == 4 && d->s[2] == 'i') { if (pp_cond(C, l, d)) C->ifs[C->nifs - 1] = 1; else pp_skip(C); }
        else C->ifs[C->nifs - 1] = 1;
        if (pp_is(d, "else")) C->ifs[C->nifs - 1] |= 2;
    } else if (pp_is(d, "endif")) {
        pp_line(C);
        if (C->nifs <= base) cc_error(C, d, "#endif without #if");
        C->nifs--;
    } else if (pp_is(d, "define")) pp_define(C, pp_line(C));
    else if (pp_is(d, "undef")) { l = pp_line(C); if (l->k != T_ID) cc_error(C, d, "expected a macro name"); l->id->mac = NULL; }
    else if (pp_is(d, "include") || (C->host && pp_is(d, "include_next"))) { l = pp_line(C); pp_include(C, d, l, d->len > 7, 0); }
    else if (pp_is(d, "error")) {
        l = pp_line(C);
        cc_error(C, d, "%.*s", l->k == T_EOF ? 0 : (int)strcspn(l->at, "\n"), l->at ? l->at : "");
    } else if (pp_is(d, "warning")) {
        l = pp_line(C);
        cc_warn(C, d, "%.*s", l->k == T_EOF ? 0 : (int)strcspn(l->at, "\n"), l->at ? l->at : "");
    } else if (pp_is(d, "pragma")) {
        l = pp_line(C);
        pp_pragma(C, l, d->file);
    } else if (pp_is(d, "line") || d->k == T_NUM) {
        l = d->k == T_NUM ? (pp_line(C), d) : pp_expandall(C, pp_line(C));
        if (l->k == T_NUM) {
            int add = atoi(l->s) - (C->in->line);
            Tok *t;
            File *f = d->file;
            if (l->next && l->next->k == T_STR) { f = NEW(C, File); f->name = cc_strn(C, l->next->s + 1, (size_t)l->next->len - 2); f->buf = d->file->buf; }
            for (t = C->in; t->k != T_EOF; t = t->next) { t->line += add; t->file = f; }
        }
    } else if (C->host && (pp_is(d, "ident") || pp_is(d, "sccs"))) pp_line(C);
    else cc_error(C, d, "unknown directive #%.*s", d->len, d->s);
}

/* The next token after preprocessing. */
static Tok *pp_next(CC *C) {
    Tok *t;
    for (;;) {
        t = C->in;
        if (t->k == '#' && t->bol && !t->hide) { pp_directive(C); continue; }
        if (t->k == T_EOF && C->ninc) {
            int base = C->inc[--C->ninc].nifs;
            if (C->nifs != base) cc_error(C, t, "#if without #endif");
            if (!t->next) return t; /* the end of the main file */
            C->in = t->next;
            continue;
        }
        if (!C->plain && pp_expand(C)) continue;
        if (t->k != T_EOF) C->in = t->next;
        return t;
    }
}
