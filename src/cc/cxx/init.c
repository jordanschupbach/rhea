/* How objects are made and destroyed.

   A new object of a class that is not made yet is an N_OBJ: a makes it in the variable sym. When it is known
   where it belongs, b becomes that address, and nothing has to be copied. If it stays a temporary object it is
   destroyed at the end of the full expression; cx_temp notes that in X->temps. */

static void cx_wantclass(Cxx *X, Tok *t, Type *ty) {
    cx_complete(X, t, ty);
    if (!cx_class(ty)->complete && !cx_class(ty)->busy) cc_error(X->C, t, "'%s' is not complete", xt_str(X, ty));
}

static DSet *cx_ctors(Cxx *X, Tok *t, Class *c) {
    DSet *s = set_new(X, X->i_ctor);
    Decl *d;
    (void)t;
    for (d = sc_find(c->d->sc, X->i_ctor); d; d = d->over) { Decl *q = d_real(d); if (d_isfn(q)) set_put(X, s, q); }
    s->cls = c->d;
    s->id = X->i_ctor;
    return s;
}

static void convs_put(Cxx *X, DSet *s, Class *c) {
    Decl *d;
    int i, n = s->n;
    for (d = sc_find(c->d->sc, X->i_conv); d; d = d->over) {
        Decl *q = d_real(d);
        for (i = 0; i < n; i++) if (s->v[i]->kind == D_FUNC && q->kind == D_FUNC && xt_same(s->v[i]->ty->base, q->ty->base)) break; /* hidden by one of a derived class */
        if (i == n) set_put(X, s, q);
    }
    for (i = 0; i < c->nbase; i++) convs_put(X, s, c->base[i].cls->cls);
}
static DSet *cx_convs(Cxx *X, Tok *t, Class *c) {
    DSet *s = set_new(X, X->i_conv);
    cx_complete(X, t, c->ty);
    convs_put(X, s, c);
    return s;
}

static Decl *cx_initlist(Cxx *X, Type *ty, Type **elem) {
    Decl *d;
    if (!ISCLASS(ty) || !cx_class(ty)) return NULL;
    d = cx_class(ty)->d;
    if (!d->from || !d->id || d->in != X->std || strcmp(d->id->s, "initializer_list") || !d->args.n || d->args.v[0].kind != TA_TYPE) return NULL;
    if (elem) *elem = d->args.v[0].ty;
    return d;
}

/* ---- places ---- */

/* Makes the value v, which is new, at the address p. */
static Node *cx_objat(Cxx *X, Tok *t, Node *p, Node *v) {
    XC;
    Node *n, *d;
    if (v->op == N_OBJ && !v->b) {
        n = NEW(C, Node);
        *n = *v;
        n->b = p;
        return nd_new(C, N_CAST, t, C->base[VOID], n, NULL);
    }
    if (ISCLASS(v->ty) && cx_class(v->ty)->empty) return nd_new(C, N_CAST, t, C->base[VOID], v, NULL); /* there is nothing to copy, and its byte may belong to something else */
    d = nd_new(C, N_DEREF, t, xt_plain(X, v->ty), nd_cast(C, t, p, ty_ptr(C, xt_plain(X, v->ty))), NULL);
    return nd_new(C, N_CAST, t, C->base[VOID], nd_new(C, N_ASSIGN, t, d->ty, d, v), NULL);
}

static Node *cx_seq(Cxx *X, Tok *t, Node *a, Node *b) { /* a, then b; either may be NULL */
    if (!a) return b;
    if (!b) return a;
    return nd_new(X->C, N_COMMA, t, b->ty, a, b);
}


static int cx_hasmptr(Type *ty) { /* does its null value have bytes that are not 0? */
    Field *f;
    while (ty->kind == ARRAY) ty = ty->base;
    if (ty->cx == XT_MPTR) return 1;
    if (ISCLASS(ty)) for (f = ty->rec->fields; f; f = f->next) { if (cx_hasmptr(f->ty)) return 1; if (cx_class(ty)->isunion) break; }
    return 0;
}

static Node *cx_newobj(Cxx *X, Tok *t, Type *ty, Node **var);
static Node *cx_zeroed(Cxx *X, Tok *t, Type *ty);

