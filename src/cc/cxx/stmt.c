/* Statements and the bodies of functions. */

static Node *cx_stmt(Cxx *X);
static Node *cx_localdecl(Cxx *X);                     /* a declaration in a function: a list of statements */
static Node *cx_localvar(Cxx *X, Tok *t, Decl *d, Node *init, int hasinit, int flags); /* the statements that make a variable */
static int cx_isdecl(Cxx *X);                         /* does a declaration begin here? */
static Node *cx_try(Cxx *X);
static Type *cx_autotype(Cxx *X, Tok *t, Type *decl, Node *v); /* what "auto" in decl is for the value v */

/* ---- full expressions ---- */

static void cx_istemp(Cxx *X, Tok *t, Node *obj) {
    Decl *d = cx_dtor(X, t, obj->ty);
    Node *v;
    int i;
    if (!d || X->uneval || obj->sym->dtor) return;
    for (i = 0; i < X->ntemps; i++) if (X->temps[i] == obj->sym) return;
    v = nd_new(X->C, N_VAR, t, obj->ty, NULL, NULL);
    v->sym = obj->sym;
    obj->sym->dtor = cx_destroy(X, t, v, 1);
    GROW(X->temps, X->ntemps, X->ctemps);
    X->temps[X->ntemps++] = obj->sym;
}

/* The temporary objects since from are destroyed after n. */
static Node *cx_cleanup(Cxx *X, Tok *t, Node *n, int from) {
    XC;
    Node *r, **e;
    int i;
    if (X->ntemps <= from) return n;
    r = nd_new(C, N_CLEAN, t, n->ty, n, NULL);
    for (e = &r->c, i = from; i < X->ntemps; i++) { Node *k = nd_new(C, S_DECL, t, NULL, NULL, NULL); k->sym = X->temps[i]; *e = k; e = &k->next; }
    X->ntemps = from;
    return r;
}

static Node *cx_discard(Cxx *X, Tok *t, Node *n) { /* only for what it does */
    XC;
    if (n->op == X_SET) { n = cx_setnode(X, t, n, C->base[VOID]); return cx_rval(X, n); }
    if (n->op == X_LIST) cc_error(C, t, "unexpected '{'");
    if (n->ty->kind == VOID) return n;
    if (ISCLASS(n->ty)) { n = cx_cat(n) == CAT_NEW ? cx_temp(X, t, n) : n; return nd_new(C, N_CAST, t, C->base[VOID], cx_addr(X, t, n), NULL); }
    if (cx_cat(n) != CAT_NEW && !(n->ty->q & Q_VOLATILE) && n->op != N_ASSIGN && n->op != N_ASGOP && n->op != N_DEREF && n->op != N_MEMBER) return cx_rval(X, n);
    if (n->ty->kind == ARRAY || n->ty->kind == FUNC) return nd_new(C, N_CAST, t, C->base[VOID], cx_rval(X, n), NULL);
    if (n->op == N_DEREF && !(n->ty->q & Q_VOLATILE)) return nd_new(C, N_CAST, t, C->base[VOID], n->a, NULL); /* the value itself is not needed */
    return nd_new(C, N_CAST, t, C->base[VOID], cx_rval(X, n), NULL);
}

static Node *cx_exprstmt(Cxx *X, Tok *t, Node *n, int from) {
    n = cx_cleanup(X, t, cx_discard(X, t, n), from);
    return nd_new(X->C, S_EXPR, t, NULL, n, NULL);
}

static Node *cx_fullcond(Cxx *X, Tok *t, Node *n, int from) { return cx_cleanup(X, t, nd_cond(X->C, t, cx_cond(X, t, n)), from); }

/* ---- bodies ---- */

static Node *cx_selfnode(Cxx *X, Tok *t) { return nd_deref(X->C, t, cx_thisnode(X, t)); }

static Node *cx_refmember(Cxx *X, Tok *t, Node *self, Decl *f) { /* a member that is a reference, as the pointer that it is */
    XC;
    Type *p = ty_ptr(C, f->ty->base);
    return nd_new(C, N_DEREF, t, p, cx_addbytes(X, t, cx_addr(X, t, self), nd_int(C, t, C->base[LONG], f->off), ty_ptr(C, p)), NULL);
}

static Node *cx_place(Cxx *X, Tok *t, Node *self, Decl *f) { Node *m; if (ISREF(f->ty)) return cx_refmember(X, t, self, f); m = cx_fieldnode(X, t, self, f); return cx_retype(X, m, xt_plain(X, f->ty)); }

typedef struct Meminit { struct Meminit *next; Tok *tok; Decl *field; Decl *base; Args *a; Node *list; int used; } Meminit;

static Meminit *cx_meminits(Cxx *X, Decl *f) { /* ": a(1), b{2}" */
    XC;
    Meminit *first = NULL, **e = &first;
    Class *c = f->in->d->cls;
    if (!accept(C, ':')) return NULL;
    for (;;) {
        Tok *t = C->t, *end, *stop;
        Decl *pk[16];
        int np = 0, count = 1, i, k;
        for (end = t; end->k != '(' && end->k != '{'; ) { if (end->k == '<') end = tok_angle(X, end); else if (kw(end) == KC_decltype) end = cx_skip(X, end + 1); else end++; }
        stop = cx_skip(X, end);
        if (stop->k == T_ELLIPSIS) { np = pk_find(X, t, stop, pk, 16); if (!np) cc_error(C, t, "there is no pack to expand here"); count = pk[0]->npack; }
        for (i = 0; i < count; i++) {
            Meminit *m = NEW(C, Meminit);
            Decl *d = NULL;
            Type *ty = NULL;
            for (k = 0; k < np; k++) pk[k]->discr = i;
            C->t = t;
            m->tok = t;
            if (t->k == T_ID && !kw(t) && (t[1].k == '(' || t[1].k == '{')) for (d = sc_find(c->d->sc, t->id); d && d->kind != D_FIELD; d = d->over) {}
            if (d) { next(C); m->field = d; }
            else {
                if (kw(t) == KC_decltype) { Specs s; cx_specs(X, &s, 0); ty = s.ty; } else { Name n; cx_name(X, &n, 1); ty = cx_nametype(X, &n); }
                if (!ty || !ISCLASS(ty)) cc_error(C, t, "'%.*s' is neither a member nor a base class", t->len, t->s);
                m->base = cx_class(ty)->d;
            }
            if (TK(X) == '{') m->list = cx_list(X); else { expect(C, '('); m->a = cc_alloc(C, sizeof *m->a); cx_args(X, m->a, ')'); }
            *e = m; e = &m->next;
        }
        for (k = 0; k < np; k++) pk[k]->discr = -1;
        if (np) C->t = stop + 1;
        if (!accept(C, ',')) return first;
    }
}

