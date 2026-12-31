/* Kinds of values, base classes, implicit conversions, and which of several functions is called. */

enum { CF_NOUSER = 1 /* no conversion by a class */, CF_EXPLICIT = 2 /* T x(..): also explicit constructors */, CF_LIST = 4 /* T x{..} */, CF_EXPCONV = 16 /* also explicit conversion functions */, CF_OPER = 8 /* an operator: the first argument is the object, if it is a member */ };

static int fn_overrides(const Decl *f, const Decl *g);
static void lam_pointer(Cxx *X, Decl *d, Type *to);
static Decl *cx_inherit(Cxx *X, Decl *cls, Decl *f); /* the constructor f of a base class as one of cls */
static Decl *cx_deduce(Cxx *X, Tok *t, Decl *tmpl, DSet *s, Node **arg, int na, Type *ret); /* the function that a template makes for these arguments, or NULL */
static int cx_moretmpl(Cxx *X, Decl *a, Decl *b, int na); /* 1 if a is the more special template, -1 if b is */
static Decl *cx_initlist(Cxx *X, Type *ty, Type **elem); /* is ty std::initializer_list<elem>? */
static DSet *cx_ctors(Cxx *X, Tok *t, Class *c);
static DSet *cx_convs(Cxx *X, Tok *t, Class *c); /* the functions that convert it, also those of its bases */
static int cx_aggrfits(Cxx *X, Type *ty, Node *list);
static Node *cx_temp(Cxx *X, Tok *t, Node *n);           /* the place of a value that has none */
static int fn_nothrow(Cxx *X, Decl *d);
static int64_t vt_vcalloff(Class *c, Decl *vb);         /* where the virtual table says how far the virtual base is */
static Decl *cx_overload(Cxx *X, Tok *t, DSet *s, Node *obj, Node **arg, int na, int flags, Conv *conv);

/* ---- kinds of values ---- */

enum { CAT_NEW, CAT_LVAL, CAT_XVAL, CAT_PASS /* Node.cat only: a parameter that is passed on as it is */ };
static int cx_cat(const Node *n) {
    if (n->cat) return n->cat == CAT_PASS ? CAT_NEW : n->cat;
    if (n->op == X_SET || (n->op == N_FUNC && n->ty->kind == FUNC)) return CAT_LVAL;
    if (n->op == N_FUNC) return CAT_NEW; /* its address */
    if (n->op == N_MEMBER) return cx_cat(n->a) == CAT_LVAL ? CAT_LVAL : CAT_XVAL;
    return n->op != N_OBJ && nd_islval(n) ? CAT_LVAL : CAT_NEW;
}

static Type *cx_exprtype(Cxx *X, Node *n) { /* decltype((n)) */
    int c = cx_cat(n);
    return c == CAT_NEW ? n->ty : xt_ref(X, n->ty, c == CAT_XVAL);
}

static Node *cx_retype(Cxx *X, Node *n, Type *ty);
static Node *cx_prval(Cxx *X, Node *n, Type *ty) { return ISCLASS(ty) && ty->q & (Q_CONST | Q_VOLATILE) && ISCLASS(n->ty) && !n->ty->q && n->ty->rec == ty->rec ? cx_retype(X, n, xt_qual(X, n->ty, ty->q & (Q_CONST | Q_VOLATILE))) : n; } /* a new object keeps the const of its type */
static Node *cx_retype(Cxx *X, Node *n, Type *ty) { /* the same value with another type of the same kind */
    Node *k;
    if (n->ty == ty) return n;
    k = NEW(X->C, Node);
    *k = *n;
    k->ty = ty;
    k->dty = NULL;
    return k;
}

/* What an expression whose type is a reference stands for. */
static Node *cx_fromref(Cxx *X, Tok *t, Node *n, Type *ty) {
    XC;
    Node *d;
    if (!ISREF(ty)) return n;
    n = cx_retype(X, n, ty_ptr(C, ty->base));
    d = nd_new(C, N_DEREF, t, ty->base, n, NULL);
    d->cat = ty->cx == XT_LREF || ty->base->kind == FUNC ? CAT_LVAL : CAT_XVAL;
    d->dty = ty;
    return d;
}

/* Assignments and ++x are lvalues in C++; this makes them so when it matters. */
static Node *cx_lval(Cxx *X, Node *n) {
    XC;
    Node *p, *again;
    if (n->cat != CAT_LVAL || (n->op != N_ASSIGN && n->op != N_ASGOP && n->op != N_INCDEC)) return n;
    p = ph_once(C, nd_addr(C, n->tok, n->a), &again);
    {
        Node *k = NEW(C, Node), *d;
        *k = *n;
        k->cat = 0;
        k->a = nd_new(C, N_DEREF, n->tok, n->a->ty, p, NULL);
        d = nd_new(C, N_DEREF, n->tok, n->a->ty, nd_new(C, N_COMMA, n->tok, again->ty, k, again), NULL);
        return d;
    }
}

