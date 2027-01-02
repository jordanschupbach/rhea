/* NVIDIA GPUs as devices, through the driver's own library: libcuda compiles
   our PTX and runs it. It is loaded at run time, so that rhea also works on
   machines without it, and needs nothing of the CUDA toolkit. */
#include <dlfcn.h>
#include <stddef.h>

typedef unsigned long long CUptr;
typedef struct CUctx *CUctx;
typedef struct CUmod *CUmod;
typedef struct CUfn *CUfn;
typedef struct CUstr *CUstr;

/* name, name in the library, parameters */
#define CUDA(X) \
    X(cuInit, "cuInit", (unsigned)) \
    X(cuDriverGetVersion, "cuDriverGetVersion", (int *)) \
    X(cuDeviceGetCount, "cuDeviceGetCount", (int *)) \
    X(cuDeviceGet, "cuDeviceGet", (int *, int)) \
    X(cuDeviceGetName, "cuDeviceGetName", (char *, int, int)) \
    X(cuDeviceTotalMem, "cuDeviceTotalMem_v2", (size_t *, int)) \
    X(cuDeviceGetAttribute, "cuDeviceGetAttribute", (int *, int, int)) \
    X(cuDevicePrimaryCtxRetain, "cuDevicePrimaryCtxRetain", (CUctx *, int)) \
    X(cuCtxSetCurrent, "cuCtxSetCurrent", (CUctx)) \
    X(cuModuleLoadDataEx, "cuModuleLoadDataEx", (CUmod *, const void *, unsigned, int *, void **)) \
    X(cuModuleUnload, "cuModuleUnload", (CUmod)) \
    X(cuModuleGetFunction, "cuModuleGetFunction", (CUfn *, CUmod, const char *)) \
    X(cuFuncGetAttribute, "cuFuncGetAttribute", (int *, int, CUfn)) \
    X(cuMemAlloc, "cuMemAlloc_v2", (CUptr *, size_t)) \
    X(cuMemFree, "cuMemFree_v2", (CUptr)) \
    X(cuMemAllocManaged, "cuMemAllocManaged", (CUptr *, size_t, unsigned)) \
    X(cuMemcpyHtoD, "cuMemcpyHtoD_v2", (CUptr, const void *, size_t)) \
    X(cuMemcpyDtoH, "cuMemcpyDtoH_v2", (void *, CUptr, size_t)) \
    X(cuMemcpyDtoD, "cuMemcpyDtoD_v2", (CUptr, CUptr, size_t)) \
    X(cuMemsetD8, "cuMemsetD8_v2", (CUptr, unsigned char, size_t)) \
    X(cuMemsetD16, "cuMemsetD16_v2", (CUptr, unsigned short, size_t)) \
    X(cuMemsetD32, "cuMemsetD32_v2", (CUptr, unsigned, size_t)) \
    X(cuStreamCreate, "cuStreamCreate", (CUstr *, unsigned)) \
    X(cuStreamSynchronize, "cuStreamSynchronize", (CUstr)) \
    X(cuLaunchKernel, "cuLaunchKernel", (CUfn, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, CUstr, void **, void **))
#define X(name, sym, params) static int (*name) params;
CUDA(X)
#undef X

enum { CUDA_OOM = 2 };
enum { AT_THREADS = 1, AT_BLOCK = 2, AT_GRID = 5, AT_SHARED = 8, AT_CLOCK = 13, AT_UNITS = 16, AT_INTEGRATED = 18, AT_ECC = 32, AT_L2 = 38, AT_CC_MAJOR = 75, AT_CC_MINOR = 76 };

typedef struct {
    CUctx ctx;
    int grid[3];
    pthread_mutex_t lock;
    CUstr *idle; int nidle;     /* streams: each kernel that runs has one of its own */
} Gpu;
#define GPU(d) ((Gpu *)(d)->priv)

typedef struct { NativeProgram base; CUmod mod; CUfn *fn; char *ptx; } GpuProgram;