static Node *cx_stmtof(Cxx *X, Tok *t, Node *n, int from) { /* an expression that was put together, as a statement; NULL if there is nothing to do */
    if (!n) { X->ntemps = from; return NULL; }
    return nd_new(X->C, S_EXPR, t, NULL, cx_cleanup(X, t, n, from), NULL);
}

static Node *cx_initfrom(Cxx *X, Tok *t, Node *place, Type *ty, Meminit *m) {
    XC;
    if (m->list) { if (!m->list->i && !ISREF(ty) && !ag_isagg(X, ty)) return cx_defaultinit(X, t, place, ty, 1); return cx_initplace(X, t, place, ty, m->list, CF_EXPLICIT); }
    if (!m->a->n) return cx_defaultinit(X, t, place, ty, 1);
    if (ISCLASS(ty)) return cx_objat(X, t, cx_addr(X, t, place), cx_construct(X, t, xt_plain(X, ty), m->a->v, m->a->n, CF_EXPLICIT));
    if (m->a->n > 1) cc_error(C, t, "too many values");
    if (ty->kind == ARRAY && m->a->v[0]->op != N_STR) { Node *s = m->a->v[0]; if (cx_cat(s) != CAT_NEW && s->ty->kind == ARRAY) { cc_error(C, t, "an array cannot be initialized with another"); } }
    return cx_initplace(X, t, place, ty, m->a->v[0], CF_EXPLICIT);
}

/* If making the rest of the object throws, what is there already is destroyed: a declaration without code. */
static Node *st_decl(Cxx *X, Tok *t, Sym *s, int label) { Node *n = nd_new(X->C, S_DECL, t, NULL, NULL, NULL); n->sym = s; n->label = label; return n; }

static Node *cx_ehonly(Cxx *X, Tok *t, Node *place, Type *ty) {
    XC;
    Node *d;
    if (!cx_dtor(X, t, ty)) return NULL;
    d = nd_new(C, S_DECL, t, NULL, NULL, NULL);
    d->sym = sym_new(C, SY_VAR, NULL, C->base[INT]);
    d->sym->tok = t;
    d->sym->dtor = cx_destroy(X, t, place, 1);
    d->sym->access = 1; /* only when an exception passes */
    return d;
}

static void st_put(Node ***e, Node *n) { if (!n) return; **e = n; while (**e) *e = &(**e)->next; }

static Node *cx_copyelems(Cxx *X, Tok *t, Node *to, Node *from, Type *ty, int move, int assign) { /* one member as that of the other object; assign 0: a new object, 2: but not by explicit constructors (as g++ does for arrays), 3: each element may use them */
    XC;
    int cat = move ? CAT_XVAL : CAT_LVAL;
    if (ty->kind == ARRAY) {
        Type *e = ty;
        while (e->kind == ARRAY) e = e->base;
        if (!ISCLASS(e) || (assign == 1 ? cx_class(e)->trivassign : cx_class(e)->trivcopy)) return nd_new(C, N_ASSIGN, t, xt_plain(X, ty), cx_retype(X, to, xt_plain(X, ty)), cx_retype(X, from, xt_plain(X, ty)));
        { int64_t i; Node *r = NULL; if (ty->len > 4096) cc_error(C, t, "copying an array of %d objects is not supported", (int)ty->len); for (i = 0; i < ty->len; i++) { Node *b = cx_arrayelem(X, t, from, i); b->cat = (uint8_t)cat; r = cx_seq(X, t, r, cx_copyelems(X, t, cx_arrayelem(X, t, to, i), b, ty->base, move, assign ? assign : 2)); } return r; }
    }
    from = cx_retype(X, from, from->ty);
    from->cat = (uint8_t)cat;
    if (ISCLASS(ty)) {
        if (assign == 1) return cx_discard(X, t, cx_assignop(X, t, to, from));
        return cx_objat(X, t, cx_addr(X, t, to), cx_construct(X, t, xt_plain(X, ty), &from, 1, assign == 2 ? 0 : CF_EXPLICIT));
    }
    return nd_new(C, N_ASSIGN, t, xt_plain(X, ty), cx_retype(X, to, xt_plain(X, ty)), cx_rval(X, from));
}

static Node *cx_other(Cxx *X, Tok *t, Decl *f) { Node *n = cx_varnode(X, t, f->param->d); return n; }

/* The constructor of a base class that n calls is that for base classes. */
static Node *cx_basector(Cxx *X, Tok *t, Node *n, Decl *cls, int64_t off) {
    Node *k, *c;
    Decl *f;
    if (!n) return NULL;
    if (n->op == N_CALL) {
        f = n->x;
        if (!f || !f->isctor || f->in->d != cls || !n->sym || n->sym == f->sym2) return n;
        k = NEW(X->C, Node);
        *k = *n;
        k->sym = cx_fnsym(X, f, 2);
        if (cls->cls->hasvb) { Node *self = NEW(X->C, Node), *v = vt_param(X, t, cls->cls, off); *self = *n->a; v->next = n->a->next; self->next = v; k->a = self; }
        return k;
    }
    if (n->op != N_CAST && n->op != N_COMMA && n->op != N_OBJ) return n;
    k = NEW(X->C, Node);
    *k = *n;
    if (n->op == N_COMMA) { c = cx_basector(X, t, n->b, cls, off); if (c == n->b) k->a = cx_basector(X, t, n->a, cls, off); k->b = c; } else k->a = cx_basector(X, t, n->a, cls, off);
    return k->a == n->a && k->b == n->b ? n : k;
}

