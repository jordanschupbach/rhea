/* Virtual tables, the tables of them for classes with virtual bases, and type information (Itanium ABI, 2.5 to 2.9). */

typedef struct { uint8_t kind, del; int64_t v; Decl *f; Class *c; } VEnt; /* kind 0: the number v; 1: type information of c; 2: the function f, v is added to "this"; del: the destructor that also frees the memory */
typedef struct { Class *c; int64_t off; int at; Decl *vb; int64_t in; int shared; } VAddr; /* where the table of the part c at off begins; vb: it is a part of this virtual base, at in; shared: a derived class uses the same pointer */
typedef struct { VEnt *e; int n, cap; VAddr *a; int na, ca; } VGroup;
typedef struct { Class *md, *lay; int64_t at; VGroup *g; Decl *seen[64]; int nseen; Decl *vb; int64_t vboff; } VBuild; /* a table for an object of class md, that is at at in one of class lay */
typedef struct { Decl **vb; int nvb; Decl *vc[256]; int nvc; int64_t v[512]; Decl *who[512]; int n; } VOff; /* the numbers before the table, the nearest first */

static int vt_dynamic(const Class *c) { return c->poly || c->hasvb; }
static int64_t vt_vboff(const Class *lay, const Decl *v) { int i; for (i = 0; i < lay->nvb; i++) if (lay->vb[i].cls == v) return lay->vb[i].off; return 0; }

/* Finds the function that is called for f, which the part fc at fo of the object has; k at ko: what is looked at. Returns whether it contains that part. */
static int vt_final(Cxx *X, const Class *md, Class *k, int64_t ko, Class *fc, int64_t fo, Decl *f, Decl **best, int64_t *at) {
    int i, in = k == fc && ko == fo;
    Decl *g;
    for (i = 0; i < k->nbase; i++) in |= vt_final(X, md, k->base[i].cls->cls, k->base[i].isvirt ? vt_vboff(md, k->base[i].cls) : ko + k->base[i].off, fc, fo, f, best, at);
    if (!in) return 0;
    for (g = k->d->sc->first; g; g = g->next) if (g->kind == D_FUNC && g->isvirtual && fn_overrides(g, f)) {
        if (!*best || (*best)->in->d == k->d || cx_isbase(X, (*best)->in->d->ty, k->ty)) { *best = g; *at = ko; }
        break;
    }
    return 1;
}

static void vo_put(Cxx *X, VOff *o, Decl *who, int64_t v) { if (o->n == 512) cc_error(X->C, NULL, "too many virtual bases"); o->who[o->n] = who; o->v[o->n++] = v; }
static void vo_vbases(Cxx *X, VOff *o, Class *c, const Class *lay, int64_t off) {
    int i, j;
    for (i = 0; i < c->nbase; i++) {
        Decl *b = c->base[i].cls;
        if (c->base[i].isvirt) { for (j = 0; j < o->n && !(o->who[j] == b); j++) {} if (j == o->n) vo_put(X, o, b, vt_vboff(lay, b) - off); }
        if (b->cls->nvb) vo_vbases(X, o, b->cls, lay, off);
    }
}
static void vo_vcalls(Cxx *X, VOff *o, Class *c, int64_t off, int64_t vbase, const VBuild *b) { /* how far "this" of each function is from the virtual base */
    Decl *f;
    int i, j;
    if (c->primary && !c->primvirt) vo_vcalls(X, o, c->primary->cls, off, vbase, b);
    for (f = c->d->sc->first; f; f = f->next) if (f->kind == D_FUNC && f->isvirtual) {
        Decl *best = NULL;
        int64_t at = 0;
        for (j = 0; j < o->nvc && !fn_overrides(f, o->vc[j]); j++) {}
        if (j < o->nvc) continue;
        if (o->nvc < 256) o->vc[o->nvc++] = f;
        if (b) vt_final(X, b->md, b->md, 0, c, off, f, &best, &at);
        vo_put(X, o, NULL, at - vbase);
    }
    for (i = 0; i < c->nbase; i++) if (!c->base[i].isvirt && c->base[i].cls != c->primary && c->base[i].cls->cls->poly) vo_vcalls(X, o, c->base[i].cls->cls, off + c->base[i].off, vbase, b);
}
static void vo_all(Cxx *X, VOff *o, Class *c, int isvirt, int64_t off, const Class *lay, int64_t layoff, const VBuild *b) {
    if (c->primary) vo_all(X, o, c->primary->cls, c->primvirt, c->primvirt && b ? vt_vboff(b->md, c->primary) : off, lay, layoff, b);
    vo_vbases(X, o, c, lay, layoff);
    if (isvirt) vo_vcalls(X, o, c, off, off, b);
}

static int64_t vt_vcalloff(Class *c, Decl *vb) { /* where the table of c says how far its virtual base is, from the address point */
    VOff *o = calloc(1, sizeof *o);
    int i;
    int64_t r = 0;
    if (!o) return 0;
    if (c->primary) vo_all(NULL, o, c->primary->cls, c->primvirt, 0, c, 0, NULL);
    vo_vbases(NULL, o, c, c, 0);
    for (i = 0; i < o->n; i++) if (o->who[i] == vb) { r = -24 - 8 * (int64_t)i; break; }
    free(o);
    return r;
}

