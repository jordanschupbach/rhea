/* IR to C, which our own compiler for this computer turns into machine code. The code calls nothing but
   the math functions, which the CPU device passes by name. A kernel becomes
     void k_NAME(struct W *w, char *args)
   and runs a whole work-group, or one work-item if the kernel has barriers. */

static const char ec_head[] =
    "typedef signed char I8; typedef unsigned char U8; typedef short I16; typedef unsigned short U16; typedef int I32; typedef unsigned U32;\n"
    "typedef long long I64; typedef unsigned long long U64; typedef float F32; typedef double F64;\n"
    "struct W { U64 lid[3], group[3], lsize[3], ngroups[3], offset[3], dim, printf; char *local; void (*barrier)(struct W *); };\n"
    "static inline F32 bf(I32 x) { union { I32 i; F32 f; } u; u.i = x; return u.f; }\n"
    "static inline I32 fb(F32 x) { union { I32 i; F32 f; } u; u.f = x; return u.i; }\n"
    "static inline F64 bd(I64 x) { union { I64 i; F64 f; } u; u.i = x; return u.f; }\n"
    "static inline I64 db(F64 x) { union { I64 i; F64 f; } u; u.f = x; return u.i; }\n"
    "static inline F32 h2f(I32 h) { U32 s = ((U32)h & 0x8000) << 16, e = (U32)h >> 10 & 31, m = (U32)h & 1023; return !e ? bf((I32)((U32)fb((F32)m * 0x1p-24f) | s)) : bf((I32)(s | (e == 31 ? 0x7f800000 | (m ? 0x400000 : 0) : (e + 112) << 23) | m << 13)); }\n"
    "static inline I32 f2h(F32 x) { U32 b = (U32)fb(x), s = b >> 16 & 0x8000, a = b & 0x7fffffff; if (a > 0x7f800000) return (I32)(s | 0x7e00); if (a >= 0x477ff000) return (I32)(s | 0x7c00);\n"
    "  if (a < 0x38800000) return (I32)(s | ((U32)fb(bf((I32)a) + 0.5f) - 0x3f000000)); return (I32)(s | (a - 0x38000000 + 0xfff + (a >> 13 & 1)) >> 13); }\n"
    "static inline I32 div32(I32 a, I32 b) { return b ? (I32)((I64)a / b) : 0; }\n"
    "static inline I32 rem32(I32 a, I32 b) { return b ? (I32)((I64)a % b) : 0; }\n"
    "static inline I64 div64(I64 a, I64 b) { return !b ? 0 : b == -1 ? (I64)(0 - (U64)a) : a / b; }\n"
    "static inline I64 rem64(I64 a, I64 b) { return !b || b == -1 ? 0 : a % b; }\n"
    "static inline U64 mulhu(U64 a, U64 b) { U64 al = (U32)a, ah = a >> 32, bl = (U32)b, bh = b >> 32, t = al * bl, u = ah * bl + (t >> 32), v = al * bh + (U32)u; return ah * bh + (u >> 32) + (v >> 32); }\n"
    "static inline I64 mulhs(I64 a, I64 b) { return (I64)(mulhu((U64)a, (U64)b) - (a < 0 ? (U64)b : 0) - (b < 0 ? (U64)a : 0)); }\n"
    "static inline F32 minf(F32 a, F32 b) { return a != a ? b : b < a ? b : a; }\nstatic inline F32 maxf(F32 a, F32 b) { return a != a ? b : a < b ? b : a; }\n"
    "static inline F64 mind(F64 a, F64 b) { return a != a ? b : b < a ? b : a; }\nstatic inline F64 maxd(F64 a, F64 b) { return a != a ? b : a < b ? b : a; }\n";

static void ec_const(Buf *b, int64_t v, int ty) {
    if (ty == I32) { if ((int32_t)v == INT32_MIN) buf_f(b, "(-2147483647 - 1)"); else buf_f(b, "%d", (int)(int32_t)v); }
    else if (v == INT64_MIN) buf_f(b, "(-9223372036854775807LL - 1)");
    else buf_f(b, "%lldLL", (long long)v);
}

