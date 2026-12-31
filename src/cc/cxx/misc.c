/* new and delete, arrays of objects, questions about types, "auto [a, b]", and the functions of the compiler. */

/* ---- arrays of objects ---- */

static Node *vl_var(Cxx *X, Tok *t, Type *ty, Node *v, Node ***e) { /* a variable of the compiler; its declaration goes to e */
    XC;
    Sym *s = sym_new(C, SY_VAR, NULL, ty);
    Node *n = nd_new(C, N_VAR, t, ty, NULL, NULL);
    s->init = NEW(C, Init); s->init->ty = ty; s->init->n = v; s->hasinit = 1;
    st_put(e, st_decl(X, t, s, 0));
    n->sym = s;
    return n;
}
static Node *vl_step(Cxx *X, Tok *t, Node *i, int64_t by) { XC; return nd_new(C, N_CAST, t, C->base[VOID], nd_new(C, N_ASSIGN, t, i->ty, i, cx_addbytes(X, t, nd_rval(C, i), nd_int(C, t, C->base[LONG], by), i->ty)), NULL); }
static Node *vl_down(Cxx *X, Tok *t, Node *i, Node *b, Decl *dtor, int64_t size) { /* while (i != b) (--i)->~E(); */
    XC;
    Node *l = nd_new(C, S_LOOP, t, NULL, nd_bin(C, t, O_NE, nd_cast(C, t, nd_rval(C, i), C->base[ULONG]), nd_cast(C, t, nd_rval(C, b), C->base[ULONG])), NULL), *o = nd_new(C, N_DEREF, t, i->ty->base, nd_rval(C, i), NULL);
    l->b = nd_new(C, S_EXPR, t, NULL, vl_step(X, t, i, -size), NULL);
    l->b->next = nd_new(C, S_EXPR, t, NULL, cx_callfn(X, t, dtor, o, NULL, 0, NULL, 1), NULL);
    l->b = nd_new(C, S_BLOCK, t, NULL, l->b, NULL);
    return l;
}
static Node *vl_ehdown(Cxx *X, Tok *t, Node *i, Node *b, Decl *dtor, int64_t size) { /* the same, if an exception passes */
    XC;
    Node *d = nd_new(C, S_DECL, t, NULL, NULL, NULL), *k = nd_new(C, S_BLOCK, t, NULL, vl_down(X, t, i, b, dtor, size), NULL);
    d->sym = sym_new(C, SY_VAR, NULL, C->base[INT]);
    d->sym->tok = t;
    d->sym->dtor = nd_new(C, N_BLOCK, t, C->base[VOID], k, NULL);
    d->sym->access = 1;
    return d;
}

/* Makes or destroys n (ULONG) objects of class e from p (e *) on. */
static Node *cx_vecloop(Cxx *X, Tok *t, Node *p, Node *n, Type *e, Decl *ctor, int zero) { /* zero: null values instead */
    XC;
    int64_t size = ty_size(C, t, e);
    Type *ty = ty_ptr(C, xt_plain(X, e));
    Node *first = NULL, **f = &first, *b, *i, *end, *k;
    Decl *dtor = zero ? NULL : cx_dtor(X, t, e);
    b = vl_var(X, t, ty, nd_cast(C, t, p, ty), &f);
    k = cx_addbytes(X, t, nd_rval(C, b), nd_bin(C, t, O_MUL, nd_cast(C, t, n, C->base[LONG]), nd_int(C, t, C->base[LONG], size)), ty);
    if (ctor || zero) {
        int nt = X->ntemps;
        Node *l, *o;
        end = vl_var(X, t, ty, k, &f);
        i = vl_var(X, t, ty, nd_rval(C, b), &f);
        if (dtor) st_put(&f, vl_ehdown(X, t, i, b, dtor, size));
        l = nd_new(C, S_LOOP, t, NULL, nd_bin(C, t, O_NE, nd_cast(C, t, nd_rval(C, i), C->base[ULONG]), nd_cast(C, t, nd_rval(C, end), C->base[ULONG])), NULL);
        o = nd_new(C, N_DEREF, t, ty->base, nd_rval(C, i), NULL);
        l->b = cx_stmtof(X, t, zero ? cx_zeroat(X, t, o, ty->base) : cx_callfn(X, t, ctor, o, NULL, 0, NULL, 1), nt);
        l->c = vl_step(X, t, i, size);
        st_put(&f, l);
    } else {
        i = vl_var(X, t, ty, k, &f);
        if (!fn_nothrow(X, dtor)) st_put(&f, vl_ehdown(X, t, i, b, dtor, size));
        st_put(&f, vl_down(X, t, i, b, dtor, size));
    }
    return nd_new(C, N_BLOCK, t, C->base[VOID], nd_new(C, S_BLOCK, t, NULL, first, NULL), NULL);
}

static Type *vl_flat(Type *ty, int64_t *n) { *n = 1; while (ty->kind == ARRAY) { *n *= ty->len; ty = ty->base; } return ty; }
static Node *cx_vecinit(Cxx *X, Tok *t, Node *place, Type *ty, Decl *ctor) {
    int64_t n;
    Type *e = vl_flat(ty, &n);
    return cx_vecloop(X, t, cx_addr(X, t, place), nd_int(X->C, t, X->C->base[ULONG], n), e, ctor, 0);
}
static Node *cx_vecdtor(Cxx *X, Tok *t, Node *place, Type *ty, Decl *dtor) {
    int64_t n;
    Type *e = vl_flat(ty, &n);
    (void)dtor;
    return cx_vecloop(X, t, cx_addr(X, t, place), nd_int(X->C, t, X->C->base[ULONG], n), e, NULL, 0);
}

/* ---- new and delete ---- */

static void cx_opnews(Cxx *X) { /* those that every program has */
    XC;
    static const char *const name[] = {"operator new", "operator new[]", "operator delete", "operator delete[]"};
    static const char *const par[] = {"s", "sa", "p", "ps", "pa", "psa"}; /* size, pointer, alignment */
    Type *vp = ty_ptr(C, C->base[VOID]), *al = xt_new(X, XT_ENUM, ULONG, NULL);
    Decl *a = d_new(X, D_TYPE, cc_id(C, "align_val_t"), C->t, al);
    int i, k, j;
    al->x = a; a->istag = 1; a->scoped = 1;
    a->sc = sc_new(X, SC_ENUM, X->std, a); a->in = X->std;
    a->to = d_new(X, D_TYPE, NULL, C->t, C->base[ULONG]);
    sc_add(X, X->std, a);
    for (i = 0; i < 4; i++) for (k = i < 2 ? 0 : 2; k < (i < 2 ? 2 : 6); k++) {
        Type *ty = ty_new(C, FUNC, i < 2 ? vp : C->base[VOID]);
        Decl *d = d_new(X, D_FUNC, cc_id(C, name[i]), C->t, ty);
        Field **e = &ty->params;
        Param **q = &d->param;
        for (j = 0; par[k][j]; j++) {
            Field *f = NEW(C, Field);
            Param *p = NEW(C, Param);
            f->ty = p->ty = par[k][j] == 's' ? C->base[ULONG] : par[k][j] == 'p' ? vp : al;
            p->tok = C->t;
            p->d = d_new(X, D_VAR, NULL, C->t, p->ty); p->d->isparam = 1;
            *e = f; e = &f->next;
            *q = p; q = &p->next;
        }
        if (i >= 2) ty->nothrow = 1;
        sc_add(X, X->global, d);
    }
}

static DSet *cx_opset(Cxx *X, Type *ty, const char *name, int global) { /* operator new or delete for objects of type ty */
    Ident *id = cc_id(X->C, name);
    DSet *s;
    while (ty->kind == ARRAY) ty = ty->base;
    if (!global && ISCLASS(ty)) { cx_complete(X, NULL, ty); if (cx_class(ty)->complete || cx_class(ty)->busy) { s = look_in(X, cx_class(ty)->d->sc, id, 0); if (s->n) return s; } }
    X->anywhere++;
    s = look_in(X, X->global, id, 0);
    X->anywhere--;
    return s;
}

