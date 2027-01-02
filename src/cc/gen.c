/* From syntax trees to IR. Every kernel becomes one function: the functions it
   calls are generated in place. A vector is a row of registers, one per lane. */

typedef struct { /* where a value is kept */
    int isreg, r;      /* the first register, or the register with the address */
    int64_t off;
    int as, vol;
    int un;            /* perhaps not aligned: in a packed structure */
    int swz, nswz;     /* a selection of lanes */
    int bits, pos, split; /* a bit-field; split: byte by byte */
    uint8_t s[16];
} LV;

static void dw_at(CC *C, const Tok *t);
static void dw_variable(CC *C, Sym *s);
static int dw_open(CC *C);
static void dw_close(CC *C, int up);
static void dw_line(CC *C, int64_t at, uint32_t loc, int force);
static void dw_function(CC *C, Func *f, int64_t start, int64_t size, const int64_t *slot, const int64_t *at);
static int gx(CC *C, Node *n);
static LV g_lval(CC *C, Node *n);
static LV g_struct(CC *C, Node *n);
static void g_stmt(CC *C, Node *n);
static int g_call(CC *C, Node *n);
static int g_hostcall(CC *C, Node *n);
static int g_funcaddr(CC *C, Sym *s);
static LV gc_obj(CC *C, Node *n);
static int gc_clean(CC *C, Node *n, LV *at);
static void gc_decl(CC *C, Node *n);
static void gc_goto(CC *C, Node *n);
static void gc_guard(CC *C, Node *n);
static void gc_try(CC *C, Node *n);
static void gc_leave(CC *C, struct Eh *to);
static void gc_pop(CC *C, struct Eh *to);
static int gc_enter(CC *C, Sym *fn);
static void g_vastart(CC *C, Node *n);
static LV g_vaarg(CC *C, Node *n);
static int g_wideconv(CC *C, int r, int from, int to);
static int g_widebin(CC *C, int op, Type *ty, int a, int b);
static int g_wideun(CC *C, int op, Type *ty, int a);
static int g_cplxconv(CC *C, int a, Type *from, Type *to);
static int g_x87tmp(CC *C);
static int g_ldbl(CC *C, long double v);
static int g_hostatomic(CC *C, Node *n);
static void g_asm(CC *C, Node *n);
static int h_pool(CC *C, const void *p, int size);

/* ---- instructions ---- */

static int ir_type(int kind) { static const uint8_t t[] = {0, U8, I8, U8, I16, U16, I32, U32, I64, U64, F16, F32, F64, U64, 0, 0, 0, 0, U64, I64, U64}; return t[kind]; }
static int ir_class(int t) { return t <= U32 ? I32 : t <= U64 ? I64 : t == F16 ? F32 : t; }
static int ir_optype(int kind) { int t = ir_type(kind); return t < I32 ? I32 : t; } /* the type to calculate in */
static int ir_size(int t) { static const uint8_t s[] = {0, 1, 1, 2, 2, 4, 4, 8, 8, 4, 8, 16, 16, 2}; return s[t]; }

/* The number of registers a value takes, and their type; see gen_wide.c for the wide ones. */
static int g_n(const Type *t) { return t->kind == VEC ? (int)t->len : t->kind >= INT128 ? 2 : 1; }
static int g_t(const Type *t) { return ir_type(t->kind == VEC || t->kind == CPLX ? t->base->kind : t->kind); }

static int g_regs(CC *C, int ty, int n) {
    Func *f = C->f;
    int r = f->nreg;
    while (n-- > 0) { GROW(f->reg, f->nreg, f->creg); f->reg[f->nreg++] = (uint8_t)ir_class(ty); }
    return r;
}

static Ins *g_ins(CC *C, int op, int ty, int d, int a, int b, int c) {
    Func *f = C->f;
    Ins *i;
    GROW(f->ins, f->nins, f->cins);
    i = &f->ins[f->nins++];
    memset(i, 0, sizeof *i);
    i->op = (uint8_t)op; i->ty = (uint8_t)ty;
    i->d = d; i->a = a; i->b = b; i->c = c;
    i->loc = C->loc;
    return i;
}

static int g_f2h(CC *C, int a) { int d = g_regs(C, I32, 1); g_ins(C, I_F2H, I32, d, a, 0, 0); return d; }
static int g_h2f(CC *C, int a) { int d = g_regs(C, F32, 1); g_ins(C, I_H2F, F32, d, a, 0, 0); return d; }
/* A half is a float register that only has values of half: + - * / and sqrt in float, and
   then rounded, give the same as they do in half. */
static int g_half(CC *C, int a) { return g_h2f(C, g_f2h(C, a)); }
static int g_op(CC *C, int op, int ty, int a, int b) { int d; if (ty == F16) return op == O_NEG ? g_op(C, op, F32, a, b) : g_half(C, g_op(C, op, F32, a, b)); d = g_regs(C, ty, 1); g_ins(C, op, ty, d, a, b, 0)->mt = (uint8_t)ty; return d; }
static int g_cmp(CC *C, int op, int ty, int a, int b) { int d = g_regs(C, I32, 1); g_ins(C, op, I32, d, a, b, 0)->mt = (uint8_t)(ty == F16 ? F32 : ty); return d; }
static int g_int(CC *C, int ty, int64_t v) { int d = g_regs(C, ty, 1); g_ins(C, I_ICONST, ir_class(ty), d, 0, 0, 0)->u.i = v; return d; }
static int g_flo(CC *C, int ty, double v) { int d = g_regs(C, ty, 1); g_ins(C, I_FCONST, ir_class(ty), d, 0, 0, 0)->u.f = v; return d; }
static void g_mov(CC *C, int ty, int d, int s) { if (d != s) g_ins(C, I_MOV, ir_class(ty), d, s, 0, 0); }
static int g_sel(CC *C, int ty, int c, int a, int b) { int d = g_regs(C, ty, 1); g_ins(C, I_SEL, ir_class(ty), d, c, a, b); return d; }
static int g_ext(CC *C, int mt, int a) { int d; if (mt >= I32) return a; d = g_regs(C, I32, 1); g_ins(C, I_EXT, I32, d, a, 0, 0)->mt = (uint8_t)mt; return d; }
static int g_doubletohalf(CC *C, int a);
static int g_cvt(CC *C, int from, int to, int a) {
    int d;
    if (from == F16) from = F32;
    if (to == F16) return from == F64 ? g_doubletohalf(C, a) : g_half(C, from == F32 ? a : g_cvt(C, from, F32, a));
    if (from == to) return a;
    d = g_regs(C, to, 1); g_ins(C, I_CVT, to, d, a, 0, 0)->mt = (uint8_t)from; return d; }
static int g_bits(CC *C, int to, int a) { int d; if (to == F16) return g_h2f(C, a); d = g_regs(C, to, 1); g_ins(C, I_BITS, ir_class(to), d, a, 0, 0); return d; }
static int g_ctx(CC *C, int what) { int d = g_regs(C, U64, 1); g_ins(C, I_CTX, I64, d, 0, 0, 0)->u.i = what; return d; }
static int g_math(CC *C, int m, int ty, int a, int b, int c) { int d; if (ty == F16) return g_half(C, g_math(C, m, F32, a, b, c)); d = g_regs(C, ty, 1); g_ins(C, I_MATH, ty, d, a, b, c)->sub = (uint8_t)m; return d; }

static int g_label(CC *C) { return ++C->f->nlabel; }
static void g_place(CC *C, int l) { g_ins(C, I_LABEL, 0, 0, 0, 0, 0)->u.i = l; }
static void g_jmp(CC *C, int l) { g_ins(C, I_JMP, 0, 0, 0, 0, 0)->u.i = l; }
static void g_br(CC *C, int r, int l, int sense) { g_ins(C, sense ? I_BR : I_BRZ, 0, 0, r, 0, 0)->u.i = l; }

static int g_load1(CC *C, int mt, int as, int a, int64_t off, int vol) {
    int d;
    Ins *i;
    if (mt == F16) return g_h2f(C, g_load1(C, U16, as, a, off, vol));
    d = g_regs(C, mt, 1);
    i = g_ins(C, I_LOAD, ir_class(mt), d, a, 0, 0);
    i->mt = (uint8_t)mt; i->as = (uint8_t)as; i->vol = (uint8_t)vol; i->u.i = off;
    return d;
}
static void g_store1(CC *C, int mt, int as, int a, int64_t off, int v, int vol) {
    Ins *i;
    if (mt == F16) { mt = U16; v = g_f2h(C, v); }
    i = g_ins(C, I_STORE, ir_class(mt), 0, a, v, 0);
    i->mt = (uint8_t)mt; i->as = (uint8_t)as; i->vol = (uint8_t)vol; i->u.i = off;
}

static int g_slot(CC *C, int64_t size, int align) { /* its number + 1 */
    Func *f = C->f;
    GROW(f->slot, f->nslot, f->cslot);
    f->slot[f->nslot].size = size ? size : 1;
    f->slot[f->nslot].align = align < 8 ? 8 : align;
    return ++f->nslot;
}
static int g_slotaddr(CC *C, int s) { int d = g_regs(C, U64, 1); g_ins(C, I_SLOT, I64, d, 0, 0, 0)->u.i = s - 1; return d; }

/* ---- memory ---- */

static void g_copy(CC *C, LV d, LV s, int64_t size, int align);

static LV lv_mem(int r, int as) { LV l; memset(&l, 0, sizeof l); l.r = r; l.as = as; return l; }
static LV lv_slot(CC *C, Type *ty) { return lv_mem(g_slotaddr(C, g_slot(C, ty_size(C, NULL, ty), ty_align(C, NULL, ty))), RH_PRIVATE); }

static int g_addr(CC *C, LV l, int elem) { /* the address as a register */
    int64_t off = l.off + (l.swz ? l.s[0] * elem : 0);
    return off ? g_op(C, O_ADD, U64, l.r, g_int(C, I64, off)) : l.r;
}

/* Some targets cannot read or write at addresses that are not aligned. */
static int g_unaligned(CC *C, LV *l, int sz) { return l->un && sz > 1 && C->o->target == RH_GPU; }

static int g_loadbytes(CC *C, LV l, int mt, int64_t off) {
    int sz = ir_size(mt), it = sz == 8 ? U64 : U32, i, v = 0;
    for (i = 0; i < sz; i++) {
        int b = g_load1(C, U8, l.as, l.r, off + i, l.vol);
        if (sz == 8) b = g_cvt(C, U32, U64, b);
        if (i) b = g_op(C, O_SHL, it, b, g_int(C, I32, i * 8));
        v = i ? g_op(C, O_OR, it, v, b) : b;
    }
    return mt >= F32 ? g_bits(C, mt, v) : g_ext(C, mt, v);
}

static void g_storebytes(CC *C, LV l, int mt, int64_t off, int v) {
    int sz = ir_size(mt), i;
    if (mt == F16) v = g_f2h(C, v);
    else if (mt >= F32) v = g_bits(C, sz == 8 ? I64 : I32, v);
    for (i = 0; i < sz; i++) {
        int b = i ? g_op(C, O_SHR, sz == 8 ? U64 : U32, v, g_int(C, I32, i * 8)) : v;
        g_store1(C, U8, l.as, l.r, off + i, sz == 8 ? g_cvt(C, U64, U32, b) : b, l.vol);
    }
}

static int g_isldbl(const Type *ty) { return ty->kind == LDBL || (ty->kind == CPLX && ty->base->kind == LDBL); }

