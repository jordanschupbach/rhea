/* Types, constants and the construction of checked expressions. */

static Node *ph_tounion(CC *C, Tok *t, Type *ty, Node *a);
static Node *ph_asgop(CC *C, Tok *t, int op, Node *a, Node *b);
static Node *ph_once(CC *C, Node *v, Node **again);
static Node *nd_bin(CC *C, Tok *t, int op, Node *a, Node *b);
static Node *ph_atomicop(CC *C, Tok *t, int op, Node *a, Node *b, int post);
static int at_scalar(CC *C, Type *ty);
static Node *ph_lib(CC *C, Tok *t, const char *name, Node *a, Node *b, Node *c);

static Type *ty_new(CC *C, int kind, Type *base) {
    Type *t = NEW(C, Type);
    t->kind = (uint8_t)kind;
    t->base = base;
    return t;
}

static int64_t ty_size(CC *C, Tok *at, const Type *t) {
    static const uint8_t sz[] = {1, 1, 1, 1, 2, 2, 4, 4, 8, 8, 2, 4, 8, 8};
    switch (t->kind) {
    case LDBL: case INT128: case UINT128: return 16;
    case CPLX: return 2 * ty_size(C, at, t->base);
    case ARRAY: if (t->len < 0) cc_error(C, at, t->vsize ? "the size of this array is not constant" : "the size of this array is not known"); return t->len * ty_size(C, at, t->base);
    case VEC: return (t->len == 3 ? 4 : t->len) * sz[t->base->kind];
    case STRUCT: if (!t->rec->complete) cc_error(C, at, "'%s' is not defined", t->rec->tag ? t->rec->tag->s : "struct"); return t->rec->size;
    case FUNC: if (C->host) return 1; cc_error(C, at, "a function has no size");
    }
    return sz[t->kind];
}

static int ty_align(CC *C, Tok *at, const Type *t) {
    int a = t->align, b;
    if (t->kind == ARRAY) b = ty_align(C, at, t->base);
    else if (t->kind == STRUCT) b = t->rec->align;
    else if (t->kind == CPLX) b = ty_align(C, at, t->base);
    else b = (int)ty_size(C, at, t);
    if (!b) b = 1;
    return a > b ? a : b;
}

/* adds qualifiers and an address space, which for arrays belong to the elements */
static Type *ty_qual(CC *C, Type *t, int q, int as) {
    Type *n;
    if ((t->q | q) == t->q && t->as == as) return t;
    n = NEW(C, Type);
    *n = *t;
    n->q |= (uint8_t)q;
    n->as = (uint8_t)as;
    if (t->kind == ARRAY) n->base = ty_qual(C, t->base, q, as);
    return n;
}

static Type *ty_plain(CC *C, Type *t) { /* the type of a value */
    Type *n;
    if (!t->q && !t->as) return t;
    if (t->kind <= DOUBLE && !t->rec && !t->cx) return C->base[t->kind];
    n = NEW(C, Type);
    *n = *t;
    n->q = n->as = 0;
    return n;
}

static Type *ty_vec(CC *C, int kind, int n) {
    Type *t = ty_new(C, VEC, C->base[kind]);
    t->len = n;
    return t;
}
static Type *ty_like(CC *C, Type *t, int kind) { return t->kind == VEC ? ty_vec(C, kind, (int)t->len) : C->base[kind]; } /* the same number of lanes */
static Type *ty_ptr(CC *C, Type *t) { return ty_new(C, PTR, t); }

static int ty_is128(const Type *t) { return t->kind == INT128 || t->kind == UINT128; }
static int ty_isint(const Type *t) { return (t->kind >= BOOL && t->kind <= ULONG) || ty_is128(t); }
static int ty_isflo(const Type *t) { return t->kind == FLOAT || t->kind == DOUBLE || t->kind == HALF || t->kind == LDBL; }
static int ty_isarith(const Type *t) { return (t->kind >= BOOL && t->kind <= DOUBLE) || t->kind >= LDBL; }
static int ty_isscalar(const Type *t) { return ty_isarith(t) || t->kind == PTR; }
static int ty_isuns(int k) { return k == BOOL || k == UCHAR || k == USHORT || k == UINT || k == ULONG || k == PTR || k == UINT128; }
static Type *ty_elem(Type *t) { return t->kind == VEC ? t->base : t; }
static int ty_lanes(const Type *t) { return t->kind == VEC ? (int)t->len : 1; }
static int ty_bits(const Type *t) { static const uint8_t b[] = {0, 8, 8, 8, 16, 16, 32, 32, 64, 64, 16, 32, 64, 64}; return t->kind >= LDBL ? 128 : b[t->kind]; }
static int ty_intof(int kind, int uns) { /* the integer type of the same size */
    static const uint8_t s[] = {0, CHAR, CHAR, CHAR, SHORT, SHORT, INT, INT, LONG, LONG, SHORT, INT, LONG, LONG};
    return s[kind] + (uns != 0);
}

static int ty_same(const Type *a, const Type *b, int quals) {
    const Field *p, *q;
    if (a == b) return 1;
    if (a->kind != b->kind || (quals && (a->q != b->q || a->as != b->as))) return 0;
    switch (a->kind) {
    case PTR: case CPLX: return ty_same(a->base, b->base, quals);
    case ARRAY: return (a->len == b->len || a->len < 0 || b->len < 0) && ty_same(a->base, b->base, quals);
    case VEC: return a->len == b->len && a->base->kind == b->base->kind;
    case STRUCT: return a->rec == b->rec;
    case FUNC:
        if (!ty_same(a->base, b->base, 0)) return 0;
        if (a->variadic == 2 || b->variadic == 2) return 1;
        for (p = a->params, q = b->params; p && q; p = p->next, q = q->next) if (!ty_same(p->ty, q->ty, 0) || (p->ty->kind == PTR && p->ty->base->as != q->ty->base->as)) return 0;
        return !p && !q && a->variadic == b->variadic;
    }
    return 1;
}

static int ty_isimage(const Type *t) { return t->kind == PTR && t->base->kind == STRUCT && t->base->rec->tag && !strncmp(t->base->rec->tag->s, "__rh_image", 10); }
static Rec sampler_rec; /* marks the type sampler_t, which is a uint */

