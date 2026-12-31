/* Expressions. */

static Node *cx_unary(Cxx *X);
static Node *cx_lambda(Cxx *X);
static Node *cx_new(Cxx *X, Tok *t, int global);
static Node *cx_delete(Cxx *X, Tok *t, int global);
static Node *cx_throw(Cxx *X);
static Node *cx_typeinfo(Cxx *X, Tok *t);
static Node *cx_trait(Cxx *X, Tok *t);
static Node *cx_defarg(Cxx *X, Tok *t, Decl *f, Param *p);
static Node *cx_varnode(Cxx *X, Tok *t, Decl *d);    /* a variable; in a lambda perhaps its copy */
static Node *cx_thisnode(Cxx *X, Tok *t);            /* the pointer "this", or NULL */
static Node *cx_fieldnode(Cxx *X, Tok *t, Node *obj, Decl *f);
static Node *cx_vcall(Cxx *X, Tok *t, Decl *f, Node *self); /* the address of a virtual function */
static Node *cx_dyncast(Cxx *X, Tok *t, Node *n, Type *ty);
static Node *cx_destroy(Cxx *X, Tok *t, Node *obj, int direct);
static Decl *cx_varinst(Cxx *X, Tok *t, Decl *tmpl, TArgs a);
static Decl *cx_ctad(Cxx *X, Tok *t, Decl *tmpl, Node **arg, int na, int flags); /* the class that X(args) means */
static Node *cx_offsetof(Cxx *X, Tok *t);
static Node *cx_argnode(Cxx *X, Tok *t, const TArg *a);
static Node *cx_stmtexpr(Cxx *X);
static Node *vt_param(Cxx *X, Tok *t, Class *of, int64_t off);
static Sym *cx_fnsym(Cxx *X, Decl *f, int variant);
static Node *ph_builtin_cx(Cxx *X, Tok *t); /* __builtin_.. and __atomic_.. */

typedef struct { Node **v; int n, cap; } Args;
static void arg_put(Cxx *X, Args *a, Node *n) {
    if (a->n == a->cap) { Node **v = cc_alloc(X->C, (size_t)(a->cap = a->cap * 2 + 6) * sizeof *v); if (a->n) memcpy(v, a->v, (size_t)a->n * sizeof *v); a->v = v; }
    a->v[a->n++] = n;
}
typedef struct { Args *a; int list; } EachExpr;

static void arg_each(Cxx *X, void *p) {
    Args *a = p;
    Node *n = cx_assign(X);
    arg_put(X, a, n);
}
static Node *cx_list(Cxx *X);
static void cx_args(Cxx *X, Args *a, int close) { /* up to and with the closing token */
    XC;
    int na = X->noangle;
    X->noangle = 0;
    a->n = 0;
    while (TK(X) != close) {
        Tok *e = tok_arg(X, C->t, 0);
        if (e[-1].k == T_ELLIPSIS && e - 1 > C->t) cx_each(X, e - 1, arg_each, a);
        else arg_each(X, a);
        if (!accept(C, ',')) break;
    }
    expect(C, close);
    X->noangle = na;
}
static Node *cx_list(Cxx *X) { /* {a, b, ..} */
    XC;
    Args *a = cc_alloc(C, sizeof *a);
    Node *n = nd_new(C, X_LIST, C->t, C->base[VOID], NULL, NULL), **end = &n->a;
    int i;
    expect(C, '{');
    if (TK(X) == '.' && C->t[1].k == T_ID) { /* {.name = value}: in the order of the members */
        while (TK(X) == '.') {
            Node *v;
            Tok *t;
            next(C);
            t = C->t;
            next(C);
            if (TK(X) != '{') expect(C, '=');
            v = cx_assign(X);
            { Node *k = NEW(C, Node); *k = *v; k->next = NULL; k->tok = t; k->label = 1; *end = k; end = &k->next; n->i++; }
            if (!accept(C, ',')) break;
        }
        n->label = 1;
        expect(C, '}');
        return n;
    }
    cx_args(X, a, '}');
    for (i = 0; i < a->n; i++) { Node *k = NEW(C, Node); *k = *a->v[i]; k->next = NULL; *end = k; end = &k->next; }
    n->i = a->n;
    return n;
}

/* ---- calls ---- */

static Node *cx_finishcall(Cxx *X, Tok *t, Type *ft, Decl *f, Node *fn, Node *self, Node **arg, int na) { /* the arguments are converted */
    XC;
    Node *n, **end, *obj = NULL;
    Type *rt = ft->base;
    int i;
    if (!ISREF(rt) && ISCLASS(rt)) { cx_complete(X, t, rt); ty_size(C, t, rt); }
    n = nd_new(C, N_CALL, t, xt_plain(X, rt), NULL, fn);
    n->cty = ft;
    n->x = f;
    if (fn->op == N_FUNC) n->sym = fn->sym;
    end = &n->a;
    if (xt_byref(X, rt)) { /* it makes its result where the first argument says */
        Node *v;
        obj = nd_new(C, N_OBJ, t, xt_plain(X, rt), NULL, NULL);
        obj->sym = sym_new(C, SY_VAR, NULL, obj->ty);
        obj->sym->addrtaken = 1;
        v = nd_new(C, N_VAR, t, obj->ty, NULL, NULL);
        v->sym = obj->sym;
        *end = nd_new(C, N_ADDR, t, ty_ptr(C, obj->ty), v, NULL);
        end = &(*end)->next;
        n->ty = C->base[VOID];
        obj->a = n;
        X->ntemp++;
    }
    if (self) { *end = self; end = &self->next; }
    for (i = 0; i < na; i++) {
        Node *k = NEW(C, Node);
        *k = *arg[i];
        k->next = NULL;
        *end = k; end = &k->next;
    }
    return cx_prval(X, obj ? obj : cx_fromref(X, t, n, rt), rt);
}

static Node *cx_passed(Cxx *X, Tok *t, Node *n) { /* a converted argument as the ABI passes it */
    if (!ISCLASS(n->ty) || !xt_byref(X, n->ty)) return n;
    return cx_addr(X, t, cx_temp(X, t, n));
}

static Node *cx_callfn(Cxx *X, Tok *t, Decl *f, Node *obj, Node **arg, int na, Conv *conv, int direct) {
    XC;
    Node **v = cc_alloc(C, (size_t)(na + 64) * sizeof *v), *self = NULL, *fn;
    Param *p;
    int n = 0, i;
    for (p = f->param, i = 0; i < na; i++, p = p ? p->next : NULL) {
        if (!p) { v[n++] = cx_vararg(X, arg[i]->tok ? arg[i]->tok : t, arg[i]); continue; }
        v[n++] = cx_passed(X, t, conv ? cx_apply(X, arg[i]->tok ? arg[i]->tok : t, arg[i], p->ty, &conv[i], 0) : cx_convert(X, arg[i]->tok ? arg[i]->tok : t, arg[i], p->ty, "argument"));
    }
    for (; p; p = p->next) {
        if (!p->def) cc_error(C, t, "too few arguments for '%s'", d_str(X, f));
        if (n >= na + 60) cc_error(C, t, "too many default arguments");
        v[n++] = cx_passed(X, t, cx_defarg(X, t, f, p));
    }
    if (f->in && f->in->kind == SC_CLASS && !f->isstatic) {
        if (!obj) cc_error(C, t, "'%s' needs an object", d_str(X, f));
        if (cx_cat(obj) == CAT_NEW) obj = cx_temp(X, t, obj);
        if (obj->ty->rec != f->in->d->ty->rec) obj = cx_tobase(X, t, obj, f->in->d->ty);
        self = NEW(C, Node);
        *self = *cx_addr(X, t, obj);
        self->next = NULL;
        self->ty = ty_ptr(C, xt_plain(X, obj->ty));
    } else if (obj && obj->op != N_VAR && obj->op != N_DEREF) { /* a static member: the object is only looked at */
        Node *r;
        fn = cx_fnnode(X, t, f);
        r = cx_finishcall(X, t, f->ty, f, fn, NULL, v, n);
        return r;
    }
    if (f->isvirtual && !direct && self) { Node *again; Node *q = ph_once(C, self, &again); fn = cx_vcall(X, t, f, q); self = NEW(C, Node); *self = *again; self->next = NULL; /* the address of the function is calculated first */ { Node *r = cx_finishcall(X, t, f->ty, f, fn, self, v, n); return r; } }
    fn = cx_fnnode(X, t, f);
    if (self && direct && (f->isctor || f->isdtor) && obj->label == 2) { /* for a part of an object */
        fn->sym = cx_fnsym(X, f, 2);
        if (f->in->d->cls->hasvb) { self->next = vt_param(X, t, f->in->d->cls, obj->i); { Node *r = cx_finishcall(X, t, f->ty, f, fn, NULL, v, n); self->next->next = r->a; r->a = self; return r; } }
    }
    return cx_finishcall(X, t, f->ty, f, fn, self, v, n);
}

static Node *cx_callptr(Cxx *X, Tok *t, Node *fn, Node *self, Node **arg, int na) { /* through a pointer */
    XC;
    Type *ft;
    Field *p;
    Node **v = cc_alloc(C, (size_t)(na + 1) * sizeof *v);
    int i;
    fn = cx_rval(X, fn);
    if (!xt_isptr(fn->ty) || fn->ty->base->kind != FUNC) cc_error(C, t, "'%s' is not a function", xt_str(X, fn->ty));
    ft = fn->ty->base;
    for (i = 0, p = ft->params; i < na; i++, p = p ? p->next : NULL) {
        if (!p && !ft->variadic) cc_error(C, t, "too many arguments");
        v[i] = p ? cx_passed(X, t, cx_convert(X, t, arg[i], p->ty, "argument")) : cx_vararg(X, t, arg[i]);
    }
    if (p) cc_error(C, t, "too few arguments");
    return cx_finishcall(X, t, ft, NULL, fn, self, v, na);
}

static Node *cx_callset(Cxx *X, Tok *t, DSet *s, Node *obj, int direct, Args *a) {
    XC;
    Conv *conv = cc_alloc(C, (size_t)(a->n + 1) * sizeof *conv);
    Decl *d = cx_overload(X, t, s, obj, a->v, a->n, 0, conv);
    if (d->in && d->in->kind == SC_CLASS && !d->isstatic && !obj) cc_error(C, t, "'%s' is called without an object", d_str(X, d));
    return cx_callfn(X, t, d, obj, a->v, a->n, conv, direct);
}

/* ---- operators ---- */

static Ident *op_ident(Cxx *X, const char *s) { char b[24]; snprintf(b, sizeof b, "operator%s", s); return cc_id(X->C, b); }

/* An operator that a class or enumeration defines, or NULL. */
static int cx_effects(Node *n) { /* does it matter when this is calculated? */
    while (n->op == N_CAST || n->op == N_DEREF || n->op == N_MEMBER || n->op == N_ADDR || n->op == N_DECAY) n = n->a;
    return !(n->op == N_VAR || n->op == N_ICONST || n->op == N_FCONST || n->op == N_STR || n->op == N_FUNC || n->op == N_ZERO);
}

static Node *cx_first(Cxx *X, Tok *t, Node **n) { /* calculates *n, which becomes what stands for it from then on */
    XC;
    Node *v = *n, *r, *again;
    int cat = cx_cat(v);
    if (ISCLASS(v->ty) || cat != CAT_NEW) {
        v = cx_temp(X, t, v);
        cat = cx_cat(v);
        r = ph_once(C, cx_addr(X, t, v), &again);
        again = nd_new(C, N_DEREF, t, v->ty, again, NULL);
        again->cat = (uint8_t)cat;
        *n = again;
    } else { r = ph_once(C, v, &again); *n = cx_retype(X, again, v->ty); }
    return nd_new(C, N_CAST, t, C->base[VOID], r, NULL);
}

