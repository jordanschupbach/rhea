/* Templates. A template is kept as its tokens. To make something from it they are read again, in a scope where its
   parameters are the names of the arguments. Only what is needed to find out the arguments of functions and to choose
   between specializations is also read once with the parameters as types of their own (X->dep). */

typedef struct OutDef { /* template <..> void A<..>::f(..) {..}: read when f of some A is needed */
    Tok *head; /* the last template <..> */
    struct OutDef *next;
    TParam *par[8]; int nhead;
    Ident *id;
    Tok *from;
    Scope *sc;
    int iscls;
} OutDef;

typedef struct { Tok *t; Scope *sc; Decl *cls, *fn, *lam; Sym *thisp, *vttp; int uneval, dep, noangle, nopack, each, ntemps, access; Soft *soft; jmp_buf *csoft; } Ctx;
static void tm_enter(Cxx *X, Ctx *k, Scope *sc, Tok *at) { /* reads somewhere else for a while */
    XC;
    k->t = C->t; k->sc = X->sc; k->cls = X->cls; k->fn = X->fn; k->lam = X->lam; k->thisp = X->thisp; k->vttp = X->vttp; k->uneval = X->uneval; k->dep = X->dep; k->noangle = X->noangle; k->nopack = X->nopack; k->each = X->each; k->ntemps = X->ntemps;
    X->sc = sc; X->noangle = 0; X->nopack = 0; X->thisp = NULL; X->lam = NULL;
    C->t = at;
}
static void tm_leave(Cxx *X, const Ctx *k) {
    X->sc = k->sc; X->cls = k->cls; X->fn = k->fn; X->lam = k->lam; X->thisp = k->thisp; X->vttp = k->vttp; X->uneval = k->uneval; X->dep = k->dep; X->noangle = k->noangle; X->nopack = k->nopack; X->each = k->each; X->ntemps = k->ntemps;
    X->C->t = k->t;
}

/* ---- parameters ---- */

static void tm_params(Cxx *X, Tmpl *m, int depth) { /* "<" is next; their names go to a new scope, X->sc */
    XC;
    TParam **e = &m->par;
    int na = X->noangle;
    m->depth = depth;
    expect(C, '<');
    m->pfrom = C->t;
    X->dep++;
    X->noangle = 1;
    X->sc = sc_new(X, SC_TMPL, X->sc, NULL);
    while (TK(X) != '>') {
        TParam *p = NEW(C, TParam);
        Tok *t = C->t;
        Decl *d;
        p->at = m->npar++; p->depth = depth;
        if (KW(X) == KC_template) { /* template <class> class X */
            Tmpl sub;
            Scope *sc = X->sc;
            memset(&sub, 0, sizeof sub);
            next(C);
            tm_params(X, &sub, depth + 1);
            X->sc = sc;
            if (KW(X) == KC_class || KW(X) == KC_typename) next(C);
            p->kind = TA_TMPL; p->sub = sub.par;
        } else if ((KW(X) == KC_class || KW(X) == KC_typename) && (t[1].k == ',' || t[1].k == '>' || t[1].k == '=' || t[1].k == T_ELLIPSIS || (t[1].k == T_ID && !kw(t + 1) && (t[2].k == ',' || t[2].k == '>' || t[2].k == '=')))) { next(C); p->kind = TA_TYPE; }
        else p->kind = TA_VAL;
        if (p->kind == TA_VAL) {
            Specs s;
            Dcl q;
            memset(&q, 0, sizeof q);
            p->tyfrom = C->t;
            cx_specs(X, &s, 0);
            if (!s.ty) cc_error(C, t, "expected a parameter of a template");
            cx_declarator(X, s.ty, &q, 1);
            p->pack = (uint8_t)(q.pack != 0);
            p->id = q.named ? q.n.id : NULL;
            p->ty = xt_plain(X, q.ty->kind == ARRAY || q.ty->kind == FUNC ? xt_decay(X, q.ty) : q.ty);
            d = d_new(X, D_CONST, p->id, t, p->ty);
        } else {
            if (accept(C, T_ELLIPSIS)) p->pack = 1;
            if (TK(X) == T_ID && !KW(X)) { p->id = C->t->id; next(C); }
            if (p->kind == TA_TYPE) { d = d_new(X, D_TYPE, p->id, t, NULL); d->ty = xt_new(X, XT_TPARAM, VOID, NULL); d->ty->x = d; }
            else { d = d_new(X, D_TMPL, p->id, t, NULL); d->sub = D_TYPE; d->t = NEW(C, Tmpl); d->t->par = p->sub; }
        }
        d->istparam = 1;
        d->isstatic = p->pack;
        d->off = depth * 1000 + p->at;
        p->d = d;
        sc_add(X, X->sc, d);
        if (accept(C, '=')) { p->def = C->t; C->t = tok_arg(X, C->t, 1); }
        *e = p; e = &p->next;
        if (!accept(C, ',')) break;
    }
    X->noangle = na;
    X->dep--;
    expect(C, '>');
}

static Decl *tm_bind1(Cxx *X, const TParam *p, const TArg *a) { /* what the name of a parameter stands for */
    XC;
    Decl *d;
    if (a->kind == TA_TYPE) {
        d = d_new(X, D_TYPE, p->id, C->t, a->ty);
        if (ISCLASS(a->ty) && !a->ty->q) d->cls = cx_class(a->ty);
        if (ISENUM(a->ty)) d->sc = ((Decl *)a->ty->x)->sc;
    } else if (a->kind == TA_TMPL) { 
        const TParam *q;
        d = d_new(X, D_USING, p->id, C->t, NULL); d->to = a->d;
        for (q = p->sub; q && !q->def; q = q->next) {}
        if (q && !a->d->istparam) { d->to = NEW(C, Decl); *d->to = *a->d; d->to->defs = p->sub; d->to->to = a->d; }
    }
    else {
        d = d_new(X, D_CONST, p->id, C->t, a->ty);
        if (a->kind == TA_VAL && !a->d && a->ty->cx == XT_MFN) d->val = cx_mfnnull(X, C->t, xt_plain(X, a->ty));
        else if (a->kind == TA_VAL && !a->d) { d->val = nd_int(C, C->t, C->base[a->ty->kind == PTR ? ULONG : a->ty->kind], a->v); d->val = cx_retype(X, d->val, xt_plain(X, a->ty)); }
    }
    d->targ = *a;
    d->thisfn = NULL;
    return d;
}
static void tm_bind(Cxx *X, Scope *sc, const TParam *p, const TArg *a) {
    XC;
    Decl *d;
    int i;
    if (!p->pack) { sc_add(X, sc, tm_bind1(X, p, a)); return; }
    d = d_new(X, D_PACK, p->id, C->t, NULL);
    d->sub = p->kind; d->discr = -1; d->npack = a->n;
    d->pack = cc_alloc(C, (size_t)(a->n + 1) * sizeof *d->pack);
    for (i = 0; i < a->n; i++) d->pack[i] = a->arg[i].kind == TA_TMPL ? a->arg[i].d : tm_bind1(X, p, &a->arg[i]);
    d->targ = *a;
    sc_add(X, sc, d);
}

static Node *cx_argnode(Cxx *X, Tok *t, const TArg *a) { /* the value of an argument that is an address */
    XC;
    Node *n;
    Decl *d = a->d;
    if (d->kind == D_FUNC) {
        if (a->ty->cx == XT_MFN) return cx_mfnconst(X, t, d, a->ty);
        n = cx_fnnode(X, t, d);
        return ISREF(a->ty) || a->ty->kind == FUNC ? n : cx_retype(X, cx_rval(X, n), xt_plain(X, a->ty));
    }
    if (d->kind == D_FIELD) return cx_retype(X, nd_int(C, t, C->base[LONG], a->v), a->ty);
    n = cx_varnode(X, t, d);
    if (ISREF(a->ty)) return n;
    n = cx_retype(X, nd_cast(C, t, cx_addr(X, t, n), ty_ptr(C, C->base[CHAR])), ty_ptr(C, C->base[CHAR]));
    if (a->v) n = cx_addbytes(X, t, n, nd_int(C, t, C->base[LONG], a->v), n->ty);
    return cx_retype(X, nd_cast(C, t, n, xt_plain(X, a->ty)), xt_plain(X, a->ty));
}

static TArg tm_conv(Cxx *X, Tok *t, TArg a, Type *ty) { /* a value as one of the parameter's type */
    XC;
    if (a.kind != TA_VAL) return a;
    if (ty->cx == XT_AUTO || cx_hasauto(ty)) return a;
    if (a.fn) { Node *n = a.fn; a.fn = NULL; if (n->op == X_SET) { if (xt_noref(ty)->cx == XT_MFN) { Decl *d = cx_pick(X, n->x, ty->base); if (!d) cc_error(C, t, "no function has the type '%s'", xt_str(X, ty)); a.d = d; a.ty = xt_plain(X, ty); return a; } { DSet *s = n->x; Type *f = xt_noref(ty); if (xt_isptr(f)) f = f->base; a.d = cx_pick(X, s, f); if (!a.d) cc_error(C, t, "no function has the type '%s'", xt_str(X, f)); a.ty = ISREF(ty) ? ty : xt_plain(X, ty); return a; } } }
    if (a.d) {
        if (a.d->kind == D_FUNC && a.ty->cx != XT_MFN) { Type *f = xt_noref(ty); if (xt_isptr(f)) f = f->base; if (f->kind != FUNC || (!xt_same(f, a.d->ty) && !fn_drops(a.d->ty, f))) { if (ty->kind == BOOL) { a.d = NULL; a.v = 1; a.ty = ty; return a; } cc_error(C, t, "'%s' does not fit '%s'", d_str(X, a.d), xt_str(X, ty)); } }
        else if (!ISREF(ty) && ISREF(a.ty)) cc_error(C, t, "an address was expected");
        a.ty = ISREF(ty) ? ty : xt_plain(X, ty);
        return a;
    }
    if (xt_same(xt_plain(X, a.ty), xt_plain(X, ty))) { a.ty = xt_plain(X, ty); return a; }
    return cx_valarg(X, t, cx_retype(X, nd_int(C, t, C->base[a.ty->kind == PTR ? ULONG : a.ty->kind], a.v), xt_plain(X, a.ty)), ty);
}

static Type *tm_ptype(Cxx *X, Scope *sc, const TParam *p) { /* the type of a parameter that is a value */
    Ctx k;
    Specs s;
    Dcl d;
    if (p->ty && !xt_dep(p->ty)) return p->ty;
    memset(&d, 0, sizeof d);
    tm_enter(X, &k, sc, p->tyfrom);
    X->noangle = 1;
    cx_specs(X, &s, 0);
    if (!s.ty) cc_error(X->C, X->C->t, "expected a type");
    cx_declarator(X, s.ty, &d, 1);
    tm_leave(X, &k);
    return xt_plain(X, d.ty->kind == ARRAY || d.ty->kind == FUNC ? xt_decay(X, d.ty) : d.ty);
}

static TArg tm_default(Cxx *X, Scope *sc, const Tmpl *m, const TParam *p, const TArg *v) {
    Ctx k;
    TArg a;
    if (p->defpar) { /* it was written with other names */
        const TParam *q;
        int i;
        sc = sc_new(X, SC_TMPL, m->sc, NULL);
        for (q = p->defpar, i = 0; q && i < p->at; q = q->next, i++) tm_bind(X, sc, q, &v[i]);
    }
    tm_enter(X, &k, sc, p->def);
    X->noangle = 1;
    if (p->kind == TA_TYPE) { memset(&a, 0, sizeof a); a.kind = TA_TYPE; a.ty = cx_typeid(X); }
    else a = cx_targ1(X, p->kind);
    tm_leave(X, &k);
    return a;
}

static void tm_check(Cxx *X, Tok *t, const Decl *tmpl, const TParam *p, const TArg *a) {
    if (a->kind == p->kind || (a->kind == TA_DEP && p->kind == TA_VAL)) return;
    if (a->kind == TA_DEP && X->dep) return;
    cc_error(X->C, t, "argument %d of '%s' has to be %s", p->at + 1, tmpl->id ? tmpl->id->s : "the template", p->kind == TA_TYPE ? "a type" : p->kind == TA_VAL ? "a value" : "a template");
}

static TArgs tas_flat(Cxx *X, TArgs a) { /* without packs */
    TArgs r = {0};
    int i, j;
    for (i = 0; i < a.n && a.v[i].kind != TA_PACK; i++) {}
    if (i == a.n) return a;
    for (i = 0; i < a.n; i++) if (a.v[i].kind == TA_PACK) for (j = 0; j < a.v[i].n; j++) ta_push(X, &r, a.v[i].arg[j]); else ta_push(X, &r, a.v[i]);
    return r;
}

/* One argument for each parameter: defaults are filled in, values converted. Returns the scope with them. */
static Scope *tm_args(Cxx *X, Tok *t, const Decl *tmpl, const Tmpl *m, TArgs a, TArg **out) {
    XC;
    Scope *sc = sc_new(X, SC_TMPL, m->sc, NULL);
    TArg *v = cc_alloc(C, (size_t)(m->npar + 1) * sizeof *v);
    const TParam *p;
    int i = 0, k = 0;
    a = tas_flat(X, a);
    memset(v, 0, (size_t)(m->npar + 1) * sizeof *v);
    for (p = m->par; p; p = p->next, k++) {
        if (p->pack) {
            TArgs r = {0};
            for (; i < a.n; i++) { TArg x = a.v[i]; tm_check(X, t, tmpl, p, &x); if (p->kind == TA_VAL && !ta_dep(&x)) x = tm_conv(X, t, x, tm_ptype(X, sc, p)); ta_push(X, &r, x); }
            v[k].kind = TA_PACK; v[k].arg = r.v; v[k].n = r.n;
        } else {
            if (i < a.n) v[k] = a.v[i++];
            else if (p->def) v[k] = tm_default(X, sc, m, p, v);
            else cc_error(C, t, "'%s' needs more arguments", tmpl->id ? tmpl->id->s : "the template");
            tm_check(X, t, tmpl, p, &v[k]);
            if (p->kind == TA_VAL && !ta_dep(&v[k])) v[k] = tm_conv(X, t, v[k], tm_ptype(X, sc, p));
        }
        tm_bind(X, sc, p, &v[k]);
    }
    if (i < a.n) cc_error(C, t, "too many arguments for '%s'", tmpl->id ? tmpl->id->s : "the template");
    *out = v;
    return sc;
}

