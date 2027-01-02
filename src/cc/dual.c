/* Derivatives of OpenCL C, an extension of ours (cl_rhea_derivatives):
     T rhea_dual(T x, T dx, k)   x, whose derivative in direction k is dx from here on; k is a constant from 0 to 63
     T rhea_part(T y, k)         the derivative of y in direction k
   Derivatives follow private variables, arrays and structures included; what comes from other memory has none.

   Where a program has these, gen.c marks the instructions of a math function: between DU_OFF and DU_ON there is nothing to follow. After them
   come the derivatives by each argument (DU_RULE to DU_END, from rules.cl), and DU_CHAIN and DU_DONE, which say what to do with them.
   du_kernel then adds to every other instruction what it does to derivatives, or if there are more directions than results, and no
   loops, goes back from the results. */


/* by may be infinite: 1 only where the value is too, 2 also elsewhere, as for sqrt(0). Then a derivative of 0 times it has to stay 0, or else sqrt(x * x) or
   x != 0 ? sin(x) / x : 1 would give NaN at 0. In the first case this can only happen on the way back, from a value that was not chosen. */
static int du_slope(const char *name) {
    static const char *const two[] = {"sqrt", "cbrt", "pow", "powr", "rootn", "asin", "acos", "asinpi", "acospi", "acosh"}, *const one[] = {"div", "rsqrt", "recip", "pown", "log", "log2", "log10", "log1p", "atanh", "atanhpi", "lgamma", "tgamma"};
    size_t i;
    for (i = 0; i < sizeof two / sizeof *two; i++) if (!strcmp(name, two[i])) return 2;
    for (i = 0; i < sizeof one / sizeof *one; i++) if (!strcmp(name, one[i])) return 1;
    return 0;
}
static int du_on(CC *C) { return C->dual && !C->nodual; }
static void du_mark(CC *C, int what, int ty, int d, int a, int b) { Ins *i = g_ins(C, I_DUAL, ir_class(ty), d, a, b, 0); i->sub = (uint8_t)what; }

/* the derivatives of r = name(arg..), or of its second result (which: 'e'); istype: these arguments are numbers of this kind */
static void du_rules(CC *C, Tok *t, const char *name, int which, int kind, int r, const int *arg, const int *istype, int narg, int first) {
    static const char *const flat[] = {"ceil", "floor", "rint", "round", "trunc", "sign", "step", "logb"};
    size_t j;
    int i, ty;
    if (kind == HALF) kind = FLOAT;
    ty = ir_type(kind);
    if (!strncmp(name, "half_", 5)) name += 5; else if (!strncmp(name, "native_", 7)) name += 7;
    if (!strcmp(name, "divide")) name = "div";
    if (!strcmp(name, "mad")) name = "fma";
    for (j = 0; j < sizeof flat / sizeof *flat; j++) if (!strcmp(name, flat[j])) return;
    for (i = 0; i < narg; i++) if (istype[i]) {
        char s[64];
        Sym *f;
        LV v[6];
        int k, p;
        sprintf(s, "%c%d_%.40s", which, i, name);
        if (!(f = bi_prelude(C, s, kind, 0))) { if (which == 'd') { du_mark(C, DU_NONE, ty, 0, arg[i], 0); C->f->ins[C->f->nins - 1].u.i = (int64_t)(intptr_t)t; } continue; }
        memset(v, 0, sizeof v);
        for (k = 0; k < narg; k++) { v[k].isreg = 1; v[k].r = arg[k]; }
        v[narg].isreg = 1; v[narg].r = first; /* the rules get the first result */
        du_mark(C, DU_RULE, ty, 0, arg[i], 0);
        C->nodual++; p = g_inline(C, t, f, v, NULL); C->nodual--;
        du_mark(C, DU_CHAIN, ty, r, arg[i], p);
        C->f->ins[C->f->nins - 1].u.i = du_slope(name);
        du_mark(C, DU_END, ty, 0, 0, 0);
    }
    du_mark(C, DU_DONE, ty, r, 0, 0);
}

/* ---- the pass ---- */

