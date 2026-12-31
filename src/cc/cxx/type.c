/* Types of C++: how they are made, compared and written, and the parts of declarations. */

typedef struct Specs { Type *ty; int st, any; Attr a; uint8_t isfriend, isvirtual, isexplicit, isconstexpr, ismutable, isdef; Decl *def; } Specs;
typedef struct Name { Tok *tok; Ident *id; Scope *in; Type *dep; DSet *set; TArgs args; int hasargs, global, isop; Type *conv; Tok *end; } Name;
typedef struct Dcl { Tok *tok; Name n; int named; Type *ty; Param *par; int isfn; Type *trail; Tok *noex; int isinit; int pack; Scope *psc; /* where the parameters are */ Attr at; } Dcl;

static Node *cx_assign(Cxx *X);
static Node *cx_expr(Cxx *X);
static Node *cx_condexpr(Cxx *X);
static int64_t cx_constval(Cxx *X, Tok *t, Node *n, Type *ty);
static Type *cx_typeid(Cxx *X);
static int cx_istypeid(Cxx *X, int follow);
static Type *cx_tid(Cxx *X, Tok *t, Decl *tmpl, TArgs a);
static Type *cx_classspec(Cxx *X, Specs *s, int k);
static Type *cx_enumspec(Cxx *X, Specs *s);
static void cx_declarator(Cxx *X, Type *base, Dcl *d, int named);
static Type *cx_exprtype(Cxx *X, Node *n);
static int cx_isconst(Cxx *X, Node *n); /* is it a constant expression? */
static Node *cx_convert(Cxx *X, Tok *t, Node *n, Type *ty, const char *what);
static TArg cx_valarg(Cxx *X, Tok *t, Node *n, Type *ty);
static Param *cx_params(Cxx *X, int *variadic);
static void cx_specs(Cxx *X, Specs *s, int member);
static void cx_name(Cxx *X, Name *n, int want);
static Type *cx_ptrops(Cxx *X, Type *ty, Dcl *d);
static void cx_attrs(Cxx *X, Attr *a, Decl *d);

/* ---- making types ---- */

static Type *xt_new(Cxx *X, int cx, int kind, Type *base) { Type *t = ty_new(X->C, kind, base); t->cx = (uint8_t)cx; return t; }
static Type *xt_ref(Cxx *X, Type *t, int rv) {
    if (ISREF(t)) return t->cx == XT_LREF || rv ? t : xt_new(X, XT_LREF, PTR, t->base);
    return xt_new(X, rv ? XT_RREF : XT_LREF, PTR, t);
}
static Type *xt_noref(Type *t) { return ISREF(t) ? t->base : t; }
static Type *xt_qual(Cxx *X, Type *t, int q) { return ISREF(t) || t->kind == FUNC || !q ? t : ty_qual(X->C, t, q, 0); }
static Type *xt_plain(Cxx *X, Type *t) { /* without const and volatile */
    Type *n;
    if (t->kind == ARRAY && t->q) { n = NEW(X->C, Type); *n = *t; n->q = 0; n->base = xt_plain(X, t->base); return n; }
    if (!t->q || t->kind == FUNC) return t;
    if (!t->cx && t->kind <= DOUBLE && !t->align) return X->C->base[t->kind];
    n = NEW(X->C, Type);
    *n = *t;
    n->q = 0;
    return n;
}
static Type *xt_decay(Cxx *X, Type *t) { /* the type of a parameter passed by value */
    if (t->kind == ARRAY) return ty_ptr(X->C, t->base);
    if (t->kind == FUNC) return ty_ptr(X->C, t);
    return xt_plain(X, t);
}
static Type *xt_mptr(Cxx *X, Type *cls, Type *to) {
    Type *t = xt_new(X, to->kind == FUNC ? XT_MFN : XT_MPTR, to->kind == FUNC ? STRUCT : LONG, to);
    t->cls = cls;
    if (to->kind == FUNC) t->rec = &X->mfnrec;
    return t;
}

static int xt_isfloat(const Type *t) { return !t->cx && ty_isflo(t); }
static int xt_isint(const Type *t) { return ty_isint(t) && (t->cx == XT_NONE || (t->cx >= XT_SCHAR && t->cx <= XT_C32)); } /* not enumerations and pointers to members */
static int xt_isarith(const Type *t) { return xt_isint(t) || xt_isfloat(t) || (t->kind == CPLX && !t->cx); }
static int xt_isptr(const Type *t) { return t->kind == PTR && !t->cx; }
static int xt_isscalar(const Type *t) { return t->kind != VOID && t->kind != ARRAY && t->kind != FUNC && !ISCLASS(t) && !ISREF(t); }
static Decl *xt_enum(const Type *t) { return ISENUM(t) ? t->x : NULL; }

static int xt_dep(const Type *t);
static int ta_dep(const TArg *a) {
    int i;
    if (a->pack || a->kind == TA_DEP) return 1;
    if (a->kind == TA_TYPE) return xt_dep(a->ty);
    if (a->kind == TA_PACK) for (i = 0; i < a->n; i++) if (ta_dep(&a->arg[i])) return 1;
    if (a->kind == TA_TMPL) return a->d->istparam;
    return 0;
}
static int tas_dep(const TArgs *a) { int i; for (i = 0; i < a->n; i++) if (ta_dep(&a->v[i])) return 1; return 0; }
static int xt_dep(const Type *t) { /* does it depend on template parameters? */
    const Field *f;
    for (; t; t = t->base) {
        if (t->cx >= XT_DEP) return 1;
        if ((t->cx == XT_MPTR || t->cx == XT_MFN) && xt_dep(t->cls)) return 1;
        if (t->kind == FUNC) for (f = t->params; f; f = f->next) if (xt_dep(f->ty)) return 1;
    }
    return 0;
}

static int xt_same(const Type *a, const Type *b);
static int tok_same(const Tok *a, const Tok *ae, const Tok *b, const Tok *be) {
    for (; a < ae && b < be; a++, b++) if (a->k != b->k || a->len != b->len || memcmp(a->s, b->s, (size_t)a->len)) return 0;
    return a >= ae && b >= be;
}
static int tas_same(const TArg *a, int na, const TArg *b, int nb);
static int ta_same(const TArg *a, const TArg *b);
static const Decl *tok_bound(const Scope *s, const Ident *id) { for (; s && s->kind == SC_TMPL; s = s->up) { const Decl *d; for (d = s->first; d; d = d->next) if (d->id == id) return d; } return NULL; }
static int tok_means(const TArg *a, const TArg *b) { /* the same expression in two places? The parameters in it may have other names */
    const Tok *t, *u;
    if (a->to - a->from != b->to - b->from) return 0;
    for (t = a->from, u = b->from; t < a->to; t++, u++) {
        const Decl *p, *q;
        if (t->k != T_ID || u->k != T_ID) { if (!tok_same(t, t + 1, u, u + 1)) return 0; continue; }
        if (a->sc == b->sc || !a->sc || !b->sc) { if (t->id != u->id) return 0; continue; }
        p = tok_bound(a->sc, t->id); q = tok_bound(b->sc, u->id);
        if (p == q) { if (t->id != u->id) return 0; continue; }
        if (!p || !q || p->kind != q->kind) return 0;
        if (p->targ.kind || q->targ.kind) { if (!ta_same(&p->targ, &q->targ)) return 0; }
        else if (p->off != q->off) return 0;
    }
    return 1;
}
static int ta_same(const TArg *a, const TArg *b) {
    if (a->kind != b->kind || a->pack != b->pack) return 0;
    switch (a->kind) {
    case TA_TYPE: return xt_same(a->ty, b->ty);
    case TA_VAL: return a->v == b->v && a->d == b->d;
    case TA_TMPL: return a->d == b->d || (a->d->istparam && b->d->istparam && a->d->off == b->d->off);
    case TA_PACK: return tas_same(a->arg, a->n, b->arg, b->n);
    case TA_DEP: return a->id || b->id ? a->id == b->id && xt_same(a->ty, b->ty) : tok_means(a, b);
    }
    return 1;
}
static int tas_same(const TArg *a, int na, const TArg *b, int nb) { int i; if (na != nb) return 0; for (i = 0; i < na; i++) if (!ta_same(&a[i], &b[i])) return 0; return 1; }

static int xt_same(const Type *a, const Type *b) {
    const Field *p, *q;
    for (;; a = a->base, b = b->base) {
        if (a == b) return 1;
        if (a->kind != b->kind || a->cx != b->cx || a->q != b->q) return 0;
        switch (a->cx) {
        case XT_NULL: return 1;
        case XT_ENUM: return a->x == b->x;
        case XT_SCHAR: case XT_LLONG: case XT_WCHAR: case XT_C8: case XT_C16: case XT_C32: return 1;
        case XT_MPTR: case XT_MFN: if (!xt_same(a->cls, b->cls)) return 0; continue;
        case XT_DEP: if (!ta_same(a->x, b->x)) return 0; continue;
        case XT_TPARAM: return a->x == b->x || (((Decl *)a->x)->off == ((Decl *)b->x)->off);
        case XT_TID: return (a->x == b->x || (((Decl *)a->x)->istparam && ((Decl *)b->x)->istparam && ((Decl *)a->x)->off == ((Decl *)b->x)->off)) && tas_same(a->args.v, a->args.n, b->args.v, b->args.n);
        case XT_NAME: return a->x == b->x && xt_same(a->cls, b->cls) && tas_same(a->args.v, a->args.n, b->args.v, b->args.n);
        case XT_EXPR: return tok_same(a->x, a->y, b->x, b->y);
        case XT_AUTO: return a->len == b->len;
        }
        switch (a->kind) {
        case PTR: case CPLX: continue;
        case VOID: if (a->cx == XT_PACK) continue; return 1;
        case ARRAY: if (a->len != b->len) return 0; continue;
        case VEC: if (a->len != b->len) return 0; continue;
        case STRUCT: return a->rec == b->rec;
        case FUNC:
            if (a->variadic != b->variadic || a->len != b->len || a->nothrow != b->nothrow) return 0;
            for (p = a->params, q = b->params; p && q; p = p->next, q = q->next) if (!xt_same(p->ty, q->ty)) return 0;
            if (p || q) return 0;
            continue;
        }
        return 1;
    }
}