/* What a constructor does before its body. */
static Node *cx_ctorbegin(Cxx *X, Decl *f, Meminit *mi) {
    XC;
    Class *c = f->in->d->cls;
    Tok *t = f->tok;
    Node *first = NULL, **e = &first, *self = cx_selfnode(X, t);
    Meminit *m;
    Decl *d;
    int i, pass, copy = f->implicit || f->isdefaulted ? fn_iscopy(f) : 0;
    self = cx_retype(X, self, xt_plain(X, self->ty));
    for (m = mi; m; m = m->next) if (m->base == c->d) { /* another constructor does it */
        Node *r;
        if (m->list) r = cx_initplace(X, m->tok, self, c->ty, m->list, CF_EXPLICIT); else r = cx_objat(X, m->tok, cx_addr(X, m->tok, self), cx_construct(X, m->tok, c->ty, m->a->v, m->a->n, CF_EXPLICIT));
        st_put(&e, cx_stmtof(X, m->tok, r, 0));
        st_put(&e, cx_ehonly(X, t, self, c->ty));
        return first;
    }
    for (pass = 0; pass < 2; pass++) { /* virtual bases first, but only in a complete object; then the others */
        Node *vfirst = NULL, **ve = &vfirst, ***pe = pass ? &e : &ve;
        for (i = 0; i < (pass ? c->nbase : c->nvb); i++) {
            Base *b = pass ? &c->base[i] : &c->vb[i];
            Node *place, *r;
            int nt = X->ntemps;
            if (pass && b->isvirt) continue;
            place = nd_new(C, N_DEREF, t, b->cls->ty, cx_addbytes(X, t, cx_addr(X, t, self), nd_int(C, t, C->base[LONG], b->off), ty_ptr(C, b->cls->ty)), NULL);
            place->label = 2; place->i = b->off; /* the destructor for base classes, if something throws later */
            for (m = mi; m && m->base != b->cls; m = m->next) {}
            X->asbase = 1;
            if (m) { m->used = 1; r = cx_initfrom(X, m->tok, place, b->cls->ty, m); }
            else if (copy) { Node *o = cx_tobase(X, t, cx_other(X, t, f), b->cls->ty); o->cat = copy == 2 ? CAT_XVAL : CAT_LVAL; r = cx_objat(X, t, cx_addr(X, t, place), cx_construct(X, t, b->cls->ty, &o, 1, 0)); }
            else r = cx_defaultinit(X, t, place, b->cls->ty, 0);
            X->asbase = 0;
            r = cx_basector(X, t, r, b->cls, b->off);
            st_put(pe, cx_stmtof(X, t, r, nt));
            st_put(pe, cx_ehonly(X, t, place, b->cls->ty));
        }
        if (!pass && vfirst) { Node *s = nd_new(C, S_BLOCK, t, NULL, vfirst, NULL); s->label = 1; st_put(&e, s); } /* label 1: only in the variant for complete objects */
        if (!pass) for (i = 0; i < c->nvb; i++) { /* those are there from now on */
            Node *k = nd_new(C, N_DEREF, t, c->vb[i].cls->ty, cx_addbytes(X, t, cx_addr(X, t, self), nd_int(C, t, C->base[LONG], c->vb[i].off), ty_ptr(C, c->vb[i].cls->ty)), NULL);
            k->label = 2; k->i = c->vb[i].off;
            k = cx_ehonly(X, t, k, c->vb[i].cls->ty);
            if (k) { k->i = 1; st_put(&e, k); }
        }
    }
    if (c->poly || c->hasvb) st_put(&e, vt_set(X, t, f->in->d, self, 0));
    if (copy && c->isunion) { Node *o = cx_other(X, t, f); st_put(&e, nd_new(C, S_EXPR, t, NULL, nd_new(C, N_ASSIGN, t, c->ty, self, cx_retype(X, o, c->ty)), NULL)); return first; }
    for (m = mi; m; m = m->next) if (m->base && !m->used) { for (i = 0; i < c->nvb && c->vb[i].cls != m->base; i++) {} if (i == c->nvb) cc_error(C, m->tok, "'%s' is not a direct base class of '%s'", d_str(X, m->base), d_str(X, c->d)); }
    for (d = c->d->sc->first; d; d = d->next) if (d->kind == D_FIELD) {
        Node *place, *r = NULL;
        int nt = X->ntemps;
        if (!d->id && !(d->ty->kind == STRUCT)) continue;
        for (m = mi; m && m->field != d; m = m->next) {}
        if (d->to && !m) { if (d->from->init && !copy) { /* a member of an unnamed union that has a value of its own */ Meminit *q; int other = 0; for (q = mi; q; q = q->next) other |= q->field && q->field->to == d->to; if (!other) { place = cx_place(X, t, self, d); r = cx_initplace(X, t, place, d->ty, cx_memberinit(X, t, d->from, nd_new(C, N_DEREF, t, d->from->in->d->ty, cx_addbytes(X, t, cx_addr(X, t, self), nd_int(C, t, C->base[LONG], d->to->off), ty_ptr(C, d->from->in->d->ty)), NULL)), 0); st_put(&e, cx_stmtof(X, t, r, nt)); } } continue; }
        if (!d->id && !copy) continue;
        place = cx_place(X, t, self, d);
        if (m) r = cx_initfrom(X, m->tok, place, d->ty, m);
        else if (copy) {
            Node *o = cx_other(X, t, f);
            if (ISREF(d->ty)) r = nd_new(C, N_ASSIGN, t, place->ty, place, nd_rval(C, cx_refmember(X, t, o, d)));
            else r = cx_copyelems(X, t, place, cx_fieldnode(X, t, o, d), d->ty, copy == 2, 0);
        } else if (d->init) { if (c->isunion) { Meminit *q; int other = 0; for (q = mi; q; q = q->next) other |= q->field != NULL; if (other) continue; } r = cx_initplace(X, t, place, d->ty, cx_memberinit(X, t, d, self), d->init->k == '{' ? CF_EXPLICIT : 0); }
        else if (!c->isunion) { if (ISREF(d->ty)) cc_error(C, t, "the reference '%s' has no value", d_str(X, d)); r = cx_defaultinit(X, t, place, d->ty, 0); }
        st_put(&e, cx_stmtof(X, m ? m->tok : t, r, nt));
        if (!c->isunion && !ISREF(d->ty) && !d->to) st_put(&e, cx_ehonly(X, t, place, d->ty));
    }
    return first;
}

