/* IR to SPIR-V for Vulkan, for GPUs of any maker. Every kernel becomes a module
   of its own. Addresses of global memory are real ones (buffer device
   addresses); those of __local and private memory are offsets into arrays. */

enum { /* the operations we use, numbered as in the SPIR-V specification */
    Sp_Extension = 10, Sp_ExtInstImport, Sp_ExtInst, Sp_MemoryModel = 14, Sp_EntryPoint, Sp_ExecutionMode, Sp_Capability, Sp_TypeVoid = 19, Sp_TypeBool,
    Sp_TypeInt, Sp_TypeFloat, Sp_TypeVector, Sp_TypeArray = 28, Sp_TypeStruct = 30, Sp_TypePointer = 32, Sp_TypeFunction, Sp_Constant = 43, Sp_ConstantNull = 46,
    Sp_Function = 54, Sp_FunctionEnd = 56, Sp_Variable = 59, Sp_Load = 61, Sp_Store, Sp_AccessChain = 65, Sp_Decorate = 71, Sp_MemberDecorate,
    Sp_CompositeConstruct = 80, Sp_CompositeExtract, Sp_ConvertFToU = 109, Sp_ConvertFToS, Sp_ConvertSToF, Sp_ConvertUToF, Sp_UConvert, Sp_SConvert, Sp_FConvert,
    Sp_ConvertUToPtr = 120, Sp_Bitcast = 124, Sp_SNegate = 126, Sp_FNegate, Sp_IAdd, Sp_FAdd, Sp_ISub, Sp_FSub, Sp_IMul, Sp_FMul, Sp_UDiv, Sp_SDiv, Sp_FDiv, Sp_UMod,
    Sp_UMulExtended = 151, Sp_SMulExtended, Sp_LogicalOr = 166, Sp_LogicalAnd, Sp_Select = 169, Sp_IEqual, Sp_INotEqual, Sp_UGreaterThan, Sp_SGreaterThan, Sp_UGreaterThanEqual,
    Sp_SGreaterThanEqual, Sp_ULessThan, Sp_SLessThan, Sp_ULessThanEqual, Sp_SLessThanEqual, Sp_FOrdEqual, Sp_FUnordNotEqual = 183, Sp_FOrdLessThan,
    Sp_FOrdGreaterThan = 186, Sp_FOrdLessThanEqual = 188, Sp_FOrdGreaterThanEqual = 190, Sp_ShiftRightLogical = 194, Sp_ShiftRightArithmetic, Sp_ShiftLeftLogical,
    Sp_BitwiseOr, Sp_BitwiseXor, Sp_BitwiseAnd, Sp_Not, Sp_BitCount = 205, Sp_ControlBarrier = 224, Sp_MemoryBarrier, Sp_AtomicExchange = 229, Sp_AtomicCompareExchange,
    Sp_AtomicIAdd = 234, Sp_AtomicISub, Sp_AtomicSMin, Sp_AtomicUMin, Sp_AtomicSMax, Sp_AtomicUMax, Sp_AtomicAnd, Sp_AtomicOr, Sp_AtomicXor, Sp_LoopMerge = 246,
    Sp_SelectionMerge, Sp_Label, Sp_Branch, Sp_BranchConditional, Sp_Return = 253, Sp_Unreachable = 255, Sp_ExecutionModeId = 331, Sp_GroupNonUniformElect = 333, Sp_GroupNonUniformShuffle = 345, Sp_GroupNonUniformIAdd = 349, Sp_GroupNonUniformFAdd, Sp_GroupNonUniformSMin = 353, Sp_GroupNonUniformUMin, Sp_GroupNonUniformFMin, Sp_GroupNonUniformSMax, Sp_GroupNonUniformUMax, Sp_GroupNonUniformFMax,
    Sp_FmaKHR = 4427, Sp_AtomicFMin = 5614, Sp_AtomicFMax, Sp_AtomicFAdd = 6035
};
enum { SC_INPUT = 1, SC_WORKGROUP = 4, SC_FUNCTION = 7, SC_PUSH = 9, SC_PHYSICAL = 5349 };                   /* storage classes */
enum { GL_ROUNDEVEN = 2, GL_TRUNC, GL_FABS, GL_FLOOR = 8, GL_CEIL, GL_SIN = 13, GL_COS, GL_EXP2 = 29, GL_LOG2, GL_SQRT, GL_INVERSESQRT, GL_FMA = 50, GL_UMIN = 38, GL_FINDUMSB = 75, GL_NMIN = 79, GL_NMAX };
enum { SEM_BOTH = 8 | 0x40 | 0x100 | 0x2000 | 0x4000 };  /* acquire and release, all memory, make available and visible */

typedef struct { uint32_t *p; int n, cap; } Words;
typedef struct { int *v; int n; } Set;
typedef struct Loop { struct Loop *up; int hdr; uint32_t merge, cont; Set breaks; } Loop;

typedef struct {
    int from, to;       /* its instructions, without the jump at the end */
    int s[2], cond;     /* where it goes: s[0] if register cond is true; -1 if nowhere */
    int rpo, idom;      /* place in reverse postorder, -1 if never reached */
    int loop, up;       /* header of the innermost loop around it; for a header, that of the next one */
    int npred, inl;     /* jumps to it that are not back edges; generated in the place of the only jump */
    int in, out, next;  /* lists of blocks that follow it: in the same loop, and after the loop it begins */
} BB;

typedef struct {
    CC *C; Func *f; rh_Kernel *k;
    const rh_SpvTarget *t;
    Words deco, glob, var, body;
    uint32_t next, *tab; int ntab, captab;
    uint32_t *konst, *val, *bval, *reg;   /* for each register: constant, value and truth value in this block, variable */
    int64_t *kval; int *stamp, now;       /* the last two are valid if stamp is now */
    int *slotof, *own; int64_t *slotat; uint32_t *slotvar, depot; int64_t ndepot;
    uint32_t main, ext, push, lid, wgid, esc, local[4], face[12]; int nface;
    int size_at[3], local_at[4];
    uint32_t f32, f64;                    /* the types, if used */
    int small, atomic64, flatom, fma, argpush, dead, waves, shuffles, hide;
    uint32_t wave[4];                     /* the size, number, .. of sub-groups */
    BB *b; int nb, *order, nreach, bad;
    Loop *loop;
} Spv;

/* ---- words, types and constants ---- */

static void sw(Words *w, uint32_t x) { GROW(w->p, w->n, w->cap); w->p[w->n++] = x; }
static void sw_op(Words *w, int op, int n, ...) {
    va_list ap;
    sw(w, (uint32_t)(n + 1) << 16 | (uint32_t)op);
    va_start(ap, n);
    while (n-- > 0) sw(w, va_arg(ap, uint32_t));
    va_end(ap);
}
static void sw_str(Words *w, int op, uint32_t id, const char *s) { /* an operation with a string at its end */
    int n = (int)strlen(s) / 4 + 1, i;
    sw(w, (uint32_t)(n + 1 + (id != 0)) << 16 | (uint32_t)op);
    if (id) sw(w, id);
    for (i = 0; i < n; i++) { uint32_t v = 0; strncpy((char *)&v, s + i * 4, 4); sw(w, v); }
}

/* A type or constant; the same one is only made once. a: the operands without the result. */
static uint32_t sp_def(Spv *S, int op, int typed, int n, uint32_t a, uint32_t b, uint32_t c) {
    uint32_t v[3], h = (uint32_t)op * 31 + (uint32_t)n, i, id, *w;
    int k, at;
    v[0] = a; v[1] = b; v[2] = c;
    for (k = 0; k < n; k++) h = (h ^ v[k]) * 0x9e3779b1u, h ^= h >> 15;
    if (S->ntab * 2 >= S->captab) {
        uint32_t *old = S->tab;
        int cap = S->captab;
        S->captab = cap ? cap * 2 : 256;
        S->tab = cc_xalloc(NULL, (size_t)S->captab * 2 * sizeof *S->tab);
        memset(S->tab, 0, (size_t)S->captab * 2 * sizeof *S->tab);
        for (k = 0; k < cap; k++) if (old[k * 2 + 1]) { for (i = old[k * 2]; S->tab[(i % (uint32_t)S->captab) * 2 + 1]; i++) {} S->tab[(i % (uint32_t)S->captab) * 2] = old[k * 2]; S->tab[(i % (uint32_t)S->captab) * 2 + 1] = old[k * 2 + 1]; }
        free(old);
    }
    for (i = h; ; i++) {
        at = (int)(i % (uint32_t)S->captab) * 2;
        if (!S->tab[at + 1]) break;
        if (S->tab[at] != h) continue;
        w = &S->glob.p[S->tab[at + 1] - 1];
        if (w[0] != ((uint32_t)(n + 2) << 16 | (uint32_t)op)) continue;
        for (k = 0; k < n && w[typed ? (k ? k + 2 : 1) : k + 2] == v[k]; k++) {}
        if (k == n) return w[1 + typed];
    }
    S->tab[at] = h;
    S->tab[at + 1] = (uint32_t)S->glob.n + 1;
    S->ntab++;
    id = S->next++;
    sw(&S->glob, (uint32_t)(n + 2) << 16 | (uint32_t)op);
    if (typed) { sw(&S->glob, a); sw(&S->glob, id); } else sw(&S->glob, id);
    for (k = typed; k < n; k++) sw(&S->glob, v[k]);
    return id;
}