static unsigned xt_hash(const Type *t);
static unsigned ta_hash(const TArg *a) {
    unsigned h = a->kind;
    int i;
    if (a->kind == TA_TYPE) h = h * 31 + xt_hash(a->ty);
    else if (a->kind == TA_VAL) h = h * 31 + (unsigned)a->v * 2654435761u;
    else if (a->kind == TA_TMPL) h = h * 31 + (unsigned)((uintptr_t)a->d >> 4);
    else if (a->kind == TA_PACK) for (i = 0; i < a->n; i++) h = h * 31 + ta_hash(&a->arg[i]);
    return h;
}
static unsigned xt_hash(const Type *t) {
    unsigned h = 0;
    for (; t; t = t->base) {
        h = h * 1000003u + (unsigned)(t->kind * 64 + t->cx * 4 + t->q);
        if (t->cx == XT_ENUM) return h + (unsigned)((uintptr_t)t->x >> 4);
        if (t->kind == STRUCT && !t->cx) return h + (unsigned)((uintptr_t)t->rec >> 4);
        if (t->kind == ARRAY) h += (unsigned)t->len * 77;
    }
    return h;
}

/* ---- names for messages ---- */

static void xt_name(Buf *b, const Type *t);
static void ta_names(Buf *b, const TArg *a, int n) {
    int i;
    for (i = 0; i < n; i++) {
        if (i) buf_f(b, ", ");
        switch (a[i].kind) {
        case TA_TYPE: xt_name(b, a[i].ty); break;
        case TA_VAL: if (a[i].d) buf_f(b, "&%s", a[i].d->id ? a[i].d->id->s : "?"); else if (a[i].ty && a[i].ty->kind == BOOL) buf_f(b, a[i].v ? "true" : "false"); else buf_f(b, "%lld", (long long)a[i].v); break;
        case TA_TMPL: buf_f(b, "%s", a[i].d->id ? a[i].d->id->s : "?"); break;
        case TA_PACK: ta_names(b, a[i].arg, a[i].n); break;
        case TA_DEP: { const Tok *t; for (t = a[i].from; t < a[i].to; t++) buf_f(b, "%.*s", t->len, t->s); }
        }
    }
}
static void d_name(Buf *b, const Decl *d) { /* with its scopes */
    if (d->in && d->in->d && d->in->d->id && d->in->up && (d->in->kind == SC_NS || d->in->kind == SC_CLASS)) { d_name(b, d->in->d); buf_f(b, "::"); }
    if (!d->id) buf_f(b, d->islambda ? "(lambda)" : "(unnamed)");
    else if (d->isctor) buf_f(b, "%s", d->in->d->id ? d->in->d->id->s : "constructor");
    else if (d->isdtor) buf_f(b, "~%s", d->in->d->id ? d->in->d->id->s : "");
    else buf_f(b, "%s", d->id->s);
    if (d->args.n && d->from) { buf_f(b, "<"); ta_names(b, d->args.v, d->args.n); buf_f(b, ">"); }
}
static void xt_put(Buf *b, const Type *t, const char *in) { /* in: what is around the name that is declared, such as "*" or " [3]" */
    static const char *const names[] = {"void", "bool", "char", "unsigned char", "short int", "short unsigned int", "int", "unsigned int", "long int", "long unsigned int", "half", "float", "double"};
    const Field *f;
    const char *mark = NULL;
    Buf k = {0};
    if (t->cx == XT_LREF) mark = "&"; else if (t->cx == XT_RREF) mark = "&&"; else if (t->kind == PTR && !t->cx) mark = "*";
    if (mark || t->cx == XT_MPTR || t->cx == XT_MFN) {
        if (!mark) { xt_put(&k, t->cls, ""); buf_f(&k, "::*"); } else buf_f(&k, "%s", mark);
        if (*k.p != '&') buf_f(&k, "%s%s%s", t->q & Q_CONST ? " const" : "", t->q & Q_VOLATILE ? " volatile" : "", *in == '*' || *in == '&' || *in == ' ' || !*in ? "" : " ");
        buf_f(&k, "%s", in);
        xt_put(b, t->base, k.p);
        free(k.p);
        return;
    }
    if (t->kind == ARRAY || t->kind == FUNC) {
        int fn = t->kind == FUNC;
        if (*in && *in != ' ') buf_f(&k, " (%s)", in); else buf_f(&k, "%s%s", *in || fn ? "" : " ", in);
        if (!fn) { if (t->len >= 0) buf_f(&k, "[%lld]", (long long)t->len); else buf_f(&k, "[]"); }
        else {
            buf_f(&k, "(");
            for (f = t->params; f; f = f->next) { xt_put(&k, f->ty, ""); if (f->next || t->variadic) buf_f(&k, ", "); }
            buf_f(&k, t->variadic ? "...)" : ")");
            if (t->q & Q_CONST) buf_f(&k, " const");
            if (t->len) buf_f(&k, t->len == 1 ? " &" : " &&");
            if (t->nothrow) buf_f(&k, " noexcept");
        }
        if (fn && !(*in && *in != ' ')) { xt_put(b, t->base, ""); buf_f(b, "%s", k.p); } else xt_put(b, t->base, k.p);
        free(k.p);
        return;
    }
    if (t->q & Q_CONST) buf_f(b, "const ");
    if (t->q & Q_VOLATILE) buf_f(b, "volatile ");
    switch (t->cx) {
    case XT_NULL: buf_f(b, "std::nullptr_t"); break;
    case XT_ENUM: d_name(b, t->x); break;
    case XT_SCHAR: buf_f(b, "signed char"); break;
    case XT_LLONG: buf_f(b, t->kind == ULONG ? "long long unsigned int" : "long long int"); break;
    case XT_WCHAR: buf_f(b, "wchar_t"); break;
    case XT_C8: buf_f(b, "char8_t"); break;
    case XT_C16: buf_f(b, "char16_t"); break;
    case XT_C32: buf_f(b, "char32_t"); break;
    case XT_TPARAM: { const Decl *d = t->x; buf_f(b, "%s", d->id ? d->id->s : "?"); break; }
    case XT_TID: { const Decl *d = t->x; buf_f(b, "%s<", d->id ? d->id->s : "?"); ta_names(b, t->args.v, t->args.n); buf_f(b, ">"); break; }
    case XT_NAME: buf_f(b, "typename "); xt_put(b, t->cls, ""); buf_f(b, "::%s", ((const Ident *)t->x)->s); break;
    case XT_EXPR: buf_f(b, "decltype(..)"); break;
    case XT_AUTO: buf_f(b, t->len ? "decltype(auto)" : "auto"); break;
    case XT_PACK: xt_put(b, t->base, in); buf_f(b, " ..."); return;
    default:
        switch (t->kind) {
        case VEC: xt_put(b, t->base, ""); buf_f(b, " __vector(%d)", (int)t->len); break;
        case STRUCT: if (t->rec->cx) d_name(b, ((Class *)t->rec->cx)->d); else buf_f(b, "struct"); break;
        case LDBL: buf_f(b, "long double"); break;
        case INT128: buf_f(b, "__int128"); break;
        case UINT128: buf_f(b, "__int128 unsigned"); break;
        case CPLX: buf_f(b, "__complex__ "); xt_put(b, t->base, ""); break;
        default: buf_f(b, "%s", names[t->kind]);
        }
    }
    if (*in) buf_f(b, "%s%s", *in == '*' || *in == '&' || *in == ' ' ? "" : " ", in);
}
static void xt_name(Buf *b, const Type *t) { xt_put(b, t, ""); }

