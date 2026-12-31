/* Classes: their members, layout and virtual functions, as the Itanium C++ ABI has them. */

struct Emp { struct Emp *next; Class *c; int64_t off; }; /* an empty class at this offset: two of the same must not share an address */

static void cx_template(Cxx *X, int access);          /* a template declaration, "template" is next */
static void cx_using(Cxx *X, int access);
static void cx_staticassert(Cxx *X);
static Decl *cx_declfn(Cxx *X, Scope *sc, Specs *s, Dcl *d);   /* declares a function in a scope, or finds it */
static Decl *cx_declstatic(Cxx *X, Scope *sc, Specs *s, Dcl *d); /* a static member */
static void cx_implicit(Cxx *X, Class *c);            /* the constructors and so on that the class does not declare */
static void cx_inst(Cxx *X, Tok *t, Decl *d);         /* instantiates a class template */
static Decl *cx_friendfn(Cxx *X, Class *c, Specs *s, Dcl *d);
static Decl *cx_typedef(Cxx *X, Scope *sc, Tok *t, Ident *id, Type *ty);

static Tok *tok_body(Cxx *X, Tok *t) { /* t is '{', ':' or "try": what follows the body of the function */
    if (kw(t) == KC_try) {
        t = tok_body(X, t + 1);
        while (kw(t) == KC_catch) t = cx_skip(X, cx_skip(X, t + 1));
        return t;
    }
    if (t->k == ':') {
        for (t++;;) {
            while (t->k == T_ID || t->k == T_SCOPE) { if (kw(t) == KC_decltype) { t = cx_skip(X, t + 1); continue; } t++; if (t->k == '<') t = tok_angle(X, t); }
            if (t->k != '(' && t->k != '{') cc_error(X->C, t, "expected '(' or '{'");
            t = cx_skip(X, t);
            if (t->k == T_ELLIPSIS) t++;
            if (t->k != ',') break;
            t++;
        }
    }
    if (t->k != '{') cc_error(X->C, t, "expected '{'");
    return cx_skip(X, t);
}

static Decl *cl_new(Cxx *X, Scope *sc, Ident *id, Tok *t, int isunion) { /* a class that is only declared */
    XC;
    Decl *d = d_new(X, D_TYPE, id, t, NULL);
    Class *c = NEW(C, Class);
    c->d = d;
    c->rec = NEW(C, Rec);
    c->rec->cx = c;
    c->rec->tag = id;
    c->rec->align = 1;
    c->isunion = (uint8_t)isunion;
    c->rec->isunion = isunion;
    c->ty = ty_new(C, STRUCT, NULL);
    c->ty->rec = c->rec;
    d->cls = c;
    d->ty = c->ty;
    d->istag = 1;
    d->sc = sc_new(X, SC_CLASS, sc, d);
    d->in = sc;
    return d;
}

/* ---- layout ---- */

/* Two empty objects of the same type may not have the same address. */
typedef struct Part { struct Part *next, *kid, *prim, *by; Class *c; Decl *vb; int64_t off; } Part; /* vb: a virtual base; prim: its primary base if that is virtual, by: whose primary base it is */
static int emp_type(Cxx *X, Type *ty, int64_t off, Class *in, int put);
static int emp_walk(Cxx *X, Class *c, const Part *p, int64_t off, Class *in, int put, int whole) { /* put: the empty classes in c at off are in the class "in" now; else: would one of them be on another? p: c as a base class, if something has virtual bases; whole: c is a member, with its own virtual bases */
    int i;
    struct Emp *e;
    const Field *f;
    const Part *k = p ? p->kid : NULL;
    if (!put && !in->emp) return 0;
    if (c->empty) {
        if (put) { e = NEW(X->C, struct Emp); e->c = c; e->off = off; e->next = in->emp; in->emp = e; }
        else for (e = in->emp; e; e = e->next) if (e->c == c && e->off == off) return 1;
    }
    for (i = 0; i < c->nbase; i++) if (!c->base[i].isvirt) { if (emp_walk(X, c->base[i].cls->cls, k, off + c->base[i].off, in, put, 0)) return 1; if (k) k = k->next; }
    if (p && p->prim && p->prim->by == p && emp_walk(X, p->prim->c, p->prim, off, in, put, 0)) return 1;
    if (whole) for (i = 0; i < c->nvb; i++) if (emp_walk(X, c->vb[i].cls->cls, NULL, off + c->vb[i].off, in, put, 0)) return 1;
    for (f = c->rec->fields; f; f = f->next) if (f->name && !f->isbit && emp_type(X, f->ty, off + f->off, in, put)) return 1;
    return 0;
}
static int emp_type(Cxx *X, Type *ty, int64_t off, Class *in, int put) { /* the same for a member of type ty */
    int64_t i, n = 1;
    while (ty->kind == ARRAY) { n *= ty->len > 0 ? ty->len : 0; ty = ty->base; }
    if (!ISCLASS(ty) || !ty->rec->complete) return 0;
    for (i = 0; i < n && off < 4096; i++, off += ty->rec->size) if (emp_walk(X, cx_class(ty), NULL, off, in, put, 1)) return 1;
    return 0;
}

static Field *cl_field(Cxx *X, Class *c, Ident *name, Tok *t, Type *ty, int64_t off) {
    Field *f = NEW(X->C, Field), **e = &c->rec->fields;
    f->name = name; f->tok = t; f->ty = ty; f->off = off;
    while (*e) e = &(*e)->next;
    *e = f;
    return f;
}

static int cl_nearly(const Class *c) { /* nothing but a pointer to a virtual table */
    int i, n = 0;
    const Decl *f;
    if (!c->poly && !c->hasvb) return 0;
    for (f = c->d->sc->first; f; f = f->next) if (f->kind == D_FIELD && !f->to && !(f->fld && f->fld->isbit && !f->fld->bits)) return 0;
    for (i = 0; i < c->nbase; i++) if (!c->base[i].isvirt) {
        if (c->base[i].cls->cls->empty) { if (c->base[i].off) return 0; }
        else if (!cl_nearly(c->base[i].cls->cls) || n++) return 0;
    }
    return 1;
}