typedef struct { int a, by, how, zero; } DSrc; /* d += by * a; how: 1 as it is, -1 negated, 2 if by is true, -2 if it is not; zero: see du_slope */
typedef struct { int d, n, from, load, store; DSrc s[3]; int k, dx; } DItem; /* load, store: the place of the derivative; k: -1, or a direction and its dx */
typedef struct {
    CC *C; Func *f;
    Ins *in; int n;
    uint64_t *act;          /* directions in which a register has a derivative */
    int *at;                /* registers that are addresses of private memory: of slot + 1, or -1 if of any */
    uint64_t *mem, all;     /* the same for slots, and all of them together */
    int nslot, any, ptrs, changed;
    int *tan, nk, *slots;
    int fuse;
} DU;

static int du_ty(const DU *U, int r) { return U->f->reg[r]; }
static uint64_t du_mem(const DU *U, int r) { int s = U->at[r]; return !s ? 0 : s < 0 || U->any ? U->all : U->mem[s - 1]; }
static uint64_t du_mask(const DU *U, int r) { return r ? U->act[r] | du_mem(U, r) : 0; }
static void du_join(DU *U, int d, uint64_t m) { if (d && m & ~U->act[d]) { U->act[d] |= m; U->changed = 1; } }
static void du_points(DU *U, int d, int s) { int v = !U->at[d] || U->at[d] == s ? s : -1; if (s && v != U->at[d]) { U->at[d] = v; U->changed = 1; if (v < 0) U->any = 1; } }

static int du_isseed(const Ins *i) { return i->op == I_DUAL && i->sub == DU_SEED; }
static int du_over(const DU *U, int i) { while (!(U->in[i].op == I_DUAL && U->in[i].sub == DU_ON)) i++; return i; }
static int du_rule(const DU *U, int i) { while (!(U->in[i].op == I_DUAL && U->in[i].sub == DU_CHAIN)) i++; return i; } /* the code of a derivative ends here */

static void du_find(DU *U) { /* who has derivatives */
    int i, j;
    do {
        uint64_t sum = 0;
        U->changed = 0;
        for (i = 0; i < U->n; i++) {
            const Ins *p = &U->in[i];
            switch (p->op) {
            case I_SLOT: du_points(U, p->d, (int)p->u.i + 1); break;
            case I_MOV: du_join(U, p->d, U->act[p->a]); du_points(U, p->d, U->at[p->a]); break;
            case I_SEL: du_join(U, p->d, U->act[p->b] | U->act[p->c]); du_points(U, p->d, U->at[p->b]); du_points(U, p->d, U->at[p->c]); break;
            case O_ADD: case O_SUB:
                if (du_ty(U, p->d) >= F32) du_join(U, p->d, U->act[p->a] | U->act[p->b]);
                else if (du_ty(U, p->d) == I64) { du_points(U, p->d, U->at[p->a]); if (p->op == O_ADD) du_points(U, p->d, U->at[p->b]); }
                break;
            case O_MUL: case O_DIV: if (du_ty(U, p->d) >= F32) du_join(U, p->d, U->act[p->a] | U->act[p->b]); break;
            case O_NEG: if (du_ty(U, p->d) >= F32) du_join(U, p->d, U->act[p->a]); break;
            case I_CVT: if (du_ty(U, p->d) >= F32 && p->mt >= F32) du_join(U, p->d, U->act[p->a]); break;
            case I_BITS: case I_F2H: case I_H2F: du_join(U, p->d, U->act[p->a]); break;
            case I_MATH: if (p->sub == M_FMA) du_join(U, p->d, U->act[p->a] | (p->b ? U->act[p->b] : 0) | (p->c ? U->act[p->c] : 0)); break;
            case I_LOAD:
                if (!U->at[p->a]) break;
                du_join(U, p->d, du_mem(U, p->a));
                if (U->ptrs && du_ty(U, p->d) == I64) du_points(U, p->d, -1);
                break;
            case I_STORE: {
                int s = U->at[p->a];
                if (!s) break;
                if (U->at[p->b] && !U->ptrs) { U->ptrs = U->any = 1; U->changed = 1; }
                for (j = 0; j < U->nslot; j++) if ((s < 0 || s == j + 1) && U->act[p->b] & ~U->mem[j]) { U->mem[j] |= U->act[p->b]; U->changed = 1; }
                break;
            }
            case I_DUAL:
                if (p->sub == DU_OFF) i = du_over(U, i);
                else if (p->sub == DU_RULE) i = du_rule(U, i) - 1;
                else if (p->sub == DU_SEED) du_join(U, p->d, U->act[p->a] | (uint64_t)1 << p->u.i);
                else if (p->sub == DU_CHAIN) du_join(U, p->d, U->act[p->a]);
                break;
            }
        }
        for (j = 0; j < U->nslot; j++) sum |= U->mem[j];
        if (sum != U->all) { U->all = sum; U->changed = 1; }
    } while (U->changed);
}

