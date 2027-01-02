/* IR to machine code for x86-64 with AVX-512 or AVX2. x64_plan.c decides what goes where.

   The code of a kernel is
     uint64_t f(struct W *w, char *args, char *frame, uint64_t resume, uint32_t lanes)
   and runs up to 16 work-items (with AVX2: 8), those from w->lid[0] on whose bit in lanes is set; or, made for one lane, one. At a
   barrier it keeps its registers in the frame and returns the number of the barrier, to
   be called again with it as resume when all others came as far. At the end it returns 0.

   Registers: rbp the frame; rax rcx rdx, zmm0-5 and k2-k6 passing; k1 the active lanes of
   the block, k7 = k1 >> 8 for the upper half of vectors of 64 bit numbers. */
#include "x64_plan.c"
#include "x64_tidy.c"

enum { RAX, RCX, RDX, RBX, RSP, RBP };
enum { CC_B = 2, CC_AE, CC_E, CC_NE, CC_BE, CC_A, CC_L = 12, CC_GE, CC_LE, CC_G };
enum { P0, P66, PF3, PF2 };

/* ---- encoding ---- */

static void xb(X64 *X, int v) { char c = (char)v; buf_put(&X->code, &c, 1); }
static void x4(X64 *X, int64_t v) { int32_t i = (int32_t)v; buf_put(&X->code, (char *)&i, 4); }

/* op: the last byte; 0x100: after 0F; prefix << 16; 0x200: byte registers */
static void g_enc(X64 *X, int w, int op, int reg, int rm) {
    int rex = w << 3 | (reg >> 3 & 1) << 2 | (rm >> 3 & 1);
    if (op >> 16) xb(X, op >> 16);
    if (rex || op & 0x200) xb(X, 0x40 | rex);
    if (op & 0x100) xb(X, 0x0f);
    xb(X, op);
}
static void x_modmem(X64 *X, int reg, int base, int64_t disp) {
    if (disp != (int32_t)disp) x_bail(X, "an offset too large");
    xb(X, 0x80 | (reg & 7) << 3 | (base & 7));
    if ((base & 7) == RSP) xb(X, 0x24);
    x4(X, disp);
}
static void g_rr(X64 *X, int w, int op, int reg, int rm) { g_enc(X, w, op, reg, rm); xb(X, 0xc0 | (reg & 7) << 3 | (rm & 7)); }
static void g_rm(X64 *X, int w, int op, int reg, int base, int64_t disp) { g_enc(X, w, op, reg, base); x_modmem(X, reg, base, disp); }
static void g_ri(X64 *X, int w, int ext, int rm, int64_t v) { g_enc(X, w, 0x81, 0, rm); xb(X, 0xc0 | ext << 3 | (rm & 7)); x4(X, v); }
static void g_shi(X64 *X, int w, int ext, int rm, int n) { g_enc(X, w, 0xc1, 0, rm); xb(X, 0xc0 | ext << 3 | (rm & 7)); xb(X, n); }
static void g_movr(X64 *X, int w, int d, int s) { if (d != s) g_rr(X, w, 0x8b, d, s); }
static void g_imm(X64 *X, int w, int d, int64_t v) {
    if (!w || v == (int64_t)(uint32_t)v) { g_enc(X, 0, 0xb8 | (d & 7), 0, d); x4(X, v); }
    else if (v == (int32_t)v) { g_enc(X, 1, 0xc7, 0, d); xb(X, 0xc0 | (d & 7)); x4(X, v); }
    else { g_enc(X, 1, 0xb8 | (d & 7), 0, d); buf_put(&X->code, (char *)&v, 8); }
}
static void g_storei(X64 *X, int64_t disp, int32_t v) { g_enc(X, 0, 0xc7, 0, RBP); x_modmem(X, 0, RBP, disp); x4(X, v); }

static int x_label(X64 *X) { XGROW(X->lab, X->nlab, X->clab); X->lab[X->nlab] = -1; return X->nlab++; }
static void x_here(X64 *X, int l) { X->lab[l] = (int)X->code.n; }
static void x_ref(X64 *X, int l) { XGROW(X->fix, X->nfix, X->cfix); X->fix[X->nfix].pos = (int)X->code.n; X->fix[X->nfix++].lab = l; x4(X, 0); }
static void x_jmp(X64 *X, int l) { xb(X, 0xe9); x_ref(X, l); }
static void x_jcc(X64 *X, int cc, int l) { xb(X, 0x0f); xb(X, 0x80 | cc); x_ref(X, l); }

typedef struct { int kind, r; int64_t disp; } Rm; /* 0: register r; 1: r + disp; 2: constant at r; 3: zmm r as addresses, + disp */
static Rm m_z(int r) { Rm m; m.kind = 0; m.r = r; m.disp = 0; return m; }
static Rm m_at(int r, int64_t disp) { Rm m; m.kind = 1; m.r = r; m.disp = disp; return m; }
static Rm m_pool(int at) { Rm m; m.kind = 2; m.r = at; m.disp = 0; return m; }
static Rm m_each(int r, int64_t disp) { Rm m; m.kind = 3; m.r = r; m.disp = disp; return m; }

static void x_rm(X64 *X, int reg, Rm m, int imm) { /* what follows the opcode */
    if (m.kind == 0) xb(X, 0xc0 | (reg & 7) << 3 | (m.r & 7));
    else if (m.kind == 1) x_modmem(X, reg, m.r, m.disp);
    else if (m.kind == 2) {
        xb(X, (reg & 7) << 3 | 5);
        XGROW(X->pfix, X->npfix, X->cpfix);
        X->pfix[X->npfix].pos = (int)X->code.n; X->pfix[X->npfix].lab = m.r; X->pfix[X->npfix++].tail = imm >= 0;
        x4(X, 0);
    } else {
        if (m.disp != (int32_t)m.disp) x_bail(X, "an offset too large");
        xb(X, (reg & 7) << 3 | 4); xb(X, (m.r & 7) << 3 | 5); x4(X, m.disp);
    }
    if (imm >= 0) xb(X, imm);
}
static void a_ev(X64 *X, int map, int pp, int w, int op, int reg, int vv, Rm m, int k, int z, int L, int imm);

static void ev(X64 *X, int map, int pp, int w, int op, int reg, int vv, Rm m, int k, int z, int L, int bc, int imm) {
    if (X->avx2) { a_ev(X, map, pp, w, op, reg, vv, m, k, z, L, imm); return; }
    if (!k) z = 0;
    int B = m.kind == 2 || m.kind == 3 ? 0 : m.r >> 3 & 1, x = m.kind == 0 ? m.r >> 4 & 1 : m.kind == 3 ? m.r >> 3 & 1 : 0;
    int V = m.kind == 3 ? m.r >> 4 & 1 : vv >> 4 & 1;
    xb(X, 0x62);
    xb(X, !(reg >> 3 & 1) << 7 | !x << 6 | !B << 5 | !(reg >> 4 & 1) << 4 | map);
    xb(X, w << 7 | (~vv & 15) << 3 | 4 | pp);
    xb(X, z << 7 | L << 5 | bc << 4 | !V << 3 | k);
    xb(X, op);
    x_rm(X, reg, m, imm);
}
static void vx(X64 *X, int map, int pp, int w, int L, int op, int reg, int vv, int rm) { /* mask registers */
    xb(X, 0xc4); xb(X, !(reg >> 3 & 1) << 7 | 0x40 | !(rm >> 3 & 1) << 5 | map); xb(X, w << 7 | (~vv & 15) << 3 | L << 2 | pp);
    xb(X, op); xb(X, 0xc0 | (reg & 7) << 3 | (rm & 7));
}
static void k_mem(X64 *X, int op, int k, int64_t disp) { xb(X, 0xc4); xb(X, 0xe1); xb(X, 0x78); xb(X, op); x_modmem(X, k, RBP, disp); }
static void a_kload(X64 *X, int k, int64_t disp); static void a_kfrom(X64 *X, int k, int r); static void a_kto(X64 *X, int r, int k); static void a_kop(X64 *X, int op, int d, int a, int b);
static void a_khi(X64 *X, int d, int s); static void a_ktest(X64 *X, int k); static void a_kjoin(X64 *X, int d, int hi, int lo); static void a_kmov(X64 *X, int d, int s);
static void k_load(X64 *X, int k, int64_t disp) { if (X->avx2) a_kload(X, k, disp); else k_mem(X, 0x90, k, disp); }
static void k_mov(X64 *X, int d, int s) { if (d == s) return; if (X->avx2) a_kmov(X, d, s); else vx(X, 1, P0, 0, 0, 0x90, d, 0, s); }
static void k_fromg(X64 *X, int k, int r) { if (X->avx2) a_kfrom(X, k, r); else vx(X, 1, P0, 0, 0, 0x92, k, 0, r); }
static void k_tog(X64 *X, int r, int k) { if (X->avx2) a_kto(X, r, k); else vx(X, 1, P0, 0, 0, 0x93, r, 0, k); }
enum { K_AND = 0x41, K_ANDN = 0x42, K_OR = 0x45 };
static void k_op(X64 *X, int op, int d, int a, int b) { if (X->avx2) a_kop(X, op, d, a, b); else vx(X, 1, P0, 0, 1, op, d, a, b); }
static void k_hi(X64 *X, int d, int s) { if (X->avx2) a_khi(X, d, s); else { vx(X, 3, P66, 1, 0, 0x30, d, 0, s); xb(X, 8); } }
static void k_test(X64 *X, int k) { if (X->avx2) a_ktest(X, k); else vx(X, 1, P0, 0, 0, 0x98, k, 0, k); } /* zero if no lane is in k */
static void k_join(X64 *X, int d, int hi, int lo) { if (X->avx2) a_kjoin(X, d, hi, lo); else vx(X, 1, P66, 0, 1, 0x4b, d, hi, lo); }

/* ---- constants ---- */

static int x_pool(X64 *X, const void *p, int n) { /* aligned to its size */
    static const char zero[64];
    size_t i;
    for (i = 0; i + (size_t)n <= X->pool.n; i += (size_t)n) if (!memcmp(X->pool.p + i, p, (size_t)n)) return (int)i;
    if (X->pool.n % (size_t)n) buf_put(&X->pool, zero, (size_t)n - X->pool.n % (size_t)n);
    buf_put(&X->pool, p, (size_t)n);
    return (int)X->pool.n - n;
}
static void v_const(X64 *X, int wide, int d, uint64_t v) {
    uint32_t v4 = (uint32_t)v;
    if (!(wide ? v : v4)) { ev(X, 1, P66, 0, 0xef, d, d, m_z(d), 0, 0, 2, 0, -1); return; }
    ev(X, 2, P66, wide, wide ? 0x59 : 0x58, d, 0, m_pool(wide ? x_pool(X, &v, 8) : x_pool(X, &v4, 4)), 0, 0, 2, 0, -1);
}
static Rm m_iota(X64 *X, int wide, int h, int64_t k) { /* 0, k, 2k .. */
    union { int32_t i[16]; int64_t l[8]; } u;
    int j;
    if (wide) for (j = 0; j < XL / 2; j++) u.l[j] = (j + XL / 2 * h) * k; else for (j = 0; j < XL; j++) u.i[j] = (int32_t)(j * k);
    return m_pool(x_pool(X, &u, X->vb));
}

/* ---- AVX2 ---- */

/* Without AVX-512, 8 lanes run in step, in ymm registers. The code below is written for
   both: ev, and the k_ functions, translate. A mask k is then a vector in the frame, all
   bits of a lane set or none; ymm13 to ymm15 are for passing use here only. */
enum { T0 = 13, T1, T2 };
static int64_t k_at(int k) { return FR_A + 64 + 128 * (k >> 1) + 32 * (k & 1); } /* FR_A and those after it need but half of their place */

static void vex(X64 *X, int map, int pp, int w, int L, int op, int reg, int vv, Rm m, int imm) {
    int B = m.kind == 2 || m.kind == 3 ? 0 : m.r >> 3 & 1, x = m.kind == 3 ? m.r >> 3 & 1 : 0;
    xb(X, 0xc4); xb(X, !(reg >> 3 & 1) << 7 | !x << 6 | !B << 5 | map); xb(X, w << 7 | (~vv & 15) << 3 | L << 2 | pp); xb(X, op);
    x_rm(X, reg, m, imm);
}
#define V3(map, pp, op, d, a, b) vex(X, map, pp, 0, 1, op, d, a, m_z(b), -1)
#define V3I(map, pp, op, d, a, b, imm) vex(X, map, pp, 0, 1, op, d, a, m_z(b), imm)
#define VSH(wide, ext, d, s, n) vex(X, 1, P66, 0, 1, wide ? 0x73 : 0x72, ext, d, m_z(s), n)