static void ty_name(Buf *b, const Type *t) {
    static const char *const as[] = {"", "__global ", "__local ", "__constant "};
    static const char *const names[] = {"void", "bool", "char", "uchar", "short", "ushort", "int", "uint", "long", "ulong", "half", "float", "double"};
    if (ty_isimage(t)) { buf_f(b, "%s", t->base->rec->tag->s + 5); return; }
    if (t->kind == UINT && t->rec) { buf_f(b, "sampler_t"); return; }
    if (t->kind != ARRAY) {
        buf_f(b, "%s", as[t->as]);
        if (t->q & Q_CONST && t->kind != PTR) buf_f(b, "const ");
        if (t->q & Q_VOLATILE && t->kind != PTR) buf_f(b, "volatile ");
    }
    switch (t->kind) {
    case PTR: ty_name(b, t->base); buf_f(b, "*"); break;
    case ARRAY: ty_name(b, t->base); if (t->len < 0) buf_f(b, "[]"); else buf_f(b, "[%d]", (int)t->len); break;
    case VEC: buf_f(b, "%s%d", names[t->base->kind], (int)t->len); break;
    case STRUCT: buf_f(b, "%s%s%s", t->rec->isunion ? "union" : "struct", t->rec->tag ? " " : "", t->rec->tag ? t->rec->tag->s : ""); break;
    case FUNC: buf_f(b, "function"); break;
    case LDBL: buf_f(b, "long double"); break;
    case INT128: buf_f(b, "__int128"); break;
    case UINT128: buf_f(b, "unsigned __int128"); break;
    case CPLX: buf_f(b, "_Complex "); ty_name(b, t->base); break;
    default: buf_f(b, "%s", names[t->kind]);
    }
}

static const char *ty_str(CC *C, const Type *t) {
    Buf b = {0};
    char *s;
    ty_name(&b, t);
    s = cc_strn(C, b.p, b.n);
    free(b.p);
    return s;
}

/* ---- nodes ---- */

static Node *nd_new(CC *C, int op, Tok *t, Type *ty, Node *a, Node *b) {
    Node *n = NEW(C, Node);
    n->op = (uint8_t)op;
    n->tok = t;
    n->ty = ty;
    n->a = a;
    n->b = b;
    return n;
}

static int64_t wrap(int kind, int64_t v) { /* the value v has in an integer type */
    switch (kind) {
    case BOOL: return v != 0;
    case CHAR: return (int8_t)v;
    case UCHAR: return (uint8_t)v;
    case SHORT: return (int16_t)v;
    case USHORT: return (uint16_t)v;
    case INT: return (int32_t)v;
    case UINT: return (uint32_t)v;
    }
    return v;
}

static Node *nd_int(CC *C, Tok *t, Type *ty, int64_t v) {
    Node *n = nd_new(C, N_ICONST, t, ty, NULL, NULL);
    n->i = wrap(ty->kind, v);
    n->hi = v < 0 ? -1 : 0;
    return n;
}
static Node *nd_cplx(CC *C, Tok *t, Type *base, Node *re, Node *im) { return nd_new(C, N_CPLX, t, ty_new(C, CPLX, base), re, im); }
static double half_near(double x) { /* the nearest value that half has */
    double a = fabs(x), r;
    int e;
    if (!isfinite(x) || x == 0) return x;
    if (a >= 65520) return copysign(INFINITY, x);
    frexp(a, &e);
    if (e < -13) e = -13;
    a = ldexp(a, 11 - e);
    r = floor(a);
    if (a - r > 0.5 || (a - r == 0.5 && fmod(r, 2) != 0)) r++;
    return copysign(ldexp(r, e - 11), x);
}
static unsigned half_bits(double x) { /* of a value that half has */
    double a = fabs(x);
    unsigned s = signbit(x) ? 0x8000 : 0;
    int e;
    if (x != x) return 0x7e00;
    if (a > 65504) return s | 0x7c00;
    if (a < 0x1p-14) return s | (unsigned)ldexp(a, 24);
    frexp(a, &e);
    return s | (unsigned)((e + 13) * 1024 + (int)ldexp(a, 11 - e));
}
static Node *nd_flo(CC *C, Tok *t, Type *ty, long double v) {
    Node *n = nd_new(C, N_FCONST, t, ty, NULL, NULL);
    n->f = ty->kind == FLOAT ? (float)v : ty->kind == HALF ? half_near((double)v) : ty->kind == LDBL ? v : (double)v;
    return n;
}

static int nd_isconst(const Node *n) { return n->op == N_ICONST || n->op == N_FCONST; }
static int nd_isnull(const Node *n) {
    if (n->op == N_CAST && n->ty->kind == PTR && n->ty->base->kind == VOID) n = n->a;
    return n->op == N_ICONST && n->i == 0;
}

/* float to integer, defined for every value */
static int64_t f2i(long double f, int uns) { /* what does not fit becomes the nearest value */
    if (f != f) return 0;
    if (uns) return f <= -1 ? 0 : f >= 18446744073709551616.0 ? -1 : f >= 9223372036854775808.0 ? (int64_t)((uint64_t)(f - 9223372036854775808.0) ^ (uint64_t)1 << 63) : (int64_t)f;
    return f >= 9223372036854775807.0 ? INT64_MAX : f <= -9223372036854775808.0 ? INT64_MIN : (int64_t)f;
}