static int g_splitload(CC *C, LV l, Type *ty) { /* a bit-field that no number of its type contains */
    int bits = l.bits, n = (l.pos + bits + 7) / 8, i, v = 0, s = !ty_isuns(ty->kind);
    for (i = 0; i < n && i < 8; i++) {
        int b = g_cvt(C, U32, U64, g_load1(C, U8, l.as, l.r, l.off + i, l.vol));
        if (i) b = g_op(C, O_SHL, U64, b, g_int(C, I32, i * 8));
        v = i ? g_op(C, O_OR, U64, v, b) : b;
    }
    if (l.pos) v = g_op(C, O_SHR, U64, v, g_int(C, I32, l.pos));
    if (n > 8) v = g_op(C, O_OR, U64, v, g_op(C, O_SHL, U64, g_cvt(C, U32, U64, g_load1(C, U8, l.as, l.r, l.off + 8, l.vol)), g_int(C, I32, 64 - l.pos)));
    v = g_op(C, O_SHL, U64, v, g_int(C, I32, 64 - bits));
    v = g_op(C, O_SHR, s ? I64 : U64, v, g_int(C, I32, 64 - bits));
    return ir_class(ir_type(ty->kind)) == I64 ? v : g_cvt(C, I64, I32, v);
}
static void g_splitstore(CC *C, LV l, Type *ty, int v) {
    int at = 0, i;
    if (ir_class(ir_type(ty->kind)) != I64) v = g_cvt(C, U32, U64, v);
    for (i = 0; at < l.bits; i++) { /* the bits from at on go into byte i */
        int from = i ? 0 : l.pos, n = 8 - from < l.bits - at ? 8 - from : l.bits - at, m = ((1 << n) - 1) << from;
        int b = g_cvt(C, I64, I32, at ? g_op(C, O_SHR, U64, v, g_int(C, I32, at)) : v);
        if (from) b = g_op(C, O_SHL, I32, b, g_int(C, I32, from));
        if (m != 255) {
            int old = g_load1(C, U8, l.as, l.r, l.off + i, l.vol);
            b = g_op(C, O_AND, I32, b, g_int(C, I32, m));
            b = g_op(C, O_OR, I32, b, g_op(C, O_AND, I32, old, g_int(C, I32, ~m)));
        }
        g_store1(C, U8, l.as, l.r, l.off + i, b, l.vol);
        at += n;
    }
}

static int g_load(CC *C, LV l, Type *ty) { /* a scalar or vector */
    int n = g_n(ty), mt = g_t(ty), sz = ir_size(mt), i, r;
    if (l.bits && l.split) return g_splitload(C, l, ty);
    if (g_isldbl(ty) && !l.isreg) {
        r = g_regs(C, U64, n);
        for (i = 0; i < n; i++) {
            LV t = lv_mem(g_x87tmp(C), 0), q = l;
            q.off += i * 16;
            g_copy(C, t, q, 16, l.un ? 1 : 16);
            g_mov(C, U64, r + i, t.r);
        }
        return r;
    }
    if (l.bits) { /* the unit of its type, without the other bits */
        int w = sz == 8 ? 64 : 32, s = !ty_isuns(ty->kind);
        r = g_load1(C, mt, l.as, l.r, l.off, l.vol);
        if (l.pos + l.bits < w) r = g_op(C, O_SHL, w == 64 ? U64 : U32, r, g_int(C, I32, w - l.pos - l.bits));
        return g_op(C, O_SHR, w == 64 ? s ? I64 : U64 : s ? I32 : U32, r, g_int(C, I32, w - l.bits));
    }
    if (l.isreg) {
        if (!l.swz) return l.r;
        if (n == 1) return l.r + l.s[0];
        r = g_regs(C, mt, n);
        for (i = 0; i < n; i++) g_mov(C, mt, r + i, l.r + l.s[i]);
        return r;
    }
    if (g_unaligned(C, &l, sz)) {
        r = g_regs(C, mt, n);
        for (i = 0; i < n; i++) g_mov(C, mt, r + i, g_loadbytes(C, l, mt, l.off + (l.swz ? l.s[i] : i) * sz));
        return r;
    }
    r = g_regs(C, mt, n);
    for (i = 0; mt == F16 && i < n; i++) g_mov(C, mt, r + i, g_load1(C, mt, l.as, l.r, l.off + (l.swz ? l.s[i] : i) * sz, l.vol));
    for (i = 0; mt != F16 && i < n; i++) {
        Ins *p = g_ins(C, I_LOAD, ir_class(mt), r + i, l.r, 0, 0);
        p->mt = (uint8_t)mt; p->as = (uint8_t)l.as; p->vol = (uint8_t)l.vol;
        p->u.i = l.off + (l.swz ? l.s[i] : i) * sz;
    }
    return r;
}

static void g_store(CC *C, LV l, Type *ty, int v) {
    int n = g_n(ty), mt = g_t(ty), sz = ir_size(mt), i;
    if (l.bits && l.split) { g_splitstore(C, l, ty, v); return; }
    if (g_isldbl(ty) && !l.isreg) { for (i = 0; i < n; i++) { LV q = l; q.off += i * 16; g_copy(C, q, lv_mem(v + i, 0), 16, l.un ? 1 : 16); } return; }
    if (l.bits) {
        int t = sz == 8 ? U64 : U32, m = g_int(C, t, (int64_t)(~(uint64_t)0 >> (64 - l.bits)));
        int old = g_load1(C, mt, l.as, l.r, l.off, l.vol), others = g_int(C, t, (int64_t)~(~(uint64_t)0 >> (64 - l.bits) << l.pos)); /* one after the other: C has no order for arguments */
        old = g_op(C, O_AND, t, old, others);
        v = g_op(C, O_AND, t, v, m);
        if (l.pos) v = g_op(C, O_SHL, t, v, g_int(C, I32, l.pos));
        g_store1(C, mt, l.as, l.r, l.off, g_op(C, O_OR, t, old, v), l.vol);
        return;
    }
    if (l.isreg && l.swz && n > 1 && v < l.r + 16 && v + n > l.r) { /* v = v.yx */
        int t = g_regs(C, mt, n);
        for (i = 0; i < n; i++) g_mov(C, mt, t + i, v + i);
        v = t;
    }
    for (i = 0; i < n; i++) {
        int k = l.swz ? l.s[i] : i;
        if (l.isreg) g_mov(C, mt, l.r + k, v + i);
        else if (g_unaligned(C, &l, sz)) g_storebytes(C, l, mt, l.off + k * sz, v + i);
        else g_store1(C, mt, l.as, l.r, l.off + k * sz, v + i, l.vol);
    }
}

static void g_copy(CC *C, LV d, LV s, int64_t size, int align) {
    static const uint8_t mt[] = {0, U8, U16, 0, U32, 0, 0, 0, U64};
    int w = d.un || s.un ? 1 : align >= 8 ? 8 : align >= 4 ? 4 : align >= 2 ? 2 : 1;
    int64_t i = 0;
    if (size / w > 64) { /* a loop */
        int n = g_regs(C, I64, 1), l = g_label(C), da = g_addr(C, d, 0), sa = g_addr(C, s, 0), one = g_int(C, I64, w), end = g_int(C, I64, size / w * w), to;
        g_ins(C, I_ICONST, I64, n, 0, 0, 0)->u.i = 0;
        g_place(C, l);
        to = g_op(C, O_ADD, U64, da, n);
        g_store1(C, mt[w], d.as, to, 0, g_load1(C, mt[w], s.as, g_op(C, O_ADD, U64, sa, n), 0, 0), 0);
        g_ins(C, O_ADD, I64, n, n, one, 0)->mt = I64;
        g_br(C, g_cmp(C, O_LT, I64, n, end), l, 1);
        i = size / w * w;
        d.r = da; s.r = sa; d.off = s.off = 0;
    }
    for (; i < size; i += w) {
        while (i + w > size) w /= 2;
        g_store1(C, mt[w], d.as, d.r, d.off + i, g_load1(C, mt[w], s.as, s.r, s.off + i, s.vol), d.vol);
    }
}

static void g_zero(CC *C, LV d, int64_t size) {
    int64_t i = 0;
    int w = 8, z8 = g_int(C, I64, 0), z4 = 0;
    if (size / 8 > 64) {
        int n = g_regs(C, I64, 1), l = g_label(C), da = g_addr(C, d, 0), one = g_int(C, I64, 8), end = g_int(C, I64, size / 8 * 8);
        g_ins(C, I_ICONST, I64, n, 0, 0, 0)->u.i = 0;
        g_place(C, l);
        g_store1(C, U64, d.as, g_op(C, O_ADD, U64, da, n), 0, z8, 0);
        g_ins(C, O_ADD, I64, n, n, one, 0)->mt = I64;
        g_br(C, g_cmp(C, O_LT, I64, n, end), l, 1);
        i = size / 8 * 8;
        d.r = da; d.off = 0;
    }
    for (; i < size; i += w) {
        static const uint8_t mt[] = {0, U8, U16, 0, U32, 0, 0, 0, U64};
        while (i + w > size) w /= 2;
        if (w < 8 && !z4) z4 = g_int(C, I32, 0);
        g_store1(C, mt[w], d.as, d.r, d.off + i, w == 8 ? z8 : z4, 0);
    }
}

/* ---- variables ---- */

static void g_var(CC *C, Sym *s) { /* makes room for a variable of the current function */
    int64_t size;
    int al = ty_align(C, s->tok, s->ty);
    s->reg = s->slot = 0;
    if (s->isvla) { /* its address is in a register */
        int n = g_op(C, O_ADD, U64, gx(C, s->ty->vsize), g_int(C, I64, 15 + (al > 16 ? al : 0))), p;
        p = g_regs(C, U64, 1);
        g_ins(C, I_ALLOCA, I64, p, g_op(C, O_AND, U64, n, g_int(C, I64, -16)), 0, 0);
        s->reg = g_regs(C, U64, 1);
        if (al > 16) p = g_op(C, O_AND, U64, g_op(C, O_ADD, U64, p, g_int(C, I64, al - 1)), g_int(C, I64, -al));
        g_mov(C, U64, s->reg, p);
        s->slot = -1;
        return;
    }
    size = ty_size(C, s->tok, s->ty);
    if (C->host && al > 16) {
        s->reg = g_regs(C, U64, 1);
        g_mov(C, U64, s->reg, g_op(C, O_AND, U64, g_op(C, O_ADD, U64, g_slotaddr(C, g_slot(C, size + al, 16)), g_int(C, I64, al - 1)), g_int(C, I64, -al)));
        s->slot = -1;
        return;
    }
    if (s->ty->as == RH_LOCAL && s->prelude) { /* all of them use the same memory */
        if (!C->groupmem) { C->localsize = ALIGN(C->localsize, 16); C->groupmem = C->localsize + 1; C->localsize += 8 * (C->o->target == RH_CPU ? RH_GROUP_CPU : RH_GROUP_GPU); }
        s->slot = C->groupmem - 1;
    } else if (s->ty->as == RH_LOCAL) {
        C->localsize = (int)ALIGN(C->localsize, al);
        s->slot = C->localsize;
        C->localsize += (int)size;
    } else if (s->addrtaken || s->ty->kind == STRUCT || s->ty->kind == ARRAY || s->ty->q & Q_VOLATILE || (C->host && (s->ty->kind == VEC || g_isldbl(s->ty) || s->ty->q & Q_ATOMIC)) || C->debug > 1) { s->slot = g_slot(C, size, al); dw_variable(C, s); }
    else s->reg = g_regs(C, g_t(s->ty), g_n(s->ty));
}