static Node *cx_operator(Cxx *X, Tok *t, const char *op, Node **arg, int na, int member) {
    XC;
    int i, any = 0;
    DSet *s, *all;
    Decl *d;
    Conv conv[3];
    Ident *id;
    Node *before = NULL, *n;
    for (i = 0; i < na; i++) if (arg[i]->op != X_LIST && arg[i]->op != X_SET && (ISCLASS(arg[i]->ty) || ISENUM(arg[i]->ty))) any = 1;
    if (!any) return NULL;
    id = op_ident(X, op);
    all = set_new(X, id);
    if (arg[0]->op != X_LIST && arg[0]->op != X_SET && ISCLASS(arg[0]->ty)) {
        cx_complete(X, t, arg[0]->ty);
        if (cx_class(arg[0]->ty)->d->sc) { s = look_in(X, cx_class(arg[0]->ty)->d->sc, id, 0); for (i = 0; i < s->n; i++) set_put(X, all, s->v[i]); }
    }
    if (!member) {
        s = look_up(X, id, 0);
        for (i = 0; i < s->n; i++) if (d_isfn(s->v[i]) && !(s->v[i]->in && s->v[i]->in->kind == SC_CLASS)) set_put(X, all, s->v[i]);
        X->mark++;
        for (i = 0; i < na; i++) if (arg[i]->op != X_LIST && arg[i]->op != X_SET) adl_type(X, all, id, arg[i]->ty, 0);
    }
    if (!all->n) return NULL;
    d = cx_overload(X, NULL, all, NULL, arg, na, CF_OPER, conv);
    if (!d) return NULL;
    { /* numbers and enumerations: the operator of the language is better than a function that needs a class made from one of them */
        int plain = 1, user = 0;
        for (i = 0; i < na; i++) { if (arg[i]->op == X_LIST || arg[i]->op == X_SET || ISCLASS(arg[i]->ty) || (ISENUM(arg[i]->ty) && xt_enum(arg[i]->ty)->scoped)) plain = 0; else if (conv[i].rank == CV_USER) user = 1; }
        if (plain && user) return NULL;
    }
    if (d->isdeleted) cc_error(C, t, "'%s' is deleted", d_str(X, d));
    if (na == 2 && op[strlen(op) - 1] == '=' && !(op[1] == '=' && strchr("=!<>", op[0])) && strcmp(op, "<=>") && arg[1]->op != X_LIST && arg[1]->op != X_SET && arg[0]->op != X_SET && cx_effects(arg[0]) && cx_effects(arg[1])) { /* the right side comes first */
        const Param *p = d->param;
        if (p && !(d->in->kind == SC_CLASS && !d->isstatic)) p = p->next;
        if (p && (ISREF(p->ty) || !ISCLASS(arg[1]->ty))) before = cx_first(X, t, &arg[1]);
    }
    if (d->in->kind == SC_CLASS && !d->isstatic) n = cx_callfn(X, t, d, arg[0], arg + 1, na - 1, conv + 1, 0);
    else n = cx_callfn(X, t, d, NULL, arg, na, conv, 0);
    if (before) {
        Node *q = NEW(C, Node);
        *q = *n;
        if (n->op == N_DEREF) { q->a = nd_new(C, N_COMMA, t, n->a->ty, before, n->a); return q; }
        if (n->op == N_OBJ) { q->a = n->a ? nd_new(C, N_COMMA, t, n->a->ty, before, n->a) : before; return q; }
        return nd_new(C, N_COMMA, t, n->ty, before, n);
    }
    return n;
}

/* An object as an operand of an operator of the language: its conversion to a number or pointer. */
static Node *cx_operand(Cxx *X, Tok *t, Node *n, Node *other) {
    XC;
    DSet *s;
    Decl *d = NULL;
    int i, pass;
    if (n->op == X_SET) return cx_rval(X, cx_setnode(X, t, n, C->base[VOID]));
    if (n->op == X_LIST) cc_error(C, t, "a list cannot be used here");
    if (!ISCLASS(n->ty)) return n;
    for (s = cx_convs(X, t, cx_class(n->ty)), pass = 0; pass < 2 && !d; pass++) for (i = 0; i < s->n; i++) {
        Decl *q = s->v[i];
        Type *r;
        if (q->kind != D_FUNC || q->isexplicit || n->ty->q & ~q->ty->q) continue;
        r = xt_noref(q->ty->base);
        if (ISCLASS(r)) continue;
        if (!pass && !(other && !ISCLASS(other->ty) && xt_same(xt_plain(X, r), xt_plain(X, other->ty)))) continue;
        if (d && d->ty->q == q->ty->q) cc_error(C, t, "the conversion of '%s' is ambiguous", xt_str(X, n->ty));
        if (!d || !(q->ty->q & Q_CONST)) d = q;
    }
    if (!d) cc_error(C, t, "'%.*s' cannot be used with '%s'", t->len, t->s, xt_str(X, n->ty));
    return cx_callfn(X, t, d, n, NULL, 0, NULL, 0);
}

static Type *cx_arith(Cxx *X, Node *a, Node *b) { /* the usual arithmetic conversions */
    XC;
    Type *p = xt_promoted(X, xt_plain(X, a->ty)), *q = xt_promoted(X, xt_plain(X, b->ty));
    if (xt_same(p, q)) return p;
    if (xt_isint(p) && xt_isint(q) && (p->cx == XT_LLONG || q->cx == XT_LLONG) && !ty_is128(p) && !ty_is128(q)) return (p->cx == XT_LLONG && p->kind == ULONG) || (q->cx == XT_LLONG && q->kind == ULONG) || p->kind == ULONG || q->kind == ULONG ? X->t_ullong : X->t_llong;
    return ty_common(C, p, q);
}

static Node *cx_boolean(Cxx *X, Node *n) { return cx_retype(X, n->op == N_ICONST ? nd_int(X->C, n->tok, X->C->base[BOOL], n->i) : n, X->C->base[BOOL]); }

static Type *cx_ptrcommon(Cxx *X, Tok *t, Node *a, Node *b) { /* the composite type of two pointers */
    XC;
    Type *p = a->ty, *q = b->ty, *r;
    if (cx_isnull(a)) return q;
    if (cx_isnull(b)) return p;
    if (!xt_isptr(p) || !xt_isptr(q)) { if (xt_same(p, q)) return p; if (p->cx == q->cx && (p->cx == XT_MPTR || p->cx == XT_MFN)) return cx_path(X, p->cls, q->cls).found ? p : q; cc_error(C, t, "'%s' and '%s' do not fit", xt_str(X, p), xt_str(X, q)); }
    if (cv_only(X, p->base, q->base)) return q;
    if (cv_only(X, q->base, p->base)) return p;
    if (fn_drops(p->base, q->base)) return q;
    if (fn_drops(q->base, p->base)) return p;
    if (p->base->kind == VOID || q->base->kind == VOID) r = C->base[VOID];
    else if (cx_isbase(X, p->base, q->base)) r = p->base;
    else if (cx_isbase(X, q->base, p->base)) r = q->base;
    else if (xt_same(xt_plain(X, p->base), xt_plain(X, q->base))) r = p->base;
    else { cc_error(C, t, "'%s' and '%s' do not fit", xt_str(X, p), xt_str(X, q)); r = NULL; }
    return ty_ptr(C, xt_qual(X, xt_plain(X, r), p->base->q | q->base->q));
}

static Node *cx_mfneq(Cxx *X, Tok *t, Node *a, Node *b) { /* two pointers to member functions */
    XC;
    Type *lp = ty_ptr(C, C->base[LONG]);
    Node *p, *q, *pa, *qa, *one, *two;
    p = ph_once(C, nd_cast(C, t, cx_addr(X, t, cx_temp(X, t, a)), lp), &pa);
    q = ph_once(C, nd_cast(C, t, cx_addr(X, t, cx_temp(X, t, b)), lp), &qa);
    one = nd_bin(C, t, O_EQ, nd_deref(C, t, pa), nd_deref(C, t, qa));
    two = nd_bin(C, t, O_EQ, nd_deref(C, t, nd_bin(C, t, O_ADD, pa, nd_int(C, t, C->base[INT], 1))), nd_deref(C, t, nd_bin(C, t, O_ADD, qa, nd_int(C, t, C->base[INT], 1))));
    two = nd_logic(C, t, N_LAND, one, nd_logic(C, t, N_LOR, two, nd_bin(C, t, O_EQ, nd_deref(C, t, pa), nd_int(C, t, C->base[LONG], 0)))); /* for null pointers the second word does not matter */
    return nd_new(C, N_COMMA, t, two->ty, nd_new(C, N_COMMA, t, q->ty, p, q), two);
}

/* a op b, op: O_.. */
static Node *cx_bin(Cxx *X, Tok *t, int op, Node *a, Node *b) {
    static const char *const names[] = {"+", "-", "*", "/", "%", "&", "|", "^", "<<", ">>", "==", "!=", "<", "<=", ">", ">="};
    XC;
    Node *arg[2], *n;
    Type *ty;
    arg[0] = a; arg[1] = b;
    if ((n = cx_operator(X, t, names[op], arg, 2, 0)) != NULL) return n;
    { Node *a0 = a; a = cx_rval(X, cx_operand(X, t, a, b->op == X_LIST ? NULL : b)); b = cx_rval(X, cx_operand(X, t, b, a0)); }
    if (a->ty->kind == VOID || b->ty->kind == VOID) cc_error(C, t, "operands of '%s' are '%s' and '%s'", names[op], xt_str(X, a->ty), xt_str(X, b->ty));
    if (a->ty->kind == VEC || b->ty->kind == VEC) return nd_bin(C, t, op, a, b);
    if (ISCMP(op)) {
        int pa = xt_isptr(a->ty) || a->ty->cx == XT_NULL, pb = xt_isptr(b->ty) || b->ty->cx == XT_NULL, ma = a->ty->cx == XT_MPTR || a->ty->cx == XT_MFN, mb = b->ty->cx == XT_MPTR || b->ty->cx == XT_MFN;
        if (pa || pb || ma || mb) {
            if (a->ty->cx == XT_NULL && b->ty->cx == XT_NULL) { n = nd_int(C, t, C->base[BOOL], op == O_EQ || op == O_LE || op == O_GE); if (b->op != N_ICONST) n = nd_new(C, N_COMMA, t, n->ty, b, n); return a->op != N_ICONST ? nd_new(C, N_COMMA, t, n->ty, a, n) : n; }
            if ((!pa && !ma && !cx_isnull(a)) || (!pb && !mb && !cx_isnull(b))) cc_error(C, t, "'%s' and '%s' cannot be compared", xt_str(X, a->ty), xt_str(X, b->ty));
            ty = cx_ptrcommon(X, t, a, b);
            a = cx_applystd(X, t, a, ty);
            b = cx_applystd(X, t, b, ty);
            if (ty->cx == XT_MFN) { n = cx_mfneq(X, t, a, b); return cx_boolean(X, op == O_NE ? nd_lnot(C, t, n) : n); }
            if (ty->cx == XT_MPTR) { a = cx_retype(X, a, C->base[LONG]); b = cx_retype(X, b, C->base[LONG]); }
            else { a = cx_retype(X, nd_cast(C, t, a, C->base[ULONG]), C->base[ULONG]); b = cx_retype(X, nd_cast(C, t, b, C->base[ULONG]), C->base[ULONG]); }
            return cx_boolean(X, nd_bin(C, t, op, a, b));
        }
        if (ISENUM(a->ty) && xt_enum(a->ty)->scoped) { if (!xt_same(a->ty, b->ty)) cc_error(C, t, "'%s' and '%s' cannot be compared", xt_str(X, a->ty), xt_str(X, b->ty)); return cx_boolean(X, nd_bin(C, t, op, a, b)); }
    }
    if ((ISENUM(a->ty) && xt_enum(a->ty)->scoped) || (ISENUM(b->ty) && xt_enum(b->ty)->scoped)) cc_error(C, t, "'%s' cannot be used with '%s' and '%s'", names[op], xt_str(X, a->ty), xt_str(X, b->ty));
    if (xt_isptr(a->ty) || xt_isptr(b->ty)) {
        if (xt_isptr(a->ty) && ISCLASS(a->ty->base)) cx_complete(X, t, a->ty->base);
        if (xt_isptr(b->ty) && ISCLASS(b->ty->base)) cx_complete(X, t, b->ty->base);
        if (!xt_isptr(a->ty)) a = cx_applystd(X, t, a, xt_promoted(X, a->ty));
        if (!xt_isptr(b->ty)) b = cx_applystd(X, t, b, xt_promoted(X, b->ty));
        return nd_bin(C, t, op, a, b);
    }
    if (!(xt_isarith(a->ty) || ISENUM(a->ty)) || !(xt_isarith(b->ty) || ISENUM(b->ty))) cc_error(C, t, "operands of '%s' are '%s' and '%s'", names[op], xt_str(X, a->ty), xt_str(X, b->ty));
    a = nd_promote(C, a); b = nd_promote(C, b); /* bit-fields that fit into int */
    if (op == O_SHL || op == O_SHR) { ty = xt_promoted(X, a->ty); a = cx_applystd(X, t, a, ty); b = cx_applystd(X, t, b, xt_promoted(X, b->ty)); }
    else { ty = cx_arith(X, a, b); if (ty->kind != CPLX) { a = cx_cast1(X, t, a, ty); b = cx_cast1(X, t, b, ty); } }
    n = nd_bin(C, t, op, a, b);
    return ISCMP(op) ? cx_boolean(X, n) : cx_retype(X, n, ty);
}