static Node *cx_rval(Cxx *X, Node *n) { /* arrays and functions become pointers */
    XC;
    if (n->op == X_SET || n->op == X_LIST) return n;
    if (ISCLASS(n->ty)) return n;
    if (n->ty->kind == ARRAY && cx_cat(n) == CAT_NEW) n = cx_temp(X, n->tok, n);
    if (n->ty->kind == ARRAY || n->ty->kind == FUNC) { n = nd_rval(C, cx_lval(X, n)); if (n->dty) { Node *k = NEW(C, Node); *k = *n; k->dty = NULL; n = k; } return n; }
    if (n->op == N_DEREF && n->a->op == N_COND && n->a->a->op == N_ADDR && n->a->b->op == N_ADDR && xt_isscalar(n->ty)) { /* c ? A::n : m, where A::n has a value but perhaps no place */
        Node *a = nd_rval(C, n->a->a->a), *b = nd_rval(C, n->a->b->a);
        if (nd_isconst(a) || nd_isconst(b)) { Node *k = nd_new(C, N_COND, n->tok, a->ty, a, b); k->c = n->a->c; return k; }
    }
    n = nd_rval(C, n);
    if (n->cat) { Node *k = NEW(C, Node); *k = *n; k->cat = 0; k->dty = NULL; return k; }
    return n;
}

static int cx_isnull(const Node *n) { return n->ty->cx == XT_NULL || (n->op == N_ICONST && n->i == 0 && xt_isint(n->ty) && n->ty->kind != BOOL); }

/* ---- base classes ---- */

typedef struct Path { int found, dist, ambiguous, access; int64_t off; Decl *vb; } Path; /* off: from the virtual base vb, or from the beginning */

static void path_walk(Cxx *X, Class *c, const Class *to, Path at, Path *r) {
    int i;
    if (c == to) {
        if (!r->found) { *r = at; r->found = 1; }
        else if (r->vb != at.vb || r->off != at.off) r->ambiguous = 1;
        else { if (at.dist < r->dist) r->dist = at.dist; if (at.access < r->access) r->access = at.access; }
        return;
    }
    for (i = 0; i < c->nbase; i++) {
        Path p = at;
        p.dist++;
        if (c->base[i].access > p.access) p.access = c->base[i].access;
        if (c->base[i].isvirt) { p.vb = c->base[i].cls; p.off = 0; } else p.off += c->base[i].off;
        path_walk(X, c->base[i].cls->cls, to, p, r);
    }
}
static Path cx_path(Cxx *X, Type *from, Type *to) { /* both are classes */
    Path at = {0}, r = {0};
    if (from->rec == to->rec) { r.found = 1; return r; }
    cx_complete(X, NULL, from);
    if (!cx_class(from) || !cx_class(from)->nbase) return r;
    path_walk(X, cx_class(from), cx_class(to), at, &r);
    return r;
}
static int cx_isbase(Cxx *X, Type *base, Type *d) { return ISCLASS(base) && ISCLASS(d) && base->rec != d->rec && cx_path(X, d, base).found; }

static Node *cx_addbytes(Cxx *X, Tok *t, Node *p, Node *off, Type *ty) { /* (ty)((char *)p + off) */
    XC;
    Node *n;
    if (off->op == N_ICONST && !off->i) return nd_cast(C, t, p, ty);
    n = nd_new(C, N_PADD, t, ty_ptr(C, C->base[CHAR]), nd_cast(C, t, p, ty_ptr(C, C->base[CHAR])), nd_cast(C, t, off, C->base[LONG]));
    n->i = 1;
    return nd_cast(C, t, n, ty);
}

/* The pointer p to a class as one to its base class to. maybe: it can be a null pointer, which stays one. */
static Node *cx_topbase(Cxx *X, Tok *t, Node *p, Type *to, int maybe) {
    XC;
    Type *from = p->ty->base, *res = ty_ptr(C, xt_qual(X, xt_plain(X, to), from->q | to->q));
    Path w = cx_path(X, from, to);
    Node *again, *q, *off;
    if (!w.found) cc_error(C, t, "'%s' is not a base class of '%s'", xt_str(X, to), xt_str(X, from));
    if (w.ambiguous) cc_error(C, t, "'%s' is a base class of '%s' in several ways", xt_str(X, to), xt_str(X, from));
    if (!w.vb && !w.off) return nd_cast(C, t, p, res);
    if (!w.vb && !maybe) return cx_addbytes(X, t, p, nd_int(C, t, C->base[LONG], w.off), res);
    p = ph_once(C, p, &again);
    if (!w.vb) q = cx_addbytes(X, t, again, nd_int(C, t, C->base[LONG], w.off), res);
    else { /* where the virtual base is, is in the virtual table */
        Class *c = cx_class(from);
        Type *lp = ty_ptr(C, C->base[LONG]);
        int i;
        for (i = 0; i < c->nvb && c->vb[i].cls != w.vb; i++) {}
        if (i == c->nvb) cc_error(C, t, "'%s' is not complete", xt_str(X, from));
        off = nd_deref(C, t, nd_cast(C, t, again, ty_ptr(C, lp)));
        off = nd_deref(C, t, cx_addbytes(X, t, nd_rval(C, off), nd_int(C, t, C->base[LONG], vt_vcalloff(c, w.vb)), lp));
        off = nd_bin(C, t, O_ADD, off, nd_int(C, t, C->base[LONG], w.off));
        q = cx_addbytes(X, t, again, off, res);
    }
    if (maybe) q = nd_ternary(C, t, nd_bin(C, t, O_NE, p, nd_int(C, t, C->base[ULONG], 0)), q, nd_new(C, N_ICONST, t, res, NULL, NULL));
    else q = nd_new(C, N_COMMA, t, res, p, q);
    return cx_retype(X, q, res);
}

