/* Constant expressions. The syntax tree is carried out on memory of its own, also calls, loops and objects,
   so that everything that is constexpr works, and what a variable begins with can be put into the file. */

typedef struct CMem CMem;
typedef struct { int64_t off; CMem *mem; Sym *sym; int glob; int64_t add; } CRef; /* a pointer stored in memory: into mem, to the function or variable sym, or to the string glob - 1 */
struct CMem { char *p; int64_t size; CRef *ref; int nref, cref; int ro, alive; Sym *sym; };
typedef struct { int64_t i, hi; long double f; CMem *mem; Sym *sym; int glob; int isnull; } CVal; /* a pointer is one of mem, sym, glob, and i bytes; otherwise i or f */
typedef struct { Sym *s; CMem *m; } CVar;
typedef struct Eval { Cxx *X; jmp_buf j; CVar *v; int nv, cv, frame, depth; int64_t steps; CVal ret; CMem *retmem; Tok *tok; } Eval;

enum { EV_NEXT, EV_BREAK, EV_CONTINUE, EV_RETURN, EV_SEEK };

static CVal evx(Eval *E, Node *n);
static CVal ev_complex(Eval *E, Node *n);
static CVal ev_lval(Eval *E, Node *n);
static int ev_stmt(Eval *E, Node *n, Node **seek);

static _Noreturn void ev_no(Eval *E, Node *n) { if (n && n->tok) E->tok = n->tok; longjmp(E->j, 1); }
static void ev_step(Eval *E, Node *n) { if (++E->steps > 20000000) ev_no(E, n); }

static CMem *cm_new(Eval *E, Node *n, int64_t size) {
    CMem *m = NEW(E->X->C, CMem);
    if (size < 0 || size > 1 << 28) ev_no(E, n);
    m->p = cc_alloc(E->X->C, (size_t)size + 1);
    m->size = size;
    m->alive = 1;
    return m;
}
static CMem *ev_find(Eval *E, Sym *s) { int i; while (s->fwd && s->fwd != s) s = s->fwd; for (i = E->nv - 1; i >= E->frame; i--) if (E->v[i].s == s) return E->v[i].m; return NULL; }
static void ev_bind(Eval *E, Sym *s, CMem *m) {
    if (E->nv == E->cv) { CVar *v = cc_alloc(E->X->C, (size_t)(E->cv = E->cv * 2 + 32) * sizeof *v); if (E->nv) memcpy(v, E->v, (size_t)E->nv * sizeof *v); E->v = v; }
    E->v[E->nv].s = s;
    E->v[E->nv++].m = m;
}

/* ---- memory ---- */

static void cm_drop(CMem *m, int64_t off, int64_t size) { int i; for (i = 0; i < m->nref; i++) if (m->ref[i].off + 8 > off && m->ref[i].off < off + size) m->ref[i--] = m->ref[--m->nref]; }
static void cm_ref(Eval *E, CMem *m, int64_t off, const CVal *v) {
    CRef *r;
    if (m->nref == m->cref) { CRef *q = cc_alloc(E->X->C, (size_t)(m->cref = m->cref * 2 + 4) * sizeof *q); if (m->nref) memcpy(q, m->ref, (size_t)m->nref * sizeof *q); m->ref = q; }
    r = &m->ref[m->nref++];
    r->off = off; r->mem = v->mem; r->sym = v->sym; r->glob = v->glob; r->add = v->i;
}
static void cm_copy(Eval *E, CMem *d, int64_t to, CMem *s, int64_t from, int64_t size) {
    int i, n = s->nref;
    CRef *r = s->ref;
    char *tmp = cc_alloc(E->X->C, (size_t)size + 1);
    CRef *keep = cc_alloc(E->X->C, (size_t)(n + 1) * sizeof *keep);
    int k = 0;
    memcpy(tmp, s->p + from, (size_t)size);
    for (i = 0; i < n; i++) if (r[i].off >= from && r[i].off + 8 <= from + size) keep[k++] = r[i];
    cm_drop(d, to, size);
    memcpy(d->p + to, tmp, (size_t)size);
    for (i = 0; i < k; i++) { CVal v; memset(&v, 0, sizeof v); v.mem = keep[i].mem; v.sym = keep[i].sym; v.glob = keep[i].glob; v.i = keep[i].add; cm_ref(E, d, to + keep[i].off - from, &v); }
}

static CMem *ev_static(Eval *E, Node *n, Sym *s); /* the memory of a constant variable outside of the calls */

static CMem *ev_mem(Eval *E, Node *n, CVal *l, int64_t size, int write) { /* checks an access */
    CMem *m = l->mem;
    if (!m && l->glob) { /* a string */
        Global *g = &E->X->C->glob[l->glob - 1];
        if (write) ev_no(E, n);
        m = NEW(E->X->C, CMem);
        m->p = g->data; m->size = g->size; m->alive = m->ro = 1;
    }
    if (!m && l->sym && l->sym->kind == SY_VAR) { m = ev_static(E, n, l->sym); if (write) ev_no(E, n); }
    if (!m || !m->alive || l->i < 0 || l->i + size > m->size || (write && m->ro)) ev_no(E, n);
    return m;
}

