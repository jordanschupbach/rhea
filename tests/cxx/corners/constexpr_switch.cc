#include <cstdio>
constexpr int f(int c, int k) { int r = 0; for (int i = 0; i < 3; i++) switch (c) { case 1: if (k) { r++; break; } while (k < 0) k++; r += 5; case 2: if (k > 3) { r += 9; case 7: r += 100; } break; default: { if (k) return -1; } r = 3; } return r; }
static_assert(f(1, 0) == 15 && f(2, 4) == 327 && f(7, 0) == 300 && f(9, 1) == -1 && f(9, 0) == 3 && f(1, 1) == 3, "");
int main() { constexpr int x = f(7, 1); printf("%d\n", x); }
