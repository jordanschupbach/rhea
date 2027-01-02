/* The platform, its devices, and contexts. */

static int cpu_probe(cl_device_id d);
static int cuda_probe(cl_device_id *d, int max);
static int vk_probe(const char *want, cl_device_id *d, int max);
static void vk_close(cl_device_id d);
static void vk_end(void);
static int vk_use(cl_device_id d, int by);

/* RHEA_GPU: "vulkan" or "cuda", or a part of a device's name. Without it, all
   GPUs through Vulkan, and only if that finds none of NVIDIA's, through CUDA. */
static int gpu_probe(cl_device_id *d, int max) {
    const char *want = getenv("RHEA_GPU");
    int n, i;
    if (want && !*want) want = NULL;
    if (want && !strcmp(want, "cuda")) return cuda_probe(d, max);
    n = vk_probe(want && !strcmp(want, "vulkan") ? NULL : want, d, max);
    if (want) return n;
    for (i = 0; i < n; i++) if (d[i]->vendor_id == 0x10de) return n;
    return n + cuda_probe(d + n, max - n);
}

static atomic_int contexts; /* that exist */
static void platform_exit(void) { /* devices that no context ever used are still open */
    cl_uint i, n = ndevices;
    if (atomic_load(&contexts)) return; /* a destructor that runs after this may use it */
    ndevices = 0;
    for (i = 0; i < n; i++) vk_close(devices[i]);
    vk_end(); /* this ends the threads of the driver too */
}

static void platform_init_(void) {
    const char *want = getenv("RHEA_DEVICES"); /* "cpu", "gpu" or both: "cpu,gpu" */
    const char *none = getenv("RHEA_NO_DOUBLE"); /* 1: as if the devices had no double, for tests */
    platform.dispatch = &dispatch;
    if (!want || strstr(want, "gpu")) ndevices += (cl_uint)gpu_probe(devices, MAXDEV - 1);
    if (!want || strstr(want, "cpu") || !ndevices) {
        cl_device_id d = calloc(1, sizeof *d);
        if (d && cpu_probe(d)) devices[ndevices++] = d; else free(d);
    }
    { cl_uint i; for (i = 0; i < ndevices; i++) { devices[i]->dispatch = &dispatch; devices[i]->index = (int)i; if (none && *none == '1') devices[i]->nodouble = 1; } }
    atexit(platform_exit); /* after the drivers are loaded, so that it runs before what they do at the end */
}
static void platform_init(void) { static pthread_once_t once = PTHREAD_ONCE_INIT; pthread_once(&once, platform_init_); }

#define EXTENSIONS "cl_khr_icd cl_khr_fp16 cl_khr_byte_addressable_store cl_khr_global_int32_base_atomics cl_khr_global_int32_extended_atomics "\
    "cl_khr_local_int32_base_atomics cl_khr_local_int32_extended_atomics cl_khr_int64_base_atomics cl_khr_int64_extended_atomics cl_ext_float_atomics cl_khr_il_program cl_khr_extended_versioning "\
    "cl_khr_3d_image_writes cl_khr_depth_images cl_khr_image2d_from_buffer cl_rhea_derivatives"
static const char extensions[] = EXTENSIONS " cl_khr_fp64", extensions_nodouble[] = EXTENSIONS;
static const char *const extnames[] = {"cl_khr_icd", "cl_khr_fp16", "cl_khr_byte_addressable_store", "cl_khr_global_int32_base_atomics", "cl_khr_global_int32_extended_atomics",
    "cl_khr_local_int32_base_atomics", "cl_khr_local_int32_extended_atomics", "cl_khr_int64_base_atomics", "cl_khr_int64_extended_atomics", "cl_ext_float_atomics", "cl_khr_il_program", "cl_khr_extended_versioning",
    "cl_khr_3d_image_writes", "cl_khr_depth_images", "cl_khr_image2d_from_buffer", "cl_rhea_derivatives", "cl_khr_fp64" /* the last one */ /* not cl_khr_subgroups: it asks for independent forward progress, the feature of 3.0 does not */};
