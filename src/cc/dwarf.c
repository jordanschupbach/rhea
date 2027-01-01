/* Debug information for host programs (-g), DWARF 4: which line of the source each instruction comes from, the functions,
   and, if nothing was optimized (then every variable stays in its place in memory), the variables and their types. */

typedef struct { int64_t at; uint32_t loc; } DLine;
typedef struct { const char *name; Type *ty; int64_t off; uint32_t loc; int param, scope; } DPlace; /* off: from rbp */
typedef struct { int up; int64_t from, to; } DRange;
typedef struct { Sym *s; int global; int64_t at, size; uint32_t loc; DPlace *v; int nv; DRange *r; int nr; } DFun;
typedef struct { int code, base, bytes; int64_t n; Rec *rec; Type *ty; uint32_t at; } DType; /* base: number of another type; 0: void */
typedef struct { int64_t off, add; int glob, pc; } DRel; /* pc: see Reloc */
struct Dwarf {
    File **file; int nfile, cfile;
    DLine *line; int nline, cline;
    DFun *fun; int nfun, cfun;
    DType *ty; int nty, cty;
    DRel *rel; int nrel, crel;
    struct { int64_t off; int ty; } *ref; int nref, cref;
    Buf b;
};

/* C->loc: the number of the file << 20 | the line; 0: not known */
static void dw_at(CC *C, const Tok *t) {
    struct Dwarf *D = C->dwarf;
    int i;
    if (!D || !t || !t->file || t->file->name[0] == '<' || t->line <= 0 || t->line >= 1 << 20) return;
    for (i = D->nfile - 1; i >= 0 && D->file[i] != t->file; i--) {}
    if (i < 0) {
        if (D->nfile == 4095) return;
        GROW(D->file, D->nfile, D->cfile);
        D->file[i = D->nfile++] = t->file;
    }
    C->loc = (uint32_t)(i + 1) << 20 | (uint32_t)t->line;
}

static void dw_variable(CC *C, Sym *s) { /* a variable of the function being generated has its place */
    Func *f = C->f;
    if (C->debug < 2 || s->slot <= 0 || !s->name || !s->name->s[0] || s->name->kw || !s->tok) return; /* kw: hidden ones of C++ */
    GROW(f->dv, f->ndv, f->cdv);
    f->dv[f->ndv].s = s; f->dv[f->ndv].slot = s->slot - 1;
    f->dv[f->ndv++].scope = f->scope;
}
static int dw_open(CC *C) { /* a block begins; returns the one around it */
    Func *f = C->f;
    int up = f->scope;
    if (C->debug < 2) return 0;
    GROW(f->ds, f->nds, f->cds);
    f->ds[f->nds].up = up; f->ds[f->nds].from = f->nins; f->ds[f->nds].to = -1;
    f->scope = ++f->nds;
    return up;
}
static void dw_close(CC *C, int up) {
    if (C->debug < 2) return;
    C->f->ds[C->f->scope - 1].to = C->f->nins;
    C->f->scope = up;
}