static CVal ev_load(Eval *E, Node *n, CVal l, Type *ty, int bits, int pos) {
    CC *C = E->X->C;
    CVal v;
    int64_t size = ty_size(C, n->tok, ty);
    CMem *m = ev_mem(E, n, &l, size, 0);
    const char *p = m->p + l.i;
    int i;
    memset(&v, 0, sizeof v);
    if (ty->kind == PTR || ty->kind == LONG || ty->kind == ULONG) for (i = 0; i < m->nref; i++) if (m->ref[i].off == l.i) { v.mem = m->ref[i].mem; v.sym = m->ref[i].sym; v.glob = m->ref[i].glob; v.i = m->ref[i].add; return v; }
    switch (ty->kind) {
    case FLOAT: { float f; memcpy(&f, p, 4); v.f = f; return v; }
    case DOUBLE: { double f; memcpy(&f, p, 8); v.f = f; return v; }
    case LDBL: memcpy(&v.f, p, 10); return v;
    case INT128: case UINT128: memcpy(&v.i, p, 8); memcpy(&v.hi, p + 8, 8); return v;
    case PTR: memcpy(&v.i, p, 8); return v;
    }
    if (!ty_isint(ty)) ev_no(E, n);
    memcpy(&v.i, p, (size_t)size);
    if (bits) { uint64_t u = (uint64_t)v.i << (64 - pos - bits); v.i = ty_isuns(ty->kind) ? (int64_t)(u >> (64 - bits)) : (int64_t)u >> (64 - bits); }
    else v.i = wrap(ty->kind, v.i);
    v.hi = v.i < 0 && !ty_isuns(ty->kind) ? -1 : 0;
    return v;
}

static void ev_store(Eval *E, Node *n, CVal l, Type *ty, int bits, int pos, CVal v) {
    CC *C = E->X->C;
    int64_t size = ty_size(C, n->tok, ty);
    CMem *m = ev_mem(E, n, &l, size, 1);
    char *p = m->p + l.i;
    if (!bits) cm_drop(m, l.i, size);
    switch (ty->kind) {
    case FLOAT: { float f = (float)v.f; memcpy(p, &f, 4); return; }
    case DOUBLE: { double f = (double)v.f; memcpy(p, &f, 8); return; }
    case LDBL: memcpy(p, &v.f, 10); return;
    case INT128: case UINT128: memcpy(p, &v.i, 8); memcpy(p + 8, &v.hi, 8); return;
    }
    if (ty->kind != PTR && !ty_isint(ty)) ev_no(E, n);
    if (v.mem || v.sym || v.glob) { if (size != 8 || bits) ev_no(E, n); cm_ref(E, m, l.i, &v); memset(p, 0, 8); return; }
    if (bits) { uint64_t old = 0, mask = (bits == 64 ? ~(uint64_t)0 : ((uint64_t)1 << bits) - 1) << pos; memcpy(&old, p, (size_t)size); old = (old & ~mask) | ((uint64_t)v.i << pos & mask); memcpy(p, &old, (size_t)size); return; }
    memcpy(p, &v.i, (size_t)size);
}

/* ---- expressions ---- */

static Node *ev_node(Eval *E, Node *n, CVal v, Type *ty) { /* a number as a node, for the functions of type.c */
    CC *C = E->X->C;
    Node *k;
    if (v.mem || v.sym || v.glob) ev_no(E, n);
    if (ty_isflo(ty)) return nd_flo(C, n->tok, ty, v.f);
    k = nd_new(C, N_ICONST, n->tok, ty->kind == PTR ? C->base[ULONG] : ty, NULL, NULL);
    k->i = v.i; k->hi = v.hi;
    return k;
}
static CVal ev_num(Eval *E, Node *n, Node *k) { CVal v; memset(&v, 0, sizeof v); if (!k || !nd_isconst(k)) ev_no(E, n); v.i = k->i; v.hi = k->hi; v.f = k->f; return v; }

static int ev_truth(Eval *E, Node *n) {
    CVal v = evx(E, n);
    if (v.mem || v.sym || v.glob) return 1;
    if (ty_isflo(n->ty)) return v.f != 0;
    return v.i != 0 || (ty_is128(n->ty) && v.hi != 0);
}

static CVal ev_conv(Eval *E, Node *n, CVal v, Type *from, Type *to) {
    CC *C = E->X->C;
    if (v.mem || v.sym || v.glob) {
        if (to->kind == PTR || to->kind == LONG || to->kind == ULONG) return v;
        if (to->kind == BOOL) { memset(&v, 0, sizeof v); v.i = 1; return v; }
        ev_no(E, n);
    }
    if (from->kind == to->kind) return v;
    if (to->kind == PTR || from->kind == PTR) { if (!ty_isint(to) && to->kind != PTR) ev_no(E, n); if (to->kind != PTR) v.i = wrap(to->kind, v.i); return v; }
    if (!ty_isarith(from) || !ty_isarith(to) || from->kind == CPLX || to->kind == CPLX) ev_no(E, n);
    return ev_num(E, n, nd_cast(C, n->tok, ev_node(E, n, v, from), to->cx || to->q ? C->base[to->kind] : to));
}