static Node *cx_addr(Cxx *X, Tok *t, Node *n) { /* also of a value that is about to go */
    n = cx_lval(X, n);
    if (n->op == N_VAR && n->x && ((Decl *)n->x)->kind == D_VAR && ((Decl *)n->x)->thisfn != X->fn && X->fn && !X->uneval && n->sym && !n->sym->isglobal && ((Decl *)n->x)->val && ((Decl *)n->x)->thisfn && xt_isscalar(n->ty)) n = cx_temp(X, t, ((Decl *)n->x)->val); /* a constant of the function around a lambda, which was not captured */
    if (n->op == N_DEREF) return cx_rval(X, n->a);
    return nd_addr(X->C, t, n);
}

static Node *cx_tobase(Cxx *X, Tok *t, Node *n, Type *to) { /* the part of an object that is its base class */
    XC;
    Node *d;
    int cat = cx_cat(n);
    if (n->ty->rec == to->rec) return n;
    d = nd_new(C, N_DEREF, t, NULL, cx_topbase(X, t, cx_addr(X, t, n), to, 0), NULL);
    d->ty = d->a->ty->base;
    d->cat = cat == CAT_LVAL ? CAT_LVAL : CAT_XVAL;
    return d;
}

/* ---- implicit conversions ---- */

/* Can a pointer to from become one to to only by more const and volatile? 2: they are the same. */
static int cv_only(Cxx *X, const Type *from, const Type *to) {
    int allconst = 1, diff = 0, first = 1;
    for (;; first = 0) {
        if (from->q & ~to->q && from->kind != FUNC) return 0;
        if (from->q != to->q && from->kind != FUNC) { if (!first && !allconst) return 0; diff = 1; }
        if (!(to->q & Q_CONST)) allconst = 0;
        if (from->kind == PTR && to->kind == PTR && !from->cx && !to->cx) { from = from->base; to = to->base; continue; }
        if (from->cx == XT_MPTR && to->cx == XT_MPTR && xt_same(from->cls, to->cls)) { from = from->base; to = to->base; continue; }
        break;
    }
    {
        Type a = *from, b = *to;
        if (a.kind == ARRAY && b.kind == ARRAY) return (a.len == b.len || b.len < 0) && xt_same(xt_plain(X, a.base), xt_plain(X, b.base)) ? diff ? 1 : 2 : 0;
        if (a.kind != FUNC) a.q = b.q = 0;
        return xt_same(&a, &b) ? diff ? 1 : 2 : 0;
    }
}

static int fn_drops(const Type *from, const Type *to) { /* the same function type, but to says nothing of noexcept */
    Type a, b;
    if (from->kind != FUNC || to->kind != FUNC || !from->nothrow || to->nothrow) return 0;
    a = *from; b = *to;
    a.nothrow = 0;
    return xt_same(&a, &b);
}

static Type *xt_promoted(Cxx *X, Type *t) { /* what a small integer, enumeration or float becomes */
    XC;
    Decl *e = xt_enum(t);
    if (e) { if (e->scoped) return t; return e->to ? xt_promoted(X, e->to->ty) : C->base[t->kind < INT || e->off == 1 ? INT : e->off == 2 ? LONG : t->kind]; }
    if (t->cx == XT_WCHAR) return C->base[INT];
    if (t->cx == XT_C32) return C->base[UINT];
    if (xt_isint(t) && t->kind < INT) return C->base[INT];
    return t;
}