static void dw_line(CC *C, int64_t at, uint32_t loc, int force) {
    struct Dwarf *D = C->dwarf;
    if (!loc || (!force && D->nline && D->line[D->nline - 1].loc == loc)) return;
    if (!force && D->nline && D->line[D->nline - 1].at == at) { D->line[D->nline - 1].loc = loc; return; }
    GROW(D->line, D->nline, D->cline);
    D->line[D->nline].at = at; D->line[D->nline++].loc = loc;
}
/* The function f is written. slot: where its slots are; at: where the code of each instruction begins, and the end */
static void dw_function(CC *C, Func *f, int64_t start, int64_t size, const int64_t *slot, const int64_t *at) {
    struct Dwarf *D = C->dwarf;
    DFun *d;
    int i;
    GROW(D->fun, D->nfun, D->cfun);
    d = &D->fun[D->nfun++];
    memset(d, 0, sizeof *d);
    d->s = C->glob[f->global - 1].fn; d->global = f->global; d->at = start; d->size = size; d->loc = f->loc;
    if (C->debug < 2) return;
    d->v = cc_alloc(C, (size_t)(f->ndv + 1) * sizeof *d->v);
    d->r = cc_alloc(C, (size_t)(f->nds + 1) * sizeof *d->r);
    for (i = 0; i < f->ndv; i++) if (slot[f->dv[i].slot]) {
        DPlace *p = &d->v[d->nv++];
        Sym *s = f->dv[i].s;
        uint32_t keep = C->loc;
        p->name = s->name->s; p->ty = s->ty; p->off = slot[f->dv[i].slot]; p->param = s->isparam && !f->dv[i].scope; p->scope = f->dv[i].scope;
        C->loc = 0; dw_at(C, s->tok); p->loc = C->loc; C->loc = keep;
    }
    for (i = 0; i < f->nds; i++) { d->r[i].up = f->ds[i].up; d->r[i].from = at[f->ds[i].from] - start; d->r[i].to = at[f->ds[i].to < 0 ? f->nins : f->ds[i].to] - start; }
    d->nr = f->nds;
}

/* ---- writing ---- */

enum { /* kinds of entries */
    DA_UNIT = 1, DA_FUNC, DA_PROC, DA_PARAM, DA_VAR, DA_BLOCK, DA_GLOBAL, DA_BASE, DA_PTR, DA_PTRVOID, DA_CONST, DA_CONSTVOID, DA_VOLATILE, DA_VOLATILEVOID,
    DA_ARRAY, DA_VECTOR, DA_COUNT, DA_NOCOUNT, DA_STRUCT, DA_STRUCT0, DA_UNION, DA_UNION0, DA_LATER, DA_MEMBER, DA_BITS, DA_MEMBER0, DA_CALL, DA_CALLVOID, DA_LREF, DA_RREF, DA_END
};
/* the tag, whether others are inside, then pairs of attribute and form */
static const uint16_t dw_abbrev[][24] = {{0},
    {0x11, 1, 0x25, 8, 0x13, 0xb, 3, 8, 0x1b, 8, 0x11, 1, 0x12, 7, 0x10, 0x17},
    {0x2e, 1, 0x3f, 0xc, 3, 8, 0x3a, 0xf, 0x3b, 0xf, 0x27, 0x19, 0x49, 0x13, 0x11, 1, 0x12, 7, 0x40, 0x18},
    {0x2e, 1, 0x3f, 0xc, 3, 8, 0x3a, 0xf, 0x3b, 0xf, 0x27, 0x19, 0x11, 1, 0x12, 7, 0x40, 0x18},
    {5, 0, 3, 8, 0x3a, 0xf, 0x3b, 0xf, 0x49, 0x13, 2, 0x18},
    {0x34, 0, 3, 8, 0x3a, 0xf, 0x3b, 0xf, 0x49, 0x13, 2, 0x18},
    {0xb, 1, 0x11, 1, 0x12, 7},
    {0x34, 0, 0x3f, 0xc, 3, 8, 0x3a, 0xf, 0x3b, 0xf, 0x49, 0x13, 2, 0x18},
    {0x24, 0, 3, 8, 0xb, 0xb, 0x3e, 0xb},
    {0xf, 0, 0xb, 0xb, 0x49, 0x13}, {0xf, 0, 0xb, 0xb},
    {0x26, 0, 0x49, 0x13}, {0x26, 0}, {0x35, 0, 0x49, 0x13}, {0x35, 0},
    {1, 1, 0x49, 0x13}, {1, 1, 0x2107, 0x19, 0x49, 0x13},
    {0x21, 0, 0x37, 0xf}, {0x21, 0},
    {0x13, 1, 3, 8, 0xb, 0xf}, {0x13, 1, 0xb, 0xf}, {0x17, 1, 3, 8, 0xb, 0xf}, {0x17, 1, 0xb, 0xf}, {0x13, 0, 3, 8, 0x3c, 0x19},
    {0xd, 0, 3, 8, 0x49, 0x13, 0x38, 0xf}, {0xd, 0, 3, 8, 0x49, 0x13, 0xd, 0xf, 0x6b, 0xf}, {0xd, 0, 0x49, 0x13, 0x38, 0xf},
    {0x15, 0, 0x49, 0x13}, {0x15, 0}, {0x10, 0, 0xb, 0xb, 0x49, 0x13}, {0x42, 0, 0xb, 0xb, 0x49, 0x13}
};