static CVal ev_arith(Eval *E, Node *n, int op, CVal a, CVal b, Type *ty, Type *res) { /* ty: of both operands */
    CC *C = E->X->C;
    Node *x, *y, *r;
    if (a.mem || a.sym || a.glob || b.mem || b.sym || b.glob) { /* pointers as numbers can only be compared */
        CVal v;
        int same = a.mem == b.mem && a.sym == b.sym && a.glob == b.glob;
        memset(&v, 0, sizeof v);
        if (op == O_EQ || op == O_NE) { v.i = (same && a.i == b.i) == (op == O_EQ); return v; }
        if (ISCMP(op) && same) { v.i = op == O_LT ? a.i < b.i : op == O_LE ? a.i <= b.i : op == O_GT ? a.i > b.i : a.i >= b.i; return v; }
        if ((op == O_ADD || op == O_SUB) && !(b.mem || b.sym || b.glob)) { a.i = op == O_ADD ? a.i + b.i : a.i - b.i; return a; }
        ev_no(E, n);
    }
    if (ty->cx || ty->q) ty = C->base[ty->kind];
    if (res->cx || res->q) res = C->base[res->kind];
    if ((op == O_DIV || op == O_REM) && ty_isint(ty) && !b.i && !(ty_is128(ty) && b.hi)) ev_no(E, n);
    if ((op == O_SHL || op == O_SHR) && (b.i < 0 || b.i >= ty_bits(ty))) ev_no(E, n);
    x = ev_node(E, n, a, ty);
    y = ev_node(E, n, b, op == O_SHL || op == O_SHR ? C->base[INT] : ty);
    r = nd_bin(C, n->tok, op, x, y);
    if (!nd_isconst(r)) ev_no(E, n);
    return ev_num(E, n, nd_cast(C, n->tok, r, res));
}

static CVal ev_at(CMem *m, int64_t off) { CVal v; memset(&v, 0, sizeof v); v.mem = m; v.i = off; return v; }

static void ev_init(Eval *E, Sym *s, CMem *m, Node *n) { /* C's initial values */
    Init *i;
    for (i = s->init; i; i = i->next) {
        if (i->ty->kind == STRUCT || i->ty->kind == ARRAY) { CVal v = ev_lval(E, i->n); cm_copy(E, m, i->off, ev_mem(E, n, &v, ty_size(E->X->C, n->tok, i->ty), 0), v.i, ty_size(E->X->C, n->tok, i->ty)); }
        else ev_store(E, n, ev_at(m, i->off), i->ty, i->bits, i->pos, evx(E, i->n));
    }
}

static CVal ev_call(Eval *E, Node *n) {
    Cxx *X = E->X;
    Sym *fn = n->sym, *p;
    Node *a;
    CVar *arg;
    int na = 0, frame, nv, code;
    CVal v, ret;
    CMem *retmem;
    ev_step(E, n);
    if (fn && fn->name && !strncmp(fn->name->s, "__rh_", 5) && (strstr(fn->name->s, "div128") || strstr(fn->name->s, "rem128"))) { CVal w; v = evx(E, n->a); w = evx(E, n->a->next); return ev_arith(E, n, fn->name->s[5] == 'd' || fn->name->s[6] == 'd' ? O_DIV : O_REM, v, w, n->a->ty, n->ty); }
    if (fn && n->ty->kind == CPLX && fn->name && (!strncmp(fn->name->s, "__rh_cmul", 9) || !strncmp(fn->name->s, "__rh_cdiv", 9))) return ev_complex(E, n);
    if (!fn) { v = evx(E, n->b); fn = v.sym; if (!fn || fn->kind != SY_FUNC || v.i) ev_no(E, n); }
    if (!fn->body) { /* it may not have been read yet */
        int i;
        const char *s = fn->asmname ? fn->asmname : fn->name->s;
        for (i = 0; i < X->ntodo; i++) if (X->todo[i]->sym == fn && !X->todo[i]->defined && !X->todo[i]->busy) { Decl *f = X->todo[i]; Soft *soft = X->soft; if (!f->body && !f->inherited) cx_defineinst(X, f); if (f->body || FN_MADEUP(f)) { X->soft = NULL; X->C->soft = NULL; cx_funcbody(X, f); X->soft = soft; X->C->soft = soft ? &soft->j : NULL; } break; }
        if (!fn->body && n->x && !((Decl *)n->x)->defined && !((Decl *)n->x)->busy) { Decl *f = n->x; if (!f->body && !f->inherited) cx_defineinst(X, f); if (f->body || FN_MADEUP(f)) { Soft *soft = X->soft; X->soft = NULL; X->C->soft = NULL; cx_funcbody(X, f); X->soft = soft; X->C->soft = soft ? &soft->j : NULL; } }
        if (!fn->body && (fn->externc_ || fn->asmname) && n->a && !n->a->next && !strcmp(s, "strlen")) { CMem *m; int64_t k; v = evx(E, n->a); m = ev_mem(E, n, &v, 1, 0); for (k = v.i; k < m->size && m->p[k]; k++) {} if (k == m->size) ev_no(E, n); k -= v.i; memset(&v, 0, sizeof v); v.i = k; return v; }
        if (!fn->body) ev_no(E, n);
    }
    if (E->depth > 500) ev_no(E, n);
    for (a = n->a; a; a = a->next) na++;
    arg = cc_alloc(X->C, (size_t)(na + 1) * sizeof *arg);
    for (a = n->a, p = fn->params, na = 0; a && p; a = a->next, p = p->next, na++) {
        arg[na].s = p;
        arg[na].m = cm_new(E, n, ty_size(X->C, n->tok, p->ty));
        if (p->ty->kind == STRUCT || p->ty->kind == CPLX) { v = ev_lval(E, a); cm_copy(E, arg[na].m, 0, ev_mem(E, a, &v, arg[na].m->size, 0), v.i, arg[na].m->size); }
        else ev_store(E, a, ev_at(arg[na].m, 0), p->ty, 0, 0, evx(E, a));
    }
    if (p || (a && !fn->ty->variadic)) ev_no(E, n);
    for (; a; a = a->next) if (a->ty->kind == STRUCT || a->ty->kind == CPLX) ev_lval(E, a); else evx(E, a); /* for '...' */
    frame = E->frame; nv = E->nv; ret = E->ret; retmem = E->retmem;
    E->frame = E->nv;
    for (code = 0; code < na; code++) ev_bind(E, arg[code].s, arg[code].m);
    memset(&E->ret, 0, sizeof E->ret);
    E->retmem = fn->ty->base->kind == STRUCT || fn->ty->base->kind == CPLX ? cm_new(E, n, ty_size(X->C, n->tok, fn->ty->base)) : NULL;
    E->depth++;
    code = ev_stmt(E, fn->body, NULL);
    E->depth--;
    if (code != EV_RETURN && fn->ty->base->kind != VOID) ev_no(E, n);
    v = E->ret;
    if (E->retmem) v = ev_at(E->retmem, 0);
    { int i; for (i = E->frame; i < E->nv; i++) E->v[i].m->alive = 0; } /* pointers to them are no longer good */
    if (E->retmem) E->retmem->alive = 1;
    E->frame = frame; E->nv = nv; E->ret = ret; E->retmem = retmem;
    return v;
}

