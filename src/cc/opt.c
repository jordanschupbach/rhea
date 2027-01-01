/* Makes the IR of a function faster, for code that runs on this computer:
     places on the stack that are only read and written as whole numbers become registers,
     divisions by constants become multiplications,
     values that are there already are not calculated again, constants are calculated now,
     what does not change in a loop moves in front of it,
     and what nobody uses goes away.
   The IR is not in SSA form, but for the third step every register gets a new name wherever
   it changes or where values from two paths meet, so that equal names mean equal values.
   Name 0 is the memory; what is written there gives it a new name too. */

enum { MEM = 0 };

typedef struct {
    CC *C;
    Func *f;
    int **u, *d;              /* room for the operands and results of one instruction */
    uint8_t *pin;             /* registers that the back end wants to find as they are */
    int *ndef, *def, *use;
    /* blocks */
    int nb, *first, *of;      /* block b: first[b] to first[b + 1] - 1; of: the block of a label */
    int *succ, *sat, *pred, *pat; /* those of b: succ[sat[b]] to succ[sat[b + 1] - 1] */
    int *order, norder, *num; /* reverse postorder; num: the place in it, or -1 */
    int *idom, *pre, *post;
} OX;

#define OP_ROOM(p, n) ((p) = cc_xalloc((p), (size_t)((n) + 1) * sizeof *(p)))

static int op_ijmp(const Func *f, const Ins *i, int *end) { /* the pairs in f->taken where it may go to */
    if (!i->u.i) { *end = f->ntaken; return f->tuser; }
    *end = (int)(i->u.i >> 32);
    return (int)(i->u.i & 0x7fffffff) - 1;
}
static void op_free(OX *X) {
    free(X->first); free(X->of); free(X->succ); free(X->sat); free(X->pred); free(X->pat); free(X->order); free(X->num); free(X->idom); free(X->pre); free(X->post);
    X->first = X->of = X->succ = X->sat = X->pred = X->pat = X->order = X->num = X->idom = X->pre = X->post = NULL;
}

/* Removes what is dead or cannot be reached, and finds the blocks. */
static void op_blocks(OX *X) {
    Func *f = X->f;
    int i, j, n, b, e, again, *stack, ns, *at;
    op_free(X);
    do {
        for (n = 0, i = 0, b = 0; i < f->nins; i++) {
            int op = f->ins[i].op;
            if (op == I_LABEL) b = 0;
            if (b || op == I_DEAD) continue;
            if (h_ends(op) && op != I_BR && op != I_BRZ && op != I_EDGE) b = 1;
            f->ins[n++] = f->ins[i];
        }
        f->nins = n;
        op_free(X);
        OP_ROOM(X->first, f->nins + 1); OP_ROOM(X->of, f->nlabel);
        for (X->nb = 0, i = 0; i < f->nins; i++) {
            if (!i || f->ins[i].op == I_LABEL || h_ends(f->ins[i - 1].op)) X->first[X->nb++] = i;
            if (f->ins[i].op == I_LABEL) X->of[f->ins[i].u.i] = X->nb - 1;
        }
        X->first[X->nb] = f->nins;
        OP_ROOM(X->sat, X->nb);
        for (n = 0, b = 0; b < X->nb; b++) { /* twice: count, then fill */
            Ins *p = &f->ins[X->first[b + 1] - 1];
            X->sat[b] = n;
            if (p->op == I_IJMP) { j = op_ijmp(f, p, &e); n += (e - j) / 2; continue; }
            if (p->op == I_JMP || p->op == I_BR || p->op == I_BRZ || p->op == I_EDGE) n++;
            if (p->op != I_JMP && p->op != I_RET && p->op != I_TRAP && b + 1 < X->nb) n++;
        }
        X->sat[b] = n;
        OP_ROOM(X->succ, n);
        for (n = 0, b = 0; b < X->nb; b++) {
            Ins *p = &f->ins[X->first[b + 1] - 1];
            if (p->op == I_IJMP) { for (j = op_ijmp(f, p, &e); j < e; j += 2) X->succ[n++] = X->of[f->taken[j]]; continue; }
            if (p->op == I_JMP || p->op == I_BR || p->op == I_BRZ || p->op == I_EDGE) X->succ[n++] = X->of[p->u.i];
            if (p->op != I_JMP && p->op != I_RET && p->op != I_TRAP && b + 1 < X->nb) X->succ[n++] = b + 1;
        }
        /* the order: depth first, each block after all that it leads to; then backwards */
        OP_ROOM(X->num, X->nb); OP_ROOM(X->order, X->nb);
        stack = cc_xalloc(NULL, (size_t)(X->nb + 1) * sizeof *stack); at = cc_xalloc(NULL, (size_t)(X->nb + 1) * sizeof *at);
        for (b = 0; b < X->nb; b++) X->num[b] = -1;
        n = X->nb; ns = 0;
        stack[ns++] = 0; X->num[0] = 0; at[0] = X->sat[0];
        while (ns) {
            b = stack[ns - 1];
            if (at[b] < X->sat[b + 1]) { j = X->succ[at[b]++]; if (X->num[j] < 0) { X->num[j] = 0; at[j] = X->sat[j]; stack[ns++] = j; } continue; }
            X->order[--n] = b;
            ns--;
        }
        X->norder = X->nb - n;
        memmove(X->order, X->order + n, (size_t)X->norder * sizeof *X->order);
        for (i = 0; i < X->norder; i++) X->num[X->order[i]] = i;
        for (again = 0, b = 0; b < X->nb; b++) if (X->num[b] < 0) for (i = X->first[b]; i < X->first[b + 1]; i++) if (f->ins[i].op != I_LABEL) { f->ins[i].op = I_DEAD; again = 1; }
        free(stack); free(at);
    } while (again);
    OP_ROOM(X->pat, X->nb); OP_ROOM(X->pred, X->sat[X->nb]);
    memset(X->pat, 0, (size_t)(X->nb + 1) * sizeof *X->pat);
    for (b = 0; b < X->nb; b++) if (X->num[b] >= 0) for (i = X->sat[b]; i < X->sat[b + 1]; i++) X->pat[X->succ[i]]++;
    for (n = 0, b = 0; b <= X->nb; b++) { n += b < X->nb ? X->pat[b] : 0; X->pat[b] = n; }
    for (b = X->nb - 1; b >= 0; b--) if (X->num[b] >= 0) for (i = X->sat[b]; i < X->sat[b + 1]; i++) X->pred[--X->pat[X->succ[i]]] = b;
}

static void op_dominators(OX *X) {
    int i, j, b, changed, *kid, *next, *stack, ns = 0, n = 0;
    OP_ROOM(X->idom, X->nb); OP_ROOM(X->pre, X->nb); OP_ROOM(X->post, X->nb);
    for (b = 0; b < X->nb; b++) X->idom[b] = X->pre[b] = X->post[b] = -1;
    X->idom[0] = 0;
    do {
        changed = 0;
        for (i = 1; i < X->norder; i++) {
            int to = -1;
            b = X->order[i];
            for (j = X->pat[b]; j < X->pat[b + 1]; j++) {
                int p = X->pred[j];
                if (X->idom[p] < 0) continue;
                if (to < 0) { to = p; continue; }
                while (p != to) { while (X->num[p] > X->num[to]) p = X->idom[p]; while (X->num[to] > X->num[p]) to = X->idom[to]; }
            }
            if (X->idom[b] != to) { X->idom[b] = to; changed = 1; }
        }
    } while (changed);
    /* numbers that tell whether one is above another */
    kid = cc_xalloc(NULL, (size_t)(X->nb + 1) * sizeof *kid); next = cc_xalloc(NULL, (size_t)(X->nb + 1) * sizeof *next); stack = cc_xalloc(NULL, (size_t)(X->nb + 1) * sizeof *stack);
    for (b = 0; b < X->nb; b++) kid[b] = next[b] = -1;
    for (i = X->norder - 1; i > 0; i--) { b = X->order[i]; next[b] = kid[X->idom[b]]; kid[X->idom[b]] = b; }
    stack[ns++] = 0; X->pre[0] = n++;
    while (ns) {
        b = stack[ns - 1];
        if (kid[b] >= 0) { j = kid[b]; kid[b] = next[j]; X->pre[j] = n++; stack[ns++] = j; continue; }
        X->post[b] = n++;
        ns--;
    }
    free(kid); free(next); free(stack);
}
static int op_above(const OX *X, int a, int b) { return X->pre[a] <= X->pre[b] && X->post[a] >= X->post[b]; } /* every way to b leads through a */

static void op_pins(OX *X) { /* new registers have none */
    X->pin = cc_xalloc(X->pin, (size_t)X->f->nreg + 1);
    memset(X->pin + X->f->npin, 0, (size_t)(X->f->nreg - X->f->npin) + 1);
    X->f->npin = X->f->nreg;
}
static void op_count(OX *X) {
    Func *f = X->f;
    int i, j, n;
    op_pins(X);
    OP_ROOM(X->ndef, f->nreg); OP_ROOM(X->def, f->nreg); OP_ROOM(X->use, f->nreg);
    memset(X->ndef, 0, (size_t)f->nreg * sizeof *X->ndef);
    memset(X->use, 0, (size_t)f->nreg * sizeof *X->use);
    for (i = 0; i < f->nins; i++) {
        for (n = h_uses(f, &f->ins[i], X->u), j = 0; j < n; j++) X->use[*X->u[j]]++;
        for (n = h_defs(f, &f->ins[i], X->d), j = 0; j < n; j++) { X->ndef[X->d[j]]++; X->def[X->d[j]] = i; }
    }
    for (i = 0; i < f->nreg; i++) if (X->pin[i]) X->use[i]++;
}
static int op_pinned(const OX *X, int r) { return r < X->f->npin && X->pin[r]; }

