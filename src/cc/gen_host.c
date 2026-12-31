/* Functions for this computer: calls as the System V ABI for x86-64 wants them. */

static void g_use(CC *C, Sym *s) { /* a function is referred to */
    int g = ph_global(C, s) - 1;
    C->glob[g].used = 1;
    if (s->queued || !s->body) return;
    s->queued = 1;
    GROW(C->todo, C->ntodo, C->ctodo);
    C->todo[C->ntodo++] = s;
}

static int g_funcaddr(CC *C, Sym *s) {
    int d = g_regs(C, U64, 1);
    g_use(C, s);
    g_ins(C, I_GLOBAL, I64, d, 0, 0, 0)->u.i = s->global - 1;
    return d;
}

/* The classes of the (at most two) words of a structure: 1 general register, 2 xmm register. 0: it is in memory. */
static int abi_fields(CC *C, Type *ty, int64_t off, uint8_t *cls) {
    int64_t i, sz = ty_size(C, NULL, ty);
    Field *f;
    if (ty->kind == STRUCT) {
        for (f = ty->rec->fields; f; f = f->next) {
            if (f->isbit) { cls[(off + f->off) / 8 + f->pos / 64] = 1; cls[((off + f->off) * 8 + f->pos + f->bits - 1) / 64] = 1; continue; }
            if (f->ty->kind == ARRAY && f->ty->len < 0) continue;
            if (!abi_fields(C, f->ty, off + f->off, cls)) return 0;
        }
        return 1;
    }
    if (ty->kind == ARRAY) {
        sz = ty_size(C, NULL, ty->base);
        for (i = 0; i < ty->len; i++) if (!abi_fields(C, ty->base, off + i * sz, cls)) return 0;
        return 1;
    }
    if (ty->kind == LDBL || off % sz) return 0;
    if (!ty_isflo(ty)) cls[off / 8] = 1; else if (!cls[off / 8]) cls[off / 8] = 2;
    return 1;
}
static int abi_words(CC *C, Tok *t, Type *ty, uint8_t *cls) {
    int64_t size = ty_size(C, t, ty);
    cls[0] = cls[1] = 0;
    if (size > 16 || !size || !abi_fields(C, ty, 0, cls)) return 0;
    if (!cls[0]) cls[0] = 2;
    if (!cls[1]) cls[1] = 2;
    return (int)(size + 7) / 8;
}

static int g_word(CC *C, LV l, int64_t off, int cls, int64_t size, int *ty) { /* loads the word at off of a structure of that size */
    static const uint8_t mt[] = {0, U8, U16, 0, U32};
    int64_t rem = size - off, at = 0;
    int v = 0, w;
    if (cls == 2) { *ty = rem == 4 ? F32 : F64; return g_load1(C, *ty, 0, l.r, l.off + off, 0); }
    *ty = I64;
    if (rem >= 8) return g_load1(C, U64, 0, l.r, l.off + off, 0);
    for (w = 4; w; w /= 2) if (rem - at >= w) {
        int x = g_cvt(C, U32, U64, g_load1(C, mt[w], 0, l.r, l.off + off + at, 0));
        if (at) x = g_op(C, O_SHL, U64, x, g_int(C, I32, at * 8));
        v = v ? g_op(C, O_OR, U64, v, x) : x;
        at += w;
    }
    return v;
}

typedef struct { Place *p; int n, cap, gp, fp; int64_t stack; } Places;

static void abi_put(CC *C, Places *s, int r, int ty, int at) {
    if (s->n == s->cap) { Place *q = cc_alloc(C, (size_t)(s->cap = s->cap * 2 + 8) * sizeof *q); if (s->n) memcpy(q, s->p, (size_t)s->n * sizeof *q); s->p = q; }
    s->p[s->n].r = r; s->p[s->n].ty = (uint8_t)ty; s->p[s->n++].at = at;
}
static int abi_next(Places *s, int flo) { /* the place of the next number */
    int at;
    if (flo ? s->fp < 8 : s->gp < 6) return flo ? 16 + s->fp++ : s->gp++;
    at = 32 + (int)s->stack;
    s->stack += 8;
    return at;
}

/* Where an argument of type ty goes: the number of words in registers, or 0 for a structure on the stack. */
static int abi_struct(CC *C, Tok *t, Places *s, Type *ty, uint8_t *cls) {
    int n = abi_words(C, t, ty, cls), i, gp = 0, fp = 0;
    for (i = 0; i < n; i++) if (cls[i] == 1) gp++; else fp++;
    if (n && s->gp + gp <= 6 && s->fp + fp <= 8) return n;
    if (ty_align(C, t, ty) > 8) s->stack = ALIGN(s->stack, 16);
    return 0;
}

