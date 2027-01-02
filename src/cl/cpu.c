/* The CPU as a device. Kernels become machine code in memory, by emit_x64.c or,
   for what that cannot do, as C for our own compiler. A pool of threads runs the
   work-groups. */
#include "load.c"
#include <math.h>
#include <sched.h>

struct Work;
struct NativeProgram {
    NativeHead head;
    Loaded *code;           /* of the kernels in fn */
    void (**fn)(void *, char *);
    size_t *stack;          /* for one work-item of each kernel with barriers, otherwise 0 */
    struct Simd { int lanes, barriers; int (*fn)(struct Work *, char *, char *, uint64_t, uint32_t); size_t frame, size, n; void *code; int *at, nat; uint64_t base; } *simd; /* our own code, three for each kernel, made when it is needed; see SIMD_ */
    atomic_int *ns;      /* what a group of each kernel takes */
    size_t nobj;            /* of the object file that code was made of */
    char *globals;
    rh_Module *mod;
    rh_Module *full; char *again; /* of a program from the store: all of its module, and constants for the code that is made from that */
    int lanes;              /* 16 or 8 */
};

/* ---- fibers: every work-item of a kernel with barriers has its own stack ---- */

typedef struct Work { /* the first part is known to the generated code: see emit_c.c */
    uint64_t lid[3], group[3], lsize[3], ngroups[3], offset[3], dim, print;
    char *local;
    void (*barrier)(struct Work *);
    struct Worker *worker;
    void *sp;
    size_t index;
    int done;
} Work;

typedef struct Worker {
    pthread_t thread;
    char *local; size_t nlocal;
    char *stacks; size_t nstacks;
    size_t stacksize, items, left;  /* of the group that is running */
    void *sp;                       /* of the thread itself */
    void (*fn)(void *, char *); char *args;
} Worker;

#if defined(__x86_64__)
/* void swap(void **save, void *to): pushes the registers that a function must
   keep, stores the stack pointer in *save, and continues on the other stack. */
static const unsigned char swapcode[] = {
    0x55, 0x53, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, /* push rbp, rbx, r12-r15 */
    0x48, 0x89, 0x27, 0x48, 0x89, 0xf4,                         /* mov [rdi], rsp; mov rsp, rsi */
    0x41, 0x5f, 0x41, 0x5e, 0x41, 0x5d, 0x41, 0x5c, 0x5b, 0x5d, 0xc3};
static void (*swap)(void **save, void *to);
static int swap_init(void) {
    union { void *p; void (*f)(void **, void *); } u;
    u.p = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (u.p == MAP_FAILED) return -1;
    memcpy(u.p, swapcode, sizeof swapcode);
    if (mprotect(u.p, 4096, PROT_READ | PROT_EXEC)) return -1;
    swap = u.f;
    return 0;
}
#else
#error "rhea's CPU device needs a stack switch for this processor"
#endif

static _Thread_local Work *starting; /* the work-item whose stack is entered for the first time */

static Work *item(Worker *t, size_t i) { return (Work *)(t->stacks + (i + 1) * t->stacksize - ((sizeof(Work) + 63) & ~(size_t)63)); }

static void fiber_go(Worker *t, void **save, size_t from) { /* continue with the next work-item that is not done */
    size_t i = from;
    Work *w;
    do { if (++i == t->items) i = 0; w = item(t, i); } while (w->done);
    if (&w->sp == save) return;
    starting = w;
    swap(save, w->sp);
}

static void fiber_barrier(Work *w) { fiber_go(w->worker, &w->sp, w->index); }

static void fiber_main(void) {
    Work *w = starting;
    Worker *t = w->worker;
    t->fn(w, t->args);
    w->done = 1;
    if (--t->left) fiber_go(t, &w->sp, w->index);
    else swap(&w->sp, t->sp);
}

