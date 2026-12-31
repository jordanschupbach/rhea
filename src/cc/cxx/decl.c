/* Declarations: variables, namespaces, and the file as a whole. */

typedef struct Vinit { int form; Node *v; Args *a; int from /* the temporary objects before it, + 1 */; } Vinit; /* form: 0 none, 1 "= v", 2 "(a)", 3 "{..}" */

static void cx_parseinit(Cxx *X, Vinit *i) {
    XC;
    memset(i, 0, sizeof *i);
    i->from = X->ntemps + 1;
    if (accept(C, '=')) { i->form = 1; i->v = TK(X) == '{' ? cx_list(X) : cx_assign(X); }
    else if (accept(C, '(')) { i->form = 2; i->a = cc_alloc(C, sizeof *i->a); cx_args(X, i->a, ')'); }
    else if (TK(X) == '{') { i->form = 3; i->v = cx_list(X); }
}

static Type *cx_autotype(Cxx *X, Tok *t, Type *decl, Node *v) {
    XC;
    Type *d = xt_noref(decl), *r;
    if (decl->cx == XT_AUTO && decl->len) return v->op == X_SET ? C->base[VOID] : v->dty ? v->dty : cx_exprtype(X, v); /* decltype(auto) */
    if (decl->cx == XT_AUTO && decl->x) { Node *a[1]; a[0] = v; return cx_ctad(X, t, decl->x, a, 1, 0)->ty; }
    if (v->op == X_LIST) { /* std::initializer_list */
        Decl *il = look_one(look_in(X, X->std, cc_id(C, "initializer_list"), 0));
        TArgs a = {0};
        TArg e;
        if (!il || il->kind != D_TMPL) cc_error(C, t, "'auto' from a list needs <initializer_list>");
        if (!v->i) cc_error(C, t, "'auto' cannot be made from an empty list");
        memset(&e, 0, sizeof e);
        e.kind = TA_TYPE; e.ty = cx_autotype(X, t, X->t_auto, v->a);
        ta_push(X, &a, e);
        return cx_tid(X, t, il, a);
    }
    if (v->op == X_SET) { DSet *s = v->x; if (s->n != 1 || s->v[0]->kind != D_FUNC) cc_error(C, t, "this function name has several meanings"); v = cx_setnode(X, t, v, C->base[VOID]); }
    if (d->cx == XT_AUTO) {
        if (d->x) { Node *a[1]; a[0] = v; r = cx_ctad(X, t, d->x, a, 1, 0)->ty; }
        else if (decl->cx == XT_RREF && !d->q) return xt_ref(X, v->ty, cx_cat(v) != CAT_LVAL); /* auto && */
        else if (ISREF(decl)) return xt_ref(X, xt_qual(X, v->ty, d->q), decl->cx == XT_RREF);
        else r = xt_decay(X, v->ty);
        if (r->kind == VOID && !r->cx) cc_error(C, t, "a variable cannot be void");
        r = xt_qual(X, r, d->q);
        return ISREF(decl) ? xt_ref(X, r, decl->cx == XT_RREF) : r;
    }
    if (xt_isptr(d) || d->kind == ARRAY) { /* auto * */
        Type *p = xt_plain(X, xt_decay(X, v->ty)), *b, *q;
        Node k;
        if (!xt_isptr(p)) cc_error(C, t, "'%s' does not fit '%s'", xt_str(X, v->ty), xt_str(X, decl));
        memset(&k, 0, sizeof k);
        k.op = N_DEREF; k.ty = p->base; k.cat = CAT_LVAL;
        b = d->base;
        if (b->cx == XT_AUTO) q = xt_qual(X, p->base, b->q); else q = cx_autotype(X, t, b, &k);
        q = xt_qual(X, ty_ptr(C, q), d->q);
        return ISREF(decl) ? xt_ref(X, q, decl->cx == XT_RREF) : q;
    }
    cc_error(C, t, "this use of 'auto' is not supported");
    return NULL;
}
static int cx_hasauto(const Type *t) { for (; t; t = t->base) { if (t->cx == XT_AUTO) return 1; if (t->kind == FUNC) return 0; } return 0; }

static Type *cx_vartype(Cxx *X, Tok *t, Type *ty, Vinit *i) { /* the type of a variable once its value is known */
    XC;
    if (cx_hasauto(ty)) {
        Type *a = xt_noref(ty);
        if (a->cx == XT_AUTO && a->x) { /* std::vector v{1, 2} */
            Args *l = i->a;
            Type *r;
            if (i->form == 1 || i->form == 3) { l = cc_alloc(C, sizeof *l); if (i->v->op == X_LIST) { Node *k; for (k = i->v->a; k; k = k->next) arg_put(X, l, k); } else arg_put(X, l, i->v); }
            r = cx_ctad(X, t, a->x, l ? l->v : NULL, l ? l->n : 0, i->v && i->v->op == X_LIST ? CF_LIST : 0)->ty;
            r = xt_qual(X, r, a->q);
            return ISREF(ty) ? xt_ref(X, r, ty->cx == XT_RREF) : r;
        }
        if (!i->form) cc_error(C, t, "'auto' needs a value");
        if (i->form == 3) { if (i->v->i != 1) cc_error(C, t, "'auto' needs one value"); return cx_autotype(X, t, ty, i->v->a); }
        if (i->form == 2) { if (i->a->n != 1) cc_error(C, t, "'auto' needs one value"); return cx_autotype(X, t, ty, i->a->v[0]); }
        return cx_autotype(X, t, ty, i->v);
    }
    if (ty->kind == ARRAY && ty->len < 0 && !ty->vsize && i->form) { /* counted */
        Node *v = i->v;
        Type *n = NEW(C, Type);
        *n = *ty;
        if (v && v->op == X_LIST && v->i == 1 && v->a->op == N_STR && ty->base->kind != PTR) v = v->a;
        if (v && v->op == N_STR) n->len = v->ty->len;
        else if (v && v->op == X_LIST) {
            if (ag_isagg(X, ty->base) && v->a && !ag_direct(X, v->a, ty->base)) { /* the braces of the elements are left out */
                Items it;
                Node *place = nd_new(C, N_DEREF, t, ty->base, nd_new(C, N_ICONST, t, ty_ptr(C, ty->base), NULL, NULL), NULL);
                int nt = X->ntemps;
                it.next = v->a; n->len = 0;
                while (it.next) { Node *was = it.next; ag_init(X, t, place, ty->base, &it, 0); n->len++; if (it.next == was) cc_error(C, t, "this list does not fit '%s'", xt_str(X, ty)); }
                X->ntemps = nt;
            } else n->len = v->i;
        } else cc_error(C, t, "an array needs a list of values");
        return n;
    }
    return ty;
}

/* What makes a variable at place: an expression, or NULL if nothing has to be done. For numbers and references: the value. */
static Node *cx_makevar(Cxx *X, Tok *t, Node *place, Type *ty, Vinit *i, int asvalue) {
    XC;
    if (ISCLASS(ty)) {
        Node *v;
        cx_wantclass(X, t, ty);
        if (!i->form) return cx_defaultinit(X, t, place, ty, 0);
        if (i->form == 1) v = i->v->op == X_LIST ? cx_listinit(X, t, i->v, xt_plain(X, ty), 0) : cx_convflags(X, t, i->v, xt_plain(X, ty), "initialization", 0);
        else if (i->form == 3) v = cx_listinit(X, t, i->v, xt_plain(X, ty), CF_EXPLICIT);
        else v = cx_construct(X, t, xt_plain(X, ty), i->a->v, i->a->n, CF_EXPLICIT);
        return cx_objat(X, t, cx_addr(X, t, place), v);
    }
    if (ty->kind == ARRAY) {
        if (!i->form) return cx_defaultinit(X, t, place, ty, 0);
        if (i->form == 2) { if (i->a->n) cc_error(C, t, "an array needs a list of values"); return cx_defaultinit(X, t, place, ty, 1); }
        return cx_initplace(X, t, place, ty, i->v, 0);
    }
    {
        Node *v;
        if (!i->form) { if (ISREF(ty)) cc_error(C, t, "a reference needs a value"); return NULL; }
        if (i->form == 2) { if (i->a->n > 1) cc_error(C, t, "too many values"); v = i->a->n ? i->a->v[0] : cx_zeroed(X, t, ty); }
        else v = i->v;
        if (v->op == X_LIST && !ISREF(ty)) v = cx_listinit(X, t, v, xt_plain(X, ty), 0);
        v = cx_convflags(X, t, v, ISREF(ty) ? ty : xt_plain(X, ty), "initialization", i->form == 1 ? 0 : CF_EXPLICIT);
        if (asvalue || ISREF(ty)) return v;
        return nd_new(C, N_ASSIGN, t, v->ty, cx_retype(X, place, v->ty), v);
    }
}