static Node *cx_nulls(Cxx *X, Tok *t, Node *place, Type *ty) { /* the null pointers to members in an object of zeros */
    XC;
    Node *r = NULL, *at;
    int64_t i;
    Field *f;
    if (!cx_hasmptr(ty)) return NULL;
    if (ty->cx == XT_MPTR) return nd_new(C, N_ASSIGN, t, C->base[LONG], cx_retype(X, place, C->base[LONG]), nd_int(C, t, C->base[LONG], -1));
    at = cx_addr(X, t, place);
    if (ty->kind == ARRAY) {
        if (ty->len > 65536) cc_error(C, t, "an array of this size with pointers to members is not supported");
        for (i = 0; i < ty->len; i++) r = cx_seq(X, t, r, cx_nulls(X, t, nd_new(C, N_DEREF, t, xt_plain(X, ty->base), cx_addbytes(X, t, at, nd_int(C, t, C->base[LONG], i * ty_size(C, t, ty->base)), ty_ptr(C, xt_plain(X, ty->base))), NULL), ty->base));
    } else for (f = ty->rec->fields; f; f = f->next) {
        r = cx_seq(X, t, r, cx_nulls(X, t, nd_new(C, N_DEREF, t, xt_plain(X, f->ty), cx_addbytes(X, t, at, nd_int(C, t, C->base[LONG], f->off), ty_ptr(C, xt_plain(X, f->ty))), NULL), f->ty));
        if (cx_class(ty)->isunion) break;
    }
    return r;
}

static Node *cx_zeroat(Cxx *X, Tok *t, Node *place, Type *ty) { /* makes the object there one of zeros and null pointers */
    XC;
    ty = xt_plain(X, ty);
    return cx_seq(X, t, nd_new(C, N_ASSIGN, t, ty, cx_retype(X, place, ty), nd_new(C, N_ZERO, t, ty, NULL, NULL)), cx_nulls(X, t, place, ty));
}

static Node *cx_zeroed(Cxx *X, Tok *t, Type *ty) { /* a value whose bytes are 0 */
    XC;
    ty = xt_plain(X, ty);
    if (cx_hasmptr(ty) && ty->cx != XT_MPTR) { Node *var, *o = cx_newobj(X, t, ty, &var); o->a = cx_retype(X, cx_zeroat(X, t, var, ty), C->base[VOID]); X->ntemp++; return o; }
    if (ISCLASS(ty) || ty->kind == ARRAY || ty->cx == XT_MFN) return nd_new(C, N_ZERO, t, ty, NULL, NULL);
    if (ty->cx == XT_MPTR) return cx_retype(X, nd_int(C, t, C->base[LONG], -1), ty);
    if (ty->kind == VEC || ty->kind == CPLX) return cx_retype(X, ty->kind == VEC ? nd_new(C, N_SPLAT, t, ty, nd_cast(C, t, nd_int(C, t, C->base[INT], 0), ty->base), NULL) : nd_cast(C, t, nd_int(C, t, C->base[INT], 0), ty), ty);
    if (xt_isfloat(ty)) return nd_flo(C, t, ty, 0);
    return nd_new(C, N_ICONST, t, ty, NULL, NULL);
}

/* ---- constructors ---- */

static Node *cx_newobj(Cxx *X, Tok *t, Type *ty, Node **var) { /* an N_OBJ, and the object in it */
    XC;
    Node *o = nd_new(C, N_OBJ, t, xt_plain(X, ty), NULL, NULL), *v;
    o->sym = sym_new(C, SY_VAR, NULL, o->ty);
    o->sym->addrtaken = 1;
    v = nd_new(C, N_VAR, t, o->ty, NULL, NULL);
    v->sym = o->sym;
    *var = v;
    return o;
}

static int fn_iscopy(const Decl *f) { /* 1: a copy constructor or assignment, 2: one that moves */
    const Param *p = f->param;
    if (!p || !ISREF(p->ty) || !ISCLASS(p->ty->base) || !f->in || f->in->kind != SC_CLASS || p->ty->base->rec != f->in->d->ty->rec || (p->next && !p->next->def) || f->from) return 0;
    return p->ty->cx == XT_LREF ? 1 : 2;
}

static int fn_trivial(const Decl *f) { /* does this special member do nothing that copying bytes does not do? */
    const Class *c = f->in->d->cls;
    if (!f->implicit && !f->isdefaulted) return 0;
    if (f->isctor) return fn_iscopy(f) ? c->trivcopy : !f->param && c->trivctor;
    if (f->isdtor) return c->trivdtor && !f->isvirtual;
    return fn_iscopy(f) && c->trivassign;
}

static Node *cx_copyof(Cxx *X, Tok *t, Node *n, Type *ty) { /* the bytes of an object as a new value */
    XC;
    Node *k;
    ty = xt_plain(X, ty);
    if (n->ty->rec != ty->rec) n = cx_tobase(X, t, n, ty);
    k = nd_new(C, N_COMMA, t, ty, nd_int(C, t, C->base[INT], 0), cx_retype(X, cx_lval(X, n), ty));
    return k;
}

