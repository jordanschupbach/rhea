/* A C source file to an ELF object file. */
#include "elf.h"

static const char host_defs[] =
    "#define __STDC__ 1\n#define __STDC_HOSTED__ 1\n#define __STDC_VERSION__ 201112L\n#define __STDC_NO_ATOMICS__ 1\n#define __STDC_NO_COMPLEX__ 1\n#define __STDC_NO_VLA__ 1\n"
    "#define __GNUC__ 4\n#define __GNUC_MINOR__ 1\n#define __GNUC_PATCHLEVEL__ 1\n#define __GNUC_STDC_INLINE__ 1\n#define __VERSION__ \"rhea 0.1.0\"\n#define __RHEA__ 1\n#define __NO_MATH_ERRNO__ 1\n"
    "#define __x86_64__ 1\n#define __x86_64 1\n#define __amd64__ 1\n#define __amd64 1\n#define __linux__ 1\n#define __linux 1\n#define linux 1\n#define __unix__ 1\n#define __unix 1\n#define unix 1\n#define __gnu_linux__ 1\n#define __ELF__ 1\n"
    "#define __LP64__ 1\n#define _LP64 1\n#define __CHAR_BIT__ 8\n#define __SIZEOF_SHORT__ 2\n#define __SIZEOF_INT__ 4\n#define __SIZEOF_LONG__ 8\n#define __SIZEOF_LONG_LONG__ 8\n#define __SIZEOF_POINTER__ 8\n#define __SIZEOF_SIZE_T__ 8\n#define __SIZEOF_PTRDIFF_T__ 8\n#define __SIZEOF_WCHAR_T__ 4\n#define __SIZEOF_WINT_T__ 4\n#define __SIZEOF_FLOAT__ 4\n#define __SIZEOF_DOUBLE__ 8\n#define __SIZEOF_LONG_DOUBLE__ 16\n"
    "#define __ORDER_LITTLE_ENDIAN__ 1234\n#define __ORDER_BIG_ENDIAN__ 4321\n#define __ORDER_PDP_ENDIAN__ 3412\n#define __BYTE_ORDER__ 1234\n#define __FLOAT_WORD_ORDER__ 1234\n#define __BIGGEST_ALIGNMENT__ 16\n"
    "#define __SIZE_TYPE__ unsigned long\n#define __PTRDIFF_TYPE__ long\n#define __WCHAR_TYPE__ int\n#define __WINT_TYPE__ unsigned int\n#define __INTPTR_TYPE__ long\n#define __UINTPTR_TYPE__ unsigned long\n#define __INTMAX_TYPE__ long\n#define __UINTMAX_TYPE__ unsigned long\n"
    "#define __SCHAR_MAX__ 127\n#define __SHRT_MAX__ 32767\n#define __INT_MAX__ 2147483647\n#define __LONG_MAX__ 9223372036854775807L\n#define __LONG_LONG_MAX__ 9223372036854775807LL\n#define __WCHAR_MAX__ 2147483647\n#define __WCHAR_MIN__ (-2147483647 - 1)\n#define __USER_LABEL_PREFIX__\n#define __REGISTER_PREFIX__\n"
    "#define __PIC__ 2\n#define __pic__ 2\n#define __OPTIMIZE__ 1\n#define __NO_INLINE__ 1\n#define __FINITE_MATH_ONLY__ 0\n#define __FLT_EVAL_METHOD__ 0\n"
    "#define __extension__\n#define _Noreturn __attribute__((__noreturn__))\n#define __DATE__ \"??? ?? ????\"\n#define __TIME__ \"??:??:??\"\n";

