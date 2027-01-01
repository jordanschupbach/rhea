/* Machine code for functions of this computer: x86-64, one value per register,
   and ELF object files with them.

   Registers of the IR that live at the same time get different registers of the
   machine (a linear scan over intervals), or a place in the frame. Constants and
   addresses that have one definition are made where they are used. rax, rcx, rdx,
   r11, xmm14 and xmm15 are left for the steps of an instruction. */

enum { AX, CX, DX, BX, SP, BP, SI, DI, R8, R9, R10, R11, R12, R13, R14, R15 };
enum { NONE = -1, SPILLED = -2 };
#define I_DEAD 255

typedef struct { int base, idx, scale, glob; int64_t disp; } HM; /* base, idx: -1 for none; glob: index + 1, relative to rip */
typedef struct { int64_t off, add; int glob, type; } HRel;
typedef struct { Buf text; HRel *rel; int nrel, crel; } HObj;
typedef struct { int v, start, end, cross; double weight; } HLive;

typedef struct {
    CC *C; Func *f; HObj *o;
    int *def, *ndef, *use;     /* the instruction that defines a register, if ndef is 1 */
    uint8_t *rem;              /* it is made again at every use */
    int *loc; int64_t *home;   /* a register, NONE or SPILLED; its place in the frame */
    int64_t *slot;             /* places of the slots, from rbp */
    int64_t save, frame;       /* the registers for "..."; the size of the frame */
    int64_t *label;
    struct { int64_t at; int label; } *fix; int nfix, cfix;
    int saved[8], nsaved;
    EhSite *site; int nsite, csite, gap; /* calls that may throw */
    int64_t asmarea, out;      /* room for h_asm; bytes for arguments of calls, at the stack pointer */
} HX;

static void h_asm(HX *X, Asm *s, Tok *t);
static void eh_tables(CC *C, Func *f, const EhSite *s, int ns, const int64_t *label, int64_t at, int64_t size, const int *saved, int nsaved);
static int op_ijmp(const Func *f, const Ins *i, int *end);
static int as_register(const char *s, int *size);

static int h_flo(HX *X, int v) { return X->f->reg[v] >= F32; }
static int h_wide(HX *X, int v) { return X->f->reg[v] == I64 || X->f->reg[v] == F64; }

/* ---- encoding ---- */

static void h_b(HX *X, int c) { char b = (char)c; buf_put(&X->o->text, &b, 1); }
static void h_d(HX *X, int64_t v) { int32_t d = (int32_t)v; buf_put(&X->o->text, (const char *)&d, 4); }
static void h_q(HX *X, int64_t v) { buf_put(&X->o->text, (const char *)&v, 8); }
static void h_rel(HX *X, int glob, int type, int64_t add) {
    HObj *o = X->o;
    GROW(o->rel, o->nrel, o->crel);
    o->rel[o->nrel].off = (int64_t)o->text.n; o->rel[o->nrel].glob = glob; o->rel[o->nrel].type = type; o->rel[o->nrel++].add = add;
    X->C->glob[glob].used = 1;
}
enum { R_64 = 1, R_PC32 = 2, R_PLT32 = 4, R_32 = 10, R_GOTTPOFF = 22, R_GOTPCRELX = 42 };

static HM hm(int base, int64_t disp) { HM m; m.base = base; m.idx = -1; m.scale = 0; m.glob = 0; m.disp = disp; return m; }

/* An instruction with a ModRM byte: pfx is 0, 0x66, 0xf2 or 0xf3; op one to three bytes; tail the
   number of bytes that follow; byte: the registers are of 8 bits. type: that of the relocation. */
static void h_op(HX *X, int pfx, int w, int op, int reg, int rm, const HM *m, int tail, int byte, int type) {
    int rex = (w ? 8 : 0) | (reg & 8 ? 4 : 0);
    if (m) rex |= (m->base >= 8 ? 1 : 0) | (m->idx >= 8 ? 2 : 0); else rex |= rm & 8 ? 1 : 0;
    if (rex || (byte && ((reg >= 4 && reg < 8) || (!m && rm >= 4 && rm < 8)))) rex |= 0x40;
    if (pfx) h_b(X, pfx);
    if (rex) h_b(X, rex);
    if (op > 0xffff) h_b(X, op >> 16);
    if (op > 0xff) h_b(X, op >> 8);
    h_b(X, op);
    reg = (reg & 7) << 3;
    if (!m) { h_b(X, 0xc0 | reg | (rm & 7)); return; }
    if (m->glob) { h_b(X, reg | 5); h_rel(X, m->glob - 1, type ? type : R_PC32, m->disp - 4 - tail); h_d(X, 0); return; }
    {
        int sib = m->idx >= 0 || m->base < 0 || (m->base & 7) == 4;
        int mod = m->base < 0 || (!m->disp && (m->base & 7) != 5) ? 0 : m->disp == (int8_t)m->disp ? 1 : 2;
        h_b(X, mod << 6 | reg | (sib ? 4 : m->base & 7));
        if (sib) h_b(X, m->scale << 6 | (m->idx < 0 ? 4 : m->idx & 7) << 3 | (m->base < 0 ? 5 : m->base & 7));
        if (mod == 1) h_b(X, (int)m->disp); else if (mod == 2 || m->base < 0) h_d(X, m->disp);
    }
}
static void h_rr(HX *X, int w, int op, int reg, int rm) { h_op(X, 0, w, op, reg, rm, NULL, 0, 0, 0); }
static void h_rm(HX *X, int w, int op, int reg, HM m) { h_op(X, 0, w, op, reg, 0, &m, 0, 0, 0); }
static void h_movr(HX *X, int w, int d, int s) { if (d != s) h_rr(X, w, 0x8b, d, s); }
static void h_movi(HX *X, int d, int64_t v) { /* leaves the flags alone */
    if (v == (int64_t)(uint32_t)v) { if (d & 8) h_b(X, 0x41); h_b(X, 0xb8 | (d & 7)); h_d(X, v); }
    else if (v == (int32_t)v) { h_rr(X, 1, 0xc7, 0, d); h_d(X, v); }
    else { h_b(X, 0x48 | (d & 8 ? 1 : 0)); h_b(X, 0xb8 | (d & 7)); h_q(X, v); }
}
static void h_alui(HX *X, int w, int k, int r, int64_t v) { /* k: 0 add, 1 or, 4 and, 5 sub, 6 xor, 7 cmp */
    int s = v == (int8_t)v;
    h_rr(X, w, s ? 0x83 : 0x81, k, r);
    if (s) h_b(X, (int)v); else h_d(X, v);
}
static void h_jump(HX *X, int cc, int label) { /* cc: -1 always */
    if (cc < 0) h_b(X, 0xe9); else { h_b(X, 0x0f); h_b(X, 0x80 | cc); }
    GROW(X->fix, X->nfix, X->cfix);
    X->fix[X->nfix].at = (int64_t)X->o->text.n; X->fix[X->nfix++].label = label;
    h_d(X, 0);
}
static size_t h_skip(HX *X, int cc) { if (cc < 0) h_b(X, 0xeb); else h_b(X, 0x70 | cc); h_b(X, 0); return X->o->text.n; } /* a short jump to where h_here is called */
static void h_here(HX *X, size_t from) { X->o->text.p[from - 1] = (char)(X->o->text.n - from); }

/* ---- operands ---- */

static Ins *h_def(HX *X, int v) { return X->rem[v] ? &X->f->ins[X->def[v]] : NULL; }
static int h_isimm(HX *X, int v, int64_t *i) { /* a constant that fits into an instruction */
    Ins *p = v ? h_def(X, v) : NULL;
    if (!p || p->op != I_ICONST) return 0;
    *i = p->ty == I64 ? p->u.i : (int32_t)p->u.i;
    return *i == (int32_t)*i;
}
static int h_local(CC *C, Global *g) { /* is it certain to be in the same file, after linking? */
    if (!g->fn) return 1;
    if (g->fn->weak && !g->fn->body && !g->fn->defined) return 0;
    if (g->isfunc) return g->fn->isstatic || g->fn->hidden || (g->fn->body && !g->fn->external);
    (void)C;
    return g->fn->isstatic || g->fn->hidden;
}
static HM h_home(HX *X, int v) { return hm(BP, X->home[v]); }

static int h_pool(CC *C, const void *p, int size) { /* a constant in memory: index of the global */
    int i;
    for (i = 0; i < C->nglob; i++) if (C->glob[i].isstr == 2 && C->glob[i].size == size && !memcmp(C->glob[i].data, p, (size_t)size)) return i;
    i = glob_new(C, size, size) - 1;
    C->glob[i].isstr = 2;
    C->glob[i].def = C->glob[i].isstatic = 1;
    memcpy(C->glob[i].data, p, (size_t)size);
    return i;
}
static HM h_constm(HX *X, Ins *p) {
    float s = (float)p->u.f;
    HM m = hm(-1, 0);
    m.glob = h_pool(X->C, p->ty == F32 ? (const void *)&s : &p->u.f, p->ty == F32 ? 4 : 8) + 1;
    return m;
}

