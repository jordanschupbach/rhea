/* asm("..." : outputs : inputs : clobbers) in functions of this computer: the operands are put where
   the constraints want them, then the text, in the syntax of AT&T, becomes machine code. */

static Node *ph_asm(CC *C) {
    Tok *t = C->t;
    Asm *s = NEW(C, Asm);
    Node *n = nd_new(C, S_ASM, t, NULL, NULL, NULL);
    AsmOp *v = NULL;
    int cap = 0, part, k;
    next(C);
    while ((k = kw(C->t)) == K_volatile || k == K_inline || k == K_goto) { if (k == K_goto) cc_error(C, C->t, "'asm goto' is not supported"); next(C); }
    expect(C, '(');
    k = (int)px_string(C)->i;
    s->text = C->glob[k].data;
    for (part = 0; part < 3 && accept(C, ':'); part++) {
        if (C->t->k == ':' || C->t->k == ')') continue;
        if (part == 2) { /* registers that change */
            do {
                const char *c = C->glob[px_string(C)->i].data;
                int r = as_register(c[0] == '%' ? c + 1 : c, NULL);
                if (r >= 0) s->clob |= 1u << r;
                else if (strcmp(c, "memory") && strcmp(c, "cc") && strcmp(c, "flags") && strncmp(c, "st", 2) && strncmp(c, "mm", 2) && strcmp(c, "redzone") && strcmp(c, "dirflag") && strcmp(c, "fpsr") && strcmp(c, "mxcsr")) cc_error(C, t, "unknown register '%s'", c);
            } while (accept(C, ','));
            continue;
        }
        do {
            AsmOp *o;
            GROW(v, s->nop, cap);
            o = &v[s->nop++];
            memset(o, 0, sizeof *o);
            o->hw = -1;
            if (accept(C, '[')) { o->name = C->t->id ? C->t->id->s : ""; next(C); expect(C, ']'); }
            o->con = C->glob[px_string(C)->i].data;
            expect(C, '(');
            o->n = px_expr(C);
            expect(C, ')');
            if (part == 0) { o->out = strchr(o->con, '+') ? 2 : 1; nd_wantlval(C, t, o->n); s->nout++; }
        } while (accept(C, ','));
    }
    if (C->t->k == ':') cc_error(C, C->t, "'asm goto' is not supported");
    expect(C, ')');
    expect(C, ';');
    if (s->nop) { s->op = cc_alloc(C, (size_t)s->nop * sizeof *v); memcpy(s->op, v, (size_t)s->nop * sizeof *v); }
    free(v);
    for (k = 0; k < s->nop; k++) if (strpbrk(s->op[k].con, "mog") && nd_islval(s->op[k].n) && !(s->op[k].n->op == N_MEMBER && s->op[k].n->bits)) nd_take(s->op[k].n);
    n->as = s;
    return n;
}

static void g_asm(CC *C, Node *n) {
    static const char fixed[] = "acdbSD";
    Asm *s = NEW(C, Asm);
    LV *to = cc_alloc(C, (size_t)(n->as->nop + 1) * sizeof *to);
    int i;
    *s = *n->as;
    s->op = cc_alloc(C, (size_t)(s->nop + 1) * sizeof *s->op);
    if (s->nop) memcpy(s->op, n->as->op, (size_t)s->nop * sizeof *s->op);
    for (i = 0; i < s->nop; i++) {
        AsmOp *o = &s->op[i];
        const char *c = o->con, *hw;
        int reg = 0, mem = 0, imm = 0, xmm = 0, big;
        Val v;
        Type *ty;
        for (; *c; c++) {
            if (strchr("=+%,*!?#<>", *c)) continue;
            if (*c == '&') { o->early = 1; continue; }
            if (*c >= '0' && *c <= '9') { o->tie = atoi(c) + 1; while (c[1] >= '0' && c[1] <= '9') c++; continue; }
            if (*c == '[') { int j; size_t len = strcspn(c + 1, "]"); for (j = 0; j < s->nout; j++) if (s->op[j].name && strlen(s->op[j].name) == len && !strncmp(s->op[j].name, c + 1, len)) o->tie = j + 1; c += len + 1; continue; }
            if ((hw = strchr(fixed, *c)) != NULL) { static const int8_t r[] = {AX, CX, DX, BX, SI, DI}; o->hw = r[hw - fixed]; reg = 1; }
            else if (strchr("rqRl", *c)) { reg = 1; o->hw = -1; }
            else if (*c == 'Q') { reg = 1; o->low = 1; }
            else if (strchr("xvY", *c)) { xmm = 1; if (*c == 'Y' && c[1]) c++; }
            else if (strchr("moV", *c)) mem = 1;
            else if (*c == 'g' || *c == 'X') reg = mem = imm = 1;
            else if (strchr("inseIJKLMNOZ", *c)) imm = 1;
            else cc_error(C, n->tok, "the constraint '%s' is not supported", o->con);
        }
        if (o->tie > s->nout) cc_error(C, n->tok, "the constraint '%s' is not supported", o->con);
        if (!o->out) o->n = nd_rval(C, o->n);
        ty = o->n->ty;
        o->sz = (int)(ty->kind == VOID ? 8 : ty->kind == FUNC ? 8 : ty_size(C, n->tok, ty));
        memset(&v, 0, sizeof v);
        if (!o->out && !o->tie && imm && ty->kind != VEC && !ty_isflo(ty) && ty->kind != STRUCT && ty->kind != CPLX && ev_lanes(C, o->n, &v)) {
            o->kind = 'i'; o->i = v.i; o->glob = v.global;
            if (o->glob) { Global *g = &C->glob[o->glob - 1]; if (g->isfunc && g->fn) g_use(C, g->fn); else g->used = 1; }
            continue;
        }
        big = !ty_isscalar(ty) || ty->kind >= LDBL;
        if (o->tie) o->kind = 'r';
        else if (reg && !big) o->kind = 'r';
        else if (xmm && !big) o->kind = 'x';
        else if (mem) o->kind = 'm';
        else cc_error(C, n->tok, "the constraint '%s' is not supported for '%s'", o->con, ty_str(C, ty));
        if (o->kind == 'm') {
            LV l;
            if (nd_islval(o->n)) l = g_lval(C, o->n);
            else if (ty->kind == STRUCT) l = g_struct(C, o->n);
            else { l = lv_slot(C, ty); g_store(C, l, ty, gx(C, o->n)); }
            if (l.isreg) { int r = g_load(C, l, ty_plain(C, ty)); l = lv_slot(C, ty_plain(C, ty)); g_store(C, l, ty_plain(C, ty), r); }
            o->r = g_addr(C, l, 0);
            continue;
        }
        if (o->out) {
            to[i] = g_lval(C, o->n);
            if (o->out == 2) o->in = g_load(C, to[i], ty_plain(C, ty));
            o->r = -1;
        } else o->r = gx(C, o->n);
        o->ty = ir_class(ir_type(ty->kind));
        if (o->tie) { o->kind = s->op[o->tie - 1].kind; if (o->kind == 'm') { o->kind = 'M'; continue; } } /* it is there already */
        if ((o->kind == 'x') != (o->ty >= F32)) { /* a number in the other kind of register */
            int as = o->kind == 'x' ? o->ty == I64 ? F64 : F32 : o->ty == F64 ? I64 : I32;
            if (o->out) { if (o->in) o->in = g_bits(C, as, o->in); } else o->r = g_bits(C, as, o->r);
            o->ty = as;
        }
    }
    for (i = 0; i < s->nout; i++) if (s->op[i].r < 0) { s->op[i].r = g_regs(C, s->op[i].ty, 1); if (s->op[i].in) { int c = g_regs(C, s->op[i].ty, 1); g_mov(C, s->op[i].ty, c, s->op[i].in); s->op[i].in = c; } }
    if (C->f->nas == C->f->cas) { Asm **q = cc_alloc(C, (size_t)(C->f->cas = C->f->cas * 2 + 4) * sizeof *q); if (C->f->nas) memcpy(q, C->f->as, (size_t)C->f->nas * sizeof *q); C->f->as = q; }
    C->f->as[C->f->nas] = s;
    g_ins(C, I_ASM, 0, 0, 0, 0, 0)->u.i = C->f->nas++;
    for (i = 0; i < s->nout; i++) {
        AsmOp *o = &s->op[i];
        Type *ty = ty_plain(C, o->n->ty);
        int r = o->r, t;
        if (o->kind != 'r' && o->kind != 'x') continue;
        t = ir_type(ty->kind);
        if (ir_class(t) != o->ty) r = g_bits(C, t, r);
        g_store(C, to[i], ty, ty->kind == BOOL ? g_ext(C, U8, r) : g_ext(C, t, r));
    }
}

