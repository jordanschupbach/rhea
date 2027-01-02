/* The rhea compiler as one translation unit. */
#include "cc.h"
#include "util.c"
#include "pp.c"
#include "type.c"
#include "parse.c"
#include "parse_host.c"
#include "builtin.c"
#include "gen.c"
#include "dual.c"
#include "gen_wide.c"
#include "gen_host.c"
#include "gen_cxx.c"
#include "emit_c.c"
#include "emit_ptx.c"
#include "emit_spirv.c"
#include "emit_x64.c"
#include "emit_host.c"
#include "asm_host.c"
#include "opt.c"
#include "cxx/cxx.h"
#include "dwarf.c"
#include "cxx/base.c"
#include "cxx/type.c"
#include "cxx/conv.c"
#include "cxx/apply.c"
#include "cxx/expr.c"
#include "cxx/class.c"
#include "cxx/mangle.c"
#include "cxx/init.c"
#include "cxx/func.c"
#include "cxx/stmt.c"
#include "cxx/const.c"
#include "cxx/decl.c"
#include "cxx/vtab.c"
#include "cxx/misc.c"
#include "cxx/try.c"
#include "cxx/lambda.c"
#include "cxx/tmpl.c"
#include "cxx/main.c"
#include "cl_text.h" /* macros.cl and host_lib.c, made by cmake */
#ifndef RHEA_MAKE_PRELUDE
#include "cl_prelude.h" /* made by cmake/prelude.c */
#else
static const unsigned char bi_text[1];
static const struct { const char *name; uint32_t at, sets; int dual; } bi_table[1];
#endif

static void cc_keywords(CC *C) {
    static const char *const names[] = {"",
#define X(k) #k,
        KEYWORDS(X)
#undef X
    };
    static const char *const under[] = {"global", "local", "constant", "private", "kernel", "read_only", "write_only", "read_write", "attribute", "const", "volatile", "restrict", "inline", "signed", "alignof"};
    static const struct { const char *s; int k; } vec[] = {{"char", CHAR}, {"uchar", UCHAR}, {"short", SHORT}, {"ushort", USHORT}, {"int", INT}, {"uint", UINT}, {"long", LONG}, {"ulong", ULONG}, {"half", HALF}, {"float", FLOAT}, {"double", DOUBLE}};
    static const uint8_t len[] = {2, 3, 4, 8, 16};
    char s[40];
    size_t i, j;
    for (i = 1; i < K_END; i++) if (i != K_vector && i != K_attribute && i != K_alignof && !(i >= K_uchar && i <= K_ulong) && !(i >= K_thread_local && i <= K_auto_type) && !(i >= K_static_assert && i <= K_label)) cc_id(C, names[i])->kw = (int)i;
    cc_id(C, "_Alignof")->kw = K_alignof;
    for (i = 0; i < sizeof under / sizeof *under; i++) {
        int k = K_NONE;
        for (j = 1; j < K_END; j++) if (!strcmp(names[j], under[i])) k = (int)j;
        sprintf(s, "__%s", under[i]);
        cc_id(C, s)->kw = k;
        strcat(s, "__");
        cc_id(C, s)->kw = k;
    }
    for (i = 0; i < sizeof vec / sizeof *vec; i++) for (j = 0; j < sizeof len; j++) {
        Ident *id;
        sprintf(s, "%s%d", vec[i].s, len[j]);
        id = cc_id(C, s);
        id->kw = K_vector;
        id->vkind = (uint8_t)vec[i].k;
        id->vlen = len[j];
    }
}