static Node *nd_cast(CC *C, Tok *t, Node *n, Type *ty) { /* between scalars, no checks */
    ty = ty_plain(C, ty);
    if (ty->kind == CPLX || n->ty->kind == CPLX) {
        if (n->op == N_CPLX && ty->kind == CPLX) return nd_cplx(C, t, ty->base, nd_cast(C, t, n->a, ty->base), nd_cast(C, t, n->b, ty->base));
        if (n->ty->kind == CPLX) return ty->kind == CPLX && ty->base->kind == n->ty->base->kind ? n : nd_new(C, N_CAST, t, ty, n, NULL);
        return nd_cplx(C, t, ty->base, nd_cast(C, t, n, ty->base), nd_cast(C, t, nd_int(C, t, C->base[INT], 0), ty->base));
    }
    if (n->ty->kind == ty->kind && ty->kind != PTR) return n;
    if (n->op == N_ICONST && (ty_is128(ty) || ty_is128(n->ty)) && ty->kind != PTR) {
        int u = ty_isuns(n->ty->kind), wide = ty_is128(n->ty);
        int64_t hi = wide ? n->hi : u ? 0 : n->i < 0 ? -1 : 0;
        Node *k;
        if (ty_isflo(ty)) return nd_flo(C, t, ty, (wide && u ? (long double)(uint64_t)hi : (long double)hi) * 18446744073709551616.0L + (long double)(uint64_t)n->i);
        k = nd_int(C, t, ty, ty->kind == BOOL ? n->i || (wide && hi) : n->i);
        k->hi = hi;
        return k;
    }
    if (C->host && !nd_isconst(n)) { /* conversions that are functions */
        int f = n->ty->kind, k = ty->kind;
        Node *hi, *lo;
        if (ty_is128(n->ty) && (k == FLOAT || k == DOUBLE)) return ph_lib(C, t, f == INT128 ? k == FLOAT ? "__rh_i128f" : "__rh_i128d" : k == FLOAT ? "__rh_u128f" : "__rh_u128d", n, NULL, NULL);
        if (ty_is128(n->ty) && k == LDBL) { lo = ph_once(C, n, &hi); return ph_lib(C, t, f == INT128 ? "__rh_i128l" : "__rh_u128l", lo, nd_bin(C, t, O_SHR, hi, nd_int(C, t, C->base[INT], 64)), NULL); }
        if (ty_isflo(n->ty) && ty_is128(ty)) return nd_cast(C, t, ph_lib(C, t, "__rh_l128", n, NULL, NULL), ty);
        if (f == ULONG && k == LDBL) return ph_lib(C, t, "__rh_ul", n, NULL, NULL);
        if (f == LDBL && k == ULONG) return ph_lib(C, t, "__rh_lu", n, NULL, NULL);
    }
    if (n->op == N_FCONST && ty_is128(ty)) {
        long double f = truncl(n->f), h = floorl(f / 18446744073709551616.0L);
        Node *k = nd_int(C, t, ty, f2i(f - h * 18446744073709551616.0L, 1));
        k->hi = f2i(h, ty->kind == UINT128 && h > 0);
        return k;
    }
    if (n->op == N_ICONST && ty_isint(ty)) return nd_int(C, t, ty, n->i);
    if (n->op == N_ICONST && ty_isflo(ty)) {
        if (ty->kind == FLOAT) return nd_flo(C, t, ty, ty_isuns(n->ty->kind) ? (float)(uint64_t)n->i : (float)n->i);
        if (ty->kind == DOUBLE) return nd_flo(C, t, ty, ty_isuns(n->ty->kind) ? (double)(uint64_t)n->i : (double)n->i);
        return nd_flo(C, t, ty, ty_isuns(n->ty->kind) ? (long double)(uint64_t)n->i : (long double)n->i);
    }
    if (n->op == N_FCONST && ty_isflo(ty)) return nd_flo(C, t, ty, n->f);
    if (n->op == N_FCONST && ty->kind == BOOL) return nd_int(C, t, ty, n->f != 0);
    if (n->op == N_FCONST && ty_isint(ty)) return nd_int(C, t, ty, f2i(n->f, ty_isuns(ty->kind)));
    return nd_new(C, N_CAST, t, ty, n, NULL);
}

/* A value: arrays become pointers, qualifiers go away. */
static Node *nd_rval(CC *C, Node *n) {
    if (n->ty->kind == ARRAY) return nd_new(C, N_DECAY, n->tok, ty_ptr(C, n->ty->base), n, NULL);
    if (n->ty->kind == FUNC) {
        Node *k;
        if (!C->host) cc_error(C, n->tok, "function pointers are not allowed");
        if (n->op == N_DEREF) return nd_rval(C, n->a);
        k = NEW(C, Node);
        *k = *n;
        k->ty = ty_ptr(C, n->ty);
        return k;
    }
    if (n->op == N_VAR && n->sym->isglobal && n->sym->hasinit && n->ty->q & Q_CONST && !(n->ty->q & Q_VOLATILE) && ty_isarith(n->ty) && n->sym->init && nd_isconst(n->sym->init->n)) {
        Node *k = NEW(C, Node); /* a constant variable */
        *k = *n->sym->init->n;
        k->tok = n->tok;
        return k;
    }
    if (n->ty->q || n->ty->as) { /* the node may be an lvalue in use elsewhere */
        Node *k = NEW(C, Node);
        *k = *n;
        k->cty = n->ty; /* the type in memory */
        k->ty = ty_plain(C, n->ty);
        return k;
    }
    return n;
}

static int nd_bits(const CC *C, const Node *n) { /* the width of a bit-field, or 0; in C++ also of (b.f = 1) */
    while (C->cx && (n->op == N_ASSIGN || n->op == N_ASGOP || n->op == N_INCDEC || n->op == N_COMMA)) n = n->op == N_COMMA ? n->b : n->a;
    return n->op == N_MEMBER ? n->bits : 0;
}
static Node *nd_promote(CC *C, Node *n) { const int bits = nd_bits(C, n); return ty_isint(n->ty) && (n->ty->kind < INT || (bits && (bits < 32 ? n->ty->kind >= UINT : C->host && bits == 32 && n->ty->kind == LONG))) ? nd_cast(C, n->tok, n, C->base[INT]) : n; }

static int ty_rank(int k) { return k == INT128 ? ULONG * 4 + 1 : k == UINT128 ? ULONG * 4 + 2 : k * 4; }
static Type *ty_common(CC *C, Type *a, Type *b) { /* the usual arithmetic conversions of two scalars */
    int k;
    if (a->kind == CPLX || b->kind == CPLX) {
        Type *c = ty_common(C, a->kind == CPLX ? a->base : a, b->kind == CPLX ? b->base : b);
        return ty_new(C, CPLX, c);
    }
    k = ty_rank(a->kind) > ty_rank(b->kind) ? a->kind : b->kind;
    return C->base[k < INT ? INT : k];
}