static uint32_t sp_int(Spv *S, int bytes) { if (bytes < 4) S->small = 1; return sp_def(S, Sp_TypeInt, 0, 2, (uint32_t)bytes * 8, 0, 0); }
static uint32_t sp_bool(Spv *S) { return sp_def(S, Sp_TypeBool, 0, 0, 0, 0, 0); }
static uint32_t sp_type(Spv *S, int ty) { /* of a register */
    int c = ir_class(ty);
    uint32_t t = c >= F32 ? sp_def(S, Sp_TypeFloat, 0, 1, c == F32 ? 32 : 64, 0, 0) : sp_int(S, c == I32 ? 4 : 8);
    if (c == F32) S->f32 = t;
    if (c == F64) S->f64 = t;
    return t;
}
static uint32_t sp_ptr(Spv *S, int cls, uint32_t ty) { return sp_def(S, Sp_TypePointer, 0, 2, (uint32_t)cls, ty, 0); }
static uint32_t sp_vec(Spv *S, int n) { return sp_def(S, Sp_TypeVector, 0, 2, sp_int(S, 4), (uint32_t)n, 0); }
static uint32_t sp_u32(Spv *S, uint32_t v) { return sp_def(S, Sp_Constant, 1, 2, sp_int(S, 4), v, 0); }
static uint32_t sp_u64(Spv *S, uint64_t v) { return sp_def(S, Sp_Constant, 1, 3, sp_int(S, 8), (uint32_t)v, (uint32_t)(v >> 32)); }
static uint32_t sp_flo(Spv *S, int ty, double f) {
    uint32_t t = sp_type(S, ty), u;
    uint64_t v;
    float g = (float)f;
    memcpy(&u, &g, 4);
    memcpy(&v, &f, 8);
    return ty == F32 ? sp_def(S, Sp_Constant, 1, 2, t, u, 0) : sp_def(S, Sp_Constant, 1, 3, t, (uint32_t)v, (uint32_t)(v >> 32));
}
static uint32_t sp_patched(Spv *S, uint32_t v, int *at) { /* a constant that is filled in when the kernel is launched */
    uint32_t t = sp_int(S, 4), id = S->next++;
    sw_op(&S->glob, Sp_Constant, 3, t, id, v);
    *at = S->glob.n - 1;
    return id;
}

/* ---- values ---- */

static uint32_t sp_v(Spv *S, int op, uint32_t ty, int n, uint32_t a, uint32_t b, uint32_t c) {
    uint32_t id = S->next++;
    sw(&S->body, (uint32_t)(n + 3) << 16 | (uint32_t)op);
    sw(&S->body, ty);
    sw(&S->body, id);
    if (n > 0) sw(&S->body, a);
    if (n > 1) sw(&S->body, b);
    if (n > 2) sw(&S->body, c);
    return id;
}
static uint32_t sp_gl(Spv *S, int fn, uint32_t ty, int n, uint32_t a, uint32_t b, uint32_t c) { /* of GLSL.std.450 */
    uint32_t id = S->next++;
    sw_op(&S->body, Sp_ExtInst, 4 + n, ty, id, S->ext, (uint32_t)fn, a, b, c);
    return id;
}
static uint32_t sp_fop(Spv *S, int op, uint32_t ty, uint32_t a, uint32_t b) { /* calculated just as written */
    uint32_t id = sp_v(S, op, ty, 2, a, b, 0);
    if (!S->t->strict) sw_op(&S->deco, Sp_Decorate, 2, id, 42);
    return id;
}
#define U32T sp_int(S, 4)
#define U64T sp_int(S, 8)

static uint32_t sp_variable(Spv *S, uint32_t ty) { uint32_t id = S->next++; sw_op(&S->var, Sp_Variable, 3, sp_ptr(S, SC_FUNCTION, ty), id, SC_FUNCTION); return id; }
static uint32_t sp_words(Spv *S, int64_t bytes) { return sp_variable(S, sp_def(S, Sp_TypeArray, 0, 2, U32T, sp_u32(S, (uint32_t)((bytes + 3) / 4)), 0)); }

static uint32_t sp_use(Spv *S, int r) {
    if (S->konst[r]) return S->konst[r];
    if (S->stamp[r] != S->now) {
        uint32_t t = sp_type(S, S->f->reg[r]);
        S->stamp[r] = S->now;
        S->bval[r] = 0;
        S->val[r] = S->reg[r] ? sp_v(S, Sp_Load, t, 1, S->reg[r], 0, 0) : sp_def(S, Sp_ConstantNull, 1, 1, t, 0, 0); /* never written */
    }
    return S->val[r];
}
static void sp_set(Spv *S, int r, uint32_t v) {
    if (S->konst[r]) return;
    S->stamp[r] = S->now;
    S->val[r] = v;
    S->bval[r] = 0;
    if (S->reg[r]) sw_op(&S->body, Sp_Store, 2, S->reg[r], v);
}
static uint32_t sp_test(Spv *S, int r) { /* r != 0 */
    uint32_t v = sp_use(S, r);
    int ty = S->f->reg[r];
    if (!S->konst[r] && S->bval[r]) return S->bval[r];
    if (ty >= F32) return sp_v(S, Sp_FUnordNotEqual, sp_bool(S), 2, v, sp_flo(S, ty, 0), 0);
    return sp_v(S, Sp_INotEqual, sp_bool(S), 2, v, ty == I32 ? sp_u32(S, 0) : sp_u64(S, 0), 0);
}
static int sp_known(Spv *S, int r) { return !S->konst[r] && S->stamp[r] == S->now && S->bval[r]; } /* as a truth value */
static void sp_setbool(Spv *S, int r, uint32_t v) { sp_set(S, r, sp_v(S, Sp_Select, U32T, 3, v, sp_u32(S, 1), sp_u32(S, 0))); if (!S->konst[r]) S->bval[r] = v; }

static uint32_t sp_low(Spv *S, uint32_t v) { return sp_v(S, Sp_UConvert, U32T, 1, v, 0, 0); }
static uint32_t sp_wide(Spv *S, uint32_t v) { return sp_v(S, Sp_UConvert, U64T, 1, v, 0, 0); }
static uint32_t sp_high(Spv *S, uint32_t v) { return sp_low(S, sp_v(S, Sp_ShiftRightLogical, U64T, 2, v, sp_u32(S, 32), 0)); }
static uint32_t sp_pair(Spv *S, uint32_t lo, uint32_t hi) { return sp_v(S, Sp_Bitcast, U64T, 1, sp_v(S, Sp_CompositeConstruct, sp_vec(S, 2), 2, lo, hi, 0), 0, 0); }
static int isneg(int mt) { return mt == I8 || mt == I16 || mt == I32 || mt == I64; } /* a signed type */

/* Between memory, as unsigned integers of the right size, and registers. */
static uint32_t sp_from(Spv *S, int mt, uint32_t v) {
    if (mt < I32) return sp_v(S, isneg(mt) ? Sp_SConvert : Sp_UConvert, U32T, 1, v, 0, 0);
    return mt >= F32 ? sp_v(S, Sp_Bitcast, sp_type(S, mt), 1, v, 0, 0) : v;
}
static uint32_t sp_to(Spv *S, int mt, uint32_t v) {
    if (mt < I32) return sp_v(S, Sp_UConvert, sp_int(S, ir_size(mt)), 1, v, 0, 0);
    return mt >= F32 ? sp_v(S, Sp_Bitcast, sp_int(S, ir_size(mt)), 1, v, 0, 0) : v;
}
static uint32_t sp_small(Spv *S, int mt, uint32_t word, uint32_t shift) { /* a small integer out of a word */
    if (shift) word = sp_v(S, Sp_ShiftRightLogical, U32T, 2, word, shift, 0);
    return sp_from(S, mt, sp_to(S, mt, word));
}

/* ---- memory ---- */

static uint32_t sp_member(Spv *S, int at) { /* a word of the push constants */
    return sp_v(S, Sp_Load, U32T, 1, sp_v(S, Sp_AccessChain, sp_ptr(S, SC_PUSH, U32T), 3, S->push, sp_u32(S, 0), sp_u32(S, (uint32_t)at / 4)), 0, 0);
}

/* A number that is added to an address, in a way that Mesa's RADV does not see it if it is negative. It takes such
   numbers out of addresses, as an offset of 32 bits and the rest. Of v[i - 2], v[i] and v[i + 1] with 8 or 16 bits it
   first makes one read at -2 and then, as that is not aligned, several again: at 0xfffffffe + 2, which loses the
   carry. They read 4 GiB too low, and that resets the GPU, with the desktop on it (Mesa 26.3.3 and older ones). The
   upper half becomes something only known at run time: a launch has at least one group. */
static int sp_hides(Spv *S, int64_t v) { return S->hide && (v < 0 || v > 0x7fffffff); }
static uint32_t sp_hidden(Spv *S, int64_t v) {
    uint32_t some = sp_v(S, Sp_INotEqual, sp_bool(S), 2, sp_member(S, (int)offsetof(rh_Push, groups)), sp_u32(S, 0), 0);
    return sp_pair(S, sp_u32(S, (uint32_t)v), sp_v(S, Sp_Select, U32T, 3, some, sp_u32(S, (uint32_t)((uint64_t)v >> 32)), sp_u32(S, (uint32_t)((uint64_t)v >> 32) ^ 1)));
}

static uint32_t sp_at(Spv *S, int r, int64_t off) { /* an offset with 32 bits */
    uint32_t a;
    if (S->konst[r]) return sp_u32(S, (uint32_t)(S->kval[r] + off));
    a = sp_low(S, sp_use(S, r));
    return off ? sp_v(S, Sp_IAdd, U32T, 2, a, sp_u32(S, (uint32_t)off), 0) : a;
}
static uint32_t sp_shr(Spv *S, int r, int64_t off, int by) { /* the same, divided */
    if (S->konst[r]) return sp_u32(S, (uint32_t)(S->kval[r] + off) >> by);
    return by ? sp_v(S, Sp_ShiftRightLogical, U32T, 2, sp_at(S, r, off), sp_u32(S, (uint32_t)by), 0) : sp_at(S, r, off);
}

static uint32_t sp_block(Spv *S, uint32_t elem, uint32_t len, int stride) { /* struct { elem a[len]; } with a fixed layout */
    uint32_t arr = S->next++, st = S->next++;
    sw_op(&S->glob, Sp_TypeArray, 3, arr, elem, len);
    sw_op(&S->glob, Sp_TypeStruct, 2, st, arr);
    sw_op(&S->deco, Sp_Decorate, 3, arr, 6, stride);
    sw_op(&S->deco, Sp_Decorate, 2, st, 2);
    sw_op(&S->deco, Sp_MemberDecorate, 4, st, 0, 35, 0);
    return st;
}
static uint32_t sp_outer(Spv *S, int cls, uint32_t ty) { /* a variable outside of functions */
    uint32_t p = sp_ptr(S, cls, ty), id = S->next++;
    sw_op(&S->glob, Sp_Variable, 3, p, id, cls);
    S->face[S->nface++] = id;
    return id;
}