/* The options of clBuildProgram. Without C, only checks them. */
static int cc_options(CC *C, const char *o, Buf *defs, char *bad, size_t nbad) {
    static const char *const known[] = {"-cl-opt-disable", "-cl-strict-aliasing", "-cl-mad-enable", "-cl-no-signed-zeros", "-cl-unsafe-math-optimizations", "-cl-finite-math-only",
        "-cl-denorms-are-zero", "-cl-uniform-work-group-size", "-cl-no-subgroup-ifp", "-create-library", "-enable-link-options", "-g", "-O0", "-O1", "-O2", "-O3"};
    size_t max = o ? strlen(o) + 1 : 1; /* a word may hold the code of a whole kernel */
    char *w = cc_xalloc(NULL, max);
    while (o && *o) {
        size_t n = 0, i;
        char q = 0;
        while (*o == ' ' || *o == '\t' || *o == '\n') o++;
        if (!*o) break;
        for (; *o && (q || (*o != ' ' && *o != '\t' && *o != '\n')); o++) {
            if (q ? *o == q : *o == '"' || *o == '\'') { q = q ? 0 : *o; continue; }
            if (*o == '\\' && (o[1] == '"' || o[1] == '\\' || o[1] == ' ')) o++;
            if (n < max - 1) w[n++] = *o;
        }
        w[n] = 0;
        if ((!strcmp(w, "-D") || !strcmp(w, "-I")) && *o) { /* the value is the next word */
            while (*o == ' ') o++;
            for (; *o && (q || *o != ' '); o++) { if (q ? *o == q : *o == '"' || *o == '\'') { q = q ? 0 : *o; continue; } if (*o == '\\' && (o[1] == '"' || o[1] == '\\' || o[1] == ' ')) o++; if (n < max - 1) w[n++] = *o; }
            w[n] = 0;
        }
        if (w[0] == '-' && w[1] == 'D' && w[2]) {
            char *e = strchr(w, '=');
            if (e) *e = ' ';
            if (defs) buf_f(defs, "#define %s%s\n", w + 2, e ? "" : " 1");
        } else if (w[0] == '-' && w[1] == 'I' && w[2]) {
            if (C) { GROW(C->ipath, C->nipath, C->cipath); C->ipath[C->nipath++] = cc_strn(C, w + 2, strlen(w + 2)); }
        } else if (!strcmp(w, "-w")) { if (C) C->nowarn = 1; }
        else if (!strcmp(w, "-Werror")) { if (C) C->werror = 1; }
        else if (!strcmp(w, "-cl-single-precision-constant")) { if (C) C->fp32const = 1; }
        else if (!strcmp(w, "-cl-fast-relaxed-math")) { if (defs) buf_f(defs, "#define __FAST_RELAXED_MATH__ 1\n"); }
        else if (!strcmp(w, "-cl-kernel-arg-info")) { if (C) C->kernel_arg_info = 1; }
        else if (!strcmp(w, "-cl-fp32-correctly-rounded-divide-sqrt")) {}
        else if (!strncmp(w, "-cl-std=", 8)) {
            const char *v = w + 8;
            int std = !strcmp(v, "CL1.0") ? 100 : !strcmp(v, "CL1.1") ? 110 : !strcmp(v, "CL1.2") ? 120 : !strcmp(v, "CL3.0") ? 300 : 0;
            if (!std) goto unknown;
            if (C) C->std = std;
        } else {
            for (i = 0; i < sizeof known / sizeof *known; i++) if (!strcmp(w, known[i])) break;
            if (i == sizeof known / sizeof *known) goto unknown;
        }
        continue;
unknown:
        if (bad) snprintf(bad, nbad, "%s", w);
        free(w);
        return -1;
    }
    free(w);
    return 0;
}

int rh_check_options(const char *options) { return cc_options(NULL, options, NULL, NULL, 0); }

static void cc_hostwords(CC *C);

static CC *cc_new(const rh_Options *o) {
    CC *C = cc_xalloc(NULL, sizeof *C);
    int i;
    memset(C, 0, sizeof *C);
    C->o = o;
    C->std = 120;
    C->funcend = &C->funcs;
    for (i = 0; i <= UINT128; i++) C->base[i] = ty_new(C, i, NULL);
    C->t_size = C->base[ULONG];
    if (o->target == RH_HOST) { C->host = 1; cc_hostwords(C); } else cc_keywords(C);
    return C;
}