static int g_hostcall(CC *C, Node *n) {
    Places s = {0};
    Call *k;
    Type *rt = n->ty;
    Node *a;
    uint8_t cls[2];
    int i, w, fn = 0, ret = 0, idx, res[2] = {0, 0}, ty;
    if (n->sym && !n->sym->isstatic && !n->sym->body && n->a && !n->a->next && (rt->kind == DOUBLE || rt->kind == FLOAT) && n->a->ty->kind == rt->kind) {
        const char *name = n->sym->name->s;
        int fl = rt->kind == FLOAT, m = !strcmp(name, fl ? "fabsf" : "fabs") ? M_FABS : !strcmp(name, fl ? "sqrtf" : "sqrt") ? M_SQRT : -1;
        if (m >= 0) return g_math(C, m, ir_type(rt->kind), gx(C, n->a), 0, 0);
    }
    if (!n->sym) fn = gx(C, n->b);
    if (rt->kind == STRUCT && !(w = abi_words(C, n->tok, rt, cls))) {
        ret = lv_slot(C, rt).r;
        abi_put(C, &s, ret, I64, abi_next(&s, 0));
    }
    for (a = n->a; a; a = a->next) {
        if (a->ty->kind == STRUCT) {
            LV l = g_struct(C, a);
            int64_t size = ty_size(C, a->tok, a->ty), off;
            w = abi_struct(C, a->tok, &s, a->ty, cls);
            for (i = 0; i < w; i++) { int r = g_word(C, l, i * 8, cls[i], size, &ty); abi_put(C, &s, r, ty, abi_next(&s, cls[i] == 2)); }
            if (!w) for (off = 0; off < size; off += 8) { int r = g_word(C, l, off, 1, size, &ty); abi_put(C, &s, r, ty, 32 + (int)s.stack); s.stack += 8; }
            continue;
        }
        if (a->ty->kind == LDBL) cc_error(C, a->tok, "'long double' is not supported");
        ty = ir_class(ir_type(a->ty->kind));
        i = gx(C, a);
        abi_put(C, &s, i, ty, abi_next(&s, ty >= F32));
    }
    GROW(C->f->call, C->f->ncall, C->f->ccall);
    idx = C->f->ncall++;
    k = &C->f->call[idx];
    memset(k, 0, sizeof *k);
    k->arg = s.p; k->narg = s.n; k->stack = s.stack;
    k->nfp = n->cty->variadic ? s.fp : -1;
    k->fn = fn;
    if (n->sym) { g_use(C, n->sym); k->global = n->sym->global; }
    if (rt->kind == STRUCT && !ret) {
        int64_t size = ty_size(C, n->tok, rt);
        int gp = 0, fp = 0;
        w = abi_words(C, n->tok, rt, cls);
        for (i = 0; i < w; i++) {
            ty = cls[i] == 1 ? I64 : size - i * 8 == 4 ? F32 : F64;
            k->res[i].r = res[i] = g_regs(C, ty, 1);
            k->res[i].ty = (uint8_t)ty;
            k->res[i].at = cls[i] == 1 ? gp++ : 16 + fp++;
        }
        k->nres = w;
        g_ins(C, I_CALL, 0, 0, 0, 0, 0)->u.i = idx;
        ret = g_slotaddr(C, g_slot(C, 16, 16));
        for (i = 0; i < w; i++) g_store1(C, cls[i] == 1 ? U64 : size - i * 8 == 4 ? F32 : F64, 0, ret, i * 8, res[i], 0);
        return ret;
    }
    if (rt->kind == LDBL) cc_error(C, n->tok, "'long double' is not supported");
    if (rt->kind != STRUCT && rt->kind != VOID) {
        ty = ir_type(rt->kind);
        k->nres = 1;
        k->res[0].r = res[0] = g_regs(C, ty, 1);
        k->res[0].ty = (uint8_t)ir_class(ty);
        k->res[0].at = ty >= F32 ? 16 : 0;
        ret = res[0];
    }
    g_ins(C, I_CALL, 0, 0, 0, 0, 0)->u.i = idx;
    if (rt->kind == STRUCT) return ret;
    return rt->kind == VOID ? 0 : g_ext(C, ir_type(rt->kind), ret);
}

