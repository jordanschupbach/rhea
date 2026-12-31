/* Functions: their symbols, their bodies, and those that the compiler writes itself. */

static int cx_hasauto(const Type *t);
static Node *cx_block(Cxx *X);
static void cx_funcbody(Cxx *X, Decl *f);             /* reads the body */
static Node *cx_tryblock(Cxx *X, Decl *f);           /* a function whose body is "try {..} catch .." */
static void cx_defineinst(Cxx *X, Decl *f);           /* finds the body of a function made from a template */
static Node *cx_capture(Cxx *X, Tok *t, Decl *d);     /* a variable of the function around a lambda, or NULL if it needs none */
static Node *cx_capthis(Cxx *X, Tok *t);
static Node *vt_set(Cxx *X, Tok *t, Decl *cls, Node *self, int complete); /* sets the pointers to virtual tables */
static Node *cx_tlsuse(Cxx *X, Tok *t, Decl *d);
static void cx_varuse(Cxx *X, Tok *t, Decl *d);       /* a variable outside of functions is needed */

static int d_internal(Cxx *X, const Decl *d) { /* is it only known in this file? */
    const Scope *s;
    const Decl *f;
    int i;
    if (d->isstatic && !(d->in && d->in->kind == SC_CLASS)) return 1;
    for (s = d->in; s; s = s->up) if (s->kind == SC_NS && s->d && !s->d->id && s != X->global) return 1;
    for (i = 0; i < d->args.n; i++) if (d->args.v[i].kind == TA_TYPE) { Decl *k = mg_class(xt_noref(d->args.v[i].ty)); if (k && k != d && d_internal(X, k)) return 1; }
    if (d->in && d->in->kind == SC_CLASS && d->in->d && d->in->d != d && d_internal(X, d->in->d)) return 1;
    for (f = d->thisfn; f; f = f->thisfn) if (d->in && (d->in->kind == SC_BLOCK || d->in->kind == SC_CLASS)) return d_internal(X, f) || (!f->isinline && !f->from);
    return 0;
}

static int fn_intmpl(const Decl *f) { const Scope *s; for (s = f->in; s && s->kind == SC_CLASS; s = s->d->in) if (s->d->made) return 1; return 0; } /* a member of a class that was made from a template */

/* The symbol of a function. variant 2: that of a constructor or destructor for base classes. */
static Sym *cx_fnsym(Cxx *X, Decl *f, int variant) {
    XC;
    Sym *s, **at = variant == 2 ? &f->sym2 : &f->sym;
    Type *ty;
    if (*at) return *at;
    if (variant == 2 && !f->in->d->cls->hasvb) { /* the same function under another name, which only other files need */
        s = cx_fnsym(X, f, 0);
        *at = s;
        return s;
    }
    ty = ty_new(C, FUNC, f->ty->base);
    *ty = *f->ty;
    if (xt_byref(X, f->ty->base)) ty->base = C->base[VOID];
    s = sym_new(C, SY_FUNC, f->tok, ty);
    s->prelude = 0;
    s->name = f->id && f->id->len ? f->id : cc_id(C, "f");
    s->asmname = cx_mangle(X, f, variant == 2 ? 2 : 0);
    s->isstatic = (uint8_t)d_internal(X, f);
    s->weak = (uint8_t)(f->weak || (!s->isstatic && (f->isinline || (f->from && !f->expl) || f->implicit || (f->isdefaulted && !f->defout) || (f->in && f->in->kind == SC_CLASS && !f->expl && fn_intmpl(f)))) ? f->weak ? 1 : 2 : 0);
    s->external = 1;
    s->cxd = f; s->externc_ = f->externc;
    s->hidden = f->hidden;
    if (f->section) s->section = f->section;
    if (f->alias) s->alias = f->alias;
    *C->funcend = s;
    C->funcend = &s->next;
    return *at = s;
}