static void a_ones(X64 *X, int d) { V3(1, P66, 0x76, d, d, d); }
static void a_zero(X64 *X, int d) { V3(1, P66, 0xef, d, d, d); }
static void a_kget(X64 *X, int d, int k, int wide) { if (wide) vex(X, 2, P66, 0, 1, 0x25, d, 0, m_at(RBP, k_at(k)), -1); else vex(X, 1, PF3, 0, 1, 0x6f, d, 0, m_at(RBP, k_at(k)), -1); }
static void a_kput(X64 *X, int k, int s) { vex(X, 1, PF3, 0, 1, 0x7f, s, 0, m_at(RBP, k_at(k)), -1); }
static void a_narrow(X64 *X, int d, int s, int t) { V3I(3, P66, 0x39, s, 0, t, 1); vex(X, 1, P0, 0, 0, 0xc6, d, s, m_z(t), 0x88); } /* the lower halves of 4 wide lanes */
static void a_kbits(X64 *X, int k, int s) { /* from a register with the bits in every lane; destroys T0, T1 */
    static const int32_t bit[8] = {1, 2, 4, 8, 16, 32, 64, 128};
    vex(X, 1, PF3, 0, 1, 0x6f, T1, 0, m_pool(x_pool(X, bit, 32)), -1);
    V3(1, P66, 0xdb, T0, s, T1); V3(1, P66, 0x76, T0, T0, T1);
    a_kput(X, k, T0);
}
static void a_set(X64 *X, int k, int s, int wide, int with) { /* k = s, only where with is set too; destroys T0, T1 */
    if (with) { a_kget(X, T1, with, wide); V3(1, P66, 0xdb, T0, s, T1); s = T0; }
    if (wide) { a_narrow(X, T0, s, T1); s = T0; }
    a_kput(X, k, s);
}

static void a_ev(X64 *X, int map, int pp, int w, int op, int reg, int vv, Rm m, int k, int z, int L, int imm) {
    int s = m.r, id = map << 8 | op;
    switch (id) {
    case 0x16f: case 0x17f: /* moves */
        if (!k) break;
        a_kget(X, T0, k, w);
        if (m.kind == 0) { if (z) V3(1, P66, 0xdb, reg, s, T0); else V3I(3, P66, 0x4a, reg, reg, s, T0 << 4); return; }
        if (op == 0x6f) { vex(X, 2, P66, w, 1, 0x8c, reg, T0, m, -1); if (!z) x_bail(X, "a masked load"); return; }
        if (m.kind == 1 && s == RBP) { vex(X, 1, PF3, 0, 1, 0x6f, T1, 0, m, -1); V3I(3, P66, 0x4a, T1, T1, reg, T0 << 4); vex(X, 1, PF3, 0, 1, 0x7f, T1, 0, m, -1); return; } /* our own: faster */
        vex(X, 2, P66, w, 1, 0x8e, reg, T0, m, -1);
        return;
    case 0x258: case 0x259: vex(X, 2, P66, 0, 1, op, reg, 0, m, -1); if (k) { a_kget(X, T0, k, op == 0x59); V3(1, P66, 0xdb, reg, reg, T0); } return;
    case 0x27c: vex(X, 1, P66, w, 0, 0x6e, T0, 0, m, -1); V3(2, P66, w ? 0x59 : 0x58, reg, 0, T0); return;
    case 0x17e: vex(X, 1, P66, w, 0, op, reg, 0, m, -1); return;
    case 0x33a: vex(X, 3, P66, 0, 1, 0x38, reg, vv, m, imm); return;
    case 0x33b: vex(X, 3, P66, 0, 1, 0x39, reg, 0, m, imm); return;
    case 0x264: a_kget(X, T0, k, w); V3I(3, P66, 0x4a, reg, vv, s, T0 << 4); return;
    case 0x227: V3(1, P66, 0xdb, T0, vv, s); a_zero(X, T1); V3(1, P66, 0x76, T0, T0, T1); a_ones(X, T1); V3(1, P66, 0xef, T0, T0, T1); a_kput(X, reg, T0); return;
    case 0x1c2: vex(X, 1, pp, 0, 1, op, T0, vv, m, imm); a_set(X, reg, T0, w, k); return;
    case 0x31e: case 0x31f: {
        int a = vv, b = s, not = imm == 4 || imm == 5 || imm == 2;
        if (op == 0x1e && imm != 0 && imm != 4) { v_const(X, w, T2, w ? 1ull << 63 : 1u << 31); V3(1, P66, 0xef, T0, a, T2); V3(1, P66, 0xef, T1, b, T2); a = T0; b = T1; }
        if (imm == 0 || imm == 4) { if (w) V3(2, P66, 0x29, T0, a, b); else V3(1, P66, 0x76, T0, a, b); }
        else { int swap = imm == 1 || imm == 5; if (w) V3(2, P66, 0x37, T0, swap ? b : a, swap ? a : b); else V3(1, P66, 0x66, T0, swap ? b : a, swap ? a : b); }
        if (not) { a_ones(X, T1); V3(1, P66, 0xef, T0, T0, T1); }
        a_set(X, reg, T0, w, k);
        return;
    }
    case 0x325:
        if (imm == 0x55) { a_ones(X, T0); V3(1, P66, 0xef, reg, s, T0); }
        else { V3(1, P66, 0xdf, T0, reg, vv); V3(1, P66, 0xdb, T1, reg, s); V3(1, P66, 0xeb, reg, T0, T1); } /* 0xac: reg chooses s, else vv */
        return;
    case 0x235: if (pp == PF3) { V3I(3, P66, 0x39, reg, 0, T0, 1); vex(X, 1, P0, 0, 0, 0xc6, s, reg, m_z(T0), 0x88); return; } break;
    case 0x240: /* 64 bit products from 32 bit ones */
        if (!w) break;
        VSH(1, 2, T0, vv, 32); V3(1, P66, 0xf4, T0, T0, s);
        VSH(1, 2, T1, s, 32); V3(1, P66, 0xf4, T1, T1, vv);
        V3(1, P66, 0xd4, T0, T0, T1); VSH(1, 6, T0, T0, 32);
        V3(1, P66, 0xf4, T1, vv, s); V3(1, P66, 0xd4, reg, T0, T1);
        return;
    case 0x172: /* shifts; vv is the result */
        if (!w || reg != 4) break;
        a_zero(X, T0); V3(2, P66, 0x37, T0, T0, s); VSH(1, 6, T0, T0, 64 - imm); VSH(1, 2, vv, s, imm); V3(1, P66, 0xeb, vv, vv, T0);
        return;
    case 0x246:
        if (!w) break;
        v_const(X, 1, T0, 1ull << 63); vex(X, 2, P66, 1, 1, 0x45, T1, T0, m, -1); vex(X, 2, P66, 1, 1, 0x45, T0, vv, m, -1);
        V3(1, P66, 0xef, T0, T0, T1); V3(1, P66, 0xfb, reg, T0, T1);
        return;
    case 0x17a:
        if (w) x_bail(X, "a conversion");
        if (pp == PF2) { /* uint to float: the halves, which are exact, and one sum */
            uint32_t c = 0x47800000; /* 65536 */
            a_zero(X, T1); V3I(3, P66, 0x0e, T1, T1, s, 0x55); VSH(0, 2, T0, s, 16);
            V3(1, P0, 0x5b, T0, 0, T0); V3(1, P0, 0x5b, T1, 0, T1);
            v_const(X, 0, T2, c); V3(1, P0, 0x59, T0, T0, T2); V3(1, P0, 0x58, reg, T0, T1);
        } else if (pp == PF3) { /* to double */
            v_const(X, 0, T0, 1u << 31); V3(1, P66, 0xef, T0, T0, s); V3(1, PF3, 0xe6, T0, 0, T0);
            v_const(X, 1, T1, 0x41e0000000000000ull); V3(1, P66, 0x58, reg, T0, T1);
        } else x_bail(X, "a conversion");
        return;
    case 0x178:
        if (pp != P0) x_bail(X, "a conversion");
        if (w) { /* double to uint: the lower bits of x + 2^52 */
            V3I(3, P66, 0x09, T0, 0, s, 11); v_const(X, 1, T1, 0x4330000000000000ull); V3(1, P66, 0x58, T0, T0, T1);
            a_narrow(X, reg, T0, T1);
        } else {
            v_const(X, 0, T1, 0x4f000000); V3I(1, P0, 0xc2, T0, s, T1, 0x1d); V3(1, P66, 0xdb, T1, T1, T0); V3(1, P0, 0x5c, T1, s, T1);
            V3(1, PF3, 0x5b, T1, 0, T1); VSH(0, 6, T0, T0, 31); V3(1, P66, 0xef, reg, T0, T1);
        }
        return;
    case 0x15b: case 0x1e6: if (w && !(op == 0xe6 && pp == P66)) x_bail(X, "a conversion"); break;
    case 0x291: case 0x293: a_kget(X, T0, k, w); vex(X, 2, P66, w, 1, op, reg, T0, m, -1); return; /* gather */
    case 0x276: case 0x236: case 0x2a1: case 0x2a3: case 0x244: case 0x255: x_bail(X, "not for AVX2");
    }
    if (k) x_bail(X, "a mask");
    (void)L;
    vex(X, map, pp, id == 0x245 || id == 0x247 || id == 0x2b8 ? w : 0, 1, op, reg, vv, m, imm);
}

/* Pairs are taken apart and put together by other instructions. */
static void a_split(X64 *X, int d, int a, int b, int q, int wide) { /* d = every second element of a and b, from q on */
    if (wide) V3(1, P66, 0x14 + q, d, a, b); else V3I(1, P0, 0xc6, d, a, b, q ? 0xdd : 0x88);
    vex(X, 3, P66, 1, 1, 0x00, d, 0, m_z(d), 0xd8);
}
static void a_merge(X64 *X, int d, int a, int b, int wide) { /* d and d + 1 = a0 b0 a1 b1 .. */
    V3(1, wide ? P66 : P0, 0x14, T0, a, b); V3(1, wide ? P66 : P0, 0x15, T1, a, b);
    V3I(3, P66, 0x46, d, T0, T1, 0x20); V3I(3, P66, 0x46, d + 1, T0, T1, 0x31);
}

static void a_kload(X64 *X, int k, int64_t disp) { vex(X, 2, P66, 0, 1, 0x58, T0, 0, m_at(RBP, disp), -1); a_kbits(X, k, T0); }
static void a_kfrom(X64 *X, int k, int r) { vex(X, 1, P66, 0, 0, 0x6e, T0, 0, m_z(r), -1); V3(2, P66, 0x58, T0, 0, T0); a_kbits(X, k, T0); }
static void a_kto(X64 *X, int r, int k) { a_kget(X, T0, k, 0); V3(1, P0, 0x50, r, 0, T0); }
static void a_kop(X64 *X, int op, int d, int a, int b) { a_kget(X, T0, a, 0); vex(X, 1, P66, 0, 1, op == K_AND ? 0xdb : op == K_ANDN ? 0xdf : 0xeb, T0, T0, m_at(RBP, k_at(b)), -1); a_kput(X, d, T0); }
static void a_khi(X64 *X, int d, int s) { vex(X, 1, PF3, 0, 0, 0x6f, T0, 0, m_at(RBP, k_at(s) + 16), -1); a_kput(X, d, T0); }
static void a_ktest(X64 *X, int k) { a_kget(X, T0, k, 0); V3(2, P66, 0x17, T0, 0, T0); }
static void a_kjoin(X64 *X, int d, int hi, int lo) { vex(X, 1, PF3, 0, 0, 0x6f, T0, 0, m_at(RBP, k_at(lo)), -1); vex(X, 3, P66, 0, 1, 0x38, T0, T0, m_at(RBP, k_at(hi)), 1); a_kput(X, d, T0); }
static void a_kmov(X64 *X, int d, int s) { a_kget(X, T0, s, 0); a_kput(X, d, T0); }

/* ---- vectors ---- */

static void v_op(X64 *X, int map, int pp, int w, int op, int d, int a, int b) { ev(X, map, pp, w, op, d, a, m_z(b), 0, 0, 2, 0, -1); }
static void v_mov(X64 *X, int d, int s) { if (d != s) ev(X, 1, P66, 0, 0x6f, d, 0, m_z(s), 0, 0, 2, 0, -1); }
static void v_load(X64 *X, int d, int base, int64_t disp) { ev(X, 1, PF3, 1, 0x6f, d, 0, m_at(base, disp), 0, 0, 2, 0, -1); }
static void v_save(X64 *X, int s, int base, int64_t disp) { ev(X, 1, PF3, 1, 0x7f, s, 0, m_at(base, disp), 0, 0, 2, 0, -1); }
static void v_hi(X64 *X, int d, int s) { ev(X, 3, P66, 1, 0x3b, s, 0, m_z(d), 0, 0, 2, 0, 1); }              /* ymm d = the upper half of s */
static void v_join(X64 *X, int d, int lo, int hi) { ev(X, 3, P66, 1, 0x3a, d, lo, m_z(hi), 0, 0, 2, 0, 1); } /* d = ymm lo, ymm hi */
static void v_fromg(X64 *X, int wide, int d, int r) { ev(X, 2, P66, wide, 0x7c, d, 0, m_z(r), 0, 0, 2, 0, -1); }
static void v_tog(X64 *X, int wide, int r, int s) { ev(X, 1, P66, wide, 0x7e, s, 0, m_z(r), 0, 0, 0, 0, -1); }
static void v_shi(X64 *X, int wide, int ext, int d, int s, int n) { ev(X, 1, P66, wide, wide || ext == 4 ? (ext == 4 ? 0x72 : 0x73) : 0x72, ext, d, m_z(s), 0, 0, 2, 0, n); } /* 2 right, 4 with sign, 6 left */

static XWeb *x_web(X64 *X, int v) { return &X->w[X->v[v].web]; }
static int k_real(X64 *X, int h) { if (!h) return 1; if (!X->hi) { k_hi(X, 7, 1); X->hi = 1; } return 7; }