static int cx_constvar(Cxx *X, Decl *d) { return d->isconstexpr || (d->ty->q & Q_CONST && !(d->ty->q & Q_VOLATILE) && (xt_isint(d->ty) || ISENUM(d->ty))) || (ISREF(d->ty) && (void *)X != NULL); }

static Sym *cx_extend(Cxx *X, Node *n, int from) { /* the temporary object n (see cx_tempnode) lives as long as the reference */
    int i;
    if (!n || n->op != N_OBJ) return NULL;
    for (i = from; i < X->ntemps; i++) if (X->temps[i] == n->sym) { for (X->ntemps--; i < X->ntemps; i++) X->temps[i] = X->temps[i + 1]; return n->sym; }
    return NULL;
}

static int cx_extendall(Cxx *X, Tok *t, int from, Sym ***keptp, Node ***e) { /* those in X->keep: declares them. The caller registers their destructors with cx_extended */
    int j, n = 0, nk = X->nkeep;
    Sym **kept = cc_alloc(X->C, (size_t)(nk + 1) * sizeof *kept);
    X->nkeep = 0;
    for (j = 0; j < nk; j++) if ((kept[n] = cx_extend(X, X->keep[j], from)) != NULL) {
        Sym *f = kept[n]->flag;
        if (f) { Node *v = nd_new(X->C, N_VAR, t, f->ty, NULL, NULL); v->sym = f; st_put(e, st_decl(X, t, f, 0)); }
        st_put(e, st_decl(X, t, kept[n++], 1));
    }
    *keptp = kept;
    return n;
}
static void cx_extended(Cxx *X, Tok *t, Sym **kept, int n, Node ***e) {
    XC;
    int j;
    for (j = 0; j < n; j++) {
        Sym *f = kept[j]->flag;
        if (f && kept[j]->dtor) { Node *v = nd_new(C, N_VAR, t, f->ty, NULL, NULL), *d = kept[j]->dtor; v->sym = f; kept[j]->dtor = nd_new(C, N_COND, t, C->base[VOID], d->ty->kind == VOID ? d : nd_new(C, N_CAST, t, C->base[VOID], d, NULL), nd_new(C, N_CAST, t, C->base[VOID], nd_int(C, t, C->base[INT], 0), NULL)); kept[j]->dtor->c = nd_cond(C, t, v); }
        st_put(e, st_decl(X, t, kept[j], 2)); kept[j]->outer = X->live; X->live = kept[j];
    }
}

/* A variable on the stack: the statements that make it. */
static Sym *cx_localsym(Cxx *X, Tok *t, Decl *d, Type *ty) { /* its own initial value may have used it already */
    if (!d->sym) return d->sym = sym_new(X->C, SY_VAR, t, ty);
    d->sym->ty = ty;
    return d->sym;
}
static int cx_isresult(Cxx *X, Decl *d, const Type *ty) { /* is this variable made where the result of the function belongs? */
    if (X->rvvar == d) return 1;
    if (!(X->rvname && d->id == X->rvname && X->retp && !X->rvvar && ISCLASS(ty) && ISCLASS(X->retty) && ty->rec == X->retty->rec && !d->isparam && !d->sym)) return 0;
    X->rvvar = d;
    d->sym = X->retp;
    d->sym->fwd = d->sym;
    return 1;
}
static Node *cx_localmake1(Cxx *X, Tok *t, Decl *d, Vinit *i) {
    XC;
    Node *first = NULL, **e = &first, *v, *place;
    Type *ty;
    Sym *s, **kept;
    int from = i->from ? i->from - 1 : X->ntemps, nk;
    ty = d->ty = cx_vartype(X, t, d->ty, i);
    if (ty->kind == VOID && !ty->cx) cc_error(C, t, "a variable cannot be void");
    if (!ISREF(ty)) cx_complete(X, t, ty);
    if (ty->kind == ARRAY && ty->vsize) {
        s = d->sym = sym_new(C, SY_VAR, t, ty);
        s->cxd = d; s->isvla = 1; C->fn->hasvla = 1; s->addrtaken = 1;
        if (i->form || cx_dtor(X, t, ty)) cc_error(C, t, "an array of variable size cannot have initial values");
        C->vlasp = s;
        st_put(&e, st_decl(X, t, s, 0));
        return first;
    }
    ty_size(C, t, ty);
    if (cx_isresult(X, d, ty)) {
        place = cx_varnode(X, t, d);
        v = cx_makevar(X, t, place, ty, i, 0);
        st_put(&e, cx_stmtof(X, t, v, from));
        st_put(&e, cx_ehonly(X, t, cx_retype(X, place, xt_plain(X, ty)), ty));
        return first;
    }
    s = cx_localsym(X, t, d, ty);
    s->cxd = d;
    if (d->align) { Type *q = NEW(C, Type); *q = *ty; q->align = d->align; s->ty = q; }
    if (ISREF(ty) || (xt_isscalar(ty) && ty->cx != XT_MFN)) {
        v = cx_makevar(X, t, NULL, ty, i, 1);
        if (v) {
            X->nkeep = 0;
            if (ISREF(ty)) cx_keeptemp(X, t, v, 0);
            nk = cx_extendall(X, t, from, &kept, &e);
            if (cx_constvar(X, d)) d->val = v;
            v = cx_cleanup(X, t, v, from);
            s->init = NEW(C, Init);
            s->init->ty = xt_plain(X, ty); s->init->n = v;
            s->hasinit = 1;
            if ((d->isconstexpr || (cx_constvar(X, d) && ty_isint(ty) && !nd_isconst(v) && cx_isconst(X, d->val))) && !ISREF(ty)) {
                CVal k;
                if (!cx_isconst(X, d->val)) cc_error(C, t, "the value of '%s' is not a constant", d_str(X, d));
                if (ty_isint(ty) && !ty_is128(ty) && cx_eval(X, d->val, &k) && !k.mem && !k.sym && !k.glob) { s->init->n = nd_new(C, N_ICONST, t, s->init->ty, NULL, NULL); s->init->n->i = wrap(ty->kind, k.i); }
            }
            st_put(&e, st_decl(X, t, s, 0));
            cx_extended(X, t, kept, nk, &e);
        } else st_put(&e, st_decl(X, t, s, 0));
        return first;
    }
    s->addrtaken = 1;
    place = nd_new(C, N_VAR, t, ty, NULL, NULL);
    place->sym = s;
    st_put(&e, st_decl(X, t, s, 1));
    X->nkeep = 0; X->keeping = 1 + (ISCLASS(ty) && cx_initlist(X, xt_plain(X, ty), NULL));
    v = cx_makevar(X, t, place, ty, i, 0);
    X->keeping = 0;
    nk = cx_extendall(X, t, from, &kept, &e);
    if (d->isconstexpr) { d->val = v ? v : cx_zeroed(X, t, ty); }
    st_put(&e, cx_stmtof(X, t, v, from));
    cx_extended(X, t, kept, nk, &e);
    if (cx_dtor(X, t, ty)) {
        s->dtor = cx_destroy(X, t, cx_retype(X, place, xt_plain(X, ty)), 1);
        s->outer = X->live; X->live = s;
        st_put(&e, st_decl(X, t, s, 2));
    }
    return first;
}

static Node *cx_localmake(Cxx *X, Tok *t, Decl *d, Vinit *i) {
    XC;
    Node *r = cx_localmake1(X, t, d, i), **e = &r, *a;
    if (d->cleanup) { /* the function of the attribute, before the destructor */
        while (*e) e = &(*e)->next;
        Conv conv[2];
        Sym *s = d->sym;
        Decl *f;
        a = cx_addr(X, t, cx_varnode(X, t, d));
        f = cx_overload(X, d->cleanup, look_up(X, d->cleanup->id, 0), NULL, &a, 1, 0, conv);
        a = nd_new(C, N_CAST, t, C->base[VOID], cx_callfn(X, t, f, NULL, &a, 1, conv, 1), NULL);
        s->addrtaken = 1;
        if (s->dtor) s->dtor = cx_seq(X, t, a, s->dtor);
        else { s->dtor = a; s->outer = X->live; X->live = s; st_put(&e, st_decl(X, t, s, 2)); }
    }
    return r;
}

static Node *cx_localvar(Cxx *X, Tok *t, Decl *d, Node *init, int hasinit, int flags) {
    Vinit i;
    (void)flags;
    memset(&i, 0, sizeof i);
    i.form = hasinit; i.v = init;
    if (init && init->op == X_LIST) i.form = 3;
    sc_add(X, X->sc, d);
    return cx_localmake(X, t, d, &i);
}

/* ---- variables outside of functions, and static ones ---- */