static Node *cx_delsized(Cxx *X, Tok *t, Node *p, Type *ty, int array, int global, Node *bytes) { /* only gives the memory at p back; bytes: the size of an array if it is known */
    XC;
    DSet *s = cx_opset(X, ty, array ? "operator delete[]" : "operator delete", global);
    Decl *f = NULL;
    Node *a[3];
    int i, n = 1, best = 0, sized = 0, aligned = 0, member = s->n && s->v[0]->in && s->v[0]->in->kind == SC_CLASS, whole = !(ty->kind == VOID) && !(ISCLASS(ty) && !cx_class(ty)->complete), al = whole ? ty_align(C, t, ty) : 1;
    int64_t size = !array && whole ? ty_size(C, t, ty) : 0;
    for (i = 0; i < s->n; i++) if (s->v[i]->kind == D_FUNC && s->v[i]->param) {
        Param *q = s->v[i]->param->next;
        int hs = 0, ha = 0, good;
        if (q && q->ty->kind == ULONG && !q->ty->cx) { hs = 1; q = q->next; }
        if (q && ISENUM(q->ty) && !strcmp(((Decl *)q->ty->x)->id->s, "align_val_t")) { ha = 1; q = q->next; }
        if (q || (hs && !size && !bytes)) continue;
        good = 1 + 2 * (ha == (al > 16)) + (hs == !member);
        if (good > best) { best = good; f = s->v[i]; sized = hs; aligned = ha; }
    }
    if (!f) cc_error(C, t, "there is no 'operator delete' for '%s'", xt_str(X, ty));
    cx_use(X, t, f);
    a[0] = nd_cast(C, t, p, ty_ptr(C, C->base[VOID]));
    if (sized) a[n++] = bytes ? bytes : nd_int(C, t, C->base[ULONG], size);
    if (aligned) { Param *q = f->param; while (q->next) q = q->next; a[n++] = cx_retype(X, nd_int(C, t, C->base[ULONG], al), q->ty); }
    return cx_callfn(X, t, f, NULL, a, n, NULL, 1);
}
static Node *cx_delcall(Cxx *X, Tok *t, Node *p, Type *ty, int array, int global) { return cx_delsized(X, t, p, ty, array, global, NULL); }

static int64_t ar_cookie(Cxx *X, Tok *t, Type *e) { /* the bytes before an array on the heap, the last 8 say how many elements it has */
    DSet *s;
    int i, one = 0, two = 0, al;
    if (!ISCLASS(e)) return 0;
    if (!cx_dtor(X, t, e)) { /* its "operator delete[]" may want to know the size */
        s = cx_opset(X, e, "operator delete[]", 0);
        for (i = 0; i < s->n; i++) if (s->v[i]->kind == D_FUNC && s->v[i]->param && s->v[i]->in && s->v[i]->in->kind == SC_CLASS) { const Param *q = s->v[i]->param->next; if (!q) one = 1; else if (!q->next && q->ty->kind == ULONG && !q->ty->cx) two = 1; }
        if (!two || one) return 0;
    }
    al = ty_align(X->C, t, e);
    return al > 8 ? al : 8;
}