static void cx_use(Cxx *X, Tok *t, Decl *f) {
    XC;
    if (f->kind == D_VAR) { cx_varuse(X, t, f); return; }
    if (f->kind != D_FUNC) return;
    if (f->isdeleted) cc_error(C, t, "'%s' is deleted", d_str(X, f));
    if (cx_hasauto(f->ty->base) && !f->busy) { /* its result is known only when its body was read */
        Soft *soft = X->soft;
        if (!f->body) cx_defineinst(X, f);
        if (!f->body) cc_error(C, t, "'%s' is used before its result is known", d_str(X, f));
        X->soft = NULL; C->soft = NULL;
        cx_funcbody(X, f);
        X->soft = soft; C->soft = soft ? &soft->j : NULL;
        f->used = 1;
    }
    if (cx_hasauto(f->ty->base)) cc_error(C, t, "'%s' is used before its result is known", d_str(X, f));
    if (!f->sym) cx_fnsym(X, f, 0);
    if (X->uneval || f->used) return;
    f->used = 1;
    if (!f->isinline && f->in && f->in->kind == SC_CLASS && f->in->d->extern_ && !f->expl && !f->from) return; /* extern template: another file has it */
    GROW(X->todo, X->ntodo, X->ctodo);
    X->todo[X->ntodo++] = f;
}

/* ---- noexcept ---- */

static int fn_nothrow(Cxx *X, Decl *d) {
    XC;
    Type *ty = d->ty;
    if (ty->nothrow == 2) { /* noexcept(..), which was not looked at yet */
        Tok *save = C->t;
        Scope *sc = X->sc;
        Decl *cls = X->cls;
        Sym *th = X->thisp;
        int na = X->noangle;
        Node *n;
        ty->nothrow = 0;
        C->t = ty->x;
        X->sc = d->bodysc ? d->bodysc : d->in;
        X->noangle = 0;
        if (d->in && d->in->kind == SC_CLASS) { X->cls = d->in->d; X->thisp = sym_new(C, SY_VAR, NULL, ty_ptr(C, d->in->d->ty)); X->thisp->busy = 1; }
        n = cx_condexpr(X);
        ty->nothrow = cx_constval(X, ty->x, cx_cond(X, ty->x, n), C->base[BOOL]) != 0;
        C->t = save; X->sc = sc; X->cls = cls; X->thisp = th; X->noangle = na;
    }
    if (ty->nothrow) return 1;
    if (d->isdtor) { /* unless it says otherwise, as those of its members */
        Class *c = d->in->d->cls;
        Decl *f;
        int i;
        if (ty->x) return 0; /* noexcept(false) */
        for (i = 0; i < c->nbase; i++) if (c->base[i].cls->cls->dtor && !fn_nothrow(X, c->base[i].cls->cls->dtor)) return 0;
        for (f = d->in->first; f; f = f->next) if (f->kind == D_FIELD && !f->to) { Type *e = f->ty; while (e->kind == ARRAY) e = e->base; if (ISCLASS(e) && cx_class(e)->dtor && !fn_nothrow(X, cx_class(e)->dtor)) return 0; }
        return 1;
    }
    if (d->implicit || d->isdefaulted) { /* if the functions that it calls do not throw */
        Class *c = d->in->d->cls;
        Decl *f;
        int i, copy = fn_iscopy(d), pass;
        if (fn_trivial(d)) return 1;
        for (pass = 0; pass < 2; pass++) for (i = 0, f = d->in->first; pass ? f != NULL : i < c->nbase; i++, f = pass ? f->next : f) {
            Type *e = pass ? f->ty : c->base[i].cls->ty;
            Decl *q;
            if (pass && (f->kind != D_FIELD || f->to)) continue;
            if (pass && !copy && f->init) return 0; /* not looked at any closer */
            while (e->kind == ARRAY) e = e->base;
            if (!ISCLASS(e)) continue;
            { Node arg, *ap = &arg; DSet *s; memset(&arg, 0, sizeof arg); arg.op = N_DEREF; arg.ty = copy == 1 ? xt_qual(X, e, Q_CONST) : e; arg.cat = copy == 2 ? CAT_XVAL : CAT_LVAL; arg.tok = d->tok; s = d->isctor ? cx_ctors(X, NULL, cx_class(e)) : look_in(X, cx_class(e)->d->sc, op_ident(X, "="), 0); q = cx_overload(X, NULL, s, d->isctor ? NULL : &arg, &ap, copy != 0, 0, NULL); }
            if (q && !fn_nothrow(X, q)) return 0;
        }
        return 1;
    }
    return 0;
}