static void vg_put(Cxx *X, VGroup *g, int kind, int64_t v, Decl *f, Class *c) {
    if (g->n == g->cap) { VEnt *e = cc_alloc(X->C, (size_t)(g->cap = g->cap * 2 + 16) * sizeof *e); if (g->n) memcpy(e, g->e, (size_t)g->n * sizeof *e); g->e = e; }
    memset(&g->e[g->n], 0, sizeof *g->e);
    g->e[g->n].kind = (uint8_t)kind; g->e[g->n].v = v; g->e[g->n].f = f; g->e[g->n++].c = c;
}

static void vt_part(Cxx *X, VBuild *b, Class *c, int64_t off, int morally, int isvirt);
static void vt_others(Cxx *X, VBuild *b, Class *c, int64_t off, int morally) { /* the tables of the base classes that do not share that of c */
    int i;
    for (i = 0; i < c->nbase; i++) {
        Class *k = c->base[i].cls->cls;
        int64_t o = off + c->base[i].off;
        if (c->base[i].isvirt || !vt_dynamic(k)) continue;
        if (b->md != b->lay && !morally && !k->nvb) continue;
        if (c->base[i].cls == c->primary) vt_others(X, b, k, o, morally); else vt_part(X, b, k, o, morally, 0);
    }
}
static void vg_addr(Cxx *X, VBuild *b, Class *c, int64_t off, int shared) {
    VGroup *g = b->g;
    VAddr *a;
    if (g->na == g->ca) { a = cc_alloc(X->C, (size_t)(g->ca = g->ca * 2 + 8) * sizeof *a); if (g->na) memcpy(a, g->a, (size_t)g->na * sizeof *a); g->a = a; }
    a = &g->a[g->na++];
    a->c = c; a->off = off; a->at = g->n; a->vb = b->vb; a->in = off - b->vboff; a->shared = shared;
}
static void vt_part(Cxx *X, VBuild *b, Class *c, int64_t off, int morally, int isvirt) { /* off: in md */
    VOff *o = calloc(1, sizeof *o);
    VGroup *g = b->g;
    int64_t lay = off + b->at;
    int i;
    if (!o) return;
    if (b->md != b->lay && isvirt) lay = vt_vboff(b->lay, c->d);
    vo_all(X, o, c, isvirt, off, b->lay, lay, b);
    for (i = o->n - 1; i >= 0; i--) vg_put(X, g, 0, o->v[i], NULL, NULL);
    free(o);
    vg_put(X, g, 0, b->at - lay, NULL, NULL);
    vg_put(X, g, 1, 0, NULL, b->md);
    vg_addr(X, b, c, off, 0);
    { const Class *p = c; while (p->primary && !(p->primvirt && vt_vboff(b->lay, p->primary) != lay)) { p = p->primary->cls; vg_addr(X, b, p->d->cls, off, 1); } }
    for (i = 0; i < c->nvfn; i++) {
        Decl *best = NULL, *f = c->vfn[i];
        int64_t at = off;
        vt_final(X, b->md, b->md, 0, f->in->d->cls, off, f, &best, &at);
        if (!best) best = f;
        { int64_t adj = at - off; if (b->md != b->lay) { int64_t to = lay; const Class *q = best->in->d->cls; int j; for (j = 0; j < b->md->nvb; j++) if (b->md->vb[j].cls == q->d && b->md->vb[j].off == at) break; adj = (j < b->md->nvb ? vt_vboff(b->lay, q->d) : at + b->at) - to; if (at == off) adj = 0; } vg_put(X, g, 2, adj, best, c); }
        if (f->isdtor && i && c->vfn[i - 1]->isdtor) g->e[g->n - 1].del = 1;
    }
    vt_others(X, b, c, off, morally);
}
static void vt_virtuals(Cxx *X, VBuild *b, Class *c, Decl **prim, int nprim) {
    int i, j;
    for (i = 0; i < c->nbase; i++) {
        Decl *v = c->base[i].cls;
        if (c->base[i].isvirt && vt_dynamic(v->cls)) {
            for (j = 0; j < nprim && prim[j] != v; j++) {}
            if (j == nprim) for (j = 0; j < b->nseen && b->seen[j] != v; j++) {} else j = -1;
            if (j == b->nseen) { if (b->nseen < 64) b->seen[b->nseen++] = v; b->vb = v; b->vboff = vt_vboff(b->md, v); vt_part(X, b, v->cls, vt_vboff(b->md, v), 1, 1); }
        }
        if (v->cls->nvb) vt_virtuals(X, b, v->cls, prim, nprim);
    }
}
static int vt_primaries(const Class *lay, Class *c, int64_t off, Decl **p, int n) { /* virtual bases that share the table of a class that has them */
    int i;
    if (c->primvirt && vt_vboff(lay, c->primary) == off) { for (i = 0; i < n && p[i] != c->primary; i++) {} if (i == n && n < 64) p[n++] = c->primary; }
    for (i = 0; i < c->nbase; i++) n = vt_primaries(lay, c->base[i].cls->cls, c->base[i].isvirt ? vt_vboff(lay, c->base[i].cls) : off + c->base[i].off, p, n);
    return n;
}
static VGroup *vt_group(Cxx *X, Class *md, Class *lay, int64_t at) {
    VBuild *b = cc_alloc(X->C, sizeof *b);
    Decl *prim[64];
    b->md = md; b->lay = lay; b->at = at;
    b->g = cc_alloc(X->C, sizeof *b->g);
    vt_part(X, b, md, 0, 0, 0);
    vt_virtuals(X, b, md, prim, vt_primaries(lay, md, at, prim, 0));
    return b->g;
}
static int vg_at(const VGroup *g, const Class *c, int64_t off) { int i; for (i = 0; i < g->na; i++) if (g->a[i].c == c && g->a[i].off == off) return g->a[i].at; return -1; }

