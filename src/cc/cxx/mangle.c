/* Names for the linker, as the Itanium C++ ABI makes them. What was written before is not written
   again but numbered: S_, S0_, S1_ and so on; X->sub holds these parts. */

enum { SUB_DECL, SUB_TYPE, SUB_TMPL }; /* a namespace or class; another type; a template without its arguments */

static void mg_type(Cxx *X, const Type *t);
static void mg_args(Cxx *X, const TArg *a, int n);
static void mg_encoding(Cxx *X, Decl *d, int variant);
static void mg_prefix(Cxx *X, Decl *d);

static int mg_known(Cxx *X, const void *p, int kind) { /* writes the number of a part that was there before */
    int i, k;
    for (i = 0; i < X->nsub; i++) if (X->sub[i].kind == kind && (X->sub[i].p == p || (kind == SUB_TYPE && xt_same(X->sub[i].p, p)))) break;
    if (i == X->nsub) return 0;
    buf_f(X->mb, "S");
    if (i) {
        char s[16];
        for (k = 16, s[--k] = 0, i--; ; i /= 36) { s[--k] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"[i % 36]; if (i < 36) break; }
        buf_f(X->mb, "%s", s + k);
    }
    buf_f(X->mb, "_");
    return 1;
}
static void mg_add(Cxx *X, const void *p, int kind) {
    GROW(X->sub, X->nsub, X->csub);
    X->sub[X->nsub].p = p;
    X->sub[X->nsub++].kind = kind;
}

static void mg_source(Cxx *X, const char *s) { buf_f(X->mb, "%d%s", (int)strlen(s), s); }

static Decl *mg_class(const Type *t) { return t->kind == STRUCT && !t->cx && t->rec->cx ? t->rec->cx->d : NULL; }
static Scope *mg_scope(const Decl *d) { /* the namespace or class that it is in, or the function around it */
    Scope *s = d->in;
    while (s && (s->kind == SC_TMPL || s->kind == SC_PARAM || (s->kind == SC_NS && s->isinline && !s->d))) s = s->up;
    return s;
}
static int mg_isstd(Cxx *X, const Decl *d) { return d == X->std->d; }

/* ---- [abi:cxx11] ---- */

static int tag_scope(const Decl *d) { /* is it in the namespace std::__cxx11? */
    const Scope *s;
    for (s = d->in; s; s = s->up) if (s->kind == SC_NS && s->d && s->d->id && !strcmp(s->d->id->s, "__cxx11")) return 1;
    return 0;
}
static int tag_type(const Type *t);
static int tag_args(const TArg *a, int n) {
    int i;
    for (i = 0; i < n; i++) if ((a[i].kind == TA_TYPE && tag_type(a[i].ty)) || (a[i].kind == TA_PACK && tag_args(a[i].arg, a[i].n)) || (a[i].kind == TA_TMPL && a[i].d && tag_scope(a[i].d))) return 1;
    return 0;
}
static int tag_type(const Type *t) { /* does a type mention something with the tag? */
    const Field *f;
    for (; t; t = t->base) {
        const Decl *d = mg_class(t);
        if (d) return tag_scope(d) || tag_args(d->args.v, d->args.n) || (d->in && d->in->kind == SC_CLASS && tag_type(d->in->d->ty));
        if (t->cx == XT_ENUM) return tag_scope(t->x);
        if ((t->cx == XT_MPTR || t->cx == XT_MFN) && tag_type(t->cls)) return 1;
        if (t->kind == FUNC) for (f = t->params; f; f = f->next) if (tag_type(f->ty)) return 1;
    }
    return 0;
}
static int tag_wanted(const Decl *d) { /* the name says so if the rest of it does not */
    const Field *f;
    if (d->isctor || d->isdtor || d->isconv || d->from || !d->ty) return 0;
    if (d->in && d->in->kind == SC_CLASS && tag_type(d->in->d->ty)) return 0;
    if (tag_scope(d)) return 0;
    if (d->ty->kind != FUNC) return tag_type(d->ty);
    for (f = d->ty->params; f; f = f->next) if (tag_type(f->ty)) return 0;
    return tag_type(d->ty->base);
}

/* ---- names ---- */

static void mg_unnamed(Cxx *X, Decl *d) {
    if (d->islambda) {
        Decl *f = look_one(look_in(X, d->sc, cc_id(X->C, "operator()"), 0));
        const Type *ft = f ? f->ty : NULL;
        const Field *p;
        buf_f(X->mb, "Ul");
        if (!ft || (!ft->params && !ft->variadic)) buf_f(X->mb, "v");
        else { for (p = ft->params; p; p = p->next) mg_type(X, p->ty); if (ft->variadic) buf_f(X->mb, "z"); }
        buf_f(X->mb, "E");
    } else buf_f(X->mb, "Ut");
    if (d->discr > 1) buf_f(X->mb, "%d", d->discr - 2);
    buf_f(X->mb, "_");
}

static void mg_unqualified(Cxx *X, Decl *d, int variant) {
    size_t i;
    if (d->isctor && d->inherited) { const Decl *b = d->to; while (b->inherited) b = b->to; buf_f(X->mb, "CI%d", variant ? variant : 1); mg_type(X, b->in->d->ty); return; }
    if (d->isctor) { buf_f(X->mb, "C%d", variant ? variant : 1); return; }
    if (d->isdtor) { buf_f(X->mb, "D%d", variant < 0 ? 0 : variant ? variant : 1); return; }
    if (d->isconv) { buf_f(X->mb, "cv"); mg_type(X, d->from && d->from->ty ? d->from->ty->base : d->ty->base); return; }
    if (!d->id || !d->id->len) { mg_unnamed(X, d); return; }
    if (!strncmp(d->id->s, "operator", 8) && !pp_isid((unsigned char)d->id->s[8])) {
        const char *s = d->id->s + 8;
        int unary, np = 0;
        const Field *f;
        if (*s == '"') { buf_f(X->mb, "li"); mg_source(X, s + 2); return; }
        if (*s == ' ') s++;
        for (f = d->ty ? d->ty->params : NULL; f; f = f->next) np++;
        unary = np + (d->in && d->in->kind == SC_CLASS && !d->isstatic) == 1;
        for (i = 0; i < OPS; i++) if (!strcmp(opnames[i], s)) {
            const char *c = opcodes[i];
            if (unary) c = !strcmp(s, "+") ? "ps" : !strcmp(s, "-") ? "ng" : !strcmp(s, "&") ? "ad" : !strcmp(s, "*") ? "de" : c;
            buf_f(X->mb, "%s", c);
            break;
        }
    } else mg_source(X, d->id->s);
    if (tag_wanted(d)) buf_f(X->mb, "B5cxx11");
}

static int mg_std(Cxx *X, Decl *d) { /* the abbreviations of some names in std */
    static const char *const io[] = {"basic_istream", "basic_ostream", "basic_iostream"};
    Scope *s = mg_scope(d);
    int i;
    if (!s || !d->id || s->kind != SC_NS || s != X->std) return 0;
    if (d->args.n && d->from) for (i = 0; i < 3; i++) if (!strcmp(d->id->s, io[i]) && d->args.n == 2 && d->args.v[0].kind == TA_TYPE && d->args.v[0].ty->kind == CHAR && !d->args.v[0].ty->cx && d->args.v[1].kind == TA_TYPE) {
        Decl *t = mg_class(d->args.v[1].ty);
        if (t && t->id && !strcmp(t->id->s, "char_traits") && t->args.n == 1 && xt_same(t->args.v[0].ty, d->args.v[0].ty)) { buf_f(X->mb, "S%c", "iod"[i]); return 1; }
    }
    return 0;
}
static int mg_stdtmpl(Cxx *X, Decl *t) {
    if (!t->id || mg_scope(t) != X->std) return 0;
    if (!strcmp(t->id->s, "allocator")) { buf_f(X->mb, "Sa"); return 1; }
    if (!strcmp(t->id->s, "basic_string")) { buf_f(X->mb, "Sb"); return 1; }
    return 0;
}

static int mg_local(const Scope *s) { return s && (s->kind == SC_BLOCK || s->kind == SC_PARAM); }

static void mg_discr(Cxx *X, int n) { if (n < 12) buf_f(X->mb, "_%d", n - 2); else buf_f(X->mb, "__%d_", n - 2); }
static void mg_localname(Cxx *X, Decl *d, int variant) { /* Z function E name */
    Decl *f = d->thisfn;
    buf_f(X->mb, "Z");
    if (f) mg_encoding(X, f, 0);
    buf_f(X->mb, "E");
    mg_unqualified(X, d, variant);
    if (d->id && d->discr > 1) mg_discr(X, d->discr);
}

static Decl *mg_around(const Decl *d) { /* the class of a function that d is in */
    Scope *s;
    while ((s = mg_scope(d)) != NULL && s->kind == SC_CLASS && s->d) { d = s->d; if (d->cls) d = d->cls->d; if (mg_local(mg_scope(d))) return (Decl *)d; }
    return NULL;
}

static void mg_tmplprefix(Cxx *X, Decl *t, Decl *d) { /* the template t, which d was made from */
    Scope *s = mg_scope(d);
    if (mg_stdtmpl(X, t)) return;
    if (mg_known(X, t, SUB_TMPL)) return;
    if (s && s->d && s->up && !mg_local(s)) mg_prefix(X, s->d);
    mg_unqualified(X, d, 0);
    mg_add(X, t, SUB_TMPL);
}

static void mg_prefix(Cxx *X, Decl *d) { /* a namespace or class as part of a nested name */
    Scope *s;
    if (d->kind == D_NS && mg_isstd(X, d)) { buf_f(X->mb, "St"); return; }
    if (d->cls) d = d->cls->d;
    if (mg_known(X, d, SUB_DECL)) return;
    if (mg_std(X, d)) return;
    s = mg_scope(d);
    if (d->from && d->cls) { mg_tmplprefix(X, d->from, d); mg_args(X, d->args.v, d->args.n); }
    else {
        if (s && s->d && s->up && !mg_local(s)) mg_prefix(X, s->d);
        if (d->kind == D_NS && !d->id) buf_f(X->mb, "12_GLOBAL__N_1"); else mg_unqualified(X, d, 0);
    }
    mg_add(X, d, SUB_DECL);
}

/* The name of a function, variable or class with the scopes that it is in. */
static void mg_name(Cxx *X, Decl *d, int variant) {
    Decl *around;
    Scope *s = mg_scope(d);
    int istmpl = d->from != NULL && d->args.n + (d->from->t != NULL) > 0;
    if (mg_local(s)) { mg_localname(X, d, variant); if (istmpl) mg_args(X, d->args.v, d->args.n); return; }
    if (!s || !s->up || !s->d || (s->kind == SC_NS && mg_isstd(X, s->d))) { /* not nested */
        if (istmpl) {
            if (!mg_stdtmpl(X, d->from) && !mg_known(X, d->from, SUB_TMPL)) { if (s && s->up && s->d) buf_f(X->mb, "St"); mg_unqualified(X, d, variant); mg_add(X, d->from, SUB_TMPL); }
            mg_args(X, d->args.v, d->args.n);
        } else { if (s && s->up && s->d) buf_f(X->mb, "St"); mg_unqualified(X, d, variant); }
        return;
    }
    around = mg_around(d);
    if (around) { buf_f(X->mb, "Z"); if (around->thisfn) mg_encoding(X, around->thisfn, 0); buf_f(X->mb, "E"); }
    buf_f(X->mb, "N");
    if (d->kind == D_FUNC && !d->isstatic && s->kind == SC_CLASS) {
        if (d->ty->q & Q_VOLATILE) buf_f(X->mb, "V");
        if (d->ty->q & Q_CONST) buf_f(X->mb, "K");
        if (d->ty->len) buf_f(X->mb, d->ty->len == 1 ? "R" : "O");
    }
    if (istmpl) {
        if (!mg_known(X, d->from, SUB_TMPL)) { mg_prefix(X, s->d); mg_unqualified(X, d, variant); mg_add(X, d->from, SUB_TMPL); }
        mg_args(X, d->args.v, d->args.n);
    } else { mg_prefix(X, s->d); mg_unqualified(X, d, variant); }
    buf_f(X->mb, "E");
    if (around && around->id && around->discr > 1) mg_discr(X, around->discr);
}

/* ---- types ---- */

static void mg_value(Cxx *X, const TArg *a) {
    if (a->d) { /* the address of a variable or function */
        if (ISREF(a->ty)) buf_f(X->mb, "L_Z"); else buf_f(X->mb, "XadL_Z");
        mg_encoding(X, a->d, 0);
        buf_f(X->mb, ISREF(a->ty) ? "E" : "EE");
        return;
    }
    buf_f(X->mb, "L");
    mg_type(X, xt_plain(X, a->ty));
    if (a->ty->cx == XT_NULL) buf_f(X->mb, "0");
    else if (ty_isuns(a->ty->kind)) buf_f(X->mb, "%llu", (unsigned long long)a->v);
    else if (a->v < 0) buf_f(X->mb, "n%llu", 0 - (unsigned long long)a->v);
    else buf_f(X->mb, "%lld", (long long)a->v);
    buf_f(X->mb, "E");
}
static void mg_tokens(Cxx *X, const Tok *t, const Tok *e) { /* an expression that depends on parameters: a name of our own */
    unsigned h = 5381;
    int i;
    for (; t < e; t++) for (i = 0; i < t->len; i++) h = h * 33 ^ (unsigned char)t->s[i];
    buf_f(X->mb, "u10__rh%06x", h & 0xffffff); /* 10 characters */
}
static void mg_args(Cxx *X, const TArg *a, int n) {
    int i;
    buf_f(X->mb, "I");
    for (i = 0; i < n; i++) {
        if (a[i].pack && a[i].kind != TA_PACK) buf_f(X->mb, "Dp");
        switch (a[i].kind) {
        case TA_TYPE: mg_type(X, a[i].ty); break;
        case TA_VAL: mg_value(X, &a[i]); break;
        case TA_TMPL:
            if (a[i].d->istparam) { if ((int)(a[i].d->off % 1000)) buf_f(X->mb, "T%d_", (int)(a[i].d->off % 1000) - 1); else buf_f(X->mb, "T_"); break; }
            if (mg_stdtmpl(X, a[i].d) || mg_known(X, a[i].d, SUB_TMPL)) break;
            { Scope *s = mg_scope(a[i].d); int nest = s && s->up && s->d && !mg_isstd(X, s->d); if (nest) buf_f(X->mb, "N"); if (s && s->up && s->d) mg_prefix(X, s->d); mg_unqualified(X, a[i].d, 0); if (nest) buf_f(X->mb, "E"); mg_add(X, a[i].d, SUB_TMPL); }
            break;
        case TA_PACK: { Buf *b = X->mb; size_t at = b->n; mg_args(X, a[i].arg, a[i].n); b->p[at] = 'J'; break; }
        case TA_DEP: buf_f(X->mb, "X"); mg_tokens(X, a[i].from, a[i].to); buf_f(X->mb, "E"); break;
        }
    }
    buf_f(X->mb, "E");
}

static void mg_params(Cxx *X, const Type *f) {
    const Field *p;
    for (p = f->params; p; p = p->next) mg_type(X, p->ty);
    if (f->variadic) buf_f(X->mb, "z"); else if (!f->params) buf_f(X->mb, "v");
}

static void mg_depname(Cxx *X, const Type *t) { /* what is before the last "::" */
    const Type *c = t->cls;
    if (c->cx == XT_NAME) { mg_depname(X, c); mg_source(X, ((const Ident *)c->x)->s); if (c->args.n) mg_args(X, c->args.v, c->args.n); return; }
    if (mg_class(c)) { mg_prefix(X, mg_class(c)); return; }
    mg_type(X, c);
}

static void mg_type(Cxx *X, const Type *t) {
    static const char basic[] = {'v', 'b', 'c', 'h', 's', 't', 'i', 'j', 'l', 'm', 0, 'f', 'd'};
    Decl *d;
    int q = t->q & (Q_CONST | Q_VOLATILE);
    if (t->kind == ARRAY) q = 0; /* it belongs to the elements */
    if (q && t->kind != FUNC) {
        if (mg_known(X, t, SUB_TYPE)) return;
        if (q & Q_VOLATILE) buf_f(X->mb, "V");
        if (q & Q_CONST) buf_f(X->mb, "K");
        mg_type(X, xt_plain(X, (Type *)t));
        mg_add(X, t, SUB_TYPE);
        return;
    }
    switch (t->cx) {
    case XT_NULL: buf_f(X->mb, "Dn"); return;
    case XT_SCHAR: buf_f(X->mb, "a"); return;
    case XT_LLONG: buf_f(X->mb, t->kind == ULONG ? "y" : "x"); return;
    case XT_WCHAR: buf_f(X->mb, "w"); return;
    case XT_C8: buf_f(X->mb, "Du"); return;
    case XT_C16: buf_f(X->mb, "Ds"); return;
    case XT_C32: buf_f(X->mb, "Di"); return;
    case XT_AUTO: buf_f(X->mb, t->len ? "Dc" : "Da"); return;
    case XT_ENUM: d = t->x;
        if (mg_known(X, d, SUB_DECL)) return;
        { Scope *s = mg_scope(d); if (mg_local(s) || (s && s->up && s->d && !mg_isstd(X, s->d))) { if (mg_local(s)) mg_localname(X, d, 0); else { buf_f(X->mb, "N"); mg_prefix(X, s->d); mg_unqualified(X, d, 0); buf_f(X->mb, "E"); } } else { if (s && s->up) buf_f(X->mb, "St"); mg_unqualified(X, d, 0); } }
        mg_add(X, d, SUB_DECL);
        return;
    }
    if ((d = mg_class(t)) != NULL) {
        Scope *s;
        if (mg_known(X, d, SUB_DECL) || mg_std(X, d)) return;
        s = mg_scope(d);
        if (mg_local(s) || !s || !s->up || !s->d || mg_isstd(X, s->d)) { mg_name(X, d, 0); mg_add(X, d, SUB_DECL); return; }
        if (mg_around(d)) { mg_name(X, d, 0); mg_add(X, d, SUB_DECL); return; }
        buf_f(X->mb, "N"); mg_prefix(X, d); buf_f(X->mb, "E"); /* mg_prefix has added it */
        return;
    }
    if (t->cx == XT_NONE || t->cx == XT_NULL) {
        if (t->kind <= DOUBLE && basic[t->kind]) { buf_f(X->mb, "%c", basic[t->kind]); return; }
        if (t->kind == LDBL) { buf_f(X->mb, "e"); return; }
        if (t->kind == INT128 || t->kind == UINT128) { buf_f(X->mb, t->kind == INT128 ? "n" : "o"); return; }
    }
    if (mg_known(X, t, SUB_TYPE)) return;
    switch (t->cx) {
    case XT_LREF: case XT_RREF: buf_f(X->mb, t->cx == XT_LREF ? "R" : "O"); mg_type(X, t->base); goto done;
    case XT_MPTR: case XT_MFN: buf_f(X->mb, "M"); mg_type(X, t->cls); mg_type(X, t->base); goto done;
    case XT_DEP: buf_f(X->mb, "A"); mg_tokens(X, ((const TArg *)t->x)->from, ((const TArg *)t->x)->to); buf_f(X->mb, "_"); mg_type(X, t->base); goto done;
    case XT_TPARAM: { int k = (int)(((Decl *)t->x)->off % 1000); if (k) buf_f(X->mb, "T%d_", k - 1); else buf_f(X->mb, "T_"); goto done; }
    case XT_TID: {
        Decl *m = t->x;
        Scope *s = mg_scope(m);
        int nest = !m->istparam && s && s->up && s->d && !mg_isstd(X, s->d);
        if (nest) buf_f(X->mb, "N");
        if (m->istparam) { int k = (int)(m->off % 1000); if (!mg_known(X, m, SUB_TMPL)) { if (k) buf_f(X->mb, "T%d_", k - 1); else buf_f(X->mb, "T_"); mg_add(X, m, SUB_TMPL); } }
        else mg_tmplprefix(X, m, m);
        mg_args(X, t->args.v, t->args.n);
        if (nest) buf_f(X->mb, "E");
        goto done;
    }
    case XT_NAME: buf_f(X->mb, "N"); mg_depname(X, t); mg_source(X, ((const Ident *)t->x)->s); if (t->args.n) mg_args(X, t->args.v, t->args.n); buf_f(X->mb, "E"); goto done;
    case XT_EXPR: buf_f(X->mb, "DT"); mg_tokens(X, t->x, t->y); buf_f(X->mb, "E"); goto done;
    case XT_PACK: buf_f(X->mb, "Dp"); mg_type(X, t->base); goto done;
    }
    switch (t->kind) {
    case PTR: buf_f(X->mb, "P"); mg_type(X, t->base); break;
    case ARRAY: buf_f(X->mb, "A"); if (t->len >= 0) buf_f(X->mb, "%lld", (long long)t->len); buf_f(X->mb, "_"); mg_type(X, t->base); break;
    case VEC: buf_f(X->mb, "Dv%d_", (int)t->len); mg_type(X, t->base); break;
    case CPLX: buf_f(X->mb, "C"); mg_type(X, t->base); break;
    case FUNC:
        if (q & Q_VOLATILE) buf_f(X->mb, "V");
        if (q & Q_CONST) buf_f(X->mb, "K");
        if (t->nothrow) buf_f(X->mb, "Do");
        buf_f(X->mb, "F");
        mg_type(X, t->base);
        mg_params(X, t);
        if (t->len) buf_f(X->mb, t->len == 1 ? "R" : "O");
        buf_f(X->mb, "E");
        break;
    default: buf_f(X->mb, "v");
    }
done:
    mg_add(X, t, SUB_TYPE);
}

static void mg_encoding(Cxx *X, Decl *d, int variant) {
    mg_name(X, d, variant);
    if (d->kind != D_FUNC) return;
    if (d->externc) return;
    { /* a function from a template is written with the types of the template, and with its result */
        const Type *f = d->from && d->from->ty ? d->from->ty : d->ty;
        if (d->from && !d->isctor && !d->isdtor && !d->isconv) mg_type(X, f->base);
        mg_params(X, f);
    }
}

/* variant: 2 for the constructors and destructors of base classes, -1 for a destructor that also frees */
static const char *cx_mangle(Cxx *X, Decl *d, int variant) {
    XC;
    Buf b = {0}, *old = X->mb;
    int n = X->nsub;
    const char *s;
    Scope *sc = mg_scope(d);
    if (d->asmname) return d->asmname;
    if (d->externc || (d->kind == D_FUNC && d->id && !strcmp(d->id->s, "main") && sc == X->global)) return d->id->s;
    if (d->kind != D_FUNC && sc == X->global && !d->from && !tag_type(d->ty)) return d->id->s; /* a variable outside of namespaces */
    X->mb = &b;
    X->nsub = 0;
    buf_f(&b, "_Z");
    mg_encoding(X, d, variant);
    s = cc_strn(C, b.p, b.n);
    free(b.p);
    X->mb = old;
    X->nsub = n;
    return s;
}

static const char *cx_mangletype(Cxx *X, const char *prefix, const Type *t) { /* _ZTV, _ZTI and so on */
    XC;
    Buf b = {0}, *old = X->mb;
    const char *s;
    X->mb = &b;
    X->nsub = 0;
    buf_f(&b, "%s", prefix);
    mg_type(X, t);
    s = cc_strn(C, b.p, b.n);
    free(b.p);
    X->mb = old;
    return s;
}
