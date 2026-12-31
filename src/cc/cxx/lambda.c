/* Lambdas. Each is an object of a class of its own, whose members are what it captures; its operator() has the body.
   The body is read at once, and each variable of the function around it that is used adds a member. */

typedef struct LamSeen { struct LamSeen *next; Tok *t; Decl *fn, *cls, *lam; int each; Tok *end; } LamSeen; /* tokens can be read twice, but the class is the same */

static Node *lam_self(Cxx *X, Tok *t) { /* the object, in its operator() */
    XC;
    Node *n = nd_new(C, N_VAR, t, X->thisp->ty, NULL, NULL);
    n->sym = X->thisp;
    return nd_deref(C, t, nd_rval(C, n));
}

static Cap *cap_add(Cxx *X, Tok *t, Class *c, Ident *id, Type *ty, Decl *var, int byref, int isthis) {
    XC;
    Cap *k = NEW(C, Cap), **e = &c->cap;
    Decl *f = d_new(X, D_FIELD, id, t, ty);
    Type *ft = ISREF(ty) ? ty_ptr(C, ty->base) : ty;
    int64_t off, size;
    int al;
    if (!ISREF(ty)) cx_complete(X, t, ty);
    size = ty_size(C, t, ft); al = ty_align(C, t, ft);
    off = ALIGN(c->dsize, al);
    while (emp_type(X, ft, off, c, 0)) off += al;
    f->off = off;
    f->access = 2;
    f->fld = cl_field(X, c, id, t, ft, off);
    emp_type(X, ft, off, c, 1);
    c->dsize = off + size;
    if (al > c->rec->align) c->rec->align = al;
    sc_add(X, c->d->sc, f);
    k->id = id; k->var = var; k->field = f; k->byref = byref; k->isthis = isthis;
    while (*e) e = &(*e)->next;
    return *e = k;
}

static Cap *cap_var(Cxx *X, Tok *t, Class *c, Decl *d, int byref) {
    Type *ty = xt_noref(d->ty);
    Cap *k;
    for (k = c->cap; k; k = k->next) if (k->var == d) return k;
    if (ty->kind == ARRAY && ty->vsize && !byref) cc_error(X->C, t, "an array of variable size cannot be copied into a lambda");
    return cap_add(X, t, c, d->id && d->id->len ? d->id : cc_id(X->C, "v:"), byref ? xt_ref(X, ty, 0) : ty, d, byref, 0);
}

static int lam_const(Cxx *X, Decl *d) { return d->val && d->sym && !d->sym->isglobal && cx_constvar(X, d) && !ISREF(d->ty) && xt_isscalar(d->ty) && cx_isconst(X, d->val); } /* its value is known, so that it need not be there */

static Node *cx_capture(Cxx *X, Tok *t, Decl *d) {
    Class *c = X->lam ? X->lam->cls : NULL;
    Cap *k = NULL;
    Node *n;
    if (c) for (k = c->cap; k && k->var != d; k = k->next) {}
    if (!k) {
        if (lam_const(X, d) || (d->isconstexpr && d->val && !c)) return NULL;
        if (!c) cc_error(X->C, t, "'%s' belongs to the function around this class", d_str(X, d));
        if (!c->capdef) { if (d->isconstexpr) return NULL; cc_error(X->C, t, "'%s' is not captured", d_str(X, d)); }
        if (c->complete) cc_error(X->C, t, "'%s' is not captured", d_str(X, d));
        k = cap_var(X, t, c, d, c->capdef == 2);
    }
    if (!X->thisp) cc_error(X->C, t, "'%s' is not captured", d_str(X, d));
    n = cx_fieldnode(X, t, lam_self(X, t), k->field);
    n->dty = d->ty;
    return n;
}

