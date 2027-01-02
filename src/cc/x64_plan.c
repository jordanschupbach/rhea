/* What the back end for x86-64 has to know before it writes code. The work-items of
   16 (with AVX2: 8) neighbours in dimension 0 run in step: a register of the IR becomes a vector with a
   lane for each of them, or one scalar if all lanes have the same number, or numbers with
   a fixed distance.

   Lanes that take different ways at a branch: the blocks run in the order in which they
   were written, each for the lanes that wait for it, and a jump back is taken as long as
   any lane wants it. So the block that runs is always the first one that lanes wait for,
   which is right for all control flow whose only jumps back are those of loops. */

#define XL (X->lanes) /* 16; with AVX2 8 */
enum { SH_TOP, SH_U, SH_S, SH_V };    /* not known yet; uniform; lane 0 plus k for each lane; any */

typedef struct {
    uint8_t sh, g;       /* g: V, but probably with the distance k */
    uint8_t phi, force, live, sconst, undef;
    int reg, blk, def;   /* def: its instruction, or -1 */
    int repl, web, uses;
    int64_t k, max;      /* max: no lane is negative or larger, if max >= 0 */
    int slot; int64_t soff; /* the address of private memory: slot + 1, and the offset if sconst */
} XVal;
typedef struct { int val, blk, *arg; } XPhi;
typedef struct {
    int from, to, succ[2], nsucc, *pred, npred, idom, ipdom, depth;
    uint8_t dead, div, varies, entry; /* div: perhaps not for all lanes; varies: its branch is */
    uint8_t go[2];       /* all lanes that are here go on to this successor at once: nobody waits on the way */
    int nxt;             /* the first block that lanes may wait for after this one */
    int lentry, lbody;
} XBlk;
typedef struct {
    uint8_t cls, sh, mask, save, used; /* mask: lanes that are not active have to keep their value */
    int from, to, loc[2], home, konst; /* loc: registers, or -1; konst: instruction + 1 */
    double weight;
} XWeb;
typedef struct { int pos, lab, tail; } XFix;

typedef struct {
    CC *C; Func *f; rh_Kernel *k;
    jmp_buf err; const char *why;
    void *mem;
    Ins *ins; int n;
    int one;             /* for one work-item at a time: everything is uniform */
    int lanes, vb;       /* that run in step; the bytes of a vector */
    int avx2;            /* no AVX-512: see a_ev */
    int full;            /* only for calls with all lanes */
    int irregular;       /* the reason to give up is the control flow: x_tidy may help */
    XBlk *b; int nb, *lab2blk;
    int *u, *d, *maddr;  /* values: 3 operands for each instruction, the result, the address of memory accesses */
    XVal *v; int nv, cv;
    XPhi *phi; int nphi, cphi;
    int *in, *out;       /* during the construction of SSA: value of each register at both ends of blocks */
    uint32_t *loops;     /* for each block that begins a loop: the blocks of it */
    int *head, nhead, *last; /* the blocks that begin loops, and the last block of each of these */
    uint32_t *pdom;
    XWeb *w; int nw;
    int *num;            /* the web of each value */
    uint32_t *livein, *liveout; int lw;
    int **saves;         /* for each barrier: the webs to keep, ended by 0 */
    uint8_t *badslot; int *slotsz; int *slotat;
    int frame, pend;
    /* writing code */
    Buf code, pool;
    XFix *fix; int nfix, cfix;
    XFix *pfix; int npfix, cpfix;
    int *at; int nat, cat;  /* where the code contains addresses of program-scope constants */
    int *lab; int nlab, clab;
    int cur;             /* the block */
    int hi;              /* k7 is k1 >> 8 */
    int paired;          /* an instruction whose work is done already */
    uint8_t *taken;      /* the same, for blocks */
    int tmp;             /* room for XBLOCK vectors in the frame, or 0 */
    int fused;           /* the value whose truth is in k2, or in the flags with this condition: */
    int fcc;
    int nbar, *resume;
    uint64_t globals;
} X64;

typedef struct XMem { struct XMem *next; void *pad; } XMem;
static _Noreturn void x_bail(X64 *X, const char *why) { X->why = why; longjmp(X->err, 1); }
static _Noreturn void x_lost(X64 *X, const char *why) { X->irregular = 1; x_bail(X, why); }
static void *x_alloc(X64 *X, size_t n) {
    XMem *m = calloc(1, sizeof *m + n);
    if (!m) x_bail(X, "no memory");
    m->next = X->mem;
    X->mem = m;
    return m + 1;
}
static void *x_grow(X64 *X, void *p, int *cap, size_t size) { /* the old copy stays until the end */
    int n = *cap ? *cap * 2 : 64;
    void *q = x_alloc(X, (size_t)n * size);
    if (*cap) memcpy(q, p, (size_t)*cap * size);
    *cap = n;
    return q;
}
#define XGROW(p, n, cap) ((n) < (cap) ? (void)0 : (void)((p) = x_grow(X, (p), &(cap), sizeof *(p))))
#define BIT(s, i) ((s)[(i) >> 5] >> ((i) & 31) & 1)
#define SETBIT(s, i) ((s)[(i) >> 5] |= 1u << ((i) & 31))

static int x_isneg(int t) { return t == I8 || t == I16 || t == I32 || t == I64; }
static int x_wide(int t) { return t == I64 || t == U64 || t == F64; }

static void x_ops(const Ins *i, int *r) { /* the registers it reads */
    r[0] = r[1] = r[2] = 0;
    switch (i->op) {
    case I_LABEL: case I_JMP: case I_RET: case I_ICONST: case I_FCONST: case I_SLOT: case I_LOCAL: case I_GLOBAL: case I_ARG: case I_CTX: case I_BARRIER: case I_FENCE: return;
    case O_NEG: case O_NOT: case I_BR: case I_BRZ: case I_MOV: case I_EXT: case I_CVT: case I_BITS: case I_LOAD: case I_CLZ: case I_POPC: case I_F2H: case I_H2F: r[0] = i->a; return;
    case I_SEL: r[0] = i->a; r[1] = i->b; r[2] = i->c; return;
    case I_ATOM: r[0] = i->a; r[1] = i->b; if (i->sub == AT_CAS) r[2] = i->c; return;
    case I_MATH: r[0] = i->a; if (mathfn[i->sub].n > 1) r[1] = i->b; if (mathfn[i->sub].n > 2) r[2] = i->c; return;
    default: r[0] = i->a; r[1] = i->b;
    }
}
static int x_def(const Ins *i) {
    switch (i->op) { case I_LABEL: case I_JMP: case I_BR: case I_BRZ: case I_RET: case I_STORE: case I_BARRIER: case I_FENCE: return 0; }
    return i->d;
}
static int x_effect(const Ins *i) { /* has to be there even if nobody uses its result */
    switch (i->op) { case I_BR: case I_BRZ: case I_STORE: case I_ATOM: case I_BARRIER: case I_FENCE: case I_JMP: case I_RET: case I_LABEL: return 1; case I_LOAD: return i->vol; }
    return 0;
}