/* What a destructor does after its body: members and bases in the reverse order. */
static Node *cx_dtorend(Cxx *X, Decl *f, Node *cur) { /* cur: the body */
    XC;
    Class *c = f->in->d->cls;
    Tok *t = f->tok;
    Node *self = cx_selfnode(X, t), **step, *s;
    Decl *d;
    int i, n = 0, max = c->nvb + c->nbase, plain, *virt;
    self = cx_retype(X, self, xt_plain(X, self->ty));
    for (d = c->d->sc->first; d; d = d->next) max++;
    step = cc_alloc(C, (size_t)(max + 1) * sizeof *step); virt = cc_alloc(C, (size_t)(max + 1) * sizeof *virt);
#define BASE(cl, o) do { Node *p_ = nd_new(C, N_DEREF, t, (cl)->ty, cx_addbytes(X, t, cx_addr(X, t, self), nd_int(C, t, C->base[LONG], (o)), ty_ptr(C, (cl)->ty)), NULL); p_->label = 2; p_->i = (o); step[n++] = p_; } while (0)
    for (i = 0; i < c->nvb; i++) if (cx_dtor(X, t, c->vb[i].cls->ty)) { virt[n] = 1; BASE(c->vb[i].cls, c->vb[i].off); }
    for (i = 0; i < c->nbase; i++) if (!c->base[i].isvirt && cx_dtor(X, t, c->base[i].cls->ty)) BASE(c->base[i].cls, c->base[i].off);
#undef BASE
    if (!c->isunion) for (d = c->d->sc->first; d; d = d->next) if (d->kind == D_FIELD && !d->to && !ISREF(d->ty) && cx_dtor(X, t, d->ty)) step[n++] = cx_place(X, t, self, d);
    if (n && cur) { cur = nd_new(C, S_BLOCK, t, NULL, cur, NULL); cur->label = 3; }
    plain = fn_nothrow(X, f);
    { Node *first = cur, *last = cur;
      while (n--) {
        if (first && !plain) { /* also when something before it throws */
            Node *k = cx_ehonly(X, t, step[n], step[n]->ty);
            if (k) { k->i = virt[n]; k->next = first; first = last = nd_new(C, S_BLOCK, t, NULL, k, NULL); }
        }
        s = nd_new(C, S_EXPR, t, NULL, cx_destroy(X, t, step[n], 1), NULL);
        if (virt[n]) { s = nd_new(C, S_BLOCK, t, NULL, s, NULL); s->label = 1; }
        if (last) last->next = s; else first = s;
        last = s;
      }
      return first; }
}

static Node *cx_assignbody(Cxx *X, Decl *f) { /* operator= that copies member by member */
    XC;
    Class *c = f->in->d->cls;
    Tok *t = f->tok;
    Node *first = NULL, **e = &first, *self = cx_selfnode(X, t), *o, *r;
    int i, move = fn_iscopy(f) == 2;
    Decl *d;
    if (c->trivassign && !c->isunion && !c->empty && c->dsize < c->rec->size) { /* not the padding at the end: it may belong to a derived class */
        Type *b = ty_new(C, ARRAY, C->base[UCHAR]);
        Node *to = nd_new(C, N_DEREF, t, b, nd_cast(C, t, cx_addr(X, t, self), ty_ptr(C, b)), NULL), *from = nd_new(C, N_DEREF, t, b, nd_cast(C, t, cx_addr(X, t, cx_retype(X, cx_other(X, t, f), c->ty)), ty_ptr(C, b)), NULL);
        b->len = c->dsize;
        st_put(&e, nd_new(C, S_EXPR, t, NULL, nd_new(C, N_ASSIGN, t, b, to, from), NULL));
    } else if (c->trivassign || c->isunion) { if (!c->empty) st_put(&e, nd_new(C, S_EXPR, t, NULL, nd_new(C, N_ASSIGN, t, c->ty, self, cx_retype(X, cx_other(X, t, f), c->ty)), NULL)); }
    else {
        for (i = 0; i < c->nbase; i++) { o = cx_tobase(X, t, cx_other(X, t, f), c->base[i].cls->ty); st_put(&e, cx_stmtof(X, t, cx_copyelems(X, t, cx_tobase(X, t, self, c->base[i].cls->ty), o, c->base[i].cls->ty, move, 1), 0)); }
        for (d = c->d->sc->first; d; d = d->next) if (d->kind == D_FIELD && !d->to && (d->id || d->ty->kind == STRUCT)) st_put(&e, cx_stmtof(X, t, cx_copyelems(X, t, cx_place(X, t, self, d), cx_fieldnode(X, t, cx_other(X, t, f), d), d->ty, move, 1), 0));
    }
    r = nd_new(C, S_RETURN, t, NULL, cx_retype(X, cx_thisnode(X, t), f->ty->base), NULL);
    st_put(&e, r);
    return first;
}

static Meminit *cx_passon(Cxx *X, Decl *f) { /* an inherited constructor gives its parameters to that of the base class */
    Meminit *m = NEW(X->C, Meminit);
    const Param *p;
    m->tok = f->tok; m->base = f->to->in->d; m->a = NEW(X->C, Args);
    for (p = f->param; p; p = p->next) { Node *n = cx_varnode(X, f->tok, p->d); if (p->ty->cx != XT_LREF) { n = cx_retype(X, n, n->ty); n->cat = n->op == N_DEREF && !ISREF(p->ty) ? CAT_PASS : CAT_XVAL; } arg_put(X, m->a, n); }
    return m;
}

static Ident *cx_nrvo(Cxx *X, Decl *f) { /* the name of the variable that every "return" gives back, or NULL */
    Tok *t = f->body, *e = tok_body(X, t);
    Ident *id = NULL;
    for (; t < e; t++) {
        if (t->k == '[' && t[1].k != '[' && t[-1].k != T_ID && t[-1].k != ']' && t[-1].k != ')') { Tok *q = cx_skip(X, t); if (q->k == '(' ) q = cx_skip(X, q); while (q < e && q->k != '{' && q->k != ';' && q->k != ')') q++; if (q->k == '{') { t = cx_skip(X, q) - 1; continue; } } /* a lambda has its own */
        if (kw(t) != K_return) continue;
        if (t[1].k != T_ID || kw(t + 1) || t[2].k != ';' || (id && id != t[1].id)) return NULL;
        id = t[1].id;
    }
    return id;
}

static Sym *vt_deleting(Cxx *X, Decl *f);
static void fn_variants(Cxx *X, Decl *f, Sym *s) { /* the other names under which files from other compilers know it */
    Sym *a;
    if (!f->in->d->cls->hasvb) {
        a = sym_new(X->C, SY_FUNC, f->tok, s->ty);
        a->prelude = 0; a->name = cc_id(X->C, "f"); a->asmname = cx_mangle(X, f, 2); a->alias = s->asmname;
        a->external = 1; a->weak = s->weak; a->hidden = s->hidden;
        *X->C->funcend = a; X->C->funcend = &a->next;
    }
    if (f->isdtor && f->isvirtual) vt_deleting(X, f);
}