static int cuda_error(int e) { return !e ? CL_SUCCESS : e == CUDA_OOM ? CL_MEM_OBJECT_ALLOCATION_FAILURE : CL_OUT_OF_RESOURCES; }
#define ON(d) do { int e_ = cuCtxSetCurrent(GPU(d)->ctx); if (e_) return cuda_error(e_); } while (0)

static int cuda_alloc(cl_device_id d, size_t n, uint64_t *addr) { CUptr p = 0; int e; ON(d); e = cuMemAlloc(&p, n); *addr = p; return cuda_error(e); }
static int cuda_shared(cl_device_id d, size_t n, uint64_t *addr) { CUptr p = 0; int e; ON(d); e = cuMemAllocManaged(&p, n, 1 /* for all contexts */); *addr = p; return cuda_error(e); }
static void cuda_free(cl_device_id d, uint64_t addr) { if (!cuCtxSetCurrent(GPU(d)->ctx)) cuMemFree(addr); }
static int cuda_write(cl_device_id d, uint64_t dst, const void *src, size_t n) { if (dst == (uintptr_t)src) return CL_SUCCESS; /* shared */ ON(d); return cuda_error(cuMemcpyHtoD(dst, src, n)); }
static int cuda_read(cl_device_id d, void *dst, uint64_t src, size_t n) { if (src == (uintptr_t)dst) return CL_SUCCESS; ON(d); return cuda_error(cuMemcpyDtoH(dst, src, n)); }
static int cuda_copy(cl_device_id d, uint64_t dst, uint64_t src, size_t n) { ON(d); return cuda_error(cuMemcpyDtoD(dst, src, n)); }
static int cuda_fill(cl_device_id d, uint64_t dst, const void *pat, size_t ps, size_t n) {
    size_t done = ps;
    unsigned char b; unsigned short s; unsigned u;
    int e;
    ON(d);
    switch (ps) {
    case 1: memcpy(&b, pat, 1); return cuda_error(cuMemsetD8(dst, b, n));
    case 2: memcpy(&s, pat, 2); return cuda_error(cuMemsetD16(dst, s, n / 2));
    case 4: memcpy(&u, pat, 4); return cuda_error(cuMemsetD32(dst, u, n / 4));
    }
    e = cuMemcpyHtoD(dst, pat, ps);
    while (!e && done < n) { size_t k = done < n - done ? done : n - done; e = cuMemcpyDtoD(dst + done, dst, k); done += k; }
    return cuda_error(e);
}

static void cuda_unbuild(cl_device_id d, NativeProgram *n) {
    GpuProgram *p = (GpuProgram *)n;
    if (!p) return;
    if (p->mod && !cuCtxSetCurrent(GPU(d)->ctx)) cuModuleUnload(p->mod);
    free(p->fn); free(p->ptx);
    free(p);
}

static int cuda_ptx(cl_device_id d, rh_Module *m, char *ptx, NativeProgram **out, Text *log) { /* ptx: malloced; it belongs to the program afterwards */
    GpuProgram *p;
    int opt[2] = {5, 6}, e, i; /* the buffer for errors and its size */
    void *val[2];
    char err[4096] = "";
    if ((e = cuCtxSetCurrent(GPU(d)->ctx)) != 0) { free(ptx); return cuda_error(e); }
    if (!(p = calloc(1, sizeof *p))) { free(ptx); return CL_OUT_OF_HOST_MEMORY; }
    p->ptx = ptx;
    p->fn = calloc((size_t)m->nkernel + 1, sizeof *p->fn);
    if (!p->fn || !ptx) { cuda_unbuild(d, &p->base); return CL_OUT_OF_HOST_MEMORY; }
    val[0] = err;
    val[1] = (void *)(uintptr_t)(sizeof err - 1);
    e = cuModuleLoadDataEx(&p->mod, ptx, 2, opt, val);
    if (e) p->mod = NULL;
    for (i = 0; i < m->nkernel && !e; i++) {
        char name[512];
        snprintf(name, sizeof name, "k%d", i);
        e = cuModuleGetFunction(&p->fn[i], p->mod, name);
    }
    if (e) { text_f(log, "error: the driver rejected the code (error %d)\n%s\n", e, err); cuda_unbuild(d, &p->base); return CL_BUILD_PROGRAM_FAILURE; }
    *out = &p->base;
    return CL_SUCCESS;
}
static int cuda_build(cl_device_id d, rh_Module *m, NativeProgram **out, Text *log) { return cuda_ptx(d, m, rh_emit_ptx(m, d->sm), out, log); }
static void cuda_keep(cl_device_id d, NativeProgram *p, Text *t) { (void)d; put_s(t, ((GpuProgram *)p)->ptx); } /* the driver has a cache of its own for what it makes of this */
static int cuda_found(cl_device_id d, rh_Module *m, In *in, NativeProgram **out) {
    Text log = {0};
    const char *ptx = get_s(in);
    int e = ptx ? cuda_ptx(d, m, strdup(ptx), out, &log) : CL_BUILD_PROGRAM_FAILURE;
    free(log.p);
    return e;
}