/* A new list of instructions, while the old one is read. */
typedef struct { Ins *p; int n, cap; } IList;
static Ins *il_put(IList *l, const Ins *i) {
    if (l->n == l->cap) l->p = cc_xalloc(l->p, (size_t)(l->cap = l->cap * 2 + 64) * sizeof *l->p);
    l->p[l->n] = *i;
    return &l->p[l->n++];
}
static Ins *il_new(IList *l, int op, int ty, int d, int a, int b) {
    Ins i;
    memset(&i, 0, sizeof i);
    i.op = (uint8_t)op; i.ty = (uint8_t)ir_class(ty); i.mt = (uint8_t)ty; i.d = d; i.a = a; i.b = b;
    return il_put(l, &i);
}
static int il_op(CC *C, IList *l, int op, int ty, int a, int b) { int d = g_regs(C, ty, 1); il_new(l, op, ty, d, a, b); return d; }
static int il_int(CC *C, IList *l, int ty, int64_t v) { int d = g_regs(C, ty, 1); il_new(l, I_ICONST, ty, d, 0, 0)->u.i = v; return d; }
static int il_cvt(CC *C, IList *l, int from, int to, int a) { int d = g_regs(C, to, 1); Ins *i = il_new(l, I_CVT, to, d, a, 0); i->ty = (uint8_t)to; i->mt = (uint8_t)from; return d; }
static void il_take(OX *X, IList *l) { free(X->f->ins); X->f->ins = l->p; X->f->nins = l->n; X->f->cins = l->cap; }

/* ---- places on the stack ---- */

typedef struct { int slot; int64_t off; } At;
typedef struct { int slot, ins, size, reg; int64_t off; uint8_t flo, whole, mt; } Access; /* whole: it only copies, or writes a constant */

static int op_where(OX *X, int r, At *at) { /* is register r always the same place in a slot? */
    Func *f = X->f;
    int k;
    at->off = 0;
    for (k = 0; k < 20; k++) {
        Ins *p;
        if (X->ndef[r] != 1) return 0;
        p = &f->ins[X->def[r]];
        if (p->op == I_SLOT) { at->slot = (int)p->u.i; at->off += p->sub * 16; return 1; }
        if (p->op == I_MOV) { r = p->a; continue; }
        if (p->op != O_ADD || p->ty != I64 || X->ndef[p->b] != 1 || f->ins[X->def[p->b]].op != I_ICONST) return 0;
        at->off += f->ins[X->def[p->b]].u.i;
        r = p->a;
    }
    return 0;
}
static int op_byplace(const void *a, const void *b) {
    const Access *x = a, *y = b;
    if (x->slot != y->slot) return x->slot < y->slot ? -1 : 1;
    if (x->off != y->off) return x->off < y->off ? -1 : 1;
    if (x->size != y->size) return x->size < y->size ? 1 : -1;
    return x->ins < y->ins ? -1 : x->ins > y->ins;
}

/* One round; returns 1 if it only divided copies, so that another round may do more. */
static int op_slots(OX *X) {
    CC *C = X->C;
    Func *f = X->f;
    uint8_t *known = cc_xalloc(NULL, (size_t)f->nreg + 1), *bad = cc_xalloc(NULL, (size_t)f->nslot + 1), *cut;
    Access *v = NULL;
    int nv = 0, cv = 0, i, j, k, n, divided = 0, *of;
    At *at = cc_xalloc(NULL, (size_t)(f->nreg + 1) * sizeof *at);
    IList l = {0};
    op_count(X);
    memset(bad, 0, (size_t)f->nslot + 1);
    for (i = 1; i < f->nreg; i++) if ((known[i] = (uint8_t)(X->f->reg[i] == I64 && op_where(X, i, &at[i]))) && op_pinned(X, i)) bad[at[i].slot] = 1;
    for (i = 0; i < f->nins; i++) {
        Ins *p = &f->ins[i];
        int mem = p->op == I_LOAD || p->op == I_STORE;
        for (n = h_uses(f, p, X->u), j = 0; j < n; j++) {
            int r = *X->u[j];
            if (!known[r]) continue;
            if (mem && X->u[j] == &p->a && !p->vol && !p->c) {
                Access *a;
                int64_t off = at[r].off + p->u.i;
                if (off < 0 || off + ir_size(p->mt) > f->slot[at[r].slot].size) { bad[at[r].slot] = 1; continue; }
                GROW(v, nv, cv);
                a = &v[nv++];
                memset(a, 0, sizeof *a);
                a->slot = at[r].slot; a->off = off; a->size = ir_size(p->mt); a->ins = i; a->flo = p->mt >= F32; a->mt = p->mt;
                if (p->op == I_LOAD) { Ins *q = p + 1; a->whole = i + 1 < f->nins && q->op == I_STORE && q->b == p->d && q->mt == p->mt && !q->vol && q->a != p->d && X->ndef[p->d] == 1 && X->use[p->d] == 1; }
                else {
                    Ins *q = p - 1;
                    a->whole = i && q->op == I_LOAD && q->d == p->b && q->mt == p->mt && !q->vol && X->ndef[q->d] == 1 && X->use[q->d] == 1;
                    if (!a->whole && p->mt < F32 && X->ndef[p->b] == 1 && f->ins[X->def[p->b]].op == I_ICONST) a->whole = 2;
                    if (!a->whole && (p->mt == U64 || p->mt == I64 || p->mt == F64)) a->whole = 3; /* a number that can be taken apart */
                }
                continue;
            }
            if (((p->op == O_ADD && p->ty == I64 && X->u[j] == &p->a) || p->op == I_MOV) && X->ndef[p->d] == 1 && known[p->d]) continue;
            bad[at[r].slot] = 1;
        }
    }
    if (nv) qsort(v, (size_t)nv, sizeof *v, op_byplace);
    /* numbers that overlap others are divided, if that is easy */
    cut = cc_xalloc(NULL, (size_t)f->nins + 1);
    memset(cut, 0, (size_t)f->nins + 1);
    for (i = 0; i < nv; i = j) {
        int64_t end = v[i].off + v[i].size;
        int same = 1;
        for (j = i + 1; j < nv && v[j].slot == v[i].slot && v[j].off < end; j++) { if (v[j].off != v[i].off || v[j].size != v[i].size) same = 0; if (v[j].off + v[j].size > end) end = v[j].off + v[j].size; }
        if (same || bad[v[i].slot]) continue;
        for (n = 1, k = i; k < j; k++) { /* could that work for all of them? */
            int m, inside = 0;
            for (m = i; m < j; m++) if (v[m].size < v[k].size && v[m].off >= v[k].off && v[m].off < v[k].off + v[k].size) inside = 1;
            if (inside && !v[k].whole) n = 0;
        }
        if (n) for (k = i; k < j; k++) {
            int m;
            for (m = i; m < j; m++) if (v[m].size < v[k].size && v[m].off >= v[k].off && v[m].off < v[k].off + v[k].size) break;
            if (m < j) { Ins *p = &f->ins[v[k].ins]; cut[v[k].ins] = 1; if (v[k].whole == 1) cut[p->op == I_LOAD ? v[k].ins + 1 : v[k].ins - 1] = 1; divided = 1; }
        }
    }
    if (divided) {
        static const uint8_t half[] = {0, 0, 0, U8, U8, U16, U16, U32, U32, U16, U32};
        for (i = 0; i < f->nins; i++) {
            Ins *p = &f->ins[i], q;
            int sz;
            if (!cut[i]) { il_put(&l, p); continue; }
            sz = ir_size(p->mt) / 2;
            q = *p;
            q.mt = half[p->mt]; q.ty = I32;
            if (p->op == I_LOAD) { /* and the store after it */
                Ins s = p[1];
                s.mt = q.mt; s.ty = I32;
                for (k = 0; k < 2; k++) { q.d = s.b = g_regs(C, I32, 1); il_put(&l, &q); il_put(&l, &s); q.u.i += sz; s.u.i += sz; }
                i++;
                continue;
            }
            if (X->ndef[p->b] == 1 && f->ins[X->def[p->b]].op == I_ICONST && p->mt < F32) {
                int64_t c = f->ins[X->def[p->b]].u.i;
                for (k = 0; k < 2; k++) { int64_t w = (int64_t)((uint64_t)c >> (k * sz * 8)); q.b = il_int(C, &l, I32, sz == 4 ? (int32_t)w : sz == 2 ? (int64_t)(uint16_t)w : (int64_t)(uint8_t)w); il_put(&l, &q); q.u.i += sz; }
                continue;
            }
            { /* a word whose halves are wanted */
                int w = p->b;
                if (p->mt == F64) { w = g_regs(C, I64, 1); il_new(&l, I_BITS, I64, w, p->b, 0); }
                q.b = il_cvt(C, &l, I64, I32, w); il_put(&l, &q);
                q.b = il_cvt(C, &l, I64, I32, il_op(C, &l, O_SHR, U64, w, il_int(C, &l, I32, 32))); q.u.i += 4; il_put(&l, &q);
            }
        }
        il_take(X, &l);
        free(known); free(bad); free(at); free(v); free(cut);
        return 1;
    }
    /* the others become registers */
    of = cc_xalloc(NULL, (size_t)(f->nins + 1) * sizeof *of);
    memset(of, 0, (size_t)(f->nins + 1) * sizeof *of);
    for (k = 0; k < 4; k++) { /* what is copied from or to a floating-point number is one */
        for (n = 0, i = 0; i < nv; i = j) {
            int flo = 0, other = 0;
            for (j = i; j < nv && v[j].slot == v[i].slot && v[j].off == v[i].off && v[j].size == v[i].size; j++) if (v[j].whole != 1) { if (v[j].flo) flo = 1; else if (v[j].whole != 2) other = 1; } else if (v[j].flo) flo = 1;
            if (!flo || other || v[i].size < 4) continue;
            for (; i < j; i++) if (v[i].whole == 1 && !v[i].flo) {
                Ins *p = &f->ins[v[i].ins], *q = p->op == I_LOAD ? p + 1 : p - 1, *ld = p->op == I_LOAD ? p : q;
                p->mt = q->mt = p->ty = q->ty = v[i].size == 8 ? F64 : F32;
                f->reg[ld->d] = p->mt;
                v[i].flo = 1; v[i].mt = p->mt; n = 1;
                { int m; for (m = 0; m < nv; m++) if (&f->ins[v[m].ins] == q) { v[m].flo = 1; v[m].mt = p->mt; } }
            }
        }
        if (!n) break;
    }
    for (i = 0; i < nv; i = j) {
        int64_t end = v[i].off + v[i].size;
        int same = 1, flo = 0, t, r;
        for (j = i + 1; j < nv && v[j].slot == v[i].slot && v[j].off < end; j++) { if (v[j].off != v[i].off || v[j].size != v[i].size) same = 0; if (v[j].off + v[j].size > end) end = v[j].off + v[j].size; }
        if (!same || bad[v[i].slot]) continue;
        for (k = i; k < j; k++) flo += v[k].flo ? 1 : v[k].whole == 2 ? 0 : -1;
        t = v[i].size == 8 ? flo > 0 ? F64 : I64 : v[i].size == 4 && flo > 0 ? F32 : I32;
        r = g_regs(C, t, 1);
        for (k = i; k < j; k++) of[v[k].ins] = r;
    }
    for (i = 0; i < f->nins; i++) {
        Ins *p = &f->ins[i];
        int r = of[i], a, b, w;
        if (!r) { il_put(&l, p); continue; }
        if (p->op == I_LOAD) {
            a = f->reg[r]; b = f->reg[p->d];
            if (p->mt < I32) il_new(&l, I_EXT, I32, p->d, r, 0)->mt = p->mt;
            else il_new(&l, a == b ? I_MOV : I_BITS, b, p->d, r, 0);
        } else {
            a = f->reg[p->b]; b = f->reg[r];
            w = p->b;
            il_new(&l, a == b ? I_MOV : I_BITS, b, r, w, 0);
        }
    }
    il_take(X, &l);
    free(known); free(bad); free(at); free(v); free(cut); free(of);
    return 0;
}

