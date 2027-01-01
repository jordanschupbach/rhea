/* `rhea` as a C compiler for this computer, with the options of cc. */
#include "../cc/rhcc.h"
#include "host.h"
#include "link.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef RHEA_DEFAULT_CXX_INCLUDE /* see CMakeLists.txt */
#define RHEA_DEFAULT_CXX_INCLUDE ""
#define RHEA_CXXLIB ""
#endif

typedef struct { const char **p; int n, cap; } List;
static void add(List *l, const char *s) { if (l->n == l->cap && !(l->p = realloc(l->p, (size_t)(l->cap = l->cap * 2 + 16) * sizeof *l->p))) exit(1); l->p[l->n++] = s; }
static char *join(const char *a, const char *b, const char *c) { char *p = malloc(strlen(a) + strlen(b) + strlen(c) + 1); if (!p) exit(1); return strcat(strcat(strcpy(p, a), b), c); }
static void add_paths(List *l, const char *s) { /* separated by ':' */
    while (s && *s) { size_t n = strcspn(s, ":"); if (n) { char *p = join(s, "", ""); p[n] = 0; add(l, p); } s += n + (s[n] == ':'); }
}
static const char *ending(const char *s) { const char *e = strrchr(s, '.'), *d = strrchr(s, '/'); return e && (!d || e > d) ? e : ""; }
static int is_shared(const char *s) { const char *e = strstr(s, ".so"); while (e && e[3] && e[3] != '.') e = strstr(e + 1, ".so"); return e != NULL; }

static int is_cxx(const char *e) { return !strcmp(e, ".cc") || !strcmp(e, ".cpp") || !strcmp(e, ".cxx") || !strcmp(e, ".c++") || !strcmp(e, ".C"); }

int host_wanted(int argc, char **argv) {
    int i;
    for (i = 1; i < argc; i++) {
        const char *a = argv[i], *e = ending(a);
        if (a[0] == '@' || !strcmp(a, "-c") || !strcmp(a, "-shared") || !strncmp(a, "-print", 6) || !strcmp(a, "-dumpmachine")) return 1;
        if (!strcmp(a, "-o") || !strcmp(a, "-kernel")) { i++; continue; }
        if (a[0] != '-' && (!strcmp(e, ".c") || is_cxx(e) || !strcmp(e, ".o") || !strcmp(e, ".a") || is_shared(a))) return 1;
    }
    return 0;
}

static void read_args(List *out, char **argv, int argc) { /* with the files that @name stands for */
    int i;
    for (i = 0; i < argc; i++) {
        size_t n;
        char *p, *w, *q;
        if (argv[i][0] != '@' || !(p = file_read(argv[i] + 1, &n))) { add(out, argv[i]); continue; }
        while (*p) {
            int in = 0;
            while (*p && strchr(" \t\r\n", *p)) p++;
            if (!*p) break;
            for (w = q = p; *p && (in || !strchr(" \t\r\n", *p)); p++) {
                if (in ? *p == in : *p == '"' || *p == '\'') { in = in ? 0 : *p; continue; }
                if (*p == '\\' && p[1] && in != '\'') p++;
                *q++ = *p;
            }
            if (*p) p++;
            *q = 0;
            add(out, w);
        }
    }
}

static void write_deps(const char *path, const char *target, const char *deps) {
    FILE *f = fopen(path, "w");
    const char *p;
    if (!f) { fprintf(stderr, "rhea: cannot write '%s'\n", path); exit(1); }
    fprintf(f, "%s:", target);
    for (p = deps; *p; p++) { if (p == deps || p[-1] == '\n') fputs(" \\\n ", f); if (*p == ' ') fputs("\\ ", f); else if (*p != '\n') fputc(*p, f); }
    fputs("\n", f);
    fclose(f);
}