static size_t cuda_maxgroup(cl_device_id d, NativeProgram *n, int k) {
    int v = 0;
    if (cuCtxSetCurrent(GPU(d)->ctx) || cuFuncGetAttribute(&v, 0, ((GpuProgram *)n)->fn[k]) || v < 1) return d->maxgroup;
    return (size_t)v < d->maxgroup ? (size_t)v : d->maxgroup;
}

static int cuda_run(cl_device_id d, Launch *l) {
    Gpu *g = GPU(d);
    CUstr s = NULL;
    CUptr print = 0;
    void *args[1];
    char *block;
    rh_Part part;
    size_t y, z;
    int e = 0;
    ON(d);
    if (l->groups[0] > (size_t)g->grid[0] || (l->groups[1] | l->groups[2]) >> 32) return CL_OUT_OF_RESOURCES;
    pthread_mutex_lock(&g->lock);
    if (g->nidle) s = g->idle[--g->nidle];
    pthread_mutex_unlock(&g->lock);
    if (!s && (e = cuStreamCreate(&s, 0)) != 0) return cuda_error(e);
    if (l->print) {
        uint64_t a;
        e = cuMemAlloc(&print, l->printsize);
        if (!e) e = cuMemcpyHtoD(print, l->print, 8);
        a = print;
        memcpy(l->block + l->k->argsize + offsetof(rh_Hidden, printf_buf), &a, 8);
    }
    if (!(args[0] = block = malloc(l->blocksize + sizeof part)) && !e) e = 2; /* out of memory */
    if (!e) memcpy(block, l->block, l->blocksize);
    part.groups[0] = (uint32_t)l->groups[1]; part.groups[1] = (uint32_t)l->groups[2];
    for (z = 0; !e && z < l->groups[2]; z += (size_t)g->grid[2]) for (y = 0; !e && y < l->groups[1]; y += (size_t)g->grid[1]) {
        size_t ny = l->groups[1] - y, nz = l->groups[2] - z;
        part.base[0] = (uint32_t)y; part.base[1] = (uint32_t)z;
        memcpy(block + l->blocksize, &part, sizeof part);
        e = cuLaunchKernel(((GpuProgram *)l->native)->fn[l->index], (unsigned)l->groups[0], (unsigned)(ny < (size_t)g->grid[1] ? ny : (size_t)g->grid[1]), (unsigned)(nz < (size_t)g->grid[2] ? nz : (size_t)g->grid[2]),
                           (unsigned)l->local[0], (unsigned)l->local[1], (unsigned)l->local[2], (unsigned)l->localmem, s, args, NULL);
    }
    free(block);
    if (!e) e = cuStreamSynchronize(s);
    if (print) {
        uint32_t used = 0;
        if (!e) e = cuMemcpyDtoH(&used, print, 4);
        if (used > l->printsize) used = (uint32_t)l->printsize;
        if (!e) e = cuMemcpyDtoH(l->print, print, used);
        cuMemFree(print);
    }
    pthread_mutex_lock(&g->lock);
    { CUstr *v = realloc(g->idle, (size_t)(g->nidle + 1) * sizeof *v); if (v) { g->idle = v; v[g->nidle++] = s; } }
    pthread_mutex_unlock(&g->lock);
    if (e && getenv("RHEA_DEBUG")) fprintf(stderr, "rhea: kernel %s: error %d from CUDA\n", l->k->name, e);
    return e ? CL_OUT_OF_RESOURCES : CL_SUCCESS;
}

