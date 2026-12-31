/* The CPU as a device. Kernels go through revise into machine code in memory,
   and a pool of threads runs the work-groups. */
#include "rcc.h"
#include <math.h>
#include <sched.h>

struct NativeProgram {
    RCC_State *rcc;
    void (**fn)(void *, char *);
    size_t *stack;          /* for one work-item of each kernel with barriers, otherwise 0 */
    rh_Module *mod;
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

/* ---- the pool ---- */

static struct {
    pthread_mutex_t run, lock;  /* run: held by the queue whose kernel runs */
    pthread_cond_t wake, idle;
    Worker *worker; int nworker; /* worker 0 is the thread of the queue */
    unsigned turn;
    int busy;
    Launch *l;
    void (*fn)(void *, char *);
    size_t stack, total, chunk;
    atomic_size_t next;
    atomic_int error;
} pool = {.run = PTHREAD_MUTEX_INITIALIZER, .lock = PTHREAD_MUTEX_INITIALIZER, .wake = PTHREAD_COND_INITIALIZER, .idle = PTHREAD_COND_INITIALIZER};

static void pool_work(Worker *t) {
    Launch *l = pool.l;
    Work w;
    size_t i, end;
    int k;
    memset(&w, 0, sizeof w);
    if (l->localmem > t->nlocal) {
        free(t->local);
        t->nlocal = (l->localmem + 4095) & ~(size_t)4095;
        if (posix_memalign((void **)&t->local, 4096, t->nlocal)) { t->local = NULL; t->nlocal = 0; atomic_store(&pool.error, CL_OUT_OF_RESOURCES); return; }
    }
    for (k = 0; k < 3; k++) { w.lsize[k] = l->local[k]; w.ngroups[k] = l->groups[k]; w.offset[k] = l->offset[k]; }
    w.dim = l->dim;
    w.print = (uint64_t)(uintptr_t)l->print;
    w.local = t->local;
    t->fn = pool.fn;
    t->args = l->block;
    while ((i = atomic_fetch_add(&pool.next, pool.chunk)) < pool.total && !atomic_load(&pool.error)) {
        end = pool.total - i < pool.chunk ? pool.total : i + pool.chunk;
        for (; i < end; i++) {
            w.group[0] = i % l->groups[0];
            w.group[1] = i / l->groups[0] % l->groups[1];
            w.group[2] = i / (l->groups[0] * l->groups[1]);
            if (!pool.stack) pool.fn(&w, l->block);
            else if ((k = fiber_group(t, &w, pool.stack)) != 0) { atomic_store(&pool.error, k); return; }
        }
    }
}

static void *pool_main(void *arg) {
    Worker *t = arg;
    unsigned seen = 0;
    pthread_mutex_lock(&pool.lock);
    for (;;) {
        while (pool.turn == seen) pthread_cond_wait(&pool.wake, &pool.lock);
        seen = pool.turn;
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
    int e;
    pthread_mutex_lock(&pool.run);
    if ((e = pool_start((int)d->units)) != 0) { pthread_mutex_unlock(&pool.run); return e; }
    pool.l = l;
    pool.fn = p->fn[l->index];
    pool.stack = p->stack[l->index];
    pool.total = l->groups[0] * l->groups[1] * l->groups[2];
    pool.chunk = pool.total / (d->units * 16) + 1;
    atomic_store(&pool.next, 0);
    atomic_store(&pool.error, 0);
    if (pool.total > 1) {
        pthread_mutex_lock(&pool.lock);
        pool.busy = pool.nworker - 1;
        pool.turn++;
        pthread_cond_broadcast(&pool.wake);
        pthread_mutex_unlock(&pool.lock);
    }
    pool_work(&pool.worker[0]);
    pthread_mutex_lock(&pool.lock);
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

static void cpu_symbols(RCC_State *S) {
    union { void *p; float (*f1)(float); double (*d1)(double); float (*f2)(float, float); double (*d2)(double, double); float (*f3)(float, float, float); double (*d3)(double, double, double); } u;
#define DEF1(n) u.f1 = n##f; RCC_define_symbol(S, #n "f", u.p); u.d1 = n; RCC_define_symbol(S, #n, u.p);
#define DEF2(n) u.f2 = n##f; RCC_define_symbol(S, #n "f", u.p); u.d2 = n; RCC_define_symbol(S, #n, u.p);
#define DEF3(n) u.f3 = n##f; RCC_define_symbol(S, #n "f", u.p); u.d3 = n; RCC_define_symbol(S, #n, u.p);
    F1(DEF1) F2(DEF2) F3(DEF3)
}

static void cpu_diag(void *user, const char *msg) { text_f(user, "%s\n", msg); }

static void cpu_unbuild(cl_device_id d, NativeProgram *p) {
    (void)d;
    if (!p) return;
    if (p->rcc) RCC_delete(p->rcc);
    free(p->fn); free(p->stack); free(p);
}

static int cpu_build(cl_device_id d, rh_Module *m, NativeProgram **out, Text *log) {
    NativeProgram *p = calloc(1, sizeof *p);
    union { void *p; void (*init)(void); void (*fn)(void *, char *); } u;
    char *c;
    int i, bad;
    if (!p) return CL_OUT_OF_HOST_MEMORY;
    p->mod = m;
    p->fn = calloc((size_t)m->nkernel + 1, sizeof *p->fn);
    p->stack = calloc((size_t)m->nkernel + 1, sizeof *p->stack);
    p->rcc = RCC_new();
    if (!p->fn || !p->stack || !p->rcc) { cpu_unbuild(d, p); return CL_OUT_OF_HOST_MEMORY; }
    for (i = 0; i < m->nkernel; i++) {
        const rh_Kernel *k = &m->kernel[i];
        if (k->privsize > 32 << 20) { text_f(log, "error: kernel '%s' uses %d bytes of private memory\n", k->name, k->privsize); cpu_unbuild(d, p); return CL_BUILD_PROGRAM_FAILURE; }
        /* the frame, with room for values that the compiler keeps in memory, and for the math functions */
        if (k->barrier) p->stack[i] = ((size_t)k->privsize + (size_t)k->nreg * 16 + 32768 + 4095) & ~(size_t)4095;
    }
    RCC_set_diag(p->rcc, cpu_diag, log);
    RCC_option(p->rcc, "-O2");
    RCC_option(p->rcc, "-nostdinc");
    RCC_option(p->rcc, "-nostdlib");
    cpu_symbols(p->rcc);
    c = rh_emit_c(m);
    bad = !c || RCC_compile_string(p->rcc, "kernels.c", c) || RCC_relocate(p->rcc);
    free(c);
    for (i = 0; i < m->nkernel && !bad; i++) {
        char name[512];
        snprintf(name, sizeof name, "k_%s", m->kernel[i].name);
        if (!(u.p = RCC_symbol(p->rcc, name))) bad = 1; else p->fn[i] = u.fn;
    }
    if (!bad && (u.p = RCC_symbol(p->rcc, "k__init")) != NULL) u.init();
    if (bad) { text_f(log, "error: the CPU back end failed\n"); cpu_unbuild(d, p); return CL_BUILD_PROGRAM_FAILURE; }
    *out = p;
    return CL_SUCCESS;
}

static size_t cpu_maxgroup(cl_device_id d, NativeProgram *p, int k) {
    size_t n = d->maxgroup;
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

static const DevOps cpu_ops = {cpu_build, cpu_unbuild, cpu_alloc, cpu_free, cpu_write, cpu_read, cpu_copy, cpu_fill, cpu_run, cpu_maxgroup};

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
    char line[512];
    const char *want = getenv("RHEA_CPU_THREADS");
    int n = 0;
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
            if (!strncmp(line, "model name", 10)) { snprintf(d->name, sizeof d->name, "%.200s", v); break; }
            if (!strncmp(line, "vendor_id", 9)) { snprintf(d->vendor, sizeof d->vendor, "%.60s", v); d->vendor_id = !strcmp(v, "AuthenticAMD") ? 0x1022 : !strcmp(v, "GenuineIntel") ? 0x8086 : 0; }
        }
        fclose(f);
    }
    d->mhz = (cl_uint)(sysnum("/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_max_freq", 0) / 1000);
    d->cachesize = sysnum("/sys/devices/system/cpu/cpu0/cache/index3/size", 1 << 20);
    d->cacheline = (cl_uint)sysnum("/sys/devices/system/cpu/cpu0/cache/index0/coherency_line_size", 64);
    d->maxgroup = d->maxitem[0] = d->maxitem[1] = d->maxitem[2] = 4096;
    d->memsize = (cl_ulong)sysconf(_SC_PHYS_PAGES) * (cl_ulong)sysconf(_SC_PAGESIZE);
    d->maxalloc = d->memsize / 2;
    d->localsize = 1 << 20;
    d->localtype = CL_GLOBAL;
    return 1;
}
