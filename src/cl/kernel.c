/* Kernels and their arguments. */

static cl_kernel kern_new(cl_program p, const char *name) {
    cl_kernel k = obj_new(sizeof *k, MAGIC_KERNEL);
    cl_uint i;
    if (!k) return NULL;
    for (i = 0; i < p->ndev; i++) {
        rh_Module *m = p->build[i].native ? p->build[i].mod : NULL;
        int j;
        k->index[i] = -1;
        for (j = 0; m && j < m->nkernel; j++) if (!strcmp(m->kernel[j].name, name)) { k->index[i] = j; if (!k->k) k->k = &m->kernel[j]; }
    }
    k->arg = k->k ? calloc((size_t)k->k->nparam + 1, sizeof *k->arg) : NULL;
    k->block = k->k ? calloc(1, (size_t)k->k->argsize + 1) : NULL;
    if (!k->arg || !k->block) { free(k->arg); free(k->block); free(k); return NULL; }
    pthread_mutex_init(&k->lock, NULL);
    k->prog = p;
    rhea_clRetainProgram(p);
    atomic_fetch_add(&p->kernels, 1);
    return k;
}

API(cl_kernel, clCreateKernel, (cl_program p, const char *name, cl_int *err)) {
    rh_Module *m;
    cl_uint i;
    int j, found = 0;
    cl_kernel k;
    if (!ISOBJ(p, MAGIC_PROG)) FAIL(CL_INVALID_PROGRAM);
    if (!prog_module(p)) FAIL(CL_INVALID_PROGRAM_EXECUTABLE);
    if (!name) FAIL(CL_INVALID_VALUE);
    for (i = 0; i < p->ndev; i++) if (p->build[i].native) for (m = p->build[i].mod, j = 0; j < m->nkernel; j++) if (!strcmp(m->kernel[j].name, name)) found = 1;
    if (!found) FAIL(CL_INVALID_KERNEL_NAME);
    if (!(k = kern_new(p, name))) FAIL(CL_OUT_OF_HOST_MEMORY);
    if (err) *err = CL_SUCCESS;
    return k;
}

API(cl_int, clCreateKernelsInProgram, (cl_program p, cl_uint n, cl_kernel *out, cl_uint *num)) {
    rh_Module *m;
    int i;
    if (!ISOBJ(p, MAGIC_PROG)) return CL_INVALID_PROGRAM;
    if (!(m = prog_module(p))) return CL_INVALID_PROGRAM_EXECUTABLE;
    if (out && n < (cl_uint)m->nkernel) return CL_INVALID_VALUE;
    if (out) for (i = 0; i < m->nkernel; i++) if (!(out[i] = kern_new(p, m->kernel[i].name))) { while (i--) rhea_clReleaseKernel(out[i]); return CL_OUT_OF_HOST_MEMORY; }
    if (num) *num = (cl_uint)m->nkernel;
    return CL_SUCCESS;
}

API(cl_int, clRetainKernel, (cl_kernel k)) { if (!ISOBJ(k, MAGIC_KERNEL)) return CL_INVALID_KERNEL; atomic_fetch_add(&k->ref, 1); return CL_SUCCESS; }
API(cl_int, clReleaseKernel, (cl_kernel k)) {
    cl_program p;
    if (!ISOBJ(k, MAGIC_KERNEL)) return CL_INVALID_KERNEL;
    if (atomic_fetch_sub(&k->ref, 1) > 1) return CL_SUCCESS;
    p = k->prog;
    k->magic = 0;
    pthread_mutex_destroy(&k->lock);
    while (k->nsvm) rhea_clReleaseMemObject(k->svm[--k->nsvm]);
    free(k->svm);
    free(k->arg); free(k->block); free(k);
    atomic_fetch_sub(&p->kernels, 1);
    return rhea_clReleaseProgram(p);
}

API(cl_kernel, clCloneKernel, (cl_kernel s, cl_int *err)) {
    cl_kernel k;
    if (!ISOBJ(s, MAGIC_KERNEL)) FAIL(CL_INVALID_KERNEL);
    if (!(k = kern_new(s->prog, s->k->name))) FAIL(CL_OUT_OF_HOST_MEMORY);
    pthread_mutex_lock(&s->lock);
    memcpy(k->arg, s->arg, (size_t)s->k->nparam * sizeof *k->arg);
    memcpy(k->block, s->block, (size_t)s->k->argsize);
    if (s->nsvm && (k->svm = calloc(s->nsvm, sizeof *k->svm)) != NULL) for (; k->nsvm < s->nsvm; k->nsvm++) { k->svm[k->nsvm] = s->svm[k->nsvm]; rhea_clRetainMemObject(k->svm[k->nsvm]); }
    pthread_mutex_unlock(&s->lock);
    if (err) *err = CL_SUCCESS;
    return k;
}