static Node *cx_libcall(Cxx *X, Tok *t, const char *name, Type *ret, Node *a, Node *b, Node *c) { /* a function of the C++ library with C linkage */
    XC;
    Sym *s;
    Node *n, *v[3];
    Ident *id = cc_id(C, name);
    int i;
    for (s = C->funcs; s; s = s->next) if ((s->asmname ? s->asmname : s->name->s) == id->s || !strcmp(s->asmname ? s->asmname : s->name->s, name)) break;
    if (!s) {
        Type *ty = ty_new(C, FUNC, ret);
        s = sym_new(C, SY_FUNC, NULL, ty);
        s->name = id; s->prelude = 0; s->external = 1;
        *C->funcend = s; C->funcend = &s->next;
    }
    n = nd_new(C, N_CALL, t, ret, NULL, NULL);
    n->b = nd_new(C, N_FUNC, t, ty_ptr(C, s->ty), NULL, NULL);
    n->b->sym = n->sym = s;
    n->cty = s->ty;
    v[0] = a; v[1] = b; v[2] = c;
    { Node **e = &n->a; for (i = 0; i < 3; i++) if (v[i]) { Node *k = NEW(C, Node); *k = *v[i]; k->next = NULL; *e = k; e = &k->next; } }
    return n;
}

static Node *cx_atexit(Cxx *X, Tok *t, Decl *d, Node *place) { /* its destructor is called at the end of the program */
    XC;
    Decl *f = cx_dtor(X, t, d->ty);
    Node *fn, *obj, *dso;
    Sym *h;
    if (!f) return NULL;
    if (d->ty->kind == ARRAY) { /* a function that destroys all elements */
        Type *ty = ty_new(C, FUNC, C->base[VOID]);
        Field *p = NEW(C, Field);
        Sym *s, *q;
        Node *b;
        p->ty = ty_ptr(C, C->base[VOID]);
        ty->params = p;
        s = sym_new(C, SY_FUNC, NULL, ty);
        { char name[40]; snprintf(name, sizeof name, "__rh_atexit%d", ++X->nstat); s->name = cc_id(C, name); }
        s->prelude = 0; s->isstatic = 1; s->tok = t;
        q = s->params = sym_new(C, SY_VAR, NULL, p->ty); q->isparam = 1;
        b = nd_new(C, S_EXPR, t, NULL, cx_destroy(X, t, place, 1), NULL);
        s->body = nd_new(C, S_BLOCK, t, NULL, b, NULL);
        *C->funcend = s; C->funcend = &s->next;
        fn = nd_new(C, N_FUNC, t, ty_ptr(C, ty), NULL, NULL); fn->sym = s;
        obj = nd_new(C, N_ICONST, t, ty_ptr(C, C->base[VOID]), NULL, NULL);
    } else { fn = cx_rval(X, cx_fnnode(X, t, f)); obj = cx_addr(X, t, place); }
    for (h = C->externs; h; h = h->next) if (!strcmp(h->name->s, "__dso_handle")) break;
    if (!h) { h = sym_new(C, SY_VAR, NULL, ty_ptr(C, C->base[VOID])); h->name = cc_id(C, "__dso_handle"); h->isglobal = h->isextern = h->hidden = 1; h->prelude = 0; h->next = C->externs; C->externs = h; }
    dso = nd_new(C, N_VAR, t, h->ty, NULL, NULL); dso->sym = h;
    return cx_libcall(X, t, d->sym && d->sym->istls ? "__cxa_thread_atexit" : "__cxa_atexit", C->base[INT], nd_cast(C, t, fn, ty_ptr(C, C->base[VOID])), nd_cast(C, t, obj, ty_ptr(C, C->base[VOID])), nd_cast(C, t, nd_addr(C, t, dso), ty_ptr(C, C->base[VOID])));
}

static void cx_varsym(Cxx *X, Tok *t, Decl *d) { /* the symbol of a variable with a place of its own */
    XC;
    Sym *s = d->sym;
    if (!s) { s = d->sym = sym_new(C, SY_VAR, NULL, d->ty); s->tok = t; }
    s->cxd = d;
    s->isglobal = 1;
    s->prelude = 0;
    s->ty = d->ty;
    s->name = d->id ? d->id : cc_id(C, "");
    s->asmname = cx_mangle(X, d, 0);
    s->isstatic = (uint8_t)d_internal(X, d);
    s->hidden = d->hidden;
    s->section = d->section;
    if (d->weak || (!s->isstatic && (d->isinline || (!d->expl && (d->from || (d->in && d->in->kind == SC_CLASS && fn_intmpl(d))))))) s->weak = 1;
    if (!s->external) { s->external = 1; s->next = C->externs; C->externs = s; }
}

static Node *cx_guardedby(Cxx *X, Tok *t, const char *guard, const Sym *of, Node *what, int threads) { /* only the first time; the guard is like the symbol of */
    XC;
    Sym *g = sym_new(C, SY_VAR, NULL, C->base[LONG]);
    Node *v, *byte, *acq, *n, *b;
    Type *cp = ty_ptr(C, C->base[CHAR]);
    g->asmname = guard; g->tok = t; g->isglobal = g->external = 1; g->prelude = 0; g->isstatic = of->isstatic; g->weak = of->kind == SY_FUNC ? 0 : of->weak; g->istls = of->istls;
    g->next = C->externs; C->externs = g;
    ph_define(C, g);
    v = nd_new(C, N_VAR, t, g->ty, NULL, NULL); v->sym = g;
    byte = nd_new(C, N_DEREF, t, C->base[CHAR], nd_cast(C, t, nd_addr(C, t, v), cp), NULL);
    acq = nd_lnot(C, t, nd_rval(C, byte));
    b = what->op == S_BLOCK ? what : nd_new(C, S_EXPR, t, NULL, what, NULL);
    if (!threads || g->istls) {
        Node *set = nd_new(C, S_EXPR, t, NULL, nd_new(C, N_ASSIGN, t, C->base[CHAR], byte, nd_int(C, t, C->base[CHAR], 1)), NULL);
        set->next = b;
        n = nd_new(C, S_IF, t, NULL, acq, nd_new(C, S_BLOCK, t, NULL, set, NULL));
        return n;
    }
    b->next = nd_new(C, S_EXPR, t, NULL, cx_libcall(X, t, "__cxa_guard_release", C->base[VOID], nd_cast(C, t, nd_addr(C, t, v), ty_ptr(C, C->base[VOID])), NULL, NULL), NULL);
    { /* if it throws, the next one tries again */
        Node *ab = st_decl(X, t, sym_new(C, SY_VAR, NULL, C->base[INT]), 0);
        ab->sym->dtor = cx_libcall(X, t, "__cxa_guard_abort", C->base[VOID], nd_cast(C, t, nd_addr(C, t, v), ty_ptr(C, C->base[VOID])), NULL, NULL);
        ab->sym->access = 1; ab->sym->tok = t;
        ab->next = b; b = ab;
    }
    n = nd_new(C, S_IF, t, NULL, nd_cond(C, t, cx_libcall(X, t, "__cxa_guard_acquire", C->base[INT], nd_cast(C, t, nd_addr(C, t, v), ty_ptr(C, C->base[VOID])), NULL, NULL)), nd_new(C, S_BLOCK, t, NULL, b, NULL));
    return nd_new(C, S_IF, t, NULL, acq, n);
}

static Node *cx_guarded(Cxx *X, Tok *t, Decl *d, Node *what, int threads) {
    Buf b = {0};
    const char *name = cx_mangle(X, d, 0);
    buf_f(&b, "_ZGV%s", !strncmp(name, "_Z", 2) ? name + 2 : name);
    name = cc_strn(X->C, b.p, b.n);
    free(b.p);
    return cx_guardedby(X, t, name, d->sym, what, threads);
}

/* Gives a variable its data: constant, or by code. Returns that code, for static variables of functions. */
static Node *cx_tostatic(Cxx *X, Tok *t, Node *n) { /* the temporary object n becomes a variable that stays; returns what makes it */
    XC;
    Sym *s = n->sym;
    Node *var = nd_new(C, N_VAR, t, n->ty, NULL, NULL), *r = n->op == N_OBJ ? n->a : NULL, *next = n->next, *ex;
    char name[32];
    Global *g;
    Decl d;
    var->sym = s;
    if (n->op == N_COMPLIT && s->init) { r = nd_new(C, N_ASSIGN, t, xt_plain(X, n->ty), cx_retype(X, var, xt_plain(X, n->ty)), s->init->n); s->init = NULL; s->hasinit = 0; }
    if (r && r->ty->kind != VOID) r = nd_new(C, N_CAST, t, C->base[VOID], r, NULL);
    snprintf(name, sizeof name, ".Lref%d", ++X->nstat);
    s->isglobal = s->isstatic = 1; s->outer = NULL; s->dtor = NULL;
    s->asmname = cc_strn(C, name, strlen(name));
    s->global = glob_new(C, ty_size(C, t, n->ty) ? ty_size(C, t, n->ty) : 1, ty_align(C, t, n->ty));
    g = &C->glob[s->global - 1];
    g->name = s->asmname; g->fn = s; g->def = g->isstatic = 1;
    memset(&d, 0, sizeof d);
    d.ty = xt_plain(X, n->ty);
    ex = cx_atexit(X, t, &d, cx_retype(X, var, d.ty));
    if (ex) r = cx_seq(X, t, r, nd_new(C, N_CAST, t, C->base[VOID], ex, NULL));
    *n = *var; n->next = next; n->cat = CAT_LVAL;
    return r;
}