static void dw_num(Buf *b, uint64_t v, int n) { buf_put(b, (const char *)&v, (size_t)n); }
static void dw_str(Buf *b, const char *s) { buf_put(b, s, strlen(s) + 1); }
static void dw_word(struct Dwarf *D, int n, int glob, int pc, int64_t add) { /* an address, or a place in another section */
    GROW(D->rel, D->nrel, D->crel);
    D->rel[D->nrel].off = (int64_t)D->b.n; D->rel[D->nrel].glob = glob; D->rel[D->nrel].pc = pc; D->rel[D->nrel++].add = add;
    dw_num(&D->b, 0, n);
}
static void dw_loc(Buf *b, uint32_t loc) { eh_uleb(b, loc >> 20); eh_uleb(b, loc & 0xfffff); }

static int dw_type(CC *C, Type *t, int q) { /* its number */
    struct Dwarf *D = C->dwarf;
    DType d;
    int i;
    memset(&d, 0, sizeof d);
    if (q & Q_CONST) { d.base = dw_type(C, t, q & ~Q_CONST); d.code = d.base ? DA_CONST : DA_CONSTVOID; }
    else if (q & Q_VOLATILE) { d.base = dw_type(C, t, 0); d.code = d.base ? DA_VOLATILE : DA_VOLATILEVOID; }
    else switch (t->kind) {
    case VOID: return 0;
    case PTR: d.base = dw_type(C, t->base, t->base->q); d.code = !d.base ? DA_PTRVOID : t->cx == XT_LREF ? DA_LREF : t->cx == XT_RREF ? DA_RREF : DA_PTR; break;
    case ARRAY: d.code = DA_ARRAY; d.base = dw_type(C, t->base, t->base->q); d.n = t->len; break;
    case VEC: d.code = DA_VECTOR; d.base = dw_type(C, t->base, 0); d.n = t->len; break;
    case FUNC: d.base = dw_type(C, t->base, 0); d.code = d.base ? DA_CALL : DA_CALLVOID; break;
    case STRUCT: d.code = DA_STRUCT; d.rec = t->rec; break;
    default: d.code = DA_BASE; d.n = t->kind == CPLX ? 100 + t->base->kind : t->cx == XT_SCHAR ? 200 : t->cx == XT_LLONG ? t->kind == ULONG ? 202 : 201 : t->cx == XT_WCHAR ? 203 : t->kind;
    }
    for (i = 1; i < D->nty; i++) { DType *x = &D->ty[i]; if (x->code == d.code && x->base == d.base && x->n == d.n && x->rec == d.rec) return i; }
    d.ty = t;
    GROW(D->ty, D->nty, D->cty);
    D->ty[D->nty] = d;
    return D->nty++;
}
static void dw_ref(struct Dwarf *D, int ty) { /* its place is written at the end */
    GROW(D->ref, D->nref, D->cref);
    D->ref[D->nref].off = (int64_t)D->b.n; D->ref[D->nref++].ty = ty;
    dw_num(&D->b, 0, 4);
}