/* ---- the assembler ---- */

static int as_register(const char *s, int *size) { /* 0 to 15, or 16 and more for xmm; -1: none */
    static const char high[] = "acdb";
    static const char *const n[4][16] = {{"al", "cl", "dl", "bl", "spl", "bpl", "sil", "dil"}, {"ax", "cx", "dx", "bx", "sp", "bp", "si", "di"}, {"eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi"}, {"rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi"}};
    int i, j, k = 0;
    size_t len = strspn(s, "abcdefghijklmnopqrstuvwxyz0123456789");
    if (len > 7) return -1;
    for (i = 0; i < 4; i++) for (j = 0; j < 8; j++) if (strlen(n[i][j]) == len && !strncmp(n[i][j], s, len)) { if (size) *size = 1 << i; return j; }
    if (!strncmp(s, "xmm", 3)) { i = atoi(s + 3); if (size) *size = 16; return i < 16 ? 16 + i : -1; }
    if (len == 2 && s[1] == 'h' && strchr(high, s[0])) { if (size) *size = -1; return 4 + (int)(strchr(high, s[0]) - high); }
    if (s[0] != 'r' || s[1] < '0' || s[1] > '9') return -1;
    for (i = 1; s[i] >= '0' && s[i] <= '9'; i++) k = k * 10 + s[i] - '0';
    if (k < 8 || k > 15) return -1;
    j = s[i] == 'b' ? 1 : s[i] == 'w' ? 2 : s[i] == 'd' ? 4 : 8;
    if (len != (size_t)i + (j != 8)) return -1;
    if (size) *size = j;
    return k;
}

typedef struct { int kind, r, size, glob, star; int64_t v; HM m; const char *lab; int nlab, seg; } AOp; /* kind: 'r', 'x', 'm', 'i' */
typedef struct { const char *name; int len, num; int64_t at; } ALabel;
typedef struct { HX *X; Tok *t; ALabel lab[64]; int nlab; struct { ALabel to; int64_t at; int size, fwd; } fix[64]; int nfix; const char *p; } As;

static _Noreturn void as_bad(As *A, const char *why, const char *s) { size_t n = strcspn(s, "\n;"); cc_error(A->X->C, A->t, "asm: %s: '%.*s'", why, (int)(n > 60 ? 60 : n), s); }
static void as_ws(As *A) { while (*A->p == ' ' || *A->p == '\t') A->p++; }

static int64_t as_expr(As *A, int prec, int *glob) {
    const char *b = A->p;
    int64_t v;
    as_ws(A);
    if (*A->p == '-') { A->p++; v = -as_expr(A, 3, glob); }
    else if (*A->p == '~') { A->p++; v = ~as_expr(A, 3, glob); }
    else if (*A->p == '(') { A->p++; v = as_expr(A, 0, glob); as_ws(A); if (*A->p++ != ')') as_bad(A, "expected ')'", b); }
    else if (*A->p == '@') { char *e; *glob = (int)strtol(A->p + 1, &e, 10); A->p = e; v = 0; }
    else if (*A->p >= '0' && *A->p <= '9') { char *e; v = (int64_t)strtoull(A->p, &e, 0); A->p = e; }
    else if (pp_isid(*A->p)) { /* a function or variable of another file */
        CC *C = A->X->C;
        Sym *s;
        Tok *t = NEW(C, Tok);
        int n = 0;
        while (pp_isid(A->p[n]) || A->p[n] == '.') n++;
        t->id = cc_ident(C, A->p, n);
        A->p += n;
        s = t->id->sym;
        if (!s || !s->isglobal) for (s = s && s->kind == SY_FUNC ? s : C->externs; s && s->name != t->id; s = s->next) {}
        if (!s) { t->s = t->id->s; t->len = n; s = sym_new(C, SY_FUNC, t, ty_new(C, FUNC, C->base[INT])); s->isextern = 1; t->id->sym = s; }
        if (s->kind == SY_FUNC) g_use(C, s); else ph_global(C, s);
        C->glob[s->global - 1].used = 1;
        *glob = s->global;
        if (*A->p == '@') { A->p++; while (pp_isid(*A->p)) A->p++; } /* foo@PLT */
        v = 0;
    } else as_bad(A, "this is not understood", b);
    for (;;) {
        int c, q;
        as_ws(A);
        c = *A->p;
        q = c == '*' || c == '/' ? 3 : c == '+' || c == '-' ? 2 : c == '<' || c == '>' || c == '&' || c == '|' ? 1 : 0;
        if (q <= prec) return v;
        A->p += c == '<' || c == '>' ? 2 : 1;
        { int64_t w = as_expr(A, q, glob); v = c == '*' ? v * w : c == '/' ? w ? v / w : 0 : c == '+' ? v + w : c == '-' ? v - w : c == '<' ? v << w : c == '>' ? (int64_t)((uint64_t)v >> w) : c == '&' ? v & w : v | w; }
    }
}

static void as_operand(As *A, AOp *o) {
    const char *b;
    memset(o, 0, sizeof *o);
    as_ws(A);
    b = A->p;
    if (*A->p == '*') { o->star = 1; A->p++; }
    if (*A->p == '%') {
        A->p++;
        if ((A->p[0] == 'f' || A->p[0] == 'g') && A->p[1] == 's' && A->p[2] == ':') { o->seg = A->p[0] == 'f' ? 0x64 : 0x65; A->p += 3; }
        else {
            o->r = as_register(A->p, &o->size);
            if (o->r < 0) as_bad(A, "unknown register", b);
            o->kind = o->r >= 16 ? 'x' : 'r';
            o->r &= 15;
            while (pp_isid(*A->p)) A->p++;
            return;
        }
    }
    if (*A->p == '$') { A->p++; o->kind = 'i'; o->v = as_expr(A, 0, &o->glob); return; }
    o->kind = 'm';
    o->m = hm(-1, 0);
    { /* perhaps a label: 1f, 2b or a name */
        const char *q = A->p;
        while (*q >= '0' && *q <= '9') q++;
        if (q > A->p && (*q == 'f' || *q == 'b') && !pp_isid(q[1])) { o->lab = A->p; o->nlab = (int)(q - A->p) + 1; A->p = q + 1; }
        else if (*A->p == '.') { while (pp_isid(*q) || *q == '.' || *q == '$') q++; o->lab = A->p; o->nlab = (int)(q - A->p); A->p = q; }
        else if (*A->p != '(' || A->p[1] != '%') o->m.disp = as_expr(A, 0, &o->glob);
    }
    if (*A->p == '(') {
        int size = 0;
        A->p++;
        as_ws(A);
        if (*A->p == '%') {
            if (!strncmp(A->p + 1, "rip", 3)) { o->m.base = -3; A->p += 4; }
            else { o->m.base = as_register(A->p + 1, &size); if (o->m.base < 0 || size != 8) as_bad(A, "unknown register", A->p); A->p++; while (pp_isid(*A->p)) A->p++; }
        }
        as_ws(A);
        if (*A->p == ',') {
            A->p++;
            as_ws(A);
            if (*A->p == '%') { o->m.idx = as_register(A->p + 1, &size); if (o->m.idx < 0 || size != 8) as_bad(A, "unknown register", A->p); A->p++; while (pp_isid(*A->p)) A->p++; }
            as_ws(A);
            if (*A->p == ',') { int64_t s; int g = 0; A->p++; s = as_expr(A, 0, &g); o->m.scale = s == 8 ? 3 : s == 4 ? 2 : s == 2; }
        }
        as_ws(A);
        if (*A->p++ != ')') as_bad(A, "expected ')'", b);
    }
    if (o->glob) o->m.glob = o->glob;
    if (o->m.base == -3) o->m.base = -1;
}

