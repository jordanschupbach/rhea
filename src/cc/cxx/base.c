/* Tokens, scopes and the lookup of names. */

enum { /* keywords that C does not have */
    KC_class = K_END + 1, KC_namespace, KC_using, KC_template, KC_typename, KC_new, KC_delete, KC_this, KC_true, KC_false, KC_nullptr, KC_operator,
    KC_public, KC_private, KC_protected, KC_virtual, KC_explicit, KC_friend, KC_mutable, KC_constexpr, KC_try, KC_catch, KC_throw, KC_noexcept, KC_decltype,
    KC_static_cast, KC_const_cast, KC_dynamic_cast, KC_reinterpret_cast, KC_typeid, KC_wchar, KC_char8, KC_char16, KC_char32, KC_trait /* __is_class and so on */, KC_underlying, KC_end
};
/* tokens; the lexer of C gives them in parts */
enum { T_SCOPE = T_EOF + 1, T_DOTSTAR, T_ARROWSTAR };

static const char *const opnames[] = {"new", "delete", "new[]", "delete[]", "+", "-", "*", "/", "%", "^", "&", "|", "~", "!", "=", "<", ">", "+=", "-=", "*=", "/=", "%=", "^=", "&=", "|=", "<<", ">>", "<<=", ">>=",
    "==", "!=", "<=", ">=", "&&", "||", "++", "--", ",", "->*", "->", "()", "[]"};
static const char *const opcodes[] = {"nw", "dl", "na", "da", "pl", "mi", "ml", "dv", "rm", "eo", "an", "or", "co", "nt", "aS", "lt", "gt", "pL", "mI", "mL", "dV", "rM", "eO", "aN", "oR", "ls", "rs", "lS", "rS",
    "eq", "ne", "le", "ge", "aa", "oo", "pp", "mm", "cm", "pm", "pt", "cl", "ix"};
enum { OPS = sizeof opnames / sizeof *opnames };

static void cx_keywords(CC *C) {
    static const struct { const char *s; int k; } w[] = {{"class", KC_class}, {"namespace", KC_namespace}, {"using", KC_using}, {"template", KC_template}, {"typename", KC_typename}, {"new", KC_new}, {"delete", KC_delete},
        {"this", KC_this}, {"true", KC_true}, {"false", KC_false}, {"nullptr", KC_nullptr}, {"__null", KC_end}, {"operator", KC_operator}, {"public", KC_public}, {"private", KC_private}, {"protected", KC_protected},
        {"virtual", KC_virtual}, {"explicit", KC_explicit}, {"friend", KC_friend}, {"mutable", KC_mutable}, {"constexpr", KC_constexpr}, {"__constexpr", KC_constexpr}, {"try", KC_try}, {"__try", KC_try}, {"catch", KC_catch}, {"__catch", KC_catch}, {"throw", KC_throw},
        {"noexcept", KC_noexcept}, {"decltype", KC_decltype}, {"__decltype", KC_decltype}, {"static_cast", KC_static_cast}, {"const_cast", KC_const_cast}, {"dynamic_cast", KC_dynamic_cast}, {"reinterpret_cast", KC_reinterpret_cast},
        {"typeid", KC_typeid}, {"wchar_t", KC_wchar}, {"char16_t", KC_char16}, {"char32_t", KC_char32}, {"bool", K_bool}, {"alignas", K_alignas}, {"alignof", K_alignof}, {"static_assert", K_static_assert},
        {"thread_local", K_thread_local}, {"__underlying_type", KC_underlying}};
    size_t i;
    for (i = 0; i < sizeof w / sizeof *w; i++) cc_id(C, w[i].s)->kw = w[i].k;
    cc_id(C, "restrict")->kw = 0;
    cc_id(C, "_Bool")->kw = 0;
    cc_id(C, "_Generic")->kw = 0;
}

/* Reads the whole input. "::", ".*" and "->*" are put together; ">>" is taken apart, since it may end two
   lists of template arguments: glue says that the next token follows at once. */