static Node *cx_vardata(Cxx *X, Tok *t, Decl *d, Vinit *i) {
    XC;
    Node *place, *v, *ex = NULL;
    Sym *s;
    Node **kept;
    int from = i->from ? i->from - 1 : X->ntemps, value, j, nk, stay = 0;
    if (d->defined) cc_error(C, t, "'%s' is defined twice", d_str(X, d));
    d->defined = 1;
    d->ty = cx_vartype(X, t, d->ty, i);
    if (!ISREF(d->ty)) cx_complete(X, t, d->ty);
    if (d->sym) d->sym->ty = d->ty;
    cx_varsym(X, t, d);
    s = d->sym;
    if (d->ty->kind == VOID && !d->ty->cx) cc_error(C, t, "a variable cannot be void");
    if (d->align) { Type *q = NEW(C, Type); *q = *s->ty; q->align = d->align; s->ty = q; }
    s->hasinit = 1;
    ph_define(C, s);
    C->glob[s->global - 1].weak = s->weak;
    place = nd_new(C, N_VAR, t, s->ty, NULL, NULL);
    place->sym = s; place->x = d;
    value = !ISCLASS(d->ty) && d->ty->kind != ARRAY;
    X->nkeep = 0; X->keeping = ISREF(d->ty) ? 0 : 1 + (ISCLASS(d->ty) && cx_initlist(X, xt_plain(X, d->ty), NULL));
    v = cx_makevar(X, t, place, d->ty, i, value);
    if (!v && cx_hasmptr(d->ty)) v = value ? cx_zeroed(X, t, d->ty) : cx_zeroat(X, t, place, d->ty);
    X->keeping = 0;
    if (v && ISREF(d->ty)) cx_keeptemp(X, t, v, 0);
    nk = X->nkeep; X->nkeep = 0;
    kept = cc_alloc(C, (size_t)(nk + 1) * sizeof *kept);
    if (nk) memcpy(kept, X->keep, (size_t)nk * sizeof *kept);
    for (j = 0; j < nk; j++) if (kept[j]->sym->flag) cc_error(C, t, "a static reference to one of two temporary objects is not supported");
    for (j = 0; j < nk; j++) { cx_extend(X, kept[j], from); if (cx_dtor(X, t, kept[j]->ty)) stay = 1; } /* the objects that it is bound to stay */
    if (v && (cx_constvar(X, d) || d->isconstexpr)) d->val = v;
    if (!v && d->isconstexpr) d->val = cx_zeroed(X, t, d->ty);
    if (v) {
        if (!stay && X->ntemps == from && cx_constdata(X, s, v, value)) {
            CVal k;
            if (value && d->val && !ISREF(d->ty) && (xt_isint(d->ty) || ISENUM(d->ty) || d->ty->kind == FLOAT || d->ty->kind == DOUBLE) && !ty_is128(d->ty) && !(d->ty->q & Q_VOLATILE) && cx_eval(X, d->val, &k) && !k.mem && !k.sym && !k.glob) { /* the name stands for this number: see nd_rval */
                Init *in = NEW(C, Init);
                Type *p = xt_plain(X, d->ty);
                in->ty = p;
                in->n = ty_isflo(p) ? nd_flo(C, t, p, k.f) : nd_new(C, N_ICONST, t, p, NULL, NULL);
                if (ty_isint(p)) in->n->i = wrap(p->kind, k.i);
                s->init = in;
            }
            v = NULL;
        }
        else {
            Node *made = NULL;
            for (j = 0; j < nk; j++) made = cx_seq(X, t, made, cx_tostatic(X, t, kept[j]));
            if (made && value) v = nd_new(C, N_COMMA, t, v->ty, made, v); else v = cx_seq(X, t, made, v);
            Type *e = d->ty;
            if (d->isconstexpr) cc_error(C, t, "the value of '%s' is not a constant", d_str(X, d));
            while (e->kind == ARRAY) e = e->base;
            memset(C->glob[s->global - 1].data, 0, (size_t)C->glob[s->global - 1].size); C->glob[s->global - 1].nrel = 0;
            C->glob[s->global - 1].readonly = 0;
            if (value) v = nd_new(C, N_ASSIGN, t, xt_plain(X, s->ty), cx_retype(X, place, xt_plain(X, s->ty)), v);
            v = cx_cleanup(X, t, v, from);
            if (v->ty->kind != VOID) v = nd_new(C, N_CAST, t, C->base[VOID], ISCLASS(v->ty) || v->ty->kind == ARRAY ? cx_addr(X, t, cx_temp(X, t, v)) : v, NULL);
        }
    }
    { Type *e = d->ty; Decl *m; while (e->kind == ARRAY) e = e->base; if (ISCLASS(e)) for (m = cx_class(e)->d->sc->first; m; m = m->next) if (m->kind == D_FIELD && m->implicit) C->glob[s->global - 1].readonly = 0; } /* mutable members */
    ex = cx_atexit(X, t, d, cx_retype(X, place, xt_plain(X, d->ty)));
    if (ex) { C->glob[s->global - 1].readonly = 0; v = cx_seq(X, t, v, nd_new(C, N_CAST, t, C->base[VOID], ex, NULL)); }
    return v;
}

static Sym *cx_plainfn(Cxx *X, Tok *t, const char *name, Type *ret, Node *body) { /* a function without parameters; body may come later */
    XC;
    Sym *s = sym_new(C, SY_FUNC, NULL, ty_new(C, FUNC, ret));
    s->name = cc_id(C, name); s->asmname = s->name->s; s->tok = t; s->prelude = 0;
    if (body) s->body = nd_new(C, S_BLOCK, t, NULL, body, NULL);
    *C->funcend = s; C->funcend = &s->next;
    return s;
}
static Node *cx_plaincall(Cxx *X, Tok *t, Sym *s) {
    XC;
    Node *n = nd_new(C, N_CALL, t, s->ty->base, NULL, NULL);
    n->b = nd_new(C, N_FUNC, t, ty_ptr(C, s->ty), NULL, NULL);
    n->b->sym = n->sym = s; n->cty = s->ty;
    return n;
}
static const char *cx_tlsname(Cxx *X, Decl *d, const char *what) { /* _ZTH: makes the variable, _ZTW: gives its address */
    Buf b = {0};
    const char *name = cx_mangle(X, d, 0), *s;
    buf_f(&b, "%s%s", what, !strncmp(name, "_Z", 2) ? name + 2 : name);
    s = cc_strn(X->C, b.p, b.n);
    free(b.p);
    return s;
}

static Node *cx_tlsuse(Cxx *X, Tok *t, Decl *d) { /* the variable, after its value was calculated in this thread; d->sym is known */
    XC;
    Node *n;
    if (!d->tlswrap) {
        Type *ty = ty_ptr(C, d->sym->ty);
        d->tlswrap = cx_plainfn(X, t, cx_tlsname(X, d, "_ZTW"), ty, NULL);
        d->tlswrap->external = 1;
        if (d_internal(X, d)) d->tlswrap->isstatic = 1; else d->tlswrap->weak = 2;
        GROW(X->tls, X->ntls, X->ctls);
        X->tls[X->ntls++] = d;
    }
    n = nd_new(C, N_DEREF, t, d->sym->ty, cx_plaincall(X, t, d->tlswrap), NULL);
    n->cat = CAT_LVAL;
    return n;
}