/* Where virtual bases are that are the primary base of something: it belongs to the first class that has it as such, in the order of the program. */
static Part *pt_find(Part *l, const Decl *v) { while (l && l->vb != v) l = l->next; return l; }
static Part *pt_new(Cxx *X, Part **virt, const Base *b) {
    Class *c = b->cls->cls;
    Part *n = b->isvirt ? pt_find(*virt, b->cls) : NULL, **e;
    int i, later = 0;
    if (n) return n;
    n = NEW(X->C, Part);
    n->c = c; n->off = b->off;
    if (b->isvirt) { n->vb = b->cls; n->next = *virt; *virt = n; }
    if (c->primvirt) { Part *p = pt_find(*virt, c->primary); if (!p) later = 1; else if (!p->by) { p->by = n; n->prim = p; } }
    for (e = &n->kid, i = 0; i < c->nbase; i++) { Part *k = pt_new(X, virt, &c->base[i]); if (!c->base[i].isvirt) { *e = k; e = &k->next; } }
    if (later) { n->prim = pt_find(*virt, c->primary); n->prim->by = n; }
    return n;
}
static Part *pt_alone(Cxx *X, Decl *cls) { /* the class as if it was no base class: g++ sees it so when it notes which places are taken */
    Part *virt = NULL;
    Base b;
    if (!cls->cls->hasvb) return NULL;
    memset(&b, 0, sizeof b);
    b.cls = cls;
    return pt_new(X, &virt, &b);
}

static void cl_putbase(Cxx *X, Class *c, Base *b, const Part *p, int64_t *size, int64_t *least, int *align) {
    Class *k = b->cls->cls;
    int al = k->nvalign;
    if (k->empty) { /* at the beginning if possible */
        int64_t off = 0;
        if (emp_walk(X, k, p, 0, c, 0, 0)) for (off = ALIGN(*size, al); emp_walk(X, k, p, off, c, 0, 0); off += al) {}
        b->off = off;
        if (off + k->rec->size > 1 && off + k->rec->size > *least) *least = off + k->rec->size; /* what comes next may still have this place */
    } else {
        *size = ALIGN(*size, al);
        while (emp_walk(X, k, p, *size, c, 0, 0)) *size += al;
        b->off = *size;
        *size += k->nvsize;
        cl_field(X, c, NULL, c->d->tok, k->ty, b->off);
    }
    if (al > *align) *align = al;
    emp_walk(X, k, pt_alone(X, b->cls), b->off, c, 1, 0);
}

static void cl_addvb(Cxx *X, Class *c, Decl *v) {
    int i;
    Base *n;
    for (i = 0; i < c->nvb; i++) if (c->vb[i].cls == v) return;
    n = cc_alloc(X->C, (size_t)(c->nvb + 1) * sizeof *n);
    if (c->nvb) memcpy(n, c->vb, (size_t)c->nvb * sizeof *n);
    memset(&n[c->nvb], 0, sizeof *n);
    n[c->nvb++].cls = v;
    c->vb = n;
}

static void vf_push(Cxx *X, Class *c, Decl *f) {
    if (!c->nvfn || (c->nvfn >= 8 && !(c->nvfn & (c->nvfn - 1)))) { Decl **v = cc_alloc(X->C, (size_t)(c->nvfn ? c->nvfn * 2 : 8) * sizeof *v); if (c->nvfn) memcpy(v, c->vfn, (size_t)c->nvfn * sizeof *v); c->vfn = v; }
    c->vfn[c->nvfn++] = f;
}

static int fn_overrides(const Decl *f, const Decl *g) { /* the same name, parameters and qualifiers */
    const Field *p, *q;
    if (f->isdtor || g->isdtor) return f->isdtor && g->isdtor;
    if (f->id != g->id || f->ty->q != g->ty->q || f->ty->len != g->ty->len || f->ty->variadic != g->ty->variadic) return 0;
    if (f->isconv && !xt_same(f->ty->base, g->ty->base)) return 0;
    for (p = f->ty->params, q = g->ty->params; p && q; p = p->next, q = q->next) if (!xt_same(p->ty, q->ty)) return 0;
    return !p && !q;
}

static Decl *cl_overridden(Class *c, const Decl *f) { /* a virtual function of a base class that f replaces */
    int i;
    Decl *g;
    for (i = 0; i < c->nbase; i++) {
        Class *b = c->base[i].cls->cls;
        if (!b->poly) continue;
        for (g = b->d->sc->first; g; g = g->next) if (g->kind == D_FUNC && g->isvirtual && fn_overrides(f, g)) return g;
        if ((g = cl_overridden(b, f)) != NULL) return g;
    }
    return NULL;
}

static Decl *cl_final(Class *c, Decl *f, Decl *best) { /* the function that is called for f in an object of class c */
    Decl *g;
    int i;
    if (c->d->sc) for (g = c->d->sc->first; g; g = g->next) if (g->kind == D_FUNC && (g->isvirtual) && fn_overrides(g, f)) return g;
    for (i = 0; i < c->nbase; i++) {
        Decl *r;
        if (!c->base[i].cls->cls->poly) continue;
        r = cl_final(c->base[i].cls->cls, f, NULL);
        /* with virtual bases the function of the more derived class counts */
        if (r && (!best || (r != best && best->in->d->cls && r->in->d->cls && best->in != r->in))) { if (!best) best = r; else { Class *a = r->in->d->cls; int j, der = 0; for (j = 0; j < a->nvb; j++) der |= a->vb[j].cls == best->in->d; for (j = 0; j < a->nbase; j++) der |= a->base[j].cls == best->in->d; if (der) best = r; } }
    }
    return best;
}

static int fn_covariant(Cxx *X, Decl *f, Decl *g) { /* does the result of f have to be adjusted to be that of g? */
    Type *a = f->ty->base, *b = g->ty->base;
    Path p;
    if (!((ISREF(a) && ISREF(b)) || (xt_isptr(a) && xt_isptr(b))) || !ISCLASS(a->base) || !ISCLASS(b->base) || a->base->rec == b->base->rec) return 0;
    if (cx_class(a->base) == f->in->d->cls) { Path at = {0}, r = {0}; path_walk(X, cx_class(a->base), cx_class(b->base), at, &r); p = r; } else p = cx_path(X, a->base, b->base);
    return p.found && (p.vb || p.off);
}