static void dw_put(CC *C, int i) { /* the type with the number i */
    static const struct { const char *name; uint8_t size, enc; } base[] = {{"void", 0, 0}, {"_Bool", 1, 2}, {"char", 1, 6}, {"unsigned char", 1, 8}, {"short", 2, 5}, {"unsigned short", 2, 7},
        {"int", 4, 5}, {"unsigned int", 4, 7}, {"long", 8, 5}, {"unsigned long", 8, 7}, {"_Float16", 2, 4}, {"float", 4, 4}, {"double", 8, 4}};
    struct Dwarf *D = C->dwarf;
    DType d = D->ty[i];
    Buf *b = &D->b;
    Field *f;
    D->ty[i].at = (uint32_t)b->n;
    switch (d.code) {
    case DA_BASE: {
        const char *name; int size, enc;
        if (d.n >= 200) { name = d.n == 200 ? "signed char" : d.n == 201 ? "long long" : d.n == 202 ? "unsigned long long" : "wchar_t"; size = d.n == 200 ? 1 : d.n == 203 ? 4 : 8; enc = d.n == 200 ? 6 : d.n == 202 ? 7 : 5; }
        else if (d.n >= 100) { int k = (int)d.n - 100; name = k == FLOAT ? "_Complex float" : k == DOUBLE ? "_Complex double" : "_Complex long double"; size = k == FLOAT ? 8 : k == DOUBLE ? 16 : 32; enc = 3; }
        else if (d.n == LDBL) { name = "long double"; size = 16; enc = 4; }
        else if (d.n == INT128 || d.n == UINT128) { name = d.n == INT128 ? "__int128" : "unsigned __int128"; size = 16; enc = d.n == INT128 ? 5 : 7; }
        else { name = d.n == BOOL && C->cx ? "bool" : base[d.n].name; size = base[d.n].size; enc = base[d.n].enc; }
        eh_uleb(b, DA_BASE); dw_str(b, name); eh_b(b, size); eh_b(b, enc);
        return;
    }
    case DA_PTR: case DA_LREF: case DA_RREF: eh_uleb(b, (uint64_t)d.code); eh_b(b, 8); dw_ref(D, d.base); return;
    case DA_PTRVOID: eh_uleb(b, DA_PTRVOID); eh_b(b, 8); return;
    case DA_ARRAY: case DA_VECTOR:
        eh_uleb(b, (uint64_t)d.code); dw_ref(D, d.base);
        if (d.n >= 0) { eh_uleb(b, DA_COUNT); eh_uleb(b, (uint64_t)d.n); } else eh_uleb(b, DA_NOCOUNT);
        eh_b(b, 0);
        return;
    case DA_STRUCT: {
        Rec *r = d.rec;
        const char *name = r->tag && r->tag->s[0] ? r->tag->s : NULL;
        if (!r->complete) { eh_uleb(b, DA_LATER); dw_str(b, name ? name : ""); return; }
        eh_uleb(b, (uint64_t)(r->isunion ? name ? DA_UNION : DA_UNION0 : name ? DA_STRUCT : DA_STRUCT0));
        if (name) dw_str(b, name);
        eh_uleb(b, (uint64_t)r->size);
        for (f = r->fields; f; f = f->next) {
            int t = dw_type(C, f->ty, f->ty->q);
            if (f->isbit) {
                if (!f->name) continue;
                eh_uleb(b, DA_BITS); dw_str(b, f->name->s); dw_ref(D, t); eh_uleb(b, (uint64_t)f->bits); eh_uleb(b, (uint64_t)(f->off * 8 + f->pos));
                continue;
            }
            eh_uleb(b, f->name ? DA_MEMBER : DA_MEMBER0);
            if (f->name) dw_str(b, f->name->s);
            dw_ref(D, t); eh_uleb(b, (uint64_t)f->off);
        }
        eh_b(b, 0);
        return;
    }
    }
    eh_uleb(b, (uint64_t)d.code); /* the others have a type at most */
    if (d.base) dw_ref(D, d.base);
}