static Node *cx_ctorcall(Cxx *X, Tok *t, Type *ty, Decl *f, Node **arg, int na, Conv *conv) { /* a new object by this constructor */
    Node *var, *o;
    int copy = fn_iscopy(f);
    if (copy && na == 1 && fn_trivial(f) && arg[0]->op != X_LIST) {
        if (conv && conv[0].rank == CV_USER) return cx_applyuser(X, t, arg[0], ty, &conv[0], 0);
        if (cx_cat(arg[0]) == CAT_NEW && arg[0]->ty->rec == ty->rec) return arg[0];
        return cx_copyof(X, t, cx_temp(X, t, arg[0]), ty);
    }
    if (copy && na == 1 && conv && conv[0].rank == CV_USER && arg[0]->op != X_LIST) { Node *r = cx_applyuser(X, t, arg[0], ty, &conv[0], 0); if (r->ty->rec == ty->rec && cx_cat(r) == CAT_NEW) return r; }
    if (!na && !f->param && fn_trivial(f)) return cx_zeroed(X, t, ty);
    o = cx_newobj(X, t, ty, &var);
    o->a = cx_callfn(X, t, f, var, arg, na, conv, 1);
    if (!na && !f->param && (f->implicit || f->isdefaulted) && !cx_class(ty)->userdef) { /* T(): what no constructor sets is 0 */
        Node *z = cx_zeroat(X, t, var, ty);
        o->a = cx_seq(X, t, nd_new(X->C, N_CAST, t, X->C->base[VOID], z, NULL), o->a);
    }
    X->ntemp++;
    return o;
}

static Node *cx_construct(Cxx *X, Tok *t, Type *ty, Node **arg, int na, int flags) {
    XC;
    Class *c;
    DSet *s;
    Decl *f;
    Conv *conv;
    ty = xt_plain(X, ty);
    cx_wantclass(X, t, ty);
    c = cx_class(ty);
    if (c->abstract && !X->uneval && !X->asbase) cc_error(C, t, "'%s' has functions that are only declared with '= 0'", xt_str(X, ty));
    X->asbase = 0;
    if (na == 1 && arg[0]->op != X_LIST && arg[0]->op != X_SET && ISCLASS(arg[0]->ty) && arg[0]->ty->rec == ty->rec && cx_cat(arg[0]) == CAT_NEW) return cx_retype(X, arg[0], ty);
    s = cx_ctors(X, t, c);
    conv = cc_alloc(C, (size_t)(na + 1) * sizeof *conv);
    f = cx_overload(X, t, s, NULL, arg, na, flags & ~CF_LIST, conv);
    return cx_ctorcall(X, t, ty, f, arg, na, conv);
}

/* ---- {..} ---- */

typedef struct { Node *next; } Items; /* the values that are still to be used */

static Decl *ag_next(Decl *d) { while (d && !(d->kind == D_FIELD && !d->to && (d->id || !d->fld || !d->fld->isbit))) d = d->next; return d; } /* the next member of an aggregate */

static int ag_isagg(Cxx *X, Type *ty) { if (ty->kind == ARRAY) return 1; if (!ISCLASS(ty)) return 0; cx_complete(X, NULL, ty); return cx_class(ty)->aggr; }

static int ag_direct(Cxx *X, Node *v, Type *ty) { /* is v the value of all of ty, and not of its first member? */
    if (v->op == X_LIST) return 1;
    if (ty->kind == ARRAY) return v->op == N_STR && ty_size(X->C, v->tok, xt_plain(X, ty->base)) == ty_size(X->C, v->tok, v->ty->base) && !ISCLASS(ty->base) && ty->base->kind != PTR;
    if (!ISCLASS(ty)) return 1;
    return v->op != X_SET && cx_conv(X, v, ty, 0).rank != 0;
}

static int cx_aggrfits(Cxx *X, Type *ty, Node *list) { /* can {..} be the value of this aggregate? */
    Class *c = cx_class(ty);
    Node *v = list->a;
    Decl *d;
    int i;
    for (i = 0; i < c->nbase && v; i++) { if (!cx_conv(X, v, c->base[i].cls->ty, 0).rank) return v->op != X_LIST; v = v->next; }
    for (d = ag_next(c->d->sc->first); d && v; d = ag_next(d->next)) {
        if (list->label) { Decl *q; for (q = d; q && q->id != v->tok->id; q = ag_next(q->next)) {} if (!q) return 0; d = q; }
        if (d->ty->kind != ARRAY && !cx_conv(X, v, d->ty, 0).rank) return ag_isagg(X, xt_noref(d->ty)) && v->op != X_LIST;
        if (d->ty->kind == ARRAY && !ag_direct(X, v, d->ty)) return 1;
        v = v->next;
        if (c->isunion) break;
    }
    return !v;
}

