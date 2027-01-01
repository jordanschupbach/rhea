/* What C++ needs from the code generator: objects that end, and exceptions.

   C->eh is a stack of what has to happen when the program leaves the place that is being generated: destructors to
   call, handlers of "try", the end of a noexcept function. Leaving a block runs the destructors in the usual way.
   If a call throws, the runtime library continues at a landing pad: code that does the same and then goes on with the
   next one of the stack. That code is put behind the function. After a call that can throw comes an I_EDGE, a jump that
   "may" happen, so that the optimizer and the register allocator know what is still needed at the pad. */

typedef struct { int64_t from, to; int pad, act; } EhSite; /* calls that may throw */
enum { EH_CLEAN, EH_TRY, EH_TERM };
typedef struct Eh {
    struct Eh *up;
    int kind, act;
    int pad, in;        /* labels: where the runtime library continues; where the stack continues */
    int only;           /* only when an exception passes */
    int flag;           /* a register: 0 if the object was not made */
    Node *run; Sym *sym;
    Node *hand; int after; /* EH_TRY: the S_CATCHes */
} Eh;

static int fn_nothrow(struct Cxx *X, struct Decl *d);
static Node *cx_outerval(struct Decl *d);
static void g_stmt(CC *C, Node *n);
static int g_funcaddr(CC *C, Sym *s);

static Eh *gc_push(CC *C, int kind, Node *run, Sym *s) {
    Eh *e = NEW(C, Eh);
    e->up = C->eh; e->kind = kind; e->run = run; e->sym = s;
    e->act = kind == EH_TERM || !e->up ? 0 : e->up->act;
    C->eh = e;
    return e;
}

static int gc_dead(CC *C) { Ins *p = C->f->nins ? &C->f->ins[C->f->nins - 1] : NULL; return p && (p->op == I_JMP || p->op == I_RET || p->op == I_TRAP || p->op == I_IJMP); }

/* a function of the runtime library with one argument at most; returns the register of its result */
static int gc_call(CC *C, const char *name, int a, int throws) {
    Call *k;
    Sym *s;
    int idx, r = g_regs(C, U64, 1);
    for (s = C->funcs; s; s = s->next) if (!strcmp(s->asmname ? s->asmname : s->name->s, name)) break;
    if (!s) { s = NEW(C, Sym); s->kind = SY_FUNC; s->name = cc_id(C, name); s->external = 1; s->ty = ty_new(C, FUNC, C->base[VOID]); *C->funcend = s; C->funcend = &s->next; }
    GROW(C->f->call, C->f->ncall, C->f->ccall);
    idx = C->f->ncall++;
    k = &C->f->call[idx];
    memset(k, 0, sizeof *k);
    k->arg = cc_alloc(C, sizeof *k->arg);
    if (a) { k->narg = 1; k->arg[0].r = a; k->arg[0].ty = I64; k->arg[0].at = 0; }
    k->nfp = -1;
    g_use(C, s);
    k->global = s->global;
    k->nres = 1; k->res[0].r = r; k->res[0].ty = I64; k->res[0].at = 0;
    gc_ins(C, idx, NULL, throws);
    return r;
}

/* Puts the call idx there; n: its node, or NULL and throws */
static void gc_ins(CC *C, int idx, Node *n, int throws) {
    Eh *e = C->eh;
    if (C->debug && n) dw_at(C, n->tok);
    if (C->cx && n) {
        throws = !n->post && !(n->cty && n->cty->nothrow == 1) && !(n->sym && n->sym->prelude);
        if (throws && n->x && fn_nothrow(C->cx, n->x)) throws = 0;
    }
    if (C->cx) {
        Call *k = &C->f->call[idx];
        k->mode = throws ? 1 : 0;
        if (throws && e && e->kind == EH_TERM) { k->mode = 2; C->f->lsda = 1; }
        else if (throws && e) { if (!e->pad) e->pad = g_label(C); k->pad = e->pad; k->act = e->act; C->f->lsda = 1; }
    }
    g_ins(C, I_CALL, 0, 0, 0, 0, 0)->u.i = idx;
    if (C->f->call[idx].pad) g_ins(C, I_EDGE, 0, 0, 0, 0, 0)->u.i = C->f->call[idx].pad;
}

