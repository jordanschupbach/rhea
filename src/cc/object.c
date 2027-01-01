/* A C source file to an ELF object file. */
#include "elf.h"

static const char host_defs[] =
    "#define __STDC__ 1\n#define __STDC_HOSTED__ 1\n#define __STDC_VERSION__ 201112L\n"
    "#define __GNUC__ 4\n#define __GNUC_MINOR__ 2\n#define __GNUC_PATCHLEVEL__ 1\n#define __GNUC_STDC_INLINE__ 1\n#define __VERSION__ \"rhea 0.1.0\"\n#define __RHEA__ 1\n#define __NO_MATH_ERRNO__ 1\n"
    "#define __x86_64__ 1\n#define __x86_64 1\n#define __amd64__ 1\n#define __amd64 1\n#define __linux__ 1\n#define __linux 1\n#define linux 1\n#define __unix__ 1\n#define __unix 1\n#define unix 1\n#define __gnu_linux__ 1\n#define __ELF__ 1\n"
    "#define __LP64__ 1\n#define _LP64 1\n#define __CHAR_BIT__ 8\n#define __SIZEOF_SHORT__ 2\n#define __SIZEOF_INT__ 4\n#define __SIZEOF_LONG__ 8\n#define __SIZEOF_LONG_LONG__ 8\n#define __SIZEOF_POINTER__ 8\n#define __SIZEOF_SIZE_T__ 8\n#define __SIZEOF_PTRDIFF_T__ 8\n#define __SIZEOF_WCHAR_T__ 4\n#define __SIZEOF_WINT_T__ 4\n#define __SIZEOF_FLOAT__ 4\n#define __SIZEOF_DOUBLE__ 8\n#define __SIZEOF_LONG_DOUBLE__ 16\n"
    "#define __ORDER_LITTLE_ENDIAN__ 1234\n#define __ORDER_BIG_ENDIAN__ 4321\n#define __ORDER_PDP_ENDIAN__ 3412\n#define __BYTE_ORDER__ 1234\n#define __FLOAT_WORD_ORDER__ 1234\n#define __BIGGEST_ALIGNMENT__ 16\n"
    "#define __SIZE_TYPE__ unsigned long\n#define __PTRDIFF_TYPE__ long\n#define __WCHAR_TYPE__ int\n#define __WINT_TYPE__ unsigned int\n#define __INTPTR_TYPE__ long\n#define __UINTPTR_TYPE__ unsigned long\n#define __INTMAX_TYPE__ long\n#define __UINTMAX_TYPE__ unsigned long\n"
    "#define __SCHAR_MAX__ 127\n#define __SHRT_MAX__ 32767\n#define __INT_MAX__ 2147483647\n#define __LONG_MAX__ 9223372036854775807L\n#define __LONG_LONG_MAX__ 9223372036854775807LL\n#define __WCHAR_MAX__ 2147483647\n#define __WCHAR_MIN__ (-2147483647 - 1)\n#define __USER_LABEL_PREFIX__\n#define __REGISTER_PREFIX__\n"
    "#define __SIZEOF_INT128__ 16\n#define __INT8_TYPE__ signed char\n#define __INT16_TYPE__ short\n#define __INT32_TYPE__ int\n#define __INT64_TYPE__ long\n#define __UINT8_TYPE__ unsigned char\n#define __UINT16_TYPE__ unsigned short\n#define __UINT32_TYPE__ unsigned int\n#define __UINT64_TYPE__ unsigned long\n#define __CHAR16_TYPE__ unsigned short\n#define __CHAR32_TYPE__ unsigned int\n"
    "#define __INT8_MAX__ 127\n#define __INT16_MAX__ 32767\n#define __INT32_MAX__ 2147483647\n#define __INT64_MAX__ 9223372036854775807L\n#define __UINT8_MAX__ 255\n#define __UINT16_MAX__ 65535\n#define __UINT32_MAX__ 4294967295U\n#define __UINT64_MAX__ 18446744073709551615UL\n#define __SIZE_MAX__ 18446744073709551615UL\n#define __PTRDIFF_MAX__ 9223372036854775807L\n#define __INTPTR_MAX__ 9223372036854775807L\n#define __UINTPTR_MAX__ 18446744073709551615UL\n#define __INTMAX_MAX__ 9223372036854775807L\n#define __UINTMAX_MAX__ 18446744073709551615UL\n#define __INT_WIDTH__ 32\n#define __LONG_WIDTH__ 64\n#define __LONG_LONG_WIDTH__ 64\n#define __SIG_ATOMIC_TYPE__ int\n"
    "#define __INT_LEAST8_TYPE__ signed char\n#define __INT_LEAST16_TYPE__ short\n#define __INT_LEAST32_TYPE__ int\n#define __INT_LEAST64_TYPE__ long\n#define __UINT_LEAST8_TYPE__ unsigned char\n#define __UINT_LEAST16_TYPE__ unsigned short\n#define __UINT_LEAST32_TYPE__ unsigned int\n#define __UINT_LEAST64_TYPE__ unsigned long\n#define __INT_FAST8_TYPE__ signed char\n#define __INT_FAST16_TYPE__ long\n#define __INT_FAST32_TYPE__ long\n#define __INT_FAST64_TYPE__ long\n#define __UINT_FAST8_TYPE__ unsigned char\n#define __UINT_FAST16_TYPE__ unsigned long\n#define __UINT_FAST32_TYPE__ unsigned long\n#define __UINT_FAST64_TYPE__ unsigned long\n"
    "#define __INT8_C(c) c\n#define __INT16_C(c) c\n#define __INT32_C(c) c\n#define __INT64_C(c) c##L\n#define __UINT8_C(c) c\n#define __UINT16_C(c) c\n#define __UINT32_C(c) c##U\n#define __UINT64_C(c) c##UL\n#define __INTMAX_C(c) c##L\n#define __UINTMAX_C(c) c##UL\n"
    "#define __ATOMIC_RELAXED 0\n#define __GCC_ATOMIC_TEST_AND_SET_TRUEVAL 1\n#define __ATOMIC_CONSUME 1\n#define __ATOMIC_ACQUIRE 2\n#define __ATOMIC_RELEASE 3\n#define __ATOMIC_ACQ_REL 4\n#define __ATOMIC_SEQ_CST 5\n#define __GCC_HAVE_SYNC_COMPARE_AND_SWAP_1 1\n#define __GCC_HAVE_SYNC_COMPARE_AND_SWAP_2 1\n#define __GCC_HAVE_SYNC_COMPARE_AND_SWAP_4 1\n#define __GCC_HAVE_SYNC_COMPARE_AND_SWAP_8 1\n#define __GCC_ATOMIC_INT_LOCK_FREE 2\n#define __GCC_ATOMIC_LONG_LOCK_FREE 2\n#define __GCC_ATOMIC_POINTER_LOCK_FREE 2\n"
    "#define __FLT_RADIX__ 2\n#define __DECIMAL_DIG__ 21\n#define __FLT_MANT_DIG__ 24\n#define __FLT_DIG__ 6\n#define __FLT_MIN_EXP__ (-125)\n#define __FLT_MIN_10_EXP__ (-37)\n#define __FLT_MAX_EXP__ 128\n#define __FLT_MAX_10_EXP__ 38\n#define __FLT_MAX__ 0x1.fffffep127f\n#define __FLT_MIN__ 0x1p-126f\n#define __FLT_EPSILON__ 0x1p-23f\n#define __FLT_DENORM_MIN__ 0x1p-149f\n#define __FLT_HAS_INFINITY__ 1\n#define __FLT_HAS_QUIET_NAN__ 1\n#define __FLT_HAS_DENORM__ 1\n"
    "#define __DBL_MANT_DIG__ 53\n#define __DBL_DIG__ 15\n#define __DBL_MIN_EXP__ (-1021)\n#define __DBL_MIN_10_EXP__ (-307)\n#define __DBL_MAX_EXP__ 1024\n#define __DBL_MAX_10_EXP__ 308\n#define __DBL_MAX__ 0x1.fffffffffffffp1023\n#define __DBL_MIN__ 0x1p-1022\n#define __DBL_EPSILON__ 0x1p-52\n#define __DBL_DENORM_MIN__ 0x1p-1074\n#define __DBL_HAS_INFINITY__ 1\n#define __DBL_HAS_QUIET_NAN__ 1\n#define __DBL_HAS_DENORM__ 1\n"
    "#define __LDBL_MANT_DIG__ 64\n#define __LDBL_DIG__ 18\n#define __LDBL_MIN_EXP__ (-16381)\n#define __LDBL_MIN_10_EXP__ (-4931)\n#define __LDBL_MAX_EXP__ 16384\n#define __LDBL_MAX_10_EXP__ 4932\n#define __LDBL_MAX__ 0x1.fffffffffffffffep16383L\n#define __LDBL_MIN__ 0x1p-16382L\n#define __LDBL_EPSILON__ 0x1p-63L\n#define __LDBL_DENORM_MIN__ 0x1p-16445L\n#define __LDBL_HAS_INFINITY__ 1\n#define __LDBL_HAS_QUIET_NAN__ 1\n#define __LDBL_HAS_DENORM__ 1\n"
    "#define __PIC__ 2\n#define __pic__ 2\n#define __OPTIMIZE__ 1\n#define __NO_INLINE__ 1\n#define __FINITE_MATH_ONLY__ 0\n#define __FLT_EVAL_METHOD__ 0\n"
    "#define __extension__\n#define __has_attribute(x) 0\n#define __has_builtin(x) 0\n#define __has_feature(x) 0\n#define __has_extension(x) 0\n#define _Noreturn __attribute__((__noreturn__))\n#define __DATE__ \"??? ?? ????\"\n#define __TIME__ \"??:??:??\"\n";