static Node *cx_new(Cxx *X, Tok *t, int global) { /* after "new" */
    XC;
    Args *pl = cc_alloc(C, sizeof *pl), *av = cc_alloc(C, sizeof *av);
    Type *ty, *e;
    Node *count = NULL, *size, *p, *raw, *obj, *init = NULL, *n, *r, *cn = NULL;
    Vinit vi;
    Decl *f;
    Conv *conv;
    int64_t cookie = 0, inner = 1;
    int unknown = 0, paren = 0, na = X->noangle, i, isvoid;
    pl->n = 0;
    if (TK(X) == '(') { /* arguments, or the type */
        Tok *at = C->t;
        next(C);
        if (cx_istypeid(X, 0) && !(cx_skip(X, at)->k == '(' && cx_istypename(X, cx_skip(X, at) + 1)) && !(cx_istypename(X, cx_skip(X, at)))) C->t = at;
        else cx_args(X, pl, ')');
    }
    if (TK(X) == '(') { next(C); paren = 1; ty = cx_typeid(X); expect(C, ')'); if (ty->kind == ARRAY && ty->vsize) { count = ty->vsize; ty = ty->base; } }
    else {
        Specs s;
        cx_specs(X, &s, 0);
        if (!s.ty) cc_error(C, C->t, "expected a type after 'new'");
        ty = cx_ptrops(X, s.ty, NULL);
        if (TK(X) == '[') {
            int64_t dim[16];
            int nd = 0;
            next(C);
            X->noangle = 0;
            if (TK(X) == ']') unknown = 1; /* new T[]{..} */
            count = unknown ? nd_int(C, t, C->base[ULONG], 0) : cx_expr(X);
            X->noangle = na;
            expect(C, ']');
            while (accept(C, '[')) { if (nd == 16) cc_error(C, t, "too many dimensions"); dim[nd++] = cx_constval(X, t, cx_condexpr(X), C->base[LONG]); expect(C, ']'); }
            while (nd--) { Type *a = ty_new(C, ARRAY, ty); a->len = dim[nd]; ty = a; }
            count = cx_convert(X, t, ISCLASS(count->ty) ? count : cx_rval(X, count), C->base[ULONG], "size");
        }
    }
    (void)paren;
    cx_parseinit(X, &vi);
    if (vi.form == 1) cc_error(C, t, "unexpected '='");
    if (unknown) { if (vi.form != 3) cc_error(C, t, "the length of the array is missing"); count = nd_int(C, t, C->base[ULONG], vi.v->i == 1 && vi.v->a->op == N_STR ? vi.v->a->ty->len : vi.v->i); }
    if (cx_hasauto(ty)) ty = cx_vartype(X, t, ty, &vi);
    if (!count && ty->kind == ARRAY) { count = nd_int(C, t, C->base[ULONG], ty->len); ty = ty->base; }
    cx_complete(X, t, ty);
    for (e = ty; e->kind == ARRAY; e = e->base) inner *= e->len;
    if (ISCLASS(e)) cx_wantclass(X, t, e);
    ty_size(C, t, ty);
    isvoid = pl->n == 1 && xt_isptr(xt_decay(X, pl->v[0]->ty)) && !ISCLASS(pl->v[0]->ty);
    if (count) {
        if (!isvoid) cookie = ar_cookie(X, t, e);
        count = ph_once(C, count, &cn);
        size = nd_bin(C, t, O_ADD, nd_bin(C, t, O_MUL, cn, nd_int(C, t, C->base[ULONG], ty_size(C, t, ty))), nd_int(C, t, C->base[ULONG], cookie));
        if (!nd_isconst(count)) size = nd_ternary(C, t, nd_bin(C, t, O_GT, count, nd_int(C, t, C->base[ULONG], (INT64_MAX - cookie) / (ty_size(C, t, ty) ? ty_size(C, t, ty) : 1))), nd_new(C, N_COMMA, t, C->base[ULONG], cx_libcall(X, t, "__cxa_throw_bad_array_new_length", C->base[VOID], NULL, NULL, NULL), nd_int(C, t, C->base[ULONG], 0)), size);
    } else size = nd_int(C, t, C->base[ULONG], ty_size(C, t, ty));
    { /* the memory */
        DSet *s = cx_opset(X, ty, count ? "operator new[]" : "operator new", global);
        int al = ty_align(C, t, ty);
        arg_put(X, av, size);
        if (al > 16) { Decl *q = look_one(look_in(X, X->std, cc_id(C, "align_val_t"), 1)); if (q && q->kind == D_TYPE && ISENUM(q->ty)) { arg_put(X, av, cx_retype(X, nd_int(C, t, C->base[ULONG], al), q->ty)); } }
        for (i = 0; i < pl->n; i++) { /* operator delete may want them again */
            Node *a = pl->v[i], *again;
            if (!isvoid && a->op != X_SET && a->op != X_LIST && a->op != N_ICONST) {
                Node *p1, *p2;
                if (ISCLASS(a->ty)) a = cx_temp(X, t, a);
                if (cx_cat(a) != CAT_NEW) { p1 = nd_new(C, N_DEREF, t, a->ty, ph_once(C, cx_addr(X, t, a), &again), NULL); p2 = nd_new(C, N_DEREF, t, a->ty, again, NULL); p1->cat = p2->cat = (uint8_t)cx_cat(a); }
                else { p1 = cx_retype(X, ph_once(C, cx_rval(X, a), &again), a->ty); p2 = cx_retype(X, again, a->ty); }
                a = p1; pl->v[i] = p2;
            }
            arg_put(X, av, a);
        }
        conv = cc_alloc(C, (size_t)(av->n + 1) * sizeof *conv);
        f = cx_overload(X, t, s, NULL, av->v, av->n, 0, conv);
        cx_use(X, t, f);
        p = cx_callfn(X, t, f, NULL, av->v, av->n, conv, 1);
    }
    isvoid = isvoid && f->param && f->param->next && xt_isptr(f->param->next->ty) && f->param->next->ty->base->kind == VOID;
    if (cookie) p = cx_addbytes(X, t, p, nd_int(C, t, C->base[LONG], cookie), ty_ptr(C, C->base[VOID]));
    p = ph_once(C, nd_cast(C, t, p, ty_ptr(C, ty)), &raw);
    obj = nd_new(C, N_DEREF, t, ty, raw, NULL);
    /* the objects */
    if (!count) init = cx_makevar(X, t, obj, ty, &vi, 0);
    else {
        int64_t given = 0;
        Node *at = raw, *left = nd_bin(C, t, O_MUL, cn, nd_int(C, t, C->base[ULONG], inner)), *z = NULL;
        if (vi.form == 3 || (vi.form == 2 && vi.a->n)) {
            Node *v = vi.form == 3 ? vi.v->a : NULL;
            if (vi.form == 2) cc_error(C, t, "values for an array belong in '{}'");
            if (vi.v->i == 1 && v->op == N_STR && ty->kind <= UCHAR) { given = v->ty->len; init = nd_new(C, N_ASSIGN, t, xt_plain(X, v->ty), nd_new(C, N_DEREF, t, xt_plain(X, v->ty), nd_cast(C, t, raw, ty_ptr(C, xt_plain(X, v->ty))), NULL), cx_retype(X, v, xt_plain(X, v->ty))); v = NULL; }
            else
            {
                Node **part = cc_alloc(C, (size_t)(vi.v->i + 1) * sizeof *part), **el = cc_alloc(C, (size_t)(vi.v->i + 1) * sizeof *el);
                for (; v; v = v->next, given++) { el[given] = nd_new(C, N_DEREF, t, ty, cx_addbytes(X, t, raw, nd_int(C, t, C->base[LONG], given * ty_size(C, t, ty)), raw->ty), NULL); part[given] = cx_initplace(X, t, el[given], ty, v, 0); }
                init = cx_parts(X, t, part, el, (int)given);
            }
            at = cx_addbytes(X, t, raw, nd_int(C, t, C->base[LONG], given * ty_size(C, t, ty)), raw->ty);
            left = nd_bin(C, t, O_MUL, nd_bin(C, t, O_SUB, cn, nd_int(C, t, C->base[ULONG], given)), nd_int(C, t, C->base[ULONG], inner));
        }
        if (!(given && nd_isconst(cn) && cn->i <= given)) {
            Decl *k = ISCLASS(e) ? cx_overload(X, t, cx_ctors(X, t, cx_class(e)), NULL, NULL, 0, 0, NULL) : NULL;
            if (k && fn_trivial(k)) k = NULL;
            if (vi.form && cx_hasmptr(e) && !(k && cx_class(e)->userdef)) z = cx_vecloop(X, t, nd_cast(C, t, at, ty_ptr(C, e)), left, e, NULL, 1);
            else if (vi.form && !(k && cx_class(e)->userdef)) z = cx_libcall(X, t, "memset", ty_ptr(C, C->base[VOID]), nd_cast(C, t, at, ty_ptr(C, C->base[VOID])), nd_int(C, t, C->base[INT], 0), nd_bin(C, t, O_MUL, left, nd_int(C, t, C->base[ULONG], ty_size(C, t, e))));
            if (z) { z->post = 1; z = nd_new(C, N_CAST, t, C->base[VOID], z, NULL); }
            if (k) z = cx_seq(X, t, z, cx_vecloop(X, t, nd_cast(C, t, at, ty_ptr(C, e)), left, e, k, 0));
            if (z && given) z = nd_ternary(C, t, nd_bin(C, t, O_GT, cn, nd_int(C, t, C->base[ULONG], given)), z, nd_cast(C, t, nd_int(C, t, C->base[INT], 0), C->base[VOID]));
            init = cx_seq(X, t, init, z);
        }
        if (cookie) init = cx_seq(X, t, nd_new(C, N_CAST, t, C->base[VOID], nd_new(C, N_ASSIGN, t, C->base[ULONG], nd_new(C, N_DEREF, t, C->base[ULONG], cx_addbytes(X, t, raw, nd_int(C, t, C->base[LONG], -8), ty_ptr(C, C->base[ULONG])), NULL), inner > 1 ? nd_bin(C, t, O_MUL, cn, nd_int(C, t, C->base[ULONG], inner)) : cn), NULL), init);
    }
    if (init) {
        if (init->ty->kind != VOID) init = nd_new(C, N_CAST, t, C->base[VOID], init, NULL);
        if (!isvoid && cx_throws(X, init)) { /* the memory goes back */
            Node *q = cookie ? cx_addbytes(X, t, raw, nd_int(C, t, C->base[LONG], -cookie), ty_ptr(C, C->base[VOID])) : raw, *d;
            if (pl->n) { /* by the operator delete with the same arguments, if there is one */
                DSet *s = cx_opset(X, ty, count ? "operator delete[]" : "operator delete", global);
                Decl *g = NULL;
                for (i = 0; i < s->n && !g; i++) if (s->v[i]->kind == D_FUNC && s->v[i]->param && f->param) {
                    Param *a, *b;
                    for (a = s->v[i]->param->next, b = f->param->next; a && b && xt_same(a->ty, b->ty); a = a->next, b = b->next) {}
                    if (!a && !b) g = s->v[i];
                }
                d = NULL;
                if (g) { Args *w = cc_alloc(C, sizeof *w); arg_put(X, w, nd_cast(C, t, q, ty_ptr(C, C->base[VOID]))); for (i = 0; i < pl->n; i++) arg_put(X, w, pl->v[i]); cx_use(X, t, g); d = cx_callfn(X, t, g, NULL, w->v, pl->n + 1, NULL, 1); }
            } else d = cx_delcall(X, t, q, ty, count != NULL, global);
            if (d) { init = nd_new(C, N_GUARD, t, C->base[VOID], init, d); }
        }
    }
    r = raw;
    if (count) r = cx_retype(X, r, ty_ptr(C, ty));
    if (cookie && fn_nothrow(X, f)) r = cx_retype(X, nd_ternary(C, t, nd_bin(C, t, O_NE, nd_cast(C, t, raw, C->base[ULONG]), nd_int(C, t, C->base[ULONG], cookie)), r, nd_new(C, N_ICONST, t, r->ty, NULL, NULL)), r->ty);
    if (init && !isvoid && fn_nothrow(X, f)) { /* it can say that there is none */
        n = nd_bin(C, t, O_NE, nd_cast(C, t, p, C->base[ULONG]), nd_int(C, t, C->base[ULONG], cookie));
        n = nd_ternary(C, t, n, init, nd_cast(C, t, nd_int(C, t, C->base[INT], 0), C->base[VOID]));
        n = nd_new(C, N_COMMA, t, r->ty, n, r);
    } else n = nd_new(C, N_COMMA, t, r->ty, p, init ? nd_new(C, N_COMMA, t, r->ty, init, r) : r);
    return n;
}

