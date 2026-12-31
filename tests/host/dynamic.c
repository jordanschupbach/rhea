/* Memory and jumps that are only known while the program runs: arrays of variable size,
   alloca, computed goto, statement expressions, and old-style definitions. */
#include "check.h"
#include <alloca.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdlib.h>
int failures;

static int total(int n, int m, int a[n][m]) { int i, j, s = 0; for (i = 0; i < n; i++) for (j = 0; j < m; j++) s += a[i][j]; return s; }
static int calls;
static int count(void) { return ++calls + 2; }
static size_t shape(int n, char a[][n++]) { return sizeof *a * 100 + (size_t)n; }
static int recurse(int n) {
    int a[n + 1], i, s = 0;
    for (i = 0; i <= n; i++) a[i] = i;
    if (n > 0) s = recurse(n - 1);
    for (i = 0; i <= n; i++) s += a[i];
    return s;
}
static uintptr_t loops(int n) { /* the same memory every time round */
    uintptr_t first = 0;
    int i;
    for (i = 0; i < n; i++) {
        char b[1000 + i % 3];
        memset(b, i, sizeof b);
        if (i % 5 == 1) continue;
        if (!first) first = (uintptr_t)b;
        if (first - (uintptr_t)b > 64 && (uintptr_t)b - first > 64) return 1;
        if (b[sizeof b - 1] != (char)i) return 2;
    }
    return 0;
}
static int machine(const char *code) { /* a small interpreter */
    static const void *const ops[] = {&&add, &&twice, &&less, &&stop};
    static const int offsets[] = {&&add - &&add, &&twice - &&add, &&less - &&add, &&stop - &&add};
    int v = 0, k = 0;
#define NEXT do { int c = *code++ - '0'; if (k++ & 1) goto *ops[c]; goto *(&&add + offsets[c]); } while (0)
    NEXT;
add: v += 5; NEXT;
twice: v *= 2; NEXT;
less: v--; NEXT;
stop: return v;
}
static int old(a, b, p) int a; float b; const char *p; { return a + (int)b + p[0]; }
static jmp_buf env;
static void leave(int k) { longjmp(env, k); }
#define MAX(a, b) ({ __auto_type x_ = (a); __auto_type y_ = (b); x_ > y_ ? x_ : y_; })

int main(void) {
    int n = 4, m = 3, i, j;
    int a[n][m], (*row)[m] = a;
    size_t before = sizeof a;
    for (i = 0; i < n; i++) for (j = 0; j < m; j++) a[i][j] = i * m + j;
    CHECK(total(n, m, a) == 66 && sizeof a == 48 && sizeof *row == 12 && row[2][1] == 7 && *(row + 1)[1] == 6);
    n = 9; CHECK(sizeof a == before);
    CHECK(sizeof(int[count()]) == 12 && calls == 1);
    CHECK(shape(6, NULL) == 607 && recurse(20) == 1540 && loops(100000) == 0);
    { char *p = alloca((size_t)n), *q = __builtin_alloca(100); memset(p, 1, (size_t)n); memset(q, 2, 100); CHECK(p[8] == 1 && ((uintptr_t)q & 15) == 0); }
    { typedef double Row[n]; Row r; n = 2; CHECK(sizeof r == 72 && sizeof(Row) == 72); }
    { _Alignas(64) char c[100]; _Alignas(256) int d; CHECK(((uintptr_t)c & 63) == 0 && ((uintptr_t)&d & 255) == 0); }
    CHECK(machine("0012103") == 43 && machine("3") == 0);
    CHECK(old(1, 2.5f, "a") == 100);
    i = 3; j = MAX(i++, 2); CHECK(j == 3 && i == 4 && MAX(1.5, 1) == 1.5);
    CHECK((i ?: 7) == 4 && (0 ?: 7) == 7);
    switch (i) { case 1 ... 3: j = 0; break; case 4 ... 9: j = 1; break; default: j = 2; } CHECK(j == 1);
    { volatile int k = 0; int r = setjmp(env); if (r < 3) { k++; leave(r + 1); } CHECK(k == 3 && r == 3); }
    { __label__ out; for (i = 0;; i++) for (j = 0; j < 5; j++) if (i * j == 12) goto out; out: CHECK(i == 3 && j == 4); }
    return failures != 0;
}