static void cl_virtuals(Cxx *X, Class *c) { /* which functions are virtual, and where they are in the table */
    XC;
    Decl *f;
    int i;
    for (f = c->d->sc->first; f; f = f->next) if (f->kind == D_FUNC && !f->isctor && !f->isstatic) {
        Decl *g = cl_overridden(c, f);
        if (g) {
            if (g->isfinal) cc_error(C, f->tok, "'%s' is final", d_str(X, g));
            if (fn_covariant(X, f, g)) cc_error(C, f->tok, "'%s' returns another base class than '%s'; this is not supported", d_str(X, f), d_str(X, g));
            f->isvirtual = 1;
        } else if (f->reach == 1) cc_error(C, f->tok, "'%s' overrides nothing", d_str(X, f));
        if (f->isvirtual) c->poly = 1;
    }
    for (i = 0; i < c->nbase; i++) { if (c->base[i].cls->cls->poly) c->poly = 1; if (c->base[i].isvirt || c->base[i].cls->cls->hasvb) c->hasvb = 1; }
    if (c->primary) { Class *b = c->primary->cls; for (i = 0; i < b->nvfn; i++) vf_push(X, c, b->vfn[i]); }
    for (f = c->d->sc->first; f; f = f->next) if (f->kind == D_FUNC && f->isvirtual) {
        int found = 0;
        for (i = 0; i < c->nvfn; i++) if (c->vfn[i] != f && fn_overrides(f, c->vfn[i])) { if (!found) f->vslot = i; found = 1; c->vfn[i] = f; }
        if (!found) { f->vslot = c->nvfn; vf_push(X, c, f); if (f->isdtor) vf_push(X, c, f); } /* destructors: one that also frees the memory comes next */
        if (!c->key && !f->ispure && !f->isinline && !f->isdefaulted && !f->body) c->key = f;
    }
}

static int cl_indirect(const Class *c, const Decl *v) { /* is v already the primary base of one of the base classes of c? */
    int i;
    for (i = 0; i < c->nbase; i++) { const Class *b = c->base[i].cls->cls; if ((b->primvirt && b->primary == v) || cl_indirect(b, v)) return 1; }
    return 0;
}
static Decl *cl_primvirt(const Class *top, const Class *c, Decl **first) { /* a virtual base that is only a pointer to a virtual table */
    int i;
    for (i = 0; i < c->nbase; i++) {
        Decl *b = c->base[i].cls, *r;
        if (c->base[i].isvirt && cl_nearly(b->cls)) { if (!cl_indirect(top, b)) return b; if (!*first) *first = b; }
        if ((r = cl_primvirt(top, b->cls, first))) return r;
    }
    return NULL;
}
static void cl_at(Class *c, const Part *p, int64_t off) { /* p is at off */
    const Part *k;
    int i;
    if (p->prim && p->prim->by == p) { for (i = 0; i < c->nvb; i++) if (c->vb[i].cls == p->prim->vb) c->vb[i].off = off; cl_at(c, p->prim, off); }
    for (k = p->kid; k; k = k->next) cl_at(c, k, off + k->off);
}
static void cl_placevb(Cxx *X, Class *c, const Class *k, Part *virt, int64_t *size, int64_t *least, int *align) {
    int i, j;
    for (i = 0; i < k->nbase; i++) {
        Decl *b = k->base[i].cls;
        if (k->base[i].isvirt && !cl_indirect(c, b)) {
            for (j = 0; c->vb[j].cls != b; j++) {}
            if (c->vb[j].off < 0) { cl_putbase(X, c, &c->vb[j], pt_find(virt, b), size, least, align); cl_at(c, pt_find(virt, b), c->vb[j].off); }
        }
        if (b->cls->nvb) cl_placevb(X, c, b->cls, virt, size, least, align);
    }
}

static void cl_pickprimary(Class *c) {
    int i;
    Decl *first = NULL;
    for (i = 0; i < c->nbase; i++) if (!c->base[i].isvirt && (c->base[i].cls->cls->poly || c->base[i].cls->cls->hasvb)) { c->primary = c->base[i].cls; return; }
    c->primary = cl_primvirt(c, c, &first);
    if (!c->primary) c->primary = first;
    c->primvirt = c->primary != NULL;
}

static int cl_pod(Cxx *X, Class *c) { /* one whose padding at the end is not used for anything else */
    Decl *d;
    if (c->nbase || c->poly || c->userctor || c->userdtor || c->usercopy || c->hasvb) return 0;
    for (d = c->d->sc->first; d; d = d->next) if (d->kind == D_FIELD) {
        Type *t = d->ty;
        if (d->access || ISREF(t)) return 0;
        if (d->nua && ISCLASS(t)) return 0;
        while (t->kind == ARRAY) t = t->base;
        if (ISCLASS(t) && !cl_pod(X, cx_class(t))) return 0;
    }
    return 1;
}

static int cl_ctors(Cxx *X, Class *c) { /* which constructors has the program written? Not those with "= default" or "= delete" in the class. Is the one without arguments trivial, as far as they say? */
    Decl *d;
    int any = 0, dflt = 0;
    if (!c->isclosure) for (c->userctor = 0, d = sc_find(c->d->sc, X->i_ctor); d; d = d->over) {
        Decl *f = d_real(d);
        const Param *p = f->param;
        int own;
        if (f->implicit) continue;
        own = !((f->isdefaulted && !f->defout) || f->isdeleted) || f->isexplicit || f->inherited;
        if (!f->inherited) any = 1;
        if (own) c->userctor = 1;
        if (f->kind == D_FUNC && !f->inherited && (!p || p->def)) { if (own) c->userdef = 1; else if (!f->isdeleted) dflt = 1; }
    }
    return !c->isclosure && ((!c->userctor && !any) || (dflt && !c->userdef));
}

