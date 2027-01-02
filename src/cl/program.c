/* Programs: compiling, linking, and binaries, which contain preprocessed
   source text, so that they work on any version of rhea and any device. */

typedef struct { void (*fn)(void *); void *arg; } BigCall;
static void *big_thread(void *p) { BigCall *b = p; b->fn(b->arg); return NULL; }

static void on_big_stack(void (*fn)(void *), void *arg) { /* the compilers need more stack than a program's thread may have */
    pthread_attr_t a;
    pthread_t t;
    BigCall b;
    b.fn = fn; b.arg = arg;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, (size_t)64 << 20);
    if (pthread_create(&t, &a, big_thread, &b)) fn(arg); else pthread_join(t, NULL);
    pthread_attr_destroy(&a);
}

static void build_keep(cl_device_id d, Build *b) {
    Text t = {0};
    int i;
    put(&t, "                        ", 24); /* see store_write */
    put_s(&t, b->log);
    put_n(&t, b->npre);
    for (i = 0; i < b->npre; i++) put_s(&t, b->pre[i]);
    mod_put(b->mod, &t);
    d->ops->keep(d, b->native, &t);
    store_write(b->name, &t);
    free(t.p);
}

static void build_clear(cl_device_id d, Build *b) {
    int i;
    if (b->native && *b->name && ((NativeHead *)b->native)->grown) build_keep(d, b); /* there is more code now */
    if (b->native) d->ops->unbuild(d, b->native);
    if (b->vars) rhea_clReleaseMemObject(b->vars);
    mod_free(b->mod);
    for (i = 0; i < b->npre; i++) free(b->pre[i]);
    free(b->pre); free(b->options); free(b->log);
    memset(b, 0, sizeof *b);
    b->status = CL_BUILD_NONE;
}

static int build_add(Build *b, char *text) { /* takes text over */
    char **p = realloc(b->pre, (size_t)(b->npre + 1) * sizeof *p);
    if (!p || !text) { if (p) b->pre = p; free(text); return -1; }
    b->pre = p;
    p[b->npre++] = text;
    return 0;
}

static char *options_of(const Build *b) { /* only those for the language, for texts whose macros are expanded already; malloced */
    Text opt = {0};
    const char *s = b->options ? b->options : "";
    text_f(&opt, "%s", "");
    while (*s) {
        size_t l;
        while (*s == ' ') s++;
        l = strcspn(s, " ");
        if (!strncmp(s, "-cl-", 4)) text_f(&opt, "%.*s ", (int)l, s);
        s += l;
    }
    return opt.p;
}

typedef struct {
    cl_device_id dev;
    Build *b;
    const char *src;           /* or NULL, to use b->pre */
    const rh_Header *headers; int nheaders;
    cl_program_binary_type want;
    int ok;
} Job;

static void build_options(cl_device_id d, rh_Options *o) {
    const char *soft = getenv("RHEA_SOFT_MATH");
    memset(o, 0, sizeof *o);
    o->target = d->host ? RH_CPU : RH_GPU;
    o->weak_div = d->weak;
    o->no_double = d->nodouble;
    o->waves = d->subgroups;
    o->flatom = d->flatom;
    o->flush32 = d->flush;
    o->simd = d->simd;
    o->soft_math = o->simd || (soft && *soft == '1');
}

static int build_find(Job *j) { /* is it in the store? */
    Build *b = j->b;
    size_t n;
    char *file = store_read(b->name, &n);
    const char *log;
    In in = {0};
    int i, count, had = b->npre;
    if (!file) return 0;
    in.p = file + 24;
    in.n = n - 24;
    log = get_s(&in);
    count = get_i(&in, 1 << 20);
    for (i = 0; i < count && !in.bad; i++) { const char *s = get_s(&in); if (!had && (!s || build_add(b, strdup(s)))) in.bad = 1; }
    b->mod = mod_get(&in);
    if (!b->mod || j->dev->ops->load(j->dev, b->mod, &in, &b->native) != CL_SUCCESS) {
        mod_free(b->mod);
        b->mod = NULL;
        while (b->npre > had) free(b->pre[--b->npre]);
        free(file);
        return 0;
    }
    ((Kept *)b->mod)->file = file;
    ((Kept *)b->mod)->b = b;
    ((Kept *)b->mod)->dev = j->dev;
    b->log = log ? strdup(log) : NULL;
    if (getenv("RHEA_DEBUG")) fprintf(stderr, "rhea: program %s is from the cache\n", b->name);
    return 1;
}

