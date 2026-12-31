/* Two files that call each other, built by different compilers. */
#include <stdarg.h>
#include <stddef.h>
typedef struct { float x, y; } V2;
typedef struct { float x, y, z; } V3;
typedef struct { int i; float f; double d; } Ifd;
typedef struct { double d; long l; } Dl;
typedef struct { char c[5]; } C5;
typedef struct { long a[3]; } L3;
typedef struct { unsigned a : 5; int b : 11; unsigned long c : 33; } Bits;
typedef union { double d; long l; } U;
#define SIGNATURE(name) \
    V2 name##_v2(V2 a, float k); V3 name##_v3(int n, V3 a, V3 b); Ifd name##_ifd(Ifd a, Ifd b, Ifd c, Ifd d, Ifd e); Dl name##_dl(Dl a); C5 name##_c5(C5 a, char k); \
    L3 name##_l3(L3 a, int k, L3 b); Bits name##_bits(Bits a); U name##_u(U a, double d); double name##_va(int n, ...); signed char name##_small(signed char a, unsigned char b, short c, _Bool d); \
    int name##_check(void);
SIGNATURE(one)
SIGNATURE(two)
