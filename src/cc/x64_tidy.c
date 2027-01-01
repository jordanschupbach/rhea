/* Control flow that lanes cannot follow as it is written: loops with several entrances or
   several jumps back, blocks in an unusual order, several ends. x_tidy writes the function
   once more, so that
   - each loop has one entrance, its first block. If there were more, all jumps to them go to
     a new block instead, with the number of the place in a register;
   - each loop has one jump back, in its last block;
   - the blocks of a loop lie together, and all other jumps lead down;
   - there is one end, the last block. */

typedef struct {
    int from, to;        /* instructions, without the jump at the end */
    int s[2], cond;      /* s[0] comes next if cond is 0 or true, else s[1]; -1: the end */
    int set, num;        /* the register set becomes num */
    int test;            /* true if the register test is num */
    int own;             /* the region that it is in; -1: never reached */
} TBlk;
typedef struct {
    X64 *X;
    TBlk *b; int nb, cb;
    int *order, norder, corder;
    int nregion;
    int *num, *low, *stack, sp, time, *comp, ncomp, *start, nstart; /* for the components of one region */
    uint8_t *reg; int nreg, creg;
} Tidy;

#define TGROW(p, n, cap) ((n) < (cap) ? (void)0 : (void)((p) = x_grow(t->X, (p), &(cap), sizeof *(p))))
static int td_new(Tidy *t, int to, int own) {
    TBlk *b;
    if (t->nb > 20000) x_bail(t->X, "too many ways");
    TGROW(t->b, t->nb, t->cb);
    b = &t->b[t->nb];
    memset(b, 0, sizeof *b);
    b->s[0] = to; b->s[1] = -1; b->own = own;
    return t->nb++;
}
static int td_reg(Tidy *t) {
    TGROW(t->reg, t->nreg, t->creg);
    t->reg[t->nreg] = I32;
    return t->nreg++;
}
static void td_put(Tidy *t, int b) { TGROW(t->order, t->norder, t->corder); t->order[t->norder++] = b; }

static void td_visit(Tidy *t, int v) { /* Tarjan's algorithm */
    int j, own = t->b[v].own;
    t->num[v] = t->low[v] = ++t->time;
    t->stack[t->sp++] = v;
    for (j = 1; j >= 0; j--) {
        int w = t->b[v].s[j];
        if (w < 0 || t->b[w].own != own) continue;
        if (!t->num[w]) { td_visit(t, w); if (t->low[w] < t->low[v]) t->low[v] = t->low[w]; }
        else if (t->num[w] > 0 && t->num[w] < t->low[v]) t->low[v] = t->num[w];
    }
    if (t->low[v] == t->num[v]) {
        int w;
        t->start[t->nstart++] = t->ncomp;
        do { w = t->stack[--t->sp]; t->num[w] = -1; t->comp[t->ncomp++] = w; } while (w != v);
    }
}

static void td_region(Tidy *t, const int *list, int n);