static Node *cx_memberinit(Cxx *X, Tok *t, Decl *f, Node *self); /* the value that a member has in its declaration */
static Node *ag_init(Cxx *X, Tok *t, Node *place, Type *ty, Items *it, int flags);

/* Statements, joined by ',', that give the object at place a value from v. */
static Node *cx_tempnode(Node *n);
static void cx_keeptemp(Cxx *X, Tok *t, Node *n, int some);

static Node *cx_initplace(Cxx *X, Tok *t, Node *place, Type *ty, Node *v, int flags) {
    XC;
    if (ISREF(ty)) { /* the member is the address */
        Node *a = cx_convflags(X, t, v, ty, "initialization", flags), *m = nd_new(C, N_DEREF, t, ty_ptr(C, ty->base), cx_retype(X, cx_addr(X, t, place), ty_ptr(C, ty_ptr(C, ty->base))), NULL);
        if (X->keeping) cx_keeptemp(X, t, a, 0);
        return nd_new(C, N_ASSIGN, t, m->ty, m, cx_retype(X, a, m->ty));
    }
    if (ty->kind == ARRAY) {
        if (v->op == X_LIST) { Items it; Node *r; if (v->i == 1 && v->a->op == N_STR && ag_direct(X, v->a, ty)) return cx_initplace(X, t, place, ty, v->a, flags); it.next = v->a; r = ag_init(X, t, place, ty, &it, flags); if (it.next) cc_error(C, t, "too many values for '%s'", xt_str(X, ty)); return r; }
        if (v->op == N_STR && ag_direct(X, v, ty)) {
            Type *a = ty_new(C, ARRAY, xt_plain(X, ty->base));
            Node *src = v, *z = NULL, *dst;
            a->len = v->ty->len < ty->len ? v->ty->len : ty->len;
            if (v->ty->len - 1 > ty->len || v->ty->len > ty->len) cc_error(C, t, "this string is too long for '%s'", xt_str(X, ty));
            if (ty->len > a->len) z = cx_zeroat(X, t, place, ty);
            dst = nd_new(C, N_DEREF, t, a, nd_cast(C, t, cx_addr(X, t, place), ty_ptr(C, a)), NULL);
            return cx_seq(X, t, z, nd_new(C, N_ASSIGN, t, a, dst, cx_retype(X, src, a)));
        }
        if (cx_cat(v) != CAT_LVAL && v->op == N_ZERO) return nd_new(C, N_ASSIGN, t, xt_plain(X, ty), cx_retype(X, place, xt_plain(X, ty)), v);
        cc_error(C, t, "an array needs a list of values");
    }
    if (ISCLASS(ty)) {
        Node *r = v->op == X_LIST ? cx_listinit(X, t, v, xt_plain(X, ty), flags) : cx_convflags(X, t, v, xt_plain(X, ty), "initialization", flags);
        return cx_objat(X, t, cx_addr(X, t, place), r);
    }
    { Node *p = cx_retype(X, place, xt_plain(X, ty)); return nd_new(C, N_ASSIGN, t, p->ty, p, v->op == X_LIST && ty->kind == VEC ? cx_listinit(X, t, v, xt_plain(X, ty), flags) : cx_convflags(X, t, v, xt_plain(X, ty), "initialization", flags)); }
}

static Node *cx_arrayelem(Cxx *X, Tok *t, Node *arr, int64_t i) {
    XC;
    Type *e = arr->ty->base;
    return nd_new(C, N_DEREF, t, e, cx_addbytes(X, t, cx_addr(X, t, arr), nd_int(C, t, C->base[LONG], i * ty_size(C, t, e)), ty_ptr(C, e)), NULL);
}

static Decl *cx_dtor(Cxx *X, Tok *t, Type *ty);
static int cx_throws(Cxx *X, Node *n);
static Node *cx_tempnode(Node *n) { /* the temporary object that this reference is bound to, or NULL */
    while (n->op == N_CAST || n->op == N_COMMA) n = n->op == N_COMMA ? n->b : n->a;
    if (n->op == N_ADDR && n->a->op == N_DEREF) { n = n->a->a; while (n->op == N_CAST) n = n->a; }
    if (n->op == N_PADD) n = n->a;
    while (n->op == N_CAST) n = n->a;
    if (n->op != N_ADDR && n->op != N_DECAY) return NULL;
    n = n->a;
    while (n->op == N_MEMBER) n = n->a;
    return n->op == N_OBJ || n->op == N_COMPLIT ? n : NULL;
}