/* Converts a value as an assignment does. */
static Node *nd_conv(CC *C, Tok *at, Node *n, Type *ty, const char *what) {
    Type *from;
    n = nd_rval(C, n);
    from = n->ty;
    if (ty->kind == VEC) {
        if (from->kind == VEC && ty_same(from, ty, 0)) return n;
        if (ty_isarith(from)) return nd_new(C, N_SPLAT, at, ty_plain(C, ty), nd_cast(C, at, n, ty->base), NULL);
    } else if (ty_isarith(ty)) {
        if (ty_isarith(from)) return nd_cast(C, at, n, ty);
        if (ty->kind == BOOL && from->kind == PTR) return nd_cast(C, at, n, ty);
        if (C->host && from->kind == PTR && ty_isint(ty)) { cc_warn(C, at, "%s makes an integer from a pointer without a cast", what); return nd_cast(C, at, n, ty); }
    } else if (ty->kind == PTR) {
        if (nd_isnull(n)) return nd_new(C, N_ICONST, at, ty_plain(C, ty), NULL, NULL);
        if (from->kind == PTR) {
            const Type *a = from->base, *b = ty->base;
            if (a->as != b->as) cc_error(C, at, "%s changes the address space: '%s' to '%s'", what, ty_str(C, from), ty_str(C, ty));
            if (a->q & Q_CONST & ~b->q && a->as != RH_CONSTANT) cc_warn(C, at, "%s drops 'const'", what);
            if (a->kind != VOID && b->kind != VOID && !ty_same(a, b, 0)) cc_warn(C, at, "%s of '%s' to '%s'", what, ty_str(C, from), ty_str(C, ty));
            return nd_cast(C, at, n, ty);
        }
        if (C->host && ty_isint(from)) { cc_warn(C, at, "%s makes a pointer from an integer without a cast", what); return nd_cast(C, at, n, ty); }
    } else if (ty->kind == STRUCT && from->kind == STRUCT && from->rec == ty->rec) return n;
    if (C->host && ty->kind == VEC && from->kind == VEC && ty->len == from->len && ty_isint(ty->base) && ty_isint(from->base) && ty_bits(ty->base) == ty_bits(from->base)) return nd_new(C, N_BITS, at, ty_plain(C, ty), n, NULL);
    cc_error(C, at, "%s: cannot convert '%s' to '%s'", what, ty_str(C, from), ty_str(C, ty));
    return n;
}

static Node *nd_fold(CC *C, Tok *t, int op, Type *ty, Node *a, Node *b) { /* two constants of the same type */
    int k = a->ty->kind, u = ty_isuns(k);
    int64_t x = a->i, y = b->i, r;
    if (a->op == N_FCONST && k == LDBL) {
        long double p = a->f, q = b->f;
        switch (op) {
        case O_ADD: return nd_flo(C, t, ty, p + q);
        case O_SUB: return nd_flo(C, t, ty, p - q);
        case O_MUL: return nd_flo(C, t, ty, p * q);
        case O_DIV: return nd_flo(C, t, ty, p / q);
        case O_EQ: r = p == q; break;
        case O_NE: r = p != q; break;
        case O_LT: r = p < q; break;
        case O_LE: r = p <= q; break;
        case O_GT: r = p > q; break;
        default: r = p >= q;
        }
        return nd_int(C, t, ty, r);
    }
    if (a->op == N_FCONST) {
        double p = (double)a->f, q = (double)b->f;
        switch (op) {
        case O_ADD: return nd_flo(C, t, ty, k == FLOAT ? (float)p + (float)q : p + q);
        case O_SUB: return nd_flo(C, t, ty, k == FLOAT ? (float)p - (float)q : p - q);
        case O_MUL: return nd_flo(C, t, ty, k == FLOAT ? (float)p * (float)q : p * q);
        case O_DIV: return nd_flo(C, t, ty, k == FLOAT ? (float)p / (float)q : p / q);
        case O_EQ: r = p == q; break;
        case O_NE: r = p != q; break;
        case O_LT: r = p < q; break;
        case O_LE: r = p <= q; break;
        case O_GT: r = p > q; break;
        default: r = p >= q;
        }
        return nd_int(C, t, ty, r);
    }
    switch (op) {
    case O_ADD: r = (int64_t)((uint64_t)x + (uint64_t)y); break;
    case O_SUB: r = (int64_t)((uint64_t)x - (uint64_t)y); break;
    case O_MUL: r = (int64_t)((uint64_t)x * (uint64_t)y); break;
    case O_DIV: case O_REM:
        if (!y) return NULL;
        if (u) r = (int64_t)(op == O_DIV ? (uint64_t)x / (uint64_t)y : (uint64_t)x % (uint64_t)y);
        else if (y == -1) r = op == O_DIV ? (int64_t)(0 - (uint64_t)x) : 0;
        else r = op == O_DIV ? x / y : x % y;
        break;
    case O_AND: r = x & y; break;
    case O_OR: r = x | y; break;
    case O_XOR: r = x ^ y; break;
    case O_EQ: r = x == y; break;
    case O_NE: r = x != y; break;
    case O_LT: r = u ? (uint64_t)x < (uint64_t)y : x < y; break;
    case O_LE: r = u ? (uint64_t)x <= (uint64_t)y : x <= y; break;
    case O_GT: r = u ? (uint64_t)x > (uint64_t)y : x > y; break;
    default: r = u ? (uint64_t)x >= (uint64_t)y : x >= y;
    }
    return nd_int(C, t, ty, r);
}

