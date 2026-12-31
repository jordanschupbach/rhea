/* Conversions are carried out here: from how a value is converted (Conv) to the tree that does it. */

static Node *cx_construct(Cxx *X, Tok *t, Type *ty, Node **arg, int na, int flags); /* a new object of a class */
static Node *cx_bin(Cxx *X, Tok *t, int op, Node *a, Node *b);
static Node *cx_listinit(Cxx *X, Tok *t, Node *list, Type *ty, int flags);          /* ty{..} */
static Node *cx_callfn(Cxx *X, Tok *t, Decl *f, Node *obj, Node **arg, int na, Conv *conv, int direct); /* direct: not through the virtual table */
static Node *cx_mfnconst(Cxx *X, Tok *t, Decl *f, Type *ty);                        /* &C::f */
static void cx_use(Cxx *X, Tok *t, Decl *d);                                        /* it is needed: its body, its instantiation */

static void cx_istemp(Cxx *X, Tok *t, Node *obj);                                    /* it is destroyed at the end of the full expression */

static Node *cx_fnnode(Cxx *X, Tok *t, Decl *f) {
    Node *n;
    cx_use(X, t, f);
    n = nd_new(X->C, N_FUNC, t, f->ty, NULL, NULL);
    n->sym = f->sym;
    n->dty = f->ty;
    return n;
}

/* A new value becomes an object that has an address. It lives until the end of the full expression,
   or as long as the reference that it is bound to. */
static Node *cx_temp(Cxx *X, Tok *t, Node *n) {
    XC;
    Node *k;
    Sym *s;
    if (cx_cat(n) != CAT_NEW) return n;
    if (n->cat == CAT_PASS) { k = NEW(C, Node); *k = *n; k->cat = CAT_XVAL; return k; }
    if (n->op == N_OBJ) { k = NEW(C, Node); *k = *n; k->cat = CAT_XVAL; cx_istemp(X, t, k); return k; }
    s = sym_new(C, SY_VAR, NULL, n->ty);
    s->init = NEW(C, Init);
    s->init->ty = n->ty; s->init->n = n;
    s->hasinit = 1;
    k = nd_new(C, N_COMPLIT, t, n->ty, NULL, NULL);
    k->sym = s;
    k->cat = CAT_XVAL;
    X->ntemp++;
    return k;
}

static Node *cx_cast1(Cxx *X, Tok *t, Node *n, Type *ty) { /* a number, enumeration or pointer to another */
    XC;
    Type *to = xt_plain(X, ty);
    n = cx_rval(X, n);
    if (to->kind == BOOL && n->ty->kind != BOOL) {
        if (n->ty->cx == XT_MPTR) n = nd_bin(C, t, O_NE, cx_retype(X, n, C->base[LONG]), nd_int(C, t, C->base[LONG], -1)); /* the null pointer to a member is -1 */
        else if (n->ty->cx == XT_NULL) return nd_int(C, t, to, 0);
        else if (n->ty->cx == XT_MFN) return cx_bin(X, t, O_NE, n, nd_new(C, N_ICONST, t, X->t_null, NULL, NULL));
        else n = nd_cond(C, t, n);
        if (n->op == N_ICONST) return nd_int(C, t, to, n->i != 0);
        return cx_retype(X, n->op == N_BIN || n->op == N_LNOT || n->op == N_LAND || n->op == N_LOR ? n : nd_cast(C, t, n, C->base[BOOL]), to);
    }
    if (n->op == N_ICONST && (to->kind == PTR || to->cx == XT_NULL)) { Node *k = nd_new(C, N_ICONST, t, to, NULL, NULL); k->i = n->i; return k; }
    if (n->op == N_MEMBER && n->bits && n->ty->kind == to->kind) return nd_new(C, N_CAST, t, to, n, NULL); /* no longer a bit-field */
    n = nd_cast(C, t, n, to);
    return cx_retype(X, n, to);
}

static Node *cx_mfnmove(Cxx *X, Tok *t, Node *n, Type *to, int64_t off) { /* a pointer to a member function of another class: the second word is what is added to "this" */
    XC;
    if (off) {
        Node *obj = cx_temp(X, t, n), *adj, *a, *again;
        if (obj == n) { obj = nd_new(C, N_COMPLIT, t, xt_plain(X, n->ty), NULL, NULL); obj->sym = sym_new(C, SY_VAR, NULL, obj->ty); obj->sym->init = NEW(C, Init); obj->sym->init->ty = obj->ty; obj->sym->init->n = cx_rval(X, n); obj->sym->hasinit = 1; } /* a copy */
        a = ph_once(C, nd_addr(C, t, obj), &again);
        adj = nd_deref(C, t, cx_addbytes(X, t, again, nd_int(C, t, C->base[LONG], 8), ty_ptr(C, C->base[LONG])));
        a = nd_new(C, N_COMMA, t, again->ty, nd_new(C, N_COMMA, t, C->base[LONG], a, nd_asgop(C, t, O_ADD, adj, nd_int(C, t, C->base[LONG], off))), again);
        n = nd_new(C, N_DEREF, t, xt_plain(X, n->ty), a, NULL);
    }
    return cx_retype(X, n, to);
}