static void build_run(void *arg) {
    Job *j = arg;
    Build *b = j->b;
    rh_Options o;
    Text log = {0};
    char *l = NULL;
    const char *one = j->src, *const *src = j->src ? &one : (const char *const *)b->pre;
    int nsrc = j->src ? 1 : b->npre;
    build_options(j->dev, &o);
    o.check_only = j->want != CL_PROGRAM_BINARY_TYPE_EXECUTABLE;
    o.options = b->options;
    o.headers = j->headers;
    o.nheaders = j->nheaders;
    j->ok = 0;
    b->name[0] = 0;
    if (!store_name(j->dev, &o, src, nsrc, b->name) && build_find(j)) { j->ok = 1; b->type = j->want; b->status = CL_BUILD_SUCCESS; return; }
    b->mod = rh_compile(&o, src, nsrc, &l);
    if (l) { text_f(&log, "%s", l); free(l); }
    if (b->mod) {
        if (j->src && build_add(b, rh_preprocess(&o, j->src, NULL))) j->ok = 0;
        else if (j->want == CL_PROGRAM_BINARY_TYPE_EXECUTABLE) j->ok = j->dev->ops->build(j->dev, b->mod, &b->native, &log) == CL_SUCCESS;
        else j->ok = 1;
    }
    b->log = log.p;
    b->type = j->ok ? j->want : CL_PROGRAM_BINARY_TYPE_NONE;
    b->status = j->ok ? CL_BUILD_SUCCESS : CL_BUILD_ERROR;
    if (j->ok && *b->name) build_keep(j->dev, b);
}

/* The whole of a module that came from the store, compiled again, for code that nobody needed before. */
typedef struct { Kept *k; rh_Module *m; } Again;
static void again_run(void *arg) {
    Again *a = arg;
    rh_Options o;
    char *opt = options_of(a->k->b), *l = NULL;
    build_options(a->k->dev, &o);
    o.options = opt;
    a->m = rh_compile(&o, (const char *const *)a->k->b->pre, a->k->b->npre, &l);
    free(opt);
    free(l);
}
static rh_Module *mod_again(rh_Module *m) { Again a; a.k = (Kept *)m; a.m = NULL; on_big_stack(again_run, &a); return a.m; }

static cl_program prog_new(cl_context c) {
    cl_program p = obj_new(sizeof *p, MAGIC_PROG);
    int i;
    if (!p) return NULL;
    p->ctx = c;
    for (i = 0; i < MAXDEV; i++) p->build[i].status = CL_BUILD_NONE;
    pthread_mutex_init(&p->lock, NULL);
    rhea_clRetainContext(c);
    return p;
}

static int prog_dev(cl_program p, cl_device_id d) { cl_uint i; for (i = 0; i < p->ndev; i++) if (p->dev[i] == d) return (int)i; return -1; }