/* ---- blocks ---- */

static void x_blocks(X64 *X) {
    int i, j, cap = 0, open = 0, more;
    XBlk *b;
    X->lab2blk = x_alloc(X, (size_t)(X->f->nlabel + 2) * sizeof(int));
    for (i = 0; i < X->n; i++) {
        int op = X->ins[i].op;
        if (!open || (op == I_LABEL && (X->b[X->nb - 1].to > X->b[X->nb - 1].from || X->nb == 1))) {
            XGROW(X->b, X->nb, cap);
            b = &X->b[X->nb++];
            b->from = b->to = i;
            open = 1;
            if (op == I_LABEL && X->nb == 1) { i--; b->to = 0; continue; } /* nobody jumps to the first block */
        }
        if (op == I_LABEL) { X->lab2blk[X->ins[i].u.i] = X->nb - 1; if (X->b[X->nb - 1].from == i) { X->b[X->nb - 1].from = i + 1; X->b[X->nb - 1].to = i + 1; } continue; }
        X->b[X->nb - 1].to = i + 1;
        if (op == I_JMP || op == I_BR || op == I_BRZ || op == I_RET) open = 0;
    }
    for (i = 0; i < X->nb; i++) {
        int op;
        b = &X->b[i];
        op = b->to > b->from ? X->ins[b->to - 1].op : 0;
        if (op == I_JMP || op == I_BR || op == I_BRZ) b->succ[b->nsucc++] = X->lab2blk[X->ins[b->to - 1].u.i];
        if (op != I_JMP && op != I_RET) { if (i + 1 == X->nb) x_bail(X, "no end"); if (!b->nsucc || b->succ[0] != i + 1) b->succ[b->nsucc++] = i + 1; }
        b->dead = i != 0;
    }
    for (more = 1; more; ) for (more = 0, i = 0; i < X->nb; i++) if (!X->b[i].dead) for (j = 0; j < X->b[i].nsucc; j++) if (X->b[X->b[i].succ[j]].dead) { X->b[X->b[i].succ[j]].dead = 0; more = 1; }
    for (i = 0; i < X->nb; i++) if (!X->b[i].dead) for (j = 0; j < X->b[i].nsucc; j++) X->b[X->b[i].succ[j]].npred++;
    for (i = 0; i < X->nb; i++) { X->b[i].pred = x_alloc(X, (size_t)(X->b[i].npred + 1) * sizeof(int)); X->b[i].npred = 0; }
    for (i = 0; i < X->nb; i++) if (!X->b[i].dead) for (j = 0; j < X->b[i].nsucc; j++) { b = &X->b[X->b[i].succ[j]]; b->pred[b->npred++] = i; }
}

static int x_dominates(X64 *X, int a, int b) { while (b > a) b = X->b[b].idom; return a == b; }

static void x_graph(X64 *X) { /* dominators, loops, and what comes after a branch in any case */
    int nw = (X->nb + 31) / 32, i, j, k, more, *cnt;
    uint32_t *t = x_alloc(X, (size_t)nw * 4);
    X->loops = x_alloc(X, (size_t)X->nb * (size_t)nw * 4);
    X->pdom = x_alloc(X, (size_t)X->nb * (size_t)nw * 4);
    for (i = 1; i < X->nb; i++) if (!X->b[i].dead) {
        int d = -1;
        for (j = 0; j < X->b[i].npred; j++) { /* jumps back make no difference if they are those of loops */
            int p = X->b[i].pred[j];
            if (p >= i) continue;
            if (d < 0) d = p;
            while (d != p) if (d > p) d = X->b[d].idom; else p = X->b[p].idom;
        }
        if (d < 0) { if (!X->one) x_lost(X, "a block that is only entered from below"); d = 0; }
        X->b[i].idom = d;
    }
    for (i = 0; i < X->nb; i++) if (!X->b[i].dead) for (j = 0; j < X->b[i].nsucc; j++) {
        int h = X->b[i].succ[j];
        uint32_t *l = X->loops + h * nw;
        if (h > i) continue;
        if (X->one && !x_dominates(X, h, i)) continue;
        if (!x_dominates(X, h, i)) x_lost(X, "a loop with two entries");
        SETBIT(l, h); SETBIT(l, i);
        for (more = 1; more; ) for (more = 0, k = X->nb - 1; k > h; k--) if (BIT(l, k)) { int q; for (q = 0; q < X->b[k].npred; q++) if (!BIT(l, X->b[k].pred[q])) { SETBIT(l, X->b[k].pred[q]); more = 1; } }
    }
    X->head = x_alloc(X, (size_t)X->nb * sizeof(int)); X->last = x_alloc(X, (size_t)X->nb * sizeof(int)); X->nhead = 0;
    for (i = 0; i < X->nb; i++) if (BIT(X->loops + i * nw, i)) {
        X->head[X->nhead++] = i;
        for (j = i; j < X->nb; j++) if (BIT(X->loops + i * nw, j)) { X->b[j].depth++; X->last[i] = j; }
    }
    for (i = 0; i < X->nb; i++) for (j = 0; j < nw; j++) X->pdom[i * nw + j] = ~0u;
    for (more = 1; more; ) for (more = 0, i = X->nb - 1; i >= 0; i--) if (!X->b[i].dead) {
        for (j = 0; j < nw; j++) t[j] = X->b[i].nsucc ? ~0u : 0;
        for (k = 0; k < X->b[i].nsucc; k++) for (j = 0; j < nw; j++) t[j] &= X->pdom[X->b[i].succ[k] * nw + j];
        SETBIT(t, i);
        if (memcmp(t, X->pdom + i * nw, (size_t)nw * 4)) { memcpy(X->pdom + i * nw, t, (size_t)nw * 4); more = 1; }
    }
    cnt = x_alloc(X, (size_t)X->nb * sizeof(int));
    for (i = 0; i < X->nb; i++) for (j = 0; j < X->nb; j++) cnt[i] += !X->b[j].dead && BIT(X->pdom + i * nw, j);
    for (i = 0; i < X->nb; i++) if (!X->b[i].dead) { /* the nearest: the one with all the others behind it */
        X->b[i].ipdom = -1;
        for (j = 0; j < X->nb; j++) if (j != i && !X->b[j].dead && BIT(X->pdom + i * nw, j) && cnt[j] == cnt[i] - 1) X->b[i].ipdom = j;
    }
}

