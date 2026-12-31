/* Images and samplers. The pixels are in ordinary memory, in rows, as in the program's
   own arrays; kernels get the address of an rh_Image, which says where and what they are. */


/* ---- formats ---- */

static const cl_channel_order img_orders[] = {CL_RGBA, CL_R, CL_RG, CL_A, CL_RA, CL_Rx, CL_RGx, CL_BGRA, CL_ARGB, CL_ABGR, CL_INTENSITY, CL_LUMINANCE, CL_RGB, CL_RGBx, CL_DEPTH, CL_sRGBA, CL_sBGRA};
static const cl_channel_type img_types[] = {CL_UNORM_INT8, CL_UNORM_INT16, CL_SNORM_INT8, CL_SNORM_INT16, CL_SIGNED_INT8, CL_SIGNED_INT16, CL_SIGNED_INT32, CL_UNSIGNED_INT8, CL_UNSIGNED_INT16, CL_UNSIGNED_INT32,
    CL_HALF_FLOAT, CL_FLOAT, CL_UNORM_SHORT_565, CL_UNORM_SHORT_555, CL_UNORM_INT_101010};

static int fmt_channel(cl_channel_type t) { /* bytes of a number, or -bytes of a pixel for packed formats; 0: unknown */
    switch (t) {
    case CL_SNORM_INT8: case CL_UNORM_INT8: case CL_SIGNED_INT8: case CL_UNSIGNED_INT8: return 1;
    case CL_SNORM_INT16: case CL_UNORM_INT16: case CL_SIGNED_INT16: case CL_UNSIGNED_INT16: case CL_HALF_FLOAT: return 2;
    case CL_SIGNED_INT32: case CL_UNSIGNED_INT32: case CL_FLOAT: return 4;
    case CL_UNORM_SHORT_565: case CL_UNORM_SHORT_555: return -2;
    case CL_UNORM_INT_101010: return -4;
    }
    return 0;
}
static int fmt_count(cl_channel_order o) { /* the numbers of a pixel in memory */
    switch (o) {
    case CL_R: case CL_A: case CL_INTENSITY: case CL_LUMINANCE: case CL_Rx: case CL_DEPTH: return 1;
    case CL_RG: case CL_RA: case CL_RGx: return 2;
    case CL_RGB: case CL_RGBx: case CL_RGBA: case CL_BGRA: case CL_ARGB: case CL_ABGR: case CL_sRGBA: case CL_sBGRA: return 4;
    }
    return 0;
}
static size_t fmt_size(const cl_image_format *f) { int c = fmt_channel(f->image_channel_data_type); return c < 0 ? (size_t)-c : (size_t)(c * fmt_count(f->image_channel_order)); }

static int fmt_ok(const cl_image_format *f) { /* 1: for reading only; 2: for all */
    cl_channel_type t = f->image_channel_data_type;
    int packed = fmt_channel(t) < 0, byte = fmt_channel(t) == 1, real = t == CL_FLOAT || t == CL_HALF_FLOAT || t == CL_UNORM_INT8 || t == CL_UNORM_INT16 || t == CL_SNORM_INT8 || t == CL_SNORM_INT16;
    if (!fmt_channel(t)) return 0;
    switch (f->image_channel_order) {
    case CL_R: case CL_A: case CL_RG: case CL_RA: case CL_RGBA: case CL_Rx: case CL_RGx: return packed ? 0 : 2;
    case CL_BGRA: case CL_ARGB: case CL_ABGR: return byte ? 2 : 0;
    case CL_INTENSITY: case CL_LUMINANCE: return real ? 2 : 0;
    case CL_RGB: case CL_RGBx: return packed ? 2 : 0;
    case CL_DEPTH: return t == CL_FLOAT || t == CL_UNORM_INT16 ? 2 : 0;
    case CL_sRGBA: case CL_sBGRA: return t == CL_UNORM_INT8 ? 1 : 0;
    }
    return 0;
}
static int fmt_known(const cl_image_format *f) { /* is it one of those that the headers define, in a combination that may exist? */
    cl_channel_order o = f->image_channel_order;
    cl_channel_type t = f->image_channel_data_type;
    if (o < CL_R || o > CL_ABGR || t < CL_SNORM_INT8 || t > CL_UNORM_INT_101010_2) return 0;
    if ((o == CL_RGB || o == CL_RGBx) != (fmt_channel(t) < 0)) return 0;
    return 1;
}