/* ---- code behind the function ---- */

typedef struct { Ins *ins; int nins, cins; } Cold;
static Cold gc_cold(CC *C) { Cold o; Func *f = C->f; o.ins = f->ins; o.nins = f->nins; o.cins = f->cins; f->ins = NULL; f->nins = f->cins = 0; return o; }
static void gc_warm(CC *C, Cold o) {
    Func *f = C->f;
    int i;
    for (i = 0; i < f->nins; i++) { GROW(C->cold, C->ncold, C->ccold); C->cold[C->ncold++] = f->ins[i]; }
    free(f->ins);
    f->ins = o.ins; f->nins = o.nins; f->cins = o.cins;
}
static void gc_finish(CC *C) { /* the end of the function */
    int i;
    for (i = 0; i < C->ncold; i++) { GROW(C->f->ins, C->f->nins, C->f->cins); C->f->ins[C->f->nins++] = C->cold[i]; }
    C->ncold = 0;
}

static void gc_next(CC *C, Eh *up) { /* the exception goes on */
    if (up) { if (!up->in) up->in = g_label(C); g_jmp(C, up->in); return; }
    C->eh = NULL;
    gc_call(C, "_Unwind_Resume", C->f->ehp, 1);
    g_ins(C, I_TRAP, 0, 0, 0, 0, 0);
}

static void gc_run(CC *C, Eh *e) { /* calls the destructor */
    int l = 0;
    if (!e->run) return;
    if (e->flag) { l = g_label(C); g_br(C, e->flag, l, 0); }
    gx(C, e->run);
    if (l) g_place(C, l);
}

static void gc_pad(CC *C, Eh *e) { /* what happens there when an exception arrives */
    Cold was;
    Func *f = C->f;
    Eh *save = C->eh;
    if (!e->pad && !e->in) return;
    was = gc_cold(C);
    if (!f->ehp) { f->ehp = g_regs(C, U64, 1); f->ehs = g_regs(C, U64, 1); }
    if (e->pad) {
        Call *k;
        int r = g_regs(C, U64, 2);
        g_place(C, e->pad);
        GROW(f->call, f->ncall, f->ccall);
        k = &f->call[f->ncall];
        memset(k, 0, sizeof *k);
        k->landing = 1; k->nfp = -1; k->nres = 2;
        k->res[0].r = r; k->res[0].ty = I64; k->res[0].at = 0;
        k->res[1].r = r + 1; k->res[1].ty = I64; k->res[1].at = 1;
        g_ins(C, I_CALL, 0, 0, 0, 0, 0)->u.i = f->ncall++;
        g_mov(C, U64, f->ehp, r);
        g_mov(C, U64, f->ehs, r + 1);
    }
    if (e->in) g_place(C, e->in);
    if (e->kind == EH_TERM) { C->eh = NULL; gc_call(C, "__cxa_begin_catch", f->ehp, 0); gc_call(C, "_ZSt9terminatev", 0, 0); g_ins(C, I_TRAP, 0, 0, 0, 0, 0); }
    else if (e->kind == EH_CLEAN) {
        Eh term;
        int p = g_regs(C, U64, 2);
        g_mov(C, U64, p, f->ehp); g_mov(C, U64, p + 1, f->ehs);
        memset(&term, 0, sizeof term);
        term.kind = EH_TERM;
        C->eh = &term;
        gc_run(C, e);
        C->eh = e->up;
        g_mov(C, U64, f->ehp, p); g_mov(C, U64, f->ehs, p + 1);
        gc_next(C, e->up);
        if (term.in || term.pad) gc_pad(C, &term);
    } else {
        Node *h;
        int all = 0;
        for (h = e->hand; h && !all; h = h->next) {
            h->label = g_label(C);
            if (h->a) g_br(C, g_cmp(C, O_EQ, I32, g_cvt(C, I64, I32, f->ehs), g_int(C, I32, h->pos)), h->label, 1); else { all = 1; g_jmp(C, h->label); }
        }
        C->eh = e->up;
        if (!all) gc_next(C, e->up);
        for (all = 0, h = e->hand; h && !all; h = h->next) {
            Eh *end;
            LV l;
            all = !h->a;
            g_place(C, h->label);
            C->eh = e->up;
            g_var(C, h->sym);
            l = g_symlv(C, h->sym, h->tok);
            g_store(C, l, h->sym->ty, gc_call(C, "__cxa_begin_catch", f->ehp, 0));
            end = gc_push(C, EH_CLEAN, h->c, NULL);
            g_stmt(C, h->b);
            C->eh = e->up;
            if (!gc_dead(C)) { gc_run(C, end); g_jmp(C, e->after); }
            gc_pad(C, end);
        }
    }
    C->eh = save;
    gc_warm(C, was);
}