/* ---- division by constants ---- */

static uint64_t op_divpow(int n, uint64_t d) { /* 2^n / d, for 64 <= n < 128, without its bits above 2^64 */
    uint64_t r = 0, q = 0;
    int i;
    for (i = n; i >= 0; i--) { /* one binary digit after the other */
        int high = (int)(r >> 63);
        r = r << 1 | (i == n);
        q <<= 1;
        if (high || r >= d) { r -= d; q |= 1; }
    }
    return q;
}

static void op_divisions(OX *X) {
    CC *C = X->C;
    Func *f = X->f;
    IList l = {0};
    int i, any = 0;
    op_count(X);
    for (i = 0; i < f->nins; i++) {
        Ins p = f->ins[i];
        int64_t c;
        uint64_t d;
        int q, w = p.mt >= I64, bits = w ? 64 : 32, uns = p.mt == U32 || p.mt == U64, neg = 0, n = 0, a = p.a;
        if ((p.op != O_DIV && p.op != O_REM) || p.mt >= F32 || p.mt < I32 || X->ndef[p.b] != 1 || f->ins[X->def[p.b]].op != I_ICONST) { il_put(&l, &p); continue; }
        c = f->ins[X->def[p.b]].u.i;
        if (!w) c = uns ? (int64_t)(uint32_t)c : (int32_t)c;
        if (!uns && c < 0) { neg = 1; d = 0 - (uint64_t)c; } else d = (uint64_t)c;
        if (d < 2 || (!(d & (d - 1)) && !neg) || (!uns && d >> (bits - 1))) { il_put(&l, &p); continue; }
        any = 1;
        while (n < 64 && (uint64_t)1 << n < d) n++;
        if (!(d & (d - 1))) q = il_op(C, &l, O_DIV, p.mt, a, il_int(C, &l, p.mt, (int64_t)d)); /* a power of 2, but negative */
        else if (!w && uns) { /* the upper half of a * (2^64 / d + 1) */
            int wide = il_cvt(C, &l, U32, U64, a);
            q = il_cvt(C, &l, I64, I32, il_op(C, &l, I_MULHI, U64, wide, il_int(C, &l, I64, (int64_t)(op_divpow(64, d) + 1))));
        } else if (!w) {
            int wide = il_cvt(C, &l, I32, I64, a);
            uint64_t m = ((uint64_t)1 << (31 + n)) / d + 1;
            q = il_op(C, &l, O_MUL, I64, wide, il_int(C, &l, I64, (int64_t)m));
            q = il_cvt(C, &l, I64, I32, il_op(C, &l, O_SHR, I64, q, il_int(C, &l, I32, 31 + n)));
            q = il_op(C, &l, O_SUB, I32, q, il_op(C, &l, O_SHR, I32, a, il_int(C, &l, I32, 31)));
        } else if (uns) {
            int t = il_op(C, &l, I_MULHI, U64, a, il_int(C, &l, I64, (int64_t)(op_divpow(64 + n, d) + 1)));
            q = il_op(C, &l, O_SHR, U64, il_op(C, &l, O_SUB, U64, a, t), il_int(C, &l, I32, 1));
            q = il_op(C, &l, O_ADD, U64, q, t);
            if (n > 1) q = il_op(C, &l, O_SHR, U64, q, il_int(C, &l, I32, n - 1));
        } else {
            q = il_op(C, &l, I_MULHI, I64, a, il_int(C, &l, I64, (int64_t)(op_divpow(63 + n, d) + 1)));
            q = il_op(C, &l, O_ADD, I64, q, a);
            q = il_op(C, &l, O_SHR, I64, q, il_int(C, &l, I32, n - 1));
            q = il_op(C, &l, O_SUB, I64, q, il_op(C, &l, O_SHR, I64, a, il_int(C, &l, I32, 63)));
        }
        if (neg && p.op == O_DIV) q = il_op(C, &l, O_NEG, p.mt, q, 0);
        if (p.op == O_REM) q = il_op(C, &l, O_SUB, p.mt, a, il_op(C, &l, O_MUL, p.mt, q, il_int(C, &l, p.mt, (int64_t)d)));
        il_new(&l, I_MOV, p.ty, p.d, q, 0);
    }
    if (any) il_take(X, &l); else free(l.p);
}

/* ---- values ---- */

typedef struct { int next, bucket, d, dname, a, b, c, an, bn, cn, mem; uint8_t op, ty, mt, sub; int64_t i; } Expr;
typedef struct { int what, i, old; } Undo; /* what: 0 the name of register i, 1 an expression */
typedef struct {
    OX *X;
    uint8_t *var;               /* registers that change, or that may have no value */
    int *cur;                   /* their names now; the name of any other register is its number */
    int nname, cname, *from, *fname; /* a name whose value was copied from this register, which had that name */
    Expr *e; int ne, ce;
    int bucket[1024];
    Undo *undo; int nundo, cundo;
    IList consts;               /* constants and addresses, which go to the beginning */
    int cbucket[256], *cnext; int cconsts;
    int recent[16], nrecent;    /* loads and stores in e whose values may outlive a store */
    int *made;                  /* the expression that made a register, or -1 */
    IList more; int *moreat, cmoreat; /* new instructions, and before which one they go */
} VX;

static int ov_name(VX *V, int r) { return r >= V->X->f->npin ? -2 - r : V->var[r] ? V->cur[r] : r; } /* negative: a constant of the pool */
static int ov_newname(VX *V) {
    if (V->nname == V->cname) { V->cname = V->cname * 2 + 64; V->from = cc_xalloc(V->from, (size_t)V->cname * sizeof *V->from); V->fname = cc_xalloc(V->fname, (size_t)V->cname * sizeof *V->fname); }
    V->from[V->nname] = 0;
    return V->nname++;
}
static void ov_undo(VX *V, int what, int i, int old) { GROW(V->undo, V->nundo, V->cundo); V->undo[V->nundo].what = what; V->undo[V->nundo].i = i; V->undo[V->nundo++].old = old; }
static void ov_change(VX *V, int r) { ov_undo(V, 0, r, V->cur[r]); V->cur[r] = ov_newname(V); }

static Ins *ov_const(VX *V, int r) { /* what defines r, if that is a constant */
    OX *X = V->X;
    Ins *p;
    if (r >= X->f->npin) { int k = -1 - X->def[r]; if (k < 0) return NULL; p = &V->consts.p[k]; } else { if (X->ndef[r] != 1 || V->var[r]) return NULL; p = X->def[r] < 0 ? &V->consts.p[-1 - X->def[r]] : &X->f->ins[X->def[r]]; }
    return p->op == I_ICONST || p->op == I_FCONST ? p : NULL;
}
static int ov_isint(VX *V, int r, int64_t *v) { Ins *p = r ? ov_const(V, r) : NULL; if (!p || p->op != I_ICONST) return 0; *v = p->ty == I64 ? p->u.i : (int32_t)p->u.i; return 1; }

static int ov_pool(VX *V, const Ins *p) { /* the register that has this constant or address, all through the function */
    OX *X = V->X;
    Ins q;
    int64_t bits;
    int k, h, r;
    memset(&q, 0, sizeof q);
    q.op = p->op; q.ty = (uint8_t)ir_class(p->ty); q.mt = q.ty; q.sub = p->op == I_SLOT ? p->sub : 0; q.u = p->u;
    if (q.op == I_ICONST && q.ty == I32) q.u.i = (int32_t)q.u.i;
    if (q.op == I_FCONST && q.ty == F32) q.u.f = (float)q.u.f;
    memcpy(&bits, &q.u, 8);
    h = (int)((uint64_t)(bits * 0x9e3779b97f4a7c15u + (uint64_t)q.op * 77 + q.ty) >> 56);
    for (k = V->cbucket[h]; k >= 0; k = V->cnext[k]) { Ins *c = &V->consts.p[k]; if (c->op == q.op && c->ty == q.ty && c->sub == q.sub && !memcmp(&c->u, &q.u, 8)) return c->d; }
    r = q.d = g_regs(X->C, q.ty, 1);
    X->def = cc_xalloc(X->def, (size_t)(r + 2) * sizeof *X->def);
    X->def[r] = -1 - V->consts.n;
    if (V->consts.n == V->cconsts) V->cnext = cc_xalloc(V->cnext, (size_t)(V->cconsts = V->cconsts * 2 + 64) * sizeof *V->cnext);
    V->cnext[V->consts.n] = V->cbucket[h];
    V->cbucket[h] = V->consts.n;
    il_put(&V->consts, &q);
    return r;
}
static int ov_int(VX *V, int ty, int64_t v) { Ins q; memset(&q, 0, sizeof q); q.op = I_ICONST; q.ty = (uint8_t)ir_class(ty); q.u.i = v; return ov_pool(V, &q); }
static void ov_mov(Ins *p, int r) { p->op = I_MOV; p->ty = p->mt = (uint8_t)ir_class(p->ty); p->a = r; p->b = p->c = 0; p->sub = 0; p->u.i = 0; }