/* __PRETTY_FUNCTION__: templates with the names of their parameters, which follow in "[with ..]" */
static void d_pattern(Buf *b, const Decl *d) { /* a name with its scopes, as it was declared */
    const TParam *p;
    if (d->in && d->in->d && d->in->d->id && d->in->up && (d->in->kind == SC_NS || d->in->kind == SC_CLASS)) { d_pattern(b, d->in->d); buf_f(b, "::"); }
    if (d->isctor) buf_f(b, "%s", d->in->d->id ? d->in->d->id->s : "");
    else if (d->isdtor) buf_f(b, "~%s", d->in->d->id ? d->in->d->id->s : "");
    else if (d->isconv) { buf_f(b, "operator "); xt_name(b, d->ty->base); }
    else buf_f(b, "%s", d->id ? d->id->s : d->islambda ? "<lambda>" : "{anonymous}");
    if (d->kind != D_FUNC && d->from && d->from->t && d->args.n) {
        buf_f(b, "<");
        for (p = d->from->t->par; p; p = p->next) buf_f(b, "%s%s%s", p->id ? p->id->s : "<anonymous>", p->pack ? " ..." : "", p->next ? ", " : "");
        buf_f(b, ">");
    }
}
static int d_with(Buf *b, const Decl *d, int n) { /* the values of the parameters, those of the outer templates last; n: how many came before */
    const TParam *p;
    int i = 0;
    if (d->from && d->from->t && d->args.n) for (p = d->from->t->par; p && i < d->args.n; p = p->next, i++) {
        const TArg *a = &d->args.v[i];
        buf_f(b, n++ ? "; " : " [with ");
        if (a->kind == TA_VAL && a->ty) { xt_name(b, a->ty); buf_f(b, " "); }
        buf_f(b, "%s = ", p->id ? p->id->s : "<anonymous>");
        if (a->kind == TA_PACK) buf_f(b, "{");
        ta_names(b, a, 1);
        if (a->kind == TA_PACK) buf_f(b, "}");
    }
    if (d->in && d->in->kind == SC_CLASS && d->in->d) n = d_with(b, d->in->d, n);
    return n;
}
static const char *d_pretty(Cxx *X, const Decl *f) {
    Buf b = {0};
    const Type *ty = f->from && f->from->ty && f->from->ty->kind == FUNC ? f->from->ty : f->ty;
    const Field *p;
    const char *s;
    if (f->isconstexpr) buf_f(&b, "constexpr ");
    if (f->isstatic && f->in && f->in->kind == SC_CLASS) buf_f(&b, "static ");
    if (f->isvirtual) buf_f(&b, "virtual ");
    if (!f->isctor && !f->isdtor && !f->isconv) { xt_name(&b, ty->base); buf_f(&b, " "); }
    d_pattern(&b, f);
    buf_f(&b, "(");
    for (p = ty->params; p; p = p->next) { xt_name(&b, p->ty); if (p->next || ty->variadic) buf_f(&b, ", "); }
    buf_f(&b, ty->variadic ? "...)" : ")");
    if (ty->q & Q_CONST) buf_f(&b, " const");
    if (ty->len) buf_f(&b, ty->len == 1 ? " &" : " &&");
    if (d_with(&b, f, 0)) buf_f(&b, "]");
    s = cc_strn(X->C, b.p, b.n);
    free(b.p);
    return s;
}
static const char *xt_str(Cxx *X, const Type *t) { Buf b = {0}; const char *s; xt_name(&b, t); s = cc_strn(X->C, b.p, b.n); free(b.p); return s; }
static const char *d_str(Cxx *X, const Decl *d) { Buf b = {0}; const char *s; d_name(&b, d); s = cc_strn(X->C, b.p ? b.p : "", b.n); free(b.p); return s; }

/* ---- types as the machine sees them ---- */

static int xt_byref(Cxx *X, Type *t) { /* passed by the address of a copy */
    if (!ISCLASS(t)) return 0;
    cx_complete(X, NULL, t);
    return !cx_class(t)->trivcopy;
}
static int xt_isempty(Cxx *X, Type *t) { if (!ISCLASS(t)) return 0; cx_complete(X, NULL, t); return cx_class(t)->empty; }

/* ---- skipping over tokens ---- */

static Tok *tok_angle(Cxx *X, Tok *t);
static Decl *look_one(DSet *s) { return s && s->n ? s->v[0] : NULL; }
static Decl *cx_elem(Cxx *X, Tok *t, Decl *d); /* the element of a pack that is being read */

static int tok_istmpl(Cxx *X, Tok *t) { /* t: a name before '<'. Is it that of a template? */
    Tok *p = t;
    DSet *s;
    int i;
    Scope *in = NULL;
    if (t > X->v && kw(t - 1) == KC_template) return 1;
    if (t > X->v && t[-1].k == T_SCOPE) {
        p = t - 2;
        if (p < X->v || p->k == '>' || p->k == ')') return p >= X->v && p->k == '>' ? 2 : 0;
        if (p->k != T_ID || kw(p)) in = X->global;
        else {
            while (p - 1 > X->v && p[-1].k == T_SCOPE && p[-2].k == T_ID && !kw(p - 2)) p -= 2; /* the first of A::B::C:: */
            if (p > X->v && p[-1].k == T_SCOPE) { if (p - 1 > X->v && (p[-2].k == '>' || p[-2].k == ')')) return 0; in = X->global; }
            for (; p < t; p += 2) {
                DSet *q = in ? look_in(X, in, p->id, 1) : look_up(X, p->id, 1);
                in = NULL;
                if (!q->n) return 0;
                if (q->v[0]->kind == D_NS) in = q->v[0]->sc;
                else if (q->v[0]->kind == D_TYPE && q->v[0]->ty && ISCLASS(q->v[0]->ty) && cx_class(q->v[0]->ty)) in = cx_class(q->v[0]->ty)->d->sc;
                if (!in) return 0;
            }
        }
    } else if (t > X->v && (t[-1].k == '.' || t[-1].k == T_ARROW)) return 0;
    s = in ? look_in(X, in, t->id, 0) : look_up(X, t->id, 0);
    for (i = 0; i < s->n; i++) if (s->v[i]->kind == D_TMPL || (s->v[i]->kind == D_TYPE && s->v[i]->cls && s->v[i]->cls->d->from && s->v[i]->cls->d->id == t->id) || (s->v[i]->kind == D_PACK && s->v[i]->sub == TA_TMPL)) return 1;
    return 0;
}

/* The end of an argument of a template or function: the "," or ")" or ">" after it. angle: '>' ends it. */
static Tok *tok_arg(Cxx *X, Tok *t, int angle) {
    for (;;) {
        if (t->k == T_EOF) cc_error(X->C, t, "unexpected end");
        if (t->k == '(' || t->k == '[' || t->k == '{') { t = cx_skip(X, t); continue; }
        if (t->k == ',' || t->k == ')' || t->k == ']' || t->k == '}' || t->k == ';') return t;
        if (t->k == '>' && angle) return t;
        if (t->k == T_ID && t[1].k == '<' && (!kw(t) ? tok_istmpl(X, t) : 0)) { t = tok_angle(X, t + 1); continue; }
        if ((kw(t) >= KC_static_cast && kw(t) <= KC_reinterpret_cast) && t[1].k == '<') { t = tok_angle(X, t + 1); continue; }
        t++;
    }
}
static Tok *tok_angle(Cxx *X, Tok *t) { /* t is '<'; what follows the matching '>' */
    Tok *at = t;
    t++;
    for (;;) {
        if (t->k == '>') return t + 1;
        t = tok_arg(X, t, 1);
        if (t->k == ',') t++;
        else if (t->k != '>') cc_error(X->C, at, "this '<' is not closed");
    }
}

static int tok_dep(Cxx *X, Tok *t, Tok *end) { /* do these tokens mention a template parameter that is not known? */
    if (!X->dep) return 0;
    for (; t < end; t++) if (t->k == T_ID && !kw(t) && !(t[-1].k == '.' || t[-1].k == T_ARROW || (t[-1].k == T_SCOPE && t[-2].k == T_ID))) {
        DSet *s = look_up(X, t->id, 0);
        int i;
        for (i = 0; i < s->n; i++) {
            Decl *d = s->v[i];
            if (d->istparam || (d->kind == D_TYPE && d->ty && xt_dep(d->ty)) || (d->ty && d->kind != D_TMPL && d->kind != D_FUNC && d->kind != D_NS && xt_dep(d->ty)) || (d->kind == D_CONST && !d->val && d->targ.kind != TA_VAL)) return 1;
            if (d->kind == D_PACK && d->sub != TA_NONE) { int j; for (j = 0; j < d->npack; j++) if (d->pack[j]->targ.pack || (d->pack[j]->ty && xt_dep(d->pack[j]->ty)) || (d->pack[j]->kind == D_CONST && !d->pack[j]->val && d->pack[j]->targ.kind != TA_VAL)) return 1; }
        }
    }
    return 0;
}

/* ---- packs ---- */

/* Calls f for each element of the packs in the tokens from C->t to the "..." before end; C->t is after it then. */
typedef void (*EachFn)(Cxx *X, void *p);
static int pk_find(Cxx *X, Tok *t, Tok *end, Decl **pk, int max) {
    int n = 0, i, j;
    for (; t < end; t++) {
        DSet *s;
        if (t->k != T_ID || (kw(t) && kw(t) != KC_this)) continue;
        if (kw(t)) continue;
        if (t > X->v && (t[-1].k == '.' || t[-1].k == T_ARROW || t[-1].k == T_SCOPE)) continue;
        if (kw(t) == K_sizeof) continue;
        if (t - 3 >= X->v && t[-1].k == '(' && t[-2].k == T_ELLIPSIS && kw(t - 3) == K_sizeof) continue; /* sizeof...(T) */
        s = look_up(X, t->id, 0);
        for (i = 0; i < s->n; i++) if (s->v[i]->kind == D_PACK && s->v[i]->discr < 0 && n < max) { for (j = 0; j < n && pk[j] != s->v[i]; j++) {} if (j == n) pk[n++] = s->v[i]; }
    }
    return n;
}
static int cx_each(Cxx *X, Tok *end, EachFn f, void *p) {
    XC;
    Decl *pk[16];
    Tok *from = C->t;
    int n = pk_find(X, from, end, pk, 16), i, k, len, each;
    if (!n) cc_error(C, from, "there is no pack to expand here");
    len = pk[0]->npack;
    each = X->each;
    for (k = 1; k < n; k++) if (pk[k]->npack != len) cc_error(C, from, "packs of different lengths");
    for (i = 0; i < len; i++) {
        for (X->elpack = 0, k = 0; k < n; k++) { pk[k]->discr = i; if (pk[k]->pack[i]->targ.pack) X->elpack = 1; }
        C->t = from;
        X->each = ++X->neach;
        f(X, p);
        if (C->t != end) { for (k = 0; k < n; k++) pk[k]->discr = -1; cc_error(C, C->t, "unexpected '%.*s'", C->t->len, C->t->s); }
    }
    for (k = 0; k < n; k++) pk[k]->discr = -1;
    X->each = each;
    C->t = end + 1;
    return len;
}
static Decl *cx_elem(Cxx *X, Tok *t, Decl *d) {
    if (d->kind != D_PACK) return d;
    if (d->discr < 0) { if (X->nopack) return d; cc_error(X->C, t, "the pack '%s' is not expanded", d->id ? d->id->s : ""); }
    return d->pack[d->discr];
}