static void cx_read(Cxx *X) {
    XC;
    Tok **p = NULL, *t;
    int n = 0, cap = 0, i, k = 0;
    static const struct { const char *s; int k; const char *is; } alt[] = {{"and", T_LAND, "&&"}, {"or", T_LOR, "||"}, {"not", '!', "!"}, {"not_eq", T_NE, "!="}, {"bitand", '&', "&"}, {"bitor", '|', "|"}, {"xor", '^', "^"},
        {"compl", '~', "~"}, {"and_eq", T_ANDA, "&="}, {"or_eq", T_ORA, "|="}, {"xor_eq", T_XORA, "^="}};
    Ident *word[11];
    for (i = 0; i < 11; i++) word[i] = cc_id(C, alt[i].s);
    do { GROW(p, n, cap); p[n++] = t = pp_next(C); t->pack = (uint8_t)C->pack; } while (t->k != T_EOF);
    X->v = cc_alloc(C, (size_t)(n * 2 + 4) * sizeof *X->v);
    for (i = 0; i < n; i++) {
        Tok *d = &X->v[k++], *q = i + 1 < n ? p[i + 1] : p[i];
        int close = i + 1 < n && !q->sp && !q->bol, j;
        *d = *p[i];
        d->next = NULL; d->hide = NULL;
        d->sp = 0; /* from here on: glue */
        if (d->k == ':' && close && q->k == ':') { d->k = T_SCOPE; d->len = 2; i++; }
        else if (d->k == '.' && close && q->k == '*') { d->k = T_DOTSTAR; d->len = 2; i++; }
        else if (d->k == T_ARROW && close && q->k == '*') { d->k = T_ARROWSTAR; d->len = 3; i++; }
        else if (d->k == T_SHR || d->k == T_SHRA) {
            Tok *e = &X->v[k++];
            *e = *d;
            d->k = e->k = '>';
            d->sp = 1;
            d->len = e->len = 1;
            e->s++;
            if (p[i]->k == T_SHRA) { Tok *f = &X->v[k++]; *f = *e; f->s++; f->k = '='; e->sp = 1; }
        } else if (d->k == T_ID) { for (j = 0; j < 11; j++) if (d->id == word[j]) { d->k = (uint8_t)alt[j].k; d->s = alt[j].is; d->len = (int)strlen(d->s); d->id = NULL; break; } }
        else if ((d->k == T_STR || d->k == T_CHR) && close && q->k == T_ID && !q->id->kw) { d->id = q->id; i++; } /* "text"s */
    }
    X->end = &X->v[k - 1];
    free(p);
    C->t = X->v;
}

#define KW(X) kw((X)->C->t)
#define TK(X) ((X)->C->t->k)

static int cx_acceptkw(Cxx *X, int k) { if (kw(X->C->t) != k) return 0; next(X->C); return 1; }

static Tok *cx_skip(Cxx *X, Tok *t) { /* t is '(', '[' or '{'; returns what follows the matching one */
    int depth = 0;
    Tok *at = t;
    for (;; t++) {
        if (t->k == T_EOF) cc_error(X->C, at, "'%.*s' is not closed", at->len, at->s);
        if (t->k == '(' || t->k == '[' || t->k == '{') depth++;
        if ((t->k == ')' || t->k == ']' || t->k == '}') && !--depth) return t + 1;
    }
}

/* ---- errors that are not the end ---- */

/* if (!cx_soft(X, &s) && !setjmp(s.j)) { ..; cx_hard(X, &s); } else ..: errors in it come back to setjmp. */
static int cx_soft(Cxx *X, Soft *s) {
    s->up = X->soft; s->log = X->C->log.n; s->t = X->C->t; s->sc = X->sc; s->fn = X->fn; s->cls = X->cls; s->lam = X->lam; s->depth = X->dep; s->uneval = X->uneval; s->inst = X->inst; s->access = X->noangle;
    s->nopack = X->nopack; s->each = X->each; s->elpack = X->elpack; s->ntemps = X->ntemps; s->externc = X->externc; s->thisp = X->thisp; s->vttp = X->vttp;
    X->soft = s;
    X->C->soft = &s->j;
    return 0;
}
static void cx_hard(Cxx *X, Soft *s) { X->soft = s->up; X->C->soft = s->up ? &s->up->j : NULL; }
static void cx_failed(Cxx *X, Soft *s) { /* after an error */
    CC *C = X->C;
    cx_hard(X, s); C->log.n = s->log; if (C->log.p) C->log.p[s->log] = 0;
    C->t = s->t; X->sc = s->sc; X->fn = s->fn; X->cls = s->cls; X->lam = s->lam; X->dep = s->depth; X->uneval = s->uneval; X->inst = s->inst; X->noangle = s->access;
    X->nopack = s->nopack; X->each = s->each; X->elpack = s->elpack; X->ntemps = s->ntemps; X->externc = s->externc; X->thisp = s->thisp; X->vttp = s->vttp;
}

