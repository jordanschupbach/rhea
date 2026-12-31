/* What C has and OpenCL C does not: variables outside of functions, pointers to
   functions, "...", _Generic and so on. Used when C->host is set. */

static Node *px_name(CC *C, Tok *t, const char *s) { /* the string s */
    Node *n;
    Type *ty = ty_new(C, ARRAY, C->base[CHAR]);
    ty->len = (int64_t)strlen(s) + 1;
    n = nd_new(C, N_STR, t, ty, NULL, NULL);
    n->i = glob_new(C, ty->len, 1) - 1;
    C->glob[n->i].isstr = C->glob[n->i].def = C->glob[n->i].isstatic = 1;
    memcpy(C->glob[n->i].data, s, strlen(s));
    return n;
}

/* The entry in C->glob of a variable or function: index + 1. */
static int ph_global(CC *C, Sym *s) {
    Global *g;
    if (s->global) return s->global;
    s->global = glob_new(C, 0, 1);
    g = &C->glob[s->global - 1];
    g->name = s->asmname ? s->asmname : s->name->s;
    g->isfunc = s->kind == SY_FUNC;
    g->fn = s;
    return s->global;
}

static void ph_attrs(Sym *s, const Attr *a) {
    if (a->hidden) s->hidden = 1;
    if (a->weak) s->weak = 1;
    if (a->asmname) s->asmname = a->asmname;
}

static void ph_tail(CC *C, Attr *a) { /* asm("name") and attributes after a declarator */
    for (;;) {
        if (kw(C->t) == K_attribute) { pd_attr(C, a); continue; }
        if (kw(C->t) != K_asm) return;
        next(C);
        expect(C, '(');
        if (C->t->k != T_STR) cc_error(C, C->t, "expected a string");
        { Node *n = px_string(C); a->asmname = C->glob[n->i].data; }
        expect(C, ')');
    }
}

static void ph_assert(CC *C) { /* _Static_assert(e, "text"); */
    Tok *t = C->t, *m = NULL;
    int64_t v;
    next(C);
    expect(C, '(');
    v = px_const(C);
    if (accept(C, ',')) { m = C->t; if (m->k != T_STR) cc_error(C, m, "expected a string"); while (C->t->k == T_STR) next(C); }
    expect(C, ')');
    expect(C, ';');
    if (!v) { if (m) cc_error(C, t, "static assertion failed: %.*s", m->len, m->s); cc_error(C, t, "static assertion failed"); }
}

/* ---- expressions ---- */

static Node *ph_arg(CC *C, Node *n) { /* an argument whose parameter has no type */
    n = nd_rval(C, n);
    if (n->ty->kind == FLOAT) return nd_cast(C, n->tok, n, C->base[DOUBLE]);
    if (n->ty->kind == VOID) cc_error(C, n->tok, "an argument cannot be void");
    return nd_promote(C, n);
}

static Node *ph_call(CC *C, Tok *t, Node *fn) { /* after the '(' */
    Node *n, **end, *a, *k;
    Type *ft;
    Field *f;
    fn = nd_rval(C, fn);
    if (fn->ty->kind != PTR || fn->ty->base->kind != FUNC) cc_error(C, t, "'%s' is not a function", ty_str(C, fn->ty));
    ft = fn->ty->base;
    n = nd_new(C, N_CALL, t, ty_plain(C, ft->base), NULL, fn);
    n->cty = ft;
    if (fn->op == N_FUNC) n->sym = fn->sym;
    end = &n->a;
    for (f = ft->params; C->t->k != ')'; f = f ? f->next : NULL) {
        a = px_assign(C);
        if (!f && !ft->variadic) cc_error(C, t, "too many arguments");
        a = f ? nd_conv(C, a->tok, a, f->ty, "argument") : ph_arg(C, a);
        k = NEW(C, Node); /* a copy, since it may be in another list */
        *k = *a;
        k->next = NULL;
        *end = k; end = &k->next;
        if (!accept(C, ',')) { f = f ? f->next : NULL; break; }
    }
    if (f && ft->variadic != 2) cc_error(C, t, "too few arguments");
    expect(C, ')');
    if (n->ty->kind == STRUCT) ty_size(C, t, n->ty);
    return n;
}