static const rh_Header host_headers[] = {
    {"stddef.h", "#ifndef _STDDEF_H\n#ifndef __need_NULL\n#ifndef __need_size_t\n#ifndef __need_ptrdiff_t\n#ifndef __need_wchar_t\n#ifndef __need_wint_t\n#define _STDDEF_H\n#define __need_NULL\n#define __need_size_t\n#define __need_ptrdiff_t\n#define __need_wchar_t\n"
        "typedef struct { long long a; long double b; } max_align_t;\n#define offsetof(t, m) __builtin_offsetof(t, m)\n#endif\n#endif\n#endif\n#endif\n#endif\n#endif\n"
        "#ifdef __need_NULL\n#undef NULL\n#ifdef __cplusplus\n#define NULL __null\n#else\n#define NULL ((void *)0)\n#endif\n#undef __need_NULL\n#endif\n#ifdef __need_size_t\n#ifndef __size_t\n#define __size_t\ntypedef unsigned long size_t;\n#endif\n#undef __need_size_t\n#endif\n"
        "#ifdef __need_ptrdiff_t\n#ifndef __ptrdiff_t\n#define __ptrdiff_t\ntypedef long ptrdiff_t;\n#endif\n#undef __need_ptrdiff_t\n#endif\n#ifdef __need_wchar_t\n#if !defined __wchar_t && !defined __cplusplus\n#define __wchar_t\ntypedef int wchar_t;\n#endif\n#undef __need_wchar_t\n#endif\n"
        "#ifdef __need_wint_t\n#ifndef _WINT_T\n#define _WINT_T\ntypedef unsigned int wint_t;\n#endif\n#undef __need_wint_t\n#endif\n"},
    {"bits/floatn.h", "#ifndef _BITS_FLOATN_H\n#define _BITS_FLOATN_H\n#include <features.h>\n#define __HAVE_FLOAT128 0\n#define __HAVE_DISTINCT_FLOAT128 0\n#define __HAVE_FLOAT64X 1\n#define __HAVE_FLOAT64X_LONG_DOUBLE 1\n#include <bits/floatn-common.h>\n#endif\n"}, /* glibc: there is no __float128 */
    {"stdarg.h", "#ifndef __GNUC_VA_LIST\n#define __GNUC_VA_LIST\ntypedef __builtin_va_list __gnuc_va_list;\n#endif\n#ifndef __need___va_list\n#ifndef _STDARG_H\n#define _STDARG_H\ntypedef __gnuc_va_list va_list;\n#define _VA_LIST_DEFINED\n#define va_start(ap, last) __builtin_va_start(ap, last)\n#define va_arg(ap, t) __builtin_va_arg(ap, t)\n#define va_end(ap) __builtin_va_end(ap)\n#define va_copy(d, s) __builtin_va_copy(d, s)\n#endif\n#endif\n#undef __need___va_list\n"},
    {"stdbool.h", "#pragma once\n#ifndef __cplusplus\n#define bool _Bool\n#define true 1\n#define false 0\n#endif\n#define __bool_true_false_are_defined 1\n"},
    {"stdalign.h", "#pragma once\n#ifndef __cplusplus\n#define alignas _Alignas\n#define alignof _Alignof\n#endif\n#define __alignas_is_defined 1\n#define __alignof_is_defined 1\n"},
    {"stdnoreturn.h", "#pragma once\n#define noreturn _Noreturn\n"},
    {"iso646.h", "#pragma once\n#ifndef __cplusplus\n#define and &&\n#define and_eq &=\n#define bitand &\n#define bitor |\n#define compl ~\n#define not !\n#define not_eq !=\n#define or ||\n#define or_eq |=\n#define xor ^\n#define xor_eq ^=\n#endif\n"},
    {"float.h", "#pragma once\n#define FLT_ROUNDS 1\n#define FLT_EVAL_METHOD 0\n#define FLT_RADIX 2\n#define DECIMAL_DIG 21\n"
        "#define FLT_MANT_DIG 24\n#define FLT_DIG 6\n#define FLT_DECIMAL_DIG 9\n#define FLT_MIN_EXP (-125)\n#define FLT_MIN_10_EXP (-37)\n#define FLT_MAX_EXP 128\n#define FLT_MAX_10_EXP 38\n#define FLT_MAX 0x1.fffffep127f\n#define FLT_MIN 0x1p-126f\n#define FLT_EPSILON 0x1p-23f\n#define FLT_TRUE_MIN 0x1p-149f\n#define FLT_HAS_SUBNORM 1\n"
        "#define DBL_MANT_DIG 53\n#define DBL_DIG 15\n#define DBL_DECIMAL_DIG 17\n#define DBL_MIN_EXP (-1021)\n#define DBL_MIN_10_EXP (-307)\n#define DBL_MAX_EXP 1024\n#define DBL_MAX_10_EXP 308\n#define DBL_MAX 0x1.fffffffffffffp1023\n#define DBL_MIN 0x1p-1022\n#define DBL_EPSILON 0x1p-52\n#define DBL_TRUE_MIN 0x1p-1074\n#define DBL_HAS_SUBNORM 1\n"
        "#define LDBL_MANT_DIG 64\n#define LDBL_DIG 18\n#define LDBL_DECIMAL_DIG 21\n#define LDBL_MIN_EXP (-16381)\n#define LDBL_MIN_10_EXP (-4931)\n#define LDBL_MAX_EXP 16384\n#define LDBL_MAX_10_EXP 4932\n#define LDBL_MAX 0x1.fffffffffffffffep16383L\n#define LDBL_MIN 0x1p-16382L\n#define LDBL_EPSILON 0x1p-63L\n#define LDBL_TRUE_MIN 0x1p-16445L\n#define LDBL_HAS_SUBNORM 1\n"},
    {"stdatomic.h", "#pragma once\n#include <stddef.h>\n#include <stdint.h>\n#define ATOMIC_BOOL_LOCK_FREE 2\n#define ATOMIC_CHAR_LOCK_FREE 2\n#define ATOMIC_CHAR16_T_LOCK_FREE 2\n#define ATOMIC_CHAR32_T_LOCK_FREE 2\n#define ATOMIC_WCHAR_T_LOCK_FREE 2\n#define ATOMIC_SHORT_LOCK_FREE 2\n#define ATOMIC_INT_LOCK_FREE 2\n#define ATOMIC_LONG_LOCK_FREE 2\n#define ATOMIC_LLONG_LOCK_FREE 2\n#define ATOMIC_POINTER_LOCK_FREE 2\n"
        "typedef enum { memory_order_relaxed, memory_order_consume, memory_order_acquire, memory_order_release, memory_order_acq_rel, memory_order_seq_cst } memory_order;\ntypedef struct { unsigned char v; } atomic_flag;\n#define ATOMIC_FLAG_INIT {0}\n#define ATOMIC_VAR_INIT(x) (x)\n"
        "typedef _Atomic _Bool atomic_bool; typedef _Atomic char atomic_char; typedef _Atomic signed char atomic_schar; typedef _Atomic unsigned char atomic_uchar; typedef _Atomic short atomic_short; typedef _Atomic unsigned short atomic_ushort; typedef _Atomic int atomic_int; typedef _Atomic unsigned atomic_uint; typedef _Atomic long atomic_long; typedef _Atomic unsigned long atomic_ulong; typedef _Atomic long long atomic_llong; typedef _Atomic unsigned long long atomic_ullong;\n"
        "typedef _Atomic unsigned short atomic_char16_t; typedef _Atomic unsigned atomic_char32_t; typedef _Atomic int atomic_wchar_t; typedef _Atomic size_t atomic_size_t; typedef _Atomic ptrdiff_t atomic_ptrdiff_t; typedef _Atomic intptr_t atomic_intptr_t; typedef _Atomic uintptr_t atomic_uintptr_t; typedef _Atomic intmax_t atomic_intmax_t; typedef _Atomic uintmax_t atomic_uintmax_t;\n"
        "typedef _Atomic int_least8_t atomic_int_least8_t; typedef _Atomic uint_least8_t atomic_uint_least8_t; typedef _Atomic int_least16_t atomic_int_least16_t; typedef _Atomic uint_least16_t atomic_uint_least16_t; typedef _Atomic int_least32_t atomic_int_least32_t; typedef _Atomic uint_least32_t atomic_uint_least32_t; typedef _Atomic int_least64_t atomic_int_least64_t; typedef _Atomic uint_least64_t atomic_uint_least64_t;\n"
        "typedef _Atomic int_fast8_t atomic_int_fast8_t; typedef _Atomic uint_fast8_t atomic_uint_fast8_t; typedef _Atomic int_fast16_t atomic_int_fast16_t; typedef _Atomic uint_fast16_t atomic_uint_fast16_t; typedef _Atomic int_fast32_t atomic_int_fast32_t; typedef _Atomic uint_fast32_t atomic_uint_fast32_t; typedef _Atomic int_fast64_t atomic_int_fast64_t; typedef _Atomic uint_fast64_t atomic_uint_fast64_t;\n"
        "#define atomic_init(p, v) __atomic_store_n(p, v, 0)\n#define atomic_store_explicit(p, v, o) __atomic_store_n(p, v, o)\n#define atomic_store(p, v) __atomic_store_n(p, v, 5)\n#define atomic_load_explicit(p, o) __atomic_load_n(p, o)\n#define atomic_load(p) __atomic_load_n(p, 5)\n#define atomic_exchange_explicit(p, v, o) __atomic_exchange_n(p, v, o)\n#define atomic_exchange(p, v) __atomic_exchange_n(p, v, 5)\n"
        "#define atomic_compare_exchange_strong_explicit(p, e, d, s, f) __atomic_compare_exchange_n(p, e, d, 0, s, f)\n#define atomic_compare_exchange_strong(p, e, d) __atomic_compare_exchange_n(p, e, d, 0, 5, 5)\n#define atomic_compare_exchange_weak_explicit(p, e, d, s, f) __atomic_compare_exchange_n(p, e, d, 1, s, f)\n#define atomic_compare_exchange_weak(p, e, d) __atomic_compare_exchange_n(p, e, d, 1, 5, 5)\n"
        "#define atomic_fetch_add(p, v) __atomic_fetch_add(p, v, 5)\n#define atomic_fetch_add_explicit(p, v, o) __atomic_fetch_add(p, v, o)\n#define atomic_fetch_sub(p, v) __atomic_fetch_sub(p, v, 5)\n#define atomic_fetch_sub_explicit(p, v, o) __atomic_fetch_sub(p, v, o)\n#define atomic_fetch_or(p, v) __atomic_fetch_or(p, v, 5)\n#define atomic_fetch_or_explicit(p, v, o) __atomic_fetch_or(p, v, o)\n#define atomic_fetch_xor(p, v) __atomic_fetch_xor(p, v, 5)\n#define atomic_fetch_xor_explicit(p, v, o) __atomic_fetch_xor(p, v, o)\n#define atomic_fetch_and(p, v) __atomic_fetch_and(p, v, 5)\n#define atomic_fetch_and_explicit(p, v, o) __atomic_fetch_and(p, v, o)\n"
        "#define atomic_thread_fence(o) __atomic_thread_fence(o)\n#define atomic_signal_fence(o) __atomic_signal_fence(o)\n#define atomic_is_lock_free(p) __atomic_is_lock_free(sizeof(*(p)), 0)\n#define atomic_flag_test_and_set(p) __atomic_test_and_set(&(p)->v, 5)\n#define atomic_flag_test_and_set_explicit(p, o) __atomic_test_and_set(&(p)->v, o)\n#define atomic_flag_clear(p) __atomic_clear(&(p)->v, 5)\n#define atomic_flag_clear_explicit(p, o) __atomic_clear(&(p)->v, o)\n#define kill_dependency(x) (x)\n"},
    {"limits.h", "#define _GCC_LIMITS_H_\n#include_next <limits.h>\n#ifndef __RHEA_LIMITS\n#define __RHEA_LIMITS\n#define CHAR_BIT 8\n#define SCHAR_MIN (-128)\n#define SCHAR_MAX 127\n#define UCHAR_MAX 255\n#define CHAR_MIN (-128)\n#define CHAR_MAX 127\n#define SHRT_MIN (-32768)\n#define SHRT_MAX 32767\n#define USHRT_MAX 65535\n"
        "#define INT_MIN (-2147483647 - 1)\n#define INT_MAX 2147483647\n#define UINT_MAX 4294967295U\n#define LONG_MIN (-9223372036854775807L - 1L)\n#define LONG_MAX 9223372036854775807L\n#define ULONG_MAX 18446744073709551615UL\n#define LLONG_MIN (-9223372036854775807LL - 1LL)\n#define LLONG_MAX 9223372036854775807LL\n#define ULLONG_MAX 18446744073709551615ULL\n#endif\n"},
};