static CVal ev_obj(Eval *E, Node *n) { /* N_OBJ, N_COMPLIT, N_ZERO: where the object is */
    CC *C = E->X->C;
    CMem *m;
    Sym *s = n->sym;
    if (n->op == N_ZERO) return ev_at(cm_new(E, n, ty_size(C, n->tok, n->ty)), 0);
    m = cm_new(E, n, ty_size(C, n->tok, s->ty));
    if (n->op == N_OBJ) {
        CVal at;
        while (s->fwd && s->fwd != s) s = s->fwd;
        if (n->b) { at = evx(E, n->b); if (!at.mem) ev_no(E, n); if (at.i || at.mem->size != m->size) { /* a part of another object: made here, then copied */ ev_bind(E, s, m); evx(E, n->a); cm_copy(E, at.mem, at.i, m, 0, m->size); return at; } m = at.mem; }
        ev_bind(E, s, m);
        if (n->a) evx(E, n->a);
        return ev_at(m, 0);
    }
    ev_bind(E, s, m);
    ev_init(E, s, m, n);
    return ev_at(m, 0);
}

static CVal ev_lval(Eval *E, Node *n) { /* where it is */
    CVal v;
    ev_step(E, n);
    switch (n->op) {
    case N_VAR: {
        Sym *s = n->sym;
        CMem *m = ev_find(E, s);
        if (m) return ev_at(m, 0);
        memset(&v, 0, sizeof v);
        if (s->isglobal) { v.sym = s; return v; }
        if (s->isparam || (s->cxd && !((Decl *)s->cxd)->val)) { v.sym = s; return v; } /* its value is not known, but perhaps nobody asks */
        m = ev_static(E, n, s);
        return ev_at(m, 0);
    }
    case N_STR: memset(&v, 0, sizeof v); v.glob = (int)n->i + 1; return v;
    case N_DEREF: v = evx(E, n->a); if (!v.mem && !v.sym && !v.glob) ev_no(E, n); return v;
    case N_MEMBER: v = ev_lval(E, n->a); v.i += n->i; return v;
    case N_COMMA: evx(E, n->a); return ev_lval(E, n->b);
    case N_COND: return ev_truth(E, n->c) ? ev_lval(E, n->a) : ev_lval(E, n->b);
    case N_CLEAN: return ev_lval(E, n->a);
    case N_OBJ: case N_COMPLIT: case N_ZERO: return ev_obj(E, n);
    case N_CALL: if (n->ty->kind == STRUCT) return ev_call(E, n); break;
    case N_FUNC: memset(&v, 0, sizeof v); v.sym = n->sym; return v;
    case N_ASSIGN: evx(E, n); return ev_lval(E, n->a);
    }
    if (n->ty->kind == CPLX) return evx(E, n);
    ev_no(E, n);
}

static Type *ev_memty(Node *n) { return n->cty && n->op != N_ASGOP && n->op != N_CALL ? n->cty : n->ty; }