/* ---- SSA form, only to look at: the code is made from the registers ---- */

static int x_find(X64 *X, int v) { while (X->v[v].repl) v = X->v[v].repl; return v; }
static int x_val(X64 *X, int reg, int blk, int def) {
    XGROW(X->v, X->nv, X->cv);
    X->v[X->nv].reg = reg; X->v[X->nv].blk = blk; X->v[X->nv].def = def; X->v[X->nv].max = -1;
    return X->nv++;
}
static int x_out(X64 *X, int b, int r);
static int x_in(X64 *X, int b, int r) { /* the value of a register where a block begins */
    int *m = &X->in[(size_t)b * (size_t)X->f->nreg + (size_t)r], i, p, v;
    if (*m) return *m;
    if (!X->b[b].npred) { v = *m = x_val(X, r, b, -1); X->v[v].undef = 1; return v; }
    if (X->b[b].npred == 1) { v = x_out(X, X->b[b].pred[0], r); *m = v; return v; }
    v = *m = x_val(X, r, b, -1);
    X->v[v].phi = 1;
    XGROW(X->phi, X->nphi, X->cphi);
    p = X->nphi++;
    X->phi[p].val = v; X->phi[p].blk = b; X->phi[p].arg = x_alloc(X, (size_t)X->b[b].npred * sizeof(int));
    for (i = 0; i < X->b[b].npred; i++) { int a = x_out(X, X->b[b].pred[i], r); X->phi[p].arg[i] = a; }
    return v;
}
static int x_out(X64 *X, int b, int r) { int v = X->out[(size_t)b * (size_t)X->f->nreg + (size_t)r]; return v ? v : x_in(X, b, r); }

static int x_const(X64 *X, int v, int64_t *c) { /* the number, if it is one */
    while (X->v[v].def >= 0 && X->ins[X->v[v].def].op == I_MOV) v = X->u[3 * X->v[v].def];
    if (X->v[v].def < 0 || X->ins[X->v[v].def].op != I_ICONST) return 0;
    *c = X->ins[X->v[v].def].u.i;
    return 1;
}

static void x_ssa(X64 *X) {
    int nreg = X->f->nreg, i, j, b, more, *ndef;
    uint8_t *inphi;
    if ((size_t)nreg * (size_t)X->nb > (size_t)32 << 20) x_bail(X, "too large");
    X->in = x_alloc(X, (size_t)nreg * (size_t)X->nb * sizeof(int));
    X->out = x_alloc(X, (size_t)nreg * (size_t)X->nb * sizeof(int));
    X->u = x_alloc(X, (size_t)(3 * X->n + 3) * sizeof(int));
    X->d = x_alloc(X, (size_t)(X->n + 1) * sizeof(int));
    X->maddr = x_alloc(X, (size_t)(X->n + 1) * sizeof(int));
    ndef = x_alloc(X, (size_t)nreg * sizeof(int));
    x_val(X, 0, 0, -1); /* value 0 is none */
    for (b = 0; b < X->nb; b++) if (!X->b[b].dead) for (i = X->b[b].from; i < X->b[b].to; i++) {
        int r = x_def(&X->ins[i]);
        if (r) { X->d[i] = x_val(X, r, b, i); X->out[(size_t)b * (size_t)nreg + (size_t)r] = X->d[i]; ndef[r]++; }
    }
    for (b = 0; b < X->nb; b++) if (!X->b[b].dead) {
        int *now = x_alloc(X, (size_t)nreg * sizeof(int));
        for (i = X->b[b].from; i < X->b[b].to; i++) {
            int r[3];
            x_ops(&X->ins[i], r);
            for (j = 0; j < 3; j++) if (r[j]) X->u[3 * i + j] = now[r[j]] ? now[r[j]] : x_in(X, b, r[j]);
            if (X->d[i]) now[X->v[X->d[i]].reg] = X->d[i];
        }
    }
    for (more = 1; more; ) for (more = 0, i = 0; i < X->nphi; i++) { /* a phi of one value is that value */
        XPhi *p = &X->phi[i];
        int one = 0;
        if (X->v[p->val].repl) continue;
        for (j = 0; j < X->b[p->blk].npred; j++) { int a = x_find(X, p->arg[j]); if (a == p->val || a == one) continue; if (one) break; one = a; }
        if (j == X->b[p->blk].npred && one) { X->v[p->val].repl = one; more = 1; }
    }
    inphi = x_alloc(X, (size_t)X->nv);
    for (i = 0; i < X->nphi; i++) if (!X->v[X->phi[i].val].repl) { inphi[X->phi[i].val] = 1; for (j = 0; j < X->b[X->phi[i].blk].npred; j++) inphi[x_find(X, X->phi[i].arg[j])] = 1; }
    for (i = 0; i < X->n; i++) if (X->d[i] && X->ins[i].op == I_MOV) { /* copies of what never changes */
        int s = x_find(X, X->u[3 * i]);
        if (ndef[X->v[s].reg] == 1 && !inphi[s] && !X->v[s].undef && !inphi[X->d[i]]) X->v[X->d[i]].repl = s;
    }
    for (i = 0; i < 3 * X->n; i++) if (X->u[i]) X->u[i] = x_find(X, X->u[i]);
    for (i = 0; i < X->nphi; i++) for (j = 0; j < X->b[X->phi[i].blk].npred; j++) X->phi[i].arg[j] = x_find(X, X->phi[i].arg[j]);
}

/* ---- private memory: arrays whose lanes can lie side by side ---- */