/* ---- the table of tables ---- */

typedef struct { Class *md; int64_t at; Class *c; int64_t off; } TEnt; /* the address of the table for the part c at off, in the group of md, which is at at */
typedef struct { TEnt *e; int n, cap; struct { Class *c; int64_t off; int at; } sub[256]; int nsub; Decl *seen[64]; int nseen; Class *top; } VTT;

static void tt_put(Cxx *X, VTT *t, Class *md, int64_t at, Class *c, int64_t off) {
    if (t->n == t->cap) { TEnt *e = cc_alloc(X->C, (size_t)(t->cap = t->cap * 2 + 16) * sizeof *e); if (t->n) memcpy(e, t->e, (size_t)t->n * sizeof *e); t->e = e; }
    t->e[t->n].md = md; t->e[t->n].at = at; t->e[t->n].c = c; t->e[t->n++].off = off;
}
static void tt_pointers(Cxx *X, VTT *t, Class *md, int64_t at, Class *c, int64_t off, int morally, Decl **seen, int *nseen) {
    int i, j;
    if (!c->nvb && !morally) return;
    for (i = 0; i < c->nbase; i++) {
        Decl *b = c->base[i].cls;
        int64_t o = off + c->base[i].off;
        int m = morally, prim = 0;
        if (!vt_dynamic(b->cls)) continue;
        if (c->base[i].isvirt) { for (j = 0; j < *nseen && seen[j] != b; j++) {} if (j < *nseen) continue; if (*nseen < 64) seen[(*nseen)++] = b; o = vt_vboff(md, b); m = 1; }
        else prim = b == c->primary;
        if (!prim && (b->cls->nvb || m)) tt_put(X, t, md, at, b->cls, o);
        tt_pointers(X, t, md, at, b->cls, o, m, seen, nseen);
    }
}
static void tt_table(Cxx *X, VTT *t, Class *c, int64_t off) {
    Decl *seen[64];
    int nseen = 0, i;
    if (!c->nvb) return;
    if (t->nsub < 256) { t->sub[t->nsub].c = c; t->sub[t->nsub].off = off; t->sub[t->nsub++].at = t->n; }
    tt_put(X, t, c, off, c, 0);
    for (i = 0; i < c->nbase; i++) if (!c->base[i].isvirt) tt_table(X, t, c->base[i].cls->cls, off + c->base[i].off);
    tt_pointers(X, t, c, off, c, 0, 0, seen, &nseen);
}
static void tt_virtuals(Cxx *X, VTT *t, Class *c) {
    int i, j;
    for (i = 0; i < c->nbase; i++) {
        Decl *b = c->base[i].cls;
        if (c->base[i].isvirt) { for (j = 0; j < t->nseen && t->seen[j] != b; j++) {} if (j == t->nseen) { if (t->nseen < 64) t->seen[t->nseen++] = b; tt_table(X, t, b->cls, vt_vboff(t->top, b)); } }
        if (b->cls->nvb) tt_virtuals(X, t, b->cls);
    }
}
static VTT *tt_new(Cxx *X, Class *c) {
    VTT *t;
    if (c->tt) return c->tt;
    t = cc_alloc(X->C, sizeof *t);
    t->top = c;
    tt_table(X, t, c, 0);
    tt_virtuals(X, t, c);
    return c->tt = t;
}
static int tt_sub(const VTT *t, const Class *c, int64_t off) { int i; for (i = 0; i < t->nsub; i++) if (t->sub[i].c == c && t->sub[i].off == off) return t->sub[i].at; return 0; }

/* ---- symbols ---- */

static Sym *cx_datasym(Cxx *X, const char *name) { /* one that is in this file or another */
    XC;
    Sym *s = sym_new(C, SY_VAR, NULL, ty_ptr(C, C->base[VOID]));
    s->name = cc_id(C, name);
    s->asmname = s->name->s;
    s->isglobal = s->external = s->isextern = 1; s->prelude = 0;
    s->next = C->externs; C->externs = s;
    return s;
}
static void cx_define(Cxx *X, Sym *s, int64_t size, int weak, int isstatic) { /* gives it size bytes of data */
    XC;
    Type *a = ty_new(C, ARRAY, xt_qual(X, ty_ptr(C, C->base[VOID]), Q_CONST));
    a->len = (size + 7) / 8;
    s->ty = a;
    s->isextern = 0; s->hasinit = 1; s->weak = (uint8_t)weak; s->isstatic = (uint8_t)isstatic;
    ph_define(C, s);
    C->glob[s->global - 1].size = size;
    C->glob[s->global - 1].align = 8;
    C->glob[s->global - 1].readonly = 1;
}
static void cx_put(Cxx *X, Sym *s, int64_t off, Sym *to, int64_t v) { /* an address, or a number */
    XC;
    Val w;
    memset(&w, 0, sizeof w);
    w.kind = PTR; w.i = v;
    if (to) w.global = to->kind == SY_FUNC ? ph_global(C, to) : ph_global(C, to);
    gl_store(C, s->global, off, &w);
}