/* ---- what was made already ---- */

static Decl **tm_slot(Tmpl *m, unsigned h) { return &m->hash[h & (unsigned)(m->chash - 1)]; }
static Decl *tm_find(Tmpl *m, const TArg *v, int n) {
    unsigned h = 7;
    int i;
    Decl *d;
    if (!m->chash) return NULL;
    for (i = 0; i < n; i++) h = h * 31 + ta_hash(&v[i]);
    for (d = *tm_slot(m, h); d; d = d->nexthash) if (d->hash == h && tas_same(d->args.v, d->args.n, v, n)) return d;
    return NULL;
}
static void tm_put(Cxx *X, Tmpl *m, Decl *d) {
    unsigned h = 7;
    int i;
    for (i = 0; i < d->args.n; i++) h = h * 31 + ta_hash(&d->args.v[i]);
    d->hash = h;
    if (m->nhash >= m->chash) {
        Decl **old = m->hash, *q, *n;
        int was = m->chash;
        m->chash = was ? was * 2 : 8;
        m->hash = cc_alloc(X->C, (size_t)m->chash * sizeof *m->hash);
        memset(m->hash, 0, (size_t)m->chash * sizeof *m->hash);
        for (i = 0; i < was; i++) for (q = old[i]; q; q = n) { n = q->nexthash; q->nexthash = *tm_slot(m, q->hash); *tm_slot(m, q->hash) = q; }
    }
    d->nexthash = *tm_slot(m, h); *tm_slot(m, h) = d;
    m->nhash++;
}

/* ---- finding out arguments ---- */

typedef struct { const Tmpl *m; TArg *b; int pk; const uint8_t *fixed; } Un; /* pk: the element of packs, or -1; fixed: how many were given, + 1 */

static int un_set(Cxx *X, Un *u, int i, const TArg *v) {
    TArg *b = &u->b[i];
    const TParam *p;
    int k;
    for (p = u->m->par, k = 0; p && k < i; p = p->next, k++) {}
    if (!p) return 1;
    if (p->pack && u->pk >= 0) {
        if (u->fixed && u->pk < u->fixed[i] - 1) return 1;
        if (b->kind != TA_PACK) { memset(b, 0, sizeof *b); b->kind = TA_PACK; }
        while (b->n <= u->pk) { TArgs r; TArg none; memset(&none, 0, sizeof none); r.v = b->arg; r.n = b->n; if (r.n && r.n < 4) { TArg *q = cc_alloc(X->C, 4 * sizeof *q); memcpy(q, r.v, (size_t)r.n * sizeof *q); r.v = q; } ta_push(X, &r, none); b->arg = r.v; b->n = r.n; }
        b = &b->arg[u->pk];
    }
    if (b->kind == TA_NONE) { *b = *v; return 1; }
    if (b->kind != v->kind) return 0;
    if (b->kind == TA_VAL) return b->v == v->v && b->d == v->d;
    return ta_same(b, v);
}

static int un_type(Cxx *X, Un *u, Type *p, Type *a, int loose);
static int un_open(const Un *u, const Type *t);
static int un_openargs(const Un *u, TArgs a) {
    int i;
    for (i = 0; i < a.n; i++) {
        const TArg *v = &a.v[i];
        TArgs in;
        in.v = v->arg; in.n = v->n;
        if (v->kind == TA_TYPE ? un_open(u, v->ty) : v->kind == TA_PACK ? un_openargs(u, in) : 0) return 1;
        if (v->kind == TA_TMPL && v->d->istparam && v->d->off / 1000 == u->m->depth && !u->fixed[v->d->off % 1000]) return 1;
        if (v->kind == TA_DEP && v->to == v->from + 1 && v->from->k == T_ID) { const TParam *q; for (q = u->m->par; q; q = q->next) if (q->id == v->from->id && (q->pack || !u->fixed[q->at])) return 1; }
    }
    return 0;
}
static int un_open(const Un *u, const Type *t) { /* does it have parameters that were not given? If not, the argument is converted like that of any function */
    const Field *f;
    for (; t; t = t->base) {
        if (t->cx == XT_NAME || t->cx == XT_EXPR) return 0;
        if (t->cx == XT_TPARAM) { const Decl *d = t->x; if (d->off / 1000 == u->m->depth && (d->isstatic || !u->fixed[d->off % 1000])) return 1; }
        if (t->cx == XT_TID) { const Decl *d = t->x; if (d->istparam && d->off / 1000 == u->m->depth && !u->fixed[d->off % 1000]) return 1; return un_openargs(u, t->args); }
        if (t->cx == XT_DEP) { TArgs a; a.v = t->x; a.n = 1; if (un_openargs(u, a)) return 1; }
        if ((t->cx == XT_MPTR || t->cx == XT_MFN) && un_open(u, t->cls)) return 1;
        if (t->kind == FUNC) for (f = t->params; f; f = f->next) if (un_open(u, f->ty)) return 1;
    }
    return 0;
}
static int un_param(const Un *u, const Decl *d) { return d->istparam && d->off / 1000 == u->m->depth ? (int)(d->off % 1000) : -1; }

static int un_value(Cxx *X, Un *u, const TArg *p, const TArg *a) { /* p: tokens; is it the name of a parameter? */
    if (p->to == p->from + 1 && p->from->k == T_ID && !kw(p->from)) {
        const TParam *q;
        const Decl *d = p->sc ? tok_bound(p->sc, p->from->id) : NULL;
        if (d && d->kind == D_PACK && d->npack == 1) d = d->pack[0];
        if (d && d->targ.kind == TA_DEP && d->targ.from != p->from) return un_value(X, u, &d->targ, a); /* the parameter of an alias */
        for (q = u->m->par; q; q = q->next) if (q->id == p->from->id) return q->kind == TA_VAL ? un_set(X, u, q->at, a) : 1;
    }
    return 1; /* it cannot be found out from this */
}

static int un_args(Cxx *X, Un *u, TArgs p, TArgs a) {
    int i, pk = u->pk;
    p = tas_flat(X, p); a = tas_flat(X, a);
    for (i = 0; i < p.n - 1; i++) if (p.v[i].pack) return 1; /* nothing can be said */
    for (i = 0; i < p.n; i++) {
        const TArg *q = &p.v[i], *v;
        int k, n = 1;
        if (q->pack) { n = a.n - i; if (n < 0) return 0; }
        for (k = 0; k < n; k++) {
            if (i + k >= a.n) return 0;
            v = &a.v[i + k];
            if (q->pack) u->pk = k;
            else if (v->pack) { u->pk = pk; return 0; }
            switch (q->kind) {
            case TA_TYPE: if (v->kind != TA_TYPE || !un_type(X, u, q->ty, v->ty, 0)) { u->pk = pk; return 0; } break;
            case TA_VAL: if (v->kind != TA_VAL || v->v != q->v || v->d != q->d) { u->pk = pk; return 0; } break;
            case TA_DEP: if (v->kind == TA_DEP ? 0 : v->kind != TA_VAL) { u->pk = pk; return 0; } if (!un_value(X, u, q, v)) { u->pk = pk; return 0; } break;
            case TA_TMPL: {
                int j;
                if (v->kind != TA_TMPL) { u->pk = pk; return 0; }
                j = un_param(u, q->d);
                if (j >= 0 ? !un_set(X, u, j, v) : v->d != q->d) { u->pk = pk; return 0; }
                break;
            }
            }
        }
        u->pk = pk;
        if (q->pack) return i == p.n - 1;
    }
    return p.n == a.n;
}

static int un_params(Cxx *X, Un *u, const Field *p, const Field *a) { /* the parameters of functions */
    int pk = u->pk, k;
    for (; p; p = p->next) {
        if (p->ty->cx == XT_PACK) { for (k = 0; a; a = a->next, k++) { u->pk = k; if (!un_type(X, u, p->ty->base, a->ty->cx == XT_PACK ? a->ty->base : a->ty, 0)) { u->pk = pk; return 0; } } u->pk = pk; return p->next == NULL; }
        if (!a || a->ty->cx == XT_PACK || !un_type(X, u, p->ty, a->ty, 0)) return 0;
        a = a->next;
    }
    return !a;
}

static Type *un_strip(Cxx *X, Type *a, int q) { /* a without the qualifiers q */
    Type *n;
    if (!(a->q & q)) return a;
    n = xt_plain(X, a);
    return a->q & ~q ? xt_qual(X, n, a->q & ~q) : n;
}

static Type *tm_aliased(Cxx *X, Decl *m) { Attr a = {0}; cx_attrs(X, &a, NULL); expect(X->C, '='); return cx_aliased(X, m->tok, &a); }

static Type *un_alias(Cxx *X, Type *p) { /* X<A...>, if X is an alias: what it stands for */
    Decl *m = p->x;
    Soft s;
    Type *volatile to = NULL;
    if (p->cx != XT_TID || m->sub != D_USING || !m->t->from) return p;
    cx_soft(X, &s);
    if (!setjmp(s.j)) {
        TArg *q;
        Scope *sc = tm_args(X, m->tok, m, m->t, p->args, &q);
        Ctx k;
        tm_enter(X, &k, sc, m->t->from);
        X->dep = 1; X->each = 0;
        X->cls = m->in && m->in->kind == SC_CLASS ? m->in->d : NULL;
        to = tm_aliased(X, m);
        tm_leave(X, &k);
        cx_hard(X, &s);
    } else cx_failed(X, &s);
    return !to ? p : to->cx == XT_TID && to->x != p->x ? un_alias(X, to) : to;
}

static int un_type(Cxx *X, Un *u, Type *p, Type *a, int loose) { /* loose: a may be converted to p by more const */
    TArg v;
    int i;
    if (!xt_dep(p)) return loose || xt_same(p, a);
    if (!loose && p->cx != XT_NAME && p->cx != XT_EXPR && p->q & ~a->q & (Q_CONST | Q_VOLATILE)) return 0;
    memset(&v, 0, sizeof v);
    switch (p->cx) {
    case XT_TPARAM:
        i = un_param(u, p->x);
        if (i < 0) return a->cx == XT_TPARAM && xt_same(p, a);
        v.kind = TA_TYPE;
        v.ty = un_strip(X, a, p->q);
        return un_set(X, u, i, &v);
    case XT_NAME: case XT_EXPR: case XT_AUTO: return 1;
    case XT_PACK: return un_type(X, u, p->base, a, loose);
    case XT_LREF: case XT_RREF: return a->cx == p->cx && un_type(X, u, p->base, a->base, 0);
    case XT_TID: {
        Decl *m = p->x;
        if (m->sub == D_USING) { Type *to = un_alias(X, p); return to != p ? un_type(X, u, to, a, loose) : 1; }
        a = un_alias(X, a);
        if (a->cx == XT_TID) { if ((i = un_param(u, m)) >= 0) { v.kind = TA_TMPL; v.d = a->x; if (!un_set(X, u, i, &v)) return 0; } else if (m != a->x) return 0; return un_args(X, u, p->args, a->args); }
        if (!ISCLASS(a) || !cx_class(a) || !cx_class(a)->d->from) return 0;
        if (!loose && (a->q & (Q_CONST | Q_VOLATILE)) != (p->q & (Q_CONST | Q_VOLATILE))) return 0;
        i = un_param(u, m);
        if (i >= 0) {
            TArgs w = cx_class(a)->d->args, pa = tas_flat(X, p->args);
            v.kind = TA_TMPL; v.d = cx_class(a)->d->from;
            if (!un_set(X, u, i, &v)) return 0;
            w = tas_flat(X, w);
            if (pa.n < w.n && !(pa.n && pa.v[pa.n - 1].pack)) w.n = pa.n; /* the others have defaults */
            return un_args(X, u, pa, w);
        }
        if (m != cx_class(a)->d->from) return 0;
        return un_args(X, u, p->args, cx_class(a)->d->args);
    }
    case XT_DEP: { /* an array */
        const TArg *n = p->x;
        if (a->kind != ARRAY) return 0;
        if (!un_type(X, u, p->base, a->base, loose)) return 0;
        if (a->cx == XT_DEP) return 1;
        if (a->len < 0) return 0;
        v.kind = TA_VAL; v.v = a->len; v.ty = X->C->base[ULONG];
        return un_value(X, u, n, &v);
    }
    case XT_MPTR: case XT_MFN: return (a->cx == p->cx || a->cx == XT_MFN) && un_type(X, u, p->cls, a->cls, 0) && un_type(X, u, p->base, a->base, 0);
    }
    if (a->cx != p->cx || a->kind != p->kind) return 0;
    if (!loose && (a->q ^ p->q) & (Q_CONST | Q_VOLATILE) && p->kind != FUNC && p->kind != ARRAY) return 0;
    switch (p->kind) {
    case PTR: return un_type(X, u, p->base, a->base, loose);
    case ARRAY: return p->len == a->len && un_type(X, u, p->base, a->base, loose);
    case VEC: return p->len == a->len && un_type(X, u, p->base, a->base, 0);
    case FUNC: return p->q == a->q && p->len == a->len && !p->variadic == !a->variadic && un_type(X, u, p->base, a->base, 0) && un_params(X, u, p->params, a->params);
    }
    return xt_same(p, a);
}

