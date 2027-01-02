#ifndef SALT
#define SALT 1e-30f /* run.c changes it, so that no cache knows the program */
#endif
#define KERNEL(name) kernel void name(global float *out, global const float *in, int n)
#define FN static
#define CONSTANT constant
#define LOCAL(type, name, size) local type name[size]
#define BARRIER barrier(CLK_LOCAL_MEM_FENCE)
#define GID ((int)get_global_id(0))
#define LID ((int)get_local_id(0))
#define SQRT sqrt
#define SIN sin
#define COS cos
typedef uint u32;