static const DevOps cuda_ops = {cuda_build, cuda_unbuild, cuda_alloc, cuda_free, cuda_write, cuda_read, cuda_copy, cuda_fill, cuda_run, NULL, cuda_maxgroup, cuda_shared, NULL, cuda_keep, cuda_found};

static int cuda_load(void) {
    void *h = dlopen("libcuda.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!h) h = dlopen("/run/opengl-driver/lib/libcuda.so.1", RTLD_NOW | RTLD_LOCAL); /* NixOS */
    if (!h) return -1;
#define X(name, sym, params) { union { void *p; int (*f) params; } u; if (!(u.p = dlsym(h, sym))) { dlclose(h); return -1; } name = u.f; }
    CUDA(X)
#undef X
    return 0;
}

static int cuda_probe(cl_device_id *out, int max) {
    int n = 0, i, k, found = 0, v = 0;
    if (cuda_load() || cuInit(0) || cuDeviceGetCount(&n)) return 0;
    cuDriverGetVersion(&v);
    for (i = 0; i < n && found < max; i++) {
        cl_device_id d = calloc(1, sizeof *d);
        Gpu *g = calloc(1, sizeof *g);
        int dev, a[80] = {0};
        size_t mem = 0;
        static const int want[] = {AT_THREADS, AT_BLOCK, AT_BLOCK + 1, AT_BLOCK + 2, AT_GRID, AT_GRID + 1, AT_GRID + 2, AT_SHARED, AT_CLOCK, AT_UNITS, AT_INTEGRATED, AT_ECC, AT_L2, AT_CC_MAJOR, AT_CC_MINOR};
        if (!d || !g || cuDeviceGet(&dev, i) || cuDeviceTotalMem(&mem, dev) || cuDevicePrimaryCtxRetain(&g->ctx, dev)) { free(d); free(g); continue; }
        for (k = 0; k < (int)(sizeof want / sizeof *want); k++) cuDeviceGetAttribute(&a[want[k]], want[k], dev);
        pthread_mutex_init(&g->lock, NULL);
        d->priv = g;
        d->ops = &cuda_ops;
        d->type = CL_DEVICE_TYPE_GPU;
        strcpy(d->name, "NVIDIA GPU");
        cuDeviceGetName(d->name, (int)sizeof d->name, dev);
        strcpy(d->vendor, "NVIDIA Corporation");
        d->vendor_id = 0x10de;
        snprintf(d->driver, sizeof d->driver, "CUDA %d.%d", v / 1000, v % 1000 / 10);
        d->sm = a[AT_CC_MAJOR] * 10 + a[AT_CC_MINOR];
        d->units = (cl_uint)a[AT_UNITS];
        d->mhz = (cl_uint)(a[AT_CLOCK] / 1000);
        d->svm = 1;
        d->maxgroup = a[AT_THREADS] < RH_GROUP_GPU ? (size_t)a[AT_THREADS] : RH_GROUP_GPU;
        for (k = 0; k < 3; k++) { d->maxitem[k] = (size_t)a[AT_BLOCK + k]; g->grid[k] = a[AT_GRID + k]; }
        d->memsize = mem;
        d->maxalloc = mem / 2;
        d->localsize = (cl_ulong)a[AT_SHARED];
        d->localtype = CL_LOCAL;
        d->cachesize = (cl_ulong)a[AT_L2];
        d->cacheline = 128;
        d->wave = 32;
        d->subgroups = 1;
        d->flatom = RH_FA_ADD32 | RH_FA_ADD64;
        d->ecc = a[AT_ECC];
        d->unified = a[AT_INTEGRATED];
        out[found++] = d;
    }
    return found;
}