static void x_slots(X64 *X) {
    int i, j;
    X->badslot = x_alloc(X, (size_t)X->f->nslot + 1);
    X->slotsz = x_alloc(X, (size_t)(X->f->nslot + 1) * sizeof(int));
    if (X->one) memset(X->badslot, 1, (size_t)X->f->nslot + 1);
#define BAD(val_) do { int o_ = (val_); if (X->v[o_].slot) X->badslot[X->v[o_].slot] = 1; } while (0)
    for (i = 0; i < X->n; i++) {
        Ins *p = &X->ins[i];
        XVal *d = &X->v[X->d[i]];
        int *u = &X->u[3 * i];
        int64_t c;
        if (p->op == I_SLOT) { d->slot = (int)p->u.i + 1; d->sconst = 1; continue; }
        if (!X->v[u[0]].slot && !X->v[u[1]].slot && !X->v[u[2]].slot) continue;
        if (p->op == O_ADD && !(X->v[u[0]].slot && X->v[u[1]].slot)) {
            int a = X->v[u[0]].slot ? u[0] : u[1], o = a == u[0] ? u[1] : u[0];
            d->slot = X->v[a].slot;
            if (X->v[a].sconst && x_const(X, o, &c)) { d->sconst = 1; d->soff = X->v[a].soff + c; }
        } else if (p->op == I_MOV) { d->slot = X->v[u[0]].slot; d->sconst = X->v[u[0]].sconst; d->soff = X->v[u[0]].soff; }
        else if ((p->op == I_LOAD || p->op == I_STORE) && X->v[u[0]].slot) {
            int s = X->v[u[0]].slot, sz = ir_size(p->mt);
            if (p->op == I_STORE) BAD(u[1]);
            if (!X->slotsz[s]) X->slotsz[s] = sz;
            if (X->slotsz[s] != sz || p->u.i % sz || (X->v[u[0]].sconst && (X->v[u[0]].soff % sz || X->v[u[0]].soff + p->u.i < 0 || X->v[u[0]].soff + p->u.i + sz > X->f->slot[s - 1].size))) X->badslot[s] = 1;
        } else for (j = 0; j < 3; j++) BAD(u[j]);
    }
    for (i = 0; i < X->nphi; i++) for (j = 0; j < X->b[X->phi[i].blk].npred; j++) if (!X->v[X->phi[i].val].repl) BAD(X->phi[i].arg[j]);
    for (i = 0; i < X->n; i++) if (X->ins[i].op == I_LOAD || X->ins[i].op == I_STORE) {
        int a = X->u[3 * i], s = X->v[a].slot;
        X->maddr[i] = a;
        if (s && !X->badslot[s] && X->v[a].sconst) X->u[3 * i] = 0; /* a place in the frame: needs no register */
    }
}

static void x_live(X64 *X, int v) { /* v is needed */
    int j;
    if (!v) return;
    X->v[v].uses++;
    if (X->v[v].live) return;
    X->v[v].live = 1;
    if (X->v[v].phi) { XPhi *p; int i; for (i = 0; i < X->nphi; i++) if (X->phi[i].val == v) { p = &X->phi[i]; for (j = 0; j < X->b[p->blk].npred; j++) x_live(X, p->arg[j]); X->v[v].uses++; break; } }
    else if (X->v[v].def >= 0 && !x_effect(&X->ins[X->v[v].def])) for (j = 0; j < 3; j++) x_live(X, X->u[3 * X->v[v].def + j]);
}
static int x_skip(X64 *X, int i) { return !x_effect(&X->ins[i]) && (!X->d[i] || X->v[X->d[i]].repl || !X->v[X->d[i]].live); }

/* ---- which lanes have the same number ---- */

static int64_t x_wrap(int64_t v, int cls) { return cls == I32 ? (int32_t)v : v; }

static void x_shape(X64 *X, int i, XVal *r) { /* the shape of the result, from those of the operands */
    Ins *p = &X->ins[i];
    int *u = &X->u[3 * i], j, cls = X->f->reg[X->v[X->d[i]].reg], top = 0, all = SH_U;
    XVal *a = &X->v[u[0]], *b = &X->v[u[1]];
    int64_t c;
#define DIST(v) ((v)->sh == SH_U ? 0 : (v)->k) /* also of V, if it is known */
#define KNOWN(v) ((v)->sh != SH_V || (v)->g)
    memset(r, 0, sizeof *r);
    r->max = -1;
    for (j = 0; j < 3; j++) if (u[j]) { if (X->v[u[j]].sh == SH_TOP) top = 1; else if (X->v[u[j]].sh > all) all = X->v[u[j]].sh; }
    if (top) { r->sh = SH_TOP; return; }
    if (X->one) { r->sh = SH_U; return; }
    r->sh = all == SH_U ? SH_U : SH_V;
    switch (p->op) {
    case I_ICONST: r->max = p->u.i >= 0 ? p->u.i : -1; break;
    case I_SLOT: if (X->badslot[p->u.i + 1]) { r->sh = SH_S; r->k = ALIGN(X->f->slot[p->u.i].size, 16); } break;
    case I_CTX:
        if (p->u.i == CX_LID) { r->sh = SH_S; r->k = 1; }
        if (p->u.i < CX_GROUP) r->max = 4095; else if (p->u.i >= CX_LSIZE && p->u.i < CX_NGROUPS) r->max = 4096;
        break;
    case I_LOAD: { XVal *q = &X->v[X->maddr[i]]; if (q->slot && !X->badslot[q->slot]) r->sh = SH_V; else if (q->sh == SH_TOP) { r->sh = SH_TOP; return; } else r->sh = q->sh == SH_U && !p->vol ? SH_U : SH_V; if (p->mt == U8) r->max = 255; if (p->mt == U16) r->max = 65535; break; }
    case I_ATOM: r->sh = SH_V; break;
    case I_MOV: *r = *a; r->force = 0; break;
    case O_ADD: case O_SUB:
        if (cls >= F32) break;
        if (KNOWN(a) && KNOWN(b) && all > SH_U) { r->k = x_wrap(p->op == O_ADD ? DIST(a) + DIST(b) : DIST(a) - DIST(b), cls); r->sh = all == SH_V ? SH_V : r->k ? SH_S : SH_U; r->g = r->sh == SH_V; }
        if (p->op == O_ADD && a->max >= 0 && b->max >= 0 && a->max + b->max < (cls == I32 ? INT32_MAX : (int64_t)1 << 62)) r->max = a->max + b->max;
        break;
    case O_MUL: case O_SHL:
        if (cls >= F32) break;
        if (p->op == O_MUL && x_const(X, u[0], &c)) { XVal *t = a; a = b; b = t; } else if (!x_const(X, u[1], &c)) break;
        if (p->op == O_SHL) c = (int64_t)1 << (c & 63);
        if (KNOWN(a) && all > SH_U && c > -((int64_t)1 << 31) && c < (int64_t)1 << 31) { r->k = x_wrap(a->k * c, cls); r->sh = a->sh == SH_V ? SH_V : r->k ? SH_S : SH_U; r->g = r->sh == SH_V; }
        if (a->max >= 0 && c >= 0 && c < 65536 && a->max < (int64_t)1 << 40 && a->max * c < (cls == I32 ? INT32_MAX : (int64_t)1 << 62)) r->max = a->max * c;
        break;
    case O_AND: if (b->max >= 0) r->max = b->max; if (a->max >= 0 && (r->max < 0 || a->max < r->max)) r->max = a->max; break;
    case O_SHR: if (a->max >= 0) r->max = a->max; break;
    case O_EQ: case O_NE: case O_LT: case O_LE: case O_GT: case O_GE: r->max = 1; break;
    case I_EXT: if (a->max >= 0 && a->max < (p->mt == I8 ? 128 : p->mt == U8 ? 256 : p->mt == I16 ? 32768 : 65536)) { *r = *a; r->force = 0; } break;
    case I_CVT:
        if (p->mt >= F32 || p->ty >= F32) break;
        if (p->ty < I32) break;
        if (x_wide(p->ty) && !x_wide(p->mt)) { /* wider */
            if (x_isneg(p->mt) || a->max >= 0) { *r = *a; r->force = 0; }
            else { if (KNOWN(a) && all > SH_U) { r->sh = SH_V; r->g = 1; r->k = a->k; } r->max = UINT32_MAX; }
        } else { *r = *a; r->force = 0; r->k = x_wrap(r->k, cls); if (cls == I32 && r->max > INT32_MAX) r->max = -1; if (r->sh == SH_S && !r->k) r->sh = SH_U; }
        break;
    }
    r->slot = 0;
}

