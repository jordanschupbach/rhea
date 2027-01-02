/* IR to PTX, which the NVIDIA driver compiles for its GPUs. Addresses are kept
   as they are in their own state spaces: global memory, .shared for __local,
   and .local for private memory. All __local memory of a kernel is one block,
   dyn, whose size is given at the launch. */

static const char *const px_ty[] = {"", "s8", "u8", "s16", "u16", "s32", "u32", "s64", "u64", "f32", "f64"};
static const char px_cls[] = {0, 0, 0, 0, 0, 'i', 'i', 'l', 'l', 'f', 'd'};

static Func *ir_oneway(CC *C, Func *f); /* x64_tidy.c */
typedef struct { CC *C; Buf *b; Func *f; rh_Kernel *k; int64_t *slot; } Ptx;

static const char *px_r(Ptx *P, int r) { /* the name of a register */
    static _Thread_local char s[8][16];
    static _Thread_local int n;
    char *p = s[n = (n + 1) & 7];
    sprintf(p, "%%%c%d", px_cls[P->f->reg[r]], r);
    return p;
}
#define R(x) px_r(P, (x))
static const char *px_bits(int ty) { return ir_size(ir_class(ty)) == 8 ? "b64" : "b32"; }
static const char *px_space(int as) { return as == RH_PRIVATE ? "local" : as == RH_LOCAL ? "shared" : "global"; }

static void px_test(Ptx *P, int r) { /* %p0 = r != 0 */
    int ty = P->f->reg[r];
    if (ty >= F32) buf_f(P->b, "setp.neu.%s %%p0, %s, %s; ", px_ty[ty], R(r), ty == F32 ? "0f00000000" : "0d0000000000000000");
    else buf_f(P->b, "setp.ne.%s %%p0, %s, 0; ", px_ty[ty], R(r));
}

static const char *px_shift(Ptx *P, int r) { /* shift counts have 32 bits */
    if (P->f->reg[r] != I64) return R(r);
    buf_f(P->b, "cvt.u32.u64 %%t0, %s; ", R(r));
    return "%t0";
}

static void px_count(Ptx *P, Ins *i, const char *op) { /* clz and popc give 32 bits */
    if (P->f->reg[i->d] == I64) buf_f(P->b, "%s.%s %%t0, %s; cvt.u64.u32 %s, %%t0;", op, px_bits(i->mt), R(i->a), R(i->d));
    else buf_f(P->b, "%s.%s %s, %s;", op, px_bits(i->mt), R(i->d), R(i->a));
}

static void px_addr(Ptx *P, Ins *i, const char **reg, int64_t *off) {
    *reg = R(i->a);
    *off = i->u.i;
    if (*off > 0x7fffffff || *off < -0x7fffffff) { buf_f(P->b, "add.s64 %%u0, %s, %lld; ", *reg, (long long)*off); *reg = "%u0"; *off = 0; }
}

static void px_math(Ptx *P, Ins *i) {
    const char *t = px_ty[i->ty];
    static const char *const one[M_END] = {[M_SQRT] = "sqrt.rn", [M_FABS] = "abs", [M_NSIN] = "sin.approx", [M_NCOS] = "cos.approx", [M_NEXP2] = "ex2.approx",
        [M_NLOG2] = "lg2.approx", [M_NRSQRT] = "rsqrt.approx", [M_NRECIP] = "rcp.approx"};
    switch (i->sub) {
    case M_FLOOR: case M_CEIL: case M_TRUNC: case M_RINT:
        buf_f(P->b, "cvt.%s.%s.%s %s, %s;", i->sub == M_FLOOR ? "rmi" : i->sub == M_CEIL ? "rpi" : i->sub == M_TRUNC ? "rzi" : "rni", t, t, R(i->d), R(i->a));
        break;
    case M_FMA: buf_f(P->b, "fma.rn.%s %s, %s, %s, %s;", t, R(i->d), R(i->a), R(i->b), R(i->c)); break;
    case M_FMIN: case M_FMAX: buf_f(P->b, "%s.%s %s, %s, %s;", i->sub == M_FMIN ? "min" : "max", t, R(i->d), R(i->a), R(i->b)); break;
    case M_COPYSIGN: buf_f(P->b, "copysign.%s %s, %s, %s;", t, R(i->d), R(i->b), R(i->a)); break; /* the sign comes first */
    case M_NDIV: buf_f(P->b, "div.%s.%s %s, %s, %s;", i->ty == F32 ? "approx" : "rn", t, R(i->d), R(i->a), R(i->b)); break;
    default: buf_f(P->b, "%s.%s %s, %s;", one[i->sub], t, R(i->d), R(i->a));
    }
}