/* Complex numbers are places like structures; the functions of type.c calculate with them. */
static Node *ev_cnode(Eval *E, Node *n, CVal v, Type *ty) {
    Type *e = ty->base;
    CVal w = v;
    if (ty->kind != CPLX) return ev_node(E, n, v, ty);
    w.i += ty_size(E->X->C, n->tok, e);
    return nd_cplx(E->X->C, n->tok, e, ev_node(E, n, ev_load(E, n, v, e, 0, 0), e), ev_node(E, n, ev_load(E, n, w, e, 0, 0), e));
}
static CVal ev_cput(Eval *E, Node *n, Node *r) {
    CVal v;
    int64_t half;
    if (r->ty->kind != CPLX) return ev_num(E, n, r);
    if (r->op != N_CPLX) ev_no(E, n);
    half = ty_size(E->X->C, n->tok, r->ty->base);
    v = ev_at(cm_new(E, n, half * 2), 0);
    ev_store(E, n, v, r->ty->base, 0, 0, ev_num(E, n, r->a));
    v.i = half;
    ev_store(E, n, v, r->ty->base, 0, 0, ev_num(E, n, r->b));
    v.i = 0;
    return v;
}
static CVal ev_complex(Eval *E, Node *n) {
    CC *C = E->X->C;
    CVal v, w;
    switch (n->op) {
    case N_CPLX: v = evx(E, n->a); w = evx(E, n->b); return ev_cput(E, n, nd_cplx(C, n->tok, n->ty->base, ev_node(E, n, v, n->ty->base), ev_node(E, n, w, n->ty->base)));
    case N_CAST: v = evx(E, n->a); return ev_cput(E, n, nd_cast(C, n->tok, ev_cnode(E, n, v, n->a->ty), n->ty));
    case N_UN: v = evx(E, n->a); return ev_cput(E, n, nd_un(C, n->tok, n->sub, ev_cnode(E, n, v, n->a->ty)));
    case N_BIN: v = evx(E, n->a); w = evx(E, n->b); return ev_cput(E, n, nd_bin(C, n->tok, n->sub, ev_cnode(E, n, v, n->a->ty), ev_cnode(E, n, w, n->b->ty)));
    case N_CALL: v = evx(E, n->a); w = evx(E, n->a->next); return ev_cput(E, n, nd_bin(C, n->tok, n->sym->name->s[6] == 'm' ? O_MUL : O_DIV, ev_cnode(E, n, v, n->a->ty), ev_cnode(E, n, w, n->a->next->ty)));
    }
    ev_no(E, n);
}

static int ev_known(const Eval *E, Node *n) { /* can this be calculated here? */
    Eval in = *E;
    volatile int r = 0;
    if (!setjmp(in.j)) { const CVal w = evx(&in, n); r = !w.mem && !w.sym && !w.glob; }
    return r;
}

static CVal evx(Eval *E, Node *n) {
    CC *C = E->X->C;
    CVal v, w;
    int k;
    ev_step(E, n);
    memset(&v, 0, sizeof v);
    switch (n->op) {
    case N_ICONST: v.i = n->i; v.hi = n->hi; return v;
    case N_FCONST: v.f = n->f; return v;
    case N_VAR: case N_DEREF: case N_MEMBER: case N_COMPLIT: case N_OBJ: case N_STR:
        v = ev_lval(E, n);
        if (n->ty->kind == STRUCT || n->ty->kind == ARRAY || n->ty->kind == CPLX) return v;
        return ev_load(E, n, v, ev_memty(n), n->op == N_MEMBER ? n->bits : 0, n->pos);
    case N_ZERO: return ev_obj(E, n);
    case N_CONSTP: v.i = n->a ? ev_known(E, n->a) : 1; return v;
    case N_FUNC: v.sym = n->sym; return v;
    case N_ADDR: case N_DECAY: return ev_lval(E, n->a);
    case N_CLEAN: v = evx(E, n->a); { Node *d; for (d = n->c; d; d = d->next) if (d->sym->dtor && ev_find(E, d->sym)) evx(E, d->sym->dtor); } return v;
    case N_CPLX: return ev_complex(E, n);
    case N_SWZ: if (n->a->ty->kind != CPLX) ev_no(E, n); v = evx(E, n->a); v.i += n->swz[0] * ty_size(C, n->tok, n->ty); return ev_load(E, n, v, n->ty, 0, 0);
    case N_CAST:
        if (n->ty->kind == CPLX || (n->a->ty->kind == CPLX && n->ty->kind != VOID)) return ev_complex(E, n);
        if (n->ty->kind == VOID) { if (n->a->ty->kind == STRUCT) ev_lval(E, n->a); else evx(E, n->a); return v; }
        return ev_conv(E, n, evx(E, n->a), n->a->ty, n->ty);
    case N_COMMA: if (n->a->ty->kind == STRUCT) ev_lval(E, n->a); else evx(E, n->a); return evx(E, n->b);
    case N_COND: return ev_truth(E, n->c) ? evx(E, n->a) : evx(E, n->b);
    case N_LNOT: v.i = !ev_truth(E, n->a); return v;
    case N_LAND: v.i = ev_truth(E, n->a) && ev_truth(E, n->b); return v;
    case N_LOR: v.i = ev_truth(E, n->a) || ev_truth(E, n->b); return v;
    case N_BIN: if (n->a->ty->kind == CPLX || n->b->ty->kind == CPLX) return ev_complex(E, n); v = evx(E, n->a); w = evx(E, n->b); return ev_arith(E, n, n->sub, v, w, n->a->ty, n->ty);
    case N_UN: if (n->a->ty->kind == CPLX) return ev_complex(E, n); v = evx(E, n->a); if (!nd_isconst(ev_node(E, n, v, n->ty))) ev_no(E, n); return ev_num(E, n, nd_un(C, n->tok, n->sub, ev_node(E, n, v, C->base[n->ty->kind])));
    case N_PADD: v = evx(E, n->a); w = evx(E, n->b); if (w.mem || w.sym || w.glob) ev_no(E, n); v.i += w.i * n->i; return v;
    case N_PDIFF: v = evx(E, n->a); w = evx(E, n->b); if (v.mem != w.mem || v.sym != w.sym || v.glob != w.glob) ev_no(E, n); v.i = (v.i - w.i) / (n->i ? n->i : 1); v.mem = NULL; v.sym = NULL; v.glob = 0; return v;
    case N_ASSIGN:
        if (n->ty->kind == STRUCT || n->ty->kind == ARRAY || n->ty->kind == CPLX) {
            int64_t size = ty_size(C, n->tok, n->ty);
            w = ev_lval(E, n->b);
            v = ev_lval(E, n->a);
            cm_copy(E, ev_mem(E, n, &v, size, 1), v.i, ev_mem(E, n, &w, size, 0), w.i, size);
            return v;
        }
        w = evx(E, n->b);
        v = ev_lval(E, n->a);
        ev_store(E, n, v, ev_memty(n->a), n->a->op == N_MEMBER ? n->a->bits : 0, n->a->pos, w);
        return w;
    case N_ASGOP: {
        int bits = n->a->op == N_MEMBER ? n->a->bits : 0;
        CVal l = ev_lval(E, n->a);
        v = ev_load(E, n, l, ev_memty(n->a), bits, n->a->pos);
        w = evx(E, n->b);
        if (n->a->ty->kind == PTR) v.i += w.i * n->i;
        else { v = ev_conv(E, n, v, n->a->ty, n->cty); v = ev_conv(E, n, ev_arith(E, n, n->sub, v, w, n->cty, n->cty), n->cty, n->a->ty); }
        ev_store(E, n, l, ev_memty(n->a), bits, n->a->pos, v);
        return v;
    }
    case N_INCDEC: {
        int bits = n->a->op == N_MEMBER ? n->a->bits : 0;
        CVal l = ev_lval(E, n->a);
        v = w = ev_load(E, n, l, ev_memty(n->a), bits, n->a->pos);
        if (ty_isflo(n->ty)) w.f += n->sub == O_SUB ? -1 : 1; else w.i += n->sub == O_SUB ? -n->i : n->i;
        if (ty_isint(n->ty)) w.i = wrap(n->ty->kind, w.i);
        ev_store(E, n, l, ev_memty(n->a), bits, n->a->pos, w);
        return v;
    }
    case N_CALL: return ev_call(E, n);
    case N_BLOCK: if (ev_stmt(E, n->a, NULL) != EV_NEXT) ev_no(E, n); return n->b ? evx(E, n->b) : v;
    case N_BITS: { CMem *m = cm_new(E, n, 16); k = (int)ty_size(C, n->tok, n->ty); if (n->ty->kind == VEC || n->a->ty->kind == VEC || k > 8) ev_no(E, n); ev_store(E, n, ev_at(m, 0), n->a->ty, 0, 0, evx(E, n->a)); return ev_load(E, n, ev_at(m, 0), n->ty, 0, 0); }
    }
    ev_no(E, n);
}