static int cx_throws(Cxx *X, Node *n) {
    Node *a;
    if (!n) return 0;
    if (n->op == X_SET || n->op == X_LIST) return 0;
    if (n->op == N_THROW) return 1;
    if (n->op == N_CALL) {
        Decl *f = n->x;
        if (f ? !fn_nothrow(X, f) : !(n->cty && n->cty->nothrow == 1)) return 1;
        for (a = n->a; a; a = a->next) if (cx_throws(X, a)) return 1;
        return !n->sym && cx_throws(X, n->b);
    }
    if (n->op == N_COMPLIT) return n->sym && n->sym->init && cx_throws(X, n->sym->init->n);
    if (n->op == N_BUILTIN) return 0;
    if (n->op == N_OBJ && n->sym) { Decl *d = ISCLASS(n->ty) ? cx_class(n->ty)->dtor : NULL; if (d && !fn_nothrow(X, d)) return 1; }
    if (n->op == N_VAR || nd_isconst(n) || n->op == N_FUNC || n->op == N_STR) return 0;
    return cx_throws(X, n->a) || cx_throws(X, n->b) || cx_throws(X, n->c);
}

/* ---- names that stand for variables ---- */

static Node *cx_outerval(Decl *d) { return d->val; }

static Node *cx_varnode(Cxx *X, Tok *t, Decl *d) {
    XC;
    Node *n;
    Type *ty = d->ty;
    int outer = 0; /* a constant of the function around this one: see gc_outer */
    if (ty->cx == XT_AUTO) cc_error(C, t, "'%s' is used in its own initial value", d_str(X, d));
    if (d->thisfn != X->fn && d->in && (d->in->kind == SC_BLOCK || d->in->kind == SC_PARAM) && !(d->sym && d->sym->isglobal) && X->fn && !X->uneval) { n = cx_capture(X, t, d); if (n) return n; outer = d->val && xt_isscalar(d->ty); }
    if (!d->sym) { /* a parameter that is only looked at, or a variable outside of functions */
        d->sym = sym_new(C, SY_VAR, NULL, d->isparam && xt_byref(X, ty) ? ty_ptr(C, ty) : ty);
        d->sym->tok = d->tok;
        d->sym->cxd = d;
        if (d->own) {} /* a variable in its own initial value */
        else if (!d->isparam) { d->sym->isglobal = 1; d->sym->asmname = cx_mangle(X, d, 0); }
    }
    if (d->sym->isglobal && !X->uneval) cx_use(X, t, d);
    n = nd_new(C, N_VAR, t, d->sym->ty, NULL, NULL);
    n->sym = d->sym;
    n->x = d;
    n->post = outer;
    if (d->sym->istls && !X->uneval && d->in && (d->in->kind == SC_NS || d->in->kind == SC_CLASS) && (d->tlsinit || !d->defined)) n = cx_tlsuse(X, t, d);
    if (d->sym->fwd && d->sym->fwd == d->sym) { /* it is made where the result of the function belongs: the symbol is a pointer */
        n = nd_new(C, N_DEREF, t, ty, n, NULL);
        n->dty = ty;
        return n;
    }
    if (ISREF(ty)) { n = cx_fromref(X, t, n, ty); n->cat = CAT_LVAL; if (d->bty) n->dty = d->bty; return n; }
    if (d->isparam && d->sym->ty->kind == PTR && ty->kind != PTR) n = nd_new(C, N_DEREF, t, ty, n, NULL);
    else if (d->sym->ty != ty) n = cx_retype(X, n, ty);
    n->dty = ty;
    return n;
}

static Node *cx_thisnode(Cxx *X, Tok *t) {
    XC;
    Node *n;
    if (X->lam && X->fn && X->fn->in == X->lam->sc) return cx_capthis(X, t);
    if (!X->thisp) return NULL;
    n = nd_new(C, N_VAR, t, X->thisp->ty, NULL, NULL);
    n->sym = X->thisp;
    if (X->thisp->busy) return n;
    return nd_rval(C, n);
}