#define NEXT (sizeof extnames / sizeof *extnames)

static cl_int info_exts(cl_device_id d, size_t cap, void *out, size_t *ret) {
    cl_name_version v[NEXT];
    size_t i;
    memset(v, 0, sizeof v);
    for (i = 0; i < NEXT; i++) { v[i].version = CL_MAKE_VERSION(1, 0, 0); strcpy(v[i].name, extnames[i]); }
    return info(v, sizeof v - (d && d->nodouble ? sizeof *v : 0), cap, out, ret);
}

API(cl_int, clGetPlatformIDs, (cl_uint n, cl_platform_id *out, cl_uint *num)) {
    if ((!out && !num) || (out && !n)) return CL_INVALID_VALUE;
    platform_init();
    if (out) *out = &platform;
    if (num) *num = 1;
    return CL_SUCCESS;
}

API(cl_int, clIcdGetPlatformIDsKHR, (cl_uint n, cl_platform_id *out, cl_uint *num)) { return rhea_clGetPlatformIDs(n, out, num); }

API(cl_int, clGetPlatformInfo, (cl_platform_id p, cl_platform_info what, size_t cap, void *out, size_t *ret)) {
    if (p && p != &platform) return CL_INVALID_PLATFORM;
    switch (what) {
    case CL_PLATFORM_PROFILE: INFOS("FULL_PROFILE");
    case CL_PLATFORM_VERSION: INFOS("OpenCL 3.0 rhea 0.1.0");
    case CL_PLATFORM_NUMERIC_VERSION: INFO(cl_version, CL_MAKE_VERSION(3, 0, 0));
    case CL_PLATFORM_NAME: INFOS("rhea");
    case CL_PLATFORM_VENDOR: INFOS("rhea");
    case CL_PLATFORM_EXTENSIONS: case CL_PLATFORM_EXTENSIONS_WITH_VERSION: { /* what all devices have */
        cl_device_id d = NULL;
        cl_uint i;
        for (i = 0; i < ndevices; i++) if (devices[i]->nodouble) d = devices[i];
        if (what == CL_PLATFORM_EXTENSIONS) INFOS(d ? extensions_nodouble : extensions);
        return info_exts(d, cap, out, ret);
    }
    case CL_PLATFORM_HOST_TIMER_RESOLUTION: INFO(cl_ulong, 1);
    case CL_PLATFORM_ICD_SUFFIX_KHR: INFOS("RHEA");
    }
    return CL_INVALID_VALUE;
}

static int isdev(cl_device_id d) { cl_uint i; for (i = 0; i < ndevices; i++) if (devices[i] == d) return 1; return 0; }

API(cl_int, clGetDeviceIDs, (cl_platform_id p, cl_device_type type, cl_uint n, cl_device_id *out, cl_uint *num)) {
    cl_uint i, k = 0;
    if (p && p != &platform) return CL_INVALID_PLATFORM;
    if ((!out && !num) || (out && !n)) return CL_INVALID_VALUE;
    if (type != CL_DEVICE_TYPE_ALL && (!type || type & ~(cl_device_type)(CL_DEVICE_TYPE_DEFAULT | CL_DEVICE_TYPE_CPU | CL_DEVICE_TYPE_GPU | CL_DEVICE_TYPE_ACCELERATOR | CL_DEVICE_TYPE_CUSTOM))) return CL_INVALID_DEVICE_TYPE;
    platform_init();
    for (i = 0; i < ndevices; i++) if (devices[i]->type & type || (i == 0 && type & CL_DEVICE_TYPE_DEFAULT)) { if (out && k < n) out[k] = devices[i]; k++; }
    if (num) *num = k;
    return k ? CL_SUCCESS : CL_DEVICE_NOT_FOUND;
}