static Decl *cl_key(Class *c) { /* the function whose file has the tables, or NULL if every file that needs them has */
    Decl *f;
    if (c->d->from || c->d->thisfn) return NULL;
    { const Scope *s; for (s = c->d->in; s; s = s->up) if (s->kind == SC_CLASS && s->d->from) return NULL; }
    for (f = c->d->sc->first; f; f = f->next) if (f->kind == D_FUNC && f->isvirtual && !f->ispure && !f->isinline && !f->implicit && !(f->isdefaulted && !f->defout)) return f;
    return NULL;
}
static int cl_ishere(Class *c) { Decl *k = cl_key(c); return !k || k->body || k->defined || k->defout; }

static void vt_want(Cxx *X, Decl *cls) { /* its tables are needed */
    if (cls->guard) return;
    cls->guard = cx_datasym(X, cx_mangletype(X, "_ZTV", cls->ty));
    GROW(X->vtabs, X->nvtabs, X->cvtabs);
    X->vtabs[X->nvtabs++] = cls;
}
static void vt_home(Cxx *X, Decl *f) { if (f->kind == D_FUNC && f->isvirtual && f->in && f->in->kind == SC_CLASS && f->in->d->cls && cl_key(f->in->d->cls) == f) vt_want(X, f->in->d); } /* f was defined: the file with the key function has the tables */
static Sym *vt_sym(Cxx *X, Class *c) { vt_want(X, c->d); return c->d->guard; }
static Sym *tt_sym(Cxx *X, Class *c) { vt_want(X, c->d); if (!c->d->sym2) c->d->sym2 = cx_datasym(X, cx_mangletype(X, "_ZTT", c->ty)); return c->d->sym2; }

/* ---- type information ---- */

typedef struct TInfo { struct TInfo *next; Type *ty; Sym *s; int done; } TInfo;

static int ti_known(const Type *t) { /* does the library have it? */
    int p = t->kind == PTR && !t->cx && t->base;
    if (p) { if (t->base->q & ~Q_CONST) return 0; t = t->base; }
    if (t->cx == XT_NULL) return 1;
    if (t->cx && !(t->cx >= XT_SCHAR && t->cx <= XT_C32)) return 0;
    return t->kind <= ULONG || (t->kind >= FLOAT && t->kind <= DOUBLE) || t->kind == LDBL || t->kind == INT128 || t->kind == UINT128;
}
static Sym *ti_sym(Cxx *X, Tok *t, Type *ty) {
    TInfo *i;
    ty = xt_plain(X, xt_noref(ty));
    if (ISCLASS(ty)) cx_complete(X, t, ty);
    for (i = X->tinfo; i; i = i->next) if (xt_same(i->ty, ty)) return i->s;
    i = NEW(X->C, TInfo);
    i->ty = ty; i->next = X->tinfo; X->tinfo = i;
    i->s = cx_datasym(X, cx_mangletype(X, "_ZTI", ty));
    i->done = ti_known(ty);
    if (ISCLASS(ty) && vt_dynamic(cx_class(ty))) vt_want(X, cx_class(ty)->d);
    return i->s;
}

static int ti_shape(Class *c, Decl **virt, int *nv, Decl **non, int *nn) { /* 1: a base class is there more than once, 2: a virtual one is reached in two ways */
    int i, j, r = 0;
    for (i = 0; i < c->nbase; i++) {
        Decl *b = c->base[i].cls;
        if (c->base[i].isvirt) { for (j = 0; j < *nv; j++) if (virt[j] == b) r |= 2; for (j = 0; j < *nn; j++) if (non[j] == b) r |= 1; if (r & 2) continue; if (*nv < 64) virt[(*nv)++] = b; }
        else { for (j = 0; j < *nv; j++) if (virt[j] == b) r |= 1; for (j = 0; j < *nn; j++) if (non[j] == b) r |= 1; if (*nn < 64) non[(*nn)++] = b; }
        r |= ti_shape(b->cls, virt, nv, non, nn);
    }
    return r;
}

static int ti_incomplete(Cxx *X, Type *t) { while (xt_isptr(t)) t = t->base; if (!ISCLASS(t)) return 0; cx_complete(X, NULL, t); return !cx_class(t)->complete; }

