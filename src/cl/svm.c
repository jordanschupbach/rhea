/* Shared virtual memory: pointers that mean the same to the program and to kernels.
   The contents move between the host and the device as those of any buffer do (this is
   called coarse-grained); what is special is the address: memory of the program is
   mapped where the GPU has its own. NVIDIA's addresses allow that, those of AMD do not.
   CUDA has memory that is made for it. */
#include <sys/mman.h>
#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif

typedef struct Shared { struct Shared *next; char *base; size_t size; cl_mem mem; cl_map_flags mapped; } Shared; /* mapped: how the program has it now */
static pthread_mutex_t shared_lock = PTHREAD_MUTEX_INITIALIZER;

/* The memory that p points into, or NULL; the caller gets a reference. */
static cl_mem svm_find(cl_context c, const void *p, size_t *off) {
    Shared *s;
    cl_mem m = NULL;
    pthread_mutex_lock(&shared_lock);
    for (s = c->shared; s; s = s->next) if ((const char *)p >= s->base && (const char *)p < s->base + s->size) { m = s->mem; *off = (size_t)((const char *)p - s->base); rhea_clRetainMemObject(m); break; }
    pthread_mutex_unlock(&shared_lock);
    return m;
}

static char *svm_map(cl_device_id d, size_t size) { /* memory of the device, and of the host at the same address */
    uint64_t bad[16];
    int n = 0;
    char *p = NULL;
    while (!p && n < 16) {
        uint64_t a = 0;
        void *want, *got;
        if (d->ops->alloc(d, size, &a)) break;
        want = (void *)(uintptr_t)a;
        got = a % 4096 ? MAP_FAILED : mmap(want, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
        if (got == want) { p = got; break; }
        if (got != MAP_FAILED) munmap(got, size);
        bad[n++] = a; /* the program has something there; another place */
    }
    while (n) d->ops->free(d, bad[--n]);
    return p;
}

API(void *, clSVMAlloc, (cl_context c, cl_svm_mem_flags f, size_t size, cl_uint align)) {
    cl_device_id gpu = NULL;
    cl_uint i;
    int fits = 0;
    cl_mem m;
    Shared *s;
    if (!ISOBJ(c, MAGIC_CTX) || !size || align & (align - 1) || align > 128) return NULL;
    if (f & ~(cl_svm_mem_flags)(CL_MEM_READ_WRITE | CL_MEM_WRITE_ONLY | CL_MEM_READ_ONLY) || mem_flags(f)) return NULL; /* not fine-grained */
    for (i = 0; i < c->ndev; i++) {
        cl_device_id d = c->dev[i];
        if (!d->svm) continue;
        fits |= size <= d->maxalloc;
        if (!d->host && !gpu) gpu = d;
    }
    if (!fits || !(s = calloc(1, sizeof *s))) return NULL;
    if (!(m = obj_new(sizeof *m, MAGIC_MEM))) { free(s); return NULL; }
    pthread_mutex_init(&m->lock, NULL);
    m->flags = f ? f : CL_MEM_READ_WRITE;
    m->size = (size + 4095) & ~(size_t)4095;
    if (gpu) {
        m->size = (size + 0x1fffff) & ~(size_t)0x1fffff; /* small pieces of CUDA share pages */
        if (gpu->ops->shared) { uint64_t a = 0; if (!gpu->ops->shared(gpu, m->size, &a)) { m->host = (char *)(uintptr_t)a; m->on[gpu->index].addr = a; } }
        else if ((m->host = svm_map(gpu, m->size)) != NULL) { m->mapped = 1; m->on[gpu->index].addr = (uint64_t)(uintptr_t)m->host; }
    } else if (!mem_hostalloc(m)) memset(m->host, 0, m->size < 4096 ? m->size : 4096);
    if (!m->host) { pthread_mutex_destroy(&m->lock); free(m); free(s); return NULL; }
    m->hostvalid = 1;
    m->room = size;
    m->ctx = c;
    rhea_clRetainContext(c);
    s->base = m->host; s->size = size; s->mem = m;
    pthread_mutex_lock(&shared_lock);
    s->next = c->shared; c->shared = s;
    pthread_mutex_unlock(&shared_lock);
    return s->base;
}

API(void, clSVMFree, (cl_context c, void *p)) {
    Shared **q, *s;
    if (!ISOBJ(c, MAGIC_CTX) || !p) return;
    pthread_mutex_lock(&shared_lock);
    for (q = &c->shared; *q && (*q)->base != p; q = &(*q)->next) {}
    if ((s = *q) != NULL) *q = s->next;
    pthread_mutex_unlock(&shared_lock);
    if (s) rhea_clReleaseMemObject(s->mem);
    free(s);
}

/* ---- kernels ---- */

API(cl_int, clSetKernelArgSVMPointer, (cl_kernel k, cl_uint i, const void *p)) {
    const rh_Param *a;
    cl_mem m = NULL;
    size_t off = 0;
    if (!ISOBJ(k, MAGIC_KERNEL)) return CL_INVALID_KERNEL;
    if (!ctx_svm(k->prog->ctx)) return CL_INVALID_OPERATION;
    if (i >= (cl_uint)k->k->nparam) return CL_INVALID_ARG_INDEX;
    a = &k->k->param[i];
    if (!a->isptr || a->image || a->as == RH_LOCAL) return CL_INVALID_ARG_VALUE;
    if (p && !(m = svm_find(k->prog->ctx, p, &off))) return CL_INVALID_ARG_VALUE;
    pthread_mutex_lock(&k->lock);
    k->arg[i].set = 1; k->arg[i].mem = m; k->arg[i].off = off;
    pthread_mutex_unlock(&k->lock);
    if (m) rhea_clReleaseMemObject(m); /* arguments do not keep their memory, as in clSetKernelArg */
    return CL_SUCCESS;
}

API(cl_int, clSetKernelExecInfo, (cl_kernel k, cl_kernel_exec_info what, size_t size, const void *p)) {
    if (!ISOBJ(k, MAGIC_KERNEL)) return CL_INVALID_KERNEL;
    if (!ctx_svm(k->prog->ctx)) return CL_INVALID_OPERATION;
    if (!p && !(what == CL_KERNEL_EXEC_INFO_SVM_PTRS && !size)) return CL_INVALID_VALUE; /* no pointers: forget those from before */
    if (what == CL_KERNEL_EXEC_INFO_SVM_FINE_GRAIN_SYSTEM) { if (size != sizeof(cl_bool)) return CL_INVALID_VALUE; return *(const cl_bool *)p ? CL_INVALID_OPERATION : CL_SUCCESS; }
    if (what != CL_KERNEL_EXEC_INFO_SVM_PTRS || size % sizeof(void *)) return CL_INVALID_VALUE;
    {
        void *const *v = p;
        size_t n = size / sizeof *v, i, off;
        cl_mem *m = calloc(n + 1, sizeof *m), *old;
        cl_uint nold;
        if (!m) return CL_OUT_OF_HOST_MEMORY;
        for (i = 0; i < n; i++) if (!(m[i] = svm_find(k->prog->ctx, v[i], &off))) { while (i--) rhea_clReleaseMemObject(m[i]); free(m); return CL_INVALID_VALUE; }
        pthread_mutex_lock(&k->lock);
        old = k->svm; nold = k->nsvm;
        k->svm = m; k->nsvm = (cl_uint)n;
        pthread_mutex_unlock(&k->lock);
        while (nold--) rhea_clReleaseMemObject(old[nold]);
        free(old);
    }
    return CL_SUCCESS;
}

/* ---- commands ---- */

#define SVMCHECK() CHECK(cmd_check(q, n, wait)); if (!q->dev->svm) return CL_INVALID_OPERATION

typedef struct { void (CL_CALLBACK *fn)(cl_command_queue, cl_uint, void **, void *); void *user; void *p[1]; } FreeList;

static cl_int svm_run(cl_event e, cl_device_id d) { /* mem is what is read or changed, mem2 where it goes; without them, memory of the program */
    uint64_t a = 0, b = 0;
    cl_int s;
    switch (e->type) {
    case CL_COMMAND_SVM_FREE: {
        FreeList *f = e->ptr;
        size_t i;
        if (f->fn) f->fn(e->queue, (cl_uint)e->size, f->p, f->user);
        else for (i = 0; i < e->size; i++) rhea_clSVMFree(e->ctx, f->p[i]);
        free(f);
        e->ptr = NULL;
        return CL_SUCCESS;
    }
    case CL_COMMAND_SVM_MAP: return mem_part(e->mem, 0, e->mem->size, NULL, 0);
    case CL_COMMAND_SVM_UNMAP: return e->mapflags & (CL_MAP_WRITE | CL_MAP_WRITE_INVALIDATE_REGION) ? mem_part(e->mem, 0, e->mem->size, NULL, 1) : CL_SUCCESS;
    case CL_COMMAND_SVM_MEMFILL:
        if (!e->mem) { size_t i; for (i = 0; i < e->size; i += e->patsize) memcpy((char *)e->ptr + i, e->pattern, e->patsize); return CL_SUCCESS; }
        if ((s = mem_on(e->mem, d, 1, &a)) != 0) return s;
        return d->ops->fill(d, a + e->off, e->pattern, e->patsize, e->size);
    }
    if (e->mem && (s = mem_on(e->mem, d, 0, &a)) != 0) return s;
    if (e->mem2 && (s = mem_on(e->mem2, d, 1, &b)) != 0) return s;
    if (e->mem && e->mem2) return d->ops->copy(d, b + e->off2, a + e->off, e->size);
    if (e->mem) return d->ops->read(d, e->ptr, a + e->off, e->size);
    if (e->mem2) return d->ops->write(d, b + e->off2, e->ptr, e->size);
    memcpy(e->ptr, (void *)(uintptr_t)e->off, e->size);
    return CL_SUCCESS;
}

API(cl_int, clEnqueueSVMFree, (cl_command_queue q, cl_uint np, void **p, void (CL_CALLBACK *fn)(cl_command_queue, cl_uint, void **, void *), void *user, cl_uint n, const cl_event *wait, cl_event *out)) {
    FreeList *f;
    SVMCHECK();
    if (!np != !p) return CL_INVALID_VALUE;
    if (!np && !fn) return CL_INVALID_VALUE;
    if (!(f = malloc(sizeof *f + np * sizeof *p))) return CL_OUT_OF_HOST_MEMORY;
    f->fn = fn; f->user = user;
    if (np) memcpy(f->p, p, np * sizeof *p);
    {
        cl_event e = cmd_new(q, CL_COMMAND_SVM_FREE, n, wait, NULL);
        if (!e) { free(f); return CL_OUT_OF_HOST_MEMORY; }
        e->ptr = f; e->size = np;
        return cmd_submit(e, CL_FALSE, out);
    }
}

API(cl_int, clEnqueueSVMMemcpy, (cl_command_queue q, cl_bool block, void *d, const void *s, size_t size, cl_uint n, const cl_event *wait, cl_event *out)) {
    size_t off = 0, off2 = 0;
    SVMCHECK();
    if (size && (!d || !s)) return CL_INVALID_VALUE;
    if (size && (char *)d < (const char *)s + size && (const char *)s < (char *)d + size) return CL_MEM_COPY_OVERLAP;
    if (!size) return enq_marker(q, CL_COMMAND_SVM_MEMCPY, n, wait, out);
    {
        NEWCMD(e, CL_COMMAND_SVM_MEMCPY, NULL);
        e->mem = svm_find(q->ctx, s, &off); e->mem2 = svm_find(q->ctx, d, &off2);
        e->off = e->mem ? off : (size_t)(uintptr_t)s; e->off2 = off2; e->size = size;
        e->ptr = e->mem2 && !e->mem ? (void *)(uintptr_t)s : d;
        return cmd_submit(e, block, out);
    }
}

API(cl_int, clEnqueueSVMMemFill, (cl_command_queue q, void *p, const void *pat, size_t ps, size_t size, cl_uint n, const cl_event *wait, cl_event *out)) {
    size_t off = 0;
    SVMCHECK();
    if (!p || !pat || !ps || ps > 128 || ps & (ps - 1) || (uintptr_t)p % ps || size % ps) return CL_INVALID_VALUE;
    if (!size) return enq_marker(q, CL_COMMAND_SVM_MEMFILL, n, wait, out);
    {
        NEWCMD(e, CL_COMMAND_SVM_MEMFILL, NULL);
        e->mem = svm_find(q->ctx, p, &off);
        e->off = off; e->ptr = p; e->size = size; e->patsize = ps;
        memcpy(e->pattern, pat, ps);
        return cmd_submit(e, CL_FALSE, out);
    }
}

static cl_map_flags svm_flags(cl_context c, const void *p, cl_map_flags set) { /* sets how it is mapped, or without set ends it; returns how it was */
    Shared *s;
    cl_map_flags f = 0;
    pthread_mutex_lock(&shared_lock);
    for (s = c->shared; s; s = s->next) if ((const char *)p >= s->base && (const char *)p < s->base + s->size) { f = s->mapped; s->mapped = set ? s->mapped | set : 0; break; }
    pthread_mutex_unlock(&shared_lock);
    return f;
}

API(cl_int, clEnqueueSVMMap, (cl_command_queue q, cl_bool block, cl_map_flags f, void *p, size_t size, cl_uint n, const cl_event *wait, cl_event *out)) {
    size_t off;
    cl_mem m;
    SVMCHECK();
    if (!p || !size || !f || f & ~(cl_map_flags)(CL_MAP_READ | CL_MAP_WRITE | CL_MAP_WRITE_INVALIDATE_REGION) || (f & CL_MAP_WRITE_INVALIDATE_REGION && f & (CL_MAP_READ | CL_MAP_WRITE))) return CL_INVALID_VALUE;
    if (!(m = svm_find(q->ctx, p, &off))) return CL_INVALID_VALUE;
    {
        cl_event e = cmd_new(q, CL_COMMAND_SVM_MAP, n, wait, m);
        rhea_clReleaseMemObject(m);
        if (!e) return CL_OUT_OF_HOST_MEMORY;
        svm_flags(q->ctx, p, f);
        return cmd_submit(e, block, out);
    }
}

API(cl_int, clEnqueueSVMUnmap, (cl_command_queue q, void *p, cl_uint n, const cl_event *wait, cl_event *out)) {
    size_t off;
    cl_mem m;
    SVMCHECK();
    if (!p || !(m = svm_find(q->ctx, p, &off))) return CL_INVALID_VALUE;
    {
        cl_event e = cmd_new(q, CL_COMMAND_SVM_UNMAP, n, wait, m);
        rhea_clReleaseMemObject(m);
        if (!e) return CL_OUT_OF_HOST_MEMORY;
        e->mapflags = svm_flags(q->ctx, p, 0);
        return cmd_submit(e, CL_FALSE, out);
    }
}

API(cl_int, clEnqueueSVMMigrateMem, (cl_command_queue q, cl_uint np, const void **p, const size_t *sizes, cl_mem_migration_flags f, cl_uint n, const cl_event *wait, cl_event *out)) {
    cl_uint i;
    size_t off;
    SVMCHECK();
    if (!np || !p || f & ~(cl_mem_migration_flags)(CL_MIGRATE_MEM_OBJECT_HOST | CL_MIGRATE_MEM_OBJECT_CONTENT_UNDEFINED)) return CL_INVALID_VALUE;
    {
        NEWCMD(e, CL_COMMAND_SVM_MIGRATE_MEM, NULL);
        if (!(e->mems = calloc(np, sizeof *e->mems))) { rhea_clReleaseEvent(e); return CL_OUT_OF_HOST_MEMORY; }
        for (i = 0; i < np; i++) {
            cl_mem m = svm_find(q->ctx, p[i], &off);
            if (!m || (sizes && sizes[i] > m->size - off)) { if (m) rhea_clReleaseMemObject(m); rhea_clReleaseEvent(e); return CL_INVALID_VALUE; }
            e->mems[e->nmems++] = m;
        }
        e->size = (size_t)f;
        return cmd_submit(e, CL_FALSE, out);
    }
}