static void as_modrm(As *A, int pfx, int w, int op, int reg, AOp *rm, int tail, int byte) {
    if (rm->seg) h_b(A->X, rm->seg);
    if (rm->kind == 'm') h_op(A->X, pfx, w, op, reg, 0, &rm->m, tail, byte, 0); else h_op(A->X, pfx, w, op, reg, rm->r, NULL, tail, byte, 0);
}
static void as_imm(As *A, int64_t v, int n) { while (n--) { h_b(A->X, (int)(v & 255)); v >>= 8; } }

static int as_cc(const char *s) { /* e, ne, ... */
    static const char *const n[] = {"o", "no", "b", "ae", "e", "ne", "be", "a", "s", "ns", "p", "np", "l", "ge", "le", "g"}, *const m[] = {"", "", "c", "nc", "z", "nz", "na", "nbe", "", "", "pe", "po", "nge", "nl", "ng", "nle"};
    int i;
    for (i = 0; i < 16; i++) if (!strcmp(s, n[i]) || (m[i][0] && !strcmp(s, m[i]))) return i;
    return !strcmp(s, "nae") ? 2 : !strcmp(s, "nb") ? 3 : -1;
}

static void as_jump(As *A, AOp *o, int op) { /* op: with 4 bytes of distance */
    HX *X = A->X;
    if (op > 255) h_b(X, op >> 8);
    h_b(X, op);
    if (o->glob) { h_rel(X, o->glob - 1, R_PLT32, o->m.disp - 4); h_d(X, 0); return; }
    if (!o->lab) as_bad(A, "expected a label", A->p);
    if (A->nfix == 64) as_bad(A, "too many jumps", A->p);
    A->fix[A->nfix].to.name = o->lab;
    A->fix[A->nfix].to.len = o->nlab;
    A->fix[A->nfix++].at = (int64_t)X->o->text.n;
    h_d(X, 0);
}