static void ti_emit(Cxx *X, TInfo *i) {
    XC;
    static const char *const kinds[] = {"__class_type_info", "__si_class_type_info", "__vmi_class_type_info", "__pointer_type_info", "__pointer_to_member_type_info", "__function_type_info", "__enum_type_info", "__array_type_info", "__fundamental_type_info"};
    Type *ty = i->ty;
    Class *c = ISCLASS(ty) ? cx_class(ty) : NULL;
    int k, j, weak = 1, isstatic = 0, inc = 0;
    int64_t size = 16;
    Sym *name, *vt;
    const char *text;
    char b[80];
    i->done = 1;
    if (c && vt_dynamic(c) && !cl_ishere(c)) return; /* it is where the virtual table is */
    { Type *q = ty; while (xt_isptr(q) || q->kind == ARRAY) q = q->base; if (ISCLASS(q) && cx_class(q)) { if (d_internal(X, cx_class(q)->d)) isstatic = 1; } if (ISENUM(q) && d_internal(X, q->x)) isstatic = 1; inc = ti_incomplete(X, ty); }
    if (inc) isstatic = 1;
    if (c && vt_dynamic(c) && cl_key(c)) weak = 0;
    if (c) k = !c->nbase ? 0 : c->nbase == 1 && !c->base[0].isvirt && !c->base[0].access && !c->base[0].off ? 1 : 2;
    else if (ty->cx == XT_MPTR || ty->cx == XT_MFN) k = 4;
    else if (ISENUM(ty)) k = 6;
    else k = xt_isptr(ty) ? 3 : ty->kind == FUNC ? 5 : ty->kind == ARRAY ? 7 : 8;
    if (k == 1) size = 24; else if (k == 2) size = 24 + 16 * c->nbase; else if (k == 3) size = 32; else if (k == 4) size = 40;
    text = cx_mangletype(X, "", ty);
    name = cx_datasym(X, cx_mangletype(X, "_ZTS", ty));
    { char *copy = cc_alloc(C, strlen(text) + 2); sprintf(copy, "%s%s", isstatic ? "*" : "", text); text = copy; }
    cx_define(X, name, (int64_t)strlen(text) + 1, weak && !isstatic, isstatic);
    C->glob[name->global - 1].align = 1;
    memcpy(C->glob[name->global - 1].data, text, strlen(text));
    if (!weak && !isstatic) name->weak = 1;
    cx_define(X, i->s, size, weak && !isstatic, isstatic);
    snprintf(b, sizeof b, "_ZTVN10__cxxabiv1%d%sE", (int)strlen(kinds[k]), kinds[k]);
    for (vt = C->externs; vt && strcmp(vt->name->s, b); vt = vt->next) {}
    if (!vt) vt = cx_datasym(X, b);
    cx_put(X, i->s, 0, vt, 16);
    cx_put(X, i->s, 8, name, 0);
    if (k == 1) cx_put(X, i->s, 16, ti_sym(X, NULL, c->base[0].cls->ty), 0);
    if (k == 2) {
        Decl *v[64], *n[64];
        int nv = 0, nn = 0, flags = ti_shape(c, v, &nv, n, &nn);
        cx_put(X, i->s, 16, NULL, (int64_t)c->nbase << 32 | flags);
        for (j = 0; j < c->nbase; j++) { Base *q = &c->base[j]; cx_put(X, i->s, 24 + j * 16, ti_sym(X, NULL, q->cls->ty), 0); cx_put(X, i->s, 32 + j * 16, NULL, (int64_t)((uint64_t)(q->isvirt ? vt_vcalloff(c, q->cls) : q->off) << 8) | (q->isvirt ? 1 : 0) | (q->access ? 0 : 2)); }
    }
    if (k == 3 || k == 4) {
        int q = ty->base->q, flags = (q & Q_CONST ? 1 : 0) | (q & Q_VOLATILE ? 2 : 0) | (inc ? 8 : 0) | (ty->base->kind == FUNC && ty->base->nothrow == 1 ? 0x40 : 0);
        cx_put(X, i->s, 16, NULL, flags);
        cx_put(X, i->s, 24, ti_sym(X, NULL, ty->base->kind == FUNC ? ty->base : xt_plain(X, ty->base)), 0);
        if (k == 4) cx_put(X, i->s, 32, ti_sym(X, NULL, ty->cls), 0);
    }
}

/* ---- the data ---- */

static Node *cx_delcall(Cxx *X, Tok *t, Node *p, Type *ty, int array, int global);

static Sym *vt_deleting(Cxx *X, Decl *f) { /* the destructor that also frees the memory */
    XC;
    Sym *s;
    Type *ty;
    if (f->guard) return f->guard;
    cx_fnsym(X, f, 0);
    ty = ty_new(C, FUNC, C->base[VOID]);
    s = f->guard = sym_new(C, SY_FUNC, f->tok, ty);
    s->prelude = 0;
    s->name = cc_id(C, "D0");
    s->asmname = cx_mangle(X, f, -1);
    s->isstatic = f->sym->isstatic; s->weak = f->sym->weak; s->external = 1; s->hidden = f->sym->hidden;
    *C->funcend = s; C->funcend = &s->next;
    if (f->body || f->implicit || f->isdefaulted) {
        Node *self, *obj, *a, *b;
        Decl *was = X->cls;
        int nt = X->ntemps;
        cx_use(X, f->tok, f);
        s->params = sym_new(C, SY_VAR, NULL, ty_ptr(C, f->in->d->ty)); s->params->isparam = 1;
        self = nd_new(C, N_VAR, f->tok, s->params->ty, NULL, NULL); self->sym = s->params;
        X->cls = f->in->d;
        obj = nd_deref(C, f->tok, self);
        a = nd_new(C, S_EXPR, f->tok, NULL, cx_callfn(X, f->tok, f, obj, NULL, 0, NULL, 1), NULL);
        b = nd_new(C, S_EXPR, f->tok, NULL, cx_delcall(X, f->tok, nd_rval(C, self), f->in->d->ty, 0, 0), NULL);
        a->next = b;
        X->cls = was;
        X->ntemps = nt;
        s->body = nd_new(C, S_BLOCK, f->tok, NULL, a, NULL);
    }
    return s;
}