static void cx_wantlval(Cxx *X, Tok *t, Node *n) {
    if (n->op == X_SET || n->op == X_LIST || cx_cat(n) != CAT_LVAL || n->ty->kind == FUNC) cc_error(X->C, t, "this cannot be assigned to");
    if (n->ty->q & Q_CONST) cc_error(X->C, t, "this is constant");
}

static Node *cx_setto(Cxx *X, Tok *t, Node *a, Node *b) { /* a = b, for what is no class */
    XC;
    Node *n;
    cx_wantlval(X, t, a);
    a = cx_lval(X, a);
    if (b->op == X_LIST && !b->i) b = cx_listinit(X, t, b, xt_plain(X, a->ty), 0);
    b = cx_convert(X, t, b, xt_plain(X, a->ty), "assignment");
    if (a->ty->kind == ARRAY) cc_error(C, t, "an array cannot be assigned to");
    n = nd_new(C, N_ASSIGN, t, a->ty, a, b);
    n->cat = CAT_LVAL;
    return n;
}

static Node *cx_asgop(Cxx *X, Tok *t, int op, Node *a, Node *b) { /* a op= b */
    static const char *const names[] = {"+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<=", ">>="};
    XC;
    Node *arg[2], *n;
    arg[0] = a; arg[1] = b;
    if ((n = cx_operator(X, t, names[op], arg, 2, 0)) != NULL) return n;
    b = cx_rval(X, cx_operand(X, t, b, a));
    if (ISCLASS(a->ty)) cc_error(C, t, "'%s' cannot be used with '%s'", names[op], xt_str(X, a->ty));
    cx_wantlval(X, t, a);
    a = cx_lval(X, a);
    if (ISENUM(a->ty) || (ISENUM(b->ty) && xt_enum(b->ty)->scoped)) cc_error(C, t, "'%s' cannot be used with '%s' and '%s'", names[op], xt_str(X, a->ty), xt_str(X, b->ty));
    if (xt_isptr(a->ty) && ISCLASS(a->ty->base)) cx_complete(X, t, a->ty->base);
    if (ISENUM(b->ty)) b = cx_applystd(X, t, b, xt_promoted(X, b->ty));
    n = nd_asgop(C, t, op, a, b);
    if (n->op == N_ASGOP) { n->ty = a->ty; n->cat = CAT_LVAL; return n; }
    { Node *d = nd_new(C, N_DEREF, t, a->ty, nd_new(C, N_COMMA, t, ty_ptr(C, a->ty), n, cx_addr(X, t, a)), NULL); return d; }
}

static Node *cx_incdec(Cxx *X, Tok *t, Node *a, int sub, int post) {
    XC;
    Node *arg[2], *n;
    arg[0] = a;
    if (post) arg[1] = nd_int(C, t, C->base[INT], 0);
    if ((n = cx_operator(X, t, sub ? "--" : "++", arg, 1 + post, 0)) != NULL) return n;
    if (ISCLASS(a->ty)) cc_error(C, t, "'%.*s' cannot be used with '%s'", t->len, t->s, xt_str(X, a->ty));
    cx_wantlval(X, t, a);
    a = cx_lval(X, a);
    if (xt_isptr(a->ty) && ISCLASS(a->ty->base)) cx_complete(X, t, a->ty->base);
    if (!post) return cx_asgop(X, t, sub ? O_SUB : O_ADD, a, nd_int(C, t, C->base[INT], 1));
    if (!(xt_isarith(a->ty) || xt_isptr(a->ty)) || a->ty->kind == BOOL) cc_error(C, t, "'%.*s' cannot be used with '%s'", t->len, t->s, xt_str(X, a->ty));
    n = nd_new(C, N_INCDEC, t, xt_plain(X, a->ty), a, NULL);
    n->sub = sub ? O_SUB : O_ADD;
    n->post = 1;
    n->i = xt_isptr(a->ty) ? ty_size(C, t, a->ty->base) : 1;
    return n;
}

/* ---- names and members ---- */

static Node *cx_setof(Cxx *X, Tok *t, DSet *s, Type *ty) { Node *n = nd_new(X->C, X_SET, t, ty ? ty : X->C->base[VOID], NULL, NULL); n->x = s; return n; }

static Node *cx_declnode(Cxx *X, Tok *t, Decl *d) { /* the value that a name stands for */
    XC;
    Node *n;
    switch (d->kind) {
    case D_CONST:
        if (!d->val && d->targ.kind == TA_VAL && d->targ.d) return cx_argnode(X, t, &d->targ);
        if (!d->val) cc_error(C, t, "the value of '%s' is not known yet", d_str(X, d));
        n = NEW(C, Node);
        *n = *d->val;
        n->tok = t; n->next = NULL;
        return n;
    case D_VAR: return cx_varnode(X, t, d);
    case D_FIELD: {
        Node *self = cx_thisnode(X, t);
        if (!self || !X->cls) { /* only its type: sizeof(C::x) */
            if (!X->uneval) cc_error(C, t, "'%s' is used without an object", d_str(X, d));
            n = nd_new(C, N_DEREF, t, d->in->d->ty, nd_new(C, N_ICONST, t, ty_ptr(C, d->in->d->ty), NULL, NULL), NULL);
            return cx_fieldnode(X, t, n, d);
        }
        n = nd_deref(C, t, self);
        if (n->ty->rec != d->in->d->ty->rec) { if (!cx_path(X, n->ty, d->in->d->ty).found) { if (X->uneval) { n = nd_new(C, N_DEREF, t, d->in->d->ty, nd_new(C, N_ICONST, t, ty_ptr(C, d->in->d->ty), NULL, NULL), NULL); return cx_fieldnode(X, t, n, d); } cc_error(C, t, "'%s' is used without an object", d_str(X, d)); } n = cx_tobase(X, t, n, d->in->d->ty); }
        return cx_fieldnode(X, t, n, d);
    }
    }
    cc_error(C, t, "'%s' is not a value", d_str(X, d));
    return NULL;
}

/* A name that stands for a value: a variable, or a set of functions. */
static Node *cx_idexpr(Cxx *X, Name *n) {
    XC;
    Decl *d;
    Tok *t = n->tok;
    if (n->dep) cc_error(C, t, "'%s' depends on a parameter of the template", n->id->s);
    if (!n->set || !n->set->n) {
        if (n->id && !n->in && TK(X) == '(') { /* perhaps found through the arguments */
            DSet *s = n->set ? n->set : set_new(X, n->id);
            if (!strncmp(n->id->s, "__builtin_", 10) || !strncmp(n->id->s, "__atomic_", 9) || !strncmp(n->id->s, "__sync_", 7)) return NULL;
            s->adl = 1; s->args = n->args; s->targs = n->hasargs;
            return cx_setof(X, t, s, NULL);
        }
        cc_error(C, t, n->in ? "'%s' is not a member of '%s'" : "'%s' is not declared", n->id ? n->id->s : "", n->in && n->in->d ? d_str(X, n->in->d) : "");
    }
    d = n->set->v[0];
    if (d->kind == D_TMPL && d->sub == D_VAR) { if (!n->hasargs) cc_error(C, t, "the arguments of '%s' are missing", d->id->s); return cx_declnode(X, t, cx_varinst(X, t, d, n->args)); }
    if (d_isfn(d)) {
        DSet *s = n->set;
        s->args = n->args; s->targs = n->hasargs; s->ptr = NULL;
        s->qual = n->in != NULL || n->global;
        s->adl = !s->qual && !(d->in && d->in->kind == SC_CLASS);
        return cx_setof(X, t, s, s->n == 1 && d->kind == D_FUNC ? d->ty : NULL);
    }
    return cx_declnode(X, t, d);
}

static Node *cx_member(Cxx *X, Tok *t, Node *obj, int arrow) { /* after "." or "->" */
    XC;
    Name n;
    Class *c;
    Decl *d;
    Scope *save = X->sc;
    int i;
    if (arrow) {
        for (i = 0; ISCLASS(obj->ty); i++) {
            Node *r = cx_operator(X, t, "->", &obj, 1, 1);
            if (!r || i > 100) cc_error(C, t, "'%s' has no operator->", xt_str(X, obj->ty));
            obj = r;
        }
        obj = cx_rval(X, obj);
        if (!xt_isptr(obj->ty)) cc_error(C, t, "'->' needs a pointer, not '%s'", xt_str(X, obj->ty));
        obj = nd_new(C, N_DEREF, t, obj->ty->base, obj, NULL);
    }
    if (obj->op == X_SET) cc_error(C, t, "a function has no members");
    if (!ISCLASS(obj->ty)) { /* p->~T() of a number does nothing */
        Tok *q = C->t;
        while (q->k == T_ID && q[1].k == T_SCOPE) q += 2;
        if (q->k != '~') cc_error(C, t, "'%s' is not a class", xt_str(X, obj->ty));
        cx_name(X, &n, 0);
        expect(C, '('); expect(C, ')');
        return nd_new(C, N_CAST, t, C->base[VOID], cx_rval(X, obj->ty->kind == VOID ? cc_error(C, t, "void has no members"), obj : obj), NULL);
    }
    cx_complete(X, t, obj->ty);
    c = cx_class(obj->ty);
    if (!c->d->sc || (!c->complete && !c->busy)) cc_error(C, t, "'%s' is not complete", xt_str(X, obj->ty));
    { /* first in the class, then as any other name */
        Tok *q = C->t;
        int templ = kw(q) == KC_template;
        if (templ) { next(C); q++; }
        int isargs = 0;
        if (q->k == T_ID && !kw(q) && q[1].k == '<') { DSet *s = look_in(X, c->d->sc, q->id, 1); if (!s->n) s = look_up(X, q->id, 1); isargs = s->n && (s->v[0]->kind == D_TMPL || (s->v[0]->kind == D_TYPE && s->v[0]->cls && s->v[0]->cls->d->from)) && tok_angle(X, q + 1)->k == T_SCOPE; }
        if (q->k == T_ID && !kw(q) && (q[1].k == T_SCOPE || isargs)) { /* obj.Base::f */
            DSet *s = look_in(X, c->d->sc, q->id, 1);
            if (s->n) { X->sc = c->d->sc; }
            cx_name(X, &n, 0);
            X->sc = save;
        } else if ((q->k == T_ID && q[1].k == T_SCOPE) || q->k == T_SCOPE) cx_name(X, &n, 0);
        else if (q->k == '~') {
            memset(&n, 0, sizeof n);
            cx_name(X, &n, 0);
            n.set = look_in(X, c->d->sc, X->i_dtor, 0);
        } else if (kw(q) == KC_operator) {
            memset(&n, 0, sizeof n);
            n.tok = q;
            next(C);
            n.id = cx_opname(X, &n);
            n.set = look_in(X, c->d->sc, n.id, 0);
            if (n.conv) { DSet *s = set_new(X, n.id); for (i = 0; i < n.set->n; i++) if (n.set->v[i]->kind == D_FUNC && xt_same(n.set->v[i]->ty->base, n.conv)) set_put(X, s, n.set->v[i]); n.set = s; }
        } else {
            memset(&n, 0, sizeof n);
            if (q->k != T_ID || kw(q)) cc_error(C, q, "expected the name of a member");
            n.tok = q; n.id = q->id;
            next(C);
            n.set = look_in(X, c->d->sc, q->id, 0);
            if (TK(X) == '<') {
                int is = templ;
                for (i = 0; i < n.set->n; i++) is |= n.set->v[i]->kind == D_TMPL;
                if (is) { next(C); n.args = cx_targs(X, NULL); n.hasargs = 1; }
            }
        }
        if (n.id == X->i_dtor) { /* obj.~T() */
            expect(C, '('); expect(C, ')');
            return cx_destroy(X, t, obj, n.in != NULL);
        }
        if (!n.set || !n.set->n) cc_error(C, n.tok, "'%s' has no member '%s'", xt_str(X, obj->ty), n.id ? n.id->s : "");
    }
    d = n.set->v[0];
    if (X->soft && d->access && !X->cls && !X->fn && d->in && d->in->kind == SC_CLASS && n.set->n == 1) cc_error(C, n.tok, "'%s' is not accessible", d_str(X, d));
    if (d_isfn(d)) {
        DSet *s = n.set;
        Node *r;
        s->args = n.args; s->targs = n.hasargs; s->qual = n.in != NULL;
        r = cx_setof(X, n.tok, s, NULL);
        r->a = obj;
        return r;
    }
    if (d->kind == D_FIELD) { if (d->in->d->ty->rec != obj->ty->rec) obj = cx_tobase(X, t, obj, d->in->d->ty); return cx_fieldnode(X, n.tok, obj, d); }
    if (d->kind == D_TMPL && d->sub == D_VAR) d = cx_varinst(X, n.tok, d, n.args);
    { Node *v = cx_declnode(X, n.tok, d); if (obj->op == N_VAR || obj->op == N_DEREF || X->uneval) return v; { Node *k = nd_new(C, N_COMMA, t, ty_ptr(C, v->ty), cx_rval(X, cx_addr(X, t, cx_temp(X, t, obj))), nd_isconst(v) ? cx_addr(X, t, cx_temp(X, t, v)) : cx_addr(X, t, v)); return nd_new(C, N_DEREF, t, v->ty, k, NULL); } }
}