/* ---- template arguments ---- */

static void ta_push(Cxx *X, TArgs *a, TArg v) {
    if (!a->n || (a->n >= 4 && !(a->n & (a->n - 1)))) { TArg *q = cc_alloc(X->C, (size_t)(a->n ? a->n * 2 : 4) * sizeof *q); if (a->n) memcpy(q, a->v, (size_t)a->n * sizeof *q); a->v = q; }
    a->v[a->n++] = v;
}

static TArg cx_targ1(Cxx *X, int want) { /* one; want: TA_.. if known */
    XC;
    TArg a;
    Tok *from = C->t, *end;
    memset(&a, 0, sizeof a);
    if (want != TA_VAL && cx_istypeid(X, 1)) {
        Type *ty = cx_typeid(X);
        if (ty->cx == XT_AUTO && ty->x) { a.kind = TA_TMPL; a.d = ty->x; if (a.d->defs) a.d = a.d->to; return a; } /* the name of a class template */
        a.kind = TA_TYPE; a.ty = ty;
        return a;
    }
    if (want != TA_VAL && ((TK(X) == T_ID && !KW(X)) || TK(X) == T_SCOPE)) { /* the name of a template? */
        Tok *t = C->t;
        Scope *in = NULL;
        DSet *s = NULL;
        if (t->k == T_SCOPE) { in = X->global; t++; }
        while (t->k == T_ID && t[1].k == T_SCOPE && !kw(t)) {
            s = in ? look_in(X, in, t->id, 1) : look_up(X, t->id, 1);
            if (!s->n || !(s->v[0]->kind == D_NS || (s->v[0]->kind == D_TYPE && s->v[0]->cls))) { s = NULL; break; }
            in = s->v[0]->kind == D_NS ? s->v[0]->sc : s->v[0]->cls->d->sc;
            t += 2;
            if (kw(t) == KC_template) t++;
        }
        if (t->k == T_ID && !kw(t) && (t[1].k == ',' || t[1].k == '>' || t[1].k == T_ELLIPSIS)) {
            s = in ? look_in(X, in, t->id, 0) : look_up(X, t->id, 0);
            if (s->n && (s->v[0]->kind == D_TMPL || s->v[0]->kind == D_PACK)) { Decl *d = s->v[0]->kind == D_PACK && X->dep && s->v[0]->discr < 0 ? s->v[0] : cx_elem(X, t, s->v[0]); if (d->kind == D_TMPL && d->sub != D_FUNC && d->sub != D_VAR) { a.kind = TA_TMPL; a.d = d->defs ? d->to : d; C->t = t + 1; return a; } }
        }
    }
    end = tok_arg(X, from, 1);
    if (end[-1].k == T_ELLIPSIS) end--;
    if (tok_dep(X, from, end)) {
        a.kind = TA_DEP; a.from = from; a.to = end; a.sc = X->sc;
        if (end > from + 2 && end[-1].k == T_ID && end[-2].k == T_SCOPE && !kw(end - 1)) { /* X<T>::value: the same whatever the parameters were called when it was written */
            Soft s;
            cx_soft(X, &s);
            if (!setjmp(s.j)) { Name n; C->t = from; cx_name(X, &n, 0); if (C->t == end && n.dep && !n.hasargs) { a.ty = n.dep; a.id = n.id; } cx_hard(X, &s); } else cx_failed(X, &s);
        }
        C->t = end;
        return a;
    }
    {
        int na = X->noangle, un = X->uneval;
        Node *n;
        X->noangle = 1; X->uneval = 0;
        n = cx_condexpr(X);
        X->noangle = na; X->uneval = un;
        a = cx_valarg(X, from, n, NULL);
    }
    return a;
}
typedef struct { TArgs *a; int want; } EachArg;
static void ta_each(Cxx *X, void *p) { EachArg *e = p; int pack = X->elpack; TArg v; X->elpack = 0; v = cx_targ1(X, e->want); if (pack) v.pack = 1; ta_push(X, e->a, v); }

static TArgs cx_targs(Cxx *X, const TParam *par) { /* after '<', up to and with '>' */
    XC;
    TArgs a = {0};
    if (accept(C, '>')) return a;
    for (;;) {
        Tok *end = tok_arg(X, C->t, 1);
        EachArg e;
        e.a = &a; e.want = par ? par->kind : 0;
        if (end[-1].k == T_ELLIPSIS) {
            Decl *pk[16];
            if (pk_find(X, C->t, end, pk, 16)) cx_each(X, end - 1, ta_each, &e);
            else { TArg v = cx_targ1(X, e.want); expect(C, T_ELLIPSIS); v.pack = 1; ta_push(X, &a, v); } /* in a template: not known yet */
        } else ta_each(X, &e);
        if (par && !par->pack) par = par->next;
        if (accept(C, ',')) continue;
        expect(C, '>');
        return a;
    }
}

/* ---- names ---- */

static Ident *cx_opname(Cxx *X, Name *n) { /* after "operator" */
    XC;
    char s[40] = "operator";
    Tok *t = C->t;
    int k = kw(t);
    if (k == KC_new || k == KC_delete) { next(C); strcat(s, k == KC_new ? " new" : " delete"); if (TK(X) == '[' && C->t[1].k == ']') { next(C); next(C); strcat(s, "[]"); } return cc_id(C, s); }
    if (t->k == T_STR) { next(C); if (t->id) { snprintf(s, sizeof s, "operator\"\"%s", t->id->s); return cc_id(C, s); } if (TK(X) != T_ID) cc_error(C, t, "expected a suffix"); snprintf(s, sizeof s, "operator\"\"%s", C->t->id->s); next(C); return cc_id(C, s); }
    if (t->k == '(' && t[1].k == ')') { next(C); next(C); return cc_id(C, "operator()"); }
    if (t->k == '[' && t[1].k == ']') { next(C); next(C); return cc_id(C, "operator[]"); }
    if (t->k == '>' && t->sp) { next(C); next(C); if (t[1].sp) { next(C); return cc_id(C, "operator>>="); } return cc_id(C, "operator>>"); }
    if (t->k != T_ID && t->k != T_NUM && t->k != T_SCOPE && t->len < 4) { sprintf(s + 8, "%.*s", t->len, t->s); next(C); return cc_id(C, s); }
    { /* a conversion */
        Specs sp;
        cx_specs(X, &sp, 0);
        n->conv = cx_ptrops(X, sp.ty, NULL);
        return X->i_conv;
    }
}

/* A type as a scope: "T::". Returns NULL if it depends on parameters. */
static Scope *cx_scopeof(Cxx *X, Tok *t, Type *ty) {
    if (xt_dep(ty)) return NULL;
    if (ISENUM(ty)) return ((Decl *)ty->x)->sc;
    if (!ISCLASS(ty)) cc_error(X->C, t, "'%s' is not a class or namespace", xt_str(X, ty));
    if (cx_class(ty)->d->sc && cx_class(ty)->busy) return cx_class(ty)->d->sc;
    cx_complete(X, t, ty);
    if (!cx_class(ty)->complete && !cx_class(ty)->busy) cc_error(X->C, t, "'%s' is not complete", xt_str(X, ty));
    return cx_class(ty)->d->sc;
}

static Type *d_type(Cxx *X, Tok *t, Decl *d, Name *n) { /* the type that a declaration names, or NULL */
    if (d->kind == D_TYPE) {
        if (n->hasargs && d->cls && d->cls->d->from) return cx_tid(X, t, d->cls->d->from, n->args); /* the name of the class in itself, with other arguments */
        return d->ty;
    }
    if (d->kind == D_TMPL && d->sub != D_FUNC && d->sub != D_VAR) {
        if (n->hasargs) return cx_tid(X, t, d, n->args);
        { Type *a = xt_new(X, XT_AUTO, VOID, NULL); a->x = d; return a; } /* the arguments are to be found out */
    }
    return NULL;
}