/* ---- scopes ---- */

static Scope *sc_new(Cxx *X, int kind, Scope *up, Decl *d) {
    Scope *s = NEW(X->C, Scope);
    s->kind = (uint8_t)kind;
    s->up = up;
    s->d = d;
    s->last = &s->first;
    return s;
}

static Decl **sc_slot(Scope *s, const Ident *id) {
    unsigned i = (unsigned)((uintptr_t)id >> 4) * 2654435761u >> 8;
    for (;; i++) { Decl **p = &s->tab[i & (unsigned)(s->ctab - 1)]; if (!*p || (*p)->id == id) return p; }
}
static Decl *sc_find(Scope *s, const Ident *id) { return s->ntab ? *sc_slot(s, id) : NULL; }

static void sc_add(Cxx *X, Scope *s, Decl *d) { /* after those with the same name */
    Decl **p;
    d->in = s;
    *s->last = d;
    s->last = &d->next;
    if (!d->id) return;
    if (s->ntab * 2 >= s->ctab) {
        Decl **old = s->tab;
        int n = s->ctab, i;
        s->ctab = n ? n * 2 : 8;
        s->tab = cc_alloc(X->C, (size_t)s->ctab * sizeof *s->tab);
        for (i = 0; i < n; i++) if (old[i]) *sc_slot(s, old[i]->id) = old[i];
    }
    p = sc_slot(s, d->id);
    if (!*p) s->ntab++;
    if (*p && (*p)->kind == D_TYPE && d->kind != D_TYPE) { d->over = *p; *p = d; return; } /* it hides the class with its name */
    while (*p) p = &(*p)->over;
    *p = d;
}

static Decl *d_new(Cxx *X, int kind, Ident *id, Tok *t, Type *ty) {
    Decl *d = NEW(X->C, Decl);
    d->kind = (uint8_t)kind;
    d->id = id;
    d->tok = d->first = t;
    d->ty = ty;
    d->vslot = -1;
    d->thisfn = X->fn;
    return d;
}

static Decl *d_real(Decl *d) { while (d && d->kind == D_USING) d = d->to; return d; }
static int d_isfn(const Decl *d) { return d->kind == D_FUNC || (d->kind == D_TMPL && d->sub == D_FUNC); }
static int d_istype(const Decl *d) { return d->kind == D_TYPE; }

static void set_put(Cxx *X, DSet *s, Decl *d) {
    int i;
    for (i = 0; i < s->n; i++) if (s->v[i] == d) return;
    if (s->n == s->cap) { Decl **v = cc_alloc(X->C, (size_t)(s->cap = s->cap * 2 + 4) * sizeof *v); if (s->n) memcpy(v, s->v, (size_t)s->n * sizeof *v); s->v = v; }
    s->v[s->n++] = d;
}

static void cx_complete(Cxx *X, Tok *t, Type *ty); /* instantiates a class */
static Class *cx_class(Type *ty) { return ty->rec ? ty->rec->cx : NULL; }