static LV g_symlv(CC *C, Sym *s, Tok *t) {
    LV l;
    int d;
    while (s->fwd && s->fwd != s) s = s->fwd;
    if (s->isglobal || s->global) {
        if (C->host) ph_global(C, s);
        if (!s->global) { /* defined in another source */
            Sym *q;
            for (q = C->externs; q; q = q->next) if (q->name == s->name && q->global && !q->isstatic) break;
            if (!q) cc_error(C, t, "'%s' is not defined", s->name->s);
            s->global = q->global;
        }
        if (C->glob[s->global - 1].isvar) { /* the address of the block is a hidden argument */
            Ins *x;
            d = g_regs(C, U64, 1);
            x = g_ins(C, I_ARG, I64, d, 0, 0, 0);
            x->mt = U64; x->u.i = C->hidden + (int)offsetof(rh_Hidden, vars);
            l = lv_mem(g_op(C, O_ADD, U64, d, g_int(C, I64, C->glob[s->global - 1].at)), RH_GLOBAL);
            l.vol = (s->ty->q & Q_VOLATILE) != 0;
            return l;
        }
        C->glob[s->global - 1].used = 1;
        d = g_regs(C, U64, 1);
        g_ins(C, I_GLOBAL, I64, d, 0, 0, 0)->u.i = s->global - 1;
        l = lv_mem(d, RH_CONSTANT);
        if (C->host) l.vol = (s->ty->q & (Q_VOLATILE | Q_ATOMIC)) != 0;
        return l;
    }
    if (s->ty->as == RH_LOCAL) {
        if (s->kern && s->kern != C->nkern) { s->kern = C->nkern; g_var(C, s); }
        d = g_regs(C, U64, 1);
        g_ins(C, I_LOCAL, I64, d, 0, 0, 0)->u.i = s->slot;
        l = lv_mem(d, RH_LOCAL);
    } else if (s->slot < 0) l = lv_mem(s->reg, RH_PRIVATE);
    else if (s->slot) l = lv_mem(g_slotaddr(C, s->slot), RH_PRIVATE);
    else { l = lv_mem(s->reg, 0); l.isreg = 1; }
    l.vol = (s->ty->q & (Q_VOLATILE | Q_ATOMIC)) != 0;
    return l;
}

static void g_init(CC *C, Sym *s) {
    LV l = g_symlv(C, s, s->tok);
    Init *i;
    if (s->isvla) return;
    if (l.isreg) { if (s->init) g_store(C, l, s->ty, gx(C, s->init->n)); return; }
    if (s->ty->kind == STRUCT && s->init && !s->init->next && s->init->ty->kind == STRUCT && !s->init->off) {
        g_copy(C, l, g_struct(C, s->init->n), ty_size(C, s->tok, s->ty), ty_align(C, s->tok, s->ty));
        return;
    }
    if (s->ty->kind == STRUCT || s->ty->kind == ARRAY) g_zero(C, l, ty_size(C, s->tok, s->ty));
    for (i = s->init; i; i = i->next) {
        LV p = l;
        p.off += i->off;
        p.bits = i->bits; p.pos = i->pos; p.split = i->split;
        p.un = i->off % ty_align(C, s->tok, i->ty) != 0;
        if (i->ty->kind == STRUCT) g_copy(C, p, g_struct(C, i->n), ty_size(C, s->tok, i->ty), ty_align(C, s->tok, i->ty));
        else if (!(i->n->op == N_ICONST && i->n->i == 0 && i->n->hi == 0 && (s->ty->kind == STRUCT || s->ty->kind == ARRAY))) g_store(C, p, i->ty, gx(C, i->n));
    }
}

/* ---- conversions of one lane ---- */

static int g_conv(CC *C, int r, int from, int to) { /* kinds of types, as a cast does it */
    int f, t;
    if (from >= LDBL || to >= LDBL) return g_wideconv(C, r, from, to);
    f = ir_type(from); t = ir_type(to);
    if (to == BOOL && from != BOOL) return g_cmp(C, O_NE, ir_optype(from), r, f >= F32 ? g_flo(C, f, 0) : g_int(C, f, 0));
    if (f == t) return r;
    if (f >= F32) {
        if (t >= F32) return g_cvt(C, f, t, r);
        return g_ext(C, t, g_cvt(C, f, t < I32 ? I32 : t, r));
    }
    if (t >= F32) return g_cvt(C, f < I32 ? I32 : f, t, r);
    if (ir_class(f) == I64) return ir_class(t) == I64 ? r : g_ext(C, t, g_cvt(C, I64, I32, r));
    if (ir_class(t) == I64) return g_cvt(C, f == U32 ? U32 : I32, t, r);
    if (t >= I32 || (f == U8 && t > U8)) return r;
    return g_ext(C, t, r);
}

static int g_inline(CC *C, Tok *t, Sym *fn, const LV *arg, LV *res);
static int du_on(CC *C);
static void du_mark(CC *C, int what, int ty, int d, int a, int b);
static void du_rules(CC *C, Tok *t, const char *name, int which, int kind, int r, const int *arg, const int *istype, int narg, int first);
static void du_kernel(CC *C, Func *f);

static int g_scalarcall(CC *C, Tok *t, Sym *fn, int a, int b, int c) { /* a function of the prelude */
    LV v[3], res;
    memset(v, 0, sizeof v);
    v[0].isreg = v[1].isreg = v[2].isreg = 1;
    v[0].r = a; v[1].r = b; v[2].r = c;
    return g_inline(C, t, fn, v, &res);
}

static int g_doubletohalf(CC *C, int a) {
    int on = du_on(C), r;
    if (on) { du_mark(C, DU_OFF, 0, 0, 0, 0); C->nodual++; }
    r = g_h2f(C, g_scalarcall(C, NULL, bi_prelude(C, "f2h", DOUBLE, 0), a, g_int(C, I32, RND_RTE), 0));
    if (on) { int one; C->nodual--; one = g_flo(C, F64, 1); du_mark(C, DU_ON, 0, 0, 0, 0); du_mark(C, DU_CHAIN, F32, r, a, one); du_mark(C, DU_DONE, F32, r, 0, 0); }
    return r;
}

static int64_t kindmin(int k) { return ty_isuns(k) ? 0 : k == CHAR ? -128 : k == SHORT ? -32768 : k == INT ? INT32_MIN : INT64_MIN; }
static int64_t kindmax(int k) { static const int64_t m[] = {0, 1, 127, 255, 32767, 65535, INT32_MAX, UINT32_MAX, INT64_MAX, -1}; return m[k]; }

static int g_convert(CC *C, Tok *tok, int r, int from, int to, int sat, int rnd) { /* convert_type_sat_rnd */
    int f = ir_type(from), t = ir_type(to), v;
    if (t >= F32) {
        if (rnd > RND_RTE && to == HALF && from != HALF) return g_h2f(C, g_scalarcall(C, tok, bi_prelude(C, "f2h", from == DOUBLE ? DOUBLE : FLOAT, 0), from >= FLOAT ? r : g_conv(C, r, from, FLOAT), g_int(C, I32, rnd), 0));
        if (rnd > RND_RTE && !(from == FLOAT || from == HALF || (t == F64 && f < I64) || (t == F32 && f < I32) || from == to)) { /* a result that may be inexact */
            Sym *s = bi_prelude(C, t == F32 ? "rndf" : "rndd", from < INT ? INT : from, 0);
            return g_scalarcall(C, tok, s, r, g_int(C, I32, rnd), 0);
        }
        return g_conv(C, r, from, to);
    }
    if (f >= F32) {
        static const uint8_t m[] = {0, M_RINT, 0, M_CEIL, M_FLOOR};
        if (rnd && m[rnd]) r = g_math(C, m[rnd], f, r, 0, 0);
        v = g_conv(C, r, from, to);
        if (sat) {
            int k = to;
            double hi = k == ULONG ? 18446744073709551616.0 : k == LONG ? 9223372036854775808.0 : (double)kindmax(k) + 1, lo = k == LONG ? -9223372036854775808.0 : (double)kindmin(k);
            v = g_sel(C, t, g_cmp(C, O_GE, f, r, g_flo(C, f, hi)), g_int(C, t, kindmax(k)), v);
            v = g_sel(C, t, g_cmp(C, O_LT, f, r, g_flo(C, f, lo)), g_int(C, t, kindmin(k)), v);
            v = g_sel(C, t, g_cmp(C, O_EQ, f, r, r), v, g_int(C, t, 0));
        }
        return v;
    }
    if (sat && from != to) {
        int w = ty_isuns(from) ? U64 : I64;
        v = g_conv(C, r, from, w == U64 ? ULONG : LONG);
        if (w == I64 && kindmin(to) > kindmin(from)) v = g_sel(C, w, g_cmp(C, O_LT, I64, v, g_int(C, I64, kindmin(to))), g_int(C, I64, kindmin(to)), v);
        if (to != ULONG && (uint64_t)kindmax(to) < (uint64_t)kindmax(from)) v = g_sel(C, w, g_cmp(C, O_GT, w, v, g_int(C, I64, kindmax(to))), g_int(C, I64, kindmax(to)), v);
        return g_conv(C, v, w == U64 ? ULONG : LONG, to);
    }
    return g_conv(C, r, from, to);
}

/* ---- expressions ---- */

static int g_bin1(CC *C, int op, int kind, int a, int b) { /* one lane; kind is that of the operands */
    int t = ir_optype(kind);
    if (ISCMP(op)) return g_cmp(C, op, t, a, b);
    if (op == O_DIV && t >= F32 && du_on(C)) {
        static const int both[2] = {1, 1};
        int v[2], r;
        v[0] = a; v[1] = b;
        du_mark(C, DU_OFF, 0, 0, 0, 0); C->nodual++; r = g_bin1(C, op, kind, a, b); C->nodual--; du_mark(C, DU_ON, 0, 0, 0, 0);
        du_rules(C, NULL, "div", 'd', kind, r, v, both, 2, r);
        return r;
    }
    if (op == O_DIV && t >= F32 && C->o->weak_div) return g_scalarcall(C, NULL, bi_prelude(C, "div", kind, 0), a, b, 0);
    return g_ext(C, ir_type(kind), g_op(C, op, t, a, b));
}

static int g_binary(CC *C, int op, Type *ty, int a, Type *bty, int b) { /* operands of type ty; b may differ for shifts */
    int n = g_n(ty), k = ty_elem(ty)->kind, i, r, rt, bstep = bty->kind == VEC;
    if (ty->kind >= LDBL) return g_widebin(C, op, ty, a, b);
    if (op == O_SHL || op == O_SHR) { /* the count is taken modulo the size */
        int m = 0, bk = ty_elem(bty)->kind, cnt = 0;
        rt = ir_type(k);
        r = g_regs(C, rt, n);
        for (i = 0; i < n; i++) {
            if (!i || bstep) {
                cnt = g_conv(C, b + i, bk, INT);
                if (!m && !C->host) m = g_int(C, I32, ir_size(rt) * 8 - 1);
                if (!C->host) cnt = g_op(C, O_AND, I32, cnt, m); /* x86 does it */
            }
            g_mov(C, rt, r + i, g_bin1(C, op, k, a + i, cnt));
        }
        return r;
    }
    if (ty->kind != VEC) return g_bin1(C, op, k, a, b);
    rt = ISCMP(op) ? ir_type(ty_intof(k, 0)) : ir_type(k);
    r = g_regs(C, rt, n);
    for (i = 0; i < n; i++) {
        int v = g_bin1(C, op, k, a + i, b + i);
        if (ISCMP(op)) { /* true is all ones */
            v = g_op(C, O_NEG, I32, v, 0);
            if (rt == I64) v = g_cvt(C, I32, I64, v);
        }
        g_mov(C, rt, r + i, v);
    }
    return r;
}

/* Is it better to calculate n always than to jump around it? Only on GPUs, for a
   few steps on scalars without any effect; *cost is how many may be left. */
static int g_cheap(CC *C, Node *n, int *cost) {
    if ((C->o->target != RH_GPU && !C->o->simd) || n->ty->kind < BOOL || (n->ty->kind > DOUBLE && n->ty->kind != PTR) || --*cost < 0) return 0;
    switch (n->op) {
    case N_ICONST: case N_FCONST: ++*cost; return 1;
    case N_VAR: ++*cost; return n->sym->reg && !n->sym->slot && !n->sym->global && !n->sym->isglobal && !(n->ty->q & (Q_VOLATILE | Q_ATOMIC));
    case N_CAST: case N_UN: case N_LNOT: return g_cheap(C, n->a, cost);
    case N_BIN: return n->sub != O_DIV && n->sub != O_REM && g_cheap(C, n->a, cost) && g_cheap(C, n->b, cost);
    case N_LAND: case N_LOR: return g_cheap(C, n->a, cost) && g_cheap(C, n->b, cost);
    case N_COND: return g_cheap(C, n->c, cost) && g_cheap(C, n->a, cost) && g_cheap(C, n->b, cost);
    }
    return 0;
}
static int g_isbool(Node *n) { return (n->op == N_BIN && ISCMP(n->sub)) || n->op == N_LNOT || n->op == N_LAND || n->op == N_LOR; }
static int g_truth(CC *C, Node *n) { /* 0 or 1 */
    int r = gx(C, n), t = ir_optype(n->ty->kind);
    return g_isbool(n) ? r : g_cmp(C, O_NE, t, r, t >= F32 ? g_flo(C, t, 0) : g_int(C, t, 0));
}
static int g_both(CC *C, Node *n) { int cost = 8; return (n->op == N_LAND || n->op == N_LOR) && g_cheap(C, n->b, &cost); } /* && and || without a jump */