static void cx_funcbody(Cxx *X, Decl *f) {
    XC;
    CC saved = *C;
    Cxx was = *X;
    Param *p;
    Sym **e, *s, *l;
    Tok *t = f->tok;
    Node *body = NULL, **be = &body;
    if (f->defined || f->busy) return;
    if (X->inst > 900) cc_error(C, t, "templates are nested too deeply");
    f->busy = 1;
    if (!f->sym) cx_fnsym(X, f, 0);
    s = f->sym;
    X->fn = f;
    X->cls = f->in && f->in->kind == SC_CLASS ? f->in->d : f->isfriend || (f->bodysc && f->bodysc->up && f->bodysc->up->kind == SC_CLASS) ? f->bodysc && f->bodysc->up ? f->bodysc->up->d : NULL : NULL;
    X->lam = f->in && f->in->kind == SC_CLASS && f->in->d->islambda && !FN_MADEUP(f) ? f->in->d : NULL;
    X->uneval = X->dep = X->noangle = 0;
    X->temps = NULL; X->ntemps = X->ctemps = 0;
    X->thisp = X->vttp = X->retp = NULL;
    X->rvname = NULL; X->rvvar = NULL; X->retflag = NULL;
    X->live = NULL;
    X->inloop = X->inswitch = 0;
    X->autoret = cx_hasauto(f->ty->base); X->retty = X->autoret ? NULL : f->ty->base;
    C->fn = s; C->sw = NULL; C->vlapre = NULL; C->vlasp = NULL;
    s->labels = NULL;
    e = &s->params;
    s->params = NULL;
    /* the parameters that the program does not see come first */
    if (!X->autoret && xt_byref(X, f->ty->base)) { X->retp = sym_new(C, SY_VAR, NULL, ty_ptr(C, xt_plain(X, f->ty->base))); X->retp->isparam = 1; *e = X->retp; e = &X->retp->next; }
    if (f->in && f->in->kind == SC_CLASS && !f->isstatic) { X->thisp = sym_new(C, SY_VAR, NULL, ty_ptr(C, xt_qual(X, f->in->d->ty, f->isctor || f->isdtor ? 0 : f->ty->q & (Q_CONST | Q_VOLATILE)))); X->thisp->isparam = 1; *e = X->thisp; e = &X->thisp->next; }
    if ((f->isctor || f->isdtor) && f->in->d->cls->hasvb) { Sym *b = cx_fnsym(X, f, 2); X->vttp = sym_new(C, SY_VAR, NULL, ty_ptr(C, ty_ptr(C, C->base[CHAR]))); X->vttp->isparam = 1; b->vtt = X->vttp; }
    for (p = f->param; p; p = p->next) {
        Decl *d = p->d;
        Sym *q;
        if (ISCLASS(p->ty)) cx_wantclass(X, p->tok, p->ty);
        q = d->sym = sym_new(C, SY_VAR, NULL, xt_byref(X, p->ty) ? ty_ptr(C, xt_plain(X, p->ty)) : p->ty);
        q->tok = p->tok;
        q->name = p->id ? p->id : cc_id(C, "");
        q->isparam = 1;
        d->ty = p->ty;
        d->thisfn = f;
        if (xt_isempty(X, p->ty) && !xt_byref(X, p->ty)) { q->start = 1; } /* nothing is passed for it */
        *e = q; e = &q->next;
    }
    X->sc = X->fnsc = sc_new(X, SC_BLOCK, f->bodysc ? f->bodysc : f->in, f);
    if (f->body) {
        Meminit *mi = NULL;
        C->t = f->body;
        if (X->retp) X->rvname = cx_nrvo(X, f);
        if (KW(X) == KC_try) st_put(&be, cx_tryblock(X, f));
        else {
            if (f->isctor) { mi = cx_meminits(X, f); st_put(&be, cx_ctorbegin(X, f, mi)); }
            if (f->isdtor && (X->cls->cls->poly || X->cls->cls->hasvb)) st_put(&be, vt_set(X, t, X->cls, cx_selfnode(X, t), 0));
            if (TK(X) != '{') cc_error(C, C->t, "expected '{'");
            st_put(&be, cx_block(X));
        }
    } else if (f->isctor) st_put(&be, cx_ctorbegin(X, f, f->inherited ? cx_passon(X, f) : NULL));
    else if (f->isdtor) { if (X->cls->cls->poly || X->cls->cls->hasvb) st_put(&be, vt_set(X, t, X->cls, cx_selfnode(X, t), 0)); }
    else st_put(&be, cx_assignbody(X, f));
    if (f->isdtor) { /* "return" in the body leads to this end */
        Node *end = cx_dtorend(X, f, body);
        body = end ? end : NULL;
    }
    if (X->autoret) { /* no "return" with a value */
        if (!X->retty) X->retty = C->base[VOID];
        f->ty->base = X->retty;
        if (!X->retp) s->ty->base = X->retty;
    }
    for (l = s->labels; l; l = l->next) if (!l->val) cc_error(C, l->tok, "there is no label '%s'", l->name->s);
    if (X->retflag) { /* the object goes when a destructor throws after it was made */
        Node *k = nd_new(C, N_VAR, t, C->base[INT], NULL, NULL), *p = nd_new(C, N_VAR, t, X->retp->ty, NULL, NULL), *d, *f0;
        k->sym = X->retflag; p->sym = X->retp;
        d = cx_ehonly(X, t, nd_new(C, N_DEREF, t, X->retp->ty->base, p, NULL), X->retp->ty->base);
        d->sym->dtor = nd_ternary(C, t, nd_bin(C, t, O_NE, nd_rval(C, k), nd_int(C, t, C->base[INT], 0)), d->sym->dtor, nd_cast(C, t, nd_int(C, t, C->base[INT], 0), C->base[VOID]));
        X->retflag->init = NEW(C, Init); X->retflag->init->ty = C->base[INT]; X->retflag->init->n = nd_int(C, t, C->base[INT], 0); X->retflag->hasinit = 1;
        f0 = st_decl(X, t, X->retflag, 0);
        f0->next = d; d->next = body; body = f0;
    }
    s->body = nd_new(C, S_BLOCK, t, NULL, body, NULL);
    s->sret = X->retp != NULL;
    if (f->isctor || f->isdtor) { Sym *b = cx_fnsym(X, f, 2); if (b != s) { b->params = s->params; b->body = s->body; b->labels = s->labels; } }
    f->defined = 1;
    f->busy = 0;
    free(X->temps);
    { /* what belongs to the function around this one comes back, but not the lists that grew */
        Cxx now = *X;
        *X = was;
        X->todo = now.todo; X->ntodo = now.ntodo; X->ctodo = now.ctodo;
        X->sub = now.sub; X->csub = now.csub; X->mark = now.mark;
        X->nlambda = now.nlambda; X->nstat = now.nstat; X->inits = now.inits; X->initend = now.initend == &now.inits ? &X->inits : now.initend;
        X->tlsinits = now.tlsinits; X->tlsend = now.tlsend == &now.tlsinits ? &X->tlsinits : now.tlsend;
        X->tlsfn = now.tlsfn; X->tls = now.tls; X->ntls = now.ntls; X->ctls = now.ctls;
        X->vtabs = now.vtabs; X->nvtabs = now.nvtabs; X->cvtabs = now.cvtabs; X->typeinfo = now.typeinfo; X->tinfo = now.tinfo; X->thunks = now.thunks; X->lams = now.lams; X->neach = now.neach; X->inst = was.inst;
        C->t = saved.t; C->fn = saved.fn; C->sw = saved.sw; C->vlapre = saved.vlapre; C->vlasp = saved.vlasp;
    }
    if ((f->isctor || f->isdtor) && !s->isstatic && s->weak != 2) fn_variants(X, f, s);
}