int host_main(int argc, char **argv) {
    static const char *const joined[] = {"-I", "-D", "-U", "-L", "-l", "-MF", "-MT", "-MQ", "-isystem", "-idirafter", "-include", "-x", "-o", "-Xlinker", "-z", "-soname", "-e"};
    List arg = {0}, user = {0}, sys = {0}, after = {0}, dirs = {0}, in = {0}, rpath = {0}, objs = {0}, ldirs = {0};
    char *defs = join("", "", "");
    const char *out = NULL, *dep = NULL, *target = NULL, *env, *libs;
    int i, mode = 0, md = 0, status = 0, nostdlib = 0, nostdinc = 0, nsrc = 0, lang = 0, level = 0, cxx;
    LinkOptions lo;
    rh_HostOptions o;
    Link *L = NULL;
    memset(&lo, 0, sizeof lo);
    memset(&o, 0, sizeof o);
    lo.nodefs = 1;
    { size_t n = strlen(argv[0]); cxx = n > 2 && !strcmp(argv[0] + n - 2, "++"); }
    read_args(&arg, argv + 1, argc - 1);
    for (i = 0; i < arg.n; i++) {
        const char *a = arg.p[i], *v = NULL;
        size_t k;
        if (a[0] != '-' || !a[1]) { add(&in, a); nsrc += lang || !strcmp(ending(a), ".c") || is_cxx(ending(a)); if (lang == 2 || is_cxx(ending(a))) cxx = 1; continue; }
        for (k = 0; k < sizeof joined / sizeof *joined; k++) if (!strcmp(a, joined[k])) { if (i + 1 == arg.n) { fprintf(stderr, "rhea: nothing after '%s'\n", a); return 1; } v = arg.p[++i]; break; }
        if (!v && a[1] && strchr("IDULlo", a[1]) && a[2]) v = a + 2;
        if (!strncmp(a, "-I", 2)) add(&user, v);
        else if (!strcmp(a, "-isystem")) add(&sys, v);
        else if (!strcmp(a, "-idirafter")) add(&after, v);
        else if (!strncmp(a, "-D", 2)) { const char *e = strchr(v, '='); char *n = join(v, "", ""), *t; if (e) n[e - v] = ' '; t = join(defs, "#define ", n); defs = join(t, e ? "" : " 1", "\n"); }
        else if (!strncmp(a, "-U", 2)) defs = join(join(defs, "#undef ", v), "\n", "");
        else if (!strcmp(a, "-include")) defs = join(join(defs, "#include \"", v), "\"\n", "");
        else if (!strncmp(a, "-L", 2)) add(&ldirs, v);
        else if (!strncmp(a, "-l", 2)) add(&in, join("-l", v, ""));
        else if (!strcmp(a, "-c") || !strcmp(a, "-E")) mode = a[1];
        else if (!strcmp(a, "-S")) { fputs("rhea: -S is not supported\n", stderr); return 1; }
        else if (!strcmp(a, "-static")) { fputs("rhea: -static is not supported\n", stderr); return 1; }
        else if (!strcmp(a, "-shared")) lo.shared = 1;
        else if (!strcmp(a, "-rdynamic") || !strcmp(a, "-Wl,--export-dynamic") || !strcmp(a, "-Wl,-E")) lo.exportall = 1;
        else if (!strcmp(a, "-MD")) md = 1;
        else if (!strcmp(a, "-MMD")) md = 1;
        else if (!strcmp(a, "-MF")) dep = v;
        else if (!strcmp(a, "-MT") || !strcmp(a, "-MQ")) target = v;
        else if (!strcmp(a, "-MP")) {}
        else if (!strcmp(a, "-x")) { lang = !strcmp(v, "c") ? 1 : !strcmp(v, "c++") ? 2 : 0; add(&in, "-x"); add(&in, v); if (!lang && strcmp(v, "none")) { fprintf(stderr, "rhea: '-x %s' is not supported\n", v); return 1; } }
        else if (!strncmp(a, "-o", 2)) out = v;
        else if (!strcmp(a, "-nostdlib")) nostdlib = 1;
        else if (!strcmp(a, "-nostdinc")) nostdinc = 1;
        else if (!strcmp(a, "-w")) o.nowarn = 1;
        else if (!strncmp(a, "-O", 2)) { o.noopt = a[2] == '0'; level = 1; }
        else if (!strncmp(a, "-g", 2) && strcmp(a, "-gz") && strncmp(a, "-gz=", 4)) o.debug = strcmp(a, "-g0") != 0;
        else if (!strcmp(a, "-Werror")) o.werror = 1;
        else if (!strcmp(a, "-soname")) lo.soname = v;
        else if (!strcmp(a, "-e")) lo.entry = v;
        else if (!strcmp(a, "-dumpmachine")) { puts("x86_64-linux-gnu"); return 0; }
        else if (!strncmp(a, "-Wl,", 4) || !strcmp(a, "-Xlinker")) {
            char *s = join(v ? v : a + 4, "", ""), *next;
            for (; s; s = next) {
                next = v ? NULL : strchr(s, ',');
                if (next) *next++ = 0;
#define VALUE(name) (!strcmp(s, name) && next ? (s = next, next = strchr(s, ','), next ? (void)(*next++ = 0) : (void)0, s) : !strncmp(s, name "=", sizeof(name)) ? s + sizeof(name) : NULL)
                { const char *w;
                    if ((w = VALUE("-soname")) || (w = VALUE("--soname")) || (w = VALUE("-h"))) lo.soname = w;
                    else if ((w = VALUE("-rpath")) || (w = VALUE("--rpath")) || (w = VALUE("-R"))) add_paths(&rpath, w);
                    else if ((w = VALUE("-rpath-link"))) {}
                    else if ((w = VALUE("--version-script")) || (w = VALUE("-version-script"))) lo.script = w;
                    else if ((w = VALUE("--dynamic-linker")) || (w = VALUE("-dynamic-linker"))) lo.interp = w;
                    else if ((w = VALUE("-e")) || (w = VALUE("--entry"))) lo.entry = w;
                    else if ((w = VALUE("-z"))) { if (!strcmp(w, "defs")) lo.nodefs = 0; }
                    else if (!strcmp(s, "--no-undefined")) lo.nodefs = 0;
                    else if (!strcmp(s, "-Bsymbolic")) lo.symbolic = 1;
                    else if (!strcmp(s, "--export-dynamic") || !strcmp(s, "-E")) lo.exportall = 1;
                    else if (!strcmp(s, "--as-needed")) add(&in, "-as");
                    else if (!strcmp(s, "--no-as-needed")) add(&in, "-no-as"); /* others make no difference here */
                }
            }
        }
        else if (a[1] == 'W' || a[1] == 'O' || a[1] == 'g' || a[1] == 'f' || a[1] == 'm' || a[1] == 'z' || !strncmp(a, "-std=", 5) || !strcmp(a, "-pipe") || !strncmp(a, "-pedantic", 9) || !strcmp(a, "-pthread") || !strcmp(a, "-ansi") || !strcmp(a, "-s") || !strcmp(a, "-v") || !strcmp(a, "-P") || !strcmp(a, "-pie") || !strcmp(a, "-no-pie")) {
            if (!strncmp(a, "-fsanitize", 10)) { fputs("rhea: sanitizers are not supported\n", stderr); return 1; }
        } else { fprintf(stderr, "rhea: unknown option '%s'\n", a); return 1; }
    }
    if (o.debug) { if (!level) o.noopt = 1; o.debug = 1 + o.noopt; o.dir = getcwd(NULL, 0); } /* like other compilers: without -O the variables can be looked at */
    if (!in.n) { fputs("rhea: no input files\n", stderr); return 1; }
    if (out && mode == 'c' && nsrc > 1) { fputs("rhea: -o cannot name the output of several files\n", stderr); return 1; }
    /* where headers and libraries are: options, the environment, the place found when rhea was built, the usual one */
    for (i = 0; i < user.n; i++) add(&dirs, user.p[i]);
    for (i = 0; i < sys.n; i++) add(&dirs, sys.p[i]);
    env = getenv("RHEA_INCLUDE_PATH");
    if (cxx && !nostdinc) { const char *e = getenv("RHEA_CXX_INCLUDE_PATH"); add_paths(&dirs, e ? e : RHEA_DEFAULT_CXX_INCLUDE); }
    if (!nostdinc) { add_paths(&dirs, env ? env : RHEA_DEFAULT_INCLUDE); add_paths(&dirs, "/usr/local/include:/usr/include/x86_64-linux-gnu:/usr/include"); }
    for (i = 0; i < after.n; i++) add(&dirs, after.p[i]);
    libs = getenv("RHEA_LIBRARY_PATH");
    add_paths(&ldirs, libs ? libs : RHEA_DEFAULT_LIBRARY);
    if (RHEA_CXXLIB[0]) add_paths(&ldirs, RHEA_CXXLIB);
#ifdef RHEA_LIBGCC
    add_paths(&ldirs, RHEA_LIBGCC);
#endif
    add_paths(&ldirs, "/usr/local/lib:/usr/lib/x86_64-linux-gnu:/lib/x86_64-linux-gnu:/usr/lib64:/lib64:/usr/lib:/lib");
    if (!lo.interp) lo.interp = getenv("RHEA_DYNAMIC_LINKER");
    if (!lo.interp && RHEA_DEFAULT_LINKER[0]) lo.interp = RHEA_DEFAULT_LINKER;
    if (!lo.interp) lo.interp = "/lib64/ld-linux-x86-64.so.2";
    if (cxx && !nostdlib && !mode && RHEA_CXXLIB[0] && strncmp(RHEA_CXXLIB, "/usr/lib", 8) && strncmp(RHEA_CXXLIB, "/lib", 4)) add(&rpath, RHEA_CXXLIB); /* the dynamic linker does not look there by itself */
    lo.dirs = ldirs.p; lo.ndirs = ldirs.n;
    lo.rpath = rpath.p; lo.nrpath = rpath.n;
    if (!mode) {
        L = link_new(&lo);
        if (!nostdlib) { if (!lo.shared) link_library(L, ":Scrt1.o", 0); link_library(L, ":crti.o", 0); }
    }
    o.defs = defs; o.dirs = dirs.p; o.ndirs = dirs.n; o.preprocess = mode == 'E';
    { int need = 0;
    lang = 0;
    for (i = 0; i < in.n; i++) {
        const char *a = in.p[i], *e = ending(a);
        char *text, *res, *log = NULL, *deps = NULL;
        size_t n;
        int src = lang ? lang : !strcmp(e, ".c") || !strcmp(a, "-") ? 1 : is_cxx(e) ? 2 : 0;
        if (!strcmp(a, "-x")) { a = in.p[++i]; lang = !strcmp(a, "c") ? 1 : !strcmp(a, "c++") ? 2 : 0; continue; }
        if (!strcmp(a, "-as")) { need = 1; continue; }
        if (!strcmp(a, "-no-as")) { need = 0; continue; }
        if (!strncmp(a, "-l", 2)) { if (L && !link_library(L, a + 2, need)) { fprintf(stderr, "rhea: there is no library '%s'\n", a + 2); return 1; } continue; }
        if (!src) { if (L) link_file(L, a, need); continue; }
        if (!(text = file_read(strcmp(a, "-") ? a : "/dev/stdin", &n))) { fprintf(stderr, "rhea: cannot read '%s'\n", a); return 1; }
        o.file = a; o.text = text; o.cxx = src == 2;
        res = rh_compile_host(&o, &n, &deps, &log);
        if (log) fputs(log, stderr);
        free(log);
        if (!res) { status = 1; continue; }
        if (mode) {
            const char *base = strrchr(a, '/') ? strrchr(a, '/') + 1 : a, *to = out;
            FILE *f;
            char *stem = join(base, "", "");
            stem[strlen(base) - strlen(ending(base))] = 0;
            if (!to && mode == 'c') to = join(stem, ".o", "");
            f = to && strcmp(to, "-") ? fopen(to, "wb") : stdout;
            if (!f || fwrite(res, 1, n, f) != n || (f != stdout && fclose(f))) { fprintf(stderr, "rhea: cannot write '%s'\n", to); return 1; }
            if (md) { char *d = NULL; if (!dep) { d = join(to ? to : stem, "", ""); d[strlen(d) - strlen(ending(d))] = 0; d = join(d, ".d", ""); } write_deps(dep ? dep : d, target ? target : to, deps); }
            free(res);
        } else link_bytes(L, a, res, n);
        free(deps); free(text);
    } }
    if (status || mode) return status;
    if (!nostdlib && cxx) { if (!link_library(L, "stdc++", 0)) { fputs("rhea: there is no C++ library; RHEA_LIBRARY_PATH names the directories with it\n", stderr); return 1; } link_library(L, "m", 0); link_library(L, "gcc_s", 0); }
    if (!nostdlib) { if (!link_library(L, "c", 0)) { fputs("rhea: there is no C library; RHEA_LIBRARY_PATH names the directories with it\n", stderr); return 1; } link_library(L, ":crtn.o", 0); link_library(L, "gcc", 0); }
    (void)objs;
    return link_write(L, out ? out : "a.out");
}