static Node *nd_fold128(CC *C, Tok *t, int op, Type *ty, Node *a, Node *b) { /* or NULL */
    uint64_t al = (uint64_t)a->i, ah = (uint64_t)a->hi, bl = (uint64_t)b->i, bh = (uint64_t)b->hi, l = 0, h = 0;
    int u = ty_isuns(a->ty->kind), n = (int)(bl & 127), lt = ah == bh ? al < bl : u ? ah < bh : (int64_t)ah < (int64_t)bh, eq = al == bl && ah == bh;
    Node *r;
    switch (op) {
    case O_ADD: l = al + bl; h = ah + bh + (l < al); break;
    case O_SUB: l = al - bl; h = ah - bh - (al < bl); break;
    case O_AND: l = al & bl; h = ah & bh; break;
    case O_OR: l = al | bl; h = ah | bh; break;
    case O_XOR: l = al ^ bl; h = ah ^ bh; break;
    case O_MUL: { /* in halves of 32 bits */
        uint64_t x = (al & 0xffffffff) * (bl & 0xffffffff), y = (al >> 32) * (bl & 0xffffffff) + (x >> 32), z = (al & 0xffffffff) * (bl >> 32) + (y & 0xffffffff);
        l = z << 32 | (x & 0xffffffff);
        h = (al >> 32) * (bl >> 32) + (y >> 32) + (z >> 32) + al * bh + ah * bl;
        break;
    }
    case O_SHL: l = n > 63 ? 0 : al << n; h = !n ? ah : n > 63 ? al << (n - 64) : ah << n | al >> (64 - n); break;
    case O_SHR: {
        uint64_t s = u || (int64_t)ah >= 0 ? 0 : ~(uint64_t)0;
        l = !n ? al : n == 64 ? ah : n > 64 ? ah >> (n - 64) | (s << 1) << (127 - n) : al >> n | ah << (64 - n);
        h = !n ? ah : n > 63 ? s : ah >> n | (s << 1) << (63 - n);
        break;
    }
    case O_EQ: return nd_int(C, t, ty, eq);
    case O_NE: return nd_int(C, t, ty, !eq);
    case O_LT: return nd_int(C, t, ty, lt);
    case O_LE: return nd_int(C, t, ty, lt || eq);
    case O_GT: return nd_int(C, t, ty, !lt && !eq);
    case O_GE: return nd_int(C, t, ty, !lt);
    case O_DIV: case O_REM: { /* bit by bit */
        uint64_t rl = 0, rh = 0, dl = bl, dh = bh, nl = al, nh = ah;
        int na = !u && (int64_t)ah < 0, nb = !u && (int64_t)bh < 0, i;
        if (!bl && !bh) return NULL;
        if (na) { nl = 0 - al; nh = ~ah + !al; }
        if (nb) { dl = 0 - bl; dh = ~bh + !bl; }
        for (i = 0; i < 128; i++) {
            uint64_t top = rh >> 63;
            rh = rh << 1 | rl >> 63; rl = rl << 1 | nh >> 63;
            nh = nh << 1 | nl >> 63; nl <<= 1;
            if (top || rh > dh || (rh == dh && rl >= dl)) { rh = rh - dh - (rl < dl); rl -= dl; nl |= 1; }
        }
        if (op == O_DIV) { l = nl; h = nh; na ^= nb; } else { l = rl; h = rh; }
        if (na) { h = ~h + !l; l = 0 - l; }
        break;
    }
    default: return NULL;
    }
    r = nd_int(C, t, ty, (int64_t)l);
    r->hi = (int64_t)h;
    return r;
}

static Node *nd_bin(CC *C, Tok *t, int op, Node *a, Node *b);
static Node *nd_sizeof(CC *C, Tok *t, Type *ty) { /* a constant, unless there is an array of variable size */
    if (ty->kind == ARRAY && ty->vsize) return ty->vsize;
    return nd_int(C, t, C->t_size, ty_size(C, t, ty));
}

static Node *nd_padd(CC *C, Tok *t, Node *p, Node *i, int sub) {
    Node *n;
    int var = p->ty->base->kind == ARRAY && p->ty->base->vsize;
    int64_t sz = var ? 1 : ty_size(C, t, p->ty->base);
    i = nd_cast(C, t, nd_promote(C, i), C->base[LONG]);
    if (var) i = nd_bin(C, t, O_MUL, i, nd_cast(C, t, p->ty->base->vsize, C->base[LONG]));
    if (sub) i = i->op == N_ICONST ? nd_int(C, t, i->ty, -i->i) : nd_new(C, N_UN, t, i->ty, i, NULL);
    if (sub && i->op == N_UN) i->sub = O_NEG;
    n = nd_new(C, N_PADD, t, p->ty, p, i);
    n->i = sz;
    return n;
}

