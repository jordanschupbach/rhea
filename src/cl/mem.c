/* Buffers, and where their contents are. */

static cl_mem mem_root(cl_mem m) { return m->parent ? m->parent : m; }

static cl_int mem_hostalloc(cl_mem m) {
    if (!m->host) {
        if (posix_memalign((void **)&m->host, 4096, (m->size + 4095) & ~(size_t)4095)) { m->host = NULL; return CL_MEM_OBJECT_ALLOCATION_FAILURE; }
        m->ownhost = 1;
    }
    return CL_SUCCESS;
}

/* makes the copy in the host's memory valid; the caller has the lock */
static cl_int mem_tohost(cl_mem m) {
    cl_uint i;
    cl_int e = mem_hostalloc(m);
    if (e || m->hostvalid) return e;
    for (i = 0; i < ndevices; i++) if (m->on[i].valid) { e = devices[i]->ops->read(devices[i], m->host, m->on[i].addr, m->size); break; }
    if (!e) m->hostvalid = 1;
    return e;
}

static void mem_onlyvalid(cl_mem m, int dev) { /* dev: -1 for the host */
    cl_uint i;
    for (i = 0; i < ndevices; i++) m->on[i].valid = (int)i == dev;
    m->hostvalid = dev < 0;
}

/* The address of the buffer on a device, with valid contents. With write, the
   other copies become old. */
static cl_int mem_on(cl_mem sub, cl_device_id d, int write, uint64_t *addr) {
    cl_mem m = mem_root(sub);
    cl_int e = CL_SUCCESS;
    int i = d->index;
    pthread_mutex_lock(&m->lock);
    if (d->host) {
        if (!(e = mem_tohost(m)) && write) mem_onlyvalid(m, -1);
        *addr = (uint64_t)(uintptr_t)m->host;
    } else {
        if (!m->on[i].addr) e = d->ops->alloc(d, m->size, &m->on[i].addr);
        if (!e && !m->on[i].valid) {
            cl_uint k;
            int any = m->hostvalid;
            for (k = 0; k < ndevices; k++) any |= m->on[k].valid;
            if (any && !(e = mem_tohost(m))) e = d->ops->write(d, m->on[i].addr, m->host, m->size);
            if (!e) m->on[i].valid = 1;
        }
        if (!e && write) mem_onlyvalid(m, i);
        *addr = m->on[i].addr;
    }
    pthread_mutex_unlock(&m->lock);
    *addr += sub->origin;
    return e;
}

static cl_int mem_host(cl_mem sub, int write, char **p) {
    cl_mem m = mem_root(sub);
    cl_int e;
    pthread_mutex_lock(&m->lock);
    if (!(e = mem_tohost(m)) && write) mem_onlyvalid(m, -1);
    pthread_mutex_unlock(&m->lock);
    *p = m->host + sub->origin;
    return e;
}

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
    if (!ISOBJ(p, MAGIC_MEM) || p->parent) FAIL(CL_INVALID_MEM_OBJECT);
    if (mem_flags(flags) || flags & (CL_MEM_USE_HOST_PTR | CL_MEM_ALLOC_HOST_PTR | CL_MEM_COPY_HOST_PTR) || type != CL_BUFFER_CREATE_TYPE_REGION || !r) FAIL(CL_INVALID_VALUE);
    if ((p->flags & CL_MEM_WRITE_ONLY && flags & (CL_MEM_READ_WRITE | CL_MEM_READ_ONLY)) || (p->flags & CL_MEM_READ_ONLY && flags & (CL_MEM_READ_WRITE | CL_MEM_WRITE_ONLY))) FAIL(CL_INVALID_VALUE);
    if ((p->flags & CL_MEM_HOST_WRITE_ONLY && flags & CL_MEM_HOST_READ_ONLY) || (p->flags & CL_MEM_HOST_READ_ONLY && flags & CL_MEM_HOST_WRITE_ONLY) || (p->flags & CL_MEM_HOST_NO_ACCESS && flags & (CL_MEM_HOST_READ_ONLY | CL_MEM_HOST_WRITE_ONLY))) FAIL(CL_INVALID_VALUE);
    if (!r->size) FAIL(CL_INVALID_BUFFER_SIZE);
    if (r->origin > p->size || r->size > p->size - r->origin) FAIL(CL_INVALID_VALUE);
    if (r->origin % 128) FAIL(CL_MISALIGNED_SUB_BUFFER_OFFSET);
    if (!(m = obj_new(sizeof *m, MAGIC_MEM))) FAIL(CL_OUT_OF_HOST_MEMORY);
    m->flags = (flags & access ? flags & access : p->flags & access) | (flags & hosts ? flags & hosts : p->flags & hosts) | (p->flags & (CL_MEM_USE_HOST_PTR | CL_MEM_ALLOC_HOST_PTR | CL_MEM_COPY_HOST_PTR));
    m->size = r->size;
    m->origin = r->origin;
    if (p->host_ptr) m->host_ptr = (char *)p->host_ptr + r->origin;
    m->parent = p;
    rhea_clRetainMemObject(p);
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
    if (m->host_ptr && !m->parent && !m->hostvalid) mem_tohost(m); /* the program may look at its own memory */
    for (b = m->destroy; b; b = n) { n = b->next; ((void (CL_CALLBACK *)(cl_mem, void *))b->fn)(m, b->user); free(b); }
    m->magic = 0;
    for (i = 0; i < ndevices; i++) if (m->on[i].addr) devices[i]->ops->free(devices[i], m->on[i].addr);
    if (m->ownhost) free(m->host);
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
    case CL_MEM_TYPE: INFO(cl_mem_object_type, CL_MEM_OBJECT_BUFFER);
    case CL_MEM_FLAGS: INFO(cl_mem_flags, m->flags);
    case CL_MEM_SIZE: INFO(size_t, m->size);
    case CL_MEM_HOST_PTR: INFO(void *, m->host_ptr);
    case CL_MEM_MAP_COUNT: INFO(cl_uint, (cl_uint)atomic_load(&m->maps));
    case CL_MEM_REFERENCE_COUNT: INFO(cl_uint, (cl_uint)atomic_load(&m->ref));
    case CL_MEM_CONTEXT: INFO(cl_context, m->ctx);
    case CL_MEM_ASSOCIATED_MEMOBJECT: INFO(cl_mem, m->parent);
    case CL_MEM_OFFSET: INFO(size_t, m->origin);
    case CL_MEM_USES_SVM_POINTER: INFO(cl_bool, CL_FALSE);
    case CL_MEM_PROPERTIES: return info(m->props, m->nprops * sizeof *m->props, cap, out, ret);
    }
    return CL_INVALID_VALUE;
}