static void cl_layout(Cxx *X, Class *c, const Attr *a) {
    XC;
    Rec *r = c->rec;
    int64_t size = 0, bit = -1, top = 0; /* bit: the next free one, while bit-fields follow each other */
    int64_t leastb = 0, least = 0; /* the size it has at least, because of empty members that share their place */
    int align = 1, i, nonempty = 0, cap = a->packed ? 1 : c->pack;
    Decl *d;
    int primvirt = 0;
    Part *virt = NULL, **part = cc_alloc(C, (size_t)(c->nbase + 1) * sizeof *part);
    for (i = 0; i < c->nbase; i++) part[i] = c->hasvb ? pt_new(X, &virt, &c->base[i]) : NULL;
    if (c->poly || c->hasvb) {
        cl_pickprimary(c);
        primvirt = c->primvirt;
        nonempty = 1;
        align = cap && cap < 8 ? cap : 8;
        if (!c->primary || primvirt) { size = 8; c->hasvptr = 1; cl_field(X, c, NULL, c->d->tok, ty_ptr(C, C->base[VOID]), 0); }
        if (primvirt) { Part *p = pt_find(virt, c->primary); c->hasvptr = 0; p->by = NULL; emp_walk(X, p->c, pt_alone(X, c->primary), 0, c, 1, 0); }
    }
    if (c->primary && !primvirt) for (i = 0; i < c->nbase; i++) if (c->base[i].cls == c->primary && !c->base[i].isvirt) { cl_putbase(X, c, &c->base[i], part[i], &size, &leastb, &align); break; }
    for (i = 0; i < c->nbase; i++) {
        Class *b = c->base[i].cls->cls;
        int j;
        if (!b->empty) nonempty = 1;
        if (!c->base[i].isvirt && (c->base[i].cls != c->primary || primvirt)) cl_putbase(X, c, &c->base[i], part[i], &size, &leastb, &align);
        for (j = 0; j < b->nvb; j++) cl_addvb(X, c, b->vb[j].cls);
        if (c->base[i].isvirt) cl_addvb(X, c, c->base[i].cls);
    }
    for (d = c->d->sc->first; d; d = d->next) if (d->kind == D_FIELD && !d->to) {
        Type *ty = d->ty;
        int64_t sz, off;
        int al;
        Field *f;
        if (ISREF(ty)) ty = ty_ptr(C, ty->base);
        { Type *e = ty; while (e->kind == ARRAY) e = e->base; if (ISCLASS(e)) { cx_complete(X, d->tok, e); if (!cx_class(e)->complete) cc_error(C, d->tok, "'%s' is not complete", xt_str(X, e)); } }
        sz = ty->kind == ARRAY && ty->len < 0 ? 0 : ty_size(C, d->tok, ty);
        al = ty_align(C, d->tok, ty);
        if (cap && al > cap) al = cap;
        if (d->align > al) al = d->align;
        if (c->isunion) { size = 0; bit = -1; }
        if (d->fld) { /* a bit-field */
            int w = d->fld->bits;
            int64_t at = bit >= 0 ? bit : size * 8;
            f = d->fld;
            if (!w) { bit = ALIGN(at, sz * 8); size = (bit + 7) / 8; if (size > top) top = size; continue; }
            if (w > sz * 8) cc_error(C, d->tok, "'%s' has only %d bits", xt_str(X, ty), (int)sz * 8);
            if (!cap && at / (sz * 8) != (at + w - 1) / (sz * 8)) at = ALIGN(at, sz * 8);
            else if (cap && at / (sz * 8) != (at + w - 1) / (sz * 8)) at = ALIGN(at, 8);
            f->ty = ty; f->name = d->id; f->tok = d->tok; f->isbit = 1;
            f->off = at / (sz * 8) * sz;
            f->pos = (int)(at - f->off * 8);
            if (f->pos + w > sz * 8) cc_error(C, d->tok, "a packed bit-field across two units is not supported");
            d->off = f->off;
            bit = at + w;
            size = (bit + 7) / 8;
            nonempty = 1;
            if (d->id) { Field **e = &r->fields; while (*e) e = &(*e)->next; *e = f; if (al > align) align = al; }
            if (size > top) top = size;
            continue;
        }
        bit = -1;
        if (d->nua && ISCLASS(ty) && cx_class(ty)->nvb) cc_error(C, d->tok, "[[no_unique_address]] is not supported for a class with virtual bases");
        if (d->nua && ISCLASS(ty) && cx_class(ty)->empty && !c->isunion) { /* at the beginning if possible */
            off = 0;
            if (emp_type(X, ty, 0, c, 0)) for (off = ALIGN(size, al); emp_type(X, ty, off, c, 0); off += al) {}
            d->off = off;
            d->fld = cl_field(X, c, d->id ? d->id : cc_id(C, ""), d->tok, ty, off);
            emp_type(X, ty, off, c, 1);
            if (off + sz > leastb) leastb = off + sz;
            if (al > align) align = al;
            continue;
        }
        if (d->nua && ISCLASS(ty) && !c->isunion) { sz = cx_class(ty)->dsize; }
        off = ALIGN(size, al);
        while (emp_type(X, ty, off, c, 0)) off += al;
        d->off = off;
        f = cl_field(X, c, d->id ? d->id : cc_id(C, ""), d->tok, ty, off);
        d->fld = f;
        emp_type(X, ty, off, c, 1);
        size = off + sz;
        if (d->nua && ISCLASS(ty) && off + cx_class(ty)->rec->size > least) least = off + cx_class(ty)->rec->size;
        if (size > top) top = size;
        if (al > align) align = al;
        nonempty = 1;
    }
    if (c->isunion) size = top;
    if (a->align > align) align = a->align;
    c->empty = !nonempty;
    c->nvsize = size > leastb ? size : leastb;
    c->nvalign = align;
    for (i = 0; i < c->nvb; i++) c->vb[i].off = -1;
    if (c->nvb) { /* the virtual bases of the complete object */
        if (c->primvirt) { Part *p = pt_find(virt, c->primary); for (i = 0; i < c->nvb; i++) if (c->vb[i].cls == c->primary) c->vb[i].off = 0; cl_at(c, p, 0); }
        for (i = c->nbase; i--;) if (!c->base[i].isvirt) cl_at(c, part[i], c->base[i].off);
        cl_placevb(X, c, c, virt, &size, &least, &align);
    }
    if (leastb > size) size = leastb;
    c->dsize = size;
    if (c->empty) { struct Emp *e = NEW(C, struct Emp); e->c = c; e->next = c->emp; c->emp = e; }
    r->align = align;
    r->size = ALIGN(size > least ? size : least, align);
    r->packed = cap && cap < align ? 1 : a->packed;
    if (!r->size) r->size = align;
    if (cl_pod(X, c)) c->nvsize = c->dsize = r->size; /* what follows it in a derived class does not use its padding */
    if (c->empty) c->nvsize = 0;
    r->complete = 1;
    for (d = c->d->sc->first; d; d = d->next) if (d->kind == D_FIELD && d->to) { d->off = d->to->off + d->from->off; d->fld = d->from->fld; } /* members of unnamed unions */
}

