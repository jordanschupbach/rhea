/* Buffers, and where their contents are. */
#include <sys/mman.h>

static int ctx_svm(cl_context c) { cl_uint i; for (i = 0; i < c->ndev; i++) if (c->dev[i]->svm) return 1; return 0; }

static cl_mem mem_root(cl_mem m) { return m->parent ? m->parent : m; }

static cl_int mem_hostalloc(cl_mem m) {
    if (!m->host) {
        if (posix_memalign((void **)&m->host, 4096, (m->size + 4095) & ~(size_t)4095)) { m->host = NULL; return CL_MEM_OBJECT_ALLOCATION_FAILURE; }
        m->ownhost = 1;
    }
    return CL_SUCCESS;
}

/* Which copies are valid is known for every part of a buffer: programs may use parts of it on several queues and
   devices at the same time. The spans lie one after the other; span[i] ends at span[i].end. */
static int mem_cut(cl_mem m, size_t at) { /* the first span that starts at or after at, which becomes a border; -1: no memory */
    int i;
    if (!m->nspan) {
        if (!(m->span = malloc(8 * sizeof *m->span))) return -1;
        m->cspan = 8; m->nspan = 1;
        m->span[0].end = m->size; m->span[0].valid = m->hostvalid ? 1 : 0;
    }
    if (!at) return 0;
    for (i = 0; m->span[i].end < at; i++) {}
    if (m->span[i].end == at) return i + 1;
    if (m->nspan == m->cspan) {
        Span *p = realloc(m->span, (size_t)m->cspan * 2 * sizeof *p);
        if (!p) return -1;
        m->span = p; m->cspan *= 2;
    }
    memmove(m->span + i + 1, m->span + i, (size_t)(m->nspan++ - i) * sizeof *m->span);
    m->span[i].end = at;
    return i + 1;
}

/* Makes a part of a buffer valid on a device, or for the host if d is NULL. how: 1 it will be written, so that the other
   copies become old, 2 all of it will be, so that the old contents are not needed. */
static cl_int mem_part(cl_mem sub, size_t off, size_t size, cl_device_id d, int how) {
    cl_mem m = mem_root(sub);
    int i, j, k, n, dev = d && !d->host ? d->index : -1;
    unsigned bit = 1u << (dev + 1);
    size_t a = sub->origin + off, b = a + size;
    cl_int e = CL_SUCCESS;
    pthread_mutex_lock(&m->lock);
    if (dev < 0) e = mem_hostalloc(m);
    else if (!m->on[dev].addr) e = d->ops->alloc(d, m->size, &m->on[dev].addr);
    if (!e && size) {
        if ((i = mem_cut(m, a)) < 0 || (j = mem_cut(m, b)) < 0) e = CL_OUT_OF_HOST_MEMORY;
        for (; !e && i < j; i++) {
            Span *s = &m->span[i];
            size_t from = i ? s[-1].end : 0, len = s->end - from;
            if (!(how & 2) && s->valid && !(s->valid & bit)) {
                if (!(s->valid & 1)) {
                    for (k = 0; !(s->valid >> (k + 1) & 1); k++) {}
                    if ((e = mem_hostalloc(m)) != 0 || (e = devices[k]->ops->read(devices[k], m->host + from, m->on[k].addr + from, len)) != 0) break;
                    s->valid |= 1;
                }
                if (dev >= 0 && (e = d->ops->write(d, m->on[dev].addr + from, m->host + from, len)) != 0) break;
                s->valid |= bit;
            }
            if (how) s->valid = bit;
        }
        for (i = n = 0; i < m->nspan; i++) { if (n && m->span[n - 1].valid == m->span[i].valid) m->span[n - 1].end = m->span[i].end; else m->span[n++] = m->span[i]; }
        m->nspan = n;
    }
    pthread_mutex_unlock(&m->lock);
    return e;
}

static uint64_t mem_addr(cl_mem sub, cl_device_id d) { cl_mem m = mem_root(sub); return (d->host ? (uint64_t)(uintptr_t)m->host : m->on[d->index].addr) + sub->origin; }

/* The address of the buffer on a device, with valid contents. With write, the other copies become old. */
static cl_int mem_on(cl_mem m, cl_device_id d, int write, uint64_t *addr) { cl_int e = mem_part(m, 0, m->size, d, write); if (!e) *addr = mem_addr(m, d); return e; }

static cl_int mem_flags(cl_mem_flags f) {
    cl_mem_flags rw = f & (CL_MEM_READ_WRITE | CL_MEM_WRITE_ONLY | CL_MEM_READ_ONLY), h = f & (CL_MEM_HOST_WRITE_ONLY | CL_MEM_HOST_READ_ONLY | CL_MEM_HOST_NO_ACCESS);
    if (f & ~(cl_mem_flags)(CL_MEM_READ_WRITE | CL_MEM_WRITE_ONLY | CL_MEM_READ_ONLY | CL_MEM_USE_HOST_PTR | CL_MEM_ALLOC_HOST_PTR | CL_MEM_COPY_HOST_PTR | CL_MEM_HOST_WRITE_ONLY | CL_MEM_HOST_READ_ONLY | CL_MEM_HOST_NO_ACCESS)) return CL_INVALID_VALUE;
    if (rw & (rw - 1) || h & (h - 1)) return CL_INVALID_VALUE;
    if (f & CL_MEM_USE_HOST_PTR && f & (CL_MEM_ALLOC_HOST_PTR | CL_MEM_COPY_HOST_PTR)) return CL_INVALID_VALUE;
    return CL_SUCCESS;
}