API(cl_int, clGetSupportedImageFormats, (cl_context c, cl_mem_flags f, cl_mem_object_type t, cl_uint n, cl_image_format *out, cl_uint *num)) {
    size_t i, j;
    cl_uint k = 0;
    if (!ISOBJ(c, MAGIC_CTX)) return CL_INVALID_CONTEXT;
    if (mem_flags(f & ~(cl_mem_flags)CL_MEM_KERNEL_READ_AND_WRITE) || t < CL_MEM_OBJECT_IMAGE2D || t > CL_MEM_OBJECT_IMAGE1D_BUFFER || (out && !n)) return CL_INVALID_VALUE;
    for (i = 0; i < sizeof img_orders / sizeof *img_orders; i++) for (j = 0; j < sizeof img_types / sizeof *img_types; j++) {
        cl_image_format x;
        x.image_channel_order = img_orders[i]; x.image_channel_data_type = img_types[j];
        if (fmt_ok(&x) < (f & CL_MEM_READ_ONLY && !(f & CL_MEM_KERNEL_READ_AND_WRITE) ? 1 : 2)) continue;
        if (x.image_channel_order == CL_DEPTH && t != CL_MEM_OBJECT_IMAGE2D && t != CL_MEM_OBJECT_IMAGE2D_ARRAY) continue;
        if (out && k < n) out[k] = x;
        k++;
    }
    if (num) *num = k;
    return CL_SUCCESS;
}

static uint32_t img_round(double v, double most, double least) { return (uint32_t)(int32_t)rint(v < least || v != v ? least : v > most ? most : v); }

static uint32_t img_half(float f) { /* rounds to even */
    union { float f; uint32_t u; } v;
    uint32_t s, m;
    int e;
    v.f = f;
    s = v.u >> 16 & 0x8000; e = (int)(v.u >> 23 & 255); m = v.u & 0x7fffff;
    if (e == 255) return s | 0x7c00 | (m ? 0x200 | m >> 13 : 0);
    e -= 112;
    if (e >= 31) return s | 0x7c00;
    if (e <= 0) { int k = 14 - e; if (k > 24) return s; m |= 0x800000; return s | ((m >> k) + ((m >> (k - 1) & 1) && ((m & ((1u << (k - 1)) - 1)) || (m >> k & 1)))); }
    return s | (((uint32_t)e << 10 | m >> 13) + ((m >> 12 & 1) && ((m & 0xfff) || (m >> 13 & 1))));
}

/* A colour, of four numbers, as a pixel. */
static void img_pack(const cl_image_format *f, const void *color, char *out) {
    cl_channel_order o = f->image_channel_order;
    cl_channel_type t = f->image_channel_data_type;
    static const uint8_t at[4][4] = {{0, 1, 2, 3}, {2, 1, 0, 3}, {3, 0, 1, 2}, {3, 2, 1, 0}};
    const uint8_t *from = at[o == CL_BGRA || o == CL_sBGRA ? 1 : o == CL_ARGB ? 2 : o == CL_ABGR ? 3 : 0];
    int i, n = fmt_count(o);
    float c[4];
    uint32_t u[4], v[4];
    memcpy(c, color, sizeof c);
    memcpy(u, color, sizeof u);
    if (o == CL_sRGBA || o == CL_sBGRA) for (i = 0; i < 3; i++) { double x = c[i] <= 0 || c[i] != c[i] ? 0 : c[i] > 1 ? 1 : c[i]; c[i] = (float)(x < 0.0031308 ? 12.92 * x : 1.055 * pow(x, 1 / 2.4) - 0.055); }
    for (i = 0; i < 4; i++) {
        int k = o == CL_A ? 3 : o == CL_RA && i == 1 ? 3 : from[i];
        switch (t) {
        case CL_UNORM_INT8: v[i] = img_round((double)c[k] * 255, 255, 0); break;
        case CL_UNORM_INT16: v[i] = img_round((double)c[k] * 65535, 65535, 0); break;
        case CL_SNORM_INT8: v[i] = img_round((double)c[k] * 127, 127, -127); break;
        case CL_SNORM_INT16: v[i] = img_round((double)c[k] * 32767, 32767, -32767); break;
        case CL_HALF_FLOAT: v[i] = img_half(c[k]); break;
        case CL_SIGNED_INT8: v[i] = (uint32_t)((int32_t)u[k] < -128 ? -128 : (int32_t)u[k] > 127 ? 127 : (int32_t)u[k]); break;
        case CL_SIGNED_INT16: v[i] = (uint32_t)((int32_t)u[k] < -32768 ? -32768 : (int32_t)u[k] > 32767 ? 32767 : (int32_t)u[k]); break;
        case CL_UNSIGNED_INT8: v[i] = u[k] > 255 ? 255 : u[k]; break;
        case CL_UNSIGNED_INT16: v[i] = u[k] > 65535 ? 65535 : u[k]; break;
        case CL_UNORM_SHORT_565: v[i] = img_round((double)c[k] * (i == 1 ? 63 : 31), i == 1 ? 63 : 31, 0); break;
        case CL_UNORM_SHORT_555: v[i] = img_round((double)c[k] * 31, 31, 0); break;
        case CL_UNORM_INT_101010: v[i] = img_round((double)c[k] * 1023, 1023, 0); break;
        default: v[i] = u[k];
        }
    }
    if (t == CL_UNORM_SHORT_565 || t == CL_UNORM_SHORT_555) { uint16_t x = (uint16_t)(v[0] << (t == CL_UNORM_SHORT_565 ? 11 : 10) | v[1] << 5 | v[2]); memcpy(out, &x, 2); return; }
    if (t == CL_UNORM_INT_101010) { uint32_t x = v[0] << 20 | v[1] << 10 | v[2]; memcpy(out, &x, 4); return; }
    for (i = 0; i < n; i++) memcpy(out + i * fmt_channel(t), &v[i], (size_t)fmt_channel(t)); /* the low bytes come first */
}