/* f(..): what stands before the parenthesis is n */
static Node *cx_call(Cxx *X, Tok *t, Node *n) {
    XC;
    Args *a = cc_alloc(C, sizeof *a);
    cx_args(X, a, ')');
    if (n->op == X_SET) {
        DSet *s = n->x;
        Node *obj = n->a;
        int i, member = s->n && s->v[0]->in && s->v[0]->in->kind == SC_CLASS, direct = s->qual;
        if (member && !obj && X->lam) { for (i = 0; i < s->n && s->v[i]->isstatic; i++) {} member = i < s->n; } /* 'this' need not be captured for static ones */
        if (member && !obj && !s->v[0]->isctor) { /* a member of this class, called by its name */
            Node *self = cx_thisnode(X, t);
            if (self && ISCLASS(self->ty->base) && (self->ty->base->rec == s->v[0]->in->d->ty->rec || cx_path(X, self->ty->base, s->v[0]->in->d->ty).found)) obj = nd_deref(C, t, self);
            else if (X->uneval) obj = nd_new(C, N_DEREF, t, s->v[0]->in->d->ty, nd_new(C, N_ICONST, t, ty_ptr(C, s->v[0]->in->d->ty), NULL, NULL), NULL);
        }
        if (s->adl) { /* also the functions in the namespaces of the arguments */
            int local = 0;
            DSet *q = set_new(X, s->id);
            *q = *s;
            q->v = NULL; q->n = q->cap = 0;
            for (i = 0; i < s->n; i++) { set_put(X, q, s->v[i]); if (s->v[i]->in && s->v[i]->in->kind == SC_BLOCK) local = 1; }
            X->mark++;
            if (!local) for (i = 0; i < a->n; i++) {
                if (a->v[i]->op == X_SET) { DSet *f = a->v[i]->x; int j; for (j = 0; j < f->n; j++) if (f->v[j]->kind == D_FUNC) adl_type(X, q, s->id, f->v[j]->ty, 0); }
                else if (a->v[i]->op != X_LIST) adl_type(X, q, s->id, a->v[i]->ty, 0);
            }
            if (!q->n) cc_error(C, t, "'%s' is not declared", s->id->s);
            s = q;
        }
        return cx_callset(X, n->tok, s, obj, direct, a);
    }
    if (n->op == N_BUILTIN && n->x) { /* (obj.*f)(..) */
        Node *self = n->a, *fn = n->b;
        Node **v = cc_alloc(C, (size_t)(a->n + 1) * sizeof *v);
        Type *ft = fn->ty->base;
        Field *p = ft->params;
        int i;
        for (i = 0; i < a->n; i++, p = p ? p->next : NULL) {
            if (!p && !ft->variadic) cc_error(C, t, "too many arguments");
            v[i] = p ? cx_passed(X, t, cx_convert(X, t, a->v[i], p->ty, "argument")) : cx_vararg(X, t, a->v[i]);
        }
        if (p) cc_error(C, t, "too few arguments");
        return cx_finishcall(X, t, ft, NULL, fn, self, v, a->n);
    }
    if (ISCLASS(n->ty)) { /* operator(), or an object that converts to a pointer to a function */
        DSet *s;
        cx_complete(X, t, n->ty);
        s = look_in(X, cx_class(n->ty)->d->sc, cc_id(C, "operator()"), 0);
        if (s->n) return cx_callset(X, t, s, n, 0, a);
        s = cx_convs(X, t, cx_class(n->ty));
        { int i; for (i = 0; i < s->n; i++) { Type *r = s->v[i]->kind == D_FUNC ? xt_noref(s->v[i]->ty->base) : NULL; if (r && xt_isptr(r) && r->base->kind == FUNC) return cx_callptr(X, t, cx_callfn(X, t, s->v[i], n, NULL, 0, NULL, 0), NULL, a->v, a->n); } }
        cc_error(C, t, "'%s' cannot be called", xt_str(X, n->ty));
    }
    return cx_callptr(X, t, n, NULL, a->v, a->n);
}

static Node *cx_memptr(Cxx *X, Tok *t, Node *obj, Node *p, int arrow) { /* obj.*p, obj->*p */
    XC;
    Type *pt;
    p = cx_rval(X, cx_operand(X, t, p, NULL));
    pt = p->ty;
    if (pt->cx != XT_MPTR && pt->cx != XT_MFN) cc_error(C, t, "'%s' is not a pointer to a member", xt_str(X, pt));
    if (arrow) { obj = cx_rval(X, obj); if (!xt_isptr(obj->ty)) cc_error(C, t, "'->*' needs a pointer"); obj = nd_new(C, N_DEREF, t, obj->ty->base, obj, NULL); }
    if (!ISCLASS(obj->ty)) cc_error(C, t, "'%s' is not a class", xt_str(X, obj->ty));
    obj = cx_temp(X, t, obj);
    if (obj->ty->rec != pt->cls->rec) obj = cx_tobase(X, t, obj, pt->cls);
    if (pt->cx == XT_MPTR) {
        int cat = cx_cat(obj);
        Type *ty = xt_qual(X, pt->base, obj->ty->q);
        Node *r = nd_new(C, N_DEREF, t, ty, cx_addbytes(X, t, cx_addr(X, t, obj), cx_retype(X, p, C->base[LONG]), ty_ptr(C, ty)), NULL);
        r->cat = (uint8_t)cat;
        return r;
    }
    { /* the first word: the function, or 1 + where it is in the virtual table; the second: added to "this" */
        Type *lp = ty_ptr(C, C->base[LONG]), *cp = ty_ptr(C, C->base[CHAR]), *fp = ty_ptr(C, pt->base);
        Node *m, *ma, *self, *sa, *f, *r, *vt, *w, *o, *oa;
        o = ph_once(C, cx_addr(X, t, obj), &oa);
        m = ph_once(C, nd_cast(C, t, cx_addr(X, t, cx_temp(X, t, p)), lp), &ma);
        w = nd_rval(C, nd_deref(C, t, nd_bin(C, t, O_ADD, ma, nd_int(C, t, C->base[INT], 1))));
        self = ph_once(C, cx_addbytes(X, t, oa, w, cp), &sa);
        f = nd_rval(C, nd_deref(C, t, ma));
        vt = nd_rval(C, nd_deref(C, t, nd_cast(C, t, sa, ty_ptr(C, cp))));
        vt = nd_rval(C, nd_deref(C, t, cx_addbytes(X, t, vt, nd_bin(C, t, O_SUB, f, nd_int(C, t, C->base[LONG], 1)), lp)));
        f = nd_ternary(C, t, nd_bin(C, t, O_AND, f, nd_int(C, t, C->base[LONG], 1)), vt, f);
        self = nd_new(C, N_COMMA, t, cp, nd_new(C, N_COMMA, t, cp, nd_new(C, N_COMMA, t, m->ty, o, m), self), sa);
        f = nd_cast(C, t, f, fp);
        { /* the function is calculated after the object: both are needed before the call */
            Node *sv, *fv, *both;
            sv = ph_once(C, self, &sa);
            fv = ph_once(C, f, &f);
            both = nd_new(C, N_COMMA, t, fp, nd_new(C, N_COMMA, t, fp, sv, fv), f);
            r = nd_new(C, N_BUILTIN, t, pt->base, sa, both);
            r->x = X; /* marks it: only cx_call knows what to do */
        }
        return r;
    }
}

/* ---- casts ---- */

static Node *cx_static(Cxx *X, Tok *t, Node *n, Type *ty, int strict) { /* static_cast<ty>(n); strict 0: tell by NULL that there is none */
    XC;
    Conv c;
    Type *to = xt_noref(ty), *from;
    if (ty->kind == VOID) { if (n->op == X_SET) return nd_int(C, t, C->base[INT], 0); return nd_new(C, N_CAST, t, C->base[VOID], ISCLASS(n->ty) ? cx_temp(X, t, n) : cx_rval(X, n), NULL); }
    if (ISREF(ty) && ISCLASS(to) && n->op != X_SET && n->op != X_LIST && ISCLASS(n->ty) && cx_isbase(X, n->ty, to) && !(n->ty->q & ~to->q) && (ty->cx == XT_RREF || cx_cat(n) == CAT_LVAL)) { /* down to the derived class */
        Path p = cx_path(X, to, n->ty);
        Node *r;
        if (p.vb || p.ambiguous) cc_error(C, t, "'%s' cannot be cast to '%s'", xt_str(X, n->ty), xt_str(X, ty));
        r = cx_addbytes(X, t, cx_addr(X, t, n), nd_int(C, t, C->base[LONG], -p.off), ty_ptr(C, to));
        return cx_fromref(X, t, r, ty);
    }
    if (ty->cx == XT_RREF && n->op != X_SET && n->op != X_LIST && cx_cat(n) != CAT_NEW && cv_only(X, n->ty, to)) { /* std::move */
        if (n->op == N_MEMBER && n->bits) n = cx_temp(X, t, cx_cast1(X, t, n, to));
        return cx_fromref(X, t, cx_addr(X, t, n), ty);
    }
    c = cx_conv(X, n, ty, CF_EXPLICIT);
    if (c.rank) return cx_fromref(X, t, cx_convflags(X, t, n, ty, "cast", CF_EXPLICIT), ty);
    if (ty->cx == XT_RREF && ISCLASS(to) && n->op != X_SET && n->op != X_LIST && ISCLASS(n->ty) && cx_isbase(X, to, n->ty) && !(n->ty->q & ~to->q)) return cx_fromref(X, t, cx_addr(X, t, cx_tobase(X, t, n, to)), ty);
    if (n->op != X_SET && n->op != X_LIST && !ISREF(ty)) {
        n = cx_rval(X, n);
        from = n->ty;
        if ((xt_isarith(from) || ISENUM(from)) && (xt_isarith(ty) || ISENUM(ty))) return cx_cast1(X, t, n, ty);
        if (xt_isptr(from) && xt_isptr(ty)) {
            Type *a = from->base, *b = ty->base;
            if (!(a->q & ~b->q)) {
                if (a->kind == VOID && b->kind != FUNC) return cx_cast1(X, t, n, ty);
                if (ISCLASS(a) && ISCLASS(b) && cx_isbase(X, a, b)) {
                    Path p = cx_path(X, b, a);
                    Node *again, *q;
                    if (p.vb || p.ambiguous) cc_error(C, t, "'%s' cannot be cast to '%s'", xt_str(X, from), xt_str(X, ty));
                    if (!p.off) return cx_cast1(X, t, n, ty);
                    q = ph_once(C, n, &again);
                    return cx_retype(X, nd_ternary(C, t, nd_bin(C, t, O_NE, q, nd_int(C, t, C->base[ULONG], 0)), cx_addbytes(X, t, again, nd_int(C, t, C->base[LONG], -p.off), xt_plain(X, ty)), nd_new(C, N_ICONST, t, xt_plain(X, ty), NULL, NULL)), xt_plain(X, ty));
                }
            }
        }
        if (from->cx == XT_MPTR && ty->cx == XT_MPTR && cv_only(X, from->base, ty->base) && cx_isbase(X, ty->cls, from->cls)) {
            Path p = cx_path(X, from->cls, ty->cls);
            Node *again, *q;
            if (!p.off) return cx_retype(X, n, xt_plain(X, ty));
            q = ph_once(C, cx_retype(X, n, C->base[LONG]), &again);
            return cx_retype(X, nd_ternary(C, t, nd_bin(C, t, O_EQ, q, nd_int(C, t, C->base[LONG], -1)), nd_int(C, t, C->base[LONG], -1), nd_bin(C, t, O_SUB, again, nd_int(C, t, C->base[LONG], p.off))), xt_plain(X, ty));
        }
        if (from->cx == XT_MFN && ty->cx == XT_MFN && xt_same(from->base, ty->base) && cx_isbase(X, ty->cls, from->cls)) return cx_mfnmove(X, t, n, xt_plain(X, ty), -cx_path(X, from->cls, ty->cls).off);
        if (from->kind == VEC && ty->kind == VEC) return cx_retype(X, nd_ccast(C, t, ty, n), xt_plain(X, ty));
    }
    if (strict) cc_error(C, t, "cannot cast '%s' to '%s'", n->op == X_LIST ? "{..}" : n->op == X_SET ? "(function)" : xt_str(X, n->ty), xt_str(X, ty));
    return NULL;
}

