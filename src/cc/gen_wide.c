/* Values of host programs that need more than one register, or none that an instruction can name:
   __int128 is two registers, the lower half first; _Complex is two values of its base type;
   a long double is the address of 16 bytes in the frame that never change once they are written. */

static int g_x87tmp(CC *C) { return g_slotaddr(C, g_slot(C, 16, 16)); }
static Ins *g_x87(CC *C, int op, int from, int to, int d, int a, int b, int c) {
    Ins *i = g_ins(C, I_X87, to, d, a, b, c);
    i->mt = (uint8_t)from; i->sub = (uint8_t)op;
    return i;
}
static int g_x87bin(CC *C, int op, int a, int b) { /* op: also O_NEG, O_NOT (the magnitude) and O_REM (the root) of a */
    int r;
    if (ISCMP(op)) { r = g_regs(C, I32, 1); g_x87(C, op, F80, I32, r, a, b, 0); return r; }
    r = g_x87tmp(C);
    g_x87(C, op, F80, F80, 0, a, b, r);
    return r;
}
static int g_ldbl(CC *C, long double v) {
    Global *g;
    int i, d;
    char s[16] = {0};
    memcpy(s, &v, 10);
    i = h_pool(C, s, 16);
    g = &C->glob[i];
    g->used = 1;
    d = g_regs(C, U64, 1);
    g_ins(C, I_GLOBAL, I64, d, 0, 0, 0)->u.i = i;
    return d;
}

static int g_wideconv(CC *C, int r, int from, int to) { /* kinds, one of them LDBL, INT128 or UINT128 */
    int d, t, f;
    if (from == to || (from >= INT128 && to >= INT128)) return r;
    if (from >= INT128) { /* to floating-point numbers: a function in host_lib.c */
        if (to == BOOL) return g_cmp(C, O_NE, U64, g_op(C, O_OR, I64, r, r + 1), g_int(C, I64, 0));
        return g_conv(C, r, ULONG, to);
    }
    if (to >= INT128) {
        d = g_regs(C, I64, 2);
        g_mov(C, I64, d, g_conv(C, r, from, ty_isuns(from) ? ULONG : LONG));
        if (ty_isuns(from)) g_ins(C, I_ICONST, I64, d + 1, 0, 0, 0); else g_mov(C, I64, d + 1, g_op(C, O_SHR, I64, d, g_int(C, I32, 63)));
        return d;
    }
    if (from == LDBL) {
        if (to == BOOL) return g_x87bin(C, O_NE, r, g_ldbl(C, 0));
        t = ir_type(to);
        f = t >= F32 ? t : t == U32 || t >= I64 ? I64 : I32;
        d = g_regs(C, f, 1);
        g_x87(C, I_CVT, F80, f, d, r, 0, 0);
        return t >= F32 || t >= I64 ? d : t == U32 ? g_cvt(C, I64, I32, d) : g_ext(C, t, d);
    }
    f = ir_type(from);
    if (f == U32) { r = g_cvt(C, U32, I64, r); f = I64; } else if (f < I32) f = I32; else if (f == U64) f = I64;
    d = g_x87tmp(C);
    g_x87(C, I_CVT, f, F80, 0, r, 0, d);
    return d;
}

static int g_128(CC *C, int op, int kind, int a, int b) { /* a op b */
    int d, t;
    if (ISCMP(op)) {
        int u = kind == UINT128 ? U64 : I64, lt, eq;
        if (op == O_EQ || op == O_NE) return g_cmp(C, op, U64, g_op(C, O_OR, I64, g_op(C, O_XOR, I64, a, b), g_op(C, O_XOR, I64, a + 1, b + 1)), g_int(C, I64, 0));
        if (op == O_GT || op == O_LE) { t = a; a = b; b = t; } /* a < b, or not */
        eq = g_cmp(C, O_EQ, U64, a + 1, b + 1);
        lt = g_op(C, O_AND, I32, eq, g_cmp(C, O_LT, U64, a, b));
        lt = g_op(C, O_OR, I32, g_cmp(C, O_LT, u, a + 1, b + 1), lt);
        return op == O_GE || op == O_LE ? g_op(C, O_XOR, I32, lt, g_int(C, I32, 1)) : lt;
    }
    d = g_regs(C, I64, 2);
    switch (op) {
    case O_ADD:
        g_mov(C, I64, d, g_op(C, O_ADD, I64, a, b));
        t = g_cvt(C, U32, U64, g_cmp(C, O_LT, U64, d, a));
        g_mov(C, I64, d + 1, g_op(C, O_ADD, I64, g_op(C, O_ADD, I64, a + 1, b + 1), t));
        break;
    case O_SUB:
        t = g_cvt(C, U32, U64, g_cmp(C, O_LT, U64, a, b));
        g_mov(C, I64, d, g_op(C, O_SUB, I64, a, b));
        g_mov(C, I64, d + 1, g_op(C, O_SUB, I64, g_op(C, O_SUB, I64, a + 1, b + 1), t));
        break;
    case O_MUL:
        t = g_op(C, O_ADD, I64, g_op(C, O_MUL, I64, a, b + 1), g_op(C, O_MUL, I64, a + 1, b));
        g_mov(C, I64, d + 1, g_op(C, O_ADD, I64, g_op(C, I_MULHI, U64, a, b), t));
        g_mov(C, I64, d, g_op(C, O_MUL, I64, a, b));
        break;
    default: g_mov(C, I64, d, g_op(C, op, I64, a, b)); g_mov(C, I64, d + 1, g_op(C, op, I64, a + 1, b + 1));
    }
    return d;
}