/* ---- objects ---- */

/* The address of the description of an image on a device, whose pixels are valid there. */
static cl_int img_on(cl_mem m, cl_device_id d, int write, uint64_t *addr) {
    uint64_t data = 0;
    Image *g = m->img;
    int i = d->index;
    cl_int e = mem_on(m, d, write, &data);
    if (e) return e;
    pthread_mutex_lock(&g->lock);
    if (d->host) { g->d.data = data; *addr = (uint64_t)(uintptr_t)&g->d; }
    else if (!g->on[i]) {
        rh_Image x = g->d;
        x.data = data;
        if (!(e = d->ops->alloc(d, sizeof x, &g->on[i]))) e = d->ops->write(d, g->on[i], &x, sizeof x);
    }
    if (!d->host) *addr = g->on[i];
    pthread_mutex_unlock(&g->lock);
    return e;
}

static void img_free(cl_mem m) {
    cl_uint i;
    if (!m->img) return;
    for (i = 0; i < ndevices; i++) if (m->img->on[i]) devices[i]->ops->free(devices[i], m->img->on[i]);
    pthread_mutex_destroy(&m->img->lock);
    free(m->img);
}

static cl_mem img_new(cl_context c, const cl_mem_properties *props, cl_mem_flags flags, const cl_image_format *f, const cl_image_desc *desc, void *ptr, cl_int *err) {
    const cl_mem_flags access = CL_MEM_READ_WRITE | CL_MEM_WRITE_ONLY | CL_MEM_READ_ONLY, hosts = CL_MEM_HOST_WRITE_ONLY | CL_MEM_HOST_READ_ONLY | CL_MEM_HOST_NO_ACCESS;
    cl_mem m, from;
    cl_mem_object_type t;
    Image *g;
    size_t w, h, n, row, slice, elem, size, tight;
    cl_uint i;
    int fits = 0, is1, isarray;
    if (!ISOBJ(c, MAGIC_CTX)) FAIL(CL_INVALID_CONTEXT);
    if (props && *props) FAIL(CL_INVALID_PROPERTY);
    if (mem_flags(flags)) FAIL(CL_INVALID_VALUE); /* CL_MEM_KERNEL_READ_AND_WRITE is only for the question which formats there are */
    if (!f || !fmt_known(f)) FAIL(CL_INVALID_IMAGE_FORMAT_DESCRIPTOR);
    if (!desc) FAIL(CL_INVALID_IMAGE_DESCRIPTOR);
    t = desc->image_type;
    from = desc->mem_object;
    if (t < CL_MEM_OBJECT_IMAGE2D || t > CL_MEM_OBJECT_IMAGE1D_BUFFER || desc->num_mip_levels || desc->num_samples) FAIL(CL_INVALID_IMAGE_DESCRIPTOR);
    is1 = t == CL_MEM_OBJECT_IMAGE1D || t == CL_MEM_OBJECT_IMAGE1D_ARRAY || t == CL_MEM_OBJECT_IMAGE1D_BUFFER;
    isarray = t == CL_MEM_OBJECT_IMAGE1D_ARRAY || t == CL_MEM_OBJECT_IMAGE2D_ARRAY;
    w = desc->image_width; h = is1 ? 1 : desc->image_height; n = isarray ? desc->image_array_size : t == CL_MEM_OBJECT_IMAGE3D ? desc->image_depth : 1;
    if (!w || !h || !n) FAIL(CL_INVALID_IMAGE_SIZE);
    elem = fmt_size(f);
    if (from) {
        if (!ISOBJ(from, MAGIC_MEM)) FAIL(CL_INVALID_IMAGE_DESCRIPTOR);
        if (from->ctx != c) FAIL(CL_INVALID_CONTEXT);
        if (from->img ? t != CL_MEM_OBJECT_IMAGE2D || from->img->type != CL_MEM_OBJECT_IMAGE2D : t != CL_MEM_OBJECT_IMAGE1D_BUFFER && t != CL_MEM_OBJECT_IMAGE2D) FAIL(CL_INVALID_IMAGE_DESCRIPTOR);
    } else if (t == CL_MEM_OBJECT_IMAGE1D_BUFFER) FAIL(CL_INVALID_IMAGE_DESCRIPTOR);
    if (!fmt_ok(f) || (fmt_ok(f) == 1 && !(flags & CL_MEM_READ_ONLY) && !(from && from->flags & CL_MEM_READ_ONLY)) || (f->image_channel_order == CL_DEPTH && t != CL_MEM_OBJECT_IMAGE2D && t != CL_MEM_OBJECT_IMAGE2D_ARRAY)) {
        if (!(fmt_ok(f) == 1 && from && from->img)) FAIL(CL_IMAGE_FORMAT_NOT_SUPPORTED);
    }
    for (i = 0; i < c->ndev; i++) {
        size_t most = t == CL_MEM_OBJECT_IMAGE1D_BUFFER ? IMG_BUFFER(c->dev[i]) : t == CL_MEM_OBJECT_IMAGE3D ? IMG_W3 : IMG_W2;
        fits |= w <= most && h <= most && n <= (t == CL_MEM_OBJECT_IMAGE3D ? IMG_W3 : IMG_N);
    }
    if (!fits) FAIL(CL_INVALID_IMAGE_SIZE);
    tight = w * elem;
    row = desc->image_row_pitch; slice = desc->image_slice_pitch;
    if (!ptr && !from && (row || slice)) FAIL(CL_INVALID_IMAGE_DESCRIPTOR);
    if (from && from->img) row = 0;
    if (row && (row < tight || row % elem)) FAIL(CL_INVALID_IMAGE_DESCRIPTOR);
    if (!row) row = from && from->img ? (size_t)from->img->d.row : tight;
    if (t != CL_MEM_OBJECT_IMAGE3D && !isarray) slice = 0; /* means nothing */
    if (slice && (slice < row * h || slice % row)) FAIL(CL_INVALID_IMAGE_DESCRIPTOR);
    if (!slice) slice = row * h;
    if ((ptr != NULL) != ((flags & (CL_MEM_USE_HOST_PTR | CL_MEM_COPY_HOST_PTR)) != 0) || (from && ptr)) FAIL(CL_INVALID_HOST_PTR);
    size = slice * n;
    if (from) {
        if (from->img) { /* the same pixels, seen in another way */
            if (w != from->img->desc.image_width || h != from->img->desc.image_height || elem != from->img->d.size) FAIL(CL_INVALID_IMAGE_FORMAT_DESCRIPTOR);
        } else if (size > from->size) FAIL(t == CL_MEM_OBJECT_IMAGE1D_BUFFER ? CL_INVALID_IMAGE_DESCRIPTOR : CL_INVALID_IMAGE_SIZE);
        if (flags & (CL_MEM_USE_HOST_PTR | CL_MEM_ALLOC_HOST_PTR | CL_MEM_COPY_HOST_PTR)) FAIL(CL_INVALID_VALUE);
        if ((from->flags & CL_MEM_WRITE_ONLY && flags & (CL_MEM_READ_WRITE | CL_MEM_READ_ONLY)) || (from->flags & CL_MEM_READ_ONLY && flags & (CL_MEM_READ_WRITE | CL_MEM_WRITE_ONLY))) FAIL(CL_INVALID_VALUE);
        if ((from->flags & CL_MEM_HOST_WRITE_ONLY && flags & CL_MEM_HOST_READ_ONLY) || (from->flags & CL_MEM_HOST_READ_ONLY && flags & CL_MEM_HOST_WRITE_ONLY) || (from->flags & CL_MEM_HOST_NO_ACCESS && flags & (CL_MEM_HOST_READ_ONLY | CL_MEM_HOST_WRITE_ONLY))) FAIL(CL_INVALID_VALUE);
    }
    for (fits = 0, i = 0; i < c->ndev; i++) fits |= size <= c->dev[i]->maxalloc;
    if (!fits) FAIL(CL_MEM_OBJECT_ALLOCATION_FAILURE);
    m = obj_new(sizeof *m, MAGIC_MEM);
    g = calloc(1, sizeof *g);
    if (!m || !g) { free(m); free(g); FAIL(CL_OUT_OF_HOST_MEMORY); }
    m->img = g;
    m->size = size;
    if (from) {
        cl_mem r = mem_root(from);
        m->flags = (flags & access ? flags & access : from->flags & access) | (flags & hosts ? flags & hosts : from->flags & hosts) | (from->flags & (CL_MEM_USE_HOST_PTR | CL_MEM_ALLOC_HOST_PTR | CL_MEM_COPY_HOST_PTR));
        m->parent = r;
        m->origin = from->origin;
        if (r->host_ptr) m->host_ptr = (char *)r->host_ptr + m->origin;
        g->from = from;
        rhea_clRetainMemObject(r);
        rhea_clRetainMemObject(from);
    } else {
        m->flags = flags & access ? flags : flags | CL_MEM_READ_WRITE;
        pthread_mutex_init(&m->lock, NULL);
        if (flags & CL_MEM_USE_HOST_PTR) { m->host = m->host_ptr = ptr; m->hostvalid = 1; }
        else if (flags & CL_MEM_COPY_HOST_PTR) {
            size_t y, z;
            if (mem_hostalloc(m)) { free(m); free(g); FAIL(CL_MEM_OBJECT_ALLOCATION_FAILURE); }
            for (z = 0; z < n; z++) for (y = 0; y < h; y++) memcpy(m->host + z * slice + y * row, (char *)ptr + z * slice + y * row, tight);
            m->hostvalid = 1;
        }
    }
    if (props && (m->props = calloc(1, sizeof *props)) != NULL) m->nprops = 1;
    pthread_mutex_init(&g->lock, NULL);
    g->type = t;
    g->fmt = *f;
    g->desc = *desc;
    g->desc.image_height = is1 ? 0 : h; g->desc.image_depth = t == CL_MEM_OBJECT_IMAGE3D ? n : 0; g->desc.image_array_size = isarray ? n : 0;
    g->desc.image_row_pitch = row; g->desc.image_slice_pitch = isarray || t == CL_MEM_OBJECT_IMAGE3D ? slice : 0;
    g->d.w = (uint32_t)w; g->d.n = (uint32_t)n;
    if (t == CL_MEM_OBJECT_IMAGE1D_ARRAY) { g->d.h = (uint32_t)n; g->d.d = 1; g->d.row = (uint32_t)slice; g->d.slice = size; }
    else { g->d.h = (uint32_t)h; g->d.d = (uint32_t)n; g->d.row = (uint32_t)row; g->d.slice = slice; }
    g->d.order = f->image_channel_order; g->d.type = f->image_channel_data_type;
    g->d.size = (uint32_t)elem; g->d.count = (uint32_t)fmt_count(f->image_channel_order);
    m->ctx = c;
    rhea_clRetainContext(c);
    if (err) *err = CL_SUCCESS;
    return m;
}