static int x_lower(X64 *X, int v, const XVal *r) { /* v is at most as regular as r; tells whether that is news */
    XVal *o = &X->v[v], n = *o;
    if (r->sh == SH_TOP) return 0;
    if (o->sh == SH_TOP) { n.sh = r->sh; n.k = r->k; n.g = r->g; n.max = r->max; }
    else if (o->sh != r->sh || (o->sh != SH_U && o->k != r->k)) {
        int near = o->sh != SH_U && r->sh != SH_U && o->k == r->k && (o->sh == SH_S || o->g) && (r->sh == SH_S || r->g);
        n.sh = SH_V; n.g = (uint8_t)near;
    } else if (o->sh == SH_V) n.g = o->g && r->g;
    if (n.force && n.sh != SH_V) { n.g = n.sh == SH_S; n.sh = SH_V; }
    if (n.sh == o->sh && n.g == o->g && n.k == o->k) return 0;
    if (o->sh == SH_V && n.sh == SH_V && o->g == n.g) return 0;
    *o = n;
    return 1;
}
static int x_force(X64 *X, int v) { XVal *o = &X->v[v]; if (o->force) return 0; o->force = 1; if (o->sh != SH_V && o->sh != SH_TOP) { o->g = o->sh == SH_S; o->sh = SH_V; } return 1; }

static int x_meet(X64 *X, int b) { /* where lanes that part at the end of b are together again, below it; or -1 */
    int j = X->b[b].ipdom;
    while (j >= 0 && j <= b) j = X->b[j].ipdom; /* reached by another round of a loop */
    return j;
}
static int x_diverge(X64 *X, int b) { /* lanes may take different ways at the end of b */
    int nw = (X->nb + 31) / 32, j, i, k, n, more, news = 0, *lab, l, h;
    uint32_t *in = x_alloc(X, (size_t)nw * 4);
    if ((j = x_meet(X, b)) < 0) x_lost(X, "lanes that do not meet again");
    lab = x_alloc(X, (size_t)X->nb * sizeof(int)); /* which way led here: a successor + 1; its own number + 1 where ways meet */
    X->b[b].varies = 1;
    for (h = 0; h < X->nhead; h++) if (l = X->head[h], BIT(X->loops + l * nw, b)) { /* all lanes have to be in the same round: one jump back, from the last block */
        for (n = 0, k = 0; k < X->b[l].npred; k++) n += X->b[l].pred[k] >= l;
        k = X->last[l];
        for (i = 0; i < X->b[k].nsucc && X->b[k].succ[i] != l; i++) {}
        if (n != 1 || i == X->b[k].nsucc) x_lost(X, "a loop with several jumps back");
    }
    for (k = 0; k < X->b[b].nsucc; k++) { int s = X->b[b].succ[k]; lab[s] = s + 1; if (s != j) SETBIT(in, s); }
    for (more = 1; more; ) for (more = 0, i = 0; i < X->nb; i++) if (BIT(in, i)) for (k = 0; k < X->b[i].nsucc; k++) {
        int s = X->b[i].succ[k];
        if (s != j && !BIT(in, s)) { SETBIT(in, s); more = 1; }
        if (i == b) continue; /* from here the ways part anew */
        n = !lab[s] || lab[s] == lab[i] ? lab[i] : s + 1;
        if (n != lab[s]) { lab[s] = n; more = 1; }
    }
    for (i = 0; i < X->nb; i++) if (BIT(in, i)) {
        if (i >= j) x_lost(X, "lanes that meet before they part");
        if (!X->b[i].div) { X->b[i].div = 1; news = 1; }
    }
    for (i = 0; i < X->nphi; i++) { /* where ways meet, lanes come with different values */
        int v = X->phi[i].val, B = X->phi[i].blk, first = 0;
        if (X->v[v].repl || !X->v[v].live || (B != j && !BIT(in, B))) continue;
        for (k = 0; k < X->b[B].npred; k++) {
            int p = X->b[B].pred[k];
            l = p == b ? B + 1 : BIT(in, p) ? lab[p] : 0;
            if (!l) continue;
            if (first && first != l) news |= x_force(X, v);
            first = l;
        }
    }
    for (h = 0; h < X->nhead; h++) if (l = X->head[h], BIT(X->loops + l * nw, b) && !BIT(X->loops + l * nw, j)) { /* lanes leave this loop at different times */
        uint32_t *L = X->loops + l * nw;
        for (i = 0; i < X->n; i++) if (!x_skip(X, i)) {
            int B = -1, m;
            for (m = 0; m < 3; m++) { int v = X->u[3 * i + m]; if (!v || X->v[v].force || X->v[v].undef || !BIT(L, X->v[v].blk)) continue; if (B < 0) for (B = 0; X->b[B].to <= i || X->b[B].from > i || X->b[B].dead; B++) {} if (!BIT(L, B)) news |= x_force(X, v); }
        }
        for (i = 0; i < X->nphi; i++) if (!X->v[X->phi[i].val].repl && X->v[X->phi[i].val].live && !BIT(L, X->phi[i].blk))
            for (k = 0; k < X->b[X->phi[i].blk].npred; k++) { int v = X->phi[i].arg[k]; if (!X->v[v].undef && BIT(L, X->v[v].blk)) news |= x_force(X, v); }
    }
    return news;
}

