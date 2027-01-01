/* What a debugger is told about a program: run.cmake stops it with gdb, and compares. */
#include <stdio.h>

struct Point { double x, y; struct Point *next; unsigned flag : 3; int tag : 5; };
typedef union { int i; float f; } Both;
static struct Point origin = {1.5, -2.5, NULL, 5, -3};
int counter = 42;
static int (*later)(int);

static int twice(int n) { return n * 2; }

__attribute__((noinline)) static int inner(const char *name, int n, struct Point *p) {
    int local = later(n);
    char text[6] = "hello";
    Both u;
    unsigned char small = 200;
    u.f = 1.0f;
    for (int i = 0; i < 3; i++) {
        long local = i + 100;
        counter += (int)local; /* STOP 1 */
    }
    p->tag++;
    return local + text[0] + u.i + small + (name != NULL); /* STOP 2 */
}

__attribute__((noinline)) static int outer(int depth,
                                           struct Point *p) {
    int r;
    if (depth > 0) return outer(depth - 1, p) + 1;
    r = inner("a name",
              7, p);
    return r;
}

int main(void) {
    struct Point here = origin;
    here.next = &origin;
    later = twice;
    printf("%d\n", outer(2, &here));
    return 0;
}