static int g_widebin(CC *C, int op, Type *ty, int a, int b) { /* operands of type ty */
    int k = ty->kind, r, x, y;
    if (k == LDBL) return g_x87bin(C, op, a, b);
    if (ty_is128(ty)) return g_128(C, op, k, a, b);
    k = ty->base->kind; /* complex: the other operations are functions in host_lib.c */
    x = k == LDBL ? g_x87bin(C, op, a, b) : g_bin1(C, op, k, a, b);
    y = k == LDBL ? g_x87bin(C, op, a + 1, b + 1) : g_bin1(C, op, k, a + 1, b + 1);
    if (ISCMP(op)) return g_op(C, op == O_EQ ? O_AND : O_OR, I32, x, y);
    r = g_regs(C, g_t(ty), 2);
    g_mov(C, g_t(ty), r, x);
    g_mov(C, g_t(ty), r + 1, y);
    return r;
}

static int g_neg1(CC *C, int k, int a) { return k == LDBL ? g_x87bin(C, O_NEG, a, 0) : g_op(C, O_NEG, ir_type(k), a, 0); }
static int g_wideun(CC *C, int op, Type *ty, int a) {
    int r, k, z;
    if (ty->kind == LDBL) return g_x87bin(C, O_NEG, a, 0);
    r = g_regs(C, g_t(ty), 2);
    if (ty_is128(ty)) {
        if (op == O_NEG) { z = g_regs(C, I64, 2); g_ins(C, I_ICONST, I64, z, 0, 0, 0); g_ins(C, I_ICONST, I64, z + 1, 0, 0, 0); return g_128(C, O_SUB, INT128, z, a); }
        g_mov(C, I64, r, g_op(C, O_NOT, I64, a, 0));
        g_mov(C, I64, r + 1, g_op(C, O_NOT, I64, a + 1, 0));
        return r;
    }
    k = ty->base->kind;
    g_mov(C, g_t(ty), r, op == O_NEG ? g_neg1(C, k, a) : a);
    g_mov(C, g_t(ty), r + 1, g_neg1(C, k, a + 1));
    return r;
}

static int g_cplxconv(CC *C, int a, Type *from, Type *to) {
    int r, x, y;
    if (to->kind != CPLX) {
        if (to->kind == BOOL) { x = g_conv(C, a, from->base->kind, BOOL); return g_op(C, O_OR, I32, x, g_conv(C, a + 1, from->base->kind, BOOL)); }
        return g_conv(C, a, from->base->kind, to->kind);
    }
    x = g_conv(C, a, from->base->kind, to->base->kind);
    y = g_conv(C, a + 1, from->base->kind, to->base->kind);
    r = g_regs(C, g_t(to), 2);
    g_mov(C, g_t(to), r, x);
    g_mov(C, g_t(to), r + 1, y);
    return r;
}

/* ---- atomic operations ---- */

static int g_hostatomic(CC *C, Node *n) { /* a: the address; b, c: operands; returns the old value, or the new one if post is set */
    int mt = ir_type(n->ty->kind), it = mt == F32 ? U32 : mt == F64 ? U64 : mt, a = n->a ? gx(C, n->a) : 0, b = n->b ? gx(C, n->b) : 0, c, d;
    if (!n->a) { g_ins(C, I_FENCE, 0, 0, 0, 0, 0)->u.i = n->i; return 0; }
    if (n->label) { /* any operation, repeated until nobody else has changed the value meanwhile */
        int cur = g_regs(C, it, 1), was = g_regs(C, it, 1), loop = g_label(C), old;
        g_mov(C, it, cur, g_load1(C, it, 0, a, 0, 1));
        g_place(C, loop);
        g_mov(C, it, was, cur);
        old = mt != it ? g_bits(C, mt, was) : was;
        if (n->ty->kind == PTR) d = g_op(C, O_ADD, U64, old, g_op(C, O_MUL, U64, b, g_int(C, I64, n->i)));
        else d = g_conv(C, g_binary(C, n->label - 1, n->cty, g_conv(C, old, n->ty->kind, n->cty->kind), n->b->ty, b), n->cty->kind, n->ty->kind);
        c = g_atomic(C, AT_CAS, it, 0, a, was, mt != it ? g_bits(C, it, d) : d);
        g_mov(C, it, cur, c);
        g_br(C, g_cmp(C, O_NE, ir_class(it) == I64 ? U64 : U32, c, was), loop, 1);
        return n->post ? d : old;
    }
    c = n->c ? gx(C, n->c) : 0;
    if (mt != it) { b = g_bits(C, it, b); if (c) c = g_bits(C, it, c); }
    d = g_atomic(C, n->sub, it, 0, a, b, c);
    return mt != it ? g_bits(C, mt, d) : d;
}