#define ATOMICS (CL_DEVICE_ATOMIC_ORDER_RELAXED | CL_DEVICE_ATOMIC_ORDER_ACQ_REL | CL_DEVICE_ATOMIC_ORDER_SEQ_CST | CL_DEVICE_ATOMIC_SCOPE_WORK_GROUP | CL_DEVICE_ATOMIC_SCOPE_DEVICE)
API(cl_int, clGetDeviceInfo, (cl_device_id d, cl_device_info what, size_t cap, void *out, size_t *ret)) {
    if (!isdev(d)) return CL_INVALID_DEVICE;
    switch (what) {
    case CL_DEVICE_TYPE: INFO(cl_device_type, d->type);
    case CL_DEVICE_VENDOR_ID: INFO(cl_uint, d->vendor_id);
    case CL_DEVICE_MAX_COMPUTE_UNITS: INFO(cl_uint, d->units);
    case CL_DEVICE_MAX_WORK_ITEM_DIMENSIONS: INFO(cl_uint, 3);
    case CL_DEVICE_MAX_WORK_ITEM_SIZES: return info(d->maxitem, sizeof d->maxitem, cap, out, ret);
    case CL_DEVICE_MAX_WORK_GROUP_SIZE: INFO(size_t, d->maxgroup);
    case CL_DEVICE_PREFERRED_WORK_GROUP_SIZE_MULTIPLE: INFO(size_t, d->host ? (d->simd && !d->single ? (size_t)d->simd : 1) : d->wave);
    case CL_DEVICE_PREFERRED_VECTOR_WIDTH_CHAR: case CL_DEVICE_PREFERRED_VECTOR_WIDTH_SHORT: case CL_DEVICE_PREFERRED_VECTOR_WIDTH_INT:
    case CL_DEVICE_PREFERRED_VECTOR_WIDTH_LONG: case CL_DEVICE_PREFERRED_VECTOR_WIDTH_FLOAT:
    case CL_DEVICE_NATIVE_VECTOR_WIDTH_CHAR: case CL_DEVICE_NATIVE_VECTOR_WIDTH_SHORT: case CL_DEVICE_NATIVE_VECTOR_WIDTH_INT:
    case CL_DEVICE_NATIVE_VECTOR_WIDTH_LONG: case CL_DEVICE_NATIVE_VECTOR_WIDTH_FLOAT: INFO(cl_uint, 1);
    case CL_DEVICE_PREFERRED_VECTOR_WIDTH_DOUBLE: case CL_DEVICE_NATIVE_VECTOR_WIDTH_DOUBLE: INFO(cl_uint, d->nodouble ? 0 : 1);
    case CL_DEVICE_PREFERRED_VECTOR_WIDTH_HALF: case CL_DEVICE_NATIVE_VECTOR_WIDTH_HALF: INFO(cl_uint, 1);
    case CL_DEVICE_MAX_CLOCK_FREQUENCY: INFO(cl_uint, d->mhz);
    case CL_DEVICE_ADDRESS_BITS: INFO(cl_uint, 64);
    case CL_DEVICE_MAX_MEM_ALLOC_SIZE: INFO(cl_ulong, d->maxalloc);
    case CL_DEVICE_IMAGE_SUPPORT: INFO(cl_bool, CL_TRUE);
    case CL_DEVICE_MAX_READ_IMAGE_ARGS: INFO(cl_uint, 128);
    case CL_DEVICE_MAX_WRITE_IMAGE_ARGS: case CL_DEVICE_MAX_READ_WRITE_IMAGE_ARGS: INFO(cl_uint, 64);
    case CL_DEVICE_MAX_SAMPLERS: INFO(cl_uint, 16);
    case CL_DEVICE_IMAGE_PITCH_ALIGNMENT: case CL_DEVICE_IMAGE_BASE_ADDRESS_ALIGNMENT: INFO(cl_uint, 1);
    case CL_DEVICE_IMAGE2D_MAX_WIDTH: case CL_DEVICE_IMAGE2D_MAX_HEIGHT: INFO(size_t, IMG_W2);
    case CL_DEVICE_IMAGE3D_MAX_WIDTH: case CL_DEVICE_IMAGE3D_MAX_HEIGHT: case CL_DEVICE_IMAGE3D_MAX_DEPTH: INFO(size_t, IMG_W3);
    case CL_DEVICE_IMAGE_MAX_BUFFER_SIZE: INFO(size_t, IMG_BUFFER(d));
    case CL_DEVICE_IMAGE_MAX_ARRAY_SIZE: INFO(size_t, IMG_N);
    case CL_DEVICE_MAX_PIPE_ARGS:
    case CL_DEVICE_PIPE_MAX_ACTIVE_RESERVATIONS: case CL_DEVICE_PIPE_MAX_PACKET_SIZE: case CL_DEVICE_QUEUE_ON_DEVICE_PREFERRED_SIZE:
    case CL_DEVICE_QUEUE_ON_DEVICE_MAX_SIZE: case CL_DEVICE_MAX_ON_DEVICE_QUEUES: case CL_DEVICE_MAX_ON_DEVICE_EVENTS: INFO(cl_uint, 0);
    case CL_DEVICE_MAX_NUM_SUB_GROUPS: INFO(cl_uint, d->subgroups ? (cl_uint)((d->maxgroup + d->wave - 1) / d->wave) : 1);
    case CL_DEVICE_MAX_GLOBAL_VARIABLE_SIZE: case CL_DEVICE_GLOBAL_VARIABLE_PREFERRED_TOTAL_SIZE: INFO(size_t, (size_t)1 << 20);
    case CL_DEVICE_IL_VERSION: INFOS("SPIR-V_1.0 SPIR-V_1.1 SPIR-V_1.2 SPIR-V_1.3 SPIR-V_1.4");
    case CL_DEVICE_ILS_WITH_VERSION: {
        static const cl_name_version v[] = {{CL_MAKE_VERSION(1, 0, 0), "SPIR-V"}, {CL_MAKE_VERSION(1, 1, 0), "SPIR-V"}, {CL_MAKE_VERSION(1, 2, 0), "SPIR-V"}, {CL_MAKE_VERSION(1, 3, 0), "SPIR-V"}, {CL_MAKE_VERSION(1, 4, 0), "SPIR-V"}};
        return info(v, sizeof v, cap, out, ret);
    }
    case CL_DEVICE_BUILT_IN_KERNELS_WITH_VERSION: return info(NULL, 0, cap, out, ret);
    case CL_DEVICE_MAX_PARAMETER_SIZE: INFO(size_t, MAXARGSIZE);
    case CL_DEVICE_MEM_BASE_ADDR_ALIGN: INFO(cl_uint, 1024);
    case CL_DEVICE_MIN_DATA_TYPE_ALIGN_SIZE: INFO(cl_uint, 128);
    case CL_DEVICE_SINGLE_FP_CONFIG: INFO(cl_device_fp_config, (d->flush ? 0 : CL_FP_DENORM) | CL_FP_INF_NAN | CL_FP_ROUND_TO_NEAREST | CL_FP_ROUND_TO_ZERO | CL_FP_ROUND_TO_INF | CL_FP_FMA | (d->loose ? 0 : CL_FP_CORRECTLY_ROUNDED_DIVIDE_SQRT));
    case CL_DEVICE_DOUBLE_FP_CONFIG: INFO(cl_device_fp_config, d->nodouble ? 0 : CL_FP_DENORM | CL_FP_INF_NAN | CL_FP_ROUND_TO_NEAREST | CL_FP_ROUND_TO_ZERO | CL_FP_ROUND_TO_INF | CL_FP_FMA);
    case CL_DEVICE_HALF_FP_CONFIG: INFO(cl_device_fp_config, CL_FP_DENORM | CL_FP_INF_NAN | CL_FP_ROUND_TO_NEAREST | CL_FP_ROUND_TO_ZERO | CL_FP_ROUND_TO_INF | CL_FP_FMA);
    case CL_DEVICE_GLOBAL_MEM_CACHE_TYPE: INFO(cl_device_mem_cache_type, CL_READ_WRITE_CACHE);
    case CL_DEVICE_GLOBAL_MEM_CACHELINE_SIZE: INFO(cl_uint, d->cacheline);
    case CL_DEVICE_GLOBAL_MEM_CACHE_SIZE: INFO(cl_ulong, d->cachesize);
    case CL_DEVICE_GLOBAL_MEM_SIZE: INFO(cl_ulong, d->memsize);
    case CL_DEVICE_MAX_CONSTANT_BUFFER_SIZE: INFO(cl_ulong, d->maxalloc < (cl_ulong)1 << 28 ? d->maxalloc : (cl_ulong)1 << 28); /* there is no limit, but programs may use all that we say */
    case CL_DEVICE_MAX_CONSTANT_ARGS: INFO(cl_uint, 64);
    case CL_DEVICE_LOCAL_MEM_TYPE: INFO(cl_device_local_mem_type, d->localtype);
    case CL_DEVICE_LOCAL_MEM_SIZE: INFO(cl_ulong, d->localsize);
    case CL_DEVICE_ERROR_CORRECTION_SUPPORT: INFO(cl_bool, d->ecc ? CL_TRUE : CL_FALSE);
    case CL_DEVICE_HOST_UNIFIED_MEMORY: INFO(cl_bool, d->host || d->unified ? CL_TRUE : CL_FALSE);
    case CL_DEVICE_PROFILING_TIMER_RESOLUTION: INFO(size_t, 1);
    case CL_DEVICE_ENDIAN_LITTLE: case CL_DEVICE_AVAILABLE: case CL_DEVICE_COMPILER_AVAILABLE: case CL_DEVICE_LINKER_AVAILABLE: case CL_DEVICE_PREFERRED_INTEROP_USER_SYNC: INFO(cl_bool, CL_TRUE);
    case CL_DEVICE_EXECUTION_CAPABILITIES: INFO(cl_device_exec_capabilities, CL_EXEC_KERNEL | (d->host ? CL_EXEC_NATIVE_KERNEL : 0));
    case CL_DEVICE_QUEUE_ON_HOST_PROPERTIES: INFO(cl_command_queue_properties, CL_QUEUE_PROFILING_ENABLE | CL_QUEUE_OUT_OF_ORDER_EXEC_MODE_ENABLE);
    case CL_DEVICE_QUEUE_ON_DEVICE_PROPERTIES: INFO(cl_command_queue_properties, 0);
    case CL_DEVICE_PLATFORM: INFO(cl_platform_id, &platform);
    case CL_DEVICE_NAME: INFOS(d->name);
    case CL_DEVICE_VENDOR: INFOS(d->vendor);
    case CL_DRIVER_VERSION: INFOS(d->driver);
    case CL_DEVICE_PROFILE: INFOS("FULL_PROFILE");
    case CL_DEVICE_VERSION: INFOS("OpenCL 3.0 rhea");
    case CL_DEVICE_NUMERIC_VERSION: INFO(cl_version, CL_MAKE_VERSION(3, 0, 0));
    case CL_DEVICE_OPENCL_C_VERSION: INFOS("OpenCL C 1.2 rhea");
    case CL_DEVICE_OPENCL_C_NUMERIC_VERSION_KHR: INFO(cl_version, CL_MAKE_VERSION(1, 2, 0));
    case CL_DEVICE_OPENCL_C_ALL_VERSIONS: {
        static const cl_name_version v[] = {{CL_MAKE_VERSION(1, 0, 0), "OpenCL C"}, {CL_MAKE_VERSION(1, 1, 0), "OpenCL C"}, {CL_MAKE_VERSION(1, 2, 0), "OpenCL C"}, {CL_MAKE_VERSION(3, 0, 0), "OpenCL C"}};
        return info(v, sizeof v, cap, out, ret);
    }
    case CL_DEVICE_OPENCL_C_FEATURES: {
        static const cl_name_version v[] = {{CL_MAKE_VERSION(3, 0, 0), "__opencl_c_fp64"}, {CL_MAKE_VERSION(3, 0, 0), "__opencl_c_int64"},
            {CL_MAKE_VERSION(3, 0, 0), "__opencl_c_atomic_order_acq_rel"}, {CL_MAKE_VERSION(3, 0, 0), "__opencl_c_atomic_order_seq_cst"}, {CL_MAKE_VERSION(3, 0, 0), "__opencl_c_atomic_scope_device"},
            {CL_MAKE_VERSION(3, 0, 0), "__opencl_c_program_scope_global_variables"}, {CL_MAKE_VERSION(3, 0, 0), "__opencl_c_work_group_collective_functions"}, {CL_MAKE_VERSION(3, 0, 0), "__opencl_c_subgroups"},
            {CL_MAKE_VERSION(3, 0, 0), "__opencl_c_images"}, {CL_MAKE_VERSION(3, 0, 0), "__opencl_c_3d_image_writes"}, {CL_MAKE_VERSION(3, 0, 0), "__opencl_c_read_write_images"}};
        return d->nodouble ? info(v + 1, sizeof v - sizeof *v, cap, out, ret) : info(v, sizeof v, cap, out, ret);
    }
    case CL_DEVICE_SINGLE_FP_ATOMIC_CAPABILITIES_EXT: INFO(cl_device_fp_atomic_capabilities_ext, 0x70007); /* all of it, if need be by trying again */
    case CL_DEVICE_DOUBLE_FP_ATOMIC_CAPABILITIES_EXT: INFO(cl_device_fp_atomic_capabilities_ext, d->nodouble ? 0 : 0x70007);
    case CL_DEVICE_HALF_FP_ATOMIC_CAPABILITIES_EXT: INFO(cl_device_fp_atomic_capabilities_ext, 0);
    case CL_DEVICE_EXTENSIONS: INFOS(d->nodouble ? extensions_nodouble : extensions);
    case CL_DEVICE_EXTENSIONS_WITH_VERSION: return info_exts(d, cap, out, ret);
    case CL_DEVICE_BUILT_IN_KERNELS: INFOS("");
    case CL_DEVICE_LATEST_CONFORMANCE_VERSION_PASSED: INFOS(""); /* never tested */
    case CL_DEVICE_PRINTF_BUFFER_SIZE: INFO(size_t, (size_t)1 << 20);
    case CL_DEVICE_PARENT_DEVICE: INFO(cl_device_id, NULL);
    case CL_DEVICE_PARTITION_MAX_SUB_DEVICES: INFO(cl_uint, 1);
    case CL_DEVICE_PARTITION_PROPERTIES: INFO(cl_device_partition_property, 0);
    case CL_DEVICE_PARTITION_AFFINITY_DOMAIN: INFO(cl_device_affinity_domain, 0);
    case CL_DEVICE_PARTITION_TYPE: INFO(cl_device_partition_property, 0);
    case CL_DEVICE_REFERENCE_COUNT: INFO(cl_uint, 1);
    case CL_DEVICE_SVM_CAPABILITIES: INFO(cl_device_svm_capabilities, d->svm ? CL_DEVICE_SVM_COARSE_GRAIN_BUFFER : 0);
    case CL_DEVICE_PREFERRED_PLATFORM_ATOMIC_ALIGNMENT: case CL_DEVICE_PREFERRED_GLOBAL_ATOMIC_ALIGNMENT: case CL_DEVICE_PREFERRED_LOCAL_ATOMIC_ALIGNMENT: INFO(cl_uint, 0);
    case CL_DEVICE_ATOMIC_MEMORY_CAPABILITIES: INFO(cl_device_atomic_capabilities, ATOMICS);
    case CL_DEVICE_ATOMIC_FENCE_CAPABILITIES: INFO(cl_device_atomic_capabilities, ATOMICS | CL_DEVICE_ATOMIC_SCOPE_WORK_ITEM);
    case CL_DEVICE_WORK_GROUP_COLLECTIVE_FUNCTIONS_SUPPORT: INFO(cl_bool, CL_TRUE);
    case CL_DEVICE_SUB_GROUP_INDEPENDENT_FORWARD_PROGRESS: case CL_DEVICE_NON_UNIFORM_WORK_GROUP_SUPPORT:
    case CL_DEVICE_GENERIC_ADDRESS_SPACE_SUPPORT: case CL_DEVICE_PIPE_SUPPORT: INFO(cl_bool, CL_FALSE);
    case CL_DEVICE_DEVICE_ENQUEUE_CAPABILITIES: INFO(cl_device_device_enqueue_capabilities, 0);
    }
    return CL_INVALID_VALUE;
}