static void h_make(HX *X, Ins *p, int r) { /* a constant or an address, in a general register */
    HM m;
    switch (p->op) {
    case I_ICONST: h_movi(X, r, p->ty == I64 ? p->u.i : (int64_t)(uint32_t)p->u.i); return;
    case I_SLOT: h_rm(X, 1, 0x8d, r, hm(BP, X->slot[p->u.i] + p->sub * 16)); return;
    case I_FRAME: h_rm(X, 1, 0x8d, r, hm(BP, p->u.i >= FRAME_ARGS ? 16 + p->u.i - FRAME_ARGS : X->save + p->u.i)); return;
    }
    {
        Global *g = &X->C->glob[p->u.i];
        m = hm(-1, 0);
        m.glob = (int)p->u.i + 1;
        if (g->fn && g->fn->istls) { /* mov r, fs:0; add r, [the offset of the variable] */
            h_b(X, 0x64);
            m.glob = 0;
            h_rm(X, 1, 0x8b, r, m);
            m.glob = (int)p->u.i + 1;
            h_op(X, 0, 1, 0x03, r, 0, &m, 0, 0, R_GOTTPOFF);
        } else if (h_local(X->C, g)) h_rm(X, 1, 0x8d, r, m);
        else h_op(X, 0, 1, 0x8b, r, 0, &m, 0, 0, R_GOTPCRELX);
    }
}
static int h_ri(HX *X, int v, int scratch) { /* the general register that has v; scratch, if it must be loaded */
    if (X->rem[v]) { h_make(X, h_def(X, v), scratch); return scratch; }
    if (X->loc[v] >= 0) return X->loc[v];
    h_rm(X, h_wide(X, v), 0x8b, scratch, h_home(X, v));
    return scratch;
}
static int h_isflom(HX *X, int v, HM *m) { /* is this number in memory? */
    if (X->rem[v]) { *m = h_constm(X, h_def(X, v)); return 1; }
    if (X->loc[v] >= 0) return 0;
    *m = h_home(X, v);
    return 1;
}
static void h_loadf(HX *X, int v, int r) {
    HM m;
    if (X->rem[v] && h_def(X, v)->u.f == 0 && !signbit(h_def(X, v)->u.f)) h_rr(X, 0, 0x0f57, r, r);
    else if (h_isflom(X, v, &m)) h_op(X, h_wide(X, v) ? 0xf2 : 0xf3, 0, 0x0f10, r, 0, &m, 0, 0, 0);
    else if (X->loc[v] != r) h_rr(X, 0, 0x0f28, r, X->loc[v]);
}
static int h_rf(HX *X, int v, int scratch) { if (!X->rem[v] && X->loc[v] >= 0) return X->loc[v]; h_loadf(X, v, scratch); return scratch; }
static int h_rd(HX *X, int v, int scratch) { return X->loc[v] >= 0 ? X->loc[v] : scratch; } /* where to put a result */
static void h_wd(HX *X, int v, int r) { /* it is there now */
    HM m;
    if (X->loc[v] >= 0) { if (h_flo(X, v)) { if (r != X->loc[v]) h_rr(X, 0, 0x0f28, X->loc[v], r); } else h_movr(X, h_wide(X, v), X->loc[v], r); return; }
    if (X->loc[v] == NONE) return;
    m = h_home(X, v);
    if (h_flo(X, v)) h_op(X, h_wide(X, v) ? 0xf2 : 0xf3, 0, 0x0f11, r, 0, &m, 0, 0, 0);
    else h_rm(X, h_wide(X, v), 0x89, r, m);
}
static void h_fop(HX *X, int pfx, int op, int d, int v) { /* d = d op v */
    HM m;
    if (h_isflom(X, v, &m)) h_op(X, pfx, 0, op, d, 0, &m, 0, 0, 0);
    else h_op(X, pfx, 0, op, d, X->loc[v], NULL, 0, 0, 0);
}

/* The operand of a load or store: address a + index c << sub, + imm. Uses r11 and rcx. */
static HM h_mem(HX *X, Ins *i) {
    Ins *p = h_def(X, i->a);
    HM m = hm(-1, i->u.i);
    if (i->c) { m.idx = h_ri(X, i->c, CX); m.scale = i->sub; }
    if (p && p->op == I_SLOT) { m.base = BP; m.disp += X->slot[p->u.i] + p->sub * 16; }
    else if (p && p->op == I_FRAME) { m.base = BP; m.disp += p->u.i >= FRAME_ARGS ? 16 + p->u.i - FRAME_ARGS : X->save + p->u.i; }
    else if (p && p->op == I_GLOBAL && !i->c && h_local(X->C, &X->C->glob[p->u.i]) && !(X->C->glob[p->u.i].fn && X->C->glob[p->u.i].fn->istls)) m.glob = (int)p->u.i + 1;
    else m.base = h_ri(X, i->a, R11);
    return m;
}

/* ---- preparations ---- */

static int h_uses(Func *f, Ins *i, int **u) { /* the operands */
    int n = 0, j;
    Call *k;
    switch (i->op) {
    case I_DEAD: case I_LABEL: case I_JMP: case I_ENTRY: case I_TRAP: return 0;
    case I_RET: for (j = 0; j < f->nret; j++) u[n++] = &f->ret[j].r; return n;
    case I_ASM: { Asm *s = f->as[i->u.i]; for (j = 0; j < s->nop; j++) { AsmOp *o = &s->op[j]; if (o->kind == 'i' || o->kind == 'M') continue; if (!o->out || o->kind == 'm') u[n++] = &o->r; else if (o->in) u[n++] = &o->in; } return n; }
    case I_CALL: k = &f->call[i->u.i]; for (j = 0; j < k->narg; j++) u[n++] = &k->arg[j].r; if (k->fn) u[n++] = &k->fn; return n;
    }
    if (i->a) u[n++] = &i->a;
    if (i->b) u[n++] = &i->b;
    if (i->c) u[n++] = &i->c;
    return n;
}
static int h_defs(Func *f, Ins *i, int *d) {
    int n = 0, j;
    if (i->op == I_DEAD) return 0;
    if (i->op == I_ENTRY) { for (j = 0; j < f->call[0].narg; j++) if (f->call[0].arg[j].ty != V128) d[n++] = f->call[0].arg[j].r; return n; }
    if (i->op == I_CALL) { Call *k = &f->call[i->u.i]; for (j = 0; j < k->nres; j++) if (k->res[j].ty != V128) d[n++] = k->res[j].r; return n; }
    if (i->op == I_ASM) { Asm *s = f->as[i->u.i]; for (j = 0; j < s->nout; j++) if (s->op[j].kind == 'r' || s->op[j].kind == 'x') d[n++] = s->op[j].r; return n; }
    if (i->d) d[n++] = i->d;
    return n;
}
static int h_ends(int op) { return op == I_JMP || op == I_BR || op == I_BRZ || op == I_RET || op == I_TRAP || op == I_IJMP || op == I_EDGE; }

/* Has v still the value at instruction i that it had at k? */
static int h_same(HX *X, int v, int k, int i) {
    if (X->rem[v]) return 1;
    if (i - k > 200) return 0;
    for (k++; k < i; k++) {
        Ins *p = &X->f->ins[k];
        int j;
        if (p->op == I_LABEL || p->op == I_ENTRY) return 0;
        if (p->op == I_CALL) { for (j = 0; j < X->f->call[p->u.i].nres; j++) if (X->f->call[p->u.i].res[j].r == v) return 0; }
        else if (p->op == I_ASM) return 0;
        else if (p->op != I_DEAD && p->d == v) return 0;
    }
    return 1;
}

static void h_address(HX *X, int n) { /* takes additions and shifts into the address of a load or store */
    Ins *i = &X->f->ins[n], *p;
    int64_t v;
    i->c = i->sub = 0;
    for (;;) {
        int k = X->def[i->a];
        if (X->rem[i->a] || X->ndef[i->a] != 1) return;
        p = &X->f->ins[k];
        if (p->op != O_ADD || p->ty != I64 || k > n) return;
        if (h_isimm(X, p->b, &v) && i->u.i + v == (int32_t)(i->u.i + v)) { if (!h_same(X, p->a, k, n)) return; i->u.i += v; i->a = p->a; continue; }
        if (i->c || X->use[i->a] != 1 || !h_same(X, p->a, k, n) || !h_same(X, p->b, k, n)) return;
        i->a = p->a;
        i->c = p->b;
        p = X->ndef[i->c] == 1 && !X->rem[i->c] ? &X->f->ins[k = X->def[i->c]] : NULL;
        if (p && k < n && p->op == O_MUL && p->ty == I64 && X->use[i->c] == 1 && h_isimm(X, p->b, &v) && (v == 1 || v == 2 || v == 4 || v == 8) && h_same(X, p->a, k, n)) {
            i->c = p->a;
            i->sub = (uint8_t)(v == 8 ? 3 : v / 2);
        }
    }
}