static void dw_scope(CC *C, const DFun *d, int scope) { /* the variables of a block, and the blocks in it */
    struct Dwarf *D = C->dwarf;
    int i, j;
    for (i = 0; i < d->nv; i++) if (d->v[i].scope == scope) {
        const DPlace *p = &d->v[i];
        Buf e = {0};
        eh_uleb(&D->b, p->param ? DA_PARAM : DA_VAR); dw_str(&D->b, p->name); dw_loc(&D->b, p->loc); dw_ref(D, dw_type(C, p->ty, p->ty->q));
        eh_b(&e, 0x91); eh_sleb(&e, p->off);
        eh_uleb(&D->b, e.n); buf_put(&D->b, e.p, e.n);
        free(e.p);
    }
    for (i = 0; i < d->nr; i++) if (d->r[i].up == scope) {
        for (j = 0; j < d->nv && d->v[j].scope != i + 1; j++) {}
        if (j == d->nv || d->r[i].to <= d->r[i].from) { dw_scope(C, d, i + 1); continue; }
        eh_uleb(&D->b, DA_BLOCK); dw_word(D, 8, d->global, 5, d->r[i].from); dw_num(&D->b, (uint64_t)(d->r[i].to - d->r[i].from), 8);
        dw_scope(C, d, i + 1);
        eh_b(&D->b, 0);
    }
}

static int dw_section(CC *C, Buf *b, const char *name) { /* b with the words of D->rel */
    struct Dwarf *D = C->dwarf;
    int i, g = eh_data(C, b, name, 1);
    for (i = 0; i < D->nrel; i++) {
        Global *G = &C->glob[g - 1];
        Reloc *r;
        GROW(G->rel, G->nrel, G->crel);
        r = &G->rel[G->nrel++];
        memset(r, 0, sizeof *r);
        r->off = D->rel[i].off; r->global = D->rel[i].glob - 1; r->add = D->rel[i].add; r->pc = D->rel[i].pc; r->size = r->pc == 4 ? 4 : 8;
    }
    D->nrel = 0;
    return g;
}