/* A name, possibly with scopes before it: A::B<int>::c. want 1: a type is expected, 2: a declarator. */
static void cx_name(Cxx *X, Name *n, int want) {
    XC;
    Scope *in = NULL;
    Type *dep = NULL;
    memset(n, 0, sizeof *n);
    n->tok = C->t;
    if (accept(C, T_SCOPE)) { in = X->global; n->global = 1; }
    if (KW(X) == KC_decltype) {
        Specs s;
        Type *ty;
        cx_specs(X, &s, 9);
        ty = s.ty;
        expect(C, T_SCOPE);
        in = cx_scopeof(X, n->tok, ty);
        if (!in) dep = ty;
    }
    for (;;) {
        int templ = cx_acceptkw(X, KC_template), scoped;
        Tok *t = C->t;
        Decl *d;
        n->hasargs = 0; n->args.n = 0; n->args.v = NULL; n->set = NULL;
        n->in = in; n->dep = dep;
        if (t->k == '~') {
            next(C);
            n->id = X->i_dtor;
            if (KW(X) == KC_decltype) { Specs s; cx_specs(X, &s, 0); n->conv = s.ty; }
            else {
                Tok *a = C->t;
                if (TK(X) != T_ID) cc_error(C, C->t, "expected the name of a class");
                if (kw(a) || in || dep || want != 2) { /* ~T, where T may be any type */
                    DSet *s = NULL;
                    next(C);
                    if (!kw(a)) s = look_up(X, a->id, 1);
                    if (s && s->n && s->v[0]->kind == D_TYPE) n->conv = s->v[0]->ty;
                } else next(C);
                if (TK(X) == '<') C->t = tok_angle(X, C->t);
            }
            break;
        }
        if (KW(X) == KC_operator) {
            next(C);
            n->id = cx_opname(X, n);
            n->isop = 1;
            if (n->conv) { DSet *s = in ? look_in(X, in, n->id, 0) : dep ? NULL : look_up(X, n->id, 0); n->set = s; break; }
            if (!dep) n->set = in ? look_in(X, in, n->id, 0) : look_up(X, n->id, 0);
            if (TK(X) == '<' && n->set && n->set->n && n->id != X->i_op[15]) { int i, k = 0; for (i = 0; i < n->set->n; i++) k |= n->set->v[i]->kind == D_TMPL; if (k) { next(C); n->args = cx_targs(X, NULL); n->hasargs = 1; } }
            break;
        }
        if (t->k != T_ID || kw(t)) cc_error(C, t, "expected a name before '%.*s'", t->k == T_EOF ? 3 : t->len, t->k == T_EOF ? "end" : t->s);
        next(C);
        n->id = t->id;
        if (dep) {
            if (TK(X) == '<' && (templ || want == 1)) { next(C); n->args = cx_targs(X, NULL); n->hasargs = 1; }
            if (TK(X) != T_SCOPE || C->t[1].k == '*') break;
            next(C);
            { Type *q = xt_new(X, XT_NAME, VOID, NULL); q->cls = dep; q->x = t->id; q->args = n->args; dep = q; }
            continue;
        }
        scoped = TK(X) == T_SCOPE;
        n->set = in ? look_in(X, in, t->id, scoped ? 1 : want == 1) : look_up(X, t->id, scoped ? 1 : want == 1);
        if (scoped && !n->set->n && in && in->kind == SC_CLASS) n->set = look_in(X, in, t->id, 0);
        d = look_one(n->set);
        if (d && d->kind == D_PACK && !(X->dep && d->discr < 0)) { d = cx_elem(X, t, d); n->set->v = cc_alloc(C, sizeof *n->set->v); n->set->v[0] = d; n->set->n = 1; }
        if (TK(X) == '<' && d) {
            int i, is = 0;
            const TParam *par = NULL;
            for (i = 0; i < n->set->n; i++) { Decl *q = n->set->v[i]; if (q->kind == D_TMPL) { is = 1; if (n->set->n == 1 || q->sub != D_FUNC) par = q->t->par; } else if (q->kind == D_TYPE && q->cls && q->cls->d->from && q->cls->d->id == t->id) { is = 1; par = q->cls->d->from->t->par; } }
            if (is) { next(C); n->args = cx_targs(X, par); n->hasargs = 1; }
        } else if (TK(X) == '<' && !d && !in && templ) { next(C); n->args = cx_targs(X, NULL); n->hasargs = 1; }
        n->end = C->t;
        if (TK(X) != T_SCOPE) break;
        if (C->t[1].k == '*') break; /* a pointer to a member: C::* */
        if (!d) cc_error(C, t, "'%s' is not declared", t->id->s);
        next(C);
        if (d->kind == D_NS) { in = d->sc; continue; }
        {
            Type *ty = d_type(X, t, d, n);
            if (!ty || (ty->cx == XT_AUTO)) cc_error(C, t, "'%s' is not a class or namespace", t->id->s);
            if (want == 2 && ty->cx == XT_TID) { /* the member of a template, which is defined here? */ }
            in = cx_scopeof(X, t, ty);
            if (!in) dep = ty;
        }
    }
    n->end = C->t;
}

static Type *cx_nametype(Cxx *X, Name *n) { /* NULL if it is not a type */
    if (n->dep) { Type *q = xt_new(X, XT_NAME, VOID, NULL); q->cls = n->dep; q->x = n->id; q->args = n->args; q->len = n->hasargs; return q; }
    if (!n->set || !n->set->n) return NULL;
    { Decl *d = n->set->v[0]; int i; for (i = 0; i < n->set->n && !d_istype(d); i++) if (n->set->v[i]->kind == D_TYPE || n->set->v[i]->kind == D_TMPL) d = n->set->v[i]; return d_type(X, n->tok, d, n); }
}

/* ---- specifiers ---- */

static void cx_attrs(Cxx *X, Attr *a, Decl *d) { /* [[..]], __attribute__ and alignas */
    XC;
    for (;;) {
        if (TK(X) == '[' && C->t[1].k == '[') {
            Tok *t = C->t, *e = cx_skip(X, t);
            for (C->t = t + 2; C->t < e - 2; ) { /* those of g++ are the same as in __attribute__ */
                int gnu = 0;
                t = C->t;
                if (t->k == T_ID && t[1].k == T_SCOPE) { gnu = strstr(t->id->s, "gnu") != NULL; t = C->t = t + 2; }
                if (t->k == T_ID && !strcmp(t->id->s, "noreturn") && d) d->noret = 1;
                if (t->k == T_ID && !strcmp(t->id->s, "no_unique_address")) a->nua = 1;
                if (gnu && t->k == T_ID) pd_attr1(C, a);
                else C->t = t[1].k == '(' ? cx_skip(X, t + 1) : t + 1;
            }
            C->t = e;
        } else if (KW(X) == K_attribute) pd_attr(C, a);
        else if (KW(X) == K_alignas) {
            int64_t al;
            Tok *t = C->t;
            next(C);
            expect(C, '(');
            if (cx_istypeid(X, 0)) { Type *of = cx_typeid(X); if (accept(C, T_ELLIPSIS)) {} if (xt_dep(of)) { expect(C, ')'); continue; } cx_complete(X, t, of); al = ty_align(C, t, xt_noref(of)); }
            else { Tok *e = tok_arg(X, C->t, 0); if (tok_dep(X, C->t, e)) { C->t = e; expect(C, ')'); continue; } al = cx_constval(X, t, cx_condexpr(X), C->t_size); }
            expect(C, ')');
            if (al < 0 || al & (al - 1)) cc_error(C, t, "an alignment is a power of 2");
            if (al > a->align) a->align = (int)al;
        } else return;
    }
}

static int kw_istype(int k) { return (k >= K_void && k <= K_double) || k == K_signed || k == K_unsigned || (k >= KC_wchar && k <= KC_char32) || k == K_int128 || k == K_complex; }

static int cx_istypename(Cxx *X, Tok *t) { /* does a type begin here? Reads nothing. */
    int k = kw(t);
    Tok *save = X->C->t;
    int r = 0;
    if (k) {
        if (kw_istype(k) || k == K_const || k == K_volatile || k == K_struct || k == K_union || k == K_enum || k == KC_class || k == KC_typename || k == K_typeof || k == K_auto || k == KC_underlying || k == K_auto_type) return 1;
        if (k == KC_decltype) { Tok *e = cx_skip(X, t + 1); return e->k != T_SCOPE || 1; }
        return 0;
    }
    if (t->k != T_ID && t->k != T_SCOPE) return 0;
    if (t->k == T_SCOPE && kw(t + 1)) return 0;
    if (t->k == T_ID && t[1].k != T_SCOPE && t[1].k != '<') { Decl *d = look_one(look_up(X, t->id, 0)); if (d && d->kind == D_PACK) { if (X->dep || X->nopack || d->discr < 0) return d->sub == TA_TYPE; d = d->pack[d->discr]; } return d && (d->kind == D_TYPE || (d->kind == D_TMPL && d->sub != D_FUNC && d->sub != D_VAR)); }
    {
        Soft s;
        cx_soft(X, &s);
        if (!setjmp(s.j)) {
            Name n;
            Type *ty = NULL;
            X->C->t = t;
            cx_name(X, &n, 0);
            if (n.dep) r = 0; /* a value, unless "typename" is before it */
            else { ty = cx_nametype(X, &n); r = ty != NULL && !(TK(X) == T_SCOPE && 0); }
            cx_hard(X, &s);
        } else cx_failed(X, &s);
    }
    X->C->t = save;
    return r;
}