static int g_frame(CC *C, int64_t at) { int d = g_regs(C, U64, 1); g_ins(C, I_FRAME, I64, d, 0, 0, 0)->u.i = at; return d; }
#define FRAME_ARGS (1 << 20)

/* ap points to { unsigned gp_offset, fp_offset; void *overflow_arg_area, *reg_save_area; } */
static void g_vastart(CC *C, Node *n) {
    int ap = gx(C, n->a);
    g_store1(C, U32, 0, ap, 0, g_int(C, I32, C->f->vagp * 8), 0);
    g_store1(C, U32, 0, ap, 4, g_int(C, I32, 48 + C->f->vafp * 16), 0);
    g_store1(C, U64, 0, ap, 8, g_frame(C, FRAME_ARGS + C->f->vastack), 0);
    g_store1(C, U64, 0, ap, 16, g_frame(C, 0), 0);
}

static LV g_vaarg(CC *C, Node *n) { /* where the next argument is */
    int ap = gx(C, n->a), other = g_label(C), end = g_label(C), gp = 0, fp = 0, w, i, p, r = g_regs(C, U64, 1), go = 0, fo = 0, save;
    Type *ty = n->ty;
    int64_t size = ty_size(C, n->tok, ty);
    uint8_t cls[2];
    if (ty->kind == LDBL) cc_error(C, n->tok, "'long double' is not supported");
    if (ty->kind == STRUCT) w = abi_words(C, n->tok, ty, cls); else { w = 1; cls[0] = ty_isflo(ty) ? 2 : 1; }
    for (i = 0; i < w; i++) if (cls[i] == 1) gp++; else fp++;
    if (w) {
        if (gp) { go = g_load1(C, U32, 0, ap, 0, 0); g_br(C, g_cmp(C, O_GT, U32, go, g_int(C, I32, 48 - gp * 8)), other, 1); }
        if (fp) { fo = g_load1(C, U32, 0, ap, 4, 0); g_br(C, g_cmp(C, O_GT, U32, fo, g_int(C, I32, 176 - fp * 16)), other, 1); }
        save = g_load1(C, U64, 0, ap, 16, 0);
        if (gp) { g_store1(C, U32, 0, ap, 0, g_op(C, O_ADD, U32, go, g_int(C, I32, gp * 8)), 0); go = g_op(C, O_ADD, U64, save, g_cvt(C, U32, U64, go)); }
        if (fp) { g_store1(C, U32, 0, ap, 4, g_op(C, O_ADD, U32, fo, g_int(C, I32, fp * 16)), 0); fo = g_op(C, O_ADD, U64, save, g_cvt(C, U32, U64, fo)); }
        if (ty->kind != STRUCT) g_mov(C, U64, r, gp ? go : fo);
        else {
            int gi = 0, fi = 0;
            p = g_slotaddr(C, g_slot(C, 16, 16));
            for (i = 0; i < w; i++) g_store1(C, U64, 0, p, i * 8, cls[i] == 1 ? g_load1(C, U64, 0, go, gi++ * 8, 0) : g_load1(C, U64, 0, fo, fi++ * 16, 0), 0);
            g_mov(C, U64, r, p);
        }
        g_jmp(C, end);
    }
    g_place(C, other);
    p = g_load1(C, U64, 0, ap, 8, 0);
    if (ty_align(C, n->tok, ty) > 8) { p = g_op(C, O_ADD, U64, p, g_int(C, I64, 15)); p = g_op(C, O_AND, U64, p, g_int(C, I64, -16)); }
    g_store1(C, U64, 0, ap, 8, g_op(C, O_ADD, U64, p, g_int(C, I64, ALIGN(size, 8))), 0);
    g_mov(C, U64, r, p);
    g_place(C, end);
    return lv_mem(r, 0);
}

