#ifndef SALT
#define SALT 1e-30f /* run.c changes it, so that no cache knows the program */
#endif
#define KERNEL(name) extern "C" __global__ void name(float *out, const float *in, int n)
#define FN static __device__
#define CONSTANT static __constant__ const
#define LOCAL(type, name, size) __shared__ type name[size]
#define BARRIER __syncthreads()
#define GID ((int)(blockIdx.x * blockDim.x + threadIdx.x))
#define LID ((int)threadIdx.x)
#define SQRT sqrtf
#define SIN sinf
#define COS cosf
typedef unsigned int u32;