static void cc_delete(CC *C) {
    Chunk *c, *n;
    int i;
    for (i = 0; i < C->nfn; i++) { free(C->fnv[i]->ins); free(C->fnv[i]->call); free(C->fnv[i]->reg); free(C->fnv[i]->slot); }
    for (i = 0; i < C->nglob; i++) free(C->glob[i].rel);
    free(C->duin); free(C->dutape); free(C->fnv); free(C->kern); free(C->glob); free(C->str); free(C->bind); free(C->todo); free(C->ifs); free(C->ipath); free(C->log.p);
    for (c = C->chunks; c; c = n) { n = c->next; free(c); }
    free(C);
}

static void cc_begin(CC *C, const char *name, const char *text) { /* makes a text the input */
    Tok *end = NEW(C, Tok);
    end->k = T_EOF;
    C->in = end;
    C->ninc = C->nifs = 0;
    pp_push(C, pp_newfile(C, name, text));
    { Tok *t = C->in; while (t->k != T_EOF) t = t->next; t->next = NULL; } /* the main file ends the input */
}

static void cc_drain(CC *C) { while (pp_next(C)->k != T_EOF) {} }

/* what OpenCL C 2.0 and 3.0 have in addition */
static const char types_20[] =
    "typedef int atomic_int; typedef uint atomic_uint; typedef long atomic_long; typedef ulong atomic_ulong; typedef float atomic_float; typedef double atomic_double;"
    "typedef int atomic_flag; typedef ulong atomic_size_t; typedef ulong atomic_uintptr_t; typedef long atomic_intptr_t; typedef long atomic_ptrdiff_t;"
    "typedef enum { memory_order_relaxed, memory_order_acquire = 2, memory_order_release, memory_order_acq_rel, memory_order_seq_cst } memory_order;"
    "typedef enum { memory_scope_work_item, memory_scope_work_group, memory_scope_device, memory_scope_all_svm_devices, memory_scope_all_devices = 3, memory_scope_sub_group } memory_scope;\n";

static void cc_macros(CC *C, const char *defs) {
    static const char *const special[] = {"__LINE__", "__FILE__", "__COUNTER__"};
    char s[120];
    int i;
    if (C->std >= 200) { cc_begin(C, "<built-in>", "#define ATOMIC_VAR_INIT(x) (x)\n#define ATOMIC_FLAG_INIT 0\n#define CLK_IMAGE_MEM_FENCE 4\n"); cc_drain(C); }
    sprintf(s, "#define RHEA_CL_STD %d\n%s%s%s", C->std, C->o->no_double ? "#define RHEA_NO_DOUBLE\n" : "", C->o->waves ? "#define RHEA_WAVES\n" : "", C->std != 110 && C->std != 100 ? "#define FP_FAST_FMAF 1\n" : "");
    cc_begin(C, "<built-in>", s);
    cc_drain(C);
    cc_begin(C, "<built-in>", (const char *)macros_cl);
    cc_drain(C);
    for (i = 0; i < 3; i++) { Macro *m = NEW(C, Macro); m->special = i + 1; m->nparam = -1; cc_id(C, special[i])->mac = m; }
    if (defs) { cc_begin(C, "<options>", defs); cc_drain(C); }
}

static void cc_clearmacros(CC *C) {
    Ident *id;
    int i;
    for (i = 0; i < 1024; i++) for (id = C->tab[i]; id; id = id->next) id->mac = NULL;
}

static void cc_parse(CC *C) {
    C->t = NULL;
    next(C);
    while (C->t->k != T_EOF) pd_toplevel(C);
}

static void bi_load(CC *C, const char *text) {
    static File file = {NULL, "<built-in>", "", 0, 0, 0};
    C->in = pp_lex(C, &file, text, 1);
    cc_parse(C);
}