/* Leaves everything down to the place "to": by a jump, or at the end of the block (pop). */
static void gc_leave(CC *C, Eh *to) {
    Eh *e, *save = C->eh;
    if (gc_dead(C)) return;
    for (e = C->eh; e && e != to; e = e->up) if (e->kind == EH_CLEAN && !e->only) { C->eh = e->up; gc_run(C, e); }
    C->eh = save;
}
static void gc_pop(CC *C, Eh *to) {
    while (C->eh != to) {
        Eh *e = C->eh;
        C->eh = e->up;
        if (e->kind == EH_CLEAN && !e->only && !gc_dead(C)) gc_run(C, e);
        gc_pad(C, e);
    }
}

/* ---- types of exceptions ---- */

static int gc_filter(CC *C, int glob) { /* the number of a type in the table of this function; glob: index + 1 of a word with the address of the type_info, or 0 for all types */
    Func *f = C->f;
    int i;
    for (i = 0; i < f->nehty; i++) if (f->ehty[i] == glob) return i + 1;
    GROW(f->ehty, f->nehty, f->cehty);
    f->ehty[f->nehty++] = glob;
    return f->nehty;
}
static int gc_action(CC *C, int filter, int next) {
    Func *f = C->f;
    int i;
    for (i = 0; i < f->nact; i += 2) if (f->act[i] == filter && f->act[i + 1] == next) return i / 2 + 1;
    while (f->nact + 2 > f->cact) f->act = cc_grow(f->act, &f->cact, sizeof *f->act);
    f->act[f->nact++] = filter; f->act[f->nact++] = next;
    return f->nact / 2;
}
static int gc_word(CC *C, Sym *s) { /* a word of data with the address of s */
    int i, g, to = s->kind == SY_FUNC ? (g_use(C, s), s->global) : ph_global(C, s);
    Val v;
    for (i = 0; i < C->nword; i += 2) if (C->word[i] == to) return C->word[i + 1];
    C->glob[to - 1].used = 1;
    g = glob_new(C, 8, 8);
    memset(&v, 0, sizeof v);
    v.kind = PTR; v.global = to;
    gl_store(C, g, 0, &v);
    C->glob[g - 1].def = C->glob[g - 1].used = C->glob[g - 1].readonly = 1;
    while (C->nword + 2 > C->cword) C->word = cc_grow(C->word, &C->cword, sizeof *C->word);
    C->word[C->nword++] = to; C->word[C->nword++] = g;
    return g;
}

static void gc_try(CC *C, Node *n) {
    Eh *e = gc_push(C, EH_TRY, NULL, NULL);
    Node *h[128], *q;
    int i, k = 0, act = e->act;
    for (q = n->b; q; q = q->next) { if (k == 128) cc_error(C, n->tok, "too many handlers"); h[k++] = q; if (!q->a) break; }
    if (k && h[k - 1]->a && !act) act = gc_action(C, 0, 0); /* also stops when no handler fits, for destructors */
    for (i = k - 1; i >= 0; i--) { h[i]->pos = gc_filter(C, h[i]->a ? gc_word(C, h[i]->a->sym) : 0); act = gc_action(C, h[i]->pos, h[i]->a ? act : 0); }
    e->act = act;
    e->hand = n->b;
    e->after = g_label(C);
    g_stmt(C, n->a);
    C->eh = e->up;
    gc_pad(C, e);
    g_place(C, e->after);
}

