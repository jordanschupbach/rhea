/* Data: initial values with addresses, static and thread-local variables, several files, a library. */
#include "check.h"
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include "data.h"

int failures;
static int numbers[] = {1, 2, 3, 4, 5}, *third = &numbers[2], *end = numbers + 5;
static const char *const words[] = {"one", "two", "three"};
static char text[] = "changeable";
static struct Node { int v; struct Node *next; const char *s; } b, a = {1, &b, "a"}, b = {2, &a, "b"};
static const double table[4] = {1.5, -2.5, 1e300};
static double zeros[1000];
static int (*fn)(int) = other_twice;
static void *self = &self;
static size_t len = sizeof words / sizeof *words;
int common;
int common;
extern int common;
static _Thread_local int local = 7;
_Thread_local int visible;
static struct { char c; long *p; short s[3]; } mixed = {'c', &other_long, {1, 2}};
static struct Deep { int n[2]; struct { float f; char t[4]; } in[2]; } deep = {{1, 2}, {{1.5f, "ab"}, {.t = {'x'}}}}, flat = {1, 2, 3, 'a', 'b'};
static union { int i; float f; } uni = {.f = 1.0f};
static uintptr_t address = (uintptr_t)&common;

static int count(void) { static int n = 10; static int m; m += 2; return ++n + m; }
static _Thread_local const char *word = "abc"; /* a variable of each thread that begins with an address */
static _Thread_local const char **toword = NULL;
static void *thread(void *p) { toword = &word; if (strcmp(*toword, "abc")) return NULL; word = "changed"; local += 5; visible = 9; *(int *)p = local + visible; return &local; }

int main(void) {
    pthread_t t;
    int r = 0;
    void *where;
    SAME(word, "abc");
    CHECK(*third == 3 && end[-1] == 5 && end - third == 3 && len == 3);
    SAME(words[2], "three");
    text[0] = 'C'; SAME(text, "Changeable");
    CHECK(a.next == &b && b.next->v == 1 && !strcmp(a.next->s, "b"));
    CHECK(table[0] == 1.5 && table[2] == 1e300 && table[3] == 0 && zeros[999] == 0);
    CHECK(fn(4) == 8 && self == &self && common == 0 && address == (uintptr_t)&common);
    CHECK(mixed.c == 'c' && *mixed.p == 1234567890123 && mixed.s[1] == 2 && mixed.s[2] == 0);
    CHECK(deep.in[0].f == 1.5f && deep.in[0].t[1] == 'b' && deep.in[1].t[0] == 'x' && deep.in[1].f == 0 && flat.in[0].f == 3 && flat.in[0].t[1] == 'b' && flat.in[1].f == 0);
    CHECK(uni.i == 0x3f800000);
    CHECK(count() == 13 && count() == 16);
    CHECK(other_text[0] == 'o' && other_count(3) == 3 && other_count(4) == 7 && other_counter == 7);
    CHECK(other_hidden(2) == 102);
    { int (*x)(int) = other_twice; CHECK(x == other_address()); }
    CHECK(library_call(library_back, 5) == 26 && library_number == 25 && !strcmp(library_error(3), "error 3"));
    library_number = 40; CHECK(library_get() == 40);
    errno = 0; CHECK(strtol("99999999999999999999", NULL, 10) == 9223372036854775807L && errno == ERANGE);
    CHECK(!pthread_create(&t, NULL, thread, &r) && !pthread_join(t, &where) && r == 21 && local == 7 && visible == 0 && where != &local);
    if (!failures) fprintf(stderr, "%s", "");
    return failures != 0;
}