static Node *cx_mfnnull(Cxx *X, Tok *t, Type *ty) { return nd_new(X->C, N_ZERO, t, ty, NULL, NULL); }

/* The standard conversions between types that are no classes and no references. */
static Node *cx_applystd(Cxx *X, Tok *t, Node *n, Type *ty) {
    XC;
    Type *to = xt_plain(X, ty), *from;
    int null = cx_isnull(n);
    n = cx_rval(X, n);
    from = n->ty;
    if (xt_same(from, to)) return n;
    if (to->cx == XT_MPTR) {
        if (null) { Node *k = nd_int(C, t, C->base[LONG], -1); return cx_retype(X, k, to); }
        { /* the member is further on in the derived class */
            Path p = cx_path(X, to->cls, from->cls);
            Node *again, *v;
            if (!p.off) return cx_retype(X, n, to);
            v = ph_once(C, cx_retype(X, n, C->base[LONG]), &again);
            v = nd_ternary(C, t, nd_bin(C, t, O_EQ, v, nd_int(C, t, C->base[LONG], -1)), nd_int(C, t, C->base[LONG], -1), nd_bin(C, t, O_ADD, again, nd_int(C, t, C->base[LONG], p.off)));
            return cx_retype(X, v, to);
        }
    }
    if (to->cx == XT_MFN) {
        if (null) return cx_mfnnull(X, t, to);
        return cx_mfnmove(X, t, n, to, from->cls->rec != to->cls->rec ? cx_path(X, to->cls, from->cls).off : 0);
    }
    if (null && to->kind == PTR) return nd_new(C, N_ICONST, t, to, NULL, NULL);
    if (xt_isptr(to) && xt_isptr(from) && ISCLASS(to->base) && ISCLASS(from->base) && to->base->rec != from->base->rec) return cx_retype(X, cx_topbase(X, t, n, to->base, 1), to);
    return cx_cast1(X, t, n, to);
}

static Node *cx_setnode(Cxx *X, Tok *t, Node *n, Type *to) { /* the name of a function, where the type says which one */
    XC;
    Type *f = xt_noref(to);
    DSet *s = n->x;
    Decl *d;
    int mfn = f->cx == XT_MFN;
    if (mfn || xt_isptr(f)) f = f->base;
    d = f->kind == FUNC ? cx_pick(X, s, f) : s->n == 1 && s->v[0]->kind == D_FUNC ? s->v[0] : NULL;
    if (!d) cc_error(C, t, "no function '%s' fits '%s'", s->id ? s->id->s : "", xt_str(X, to));
    if (mfn) { cx_use(X, t, d); return cx_mfnconst(X, t, d, xt_noref(to)); }
    return cx_fnnode(X, t, d);
}

static Node *cx_apply(Cxx *X, Tok *t, Node *n, Type *to, const Conv *c, int flags);

static Node *cx_applyuser(Cxx *X, Tok *t, Node *n, Type *to, const Conv *c, int flags) {
    Decl *f = c->fn;
    Node *r;
    if (c->ambiguous) cc_error(X->C, t, "the conversion of '%s' to '%s' is ambiguous", xt_str(X, n->ty), xt_str(X, to));
    if (f->isconv) {
        r = cx_callfn(X, t, f, n, NULL, 0, NULL, 0);
        if (ISREF(to) || !ISCLASS(to) || r->ty->rec != to->rec) { Conv k = cx_conv(X, r, to, CF_NOUSER); if (!k.rank) cc_error(X->C, t, "cannot convert '%s' to '%s'", xt_str(X, r->ty), xt_str(X, to)); return cx_apply(X, t, r, to, &k, flags); }
        if (cx_cat(r) == CAT_NEW) return r;
        return cx_construct(X, t, xt_plain(X, to), &r, 1, 0);
    }
    return cx_construct(X, t, xt_plain(X, xt_noref(to)), &n, 1, flags & CF_EXPLICIT);
}