static void ec_global(CC *C, Buf *b, int n) { /* its data as numbers of 8 bytes; addresses are filled in by the init function */
    Global *g = &C->glob[n];
    int64_t i, w = (g->size + 7) / 8;
    buf_f(b, "static %s U64 g%d[%d] = {", g->nrel ? "" : "const", n, (int)(w ? w : 1));
    for (i = 0; i < w; i++) {
        uint64_t v = 0;
        memcpy(&v, g->data + i * 8, (size_t)(g->size - i * 8 < 8 ? g->size - i * 8 : 8));
        buf_f(b, "%s0x%llxULL", i ? "," : "", (unsigned long long)v);
    }
    buf_f(b, "};\n");
}

static void ec_ins(CC *C, Buf *b, Ins *i, int barrier) {
    static const char *const ty[] = {"", "I8", "U8", "I16", "U16", "I32", "U32", "I64", "U64", "F32", "F64"};
    static const char *const ops[] = {"+", "-", "*", "/", "%", "&", "|", "^", "<<", ">>", "==", "!=", "<", "<=", ">", ">="};
    int t = i->op <= O_NOT ? i->mt : i->ty, wide = ir_class(t) == I64;
    const char *T = ty[t], *U = wide ? "U64" : "U32", *S = wide ? "I64" : "I32";
    (void)C;
    if (i->op != I_LABEL) buf_f(b, "  ");
    switch (i->op) {
    case O_ADD: case O_SUB: case O_MUL:
        if (t >= F32) buf_f(b, "r%d = r%d %s r%d;\n", i->d, i->a, ops[i->op], i->b);
        else buf_f(b, "r%d = (%s)((%s)r%d %s (%s)r%d);\n", i->d, S, U, i->a, ops[i->op], U, i->b);
        break;
    case O_DIV: case O_REM:
        if (t >= F32) buf_f(b, "r%d = r%d / r%d;\n", i->d, i->a, i->b);
        else if (t == I32 || t == I64) buf_f(b, "r%d = %s%d(r%d, r%d);\n", i->d, i->op == O_DIV ? "div" : "rem", wide ? 64 : 32, i->a, i->b);
        else buf_f(b, "r%d = r%d ? (%s)((%s)r%d %s (%s)r%d) : 0;\n", i->d, i->b, S, U, i->a, ops[i->op], U, i->b);
        break;
    case O_AND: case O_OR: case O_XOR: buf_f(b, "r%d = r%d %s r%d;\n", i->d, i->a, ops[i->op], i->b); break;
    case O_SHL: buf_f(b, "r%d = (%s)((%s)r%d << r%d);\n", i->d, S, U, i->a, i->b); break;
    case O_SHR: buf_f(b, "r%d = (%s)((%s)r%d >> r%d);\n", i->d, S, T, i->a, i->b); break;
    case O_EQ: case O_NE: case O_LT: case O_LE: case O_GT: case O_GE: buf_f(b, "r%d = (%s)r%d %s (%s)r%d;\n", i->d, T, i->a, ops[i->op], T, i->b); break;
    case O_NEG: if (t >= F32) buf_f(b, "r%d = -r%d;\n", i->d, i->a); else buf_f(b, "r%d = (%s)(0 - (%s)r%d);\n", i->d, S, U, i->a); break;
    case O_NOT: buf_f(b, "r%d = ~r%d;\n", i->d, i->a); break;
    case I_LABEL: buf_f(b, "l%d:;\n", (int)i->u.i); break;
    case I_JMP: buf_f(b, "goto l%d;\n", (int)i->u.i); break;
    case I_BR: buf_f(b, "if (r%d) goto l%d;\n", i->a, (int)i->u.i); break;
    case I_BRZ: buf_f(b, "if (!r%d) goto l%d;\n", i->a, (int)i->u.i); break;
    case I_RET: buf_f(b, ";\n"); break;
    case I_MOV: buf_f(b, "r%d = r%d;\n", i->d, i->a); break;
    case I_ICONST: buf_f(b, "r%d = ", i->d); ec_const(b, i->u.i, i->ty); buf_f(b, ";\n"); break;
    case I_FCONST:
        if (i->ty == F32) { float f = (float)i->u.f; int32_t v; memcpy(&v, &f, 4); if (isfinite(f)) buf_f(b, "r%d = %af;\n", i->d, (double)f); else { buf_f(b, "r%d = bf(", i->d); ec_const(b, v, I32); buf_f(b, ");\n"); } }
        else { int64_t v; memcpy(&v, &i->u.f, 8); if (isfinite(i->u.f)) buf_f(b, "r%d = %a;\n", i->d, i->u.f); else { buf_f(b, "r%d = bd(", i->d); ec_const(b, v, I64); buf_f(b, ");\n"); } }
        break;
    case I_SLOT: buf_f(b, "r%d = (I64)s%d;\n", i->d, (int)i->u.i); break;
    case I_LOCAL: buf_f(b, "r%d = (I64)w->local + %d;\n", i->d, (int)i->u.i); break;
    case I_GLOBAL: buf_f(b, "r%d = (I64)g%d;\n", i->d, (int)i->u.i); break;
    case I_ARG: buf_f(b, "r%d = *(%s *)(A + %d);\n", i->d, ty[i->mt], (int)i->u.i); break;
    case I_CTX:
        if (i->u.i < CX_GROUP && !barrier) buf_f(b, "r%d = L%d;\n", i->d, (int)i->u.i);
        else if (i->u.i < CX_DIM) { static const char *const f[] = {"lid", "group", "lsize", "ngroups", "offset"}; buf_f(b, "r%d = w->%s[%d];\n", i->d, f[i->u.i / 3], (int)i->u.i % 3); }
        else buf_f(b, "r%d = w->%s;\n", i->d, i->u.i == CX_DIM ? "dim" : "printf");
        break;
    case I_SEL: buf_f(b, "r%d = r%d ? r%d : r%d;\n", i->d, i->a, i->b, i->c); break;
    case I_EXT: buf_f(b, "r%d = (%s)r%d;\n", i->d, ty[i->mt], i->a); break;
    case I_CVT: buf_f(b, "r%d = (%s)(%s)r%d;\n", i->d, T, ty[i->mt], i->a); break;
    case I_BITS: buf_f(b, "r%d = %s(r%d);\n", i->d, i->ty == F32 ? "bf" : i->ty == F64 ? "bd" : i->ty == I32 ? "fb" : "db", i->a); break;
    case I_LOAD: buf_f(b, "r%d = *(%s%s *)(r%d + %lldLL);\n", i->d, i->vol ? "volatile " : "", ty[i->mt], i->a, (long long)i->u.i); break;
    case I_STORE: buf_f(b, "*(%s%s *)(r%d + %lldLL) = (%s)r%d;\n", i->vol ? "volatile " : "", ty[i->mt], i->a, (long long)i->u.i, ty[i->mt], i->b); break;
    case I_ATOM: {
        static const char *const f[] = {"add", "sub", "", "", "", "", "and", "or", "xor"};
        const char *m = ty[i->mt];
        int minmax = i->sub == AT_MIN || i->sub == AT_MAX;
        if (i->mt >= F32) { /* until nobody has changed it in between */
            const char *u = ty[i->mt == F32 ? U32 : U64], *is = i->mt == F32 ? "bf" : "bd", *as = i->mt == F32 ? "fb" : "db";
            buf_f(b, "{ %s *p = (%s *)r%d, o = *(volatile %s *)p; %s e, n, v = r%d; do { e = %s(o); n = ", u, u, i->a, u, m, i->b, is);
            if (minmax) buf_f(b, "v %s e || e != e ? v : e", i->sub == AT_MIN ? "<" : ">"); else buf_f(b, "e + v");
            buf_f(b, "; } while (!__atomic_compare_exchange_n(p, &o, (%s)%s(n), 0, 5, 5)); r%d = e; }\n", u, as, i->d);
            break;
        }
        if (i->as == RH_LOCAL) { /* the work-items of a group take turns on one thread */
            buf_f(b, "{ %s *p = (%s *)r%d, o = *p, v = (%s)r%d; ", m, m, i->a, m, i->b);
            if (i->sub == AT_CAS) buf_f(b, "if (o == v) *p = (%s)r%d;", m, i->c);
            else if (i->sub == AT_XCHG) buf_f(b, "*p = v;");
            else if (minmax) buf_f(b, "if (v %s o) *p = v;", i->sub == AT_MIN ? "<" : ">");
            else buf_f(b, "*p = (%s)((%s)o %s (%s)v);", m, U, ops[i->sub == AT_ADD ? O_ADD : i->sub == AT_SUB ? O_SUB : i->sub == AT_AND ? O_AND : i->sub == AT_OR ? O_OR : O_XOR], U);
            buf_f(b, " r%d = (%s)o; }\n", i->d, S);
        } else if (i->sub == AT_CAS) buf_f(b, "{ %s e = (%s)r%d; __atomic_compare_exchange_n((%s *)r%d, &e, (%s)r%d, 0, 5, 5); r%d = (%s)e; }\n", m, m, i->b, m, i->a, m, i->c, i->d, S);
        else if (i->sub == AT_XCHG) buf_f(b, "r%d = (%s)__atomic_exchange_n((%s *)r%d, (%s)r%d, 5);\n", i->d, S, m, i->a, m, i->b);
        else if (minmax) buf_f(b, "{ %s *p = (%s *)r%d, o = *(volatile %s *)p, v = (%s)r%d; while (v %s o && !__atomic_compare_exchange_n(p, &o, v, 0, 5, 5)) {} r%d = (%s)o; }\n", m, m, i->a, m, m, i->b, i->sub == AT_MIN ? "<" : ">", i->d, S);
        else buf_f(b, "r%d = (%s)__atomic_fetch_%s((%s *)r%d, (%s)r%d, 5);\n", i->d, S, f[i->sub], m, i->a, m, i->b);
        break;
    }
    case I_BARRIER: buf_f(b, "w->barrier(w);\n"); break;
    case I_FENCE: if (i->u.i & 2) buf_f(b, "__atomic_thread_fence(5);\n"); else buf_f(b, ";\n"); break;
    case I_MULHI:
        if (wide) buf_f(b, "r%d = (I64)mulh%s(r%d, r%d);\n", i->d, i->mt == U64 ? "u" : "s", i->a, i->b);
        else if (i->mt == U32) buf_f(b, "r%d = (I32)((U64)(U32)r%d * (U32)r%d >> 32);\n", i->d, i->a, i->b);
        else buf_f(b, "r%d = (I32)((I64)r%d * r%d >> 32);\n", i->d, i->a, i->b);
        break;
    case I_CLZ: if (i->mt == U64) buf_f(b, "r%d = r%d ? __builtin_clzll(r%d) : 64;\n", i->d, i->a, i->a); else buf_f(b, "r%d = r%d ? __builtin_clz(r%d) : 32;\n", i->d, i->a, i->a); break;
    case I_F2H: buf_f(b, "r%d = f2h(r%d);\n", i->d, i->a); break;
    case I_H2F: buf_f(b, "r%d = h2f(r%d);\n", i->d, i->a); break;
    case I_POPC: buf_f(b, "r%d = __builtin_popcount%s(r%d);\n", i->d, i->mt == U64 ? "ll" : "", i->a); break;
    case I_MATH: {
        const char *f = i->ty == F32 ? "f" : "";
        switch (i->sub) {
        case M_SQRT: buf_f(b, "r%d = __builtin_sqrt%s(r%d);\n", i->d, f, i->a); break;
        case M_FABS: if (*f) buf_f(b, "r%d = bf(fb(r%d) & 0x7fffffff);\n", i->d, i->a); else buf_f(b, "r%d = bd(db(r%d) & 0x7fffffffffffffffLL);\n", i->d, i->a); break;
        case M_COPYSIGN:
            if (*f) buf_f(b, "r%d = bf((I32)((fb(r%d) & 0x7fffffffU) | (fb(r%d) & 0x80000000U)));\n", i->d, i->a, i->b);
            else buf_f(b, "r%d = bd((I64)((db(r%d) & 0x7fffffffffffffffULL) | (db(r%d) & 0x8000000000000000ULL)));\n", i->d, i->a, i->b);
            break;
        case M_FMIN: case M_FMAX: buf_f(b, "r%d = %s%s(r%d, r%d);\n", i->d, i->sub == M_FMIN ? "min" : "max", *f ? "f" : "d", i->a, i->b); break;
        default:
            buf_f(b, "r%d = %s%s(r%d", i->d, mathfn[i->sub].name, f, i->a);
            if (mathfn[i->sub].n > 1) buf_f(b, ", r%d", i->b);
            if (mathfn[i->sub].n > 2) buf_f(b, ", r%d", i->c);
            buf_f(b, ");\n");
        }
        break;
    }
    }
}