static Node *ph_generic(CC *C) {
    Tok *t = C->t;
    Node *x, *r = NULL, *other = NULL, *e;
    Type *ty;
    next(C);
    expect(C, '(');
    x = nd_rval(C, px_assign(C));
    while (accept(C, ',')) {
        ty = NULL;
        if (kw(C->t) == K_default) next(C); else ty = pd_typename(C);
        expect(C, ':');
        e = px_assign(C);
        if (!ty) other = e;
        else if (!r && ty->kind == x->ty->kind && !ty->q && ty_same(ty, x->ty, 1)) r = e;
    }
    expect(C, ')');
    if (!r) r = other;
    if (!r) cc_error(C, t, "no type fits '%s'", ty_str(C, x->ty));
    return r;
}

static Node *ph_offsetof(CC *C, Tok *t) {
    Type *ty = pd_typename(C);
    int64_t off = 0;
    expect(C, ',');
    for (;;) {
        Field *f;
        if (C->t->k != T_ID) cc_error(C, C->t, "expected a member name");
        if (ty->kind != STRUCT) cc_error(C, C->t, "'%s' has no members", ty_str(C, ty));
        ty_size(C, t, ty);
        if (!(f = fld_find(ty->rec, C->t->id, &off))) cc_error(C, C->t, "'%s' has no member '%s'", ty_str(C, ty), C->t->id->s);
        if (f->isbit) cc_error(C, C->t, "a bit-field has no offset");
        next(C);
        ty = f->ty;
        while (accept(C, '[')) {
            if (ty->kind != ARRAY) cc_error(C, C->t, "'%s' is not an array", ty_str(C, ty));
            ty = ty->base;
            off += px_const(C) * ty_size(C, t, ty);
            expect(C, ']');
        }
        if (!accept(C, '.')) break;
    }
    expect(C, ')');
    return nd_int(C, t, C->t_size, off);
}

