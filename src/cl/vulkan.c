/* GPUs of any maker as devices, through Vulkan, which comes with every current
   driver. Kernels are SPIR-V modules that use real addresses (buffer device
   addresses), so that buffers need no descriptors. */
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan_core.h>
#include <ctype.h>
#include <dirent.h>
#include <dlfcn.h>

#define VK_INSTANCE(X) \
    X(vkDestroyInstance) X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceProperties2) X(vkGetPhysicalDeviceFeatures2) \
    X(vkGetPhysicalDeviceMemoryProperties) X(vkGetPhysicalDeviceQueueFamilyProperties) X(vkEnumerateDeviceExtensionProperties) \
    X(vkCreateDevice) X(vkGetDeviceProcAddr)
#define VK_DEVICE(X) \
    X(vkDestroyDevice) X(vkGetDeviceQueue) X(vkCreateBuffer) X(vkDestroyBuffer) X(vkGetBufferMemoryRequirements) X(vkAllocateMemory) X(vkFreeMemory) \
    X(vkBindBufferMemory) X(vkMapMemory) X(vkGetBufferDeviceAddress) X(vkCreateCommandPool) X(vkDestroyCommandPool) X(vkAllocateCommandBuffers) \
    X(vkResetCommandPool) X(vkBeginCommandBuffer) X(vkEndCommandBuffer) X(vkCreateFence) X(vkResetFences) X(vkGetFenceStatus) \
    X(vkWaitForFences) X(vkQueueSubmit) X(vkCreateShaderModule) X(vkDestroyShaderModule) X(vkCreatePipelineLayout) \
    X(vkCreateComputePipelines) X(vkDestroyPipeline) X(vkCmdBindPipeline) X(vkCmdPushConstants) X(vkCmdDispatch) X(vkCmdPipelineBarrier) \
    X(vkCmdCopyBuffer) X(vkCmdFillBuffer) X(vkDeviceWaitIdle) X(vkDestroyFence) X(vkDestroyPipelineLayout) \
    X(vkCreatePipelineCache) X(vkDestroyPipelineCache) X(vkGetPipelineCacheData)
#define X(f) PFN_##f f;
typedef struct { VK_INSTANCE(X) VK_DEVICE(X) } VkFns;
#undef X

enum { VK_QUEUES = 4, VK_STAGE = 8 << 20 };

typedef struct { VkBuffer buf; VkDeviceMemory mem; uint64_t addr, size; char *map; } Block; /* map: NULL if the host does not see it */

typedef struct VkJob { /* commands on their way to the device */
    struct VkJob *next;
    VkCommandPool pool; VkCommandBuffer cb; VkFence fence;
    int queue;
    Block stage;            /* memory that both sides see, for transfers and arguments */
} VkJob;

typedef struct {
    VkFns f;
    VkPhysicalDevice phys; VkDevice dev;
    VkQueue queue[VK_QUEUES]; pthread_mutex_t qlock[VK_QUEUES]; int nqueue, turn; uint32_t family;
    VkPipelineLayout layout;
    VkPhysicalDeviceMemoryProperties mem;
    int unified;            /* the device uses the host's memory */
    int cached;             /* mapped buffers can be read fast by the host */
    uint32_t count[3];      /* work-groups in one dispatch */
    rh_SpvTarget t;
    pthread_mutex_t lock;   /* for what follows */
    Block *block; int nblock, cblock; /* by address */
    VkJob *idle;
    int users;                                  /* contexts */
    struct {                                    /* how to open the device again */
        VkDeviceCreateInfo di; VkDeviceQueueCreateInfo qi; const char *names[5]; VkPushConstantRange range;
        VkPhysicalDeviceFeatures2 on; VkPhysicalDeviceVulkan11Features o11; VkPhysicalDeviceVulkan12Features o12; VkPhysicalDeviceVulkan13Features o13;
        VkPhysicalDeviceWorkgroupMemoryExplicitLayoutFeaturesKHR ow; VkPhysicalDeviceShaderFmaFeaturesKHR of; VkPhysicalDeviceShaderFloatControls2Features oc;
        VkPhysicalDeviceShaderAtomicFloatFeaturesEXT oa; VkPhysicalDeviceShaderAtomicFloat2FeaturesEXT om;
    } make;
    uint32_t wave; /* the size of sub-groups, if programs can use them */
    double part;   /* nanoseconds: launches that may take longer are divided */
} Vk;
#define VK(d) ((Vk *)(d)->priv)

typedef struct Pipe { struct Pipe *next; uint32_t local[3], localmem; VkPipeline pipe; } Pipe; /* one for each work-group size used */
typedef struct { rh_Spirv spv; Pipe *pipes; int waves; double cost, seen; } VkKern; /* cost: nanoseconds for a work-group, in a launch of so many; seen 0: never ran */
typedef struct { int kernel; uint32_t local[3], localmem; } Made; /* a pipeline that the driver has compiled at some time */
typedef struct {
    NativeProgram base; VkKern *k; int n; Block consts; pthread_mutex_t lock;
    VkPipelineCache cache;      /* what the driver made of the kernels, for the store */
    Made *made; size_t nmade;   /* and what that contains */
} VkProgram;

static int vk_error(const char *what, VkResult r) {
    if (r == VK_SUCCESS) return CL_SUCCESS;
    if (getenv("RHEA_DEBUG")) fprintf(stderr, "rhea: %s: error %d from Vulkan\n", what, (int)r);
    return r == VK_ERROR_OUT_OF_DEVICE_MEMORY ? CL_MEM_OBJECT_ALLOCATION_FAILURE : r == VK_ERROR_OUT_OF_HOST_MEMORY ? CL_OUT_OF_HOST_MEMORY : CL_OUT_OF_RESOURCES;
}

/* ---- memory ---- */

static int vk_memtype(Vk *g, uint32_t bits, VkMemoryPropertyFlags want) {
    uint32_t i;
    for (i = 0; i < g->mem.memoryTypeCount; i++) if (bits >> i & 1 && (g->mem.memoryTypes[i].propertyFlags & want) == want) return (int)i;
    return -1;
}

static void vk_drop(Vk *g, Block *b) {
    if (b->buf) g->f.vkDestroyBuffer(g->dev, b->buf, NULL);
    if (b->mem) g->f.vkFreeMemory(g->dev, b->mem, NULL);
    memset(b, 0, sizeof *b);
}