/* What is trivial about it. */
static void cl_traits(Cxx *X, Class *c) {
    Decl *d;
    int i;
    int trivcopy = 1, trivdtor = !c->userdtor, trivctor, trivassign = 1, aggr, tcopy;
    trivctor = cl_ctors(X, c);
    aggr = !c->userctor && !c->poly && !c->hasvb;
    for (d = sc_find(c->d->sc, X->i_ctor); d; d = d->over) if (d->kind == D_FUNC && d->param && !d->implicit) {
        Type *p = d->param->ty;
        if (ISREF(p) && ISCLASS(p->base) && p->base->rec == c->rec && (!d->param->next || d->param->next->def) && !d->isdefaulted && !d->isdeleted) trivcopy = 0;
    }
    for (d = sc_find(c->d->sc, op_ident(X, "=")); d; d = d->over) if (d->kind == D_FUNC && d->param && !d->implicit && ISCLASS(xt_noref(d->param->ty)) && xt_noref(d->param->ty)->rec == c->rec && !d->isdefaulted && !d->isdeleted) trivassign = 0;
    tcopy = trivcopy && trivassign && trivdtor && !c->poly && !c->hasvb; /* std::is_trivially_copyable: functions that are deleted do not matter */
    if (c->poly || c->hasvb) trivcopy = trivctor = trivassign = 0;
    for (i = 0; i < c->nbase; i++) {
        Class *b = c->base[i].cls->cls;
        trivcopy &= b->trivcopy; trivdtor &= b->trivdtor; trivctor &= b->trivctor; trivassign &= b->trivassign; tcopy &= b->tcopy;
        if (c->base[i].access || c->base[i].isvirt) aggr = 0;
    }
    for (d = c->d->sc->first; d; d = d->next) if (d->kind == D_FIELD && !d->to) {
        Type *t = d->ty;
        if (d->init) { trivctor = 0; c->nsdmi = 1; }
        if (d->access) aggr = 0;
        if (ISREF(t)) { trivctor = trivassign = 0; c->hasconst = 1; continue; }
        while (t->kind == ARRAY) t = t->base;
        if (t->q & Q_CONST) { trivassign = 0; c->hasconst = 1; }
        if (ISCLASS(t)) { Class *b = cx_class(t); trivcopy &= b->trivcopy; trivdtor &= b->trivdtor; trivctor &= b->trivctor; trivassign &= b->trivassign; tcopy &= b->tcopy; }
    }
    { /* passed in registers only if it can be copied so, and nothing happens when it goes */
        int live = 0, any = 0;
        for (d = sc_find(c->d->sc, X->i_ctor); d; d = d->over) if (d->kind == D_FUNC && d->param && ISREF(d->param->ty) && ISCLASS(d->param->ty->base) && d->param->ty->base->rec == c->rec && (!d->param->next || d->param->next->def)) { any = 1; if (!d->isdeleted) live = 1; }
        if (any && !live) trivcopy = 0;
    }
    c->trivcopy = (uint8_t)(trivcopy && trivdtor);
    c->tcopy = (uint8_t)tcopy;
    c->trivdtor = (uint8_t)trivdtor; c->trivctor = (uint8_t)trivctor; c->trivassign = (uint8_t)trivassign; c->aggr = (uint8_t)aggr;
    if (c->poly) { /* are there functions that no class defines? */
        c->abstract = 0;
        for (i = 0; i < c->nvfn; i++) if (c->vfn[i]->ispure) c->abstract = 1;
        for (i = 0; !c->abstract && i < c->nbase; i++) { Class *b = c->base[i].cls->cls; int j; if (b->abstract) for (j = 0; j < b->nvfn; j++) { Decl *f = cl_final(c, b->vfn[j], NULL); if (f && f->ispure) c->abstract = 1; } }
    }
}

/* ---- members ---- */

static void cl_anon(Cxx *X, Class *c, Decl *f, Class *in) { /* the members of an unnamed union belong to the class around it */
    Decl *d;
    for (d = in->d->sc->first; d; d = d->next) if (d->kind == D_FIELD && d->id) {
        Decl *n = d_new(X, D_FIELD, d->id, d->tok, d->ty);
        n->to = f; n->from = d; n->access = f->access;
        sc_add(X, c->d->sc, n);
    }
}

static Decl *cl_member(Cxx *X, Class *c, Specs *s, Type *ty, Dcl *d, int access) { /* a variable in each object */
    XC;
    Decl *f;
    Tok *t = d->tok ? d->tok : C->t;
    Decl *o = d->named ? sc_find(c->d->sc, d->n.id) : NULL;
    if (o && o->kind == D_FIELD) cc_error(C, t, "there are two members '%s'", d->n.id->s);
    if (ty->cx == XT_AUTO) cc_error(C, t, "a member cannot be 'auto'");
    if (ty->kind == VOID && !ty->cx) cc_error(C, t, "a member cannot be void");
    f = d_new(X, D_FIELD, d->named ? d->n.id : NULL, t, ty);
    f->access = (uint8_t)access;
    f->align = s->a.align;
    f->nua = (uint8_t)s->a.nua;
    f->implicit = s->ismutable; /* mutable */
    sc_add(X, c->d->sc, f);
    return f;
}