static Sym *vt_thunk(Cxx *X, Decl *f, Sym *to, int64_t adj) { /* adds adj to "this" and goes on at to */
    XC;
    char *name;
    const char *m = to->asmname;
    Ident *id;
    Sym *s;
    name = cc_alloc(C, strlen(m) + 40);
    sprintf(name, "_ZTh%s%lld_%s", adj < 0 ? "n" : "", (long long)(adj < 0 ? -adj : adj), m + 2);
    id = cc_id(C, name);
    for (s = X->thunks; s; s = s->outer) if (s->name == id) return s;
    s = sym_new(C, SY_FUNC, f->tok, to->ty);
    s->prelude = 0; s->name = id; s->asmname = id->s; s->isstatic = s->external = 1;
    s->fwd = to; s->val = adj; s->life = 2 + (xt_byref(X, f->ty->base) != 0); /* see h_thunk */
    s->outer = X->thunks; X->thunks = s;
    s->body = nd_new(C, S_BLOCK, f->tok, NULL, NULL, NULL);
    *C->funcend = s; C->funcend = &s->next;
    return s;
}

static void vg_emit(Cxx *X, VGroup *g, Sym *s) {
    XC;
    int i;
    for (i = 0; i < g->n; i++) {
        VEnt *e = &g->e[i];
        if (e->kind == 0) { if (e->v) cx_put(X, s, i * 8, NULL, e->v); continue; }
        if (e->kind == 1) { cx_put(X, s, i * 8, ti_sym(X, NULL, e->c->ty), 0); continue; }
        if (e->f->ispure && !(e->f->isdtor && e->f->body)) { cx_put(X, s, i * 8, cx_libcall(X, e->f->tok, "__cxa_pure_virtual", C->base[VOID], NULL, NULL, NULL)->sym, 0); continue; }
        if (e->f->isdeleted) { cx_put(X, s, i * 8, cx_libcall(X, e->f->tok, "__cxa_deleted_virtual", C->base[VOID], NULL, NULL, NULL)->sym, 0); continue; }
        { Sym *to; cx_use(X, e->f->tok, e->f); to = e->del ? vt_deleting(X, e->f) : e->f->sym; if (e->v) to = vt_thunk(X, e->f, to, e->v); cx_put(X, s, i * 8, to, 0); }
    }
}

static void vt_emit(Cxx *X, Decl *cls) { /* all tables of a class */
    XC;
    Class *c = cls->cls;
    VGroup *g;
    int isstatic = d_internal(X, cls), weak = !isstatic && !cl_key(c), i;
    if (!cl_ishere(c) || c->d->extern_) return;
    g = vt_group(X, c, c, 0);
    cx_define(X, cls->guard, g->n * 8, weak, isstatic);
    vg_emit(X, g, cls->guard);
    ti_sym(X, NULL, c->ty);
    if (c->nvb) {
        VTT *t = tt_new(X, c);
        struct { Class *c; int64_t at; VGroup *g; Sym *s; } *part = cc_alloc(C, (size_t)(t->n + 1) * sizeof *part);
        int np = 0, j;
        Sym *s = tt_sym(X, c);
        cx_define(X, s, t->n * 8, weak, isstatic);
        for (i = 0; i < t->n; i++) {
            TEnt *e = &t->e[i];
            if (e->md == c) { cx_put(X, s, i * 8, cls->guard, (int64_t)vg_at(g, e->c, e->off) * 8); continue; }
            for (j = 0; j < np && !(part[j].c == e->md && part[j].at == e->at); j++) {}
            if (j == np) { /* while a base class is made, the object is one of that class */
                const char *a = cx_mangletype(X, "_ZTC", c->ty), *b = cx_mangletype(X, "", e->md->ty);
                char *n = cc_alloc(C, strlen(a) + strlen(b) + 32);
                sprintf(n, "%s%lld_%s", a, (long long)e->at, b);
                part[np].c = e->md; part[np].at = e->at;
                part[np].g = vt_group(X, e->md, c, e->at);
                part[np].s = cx_datasym(X, n);
                cx_define(X, part[np].s, part[np].g->n * 8, 0, 1);
                vg_emit(X, part[np].g, part[np].s);
                np++;
            }
            cx_put(X, s, i * 8, part[j].s, (int64_t)vg_at(part[j].g, e->c, e->off) * 8);
        }
    }
}

/* ---- the pointers to them ---- */

static Node *cx_symaddr(Cxx *X, Tok *t, Sym *s, int64_t add, Type *ty) {
    XC;
    Node *n = nd_new(C, N_VAR, t, C->base[CHAR], NULL, NULL);
    n->sym = s;
    n = nd_new(C, N_ADDR, t, ty_ptr(C, C->base[CHAR]), n, NULL);
    if (add) { n = nd_new(C, N_PADD, t, n->ty, n, nd_int(C, t, C->base[LONG], add)); n->i = 1; }
    return cx_retype(X, nd_cast(C, t, n, ty), ty);
}