/* ---- objects ---- */

static LV gc_obj(CC *C, Node *n) { /* N_OBJ: the variable, or the place b */
    Sym *s = n->sym;
    if (n->b) {
        int r = gx(C, n->b);
        s->slot = -1; s->reg = g_regs(C, U64, 1);
        g_mov(C, U64, s->reg, r);
        if (n->a) gx(C, n->a);
        return lv_mem(s->reg, 0);
    }
    if (!s->life) g_var(C, s);
    if (n->a) gx(C, n->a);
    if (s->dtor && !s->life) {
        Eh *e = gc_push(C, EH_CLEAN, s->dtor, s);
        if (C->cond > C->cleancond) { e->flag = (int)s->val; g_ins(C, I_ICONST, I32, e->flag, 0, 0, 0)->u.i = 1; }
    }
    return g_symlv(C, s, n->tok);
}

static int gc_clean(CC *C, Node *n, LV *at) { /* N_CLEAN; at: for what is in memory */
    Eh *e = C->eh;
    int was = C->cleancond, r = 0, i, k;
    Node *d;
    for (d = n->c; d; d = d->next) { d->sym->val = g_regs(C, I32, 1); g_ins(C, I_ICONST, I32, (int)d->sym->val, 0, 0, 0); }
    C->cleancond = C->cond;
    if (at) { *at = g_struct(C, n->a); if (C->eh != e) { r = g_regs(C, U64, 1); g_mov(C, U64, r, g_addr(C, *at, 0)); { int as = at->as; *at = lv_mem(r, as); } } }
    else {
        r = gx(C, n->a);
        if (n->ty->kind != VOID && n->ty->kind != ARRAY && C->eh != e) { int t = g_t(n->ty), v = g_regs(C, t, k = g_n(n->ty)); for (i = 0; i < k; i++) g_mov(C, t, v + i, r + i); r = v; }
    }
    C->cleancond = was;
    gc_pop(C, e);
    return r;
}

static void gc_decl(CC *C, Node *n) { /* S_DECL */
    Sym *s = n->sym;
    if (n->i && C->basevar) return; /* a virtual base class: that of the complete object looks after it */
    if (s->access == 1) { gc_push(C, EH_CLEAN, s->dtor, s)->only = 1; return; }
    if (n->label == 2) { gc_push(C, EH_CLEAN, s->dtor, s); return; }
    g_var(C, s);
    s->life = 1;
    if (s->hasinit) g_init(C, s);
}

static void gc_goto(CC *C, Node *n) { /* leaves the variables that do not exist at the label */
    Eh *e;
    Sym *to = n->sym->outer;
    for (e = C->eh; e && e != C->reteh; e = e->up) if (to && e->sym == to) break;
    if (to && (!e || e == C->reteh) ) cc_error(C, n->tok, "this jump goes past the declaration of a variable");
    gc_leave(C, e);
}

static void gc_guard(CC *C, Node *n) { Eh *e = C->eh; gc_push(C, EH_CLEAN, n->b, NULL)->only = 1; gx(C, n->a); gc_pop(C, e); }

static Sym *gc_outer(CC *C, Node *n) { /* the variable of n; a constant of the function around a lambda or local class is made again here */
    Sym *s;
    if (!n->post) return n->sym;
    s = NEW(C, Sym);
    *s = *n->sym;
    s->fwd = NULL; s->addrtaken = 1;
    g_var(C, s);
    g_store(C, g_symlv(C, s, n->tok), s->ty, gx(C, cx_outerval(n->x)));
    return s;
}
static int gc_enter(CC *C, Sym *fn) { if (!fn->cxd || !fn_nothrow(C->cx, fn->cxd)) return 0; gc_push(C, EH_TERM, NULL, NULL); return 1; } /* a function begins */

/* ---- tables for the runtime library ---- */