API(cl_int, clRetainDevice, (cl_device_id d)) { return isdev(d) ? CL_SUCCESS : CL_INVALID_DEVICE; }
API(cl_int, clReleaseDevice, (cl_device_id d)) { return isdev(d) ? CL_SUCCESS : CL_INVALID_DEVICE; }
API(cl_int, clCreateSubDevices, (cl_device_id d, const cl_device_partition_property *p, cl_uint n, cl_device_id *out, cl_uint *num)) {
    (void)p; (void)n; (void)out; (void)num;
    return isdev(d) ? CL_INVALID_VALUE : CL_INVALID_DEVICE;
}
API(cl_int, clGetDeviceAndHostTimer, (cl_device_id d, cl_ulong *dev, cl_ulong *host)) {
    if (!isdev(d)) return CL_INVALID_DEVICE;
    if (!dev || !host) return CL_INVALID_VALUE;
    *dev = *host = now();
    return CL_SUCCESS;
}
API(cl_int, clGetHostTimer, (cl_device_id d, cl_ulong *host)) {
    if (!isdev(d)) return CL_INVALID_DEVICE;
    if (!host) return CL_INVALID_VALUE;
    *host = now();
    return CL_SUCCESS;
}

/* ---- contexts ---- */

static int ctx_has(cl_context c, cl_device_id d) { cl_uint i; for (i = 0; i < c->ndev; i++) if (c->dev[i] == d) return 1; return 0; }