static Node *cx_capthis(Cxx *X, Tok *t) {
    XC;
    Class *c = X->lam->cls;
    Cap *k;
    Node *n;
    if (!c->thisty) return NULL;
    for (k = c->cap; k && !k->isthis; k = k->next) {}
    if (!k) {
        if (!c->capdef || c->complete) { if (X->uneval) return nd_new(C, N_ICONST, t, c->thisty, NULL, NULL); cc_error(C, t, "'this' is not captured"); }
        k = cap_add(X, t, c, cc_id(C, "this:"), c->thisty, NULL, 0, 1);
    }
    if (!X->thisp) return NULL;
    n = cx_fieldnode(X, t, lam_self(X, t), k->field);
    if (k->isthis == 2) return cx_addr(X, t, n);
    return cx_retype(X, nd_rval(C, cx_retype(X, n, xt_plain(X, n->ty))), c->thisty);
}

static Node *lam_object(Cxx *X, Tok *t, Decl *d) { /* the value: an object with what is captured here */
    XC;
    Class *c = d->cls;
    Node *var, *o = cx_newobj(X, t, c->ty, &var), *k;
    Cap *a;
    for (a = c->cap; a; a = a->next) {
        Node *place = cx_place(X, t, var, a->field), *v;
        if (a->isthis) { v = cx_thisnode(X, t); if (!v) cc_error(C, t, "there is no 'this' here"); if (a->isthis == 2) v = nd_deref(C, t, v); else v = cx_retype(X, v, a->field->ty); }
        else if (a->init) v = a->init;
        else v = cx_varnode(X, t, a->var);
        if (a->field->ty->kind == ARRAY) k = cx_copyelems(X, t, place, v, a->field->ty, 0, 0);
        else k = cx_initplace(X, t, place, a->field->ty, v, CF_EXPLICIT);
        o->a = cx_seq(X, t, o->a, nd_new(C, N_CAST, t, C->base[VOID], k, NULL));
    }
    X->ntemp++;
    return o;
}

static void lam_scan(Cxx *X, Class *c, Tok *t, Tok *e, const Scope *psc) { /* a generic lambda is read later: what does it use? */
    Decl *fn = X->fn;
    for (; t < e; t++) {
        DSet *s;
        Decl *d;
        int i;
        Decl *was = X->lam;
        if (kw(t) == KC_this) { if (c->thisty) { Cap *k; for (k = c->cap; k && !k->isthis; k = k->next) {} if (!k) cap_add(X, t, c, cc_id(X->C, "this:"), c->thisty, NULL, 0, 1); } continue; }
        if (t->k != T_ID || kw(t) || t[-1].k == '.' || t[-1].k == T_ARROW || t[-1].k == T_SCOPE) continue;
        s = look_up(X, t->id, 0);
        d = look_one(s);
        if (!d) continue;
        if ((d->kind == D_FIELD || (d->kind == D_FUNC && d->in && d->in->kind == SC_CLASS && !d->isstatic)) && c->thisty) { Cap *k; for (k = c->cap; k && !k->isthis; k = k->next) {} if (!k) cap_add(X, t, c, cc_id(X->C, "this:"), c->thisty, NULL, 0, 1); continue; }
        for (i = 0; i < (d->kind == D_PACK && d->sub == TA_VAL ? d->npack : 1); i++) {
            Decl *v = d->kind == D_PACK && d->sub == TA_VAL ? d->pack[i] : d;
            if (!v || v->kind != D_VAR || !v->in || !v->thisfn || v->in == psc || (v->in->kind != SC_BLOCK && v->in->kind != SC_PARAM) || v->isstatic || (v->sym && v->sym->isglobal) || lam_const(X, v)) continue;
            cap_var(X, t, c, v, c->capdef == 2);
        }
        X->lam = was;
    }
    (void)fn;
}

static Tok *lam_tok(Tok *to, const Tok *like, int k, const char *s, Ident *id) { *to = *like; to->k = (uint8_t)k; to->s = s; to->len = (int)strlen(s); to->id = id; return to + 1; }