/* member: 1 in a class, 2 at the beginning of any declaration that may have a constructor's name */
static void cx_specs(Cxx *X, Specs *s, int member) {
    XC;
    int q = 0, sign = 0, base = 0, nlong = 0, cplx = 0, k;
    Type *ty = NULL;
    Tok *at = C->t;
    memset(s, 0, sizeof *s);
    for (;; s->any = 1) {
        Tok *t = C->t;
        k = kw(t);
        if (k == K_attribute || k == K_alignas || (t->k == '[' && t[1].k == '[')) { cx_attrs(X, &s->a, NULL); continue; }
        switch (k) {
        case K_const: q |= Q_CONST; next(C); continue;
        case K_volatile: q |= Q_VOLATILE; next(C); continue;
        case K_restrict: next(C); continue;
        case K_typedef: s->st |= ST_TYPEDEF; next(C); continue;
        case K_extern: if (t[1].k == T_STR) break; s->st |= ST_EXTERN; next(C); continue;
        case K_static: s->st |= ST_STATIC; next(C); continue;
        case K_inline: s->st |= ST_INLINE; next(C); continue;
        case K_register: next(C); continue;
        case K_thread_local: s->st |= ST_TLS; next(C); continue;
        case KC_friend: s->isfriend = 1; if (X->cls && X->cls->cls) X->cls->cls->hasfriend = 1; next(C); continue;
        case KC_virtual: s->isvirtual = 1; next(C); continue;
        case KC_explicit: s->isexplicit = 1; next(C); if (TK(X) == '(' && 0) C->t = cx_skip(X, C->t); continue;
        case KC_constexpr: s->isconstexpr = 1; next(C); continue;
        case KC_mutable: s->ismutable = 1; next(C); continue;
        case K_complex: cplx = 1; next(C); continue;
        case K_signed: case K_unsigned: if (ty) break; sign = k; next(C); continue;
        case K_long: if (ty) break; nlong++; next(C); continue;
        case K_short: case K_int: case K_char: case K_void: case K_bool: case K_float: case K_double: case K_int128: case KC_wchar: case KC_char8: case KC_char16: case KC_char32:
            if (ty) break;
            if (!(k == K_int && base)) base = k;
            next(C);
            continue;
        }
        if (ty || sign || base || nlong) break;
        if (k == K_auto || k == K_auto_type) { next(C); ty = X->t_auto; continue; }
        if (k == KC_decltype || k == K_typeof) {
            Tok *e = cx_skip(X, t + 1);
            if (k == KC_decltype && e->k == T_SCOPE && !(member == 9)) { /* decltype(x)::type */
                Name n;
                Soft sf;
                (void)sf;
                if (t[2].k != T_ID || kw(t + 2) != K_auto) {
                    Tok *save = C->t;
                    Specs in;
                    Scope *sc;
                    cx_specs(X, &in, 9);
                    if (e[1].k == '*') { ty = in.ty; continue; }
                    next(C);
                    sc = cx_scopeof(X, save, in.ty);
                    if (TK(X) != T_ID) cc_error(C, C->t, "expected a name");
                    if (!sc) { ty = xt_new(X, XT_NAME, VOID, NULL); ty->cls = in.ty; ty->x = C->t->id; next(C); continue; }
                    n.tok = C->t; n.id = C->t->id; n.dep = NULL; n.hasargs = 0; n.args.n = 0; n.in = sc;
                    n.set = look_in(X, sc, C->t->id, 1);
                    next(C);
                    if (TK(X) == '<' && n.set->n && n.set->v[0]->kind == D_TMPL) { next(C); n.args = cx_targs(X, n.set->v[0]->t->par); n.hasargs = 1; }
                    ty = cx_nametype(X, &n);
                    if (!ty) cc_error(C, n.tok, "'%s' is not a type", n.id->s);
                    continue;
                }
            }
            if (kw(t + 2) == K_auto && t[3].k == ')') { ty = X->t_dauto; C->t = e; continue; }
            if (k == K_typeof) { C->t = t + 2; if (cx_istypeid(X, 0)) { ty = cx_typeid(X); expect(C, ')'); continue; } C->t = t; }
            if (tok_dep(X, t + 2, e - 1)) { ty = xt_new(X, XT_EXPR, VOID, NULL); ty->x = t + 2; ty->y = e - 1; C->t = e; continue; }
            {
                Node *n;
                int paren = t[2].k == '(' && cx_skip(X, t + 2) == e - 1, na = X->noangle;
                C->t = t + 2;
                X->uneval++;
                X->noangle = 0;
                n = cx_expr(X);
                X->noangle = na;
                X->uneval--;
                expect(C, ')');
                if (k == K_typeof) ty = xt_noref(n->ty);
                else if (n->op == X_SET && t[2].k == '&' && ((DSet *)n->x)->n == 1 && ((DSet *)n->x)->v[0]->kind == D_FUNC) { Decl *f = ((DSet *)n->x)->v[0]; ty = f->in && f->in->kind == SC_CLASS && !f->isstatic ? xt_mptr(X, f->in->d->ty, f->ty) : ty_ptr(C, f->ty); }
                else if (!paren && n->dty) ty = n->dty; /* a name: as it was declared */
                else ty = cx_exprtype(X, n);
                if (X->uneval == 0 && !xt_dep(ty) && ISCLASS(ty) && 0) cx_complete(X, t, ty);
            }
            continue;
        }
        if (k == KC_underlying) {
            Type *e;
            next(C);
            expect(C, '(');
            e = cx_typeid(X);
            expect(C, ')');
            if (xt_dep(e)) { ty = xt_new(X, XT_EXPR, VOID, NULL); ty->x = t; ty->y = C->t; continue; }
            if (!ISENUM(e)) cc_error(C, t, "'%s' is not an enumeration", xt_str(X, e));
            ty = xt_enum(e)->to ? xt_enum(e)->to->ty : C->base[e->kind];
            continue;
        }
        if (k == KC_class || k == K_struct || k == K_union) { ty = cx_classspec(X, s, k); continue; }
        if (k == K_enum) { ty = cx_enumspec(X, s); continue; }
        if (k == KC_typename) {
            Name n;
            next(C);
            cx_name(X, &n, 1);
            ty = cx_nametype(X, &n);
            if (!ty) cc_error(C, n.tok, "'%s' is not a type", n.id->s);
            continue;
        }
        if ((t->k == T_ID && !k) || (t->k == T_SCOPE && t[1].k == T_ID && !kw(t + 1))) {
            Name n;
            Tok *save = t;
            if (t->k == T_ID && !strcmp(t->id->s, "__builtin_va_list") ) { ty = cc_id(C, "__builtin_va_list")->sym ? cc_id(C, "__builtin_va_list")->sym->ty : NULL; if (ty) { next(C); continue; } }
            if (t->k == T_ID && t[1].k == '(' && member && X->cls && (X->sc->kind == SC_CLASS || X->sc->kind == SC_TMPL) && X->cls->id == t->id && s->ty == NULL) break; /* a constructor */
            if (t->k == T_ID && t[1].k != T_SCOPE && t[1].k != '<') { /* the usual case */
                Decl *d = look_one(look_up(X, t->id, 1));
                if (!d) break;
                memset(&n, 0, sizeof n);
                n.tok = t; n.id = t->id;
                if (d->kind == D_PACK) { if (X->dep && d->discr < 0) cc_error(C, t, "this pack is not expanded"); d = cx_elem(X, t, d); }
                if (d->kind == D_TMPL && t[1].k == '(' && X->sc->kind != SC_BLOCK && member) { s->def = d; break; } /* a deduction guide */
                ty = d_type(X, t, d, &n);
                if (!ty) break;
                next(C);
                continue;
            }
            cx_name(X, &n, 1);
            if (!n.dep && n.in && n.in->kind == SC_CLASS && n.id == n.in->d->id && TK(X) == '(' && member) { C->t = save; break; } /* X::X( */
            if (n.dep && n.dep->cx == XT_TID && ((Decl *)n.dep->x)->id == n.id && member) { C->t = save; break; }
            if (n.dep && member != 9) { /* X<T>::f, a declarator, or X<T>::type without "typename" */
                if (member && (TK(X) == '(' || TK(X) == '=' || TK(X) == ';' || TK(X) == '{' || TK(X) == '[')) { C->t = save; break; }
            }
            ty = TK(X) == T_SCOPE ? cx_nametype(X, &n) : cx_nametype(X, &n);
            if (TK(X) == T_SCOPE && !ty) { C->t = save; break; }
            if (!ty) { C->t = save; break; }
            if (TK(X) == T_SCOPE && C->t[1].k == '*') { /* a pointer to a member begins: X::*, which is part of the declarator */ C->t = save; ty = NULL; break; }
            continue;
        }
        break;
    }
    if (!ty && (sign || base || nlong || cplx)) {
        if (base == K_void) ty = C->base[VOID];
        else if (base == K_bool) ty = C->base[BOOL];
        else if (base == K_float) ty = C->base[FLOAT];
        else if (base == K_double) ty = C->base[nlong ? LDBL : DOUBLE];
        else if (base == KC_wchar) ty = X->t_wchar;
        else if (base == KC_char8) ty = X->t_c8;
        else if (base == KC_char16) ty = X->t_c16;
        else if (base == KC_char32) ty = X->t_c32;
        else if (base == K_int128) ty = C->base[sign == K_unsigned ? UINT128 : INT128];
        else if (base == K_char) ty = sign == K_signed ? X->t_schar : C->base[sign == K_unsigned ? UCHAR : CHAR];
        else if (base == K_short) ty = C->base[sign == K_unsigned ? USHORT : SHORT];
        else if (nlong > 1) ty = sign == K_unsigned ? X->t_ullong : X->t_llong;
        else if (nlong) ty = C->base[sign == K_unsigned ? ULONG : LONG];
        else if (cplx && !sign && !base) ty = C->base[DOUBLE];
        else ty = C->base[sign == K_unsigned ? UINT : INT];
        if (cplx) ty = ty_new(C, CPLX, ty);
    }
    if (s->a.mode) { if (ty) ty = C->base[s->a.mode->kind - (ty_isint(s->a.mode) && !ty_isuns(ty->kind))]; s->a.mode = NULL; }
    if (s->a.vecsize < 0 && ty) { ty = xt_new(X, XT_EXPR, VOID, NULL); ty->x = at; ty->y = C->t; s->a.vecsize = 0; }
    if (s->a.vecsize && ty) { ty = pd_applied(C, at, ty, &s->a); s->a.vecsize = 0; }
    s->ty = ty ? xt_qual(X, ty, q) : NULL;
    if (!ty && q) cc_error(C, C->t, "expected a type");
}

/* ---- declarators ---- */