/* The standard conversions, between types that are no references; 0 if there is none. */
static int cx_stdconv(Cxx *X, Conv *c, const Node *n, Type *from, Type *to) {
    Decl *e = xt_enum(from);
    int q;
    from = xt_plain(X, from->kind == ARRAY || from->kind == FUNC ? xt_decay(X, from) : from);
    to = xt_plain(X, to);
    c->to = to;
    if (xt_same(from, to)) { c->rank = CV_ID; return 1; }
    if (ISCLASS(from) || ISCLASS(to) || from->kind == VOID || to->kind == VOID) return 0;
    if (ISENUM(to) || (e && e->scoped)) return 0;
    c->rank = CV_STD;
    if (to->kind == BOOL && !to->cx) {
        if (from->cx == XT_NULL) return 0; /* only bool b(nullptr) */
        c->null2bool = xt_isptr(from) || from->cx == XT_MPTR || from->cx == XT_MFN;
        return c->null2bool || xt_isarith(from) || e != NULL;
    }
    if (xt_isarith(to)) {
        if (!xt_isarith(from) && !e) return 0;
        if (xt_same(xt_promoted(X, from), to) || (from->kind == FLOAT && to->kind == DOUBLE)) c->rank = CV_PROMOTE;
        return 1;
    }
    if (to->kind == VEC || from->kind == VEC) return to->kind == VEC && from->kind == VEC && to->len == from->len && ty_bits(to->base) == ty_bits(from->base) && ty_isint(to->base) && ty_isint(from->base);
    if (n && n->op == N_STR && !X->soft && xt_isptr(to) && !to->base->q && xt_isptr(from) && xt_same(xt_plain(X, from->base), to->base)) { c->null2bool = 1; return 1; } /* char *p = ".." was allowed once */
    if (n && cx_isnull(n) && (to->kind == PTR || to->cx == XT_MPTR || to->cx == XT_MFN)) return 1;
    if (xt_isptr(to) && xt_isptr(from)) {
        Type *a = from->base, *b = to->base;
        if ((q = cv_only(X, a, b)) != 0) { c->rank = CV_ID; c->qual = q == 1; return 1; }
        if (a->q & ~b->q && a->kind != FUNC) return 0;
        if (fn_drops(a, b)) { c->rank = CV_ID; c->funcnoex = 1; return 1; }
        if (b->kind == VOID) { c->dist = 1000; return a->kind != FUNC; }
        if (ISCLASS(a) && ISCLASS(b)) { Path p = cx_path(X, a, b); c->dist = p.dist; c->ambiguous = (uint8_t)p.ambiguous; return p.found; }
        return 0;
    }
    if (to->cx == from->cx && (to->cx == XT_MPTR || to->cx == XT_MFN)) { /* a member of a base class is one of the derived class */
        if (!(to->cx == XT_MFN ? xt_same(from->base, to->base) || fn_drops(from->base, to->base) : cv_only(X, from->base, to->base))) return 0;
        if (from->cls->rec == to->cls->rec) { c->rank = CV_ID; c->qual = to->cx == XT_MPTR && !xt_same(from->base, to->base); c->funcnoex = to->cx == XT_MFN; return 1; }
        { Path p = cx_path(X, to->cls, from->cls); c->dist = p.dist; return p.found && !p.vb && !p.ambiguous; }
    }
    return 0;
}

static int cx_better(Cxx *X, const Conv *a, const Conv *b);
static Conv cx_conv(Cxx *X, Node *n, Type *to, int flags);

static int cx_hasauto(const Type *t);
static void cx_use(Cxx *X, Tok *t, Decl *f);

static Decl *cx_pick(Cxx *X, DSet *s, Type *to) { /* the function of a set that has this type */
    Decl *r = NULL;
    int i;
    for (i = 0; i < s->n; i++) {
        Decl *d = s->v[i];
        if (d->kind == D_TMPL) { if (r && r->kind == D_FUNC && !r->from) continue; d = cx_deduce(X, NULL, d, s, NULL, 0, to); if (!d) continue; }
        else if (d->kind != D_FUNC || s->targs) continue;
        if (cx_hasauto(d->ty->base) && !cx_hasauto(to->base) && d->from) cx_use(X, d->tok, d);
        if (!xt_same(d->ty, to) && !fn_drops(d->ty, to)) continue;
        if (r && r != d && !d->from == !r->from) return NULL;
        if (!r || !d->from) r = d;
    }
    return r;
}