API(cl_int, clSetKernelArg, (cl_kernel k, cl_uint i, size_t size, const void *v)) {
    const rh_Param *p;
    cl_mem m;
    uint32_t bits;
    if (!ISOBJ(k, MAGIC_KERNEL)) return CL_INVALID_KERNEL;
    if (i >= (cl_uint)k->k->nparam) return CL_INVALID_ARG_INDEX;
    p = &k->k->param[i];
    if (p->isptr && p->as == RH_LOCAL) {
        if (v) return CL_INVALID_ARG_VALUE;
        if (!size) return CL_INVALID_ARG_SIZE;
    } else if (p->isptr) {
        if (size != sizeof m) return CL_INVALID_ARG_SIZE;
        m = v ? *(const cl_mem *)v : NULL;
        if (m && !ISOBJ(m, MAGIC_MEM)) return CL_INVALID_MEM_OBJECT;
        if (m && m->ctx != k->prog->ctx) return CL_INVALID_MEM_OBJECT;
        if (!m != !v && p->image) return CL_INVALID_MEM_OBJECT;
        if (p->image) {
            static const cl_mem_object_type t[] = {CL_MEM_OBJECT_IMAGE1D, CL_MEM_OBJECT_IMAGE1D_ARRAY, CL_MEM_OBJECT_IMAGE1D_BUFFER, CL_MEM_OBJECT_IMAGE2D, CL_MEM_OBJECT_IMAGE2D_ARRAY, CL_MEM_OBJECT_IMAGE2D, CL_MEM_OBJECT_IMAGE2D_ARRAY, CL_MEM_OBJECT_IMAGE3D};
            if (!m || !m->img || m->img->type != t[p->image - 1]) return CL_INVALID_MEM_OBJECT;
            if ((m->flags & CL_MEM_WRITE_ONLY && p->access != 2) || (m->flags & CL_MEM_READ_ONLY && p->access != 1)) return CL_INVALID_ARG_VALUE;
        } else if (m && m->img) return CL_INVALID_MEM_OBJECT;
    } else if (p->sampler) {
        cl_sampler s;
        if (size != sizeof s) return CL_INVALID_ARG_SIZE;
        if (!v) return CL_INVALID_SAMPLER;
        memcpy(&s, v, sizeof s);
        if (!ISOBJ(s, MAGIC_SAMPLER)) return CL_INVALID_SAMPLER;
        bits = smp_bits(s);
        v = &bits; size = sizeof bits;
    } else {
        if (!v) return CL_INVALID_ARG_VALUE;
        if (size != (size_t)p->size) return CL_INVALID_ARG_SIZE;
    }
    pthread_mutex_lock(&k->lock);
    k->arg[i].set = 1;
    k->arg[i].off = 0;
    if (p->isptr && p->as == RH_LOCAL) k->arg[i].local = size;
    else if (p->isptr) k->arg[i].mem = v ? *(const cl_mem *)v : NULL;
    else memcpy(k->block + p->off, v, size);
    pthread_mutex_unlock(&k->lock);
    return CL_SUCCESS;
}

API(cl_int, clGetKernelInfo, (cl_kernel k, cl_kernel_info what, size_t cap, void *out, size_t *ret)) {
    if (!ISOBJ(k, MAGIC_KERNEL)) return CL_INVALID_KERNEL;
    switch (what) {
    case CL_KERNEL_FUNCTION_NAME: INFOS(k->k->name);
    case CL_KERNEL_NUM_ARGS: INFO(cl_uint, (cl_uint)k->k->nparam);
    case CL_KERNEL_REFERENCE_COUNT: INFO(cl_uint, (cl_uint)atomic_load(&k->ref));
    case CL_KERNEL_CONTEXT: INFO(cl_context, k->prog->ctx);
    case CL_KERNEL_PROGRAM: INFO(cl_program, k->prog);
    case CL_KERNEL_ATTRIBUTES: INFOS(k->k->attrs);
    }
    return CL_INVALID_VALUE;
}