static Ins *ov_whole(VX *V, int r, int op) { /* the instruction that made r, if its operands are still what they were */
    OX *X = V->X;
    Ins *p;
    if (r >= X->f->npin || V->var[r] || X->ndef[r] != 1 || X->def[r] < 0) return NULL;
    p = &X->f->ins[X->def[r]];
    if (p->op != op || (p->a < X->f->npin && V->var[p->a]) || (p->b && p->b < X->f->npin && V->var[p->b])) return NULL;
    return p;
}

static int64_t ov_ext(int mt, int64_t v) { return mt == I8 ? (int8_t)v : mt == U8 ? (uint8_t)v : mt == I16 ? (int16_t)v : mt == U16 ? (int64_t)(uint16_t)v : (int32_t)v; }

/* Integers whose value is known now; returns 0 if it is not. */
static int ov_foldint(int op, int mt, int64_t a, int64_t b, int64_t *r) {
    int w = mt >= I64, uns = mt == U32 || mt == U64;
    uint64_t x = w ? (uint64_t)a : (uint32_t)a, y = w ? (uint64_t)b : (uint32_t)b;
    if (!w) { a = (int32_t)a; b = (int32_t)b; }
    switch (op) {
    case O_ADD: *r = (int64_t)(x + y); return 1;
    case O_SUB: *r = (int64_t)(x - y); return 1;
    case O_MUL: *r = (int64_t)(x * y); return 1;
    case O_AND: *r = (int64_t)(x & y); return 1;
    case O_OR: *r = (int64_t)(x | y); return 1;
    case O_XOR: *r = (int64_t)(x ^ y); return 1;
    case O_SHL: *r = (int64_t)(x << (b & (w ? 63 : 31))); return 1;
    case O_SHR: *r = uns ? (int64_t)(x >> (b & (w ? 63 : 31))) : a >> (b & (w ? 63 : 31)); return 1;
    case O_DIV: case O_REM:
        if (!y || (!uns && b == -1)) return 0;
        *r = uns ? (int64_t)(op == O_DIV ? x / y : x % y) : op == O_DIV ? a / b : a % b;
        return 1;
    case O_EQ: *r = x == y; return 1;
    case O_NE: *r = x != y; return 1;
    case O_LT: *r = uns ? x < y : a < b; return 1;
    case O_LE: *r = uns ? x <= y : a <= b; return 1;
    case O_GT: *r = uns ? x > y : a > b; return 1;
    case O_GE: *r = uns ? x >= y : a >= b; return 1;
    }
    return 0;
}

static void ov_simplify(VX *V, Ins *p) {
    static const uint8_t swap[] = {O_EQ, O_NE, O_GT, O_GE, O_LT, O_LE}, not[] = {O_NE, O_EQ, O_GE, O_GT, O_LE, O_LT};
    int64_t a, b, r;
    int ka, kb;
    Ins *q, *k, *m;
    double x, y, z;
    if (p->op == I_BR || p->op == I_BRZ) {
        if (ov_isint(V, p->a, &a)) { if ((a != 0) == (p->op == I_BR)) { p->op = I_JMP; p->a = 0; } else p->op = I_DEAD; return; }
        while ((q = ov_whole(V, p->a, O_NE)) != NULL || (q = ov_whole(V, p->a, O_EQ)) != NULL) { /* if (x != 0) */
            if (q->mt >= F32 || (q->mt >= I64 && !V->X->C->host) || !ov_isint(V, q->b, &b) || b) break; /* kernels test 32 bits */
            if (q->op == O_EQ) p->op = p->op == I_BR ? I_BRZ : I_BR;
            p->a = q->a;
        }
        return;
    }
    if (p->op <= O_GE && p->mt < F32) {
        int w = p->mt >= I64;
        ka = ov_isint(V, p->a, &a); kb = ov_isint(V, p->b, &b);
        if (ka && kb && ov_foldint(p->op, p->mt, a, b, &r)) { ov_mov(p, ov_int(V, p->ty, r)); return; }
        if (ka && !kb && (p->op == O_ADD || p->op == O_MUL || p->op == O_AND || p->op == O_OR || p->op == O_XOR || ISCMP(p->op))) { /* constants stand on the right */
            int t = p->a; p->a = p->b; p->b = t;
            if (ISCMP(p->op)) p->op = swap[p->op - O_EQ];
            b = a; kb = 1; ka = 0;
        }
        if (kb) {
            if (p->op == O_SUB && b != INT64_MIN && (w || b != INT32_MIN)) { p->op = O_ADD; p->b = ov_int(V, p->ty, b = -b); }
            switch (p->op) {
            case O_ADD: case O_OR: case O_XOR: case O_SHL: case O_SHR:
                if (!b) { ov_mov(p, p->a); return; }
                if ((p->op == O_ADD || p->op == O_XOR || p->op == O_OR) && (q = ov_whole(V, p->a, p->op)) != NULL && (q->mt >= I64) == w && ov_isint(V, q->b, &a) && ov_foldint(p->op, p->mt, a, b, &r)) { p->a = q->a; p->b = ov_int(V, p->ty, r); if (!w ? !(int32_t)r : !r) ov_mov(p, p->a); }
                break;
            case O_MUL:
                if (!b) { ov_mov(p, ov_int(V, p->ty, 0)); return; }
                if (b == 1) { ov_mov(p, p->a); return; }
                if ((q = ov_whole(V, p->a, O_MUL)) != NULL && (q->mt >= I64) == w && ov_isint(V, q->b, &a) && ov_foldint(O_MUL, p->mt, a, b, &r)) { p->a = q->a; p->b = ov_int(V, p->ty, r); }
                break;
            case O_DIV: if (b == 1) { ov_mov(p, p->a); return; } break;
            case O_REM: if (b == 1) { ov_mov(p, ov_int(V, p->ty, 0)); return; } break;
            case O_AND:
                if (!b) { ov_mov(p, ov_int(V, p->ty, 0)); return; }
                if (b == -1) { ov_mov(p, p->a); return; }
                if ((q = ov_whole(V, p->a, O_AND)) != NULL && (q->mt >= I64) == w && ov_isint(V, q->b, &a)) { p->a = q->a; p->b = ov_int(V, p->ty, a & b); }
                break;
            case O_EQ: case O_NE:
                if (!b && !w) { /* of a comparison */
                    int o;
                    for (o = O_EQ; o <= O_GE; o++) if ((q = ov_whole(V, p->a, o)) != NULL) break;
                    if (o > O_GE) break;
                    if (p->op == O_NE) { ov_mov(p, p->a); return; }
                    if (q->mt >= F32 && o > O_NE) break;
                    p->op = not[o - O_EQ]; p->mt = q->mt; p->a = q->a; p->b = q->b;
                }
                break;
            }
            return;
        }
        if (p->a == p->b && ov_name(V, p->a) == ov_name(V, p->b)) {
            if (p->op == O_SUB || p->op == O_XOR) { ov_mov(p, ov_int(V, p->ty, 0)); return; }
            if (p->op == O_AND || p->op == O_OR) { ov_mov(p, p->a); return; }
            if (ISCMP(p->op)) { ov_mov(p, ov_int(V, I32, p->op == O_EQ || p->op == O_LE || p->op == O_GE)); return; }
        }
        return;
    }
    if (p->op <= O_GE) { /* floating-point numbers, if the result is an ordinary one */
        if (!(k = ov_const(V, p->a)) || !(m = ov_const(V, p->b)) || k->op != I_FCONST || m->op != I_FCONST) return;
        x = k->u.f; y = m->u.f;
        if (x != x || y != y) return;
        if (ISCMP(p->op)) { ov_mov(p, ov_int(V, I32, p->op == O_EQ ? x == y : p->op == O_NE ? x != y : p->op == O_LT ? x < y : p->op == O_LE ? x <= y : p->op == O_GT ? x > y : x >= y)); return; }
        if (p->op == O_DIV && y == 0) return;
        if (p->ty == F32) { volatile float g = (float)x, h = (float)y, i = p->op == O_ADD ? g + h : p->op == O_SUB ? g - h : p->op == O_MUL ? g * h : g / h; z = i; }
        else { volatile double g = x, h = y, i = p->op == O_ADD ? g + h : p->op == O_SUB ? g - h : p->op == O_MUL ? g * h : g / h; z = i; }
        if (!isfinite(z) || (z != 0 && fabs(z) < (p->ty == F32 ? 0x1p-126 : 0x1p-1022))) return;
        { Ins c; memset(&c, 0, sizeof c); c.op = I_FCONST; c.ty = p->ty; c.u.f = z; ov_mov(p, ov_pool(V, &c)); }
        return;
    }
    switch (p->op) {
    case O_NEG: case O_NOT:
        if (p->mt < F32 && ov_isint(V, p->a, &a)) ov_mov(p, ov_int(V, p->ty, p->op == O_NEG ? (int64_t)(0 - (uint64_t)a) : ~a));
        else if ((k = ov_const(V, p->a)) != NULL && k->op == I_FCONST && k->u.f == k->u.f) { Ins c = *k; c.u.f = -c.u.f; ov_mov(p, ov_pool(V, &c)); }
        break;
    case I_EXT:
        if (ov_isint(V, p->a, &a)) { ov_mov(p, ov_int(V, I32, ov_ext(p->mt, a))); break; }
        if ((q = ov_whole(V, p->a, I_EXT)) != NULL && q->mt == p->mt) { ov_mov(p, p->a); break; }
        if (p->a < V->X->f->npin && !V->var[p->a] && V->X->def[p->a] >= 0) { /* a load has done it, and comparisons give 0 or 1 */
            q = &V->X->f->ins[V->X->def[p->a]];
            if ((q->op == I_LOAD && q->mt == p->mt) || (q->op >= O_EQ && q->op <= O_GE)) ov_mov(p, p->a);
        }
        break;
    case I_CVT:
        if (p->mt < F32 && ov_isint(V, p->a, &a)) {
            if (p->ty < F32) ov_mov(p, ov_int(V, p->ty, p->ty <= U32 ? (int32_t)a : p->mt == U32 ? (int64_t)(uint32_t)a : a));
            else if (p->mt != U64 || a >= 0) { Ins c; memset(&c, 0, sizeof c); if (p->mt == U32) a = (uint32_t)a; c.op = I_FCONST; c.ty = p->ty; c.u.f = p->ty == F32 ? (float)a : (double)a; ov_mov(p, ov_pool(V, &c)); }
        } else if (p->ty <= U32 && p->mt >= I64 && p->mt < F32 && (q = ov_whole(V, p->a, I_CVT)) != NULL && q->mt <= U32) ov_mov(p, q->a); /* there and back */
        else if (p->ty == F64 && p->mt == F32 && (k = ov_const(V, p->a)) != NULL && k->u.f == k->u.f) { Ins c = *k; c.ty = F64; ov_mov(p, ov_pool(V, &c)); }
        else if (p->ty == F32 && p->mt == F64 && (k = ov_const(V, p->a)) != NULL && (double)(float)k->u.f == k->u.f) { Ins c = *k; c.ty = F32; ov_mov(p, ov_pool(V, &c)); }
        break;
    case I_BITS:
        if ((k = ov_const(V, p->a)) != NULL) {
            Ins c;
            union { int64_t i; double f; int32_t j; float g; } t;
            memset(&c, 0, sizeof c);
            t.i = 0;
            if (k->op == I_ICONST) {
                if (p->ty < F32) { ov_mov(p, p->a); break; }
                t.i = k->u.i;
                c.op = I_FCONST; c.ty = p->ty; c.u.f = p->ty == F64 ? t.f : (double)t.g;
                if (c.u.f == c.u.f) ov_mov(p, ov_pool(V, &c));
            } else if (p->ty < F32 && k->u.f == k->u.f) { if (k->ty == F64) t.f = k->u.f; else t.g = (float)k->u.f; ov_mov(p, ov_int(V, p->ty, k->ty == F64 ? t.i : (int64_t)t.j)); }
        } else if ((q = ov_whole(V, p->a, I_BITS)) != NULL && V->X->f->reg[q->a] == V->X->f->reg[p->d]) ov_mov(p, q->a);
        break;
    case I_F2H: if ((q = ov_whole(V, p->a, I_H2F)) != NULL) ov_mov(p, q->a); break; /* there and back */
    case I_SEL:
        if (ov_isint(V, p->a, &a)) ov_mov(p, a ? p->b : p->c);
        else if (p->b == p->c && ov_name(V, p->b) == ov_name(V, p->c)) ov_mov(p, p->b);
        break;
    }
}