API(cl_program, clCreateProgramWithSource, (cl_context c, cl_uint n, const char **strs, const size_t *lens, cl_int *err)) {
    cl_program p;
    size_t total = 0, at = 0;
    cl_uint i;
    if (!ISOBJ(c, MAGIC_CTX)) FAIL(CL_INVALID_CONTEXT);
    if (!n || !strs) FAIL(CL_INVALID_VALUE);
    for (i = 0; i < n; i++) { if (!strs[i]) FAIL(CL_INVALID_VALUE); total += lens && lens[i] ? lens[i] : strlen(strs[i]); }
    if (!(p = prog_new(c))) FAIL(CL_OUT_OF_HOST_MEMORY);
    if (!(p->src = malloc(total + 1))) { rhea_clReleaseProgram(p); FAIL(CL_OUT_OF_HOST_MEMORY); }
    for (i = 0; i < n; i++) { size_t l = lens && lens[i] ? lens[i] : strlen(strs[i]); memcpy(p->src + at, strs[i], l); at += l; }
    p->src[total] = 0;
    p->ndev = c->ndev;
    memcpy(p->dev, c->dev, sizeof p->dev);
    if (err) *err = CL_SUCCESS;
    return p;
}

static const char binmagic[8] = {'R', 'H', 'E', 'A', 'B', 'I', 'N', '1'};

/* The binary of one device: magic, type, number of texts, then the options and
   the texts, each with its length. */
static size_t bin_write(Build *b, unsigned char *out) {
    size_t n = 0;
    uint32_t v;
    int i;
    char *opt;
    if (!b->npre) return 0;
    if (!(opt = options_of(b))) return 0;
#define PUT(p, k) do { if (out) memcpy(out + n, (p), (k)); n += (k); } while (0)
    PUT(binmagic, 8);
    v = b->type; PUT(&v, 4);
    v = (uint32_t)b->npre; PUT(&v, 4);
    v = (uint32_t)strlen(opt); PUT(&v, 4); PUT(opt, v);
    for (i = 0; i < b->npre; i++) { v = (uint32_t)strlen(b->pre[i]); PUT(&v, 4); PUT(b->pre[i], v); }
#undef PUT
    free(opt);
    return n;
}

static int bin_read(Build *b, const unsigned char *in, size_t len) {
    size_t n = 8;
    uint32_t v, type, count, i;
    if (len < 20 || memcmp(in, binmagic, 8)) return -1;
#define GET(x) do { if (len - n < 4) return -1; memcpy(&(x), in + n, 4); n += 4; } while (0)
    GET(type); GET(count);
    if (type != CL_PROGRAM_BINARY_TYPE_EXECUTABLE && type != CL_PROGRAM_BINARY_TYPE_COMPILED_OBJECT && type != CL_PROGRAM_BINARY_TYPE_LIBRARY) return -1;
    for (i = 0; i <= count; i++) {
        char *s;
        GET(v);
        if (len - n < v || !(s = malloc((size_t)v + 1))) return -1;
        memcpy(s, in + n, v);
        s[v] = 0;
        n += v;
        if (!i) b->options = s; else if (build_add(b, s)) return -1;
    }
#undef GET
    b->type = type;
    return n == len ? 0 : -1;
}

API(cl_program, clCreateProgramWithBinary, (cl_context c, cl_uint n, const cl_device_id *dev, const size_t *lens, const unsigned char **bins, cl_int *status, cl_int *err)) {
    cl_program p;
    cl_uint i;
    cl_int bad = CL_SUCCESS;
    if (!ISOBJ(c, MAGIC_CTX)) FAIL(CL_INVALID_CONTEXT);
    if (!n || !dev || !lens || !bins) FAIL(CL_INVALID_VALUE);
    for (i = 0; i < n; i++) if (!ctx_has(c, dev[i])) FAIL(CL_INVALID_DEVICE);
    if (!(p = prog_new(c))) FAIL(CL_OUT_OF_HOST_MEMORY);
    p->frombinary = 1;
    for (i = 0; i < n; i++) {
        cl_int s = !lens[i] || !bins[i] ? CL_INVALID_VALUE : bin_read(&p->build[p->ndev], bins[i], lens[i]) ? CL_INVALID_BINARY : CL_SUCCESS;
        if (status) status[i] = s;
        if (s) bad = s;
        p->dev[p->ndev++] = dev[i];
    }
    if (bad) { rhea_clReleaseProgram(p); FAIL(bad); }
    if (err) *err = CL_SUCCESS;
    return p;
}