API(cl_mem, clCreateImageWithProperties, (cl_context c, const cl_mem_properties *pr, cl_mem_flags f, const cl_image_format *fmt, const cl_image_desc *desc, void *p, cl_int *err)) { return img_new(c, pr, f, fmt, desc, p, err); }
API(cl_mem, clCreateImage, (cl_context c, cl_mem_flags f, const cl_image_format *fmt, const cl_image_desc *desc, void *p, cl_int *err)) { return img_new(c, NULL, f, fmt, desc, p, err); }
API(cl_mem, clCreateImage2D, (cl_context c, cl_mem_flags f, const cl_image_format *fmt, size_t w, size_t h, size_t row, void *p, cl_int *err)) {
    cl_image_desc d;
    memset(&d, 0, sizeof d);
    d.image_type = CL_MEM_OBJECT_IMAGE2D; d.image_width = w; d.image_height = h; d.image_row_pitch = row;
    return img_new(c, NULL, f, fmt, &d, p, err);
}
API(cl_mem, clCreateImage3D, (cl_context c, cl_mem_flags f, const cl_image_format *fmt, size_t w, size_t h, size_t dd, size_t row, size_t slice, void *p, cl_int *err)) {
    cl_image_desc d;
    memset(&d, 0, sizeof d);
    d.image_type = CL_MEM_OBJECT_IMAGE3D; d.image_width = w; d.image_height = h; d.image_depth = dd; d.image_row_pitch = row; d.image_slice_pitch = slice;
    return img_new(c, NULL, f, fmt, &d, p, err);
}