static void cl_declare(Cxx *X, Class *c, int access, int template_) { /* one member declaration */
    XC;
    Specs s;
    Tok *t = C->t;
    int k = KW(X), first = 1;
    (void)template_;
    if (accept(C, ';')) return;
    if (k == KC_template) { cx_template(X, access); return; }
    if (k == KC_using) { cx_using(X, access); return; }
    if (k == K_static_assert) { cx_staticassert(X); return; }
    cx_specs(X, &s, 1);
    if (s.def) { C->t = t; cx_template(X, access); return; } /* a deduction guide */
    if (accept(C, ';')) { /* a class or enumeration, or an unnamed union with members */
        if (s.isfriend) return;
        if (s.ty && ISCLASS(s.ty) && cx_class(s.ty) && !cx_class(s.ty)->d->id && cx_class(s.ty)->complete) {
            Dcl d;
            memset(&d, 0, sizeof d);
            cl_anon(X, c, cl_member(X, c, &s, s.ty, &d, access), cx_class(s.ty));
        }
        return;
    }
    for (;; first = 0) {
        Dcl d;
        Type *base = s.ty;
        memset(&d, 0, sizeof d);
        t = C->t;
        if (!base) { /* constructors, destructors and conversions have no type before them */
            if (!((t->k == T_ID && t->id == c->d->id && (t[1].k == '(' || t[1].k == '<')) || t->k == '~' || kw(t) == KC_operator || (t->k == T_ID && !kw(t)))) cc_error(C, t, "expected a type before '%.*s'", t->len, t->s);
            base = C->base[VOID];
        }
        if (t->k == ':') { d.ty = base; } else cx_declarator(X, base, &d, 1);
        if (!s.ty && d.named) {
            if (d.n.id == c->d->id) d.n.id = X->i_ctor;
            else if (d.n.id == X->i_conv && d.n.conv) d.ty->base = d.n.conv;
            else if (d.n.id != X->i_dtor && !s.isfriend) cc_error(C, d.tok, "'%s' has no type", d.n.id->s);
        }
        { Attr a = d.at; ph_tail(C, &a); cx_attrs(X, &a, NULL); if (a.vecsize || a.mode || (a.align && s.st & ST_TYPEDEF)) d.ty = cx_attrtype(X, d.tok, d.ty, &a); if (a.align) s.a.align = a.align; if (a.asmname) s.a.asmname = a.asmname; if (a.cleanup) s.a.cleanup = a.cleanup; if (a.nua) s.a.nua = 1; }
        if (s.st & ST_TYPEDEF) cx_typedef(X, c->d->sc, d.tok, d.n.id, d.ty)->access = (uint8_t)access;
        else if (s.isfriend) {
            Decl *f = d.ty->kind == FUNC ? cx_friendfn(X, c, &s, &d) : NULL;
            if (f && (TK(X) == '{' || KW(X) == KC_try)) { f->body = C->t; if (!f->bodysc) f->bodysc = c->d->sc; f->isinline = 1; C->t = tok_body(X, C->t); return; }
        } else if (d.ty->kind == FUNC) {
            Decl *f;
            int ov = 0, fin = 0;
            for (; TK(X) == T_ID && (C->t->id == X->i_override || C->t->id == X->i_final); next(C)) if (C->t->id == X->i_final) fin = 1; else ov = 1;
            cx_fntype(X, d.ty);
            f = cx_declfn(X, c->d->sc, &s, &d);
            f->access = (uint8_t)access;
            f->isvirtual = s.isvirtual;
            f->isfinal = (uint8_t)fin;
            f->reach = (uint8_t)ov;
            if (f->isctor) c->userctor = 1;
            if (f->isdtor) { c->dtor = f; c->userdtor = 1; }
            if (TK(X) == '=') {
                next(C);
                if (KW(X) == KC_delete) { f->isdeleted = 1; next(C); }
                else if (KW(X) == K_default) { f->isdefaulted = 1; f->isinline = 1; if (f->isdtor && !f->isvirtual) c->userdtor = 0; next(C); }
                else { if (!f->isvirtual && !cl_overridden(c, f)) cc_error(C, C->t, "only a virtual function can be '= 0'"); f->ispure = 1; next(C); }
            } else if (TK(X) == '{' || TK(X) == ':' || KW(X) == KC_try) {
                f->body = C->t; if (!f->bodysc) f->bodysc = c->d->sc;
                f->isinline = 1;
                C->t = tok_body(X, C->t);
                accept(C, ';');
                return;
            }
        } else if (s.st & ST_STATIC) {
            Decl *v = cx_declstatic(X, c->d->sc, &s, &d);
            v->access = (uint8_t)access;
        } else {
            Decl *f = cl_member(X, c, &s, d.ty, &d, access);
            if (TK(X) == ':') { /* a bit-field */
                int64_t w;
                Tok *at = C->t;
                next(C);
                w = cx_constval(X, at, cx_condexpr(X), C->base[INT]);
                if (!ty_isint(d.ty)) cc_error(C, at, "a bit-field cannot be '%s'", xt_str(X, d.ty));
                if (w < 0 || w > 64 || (!w && d.named)) cc_error(C, at, "a bit-field cannot have %d bits", (int)w);
                f->fld = NEW(C, Field);
                f->fld->bits = (int)w;
            }
            if (TK(X) == '=' || TK(X) == '{') { f->init = C->t; C->t = TK(X) == '{' ? cx_skip(X, C->t) : tok_arg(X, C->t + 1, 0); }
        }
        (void)first;
        if (!accept(C, ',')) break;
    }
    expect(C, ';');
}