static void ec_func(CC *C, Buf *b, rh_Kernel *k) {
    static const char *const names[] = {"I32", "I64", "F32", "F64"};
    Func *f = C->fnv[k->fn];
    int i, j, n, loops = !k->barrier;
    char typ[8];
    buf_f(b, "void k_%s(struct W *w, char *A) {\n", f->name);
    for (j = 0; j < 4; j++) {
        static const uint8_t cls[] = {I32, I64, F32, F64};
        sprintf(typ, "%s ", names[j]);
        for (n = 0, i = 1; i < f->nreg; i++) if (f->reg[i] == cls[j]) buf_f(b, "%s%sr%d", n % 16 ? ", " : n ? ";\n  " : "  ", n % 16 ? "" : typ, i), n++;
        if (n) buf_f(b, ";\n");
    }
    for (i = 0; i < f->nslot; i++) buf_f(b, "  _Alignas(16) char s%d[%lld];\n", i, (long long)f->slot[i].size);
    for (i = 0; i < f->nins; i++) if (f->ins[i].op == I_ARG) ec_ins(C, b, &f->ins[i], !loops); /* the same for every work-item */
    if (loops) buf_f(b, "  U64 L0, L1, L2, N0 = w->lsize[0], N1 = w->lsize[1], N2 = w->lsize[2];\n  for (L2 = 0; L2 < N2; L2++) for (L1 = 0; L1 < N1; L1++) for (L0 = 0; L0 < N0; L0++) {\n");
    for (i = 0; i < f->nins; i++) if (f->ins[i].op != I_ARG) ec_ins(C, b, &f->ins[i], !loops);
    buf_f(b, loops ? "  }\n}\n" : "}\n");
}