static int du_zero(DU *U, int ty) { return ty >= F32 ? g_flo(U->C, ty, 0) : g_int(U->C, ty, 0); }
static int du_reg(DU *U, int r, int k) { /* where the derivative of r in direction k is kept */
    int *t = &U->tan[(size_t)r * (size_t)U->nk + (size_t)k];
    if (!*t) *t = g_regs(U->C, du_ty(U, r), 1);
    return *t;
}
static int du_get(DU *U, int r, int k) { return r && du_mask(U, r) >> k & 1 ? du_reg(U, r, k) : 0; } /* 0: there is none */
static void du_set(DU *U, int r, int k, int v) { g_mov(U->C, du_ty(U, r), du_reg(U, r, k), v ? v : du_zero(U, du_ty(U, r))); }
static int du_shadow(DU *U, int s, int k) { /* the slot with the derivatives of what is in slot s */
    int *t = &U->slots[s * U->nk + k];
    if (!*t) { Slot q = U->f->slot[s]; *t = g_slot(U->C, q.size, q.align); }
    return *t;
}
static int du_add(DU *U, int ty, int sum, int a, int by) { /* sum + a * by, where each may be 0 for none; by 0: 1 */
    if (!a) return sum;
    if (!by) return sum ? g_op(U->C, O_ADD, ty, sum, a) : a;
    if (!sum) return g_op(U->C, O_MUL, ty, a, by);
    return U->fuse ? g_math(U->C, M_FMA, ty, a, by, sum) : g_op(U->C, O_ADD, ty, sum, g_op(U->C, O_MUL, ty, a, by));
}
/* a * by, but 0 if a is 0, or by with both */
static int du_times(DU *U, int ty, int a, int by, int both) {
    int r, z;
    if (!a) return 0;
    z = du_zero(U, ty); r = g_sel(U->C, ty, g_cmp(U->C, O_EQ, ty, a, z), z, g_op(U->C, O_MUL, ty, a, by));
    return both ? g_sel(U->C, ty, g_cmp(U->C, O_EQ, ty, by, z), z, r) : r;
}
static Ins *du_copy(DU *U, const Ins *p) { Ins *q; U->C->loc = p->loc; q = g_ins(U->C, p->op, 0, 0, 0, 0, 0); *q = *p; return q; }

static _Noreturn void du_fail(DU *U, const Ins *p) {
    if (p->op == I_DUAL && p->u.i) { Tok *t = (Tok *)(intptr_t)p->u.i; cc_error(U->C, t, "the derivative of '%.*s' is not known", t->len, t->s); }
    cc_error(U->C, NULL, "'%s' takes the derivative of something that has none", U->f->name);
}