static Type *cx_ptrops(Cxx *X, Type *ty, Dcl *d) { /* any number of * & && C::* */
    XC;
    for (;;) {
        Tok *t = C->t;
        Type *n;
        int q = 0;
        if (t->k == '&' || t->k == T_LAND) { next(C); ty = xt_ref(X, ty, t->k == T_LAND); while (KW(X) == K_restrict) next(C); { Attr a = {0}; cx_attrs(X, &a, NULL); } continue; }
        if (t->k == '*') { next(C); if (ISREF(ty)) cc_error(C, t, "a pointer to a reference"); n = ty_ptr(C, ty); }
        else if ((t->k == T_ID && !kw(t) && (t[1].k == T_SCOPE || t[1].k == '<')) || t->k == T_SCOPE) { /* C::* ? */
            Tok *p = t;
            Name m;
            Type *cls;
            int found = 0;
            if (p->k == T_SCOPE) p++;
            for (; p->k == T_ID; ) { p++; if (p->k == '<') { if (!tok_istmpl(X, p - 1)) break; p = tok_angle(X, p); } if (p->k != T_SCOPE) break; p++; if (p->k == '*') { found = 1; break; } if (kw(p) == KC_template) p++; }
            if (!found) return ty;
            cx_name(X, &m, 1);
            cls = cx_nametype(X, &m);
            if (!cls) cc_error(C, t, "expected a class");
            expect(C, T_SCOPE);
            expect(C, '*');
            n = xt_mptr(X, cls, ty);
        } else return ty;
        for (;; next(C)) { int k = KW(X); if (k == K_const) q |= Q_CONST; else if (k == K_volatile) q |= Q_VOLATILE; else if (k != K_restrict) { if (k == K_attribute) { Attr a = {0}; pd_attr(C, &a); C->t--; continue; } break; } }
        ty = q ? ty_qual(C, n, q, 0) : n;
        (void)d;
    }
}

static int cx_isparams(Cxx *X, int after) { /* C->t is '(': do parameters follow, or a value? */
    XC;
    Tok *t = C->t;
    volatile int r = 0;
    Soft s;
    if (t[1].k == ')') return 1;
    if (t[1].k == T_ELLIPSIS) return 1;
    if (!cx_istypename(X, t + 1) && !(t[1].k == '[' && t[2].k == '[') && !(kw(t + 1) == K_attribute) && !(kw(t + 1) == K_register)) return 0;
    if (!after) return 1;
    cx_soft(X, &s);
    if (!setjmp(s.j)) {
        int var = 0, k;
        next(C);
        X->sc = sc_new(X, SC_PARAM, s.sc, NULL);
        cx_params(X, &var);
        X->sc = s.sc;
        k = TK(X);
        r = k == ';' || k == ',' || k == '{' || k == '=' || k == T_ARROW || k == ':' || k == T_EOF || k == ')' || k == '[' || k == '&' || k == T_LAND || (k == T_ID && (KW(X) || C->t->id == X->i_override || C->t->id == X->i_final));
        cx_hard(X, &s);
    } else { cx_failed(X, &s); r = 0; }
    C->t = t;
    return r;
}

static int cx_isparamsin(Cxx *X, Scope *in, int outer) { /* the same after C::f */
    Scope *sc = X->sc, *tm;
    int r;
    if (in && sc->kind == SC_TMPL) { tm = sc_new(X, SC_TMPL, in, sc->d); { Scope *up = tm->up; *tm = *sc; tm->up = up; } X->sc = tm; }
    else if (in) X->sc = in;
    r = cx_isparams(X, outer);
    X->sc = sc;
    return r;
}
static Scope *cx_scopeafter(Cxx *X, Scope *in) { /* where the names in the size of C::a[n] are looked up */
    Scope *sc = X->sc, *k;
    if (!in || in->kind != SC_CLASS) return sc;
    if (sc->kind != SC_TMPL) return in;
    k = sc_new(X, SC_TMPL, in, sc->d);
    *k = *sc; k->up = in;
    return k;
}

static Type *cx_noexcept(Cxx *X, Type *f) { /* noexcept, noexcept(..), throw() after a function's parameters */
    XC;
    Tok *t = C->t;
    if (KW(X) == KC_throw && t[1].k == '(') { int none = t[2].k == ')'; C->t = cx_skip(X, t + 1); if (none) { f->nothrow = 1; } return f; }
    if (KW(X) != KC_noexcept) return f;
    next(C);
    if (TK(X) != '(') { f->nothrow = 1; return f; }
    f->x = C->t + 1; /* looked at when it is needed: it may use members that are declared later */
    f->nothrow = 2;
    C->t = cx_skip(X, C->t);
    return f;
}

static Type *cx_suffix(Cxx *X, Type *ty, Dcl *d, int outer) { /* [n] and (parameters) */
    XC;
    Tok *t = C->t;
    if (t->k == '[' && t[1].k != '[') {
        int64_t len = -1;
        Type *a = ty_new(C, ARRAY, NULL);
        TArg *dep = NULL;
        next(C);
        if (TK(X) != ']') {
            Tok *e = tok_arg(X, C->t, 0);
            Scope *was = X->sc;
            X->sc = cx_scopeafter(X, d ? d->n.in : NULL);
            if (tok_dep(X, C->t, e)) { dep = NEW(C, TArg); dep->kind = TA_DEP; dep->from = C->t; dep->to = e; dep->sc = X->sc; C->t = e; }
            else {
                Node *n;
                int na = X->noangle;
                X->noangle = 0;
                n = cx_condexpr(X);
                X->noangle = na;
                if (X->fn && X->sc->kind != SC_CLASS && !cx_isconst(X, n)) { n = cx_convert(X, t, n, C->t_size, "size"); len = -2; a->vsize = n; } /* an array of variable size */
                else len = cx_constval(X, t, n, C->t_size);
                if (len < 0 && !a->vsize) cc_error(C, t, "the size of an array cannot be negative");
            }
            X->sc = was;
        }
        expect(C, ']');
        a->base = cx_suffix(X, ty, d, 0);
        a->len = len;
        if (dep) { a->cx = XT_DEP; a->x = dep; }
        if (a->vsize) { Node *n = a->vsize; a->len = -1; cx_complete(X, t, a->base); a->vsize = nd_bin(C, t, O_MUL, n, a->base->vsize ? a->base->vsize : nd_int(C, t, C->t_size, ty_size(C, t, a->base))); }
        a->q = a->base->q;
        if (ISREF(a->base) || a->base->kind == FUNC || a->base->kind == VOID) if (!xt_dep(a->base)) cc_error(C, t, "an array of '%s'", xt_str(X, a->base));
        return a;
    }
    if (t->k == '(' && (!d || !d->isinit) && (!d || !d->named || cx_isparamsin(X, d->n.in, outer))) {
        Type *f = ty_new(C, FUNC, NULL);
        Param *p, *q;
        Field **end = &f->params;
        int var = 0;
        Scope *sc = X->sc;
        Scope *psc;
        next(C);
        X->sc = psc = sc_new(X, SC_PARAM, d && d->n.in && d->n.in->kind == SC_CLASS ? d->n.in : X->sc, NULL); /* names of parameters can be used after them */
        if (X->sc->up != sc && sc->kind == SC_TMPL) { /* the parameters of the template come first */ Scope *k = sc_new(X, SC_TMPL, X->sc->up, sc->d); *k = *sc; k->up = X->sc->up; X->sc->up = k; }
        p = cx_params(X, &var);
        f->variadic = var;
        for (q = p; q; q = q->next) { Field *n = NEW(C, Field); n->ty = q->ty; *end = n; end = &n->next; }
        for (;;) {
            int k = KW(X);
            if (k == K_const) { f->q |= Q_CONST; next(C); }
            else if (k == K_volatile) { f->q |= Q_VOLATILE; next(C); }
            else break;
        }
        if (TK(X) == '&' || TK(X) == T_LAND) { f->len = TK(X) == '&' ? 1 : 2; next(C); }
        cx_noexcept(X, f);
        { Attr a = {0}; cx_attrs(X, d && outer ? &d->at : &a, NULL); }
        if (TK(X) == T_ARROW && ty && ty->cx == XT_AUTO && !ty->len) { /* -> type */
            Type *r;
            Decl *cls = X->cls;
            next(C);
            if (d && d->n.in && d->n.in->kind == SC_CLASS) X->cls = d->n.in->d;
            { Sym *th = X->thisp; X->thisp = NULL; if (X->cls && X->cls->ty) { X->thisp = NEW(C, Sym); X->thisp->ty = ty_ptr(C, xt_qual(X, X->cls->ty, f->q)); X->thisp->name = X->i_this; X->thisp->busy = 1; } r = cx_typeid(X); X->thisp = th; }
            X->cls = cls;
            f->base = r;
        } else f->base = cx_suffix(X, ty, NULL, 0);
        X->sc = sc;
        if (outer && d && !d->isfn) { d->isfn = 1; d->par = p; d->psc = psc; }
        if (f->base->kind == ARRAY || f->base->kind == FUNC) cc_error(C, t, "a function cannot return '%s'", xt_str(X, f->base));
        return f;
    }
    return ty;
}

/* named: 1 a name is expected or allowed, 0 it must have none */
static void cx_declarator(Cxx *X, Type *base, Dcl *d, int named) {
    XC;
    Tok *t;
    Attr at = {0};
    base = cx_ptrops(X, base, d);
    cx_attrs(X, &at, NULL);
    if (named && TK(X) == T_ELLIPSIS) { next(C); d->pack = 1; }
    t = C->t;
    if (t->k == '(' && !d->isinit) {
        int in = t[1].k == '*' || t[1].k == '&' || t[1].k == T_LAND || kw(t + 1) == K_attribute || (t[1].k == T_ELLIPSIS && t[2].k != ')');
        if (!in && t[1].k == T_ID && !kw(t + 1) && (t[2].k == T_SCOPE || t[2].k == '<')) { Tok *p = t + 1; for (; p->k == T_ID; ) { p++; if (p->k == '<') { if (!tok_istmpl(X, p - 1)) break; p = tok_angle(X, p); } if (p->k != T_SCOPE) break; p++; if (p->k == '*') { in = 1; break; } } }
        if (!in && named && kw(t + 1) == KC_operator) in = 1;
        if (!in && named && ((t[1].k == T_ID && !kw(t + 1)) || t[1].k == '(') && !cx_istypename(X, t + 1)) in = 1;
        if (!in && named == 2 && t[1].k == T_ID && !kw(t + 1) && t[2].k == ')') in = 1; /* T (x); */
        if (in) {
            Type *hole = ty_new(C, VOID, NULL), *real;
            Dcl *q = d;
            next(C);
            cx_declarator(X, hole, q, named);
            expect(C, ')');
            real = cx_suffix(X, base, q->isfn ? NULL : q, q->ty == hole);
            if (q->ty == hole) { q->ty = real; return; }
            *hole = *real;
            if (real->kind == FUNC) { Type *k; for (k = q->ty; k != hole; k = k->base) if (k->base == hole && k->cx == XT_MPTR) { k->cx = XT_MFN; k->kind = STRUCT; k->rec = &X->mfnrec; } } /* a pointer to a member function after all */
            return;
        }
    }
    if (named && ((t->k == T_ID && (!kw(t) || kw(t) == KC_operator)) || t->k == T_SCOPE || t->k == '~')) {
        d->tok = t;
        d->named = 1;
        if (t->k == T_ID && !kw(t) && t[1].k != T_SCOPE && t[1].k != '<') { memset(&d->n, 0, sizeof d->n); d->n.tok = t; d->n.id = t->id; next(C); }
        else cx_name(X, &d->n, 2);
        cx_attrs(X, &d->at, NULL);
    }
    d->ty = cx_suffix(X, base, d, 1);
}