static Node *cx_reinterpret(Cxx *X, Tok *t, Node *n, Type *ty) {
    XC;
    if (n->op == X_SET) n = cx_setnode(X, t, n, ty->kind == PTR && xt_isptr(ty) && ty->base->kind == FUNC && ((DSet *)n->x)->n > 1 ? ty : C->base[VOID]);
    if (ISREF(ty)) return cx_fromref(X, t, cx_retype(X, nd_cast(C, t, cx_addr(X, t, cx_temp(X, t, n)), ty_ptr(C, ty->base)), ty), ty);
    n = cx_rval(X, n);
    if (xt_same(xt_plain(X, ty), n->ty)) return n;
    if ((n->ty->kind == PTR && (xt_isptr(ty) || (ty_isint(ty) && ty_bits(ty) >= 64))) || (xt_isptr(ty) && ty_isint(n->ty))) return cx_cast1(X, t, n, ty);
    if (n->ty->cx == ty->cx && (ty->cx == XT_MFN || ty->cx == XT_MPTR)) return cx_retype(X, n, ty);
    if ((ty->kind == VEC || n->ty->kind == VEC) && ty_size(C, t, ty) == ty_size(C, t, n->ty)) return cx_retype(X, nd_ccast(C, t, ty, n), xt_plain(X, ty));
    cc_error(C, t, "reinterpret_cast cannot make '%s' from '%s'", xt_str(X, ty), xt_str(X, n->ty));
    return NULL;
}

static Node *cx_constcast(Cxx *X, Tok *t, Node *n, Type *ty) {
    XC;
    if (ISREF(ty)) return cx_fromref(X, t, cx_retype(X, nd_cast(C, t, cx_addr(X, t, cx_temp(X, t, n)), ty_ptr(C, ty->base)), ty), ty);
    return cx_cast1(X, t, n, ty);
}

static Node *cx_ccast(Cxx *X, Tok *t, Node *n, Type *ty) { /* (ty)n */
    XC;
    Node *r;
    if (n->op == X_LIST) return cx_static(X, t, n, ty, 1);
    if (n->op != X_SET && !ISREF(ty) && ty->kind != VOID) {
        Node *v = ISCLASS(n->ty) ? n : cx_rval(X, n);
        if (xt_isptr(v->ty) && xt_isptr(ty) && !(ISCLASS(v->ty->base) && ISCLASS(ty->base) && v->ty->base->rec != ty->base->rec)) return cx_cast1(X, t, v, ty);
        if (xt_isptr(v->ty) && xt_isptr(ty)) { /* between classes, whatever const says */
            Type *q = ty_ptr(C, xt_qual(X, ty->base, v->ty->base->q));
            r = cx_static(X, t, v, q, 0);
            return cx_cast1(X, t, r ? r : v, ty);
        }
        if (xt_isptr(v->ty) && ty_isint(ty) && ty->kind != BOOL) return cx_cast1(X, t, v, ty);
        if (xt_isptr(ty) && (xt_isint(v->ty) || ISENUM(v->ty)) && !cx_isnull(v)) return cx_cast1(X, t, v, ty);
    }
    if (ISREF(ty) && n->op != X_SET && ISCLASS(n->ty) && ISCLASS(ty->base) && n->ty->rec != ty->base->rec && (cx_isbase(X, n->ty, ty->base) || cx_isbase(X, ty->base, n->ty))) return cx_static(X, t, cx_constcast(X, t, n, xt_ref(X, xt_plain(X, n->ty), cx_cat(n) != CAT_LVAL)), ty, 1);
    r = cx_static(X, t, n, ty, 0);
    if (r) return cx_prval(X, r, ty);
    if (ISREF(ty) || (n->op == X_SET) || xt_isptr(ty) || ty->kind == VEC || ty->cx) return cx_reinterpret(X, t, n, ty);
    return cx_static(X, t, n, ty, 1);
}

static Node *cx_typed(Cxx *X, Tok *t, Type *ty) { /* after a type: T(..), T{..} */
    XC;
    Args *a;
    if (ty->cx == XT_AUTO && ty->x) { /* X(..), where the arguments of the template X are to be found */
        a = cc_alloc(C, sizeof *a);
        if (TK(X) == '{') { Tok *save = C->t; Node *l = cx_list(X), *p; for (p = l->a; p; p = p->next) arg_put(X, a, p); ty = cx_ctad(X, t, ty->x, a->v, a->n, CF_LIST)->ty; C->t = save; return cx_listinit(X, t, cx_list(X), ty, CF_EXPLICIT); }
        expect(C, '(');
        cx_args(X, a, ')');
        ty = cx_ctad(X, t, ty->x, a->v, a->n, 0)->ty;
        return cx_construct(X, t, ty, a->v, a->n, CF_EXPLICIT);
    }
    if (ISCLASS(ty)) cx_complete(X, t, ty);
    if (TK(X) == '{') return cx_prval(X, cx_fromref(X, t, ISREF(ty) ? cx_convflags(X, t, cx_list(X), ty, "initialization", CF_EXPLICIT) : cx_listinit(X, t, cx_list(X), xt_plain(X, ty), CF_EXPLICIT), ty), ty);
    expect(C, '(');
    a = cc_alloc(C, sizeof *a);
    cx_args(X, a, ')');
    if (a->n == 1 && !ISCLASS(ty)) return cx_ccast(X, t, a->v[0], ty);
    if (ISCLASS(ty)) return cx_prval(X, cx_construct(X, t, xt_plain(X, ty), a->v, a->n, CF_EXPLICIT), ty);
    if (a->n) cc_error(C, t, "'%s' cannot be made from several values", xt_str(X, ty));
    if (ty->kind == VOID) return nd_new(C, N_CAST, t, ty, nd_int(C, t, C->base[INT], 0), NULL);
    return cx_listinit(X, t, nd_new(C, X_LIST, t, C->base[VOID], NULL, NULL), xt_plain(X, ty), 0); /* zero */
}

/* ---- the parser ---- */

static Node *cx_literal(Cxx *X) { /* a number, character or string, perhaps with a suffix of the program */
    XC;
    Tok *t = C->t;
    Node *n;
    if (t->k == T_STR) {
        Ident *suffix = NULL;
        Tok *q;
        int w;
        Type *e;
        for (q = t; q->k == T_STR; q++) if (q->id) suffix = q->id;
        w = CHAR;
        for (q = t; q->k == T_STR; q++) if (chr_width(q) != CHAR) w = chr_width(q);
        n = px_string(C);
        e = w == CHAR ? C->base[CHAR] : w == INT ? X->t_wchar : w == UINT ? X->t_c32 : X->t_c16;
        { Type *a = ty_new(C, ARRAY, xt_qual(X, e, Q_CONST)); a->len = n->ty->len; a->q = Q_CONST; n->ty = a; }
        if (suffix) {
            char b[80];
            Node *arg[2];
            DSet *s;
            Decl *d;
            Conv conv[2];
            snprintf(b, sizeof b, "operator\"\"%s", suffix->s);
            s = look_up(X, cc_id(C, b), 0);
            if (!s->n) cc_error(C, t, "'%s' is not declared", b);
            arg[0] = n; arg[1] = nd_int(C, t, C->t_size, n->ty->len - 1);
            d = cx_overload(X, t, s, NULL, arg, 2, 0, conv);
            return cx_callfn(X, t, d, NULL, arg, 2, conv, 0);
        }
        return n;
    }
    next(C);
    if (t->k == T_CHR) {
        int w = chr_width(t), v = chr_parse(C, t);
        Type *ty = w == INT ? X->t_wchar : w == UINT ? X->t_c32 : w == USHORT ? X->t_c16 : memchr(t->s, '\'', (size_t)t->len) && t->len > 4 && t->s[1] != '\\' ? C->base[INT] : C->base[CHAR];
        n = nd_int(C, t, C->base[ty->kind], v);
        n->ty = ty;
        return n;
    }
    { /* a suffix that C does not know is that of an operator */
        int hex = t->len > 1 && t->s[0] == '0' && (t->s[1] == 'x' || t->s[1] == 'X'), i, len = t->len;
        Tok k = *t;
        for (i = 0; i < len; i++) if (t->s[i] == '_' || (!hex && ((t->s[i] >= 'g' && t->s[i] <= 'z' && !strchr("lLuUfFijIJxX", t->s[i])) || (t->s[i] == 'i' && t->s[i + 1] != 0 && i + 1 < len)))) break;
        if (i < len || (!hex && len > 1 && strchr("hs", t->s[len - 1]))) {
            char b[80];
            Node *arg[1];
            DSet *s;
            Decl *d;
            Conv conv[1];
            int j = i;
            while (j > 0 && !pp_isdigit((unsigned char)t->s[j - 1]) && t->s[j - 1] != '.' && !hex) j--;
            k.len = j;
            n = num_parse(C, &k);
            snprintf(b, sizeof b, "operator\"\"%.*s", len - j, t->s + j);
            s = look_up(X, cc_id(C, b), 0);
            if (!s->n) cc_error(C, t, "'%s' is not declared", b);
            arg[0] = n->op == N_ICONST ? cx_cast1(X, t, n, X->t_ullong) : cx_cast1(X, t, n, C->base[LDBL]);
            d = cx_overload(X, NULL, s, NULL, arg, 1, 0, conv);
            if (d) return cx_callfn(X, t, d, NULL, arg, 1, conv, 0);
            { /* one that wants the text, or a template of characters */
                Tok *q = pp_text(C, t, cc_strn(C, t->s, (size_t)j), T_NUM);
                arg[0] = px_name(C, t, q->s);
                { Type *a = ty_new(C, ARRAY, xt_qual(X, C->base[CHAR], Q_CONST)); a->len = j + 1; arg[0]->ty = a; }
                d = cx_overload(X, NULL, s, NULL, arg, 1, 0, conv);
                if (d) return cx_callfn(X, t, d, NULL, arg, 1, conv, 0);
                { TArgs ta = {0}; for (i = 0; i < j; i++) { TArg v; memset(&v, 0, sizeof v); v.kind = TA_VAL; v.ty = C->base[CHAR]; v.v = t->s[i]; ta_push(X, &ta, v); } s->args = ta; s->targs = 1; d = cx_overload(X, t, s, NULL, NULL, 0, 0, NULL); return cx_callfn(X, t, d, NULL, NULL, 0, NULL, 0); }
            }
        }
        n = num_parse(C, t);
        for (i = 0, k.len = 0; i < len; i++) if (t->s[i] == 'l' || t->s[i] == 'L') k.len++;
        if (k.len == 2 && !(n->op == N_FCONST)) n = cx_retype(X, n, n->ty->kind == ULONG ? X->t_ullong : X->t_llong);
        return n;
    }
}