static int x_webof(X64 *X, int v) { while (X->v[v].web != v) v = X->v[v].web = X->v[X->v[v].web].web; return v; }

static void x_numbers(X64 *X) { /* a number for each web, and where they are live */
    int i, j, b, more, *root = x_alloc(X, (size_t)X->nv * sizeof(int));
    X->num = x_alloc(X, (size_t)X->nv * sizeof(int));
    X->nw = 1;
    for (i = 1; i < X->nv; i++) if (X->v[i].live && !X->v[i].repl) { int w = x_webof(X, i); if (!root[w]) root[w] = X->nw++; X->num[i] = root[w]; }
    X->lw = (X->nw + 31) / 32;
    X->livein = x_alloc(X, (size_t)X->nb * (size_t)X->lw * 4);
    X->liveout = x_alloc(X, (size_t)X->nb * (size_t)X->lw * 4);
    for (more = 1; more; ) for (more = 0, b = X->nb - 1; b >= 0; b--) if (!X->b[b].dead) {
        uint32_t *o = X->liveout + b * X->lw, *in = X->livein + b * X->lw, *t = x_alloc(X, (size_t)X->lw * 4);
        for (j = 0; j < X->b[b].nsucc; j++) for (i = 0; i < X->lw; i++) o[i] |= X->livein[X->b[b].succ[j] * X->lw + i];
        memcpy(t, o, (size_t)X->lw * 4);
        for (i = X->b[b].to - 1; i >= X->b[b].from; i--) if (!x_skip(X, i)) {
            int w = X->num[X->d[i]];
            if (X->d[i] && w) t[w >> 5] &= ~(1u << (w & 31));
            for (j = 0; j < 3; j++) if (X->u[3 * i + j]) SETBIT(t, X->num[X->u[3 * i + j]]);
        }
        if (memcmp(t, in, (size_t)X->lw * 4)) { memcpy(in, t, (size_t)X->lw * 4); more = 1; }
    }
}

static int x_shared(X64 *X) { /* a scalar that some lanes change, while others wait for a block where they need the old one, has to be a vector */
    int nw = (X->nb + 31) / 32, a, B, C, i, k, news = 0;
    uint32_t *in = x_alloc(X, (size_t)nw * 4), *all = x_alloc(X, (size_t)nw * 4);
    for (a = 0; a < X->nb; a++) if (X->b[a].varies) {
        int j = x_meet(X, a);
        memset(all, 0, (size_t)nw * 4);
        SETBIT(all, a);
        for (i = a; i < j; i++) if (BIT(all, i)) for (k = 0; k < X->b[i].nsucc; k++) if (X->b[i].succ[k] > i) SETBIT(all, X->b[i].succ[k]);
        for (B = a + 1; B < j; B++) if (BIT(all, B)) {
            int found = 0;
            for (i = X->b[B].from; i < X->b[B].to; i++) if (X->d[i] && !x_skip(X, i) && X->v[X->d[i]].sh != SH_V) {
                int w = X->num[X->d[i]];
                if (!found) { /* the ways around B */
                    found = 1;
                    memset(in, 0, (size_t)nw * 4);
                    SETBIT(in, a);
                    for (C = a; C < j; C++) if (C != B && BIT(in, C)) for (k = 0; k < X->b[C].nsucc; k++) if (X->b[C].succ[k] > C) SETBIT(in, X->b[C].succ[k]);
                }
                for (C = B + 1; C <= j; C++) if (BIT(in, C) && BIT(X->livein + C * X->lw, w)) { news |= x_force(X, X->d[i]); break; }
            }
        }
    }
    return news;
}

/* No lanes wait at block s while others are at the end of b. That is so if all came together
   from a block a that leads to both: whoever waits at s was at a in the same round of all loops
   around it, and between a and s no lanes part. */
static int x_alone(X64 *X, int b, int s) {
    int nw = (X->nb + 31) / 32, a = b, i, l, n, h;
    for (n = 0; n < 16; n++, a = X->b[a].idom) { /* more would only take time */
        for (i = a; i < s; i++) if (!X->b[i].dead && X->b[i].varies && x_dominates(X, a, i)) return 0;
        for (h = 0; h < X->nhead && !(l = X->head[h], BIT(X->loops + l * nw, a) && !BIT(X->loops + l * nw, s)); h++) {}
        if (h == X->nhead && x_dominates(X, a, s)) return 1;
        if (!a) return 0;
    }
    return 0;
}
static int x_direct(X64 *X, int b, int s) { /* the lanes at the end of b, which all go to s, below it, need not look for others first */
    int nw = (X->nb + 31) / 32, i, l;
    if (s - b > 32) return 0;
    for (i = 0; i < X->nhead && (l = X->head[i]) < b; i++) if (X->last[l] > b && !BIT(X->loops + l * nw, b)) return 0; /* a loop around b that it is no part of: who knows */
    for (i = b + 1; i <= s; i++) if (!X->b[i].dead && (!X->b[i].div || !x_alone(X, b, i))) return 0;
    return 1;
}