static void g_switch(CC *C, Node *n, int v, int t);
static void g_branch(CC *C, Node *n, int l, int sense) { /* jumps to l if n is true, or false */
    int m;
    switch (n->op) {
    case N_ICONST: if ((n->i != 0) == sense) g_jmp(C, l); return;
    case N_LNOT: g_branch(C, n->a, l, !sense); return;
    case N_LAND: case N_LOR:
        if (g_both(C, n)) break;
        if ((n->op == N_LOR) == sense) { g_branch(C, n->a, l, sense); C->cond++; g_branch(C, n->b, l, sense); C->cond--; return; }
        m = g_label(C);
        g_branch(C, n->a, m, !sense);
        C->cond++;
        g_branch(C, n->b, l, sense);
        C->cond--;
        g_place(C, m);
        return;
    }
    g_br(C, gx(C, n), l, sense);
}

static Type *memty(Node *n) { return n->cty && n->op != N_ASGOP ? n->cty : n->ty; }

static Sym *gc_outer(CC *C, Node *n);
static LV g_lval(CC *C, Node *n) {
    LV l;
    Type *ty = memty(n);
    int i;
    switch (n->op) {
    case N_VAR: return g_symlv(C, C->cx ? gc_outer(C, n) : n->sym, n->tok);
    case N_COMPLIT: g_var(C, n->sym); g_init(C, n->sym); return g_symlv(C, n->sym, n->tok);
    case N_STR:
        C->glob[n->i].used = 1;
        i = g_regs(C, U64, 1);
        g_ins(C, I_GLOBAL, I64, i, 0, 0, 0)->u.i = n->i;
        return lv_mem(i, RH_CONSTANT);
    case N_DEREF: {
        Node *p = n->a;
        int64_t off = 0;
        while (p->op == N_PADD && p->b->op == N_ICONST) { off += p->b->i * p->i; p = p->a; }
        if (p->op == N_DECAY || p->op == N_ADDR) l = g_lval(C, p->a);
        else l = lv_mem(gx(C, p), ty->as);
        l.off += off;
        if (C->host && l.off != (int32_t)l.off && !l.isreg) { l.r = g_addr(C, l, 0); l.off = 0; }
        l.vol |= (ty->q & (Q_VOLATILE | Q_ATOMIC)) != 0;
        return l;
    }
    case N_MEMBER:
        l = nd_islval(n->a) ? g_lval(C, n->a) : g_struct(C, n->a);
        l.off += n->i;
        l.bits = n->bits; l.pos = n->pos; l.split = n->bits && n->post;
        if (n->a->ty->rec->packed) l.un = 1;
        l.vol |= (ty->q & (Q_VOLATILE | Q_ATOMIC)) != 0;
        return l;
    case N_SWZ: {
        LV b;
        if (n->a->ty->kind >= LDBL) { /* half of a complex number or __int128 */
            if (nd_islval(n->a)) l = g_lval(C, n->a); else { l = lv_mem(gx(C, n->a), 0); l.isreg = 1; }
            if (l.isreg) l.r += n->swz[0]; else l.off += n->swz[0] * ty_size(C, n->tok, n->ty);
            return l;
        }
        if (nd_islval(n->a)) b = g_lval(C, n->a);
        else { b = lv_mem(gx(C, n->a), 0); b.isreg = 1; }
        l = b;
        l.swz = 1;
        for (i = 0; i < 16; i++) l.s[i] = b.swz ? b.s[n->swz[i] & 15] : n->swz[i];
        if (!l.isreg && ty->kind != VEC) { l.off += l.s[0] * ir_size(ir_type(ty->kind)); l.swz = 0; }
        else if (l.isreg && g_n(n->a->ty) == 3) for (i = 0; i < g_n(ty); i++) if (l.s[i] > 2) l.s[i] = 2; /* .hi of a vec3 has no last value */
        return l;
    }
    case G_OBJ: case G_CLEAN: case N_ZERO: case N_COMMA: case N_COND: case N_CALL: case N_ASSIGN: case N_VAARG: if (n->ty->kind == STRUCT || n->ty->kind == ARRAY) return g_struct(C, n); break;
    }
    cc_error(C, n->tok, "this cannot be used here (%d)", n->op);
    return lv_mem(0, 0);
}

static LV g_struct(CC *C, Node *n) { /* a structure: where it is in memory */
    LV l, res;
    int a, b;
    switch (n->op) {
    case N_COMMA: gx(C, n->a); return g_struct(C, n->b);
    case G_OBJ: return gc_obj(C, n);
    case G_CLEAN: gc_clean(C, n, &l); return l;
    case N_ZERO: l = lv_slot(C, n->ty); g_zero(C, l, ty_size(C, n->tok, n->ty)); return l;
    case N_ASSIGN:
        if (n->b->op == N_ZERO) { l = g_lval(C, n->a); if (l.r || l.isreg) g_zero(C, l, ty_size(C, n->tok, n->ty)); return l; }
        res = g_struct(C, n->b); l = g_lval(C, n->a); g_copy(C, l, res, ty_size(C, n->tok, n->ty), ty_align(C, n->tok, n->ty)); return l;
    case N_COND:
        l = lv_slot(C, n->ty);
        a = g_label(C); b = g_label(C);
        g_branch(C, n->c, a, 0);
        C->cond++;
        g_copy(C, l, g_struct(C, n->a), ty_size(C, n->tok, n->ty), ty_align(C, n->tok, n->ty));
        g_jmp(C, b);
        g_place(C, a);
        g_copy(C, l, g_struct(C, n->b), ty_size(C, n->tok, n->ty), ty_align(C, n->tok, n->ty));
        C->cond--;
        g_place(C, b);
        return l;
    case N_CALL: return lv_mem(g_call(C, n), RH_PRIVATE);
    case N_VAARG: return g_vaarg(C, n);
    case N_BLOCK: g_stmt(C, n->a); return g_struct(C, n->b);
    }
    return g_lval(C, n);
}

static Sym *g_resolve(CC *C, Sym *s, Tok *t) {
    Sym *q;
    if (s->body) return s;
    for (q = C->funcs; q; q = q->next) if (q->name == s->name && q->body && !q->isstatic) return q;
    cc_error(C, t, "'%s' is not defined", s->name->s);
    return s;
}

/* Generates the body of fn in place. Returns the register of the result; the
   address of it for a structure. */
static int g_inline(CC *C, Tok *t, Sym *fn, const LV *arg, LV *res) {
    int brk = C->brk, cont = C->cont, retlab = C->retlab, retreg = C->retreg, hasvla = C->hasvla, i, r = 0;
    Type *retty = C->retty;
    struct Eh *eh = C->eh, *reteh = C->reteh, *brkeh = C->brkeh, *conteh = C->conteh;
    int debug = C->debug;
    uint32_t loc = C->loc;
    int basevar = C->basevar;
    Sym *p, *l;
    (void)res;
    fn = g_resolve(C, fn, t);
    if (fn->busy) cc_error(C, t, "'%s' calls itself, which OpenCL C does not allow", fn->name->s);
    if (debug > 1) C->debug = 1; /* its variables are not those of this function */
    fn->busy = 1;
    C->nofuse += fn->prelude; /* some of our own functions depend on the rounding of products */
    for (i = 0, p = fn->params; p; p = p->next, i++) {
        LV d;
        g_var(C, p);
        d = g_symlv(C, p, t);
        if (p->ty->kind == STRUCT) g_copy(C, d, arg[i], ty_size(C, t, p->ty), ty_align(C, t, p->ty));
        else g_store(C, d, p->ty, g_load(C, arg[i], p->ty));
    }
    for (l = fn->labels; l; l = l->next) l->reg = g_label(C);
    C->retty = fn->ty->base;
    C->retlab = g_label(C);
    if (C->retty->kind == STRUCT) r = lv_slot(C, C->retty).r;
    else if (C->retty->kind != VOID) r = g_regs(C, g_t(C->retty), g_n(C->retty));
    C->retreg = r;
    C->hasvla = 0;
    if (C->cx) { gc_enter(C, fn); C->basevar = 0; }
    C->reteh = C->eh;
    g_stmt(C, fn->body);
    C->hasvla = hasvla;
    g_place(C, C->retlab);
    if (C->cx) { gc_pop(C, eh); C->reteh = reteh; C->brkeh = brkeh; C->conteh = conteh; C->basevar = basevar; }
    C->brk = brk; C->cont = cont; C->retlab = retlab; C->retreg = retreg; C->retty = retty;
    fn->busy = 0;
    C->nofuse -= fn->prelude;
    C->debug = debug; C->loc = loc;
    return r;
}

/* Counts the nodes of a syntax tree, up to a limit. */
static int g_weigh(const Node *n, int left) {
    for (; n && left > 0; n = n->next) {
        const Init *i;
        left--;
        if (n->op == S_ASM || n->op == N_ALLOCA || n->op == N_LABADDR || n->op == S_LABEL || n->op == N_FRAMEADDR) return 0;
        if (n->op == N_CALL) { left -= 3; if (n->sym && strstr(n->sym->name->s, "setjmp")) return 0; }
        if (n->op == S_LOOP || n->op == S_SWITCH) left -= 10;
        if ((n->op == N_COMPLIT || n->op == S_DECL) && n->sym && !n->sym->isglobal) for (i = n->sym->init; i; i = i->next) left = g_weigh(i->n, left - 1);
        if (n->op == S_DECL && n->sym && n->sym->dtor) left = g_weigh(n->sym->dtor, left - 4);
        if (n->op == G_TRY) return 0;
        left = g_weigh(n->a, left);
        if (n->op != S_CASE) left = g_weigh(n->b, left);
        if (n->op != S_SWITCH) { left = g_weigh(n->c, left); left = g_weigh(n->d, left); }
    }
    return left < 0 ? 0 : left;
}
static int g_wantinline(CC *C, Sym *f) {
    if (!f || f->noinline || !f->body || f->busy || C->depth >= 4 || f->ty->variadic || f->knr || f->hasvla || f->hasalloca || f->weak == 1 || f->vtt) return 0;
    if (C->debug > 1 && f->isstatic && !f->prelude) return 0;
    if (f->isinline) return 1;
    if (!(f->isstatic || f->weak) || C->o->noopt) return 0;
    if (!f->small) f->small = g_weigh(f->body, 36) > 0 ? 1 : 2;
    return f->small == 1;
}
static int g_call(CC *C, Node *n) {
    LV arg[64];
    Node *a;
    int i = 0;
    if (C->host && !g_wantinline(C, n->sym)) return g_hostcall(C, n);
    C->depth++;
    for (a = n->a; a; a = a->next, i++) {
        if (i == 64) cc_error(C, n->tok, "too many arguments");
        if (a->ty->kind == STRUCT) arg[i] = g_struct(C, a);
        else { memset(&arg[i], 0, sizeof arg[i]); arg[i].isreg = 1; arg[i].r = gx(C, a); }
    }
    i = g_inline(C, n->tok, n->sym, arg, NULL);
    C->depth--;
    return i;
}