static void dw_write(CC *C, const char *file, const char *dir, int64_t size) { /* size: of the code */
    static const uint8_t lens[] = {0, 1, 1, 1, 1, 0, 0, 0, 1, 0, 0, 1};
    struct Dwarf *D = C->dwarf;
    Buf *b = &D->b;
    int i, j, first, lines, abbrev;
    int64_t at = 0;
    uint32_t loc = 1u << 20 | 1;
    if (!D->nfun) return;
    first = D->fun[0].global; /* the code begins with it */
    { /* lines */
        size_t head;
        dw_num(b, 0, 4); dw_num(b, 4, 2); dw_num(b, 0, 4);
        head = b->n;
        eh_b(b, 1); eh_b(b, 1); eh_b(b, 1); eh_b(b, -5); eh_b(b, 14); eh_b(b, 13);
        buf_put(b, (const char *)lens, sizeof lens);
        eh_b(b, 0);
        for (i = 0; i < D->nfile; i++) { dw_str(b, D->file[i]->name); eh_b(b, 0); eh_b(b, 0); eh_b(b, 0); }
        eh_b(b, 0);
        { uint32_t n = (uint32_t)(b->n - head); memcpy(b->p + 6, &n, 4); }
        eh_b(b, 0); eh_uleb(b, 9); eh_b(b, 2); dw_word(D, 8, first, 5, -D->fun[0].at);
        for (i = 0; i < D->nline; i++) {
            DLine l = D->line[i];
            int64_t step = l.at - at, more = (int64_t)(l.loc & 0xfffff) - (int64_t)(loc & 0xfffff);
            if (l.loc >> 20 != loc >> 20) { eh_b(b, 4); eh_uleb(b, l.loc >> 20); }
            if (more >= -5 && more < 9 && more + 5 + 14 * step + 13 <= 255) eh_b(b, (int)(more + 5 + 14 * step + 13));
            else { if (step) { eh_b(b, 2); eh_uleb(b, (uint64_t)step); } if (more) { eh_b(b, 3); eh_sleb(b, more); } eh_b(b, 1); }
            at = l.at; loc = l.loc;
        }
        eh_b(b, 2); eh_uleb(b, (uint64_t)(size - at)); eh_b(b, 0); eh_b(b, 1); eh_b(b, 1);
        { uint32_t n = (uint32_t)b->n - 4; memcpy(b->p, &n, 4); }
        lines = dw_section(C, b, ".debug_line");
    }
    for (i = 1; i < DA_END; i++) {
        const uint16_t *a = dw_abbrev[i];
        eh_uleb(b, (uint64_t)i); eh_uleb(b, a[0]); eh_b(b, a[1]);
        for (j = 2; a[j]; j += 2) { eh_uleb(b, a[j]); eh_uleb(b, a[j + 1]); }
        eh_b(b, 0); eh_b(b, 0);
    }
    eh_b(b, 0);
    abbrev = dw_section(C, b, ".debug_abbrev");

    dw_num(b, 0, 4); dw_num(b, 4, 2); dw_word(D, 4, abbrev, 4, 0); eh_b(b, 8);
    eh_uleb(b, DA_UNIT); dw_str(b, "rhea"); eh_b(b, C->cx ? 0x1a : 0xc); dw_str(b, file); dw_str(b, dir ? dir : ".");
    dw_word(D, 8, first, 5, -D->fun[0].at); dw_num(b, (uint64_t)size, 8); dw_word(D, 4, lines, 4, 0);
    if (!D->nty) { GROW(D->ty, D->nty, D->cty); memset(&D->ty[D->nty++], 0, sizeof *D->ty); } /* 0 is void */
    for (i = 0; i < D->nfun; i++) {
        DFun *d = &D->fun[i];
        int t = C->debug > 1 ? dw_type(C, d->s->ty->base, 0) : 0;
        eh_uleb(b, t ? DA_FUNC : DA_PROC); eh_b(b, !d->s->isstatic); dw_str(b, d->s->name->s); dw_loc(b, d->loc);
        if (t) dw_ref(D, t);
        dw_word(D, 8, d->global, 5, 0); dw_num(b, (uint64_t)d->size, 8);
        eh_uleb(b, 1); eh_b(b, 0x56); /* rbp */
        dw_scope(C, d, 0);
        eh_b(b, 0);
    }
    if (C->debug > 1) for (i = 0; i < C->nglob; i++) {
        Global *g = &C->glob[i];
        Sym *s = g->fn;
        if (!g->used || !g->def || g->isfunc || g->tls || g->label || !s || s->kind != SY_VAR || s->istls || !s->tok || !s->name || !s->name->s[0]) continue;
        C->loc = 0;
        dw_at(C, s->tok);
        if (!C->loc) continue;
        eh_uleb(b, DA_GLOBAL); eh_b(b, !s->isstatic); dw_str(b, s->name->s); dw_loc(b, C->loc); dw_ref(D, dw_type(C, s->ty, s->ty->q));
        eh_uleb(b, 9); eh_b(b, 3); dw_word(D, 8, i + 1, 5, 0);
    }
    for (i = 1; i < D->nty; i++) dw_put(C, i); /* which may add more */
    eh_b(b, 0);
    for (i = 0; i < D->nref; i++) memcpy(b->p + D->ref[i].off, &D->ty[D->ref[i].ty].at, 4);
    { uint32_t n = (uint32_t)b->n - 4; memcpy(b->p, &n, 4); }
    dw_section(C, b, ".debug_info");
}

static void dw_free(CC *C) {
    struct Dwarf *D = C->dwarf;
    if (!D) return;
    free(D->file); free(D->line); free(D->fun); free(D->ty); free(D->rel); free(D->ref); free(D->b.p);
    C->dwarf = NULL;
}