static int ov_hash(const Expr *e) {
    uint64_t h = (uint64_t)e->op * 31 + e->mt;
    h = h * 1000003 + (uint64_t)(unsigned)e->an; h = h * 1000003 + (uint64_t)(unsigned)e->bn; h = h * 1000003 + (uint64_t)(unsigned)e->cn; h = h * 1000003 + (uint64_t)e->i; h = h * 1000003 + (uint64_t)(unsigned)e->mem;
    return (int)((h ^ h >> 20 ^ h >> 40) & 1023);
}
static void ov_enter(VX *V, Expr *e) {
    int h = ov_hash(e);
    GROW(V->e, V->ne, V->ce);
    e->bucket = h;
    e->next = V->bucket[h];
    V->bucket[h] = V->ne;
    V->e[V->ne] = *e;
    ov_undo(V, 1, V->ne++, 0);
}
static int ov_find(VX *V, const Expr *e) { /* the register that has this value */
    int k;
    for (k = V->bucket[ov_hash(e)]; k >= 0; k = V->e[k].next) {
        Expr *x = &V->e[k];
        if (x->op == e->op && x->ty == e->ty && x->mt == e->mt && x->sub == e->sub && x->an == e->an && x->bn == e->bn && x->cn == e->cn && x->i == e->i && x->mem == e->mem && ov_name(V, x->d) == x->dname) return x->d;
    }
    return 0;
}

static Ins *ov_base(VX *V, int r) { /* I_SLOT or I_GLOBAL, if that is what the address r comes from */
    OX *X = V->X;
    Ins *p;
    if (r >= X->f->npin) { if (X->def[r] >= 0) return NULL; p = &V->consts.p[-1 - X->def[r]]; } else { if (V->var[r] || X->ndef[r] != 1) return NULL; p = X->def[r] < 0 ? &V->consts.p[-1 - X->def[r]] : &X->f->ins[X->def[r]]; }
    return p->op == I_SLOT || p->op == I_GLOBAL ? p : NULL;
}
static void ov_remember(VX *V, int k) { if (V->nrecent == 16) { memmove(V->recent, V->recent + 1, 15 * sizeof *V->recent); V->nrecent--; } V->recent[V->nrecent++] = k; }
static void ov_load(VX *V, Expr *e, const Ins *p) { memset(e, 0, sizeof *e); e->op = I_LOAD; e->ty = (uint8_t)ir_class(p->ty); e->mt = p->mt; e->a = p->a; e->an = ov_name(V, p->a); e->i = p->u.i; e->mem = ov_name(V, MEM); }

static void ov_store(VX *V, const Ins *p) { /* the memory changes, but not where it is certain that something else is */
    int keep[16], n = V->nrecent, i;
    Ins *base = ov_base(V, p->a);
    memcpy(keep, V->recent, sizeof keep);
    V->nrecent = 0;
    ov_change(V, MEM);
    for (i = 0; i < n; i++) {
        Expr e = V->e[keep[i]];
        Ins *other = ov_base(V, e.a);
        int apart = e.an == ov_name(V, p->a) && (e.i + ir_size(e.mt) <= p->u.i || p->u.i + ir_size(p->mt) <= e.i);
        if (base && other && (base->op != other->op || base->u.i != other->u.i) && !(base->op == I_GLOBAL && other->op == I_GLOBAL)) apart = 1;
        if (!apart || ov_name(V, e.d) != e.dname) continue;
        e.mem = ov_name(V, MEM);
        ov_enter(V, &e);
        ov_remember(V, V->ne - 1);
    }
    if (p->mt >= I32) { /* what was written can be read */
        Expr e;
        ov_load(V, &e, p);
        e.d = p->b; e.dname = ov_name(V, p->b);
        if (e.mt == U32) e.mt = I32;
        if (e.mt == U64) e.mt = I64;
        ov_enter(V, &e);
        ov_remember(V, V->ne - 1);
    }
}

/* Constants in an address move into the instruction that uses it: x[i + 1] and x[i + 2] have
   the same address then, 4 and 8 bytes further on. Only for numbers of 64 bits, where it makes
   no difference which sum wraps around. */
static int ov_make(VX *V, int at, int op, int ty, int a, int b) { /* a new instruction before number `at`, or the register that has its value */
    OX *X = V->X;
    Expr e;
    Ins q;
    int r;
    memset(&e, 0, sizeof e);
    e.op = (uint8_t)op; e.ty = (uint8_t)ty; e.mt = I64; e.an = ov_name(V, a); e.bn = ov_name(V, b);
    if ((op == O_ADD || op == O_MUL) && e.an > e.bn) { int t = e.an; e.an = e.bn; e.bn = t; }
    if ((r = ov_find(V, &e)) != 0 && X->f->reg[r] == X->f->reg[a]) return r;
    memset(&q, 0, sizeof q);
    q.op = (uint8_t)op; q.ty = q.mt = (uint8_t)ty; q.a = a; q.b = b; q.d = r = g_regs(X->C, I64, 1);
    X->def = cc_xalloc(X->def, (size_t)(r + 2) * sizeof *X->def);
    X->def[r] = 0; /* no constant */
    if (V->more.n == V->cmoreat) V->moreat = cc_xalloc(V->moreat, (size_t)(V->cmoreat = V->cmoreat * 2 + 64) * sizeof *V->moreat);
    V->moreat[V->more.n] = at;
    il_put(&V->more, &q);
    e.d = r; e.dname = ov_name(V, r); e.a = a; e.b = b;
    ov_enter(V, &e);
    return r;
}
static int ov_strip(VX *V, int at, int r, int depth, int64_t *c) { /* r without its constants, which are added to c */
    Expr e;
    int k, a, b, an, bn;
    int64_t ca = 0, cb = 0, v;
    if (depth > 8 || r >= V->X->f->npin || (k = V->made[r]) < 0 || k >= V->ne) return r;
    e = V->e[k]; /* ov_make moves them */
    if (e.d != r || e.dname != ov_name(V, r) || ir_class(e.ty) != I64 || e.mt != I64) return r;
    an = ov_name(V, e.a); bn = ov_name(V, e.b);
    if (!((an == e.an && bn == e.bn) || (an == e.bn && bn == e.an))) return r; /* an operand has changed since */
    switch (e.op) {
    case O_ADD:
        if (ov_isint(V, e.b, &v)) { a = ov_strip(V, at, e.a, depth + 1, &ca); *c += ca + v; return a; }
        a = ov_strip(V, at, e.a, depth + 1, &ca); b = ov_strip(V, at, e.b, depth + 1, &cb);
        if (a == e.a && b == e.b) return r;
        *c += ca + cb;
        return ov_make(V, at, O_ADD, e.ty, a, b);
    case O_SUB:
        a = ov_strip(V, at, e.a, depth + 1, &ca); b = ov_strip(V, at, e.b, depth + 1, &cb);
        if (a == e.a && b == e.b) return r;
        *c += ca - cb;
        return ov_make(V, at, O_SUB, e.ty, a, b);
    case O_SHL: case O_MUL:
        if (!ov_isint(V, e.b, &v) || (e.op == O_SHL ? v < 0 || v > 40 : v > 1ll << 40 || v < -(1ll << 40))) return r;
        a = ov_strip(V, at, e.a, depth + 1, &ca);
        if (a == e.a || ca > 1 << 20 || ca < -(1 << 20)) return r;
        *c += e.op == O_SHL ? ca * (1ll << v) : ca * v;
        return ov_make(V, at, e.op, e.ty, a, e.b);
    }
    return r;
}
static void ov_address(VX *V, int at) {
    Ins p = V->X->f->ins[at];
    int64_t c = 0;
    int a = ov_strip(V, at, p.a, 0, &c), t;
    Ins *base;
    if (a == p.a) return;
    if (p.u.i + c > 1 << 28 || p.u.i + c < -(1 << 28)) return;
    /* a place in an array on the stack, whose number is known: the back end sees best if it is below the array or above it */
    base = ov_base(V, a);
    if (base && base->op == I_SLOT && (p.u.i + c < 0 || p.u.i + c >= V->X->f->slot[base->u.i].size)) return;
    t = V->X->f->ins[at].op;
    if (t == I_LOAD || t == I_STORE) { V->X->f->ins[at].a = a; V->X->f->ins[at].u.i += c; }
}