/* After the head of a class: ": bases { members }". */
static void cx_classbody(Cxx *X, Decl *d, int access, Attr *a) {
    XC;
    Class *c = d->cls;
    Scope *sc = X->sc;
    Decl *cls = X->cls, *fn = X->fn;
    Base *b = NULL;
    int nb = 0, na = X->noangle;
    const int dflt = access;
    if (c->complete || c->busy) cc_error(C, d->tok, "'%s' is defined twice", d_str(X, d));
    c->busy = 1;
    c->pack = C->t->pack;
    X->noangle = 0;
    if (accept(C, ':')) for (;;) {
        Base v;
        Name n;
        Type *ty;
        Tok *t, *end, *from;
        Decl *pk[16];
        int pack, np = 0, i = 0, k, count = 1;
        memset(&v, 0, sizeof v);
        for (t = C->t, k = 0; t->k != ',' && t->k != '{' && t->k != T_EOF; ) { if (t->k == '<') t = tok_angle(X, t); else if (t->k == '(') t = cx_skip(X, t); else t++; }
        end = t;
        pack = end[-1].k == T_ELLIPSIS;
        t = C->t;
        if (pack) { np = pk_find(X, t, end - 1, pk, 16); if (!np) cc_error(C, t, "there is no pack to expand here"); count = pk[0]->npack; }
        for (i = 0; i < count; i++) {
            for (k = 0; k < np; k++) pk[k]->discr = i;
            C->t = t;
            v.access = (uint8_t)dflt;
            v.isvirt = 0;
            for (;; next(C)) { int w = KW(X); if (w == KC_virtual) v.isvirt = 1; else if (w == KC_public) v.access = 0; else if (w == KC_protected) v.access = 1; else if (w == KC_private) v.access = 2; else break; }
            if (KW(X) == KC_typename) next(C);
            from = C->t;
            if (KW(X) == KC_decltype) { Specs s; cx_specs(X, &s, 0); ty = s.ty; } else { cx_name(X, &n, 1); ty = cx_nametype(X, &n); }
            if (!ty || !ISCLASS(ty)) cc_error(C, t, "a base class has to be a class");
            cx_complete(X, t, ty);
            if (!cx_class(ty)->complete) cc_error(C, t, "'%s' is not complete", xt_str(X, ty));
            if (cx_class(ty)->isfinal) cc_error(C, t, "'%s' is final", xt_str(X, ty));
            v.cls = cx_class(ty)->d;
            v.dep = 0;
            for (; from < C->t && !v.dep; from++) if (from->k == T_ID && !kw(from)) { Scope *u; for (u = X->sc; u && !v.dep; u = u->up) if (u->kind == SC_TMPL && sc_find(u, from->id)) v.dep = 1; }
            { Base *q = cc_alloc(C, (size_t)(nb + 1) * sizeof *q); if (nb) memcpy(q, b, (size_t)nb * sizeof *q); q[nb++] = v; b = q; }
        }
        for (k = 0; k < np; k++) pk[k]->discr = -1;
        C->t = end;
        if (!accept(C, ',')) break;
    }
    c->base = b; c->nbase = nb;
    X->sc = d->sc;
    X->cls = d;
    X->fn = NULL;
    if (d->id) { Decl *self = d_new(X, D_TYPE, d->id, d->tok, c->ty); self->cls = c; self->implicit = 1; self->istag = 1; sc_add(X, d->sc, self); } /* its own name is a member */
    expect(C, '{');
    while (TK(X) != '}') {
        int k = KW(X);
        if (TK(X) == T_EOF) cc_error(C, d->tok, "'{' without '}'");
        if ((k == KC_public || k == KC_protected || k == KC_private) && C->t[1].k == ':') { access = k == KC_public ? 0 : k == KC_protected ? 1 : 2; next(C); next(C); continue; }
        cl_declare(X, c, access, 0);
    }
    next(C);
    cx_attrs(X, a, NULL);
    X->fn = fn;
    { int i; for (i = 0; i < nb; i++) { if (b[i].cls->cls->poly) c->poly = 1; if (b[i].isvirt || b[i].cls->cls->hasvb) c->hasvb = 1; } }
    { Decl *f; for (f = d->sc->first; f; f = f->next) if (f->kind == D_FUNC && (f->isvirtual || (!f->isctor && !f->isstatic && c->poly && cl_overridden(c, f)))) c->poly = 1; }
    { Decl *f; for (f = sc_find(d->sc, op_ident(X, "=")); f; f = f->over) if (f->kind == D_FUNC && !f->isdefaulted) c->usercopy = 1; }
    cl_ctors(X, c);
    cl_layout(X, c, a);
    cl_traits(X, c);
    cx_implicit(X, c);
    cl_virtuals(X, c);
    cl_traits(X, c);
    c->busy = 0;
    c->complete = 1;
    X->sc = sc;
    X->cls = cls;
    X->noangle = na;
}

static void cx_complete(Cxx *X, Tok *t, Type *ty) {
    Class *c;
    ty = ISREF(ty) ? ty->base : ty;
    if (!ISCLASS(ty) || (c = cx_class(ty)) == NULL || c->complete || c->busy) return;
    if (c->d->from || (c->d->in && c->d->in->kind == SC_CLASS)) cx_inst(X, t, c->d);
}

static int cl_later(const Scope *s) { for (; s && s->kind == SC_CLASS; s = s->d->in) if (s->d->made || s->d->lazy) return 1; return 0; }

/* "class", "struct" or "union" is next. */
static Type *cx_classspec(Cxx *X, Specs *s, int k) {
    XC;
    Attr a = {0};
    Tok *t;
    Decl *d = NULL;
    Name n;
    int named = 0, def, final = 0;
    next(C);
    cx_attrs(X, &a, NULL);
    t = C->t;
    memset(&n, 0, sizeof n);
    if ((TK(X) == T_ID && (!KW(X) || KW(X) == KC_trait)) || TK(X) == T_SCOPE) {
        named = 1;
        if (TK(X) == T_ID && t[1].k != T_SCOPE && t[1].k != '<') { n.tok = t; n.id = t->id; next(C); }
        else { cx_name(X, &n, 1); if (n.dep) { Type *q = cx_nametype(X, &n); return q; } }
    }
    if (TK(X) == T_ID && C->t->id == X->i_final && (C->t[1].k == '{' || C->t[1].k == ':')) { final = 1; next(C); }
    def = TK(X) == '{' || (TK(X) == ':' && C->t[1].k != ':');
    if (named) {
        if (n.hasargs) { Type *ty = cx_nametype(X, &n); if (def) cc_error(C, t, "'template <>' is missing"); if (!ty) cc_error(C, t, "'%s' is not a class", n.id->s); return ty; }
        if (n.in) { DSet *q = look_in(X, n.in, n.id, 1); d = look_one(q); }
        else if (def || (TK(X) == ';' && !s->isfriend)) { Decl *q; for (q = sc_find(X->sc->kind == SC_TMPL ? X->sc->up : X->sc, n.id); q; q = q->over) if (q->kind == D_TYPE && q->istag && !q->implicit) d = q; }
        else { DSet *q = look_up(X, n.id, 1); d = look_one(q); if (d && d->kind == D_TMPL && s->isfriend) return C->base[VOID]; }
        if (d && d->kind == D_TYPE && !d->cls && d->ty && ISCLASS(d->ty)) d = cx_class(d->ty)->d;
        if (d && d->implicit && d->cls) d = d->cls->d;
        if (d && (d->kind != D_TYPE || !d->cls)) { if (d->kind == D_TYPE && xt_dep(d->ty)) return d->ty; if (def || n.in) cc_error(C, t, "'%s' is not a class", n.id->s); d = NULL; }
    }
    if (!d) {
        Scope *in = X->sc;
        if (!def && TK(X) != ';') while (in->kind != SC_NS && in->kind != SC_BLOCK) in = in->up; /* first seen in "struct X *p" */
        if (s->isfriend) while (in->kind != SC_NS) in = in->up;
        while (in->kind == SC_TMPL || in->kind == SC_PARAM) in = in->up;
        d = cl_new(X, in, named ? n.id : NULL, t, k == K_union);
        if (named) { sc_add(X, in, d); if (in->kind == SC_BLOCK && X->fn) cx_localno(X, d); }
        else d->discr = ++X->nstat;
    }
    if (a.align > d->align) d->align = a.align;
    if (def) {
        a.align = d->align;
        d->cls->isfinal = (uint8_t)final;
        d->tok = t;
        if (named && !n.in && cl_later(X->sc)) { /* a class in one from a template is read when it is needed */
            Tok *q = C->t;
            d->lazy = q; d->lazyattr = a; d->lazykind = (uint8_t)(k == KC_class ? 2 : 0);
            while (q->k != '{') q = q->k == '<' ? tok_angle(X, q) : q->k == '(' ? cx_skip(X, q) : q + 1;
            C->t = cx_skip(X, q);
            return d->ty;
        }
        cx_classbody(X, d, k == KC_class ? 2 : 0, &a);
    }
    return d->ty;
}