API(cl_int, clGetImageInfo, (cl_mem m, cl_image_info what, size_t cap, void *out, size_t *ret)) {
    Image *g;
    if (!ISOBJ(m, MAGIC_MEM) || !(g = m->img)) return CL_INVALID_MEM_OBJECT;
    switch (what) {
    case CL_IMAGE_FORMAT: INFO(cl_image_format, g->fmt);
    case CL_IMAGE_ELEMENT_SIZE: INFO(size_t, g->d.size);
    case CL_IMAGE_ROW_PITCH: INFO(size_t, g->desc.image_row_pitch);
    case CL_IMAGE_SLICE_PITCH: INFO(size_t, g->desc.image_slice_pitch);
    case CL_IMAGE_WIDTH: INFO(size_t, g->desc.image_width);
    case CL_IMAGE_HEIGHT: INFO(size_t, g->desc.image_height);
    case CL_IMAGE_DEPTH: INFO(size_t, g->desc.image_depth);
    case CL_IMAGE_ARRAY_SIZE: INFO(size_t, g->desc.image_array_size);
    case CL_IMAGE_BUFFER: INFO(cl_mem, g->from && !g->from->img ? g->from : NULL);
    case CL_IMAGE_NUM_MIP_LEVELS: case CL_IMAGE_NUM_SAMPLES: INFO(cl_uint, 0);
    }
    return CL_INVALID_VALUE;
}