static void ov_ins(VX *V, int at) {
    OX *X = V->X;
    Func *f = X->f;
    Ins *p = &f->ins[at];
    int j, n, k;
    Expr e;
    if (p->op == I_DEAD || p->op == I_LABEL) return;
    if ((p->op == I_ICONST || p->op == I_FCONST || p->op == I_SLOT || p->op == I_GLOBAL) && !op_pinned(X, p->d) && !V->var[p->d]) {
        int r = ov_pool(V, p);
        V->from[p->d] = r; V->fname[p->d] = ov_name(V, r);
        return;
    }
    for (n = h_uses(f, p, X->u), j = 0; j < n; j++) {
        int *u = X->u[j], m;
        if (op_pinned(X, *u)) continue;
        for (k = 0; k < 10 && (m = ov_name(V, *u)) > 0 && V->from[m] && ov_name(V, V->from[m]) == V->fname[m] && V->from[m] != *u; k++) *u = V->from[m];
    }
    ov_simplify(V, p);
    if (!X->C->host && (p->op == I_LOAD || p->op == I_STORE)) { ov_address(V, at); p = &f->ins[at]; }
    memset(&e, 0, sizeof e);
    e.op = I_LABEL; /* none: 0 is O_ADD */
    if (p->op == I_LOAD && !p->vol) {
        Ins *b = ov_base(V, p->a);
        ov_load(V, &e, p);
        if (e.mt == U32) e.mt = I32;
        if (e.mt == U64) e.mt = I64;
        if (b && b->op == I_GLOBAL && X->C->glob[b->u.i].readonly && X->C->glob[b->u.i].def && !X->C->glob[b->u.i].weak) e.mem = -1;
    } else if (p->op != I_LOAD && p->op != I_MOV && h_pure(p) && p->d && p->op != I_FADDR && p->op != I_CTX) {
        e.op = p->op; e.ty = p->ty; e.mt = p->op <= O_NOT || p->op == I_EXT || p->op == I_CVT || p->op == I_MULHI ? p->mt : 0; e.sub = p->sub; e.i = p->u.i;
        if ((p->op == O_ADD || p->op == O_SUB || p->op == O_MUL || (p->op >= O_AND && p->op <= O_SHL) || p->op == O_EQ || p->op == O_NE) && (e.mt == U32 || e.mt == U64)) e.mt--;
        e.an = p->a ? ov_name(V, p->a) : 0; e.bn = p->b ? ov_name(V, p->b) : 0; e.cn = p->c ? ov_name(V, p->c) : 0;
        if ((p->op == O_ADD || p->op == O_MUL || p->op == O_AND || p->op == O_OR || p->op == O_XOR || p->op == O_EQ || p->op == O_NE) && e.an > e.bn) { int t = e.an; e.an = e.bn; e.bn = t; }
    }
    if (e.op != I_LABEL && (k = ov_find(V, &e)) != 0 && f->reg[k] == f->reg[p->d]) { p->ty = f->reg[p->d]; ov_mov(p, k); e.op = I_LABEL; }
    if (p->op == I_STORE) { if (p->vol) { ov_change(V, MEM); V->nrecent = 0; } else ov_store(V, p); }
    else if (p->op == I_CALL || p->op == I_ASM || p->op == I_ATOM || p->op == I_X87 || p->op == I_FENCE || p->op == I_BARRIER || p->op == I_ALLOCA || (p->op == I_LOAD && p->vol)) { ov_change(V, MEM); V->nrecent = 0; }
    { int src = p->op == I_MOV ? p->a : 0, sname = src ? ov_name(V, src) : 0;
    for (n = h_defs(f, p, X->d), j = 0; j < n; j++) if (V->var[X->d[j]]) ov_change(V, X->d[j]);
    if (src && src != p->d && !op_pinned(X, src) && !op_pinned(X, p->d)) { int m = ov_name(V, p->d); if (ov_name(V, src) == sname) { V->from[m] = src; V->fname[m] = sname; } } }
    if (e.op != I_LABEL) {
        e.d = p->d; e.dname = ov_name(V, p->d); e.a = p->a; e.b = p->b;
        /* i = i + 1: the operand has changed, so the key, which has its old name, still tells the truth */
        ov_enter(V, &e);
        if (p->d < f->npin) V->made[p->d] = V->ne - 1;
        if (e.op == I_LOAD && e.mem >= 0) ov_remember(V, V->ne - 1);
    }
}

static void op_values(OX *X) {
    Func *f = X->f;
    VX V;
    int i, j, k, n, b, *phi, *pnext = NULL, *pvar = NULL, np = 0, cp = 0, *front, *fnext = NULL, *fblock = NULL, nf = 0, cf = 0, *work, nwork, *mark, *has, *kid, *next, *stack, *since, ns = 0;
    int *defs, *dnext = NULL, *dblock = NULL, nd = 0, cd = 0;
    memset(&V, 0, sizeof V);
    op_blocks(X);
    op_dominators(X);
    op_count(X);
    V.X = X;
    V.var = cc_xalloc(NULL, (size_t)f->nreg + 1);
    V.cur = cc_xalloc(NULL, (size_t)(f->nreg + 1) * sizeof *V.cur);
    for (i = 0; i < 1024; i++) V.bucket[i] = -1;
    for (i = 0; i < 256; i++) V.cbucket[i] = -1;
    defs = cc_xalloc(NULL, (size_t)(f->nreg + 1) * sizeof *defs);
    for (i = 0; i < f->nreg; i++) { V.var[i] = X->ndef[i] != 1; V.cur[i] = i; defs[i] = -1; }
    V.var[MEM] = 1;
    V.made = cc_xalloc(NULL, (size_t)(f->nreg + 1) * sizeof *V.made);
    for (i = 0; i <= f->nreg; i++) V.made[i] = -1;
    /* a register that is read where it may have no value yet: not simple either */
    { int *where = cc_xalloc(NULL, (size_t)(f->nreg + 1) * sizeof *where);
    for (i = 0; i < f->nreg; i++) where[i] = -1;
    for (b = 0; b < X->nb; b++) for (i = X->first[b]; i < X->first[b + 1]; i++) for (n = h_defs(f, &f->ins[i], X->d), j = 0; j < n; j++) where[X->d[j]] = b;
    for (b = 0; b < X->nb; b++) if (X->num[b] >= 0) for (i = X->first[b]; i < X->first[b + 1]; i++) for (n = h_uses(f, &f->ins[i], X->u), j = 0; j < n; j++) { int r = *X->u[j], w; if (V.var[r]) continue; w = where[r]; if (w == b ? X->def[r] >= i : !op_above(X, w, b)) V.var[r] = 1; }
    free(where); }
    /* where paths meet: the frontier of each block, then the names that are new there */
    front = cc_xalloc(NULL, (size_t)(X->nb + 1) * sizeof *front); phi = cc_xalloc(NULL, (size_t)(X->nb + 1) * sizeof *phi); mark = cc_xalloc(NULL, (size_t)(X->nb + 1) * sizeof *mark); has = cc_xalloc(NULL, (size_t)(X->nb + 1) * sizeof *has); work = cc_xalloc(NULL, (size_t)(X->nb + 1) * sizeof *work);
    for (b = 0; b < X->nb; b++) { front[b] = phi[b] = mark[b] = has[b] = -1; }
    for (b = 0; b < X->nb; b++) if (X->num[b] >= 0 && X->pat[b + 1] - X->pat[b] + (b == 0) > 1) for (j = X->pat[b]; j < X->pat[b + 1]; j++) {
        int r = X->pred[j];
        while (r != X->idom[b] || (b == 0 && r == 0)) {
            for (k = front[r]; k >= 0 && fblock[k] != b; k = fnext[k]) {}
            if (k >= 0) break;
            if (nf == cf) { cf = cf * 2 + 64; fnext = cc_xalloc(fnext, (size_t)cf * sizeof *fnext); fblock = cc_xalloc(fblock, (size_t)cf * sizeof *fblock); }
            fblock[nf] = b; fnext[nf] = front[r]; front[r] = nf++;
            if (r == X->idom[r]) break;
            r = X->idom[r];
        }
    }
    for (b = 0; b < X->nb; b++) if (X->num[b] >= 0) for (i = X->first[b]; i < X->first[b + 1]; i++) {
        Ins *p = &f->ins[i];
        n = h_defs(f, p, X->d);
        if (p->op == I_STORE || p->op == I_CALL || p->op == I_ASM || p->op == I_ATOM || p->op == I_X87 || p->op == I_FENCE || p->op == I_BARRIER || p->op == I_ALLOCA || (p->op == I_LOAD && p->vol)) X->d[n++] = MEM;
        for (j = 0; j < n; j++) {
            int r = X->d[j];
            if (!V.var[r] || (defs[r] >= 0 && dblock[defs[r]] == b)) continue;
            if (nd == cd) { cd = cd * 2 + 64; dnext = cc_xalloc(dnext, (size_t)cd * sizeof *dnext); dblock = cc_xalloc(dblock, (size_t)cd * sizeof *dblock); }
            dblock[nd] = b; dnext[nd] = defs[r]; defs[r] = nd++;
        }
    }
    for (i = 0; i < f->nreg; i++) if (V.var[i]) {
        nwork = 0;
        for (k = defs[i]; k >= 0; k = dnext[k]) { work[nwork++] = dblock[k]; mark[dblock[k]] = i; }
        while (nwork) for (b = work[--nwork], k = front[b]; k >= 0; k = fnext[k]) {
            int to = fblock[k];
            if (has[to] == i) continue;
            has[to] = i;
            if (np == cp) { cp = cp * 2 + 64; pnext = cc_xalloc(pnext, (size_t)cp * sizeof *pnext); pvar = cc_xalloc(pvar, (size_t)cp * sizeof *pvar); }
            pvar[np] = i; pnext[np] = phi[to]; phi[to] = np++;
            if (mark[to] != i) { mark[to] = i; work[nwork++] = to; }
        }
    }
    for (i = 0; i < f->nreg; i++) ov_newname(&V);
    /* from the first block down to those below it */
    kid = mark; next = has; stack = work;
    since = cc_xalloc(NULL, (size_t)(X->nb + 1) * sizeof *since);
    for (b = 0; b < X->nb; b++) kid[b] = next[b] = -1;
    for (i = X->norder - 1; i > 0; i--) { b = X->order[i]; next[b] = kid[X->idom[b]]; kid[X->idom[b]] = b; }
    for (b = 0, k = 1;;) {
        if (k) { /* it begins */
            since[ns] = V.nundo;
            stack[ns++] = b;
            for (j = phi[b]; j >= 0; j = pnext[j]) ov_change(&V, pvar[j]);
            V.nrecent = 0;
            for (i = X->first[b]; i < X->first[b + 1]; i++) ov_ins(&V, i);
        }
        b = stack[ns - 1];
        if (kid[b] >= 0) { j = kid[b]; kid[b] = next[j]; b = j; k = 1; continue; }
        for (ns--; V.nundo > since[ns]; ) { Undo *q = &V.undo[--V.nundo]; if (q->what) { V.ne = q->i; V.bucket[V.e[q->i].bucket] = V.e[q->i].next; } else V.cur[q->i] = q->old; }
        if (!ns) break;
        b = stack[ns - 1];
        k = 0;
    }
    /* the constants come first, after I_ENTRY */
    { IList l = {0};
    { int *head = cc_xalloc(NULL, (size_t)(f->nins + 1) * sizeof *head), *after = cc_xalloc(NULL, (size_t)(V.more.n + 1) * sizeof *after);
    for (i = 0; i < f->nins; i++) head[i] = -1;
    for (j = V.more.n - 1; j >= 0; j--) { after[j] = head[V.moreat[j]]; head[V.moreat[j]] = j; }
    for (i = 0; i < f->nins; i++) {
        for (j = head[i]; j >= 0; j = after[j]) il_put(&l, &V.more.p[j]);
        il_put(&l, &f->ins[i]);
        if (!i) for (j = 0; j < V.consts.n; j++) il_put(&l, &V.consts.p[j]);
    }
    free(head); free(after); }
    il_take(X, &l); }
    op_pins(X);
    free(V.var); free(V.cur); free(V.made); free(V.more.p); free(V.moreat); free(V.from); free(V.fname); free(V.e); free(V.undo); free(V.consts.p); free(V.cnext);
    free(front); free(phi); free(mark); free(has); free(work); free(since); free(fnext); free(fblock); free(pnext); free(pvar); free(defs); free(dnext); free(dblock);
}

