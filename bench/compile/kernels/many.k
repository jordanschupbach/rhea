/* A program of 64 kernels of medium size, as in a library. */
#define ONE(name, c) KERNEL(name) { \
    int i = GID, j; \
    float x = in[i], sum = SALT; \
    for (j = 0; j < 16 + c; j++) { \
        float d = in[(i + j * (c + 1)) % n] - x, r = d * d + 0.5f; \
        if (r > 1.0f + c) sum += d / SQRT(r); else sum -= d * r * 0.25f; \
    } \
    out[i] = sum * (1.0f + c); }
#define FOUR(p, c) ONE(p##0, c) ONE(p##1, c + 1) ONE(p##2, c + 2) ONE(p##3, c + 3)
#define SIXTEEN(p, n) FOUR(p##a, n) FOUR(p##b, n + 4) FOUR(p##c, n + 8) FOUR(p##d, n + 12)
SIXTEEN(k0, 0) SIXTEEN(k1, 16) SIXTEEN(k2, 32) SIXTEEN(k3, 48)
