/* throw, try and catch. What they become is in gen_cxx.c. */

static Node *cx_throw(Cxx *X) {
    XC;
    Tok *t = C->t;
    Node *v, *p, *raw, *obj, *init, *n, *vp, *dt;
    Type *ty, *voidp = ty_ptr(C, C->base[VOID]);
    Vinit vi;
    Decl *d;
    next(C);
    if (TK(X) == ';' || TK(X) == ')' || TK(X) == ',' || TK(X) == ':' || TK(X) == '}') return nd_new(C, N_THROW, t, C->base[VOID], cx_libcall(X, t, "__cxa_rethrow", C->base[VOID], NULL, NULL, NULL), NULL);
    v = cx_assign(X);
    if (v->op == X_LIST) cc_error(C, t, "unexpected '{'");
    if (v->op == X_SET) v = cx_setnode(X, t, v, C->base[VOID]);
    ty = xt_plain(X, xt_decay(X, v->ty));
    if (ty->kind == VOID && !ty->cx) cc_error(C, t, "nothing to throw");
    cx_complete(X, t, ty);
    n = cx_libcall(X, t, "__cxa_allocate_exception", voidp, nd_int(C, t, C->base[ULONG], ty_size(C, t, ty)), NULL, NULL);
    n->post = 1;
    p = ph_once(C, n, &raw);
    obj = nd_new(C, N_DEREF, t, ty, nd_cast(C, t, raw, ty_ptr(C, ty)), NULL);
    memset(&vi, 0, sizeof vi);
    vi.form = 1; vi.v = v;
    init = cx_makevar(X, t, obj, ty, &vi, 0);
    if (init) {
        init = nd_new(C, N_CAST, t, C->base[VOID], init, NULL);
        if (cx_throws(X, init)) { Node *f = cx_libcall(X, t, "__cxa_free_exception", C->base[VOID], raw, NULL, NULL); f->post = 1; init = nd_new(C, N_GUARD, t, C->base[VOID], init, f); }
    }
    d = cx_dtor(X, t, ty);
    dt = d ? nd_cast(C, t, nd_rval(C, cx_fnnode(X, t, d)), voidp) : nd_new(C, N_ICONST, t, voidp, NULL, NULL);
    vp = cx_libcall(X, t, "__cxa_throw", C->base[VOID], raw, cx_tinode(X, t, ty), dt);
    n = nd_new(C, N_COMMA, t, C->base[VOID], p, cx_seq(X, t, init, vp));
    return nd_new(C, N_THROW, t, C->base[VOID], n, NULL);
}

static Node *cx_handlers(Cxx *X, int rethrow) { /* "catch (..) {..}" as often as it comes; rethrow: the exception goes on at the end */
    XC;
    Node *first = NULL, **e = &first;
    int na = X->noangle;
    X->noangle = 0;
    if (KW(X) != KC_catch) cc_error(C, C->t, "expected 'catch'");
    while (KW(X) == KC_catch) {
        Tok *t = C->t;
        Node *h = nd_new(C, S_CATCH, t, NULL, NULL, NULL), *body = NULL, **be = &body;
        Scope *sc = X->sc;
        Sym *live = X->live;
        next(C);
        expect(C, '(');
        X->sc = sc_new(X, SC_BLOCK, sc, X->fn);
        h->sym = sym_new(C, SY_VAR, NULL, ty_ptr(C, C->base[VOID]));
        h->sym->addrtaken = 0;
        h->c = cx_libcall(X, t, "__cxa_end_catch", C->base[VOID], NULL, NULL, NULL);
        if (accept(C, T_ELLIPSIS)) expect(C, ')');
        else {
            Specs s;
            Dcl d;
            Type *ty, *m;
            Node *p;
            memset(&d, 0, sizeof d);
            cx_specs(X, &s, 0);
            if (!s.ty) cc_error(C, C->t, "expected a type");
            cx_declarator(X, s.ty, &d, 1);
            expect(C, ')');
            ty = d.ty->kind == ARRAY || d.ty->kind == FUNC ? xt_decay(X, d.ty) : d.ty;
            m = xt_plain(X, xt_noref(ty));
            cx_complete(X, t, m);
            h->a = nd_new(C, N_VAR, t, C->base[INT], NULL, NULL);
            h->a->sym = ti_sym(X, t, m);
            p = nd_new(C, N_VAR, t, h->sym->ty, NULL, NULL);
            p->sym = h->sym;
            if (d.named) {
                Decl *v = d_new(X, D_VAR, d.n.id, d.tok, ty);
                Vinit vi;
                Node *o;
                memset(&vi, 0, sizeof vi);
                vi.form = 1;
                if (xt_isptr(m) || m->cx == XT_NULL) { o = cx_retype(X, nd_cast(C, t, nd_rval(C, p), m), m); if (ty->cx == XT_LREF) { /* a reference to the pointer */ Decl *q = d_new(X, D_VAR, cc_id(C, ""), t, m); Vinit w; memset(&w, 0, sizeof w); w.form = 1; w.v = o; sc_add(X, X->sc, q); st_put(&be, cx_localmake(X, t, q, &w)); o = cx_varnode(X, t, q); } }
                else { o = nd_new(C, N_DEREF, t, m, nd_cast(C, t, nd_rval(C, p), ty_ptr(C, m)), NULL); o->cat = ty->cx == XT_RREF ? CAT_XVAL : CAT_LVAL; }
                vi.v = o;
                sc_add(X, X->sc, v);
                st_put(&be, cx_localmake(X, t, v, &vi));
            }
        }
        if (TK(X) != '{') cc_error(C, C->t, "expected '{'");
        st_put(&be, cx_block(X));
        if (rethrow) st_put(&be, nd_new(C, S_EXPR, t, NULL, nd_new(C, N_THROW, t, C->base[VOID], cx_libcall(X, t, "__cxa_rethrow", C->base[VOID], NULL, NULL, NULL), NULL), NULL));
        h->b = nd_new(C, S_BLOCK, t, NULL, body, NULL);
        X->sc = sc;
        X->live = live;
        *e = h; e = &h->next;
    }
    X->noangle = na;
    return first;
}

static Node *cx_try(Cxx *X) {
    XC;
    Tok *t = C->t;
    Node *n = nd_new(C, S_TRY, t, NULL, NULL, NULL);
    next(C);
    if (TK(X) != '{') cc_error(C, C->t, "expected '{'");
    n->a = cx_block(X);
    n->b = cx_handlers(X, 0);
    return n;
}

static Node *cx_tryblock(Cxx *X, Decl *f) { /* f() try {..} catch .. */
    XC;
    Tok *t = C->t;
    Node *n = nd_new(C, S_TRY, t, NULL, NULL, NULL), *body = NULL, **e = &body;
    next(C);
    if (f->isctor) { Meminit *mi = cx_meminits(X, f); st_put(&e, cx_ctorbegin(X, f, mi)); }
    if (f->isdtor && (X->cls->cls->poly || X->cls->cls->hasvb)) st_put(&e, vt_set(X, t, X->cls, cx_selfnode(X, t), 0));
    if (TK(X) != '{') cc_error(C, C->t, "expected '{'");
    st_put(&e, cx_block(X));
    n->a = nd_new(C, S_BLOCK, t, NULL, body, NULL);
    n->b = cx_handlers(X, f->isctor || f->isdtor);
    return n;
}