/* a op b for the arithmetic, bit and comparison operators */
static Node *nd_bin(CC *C, Tok *t, int op, Node *a, Node *b) {
    Type *ty, *res;
    Node *n;
    a = nd_rval(C, a);
    b = nd_rval(C, b);
    if (C->host && nd_bits(C, a)) a = nd_promote(C, a);
    if (C->host && nd_bits(C, b)) b = nd_promote(C, b);
    if (a->ty->kind == PTR || b->ty->kind == PTR) {
        if (op == O_ADD && a->ty->kind == PTR && ty_isint(b->ty)) return nd_padd(C, t, a, b, 0);
        if (op == O_ADD && b->ty->kind == PTR && ty_isint(a->ty)) return nd_padd(C, t, b, a, 0);
        if (op == O_SUB && a->ty->kind == PTR && ty_isint(b->ty)) return nd_padd(C, t, a, b, 1);
        if (op == O_SUB && a->ty->kind == PTR && b->ty->kind == PTR && a->ty->base->as == b->ty->base->as) {
            n = nd_new(C, N_PDIFF, t, C->base[LONG], a, b);
            if (a->ty->base->kind == ARRAY && a->ty->base->vsize) { n->i = 1; return nd_bin(C, t, O_DIV, n, nd_cast(C, t, a->ty->base->vsize, C->base[LONG])); }
            n->i = ty_size(C, t, a->ty->base);
            return n;
        }
        if (ISCMP(op)) {
            if (nd_isnull(a)) a = nd_int(C, t, C->base[ULONG], 0);
            if (nd_isnull(b)) b = nd_int(C, t, C->base[ULONG], 0);
            if (C->host && (ty_isint(a->ty) || ty_isint(b->ty)) && a->op != N_ICONST && b->op != N_ICONST) cc_warn(C, t, "comparison of a pointer and an integer");
            if (C->host && ty_isint(a->ty)) a = nd_cast(C, t, a, C->base[ULONG]);
            if (C->host && ty_isint(b->ty)) b = nd_cast(C, t, b, C->base[ULONG]);
            if (a->ty->kind == PTR && b->ty->kind == PTR && a->ty->base->as != b->ty->base->as) cc_error(C, t, "comparison of pointers to different address spaces");
            if ((a->ty->kind == PTR || a->op == N_ICONST || (C->host && ty_isint(a->ty))) && (b->ty->kind == PTR || b->op == N_ICONST || (C->host && ty_isint(b->ty)))) {
                n = nd_new(C, N_BIN, t, C->base[INT], nd_cast(C, t, a, C->base[ULONG]), nd_cast(C, t, b, C->base[ULONG]));
                n->sub = (uint8_t)op;
                return n;
            }
        }
        goto bad;
    }
    if (a->ty->kind == VEC || b->ty->kind == VEC) {
        ty = a->ty->kind == VEC ? a->ty : b->ty;
        if ((op == O_SHL || op == O_SHR) && a->ty->kind == VEC && b->ty->kind == VEC) {
            if (a->ty->len != b->ty->len) goto bad;
        } else {
            if (a->ty->kind != VEC && b->ty->kind == VEC && (op == O_SHL || op == O_SHR)) goto bad;
            if (a->ty->kind == VEC && b->ty->kind == VEC && !ty_same(a->ty, b->ty, 0)) goto bad;
            a = nd_conv(C, t, a, ty, "operand");
            b = nd_conv(C, t, b, ty, "operand");
        }
        if ((op == O_REM || (op >= O_AND && op <= O_SHR)) && ty_isflo(ty->base)) goto bad;
        res = ISCMP(op) ? ty_vec(C, ty_intof(ty->base->kind, 0), (int)ty->len) : ty;
    } else {
        if (!ty_isarith(a->ty) || !ty_isarith(b->ty)) goto bad;
        if ((op == O_REM || (op >= O_AND && op <= O_SHR)) && (ty_isflo(a->ty) || ty_isflo(b->ty) || a->ty->kind == CPLX || b->ty->kind == CPLX)) goto bad;
        if (op >= O_LT && op <= O_GE && (a->ty->kind == CPLX || b->ty->kind == CPLX)) goto bad;
        if (op == O_SHL || op == O_SHR) { a = nd_promote(C, a); b = nd_promote(C, b); ty = a->ty; }
        else {
            ty = ty_common(C, a->ty, b->ty);
            a = nd_cast(C, t, a, ty);
            b = nd_cast(C, t, b, ty);
        }
        res = ISCMP(op) ? C->base[INT] : ty;
        if (a->op == N_CPLX && b->op == N_CPLX && nd_isconst(a->a) && nd_isconst(a->b) && nd_isconst(b->a) && nd_isconst(b->b) && (op == O_ADD || op == O_SUB))
            return nd_cplx(C, t, ty->base, nd_bin(C, t, op, a->a, b->a), nd_bin(C, t, op, a->b, b->b));
        if (nd_isconst(a) && nd_isconst(b) && ty_is128(a->ty)) { if ((n = nd_fold128(C, t, op, res, a, nd_cast(C, t, b, C->base[UINT128]))) != NULL) return n; }
        else if (nd_isconst(a) && nd_isconst(b)) {
            if (op == O_SHL || op == O_SHR) {
                int s = (int)(b->i & (ty_bits(ty) - 1));
                return nd_int(C, t, ty, op == O_SHL ? (int64_t)((uint64_t)a->i << s) : ty_isuns(ty->kind) ? (int64_t)((uint64_t)a->i >> s) : a->i >> s);
            }
            if ((n = nd_fold(C, t, op, res, a, b)) != NULL) return n;
            cc_warn(C, t, "division by zero");
        }
    }
    if (a->ty->kind == CPLX && (op == O_MUL || op == O_DIV) && (!ty_isflo(a->ty->base) || (a->op == N_CPLX && b->op == N_CPLX && nd_isconst(a->a) && nd_isconst(a->b) && nd_isconst(b->a) && nd_isconst(b->b) && (op == O_MUL || b->a->f != 0 || b->b->f != 0)))) {
        Type *e = a->ty->base;
        Node *p, *q, *r, *s, *k, *l, *m, *first = NULL, *re, *im;
        if (ty_isflo(e)) {
            Type *w = op == O_DIV ? C->base[LDBL] : e; /* so that nothing in between is too large */
            p = nd_cast(C, t, a->a, w); q = nd_cast(C, t, a->b, w); r = nd_cast(C, t, b->a, w); s = nd_cast(C, t, b->b, w);
        }
        else {
            a = ph_once(C, a, &k);
            b = ph_once(C, b, &l);
            first = nd_new(C, N_COMMA, t, b->ty, a, b);
            p = nd_new(C, N_SWZ, t, e, k, NULL); q = nd_new(C, N_SWZ, t, e, k, NULL); q->swz[0] = 1;
            r = nd_new(C, N_SWZ, t, e, l, NULL); s = nd_new(C, N_SWZ, t, e, l, NULL); s->swz[0] = 1;
        }
#define MUL(x, y) nd_bin(C, t, O_MUL, x, y)
        if (op == O_MUL) { re = nd_bin(C, t, O_SUB, MUL(p, r), MUL(q, s)); im = nd_bin(C, t, O_ADD, MUL(p, s), MUL(q, r)); }
        else {
            m = nd_bin(C, t, O_ADD, MUL(r, r), MUL(s, s));
            re = nd_bin(C, t, O_DIV, nd_bin(C, t, O_ADD, MUL(p, r), MUL(q, s)), m);
            im = nd_bin(C, t, O_DIV, nd_bin(C, t, O_SUB, MUL(q, r), MUL(p, s)), m);
        }
#undef MUL
        n = nd_cplx(C, t, e, nd_cast(C, t, re, e), nd_cast(C, t, im, e));
        return first ? nd_new(C, N_COMMA, t, n->ty, first, n) : n;
    }
    if (a->ty->kind == CPLX && (op == O_MUL || op == O_DIV)) { /* functions, as the standard wants infinities to survive */
        static const char *const f[2][3] = {{"__rh_cmulf", "__rh_cmul", "__rh_cmull"}, {"__rh_cdivf", "__rh_cdiv", "__rh_cdivl"}};
        return ph_lib(C, t, f[op == O_DIV][a->ty->base->kind == FLOAT ? 0 : a->ty->base->kind == DOUBLE ? 1 : 2], a, b, NULL);
    }
    if (C->host && a->ty->kind != VEC && ty_is128(a->ty) && (op == O_DIV || op == O_REM)) return ph_lib(C, t, a->ty->kind == INT128 ? op == O_DIV ? "__rh_div128" : "__rh_rem128" : op == O_DIV ? "__rh_udiv128" : "__rh_urem128", a, b, NULL);
    if (C->host && a->ty->kind != VEC && ty_is128(a->ty) && (op == O_SHL || op == O_SHR)) {
        Node *hi, *lo = ph_once(C, a, &hi), *h = nd_new(C, N_SWZ, t, C->base[ULONG], hi, NULL);
        h->swz[0] = 1;
        if (nd_isconst(hi)) h = nd_int(C, t, C->base[ULONG], hi->hi);
        return nd_cast(C, t, ph_lib(C, t, op == O_SHL ? "__rh_shl128" : a->ty->kind == INT128 ? "__rh_sar128" : "__rh_shr128", lo, h, nd_cast(C, t, b, C->base[INT])), ty_plain(C, a->ty));
    }
    n = nd_new(C, N_BIN, t, res, a, b);
    n->sub = (uint8_t)op;
    return n;
bad:
    cc_error(C, t, "operands of '%.*s' are '%s' and '%s'", t->len, t->s, ty_str(C, a->ty), ty_str(C, b->ty));
    return a;
}