/* The work-items of a warp together: lane l is work-item l % 32 of the group. The last warp may not
   be full, and what is read from a lane that does not exist is not defined. */
static void px_wave(Ptx *P, Ins *i) {
    static const char *const op[] = {"add", "min", "max"};
    Buf *b = P->b;
    int w = i->sub, wide = w <= W_CAST && ir_size(i->mt) == 8, s, how = w / 3 * 3, k;
    const char *T = w <= W_CAST ? px_ty[w % 3 == W_ADD && i->mt < F32 ? (wide ? I64 : I32) : i->mt] : "";
    buf_f(b, "mov.u32 %%w0, %%tid.z; mov.u32 %%w1, %%ntid.y; mov.u32 %%w2, %%tid.y; mad.lo.u32 %%w0, %%w0, %%w1, %%w2; mov.u32 %%w1, %%ntid.x; mov.u32 %%w2, %%tid.x; mad.lo.u32 %%w0, %%w0, %%w1, %%w2;\n"); /* w0: the item */
    buf_f(b, "  mov.u32 %%w2, %%ntid.y; mul.lo.u32 %%w1, %%w1, %%w2; mov.u32 %%w2, %%ntid.z; mul.lo.u32 %%w1, %%w1, %%w2;\n  "); /* w1: how many there are */
    switch (w) {
    case W_ELECT: buf_f(b, "and.b32 %%w0, %%w0, 31; setp.eq.u32 %%p0, %%w0, 0; selp.b32 %s, 1, 0, %%p0;", R(i->d)); return;
    case W_MOST: buf_f(b, "min.u32 %s, %%w1, 32;", R(i->d)); return;
    case W_COUNT: buf_f(b, "add.u32 %%w1, %%w1, 31; shr.u32 %s, %%w1, 5;", R(i->d)); return;
    case W_ID: buf_f(b, "shr.u32 %s, %%w0, 5;", R(i->d)); return;
    case W_LID: buf_f(b, "and.b32 %s, %%w0, 31;", R(i->d)); return;
    }
    buf_f(b, "and.b32 %%w2, %%w0, -32; sub.u32 %%w1, %%w1, %%w2; min.u32 %%w1, %%w1, 32; and.b32 %%w0, %%w0, 31;\n  "); /* w0: the lane, w1: how many lanes */
    if (w == W_SIZE) { buf_f(b, "mov.u32 %s, %%w1;", R(i->d)); return; }
    buf_f(b, "mov.u32 %%w2, 1; shl.b32 %%w2, %%w2, %%w1; sub.u32 %%w2, %%w2, 1;\n  "); /* w2: their bits; a shift by 32 gives 0 */
    if (w == W_BARRIER) { buf_f(b, "membar.cta; bar.warp.sync %%w2; membar.cta;"); return; }
    if (wide) buf_f(b, "mov.b64 {%%w4, %%w5}, %s; ", R(i->a)); else buf_f(b, "mov.b32 %%w4, %s; ", R(i->a));
#define GET(mode, x, y) do { for (k = 0; k <= wide; k++) buf_f(b, "shfl.sync.%s.b32 %%w%d, %%w%d, %s, %s, %%w2; ", mode, 6 + k, 4 + k, x, y); } while (0)
#define PAIR(r, n) (wide ? buf_f(b, "mov.b64 %%%s, {%%w%d, %%w%d}; ", r, n, (n) + 1) : (void)0)
    if (w == W_CAST) GET("idx", R(i->b), "31");
    else {
        const char *cls = i->mt == F64 ? "d" : i->mt == F32 ? "f" : wide ? "l" : "i"; /* the value is in x, what comes from others in y */
        char x[8], y[8];
        snprintf(x, sizeof x, "%%x%s0", cls); snprintf(y, sizeof y, "%%x%s1", cls);
#define TAKE(r, n) do { if (wide) buf_f(b, "mov.b64 %s, {%%w%d, %%w%d}; ", r, n, (n) + 1); else buf_f(b, "mov.b32 %s, %%w%d; ", r, n); } while (0)
#define SPLIT(r) do { if (wide) buf_f(b, "mov.b64 {%%w4, %%w5}, %s; ", r); else buf_f(b, "mov.b32 %%w4, %s; ", r); } while (0)
        if (how == W_EXCLUSIVE) { /* that of the lane below; the first one gets what changes nothing */
            uint64_t none = w % 3 == W_ADD ? 0 : i->mt == F32 ? (w % 3 == W_MIN ? 0x7f800000u : 0xff800000u) : i->mt == F64 ? (w % 3 == W_MIN ? 0x7ff0000000000000ull : 0xfff0000000000000ull)
                : w % 3 == W_MIN ? (i->mt == I64 ? INT64_MAX : i->mt == U64 ? UINT64_MAX : i->mt == I32 ? INT32_MAX : UINT32_MAX) : (i->mt == I64 ? (uint64_t)INT64_MIN : i->mt == I32 ? (uint32_t)INT32_MIN : 0);
            GET("up", "1", "0");
            buf_f(b, "setp.eq.u32 %%p0, %%w0, 0; selp.b32 %%w4, 0x%x, %%w6, %%p0; ", (unsigned)none);
            if (wide) buf_f(b, "selp.b32 %%w5, 0x%x, %%w7, %%p0; ", (unsigned)(none >> 32));
        }
        TAKE(x, 4);
        for (s = how ? 1 : 16; s && s < 32; s = how ? s * 2 : s / 2) {
            char at[12];
            sprintf(at, "%d", s);
            buf_f(b, "\n  ");
            if (how) { GET("up", at, "0"); buf_f(b, "setp.ge.u32 %%p0, %%w0, %d; ", s); }
            else { GET("bfly", at, "31"); buf_f(b, "xor.b32 %%w3, %%w0, %d; setp.lt.u32 %%p0, %%w3, %%w1; ", s); }
            TAKE(y, 6);
            buf_f(b, "@%%p0 %s.%s %s, %s, %s; ", op[w % 3], T, x, x, y);
            SPLIT(x);
        }
        if (!how) { buf_f(b, "\n  "); GET("idx", "0", "31"); } /* lane 0 has everything, even if the warp is not full */
        else { for (k = 0; k <= wide; k++) buf_f(b, "mov.b32 %%w%d, %%w%d; ", 6 + k, 4 + k); }
    }
    if (wide) buf_f(b, "mov.b64 %s, {%%w6, %%w7};", R(i->d)); else buf_f(b, "mov.b32 %s, %%w6;", R(i->d));
#undef GET
#undef PAIR
#undef TAKE
#undef SPLIT
}