static int vk_new(Vk *g, size_t n, int stage, Block *b) {
    static const VkMemoryPropertyFlags see = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, near = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, fast = VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    VkMemoryAllocateFlagsInfo fi = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    VkBufferDeviceAddressInfo di = {VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
    VkMemoryRequirements r;
    VkResult e;
    int t = -1, map = stage || g->unified;
    memset(b, 0, sizeof *b);
    bi.size = (n + 3) & ~(size_t)3;
    bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    if ((e = g->f.vkCreateBuffer(g->dev, &bi, NULL, &b->buf)) != 0) { b->buf = VK_NULL_HANDLE; return vk_error("vkCreateBuffer", e); }
    g->f.vkGetBufferMemoryRequirements(g->dev, b->buf, &r);
    if (!stage && g->unified) { t = vk_memtype(g, r.memoryTypeBits, near | see | fast); if (t < 0) t = vk_memtype(g, r.memoryTypeBits, near | see); }
    if (stage) { t = vk_memtype(g, r.memoryTypeBits, see | fast); if (t < 0) t = vk_memtype(g, r.memoryTypeBits, see); }
    if (t < 0) { map = 0; t = vk_memtype(g, r.memoryTypeBits, near); }
    if (t < 0) t = vk_memtype(g, r.memoryTypeBits, 0);
    fi.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
    ai.pNext = &fi;
    ai.allocationSize = r.size;
    ai.memoryTypeIndex = (uint32_t)t;
    e = g->f.vkAllocateMemory(g->dev, &ai, NULL, &b->mem);
    if (e) b->mem = VK_NULL_HANDLE;
    if (!e) e = g->f.vkBindBufferMemory(g->dev, b->buf, b->mem, 0);
    if (!e && map) { void *p; e = g->f.vkMapMemory(g->dev, b->mem, 0, VK_WHOLE_SIZE, 0, &p); b->map = p; }
    if (e) { vk_drop(g, b); return vk_error("allocating memory", e); }
    di.buffer = b->buf;
    b->addr = g->f.vkGetBufferDeviceAddress(g->dev, &di);
    b->size = bi.size;
    return CL_SUCCESS;
}

static int vk_place(Vk *g, uint64_t addr) { /* the first block after addr */
    int a = 0, b = g->nblock;
    while (a < b) { int m = (a + b) / 2; if (g->block[m].addr <= addr) a = m + 1; else b = m; }
    return a;
}

static int vk_find(Vk *g, uint64_t addr, Block *b) { /* the block around an address */
    int i;
    pthread_mutex_lock(&g->lock);
    i = vk_place(g, addr);
    if (i) *b = g->block[i - 1];
    pthread_mutex_unlock(&g->lock);
    return i && addr - b->addr < b->size ? CL_SUCCESS : CL_INVALID_VALUE;
}

static int vk_alloc(cl_device_id d, size_t n, uint64_t *addr) {
    Vk *g = VK(d);
    Block b;
    int e = vk_new(g, n, 0, &b), i;
    if (e) return e;
    pthread_mutex_lock(&g->lock);
    if (g->nblock == g->cblock) {
        int cap = g->cblock ? g->cblock * 2 : 64;
        Block *p = realloc(g->block, (size_t)cap * sizeof *p);
        if (!p) { pthread_mutex_unlock(&g->lock); vk_drop(g, &b); return CL_OUT_OF_HOST_MEMORY; }
        g->block = p;
        g->cblock = cap;
    }
    i = vk_place(g, b.addr);
    memmove(g->block + i + 1, g->block + i, (size_t)(g->nblock - i) * sizeof *g->block);
    g->block[i] = b;
    g->nblock++;
    pthread_mutex_unlock(&g->lock);
    *addr = b.addr;
    return CL_SUCCESS;
}

static void vk_free(cl_device_id d, uint64_t addr) {
    Vk *g = VK(d);
    Block b = {0};
    int i;
    pthread_mutex_lock(&g->lock);
    i = vk_place(g, addr) - 1;
    if (i >= 0 && g->block[i].addr == addr) { b = g->block[i]; memmove(g->block + i, g->block + i + 1, (size_t)(--g->nblock - i) * sizeof *g->block); }
    pthread_mutex_unlock(&g->lock);
    vk_drop(g, &b);
}

/* ---- commands ---- */

static void vk_barrier(Vk *g, VkJob *j, int host) { /* what was written before can be seen after */
    VkMemoryBarrier b = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    b.dstAccessMask = host ? VK_ACCESS_HOST_READ_BIT : VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    g->f.vkCmdPipelineBarrier(j->cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, host ? VK_PIPELINE_STAGE_HOST_BIT : VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &b, 0, NULL, 0, NULL);
}

static void vk_done(Vk *g, VkJob *j) { /* for use by others */
    if (!j) return;
    pthread_mutex_lock(&g->lock);
    j->next = g->idle;
    g->idle = j;
    pthread_mutex_unlock(&g->lock);
}

static int vk_begin(Vk *g, VkJob **out, size_t stage) { /* *out: an own job to use again, or NULL */
    VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VkJob *j = *out;
    VkResult r = VK_SUCCESS;
    int e;
    if (!j) {
        pthread_mutex_lock(&g->lock);
        if ((j = g->idle) != NULL) g->idle = j->next;
        pthread_mutex_unlock(&g->lock);
    }
    if (!j) {
        VkCommandPoolCreateInfo pi = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        VkCommandBufferAllocateInfo ci = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        VkFenceCreateInfo fi = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        if (!(j = calloc(1, sizeof *j))) return CL_OUT_OF_HOST_MEMORY;
        pi.queueFamilyIndex = g->family;
        r = g->f.vkCreateCommandPool(g->dev, &pi, NULL, &j->pool);
        if (r) { free(j); return vk_error("vkCreateCommandPool", r); }
        ci.commandPool = j->pool;
        ci.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ci.commandBufferCount = 1;
        r = g->f.vkAllocateCommandBuffers(g->dev, &ci, &j->cb);
        if (!r) r = g->f.vkCreateFence(g->dev, &fi, NULL, &j->fence);
        if (r) { g->f.vkDestroyCommandPool(g->dev, j->pool, NULL); free(j); return vk_error("vkCreateFence", r); }
        pthread_mutex_lock(&g->lock);
        j->queue = g->turn++ % g->nqueue;
        pthread_mutex_unlock(&g->lock);
    }
    *out = j;
    if (stage > j->stage.size) {
        vk_drop(g, &j->stage);
        if ((e = vk_new(g, stage < 65536 ? 65536 : stage, 1, &j->stage)) != 0) return e;
        if (!j->stage.map) { vk_drop(g, &j->stage); return CL_OUT_OF_RESOURCES; }
    }
    r = g->f.vkResetCommandPool(g->dev, j->pool, 0);
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (!r) r = g->f.vkBeginCommandBuffer(j->cb, &bi);
    if (r) return vk_error("vkBeginCommandBuffer", r);
    vk_barrier(g, j, 0);
    return CL_SUCCESS;
}

static int vk_submit(Vk *g, VkJob *j) {
    VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
    VkResult r;
    vk_barrier(g, j, 1);
    r = g->f.vkEndCommandBuffer(j->cb);
    si.commandBufferCount = 1;
    si.pCommandBuffers = &j->cb;
    if (!r) {
        pthread_mutex_lock(&g->qlock[j->queue]);
        r = g->f.vkQueueSubmit(g->queue[j->queue], 1, &si, j->fence);
        pthread_mutex_unlock(&g->qlock[j->queue]);
    }
    return vk_error("vkQueueSubmit", r);
}

static int vk_wait(Vk *g, VkJob *j) {
    cl_ulong end = now() + 200000; /* most commands are short: do not sleep at first */
    VkResult r;
    while ((r = g->f.vkGetFenceStatus(g->dev, j->fence)) == VK_NOT_READY && now() < end) {}
    if (r == VK_NOT_READY) r = g->f.vkWaitForFences(g->dev, 1, &j->fence, VK_TRUE, UINT64_MAX);
    if (!r) r = g->f.vkResetFences(g->dev, 1, &j->fence);
    return vk_error("waiting for the device", r);
}

static int vk_move(Vk *g, Block *b, uint64_t off, char *host, size_t n, int write) { /* through a buffer that both sides see */
    VkJob *job[2] = {NULL, NULL};
    size_t at[2] = {0, 0}, len[2] = {0, 0}, done = 0;
    int e = CL_SUCCESS, k;
    if (b->map && (write || g->cached)) { if (write) memcpy(b->map + off, host, n); else memcpy(host, b->map + off, n); return CL_SUCCESS; }
    for (k = 0; done < n || len[0] || len[1]; k ^= 1) { /* one part is copied by the device while the host copies the other */
        if (len[k]) {
            int f = vk_wait(g, job[k]);
            if (!e) e = f;
            if (!e && !write) memcpy(host + at[k], job[k]->stage.map, len[k]);
            len[k] = 0;
        }
        if (e) { done = n; continue; }
        if (done < n) {
            VkBufferCopy c;
            size_t part = n - done < VK_STAGE ? n - done : VK_STAGE;
            if ((e = vk_begin(g, &job[k], part)) != 0) continue;
            if (write) memcpy(job[k]->stage.map, host + done, part);
            c.srcOffset = write ? 0 : off + done;
            c.dstOffset = write ? off + done : 0;
            c.size = part;
            g->f.vkCmdCopyBuffer(job[k]->cb, write ? job[k]->stage.buf : b->buf, write ? b->buf : job[k]->stage.buf, 1, &c);
            if ((e = vk_submit(g, job[k])) != 0) continue;
            at[k] = done;
            len[k] = part;
            done += part;
        }
    }
    vk_done(g, job[0]);
    vk_done(g, job[1]);
    return e;
}

static int vk_write(cl_device_id d, uint64_t dst, const void *src, size_t n) { Block b; int e = vk_find(VK(d), dst, &b); return e ? e : vk_move(VK(d), &b, dst - b.addr, (char *)src, n, 1); }
static int vk_read(cl_device_id d, void *dst, uint64_t src, size_t n) { Block b; int e = vk_find(VK(d), src, &b); return e ? e : vk_move(VK(d), &b, src - b.addr, dst, n, 0); }

static int vk_finish(Vk *g, VkJob *j, int e) { if (!e) e = vk_submit(g, j); if (!e) e = vk_wait(g, j); vk_done(g, j); return e; }

static int vk_copy(cl_device_id d, uint64_t dst, uint64_t src, size_t n) {
    Vk *g = VK(d);
    Block a, b;
    VkJob *j = NULL;
    VkBufferCopy c;
    int e = vk_find(g, src, &a);
    if (!e) e = vk_find(g, dst, &b);
    if (!e) e = vk_begin(g, &j, 0);
    if (e) { vk_done(g, j); return e; }
    c.srcOffset = src - a.addr;
    c.dstOffset = dst - b.addr;
    c.size = n;
    g->f.vkCmdCopyBuffer(j->cb, a.buf, b.buf, 1, &c);
    return vk_finish(g, j, e);
}

static int vk_fill(cl_device_id d, uint64_t dst, const void *pat, size_t ps, size_t n) {
    Vk *g = VK(d);
    Block b;
    VkJob *j = NULL;
    char part[4096];
    size_t done, i;
    int e = vk_find(g, dst, &b);
    if (e) return e;
    for (i = 0; i < sizeof part; i++) part[i] = ((const char *)pat)[i % ps]; /* sizes of patterns are powers of 2 */
    dst -= b.addr;
    if (n <= sizeof part) return vk_move(g, &b, dst, part, n, 1);
    if (!(dst & 3) && !(n & 3) && !memcmp(part, part + 4, sizeof part - 4)) {
        uint32_t v;
        memcpy(&v, part, 4);
        if (!(e = vk_begin(g, &j, 0))) g->f.vkCmdFillBuffer(j->cb, b.buf, dst, n, v);
    } else {
        if ((e = vk_move(g, &b, dst, part, sizeof part, 1)) != 0) return e;
        e = vk_begin(g, &j, 0);
        for (done = sizeof part; !e && done < n; ) { /* then double what is there */
            VkBufferCopy c;
            c.srcOffset = dst;
            c.dstOffset = dst + done;
            c.size = done < n - done ? done : n - done;
            g->f.vkCmdCopyBuffer(j->cb, b.buf, b.buf, 1, &c);
            vk_barrier(g, j, 0);
            done += c.size;
        }
    }
    return vk_finish(g, j, e);
}

/* ---- programs ---- */

static void vk_unbuild(cl_device_id d, NativeProgram *n) {
    Vk *g = VK(d);
    VkProgram *p = (VkProgram *)n;
    int i;
    if (!p) return;
    for (i = 0; i < p->n; i++) {
        while (p->k[i].pipes) { Pipe *q = p->k[i].pipes; p->k[i].pipes = q->next; g->f.vkDestroyPipeline(g->dev, q->pipe, NULL); free(q); }
        free(p->k[i].spv.code);
    }
    if (p->cache) g->f.vkDestroyPipelineCache(g->dev, p->cache, NULL);
    free(p->made);
    consts_free(&p->base.head.consts);
    vk_drop(g, &p->consts);
    pthread_mutex_destroy(&p->lock);
    free(p->k);
    free(p);
}

static void vk_dump(const char *dir, const char *name, rh_Spirv *s) { /* for spirv-val and spirv-dis */
    static atomic_int count;
    char path[1024];
    FILE *f;
    snprintf(path, sizeof path, "%s/%d-%d-%s.spv", dir, (int)getpid(), atomic_fetch_add(&count, 1), name);
    if ((f = fopen(path, "wb")) != NULL) { fwrite(s->code, 4, s->n, f); fclose(f); }
}

/* The rest of a program whose kernels and constants are there. made: what its store has of the driver, or NULL */
static int vk_ready(Vk *g, VkProgram *p, const void *made, size_t nmade) {
    const Consts *c = &p->base.head.consts;
    VkPipelineCacheCreateInfo ci = {VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    int e = CL_SUCCESS;
    if (c->n && !(e = vk_new(g, c->n, 0, &p->consts))) {
        char *data = malloc(c->n);
        if (!data) return CL_OUT_OF_HOST_MEMORY;
        consts_write(c, data, p->consts.addr);
        e = vk_move(g, &p->consts, 0, data, c->n, 1);
        free(data);
    }
    ci.pInitialData = made;
    ci.initialDataSize = nmade;
    if (g->f.vkCreatePipelineCache(g->dev, &ci, NULL, &p->cache)) p->cache = VK_NULL_HANDLE; /* it works without */
    return e;
}

typedef char vk_room[VK_UUID_SIZE + sizeof(rh_SpvTarget) <= sizeof ((cl_device_id)0)->build ? 1 : -1]; /* see vk_open */
static VkProgram *vk_program(int nkernel) {
    VkProgram *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    if (!(p->k = calloc((size_t)nkernel + 1, sizeof *p->k))) { free(p); return NULL; }
    pthread_mutex_init(&p->lock, NULL);
    return p;
}

static int vk_build(cl_device_id d, rh_Module *m, NativeProgram **out, Text *log) {
    Vk *g = VK(d);
    VkProgram *p = vk_program(m->nkernel);
    const char *dump = getenv("RHEA_DUMP");
    int i, e = CL_SUCCESS;
    if (!p) return CL_OUT_OF_HOST_MEMORY;
    for (i = 0; i < m->nkernel && !e; i++) {
        p->k[i].waves = m->kernel[i].waves;
        if (rh_emit_spirv(m, i, &g->t, &p->k[i].spv)) e = CL_OUT_OF_HOST_MEMORY;
        p->n = i + 1;
        if (!e && dump) vk_dump(dump, m->kernel[i].name, &p->k[i].spv);
    }
    if (!e && consts_make(&p->base.head.consts, m)) e = CL_OUT_OF_HOST_MEMORY;
    if (!e) e = vk_ready(g, p, NULL, 0);
    if (e) { text_f(log, "error: no memory for the program\n"); vk_unbuild(d, &p->base); return e; }
    *out = &p->base;
    return CL_SUCCESS;
}

static void vk_keep(cl_device_id d, NativeProgram *n, Text *t) {
    Vk *g = VK(d);
    VkProgram *p = (VkProgram *)n;
    size_t size = 0;
    char *data = NULL;
    int i;
    consts_put(&p->base.head.consts, t);
    for (i = 0; i < p->n; i++) {
        rh_Spirv s = p->k[i].spv;
        put_n(t, p->k[i].waves);
        put_b(t, s.code, s.n * 4);
        s.code = NULL;
        put(t, &s, sizeof s);
    }
    if (p->cache && p->nmade && !g->f.vkGetPipelineCacheData(g->dev, p->cache, &size, NULL) && (data = malloc(size + 1)) != NULL && g->f.vkGetPipelineCacheData(g->dev, p->cache, &size, data)) size = 0;
    put_b(t, p->made, data && size ? p->nmade * sizeof *p->made : 0);
    put_b(t, data, data ? size : 0);
    free(data);
}

static int vk_load(cl_device_id d, rh_Module *m, In *in, NativeProgram **out) {
    VkProgram *p = vk_program(m->nkernel);
    void *data = NULL;
    size_t n = 0;
    int i, j, e = CL_BUILD_PROGRAM_FAILURE;
    if (!p) return CL_OUT_OF_HOST_MEMORY;
    consts_get(&p->base.head.consts, in);
    for (i = 0; i < m->nkernel && !in->bad; i++) {
        rh_Spirv *s = &p->k[i].spv;
        uint32_t *code;
        const char *q;
        p->k[i].waves = get_i(in, INT32_MAX);
        code = get_b(in, &n);
        p->n = i + 1;
        if ((q = get(in, sizeof *s)) != NULL) memcpy(s, q, sizeof *s);
        s->code = code;
        s->n = n / 4;
        for (j = 0; j < 3; j++) if (s->at_size[j] < 0 || (size_t)s->at_size[j] >= s->n) in->bad = 1;
        for (j = 0; j < 4; j++) if (s->at_local[j] < 0 || (size_t)s->at_local[j] >= s->n) in->bad = 1;
    }
    p->made = get_b(in, &n);
    p->nmade = n / sizeof *p->made;
    data = get_b(in, &n);
    if (!in->bad) e = vk_ready(VK(d), p, data, n);
    free(data);
    if (e) { vk_unbuild(d, &p->base); return e; }
    *out = &p->base;
    return CL_SUCCESS;
}

static void vk_made(VkProgram *p, int kernel, const Pipe *q) { /* is it new for the store? */
    Made m, *v;
    size_t i;
    memset(&m, 0, sizeof m);
    m.kernel = kernel;
    memcpy(m.local, q->local, sizeof m.local);
    m.localmem = q->localmem;
    for (i = 0; i < p->nmade; i++) if (!memcmp(&p->made[i], &m, sizeof m)) return;
    if (!p->cache || !(v = realloc(p->made, (p->nmade + 1) * sizeof *v))) return;
    p->made = v;
    v[p->nmade++] = m;
    p->base.head.grown = 1;
}

static size_t vk_maxgroup(cl_device_id d, NativeProgram *n, int k) { (void)n; (void)k; return d->maxgroup; }

static int vk_pipeline(Vk *g, VkProgram *p, int k, const size_t *local, size_t localmem, VkPipeline *out) {
    VkShaderModuleCreateInfo mi = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    VkComputePipelineCreateInfo ci = {VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    VkPipelineShaderStageRequiredSubgroupSizeCreateInfo size = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_REQUIRED_SUBGROUP_SIZE_CREATE_INFO};
    VkShaderModule mod;
    VkKern *K = &p->k[k];
    Pipe *q;
    VkResult r;
    int i;
    pthread_mutex_lock(&p->lock);
    for (q = K->pipes; q; q = q->next) if (q->local[0] == local[0] && q->local[1] == local[1] && q->local[2] == local[2] && q->localmem == localmem) { *out = q->pipe; pthread_mutex_unlock(&p->lock); return CL_SUCCESS; }
    if (!(q = calloc(1, sizeof *q))) { pthread_mutex_unlock(&p->lock); return CL_OUT_OF_HOST_MEMORY; }
    for (i = 0; i < 3; i++) K->spv.code[K->spv.at_size[i]] = q->local[i] = (uint32_t)local[i];
    for (i = 0; i < 4; i++) if (K->spv.at_local[i]) K->spv.code[K->spv.at_local[i]] = (uint32_t)(localmem >> i);
    q->localmem = (uint32_t)localmem;
    mi.codeSize = K->spv.n * 4;
    mi.pCode = K->spv.code;
    r = g->f.vkCreateShaderModule(g->dev, &mi, NULL, &mod);
    if (!r) {
        ci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        ci.stage.module = mod;
        ci.stage.pName = "main";
        ci.layout = g->layout;
        if (g->wave && K->waves) { size.requiredSubgroupSize = g->wave; ci.stage.pNext = &size; } /* otherwise the driver may choose another size */
        r = g->f.vkCreateComputePipelines(g->dev, p->cache, 1, &ci, NULL, &q->pipe);
        g->f.vkDestroyShaderModule(g->dev, mod, NULL);
    }
    if (r) free(q); else { q->next = K->pipes; K->pipes = q; *out = q->pipe; vk_made(p, k, q); }
    pthread_mutex_unlock(&p->lock);
    return vk_error("compiling a kernel", r);
}

/* Every size takes a pipeline of its own, and drivers need long for one: so there are only four
   sizes between n and 2 n. */
static size_t vk_localmem(const Launch *l, size_t most) {
    size_t n = l->localmem < 16 ? 16 : (l->localmem + 15) & ~(size_t)15, step = 16, m;
    while (step * 8 <= n) step *= 2;
    m = (n + step - 1) / step * step;
    return m > most ? n : m;
}
static int vk_inside(const Launch *l) { return ((VkProgram *)l->native)->k[l->index].spv.push; } /* are the arguments push constants? */

static void vk_launch(Vk *g, VkJob *j, Launch *l, VkPipeline pipe, size_t off, const size_t *from, const size_t *to) { /* writes the commands for the work-groups from .. to; off: place for the arguments in j->stage */
    VkProgram *p = (VkProgram *)l->native;
    struct { rh_Push h; char args[256]; } push;
    size_t at[3], n = sizeof push.h;
    int i;
    memset(&push, 0, sizeof push);
    push.h.globals = p->consts.addr;
    for (i = 0; i < 3; i++) push.h.groups[i] = (uint32_t)l->groups[i];
    if (vk_inside(l)) { memcpy(push.args, l->block, l->blocksize); n += l->blocksize; }
    else { memcpy(j->stage.map + off, l->block, l->blocksize); push.h.args = j->stage.addr + off; }
    g->f.vkCmdBindPipeline(j->cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
    /* devices limit the number of work-groups that one command starts */
    for (at[2] = from[2]; at[2] < to[2]; at[2] += g->count[2]) for (at[1] = from[1]; at[1] < to[1]; at[1] += g->count[1]) for (at[0] = from[0]; at[0] < to[0]; at[0] += g->count[0]) {
        uint32_t c[3];
        for (i = 0; i < 3; i++) { size_t rest = to[i] - at[i]; push.h.base[i] = (uint32_t)at[i]; c[i] = rest < g->count[i] ? (uint32_t)rest : g->count[i]; }
        g->f.vkCmdPushConstants(j->cb, g->layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, (uint32_t)n, &push);
        g->f.vkCmdDispatch(j->cb, c[0], c[1], c[2]);
    }
}

/* Drivers cancel what takes longer than some seconds (radv: 10), and the device is lost for the program. So a launch that may take
   longer than g->part is divided into some, one after the other. What a kernel costs is known from its launches before; the first
   time a sixteenth of the work-groups goes ahead. */
static size_t vk_groups(const Launch *l) { return l->groups[0] * l->groups[1] * l->groups[2]; }
static double vk_cost(Launch *l) { /* in nanoseconds; -1: try a part of it first */
    VkProgram *p = (VkProgram *)l->native;
    VkKern *K = &p->k[l->index];
    double c, n = (double)vk_groups(l);
    pthread_mutex_lock(&p->lock);
    c = n >= 16 && n > 16 * K->seen ? -1 : K->cost * n; /* a small launch says little about a large one */
    pthread_mutex_unlock(&p->lock);
    return c;
}
static void vk_learn(Launch *l, double t, double part) { /* this part of l took the time t */
    VkProgram *p = (VkProgram *)l->native;
    VkKern *K = &p->k[l->index];
    double n = (double)vk_groups(l) * part;
    pthread_mutex_lock(&p->lock);
    if (n >= K->seen) { K->seen = n; K->cost = t / n; } else if (t > 1e7 && t / n > K->cost) K->cost = t / n;
    pthread_mutex_unlock(&p->lock);
}
static int vk_parts(cl_device_id d, Launch *l, VkPipeline pipe) {
    Vk *g = VK(d);
    size_t from[3] = {0}, to[3], n, step;
    double cost = vk_cost(l);
    int k = l->groups[2] >= l->groups[1] ? 2 : 1, e = 0;
    if (l->groups[0] > l->groups[k]) k = 0;
    n = l->groups[k];
    memcpy(to, l->groups, sizeof to);
    step = cost < 0 ? n / 16 : cost > g->part ? (size_t)((double)n * (g->part / cost)) : n;
    while (!e && from[k] < n) {
        VkJob *j = NULL;
        cl_ulong t = now();
        double took;
        if (!step) step = 1;
        to[k] = n - from[k] > step ? from[k] + step : n;
        if (!(e = vk_begin(g, &j, vk_inside(l) ? 0 : l->blocksize))) vk_launch(g, j, l, pipe, 0, from, to);
        if (j) e = vk_finish(g, j, e);
        took = (double)(now() - t);
        if (!e) vk_learn(l, took, (double)(to[k] - from[k]) / (double)n);
        step = took > 0 && g->part / took < (double)n ? (size_t)((double)(to[k] - from[k]) * (g->part / took)) : n;
        from[k] = to[k];
    }
    return e;
}

static int vk_runs(cl_device_id d, Launch **l, int n) { /* all in one submission: the host waits only once */
    Vk *g = VK(d);
    VkJob *j = NULL;
    VkPipeline pipe[RUNS];
    static const size_t zero[3];
    size_t stage = 0;
    double cost = 0;
    cl_ulong t;
    int e, i, apart = 0;
    for (i = 0; i < n; i++) {
        size_t m = vk_localmem(l[i], d->localsize);
        if (m > d->localsize) return CL_OUT_OF_RESOURCES;
        if ((e = vk_pipeline(g, (VkProgram *)l[i]->native, l[i]->index, l[i]->local, m, &pipe[i])) != 0) return CL_OUT_OF_RESOURCES;
        if (!vk_inside(l[i])) stage += (l[i]->blocksize + 255) & ~(size_t)255;
        { double c = vk_cost(l[i]); if (c < 0) apart = 1; else cost += c; }
    }
    if (apart || cost > g->part) { for (e = 0, i = 0; i < n && !e; i++) e = vk_parts(d, l[i], pipe[i]); return e ? CL_OUT_OF_RESOURCES : CL_SUCCESS; }
    t = now();
    if (!(e = vk_begin(g, &j, stage))) for (stage = 0, i = 0; i < n; i++) {
        if (i) vk_barrier(g, j, 0);
        vk_launch(g, j, l[i], pipe[i], stage, zero, l[i]->groups);
        if (!vk_inside(l[i])) stage += (l[i]->blocksize + 255) & ~(size_t)255;
    }
    e = j ? vk_finish(g, j, e) : e;
    if (!e && n == 1) vk_learn(l[0], (double)(now() - t), 1);
    return e ? CL_OUT_OF_RESOURCES : CL_SUCCESS;
}

static int vk_run(cl_device_id d, Launch *l) {
    Vk *g = VK(d);
    Block print = {0};
    int e;
    if (!l->print) return vk_runs(d, &l, 1);
    if ((e = vk_new(g, l->printsize, 0, &print)) != 0) return e;
    if ((e = vk_move(g, &print, 0, l->print, 8, 1)) != 0) { vk_drop(g, &print); return e; }
    memcpy(l->block + l->k->argsize + offsetof(rh_Hidden, printf_buf), &print.addr, 8);
    e = vk_runs(d, &l, 1);
    {
        uint32_t used = 0;
        if (!e) e = vk_move(g, &print, 0, (char *)&used, 4, 0);
        if (used > l->printsize) used = (uint32_t)l->printsize;
        if (!e && used) e = vk_move(g, &print, 0, l->print, used, 0);
        vk_drop(g, &print);
    }
    return e ? CL_OUT_OF_RESOURCES : CL_SUCCESS;
}

static const DevOps vk_ops = {vk_build, vk_unbuild, vk_alloc, vk_free, vk_write, vk_read, vk_copy, vk_fill, vk_run, vk_runs, vk_maxgroup, NULL, NULL, vk_keep, vk_load};

/* ---- finding devices ---- */

static int vk_named(const char *want, const char *name) { /* does name contain want, in any case of letters? */
    size_t i, n = strlen(want);
    for (; *name; name++) { for (i = 0; i < n && name[i] && tolower((unsigned char)name[i]) == tolower((unsigned char)want[i]); i++) {} if (i == n) return 1; }
    return 0;
}

static const float vk_prio[VK_QUEUES] = {0.5f, 0.5f, 0.5f, 0.5f};
static int vk_start(Vk *g);

static cl_device_id vk_open(const VkFns *f, VkPhysicalDevice phys, const char *want) {
    VkPhysicalDeviceVulkan12Properties p12 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES};
    VkPhysicalDeviceVulkan11Properties p11 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_PROPERTIES};
    VkPhysicalDeviceVulkan13Properties p13 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_PROPERTIES};
    VkPhysicalDeviceShaderSMBuiltinsPropertiesNV nv = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_SM_BUILTINS_PROPERTIES_NV};
    VkPhysicalDeviceShaderCorePropertiesAMD amd = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_CORE_PROPERTIES_AMD};
    VkPhysicalDeviceProperties2 pr = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    VkPhysicalDeviceFeatures2 has = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2}, on = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    VkPhysicalDeviceVulkan11Features h11 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES}, o11 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES};
    VkPhysicalDeviceVulkan12Features h12 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES}, o12 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    VkPhysicalDeviceVulkan13Features h13 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES}, o13 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    VkPhysicalDeviceWorkgroupMemoryExplicitLayoutFeaturesKHR hw = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_WORKGROUP_MEMORY_EXPLICIT_LAYOUT_FEATURES_KHR}, ow;
    VkPhysicalDeviceShaderFmaFeaturesKHR hf = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FMA_FEATURES_KHR}, of = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FMA_FEATURES_KHR};
    VkPhysicalDeviceShaderFloatControls2Features hc = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT_CONTROLS_2_FEATURES}, oc = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT_CONTROLS_2_FEATURES};
    VkPhysicalDeviceShaderAtomicFloatFeaturesEXT ha = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_ATOMIC_FLOAT_FEATURES_EXT}, oa = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_ATOMIC_FLOAT_FEATURES_EXT};
    VkPhysicalDeviceShaderAtomicFloat2FeaturesEXT hm = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_ATOMIC_FLOAT_2_FEATURES_EXT}, om = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_ATOMIC_FLOAT_2_FEATURES_EXT};
    VkQueueFamilyProperties fam[16];
    VkDeviceQueueCreateInfo qi = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    VkDeviceCreateInfo di = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    VkExtensionProperties *ext;
    VkPhysicalDeviceLimits *lim = &pr.properties.limits;
    const char *names[5] = {NULL}, *why = NULL;
    uint32_t n = 0, i, next = 0, best = ~0u;
    int hasfma = 0, hasstrict = 0, haslayout = 0, hasadd = 0, hasminmax = 0, flatom = 0, hasnv = 0, hasamd = 0, waves;
    cl_device_id d;
    Vk *g;

    pr.properties.apiVersion = 0;
    f->vkGetPhysicalDeviceProperties2(phys, &pr);
    if (want ? !vk_named(want, pr.properties.deviceName) : pr.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU) return NULL; /* rhea has a CPU device of its own */
    f->vkEnumerateDeviceExtensionProperties(phys, NULL, &n, NULL);
    if (!(ext = calloc(n + 1, sizeof *ext))) return NULL;
    f->vkEnumerateDeviceExtensionProperties(phys, NULL, &n, ext);
    for (i = 0; i < n; i++) {
        const char *s = ext[i].extensionName;
        if (!strcmp(s, "VK_KHR_shader_fma")) hasfma = 1;
        if (!strcmp(s, "VK_EXT_shader_atomic_float")) hasadd = 1;
        if (!strcmp(s, "VK_EXT_shader_atomic_float2")) hasminmax = 1;
        if (!strcmp(s, "VK_KHR_shader_float_controls2")) hasstrict = 1;
        if (!strcmp(s, "VK_KHR_workgroup_memory_explicit_layout")) haslayout = 1;
        if (!strcmp(s, "VK_NV_shader_sm_builtins")) hasnv = 1;
        if (!strcmp(s, "VK_AMD_shader_core_properties")) hasamd = 1;
    }
    free(ext);

    has.pNext = &h11; h11.pNext = &h12; h12.pNext = &h13;
    if (haslayout) { hw.pNext = h13.pNext; h13.pNext = &hw; }
    if (hasstrict) { hc.pNext = h13.pNext; h13.pNext = &hc; }
    if (hasfma) { hf.pNext = h13.pNext; h13.pNext = &hf; }
    if (hasadd) { ha.pNext = h13.pNext; h13.pNext = &ha; }
    if (hasadd && hasminmax) { hm.pNext = h13.pNext; h13.pNext = &hm; }
    if (pr.properties.apiVersion < VK_API_VERSION_1_3) why = "Vulkan 1.3";
    else if (!haslayout) why = "VK_KHR_workgroup_memory_explicit_layout";
    else {
        f->vkGetPhysicalDeviceFeatures2(phys, &has);
#define NEED(h, o, x) if (h.x) o.x = VK_TRUE; else why = #x
        NEED(has.features, on.features, shaderInt64); if (!(getenv("RHEA_NO_DOUBLE") && *getenv("RHEA_NO_DOUBLE") == '1')) on.features.shaderFloat64 = has.features.shaderFloat64; /* few of Intel have it */ NEED(has.features, on.features, shaderInt16);
        NEED(h11, o11, storageBuffer16BitAccess);
        NEED(h12, o12, storageBuffer8BitAccess); NEED(h12, o12, shaderInt8); NEED(h12, o12, bufferDeviceAddress); NEED(h12, o12, vulkanMemoryModel);
        NEED(h12, o12, shaderBufferInt64Atomics); NEED(h12, o12, shaderSharedInt64Atomics);
        NEED(h13, o13, maintenance4);
#undef NEED
        if (!hw.workgroupMemoryExplicitLayout || !hw.workgroupMemoryExplicitLayout8BitAccess || !hw.workgroupMemoryExplicitLayout16BitAccess) why = "workgroupMemoryExplicitLayout";
    }
    if (why) { if (getenv("RHEA_DEBUG")) fprintf(stderr, "rhea: %s cannot be used: it has no %s\n", pr.properties.deviceName, why); return NULL; }

    pr.pNext = &p11; p11.pNext = &p12; p12.pNext = &p13;
    if (hasnv) { nv.pNext = p13.pNext; p13.pNext = &nv; }
    if (hasamd) { amd.pNext = p13.pNext; p13.pNext = &amd; }
    f->vkGetPhysicalDeviceProperties2(phys, &pr);
    n = 16;
    f->vkGetPhysicalDeviceQueueFamilyProperties(phys, &n, fam);
    for (i = 0; i < n; i++) if (fam[i].queueFlags & VK_QUEUE_COMPUTE_BIT && (best == ~0u || !(fam[i].queueFlags & VK_QUEUE_GRAPHICS_BIT))) best = i; /* rather not the one that draws the screen */
    waves = h12.shaderSubgroupExtendedTypes && h13.subgroupSizeControl && p13.requiredSubgroupSizeStages & VK_SHADER_STAGE_COMPUTE_BIT && p11.subgroupSupportedStages & VK_SHADER_STAGE_COMPUTE_BIT
        && !(~p11.subgroupSupportedOperations & (VK_SUBGROUP_FEATURE_BASIC_BIT | VK_SUBGROUP_FEATURE_ARITHMETIC_BIT | VK_SUBGROUP_FEATURE_SHUFFLE_BIT));
    if (waves) o12.shaderSubgroupExtendedTypes = o13.subgroupSizeControl = VK_TRUE;
    d = calloc(1, sizeof *d);
    g = calloc(1, sizeof *g);
    if (!d || !g || best == ~0u) { free(d); free(g); return NULL; }
    g->f = *f;
    g->phys = phys;
    g->family = best;
    g->nqueue = fam[best].queueCount < VK_QUEUES ? (int)fam[best].queueCount : VK_QUEUES;
    f->vkGetPhysicalDeviceMemoryProperties(phys, &g->mem);

    on.pNext = &o11; o11.pNext = &o12; o12.pNext = &o13; o13.pNext = &ow;
    ow = hw; ow.pNext = NULL;
    names[next++] = "VK_KHR_workgroup_memory_explicit_layout";
    if (hasfma && hf.shaderFmaFloat32 && (hf.shaderFmaFloat64 || !on.features.shaderFloat64)) { of = hf; of.pNext = NULL; of.shaderFmaFloat16 = VK_FALSE; of.shaderFmaFloat64 = of.shaderFmaFloat64 && on.features.shaderFloat64; ow.pNext = &of; names[next++] = "VK_KHR_shader_fma"; g->t.fma = 1; }
    if (hasstrict && hc.shaderFloatControls2) { oc = hc; oc.pNext = ow.pNext; ow.pNext = &oc; names[next++] = "VK_KHR_shader_float_controls2"; g->t.strict = 1; }
    if (ha.shaderBufferFloat32AtomicAdd) { oa.shaderBufferFloat32AtomicAdd = VK_TRUE; flatom |= RH_FA_ADD32; }
    if (ha.shaderBufferFloat64AtomicAdd && on.features.shaderFloat64) { oa.shaderBufferFloat64AtomicAdd = VK_TRUE; flatom |= RH_FA_ADD64; }
    if (hm.shaderBufferFloat32AtomicMinMax) { oa.shaderBufferFloat32Atomics = om.shaderBufferFloat32AtomicMinMax = VK_TRUE; flatom |= RH_FA_MINMAX32; }
    if (hm.shaderBufferFloat64AtomicMinMax && on.features.shaderFloat64) { oa.shaderBufferFloat64Atomics = om.shaderBufferFloat64AtomicMinMax = VK_TRUE; flatom |= RH_FA_MINMAX64; }
    if (flatom & (RH_FA_ADD32 | RH_FA_MINMAX32)) oa.shaderBufferFloat32Atomics = VK_TRUE;
    if (flatom & (RH_FA_ADD64 | RH_FA_MINMAX64)) oa.shaderBufferFloat64Atomics = VK_TRUE;
    if (flatom) names[next++] = "VK_EXT_shader_atomic_float";
    if (flatom & (RH_FA_MINMAX32 | RH_FA_MINMAX64)) names[next++] = "VK_EXT_shader_atomic_float2";
    qi.queueFamilyIndex = best;
    qi.queueCount = (uint32_t)g->nqueue;
    qi.pQueuePriorities = vk_prio;
    di.pNext = &on;
    di.queueCreateInfoCount = 1;
    di.pQueueCreateInfos = &qi;
    di.enabledExtensionCount = next;
    di.ppEnabledExtensionNames = names;
    g->make.di = di; g->make.qi = qi; memcpy(g->make.names, names, sizeof names);
    g->make.on = on; g->make.o11 = o11; g->make.o12 = o12; g->make.o13 = o13; g->make.ow = ow; g->make.of = of; g->make.oc = oc;
    g->make.di.pNext = &g->make.on; g->make.di.pQueueCreateInfos = &g->make.qi; g->make.di.ppEnabledExtensionNames = g->make.names;
    g->make.on.pNext = &g->make.o11; g->make.o11.pNext = &g->make.o12; g->make.o12.pNext = &g->make.o13; g->make.o13.pNext = &g->make.ow;
    g->make.oc.pNext = g->t.fma ? &g->make.of : NULL;
    g->make.ow.pNext = g->t.strict ? (void *)&g->make.oc : g->make.oc.pNext;
    g->make.oa = oa; g->make.om = om;
    if (flatom) { g->make.oa.pNext = g->make.on.pNext; g->make.on.pNext = &g->make.oa; }
    if (flatom & (RH_FA_MINMAX32 | RH_FA_MINMAX64)) { g->make.om.pNext = g->make.on.pNext; g->make.on.pNext = &g->make.om; }
    g->make.range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    g->make.range.size = lim->maxPushConstantsSize < 256 ? lim->maxPushConstantsSize & ~3u : 256;
    for (i = 0; i < (uint32_t)g->nqueue; i++) pthread_mutex_init(&g->qlock[i], NULL);
    pthread_mutex_init(&g->lock, NULL);
    if (vk_start(g)) { free(d); free(g); return NULL; }
    g->t.maxpush = (int)g->make.range.size;
    g->t.radv = p12.driverID == VK_DRIVER_ID_MESA_RADV;
    g->t.denorm32 = p12.shaderDenormPreserveFloat32 == VK_TRUE;
    g->t.denorm64 = p12.shaderDenormPreserveFloat64 == VK_TRUE;
    g->t.nan = p12.shaderSignedZeroInfNanPreserveFloat32 && (p12.shaderSignedZeroInfNanPreserveFloat64 || !on.features.shaderFloat64);
    g->t.rte = p12.shaderRoundingModeRTEFloat32 && (p12.shaderRoundingModeRTEFloat64 || !on.features.shaderFloat64);
    g->unified = pr.properties.deviceType != VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
    g->cached = vk_memtype(g, ~0u, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT) >= 0;

    d->priv = g;
    d->ops = &vk_ops;
    d->nodouble = !on.features.shaderFloat64;
    d->type = CL_DEVICE_TYPE_GPU;
    snprintf(d->name, sizeof d->name, "%s", pr.properties.deviceName);
    d->vendor_id = pr.properties.vendorID;
    snprintf(d->vendor, sizeof d->vendor, "%.60s", d->vendor_id == 0x10de ? "NVIDIA Corporation" : d->vendor_id == 0x1002 ? "Advanced Micro Devices, Inc." : d->vendor_id == 0x8086 ? "Intel(R) Corporation" : p12.driverName);
    snprintf(d->driver, sizeof d->driver, "Vulkan, %.20s %.30s", p12.driverName, p12.driverInfo);
    d->units = hasnv ? nv.shaderSMCount : hasamd ? amd.shaderEngineCount * amd.shaderArraysPerEngineCount * amd.computeUnitsPerShaderArray : 1;
    if (!d->units) d->units = 1;
    d->wave = p11.subgroupSize;
    d->subgroups = waves;
    d->flatom = flatom | (waves ? RH_FA_TOGETHER : 0);
    memcpy(d->build, pr.properties.pipelineCacheUUID, VK_UUID_SIZE);
    memcpy(d->build + VK_UUID_SIZE, &g->t, sizeof g->t);
    if (waves) g->wave = p11.subgroupSize;
    { const char *ms = getenv("RHEA_PART_MS"); g->part = ms && *ms ? atof(ms) * 1e6 : 1e9; }
    d->maxgroup = lim->maxComputeWorkGroupInvocations < RH_GROUP_GPU ? lim->maxComputeWorkGroupInvocations : RH_GROUP_GPU;
    for (i = 0; i < 3; i++) { d->maxitem[i] = lim->maxComputeWorkGroupSize[i]; g->count[i] = lim->maxComputeWorkGroupCount[i]; }
    for (i = 0; i < g->mem.memoryHeapCount; i++) if (g->mem.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT && g->mem.memoryHeaps[i].size > d->memsize) d->memsize = g->mem.memoryHeaps[i].size;
    d->maxalloc = d->memsize / 2;
    if (d->maxalloc > p11.maxMemoryAllocationSize) d->maxalloc = p11.maxMemoryAllocationSize;
    if (d->maxalloc > p13.maxBufferSize) d->maxalloc = p13.maxBufferSize;
    d->maxalloc &= ~(cl_ulong)3;
    d->localsize = lim->maxComputeSharedMemorySize;
    d->localtype = CL_LOCAL;
    d->svm = d->vendor_id == 0x10de; /* the addresses of others are not possible for a program, see svm.c */
    d->cacheline = d->vendor_id == 0x10de ? 128 : 64;
    d->unified = g->unified;
    d->weak = p12.driverID != VK_DRIVER_ID_NVIDIA_PROPRIETARY; /* Vulkan promises little; that of NVIDIA is accurate */
    d->loose = 1;
    d->flush = !g->t.denorm32;
    return d;
}