static int g_wi(CC *C, int what, int d) { /* a work-item function for dimension d */
    int t = U64;
    switch (what) {
    case WI_GID: return g_op(C, O_ADD, t, g_op(C, O_ADD, t, g_op(C, O_MUL, t, g_ctx(C, CX_GROUP + d), g_ctx(C, CX_LSIZE + d)), g_ctx(C, CX_LID + d)), g_ctx(C, CX_OFFSET + d));
    case WI_GSIZE: return g_op(C, O_MUL, t, g_ctx(C, CX_NGROUPS + d), g_ctx(C, CX_LSIZE + d));
    case WI_LID: return g_ctx(C, CX_LID + d);
    case WI_LSIZE: return g_ctx(C, CX_LSIZE + d);
    case WI_GROUP: return g_ctx(C, CX_GROUP + d);
    case WI_NGROUPS: return g_ctx(C, CX_NGROUPS + d);
    case WI_OFFSET: return g_ctx(C, CX_OFFSET + d);
    case WI_GLIN: {
        int s = g_op(C, O_SUB, t, g_wi(C, WI_GID, 2), g_ctx(C, CX_OFFSET + 2));
        s = g_op(C, O_ADD, t, g_op(C, O_MUL, t, s, g_wi(C, WI_GSIZE, 1)), g_op(C, O_SUB, t, g_wi(C, WI_GID, 1), g_ctx(C, CX_OFFSET + 1)));
        return g_op(C, O_ADD, t, g_op(C, O_MUL, t, s, g_wi(C, WI_GSIZE, 0)), g_op(C, O_SUB, t, g_wi(C, WI_GID, 0), g_ctx(C, CX_OFFSET)));
    }
    case WI_LLIN: {
        int s = g_op(C, O_ADD, t, g_op(C, O_MUL, t, g_ctx(C, CX_LID + 2), g_ctx(C, CX_LSIZE + 1)), g_ctx(C, CX_LID + 1));
        return g_op(C, O_ADD, t, g_op(C, O_MUL, t, s, g_ctx(C, CX_LSIZE)), g_ctx(C, CX_LID));
    }
    }
    return g_cvt(C, I64, I32, g_ctx(C, CX_DIM));
}

static void g_barrier(CC *C, int64_t flags) { g_ins(C, I_BARRIER, 0, 0, 0, 0, 0)->u.i = flags; C->barrier = 1; }

static int g_atomic(CC *C, int op, int mt, int as, int a, int b, int c) {
    int d = g_regs(C, mt, 1);
    Ins *i = g_ins(C, I_ATOM, ir_class(mt), d, a, b, c);
    i->mt = (uint8_t)mt; i->as = (uint8_t)as; i->sub = (uint8_t)op;
    return d;
}

static int g_wave(CC *C, int w, int mt, int a) { int d = g_regs(C, mt, 1); Ins *i = g_ins(C, I_WAVE, ir_class(mt), d, a, 0, 0); i->mt = (uint8_t)mt; i->sub = (uint8_t)w; return d; }

static int g_printf(CC *C, Node *n) { /* a record in the buffer: size in words, format, then 8 bytes for each number */
    int v[256], nv = 0, i, end = g_label(C), res = g_regs(C, I32, 1), buf, off, fits, at;
    Node *a;
    C->printfs = 1;
    for (a = n->a; a; a = a->next) {
        int k = ty_elem(a->ty)->kind, r = gx(C, a);
        for (i = 0; i < g_n(a->ty); i++) {
            int x = r + i;
            if (nv == 256) cc_error(C, n->tok, "too many arguments");
            if (k == FLOAT || k == HALF) x = g_cvt(C, F32, F64, x);
            else if (k <= UINT) x = g_conv(C, x, k, ty_isuns(k) ? ULONG : LONG);
            v[nv++] = k >= HALF && k != PTR ? g_bits(C, I64, x) : x;
        }
    }
    /* the buffer begins with the bytes used and its size, both 32 bits */
    g_ins(C, I_ICONST, I32, res, 0, 0, 0)->u.i = -1;
    buf = g_ctx(C, CX_PRINTF);
    off = g_atomic(C, AT_ADD, U32, RH_GLOBAL, buf, g_int(C, I32, 8 + nv * 8), 0);
    fits = g_cmp(C, O_LE, U32, g_op(C, O_ADD, U32, off, g_int(C, I32, 8 + nv * 8)), g_load1(C, U32, RH_GLOBAL, buf, 4, 0));
    g_br(C, fits, end, 0);
    at = g_op(C, O_ADD, U64, buf, g_cvt(C, U32, U64, off));
    g_store1(C, U32, RH_GLOBAL, at, 0, g_int(C, I32, 2 + nv * 2), 0);
    g_store1(C, U32, RH_GLOBAL, at, 4, g_int(C, I32, n->i), 0);
    for (i = 0; i < nv; i++) g_store1(C, U64, RH_GLOBAL, at, 8 + i * 8, v[i], 0);
    g_ins(C, I_ICONST, I32, res, 0, 0, 0)->u.i = 0;
    g_place(C, end);
    return res;
}

static int g_bitop(CC *C, Node *n, int a, int b) { /* popcount, clz and mul_hi for one lane */
    int k = n->label, t = ir_type(k), bits = ir_size(t) * 8, w = bits == 64 ? U64 : U32, d;
    if (n->i == -3) {
        if (bits >= 32) return g_op(C, I_MULHI, t, a, b);
        return g_ext(C, t, g_op(C, O_SHR, I32, g_op(C, O_MUL, I32, a, b), g_int(C, I32, bits)));
    }
    a = g_conv(C, a, k, ty_intof(k, 1));
    d = g_regs(C, I32, 1);
    g_ins(C, n->i == -1 ? I_POPC : I_CLZ, I32, d, a, 0, 0)->mt = (uint8_t)w;
    if (n->i == -2 && bits < 32) d = g_op(C, O_SUB, I32, d, g_int(C, I32, 32 - bits));
    return g_conv(C, d, INT, k);
}