static void px_ins(Ptx *P, Ins *i) {
    static const char *const cmp[] = {"eq", "ne", "lt", "le", "gt", "ge"};
    Buf *b = P->b;
    int t = i->op <= O_NOT ? i->mt : i->ty, flt = t >= F32;
    const char *T = px_ty[t], *reg;
    int64_t off;
    if (i->op == I_LABEL) { buf_f(b, "L%d:\n", (int)i->u.i); return; }
    buf_f(b, "  ");
    switch (i->op) {
    case O_ADD: case O_SUB: buf_f(b, "%s%s.%s %s, %s, %s;", i->op == O_ADD ? "add" : "sub", flt ? ".rn" : "", flt ? T : ir_class(t) == I64 ? "s64" : "s32", R(i->d), R(i->a), R(i->b)); break;
    case O_MUL: buf_f(b, "mul.%s.%s %s, %s, %s;", flt ? "rn" : "lo", T, R(i->d), R(i->a), R(i->b)); break;
    case O_DIV: buf_f(b, "div%s.%s %s, %s, %s;", flt ? ".rn" : "", T, R(i->d), R(i->a), R(i->b)); break;
    case O_REM: buf_f(b, "rem.%s %s, %s, %s;", T, R(i->d), R(i->a), R(i->b)); break;
    case O_AND: case O_OR: case O_XOR: buf_f(b, "%s.%s %s, %s, %s;", i->op == O_AND ? "and" : i->op == O_OR ? "or" : "xor", px_bits(t), R(i->d), R(i->a), R(i->b)); break;
    case O_SHL: reg = px_shift(P, i->b); buf_f(b, "shl.%s %s, %s, %s;", px_bits(t), R(i->d), R(i->a), reg); break;
    case O_SHR: reg = px_shift(P, i->b); buf_f(b, "shr.%s %s, %s, %s;", T, R(i->d), R(i->a), reg); break;
    case O_EQ: case O_NE: case O_LT: case O_LE: case O_GT: case O_GE:
        buf_f(b, "setp.%s.%s %%p0, %s, %s; selp.b32 %s, 1, 0, %%p0;", flt && i->op == O_NE ? "neu" : cmp[i->op - O_EQ], T, R(i->a), R(i->b), R(i->d));
        break;
    case O_NEG: buf_f(b, "neg.%s %s, %s;", flt ? T : ir_class(t) == I64 ? "s64" : "s32", R(i->d), R(i->a)); break;
    case O_NOT: buf_f(b, "not.%s %s, %s;", px_bits(t), R(i->d), R(i->a)); break;
    case I_JMP: buf_f(b, "bra L%d;", (int)i->u.i); break;
    case I_BR: px_test(P, i->a); buf_f(b, "@%%p0 bra L%d;", (int)i->u.i); break;
    case I_BRZ: px_test(P, i->a); buf_f(b, "@!%%p0 bra L%d;", (int)i->u.i); break;
    case I_RET: buf_f(b, "ret;"); break;
    case I_MOV: buf_f(b, "mov.%s %s, %s;", px_bits(i->ty), R(i->d), R(i->a)); break;
    case I_ICONST: if (ir_class(i->ty) == I64) buf_f(b, "mov.b64 %s, 0x%llx;", R(i->d), (unsigned long long)i->u.i); else buf_f(b, "mov.b32 %s, 0x%x;", R(i->d), (unsigned)i->u.i); break;
    case I_FCONST: {
        float f = (float)i->u.f;
        uint32_t u;
        uint64_t v;
        memcpy(&u, &f, 4);
        memcpy(&v, &i->u.f, 8);
        if (i->ty == F32) buf_f(b, "mov.f32 %s, 0f%08X;", R(i->d), (unsigned)u); else buf_f(b, "mov.f64 %s, 0d%016llX;", R(i->d), (unsigned long long)v);
        break;
    }
    case I_SLOT: buf_f(b, "mov.u64 %s, depot+%lld;", R(i->d), (long long)P->slot[i->u.i]); break;
    case I_LOCAL: buf_f(b, "mov.u64 %s, dyn+%lld;", R(i->d), (long long)i->u.i); break;
    case I_GLOBAL: buf_f(b, "mov.u64 %s, g%d;", R(i->d), (int)i->u.i); break;
    case I_ARG: buf_f(b, "ld.param.%s %s, [A+%d];", px_ty[i->mt], R(i->d), (int)i->u.i); break;
    case I_CTX:
        if (i->u.i < CX_OFFSET) {
            static const char *const v[] = {"tid", "ctaid", "ntid", "nctaid"};
            int dim = (int)(i->u.i % 3), what = (int)(i->u.i / 3), at = P->k->argsize + (int)sizeof(rh_Hidden);
            if (dim && what == CX_NGROUPS / 3) { buf_f(b, "ld.param.u32 %%t0, [A+%d]; cvt.u64.u32 %s, %%t0;", at + (int)offsetof(rh_Part, groups) + (dim - 1) * 4, R(i->d)); break; }
            buf_f(b, "mov.u32 %%t0, %%%s.%c; ", v[what], "xyz"[dim]);
            if (dim && what == CX_GROUP / 3) buf_f(b, "ld.param.u32 %%t1, [A+%d]; add.u32 %%t0, %%t0, %%t1; ", at + (int)offsetof(rh_Part, base) + (dim - 1) * 4);
            buf_f(b, "cvt.u64.u32 %s, %%t0;", R(i->d));
        } else if (i->u.i == CX_DIM) buf_f(b, "ld.param.u32 %%t0, [A+%d]; cvt.u64.u32 %s, %%t0;", P->k->argsize + (int)offsetof(rh_Hidden, work_dim), R(i->d));
        else buf_f(b, "ld.param.u64 %s, [A+%d];", R(i->d), P->k->argsize + (int)(i->u.i == CX_PRINTF ? offsetof(rh_Hidden, printf_buf) : (size_t)(i->u.i - CX_OFFSET) * 8));
        break;
    case I_SEL: px_test(P, i->a); buf_f(b, "selp.%s %s, %s, %s, %%p0;", px_bits(i->ty), R(i->d), R(i->b), R(i->c)); break;
    case I_EXT: buf_f(b, "cvt.%s.%s %s, %s;", i->mt == I8 || i->mt == I16 ? "s32" : "u32", px_ty[i->mt], R(i->d), R(i->a)); break;
    case I_CVT: {
        int from = i->mt, ffrom = from >= F32;
        if (!flt && !ffrom && ir_class(t) == ir_class(from)) buf_f(b, "mov.%s %s, %s;", px_bits(t), R(i->d), R(i->a));
        else buf_f(b, "cvt%s.%s.%s %s, %s;", !flt && ffrom ? ".rzi" : flt && (!ffrom || (t == F32 && from == F64)) ? ".rn" : "", T, px_ty[from], R(i->d), R(i->a));
        break;
    }
    case I_BITS: buf_f(b, "mov.%s %s, %s;", px_bits(i->ty), R(i->d), R(i->a)); break;
    case I_LOAD: px_addr(P, i, &reg, &off); buf_f(b, "ld%s.%s.%s %s, [%s+%lld];", i->vol && i->as != RH_PRIVATE ? ".volatile" : "", px_space(i->as), px_ty[i->mt], R(i->d), reg, (long long)off); break;
    case I_STORE: px_addr(P, i, &reg, &off); buf_f(b, "st%s.%s.%s [%s+%lld], %s;", i->vol && i->as != RH_PRIVATE ? ".volatile" : "", px_space(i->as), px_ty[i->mt], reg, (long long)off, R(i->b)); break;
    case I_ATOM: {
        static const char *const f[] = {"add", "add", "exch", "cas", "min", "max", "and", "or", "xor"};
        int wide = ir_size(i->mt) == 8;
        const char *y = i->mt >= F32 ? px_ty[i->mt] : i->sub == AT_ADD || i->sub == AT_SUB ? (wide ? "u64" : "u32") : i->sub == AT_MIN || i->sub == AT_MAX ? px_ty[i->mt] : px_bits(i->mt), *v = R(i->b);
        if (i->sub == AT_SUB) { buf_f(b, "neg.%s %s, %s; ", wide ? "s64" : "s32", wide ? "%u0" : "%t0", v); v = wide ? "%u0" : "%t0"; }
        buf_f(b, "atom.%s.%s.%s %s, [%s], %s%s%s;", px_space(i->as), f[i->sub], y, R(i->d), R(i->a), v, i->sub == AT_CAS ? ", " : "", i->sub == AT_CAS ? R(i->c) : "");
        break;
    }
    case I_BARRIER: buf_f(b, "bar.sync 0;"); break;
    case I_WAVE: px_wave(P, i); break;
    case I_FENCE: buf_f(b, i->u.i & 2 ? "membar.gl;" : "membar.cta;"); break;
    case I_MULHI: buf_f(b, "mul.hi.%s %s, %s, %s;", px_ty[i->mt], R(i->d), R(i->a), R(i->b)); break;
    case I_CLZ: px_count(P, i, "clz"); break;
    case I_POPC: px_count(P, i, "popc"); break;
    case I_F2H: buf_f(b, "cvt.rn.f16.f32 %%h0, %s; cvt.u32.u16 %s, %%h0;", R(i->a), R(i->d)); break;
    case I_H2F: buf_f(b, "cvt.u16.u32 %%h0, %s; cvt.f32.f16 %s, %%h0;", R(i->a), R(i->d)); break;
    case I_MATH: px_math(P, i); break;
    }
    buf_f(b, "\n");
}