static void cx_tlsfinish(Cxx *X) { /* the functions that thread_local variables need */
    XC;
    int i;
    Tok *t = C->t;
    if (X->tlsfn) { /* calculates those of the file, once in each thread */
        X->tlsfn->istls = 1;
        X->tlsfn->body = nd_new(C, S_BLOCK, t, NULL, cx_guardedby(X, t, "__tls_guard", X->tlsfn, nd_new(C, S_BLOCK, t, NULL, X->tlsinits, NULL), 0), NULL);
        X->tlsfn->istls = 0;
    }
    for (i = 0; i < X->ntls; i++) {
        Decl *d = X->tls[i];
        Node *v = nd_new(C, N_VAR, t, d->sym->ty, NULL, NULL), *b, *call = NULL;
        Sym *h = d->tlsinit;
        v->sym = d->sym;
        b = nd_new(C, S_RETURN, t, NULL, nd_addr(C, t, v), NULL);
        if (h) call = nd_new(C, S_EXPR, t, NULL, cx_plaincall(X, t, h), NULL);
        else if (!d->defined) { /* in another file, which may have nothing to calculate */
            Node *f;
            h = cx_plainfn(X, t, cx_tlsname(X, d, "_ZTH"), C->base[VOID], NULL);
            h->external = h->weak = 1;
            f = nd_new(C, N_FUNC, t, ty_ptr(C, h->ty), NULL, NULL); f->sym = h;
            call = nd_new(C, S_IF, t, NULL, nd_cond(C, t, f), nd_new(C, S_EXPR, t, NULL, cx_plaincall(X, t, h), NULL));
        }
        if (call) { call->next = b; b = call; }
        d->tlswrap->body = nd_new(C, S_BLOCK, t, NULL, b, NULL);
    }
}

static void cx_globalvar(Cxx *X, Tok *t, Decl *d, Vinit *i) { /* one that is made when the program starts */
    XC;
    Node *v = cx_vardata(X, t, d, i), *n, ***e;
    if (!v) return;
    n = d->sym->weak ? cx_guarded(X, t, d, v, 0) : nd_new(C, S_EXPR, t, NULL, v, NULL);
    if (d->sym->istls) {
        if (d->sym->weak) d->tlsinit = cx_plainfn(X, t, cx_tlsname(X, d, "_ZTH"), C->base[VOID], n); /* it is made alone */
        else {
            if (!X->tlsfn) { X->tlsfn = cx_plainfn(X, t, "__tls_init", C->base[VOID], NULL); X->tlsfn->isstatic = X->tlsfn->external = 1; }
            *X->tlsend = n; X->tlsend = &n->next;
            d->tlsinit = X->tlsfn;
            if (!d_internal(X, d)) cx_plainfn(X, t, cx_tlsname(X, d, "_ZTH"), C->base[VOID], nd_new(C, S_EXPR, t, NULL, cx_plaincall(X, t, X->tlsfn), NULL))->external = 1;
        }
        if (d->sym->weak) { d->tlsinit->external = 1; d->tlsinit->weak = 2; }
        return;
    }
    e = &X->initend;
    **e = n;
    *e = &n->next;
}

static void vt_home(Cxx *X, Decl *f);

static void cx_varuse(Cxx *X, Tok *t, Decl *d) { /* static members of templates and variable templates are made when they are used */
    XC;
    Tok *save = C->t;
    Scope *sc = X->sc;
    Decl *cls = X->cls, *fn = X->fn;
    Cxx was = *X;
    Vinit i;
    if (d->used || d->busy) return;
    d->used = 1;
    if (!d->defined && (!d->init || !d->isinline) && d->in && d->in->kind == SC_CLASS) cx_defineinst(X, d);
    if (d->defined || (!d->init && !(d->isinline && d->in && d->in->kind == SC_CLASS) && !d->reach)) { if (!d->defined && d->sym) { cx_varsym(X, t, d); d->sym->isextern = 1; } return; }
    d->busy = 1;
    X->cls = d->in && d->in->kind == SC_CLASS ? d->in->d : NULL;
    X->sc = d->bodysc ? d->bodysc : d->in;
    X->fn = NULL; X->thisp = NULL; X->lam = NULL; X->temps = NULL; X->ntemps = X->ctemps = 0; X->uneval = 0; X->noangle = 0; X->dep = 0;
    memset(&i, 0, sizeof i);
    if (d->ready) i = *d->ready;
    else if (d->init) { C->t = d->init; cx_parseinit(X, &i); }
    cx_globalvar(X, d->tok ? d->tok : t, d, &i);
    if (d->in && d->in->kind == SC_CLASS && !d->isinline && !d->reach && d->sym && d->sym->global) { C->glob[d->sym->global - 1].def = 0; d->sym->defined = 0; } /* "static const int n = 3;" in a class only says what it is */
    free(X->temps);
    X->temps = was.temps; X->ntemps = was.ntemps; X->ctemps = was.ctemps; X->thisp = was.thisp; X->lam = was.lam; X->uneval = was.uneval; X->noangle = was.noangle; X->dep = was.dep;
    C->t = save; X->sc = sc; X->cls = cls; X->fn = fn;
    d->busy = 0;
}

static Decl *cx_declstatic(Cxx *X, Scope *sc, Specs *s, Dcl *d) { /* a static member */
    XC;
    Decl *v = d_new(X, D_VAR, d->n.id, d->tok, d->ty);
    if (s->isconstexpr) { v->ty = xt_qual(X, v->ty, Q_CONST); v->isconstexpr = v->isinline = 1; }
    if (s->st & ST_INLINE) v->isinline = 1;
    v->isstatic = 1;
    v->align = s->a.align;
    v->cleanup = s->a.cleanup;
    v->in = sc;
    if (s->st & ST_TLS) { v->sym = sym_new(C, SY_VAR, NULL, v->ty); v->sym->istls = v->sym->isglobal = 1; v->sym->asmname = cx_mangle(X, v, 0); }
    sc_add(X, sc, v);
    v->bodysc = sc;
    if (sc->d && sc->d->from) v->from = NULL;
    if (TK(X) == '=' || TK(X) == '{') {
        v->init = C->t;
        C->t = TK(X) == '{' ? cx_skip(X, C->t) : tok_arg(X, C->t + 1, 0);
        if (cx_hasauto(v->ty)) { Tok *save = C->t; Vinit i; C->t = v->init; cx_parseinit(X, &i); v->ty = xt_qual(X, cx_vartype(X, d->tok, v->ty, &i), v->ty->q); C->t = save; }
    }
    return v;
}

/* ---- declarations in functions ---- */

static int cx_isdecl(Cxx *X) {
    XC;
    Tok *t = C->t, *p;
    int k = kw(t);
    if (k == K_static || k == K_extern || k == K_typedef || k == K_register || k == K_thread_local || k == KC_constexpr || k == KC_using || k == KC_namespace || k == K_inline || k == K_alignas || k == K_static_assert || k == K_const || k == K_volatile || k == K_enum) return 1;
    if (k == K_auto) return 1;
    if (!cx_istypename(X, t)) return 0;
    if (k == K_struct || k == K_union || k == KC_class) return 1;
    /* T x, T *x, T::y z: a declaration; T(..), T{..}: perhaps an expression */
    {
        Soft s;
        volatile int r = 0;
        cx_soft(X, &s);
        if (!setjmp(s.j)) {
            Specs sp;
            X->uneval++;
            cx_specs(X, &sp, 0);
            X->uneval--;
            p = C->t;
            if (!sp.ty) r = 0;
            else if (p->k == '(') { /* T (x); T (*p)(int) = ..; or a call */
                Tok *e = cx_skip(X, p);
                if (p[1].k == '*' || p[1].k == '&') { Tok *q = p + 1; while (q->k == '*' || q->k == '&' || kw(q) == K_const) q++; r = q->k == T_ID && !kw(q) && (q[1].k == ')' || q[1].k == '[' || q[1].k == '(') && (e->k == '(' || e->k == '[' || e->k == '=') && !cx_istypename(X, q) && !look_up(X, q->id, 0)->n; }
                else if ((p[1].k == T_ID && !kw(p + 1) && (p[2].k == T_SCOPE || p[2].k == '<')) || p[1].k == T_SCOPE) { /* T (C::*p)(..) */
                    Tok *q = p + 1;
                    if (q->k == T_SCOPE) q++;
                    while (q->k == T_ID && !kw(q)) { q++; if (q->k == '<') { if (!tok_istmpl(X, q - 1)) break; q = tok_angle(X, q); } if (q->k == T_SCOPE) q++; }
                    r = q->k == '*' && q[-1].k == T_SCOPE;
                } else r = p[1].k == T_ID && !kw(p + 1) && p[2].k == ')' && (e->k == ';' || e->k == '=') && !cx_istypename(X, p + 1) && !look_up(X, p[1].id, 0)->n;
            } else r = p->k != '{' && p->k != '.' && p->k != T_SCOPE && p->k != ')' && p->k != ';' && !(p->k == ',' );
            cx_hard(X, &s);
        } else { cx_failed(X, &s); r = 1; } /* the error comes again, with its message */
        C->t = t;
        return r;
    }
}

static Node *cx_binding(Cxx *X, Tok *t, Specs *s, Node ***out); /* auto [a, b] = .. */