static Node *cx_delete(Cxx *X, Tok *t, int global) { /* after "delete" */
    XC;
    int array = 0;
    Node *p, *a, *r;
    Type *ty, *e;
    Decl *f;
    if (TK(X) == '[' && C->t[1].k == ']') { next(C); next(C); array = 1; }
    p = cx_unary(X);
    if (ISCLASS(p->ty)) { /* converted to a pointer */
        DSet *s = cx_convs(X, t, cx_class(p->ty));
        Type *to = NULL;
        int i;
        for (i = 0; i < s->n; i++) if (s->v[i]->kind == D_FUNC && xt_isptr(xt_noref(s->v[i]->ty->base))) to = xt_plain(X, xt_noref(s->v[i]->ty->base));
        if (!to) cc_error(C, t, "'%s' is not a pointer", xt_str(X, p->ty));
        p = cx_convert(X, t, p, to, "delete");
    } else p = cx_rval(X, p);
    if (!xt_isptr(p->ty) && p->ty->cx != XT_NULL) cc_error(C, t, "'%s' is not a pointer", xt_str(X, p->ty));
    if (p->ty->cx == XT_NULL) return nd_new(C, N_CAST, t, C->base[VOID], p, NULL);
    ty = xt_plain(X, p->ty->base);
    for (e = ty; e->kind == ARRAY; e = e->base) {}
    if (ISCLASS(e)) cx_complete(X, t, e);
    f = ISCLASS(e) && cx_class(e)->complete ? cx_dtor(X, t, e) : NULL;
    p = ph_once(C, nd_cast(C, t, p, ty_ptr(C, ty)), &a);
    if (array && ISCLASS(e) && cx_class(e)->complete && ar_cookie(X, t, e)) {
        int64_t cookie = ar_cookie(X, t, e);
        Node *n = nd_rval(C, nd_new(C, N_DEREF, t, C->base[ULONG], cx_addbytes(X, t, a, nd_int(C, t, C->base[LONG], -8), ty_ptr(C, C->base[ULONG])), NULL));
        r = f ? cx_vecloop(X, t, nd_cast(C, t, a, ty_ptr(C, e)), n, e, NULL, 0) : NULL;
        r = cx_seq(X, t, r, cx_delsized(X, t, cx_addbytes(X, t, a, nd_int(C, t, C->base[LONG], -cookie), ty_ptr(C, C->base[VOID])), ty, 1, global,
            nd_bin(C, t, O_ADD, nd_bin(C, t, O_MUL, n, nd_int(C, t, C->base[ULONG], ty_size(C, t, e))), nd_int(C, t, C->base[ULONG], cookie))));
    } else if (array) r = cx_delcall(X, t, a, ty, 1, global);
    else if (f && f->isvirtual && !cx_class(e)->isfinal) { /* its last destructor knows how */
        Type *fp = ty_ptr(C, f->ty), *tp = ty_ptr(C, fp);
        Node *v = nd_rval(C, nd_new(C, N_DEREF, t, tp, nd_cast(C, t, a, ty_ptr(C, tp)), NULL));
        v = nd_rval(C, nd_new(C, N_DEREF, t, fp, cx_addbytes(X, t, v, nd_int(C, t, C->base[LONG], (f->vslot + 1) * 8), tp), NULL));
        r = cx_finishcall(X, t, f->ty, f, v, nd_cast(C, t, a, a->ty), NULL, 0);
    } else {
        r = cx_delcall(X, t, a, ty, 0, global);
        if (f) { Node *d = cx_callfn(X, t, f, nd_new(C, N_DEREF, t, ty, a, NULL), NULL, 0, NULL, 1); if (cx_throws(X, d)) d = nd_new(C, N_GUARD, t, C->base[VOID], d, cx_delcall(X, t, a, ty, 0, global)); r = cx_seq(X, t, d, r); }
    }
    return nd_ternary(C, t, nd_bin(C, t, O_NE, nd_cast(C, t, p, C->base[ULONG]), nd_int(C, t, C->base[ULONG], 0)), r, nd_cast(C, t, nd_int(C, t, C->base[INT], 0), C->base[VOID]));
}

/* ---- questions about types ---- */

static Node *tr_val(Cxx *X, Tok *t, Type *ty) { /* a value of type ty that nobody looks at */
    XC;
    Node *n = nd_new(C, N_DEREF, t, xt_noref(ty), nd_new(C, N_ICONST, t, ty_ptr(C, xt_noref(ty)), NULL, NULL), NULL);
    n->cat = ty->cx == XT_LREF || (ISREF(ty) && ty->base->kind == FUNC) ? CAT_LVAL : CAT_XVAL;
    n->a->i = 16;
    n->dty = ty;
    return n;
}

typedef struct { int ok, trivial, nothrow; } Trait;

static Trait tr_make(Cxx *X, Tok *t, Type *ty, Type **a, int na) { /* T(a..) */
    Soft s;
    volatile Trait r = {0, 0, 0};
    Trait out;
    int un = X->uneval, nt = X->ntemps;
    X->uneval = un + 1;
    cx_soft(X, &s);
    if (!setjmp(s.j)) {
        Node *v[16], *n = NULL;
        Type *e = ty;
        int i;
        if (na > 16) na = 16;
        for (i = 0; i < na; i++) v[i] = tr_val(X, t, a[i]);
        if (ty->kind == VOID && !ty->cx) {}
        else if (ty->kind == FUNC || (ty->kind == ARRAY && ty->len < 0)) {}
        else if (ty->kind == ARRAY) {
            if (!na) { while (e->kind == ARRAY) e = e->base; r.ok = r.trivial = r.nothrow = 1; if (ISCLASS(e)) { Trait q = tr_make(X, t, e, NULL, 0); r.ok = q.ok; r.trivial = q.trivial; r.nothrow = q.nothrow; } }
        } else if (ISCLASS(ty)) {
            Decl *f, *d;
            Conv conv[17];
            cx_wantclass(X, t, ty);
            if (!cx_class(ty)->abstract) {
                f = cx_overload(X, t, cx_ctors(X, t, cx_class(ty)), NULL, v, na, CF_EXPLICIT, conv);
                if (!f->isdeleted && !f->access) {
                    d = cx_class(ty)->dtor;
                    r.ok = !d || (!d->isdeleted && !d->access);
                    r.trivial = r.ok && fn_trivial(f) && cx_class(ty)->trivdtor;
                    r.nothrow = r.ok && fn_nothrow(X, f) && (!d || fn_nothrow(X, d));
                    for (i = 0; i < na && r.nothrow; i++) if (conv[i].fn && !fn_nothrow(X, conv[i].fn)) r.nothrow = 0;
                }
            }
        } else if (ISREF(ty)) {
            if (na == 1) { n = cx_convflags(X, t, v[0], ty, "initialization", CF_EXPLICIT); r.ok = r.nothrow = 1; r.trivial = !cx_throws(X, n); r.nothrow = r.trivial; }
        } else if (!na) r.ok = r.trivial = r.nothrow = 1;
        else if (na == 1) { n = cx_convflags(X, t, v[0], xt_plain(X, ty), "initialization", CF_EXPLICIT); r.ok = 1; r.nothrow = !cx_throws(X, n); r.trivial = r.nothrow && !ISCLASS(v[0]->ty); }
        cx_hard(X, &s);
    } else cx_failed(X, &s);
    X->uneval = un; X->ntemps = nt;
    out.ok = r.ok; out.trivial = r.trivial; out.nothrow = r.nothrow;
    return out;
}

static Trait tr_assign(Cxx *X, Tok *t, Type *to, Type *from) {
    Soft s;
    volatile Trait r = {0, 0, 0};
    Trait out;
    int un = X->uneval, nt = X->ntemps;
    X->uneval = un + 1;
    cx_soft(X, &s);
    if (!setjmp(s.j)) {
        Node *a = tr_val(X, t, to), *b = tr_val(X, t, from), *n;
        if (!((to->kind == VOID && !to->cx) || (from->kind == VOID && !from->cx))) {
            if (!ISCLASS(a->ty) && a->cat != CAT_LVAL) cc_error(X->C, t, "not assignable");
            n = cx_assignop(X, t, a, b);
            r.ok = 1;
            if (ISCLASS(a->ty)) { Node *k = n; while (k->op == N_DEREF || k->op == N_CAST) k = k->a; if (k->op == N_CALL && k->x && ((Decl *)k->x)->access) cc_error(X->C, t, "not accessible"); }
            r.nothrow = !cx_throws(X, n);
            r.trivial = r.nothrow;
            if (ISCLASS(a->ty)) { Node *k = n; while (k->op == N_DEREF || k->op == N_CAST) k = k->a; r.trivial = k->op == N_CALL ? k->x && fn_trivial(k->x) : cx_class(a->ty)->trivassign; }
        }
        cx_hard(X, &s);
    } else cx_failed(X, &s);
    X->uneval = un; X->ntemps = nt;
    out.ok = r.ok; out.trivial = r.trivial; out.nothrow = r.nothrow;
    return out;
}