static void px_global(CC *C, Buf *b, int n) {
    Global *g = &C->glob[n];
    int64_t i, w = (g->size + 7) / 8;
    int r;
    if (g->out) return;
    g->out = 1;
    for (r = 0; r < g->nrel; r++) px_global(C, b, g->rel[r].global); /* PTX wants them defined first */
    buf_f(b, ".global .align %d .u64 g%d[%d] = {", g->align > 8 ? g->align : 8, n, (int)(w ? w : 1));
    for (i = 0; i < w; i++) {
        uint64_t v = 0;
        memcpy(&v, g->data + i * 8, (size_t)(g->size - i * 8 < 8 ? g->size - i * 8 : 8));
        for (r = 0; r < g->nrel; r++) if (g->rel[r].off == i * 8) break;
        if (r < g->nrel) buf_f(b, "%sg%d+%lld", i ? "," : "", g->rel[r].global, (long long)g->rel[r].add);
        else buf_f(b, "%s0x%llx", i ? "," : "", (unsigned long long)v);
    }
    buf_f(b, "%s};\n", w ? "" : "0");
}

char *rh_emit_ptx(rh_Module *m, int sm) {
    CC *C = m->priv;
    Buf b = {0};
    int i, j;
    if (sm > 70 || !sm) sm = 70; /* newer GPUs take code for older ones */
    buf_f(&b, "// rhea\n.version %s\n.target sm_%d\n.address_size 64\n.extern .shared .align 16 .b8 dyn[];\n", sm < 70 ? "6.0" : "7.0", sm);
    glob_closure(C);
    for (i = 0; i < C->nglob; i++) if (C->glob[i].used) px_global(C, &b, i);
    for (i = 0; i < m->nkernel; i++) {
        Ptx P;
        int64_t at = 0;
        int align = 16;
        P.C = C; P.b = &b; P.k = &m->kernel[i]; P.f = ir_oneway(C, C->fnv[P.k->fn]);
        P.slot = cc_xalloc(NULL, ((size_t)P.f->nslot + 1) * sizeof *P.slot);
        for (j = 0; j < P.f->nslot; j++) {
            Slot *s = &P.f->slot[j];
            at = (at + s->align - 1) & ~(int64_t)(s->align - 1);
            P.slot[j] = at;
            at += s->size;
            if (s->align > align) align = s->align;
        }
        buf_f(&b, "\n.visible .entry k%d(.param .align 8 .b8 A[%d])\n{\n", (int)(P.k - C->kern), /* names may be too long for the driver */ P.k->argsize + (int)(sizeof(rh_Hidden) + sizeof(rh_Part)));
        if (at) buf_f(&b, "  .local .align %d .b8 depot[%lld];\n", align, (long long)at);
        buf_f(&b, "  .reg .pred %%p<1>; .reg .b32 %%t<2>; .reg .b16 %%h<1>; .reg .b64 %%u<1>; .reg .b32 %%w<8>; .reg .b32 %%xi<2>; .reg .b64 %%xl<2>; .reg .f32 %%xf<2>; .reg .f64 %%xd<2>;\n  .reg .b32 %%i<%d>; .reg .b64 %%l<%d>; .reg .f32 %%f<%d>; .reg .f64 %%d<%d>;\n", P.f->nreg, P.f->nreg, P.f->nreg, P.f->nreg);
        for (j = 0; j < P.f->nins; j++) px_ins(&P, &P.f->ins[j]);
        buf_f(&b, "}\n");
        free(P.slot);
    }
    return b.p;
}
#undef R