/* A conversion by a constructor of the class to, or by a function of the class of n. */
static int cx_userconv(Cxx *X, Conv *r, Node *n, Type *to, int flags) {
    int i, tie = 0, wantref = ISREF(to);
    Type *cls = xt_noref(to);
    Conv best = {0}, first = {0};
    if (ISCLASS(cls) && n->op != X_LIST) {
        DSet *s;
        cx_complete(X, NULL, cls);
        if (!cx_class(cls)->complete) return 0;
        for (s = cx_ctors(X, NULL, cx_class(cls)), i = 0; i < s->n; i++) {
            Decl *d = s->v[i];
            Conv c;
            if (d->isexplicit && !(flags & CF_EXPLICIT)) continue;
            if (d->kind == D_TMPL) d = cx_deduce(X, NULL, d, s, &n, 1, NULL);
            if (!d || (d->isexplicit && !(flags & CF_EXPLICIT))) continue;
            if (d->param ? d->param->next && !d->param->next->def : !d->ty->variadic) continue;
            if (d->param) c = cx_conv(X, n, d->param->ty, CF_NOUSER); else { memset(&c, 0, sizeof c); c.rank = CV_ELL; }
            if (!c.rank) continue;
            if (best.rank) { int k = cx_better(X, &c, &first); if (k < 0) continue; if (!k) { if (!best.fn->from == !d->from) { tie = 1; continue; } if (d->from) continue; } }
            tie = 0;
            first = c;
            memset(&best, 0, sizeof best);
            best.rank = CV_USER; best.second = CV_ID; best.fn = d; best.to = cls;
        }
    }
    if (ISCLASS(n->ty) && n->op != X_LIST && n->op != X_SET) {
        DSet *s;
        int byctor = best.rank != 0;
        if (cx_class(n->ty)->isclosure && xt_isptr(cls) && cls->base->kind == FUNC && !cls->cx) lam_pointer(X, cx_class(n->ty)->d, cls);
        for (s = cx_convs(X, NULL, cx_class(n->ty)), i = 0; i < s->n; i++) {
            Decl *d = s->v[i];
            Conv c = {0};
            Type *res;
            int k;
            if (d->isexplicit && !(flags & (CF_EXPLICIT | CF_EXPCONV))) continue;
            if (d->kind == D_TMPL) d = cx_deduce(X, NULL, d, s, NULL, 0, to);
            if (!d || n->ty->q & ~d->ty->q || (d->ty->len == 1 && cx_cat(n) != CAT_LVAL && !(d->ty->q & Q_CONST)) || (d->ty->len == 2 && cx_cat(n) == CAT_LVAL)) continue;
            res = d->ty->base;
            if (wantref) { /* does the result fit the reference? */
                int lv = res->cx == XT_LREF, cv;
                Type *a = xt_noref(res);
                cv = cv_only(X, a, cls);
                if (!cv && ISCLASS(a) && cx_isbase(X, cls, a) && !(a->q & ~cls->q)) cv = 1;
                if (cv && (to->cx == XT_LREF ? lv || cls->q == Q_CONST : !lv)) { c.rank = CV_ID; c.ref = 1; c.rref = to->cx == XT_RREF; c.to = cls; }
                else if ((to->cx == XT_LREF && cls->q != Q_CONST) || !cx_stdconv(X, &c, NULL, a, cls)) continue;
            } else if (!cx_stdconv(X, &c, NULL, xt_noref(res), cls)) {
                if (!ISCLASS(cls) || !ISCLASS(xt_noref(res)) || !cx_isbase(X, cls, xt_noref(res))) continue;
                c.rank = CV_STD;
            }
            if (byctor) { if (cx_class(cls) && n->ty->rec != cls->rec) { tie = 1; continue; } }
            if (best.rank && !byctor) { /* the one that fits the object better, then the better second step */
                Conv o = first;
                k = d->ty->q == best.fn->ty->q ? 0 : !(d->ty->q & ~best.fn->ty->q) ? 1 : -1;
                if (!k) k = cx_better(X, &c, &o);
                if (!k && !d->from != !best.fn->from) k = d->from ? -1 : 1;
                if (k < 0) continue;
                if (!k) { tie = 1; continue; }
            }
            tie = byctor = 0;
            first = c;
            best = c;
            best.second = c.rank; best.rank = CV_USER; best.fn = d; best.to = cls;
        }
    }
    if (!best.rank) return 0;
    *r = best;
    r->ambiguous = (uint8_t)tie;
    return 1;
}

static Conv cx_listconv(Cxx *X, Node *n, Type *to, int flags) { /* {a, b, ..} */
    Conv r = {0}, c;
    Type *ty = xt_noref(to), *elem = NULL;
    Node *a;
    if (to->cx == XT_LREF && ty->q != Q_CONST) return r;
    r.to = ty;
    if (cx_initlist(X, xt_plain(X, ty), &elem) || (ty->kind == ARRAY && (elem = ty->base) != NULL && (ty->len < 0 || ty->len >= n->i))) {
        r.rank = CV_ID;
        for (a = n->a; a; a = a->next) { c = cx_conv(X, a, elem, flags & ~CF_EXPLICIT); if (!c.rank) { r.rank = 0; return r; } if (c.rank > r.rank) { r.rank = c.rank; r.fn = c.fn; r.second = c.second; } r.ambiguous |= c.ambiguous; }
        r.list = ty->kind != ARRAY;
        r.ref = ISREF(to); r.rref = to->cx == XT_RREF;
        return r;
    }
    if (ISCLASS(ty)) {
        cx_complete(X, NULL, ty);
        if (cx_class(ty)->aggr) { if (n->i == 1 && n->a->op != X_LIST && ISCLASS(n->a->ty) && (n->a->ty->rec == ty->rec || cx_isbase(X, ty, n->a->ty))) return cx_conv(X, n->a, to, flags); if (cx_aggrfits(X, ty, n)) { r.rank = CV_USER; r.second = CV_ID; r.ref = ISREF(to); r.rref = to->cx == XT_RREF; } return r; }
        if (flags & CF_NOUSER && n->i != 0) { if (n->i == 1 && n->a->op != X_LIST && ISCLASS(n->a->ty) && n->a->ty->rec == ty->rec) return cx_conv(X, n->a, to, flags); return r; }
        {
            Node *arg[64];
            DSet *s = cx_ctors(X, NULL, cx_class(ty));
            int na = 0;
            Decl *d;
            for (a = n->a; a && na < 64; a = a->next) arg[na++] = a;
            d = cx_overload(X, NULL, s, NULL, arg, na, flags | CF_LIST, NULL);
            if (!d || (d->isexplicit && !(flags & CF_EXPLICIT))) return r;
            if (na == 1 && arg[0]->op != X_LIST && ISCLASS(arg[0]->ty) && (arg[0]->ty->rec == ty->rec || cx_isbase(X, ty, arg[0]->ty))) { r.rank = arg[0]->ty->rec == ty->rec ? CV_ID : CV_STD; return r; }
            r.rank = CV_USER; r.second = CV_ID; r.fn = d;
            r.ref = ISREF(to); r.rref = to->cx == XT_RREF;
            return r;
        }
    }
    if (n->i == 1 && n->a->op != X_LIST) { c = cx_conv(X, n->a, to, flags); return c; }
    if (n->i == 2 && ty->kind == CPLX && n->a->op != X_LIST && n->a->next->op != X_LIST) { r.rank = CV_STD; r.ref = ISREF(to); r.rref = to->cx == XT_RREF; return r; }
    if (!n->i && xt_isscalar(ty)) { r.rank = CV_ID; r.ref = ISREF(to); r.rref = to->cx == XT_RREF; }
    return r;
}