static int k_half(X64 *X, int h) { return X->full && !X->b[X->cur].div ? 0 : k_real(X, h); } /* 0: all lanes, no mask */

static int g_src(X64 *X, int v, int s) { /* the scalar of v, that of lane 0; s: a register for passing use */
    XWeb *w = x_web(X, v);
    if (w->konst) { g_imm(X, w->cls == I64, s, X->ins[w->konst - 1].u.i); return s; }
    if (w->loc[0] >= 0) return w->loc[0];
    if (w->home < 0) { g_imm(X, 0, s, 0); return s; } /* never set */
    g_rm(X, w->cls == I64, 0x8b, s, RBP, w->home);
    return s;
}
static void g_get(X64 *X, int v, int s) { g_movr(X, x_web(X, v)->cls == I64, s, g_src(X, v, s)); }

static int v_src(X64 *X, int v, int h, int s) { /* half h of the vector of v, in s if it has to be made */
    XWeb *w = x_web(X, v);
    int wide = x_wide(w->cls), r;
    if (w->konst) {
        Ins *i = &X->ins[w->konst - 1];
        uint64_t bits = 0;
        if (i->op == I_ICONST) bits = (uint64_t)i->u.i; else if (wide) memcpy(&bits, &i->u.f, 8); else { float f = (float)i->u.f; memcpy(&bits, &f, 4); }
        v_const(X, wide, s, bits);
        return s;
    }
    if (!x_isg(w)) {
        if (w->sh != SH_V) h = 0;
        if (w->loc[h] >= 0) return w->loc[h];
        if (w->home < 0) { v_const(X, 0, s, 0); return s; }
        v_load(X, s, RBP, w->home + 64 * h);
        return s;
    }
    r = g_src(X, v, RCX); /* not rax: it may hold an address */
    v_fromg(X, wide, s, r);
    if (w->sh == SH_S) ev(X, 1, P66, wide, wide ? 0xd4 : 0xfe, s, s, m_iota(X, wide, h, X->v[v].k), 0, 0, 2, 0, -1);
    return s;
}

static int v_masked(X64 *X, XWeb *w) { return w->mask && X->b[X->cur].div; }
static int v_dst(X64 *X, XWeb *w, int h, int s) { return !x_isg(w) && w->loc[w->sh == SH_V ? h : 0] >= 0 && !v_masked(X, w) ? w->loc[w->sh == SH_V ? h : 0] : s; }
static void v_put(X64 *X, XWeb *w, int h, int r) { /* the result is in r */
    int wide = x_wide(w->cls), k = 0;
    if (x_isg(w)) { /* calculated as a vector of equal numbers */
        if (h) return;
        if (w->loc[0] >= 0) v_tog(X, wide, w->loc[0], r);
        else { v_tog(X, wide, RAX, r); g_rm(X, wide, 0x89, RAX, RBP, w->home); }
        return;
    }
    if (w->sh != SH_V && h) return;
    if (v_masked(X, w)) k = k_half(X, h && wide);
    if (w->loc[h] >= 0) { if (w->loc[h] != r) ev(X, 1, P66, wide, 0x6f, w->loc[h], 0, m_z(r), k, 0, 2, 0, -1); }
    else ev(X, 1, PF3, wide, 0x7f, r, 0, m_at(RBP, w->home + 64 * h), k, 0, 2, 0, -1);
}
static int x_halves(XWeb *w) { return w->sh == SH_V && x_wide(w->cls) ? 2 : 1; }

static void g_put(X64 *X, int v, int r) { /* the scalar r is the value v: that of lane 0 */
    XWeb *w = x_web(X, v);
    int wide = x_wide(w->cls), h;
    if (x_isg(w)) { if (w->loc[0] >= 0) g_movr(X, wide, w->loc[0], r); else g_rm(X, wide, 0x89, r, RBP, w->home); return; }
    for (h = 0; h < x_halves(w); h++) {
        int d = v_dst(X, w, h, 0);
        v_fromg(X, wide, d, r);
        if (X->v[v].k && w->cls < F32) ev(X, 1, P66, wide, wide ? 0xd4 : 0xfe, d, d, m_iota(X, wide, h, X->v[v].k), 0, 0, 2, 0, -1);
        v_put(X, w, h, d);
    }
}
static int g_dst(X64 *X, int v, int s) { XWeb *w = x_web(X, v); return x_isg(w) && w->loc[0] >= 0 ? w->loc[0] : s; }

/* What has no vector form: for one active lane after the other. Operands and results lie
   in FR_A to FR_D. */
static void x_spread(X64 *X, int v, int at) { int h; for (h = 0; h < (x_wide(x_web(X, v)->cls) ? 2 : 1); h++) v_save(X, v_src(X, v, h, 0), RBP, at + X->vb * h); }
static void x_gathered(X64 *X, int i) { XWeb *w = x_web(X, X->d[i]); int h; if (X->v[X->d[i]].live) for (h = 0; h < x_halves(w); h++) { v_load(X, 0, RBP, FR_D + X->vb * h); v_put(X, w, h, 0); } }
static int x_lane(X64 *X, int j) { int l = x_label(X); g_enc(X, 0, 0xf7, 0, RBP); x_modmem(X, 0, RBP, FR_M); x4(X, 1 << j); x_jcc(X, CC_E, l); return l; }
#define LANES(X, j, l) for (k_tog(X, RDX, 1), g_rm(X, 0, 0x89, RDX, RBP, FR_M), j = 0; j < XL && ((l = x_lane(X, j)), 1); x_here(X, l), j++)

/* ---- memory ---- */

static void g_loadmem(X64 *X, int mt, int d, int base, int64_t disp) {
    static const int op[] = {0, 0x1be, 0x1b6, 0x1bf, 0x1b7, 0x8b, 0x8b, 0x8b, 0x8b, 0x8b, 0x8b};
    g_rm(X, x_wide(mt), op[mt], d, base, disp);
}
static void g_storemem(X64 *X, int mt, int s, int base, int64_t disp) {
    int sz = ir_size(mt);
    if (sz == 2) xb(X, 0x66);
    g_rm(X, sz == 8, sz == 1 ? 0x288 : 0x89, s, base, disp);
}

static void x_uload(X64 *X, int i, int mt, int base, int64_t disp) { /* the same number for all lanes */
    int d = X->d[i], h;
    XWeb *w = x_web(X, d);
    if (x_isg(w)) { int r = g_dst(X, d, RAX); g_loadmem(X, mt, r, base, disp); g_put(X, d, r); return; }
    if (ir_size(mt) < 4) { g_loadmem(X, mt, RAX, base, disp); for (h = 0; h < x_halves(w); h++) { int z = v_dst(X, w, h, 0); v_fromg(X, 0, z, RAX); v_put(X, w, h, z); } return; }
    for (h = 0; h < x_halves(w); h++) { int z = v_dst(X, w, h, 0); ev(X, 2, P66, x_wide(mt), x_wide(mt) ? 0x59 : 0x58, z, 0, m_at(base, disp), 0, 0, 2, 0, -1); v_put(X, w, h, z); }
}

/* Elements that lie side by side (step 1), or every second one (step 2). */
static void x_k2(X64 *X, int sz) { /* rdx: the active lanes, each followed by a 0 */
    (void)sz;
    k_tog(X, RCX, 1); g_imm(X, 0, RDX, 0x55555555);
    xb(X, 0xc4); xb(X, 0xe2); xb(X, 0x73); xb(X, 0xf5); xb(X, 0xc0 | RDX << 3 | RDX); /* pdep edx, ecx, edx */
}
static void x_near(X64 *X, int i, int base, int64_t disp, int step) {
    int mt = X->ins[i].mt, sz = ir_size(mt), h, q, load = X->ins[i].op == I_LOAD;
    static const int in[] = {0, 0x21, 0x31, 0x23, 0x33}, out[] = {0, 0x31, 0x31, 0x33, 0x33};
    XWeb *w = load ? x_web(X, X->d[i]) : NULL;
    int nh = sz == 8 ? 2 : 1;
    if (step == 2) x_k2(X, sz); /* base is not rcx or rdx */
    if (X->avx2 && sz < 4 && (k_half(X, 0) || (!load && sz < 4))) {
        int j, l;
        if (!load && !k_half(X, 0)) { /* packed */
            int s = v_src(X, X->u[3 * i + 1], 0, 0);
            v_const(X, 0, 1, sz == 1 ? 0xff : 0xffff); V3(1, P66, 0xdb, 1, s, 1);
            V3(2, P66, 0x2b, 1, 1, 1); vex(X, 3, P66, 1, 1, 0x00, 1, 0, m_z(1), 0x08);
            if (sz == 2) vex(X, 1, PF3, 0, 0, 0x7f, 1, 0, m_at(base, disp), -1);
            else { V3(1, P66, 0x67, 1, 1, 1); vex(X, 1, P66, 0, 0, 0xd6, 1, 0, m_at(base, disp), -1); }
            return;
        }
        if (!load) x_spread(X, X->u[3 * i + 1], FR_B);
        LANES(X, j, l) {
            if (load) { g_loadmem(X, mt, RCX, base, disp + sz * j); g_rm(X, 0, 0x89, RCX, RBP, FR_D + 4 * j); }
            else { g_rm(X, 0, 0x8b, RCX, RBP, FR_B + 4 * j); g_storemem(X, mt, RCX, base, disp + sz * j); }
        }
        if (load) x_gathered(X, i);
        return;
    }
    for (h = 0; h < nh; h++) {
        int k = k_half(X, h), z;
        if (step == 1 && load) {
            z = v_dst(X, w, h, 0);
            if (sz < 4) ev(X, 2, P66, 0, in[mt], z, 0, m_at(base, disp), k, 1, 2, 0, -1);
            else ev(X, 1, PF3, sz == 8, 0x6f, z, 0, m_at(base, disp + X->vb * h), k, 1, 2, 0, -1);
            v_put(X, w, h, z);
        } else if (step == 1) {
            z = v_src(X, X->u[3 * i + 1], h, 0);
            if (sz < 4) ev(X, 2, PF3, 0, out[mt], z, 0, m_at(base, disp), k, 0, 2, 0, -1);
            else ev(X, 1, PF3, sz == 8, 0x7f, z, 0, m_at(base, disp + X->vb * h), k, 0, 2, 0, -1);
        } else {
            union { int32_t i[16]; int64_t l[8]; } u;
            if (!load) z = v_src(X, X->u[3 * i + 1], h, 0); else z = 0;
            for (q = 0; q < 2; q++) { /* the two vectors in memory */
                int j;
                k_fromg(X, 2 + q, RDX); /* the lower 16, or 8, bits */
                g_shi(X, 0, 5, RDX, X->vb / sz);
                if (load) ev(X, 1, PF3, sz == 8, 0x6f, q, 0, m_at(base, disp + X->vb * (2 * h + q)), 2 + q, 1, 2, 0, -1);
                else if (X->avx2) { /* each element twice */
                    if (sz == 8) vex(X, 3, P66, 1, 1, 0x00, 2, 0, m_z(z), q ? 0xfa : 0x50);
                    else { if (q) v_hi(X, 2, z); V3(2, P66, 0x35, 2, 0, q ? 2 : z); }
                    ev(X, 1, PF3, sz == 8, 0x7f, 2, 0, m_at(base, disp + X->vb * (2 * h + q)), 2 + q, 0, 2, 0, -1);
                } else {
                    if (sz == 8) for (j = 0; j < 8; j++) u.l[j] = j / 2 + 4 * q; else for (j = 0; j < 16; j++) u.i[j] = j / 2 + 8 * q;
                    ev(X, 1, P66, 1, 0x6f, 2, 0, m_pool(x_pool(X, &u, 64)), 0, 0, 2, 0, -1);
                    ev(X, 2, P66, sz == 8, 0x36, 2, 2, m_z(z), 0, 0, 2, 0, -1);
                    ev(X, 1, PF3, sz == 8, 0x7f, 2, 0, m_at(base, disp + X->vb * (2 * h + q)), 2 + q, 0, 2, 0, -1);
                }
            }
            if (load && X->avx2) { a_split(X, 2, 0, 1, 0, sz == 8); v_put(X, w, h, 2); }
            else if (load) {
                int j;
                if (sz == 8) for (j = 0; j < 8; j++) u.l[j] = 2 * j; else for (j = 0; j < 16; j++) u.i[j] = 2 * j;
                ev(X, 1, P66, 1, 0x6f, 2, 0, m_pool(x_pool(X, &u, 64)), 0, 0, 2, 0, -1);
                ev(X, 2, P66, sz == 8, 0x76, 2, 0, m_z(1), 0, 0, 2, 0, -1); /* vpermi2 */
                v_put(X, w, h, 2);
            }
        }
    }
}