static Node *nd_un(CC *C, Tok *t, int op, Node *a) { /* ~ of a complex number is the conjugate */
    Node *n;
    a = nd_rval(C, a);
    if (a->ty->kind == VEC ? op == O_NOT && ty_isflo(a->ty->base) : !ty_isarith(a->ty) || (op == O_NOT && ty_isflo(a->ty)))
        cc_error(C, t, "operand of '%.*s' is '%s'", t->len, t->s, ty_str(C, a->ty));
    if (a->ty->kind != VEC) a = nd_promote(C, a);
    if (a->op == N_ICONST && ty_is128(a->ty)) return nd_fold128(C, t, op == O_NEG ? O_SUB : O_XOR, a->ty, nd_int(C, t, a->ty, op == O_NEG ? 0 : -1), a);
    if (a->op == N_CPLX && nd_isconst(a->a) && nd_isconst(a->b)) return nd_cplx(C, t, a->ty->base, op == O_NEG ? nd_un(C, t, op, a->a) : a->a, nd_un(C, t, O_NEG, a->b));
    if (a->op == N_ICONST) return nd_int(C, t, a->ty, op == O_NEG ? (int64_t)(0 - (uint64_t)a->i) : ~a->i);
    if (a->op == N_FCONST) return nd_flo(C, t, a->ty, -a->f);
    n = nd_new(C, N_UN, t, a->ty, a, NULL);
    n->sub = (uint8_t)op;
    return n;
}

static Node *nd_cond(CC *C, Tok *t, Node *n) { /* a scalar used as a condition: an int that is 0 or not */
    n = nd_rval(C, n);
    if (!ty_isscalar(n->ty)) cc_error(C, t, "a condition cannot be '%s'", ty_str(C, n->ty));
    if (n->op == N_ICONST) return nd_int(C, t, C->base[INT], n->i != 0 || (ty_is128(n->ty) && n->hi != 0));
    if (n->op == N_FCONST) return nd_int(C, t, C->base[INT], n->f != 0);
    if (n->op == N_LNOT || n->op == N_LAND || n->op == N_LOR || (n->op == N_BIN && ISCMP(n->sub))) return n;
    return nd_cast(C, t, n, C->base[BOOL]);
}

static Node *nd_lnot(CC *C, Tok *t, Node *a) {
    a = nd_rval(C, a);
    if (a->ty->kind == VEC) return nd_bin(C, t, O_EQ, a, nd_int(C, t, C->base[INT], 0));
    a = nd_cond(C, t, a);
    if (a->op == N_ICONST) return nd_int(C, t, a->ty, !a->i);
    return nd_new(C, N_LNOT, t, C->base[INT], a, NULL);
}

static Node *nd_logic(CC *C, Tok *t, int op, Node *a, Node *b) {
    a = nd_rval(C, a);
    b = nd_rval(C, b);
    if (a->ty->kind == VEC || b->ty->kind == VEC) {
        Type *v = a->ty->kind == VEC ? a->ty : b->ty;
        Node *z = nd_int(C, t, C->base[INT], 0);
        a = nd_bin(C, t, O_NE, nd_conv(C, t, a, v, "operand"), z);
        b = nd_bin(C, t, O_NE, nd_conv(C, t, b, v, "operand"), z);
        return nd_bin(C, t, op == N_LAND ? O_AND : O_OR, a, b);
    }
    a = nd_cond(C, t, a);
    b = nd_cond(C, t, b);
    if (a->op == N_ICONST) {
        if (op == N_LAND ? !a->i : a->i != 0) return nd_int(C, t, C->base[INT], a->i != 0);
        if (b->op == N_ICONST) return nd_int(C, t, C->base[INT], b->i != 0);
    }
    return nd_new(C, op, t, C->base[INT], a, b);
}

static int nd_islval(const Node *n) {
    switch (n->op) {
    case N_VAR: case N_DEREF: case N_COMPLIT: case N_STR: case G_OBJ: return 1;
    case N_MEMBER: case N_SWZ: return nd_islval(n->a);
    }
    return 0;
}

static void nd_wantlval(CC *C, Tok *t, Node *n) {
    if (!nd_islval(n)) cc_error(C, t, "this cannot be assigned to");
    if (n->ty->q & Q_CONST || n->ty->as == RH_CONSTANT) cc_error(C, t, "this is constant");
    if (n->ty->kind == ARRAY) cc_error(C, t, "an array cannot be assigned to");
    if (n->op == N_SWZ) {
        int i, j;
        for (i = 0; i < ty_lanes(n->ty); i++) for (j = 0; j < i; j++) if (n->swz[i] == n->swz[j]) cc_error(C, t, "a component is assigned twice");
    }
}

static Node *nd_assign(CC *C, Tok *t, Node *a, Node *b) {
    nd_wantlval(C, t, a);
    if (a->ty->q & Q_ATOMIC && at_scalar(C, a->ty)) return ph_atomicop(C, t, -1, a, b, 1);
    b = nd_conv(C, t, b, a->ty, "assignment");
    return nd_new(C, N_ASSIGN, t, ty_plain(C, a->ty), a, b);
}

static Node *nd_asgop(CC *C, Tok *t, int op, Node *a, Node *b) {
    Node *n, *x, probe;
    nd_wantlval(C, t, a);
    if (C->host && !(a->op == N_MEMBER && a->bits) && !(a->ty->q & Q_ATOMIC) && (a->ty->kind >= LDBL || nd_rval(C, b)->ty->kind >= LDBL)) return ph_asgop(C, t, op, a, b);
    if (a->ty->q & Q_ATOMIC && at_scalar(C, a->ty)) return ph_atomicop(C, t, op, a, b, 1);
    /* the type of "a op b" decides that of the calculation */
    probe = *nd_new(C, N_DEREF, t, ty_plain(C, a->ty), a, NULL);
    b = nd_rval(C, b);
    x = nd_bin(C, t, op, &probe, b);
    n = nd_new(C, N_ASGOP, t, ty_plain(C, a->ty), a, x->b);
    n->sub = (uint8_t)op;
    n->cty = x->a->ty;
    n->i = x->op == N_PADD ? x->i : 0;
    if (a->ty->kind == VEC ? !ty_same(a->ty, x->ty, 0) : a->ty->kind == PTR ? x->op != N_PADD : !ty_isarith(x->ty))
        cc_error(C, t, "the result '%s' does not fit '%s'", ty_str(C, x->ty), ty_str(C, a->ty));
    return n;
}