static uint32_t sp_pointer(Spv *S, int as, int mt, int r, int64_t off) { /* to __local or global memory */
    int sz = ir_size(mt), lg = sz == 8 ? 3 : sz / 2;
    uint32_t t = sp_int(S, sz), a;
    if (as == RH_LOCAL) {
        if (!S->local[lg]) {
            uint32_t len = sp_patched(S, 16u >> lg, &S->local_at[lg]);
            S->local[lg] = sp_outer(S, SC_WORKGROUP, sp_block(S, t, len, sz));
            sw_op(&S->deco, Sp_Decorate, 2, S->local[lg], 20);
        }
        a = sp_shr(S, r, off, lg);
        return sp_v(S, Sp_AccessChain, sp_ptr(S, SC_WORKGROUP, t), 3, S->local[lg], sp_u32(S, 0), a);
    }
    a = sp_use(S, r);
    if (off) a = sp_v(S, Sp_IAdd, U64T, 2, a, sp_hides(S, off) ? sp_hidden(S, off) : sp_u64(S, (uint64_t)off), 0);
    return sp_v(S, Sp_ConvertUToPtr, sp_ptr(S, SC_PHYSICAL, t), 1, a, 0, 0);
}

static uint32_t sp_word(Spv *S, int r, int64_t off) { /* a pointer to a word of private memory */
    uint32_t var = S->slotof[r] && S->own[S->slotof[r] - 1] ? S->slotvar[S->slotof[r] - 1] : S->depot;
    return sp_v(S, Sp_AccessChain, sp_ptr(S, SC_FUNCTION, U32T), 2, var, sp_shr(S, r, off, 2), 0);
}
static uint32_t sp_bits(Spv *S, int r, int64_t off) { /* the place of a byte in its word */
    if (S->konst[r]) return sp_u32(S, (uint32_t)((S->kval[r] + off) & 3) * 8);
    return sp_v(S, Sp_ShiftLeftLogical, U32T, 2, sp_v(S, Sp_BitwiseAnd, U32T, 2, sp_at(S, r, off), sp_u32(S, 3), 0), sp_u32(S, 3), 0);
}

static void sp_load(Spv *S, Ins *i) {
    int sz = ir_size(i->mt);
    uint32_t v, p;
    if (i->as == RH_PRIVATE) {
        v = sp_v(S, Sp_Load, U32T, 1, sp_word(S, i->a, i->u.i), 0, 0);
        if (sz < 4) { sp_set(S, i->d, sp_small(S, i->mt, v, sp_bits(S, i->a, i->u.i))); return; }
        if (sz == 8) v = sp_pair(S, v, sp_v(S, Sp_Load, U32T, 1, sp_word(S, i->a, i->u.i + 4), 0, 0));
    } else {
        p = sp_pointer(S, i->as, i->mt, i->a, i->u.i);
        v = sp_v(S, Sp_Load, sp_int(S, sz), 3, p, 2 | (i->as == RH_CONSTANT ? 0 : 0x20) | (i->vol ? 1 : 0), (uint32_t)sz); /* aligned, not private */
    }
    sp_set(S, i->d, sp_from(S, i->mt, v));
}

static void sp_store(Spv *S, Ins *i) {
    int sz = ir_size(i->mt);
    uint32_t v = sp_use(S, i->b), p, at, m;
    if (i->as == RH_PRIVATE) {
        if (sz < 4) {
            uint32_t ones = sp_u32(S, sz == 1 ? 0xff : 0xffff);
            p = sp_word(S, i->a, i->u.i);
            at = sp_bits(S, i->a, i->u.i);
            m = sp_v(S, Sp_Not, U32T, 1, sp_v(S, Sp_ShiftLeftLogical, U32T, 2, ones, at, 0), 0, 0);
            v = sp_v(S, Sp_ShiftLeftLogical, U32T, 2, sp_v(S, Sp_BitwiseAnd, U32T, 2, v, ones, 0), at, 0);
            v = sp_v(S, Sp_BitwiseOr, U32T, 2, v, sp_v(S, Sp_BitwiseAnd, U32T, 2, sp_v(S, Sp_Load, U32T, 1, p, 0, 0), m, 0), 0);
            sw_op(&S->body, Sp_Store, 2, p, v);
            return;
        }
        v = sp_to(S, i->mt, v);
        if (sz == 8) {
            uint32_t pair = sp_v(S, Sp_Bitcast, sp_vec(S, 2), 1, v, 0, 0);
            p = sp_word(S, i->a, i->u.i + 4);
            sw_op(&S->body, Sp_Store, 2, p, sp_v(S, Sp_CompositeExtract, U32T, 2, pair, 1, 0));
            v = sp_v(S, Sp_CompositeExtract, U32T, 2, pair, 0, 0);
        }
        p = sp_word(S, i->a, i->u.i);
        sw_op(&S->body, Sp_Store, 2, p, v);
        return;
    }
    v = sp_to(S, i->mt, v);
    p = sp_pointer(S, i->as, i->mt, i->a, i->u.i);
    sw_op(&S->body, Sp_Store, 4, p, v, 0x22 | (i->vol ? 1 : 0), sz);
}

static void sp_atomic(Spv *S, Ins *i) {
    static const uint8_t op[] = {Sp_AtomicIAdd, Sp_AtomicISub, Sp_AtomicExchange, Sp_AtomicCompareExchange, Sp_AtomicSMin, Sp_AtomicSMax, Sp_AtomicAnd, Sp_AtomicOr, Sp_AtomicXor};
    int o = op[i->sub], sz = ir_size(i->mt);
    uint32_t p, b, t = sp_int(S, sz), scope = sp_u32(S, i->as == RH_LOCAL ? 2 : 5), id, none = sp_u32(S, 0);
    if (i->mt >= F32) { /* only in global memory, see gen.c */
        t = sp_type(S, i->mt); b = sp_use(S, i->b);
        p = sp_v(S, Sp_ConvertUToPtr, sp_ptr(S, SC_PHYSICAL, t), 1, sp_use(S, i->a), 0, 0);
        S->flatom |= i->sub == AT_ADD ? (sz == 4 ? RH_FA_ADD32 : RH_FA_ADD64) : sz == 4 ? RH_FA_MINMAX32 : RH_FA_MINMAX64;
        id = S->next++; sw_op(&S->body, i->sub == AT_ADD ? Sp_AtomicFAdd : i->sub == AT_MIN ? Sp_AtomicFMin : Sp_AtomicFMax, 6, t, id, p, scope, none, b);
        sp_set(S, i->d, id);
        return;
    }
    p = sp_pointer(S, i->as, i->mt, i->a, 0); b = sp_use(S, i->b);
    if ((i->sub == AT_MIN || i->sub == AT_MAX) && !isneg(i->mt)) o++;
    if (sz == 8) S->atomic64 = 1;
    if (i->sub == AT_CAS) {
        uint32_t c = sp_use(S, i->c);
        id = S->next++;
        sw_op(&S->body, o, 8, t, id, p, scope, none, none, c, b);
    } else { id = S->next++; sw_op(&S->body, o, 6, t, id, p, scope, none, b); }
    sp_set(S, i->d, id);
}

static uint32_t sp_member8(Spv *S, int at) { uint32_t lo = sp_member(S, at); return sp_pair(S, lo, sp_member(S, at + 4)); }

static uint32_t sp_argword(Spv *S, int off) {
    uint32_t a;
    if (S->argpush) return sp_member(S, (int)sizeof(rh_Push) + off);
    a = sp_v(S, Sp_IAdd, U64T, 2, sp_member8(S, (int)offsetof(rh_Push, args)), sp_u64(S, (uint64_t)off), 0);
    return sp_v(S, Sp_Load, U32T, 3, sp_v(S, Sp_ConvertUToPtr, sp_ptr(S, SC_PHYSICAL, U32T), 1, a, 0, 0), 2, 4);
}
static uint32_t sp_arg(Spv *S, int mt, int off) { /* reads the argument block */
    uint32_t v = sp_argword(S, off & ~3);
    if (ir_size(mt) < 4) return sp_small(S, mt, v, off & 3 ? sp_u32(S, (uint32_t)(off & 3) * 8) : 0);
    if (ir_size(mt) == 8) v = sp_pair(S, v, sp_argword(S, off + 4));
    return sp_from(S, mt, v);
}

static uint32_t sp_input(Spv *S, uint32_t *var, int builtin, int d) {
    if (!*var) { *var = sp_outer(S, SC_INPUT, sp_vec(S, 3)); sw_op(&S->deco, Sp_Decorate, 3, *var, 11, builtin); }
    return sp_v(S, Sp_CompositeExtract, U32T, 2, sp_v(S, Sp_Load, sp_vec(S, 3), 1, *var, 0, 0), (uint32_t)d, 0);
}

static uint32_t sp_ctx(Spv *S, int what) {
    int d = what % 3;
    if (what >= CX_OFFSET) {
        if (what == CX_DIM) return sp_wide(S, sp_arg(S, U32, S->k->argsize + (int)offsetof(rh_Hidden, work_dim)));
        return sp_arg(S, U64, S->k->argsize + (what == CX_PRINTF ? (int)offsetof(rh_Hidden, printf_buf) : d * 8));
    }
    switch (what / 3) {
    case 0: return sp_wide(S, sp_input(S, &S->lid, 27, d));
    case 1: return sp_wide(S, sp_v(S, Sp_IAdd, U32T, 2, sp_input(S, &S->wgid, 26, d), sp_member(S, (int)offsetof(rh_Push, base) + d * 4), 0)); /* a launch may be done in parts */
    case 2: return sp_wide(S, S->main + 1 + (uint32_t)d);
    }
    return sp_wide(S, sp_member(S, (int)offsetof(rh_Push, groups) + d * 4));
}

static uint32_t sp_wave(Spv *S, int n, int builtin) { /* a number that is built in */
    if (!S->wave[n]) { S->wave[n] = sp_outer(S, SC_INPUT, U32T); sw_op(&S->deco, Sp_Decorate, 3, S->wave[n], 11, builtin); }
    return sp_v(S, Sp_Load, U32T, 1, S->wave[n], 0, 0);
}

/* ---- instructions ---- */