static void du_forward(DU *U) {
    CC *C = U->C;
    DSrc chain[6];
    int i, j, k, nchain = 0;
    for (i = 0; i < U->n; i++) {
        const Ins *p = &U->in[i];
        uint64_t m = p->d ? du_mask(U, p->d) : 0;
        int ty = p->d ? du_ty(U, p->d) : 0;
        C->loc = p->loc;
        if (p->op == I_DUAL) switch (p->sub) {
        case DU_OFF:
            for (j = du_over(U, i), i++; i < j; i++) du_copy(U, &U->in[i]);
            continue;
        case DU_SEED:
            for (k = 0; k < U->nk; k++) if (m >> k & 1) du_set(U, p->d, k, k == p->u.i ? p->b : du_get(U, p->a, k));
            g_mov(C, ty, p->d, p->a);
            continue;
        case DU_PART: k = p->u.i < U->nk ? du_get(U, p->a, (int)p->u.i) : 0; g_mov(C, ty, p->d, k ? k : du_zero(U, ty)); continue;
        case DU_RULE: /* unless nobody needs it */
            if (U->act[p->a]) { for (j = du_rule(U, i), i++; i < j; i++) du_copy(U, &U->in[i]); i--; }
            else while (U->in[i].sub != DU_END || U->in[i].op != I_DUAL) i++;
            continue;
        case DU_CHAIN: chain[nchain].a = p->a; chain[nchain].zero = p->u.i == 2; chain[nchain++].by = p->b; continue;
        case DU_DONE:
            for (k = 0; k < U->nk; k++) if (m >> k & 1) {
                int sum = 0;
                for (j = 0; j < nchain; j++) {
                    int a = du_get(U, chain[j].a, k), from = du_ty(U, chain[j].a);
                    if (chain[j].zero) { sum = du_add(U, ty, sum, a && from != ty ? g_cvt(C, from, ty, du_times(U, from, a, chain[j].by, 0)) : du_times(U, ty, a, chain[j].by, 0), 0); continue; }
                    sum = a && from != ty ? du_add(U, ty, sum, g_cvt(C, from, ty, g_op(C, O_MUL, from, a, chain[j].by)), 0) : du_add(U, ty, sum, a, chain[j].by);
                }
                du_set(U, p->d, k, sum);
            }
            nchain = 0;
            continue;
        case DU_NONE: if (U->act[p->a]) du_fail(U, p); continue;
        default: continue;
        }
        if (p->op == I_STORE && U->at[p->a]) {
            m = du_mem(U, p->a);
            for (k = 0; k < U->nk; k++) if (m >> k & 1) {
                int v = du_get(U, p->b, k);
                Ins *q;
                if (!v) v = du_zero(U, du_ty(U, p->b));
                q = du_copy(U, p); q->a = du_reg(U, p->a, k); q->b = v;
            }
        } else for (k = 0; k < U->nk; k++) if (m >> k & 1) { /* before the instruction, which may change its operands */
            int a = 0, b = 0, c, v = 0;
            Ins *q;
            switch (p->op) {
            case I_SLOT: v = g_slotaddr(C, du_shadow(U, (int)p->u.i, k)); break;
            case I_MOV: v = du_get(U, p->a, k); if (!v && U->at[p->d]) v = p->a; break;
            case I_SEL:
                a = du_get(U, p->b, k); b = du_get(U, p->c, k);
                if (!a && !b) break;
                v = g_sel(C, ty, p->a, a ? a : U->at[p->d] ? p->b : du_zero(U, ty), b ? b : U->at[p->d] ? p->c : du_zero(U, ty));
                break;
            case O_ADD: case O_SUB:
                a = du_get(U, p->a, k); b = du_get(U, p->b, k);
                if (ty < F32) { if (U->at[p->a]) v = g_op(C, p->op, p->mt, a, p->b); else if (U->at[p->b]) v = g_op(C, p->op, p->mt, p->a, b); }
                else if (a && b) v = g_op(C, p->op, ty, a, b);
                else v = a ? a : b && p->op == O_SUB ? g_op(C, O_NEG, ty, b, 0) : b;
                break;
            case O_MUL: if (ty >= F32) v = du_add(U, ty, du_add(U, ty, 0, du_get(U, p->a, k), p->b), du_get(U, p->b, k), p->a); break;
            case O_NEG: if (ty >= F32 && (a = du_get(U, p->a, k))) v = g_op(C, O_NEG, ty, a, 0); break;
            case I_CVT: case I_BITS: case I_F2H: case I_H2F:
                if (p->op == I_CVT && (ty < F32 || p->mt < F32)) break;
                if ((a = du_get(U, p->a, k))) { v = g_regs(C, ty, 1); q = du_copy(U, p); q->d = v; q->a = a; }
                break;
            case I_MATH:
                if (p->sub != M_FMA) break; /* rounded to an integer */
                c = du_get(U, p->c, k);
                v = du_add(U, ty, du_add(U, ty, c, du_get(U, p->a, k), p->b), du_get(U, p->b, k), p->a);
                break;
            case I_LOAD: if (du_mem(U, p->a) >> k & 1) { v = g_regs(C, ty, 1); q = du_copy(U, p); q->d = v; q->a = du_reg(U, p->a, k); } break;
            case O_DIV: if (ty >= F32) du_fail(U, p); break;
            }
            du_set(U, p->d, k, v);
        }
        du_copy(U, p);
    }
}