static Node *nd_ternary(CC *C, Tok *t, Node *c, Node *a, Node *b) {
    Node *n;
    Type *ty;
    c = nd_rval(C, c);
    a = nd_rval(C, a);
    b = nd_rval(C, b);
    if (a->ty->kind == VEC || b->ty->kind == VEC || c->ty->kind == VEC) {
        ty = a->ty->kind == VEC ? a->ty : b->ty->kind == VEC ? b->ty : ty_vec(C, a->ty->kind == b->ty->kind ? a->ty->kind : ty_common(C, a->ty, b->ty)->kind, (int)c->ty->len); /* two chars stay chars */
        a = nd_conv(C, t, a, ty, "operand");
        b = nd_conv(C, t, b, ty, "operand");
        if (c->ty->kind == VEC && (c->ty->len != ty->len || ty_isflo(c->ty->base) || ty_bits(c->ty->base) != ty_bits(ty->base))) cc_error(C, t, "the condition '%s' does not fit '%s'", ty_str(C, c->ty), ty_str(C, ty));
    } else if (ty_isarith(a->ty) && ty_isarith(b->ty)) {
        ty = ty_common(C, a->ty, b->ty);
        a = nd_cast(C, t, a, ty);
        b = nd_cast(C, t, b, ty);
    } else if (a->ty->kind == PTR || b->ty->kind == PTR) {
        ty = a->ty->kind == PTR && !(nd_isnull(a) && b->ty->kind == PTR) ? a->ty : b->ty;
        if (ty->base->kind == VOID && a->ty->kind == PTR && b->ty->kind == PTR) ty = a->ty;
        if (C->host && a->ty->kind == PTR && b->ty->kind == PTR && !nd_isnull(a) && !nd_isnull(b)) { /* to void if one is, and const if one is */
            ty = a->ty->base->kind == VOID ? a->ty : b->ty->base->kind == VOID ? b->ty : a->ty;
            ty = ty_ptr(C, ty_qual(C, ty->base, a->ty->base->q | b->ty->base->q, 0));
        }
        a = nd_conv(C, t, a, ty, "operand");
        b = nd_conv(C, t, b, ty, "operand");
    } else if (C->host && (a->ty->kind == VOID || b->ty->kind == VOID)) {
        ty = C->base[VOID];
        if (a->ty->kind != VOID) a = nd_new(C, N_CAST, t, ty, a, NULL);
        if (b->ty->kind != VOID) b = nd_new(C, N_CAST, t, ty, b, NULL);
    } else if (a->ty->kind == b->ty->kind && (a->ty->kind == VOID || (a->ty->kind == STRUCT && a->ty->rec == b->ty->rec))) ty = a->ty;
    else { cc_error(C, t, "operands of '?:' are '%s' and '%s'", ty_str(C, a->ty), ty_str(C, b->ty)); return a; }
    if (c->ty->kind != VEC) {
        c = nd_cond(C, t, c);
        if (c->op == N_ICONST && nd_isconst(a) && nd_isconst(b)) return c->i ? a : b;
        if (C->host && c->op == N_ICONST) return c->i ? a : b; /* math.h chooses functions so */
    }
    n = nd_new(C, N_COND, t, ty, a, b);
    n->c = c;
    return n;
}

/* An explicit cast, or a vector literal with one element. */
static Node *nd_ccast(CC *C, Tok *t, Type *ty, Node *a) {
    a = nd_rval(C, a);
    if (ty->kind == VOID) return nd_new(C, N_CAST, t, ty, a, NULL);
    if (ty->kind == VEC || a->ty->kind == VEC) {
        if (!C->host && ty->kind == VEC && a->ty->kind != VEC && ty_isarith(a->ty)) return nd_conv(C, t, a, ty, "cast");
        if (ty_same(ty, a->ty, 0)) return a;
        if (C->host && a->ty->kind != STRUCT && a->ty->kind != VOID && ty_size(C, t, ty) == ty_size(C, t, a->ty)) return nd_new(C, N_BITS, t, ty_plain(C, ty), a, NULL); /* the same bytes */
        cc_error(C, t, "cannot cast '%s' to '%s'; use convert_ or as_", ty_str(C, a->ty), ty_str(C, ty));
    }
    if (ty->kind == PTR) {
        if (a->ty->kind == PTR && a->ty->base->as != ty->base->as) cc_error(C, t, "a cast cannot change the address space: '%s' to '%s'", ty_str(C, a->ty), ty_str(C, ty));
        if (a->ty->kind == PTR || ty_isint(a->ty)) return nd_cast(C, t, a, ty);
    } else if (a->op == N_MEMBER && a->bits && ty_isint(ty) && ty->kind == a->ty->kind) return nd_new(C, N_CAST, t, ty_plain(C, ty), a, NULL); /* no longer a bit-field */
    else if (ty_isarith(ty) && (ty_isarith(a->ty) || (a->ty->kind == PTR && ty_isint(ty)))) return nd_cast(C, t, a, ty);
    else if (ty->kind == STRUCT && a->ty->kind == STRUCT && a->ty->rec == ty->rec) return a;
    else if (C->host && ty->kind == STRUCT && ty->rec->isunion) return ph_tounion(C, t, ty, a);
    cc_error(C, t, "cannot cast '%s' to '%s'", ty_str(C, a->ty), ty_str(C, ty));
    return a;
}

static Node *nd_deref(CC *C, Tok *t, Node *a) {
    a = nd_rval(C, a);
    if (a->ty->kind != PTR || a->ty->base->kind == VOID) cc_error(C, t, "'%s' cannot be dereferenced", ty_str(C, a->ty));
    return nd_new(C, N_DEREF, t, a->ty->base, a, NULL);
}

static void nd_take(Node *n) { while (n->op == N_MEMBER || n->op == N_SWZ) n = n->a; if (n->op == N_VAR || n->op == N_COMPLIT) n->sym->addrtaken = 1; }

static Node *nd_addr(CC *C, Tok *t, Node *a) {
    if (a->ty->kind == FUNC) return nd_rval(C, a);
    if (a->op == N_MEMBER && a->bits) cc_error(C, t, "a bit-field has no address");
    if (!nd_islval(a)) cc_error(C, t, "this has no address");
    if (a->op == N_SWZ && ty_lanes(a->ty) > 1) cc_error(C, t, "several components have no address");
    if (a->op == N_DEREF) return nd_rval(C, a->a);
    nd_take(a);
    return nd_new(C, N_ADDR, t, ty_ptr(C, a->ty), a, NULL);
}
