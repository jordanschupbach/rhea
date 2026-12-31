/* The rhea compiler as a library: OpenCL C source in, C, PTX or SPIR-V out. */
#ifndef RHCC_H
#define RHCC_H
#include <stddef.h>
#include <stdint.h>

enum { RH_CPU, RH_GPU, RH_HOST };                                  /* targets */
enum { RH_PRIVATE, RH_GLOBAL, RH_LOCAL, RH_CONSTANT };    /* address spaces */

typedef struct {
    const char *name, *type; /* the type as written, for clGetKernelArgInfo */
    int as;                  /* address space of what a pointer points to; RH_PRIVATE for values */
    int isptr, isconst, isvolatile, isrestrict;
    int off, size;           /* place in the argument block */
} rh_Param;

typedef struct {
    const char *name, *attrs;
    rh_Param *param; int nparam;
    int argsize;             /* bytes of the argument block, before the hidden arguments */
    int localsize;           /* __local variables of the kernel */
    int privsize;            /* bytes of private memory in slots */
    int nreg;                /* IR registers: at most this many values live at once */
    int barrier;             /* work-items have to wait for each other */
    int reqd[3], hint[3];    /* work-group size attributes, 0 if absent */
    int uses_printf;
    int wave;                /* how many work-items run in step, or 0; set by the device */
    int fn;                  /* index of the IR function */
} rh_Kernel;

/* Follows the argument block of every kernel, aligned to 8. */
typedef struct { uint64_t offset[3], printf_buf; uint32_t work_dim, pad; } rh_Hidden;

/* The push constants of a kernel for Vulkan. The argument block follows, if there
   is room for it; otherwise args is its address. */
typedef struct { uint64_t globals, args; uint32_t base[3], groups[3]; } rh_Push;

typedef struct { const char *s; int len; } rh_Str;

typedef struct rh_Module {
    rh_Kernel *kernel; int nkernel;
    rh_Str *str; int nstr;   /* format strings and strings printed with %s */
    void *priv;
} rh_Module;

typedef struct { const char *name, *text; } rh_Header;
typedef struct {
    int target;
    int soft_math;           /* use our own math functions even where the target has them */
    int simd;                /* for rh_emit_x64: like a GPU, products and sums in one step, few branches; needs soft_math */
    int weak_div;            /* the division and square root of the target are not accurate for all numbers */
    int check_only;          /* the source may use functions of others: only parse it, the module has no kernels */
    const char *options;     /* as given to clBuildProgram */
    const rh_Header *headers; int nheaders;
} rh_Options;

#define RH_API __attribute__((visibility("hidden"))) /* not exported by libOpenCL */

/* All of these need a few MiB of stack. *log receives malloced text, or NULL. */
RH_API rh_Module *rh_compile(const rh_Options *o, const char *const *src, int nsrc, char **log);
RH_API char *rh_preprocess(const rh_Options *o, const char *src, char **log); /* malloced */
RH_API int rh_check_options(const char *options); /* 0 if they are valid */
RH_API void rh_free(rh_Module *m);

/* Both return malloced text. */
RH_API char *rh_emit_c(rh_Module *m);
RH_API char *rh_emit_ptx(rh_Module *m, int sm); /* sm: 89 for sm_89 */

typedef struct { /* what a Vulkan device can do */
    int fma;                 /* VK_KHR_shader_fma */
    int strict;              /* VK_KHR_shader_float_controls2: calculates just as written */
    int denorm32, denorm64, nan, rte; /* can be told to keep denormal numbers, NaN and infinity, and to round to even */
    int maxpush;             /* bytes of push constants */
} rh_SpvTarget;
typedef struct {
    uint32_t *code; size_t n; /* malloced; n words */
    int at_size[3];          /* words to be replaced by the work-group size */
    int at_local[4];         /* and by the length of local memory in units of 1, 2, 4 and 8 bytes; 0: not needed */
    int push;                /* the argument block is in the push constants */
} rh_Spirv;
typedef struct { char *code; size_t n, frame; int barriers; const char *why; } rh_X64; /* code: malloced; why: what it cannot do */
/* Machine code for x86-64 with AVX-512, for 16 lanes or 1; full: only for calls with all lanes; see emit_x64.c. globals: where the program-scope constants are, after rh_globals. */
RH_API int rh_emit_x64(rh_Module *m, int kernel, int lanes, int full, int avx2, uint64_t globals, rh_X64 *out);
RH_API int rh_emit_spirv(rh_Module *m, int kernel, const rh_SpvTarget *t, rh_Spirv *out);
/* Program-scope constants, for Vulkan: their size in bytes; writes them to out unless it is NULL, for a buffer at address base. */
RH_API size_t rh_globals(rh_Module *m, void *out, uint64_t base);

/* A C source file for this computer, x86-64 Linux: an ELF object file, malloced, or NULL. *deps receives the names of
   the files that were read, each ended by a newline; it may be NULL. */
typedef struct { const char *file, *text, *defs; const char *const *dirs; int ndirs, nowarn, werror, preprocess; } rh_HostOptions;
RH_API char *rh_compile_host(const rh_HostOptions *o, size_t *n, char **deps, char **log);

#endif