static Node *cx_localdecl(Cxx *X) {
    XC;
    Specs s;
    Node *first = NULL, **e = &first;
    Tok *t = C->t;
    int k = KW(X);
    if (k == KC_using || k == KC_namespace) { cx_using(X, 0); return NULL; }
    if (k == K_static_assert) { cx_staticassert(X); return NULL; }
    cx_specs(X, &s, 0);
    if (!s.ty) cc_error(C, t, "expected a type");
    if (accept(C, ';')) return NULL;
    if (TK(X) == '[' || ((TK(X) == '&' || TK(X) == T_LAND) && C->t[1].k == '[')) { cx_binding(X, t, &s, &e); return first; }
    for (;;) {
        Dcl d;
        Decl *v;
        Vinit i;
        memset(&d, 0, sizeof d);
        cx_declarator(X, s.ty, &d, 2);
        if (!d.named) cc_error(C, C->t, "expected a name before '%.*s'", C->t->len, C->t->s);
        { Attr a = d.at; ph_tail(C, &a); cx_attrs(X, &a, NULL); if (a.vecsize || a.mode || (a.align && s.st & ST_TYPEDEF)) d.ty = cx_attrtype(X, d.tok, d.ty, &a); if (a.align > s.a.align) s.a.align = a.align; if (a.asmname) s.a.asmname = a.asmname; if (a.weakref) { s.a.weak = 1; s.st &= ~ST_STATIC; } if (a.cleanup) s.a.cleanup = a.cleanup; if (a.nua) s.a.nua = 1; }
        if (s.st & ST_TYPEDEF) cx_typedef(X, X->sc, d.tok, d.n.id, d.ty);
        else if (d.ty->kind == FUNC) { Scope *ns = X->sc; while (ns->kind != SC_NS) ns = ns->up; cx_fntype(X, d.ty); { Decl *f = cx_declfn(X, ns, &s, &d), *u = d_new(X, D_USING, d.n.id, d.tok, NULL); u->to = f; sc_add(X, X->sc, u); } }
        else {
            Decl *o;
            for (o = sc_find(X->sc, d.n.id); o; o = o->over) if (o->kind != D_TYPE) cc_error(C, d.tok, "'%s' is declared twice", d.n.id->s);
            if (s.isconstexpr) d.ty = xt_qual(X, d.ty, Q_CONST);
            v = d_new(X, D_VAR, d.n.id, d.tok, d.ty);
            v->isconstexpr = s.isconstexpr;
            v->align = s.a.align;
            v->cleanup = s.a.cleanup;
            if (s.st & ST_EXTERN) { Scope *ns = X->sc; Decl *q; while (ns->kind != SC_NS) ns = ns->up; q = look_one(look_in(X, ns, d.n.id, 0)); if (q && q->kind == D_VAR) { Decl *u = d_new(X, D_USING, d.n.id, d.tok, NULL); u->to = q; sc_add(X, X->sc, u); } else { v->in = ns; v->thisfn = NULL; { Decl *u = d_new(X, D_USING, d.n.id, d.tok, NULL); u->to = v; sc_add(X, X->sc, u); } } }
            else if (s.st & (ST_STATIC | ST_TLS)) {
                Node *make;
                cx_localno(X, v);
                v->isstatic = 1;
                sc_add(X, X->sc, v);
                v->isstatic = 0; v->isinline = X->fn->isinline || X->fn->from != NULL;
                if (s.st & ST_TLS) { v->sym = sym_new(C, SY_VAR, NULL, v->ty); v->sym->istls = 1; v->sym->isglobal = 1; v->sym->asmname = cx_mangle(X, v, 0); }
                cx_parseinit(X, &i);
                v->used = 1;
                make = cx_vardata(X, d.tok, v, &i);
                if (make) st_put(&e, cx_guarded(X, d.tok, v, make, 1));
            } else {
                sc_add(X, X->sc, v);
                cx_isresult(X, v, v->ty);
                v->own = 1;
                cx_parseinit(X, &i);
                v->own = 0;
                st_put(&e, cx_localmake(X, d.tok, v, &i));
            }
        }
        if (!accept(C, ',')) break;
    }
    expect(C, ';');
    return first;
}

static Node *cx_rangefor(Cxx *X, Tok *t, Node *init) { /* for (T x : list) */
    XC;
    Node *first = init, **e = &first, *n, *list, *b, *en, *cond, *body = NULL, **be = &body;
    Specs s;
    Dcl d;
    Vinit vi;
    Decl *r, *bi, *ei, *v;
    int from = X->ntemps, bind = 0, save;
    Tok *bt = NULL, *after;
    while (*e) e = &(*e)->next;
    cx_specs(X, &s, 0);
    if (!s.ty) cc_error(C, C->t, "expected a type");
    memset(&d, 0, sizeof d);
    if (TK(X) == '[' || ((TK(X) == '&' || TK(X) == T_LAND) && C->t[1].k == '[')) { bind = 1; bt = C->t; if (TK(X) != '[') next(C); C->t = cx_skip(X, C->t); }
    else cx_declarator(X, s.ty, &d, 1);
    expect(C, ':');
    list = TK(X) == '{' ? cx_list(X) : cx_expr(X);
    expect(C, ')');
    after = C->t;
    memset(&vi, 0, sizeof vi); vi.form = 1; vi.v = list; vi.from = from + 1;
    r = d_new(X, D_VAR, cc_id(C, ""), t, xt_ref(X, X->t_auto, 1));
    if (list->op == X_LIST) r->ty = X->t_auto;
    sc_add(X, X->sc, r);
    st_put(&e, cx_localmake(X, t, r, &vi));
    n = cx_varnode(X, t, r);
    if (n->ty->kind == ARRAY) { b = cx_rval(X, n); en = nd_bin(C, t, O_ADD, cx_rval(X, n), nd_int(C, t, C->base[LONG], n->ty->len)); }
    else {
        DSet *bs = ISCLASS(n->ty) ? look_in(X, cx_class(n->ty)->d->sc, cc_id(C, "begin"), 0) : NULL, *es;
        Args a;
        memset(&a, 0, sizeof a);
        if (bs && bs->n) { es = look_in(X, cx_class(n->ty)->d->sc, cc_id(C, "end"), 0); b = cx_callset(X, t, bs, n, 0, &a); en = cx_callset(X, t, es, n, 0, &a); }
        else {
            bs = set_new(X, cc_id(C, "begin")); X->mark++; adl_type(X, bs, bs->id, n->ty, 0);
            es = set_new(X, cc_id(C, "end")); X->mark++; adl_type(X, es, es->id, n->ty, 0);
            if (!bs->n || !es->n) cc_error(C, t, "'%s' has no begin() and end()", xt_str(X, n->ty));
            arg_put(X, &a, n);
            b = cx_callset(X, t, bs, NULL, 0, &a); en = cx_callset(X, t, es, NULL, 0, &a);
        }
    }
    bi = d_new(X, D_VAR, cc_id(C, ""), t, X->t_auto); ei = d_new(X, D_VAR, cc_id(C, ""), t, X->t_auto);
    sc_add(X, X->sc, bi); sc_add(X, X->sc, ei);
    vi.v = b; st_put(&e, cx_localmake(X, t, bi, &vi));
    vi.v = en; st_put(&e, cx_localmake(X, t, ei, &vi));
    n = nd_new(C, S_LOOP, t, NULL, NULL, NULL);
    n->x = X->live;
    n->vla = C->vlasp;
    { Tok ne = *t; ne.s = "!="; ne.len = 2; { Tok *q = NEW(C, Tok); *q = ne; cond = cx_bin(X, q, O_NE, cx_varnode(X, t, bi), cx_varnode(X, t, ei)); } }
    n->a = cx_fullcond(X, t, cond, from);
    n->c = cx_cleanup(X, t, cx_discard(X, t, cx_incdec(X, t, cx_varnode(X, t, bi), 0, 0)), from);
    { /* the body, with the variable made anew each time */
        Scope *sc = X->sc;
        Sym *live = X->live;
        Node *it = cx_varnode(X, t, bi), *val;
        X->sc = sc_new(X, SC_BLOCK, sc, X->fn);
        val = cx_operator(X, t, "*", &it, 1, 0);
        if (!val) { Node *p = cx_rval(X, it); if (!xt_isptr(p->ty)) cc_error(C, t, "'%s' cannot be dereferenced", xt_str(X, p->ty)); val = nd_new(C, N_DEREF, t, p->ty->base, p, NULL); }
        if (bind) { C->t = bt; X->rets = val; cx_binding(X, t, &s, &be); X->rets = NULL; }
        else { v = d_new(X, D_VAR, d.n.id, d.tok, d.ty); sc_add(X, X->sc, v); vi.v = val; st_put(&be, cx_localmake(X, d.tok, v, &vi)); }
        C->t = after;
        save = X->inloop; X->inloop = 1;
        st_put(&be, cx_sub(X));
        X->inloop = save;
        X->sc = sc; X->live = live;
    }
    n->b = nd_new(C, S_BLOCK, t, NULL, body, NULL);
    st_put(&e, n);
    return nd_new(C, S_BLOCK, t, NULL, first, NULL);
}