static void eh_uleb(Buf *b, uint64_t v) { do { char c = (char)(v & 127); v >>= 7; if (v) c |= (char)128; buf_put(b, &c, 1); } while (v); }
static void eh_sleb(Buf *b, int64_t v) { for (;;) { char c = (char)(v & 127); int more; v >>= 6; more = !(v == 0 || v == -1); v >>= 1; if (more) c |= (char)128; buf_put(b, &c, 1); if (!more) return; } }
static void eh_u4(Buf *b, int64_t v) { int32_t w = (int32_t)v; buf_put(b, (const char *)&w, 4); }
static void eh_b(Buf *b, int v) { char c = (char)v; buf_put(b, &c, 1); }

static void eh_rel(CC *C, int g, int64_t off, int to, int64_t add) { /* a word with the distance to the global "to" (index + 1) */
    Val v;
    Reloc *r;
    memset(&v, 0, sizeof v);
    v.kind = PTR; v.global = to;
    C->glob[g - 1].size += 4; /* gl_store writes 8 bytes */
    gl_store(C, g, off, &v);
    C->glob[g - 1].size -= 4;
    r = &C->glob[g - 1].rel[C->glob[g - 1].nrel - 1];
    r->pc = 1; r->add = add; r->size = 4;
    C->glob[to - 1].used = 1;
}

static int eh_data(CC *C, Buf *b, const char *section, int align) {
    int g = glob_new(C, (int64_t)b->n + 8, align);
    Global *G = &C->glob[g - 1];
    G->size = (int64_t)b->n;
    memcpy(G->data, b->p, b->n);
    G->section = section; G->def = G->used = G->readonly = 1;
    free(b->p);
    memset(b, 0, sizeof *b);
    return g;
}