/* ---- statements ---- */

static int ev_has(const Node *n, const Node *c) { /* is the label c in these statements? */
    for (; n; n = n->next) {
        if (n == c) return 1;
        if (n->op == S_BLOCK || n->op == S_CASE ? ev_has(n->a, c) : n->op == S_IF ? ev_has(n->b, c) || ev_has(n->c, c) : (n->op == S_LOOP || n->op == S_SWITCH) && ev_has(n->b, c)) return 1;
    }
    return 0;
}
static int ev_stmt(Eval *E, Node *n, Node **seek) { /* seek: skips to this case of a switch */
    int c;
    for (; n; n = n->next) {
        if (seek && *seek && n->op != S_CASE && n->op != S_BLOCK) { if (n->op == S_IF && (ev_has(n->b, *seek) || ev_has(n->c, *seek))) { c = ev_stmt(E, ev_has(n->b, *seek) ? n->b : n->c, seek); if (c != EV_NEXT) return c; } else if (n->op == S_LOOP && ev_has(n->b, *seek)) ev_no(E, n); continue; }
        ev_step(E, n);
        switch (n->op) {
        case S_EXPR: if (n->a->ty->kind == STRUCT) ev_lval(E, n->a); else evx(E, n->a); break;
        case S_BLOCK:
            c = ev_stmt(E, n->a, seek);
            if (n->label == 3 && c == EV_RETURN) c = EV_NEXT; /* the body of a destructor */
            if (c != EV_NEXT) return c;
            break;
        case S_DECL: {
            CMem *m;
            if (n->label == 2 || n->sym->access) break;
            if (n->sym->isglobal || n->sym->isvla) ev_no(E, n);
            m = cm_new(E, n, ty_size(E->X->C, n->tok, n->sym->ty));
            ev_bind(E, n->sym, m);
            if (n->sym->hasinit) ev_init(E, n->sym, m, n);
            break;
        }
        case S_IF: c = ev_stmt(E, ev_truth(E, n->a) ? n->b : n->c, NULL); if (c != EV_NEXT) return c; break;
        case S_LOOP:
            if (n->d && (c = ev_stmt(E, n->d, NULL)) != EV_NEXT) return c;
            for (;;) {
                if (!n->post && n->a && !ev_truth(E, n->a)) break;
                c = ev_stmt(E, n->b, NULL);
                if (c == EV_RETURN) return c;
                if (c == EV_BREAK) break;
                if (n->c) evx(E, n->c);
                if (n->post && n->a && !ev_truth(E, n->a)) break;
            }
            break;
        case S_SWITCH: {
            CVal v = evx(E, n->a);
            Node *p, *to = n->d;
            for (p = n->c; p; p = p->b) if (ty_isuns(n->a->ty->kind) ? (uint64_t)v.i >= (uint64_t)p->i && (uint64_t)v.i <= (uint64_t)p->hi : v.i >= p->i && v.i <= p->hi) to = p;
            if (!to) break;
            c = ev_stmt(E, n->b, &to);
            if (c == EV_RETURN || c == EV_CONTINUE) return c;
            break;
        }
        case S_CASE:
            if (seek && *seek == n) *seek = NULL;
            c = ev_stmt(E, n->a, seek);
            if (c != EV_NEXT) return c;
            break;
        case S_BREAK: return EV_BREAK;
        case S_CONTINUE: return EV_CONTINUE;
        case S_RETURN:
            if (n->a) {
                if (E->retmem) { CVal v = ev_lval(E, n->a); cm_copy(E, E->retmem, 0, ev_mem(E, n, &v, E->retmem->size, 0), v.i, E->retmem->size); }
                else E->ret = evx(E, n->a);
            }
            return EV_RETURN;
        default: ev_no(E, n);
        }
    }
    return EV_NEXT;
}

