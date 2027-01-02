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
    int image;               /* 1 and more: the type of image, see image_names in builtin.c; the argument is the address of an rh_Image */
    int access;              /* of images: 1 read_only, 2 write_only, 3 read_write */
    int sampler;             /* a sampler_t; the argument is a number, see rh_Sampler */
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
    int subgroups;           /* uses sub-groups that are whole work-groups: at most RH_SUBGROUP work-items in a group */
    int waves;               /* uses the sub-groups of the device */
    int wave;                /* how many work-items run in step, or 0; set by the device */
    int fn;                  /* index of the IR function */
} rh_Kernel;

/* Follows the argument block of every kernel, aligned to 8. */
typedef struct { uint64_t offset[3], printf_buf, vars; uint32_t work_dim, pad; } rh_Hidden; /* vars: the address of the program-scope variables */
/* Only PTX, after that: CUDA launches at most 65535 work-groups in the second and third dimension, so cuda_run may divide a launch. */
typedef struct { uint32_t base[2], groups[2]; } rh_Part;

/* The push constants of a kernel for Vulkan. The argument block follows, if there
   is room for it; otherwise args is its address. */
typedef struct { uint64_t globals, args; uint32_t base[3], groups[3]; } rh_Push;

/* What a kernel knows about an image: like __rh_img in image.cl. The pixel x, y, z is at data + x * size + y * row + z * slice, where y is
   the layer of a 1D array and z that of a 2D array. h and d are 1 if it has no such side; n: layers; count: numbers in a pixel. */
typedef struct { uint64_t data, slice; uint32_t w, h, d, n, row, order, type, size, count, pad; } rh_Image;
enum { RH_S_NORM = 1, RH_S_EDGE = 2, RH_S_CLAMP = 4, RH_S_REPEAT = 6, RH_S_MIRROR = 8, RH_S_NEAREST = 16, RH_S_LINEAR = 32 }; /* CLK_.. in macros.cl */

typedef struct { const char *s; int len; } rh_Str;

typedef struct rh_Module {
    rh_Kernel *kernel; int nkernel;
    rh_Str *str; int nstr;   /* format strings and strings printed with %s */
    char *vars; size_t nvars; /* the program-scope variables: their first values */
    size_t *fix; int nfix;    /* those that are addresses of others: they are offsets, to which the address of vars is to be added */
    void *priv;
} rh_Module;
enum { RH_FA_ADD32 = 1, RH_FA_ADD64 = 2, RH_FA_MINMAX32 = 4, RH_FA_MINMAX64 = 8, RH_FA_TOGETHER = 16 /* no, but the sub-group operations work among those work-items that get there */ };
enum { RH_GROUP_CPU = 4096, RH_GROUP_GPU = 1024, RH_SUBGROUP = 128 }; /* the most work-items in a group */

typedef struct { const char *name, *text; } rh_Header;
typedef struct {
    int target;
    int soft_math;           /* use our own math functions even where the target has them */
    int simd;                /* for rh_emit_x64: like a GPU, products and sums in one step, few branches; needs soft_math */
    int weak_div;            /* the division and square root of the target are not accurate for all numbers */
    int flush32;             /* the target takes float numbers below 0x1p-126 for 0 */
    int no_double;           /* the target has no double: programs cannot use it, and our own functions do without */
    int waves;               /* the target has sub-groups: work-items that run in step */
    int flatom;              /* what the back end does with float numbers in global memory (of a CPU: in any) in one step: RH_FA_.. */
    int check_only;          /* the source may use functions of others: only parse it, the module has no kernels */
    int noopt;               /* host programs: leave out opt.c */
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
    int radv;                /* Mesa's driver for Radeons: see sp_hidden */
} rh_SpvTarget;
typedef struct {
    uint32_t *code; size_t n; /* malloced; n words */
    int at_size[3];          /* words to be replaced by the work-group size */
    int at_local[4];         /* and by the length of local memory in units of 1, 2, 4 and 8 bytes; 0: not needed */
    int push;                /* the argument block is in the push constants */
} rh_Spirv;
typedef struct { char *code; size_t n, frame; int barriers; int *at, nat; const char *why; } rh_X64; /* code: malloced; at, malloced: where it has addresses of program-scope constants; why: what it cannot do */
/* Machine code for x86-64 with AVX-512, for 16 lanes or 1; full: only for calls with all lanes; see emit_x64.c. globals: where the program-scope constants are, after rh_globals. */
RH_API int rh_emit_x64(rh_Module *m, int kernel, int lanes, int full, int avx2, uint64_t globals, rh_X64 *out);
RH_API int rh_emit_spirv(rh_Module *m, int kernel, const rh_SpvTarget *t, rh_Spirv *out);
/* Program-scope constants, for Vulkan: their size in bytes; writes them to out unless it is NULL, for a buffer at address base. */
RH_API size_t rh_globals(rh_Module *m, void *out, uint64_t base);
RH_API int rh_globals_at(rh_Module *m, size_t *out); /* where these contain addresses, which are to be moved with base; returns how many; out may be NULL */

/* A C source file for this computer, x86-64 Linux: an ELF object file, malloced, or NULL. *deps receives the names of
   the files that were read, each ended by a newline; it may be NULL. */
typedef struct { const char *file, *text, *defs; const char *const *dirs; int ndirs, nowarn, werror, preprocess, noopt, cxx, debug; const char *dir; } rh_HostOptions; /* cxx: the file is C++; debug: 1 lines and functions, 2 variables too, which needs noopt; dir: the current directory, for debuggers */
RH_API char *rh_compile_host(const rh_HostOptions *o, size_t *n, char **deps, char **log);


/* SPIR-V for OpenCL as input: rh_read_spirv makes a source for rh_compile from it, malloced, or NULL. The constants whose values can be set
   before are found by rh_spirv_specs, which returns how many there are, or -1 if it is not SPIR-V. */
typedef struct { uint32_t id, size; uint64_t value; int set; } rh_Spec;
RH_API int rh_spirv_specs(const void *il, size_t n, rh_Spec *out, int cap);
RH_API char *rh_read_spirv(const void *il, size_t n, rh_Spec *spec, int nspec, char **log);

#endif