static int h_pure(Ins *i) {
    switch (i->op) {
    case I_STORE: case I_CALL: case I_EDGE: case I_LABEL: case I_JMP: case I_BR: case I_BRZ: case I_RET: case I_ENTRY: case I_TRAP: case I_DEAD: case I_ATOM: case I_FENCE: case I_ALLOCA: case I_SETSP: case I_X87: case I_ASM: case I_IJMP: return 0;
    case I_LOAD: return !i->vol;
    }
    return 1;
}

static void h_count(HX *X, int **u, int *d) {
    Func *f = X->f;
    int i, j, n;
    memset(X->use, 0, (size_t)f->nreg * sizeof *X->use);
    memset(X->ndef, 0, (size_t)f->nreg * sizeof *X->ndef);
    for (i = 0; i < f->nins; i++) {
        for (n = h_uses(f, &f->ins[i], u), j = 0; j < n; j++) X->use[*u[j]]++;
        for (n = h_defs(f, &f->ins[i], d), j = 0; j < n; j++) { X->ndef[d[j]]++; X->def[d[j]] = i; }
    }
}

static int h_order(const void *a, const void *b) { const HLive *x = a, *y = b; return x->start != y->start ? (x->start > y->start) - (x->start < y->start) : (x->v > y->v) - (x->v < y->v); }

/* Finds how long the registers live, and gives them places. */
static void h_allocate(HX *X, int **u, int *d) {
    static const int8_t ints[] = {SI, DI, R8, R9, R10, BX, R12, R13, R14, R15};
    static const int8_t argreg[] = {DI, SI, DX, CX, R8, R9};
    Func *f = X->f;
    int nb = 0, i, j, b, n, nl = 0, words = (f->nreg + 63) / 64, changed, na[2] = {0, 0};
    int *first = cc_xalloc(NULL, (size_t)(f->nins + 2) * sizeof *first), *of = cc_xalloc(NULL, (size_t)(f->nlabel + 1) * sizeof *of), *hint = cc_xalloc(NULL, (size_t)f->nreg * sizeof *hint), *want = cc_xalloc(NULL, (size_t)f->nreg * sizeof *want);
    int *calls = cc_xalloc(NULL, (size_t)(f->nins + 1) * sizeof *calls), *depth = cc_xalloc(NULL, (size_t)(f->nins + 1) * sizeof *depth);
    uint64_t *in, *out, *use, *def;
    HLive *l = cc_xalloc(NULL, (size_t)f->nreg * sizeof *l), *act[2][16];
    uint8_t busy[2][16];
    memset(hint, 0, (size_t)f->nreg * sizeof *hint);
    memset(busy, 0, sizeof busy);
    for (i = 0; i < f->nreg; i++) { want[i] = -1; X->loc[i] = SPILLED; }
    for (i = 0; i < f->nins; i++) {
        if (!i || f->ins[i].op == I_LABEL || h_ends(f->ins[i - 1].op)) first[nb++] = i;
        if (f->ins[i].op == I_LABEL) of[f->ins[i].u.i] = nb - 1;
    }
    first[nb] = f->nins;
    /* how deep in loops: a jump back is the end of one */
    memset(depth, 0, (size_t)(f->nins + 1) * sizeof *depth);
    for (i = 0; i < f->nins; i++) if (f->ins[i].op == I_JMP || f->ins[i].op == I_BR || f->ins[i].op == I_BRZ) { j = first[of[f->ins[i].u.i]]; if (j <= i) { depth[j]++; depth[i + 1]--; } }
    for (i = 0; i < f->nins; i++) if (f->ins[i].op == I_IJMP) for (n = op_ijmp(f, &f->ins[i], &b); n < b; n += 2) { j = first[of[f->taken[n]]]; if (j <= i) { depth[j]++; depth[i + 1]--; } }
    for (i = 1; i < f->nins; i++) depth[i] += depth[i - 1];
    in = cc_xalloc(NULL, (size_t)nb * 4 * (size_t)words * 8 + 8);
    memset(in, 0, (size_t)nb * 4 * (size_t)words * 8);
    out = in + (size_t)nb * (size_t)words; use = out + (size_t)nb * (size_t)words; def = use + (size_t)nb * (size_t)words;
#define BITS(p, b) ((p) + (size_t)(b) * (size_t)words)
#define HAS(p, v) ((p)[(v) >> 6] >> ((v) & 63) & 1)
#define PUT(p, v) ((p)[(v) >> 6] |= (uint64_t)1 << ((v) & 63))
    for (i = 0; i < f->nreg; i++) { l[i].v = i; l[i].start = INT32_MAX; l[i].end = -1; l[i].weight = 0; l[i].cross = 0; }
#define AT(v, p) do { if (l[v].start > (p)) l[v].start = (p); if (l[v].end < (p)) l[v].end = (p); } while (0)
    for (b = 0; b < nb; b++) for (i = first[b]; i < first[b + 1]; i++) {
        double w = depth[i] > 8 ? 1e8 : pow(10, depth[i]);
        for (n = h_uses(f, &f->ins[i], u), j = 0; j < n; j++) { int v = *u[j]; if (X->rem[v]) continue; if (!HAS(BITS(def, b), v)) PUT(BITS(use, b), v); AT(v, i * 2); l[v].weight += w; }
        for (n = h_defs(f, &f->ins[i], d), j = 0; j < n; j++) { int v = d[j]; if (X->rem[v]) continue; PUT(BITS(def, b), v); AT(v, i * 2 + 1); l[v].weight += w; }
    }
    do {
        changed = 0;
        for (b = nb - 1; b >= 0; b--) {
            Ins *e = &f->ins[first[b + 1] - 1];
            uint64_t *o = BITS(out, b), *p = BITS(in, b);
            int s[2], ns = 0, k;
            if (e->op == I_JMP || e->op == I_BR || e->op == I_BRZ || e->op == I_EDGE) s[ns++] = of[e->u.i];
            if (e->op != I_JMP && e->op != I_RET && e->op != I_TRAP && e->op != I_IJMP && b + 1 < nb) s[ns++] = b + 1;
            for (k = 0; k < words; k++) {
                uint64_t v = ns ? BITS(in, s[0])[k] : 0;
                if (ns > 1) v |= BITS(in, s[1])[k];
                if (e->op == I_IJMP) for (n = op_ijmp(f, e, &j); n < j; n += 2) v |= BITS(in, of[f->taken[n]])[k];
                o[k] = v;
                v = BITS(use, b)[k] | (v & ~BITS(def, b)[k]);
                if (v != p[k]) { p[k] = v; changed = 1; }
            }
        }
    } while (changed);
    for (b = 0; b < nb; b++) for (i = 0; i < words; i++) {
        uint64_t p = BITS(in, b)[i], o = BITS(out, b)[i];
        for (j = 0; p | o; j++, p >>= 1, o >>= 1) { int v = i * 64 + j; if (p & 1) AT(v, first[b] * 2); if (o & 1) AT(v, first[b + 1] * 2 - 1); }
    }
    for (n = 0, i = 0; i < f->nins; i++) { /* the number of calls before each instruction; hints */
        Ins *p = &f->ins[i];
        calls[i] = n;
        if (p->op == I_CALL) {
            Call *k = &f->call[p->u.i];
            for (j = 0; j < k->narg; j++) if (k->arg[j].at < 32 && k->arg[j].ty != V128) want[k->arg[j].r] = k->arg[j].at >= 16 ? k->arg[j].at - 16 : argreg[k->arg[j].at];
            n++;
        } else if (p->op == I_ASM) n++;
        else if (p->op == I_ENTRY) { for (j = 0; j < f->call[0].narg; j++) if (f->call[0].arg[j].at < 32 && f->call[0].arg[j].ty != V128) want[f->call[0].arg[j].r] = f->call[0].arg[j].at >= 16 ? f->call[0].arg[j].at - 16 : argreg[f->call[0].arg[j].at]; }
        else if (p->op != I_DEAD && p->d && p->a && p->op != I_LOAD && f->reg[p->d] == f->reg[p->a]) { if (!hint[p->d]) hint[p->d] = p->a; if (!hint[p->a]) hint[p->a] = p->d; }
    }
    calls[f->nins] = n;
    for (i = 1; i < f->nreg; i++) if (l[i].end >= 0) {
        int s = l[i].start, e = l[i].end; /* a call at c is crossed if s <= 2c and e > 2c */
        HLive v = l[i];
        v.cross = calls[(e + 1) / 2] > calls[(s + 1) / 2];
        v.weight /= (double)(e - s + 2);
        l[nl++] = v;
    }
    qsort(l, (size_t)nl, sizeof *l, h_order);
    for (i = 0; i < nl; i++) {
        HLive *v = &l[i];
        int c = h_flo(X, v->v), r = -1, k, lo, hi;
        for (j = 0; j < na[c]; j++) if (act[c][j]->end < v->start) { busy[c][X->loc[act[c][j]->v]] = 0; act[c][j--] = act[c][--na[c]]; }
        X->loc[v->v] = SPILLED;
        if (c) { lo = 0; hi = v->cross ? 0 : 14; } else { lo = v->cross ? 5 : 0; hi = 10; }
#define PICK(q) do { int q_ = (q); if (r < 0 && q_ >= 0) for (k = lo; k < hi; k++) if ((c ? k : ints[k]) == q_ && !busy[c][q_]) r = q_; } while (0)
        if (hint[v->v] && !X->rem[hint[v->v]]) PICK(X->loc[hint[v->v]]);
        PICK(want[v->v]);
        if (hint[v->v]) PICK(want[hint[v->v]]);
        if (c) { for (k = hi - 1; k >= lo && r < 0; k--) if (!busy[c][k]) r = k; } else for (k = lo; k < hi && r < 0; k++) if (!busy[c][ints[k]]) r = ints[k];
        if (r < 0) { /* one of them has to stay in the frame */
            HLive *w = NULL;
            int at = 0;
            for (j = 0; j < na[c]; j++) {
                int ok = 0;
                for (k = lo; k < hi; k++) ok |= (c ? k : ints[k]) == X->loc[act[c][j]->v];
                if (ok && (!w || act[c][j]->weight < w->weight)) { w = act[c][j]; at = j; }
            }
            if (!w || w->weight >= v->weight) continue;
            r = X->loc[w->v];
            X->loc[w->v] = SPILLED;
            act[c][at] = act[c][--na[c]];
        }
        X->loc[v->v] = r;
        busy[c][r] = 1;
        act[c][na[c]++] = v;
    }
    for (i = 0; i < nl; i++) {
        int r = X->loc[l[i].v];
        if (r == SPILLED) { X->frame += 8; X->home[l[i].v] = -X->frame; }
        else if (!h_flo(X, l[i].v) && (r == BX || r >= R12)) { for (j = 0; j < X->nsaved && X->saved[j] != r; j++) {} if (j == X->nsaved) X->saved[X->nsaved++] = r; }
    }
    free(first); free(of); free(hint); free(want); free(calls); free(depth); free(in); free(l);
}