static Node *vt_store(Cxx *X, Tok *t, Node *at, Node *v) { /* a statement: *(void **)at = v */
    XC;
    Type *vp = ty_ptr(C, C->base[VOID]);
    return nd_new(C, S_EXPR, t, NULL, nd_new(C, N_ASSIGN, t, vp, nd_new(C, N_DEREF, t, vp, nd_cast(C, t, at, ty_ptr(C, vp)), NULL), nd_cast(C, t, v, vp)), NULL);
}

static Node *vt_set(Cxx *X, Tok *t, Decl *cls, Node *self, int complete) {
    XC;
    Class *c = cls->cls;
    VGroup *g = vt_group(X, c, c, 0);
    Node *full = NULL, **fe = &full, *base = NULL, **be = &base, *a, *b;
    Type *cp = ty_ptr(C, C->base[CHAR]);
    int i, j;
    (void)complete;
    a = cx_addr(X, t, self);
    for (i = 0; i < g->na; i++) if (!g->a[i].shared) st_put(&fe, vt_store(X, t, cx_addbytes(X, t, a, nd_int(C, t, C->base[LONG], g->a[i].off), cp), cx_symaddr(X, t, vt_sym(X, c), (int64_t)g->a[i].at * 8, cp)));
    if (!c->nvb) { b = nd_new(C, S_BLOCK, t, NULL, full, NULL); return b; }
    { /* for a base class: from the table that the constructor of the derived class gives */
        VTT *tt = tt_new(X, c);
        Node *vtt = nd_new(C, N_VAR, t, ty_ptr(C, cp), NULL, NULL);
        vtt->sym = X->vttp;
        for (i = 0; i < g->na; i++) {
            Node *v, *at;
            if (g->a[i].shared) continue;
            for (j = 0; j < tt->n && !(tt->e[j].md == c && tt->e[j].at == 0 && tt->e[j].c == g->a[i].c && tt->e[j].off == g->a[i].off); j++) {}
            if (j < tt->n) v = nd_rval(C, nd_new(C, N_DEREF, t, cp, cx_addbytes(X, t, nd_rval(C, vtt), nd_int(C, t, C->base[LONG], j * 8), ty_ptr(C, cp)), NULL));
            else v = cx_symaddr(X, t, vt_sym(X, c), (int64_t)g->a[i].at * 8, cp);
            if (g->a[i].vb) { /* where the virtual base is, is in the table that was stored first */
                at = nd_rval(C, nd_new(C, N_DEREF, t, cp, nd_cast(C, t, a, ty_ptr(C, cp)), NULL));
                at = nd_rval(C, nd_new(C, N_DEREF, t, C->base[LONG], cx_addbytes(X, t, at, nd_int(C, t, C->base[LONG], vt_vcalloff(c, g->a[i].vb)), ty_ptr(C, C->base[LONG])), NULL));
                at = cx_addbytes(X, t, cx_addbytes(X, t, a, at, cp), nd_int(C, t, C->base[LONG], g->a[i].in), cp);
            } else at = cx_addbytes(X, t, a, nd_int(C, t, C->base[LONG], g->a[i].off), cp);
            st_put(&be, vt_store(X, t, at, v));
        }
    }
    b = nd_new(C, S_BLOCK, t, NULL, full, NULL); b->label = 1;
    b->next = nd_new(C, S_BLOCK, t, NULL, base, NULL); b->next->label = 2;
    return b;
}

static Node *vt_param(Cxx *X, Tok *t, Class *of, int64_t off) { /* what a constructor or destructor of the base class "of" at off gets after "this" */
    XC;
    Class *c = X->cls->cls;
    VTT *tt = tt_new(X, c);
    Type *ty = ty_ptr(C, ty_ptr(C, C->base[CHAR]));
    Node *n = nd_new(C, N_VARIANT, t, ty, NULL, NULL), *v = nd_new(C, N_VAR, t, ty, NULL, NULL);
    int64_t at = tt_sub(tt, of, off) * 8;
    v->sym = X->vttp;
    n->a = cx_symaddr(X, t, tt_sym(X, c), at, ty);
    n->b = cx_addbytes(X, t, nd_rval(C, v), nd_int(C, t, C->base[LONG], at), ty);
    return n;
}

/* ---- typeid and dynamic_cast ---- */

static Node *cx_tinode(Cxx *X, Tok *t, Type *ty) { return cx_symaddr(X, t, ti_sym(X, t, ty), 0, ty_ptr(X->C, X->C->base[VOID])); }