/* How the value n becomes the type to, which may be a reference; rank 0: it does not. */
static Conv cx_conv(Cxx *X, Node *n, Type *to, int flags) {
    Conv r = {0};
    Type *from = n->ty;
    int cat;
    if (n->op == X_LIST) return cx_listconv(X, n, to, flags);
    if (n->op == X_SET) { /* a function by its name: the wanted type decides which */
        Type *f = xt_noref(to);
        DSet *s = n->x;
        if (f->cx == XT_MFN || xt_isptr(f)) f = f->base;
        if (f->kind == FUNC) { Decl *d = cx_pick(X, s, f); if (d) { r.rank = CV_ID; r.fn = NULL; r.to = to; r.funcnoex = d->ty->nothrow != f->nothrow; r.ref = ISREF(to); r.tolval = 1; } return r; }
        if (s->n == 1 && s->v[0]->kind == D_FUNC) from = s->v[0]->ty; else return r;
    }
    cat = cx_cat(n);
    if (ISREF(to)) {
        Type *ty = to->base;
        int cv, bits = n->op == N_MEMBER && n->bits, isderived = 0;
        r.to = ty;
        cv = cv_only(X, from, ty);
        if (!cv && fn_drops(from, ty)) cv = 1;
        if (!cv && ISCLASS(from) && ISCLASS(ty) && !(from->q & ~ty->q)) { Path p = cx_path(X, from, ty); if (p.found) { cv = 1; isderived = 1; r.dist = p.dist; r.ambiguous = (uint8_t)p.ambiguous; } }
        if (cv) { /* bound directly */
            int fun = from->kind == FUNC;
            r.ref = 1;
            r.rref = to->cx == XT_RREF;
            r.tolval = cat == CAT_LVAL;
            if (to->cx == XT_LREF ? (cat == CAT_LVAL && !(bits && !(ty->q & Q_CONST))) || (ty->q & (Q_CONST | Q_VOLATILE)) == Q_CONST : cat != CAT_LVAL || fun) { r.rank = isderived ? CV_STD : CV_ID; return r; }
            return r;
        }
        if ((ISCLASS(from) || ISCLASS(ty)) && !(flags & CF_NOUSER) && cx_userconv(X, &r, n, to, flags)) {
            if (to->cx == XT_LREF && (ty->q & (Q_CONST | Q_VOLATILE)) != Q_CONST && !(r.fn->isconv && r.fn->ty->base->cx == XT_LREF)) memset(&r, 0, sizeof r);
            else { r.ref = 1; r.rref = to->cx == XT_RREF; }
            return r;
        }
        memset(&r, 0, sizeof r);
        r.to = ty;
        if (to->cx == XT_LREF && (ty->q & (Q_CONST | Q_VOLATILE)) != Q_CONST) return r;
        if (ISCLASS(from) || ISCLASS(ty)) return r;
        { /* a temporary of the other type; not one of the same type that only lacks const */
            Type *a = xt_plain(X, from), *b = xt_plain(X, ty);
            if (from->kind != ARRAY && from->kind != FUNC && xt_same(a, b)) return r;
        }
        if (!cx_stdconv(X, &r, n, from, ty)) { r.rank = 0; return r; }
        r.ref = 1;
        r.rref = to->cx == XT_RREF;
        return r;
    }
    if (ISCLASS(to)) {
        r.to = to;
        if (ISCLASS(from) && from->rec == to->rec) { r.rank = CV_ID; return r; }
        if (ISCLASS(from)) { Path p = cx_path(X, from, to); if (p.found) { r.rank = CV_STD; r.dist = p.dist; r.ambiguous = (uint8_t)p.ambiguous; return r; } }
        if (!(flags & CF_NOUSER)) cx_userconv(X, &r, n, to, flags);
        return r;
    }
    if (ISCLASS(from)) { if (!(flags & CF_NOUSER)) cx_userconv(X, &r, n, to, flags); return r; }
    if (to->kind == BOOL && !to->cx && from->cx == XT_NULL && flags & CF_EXPLICIT) { r.rank = CV_STD; r.to = to; return r; }
    if (!cx_stdconv(X, &r, n, from, to)) r.rank = 0;
    return r;
}