/* The declarations of id in one scope; want 1: only types, namespaces and templates of types. */
static int look_put(Cxx *X, DSet *r, Decl *d, int want) {
    int n = r->n;
    for (; d; d = d->over) {
        Decl *q = d_real(d);
        if (!q || d->isfriend) continue;
        if (d->in && d->in->kind == SC_NS && d->first > X->C->t && X->C->t >= X->v && d->first < X->end && !X->anywhere) continue; /* bodies are read last, but do not see what comes after them */
        if (d->kind == D_USING && q->over && d_isfn(q) && d->to->in && d->inherited) { }
        if (want == 1 && !(q->kind == D_TYPE || q->kind == D_NS || (q->kind == D_TMPL && q->sub != D_FUNC && q->sub != D_VAR) || (q->kind == D_PACK))) continue;
        if (r->n > n && q->kind == D_TYPE && r->v[n]->kind != D_TYPE) continue; /* a class that a function hides */
        set_put(X, r, q);
        if (!d_isfn(q) && q->kind != D_TYPE) break;
        if (q->kind == D_TYPE && !d->over) break;
    }
    return r->n > n;
}

static int look_own(Cxx *X, DSet *r, Scope *s, Ident *id, int want) { /* a namespace and its inline ones */
    int i, found;
    if (s->mark == X->mark) return 0;
    s->mark = X->mark;
    found = look_put(X, r, sc_find(s, id), want);
    for (i = 0; i < s->nuse; i++) if (s->use[i]->isinline) found |= look_own(X, r, s->use[i], id, want);
    return found;
}
static int look_ns(Cxx *X, DSet *r, Scope *s, Ident *id, int want) { /* a namespace, with those it uses */
    int i, found;
    if (s->mark == X->mark) return 0;
    s->mark = X->mark;
    found = look_put(X, r, sc_find(s, id), want);
    for (i = 0; i < s->nuse; i++) if (s->use[i]->isinline) found |= look_ns(X, r, s->use[i], id, want);
    if (found) return 1;
    for (i = 0; i < s->nuse; i++) if (!s->use[i]->isinline) found |= look_ns(X, r, s->use[i], id, want);
    return found;
}

static int look_class(Cxx *X, DSet *r, Scope *s, Ident *id, int want, int plain) { /* a class and its bases; plain: a name without anything before it is not looked for in bases that depend on template parameters */
    Class *c = s->d->cls;
    int i, n = r->n;
    if (look_put(X, r, sc_find(s, id), want)) { if (!r->cls) r->cls = s->d; return 1; }
    if (!c) return 0;
    for (i = 0; i < c->nbase; i++) if (!(plain && c->base[i].dep) && c->base[i].cls->sc && look_class(X, r, c->base[i].cls->sc, id, want, 0) && r->n > n && !d_isfn(r->v[n])) return 1;
    return r->n > n;
}

static DSet *set_new(Cxx *X, Ident *id) { DSet *s = NEW(X->C, DSet); s->id = id; return s; }

static DSet *look_in(Cxx *X, Scope *s, Ident *id, int want) { /* s::id */
    DSet *r = set_new(X, id);
    X->mark++;
    r->sc = s;
    r->qual = 1;
    if (s->kind == SC_CLASS) { if (s->d->ty && !X->dep) cx_complete(X, X->C->t, s->d->ty); look_class(X, r, s, id, want, 0); }
    else if (s->kind == SC_NS) look_ns(X, r, s, id, want);
    else look_put(X, r, sc_find(s, id), want);
    return r;
}

static DSet *look_up(Cxx *X, Ident *id, int want) { /* from the current scope outwards */
    DSet *r = set_new(X, id);
    Scope *s, *use[64]; /* use: by "using namespace" */
    int nuse = 0;
    for (s = X->sc; s; s = s->up) {
        r->cls = NULL;
        if (s->kind == SC_CLASS) { if (look_class(X, r, s, id, want, 1)) break; }
        else if (s->kind == SC_NS) {
            int i, found;
            X->mark++;
            found = look_own(X, r, s, id, want);
            for (i = 0; i < s->nuse && nuse < 64; i++) if (!s->use[i]->isinline) use[nuse++] = s->use[i];
            for (i = 0; i < nuse; i++) { const Scope *a = use[i]; while (a && a != s) a = a->up; if (a) found |= look_ns(X, r, use[i], id, want); } /* as if they were in the namespace around both */
            if (found) break;
        }
        else {
            int i;
            if (look_put(X, r, sc_find(s, id), want)) break;
            for (i = 0; i < s->nuse && nuse < 64; i++) use[nuse++] = s->use[i];
        }
    }
    r->sc = s;
    return r;
}