static void sp_together(Spv *S, Ins *i) { /* I_WAVE */
    static const uint16_t op[3][3] = {{Sp_GroupNonUniformIAdd, Sp_GroupNonUniformIAdd, Sp_GroupNonUniformFAdd}, {Sp_GroupNonUniformUMin, Sp_GroupNonUniformSMin, Sp_GroupNonUniformFMin},
        {Sp_GroupNonUniformUMax, Sp_GroupNonUniformSMax, Sp_GroupNonUniformFMax}};
    uint32_t in = sp_u32(S, 3), t, a, b, id;
    S->waves = 1;
    switch (i->sub) {
    case W_BARRIER: sw_op(&S->body, Sp_ControlBarrier, 3, in, sp_u32(S, 2), sp_u32(S, SEM_BOTH)); return;
    case W_ELECT: sp_setbool(S, i->d, sp_v(S, Sp_GroupNonUniformElect, sp_bool(S), 1, in, 0, 0)); return;
    case W_SIZE: sp_set(S, i->d, sp_v(S, Sp_GroupNonUniformIAdd, U32T, 3, in, 0, sp_u32(S, 1))); return; /* the built-in number is how many there could be */
    case W_COUNT: sp_set(S, i->d, sp_wave(S, 1, 38)); return;
    case W_ID: sp_set(S, i->d, sp_wave(S, 2, 40)); return;
    case W_LID: sp_set(S, i->d, sp_wave(S, 3, 41)); return;
    case W_MOST:
        a = sp_v(S, Sp_IMul, U32T, 2, sp_v(S, Sp_IMul, U32T, 2, S->main + 1, S->main + 2, 0), S->main + 3, 0);
        b = sp_wave(S, 0, 36);
        sp_set(S, i->d, sp_v(S, Sp_Select, U32T, 3, sp_v(S, Sp_ULessThan, sp_bool(S), 2, a, b, 0), a, b));
        return;
    }
    t = sp_type(S, i->mt);
    a = sp_use(S, i->a);
    if (i->sub == W_CAST) { S->shuffles = 1; b = sp_use(S, i->b); sp_set(S, i->d, sp_v(S, Sp_GroupNonUniformShuffle, t, 3, in, a, b)); return; }
    id = S->next++;
    sw_op(&S->body, op[i->sub % 3][i->mt >= F32 ? 2 : isneg(i->mt)], 5, t, id, in, i->sub / 3, a);
    sp_set(S, i->d, id);
}

static uint32_t sp_mulhi64(Spv *S, uint32_t a, uint32_t b, int sign) { /* out of products of 32 bits */
#define OP2(op, x, y) sp_v(S, op, U64T, 2, (x), (y), 0)
    uint32_t s32 = sp_u32(S, 32), low = sp_u64(S, 0xffffffffu), al = OP2(Sp_BitwiseAnd, a, low), ah = OP2(Sp_ShiftRightLogical, a, s32), bl = OP2(Sp_BitwiseAnd, b, low), bh = OP2(Sp_ShiftRightLogical, b, s32);
    uint32_t t = OP2(Sp_IMul, al, bl), u, v, r;
    t = OP2(Sp_ShiftRightLogical, t, s32);
    u = OP2(Sp_IMul, ah, bl); u = OP2(Sp_IAdd, u, t);
    v = OP2(Sp_IMul, al, bh); v = OP2(Sp_IAdd, v, OP2(Sp_BitwiseAnd, u, low));
    r = OP2(Sp_IMul, ah, bh); r = OP2(Sp_IAdd, r, OP2(Sp_ShiftRightLogical, u, s32)); r = OP2(Sp_IAdd, r, OP2(Sp_ShiftRightLogical, v, s32));
    if (sign) {
        uint32_t s63 = sp_u32(S, 63);
        r = OP2(Sp_ISub, r, OP2(Sp_BitwiseAnd, OP2(Sp_ShiftRightArithmetic, a, s63), b));
        r = OP2(Sp_ISub, r, OP2(Sp_BitwiseAnd, OP2(Sp_ShiftRightArithmetic, b, s63), a));
    }
    return r;
#undef OP2
}

static void sp_math(Spv *S, Ins *i) {
    uint32_t t = sp_type(S, i->ty), a = sp_use(S, i->a), b = mathfn[i->sub].n > 1 ? sp_use(S, i->b) : 0, c = mathfn[i->sub].n > 2 ? sp_use(S, i->c) : 0, v;
    static const uint8_t gl[M_END] = {[M_SQRT] = GL_SQRT, [M_FABS] = GL_FABS, [M_FLOOR] = GL_FLOOR, [M_CEIL] = GL_CEIL, [M_TRUNC] = GL_TRUNC, [M_RINT] = GL_ROUNDEVEN, [M_FMIN] = GL_NMIN, [M_FMAX] = GL_NMAX,
        [M_NSIN] = GL_SIN, [M_NCOS] = GL_COS, [M_NEXP2] = GL_EXP2, [M_NLOG2] = GL_LOG2, [M_NRSQRT] = GL_INVERSESQRT};
    switch (i->sub) {
    case M_FMA:
        if (S->t->fma) { v = sp_v(S, Sp_FmaKHR, t, 3, a, b, c); S->fma = 1; } else v = sp_gl(S, GL_FMA, t, 3, a, b, c);
        break;
    case M_FMIN: case M_FMAX:
        if (i->ty == F64) { /* NVIDIA's driver 620.73 gets NMin with a constant wrong if the numbers are close */
            v = sp_v(S, i->sub == M_FMIN ? Sp_FOrdLessThan : Sp_FOrdGreaterThan, sp_bool(S), 2, b, a, 0);
            v = sp_v(S, Sp_LogicalOr, sp_bool(S), 2, v, sp_v(S, Sp_FUnordNotEqual, sp_bool(S), 2, a, a, 0), 0);
            v = sp_v(S, Sp_Select, t, 3, v, b, a);
        } else v = sp_gl(S, gl[i->sub], t, 2, a, b, 0);
        break;
    case M_NRECIP: v = sp_v(S, Sp_FDiv, t, 2, sp_flo(S, i->ty, 1), a, 0); break;
    case M_NDIV: v = sp_v(S, Sp_FDiv, t, 2, a, b, 0); break;
    case M_COPYSIGN: {
        int w = i->ty == F64;
        uint32_t it = sp_int(S, w ? 8 : 4), sign = w ? sp_u64(S, (uint64_t)1 << 63) : sp_u32(S, 0x80000000u), rest = w ? sp_u64(S, ~((uint64_t)1 << 63)) : sp_u32(S, 0x7fffffffu);
        a = sp_v(S, Sp_BitwiseAnd, it, 2, sp_v(S, Sp_Bitcast, it, 1, a, 0, 0), rest, 0);
        b = sp_v(S, Sp_BitwiseAnd, it, 2, sp_v(S, Sp_Bitcast, it, 1, b, 0, 0), sign, 0);
        v = sp_v(S, Sp_Bitcast, t, 1, sp_v(S, Sp_BitwiseOr, it, 2, a, b, 0), 0, 0);
        break;
    }
    default: v = sp_gl(S, gl[i->sub], t, mathfn[i->sub].n, a, b, c);
    }
    sp_set(S, i->d, v);
}

/* I_F2H, I_H2F. Not PackHalf2x16: Vulkan leaves the rounding open, and Radeons round to zero; and
   NVIDIA (driver 620.73) takes a value packed and unpacked for the value itself. */
static uint32_t sp_i2(Spv *S, int op, uint32_t a, uint32_t k) { return sp_v(S, op, U32T, 2, a, sp_u32(S, k), 0); }
static void sp_half(Spv *S, Ins *i) {
    uint32_t F = sp_type(S, F32), a = sp_use(S, i->a), s, m, n, small;
    if (i->op == I_F2H) {
        a = sp_v(S, Sp_Bitcast, U32T, 1, a, 0, 0);
        s = sp_i2(S, Sp_BitwiseAnd, sp_i2(S, Sp_ShiftRightLogical, a, 16), 0x8000);
        a = sp_i2(S, Sp_BitwiseAnd, a, 0x7fffffff);
        m = sp_gl(S, GL_UMIN, U32T, 2, a, sp_u32(S, 0x477ff000), 0); /* 65520 and more: infinity */
        n = sp_i2(S, Sp_IAdd, m, 0xfffu - 0x38000000u);
        n = sp_i2(S, Sp_ShiftRightLogical, sp_v(S, Sp_IAdd, U32T, 2, n, sp_i2(S, Sp_BitwiseAnd, sp_i2(S, Sp_ShiftRightLogical, m, 13), 1), 0), 13);
        small = sp_i2(S, Sp_ISub, sp_v(S, Sp_Bitcast, U32T, 1, sp_fop(S, Sp_FAdd, F, sp_v(S, Sp_Bitcast, F, 1, a, 0, 0), sp_flo(S, F32, 0.5)), 0, 0), 0x3f000000); /* its last bit is worth 2^-24 */
        n = sp_v(S, Sp_Select, U32T, 3, sp_v(S, Sp_ULessThan, sp_bool(S), 2, a, sp_u32(S, 0x38800000), 0), small, n);
        n = sp_v(S, Sp_Select, U32T, 3, sp_v(S, Sp_UGreaterThan, sp_bool(S), 2, a, sp_u32(S, 0x7f800000), 0), sp_u32(S, 0x7e00), n);
        sp_set(S, i->d, sp_v(S, Sp_BitwiseOr, U32T, 2, s, n, 0));
        return;
    }
    s = sp_i2(S, Sp_ShiftLeftLogical, sp_i2(S, Sp_BitwiseAnd, a, 0x8000), 16);
    m = sp_i2(S, Sp_ShiftLeftLogical, sp_i2(S, Sp_BitwiseAnd, a, 0x7fff), 13);
    n = sp_i2(S, Sp_IAdd, m, 0x38000000);
    n = sp_v(S, Sp_Select, U32T, 3, sp_v(S, Sp_UGreaterThanEqual, sp_bool(S), 2, m, sp_u32(S, 0xf800000), 0), sp_i2(S, Sp_BitwiseOr, m, 0x7f800000), n);
    small = sp_v(S, Sp_Bitcast, U32T, 1, sp_fop(S, Sp_FSub, F, sp_v(S, Sp_Bitcast, F, 1, sp_i2(S, Sp_IAdd, m, 0x38800000), 0, 0), sp_flo(S, F32, 0x1p-14)), 0, 0);
    n = sp_v(S, Sp_Select, U32T, 3, sp_v(S, Sp_ULessThan, sp_bool(S), 2, m, sp_u32(S, 0x800000), 0), small, n);
    sp_set(S, i->d, sp_v(S, Sp_Bitcast, F, 1, sp_v(S, Sp_BitwiseOr, U32T, 2, s, n, 0), 0, 0));
}