/* ---- instructions ---- */

typedef struct { int d, s, w; } HMove;
static void h_moves(HX *X, HMove *m, int n, int flo) { /* all at once */
    while (n) {
        int i, j;
        for (i = 0; i < n; i++) {
            for (j = 0; j < n && (j == i || m[j].s != m[i].d); j++) {}
            if (j == n) break;
        }
        if (i == n) { /* a circle: one of them waits elsewhere */
            int t = 15, s = m[0].s;
            if (!flo) { /* both registers are exchanged */
                int d = m[0].d;
                h_rr(X, 1, 0x87, d, s);
                m[0].s = d;
                for (j = 1; j < n; j++) if (m[j].s == d) m[j].s = s; else if (m[j].s == s) m[j].s = d;
                continue;
            }
            h_rr(X, 0, 0x0f28, t, s);
            for (j = 0; j < n; j++) if (m[j].s == s) m[j].s = t;
            continue;
        }
        if (m[i].d != m[i].s) { if (flo) h_rr(X, 0, 0x0f28, m[i].d, m[i].s); else h_movr(X, m[i].w, m[i].d, m[i].s); }
        m[i] = m[--n];
    }
}
static const int8_t h_args[] = {DI, SI, DX, CX, R8, R9};

static void h_call(HX *X, Call *k) {
    HMove m[2][8];
    int n[2] = {0, 0}, i, r;
    int64_t at;
    for (i = 0; i < k->narg; i++) {
        Place *p = &k->arg[i];
        int64_t v;
        if (p->ty == V128) { if (p->at >= 32) cc_error(X->C, NULL, "internal: a vector on the stack"); continue; }
        if (p->at < 32) { if (!X->rem[p->r] && X->loc[p->r] >= 0) { HMove *q = &m[p->ty >= F32][n[p->ty >= F32]++]; q->d = p->at >= 16 ? p->at - 16 : h_args[p->at]; q->s = X->loc[p->r]; q->w = p->ty == I64; } continue; }
        if (p->ty >= F32) { HM to = hm(SP, p->at - 32); r = h_rf(X, p->r, 15); h_op(X, p->ty == F64 ? 0xf2 : 0xf3, 0, 0x0f11, r, 0, &to, 0, 0, 0); }
        else if (h_isimm(X, p->r, &v)) { HM to = hm(SP, p->at - 32); h_op(X, 0, 1, 0xc7, 0, 0, &to, 4, 0, 0); h_d(X, v); }
        else { r = h_ri(X, p->r, AX); h_rm(X, 1, 0x89, r, hm(SP, p->at - 32)); }
    }
    if (!k->global && !k->landing) h_movr(X, 1, R11, h_ri(X, k->fn, R11));
    h_moves(X, m[0], n[0], 0);
    h_moves(X, m[1], n[1], 1);
    for (i = 0; i < k->narg; i++) {
        Place *p = &k->arg[i];
        if (p->ty != V128 && (p->at >= 32 || (!X->rem[p->r] && X->loc[p->r] >= 0))) continue;
        if (p->ty == V128) h_rm(X, 0, 0x0f10, p->at - 16, hm(BP, X->slot[h_def(X, p->r)->u.i]));
        else if (p->ty >= F32) h_loadf(X, p->r, p->at - 16); else h_ri(X, p->r, h_args[p->at]);
    }
    if (k->nfp >= 0) h_movi(X, AX, k->nfp);
    if (k->landing) goto results;
    at = (int64_t)X->o->text.n;
    if (k->global) { h_b(X, 0xe8); h_rel(X, k->global - 1, R_PLT32, -4); h_d(X, 0); }
    else h_rr(X, 0, 0xff, 2, R11);
    if (X->f->lsda && k->mode == 1) {
        EhSite *s = X->nsite ? &X->site[X->nsite - 1] : NULL;
        if (s && !X->gap && s->pad == k->pad && s->act == k->act) s->to = (int64_t)X->o->text.n;
        else { GROW(X->site, X->nsite, X->csite); s = &X->site[X->nsite++]; s->from = at; s->to = (int64_t)X->o->text.n; s->pad = k->pad; s->act = k->act; }
        X->gap = 0;
    } else if (k->mode == 2) X->gap = 1; /* a call that is in no range ends the program if it throws */
results:
    for (i = 0; i < 2; i++) if (k->x87[i]) { Ins *p = h_def(X, k->x87[i]); h_rm(X, 0, 0xdb, 7, hm(BP, X->slot[p->u.i] + p->sub * 16)); }
    if (k->nres == 1 && k->res[0].ty == V128) { h_rm(X, 0, 0x0f11, 0, hm(BP, X->slot[h_def(X, k->res[0].r)->u.i])); return; }
    if (k->nres == 2 && k->res[1].at == 17) h_rr(X, 0, 0x0f28, 15, 1);
    for (i = 0; i < k->nres; i++) h_wd(X, k->res[i].r, k->res[i].at == 17 ? 15 : k->res[i].at == 16 ? 0 : k->res[i].at == 1 ? DX : AX);
}

static void h_entry(HX *X) {
    Call *k = &X->f->call[0];
    HMove m[2][8];
    int n[2] = {0, 0}, i;
    for (i = 0; i < k->narg; i++) {
        Place *p = &k->arg[i];
        int r = p->at >= 16 ? p->at - 16 : h_args[p->at & 7];
        if (p->ty == V128) { h_rm(X, 0, 0x0f11, r, hm(BP, X->slot[h_def(X, p->r)->u.i])); continue; }
        if (p->at >= 32 || X->loc[p->r] == NONE) continue;
        if (X->loc[p->r] == SPILLED) h_wd(X, p->r, r);
        else { HMove *q = &m[p->ty >= F32][n[p->ty >= F32]++]; q->d = X->loc[p->r]; q->s = r; q->w = p->ty == I64; }
    }
    h_moves(X, m[0], n[0], 0);
    h_moves(X, m[1], n[1], 1);
    for (i = 0; i < k->narg; i++) {
        Place *p = &k->arg[i];
        HM from = hm(BP, 16 + p->at - 32);
        int r;
        if (p->at < 32 || p->ty == V128 || X->loc[p->r] == NONE) continue;
        if (p->ty >= F32) { r = h_rd(X, p->r, 15); h_op(X, p->ty == F64 ? 0xf2 : 0xf3, 0, 0x0f10, r, 0, &from, 0, 0, 0); }
        else { r = h_rd(X, p->r, AX); h_rm(X, p->ty == I64, 0x8b, r, from); }
        h_wd(X, p->r, r);
    }
}