static const char *bi_source(CC *C, const char *name) {
    const rh_Options *o = C->o;
    int set = (o->flush32 ? BI_FLUSH32 : 0) | (o->no_double ? BI_NODOUBLE : 0) | (o->weak_div ? BI_WEAKDIV : 0) | (o->waves ? BI_WAVES : 0) | (o->target == RH_CPU ? BI_CPU : 0);
    size_t lo = 0, hi = sizeof bi_table / sizeof *bi_table, mid;
    while (lo < hi) { mid = (lo + hi) / 2; if (strcmp(bi_table[mid].name, name) < 0) lo = mid + 1; else hi = mid; }
    for (; lo < sizeof bi_table / sizeof *bi_table && !strcmp(bi_table[lo].name, name); lo++)
        if (bi_table[lo].sets >> set & 1 && (!bi_table[lo].dual || C->dual)) return (const char *)bi_text + bi_table[lo].at;
    return NULL;
}

#define SR_MARK "#pragma rhea spirv\n" /* the first line of a source made by read_spirv.c */
static char *cc_takelog(CC *C) { char *p = C->log.p; memset(&C->log, 0, sizeof C->log); return p; }

static void cc_vars(CC *C, rh_Module *m) { /* the first values of the program-scope variables */
    int i, j;
    m->nvars = (size_t)C->varsize;
    m->vars = cc_alloc(C, (size_t)C->varsize + 1);
    for (i = 0; i < C->nglob; i++) m->nfix += C->glob[i].isvar ? C->glob[i].nrel : 0;
    m->fix = cc_alloc(C, ((size_t)m->nfix + 1) * sizeof *m->fix);
    m->nfix = 0;
    for (i = 0; i < C->nglob; i++) {
        Global *g = &C->glob[i];
        if (g->isvar) memcpy(m->vars + g->at, g->data, (size_t)g->size);
        for (j = 0; j < g->nrel; j++) {
            Global *to = &C->glob[g->rel[j].global];
            uint64_t v = (uint64_t)(to->at + g->rel[j].add);
            if (!g->isvar && !to->isvar) continue;
            if (!g->isvar || !to->isvar) cc_error(C, NULL, "the address of a __global variable cannot be in a __constant one, or the other way round");
            m->fix[m->nfix++] = (size_t)(g->at + g->rel[j].off);
            memcpy(m->vars + g->at + g->rel[j].off, &v, 8);
        }
    }
}

static rh_Module *cc_compile(const rh_Options *o, const char *const *src, int nsrc, char **log, int *dual) {
    CC *C = cc_new(o);
    rh_Module *m = NULL;
    static const rh_Module none;
    rh_Module vars = none;
    Buf defs = {0};
    char bad[256] = "";
    volatile int ok = 0;
    if (cc_options(C, o->options, &defs, bad, sizeof bad)) {
        buf_f(&C->log, "error: unknown option '%s'\n", bad);
    } else if (!setjmp(C->err)) {
        int i, mark;
        Sym *f;
        C->inprelude = 1;
        C->dual = *dual;
        bi_load(C, (const char *)bi_text); /* the types */
        { Sym *y = cc_id(C, "sampler_t")->sym; y->ty = ty_qual(C, y->ty, Q_CONST, 0); y->ty->q = 0; y->ty->rec = &sampler_rec; }
        C->inprelude = 0;
        mark = C->nbuiltin = C->nbind;
        for (i = 0; i < nsrc; i++) {
            Sym *g;
            int std = C->std, single = C->fp32const, il = !strncmp(src[i], SR_MARK, sizeof SR_MARK - 1);
            if (il) { C->std = 300; C->fp32const = 0; }
            C->spirv = il;
            sc_leave(C, mark);
            cc_clearmacros(C);
            cc_macros(C, defs.p);
            if (C->std >= 200) { C->inprelude = 1; cc_begin(C, "<built-in>", types_20); cc_parse(C); C->inprelude = 0; }
            cc_begin(C, "<source>", src[i]);
            cc_parse(C);
            for (f = C->funcs; f; f = f->next) if (f->body && !f->prelude && !f->isstatic) /* defined in two sources? */
                for (g = f->next; g; g = g->next) if (g->name == f->name && g->body && !g->isstatic) cc_error(C, g->tok, "'%s' is defined twice", f->name->s);
            C->std = std; C->fp32const = single;
        }
        for (f = o->check_only ? NULL : C->funcs; f; f = f->next) if (f->iskernel && f->body) { g_kernel(C, f); if (o->target == RH_CPU) op_function(C, C->f); }
        if (!o->check_only) cc_vars(C, &vars);
        ok = 1;
    }
    free(defs.p);
    if (!ok && C->wantdual) { *dual = 1; cc_delete(C); return NULL; }
    if (log) *log = cc_takelog(C);
    if (!ok) { cc_delete(C); return NULL; }
    m = cc_xalloc(NULL, sizeof *m);
    *m = vars;
    m->kernel = C->kern; m->nkernel = C->nkern;
    m->str = C->str; m->nstr = C->nstr;
    m->priv = C;
    C->o = NULL;
    return m;
}

