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
    if (a->noinline) s->noinline = 1;
    if (a->asmname) s->asmname = a->asmname;
    if (a->start) s->start = 1;
    if (a->end) s->end = 1;
    if (a->alias) s->alias = a->alias;
    if (a->section) s->section = a->section;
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

/* A value that is needed several times: the first use calculates it, *again is for the others. */
static Node *ph_once(CC *C, Node *v, Node **again) {
    Sym *s;
    Node *n;
    v = nd_rval(C, v);
    if (nd_isconst(v)) { *again = v; return v; }
    s = sym_new(C, SY_VAR, NULL, v->ty);
    s->init = NEW(C, Init);
    s->init->ty = v->ty; s->init->n = v;
    s->hasinit = 1;
    n = nd_new(C, N_COMPLIT, v->tok, v->ty, NULL, NULL);
    n->sym = s;
    *again = nd_new(C, N_VAR, v->tok, v->ty, NULL, NULL);
    (*again)->sym = s;
    return n;
}
static Node *ph_comma(CC *C, Tok *t, Node *a, Node *b) { return nd_new(C, N_COMMA, t, b->ty, a, b); }

static Node *ph_hidden(CC *C, Node *n) { /* a variable with this value, declared before what is being declared */
    Sym *s;
    Node *d;
    if (n->op == N_ICONST) return n;
    s = sym_new(C, SY_VAR, NULL, n->ty);
    s->init = NEW(C, Init);
    s->init->ty = n->ty; s->init->n = n;
    s->hasinit = 1;
    d = nd_new(C, S_DECL, n->tok, n->ty, NULL, NULL);
    d->sym = s;
    *C->vlapre = d;
    C->vlapre = &d->next;
    d = nd_new(C, N_VAR, n->tok, n->ty, NULL, NULL);
    d->sym = s;
    return d;
}

static Node *ph_elvis(CC *C, Tok *t, Node *a) { /* a ?: b */
    Node *again;
    next(C);
    a = ph_once(C, a, &again);
    return nd_ternary(C, t, a, again, px_assign(C));
}

static Node *ph_unary(CC *C, Tok *t) {
    Node *n;
    int k = kw(t);
    next(C);
    if (t->k == T_LAND) { /* &&label */
        if (C->t->k != T_ID || !C->fn) cc_error(C, C->t, "expected a label");
        n = nd_new(C, N_LABADDR, t, ty_ptr(C, C->base[VOID]), NULL, NULL);
        n->sym = ps_label(C, C->t);
        C->fn->noinline = 1;
        next(C);
        return n;
    }
    n = px_unary(C); /* __real__ or __imag__ */
    if (n->ty->kind != CPLX) { n = nd_rval(C, n); if (!ty_isarith(n->ty)) cc_error(C, t, "invalid operand"); return k == K_real ? n : nd_cast(C, t, nd_int(C, t, C->base[INT], 0), n->ty); }
    n = nd_new(C, N_SWZ, t, ty_qual(C, n->ty->base, n->ty->q, n->ty->as), n, NULL);
    n->swz[0] = k == K_imag;
    return n;
}

static int ph_label(CC *C, Node *n) { /* the global that stands for the address of a label */
    Sym *s = n->sym;
    if (!s->global) {
        Global *g;
        s->global = glob_new(C, 1, 1);
        g = &C->glob[s->global - 1];
        g->isfunc = g->def = g->isstatic = g->label = 1;
    }
    return s->global;
}

static Node *ph_tounion(CC *C, Tok *t, Type *ty, Node *a) {
    Field *f;
    for (f = ty->rec->fields; f; f = f->next) if (ty_same(ty_plain(C, f->ty), a->ty, 0)) {
        Sym *s = sym_new(C, SY_VAR, NULL, ty_plain(C, ty));
        Node *n = nd_new(C, N_COMPLIT, t, s->ty, NULL, NULL);
        s->init = NEW(C, Init);
        s->init->ty = a->ty; s->init->n = a;
        s->hasinit = 1;
        n->sym = s;
        return n;
    }
    cc_error(C, t, "cannot cast '%s' to '%s'", ty_str(C, a->ty), ty_str(C, ty));
    return a;
}

static Node *ph_lib(CC *C, Tok *t, const char *name, Node *a, Node *b, Node *c) { /* a call of a function in host_lib.c */
    Sym *s = cc_id(C, name)->sym;
    Node *n, *v[3], **end;
    Field *f;
    int i;
    if (!s) cc_error(C, t, "internal: no '%s'", name);
    n = nd_new(C, N_CALL, t, s->ty->base, NULL, NULL);
    n->sym = s;
    n->cty = s->ty;
    end = &n->a;
    v[0] = a; v[1] = b; v[2] = c;
    for (i = 0, f = s->ty->params; f; f = f->next, i++) { Node *k = NEW(C, Node); *k = *nd_cast(C, t, v[i], f->ty); k->next = NULL; *end = k; end = &k->next; }
    return n;
}

/* a op= b as *p = *p op b, for what N_ASGOP cannot do. */
static Node *ph_asgop(CC *C, Tok *t, int op, Node *a, Node *b) {
    Node *p, *q;
    p = ph_once(C, nd_addr(C, t, a), &q);
    b = nd_rval(C, b);
    if (!nd_isconst(b)) { Node *k; b = ph_once(C, b, &k); p = ph_comma(C, t, b, p); b = k; }
    return ph_comma(C, t, p, nd_assign(C, t, nd_deref(C, t, q), nd_bin(C, t, op, nd_deref(C, t, q), b)));
}