static void cx_keeptemp(Cxx *X, Tok *t, Node *n, int some) { /* the temporary objects that the reference n is bound to go to X->keep; c ? T().a : T().b has two, of which one is made */
    XC;
    Node *k = cx_tempnode(n);
    if (k) {
        if (some) { k->sym->flag = sym_new(C, SY_VAR, t, C->base[INT]); k->sym->flag->init = NEW(C, Init); k->sym->flag->init->ty = C->base[INT]; k->sym->flag->init->n = nd_int(C, t, C->base[INT], 0); k->sym->flag->hasinit = 1; }
        GROW(X->keep, X->nkeep, X->ckeep); X->keep[X->nkeep++] = k;
        return;
    }
    while (n->op == N_CAST || n->op == N_COMMA) n = n->op == N_COMMA ? n->b : n->a;
    if (n->op == N_ADDR && n->a->op == N_DEREF) { n = n->a->a; while (n->op == N_CAST) n = n->a; }
    if (n->op == N_PADD) n = n->a;
    while (n->op == N_CAST) n = n->a;
    if (n->op != N_COND) return;
    { int i; for (i = 0; i < 2; i++) {
        Node *arm = i ? n->b : n->a, *var;
        int from = X->nkeep;
        cx_keeptemp(X, t, arm, 1);
        if (X->nkeep != from + 1) continue;
        var = nd_new(C, N_VAR, t, C->base[INT], NULL, NULL);
        var->sym = X->keep[from]->sym->flag;
        arm = nd_new(C, N_COMMA, t, arm->ty, nd_new(C, N_ASSIGN, t, C->base[INT], var, nd_int(C, t, C->base[INT], 1)), arm);
        if (i) n->b = arm; else n->a = arm;
    } }
}

/* What makes the parts of an array, joined; when one of them throws, those before it are destroyed. */
static Node *cx_parts(Cxx *X, Tok *t, Node **part, Node **at, int n) {
    XC;
    Node *r = NULL;
    while (n--) {
        if (r && cx_dtor(X, t, at[n]->ty) && cx_throws(X, r)) r = nd_new(C, N_GUARD, t, C->base[VOID], r->ty->kind == VOID ? r : nd_new(C, N_CAST, t, C->base[VOID], r, NULL), cx_destroy(X, t, at[n], 1));
        r = cx_seq(X, t, part[n], r);
    }
    return r;
}

static Node *cx_defaultinit(Cxx *X, Tok *t, Node *place, Type *ty, int zero); /* no value is given; zero: then it is 0 */