static void lam_pointer(Cxx *X, Decl *d, Type *to) { /* a generic lambda without captures becomes a pointer of type to: the function that does it */
    XC;
    Decl *q, *conv;
    Type *ty;
    Tok *w, *t = d->tok;
    for (q = sc_find(d->sc, X->i_conv); q; q = q->over) if (xt_same(q->ty->base, to)) return;
    if (!cx_pick(X, look_in(X, d->sc, cc_id(C, "__invoke"), 0), to->base)) return;
    ty = ty_new(C, FUNC, xt_plain(X, to));
    ty->q = Q_CONST; ty->nothrow = 1;
    conv = d_new(X, D_FUNC, X->i_conv, t, ty);
    w = cc_alloc(C, 7 * sizeof *w);
    lam_tok(w, t, ';', ";", NULL); lam_tok(w + 1, t, '{', "{", NULL); lam_tok(w + 2, t, T_ID, "return", cc_id(C, "return")); lam_tok(w + 3, t, T_ID, "__invoke", cc_id(C, "__invoke")); lam_tok(w + 4, t, ';', ";", NULL); lam_tok(w + 5, t, '}', "}", NULL); lam_tok(w + 6, t, T_EOF, "", NULL);
    conv->isconv = 1; conv->isinline = 1; conv->isconstexpr = 1; conv->body = w + 1; conv->bodysc = d->sc; conv->thisfn = NULL;
    sc_add(X, d->sc, conv);
}

static void tm_sig(Cxx *X, Decl *t);
static void lam_number(Cxx *X, Decl *d, Decl *f) { /* the how manieth with these parameters in its function; f: its operator() */
    LamSeen *s;
    d->discr = 1;
    for (s = X->lams; s; s = s->next) if (s->fn == X->fn) {
        Decl *g = look_one(look_in(X, s->lam->sc, cc_id(X->C, "operator()"), 0));
        const Field *p, *q;
        if (!g || g->kind != f->kind) continue;
        if (g->kind == D_TMPL) { tm_sig(X, f); tm_sig(X, g); }
        if (!f->ty || !g->ty || !f->ty->variadic != !g->ty->variadic) continue;
        for (p = f->ty->params, q = g->ty->params; p && q && xt_same(p->ty, q->ty); p = p->next, q = q->next) {}
        if (!p && !q) d->discr++;
    }
}