static void cc_hostwords(CC *C) {
    static const struct { const char *s; int k; } w[] = {{"void", K_void}, {"_Bool", K_bool}, {"char", K_char}, {"short", K_short}, {"int", K_int}, {"long", K_long}, {"float", K_float}, {"double", K_double},
        {"signed", K_signed}, {"__signed", K_signed}, {"__signed__", K_signed}, {"unsigned", K_unsigned}, {"struct", K_struct}, {"union", K_union}, {"enum", K_enum}, {"typedef", K_typedef}, {"extern", K_extern}, {"static", K_static},
        {"auto", K_auto}, {"register", K_register}, {"inline", K_inline}, {"__inline", K_inline}, {"__inline__", K_inline}, {"const", K_const}, {"__const", K_const}, {"__const__", K_const}, {"volatile", K_volatile}, {"__volatile", K_volatile}, {"__volatile__", K_volatile},
        {"restrict", K_restrict}, {"__restrict", K_restrict}, {"__restrict__", K_restrict}, {"_Thread_local", K_thread_local}, {"__thread", K_thread_local}, {"typeof", K_typeof}, {"__typeof", K_typeof}, {"__typeof__", K_typeof}, {"_Alignas", K_alignas},
        {"__attribute__", K_attribute}, {"__attribute", K_attribute}, {"if", K_if}, {"else", K_else}, {"while", K_while}, {"do", K_do}, {"for", K_for}, {"switch", K_switch}, {"case", K_case}, {"default", K_default}, {"break", K_break}, {"continue", K_continue},
        {"goto", K_goto}, {"return", K_return}, {"sizeof", K_sizeof}, {"_Alignof", K_alignof}, {"__alignof__", K_alignof}, {"__alignof", K_alignof}, {"_Static_assert", K_static_assert}, {"_Generic", K_generic}, {"asm", K_asm}, {"__asm", K_asm}, {"__asm__", K_asm}, {"_Atomic", K_atomic}, {"__int128", K_int128}, {"_Complex", K_complex}, {"__complex__", K_complex}, {"__complex", K_complex}, {"__real__", K_real}, {"__real", K_real}, {"__imag__", K_imag}, {"__imag", K_imag}, {"__label__", K_label}, {"__auto_type", K_auto_type}};
    size_t i;
    for (i = 0; i < sizeof w / sizeof *w; i++) cc_id(C, w[i].s)->kw = w[i].k;
}