static uint32_t sp_count(Spv *S, Ins *i) { /* clz and popcount, for words */
    uint32_t a = sp_use(S, i->a), hi, lo;
    int wide = i->mt == U64, clz = i->op == I_CLZ;
    if (!wide) return clz ? sp_v(S, Sp_ISub, U32T, 2, sp_u32(S, 31), sp_gl(S, GL_FINDUMSB, U32T, 1, a, 0, 0), 0) : sp_v(S, Sp_BitCount, U32T, 1, a, 0, 0); /* of 0, the highest bit is -1 */
    hi = sp_high(S, a);
    lo = sp_low(S, a);
    if (!clz) return sp_v(S, Sp_IAdd, U32T, 2, sp_v(S, Sp_BitCount, U32T, 1, hi, 0, 0), sp_v(S, Sp_BitCount, U32T, 1, lo, 0, 0), 0);
    a = sp_v(S, Sp_INotEqual, sp_bool(S), 2, hi, sp_u32(S, 0), 0);
    hi = sp_v(S, Sp_ISub, U32T, 2, sp_u32(S, 31), sp_gl(S, GL_FINDUMSB, U32T, 1, hi, 0, 0), 0);
    lo = sp_v(S, Sp_ISub, U32T, 2, sp_u32(S, 63), sp_gl(S, GL_FINDUMSB, U32T, 1, lo, 0, 0), 0);
    return sp_v(S, Sp_Select, U32T, 3, a, hi, lo);
}

static uint32_t sp_cvt(Spv *S, int to, int from, uint32_t a) {
    uint32_t t = sp_type(S, to);
    if (from >= F32) {
        if (to >= F32) return to == from ? a : sp_v(S, Sp_FConvert, t, 1, a, 0, 0);
        return sp_v(S, isneg(to) ? Sp_ConvertFToS : Sp_ConvertFToU, t, 1, a, 0, 0);
    }
    if (to >= F32) return sp_v(S, isneg(from) ? Sp_ConvertSToF : Sp_ConvertUToF, t, 1, a, 0, 0);
    if (ir_class(to) == ir_class(from)) return a;
    /* not OpSConvert: NVIDIA (driver 620.73) then calculates wrong addresses from (int)get_global_id(0) */
    if (isneg(from) && ir_class(to) == I64) return sp_pair(S, a, sp_v(S, Sp_ShiftRightArithmetic, U32T, 2, a, sp_u32(S, 31), 0));
    return sp_v(S, Sp_UConvert, t, 1, a, 0, 0);
}

static void sp_ins(Spv *S, Ins *i) {
    int t = i->op <= O_NOT ? i->mt : i->ty, flt = t >= F32, sg = isneg(t);
    uint32_t a, b, T;
    if (i->op <= O_NOT) {
        static const uint8_t iop[] = {Sp_IAdd, Sp_ISub, Sp_IMul, 0, 0, Sp_BitwiseAnd, Sp_BitwiseOr, Sp_BitwiseXor, Sp_ShiftLeftLogical}, fop[] = {Sp_FAdd, Sp_FSub, Sp_FMul, Sp_FDiv};
        static const uint8_t cmp[3][6] = {
            {Sp_IEqual, Sp_INotEqual, Sp_ULessThan, Sp_ULessThanEqual, Sp_UGreaterThan, Sp_UGreaterThanEqual},
            {Sp_IEqual, Sp_INotEqual, Sp_SLessThan, Sp_SLessThanEqual, Sp_SGreaterThan, Sp_SGreaterThanEqual},
            {Sp_FOrdEqual, Sp_FUnordNotEqual, Sp_FOrdLessThan, Sp_FOrdLessThanEqual, Sp_FOrdGreaterThan, Sp_FOrdGreaterThanEqual}};
        if (S->konst[i->d]) return;
        T = sp_type(S, t);
        a = sp_use(S, i->a);
        if (i->op == O_NEG) { sp_set(S, i->d, sp_v(S, flt ? Sp_FNegate : Sp_SNegate, T, 1, a, 0, 0)); return; }
        if (i->op == O_NOT) { sp_set(S, i->d, sp_v(S, Sp_Not, T, 1, a, 0, 0)); return; }
        b = sp_use(S, i->b);
        if ((i->op == O_AND || i->op == O_OR) && sp_known(S, i->a) && sp_known(S, i->b)) { /* of truth values */
            sp_setbool(S, i->d, sp_v(S, i->op == O_AND ? Sp_LogicalAnd : Sp_LogicalOr, sp_bool(S), 2, S->bval[i->a], S->bval[i->b], 0));
            return;
        }
        if (ISCMP(i->op)) { sp_setbool(S, i->d, sp_v(S, cmp[flt ? 2 : sg][i->op - O_EQ], sp_bool(S), 2, a, b, 0)); return; }
        if (flt) { sp_set(S, i->d, sp_fop(S, fop[i->op], T, a, b)); return; }
        if (i->op == O_SHR && sg && t == I64 && S->konst[i->b] && S->kval[i->b] > 0 && S->kval[i->b] <= 32) { /* in halves: NVIDIA's compiler gets addresses wrong that contain (long)(x << 32) >> 32, or >> 30 */
            uint32_t n = (uint32_t)S->kval[i->b], h = sp_high(S, a), l = h;
            if (n < 32) l = sp_v(S, Sp_BitwiseOr, U32T, 2, sp_v(S, Sp_ShiftRightLogical, U32T, 2, sp_low(S, a), sp_u32(S, n), 0), sp_v(S, Sp_ShiftLeftLogical, U32T, 2, h, sp_u32(S, 32 - n), 0), 0);
            sp_set(S, i->d, sp_pair(S, l, sp_v(S, Sp_ShiftRightArithmetic, U32T, 2, h, sp_u32(S, n < 32 ? n : 31), 0)));
            return;
        }
        if (t >= I64 && (i->op == O_ADD || i->op == O_SUB)) {
            int sub = i->op == O_SUB;
            if (S->konst[i->b] && sp_hides(S, sub ? (int64_t)(0 - (uint64_t)S->kval[i->b]) : S->kval[i->b])) { sp_set(S, i->d, sp_v(S, Sp_IAdd, T, 2, a, sp_hidden(S, sub ? (int64_t)(0 - (uint64_t)S->kval[i->b]) : S->kval[i->b]), 0)); return; }
            if (S->konst[i->a] && sp_hides(S, S->kval[i->a])) a = sp_hidden(S, S->kval[i->a]);
        }
        if (i->op == O_DIV) b = sp_v(S, sg ? Sp_SDiv : Sp_UDiv, T, 2, a, b, 0);
        else if (i->op == O_REM && sg) b = sp_v(S, Sp_ISub, T, 2, a, sp_v(S, Sp_IMul, T, 2, sp_v(S, Sp_SDiv, T, 2, a, b, 0), b, 0), 0); /* Vulkan does not define SRem for negative numbers */
        else b = sp_v(S, i->op == O_REM ? Sp_UMod : i->op == O_SHR ? (sg ? Sp_ShiftRightArithmetic : Sp_ShiftRightLogical) : iop[i->op], T, 2, a, b, 0);
        sp_set(S, i->d, b);
        return;
    }
    switch (i->op) {
    case I_MOV: a = sp_use(S, i->a); b = S->konst[i->a] ? 0 : S->bval[i->a]; sp_set(S, i->d, a); if (!S->konst[i->d]) S->bval[i->d] = b; break;
    case I_ICONST: sp_set(S, i->d, ir_class(i->ty) == I64 ? sp_u64(S, (uint64_t)i->u.i) : sp_u32(S, (uint32_t)i->u.i)); break;
    case I_FCONST: sp_set(S, i->d, sp_flo(S, i->ty, i->u.f)); break;
    case I_SLOT: case I_LOCAL: break; /* constants */
    case I_GLOBAL: sp_set(S, i->d, sp_v(S, Sp_IAdd, U64T, 2, sp_member8(S, (int)offsetof(rh_Push, globals)), sp_u64(S, (uint64_t)S->C->glob[i->u.i].at), 0)); break;
    case I_ARG: sp_set(S, i->d, sp_arg(S, i->mt, (int)i->u.i)); break;
    case I_CTX: sp_set(S, i->d, sp_ctx(S, (int)i->u.i)); break;
    case I_SEL: a = sp_test(S, i->a); b = sp_use(S, i->b); sp_set(S, i->d, sp_v(S, Sp_Select, sp_type(S, i->ty), 3, a, b, sp_use(S, i->c))); break;
    case I_EXT: a = sp_use(S, i->a); sp_set(S, i->d, ir_size(i->mt) < 4 ? sp_small(S, i->mt, a, 0) : a); break;
    case I_CVT: sp_set(S, i->d, sp_cvt(S, i->ty, i->mt, sp_use(S, i->a))); break;
    case I_BITS: a = sp_use(S, i->a); sp_set(S, i->d, S->f->reg[i->a] == ir_class(i->ty) ? a : sp_v(S, Sp_Bitcast, sp_type(S, i->ty), 1, a, 0, 0)); break;
    case I_LOAD: sp_load(S, i); break;
    case I_STORE: sp_store(S, i); break;
    case I_ATOM: sp_atomic(S, i); break;
    case I_BARRIER: sw_op(&S->body, Sp_ControlBarrier, 3, sp_u32(S, 2), sp_u32(S, 2), sp_u32(S, SEM_BOTH)); break;
    case I_WAVE: sp_together(S, i); break;
    case I_FENCE: sw_op(&S->body, Sp_MemoryBarrier, 2, sp_u32(S, i->u.i & 2 ? 5 : 2), sp_u32(S, SEM_BOTH)); break;
    case I_MULHI:
        a = sp_use(S, i->a); b = sp_use(S, i->b);
        if (ir_size(i->mt) == 8) a = sp_mulhi64(S, a, b, isneg(i->mt));
        else a = sp_v(S, Sp_CompositeExtract, U32T, 2, sp_v(S, isneg(i->mt) ? Sp_SMulExtended : Sp_UMulExtended, sp_def(S, Sp_TypeStruct, 0, 2, U32T, U32T, 0), 2, a, b, 0), 1, 0);
        sp_set(S, i->d, a);
        break;
    case I_CLZ: case I_POPC: a = sp_count(S, i); sp_set(S, i->d, S->f->reg[i->d] == I64 ? sp_wide(S, a) : a); break;
    case I_F2H: case I_H2F: sp_half(S, i); break;
    case I_MATH: sp_math(S, i); break;
    }
}