static void x_shapes(X64 *X) {
    int i, j, more, again, nw = (X->nb + 31) / 32, nregion = 0, *part;
    uint32_t *region;
    for (i = 0; i < X->nv; i++) { X->v[i].web = i; if (X->v[i].undef) X->v[i].sh = SH_U; }
    for (i = 0; i < X->nphi; i++) if (!X->v[X->phi[i].val].repl && X->v[X->phi[i].val].live) for (j = 0; j < X->b[X->phi[i].blk].npred; j++) X->v[x_webof(X, X->phi[i].arg[j])].web = x_webof(X, X->phi[i].val);
    x_numbers(X);
    do {
        again = 0;
        for (more = 1; more; ) {
            more = 0;
            for (i = 0; i < X->n; i++) if (X->d[i] && !x_skip(X, i)) { XVal r; x_shape(X, i, &r); more |= x_lower(X, X->d[i], &r); }
            for (i = 0; i < X->nphi; i++) if (!X->v[X->phi[i].val].repl && X->v[X->phi[i].val].live) for (j = 0; j < X->b[X->phi[i].blk].npred; j++) { XVal r = X->v[X->phi[i].arg[j]]; if (!X->v[X->phi[i].arg[j]].undef) more |= x_lower(X, X->phi[i].val, &r); }
            if (!more) for (i = 1; i < X->nv; i++) if (X->v[i].live && !X->v[i].repl) { /* a register is kept in one way */
                int w = x_webof(X, i);
                XVal *a = &X->v[i], *b = &X->v[w];
                if (i == w || a->sh == SH_TOP || b->sh == SH_TOP) continue;
                if (a->sh != b->sh || (a->sh == SH_S && a->k != b->k)) more |= x_force(X, i) | x_force(X, w);
            }
        }
        for (i = 0; i < X->nb; i++) if (!X->b[i].dead && X->b[i].to > X->b[i].from && X->b[i].nsucc == 2) {
            int t = X->b[i].to - 1;
            if (X->v[X->u[3 * t]].sh >= SH_S) again |= x_diverge(X, i);
        }
        again |= x_shared(X);
    } while (again);
    for (i = 0; i < X->nv; i++) if (X->v[i].sh == SH_TOP) X->v[i].sh = SH_U;
    part = x_alloc(X, (size_t)X->nb * sizeof(int)); /* where lanes part, and the blocks from there to where they meet */
    for (i = 0; i < X->nb; i++) if (X->b[i].varies) part[nregion++] = i;
    region = x_alloc(X, (size_t)(nregion + 1) * (size_t)nw * 4);
    for (i = 0; i < nregion; i++) {
        uint32_t *in = region + i * nw;
        int k, a = part[i], j2 = x_meet(X, a);
        for (k = 0; k < X->b[a].nsucc; k++) if (X->b[a].succ[k] != j2) SETBIT(in, X->b[a].succ[k]);
        for (more = 1; more; ) { more = 0; for (j = 0; j < X->nb; j++) if (BIT(in, j)) for (k = 0; k < X->b[j].nsucc; k++) { int s = X->b[j].succ[k]; if (s != j2 && !BIT(in, s)) { SETBIT(in, s); more |= s < j; } } }
    }
    for (i = 0; i < X->nb; i++) if (!X->b[i].dead && (X->b[i].div || X->b[i].varies)) { /* which block is next */
        int a, best = X->nb;
        for (a = 0; a < nregion; a++) {
            const uint32_t *in = region + a * nw;
            int j2 = x_meet(X, part[a]);
            if (part[a] != i && !BIT(in, i)) continue;
            if (j2 > i && j2 < best) best = j2;
            for (j = i + 1; j < best; j++) if (BIT(in, j)) { best = j; break; } else if (!(j & 31) && !in[j >> 5]) j += 31;
        }
        if (best == X->nb) x_lost(X, "no way on");
        X->b[i].nxt = best;
    }
    for (i = 0; i < X->nb; i++) if (!X->b[i].dead && (X->b[i].div || X->b[i].varies)) {
        XBlk *B = &X->b[i];
        int waits = B->varies;
        for (j = 0; j < B->nsucc; j++) { B->go[j] = B->div && !B->varies && (B->succ[j] <= i || x_direct(X, i, B->succ[j])); waits |= !B->go[j]; }
        if (waits || (B->div && B->entry)) X->b[B->nxt].entry = 1;
    }
}

/* ---- webs: what gets a register; and which ---- */

static void x_touch(XWeb *w, int at) { if (at < w->from) w->from = at; if (at > w->to) w->to = at; }