/* ---- samplers ---- */

static cl_sampler smp_new(cl_context c, const cl_sampler_properties *p, int keep, cl_int *err) {
    cl_sampler s;
    cl_bool norm = CL_TRUE;
    cl_addressing_mode mode = CL_ADDRESS_CLAMP;
    cl_filter_mode filter = CL_FILTER_NEAREST;
    size_t n = 0;
    int seen = 0;
    if (!ISOBJ(c, MAGIC_CTX)) FAIL(CL_INVALID_CONTEXT);
    if (p) {
        for (; p[n]; n += 2) {
            int bit;
            if (p[n] == CL_SAMPLER_NORMALIZED_COORDS) { bit = 1; norm = (cl_bool)p[n + 1]; if (norm > 1) FAIL(CL_INVALID_VALUE); }
            else if (p[n] == CL_SAMPLER_ADDRESSING_MODE) { bit = 2; mode = (cl_addressing_mode)p[n + 1]; if (mode < CL_ADDRESS_NONE || mode > CL_ADDRESS_MIRRORED_REPEAT) FAIL(CL_INVALID_VALUE); }
            else if (p[n] == CL_SAMPLER_FILTER_MODE) { bit = 4; filter = (cl_filter_mode)p[n + 1]; if (filter != CL_FILTER_NEAREST && filter != CL_FILTER_LINEAR) FAIL(CL_INVALID_VALUE); }
            else FAIL(CL_INVALID_VALUE);
            if (seen & bit) FAIL(CL_INVALID_VALUE);
            seen |= bit;
        }
        n++;
    }
    if (!(s = obj_new(sizeof *s, MAGIC_SAMPLER))) FAIL(CL_OUT_OF_HOST_MEMORY);
    s->ctx = c; s->norm = norm; s->mode = mode; s->filter = filter;
    if (keep && n && (s->props = malloc(n * sizeof *p)) != NULL) { memcpy(s->props, p, n * sizeof *p); s->nprops = n; }
    rhea_clRetainContext(c);
    if (err) *err = CL_SUCCESS;
    return s;
}
static uint32_t smp_bits(cl_sampler s) {
    static const uint8_t mode[] = {0, RH_S_EDGE, RH_S_CLAMP, RH_S_REPEAT, RH_S_MIRROR}; /* CL_ADDRESS_NONE and so on */
    return (s->norm ? RH_S_NORM : 0) | mode[s->mode - CL_ADDRESS_NONE] | (s->filter == CL_FILTER_LINEAR ? RH_S_LINEAR : RH_S_NEAREST);
}
API(cl_sampler, clCreateSamplerWithProperties, (cl_context c, const cl_sampler_properties *p, cl_int *err)) { return smp_new(c, p, 1, err); }
API(cl_sampler, clCreateSampler, (cl_context c, cl_bool norm, cl_addressing_mode a, cl_filter_mode f, cl_int *err)) {
    cl_sampler_properties p[7];
    p[0] = CL_SAMPLER_NORMALIZED_COORDS; p[1] = norm; p[2] = CL_SAMPLER_ADDRESSING_MODE; p[3] = a; p[4] = CL_SAMPLER_FILTER_MODE; p[5] = f; p[6] = 0;
    return smp_new(c, p, 0, err);
}
API(cl_int, clRetainSampler, (cl_sampler s)) { if (!ISOBJ(s, MAGIC_SAMPLER)) return CL_INVALID_SAMPLER; atomic_fetch_add(&s->ref, 1); return CL_SUCCESS; }
API(cl_int, clReleaseSampler, (cl_sampler s)) {
    cl_context c;
    if (!ISOBJ(s, MAGIC_SAMPLER)) return CL_INVALID_SAMPLER;
    if (atomic_fetch_sub(&s->ref, 1) > 1) return CL_SUCCESS;
    c = s->ctx;
    s->magic = 0;
    free(s->props);
    free(s);
    return rhea_clReleaseContext(c);
}
API(cl_int, clGetSamplerInfo, (cl_sampler s, cl_sampler_info what, size_t cap, void *out, size_t *ret)) {
    if (!ISOBJ(s, MAGIC_SAMPLER)) return CL_INVALID_SAMPLER;
    switch (what) {
    case CL_SAMPLER_REFERENCE_COUNT: INFO(cl_uint, (cl_uint)atomic_load(&s->ref));
    case CL_SAMPLER_CONTEXT: INFO(cl_context, s->ctx);
    case CL_SAMPLER_NORMALIZED_COORDS: INFO(cl_bool, s->norm);
    case CL_SAMPLER_ADDRESSING_MODE: INFO(cl_addressing_mode, s->mode);
    case CL_SAMPLER_FILTER_MODE: INFO(cl_filter_mode, s->filter);
    case CL_SAMPLER_PROPERTIES: return info(s->props, s->nprops * sizeof *s->props, cap, out, ret);
    }
    return CL_INVALID_VALUE;
}