static const rh_Header host_headers[] = {
    {"stddef.h", "#ifndef _STDDEF_H\n#ifndef __need_NULL\n#ifndef __need_size_t\n#ifndef __need_ptrdiff_t\n#ifndef __need_wchar_t\n#ifndef __need_wint_t\n#define _STDDEF_H\n#define __need_NULL\n#define __need_size_t\n#define __need_ptrdiff_t\n#define __need_wchar_t\n"
        "typedef struct { long long a; long double b; } max_align_t;\n#define offsetof(t, m) __builtin_offsetof(t, m)\n#endif\n#endif\n#endif\n#endif\n#endif\n#endif\n"
        "#ifdef __need_NULL\n#undef NULL\n#define NULL ((void *)0)\n#undef __need_NULL\n#endif\n#ifdef __need_size_t\n#ifndef __size_t\n#define __size_t\ntypedef unsigned long size_t;\n#endif\n#undef __need_size_t\n#endif\n"
        "#ifdef __need_ptrdiff_t\n#ifndef __ptrdiff_t\n#define __ptrdiff_t\ntypedef long ptrdiff_t;\n#endif\n#undef __need_ptrdiff_t\n#endif\n#ifdef __need_wchar_t\n#ifndef __wchar_t\n#define __wchar_t\ntypedef int wchar_t;\n#endif\n#undef __need_wchar_t\n#endif\n"
        "#ifdef __need_wint_t\n#ifndef _WINT_T\n#define _WINT_T\ntypedef unsigned int wint_t;\n#endif\n#undef __need_wint_t\n#endif\n"},
    {"stdarg.h", "#ifndef __GNUC_VA_LIST\n#define __GNUC_VA_LIST\ntypedef __builtin_va_list __gnuc_va_list;\n#endif\n#ifndef __need___va_list\n#ifndef _STDARG_H\n#define _STDARG_H\ntypedef __gnuc_va_list va_list;\n#define _VA_LIST_DEFINED\n#define va_start(ap, last) __builtin_va_start(ap, last)\n#define va_arg(ap, t) __builtin_va_arg(ap, t)\n#define va_end(ap) __builtin_va_end(ap)\n#define va_copy(d, s) __builtin_va_copy(d, s)\n#endif\n#endif\n#undef __need___va_list\n"},
    {"stdbool.h", "#pragma once\n#define bool _Bool\n#define true 1\n#define false 0\n#define __bool_true_false_are_defined 1\n"},
    {"stdalign.h", "#pragma once\n#define alignas _Alignas\n#define alignof _Alignof\n#define __alignas_is_defined 1\n#define __alignof_is_defined 1\n"},
    {"stdnoreturn.h", "#pragma once\n#define noreturn _Noreturn\n"},
    {"iso646.h", "#pragma once\n#define and &&\n#define and_eq &=\n#define bitand &\n#define bitor |\n#define compl ~\n#define not !\n#define not_eq !=\n#define or ||\n#define or_eq |=\n#define xor ^\n#define xor_eq ^=\n"},
    {"float.h", "#pragma once\n#define FLT_ROUNDS 1\n#define FLT_EVAL_METHOD 0\n#define FLT_RADIX 2\n#define DECIMAL_DIG 21\n"
        "#define FLT_MANT_DIG 24\n#define FLT_DIG 6\n#define FLT_DECIMAL_DIG 9\n#define FLT_MIN_EXP (-125)\n#define FLT_MIN_10_EXP (-37)\n#define FLT_MAX_EXP 128\n#define FLT_MAX_10_EXP 38\n#define FLT_MAX 0x1.fffffep127f\n#define FLT_MIN 0x1p-126f\n#define FLT_EPSILON 0x1p-23f\n#define FLT_TRUE_MIN 0x1p-149f\n#define FLT_HAS_SUBNORM 1\n"
        "#define DBL_MANT_DIG 53\n#define DBL_DIG 15\n#define DBL_DECIMAL_DIG 17\n#define DBL_MIN_EXP (-1021)\n#define DBL_MIN_10_EXP (-307)\n#define DBL_MAX_EXP 1024\n#define DBL_MAX_10_EXP 308\n#define DBL_MAX 0x1.fffffffffffffp1023\n#define DBL_MIN 0x1p-1022\n#define DBL_EPSILON 0x1p-52\n#define DBL_TRUE_MIN 0x1p-1074\n#define DBL_HAS_SUBNORM 1\n"
        "#define LDBL_MANT_DIG 64\n#define LDBL_DIG 18\n#define LDBL_DECIMAL_DIG 21\n#define LDBL_MIN_EXP (-16381)\n#define LDBL_MIN_10_EXP (-4931)\n#define LDBL_MAX_EXP 16384\n#define LDBL_MAX_10_EXP 4932\n"},
    {"limits.h", "#define _GCC_LIMITS_H_\n#include_next <limits.h>\n#ifndef __RHEA_LIMITS\n#define __RHEA_LIMITS\n#define CHAR_BIT 8\n#define SCHAR_MIN (-128)\n#define SCHAR_MAX 127\n#define UCHAR_MAX 255\n#define CHAR_MIN (-128)\n#define CHAR_MAX 127\n#define SHRT_MIN (-32768)\n#define SHRT_MAX 32767\n#define USHRT_MAX 65535\n"
        "#define INT_MIN (-2147483647 - 1)\n#define INT_MAX 2147483647\n#define UINT_MAX 4294967295U\n#define LONG_MIN (-9223372036854775807L - 1L)\n#define LONG_MAX 9223372036854775807L\n#define ULONG_MAX 18446744073709551615UL\n#define LLONG_MIN (-9223372036854775807LL - 1LL)\n#define LLONG_MAX 9223372036854775807LL\n#define ULLONG_MAX 18446744073709551615ULL\n#endif\n"},
};