static Node *cx_fieldnode(Cxx *X, Tok *t, Node *obj, Decl *f) {
    XC;
    Type *ty = f->ty;
    Node *n;
    int cat;
    if (cx_cat(obj) == CAT_NEW) obj = cx_temp(X, t, obj);
    cat = cx_cat(obj);
    n = nd_new(C, N_MEMBER, t, NULL, obj, NULL);
    n->i = f->off;
    n->x = f;
    if (ISREF(ty)) { n->ty = ty_ptr(C, ty->base); n = cx_fromref(X, t, n, ty); n->cat = CAT_LVAL; return n; }
    if (f->fld && f->fld->isbit) { n->bits = f->fld->bits; n->pos = f->fld->pos; }
    n->ty = xt_qual(X, ty, f->implicit ? obj->ty->q & Q_VOLATILE : obj->ty->q);
    n->cat = (uint8_t)(cat == CAT_LVAL ? CAT_LVAL : CAT_XVAL);
    n->dty = ty;
    return n;
}

static Node *cx_vcall(Cxx *X, Tok *t, Decl *f, Node *self) { /* loads it from the virtual table */
    XC;
    Type *fp = ty_ptr(C, f->ty), *tp = ty_ptr(C, fp);
    Node *v = nd_rval(C, nd_new(C, N_DEREF, t, tp, nd_cast(C, t, self, ty_ptr(C, tp)), NULL));
    return nd_rval(C, nd_new(C, N_DEREF, t, fp, cx_addbytes(X, t, v, nd_int(C, t, C->base[LONG], f->vslot * 8), tp), NULL));
}

static Node *cx_mfnconst(Cxx *X, Tok *t, Decl *f, Type *ty) { /* &C::f: two words */
    XC;
    Node *o, *var, *a, *b;
    Type *lp = ty_ptr(C, C->base[LONG]);
    int64_t adj = 0;
    if (ty->cls->rec != f->in->d->ty->rec) adj = cx_path(X, ty->cls, f->in->d->ty).off;
    o = cx_newobj(X, t, ty, &var);
    if (f->isvirtual) a = nd_int(C, t, C->base[LONG], 1 + f->vslot * 8);
    else a = cx_retype(X, nd_cast(C, t, nd_rval(C, cx_fnnode(X, t, f)), C->base[LONG]), C->base[LONG]);
    b = nd_new(C, N_ASSIGN, t, C->base[LONG], nd_new(C, N_DEREF, t, C->base[LONG], nd_cast(C, t, nd_addr(C, t, var), lp), NULL), a);
    a = nd_new(C, N_ASSIGN, t, C->base[LONG], nd_new(C, N_DEREF, t, C->base[LONG], cx_addbytes(X, t, nd_addr(C, t, var), nd_int(C, t, C->base[LONG], 8), lp), NULL), nd_int(C, t, C->base[LONG], adj));
    o->a = nd_new(C, N_COMMA, t, C->base[LONG], b, a);
    return o;
}

static Node *cx_defarg(Cxx *X, Tok *t, Decl *f, Param *p) { /* the default argument, read where it was written */
    XC;
    Tok *save = C->t, *site = X->site;
    Scope *sc = X->sc;
    Decl *cls = X->cls;
    int na = X->noangle;
    Node *n;
    if (!site) X->site = t;
    C->t = p->def;
    X->sc = p->defsc;
    X->noangle = 0;
    if (f->in && f->in->kind == SC_CLASS) X->cls = f->in->d;
    n = cx_convert(X, t, cx_assign(X), p->ty, "default argument");
    C->t = save; X->sc = sc; X->cls = cls; X->noangle = na; X->site = site;
    return n;
}