/* ---- enumerations ---- */

static Type *cx_enumspec(Cxx *X, Specs *s) { /* "enum" is next */
    XC;
    Tok *t;
    Attr a = {0};
    Decl *d = NULL;
    Name n;
    Type *under = NULL;
    int scoped = 0, def;
    (void)s;
    next(C);
    if (KW(X) == KC_class || KW(X) == K_struct) { scoped = 1; next(C); }
    cx_attrs(X, &a, NULL);
    t = C->t;
    memset(&n, 0, sizeof n);
    if (TK(X) == T_ID && !KW(X)) { if (t[1].k == T_SCOPE) cx_name(X, &n, 1); else { n.id = t->id; next(C); } }
    if (TK(X) == ':' ) { Specs q; next(C); cx_specs(X, &q, 0); under = q.ty; if (!under || (!xt_isint(under) && !xt_dep(under))) cc_error(C, t, "an enumeration needs an integer type"); under = xt_plain(X, under); }
    def = TK(X) == '{';
    if (n.id) {
        if (n.in) d = look_one(look_in(X, n.in, n.id, 1));
        else if (def || TK(X) == ';') { Decl *q; for (q = sc_find(X->sc, n.id); q; q = q->over) if (q->kind == D_TYPE && ISENUM(q->ty)) d = q; }
        else d = look_one(look_up(X, n.id, 1));
        if (d && !def && TK(X) != ';' && (d->kind != D_TYPE || !ISENUM(d->ty))) cc_error(C, t, "'%s' is not an enumeration", n.id->s);
        if (d && d->kind == D_TYPE && ISENUM(d->ty)) d = d->ty->x; else d = NULL;
        if (!d && !def && TK(X) != ';') cc_error(C, t, "'%s' is not declared", n.id->s);
    }
    if (!d) {
        Type *ty = xt_new(X, XT_ENUM, under ? under->kind : scoped ? INT : UINT, NULL);
        d = d_new(X, D_TYPE, n.id, t, ty);
        ty->x = d;
        d->istag = 1;
        d->scoped = (uint8_t)scoped;
        d->sc = sc_new(X, SC_ENUM, X->sc, d);
        d->in = X->sc;
        if (under || scoped) { d->to = d_new(X, D_TYPE, NULL, t, under ? under : C->base[INT]); }
        if (n.id) { sc_add(X, X->sc, d); if (X->sc->kind == SC_BLOCK && X->fn) cx_localno(X, d); } else d->discr = ++X->nstat;
    }
    if (!def) return d->ty;
    if (d->defined) cc_error(C, t, "'%s' is defined twice", n.id ? n.id->s : "enum");
    d->defined = 1;
    next(C);
    {
        int64_t v = 0, lo = 0;
        uint64_t hi = 0;
        Type *vt = d->to ? d->to->ty : C->base[INT];
        Decl *first = NULL, *e, **end = &first;
        Scope *sc = X->sc;
        int uns = 0;
        X->sc = d->sc;
        while (TK(X) != '}') {
            Tok *q = C->t;
            if (q->k != T_ID || kw(q)) cc_error(C, q, "expected a name");
            next(C);
            { Attr z = {0}; cx_attrs(X, &z, NULL); }
            if (accept(C, '=')) {
                Node *k = cx_condexpr(X);
                if (d->to) v = cx_constval(X, q, cx_convert(X, q, k, d->to->ty, "enumerator"), d->to->ty);
                else { Type *kt = xt_promoted(X, xt_plain(X, k->ty)); v = cx_constval(X, q, k, kt); uns = ty_isuns(kt->kind) && v < 0; if (kt->kind > UINT || uns) vt = kt; else vt = v < 0 || !ty_isuns(kt->kind) ? C->base[INT] : kt; }
            }
            e = d_new(X, D_CONST, q->id, q, NULL);
            if (!d->to && !uns && (v < INT32_MIN || v > (int64_t)UINT32_MAX)) vt = C->base[LONG];
            else if (!d->to && !uns && v > INT32_MAX) vt = C->base[UINT];
            e->val = nd_int(C, q, vt, v); /* its own type until the end */
            e->val->ty = vt;
            sc_add(X, d->sc, e);
            *end = e; end = &e->to;
            if (v < 0 && !uns) { if (v < lo) lo = v; } else if ((uint64_t)v > hi) hi = (uint64_t)v;
            v = (int64_t)((uint64_t)v + 1);
            if (!accept(C, ',')) break;
        }
        X->sc = sc;
        expect(C, '}');
        cx_attrs(X, &a, NULL);
        if (!d->to && a.packed && lo >= INT16_MIN && hi <= (lo < 0 ? INT16_MAX : UINT16_MAX)) d->ty->kind = (uint8_t)(lo < 0 ? lo >= INT8_MIN && hi <= INT8_MAX ? CHAR : SHORT : hi <= UINT8_MAX ? UCHAR : USHORT);
        else if (!d->to) d->ty->kind = (uint8_t)(lo < 0 ? lo >= INT32_MIN && hi <= INT32_MAX ? INT : LONG : hi <= UINT32_MAX ? UINT : hi <= INT64_MAX ? ULONG : ULONG);
        d->off = lo >= INT32_MIN && hi <= INT32_MAX ? 1 : hi > UINT32_MAX && hi <= INT64_MAX ? 2 : 0; /* what it is promoted to: int or long, whatever it is kept in; see xt_promoted */
        for (e = first; e; e = e->to) {
            Node *k = nd_int(C, e->tok, C->base[d->ty->kind], e->val->i);
            k->ty = d->ty;
            e->val = k;
            e->ty = d->ty;
        }
        if (!d->scoped) for (e = first; e; ) { /* the names are also those of the scope around it */
            Decl *k = d_new(X, D_CONST, e->id, e->tok, d->ty), *after = e->to;
            k->val = e->val;
            k->from = NULL;
            sc_add(X, sc, k);
            e->to = NULL;
            e = after;
        }
    }
    cx_attrs(X, &a, NULL);
    return d->ty;
}