static void cc_hostwords(CC *C) {
    static const struct { const char *s; int k; } w[] = {{"void", K_void}, {"_Bool", K_bool}, {"char", K_char}, {"short", K_short}, {"int", K_int}, {"long", K_long}, {"float", K_float}, {"double", K_double},
        {"signed", K_signed}, {"__signed", K_signed}, {"__signed__", K_signed}, {"unsigned", K_unsigned}, {"struct", K_struct}, {"union", K_union}, {"enum", K_enum}, {"typedef", K_typedef}, {"extern", K_extern}, {"static", K_static},
        {"auto", K_auto}, {"register", K_register}, {"inline", K_inline}, {"__inline", K_inline}, {"__inline__", K_inline}, {"const", K_const}, {"__const", K_const}, {"__const__", K_const}, {"volatile", K_volatile}, {"__volatile", K_volatile}, {"__volatile__", K_volatile},
        {"restrict", K_restrict}, {"__restrict", K_restrict}, {"__restrict__", K_restrict}, {"_Thread_local", K_thread_local}, {"__thread", K_thread_local}, {"typeof", K_typeof}, {"__typeof", K_typeof}, {"__typeof__", K_typeof}, {"_Alignas", K_alignas},
        {"__attribute__", K_attribute}, {"__attribute", K_attribute}, {"if", K_if}, {"else", K_else}, {"while", K_while}, {"do", K_do}, {"for", K_for}, {"switch", K_switch}, {"case", K_case}, {"default", K_default}, {"break", K_break}, {"continue", K_continue},
        {"goto", K_goto}, {"return", K_return}, {"sizeof", K_sizeof}, {"_Alignof", K_alignof}, {"__alignof__", K_alignof}, {"__alignof", K_alignof}, {"_Static_assert", K_static_assert}, {"_Generic", K_generic}, {"asm", K_asm}, {"__asm", K_asm}, {"__asm__", K_asm}};
    size_t i;
    for (i = 0; i < sizeof w / sizeof *w; i++) cc_id(C, w[i].s)->kw = w[i].k;
}

/* ---- the file ---- */

enum { OS_TEXT = 1, OS_RODATA, OS_RELRO, OS_DATA, OS_BSS, OS_TDATA, OS_TBSS, OS_RELATEXT, OS_RELARELRO, OS_RELADATA, OS_SYM, OS_STR, OS_SHSTR, OS_STACK, OS_COUNT };

static void ob_scan(CC *C) { /* what the data in use refers to is used too */
    int i, j, again;
    do for (again = 0, i = 0; i < C->nglob; i++) if (C->glob[i].used && !C->glob[i].out && C->glob[i].def) {
        C->glob[i].out = again = 1;
        for (j = 0; j < C->glob[i].nrel; j++) { Global *g = &C->glob[C->glob[i].rel[j].global]; if (g->isfunc) g_use(C, g->fn); else g->used = 1; }
    } while (again);
}