static int fiber_group(Worker *t, const Work *g, size_t stacksize) {
    size_t n = (size_t)(g->lsize[0] * g->lsize[1] * g->lsize[2]), i;
    if (t->nstacks < n * stacksize) {
        if (t->stacks) munmap(t->stacks, t->nstacks);
        t->nstacks = n * stacksize;
        t->stacks = mmap(NULL, t->nstacks, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (t->stacks == MAP_FAILED) { t->stacks = NULL; t->nstacks = 0; return CL_OUT_OF_RESOURCES; }
    }
    t->stacksize = stacksize;
    t->items = t->left = n;
    for (i = 0; i < n; i++) {
        Work *w = item(t, i);
        void **sp = (void **)w;
        union { void (*f)(void); void *p; } u;
        *w = *g;
        w->lid[0] = i % g->lsize[0];
        w->lid[1] = i / g->lsize[0] % g->lsize[1];
        w->lid[2] = i / (g->lsize[0] * g->lsize[1]);
        w->barrier = fiber_barrier;
        w->worker = t;
        w->index = i;
        w->done = 0;
        u.f = fiber_main;
        *--sp = NULL;       /* a return address for fiber_main, which never returns */
        *--sp = u.p;
        sp -= 6;            /* the registers */
        memset(sp, 0, 6 * sizeof *sp);
        w->sp = sp;
    }
    starting = item(t, 0);
    swap(&t->sp, starting->sp);
    return CL_SUCCESS;
}

/* ---- work-items in step: 16, or 8 with AVX2 ---- */

enum { SIMD_FULL, SIMD_PART, SIMD_ONE }; /* all lanes; some of them; one */

static int simd_group(Worker *t, Work *g, const struct Simd *s, const struct Simd *part, char *args) { /* part: for the last ones of a row, or NULL if all lanes are always used */
    size_t n0 = g->lsize[0], frame = part && part->frame > s->frame ? part->frame : s->frame, step = (size_t)s->lanes, nv = (n0 + step - 1) / step, rows = (size_t)(g->lsize[1] * g->lsize[2]), frames = s->barriers ? nv * rows : 1, v;
    int at = 0, next = 0;
    if (t->nstacks < frames * frame) {
        if (t->stacks) munmap(t->stacks, t->nstacks);
        t->nstacks = (frames * frame + 4095) & ~(size_t)4095;
        t->stacks = mmap(NULL, t->nstacks, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (t->stacks == MAP_FAILED) { t->stacks = NULL; t->nstacks = 0; return CL_OUT_OF_RESOURCES; }
    }
    do { /* from one barrier to the next */
        for (v = 0; v < nv * rows; v++) {
            size_t i = v % nv, left = n0 - i * step;
            g->lid[0] = i * step;
            g->lid[1] = v / nv % g->lsize[1];
            g->lid[2] = v / nv / g->lsize[1];
            next = (left >= step ? s : part)->fn(g, args, t->stacks + (s->barriers ? v * frame : 0), (uint64_t)at, step == 1 ? 1 : left >= step ? (1u << step) - 1 : (1u << left) - 1);
        }
        at = next;
    } while (at);
    return CL_SUCCESS;
}

static char *globals_make(rh_Module *m) { /* the program-scope constants, aligned */
    size_t n = rh_globals(m, NULL, 0);
    char *p;
    if (posix_memalign((void **)&p, 128, n + 128)) return NULL;
    memset(p, 0, n + 128);
    rh_globals(m, p, (uint64_t)(uintptr_t)p);
    return p;
}

static int simd_code(struct Simd *s) { /* makes its code ready to run */
    union { void *p; int (*fn)(struct Work *, char *, char *, uint64_t, uint32_t); } u;
    if (mprotect(s->code, s->size, PROT_READ | PROT_EXEC)) return -1;
    u.p = s->code;
    s->fn = u.fn;
    return 0;
}
static int simd_room(struct Simd *s, const void *code) {
    s->size = (s->n + 4095) & ~(size_t)4095;
    s->code = mmap(NULL, s->size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (s->code == MAP_FAILED) { s->code = NULL; return -1; }
    memcpy(s->code, code, s->n);
    return 0;
}

static const struct Simd *simd_get(NativeProgram *p, int kernel, int kind) { /* NULL if it cannot be made; one call at a time for each program */
    struct Simd *s = &p->simd[3 * kernel + kind];
    rh_Module *m = p->mod;
    char *globals = p->globals;
    rh_X64 x;
    if (s->fn) return s;
    if (s->lanes) return NULL; /* tried before */
    if (!m->priv) {
        if (!p->full) p->full = mod_again(m);
        if (!p->full || (!p->again && !(p->again = globals_make(p->full)))) return NULL;
        m = p->full;
        globals = p->again;
    }
    s->lanes = kind == SIMD_ONE ? 1 : p->lanes;
    p->head.grown = 1;
    if (rh_emit_x64(m, kernel, s->lanes, kind == SIMD_FULL, p->lanes == 8, (uint64_t)(uintptr_t)globals, &x)) {
        if (getenv("RHEA_DEBUG")) fprintf(stderr, "rhea: kernel %s %s: %s\n", p->mod->kernel[kernel].name, kind == SIMD_ONE ? "becomes C" : "runs without SIMD", x.why);
        return NULL;
    }
    s->n = x.n;
    s->frame = x.frame;
    s->barriers = x.barriers;
    free(s->at); /* of the store, which had no code */
    s->at = x.at;
    s->nat = x.nat;
    s->base = (uint64_t)(uintptr_t)globals;
    if (!simd_room(s, x.code)) simd_code(s);
    free(x.code);
    return s->fn ? s : NULL;
}

/* ---- the pool ---- */

enum { MAXSHARE = 256 };
static struct {
    pthread_mutex_t run, lock;  /* run: held by the queue whose kernel runs */
    pthread_cond_t wake, idle;
    Worker *worker; int nworker; /* worker 0 is the thread of the queue */
    unsigned turn;
    int busy, open;             /* workers at it; whether more may join */
    size_t want;                /* how many more are of use */
    int awake;                  /* workers that look for work without sleeping */
    Launch *l;
    const struct Simd *simd, *part;
    void (*fn)(void *, char *);
    size_t stack, total;
    int nshare;                 /* the groups are cut into so many shares. A worker begins with its own, which is
                                   the same one every time: its cache may still have the data. Then it helps others. */
    struct { atomic_size_t next; size_t end, chunk; char pad[40]; } share[MAXSHARE];
    atomic_int error;
} pool = {.run = PTHREAD_MUTEX_INITIALIZER, .lock = PTHREAD_MUTEX_INITIALIZER, .wake = PTHREAD_COND_INITIALIZER, .idle = PTHREAD_COND_INITIALIZER};

static size_t pool_work(Worker *t) { /* returns how many groups it did */
    Launch *l = pool.l;
    Work w;
    size_t i, end, done = 0;
    int k, n, s;
    memset(&w, 0, sizeof w);
    if (l->localmem > t->nlocal) {
        free(t->local);
        t->nlocal = (l->localmem + 4095) & ~(size_t)4095;
        if (posix_memalign((void **)&t->local, 4096, t->nlocal)) { t->local = NULL; t->nlocal = 0; atomic_store(&pool.error, CL_OUT_OF_RESOURCES); return 0; }
    }
    for (k = 0; k < 3; k++) { w.lsize[k] = l->local[k]; w.ngroups[k] = l->groups[k]; w.offset[k] = l->offset[k]; }
    w.dim = l->dim;
    w.print = (uint64_t)(uintptr_t)l->print;
    w.local = t->local;
    t->fn = pool.fn;
    t->args = l->block;
    for (n = 0, s = (int)(t - pool.worker) % pool.nshare; n < pool.nshare; n++, s = s + 1 == pool.nshare ? 0 : s + 1)
    while (atomic_load_explicit(&pool.share[s].next, memory_order_relaxed) < pool.share[s].end && (i = atomic_fetch_add(&pool.share[s].next, pool.share[s].chunk)) < pool.share[s].end && !atomic_load(&pool.error)) {
        end = pool.share[s].end - i < pool.share[s].chunk ? pool.share[s].end : i + pool.share[s].chunk;
        done += end - i;
        for (; i < end; i++) {
            w.group[0] = i % l->groups[0];
            w.group[1] = i / l->groups[0] % l->groups[1];
            w.group[2] = i / (l->groups[0] * l->groups[1]);
            if (pool.simd) { if ((k = simd_group(t, &w, pool.simd, pool.part, l->block)) != 0) { atomic_store(&pool.error, k); return 0; } }
            else if (!pool.stack) pool.fn(&w, l->block);
            else if ((k = fiber_group(t, &w, pool.stack)) != 0) { atomic_store(&pool.error, k); return 0; }
        }
    }
    return done;
}

enum { SPINNERS = 15 };
static void *pool_main(void *arg) {
    Worker *t = arg;
    unsigned seen = 0;
    int slept = 0;
    pthread_mutex_lock(&pool.lock);
    for (;;) {
        while (pool.turn == seen || !pool.open || !pool.want) {
            uint64_t until;
            seen = pool.turn; /* what is under way needs no more */
            if (!slept && pool.awake < SPINNERS) { /* launches often follow each other closely */
                pool.awake++;
                pthread_mutex_unlock(&pool.lock);
                until = now() + 50000;
                while (*(unsigned volatile *)&pool.turn == seen && now() < until) {}
                pthread_mutex_lock(&pool.lock);
                pool.awake--;
                slept = pool.turn == seen;
            } else { pthread_cond_wait(&pool.wake, &pool.lock); slept = 0; }
        }
        seen = pool.turn;
        slept = 0;
        pool.want--;
        pool.busy++;
        pthread_mutex_unlock(&pool.lock);
        pool_work(t);
        pthread_mutex_lock(&pool.lock);
        if (!--pool.busy) pthread_cond_signal(&pool.idle);
    }
    return NULL;
}

static int pool_start(int n) { /* the caller has pool.run */
    pthread_attr_t a;
    int i;
    if (pool.worker) return 0;
    if (!(pool.worker = calloc((size_t)n, sizeof *pool.worker))) return CL_OUT_OF_HOST_MEMORY;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, (size_t)64 << 20); /* only what is used takes memory */
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    pool.nworker = 1;
    for (i = 1; i < n; i++) if (!pthread_create(&pool.worker[i].thread, &a, pool_main, &pool.worker[i])) pool.nworker++;
    pthread_attr_destroy(&a);
    return 0;
}

static int cpu_run(cl_device_id d, Launch *l) {
    NativeProgram *p = l->native;
    uint64_t start;
    size_t i, others = 0;
    int e, wake;
    pthread_mutex_lock(&pool.run);
    if ((e = pool_start((int)d->units)) != 0) { pthread_mutex_unlock(&pool.run); return e; }
    pool.l = l;
    pool.fn = p->fn[l->index];
    pool.stack = p->stack[l->index];
    pool.simd = pool.part = NULL;
    if (p->simd) {
        size_t n0 = l->local[0], L = (size_t)p->lanes;
        if (n0 > 1 && p->simd[3 * l->index + SIMD_FULL].fn) {
            if (n0 % L) pool.part = simd_get(p, l->index, SIMD_PART);
            pool.simd = n0 < L ? pool.part : simd_get(p, l->index, SIMD_FULL);
        }
        if (!pool.simd || (n0 % L && !pool.part)) pool.simd = simd_get(p, l->index, SIMD_ONE);
    }
    pool.total = l->groups[0] * l->groups[1] * l->groups[2];
    atomic_store(&pool.error, 0);
    i = (size_t)atomic_load(&p->ns[l->index]);
    wake = pool.total > 1 && (!i || i * (double)pool.total > 8000); /* waking the others takes about as long */
    if (wake) {
        size_t n = (size_t)pool.nworker - 1;
        if (n > pool.total - 1) n = pool.total - 1;
        if (i && i * (double)pool.total < 4000.0 * (double)n) n = (size_t)(i * (double)pool.total / 4000); /* each should have something to do */
        others = n;
    }
    pool.nshare = others + 1 < MAXSHARE ? (int)others + 1 : MAXSHARE;
    for (e = 0; e < pool.nshare; e++) {
        size_t from = pool.total * (size_t)e / (size_t)pool.nshare, end = pool.total * (size_t)(e + 1) / (size_t)pool.nshare;
        atomic_store_explicit(&pool.share[e].next, from, memory_order_relaxed);
        pool.share[e].end = end;
        pool.share[e].chunk = (end - from) / 8 + 1;
    }
    if (wake) {
        size_t n = others;
        pthread_mutex_lock(&pool.lock);
        pool.open = 1; /* those who come before the end help */
        pool.want = n;
        pool.turn++;
        n = n > (size_t)pool.awake ? n - (size_t)pool.awake : 0;
        if (n >= (size_t)pool.nworker / 2) pthread_cond_broadcast(&pool.wake); else while (n--) pthread_cond_signal(&pool.wake);
        pthread_mutex_unlock(&pool.lock);
    }
    start = now();
    i = pool_work(&pool.worker[0]);
    if (i) { uint64_t t = (now() - start) / i + 1; atomic_store(&p->ns[l->index], t > 1000000000 ? 1000000000 : (int)t); }
    pthread_mutex_lock(&pool.lock);
    pool.open = 0;
    if (pool.busy) {
        uint64_t until = now() + 50000;
        pthread_mutex_unlock(&pool.lock);
        while (*(int volatile *)&pool.busy && now() < until) {}
        pthread_mutex_lock(&pool.lock);
    }
    while (pool.busy) pthread_cond_wait(&pool.idle, &pool.lock);
    pthread_mutex_unlock(&pool.lock);
    e = atomic_load(&pool.error);
    pthread_mutex_unlock(&pool.run);
    return e;
}

/* ---- programs ---- */

#define F1(X) X(sin) X(cos) X(tan) X(asin) X(acos) X(atan) X(sinh) X(cosh) X(tanh) X(asinh) X(acosh) X(atanh) \
    X(exp) X(exp2) X(exp10) X(expm1) X(log) X(log2) X(log10) X(log1p) X(cbrt) X(erf) X(erfc) X(tgamma) X(lgamma) \
    X(floor) X(ceil) X(trunc) X(rint) X(round) X(sqrt) X(fabs)
#define F2(X) X(pow) X(atan2) X(fmod) X(remainder) X(hypot) X(fmin) X(fmax) X(copysign) X(nextafter) X(fdim)
#define F3(X) X(fma)

static void *cpu_symbol(const char *name) { /* a math function that compiled kernels call */
    union { void *p; float (*f1)(float); double (*d1)(double); float (*f2)(float, float); double (*d2)(double, double); float (*f3)(float, float, float); double (*d3)(double, double, double); } u;
#define DEF1(n) if (!strcmp(name, #n "f")) { u.f1 = n##f; return u.p; } if (!strcmp(name, #n)) { u.d1 = n; return u.p; }
#define DEF2(n) if (!strcmp(name, #n "f")) { u.f2 = n##f; return u.p; } if (!strcmp(name, #n)) { u.d2 = n; return u.p; }
#define DEF3(n) if (!strcmp(name, #n "f")) { u.f3 = n##f; return u.p; } if (!strcmp(name, #n)) { u.d3 = n; return u.p; }
    F1(DEF1) F2(DEF2) F3(DEF3)
    return dlsym(RTLD_DEFAULT, name); /* memcpy and so on */
}

static void cpu_unbuild(cl_device_id d, NativeProgram *p) {
    int i;
    (void)d;
    if (!p) return;
    unload(p->code);
    if (p->simd) for (i = 0; i < 3 * p->mod->nkernel; i++) { if (p->simd[i].code) munmap(p->simd[i].code, p->simd[i].size); free(p->simd[i].at); }
    rh_free(p->full);
    consts_free(&p->head.consts);
    free(p->simd); free(p->globals); free(p->again); free(p->ns);
    free(p->fn); free(p->stack); free(p);
}

static int simd_build(NativeProgram *p, rh_Module *m, int single) { /* 0 if it can do all kernels */
    int i, left = 0;
    p->simd = calloc((size_t)m->nkernel * 3 + 1, sizeof *p->simd);
    p->globals = globals_make(m);
    if (!p->simd || !p->globals || consts_make(&p->head.consts, m)) { free(p->simd); p->simd = NULL; return 1; }
    for (i = 0; i < m->nkernel; i++) {
        if (single) p->simd[3 * i + SIMD_FULL].lanes = p->lanes; /* do not even try */
        if (simd_get(p, i, SIMD_FULL)) m->kernel[i].wave = p->lanes;
        else if (!simd_get(p, i, SIMD_ONE)) left++;
    }
    return left;
}

static NativeProgram *cpu_new(cl_device_id d, rh_Module *m) {
    NativeProgram *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    p->mod = m;
    p->lanes = d->simd;
    p->fn = calloc((size_t)m->nkernel + 1, sizeof *p->fn);
    p->stack = calloc((size_t)m->nkernel + 1, sizeof *p->stack);
    p->ns = calloc((size_t)m->nkernel + 1, sizeof *p->ns);
    if (!p->fn || !p->stack || !p->ns) { cpu_unbuild(d, p); return NULL; }
    return p;
}

/* file: an object file that our C compiler made, malloced; it belongs to the program afterwards */
static int cpu_object(NativeProgram *p, char *file, size_t n, const char **what) {
    union { void *p; void (*init)(void); void (*fn)(void *, char *); } u;
    int i;
    *what = "code";
    if (!file || !(p->code = load_object(file, cpu_symbol, what))) return -1;
    p->nobj = n;
    for (i = 0; i < p->mod->nkernel; i++) {
        char name[512];
        snprintf(name, sizeof name, "k_%s", p->mod->kernel[i].name);
        if (!(u.p = loaded_symbol(p->code, name))) return -1;
        p->fn[i] = u.fn;
    }
    if ((u.p = loaded_symbol(p->code, "k__init")) != NULL) u.init();
    return 0;
}

static int cpu_build(cl_device_id d, rh_Module *m, NativeProgram **out, Text *log) {
    NativeProgram *p = cpu_new(d, m);
    const char *what;
    char *c, *obj, *msg = NULL;
    size_t n = 0;
    int i;
    if (!p) return CL_OUT_OF_HOST_MEMORY;
    if (d->simd && !simd_build(p, m, d->single)) { p->head.grown = 0; *out = p; return CL_SUCCESS; }
    for (i = 0; i < m->nkernel; i++) {
        const rh_Kernel *k = &m->kernel[i];
        if (k->privsize > 32 << 20) { text_f(log, "error: kernel '%s' uses %d bytes of private memory\n", k->name, k->privsize); cpu_unbuild(d, p); return CL_BUILD_PROGRAM_FAILURE; }
        /* the frame, with room for values that the compiler keeps in memory, and for the math functions */
        if (k->barrier) p->stack[i] = ((size_t)k->privsize + (size_t)k->nreg * 16 + 32768 + 4095) & ~(size_t)4095;
    }
    c = rh_emit_c(m);
    { rh_HostOptions o = {0}; o.file = "kernels.c"; o.text = c; o.nowarn = 1; obj = c ? rh_compile_host(&o, &n, NULL, &msg) : NULL; }
    free(c);
    if (!obj && msg) text_f(log, "%s\n", msg);
    free(msg);
    if (cpu_object(p, obj, n, &what)) {
        if (obj && !p->code) text_f(log, "error: there is no %s\n", what);
        text_f(log, "error: the CPU back end failed\n");
        cpu_unbuild(d, p);
        return CL_BUILD_PROGRAM_FAILURE;
    }
    p->head.grown = 0;
    *out = p;
    return CL_SUCCESS;
}

static void cpu_keep(cl_device_id d, NativeProgram *p, Text *t) {
    size_t i, k, nk = (size_t)p->mod->nkernel;
    (void)d;
    put_b(t, p->stack, nk * sizeof *p->stack);
    put_b(t, p->code ? p->code->file : NULL, p->nobj);
    put_n(t, p->simd != NULL);
    if (!p->simd) return;
    consts_put(&p->head.consts, t);
    for (i = 0; i < 3 * nk; i++) {
        const struct Simd *s = &p->simd[i];
        size_t at;
        put_n(t, s->lanes); put_n(t, s->barriers); put_n(t, (int64_t)s->frame);
        put_b(t, s->fn ? s->at : NULL, s->fn ? (size_t)s->nat * sizeof *s->at : 0);
        at = t->n + 8;
        put_b(t, s->code, s->fn ? s->n : 0);
        if (s->fn && !t->bad) for (k = 0; k < (size_t)s->nat; k++) move_by(t->p + at, (size_t)s->at[k], 0 - s->base);
    }
}

static int cpu_load(cl_device_id d, rh_Module *m, In *in, NativeProgram **out) {
    NativeProgram *p = cpu_new(d, m);
    size_t i, k, n, nk = (size_t)m->nkernel;
    const char *what;
    char *obj;
    if (!p) return CL_OUT_OF_HOST_MEMORY;
    free(p->stack);
    p->stack = get_all(in, nk * sizeof *p->stack);
    obj = get_b(in, &n);
    if (in->bad || !n) free(obj); else if (cpu_object(p, obj, n, &what)) in->bad = 1;
    if (get_i(in, 1) && !consts_get(&p->head.consts, in)) {
        p->simd = calloc(nk * 3 + 1, sizeof *p->simd);
        if (!p->simd || posix_memalign((void **)&p->globals, 128, p->head.consts.n + 128)) { p->globals = NULL; in->bad = 1; }
        else { memset(p->globals, 0, p->head.consts.n + 128); consts_write(&p->head.consts, p->globals, (uint64_t)(uintptr_t)p->globals); }
        for (i = 0; i < 3 * nk && !in->bad; i++) {
            struct Simd *s = &p->simd[i];
            const char *code;
            s->lanes = get_i(in, 16); s->barriers = get_i(in, INT32_MAX); s->frame = (size_t)get_n(in);
            s->at = get_b(in, &n);
            s->nat = (int)(n / sizeof *s->at);
            s->n = (size_t)get_n(in);
            s->base = (uint64_t)(uintptr_t)p->globals;
            if (!(code = get(in, s->n)) || !s->n) continue;
            for (k = 0; k < (size_t)s->nat; k++) if (s->n < 8 || s->at[k] < 0 || (size_t)s->at[k] > s->n - 8) { in->bad = 1; break; }
            if (in->bad || simd_room(s, code)) { in->bad = 1; break; }
            for (k = 0; k < (size_t)s->nat; k++) move_by(s->code, (size_t)s->at[k], s->base);
            if (simd_code(s)) in->bad = 1;
        }
    }
    if (in->bad) { cpu_unbuild(d, p); return CL_BUILD_PROGRAM_FAILURE; }
    *out = p;
    return CL_SUCCESS;
}

static size_t cpu_maxgroup(cl_device_id d, NativeProgram *p, int k) {
    size_t n = d->maxgroup;
    if (p->simd && (p->simd[3 * k + SIMD_FULL].fn || p->simd[3 * k + SIMD_ONE].fn)) return n;
    if (p->stack[k] && n > ((size_t)1 << 30) / p->stack[k]) n = ((size_t)1 << 30) / p->stack[k];
    return n ? n : 1;
}

/* ---- memory: the host's ---- */

#define PTR(a) ((char *)(uintptr_t)(a))
static int cpu_alloc(cl_device_id d, size_t n, uint64_t *a) { (void)d; (void)n; *a = 0; return CL_MEM_OBJECT_ALLOCATION_FAILURE; } /* never used */
static void cpu_free(cl_device_id d, uint64_t a) { (void)d; (void)a; }
static int cpu_write(cl_device_id d, uint64_t dst, const void *src, size_t n) { (void)d; memmove(PTR(dst), src, n); return CL_SUCCESS; }
static int cpu_read(cl_device_id d, void *dst, uint64_t src, size_t n) { (void)d; memmove(dst, PTR(src), n); return CL_SUCCESS; }
static int cpu_copy(cl_device_id d, uint64_t dst, uint64_t src, size_t n) { (void)d; memmove(PTR(dst), PTR(src), n); return CL_SUCCESS; }
static int cpu_fill(cl_device_id d, uint64_t dst, const void *pat, size_t ps, size_t n) {
    size_t done = ps < n ? ps : n;
    (void)d;
    memcpy(PTR(dst), pat, done);
    while (done < n) { size_t k = done < n - done ? done : n - done; memcpy(PTR(dst) + done, PTR(dst), k); done += k; }
    return CL_SUCCESS;
}

static int cpu_quick(Launch *l) { /* what our own code can do has its private memory elsewhere */
    const NativeProgram *p = l->native;
    return p->simd && l->local[0] > 1 && l->local[0] % (size_t)p->lanes == 0 && p->simd[3 * l->index + SIMD_FULL].fn != NULL;
}

static const DevOps cpu_ops = {cpu_build, cpu_unbuild, cpu_alloc, cpu_free, cpu_write, cpu_read, cpu_copy, cpu_fill, cpu_run, NULL, cpu_maxgroup, NULL, cpu_quick, cpu_keep, cpu_load};

static unsigned long sysnum(const char *path, unsigned long other) { /* the number in a file, with K or M after it */
    FILE *f = fopen(path, "r");
    unsigned long v = 0;
    char u = 0;
    if (!f) return other;
    if (fscanf(f, "%lu%c", &v, &u) < 1) v = other;
    fclose(f);
    return u == 'K' ? v << 10 : u == 'M' ? v << 20 : v;
}

static int cpu_probe(cl_device_id d) {
    cpu_set_t set;
    char line[8192];
    const char *want = getenv("RHEA_CPU_THREADS");
    int n = 0, seen = 0;
    FILE *f;
    if (swap_init()) return 0;
    CPU_ZERO(&set);
    if (!sched_getaffinity(0, sizeof set, &set)) n = CPU_COUNT(&set);
    if (n < 1) n = (int)sysconf(_SC_NPROCESSORS_ONLN);
    if (want && atoi(want) > 0 && atoi(want) <= 1024) n = atoi(want);
    d->units = n > 0 ? (cl_uint)n : 1;
    d->host = 1;
    d->ops = &cpu_ops;
    d->type = CL_DEVICE_TYPE_CPU;
    strcpy(d->name, "CPU");
    strcpy(d->vendor, "unknown");
    strcpy(d->driver, "0.1.0");
    if ((f = fopen("/proc/cpuinfo", "r")) != NULL) {
        while (fgets(line, sizeof line, f)) {
            char *v = strchr(line, ':');
            if (!v || !v[1]) continue;
            v += 2;
            v[strcspn(v, "\n")] = 0;
            if (!strncmp(line, "model name", 10)) { snprintf(d->name, sizeof d->name, "%.200s", v); }
            if (!strncmp(line, "flags", 5)) { /* what emit_x64.c uses */
                static const char *const both[] = {"avx2", "fma", "bmi1", "bmi2", "abm"}, *const more[] = {"avx512f", "avx512dq", "avx512bw", "avx512vl", "avx512_vpopcntdq"};
                const char *off = getenv("RHEA_SIMD");
                size_t i;
                d->simd = 16;
                for (i = 0; i < sizeof more / sizeof *more; i++) if (!strstr(v, more[i])) d->simd = 8;
                if (off && strstr(off, "avx2")) d->simd = 8;
                for (i = 0; i < sizeof both / sizeof *both; i++) if (!strstr(v, both[i])) d->simd = 0;
                if (off && *off == '0') d->simd = 0;
                d->single = off && strchr(off, '1'); /* "1", "avx2,1" */
                seen = 1;
                break;
            }
            if (!strncmp(line, "vendor_id", 9)) { snprintf(d->vendor, sizeof d->vendor, "%.60s", v); d->vendor_id = !strcmp(v, "AuthenticAMD") ? 0x1022 : !strcmp(v, "GenuineIntel") ? 0x8086 : 0; }
        }
        fclose(f);
    }
    if (!seen) d->simd = 0;
    d->flatom = RH_FA_ADD32 | RH_FA_ADD64 | RH_FA_MINMAX32 | RH_FA_MINMAX64;
    d->mhz = (cl_uint)(sysnum("/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_max_freq", 0) / 1000);
    d->cachesize = sysnum("/sys/devices/system/cpu/cpu0/cache/index3/size", 1 << 20);
    d->cacheline = (cl_uint)sysnum("/sys/devices/system/cpu/cpu0/cache/index0/coherency_line_size", 64);
    d->svm = 1;
    d->maxgroup = d->maxitem[0] = d->maxitem[1] = d->maxitem[2] = RH_GROUP_CPU;
    d->memsize = (cl_ulong)sysconf(_SC_PHYS_PAGES) * (cl_ulong)sysconf(_SC_PAGESIZE);
    d->maxalloc = d->memsize / 4;
    d->localsize = 1 << 20;
    d->localtype = CL_GLOBAL;
    return 1;
}