static Node *cx_typeinfo(Cxx *X, Tok *t) {
    XC;
    Decl *d = look_one(look_in(X, X->std, cc_id(C, "type_info"), 0));
    Type *ty, *arg = NULL;
    Node *n = NULL, *p;
    next(C);
    if (!d || !ISCLASS(d->ty)) cc_error(C, t, "'typeid' needs <typeinfo>");
    ty = xt_qual(X, d->ty, Q_CONST);
    { Tok *open = C->t; expect(C, '('); if (cx_istypeid(X, 0)) { arg = cx_typeid(X); expect(C, ')'); } else C->t = open; }
    if (!arg) {
        Tok *at = C->t;
        int nt = X->ntemps;
        X->uneval++;
        expect(C, '('); n = cx_expr(X); expect(C, ')');
        X->uneval--;
        if (n->op == X_SET) n = cx_setnode(X, t, n, C->base[VOID]);
        X->ntemps = nt;
        arg = n->ty;
        if (ISCLASS(arg)) cx_complete(X, t, arg);
        if (ISCLASS(arg) && cx_class(arg)->poly && cx_cat(n) != CAT_NEW) { /* what the object is */
            Node *again;
            Type *tp = ty_ptr(C, ty), *tpp = ty_ptr(C, tp);
            int isderef;
            C->t = at;
            expect(C, '('); isderef = TK(X) == '*'; n = cx_expr(X); expect(C, ')');
            p = cx_addr(X, t, n);
            p = ph_once(C, p, &again);
            if (isderef) p = nd_ternary(C, t, nd_bin(C, t, O_NE, nd_cast(C, t, p, C->base[ULONG]), nd_int(C, t, C->base[ULONG], 0)), again, nd_new(C, N_COMMA, t, again->ty, cx_libcall(X, t, "__cxa_bad_typeid", C->base[VOID], NULL, NULL, NULL), again));
            p = nd_rval(C, nd_new(C, N_DEREF, t, tpp, nd_cast(C, t, p, ty_ptr(C, tpp)), NULL));
            p = nd_rval(C, nd_new(C, N_DEREF, t, tp, cx_addbytes(X, t, p, nd_int(C, t, C->base[LONG], -8), tpp), NULL));
            n = nd_new(C, N_DEREF, t, ty, p, NULL);
            n->cat = CAT_LVAL;
            return n;
        }
    }
    n = nd_new(C, N_DEREF, t, ty, cx_symaddr(X, t, ti_sym(X, t, arg), 0, ty_ptr(C, ty)), NULL);
    n->cat = CAT_LVAL;
    return n;
}

static Node *cx_dyncast(Cxx *X, Tok *t, Node *n, Type *ty) {
    XC;
    Type *to = ty->base, *from, *vp = ty_ptr(C, C->base[VOID]);
    int isref = ISREF(ty);
    Node *p, *again, *r;
    if (!isref && !xt_isptr(ty)) cc_error(C, t, "dynamic_cast needs a pointer or reference");
    if (!isref) { n = cx_rval(X, n); if (!xt_isptr(n->ty)) cc_error(C, t, "dynamic_cast needs a pointer"); from = n->ty->base; p = n; }
    else { n = cx_temp(X, t, n); from = n->ty; p = cx_addr(X, t, n); }
    if (from->q & ~to->q) cc_error(C, t, "dynamic_cast cannot remove 'const'");
    if (ISCLASS(from)) cx_complete(X, t, from);
    if (ISCLASS(to)) cx_complete(X, t, to);
    if (ISCLASS(from) && ISCLASS(to) && (from->rec == to->rec || cx_isbase(X, to, from))) return cx_static(X, t, n, ty, 1);
    if (!ISCLASS(from) || !cx_class(from)->poly) cc_error(C, t, "'%s' has no virtual functions", xt_str(X, from));
    p = ph_once(C, p, &again);
    if (to->kind == VOID) { /* the whole object */
        Type *lp = ty_ptr(C, C->base[LONG]), *lpp = ty_ptr(C, lp);
        Node *off = nd_rval(C, nd_new(C, N_DEREF, t, C->base[LONG], cx_addbytes(X, t, nd_rval(C, nd_new(C, N_DEREF, t, lp, nd_cast(C, t, again, lpp), NULL)), nd_int(C, t, C->base[LONG], -16), lp), NULL));
        r = cx_addbytes(X, t, again, off, ty);
        return cx_retype(X, nd_ternary(C, t, nd_bin(C, t, O_NE, nd_cast(C, t, p, C->base[ULONG]), nd_int(C, t, C->base[ULONG], 0)), r, nd_new(C, N_ICONST, t, ty, NULL, NULL)), ty);
    }
    {
        Node *a[4], **e;
        int i;
        Path q = cx_path(X, to, from);
        a[0] = nd_cast(C, t, again, vp); a[1] = cx_tinode(X, t, from); a[2] = cx_tinode(X, t, to);
        a[3] = nd_int(C, t, C->base[LONG], !q.found ? -2 : q.ambiguous || q.vb ? -1 : q.off);
        r = cx_libcall(X, t, "__dynamic_cast", vp, NULL, NULL, NULL);
        for (e = &r->a, i = 0; i < 4; i++) { Node *k = NEW(C, Node); *k = *a[i]; k->next = NULL; *e = k; e = &k->next; }
        r->post = 1;
    }
    if (isref) {
        Type *pt = ty_ptr(C, to);
        Node *k;
        r = nd_new(C, N_COMMA, t, vp, p, r);
        r = ph_once(C, r, &k);
        r = nd_ternary(C, t, nd_bin(C, t, O_NE, nd_cast(C, t, r, C->base[ULONG]), nd_int(C, t, C->base[ULONG], 0)), k, nd_new(C, N_COMMA, t, vp, cx_libcall(X, t, "__cxa_bad_cast", C->base[VOID], NULL, NULL, NULL), k));
        return cx_fromref(X, t, cx_retype(X, nd_cast(C, t, r, pt), pt), ty);
    }
    r = nd_ternary(C, t, nd_bin(C, t, O_NE, nd_cast(C, t, p, C->base[ULONG]), nd_int(C, t, C->base[ULONG], 0)), r, nd_new(C, N_ICONST, t, vp, NULL, NULL));
    return cx_retype(X, nd_cast(C, t, r, ty), ty);
}