static Node *ag_init(Cxx *X, Tok *t, Node *place, Type *ty, Items *it, int flags) { /* an aggregate from the next values */
    XC;
    Node *r = NULL;
    int64_t i;
    if (ty->kind == ARRAY) {
        int64_t n = 0;
        { Type *e = ty; while (e->kind == ARRAY) e = e->base; if (ISCLASS(e)) cx_wantclass(X, t, e); }
        Node **part = cc_alloc(C, (size_t)(ty->len + 1) * sizeof *part), **el = cc_alloc(C, (size_t)(ty->len + 1) * sizeof *el);
        for (i = 0; i < ty->len && it->next; i++, n++) {
            Node *v = it->next, *e = cx_arrayelem(X, t, place, i), *k;
            if (ag_isagg(X, ty->base) && !ag_direct(X, v, ty->base)) k = ag_init(X, t, e, ty->base, it, flags);
            else { it->next = v->next; k = cx_initplace(X, v->tok ? v->tok : t, e, ty->base, v, 0); }
            part[n] = k; el[n] = cx_retype(X, e, xt_plain(X, e->ty));
        }
        r = cx_seq(X, t, r, cx_parts(X, t, part, el, (int)n));
        if (n < ty->len) {
            Type *e = ty->base;
            while (e->kind == ARRAY) e = e->base;
            if (!ISCLASS(e) || cx_class(e)->trivctor) { /* the rest is 0 */
                Type *rest = ty_new(C, ARRAY, xt_plain(X, ty->base));
                Node *p;
                rest->len = ty->len - n;
                p = nd_new(C, N_DEREF, t, rest, cx_addbytes(X, t, cx_addr(X, t, place), nd_int(C, t, C->base[LONG], n * ty_size(C, t, ty->base)), ty_ptr(C, rest)), NULL);
                r = cx_seq(X, t, r, cx_zeroat(X, t, p, rest));
            } else for (i = n; i < ty->len; i++) r = cx_seq(X, t, r, cx_defaultinit(X, t, cx_arrayelem(X, t, place, i), ty->base, 1));
        }
        return r;
    }
    {
        Class *c = cx_class(ty);
        Decl *d;
        int k;
        if (c->nsdmi || it->next == NULL || c->rec->size > 0) { if (!c->empty) r = cx_zeroat(X, t, place, ty); } /* also what lies between the members */
        for (k = 0; k < c->nbase; k++) {
            Node *b = cx_tobase(X, t, place, c->base[k].cls->ty), *v = it->next;
            if (!v) { r = cx_seq(X, t, r, cx_defaultinit(X, t, b, b->ty, 1)); continue; }
            if (ag_isagg(X, b->ty) && !ag_direct(X, v, b->ty)) r = cx_seq(X, t, r, ag_init(X, t, b, b->ty, it, flags));
            else { it->next = v->next; r = cx_seq(X, t, r, cx_initplace(X, t, b, b->ty, v, 0)); }
        }
        for (d = ag_next(c->d->sc->first); d; d = ag_next(d->next)) {
            Node *v = it->next, *m = cx_fieldnode(X, t, place, d);
            if (v && v->label && v->tok->id != d->id) { if (c->isunion) continue; v = NULL; }
            if (ISREF(d->ty)) m = cx_retype(X, nd_new(C, N_DEREF, t, ty_ptr(C, d->ty->base), cx_addbytes(X, t, cx_addr(X, t, place), nd_int(C, t, C->base[LONG], d->off), ty_ptr(C, ty_ptr(C, d->ty->base))), NULL), ty_ptr(C, d->ty->base));
            if (!v) {
                if (c->isunion && !d->init) { Decl *q; for (q = ag_next(d->next); q && !q->init; q = ag_next(q->next)) {} if (q) continue; }
                if (ISREF(d->ty) && !d->init) cc_error(C, t, "the reference '%s' has no value", d_str(X, d));
                if (d->init) r = cx_seq(X, t, r, cx_initplace(X, t, m, d->ty, cx_memberinit(X, t, d, place), d->init->k == '{' ? CF_EXPLICIT : 0));
                else if (!c->isunion && ISCLASS(xt_noref(d->ty))) r = cx_seq(X, t, r, cx_defaultinit(X, t, m, d->ty, 1));
                else if (!c->isunion && d->ty->cx == XT_MPTR) r = cx_seq(X, t, r, cx_initplace(X, t, m, d->ty, cx_zeroed(X, t, d->ty), 0));
                else if (!c->isunion && d->ty->kind == ARRAY) { Type *e = d->ty; while (e->kind == ARRAY) e = e->base; if (ISCLASS(e) && !cx_class(e)->trivctor) r = cx_seq(X, t, r, cx_defaultinit(X, t, m, d->ty, 1)); }
                if (c->isunion) break;
                continue;
            }
            if (!v->label && ag_isagg(X, d->ty) && !ag_direct(X, v, d->ty)) r = cx_seq(X, t, r, ag_init(X, t, m, d->ty, it, flags));
            else { it->next = v->next; r = cx_seq(X, t, r, cx_initplace(X, v->tok ? v->tok : t, m, d->ty, v, 0)); }
            if (c->isunion) break;
        }
        return r;
    }
}

static void cx_narrow(Cxx *X, Tok *t, Node *v, Type *ty) { /* {..} may not lose anything of a constant or change its kind */
    XC;
    Type *from;
    if (v->op == X_SET || v->op == X_LIST) return;
    while (v->op == N_COMMA && v->a->op == N_COMPLIT) v = v->b; /* see cx_memberinit */
    from = v->ty;
    if (ISENUM(from) && !xt_enum(from)->scoped) from = xt_promoted(X, from);
    if (!xt_isarith(from) || !xt_isarith(ty) || ty->kind == CPLX) return;
    if (ty_isflo(from) && ty_isint(ty)) goto bad;
    if (ty_isint(from) && ty_isint(ty) && !ty_is128(ty) && !ty_is128(from)) {
        Node *k;
        int fu = ty_isuns(from->kind), tu = ty_isuns(ty->kind);
        if (ty->kind == BOOL ? from->kind == BOOL : ty_bits(ty) > ty_bits(from) ? !tu || fu : ty_bits(ty) == ty_bits(from) && tu == fu) return;
        if (from->kind == BOOL) return;
        if (!cx_isconst(X, v)) goto bad;
        k = nd_int(C, t, C->base[from->kind], cx_constval(X, t, v, from));
        if (ty->kind == BOOL ? k->i == 0 || k->i == 1 : nd_int(C, t, C->base[ty->kind], k->i)->i == k->i && !(fu != tu && k->i < 0)) return;
        goto bad;
    }
    if (ty_isflo(from) && ty_isflo(ty) && ty->kind < from->kind && !nd_isconst(v)) goto bad;
    return;
bad:
    if (X->soft) cc_error(C, t, "narrowing");
    cc_error(C, t, "'%s' does not fit '%s' inside of '{}'", xt_str(X, v->ty), xt_str(X, ty));
}