static int de_class(Cxx *X, Un *u, Type *p, Type *a, int ptr) { /* a class, or one of its base classes */
    XC;
    size_t size = (size_t)(u->m->npar + 1) * sizeof *u->b;
    TArg *save = cc_alloc(C, size);
    Class *c;
    int i;
    memcpy(save, u->b, size);
    if (un_type(X, u, p, a, 1)) return 1;
    memcpy(u->b, save, size);
    (void)ptr;
    if (!ISCLASS(a)) return 0;
    cx_complete(X, NULL, a);
    c = cx_class(a);
    for (i = 0; i < c->nbase; i++) if (de_class(X, u, p, xt_qual(X, c->base[i].cls->ty, a->q), 0)) return 1;
    return 0;
}
static int de_type(Cxx *X, Un *u, Type *p, Type *a) {
    if (p->cx == XT_TID && ISCLASS(a)) return de_class(X, u, p, a, 0);
    if (xt_isptr(p) && xt_isptr(a) && p->base->cx == XT_TID && ISCLASS(a->base)) return de_class(X, u, p->base, a->base, 1);
    return un_type(X, u, p, a, 1);
}

static int de_arg(Cxx *X, Un *u, Type *p, Node *n) { /* a parameter of type p gets the value n */
    XC;
    Type *a;
    if (!xt_dep(p) || (u->fixed && !un_open(u, p))) return 1;
    if (n->op == X_LIST) {
        Type *q = xt_plain(X, xt_noref(p));
        Node *k;
        if (q->cx == XT_TID && ((Decl *)q->x)->in == X->std && !strcmp(((Decl *)q->x)->id->s, "initializer_list") && q->args.n == 1) { for (k = n->a; k; k = k->next) if (!de_arg(X, u, q->args.v[0].ty, k)) return 0; return 1; }
        if (q->kind == ARRAY) {
            for (k = n->a; k; k = k->next) if (!de_arg(X, u, xt_plain(X, q->base), k)) return 0;
            if (q->cx == XT_DEP) { TArg v; memset(&v, 0, sizeof v); v.kind = TA_VAL; v.v = n->i; v.ty = C->base[ULONG]; return un_value(X, u, q->x, &v); }
            return 1;
        }
        return 1; /* the parameter has to be known from another argument */
    }
    if (n->op == X_SET) {
        DSet *s = n->x;
        Type *q = xt_noref(p);
        int i, good = 0;
        size_t size = (size_t)(u->m->npar + 1) * sizeof *u->b;
        TArg *save = cc_alloc(C, size), *got = cc_alloc(C, size);
        int isp = xt_isptr(q);
        memcpy(save, u->b, size);
        if (isp) q = q->base;
        for (i = 0; i < s->n; i++) {
            Decl *d = s->v[i];
            Type *ft;
            if (d->kind == D_TMPL) { if (!s->targs) return q->cx != XT_TPARAM; d = cx_deduce(X, NULL, d, s, NULL, 0, NULL); if (!d) continue; }
            else if (d->kind != D_FUNC || s->targs) continue;
            memcpy(u->b, save, size);
            ft = d->ty;
            if (d->in && d->in->kind == SC_CLASS && !d->isstatic) ft = xt_mptr(X, d->in->d->ty, d->ty);
            else if (!isp && (!ISREF(p) || n->i)) ft = ty_ptr(C, ft);
            if (un_type(X, u, isp && ft->cx == XT_MFN ? xt_noref(p) : q, ISREF(p) && p->cx == XT_RREF && q->cx == XT_TPARAM && !q->q && ft->kind == FUNC ? xt_ref(X, ft, 0) : ft, 1)) { good++; memcpy(got, u->b, size); }
        }
        if (good == 1) { memcpy(u->b, got, size); return 1; }
        memcpy(u->b, save, size);
        return q->cx != XT_TPARAM;
    }
    a = n->ty;
    if (ISREF(p)) {
        if (p->cx == XT_RREF && p->base->cx == XT_TPARAM && !p->base->q && cx_cat(n) == CAT_LVAL) return un_type(X, u, p->base, xt_ref(X, a, 0), 1); /* T && binds to everything */
        p = p->base;
    } else { a = xt_decay(X, a); p = xt_plain(X, p); }
    return de_type(X, u, p, a);
}

/* ---- the types of a function template ---- */

static void tm_fixname(Cxx *X, Decl *tmpl, Specs *s, Dcl *d) { /* constructors and conversions */
    if (tmpl->isctor) { d->n.id = X->i_ctor; d->ty->base = X->C->base[VOID]; }
    if (tmpl->isconv && d->n.conv) d->ty->base = d->n.conv;
    (void)s;
}
static Param *tm_decl(Cxx *X, Decl *tmpl, Specs *s, Dcl *d) { /* reads the declaration at C->t, without a body */
    XC;
    memset(d, 0, sizeof *d);
    X->cls = tmpl->in && tmpl->in->kind == SC_CLASS ? tmpl->in->d : tmpl->isfriend && tmpl->t->member ? tmpl->t->member : NULL;
    X->fn = tmpl->thisfn;
    if (X->cls && X->cls->islambda) { X->lam = NULL; X->thisp = NULL; }
    cx_specs(X, s, 1);
    if (!s->ty && !tmpl->isctor && !tmpl->isconv && !tmpl->isguide) cc_error(C, C->t, "expected a type before '%.*s'", C->t->len, C->t->s);
    cx_declarator(X, s->ty ? s->ty : tmpl->isguide ? X->t_auto : C->base[VOID], d, 1);
    if (d->ty->kind != FUNC) cc_error(C, tmpl->tok, "expected a function");
    tm_fixname(X, tmpl, s, d);
    cx_fntype(X, d->ty);
    { Attr a = {0}; ph_tail(C, &a); cx_attrs(X, &a, NULL); }
    return d->par;
}
static void tm_sig(Cxx *X, Decl *tmpl) {
    Tmpl *m = tmpl->t;
    Ctx k;
    Specs s;
    Dcl d;
    const TParam *p;
    Scope *sc;
    if (tmpl->ty || tmpl->busy) return;
    tmpl->busy = 1;
    sc = sc_new(X, SC_TMPL, m->sc, NULL);
    for (p = m->par; p; p = p->next) {
        Decl *q = p->d;
        if (!q) { q = d_new(X, D_TYPE, p->id, tmpl->tok, NULL); q->ty = xt_new(X, XT_TPARAM, VOID, NULL); q->ty->x = q; q->istparam = 1; q->isstatic = p->pack; q->off = p->depth * 1000 + p->at; ((TParam *)p)->d = q; } /* of a generic lambda */
        { Decl *w = NEW(X->C, Decl); *w = *q; w->next = w->over = NULL; sc_add(X, sc, w); }
    }
    tm_enter(X, &k, sc, m->from);
    X->dep = 1;
    X->uneval++;
    tmpl->param = tm_decl(X, tmpl, &s, &d);
    tm_leave(X, &k);
    tmpl->ty = d.ty;
    tmpl->busy = 0;
}

/* ---- functions ---- */

static Decl *tm_make(Cxx *X, Tok *t, Decl *tmpl, TArg *b) { /* the function for these arguments; errors if it cannot be */
    XC;
    Tmpl *m = tmpl->t;
    Scope *sc = sc_new(X, SC_TMPL, m->sc, NULL);
    const TParam *p;
    TArg *v = cc_alloc(C, (size_t)(m->npar + 1) * sizeof *v);
    Decl *f;
    Ctx k;
    Specs s;
    Dcl d;
    int i;
    if (++X->inst > 900) { X->soft = NULL; C->soft = NULL; cc_error(C, tmpl->tok, "templates are nested too deeply"); }
    for (p = m->par, i = 0; p; p = p->next, i++) {
        v[i] = b[i];
        if (v[i].kind == TA_NONE && p->pack) { v[i].kind = TA_PACK; v[i].n = 0; }
        if (v[i].kind == TA_NONE) { if (!p->def) cc_error(C, t ? t : tmpl->tok, "'%s' cannot be found out", p->id ? p->id->s : "a parameter of the template"); v[i] = tm_default(X, sc, m, p, v); }
        if (p->kind == TA_VAL) {
            if (p->pack) { int j; TArg *q = cc_alloc(C, (size_t)(v[i].n + 1) * sizeof *q); for (j = 0; j < v[i].n; j++) q[j] = tm_conv(X, t, v[i].arg[j], tm_ptype(X, sc, p)); v[i].arg = q; }
            else v[i] = tm_conv(X, t, v[i], tm_ptype(X, sc, p));
        }
        if (p->pack) { int j; for (j = 0; j < v[i].n; j++) if (v[i].arg[j].kind == TA_NONE) cc_error(C, t ? t : tmpl->tok, "a pack cannot be found out"); }
        if (!p->pack) tm_check(X, t, tmpl, p, &v[i]);
        else { int j; for (j = 0; j < v[i].n; j++) tm_check(X, t, tmpl, p, &v[i].arg[j]); }
        tm_bind(X, sc, p, &v[i]);
    }
    f = tm_find(m, v, m->npar);
    if (f) { X->inst--; return f; }
    tm_enter(X, &k, sc, m->from);
    X->dep = 0;
    X->uneval = 0;
    X->each = 0;
    tm_decl(X, tmpl, &s, &d);
    f = d_new(X, D_FUNC, d.n.id, tmpl->tok, d.ty);
    f->in = tmpl->in;
    f->from = tmpl;
    f->args.v = v; f->args.n = m->npar;
    f->thisfn = tmpl->thisfn;
    f->param = d.par;
    f->bodysc = d.psc;
    if (tmpl->late) { /* the default arguments of the first declaration */
        Tok *at = C->t;
        Scope *here = X->sc, *old = sc_new(X, SC_TMPL, m->sc, NULL);
        Specs s2;
        Dcl d2;
        Param *q;
        for (p = tmpl->latepar, i = 0; p; p = p->next, i++) tm_bind(X, old, p, &v[i]);
        X->sc = old; C->t = tmpl->late;
        tm_decl(X, tmpl, &s2, &d2);
        { Param *o = d2.par; for (q = f->param; q && o; q = q->next, o = o->next) if (!q->def && o->def) { q->def = o->def; q->defsc = o->defsc; } }
        C->t = at; X->sc = here;
    }
    f->isctor = tmpl->isctor; f->isconv = tmpl->isconv; f->isfriend = tmpl->isfriend; f->isguide = tmpl->isguide;
    f->isstatic = (s.st & ST_STATIC) != 0 || tmpl->isstatic;
    f->isexplicit = s.isexplicit;
    f->isconstexpr = s.isconstexpr || tmpl->isconstexpr;
    f->isinline = s.isconstexpr || (s.st & ST_INLINE) != 0 || tmpl->isinline;
    f->access = tmpl->access;
    f->noret = tmpl->noret;
    if (s.a.asmname) f->asmname = s.a.asmname;
    if (TK(X) == '{' || TK(X) == ':' || KW(X) == KC_try) f->body = C->t;
    else if (accept(C, '=')) { if (KW(X) == KC_delete) f->isdeleted = 1; else if (KW(X) == K_default) f->isdefaulted = 1; }
    tm_leave(X, &k);
    { Decl *other = tm_find(m, v, m->npar); if (other) f = other; else tm_put(X, m, f); }
    X->inst--;
    return f;
}

static Decl *tm_try(Cxx *X, Tok *t, Decl *tmpl, TArg *b) { /* the same, or NULL */
    Soft s;
    Decl *volatile r = NULL;
    int inst = X->inst;
    cx_soft(X, &s);
    if (!setjmp(s.j)) { r = tm_make(X, t, tmpl, b); cx_hard(X, &s); }
    else { cx_failed(X, &s); r = NULL; }
    X->inst = inst;
    return r;
}

static Decl *cx_inherit(Cxx *X, Decl *cls, Decl *f) { /* the constructor f of a base class as one of cls */
    XC;
    Decl *d;
    Param *p, **e;
    for (d = cls->cls->inh; d; d = d->nexthash) if (d->to == f) return d;
    d = NEW(C, Decl);
    *d = *f;
    d->next = d->over = NULL;
    d->in = cls->sc; d->to = f;
    d->inherited = d->isinline = 1;
    d->body = NULL; d->bodysc = NULL; d->sym = d->sym2 = NULL;
    d->used = d->defined = d->busy = d->implicit = d->isdefaulted = 0;
    for (e = &d->param; *e; e = &(*e)->next) { p = NEW(C, Param); *p = **e; *e = p; if (p->d) { Decl *q = NEW(C, Decl); *q = *p->d; p->d = q; } }
    d->nexthash = cls->cls->inh; cls->cls->inh = d;
    return d;
}