/* ---- from outside ---- */

static CMem *ev_static(Eval *E, Node *n, Sym *s) { /* a constant that was declared before */
    Decl *d = s->cxd;
    CMem *m;
    Eval in;
    if (!d || !d->val || !(d->isconstexpr || d->ty->q & Q_CONST || ISREF(d->ty)) || d->busy) ev_no(E, n);
    if (d->cmem) return d->cmem;
    in = *E;
    in.nv = in.cv = in.frame = 0; in.v = NULL;
    if (setjmp(in.j)) { d->busy = 0; ev_no(E, n); }
    d->busy = 1;
    m = cm_new(&in, n, ty_size(E->X->C, n->tok, s->ty));
    m->sym = s;
    if (s->ty->kind == STRUCT || s->ty->kind == ARRAY || (s->ty->kind == CPLX && d->val->op != N_ASSIGN)) {
        ev_bind(&in, s, m);
        if (d->val->op == N_CAST || d->val->op == N_COMMA || d->val->op == N_ASSIGN || d->val->op == N_CLEAN) evx(&in, d->val);
        else { CVal v = ev_lval(&in, d->val); cm_copy(&in, m, 0, ev_mem(&in, n, &v, m->size, 0), v.i, m->size); }
    } else ev_store(&in, n, ev_at(m, 0), s->ty, 0, 0, evx(&in, d->val));
    d->busy = 0;
    m->ro = 1;
    E->steps = in.steps;
    if (!s->isglobal || d->isconstexpr || d->ty->q & Q_CONST) d->cmem = m;
    return m;
}

static int cx_eval(Cxx *X, Node *n, CVal *v) {
    Eval E;
    memset(&E, 0, sizeof E);
    E.X = X;
    if (nd_isconst(n)) { memset(v, 0, sizeof *v); v->i = n->i; v->hi = n->hi; v->f = n->f; return 1; }
    if (setjmp(E.j)) return 0;
    *v = evx(&E, n);
    return 1;
}

static int cx_isconst(Cxx *X, Node *n) {
    CVal v;
    if (n->op == X_SET || n->op == X_LIST || ISCLASS(n->ty)) return 0;
    n = cx_rval(X, n);
    if (!cx_eval(X, n, &v)) return 0;
    return n->ty->kind == CPLX ? 1 : n->ty->kind == PTR ? v.mem ? v.mem->sym && v.mem->sym->isglobal && !v.mem->sym->istls : !v.sym || v.sym->kind == SY_FUNC || (v.sym->isglobal && !v.sym->istls) : !v.mem && !v.sym && !v.glob; /* addresses: only of what stays where it is */
}

static int64_t cx_constval(Cxx *X, Tok *t, Node *n, Type *ty) { /* ty: what it is converted to, or NULL */
    XC;
    CVal v;
    if (n->op != X_SET && n->op != X_LIST && ISCLASS(n->ty)) n = ty ? cx_convflags(X, t, n, ty, "constant", ty->kind == BOOL ? CF_EXPLICIT : 0) : cx_operand(X, t, n, NULL);
    else if (ty && n->op == X_LIST) n = cx_convert(X, t, n, ty, "constant");
    if (n->op == X_SET) cc_error(C, t, "this is not a constant");
    n = cx_rval(X, n);
    if (!ty_isint(n->ty) && n->ty->cx != XT_MPTR) { if (ty && ty->kind == BOOL && n->ty->kind != VOID) n = cx_cast1(X, t, n, ty); else cc_error(C, t, "'%s' is not an integer", xt_str(X, n->ty)); }
    if (!cx_eval(X, n, &v) || v.mem || v.sym || v.glob) cc_error(C, t, "this is not a constant");
    return ty && ty_isint(ty) ? wrap(ty->kind, v.i) : v.i;
}