static int tr_convert(Cxx *X, Tok *t, Type *from, Type *to, int *nothrow) {
    XC;
    Soft s;
    volatile int r = 0, no = 0;
    int un = X->uneval, nt = X->ntemps;
    if (to->kind == VOID && !to->cx) { *nothrow = 1; return from->kind == VOID && !from->cx; }
    if ((from->kind == VOID && !from->cx) || to->kind == FUNC || to->kind == ARRAY) return 0;
    X->uneval = un + 1;
    cx_soft(X, &s);
    if (!setjmp(s.j)) {
        Node *n = cx_convflags(X, t, tr_val(X, t, from), ISREF(to) ? to : xt_plain(X, to), "conversion", 0);
        (void)C;
        r = 1; no = !cx_throws(X, n);
        cx_hard(X, &s);
    } else cx_failed(X, &s);
    X->uneval = un; X->ntemps = nt;
    *nothrow = no;
    return r;
}

static int tr_layout(Cxx *X, Class *c, Class **with) { /* standard layout; with: the class of the chain that has members */
    Decl *f;
    int i, access = -1;
    if (c->poly || c->hasvb) return 0;
    for (i = 0; i < c->nbase; i++) if (!tr_layout(X, c->base[i].cls->cls, with)) return 0;
    for (f = c->d->sc->first; f; f = f->next) if (f->kind == D_FIELD && !f->to) {
        Type *e = f->ty;
        Class *in = NULL;
        if (ISREF(e)) return 0;
        while (e->kind == ARRAY) e = e->base;
        if (ISCLASS(e) && !tr_layout(X, cx_class(e), &in)) return 0;
        if (access >= 0 && f->access != access) return 0;
        access = f->access;
        if (*with && *with != c) return 0;
        *with = c;
    }
    return 1;
}
static int64_t tr_bits(Cxx *X, Tok *t, Type *ty) { /* how many bits have a meaning; -1: equal values may have different bits */
    XC;
    if (ty->kind == ARRAY) { int64_t b = tr_bits(X, t, ty->base); return b < 0 ? b : b * ty->len; }
    if (ISCLASS(ty)) {
        Class *c = cx_class(ty);
        Decl *f;
        int64_t n = 0, b;
        int i;
        if (!c->trivcopy) return -1;
        for (i = 0; i < c->nbase; i++) { if (c->base[i].cls->cls->empty) continue; b = tr_bits(X, t, c->base[i].cls->ty); if (b < 0) return b; n += b; }
        for (f = c->d->sc->first; f; f = f->next) if (f->kind == D_FIELD && !f->to) { b = f->fld && f->fld->isbit ? f->fld->bits : ISREF(f->ty) ? 64 : tr_bits(X, t, f->ty); if (b < 0) return b; if (c->isunion && b != 8 * ty_size(C, t, ty)) return -1; n = c->isunion ? b : n + b; }
        return n;
    }
    if (xt_isfloat(ty)) return -1;
    return 8 * ty_size(C, t, ty);
}

typedef struct { Type *v[64]; int n; } Types;
static void tr_each(Cxx *X, void *p) { Types *a = p; if (a->n == 64) cc_error(X->C, X->C->t, "too many types"); a->v[a->n++] = cx_typeid(X); }

static const char *const tr_name[] = {
    "is_same", "is_same_as", "is_base_of", "is_class", "is_union", "is_enum", "is_empty", "is_polymorphic", "is_abstract", "is_final", "is_aggregate", "is_pod", "is_trivial",
    "is_trivially_copyable", "is_standard_layout", "is_literal_type", "is_constructible", "is_trivially_constructible", "is_nothrow_constructible", "is_assignable",
    "is_trivially_assignable", "is_nothrow_assignable", "is_convertible", "is_convertible_to", "is_nothrow_convertible", "is_destructible", "is_trivially_destructible", "is_nothrow_destructible",
    "has_trivial_destructor", "has_virtual_destructor", "has_unique_object_representations", "has_trivial_constructor", "has_trivial_copy", "has_trivial_assign", "has_nothrow_constructor", "has_nothrow_copy", "has_nothrow_assign",
    "is_array", "is_bounded_array", "is_unbounded_array", "is_reference", "is_lvalue_reference", "is_rvalue_reference", "is_function", "is_object", "is_pointer", "is_member_pointer", "is_member_object_pointer", "is_member_function_pointer",
    "is_scoped_enum", "is_const", "is_volatile", "is_void", "is_integral", "is_floating_point", "is_arithmetic", "is_scalar", "is_fundamental", "is_compound", "is_signed", "is_unsigned", "array_rank"};