static Node *ph_builtin(CC *C, Tok *t, const char *s) { /* s: the name without __builtin_ */
    Node *a[3], *n;
    int na = 0;
    Sym *f;
    expect(C, '(');
    if (!strcmp(s, "offsetof")) return ph_offsetof(C, t);
    if (!strcmp(s, "types_compatible_p")) {
        Type *x = pd_typename(C), *y;
        expect(C, ',');
        y = pd_typename(C);
        expect(C, ')');
        return nd_int(C, t, C->base[INT], ty_same(ty_plain(C, x), ty_plain(C, y), 1));
    }
    if (!strcmp(s, "va_arg")) {
        Type *ty;
        a[0] = nd_rval(C, px_assign(C));
        expect(C, ',');
        ty = ty_plain(C, pd_typename(C));
        expect(C, ')');
        if (ty->kind == FLOAT || (ty_isint(ty) && ty->kind < INT)) cc_error(C, t, "'%s' becomes a larger type when it is passed to '...'", ty_str(C, ty));
        return nd_new(C, N_VAARG, t, ty, a[0], NULL);
    }
    f = cc_id(C, s)->sym;
    if (f && f->kind == SY_FUNC && !f->isstatic && strncmp(s, "va_", 3)) { /* __builtin_memcpy and so on, if they were declared */
        n = nd_new(C, N_FUNC, t, f->ty, NULL, NULL);
        n->sym = f;
        return ph_call(C, t, n);
    }
    while (C->t->k != ')') {
        if (na == 3) cc_error(C, t, "'%s' is not supported", t->id->s);
        a[na++] = nd_rval(C, px_assign(C));
        if (!accept(C, ',')) break;
    }
    expect(C, ')');
    if (na == 2 && !strcmp(s, "va_start")) {
        if (!C->fn->ty->variadic) cc_error(C, t, "'%s' has no '...'", C->fn->name->s);
        return nd_new(C, N_VASTART, t, C->base[VOID], a[0], NULL);
    }
    if (na == 1 && !strcmp(s, "va_end")) return nd_ccast(C, t, C->base[VOID], a[0]);
    if (na == 2 && !strcmp(s, "va_copy")) return nd_ccast(C, t, C->base[VOID], nd_assign(C, t, nd_deref(C, t, a[0]), nd_deref(C, t, a[1])));
    if (na == 2 && !strcmp(s, "expect")) return nd_conv(C, t, a[0], C->base[LONG], "argument");
    if (na == 1 && !strcmp(s, "constant_p")) return nd_int(C, t, C->base[INT], nd_isconst(a[0]));
    if (na == 0 && (!strcmp(s, "unreachable") || !strcmp(s, "trap"))) return nd_new(C, N_TRAP, t, C->base[VOID], NULL, NULL);
    if (na == 0 && (!strcmp(s, "huge_val") || !strcmp(s, "inf"))) return nd_flo(C, t, C->base[DOUBLE], HUGE_VAL);
    if (na == 0 && (!strcmp(s, "huge_valf") || !strcmp(s, "inff"))) return nd_flo(C, t, C->base[FLOAT], HUGE_VAL);
    if (na == 1 && (!strcmp(s, "signbit") || !strcmp(s, "signbitf") || !strcmp(s, "signbitl"))) {
        int f = s[7] == 'f';
        Type *ty = C->base[f ? FLOAT : DOUBLE], *it = C->base[f ? INT : LONG];
        return nd_bin(C, t, O_LT, nd_new(C, N_BITS, t, it, nd_conv(C, t, a[0], ty, "argument"), NULL), nd_int(C, t, it, 0));
    }
    if (na == 1 && !strcmp(s, "nan")) return nd_flo(C, t, C->base[DOUBLE], NAN);
    if (na == 1 && !strcmp(s, "nanf")) return nd_flo(C, t, C->base[FLOAT], NAN);
    cc_error(C, t, "'%s' is not supported", t->id->s);
    return NULL;
}

/* A name that is neither a variable nor an enumerator. */
static Node *ph_name(CC *C, Tok *t, Sym *s) {
    Node *n;
    if (s && s->kind == SY_FUNC) { n = nd_new(C, N_FUNC, t, s->ty, NULL, NULL); n->sym = s; return n; }
    if (!s && C->fn && (!strcmp(t->id->s, "__func__") || !strcmp(t->id->s, "__FUNCTION__") || !strcmp(t->id->s, "__PRETTY_FUNCTION__"))) return px_name(C, t, C->fn->name->s);
    if (!s && !strncmp(t->id->s, "__builtin_", 10) && C->t->k == '(') return ph_builtin(C, t, t->id->s + 10);
    if (!s) cc_error(C, t, "'%s' is not declared", t->id->s);
    cc_error(C, t, "'%s' cannot be used here", t->id->s);
    return NULL;
}

/* After "(" and before "{": a block whose last expression is the value. */
static Node *ph_block(CC *C) {
    Tok *t = C->t;
    Node *b, *p, **last, *n;
    if (!C->fn) cc_error(C, t, "a block outside of a function");
    b = ps_block(C);
    expect(C, ')');
    n = nd_new(C, N_BLOCK, t, C->base[VOID], b, NULL);
    for (last = &b->a; (p = *last) != NULL && p->next; last = &p->next) {}
    if (p && p->op == S_EXPR && p->a->ty->kind != VOID) { *last = NULL; n->b = nd_rval(C, p->a); n->ty = n->b->ty; }
    return n;
}

/* ---- declarations ---- */