/* ---- backwards ---- */

/* Each instruction between the first rhea_dual and the first rhea_part that has to do with derivatives becomes an item, and
   what its derivative needs is kept. Then the items are done in reverse order, once for each result. Of a part of the code that is jumped
   over, a flag says whether it ran. */
typedef struct { DItem *v; int n, cap; int *flag, nflag, cflag; } DTape;

static int du_keep(DU *U, int r) { int t; if (!r) return 0; t = g_regs(U->C, du_ty(U, r), 1); g_mov(U->C, du_ty(U, r), t, r); return t; }

static void du_address(DU *U, const Ins *p) { /* backwards there is one place for the derivative of each number in memory: its address */
    CC *C = U->C;
    if (!p->d || U->at[p->d] <= 0 || !U->mem[U->at[p->d] - 1]) return;
#define AT(r) (U->at[r] ? du_reg(U, r, 0) : (r))
    switch (p->op) {
    case I_SLOT: g_mov(C, I64, du_reg(U, p->d, 0), g_slotaddr(C, du_shadow(U, (int)p->u.i, 0))); break;
    case I_MOV: g_mov(C, I64, du_reg(U, p->d, 0), AT(p->a)); break;
    case I_SEL: g_mov(C, I64, du_reg(U, p->d, 0), g_sel(C, I64, p->a, AT(p->b), AT(p->c))); break;
    case O_ADD: case O_SUB: g_mov(C, I64, du_reg(U, p->d, 0), U->at[p->a] ? g_op(C, p->op, p->mt, du_reg(U, p->a, 0), p->b) : g_op(C, p->op, p->mt, p->a, du_reg(U, p->b, 0))); break;
    }
#undef AT
}

static int du_region(DU *U, int *from, int *to, int *outs, int *nout) { /* can it be done backwards, and would it be less work? */
    const char *want = getenv("RHEA_DUAL"); /* for tests: back or forward, if it can be done */
    int i, j, k, nact = 0, forward = 0, *label, nlabel = U->f->nlabel + 1, ok = 1, inloop = 0;
    *from = *to = -1; *nout = 0;
    for (i = 0; i < U->n; i++) {
        const Ins *p = &U->in[i];
        if (p->op == I_DUAL && p->sub == DU_OFF) i = du_over(U, i);
        else if (p->op == I_DUAL && p->sub == DU_RULE) i = du_rule(U, i) - 1;
        else if (p->op == I_DUAL && p->sub == DU_SEED) { if (*from < 0) *from = i; if (*to >= 0 || U->act[p->a] >> p->u.i & 1) return 0; }
        else if (p->op == I_DUAL && p->sub == DU_PART) {
            if (*to < 0) *to = i;
            for (j = 0; j < *nout && outs[j] != p->a; j++) {}
            if (j == *nout) { if (j == 64) return 0; outs[(*nout)++] = p->a; }
        } else if (p->op != I_DUAL || p->sub == DU_DONE) {
            uint64_t m = p->op == I_STORE ? U->at[p->a] ? U->act[p->b] : 0 : p->d ? U->act[p->d] : 0;
            if (!m || *from < 0) continue; /* what was there before has no derivative yet */
            if (*to >= 0 || du_ty(U, p->op == I_STORE ? p->b : p->d) < F32) return 0; /* floats copied as integers */
            nact++;
            for (; m; m &= m - 1) forward++;
        }
    }
    if (*from < 0 || *to < 0 || U->any || U->ptrs || (want ? *want != 'b' : 2 * *nout * nact >= forward)) return 0;
    label = cc_xalloc(NULL, (size_t)nlabel * sizeof *label);
    for (i = 0; i < U->n; i++) if (U->in[i].op == I_LABEL) label[U->in[i].u.i] = i;
    for (i = 0; i < U->n; i++) {
        if (U->in[i].op == I_DUAL && U->in[i].sub == DU_OFF) i = du_over(U, i);
        if (U->in[i].op == I_DUAL && U->in[i].sub == DU_RULE) i = du_rule(U, i);
        if (U->in[i].op < I_JMP || U->in[i].op > I_BRZ) continue;
        int l = label[U->in[i].u.i], in = i > *from && i < *to, goal = l > *from && l < *to;
        if (in != goal || (in && l < i)) ok = 0;
        if (i >= *to && l <= *from) inloop = 1;
    }
    free(label);
    if (!ok) return 0;
    for (i = *from; i < *to; i++) if (U->in[i].op == I_RET) return 0;
    if (inloop) { /* then nothing may come from the round before: simple code only */
        uint8_t *set = cc_xalloc(NULL, (size_t)U->f->nreg);
        memset(set, 0, (size_t)U->f->nreg);
        if (U->all) ok = 0;
        for (i = *from; ok && i < *to; i++) {
            const Ins *p = &U->in[i];
            const int u[3] = {p->a, p->b, p->c};
            if (p->op >= I_LABEL && p->op <= I_RET) { if (p->op != I_LABEL) ok = 0; continue; }
            if (p->op == I_DUAL && p->sub == DU_OFF) { i = du_over(U, i); continue; }
            if (p->op == I_DUAL && p->sub == DU_RULE) { i = du_rule(U, i); p = &U->in[i]; if (U->act[p->a] && !set[p->a]) ok = 0; continue; }
            for (k = 0; k < 3; k++) if (u[k] > 0 && u[k] < U->f->nreg && U->act[u[k]] && !set[u[k]]) ok = 0;
            if (p->d) set[p->d] = 1;
        }
        free(set);
    }
    return ok;
}