/* ---- return ---- */

static Node *cx_return(Cxx *X, Tok *t) { /* after "return" */
    XC;
    Node *n = nd_new(C, S_RETURN, t, NULL, NULL, NULL), *v;
    Type *rt;
    int from = X->ntemps, name;
    n->x = X->live;
    if (accept(C, ';')) {
        if (X->autoret && !X->retty) X->retty = C->base[VOID];
        if (X->retty->kind != VOID && !X->fn->isctor && !X->fn->isdtor) cc_error(C, t, "'%s' returns a value", d_str(X, X->fn));
        return n;
    }
    name = TK(X) == T_ID && !KW(X) && C->t[1].k == ';';
    v = cx_expr(X);
    expect(C, ';');
    if (X->autoret) { /* the first one decides */
        Type *ty;
        if (v->op == X_LIST) cc_error(C, t, "'auto' cannot be made from a list");
        if (v->op == X_SET) v = cx_setnode(X, t, v, C->base[VOID]);
        ty = cx_autotype(X, t, X->fn->ty->base, v);
        if (X->retty && !xt_same(X->retty, ty)) cc_error(C, t, "this function returns '%s' and '%s'", xt_str(X, X->retty), xt_str(X, ty));
        if (!X->retty) {
            X->retty = ty;
            if (xt_byref(X, ty)) { X->retp = sym_new(C, SY_VAR, NULL, ty_ptr(C, xt_plain(X, ty))); X->retp->isparam = 1; X->retp->next = C->fn->params; C->fn->params = X->retp; C->fn->ty->base = C->base[VOID]; }
            else C->fn->ty->base = ty;
        }
    }
    rt = X->retty;
    if (rt->kind == VOID) { if (v->op == X_LIST || v->ty->kind != VOID) cc_error(C, t, "'%s' returns nothing", d_str(X, X->fn)); n->a = cx_cleanup(X, t, v, from); return n; }
    if (X->rvvar && name && v->x == X->rvvar) { n->a = NULL; return n; } /* it is there already */
    if (X->rvvar && name && v->op == N_DEREF && v->a->op == N_VAR && v->a->x == X->rvvar) return n;
    if (name && !ISREF(rt) && v->op != X_SET && ISCLASS(v->ty) && ISCLASS(rt)) { /* a variable that ends here is moved */
        Node *k = v;
        Decl *d;
        if (k->op == N_DEREF) k = k->a;
        d = k->op == N_VAR ? k->x : NULL;
        if (d && d->thisfn == X->fn && !d->isstatic && !(v->ty->q & (Q_CONST | Q_VOLATILE)) && !(ISREF(d->ty) && d->ty->cx == XT_LREF) && !(d->sym && d->sym->isglobal)) {
            Conv c;
            k = NEW(C, Node);
            *k = *v;
            k->cat = CAT_XVAL;
            c = cx_conv(X, k, rt, 0);
            if (c.rank && !c.ambiguous) v = k;
        }
    }
    v = v->op == X_LIST ? cx_convflags(X, t, v, rt, "return", 0) : cx_convert(X, t, v, rt, "return");
    if (X->retp) {
        Node *p = nd_new(C, N_VAR, t, X->retp->ty, NULL, NULL);
        p->sym = X->retp;
        v = cx_objat(X, t, p, v);
        { Sym *l; for (l = X->live; l && !(l->dtor && cx_throws(X, l->dtor)); l = l->outer) {}
          if (l && cx_dtor(X, t, rt)) {
            Node *k;
            if (!X->retflag) X->retflag = sym_new(C, SY_VAR, NULL, C->base[INT]);
            k = nd_new(C, N_VAR, t, C->base[INT], NULL, NULL); k->sym = X->retflag;
            v = nd_new(C, N_COMMA, t, C->base[VOID], v->ty->kind == VOID ? v : nd_new(C, N_CAST, t, C->base[VOID], v, NULL), nd_new(C, N_CAST, t, C->base[VOID], nd_new(C, N_ASSIGN, t, C->base[INT], k, nd_int(C, t, C->base[INT], 1)), NULL));
          } }
    }
    n->a = cx_cleanup(X, t, v, from);
    return n;
}

/* ---- statements ---- */

static Node *cx_block(Cxx *X) {
    XC;
    Tok *t = C->t;
    Node *b = nd_new(C, S_BLOCK, t, NULL, NULL, NULL), **e = &b->a;
    Scope *sc = X->sc;
    Sym *live = X->live, *vla = C->vlasp;
    b->vla = vla;
    X->sc = sc_new(X, SC_BLOCK, sc, X->fn);
    expect(C, '{');
    while (TK(X) != '}') {
        if (TK(X) == T_EOF) cc_error(C, t, "'{' without '}'");
        st_put(&e, cx_stmt(X));
    }
    next(C);
    if (C->vlasp != vla) b->post = 1;
    C->vlasp = vla;
    X->sc = sc;
    X->live = live;
    return b;
}