/* ---- the file ---- */

enum { OS_TEXT = 1, OS_RODATA, OS_RELRO, OS_DATA, OS_BSS, OS_TDATA, OS_TBSS, OS_RELATEXT, OS_RELARELRO, OS_RELADATA, OS_RELATDATA, OS_SYM, OS_STR, OS_SHSTR, OS_STACK, OS_COUNT };

static void ob_scan(CC *C) { /* what the data in use refers to is used too */
    int i, j, again;
    do for (again = 0, i = 0; i < C->nglob; i++) if (C->glob[i].used && !C->glob[i].out && C->glob[i].def) {
        C->glob[i].out = again = 1;
        for (j = 0; j < C->glob[i].nrel; j++) { Global *g = &C->glob[C->glob[i].rel[j].global]; if (g->isfunc && g->fn) g_use(C, g->fn); else g->used = 1; }
    } while (again);
}

static char *ob_write(CC *C, HObj *o, size_t *size) {
    static const struct { const char *name; int type, flags, link, info, entsize; } desc[OS_COUNT] = {{"", 0, 0, 0, 0, 0},
        {".text", SHT_PROGBITS_, SHF_A | SHF_X, 0, 0, 0}, {".rodata", SHT_PROGBITS_, SHF_A, 0, 0, 0}, {".data.rel.ro", SHT_PROGBITS_, SHF_A | SHF_W, 0, 0, 0}, {".data", SHT_PROGBITS_, SHF_A | SHF_W, 0, 0, 0}, {".bss", SHT_NOBITS_, SHF_A | SHF_W, 0, 0, 0},
        {".tdata", SHT_PROGBITS_, SHF_A | SHF_W | SHF_TLS_, 0, 0, 0}, {".tbss", SHT_NOBITS_, SHF_A | SHF_W | SHF_TLS_, 0, 0, 0}, {".rela.text", SHT_RELA_, 0, OS_SYM, OS_TEXT, 24}, {".rela.data.rel.ro", SHT_RELA_, 0, OS_SYM, OS_RELRO, 24}, {".rela.data", SHT_RELA_, 0, OS_SYM, OS_DATA, 24}, {".rela.tdata", SHT_RELA_, 0, OS_SYM, OS_TDATA, 24},
        {".symtab", SHT_SYMTAB_, 0, OS_STR, 0, 24}, {".strtab", SHT_STRTAB_, 0, 0, 0, 0}, {".shstrtab", SHT_STRTAB_, 0, 0, 0, 0}, {".note.GNU-stack", SHT_PROGBITS_, 0, 0, 0, 0}};
    enum { MOST = OS_COUNT + 2 * 64 }; /* with those named by the program: each has one for its relocations after it */
    static const struct { const char *name; int type; } arrays[] = {{".init_array", SHT_INIT_ARRAY_}, {".fini_array", SHT_FINI_ARRAY_}};
    const char *names[64];
    int count = OS_COUNT;
    Buf s[MOST], out = {0};
    int64_t bss[OS_COUNT] = {0};
    int align[MOST], i, j, pass, nsym = 0, first = 0, sec;
    EHdr h;
    EShdr sh[MOST];
    memset(s, 0, sizeof s);
    memset(sh, 0, sizeof sh);
    for (i = OS_COUNT; i < MOST; i++) align[i] = (i - OS_COUNT) % 2 ? 8 : 1;
    for (i = 0; i < OS_COUNT; i++) align[i] = desc[i].type == SHT_RELA_ || i == OS_SYM ? 8 : 1;
    align[OS_TEXT] = 16;
    s[OS_TEXT] = o->text;
    for (i = 0; i < C->nglob; i++) { /* the data */
        Global *g = &C->glob[i];
        int zero = 1;
        if (!g->used || !g->def || g->isfunc) continue;
        for (j = 0; j < g->size && zero; j++) zero = !g->data[j];
        if (g->nrel) zero = 0;
        sec = g->tls ? zero ? OS_TBSS : OS_TDATA : g->isstr || (g->readonly && !g->nrel) ? OS_RODATA : g->readonly ? OS_RELRO : zero ? OS_BSS : OS_DATA;
        g->out = sec;
        if (g->section && !g->tls) {
            for (j = OS_COUNT; j < count && strcmp(names[(j - OS_COUNT) / 2], g->section); j += 2) {}
            if (j == count) { if (count == MOST) cc_error(C, NULL, "too many sections"); names[(j - OS_COUNT) / 2] = g->section; count += 2; }
            g->out = sec = j;
        }
        for (j = 0; j < g->nrel; j++) if (g->rel[j].minus) { /* known now: both are in the code */
            Reloc *r = &g->rel[j];
            int64_t d = C->glob[r->global].at - C->glob[r->minus - 1].at + r->add;
            memcpy(g->data + r->off, &d, (size_t)r->size);
            g->rel[j--] = g->rel[--g->nrel];
        }
        if (g->align > align[sec]) align[sec] = g->align;
        if (sec < OS_COUNT && desc[sec].type == SHT_NOBITS_) { g->at = bss[sec] = ALIGN(bss[sec], g->align); bss[sec] += g->size; continue; }
        while (s[sec].n % (size_t)g->align) buf_put(&s[sec], "", 1);
        g->at = (int64_t)s[sec].n;
        buf_put(&s[sec], g->data, (size_t)g->size);
    }
    for (i = 0; i < C->nglob; i++) if (C->glob[i].used && C->glob[i].fn && C->glob[i].fn->alias) { /* other names of something */
        Global *g = &C->glob[i];
        for (j = 0; j < C->nglob; j++) if (j != i && C->glob[j].def && C->glob[j].fn && C->glob[j].name && !strcmp(C->glob[j].name, g->fn->alias)) break;
        if (j == C->nglob) cc_error(C, g->fn->tok, "'%s' is not defined, which '%s' is an alias of", g->fn->alias, g->name);
        g->def = 1; g->isfunc = C->glob[j].isfunc; g->out = C->glob[j].out; g->at = C->glob[j].at; g->size = C->glob[j].size;
    }
    buf_put(&s[OS_STR], "", 1);
    { /* symbols: none, one for each section, local ones, then those that others see */
        ESym y;
        memset(&y, 0, sizeof y);
        buf_put(&s[OS_SYM], (const char *)&y, sizeof y);
        for (i = 1; i <= OS_TBSS; i++) { y.info = STT_SECTION_; y.shndx = (uint16_t)i; buf_put(&s[OS_SYM], (const char *)&y, sizeof y); }
        for (; i <= OS_TBSS + (count - OS_COUNT) / 2; i++) { y.shndx = (uint16_t)(OS_COUNT + (i - OS_TBSS - 1) * 2); buf_put(&s[OS_SYM], (const char *)&y, sizeof y); }
        nsym = i;
#define SECSYM(o) ((o) < OS_COUNT ? (o) : OS_TBSS + 1 + ((o) - OS_COUNT) / 2)
        for (pass = 0; pass < 2; pass++) {
            if (pass) first = nsym;
            for (i = 0; i < C->nglob; i++) {
                Global *g = &C->glob[i];
                Sym *v = g->fn;
                int local;
                if (!g->used || !v) continue;
                local = g->def && (g->isfunc ? (v->isstatic || !v->external) && !(v->alias && !v->isstatic) : v->isstatic);
                if (local == pass) continue;
                if (v->prelude && !g->def) { /* __builtin_abort and abort */
                    for (j = 0; j < C->nglob; j++) if (C->glob[j].used && C->glob[j].fn && !C->glob[j].fn->prelude && !strcmp(C->glob[j].name, g->name) && !(C->glob[j].def && C->glob[j].fn->isstatic)) break;
                    if (j < C->nglob) { g->sym = -1 - j; continue; }
                }
                memset(&y, 0, sizeof y);
                y.name = (uint32_t)s[OS_STR].n;
                buf_put(&s[OS_STR], g->name, strlen(g->name) + 1);
                y.info = (uint8_t)((local ? STB_LOCAL_ : v->weak && (g->def || !v->cxd || ((Decl *)v->cxd)->weak) ? STB_WEAK_ : STB_GLOBAL_) << 4 | (g->isfunc ? g->def ? STT_FUNC_ : STT_NOTYPE_ : v->istls ? STT_TLS_ : g->def ? STT_OBJECT_ : STT_NOTYPE_));
                y.other = v->hidden ? 2 : 0;
                if (g->def) { y.shndx = (uint16_t)(g->isfunc ? OS_TEXT : g->out); y.value = (uint64_t)g->at; y.size = (uint64_t)g->size; }
                buf_put(&s[OS_SYM], (const char *)&y, sizeof y);
                g->sym = nsym++;
            }
        }
    }
    for (i = 0; i < C->nglob; i++) if (C->glob[i].sym < 0) C->glob[i].sym = C->glob[-1 - C->glob[i].sym].sym;
    for (pass = 0; pass < 2; pass++) { /* relocations: in the code, then in the data */
        for (i = 0; i < (pass ? C->nglob : o->nrel); i++) {
            Global *w = pass ? &C->glob[i] : NULL;
            if (pass && (!w->used || !w->def || w->isfunc)) continue;
            for (j = 0; j < (pass ? w->nrel : 1); j++) {
                Global *g = &C->glob[pass ? w->rel[j].global : o->rel[i].glob];
                ERela r;
                int pc = pass ? w->rel[j].pc : 0, own = g->def && (h_local(C, g) || pc >= 3) && !(g->fn && g->fn->istls), type = pass ? pc == 4 ? R_32 : !pc || pc == 5 ? R_64 : R_PC32 : o->rel[i].type;
                r.offset = (uint64_t)(pass ? w->at + w->rel[j].off : o->rel[i].off);
                r.add = pass ? w->rel[j].add : o->rel[i].add;
                if (pc == 2) { int32_t d = (int32_t)(w->at + w->rel[j].off - g->at); memcpy(s[w->out].p + w->at + w->rel[j].off, &d, 4); continue; }
                if (own) r.add += g->at;
                if (own && type == R_PLT32) type = R_PC32;
                r.info = (uint64_t)(own ? g->isfunc ? OS_TEXT : SECSYM(g->out) : g->sym) << 32 | (uint32_t)type;
                buf_put(&s[!pass ? OS_RELATEXT : w->out >= OS_COUNT ? w->out + 1 : w->out == OS_RELRO ? OS_RELARELRO : w->out == OS_TDATA ? OS_RELATDATA : OS_RELADATA], (const char *)&r, sizeof r);
            }
        }
    }
    memset(&h, 0, sizeof h);
    buf_put(&out, (const char *)&h, sizeof h);
    for (i = 1; i < OS_COUNT; i++) {
        sh[i].name = (uint32_t)s[OS_SHSTR].n + (i == 1);
        if (i == 1) buf_put(&s[OS_SHSTR], "", 1);
        buf_put(&s[OS_SHSTR], desc[i].name, strlen(desc[i].name) + 1);
    }
    for (i = OS_COUNT; i < count; i++) {
        const char *n = names[(i - OS_COUNT) / 2];
        sh[i].name = (uint32_t)s[OS_SHSTR].n;
        if ((i - OS_COUNT) % 2) buf_put(&s[OS_SHSTR], ".rela", 5);
        buf_put(&s[OS_SHSTR], n, strlen(n) + 1);
    }
    for (i = 1; i < count; i++) {
        while (out.n % (size_t)(align[i] > 16 ? align[i] : 16)) buf_put(&out, "", 1);
        if (i >= OS_COUNT) {
            int rel = (i - OS_COUNT) % 2;
            sh[i].type = rel ? SHT_RELA_ : SHT_PROGBITS_;
            if (!rel) for (j = 0; j < 2; j++) if (!strcmp(names[(i - OS_COUNT) / 2], arrays[j].name)) sh[i].type = (uint32_t)arrays[j].type;
            sh[i].flags = rel || !strncmp(names[(i - OS_COUNT) / 2], ".debug_", 7) ? 0 : !strcmp(names[(i - OS_COUNT) / 2], ".eh_frame") || !strcmp(names[(i - OS_COUNT) / 2], ".gcc_except_table") ? SHF_A : SHF_A | SHF_W; sh[i].link = rel ? OS_SYM : 0; sh[i].info = (uint32_t)(rel ? i - 1 : 0);
            sh[i].align = (uint64_t)align[i]; sh[i].entsize = rel ? 24 : 0; sh[i].offset = out.n; sh[i].size = s[i].n;
            if (s[i].n) buf_put(&out, s[i].p, s[i].n);
            free(s[i].p);
            continue;
        }
        sh[i].type = (uint32_t)desc[i].type; sh[i].flags = (uint64_t)desc[i].flags; sh[i].link = (uint32_t)desc[i].link; sh[i].info = (uint32_t)(i == OS_SYM ? first : desc[i].info);
        sh[i].align = (uint64_t)align[i]; sh[i].entsize = (uint64_t)desc[i].entsize; sh[i].offset = out.n;
        sh[i].size = desc[i].type == SHT_NOBITS_ ? (uint64_t)bss[i] : s[i].n;
        if (s[i].n) buf_put(&out, s[i].p, s[i].n);
        if (i != OS_TEXT) free(s[i].p);
    }
    while (out.n % 16) buf_put(&out, "", 1);
    memcpy(h.ident, "\177ELF\2\1\1", 7);
    h.type = E_REL; h.machine = E_X64; h.version = 1; h.shoff = out.n; h.ehsize = sizeof h; h.shentsize = sizeof *sh; h.shnum = (uint16_t)count; h.shstrndx = OS_SHSTR;
    memcpy(out.p, &h, sizeof h);
    buf_put(&out, (const char *)sh, (size_t)count * sizeof *sh);
    *size = out.n;
    return out.p;
}