static void as_line(As *A, const char *line, char *name) {
    static const struct { const char *s, *b; int n; } plain[] = {{"nop", "\x90", 1}, {"pause", "\xf3\x90", 2}, {"cpuid", "\x0f\xa2", 2}, {"rdtsc", "\x0f\x31", 2}, {"rdtscp", "\x0f\x01\xf9", 3}, {"rdpmc", "\x0f\x33", 2}, {"xgetbv", "\x0f\x01\xd0", 3}, {"mfence", "\x0f\xae\xf0", 3}, {"lfence", "\x0f\xae\xe8", 3}, {"sfence", "\x0f\xae\xf8", 3},
        {"syscall", "\x0f\x05", 2}, {"int3", "\xcc", 1}, {"hlt", "\xf4", 1}, {"ud2", "\x0f\x0b", 2}, {"cld", "\xfc", 1}, {"std", "\xfd", 1}, {"clc", "\xf8", 1}, {"stc", "\xf9", 1}, {"cmc", "\xf5", 1}, {"sahf", "\x9e", 1}, {"lahf", "\x9f", 1}, {"pushf", "\x9c", 1}, {"popf", "\x9d", 1}, {"pushfq", "\x9c", 1}, {"popfq", "\x9d", 1}, {"leave", "\xc9", 1}, {"ret", "\xc3", 1}, {"retq", "\xc3", 1},
        {"cltd", "\x99", 1}, {"cdq", "\x99", 1}, {"cqto", "\x48\x99", 2}, {"cqo", "\x48\x99", 2}, {"cltq", "\x48\x98", 2}, {"cwtl", "\x98", 1}, {"cwtd", "\x66\x99", 2}, {"cbtw", "\x66\x98", 2}, {"endbr64", "\xf3\x0f\x1e\xfa", 4}, {"emms", "\x0f\x77", 2}, {"fninit", "\xdb\xe3", 2}, {"fnclex", "\xdb\xe2", 2},
        {"rep", "\xf3", 1}, {"repe", "\xf3", 1}, {"repz", "\xf3", 1}, {"repne", "\xf2", 1}, {"repnz", "\xf2", 1}, {"lock", "\xf0", 1},
        {"movsb", "\xa4", 1}, {"movsw", "\x66\xa5", 2}, {"movsl", "\xa5", 1}, {"movsq", "\x48\xa5", 2}, {"stosb", "\xaa", 1}, {"stosw", "\x66\xab", 2}, {"stosl", "\xab", 1}, {"stosq", "\x48\xab", 2}, {"lodsb", "\xac", 1}, {"lodsw", "\x66\xad", 2}, {"lodsl", "\xad", 1}, {"lodsq", "\x48\xad", 2}, {"scasb", "\xae", 1}, {"scasw", "\x66\xaf", 2}, {"scasl", "\xaf", 1}, {"scasq", "\x48\xaf", 2}, {"cmpsb", "\xa6", 1}, {"cmpsw", "\x66\xa7", 2}, {"cmpsl", "\xa7", 1}, {"cmpsq", "\x48\xa7", 2}};
    static const struct { const char *s; int pfx, op, reg; } one[] = {{"cmpxchg8b", 0, 0x0fc7, 1}, {"cmpxchg16b", 1, 0x0fc7, 1}, {"prefetchnta", 0, 0x0f18, 0}, {"prefetcht0", 0, 0x0f18, 1}, {"prefetcht1", 0, 0x0f18, 2}, {"prefetcht2", 0, 0x0f18, 3}, {"prefetchw", 0, 0x0f0d, 1}, {"clflush", 0, 0x0fae, 7}, {"clflushopt", 0x66, 0x0fae, 7}, {"clwb", 0x66, 0x0fae, 6},
        {"ldmxcsr", 0, 0x0fae, 2}, {"stmxcsr", 0, 0x0fae, 3}, {"fxsave", 0, 0x0fae, 0}, {"fxrstor", 0, 0x0fae, 1}, {"fnstcw", 0, 0xd9, 7}, {"fldcw", 0, 0xd9, 5}, {"fnstenv", 0, 0xd9, 6}, {"fldenv", 0, 0xd9, 4}, {"flds", 0, 0xd9, 0}, {"fldl", 0, 0xdd, 0}, {"fldt", 0, 0xdb, 5}, {"fstps", 0, 0xd9, 3}, {"fstpl", 0, 0xdd, 3}, {"fstpt", 0, 0xdb, 7}, {"fildl", 0, 0xdb, 0}, {"fildll", 0, 0xdf, 5}, {"fildq", 0, 0xdf, 5}, {"fistpl", 0, 0xdb, 3}, {"fistpll", 0, 0xdf, 7}, {"fistpq", 0, 0xdf, 7}};
    static const struct { const char *s; int n; } group[] = {{"add", 0}, {"or", 1}, {"adc", 2}, {"sbb", 3}, {"and", 4}, {"sub", 5}, {"xor", 6}, {"cmp", 7}, {"rol", 16}, {"ror", 17}, {"rcl", 18}, {"rcr", 19}, {"shl", 20}, {"sal", 20}, {"shr", 21}, {"sar", 23}, {"not", 34}, {"neg", 35}, {"mul", 36}, {"imul", 37}, {"div", 38}, {"idiv", 39}, {"inc", 48}, {"dec", 49},
        {"mov", 64}, {"movabs", 65}, {"test", 66}, {"xchg", 67}, {"xadd", 68}, {"cmpxchg", 69}, {"lea", 70}, {"bsf", 71}, {"bsr", 72}, {"tzcnt", 73}, {"lzcnt", 74}, {"popcnt", 75}, {"bswap", 76}, {"push", 77}, {"pop", 78}, {"bt", 80}, {"bts", 81}, {"btr", 82}, {"btc", 83}, {"shld", 84}, {"shrd", 85}, {"rdrand", 86}, {"rdseed", 87}, {"call", 88}, {"jmp", 89}, {"int", 90}, {"nop", 91}};
    static const struct { const char *s; int pfx, load, store; } sse[] = {{"movaps", 0, 0x0f28, 0x0f29}, {"movups", 0, 0x0f10, 0x0f11}, {"movapd", 0x66, 0x0f28, 0x0f29}, {"movupd", 0x66, 0x0f10, 0x0f11}, {"movdqa", 0x66, 0x0f6f, 0x0f7f}, {"movdqu", 0xf3, 0x0f6f, 0x0f7f}, {"movss", 0xf3, 0x0f10, 0x0f11}, {"movsd", 0xf2, 0x0f10, 0x0f11}, {"movlps", 0, 0x0f12, 0x0f13}, {"movhps", 0, 0x0f16, 0x0f17}, {"movntdq", 0x66, 0, 0x0fe7}, {"movntps", 0, 0, 0x0f2b},
        {"addps", 0, 0x0f58, 0}, {"mulps", 0, 0x0f59, 0}, {"subps", 0, 0x0f5c, 0}, {"minps", 0, 0x0f5d, 0}, {"divps", 0, 0x0f5e, 0}, {"maxps", 0, 0x0f5f, 0}, {"sqrtps", 0, 0x0f51, 0}, {"rsqrtps", 0, 0x0f52, 0}, {"rcpps", 0, 0x0f53, 0}, {"andps", 0, 0x0f54, 0}, {"andnps", 0, 0x0f55, 0}, {"orps", 0, 0x0f56, 0}, {"xorps", 0, 0x0f57, 0}, {"unpcklps", 0, 0x0f14, 0}, {"unpckhps", 0, 0x0f15, 0},
        {"addpd", 0x66, 0x0f58, 0}, {"mulpd", 0x66, 0x0f59, 0}, {"subpd", 0x66, 0x0f5c, 0}, {"minpd", 0x66, 0x0f5d, 0}, {"divpd", 0x66, 0x0f5e, 0}, {"maxpd", 0x66, 0x0f5f, 0}, {"sqrtpd", 0x66, 0x0f51, 0}, {"andpd", 0x66, 0x0f54, 0}, {"andnpd", 0x66, 0x0f55, 0}, {"orpd", 0x66, 0x0f56, 0}, {"xorpd", 0x66, 0x0f57, 0}, {"unpcklpd", 0x66, 0x0f14, 0}, {"unpckhpd", 0x66, 0x0f15, 0},
        {"addss", 0xf3, 0x0f58, 0}, {"mulss", 0xf3, 0x0f59, 0}, {"subss", 0xf3, 0x0f5c, 0}, {"minss", 0xf3, 0x0f5d, 0}, {"divss", 0xf3, 0x0f5e, 0}, {"maxss", 0xf3, 0x0f5f, 0}, {"sqrtss", 0xf3, 0x0f51, 0}, {"rsqrtss", 0xf3, 0x0f52, 0}, {"rcpss", 0xf3, 0x0f53, 0}, {"addsd", 0xf2, 0x0f58, 0}, {"mulsd", 0xf2, 0x0f59, 0}, {"subsd", 0xf2, 0x0f5c, 0}, {"minsd", 0xf2, 0x0f5d, 0}, {"divsd", 0xf2, 0x0f5e, 0}, {"maxsd", 0xf2, 0x0f5f, 0}, {"sqrtsd", 0xf2, 0x0f51, 0},
        {"ucomiss", 0, 0x0f2e, 0}, {"comiss", 0, 0x0f2f, 0}, {"ucomisd", 0x66, 0x0f2e, 0}, {"comisd", 0x66, 0x0f2f, 0}, {"cvtss2sd", 0xf3, 0x0f5a, 0}, {"cvtsd2ss", 0xf2, 0x0f5a, 0}, {"cvtdq2ps", 0, 0x0f5b, 0}, {"cvtps2dq", 0x66, 0x0f5b, 0}, {"cvttps2dq", 0xf3, 0x0f5b, 0}, {"cvtps2pd", 0, 0x0f5a, 0}, {"cvtpd2ps", 0x66, 0x0f5a, 0}, {"cvtdq2pd", 0xf3, 0x0fe6, 0},
        {"paddb", 0x66, 0x0ffc, 0}, {"paddw", 0x66, 0x0ffd, 0}, {"paddd", 0x66, 0x0ffe, 0}, {"paddq", 0x66, 0x0fd4, 0}, {"psubb", 0x66, 0x0ff8, 0}, {"psubw", 0x66, 0x0ff9, 0}, {"psubd", 0x66, 0x0ffa, 0}, {"psubq", 0x66, 0x0ffb, 0}, {"pand", 0x66, 0x0fdb, 0}, {"pandn", 0x66, 0x0fdf, 0}, {"por", 0x66, 0x0feb, 0}, {"pxor", 0x66, 0x0fef, 0}, {"pcmpeqb", 0x66, 0x0f74, 0}, {"pcmpeqw", 0x66, 0x0f75, 0}, {"pcmpeqd", 0x66, 0x0f76, 0}, {"pcmpgtb", 0x66, 0x0f64, 0}, {"pcmpgtw", 0x66, 0x0f65, 0}, {"pcmpgtd", 0x66, 0x0f66, 0},
        {"pmullw", 0x66, 0x0fd5, 0}, {"pmulhw", 0x66, 0x0fe5, 0}, {"pmulhuw", 0x66, 0x0fe4, 0}, {"pmuludq", 0x66, 0x0ff4, 0}, {"pmaddwd", 0x66, 0x0ff5, 0}, {"psadbw", 0x66, 0x0ff6, 0}, {"pminub", 0x66, 0x0fda, 0}, {"pmaxub", 0x66, 0x0fde, 0}, {"pavgb", 0x66, 0x0fe0, 0}, {"packuswb", 0x66, 0x0f67, 0}, {"packssdw", 0x66, 0x0f6b, 0}, {"packsswb", 0x66, 0x0f63, 0},
        {"punpcklbw", 0x66, 0x0f60, 0}, {"punpcklwd", 0x66, 0x0f61, 0}, {"punpckldq", 0x66, 0x0f62, 0}, {"punpcklqdq", 0x66, 0x0f6c, 0}, {"punpckhbw", 0x66, 0x0f68, 0}, {"punpckhwd", 0x66, 0x0f69, 0}, {"punpckhdq", 0x66, 0x0f6a, 0}, {"punpckhqdq", 0x66, 0x0f6d, 0}, {"pshufb", 0x66, 0x0f3800, 0}, {"aesenc", 0x66, 0x0f38dc, 0}, {"aesenclast", 0x66, 0x0f38dd, 0}, {"aesdec", 0x66, 0x0f38de, 0}, {"aesdeclast", 0x66, 0x0f38df, 0}, {"aesimc", 0x66, 0x0f38db, 0}};
    static const struct { const char *s; int pfx, op; } ssei[] = {{"pshufd", 0x66, 0x0f70}, {"pshuflw", 0xf2, 0x0f70}, {"pshufhw", 0xf3, 0x0f70}, {"shufps", 0, 0x0fc6}, {"shufpd", 0x66, 0x0fc6}, {"pclmulqdq", 0x66, 0x0f3a44}, {"palignr", 0x66, 0x0f3a0f}, {"aeskeygenassist", 0x66, 0x0f3adf}};
    static const struct { const char *s; int op, reg; } shift[] = {{"psllw", 0x0f71, 6}, {"psrlw", 0x0f71, 2}, {"psraw", 0x0f71, 4}, {"pslld", 0x0f72, 6}, {"psrld", 0x0f72, 2}, {"psrad", 0x0f72, 4}, {"psllq", 0x0f73, 6}, {"psrlq", 0x0f73, 2}, {"pslldq", 0x0f73, 7}, {"psrldq", 0x0f73, 3}};
    HX *X = A->X;
    AOp o[4];
    int n = 0, size = 0, g = -1, cc, by, w, p16, i;
    size_t k, len = strlen(name);
#define COUNT(a) (sizeof(a) / sizeof *(a))
    for (k = 0; k < COUNT(plain); k++) if (!strcmp(name, plain[k].s)) { /* a prefix may be followed by its instruction */
        as_ws(A);
        if (k >= COUNT(plain) - 26 && k < COUNT(plain) - 20) { for (i = 0; i < plain[k].n; i++) h_b(X, plain[k].b[i]); return; }
        if (*A->p && !strchr("\n;#", *A->p)) break;
        for (i = 0; i < plain[k].n; i++) h_b(X, plain[k].b[i]);
        return;
    }
    if (name[0] == '.') {
        static const struct { const char *s; int n; } data[] = {{".byte", 1}, {".value", 2}, {".short", 2}, {".word", 2}, {".hword", 2}, {".2byte", 2}, {".long", 4}, {".int", 4}, {".4byte", 4}, {".quad", 8}, {".8byte", 8}};
        for (k = 0; k < COUNT(data); k++) if (!strcmp(name, data[k].s)) {
            do { int gl = 0; int64_t v; v = as_expr(A, 0, &gl); if (gl) as_bad(A, "an address is not supported here", line); as_imm(A, v, data[k].n); as_ws(A); } while (*A->p == ',' && A->p++);
            return;
        }
        if (!strcmp(name, ".align") || !strcmp(name, ".balign") || !strcmp(name, ".p2align")) { int gl = 0; int64_t v = as_expr(A, 0, &gl); if (name[1] == 'p') v = (int64_t)1 << v; while (v > 0 && v <= 64 && X->o->text.n % (size_t)v) h_b(X, 0x90); while (*A->p && !strchr("\n;", *A->p)) A->p++; return; }
        as_bad(A, "this directive is not supported", line);
    }
    for (as_ws(A); *A->p && !strchr("\n;#", *A->p); as_ws(A)) { if (n == 4) as_bad(A, "too many operands", line); as_operand(A, &o[n++]); as_ws(A); if (*A->p != ',') break; A->p++; }
    /* names with one meaning */
    for (k = 0; k < COUNT(one); k++) if (!strcmp(name, one[k].s)) { if (n != 1 || o[0].kind != 'm') as_bad(A, "expected an address", line); as_modrm(A, one[k].pfx > 1 ? one[k].pfx : 0, one[k].pfx == 1, one[k].op, one[k].reg, &o[0], 0, 0); return; }
    if (n == 2 && (o[0].kind == 'x' || o[1].kind == 'x')) {
        for (k = 0; k < COUNT(sse); k++) if (!strcmp(name, sse[k].s)) {
            if (o[1].kind == 'x' && o[0].kind != 'r' && sse[k].load) { as_modrm(A, sse[k].pfx, 0, sse[k].load, o[1].r, &o[0], 0, 0); return; }
            if (o[1].kind == 'm' && sse[k].store) { as_modrm(A, sse[k].pfx, 0, sse[k].store, o[0].r, &o[1], 0, 0); return; }
        }
        for (k = 0; k < COUNT(shift); k++) if (!strcmp(name, shift[k].s) && o[0].kind == 'i') { as_modrm(A, 0x66, 0, shift[k].op, shift[k].reg, &o[1], 1, 0); as_imm(A, o[0].v, 1); return; }
        if (!strcmp(name, "movd") || !strcmp(name, "movq")) {
            w = name[3] == 'q' || o[0].size == 8 || o[1].size == 8;
            if (o[1].kind == 'x' && o[0].kind != 'r' && name[3] == 'q') { as_modrm(A, 0xf3, 0, 0x0f7e, o[1].r, &o[0], 0, 0); return; }
            if (o[1].kind == 'x') as_modrm(A, 0x66, w, 0x0f6e, o[1].r, &o[0], 0, 0); else as_modrm(A, 0x66, w, 0x0f7e, o[0].r, &o[1], 0, 0);
            return;
        }
        if (!strncmp(name, "cvtsi2s", 7) || !strncmp(name, "cvttss2si", 9) || !strncmp(name, "cvttsd2si", 9) || !strncmp(name, "cvtss2si", 8) || !strncmp(name, "cvtsd2si", 8)) {
            int to = name[3] == 's' && name[4] == 'i', dbl = to ? name[7] == 'd' : strstr(name, "sd2") != NULL;
            w = name[len - 1] == 'q' || o[to ? 0 : 1].size == 8;
            as_modrm(A, dbl ? 0xf2 : 0xf3, w, to ? 0x0f2a : name[3] == 't' ? 0x0f2c : 0x0f2d, o[1].r, &o[0], 0, 0);
            return;
        }
        if (!strcmp(name, "pmovmskb") || !strcmp(name, "movmskps") || !strcmp(name, "movmskpd")) { as_modrm(A, !strcmp(name, "movmskps") ? 0 : 0x66, 0, name[0] == 'p' ? 0x0fd7 : 0x0f50, o[1].r, &o[0], 0, 0); return; }
    }
    if (n == 3 && o[0].kind == 'i' && o[2].kind == 'x') for (k = 0; k < COUNT(ssei); k++) if (!strcmp(name, ssei[k].s)) { as_modrm(A, ssei[k].pfx, 0, ssei[k].op, o[2].r, &o[1], 1, 0); as_imm(A, o[0].v, 1); return; }
    if (name[0] == 'j' && strcmp(name, "jmp") && (cc = as_cc(name + 1)) >= 0 && n == 1) { as_jump(A, &o[0], 0x0f80 | cc); return; }
    if (!strncmp(name, "set", 3) && n == 1 && ((cc = as_cc(name + 3)) >= 0 || (name[len - 1] == 'b' && (name[len - 1] = 0, cc = as_cc(name + 3)) >= 0))) { as_modrm(A, 0, 0, 0x0f90 | cc, 0, &o[0], 0, 1); return; }
    if (!strncmp(name, "cmov", 4) && n == 2) {
        if ((cc = as_cc(name + 4)) < 0) { name[len - 1] = 0; cc = as_cc(name + 4); }
        if (cc < 0) as_bad(A, "unknown instruction", line);
        as_modrm(A, o[1].size == 2 ? 0x66 : 0, o[1].size == 8, 0x0f40 | cc, o[1].r, &o[0], 0, 0);
        return;
    }
    if ((!strncmp(name, "movz", 4) || !strncmp(name, "movs", 4)) && n == 2) { /* movzbl and so on */
        int from = name[4] == 'b' ? 1 : name[4] == 'w' ? 2 : name[4] == 'l' ? 4 : 0;
        if ((from && len == 6) || !name[4] || !strcmp(name, "movzx") || !strcmp(name, "movsx") || (from && len == 5)) {
            if (len != 6 && o[0].kind == 'r') from = o[0].size < 0 ? 1 : o[0].size;
            if (!from || o[1].kind != 'r') as_bad(A, "unknown instruction", line);
            if (from == 4) as_modrm(A, 0, 1, 0x63, o[1].r, &o[0], 0, 0);
            else as_modrm(A, o[1].size == 2 ? 0x66 : 0, o[1].size == 8, (name[3] == 'z' ? 0x0fb6 : 0x0fbe) | (from == 2), o[1].r, &o[0], 0, from == 1 && o[0].size > 0);
            return;
        }
    }
    for (k = 0; k < COUNT(group); k++) if (!strcmp(name, group[k].s)) g = group[k].n;
    if (g < 0 && len > 2 && strchr("bwlq", name[len - 1])) {
        size = name[len - 1] == 'b' ? 1 : name[len - 1] == 'w' ? 2 : name[len - 1] == 'l' ? 4 : 8;
        name[len - 1] = 0;
        for (k = 0; k < COUNT(group); k++) if (!strcmp(name, group[k].s)) g = group[k].n;
    }
    if (g < 0) as_bad(A, "unknown instruction", line);
    if (!size) for (i = n - 1; i >= 0 && !size; i--) if (o[i].kind == 'r' && !(g >= 16 && g < 32 && i == 0 && n == 2)) size = o[i].size < 0 ? 1 : o[i].size;
    if (!size) size = g == 77 || g == 78 || g == 88 || g == 89 ? 8 : 4;
    by = size == 1; w = size == 8; p16 = size == 2 ? 0x66 : 0;
#define NEED(c) do { if (!(c)) as_bad(A, "these operands are not supported", line); } while (0)
    if (g < 8) {
        NEED(n == 2);
        if (o[0].kind == 'i' && !o[0].glob) { int s = by || o[0].v == (int8_t)o[0].v || (size < 8 && (int32_t)o[0].v == (int8_t)o[0].v); as_modrm(A, p16, w, by ? 0x80 : s ? 0x83 : 0x81, g, &o[1], s ? 1 : size == 2 ? 2 : 4, by); as_imm(A, o[0].v, s ? 1 : size == 2 ? 2 : 4); }
        else if (o[0].kind == 'r') as_modrm(A, p16, w, g * 8 + !by, o[0].r, &o[1], 0, by);
        else { NEED(o[0].kind == 'm' && o[1].kind == 'r'); as_modrm(A, p16, w, g * 8 + 2 + !by, o[1].r, &o[0], 0, by); }
        return;
    }
    if (g < 32) {
        NEED(n == 1 || (n == 2 && (o[0].kind == 'i' || (o[0].kind == 'r' && o[0].r == CX))));
        if (n == 2 && o[0].kind == 'i') { as_modrm(A, p16, w, 0xc0 | !by, g - 16, &o[1], 1, by); as_imm(A, o[0].v, 1); }
        else as_modrm(A, p16, w, (n == 1 ? 0xd0 : 0xd2) | !by, g - 16, &o[n - 1], 0, by);
        return;
    }
    if (g == 37 && n > 1) {
        AOp *d = &o[n - 1];
        NEED(d->kind == 'r');
        if (o[0].kind == 'i') { as_modrm(A, p16, w, 0x69, d->r, &o[1], size == 2 ? 2 : 4, 0); as_imm(A, o[0].v, size == 2 ? 2 : 4); } else as_modrm(A, p16, w, 0x0faf, d->r, &o[0], 0, 0);
        return;
    }
    if (g < 64) { NEED(n == 1); as_modrm(A, p16, w, (g >= 48 ? 0xfe : 0xf6) | !by, g & 7, &o[0], 0, by); return; }
    switch (g) {
    case 64: case 65:
        NEED(n == 2);
        if (o[0].kind == 'i' && o[0].glob) { AOp a = o[0]; NEED(o[1].kind == 'r'); a.kind = 'm'; a.m = hm(-1, a.v); a.m.glob = a.glob; as_modrm(A, 0, 1, 0x8d, o[1].r, &a, 0, 0); return; } /* an address, relative to rip */
        if (o[0].kind == 'i') {
            if (o[1].kind == 'r' && w && (g == 65 || o[0].v != (int32_t)o[0].v)) { h_b(X, 0x48 | (o[1].r >> 3)); h_b(X, 0xb8 | (o[1].r & 7)); as_imm(A, o[0].v, 8); return; }
            as_modrm(A, p16, w, by ? 0xc6 : 0xc7, 0, &o[1], by ? 1 : size == 2 ? 2 : 4, by); as_imm(A, o[0].v, by ? 1 : size == 2 ? 2 : 4);
        } else if (o[0].kind == 'r') as_modrm(A, p16, w, 0x88 | !by, o[0].r, &o[1], 0, by);
        else { NEED(o[1].kind == 'r'); as_modrm(A, p16, w, 0x8a | !by, o[1].r, &o[0], 0, by); }
        return;
    case 66:
        NEED(n == 2);
        if (o[0].kind == 'i') { as_modrm(A, p16, w, 0xf6 | !by, 0, &o[1], by ? 1 : size == 2 ? 2 : 4, by); as_imm(A, o[0].v, by ? 1 : size == 2 ? 2 : 4); return; }
        /* fall through */
    case 67: case 68: case 69: {
        static const int op[] = {0x84, 0x86, 0x0fc0, 0x0fb0};
        int r = o[0].kind == 'r' ? 0 : 1;
        NEED(n == 2 && o[r].kind == 'r');
        as_modrm(A, p16, w, op[g - 66] | !by, o[r].r, &o[!r], 0, by);
        return;
    }
    case 70: NEED(n == 2 && o[0].kind == 'm' && o[1].kind == 'r'); as_modrm(A, p16, w, 0x8d, o[1].r, &o[0], 0, 0); return;
    case 71: case 72: case 73: case 74: case 75:
        NEED(n == 2 && o[1].kind == 'r');
        if (p16) h_b(X, 0x66);
        as_modrm(A, g > 72 ? 0xf3 : 0, w, g == 75 ? 0x0fb8 : g & 1 ? 0x0fbc : 0x0fbd, o[1].r, &o[0], 0, 0);
        return;
    case 76: NEED(n == 1 && o[0].kind == 'r'); if (w || o[0].r > 7) h_b(X, 0x40 | w << 3 | o[0].r >> 3); h_b(X, 0x0f); h_b(X, 0xc8 | (o[0].r & 7)); return;
    case 77: case 78:
        NEED(n == 1);
        if (o[0].kind == 'i') { NEED(g == 77); h_b(X, 0x68); as_imm(A, o[0].v, 4); }
        else if (o[0].kind == 'r') { if (o[0].r > 7) h_b(X, 0x41); h_b(X, (g == 77 ? 0x50 : 0x58) | (o[0].r & 7)); }
        else as_modrm(A, 0, 0, g == 77 ? 0xff : 0x8f, g == 77 ? 6 : 0, &o[0], 0, 0);
        return;
    case 80: case 81: case 82: case 83:
        NEED(n == 2);
        if (o[0].kind == 'i') { as_modrm(A, p16, w, 0x0fba, g - 76, &o[1], 1, 0); as_imm(A, o[0].v, 1); } else as_modrm(A, p16, w, 0x0fa3 + (g - 80) * 8, o[0].r, &o[1], 0, 0);
        return;
    case 84: case 85:
        if (n == 3 && o[0].kind == 'i') { as_modrm(A, p16, w, g == 84 ? 0x0fa4 : 0x0fac, o[1].r, &o[2], 1, 0); as_imm(A, o[0].v, 1); }
        else { NEED(n >= 2); as_modrm(A, p16, w, g == 84 ? 0x0fa5 : 0x0fad, o[n - 2].r, &o[n - 1], 0, 0); }
        return;
    case 86: case 87: NEED(n == 1 && o[0].kind == 'r'); as_modrm(A, p16, w, 0x0fc7, g == 86 ? 6 : 7, &o[0], 0, 0); return;
    case 88: case 89:
        NEED(n == 1);
        if (o[0].star || o[0].kind == 'r') { as_modrm(A, 0, 0, 0xff, g == 88 ? 2 : 4, &o[0], 0, 0); return; }
        as_jump(A, &o[0], g == 88 ? 0xe8 : 0xe9);
        return;
    case 90: NEED(n == 1 && o[0].kind == 'i'); h_b(X, 0xcd); as_imm(A, o[0].v, 1); return;
    case 91: NEED(n == 1); as_modrm(A, p16, w, 0x0f1f, 0, &o[0], 0, 0); return;
    }
}