static void du_item(CC *C, DTape *T, DItem i) { GROW(T->v, T->n, T->cap); C->dutape = T->v; T->v[T->n++] = i; }

static void du_reverse(DU *U, int from, int to, const int *outs, int nout) {
    CC *C = U->C;
    int steep = 0; /* infinite slopes may come before factors of 0 on the way back */
    DTape T = {0};
    int *grad = cc_alloc(C, (size_t)(nout * U->nk) * sizeof *grad), *adj = U->tan; /* nk is 1 or more: there is room */
    int i, j, k, o, nchain = 0, pending = 0, flag = 0, *label = cc_alloc(C, (size_t)(U->f->nlabel + 1) * sizeof *label), nreg = U->f->nreg, one;
    DSrc chain[6];
    for (i = 0; i < U->n; i++) if (U->in[i].op == I_LABEL) label[U->in[i].u.i] = i;
    for (i = 0; i < from; i++) if (U->in[i].op != I_DUAL) { du_address(U, &U->in[i]); du_copy(U, &U->in[i]); }
    one = g_int(C, I32, 1);
    { int nflags = 1; /* flags are 0 before */
      for (i = from; i < to; i++) if (U->in[i].op >= I_LABEL && U->in[i].op <= I_BRZ) nflags++;
      T.flag = cc_alloc(C, (size_t)nflags * sizeof *T.flag);
      for (i = 1; i < nflags; i++) { T.flag[i] = g_regs(C, I32, 1); g_ins(C, I_ICONST, I32, T.flag[i], 0, 0, 0); } }
    T.nflag = 1;
    for (i = 0; i < U->nslot; i++) if (U->mem[i]) g_zero(C, lv_mem(g_slotaddr(C, du_shadow(U, i, 0)), RH_PRIVATE), U->f->slot[i].size);
    for (i = from; i < to; i++) {
        const Ins *p = &U->in[i];
        DItem t;
        memset(&t, 0, sizeof t);
        t.d = p->d; t.k = -1; t.from = flag;
        C->loc = p->loc;
        if (p->op >= I_LABEL && p->op <= I_BRZ) { /* a new part begins */
            if (p->op == I_LABEL) { for (pending = 0, j = from; j < to; j++) if (U->in[j].op >= I_JMP && U->in[j].op <= I_BRZ && j < i && label[U->in[j].u.i] > i) pending = 1; }
            else pending = 1;
            du_copy(U, p);
            flag = pending ? T.flag[T.nflag] : 0;
            T.nflag++;
            if (flag) g_mov(C, I32, flag, one);
            continue;
        }
        if (p->op == I_DUAL) switch (p->sub) {
        case DU_OFF: for (j = du_over(U, i), i++; i < j; i++) du_copy(U, &U->in[i]); continue;
        case DU_SEED:
            t.k = (int)p->u.i; t.dx = du_keep(U, p->b);
            if (U->act[p->a]) { t.s[0].a = p->a; t.s[0].how = 1; t.n = 1; }
            du_item(C, &T, t);
            g_mov(C, du_ty(U, p->d), p->d, p->a);
            continue;
        case DU_RULE: /* unless nobody needs it */
            if (U->act[p->a]) { for (j = du_rule(U, i), i++; i < j; i++) du_copy(U, &U->in[i]); i--; }
            else while (U->in[i].sub != DU_END || U->in[i].op != I_DUAL) i++;
            continue;
        case DU_CHAIN: chain[nchain].a = p->a; chain[nchain].how = 0; chain[nchain].zero = p->u.i != 0; steep |= p->u.i == 2; chain[nchain++].by = p->b; continue;
        case DU_DONE:
            if (U->act[p->d]) { for (j = 0; j < nchain; j++) { t.s[t.n] = chain[j]; t.s[t.n++].by = du_keep(U, chain[j].by); } du_item(C, &T, t); }
            nchain = 0;
            continue;
        case DU_NONE: if (U->act[p->a]) du_fail(U, p); continue;
        default: continue;
        }
#define SRC(r, by_, how_) do { if ((r) && U->act[r]) { t.s[t.n].a = (r); t.s[t.n].by = (by_) ? du_keep(U, by_) : 0; t.s[t.n].zero = 0; t.s[t.n++].how = (how_); } } while (0)
        if (U->at[p->a] && p->op == I_STORE && U->mem[U->at[p->a] - 1]) {
            t.d = 0; t.store = g_op(C, O_ADD, U64, du_reg(U, p->a, 0), g_int(C, I64, p->u.i)); t.dx = p->mt;
            SRC(p->b, 0, 1);
            du_item(C, &T, t);
        } else du_address(U, p);
        if (p->d && U->act[p->d]) {
            switch (p->op) {
            case I_MOV: case I_CVT: SRC(p->a, 0, 1); break;
            case O_NEG: SRC(p->a, 0, -1); break;
            case O_ADD: SRC(p->a, 0, 1); SRC(p->b, 0, 1); break;
            case O_SUB: SRC(p->a, 0, 1); SRC(p->b, 0, -1); break;
            case O_MUL: SRC(p->a, p->b, 0); SRC(p->b, p->a, 0); break;
            case I_SEL: SRC(p->b, p->a, 2); SRC(p->c, p->a, -2); break;
            case I_MATH: if (p->sub != M_FMA) break; SRC(p->a, p->b, 0); SRC(p->b, p->a, 0); SRC(p->c, 0, 1); break;
            case I_LOAD: if (U->at[p->a] && U->mem[U->at[p->a] - 1]) { t.load = g_op(C, O_ADD, U64, du_reg(U, p->a, 0), g_int(C, I64, p->u.i)); t.s[0].by = p->mt; } break;
            case O_DIV: du_fail(U, p);
            }
            du_item(C, &T, t);
        }
        du_copy(U, p);
    }
#undef SRC
    for (o = 0; o < nout; o++) { /* back from each result */
        uint8_t *known = cc_alloc(C, (size_t)nreg); /* this one may be something else than 0 */
        memset(known, 0, (size_t)nreg);
        for (k = 0; k < U->nk; k++) if (U->act[outs[o]] >> k & 1) { grad[o * U->nk + k] = g_regs(C, du_ty(U, outs[o]), 1); g_mov(C, du_ty(U, outs[o]), grad[o * U->nk + k], du_zero(U, du_ty(U, outs[o]))); }
        if (!U->act[outs[o]]) continue;
        for (i = 1; i < nreg; i++) if (U->act[i]) { int *a = &adj[(size_t)i * (size_t)U->nk]; if (!*a) *a = g_regs(C, du_ty(U, i), 1); if (U->f->nlabel) g_mov(C, du_ty(U, i), *a, du_zero(U, du_ty(U, i))); }
#define ADJ(r) adj[(size_t)(r) * (size_t)U->nk]
        g_mov(C, du_ty(U, outs[o]), ADJ(outs[o]), g_flo(C, du_ty(U, outs[o]), 1)); known[outs[o]] = 1;
        for (i = T.n - 1, flag = k = 0; i >= 0; i--) {
            DItem *t = &T.v[i];
            int ty, v;
            if (t->from != flag) { if (k) g_place(C, k); k = 0; flag = t->from; if (flag) g_br(C, flag, k = g_label(C), 0); }
            if (t->store) { /* what is there now came from b */
                ty = t->dx; v = g_load1(C, ty, RH_PRIVATE, t->store, 0, 0);
                g_store1(C, ty, RH_PRIVATE, t->store, 0, du_zero(U, ty), 0);
            } else {
                if (!known[t->d]) continue;
                ty = du_ty(U, t->d); v = du_keep(U, ADJ(t->d));
                g_mov(C, ty, ADJ(t->d), du_zero(U, ty));
                if (!flag) known[t->d] = 0;
            }
            if (t->load) { g_store1(C, t->s[0].by, RH_PRIVATE, t->load, 0, g_op(C, O_ADD, ty, g_load1(C, t->s[0].by, RH_PRIVATE, t->load, 0, 0), v), 0); continue; }
            if (t->k >= 0) { int *g = &grad[o * U->nk + t->k], gt = du_ty(U, outs[o]); if (*g) { int x = g_op(C, O_MUL, ty, v, t->dx); g_mov(C, gt, *g, g_op(C, O_ADD, gt, *g, g_cvt(C, ty, gt, x))); } }
            for (j = 0; j < t->n; j++) {
                const DSrc *s = &t->s[j];
                int st = du_ty(U, s->a), w = g_cvt(C, ty, st, v), x = w, sum = known[s->a] ? ADJ(s->a) : 0;
                if (s->how == -1) x = g_op(C, O_NEG, st, w, 0);
                if (s->how == 2) x = g_sel(C, st, s->by, w, du_zero(U, st));
                if (s->how == -2) x = g_sel(C, st, s->by, du_zero(U, st), w);
                if (!sum && flag) sum = ADJ(s->a); /* 0, but it has to be the same variable */
                if (!s->how && s->by && (s->zero || steep)) g_mov(C, st, ADJ(s->a), du_add(U, st, sum, du_times(U, st, x, s->by, steep), 0));
                else g_mov(C, st, ADJ(s->a), du_add(U, st, sum, x, s->how ? 0 : s->by));
                known[s->a] = 1;
            }
        }
        if (k) g_place(C, k);
#undef ADJ
    }
    free(T.v); C->dutape = NULL;
    for (i = to; i < U->n; i++) {
        const Ins *p = &U->in[i];
        C->loc = p->loc;
        if (p->op != I_DUAL) { du_copy(U, p); continue; }
        if (p->sub != DU_PART) continue;
        for (o = 0; outs[o] != p->a; o++) {}
        k = p->u.i < U->nk ? grad[o * U->nk + p->u.i] : 0;
        g_mov(C, du_ty(U, p->d), p->d, k ? k : du_zero(U, du_ty(U, p->d)));
    }
}