/* The rules for derivatives are only there if the program takes some; if that turns out later, as with names from options or headers, we begin again. */
rh_Module *rh_compile(const rh_Options *o, const char *const *src, int nsrc, char **log) {
    int i, dual = 0, had;
    rh_Module *m;
    for (i = 0; i < nsrc; i++) if (strstr(src[i], "rhea_dual") || strstr(src[i], "rhea_part")) dual = 1;
    had = dual;
    if (!(m = cc_compile(o, src, nsrc, log, &dual)) && dual != had) m = cc_compile(o, src, nsrc, log, &dual);
    return m;
}

void rh_free(rh_Module *m) { if (m) { cc_delete(m->priv); free(m); } }

static char *cc_text(CC *C, size_t *n) { /* the input after preprocessing */
    Buf out = {0};
    Tok *t;
    int line = 1, last = 0;
    File *f = NULL;
    buf_put(&out, "", 0);
    while ((t = pp_next(C))->k != T_EOF) {
        if (t->file != f || t->line < line || t->line > line + 8) {
            buf_f(&out, "%s#line %d \"%s\"\n", out.n ? "\n" : "", t->line, t->file ? t->file->name : "");
            f = t->file;
            line = t->line;
        }
        while (line < t->line) { buf_put(&out, "\n", 1); line++; }
        if (C->cxsrc && !t->sp && !t->bol && ((last == ':' && t->k == ':') || ((last == '.' || last == T_ARROW) && t->k == '*') || ((last == T_STR || last == T_CHR) && t->k == T_ID))) { } /* C++ reads these as one */
        else if (t->sp || (out.n && out.p[out.n - 1] != '\n')) buf_put(&out, " ", 1);
        last = t->k;
        buf_put(&out, t->s, (size_t)t->len);
    }
    buf_put(&out, "\n", 1);
    *n = out.n;
    return out.p;
}

char *rh_preprocess(const rh_Options *o, const char *src, char **log) {
    CC *C = cc_new(o);
    Buf defs = {0};
    int spirv = !strncmp(src, SR_MARK, sizeof SR_MARK - 1);
    char bad[256] = "", *volatile text = NULL;
    volatile int ok = 0;
    if (cc_options(C, o->options, &defs, bad, sizeof bad)) buf_f(&C->log, "error: unknown option '%s'\n", bad);
    else if (spirv) { if (!(text = strdup(src))) abort(); ok = 1; }
    else if (!setjmp(C->err)) {
        size_t n;
        char *p;
        cc_macros(C, defs.p);
        cc_begin(C, "<source>", src);
        text = p = cc_text(C, &n);
        if (C->nocontract) { const char *s = "#pragma OPENCL FP_CONTRACT OFF\n"; if (!(p = realloc(p, n + strlen(s) + 1))) abort(); text = strcat(p, s); }
        ok = 1;
    }
    free(defs.p);
    if (log) *log = cc_takelog(C);
    cc_delete(C);
    if (!ok) { free(text); return NULL; }
    return text;
}

#include "read_spirv.c"
#include "object.c"