/* Compares; returns the condition code. *par: 1 if the parity flag must be clear too, 2 if set is true as well. */
static int h_compare(HX *X, Ins *i, int *par) {
    static const uint8_t s[] = {4, 5, 0xc, 0xe, 0xf, 0xd}, u[] = {4, 5, 2, 6, 7, 3}, f[] = {4, 5, 7, 3, 7, 3};
    int a = i->a, b = i->b, k = i->op - O_EQ;
    int64_t v;
    *par = 0;
    if (i->mt >= F32) {
        if (i->op == O_LT || i->op == O_LE) { a = i->b; b = i->a; }
        h_fop(X, i->mt == F64 ? 0x66 : 0, 0x0f2e, h_rf(X, a, 15), b);
        if (i->op == O_EQ) *par = 1;
        if (i->op == O_NE) *par = 2;
        return f[k];
    }
    if (h_isimm(X, b, &v)) {
        int r = h_ri(X, a, AX), w = i->mt >= I64;
        if (v) h_alui(X, w, 7, r, v); else h_rr(X, w, 0x85, r, r);
    } else {
        int r = h_ri(X, a, AX);
        if (!X->rem[b] && X->loc[b] < 0) h_rm(X, i->mt >= I64, 0x3b, r, h_home(X, b)); else h_rr(X, i->mt >= I64, 0x3b, r, h_ri(X, b, CX));
    }
    return i->mt == U32 || i->mt == U64 ? u[k] : s[k];
}

static void h_int(HX *X, Ins *i) { /* arithmetic with integers */
    static const uint8_t ext[] = {0, 5, 0, 0, 0, 4, 1, 6}, opc[] = {0x03, 0x2b, 0, 0, 0, 0x23, 0x0b, 0x33};
    int w = i->ty == I64, op = i->op, a = i->a, b = i->b, d, r;
    int64_t v;
    if (op == O_NEG || op == O_NOT) {
        r = h_ri(X, a, AX);
        d = h_rd(X, i->d, AX);
        h_movr(X, w, d, r);
        h_rr(X, w, 0xf7, op == O_NEG ? 3 : 2, d);
        h_wd(X, i->d, d);
        return;
    }
    if (op == O_DIV || op == O_REM) {
        int uns = i->mt == U32 || i->mt == U64;
        if (h_isimm(X, b, &v) && v > 0 && !(v & (v - 1))) { /* a power of 2 */
            int n = 0, t;
            while ((int64_t)1 << n < v) n++;
            r = h_ri(X, a, AX);
            if (uns || !n) {
                h_movr(X, w, AX, r);
                if (op == O_REM) h_alui(X, w, 4, AX, v - 1); else if (n) { h_rr(X, w, 0xc1, 5, AX); h_b(X, n); }
            } else { /* rounds to zero */
                h_movr(X, w, CX, r);
                t = w ? 63 : 31;
                h_movr(X, w, AX, CX);
                h_rr(X, w, 0xc1, 7, CX); h_b(X, t);
                h_rr(X, w, 0xc1, 5, CX); h_b(X, t + 1 - n);
                h_rr(X, w, 0x03, AX, CX);
                if (op == O_DIV) { h_rr(X, w, 0xc1, 7, AX); h_b(X, n); }
                else { h_alui(X, w, 4, AX, v - 1); h_rr(X, w, 0x2b, AX, CX); }
            }
            h_wd(X, i->d, AX);
            return;
        }
        r = h_ri(X, b, CX);
        h_movr(X, w, AX, h_ri(X, a, AX));
        if (uns) h_rr(X, 0, 0x33, DX, DX); else { if (w) h_b(X, 0x48); h_b(X, 0x99); }
        h_rr(X, w, 0xf7, uns ? 6 : 7, r);
        h_wd(X, i->d, op == O_DIV ? AX : DX);
        return;
    }
    if (op == O_SHL || op == O_SHR) {
        int e = op == O_SHL ? 4 : i->mt == U32 || i->mt == U64 ? 5 : 7;
        if (h_isimm(X, b, &v)) {
            r = h_ri(X, a, AX);
            d = h_rd(X, i->d, AX);
            h_movr(X, w, d, r);
            if (v & (w ? 63 : 31)) { h_rr(X, w, 0xc1, e, d); h_b(X, (int)v & (w ? 63 : 31)); }
        } else {
            h_movr(X, 0, CX, h_ri(X, b, CX));
            r = h_ri(X, a, AX);
            d = h_rd(X, i->d, AX);
            h_movr(X, w, d, r);
            h_rr(X, w, 0xd3, e, d);
        }
        h_wd(X, i->d, d);
        return;
    }
    if (op != O_SUB && h_isimm(X, a, &v)) { int t = a; a = b; b = t; }
    if (h_isimm(X, b, &v)) {
        r = h_ri(X, a, AX);
        d = h_rd(X, i->d, AX);
        if (op == O_MUL) {
            int n = 0;
            while (n < 31 && (int64_t)1 << n < v) n++;
            if (v == (int64_t)1 << n) { h_movr(X, w, d, r); if (n) { h_rr(X, w, 0xc1, 4, d); h_b(X, n); } }
            else if (v == 3 || v == 5 || v == 9) { HM m = hm(r, 0); m.idx = r; m.scale = v == 3 ? 1 : v == 5 ? 2 : 3; h_rm(X, w, 0x8d, d, m); }
            else { h_rr(X, w, v == (int8_t)v ? 0x6b : 0x69, d, r); if (v == (int8_t)v) h_b(X, (int)v); else h_d(X, v); }
        } else if ((op == O_ADD || (op == O_SUB && v != INT32_MIN)) && d != r) h_rm(X, w, 0x8d, d, hm(r, op == O_ADD ? v : -v));
        else { h_movr(X, w, d, r); h_alui(X, w, ext[op], d, v); }
        h_wd(X, i->d, d);
        return;
    }
    d = h_rd(X, i->d, AX);
    if (!X->rem[b] && X->loc[b] == d && X->loc[b] >= 0) { /* the result replaces the second operand */
        if (op == O_SUB) { h_movr(X, w, AX, h_ri(X, a, AX)); h_rr(X, w, 0x2b, AX, d); h_wd(X, i->d, AX); return; }
        { int t = a; a = b; b = t; }
    }
    r = h_ri(X, a, AX);
    if (op == O_ADD && d != r && (X->rem[b] || X->loc[b] >= 0)) { HM m = hm(r, 0); m.idx = h_ri(X, b, CX); if (m.idx != d) { h_rm(X, w, 0x8d, d, m); h_wd(X, i->d, d); return; } }
    h_movr(X, w, d, r);
    if (!X->rem[b] && X->loc[b] < 0) h_rm(X, w, op == O_MUL ? 0x0faf : opc[op], d, h_home(X, b));
    else h_rr(X, w, op == O_MUL ? 0x0faf : opc[op], d, h_ri(X, b, CX));
    h_wd(X, i->d, d);
}

static void h_float(HX *X, Ins *i) {
    int pfx = i->ty == F64 ? 0xf2 : 0xf3, a = i->a, b = i->b, d = h_rd(X, i->d, 15);
    if (i->op == O_NEG) {
        int r = h_rf(X, a, 14);
        h_movi(X, AX, i->ty == F64 ? INT64_MIN : (int64_t)0x80000000);
        h_op(X, 0x66, i->ty == F64, 0x0f6e, 15, AX, NULL, 0, 0, 0);
        h_rr(X, 0, 0x0f57, 15, r);
        h_wd(X, i->d, 15);
        return;
    }
    if (!X->rem[b] && X->loc[b] == d) {
        if (i->op == O_ADD || i->op == O_MUL) { int t = a; a = b; b = t; }
        else d = 15;
    }
    h_loadf(X, a, d);
    h_fop(X, pfx, i->op == O_ADD ? 0x0f58 : i->op == O_SUB ? 0x0f5c : i->op == O_MUL ? 0x0f59 : 0x0f5e, d, b);
    h_wd(X, i->d, d);
}