char *rh_compile_host(const rh_HostOptions *h, size_t *n, char **deps, char **log) {
    rh_Options o;
    CC *C;
    HObj obj;
    char *volatile res = NULL;
    File *f;
    Buf list = {0};
    memset(&o, 0, sizeof o);
    memset(&obj, 0, sizeof obj);
    o.target = RH_HOST;
    o.headers = host_headers;
    o.nheaders = (int)(sizeof host_headers / sizeof *host_headers);
    o.noopt = h->noopt;
    C = cc_new(&o);
    C->nowarn = h->nowarn;
    C->werror = h->werror;
    if (h->debug) { C->debug = h->debug; C->dwarf = cc_alloc(C, sizeof *C->dwarf); }
    if (!setjmp(C->err)) {
        static const char *const special[] = {"__LINE__", "__FILE__", "__COUNTER__", "_Pragma"};
        int i;
        for (i = 0; i < h->ndirs; i++) { GROW(C->ipath, C->nipath, C->cipath); C->ipath[C->nipath++] = h->dirs[i]; }
        for (i = 0; i < 4; i++) { Macro *m = NEW(C, Macro); m->special = i + 1; m->nparam = -1; cc_id(C, special[i])->mac = m; }
        C->inprelude = 1;
        cc_begin(C, "<built-in>", host_defs);
        cc_drain(C);
        if (h->cxx) { cc_begin(C, "<built-in>", cx_defs(C)); cc_drain(C); }
        cc_begin(C, "<options>", h->defs ? h->defs : "");
        cc_drain(C);
        cc_begin(C, "<built-in>", (const char *)host_lib_c);
        if (!h->preprocess) cc_parse(C); else cc_drain(C);
        C->inprelude = 0;
        C->cxsrc = h->cxx;
        cc_begin(C, h->file, h->text);
        if (h->preprocess) res = cc_text(C, n);
        else {
            Sym *s;
            int64_t done = 0;
            if (h->cxx) cx_program(C); else cc_parse(C);
            ph_finish(C);
            for (i = 0; i < 2; i++) for (s = i ? C->externs : C->funcs; s; s = s->next) {
                Sym *q;
                int j;
                if (s->alias) {
                    for (j = 0; j < 2; j++) for (q = j ? C->externs : C->funcs; q; q = q->next) if (q != s && !strcmp(q->asmname ? q->asmname : q->name->s, s->alias)) { if (q->kind == SY_FUNC) g_use(C, q); else { ph_global(C, q); C->glob[q->global - 1].used = 1; } }
                    ph_global(C, s);
                    C->glob[s->global - 1].used = 1;
                    C->glob[s->global - 1].def = 1;
                }
                for (j = 0; j < 2; j++) if (j ? s->end : s->start) { /* called before main, or at the end */
                    int g = glob_new(C, 8, 8);
                    Val v;
                    memset(&v, 0, sizeof v);
                    if (!s->body) continue;
                    g_use(C, s);
                    v.kind = PTR; v.global = s->global;
                    gl_store(C, g, 0, &v);
                    C->glob[g - 1].section = j ? ".fini_array" : ".init_array";
                    C->glob[g - 1].def = C->glob[g - 1].used = 1;
                }
            }
            for (s = C->funcs; s; s = s->next) if (s->body && s->external && !s->isstatic && s->weak != 2) g_use(C, s);
            for (s = C->externs; s; s = s->next) if (s->defined && !s->isstatic && !(C->cx && s->weak && !(s->cxd && ((Decl *)s->cxd)->weak))) { int g = ph_global(C, s) - 1; C->glob[g].used = 1; }
            for (;;) {
                Func *q;
                int g;
                int64_t at;
                ob_scan(C);
                if (done == C->ntodo) break;
                s = C->todo[done++];
                if (s->fwd) { /* a thunk */
                    g_use(C, s->fwd);
                    g = s->global - 1;
                    C->glob[g].at = h_thunk(C, s, &obj);
                    C->glob[g].def = 1;
                    C->glob[g].size = (int64_t)obj.text.n - C->glob[g].at;
                    continue;
                }
                q = g_function(C, s);
                op_function(C, q);
                at = h_function(C, q, &obj);
                g = s->global - 1;
                C->glob[g].def = 1;
                C->glob[g].at = at;
                C->glob[g].size = (int64_t)obj.text.n - at;
                free(q->ins); free(q->reg); free(q->slot); free(q->call);
                q->ins = NULL; q->reg = NULL; q->slot = NULL; q->call = NULL;
            }
            if (C->debug) dw_write(C, h->file, h->dir, (int64_t)obj.text.n);
            res = ob_write(C, &obj, n);
        }
    }
    for (f = C->files; f; f = f->next) if (f->name[0] != '<' && f->fromdisk) { buf_put(&list, f->name, strlen(f->name)); buf_put(&list, "\n", 1); }
    if (deps) { buf_put(&list, "", 1); *deps = list.p; } else free(list.p);
    if (log) *log = cc_takelog(C);
    dw_free(C);
    free(obj.text.p); free(obj.rel);
    cc_delete(C);
    return res;
}