static void as_text(HX *X, Tok *t, const char *s) {
    As *A = cc_alloc(X->C, sizeof *A);
    int i, j;
    A->X = X; A->t = t; A->p = s;
    while (*A->p) {
        const char *b;
        char name[32];
        size_t n = 0;
        while (*A->p && strchr(" \t\r\n;", *A->p)) A->p++;
        if (!*A->p) break;
        if (*A->p == '#') { while (*A->p && *A->p != '\n') A->p++; continue; }
        if (A->p[0] == '/' && A->p[1] == '*') { const char *e = strstr(A->p, "*/"); A->p = e ? e + 2 : A->p + strlen(A->p); continue; }
        b = A->p;
        while (pp_isid(b[n]) || b[n] == '.' || b[n] == '$') n++;
        if (!n) as_bad(A, "this is not understood", b);
        if (b[n] == ':') {
            if (A->nlab == 64) as_bad(A, "too many labels", b);
            A->lab[A->nlab].name = b; A->lab[A->nlab].len = (int)n; A->lab[A->nlab++].at = (int64_t)X->o->text.n;
            A->p = b + n + 1;
            continue;
        }
        if (n >= sizeof name) as_bad(A, "unknown instruction", b);
        for (i = 0; i < (int)n; i++) name[i] = (char)(b[i] >= 'A' && b[i] <= 'Z' ? b[i] + 32 : b[i]);
        name[n] = 0;
        A->p += n;
        as_line(A, b, name);
    }
    for (i = 0; i < A->nfix; i++) {
        ALabel *l = &A->fix[i].to;
        int num = l->name[0] >= '0' && l->name[0] <= '9', back = num && l->name[l->len - 1] == 'b', len = l->len - num, best = -1;
        int32_t v;
        for (j = 0; j < A->nlab; j++) if (A->lab[j].len == len && !strncmp(A->lab[j].name, l->name, (size_t)len)) {
            if (num && back != (A->lab[j].at <= A->fix[i].at)) continue;
            if (best < 0 || (back && A->lab[j].at > A->lab[best].at)) best = j;
        }
        if (best < 0) as_bad(A, "there is no such label", l->name);
        v = (int32_t)(A->lab[best].at - A->fix[i].at - 4);
        memcpy(X->o->text.p + A->fix[i].at, &v, 4);
    }
}