static Node *cx_condition(Cxx *X, Node ***pre, Decl **var) { /* in "if (..)" and so on: an expression, or a declaration with a value */
    XC;
    Tok *t = C->t;
    int from = X->ntemps;
    *var = NULL;
    if (cx_isdecl(X)) {
        Specs s;
        Dcl d;
        Decl *v;
        Node *init;
        memset(&d, 0, sizeof d);
        cx_specs(X, &s, 0);
        cx_declarator(X, s.ty, &d, 1);
        v = d_new(X, D_VAR, d.n.id, d.tok, d.ty);
        if (TK(X) == '{') init = cx_list(X); else { expect(C, '='); init = cx_assign(X); }
        st_put(pre, cx_localvar(X, d.tok, v, init, 1, 0));
        *var = v;
        return cx_varnode(X, t, v);
    }
    { Node *n = cx_expr(X); (void)from; return n; }
}

static Node *cx_sub(Cxx *X) { /* a statement with a scope of its own */
    XC;
    Scope *sc = X->sc;
    Sym *live = X->live;
    Tok *t = C->t;
    Node *n, *b;
    X->sc = sc_new(X, SC_BLOCK, sc, X->fn);
    n = cx_stmt(X);
    X->sc = sc;
    if (X->live == live) { if (n && n->next) return nd_new(C, S_BLOCK, t, NULL, n, NULL); return n; }
    X->live = live;
    b = nd_new(C, S_BLOCK, t, NULL, n, NULL);
    return b;
}

static Tok *st_skip(Cxx *X, Tok *t) { /* the end of the statement at t */
    int k = kw(t);
    if (t->k == '{') return cx_skip(X, t);
    if (k == K_if) { t++; if (kw(t) == KC_constexpr) t++; t = st_skip(X, cx_skip(X, t)); if (kw(t) == K_else) t = st_skip(X, t + 1); return t; }
    if (k == K_while || k == K_for || k == K_switch) return st_skip(X, cx_skip(X, t + 1));
    if (k == K_do) { t = st_skip(X, t + 1); return cx_skip(X, t + 1) + 1; }
    if (k == KC_try) { t = cx_skip(X, t + 1); while (kw(t) == KC_catch) t = cx_skip(X, cx_skip(X, t + 1)); return t; }
    if (t->k == '[' && t[1].k == '[') return st_skip(X, cx_skip(X, t));
    if (k == K_case || k == K_default) { while (t->k != ':') { if (t->k == T_EOF) return t; t++; } return st_skip(X, t + 1); }
    while (t->k != ';') { if (t->k == T_EOF) cc_error(X->C, t, "unexpected end"); if (t->k == '(' || t->k == '{' || t->k == '[') t = cx_skip(X, t); else t++; }
    return t + 1;
}

static Node *cx_rangefor(Cxx *X, Tok *t, Node *init); /* "for (x : list)", C->t after the declaration's '(' */