static char *ob_write(CC *C, HObj *o, size_t *size) {
    static const struct { const char *name; int type, flags, link, info, entsize; } desc[OS_COUNT] = {{"", 0, 0, 0, 0, 0},
        {".text", SHT_PROGBITS_, SHF_A | SHF_X, 0, 0, 0}, {".rodata", SHT_PROGBITS_, SHF_A, 0, 0, 0}, {".data.rel.ro", SHT_PROGBITS_, SHF_A | SHF_W, 0, 0, 0}, {".data", SHT_PROGBITS_, SHF_A | SHF_W, 0, 0, 0}, {".bss", SHT_NOBITS_, SHF_A | SHF_W, 0, 0, 0},
        {".tdata", SHT_PROGBITS_, SHF_A | SHF_W | SHF_TLS_, 0, 0, 0}, {".tbss", SHT_NOBITS_, SHF_A | SHF_W | SHF_TLS_, 0, 0, 0}, {".rela.text", SHT_RELA_, 0, OS_SYM, OS_TEXT, 24}, {".rela.data.rel.ro", SHT_RELA_, 0, OS_SYM, OS_RELRO, 24}, {".rela.data", SHT_RELA_, 0, OS_SYM, OS_DATA, 24},
        {".symtab", SHT_SYMTAB_, 0, OS_STR, 0, 24}, {".strtab", SHT_STRTAB_, 0, 0, 0, 0}, {".shstrtab", SHT_STRTAB_, 0, 0, 0, 0}, {".note.GNU-stack", SHT_PROGBITS_, 0, 0, 0, 0}};
    Buf s[OS_COUNT], out = {0};
    int64_t bss[OS_COUNT] = {0};
    int align[OS_COUNT], i, j, pass, nsym = 0, first = 0, sec;
    EHdr h;
    EShdr sh[OS_COUNT];
    memset(s, 0, sizeof s);
    memset(sh, 0, sizeof sh);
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
        if (sec == OS_TDATA && g->nrel) cc_error(C, g->fn->tok, "a thread-local variable cannot be initialized with an address");
        g->out = sec;
        if (g->align > align[sec]) align[sec] = g->align;
        if (desc[sec].type == SHT_NOBITS_) { g->at = bss[sec] = ALIGN(bss[sec], g->align); bss[sec] += g->size; continue; }
        while (s[sec].n % (size_t)g->align) buf_put(&s[sec], "", 1);
        g->at = (int64_t)s[sec].n;
        buf_put(&s[sec], g->data, (size_t)g->size);
    }
    buf_put(&s[OS_STR], "", 1);
    { /* symbols: none, one for each section, local ones, then those that others see */
        ESym y;
        memset(&y, 0, sizeof y);
        buf_put(&s[OS_SYM], (const char *)&y, sizeof y);
        for (i = 1; i <= OS_TBSS; i++) { y.info = STT_SECTION_; y.shndx = (uint16_t)i; buf_put(&s[OS_SYM], (const char *)&y, sizeof y); }
        nsym = OS_TBSS + 1;
        for (pass = 0; pass < 2; pass++) {
            if (pass) first = nsym;
            for (i = 0; i < C->nglob; i++) {
                Global *g = &C->glob[i];
                Sym *v = g->fn;
                int local;
                if (!g->used || !v) continue;
                local = g->def && (g->isfunc ? v->isstatic || !v->external : v->isstatic);
                if (local == pass) continue;
                memset(&y, 0, sizeof y);
                y.name = (uint32_t)s[OS_STR].n;
                buf_put(&s[OS_STR], g->name, strlen(g->name) + 1);
                y.info = (uint8_t)((local ? STB_LOCAL_ : v->weak ? STB_WEAK_ : STB_GLOBAL_) << 4 | (g->isfunc ? g->def ? STT_FUNC_ : STT_NOTYPE_ : v->istls ? STT_TLS_ : g->def ? STT_OBJECT_ : STT_NOTYPE_));
                y.other = v->hidden ? 2 : 0;
                if (g->def) { y.shndx = (uint16_t)(g->isfunc ? OS_TEXT : g->out); y.value = (uint64_t)g->at; y.size = (uint64_t)g->size; }
                buf_put(&s[OS_SYM], (const char *)&y, sizeof y);
                g->sym = nsym++;
            }
        }
    }
    for (pass = 0; pass < 2; pass++) { /* relocations: in the code, then in the data */
        for (i = 0; i < (pass ? C->nglob : o->nrel); i++) {
            Global *w = pass ? &C->glob[i] : NULL;
            if (pass && (!w->used || !w->def || w->isfunc)) continue;
            for (j = 0; j < (pass ? w->nrel : 1); j++) {
                Global *g = &C->glob[pass ? w->rel[j].global : o->rel[i].glob];
                ERela r;
                int own = g->def && h_local(C, g) && !(g->fn && g->fn->istls), type = pass ? R_64 : o->rel[i].type;
                r.offset = (uint64_t)(pass ? w->at + w->rel[j].off : o->rel[i].off);
                r.add = pass ? w->rel[j].add : o->rel[i].add;
                if (own) r.add += g->at;
                if (own && type == R_PLT32) type = R_PC32;
                r.info = (uint64_t)(own ? g->isfunc ? OS_TEXT : g->out : g->sym) << 32 | (uint32_t)type;
                buf_put(&s[!pass ? OS_RELATEXT : w->out == OS_RELRO ? OS_RELARELRO : OS_RELADATA], (const char *)&r, sizeof r);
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
    for (i = 1; i < OS_COUNT; i++) {
        while (out.n % (size_t)(align[i] > 16 ? align[i] : 16)) buf_put(&out, "", 1);
        sh[i].type = (uint32_t)desc[i].type; sh[i].flags = (uint64_t)desc[i].flags; sh[i].link = (uint32_t)desc[i].link; sh[i].info = (uint32_t)(i == OS_SYM ? first : desc[i].info);
        sh[i].align = (uint64_t)align[i]; sh[i].entsize = (uint64_t)desc[i].entsize; sh[i].offset = out.n;
        sh[i].size = desc[i].type == SHT_NOBITS_ ? (uint64_t)bss[i] : s[i].n;
        if (s[i].n) buf_put(&out, s[i].p, s[i].n);
        if (i != OS_TEXT) free(s[i].p);
    }
    while (out.n % 16) buf_put(&out, "", 1);
    memcpy(h.ident, "\177ELF\2\1\1", 7);
    h.type = E_REL; h.machine = E_X64; h.version = 1; h.shoff = out.n; h.ehsize = sizeof h; h.shentsize = sizeof *sh; h.shnum = OS_COUNT; h.shstrndx = OS_SHSTR;
    memcpy(out.p, &h, sizeof h);
    buf_put(&out, (const char *)sh, sizeof sh);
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
    C = cc_new(&o);
    C->nowarn = h->nowarn;
    C->werror = h->werror;
    if (!setjmp(C->err)) {
        static const char *const special[] = {"__LINE__", "__FILE__", "__COUNTER__"};
        int i;
        for (i = 0; i < h->ndirs; i++) { GROW(C->ipath, C->nipath, C->cipath); C->ipath[C->nipath++] = h->dirs[i]; }
        for (i = 0; i < 3; i++) { Macro *m = NEW(C, Macro); m->special = i + 1; m->nparam = -1; cc_id(C, special[i])->mac = m; }
        C->inprelude = 1;
        cc_begin(C, "<built-in>", host_defs);
        cc_drain(C);
        cc_begin(C, "<options>", h->defs ? h->defs : "");
        cc_drain(C);
        cc_begin(C, "<built-in>", "typedef struct __va_list_tag { unsigned gp_offset, fp_offset; void *overflow_arg_area, *reg_save_area; } __builtin_va_list[1];");
        if (!h->preprocess) cc_parse(C); else cc_drain(C);
        C->inprelude = 0;
        cc_begin(C, h->file, h->text);
        if (h->preprocess) res = cc_text(C, n);
        else {
            Sym *s;
            int64_t done = 0;
            cc_parse(C);
            ph_finish(C);
            for (s = C->funcs; s; s = s->next) if (s->body && s->external && !s->isstatic) g_use(C, s);
            for (s = C->externs; s; s = s->next) if (s->defined && !s->isstatic) { int g = ph_global(C, s) - 1; C->glob[g].used = 1; }
            for (;;) {
                Func *q;
                int g;
                int64_t at;
                ob_scan(C);
                if (done == C->ntodo) break;
                s = C->todo[done++];
                q = g_function(C, s);
                at = h_function(C, q, &obj);
                g = s->global - 1;
                C->glob[g].def = 1;
                C->glob[g].at = at;
                C->glob[g].size = (int64_t)obj.text.n - at;
                free(q->ins); free(q->reg); free(q->slot); free(q->call);
                q->ins = NULL; q->reg = NULL; q->slot = NULL; q->call = NULL;
            }
            res = ob_write(C, &obj, n);
        }
    }
    for (f = C->files; f; f = f->next) if (f->name[0] != '<' && f->fromdisk) { buf_put(&list, f->name, strlen(f->name)); buf_put(&list, "\n", 1); }
    if (deps) { buf_put(&list, "", 1); *deps = list.p; } else free(list.p);
    if (log) *log = cc_takelog(C);
    free(obj.text.p); free(obj.rel);
    cc_delete(C);
    return res;
}