static void x_far(X64 *X, int i, int z0, int z1, int64_t disp) { /* any addresses; not in zmm2 to zmm5 */
    int mt = X->ins[i].mt, sz = ir_size(mt), h, j, l, load = X->ins[i].op == I_LOAD;
    XWeb *w = load ? x_web(X, X->d[i]) : NULL;
    if (sz < 4 || (X->avx2 && !load)) {
        int el = sz == 8 ? 8 : 4;
        v_save(X, z0, RBP, FR_A); v_save(X, z1, RBP, FR_A + X->vb);
        if (!load) x_spread(X, X->u[3 * i + 1], FR_B);
        LANES(X, j, l) {
            g_rm(X, 1, 0x8b, RAX, RBP, FR_A + 8 * j);
            if (load) { g_loadmem(X, mt, RCX, RAX, disp); g_rm(X, 0, 0x89, RCX, RBP, FR_D + 4 * j); }
            else { g_rm(X, sz == 8, 0x8b, RCX, RBP, FR_B + el * j); g_storemem(X, mt, RCX, RAX, disp); }
        }
        if (load) x_gathered(X, i);
        return;
    }
    if (load) {
        k_mov(X, 2, 1); k_mov(X, 3, k_real(X, 1));
        for (h = 0; h < 2; h++) { v_op(X, 1, P66, 0, 0xef, 2 + h, 2 + h, 2 + h); ev(X, 2, P66, sz == 8, 0x93, 2 + h, 0, m_each(h ? z1 : z0, disp), 2 + h, 0, 2, 0, -1); }
        if (sz == 8) { v_put(X, w, 0, 2); v_put(X, w, 1, 3); } else { v_join(X, 2, 2, 3); v_put(X, w, 0, 2); }
        return;
    }
    k_mov(X, 2, 1); k_mov(X, 3, k_real(X, 1));
    for (h = 0; h < 2; h++) {
        int s = v_src(X, X->u[3 * i + 1], sz == 8 ? h : 0, 2);
        if (sz == 4 && h) { v_hi(X, 3, s); s = 3; }
        ev(X, 2, P66, sz == 8, 0xa3, s, 0, m_each(h ? z1 : z0, disp), 2 + h, 0, 2, 0, -1);
    }
}

/* The two halves of a pair (a float2, say) that follow each other as instructions i and j:
   whole pairs are read or written, and sorted in registers. */
static int x_pair(X64 *X, int i) { /* the second half; -1: there is none */
    Ins *p = &X->ins[i], *q;
    int j, a = X->maddr[i], sz = ir_size(p->mt), h = X->v[a].sh == SH_S && X->v[a].k == 2 * sz;
    XWeb *w = x_web(X, a);
    if (X->v[a].k == sz && (w->sh == SH_S || X->v[a].g)) return -1; /* lanes that are one element apart: v[i] and v[i + 1] are no pairs, but two reads of a vector */
    if (sz < 4 || (X->v[a].slot && !X->badslot[X->v[a].slot]) || w->sh == SH_U) return -1;
    if (sz == 8 && (!h || w->sh != SH_S || !X->full || X->b[X->cur].div)) return -1;
    for (j = i + 1; j < X->b[X->cur].to && (x_skip(X, j) || (X->d[j] && x_web(X, X->d[j])->konst)); j++) {}
    if (j >= X->b[X->cur].to) return -1;
    q = &X->ins[j];
    return q->op == p->op && q->mt == p->mt && !p->vol && !q->vol && X->maddr[j] == a && q->u.i == p->u.i + sz ? j : -1;
}
static void x_order(X64 *X, int wide, int z, int first, int step, int both) { /* zmm z = first, first + step, ..; both: pairs of first + n and that of the other vector */
    union { int32_t i[16]; int64_t l[8]; } u;
    int j, n = wide ? 8 : 16;
    for (j = 0; j < n; j++) { int v = both ? first + j / 2 + (j & 1) * n : first + j * step; if (wide) u.l[j] = v; else u.i[j] = v; }
    ev(X, 1, P66, 1, 0x6f, z, 0, m_pool(x_pool(X, &u, 64)), 0, 0, 2, 0, -1);
}
static void x_split(X64 *X, int i, int j, int h, int wide) { /* zmm0 and zmm1 hold pairs */
    int q;
    if (X->avx2) for (q = 0; q < 2; q++) a_split(X, 2 + q, 0, 1, q, wide);
    else for (q = 0; q < 2; q++) { x_order(X, wide, 2 + q, q, 2, 0); ev(X, 2, P66, wide, 0x76, 2 + q, 0, m_z(1), 0, 0, 2, 0, -1); }
    v_put(X, x_web(X, X->d[i]), h, 2); v_put(X, x_web(X, X->d[j]), h, 3);
}
static void x_merge(X64 *X, int i, int j, int h, int wide) { /* to zmm4 and zmm5 */
    int q, x = v_src(X, X->u[3 * i + 1], h, 2), y = v_src(X, X->u[3 * j + 1], h, 3);
    if (X->avx2) { a_merge(X, 4, x, y, wide); return; }
    for (q = 0; q < 2; q++) { x_order(X, wide, 4 + q, q * (wide ? 4 : 8), 0, 1); ev(X, 2, P66, wide, 0x76, 4 + q, x, m_z(y), 0, 0, 2, 0, -1); }
}
static void x_nearpair(X64 *X, int i, int j, int base, int64_t disp) {
    int wide = ir_size(X->ins[i].mt) == 8, h, q, load = X->ins[i].op == I_LOAD;
    for (h = 0; h < (wide ? 2 : 1); h++) {
        if (!load) x_merge(X, i, j, h, wide);
        for (q = 0; q < 2; q++) ev(X, 1, PF3, 1, load ? 0x6f : 0x7f, load ? q : 4 + q, 0, m_at(base, disp + X->vb * (2 * h + q)), wide ? 0 : k_half(X, q), load, 2, 0, -1);
        if (load) x_split(X, i, j, h, wide);
    }
}
static void x_farpair(X64 *X, int i, int j, int z0, int z1, int64_t disp) { /* halves of 4 bytes */
    int h, load = X->ins[i].op == I_LOAD;
    if (X->avx2 && !load) {
        int n, l;
        v_save(X, z0, RBP, FR_A); v_save(X, z1, RBP, FR_A + X->vb);
        x_spread(X, X->u[3 * i + 1], FR_B); x_spread(X, X->u[3 * j + 1], FR_C);
        LANES(X, n, l) {
            g_rm(X, 1, 0x8b, RAX, RBP, FR_A + 8 * n);
            for (h = 0; h < 2; h++) { g_rm(X, 0, 0x8b, RCX, RBP, (h ? FR_C : FR_B) + 4 * n); g_rm(X, 0, 0x89, RCX, RAX, disp + 4 * h); }
        }
        return;
    }
    if (!load) x_merge(X, i, j, 0, 0);
    k_mov(X, 2, 1); k_mov(X, 3, k_real(X, 1));
    if (!load) { for (h = 0; h < 2; h++) ev(X, 2, P66, 1, 0xa1, 4 + h, 0, m_each(h ? z1 : z0, disp), 2 + h, 0, 2, 0, -1); return; }
    for (h = 0; h < 2; h++) { v_op(X, 1, P66, 0, 0xef, 2 + h, 2 + h, 2 + h); ev(X, 2, P66, 1, 0x91, 2 + h, 0, m_each(h ? z1 : z0, disp), 2 + h, 0, 2, 0, -1); }
    for (h = 0; h < 2; h++) ev(X, 1, P66, 1, 0x6f, h, 0, m_z(2 + h), 0, 0, 2, 0, -1);
    x_split(X, i, j, 0, 0);
}

static void x_ustore(X64 *X, int i, int base, int64_t disp) { /* all to one place: the last lane stays */
    int mt = X->ins[i].mt, v = X->u[3 * i + 1], j, l, sz = ir_size(mt);
    XWeb *w = x_web(X, v);
    if (w->sh == SH_U && x_isg(w)) { g_storemem(X, mt, g_src(X, v, RCX), base, disp); return; }
    if (w->sh == SH_U) { v_tog(X, x_wide(w->cls), RCX, v_src(X, v, 0, 0)); g_storemem(X, mt, RCX, base, disp); return; }
    x_spread(X, v, FR_B);
    LANES(X, j, l) { g_rm(X, x_wide(w->cls), 0x8b, RCX, RBP, FR_B + j * (x_wide(w->cls) ? 8 : 4)); g_storemem(X, mt, RCX, base, disp); }
    (void)sz;
}

/* ---- blocks: elements next to each other, at a fixed distance for each lane ----
   Rows are elements, each with its lanes, as registers hold them; columns are lanes, each with
   its elements, as they lie in memory. First 4 rows (of 8 byte elements: 2) are turned inside of
   each 16 bytes. Then these 16 bytes go to memory one by one, or are turned in the same way. */

static void v_unpack(X64 *X, int wide, int hi, int d, int a, int b) { ev(X, 1, wide ? P66 : P0, wide, 0x14 + hi, d, a, m_z(b), 0, 0, 2, 0, -1); } /* a0 b0 a1 b1, or the rest */
static void v_chunk(X64 *X, int load, int c, int z, int base, int64_t disp) { /* 16 bytes of a register from or to memory; loads begin with number 0 */
    if (!c) vex(X, 1, P0, 0, 0, load ? 0x10 : 0x11, z, 0, m_at(base, disp), -1);
    else if (X->avx2) vex(X, 3, P66, 0, 1, load ? 0x38 : 0x39, z, load ? z : 0, m_at(base, disp), c);
    else ev(X, 3, P66, 0, load ? 0x38 : 0x39, z, load ? z : 0, m_at(base, disp), 0, 0, 2, 0, c);
}
static void v_turn(X64 *X, int wide, const int *z, int *o) { /* does not change z, unless they are zmm0 to zmm3 in this order; the result is in zmm2 to zmm5 */
    if (wide) { v_unpack(X, 1, 0, 4, z[0], z[1]); v_unpack(X, 1, 1, 5, z[0], z[1]); o[0] = 4; o[1] = 5; return; }
    v_unpack(X, 0, 0, 4, z[0], z[1]); v_unpack(X, 0, 1, 5, z[0], z[1]);
    v_unpack(X, 0, 0, 0, z[2], z[3]); v_unpack(X, 0, 1, 1, z[2], z[3]);
    v_unpack(X, 1, 0, 2, 4, 0); v_unpack(X, 1, 1, 3, 4, 0); v_unpack(X, 1, 0, 4, 5, 1); v_unpack(X, 1, 1, 5, 5, 1);
    o[0] = 2; o[1] = 3; o[2] = 4; o[3] = 5;
}
/* Whole registers of 16 byte pieces: piece c of number j becomes piece j of number c. */
static void v_across(X64 *X, int from, int64_t fdisp, int64_t fstep, int to, int64_t tdisp, int64_t tstep) {
    int j;
#define SHUF(d, a, m, i) ev(X, 3, P66, 0, 0x43, d, a, m, 0, 0, 2, 0, i)
#define FROM(j) m_at(from, fdisp + (j) * fstep)
    v_load(X, 0, from, fdisp);
    if (X->avx2) {
        for (j = 0; j < 2; j++) vex(X, 3, P66, 0, 1, 0x46, 1 + j, 0, FROM(1), j ? 0x31 : 0x20); /* all is read before anything is written */
        for (j = 0; j < 2; j++) v_save(X, 1 + j, to, tdisp + j * tstep);
        return;
    }
    v_load(X, 1, from, fdisp + 2 * fstep);
    SHUF(2, 0, FROM(1), 0x44); SHUF(3, 0, FROM(1), 0xee);
    SHUF(4, 1, FROM(3), 0x44); SHUF(5, 1, FROM(3), 0xee);
    for (j = 0; j < 4; j++) { SHUF(0, 2 + j / 2, m_z(4 + j / 2), j & 1 ? 0xdd : 0x88); v_save(X, 0, to, tdisp + j * tstep); }
#undef SHUF
#undef FROM
}

static int x_block(X64 *X, int i, int base, int64_t k) { /* does access i together with those that follow, if they are a block; 0: they are not */
    Ins *p = &X->ins[i];
    int sz = ir_size(p->mt), wide = sz == 8, load = p->op == I_LOAD, a = X->maddr[i], e = 16 / sz, full = X->vb / sz, pieces = X->vb / 16, list[XBLOCK], n = 0, j, q, h, g, r, s, c;
    if (!X->tmp || sz < 4 || !X->full || X->b[X->cur].div || k > 1 << 24 || k < -(1 << 24)) return 0;
    for (j = i; j < X->b[X->cur].to && n < XBLOCK; j++) {
        Ins *t = &X->ins[j];
        if (j != i && (X->taken[j] || x_skip(X, j) || (X->d[j] && x_web(X, X->d[j])->konst))) continue;
        if (t->op != p->op || t->mt != p->mt || t->vol || X->maddr[j] != a) break;
        for (q = 0; q < n && t->u.i != X->ins[list[q]].u.i; q++) {}
        if (q < n) break; /* the same place again */
        for (q = n++; q > 0 && X->ins[list[q - 1]].u.i > t->u.i; q--) list[q] = list[q - 1];
        list[q] = j;
    }
#define AT(q) X->ins[list[q]].u.i
    for (q = 0; list[q] != i; q++) {}
    for (g = q; g > 0 && AT(g - 1) == AT(g) - sz; g--) {}
    for (j = q + 1; j < n && AT(j) == AT(j - 1) + sz; j++) {}
    n = (j - g) - (j - g) % e;
    if (q - g >= n) return 0; /* what is left over is read or written without the others */
    for (j = 0; j < n; j++) list[j] = list[g + j];
    for (h = 0; h < (wide ? 2 : 1); h++) {
        int64_t disp = AT(0) + h * (X->vb / 8) * k; /* 8 byte elements: half of the lanes at a time */
#define TMP(r) (X->tmp + X->vb * (r))
        for (g = 0; g < n; g += r) {
            int whole = n - g >= full, z[4], o[4];
            if (load && whole) for (s = 0; s < e; s++) v_across(X, base, disp + g * sz + s * k, e * k, RBP, TMP(g + s), X->vb * e);
            for (r = 0; r < (whole ? full : e); r += e) {
                for (s = 0; s < e; s++) {
                    if (!load) { z[s] = v_src(X, X->u[3 * list[g + r + s] + 1], h, s); continue; }
                    z[s] = s;
                    if (whole) v_load(X, s, RBP, TMP(g + r + s)); else for (c = 0; c < pieces; c++) v_chunk(X, 1, c, s, base, disp + g * sz + (c * e + s) * k);
                }
                v_turn(X, wide, z, o);
                for (s = 0; s < e; s++) {
                    if (load || whole) v_save(X, o[s], RBP, TMP(g + r + s)); else for (c = 0; c < pieces; c++) v_chunk(X, 0, c, o[s], base, disp + g * sz + (c * e + s) * k);
                }
            }
            if (!load && whole) for (s = 0; s < e; s++) v_across(X, RBP, TMP(g + s), X->vb * e, base, disp + g * sz + s * k, e * k);
        }
        if (load) for (j = 0; j < n; j++) if (X->v[X->d[list[j]]].live) { XWeb *w = x_web(X, X->d[list[j]]); int t = v_dst(X, w, h, 0); v_load(X, t, RBP, TMP(j)); v_put(X, w, h, t); }
    }
#undef TMP
#undef AT
    for (j = 0; j < n; j++) X->taken[list[j]] = 1;
    return 1;
}

