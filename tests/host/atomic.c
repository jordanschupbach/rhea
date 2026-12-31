/* Atomic operations, threads, and assembly inside functions. */
#include "check.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
int failures;

static _Atomic int counter;
static atomic_long total;
static _Atomic double real;
static atomic_flag lock = ATOMIC_FLAG_INIT;
static int guarded, plain;
static _Thread_local int mine;
struct Pair { int a, b; };
static _Atomic struct Pair pair;

static void *work(void *arg) {
    int i;
    for (i = 0; i < 20000; i++) {
        struct Pair p = atomic_load(&pair), q;
        counter++;
        atomic_fetch_add_explicit(&total, i, memory_order_relaxed);
        real += 0.5;
        do { q = p; q.a++; q.b--; } while (!atomic_compare_exchange_weak(&pair, &p, q));
        while (atomic_flag_test_and_set_explicit(&lock, memory_order_acquire)) __builtin_ia32_pause();
        guarded++;
        atomic_flag_clear_explicit(&lock, memory_order_release);
        __sync_fetch_and_add(&plain, 2);
        mine++;
    }
    CHECK(mine == 20000);
    return arg;
}
static uint64_t mul(uint64_t a, uint64_t b, uint64_t *high) { uint64_t lo; __asm__("mulq %3" : "=a"(lo), "=d"(*high) : "%0"(a), "r"(b) : "cc"); return lo; }
static int bits(unsigned v) { int r; __asm__ __volatile__("popcntl %1, %0" : "=r"(r) : "rm"(v)); return r; }

int main(void) {
    pthread_t t[8];
    int i, expect = 7;
    uint64_t hi;
    unsigned a, b, c, d;
    for (i = 0; i < 8; i++) pthread_create(&t[i], NULL, work, NULL);
    for (i = 0; i < 8; i++) pthread_join(t[i], NULL);
    CHECK(counter == 160000 && total == 8 * 199990000l && real == 80000 && guarded == 160000 && plain == 320000);
    { struct Pair p = pair; CHECK(p.a == 160000 && p.b == -160000); }
    counter = 7;
    CHECK(!atomic_compare_exchange_strong(&counter, &guarded, 1) && guarded == 7);
    CHECK(atomic_compare_exchange_strong(&counter, &expect, 9) && counter == 9 && atomic_exchange(&counter, 12) == 9);
    CHECK(atomic_fetch_and(&counter, 6) == 12 && counter == 4 && atomic_fetch_or(&counter, 3) == 4 && atomic_fetch_xor(&counter, 1) == 7 && atomic_fetch_sub(&counter, 2) == 6 && counter-- == 4 && (counter *= 5) == 15 && (counter <<= 2) == 60);
    { unsigned char v = 250; short w = 5; CHECK(__atomic_add_fetch(&v, 10, __ATOMIC_SEQ_CST) == 4 && __sync_val_compare_and_swap(&w, 5, -3) == 5 && w == -3 && __sync_bool_compare_and_swap(&w, -3, 1) && __atomic_nand_fetch(&w, 1, __ATOMIC_RELAXED) == -2); }
    { long v, w = 5; __atomic_store_n(&v, 3, __ATOMIC_RELEASE); __atomic_exchange(&v, &w, &w, __ATOMIC_ACQ_REL); CHECK(v == 5 && w == 3 && __atomic_load_n(&v, __ATOMIC_ACQUIRE) == 5); }
    __sync_synchronize(); atomic_thread_fence(memory_order_seq_cst); CHECK(atomic_is_lock_free(&counter));
    CHECK(mul(0xffffffffffffffff, 0x10, &hi) == 0xfffffffffffffff0 && hi == 15 && bits(0xf0f0) == 8);
    __asm__("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "0"(0), "2"(0)); CHECK(a > 0 && b != 0);
    { int k = 0; __asm__ __volatile__("1: incl %0\n\tcmpl $10, %0\n\tjl 1b" : "+r"(k) : : "cc"); CHECK(k == 10); }
    { double x = 2; __asm__("sqrtsd %1, %0" : "=x"(x) : "x"(x)); CHECK(x > 1.4142 && x < 1.4143); }
    { int v[2] = {1, 2}; __asm__ __volatile__("xchgl %%eax, %1" : "=a"(i), "+m"(v[1]) : "0"(5)); CHECK(i == 2 && v[1] == 5 && v[0] == 1); }
    return failures != 0;
}