API(cl_mem, clCreateBufferWithProperties, (cl_context c, const cl_mem_properties *props, cl_mem_flags flags, size_t size, void *ptr, cl_int *err)) {
    cl_mem m;
    cl_uint i;
    int fits = 0;
    if (!ISOBJ(c, MAGIC_CTX)) FAIL(CL_INVALID_CONTEXT);
    if (props && *props) FAIL(CL_INVALID_PROPERTY);
    if (mem_flags(flags)) FAIL(CL_INVALID_VALUE);
    if (!size) FAIL(CL_INVALID_BUFFER_SIZE);
    for (i = 0; i < c->ndev; i++) fits |= size <= c->dev[i]->maxalloc;
    if (!fits) FAIL(CL_INVALID_BUFFER_SIZE);
    if ((ptr != NULL) != ((flags & (CL_MEM_USE_HOST_PTR | CL_MEM_COPY_HOST_PTR)) != 0)) FAIL(CL_INVALID_HOST_PTR);
    if (!(m = obj_new(sizeof *m, MAGIC_MEM))) FAIL(CL_OUT_OF_HOST_MEMORY);
    if (!(flags & (CL_MEM_READ_WRITE | CL_MEM_WRITE_ONLY | CL_MEM_READ_ONLY))) flags |= CL_MEM_READ_WRITE;
    m->flags = flags;
    m->size = size;
    pthread_mutex_init(&m->lock, NULL);
    if (props) { if ((m->props = calloc(1, sizeof *props)) != NULL) m->nprops = 1; }
    if (flags & CL_MEM_USE_HOST_PTR) { m->host = m->host_ptr = ptr; m->hostvalid = 1; }
    else if (flags & CL_MEM_COPY_HOST_PTR) {
        if (mem_hostalloc(m)) { free(m->props); free(m); FAIL(CL_MEM_OBJECT_ALLOCATION_FAILURE); }
        memcpy(m->host, ptr, size);
        m->hostvalid = 1;
    }
    if (flags & CL_MEM_USE_HOST_PTR && (m->parent = svm_find(c, ptr, &m->origin)) != NULL) { /* the same memory, and not a copy */
        m->usesvm = 1;
        if (size > m->parent->room - m->origin) { rhea_clReleaseMemObject(m->parent); free(m->props); free(m); FAIL(CL_INVALID_BUFFER_SIZE); }
        pthread_mutex_destroy(&m->lock);
        m->host = NULL;
    }
    m->ctx = c;
    rhea_clRetainContext(c);
    if (err) *err = CL_SUCCESS;
    return m;
}

API(cl_mem, clCreateBuffer, (cl_context c, cl_mem_flags flags, size_t size, void *ptr, cl_int *err)) { return rhea_clCreateBufferWithProperties(c, NULL, flags, size, ptr, err); }

API(cl_int, clRetainMemObject, (cl_mem m)) { if (!ISOBJ(m, MAGIC_MEM)) return CL_INVALID_MEM_OBJECT; atomic_fetch_add(&m->ref, 1); return CL_SUCCESS; }