static void x_memory(X64 *X, int i) {
    Ins *p = &X->ins[i];
    int a = X->maddr[i], sz = ir_size(p->mt), slot = X->v[a].slot, load = p->op == I_LOAD, h, step, slow, done, z[2], j = x_pair(X, i);
    int64_t disp = p->u.i, k;
    XWeb *w = x_web(X, a);
    if (slot && !X->badslot[slot]) { /* the lanes of each element lie side by side */
        int at = X->slotat[slot];
        if (X->v[a].sconst) { x_near(X, i, RBP, at + (X->v[a].soff + disp) * XL, 1); return; }
        if (w->sh == SH_U) {
            g_get(X, a, RAX);
            g_shi(X, 1, 4, RAX, X->avx2 ? 3 : 4); /* see I_SLOT */
            x_near(X, i, RAX, disp * XL, 1);
            return;
        }
        for (h = 0; h < 2; h++) {
            int s = v_src(X, a, h, h);
            v_shi(X, 1, 6, h, s, X->avx2 ? 3 : 4);
            ev(X, 1, P66, 1, 0xd4, h, h, m_iota(X, 1, h, sz), 0, 0, 2, 0, -1);
        }
        x_far(X, i, 0, 1, disp * XL);
        return;
    }
    if (w->sh == SH_U) { int r = g_src(X, a, RAX); if (load) x_uload(X, i, p->mt, r, disp); else x_ustore(X, i, r, disp); return; }
    k = X->v[a].k;
    step = k == sz ? 1 : k == 2 * sz && sz >= 4 ? 2 : 0;
    if (w->sh == SH_S && step) {
        int r = g_src(X, a, RAX);
        if (j >= 0) { x_nearpair(X, i, j, r, disp); X->paired = j; } else x_near(X, i, r, disp, step);
        return;
    }
    if (w->sh == SH_S && x_block(X, i, g_src(X, a, RAX), k)) return;
    if (sz != 4) j = -1;
    if (j >= 0) X->paired = j;
    for (h = 0; h < 2; h++) z[h] = v_src(X, a, h, h);
    if (w->sh != SH_V || !X->v[a].g || !step) { if (j >= 0) x_farpair(X, i, j, z[0], z[1], disp); else x_far(X, i, z[0], z[1], disp); return; }
    /* very likely side by side: look, and be prepared for the other case */
    slow = x_label(X); done = x_label(X);
    for (h = 0; h < 2; h++) { ev(X, 1, P66, 1, 0xfb, 2 + h, z[h], m_iota(X, 1, h, k), 0, 0, 2, 0, -1); v_save(X, 2 + h, RBP, FR_A + X->vb * h); }
    k_real(X, 1);
    k_tog(X, RCX, 1);
    g_rr(X, 0, 0xf301bc, RCX, RCX);                                               /* tzcnt: the first active lane */
    xb(X, 0x48); xb(X, 0x8b); xb(X, 0x84); xb(X, 0xcd); x4(X, FR_A);              /* mov rax, [rbp + rcx * 8 + FR_A] */
    v_fromg(X, 1, 4, RAX);
    for (h = 0; h < 2; h++) ev(X, 3, P66, 1, 0x1f, 2 + h, 2 + h, m_z(4), h ? 7 : 1, 0, 2, 0, 4);
    k_test(X, 2); x_jcc(X, CC_NE, slow);
    k_test(X, 3); x_jcc(X, CC_NE, slow);
    if (j >= 0) x_nearpair(X, i, j, RAX, disp); else x_near(X, i, RAX, disp, step);
    x_jmp(X, done);
    x_here(X, slow);
    if (j >= 0) x_farpair(X, i, j, z[0], z[1], disp); else x_far(X, i, z[0], z[1], disp);
    x_here(X, done);
}

/* ---- calculations ---- */

static void g_divide(X64 *X, int rem, int mt) { /* rax by rcx; 0 if rcx is 0 */
    int wide = x_wide(mt), zero = x_label(X), end = x_label(X), w = 1;
    if (!wide) { if (x_isneg(mt)) { g_rr(X, 1, 0x63, RAX, RAX); g_rr(X, 1, 0x63, RCX, RCX); } else { g_rr(X, 0, 0x8b, RAX, RAX); g_rr(X, 0, 0x8b, RCX, RCX); } }
    g_rr(X, w, 0x85, RCX, RCX); x_jcc(X, CC_E, zero);
    if (wide && x_isneg(mt)) { /* the least number by -1 */
        int other = x_label(X);
        g_ri(X, 1, 7, RCX, -1); x_jcc(X, CC_NE, other);
        if (rem) g_imm(X, 0, RAX, 0); else { g_enc(X, 1, 0xf7, 0, RAX); xb(X, 0xd8); } /* neg rax */
        x_jmp(X, end);
        x_here(X, other);
    }
    if (x_isneg(mt)) { xb(X, 0x48); xb(X, 0x99); g_enc(X, 1, 0xf7, 0, RCX); xb(X, 0xf9); }            /* cqo; idiv rcx */
    else { g_imm(X, 0, RDX, 0); g_enc(X, 1, 0xf7, 0, RCX); xb(X, 0xf1); }                             /* div rcx */
    if (rem) g_movr(X, 1, RAX, RDX);
    x_jmp(X, end);
    x_here(X, zero); g_imm(X, 0, RAX, 0);
    x_here(X, end);
}
static void g_mulhi(X64 *X, int mt) { /* rax by rcx */
    int neg = x_isneg(mt);
    if (x_wide(mt)) { g_enc(X, 1, 0xf7, 0, RCX); xb(X, neg ? 0xe9 : 0xe1); g_movr(X, 1, RAX, RDX); return; }
    if (neg) { g_rr(X, 1, 0x63, RAX, RAX); g_rr(X, 1, 0x63, RCX, RCX); } else { g_rr(X, 0, 0x8b, RAX, RAX); g_rr(X, 0, 0x8b, RCX, RCX); }
    g_rr(X, 1, 0x1af, RAX, RCX); g_shi(X, 1, 5, RAX, 32);
}
static void g_small(X64 *X, int mt, int d, int s) { static const int op[] = {0, 0x3be, 0x3b6, 0x1bf, 0x1b7}; g_rr(X, 0, op[mt], d, s); }

static int x_cc(int op, int mt) {
    static const uint8_t s[] = {CC_E, CC_NE, CC_L, CC_LE, CC_G, CC_GE}, u[] = {CC_E, CC_NE, CC_B, CC_BE, CC_A, CC_AE};
    return (x_isneg(mt) ? s : u)[op - O_EQ];
}
static int x_next(X64 *X, int i, int d) { /* the instruction after i, if it is the only one that uses d and takes it as truth; or -1 */
    int j;
    if (X->v[d].uses != 1) return -1;
    for (j = i + 1; j < X->b[X->cur].to; j++) {
        if (x_skip(X, j) || (X->d[j] && x_web(X, X->d[j])->konst)) continue;
        return (X->ins[j].op == I_BR || X->ins[j].op == I_BRZ || X->ins[j].op == I_SEL) && X->u[3 * j] == d && X->u[3 * j + 1] != d && X->u[3 * j + 2] != d ? j : -1;
    }
    return -1;
}

static int x_power(X64 *X, int v, int wide) { /* log2 of a constant; -1: it is no power of 2 */
    int64_t c;
    uint64_t u;
    int n = 0;
    if (!v || !x_const(X, v, &c)) return -1;
    u = wide ? (uint64_t)c : (uint32_t)c;
    if (!u || u & (u - 1)) return -1;
    while (u >>= 1) n++;
    return n;
}

static void g_calc(X64 *X, int i) { /* integers that need no vector */
    Ins *p = &X->ins[i];
    int op = p->op, t = op <= O_NOT ? p->mt : p->ty, *u = &X->u[3 * i], v = X->d[i], w = x_wide(t), d, a, b, j;
    int64_t c;
    switch (op) {
    case O_ADD: case O_SUB: case O_AND: case O_OR: case O_XOR: case O_MUL: {
        static const uint8_t ops[] = {0x01, 0x29, 0, 0, 0, 0x21, 0x09, 0x31}, ext[] = {0, 5, 0, 0, 0, 4, 1, 6};
        d = g_dst(X, v, RAX);
        if (op == O_MUL && (j = x_power(X, u[1], w)) >= 0) { g_movr(X, w, d, g_src(X, u[0], RAX)); g_shi(X, w, 4, d, j); g_put(X, v, d); return; }
        if (x_const(X, u[1], &c) && c == (int32_t)c) {
            a = g_src(X, u[0], RCX);
            if (op == O_MUL) { g_enc(X, w, 0x69, d, a); xb(X, 0xc0 | (d & 7) << 3 | (a & 7)); x4(X, c); }
            else { g_movr(X, w, d, a); g_ri(X, w, ext[op], d, c); }
        } else {
            b = g_src(X, u[1], RCX);
            if (d == b) d = RAX;
            g_movr(X, w, d, g_src(X, u[0], RAX));
            if (op == O_MUL) g_rr(X, w, 0x1af, d, b); else g_rr(X, w, ops[op], b, d);
        }
        g_put(X, v, d);
        return;
    }
    case O_DIV: case O_REM:
        if (!x_isneg(t) && (j = x_power(X, u[1], w)) >= 0 && j < 32) {
            d = g_dst(X, v, RAX);
            g_movr(X, w, d, g_src(X, u[0], RAX));
            if (op == O_DIV) g_shi(X, w, 5, d, j); else if (j < 31) g_ri(X, w, 4, d, (1 << j) - 1); else { g_shi(X, w, 4, d, w ? 33 : 1); g_shi(X, w, 5, d, w ? 33 : 1); }
            g_put(X, v, d);
            return;
        }
        g_get(X, u[0], RAX); g_get(X, u[1], RCX); g_divide(X, op == O_REM, t); g_put(X, v, RAX); return;
    case O_SHL: case O_SHR: {
        int ext = op == O_SHL ? 4 : x_isneg(t) ? 7 : 5;
        g_get(X, u[0], RAX);
        if (x_const(X, u[1], &c)) g_shi(X, w, ext, RAX, (int)c & (w ? 63 : 31));
        else { g_get(X, u[1], RCX); g_enc(X, w, 0xd3, 0, RAX); xb(X, 0xc0 | ext << 3 | RAX); }
        g_put(X, v, RAX);
        return;
    }
    case O_NEG: case O_NOT: g_get(X, u[0], RAX); g_enc(X, w, 0xf7, 0, RAX); xb(X, op == O_NEG ? 0xd8 : 0xd0); g_put(X, v, RAX); return;
    case O_EQ: case O_NE: case O_LT: case O_LE: case O_GT: case O_GE:
        a = g_src(X, u[0], RAX);
        if (x_const(X, u[1], &c) && c == (int32_t)c) g_ri(X, w, 7, a, c); else g_rr(X, w, 0x39, g_src(X, u[1], RCX), a);
        X->fcc = x_cc(op, t);
        j = x_next(X, i, v);
        if (j >= 0 && (X->ins[j].op != I_SEL || x_isg(x_web(X, X->d[j])))) { X->fused = v; return; }
        xb(X, 0x0f); xb(X, 0x90 | X->fcc); xb(X, 0xc0); g_small(X, U8, RAX, RAX);
        g_put(X, v, RAX);
        return;
    case I_MOV: g_put(X, v, g_src(X, u[0], RAX)); return;
    case I_EXT: g_get(X, u[0], RAX); if (p->mt < I32) g_small(X, p->mt, RAX, RAX); g_put(X, v, RAX); return;
    case I_CVT:
        g_get(X, u[0], RAX);
        if (x_wide(p->ty) && !x_wide(p->mt)) { if (x_isneg(p->mt)) g_rr(X, 1, 0x63, RAX, RAX); else g_rr(X, 0, 0x8b, RAX, RAX); }
        else if (p->ty < I32) g_small(X, p->ty, RAX, RAX);
        else if (!x_wide(p->ty)) g_rr(X, 0, 0x8b, RAX, RAX);
        g_put(X, v, RAX);
        return;
    case I_BITS: g_put(X, v, g_src(X, u[0], RAX)); return;
    case I_MULHI: g_get(X, u[0], RAX); g_get(X, u[1], RCX); g_mulhi(X, p->mt); g_put(X, v, RAX); return;
    case I_CLZ: case I_POPC: g_get(X, u[0], RAX); g_rr(X, x_wide(p->mt), op == I_CLZ ? 0xf301bd : 0xf301b8, RAX, RAX); g_put(X, v, RAX); return;
    case I_SEL: {
        int cc = CC_NE, fused = X->fused == u[0];
        g_get(X, u[2], RAX);
        b = g_src(X, u[1], RCX);
        if (fused) cc = X->fcc; else { a = g_src(X, u[0], RDX); g_rr(X, 0, 0x85, a, a); }
        X->fused = 0;
        g_rr(X, x_wide(x_web(X, v)->cls), 0x140 | cc, RAX, b);
        g_put(X, v, RAX);
        return;
    }
    }
    x_bail(X, "an instruction");
}