static Node *cx_trait(Cxx *X, Tok *t) { /* t is its name, "(" is next; NULL if there is no such question */
    XC;
    enum { SAME, SAMEAS, BASEOF, CLASS_, UNION_, ENUM_, EMPTY, POLY, ABSTRACT, FINAL, AGGR, POD, TRIVIAL, TCOPY, STDLAY, LITERAL, CTOR, TCTOR, NCTOR, ASG, TASG, NASG, CONV, CONVTO, NCONV, DTOR, TDTOR, NDTOR, HTDTOR, HVDTOR, UNIQUE, HTCTOR, HTCOPY, HTASG, HNCTOR, HNCOPY, HNASG,
        ARR, BARR, UARR, REF, LREF, RREF, FUN, OBJ, PTRQ, MPTR, MOBJ, MFUN, SCOPED, CONSTQ, VOLQ, VOIDQ, INTEG, FLOATQ, ARITH, SCALAR, FUND, COMP, SIGNEDQ, UNSQ, RANK };
    const char *s = t->id->s + 2;
    int k, r = 0, cls, na = X->noangle;
    Types a;
    Type *ty, *e;
    Class *c;
    for (k = 0; k < (int)(sizeof tr_name / sizeof *tr_name) && strcmp(tr_name[k], s); k++) {}
    if (k == (int)(sizeof tr_name / sizeof *tr_name)) return NULL;
    C->t = t + 2;
    X->noangle = 0;
    a.n = 0;
    while (TK(X) != ')') { Tok *end = tok_arg(X, C->t, 0); if (end[-1].k == T_ELLIPSIS) cx_each(X, end - 1, tr_each, &a); else tr_each(X, &a); if (!accept(C, ',')) break; }
    expect(C, ')');
    X->noangle = na;
    if (k == RANK) { int n = 0; if (!a.n) cc_error(C, t, "expected a type"); for (e = a.v[0]; e->kind == ARRAY; e = e->base) n++; return nd_int(C, t, C->base[ULONG], n); }
    if (a.n < 1 || (a.n < 2 && (k <= BASEOF || (k >= ASG && k <= NCONV)))) cc_error(C, t, "'%s' needs more types", t->id->s);
    ty = a.v[0];
    if (k > BASEOF && k < ARR) cx_complete(X, t, ty);
    for (e = ty; e->kind == ARRAY; e = e->base) {}
    if (k > BASEOF && k < ARR && ISCLASS(e)) cx_complete(X, t, e);
    c = ISCLASS(ty) ? cx_class(ty) : NULL;
    cls = c != NULL;
    if (cls && k >= EMPTY && k <= HNASG && k != CONV && k != CONVTO && k != NCONV && k != UNION_ && !c->complete && !c->busy) cc_error(C, t, "'%s' is not complete", xt_str(X, ty));
    switch (k) {
    case SAME: case SAMEAS: r = xt_same(ty, a.v[1]); break;
    case BASEOF: { Type *d = a.v[1]; if (ISCLASS(ty) && ISCLASS(d)) { if (ty->rec == d->rec) r = !cx_class(ty)->isunion; else { cx_complete(X, t, d); if (!cx_class(d)->complete && !cx_class(d)->busy) cc_error(C, t, "'%s' is not complete", xt_str(X, d)); r = cx_isbase(X, ty, d); } } break; }
    case CLASS_: r = cls && !c->isunion; break;
    case UNION_: r = cls && c->isunion; break;
    case ENUM_: r = ISENUM(ty); break;
    case EMPTY: r = cls && !c->isunion && c->empty; break;
    case POLY: r = cls && c->poly; break;
    case ABSTRACT: r = cls && c->abstract; break;
    case FINAL: r = cls && c->isfinal; break;
    case AGGR: r = ty->kind == ARRAY || (cls && c->aggr); break;
    case POD: case TRIVIAL: case TCOPY: case STDLAY: case LITERAL: {
        Class *w = NULL, *q = ISCLASS(e) ? cx_class(e) : NULL;
        int lay = q ? tr_layout(X, q, &w) : !ISREF(e) && e->kind != FUNC && !(e->kind == VOID && !e->cx), triv = q ? q->tcopy : lay;
        int dflt = q ? tr_make(X, t, e, NULL, 0).trivial : lay;
        r = k == STDLAY ? lay : k == TCOPY ? triv : k == TRIVIAL ? triv && dflt : k == POD ? lay && triv && dflt : ISREF(e) || e->kind == VOID || (q ? q->trivdtor : lay);
        break;
    }
    case CTOR: r = tr_make(X, t, ty, a.v + 1, a.n - 1).ok; if (r && a.n > 1 && e->kind == ARRAY) r = 0; break;
    case TCTOR: r = tr_make(X, t, ty, a.v + 1, a.n - 1).trivial; break;
    case NCTOR: r = tr_make(X, t, ty, a.v + 1, a.n - 1).nothrow; break;
    case ASG: r = tr_assign(X, t, ty, a.v[1]).ok; break;
    case TASG: r = tr_assign(X, t, ty, a.v[1]).trivial; break;
    case NASG: r = tr_assign(X, t, ty, a.v[1]).nothrow; break;
    case CONV: case CONVTO: { int no; r = tr_convert(X, t, ty, a.v[1], &no); break; }
    case NCONV: { int no = 0; r = tr_convert(X, t, ty, a.v[1], &no) && no; break; }
    case DTOR: case TDTOR: case NDTOR: case HTDTOR:
        if (ISREF(ty)) r = 1;
        else if (ty->kind == FUNC || (ty->kind == VOID && !ty->cx) || (ty->kind == ARRAY && ty->len < 0)) r = 0;
        else if (!ISCLASS(e)) r = 1;
        else { Decl *d = cx_class(e)->dtor; r = !d || (!d->isdeleted && !d->access); if (r && (k == TDTOR || k == HTDTOR)) r = cx_class(e)->trivdtor; if (r && k == NDTOR) r = !d || fn_nothrow(X, d); }
        break;
    case HVDTOR: r = cls && c->dtor && c->dtor->isvirtual; break;
    case UNIQUE: r = (ISCLASS(e) || (!ISREF(ty) && xt_isscalar(e))) && ty_size(C, t, ty) * 8 == tr_bits(X, t, ty); break;
    case HTCTOR: r = tr_make(X, t, ty, NULL, 0).trivial; break;
    case HNCTOR: r = tr_make(X, t, ty, NULL, 0).nothrow; break;
    case HTCOPY: case HNCOPY: { Type *q = xt_ref(X, xt_qual(X, ty, Q_CONST), 0); Trait w = tr_make(X, t, ty, &q, 1); r = k == HTCOPY ? w.trivial : w.nothrow; break; }
    case HTASG: case HNASG: { Trait w = tr_assign(X, t, xt_ref(X, ty, 0), xt_ref(X, xt_qual(X, ty, Q_CONST), 0)); r = k == HTASG ? w.trivial : w.nothrow; break; }
    case ARR: r = ty->kind == ARRAY; break;
    case BARR: r = ty->kind == ARRAY && ty->len >= 0; break;
    case UARR: r = ty->kind == ARRAY && ty->len < 0; break;
    case REF: r = ISREF(ty); break;
    case LREF: r = ty->cx == XT_LREF; break;
    case RREF: r = ty->cx == XT_RREF; break;
    case FUN: r = ty->kind == FUNC; break;
    case OBJ: r = !ISREF(ty) && ty->kind != FUNC && !(ty->kind == VOID && !ty->cx); break;
    case PTRQ: r = xt_isptr(ty); break;
    case MPTR: r = ty->cx == XT_MPTR || ty->cx == XT_MFN; break;
    case MOBJ: r = ty->cx == XT_MPTR; break;
    case MFUN: r = ty->cx == XT_MFN; break;
    case SCOPED: r = ISENUM(ty) && ((Decl *)ty->x)->scoped; break;
    case CONSTQ: r = !ISREF(ty) && (ty->kind == ARRAY ? e->q | ty->q : ty->q) & Q_CONST; break;
    case VOLQ: r = !ISREF(ty) && (ty->kind == ARRAY ? e->q | ty->q : ty->q) & Q_VOLATILE; break;
    case VOIDQ: r = ty->kind == VOID && !ty->cx; break;
    case INTEG: r = xt_isint(ty); break;
    case FLOATQ: r = xt_isfloat(ty); break;
    case ARITH: r = xt_isint(ty) || xt_isfloat(ty); break;
    case SCALAR: r = !ISREF(ty) && !(ty->kind == VOID && !ty->cx) && xt_isscalar(ty); break;
    case FUND: case COMP: r = xt_isint(ty) || xt_isfloat(ty) || (ty->kind == VOID && !ty->cx) || ty->cx == XT_NULL; if (k == COMP) r = !r; break;
    case SIGNEDQ: r = xt_isfloat(ty) || (xt_isint(ty) && !ty_isuns(ty->kind) && ty->kind != BOOL); break;
    case UNSQ: r = xt_isint(ty) && (ty_isuns(ty->kind) || ty->kind == BOOL); break;
    }
    return nd_int(C, t, C->base[BOOL], r != 0);
}

/* ---- offsetof ---- */

static int64_t of_ptr(Cxx *X, Tok *t, const Node *n);
static int64_t of_place(Cxx *X, Tok *t, const Node *n) {
    if (n->op == N_MEMBER) return of_place(X, t, n->a) + n->i;
    if (n->op == N_DEREF) return of_ptr(X, t, n->a);
    cc_error(X->C, t, "this offset is not a constant");
}
static int64_t of_ptr(Cxx *X, Tok *t, const Node *n) {
    if (n->op == N_ICONST) return n->i;
    if (n->op == N_ADDR) return of_place(X, t, n->a);
    if (n->op == N_CAST) return of_ptr(X, t, n->a);
    if (n->op == N_PADD && nd_isconst(n->b)) return of_ptr(X, t, n->a) + n->b->i * n->i;
    cc_error(X->C, t, "this offset is not a constant");
}
static Node *cx_offsetof(Cxx *X, Tok *t) {
    XC;
    Type *ty;
    Node *n;
    int na = X->noangle;
    next(C);
    expect(C, '(');
    X->noangle = 0;
    ty = cx_typeid(X);
    cx_complete(X, t, ty);
    expect(C, ',');
    n = tr_val(X, t, ty_ptr(C, ty));
    n = nd_new(C, N_DEREF, t, ty, nd_new(C, N_ICONST, t, ty_ptr(C, ty), NULL, NULL), NULL);
    n->cat = CAT_LVAL;
    n = cx_member(X, t, n, 0);
    for (;;) {
        if (accept(C, '.')) n = cx_member(X, t, n, 0);
        else if (accept(C, '[')) { int64_t i = cx_constval(X, t, cx_expr(X), C->base[LONG]); expect(C, ']'); if (n->ty->kind != ARRAY) cc_error(C, t, "'%s' is not an array", xt_str(X, n->ty)); n = cx_arrayelem(X, t, n, i); }
        else break;
    }
    expect(C, ')');
    X->noangle = na;
    return nd_int(C, t, C->base[ULONG], of_place(X, t, n));
}

/* ---- auto [a, b] = .. ---- */

static Type *bi_std(Cxx *X, Tok *t, const char *name, TArgs a) { /* std::name<a>, or NULL */
    Decl *d = look_one(look_in(X, X->std, cc_id(X->C, name), 0));
    return d && d->kind == D_TMPL ? cx_tid(X, t, d, a) : NULL;
}

