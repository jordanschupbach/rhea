/* The rhea compiler as one translation unit. */
#include "cc.h"
#include "util.c"
#include "pp.c"
#include "type.c"
#include "parse.c"
#include "parse_host.c"
#include "builtin.c"
#include "gen.c"
#include "gen_host.c"
#include "emit_c.c"
#include "emit_ptx.c"
#include "emit_spirv.c"
#include "emit_x64.c"
#include "emit_host.c"
#include "cl_text.h" /* prelude.cl and macros.cl, made by cmake */

static void cc_keywords(CC *C) {
    static const char *const names[] = {"",
#define X(k) #k,
        KEYWORDS(X)
#undef X
    };
    static const char *const under[] = {"global", "local", "constant", "private", "kernel", "read_only", "write_only", "read_write", "attribute", "const", "volatile", "restrict", "inline", "signed", "alignof"};
    static const struct { const char *s; int k; } vec[] = {{"char", CHAR}, {"uchar", UCHAR}, {"short", SHORT}, {"ushort", USHORT}, {"int", INT}, {"uint", UINT}, {"long", LONG}, {"ulong", ULONG}, {"float", FLOAT}, {"double", DOUBLE}};
    static const uint8_t len[] = {2, 3, 4, 8, 16};
    char s[40];
    size_t i, j;
    for (i = 1; i < K_END; i++) if (i != K_vector && i != K_attribute && i != K_alignof && !(i >= K_uchar && i <= K_ulong) && !(i >= K_thread_local && i <= K_alignas) && !(i >= K_static_assert && i <= K_asm)) cc_id(C, names[i])->kw = (int)i;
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
    char w[4096];
    while (o && *o) {
        size_t n = 0, i;
        char q = 0;
        while (*o == ' ' || *o == '\t' || *o == '\n') o++;
        if (!*o) break;
        for (; *o && (q || (*o != ' ' && *o != '\t' && *o != '\n')); o++) {
            if (q ? *o == q : *o == '"' || *o == '\'') { q = q ? 0 : *o; continue; }
            if (*o == '\\' && (o[1] == '"' || o[1] == '\\' || o[1] == ' ')) o++;
            if (n < sizeof w - 1) w[n++] = *o;
        }
        w[n] = 0;
        if ((!strcmp(w, "-D") || !strcmp(w, "-I")) && *o) { /* the value is the next word */
            while (*o == ' ') o++;
            for (; *o && (q || *o != ' '); o++) { if (q ? *o == q : *o == '"' || *o == '\'') { q = q ? 0 : *o; continue; } if (*o == '\\' && (o[1] == '"' || o[1] == '\\' || o[1] == ' ')) o++; if (n < sizeof w - 1) w[n++] = *o; }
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
        return -1;
    }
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
    for (i = 0; i <= LDBL; i++) C->base[i] = ty_new(C, i, NULL);
    C->t_size = C->base[ULONG];
    if (o->target == RH_HOST) { C->host = 1; cc_hostwords(C); } else cc_keywords(C);
    return C;
}

static void cc_delete(CC *C) {
    Chunk *c, *n;
    int i;
    for (i = 0; i < C->nfn; i++) { free(C->fnv[i]->ins); free(C->fnv[i]->call); free(C->fnv[i]->reg); free(C->fnv[i]->slot); }
    for (i = 0; i < C->nglob; i++) free(C->glob[i].rel);
    free(C->fnv); free(C->kern); free(C->glob); free(C->str); free(C->bind); free(C->todo); free(C->ifs); free(C->ipath); free(C->log.p);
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

static void cc_macros(CC *C, const char *defs) {
    static const char *const special[] = {"__LINE__", "__FILE__", "__COUNTER__"};
    char s[80];
    int i;
    sprintf(s, "#define RHEA_CL_STD %d\n%s", C->std, C->std != 110 && C->std != 100 ? "#define FP_FAST_FMAF 1\n" : "");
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

static char *cc_takelog(CC *C) { char *p = C->log.p; memset(&C->log, 0, sizeof C->log); return p; }

rh_Module *rh_compile(const rh_Options *o, const char *const *src, int nsrc, char **log) {
    CC *C = cc_new(o);
    rh_Module *m = NULL;
    Buf defs = {0};
    char bad[256] = "";
    volatile int ok = 0;
    if (cc_options(C, o->options, &defs, bad, sizeof bad)) {
        buf_f(&C->log, "error: unknown option '%s'\n", bad);
    } else if (!setjmp(C->err)) {
        int i, mark;
        Sym *f;
        C->inprelude = 1;
        if (o->weak_div) { cc_begin(C, "<prelude>", "#define WEAK_DIV\n"); cc_drain(C); }
        cc_begin(C, "<prelude>", (const char *)prelude_cl);
        cc_parse(C);
        C->inprelude = 0;
        mark = C->nbind;
        for (i = 0; i < nsrc; i++) {
            Sym *g;
            sc_leave(C, mark);
            cc_clearmacros(C);
            cc_macros(C, defs.p);
            cc_begin(C, "<source>", src[i]);
            cc_parse(C);
            for (f = C->funcs; f; f = f->next) if (f->body && !f->prelude && !f->isstatic) /* defined in two sources? */
                for (g = f->next; g; g = g->next) if (g->name == f->name && g->body && !g->isstatic) cc_error(C, g->tok, "'%s' is defined twice", f->name->s);
        }
        for (f = o->check_only ? NULL : C->funcs; f; f = f->next) if (f->iskernel && f->body) g_kernel(C, f);
        ok = 1;
    }
    free(defs.p);
    if (log) *log = cc_takelog(C);
    if (!ok) { cc_delete(C); return NULL; }
    m = cc_xalloc(NULL, sizeof *m);
    m->kernel = C->kern; m->nkernel = C->nkern;
    m->str = C->str; m->nstr = C->nstr;
    m->priv = C;
    C->o = NULL;
    return m;
}

void rh_free(rh_Module *m) { if (m) { cc_delete(m->priv); free(m); } }

static char *cc_text(CC *C, size_t *n) { /* the input after preprocessing */
    Buf out = {0};
    Tok *t;
    int line = 1;
    File *f = NULL;
    buf_put(&out, "", 0);
    while ((t = pp_next(C))->k != T_EOF) {
        if (t->file != f || t->line < line || t->line > line + 8) {
            buf_f(&out, "%s#line %d \"%s\"\n", out.n ? "\n" : "", t->line, t->file ? t->file->name : "");
            f = t->file;
            line = t->line;
        }
        while (line < t->line) { buf_put(&out, "\n", 1); line++; }
        if (t->sp || (out.n && out.p[out.n - 1] != '\n')) buf_put(&out, " ", 1);
        buf_put(&out, t->s, (size_t)t->len);
    }
    buf_put(&out, "\n", 1);
    *n = out.n;
    return out.p;
}

char *rh_preprocess(const rh_Options *o, const char *src, char **log) {
    CC *C = cc_new(o);
    Buf defs = {0};
    char bad[256] = "", *volatile text = NULL;
    volatile int ok = 0;
    if (cc_options(C, o->options, &defs, bad, sizeof bad)) buf_f(&C->log, "error: unknown option '%s'\n", bad);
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

#include "object.c"