/* Converts n as c says. For a reference the result is the address of what it is bound to. */
static Node *cx_apply(Cxx *X, Tok *t, Node *n, Type *to, const Conv *c, int flags) {
    if (ISREF(to)) {
        Type *ty = to->base;
        Node *a;
        if (n->op == X_SET) { a = cx_setnode(X, t, n, to); if (ty->kind != FUNC) a = cx_temp(X, t, cx_rval(X, a)); return cx_retype(X, cx_addr(X, t, a), to); }
        if (n->op == X_LIST) {
            if (n->i == 1 && n->a->op != X_LIST && c->rank && !c->list && !ISCLASS(ty)) return cx_apply(X, t, n->a, to, c, flags);
            return cx_retype(X, cx_addr(X, t, cx_temp(X, t, cx_listinit(X, t, n, xt_plain(X, ty), flags))), to);
        }
        if (c->rank == CV_USER) {
            n = cx_applyuser(X, t, n, c->fn->isconv ? to : ty, c, flags);
            if (c->fn->isconv) return cx_retype(X, n, to);
            return cx_retype(X, cx_addr(X, t, cx_temp(X, t, n)), to);
        }
        if (ISCLASS(ty) && ISCLASS(n->ty)) {
            n = cx_temp(X, t, n);
            if (n->ty->rec != ty->rec) n = cx_tobase(X, t, n, ty);
            return cx_retype(X, cx_addr(X, t, n), to);
        }
        if (cv_only(X, n->ty, ty) || (n->ty->kind == FUNC && ty->kind == FUNC)) {
            if (n->op == N_MEMBER && n->bits) n = cx_cast1(X, t, n, ty); /* a copy of the bits */
            return cx_retype(X, cx_addr(X, t, cx_temp(X, t, n)), to);
        }
        return cx_retype(X, cx_addr(X, t, cx_temp(X, t, cx_applystd(X, t, n, ty))), to);
    }
    if (n->op == X_LIST) return cx_listinit(X, t, n, to, flags);
    if (n->op == X_SET) { n = cx_setnode(X, t, n, to); if (n->ty->cx == XT_MFN) return n; }
    if (c->rank == CV_USER) return cx_applyuser(X, t, n, to, c, flags);
    if (ISCLASS(to)) {
        if (n->ty->rec == to->rec && cx_cat(n) == CAT_NEW) return n;
        return cx_construct(X, t, xt_plain(X, to), &n, 1, flags & CF_EXPLICIT);
    }
    return cx_applystd(X, t, n, to);
}

static Node *cx_convflags(Cxx *X, Tok *t, Node *n, Type *ty, const char *what, int flags) {
    Conv c = cx_conv(X, n, ty, flags);
    if (!c.rank) {
        if (n->op == X_LIST) cc_error(X->C, t, "%s: this list does not fit '%s'", what, xt_str(X, ty));
        if (n->op == X_SET) cx_setnode(X, t, n, ty);
        if (ISREF(ty) && cx_cat(n) != CAT_LVAL && ty->cx == XT_LREF && cv_only(X, n->ty, ty->base)) cc_error(X->C, t, "%s: '%s' cannot refer to a temporary value", what, xt_str(X, ty));
        cc_error(X->C, t, "%s: cannot convert '%s' to '%s'", what, xt_str(X, n->ty), xt_str(X, ty));
    }
    if (c.ambiguous) cc_error(X->C, t, "%s: the conversion of '%s' to '%s' is ambiguous", what, n->op == X_LIST ? "{..}" : xt_str(X, n->ty), xt_str(X, ty));
    return cx_apply(X, t, n, ty, &c, flags);
}
static Node *cx_convert(Cxx *X, Tok *t, Node *n, Type *ty, const char *what) { return cx_convflags(X, t, n, ty, what, 0); }

static Node *cx_cond(Cxx *X, Tok *t, Node *n) { return cx_convflags(X, t, n, X->C->base[BOOL], "condition", CF_EXPLICIT); } /* also by an explicit operator bool */

/* What is passed for "...". */
static Node *cx_vararg(Cxx *X, Tok *t, Node *n) {
    XC;
    n = cx_rval(X, n->op == X_SET ? cx_setnode(X, t, n, C->base[VOID]) : n);
    if (n->op == X_LIST) cc_error(C, t, "a list cannot be passed for '...'");
    if (n->ty->kind == VOID) cc_error(C, t, "a value of type void");
    if (ISCLASS(n->ty)) { if (xt_byref(X, n->ty) && !X->uneval) cc_error(C, t, "'%s' cannot be passed for '...'", xt_str(X, n->ty)); return n; }
    if (n->ty->cx == XT_NULL) return nd_new(C, N_ICONST, t, ty_ptr(C, C->base[VOID]), NULL, NULL);
    if (n->ty->kind == FLOAT) return nd_cast(C, t, n, C->base[DOUBLE]);
    { Type *p = xt_promoted(X, n->ty); return xt_same(p, n->ty) ? n : cx_cast1(X, t, n, p); }
}