static void v_truth(X64 *X, int v) { /* k2: where v is not 0 */
    int z;
    if (X->fused == v) { X->fused = 0; return; }
    z = v_src(X, v, 0, 0);
    ev(X, 2, P66, 0, 0x27, 2, z, m_z(z), 0, 0, 2, 0, -1);
}

static void v_compare(X64 *X, int i) {
    static const uint8_t in[] = {0, 4, 1, 2, 6, 5}, fl[] = {0, 4, 0x11, 0x12, 0x1e, 0x1d};
    Ins *p = &X->ins[i];
    int t = p->mt, wide = x_wide(t), f = t >= F32, h, d = X->d[i], j;
    XWeb *w = x_web(X, d);
    for (h = 0; h < (wide ? 2 : 1); h++) {
        int a = v_src(X, X->u[3 * i], h, 0), b = v_src(X, X->u[3 * i + 1], h, 1);
        if (f) ev(X, 1, wide ? P66 : P0, wide, 0xc2, wide ? 3 + h : 2, a, m_z(b), 0, 0, 2, 0, fl[p->op - O_EQ]);
        else ev(X, 3, P66, wide, x_isneg(t) ? 0x1f : 0x1e, wide ? 3 + h : 2, a, m_z(b), 0, 0, 2, 0, in[p->op - O_EQ]);
    }
    if (wide) k_join(X, 2, 4, 3);
    if (x_isg(w)) { k_tog(X, RAX, 2); g_ri(X, 0, 4, RAX, 1); g_put(X, d, RAX); return; }
    j = x_next(X, i, d);
    if (j >= 0) { X->fused = d; return; }
    { int z = v_dst(X, w, 0, 0); uint32_t one = 1; ev(X, 2, P66, 0, 0x58, z, 0, m_pool(x_pool(X, &one, 4)), 2, 1, 2, 0, -1); v_put(X, w, 0, z); }
}

static void v_small(X64 *X, int mt, int d, int s) { /* extends the lower bits */
    int n = 32 - 8 * ir_size(mt);
    v_shi(X, 0, 6, d, s, n); v_shi(X, 0, x_isneg(mt) ? 4 : 2, d, d, n);
}

/* What AVX2 has no instructions for: conversions between floating point and 64 bit integers,
   and counts of bits. */
static void a_lanes(X64 *X, int i) {
    Ins *p = &X->ins[i];
    XWeb *d = x_web(X, X->d[i]);
    int from = p->mt, to = p->op == I_CVT ? p->ty : d->cls, fw = x_wide(from), tw = x_wide(to), j, l = 0, all = d->sh == SH_V, dbl, big, done;
    x_spread(X, X->u[3 * i], FR_A);
    k_tog(X, RDX, 1); g_rm(X, 0, 0x89, RDX, RBP, FR_M);
    for (j = 0; j < (all ? XL : 1); j++) {
        int64_t at = FR_A + (fw ? 8 : 4) * j, res = FR_D + (tw ? 8 : 4) * j;
        if (all) l = x_lane(X, j);
        if (p->op != I_CVT) { g_rm(X, fw, 0x8b, RAX, RBP, at); g_rr(X, fw, p->op == I_CLZ ? 0xf301bd : 0xf301b8, RAX, RAX); g_rm(X, tw, 0x89, RAX, RBP, res); }
        else if (to >= F32) { /* from 64 bit integers */
            dbl = to == F64; big = x_label(X); done = x_label(X);
#define SCALAR(op, d, a, m, w) vex(X, 1, dbl ? PF2 : PF3, w, 0, op, d, a, m, -1)
            g_rm(X, 1, 0x8b, RAX, RBP, at);
            a_zero(X, 0);
            if (from == U64) { g_rr(X, 1, 0x85, RAX, RAX); x_jcc(X, 8, big); } /* negative */
            SCALAR(0x2a, 0, 0, m_z(RAX), 1);
            if (from == U64) {
                x_jmp(X, done);
                x_here(X, big); /* half of it, with the lowest bit kept for rounding, twice */
                g_movr(X, 1, RCX, RAX); g_shi(X, 1, 5, RAX, 1); g_ri(X, 0, 4, RCX, 1); g_rr(X, 1, 0x09, RCX, RAX);
                SCALAR(0x2a, 0, 0, m_z(RAX), 1); SCALAR(0x58, 0, 0, m_z(0), 0);
            }
            x_here(X, done);
            SCALAR(0x11, 0, 0, m_at(RBP, res), 0);
        } else {
            dbl = from == F64; big = x_label(X); done = x_label(X);
            SCALAR(0x10, 0, 0, m_at(RBP, at), 0);
            if (to == U64) { v_const(X, dbl, 1, dbl ? 0x43e0000000000000ull : 0x5f000000); vex(X, 1, dbl ? P66 : P0, 0, 0, 0x2e, 0, 0, m_z(1), -1); x_jcc(X, CC_AE, big); }
            SCALAR(0x2c, RAX, 0, m_z(0), 1);
            if (to == U64) {
                x_jmp(X, done);
                x_here(X, big);
                SCALAR(0x5c, 0, 0, m_z(1), 0); SCALAR(0x2c, RAX, 0, m_z(0), 1); g_imm(X, 1, RCX, INT64_MIN); g_rr(X, 1, 0x31, RCX, RAX);
            }
            x_here(X, done);
            g_rm(X, 1, 0x89, RAX, RBP, res);
        }
        if (all) x_here(X, l);
    }
    if (all) { x_gathered(X, i); return; }
    ev(X, 2, P66, tw, tw ? 0x59 : 0x58, 0, 0, m_at(RBP, FR_D), 0, 0, 2, 0, -1);
    v_put(X, d, 0, 0);
}

static void v_convert(X64 *X, int i) {
    Ins *p = &X->ins[i];
    int from = p->mt, to = p->ty, fw = x_wide(from), tw = x_wide(to), ff = from >= F32, tf = to >= F32, v = X->u[3 * i], h, pp = 0, w = 0, op = 0, map = 1;
    XWeb *d = x_web(X, X->d[i]);
    int neg = ff ? to < I32 || x_isneg(to) : x_isneg(from) || from < I32;
    if (X->avx2 && ((!ff && tf && fw) || (ff && !tf && tw))) { a_lanes(X, i); return; }
    if (ff && tf) { if (fw != tw) { op = 0x5a; pp = fw ? P66 : P0; w = fw; } }
    else if (tf) { /* from integers */
        if (!fw && !tw) { op = neg ? 0x5b : 0x7a; pp = neg ? P0 : PF2; }
        else if (!fw) { op = neg ? 0xe6 : 0x7a; pp = PF3; }
        else if (!tw) { op = neg ? 0x5b : 0x7a; pp = neg ? P0 : PF2; w = 1; }
        else { op = neg ? 0xe6 : 0x7a; pp = PF3; w = 1; }
    } else if (ff) {
        if (!fw && !tw) { op = neg ? 0x5b : 0x78; pp = neg ? PF3 : P0; }
        else if (!fw) { op = neg ? 0x7a : 0x78; pp = P66; }
        else if (!tw) { op = neg ? 0xe6 : 0x78; pp = neg ? P66 : P0; w = 1; }
        else { op = neg ? 0x7a : 0x78; pp = P66; w = 1; }
    } else if (!fw && tw) { map = 2; pp = P66; op = x_isneg(from) ? 0x25 : 0x35; }
    if (!fw && tw) {
        int s = v_src(X, v, 0, 0);
        for (h = 0; h < x_halves(d); h++) { int z = v_dst(X, d, h, 2); if (z == s) z = 2; if (h) { v_hi(X, 1, s); s = 1; } ev(X, map, pp, w, op, z, 0, m_z(s), 0, 0, 2, 0, -1); v_put(X, d, h, z); }
        return;
    }
    if (fw && !tw) {
        int z = v_dst(X, d, 0, 2);
        for (h = 0; h < 2; h++) { int s = v_src(X, v, h, 0); if (op) ev(X, map, pp, w, op, 2 + h, 0, m_z(s), 0, 0, 2, 0, -1); else ev(X, 2, PF3, 0, 0x35, s, 0, m_z(2 + h), 0, 0, 2, 0, -1); }
        v_join(X, z, 2, 3);
        if (to < I32) v_small(X, to, z, z);
        v_put(X, d, 0, z);
        return;
    }
    for (h = 0; h < (x_isg(d) ? 1 : x_halves(d)); h++) {
        int s = v_src(X, v, h, 0), z = v_dst(X, d, h, 1);
        if (op) ev(X, map, pp, w, op, z, 0, m_z(s), 0, 0, 2, 0, -1); else z = s;
        if (to < I32) { int y = z == s ? 1 : z; v_small(X, to, y, z); z = y; }
        v_put(X, d, h, z);
    }
}

static void v_divide(X64 *X, int i) { /* 32 bit integers, exactly, with double */
    Ins *p = &X->ins[i];
    int neg = x_isneg(p->mt), a = X->u[3 * i], b = X->u[3 * i + 1], h, z;
    XWeb *d = x_web(X, X->d[i]);
    for (h = 0; h < 2; h++) {
        int s = v_src(X, a, 0, 0), t;
        if (h) { v_hi(X, 0, s); s = 0; }
        ev(X, 1, PF3, 0, neg ? 0xe6 : 0x7a, 2, 0, m_z(s), 0, 0, 2, 0, -1);
        t = v_src(X, b, 0, 1);
        if (h) { v_hi(X, 1, t); t = 1; }
        ev(X, 1, PF3, 0, neg ? 0xe6 : 0x7a, 3, 0, m_z(t), 0, 0, 2, 0, -1);
        v_op(X, 1, P66, 1, 0x5e, 2, 2, 3);
        ev(X, 1, neg ? P66 : P0, 1, neg ? 0xe6 : 0x78, 4 + h, 0, m_z(2), 0, 0, 2, 0, -1);
    }
    v_join(X, 4, 4, 5);
    z = v_src(X, b, 0, 1);
    ev(X, 2, P66, 0, 0x27, 3, z, m_z(z), 0, 0, 2, 0, -1);
    if (p->op == O_REM) { v_op(X, 2, P66, 0, 0x40, 4, 4, z); v_op(X, 1, P66, 0, 0xfa, 4, v_src(X, a, 0, 0), 4); }
    ev(X, 1, P66, 0, 0x6f, 4, 0, m_z(4), 3, 1, 2, 0, -1);
    v_put(X, d, 0, 4);
}

static void v_each(X64 *X, int i) { /* wide division and products, one lane after the other */
    Ins *p = &X->ins[i];
    int j, l;
    x_spread(X, X->u[3 * i], FR_A); x_spread(X, X->u[3 * i + 1], FR_B);
    LANES(X, j, l) {
        g_rm(X, 1, 0x8b, RAX, RBP, FR_A + 8 * j); g_rm(X, 1, 0x8b, RCX, RBP, FR_B + 8 * j);
        if (p->op == I_MULHI) g_mulhi(X, p->mt); else g_divide(X, p->op == O_REM, p->mt);
        g_rm(X, 1, 0x89, RAX, RBP, FR_D + 8 * j);
    }
    x_gathered(X, i);
}