API(cl_mem, clCreateSubBuffer, (cl_mem p, cl_mem_flags flags, cl_buffer_create_type type, const void *how, cl_int *err)) {
    const cl_buffer_region *r = how;
    const cl_mem_flags access = CL_MEM_READ_WRITE | CL_MEM_WRITE_ONLY | CL_MEM_READ_ONLY, hosts = CL_MEM_HOST_WRITE_ONLY | CL_MEM_HOST_READ_ONLY | CL_MEM_HOST_NO_ACCESS;
    cl_mem m;
    if (!ISOBJ(p, MAGIC_MEM) || (p->parent && !p->usesvm) || p->from || p->img) FAIL(CL_INVALID_MEM_OBJECT);
    if (mem_flags(flags) || flags & (CL_MEM_USE_HOST_PTR | CL_MEM_ALLOC_HOST_PTR | CL_MEM_COPY_HOST_PTR) || type != CL_BUFFER_CREATE_TYPE_REGION || !r) FAIL(CL_INVALID_VALUE);
    if ((p->flags & CL_MEM_WRITE_ONLY && flags & (CL_MEM_READ_WRITE | CL_MEM_READ_ONLY)) || (p->flags & CL_MEM_READ_ONLY && flags & (CL_MEM_READ_WRITE | CL_MEM_WRITE_ONLY))) FAIL(CL_INVALID_VALUE);
    if ((p->flags & CL_MEM_HOST_WRITE_ONLY && flags & CL_MEM_HOST_READ_ONLY) || (p->flags & CL_MEM_HOST_READ_ONLY && flags & CL_MEM_HOST_WRITE_ONLY) || (p->flags & CL_MEM_HOST_NO_ACCESS && flags & (CL_MEM_HOST_READ_ONLY | CL_MEM_HOST_WRITE_ONLY))) FAIL(CL_INVALID_VALUE);
    if (!r->size) FAIL(CL_INVALID_BUFFER_SIZE);
    if (r->origin > p->size || r->size > p->size - r->origin) FAIL(CL_INVALID_VALUE);
    if (r->origin % 128) FAIL(CL_MISALIGNED_SUB_BUFFER_OFFSET);
    if (!(m = obj_new(sizeof *m, MAGIC_MEM))) FAIL(CL_OUT_OF_HOST_MEMORY);
    m->flags = (flags & access ? flags & access : p->flags & access) | (flags & hosts ? flags & hosts : p->flags & hosts) | (p->flags & (CL_MEM_USE_HOST_PTR | CL_MEM_ALLOC_HOST_PTR | CL_MEM_COPY_HOST_PTR));
    m->size = r->size;
    m->origin = p->origin + r->origin;
    if (p->host_ptr) m->host_ptr = (char *)p->host_ptr + r->origin;
    m->parent = mem_root(p);
    rhea_clRetainMemObject(m->parent);
    if (p->usesvm) { m->from = p; rhea_clRetainMemObject(p); }
    m->ctx = p->ctx;
    rhea_clRetainContext(m->ctx);
    if (err) *err = CL_SUCCESS;
    return m;
}

API(cl_int, clReleaseMemObject, (cl_mem m)) {
    Callback *b, *n;
    cl_context c;
    cl_uint i;
    if (!ISOBJ(m, MAGIC_MEM)) return CL_INVALID_MEM_OBJECT;
    if (atomic_fetch_sub(&m->ref, 1) > 1) return CL_SUCCESS;
    for (b = m->destroy; b; b = n) { n = b->next; ((void (CL_CALLBACK *)(cl_mem, void *))b->fn)(m, b->user); free(b); }
    m->magic = 0;
    if (m->mapped) munmap(m->host, m->size);
    for (i = 0; i < ndevices; i++) if (m->on[i].addr) devices[i]->ops->free(devices[i], m->on[i].addr);
    free(m->span);
    if (m->ownhost) free(m->host);
    if (m->img && m->img->from) rhea_clReleaseMemObject(m->img->from);
    img_free(m);
    if (m->from) rhea_clReleaseMemObject(m->from);
    if (m->parent) rhea_clReleaseMemObject(m->parent); else pthread_mutex_destroy(&m->lock);
    c = m->ctx;
    free(m->props);
    free(m);
    return rhea_clReleaseContext(c);
}

API(cl_int, clSetMemObjectDestructorCallback, (cl_mem m, void (CL_CALLBACK *fn)(cl_mem, void *), void *user)) {
    if (!ISOBJ(m, MAGIC_MEM)) return CL_INVALID_MEM_OBJECT;
    return cb_add(&m->destroy, (void (*)(void))fn, user, 0);
}

API(cl_int, clGetMemObjectInfo, (cl_mem m, cl_mem_info what, size_t cap, void *out, size_t *ret)) {
    if (!ISOBJ(m, MAGIC_MEM)) return CL_INVALID_MEM_OBJECT;
    switch (what) {
    case CL_MEM_TYPE: INFO(cl_mem_object_type, m->img ? m->img->type : CL_MEM_OBJECT_BUFFER);
    case CL_MEM_FLAGS: INFO(cl_mem_flags, m->flags);
    case CL_MEM_SIZE: INFO(size_t, m->size);
    case CL_MEM_HOST_PTR: INFO(void *, m->host_ptr);
    case CL_MEM_MAP_COUNT: INFO(cl_uint, (cl_uint)atomic_load(&m->maps));
    case CL_MEM_REFERENCE_COUNT: INFO(cl_uint, (cl_uint)atomic_load(&m->ref));
    case CL_MEM_CONTEXT: INFO(cl_context, m->ctx);
    case CL_MEM_ASSOCIATED_MEMOBJECT: INFO(cl_mem, m->img ? m->img->from : m->from ? m->from : m->usesvm ? NULL : m->parent);
    case CL_MEM_OFFSET: INFO(size_t, m->img || m->usesvm ? 0 : m->from ? m->origin - m->from->origin : m->origin);
    case CL_MEM_USES_SVM_POINTER: INFO(cl_bool, m->usesvm || m->from ? CL_TRUE : CL_FALSE);
    case CL_MEM_PROPERTIES: return info(m->props, m->nprops * sizeof *m->props, cap, out, ret);
    }
    return CL_INVALID_VALUE;
}