API(cl_context, clCreateContext, (const cl_context_properties *props, cl_uint n, const cl_device_id *dev, void (CL_CALLBACK *notify)(const char *, const void *, size_t, void *), void *user, cl_int *err)) {
    cl_context c;
    cl_uint i;
    size_t np = 0;
    platform_init();
    if (props) {
        for (; props[np]; np += 2) {
            size_t j;
            for (j = 0; j < np; j += 2) if (props[j] == props[np]) FAIL(CL_INVALID_PROPERTY);
            if (props[np] == CL_CONTEXT_PLATFORM) { if ((cl_platform_id)props[np + 1] != &platform) FAIL(CL_INVALID_PLATFORM); }
            else if (props[np] != CL_CONTEXT_INTEROP_USER_SYNC || (props[np + 1] != CL_TRUE && props[np + 1] != CL_FALSE)) FAIL(CL_INVALID_PROPERTY);
        }
        np++;
    }
    if (!dev || !n || (!notify && user)) FAIL(CL_INVALID_VALUE);
    for (i = 0; i < n; i++) if (!isdev(dev[i])) FAIL(CL_INVALID_DEVICE);
    if (!(c = obj_new(sizeof *c, MAGIC_CTX))) FAIL(CL_OUT_OF_HOST_MEMORY);
    for (i = 0; i < n; i++) if (!ctx_has(c, dev[i])) {
        if (vk_use(dev[i], 1)) { while (c->ndev) vk_use(c->dev[--c->ndev], -1); free(c); FAIL(CL_OUT_OF_RESOURCES); }
        c->dev[c->ndev++] = dev[i];
    }
    atomic_fetch_add(&contexts, 1);
    if (np) { c->props = malloc(np * sizeof *props); if (c->props) { memcpy(c->props, props, np * sizeof *props); c->nprops = np; } }
    c->notify = notify;
    c->user = user;
    if (err) *err = CL_SUCCESS;
    return c;
}