/* ---- commands: all of them are those for rectangles in buffers ---- */

static cl_int img_check(cl_command_queue q, cl_mem m) {
    if (!ISOBJ(m, MAGIC_MEM) || !m->img) return CL_INVALID_MEM_OBJECT;
    return m->ctx == q->ctx ? CL_SUCCESS : CL_INVALID_CONTEXT;
}
/* Where a region of an image is; the size of region becomes bytes, rows and slices. */
static cl_int img_rect(cl_mem m, const size_t *org, const size_t *reg, Rect *r, size_t *region) {
    const rh_Image *d = &m->img->d;
    int i;
    if (!org || !reg) return CL_INVALID_VALUE;
    {
        size_t most[3];
        most[0] = d->w; most[1] = d->h; most[2] = d->d;
        for (i = 0; i < 3; i++) if (!reg[i] || org[i] >= most[i] || reg[i] > most[i] - org[i]) return CL_INVALID_VALUE;
    }
    memset(r, 0, sizeof *r);
    r->row = d->row; r->slice = (size_t)d->slice;
    r->off = org[2] * r->slice + org[1] * r->row + org[0] * d->size;
    region[0] = reg[0] * d->size; region[1] = reg[1]; region[2] = reg[2];
    return CL_SUCCESS;
}

static cl_int enq_image(cl_command_queue q, cl_mem m, cl_bool block, const size_t *org, const size_t *reg, size_t row, size_t slice, void *p, cl_uint n, const cl_event *wait, cl_event *out, int write) {
    cl_mem_flags no = CL_MEM_HOST_NO_ACCESS | (write ? CL_MEM_HOST_READ_ONLY : CL_MEM_HOST_WRITE_ONLY);
    Rect a, b;
    size_t region[3];
    CHECK(cmd_check(q, n, wait));
    CHECK(img_check(q, m));
    CHECK(img_rect(m, org, reg, &a, region));
    if (!p) return CL_INVALID_VALUE;
    if (m->flags & no) return CL_INVALID_OPERATION;
    if (row && row < region[0]) return CL_INVALID_VALUE;
    if (!row) row = region[0];
    if (slice && (m->img->type == CL_MEM_OBJECT_IMAGE1D || m->img->type == CL_MEM_OBJECT_IMAGE2D || m->img->type == CL_MEM_OBJECT_IMAGE1D_BUFFER)) return CL_INVALID_VALUE;
    memset(&b, 0, sizeof b);
    if (m->img->type == CL_MEM_OBJECT_IMAGE1D_ARRAY) { b.row = slice ? slice : row; b.slice = b.row * region[1]; if (b.row < row) return CL_INVALID_VALUE; }
    else { b.row = row; b.slice = slice ? slice : row * region[1]; if (b.slice < row * region[1]) return CL_INVALID_VALUE; }
    {
        NEWCMD(e, write ? CL_COMMAND_WRITE_IMAGE : CL_COMMAND_READ_IMAGE, m);
        e->r1 = a; e->r2 = b; e->ptr = p;
        memcpy(e->region, region, sizeof e->region);
        return cmd_submit(e, block, out);
    }
}
#define WAIT cl_uint n, const cl_event *wait, cl_event *out
API(cl_int, clEnqueueReadImage, (cl_command_queue q, cl_mem m, cl_bool b, const size_t *org, const size_t *reg, size_t row, size_t slice, void *p, WAIT)) { return enq_image(q, m, b, org, reg, row, slice, p, n, wait, out, 0); }
API(cl_int, clEnqueueWriteImage, (cl_command_queue q, cl_mem m, cl_bool b, const size_t *org, const size_t *reg, size_t row, size_t slice, const void *p, WAIT)) { return enq_image(q, m, b, org, reg, row, slice, (void *)(uintptr_t)p, n, wait, out, 1); }

static cl_int enq_copy(cl_command_queue q, cl_command_type type, cl_mem s, cl_mem d, const Rect *a, const Rect *b, const size_t *region, WAIT) {
    NEWCMD(e, type, s);
    e->mem2 = d; rhea_clRetainMemObject(d);
    e->r1 = *a; e->r2 = *b;
    memcpy(e->region, region, sizeof e->region);
    return cmd_submit(e, CL_FALSE, out);
}