static Node *cx_stmt(Cxx *X) {
    XC;
    Tok *t = C->t;
    Node *n, *v, *each = NULL, *pre = NULL, **pe = &pre;
    Decl *var;
    Scope *sc = X->sc;
    Sym *live = X->live, *vla = C->vlasp;
    int k = kw(t), save, savesw, from = X->ntemps;
    switch (t->k) {
    case '{': return cx_block(X);
    case ';': next(C); return NULL;
    case '[': if (t[1].k == '[') { Attr a = {0}; cx_attrs(X, &a, NULL); return cx_stmt(X); } break;
    }
    if (t->k == T_ID && !k && t[1].k == ':') {
        Sym *s = ps_label(C, t);
        if (s->val) cc_error(C, t, "label '%s' is there twice", t->id->s);
        s->val = 1;
        next(C); next(C);
        n = nd_new(C, S_LABEL, t, NULL, NULL, NULL);
        n->sym = s; s->outer = X->live; n->x = X->live;
        n->vla = C->vlasp;
        n->a = TK(X) == '}' ? NULL : cx_stmt(X);
        if (n->a && n->a->next) { n->next = n->a->next; n->a->next = NULL; }
        return n;
    }
    switch (k) {
    case K_attribute: { Attr a = {0}; Tok *was = C->t; pd_attr(C, &a); if (cx_isdecl(X)) { C->t = was; break; } return cx_stmt(X); }
    case K_if: {
        int cexpr;
        next(C);
        cexpr = cx_acceptkw(X, KC_constexpr);
        expect(C, '(');
        X->sc = sc_new(X, SC_BLOCK, sc, X->fn);
        { Tok *q = C->t; int d = 0; for (; !(q->k == ')' && !d) && q->k != ';' && q->k != T_EOF; q++) { if (q->k == '(' || q->k == '{' || q->k == '[') q = cx_skip(X, q) - 1; } if (q->k == ';') { st_put(&pe, cx_stmt(X)); } } /* if (init; condition) */
        v = cx_condition(X, &pe, &var);
        if (cexpr) { /* the other branch is not even looked at */
            int64_t c = cx_constval(X, t, cx_cond(X, t, v), C->base[BOOL]);
            expect(C, ')');
            if (c) { st_put(&pe, cx_sub(X)); if (KW(X) == K_else) C->t = st_skip(X, C->t + 1); }
            else { C->t = st_skip(X, C->t); if (cx_acceptkw(X, K_else)) st_put(&pe, cx_sub(X)); }
            n = nd_new(C, S_BLOCK, t, NULL, pre, NULL);
            X->sc = sc; X->live = live;
            return n;
        }
        v = cx_fullcond(X, t, v, from);
        expect(C, ')');
        n = nd_new(C, S_IF, t, NULL, v, NULL);
        n->b = cx_sub(X);
        if (cx_acceptkw(X, K_else)) n->c = cx_sub(X);
        X->sc = sc; X->live = live;
        if (!pre) return n;
        st_put(&pe, n);
        return nd_new(C, S_BLOCK, t, NULL, pre, NULL);
    }
    case K_while: case K_do: case K_for:
        next(C);
        X->sc = sc_new(X, SC_BLOCK, sc, X->fn);
        n = nd_new(C, S_LOOP, t, NULL, NULL, NULL); /* as in parse.c */
        n->vla = vla;
        if (k == K_while) {
            expect(C, '(');
            v = cx_condition(X, &pe, &var);
            v = cx_fullcond(X, t, v, from);
            expect(C, ')');
            if (var) { /* made anew each time: for (;;) { T x = ..; if (!x) break; .. } */
                Node *br = nd_new(C, S_BREAK, t, NULL, NULL, NULL), *i = nd_new(C, S_IF, t, NULL, nd_lnot(C, t, v), br);
                st_put(&pe, i);
            } else n->a = v;
        }
        if (k == K_for) {
            Tok *q;
            int range = 0, depth = 0;
            expect(C, '(');
            for (q = C->t; q->k != T_EOF; q++) { if (q->k == '(' || q->k == '[' || q->k == '{') { q = cx_skip(X, q) - 1; continue; } if (q->k == ')') break; if (q->k == '?') depth++; if (q->k == ':' && !depth--) { range = 1; break; } if (q->k == ':') continue; if (q->k == ';') { depth = 0; } }
            if (range) { /* perhaps with a statement before it */
                Node *r;
                for (q = C->t; q->k != ':' && q->k != ';'; q++) if (q->k == '(' || q->k == '[' || q->k == '{') q = cx_skip(X, q) - 1;
                if (q->k == ';') st_put(&pe, cx_stmt(X));
                r = cx_rangefor(X, t, pre);
                X->sc = sc; X->live = live;
                return r;
            }
            st_put(&pe, cx_isdecl(X) ? cx_localdecl(X) : cx_stmt(X));
            n->d = NULL;
            if (TK(X) != ';') {
                Node *cpre = NULL, **ce = &cpre;
                v = cx_condition(X, &ce, &var);
                if (var) { /* for (; T x = ..; i) s: for (;; i) { T x = ..; if (!x) break; s } */
                    if (var->ty->kind == STRUCT) cc_error(C, t, "an object as the condition of 'for' is not supported"); /* i would come after its end */
                    st_put(&ce, nd_new(C, S_IF, t, NULL, nd_lnot(C, t, v), nd_new(C, S_BREAK, t, NULL, NULL, NULL)));
                    each = cpre;
                } else n->a = cx_fullcond(X, t, v, from);
            }
            expect(C, ';');
            if (TK(X) != ')') { Tok *at = C->t; v = cx_expr(X); n->c = cx_cleanup(X, at, cx_discard(X, at, v), from); }
            expect(C, ')');
        }
        save = X->inloop; X->inloop = 1;
        { Sym *b = X->live; n->x = b; C->inloop = 1; }
        if (k == K_while && pre) { st_put(&pe, cx_sub(X)); n->b = nd_new(C, S_BLOCK, t, NULL, pre, NULL); pre = NULL; } else n->b = cx_sub(X);
        if (each) { Node *l = each; while (l->next) l = l->next; l->next = n->b; n->b = nd_new(C, S_BLOCK, t, NULL, each, NULL); }
        X->inloop = save;
        if (k == K_do) {
            n->post = 1;
            if (KW(X) != K_while) cc_error(C, C->t, "expected 'while'");
            next(C);
            expect(C, '(');
            n->a = cx_fullcond(X, t, cx_expr(X), from);
            expect(C, ')');
            expect(C, ';');
        }
        X->sc = sc; X->live = live;
        if (!pre) return n;
        st_put(&pe, n);
        return nd_new(C, S_BLOCK, t, NULL, pre, NULL);
    case K_switch: {
        Node *old = C->sw;
        next(C);
        expect(C, '(');
        X->sc = sc_new(X, SC_BLOCK, sc, X->fn);
        { Tok *q = C->t; for (; q->k != ')' && q->k != ';' && q->k != T_EOF; q++) if (q->k == '(' || q->k == '{' || q->k == '[') q = cx_skip(X, q) - 1; if (q->k == ';') st_put(&pe, cx_stmt(X)); }
        v = cx_condition(X, &pe, &var);
        v = cx_rval(X, cx_operand(X, t, v, NULL));
        if (!xt_isint(v->ty) && !ISENUM(v->ty)) cc_error(C, t, "'switch' needs an integer");
        if (!(ISENUM(v->ty) && xt_enum(v->ty)->scoped)) v = cx_cast1(X, t, v, xt_promoted(X, v->ty));
        else if (v->ty->kind < INT) v = nd_cast(C, t, v, C->base[INT]);
        expect(C, ')');
        n = nd_new(C, S_SWITCH, t, NULL, cx_cleanup(X, t, v, from), NULL);
        n->vla = vla;
        C->sw = n;
        savesw = X->inswitch; X->inswitch = 1;
        n->b = cx_sub(X);
        X->inswitch = savesw;
        C->sw = old;
        X->sc = sc; X->live = live;
        if (!pre) return n;
        st_put(&pe, n);
        return nd_new(C, S_BLOCK, t, NULL, pre, NULL);
    }
    case K_case: case K_default:
        next(C);
        if (!C->sw) cc_error(C, t, "'%s' outside of 'switch'", t->id->s);
        n = nd_new(C, S_CASE, t, NULL, NULL, NULL);
        if (k == K_case) {
            Node *p;
            int kind = C->sw->a->ty->kind;
            n->i = n->hi = wrap(kind, cx_constval(X, t, cx_condexpr(X), NULL));
            if (accept(C, T_ELLIPSIS)) n->hi = wrap(kind, cx_constval(X, t, cx_condexpr(X), NULL));
            for (p = C->sw->c; p; p = p->b) if (p->i <= n->hi && n->i <= p->hi) cc_error(C, t, "this case is there twice");
            n->b = C->sw->c;
            C->sw->c = n;
        } else { if (C->sw->d) cc_error(C, t, "'default' is there twice"); C->sw->d = n; }
        expect(C, ':');
        n->a = TK(X) == '}' ? NULL : cx_stmt(X);
        if (n->a && n->a->next) { n->next = n->a->next; n->a->next = NULL; }
        return n;
    case K_break: next(C); if (!X->inloop && !X->inswitch) cc_error(C, t, "'break' outside of a loop"); expect(C, ';'); return nd_new(C, S_BREAK, t, NULL, NULL, NULL);
    case K_continue: next(C); if (!X->inloop) cc_error(C, t, "'continue' outside of a loop"); expect(C, ';'); return nd_new(C, S_CONTINUE, t, NULL, NULL, NULL);
    case K_goto:
        next(C);
        n = nd_new(C, S_GOTO, t, NULL, NULL, NULL);
        if (accept(C, '*')) n->a = cx_rval(X, cx_expr(X));
        else { if (TK(X) != T_ID) cc_error(C, C->t, "expected a label"); n->sym = ps_label(C, C->t); next(C); }
        n->x = X->live;
        expect(C, ';');
        return n;
    case K_return: next(C); return cx_return(X, t);
    case KC_try: return cx_try(X);
    case K_asm: return ph_asm(C);
    case K_static_assert: cx_staticassert(X); return NULL;
    }
    if (cx_isdecl(X)) return cx_localdecl(X);
    v = cx_expr(X);
    expect(C, ';');
    return cx_exprstmt(X, t, v, from);
}