static Node *cx_memberinit(Cxx *X, Tok *t, Decl *f, Node *self) { /* C::t: "= value" or "{..}"; self: the object */
    XC;
    Tok *save = C->t;
    Scope *sc = X->sc;
    Decl *cls = X->cls;
    Sym *th = X->thisp;
    Node *n, *again = NULL;
    int na = X->noangle;
    C->t = f->init;
    X->sc = sc_new(X, SC_BLOCK, f->in, X->fn);
    X->cls = f->in->d;
    X->noangle = 0;
    X->thisp = sym_new(C, SY_VAR, NULL, ty_ptr(C, xt_plain(X, f->in->d->ty)));
    n = accept(C, '=') ? cx_assign(X) : cx_list(X);
    C->t = save; X->sc = sc; X->cls = cls; X->noangle = na;
    { /* "this" gets its value first */
        Init *i = NEW(C, Init);
        i->ty = X->thisp->ty; i->n = cx_retype(X, cx_addr(X, t, self), X->thisp->ty);
        X->thisp->init = i; X->thisp->hasinit = 1;
        again = nd_new(C, N_COMPLIT, t, X->thisp->ty, NULL, NULL);
        again->sym = X->thisp;
    }
    X->thisp = th;
    if (n->op == X_LIST || n->op == X_SET) { if (n->op == X_LIST && !n->i) return n; if (n->op == X_LIST) { Node *k = NEW(C, Node), *a = NEW(C, Node); *k = *n; *a = *n->a; if (a->op != X_LIST && a->op != X_SET) { a->next = NULL; a = cx_comma(X, t, again, a); a = cx_retype(X, a, a->ty); a->next = n->a->next; } k->a = a; return k; } return n; }
    return cx_comma(X, t, again, n);
}

/* ---- declaring them ---- */

static Decl *fn_find(Decl *d, const Type *ty, const Decl *conv) { /* one with the same parameters */
    const Field *p, *q;
    for (; d; d = d->over) if (d->kind == D_FUNC) {
        if ((d->ty->q & ~Q_RESTRICT) != (ty->q & ~Q_RESTRICT) || d->ty->len != ty->len || !d->ty->variadic != !ty->variadic) continue;
        if (conv && !xt_same(d->ty->base, ty->base)) continue;
        for (p = d->ty->params, q = ty->params; p && q && xt_same(p->ty, q->ty); p = p->next, q = q->next) {}
        if (!p && !q) return d;
    }
    return NULL;
}

static Decl *cx_declfn(Cxx *X, Scope *sc, Specs *s, Dcl *d) {
    XC;
    Ident *id = d->n.id;
    Decl *f, *old;
    Param *p, *q;
    int isconv = id == X->i_conv;
    old = fn_find(sc_find(sc, id), d->ty, isconv ? sc_find(sc, id) : NULL);
    if (old && old->from && !(sc->kind == SC_CLASS)) old = NULL;
    if (!old && X->externc && sc->kind == SC_NS) { Decl *k; for (k = sc_find(sc, id); k; k = k->over) if (k->kind == D_FUNC && k->externc && fn_find(k, d->ty, NULL) == k) old = k; }
    if (old && old->in->kind == SC_CLASS && !old->defined && !old->body && (sc->kind == SC_CLASS) && X->sc == sc && !X->inst && !old->inherited) cc_error(C, d->tok, "'%s' is declared twice", d_str(X, old));
    f = old ? old : d_new(X, D_FUNC, id, d->tok, d->ty);
    if (old) {
        if (!xt_same(old->ty->base, d->ty->base) && !xt_dep(d->ty->base) && !xt_dep(old->ty->base) && !cx_hasauto(d->ty->base) && !cx_hasauto(old->ty->base)) cc_error(C, d->tok, "'%s' was declared with another result", d_str(X, old));
        for (p = old->param, q = d->par; p && q; p = p->next, q = q->next) if (!q->def && p->def) { q->def = p->def; q->defsc = p->defsc; }
        f->isfriend = 0;
    } else {
        f->isctor = id == X->i_ctor && sc->kind == SC_CLASS;
        f->isdtor = id == X->i_dtor;
        f->isconv = (uint8_t)isconv;
        f->externc = (uint8_t)(X->externc && sc->kind != SC_CLASS);
        f->isstatic = (s->st & ST_STATIC) != 0;
        if (id->s[0] == 'o' && sc->kind == SC_CLASS && (!strncmp(id->s, "operator new", 12) || !strncmp(id->s, "operator delete", 15))) f->isstatic = 1;
        sc_add(X, sc, f);
    }
    f->param = d->par;
    if (d->psc) f->bodysc = d->psc;
    if (s->isexplicit) f->isexplicit = 1;
    if (s->isconstexpr) f->isconstexpr = f->isinline = 1;
    if (s->st & ST_INLINE) f->isinline = 1;
    if (s->a.weak) f->weak = 1;
    if (s->a.hidden) f->hidden = 1;
    if (s->a.asmname) f->asmname = s->a.asmname;
    if (s->a.section) f->section = s->a.section;
    if (s->a.alias) f->alias = s->a.alias;
    return f;
}