static Node *cx_binding(Cxx *X, Tok *t, Specs *s, Node ***out) {
    XC;
    Ident *id[64];
    Tok *at[64];
    Decl *b[64], *v;
    int n = 0, i, ref = 0, count = 0, direct, stat = !out || s->st & (ST_STATIC | ST_TLS); /* stat: there is one, which stays */
    Vinit vi;
    Type *ty = s->ty, *e;
    Node *obj;
    TArgs ta = {0};
    TArg one;
    if (!cx_hasauto(ty)) cc_error(C, t, "'[a, b]' needs 'auto'");
    if (TK(X) == '&') ref = 1; else if (TK(X) == T_LAND) ref = 2;
    if (ref) next(C);
    expect(C, '[');
    for (;;) {
        if (n == 64) cc_error(C, t, "too many names");
        if (TK(X) != T_ID || KW(X)) cc_error(C, C->t, "expected a name");
        at[n] = C->t; id[n++] = C->t->id;
        next(C);
        { Attr a = {0}; cx_attrs(X, &a, NULL); }
        if (!accept(C, ',')) break;
    }
    expect(C, ']');
    direct = TK(X) != '=';
    if (X->rets) { memset(&vi, 0, sizeof vi); vi.form = 1; vi.v = X->rets; }
    else { cx_parseinit(X, &vi); expect(C, ';'); }
    if (vi.form == 2) { if (vi.a->n != 1) cc_error(C, t, "'[a, b]' needs one value"); vi.v = vi.a->v[0]; vi.form = 1; }
    if (vi.form == 3 && vi.v->i == 1) { vi.v = vi.v->a; vi.form = 1; }
    if (vi.form != 1) cc_error(C, t, "'[a, b]' needs a value");
    v = d_new(X, D_VAR, cc_id(C, ""), t, ref ? xt_ref(X, ty, ref == 2) : ty);
    if (stat) { char name[32]; snprintf(name, sizeof name, ".parts%d", ++X->nstat); v->id = cc_id(C, name); v->isstatic = 1; v->isconstexpr = s->isconstexpr; if (s->isconstexpr) v->ty = xt_qual(X, v->ty, Q_CONST); }
    if (stat && out) cx_localno(X, v);
    sc_add(X, X->sc, v);
    if (stat) {
        if (!ref && vi.v->op != X_SET && vi.v->op != X_LIST && vi.v->ty->kind == ARRAY) { /* a copy of the array */
            Node *l = nd_new(C, X_LIST, t, C->base[VOID], NULL, NULL), **e1 = &l->a;
            for (i = 0; i < vi.v->ty->len; i++) { *e1 = cx_arrayelem(X, t, vi.v, i); e1 = &(*e1)->next; }
            l->i = vi.v->ty->len;
            v->ty = xt_qual(X, xt_plain(X, vi.v->ty), ty->q);
            vi.form = 3; vi.v = l;
        }
        if (s->st & ST_TLS) { v->sym = sym_new(C, SY_VAR, NULL, v->ty); v->sym->istls = v->sym->isglobal = 1; v->sym->asmname = cx_mangle(X, v, 0); v->sym->cxd = v; }
        if (!out) cx_globalvar(X, t, v, &vi);
        else { Node *make; v->isstatic = 0; v->isinline = X->fn->isinline || X->fn->from != NULL; v->used = 1; make = cx_vardata(X, t, v, &vi); if (make) st_put(out, cx_guarded(X, t, v, make, 1)); }
    } else { Node *keep = X->rets; X->rets = NULL;
    if (!ref && vi.v->op != X_SET && vi.v->op != X_LIST && vi.v->ty->kind == ARRAY) { /* a copy of the array */
        Node *place;
        Sym *sy;
        int from = X->ntemps;
        v->ty = xt_qual(X, xt_plain(X, vi.v->ty), ty->q);
        sy = v->sym = sym_new(C, SY_VAR, t, v->ty);
        sy->cxd = v; sy->addrtaken = 1;
        place = nd_new(C, N_VAR, t, v->ty, NULL, NULL); place->sym = sy;
        st_put(out, st_decl(X, t, sy, 1));
        st_put(out, cx_stmtof(X, t, cx_copyelems(X, t, cx_retype(X, place, xt_plain(X, v->ty)), vi.v, xt_plain(X, v->ty), cx_cat(vi.v) != CAT_LVAL, direct ? 3 : 2), from));
        if (cx_dtor(X, t, v->ty)) { sy->dtor = cx_destroy(X, t, cx_retype(X, place, xt_plain(X, v->ty)), 1); sy->outer = X->live; X->live = sy; st_put(out, st_decl(X, t, sy, 2)); }
    } else st_put(out, cx_localmake(X, t, v, &vi));
    X->rets = keep; }
    obj = cx_varnode(X, t, v);
    e = obj->ty;
    for (i = 0; i < n; i++) { b[i] = d_new(X, D_VAR, id[i], at[i], NULL); }
#define ALIAS(i, node) do { Node *n_ = (node); if (n_->bits || stat) { b[i]->kind = D_CONST; if (n_->cat != CAT_LVAL) { Node *c_ = NEW(C, Node); *c_ = *n_; c_->cat = CAT_LVAL; n_ = c_; } b[i]->val = n_; b[i]->ty = n_->ty; sc_add(X, X->sc, b[i]); } else { Vinit q_; memset(&q_, 0, sizeof q_); q_.form = 1; q_.v = n_; b[i]->ty = xt_ref(X, n_->ty, 0); b[i]->bty = n_->dty && !ISREF(n_->dty) ? n_->ty : n_->dty ? n_->dty : n_->ty; sc_add(X, X->sc, b[i]); st_put(out, cx_localmake(X, at[i], b[i], &q_)); } } while (0)
    if (e->kind == ARRAY) {
        if (e->len != n) cc_error(C, t, "%d names for an array of %d", n, (int)e->len);
        for (i = 0; i < n; i++) { Node *k = cx_arrayelem(X, t, obj, i); k->cat = CAT_LVAL; ALIAS(i, k); }
        return NULL;
    }
    if (!ISCLASS(e)) cc_error(C, t, "'%s' has no parts", xt_str(X, e));
    cx_wantclass(X, t, e);
    memset(&one, 0, sizeof one);
    one.kind = TA_TYPE; one.ty = e;
    ta_push(X, &ta, one);
    { /* like std::tuple? */
        Type *sz = bi_std(X, t, "tuple_size", ta);
        Decl *val = NULL;
        if (sz) { Soft so; volatile int ok = 0; cx_soft(X, &so); if (!setjmp(so.j)) { cx_complete(X, t, sz); ok = 1; cx_hard(X, &so); } else cx_failed(X, &so); if (ok && cx_class(sz)->complete) val = look_one(look_in(X, cx_class(sz)->d->sc, cc_id(C, "value"), 0)); }
        if (val) {
            Decl *mem = NULL;
            DSet *g = look_in(X, cx_class(e)->d->sc, cc_id(C, "get"), 0);
            count = (int)cx_constval(X, t, cx_declnode(X, t, val), C->base[LONG]);
            if (count != n) cc_error(C, t, "%d names for a value of %d parts", n, count);
            for (i = 0; i < g->n; i++) if (g->v[i]->kind == D_TMPL && g->v[i]->t->par && g->v[i]->t->par->kind == TA_VAL) mem = g->v[i];
            for (i = 0; i < n; i++) {
                TArgs el = {0}, ix = {0};
                TArg k;
                Type *et;
                Decl *q;
                Args *a = cc_alloc(C, sizeof *a);
                Node *x = obj, *r;
                Vinit w;
                const int before = X->ntemps + 1;
                memset(&k, 0, sizeof k);
                k.kind = TA_VAL; k.v = i; k.ty = C->base[ULONG];
                ta_push(X, &el, k); ta_push(X, &el, one);
                ta_push(X, &ix, k);
                et = bi_std(X, t, "tuple_element", el);
                if (!et) cc_error(C, t, "std::tuple_element is missing");
                cx_complete(X, t, et);
                q = look_one(look_in(X, cx_class(et)->d->sc, cc_id(C, "type"), 1));
                if (!q || q->kind != D_TYPE) cc_error(C, t, "'%s' has no type", xt_str(X, et));
                if (v->ty->cx != XT_LREF) { x = cx_retype(X, x, x->ty); if (x == obj) { x = NEW(C, Node); *x = *obj; } x->cat = CAT_XVAL; }
                a->n = 0;
                if (mem) { DSet *m = NEW(C, DSet); *m = *g; m->args = ix; m->targs = 1; r = cx_callset(X, t, m, x, 0, a); }
                else {
                    DSet *m = set_new(X, cc_id(C, "get"));
                    X->mark++;
                    adl_type(X, m, m->id, e, 0);
                    m->args = ix; m->targs = 1;
                    a->n = 0; arg_put(X, a, x);
                    r = cx_callset(X, t, m, NULL, 0, a);
                }
                if (stat) { /* asked again each time: std::get has no other effect */
                    if (cx_cat(r) == CAT_NEW) cc_error(C, t, "static 'auto [..]' is not supported if get<> returns no reference");
                    x = NEW(C, Node); *x = *r; x->cat = CAT_LVAL;
                    b[i]->kind = D_CONST; b[i]->val = x; b[i]->ty = r->ty; x->dty = q->ty;
                    sc_add(X, X->sc, b[i]);
                    continue;
                }
                memset(&w, 0, sizeof w); w.form = 1; w.v = r; w.from = before;
                b[i]->ty = xt_ref(X, q->ty, cx_cat(r) != CAT_LVAL);
                b[i]->bty = q->ty;
                sc_add(X, X->sc, b[i]);
                st_put(out, cx_localmake(X, at[i], b[i], &w));
            }
            return NULL;
        }
    }
    { /* the members */
        Class *c = cx_class(e);
        Decl *f;
        for (;;) { int has = 0; Class *up = NULL; for (f = c->d->sc->first; f; f = f->next) has |= f->kind == D_FIELD; if (has) break; for (i = 0; i < c->nbase; i++) if (!c->base[i].cls->cls->empty) up = c->base[i].cls->cls; if (!up) break; c = up; }
        if (c->ty->rec != e->rec) obj = cx_tobase(X, t, obj, c->ty);
        for (f = c->d->sc->first; f; f = f->next) if (f->kind == D_FIELD && !f->to && f->id) count++;
        if (count != n) cc_error(C, t, "%d names for a class with %d members", n, count);
        for (i = 0, f = c->d->sc->first; f; f = f->next) if (f->kind == D_FIELD && !f->to && f->id) { Node *k = cx_fieldnode(X, t, obj, f); if (!k->bits) { Node *q = NEW(C, Node); *q = *k; q->cat = CAT_LVAL; k = q; } ALIAS(i, k); if (b[i]->kind == D_VAR && ISREF(f->ty)) b[i]->bty = f->ty; i++; }
    }
#undef ALIAS
    return NULL;
}