static int g_builtin(CC *C, Node *n) {
    Node *a = n->a, *b = a ? a->next : NULL, *c = b ? b->next : NULL;
    int i, r, lanes, k, x, y, z;
    switch (n->sub) {
    case B_ELEM: {
        int arg[4], nargs = 0, step[4], on = du_on(C) && n->label >= HALF;
        Node *p, *an[4];
        lanes = a ? g_n(a->ty) : 1;
        for (p = a; p; p = p->next) { an[nargs] = p; step[nargs] = p->ty->kind == VEC; arg[nargs++] = gx(C, p); }
        k = g_t(n->ty);
        r = g_regs(C, k, lanes);
        for (i = 0; i < lanes; i++) {
            LV v[4];
            int j;
            if (on) { du_mark(C, DU_OFF, 0, 0, 0, 0); C->nodual++; }
            if (n->i < 0) x = g_bitop(C, n, arg[0] + i, nargs > 1 ? arg[1] + i : 0);
            else if (!n->sym) x = g_math(C, (int)n->i, ir_type(n->label), arg[0] + i, nargs > 1 ? arg[1] + i : 0, nargs > 2 ? arg[2] + i : 0);
            else {
                int out = -1;
                LV tmp = lv_mem(0, 0);
                memset(v, 0, sizeof v);
                for (j = 0; j < nargs; j++) {
                    v[j].isreg = 1;
                    v[j].r = arg[j] + (step[j] ? i : 0);
                    if (an[j]->ty->kind == PTR) { out = j; tmp = lv_slot(C, ty_elem(an[j]->ty->base)); v[j].r = tmp.r; } /* a second result */
                }
                x = g_inline(C, n->tok, n->sym, v, NULL);
                if (on) { C->nodual--; du_mark(C, DU_ON, 0, 0, 0, 0); on = 2; }
                if (out >= 0) {
                    Type *e = ty_plain(C, ty_elem(an[out]->ty->base));
                    LV d = lv_mem(arg[out], an[out]->ty->base->as);
                    d.off = i * ty_size(C, n->tok, e);
                    j = g_load(C, tmp, e);
                    if (on) { int w[4], is[4], q; for (q = 0; q < nargs; q++) { w[q] = q == out ? j : arg[q] + (step[q] ? i : 0); is[q] = q != out && ty_elem(an[q]->ty)->kind == n->label; } if (ty_elem(n->ty)->kind >= HALF) du_rules(C, n->tok, n->tok->id->s, 'd', n->label, x, w, is, nargs, x); if (e->kind >= HALF) du_rules(C, n->tok, n->tok->id->s, 'e', n->label, j, w, is, nargs, x); on = 3; }
                    g_store(C, d, e, j);
                }
            }
            if (on == 1) { C->nodual--; du_mark(C, DU_ON, 0, 0, 0, 0); }
            if (on && on < 3 && ty_elem(n->ty)->kind >= HALF) {
                int w[4], is[4], q;
                for (q = 0; q < nargs; q++) { w[q] = arg[q] + (step[q] ? i : 0); is[q] = ty_elem(an[q]->ty)->kind == n->label; }
                du_rules(C, n->tok, n->tok->id->s, 'd', n->label, x, w, is, nargs, x);
            }
            if (on) on = 1;
            if (n->post) { x = g_op(C, O_NEG, I32, x, 0); if (k == I64) x = g_cvt(C, I32, I64, x); }
            g_mov(C, k, r + i, x);
        }
        return r;
    }
    case B_DUAL:
        lanes = g_n(n->ty); k = g_t(n->ty);
        x = gx(C, a); y = b ? gx(C, b) : 0;
        r = g_regs(C, k, lanes);
        for (i = 0; i < lanes; i++) { du_mark(C, n->i ? DU_PART : DU_SEED, k, r + i, x + i, y ? y + i : 0); C->f->ins[C->f->nins - 1].u.i = n->label; }
        return r;
    case B_WI: {
        int isone = n->i == WI_GSIZE || n->i == WI_LSIZE || n->i == WI_NGROUPS;
        if (!a) return g_wi(C, (int)n->i, 0);
        if (a->op == N_ICONST) return a->i > 2 || a->i < 0 ? g_int(C, I64, isone) : g_wi(C, (int)n->i, (int)a->i);
        x = gx(C, a);
        r = g_int(C, I64, isone);
        for (i = 0; i < 3; i++) r = g_sel(C, I64, g_cmp(C, O_EQ, I32, x, g_int(C, I32, i)), g_wi(C, (int)n->i, i), r);
        return r;
    }
    case B_WAVE: {
        int w = (int)n->i, mt = w == W_BARRIER ? 0 : ir_type(n->ty->kind);
        Ins *p;
        C->waves = C->barrier = 1;
        x = a ? gx(C, a) : 0;
        if (w == W_BARRIER) { g_ins(C, I_WAVE, 0, 0, 0, 0, 0)->sub = W_BARRIER; return 0; }
        y = w == W_CAST ? gx(C, a->next) : 0;
        if (w == W_ALL || w == W_ANY) { x = g_cmp(C, O_NE, I32, x, g_int(C, I32, 0)); w = w == W_ALL ? W_MIN : W_MAX; }
        r = g_regs(C, mt, 1);
        p = g_ins(C, I_WAVE, ir_class(mt), r, x, y, 0);
        p->mt = (uint8_t)mt; p->sub = (uint8_t)w;
        return r;
    }
    case B_SUBGROUP: C->subgroups = 1; return g_int(C, I32, 0);
    case B_BARRIER: gx(C, a); g_barrier(C, a->op == N_ICONST ? a->i : 3); return 0;
    case B_FENCE: gx(C, a); g_ins(C, I_FENCE, 0, 0, 0, 0, 0)->u.i = a->op == N_ICONST ? a->i : 3; return 0;
    case B_ANY: case B_ALL:
        lanes = g_n(a->ty);
        k = ty_elem(a->ty)->kind;
        x = gx(C, a);
        for (r = x, i = 1; i < lanes; i++) r = g_op(C, n->sub == B_ANY ? O_OR : O_AND, ir_optype(k), r, x + i);
        y = ir_size(ir_type(k)) * 8 - 1; /* the highest bit counts */
        r = g_op(C, O_AND, I32, k >= LONG ? g_cvt(C, I64, I32, g_op(C, O_SHR, U64, r, g_int(C, I32, y))) : g_op(C, O_SHR, U32, r, g_int(C, I32, y)), g_int(C, I32, 1));
        return r;
    case B_VLOAD: case B_VLOADH: case B_VSTORE: case B_VSTOREH: {
        int st = n->sub == B_VSTORE || n->sub == B_VSTOREH, half = n->sub == B_VLOADH || n->sub == B_VSTOREH, call, v = 0, as, mt, vol;
        Type *ty = st ? a->ty : n->ty, *pt;
        if (st) { v = gx(C, a); a = b; b = c; }
        pt = b->ty->base;
        as = pt->as; vol = (pt->q & Q_VOLATILE) != 0;
        k = ty_elem(ty)->kind;
        call = half && st && (k != FLOAT || n->i != RND_RTE);
        mt = call ? U16 : half ? F16 : ir_type(pt->kind);
        lanes = g_n(ty);
        x = gx(C, a);
        y = gx(C, b);
        y = g_op(C, O_ADD, U64, y, g_op(C, O_MUL, U64, x, g_int(C, I64, n->label * ir_size(mt))));
        r = st ? 0 : g_regs(C, ir_type(k), lanes);
        for (i = 0; i < lanes; i++) {
            if (st) g_store1(C, mt, as, y, i * ir_size(mt), call ? g_scalarcall(C, n->tok, n->sym, v + i, g_int(C, I32, n->i), 0) : v + i, vol);
            else {
                z = g_load1(C, mt, as, y, i * ir_size(mt), vol);
                g_mov(C, ir_type(k), r + i, z);
            }
        }
        return r;
    }
    case B_ATOMIC: {
        int mt = ir_type(n->ty->kind), as = a->ty->base->as;
        x = gx(C, a);
        y = gx(C, b);
        z = c ? gx(C, c) : 0;
        if (mt == F32) return g_bits(C, F32, g_atomic(C, (int)n->i, U32, as, x, g_bits(C, I32, y), 0));
        return g_atomic(C, (int)n->i, mt, as, x, y, z);
    }
    case B_ATOMIC2: {
        int mt = ir_type(a->ty->base->kind), as = a->ty->base->as, m = mt == F32 ? U32 : mt == F64 ? U64 : mt, cpu = C->o->target == RH_CPU, order = n->hi && !cpu, op = (int)n->i;
        if (mt >= F32 && op != AT_XCHG && op < AT_AND) { /* on float numbers */
            int add = op == AT_ADD || op == AT_SUB, loop, old, was, now;
            x = gx(C, a); y = gx(C, b);
            if (order) g_ins(C, I_FENCE, 0, 0, 0, 0, 0)->u.i = 3;
            if (op == AT_SUB) { y = g_op(C, O_NEG, mt, y, 0); op = AT_ADD; }
            if ((as == RH_GLOBAL || cpu) && C->o->flatom & (add ? mt == F32 ? RH_FA_ADD32 : RH_FA_ADD64 : mt == F32 ? RH_FA_MINMAX32 : RH_FA_MINMAX64)) r = g_atomic(C, op, mt, as, x, y, 0);
            else { /* again and again, until nobody has changed it in between */
                int fold = add ? W_ADD : op == AT_MIN ? W_MIN : W_MAX, done = g_label(C), out = g_label(C), again, wait, lead, total, before, first, others, next;
#define JOINED(p, q) (add ? g_op(C, O_ADD, mt, p, q) : g_math(C, op == AT_MIN ? M_FMIN : M_FMAX, mt, p, q, 0))
#define ATTEMPT(number) do { g_mov(C, m, was, old); now = JOINED(g_bits(C, mt, was), number); g_mov(C, m, old, g_atomic(C, AT_CAS, m, as, x, was, g_bits(C, m, now))); } while (0)
                was = g_regs(C, m, 1); loop = g_label(C);
                old = g_regs(C, m, 1); r = g_regs(C, mt, 1);
                g_mov(C, m, old, g_load1(C, m, as, x, 0, 1));
                g_place(C, loop);
                ATTEMPT(y);
                if (as != RH_GLOBAL || !(C->o->flatom & RH_FA_TOGETHER)) { g_br(C, g_cmp(C, O_NE, m, old, was), loop, 1); g_mov(C, mt, r, g_bits(C, mt, was)); }
                else { /* those of a sub-group that failed at the same address bring their numbers together, and one of them goes on for all */
                    C->waves = C->barrier = 1;
                    g_br(C, g_cmp(C, O_EQ, m, old, was), done, 1);
                    lead = g_wave(C, W_MIN, U64, x);
                    others = g_cmp(C, O_NE, U64, x, lead); next = g_label(C);
                    g_br(C, others, next, 1);
                    total = g_wave(C, fold, mt, y); before = g_wave(C, fold + W_EXCLUSIVE, mt, y); first = g_wave(C, W_ELECT, I32, 0);
                    again = g_label(C); wait = g_label(C);
                    g_br(C, first, wait, 0);
                    g_place(C, again);
                    ATTEMPT(total);
                    g_br(C, g_cmp(C, O_NE, m, old, was), again, 1);
                    g_place(C, wait);
                    was = g_wave(C, W_MAX, m, g_sel(C, m, first, was, g_int(C, ir_class(m), 0)));
                    g_mov(C, mt, r, JOINED(g_bits(C, mt, was), before));
                    g_place(C, next); /* all meet here, in the loop: what follows a loop is done by those of all its rounds together */
                    g_br(C, others, loop, 1);
                    g_jmp(C, out);
                    g_place(C, done);
                    g_mov(C, mt, r, g_bits(C, mt, old));
                    g_place(C, out);
                }
#undef ATTEMPT
#undef JOINED
            }
            if (order) g_ins(C, I_FENCE, 0, 0, 0, 0, 0)->u.i = 3;
            return r;
        }
        x = gx(C, a);
        y = b ? gx(C, b) : 0;
        z = c ? gx(C, c) : 0;
        if (op != AT_CMPXCHG && y && mt >= F32) y = g_bits(C, m, y);
        if (order) g_ins(C, I_FENCE, 0, 0, 0, 0, 0)->u.i = 3;
        if (op == AT_LOAD) { r = cpu ? g_load1(C, m, as, x, 0, 1) : g_atomic(C, AT_OR, m, as, x, g_int(C, ir_class(m), 0), 0); if (mt >= F32) r = g_bits(C, mt, r); }
        else if (op == AT_STORE) { r = 0; if (as == RH_PRIVATE || (cpu && !n->hi)) g_store1(C, m, as, x, 0, y, 1); else g_atomic(C, AT_XCHG, m, as, x, y, 0); }
        else if (op == AT_CMPXCHG) { /* what was there goes to *b, if that is not what is there already */
            int was = g_load1(C, m, b->ty->base->as, y, 0, 0), old, end = g_label(C);
            old = g_atomic(C, AT_CAS, m, as, x, was, mt >= F32 ? g_bits(C, m, z) : z);
            r = g_cmp(C, O_EQ, m, old, was);
            g_br(C, r, end, 1);
            g_store1(C, m, b->ty->base->as, y, 0, old, 0);
            g_place(C, end);
        } else { r = g_atomic(C, op, m, as, x, y, 0); if (mt >= F32) r = g_bits(C, mt, r); }
        if (order) g_ins(C, I_FENCE, 0, 0, 0, 0, 0)->u.i = 3;
        return r;
    }
    case B_COPY: case B_SCOPY: { /* done by the first work-item; waiting for the event is a barrier */
        Node *cnt = c, *stride = n->sub == B_SCOPY ? c->next : NULL;
        int dst = gx(C, a), src = gx(C, b), num = gx(C, cnt), s = stride ? gx(C, stride) : 0, sz = g_int(C, I64, n->i), idx = g_regs(C, I64, 1);
        int end = g_label(C), loop = g_label(C), id, ds = sz, ss = sz;
        LV d, q;
        if (stride) { /* the stride belongs to the global side */
            if (a->ty->base->as == RH_GLOBAL) ds = g_op(C, O_MUL, U64, s, sz); else ss = g_op(C, O_MUL, U64, s, sz);
        }
        id = g_op(C, O_OR, I64, g_op(C, O_OR, I64, g_ctx(C, CX_LID), g_ctx(C, CX_LID + 1)), g_ctx(C, CX_LID + 2));
        g_br(C, g_cmp(C, O_NE, I64, id, g_int(C, I64, 0)), end, 1);
        g_ins(C, I_ICONST, I64, idx, 0, 0, 0)->u.i = 0;
        g_place(C, loop);
        g_br(C, g_cmp(C, O_GE, U64, idx, num), end, 1);
        d = lv_mem(g_op(C, O_ADD, U64, dst, g_op(C, O_MUL, U64, idx, ds)), a->ty->base->as);
        q = lv_mem(g_op(C, O_ADD, U64, src, g_op(C, O_MUL, U64, idx, ss)), b->ty->base->as);
        g_copy(C, d, q, n->i, n->label);
        g_ins(C, O_ADD, I64, idx, idx, g_int(C, I64, 1), 0)->mt = I64;
        g_jmp(C, loop);
        g_place(C, end);
        return g_int(C, I64, 1);
    }
    case B_WAIT: gx(C, a); gx(C, b); g_barrier(C, 3); return 0;
    case B_PREFETCH: gx(C, a); gx(C, b); return 0;
    case B_PRINTF: return g_printf(C, n);
    case B_SHUFFLE: case B_SHUFFLE2: {
        int two = n->sub == B_SHUFFLE2, m, mk, src = g_n(a->ty), mt = ir_type(a->ty->base->kind);
        Node *mask = two ? c : b;
        Type *arr = ty_new(C, ARRAY, a->ty->base);
        LV t;
        if (src == 3) src = 4;
        arr->len = src * 2;
        t = lv_slot(C, arr);
        x = gx(C, a);
        for (i = 0; i < g_n(a->ty); i++) g_store1(C, mt, 0, t.r, i * ir_size(mt), x + i, 0);
        if (two) { x = gx(C, b); for (i = 0; i < g_n(b->ty); i++) g_store1(C, mt, 0, t.r, (src + i) * ir_size(mt), x + i, 0); }
        m = gx(C, mask);
        mk = mask->ty->base->kind;
        lanes = g_n(n->ty);
        r = g_regs(C, mt, lanes);
        for (i = 0; i < lanes; i++) {
            y = g_op(C, O_AND, I64, g_conv(C, m + i, mk, LONG), g_int(C, I64, src * (two ? 2 : 1) - 1));
            y = g_op(C, O_ADD, U64, t.r, g_op(C, O_MUL, U64, y, g_int(C, I64, ir_size(mt))));
            g_mov(C, mt, r + i, g_load1(C, mt, 0, y, 0, 0));
        }
        return r;
    }
    }
    cc_error(C, n->tok, "this function is not supported");
    return 0;
}

/* GPUs calculate x * y + z in one step, and OpenCL C allows that unless the
   program says FP_CONTRACT OFF. Is n a product that can be used so? */
static int g_canfuse(CC *C, int op, Node *n, Type *ty) {
    int k = ty_elem(ty)->kind;
    return (C->o->target == RH_GPU || C->o->simd) && !C->nofuse && !C->nocontract && (op == O_ADD || op == O_SUB) && (k == FLOAT || k == DOUBLE)
        && n->op == N_BIN && n->sub == O_MUL && g_n(n->ty) == g_n(ty) && ty_elem(n->ty)->kind == k && ty_same(n->a->ty, n->b->ty, 0);
}
static int g_fused(CC *C, Type *ty, int x, int y, int z, int negx, int negz) { /* +-x * y +- z */
    int n = g_n(ty), t = g_t(ty), r = g_regs(C, t, n), i;
    for (i = 0; i < n; i++) g_mov(C, t, r + i, g_math(C, M_FMA, t, negx ? g_op(C, O_NEG, t, x + i, 0) : x + i, y + i, negz ? g_op(C, O_NEG, t, z + i, 0) : z + i));
    return r;
}