API(cl_int, clEnqueueCopyImage, (cl_command_queue q, cl_mem s, cl_mem d, const size_t *so, const size_t *to, const size_t *reg, WAIT)) {
    Rect a, b;
    size_t r1[3], r2[3];
    CHECK(cmd_check(q, n, wait));
    CHECK(img_check(q, s));
    CHECK(img_check(q, d));
    if (memcmp(&s->img->fmt, &d->img->fmt, sizeof s->img->fmt)) return CL_IMAGE_FORMAT_MISMATCH;
    CHECK(img_rect(s, so, reg, &a, r1));
    CHECK(img_rect(d, to, reg, &b, r2));
    if (s == d) { int i, meet = 1; for (i = 0; i < 3; i++) if (so[i] >= to[i] + reg[i] || to[i] >= so[i] + reg[i]) meet = 0; if (meet) return CL_MEM_COPY_OVERLAP; }
    return enq_copy(q, CL_COMMAND_COPY_IMAGE, s, d, &a, &b, r1, n, wait, out);
}
static cl_int img_linear(cl_command_queue q, cl_mem m, size_t off, const size_t *region, Rect *r) { /* the rows without gaps in a buffer */
    CHECK(mem_check(q, m, off, 0));
    if (m->img) return CL_INVALID_MEM_OBJECT;
    memset(r, 0, sizeof *r);
    r->off = off; r->row = region[0]; r->slice = region[0] * region[1];
    return region[0] * region[1] * region[2] > m->size - off ? CL_INVALID_VALUE : CL_SUCCESS;
}
API(cl_int, clEnqueueCopyImageToBuffer, (cl_command_queue q, cl_mem s, cl_mem d, const size_t *so, const size_t *reg, size_t to, WAIT)) {
    Rect a, b;
    size_t region[3];
    CHECK(cmd_check(q, n, wait));
    CHECK(img_check(q, s));
    if (!ISOBJ(d, MAGIC_MEM)) return CL_INVALID_MEM_OBJECT;
    CHECK(img_rect(s, so, reg, &a, region));
    CHECK(img_linear(q, d, to, region, &b));
    return enq_copy(q, CL_COMMAND_COPY_IMAGE_TO_BUFFER, s, d, &a, &b, region, n, wait, out);
}
API(cl_int, clEnqueueCopyBufferToImage, (cl_command_queue q, cl_mem s, cl_mem d, size_t so, const size_t *to, const size_t *reg, WAIT)) {
    Rect a, b;
    size_t region[3];
    CHECK(cmd_check(q, n, wait));
    if (!ISOBJ(s, MAGIC_MEM)) return CL_INVALID_MEM_OBJECT;
    CHECK(img_check(q, d));
    CHECK(img_rect(d, to, reg, &b, region));
    CHECK(img_linear(q, s, so, region, &a));
    return enq_copy(q, CL_COMMAND_COPY_BUFFER_TO_IMAGE, s, d, &a, &b, region, n, wait, out);
}

API(cl_int, clEnqueueFillImage, (cl_command_queue q, cl_mem m, const void *color, const size_t *org, const size_t *reg, WAIT)) {
    Rect a;
    size_t region[3];
    CHECK(cmd_check(q, n, wait));
    CHECK(img_check(q, m));
    CHECK(img_rect(m, org, reg, &a, region));
    if (!color) return CL_INVALID_VALUE;
    {
        NEWCMD(e, CL_COMMAND_FILL_IMAGE, m);
        e->r1 = a;
        memcpy(e->region, region, sizeof e->region);
        if (m->img->fmt.image_channel_order == CL_DEPTH) { float c[4] = {0}; memcpy(c, color, 4); img_pack(&m->img->fmt, c, e->pattern); }
        else img_pack(&m->img->fmt, color, e->pattern);
        e->patsize = m->img->d.size;
        return cmd_submit(e, CL_FALSE, out);
    }
}

API(void *, clEnqueueMapImage, (cl_command_queue q, cl_mem m, cl_bool b, cl_map_flags f, const size_t *org, const size_t *reg, size_t *row, size_t *slice, WAIT, cl_int *err)) {
    cl_int s = cmd_check(q, n, wait);
    Rect a;
    size_t region[3];
    void *p;
    if (s || (s = img_check(q, m)) != 0 || (s = img_rect(m, org, reg, &a, region)) != 0) FAIL(s);
    if (!row || (!slice && m->img->desc.image_slice_pitch)) FAIL(CL_INVALID_VALUE);
    if (!(p = enq_map(q, m, CL_COMMAND_MAP_IMAGE, b, f, a.off, 1, n, wait, out, err))) return NULL;
    *row = m->img->desc.image_row_pitch;
    if (slice) *slice = m->img->desc.image_slice_pitch;
    return p;
}