static Node *cx_stmtexpr(Cxx *X) { /* ({ .. }) */
    XC;
    Tok *t = C->t;
    Node *b = cx_block(X), *n = nd_new(C, N_BLOCK, t, C->base[VOID], b, NULL), *p, **last;
    for (last = &b->a; (p = *last) != NULL && p->next; last = &p->next) {}
    if (p && p->op == S_EXPR && p->a->op == N_CAST && p->a->ty->kind == VOID && p->a->a->ty->kind != VOID && !ISCLASS(p->a->a->ty)) { *last = NULL; n->b = p->a->a; n->ty = n->b->ty; }
    else if (p && p->op == S_EXPR && p->a->ty->kind != VOID && xt_isscalar(p->a->ty)) { *last = NULL; n->b = cx_rval(X, p->a); n->ty = n->b->ty; }
    return n;
}

/* ---- namespaces, using, the file ---- */

static void cx_staticassert(Cxx *X) {
    XC;
    Tok *t = C->t, *m = NULL;
    int64_t v;
    Tok *e;
    next(C);
    expect(C, '(');
    e = tok_arg(X, C->t, 0);
    if (tok_dep(X, C->t, e)) { C->t = cx_skip(X, t + 1); expect(C, ';'); return; }
    v = cx_constval(X, t, cx_cond(X, t, cx_condexpr(X)), C->base[BOOL]);
    if (accept(C, ',')) { m = C->t; while (TK(X) == T_STR) next(C); }
    expect(C, ')');
    expect(C, ';');
    if (!v) { if (m) cc_error(C, t, "static assertion failed: %.*s", m->len, m->s); cc_error(C, t, "static assertion failed"); }
}

static void cx_usens(Cxx *X, Scope *in, Scope *ns) { int i; for (i = 0; i < in->nuse; i++) if (in->use[i] == ns) return; if (in->nuse == in->cuse) { Scope **v = cc_alloc(X->C, (size_t)(in->cuse = in->cuse * 2 + 4) * sizeof *v); if (in->nuse) memcpy(v, in->use, (size_t)in->nuse * sizeof *v); in->use = v; } in->use[in->nuse++] = ns; }

static int us_again(const Name *n, const Tok *t) { /* A::A, where A is a name for a class; t: the last word */
    int depth = 0;
    if (t[-1].k != T_SCOPE) return 0;
    for (t -= 2; ; t--) { if (t->k == '>') depth++; else if (t->k == T_SHR) depth += 2; else if (t->k == '<') { if (!--depth) { t--; break; } } else if (!depth) break; }
    return t->k == T_ID && t->id == n->id;
}
static void cx_using(Cxx *X, int access) { /* using namespace N; using N::x; using T = ..; namespace A = B; */
    XC;
    Tok *t = C->t;
    int isns = KW(X) == KC_namespace;
    Name n;
    next(C);
    if (isns || cx_acceptkw(X, KC_namespace)) {
        Ident *id = NULL;
        Decl *d;
        if (isns) { id = C->t->id; next(C); expect(C, '='); }
        cx_name(X, &n, 1);
        d = look_one(n.set);
        if (!d || d->kind != D_NS) cc_error(C, t, "'%s' is not a namespace", n.id ? n.id->s : "");
        { Attr a = {0}; cx_attrs(X, &a, NULL); }
        expect(C, ';');
        if (isns) { Decl *u = d_new(X, D_USING, id, t, NULL); u->to = d; if (!sc_find(X->sc, id)) sc_add(X, X->sc, u); }
        else cx_usens(X, X->sc, d->sc);
        return;
    }
    if (TK(X) == T_ID && !KW(X) && (C->t[1].k == '=' || (C->t[1].k == '[' && C->t[2].k == '[') || kw(C->t + 1) == K_attribute)) { /* an alias */
        Tok *id = C->t;
        Type *ty;
        Attr a = {0};
        next(C);
        cx_attrs(X, &a, NULL);
        expect(C, '=');
        ty = cx_aliased(X, id, &a);
        expect(C, ';');
        cx_typedef(X, X->sc, id, id->id, ty)->access = (uint8_t)access;
        return;
    }
    do {
        int i, tn = cx_acceptkw(X, KC_typename);
        Tok *e = tok_arg(X, C->t, 0);
        Decl *pk[16];
        int np = 0, count = 1, k;
        Tok *from = C->t;
        if (e[-1].k == T_ELLIPSIS) { np = pk_find(X, from, e - 1, pk, 16); if (np) count = pk[0]->npack; }
        for (k = 0; k < count; k++) {
            int j;
            for (j = 0; j < np; j++) pk[j]->discr = k;
            C->t = from;
            cx_name(X, &n, tn ? 1 : 0);
            if (n.dep) continue; /* in a template */
            if (n.in && n.in->kind == SC_CLASS && X->cls && (n.id == n.in->d->id || n.id == X->i_ctor || us_again(&n, C->t - 1))) { /* the constructors of a base class */
                Decl *q;
                for (q = sc_find(n.in, X->i_ctor); q; q = q->over) if (d_isfn(d_real(q)) && !(d_real(q)->kind == D_FUNC && fn_iscopy(d_real(q)))) { Decl *f = d_real(q), *c; if (f->kind == D_FUNC) c = cx_inherit(X, X->cls, f); else { c = NEW(C, Decl); *c = *f; c->over = c->next = NULL; c->inherited = 1; c->to = f; } c->access = (uint8_t)access; sc_add(X, X->sc, c); }
                continue;
            }
            if (!n.set || !n.set->n) cc_error(C, t, "'%s' is not declared", n.id ? n.id->s : "");
            for (i = 0; i < n.set->n; i++) {
                Decl *u, *q, *f = n.set->v[i];
                int dup = 0;
                for (q = sc_find(X->sc, n.id); q; q = q->over) { Decl *r = d_real(q); if (r == f) dup = 1; if (X->sc->kind == SC_CLASS && r->kind == D_FUNC && f->kind == D_FUNC && r != f && fn_overrides(r, f)) { dup = 1; if (q->kind == D_USING && f->in->kind == SC_CLASS && r->in->kind == SC_CLASS && cx_isbase(X, r->in->d->ty, f->in->d->ty)) q->to = f; /* it hides the one of its base */ } }
                if (dup) continue;
                u = d_new(X, D_USING, n.id, t, NULL);
                u->to = f; u->access = (uint8_t)access;
                sc_add(X, X->sc, u);
            }
        }
        for (k = 0; k < np; k++) pk[k]->discr = -1;
        if (np) C->t = e;
    } while (accept(C, ','));
    expect(C, ';');
}

static void cx_toplevel(Cxx *X);

static void cx_namespace(Cxx *X, int isinline) {
    XC;
    Scope *sc = X->sc;
    Tok *t = C->t;
    Attr a = {0};
    int depth = 0;
    if (C->t[1].k == T_ID && C->t[2].k == '=') { cx_using(X, 0); return; }
    next(C);
    cx_attrs(X, &a, NULL);
    do {
        Ident *id = NULL;
        Decl *d = NULL, *q;
        if (cx_acceptkw(X, K_inline)) isinline = 1;
        if (TK(X) == T_ID && !KW(X)) { id = C->t->id; next(C); cx_attrs(X, &a, NULL); }
        if (id) { for (q = sc_find(X->sc, id); q; q = q->over) if (d_real(q)->kind == D_NS) d = d_real(q); }
        else for (q = X->sc->first; q; q = q->next) if (q->kind == D_NS && !q->id) d = q;
        if (!d) {
            d = d_new(X, D_NS, id, t, NULL);
            d->sc = sc_new(X, SC_NS, X->sc, d);
            d->sc->isinline = (uint8_t)isinline;
            d->thisfn = NULL;
            sc_add(X, X->sc, d);
            if (!id || isinline) cx_usens(X, X->sc, d->sc);
            if (id == X->i_std && X->sc == X->global) X->std = d->sc;
        }
        X->sc = d->sc;
        depth++;
    } while (accept(C, T_SCOPE));
    (void)depth;
    expect(C, '{');
    while (TK(X) != '}') { if (TK(X) == T_EOF) cc_error(C, t, "'{' without '}'"); cx_toplevel(X); }
    next(C);
    X->sc = sc;
}