/* .gcc_except_table and .eh_frame of the function f, which begins at at and is size bytes long */
static void eh_tables(CC *C, Func *f, const EhSite *s, int ns, const int64_t *label, int64_t at, int64_t size, const int *saved, int nsaved) {
    Buf b = {0}, sites = {0}, acts = {0};
    int i, g, lsda = 0, *aoff;
    static const uint8_t dw[] = {0, 2, 1, 3, 7, 6, 4, 5, 8, 9, 10, 11, 12, 13, 14, 15}; /* DWARF's numbers of our registers */
    if (f->lsda) {
        size_t tt;
        aoff = cc_alloc(C, (size_t)(f->nact / 2 + 2) * sizeof *aoff);
        for (i = 0; i < f->nact; i += 2) { /* those that come next are before it */
            aoff[i / 2 + 1] = (int)acts.n + 1;
            eh_sleb(&acts, f->act[i]);
            eh_sleb(&acts, f->act[i + 1] ? aoff[f->act[i + 1]] - 1 - (int64_t)acts.n : 0);
        }
        for (i = 0; i < ns; i++) { eh_uleb(&sites, (uint64_t)(s[i].from - at)); eh_uleb(&sites, (uint64_t)(s[i].to - s[i].from)); eh_uleb(&sites, s[i].pad ? (uint64_t)(label[s[i].pad] - at) : 0); eh_uleb(&sites, (uint64_t)(s[i].act ? aoff[s[i].act] : 0)); }
        eh_b(&b, 0xff); /* landing pads are relative to the function */
        if (f->nehty) {
            Buf len = {0};
            size_t body;
            eh_uleb(&len, sites.n);
            body = 1 + len.n + sites.n + acts.n;
            free(len.p);
            eh_b(&b, 0x9b);
            /* the types end at a multiple of 4: padding goes into the length */
            tt = body + (size_t)f->nehty * 4;
            { Buf l = {0}; size_t at0, pad; eh_uleb(&l, tt); at0 = 2 + l.n; free(l.p); pad = (4 - (at0 + body) % 4) % 4; tt += pad; { Buf q = {0}; eh_uleb(&q, tt); if (2 + q.n != at0) { free(q.p); q.p = NULL; q.n = q.cap = 0; pad = (4 - (at0 + 1 + body) % 4) % 4; tt = body + (size_t)f->nehty * 4 + pad; eh_uleb(&q, tt); } buf_put(&b, q.p, q.n); free(q.p); }
              eh_b(&b, 1); eh_uleb(&b, sites.n); if (sites.n) buf_put(&b, sites.p, sites.n); if (acts.n) buf_put(&b, acts.p, acts.n);
              while (pad--) eh_b(&b, 0); }
            { size_t from = b.n; for (i = 0; i < f->nehty; i++) eh_u4(&b, 0); lsda = eh_data(C, &b, ".gcc_except_table", 4); for (i = 0; i < f->nehty; i++) { int w = f->ehty[f->nehty - 1 - i]; if (w) eh_rel(C, lsda, (int64_t)from + i * 4, w, 0); } }
        } else {
            eh_b(&b, 0xff); eh_b(&b, 1); eh_uleb(&b, sites.n);
            if (sites.n) buf_put(&b, sites.p, sites.n);
            if (acts.n) buf_put(&b, acts.p, acts.n);
            lsda = eh_data(C, &b, ".gcc_except_table", 4);
        }
        free(sites.p); free(acts.p);
    }
    i = lsda != 0;
    if (!C->cie[i]) { /* what all functions have in common */
        Sym *p;
        eh_u4(&b, 0); eh_u4(&b, 0); eh_b(&b, 1);
        buf_put(&b, i ? "zPLR" : "zR", i ? 5 : 3);
        eh_uleb(&b, 1); eh_sleb(&b, -8); eh_uleb(&b, 16);
        eh_uleb(&b, i ? 7 : 1);
        if (i) { eh_b(&b, 0x9b); eh_u4(&b, 0); eh_b(&b, 0x1b); }
        eh_b(&b, 0x1b);
        eh_b(&b, 0x0c); eh_uleb(&b, 7); eh_uleb(&b, 8); /* the frame begins at rsp + 8 */
        eh_b(&b, 0x90); eh_uleb(&b, 1);                 /* and the return address is before that */
        while (b.n % 8) eh_b(&b, 0);
        { int32_t n = (int32_t)b.n - 4; memcpy(b.p, &n, 4); }
        g = C->cie[i] = eh_data(C, &b, ".eh_frame", 8);
        if (i) {
            for (p = C->funcs; p; p = p->next) if (!strcmp(p->name->s, "__gxx_personality_v0")) break;
            if (!p) { p = NEW(C, Sym); p->kind = SY_FUNC; p->name = cc_id(C, "__gxx_personality_v0"); p->external = 1; p->ty = ty_new(C, FUNC, C->base[VOID]); *C->funcend = p; C->funcend = &p->next; }
            eh_rel(C, g, 19, gc_word(C, p), 0);
        }
    }
    eh_u4(&b, 0); eh_u4(&b, 0); eh_u4(&b, 0); eh_u4(&b, size);
    eh_uleb(&b, lsda ? 4 : 0);
    if (lsda) eh_u4(&b, 0);
    eh_b(&b, 0x41); eh_b(&b, 0x0e); eh_uleb(&b, 16); eh_b(&b, 0x86); eh_uleb(&b, 2); /* after push rbp */
    eh_b(&b, 0x43); eh_b(&b, 0x0d); eh_uleb(&b, 6);                                    /* after mov rbp, rsp */
    for (i = 0; i < nsaved; i++) { eh_b(&b, 0x80 | dw[saved[i]]); eh_uleb(&b, (uint64_t)i + 3); }
    while (b.n % 8) eh_b(&b, 0);
    { int32_t n = (int32_t)b.n - 4; memcpy(b.p, &n, 4); }
    g = eh_data(C, &b, ".eh_frame", 8);
    { /* the distance back to the common part, known when the section is put together */
        Reloc *r;
        eh_rel(C, g, 4, C->cie[lsda != 0], 4);
        r = &C->glob[g - 1].rel[C->glob[g - 1].nrel - 1];
        r->pc = 2;
    }
    eh_rel(C, g, 8, f->global, 0);
    C->glob[g - 1].rel[C->glob[g - 1].nrel - 1].pc = 3; /* this function, whatever others have its name */
    if (lsda) eh_rel(C, g, 17, lsda, 0);
}