/* T{..} */
static Node *cx_listinit(Cxx *X, Tok *t, Node *list, Type *ty, int flags) {
    XC;
    Type *elem = NULL;
    Node *n, *var, *r;
    if (ty->kind == ARRAY || ISCLASS(ty)) {
        Class *c = ISCLASS(ty) ? cx_class(ty) : NULL;
        if (c) cx_wantclass(X, t, ty);
        if (c && cx_initlist(X, ty, &elem)) { /* an array, and where it is and how long */
            Type *a = ty_new(C, ARRAY, xt_plain(X, elem)), *cp;
            Node *p, *len, *arr;
            Items it;
            a->len = list->i;
            n = cx_newobj(X, t, ty, &var);
            cp = ty_ptr(C, xt_qual(X, elem, Q_CONST));
            p = nd_new(C, N_DEREF, t, cp, nd_cast(C, t, nd_addr(C, t, var), ty_ptr(C, cp)), NULL);
            len = nd_new(C, N_DEREF, t, C->t_size, cx_addbytes(X, t, nd_addr(C, t, var), nd_int(C, t, C->base[LONG], 8), ty_ptr(C, C->t_size)), NULL);
            if (!list->i) { n->a = cx_seq(X, t, nd_new(C, N_ASSIGN, t, cp, p, nd_new(C, N_ICONST, t, cp, NULL, NULL)), nd_new(C, N_ASSIGN, t, C->t_size, len, nd_int(C, t, C->t_size, 0))); return n; }
            arr = cx_newobj(X, t, a, &r);
            it.next = list->a;
            { Node *q; for (q = list->a; q; q = q->next) cx_narrow(X, t, q, elem); }
            arr->a = ag_init(X, t, r, a, &it, 0);
            arr = cx_temp(X, t, arr);
            if (X->keeping == 2) { GROW(X->keep, X->nkeep, X->ckeep); X->keep[X->nkeep++] = arr; } /* the array lives as long as the list */
            n->a = cx_seq(X, t, nd_new(C, N_ASSIGN, t, cp, p, nd_cast(C, t, cx_addr(X, t, arr), cp)), nd_new(C, N_ASSIGN, t, C->t_size, len, nd_int(C, t, C->t_size, list->i)));
            return n;
        }
        if (!c || c->aggr) {
            Items it;
            if (c && list->i == 1 && list->a->op != X_LIST && list->a->op != X_SET && ISCLASS(list->a->ty) && (list->a->ty->rec == ty->rec || cx_isbase(X, ty, list->a->ty))) return cx_construct(X, t, ty, &list->a, 1, flags);
            if (!c && ty->len < 0) { Type *k = NEW(C, Type); *k = *ty; k->q = 0; k->len = list->i; ty = k; }
            n = cx_newobj(X, t, ty, &var);
            it.next = list->a;
            n->a = ag_init(X, t, var, ty, &it, flags);
            if (it.next) cc_error(C, it.next->tok ? it.next->tok : t, "too many values for '%s'", xt_str(X, ty));
            if (!n->a) return cx_zeroed(X, t, ty);
            return n;
        }
        {
            Node **arg = cc_alloc(C, (size_t)(list->i + 1) * sizeof *arg);
            Conv *conv = cc_alloc(C, (size_t)(list->i + 1) * sizeof *conv);
            int na = 0;
            Decl *f;
            for (n = list->a; n; n = n->next) arg[na++] = n;
            if (na == 1 && arg[0]->op != X_LIST && arg[0]->op != X_SET && ISCLASS(arg[0]->ty) && arg[0]->ty->rec == ty->rec && cx_cat(arg[0]) == CAT_NEW) {
                DSet *cs = cx_ctors(X, t, c); /* a constructor for a list goes first */
                int j;
                for (j = 0; j < cs->n && !(cs->v[j]->kind == D_FUNC && cs->v[j]->param && cx_initlist(X, xt_plain(X, xt_noref(cs->v[j]->param->ty)), NULL)); j++) {}
                if (j == cs->n) return arg[0];
            }
            f = cx_overload(X, t, cx_ctors(X, t, c), NULL, arg, na, flags | CF_LIST, conv);
            if (f->isexplicit && !(flags & CF_EXPLICIT)) cc_error(C, t, "'%s' is explicit", d_str(X, f));
            if (na && f->param && cx_initlist(X, xt_plain(X, xt_noref(f->param->ty)), &elem) && !(na == 1 && arg[0]->op != X_LIST && arg[0]->op != X_SET && ISCLASS(arg[0]->ty) && cx_initlist(X, xt_plain(X, arg[0]->ty), NULL))) { Node *one = NEW(C, Node); *one = *list; one->next = NULL; arg[0] = one; return cx_ctorcall(X, t, ty, f, arg, 1, NULL); }
            { Param *p; int i; for (i = 0, p = f->param; i < na && p; i++, p = p->next) cx_narrow(X, t, arg[i], xt_noref(p->ty)); }
            return cx_ctorcall(X, t, ty, f, arg, na, conv);
        }
    }
    if (!list->i) return cx_zeroed(X, t, ty);
    if (list->i == 2 && ty->kind == CPLX) return nd_cplx(C, t, ty->base, cx_convert(X, t, list->a, ty->base, "initialization"), cx_convert(X, t, list->a->next, ty->base, "initialization"));
    if (ty->kind == VEC && !(list->i == 1 && list->a->op != X_LIST && list->a->ty->kind == VEC)) {
        Node *v = nd_new(C, N_VECLIT, t, ty, NULL, NULL), **e = &v->a, *k = list->a;
        int j;
        if (list->i > ty->len) cc_error(C, t, "too many values for '%s'", xt_str(X, ty));
        for (j = 0; j < ty->len; j++, e = &(*e)->next, k = k ? k->next : NULL) { *e = NEW(C, Node); **e = *(k ? cx_convert(X, t, k, ty->base, "initialization") : nd_cast(C, t, nd_int(C, t, C->base[INT], 0), ty->base)); (*e)->next = NULL; }
        return v;
    }
    if (list->i > 1) cc_error(C, t, "too many values for '%s'", xt_str(X, ty));
    cx_narrow(X, t, list->a, ty);
    return cx_convflags(X, t, list->a, ty, "initialization", flags);
}