static void h_convert(HX *X, Ins *i) { /* from mt to ty */
    int to = i->ty, from = i->mt, r, d, pf = from == F64 ? 0xf2 : 0xf3, pt = to == F64 ? 0xf2 : 0xf3;
    size_t j, e;
    if (from >= F32 && to >= F32) { d = h_rd(X, i->d, 15); h_fop(X, pf, 0x0f5a, d, i->a); h_wd(X, i->d, d); return; }
    if (from >= F32) {
        d = h_rd(X, i->d, AX);
        if (to != U64) { /* an unsigned int fits a long */
            int w = to != I32;
            HM m;
            if (h_isflom(X, i->a, &m)) h_op(X, pf, w, 0x0f2c, d, 0, &m, 0, 0, 0); else h_op(X, pf, w, 0x0f2c, d, X->loc[i->a], NULL, 0, 0, 0);
            h_wd(X, i->d, d);
            return;
        }
        h_loadf(X, i->a, 14);
        h_movi(X, AX, from == F64 ? 0x43e0000000000000 : 0x5f000000);
        h_op(X, 0x66, from == F64, 0x0f6e, 15, AX, NULL, 0, 0, 0);
        h_op(X, from == F64 ? 0x66 : 0, 0, 0x0f2e, 14, 15, NULL, 0, 0, 0);
        j = h_skip(X, 3);
        h_op(X, pf, 1, 0x0f2c, AX, 14, NULL, 0, 0, 0);
        e = h_skip(X, -1);
        h_here(X, j);
        h_op(X, pf, 0, 0x0f5c, 14, 15, NULL, 0, 0, 0);
        h_op(X, pf, 1, 0x0f2c, AX, 14, NULL, 0, 0, 0);
        h_op(X, 0, 1, 0x0fba, 7, AX, NULL, 0, 0, 0); h_b(X, 63);
        h_here(X, e);
        h_wd(X, i->d, AX);
        return;
    }
    if (to >= F32) {
        d = h_rd(X, i->d, 15);
        r = h_ri(X, i->a, AX);
        if (from == U64) {
            h_movr(X, 1, AX, r);
            h_rr(X, 0, 0x0f57, d, d);
            h_rr(X, 1, 0x85, AX, AX);
            j = h_skip(X, 8);
            h_op(X, pt, 1, 0x0f2a, d, AX, NULL, 0, 0, 0);
            e = h_skip(X, -1);
            h_here(X, j); /* half of it, but the last bit still counts for the rounding */
            h_movr(X, 1, CX, AX);
            h_rr(X, 1, 0xd1, 5, AX);
            h_alui(X, 0, 4, CX, 1);
            h_rr(X, 1, 0x0b, AX, CX);
            h_op(X, pt, 1, 0x0f2a, d, AX, NULL, 0, 0, 0);
            h_op(X, pt, 0, 0x0f58, d, d, NULL, 0, 0, 0);
            h_here(X, e);
        } else {
            if (from == U32) h_rr(X, 0, 0x8b, AX, r), r = AX;
            h_rr(X, 0, 0x0f57, d, d);
            h_op(X, pt, from != I32, 0x0f2a, d, r, NULL, 0, 0, 0);
        }
        h_wd(X, i->d, d);
        return;
    }
    r = h_ri(X, i->a, AX);
    d = h_rd(X, i->d, AX);
    if (from == I32 && ir_class(to) == I64) h_rr(X, 1, 0x63, d, r);
    else if (from != I64 && from != U64) h_rr(X, 0, 0x8b, d, r); /* clears the upper half */
    else h_movr(X, 0, d, r); /* nobody looks at it */
    h_wd(X, i->d, d);
}

static void h_atom(HX *X, Ins *i) { /* the old value of *a */
    int sz = ir_size(i->mt), w = sz == 8, by = sz == 1, pfx = sz == 2 ? 0x66 : 0, a, b;
    HM m;
    size_t loop;
    a = h_ri(X, i->a, R11);
    m = hm(a, 0);
    switch (i->sub) {
    case AT_ADD: case AT_SUB: case AT_XCHG:
        h_movr(X, w, AX, h_ri(X, i->b, AX));
        if (i->sub == AT_SUB) h_rr(X, w, 0xf7, 3, AX);
        if (i->sub != AT_XCHG) h_b(X, 0xf0);
        h_op(X, pfx, w, i->sub == AT_XCHG ? 0x86 | !by : 0x0fc0 | !by, AX, 0, &m, 0, by, 0);
        break;
    case AT_CAS:
        b = h_ri(X, i->c, DX);
        h_movr(X, w, AX, h_ri(X, i->b, AX));
        h_b(X, 0xf0);
        h_op(X, pfx, w, 0x0fb0 | !by, b, 0, &m, 0, by, 0);
        break;
    default:
        b = h_ri(X, i->b, CX);
        h_op(X, pfx, w, 0x8a | !by, AX, 0, &m, 0, by, 0);
        loop = X->o->text.n;
        h_movr(X, 1, DX, AX);
        h_rr(X, w, i->sub == AT_AND || i->sub == AT_NAND ? 0x23 : i->sub == AT_OR ? 0x0b : 0x33, DX, b);
        if (i->sub == AT_NAND) h_rr(X, w, 0xf7, 2, DX);
        h_b(X, 0xf0);
        h_op(X, pfx, w, 0x0fb0 | !by, DX, 0, &m, 0, by, 0);
        h_b(X, 0x75); h_b(X, (int)(loop - X->o->text.n - 1));
    }
    if (sz < 4) h_op(X, 0, 0, i->mt == I8 ? 0x0fbe : i->mt == U8 ? 0x0fb6 : i->mt == I16 ? 0x0fbf : 0x0fb7, AX, AX, NULL, 0, by, 0);
    h_wd(X, i->d, AX);
}

static HM h_at(HX *X, int v, int scratch) { /* the memory at address v */
    Ins *p = h_def(X, v);
    HM m;
    if (p && p->op == I_SLOT) return hm(BP, X->slot[p->u.i] + p->sub * 16);
    if (p && p->op == I_GLOBAL && !X->C->glob[p->u.i].fn) { m = hm(-1, 0); m.glob = (int)p->u.i + 1; return m; }
    return hm(h_ri(X, v, scratch), 0);
}
static void h_x87(HX *X, Ins *i) { /* a, b and c are addresses; the memory at the stack pointer is free */
    HM top = hm(SP, 0);
    int d, op = i->sub;
    if (op == I_CVT && i->ty == F80) { /* a number in a register */
        if (i->mt >= F32) { h_op(X, i->mt == F64 ? 0xf2 : 0xf3, 0, 0x0f11, h_rf(X, i->a, 15), 0, &top, 0, 0, 0); h_rm(X, 0, i->mt == F64 ? 0xdd : 0xd9, 0, top); }
        else { h_rm(X, i->mt == I64, 0x89, h_ri(X, i->a, AX), top); h_rm(X, 0, i->mt == I64 ? 0xdf : 0xdb, i->mt == I64 ? 5 : 0, top); }
        h_rm(X, 0, 0xdb, 7, h_at(X, i->c, AX));
        return;
    }
    if (op == I_CVT) {
        h_rm(X, 0, 0xdb, 5, h_at(X, i->a, AX));
        if (i->ty >= F32) { h_rm(X, 0, i->ty == F64 ? 0xdd : 0xd9, 3, top); d = h_rd(X, i->d, 15); h_op(X, i->ty == F64 ? 0xf2 : 0xf3, 0, 0x0f10, d, 0, &top, 0, 0, 0); }
        else { h_rm(X, 0, i->ty == I64 ? 0xdd : 0xdb, 1, top); d = h_rd(X, i->d, AX); h_rm(X, i->ty == I64, 0x8b, d, top); }
        h_wd(X, i->d, d);
        return;
    }
    if (ISCMP(op)) {
        static const uint8_t cc[] = {4, 5, 7, 3, 7, 3};
        int a = i->a, b = i->b;
        if (op == O_LT || op == O_LE) { a = i->b; b = i->a; }
        h_rm(X, 0, 0xdb, 5, h_at(X, b, AX));
        h_rm(X, 0, 0xdb, 5, h_at(X, a, AX));
        h_b(X, 0xdf); h_b(X, 0xe9); /* fucomip */
        h_b(X, 0xdd); h_b(X, 0xd8);
        h_rr(X, 0, 0x0f90 | cc[op - O_EQ], 0, AX);
        if (op == O_EQ || op == O_NE) { h_rr(X, 0, op == O_EQ ? 0x0f9b : 0x0f9a, 0, CX); h_op(X, 0, 0, op == O_EQ ? 0x22 : 0x0a, AX, CX, NULL, 0, 1, 0); }
        d = h_rd(X, i->d, AX);
        h_rr(X, 0, 0x0fb6, d, AX);
        h_wd(X, i->d, d);
        return;
    }
    h_rm(X, 0, 0xdb, 5, h_at(X, i->a, AX));
    if (op == O_NEG || op == O_NOT || op == O_REM) { h_b(X, 0xd9); h_b(X, op == O_NEG ? 0xe0 : op == O_NOT ? 0xe1 : 0xfa); }
    else { h_rm(X, 0, 0xdb, 5, h_at(X, i->b, AX)); h_b(X, 0xde); h_b(X, op == O_ADD ? 0xc1 : op == O_SUB ? 0xe9 : op == O_MUL ? 0xc9 : 0xf9); }
    h_rm(X, 0, 0xdb, 7, h_at(X, i->c, AX));
}