/* ---- control flow ---- */

/* Vulkan wants structured control flow: every branch belongs to an "if" or a
   loop with a known place where its ways meet again, and one can only leave the
   innermost loop. Our jumps are free. So the blocks are put into a tree: a block
   that several jumps lead to comes right after the "if" of the block that
   dominates it, and what is only reached from a loop comes after the loop.
   Where more than one block can be next, the variable esc says which it is.
   This also makes work-items meet again as early as possible. */

static int bb_in(Spv *S, int loop, int b) { int l; for (l = S->b[b].loop; l >= 0; l = S->b[l].up) if (l == loop) return 1; return 0; }
static void set_add(Spv *S, Set *s, int x) {
    int i, *v;
    for (i = 0; i < s->n; i++) if (s->v[i] == x) return;
    v = cc_alloc(S->C, (size_t)(s->n + 1) * sizeof *v);
    if (s->n) memcpy(v, s->v, (size_t)s->n * sizeof *v);
    v[s->n++] = x;
    s->v = v;
}

static void sp_blocks(Spv *S) { /* nreach is negative if there is a loop that sp_oneway has to change first */
    CC *C = S->C;
    Func *f = S->f;
    int *lab = cc_alloc(C, (size_t)(f->nlabel + 1) * sizeof *lab), i, j, n = 0, open = 0, *stack, *it, sp = 0;
    int *work;
    S->b = cc_alloc(C, (size_t)(f->nins + 1) * sizeof *S->b);
    for (i = 0; i < f->nins; i++) { /* labels are resolved below */
        Ins *p = &f->ins[i];
        if (p->op == I_LABEL) {
            if (open && S->b[n - 1].from == i) S->b[n - 1].from = i + 1; /* another label of the same block */
            else { if (open) S->b[n - 1].to = i; open = 1; S->b[n].from = i + 1; n++; }
            lab[p->u.i] = n - 1;
            continue;
        }
        if (!open) { S->b[n++].from = i; open = 1; }
        if (p->op >= I_JMP && p->op <= I_RET) { S->b[n - 1].to = i; open = 0; }
    }
    if (open) S->b[n - 1].to = f->nins;
    S->nb = n;
    for (i = 0; i < n; i++) {
        BB *b = &S->b[i];
        Ins *p = b->to < f->nins ? &f->ins[b->to] : NULL;
        int op = p ? p->op : I_RET, l = op >= I_JMP && op < I_RET ? lab[p->u.i] : -1;
        b->s[0] = op == I_RET ? -1 : op == I_JMP || op == I_BR ? l : i + 1;
        b->s[1] = op == I_BR ? i + 1 : op == I_BRZ ? l : -1;
        b->cond = op == I_BR || op == I_BRZ ? p->a : 0;
        if (b->cond && b->s[0] == b->s[1]) { b->cond = 0; b->s[1] = -1; }
        b->rpo = b->loop = b->up = b->in = b->out = b->next = b->idom = -1;
    }
    /* reverse postorder */
    S->order = cc_alloc(C, (size_t)(n + 1) * sizeof *S->order);
    stack = cc_alloc(C, (size_t)(n + 1) * sizeof *stack);
    it = cc_alloc(C, (size_t)(n + 1) * sizeof *it);
    j = n;
    stack[sp++] = 0;
    S->b[0].rpo = 0;
    while (sp) {
        int x = stack[sp - 1];
        if (it[x] < 2) { int y = S->b[x].s[1 - it[x]++]; if (y >= 0 && S->b[y].rpo < 0) { S->b[y].rpo = 0; stack[sp++] = y; } }
        else { S->order[--j] = x; sp--; }
    }
    S->nreach = n - j;
    memmove(S->order, S->order + j, (size_t)S->nreach * sizeof *S->order);
    for (i = 0; i < S->nreach; i++) S->b[S->order[i]].rpo = i;
    /* dominators: jumps back make no difference, except where the check below fails */
    S->b[0].idom = 0;
    for (i = 0; i < S->nreach; i++) for (j = 0; j < 2; j++) {
        int a = S->order[i], y = S->b[a].s[j], c;
        if (y < 0 || S->b[y].rpo <= i) continue;
        for (c = S->b[y].idom; c >= 0 && a != c; ) if (S->b[a].rpo > S->b[c].rpo) a = S->b[a].idom; else c = S->b[c].idom;
        S->b[y].idom = a;
    }
    /* loops, the inner ones first */
    work = cc_alloc(C, (size_t)(n * 2 + 2) * sizeof *work);
    {
        int (*pred)[2] = cc_alloc(C, (size_t)(n * 2 + 1) * sizeof *pred), *head = cc_alloc(C, (size_t)(n + 1) * sizeof *head), np = 0;
        for (i = 0; i < n; i++) head[i] = -1;
        for (i = 0; i < S->nreach; i++) for (j = 0; j < 2; j++) { int x = S->order[i], y = S->b[x].s[j]; if (y >= 0) { pred[np][0] = x; pred[np][1] = head[y]; head[y] = np++; } }
        for (i = S->nreach; i-- > 0; ) {
            int h = S->order[i], w = 0, e, x;
            for (e = head[h]; e >= 0; e = pred[e][1]) {
                x = pred[e][0];
                if (S->b[x].rpo < i) { S->b[h].npred++; continue; }
                for (j = x; j != h && S->b[j].rpo > i; j = S->b[j].idom) {}
                if (j != h) { S->nreach = -S->nreach; S->bad = h; return; } /* a loop that can be entered in two places */
                S->b[h].loop = h;
                work[w++] = x;
            }
            while (w) {
                x = work[--w];
                if (S->b[x].loop >= 0) { /* take the whole loop around it */
                    for (x = S->b[x].loop; x != h && S->b[x].up >= 0; x = S->b[x].up) {}
                    if (x == h) continue;
                    S->b[x].up = h;
                } else S->b[x].loop = h;
                for (e = head[x]; e >= 0; e = pred[e][1]) if (S->b[pred[e][0]].rpo < S->b[x].rpo) work[w++] = pred[e][0];
            }
        }
    }
    /* where each block goes */
    for (i = S->nreach - 1; i > 0; i--) {
        int y = S->order[i], l, last = -1, *list;
        BB *b = &S->b[y];
        for (l = S->b[b->idom].loop; l >= 0 && !bb_in(S, l, y); l = S->b[l].up) last = l;
        if (last < 0 && b->npred == 1) { b->inl = 1; continue; }
        list = last >= 0 ? &S->b[last].out : &S->b[b->idom].in;
        b->next = *list; /* so they end up in reverse postorder */
        *list = y;
    }
}

static void sp_label(Spv *S, uint32_t id) { sw_op(&S->body, Sp_Label, 1, id); S->now++; S->dead = 0; }
static void sp_branch(Spv *S, uint32_t id) { sw_op(&S->body, Sp_Branch, 1, id); S->dead = 1; }
static uint32_t sp_isnext(Spv *S, int b) { return sp_v(S, Sp_IEqual, sp_bool(S), 2, sp_v(S, Sp_Load, U32T, 1, S->esc, 0, 0), sp_u32(S, (uint32_t)b), 0); }

static Set sp_tree(Spv *S, int x);

static Set sp_goto(Spv *S, int t) { /* gives the blocks that come next, after the "if" around this place; none if it was left */
    Set s = {0};
    Loop *l = S->loop;
    if (l && t == l->hdr) { sp_branch(S, l->cont); return s; }
    if (S->b[t].inl) { /* unless this is a jump back to a loop further out */
        for (l = S->loop; l && l->hdr != t; l = l->up) {}
        if (!l) return sp_tree(S, t);
        l = S->loop;
    }
    sw_op(&S->body, Sp_Store, 2, S->esc, sp_u32(S, (uint32_t)t));
    if (l && !bb_in(S, l->hdr, t)) { set_add(S, &l->breaks, t); sp_branch(S, l->merge); return s; }
    set_add(S, &s, t);
    return s;
}

static Set sp_if(Spv *S, uint32_t cond, int yes, int no) {
    uint32_t m = S->next++, a = S->next++, e;
    Loop *l = S->loop;
    int first = yes, second = no, at, i;
    Set s, r;
    if (!S->b[no].inl && l && !bb_in(S, l->hdr, no)) { first = no; second = yes; } /* a way out: so the rest is not inside of the "if" */
    sw_op(&S->body, Sp_SelectionMerge, 2, m, 0);
    sw_op(&S->body, Sp_BranchConditional, 3, cond, a, a);
    at = S->body.n - (first == yes ? 1 : 2);
    sp_label(S, a);
    s = sp_goto(S, first);
    if (S->dead) { S->body.p[at] = m; sp_label(S, m); return sp_goto(S, second); }
    sp_branch(S, m);
    S->body.p[at] = e = S->next++;
    sp_label(S, e);
    r = sp_goto(S, second);
    if (!S->dead) sp_branch(S, m);
    sp_label(S, m);
    for (i = 0; i < r.n; i++) set_add(S, &s, r.v[i]);
    return s;
}

static Set sp_follow(Spv *S, Set s, int y) { /* block y, if it can be next */
    Set r = {0}, u;
    uint32_t c, m, a;
    int i;
    for (i = 0; i < s.n && s.v[i] != y; i++) {}
    if (i == s.n) return s;
    if (s.n == 1) return sp_tree(S, y);
    for (i = 0; i < s.n; i++) if (s.v[i] != y) set_add(S, &r, s.v[i]);
    c = sp_isnext(S, y);
    m = S->next++; a = S->next++;
    sw_op(&S->body, Sp_SelectionMerge, 2, m, 0);
    sw_op(&S->body, Sp_BranchConditional, 3, c, a, m);
    sp_label(S, a);
    u = sp_tree(S, y);
    if (!S->dead) sp_branch(S, m);
    sp_label(S, m);
    for (i = 0; i < u.n; i++) set_add(S, &r, u.v[i]);
    return r;
}

