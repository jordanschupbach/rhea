#ifndef SALT
#define SALT 1e-30f /* run.c changes it, so that no cache knows the program */
#endif
#define KERNEL(name) static void name##_item(int GID, float *out, const float *in, int n); \
    void name(float *out, const float *in, int n) { int i; for (i = 0; i < n; i++) name##_item(i, out, in, n); } \
    static void name##_item(int GID, float *out, const float *in, int n)
#define FN static
#define CONSTANT static const
#define SQRT sqrtf
#define SIN sinf
#define COS cosf
typedef unsigned int u32;
float sqrtf(float), sinf(float), cosf(float);