API(cl_program, clCreateProgramWithBuiltInKernels, (cl_context c, cl_uint n, const cl_device_id *dev, const char *names, cl_int *err)) {
    cl_uint i;
    if (!ISOBJ(c, MAGIC_CTX)) FAIL(CL_INVALID_CONTEXT);
    if (!n || !dev || !names) FAIL(CL_INVALID_VALUE);
    for (i = 0; i < n; i++) if (!ctx_has(c, dev[i])) FAIL(CL_INVALID_DEVICE);
    FAIL(CL_INVALID_VALUE); /* there are none */
}
API(cl_program, clCreateProgramWithIL, (cl_context c, const void *il, size_t n, cl_int *err)) {
    cl_program p;
    int count;
    if (!ISOBJ(c, MAGIC_CTX)) FAIL(CL_INVALID_CONTEXT);
    if (!il || !n || (count = rh_spirv_specs(il, n, NULL, 0)) < 0) FAIL(CL_INVALID_VALUE);
    if (!(p = prog_new(c))) FAIL(CL_OUT_OF_HOST_MEMORY);
    p->il = malloc(n);
    p->spec = calloc((size_t)count + 1, sizeof *p->spec);
    if (!p->il || !p->spec) { rhea_clReleaseProgram(p); FAIL(CL_OUT_OF_HOST_MEMORY); }
    memcpy(p->il, il, n);
    p->nil = n;
    p->nspec = rh_spirv_specs(il, n, p->spec, count);
    p->ndev = c->ndev;
    memcpy(p->dev, c->dev, sizeof p->dev);
    if (err) *err = CL_SUCCESS;
    return p;
}
static void il_read(void *arg) { cl_program p = arg; free(p->src); free(p->illog); p->illog = NULL; p->src = rh_read_spirv(p->il, p->nil, p->spec, p->nspec, &p->illog); }

API(cl_int, clRetainProgram, (cl_program p)) { if (!ISOBJ(p, MAGIC_PROG)) return CL_INVALID_PROGRAM; atomic_fetch_add(&p->ref, 1); return CL_SUCCESS; }
API(cl_int, clReleaseProgram, (cl_program p)) {
    Callback *b, *n;
    cl_context c;
    cl_uint i;
    if (!ISOBJ(p, MAGIC_PROG)) return CL_INVALID_PROGRAM;
    if (atomic_fetch_sub(&p->ref, 1) > 1) return CL_SUCCESS;
    for (b = p->destroy; b; b = n) { n = b->next; ((void (CL_CALLBACK *)(cl_program, void *))b->fn)(p, b->user); free(b); }
    p->magic = 0;
    for (i = 0; i < p->ndev; i++) build_clear(p->dev[i], &p->build[i]);
    pthread_mutex_destroy(&p->lock);
    c = p->ctx;
    free(p->src); free(p->il); free(p->spec); free(p->illog);
    free(p);
    return rhea_clReleaseContext(c);
}
API(cl_int, clSetProgramReleaseCallback, (cl_program p, void (CL_CALLBACK *fn)(cl_program, void *), void *user)) { (void)fn; (void)user; return ISOBJ(p, MAGIC_PROG) ? CL_INVALID_OPERATION : CL_INVALID_PROGRAM; }
API(cl_int, clSetProgramSpecializationConstant, (cl_program p, cl_uint id, size_t n, const void *v)) {
    int i, found = 0;
    if (!ISOBJ(p, MAGIC_PROG) || !p->il) return CL_INVALID_PROGRAM;
    for (i = 0; i < p->nspec; i++) if (p->spec[i].id == id) {
        if (!v || n != p->spec[i].size) return CL_INVALID_VALUE;
        found = 1;
        pthread_mutex_lock(&p->lock);
        p->spec[i].value = 0;
        memcpy(&p->spec[i].value, v, n);
        p->spec[i].set = 1;
        pthread_mutex_unlock(&p->lock);
    }
    return found ? CL_SUCCESS : CL_INVALID_SPEC_ID;
}