static void td_loop(Tidy *t, int *v, int n) { /* writes the loop made of the blocks v */
    X64 *X = t->X;
    int id = ++t->nregion, i, j, k, ne = 0, h, last, nb = t->nb, *ent = x_alloc(X, (size_t)nb * sizeof(int)), *which = x_alloc(X, (size_t)nb * sizeof(int)), *in, *out, *all, na = 0;
    for (i = 0; i < n; i++) t->b[v[i]].own = id;
    for (i = 0; i < nb; i++) if (t->b[i].own >= 0 && t->b[i].own != id) for (j = 0; j < 2; j++) {
        int y = t->b[i].s[j];
        if (y >= 0 && t->b[y].own == id && !which[y]) { ent[ne++] = y; which[y] = ne; }
    }
    if (!ne) x_bail(X, "a loop that nobody enters");
    all = x_alloc(X, (size_t)(n + 2 * ne + 1) * sizeof(int));
    for (i = 0; i < n; i++) all[na++] = v[i];
    last = td_new(t, -1, 0);
    in = x_alloc(X, (size_t)(ne + 1) * sizeof(int)); /* where jumps to each entrance lead, from outside and from the loop */
    out = x_alloc(X, (size_t)(ne + 1) * sizeof(int));
    if (ne == 1) { h = in[1] = ent[0]; out[1] = last; }
    else {
        int sel = td_reg(t), next = ent[ne - 1];
        h = 0;
        for (k = ne - 1; k >= 1; k--) { /* the last one needs no test */
            h = td_new(t, ent[k - 1], id);
            t->b[h].s[1] = next; t->b[h].test = sel; t->b[h].num = k; t->b[h].cond = td_reg(t);
            all[na++] = next = h;
        }
        for (k = 1; k <= ne; k++) {
            int a = td_new(t, h, 0), b = td_new(t, last, id);
            t->b[a].set = t->b[b].set = sel; t->b[a].num = t->b[b].num = k;
            in[k] = a; out[k] = b;
            td_put(t, a);
            all[na++] = b;
        }
    }
    for (i = 0; i < nb; i++) if (t->b[i].own >= 0) for (j = 0; j < 2; j++) {
        int y = t->b[i].s[j];
        if (y >= 0 && which[y]) t->b[i].s[j] = t->b[i].own == id ? out[which[y]] : in[which[y]];
    }
    t->b[last].s[0] = h;
    t->b[h].own = 0;
    td_put(t, h);
    for (i = j = 0; i < na; i++) if (all[i] != h) all[j++] = all[i];
    td_region(t, all, j);
    td_put(t, last);
}

static void td_region(Tidy *t, const int *list, int n) { /* writes these blocks, which have the same owner, in an order that leads down */
    X64 *X = t->X;
    size_t size = (size_t)(t->nb + 1) * sizeof(int);
    int i, *comp, *start, nstart;
    if (!n) return;
    t->num = x_alloc(X, size); t->low = x_alloc(X, size); t->stack = x_alloc(X, size);
    t->comp = comp = x_alloc(X, (size_t)(n + 1) * sizeof(int)); t->start = start = x_alloc(X, (size_t)(n + 2) * sizeof(int));
    t->sp = t->time = t->ncomp = t->nstart = 0;
    for (i = n - 1; i >= 0; i--) if (!t->num[list[i]]) td_visit(t, list[i]);
    nstart = t->nstart;
    start[nstart] = n;
    for (i = nstart - 1; i >= 0; i--) { /* they were found from the end */
        int *v = comp + start[i], m = start[i + 1] - start[i];
        if (m == 1 && t->b[v[0]].s[0] != v[0] && t->b[v[0]].s[1] != v[0]) { t->b[v[0]].own = 0; td_put(t, v[0]); }
        else td_loop(t, v, m);
    }
}