static Node *cx_lambda(Cxx *X) {
    XC;
    Tok *t = C->t, *from, *to, *q, *quals;
    LamSeen *seen;
    Decl *d, *f = NULL;
    Class *c;
    Scope *sc = X->sc, *cs, *psc;
    Param *par = NULL;
    Type *ret = NULL, *ty;
    int var = 0, mut = 0, generic = 0, na = X->noangle, noex = 0;
    Cap *k;
    for (seen = X->lams; seen; seen = seen->next) if (seen->t == t && seen->fn == X->fn && seen->cls == X->cls && seen->each == X->each) { C->t = seen->end; return lam_object(X, t, seen->lam); }
    X->noangle = 0;
    d = cl_new(X, sc, NULL, t, 0);
    c = d->cls;
    d->islambda = 1;
    c->isclosure = 1;
    c->busy = 1;
    if (!X->fn) d->isstatic = 1;
    if (X->fn) X->fn->nlam++; else d->discr = ++X->nlambda;
    c->thisty = X->lam && X->fn && X->fn->in == X->lam->sc ? X->lam->cls->thisty : X->thisp ? X->thisp->ty : NULL;
    cs = sc_new(X, SC_BLOCK, sc, X->fn); /* the names of "[x = 1]" */
    /* [captures] */
    next(C);
    while (TK(X) != ']') {
        int byref = 0;
        Tok *at = C->t;
        if (TK(X) == '=' && (at[1].k == ',' || at[1].k == ']')) { c->capdef = 1; next(C); }
        else if (TK(X) == '&' && (at[1].k == ',' || at[1].k == ']')) { c->capdef = 2; next(C); }
        else if (KW(X) == KC_this) { next(C); if (!c->thisty) cc_error(C, at, "there is no 'this' here"); cap_add(X, at, c, cc_id(C, "this:"), c->thisty, NULL, 0, 1); }
        else if (TK(X) == '*' && kw(at + 1) == KC_this) { next(C); next(C); if (!c->thisty) cc_error(C, at, "there is no 'this' here"); cap_add(X, at, c, cc_id(C, "this:"), xt_plain(X, c->thisty->base), NULL, 0, 2); }
        else {
            Ident *id;
            if (accept(C, '&')) byref = 1;
            if (TK(X) != T_ID || KW(X)) cc_error(C, C->t, "expected the name of a variable");
            id = C->t->id;
            next(C);
            if (TK(X) == '=' || TK(X) == '(' || TK(X) == '{') { /* a variable of its own */
                Vinit vi;
                Decl *v = d_new(X, D_VAR, id, at, NULL);
                Type *vt;
                cx_parseinit(X, &vi);
                if (vi.form == 2) { if (vi.a->n != 1) cc_error(C, at, "expected one value"); vi.v = vi.a->v[0]; }
                if (vi.form == 3 && vi.v->i == 1) vi.v = vi.v->a;
                if (vi.v->op == X_SET) vi.v = cx_setnode(X, at, vi.v, C->base[VOID]);
                vt = byref ? xt_ref(X, vi.v->ty, 0) : cx_autotype(X, at, X->t_auto, vi.v);
                v->ty = vt;
                sc_add(X, cs, v);
                v->thisfn = X->fn;
                cap_add(X, at, c, id, vt, v, byref, 0)->init = vi.v;
            } else {
                Decl *v = look_one(look_up(X, id, 0));
                int i;
                if (!v || (v->kind != D_VAR && v->kind != D_PACK)) cc_error(C, at, "'%s' is no variable of this function", id->s);
                if (v->kind == D_PACK) { if (TK(X) == T_ELLIPSIS) { next(C); for (i = 0; i < v->npack; i++) cap_var(X, at, c, v->pack[i], byref); } else cap_var(X, at, c, cx_elem(X, at, v), byref); }
                else { if (v->in->kind != SC_BLOCK && v->in->kind != SC_PARAM) cc_error(C, at, "'%s' is no variable of this function", id->s); cap_var(X, at, c, v, byref); }
            }
        }
        if (!accept(C, ',')) break;
    }
    expect(C, ']');
    /* (parameters) */
    from = C->t;
    if (TK(X) == '(') { Tok *e = cx_skip(X, from); int depth = 0; for (q = from; q < e; q++) { if (kw(q) == KC_decltype) { q = cx_skip(X, q + 1) - 1; continue; } if (q->k == '[' || q->k == '{') depth++; if (q->k == ']' || q->k == '}') depth--; if (!depth && kw(q) == K_auto) generic++; } }
    psc = sc_new(X, SC_PARAM, cs, NULL);
    X->sc = psc;
    if (TK(X) == '(') {
        if (generic) C->t = cx_skip(X, from);
        else { next(C); par = cx_params(X, &var); }
    }
    quals = C->t;
    for (;;) {
        if (KW(X) == KC_mutable) { mut = 1; next(C); }
        else if (KW(X) == KC_constexpr) next(C);
        else if (KW(X) == KC_noexcept) { next(C); noex = 1; if (TK(X) == '(') { if (generic) C->t = cx_skip(X, C->t); else { next(C); noex = cx_constval(X, t, cx_cond(X, t, cx_condexpr(X)), C->base[BOOL]) != 0; expect(C, ')'); } } }
        else if (KW(X) == K_attribute || (TK(X) == '[' && C->t[1].k == '[')) { Attr a = {0}; cx_attrs(X, &a, NULL); }
        else break;
    }
    if (TK(X) == T_ARROW) { next(C); if (generic) { while (TK(X) != '{') { if (TK(X) == '(') C->t = cx_skip(X, C->t); else if (TK(X) == T_EOF) cc_error(C, t, "expected '{'"); else next(C); } } else ret = cx_typeid(X); }
    if (TK(X) != '{') cc_error(C, C->t, "expected '{'");
    to = cx_skip(X, C->t);
    if (generic) { /* template <class auto:1, ..> auto operator()(auto:1 a, ..) const {..} */
        Tok *w = cc_alloc(C, (size_t)(to - from + 16) * sizeof *w), *o = w;
        Tmpl *m = NEW(C, Tmpl);
        TParam **e = &m->par;
        Tok *pe = cx_skip(X, from);
        int n = 0;
        char name[24];
        o = lam_tok(o, t, ';', ";", NULL);
        m->from = o;
        { Ident *a = cc_id(C, "auto"), *b = cc_id(C, "operator"); o = lam_tok(o, t, T_ID, "auto", a); o = lam_tok(o, t, T_ID, "operator", b); }
        o = lam_tok(o, t, '(', "(", NULL); o = lam_tok(o, t, ')', ")", NULL);
        for (q = from; q < pe; q++) {
            if (kw(q) == KC_decltype) { Tok *z = cx_skip(X, q + 1); while (q < z) *o++ = *q++; q--; continue; }
            if (kw(q) == K_auto) {
                TParam *p = NEW(C, TParam);
                Ident *id;
                int dep = 0;
                Tok *z;
                snprintf(name, sizeof name, "auto:%d", ++n);
                id = cc_id(C, name);
                p->kind = TA_TYPE; p->id = id; p->at = n - 1; p->depth = 0;
                for (z = q + 1; z < pe && !(!dep && (z->k == ',' || z->k == ')')); z++) { if (z->k == '(') dep++; if (z->k == ')') dep--; if (z->k == '=') break; if (z->k == T_ELLIPSIS) { p->pack = 1; break; } }
                *e = p; e = &p->next;
                o = lam_tok(o, q, T_ID, id->s, id);
                o[-1].sp = q->sp;
                continue;
            }
            *o++ = *q;
        }
        if (!mut) o = lam_tok(o, t, T_ID, "const", cc_id(C, "const"));
        for (q = quals; q < to; q++) { if (q < C->t && (kw(q) == KC_mutable || kw(q) == KC_constexpr)) continue; *o++ = *q; }
        o = lam_tok(o, t, ';', ";", NULL);
        o = lam_tok(o, t, T_EOF, "", NULL);
        m->npar = n;
        m->sc = cs;
        m->member = d;
        f = d_new(X, D_TMPL, cc_id(C, "operator()"), t, NULL);
        f->sub = D_FUNC; f->t = m; f->isinline = 1; f->isconstexpr = 1;
        sc_add(X, d->sc, f);
        if (X->fn) lam_number(X, d, f);
        if (!c->cap && !c->capdef) { /* the same without an object, for lam_pointer */
            Tok *v = cc_alloc(C, (size_t)(o - w + 1) * sizeof *v);
            Tmpl *k2 = NEW(C, Tmpl);
            Decl *inv;
            int skip = 0;
            *k2 = *m;
            memcpy(v, w, (size_t)(o - w) * sizeof *v);
            lam_tok(v + 1, t, ';', ";", NULL); lam_tok(v + 2, t, T_ID, "static", cc_id(C, "static")); lam_tok(v + 3, t, T_ID, "auto", cc_id(C, "auto")); lam_tok(v + 4, t, T_ID, "__invoke", cc_id(C, "__invoke"));
            if (!mut) for (q = cx_skip(X, v + 5); q < v + (o - w); q++) { if (!skip) { skip = 1; } q[0] = q[1]; if (q[0].k == T_EOF) break; }
            k2->from = v + 2;
            inv = d_new(X, D_TMPL, cc_id(C, "__invoke"), t, NULL);
            inv->sub = D_FUNC; inv->t = k2; inv->isinline = 1; inv->isconstexpr = 1; inv->isstatic = 1;
            sc_add(X, d->sc, inv);
        }
        if (c->capdef) { X->sc = psc; for (q = from; q < pe; q++) if (q->k == T_ID && !kw(q) && (q[1].k == ',' || q[1].k == ')' || q[1].k == '=')) { Decl *v = d_new(X, D_VAR, q->id, q, C->base[INT]); sc_add(X, psc, v); } lam_scan(X, c, C->t, to, psc); }
        C->t = to;
    } else {
        Field **e;
        Param *p;
        ty = ty_new(C, FUNC, ret ? ret : X->t_auto);
        ty->variadic = var;
        for (e = &ty->params, p = par; p; p = p->next) { Field *n = NEW(C, Field); n->ty = p->ty; *e = n; e = &n->next; }
        cx_fntype(X, ty);
        if (!mut) ty->q = Q_CONST;
        ty->nothrow = (uint8_t)noex;
        f = d_new(X, D_FUNC, cc_id(C, "operator()"), t, ty);
        f->param = par; f->body = C->t; f->bodysc = psc; f->isinline = 1; f->isconstexpr = 1;
        sc_add(X, d->sc, f);
        if (X->fn) lam_number(X, d, f);
        X->sc = sc;
        { /* the body; its errors are errors */
            Soft *soft = X->soft;
            int un = X->uneval;
            X->soft = NULL; C->soft = NULL;
            cx_fnsym(X, f, 0);
            cx_funcbody(X, f);
            X->uneval = un;
            X->soft = soft; C->soft = soft ? &soft->j : NULL;
        }
        C->t = to;
    }
    X->sc = sc;
    X->noangle = na;
    c->empty = c->cap == NULL;
    if (!c->dsize) c->dsize = 1;
    c->rec->size = ALIGN(c->dsize, c->rec->align);
    c->rec->complete = 1;
    c->nvsize = c->empty ? 0 : c->dsize; c->nvalign = c->rec->align;
    if (c->empty) { struct Emp *z = NEW(C, struct Emp); z->c = c; z->next = c->emp; c->emp = z; }
    cl_traits(X, c);
    cx_implicit(X, c);
    cl_traits(X, c);
    c->aggr = 0; c->userctor = 1;
    c->busy = 0;
    c->complete = 1;
    if (!c->cap && !c->capdef && !generic) { /* it can become a pointer to a function: a second one without the object */
        Type *st = NEW(C, Type);
        Decl *inv, *conv;
        Tok *w;
        *st = *f->ty; st->q = 0;
        inv = d_new(X, D_FUNC, cc_id(C, "__invoke"), t, st);
        inv->param = par; inv->body = f->body; inv->bodysc = psc; inv->isinline = 1; inv->isstatic = 1; inv->isconstexpr = 1;
        sc_add(X, d->sc, inv);
        ty = ty_new(C, FUNC, ty_ptr(C, st));
        ty->q = Q_CONST; ty->nothrow = 1;
        conv = d_new(X, D_FUNC, X->i_conv, t, ty);
        w = cc_alloc(C, 7 * sizeof *w);
        lam_tok(w, t, ';', ";", NULL); lam_tok(w + 1, t, '{', "{", NULL); lam_tok(w + 2, t, T_ID, "return", cc_id(C, "return")); lam_tok(w + 3, t, T_ID, "__invoke", cc_id(C, "__invoke")); lam_tok(w + 4, t, ';', ";", NULL); lam_tok(w + 5, t, '}', "}", NULL); lam_tok(w + 6, t, T_EOF, "", NULL);
        conv->isconv = 1; conv->isinline = 1; conv->isconstexpr = 1; conv->body = w + 1; conv->bodysc = d->sc;
        sc_add(X, d->sc, conv);
    }
    (void)k;
    seen = NEW(C, LamSeen);
    seen->t = t; seen->fn = X->fn; seen->cls = X->cls; seen->lam = d; seen->each = X->each; seen->end = to; seen->next = X->lams;
    X->lams = seen;
    return lam_object(X, t, d);
}