static int gx(CC *C, Node *n) { /* the value of n: its first register */
    int a, b, r, i, lanes, k, t;
    LV l;
    if ((n->ty->kind == STRUCT && n->op != N_CALL) || (n->ty->kind == ARRAY && (n->op == N_ASSIGN || n->op == N_ZERO))) { l = g_struct(C, n); return g_addr(C, l, 0); }
    switch (n->op) {
    case N_ICONST:
        if (!ty_is128(n->ty)) return g_int(C, ir_type(n->ty->kind), n->i);
        r = g_regs(C, I64, 2);
        g_ins(C, I_ICONST, I64, r, 0, 0, 0)->u.i = n->i;
        g_ins(C, I_ICONST, I64, r + 1, 0, 0, 0)->u.i = n->hi;
        return r;
    case N_FCONST: return n->ty->kind == LDBL ? g_ldbl(C, n->f) : g_flo(C, ir_type(n->ty->kind), (double)n->f);
    case N_CPLX:
        a = gx(C, n->a);
        b = gx(C, n->b);
        t = g_t(n->ty);
        r = g_regs(C, t, 2);
        g_mov(C, t, r, a);
        g_mov(C, t, r + 1, b);
        return r;
    case N_ATOMIC: return g_hostatomic(C, n);
    case N_CONSTP: r = g_regs(C, I32, 1); g_ins(C, I_ICONST, I32, r, 0, 0, 0); return r; /* __builtin_constant_p of something that is none here */
    case N_LABADDR: r = g_regs(C, U64, 1); i = ph_label(C, n) - 1; C->glob[i].used = 1; g_ins(C, I_GLOBAL, I64, r, 0, 0, 0)->u.i = i; return r;
    case N_FRAMEADDR: r = g_regs(C, U64, 1); g_ins(C, I_FADDR, I64, r, 0, 0, 0)->u.i = n->i; return r;
    case N_ALLOCA:
        a = gx(C, n->a);
        r = g_regs(C, U64, 1);
        g_ins(C, I_ALLOCA, I64, r, g_op(C, O_AND, U64, g_op(C, O_ADD, U64, a, g_int(C, I64, 15)), g_int(C, I64, -16)), 0, 0);
        return r;
    case N_VAR: case N_DEREF: case N_MEMBER: case N_COMPLIT: case N_SWZ: case N_STR:
        l = g_lval(C, n);
        if (n->ty->kind == ARRAY) return 0;
        return g_load(C, l, n->ty);
    case N_DECAY: return g_addr(C, nd_islval(n->a) ? g_lval(C, n->a) : g_struct(C, n->a), 0);
    case N_ADDR: l = g_lval(C, n->a); return g_addr(C, l, l.swz ? ir_size(g_t(n->a->ty)) : 0);
    case N_FUNC: return g_funcaddr(C, n->sym);
    case N_VASTART: g_vastart(C, n); return 0;
    case N_VAARG: l = g_vaarg(C, n); return g_load(C, l, n->ty);
    case N_BLOCK: g_stmt(C, n->a); return n->b ? gx(C, n->b) : 0;
    case N_TRAP: g_ins(C, I_TRAP, 0, 0, 0, 0, 0); return 0;
    case G_OBJ: l = gc_obj(C, n); return n->ty->kind == ARRAY ? 0 : g_load(C, l, n->ty);
    case G_CLEAN: return gc_clean(C, n, NULL);
    case G_VARIANT: return gx(C, C->basevar ? n->b : n->a);
    case G_GUARD: gc_guard(C, n); return 0;
    case G_THROW: gx(C, n->a); g_ins(C, I_TRAP, 0, 0, 0, 0, 0); return 0;
    case N_CAST: a = gx(C, n->a); if (n->a->ty->kind == CPLX && n->ty->kind != VOID) return g_cplxconv(C, a, n->a->ty, n->ty); return n->ty->kind == VOID ? 0 : g_conv(C, a, n->a->ty->kind, n->ty->kind);
    case N_CONVERT:
        a = gx(C, n->a);
        lanes = g_n(n->ty);
        t = g_t(n->ty);
        r = g_regs(C, t, lanes);
        for (i = 0; i < lanes; i++) g_mov(C, t, r + i, g_convert(C, n->tok, a + i, ty_elem(n->a->ty)->kind, ty_elem(n->ty)->kind, n->sat, n->rnd));
        return r;
    case N_BITS: if (n->ty->kind >= LDBL || n->a->ty->kind >= LDBL) {
        a = gx(C, n->a);
        l = lv_mem(g_x87tmp(C), RH_PRIVATE);
        g_store(C, l, n->a->ty, a);
        return g_load(C, l, n->ty);
    }
    {
        int from = g_t(n->a->ty), src = g_n(n->a->ty);
        a = gx(C, n->a);
        lanes = g_n(n->ty);
        t = g_t(n->ty);
        if (ir_size(from) == ir_size(t)) {
            r = g_regs(C, t, lanes);
            for (i = 0; i < lanes; i++) {
                if (i >= src) { if (t >= F32) g_ins(C, I_FCONST, ir_class(t), r + i, 0, 0, 0); else g_ins(C, I_ICONST, ir_class(t), r + i, 0, 0, 0); } /* vec3 to vec4 */
                else if (from == F16 || t == F16) g_mov(C, t, r + i, from == t ? a + i : t == F16 ? g_h2f(C, g_ext(C, U16, a + i)) : g_ext(C, t, g_f2h(C, a + i)));
                else g_mov(C, t, r + i, ir_class(from) != ir_class(t) ? g_bits(C, t, a + i) : g_ext(C, t, a + i));
            }
            return r;
        }
        l = lv_mem(g_slotaddr(C, g_slot(C, ty_size(C, n->tok, n->ty), 8)), RH_PRIVATE);
        g_store(C, l, n->a->ty, a);
        return g_load(C, l, n->ty);
    }
    case N_SPLAT:
        a = gx(C, n->a);
        t = ir_type(n->ty->base->kind);
        r = g_regs(C, t, (int)n->ty->len);
        for (i = 0; i < n->ty->len; i++) g_mov(C, t, r + i, a);
        return r;
    case N_VECLIT: {
        Node *p;
        int v[64], j = 0;
        t = ir_type(n->ty->base->kind);
        for (p = n->a; p; p = p->next) { a = gx(C, p); for (i = 0; i < g_n(p->ty); i++) v[j++] = a + i; }
        r = g_regs(C, t, j);
        for (i = 0; i < j; i++) g_mov(C, t, r + i, v[i]);
        return r;
    }
    case N_BIN:
        if (g_canfuse(C, n->sub, n->a, n->ty)) { int x = gx(C, n->a->a), y = gx(C, n->a->b); return g_fused(C, n->ty, x, y, gx(C, n->b), 0, n->sub == O_SUB); }
        a = gx(C, n->a);
        if (n->a->op == N_VAR && n->a->ty->kind != LDBL) { /* the right side may change the variable */
            t = g_t(n->a->ty);
            if (n->b->op == N_CALL || n->b->op == N_ASSIGN || n->b->op == N_ASGOP || n->b->op == N_INCDEC) { r = g_regs(C, t, g_n(n->a->ty)); for (i = 0; i < g_n(n->a->ty); i++) g_mov(C, t, r + i, a + i); a = r; }
        }
        if (g_canfuse(C, n->sub, n->b, n->ty)) { int x = gx(C, n->b->a), y = gx(C, n->b->b); return g_fused(C, n->ty, x, y, a, n->sub == O_SUB, 0); }
        b = gx(C, n->b);
        return g_binary(C, n->sub, n->a->ty, a, n->b->ty, b);
    case N_UN:
        a = gx(C, n->a);
        if (n->ty->kind >= LDBL) return g_wideun(C, n->sub, n->ty, a);
        lanes = g_n(n->ty);
        k = ty_elem(n->ty)->kind;
        t = ir_type(k);
        r = g_regs(C, t, lanes);
        for (i = 0; i < lanes; i++) g_mov(C, t, r + i, g_ext(C, t, g_op(C, n->sub, ir_optype(k), a + i, 0)));
        return r;
    case N_LNOT: case N_LAND: case N_LOR: {
        int f = g_label(C);
        r = g_regs(C, I32, 1);
        if (n->op == N_LNOT) { a = gx(C, n->a); return g_cmp(C, O_EQ, I32, a, g_int(C, I32, 0)); }
        if (g_both(C, n)) { a = g_truth(C, n->a); return g_op(C, n->op == N_LAND ? O_AND : O_OR, I32, a, g_truth(C, n->b)); }
        g_ins(C, I_ICONST, I32, r, 0, 0, 0)->u.i = 0;
        g_branch(C, n, f, 0);
        g_ins(C, I_ICONST, I32, r, 0, 0, 0)->u.i = 1;
        g_place(C, f);
        return r;
    }
    case N_COND: {
        int f = g_label(C), e = g_label(C);
        lanes = g_n(n->ty);
        k = ty_elem(n->ty)->kind;
        t = ir_type(k);
        if (n->c->ty->kind == VEC) {
            int c = gx(C, n->c), ct = ir_optype(n->c->ty->base->kind), z;
            int neg = ir_size(ir_type(n->c->ty->base->kind)) * 8 - 1;
            a = gx(C, n->a);
            b = gx(C, n->b);
            r = g_regs(C, t, lanes);
            z = g_int(C, ct, (int64_t)((uint64_t)1 << neg));
            for (i = 0; i < lanes; i++) g_mov(C, t, r + i, g_sel(C, t, g_cmp(C, O_NE, ct, g_op(C, O_AND, ct, c + i, z), g_int(C, ct, 0)), a + i, b + i));
            return r;
        }
        {
            int cost = 8;
            if (k != VOID && k != STRUCT && g_cheap(C, n->a, &cost) && g_cheap(C, n->b, &cost)) {
                int c = g_truth(C, n->c);
                a = gx(C, n->a);
                return g_sel(C, t, c, a, gx(C, n->b));
            }
        }
        r = k == VOID ? 0 : g_regs(C, t, lanes);
        g_branch(C, n->c, f, 0);
        C->cond++;
        a = gx(C, n->a);
        if (r) for (i = 0; i < lanes; i++) g_mov(C, t, r + i, a + i);
        g_jmp(C, e);
        g_place(C, f);
        b = gx(C, n->b);
        if (r) for (i = 0; i < lanes; i++) g_mov(C, t, r + i, b + i);
        C->cond--;
        g_place(C, e);
        return r;
    }
    case N_ASSIGN:
        b = gx(C, n->b);
        l = g_lval(C, n->a);
        g_store(C, l, n->ty, b);
        return l.bits ? g_load(C, l, n->ty) : b;
    case N_ASGOP: {
        Type *ct = n->cty;
        if (ty_same(ct, n->ty, 0) && g_canfuse(C, n->sub, n->b, ct)) {
            int x = gx(C, n->b->a), y = gx(C, n->b->b);
            l = g_lval(C, n->a);
            r = g_fused(C, ct, x, y, g_load(C, l, n->ty), n->sub == O_SUB, 0);
            g_store(C, l, n->ty, r);
            return r;
        }
        b = gx(C, n->b);
        l = g_lval(C, n->a);
        a = g_load(C, l, n->ty);
        if (n->ty->kind == PTR) r = g_op(C, O_ADD, U64, a, g_op(C, O_MUL, U64, b, g_int(C, I64, n->i)));
        else {
            if (n->ty->kind != VEC) a = g_conv(C, a, n->ty->kind, ct->kind);
            r = g_binary(C, n->sub, ct, a, n->b->ty, b);
            if (n->ty->kind != VEC) r = g_conv(C, r, ct->kind, n->ty->kind);
        }
        g_store(C, l, n->ty, r);
        return l.bits ? g_load(C, l, n->ty) : r;
    }
    case N_INCDEC: { /* after the value is taken */
        int one, v;
        l = g_lval(C, n->a);
        lanes = g_n(n->ty);
        k = ty_elem(n->ty)->kind;
        t = ir_type(k);
        a = g_load(C, l, n->ty);
        r = g_regs(C, t, lanes);
        for (i = 0; i < lanes; i++) g_mov(C, t, r + i, a + i);
        if (n->ty->kind >= LDBL) { /* one more, as this type has it */
            Node o;
            if (n->ty->kind == CPLX) { o = *nd_cplx(C, n->tok, n->ty->base, nd_cast(C, n->tok, nd_int(C, n->tok, C->base[INT], 1), n->ty->base), nd_cast(C, n->tok, nd_int(C, n->tok, C->base[INT], 0), n->ty->base)); }
            else o = *nd_cast(C, n->tok, nd_int(C, n->tok, C->base[INT], 1), n->ty);
            g_store(C, l, n->ty, g_widebin(C, n->sub, n->ty, r, gx(C, &o)));
            return r;
        }
        v = g_regs(C, t, lanes);
        one = t >= F32 ? g_flo(C, t, 1) : g_int(C, t, n->i);
        for (i = 0; i < lanes; i++) g_mov(C, t, v + i, g_ext(C, t, g_op(C, n->sub, ir_optype(k), r + i, one)));
        g_store(C, l, n->ty, v);
        return r;
    }
    case N_COMMA: gx(C, n->a); return gx(C, n->b);
    case N_PADD:
        a = gx(C, n->a);
        if (n->b->op == N_ICONST) return n->b->i ? g_op(C, O_ADD, U64, a, g_int(C, I64, n->b->i * n->i)) : a;
        if (n->a->op == N_VAR && n->a->sym->reg) { r = g_regs(C, I64, 1); g_mov(C, I64, r, a); a = r; }
        b = gx(C, n->b);
        return g_op(C, O_ADD, U64, a, g_op(C, O_MUL, U64, b, g_int(C, I64, n->i)));
    case N_PDIFF: a = gx(C, n->a); b = gx(C, n->b); r = g_op(C, O_SUB, I64, a, b); return n->i > 1 ? g_op(C, O_DIV, I64, r, g_int(C, I64, n->i)) : r;
    case N_CALL: return g_call(C, n);
    case N_BUILTIN: return g_builtin(C, n);
    }
    cc_error(C, n->tok, "this expression is not supported");
    return 0;
}