static void x_tidy(X64 *X) {
    Tidy t;
    Func *f = X->f, *g = x_alloc(X, sizeof *g);
    int i, j, more, end, n = 0, *list, *ends;
    Ins *o;
    memset(&t, 0, sizeof t);
    t.X = X;
    t.nreg = f->nreg; t.creg = f->nreg + 64;
    t.reg = x_alloc(X, (size_t)t.creg);
    memcpy(t.reg, f->reg, (size_t)f->nreg);
    x_blocks(X);
    td_new(&t, 1, -1); /* nobody jumps to the first block */
    for (i = 0; i < X->nb; i++) {
        XBlk *b = &X->b[i];
        Ins *p = b->to > b->from ? &X->ins[b->to - 1] : NULL;
        int op = p ? p->op : 0, k = td_new(&t, -1, -1);
        TBlk *q = &t.b[k];
        q->from = b->from; q->to = b->to - (op == I_JMP || op == I_BR || op == I_BRZ || op == I_RET);
        if (op == I_RET) q->s[0] = X->nb + 1;
        else if (op == I_BR || op == I_BRZ) {
            int to = X->lab2blk[p->u.i];
            q->s[op == I_BRZ] = to + 1; q->s[op == I_BR] = i + 2;
            if (to == i + 1) q->s[1] = -1; else q->cond = p->a;
        } else q->s[0] = (op == I_JMP ? b->succ[0] : i + 1) + 1;
    }
    end = td_new(&t, -1, -1);
    t.nregion = 1;
    t.b[0].own = 1;
    for (more = 1; more; ) for (more = 0, i = 0; i < t.nb; i++) if (t.b[i].own == 1) for (j = 0; j < 2; j++) if (t.b[i].s[j] >= 0 && t.b[t.b[i].s[j]].own < 0) { t.b[t.b[i].s[j]].own = 1; more = 1; }
    ends = x_alloc(X, (size_t)t.nb * sizeof(int));
    ends[end] = 1;
    for (more = 1; more; ) for (more = 0, i = 0; i < t.nb; i++) if (!ends[i]) for (j = 0; j < 2; j++) if (t.b[i].s[j] >= 0 && ends[t.b[i].s[j]]) ends[i] = more = 1;
    list = x_alloc(X, (size_t)t.nb * sizeof(int));
    for (i = 0; i < t.nb; i++) if (t.b[i].own == 1) { if (!ends[i]) x_bail(X, "a loop without an end"); if (i != end) list[n++] = i; }
    t.b[end].own = 0;
    td_region(&t, list, n);
    td_put(&t, end);

    *g = *f;
    g->ins = o = x_alloc(X, (size_t)(f->nins + 6 * t.norder + 1) * sizeof *o);
#define PUT(o_, dd, aa, bb, v) (o->op = (o_), o->ty = o->mt = I32, o->d = (dd), o->a = (aa), o->b = (bb), o->u.i = (v), o++)
    for (i = 0; i < t.norder; i++) {
        TBlk *b = &t.b[t.order[i]];
        int next = i + 1 < t.norder ? t.order[i + 1] : -1;
        PUT(I_LABEL, 0, 0, 0, t.order[i]);
        memcpy(o, X->ins + b->from, (size_t)(b->to - b->from) * sizeof *o);
        o += b->to - b->from;
        if (b->set) PUT(I_ICONST, b->set, 0, 0, b->num);
        if (b->test) { int c = td_reg(&t); PUT(I_ICONST, c, 0, 0, b->num); PUT(O_EQ, b->cond, b->test, c, 0); }
        if (t.order[i] == end) PUT(I_RET, 0, 0, 0, 0);
        else if (!b->cond) { if (b->s[0] != next) PUT(I_JMP, 0, 0, 0, b->s[0]); }
        else if (b->s[0] == next) PUT(I_BRZ, 0, b->cond, 0, b->s[1]);
        else { PUT(I_BR, 0, b->cond, 0, b->s[0]); if (b->s[1] != next) PUT(I_JMP, 0, 0, 0, b->s[1]); }
    }
#undef PUT
    g->nins = (int)(o - g->ins);
    g->nlabel = t.nb;
    g->reg = t.reg; g->nreg = t.nreg; g->creg = t.creg;
    X->f = g; X->ins = g->ins; X->n = g->nins;
    X->b = NULL; X->nb = 0; X->lab2blk = NULL;
}

/* For PTX: f, or if it has a loop with several entrances, the function written once more. NVIDIA's compiler gets
   a barrier wrong that comes after such a loop. */
static Func *ir_oneway(CC *C, Func *f) {
    X64 *X = calloc(1, sizeof *X);
    XMem *p, *q;
    Func *volatile res = f;
    volatile int pass = 0;
    if (!X) return f;
    X->C = C; X->f = f; X->ins = f->ins; X->n = f->nins;
    if (!setjmp(X->err)) { x_blocks(X); x_graph(X); }
    else if (X->irregular && !pass) {
        pass = 1;
        X->b = NULL; X->nb = 0;
        x_tidy(X);
        res = cc_alloc(C, sizeof *f);
        *res = *X->f;
        res->ins = cc_alloc(C, (size_t)res->nins * sizeof *f->ins);
        memcpy(res->ins, X->f->ins, (size_t)res->nins * sizeof *f->ins);
        res->reg = cc_alloc(C, (size_t)res->nreg);
        memcpy(res->reg, X->f->reg, (size_t)res->nreg);
    }
    for (p = X->mem; p; p = q) { q = p->next; free(p); }
    free(X);
    return res;
}