static void h_ins(HX *X, int n) {
    Func *f = X->f;
    Ins *i = &f->ins[n], *q = n + 1 < f->nins ? i + 1 : NULL;
    int d, r, cc, par, j;
    int64_t v;
    HM m;
    switch (i->op) {
    case I_DEAD: return;
    case I_LABEL: X->label[i->u.i] = (int64_t)X->o->text.n; return;
    case I_JMP: { int k = n + 1; while (k < f->nins && (f->ins[k].op == I_DEAD || f->ins[k].op == I_LABEL)) { if (f->ins[k].op == I_LABEL && f->ins[k].u.i == i->u.i) return; k++; } h_jump(X, -1, (int)i->u.i); return; }
    case I_BR: case I_BRZ:
        if (h_isimm(X, i->a, &v)) { if ((v != 0) == (i->op == I_BR)) h_jump(X, -1, (int)i->u.i); return; }
        r = h_ri(X, i->a, AX);
        h_rr(X, h_wide(X, i->a), 0x85, r, r);
        h_jump(X, i->op == I_BR ? 5 : 4, (int)i->u.i);
        return;
    case I_TRAP: h_b(X, 0x0f); h_b(X, 0x0b); return;
    case I_ENTRY: h_entry(X); return;
    case I_CALL: h_call(X, &f->call[i->u.i]); return;
    case I_EDGE: return;
    case I_ATOM: h_atom(X, i); return;
    case I_FENCE: if (i->u.i) { h_b(X, 0x0f); h_b(X, 0xae); h_b(X, 0xf0); } return;
    case I_X87: h_x87(X, i); return;
    case I_ASM: h_asm(X, f->as[i->u.i], NULL); return;
    case I_ALLOCA:
        h_rr(X, 1, 0x2b, SP, h_ri(X, i->a, AX));
        d = h_rd(X, i->d, AX);
        h_rm(X, 1, 0x8d, d, hm(SP, X->out));
        h_wd(X, i->d, d);
        return;
    case I_SETSP: h_rm(X, 1, 0x8d, SP, i->a ? hm(h_ri(X, i->a, AX), -X->out) : hm(BP, -X->frame)); return;
    case I_IJMP: h_rr(X, 0, 0xff, 4, h_ri(X, i->a, AX)); return;
    case I_FADDR: d = h_rd(X, i->d, AX); if (i->u.i) h_rm(X, 1, 0x8b, d, hm(BP, 8)); else h_movr(X, 1, d, BP); h_wd(X, i->d, d); return;
    case I_MULHI:
        r = h_ri(X, i->b, CX);
        h_movr(X, i->ty == I64, AX, h_ri(X, i->a, AX));
        h_rr(X, i->ty == I64, 0xf7, i->mt == I32 || i->mt == I64 ? 5 : 4, r);
        h_wd(X, i->d, DX);
        return;
    case I_RET:
        for (j = 1; j >= 0; j--) if (f->x87[j]) { Ins *p = h_def(X, f->x87[j]); h_rm(X, 0, 0xdb, 5, hm(BP, X->slot[p->u.i] + p->sub * 16)); }
        if (f->nret == 1 && f->ret[0].ty == V128) h_rm(X, 0, 0x0f10, 0, hm(BP, X->slot[h_def(X, f->ret[0].r)->u.i]));
        else {
        if (f->nret == 2 && f->ret[1].at == 17) h_loadf(X, f->ret[1].r, 15);
        for (j = 0; j < f->nret; j++) {
            Place *p = &f->ret[j];
            if (p->at == 17) h_rr(X, 0, 0x0f28, 1, 15);
            else if (p->at == 16) h_loadf(X, p->r, 0);
            else { d = p->at ? DX : AX; h_movr(X, p->ty == I64, d, h_ri(X, p->r, d)); }
        }
        }
        for (j = 0; j < X->nsaved; j++) h_rm(X, 1, 0x8b, X->saved[j], hm(BP, -8 * (j + 1)));
        h_b(X, 0xc9);
        h_b(X, 0xc3);
        return;
    case I_ICONST: case I_SLOT: case I_GLOBAL: case I_FRAME: d = h_rd(X, i->d, AX); h_make(X, i, d); h_wd(X, i->d, d); return;
    case I_FCONST:
        d = h_rd(X, i->d, 15);
        if (i->u.f == 0 && !signbit(i->u.f)) h_rr(X, 0, 0x0f57, d, d);
        else { m = h_constm(X, i); h_op(X, i->ty == F64 ? 0xf2 : 0xf3, 0, 0x0f10, d, 0, &m, 0, 0, 0); }
        h_wd(X, i->d, d);
        return;
    case I_MOV:
        if (i->ty >= F32) { d = h_rd(X, i->d, 15); if (X->rem[i->a] || X->loc[i->a] != d) h_loadf(X, i->a, d); h_wd(X, i->d, d); return; }
        d = h_rd(X, i->d, AX);
        h_wd(X, i->d, h_ri(X, i->a, d));
        return;
    case I_EXT:
        r = h_ri(X, i->a, AX);
        d = h_rd(X, i->d, AX);
        h_op(X, 0, 0, i->mt == I8 ? 0x0fbe : i->mt == U8 ? 0x0fb6 : i->mt == I16 ? 0x0fbf : 0x0fb7, d, r, NULL, 0, i->mt <= U8, 0);
        h_wd(X, i->d, d);
        return;
    case I_CVT: h_convert(X, i); return;
    case I_BITS:
        if (h_flo(X, i->d)) { d = h_rd(X, i->d, 15); r = h_ri(X, i->a, AX); h_op(X, 0x66, h_wide(X, i->d), 0x0f6e, d, r, NULL, 0, 0, 0); }
        else { d = h_rd(X, i->d, AX); r = h_rf(X, i->a, 15); h_op(X, 0x66, h_wide(X, i->a), 0x0f7e, r, d, NULL, 0, 0, 0); }
        h_wd(X, i->d, d);
        return;
    case I_SEL: {
        size_t skip, e;
        int flo = i->ty >= F32, t = flo ? 15 : DX;
        r = h_ri(X, i->a, AX);
        h_rr(X, 0, 0x85, r, r);
        skip = h_skip(X, 4);
        if (flo) h_loadf(X, i->b, t); else h_movr(X, 1, t, h_ri(X, i->b, t));
        e = h_skip(X, -1);
        h_here(X, skip);
        if (flo) h_loadf(X, i->c, t); else h_movr(X, 1, t, h_ri(X, i->c, t));
        h_here(X, e);
        h_wd(X, i->d, t);
        return;
    }
    case I_MATH:
        d = h_rd(X, i->d, 15);
        if (i->sub == M_SQRT) h_fop(X, i->ty == F64 ? 0xf2 : 0xf3, 0x0f51, d, i->a);
        else { /* the magnitude */
            r = h_rf(X, i->a, 14);
            h_movi(X, AX, i->ty == F64 ? INT64_MAX : 0x7fffffff);
            h_op(X, 0x66, i->ty == F64, 0x0f6e, 15, AX, NULL, 0, 0, 0);
            h_rr(X, 0, 0x0f54, 15, r);
            d = 15;
        }
        h_wd(X, i->d, d);
        return;
    case I_LOAD:
        m = h_mem(X, i);
        if (i->mt >= F32) { d = h_rd(X, i->d, 15); h_op(X, i->mt == F64 ? 0xf2 : 0xf3, 0, 0x0f10, d, 0, &m, 0, 0, 0); }
        else {
            static const int op[] = {0, 0x0fbe, 0x0fb6, 0x0fbf, 0x0fb7, 0x8b, 0x8b, 0x8b, 0x8b};
            d = h_rd(X, i->d, AX);
            h_rm(X, i->mt >= I64, op[i->mt], d, m);
        }
        h_wd(X, i->d, d);
        return;
    case I_STORE: {
        int sz = ir_size(i->mt);
        m = h_mem(X, i);
        if (i->mt >= F32) { r = h_rf(X, i->b, 15); h_op(X, i->mt == F64 ? 0xf2 : 0xf3, 0, 0x0f11, r, 0, &m, 0, 0, 0); return; }
        if (h_isimm(X, i->b, &v)) {
            h_op(X, sz == 2 ? 0x66 : 0, sz == 8, sz == 1 ? 0xc6 : 0xc7, 0, 0, &m, sz == 1 ? 1 : sz == 2 ? 2 : 4, 0, 0);
            h_b(X, (int)v);
            if (sz >= 2) h_b(X, (int)v >> 8);
            if (sz >= 4) { h_b(X, (int)v >> 16); h_b(X, (int)v >> 24); }
            return;
        }
        r = h_ri(X, i->b, DX);
        h_op(X, sz == 2 ? 0x66 : 0, sz == 8, sz == 1 ? 0x88 : 0x89, r, 0, &m, 0, sz == 1, 0);
        return;
    }
    }
    if (i->op >= O_EQ && i->op <= O_GE) {
        cc = h_compare(X, i, &par);
        if (q && (q->op == I_BR || q->op == I_BRZ) && q->a == i->d && X->use[i->d] == 1) { /* the jump after it needs no 0 or 1 */
            int l = (int)q->u.i, yes = q->op == I_BR;
            q->op = I_DEAD;
            if (par == 1) { if (yes) { size_t s = h_skip(X, 0xa); h_jump(X, 4, l); h_here(X, s); } else { h_jump(X, 0xa, l); h_jump(X, 5, l); } return; }
            if (par == 2) { if (yes) { h_jump(X, 0xa, l); h_jump(X, 5, l); } else { size_t s = h_skip(X, 0xa); h_jump(X, 4, l); h_here(X, s); } return; }
            h_jump(X, yes ? cc : cc ^ 1, l);
            return;
        }
        h_rr(X, 0, 0x0f90 | cc, 0, AX);
        if (par) { h_rr(X, 0, par == 1 ? 0x0f9b : 0x0f9a, 0, CX); h_op(X, 0, 0, par == 1 ? 0x22 : 0x0a, AX, CX, NULL, 0, 1, 0); }
        d = h_rd(X, i->d, AX);
        h_rr(X, 0, 0x0fb6, d, AX);
        h_wd(X, i->d, d);
        return;
    }
    if (i->op <= O_NOT) { if (i->ty >= F32) h_float(X, i); else h_int(X, i); return; }
    cc_error(X->C, NULL, "no machine code for instruction %d", i->op);
}