static cl_int prog_devices(cl_program p, cl_uint n, const cl_device_id *dev, int *idx, cl_uint *count) {
    cl_uint i;
    if ((n != 0) != (dev != NULL)) return CL_INVALID_VALUE;
    *count = n ? n : p->ndev;
    if (n > MAXDEV) return CL_INVALID_VALUE;
    for (i = 0; i < *count; i++) if ((idx[i] = n ? prog_dev(p, dev[i]) : (int)i) < 0) return CL_INVALID_DEVICE;
    return CL_SUCCESS;
}

static cl_int prog_compile(cl_program p, cl_uint n, const cl_device_id *dev, const char *options, const rh_Header *h, int nh, cl_program_binary_type want) {
    int idx[MAXDEV];
    cl_uint count, i;
    cl_int e = prog_devices(p, n, dev, idx, &count);
    if (e) return e;
    if (rh_check_options(options)) return want == CL_PROGRAM_BINARY_TYPE_EXECUTABLE ? CL_INVALID_BUILD_OPTIONS : CL_INVALID_COMPILER_OPTIONS;
    if (atomic_load(&p->kernels)) return CL_INVALID_OPERATION;
    if (!p->src && !p->il && !p->frombinary) return CL_INVALID_OPERATION;
    pthread_mutex_lock(&p->lock);
    if (p->il) on_big_stack(il_read, p);
    for (i = 0; i < count; i++) {
        Build *b = &p->build[idx[i]];
        Job j;
        memset(&j, 0, sizeof j);
        if (p->src || p->il) {
            build_clear(p->dev[idx[i]], b);
            b->options = strdup(options ? options : "");
        } else if (b->status == CL_BUILD_SUCCESS) continue;
        else if (b->type != CL_PROGRAM_BINARY_TYPE_EXECUTABLE || want != b->type) { e = CL_INVALID_OPERATION; continue; }
        b->status = CL_BUILD_IN_PROGRESS;
        j.dev = p->dev[idx[i]]; j.b = b; j.src = p->src; j.headers = h; j.nheaders = nh; j.want = want;
        if (p->il && !p->src) { b->log = p->illog ? strdup(p->illog) : NULL; b->status = CL_BUILD_ERROR; }
        else on_big_stack(build_run, &j);
        if (!j.ok) e = want == CL_PROGRAM_BINARY_TYPE_EXECUTABLE ? CL_BUILD_PROGRAM_FAILURE : CL_COMPILE_PROGRAM_FAILURE;
    }
    pthread_mutex_unlock(&p->lock);
    return e;
}

typedef void (CL_CALLBACK *ProgFn)(cl_program, void *);

API(cl_int, clBuildProgram, (cl_program p, cl_uint n, const cl_device_id *dev, const char *options, ProgFn fn, void *user)) {
    cl_int e;
    if (!ISOBJ(p, MAGIC_PROG)) return CL_INVALID_PROGRAM;
    if (!fn && user) return CL_INVALID_VALUE;
    e = prog_compile(p, n, dev, options, NULL, 0, CL_PROGRAM_BINARY_TYPE_EXECUTABLE);
    if (fn && (!e || e == CL_BUILD_PROGRAM_FAILURE)) { fn(p, user); return CL_SUCCESS; }
    return e;
}