API(cl_int, clGetKernelArgInfo, (cl_kernel k, cl_uint i, cl_kernel_arg_info what, size_t cap, void *out, size_t *ret)) {
    const rh_Param *p;
    if (!ISOBJ(k, MAGIC_KERNEL)) return CL_INVALID_KERNEL;
    if (i >= (cl_uint)k->k->nparam) return CL_INVALID_ARG_INDEX;
    p = &k->k->param[i];
    switch (what) {
    case CL_KERNEL_ARG_ADDRESS_QUALIFIER: {
        static const cl_kernel_arg_address_qualifier q[] = {CL_KERNEL_ARG_ADDRESS_PRIVATE, CL_KERNEL_ARG_ADDRESS_GLOBAL, CL_KERNEL_ARG_ADDRESS_LOCAL, CL_KERNEL_ARG_ADDRESS_CONSTANT};
        INFO(cl_kernel_arg_address_qualifier, q[p->isptr ? p->as : 0]);
    }
    case CL_KERNEL_ARG_ACCESS_QUALIFIER: {
        static const cl_kernel_arg_access_qualifier q[] = {CL_KERNEL_ARG_ACCESS_NONE, CL_KERNEL_ARG_ACCESS_READ_ONLY, CL_KERNEL_ARG_ACCESS_WRITE_ONLY, CL_KERNEL_ARG_ACCESS_READ_WRITE};
        INFO(cl_kernel_arg_access_qualifier, q[p->access]);
    }
    case CL_KERNEL_ARG_TYPE_NAME: INFOS(p->type);
    case CL_KERNEL_ARG_NAME: INFOS(p->name);
    case CL_KERNEL_ARG_TYPE_QUALIFIER: {
        cl_kernel_arg_type_qualifier q = CL_KERNEL_ARG_TYPE_NONE;
        if (p->isptr && !p->image) {
            if (p->isconst || p->as == RH_CONSTANT) q |= CL_KERNEL_ARG_TYPE_CONST;
            if (p->isvolatile) q |= CL_KERNEL_ARG_TYPE_VOLATILE;
            if (p->isrestrict) q |= CL_KERNEL_ARG_TYPE_RESTRICT;
        }
        INFO(cl_kernel_arg_type_qualifier, q);
    }
    }
    return CL_INVALID_VALUE;
}

static size_t kern_maxgroup(cl_kernel k, cl_device_id d, int x) { /* the largest work-group on the device, which is number x of the program */
    size_t n = d->ops->maxgroup(d, k->prog->build[x].native, k->index[x]);
    return k->k->subgroups && n > RH_SUBGROUP ? RH_SUBGROUP : n;
}

static size_t kern_local(cl_kernel k, size_t *off) { /* the local memory of a group; off: where each argument is */
    size_t at = (size_t)k->k->localsize;
    int i;
    for (i = 0; i < k->k->nparam; i++) if (k->k->param[i].isptr && k->k->param[i].as == RH_LOCAL) {
        at = (at + 127) & ~(size_t)127;
        if (off) off[i] = at;
        at += k->arg[i].local;
    }
    return at;
}

API(cl_int, clGetKernelWorkGroupInfo, (cl_kernel k, cl_device_id d, cl_kernel_work_group_info what, size_t cap, void *out, size_t *ret)) {
    int x;
    if (!ISOBJ(k, MAGIC_KERNEL)) return CL_INVALID_KERNEL;
    if (!d && k->prog->ndev == 1) d = k->prog->dev[0];
    if (!d || (x = prog_dev(k->prog, d)) < 0 || k->index[x] < 0) return CL_INVALID_DEVICE;
    switch (what) {
    case CL_KERNEL_WORK_GROUP_SIZE: INFO(size_t, kern_maxgroup(k, d, x));
    case CL_KERNEL_COMPILE_WORK_GROUP_SIZE: {
        size_t v[3];
        int i;
        for (i = 0; i < 3; i++) v[i] = (size_t)k->k->reqd[i];
        return info(v, sizeof v, cap, out, ret);
    }
    case CL_KERNEL_LOCAL_MEM_SIZE: INFO(cl_ulong, kern_local(k, NULL));
    case CL_KERNEL_PREFERRED_WORK_GROUP_SIZE_MULTIPLE: INFO(size_t, !d->host ? d->wave : k->prog->build[x].mod->kernel[k->index[x]].wave ? (size_t)k->prog->build[x].mod->kernel[k->index[x]].wave : 1);
    case CL_KERNEL_PRIVATE_MEM_SIZE: INFO(cl_ulong, (cl_ulong)k->k->privsize);
    case CL_KERNEL_GLOBAL_WORK_SIZE: return CL_INVALID_VALUE; /* only for built-in kernels */
    }
    return CL_INVALID_VALUE;
}