static int vk_start(Vk *g) { /* opens the device */
    VkPipelineLayoutCreateInfo li = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    int i;
    if (vk_error("vkCreateDevice", g->f.vkCreateDevice(g->phys, &g->make.di, NULL, &g->dev))) { g->dev = VK_NULL_HANDLE; return -1; }
#define X(fn) if (!(g->f.fn = (PFN_##fn)g->f.vkGetDeviceProcAddr(g->dev, #fn))) return -1;
    VK_DEVICE(X)
#undef X
    for (i = 0; i < g->nqueue; i++) g->f.vkGetDeviceQueue(g->dev, g->family, (uint32_t)i, &g->queue[i]);
    li.pushConstantRangeCount = 1;
    li.pPushConstantRanges = &g->make.range;
    if (vk_error("vkCreatePipelineLayout", g->f.vkCreatePipelineLayout(g->dev, &li, NULL, &g->layout))) { g->f.vkDestroyDevice(g->dev, NULL); g->dev = VK_NULL_HANDLE; return -1; }
    return 0;
}

static void vk_stop(Vk *g) {
    VkJob *j;
    if (!g->dev) return;
    g->f.vkDeviceWaitIdle(g->dev);
    while ((j = g->idle) != NULL) {
        g->idle = j->next;
        vk_drop(g, &j->stage);
        g->f.vkDestroyFence(g->dev, j->fence, NULL);
        g->f.vkDestroyCommandPool(g->dev, j->pool, NULL);
        free(j);
    }
    g->f.vkDestroyPipelineLayout(g->dev, g->layout, NULL);
    g->f.vkDestroyDevice(g->dev, NULL);
    g->dev = VK_NULL_HANDLE;
}
static void vk_close(cl_device_id d) { if (d->ops == &vk_ops) vk_stop(VK(d)); } /* at the end of the program */