static int cm_toglob(Cxx *X, CMem *m, int g, int depth) { /* the bytes and addresses of m as the data of a global; 0 if some address has no place in the file */
    XC;
    int i;
    memcpy(C->glob[g - 1].data, m->p, (size_t)(m->size < C->glob[g - 1].size ? m->size : C->glob[g - 1].size));
    for (i = 0; i < m->nref; i++) {
        CRef *r = &m->ref[i];
        Val v;
        memset(&v, 0, sizeof v);
        v.kind = PTR;
        v.i = r->add;
        if ((r->sym && r->sym->istls) || (r->mem && r->mem->sym && r->mem->sym->istls)) return 0; /* each thread has another */
        if (r->glob) v.global = r->glob;
        else if (r->sym) { if (r->sym->kind == SY_FUNC || r->sym->isglobal) v.global = ph_global(C, r->sym); else return 0; }
        else if (r->mem && r->mem->sym && r->mem->sym->isglobal) v.global = ph_global(C, r->mem->sym);
        else if (r->mem && r->mem->alive && depth < 8) { /* a temporary object, such as the array of an initializer_list: it gets a place of its own */
            if (!r->mem->sym) {
                Sym *s = sym_new(C, SY_VAR, NULL, C->base[CHAR]);
                char name[32];
                s->isglobal = s->isstatic = 1;
                snprintf(name, sizeof name, ".Ltmp%d", ++X->nstat);
                s->asmname = cc_strn(C, name, strlen(name));
                r->mem->sym = s;
                s->global = glob_new(C, r->mem->size ? r->mem->size : 1, 16);
                C->glob[s->global - 1].name = s->asmname; C->glob[s->global - 1].fn = s; C->glob[s->global - 1].def = C->glob[s->global - 1].isstatic = 1;
                if (!cm_toglob(X, r->mem, s->global, depth + 1)) return 0;
            }
            v.global = r->mem->sym->global;
        } else return 0;
        gl_store(C, g, r->off, &v);
    }
    return 1;
}

/* What a variable outside of functions begins with: 1 if n, which makes it, is constant. s has its global already. */
static int cx_constdata(Cxx *X, Sym *s, Node *n, int isvalue) { /* isvalue: n is the value, not what makes the object s */
    XC;
    Eval E;
    CMem *m;
    memset(&E, 0, sizeof E);
    E.X = X;
    E.steps = 10000000;
    if (setjmp(E.j)) return 0;
    m = cm_new(&E, n, ty_size(C, s->tok, s->ty));
    m->sym = s;
    ev_bind(&E, s, m);
    if (!isvalue) evx(&E, n);
    else if (s->ty->kind == STRUCT || s->ty->kind == CPLX) { CVal v = ev_lval(&E, n); cm_copy(&E, m, 0, ev_mem(&E, n, &v, m->size, 0), v.i, m->size); }
    else ev_store(&E, n, ev_at(m, 0), s->ty, 0, 0, evx(&E, n));
    return cm_toglob(X, m, s->global, 0);
}

static TArg cx_valarg(Cxx *X, Tok *t, Node *n, Type *ty) { /* a value as the argument of a template; ty: the type of the parameter, or NULL */
    XC;
    TArg a;
    CVal v;
    memset(&a, 0, sizeof a);
    a.kind = TA_VAL;
    if (n->op == X_SET && !ty) { DSet *s = n->x; if (s->n != 1 || s->v[0]->kind != D_FUNC) cc_error(C, t, "this function name has several meanings"); a.d = s->v[0]; a.ty = a.d->ty; return a; }
    if (ty && xt_noref(ty)->cx == XT_MFN && n->op == X_SET) { a.d = cx_pick(X, n->x, xt_noref(ty)->base); if (!a.d) cc_error(C, t, "no function fits '%s'", xt_str(X, ty)); a.ty = xt_plain(X, xt_noref(ty)); cx_use(X, t, a.d); return a; }
    if (ty) { n = cx_convert(X, t, n, ty, "template argument"); a.ty = xt_plain(X, ty); }
    else { a.ty = xt_plain(X, n->ty->kind == ARRAY || n->ty->kind == FUNC ? xt_decay(X, n->ty) : n->ty); n = ISCLASS(n->ty) ? n : cx_rval(X, n); }
    if (ISCLASS(n->ty)) { n = cx_operand(X, t, n, NULL); a.ty = xt_plain(X, n->ty); }
    if (!cx_eval(X, n, &v)) cc_error(C, t, "this is not a constant");
    if (n->ty->cx == XT_MFN) { /* which function is it? */
        int64_t w = 0;
        int i;
        const Class *c = cx_class(n->ty->cls);
        if (!v.mem || v.mem->size < 16) cc_error(C, t, "this is not a constant");
        for (i = 0; i < v.mem->nref; i++) if (v.mem->ref[i].off == v.i && v.mem->ref[i].sym) { a.d = v.mem->ref[i].sym->cxd; if (a.d) return a; }
        memcpy(&w, v.mem->p + v.i, 8);
        if (!w) return a;
        for (i = 0; i < c->nvfn; i++) if (c->vfn[i]->vslot * 8 + 1 == w) { a.d = c->vfn[i]; return a; }
        cc_error(C, t, "this address cannot be the argument of a template");
    }
    a.v = v.i;
    if (v.mem && v.mem->sym) v.sym = v.mem->sym;
    if (v.sym) { a.d = v.sym->cxd; if (!a.d) cc_error(C, t, "this address cannot be the argument of a template"); }
    else if (v.mem || v.glob) cc_error(C, t, "this address cannot be the argument of a template");
    return a;
}