/* ---- functions of the compiler ---- */

static int px_cxdep(CC *C) { Cxx *X = C->cx; Tok *t = C->t, *e = cx_skip(X, t); if (!tok_dep(X, t + 1, e - 1)) return 0; C->t = e; return 1; }
static Node *px_cxassign(CC *C) { return cx_rval(C->cx, cx_assign(C->cx)); }
static Type *pd_cxtypename(CC *C) { return cx_typeid(C->cx); }

static Node *ph_builtin_cx(Cxx *X, Tok *t) { /* its name was read */
    XC;
    static const struct { const char *name; uint8_t ret; } lib[] = { /* 1: void *, 2: int, 3: size_t, 4: char * */
        {"memcpy", 1}, {"memmove", 1}, {"memset", 1}, {"memchr", 1}, {"memcmp", 2}, {"strlen", 3}, {"strcmp", 2}, {"strncmp", 2}, {"strchr", 4}, {"strrchr", 4}, {"strstr", 4}, {"strcpy", 4}, {"strncpy", 4}, {"malloc", 1}, {"abort", 0}, {"free", 0}, {"wcslen", 3}, {"wmemcpy", 1}, {"printf", 2}, {"puts", 2}, {"exit", 0}};
    const char *s = t->id->s;
    int i;
    Node *n;
    int na = X->noangle;
    if (TK(X) != '(' || strncmp(s, "__", 2)) cc_error(C, t, "'%s' is not declared", s);
    X->noangle = 0;
    if (t->id->sym && t->id->sym->kind == SY_FUNC && t->id->sym->prelude) { /* those that are written in C, see host_lib.c */
        Sym *f = t->id->sym;
        Args *a = cc_alloc(C, sizeof *a);
        const Field *p = f->ty->params;
        Node **e;
        int k;
        next(C);
        cx_args(X, a, ')');
        X->noangle = na;
        n = nd_new(C, N_CALL, t, f->ty->base, NULL, NULL);
        n->b = nd_new(C, N_FUNC, t, ty_ptr(C, f->ty), NULL, NULL);
        n->b->sym = n->sym = f;
        n->cty = f->ty;
        n->post = 1;
        for (e = &n->a, k = 0; k < a->n; k++, p = p ? p->next : NULL) {
            Node *q = NEW(C, Node);
            if (!p && !f->ty->variadic) cc_error(C, t, "too many arguments");
            *q = *(p ? cx_convert(X, t, a->v[k], p->ty, "argument") : cx_vararg(X, t, a->v[k]));
            q->next = NULL; *e = q; e = &q->next;
        }
        if (p) cc_error(C, t, "too few arguments");
        if (n->a && !n->a->next && n->a->op == N_ICONST) return ph_foldbits(C, t, n);
        return n;
    }
    if (!strncmp(s, "__atomic_", 9) || !strncmp(s, "__sync_", 7)) s += 2;
    else if (!strncmp(s, "__builtin_", 10)) s += 10;
    else cc_error(C, t, "'%s' is not declared", s);
    for (i = 0; i < (int)(sizeof lib / sizeof *lib); i++) if (!strcmp(lib[i].name, s)) {
        DSet *set = look_in(X, X->global, cc_id(C, s), 0);
        Args *a = cc_alloc(C, sizeof *a);
        Type *ret = lib[i].ret == 1 ? ty_ptr(C, C->base[VOID]) : lib[i].ret == 2 ? C->base[INT] : lib[i].ret == 3 ? C->base[ULONG] : lib[i].ret == 4 ? ty_ptr(C, C->base[CHAR]) : C->base[VOID];
        Node **e;
        int k;
        (void)set;
        next(C);
        cx_args(X, a, ')');
        X->noangle = na;
        n = cx_libcall(X, t, s, ret, NULL, NULL, NULL);
        for (e = &n->a, k = 0; k < a->n; k++) { Node *q = NEW(C, Node), *v = cx_vararg(X, t, a->v[k]); if (!strncmp(s, "mem", 3) && k == 2) v = nd_cast(C, t, v, C->base[ULONG]); if (!strcmp(s, "memset") && k == 1) v = nd_cast(C, t, v, C->base[INT]); *q = *v; q->next = NULL; *e = q; e = &q->next; }
        n->post = 1;
        return n;
    }
    if (!strcmp(s, "convertvector")) {
        Type *ty;
        next(C);
        n = cx_rval(X, cx_assign(X)); expect(C, ','); ty = xt_plain(X, cx_typeid(X)); expect(C, ')');
        X->noangle = na;
        if (ty->kind != VEC || n->ty->kind != VEC || ty->len != n->ty->len) cc_error(C, t, "these are not two vectors of the same length");
        return nd_new(C, N_CONVERT, t, ty, n, NULL);
    }
    if (!strcmp(s, "shufflevector")) {
        Node *m = nd_new(C, N_VECLIT, t, NULL, NULL, NULL), **e = &m->a, *v[3], *a, *b;
        int k = 0;
        next(C);
        a = cx_rval(X, cx_assign(X)); expect(C, ','); b = cx_rval(X, cx_assign(X));
        while (accept(C, ',')) { ph_lane(C, t, &e, a->ty, cx_constval(X, C->t, cx_assign(X), C->base[LONG])); k++; }
        expect(C, ')');
        X->noangle = na;
        return ph_shufflevector(C, t, a, b, m, k, v);
    }
    if (s[0] == 'c') { /* functions of complex numbers, as <complex> uses them */
        static const char *const f[] = {"cabs", "carg", "cproj", "cexp", "clog", "csqrt", "cpow", "csin", "ccos", "ctan", "casin", "cacos", "catan", "csinh", "ccosh", "ctanh", "casinh", "cacosh", "catanh"};
        for (i = 0; i < (int)(sizeof f / sizeof *f); i++) {
            size_t l = strlen(f[i]);
            Type *real, *ty;
            Args *a;
            if (strncmp(s, f[i], l) || !(!s[l] || ((s[l] == 'f' || s[l] == 'l') && !s[l + 1]))) continue;
            real = C->base[s[l] == 'f' ? FLOAT : s[l] == 'l' ? LDBL : DOUBLE];
            ty = ty_new(C, CPLX, real);
            a = cc_alloc(C, sizeof *a);
            next(C);
            cx_args(X, a, ')');
            X->noangle = na;
            if (a->n != 1 + (i == 6)) cc_error(C, t, "wrong number of arguments");
            n = cx_libcall(X, t, s, i < 2 ? real : ty, cx_convert(X, t, a->v[0], ty, "argument"), i == 6 ? cx_convert(X, t, a->v[1], ty, "argument") : NULL, NULL);
            n->post = 1;
            return n;
        }
    }
    n = ph_builtin(C, t, s);
    X->noangle = na;
    return n;
}