static int fold_op(Cxx *X, Tok *t, int *len) { /* a binary operator: its precedence, or 0 */
    (void)X;
    *len = 1;
    switch (t->k) {
    case T_DOTSTAR: case T_ARROWSTAR: return 14;
    case '*': case '/': case '%': return 13;
    case '+': case '-': return 12;
    case T_SHL: return 11;
    case '>': if (t->sp && t[1].k == '>') { if (t[1].sp && t[2].k == '=') { *len = 3; return 2; } *len = 2; return 11; } return 10;
    case '<': case T_LE: case T_GE: return 10;
    case T_EQ: case T_NE: return 9;
    case '&': return 8;
    case '^': return 7;
    case '|': return 6;
    case T_LAND: return 5;
    case T_LOR: return 4;
    case '=': case T_ADDA: case T_SUBA: case T_MULA: case T_DIVA: case T_MODA: case T_SHLA: case T_ANDA: case T_ORA: case T_XORA: return 2;
    case ',': return 1;
    }
    return 0;
}

static Node *cx_comma(Cxx *X, Tok *t, Node *a, Node *b) {
    XC;
    Node *arg[2], *n;
    arg[0] = a; arg[1] = b;
    if ((n = cx_operator(X, t, ",", arg, 2, 0)) != NULL) return n;
    if (a->op == X_SET) a = cx_setnode(X, t, a, C->base[VOID]);
    if (b->op == X_SET || b->op == X_LIST) return b;
    a = ISCLASS(a->ty) ? cx_retype(X, nd_new(C, N_CAST, t, C->base[VOID], cx_addr(X, t, cx_temp(X, t, a)), NULL), C->base[VOID]) : a->ty->kind == VOID ? a : cx_rval(X, a);
    if (cx_cat(b) == CAT_NEW) { if (b->op == N_OBJ) { Node *k = NEW(C, Node); *k = *b; k->a = nd_new(C, N_COMMA, t, b->a ? b->a->ty : C->base[VOID], a, b->a); return k; } return nd_new(C, N_COMMA, t, b->ty, a, b); }
    if (b->op == N_MEMBER && b->bits) return nd_new(C, N_COMMA, t, xt_plain(X, b->ty), a, cx_rval(X, b));
    { int cat = cx_cat(b); Node *p = cx_addr(X, t, b); n = nd_new(C, N_DEREF, t, b->ty, nd_new(C, N_COMMA, t, p->ty, a, p), NULL); n->cat = (uint8_t)cat; return n; }
}

static Node *cx_assignop(Cxx *X, Tok *t, Node *a, Node *b) { /* a = b */
    Node *arg[2], *n;
    arg[0] = a; arg[1] = b;
    if (a->op != X_LIST && a->op != X_SET && ISCLASS(a->ty)) {
        n = cx_operator(X, t, "=", arg, 2, 1);
        if (n) return n;
        { /* for the message */
            DSet *s = look_in(X, cx_class(a->ty)->d->sc, op_ident(X, "="), 0);
            Conv conv[2];
            Decl *d = cx_overload(X, t, s, NULL, arg, 2, CF_OPER, conv);
            return cx_callfn(X, t, d, a, &b, 1, conv + 1, 0);
        }
    }
    return cx_setto(X, t, a, b);
}

static Node *cx_binop(Cxx *X, Tok *t, int k, int len, Node *a, Node *b) {
    XC;
    Node *arg[2], *n;
    switch (k) {
    case '*': return cx_bin(X, t, O_MUL, a, b);
    case '/': return cx_bin(X, t, O_DIV, a, b);
    case '%': return cx_bin(X, t, O_REM, a, b);
    case '+': return cx_bin(X, t, O_ADD, a, b);
    case '-': return cx_bin(X, t, O_SUB, a, b);
    case T_SHL: return cx_bin(X, t, O_SHL, a, b);
    case '<': return cx_bin(X, t, O_LT, a, b);
    case '>': return len == 3 ? cx_asgop(X, t, O_SHR, a, b) : cx_bin(X, t, len == 2 ? O_SHR : O_GT, a, b);
    case T_LE: return cx_bin(X, t, O_LE, a, b);
    case T_GE: return cx_bin(X, t, O_GE, a, b);
    case T_EQ: return cx_bin(X, t, O_EQ, a, b);
    case T_NE: return cx_bin(X, t, O_NE, a, b);
    case '&': return cx_bin(X, t, O_AND, a, b);
    case '^': return cx_bin(X, t, O_XOR, a, b);
    case '|': return cx_bin(X, t, O_OR, a, b);
    case T_LAND: case T_LOR:
        arg[0] = a; arg[1] = b;
        if ((n = cx_operator(X, t, k == T_LAND ? "&&" : "||", arg, 2, 0)) != NULL) return n;
        return cx_boolean(X, nd_logic(C, t, k == T_LAND ? N_LAND : N_LOR, cx_cond(X, t, a), cx_cond(X, t, b)));
    case T_DOTSTAR: return cx_memptr(X, t, a, b, 0);
    case T_ARROWSTAR: arg[0] = a; arg[1] = b; if ((n = cx_operator(X, t, "->*", arg, 2, 0)) != NULL) return n; return cx_memptr(X, t, a, b, 1);
    case ',': return cx_comma(X, t, a, b);
    case '=': return cx_assignop(X, t, a, b);
    case T_ADDA: return cx_asgop(X, t, O_ADD, a, b);
    case T_SUBA: return cx_asgop(X, t, O_SUB, a, b);
    case T_MULA: return cx_asgop(X, t, O_MUL, a, b);
    case T_DIVA: return cx_asgop(X, t, O_DIV, a, b);
    case T_MODA: return cx_asgop(X, t, O_REM, a, b);
    case T_SHLA: return cx_asgop(X, t, O_SHL, a, b);
    case T_ANDA: return cx_asgop(X, t, O_AND, a, b);
    case T_ORA: return cx_asgop(X, t, O_OR, a, b);
    case T_XORA: return cx_asgop(X, t, O_XOR, a, b);
    }
    cc_error(C, t, "unexpected '%.*s'", t->len, t->s);
    return a;
}

static void fold_each(Cxx *X, void *p) { Node *n = cx_unary(X); arg_put(X, p, n); }

/* (pack op ...), (... op pack), (init op ... op pack), (pack op ... op init); NULL if it is something else. C->t is after "(". */
static Node *cx_fold(Cxx *X, Tok *t) {
    XC;
    Tok *end = cx_skip(X, t) - 1, *p, *dots = NULL, *op, *q;
    Node *init = NULL, *r = NULL;
    Args *a;
    Decl *pk[16];
    int len, left, i, depth = 0;
    for (p = t + 1; p < end; p++) {
        if (p->k == '(' || p->k == '[' || p->k == '{') depth++;
        else if (p->k == ')' || p->k == ']' || p->k == '}') depth--;
        else if (p->k == T_ELLIPSIS && !depth) { dots = p; break; }
    }
    if (!dots) return NULL;
    a = cc_alloc(C, sizeof *a);
    if (dots == t + 1) { /* (... op pack) */
        op = dots + 1;
        if (!fold_op(X, op, &len)) return NULL;
        C->t = op + len;
        if (!pk_find(X, C->t, end, pk, 16)) return NULL;
        cx_each(X, end, fold_each, a);
        C->t = end;
        left = 1;
    } else {
        for (op = dots - 1, i = 1; i < 4 && op > t; i++, op--) if (fold_op(X, op, &len) && op + len == dots) break;
        if (i == 4 || op <= t || !fold_op(X, op, &len) || op + len != dots) return NULL;
        if (op - 1 > t && op[-1].k == '>' && op[-1].sp && op->k == '>') { op--; fold_op(X, op, &len); }
        if (dots + 1 == end) { left = 0; C->t = t + 1; cx_each(X, op, fold_each, a); }
        else {
            q = dots + 1 + len;
            C->t = t + 1;
            if (pk_find(X, t + 1, op, pk, 16)) { cx_each(X, op, fold_each, a); C->t = q; init = cx_unary(X); left = 0; }
            else { init = cx_unary(X); C->t = q; cx_each(X, end, fold_each, a); C->t = end; left = 1; }
        }
    }
    C->t = end;
    expect(C, ')');
    if (!a->n && !init) {
        if (op->k == T_LAND || op->k == T_LOR) return nd_int(C, t, C->base[BOOL], op->k == T_LAND);
        if (op->k == ',') return nd_new(C, N_CAST, t, C->base[VOID], nd_int(C, t, C->base[INT], 0), NULL);
        cc_error(C, t, "an empty pack has no value here");
    }
    if (left) { r = init; for (i = 0; i < a->n; i++) r = r ? cx_binop(X, op, op->k, len, r, a->v[i]) : a->v[i]; }
    else { r = init; for (i = a->n - 1; i >= 0; i--) r = r ? cx_binop(X, op, op->k, len, a->v[i], r) : a->v[i]; }
    return r;
}