static Set sp_settle(Spv *S, Set s) { /* after a loop: some ways out of it also leave the loop around it, or go on with that */
    Loop *l = S->loop;
    int pass, i;
    if (!l) return s;
    for (pass = 0; pass < 2; pass++) {
        Set rest = {0};
        uint32_t c = 0, m, a, to = pass ? l->merge : l->cont;
        int some = 0;
        for (i = 0; i < s.n; i++) if (pass ? bb_in(S, l->hdr, s.v[i]) : s.v[i] != l->hdr) set_add(S, &rest, s.v[i]); else { some = 1; if (pass) set_add(S, &l->breaks, s.v[i]); }
        if (!some) continue;
        if (!rest.n) { sp_branch(S, to); return rest; }
        for (i = 0; i < s.n; i++) if (pass ? !bb_in(S, l->hdr, s.v[i]) : s.v[i] == l->hdr) { uint32_t x = sp_isnext(S, s.v[i]); c = c ? sp_v(S, Sp_LogicalOr, sp_bool(S), 2, c, x, 0) : x; }
        m = S->next++; a = S->next++;
        sw_op(&S->body, Sp_SelectionMerge, 2, m, 0);
        sw_op(&S->body, Sp_BranchConditional, 3, c, a, m);
        sp_label(S, a);
        sp_branch(S, to);
        sp_label(S, m);
        s = rest;
    }
    return s;
}

static Set sp_body(Spv *S, int x) { /* its instructions, its jump, and what follows in the same loop */
    BB *b = &S->b[x];
    Set s = {0};
    int i, y;
    for (i = b->from; i < b->to; i++) sp_ins(S, &S->f->ins[i]);
    if (b->s[0] < 0) { sw_op(&S->body, Sp_Return, 0); S->dead = 1; }
    else s = b->cond ? sp_if(S, sp_test(S, b->cond), b->s[0], b->s[1]) : sp_goto(S, b->s[0]);
    for (y = b->in; y >= 0; y = S->b[y].next) s = sp_follow(S, s, y);
    return s;
}

static Set sp_tree(Spv *S, int x) { /* block x and all that is placed under it; gives what can be next */
    uint32_t top = S->next, first = top + 1;
    Set s;
    Loop l;
    int y;
    if (S->b[x].loop != x) return sp_body(S, x);
    memset(&l, 0, sizeof l);
    l.up = S->loop; l.hdr = x; l.merge = top + 2; l.cont = top + 3;
    S->next += 4;
    S->loop = &l;
    sp_branch(S, top);
    sp_label(S, top);
    sw_op(&S->body, Sp_LoopMerge, 3, l.merge, l.cont, 0);
    sp_branch(S, first);
    sp_label(S, first);
    sp_body(S, x);
    if (!S->dead) sw_op(&S->body, Sp_Unreachable, 0);
    sp_label(S, l.cont);
    sp_branch(S, top);
    sp_label(S, l.merge);
    S->loop = l.up;
    s = l.breaks;
    if (!s.n) { sw_op(&S->body, Sp_Unreachable, 0); S->dead = 1; return s; }
    s = sp_settle(S, s);
    for (y = S->b[x].out; y >= 0; y = S->b[y].next) s = sp_follow(S, s, y);
    return s;
}

/* A goto can enter a loop in more than one place (S->bad is a block where that shows). Gives such a loop one entrance: a
   new block that all jumps to the old ones go to, with the number of the place in a register. Only this loop changes, so
   the work-items still meet again after it, which a barrier needs. */
static void sp_oneway(Spv *S) {
    CC *C = S->C;
    Func *f = S->f, *g = cc_alloc(C, sizeof *g);
    int n = -S->nreach, i, j, k, x, y, again, ne = 0, sel, hub, ntramp = 0;
    uint8_t *in = cc_alloc(C, (size_t)S->nb + 1); /* 1: reached from the bad block, 2: leads to it, both: in the loop; 4: a loop around it begins here */
    int *to = cc_alloc(C, (size_t)(f->nlabel + 1) * sizeof *to), *ent = cc_alloc(C, (size_t)(S->nb + 1) * sizeof *ent), (*tramp)[2] = cc_alloc(C, (size_t)(f->nins + 1) * sizeof *tramp);
    Ins z;
    for (x = S->bad; x != S->order[0]; ) { x = S->b[x].idom; in[x] = 4; }
    in[S->bad] = 3;
    do {
        again = 0;
        for (i = 0; i < n; i++) if (in[x = S->order[i]] & 1) for (j = 0; j < 2; j++) if ((y = S->b[x].s[j]) >= 0 && !(in[y] & 5)) { in[y] |= 1; again = 1; }
        for (i = n; i-- > 0; ) if (!(in[x = S->order[i]] & 6)) for (j = 0; j < 2; j++) if ((y = S->b[x].s[j]) >= 0 && in[y] & 2 && !(in[x] & 2)) { in[x] |= 2; again = 1; }
    } while (again);
    for (i = 0; i < n; i++) if (in[x = S->order[i]] != 3) for (j = 0; j < 2; j++) if ((y = S->b[x].s[j]) >= 0 && in[y] == 3 && !ent[y]) ent[y] = ++ne;
    for (x = 0; x < S->nb; x++) if (ent[x]) for (i = S->b[x].from; i-- > 0 && f->ins[i].op == I_LABEL; ) to[f->ins[i].u.i] = ent[x];
    *g = *f;
    g->ins = cc_alloc(C, (size_t)(4 * f->nins + 3 * ne + 8) * sizeof *g->ins); /* enough: see below */
    g->nins = 0;
    g->reg = cc_alloc(C, (size_t)(f->nreg + 2 * ne + 1));
    memcpy(g->reg, f->reg, (size_t)f->nreg);
    g->creg = f->nreg + 2 * ne + 1;
    sel = g->nreg; hub = f->nlabel + ne + 1;
    g->nlabel = hub + 1;
    g->reg[g->nreg++] = I32;
#define PUT(o, dd, aa, bb, v) (memset(&z, 0, sizeof z), z.op = (o), z.ty = z.mt = I32, z.d = (dd), z.a = (aa), z.b = (bb), z.u.i = (v), g->ins[g->nins++] = z)
#define ENTER(k) (PUT(I_ICONST, sel, 0, 0, k), PUT(I_JMP, 0, 0, 0, hub))
    for (i = 0; i < f->nins; i++) {
        Ins *p = &f->ins[i];
        k = p->op == I_LABEL || p->op == I_JMP || p->op == I_BR || p->op == I_BRZ ? to[p->u.i] : 0;
        if (k && p->op == I_LABEL) {
            if (!i || p[-1].op != I_LABEL) ENTER(k); /* for the block above */
            g->ins[g->nins++] = *p;
            if (i + 1 == f->nins || p[1].op != I_LABEL) PUT(I_LABEL, 0, 0, 0, f->nlabel + k);
        } else if (k && p->op == I_JMP) ENTER(k);
        else if (k) { z = *p; z.u.i = tramp[ntramp][0] = g->nlabel++; tramp[ntramp++][1] = k; g->ins[g->nins++] = z; }
        else g->ins[g->nins++] = *p;
    }
    PUT(I_RET, 0, 0, 0, 0);
    for (i = 0; i < ntramp; i++) { PUT(I_LABEL, 0, 0, 0, tramp[i][0]); ENTER(tramp[i][1]); }
    PUT(I_LABEL, 0, 0, 0, hub);
    for (k = 1; k < ne; k++) {
        int c = g->nreg++, t = g->nreg++;
        g->reg[c] = g->reg[t] = I32;
        PUT(I_ICONST, c, 0, 0, k);
        PUT(O_EQ, t, sel, c, 0);
        PUT(I_BR, 0, t, 0, f->nlabel + k);
    }
    PUT(I_JMP, 0, 0, 0, f->nlabel + ne);
#undef ENTER
#undef PUT
    S->f = g;
}

/* ---- registers and private memory ---- */

/* A register that is only used in one block needs no variable, and neither
   does one with a constant value. Private memory is divided into variables too,
   as long as nothing but loads and stores uses an address; the rest shares one
   array, the depot. */
static void sp_registers(Spv *S) {
    CC *C = S->C;
    Func *f = S->f;
    int n = f->nreg, i, j, k, *def = cc_alloc(C, (size_t)n * sizeof *def), *home = cc_alloc(C, (size_t)n * sizeof *home);
    uint8_t *need = cc_alloc(C, (size_t)n), *esc = cc_alloc(C, (size_t)f->nslot + 1), *used = cc_alloc(C, (size_t)f->nslot + 1);
#define DERIVED(r) ((r) && S->slotof[r])
    for (i = 0; i < f->nins; i++) if (f->ins[i].d) def[f->ins[i].d]++;
    for (i = 0; i < f->nins; i++) {
        Ins *p = &f->ins[i];
        int s = DERIVED(p->a) ? S->slotof[p->a] : 0, one = p->d && def[p->d] == 1;
        if (p->op == I_SLOT) { S->slotof[p->d] = (int)p->u.i + 1; if (!one) esc[p->u.i] = 1; used[p->u.i] = 1; continue; }
        if (p->op == I_MOV && s && one) { S->slotof[p->d] = s; continue; }
        if (p->op == O_ADD && one && !s != !DERIVED(p->b)) { S->slotof[p->d] = s ? s : S->slotof[p->b]; continue; }
        if (s && !((p->op == I_LOAD || p->op == I_STORE) && p->as == RH_PRIVATE)) esc[s - 1] = 1;
        if (DERIVED(p->b)) esc[S->slotof[p->b] - 1] = 1;
        if (DERIVED(p->c)) esc[S->slotof[p->c] - 1] = 1;
    }
    S->ndepot = 16; /* no address is 0 */
    for (i = 0; i < f->nslot; i++) if (used[i]) {
        Slot *s = &f->slot[i];
        if (!esc[i]) { S->own[i] = 1; S->slotvar[i] = sp_words(S, s->size); continue; }
        S->ndepot = ALIGN(S->ndepot, s->align);
        S->slotat[i] = S->ndepot;
        S->ndepot += ALIGN(s->size, 4);
    }
    if (S->ndepot > 16) S->depot = sp_words(S, S->ndepot);
    for (i = 0; i < f->nins; i++) {
        Ins *p = &f->ins[i];
        int64_t a = S->kval[p->a], b = S->kval[p->b], v;
        if (!p->d || def[p->d] != 1) continue;
        if (p->op == I_FCONST) { S->konst[p->d] = sp_flo(S, p->ty, p->u.f); continue; }
        if (p->op == I_ICONST || p->op == I_LOCAL) v = p->u.i;
        else if (p->op == I_SLOT) v = S->own[p->u.i] ? 0 : S->slotat[p->u.i];
        else if ((p->op == O_ADD || p->op == O_MUL) && p->mt < F32 && S->konst[p->a] && S->konst[p->b]) v = p->op == O_ADD ? (int64_t)((uint64_t)a + (uint64_t)b) : (int64_t)((uint64_t)a * (uint64_t)b);
        else if (p->op == O_AND && S->konst[p->a] && S->konst[p->b]) v = a & b;
        else if (p->op == I_CVT && p->ty < F32 && p->mt < F32 && S->konst[p->a]) v = p->mt == U32 ? (int64_t)(uint32_t)a : a;
        else if (p->op == I_MOV && p->ty < F32 && S->konst[p->a]) v = a;
        else continue;
        if (f->reg[p->d] == I32) v = (int32_t)v;
        S->kval[p->d] = v;
        S->konst[p->d] = f->reg[p->d] == I32 ? sp_u32(S, (uint32_t)v) : sp_u64(S, (uint64_t)v);
    }
    for (i = 0; i < S->nreach; i++) {
        BB *b = &S->b[S->order[i]];
        for (j = b->from; j <= b->to; j++) {
            Ins *p = &f->ins[j];
            int u[4];
            if (j == b->to) { if (!b->cond) break; u[0] = b->cond; u[1] = u[2] = u[3] = 0; }
            else { u[0] = p->a; u[1] = p->b; u[2] = p->c; u[3] = p->d; }
            for (k = 0; k < 4; k++) if (u[k]) {
                if (!home[u[k]]) { home[u[k]] = i + 1; if (k < 3) need[u[k]] = 1; } /* read before it is written: from the last time around */
                else if (home[u[k]] != i + 1) need[u[k]] = 1;
            }
        }
    }
    for (i = 1; i < n; i++) if (need[i] && def[i] && !S->konst[i]) S->reg[i] = sp_variable(S, sp_type(S, f->reg[i]));
#undef DERIVED
}