/* ---- namespaces and functions that belong to arguments ---- */

static void adl_type(Cxx *X, DSet *r, Ident *id, Type *ty, int depth);
static void adl_scope(Cxx *X, DSet *r, Ident *id, Scope *s) {
    Decl *d;
    int i;
    while (s && s->kind != SC_NS) s = s->up;
    if (!s || s->mark == X->mark) return;
    s->mark = X->mark;
    for (d = sc_find(s, id); d; d = d->over) { Decl *q = d_real(d); if (d_isfn(q) && !d->isfriend) set_put(X, r, q); } /* friends that only their class has declared: see adl_class */
    for (i = 0; i < s->nuse; i++) if (s->use[i]->isinline) adl_scope(X, r, id, s->use[i]);
    if (s->isinline) adl_scope(X, r, id, s->up);
}
static void adl_class(Cxx *X, DSet *r, Ident *id, Decl *d, int depth) { /* depth < 0: a base class, whose arguments do not count */
    int i;
    Class *c = d->cls;
    if (d->adlarg == X->mark || (depth < 0 && d->adl == X->mark)) return; /* it was here */
    if (depth >= 0) d->adlarg = X->mark;
    if (d->adl == X->mark) goto args;
    d->adl = X->mark;
    for (i = 0; c && i < c->npend; i++) if (c->pend[i]->id == id) set_put(X, r, c->pend[i]); /* friends */
    adl_scope(X, r, id, d->in);
    if (d->in && d->in->kind == SC_CLASS && d->in->d->cls) { Class *o = d->in->d->cls; for (i = 0; i < o->npend; i++) if (o->pend[i]->id == id) set_put(X, r, o->pend[i]); }
    for (i = 0; c && i < c->nbase; i++) adl_class(X, r, id, c->base[i].cls, -1);
args:
    for (i = 0; i < d->args.n && depth >= 0; i++) {
        TArg *a = &d->args.v[i];
        int j;
        if (a->kind == TA_TYPE) adl_type(X, r, id, a->ty, depth + 1);
        else if (a->kind == TA_TMPL && a->d) adl_scope(X, r, id, a->d->in);
        else if (a->kind == TA_PACK) for (j = 0; j < a->n; j++) if (a->arg[j].kind == TA_TYPE) adl_type(X, r, id, a->arg[j].ty, depth + 1);
    }
}
static void adl_type(Cxx *X, DSet *r, Ident *id, Type *ty, int depth) {
    Field *f;
    if (ISENUM(ty)) { Decl *d = ty->x; adl_scope(X, r, id, d->in); return; }
    if (ty->cx == XT_MPTR || ty->cx == XT_MFN) { adl_type(X, r, id, ty->cls, depth); adl_type(X, r, id, ty->base, depth); return; }
    if (ty->cx >= XT_DEP) return;
    if (ty->kind == STRUCT) { unsigned m = X->mark; cx_complete(X, NULL, ty); if (X->mark != m) X->mark++; /* it has looked for other names */ if (cx_class(ty)) adl_class(X, r, id, cx_class(ty)->d, depth); return; }
    if (ty->kind == FUNC) { adl_type(X, r, id, ty->base, depth); for (f = ty->params; f; f = f->next) adl_type(X, r, id, f->ty, depth); return; }
    if (ty->base) adl_type(X, r, id, ty->base, depth);
}


static void cx_localno(Cxx *X, Decl *d) { /* the how manieth static variable or type with this name in the function */
    Decl *q;
    Scope *s = X->fn->sc;
    if (!s) s = X->fn->sc = sc_new(X, SC_BLOCK, NULL, X->fn);
    for (d->discr = 1, q = s->first; q; q = q->next) if (q->id == d->id) d->discr++;
    sc_add(X, s, d_new(X, D_USING, d->id, d->tok, NULL));
}