API(cl_context, clCreateContextFromType, (const cl_context_properties *props, cl_device_type type, void (CL_CALLBACK *notify)(const char *, const void *, size_t, void *), void *user, cl_int *err)) {
    cl_device_id d[MAXDEV];
    cl_uint n = 0;
    cl_int e;
    if (props) { size_t i, j; for (i = 0; props[i]; i += 2) for (j = 0; j < i; j += 2) if (props[j] == props[i]) FAIL(CL_INVALID_PROPERTY); for (i = 0; props[i]; i += 2) if (props[i] == CL_CONTEXT_PLATFORM && (cl_platform_id)props[i + 1] != &platform) FAIL(CL_INVALID_PLATFORM); }
    e = rhea_clGetDeviceIDs(&platform, type, MAXDEV, d, &n);
    if (e) FAIL(e);
    return rhea_clCreateContext(props, n, d, notify, user, err);
}

API(cl_int, clRetainContext, (cl_context c)) { if (!ISOBJ(c, MAGIC_CTX)) return CL_INVALID_CONTEXT; atomic_fetch_add(&c->ref, 1); return CL_SUCCESS; }
API(cl_int, clReleaseContext, (cl_context c)) {
    Callback *b, *n;
    cl_uint i;
    if (!ISOBJ(c, MAGIC_CTX)) return CL_INVALID_CONTEXT;
    if (atomic_fetch_sub(&c->ref, 1) > 1) return CL_SUCCESS;
    for (b = c->destroy; b; b = n) { n = b->next; ((void (CL_CALLBACK *)(cl_context, void *))b->fn)(c, b->user); free(b); }
    c->magic = 0;
    for (i = 0; i < c->ndev; i++) vk_use(c->dev[i], -1);
    free(c->props);
    free(c);
    atomic_fetch_sub(&contexts, 1);
    return CL_SUCCESS;
}