/* A device is open while contexts use it. NVIDIA's driver compiles on a thread of its own, which
   crashes if exit() ends its libraries meanwhile; closing the device waits for that thread. No
   handler of ours is sure to run before those of the driver, which registers some at any time. */
static pthread_mutex_t vk_using = PTHREAD_MUTEX_INITIALIZER;
static int vk_use(cl_device_id d, int by) { /* by: 1 or -1 */
    Vk *g = VK(d);
    int e = 0;
    if (d->ops != &vk_ops) return 0;
    pthread_mutex_lock(&vk_using);
    if (by > 0 && !g->dev) e = vk_start(g);
    if (!e) g->users += by;
    if (by < 0 && !g->users) vk_stop(g);
    pthread_mutex_unlock(&vk_using);
    return e;
}

static struct { VkInstance inst; PFN_vkDestroyInstance destroy; } instances[8];
static int ninstances;
static void vk_end(void) { while (ninstances) { ninstances--; instances[ninstances].destroy(instances[ninstances].inst, NULL); } } /* after vk_close for every device */

static int vk_enumerate(PFN_vkGetInstanceProcAddr get, const char *want, cl_device_id *out, int max) {
    VkApplicationInfo ai = {VK_STRUCTURE_TYPE_APPLICATION_INFO};
    VkInstanceCreateInfo ci = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    VkInstance inst;
    VkPhysicalDevice phys[16];
    PFN_vkCreateInstance create = (PFN_vkCreateInstance)get(NULL, "vkCreateInstance");
    VkFns f;
    uint32_t n = 16, i;
    int found = 0;
    ai.pEngineName = "rhea";
    ai.apiVersion = VK_API_VERSION_1_3;
    ci.pApplicationInfo = &ai;
    if (!create || create(&ci, NULL, &inst)) return 0;
    memset(&f, 0, sizeof f);
#define X(fn) f.fn = (PFN_##fn)get(inst, #fn);
    VK_INSTANCE(X)
#undef X
#define X(fn) || !f.fn
    if (0 VK_INSTANCE(X)) return 0;
#undef X
    if (f.vkEnumeratePhysicalDevices(inst, &n, phys) < 0) n = 0;
    for (i = 0; i < n && found < max; i++) { cl_device_id d = vk_open(&f, phys[i], want); if (d) out[found++] = d; }
    if (!found) f.vkDestroyInstance(inst, NULL);
    else if (ninstances < 8) { instances[ninstances].inst = inst; instances[ninstances++].destroy = f.vkDestroyInstance; }
    return found;
}