static Decl *cx_typedef(Cxx *X, Scope *sc, Tok *t, Ident *id, Type *ty) {
    Decl *d;
    if (!id) cc_error(X->C, t, "expected a name");
    for (d = sc_find(sc, id); d; d = d->over) if (d->kind == D_TYPE) { if (xt_same(d->ty, ty) || xt_dep(ty)) return d; if (!d->implicit) cc_error(X->C, t, "'%s' is declared as another type", id->s); }
    d = d_new(X, D_TYPE, id, t, ty);
    if (ISCLASS(ty) && !ty->q) d->cls = cx_class(ty);
    if (ISENUM(ty)) d->sc = ((Decl *)ty->x)->sc;
    /* a class that has no name gets this one */
    if (ISCLASS(ty) && cx_class(ty) && !cx_class(ty)->d->id && !ty->q && !cx_class(ty)->d->islambda) { cx_class(ty)->d->id = id; cx_class(ty)->rec->tag = id; }
    if (ISENUM(ty) && !((Decl *)ty->x)->id) ((Decl *)ty->x)->id = id;
    sc_add(X, sc, d);
    return d;
}

static Decl *cx_friendfn(Cxx *X, Class *c, Specs *s, Dcl *d) {
    Scope *sc = c->d->in;
    Decl *f, *old = NULL;
    int i;
    cx_fntype(X, d->ty);
    if (d->n.in) { DSet *q = look_in(X, d->n.in, d->n.id, 0); (void)q; return NULL; } /* a function of another class, or one that is declared already */
    while (sc->kind != SC_NS) sc = sc->up;
    old = fn_find(sc_find(sc, d->n.id), d->ty, NULL);
    f = cx_declfn(X, sc, s, d);
    if (!old) f->isfriend = 1;
    for (i = 0; i < c->npend; i++) if (c->pend[i] == f) return f;
    if (c->npend == c->cpend) { Decl **v = cc_alloc(X->C, (size_t)(c->cpend = c->cpend * 2 + 4) * sizeof *v); if (c->npend) memcpy(v, c->pend, (size_t)c->npend * sizeof *v); c->pend = v; }
    c->pend[c->npend++] = f;
    return f;
}

/* ---- those that a class has without declaring them ---- */

static Decl *im_new(Cxx *X, Class *c, Ident *id, Type *ret, Type *par) {
    XC;
    Decl *f;
    Type *ty = ty_new(C, FUNC, ret);
    f = d_new(X, D_FUNC, id, c->d->tok, ty);
    if (par) {
        Field *p = NEW(C, Field);
        Param *q = NEW(C, Param);
        p->ty = q->ty = par;
        ty->params = p;
        q->tok = c->d->tok;
        q->d = d_new(X, D_VAR, NULL, c->d->tok, par);
        q->d->isparam = 1;
        f->param = q;
    }
    f->implicit = f->isinline = 1;
    f->isctor = id == X->i_ctor;
    f->isdtor = id == X->i_dtor;
    f->thisfn = c->d->thisfn;
    sc_add(X, c->d->sc, f);
    return f;
}