/* ---- what nobody uses ---- */

static void op_dead(OX *X) { /* also values that are replaced before they are used */
    Func *f = X->f;
    int words, b, i, j, k, n, changed;
    uint64_t *in, *live;
    op_blocks(X);
    words = (f->nreg + 63) / 64;
    in = cc_xalloc(NULL, (size_t)(X->nb + 1) * (size_t)words * 8);
    memset(in, 0, (size_t)(X->nb + 1) * (size_t)words * 8);
    live = in + (size_t)X->nb * (size_t)words;
    do {
        changed = 0;
        for (k = X->norder - 1; k >= 0; k--) {
            uint64_t *to = in + (size_t)(b = X->order[k]) * (size_t)words;
            memset(live, 0, (size_t)words * 8);
            for (j = X->sat[b]; j < X->sat[b + 1]; j++) { uint64_t *s = in + (size_t)X->succ[j] * (size_t)words; for (i = 0; i < words; i++) live[i] |= s[i]; }
            for (i = X->first[b + 1] - 1; i >= X->first[b]; i--) {
                Ins *p = &f->ins[i];
                if (p->d && h_pure(p) && !(live[p->d >> 6] >> (p->d & 63) & 1) && !op_pinned(X, p->d)) continue;
                for (n = h_defs(f, p, X->d), j = 0; j < n; j++) live[X->d[j] >> 6] &= ~((uint64_t)1 << (X->d[j] & 63));
                for (n = h_uses(f, p, X->u), j = 0; j < n; j++) live[*X->u[j] >> 6] |= (uint64_t)1 << (*X->u[j] & 63);
            }
            if (memcmp(live, to, (size_t)words * 8)) { memcpy(to, live, (size_t)words * 8); changed = 1; }
        }
    } while (changed);
    for (k = 0; k < X->norder; k++) {
        b = X->order[k];
        memset(live, 0, (size_t)words * 8);
        for (j = X->sat[b]; j < X->sat[b + 1]; j++) { uint64_t *s = in + (size_t)X->succ[j] * (size_t)words; for (i = 0; i < words; i++) live[i] |= s[i]; }
        for (i = X->first[b + 1] - 1; i >= X->first[b]; i--) {
            Ins *p = &f->ins[i];
            if (p->d && h_pure(p) && !(live[p->d >> 6] >> (p->d & 63) & 1) && !op_pinned(X, p->d)) { p->op = I_DEAD; continue; }
            if (p->op == I_MOV && p->a == p->d) { p->op = I_DEAD; continue; }
            for (n = h_defs(f, p, X->d), j = 0; j < n; j++) live[X->d[j] >> 6] &= ~((uint64_t)1 << (X->d[j] & 63));
            for (n = h_uses(f, p, X->u), j = 0; j < n; j++) live[*X->u[j] >> 6] |= (uint64_t)1 << (*X->u[j] & 63);
        }
    }
    free(in);
}

/* ---- jumps ---- */

static void op_jumps(OX *X) {
    Func *f = X->f;
    int i, j, k, *to = cc_xalloc(NULL, (size_t)(f->nlabel + 1) * sizeof *to);
    for (i = 0; i <= f->nlabel; i++) to[i] = i;
    for (i = 0; i < f->nins; i++) if (f->ins[i].op == I_LABEL) { /* a label that only leads to another one */
        for (j = i + 1; j < f->nins && (f->ins[j].op == I_LABEL || f->ins[j].op == I_DEAD); j++) {}
        if (j < f->nins && f->ins[j].op == I_JMP) to[f->ins[i].u.i] = (int)f->ins[j].u.i;
    }
    for (i = 0; i < f->nins; i++) {
        Ins *p = &f->ins[i];
        if (p->op != I_JMP && p->op != I_BR && p->op != I_BRZ) continue;
        for (k = 0; k < 20 && to[p->u.i] != (int)p->u.i; k++) p->u.i = to[p->u.i];
    }
    for (i = 0; i < f->nins; i++) {
        Ins *p = &f->ins[i];
        if (p->op != I_JMP && p->op != I_BR && p->op != I_BRZ) continue;
        for (j = i + 1; j < f->nins && f->ins[j].op == I_DEAD; j++) {}
        if (p->op != I_JMP && j < f->nins && f->ins[j].op == I_JMP) { /* br a; jmp b; a: */
            for (k = j + 1; k < f->nins && (f->ins[k].op == I_DEAD || (f->ins[k].op == I_LABEL && f->ins[k].u.i != p->u.i)); k++) {}
            if (k < f->nins && f->ins[k].op == I_LABEL) { p->op = p->op == I_BR ? I_BRZ : I_BR; p->u.i = f->ins[j].u.i; f->ins[j].op = I_DEAD; }
        }
        for (; j < f->nins && (f->ins[j].op == I_DEAD || f->ins[j].op == I_LABEL); j++) if (f->ins[j].op == I_LABEL && f->ins[j].u.i == p->u.i) { p->op = I_DEAD; break; }
    }
    memset(to, 0, (size_t)(f->nlabel + 1) * sizeof *to);
    for (i = 0; i < f->ntaken; i += 2) to[f->taken[i]] = 1;
    for (i = 0; i < f->nins; i++) if (f->ins[i].op == I_JMP || f->ins[i].op == I_BR || f->ins[i].op == I_BRZ || f->ins[i].op == I_EDGE) to[f->ins[i].u.i] = 1;
    for (i = 0; i < f->nins; i++) if (f->ins[i].op == I_LABEL && !to[f->ins[i].u.i]) f->ins[i].op = I_DEAD;
    free(to);
}

/* ---- loops ---- */

static int op_const(OX *X, int r) { int op; if (X->ndef[r] != 1) return 0; op = X->f->ins[X->def[r]].op; return op == I_ICONST || op == I_FCONST || op == I_SLOT || op == I_GLOBAL || op == I_FRAME; }

/* Moves what stays the same to the place in front of a loop. The outer loops come first,
   so everything goes as far as it can at once. */