/* 1 if a is the better conversion of the same value, -1 if b is, 0 if neither. */
static int cx_better(Cxx *X, const Conv *a, const Conv *b) {
    int ra = a->rank, rb = b->rank;
    if (a->list != b->list && ra <= CV_USER && rb <= CV_USER) return a->list ? 1 : -1;
    if ((ra <= CV_STD ? 0 : ra) != (rb <= CV_STD ? 0 : rb)) return ra < rb ? 1 : -1;
    if (ra == CV_ELL) return 0;
    if (ra == CV_USER) { if (a->fn != b->fn || (!a->fn && !(a->to && b->to && ISCLASS(xt_noref(a->to)) && ISCLASS(xt_noref(b->to)) && xt_noref(a->to)->rec == xt_noref(b->to)->rec))) return 0; ra = a->second; rb = b->second; }
    if (ra != rb) return ra < rb ? 1 : -1;
    if (a->null2bool != b->null2bool) return a->null2bool ? -1 : 1;
    if (a->dist != b->dist && a->dist && b->dist) return a->dist < b->dist ? 1 : -1;
    if (a->ref && b->ref && a->rref != b->rref && a->to->kind != FUNC && !a->tolval && !b->tolval) return a->rref ? 1 : -1;
    if (a->ref && b->ref && a->rref != b->rref && a->to->kind == FUNC) return a->rref ? -1 : 1;
    if (a->funcnoex != b->funcnoex) return a->funcnoex ? -1 : 1;
    if (a->to && b->to && a->to != b->to) { /* the one that adds less const */
        int p = 0, q = 0;
        if (a->ref && b->ref) { p = cv_only(X, a->to, b->to); q = cv_only(X, b->to, a->to); }
        else if (xt_isptr(a->to) && xt_isptr(b->to)) { p = cv_only(X, a->to->base, b->to->base); q = cv_only(X, b->to->base, a->to->base); }
        if (p == 1 && !q) return 1;
        if (q == 1 && !p) return -1;
    }
    return 0;
}

/* ---- the choice of a function ---- */

typedef struct Cand { Decl *d; Conv *c; Conv obj; int hasobj, mem; } Cand;

static Conv cx_objconv(Cxx *X, Decl *d, Node *obj) { /* the object before the "." for the member function d */
    Conv c = {0};
    Type *cls = d->in->d->ty, *ty = obj->ty;
    int lv = cx_cat(obj) == CAT_LVAL;
    Path p;
    c.to = xt_qual(X, cls, d->ty->q & (Q_CONST | Q_VOLATILE));
    if (ty->q & ~d->ty->q & (Q_CONST | Q_VOLATILE)) return c;
    if ((d->ty->len == 2 && lv) || (d->ty->len == 1 && !lv && (d->ty->q & (Q_CONST | Q_VOLATILE)) != Q_CONST)) return c;
    p = cx_path(X, ty, cls);
    if (!p.found && !d->inherited) return c;
    c.rank = p.dist ? CV_STD : CV_ID;
    c.dist = p.dist;
    c.ref = 1;
    c.rref = d->ty->len == 2;
    c.tolval = lv || !d->ty->len; /* without & and && it does not matter what the object is */
    return c;
}

static int obj_better(Cxx *X, Conv p, Conv q) { /* a function that "using" brought into the class counts as one of it */
    if (p.dist != q.dist) { p.dist = q.dist = 0; p.rank = q.rank = CV_ID; }
    if (p.to->rec != q.to->rec) q.to = xt_qual(X, xt_plain(X, p.to), q.to->q);
    return cx_better(X, &p, &q);
}
static int cand_better(Cxx *X, const Cand *a, const Cand *b, int na) {
    int i, r = 0, k;
    if (a->hasobj && b->hasobj) r = obj_better(X, a->obj, b->obj);
    for (i = 0; i < na; i++) {
        k = !i && a->mem && b->mem ? obj_better(X, a->c[0], b->c[0]) : cx_better(X, &a->c[i], &b->c[i]);
        if (k && r && k != r) return 0;
        if (k) r = k;
    }
    if (r) return r;
    if (!a->d->from != !b->d->from) return a->d->from ? -1 : 1; /* a function before one from a template */
    if (a->d->from && b->d->from) return cx_moretmpl(X, a->d->from, b->d->from, na);
    if (a->d->inherited != b->d->inherited) return a->d->inherited ? -1 : 1;
    return 0;
}

static void cand_list(Cxx *X, DSet *s) { /* for messages */
    int i;
    for (i = 0; i < s->n && i < 8; i++) if (s->v[i]->tok) { Tok *t = s->v[i]->tok; buf_f(&X->C->log, "%s:%d: note: possible: '%s%s%s'\n", t->file ? t->file->name : "?", t->line, d_str(X, s->v[i]), s->v[i]->ty ? " " : "", s->v[i]->ty ? xt_str(X, s->v[i]->ty) : ""); }
}

/* The best function of a set for these arguments. obj: the object of a member function, or NULL. t NULL: no
   message, but NULL, if there is none. conv: where to store how the arguments are converted, na of them. */