static Decl *cx_deduce(Cxx *X, Tok *t, Decl *tmpl, DSet *s, Node **arg, int na, Type *ret) {
    XC;
    Tmpl *m = tmpl->t;
    Un u;
    TArg *b;
    uint8_t *fixed;
    const TParam *p;
    const Field *f;
    const Param *q;
    int i, k, np = 0, need = 0, pack = 0;
    if (tmpl->sub != D_FUNC) return NULL;
    if (tmpl->inherited) { Decl *f = cx_deduce(X, t, tmpl->to, s, arg, na, ret); return f ? cx_inherit(X, tmpl->in->d, f) : NULL; }
    tm_sig(X, tmpl);
    if (!tmpl->ty) return NULL;
    b = cc_alloc(C, (size_t)(m->npar + 1) * sizeof *b);
    memset(b, 0, (size_t)(m->npar + 1) * sizeof *b);
    fixed = cc_alloc(C, (size_t)m->npar + 1);
    memset(fixed, 0, (size_t)m->npar + 1);
    u.m = m; u.b = b; u.pk = -1; u.fixed = fixed;
    if (s && s->targs) {
        TArgs a = tas_flat(X, s->args);
        for (p = m->par, i = k = 0; p && i < a.n; p = p->next, k++) {
            if (p->pack) {
                TArgs r = {0};
                for (; i < a.n; i++) { if (a.v[i].kind != p->kind) return NULL; ta_push(X, &r, a.v[i]); }
                b[k].kind = TA_PACK; b[k].arg = r.v; b[k].n = r.n;
                fixed[k] = (uint8_t)(r.n + 1);
            } else { if (a.v[i].kind != p->kind) return NULL; b[k] = a.v[i++]; fixed[k] = 1; }
        }
        if (i < a.n) return NULL;
    }
    if (arg || !ret) {
        for (f = tmpl->ty->params, q = tmpl->param; f; f = f->next, q = q ? q->next : NULL) { if (f->ty->cx == XT_PACK) pack = 1; else { np++; if (!(q && q->def)) need++; } }
        if (arg || na) {
            if (na < need || (na > np && !pack && !tmpl->ty->variadic)) return NULL;
            for (f = tmpl->ty->params, i = 0; f && i < na; f = f->next) {
                if (f->ty->cx == XT_PACK) { if (f->next) break; for (k = 0; i < na; i++, k++) { u.pk = k; if (!de_arg(X, &u, f->ty->base, arg[i])) return NULL; } u.pk = -1; break; }
                if (!de_arg(X, &u, f->ty, arg[i++])) return NULL;
            }
        }
    } else if (tmpl->isconv) {
        Type *from = tmpl->ty->base, *to = ret;
        if (!ISREF(to)) from = ISREF(from) ? xt_plain(X, from->base) : from;
        else { to = to->base; from = xt_noref(from); }
        if (xt_dep(from) && !un_type(X, &u, from, xt_plain(X, to), 1)) return NULL;
    } else {
        Type *ft = xt_isptr(ret) || ISREF(ret) ? ret->base : ret;
        if (ft->kind != FUNC) return NULL;
        if (!un_params(X, &u, tmpl->ty->params, ft->params) || !un_type(X, &u, tmpl->ty->base, ft->base, cx_hasauto(tmpl->ty->base))) return NULL;
    }
    return t ? tm_make(X, t, tmpl, b) : tm_try(X, tmpl->tok, tmpl, b);
}

/* Is the template a at least as special as b? Then the parameters of b fit those of a. */
/* Is the parameter q of a template used here? */
static int us_toks(const TParam *q, const Tok *a, const Tok *e) { for (; a && a != e && a->k != T_EOF; a++) if (a->k == T_ID && a->id == q->id) return 1; return 0; }
static int us_type(const TParam *q, const Type *t);
static int us_args(const TParam *q, const TArg *v, int n) {
    int i;
    for (i = 0; i < n; i++) if (v[i].kind == TA_TYPE ? us_type(q, v[i].ty) : v[i].kind == TA_TMPL ? v[i].d == q->d : v[i].kind == TA_PACK ? us_args(q, v[i].arg, v[i].n) : v[i].kind == TA_DEP && us_toks(q, v[i].from, v[i].to)) return 1;
    return 0;
}
static int us_type(const TParam *q, const Type *t) {
    const Field *f;
    for (; t; t = t->base) {
        if (t->cx == XT_TPARAM) return t->x == q->d;
        if (t->cx == XT_TID) return t->x == q->d || us_args(q, t->args.v, t->args.n);
        if (t->cx == XT_NAME) return us_type(q, t->cls);
        if (t->cx == XT_EXPR) return us_toks(q, t->x, t->y);
        if (t->cx == XT_DEP && us_args(q, t->x, 1)) return 1;
        if ((t->cx == XT_MPTR || t->cx == XT_MFN) && us_type(q, t->cls)) return 1;
        if (t->kind == FUNC) for (f = t->params; f; f = f->next) if (us_type(q, f->ty)) return 1;
    }
    return 0;
}

static int mo_fits(Cxx *X, Decl *a, Decl *b, int na) { /* 2: and all that b uses was found out */
    Un u;
    const Field *p, *q;
    int i, k;
    TArg *v = cc_alloc(X->C, (size_t)(b->t->npar + 1) * sizeof *v);
    memset(v, 0, (size_t)(b->t->npar + 1) * sizeof *v);
    u.m = b->t; u.b = v; u.pk = -1; u.fixed = NULL;
    for (p = b->ty->params, q = a->ty->params, i = 0; p && (na < 0 || i < na); i++) {
        Type *x, *y;
        if (p->ty->cx == XT_PACK) { for (k = 0; q && (na < 0 || i < na); q = q->next, k++, i++) { u.pk = k; x = p->ty->base; y = q->ty->cx == XT_PACK ? q->ty->base : q->ty; if (!un_type(X, &u, xt_plain(X, xt_noref(x)), xt_plain(X, xt_noref(y)), 0)) return 0; } return 1; }
        if (!q) return 0;
        if (q->ty->cx == XT_PACK) return 0;
        x = xt_noref(p->ty); y = xt_noref(q->ty);
        if (!xt_dep(x) ? !xt_same(xt_plain(X, x), xt_plain(X, y)) : !un_type(X, &u, xt_plain(X, x), xt_plain(X, y), 0)) return 0;
        p = p->next; q = q->next;
    }
    if (q && q->ty->cx != XT_PACK && (na < 0 || i < na)) return 0;
    {
        const TParam *r;
        for (r = b->t->par; r; r = r->next) if (!r->pack && v[r->at].kind == TA_NONE) for (p = b->ty->params, i = 0; p && (na < 0 || i < na); p = p->next, i++) if (us_type(r, p->ty)) return 1;
    }
    return 2;
}
static int cx_moretmpl(Cxx *X, Decl *a, Decl *b, int na) {
    int x, y;
    const Field *p, *q;
    if (a == b) return 0;
    if (a->isguide != b->isguide) return 0;
    tm_sig(X, a); tm_sig(X, b);
    if (!a->ty || !b->ty) return 0;
    if (a->isconv && b->isconv) {
        Un u; TArg v[64], w[64];
        if (a->t->npar > 60 || b->t->npar > 60) return 0;
        memset(v, 0, sizeof v); memset(w, 0, sizeof w);
        u.pk = -1; u.fixed = NULL;
        u.m = b->t; u.b = v; x = un_type(X, &u, xt_plain(X, xt_noref(b->ty->base)), xt_plain(X, xt_noref(a->ty->base)), 0);
        u.m = a->t; u.b = w; y = un_type(X, &u, xt_plain(X, xt_noref(a->ty->base)), xt_plain(X, xt_noref(b->ty->base)), 0);
        return x - y;
    }
    x = mo_fits(X, a, b, na); y = mo_fits(X, b, a, na);
    if (x != y) return x > y ? 1 : -1;
    if (!x) return 0;
    for (p = a->ty->params, q = b->ty->params; p && q; p = p->next, q = q->next) { /* the same but for references and const */
        if (p->ty->cx == XT_LREF && q->ty->cx == XT_RREF) return 1;
        if (p->ty->cx == XT_RREF && q->ty->cx == XT_LREF) return -1;
        if (ISREF(p->ty) && ISREF(q->ty) && p->ty->base->q != q->ty->base->q) { if (!(q->ty->base->q & ~p->ty->base->q)) return 1; if (!(p->ty->base->q & ~q->ty->base->q)) return -1; }
    }
    { int pa = 0, pb = 0; for (p = a->ty->params; p; p = p->next) pa |= p->ty->cx == XT_PACK; for (p = b->ty->params; p; p = p->next) pb |= p->ty->cx == XT_PACK; if (pa != pb) return pb - pa; }
    return 0;
}

/* ---- classes ---- */

static Decl *tm_class(Cxx *X, Tok *t, Decl *tmpl, TArg *v) {
    Tmpl *m = tmpl->t;
    Decl *d = tm_find(m, v, m->npar);
    if (d) return d;
    d = cl_new(X, tmpl->in, tmpl->id, t ? t : tmpl->tok, m->isunion);
    d->from = tmpl;
    d->args.v = v; d->args.n = m->npar;
    d->thisfn = tmpl->thisfn;
    d->access = tmpl->access;
    tm_put(X, m, d);
    return d;
}

static Type *cx_tid(Cxx *X, Tok *t, Decl *tmpl, TArgs a) {
    XC;
    Tmpl *m = tmpl->t;
    TArg *v = NULL;
    Scope *sc;
    Type *ty;
    int dep, i;
    if (tmpl->defs) { /* the defaults of the parameter that this template was given for */
        const TParam *p;
        Scope *in = sc_new(X, SC_TMPL, X->sc, NULL);
        a = tas_flat(X, a);
        for (p = tmpl->defs, i = 0; p && !p->pack; p = p->next, i++) {
            if (i >= a.n) { if (!p->def || p->kind == TA_VAL) break; ta_push(X, &a, tm_default(X, in, m, p, a.v)); }
            tm_bind(X, in, p, &a.v[i]);
        }
        tmpl = tmpl->to;
    }
    dep = tas_dep(&a);
    if (tmpl->istparam || (dep && X->dep)) {
        int tok = 0;
        const TParam *p = m ? m->par : NULL;
        for (i = 0; i < a.n; i++) { tok |= a.v[i].kind == TA_DEP || (a.v[i].pack && !(p && p->pack)); if (p && !p->pack) p = p->next; } /* a pack goes to a pack */
        if (!tmpl->istparam && !(tmpl->sub == D_USING && (tok || !m->from))) { /* with its defaults, as far as they are known */
            Soft s;
            volatile int ok = 0;
            Scope *volatile vs = NULL;
            TArg *volatile vv = NULL;
            cx_soft(X, &s);
            if (!setjmp(s.j)) { TArg *q; vs = tm_args(X, t, tmpl, m, a, &q); vv = q; ok = 1; cx_hard(X, &s); } else cx_failed(X, &s);
            if (ok && tmpl->sub == D_USING) {
                Ctx k;
                tm_enter(X, &k, vs, m->from);
                X->cls = tmpl->in && tmpl->in->kind == SC_CLASS ? tmpl->in->d : NULL;
                ty = tm_aliased(X, tmpl);
                tm_leave(X, &k);
                if (xt_dep(ty)) return ty;
            } else if (ok) { TArgs all; all.v = vv; all.n = m->npar; a = tas_flat(X, all); }
        }
        ty = xt_new(X, XT_TID, VOID, NULL);
        ty->x = tmpl; ty->args = a;
        return ty;
    }
    if (tmpl->sub == D_USING && !m->from) { /* __make_integer_seq<S, T, N> */
        TArgs r = {0};
        int64_t n;
        if (a.n != 3 || a.v[0].kind != TA_TMPL || a.v[1].kind != TA_TYPE || a.v[2].kind != TA_VAL) cc_error(C, t, "'%s' needs a template, a type and a number", tmpl->id->s);
        ta_push(X, &r, a.v[1]);
        for (n = 0; n < a.v[2].v; n++) { TArg k; memset(&k, 0, sizeof k); k.kind = TA_VAL; k.v = n; k.ty = a.v[1].ty; ta_push(X, &r, k); }
        return cx_tid(X, t, a.v[0].d, r);
    }
    sc = tm_args(X, t, tmpl, m, a, &v);
    if (tmpl->sub == D_USING) {
        Ctx k;
        Decl *d = tm_find(m, v, m->npar);
        if (d) return d->ty;
        if (++X->inst > 900) { X->soft = NULL; C->soft = NULL; cc_error(C, t, "templates are nested too deeply"); }
        tm_enter(X, &k, sc, m->from);
        X->dep = 0; X->each = 0;
        X->cls = tmpl->in && tmpl->in->kind == SC_CLASS ? tmpl->in->d : NULL;
        ty = tm_aliased(X, tmpl);
        tm_leave(X, &k);
        X->inst--;
        d = d_new(X, D_TYPE, tmpl->id, tmpl->tok, ty);
        d->args.v = v; d->args.n = m->npar;
        tm_put(X, m, d);
        return ty;
    }
    return tm_class(X, t, tmpl, v)->ty;
}

static Scope *tm_bindall(Cxx *X, Scope *up, const TParam *p, TArg *v) { Scope *sc = sc_new(X, SC_TMPL, up, NULL); int i; for (i = 0; p; p = p->next, i++) { if (v[i].kind == TA_NONE && p->pack) v[i].kind = TA_PACK; tm_bind(X, sc, p, &v[i]); } return sc; }

static int sp_fits(Cxx *X, const Tmpl *m, TArgs args, TArg *b) { /* do the arguments of a partial specialization fit? */
    Un u;
    const TParam *p;
    int i;
    memset(b, 0, (size_t)(m->npar + 1) * sizeof *b);
    u.m = m; u.b = b; u.pk = -1; u.fixed = NULL;
    if (!un_args(X, &u, m->args, args)) return 0;
    for (p = m->par, i = 0; p; p = p->next, i++) if (b[i].kind == TA_NONE && !p->pack) return 0;
    return 1;
}

static void tm_attach(Cxx *X, Decl *tmpl);