static void du_kernel(CC *C, Func *f) {
    DU O, *U = &O;
    int i, from, to, outs[64], nout;
    uint64_t dirs = 0;
    uint32_t loc = C->loc;
    memset(U, 0, sizeof *U);
    U->C = C; U->f = f; U->in = C->duin = f->ins; U->n = f->nins; U->nslot = f->nslot;
    U->fuse = (C->o->target == RH_GPU || C->o->simd) && !C->nocontract;
    U->act = cc_alloc(C, (size_t)f->nreg * sizeof *U->act);
    U->at = cc_alloc(C, (size_t)f->nreg * sizeof *U->at);
    U->mem = cc_alloc(C, (size_t)(f->nslot + 1) * sizeof *U->mem);
    for (i = 0; i < U->n; i++) if (du_isseed(&U->in[i])) dirs |= (uint64_t)1 << U->in[i].u.i;
    for (U->nk = 1; U->nk < 64 && dirs >> U->nk; U->nk++) {}
    if (dirs) du_find(U);
    U->tan = cc_alloc(C, (size_t)f->nreg * (size_t)U->nk * sizeof *U->tan);
    U->slots = cc_alloc(C, (size_t)(f->nslot + 1) * (size_t)U->nk * sizeof *U->slots);
    f->ins = NULL; f->nins = f->cins = 0;
    if (du_region(U, &from, &to, outs, &nout)) du_reverse(U, from, to, outs, nout); else du_forward(U);
    free(U->in); C->duin = NULL;
    C->loc = loc;
}