static Node *cx_primary(Cxx *X) {
    XC;
    Tok *t = C->t;
    Node *n;
    Name name;
    int k = kw(t);
    if (t->k == T_NUM || t->k == T_STR || t->k == T_CHR) return cx_literal(X);
    if (t->k == '(') {
        int na = X->noangle;
        if ((n = cx_fold(X, t)) != NULL) return n;
        C->t = t;
        next(C);
        X->noangle = 0;
        if (TK(X) == '{') n = cx_stmtexpr(X); else { n = cx_expr(X); n = n->dty || n->op == X_SET ? cx_retype(X, n, n->ty) : n; if (n->dty) { Node *q = NEW(C, Node); *q = *n; q->dty = NULL; n = q; } }
        X->noangle = na;
        expect(C, ')');
        return n;
    }
    if (t->k == '[') return cx_lambda(X);
    switch (k) {
    case KC_true: case KC_false: next(C); return nd_int(C, t, C->base[BOOL], k == KC_true);
    case KC_nullptr: next(C); return nd_new(C, N_ICONST, t, X->t_null, NULL, NULL);
    case KC_end: next(C); return nd_new(C, N_ICONST, t, C->base[LONG], NULL, NULL); /* __null */
    case KC_this: next(C); n = cx_thisnode(X, t); if (!n) cc_error(C, t, "'this' outside of a member function"); return n;
    case KC_static_cast: case KC_const_cast: case KC_dynamic_cast: case KC_reinterpret_cast: {
        Type *ty;
        int na = X->noangle;
        next(C);
        expect(C, '<');
        ty = cx_typeid(X);
        expect(C, '>');
        expect(C, '(');
        X->noangle = 0;
        n = cx_expr(X);
        X->noangle = na;
        expect(C, ')');
        return k == KC_static_cast ? cx_prval(X, cx_static(X, t, n, ty, 1), ty) : k == KC_const_cast ? cx_constcast(X, t, n, ty) : k == KC_dynamic_cast ? cx_dyncast(X, t, n, ty) : cx_reinterpret(X, t, n, ty);
    }
    case KC_typeid: return cx_typeinfo(X, t);
    case KC_operator: break;
    }
    if (kw_istype(k) || k == KC_typename || k == KC_decltype || k == K_typeof || k == KC_underlying) { /* int(x) */
        Specs s;
        if (k == KC_decltype && cx_skip(X, t + 1)->k == T_SCOPE) { Tok *e = cx_skip(X, t + 1); if (e[1].k == T_ID && !(e[2].k == T_SCOPE)) { cx_name(X, &name, 0); if (!cx_nametype(X, &name)) return cx_idexpr(X, &name); C->t = t; } }
        cx_specs(X, &s, 9);
        if (!s.ty) cc_error(C, t, "expected a type");
        if (TK(X) != '(' && TK(X) != '{') cc_error(C, C->t, "expected '(' after a type");
        return cx_typed(X, t, s.ty);
    }
    if (t->k != T_SCOPE && !(t->k == T_ID && (!k || k == KC_operator))) cc_error(C, t, "unexpected '%.*s'", t->k == T_EOF ? 3 : t->len, t->k == T_EOF ? "end" : t->s);
    if (t->k == T_ID && !k && !strncmp(t->id->s, "__", 2)) { /* questions about types, and functions of the compiler */
        const char *s = t->id->s;
        if (!strncmp(s, "__is_", 5) || !strncmp(s, "__has_", 6) || !strncmp(s, "__array_", 8)) { if (t[1].k == '(' && (n = cx_trait(X, t)) != NULL) return n; }
        if (!strcmp(s, "__func__") || !strcmp(s, "__FUNCTION__") || !strcmp(s, "__PRETTY_FUNCTION__")) {
            next(C);
            n = px_name(C, t, cx_fnname(X, s[2] == 'P'));
            { Type *a = ty_new(C, ARRAY, xt_qual(X, C->base[CHAR], Q_CONST)); a->len = n->ty->len; a->q = Q_CONST; n->ty = a; }
            return n;
        }
        if (!strcmp(s, "__builtin_LINE") || !strcmp(s, "__builtin_COLUMN") || !strcmp(s, "__builtin_FILE") || !strcmp(s, "__builtin_FUNCTION")) {
            const Tok *at = X->site ? X->site : t;
            next(C); expect(C, '('); expect(C, ')');
            if (s[10] == 'L') return nd_int(C, t, C->base[INT], at->line);
            if (s[10] == 'C') { int col = 1; const char *p = at->at; while (p && p > at->file->buf && p[-1] != '\n') { p--; col++; } return nd_int(C, t, C->base[INT], col); }
            return cx_rval(X, px_name(C, t, s[11] == 'I' ? at->file->name : cx_fnname(X, 0)));
        }
        if (!strcmp(s, "__builtin_offsetof")) return cx_offsetof(X, t);
        if (!strcmp(s, "__builtin_addressof")) { next(C); expect(C, '('); n = cx_expr(X); expect(C, ')'); if (n->op == X_SET) n = cx_setnode(X, t, n, C->base[VOID]); return cx_addr(X, t, n); }
        if (!strcmp(s, "__builtin_launder")) { next(C); expect(C, '('); n = cx_rval(X, cx_expr(X)); expect(C, ')'); return n; }
        if (!strcmp(s, "__builtin_is_constant_evaluated")) { next(C); expect(C, '('); expect(C, ')'); return nd_new(C, N_CONSTP, t, C->base[INT], NULL, NULL); } /* yes, if a constant is calculated */
        if (!strcmp(s, "__builtin_constant_p")) { next(C); expect(C, '('); { /* the argument is never calculated; in a constant expression the answer depends on where it is asked */
            int nt = X->ntemps;
            n = cx_expr(X); expect(C, ')');
            X->ntemps = nt;
            if (n->op == X_SET || n->op == X_LIST) return nd_int(C, t, C->base[INT], 0);
            if (nd_isconst(n) || cx_isconst(X, n)) return nd_int(C, t, C->base[INT], 1);
            return nd_new(C, N_CONSTP, t, C->base[INT], ISCLASS(n->ty) ? n : cx_rval(X, n), NULL);
        } }
        if (!strcmp(s, "__extension__")) { next(C); return cx_unary(X); }
    }
    cx_name(X, &name, 0);
    n = NULL;
    { Decl *d = look_one(name.set); if (d && !d_isfn(d) && (d->kind == D_TYPE || (d->kind == D_TMPL && d->sub != D_VAR))) { Type *ty = cx_nametype(X, &name); if (TK(X) == '(' || TK(X) == '{') return cx_typed(X, t, ty); cc_error(C, t, "'%s' is a type", name.id->s); } }
    n = cx_idexpr(X, &name);
    if (!n) return ph_builtin_cx(X, t);
    return n;
}

static Node *cx_postfix(Cxx *X, Node *n) {
    XC;
    for (;;) {
        Tok *t = C->t;
        switch (t->k) {
        case '(': next(C); n = cx_call(X, t, n); continue;
        case '[': {
            Node *arg[2], *r;
            int na = X->noangle;
            next(C);
            X->noangle = 0;
            arg[0] = n;
            arg[1] = TK(X) == '{' ? cx_list(X) : cx_expr(X);
            X->noangle = na;
            expect(C, ']');
            if (n->op != X_SET && ISCLASS(n->ty) && (r = cx_operator(X, t, "[]", arg, 2, 1)) != NULL) { n = r; continue; }
            {
                int cat = n->op != X_SET && n->ty->kind == ARRAY ? cx_cat(n) : CAT_LVAL;
                Node *a, *b;
                if (n->op != X_SET && n->ty->kind == VEC && !nd_islval(n)) n = cx_temp(X, t, n);
                if (n->op != X_SET && n->ty->kind == VEC) { Type *e = n->ty->base; a = nd_cast(C, t, nd_addr(C, t, n), ty_ptr(C, xt_qual(X, e, n->ty->q))); }
                else a = cx_operand(X, t, n, NULL);
                b = cx_operand(X, t, arg[1], NULL);
                if (xt_isptr(b->ty) && !xt_isptr(a->ty) && cx_effects(a) && cx_effects(b)) { Node *one = cx_first(X, t, &a); r = cx_bin(X, t, O_ADD, a, b); r = nd_new(C, N_COMMA, t, r->ty, one, r); }
                else r = cx_bin(X, t, O_ADD, a, b);
                if (!xt_isptr(r->ty)) cc_error(C, t, "'%s' cannot be indexed", xt_str(X, a->ty));
                n = nd_new(C, N_DEREF, t, r->ty->base, r, NULL);
                if (cat != CAT_LVAL) n->cat = CAT_XVAL;
            }
            continue;
        }
        case '.': case T_ARROW: next(C); n = cx_member(X, t, n, t->k == T_ARROW); continue;
        case T_INC: case T_DEC: next(C); n = cx_incdec(X, t, n, t->k == T_DEC, 1); continue;
        }
        return n;
    }
}

static Node *cx_sizeof(Cxx *X, Tok *t, int align) {
    XC;
    Type *ty;
    if (!align && TK(X) == T_ELLIPSIS) { /* sizeof...(pack) */
        Decl *d;
        next(C);
        expect(C, '(');
        d = look_one(look_up(X, C->t->id, 0));
        if (!d || d->kind != D_PACK) cc_error(C, C->t, "this is not a pack");
        next(C);
        expect(C, ')');
        return nd_int(C, t, C->t_size, d->npack);
    }
    if (TK(X) == '(' && (next(C), cx_istypeid(X, 0))) { ty = cx_typeid(X); expect(C, ')'); if (TK(X) == '{') { C->t = t + 1; goto value; } }
    else {
        Node *n;
        C->t = t + 1;
    value:
        X->uneval++;
        n = cx_unary(X);
        X->uneval--;
        if (n->op == X_SET) cc_error(C, t, "a function has no size");
        if (!align && n->op == N_MEMBER && n->bits) cc_error(C, t, "a bit-field has no size");
        ty = n->ty;
    }
    ty = xt_noref(ty);
    cx_complete(X, t, ty);
    { Type *e = ty; while (e->kind == ARRAY) e = e->base; cx_complete(X, t, e); }
    if (align) return nd_int(C, t, C->t_size, ty_align(C, t, ty));
    return cx_retype(X, nd_sizeof(C, t, ty), C->t_size);
}

static int cx_throws(Cxx *X, Node *n); /* can this expression throw? */

static Node *cx_unary(Cxx *X) {
    XC;
    Tok *t = C->t;
    Node *n, *r;
    int k = kw(t);
    switch (t->k) {
    case T_INC: case T_DEC: next(C); return cx_incdec(X, t, cx_unary(X), t->k == T_DEC, 0);
    case '&':
        next(C);
        if ((TK(X) == T_ID && !KW(X)) || TK(X) == T_SCOPE) { /* &C::member */
            Name m;
            Tok *save = C->t;
            Decl *d;
            cx_name(X, &m, 0);
            d = look_one(m.set);
            if (m.in && m.in->kind == SC_CLASS && d && !d->isstatic && (d->kind == D_FIELD || d_isfn(d)) && TK(X) != '(' && TK(X) != '.' && TK(X) != T_ARROW && TK(X) != '[') {
                if (d->kind == D_FIELD) {
                    if (d->fld && d->fld->isbit) cc_error(C, t, "a bit-field has no address");
                    n = nd_int(C, t, C->base[LONG], d->off);
                    return cx_retype(X, n, xt_mptr(X, d->in->d->ty, d->ty));
                }
                n = cx_idexpr(X, &m);
                if (((DSet *)n->x)->n == 1 && d->kind == D_FUNC) { Type *ty = xt_mptr(X, d->in->d->ty, d->ty); return cx_retype(X, cx_mfnconst(X, t, d, ty), ty); }
                n->i = 1; /* the address was taken */
                return n;
            }
            C->t = save;
        }
        n = cx_unary(X);
        if (n->op == X_SET) { DSet *s = n->x; if (s->n == 1 && s->v[0]->kind == D_FUNC && !(s->v[0]->in && s->v[0]->in->kind == SC_CLASS && !s->v[0]->isstatic)) return cx_rval(X, cx_fnnode(X, t, s->v[0])); { Node *q = NEW(C, Node); *q = *n; q->i = 1; return q; } }
        if ((r = cx_operator(X, t, "&", &n, 1, 0)) != NULL) return r;
        if (cx_cat(n) != CAT_LVAL) cc_error(C, t, "a temporary value has no address");
        if (n->op == N_MEMBER && n->bits) cc_error(C, t, "a bit-field has no address");
        return cx_addr(X, t, n);
    case '*':
        next(C);
        n = cx_unary(X);
        if (n->op != X_SET && (r = cx_operator(X, t, "*", &n, 1, 0)) != NULL) return r;
        n = cx_rval(X, cx_operand(X, t, n, NULL));
        if (!xt_isptr(n->ty)) cc_error(C, t, "'%s' cannot be dereferenced", xt_str(X, n->ty));
        if (n->ty->base->kind == VOID) cc_error(C, t, "'void *' cannot be dereferenced");
        return nd_new(C, N_DEREF, t, n->ty->base, n, NULL);
    case '+': case '-': case '~':
        next(C);
        n = cx_unary(X);
        if (n->op != X_SET && (r = cx_operator(X, t, t->k == '+' ? "+" : t->k == '-' ? "-" : "~", &n, 1, 0)) != NULL) return r;
        n = cx_rval(X, cx_operand(X, t, n, NULL));
        if (t->k == '+' && xt_isptr(n->ty)) return n;
        if (n->ty->kind == VEC) return t->k == '+' ? n : nd_un(C, t, t->k == '-' ? O_NEG : O_NOT, n);
        if (!(xt_isarith(n->ty) || (ISENUM(n->ty) && !xt_enum(n->ty)->scoped))) cc_error(C, t, "operand of '%.*s' is '%s'", t->len, t->s, xt_str(X, n->ty));
        n = nd_promote(C, n);
        { Type *ty = xt_promoted(X, n->ty); n = cx_cast1(X, t, n, ty); return t->k == '+' ? n : cx_retype(X, nd_un(C, t, t->k == '-' ? O_NEG : O_NOT, n), ty); }
    case '!':
        next(C);
        n = cx_unary(X);
        if (n->op != X_SET && (r = cx_operator(X, t, "!", &n, 1, 0)) != NULL) return r;
        if (n->op != X_SET && n->ty->kind == VEC) return nd_lnot(C, t, n);
        return cx_boolean(X, nd_lnot(C, t, cx_cond(X, t, n)));
    case '(':
        next(C);
        if (cx_istypeid(X, 0)) {
            Type *ty = cx_typeid(X);
            if (ty->kind == FUNC) { C->t = t; break; } /* (T()) is a value */
            expect(C, ')');
            if (TK(X) == '{') return cx_postfix(X, cx_typed(X, t, ty)); /* (T){..} */
            return cx_ccast(X, t, cx_unary(X), ty);
        }
        C->t = t;
        break;
    case T_LAND: /* the address of a label */
        next(C);
        n = nd_new(C, N_LABADDR, t, ty_ptr(C, C->base[VOID]), NULL, NULL);
        n->sym = ps_label(C, C->t);
        next(C);
        return n;
    case T_SCOPE: if (kw(t + 1) == KC_new) { next(C); next(C); return cx_new(X, t, 1); } if (kw(t + 1) == KC_delete) { next(C); next(C); return cx_delete(X, t, 1); } break;
    }
    switch (k) {
    case K_sizeof: next(C); return cx_sizeof(X, t, 0);
    case K_alignof: next(C); return cx_sizeof(X, t, 1);
    case KC_new: next(C); return cx_new(X, t, 0);
    case KC_delete: next(C); return cx_delete(X, t, 0);
    case KC_noexcept: {
        int r1, na = X->noangle;
        next(C);
        expect(C, '(');
        X->noangle = 0;
        X->uneval++;
        n = cx_expr(X);
        X->uneval--;
        X->noangle = na;
        expect(C, ')');
        r1 = cx_throws(X, n);
        return nd_int(C, t, C->base[BOOL], !r1);
    }
    case K_real: case K_imag: next(C); n = cx_rval(X, cx_unary(X)); if (n->ty->kind != CPLX) return k == K_real ? n : nd_cast(C, t, nd_int(C, t, C->base[INT], 0), n->ty); r = nd_new(C, N_SWZ, t, n->ty->base, n, NULL); r->swz[0] = k == K_imag; return r;
    }
    return cx_postfix(X, cx_primary(X));
}