/* Could the member or base of type e be made, copied or destroyed so? op: 0 default constructor, 1 copy, 2 move, 3 copy assignment, 4 move assignment, 5 destructor; returns 0 if not */
static int im_can(Cxx *X, Type *e, int op) {
    Class *k;
    DSet *s;
    Node arg, *ap = &arg;
    Decl *f;
    Conv conv[1];
    int q = e->q;
    if (ISREF(e)) return op == 1 || op == 2 || op == 5;
    while (e->kind == ARRAY) e = e->base;
    q |= e->q;
    if (!ISCLASS(e)) return !(q & Q_CONST) || op == 1 || op == 2 || op == 5;
    cx_complete(X, NULL, e);
    k = cx_class(e);
    if (op == 5) return k->dtor ? !k->dtor->isdeleted && (k->dtor->access < 2 || k->hasfriend) : 1;
    memset(&arg, 0, sizeof arg);
    arg.op = N_DEREF; arg.ty = op == 1 || op == 3 ? xt_qual(X, e, Q_CONST) : e; arg.cat = op == 2 || op == 4 ? CAT_XVAL : CAT_LVAL; arg.tok = k->d->tok;
    if (op < 3) f = cx_overload(X, NULL, cx_ctors(X, NULL, k), NULL, &ap, op != 0, op ? 0 : CF_EXPLICIT, conv);
    else { Node obj = arg; obj.cat = CAT_LVAL; obj.ty = e; s = look_in(X, k->d->sc, op_ident(X, "="), 0); f = cx_overload(X, NULL, s, &obj, &ap, 1, 0, conv); }
    return f && !f->isdeleted && (f->access < 2 || k->hasfriend);
}
static int im_all(Cxx *X, Class *c, int op) {
    Decl *f;
    int i;
    for (i = 0; i < c->nbase; i++) if (!im_can(X, c->base[i].cls->ty, op)) return 0;
    for (f = c->d->sc->first; f; f = f->next) if (f->kind == D_FIELD && !f->to && f->id) { if (op == 0 && (f->init || c->isunion)) continue; if (op == 0 && f->ty->q & Q_CONST && !ISCLASS(f->ty)) return 0; if (!im_can(X, f->ty, op)) return 0; }
    return op == 5 || op == 0 || im_can(X, X->C->base[INT], op);
}

static void cx_implicit(Cxx *X, Class *c) {
    XC;
    Decl *d, *f;
    Type *cref = xt_ref(X, xt_qual(X, c->ty, Q_CONST), 0), *lref = xt_ref(X, c->ty, 0), *rref = xt_ref(X, c->ty, 1);
    Ident *assign = op_ident(X, "=");
    int copy = 0, move = 0, acopy = 0, amove = 0, dtor = c->dtor != NULL && !(c->dtor->isdefaulted && 0), ctor = 0;
    for (d = sc_find(c->d->sc, X->i_ctor); d; d = d->over) { if (d->inherited) continue; ctor = 1; if (d->kind == D_FUNC) { int k = fn_iscopy(d); if (k == 1) copy = 1; else if (k == 2) move = 1; } }
    for (d = sc_find(c->d->sc, assign); d; d = d->over) if (d->kind == D_FUNC && d->param) { Type *p = d->param->ty; if (ISCLASS(xt_noref(p)) && xt_noref(p)->rec == c->rec) { if (p->cx == XT_RREF) amove = 1; else acopy = 1; } }
    if (!dtor) {
        f = im_new(X, c, X->i_dtor, C->base[VOID], NULL);
        c->dtor = f;
        if (!im_all(X, c, 5)) f->isdeleted = 1;
        if (cl_overridden(c, f)) f->isvirtual = 1;
    }
    if (!ctor && !c->isclosure) { f = im_new(X, c, X->i_ctor, C->base[VOID], NULL); if (!im_all(X, c, 0)) f->isdeleted = 1; }
    if (!copy) { f = im_new(X, c, X->i_ctor, C->base[VOID], cref); if (move || amove || !im_all(X, c, 1)) f->isdeleted = 1; }
    if (!move && !copy && !acopy && !amove && !dtor && im_all(X, c, 2)) im_new(X, c, X->i_ctor, C->base[VOID], rref);
    if (!acopy) { f = im_new(X, c, assign, lref, cref); if (move || amove || c->isclosure || !im_all(X, c, 3)) f->isdeleted = 1; }
    if (!amove && !acopy && !copy && !move && !dtor && !c->isclosure && im_all(X, c, 4)) im_new(X, c, assign, lref, rref);
    for (d = c->d->sc->first; d; d = d->next) if (d->kind == D_FUNC && d->isdefaulted && !d->isdeleted) { /* "= default" of something that is not possible */
        int k = fn_iscopy(d);
        if (d->isctor && !d->from && !im_all(X, c, k)) d->isdeleted = 1;
        else if (!d->isctor && !d->isdtor && k && !im_all(X, c, k + 2)) d->isdeleted = 1;
    }
}