static Node *ph_arg(CC *C, Node *n) { /* an argument whose parameter has no type */
    n = nd_rval(C, n);
    if (n->ty->kind == FLOAT) return nd_cast(C, n->tok, n, C->base[DOUBLE]);
    if (n->ty->kind == VOID) cc_error(C, n->tok, "an argument cannot be void");
    return nd_promote(C, n);
}

static Node *ph_foldbits(CC *C, Tok *t, Node *n) { /* functions about the bits of a constant */
    const char *s = n->sym->name->s + 10;
    uint64_t v = (uint64_t)n->a->i, r = 0;
    int bits = ty_bits(n->a->ty), i, ones = 0, low = bits, high = -1;
    if (bits > 64) return n;
    if (bits < 64) v &= ((uint64_t)1 << bits) - 1;
    for (i = 0; i < bits; i++) if (v >> i & 1) { ones++; high = i; if (low == bits) low = i; }
    if (!strncmp(s, "bswap", 5)) { for (i = 0; i < bits; i += 8) r = r << 8 | (v >> i & 255); return nd_int(C, t, n->ty, (int64_t)r); }
    if (!strncmp(s, "popcount", 8)) return nd_int(C, t, n->ty, ones);
    if (!strncmp(s, "parity", 6)) return nd_int(C, t, n->ty, ones & 1);
    if (!strncmp(s, "ffs", 3)) return nd_int(C, t, n->ty, v ? low + 1 : 0);
    if (!strncmp(s, "ctz", 3) && v) return nd_int(C, t, n->ty, low);
    if (!strncmp(s, "clz", 3) && v) return nd_int(C, t, n->ty, bits - 1 - high);
    if (!strcmp(s, "abs") || !strcmp(s, "labs") || !strcmp(s, "llabs")) return nd_int(C, t, n->ty, n->a->i < 0 ? (int64_t)(0 - (uint64_t)n->a->i) : n->a->i);
    return n;
}