API(cl_int, clCompileProgram, (cl_program p, cl_uint n, const cl_device_id *dev, const char *options, cl_uint nh, const cl_program *hp, const char **hn, ProgFn fn, void *user)) {
    rh_Header *h = NULL;
    cl_uint i;
    cl_int e;
    if (!ISOBJ(p, MAGIC_PROG)) return CL_INVALID_PROGRAM;
    if ((!fn && user) || (nh != 0) != (hp != NULL) || (nh != 0) != (hn != NULL)) return CL_INVALID_VALUE;
    if (!p->src && !p->il) return CL_INVALID_OPERATION;
    for (i = 0; i < nh; i++) if (!ISOBJ(hp[i], MAGIC_PROG) || !hp[i]->src || !hn[i]) return CL_INVALID_PROGRAM;
    if (nh && !(h = calloc(nh, sizeof *h))) return CL_OUT_OF_HOST_MEMORY;
    for (i = 0; i < nh; i++) { h[i].name = hn[i]; h[i].text = hp[i]->src; }
    e = prog_compile(p, n, dev, options, h, (int)nh, CL_PROGRAM_BINARY_TYPE_COMPILED_OBJECT);
    free(h);
    if (fn && (!e || e == CL_COMPILE_PROGRAM_FAILURE)) { fn(p, user); return CL_SUCCESS; }
    return e;
}

API(cl_program, clLinkProgram, (cl_context c, cl_uint n, const cl_device_id *dev, const char *options, cl_uint np, const cl_program *in, ProgFn fn, void *user, cl_int *err)) {
    cl_program p;
    cl_uint i, k, count = 0;
    cl_int e = CL_SUCCESS;
    cl_program_binary_type want = options && strstr(options, "-create-library") ? CL_PROGRAM_BINARY_TYPE_LIBRARY : CL_PROGRAM_BINARY_TYPE_EXECUTABLE;
    if (!ISOBJ(c, MAGIC_CTX)) FAIL(CL_INVALID_CONTEXT);
    if ((n != 0) != (dev != NULL) || !np || !in || (!fn && user)) FAIL(CL_INVALID_VALUE);
    for (i = 0; i < np; i++) if (!ISOBJ(in[i], MAGIC_PROG)) FAIL(CL_INVALID_PROGRAM);
    for (i = 0; i < n; i++) if (!ctx_has(c, dev[i])) FAIL(CL_INVALID_DEVICE);
    if (rh_check_options(options)) FAIL(CL_INVALID_LINKER_OPTIONS);
    if (!n) { n = c->ndev; dev = c->dev; }
    if (!(p = prog_new(c))) FAIL(CL_OUT_OF_HOST_MEMORY);
    for (k = 0; k < n; k++) {
        Build *b = &p->build[p->ndev];
        Text opt = {0};
        Job j;
        cl_uint have = 0;
        for (i = 0; i < np; i++) { int x = prog_dev(in[i], dev[k]); if (x >= 0 && (in[i]->build[x].type == CL_PROGRAM_BINARY_TYPE_COMPILED_OBJECT || in[i]->build[x].type == CL_PROGRAM_BINARY_TYPE_LIBRARY)) have++; }
        if (!have) continue;
        if (have < np) { rhea_clReleaseProgram(p); FAIL(CL_INVALID_OPERATION); }
        p->dev[p->ndev++] = dev[k];
        count++;
        text_f(&opt, "%s", options ? options : "");
        for (i = 0; i < np; i++) {
            Build *q = &in[i]->build[prog_dev(in[i], dev[k])];
            const char *s = q->options ? q->options : "";
            int t;
            for (t = 0; t < q->npre; t++) build_add(b, strdup(q->pre[t]));
            while (*s) { size_t l; while (*s == ' ') s++; l = strcspn(s, " "); if (!strncmp(s, "-cl-", 4)) text_f(&opt, " %.*s", (int)l, s); s += l; }
        }
        b->options = opt.p;
        memset(&j, 0, sizeof j);
        j.dev = dev[k]; j.b = b; j.want = want;
        on_big_stack(build_run, &j);
        if (!j.ok) e = CL_LINK_PROGRAM_FAILURE;
    }
    if (!count) { rhea_clReleaseProgram(p); FAIL(CL_INVALID_OPERATION); }
    if (err) *err = e;
    if (fn) fn(p, user);
    return p;
}

API(cl_int, clUnloadCompiler, (void)) { return CL_SUCCESS; }
API(cl_int, clUnloadPlatformCompiler, (cl_platform_id p)) { return p == &platform ? CL_SUCCESS : CL_INVALID_PLATFORM; }