/* ---- the operands ---- */

static const char *as_regname(char *buf, int r, int size, int high) {
    static const char *const low[] = {"ax", "cx", "dx", "bx", "sp", "bp", "si", "di"};
    if (high) sprintf(buf, "%%%ch", low[r][0]);
    else if (r >= 8) sprintf(buf, "%%r%d%s", r, size == 1 ? "b" : size == 2 ? "w" : size == 4 ? "d" : "");
    else if (size == 1) { if (r < 4) sprintf(buf, "%%%cl", low[r][0]); else sprintf(buf, "%%%sl", low[r]); }
    else sprintf(buf, "%%%s%s", size == 2 ? "" : size == 4 ? "e" : "r", low[r]);
    return buf;
}

static void h_asm(HX *X, Asm *s, Tok *t) {
    static const int8_t free_[] = {SI, DI, R8, R9, R10, R11, CX, DX, AX}, low[] = {CX, DX, AX, BX};
    static int serial;
    unsigned in = s->clob | 1u << SP | 1u << BP, out = in, used; /* registers that inputs, outputs cannot use */
    int *at = cc_alloc(X->C, (size_t)(s->nop + 1) * sizeof *at), i, j, pass, n[2] = {0, 0};
    int64_t area = X->asmarea;
    HMove m[2][32];
    Buf b = {0};
    const char *p;
    char *copy;
    int saved = 0;
    if (s->nop > 30) cc_error(X->C, t, "too many operands");
    for (i = 0; i < s->nop; i++) at[i] = -1;
    /* fixed places, then those that both begin and end in a register, the inputs, and the outputs */
    for (pass = 0; pass < 4; pass++) for (i = 0; i < s->nop; i++) {
        AsmOp *o = &s->op[i];
        int x = o->kind == 'x', both, isin, base = x ? 16 : 0, v, pick = -1;
        unsigned avoid;
        if (o->kind == 'i' || o->kind == 'M' || at[i] >= 0 || o->tie) continue;
        if (o->kind == 'm') { Ins *d = h_def(X, o->r); if (d && (d->op == I_SLOT || d->op == I_FRAME || (d->op == I_GLOBAL && h_local(X->C, &X->C->glob[d->u.i]) && !(X->C->glob[d->u.i].fn && X->C->glob[d->u.i].fn->istls)))) continue; }
        both = o->out && o->in;
        for (j = 0; j < s->nop; j++) if (s->op[j].tie == i + 1) both = 1;
        isin = !o->out || o->kind == 'm';
        if (pass == 0 ? o->hw < 0 : pass == 1 ? !both || isin : pass == 2 ? !isin : 0) continue;
        if (o->kind == 'm' && pass < 2) continue;
        avoid = both || o->early || o->kind == 'm' ? in | out : isin ? in : out;
        if (o->kind == 'm') both = 1;
        if (pass == 0) pick = o->hw;
        else {
            v = isin ? o->r : both ? o->in : o->r;
            if (!isin && X->loc[o->r] >= 0 && !(avoid >> (base + X->loc[o->r]) & 1) && !o->low) pick = X->loc[o->r];
            if (pick < 0 && v && !X->rem[v] && X->loc[v] >= 0 && !(avoid >> (base + X->loc[v]) & 1) && !o->low && !(both && !isin && !x && (X->loc[v] == BX || X->loc[v] >= R12))) pick = X->loc[v];
            if (x) { for (j = 14; j >= 0 && pick < 0; j--) if (!(avoid >> (16 + j) & 1)) pick = j; }
            else if (o->low) { for (j = 0; j < 4 && pick < 0; j++) if (!(avoid >> low[j] & 1)) pick = low[j]; }
            else {
                for (j = 0; j < 9 && pick < 0; j++) if (!(avoid >> free_[j] & 1)) pick = free_[j];
                for (j = R12; j <= R15 && pick < 0; j++) if (!(avoid >> j & 1)) pick = j;
                if (pick < 0 && !(avoid >> BX & 1)) pick = BX;
            }
            if (pick < 0) cc_error(X->C, t, "asm: there are not enough registers");
        }
        at[i] = pick;
        if (isin || both || o->early) in |= 1u << (base + pick);
        if (!isin || both || o->early) out |= 1u << (base + pick);
    }
    for (i = 0; i < s->nop; i++) if (s->op[i].tie && s->op[i].kind != 'M') at[i] = at[s->op[i].tie - 1];
    /* registers that belong to the caller or to other values are saved here */
    used = s->clob;
    for (i = 0; i < s->nop; i++) if (at[i] >= 0 && s->op[i].kind != 'x') {
        int v = s->op[i].r;
        if (!s->op[i].out && !s->op[i].tie && !X->rem[v] && X->loc[v] == at[i]) continue; /* only read, where it is */
        if (s->op[i].kind == 'm' && !X->rem[v] && X->loc[v] == at[i]) continue;
        used |= 1u << at[i];
    }
    { static const int8_t keep[] = {BX, R12, R13, R14, R15}; for (j = 0; j < 5; j++) if (used >> keep[j] & 1) { h_rm(X, 1, 0x89, keep[j], hm(BP, area + j * 8)); saved |= 1 << j; } }
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < s->nop; i++) {
            AsmOp *o = &s->op[i];
            int v = o->out && o->kind != 'm' ? o->in : o->r, x = o->kind == 'x';
            if (at[i] < 0 || !v) continue;
            if (!X->rem[v] && X->loc[v] >= 0) { if (!pass) { HMove *q = &m[x][n[x]++]; q->d = at[i]; q->s = X->loc[v]; q->w = 1; } }
            else if (pass) { if (x) h_loadf(X, v, at[i]); else h_ri(X, v, at[i]); }
        }
        if (!pass) { h_moves(X, m[0], n[0], 0); h_moves(X, m[1], n[1], 1); }
    }
    serial++;
    buf_put(&b, "", 0);
    for (i = 0, p = s->text; *p; p++) { /* i: in the second half of {att|intel} */
        char tmp[64], mod = 0;
        AsmOp *o;
        int k;
        if (*p == '{') continue;
        if (*p == '|') { i = 1; continue; }
        if (*p == '}') { i = 0; continue; }
        if (i) continue;
        if (*p != '%' || !s->nop) { if (*p == '%' && p[1] == '%') p++; buf_put(&b, p, 1); continue; }
        p++;
        if (*p == '%' || *p == '{' || *p == '|' || *p == '}') { buf_put(&b, p, 1); continue; }
        if (*p == '=') { sprintf(tmp, "%d", serial); buf_put(&b, tmp, strlen(tmp)); continue; }
        if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z')) mod = *p++;
        k = -1;
        if (*p == '[') { size_t len = strcspn(p + 1, "]"); for (j = 0; j < s->nop; j++) if (s->op[j].name && strlen(s->op[j].name) == len && !strncmp(s->op[j].name, p + 1, len)) k = j; p += len + 1; }
        else if (*p >= '0' && *p <= '9') { k = *p - '0'; if (p[1] >= '0' && p[1] <= '9') k = k * 10 + *++p - '0'; }
        if (k < 0 || k >= s->nop) cc_error(X->C, t, "asm: there is no such operand");
        if (s->op[k].kind == 'M') k = s->op[k].tie - 1;
        o = &s->op[k];
        if (mod == 'z') { buf_put(&b, o->sz == 1 ? "b" : o->sz == 2 ? "w" : o->sz == 4 ? "l" : "q", 1); continue; }
        if (o->kind == 'i') {
            const char *d = mod == 'c' || mod == 'P' || mod == 'p' || mod == 'a' ? "" : "$";
            int64_t v = mod == 'n' ? -o->i : o->i;
            if (o->glob) sprintf(tmp, "%s@%d+%lld", d, o->glob, (long long)v); else sprintf(tmp, "%s%lld", d, (long long)v);
        } else if (o->kind == 'x') sprintf(tmp, "%%xmm%d", at[k]);
        else if (o->kind == 'm') {
            Ins *d = at[k] < 0 ? h_def(X, o->r) : NULL;
            int64_t more = mod == 'H' ? 8 : 0;
            if (!d) { char r[16]; sprintf(tmp, "%lld(%s)", (long long)more, as_regname(r, at[k], 8, 0)); }
            else if (d->op == I_GLOBAL) sprintf(tmp, "@%d+%lld(%%rip)", (int)d->u.i + 1, (long long)more);
            else sprintf(tmp, "%lld(%%rbp)", (long long)(more + (d->op == I_SLOT ? X->slot[d->u.i] + d->sub * 16 : d->u.i >= FRAME_ARGS ? 16 + d->u.i - FRAME_ARGS : X->save + d->u.i)));
        } else {
            int size = mod == 'b' || mod == 'h' ? 1 : mod == 'w' ? 2 : mod == 'k' ? 4 : mod == 'q' || mod == 'a' ? 8 : o->sz > 4 ? 8 : o->sz;
            char r[16];
            as_regname(r, at[k], size, mod == 'h');
            sprintf(tmp, mod == 'a' ? "(%s)" : "%s", r);
        }
        buf_put(&b, tmp, strlen(tmp));
    }
    buf_put(&b, "", 1);
    copy = cc_strn(X->C, b.p, b.n);
    free(b.p);
    as_text(X, t, copy);
    if (saved) { /* through memory: the results may belong where something is restored */
        static const int8_t keep[] = {BX, R12, R13, R14, R15};
        for (i = 0; i < s->nout; i++) if (at[i] >= 0 && s->op[i].kind == 'r') h_rm(X, 1, 0x89, at[i], hm(BP, area + 40 + i * 8));
        for (j = 0; j < 5; j++) if (saved >> j & 1) h_rm(X, 1, 0x8b, keep[j], hm(BP, area + j * 8));
        for (i = 0; i < s->nout; i++) if (at[i] >= 0 && s->op[i].kind == 'r') { h_rm(X, 1, 0x8b, AX, hm(BP, area + 40 + i * 8)); h_wd(X, s->op[i].r, AX); }
    }
    n[0] = n[1] = 0;
    for (i = 0; i < s->nout; i++) {
        AsmOp *o = &s->op[i];
        int x = o->kind == 'x';
        if (at[i] < 0 || o->kind == 'm' || (saved && !x)) continue;
        if (X->loc[o->r] >= 0) { HMove *q = &m[x][n[x]++]; q->d = X->loc[o->r]; q->s = at[i]; q->w = 1; } else h_wd(X, o->r, at[i]);
    }
    h_moves(X, m[0], n[0], 0);
    h_moves(X, m[1], n[1], 1);
}