static void x_webs(X64 *X) {
    int i, j, b, *num = X->num, *home;
    X->w = x_alloc(X, (size_t)(X->nw + 1) * sizeof *X->w);
    home = x_alloc(X, (size_t)(X->nw + 1) * sizeof(int)); /* number of values */
    for (i = 1; i < X->nv; i++) if (X->v[i].live && !X->v[i].repl) {
        XWeb *w = &X->w[num[i]];
        XVal *v = &X->v[i];
        w->cls = X->f->reg[v->reg];
        if (v->sh > w->sh) w->sh = v->sh;
        home[num[i]]++;
        w->konst = home[num[i]] == 1 && v->def >= 0 && (X->ins[v->def].op == I_ICONST || X->ins[v->def].op == I_FCONST) ? v->def + 1 : 0;
        w->from = INT32_MAX; w->to = -1; w->loc[0] = w->loc[1] = -1; w->home = -1;
    }
    for (i = 0; i < X->nv; i++) X->v[i].web = num[i];
    X->saves = x_alloc(X, (size_t)(X->n + 1) * sizeof *X->saves);
    for (b = 0; b < X->nb; b++) if (!X->b[b].dead) {
        uint32_t *t = x_alloc(X, (size_t)X->lw * 4);
        double weight = pow(8, X->b[b].depth);
        for (i = 1; i < X->nw; i++) {
            if (BIT(X->livein + b * X->lw, i)) { x_touch(&X->w[i], 2 * X->b[b].from); X->w[i].used = 1; }
            if (BIT(X->liveout + b * X->lw, i)) x_touch(&X->w[i], 2 * X->b[b].to);
        }
        memcpy(t, X->liveout + b * X->lw, (size_t)X->lw * 4);
        for (i = X->b[b].to - 1; i >= X->b[b].from; i--) if (!x_skip(X, i)) {
            int w = X->v[X->d[i]].web;
            if (X->ins[i].op == I_BARRIER) {
                int n = 0, *l = X->saves[i] = x_alloc(X, (size_t)X->nw * sizeof(int));
                for (j = 1; j < X->nw; j++) if (BIT(t, j) && !X->w[j].konst) { l[n++] = j; X->w[j].save = 1; }
            }
            if (X->d[i] && w) { t[w >> 5] &= ~(1u << (w & 31)); x_touch(&X->w[w], 2 * i + 1); X->w[w].weight += weight; if (X->b[b].div) X->w[w].mask = 1; }
            for (j = 0; j < 3; j++) if (X->u[3 * i + j]) { int q = X->v[X->u[3 * i + j]].web; SETBIT(t, q); x_touch(&X->w[q], 2 * i + 1); X->w[q].weight += weight; } /* + 1: never shares a register with the result */
        }
    }
    for (b = 0; b < X->nb; b++) { /* lanes that have left a loop wait behind it with their values, while others go through all of it again; also from blocks that lie in between, like that of a return */
        int nw = (X->nb + 31) / 32, k, last = b, varies = 0;
        uint32_t *L = X->loops + b * nw;
        if (X->b[b].dead || !BIT(L, b)) continue;
        for (j = b; j < X->nb; j++) if (BIT(L, j)) { last = j; varies |= X->b[j].varies; }
        if (varies) for (j = b; j <= last; j++) if (!X->b[j].dead) for (k = 0; k < X->b[j].nsucc; k++) {
            int s = X->b[j].succ[k];
            if (s > last) for (i = 1; i < X->nw; i++) if (BIT(X->livein + s * X->lw, i)) { x_touch(&X->w[i], 2 * X->b[b].from); x_touch(&X->w[i], 2 * X->b[last].to); }
        }
    }
    for (i = 1; i < X->nw; i++) if (!X->w[i].used || X->w[i].sh != SH_V) X->w[i].mask = 0; /* used in one block only */
}

static const uint8_t x_gprs[] = {3, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
enum { XG = 11, XZ0 = 6, XZ = 26 }; /* zmm0 to zmm5 are for passing use, like rax, rcx and rdx */

static int x_units(const XWeb *w) { return w->sh == SH_V && x_wide(w->cls) ? 2 : 1; }
static int x_isg(const XWeb *w) { return w->sh != SH_V && w->cls < F32; }

static void x_registers(X64 *X) {
    int *order = x_alloc(X, (size_t)X->nw * sizeof(int)), n = 0, i, j, gused[XG] = {0}, zused[XZ] = {0}; /* the web in it */
    for (i = 1; i < X->nw; i++) if (!X->w[i].konst && X->w[i].to >= 0) order[n++] = i;
    for (i = 1; i < n; i++) { int v = order[i]; for (j = i; j > 0 && X->w[order[j - 1]].from > X->w[v].from; j--) order[j] = order[j - 1]; order[j] = v; }
    for (i = 0; i < n; i++) {
        XWeb *w = &X->w[order[i]];
        int g = x_isg(w), *used = g ? gused : zused, cnt = g ? XG : X->avx2 ? 7 : XZ, need = x_units(w), have = 0;
        for (j = 0; j < cnt; j++) { if (used[j] && X->w[used[j]].to < w->from) used[j] = 0; have += !used[j]; }
        while (have < need) { /* the one that is used least goes to memory */
            int worst = order[i];
            double c = w->weight / (w->to - w->from + 1);
            for (j = 0; j < cnt; j++) if (used[j]) { XWeb *q = &X->w[used[j]]; double e = q->weight / (q->to - q->from + 1); if (e < c) { c = e; worst = used[j]; } }
            if (worst == order[i]) break;
            for (j = 0; j < cnt; j++) if (used[j] == worst) { used[j] = 0; have++; }
            X->w[worst].loc[0] = X->w[worst].loc[1] = -1;
        }
        if (have < need) continue;
        for (have = 0, j = 0; j < cnt && have < need; j++) if (!used[j]) { used[j] = order[i]; w->loc[have++] = g ? x_gprs[j] : XZ0 + j; }
    }
}

enum { XBLOCK = 32 };
enum { FR_W = 0, FR_ARGS = 8, FR_E = 16, FR_M = 24, FR_A = 64, FR_B = 192, FR_C = 320, FR_D = 448, FR_PEND = 576 };

static void x_frame(X64 *X) {
    int i;
    X->frame = ALIGN(FR_PEND + 4 * X->nb, 64);
    for (i = 1; i < X->nw; i++) {
        XWeb *w = &X->w[i];
        if (w->konst || w->to < 0 || (w->loc[0] >= 0 && !w->save) || x_isg(w)) continue;
        w->home = X->frame;
        X->frame += 64 * x_units(w);
    }
    for (i = 1; i < X->nw; i++) if (!X->w[i].konst && X->w[i].to >= 0 && (X->w[i].loc[0] < 0 || X->w[i].save) && x_isg(&X->w[i])) { X->w[i].home = X->frame; X->frame += 8; }
    X->frame = ALIGN(X->frame, 64);
    if (X->full) for (i = 1; i < X->n && !X->tmp; i++) { /* might there be a block? See x_block */
        int j, a = X->maddr[i];
        if ((X->ins[i].op != I_LOAD && X->ins[i].op != I_STORE) || X->v[a].sh != SH_S || X->v[a].slot) continue;
        for (j = i - 1; j >= 0 && j > i - 8 && !(X->ins[j].op == X->ins[i].op && X->maddr[j] == a); j--) {}
        if (j >= 0 && j > i - 8) { X->tmp = X->frame; X->frame += XBLOCK * X->vb; }
    }
    X->slotat = x_alloc(X, (size_t)(X->f->nslot + 1) * sizeof(int));
    for (i = 0; i < X->f->nslot; i++) {
        X->slotat[i + 1] = X->frame;
        if (X->f->slot[i].size > 1 << 22 || X->frame > 1 << 28) x_bail(X, "too much private memory");
        X->frame += (int)ALIGN(ALIGN(X->f->slot[i].size, 16) * (X->one ? 1 : XL), 64);
    }
}