static Type *cx_adjust(Cxx *X, Type *ty) { /* what the type of a parameter becomes in that of the function */
    if (ty->kind == ARRAY) return ty_ptr(X->C, ty->base);
    if (ty->kind == FUNC) return ty_ptr(X->C, ty);
    return xt_plain(X, ty);
}

typedef struct { Param ***end; int i; } EachParam;
static void par_one(Cxx *X, void *v) {
    XC;
    EachParam *e = v;
    Param *p = NEW(C, Param);
    Specs s;
    Dcl d;
    Decl *q;
    memset(&d, 0, sizeof d);
    cx_specs(X, &s, 0);
    if (!s.ty) cc_error(C, C->t, "expected a type");
    if (s.ty->cx == XT_AUTO && s.ty->x) cc_error(C, C->t, "the arguments of the template are missing");
    cx_declarator(X, s.ty, &d, 1);
    { Attr a = {0}; cx_attrs(X, &a, NULL); }
    p->tok = d.tok ? d.tok : C->t;
    p->id = d.named ? d.n.id : NULL;
    p->ty = d.ty;
    if (d.pack && !(e && e->i >= 0)) { /* a pack in a template */ Type *k = xt_new(X, XT_PACK, VOID, cx_adjust(X, d.ty)); p->ty = k; p->pack = 1; }
    else p->ty = p->ty->kind == ARRAY || p->ty->kind == FUNC ? cx_adjust(X, p->ty) : p->ty;
    q = d_new(X, D_VAR, p->id, p->tok, p->ty);
    q->isparam = 1;
    p->d = q;
    if (!(e && e->i >= 0) && p->id) sc_add(X, X->sc, q);
    if (TK(X) == '=') {
        next(C);
        p->def = C->t;
        p->defsc = X->sc;
        C->t = tok_arg(X, C->t, X->noangle);
    }
    **e->end = p;
    *e->end = &p->next;
    if (e->i >= 0) e->i++;
}

static Param *cx_params(Cxx *X, int *variadic) { /* after '(', up to and with ')' */
    XC;
    Param *head = NULL, **end = &head;
    int na = X->noangle;
    X->noangle = 0;
    *variadic = 0;
    if (KW(X) == K_void && C->t[1].k == ')') { next(C); next(C); X->noangle = na; return NULL; }
    while (TK(X) != ')') {
        EachParam e;
        Tok *stop, *p, *pack = NULL;
        Decl *pk[16];
        e.end = &end; e.i = -1;
        if (accept(C, T_ELLIPSIS)) { *variadic = 1; break; }
        stop = tok_arg(X, C->t, 0);
        for (p = C->t; p < stop; p++) { if (p->k == '=' ) break; if (p->k == T_ELLIPSIS) { pack = p; if (p[1].k == T_ELLIPSIS) stop = p + 1; break; } if (p->k == '(' && p[1].k != '*' && p[1].k != '&' && p[1].k != T_LAND && p[1].k != T_ELLIPSIS) p = cx_skip(X, p) - 1; else if (p->k == '<') p = tok_angle(X, p) - 1; }
        if (pack && pack + 1 < stop && pack[1].k == ')' && pack[-1].k == ',') pack = NULL;
        if (pack && pk_find(X, C->t, pack, pk, 16)) { /* a known number of parameters */
            Param *first, *q;
            Ident *id = NULL;
            Decl *d;
            int n, i;
            Param **was = end;
            Tok *from = C->t;
            for (p = pack + 1; p < stop; p++) if (p->k == T_ID && !kw(p)) { id = p->id; break; }
            { /* read them one by one, each up to its end */
                int m = pk_find(X, from, stop, pk, 16), k, len = pk[0]->npack;
                for (k = 1; k < m; k++) if (pk[k]->npack != len) cc_error(C, from, "packs of different lengths");
                e.i = 0;
                for (i = 0; i < len; i++) { for (k = 0; k < m; k++) pk[k]->discr = i; C->t = from; par_one(X, &e); }
                for (k = 0; k < m; k++) pk[k]->discr = -1;
                C->t = stop;
                n = len;
            }
            first = *was;
            if (id) {
                d = d_new(X, D_PACK, id, from, NULL);
                d->sub = TA_VAL; d->discr = -1; d->npack = n;
                d->pack = cc_alloc(C, (size_t)(n + 1) * sizeof *d->pack);
                for (i = 0, q = first; q; q = q->next, i++) { d->pack[i] = q->d; if (q->d && !q->d->in) q->d->in = X->sc; } /* lambdas ask where a variable is from */
                sc_add(X, X->sc, d);
            }
        } else {
            for (p = C->t; pack && p < pack && !(p->k == T_ID && !kw(p)); p++) {}
            if (pack && p == pack && pack[1].k == ')') { pack->k = ','; par_one(X, &e); pack->k = T_ELLIPSIS; } /* f(int...) is f(int, ...) */
            else par_one(X, &e);
        }
        if (accept(C, T_ELLIPSIS)) { *variadic = 1; break; }
        if (!accept(C, ',')) break;
    }
    expect(C, ')');
    X->noangle = na;
    { Param *p; for (p = head; p; p = p->next) if (p->ty->kind == VOID && !p->ty->cx) cc_error(C, p->tok, "a parameter cannot be void"); }
    return head;
}

/* the type of a function: its parameters without const */
static Type *cx_fntype(Cxx *X, Type *f) {
    Field *a;
    for (a = f->params; a; a = a->next) if (a->ty->q && a->ty->kind != FUNC) a->ty = xt_plain(X, a->ty);
    return f;
}

static Type *cx_typeid(Cxx *X) {
    Specs s;
    Dcl d;
    memset(&d, 0, sizeof d);
    cx_specs(X, &s, 0);
    if (!s.ty) cc_error(X->C, X->C->t, "expected a type before '%.*s'", X->C->t->len, X->C->t->s);
    cx_declarator(X, s.ty, &d, 0);
    if (d.ty->kind == FUNC) cx_fntype(X, d.ty);
    return d.ty;
}

static Type *cx_attrtype(Cxx *X, Tok *id, Type *ty, Attr *a) { /* the type with attributes that make another one of it */
    if (a->vecsize < 0) { ty = xt_new(X, XT_EXPR, VOID, NULL); ty->x = id; ty->y = X->C->t; }
    else if (a->vecsize || a->mode || a->align) ty = pd_applied(X->C, id, ty, a);
    return ty;
}

static Type *cx_aliased(Cxx *X, Tok *id, Attr *a) { /* using id [[a]] = type */
    Type *ty = cx_typeid(X);
    cx_attrs(X, a, NULL);
    return cx_attrtype(X, id, ty, a);
}

static int cx_istypeid(Cxx *X, int follow) { /* does a type stand here? follow: "," or ">" or "..." must come next */
    XC;
    Tok *t = C->t;
    volatile int r = 0;
    Soft s;
    if (!cx_istypename(X, t) && !(X->dep && t->k == T_ID && !kw(t))) return 0;
    if (!cx_istypename(X, t)) return 0;
    if (!follow && t[1].k == ')') return 1;
    if (follow && (t[1].k == ',' || t[1].k == '>')) return 1;
    cx_soft(X, &s);
    if (!setjmp(s.j)) {
        int np = X->nopack;
        X->nopack = 1;
        cx_typeid(X);
        X->nopack = np;
        r = !follow ? TK(X) == ')' || TK(X) == T_ELLIPSIS : TK(X) == ',' || TK(X) == '>' || TK(X) == T_ELLIPSIS;
        cx_hard(X, &s);
    } else { cx_failed(X, &s); X->nopack = 0; r = 0; }
    C->t = t;
    return r;
}

static const char *cx_fnname(Cxx *X, int pretty) { /* of the function around this place */
    const Decl *f = X->fn;
    Buf b = {0};
    const char *s;
    if (!f) return pretty ? "top level" : "";
    if (pretty) return d_pretty(X, f);
    if (f->islambda || (f->in && f->in->d && f->in->d->islambda)) return "operator()";
    if (f->isctor || f->isdtor) buf_f(&b, "%s%s", f->isdtor ? "~" : "", f->in->d->id ? f->in->d->id->s : "");
    else if (f->isconv) { buf_f(&b, "operator "); xt_name(&b, f->ty->base); }
    else buf_f(&b, "%s", f->id ? f->id->s : "");
    s = cc_strn(X->C, b.p, b.n);
    free(b.p);
    return s;
}