static Decl *cx_overload(Cxx *X, Tok *t, DSet *s, Node *obj, Node **arg, int na, int flags, Conv *conv) {
    XC;
    Cand *v = cc_alloc(C, (size_t)(s->n + 1) * sizeof *v), *best = NULL;
    int n = 0, i, j, phase, tie = 0;
    for (phase = flags & CF_LIST ? 0 : 1; phase < 2 && !n; phase++) for (i = 0; i < s->n; i++) { /* with braces first the constructors from a std::initializer_list */
        Decl *d = s->v[i];
        Param *p;
        Cand *c = &v[n];
        Type *elem;
        Node *list = NULL, **av = arg;
        int nv = na;
        int mem = flags & CF_OPER && !d->isstatic && d->in && d->in->kind == SC_CLASS;
        if (mem) { av++; nv--; }
        if (d->kind == D_FUNC && d->in && d->in->kind == SC_CLASS) { /* one from "using B::f", when the class has the same */
            for (j = 0; j < s->n; j++) if (s->v[j]->kind == D_FUNC && s->v[j]->in != d->in && s->v[j]->in && s->v[j]->in->kind == SC_CLASS && !d->isctor && cx_isbase(X, d->in->d->ty, s->v[j]->in->d->ty) && fn_overrides(s->v[j], d)) break;
            if (j < s->n) continue;
        }
        if (!phase) {
            Node *q, **e;
            if (!na) break; /* {} is the default constructor */
            list = nd_new(C, X_LIST, arg[0]->tok, C->base[VOID], NULL, NULL);
            for (e = &list->a, j = 0; j < na; j++) { q = NEW(C, Node); *q = *arg[j]; q->next = NULL; *e = q; e = &q->next; }
            list->i = na;
            av = &list;
            nv = 1;
        }
        if (d->isexplicit && !(flags & CF_EXPLICIT) && !(flags & CF_LIST)) continue;
        if (d->kind == D_TMPL) { d = cx_deduce(X, NULL, d, s, av, nv, NULL); if (!d) continue; }
        else if (d->kind != D_FUNC || s->targs) continue;
        if (!phase && !(d->param && (!d->param->next || d->param->next->def) && cx_initlist(X, xt_plain(X, xt_noref(d->param->ty)), &elem))) continue;
        for (j = 0, p = d->param; j < nv && p; j++, p = p->next) {}
        if (j < nv ? !d->ty->variadic : p && !p->def && !p->pack) continue;
        c->d = d;
        c->c = cc_alloc(C, (size_t)(nv + 1) * sizeof *c->c);
        c->hasobj = 0; c->mem = mem;
        if (obj && !d->isstatic && !d->isctor && d->in->kind == SC_CLASS) { c->obj = cx_objconv(X, d, obj); c->hasobj = 1; if (!c->obj.rank) continue; }
        if (mem) { c->c[0] = cx_objconv(X, d, arg[0]); if (!c->c[0].rank) continue; c->c++; }
        for (j = 0, p = d->param; j < nv; j++, p = p ? p->next : NULL) {
            if (!p) { memset(&c->c[j], 0, sizeof c->c[j]); c->c[j].rank = CV_ELL; continue; }
            /* a copy does not convert its argument by itself, which would never end */
            c->c[j] = cx_conv(X, av[j], p->ty, (d->isctor && nv == 1 && ISCLASS(xt_noref(p->ty)) && xt_noref(p->ty)->rec == d->in->d->ty->rec) ? flags & CF_LIST ? CF_NOUSER : (flags & CF_NOUSER) | (flags & CF_EXPLICIT ? CF_EXPCONV : 0) : flags & CF_NOUSER);
            if (!c->c[j].rank) break;
        }
        if (j < nv) continue;
        if (mem) c->c--;
        for (j = 0; j < n && v[j].d != d; j++) {}
        if (j == n) n++;
    }
    for (i = 0; i < n; i++) { /* the one that is better than all others */
        if (!best) { best = &v[i]; continue; }
        if (cand_better(X, &v[i], best, na) > 0) best = &v[i];
    }
    for (i = 0; i < n; i++) if (&v[i] != best && cand_better(X, best, &v[i], phase == 1 && flags & CF_LIST ? 1 : na) <= 0) tie = 1;
    if (!best || tie) {
        Buf b = {0};
        const char *name = s->id ? s->id->s : "function", *types;
        if (!t) return NULL;
        for (i = 0; i < na; i++) { if (i) buf_f(&b, ", "); if (arg[i]->op == X_LIST) buf_f(&b, "{..}"); else if (arg[i]->op == X_SET) buf_f(&b, "(function)"); else xt_name(&b, arg[i]->ty); }
        types = cc_strn(C, b.p ? b.p : "", b.n);
        free(b.p);
        if (s->n && (s->v[0]->isctor)) name = d_str(X, s->v[0]);
        if (!X->soft) cand_list(X, s);
        cc_error(C, t, best ? "the call '%s(%s)' fits several functions" : "no function fits the call '%s(%s)'", name, types);
    }
    if (best->d->isdeleted && t) cc_error(C, t, "'%s' is deleted", d_str(X, best->d));
    if (conv) for (i = 0; i < (phase == 1 && flags & CF_LIST ? 1 : na); i++) { conv[i] = best->c[i]; if (conv[i].ambiguous && t) cc_error(C, t, "the conversion of argument %d fits several functions", i + 1); }
    return best->d;
}