static int vk_driver(const char *json, const char *want, cl_device_id *out, int max) { /* a driver without the Vulkan loader: what the loader would do */
    char text[4096], path[4096], *a, *b;
    FILE *f = fopen(json, "rb");
    size_t n;
    void *h;
    union { void *p; PFN_vkGetInstanceProcAddr get; VkResult (*negotiate)(uint32_t *); } u;
    uint32_t version = 5;
    if (!f) return 0;
    n = fread(text, 1, sizeof text - 1, f);
    fclose(f);
    text[n] = 0;
    if (!(a = strstr(text, "\"library_path\"")) || !(a = strchr(a + 14, '"')) || !(b = strchr(++a, '"'))) return 0;
    *b = 0;
    if (*a != '/' && strchr(a, '/')) snprintf(path, sizeof path, "%.*s/%s", (int)(strrchr(json, '/') - json), json, a); /* relative to the file */
    else snprintf(path, sizeof path, "%s", a);
    if (!(h = dlopen(path, RTLD_NOW | RTLD_LOCAL))) return 0;
    if ((u.p = dlsym(h, "vk_icdNegotiateLoaderICDInterfaceVersion")) != NULL && u.negotiate(&version)) { dlclose(h); return 0; }
    if (!(u.p = dlsym(h, "vk_icdGetInstanceProcAddr"))) { dlclose(h); return 0; }
    return vk_enumerate(u.get, want, out, max); /* the driver stays loaded: some cannot be unloaded */
}

