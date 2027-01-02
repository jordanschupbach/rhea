/* Declarations shared by the parts of the OpenCL library. They are all included
   by opencl.c, so that nothing but the API itself is visible outside. */
#define CL_TARGET_OPENCL_VERSION 300
#define CL_USE_DEPRECATED_OPENCL_1_0_APIS
#define CL_USE_DEPRECATED_OPENCL_1_1_APIS
#define CL_USE_DEPRECATED_OPENCL_1_2_APIS
#define CL_USE_DEPRECATED_OPENCL_2_0_APIS
#define CL_USE_DEPRECATED_OPENCL_2_1_APIS
#define CL_USE_DEPRECATED_OPENCL_2_2_APIS
#define _GNU_SOURCE
#include <math.h>
#include <CL/cl.h>
#include <CL/cl_ext.h>
#include <CL/cl_icd.h>
#include "rhcc.h"
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

/* Defines an API function under two names. Behind an ICD loader, the program's
   clX is the loader's, so rhea itself only refers to rhea_clX. */
#define API(ret, name, params) \
    ret rhea_##name params; \
    extern ret name params __attribute__((alias("rhea_" #name))); \
    ret rhea_##name params

#define MAXDEV 9    /* devices of the platform */
#define MAXARGSIZE 4096

enum { IMG_W2 = 16384, IMG_W3 = 2048, IMG_N = 2048 };
#define IMG_BUFFER(d) ((d)->maxalloc / 16 < (cl_ulong)1 << 27 ? (size_t)((d)->maxalloc / 16) : (size_t)1 << 27)

typedef struct { char *p; size_t n, cap; int bad; } Text; /* bad: there was no memory for a part, see put */
typedef struct { char *data; size_t n, *at, nat; } Consts; /* program-scope constants for address 0, and where they contain addresses */

typedef struct NativeProgram NativeProgram; /* defined by each device */
typedef struct { int grown; Consts consts; } NativeHead; /* its beginning. grown: it has more than what was stored; consts: only if the code needs them beside it */
struct In;
typedef struct Launch Launch;
enum { RUNS = 64 }; /* at most so many launches at a time */

/* What a device can do. Functions that return int give an OpenCL error code. */
typedef struct {
    int (*build)(cl_device_id d, rh_Module *m, NativeProgram **out, Text *log);
    void (*unbuild)(cl_device_id d, NativeProgram *p);
    int (*alloc)(cl_device_id d, size_t n, uint64_t *addr);
    void (*free)(cl_device_id d, uint64_t addr);
    int (*write)(cl_device_id d, uint64_t dst, const void *src, size_t n);
    int (*read)(cl_device_id d, void *dst, uint64_t src, size_t n);
    int (*copy)(cl_device_id d, uint64_t dst, uint64_t src, size_t n);
    int (*fill)(cl_device_id d, uint64_t dst, const void *pat, size_t patsize, size_t n);
    int (*run)(cl_device_id d, Launch *l); /* waits until it is done */
    int (*runs)(cl_device_id d, Launch **l, int n); /* some that do not print, one after the other; NULL: use run */
    size_t (*maxgroup)(cl_device_id d, NativeProgram *p, int kernel); /* largest work-group for a kernel */
    int (*shared)(cl_device_id d, size_t n, uint64_t *addr); /* memory that the program can use at the same address; may be NULL */
    int (*quick)(Launch *l); /* may any thread run it, on the stack that it has? NULL: no */
    /* for store.c: writes a built program, and makes one from that */
    void (*keep)(cl_device_id d, NativeProgram *p, Text *t);
    int (*load)(cl_device_id d, rh_Module *m, struct In *in, NativeProgram **out);
} DevOps;

struct _cl_platform_id { cl_icd_dispatch *dispatch; };

struct _cl_device_id {
    cl_icd_dispatch *dispatch;
    int index;                  /* in the platform */
    int host;                   /* works on the host's memory */
    const DevOps *ops;
    cl_device_type type;
    char name[256], vendor[64], driver[64];
    unsigned char build[64];    /* more that has an influence on the code, see store_name */
    cl_uint vendor_id, units, mhz;
    size_t maxgroup, maxitem[3];
    cl_ulong memsize, maxalloc, localsize, cachesize;
    cl_uint cacheline;
    cl_device_local_mem_type localtype;
    int ecc, unified, sm;
    int nodouble;
    int svm;                    /* pointers can be the same as those of the program */
    int weak;                   /* its division and square root are not accurate for all numbers */
    int loose;                  /* they are not always rounded correctly for float */
    int flush;                  /* denormal numbers of type float may become 0 */
    int simd;                   /* the CPU: work-items in step, 16 with AVX-512, 8 with AVX2; kernels are made by emit_x64.c. 0: by our C compiler, see cpu_build */
    int single;                 /* for tests: only code for one work-item */
    cl_uint wave;               /* work-items that run in step */
    int subgroups;              /* programs can use them as sub-groups; otherwise these are whole work-groups */
    int flatom;                 /* see rh_Options */
    void *priv;
};

#define OBJECT cl_icd_dispatch *dispatch; unsigned magic; atomic_int ref
enum { MAGIC_CTX = 0x43545831, MAGIC_QUEUE, MAGIC_MEM, MAGIC_PROG, MAGIC_KERNEL, MAGIC_EVENT, MAGIC_SAMPLER };
#define ISOBJ(o, m) ((o) != NULL && (o)->magic == (m))

typedef struct Callback { struct Callback *next; void (*fn)(void); void *user; cl_int type; } Callback;
/* the callbacks are stored as void (*)(void) and called through their real types */

struct _cl_context {
    OBJECT;
    cl_device_id dev[MAXDEV]; cl_uint ndev;
    cl_context_properties *props; size_t nprops;
    void (CL_CALLBACK *notify)(const char *, const void *, size_t, void *); void *user;
    Callback *destroy;
    struct Shared *shared;      /* shared virtual memory, see svm.c */
};

typedef struct { /* what makes a cl_mem an image */
    cl_mem_object_type type;
    cl_image_format fmt;
    cl_image_desc desc;         /* with the real pitches, and 0 for sides that it does not have */
    cl_mem from;                /* the buffer or image whose memory it uses, or NULL */
    rh_Image d;                 /* what kernels see; for the CPU, itself */
    pthread_mutex_t lock;
    uint64_t on[MAXDEV];        /* the address of a copy on each device */
} Image;

typedef struct { size_t end; unsigned valid; } Span; /* valid: bit 0 the host's memory, bit i + 1 device i */
struct _cl_mem {
    OBJECT;
    Image *img;                 /* NULL: a buffer */
    cl_context ctx;
    cl_mem_flags flags;
    size_t size, origin;
    void *host_ptr;
    cl_mem parent;
    cl_mem_properties *props; size_t nprops;
    atomic_int maps;
    struct Mapping { struct Mapping *next; void *ptr; cl_map_flags flags; size_t off, size; } *mapping; /* protected by the global lock */
    Callback *destroy;
    /* The contents exist in the host's memory and on the devices; at least one
       of the copies is valid once something was written. Sub-buffers use the
       storage of their parent. */
    pthread_mutex_t lock;
    char *host; int ownhost, hostvalid, mapped; /* hostvalid: it had contents from the start; mapped: by svm.c, at the address that it has on a device */
    size_t room;                /* of shared virtual memory: the size that the program asked for */
    int usesvm;                 /* a buffer in shared virtual memory, which is the parent */
    cl_mem from;                /* and a part of such a buffer: that buffer */
    struct { uint64_t addr; } on[MAXDEV];
    Span *span; int nspan, cspan; /* see mem_cut */
};

struct _cl_sampler { OBJECT; cl_context ctx; cl_bool norm; cl_addressing_mode mode; cl_filter_mode filter; cl_sampler_properties *props; size_t nprops; };

typedef struct {
    cl_build_status status;
    cl_program_binary_type type;
    char *options, *log;
    char **pre; int npre;       /* the preprocessed sources: what a binary contains */
    rh_Module *mod;
    NativeProgram *native;
    cl_mem vars;                /* the program-scope variables, once a kernel was started */
    char name[33];              /* in the store, or empty */
} Build;

struct _cl_program {
    OBJECT;
    cl_context ctx;
    cl_device_id dev[MAXDEV]; cl_uint ndev;
    char *src;                  /* NULL for binaries and linked programs */
    int frombinary;
    void *il; size_t nil;       /* SPIR-V; src is then made from it by every build */
    rh_Spec *spec; int nspec;   /* its constants that can be set */
    char *illog;
    Build build[MAXDEV];        /* like dev */
    atomic_int kernels;
    pthread_mutex_t lock;
    Callback *destroy;
};

typedef struct { int set; cl_mem mem; size_t local, off; } Arg; /* off: of a pointer into shared virtual memory */
struct _cl_kernel {
    OBJECT;
    cl_program prog;
    const rh_Kernel *k;         /* its description, that of the first device it was built for */
    int index[MAXDEV];          /* number of the kernel in the module of each device, or -1 */
    Arg *arg;
    char *block;                /* values of the arguments that are not pointers */
    cl_mem *svm; cl_uint nsvm;  /* more shared virtual memory that it uses */
    pthread_mutex_t lock;
};

struct Launch {
    cl_kernel kernel;
    NativeProgram *native; int index;
    const rh_Kernel *k;
    rh_Module *mod;
    Build *build;
    char *block;                /* the argument block with the hidden arguments at its end */
    size_t blocksize;
    Arg *arg;
    cl_uint nsvm;               /* so many of the first mems of the event are used through pointers */
    uint32_t dim;
    size_t offset[3], global[3], local[3], groups[3];
    size_t localmem;            /* bytes of local memory for each work-group */
    char *print; size_t printsize; /* the buffer for printf, in host memory, or NULL */
    cl_ulong start, end;        /* set by a device that knows better than the host's clock; otherwise 0 */
};

typedef struct { cl_mem mem; size_t off, row, slice, org[3]; } Rect;
struct _cl_event {
    OBJECT;
    cl_context ctx;
    cl_command_queue queue;     /* NULL for user events */
    cl_command_type type;
    cl_int status;              /* protected by the global lock, like the callbacks */
    cl_ulong time[4];
    Callback *cb;
    /* the command */
    cl_event next;
    cl_event *wait; cl_uint nwait;
    int all;                    /* waits for everything before it */
    int blocks;                 /* everything after it waits for it */
    cl_mem mem, mem2; cl_mem *mems; cl_uint nmems;
    size_t off, off2, size;
    void *ptr;
    cl_map_flags mapflags;
    Rect r1, r2; size_t region[3];
    char pattern[128]; size_t patsize;
    Launch *launch;
    void (CL_CALLBACK *native)(void *);
};

struct _cl_command_queue {
    OBJECT;
    cl_context ctx;
    cl_device_id dev;
    cl_command_queue_properties props;
    cl_queue_properties *propv; size_t npropv;
    cl_event head, *tail;       /* waiting commands */
    cl_event running;
    atomic_int hold;            /* 1 for the program's references, and 1 for each event */
    int stop;
    int late;                   /* the running command is complete, and its events are being put away */
    int counted;                /* in ending */
    cl_int failed;              /* what went wrong in a command since clFinish */
    cl_ulong since;             /* when a command came to the empty queue */
    pthread_t thread;
};


static cl_icd_dispatch dispatch;
static struct _cl_platform_id platform;
static cl_device_id devices[MAXDEV];
static cl_uint ndevices;

/* All state of events and queues. Threads that wait for any change of it wait
   for the condition. */
static pthread_mutex_t G = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t Gcond = PTHREAD_COND_INITIALIZER;

static void *obj_new(size_t n, unsigned magic) {
    struct { OBJECT; } *o = calloc(1, n);
    if (!o) return NULL;
    o->dispatch = &dispatch;
    o->magic = magic;
    atomic_init(&o->ref, 1);
    return o;
}

static cl_ulong now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (cl_ulong)t.tv_sec * 1000000000u + (cl_ulong)t.tv_nsec;
}

static void text_f(Text *b, const char *fmt, ...) {
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (b->n + (size_t)n + 1 > b->cap) {
        size_t cap = (b->n + (size_t)n + 1) * 2;
        char *p = realloc(b->p, cap);
        if (!p) return;
        b->p = p;
        b->cap = cap;
    }
    va_start(ap, fmt);
    vsnprintf(b->p + b->n, (size_t)n + 1, fmt, ap);
    va_end(ap);
    b->n += (size_t)n;
}

/* the end of every clGet...Info */
static cl_int info(const void *v, size_t n, size_t cap, void *out, size_t *ret) {
    if (out && cap < n) return CL_INVALID_VALUE;
    if (out && n) memcpy(out, v, n);
    if (ret) *ret = n;
    return CL_SUCCESS;
}
#define INFO(T, x) do { T v_ = (x); return info(&v_, sizeof v_, cap, out, ret); } while (0)
#define INFOS(s) do { const char *s_ = (s); return info(s_, strlen(s_) + 1, cap, out, ret); } while (0)
#define FAIL(e) do { if (err) *err = (e); return NULL; } while (0)

static cl_int mem_on(cl_mem m, cl_device_id d, int write, uint64_t *addr);
static cl_int mem_part(cl_mem m, size_t off, size_t size, cl_device_id d, int how);
static cl_int img_on(cl_mem m, cl_device_id d, int write, uint64_t *addr);
static void img_free(cl_mem m);
static cl_mem svm_find(cl_context c, const void *p, size_t *off);
static cl_int svm_run(cl_event e, cl_device_id d);
static uint32_t smp_bits(cl_sampler s);
cl_int rhea_clRetainContext(cl_context c);
cl_int rhea_clReleaseContext(cl_context c);
cl_int rhea_clReleaseMemObject(cl_mem m);
cl_int rhea_clReleaseEvent(cl_event e);
cl_int rhea_clReleaseKernel(cl_kernel k);
cl_int rhea_clReleaseProgram(cl_program p);