/* ---- modules ---- */

static int64_t glob_place(CC *C) { /* where the program's constants are in their buffer */
    int64_t at = 0;
    int i;
    glob_closure(C);
    for (i = 0; i < C->nglob; i++) if (C->glob[i].used) { at = ALIGN(at, C->glob[i].align > 16 ? C->glob[i].align : 16); C->glob[i].at = at; at += C->glob[i].size; }
    return at;
}

size_t rh_globals(rh_Module *m, void *out, uint64_t base) {
    CC *C = m->priv;
    int64_t n = glob_place(C);
    int i, j;
    if (out) for (i = 0; i < C->nglob; i++) if (C->glob[i].used) {
        Global *g = &C->glob[i];
        char *p = (char *)out + g->at;
        if (g->size) memcpy(p, g->data, (size_t)g->size);
        for (j = 0; j < g->nrel; j++) { uint64_t v = base + (uint64_t)C->glob[g->rel[j].global].at + (uint64_t)g->rel[j].add; memcpy(p + g->rel[j].off, &v, 8); }
    }
    return (size_t)n;
}
int rh_globals_at(rh_Module *m, size_t *out) {
    CC *C = m->priv;
    int i, j, n = 0;
    glob_place(C);
    for (i = 0; i < C->nglob; i++) if (C->glob[i].used) for (j = 0; j < C->glob[i].nrel; j++, n++) if (out) out[n] = (size_t)(C->glob[i].at + C->glob[i].rel[j].off);
    return n;
}

int rh_emit_spirv(rh_Module *m, int kernel, const rh_SpvTarget *t, rh_Spirv *out) {
    CC *C = m->priv;
    Spv s, *S = &s;
    Words w = {0};
    uint32_t fn, voidt, entry, none;
    size_t n;
    int i;
    memset(S, 0, sizeof *S);
    memset(out, 0, sizeof *out);
    S->C = C; S->t = t; S->k = &m->kernel[kernel]; S->f = C->fnv[S->k->fn];
    glob_place(C);
    for (sp_blocks(S); S->nreach < 0; sp_blocks(S)) sp_oneway(S);
    n = (size_t)S->f->nreg;
#define ARR(p, n) (p) = cc_alloc(C, (size_t)(n) * sizeof *(p))
    ARR(S->konst, n); ARR(S->val, n); ARR(S->bval, n); ARR(S->reg, n); ARR(S->kval, n); ARR(S->stamp, n); ARR(S->slotof, n);
    n = (size_t)S->f->nslot + 1;
    ARR(S->own, n); ARR(S->slotat, n); ARR(S->slotvar, n);
#undef ARR
    S->next = 1;
    S->ext = S->next++;
    sp_int(S, 4);
    S->main = S->next++;
    for (i = 0; i < 3; i++) sp_patched(S, 1, &S->size_at[i]); /* the work-group size: numbers main + 1 to main + 3 */
    i = (int)(sizeof(rh_Push) + (size_t)S->k->argsize + sizeof(rh_Hidden));
    S->argpush = i <= t->maxpush;
    S->push = sp_outer(S, SC_PUSH, sp_block(S, U32T, sp_u32(S, (uint32_t)(S->argpush ? i : (int)sizeof(rh_Push)) / 4), 4));
    S->esc = sp_variable(S, U32T);
    sp_registers(S);
    if (t->radv) for (i = 0; i < S->f->nins; i++) { const Ins *p = &S->f->ins[i]; if ((p->op == I_LOAD || p->op == I_STORE) && p->mt < I32 && p->as != RH_PRIVATE && p->as != RH_LOCAL) S->hide = 1; }
    entry = S->next++;
    S->now = 1;
    sp_tree(S, 0);
    voidt = sp_def(S, Sp_TypeVoid, 0, 0, 0, 0, 0);
    none = sp_u32(S, 0);
    fn = sp_def(S, Sp_TypeFunction, 0, 1, voidt, 0, 0);

    sw(&w, 0x07230203); sw(&w, 0x00010600); sw(&w, 0); sw(&w, 0); sw(&w, 0);
#define CAP(on, c) if (on) sw_op(&w, Sp_Capability, 1, c)
    CAP(1, 1); CAP(1, 11); CAP(1, 5345); CAP(1, 5347);            /* shader, 64 bit integers, Vulkan memory model, physical addresses */
    CAP(S->f64, 10); CAP(S->atomic64, 12);
    CAP(S->flatom & RH_FA_ADD32, 6033); CAP(S->flatom & RH_FA_ADD64, 6034); CAP(S->flatom & RH_FA_MINMAX32, 5612); CAP(S->flatom & RH_FA_MINMAX64, 5613);
    CAP(S->small, 22); CAP(S->small, 39); CAP(S->small, 4433); CAP(S->small, 4448); /* integers of 16 and 8 bits, also in buffers */
    i = S->local[0] || S->local[1] || S->local[2] || S->local[3];
    CAP(i, 4428); CAP(S->local[0], 4429); CAP(S->local[1], 4430); /* __local memory seen as different types */
    CAP(S->fma, 6030); CAP(S->waves, 61); CAP(S->waves, 63); CAP(S->shuffles, 65);
    CAP((t->denorm32 && S->f32) || (t->denorm64 && S->f64), 4464); CAP(t->strict && (S->f32 || S->f64), 6029); CAP(t->nan && !t->strict && (S->f32 || S->f64), 4466); CAP(t->rte && (S->f32 || S->f64), 4467);
#undef CAP
    if (i) sw_str(&w, Sp_Extension, 0, "SPV_KHR_workgroup_memory_explicit_layout");
    if (t->strict && (S->f32 || S->f64)) sw_str(&w, Sp_Extension, 0, "SPV_KHR_float_controls2");
    if (S->fma) sw_str(&w, Sp_Extension, 0, "SPV_KHR_fma");
    if (S->flatom & (RH_FA_ADD32 | RH_FA_ADD64)) sw_str(&w, Sp_Extension, 0, "SPV_EXT_shader_atomic_float_add");
    if (S->flatom & (RH_FA_MINMAX32 | RH_FA_MINMAX64)) sw_str(&w, Sp_Extension, 0, "SPV_EXT_shader_atomic_float_min_max");
    sw_str(&w, Sp_ExtInstImport, S->ext, "GLSL.std.450");
    sw_op(&w, Sp_MemoryModel, 2, 5348, 3);
    sw(&w, (uint32_t)(5 + S->nface) << 16 | Sp_EntryPoint);
    sw(&w, 5); sw(&w, S->main); sw(&w, 0x6e69616d); sw(&w, 0); /* "main" */
    for (i = 0; i < S->nface; i++) sw(&w, S->face[i]);
    sw_op(&w, Sp_ExecutionModeId, 5, S->main, 38, S->main + 1, S->main + 2, S->main + 3);
    for (i = 0; i < 2; i++) if (i ? S->f64 : S->f32) {
        if ((i ? S->f64 : S->f32) && (i ? t->denorm64 : t->denorm32)) sw_op(&w, Sp_ExecutionMode, 3, S->main, 4459, 32 << i);
        if (t->strict) sw_op(&w, Sp_ExecutionModeId, 4, S->main, 6028, i ? S->f64 : S->f32, none); /* no liberties */
        else if (t->nan) sw_op(&w, Sp_ExecutionMode, 3, S->main, 4461, 32 << i);
        if (t->rte) sw_op(&w, Sp_ExecutionMode, 3, S->main, 4462, 32 << i);
    }
#define ADD(x) for (i = 0; i < (x).n; i++) sw(&w, (x).p[i])
    ADD(S->deco);
    for (i = 0; i < 3; i++) out->at_size[i] = w.n + S->size_at[i];
    for (i = 0; i < 4; i++) out->at_local[i] = S->local[i] ? w.n + S->local_at[i] : 0;
    ADD(S->glob);
    sw_op(&w, Sp_Function, 4, voidt, S->main, 0, fn);
    sw_op(&w, Sp_Label, 1, entry);
    ADD(S->var);
    ADD(S->body);
#undef ADD
    sw_op(&w, Sp_FunctionEnd, 0);
    w.p[3] = S->next;
    free(S->deco.p); free(S->glob.p); free(S->var.p); free(S->body.p); free(S->tab);
    out->code = w.p;
    out->n = (size_t)w.n;
    out->push = S->argpush;
    return 0;
}
#undef U32T
#undef U64T