API(cl_int, clGetContextInfo, (cl_context c, cl_context_info what, size_t cap, void *out, size_t *ret)) {
    if (!ISOBJ(c, MAGIC_CTX)) return CL_INVALID_CONTEXT;
    switch (what) {
    case CL_CONTEXT_REFERENCE_COUNT: INFO(cl_uint, (cl_uint)atomic_load(&c->ref));
    case CL_CONTEXT_NUM_DEVICES: INFO(cl_uint, c->ndev);
    case CL_CONTEXT_DEVICES: return info(c->dev, c->ndev * sizeof *c->dev, cap, out, ret);
    case CL_CONTEXT_PROPERTIES: return info(c->props, c->nprops * sizeof *c->props, cap, out, ret);
    }
    return CL_INVALID_VALUE;
}

static cl_int cb_add(Callback **list, void (*fn)(void), void *user, cl_int type) {
    Callback *b;
    if (!fn) return CL_INVALID_VALUE;
    if (!(b = malloc(sizeof *b))) return CL_OUT_OF_HOST_MEMORY;
    b->fn = fn; b->user = user; b->type = type;
    pthread_mutex_lock(&G);
    b->next = *list; /* the last one added is called first */
    *list = b;
    pthread_mutex_unlock(&G);
    return CL_SUCCESS;
}

API(cl_int, clSetContextDestructorCallback, (cl_context c, void (CL_CALLBACK *fn)(cl_context, void *), void *user)) {
    if (!ISOBJ(c, MAGIC_CTX)) return CL_INVALID_CONTEXT;
    return cb_add(&c->destroy, (void (*)(void))fn, user, 0);
}