static Tmpl *tm_special(Cxx *X, Tok *t, Decl *tmpl, TArgs args, TArg **bound) { /* the partial specialization for these arguments, or NULL */
    XC;
    Decl *s, *best = NULL;
    int tie = 0;
    *bound = NULL;
    tm_attach(X, tmpl);
    for (s = tmpl->t->spec; s; s = s->nextspec) {
        Tmpl *m = s->t;
        TArg *b = cc_alloc(C, (size_t)(m->npar + 1) * sizeof *b);
        Soft so;
        volatile int ok = 0;
        if (!sp_fits(X, m, args, b)) continue;
        cx_soft(X, &so);
        if (!setjmp(so.j)) { /* read its arguments again: they may also depend on others */
            const TParam *p;
            int i;
            Scope *sc = sc_new(X, SC_TMPL, m->sc, NULL);
            TArg *v;
            TArgs a;
            Ctx k;
            for (p = m->par, i = 0; p; p = p->next, i++) { if (b[i].kind == TA_NONE) b[i].kind = TA_PACK; if (p->kind == TA_VAL && !p->pack) b[i] = tm_conv(X, t, b[i], tm_ptype(X, sc, p)); tm_bind(X, sc, p, &b[i]); }
            tm_enter(X, &k, sc, m->argtok);
            X->dep = 0;
            X->cls = tmpl->in && tmpl->in->kind == SC_CLASS ? tmpl->in->d : NULL;
            a = cx_targs(X, tmpl->t->par);
            tm_leave(X, &k);
            tm_args(X, t, tmpl, tmpl->t, a, &v);
            ok = tas_same(v, tmpl->t->npar, args.v, args.n);
            cx_hard(X, &so);
        } else cx_failed(X, &so);
        if (!ok) continue;
        if (!best) { best = s; *bound = b; continue; }
        { /* which is more special? */
            TArg *w = cc_alloc(C, (size_t)(best->t->npar + m->npar + 1) * sizeof *w);
            int x = sp_fits(X, best->t, m->args, w), y = sp_fits(X, m, best->t->args, w);
            if (x && !y) { best = s; *bound = b; tie = 0; } else if (x == y) tie = 1;
        }
    }
    if (best && tie) { /* ordered by all others? */
        for (s = tmpl->t->spec; s; s = s->nextspec) if (s != best) {
            TArg *w = cc_alloc(C, (size_t)(best->t->npar + s->t->npar + 1) * sizeof *w);
            if (sp_fits(X, s->t, args, w) && !sp_fits(X, s->t, best->t->args, w) && sp_fits(X, best->t, s->t->args, w)) { TArg *b = cc_alloc(C, (size_t)(s->t->npar + 1) * sizeof *b); sp_fits(X, s->t, args, b); best = s; *bound = b; }
        }
    }
    return best ? best->t : NULL;
}

static void tm_classhead(Cxx *X, Decl *d, Attr *a) { /* class [[..]] X<..> final */
    XC;
    Name n;
    next(C);
    cx_attrs(X, a, NULL);
    if (TK(X) == T_ID || TK(X) == T_SCOPE) { if (C->t[1].k == '<' || C->t[1].k == T_SCOPE) { while (TK(X) != '{' && TK(X) != ':' && !(TK(X) == T_ID && C->t->id == X->i_final)) { if (TK(X) == '<') C->t = tok_angle(X, C->t); else next(C); } } else next(C); }
    (void)n;
    if (TK(X) == T_ID && C->t->id == X->i_final) { d->cls->isfinal = 1; next(C); }
}

static int tm_levels(Decl *k, Decl **v) { /* the classes around k that were made from templates, the outermost first */
    Decl *w[8];
    int n = 0, i;
    while (k && n < 8) { if (k->made) w[n++] = k; k = k->in && k->in->kind == SC_CLASS ? k->in->d : NULL; }
    for (i = 0; i < n; i++) v[i] = w[n - 1 - i];
    return n;
}
static Scope *tm_outscope(Cxx *X, const OutDef *o, Decl **lv, int n, const TArgs *more) { /* the parameters of all heads */
    Scope *sc = sc_new(X, SC_TMPL, o->sc, NULL);
    int h, i;
    const TParam *p;
    for (h = 0; h < o->nhead; h++) {
        TArg *v = h < n ? lv[h]->bind : more->v;
        for (p = o->par[h], i = 0; p; p = p->next, i++) { if (h < n ? i >= lv[h]->nbind : i >= more->n) return NULL; tm_bind(X, sc, p, &v[i]); }
    }
    return sc;
}

static void cx_template(Cxx *X, int access);

static void tm_attach(Cxx *X, Decl *tmpl) { /* a member template of a class made from a template: what was defined outside of that is read again, with its parameters known */
    XC;
    Decl *lv[8];
    const OutDef *o;
    Soft *soft = X->soft;
    int n;
    if (tmpl->attached || (tmpl->sub != D_TYPE && tmpl->sub != D_VAR) || !tmpl->in || tmpl->in->kind != SC_CLASS) return;
    tmpl->attached = 1;
    n = tm_levels(tmpl->in->d, lv);
    if (!n) return;
    for (o = lv[0]->made->out; o; o = o->next) if (o->id == tmpl->id && o->nhead == n + 1 && !o->iscls == (tmpl->sub != D_TYPE)) {
        OutDef k1 = *o;
        Scope *sc;
        Ctx k;
        k1.nhead = n;
        sc = tm_outscope(X, &k1, lv, n, NULL);
        if (!sc) continue;
        sc->up = tmpl->in;
        X->soft = NULL; C->soft = NULL;
        tm_enter(X, &k, sc, o->head);
        X->dep = 0; X->uneval = 0; X->fn = NULL; X->each = 0; X->cls = tmpl->in->d;
        X->attach = tmpl->in;
        cx_template(X, 0);
        tm_leave(X, &k);
        X->soft = soft; C->soft = soft ? &soft->j : NULL;
    }
}

static void cx_inst(Cxx *X, Tok *t, Decl *d) {
    XC;
    Decl *tmpl = d->from;
    Tmpl *m = NULL;
    TArg *b = NULL;
    Scope *sc;
    Ctx k;
    Attr a = {0};
    Soft *soft = X->soft;
    if (d->expl || d->cls->busy || d->cls->complete) return;
    if (!tmpl) { /* a member class, defined outside: template <class T> class A<T>::B {..} */
        Decl *lv[8];
        int n = tm_levels(d, lv);
        const OutDef *o;
        if (d->lazy) {
            Tok *from = d->lazy;
            Attr at = d->lazyattr;
            d->lazy = NULL;
            X->soft = NULL; C->soft = NULL;
            tm_enter(X, &k, d->in, from);
            X->dep = 0; X->uneval = 0; X->fn = NULL; X->each = 0; X->cls = d->in->d;
            cx_classbody(X, d, d->lazykind, &at);
            tm_leave(X, &k);
            X->soft = soft; C->soft = soft ? &soft->j : NULL;
            return;
        }
        if (!n) return;
        for (o = lv[0]->made->out; o; o = o->next) if (o->iscls && o->id == d->id && o->nhead == n) {
            sc = tm_outscope(X, o, lv, n, NULL);
            if (!sc) continue;
            sc->up = d->in;
            X->soft = NULL; C->soft = NULL;
            tm_enter(X, &k, sc, o->from);
            X->dep = 0; X->uneval = 0; X->fn = NULL; X->each = 0;
            tm_classhead(X, d, &a);
            d->sc->up = sc;
            cx_classbody(X, d, kw(o->from) == KC_class ? 2 : 0, &a);
            tm_leave(X, &k);
            X->soft = soft; C->soft = soft ? &soft->j : NULL;
            return;
        }
        return;
    }
    if (X->inst > 900) { X->soft = NULL; C->soft = NULL; cc_error(C, t, "templates are nested too deeply"); }
    d->cls->busy = 1;
    m = tm_special(X, t, tmpl, d->args, &b);
    d->cls->busy = 0;
    if (!m) { m = tmpl->t; b = d->args.v; }
    if (!m->body) return;
    sc = tm_bindall(X, m->sc, m->par, b);
    d->made = m; d->bind = b; d->nbind = m->npar;
    d->sc->up = sc;
    X->inst++;
    X->soft = NULL; C->soft = NULL; /* errors in it are errors */
    tm_enter(X, &k, sc, m->from);
    X->dep = 0; X->uneval = 0; X->fn = d->thisfn; X->each = 0;
    tm_classhead(X, d, &a);
    cx_classbody(X, d, kw(m->from) == KC_class ? 2 : 0, &a);
    tm_leave(X, &k);
    X->soft = soft; C->soft = soft ? &soft->j : NULL;
    X->inst--;
}

/* ---- bodies that come later ---- */

static void tm_take(Cxx *X, Decl *f, Dcl *d) { /* the body at C->t is that of f */
    XC;
    Param *p, *q;
    for (p = f->param, q = d->par; p && q; p = p->next, q = q->next) if (p->def && !q->def) { q->def = p->def; q->defsc = p->defsc; }
    f->param = d->par;
    f->bodysc = d->psc;
    if (TK(X) == '{' || TK(X) == ':' || KW(X) == KC_try) f->body = C->t;
    else if (accept(C, '=') && KW(X) == K_default) f->isdefaulted = 1;
}

static void cx_defineinst(Cxx *X, Decl *f) {
    XC;
    Ctx k;
    Specs s;
    Dcl d;
    Scope *sc;
    Decl *lv[8], *in;
    int n;
    const OutDef *o;
    if (f->body || f->defined || f->expl) return;
    if (f->kind == D_FUNC && f->from && f->from->t && f->from->t->body) { /* the template was defined after this was made */
        Tmpl *m = f->from->t;
        sc = tm_bindall(X, m->sc, m->par, f->args.v);
        tm_enter(X, &k, sc, m->from);
        X->dep = 0; X->uneval = 0; X->each = 0;
        tm_decl(X, f->from, &s, &d);
        tm_take(X, f, &d);
        if ((s.st & ST_INLINE) || s.isconstexpr) f->isinline = 1;
        tm_leave(X, &k);
        if (f->body) return;
    }
    if (!f->in || f->in->kind != SC_CLASS) return;
    in = f->in->d;
    n = tm_levels(in, lv);
    if (!n) return;
    for (o = lv[0]->made->out; o; o = o->next) {
        Ident *id = f->isctor ? in->id : f->isdtor ? X->i_dtor : f->id;
        if (o->iscls || o->id != id || o->nhead != n + (f->from != NULL)) continue;
        sc = tm_outscope(X, o, lv, n, &f->args);
        if (!sc) continue;
        tm_enter(X, &k, sc, o->from);
        X->dep = 0; X->uneval = 0; X->each = 0; X->cls = in; X->fn = NULL;
        memset(&d, 0, sizeof d);
        cx_specs(X, &s, 2);
        if (!s.ty && !f->isctor && !f->isdtor && !f->isconv) cc_error(C, C->t, "expected a type");
        cx_declarator(X, s.ty ? s.ty : C->base[VOID], &d, 1);
        if (d.n.in == in->sc) {
            if (f->kind == D_FUNC && d.ty->kind == FUNC) {
                if (f->isconv && d.n.conv) d.ty->base = d.n.conv;
                cx_fntype(X, d.ty);
                { Attr a = {0}; ph_tail(C, &a); cx_attrs(X, &a, NULL); }
                { const Field *p = f->ty->params, *q = d.ty->params; for (; p && q && xt_same(p->ty, q->ty); p = p->next, q = q->next) {} if (!p && !q && f->ty->q == d.ty->q && f->ty->len == d.ty->len && (!f->isconv || xt_same(f->ty->base, d.ty->base))) { tm_take(X, f, &d); f->tok = d.tok ? d.tok : f->tok; if ((s.st & ST_INLINE) || s.isconstexpr) f->isinline = 1; } }
            } else if (f->kind == D_VAR && d.ty->kind != FUNC) {
                Scope *c = sc_new(X, SC_TMPL, in->sc, NULL);
                *c = *sc; c->up = in->sc;
                f->bodysc = c;
                f->reach = 1;
                if (d.ty->kind == ARRAY && d.ty->len >= 0) f->ty = d.ty;
                if (TK(X) == '=' || TK(X) == '{' || TK(X) == '(') f->init = C->t;
            }
        }
        tm_leave(X, &k);
        if (f->body || f->init || f->isdefaulted || (f->kind == D_VAR && f->reach)) return;
    }
}

/* ---- variables ---- */

static Decl *cx_varinst(Cxx *X, Tok *t, Decl *tmpl, TArgs a) {
    XC;
    TArg *v, *b;
    Decl *d;
    Tmpl *m;
    Scope *sc;
    Ctx k;
    Specs s;
    Dcl q;
    tm_args(X, t, tmpl, tmpl->t, a, &v);
    d = tm_find(tmpl->t, v, tmpl->t->npar);
    if (d) return d;
    { TArgs w; w.v = v; w.n = tmpl->t->npar; m = tm_special(X, t, tmpl, w, &b); }
    if (!m) { m = tmpl->t; b = v; }
    sc = tm_bindall(X, m->sc, m->par, b);
    if (++X->inst > 900) { X->soft = NULL; C->soft = NULL; cc_error(C, t, "templates are nested too deeply"); }
    tm_enter(X, &k, sc, m->from);
    X->dep = 0; X->uneval = 0; X->each = 0;
    X->cls = tmpl->in && tmpl->in->kind == SC_CLASS ? tmpl->in->d : NULL;
    memset(&q, 0, sizeof q);
    cx_specs(X, &s, 0);
    if (!s.ty) cc_error(C, C->t, "expected a type");
    q.isinit = 0;
    cx_declarator(X, s.ty, &q, 1);
    d = d_new(X, D_VAR, tmpl->id, tmpl->tok, s.isconstexpr ? xt_qual(X, q.ty, Q_CONST) : q.ty);
    d->in = tmpl->in; d->from = tmpl; d->args.v = v; d->args.n = tmpl->t->npar; d->thisfn = NULL;
    d->isconstexpr = s.isconstexpr; d->isinline = 1; d->align = s.a.align;
    d->isstatic = tmpl->in && tmpl->in->kind == SC_CLASS;
    d->bodysc = sc;
    d->reach = 1;
    if (TK(X) == '=' || TK(X) == '{' || TK(X) == '(') d->init = C->t;
    if (cx_hasauto(d->ty) && d->init) { Vinit i; cx_parseinit(X, &i); d->ty = xt_qual(X, cx_vartype(X, t, d->ty, &i), d->ty->q); if (ISCLASS(d->ty) && cx_class(d->ty)->isclosure) { d->ready = NEW(C, Vinit); *d->ready = i; d->ready->from = 0; } }
    tm_put(X, tmpl->t, d);
    if (cx_constvar(X, d) && !d->val && d->init && !ISCLASS(d->ty) && d->ty->kind != ARRAY) { Vinit i; C->t = d->init; cx_parseinit(X, &i); d->ty = cx_vartype(X, t, d->ty, &i); d->val = cx_makevar(X, t, NULL, d->ty, &i, 1); }
    tm_leave(X, &k);
    X->inst--;
    return d;
}