/* ---- without a value ---- */

static Node *cx_vecinit(Cxx *X, Tok *t, Node *place, Type *ty, Decl *ctor); /* all elements of an array by a constructor without arguments */

static Node *cx_defaultinit(Cxx *X, Tok *t, Node *place, Type *ty, int zero) {
    XC;
    Type *e = ty;
    if (ISREF(ty)) cc_error(C, t, "a reference needs a value");
    while (e->kind == ARRAY) e = e->base;
    if (ISCLASS(e)) {
        Class *c;
        Decl *f;
        cx_wantclass(X, t, e);
        c = cx_class(e);
        if (zero && c->aggr && ty->kind != ARRAY && !c->userctor) { Items it; it.next = NULL; return ag_init(X, t, place, ty, &it, 0); }
        f = cx_overload(X, t, cx_ctors(X, t, c), NULL, NULL, 0, CF_EXPLICIT, NULL);
        if (!fn_trivial(f)) {
            Node *z = NULL;
            if (zero && !c->userdef && !c->empty) z = cx_zeroat(X, t, place, ty);
            if (ty->kind == ARRAY) return cx_seq(X, t, z, cx_vecinit(X, t, place, ty, f));
            return cx_seq(X, t, z, cx_callfn(X, t, f, cx_retype(X, place, xt_plain(X, ty)), NULL, 0, NULL, 1));
        }
        if (c->empty && ty->kind != ARRAY) return NULL;
    }
    if (!zero) return NULL;
    if (ty->kind == ARRAY || ISCLASS(ty)) return cx_zeroat(X, t, place, ty);
    return cx_initplace(X, t, place, ty, cx_zeroed(X, t, ty), 0);
}

/* ---- the end of an object ---- */

static Decl *cx_dtor(Cxx *X, Tok *t, Type *ty) { /* the destructor, if it does something */
    Class *c;
    while (ty->kind == ARRAY) ty = ty->base;
    if (!ISCLASS(ty) || ISREF(ty)) return NULL;
    cx_wantclass(X, t, ty);
    c = cx_class(ty);
    if (c->trivdtor) return NULL;
    if (!c->dtor) cc_error(X->C, t, "'%s' has no destructor", xt_str(X, ty));
    if (c->dtor->isdeleted) cc_error(X->C, t, "the destructor of '%s' is deleted", xt_str(X, ty));
    return c->dtor;
}

static Node *cx_vecdtor(Cxx *X, Tok *t, Node *place, Type *ty, Decl *dtor);

static Node *cx_destroy(Cxx *X, Tok *t, Node *obj, int direct) { /* obj.~T() */
    XC;
    Decl *f;
    while (obj->ty->kind == ARRAY) { f = cx_dtor(X, t, obj->ty); return f ? cx_vecdtor(X, t, obj, obj->ty, f) : nd_new(C, N_CAST, t, C->base[VOID], nd_int(C, t, C->base[INT], 0), NULL); }
    f = cx_dtor(X, t, obj->ty);
    if (!f) return nd_new(C, N_CAST, t, C->base[VOID], cx_addr(X, t, obj), NULL);
    return cx_callfn(X, t, f, cx_retype(X, obj, xt_plain(X, obj->ty)), NULL, 0, NULL, direct);
}