static void op_loops(OX *X) {
    Func *f = X->f;
    int i, j, k, n, b, h, *body, *in, *blk, *stamp, *nin, *move, *mnext, any = 0;
    op_blocks(X);
    op_dominators(X);
    op_count(X);
    body = cc_xalloc(NULL, (size_t)(X->nb + 1) * sizeof *body); in = cc_xalloc(NULL, (size_t)(X->nb + 1) * sizeof *in); /* the blocks of the loop h; in[b] is h for them */
    blk = cc_xalloc(NULL, (size_t)(f->nins + 1) * sizeof *blk); /* 1: the instruction has moved */
    stamp = cc_xalloc(NULL, (size_t)(f->nreg + 1) * sizeof *stamp); nin = cc_xalloc(NULL, (size_t)(f->nreg + 1) * sizeof *nin); /* how often a register changes in the loop stamp */
    move = cc_xalloc(NULL, (size_t)(X->nb + 1) * sizeof *move); mnext = cc_xalloc(NULL, (size_t)(f->nins + 1) * sizeof *mnext); /* what goes in front of a block */
    memset(blk, 0, (size_t)(f->nins + 1) * sizeof *blk);
    for (b = 0; b < X->nb; b++) move[b] = in[b] = -1;
    for (i = 0; i < f->nreg; i++) stamp[i] = -1;
    for (k = 0; k < X->norder; k++) {
        int nbody = 0, entry = 1, calls = 0, mem = 0, moved[2] = {0, 0}, *end;
        h = X->order[k];
        for (j = X->pat[h]; j < X->pat[h + 1]; j++) if (op_above(X, h, X->pred[j])) nbody = 1;
        if (!nbody || !h) continue;
        nbody = 0;
        in[h] = h; body[nbody++] = h;
        for (j = X->pat[h]; j < X->pat[h + 1]; j++) if (op_above(X, h, X->pred[j]) && in[X->pred[j]] != h) { in[X->pred[j]] = h; body[nbody++] = X->pred[j]; }
        for (n = 1; n < nbody; n++) for (j = X->pat[body[n]]; j < X->pat[body[n] + 1]; j++) if (in[X->pred[j]] != h) { in[X->pred[j]] = h; body[nbody++] = X->pred[j]; }
        for (j = X->pat[h]; j < X->pat[h + 1]; j++) if (in[X->pred[j]] != h) { /* the way in must be from the block before it */
            Ins *e = &f->ins[X->first[X->pred[j] + 1] - 1];
            if (X->pred[j] != h - 1 || e->op == I_JMP || e->op == I_IJMP || ((e->op == I_BR || e->op == I_BRZ || e->op == I_EDGE) && X->of[e->u.i] == h)) entry = 0;
        }
        if (!entry) continue;
        for (n = 0; n < nbody; n++) for (i = X->first[body[n]]; i < X->first[body[n] + 1]; i++) {
            Ins *p = &f->ins[i];
            int m;
            if (blk[i]) continue;
            if (p->op == I_CALL || p->op == I_ASM) calls = mem = 1;
            if (p->op == I_STORE || p->op == I_ATOM || p->op == I_X87 || p->op == I_FENCE || p->op == I_ALLOCA || p->op == I_BARRIER || (p->op == I_LOAD && p->vol)) mem = 1;
            for (m = h_defs(f, p, X->d), j = 0; j < m; j++) { if (stamp[X->d[j]] != h) { stamp[X->d[j]] = h; nin[X->d[j]] = 0; } nin[X->d[j]]++; }
        }
        end = &move[h];
        for (j = k; j < X->norder; j++) if (in[b = X->order[j]] == h) for (i = X->first[b]; i < X->first[b + 1]; i++) { /* in this order an operand comes before its use */
            Ins *p = &f->ins[i];
            int ok = 1, m, q, flo, e;
            if (blk[i] || p->op == I_DEAD || p->op == I_MOV || !p->d || !h_pure(p) || op_pinned(X, p->d) || X->ndef[p->d] != 1 || op_const(X, p->d) || p->op == I_FADDR || p->op == I_CTX || p->op == I_ARG) continue;
            for (m = h_uses(f, p, X->u), q = 0; q < m && ok; q++) if (stamp[*X->u[q]] == h && nin[*X->u[q]]) ok = 0;
            if (!ok || ((p->op == O_DIV || p->op == O_REM) && p->mt < F32)) continue; /* a division could fail */
            flo = f->reg[p->d] >= F32;
            if (p->op == I_LOAD) { /* so could this, unless it is certain to happen */
                if (mem) continue;
                for (q = 0; q < nbody && ok; q++) if (!op_above(X, b, body[q])) {
                    if (X->sat[body[q]] == X->sat[body[q] + 1]) ok = 0;
                    for (e = X->sat[body[q]]; e < X->sat[body[q] + 1]; e++) if (in[X->succ[e]] != h || X->succ[e] == h) ok = 0;
                }
                if (!ok) continue;
            } else if (calls && ((flo ? p->op != O_DIV && p->op != I_MATH : p->op != I_MULHI && p->op != O_MUL) || moved[flo] >= 2)) continue; /* few registers survive a call */
            if (moved[flo] >= (flo ? 8 : 6)) continue;
            if (p->op == O_ADD && p->ty == I64 && op_const(X, p->b) && f->ins[X->def[p->b]].op == I_ICONST) continue; /* an address costs nothing with that */
            moved[flo]++;
            nin[p->d] = 0;
            blk[i] = any = 1;
            mnext[i] = -1;
            *end = i; end = &mnext[i];
        }
    }
    if (any) {
        IList l = {0};
        for (b = 0; b < X->nb; b++) {
            for (i = move[b]; i >= 0; i = mnext[i]) il_put(&l, &f->ins[i]);
            for (i = X->first[b]; i < X->first[b + 1]; i++) if (!blk[i]) il_put(&l, &f->ins[i]);
        }
        il_take(X, &l);
    }
    free(body); free(in); free(blk); free(stamp); free(nin); free(move); free(mnext);
}

/* ---- the end ---- */

static void op_join(OX *X) { /* t = a + b; v = t: at once into v */
    Func *f = X->f;
    int i, j, k, n;
    op_count(X);
    for (i = 1; i < f->nins; i++) {
        Ins *p = &f->ins[i], *q;
        int t = p->a, ok = 1;
        if (p->op == I_MOV && X->ndef[t] == 1 && X->use[t] > 1 && X->use[t] < 9 && !op_pinned(X, t) && !op_pinned(X, p->d) && !op_const(X, t)) { /* what reads t later can read v */
            int left = X->use[t] - 1, c, found = 0, pass;
            for (pass = 0; pass < 2; pass++) {
                for (j = i + 1; j < f->nins && j < i + 40; j++) {
                    Ins *m = &f->ins[j];
                    if (m->op == I_LABEL) break;
                    for (n = h_uses(f, m, X->u), c = 0; c < n; c++) if (*X->u[c] == t) { if (pass) *X->u[c] = p->d; else found++; }
                    for (n = h_defs(f, m, X->d), c = 0; c < n; c++) if (X->d[c] == p->d) break;
                    if (c < n || (h_ends(m->op) && m->op != I_BR && m->op != I_BRZ && m->op != I_EDGE)) break;
                }
                if (found != left) break;
            }
            if (found == left) { X->use[t] = 1; X->use[p->d] += left; }
        }
        if (p->op != I_MOV || X->ndef[t] != 1 || X->use[t] != 1 || op_pinned(X, t) || op_pinned(X, p->d) || f->reg[t] != f->reg[p->d]) continue;
        k = X->def[t];
        if (k > i || i - k > 30) continue;
        q = &f->ins[k];
        if (q->d != t || q->op == I_DEAD || op_const(X, t) || q->op == I_ENTRY || q->op == I_CALL || q->op == I_ASM) continue;
        for (j = k + 1; j < i && ok; j++) {
            Ins *m = &f->ins[j];
            int c;
            if (m->op == I_LABEL || h_ends(m->op)) ok = 0;
            for (n = h_uses(f, m, X->u), c = 0; c < n; c++) if (*X->u[c] == p->d) ok = 0;
            for (n = h_defs(f, m, X->d), c = 0; c < n; c++) if (X->d[c] == p->d) ok = 0;
        }
        if (!ok) continue;
        q->d = p->d;
        X->def[t] = -1; X->ndef[t] = 0;
        p->op = I_DEAD;
    }
}

static void op_function(CC *C, Func *f) {
    OX O, *X = &O;
    int i, j, most = 4;
    if (C->o->noopt || f->nins < 3) return;
    for (i = 0; i < f->ncall; i++) { const Global *g; if (f->call[i].narg > most) most = f->call[i].narg; if (!i || f->call[i].fn || !f->call[i].global) continue; g = &C->glob[f->call[i].global - 1]; if (g->name && (strstr(g->name, "setjmp") || !strcmp(g->name, "vfork") || !strcmp(g->name, "getcontext"))) return; }
    for (i = 0; i < f->nas; i++) if (f->as[i]->nop > most) most = f->as[i]->nop;
    memset(X, 0, sizeof *X);
    X->C = C; X->f = f;
    C->f = f;
    X->u = cc_xalloc(NULL, (size_t)(most + 6) * sizeof *X->u); X->d = cc_xalloc(NULL, (size_t)(most + 6) * sizeof *X->d);
    X->pin = cc_xalloc(NULL, (size_t)f->nreg + 1);
    memset(X->pin, 0, (size_t)f->nreg + 1);
    f->npin = f->nreg;
    for (i = 0; i < 2; i++) if (f->x87[i]) X->pin[f->x87[i]] = 1;
    for (i = 0; i < f->nret; i++) if (f->ret[i].ty == V128) X->pin[f->ret[i].r] = 1;
    for (i = 0; i < f->ncall; i++) {
        Call *k = &f->call[i];
        for (j = 0; j < 2; j++) if (i && k->x87[j]) X->pin[k->x87[j]] = 1;
        for (j = 0; j < k->narg; j++) if (k->arg[j].ty == V128) X->pin[k->arg[j].r] = 1;
        for (j = 0; j < k->nres; j++) if (k->res[j].ty == V128) X->pin[k->res[j].r] = 1;
    }
    op_blocks(X);
    if (f->nslot) for (i = 0; i < 4 && op_slots(X); i++) {}
    op_divisions(X);
    op_values(X);
    op_jumps(X);
    op_dead(X);
    op_loops(X);
    op_values(X);
    op_dead(X);
    op_join(X);
    op_jumps(X);
    op_blocks(X);
    op_free(X);
    free(X->u); free(X->d); free(X->pin); free(X->ndef); free(X->def); free(X->use);
}