static void x_atomic(X64 *X, int i) {
    Ins *p = &X->ins[i];
    int j, l, sz = ir_size(p->mt), w = sz == 8, lock = p->as != RH_LOCAL; /* the work-items of a group are on one thread */
    if (sz < 4) x_bail(X, "a small atomic");
    x_spread(X, X->u[3 * i], FR_A); x_spread(X, X->u[3 * i + 1], FR_B);
    if (p->sub == AT_CAS) x_spread(X, X->u[3 * i + 2], FR_C);
    LANES(X, j, l) {
        int old = RDX;
        g_rm(X, 1, 0x8b, RCX, RBP, FR_A + 8 * j);
        g_rm(X, w, 0x8b, RDX, RBP, (p->sub == AT_CAS ? FR_C : FR_B) + sz * j);
#define LOCK() do { if (lock) xb(X, 0xf0); } while (0)
        if (p->mt >= F32) { /* eax: what is there, and 0: the same; 2: our number; 1: the result */
            int again = x_label(X), pp = w ? PF2 : PF3, op = p->sub == AT_ADD ? 0x58 : p->sub == AT_MIN ? 0x5d : 0x5f;
            vex(X, 1, P66, w, 0, 0x6e, 2, 0, m_z(RDX), -1);
            g_rm(X, w, 0x8b, RAX, RCX, 0);
            x_here(X, again);
            vex(X, 1, P66, w, 0, 0x6e, 0, 0, m_z(RAX), -1);
            vex(X, 1, pp, 0, 0, op, 1, 2, m_z(0), -1);
            if (op != 0x58) { vex(X, 1, pp, 0, 0, 0xc2, 0, 0, m_z(0), 3); vex(X, 3, P66, 0, 0, 0x4a | w, 1, 1, m_z(2), 0); } /* ours if the other one is not a number */
            vex(X, 1, P66, w, 0, 0x7e, 1, 0, m_z(RDX), -1);
            LOCK(); g_rm(X, w, 0x1b1, RDX, RCX, 0);
            x_jcc(X, CC_NE, again);
            old = RAX;
        } else
        switch (p->sub) {
        case AT_SUB: g_enc(X, w, 0xf7, 0, RDX); xb(X, 0xd8 | RDX); /* fall through */
        case AT_ADD: LOCK(); g_rm(X, w, 0x1c1, RDX, RCX, 0); break;
        case AT_XCHG: g_rm(X, w, 0x87, RDX, RCX, 0); break;
        case AT_CAS: g_rm(X, w, 0x8b, RAX, RBP, FR_B + sz * j); LOCK(); g_rm(X, w, 0x1b1, RDX, RCX, 0); old = RAX; break;
        default: {
            int again = x_label(X);
            g_rm(X, w, 0x8b, RAX, RCX, 0);
            x_here(X, again);
            if (p->sub == AT_MIN || p->sub == AT_MAX) {
                g_rm(X, w, 0x8b, RDX, RBP, FR_B + sz * j);
                g_rr(X, w, 0x39, RDX, RAX);
                g_rr(X, w, 0x140 | x_cc(p->sub == AT_MIN ? O_LT : O_GT, p->mt), RDX, RAX);
            } else { g_movr(X, w, RDX, RAX); g_rm(X, w, p->sub == AT_AND ? 0x23 : p->sub == AT_OR ? 0x0b : 0x33, RDX, RBP, FR_B + sz * j); }
            LOCK(); g_rm(X, w, 0x1b1, RDX, RCX, 0);
            x_jcc(X, CC_NE, again);
            old = RAX;
        } }
        g_rm(X, w, 0x89, old, RBP, FR_D + sz * j);
    }
    x_gathered(X, i);
}

static void v_f2h(X64 *X, int z, int a) { /* vcvtps2ph, vpmovzxwd */
    if (X->avx2) { vex(X, 3, P66, 0, 1, 0x1d, a, 0, m_z(2), 0); vex(X, 2, P66, 0, 1, 0x33, z, 0, m_z(2), -1); return; }
    ev(X, 3, P66, 0, 0x1d, a, 0, m_z(2), 0, 0, 2, 0, 0); ev(X, 2, P66, 0, 0x33, z, 0, m_z(2), 0, 0, 2, 0, -1);
}
static void v_h2f(X64 *X, int z, int a) { /* vpmovdw, vcvtph2ps; the numbers are below 65536 */
    if (X->avx2) { vex(X, 2, P66, 0, 1, 0x2b, 2, a, m_z(a), -1); vex(X, 3, P66, 1, 1, 0x00, 2, 0, m_z(2), 0xd8); vex(X, 2, P66, 0, 1, 0x13, z, 0, m_z(2), -1); return; }
    ev(X, 2, PF3, 0, 0x33, a, 0, m_z(2), 0, 0, 2, 0, -1); ev(X, 2, P66, 0, 0x13, z, 0, m_z(2), 0, 0, 2, 0, -1);
}

static void v_calc(X64 *X, int i) {
    Ins *p = &X->ins[i];
    int op = p->op, t = op <= O_NOT ? p->mt : p->ty, *u = &X->u[3 * i], wide = x_wide(t), f = t >= F32, h, two;
    XWeb *d = x_web(X, X->d[i]);
    if (ISCMP(op)) { v_compare(X, i); return; }
    if (op == I_CVT) { v_convert(X, i); return; }
    two = !f && (op == O_MUL || ((op == O_DIV || op == O_REM) && !x_isneg(t))) ? x_power(X, u[1], wide) : -1;
    if (two >= 0) {
        for (h = 0; h < x_halves(d); h++) {
            int z = v_dst(X, d, h, 3), a = v_src(X, u[0], h, 0);
            if (op != O_REM) v_shi(X, wide, op == O_MUL ? 6 : 2, z, a, two); else { v_const(X, wide, 1, ((uint64_t)1 << two) - 1); v_op(X, 1, P66, wide, 0xdb, z, a, 1); }
            v_put(X, d, h, z);
        }
        return;
    }
    if ((op == O_DIV || op == O_REM) && !f) { if (wide) v_each(X, i); else v_divide(X, i); return; }
    if (op == I_MULHI && x_wide(p->mt)) { v_each(X, i); return; }
    if (op == I_CLZ || op == I_POPC) {
        int from = x_wide(p->mt), to = x_wide(d->cls), z;
        if (X->avx2) { a_lanes(X, i); return; }
        for (h = 0; h < (from ? 2 : 1); h++) ev(X, 2, P66, from, op == I_CLZ ? 0x44 : 0x55, 2 + h, 0, m_z(v_src(X, u[0], h, 0)), 0, 0, 2, 0, -1);
        if (from == to) { for (h = 0; h < x_halves(d); h++) v_put(X, d, h, 2 + h); return; }
        if (!from) x_bail(X, "a wide count");
        z = v_dst(X, d, 0, 4);
        for (h = 0; h < 2; h++) ev(X, 2, PF3, 0, 0x35, 2 + h, 0, m_z(2 + h), 0, 0, 2, 0, -1);
        v_join(X, z, 2, 3); v_put(X, d, 0, z);
        return;
    }
    if (op == I_F2H) { int z = v_dst(X, d, 0, 3); v_f2h(X, z, v_src(X, u[0], 0, 0)); v_put(X, d, 0, z); return; }
    if (op == I_H2F) { int z = v_dst(X, d, 0, 3); v_h2f(X, z, v_src(X, u[0], 0, 0)); v_put(X, d, 0, z); return; }
    if (op == I_SEL) v_truth(X, u[0]);
    if (op == I_BITS) wide = x_wide(d->cls);
    for (h = 0; h < x_halves(d); h++) {
        int z = v_dst(X, d, h, 3), a = op == I_SEL ? 0 : v_src(X, u[0], h, 0), b = u[1] && !(op == O_SHL || op == O_SHR) ? v_src(X, u[1], h, 1) : 0, c;
        int64_t n;
        switch (op) {
        case O_ADD: if (f) v_op(X, 1, wide ? P66 : P0, wide, 0x58, z, a, b); else v_op(X, 1, P66, wide, wide ? 0xd4 : 0xfe, z, a, b); break;
        case O_SUB: if (f) v_op(X, 1, wide ? P66 : P0, wide, 0x5c, z, a, b); else v_op(X, 1, P66, wide, wide ? 0xfb : 0xfa, z, a, b); break;
        case O_MUL: if (f) v_op(X, 1, wide ? P66 : P0, wide, 0x59, z, a, b); else v_op(X, 2, P66, wide, 0x40, z, a, b); break;
        case O_DIV: v_op(X, 1, wide ? P66 : P0, wide, 0x5e, z, a, b); break;
        case O_AND: v_op(X, 1, P66, wide, 0xdb, z, a, b); break;
        case O_OR: v_op(X, 1, P66, wide, 0xeb, z, a, b); break;
        case O_XOR: v_op(X, 1, P66, wide, 0xef, z, a, b); break;
        case O_SHL: case O_SHR:
            if (x_const(X, u[1], &n)) { v_shi(X, wide, op == O_SHL ? 6 : x_isneg(t) ? 4 : 2, z, a, (int)n & (wide ? 63 : 31)); break; }
            if (!wide && x_wide(x_web(X, u[1])->cls)) x_bail(X, "a wide count of bits");
            b = v_src(X, u[1], x_wide(x_web(X, u[1])->cls) ? h : 0, 1);
            if (wide && !x_wide(x_web(X, u[1])->cls)) { if (h) { v_hi(X, 1, b); b = 1; } ev(X, 2, P66, 0, 0x35, 1, 0, m_z(b), 0, 0, 2, 0, -1); b = 1; }
            v_op(X, 2, P66, wide, op == O_SHL ? 0x47 : x_isneg(t) ? 0x46 : 0x45, z, a, b);
            break;
        case O_NEG: if (f) { v_const(X, wide, 1, wide ? 1ull << 63 : 1u << 31); v_op(X, 1, P66, wide, 0xef, z, a, 1); } else { v_const(X, 0, 1, 0); v_op(X, 1, P66, wide, wide ? 0xfb : 0xfa, z, 1, a); } break;
        case O_NOT: ev(X, 3, P66, wide, 0x25, z, z == a ? z : a, m_z(a), 0, 0, 2, 0, 0x55); break;
        case I_MOV: case I_BITS: z = a; break;
        case I_EXT: if (p->mt < I32) v_small(X, p->mt, z, a); else z = a; break;
        case I_SEL:
            a = v_src(X, u[1], h, 0); b = v_src(X, u[2], h, 1);
            if (h) k_hi(X, 3, 2);
            wide = x_wide(d->cls);
            ev(X, 2, P66, wide, 0x64, z, b, m_z(a), h ? 3 : 2, 0, 2, 0, -1);
            break;
        case I_MULHI: {
            int neg = x_isneg(p->mt), m = neg ? 2 : 1, o = neg ? 0x28 : 0xf4;
            v_op(X, m, P66, 1, o, 2, a, b); v_shi(X, 1, 2, 2, 2, 32);
            v_shi(X, 1, 2, 4, a, 32); v_shi(X, 1, 2, 5, b, 32);
            v_op(X, m, P66, 1, o, 4, 4, 5);
            g_imm(X, 0, RAX, 0xaaaa); k_fromg(X, 3, RAX);
            ev(X, 2, P66, 0, 0x64, z, 2, m_z(4), 3, 0, 2, 0, -1);
            break;
        }
        case I_MATH: {
            int pp = wide ? P66 : P0;
            switch (p->sub) {
            case M_SQRT: ev(X, 1, pp, wide, 0x51, z, 0, m_z(a), 0, 0, 2, 0, -1); break;
            case M_FABS: v_const(X, wide, 1, wide ? ~0ull >> 1 : ~0u >> 1); v_op(X, 1, P66, wide, 0xdb, z, a, 1); break;
            case M_FLOOR: case M_CEIL: case M_TRUNC: case M_RINT: ev(X, 3, P66, wide, wide ? 0x09 : 0x08, z, 0, m_z(a), 0, 0, 2, 0, p->sub == M_FLOOR ? 9 : p->sub == M_CEIL ? 10 : p->sub == M_TRUNC ? 11 : 12); break;
            case M_FMIN: case M_FMAX:
                v_op(X, 1, pp, wide, p->sub == M_FMIN ? 0x5d : 0x5f, 2, b, a);             /* a if one is not a number */
                ev(X, 1, pp, wide, 0xc2, 3, a, m_z(a), 0, 0, 2, 0, 3);
                ev(X, 1, P66, wide, 0x6f, 2, 0, m_z(b), 3, 0, 2, 0, -1);
                z = 2;
                break;
            case M_COPYSIGN: v_const(X, wide, 2, wide ? 1ull << 63 : 1u << 31); ev(X, 3, P66, wide, 0x25, 2, a, m_z(b), 0, 0, 2, 0, 0xac); z = 2; break;
            case M_FMA:
                c = v_src(X, u[2], h, 2);
                if (z == a || z == b) z = 3;
                v_mov(X, z, c);
                v_op(X, 2, P66, wide, 0xb8, z, a, b);
                break;
            default: x_bail(X, "a math function");
            }
            break;
        }
        default: x_bail(X, "an instruction");
        }
        v_put(X, d, h, z);
    }
}

static int x_scalar(X64 *X, int i) { /* can general registers do it? */
    int j;
    if (X->f->reg[X->v[X->d[i]].reg] >= F32) return 0;
    if (X->v[X->d[i]].sh == SH_V) return 0;
    for (j = 0; j < 3; j++) if (X->u[3 * i + j]) { XWeb *w = x_web(X, X->u[3 * i + j]); if (w->cls >= F32 || w->sh == SH_V) return 0; if (w->sh == SH_S && X->v[X->d[i]].sh == SH_U && X->ins[i].op != O_SUB && X->ins[i].op != O_ADD && X->ins[i].op != I_CVT) return 0; }
    return 1;
}