/* ---- statements ---- */

static void g_setsp(CC *C, Sym *vla) { /* gives back the memory of arrays of variable size that no longer exist */
    if (C->hasvla) g_ins(C, I_SETSP, 0, 0, vla ? vla->reg : 0, 0, 0);
}

static void g_stmt(CC *C, Node *n) {
    int brk = C->brk, cont = C->cont, top, l;
    struct Eh *be = C->brkeh, *ce = C->conteh;
    for (; n; n = n->next) {
    if (C->debug && n->op != S_BLOCK && n->op != S_CASE && n->op != S_LABEL) dw_at(C, n->tok);
    switch (n->op) {
    case S_EXPR: if (n->a->ty->kind == STRUCT) g_struct(C, n->a); else gx(C, n->a); break;
    case S_BLOCK: {
        int up = n->sub ? dw_open(C) : -1;
        if (C->cx) {
            struct Eh *e = C->eh, *re = C->reteh;
            int lab = C->retlab;
            if ((n->label == 1 && C->basevar) || (n->label == 2 && !C->basevar)) { if (up >= 0) dw_close(C, up); break; } /* only for complete objects, or for base classes */
            if (n->label == 3) { C->retlab = g_label(C); C->reteh = e; } /* the body of a destructor */
            g_stmt(C, n->a);
            gc_pop(C, e);
            if (n->label == 3) { g_place(C, C->retlab); C->retlab = lab; C->reteh = re; }
        } else g_stmt(C, n->a);
        if (n->post) g_setsp(C, n->vla);
        if (up >= 0) dw_close(C, up);
        break;
    }
    case G_TRY: gc_try(C, n); break;
    case S_ASM: g_asm(C, n); break;
    case S_DECL: if (C->cx) { gc_decl(C, n); break; } g_var(C, n->sym); if (n->sym->hasinit) g_init(C, n->sym); break;
    case S_IF:
        l = g_label(C);
        g_branch(C, n->a, l, 0);
        g_stmt(C, n->b);
        if (n->c) { int e = g_label(C); g_jmp(C, e); g_place(C, l); g_stmt(C, n->c); l = e; }
        g_place(C, l);
        break;
    case S_LOOP: {
        int up = n->d ? dw_open(C) : -1;
        g_stmt(C, n->d);
        top = g_label(C);
        C->brk = g_label(C);
        C->cont = g_label(C);
        C->brkeh = C->conteh = C->eh;
        if (n->a && !n->post) g_branch(C, n->a, C->brk, 0);
        g_place(C, top);
        g_stmt(C, n->b);
        g_place(C, C->cont);
        g_setsp(C, n->vla);
        if (C->debug) dw_at(C, n->c && n->c->tok ? n->c->tok : n->tok);
        if (n->c) { if (n->c->ty->kind == STRUCT) g_struct(C, n->c); else gx(C, n->c); }
        if (n->a) g_branch(C, n->a, top, 1); else g_jmp(C, top);
        g_place(C, C->brk);
        g_setsp(C, n->vla);
        C->brk = brk; C->cont = cont; C->brkeh = be; C->conteh = ce;
        if (up >= 0) dw_close(C, up);
        break;
    }
    case S_SWITCH: {
        Node *p;
        int v = gx(C, n->a), t = ir_type(n->a->ty->kind);
        C->brk = g_label(C);
        C->brkeh = C->eh;
        if (n->d) n->d->label = g_label(C);
        if (C->host) { g_switch(C, n, v, t); }
        else {
            for (p = n->c; p; p = p->b) { p->label = g_label(C); g_br(C, g_cmp(C, O_EQ, t, v, g_int(C, t, p->i)), p->label, 1); }
            g_jmp(C, n->d ? n->d->label : C->brk);
        }
        g_stmt(C, n->b);
        g_place(C, C->brk);
        g_setsp(C, n->vla);
        C->brk = brk; C->brkeh = be;
        break;
    }
    case S_CASE: g_place(C, n->label); g_stmt(C, n->a); break;
    case S_BREAK: gc_leave(C, C->brkeh); g_jmp(C, C->brk); break;
    case S_CONTINUE: gc_leave(C, C->conteh); g_jmp(C, C->cont); break;
    case S_GOTO: if (n->a) { g_ins(C, I_IJMP, 0, 0, gx(C, n->a), 0, 0); break; } if (C->cx) gc_goto(C, n); g_jmp(C, n->sym->reg); break;
    case S_LABEL: g_place(C, n->sym->reg); g_setsp(C, n->vla); g_stmt(C, n->a); break;
    case S_RETURN:
        if (n->a) {
            if (C->retty->kind == STRUCT) g_copy(C, lv_mem(C->retreg, 0), g_struct(C, n->a), ty_size(C, n->tok, C->retty), ty_align(C, n->tok, C->retty));
            else {
                int v = gx(C, n->a), i, t;
                if (C->retty->kind != VOID) { t = g_t(C->retty); for (i = 0; i < g_n(C->retty); i++) g_mov(C, t, C->retreg + i, v + i); }
            }
        }
        gc_leave(C, C->reteh);
        g_jmp(C, C->retlab);
        break;
    }
    }
}

/* ---- kernels ---- */

static void g_kernel(CC *C, Sym *fn) {
    rh_Kernel *K;
    Func *f = cc_alloc(C, sizeof *f);
    Sym *p, *l;
    int off = 0, i;
    int64_t priv = 0;
    GROW(C->kern, C->nkern, C->ckern);
    K = &C->kern[C->nkern++];
    memset(K, 0, sizeof *K);
    GROW(C->fnv, C->nfn, C->cfn);
    K->fn = C->nfn;
    C->fnv[C->nfn++] = f;
    C->f = f;
    f->name = K->name = fn->name->s;
    f->nreg = 0;
    g_regs(C, I32, 1);
    K->attrs = fn->attrs ? fn->attrs : "";
    memcpy(K->reqd, fn->reqd, sizeof K->reqd);
    memcpy(K->hint, fn->hint, sizeof K->hint);
    C->localsize = C->barrier = C->printfs = C->groupmem = C->subgroups = C->waves = 0;
    for (p = fn->params; p; p = p->next) K->nparam++;
    K->param = cc_alloc(C, (size_t)(K->nparam + 1) * sizeof *K->param);
    fn->busy = 1;
    for (i = 0, p = fn->params; p; p = p->next, i++) {
        rh_Param *q = &K->param[i];
        Type *ty = p->ty;
        LV d;
        q->name = p->name->s;
        q->size = (int)ty_size(C, p->tok, ty);
        off = (int)ALIGN(off, ty_align(C, p->tok, ty));
        q->off = off;
        off += q->size;
        q->isrestrict = (ty->q & Q_RESTRICT) != 0;
        if (ty->kind == PTR) {
            Type *b = ty_plain(C, ty->base);
            q->isptr = 1;
            q->as = ty->base->as;
            q->isconst = (ty->base->q & Q_CONST) != 0;
            q->isvolatile = (ty->base->q & Q_VOLATILE) != 0;
            q->type = ty_str(C, ty_ptr(C, b));
            if (ty_isimage(ty)) { q->image = bi_image(ty) + 1; q->access = p->access == K_write_only ? 2 : p->access == K_read_write ? 3 : 1; q->type = ty_str(C, ty); q->isconst = 0; }
        } else { q->type = ty_str(C, ty_plain(C, ty)); q->sampler = ty->kind == UINT && ty->rec; }
        g_var(C, p);
        d = g_symlv(C, p, p->tok);
        { /* read the argument; local pointers arrive as offsets */
            int64_t at = q->off;
            int mt, n, j, r;
            if (ty->kind == STRUCT) {
                int w = ty_align(C, p->tok, ty) >= 8 ? 8 : ty_align(C, p->tok, ty), sz = q->size;
                static const uint8_t m[] = {0, U8, U16, 0, U32, 0, 0, 0, U64};
                for (j = 0; j < sz; j += w) {
                    while (j + w > sz) w /= 2;
                    r = g_regs(C, m[w], 1);
                    { Ins *x = g_ins(C, I_ARG, ir_class(m[w]), r, 0, 0, 0); x->mt = m[w]; x->u.i = at + j; }
                    g_store1(C, m[w], 0, d.r, j, r, 0);
                }
                continue;
            }
            mt = g_t(ty);
            n = g_n(ty);
            r = g_regs(C, mt, n);
            for (j = 0; j < n; j++) {
                int half = mt == F16, to = half ? g_regs(C, I32, 1) : r + j;
                Ins *x = g_ins(C, I_ARG, half ? I32 : ir_class(mt), to, 0, 0, 0);
                x->mt = (uint8_t)(half ? U16 : mt); x->u.i = at + j * ir_size(mt);
                if (half) g_ins(C, I_H2F, F32, r + j, to, 0, 0);
            }
            if (q->isptr && q->as == RH_LOCAL) {
                int base = g_regs(C, U64, 1);
                g_ins(C, I_LOCAL, I64, base, 0, 0, 0);
                r = g_op(C, O_ADD, U64, base, r);
            }
            g_store(C, d, ty, r);
        }
    }
    C->hidden = ALIGN(off, 8);
    for (l = fn->labels; l; l = l->next) l->reg = g_label(C);
    C->retty = C->base[VOID];
    C->retlab = g_label(C);
    C->retreg = 0;
    g_stmt(C, fn->body);
    g_place(C, C->retlab);
    g_ins(C, I_RET, 0, 0, 0, 0, 0);
    fn->busy = 0;
    if (C->dual) du_kernel(C, f);
    K->argsize = ALIGN(off, 8);
    K->localsize = ALIGN(C->localsize, 16);
    K->barrier = C->barrier;
    K->subgroups = C->subgroups;
    K->waves = C->waves;
    K->uses_printf = C->printfs;
    for (i = 0; i < f->nslot; i++) priv = ALIGN(priv, f->slot[i].align) + f->slot[i].size;
    K->privsize = (int)priv;
    K->nreg = f->nreg;
}