/* ---- declarations ---- */

typedef struct { Tok *name, *id, *end; int isfn, isvar, isop, seen, st, isexplicit, isconstexpr, isinline, isfriend, dtor; Tok *body; } Scan; /* name: where it begins with its scopes; id: its last part; end: what follows it */

static void tm_scan(Cxx *X, Tok *t, Scan *r) { /* finds the name in a declaration without reading the types */
    XC;
    Tok *q = NULL;
    memset(r, 0, sizeof *r);
    for (;;) {
        int k = kw(t);
        if (t->k == T_EOF || t->k == ';') cc_error(C, t, "expected a declaration");
        if (k == KC_decltype || k == K_attribute || k == K_alignas || k == KC_noexcept || k == KC_explicit || k == K_typeof || k == KC_underlying) { if (k == KC_explicit) r->isexplicit = 1; if (k == KC_decltype || k == K_typeof || k == KC_underlying) r->seen = 1; t++; if (t->k == '(') t = cx_skip(X, t); q = NULL; continue; }
        if (t->k == '[' && t[1].k == '[') { t = cx_skip(X, t); continue; }
        if (k == K_static) { r->st |= ST_STATIC; t++; continue; }
        if (k == KC_constexpr) { r->isconstexpr = 1; t++; continue; }
        if (k == K_inline) { r->isinline = 1; t++; continue; }
        if (k == KC_friend) { r->isfriend = 1; if (X->cls && X->cls->cls) X->cls->cls->hasfriend = 1; t++; continue; }
        if (k == KC_operator) {
            r->id = t; r->name = q ? q : t; r->isop = 1; r->isfn = 1;
            t++;
            if (t->k == '(' && t[1].k == ')') t += 2;
            while (t->k != '(') { if (t->k == T_EOF || t->k == ';') cc_error(C, t, "expected '('"); if (t->k == '<' && t > r->id + 1 && t[-1].k == T_ID && tok_istmpl(X, t - 1)) t = tok_angle(X, t); else t++; }
            r->end = t;
            break;
        }
        if (t->k == '~') { r->dtor = 1; if (!q) q = t; t++; continue; }
        if ((t->k == T_ID && !k) || t->k == T_SCOPE) {
            if (!q || !(t[-1].k == T_SCOPE || t[-1].k == '~' || kw(t - 1) == KC_template || t->k == T_SCOPE)) q = t;
            if (t->k == T_SCOPE) { t++; continue; }
            r->id = t;
            t++;
            if (t->k == '<' && tok_istmpl(X, t - 1)) t = tok_angle(X, t);
            if (t->k == T_SCOPE) continue;
            if (t->k == '(' && ((t[1].k == T_ID && t[2].k == ')' && t[3].k == '(') || kw(t + 1) == KC_operator)) { r->seen = 1; q = NULL; continue; } /* T (f)(int) */
            if (t->k == '(' && (r->seen || !(t[1].k == '*' || t[1].k == '&' || t[1].k == T_LAND)|| q == r->id + 1 || (r->id > q && r->id[-1].k == T_SCOPE && !(t[1].k == '*' || t[1].k == '&')))) { r->name = q; r->end = t; r->isfn = 1; break; }
            if (r->seen && (t->k == '=' || t->k == ';' || t->k == '{' || t->k == '[')) { r->name = q; r->end = t; r->isvar = 1; break; }
            if (r->seen && t->k == ')' && t[1].k == '(' && q[-1].k == '(') { r->name = q; r->end = t + 1; r->isfn = 1; break; } /* int (f)(int) */
            r->seen = 1;
            q = NULL;
            continue;
        }
        if (k == KC_template) { t++; continue; }
        if (kw_istype(k) || k == K_auto) r->seen = 1;
        q = NULL;
        t++;
    }
}

static Tok *tm_end(Cxx *X, Tok *t, Tok **body) { /* after the name of a function or variable: the end of the declaration */
    XC;
    *body = NULL;
    for (;;) {
        if (t->k == T_EOF) cc_error(C, t, "unexpected end");
        if (t->k == ';') return t + 1;
        if (t->k == '{' || (t->k == ':') || kw(t) == KC_try) { *body = t; t = tok_body(X, t); return t; }
        if (t->k == '=' ) { for (;; ) { if (t->k == T_EOF) cc_error(C, t, "unexpected end"); if (t->k == ';') return t + 1; if (t->k == '(' || t->k == '{' || t->k == '[') t = cx_skip(X, t); else t++; } }
        if (t->k == '(' || t->k == '[') { t = cx_skip(X, t); continue; }
        if (t->k == '<' && t[-1].k == T_ID && tok_istmpl(X, t - 1)) { t = tok_angle(X, t); continue; }
        t++;
    }
}

static int tm_samehead(const TParam *a, const TParam *b) {
    for (; a && b; a = a->next, b = b->next) { if (a->kind != b->kind || a->pack != b->pack) return 0; if (a->kind == TA_VAL && !xt_same(a->ty, b->ty)) return 0; }
    return !a && !b;
}
static void tm_defaults(TParam *now, TParam *was) { TParam *a, *b, *first = was; for (a = now, b = was; a && b; a = a->next, b = b->next) if (!a->def && b->def) { a->def = b->def; a->defpar = b->defpar ? b->defpar : first; } }

static Decl *tm_same(Cxx *X, Decl *old, Decl *d) { /* was this function template declared before? */
    for (; old; old = old->over) if (old->kind == D_TMPL && old->sub == D_FUNC && old != d && tm_samehead(old->t->par, d->t->par)) {
        const Field *p, *q;
        tm_sig(X, old); tm_sig(X, d);
        if (!old->ty || !d->ty || old->ty->q != d->ty->q || old->ty->len != d->ty->len || !old->ty->variadic != !d->ty->variadic) continue;
        for (p = old->ty->params, q = d->ty->params; p && q && xt_same(p->ty, q->ty); p = p->next, q = q->next) {}
        if (!p && !q && (old->isctor || xt_same(old->ty->base, d->ty->base))) return old;
    }
    return NULL;
}

static void tm_redefine(Decl *old, Decl *d) { /* the definition of what was only declared */
    Tmpl *a = old->t, *b = d->t;
    Param *p, *q;
    tm_defaults(b->par, a->par);
    for (p = old->param, q = d->param; p && q; p = p->next, q = q->next) if (p->def && !q->def) { old->late = a->from; old->latepar = a->par; q->def = p->def; q->defsc = p->defsc; } /* default arguments stay where they were */
    a->par = b->par; a->from = b->from; a->body = b->body; a->sc = b->sc; a->pfrom = b->pfrom;
    old->ty = d->ty; old->param = d->param; old->tok = d->tok;
    old->isinline |= d->isinline; old->isconstexpr |= d->isconstexpr;
}

static void tm_guides(Cxx *X, Decl *cls, Decl *g) { Decl **e = &cls->t->guides; (void)X; while (*e) e = &(*e)->nextspec; *e = g; }

static void tm_special1(Cxx *X, Tok *start, int access); /* template <> .. */

static void sp_add(Cxx *X, Decl *d, Tok *name, Decl *p, Scope *inner) { /* d is a partial specialization of p: name<..> */
    XC;
    Tmpl *m = d->t;
    Scope *sc = X->sc;
    TArg *v;
    Soft so;
    Decl **e;
    if (!p || p->kind != D_TMPL) cc_error(C, name, "'%s' is not a template", name->id->s);
    X->sc = inner;
    C->t = m->argtok = name + 2;
    m->args = cx_targs(X, p->t->par);
    { TArgs a = m->args; cx_soft(X, &so); if (!setjmp(so.j)) { tm_args(X, name, p, p->t, a, &v); m->args.v = v; m->args.n = p->t->npar; cx_hard(X, &so); } else cx_failed(X, &so); }
    X->sc = sc;
    m->of = p;
    for (e = &p->t->spec; *e; e = &(*e)->nextspec) if (tas_same((*e)->t->args.v, (*e)->t->args.n, m->args.v, m->args.n) && tm_samehead((*e)->t->par, m->par)) { if (m->body) { m->out = (*e)->t->out; *(*e)->t = *m; } return; }
    d->in = p->in;
    *e = d;
}

static void tm_emit(Cxx *X, Tok *t, Decl *d) { /* explicit instantiation: other files may use it */
    int k;
    if (!d_internal(X, d)) d->weak = 1;
    if (d->kind == D_FUNC && !d->body && !d->implicit && !d->isdefaulted) cx_defineinst(X, d);
    if (d->kind == D_FUNC && !d->body && !FN_MADEUP(d)) return;
    cx_use(X, t, d);
    for (k = 0; k < (d->isctor || d->isdtor ? 2 : 1); k++) { Sym *s = d->kind != D_FUNC ? d->sym : cx_fnsym(X, d, k * 2); if (s && d->weak) s->weak = 1; }
}