static void glob_closure(CC *C) { /* what is used by used data is used */
    int i, j, r;
    for (j = 1; j; ) for (j = 0, i = 0; i < C->nglob; i++) if (C->glob[i].used)
        for (r = 0; r < C->glob[i].nrel; r++) if (!C->glob[C->glob[i].rel[r].global].used) C->glob[C->glob[i].rel[r].global].used = j = 1;
}

char *rh_emit_c(rh_Module *m) {
    CC *C = m->priv;
    Buf b = {0};
    int i, j;
    buf_put(&b, ec_head, sizeof ec_head - 1);
    for (i = 0; i < M_END; i++) if (i != M_SQRT && i != M_FABS && i < M_NSIN) {
        const char *n = mathfn[i].name;
        int k = mathfn[i].n;
        buf_f(&b, "F32 %sf(F32%s%s); F64 %s(F64%s%s);\n", n, k > 1 ? ", F32" : "", k > 2 ? ", F32" : "", n, k > 1 ? ", F64" : "", k > 2 ? ", F64" : "");
    }
    glob_closure(C);
    for (i = 0; i < C->nglob; i++) if (C->glob[i].used) ec_global(C, &b, i);
    buf_f(&b, "void k__init(void) {\n");
    for (i = 0; i < C->nglob; i++) if (C->glob[i].used) for (j = 0; j < C->glob[i].nrel; j++) {
        Reloc *r = &C->glob[i].rel[j];
        buf_f(&b, "  *(U64 *)((char *)g%d + %lld) = (U64)g%d + %lldLL;\n", i, (long long)r->off, r->global, (long long)r->add);
    }
    buf_f(&b, "}\n");
    for (i = 0; i < m->nkernel; i++) ec_func(C, &b, &m->kernel[i]);
    return b.p;
}