static int vk_drivers(const char *want, cl_device_id *out, int max) {
    static const char *const dirs[] = {"/run/opengl-driver/share/vulkan/icd.d", "/etc/vulkan/icd.d", "/usr/local/share/vulkan/icd.d", "/usr/share/vulkan/icd.d"};
    const char *files = getenv("VK_DRIVER_FILES");
    char path[4096];
    int found = 0;
    size_t i;
    if (!files) files = getenv("VK_ICD_FILENAMES");
    if (files) {
        while (*files && found < max) { size_t n = strcspn(files, ":"); snprintf(path, sizeof path, "%.*s", (int)n, files); found += vk_driver(path, want, out + found, max - found); files += n + (files[n] != 0); }
        return found;
    }
    for (i = 0; i < sizeof dirs / sizeof *dirs; i++) {
        DIR *dir = opendir(dirs[i]);
        struct dirent *e;
        while (dir && found < max && (e = readdir(dir)) != NULL) {
            size_t n = strlen(e->d_name);
            if (n < 5 || strcmp(e->d_name + n - 5, ".json") || (strstr(e->d_name, "lvp") && !want)) continue; /* lvp runs on the CPU */
            snprintf(path, sizeof path, "%s/%s", dirs[i], e->d_name);
            found += vk_driver(path, want, out + found, max - found);
        }
        if (dir) closedir(dir);
    }
    return found;
}

/* The GPUs; want: only those with this in their name, or NULL. */
static int vk_probe(const char *want, cl_device_id *out, int max) {
    void *h = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    union { void *p; PFN_vkGetInstanceProcAddr get; } u;
    int n, i, j;
    if (h && (u.p = dlsym(h, "vkGetInstanceProcAddr")) != NULL) n = vk_enumerate(u.get, want, out, max);
    else n = vk_drivers(want, out, max);
    for (i = 1; i < n; i++) for (j = i; j && out[j - 1]->unified && !out[j]->unified; j--) { cl_device_id t = out[j]; out[j] = out[j - 1]; out[j - 1] = t; } /* those with memory of their own first */
    return n;
}