static void cx_template(Cxx *X, int access) {
    XC;
    Scope *sc = X->sc, *inner;
    Tok *t = C->t, *rest, *body, *end;
    Tmpl *m, *head[8];
    int nh = 0, empty = 0, ext = 0, i, k, depth = 0;
    Scan r;
    Decl *d, *old;
    Scope *attach = X->attach;
    Tok *lasthead = C->t;
    X->attach = NULL;
    if (KW(X) == K_extern) { ext = 1; next(C); }
    if (KW(X) == KC_template && C->t[1].k != '<') { /* template class X<int>; */
        next(C);
        k = KW(X);
        if (k == KC_class || k == K_struct || k == K_union) {
            Name n;
            Type *ty;
            next(C);
            { Attr a = {0}; cx_attrs(X, &a, NULL); }
            cx_name(X, &n, 1);
            ty = cx_nametype(X, &n);
            expect(C, ';');
            if (!ty || !ISCLASS(ty)) cc_error(C, t, "expected a class");
            if (ext) { cx_class(ty)->d->extern_ = 1; return; }
            cx_class(ty)->d->extern_ = 0;
            cx_complete(X, t, ty);
            for (d = cx_class(ty)->d->sc->first; d; d = d->next) if ((d->kind == D_FUNC && !d->isdeleted && !d->from) || (d->kind == D_VAR && d->isstatic)) tm_emit(X, t, d);
            return;
        }
        { /* a function or variable */
            Specs s;
            Dcl q;
            memset(&q, 0, sizeof q);
            cx_specs(X, &s, 2);
            cx_declarator(X, s.ty ? s.ty : C->base[VOID], &q, 1);
            expect(C, ';');
            if (q.ty->kind == FUNC && !ext) {
                Scope *in = q.n.in && q.n.in->kind == SC_CLASS && q.n.in->d->from ? q.n.in : NULL;
                DSet *w = q.n.set ? q.n.set : look_up(X, q.n.id, 0);
                Decl *f = NULL;
                cx_fntype(X, q.ty);
                if (in) { /* a member of a class template */
                    f = fn_find(sc_find(in, q.n.id == in->d->id ? X->i_ctor : q.n.id), q.ty, NULL);
                    if (f) { tm_emit(X, t, f); return; }
                }
                w->args = q.n.args; w->targs = q.n.hasargs;
                f = cx_pick(X, w, q.ty);
                if (!f) cc_error(C, t, "no template fits '%s'", q.n.id->s);
                tm_emit(X, t, f);
            } else if (!ext && q.n.set && q.n.set->n && q.n.set->v[0]->kind == D_VAR) tm_emit(X, t, q.n.set->v[0]);
            return;
        }
    }
    /* the heads */
    while (KW(X) == KC_template) {
        if (nh == 8) cc_error(C, t, "too many 'template <..>'");
        lasthead = C->t;
        next(C);
        m = head[nh++] = NEW(C, Tmpl);
        if (TK(X) == '<' && C->t[1].k == '>') { next(C); next(C); empty++; continue; }
        { Scope *s; for (depth = 0, s = X->sc; s; s = s->up) if (s->kind == SC_TMPL && s->first && s->first->istparam) depth++; }
        tm_params(X, m, depth);
    }
    inner = X->sc;
    rest = C->t;
    if (nh && empty == nh) { X->sc = sc; tm_special1(X, rest, access); return; }
    if (nh && empty) { for (i = k = 0; i < nh; i++) if (head[i]->par) head[k++] = head[i]; nh = k; }
    m = nh ? head[nh - 1] : NEW(C, Tmpl);
    m->sc = sc; m->from = rest;
    X->dep++;
    for (;;) { /* attributes before it */ if (TK(X) == '[' && C->t[1].k == '[') C->t = cx_skip(X, C->t); else break; }
    k = KW(X);
    if (k == KC_using) { /* template <..> using X = ..; */
        Ident *id;
        next(C);
        id = C->t->id;
        d = d_new(X, D_TMPL, id, C->t, NULL);
        next(C);
        m->from = C->t;
        while (TK(X) != '=') { if (TK(X) == '(' || TK(X) == '[') C->t = cx_skip(X, C->t); else if (TK(X) == T_EOF) cc_error(C, d->tok, "expected '='"); else next(C); }
        next(C);
        d->sub = D_USING; d->t = m; d->access = (uint8_t)access;
        C->t = tm_end(X, C->t, &body);
        sc_add(X, sc, d);
        goto out;
    }
    if (k == KC_class || k == K_struct || k == K_union || (k == KC_friend && (kw(C->t + 1) == KC_class || kw(C->t + 1) == K_struct || kw(C->t + 1) == K_union))) {
        Tok *q = C->t + (k == KC_friend ? 2 : 1), *from = C->t, *name, *last = NULL, *args = NULL;
        while (kw(q) == K_attribute || kw(q) == K_alignas || (q->k == '[' && q[1].k == '[')) q = q->k == '[' ? cx_skip(X, q) : cx_skip(X, q + 1);
        name = q;
        while (q->k == T_ID || q->k == T_SCOPE) { if (q->k == T_ID && q->id == X->i_final && last && q[-1].k != T_SCOPE) break; if (q->k == T_ID) { last = q; args = NULL; } q++; if (q->k == '<') { args = q + 1; q = tok_angle(X, q); } if (q->k != T_SCOPE && !(q[-1].k == T_SCOPE)) break; }
        if (last && (q->k == '{' || q->k == ':' || q->k == ';' || (q->k == T_ID && q->id == X->i_final))) {
            int def;
            if (k == KC_friend) { if (X->cls && X->cls->cls) X->cls->cls->hasfriend = 1; while (TK(X) != ';') next(C); next(C); goto out; }
            for (body = q; body->k != '{' && body->k != ':' && body->k != ';'; body++) {}
            def = body->k != ';';
            if (def) { Tok *e = body; if (e->k == ':') while (e->k != '{') { if (e->k == '<') e = tok_angle(X, e); else if (e->k == '(') e = cx_skip(X, e); else e++; if (e->k == T_EOF) cc_error(C, last, "expected '{'"); } end = cx_skip(X, e); } else { end = body; body = NULL; }
            m->from = from; m->isunion = k == K_union;
            m->body = body;
            C->t = end;
            expect(C, ';');
            if (last != name && last[-1].k == T_SCOPE) goto outside; /* a member class; r is set below */
            if (args) { /* a partial specialization */
                Decl *p = look_one(look_in(X, sc, last->id, 1)), **e;
                Tok *save = C->t;
                if (!p || p->kind != D_TMPL) p = look_one(look_up(X, last->id, 1));
                if (p && p->kind == D_TYPE && p->cls && p->cls->d->from) p = p->cls->d->from;
                if (!p || p->kind != D_TMPL || p->istparam) cc_error(C, last, "'%s' is not a template", last->id->s);
                X->sc = inner;
                C->t = args;
                m->argtok = args;
                m->args = cx_targs(X, p->t->par);
                { TArg *v; Soft so; volatile int ok = 0; TArgs a = m->args; cx_soft(X, &so); if (!setjmp(so.j)) { tm_args(X, last, p, p->t, a, &v); ok = 1; m->args.v = v; m->args.n = p->t->npar; cx_hard(X, &so); } else cx_failed(X, &so); (void)ok; }
                C->t = save;
                for (e = &p->t->spec; *e; e = &(*e)->nextspec) if (tas_same((*e)->t->args.v, (*e)->t->args.n, m->args.v, m->args.n) && tm_samehead((*e)->t->par, m->par)) { if (body) { m->out = (*e)->t->out; *(*e)->t = *m; } goto out; }
                d = d_new(X, D_TMPL, last->id, last, NULL);
                d->sub = D_TYPE; d->t = m; d->in = p->in;
                m->of = p;
                *e = d;
                goto out;
            }
            for (old = sc_find(sc, last->id); old && !(old->kind == D_TMPL && old->sub == D_TYPE); old = old->over) {}
            if (old) { /* declared before */
                if (body && old->t->body) cc_error(C, last, "'%s' is defined twice", last->id->s);
                if (body) { tm_defaults(m->par, old->t->par); old->t->par = m->par; old->t->npar = m->npar; old->t->from = m->from; old->t->body = m->body; old->t->sc = m->sc; old->t->pfrom = m->pfrom; old->tok = last; } else tm_defaults(old->t->par, m->par);
                goto out;
            }
            d = d_new(X, D_TMPL, last->id, last, NULL);
            d->sub = D_TYPE; d->t = m; d->access = (uint8_t)access;
            sc_add(X, sc, d);
            goto out;
        }
    }
    tm_scan(X, C->t, &r);
    end = tm_end(X, r.end, &body);
    if (r.isvar) for (body = r.end; body->k == '['; body = cx_skip(X, body)) {}
    m->body = r.isvar ? body->k == ';' ? NULL : body : body;
    if (r.name != r.id && r.isfriend) { C->t = end; goto out; } /* access is not checked */
    if (r.name != r.id && !(r.dtor && r.name + 1 == r.id)) { /* A<T>::f */
        Tok *q;
        OutDef *o;
        Scope *in;
        Decl *c;
        if (0) {
        outside:
            memset(&r, 0, sizeof r);
            r.name = C->t; /* found again from the head */
            { Tok *w = m->from + 1; while (kw(w) == K_attribute || kw(w) == K_alignas || (w->k == '[' && w[1].k == '[')) w = w->k == '[' ? cx_skip(X, w) : cx_skip(X, w + 1); r.name = w; for (; w->k == T_ID || w->k == T_SCOPE; ) { if (w->k == T_ID) { if (w->id == X->i_final && w[-1].k != T_SCOPE) break; r.id = w; } w++; if (w->k == '<') w = tok_angle(X, w); if (w->k != T_SCOPE && w[-1].k != T_SCOPE) break; } }
            end = C->t;
            r.isvar = 2;
        }
        q = r.name; in = NULL; c = NULL;
        if (q->k == T_SCOPE) { in = X->global; q++; }
        if (attach) in = attach;
        else for (;;) { /* the class template that it belongs to */
            DSet *w = in ? look_in(X, in, q->id, 1) : look_up(X, q->id, 1);
            c = look_one(w);
            if (!c) cc_error(C, q, "'%s' is not declared", q->id->s);
            if (c->kind == D_TYPE && c->cls && c->cls->d->from && q[1].k == '<') { c = c->cls->d->from; }
            if (c->kind == D_NS) in = c->sc;
            else if (c->kind == D_TMPL) break;
            else if (c->kind == D_TYPE && c->cls) in = c->cls->d->sc;
            else cc_error(C, q, "'%s' is not a class", q->id->s);
            q++;
            if (q->k == '<') q = tok_angle(X, q);
            if (q->k == T_SCOPE) q++;
            if (kw(q) == KC_template) q++;
            if (q == r.id || q->k != T_ID || kw(q)) { c = NULL; break; }
        }
        if (!c) { /* a member template of a class that is none itself */
            Ident *id = r.id->id;
            d = d_new(X, D_TMPL, id, r.id, NULL);
            d->sub = r.isvar == 2 ? D_TYPE : r.isvar ? D_VAR : D_FUNC; d->t = m; d->in = in; m->sc = attach ? sc : in;
            if (d->sub != D_FUNC && r.id[1].k == '<') { /* a partial specialization */
                sp_add(X, d, r.id, look_one(look_in(X, in, id, 0)), inner);
                C->t = end;
                goto out;
            }
            if (r.isop) { Name n; memset(&n, 0, sizeof n); C->t = r.id + 1; X->sc = inner; d->id = id = cx_opname(X, &n); if (n.conv) d->isconv = 1; }
            if (in->d && id == in->d->id && d->sub == D_FUNC) { d->isctor = 1; d->id = id = X->i_ctor; }
            m->sc = attach ? sc : in;
            if (d->sub == D_FUNC) {
                Scope *up = m->sc;
                m->sc = sc; d->thisfn = NULL;
                old = tm_same(X, sc_find(in, id), d);
                (void)up;
            } else for (old = sc_find(in, id); old && !(old->kind == D_TMPL && old->sub == d->sub); old = old->over) {}
            if (!old) cc_error(C, r.id, "'%s' is not declared in '%s'", id->s, in->d ? d_str(X, in->d) : "::");
            tm_redefine(old, d);
            C->t = end;
            goto out;
        }
        o = NEW(C, OutDef);
        for (i = 0; i < nh; i++) o->par[i] = head[i]->par;
        o->nhead = nh; o->from = m->from; o->head = lasthead; o->sc = sc; o->iscls = r.isvar == 2;
        o->id = r.id->id;
        if (r.isop) { Name n; memset(&n, 0, sizeof n); C->t = r.id + 1; X->sc = inner; o->id = cx_opname(X, &n); }
        if (r.dtor) o->id = X->i_dtor;
        if (q[1].k == '<') { /* A<T>, or a specialization A<T *> */
            TArgs a;
            TArg *v;
            Decl *s;
            Tmpl *to = c->t;
            C->t = q + 2;
            X->sc = inner;
            a = cx_targs(X, c->t->par);
            if (c->t->spec) {
                Soft so;
                cx_soft(X, &so);
                if (!setjmp(so.j)) { tm_args(X, q, c, c->t, a, &v); a.v = v; a.n = c->t->npar; cx_hard(X, &so); } else cx_failed(X, &so);
                for (s = c->t->spec; s; s = s->nextspec) if (tas_same(s->t->args.v, s->t->args.n, a.v, a.n)) to = s->t;
            }
            { OutDef **e = &to->out; while (*e) e = &(*e)->next; *e = o; }
        } else { OutDef **e = &c->t->out; while (*e) e = &(*e)->next; *e = o; }
        C->t = end;
        goto out;
    }
    /* a function or variable template */
    d = d_new(X, D_TMPL, r.id->id, r.id, NULL);
    d->sub = r.isvar ? D_VAR : D_FUNC;
    d->t = m;
    d->access = (uint8_t)access;
    d->isstatic = (r.st & ST_STATIC) != 0;
    d->isexplicit = (uint8_t)r.isexplicit;
    d->isconstexpr = (uint8_t)r.isconstexpr;
    d->isinline = (uint8_t)(r.isinline || r.isconstexpr || sc->kind == SC_CLASS);
    if (r.isop) { Name n; memset(&n, 0, sizeof n); C->t = r.id + 1; X->sc = inner; d->id = cx_opname(X, &n); if (n.conv) d->isconv = 1; }
    if (d->sub == D_FUNC && !r.seen) { /* no type before the name: a constructor or deduction guide */
        if (sc->kind == SC_CLASS && r.id->id == sc->d->id) { d->isctor = 1; d->id = X->i_ctor; }
        else if (!d->isconv) {
            Decl *c = look_one(look_up(X, r.id->id, 1));
            Tok *w, *g, *a = cx_skip(X, r.end);
            int n;
            if (!c || c->kind != D_TMPL) cc_error(C, r.id, "'%s' has no type", r.id->id->s);
            if (a->k != T_ARROW) cc_error(C, a, "expected '->'");
            d->isguide = 1; d->in = sc;
            n = (int)(end - r.id);
            g = w = cc_alloc(C, (size_t)(n + 4) * sizeof *g);
            w = lam_tok(w, r.id, ';', ";", NULL); w = lam_tok(w, r.id, T_ID, "auto", cc_id(C, "auto"));
            *w = *r.id; w->id = cc_id(C, "guide:"); w++;
            memcpy(w, r.id + 1, (size_t)(n - 1) * sizeof *w);
            lam_tok(w + n - 1, r.id, T_EOF, "", NULL);
            m->from = g + 1; m->body = NULL;
            tm_guides(X, c, d);
            C->t = end;
            goto out;
        }
    }
    if (r.isfriend) {
        Scope *ns = sc;
        while (ns->kind != SC_NS) ns = ns->up;
        m->member = X->cls;
        d->in = ns;
        d->isfriend = 1;
        d->isinline = m->body != NULL;
        if (!m->body) { /* perhaps it was declared before */
            Decl *o;
            Soft so;
            cx_soft(X, &so);
            if (!setjmp(so.j)) { o = tm_same(X, sc_find(ns, d->id), d); cx_hard(X, &so); } else { cx_failed(X, &so); o = NULL; }
            if (o) d = o; else sc_add(X, ns, d);
        }
        { Class *c = X->cls->cls; if (c->npend == c->cpend) { Decl **v = cc_alloc(C, (size_t)(c->cpend = c->cpend * 2 + 4) * sizeof *v); if (c->npend) memcpy(v, c->pend, (size_t)c->npend * sizeof *v); c->pend = v; } c->pend[c->npend++] = d; }
        C->t = end;
        goto out;
    }
    d->in = sc;
    if (d->sub == D_VAR) {
        Tok *q = r.id + 1;
        if (q->k == '<') { /* a partial specialization */
            sp_add(X, d, r.id, look_one(look_in(X, sc, r.id->id, 0)), inner);
            C->t = end;
            goto out;
        }
        for (old = sc_find(sc, d->id); old && old->kind != D_TMPL; old = old->over) {}
        if (old) tm_redefine(old, d); else sc_add(X, sc, d);
        C->t = end;
        goto out;
    }
    old = sc_find(sc, d->id) ? tm_same(X, sc_find(sc, d->id), d) : NULL;
    if (old && old->isfriend) { old->isfriend = 0; }
    if (old && m->body && old->t->body) cc_error(C, r.id, "'%s' is defined twice", d_str(X, d));
    if (old) { if (m->body) tm_redefine(old, d); else tm_defaults(old->t->par, m->par); }
    else sc_add(X, sc, d);
    C->t = end;
out:
    X->dep--;
    X->sc = sc;
}