static rh_Module *prog_module(cl_program p) { cl_uint i; for (i = 0; i < p->ndev; i++) if (p->build[i].native) return p->build[i].mod; return NULL; }

API(cl_int, clGetProgramInfo, (cl_program p, cl_program_info what, size_t cap, void *out, size_t *ret)) {
    size_t sizes[MAXDEV];
    cl_uint i;
    if (!ISOBJ(p, MAGIC_PROG)) return CL_INVALID_PROGRAM;
    switch (what) {
    case CL_PROGRAM_REFERENCE_COUNT: INFO(cl_uint, (cl_uint)atomic_load(&p->ref));
    case CL_PROGRAM_CONTEXT: INFO(cl_context, p->ctx);
    case CL_PROGRAM_NUM_DEVICES: INFO(cl_uint, p->ndev);
    case CL_PROGRAM_DEVICES: return info(p->dev, p->ndev * sizeof *p->dev, cap, out, ret);
    case CL_PROGRAM_SOURCE: INFOS(p->src && !p->il ? p->src : "");
    case CL_PROGRAM_IL: return info(p->il, p->nil, cap, out, ret);
    case CL_PROGRAM_BINARY_SIZES: for (i = 0; i < p->ndev; i++) sizes[i] = bin_write(&p->build[i], NULL); return info(sizes, p->ndev * sizeof *sizes, cap, out, ret);
    case CL_PROGRAM_BINARIES:
        if (out && cap < p->ndev * sizeof(void *)) return CL_INVALID_VALUE;
        if (out) for (i = 0; i < p->ndev; i++) if (((unsigned char **)out)[i]) bin_write(&p->build[i], ((unsigned char **)out)[i]);
        if (ret) *ret = p->ndev * sizeof(void *);
        return CL_SUCCESS;
    case CL_PROGRAM_NUM_KERNELS: { rh_Module *m = prog_module(p); if (!m) return CL_INVALID_PROGRAM_EXECUTABLE; INFO(size_t, (size_t)m->nkernel); }
    case CL_PROGRAM_KERNEL_NAMES: {
        rh_Module *m = prog_module(p);
        Text t = {0};
        cl_int e;
        int k;
        if (!m) return CL_INVALID_PROGRAM_EXECUTABLE;
        text_f(&t, "%s", "");
        for (k = 0; k < m->nkernel; k++) text_f(&t, "%s%s", k ? ";" : "", m->kernel[k].name);
        e = info(t.p, t.n + 1, cap, out, ret);
        free(t.p);
        return e;
    }
    case CL_PROGRAM_SCOPE_GLOBAL_CTORS_PRESENT: case CL_PROGRAM_SCOPE_GLOBAL_DTORS_PRESENT: INFO(cl_bool, CL_FALSE);
    }
    return CL_INVALID_VALUE;
}

API(cl_int, clGetProgramBuildInfo, (cl_program p, cl_device_id d, cl_program_build_info what, size_t cap, void *out, size_t *ret)) {
    int i;
    Build *b;
    if (!ISOBJ(p, MAGIC_PROG)) return CL_INVALID_PROGRAM;
    if ((i = prog_dev(p, d)) < 0) return CL_INVALID_DEVICE;
    b = &p->build[i];
    switch (what) {
    case CL_PROGRAM_BUILD_STATUS: INFO(cl_build_status, b->status);
    case CL_PROGRAM_BUILD_OPTIONS: INFOS(b->options ? b->options : "");
    case CL_PROGRAM_BUILD_LOG: INFOS(b->log ? b->log : "");
    case CL_PROGRAM_BINARY_TYPE: INFO(cl_program_binary_type, b->type);
    case CL_PROGRAM_BUILD_GLOBAL_VARIABLE_TOTAL_SIZE: INFO(size_t, b->mod ? b->mod->nvars : 0);
    }
    return CL_INVALID_VALUE;
}