/* Gives a variable its data, once its type is complete. */
static void ph_define(CC *C, Sym *s) {
    int g = ph_global(C, s) - 1;
    int64_t size = ty_size(C, s->tok, s->ty);
    const Type *e = s->ty;
    while (e->kind == ARRAY) e = e->base;
    C->glob[g].size = size;
    C->glob[g].align = ty_align(C, s->tok, s->ty);
    C->glob[g].data = cc_alloc(C, (size_t)size + 1);
    C->glob[g].readonly = (e->q & Q_CONST) && !(e->q & Q_VOLATILE) && s->hasinit;
    C->glob[g].def = 1;
    C->glob[g].isstatic = s->isstatic;
    C->glob[g].hidden = s->hidden;
    C->glob[g].weak = s->weak;
    C->glob[g].tls = s->istls;
    s->defined = 1;
}

static Sym *ph_outer(Sym *list, Ident *id) { for (; list; list = list->next) if (list->name == id) return list; return NULL; }

static Sym *ph_function(CC *C, Tok *name, Type *ty, int st, const Attr *a, int mark) {
    Sym *s = name->id->sym;
    if (s && s->kind != SY_FUNC && sc_here(C, 0, name->id, mark)) cc_error(C, name, "'%s' is declared as something else", name->id->s);
    if (!s || s->kind != SY_FUNC) s = ph_outer(C->funcs, name->id);
    if (!s) {
        s = sym_new(C, SY_FUNC, name, ty);
        *C->funcend = s;
        C->funcend = &s->next;
    } else if (!ty_same(s->ty, ty, 0)) cc_error(C, name, "'%s' was declared with another type", name->id->s);
    if (name->id->sym != s) sc_bind(C, 0, name->id, s);
    if (s->ty->variadic == 2) s->ty = ty;
    if (st & ST_STATIC) s->isstatic = 1;
    if (st & ST_INLINE) s->isinline = 1;
    if ((!(st & ST_INLINE) || st & ST_EXTERN) && !a->gnuinline) s->external = 1;
    ph_attrs(s, a);
    return s;
}

static void ph_body(CC *C, Sym *s, Tok *name, Type *ty, Sym *params) {
    Sym *p, *l;
    int mark = C->nbind;
    if (s->body) cc_error(C, name, "'%s' is defined twice", name->id->s);
    if (ty->variadic == 2) { Type *n = NEW(C, Type); *n = *ty; n->variadic = 0; ty = n; }
    s->ty = ty;
    s->params = params;
    s->tok = name;
    if (ty->base->kind != VOID) ty_size(C, name, ty->base);
    C->fn = s;
    C->inloop = C->inswitch = 0;
    C->sw = NULL;
    for (p = params; p; p = p->next) {
        ty_size(C, p->tok ? p->tok : name, p->ty);
        if (!p->name->len) continue;
        if (sc_here(C, 0, p->name, mark)) cc_error(C, p->tok, "two parameters are named '%s'", p->name->s);
        sc_bind(C, 0, p->name, p);
    }
    s->body = ps_block(C);
    sc_leave(C, mark);
    for (l = s->labels; l; l = l->next) if (!l->val) cc_error(C, l->tok, "there is no label '%s'", l->name->s);
    C->fn = NULL;
}