static Func *g_function(CC *C, Sym *fn) {
    Func *f = cc_alloc(C, sizeof *f);
    Places s = {0};
    Sym *p, *l;
    Type *rt = fn->ty->base;
    uint8_t cls[2];
    int w, i, ty, hidden = 0, zero = 0;
    int64_t size;
    struct { Sym *p; int r, w; uint8_t cls[2]; } *late;
    GROW(C->fnv, C->nfn, C->cfn);
    C->fnv[C->nfn++] = f;
    C->f = f;
    f->name = fn->name->s;
    g_regs(C, I32, 1);
    f->variadic = fn->ty->variadic == 1;
    f->global = ph_global(C, fn);
    for (i = 0, p = fn->params; p; p = p->next) i++;
    late = cc_alloc(C, (size_t)(i + 1) * sizeof *late);
    GROW(f->call, f->ncall, f->ccall);
    memset(&f->call[f->ncall++], 0, sizeof *f->call);
    g_ins(C, I_ENTRY, 0, 0, 0, 0, 0);
    if (rt->kind == LDBL) cc_error(C, fn->tok, "'long double' is not supported");
    if (rt->kind == STRUCT && !abi_words(C, fn->tok, rt, cls)) { hidden = g_regs(C, U64, 1); abi_put(C, &s, hidden, I64, abi_next(&s, 0)); }
    for (i = 0, p = fn->params; p; p = p->next, i++) {
        g_var(C, p);
        late[i].p = p;
        if (p->ty->kind == LDBL) cc_error(C, fn->tok, "'long double' is not supported");
        if (p->ty->kind == STRUCT) {
            int j;
            size = ty_size(C, p->tok, p->ty);
            late[i].w = w = abi_struct(C, p->tok, &s, p->ty, late[i].cls);
            for (j = 0; j < w; j++) {
                int r;
                ty = late[i].cls[j] == 1 ? I64 : size - j * 8 == 4 ? F32 : F64;
                r = g_regs(C, ty, 1);
                if (!j) late[i].r = r;
                abi_put(C, &s, r, ty, abi_next(&s, ty >= F32));
            }
            if (!w) { late[i].r = (int)s.stack; s.stack += ALIGN(size, 8); }
            continue;
        }
        ty = ir_class(ir_type(p->ty->kind));
        late[i].r = g_regs(C, ty, 1);
        abi_put(C, &s, late[i].r, ty, abi_next(&s, ty >= F32));
    }
    f->call[0].arg = s.p; f->call[0].narg = s.n;
    f->vagp = s.gp; f->vafp = s.fp; f->vastack = (int)s.stack;
    for (i = 0, p = fn->params; p; p = p->next, i++) {
        LV d = g_symlv(C, p, p->tok);
        if (p->ty->kind != STRUCT) { g_store(C, d, p->ty, g_ext(C, ir_type(p->ty->kind), late[i].r)); continue; }
        size = ty_size(C, p->tok, p->ty);
        if (!late[i].w) { g_copy(C, d, lv_mem(g_frame(C, FRAME_ARGS + late[i].r), 0), size, 8); continue; }
        { /* the last word may be larger than what is left of the structure */
            LV t = lv_mem(g_slotaddr(C, g_slot(C, 16, 16)), 0);
            int j;
            for (j = 0; j < late[i].w; j++) g_store1(C, late[i].cls[j] == 1 ? U64 : size - j * 8 == 4 ? F32 : F64, 0, t.r, j * 8, late[i].r + j, 0);
            g_copy(C, d, t, size, ty_align(C, p->tok, p->ty));
        }
    }
    for (l = fn->labels; l; l = l->next) l->reg = g_label(C);
    C->retty = rt;
    C->retlab = g_label(C);
    C->retreg = 0;
    if (rt->kind == STRUCT) C->retreg = hidden ? hidden : g_slotaddr(C, g_slot(C, 16, 16));
    else if (rt->kind != VOID) {
        C->retreg = g_regs(C, ir_type(rt->kind), 1);
        zero = !strcmp(fn->name->s, "main") && rt->kind == INT;
    }
    fn->busy = 1;
    g_stmt(C, fn->body);
    fn->busy = 0;
    if (zero) g_ins(C, I_ICONST, I32, C->retreg, 0, 0, 0);
    g_place(C, C->retlab);
    if (rt->kind == STRUCT && !hidden) {
        int gp = 0, fp = 0;
        w = abi_words(C, fn->tok, rt, cls);
        for (i = 0; i < w; i++) { f->ret[i].r = g_word(C, lv_mem(C->retreg, 0), i * 8, cls[i], ty_size(C, fn->tok, rt), &ty); f->ret[i].ty = (uint8_t)ty; f->ret[i].at = cls[i] == 1 ? gp++ : 16 + fp++; }
        f->nret = w;
    } else if (rt->kind != VOID) {
        ty = rt->kind == STRUCT ? I64 : ir_class(ir_type(rt->kind));
        f->ret[0].r = C->retreg; f->ret[0].ty = (uint8_t)ty; f->ret[0].at = ty >= F32 ? 16 : 0;
        f->nret = 1;
    }
    g_ins(C, I_RET, 0, 0, 0, 0, 0);
    return f;
}