static int64_t h_function(CC *C, Func *f, HObj *o) { /* returns where it begins */
    HX x, *X = &x;
    int i, j, n, most = 2, **u, *d;
    int64_t start, out = 0, at, *place = NULL;
    memset(X, 0, sizeof *X);
    X->C = C; X->f = f; X->o = o;
#define ROOM(p, n) (p) = cc_alloc(C, (size_t)((n) + 1) * sizeof *(p))
    ROOM(X->def, f->nreg); ROOM(X->ndef, f->nreg); ROOM(X->use, f->nreg); ROOM(X->rem, f->nreg); ROOM(X->loc, f->nreg); ROOM(X->home, f->nreg);
    ROOM(X->slot, f->nslot); ROOM(X->label, f->nlabel);
    for (i = 0; i < f->ncall; i++) { if (f->call[i].narg > most) most = f->call[i].narg; if (i && f->call[i].stack > out) out = f->call[i].stack; }
    for (i = 0; i < f->nas; i++) if (f->as[i]->nop > most) most = f->as[i]->nop;
    ROOM(u, most + 4); ROOM(d, most + 4);
    for (i = 0; i < f->nins; i++) if (f->ins[i].op == I_X87) out = out < 16 ? 16 : out; else if (f->ins[i].op != I_CVT) f->ins[i].ty = (uint8_t)ir_class(f->ins[i].ty); /* mt tells unsigned from signed */
    for (n = 0, i = 0; i < f->nins; i++) { /* what cannot be reached */
        int op = f->ins[i].op;
        if (op == I_LABEL) n = 0;
        if (n) f->ins[i].op = I_DEAD;
        if (op == I_JMP || op == I_RET || op == I_TRAP || op == I_IJMP) n = 1;
    }
    h_count(X, u, d);
    for (i = 1; i < f->nreg; i++) { X->loc[i] = NONE; if (X->ndef[i] == 1) { int op = f->ins[X->def[i]].op; X->rem[i] = op == I_ICONST || op == I_FCONST || op == I_SLOT || op == I_GLOBAL || op == I_FRAME; } }
    for (i = 0; i < f->nins; i++) if (f->ins[i].op == I_LOAD || f->ins[i].op == I_STORE) h_address(X, i);
    h_count(X, u, d);
    for (i = f->nins - 1; i >= 0; i--) {
        Ins *p = &f->ins[i];
        if (!h_pure(p) || !p->d || (X->use[p->d] && !X->rem[p->d])) continue;
        if (!X->rem[p->d]) for (n = h_uses(f, p, u), j = 0; j < n; j++) X->use[*u[j]]--;
        if (!X->rem[p->d]) p->op = I_DEAD;
    }
    X->frame = 40; /* rbx and r12 to r15 */
    h_allocate(X, u, d);
    if (f->variadic) { X->frame = ALIGN(X->frame + 176, 16); X->save = -X->frame; }
    memset(X->slot, 0, (size_t)f->nslot * sizeof *X->slot);
    for (i = 0; i < f->nins; i++) if (f->ins[i].op == I_SLOT) X->slot[f->ins[i].u.i] = 1;
    for (i = 0; i < f->nslot; i++) if (X->slot[i]) { X->frame = ALIGN(X->frame + f->slot[i].size, f->slot[i].align > 16 ? 16 : f->slot[i].align); X->slot[i] = -X->frame; }
    if (f->nas) { X->frame = ALIGN(X->frame + 40 + (int64_t)most * 8, 16); X->asmarea = -X->frame; }
    X->out = out = ALIGN(out, 16);
    X->frame = ALIGN(X->frame + out, 16);
    if (X->frame > INT32_MAX / 2) cc_error(C, NULL, "the variables of '%s' are too large", f->name);
    while (o->text.n & 15) h_b(X, 0xcc);
    if (C->debug) { place = cc_alloc(C, (size_t)(f->nins + 1) * sizeof *place); dw_line(C, (int64_t)o->text.n, f->loc, 1); }
    start = (int64_t)o->text.n;
    h_b(X, 0x55);
    h_rr(X, 1, 0x8b, BP, SP);
    for (at = X->frame; at > 4096; at -= 4096) { HM top = hm(SP, 0); h_alui(X, 1, 5, SP, 4096); h_op(X, 0, 1, 0x83, 1, 0, &top, 1, 0, 0); h_b(X, 0); } /* touches the pages of the stack in order */
    h_alui(X, 1, 5, SP, at);
    for (i = 0; i < X->nsaved; i++) h_rm(X, 1, 0x89, X->saved[i], hm(BP, -8 * (i + 1)));
    if (f->variadic) {
        for (i = 0; i < 6; i++) h_rm(X, 1, 0x89, h_args[i], hm(BP, X->save + i * 8));
        h_rr(X, 0, 0x84, AX, AX);
        { size_t s = h_skip(X, 4); for (i = 0; i < 8; i++) h_rm(X, 0, 0x0f29, i, hm(BP, X->save + 48 + i * 16)); h_here(X, s); }
    }
    for (i = 0; i < f->nins; i++) {
        if (place) { place[i] = (int64_t)o->text.n; if (f->ins[i].op != I_DEAD && f->ins[i].op != I_LABEL) dw_line(C, place[i], f->ins[i].loc, C->debug > 1 && i == f->body); }
        if (!(f->ins[i].op != I_DEAD && h_pure(&f->ins[i]) && f->ins[i].d && X->rem[f->ins[i].d])) h_ins(X, i);
    }
    if (place) { place[f->nins] = (int64_t)o->text.n; dw_function(C, f, start, place[f->nins] - start, X->slot, place); }
    for (i = 0; i < X->nfix; i++) { int32_t v = (int32_t)(X->label[X->fix[i].label] - X->fix[i].at - 4); memcpy(o->text.p + X->fix[i].at, &v, 4); }
    for (i = 0; i < f->ntaken; i += 2) { Global *g = &C->glob[f->taken[i + 1] - 1]; g->at = X->label[f->taken[i]]; g->def = 1; }
    if (C->cx) eh_tables(C, f, X->site, X->nsite, X->label, start, (int64_t)o->text.n - start, X->saved, X->nsaved);
    free(X->fix); free(X->site);
    return start;
}

static int64_t h_thunk(CC *C, Sym *s, HObj *o) { /* adds s->val to "this", then goes on at s->fwd */
    HX x, *X = &x;
    int64_t start;
    memset(X, 0, sizeof *X);
    X->C = C; X->o = o;
    while (o->text.n & 15) h_b(X, 0xcc);
    start = (int64_t)o->text.n;
    h_alui(X, 1, 0, s->life == 3 ? SI : DI, s->val);
    h_b(X, 0xe9); h_rel(X, s->fwd->global - 1, R_PLT32, -4); h_d(X, 0);
    return start;
}