/* template <> class A<int> {..}; template <> void f<int>(int) {..} */
static void tm_special1(Cxx *X, Tok *start, int access) {
    XC;
    Scope *sc = X->sc;
    int k = KW(X);
    Specs s;
    Dcl d;
    (void)access;
    if (k == KC_class || k == K_struct || k == K_union) {
        Tok *q = C->t + 1;
        while (kw(q) == K_attribute || kw(q) == K_alignas || (q->k == '[' && q[1].k == '[')) q = q->k == '[' ? cx_skip(X, q) : cx_skip(X, q + 1);
        while (q->k == T_ID || q->k == T_SCOPE) { q++; if (q->k == '<') q = tok_angle(X, q); if (q->k != T_SCOPE && q[-1].k != T_SCOPE) break; }
        if (q->k == '{' || q->k == ':' || q->k == ';' || (q->k == T_ID && q->id == X->i_final)) {
            Attr a = {0};
            Name n;
            Type *ty;
            Decl *c;
            next(C);
            cx_attrs(X, &a, NULL);
            cx_name(X, &n, 1);
            ty = cx_nametype(X, &n);
            if (!ty || !ISCLASS(ty)) cc_error(C, start, "'%s' is not a class", n.id->s);
            c = cx_class(ty)->d;
            if (c->expl && TK(X) == ';') { next(C); return; } /* declared again */
            if (cx_class(ty)->complete || cx_class(ty)->busy) cc_error(C, n.tok, c->expl ? "'%s' is defined twice" : "'%s' was used before this", xt_str(X, ty));
            c->expl = 1;
            if (accept(C, ';')) return;
            if (TK(X) == T_ID && C->t->id == X->i_final) { c->cls->isfinal = 1; next(C); }
            c->tok = n.tok;
            { Decl *fn = X->fn; X->fn = NULL; cx_classbody(X, c, k == KC_class ? 2 : 0, &a); X->fn = fn; }
            expect(C, ';');
            return;
        }
    }
    memset(&d, 0, sizeof d);
    cx_specs(X, &s, 2);
    cx_declarator(X, s.ty ? s.ty : C->base[VOID], &d, 1);
    { Attr a = {0}; ph_tail(C, &a); cx_attrs(X, &a, NULL); }
    if (d.ty->kind == FUNC) {
        DSet *w = NEW(C, DSet);
        Decl *f = NULL, *g;
        int i;
        *w = *(d.n.in ? look_in(X, d.n.in, d.n.in->d && d.n.id == d.n.in->d->id ? X->i_ctor : d.n.id, 0) : look_in(X, sc, d.n.id, 0));
        if (!w->n) *w = *look_up(X, d.n.id, 0);
        cx_fntype(X, d.ty);
        if (d.n.conv) d.ty->base = d.n.conv;
        w->args = d.n.args; w->targs = d.n.hasargs;
        for (i = 0; i < w->n; i++) {
            Decl *v = w->v[i];
            if (v->kind == D_FUNC && !d.n.hasargs && v->in && v->in->kind == SC_CLASS && fn_find(v, d.ty, v->isconv ? v : NULL) == v) { f = v; break; } /* a member of a class template */
            if (v->kind != D_TMPL) continue;
            g = cx_deduce(X, NULL, v, w, NULL, 0, d.ty);
            if (g && xt_same(g->ty, d.ty) && (!f || cx_moretmpl(X, v, f->from, -1) > 0)) f = g;
        }
        if (!f) cc_error(C, d.tok, "no template fits '%s'", d.n.id->s);
        f->expl = 1; f->isdeleted = 0;
        f->isinline = s.isconstexpr || (s.st & ST_INLINE) != 0;
        f->body = NULL;
        if (TK(X) == '=' ) { next(C); if (KW(X) == KC_delete) f->isdeleted = 1; next(C); expect(C, ';'); return; }
        if (accept(C, ';')) return;
        { Param *p, *q; for (p = f->param, q = d.par; p && q; p = p->next, q = q->next) if (p->def && !q->def) { q->def = p->def; q->defsc = p->defsc; } }
        f->param = d.par; f->bodysc = d.psc; f->tok = d.tok;
        f->used = 0;
        if (f->sym) { f->sym->weak = 0; if (!f->sym->isstatic && f->isinline) f->sym->weak = 2; }
        cx_fndef(X, f);
        return;
    }
    { /* a variable */
        Decl *v = NULL;
        Vinit i;
        if (d.n.set && d.n.set->n && d.n.set->v[0]->kind == D_TMPL) {
            TArg *a;
            Decl *m = d.n.set->v[0];
            tm_args(X, d.tok, m, m->t, d.n.args, &a);
            if (tm_find(m->t, a, m->t->npar)) cc_error(C, d.tok, "'%s' was used before this", m->id->s);
            v = d_new(X, D_VAR, m->id, d.tok, s.isconstexpr ? xt_qual(X, d.ty, Q_CONST) : d.ty);
            v->in = m->in; v->from = m; v->args.v = a; v->args.n = m->t->npar; v->thisfn = NULL;
            tm_put(X, m->t, v);
            v->isstatic = m->in->kind == SC_CLASS;
        } else if (d.n.in) v = look_one(look_in(X, d.n.in, d.n.id, 0));
        if (!v || v->kind != D_VAR) cc_error(C, d.tok, "no template fits '%s'", d.n.id->s);
        v->expl = 1;
        v->isconstexpr |= s.isconstexpr;
        v->isinline = s.isconstexpr || (s.st & ST_INLINE) != 0;
        if (TK(X) == ';' && d.n.in && v->in->kind == SC_CLASS) { v->init = NULL; next(C); return; } /* only a declaration */
        X->cls = v->in->kind == SC_CLASS ? v->in->d : NULL;
        v->init = NULL; v->bodysc = sc;
        cx_parseinit(X, &i);
        v->used = 1;
        cx_globalvar(X, d.tok, v, &i);
        X->cls = NULL;
        expect(C, ';');
    }
}

/* ---- std::vector v{1, 2}: the arguments of the class from those of the constructor ---- */

typedef struct Ctor { struct Ctor *next; Decl *f; } Ctor; /* a constructor as a function template that makes the class */

static void ct_types(Cxx *X, Tok *t, Tok *e) { /* the types that a class declares, with its parameters unknown */
    XC;
    while (t < e) {
        int k;
        Tok *stop;
        while ((kw(t) == KC_public || kw(t) == KC_private || kw(t) == KC_protected) && t[1].k == ':') t += 2;
        k = kw(t); stop = t;
        while (stop < e && stop->k != ';' && stop->k != '{') { if (stop->k == '(' || stop->k == '[') stop = cx_skip(X, stop); else stop++; }
        if ((k == K_typedef || k == KC_using) && stop->k == ';') {
            Soft s;
            cx_soft(X, &s);
            if (!setjmp(s.j)) {
                C->t = t + 1;
                if (k == K_typedef) { Specs q; Dcl d; memset(&d, 0, sizeof d); cx_specs(X, &q, 0); if (q.ty) { cx_declarator(X, q.ty, &d, 1); if (d.named && !d.n.in) { Decl *n = d_new(X, D_TYPE, d.n.id, t, d.ty); if (ISCLASS(d.ty)) n->cls = cx_class(d.ty); sc_add(X, X->sc, n); } } }
                else if (TK(X) == T_ID && C->t[1].k == '=') { Ident *id = C->t->id; Type *ty; Decl *n; C->t += 2; ty = cx_typeid(X); n = d_new(X, D_TYPE, id, t, ty); if (ISCLASS(ty)) n->cls = cx_class(ty); sc_add(X, X->sc, n); }
                cx_hard(X, &s);
            } else cx_failed(X, &s);
        }
        if (stop < e && stop->k == '{') { t = cx_skip(X, stop); continue; }
        t = stop + 1;
    }
}

static Ctor *ct_find(Cxx *X, Decl *tmpl) {
    XC;
    Tmpl *m = tmpl->t;
    Ctor *first = NULL, **e = &first;
    Tok *t, *end;
    Scope *sc;
    const TParam *p;
    Ctx k;
    if (m->ctors) return m->ctors;
    for (t = m->body; t->k != '{'; ) { if (t->k == '<') t = tok_angle(X, t); else if (t->k == '(') t = cx_skip(X, t); else t++; }
    end = cx_skip(X, t) - 1;
    sc = sc_new(X, SC_TMPL, m->sc, NULL);
    for (p = m->par; p; p = p->next) { Decl *w = NEW(C, Decl); *w = *p->d; w->next = w->over = NULL; sc_add(X, sc, w); }
    tm_enter(X, &k, sc, t + 1);
    X->dep = 1; X->uneval = 1; X->cls = NULL;
    ct_types(X, t + 1, end);
    for (t++; t < end; ) {
        Tok *stop = t, *open = NULL, *from = t;
        while ((kw(t) == KC_public || kw(t) == KC_private || kw(t) == KC_protected) && t[1].k == ':') t += 2;
        from = t;
        while (kw(from) == KC_explicit || kw(from) == KC_constexpr || kw(from) == K_inline || kw(from) == K_attribute || (from->k == '[' && from[1].k == '[')) from = kw(from) == K_attribute ? cx_skip(X, from + 1) : from->k == '[' ? cx_skip(X, from) : from + 1;
        if (from->k == T_ID && from->id == tmpl->id && from[1].k == '(') open = from + 1;
        if (open) { /* C(..) */
            Soft s;
            cx_soft(X, &s);
            if (!setjmp(s.j)) {
                Decl *f = d_new(X, D_TMPL, X->i_ctor, from, NULL);
                Ctor *c = NEW(C, Ctor);
                Type *ty = ty_new(C, FUNC, C->base[VOID]);
                Param *q;
                Field **fe = &ty->params;
                int var = 0;
                Scope *was = X->sc;
                X->sc = sc_new(X, SC_PARAM, was, NULL);
                C->t = open + 1;
                f->param = cx_params(X, &var);
                X->sc = was;
                ty->variadic = var;
                for (q = f->param; q; q = q->next) { Field *n = NEW(C, Field); n->ty = q->ty; *fe = n; fe = &n->next; }
                f->ty = ty; f->sub = D_FUNC; f->t = m;
                if (!(TK(X) == '=' && kw(C->t + 1) == KC_delete)) { c->f = f; *e = c; e = &c->next; }
                cx_hard(X, &s);
            } else cx_failed(X, &s);
        }
        for (stop = open ? cx_skip(X, open) : t; stop < end && stop->k != ';' && stop->k != '{'; ) { if (open && stop->k == ':') { stop = tok_body(X, stop); break; } if (stop->k == '(' || stop->k == '[') stop = cx_skip(X, stop); else stop++; }
        if (stop < end && stop->k == '{') stop = cx_skip(X, stop);
        if (stop < end && stop->k == ';') stop++;
        t = stop > t ? stop : t + 1;
    }
    tm_leave(X, &k);
    return m->ctors = first;
}

static Decl *cx_ctad(Cxx *X, Tok *t, Decl *tmpl, Node **arg, int na, int flags) {
    XC;
    Tmpl *m = tmpl->t;
    Decl *g;
    Ctor *c;
    int pass;
    if (tmpl->sub == D_USING || !m->body) cc_error(C, t, "the arguments of '%s' are missing", tmpl->id->s);
    if (na == 1 && arg[0]->op != X_LIST && arg[0]->op != X_SET && ISCLASS(arg[0]->ty) && cx_class(arg[0]->ty)->d->from == tmpl) return cx_class(arg[0]->ty)->d; /* a copy */
    if (m->guides) {
        DSet *s = set_new(X, tmpl->id);
        Decl *f;
        int un = X->uneval;
        for (g = m->guides; g; g = g->nextspec) set_put(X, s, g);
        X->uneval++;
        f = cx_overload(X, NULL, s, NULL, arg, na, CF_EXPLICIT, NULL);
        X->uneval = un;
        if (f && ISCLASS(f->ty->base)) return cx_class(f->ty->base)->d;
    }
    for (pass = flags & CF_LIST ? 0 : 1; pass < 2; pass++) for (c = ct_find(X, tmpl); c; c = c->next) {
        Un u;
        TArg *b = cc_alloc(C, (size_t)(m->npar + 1) * sizeof *b), *v;
        const Field *p;
        const Param *q;
        const TParam *r;
        int i, ok = 1;
        TArgs a;
        Soft s;
        Type *volatile ty = NULL;
        memset(b, 0, (size_t)(m->npar + 1) * sizeof *b);
        u.m = m; u.b = b; u.pk = -1; u.fixed = NULL;
        p = c->f->ty->params; q = c->f->param;
        if (!pass) { /* from a std::initializer_list */
            Type *l = p ? xt_plain(X, xt_noref(p->ty)) : NULL;
            if (!l || l->cx != XT_TID || strcmp(((Decl *)l->x)->id->s, "initializer_list") || !na) continue;
            for (i = 0; i < na && ok; i++) ok = de_arg(X, &u, l->args.v[0].ty, arg[i]);
            p = p->next; q = q->next;
        } else for (i = 0; i < na && ok; i++) {
            if (!p) { ok = 0; break; }
            if (p->ty->cx == XT_PACK) { int k; for (k = 0; i < na && ok; i++, k++) { u.pk = k; ok = de_arg(X, &u, p->ty->base, arg[i]); } u.pk = -1; p = p->next; q = q->next; break; }
            ok = xt_dep(p->ty) ? de_arg(X, &u, p->ty, arg[i]) : cx_conv(X, arg[i], p->ty, 0).rank != CV_NONE;
            p = p->next; q = q->next;
        }
        for (; ok && p; p = p->next, q = q->next) if (!q->def && p->ty->cx != XT_PACK) ok = 0;
        if (!ok) continue;
        memset(&a, 0, sizeof a);
        for (r = m->par, i = 0; r && ok; r = r->next, i++) { if (b[i].kind == TA_NONE) { if (r->def || r->pack) break; ok = 0; } else ta_push(X, &a, b[i]); }
        if (!ok) continue;
        cx_soft(X, &s);
        if (!setjmp(s.j)) { tm_args(X, t, tmpl, m, a, &v); ty = tm_class(X, t, tmpl, v)->ty; cx_hard(X, &s); } else cx_failed(X, &s);
        if (ty) return cx_class(ty)->d;
    }
    cc_error(C, t, "the arguments of '%s' cannot be found out", tmpl->id->s);
    return NULL;
}