static void cx_fndef(Cxx *X, Decl *f) { /* its body is next */
    XC;
    if (f->body || f->defined || (f->isdefaulted && f->defined)) cc_error(C, C->t, "'%s' is defined twice", d_str(X, f));
    f->body = C->t;
    C->t = tok_body(X, C->t);
    if (!f->isinline || f->isstatic) { /* read later, but in any case */
        if (f->isstatic && !(f->in->kind == SC_CLASS) && !(f->tok && f->tok->file && !f->tok->file->dir)) return;
        cx_use(X, f->tok, f);
    }
}

static void cx_toplevel(Cxx *X) {
    XC;
    Specs s;
    Tok *t = C->t;
    int k = KW(X), first = 1;
    if (accept(C, ';')) return;
    if (k == KC_namespace) { cx_namespace(X, 0); return; }
    if (k == K_inline && kw(t + 1) == KC_namespace) { next(C); cx_namespace(X, 1); return; }
    if (k == KC_using) { cx_using(X, 0); return; }
    if (k == K_static_assert) { cx_staticassert(X); return; }
    if (k == KC_template || (k == K_extern && kw(t + 1) == KC_template)) { cx_template(X, 0); return; }
    if (k == K_asm) { ph_asm(C); return; }
    if (k == K_extern && t[1].k == T_STR) { /* extern "C" */
        int was = X->externc;
        next(C);
        X->externc = C->t->len == 3;
        next(C);
        if (accept(C, '{')) { while (TK(X) != '}') { if (TK(X) == T_EOF) cc_error(C, t, "'{' without '}'"); cx_toplevel(X); } next(C); }
        else { X->warned = 1; cx_toplevel(X); }
        X->externc = was;
        return;
    }
    cx_specs(X, &s, 2);
    if (s.def) { C->t = t; cx_template(X, 0); return; }
    if (accept(C, ';')) return;
    if (s.ty && (TK(X) == '[' || ((TK(X) == '&' || TK(X) == T_LAND) && C->t[1].k == '['))) { cx_binding(X, t, &s, NULL); return; }
    for (;; first = 0) {
        Dcl d;
        Type *base = s.ty ? s.ty : C->base[VOID];
        Scope *sc = X->sc;
        Decl *v;
        Vinit i;
        memset(&d, 0, sizeof d);
        cx_declarator(X, base, &d, 1);
        if (!d.named) cc_error(C, C->t, "expected a name before '%.*s'", C->t->k == T_EOF ? 3 : C->t->len, C->t->k == T_EOF ? "end" : C->t->s);
        { Attr a = d.at; ph_tail(C, &a); cx_attrs(X, &a, NULL); if (a.vecsize || a.mode || (a.align && s.st & ST_TYPEDEF)) d.ty = cx_attrtype(X, d.tok, d.ty, &a); if (a.align > s.a.align) s.a.align = a.align; if (a.asmname) s.a.asmname = a.asmname; if (a.weakref) { s.a.weak = 1; s.st &= ~ST_STATIC; } if (a.weak) s.a.weak = 1; if (a.alias) s.a.alias = a.alias; if (a.section) s.a.section = a.section; if (a.hidden) s.a.hidden = 1; if (a.start) s.a.start = 1; if (a.end) s.a.end = 1; }
        if (d.n.in) sc = d.n.in;
        if (!s.ty) { /* a constructor, destructor or conversion, defined outside of its class */
            if (sc->kind == SC_CLASS && d.n.id == sc->d->id) d.n.id = X->i_ctor;
            else if (d.n.id == X->i_conv && d.n.conv) d.ty->base = d.n.conv;
            else if (d.n.id != X->i_dtor) cc_error(C, t, "'%s' has no type", d.n.id->s);
        }
        if (s.st & ST_TYPEDEF) cx_typedef(X, sc, d.tok, d.n.id, d.ty);
        else if (d.ty->kind == FUNC) {
            cx_fntype(X, d.ty);
            if (d.n.in) {
                Decl *q;
                v = NULL;
                for (q = sc_find(sc, d.n.id); q; q = q->over) if (q->kind == D_FUNC && fn_find(q, d.ty, d.n.id == X->i_conv ? q : NULL) == q) v = q;
                if (!v) for (q = sc_find(sc, d.n.id); q; q = q->over) { Decl *r = d_real(q); if (r->kind == D_FUNC && fn_find(r, d.ty, NULL) == r) v = r; }
                if (!v) { q = sc_find(sc, d.n.id); cc_error(C, d.tok, q && q->kind == D_FUNC && !q->over ? "'%s' is not declared in '%s' as '%s' but as '%s'" : "'%s' is not declared in '%s' as '%s'", d.n.id == X->i_ctor ? "constructor" : d.n.id->s, sc->d ? d_str(X, sc->d) : "::", xt_str(X, d.ty), q && q->kind == D_FUNC ? xt_str(X, q->ty) : ""); }
                { Param *p, *q2; for (p = v->param, q2 = d.par; p && q2; p = p->next, q2 = q2->next) if (p->def && !q2->def) { q2->def = p->def; q2->defsc = p->defsc; } }
                v->param = d.par;
                v->tok = d.tok;
                if (d.psc) v->bodysc = d.psc;
                if (s.st & ST_INLINE) v->isinline = 1;
            } else v = cx_declfn(X, sc, &s, &d);
            if (s.a.start || s.a.end) { cx_fnsym(X, v, 0); v->sym->start = s.a.start != 0; v->sym->end = s.a.end != 0; }
            if (s.a.noinline) { v->noret |= 2; }
            if (TK(X) == '{' || TK(X) == ':' || KW(X) == KC_try) { cx_fndef(X, v); vt_home(X, v); return; }
            if (TK(X) == '=') { /* = default, = delete */
                next(C);
                if (KW(X) == KC_delete) v->isdeleted = 1; else if (KW(X) == K_default) { v->isdefaulted = 1; if (!v->isinline) { v->defout = 1; if (v->sym && !(v->in->kind == SC_CLASS && fn_intmpl(v))) v->sym->weak = 0; cx_use(X, d.tok, v); vt_home(X, v); } } else cc_error(C, C->t, "expected 'default' or 'delete'");
                next(C);
            }
        } else {
            Decl *q = NULL, *o;
            if (s.isconstexpr) d.ty = xt_qual(X, d.ty, Q_CONST);
            for (o = sc_find(sc, d.n.id); o; o = o->over) if (o->kind == D_VAR) q = o;
            if (q) { if (!xt_same(q->ty, d.ty) && !(q->ty->kind == ARRAY && d.ty->kind == ARRAY) && !cx_hasauto(d.ty)) cc_error(C, d.tok, "'%s' was declared with another type", d_str(X, q)); if (d.ty->kind == ARRAY && d.ty->len >= 0) q->ty = d.ty; v = q; }
            else {
                if (d.n.in) cc_error(C, d.tok, "'%s' is not declared in '%s'", d.n.id->s, sc->d ? d_str(X, sc->d) : "::");
                v = d_new(X, D_VAR, d.n.id, d.tok, d.ty);
                v->externc = (uint8_t)X->externc;
                v->in = sc;
                v->isstatic = (s.st & ST_STATIC) != 0 || (d.ty->q & Q_CONST && !(d.ty->q & Q_VOLATILE) && !(s.st & (ST_EXTERN | ST_INLINE)));
                sc_add(X, sc, v);
            }
            if (s.isconstexpr) v->isconstexpr = 1;
            if (s.st & ST_INLINE) v->isinline = 1;
            if (s.a.align) v->align = s.a.align;
            if (s.a.weak) v->weak = 1;
            if (s.a.hidden) v->hidden = 1;
            if (s.a.section) v->section = s.a.section;
            if (s.a.asmname) v->asmname = s.a.asmname;
            if (s.st & ST_TLS) { if (!v->sym) { v->sym = sym_new(C, SY_VAR, NULL, v->ty); v->sym->isglobal = 1; v->sym->asmname = cx_mangle(X, v, 0); v->sym->cxd = v; } v->sym->istls = 1; }
            if (d.n.in && sc->kind == SC_CLASS) { X->cls = sc->d; { Scope *was = X->sc; X->sc = sc; cx_parseinit(X, &i); X->sc = was; } if (v->init && !i.form) { v->reach = 1; if (v->sym && v->sym->global && !v->isinline) { C->glob[v->sym->global - 1].def = 1; v->sym->defined = 1; } else cx_varuse(X, d.tok, v); X->cls = NULL; goto next; } }
            else cx_parseinit(X, &i);
            if (i.form || !((s.st & ST_EXTERN) || X->warned)) {
                if (v->isinline && !d.n.in && sc->kind == SC_NS && !v->isconstexpr) { v->reach = 1; }
                v->used = 1;
                cx_globalvar(X, d.tok, v, &i);
            }
            X->cls = NULL;
        }
    next:
        X->warned = 0;
        if (!accept(C, ',')) break;
    }
    (void)first;
    expect(C, ';');
}