static void x_ins(X64 *X, int i) {
    Ins *p = &X->ins[i];
    int d = X->d[i], r, h;
    XWeb *w = x_web(X, d);
    if (d && X->v[d].live && w->konst) return;
    switch (p->op) {
    case I_ICONST: g_imm(X, x_wide(w->cls), RAX, p->u.i); g_put(X, d, RAX); return;
    case I_FCONST: {
        uint64_t bits = 0;
        float f = (float)p->u.f;
        if (x_wide(p->ty)) memcpy(&bits, &p->u.f, 8); else memcpy(&bits, &f, 4);
        for (h = 0; h < x_halves(w); h++) { int z = v_dst(X, w, h, 0); v_const(X, x_wide(p->ty), z, bits); v_put(X, w, h, z); }
        return;
    }
    case I_SLOT: r = g_dst(X, d, RAX); g_enc(X, 1, 0x8d, r, RBP); x_modmem(X, r, RBP, X->slotat[p->u.i + 1]);
        if (!X->badslot[p->u.i + 1]) g_shi(X, 1, 5, r, X->avx2 ? 3 : 4); /* the lanes lie side by side: times XL it is the true address, also after more was added */
        g_put(X, d, r); return;
    case I_LOCAL: g_rm(X, 1, 0x8b, RAX, RBP, FR_W); g_rm(X, 1, 0x8b, RAX, RAX, 136); g_ri(X, 1, 0, RAX, p->u.i); g_put(X, d, RAX); return;
    case I_GLOBAL: { uint64_t v = X->globals + (uint64_t)X->C->glob[p->u.i].at; g_enc(X, 1, 0xb8 | RAX, 0, RAX); XGROW(X->at, X->nat, X->cat); X->at[X->nat++] = (int)X->code.n; buf_put(&X->code, (char *)&v, 8); g_put(X, d, RAX); return; } /* all eight bytes: the code can be moved */
    case I_ARG: g_rm(X, 1, 0x8b, RCX, RBP, FR_ARGS); x_uload(X, i, p->mt, RCX, p->u.i); return;
    case I_CTX:
        g_rm(X, 1, 0x8b, RCX, RBP, FR_W);
        g_rm(X, 1, 0x8b, RAX, RCX, p->u.i < CX_DIM ? 8 * p->u.i : p->u.i == CX_DIM ? 120 : 128);
        g_put(X, d, RAX);
        return;
    case I_LOAD: case I_STORE: x_memory(X, i); return;
    case I_ATOM: x_atomic(X, i); return;
    case I_FENCE: if (p->u.i & 2) { xb(X, 0x0f); xb(X, 0xae); xb(X, 0xf0); } return;
    case I_BARRIER: {
        int *l = X->saves[i];
        X->nbar++;
        for (; *l; l++) {
            XWeb *q = &X->w[*l];
            if (q->loc[0] < 0) continue;
            if (x_isg(q)) g_rm(X, 1, 0x89, q->loc[0], RBP, q->home);
            else for (h = 0; h < x_units(q); h++) v_save(X, q->loc[h], RBP, q->home + 64 * h);
        }
        g_imm(X, 0, RAX, X->nbar);
        x_jmp(X, X->resume[0]);
        x_here(X, X->resume[X->nbar]);
        for (l = X->saves[i]; *l; l++) {
            XWeb *q = &X->w[*l];
            if (q->loc[0] < 0) continue;
            if (x_isg(q)) g_rm(X, 1, 0x8b, q->loc[0], RBP, q->home);
            else for (h = 0; h < x_units(q); h++) v_load(X, q->loc[h], RBP, q->home + 64 * h);
        }
        k_load(X, 1, FR_E);
        X->hi = 0;
        return;
    }
    }
    if (x_scalar(X, i)) g_calc(X, i); else v_calc(X, i);
}

/* ---- control flow ---- */

static void x_wait(X64 *X, int b, int k) { /* the lanes in k have to go to block b, when it is its turn */
    if (!X->b[b].div) return; /* all lanes come there */
    k_tog(X, RAX, k);
    g_rm(X, 0, 0x09, RAX, RBP, FR_PEND + 4 * b);
}

static int x_goes(X64 *X, int b, int s) { XBlk *B = &X->b[b]; return !B->div || B->go[B->succ[0] != s]; }

static void x_end(X64 *X, int b) { /* of a block */
    XBlk *B = &X->b[b];
    int i = B->to - 1, op = B->to > B->from ? X->ins[i].op : 0, F = b + 1, T, c;
    if (op == I_RET) { if (B->div) x_lost(X, "several ends"); g_imm(X, 0, RAX, 0); x_jmp(X, X->resume[0]); return; }
    if (op != I_BR && op != I_BRZ) {
        T = op == I_JMP ? B->succ[0] : F;
        if (T <= b || x_goes(X, b, T)) { if (T != F || X->b[F].entry) x_jmp(X, X->b[T].lbody); return; }
        x_wait(X, T, 1);
        if (B->nxt != F) x_jmp(X, X->b[B->nxt].lentry);
        return;
    }
    T = X->lab2blk[X->ins[i].u.i];
    c = X->u[3 * i];
    if (!B->varies) { /* all go the same way */
        int cc = CC_NE, l;
        if (T == F) { if (x_goes(X, b, F)) { if (X->b[F].entry) x_jmp(X, X->b[F].lbody); } else { x_wait(X, T, 1); if (B->nxt != F) x_jmp(X, X->b[B->nxt].lentry); } X->fused = 0; return; }
        if (X->fused == c) cc = X->fcc; else { int r = g_src(X, c, RAX); g_rr(X, 0, 0x85, r, r); }
        X->fused = 0;
        if (op == I_BRZ) cc ^= 1;
        if (x_goes(X, b, T) && x_goes(X, b, F)) { x_jcc(X, cc, X->b[T].lbody); if (X->b[F].entry) x_jmp(X, X->b[F].lbody); return; }
        if (x_goes(X, b, T)) { x_jcc(X, cc, X->b[T].lbody); x_wait(X, F, 1); }
        else if (x_goes(X, b, F)) { x_jcc(X, cc ^ 1, X->b[F].lbody); x_wait(X, T, 1); }
        else {
            int e = x_label(X);
            l = x_label(X);
            x_jcc(X, cc, l);
            x_wait(X, F, 1); x_jmp(X, e);
            x_here(X, l); x_wait(X, T, 1);
            x_here(X, e);
        }
        if (B->nxt != F) x_jmp(X, X->b[B->nxt].lentry);
        return;
    }
    v_truth(X, c); /* k2 */
    k_op(X, op == I_BR ? K_AND : K_ANDN, 3, op == I_BR ? 1 : 2, op == I_BR ? 2 : 1); /* those that jump */
    k_op(X, op == I_BR ? K_ANDN : K_AND, 4, op == I_BR ? 2 : 1, op == I_BR ? 1 : 2); /* those that go on */
    if (T <= b) {
        x_wait(X, F, 4);
        k_test(X, 3);
        k_mov(X, 1, 3);
        x_jcc(X, CC_NE, X->b[T].lbody);
    } else {
        x_wait(X, T, 3);
        if (X->b[F].div && X->b[F].npred == 1 && B->nxt == F) { /* no need to pass them through memory */
            k_test(X, 4);
            x_jcc(X, CC_E, X->b[X->b[F].nxt].lentry);
            k_mov(X, 1, 4);
            x_jmp(X, X->b[F].lbody);
            return;
        }
        x_wait(X, F, 4);
    }
    if (B->nxt != F) x_jmp(X, X->b[B->nxt].lentry);
}

static void x_code(X64 *X) {
    static const uint8_t keep[] = {RBX, RBP, 12, 13, 14, 15};
    int i, b, start, nbar = 0;
    X->code.n = 0; X->nat = 0;
    for (i = 0; i < X->n; i++) nbar += X->ins[i].op == I_BARRIER;
    X->taken = x_alloc(X, (size_t)X->n + 1);
    X->resume = x_alloc(X, (size_t)(nbar + 2) * sizeof(int));
    for (i = 0; i <= nbar; i++) X->resume[i] = x_label(X); /* 0: the way out */
    for (b = 0; b < X->nb; b++) { X->b[b].lentry = x_label(X); X->b[b].lbody = x_label(X); }
    for (i = 0; i < 6; i++) g_enc(X, 0, 0x50 | (keep[i] & 7), 0, keep[i]); /* push */
    g_movr(X, 1, RBP, RDX);
    g_rm(X, 1, 0x89, 7, RBP, FR_W); g_rm(X, 1, 0x89, 6, RBP, FR_ARGS); g_rm(X, 0, 0x89, 8, RBP, FR_E);
    k_load(X, 1, FR_E);
    start = x_label(X);
    if (nbar) {
        g_rr(X, 0, 0x85, RCX, RCX); x_jcc(X, CC_E, start);
        for (i = 1; i <= nbar; i++) { g_ri(X, 0, 7, RCX, i); x_jcc(X, CC_E, X->resume[i]); }
    }
    x_here(X, start);
    v_const(X, 0, 0, 0);
    for (i = 0, b = 0; b < X->nb; b++) if (X->b[b].div) i = b + 1;
    for (b = 0; b < i; b += X->vb / 4) v_save(X, 0, RBP, FR_PEND + 4 * b);
    for (b = 0; b < X->nb; b++) if (!X->b[b].dead) {
        XBlk *B = &X->b[b];
        int last = B->to > B->from ? X->ins[B->to - 1].op : 0;
        X->cur = b;
        if (B->entry) {
            x_here(X, B->lentry);
            if (B->div) {
                k_load(X, 1, FR_PEND + 4 * b);
                g_storei(X, FR_PEND + 4 * b, 0);
                k_test(X, 1);
                x_jcc(X, CC_E, X->b[B->nxt].lentry);
            } else k_load(X, 1, FR_E);
        }
        x_here(X, B->lbody);
        X->hi = 0;
        X->fused = 0;
        X->paired = -1;
        for (i = B->from; i < B->to - (last == I_JMP || last == I_BR || last == I_BRZ || last == I_RET); i++) if (!x_skip(X, i) && i != X->paired && !X->taken[i]) x_ins(X, i);
        x_end(X, b);
    }
    for (i = 1; i <= nbar; i++) if (X->lab[X->resume[i]] < 0) x_here(X, X->resume[i]); /* in code that is never reached */
    x_here(X, X->resume[0]);
    xb(X, 0xc5); xb(X, 0xf8); xb(X, 0x77); /* vzeroupper */
    for (i = 5; i >= 0; i--) g_enc(X, 0, 0x58 | (keep[i] & 7), 0, keep[i]);
    xb(X, 0xc3);
    while (X->code.n % 64) xb(X, 0xcc);
    for (i = 0; i < X->nfix; i++) { int32_t to = X->lab[X->fix[i].lab], at = X->fix[i].pos; if (to < 0) x_bail(X, "a jump to nowhere"); to -= at + 4; memcpy(X->code.p + at, &to, 4); }
    for (i = 0; i < X->npfix; i++) { int32_t at = X->pfix[i].pos, to = (int32_t)X->code.n + X->pfix[i].lab - (at + 4 + X->pfix[i].tail); memcpy(X->code.p + at, &to, 4); }
    if (X->pool.n) buf_put(&X->code, X->pool.p, X->pool.n);
}

static int x_emit(rh_Module *m, int kernel, int lanes, int full, int avx2, uint64_t globals, int tidy, rh_X64 *out) { /* 1: with tidy it may work */
    X64 *X = calloc(1, sizeof *X);
    XMem *p, *q;
    int bad, again;
    memset(out, 0, sizeof *out);
    if (!X) { out->why = "no memory"; return -1; }
    X->C = m->priv; X->k = &m->kernel[kernel]; X->f = X->C->fnv[X->k->fn];
    X->ins = X->f->ins; X->n = X->f->nins; X->globals = globals; X->one = lanes == 1; X->full = full;
    X->avx2 = avx2; X->lanes = avx2 ? 8 : 16; X->vb = 4 * X->lanes;
    if ((bad = setjmp(X->err)) == 0) {
        if (tidy) x_tidy(X);
        x_blocks(X); x_graph(X); x_ssa(X); x_slots(X);
        { int i, j; for (i = 0; i < X->n; i++) if (x_effect(&X->ins[i])) { if (X->u[3 * i] || X->u[3 * i + 1]) for (j = 0; j < 3; j++) x_live(X, X->u[3 * i + j]); } }
        x_shapes(X); x_webs(X); x_registers(X); x_frame(X); x_code(X);
        out->code = X->code.p; out->n = X->code.n; out->frame = (size_t)X->frame; out->barriers = X->nbar;
        if (X->nat && (out->at = malloc((size_t)X->nat * sizeof(int))) != NULL) { memcpy(out->at, X->at, (size_t)X->nat * sizeof(int)); out->nat = X->nat; }
        if (X->nat && !out->at) { free(out->code); out->code = NULL; out->why = "no memory"; bad = 1; }
    } else { out->why = X->why; free(X->code.p); }
    again = X->irregular;
    free(X->pool.p);
    for (p = X->mem; p; p = q) { q = p->next; free(p); }
    free(X);
    return !bad ? 0 : again && !tidy ? 1 : -1;
}
int rh_emit_x64(rh_Module *m, int kernel, int lanes, int full, int avx2, uint64_t globals, rh_X64 *out) {
    int r = x_emit(m, kernel, lanes, full, avx2, globals, 0, out);
    if (r > 0) r = x_emit(m, kernel, lanes, full, avx2, globals, 1, out);
    return r;
}