static Node *cx_binary(Cxx *X, Node *a, int least) {
    XC;
    for (;;) {
        Tok *t = C->t;
        int len, p = fold_op(X, t, &len), q, l2;
        Node *b;
        if (p < least || p < 3) return a;
        if (t->k == '>' && X->noangle) return a;
        if (t[len].k == T_ELLIPSIS) return a; /* a fold expression */
        C->t += len;
        b = cx_unary(X);
        for (;;) { q = fold_op(X, C->t, &l2); if (q <= p || (C->t->k == '>' && X->noangle)) break; { Tok *was = C->t; b = cx_binary(X, b, p + 1); if (C->t == was) break; } }
        a = cx_binop(X, t, t->k, len, a, b);
    }
}

static Node *cx_copied(Cxx *X, Tok *t, Node *n, Type *ty) { return ISCLASS(ty) && n->op != X_LIST && ISCLASS(n->ty) && n->ty->rec == ty->rec && cx_cat(n) != CAT_NEW ? cx_construct(X, t, ty, &n, 1, 0) : cx_convert(X, t, n, ty, "operand"); }
static Node *cx_ternary(Cxx *X, Tok *t, Node *c, Node *a, Node *b) {
    XC;
    Node *n;
    int same, ca, cb;
    if (c->op != X_SET && c->ty->kind == VEC) return nd_ternary(C, t, c, a, b);
    c = cx_cond(X, t, c);
    if (a->op == X_SET) a = cx_setnode(X, t, a, b->op == X_SET ? C->base[VOID] : b->ty);
    if (b->op == X_SET) b = cx_setnode(X, t, b, a->ty);
    if (a->op == X_LIST || b->op == X_LIST) cc_error(C, t, "a list cannot be used here");
    if (a->ty->kind == VOID || b->ty->kind == VOID) {
        if (a->ty->kind != b->ty->kind && !((a->ty->kind == VOID && a->label == 77) || (b->ty->kind == VOID && b->label == 77))) cc_error(C, t, "operands of '?:' are '%s' and '%s'", xt_str(X, a->ty), xt_str(X, b->ty)); /* 77: throw */
        if (a->ty->kind != b->ty->kind) { /* the value is that of the other operand */
            Node *v = a->ty->kind == VOID ? b : a, *th = a->ty->kind == VOID ? a : b, *z;
            int lv = cx_cat(v) == CAT_LVAL && v->ty->kind != ARRAY;
            Type *pt = lv ? ty_ptr(C, v->ty) : NULL;
            if (lv) { z = nd_new(C, N_COMMA, t, pt, th, nd_new(C, N_ICONST, t, pt, NULL, NULL)); v = cx_addr(X, t, v); }
            else if (ISCLASS(v->ty)) { pt = ty_ptr(C, v->ty); v = cx_addr(X, t, cx_temp(X, t, v)); z = nd_new(C, N_COMMA, t, pt, th, nd_new(C, N_ICONST, t, pt, NULL, NULL)); }
            else { v = cx_rval(X, v); z = nd_new(C, N_COMMA, t, v->ty, th, xt_isfloat(v->ty) ? nd_flo(C, t, v->ty, 0) : nd_new(C, N_ICONST, t, v->ty, NULL, NULL)); }
            n = nd_new(C, N_COND, t, v->ty, th == a ? z : v, th == a ? v : z);
            n->c = c;
            if (!pt) return n;
            n = nd_new(C, N_DEREF, t, pt->base, n, NULL);
            if (!lv) n->cat = CAT_XVAL;
            return n;
        }
        n = nd_new(C, N_COND, t, C->base[VOID], a, b);
        n->c = c;
        return n;
    }
    ca = cx_cat(a); cb = cx_cat(b);
    same = xt_same(a->ty, b->ty);
    if (!same && (ISCLASS(a->ty) || ISCLASS(b->ty) || (ca == cb && ca != CAT_NEW && xt_same(xt_plain(X, a->ty), xt_plain(X, b->ty))))) { /* one becomes the type of the other */
        Type *ta = ca == CAT_NEW ? xt_plain(X, a->ty) : xt_ref(X, a->ty, ca == CAT_XVAL), *tb = cb == CAT_NEW ? xt_plain(X, b->ty) : xt_ref(X, b->ty, cb == CAT_XVAL);
        Conv x = {0}, y = {0};
        if (ISREF(tb) && ca != CAT_NEW && (cb == CAT_XVAL || ca == CAT_LVAL) && (y = cx_conv(X, a, tb, CF_NOUSER)).rank && y.ref && cv_only(X, a->ty, b->ty)) { a = cx_fromref(X, t, cx_apply(X, t, a, tb, &y, 0), tb); }
        else if (ISREF(ta) && cb != CAT_NEW && (ca == CAT_XVAL || cb == CAT_LVAL) && (x = cx_conv(X, b, ta, CF_NOUSER)).rank && x.ref && cv_only(X, b->ty, a->ty)) { b = cx_fromref(X, t, cx_apply(X, t, b, ta, &x, 0), ta); }
        else {
            int related = ISCLASS(a->ty) && ISCLASS(b->ty);
            Type *pa = xt_plain(X, xt_decay(X, a->ty)), *pb = xt_plain(X, xt_decay(X, b->ty));
            y = cx_conv(X, a, pb, 0); x = cx_conv(X, b, pa, 0);
            if (related && a->ty->rec == b->ty->rec) { a = cx_copied(X, t, a, pa); b = cx_copied(X, t, b, pa); }
            else if (y.rank && x.rank) cc_error(C, t, "operands of '?:' are '%s' and '%s'", xt_str(X, a->ty), xt_str(X, b->ty));
            else if (y.rank) { a = cx_apply(X, t, a, pb, &y, 0); b = cx_copied(X, t, b, pb); }
            else if (x.rank) { b = cx_apply(X, t, b, pa, &x, 0); a = cx_copied(X, t, a, pa); }
            else { a = cx_operand(X, t, a, b); b = cx_operand(X, t, b, a); }
        }
        ca = cx_cat(a); cb = cx_cat(b);
        same = xt_same(a->ty, b->ty);
    }
    if (c->op == N_ICONST && same && ca == cb) return c->i ? a : b;
    if (same && ca == cb && ca != CAT_NEW && !(a->op == N_MEMBER && a->bits) && !(b->op == N_MEMBER && b->bits)) {
        Node *p = cx_addr(X, t, a), *q = cx_addr(X, t, b);
        n = nd_new(C, N_COND, t, p->ty, p, q);
        n->c = c;
        n = nd_new(C, N_DEREF, t, a->ty, n, NULL);
        n->cat = (uint8_t)ca;
        return n;
    }
    if (ISCLASS(a->ty)) {
        Type *ty = xt_plain(X, a->ty);
        if (!ISCLASS(b->ty) || a->ty->rec != b->ty->rec) cc_error(C, t, "operands of '?:' are '%s' and '%s'", xt_str(X, a->ty), xt_str(X, b->ty));
        a = cx_copied(X, t, a, ty); b = cx_copied(X, t, b, ty);
        if (a->op == N_OBJ && b->op == N_OBJ) { /* both make the same object */
            Node *o = NEW(C, Node), *m;
            *o = *a;
            b->sym->fwd = a->sym;
            m = nd_new(C, N_COND, t, C->base[VOID], nd_new(C, N_CAST, t, C->base[VOID], a->a, NULL), nd_new(C, N_CAST, t, C->base[VOID], b->a, NULL));
            m->c = c;
            o->a = m;
            return o;
        }
        n = nd_new(C, N_COND, t, ty, a, b);
        n->c = c;
        return n;
    }
    a = cx_rval(X, a); b = cx_rval(X, b);
    {
        Type *ty;
        if (xt_same(a->ty, b->ty)) ty = a->ty;
        else if ((xt_isarith(a->ty) || ISENUM(a->ty)) && (xt_isarith(b->ty) || ISENUM(b->ty))) ty = cx_arith(X, a, b);
        else if (a->ty->kind == VEC || b->ty->kind == VEC) return nd_ternary(C, t, c, a, b);
        else ty = cx_ptrcommon(X, t, a, b);
        a = cx_applystd(X, t, a, ty); b = cx_applystd(X, t, b, ty);
        if (c->op == N_ICONST) return c->i ? a : b;
        n = nd_new(C, N_COND, t, xt_plain(X, ty), a, b);
        n->c = c;
        return n;
    }
}

static Node *cx_condexpr(Cxx *X) {
    XC;
    Node *n = cx_binary(X, cx_unary(X), 3), *a, *b;
    Tok *t = C->t;
    int na = X->noangle;
    if (t->k != '?') return n;
    next(C);
    if (TK(X) == ':') { Node *again; next(C); n = ph_once(C, cx_rval(X, cx_operand(X, t, n, NULL)), &again); return cx_ternary(X, t, n, again, cx_assign(X)); }
    X->noangle = 0;
    a = cx_expr(X);
    X->noangle = na;
    expect(C, ':');
    b = cx_assign(X);
    return cx_ternary(X, t, n, a, b);
}

static Node *cx_assign(Cxx *X) {
    XC;
    Tok *t = C->t;
    Node *n, *b;
    int len, p;
    if (kw(t) == KC_throw) return cx_throw(X);
    if (t->k == '{') return cx_list(X);
    n = cx_condexpr(X);
    t = C->t;
    p = fold_op(X, t, &len);
    if (p != 2 || t[len].k == T_ELLIPSIS || (t->k == '>' && X->noangle)) return n;
    C->t += len;
    b = TK(X) == '{' ? cx_list(X) : cx_assign(X);
    return cx_binop(X, t, t->k, len, n, b);
}

static Node *cx_expr(Cxx *X) {
    XC;
    Node *n = cx_assign(X);
    while (TK(X) == ',' && C->t[1].k != T_ELLIPSIS) { Tok *t = C->t; next(C); n = cx_comma(X, t, n, cx_assign(X)); }
    return n;
}