static Sym *ph_variable(CC *C, Tok *name, Type *ty, int st, const Attr *a, int local, int mark) { /* one that is not on the stack */
    Sym *s = local ? NULL : name->id->sym;
    if (!local && s && s->kind != SY_VAR) cc_error(C, name, "'%s' is declared as something else", name->id->s);
    if (local && st & ST_EXTERN) s = ph_outer(C->externs, name->id);
    if (s) {
        if (!ty_same(s->ty, ty, 0)) cc_error(C, name, "'%s' was declared with another type", name->id->s);
        if (s->ty->kind == ARRAY && s->ty->len < 0) s->ty = ty;
    } else {
        s = sym_new(C, SY_VAR, name, ty);
        s->isglobal = 1;
        s->next = C->externs;
        C->externs = s;
    }
    if (local && st & ST_STATIC) s->name = cc_ident(C, "", 0); /* extern declarations do not mean this one */
    if (name->id->sym != s) sc_bind(C, 0, name->id, s);
    if (st & ST_STATIC) s->isstatic = 1;
    if (st & ST_TLS) s->istls = 1;
    ph_attrs(s, a);
    (void)mark;
    if (accept(C, '=')) {
        if (s->defined) cc_error(C, name, "'%s' is defined twice", name->id->s);
        s->defined = 1; /* the initial value may use its address */
        s->hasinit = 1;
        s->init = in_parse(C, &s->ty);
        gl_init(C, s);
    } else if (!(st & ST_EXTERN)) s->tentative = 1;
    return s;
}

/* A declaration; returns a list of S_DECL, when it is in a function. */
static Node *ph_declare(CC *C, int local) {
    int st = 0, fl = 0, mark = local ? C->scope : 0;
    Attr a;
    Type *base;
    Node *head = NULL, **end = &head;
    memset(&a, 0, sizeof a);
    if (kw(C->t) == K_static_assert) { ph_assert(C); return NULL; }
    pd_attr(C, &a);
    C->sattr = &a;
    base = pd_specs(C, &st, &fl);
    C->sattr = NULL;
    if (accept(C, ';')) return NULL;
    do {
        Tok *name = NULL;
        Attr d = a;
        Type *ty;
        Sym *s, *params = NULL;
        pd_attr(C, &d);
        ty = pd_declarator(C, base, &name, &params);
        if (!name) cc_error(C, C->t, "expected a name");
        ph_tail(C, &d);
        if (d.align && ty->kind != FUNC) { Type *n = NEW(C, Type); *n = *ty; n->align = d.align; ty = n; }
        if (st & ST_TYPEDEF) {
            s = name->id->sym;
            if (s && s->kind == SY_TYPEDEF && sc_here(C, 0, name->id, mark)) { if (!ty_same(s->ty, ty, 1)) cc_error(C, name, "'%s' was declared with another type", name->id->s); }
            else sc_bind(C, 0, name->id, sym_new(C, SY_TYPEDEF, name, ty));
            continue;
        }
        if (ty->kind == FUNC) {
            s = ph_function(C, name, ty, st, &d, mark);
            if (C->t->k == '{' && !local) { ph_body(C, s, name, ty, params); return NULL; }
            continue;
        }
        if (ty->kind == VOID) cc_error(C, name, "a variable cannot be void");
        if (!local || st & (ST_STATIC | ST_EXTERN | ST_TLS)) { ph_variable(C, name, ty, st, &d, local, mark); continue; }
        if (sc_here(C, 0, name->id, mark)) cc_error(C, name, "'%s' is declared twice", name->id->s);
        s = sym_new(C, SY_VAR, name, ty);
        sc_bind(C, 0, name->id, s);
        if (accept(C, '=')) { s->init = in_parse(C, &s->ty); s->hasinit = 1; }
        ty_size(C, name, s->ty);
        if (ty_align(C, name, s->ty) > 16) cc_error(C, name, "a variable inside a function cannot be aligned to more than 16 bytes");
        *end = nd_new(C, S_DECL, name, s->ty, NULL, NULL);
        (*end)->sym = s;
        end = &(*end)->next;
    } while (accept(C, ','));
    expect(C, ';');
    return head;
}

static void ph_finish(CC *C) { /* variables without an initial value */
    Sym *s;
    for (s = C->externs; s; s = s->next) if (s->tentative && !s->defined) {
        if (s->ty->kind == ARRAY && s->ty->len < 0) { Type *n = NEW(C, Type); *n = *s->ty; n->len = 1; s->ty = n; }
        ph_define(C, s);
    }
}