static Node *ph_call(CC *C, Tok *t, Node *fn) { /* after the '(' */
    Node *n, **end, *a, *k;
    Type *ft;
    Field *f;
    fn = nd_rval(C, fn);
    if (fn->ty->kind != PTR || fn->ty->base->kind != FUNC) cc_error(C, t, "'%s' is not a function", ty_str(C, fn->ty));
    ft = fn->ty->base;
    n = nd_new(C, N_CALL, t, ty_plain(C, ft->base), NULL, fn);
    { Node **pre = C->vlapre; C->vlapre = NULL;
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
    C->vlapre = pre; }
    if (f && ft->variadic != 2) cc_error(C, t, "too few arguments");
    expect(C, ')');
    if (n->ty->kind == STRUCT) ty_size(C, t, n->ty);
    if (n->sym && !n->sym->body && n->a && !n->a->next && n->ty->kind == PTR && !strcmp(n->sym->name->s, "alloca")) {
        C->fn->noinline = C->fn->hasalloca = 1;
        return nd_new(C, N_ALLOCA, t, n->ty, nd_cast(C, t, n->a, C->t_size), NULL);
    }
    if (n->sym && n->sym->prelude && n->a && !n->a->next && n->a->op == N_ICONST && !strncmp(n->sym->name->s, "__builtin_", 10)) return ph_foldbits(C, t, n);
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

/* ---- atomic operations ---- */

static Node *at_new(CC *C, Tok *t, int sub, Node *p, Node *b, Node *c) { /* the old value of *p; see g_hostatomic */
    Type *ty = ty_plain(C, p->ty->base);
    Node *n;
    b = b ? nd_ccast(C, t, ty, b) : NULL;
    c = c ? nd_ccast(C, t, ty, c) : NULL;
    n = nd_new(C, N_ATOMIC, t, ty, p, b);
    n->c = c;
    n->sub = (uint8_t)sub;
    return n;
}
static int at_scalar(CC *C, Type *ty) { return ty_isscalar(ty) && ty->kind < LDBL && ty_size(C, NULL, ty) <= 8; }

/* a op= b and so on for an _Atomic object; op -1 for an assignment. post: the new value is wanted. */
static Node *ph_atomicop(CC *C, Tok *t, int op, Node *a, Node *b, int post) {
    Node *n, *x, probe, *p = nd_addr(C, t, a);
    if (op < 0) {
        Node *again;
        b = ph_once(C, nd_conv(C, t, b, ty_plain(C, a->ty), "assignment"), &again);
        return ph_comma(C, t, ph_comma(C, t, b, at_new(C, t, AT_XCHG, p, again, NULL)), again);
    }
    probe = *nd_new(C, N_DEREF, t, ty_plain(C, a->ty), a, NULL);
    b = nd_rval(C, b);
    x = nd_bin(C, t, op, &probe, b);
    n = nd_new(C, N_ATOMIC, t, ty_plain(C, a->ty), p, x->b);
    n->label = op + 1;
    n->cty = x->a->ty;
    n->i = x->op == N_PADD ? x->i : 0;
    n->post = (uint8_t)post;
    return n;
}

/* A structure as a number of the same size, or back. */
static Node *at_pun(CC *C, Node *v, Type *to) {
    Node *k, *again, *n;
    if (ty_same(ty_plain(C, v->ty), to, 0)) return v;
    if (v->ty->kind != STRUCT && to->kind != STRUCT) return nd_ccast(C, v->tok, to, v);
    k = ph_once(C, v, &again);
    if (nd_isconst(k)) { /* needs a place in memory */
        Sym *s = sym_new(C, SY_VAR, NULL, v->ty);
        s->init = NEW(C, Init); s->init->ty = v->ty; s->init->n = v; s->hasinit = 1;
        k = nd_new(C, N_COMPLIT, v->tok, v->ty, NULL, NULL); again = nd_new(C, N_VAR, v->tok, v->ty, NULL, NULL);
        k->sym = again->sym = s;
    }
    n = nd_addr(C, v->tok, again);
    n = nd_deref(C, v->tok, nd_ccast(C, v->tok, ty_ptr(C, to), n));
    return ph_comma(C, v->tok, k, nd_rval(C, n));
}
static Node *ph_atomic(CC *C, Tok *t, const char *s) { /* after "(": __atomic_... and __sync_..., s without the underscores */
    static const char *const ops[] = {"add", "sub", "and", "or", "xor", "nand"};
    static const uint8_t at[] = {AT_ADD, AT_SUB, AT_AND, AT_OR, AT_XOR, AT_NAND}, bin[] = {O_ADD, O_SUB, O_AND, O_OR, O_XOR, O_AND};
    int sync = s[0] == 's', na = 0, i, size, relaxed;
    Node *a[8] = {0}, *n, *x, *old;
    Type *ty, *whole = NULL;
    const char *name = s + (sync ? 5 : 7);
    char w[40];
    for (; C->t->k != ')'; ) { if (na == 8) cc_error(C, t, "too many arguments"); a[na++] = nd_rval(C, px_assign(C)); if (!accept(C, ',')) break; }
    expect(C, ')');
    if (!strcmp(name, "synchronize") || !strcmp(name, "thread_fence")) { n = nd_new(C, N_ATOMIC, t, C->base[VOID], NULL, NULL); n->i = sync || !na || a[0]->op != N_ICONST || a[0]->i >= 5; return n; }
    if (!strcmp(name, "signal_fence")) { n = nd_new(C, N_ATOMIC, t, C->base[VOID], NULL, NULL); return n; }
    if (!strcmp(name, "always_lock_free") || !strcmp(name, "is_lock_free")) return nd_int(C, t, C->base[BOOL], na && a[0]->op == N_ICONST && (a[0]->i == 1 || a[0]->i == 2 || a[0]->i == 4 || a[0]->i == 8));
    if (!na || a[0]->ty->kind != PTR) cc_error(C, t, "expected a pointer");
    ty = ty_plain(C, a[0]->ty->base);
    if (!strcmp(name, "test_and_set")) { a[0] = nd_ccast(C, t, ty_ptr(C, C->base[UCHAR]), a[0]); return nd_cast(C, t, at_new(C, t, AT_XCHG, a[0], nd_int(C, t, C->base[INT], 1), NULL), C->base[BOOL]); }
    if (!strcmp(name, "clear")) { a[0] = nd_ccast(C, t, ty_ptr(C, C->base[UCHAR]), a[0]); return nd_cast(C, t, at_new(C, t, AT_XCHG, a[0], nd_int(C, t, C->base[INT], 0), NULL), C->base[VOID]); }
    size = (int)ty_size(C, t, ty);
    if (!at_scalar(C, ty)) { /* a structure: as a number of the same size */
        int k = size == 1 ? UCHAR : size == 2 ? USHORT : size == 4 ? UINT : size == 8 ? ULONG : -1;
        if (k < 0) cc_error(C, t, "atomic operations on %d bytes are not supported", size);
        whole = ty;
        ty = C->base[k];
        for (i = 0; i < na; i++) if (a[i]->ty->kind == PTR) a[i] = nd_ccast(C, t, ty_ptr(C, ty), a[i]); else if (a[i]->ty->kind == STRUCT) a[i] = at_pun(C, a[i], ty);
    }
    relaxed = na > 2 && a[2]->op == N_ICONST && (a[2]->i == 0 || a[2]->i == 3);
    if (!strcmp(name, "load_n") || !strcmp(name, "load")) {
        n = nd_rval(C, nd_deref(C, t, nd_ccast(C, t, ty_ptr(C, ty_qual(C, ty, Q_VOLATILE, 0)), a[0])));
        return name[4] ? whole ? at_pun(C, n, whole) : n : nd_assign(C, t, nd_deref(C, t, a[1]), n);
    }
    if (!strcmp(name, "store_n") || !strcmp(name, "store") || !strcmp(name, "lock_release")) {
        x = name[0] == 'l' ? nd_int(C, t, C->base[INT], 0) : name[5] ? a[1] : nd_rval(C, nd_deref(C, t, a[1]));
        if (relaxed || name[0] == 'l') return nd_ccast(C, t, C->base[VOID], nd_assign(C, t, nd_deref(C, t, nd_ccast(C, t, ty_ptr(C, ty_qual(C, ty, Q_VOLATILE, 0)), a[0])), nd_ccast(C, t, ty, x)));
        return nd_ccast(C, t, C->base[VOID], at_new(C, t, AT_XCHG, a[0], x, NULL));
    }
    if (!strcmp(name, "exchange_n") || !strcmp(name, "lock_test_and_set")) { n = at_new(C, t, AT_XCHG, a[0], a[1], NULL); return whole ? at_pun(C, n, whole) : n; }
    if (!strcmp(name, "exchange")) return nd_ccast(C, t, C->base[VOID], nd_assign(C, t, nd_deref(C, t, a[2]), at_new(C, t, AT_XCHG, a[0], nd_rval(C, nd_deref(C, t, a[1])), NULL)));
    if (!strcmp(name, "val_compare_and_swap")) return at_new(C, t, AT_CAS, a[0], a[1], a[2]);
    if (!strcmp(name, "bool_compare_and_swap")) { a[1] = ph_once(C, nd_ccast(C, t, ty, a[1]), &x); return nd_bin(C, t, O_EQ, at_new(C, t, AT_CAS, a[0], a[1], a[2]), x); }
    if (!strncmp(name, "compare_exchange", 16)) { /* (old = cas(p, want = *e, d)) == want ? 1 : (*e = old, 0) */
        Node *e, *want, *w1, *o1;
        a[1] = ph_once(C, a[1], &e);
        x = name[16] ? a[2] : nd_rval(C, nd_deref(C, t, a[2]));
        w1 = ph_once(C, nd_rval(C, nd_deref(C, t, a[1])), &want);
        o1 = ph_once(C, at_new(C, t, AT_CAS, a[0], w1, x), &old);
        return nd_ternary(C, t, nd_bin(C, t, O_EQ, ty->kind == FLOAT || ty->kind == DOUBLE ? o1 : o1, want), nd_int(C, t, C->base[BOOL], 1), ph_comma(C, t, nd_assign(C, t, nd_deref(C, t, e), old), nd_int(C, t, C->base[BOOL], 0)));
    }
    for (i = 0; i < 6; i++) {
        Node *b;
        snprintf(w, sizeof w, sync ? "fetch_and_%s" : "fetch_%s", ops[i]);
        if (!strcmp(name, w)) return at_new(C, t, at[i], a[0], a[1], NULL);
        snprintf(w, sizeof w, sync ? "%s_and_fetch" : "%s_fetch", ops[i]);
        if (strcmp(name, w)) continue;
        a[1] = ph_once(C, nd_ccast(C, t, ty->kind == PTR ? C->base[LONG] : ty, a[1]), &b);
        x = at_new(C, t, at[i], a[0], a[1], NULL);
        if (ty->kind == PTR) x = nd_ccast(C, t, C->base[LONG], x);
        x = nd_bin(C, t, bin[i], x, b);
        return nd_ccast(C, t, ty, at[i] == AT_NAND ? nd_un(C, t, O_NOT, x) : x);
    }
    cc_error(C, t, "'%s' is not supported", t->id->s);
    return NULL;
}

static Node *ph_vector(CC *C, Tok *t, const char *s, Node **a, int na) {
    Node *n, *k;
    int i;
    if (strcmp(s, "shuffle") || (na != 2 && na != 3)) return NULL;
    if (a[0]->ty->kind != VEC || a[na - 1]->ty->kind != VEC || (na == 3 && !ty_same(a[0]->ty, a[1]->ty, 0))) cc_error(C, t, "these are not vectors that can be shuffled");
    n = nd_new(C, N_BUILTIN, t, ty_vec(C, a[0]->ty->base->kind, (int)a[na - 1]->ty->len), NULL, NULL);
    n->sub = na == 2 ? B_SHUFFLE : B_SHUFFLE2;
    for (i = na - 1; i >= 0; i--) { k = NEW(C, Node); *k = *a[i]; k->next = n->a; n->a = k; }
    return n;
}

/* add_overflow(a, b, p), uaddl_overflow(..), mul_overflow_p(..) and so on */
static Node *ph_overflow(CC *C, Tok *t, const char *s, Node **a, int na) {
    static const struct { const char *s; int k; } pre[] = {{"s", INT}, {"u", UINT}};
    const char *p = s;
    int op, k = 0, ask, un;
    size_t n = strlen(s);
    Type *to, *wide;
    Node *x, *y, *v, *q;
    if (na != 3 || !strstr(s, "_overflow")) return NULL;
    ask = n > 2 && !strcmp(s + n - 2, "_p");
    if (strncmp(p, "add", 3) && strncmp(p, "sub", 3) && strncmp(p, "mul", 3)) { k = p[0] == 's' ? pre[0].k : p[0] == 'u' ? pre[1].k : 0; p++; if (!k) return NULL; }
    op = !strncmp(p, "add", 3) ? O_ADD : !strncmp(p, "sub", 3) ? O_SUB : !strncmp(p, "mul", 3) ? O_MUL : -1;
    if (op < 0) return NULL;
    if (k && p[3] == 'l') k += LONG - INT;
    if (!ask && a[2]->ty->kind != PTR) cc_error(C, t, "expected a pointer");
    to = ty_plain(C, ask ? a[2]->ty : a[2]->ty->base);
    if (k) { a[0] = nd_cast(C, t, a[0], C->base[k]); a[1] = nd_cast(C, t, a[1], C->base[k]); }
    a[0] = nd_promote(C, a[0]); a[1] = nd_promote(C, a[1]);
    if (!ty_isint(a[0]->ty) || !ty_isint(a[1]->ty) || !ty_isint(to) || ty_is128(a[0]->ty) || ty_is128(a[1]->ty)) cc_error(C, t, "'%s' cannot take these types", t->id->s);
    un = ty_isuns(a[0]->ty->kind) && ty_isuns(a[1]->ty->kind);
    wide = C->base[ty_bits(a[0]->ty) <= 32 && ty_bits(a[1]->ty) <= 32 && !(op == O_MUL && un) ? LONG : op == O_MUL && un ? UINT128 : INT128];
    x = nd_bin(C, t, op, nd_cast(C, t, a[0], wide), nd_cast(C, t, a[1], wide));
    x = ph_once(C, x, &y);
    v = nd_cast(C, t, y, to);
    q = to->kind == ULONG && wide->kind == LONG ? nd_bin(C, t, O_LT, y, nd_int(C, t, C->base[INT], 0)) : nd_bin(C, t, O_NE, nd_cast(C, t, v, wide), y);
    if (ask) return ph_comma(C, t, nd_new(C, N_CAST, t, C->base[VOID], x, NULL), q);
    return ph_comma(C, t, nd_assign(C, t, nd_deref(C, t, a[2]), nd_cast(C, t, x, to)), q);
}

static void ph_lane(CC *C, Tok *t, Node ***e, const Type *ty, int64_t k) { /* one more lane number, for vectors of type ty */
    int bits = ty->kind == VEC ? ty_bits(ty->base) : 32;
    Node *n = NEW(C, Node);
    *n = *nd_int(C, t, C->base[bits == 8 ? CHAR : bits == 16 ? SHORT : bits == 32 ? INT : LONG], k < 0 ? 0 : k);
    **e = n; *e = &n->next;
}
static Node *ph_shufflevector(CC *C, Tok *t, Node *a, Node *b, Node *m, int n, Node **v) { /* m: the lane numbers */
    if (a->ty->kind != VEC || !ty_same(a->ty, b->ty, 0) || !n || n > 64) cc_error(C, t, "these are not vectors that can be shuffled");
    m->ty = ty_vec(C, m->a->ty->kind, n);
    v[0] = a; v[1] = b; v[2] = m;
    return ph_vector(C, t, "shuffle", v, 3);
}

static Node *ph_builtin(CC *C, Tok *t, const char *s) { /* s: the name without __builtin_ */
    static const char *const own[] = {"va_", "nan", "alloca", "is", "finite", "signbit", "conj", "creal", "cimag", "huge_val", "inf"}; /* these never call a function */
    int i;
    Node *a[6], *n;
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
    if (!strcmp(s, "choose_expr")) {
        int64_t v = px_const(C);
        expect(C, ','); a[0] = px_assign(C); expect(C, ','); a[1] = px_assign(C); expect(C, ')');
        return a[v == 0];
    }
    if (!strcmp(s, "convertvector")) {
        Type *ty;
        a[0] = nd_rval(C, px_assign(C)); expect(C, ','); ty = ty_plain(C, pd_typename(C)); expect(C, ')');
        if (ty->kind != VEC || a[0]->ty->kind != VEC || ty->len != a[0]->ty->len) cc_error(C, t, "these are not two vectors of the same length");
        return nd_new(C, N_CONVERT, t, ty, a[0], NULL);
    }
    if (!strcmp(s, "shufflevector")) {
        Node *m = nd_new(C, N_VECLIT, t, NULL, NULL, NULL), **e = &m->a, *v[3];
        int64_t k;
        a[0] = nd_rval(C, px_assign(C)); expect(C, ','); a[1] = nd_rval(C, px_assign(C));
        while (accept(C, ',')) { k = px_const(C); ph_lane(C, t, &e, a[0]->ty, k); na++; }
        expect(C, ')');
        return ph_shufflevector(C, t, a[0], a[1], m, na, v);
    }
    if (!strncmp(s, "atomic_", 7) || !strncmp(s, "sync_", 5)) return ph_atomic(C, t, s);
    if (!strcmp(s, "va_arg")) {
        Type *ty;
        a[0] = nd_rval(C, px_assign(C));
        expect(C, ',');
        ty = ty_plain(C, pd_typename(C));
        expect(C, ')');
        if (ty->kind == FLOAT || (ty_isint(ty) && ty->kind < INT)) cc_warn(C, t, "'%s' becomes a larger type when it is passed to '...'", ty_str(C, ty));
        if (ty->kind == FLOAT || (ty_isint(ty) && ty->kind < INT)) return nd_cast(C, t, nd_new(C, N_VAARG, t, C->base[ty->kind == FLOAT ? DOUBLE : INT], a[0], NULL), ty);
        return nd_new(C, N_VAARG, t, ty, a[0], NULL);
    }
    f = cc_id(C, s)->sym;
    for (i = 0; i < (int)(sizeof own / sizeof *own) && strncmp(s, own[i], strlen(own[i])); i++) {}
    if (f && f->kind == SY_FUNC && !f->isstatic && i == (int)(sizeof own / sizeof *own)) { /* __builtin_memcpy and so on, if they were declared */
        n = nd_new(C, N_FUNC, t, f->ty, NULL, NULL);
        n->sym = f;
        return ph_call(C, t, n);
    }
    while (C->t->k != ')') {
        if (na == 6) cc_error(C, t, "'%s' is not supported", t->id->s);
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
    if (na >= 2 && !strncmp(s, "expect", 6)) {
        a[0] = nd_conv(C, t, a[0], C->base[LONG], "argument");
        if (nd_isconst(a[1])) return a[0];
        a[0] = ph_once(C, a[0], &n);
        return ph_comma(C, t, ph_comma(C, t, a[0], a[1]), n);
    }
    if (na == 1 && !strcmp(s, "constant_p")) return nd_int(C, t, C->base[INT], nd_isconst(a[0]));
    if (na == 0 && (!strcmp(s, "unreachable") || !strcmp(s, "trap"))) return nd_new(C, N_TRAP, t, C->base[VOID], NULL, NULL);
    if (na == 0 && (!strcmp(s, "huge_val") || !strcmp(s, "inf"))) return nd_flo(C, t, C->base[DOUBLE], HUGE_VAL);
    if (na == 0 && (!strcmp(s, "huge_valf") || !strcmp(s, "inff"))) return nd_flo(C, t, C->base[FLOAT], HUGE_VAL);
    if (na == 1 && (!strcmp(s, "signbit") || !strcmp(s, "signbitf") || !strcmp(s, "signbitl"))) {
        int f = s[7] == 'f';
        Type *ty = C->base[f ? FLOAT : DOUBLE], *it = C->base[f ? INT : LONG];
        return nd_bin(C, t, O_LT, nd_new(C, N_BITS, t, it, nd_conv(C, t, a[0], ty, "argument"), NULL), nd_int(C, t, it, 0));
    }
    if (na == 1 && !strcmp(s, "alloca")) { C->fn->noinline = C->fn->hasalloca = 1; return nd_new(C, N_ALLOCA, t, ty_ptr(C, C->base[VOID]), nd_conv(C, t, a[0], C->t_size, "argument"), NULL); }
    if (na == 2 && !strcmp(s, "alloca_with_align")) { C->fn->noinline = C->fn->hasalloca = 1; return nd_new(C, N_ALLOCA, t, ty_ptr(C, C->base[VOID]), nd_conv(C, t, a[0], C->t_size, "argument"), NULL); }
    if (na == 1 && (!strcmp(s, "return_address") || !strcmp(s, "frame_address"))) {
        if (s[0] == 'r' ? a[0]->op != N_ICONST || a[0]->i : a[0]->op != N_ICONST || a[0]->i) return nd_conv(C, t, nd_int(C, t, C->base[INT], 0), ty_ptr(C, C->base[VOID]), "value");
        C->fn->noinline = 1;
        n = nd_new(C, N_FRAMEADDR, t, ty_ptr(C, C->base[VOID]), NULL, NULL);
        n->i = s[0] == 'r';
        return n;
    }
    if (na == 1 && !strcmp(s, "extract_return_addr")) return a[0];
    if (na >= 1 && !strcmp(s, "prefetch")) return nd_ccast(C, t, C->base[VOID], a[0]);
    if (na == 1 && !strcmp(s, "classify_type")) { int k = a[0]->ty->kind; return nd_int(C, t, C->base[INT], ty_isint(a[0]->ty) ? 1 : k == PTR ? 5 : ty_isflo(a[0]->ty) ? 8 : k == CPLX ? 9 : k == STRUCT ? 12 + a[0]->ty->rec->isunion : 0); }
    if (na >= 2 && !strcmp(s, "assume_aligned")) return a[0];
    if (na == 1 && !strncmp(s, "conj", 4) && a[0]->ty->kind == CPLX) return nd_un(C, t, O_NOT, a[0]);
    if (na == 1 && (!strncmp(s, "creal", 5) || !strncmp(s, "cimag", 5)) && a[0]->ty->kind == CPLX) { n = nd_new(C, N_SWZ, t, a[0]->ty->base, a[0], NULL); n->swz[0] = s[1] == 'i'; return n; }
    if (na == 2 && !strcmp(s, "object_size")) return nd_int(C, t, C->t_size, a[1]->i & 2 ? 0 : -1);
    if (na == 3 && !strcmp(s, "expect_with_probability")) return nd_conv(C, t, a[0], C->base[LONG], "argument");
    if (na == 2 && !strcmp(s, "complex")) { Type *c = ty_common(C, a[0]->ty, a[1]->ty); return nd_cplx(C, t, c, nd_cast(C, t, a[0], c), nd_cast(C, t, a[1], c)); }
    if (na == 2 && !strncmp(s, "is", 2)) { /* comparisons without exceptions */
        static const struct { const char *s; int op; } r[] = {{"isgreater", O_GT}, {"isgreaterequal", O_GE}, {"isless", O_LT}, {"islessequal", O_LE}};
        Node *x, *y;
        size_t i;
        for (i = 0; i < sizeof r / sizeof *r; i++) if (!strcmp(s, r[i].s)) return nd_bin(C, t, r[i].op, a[0], a[1]);
        a[0] = ph_once(C, a[0], &x);
        a[1] = ph_once(C, a[1], &y);
        if (!strcmp(s, "islessgreater")) return nd_logic(C, t, N_LOR, nd_bin(C, t, O_LT, a[0], a[1]), nd_bin(C, t, O_GT, x, y));
        if (!strcmp(s, "isunordered")) return nd_lnot(C, t, nd_logic(C, t, N_LOR, nd_bin(C, t, O_LE, a[0], a[1]), nd_bin(C, t, O_GT, x, y)));
    }
    if (na == 1 && !strncmp(s, "is", 2) && strlen(s) < 8 && s[strlen(s) - 1] != 'n' && s[strlen(s) - 1] != 'e' && s[strlen(s) - 1] != 'h' && strchr("fl", s[strlen(s) - 1]) && strcmp(s, "isnormal") && strcmp(s, "isinf")) { static char w[8]; strcpy(w, s); w[strlen(w) - 1] = 0; s = w; } /* isnanf, isinfl */
    if (na == 1 && !strncmp(s, "is", 2) && ty_isarith(a[0]->ty)) {
        Type *ty = ty_isflo(a[0]->ty) ? a[0]->ty : C->base[DOUBLE];
        Node *x, *v = ph_once(C, nd_cast(C, t, a[0], ty), &x), *max = nd_flo(C, t, ty, HUGE_VAL), *min = nd_flo(C, t, ty, -HUGE_VAL);
        if (!strcmp(s, "isnan")) return nd_bin(C, t, O_NE, v, x);
        if (!strcmp(s, "isinf")) return nd_logic(C, t, N_LOR, nd_bin(C, t, O_EQ, v, max), nd_bin(C, t, O_EQ, x, min));
        if (!strcmp(s, "isinf_sign")) return nd_bin(C, t, O_SUB, nd_bin(C, t, O_EQ, v, max), nd_bin(C, t, O_EQ, x, min));
        if (!strcmp(s, "isfinite") || !strcmp(s, "finite")) return nd_logic(C, t, N_LAND, nd_bin(C, t, O_LT, v, max), nd_bin(C, t, O_GT, x, min));
        if (!strcmp(s, "isnormal")) {
            long double least = ty->kind == FLOAT ? 0x1p-126L : ty->kind == DOUBLE ? 0x1p-1022L : LDBL_MIN;
            Node *in = nd_logic(C, t, N_LAND, nd_bin(C, t, O_LT, v, max), nd_bin(C, t, O_GT, x, min));
            return nd_logic(C, t, N_LAND, in, nd_logic(C, t, N_LOR, nd_bin(C, t, O_GE, x, nd_flo(C, t, ty, least)), nd_bin(C, t, O_LE, x, nd_flo(C, t, ty, -least))));
        }
    }
    if (na == 6 && !strcmp(s, "fpclassify")) { /* what it returns for a NaN, infinite, normal, subnormal, 0; the number */
        Type *ty = ty_isflo(a[5]->ty) ? a[5]->ty : C->base[DOUBLE];
        long double least = ty->kind == FLOAT ? 0x1p-126L : ty->kind == DOUBLE ? 0x1p-1022L : LDBL_MIN;
        Node *x, *v = ph_once(C, nd_cast(C, t, a[5], ty), &x);
        Node *big = nd_logic(C, t, N_LOR, nd_bin(C, t, O_EQ, x, nd_flo(C, t, ty, HUGE_VAL)), nd_bin(C, t, O_EQ, x, nd_flo(C, t, ty, -HUGE_VAL)));
        Node *norm = nd_logic(C, t, N_LOR, nd_bin(C, t, O_GE, x, nd_flo(C, t, ty, least)), nd_bin(C, t, O_LE, x, nd_flo(C, t, ty, -least)));
        return nd_ternary(C, t, nd_bin(C, t, O_NE, v, x), a[0], nd_ternary(C, t, big, a[1], nd_ternary(C, t, norm, a[2], nd_ternary(C, t, nd_bin(C, t, O_EQ, x, nd_flo(C, t, ty, 0)), a[4], a[3]))));
    }
    if (na == 0 && !strcmp(s, "huge_vall")) return nd_flo(C, t, C->base[LDBL], HUGE_VAL);
    if (na == 0 && !strcmp(s, "infl")) return nd_flo(C, t, C->base[LDBL], HUGE_VAL);
    if (na == 1 && (!strcmp(s, "nanl") || !strcmp(s, "nansl"))) return nd_flo(C, t, C->base[LDBL], NAN);
    if (na == 1 && (!strcmp(s, "nans") || !strcmp(s, "nansf"))) return nd_flo(C, t, C->base[s[4] ? FLOAT : DOUBLE], NAN);
    if ((n = ph_overflow(C, t, s, a, na)) != NULL) return n;
    if ((n = ph_vector(C, t, s, a, na)) != NULL) return n;
    if (na == 1 && !strcmp(s, "nan")) return nd_flo(C, t, C->base[DOUBLE], NAN);
    if (na == 1 && !strcmp(s, "nanf")) return nd_flo(C, t, C->base[FLOAT], NAN);
    cc_error(C, t, "'%s' is not supported", t->id->s);
    return NULL;
}

static Sym *ph_function(CC *C, Tok *name, Type *ty, int st, const Attr *a, int mark);
/* A name that is neither a variable nor an enumerator. */
static Node *ph_name(CC *C, Tok *t, Sym *s) {
    Node *n;
    if (s && s->kind == SY_FUNC) { n = nd_new(C, N_FUNC, t, s->ty, NULL, NULL); n->sym = s; return n; }
    if (!s && C->fn && (!strcmp(t->id->s, "__func__") || !strcmp(t->id->s, "__FUNCTION__") || !strcmp(t->id->s, "__PRETTY_FUNCTION__"))) return px_name(C, t, C->fn->name->s);
    if (!s && !strncmp(t->id->s, "__builtin_", 10) && C->t->k == '(') return ph_builtin(C, t, t->id->s + 10);
    if (!s && (!strncmp(t->id->s, "__atomic_", 9) || !strncmp(t->id->s, "__sync_", 7)) && C->t->k == '(') { next(C); return ph_atomic(C, t, t->id->s + 2); }
    if (!s && C->t->k == '(' && !strcmp(t->id->s, "alloca")) return ph_builtin(C, t, "alloca");
    if (!s && C->t->k == '(') { /* called without a declaration */
        char name[200];
        Sym *b;
        Type *ty;
        Attr none = {0};
        snprintf(name, sizeof name, "__builtin_%s", t->id->s);
        b = cc_id(C, name)->sym;
        if (b && b->kind == SY_FUNC && !b->isstatic) ty = b->ty; else { ty = ty_new(C, FUNC, C->base[INT]); ty->variadic = 2; }
        cc_warn(C, t, "'%s' is not declared", t->id->s);
        s = ph_function(C, t, ty, 0, &none, 0);
        n = nd_new(C, N_FUNC, t, s->ty, NULL, NULL);
        n->sym = s;
        return n;
    }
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
    C->glob[g].section = s->section;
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
    if (s->ty->variadic == 2 && !s->body) s->ty = ty;
    if (st & ST_STATIC) s->isstatic = 1;
    if (st & ST_INLINE) s->isinline = 1;
    if (a->gnuinline) { s->gnuinline = 1; s->external = 0; } /* also after a plain declaration */
    if ((!(st & ST_INLINE) || st & ST_EXTERN) && !s->gnuinline) s->external = 1;
    ph_attrs(s, a);
    return s;
}

static Type *ph_fixsize(CC *C, Type *ty) { /* sizes that depend on parameters are calculated once, when the function begins */
    Type *n;
    if (ty->kind != PTR && ty->kind != ARRAY) return ty;
    n = NEW(C, Type);
    *n = *ty;
    n->base = ph_fixsize(C, ty->base);
    if (n->vsize) n->vsize = ph_hidden(C, n->vsize);
    return n;
}

static void ph_body(CC *C, Sym *s, Tok *name, Type *ty, Sym *params) {
    Sym *p, *l;
    Node *first = NULL, *e;
    int mark = C->nbind;
    if (s->body) cc_error(C, name, "'%s' is defined twice", name->id->s);
    if (ty->variadic != 2 || s->ty->variadic == 2) s->ty = ty;
    s->params = params;
    s->tok = name;
    if (ty->base->kind != VOID) ty_size(C, name, ty->base);
    if (params && params->knr) for (p = params; p; p = p->next) p->knr = 1;
    C->fn = s;
    C->inloop = C->inswitch = 0;
    C->sw = NULL;
    C->vlasp = NULL;
    for (p = params; p; p = p->next) {
        ty_size(C, p->tok ? p->tok : name, p->ty);
        if (!p->name->len) continue;
        if (sc_here(C, 0, p->name, mark)) cc_error(C, p->tok, "two parameters are named '%s'", p->name->s);
        sc_bind(C, 0, p->name, p);
    }
    C->vlapre = &first;
    for (p = params; p; p = p->next) {
        if (p->body) { e = nd_new(C, S_EXPR, name, NULL, p->body, NULL); *C->vlapre = e; C->vlapre = &e->next; p->body = NULL; }
        p->ty = ph_fixsize(C, p->ty);
    }
    e = *C->vlapre = nd_new(C, S_BLOCK, name, NULL, NULL, NULL);
    C->vlapre = NULL;
    *e = *ps_block(C);
    s->brace = C->brace;
    s->body = first;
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
        s->tentative = 0;
        s->hasinit = 1;
        s->init = in_parse(C, &s->ty);
        gl_init(C, s);
    } else if (!(st & ST_EXTERN)) s->tentative = 1;
    return s;
}

/* A declaration; returns a list of S_DECL, when it is in a function. */
static void ph_oldparams(CC *C, Sym *params) { /* between "f(a, b)" and "{" */
    while (C->t->k != '{') {
        int st = 0, fl = 0;
        Type *base = pd_specs(C, &st, &fl);
        do {
            Tok *name = NULL;
            Type *ty = pd_declarator(C, base, &name, NULL);
            Sym *p;
            if (!name) cc_error(C, C->t, "expected a parameter name");
            for (p = params; p && p->name != name->id; p = p->next) {}
            if (!p) cc_error(C, name, "'%s' is not a parameter", name->id->s);
            p->ty = ty->kind == ARRAY ? ty_ptr(C, ty->base) : ty->kind == FUNC ? ty_ptr(C, ty) : ty;
        } while (accept(C, ','));
        expect(C, ';');
    }
}

static Node *ph_declare(CC *C, int local) {
    int st = 0, fl = 0, mark = local ? C->scope : 0;
    Attr a;
    Type *base;
    Node *head = NULL, **end = &head;
    memset(&a, 0, sizeof a);
    if (C->preattr) { a = *C->preattr; C->preattr = NULL; }
    if (kw(C->t) == K_static_assert) { ph_assert(C); return NULL; }
    pd_attr(C, &a);
    C->sattr = &a;
    if (local) C->vlapre = end;
    base = pd_specs(C, &st, &fl);
    C->sattr = NULL;
    if (C->vlapre) end = C->vlapre;
    C->vlapre = NULL;
    if (accept(C, ';')) return head;
    do {
        Tok *name = NULL;
        Attr d = a;
        Type *ty;
        Sym *s, *params = NULL;
        pd_attr(C, &d);
        if (local) C->vlapre = end;
        ty = pd_declarator(C, base, &name, &params);
        if (local) end = C->vlapre;
        C->vlapre = NULL;
        if (!name) cc_error(C, C->t, "expected a name");
        ph_tail(C, &d);
        if (ty->kind == FUNC) d.align = 0;
        ty = pd_applied(C, name, ty, &d);
        if (fl & 1) { /* __auto_type x = value; */
            Node *v;
            if (C->t->k != '=') cc_error(C, C->t, "expected '='");
            next(C);
            v = nd_rval(C, px_assign(C));
            s = sym_new(C, SY_VAR, name, ty_qual(C, v->ty, ty->q, 0));
            sc_bind(C, 0, name->id, s);
            s->init = NEW(C, Init); s->init->ty = v->ty; s->init->n = v; s->hasinit = 1;
            *end = nd_new(C, S_DECL, name, s->ty, NULL, NULL);
            (*end)->sym = s;
            end = &(*end)->next;
            continue;
        }
        if (st & ST_TYPEDEF) {
            s = name->id->sym;
            if (s && s->kind == SY_TYPEDEF && sc_here(C, 0, name->id, mark)) { if (!ty_same(s->ty, ty, 1)) cc_error(C, name, "'%s' was declared with another type", name->id->s); }
            else sc_bind(C, 0, name->id, sym_new(C, SY_TYPEDEF, name, ty));
            continue; /* the hidden variables of "typedef int T[n]" stay */
        }
        if (ty->kind == FUNC) {
            s = ph_function(C, name, ty, st, &d, mark);
            if (params && params->knr && !local && C->t->k != ';' && C->t->k != ',') ph_oldparams(C, params);
            if (C->t->k == '{' && !local) { ph_body(C, s, name, ty, params); return NULL; }
            continue;
        }
        if (ty->kind == VOID) cc_error(C, name, "a variable cannot be void");
        if (!local || st & (ST_STATIC | ST_EXTERN | ST_TLS)) { ph_variable(C, name, ty, st, &d, local, mark); continue; }
        if (sc_here(C, 0, name->id, mark)) cc_error(C, name, "'%s' is declared twice", name->id->s);
        s = sym_new(C, SY_VAR, name, ty);
        sc_bind(C, 0, name->id, s);
        if (accept(C, '=')) { s->init = in_parse(C, &s->ty); s->hasinit = 1; }
        if (s->ty->kind == ARRAY && s->ty->vsize) { s->isvla = 1; C->fn->hasvla = C->fn->noinline = 1; C->vlasp = s; } else ty_size(C, name, s->ty);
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
