/* The rhea command. */
#include "rhcc.h"
#include "host.h"
#include "link.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char usage[] =
    "usage: rhea [options] file.cl or file.spv\n"
    "       rhea [options of cc] file.c ... file.o ... [-c | -shared] -o output   (C for x86-64 Linux)\n"
    "  -E          preprocess only\n"
    "  -emit-c     write the kernels as C, as the CPU device compiles them (default)\n"
    "  -emit-cl    write a SPIR-V file as OpenCL C\n"
    "  -emit-ptx   write the kernels as PTX, for NVIDIA GPUs\n"
    "  -emit-x64   write the machine code of the kernels for the CPU; -lanes=1 or 16 (AVX-512), 8 (AVX2);\n"
    "              -part: the version for groups that do not fill all lanes\n"
    "  -emit-spirv write a kernel as SPIR-V, for Vulkan (the first one, or that of -kernel NAME);\n"
    "              -radv: for Mesa's driver of Radeons, which needs some care\n"
    "  -march=smN  the GPU to write PTX for (default sm_70)\n"
    "  -fsoft-math use rhea's own math functions on the CPU too\n"
    "  -o FILE     the output (default: standard output)\n"
    "  other options are those of clBuildProgram, such as -D and -I\n";

static char *readfile(const char *path, size_t *size) {
    FILE *f = strcmp(path, "-") ? fopen(path, "rb") : stdin;
    size_t n = 0, cap = 65536, k;
    char *p = malloc(cap);
    if (!f || !p) { free(p); return NULL; }
    while ((k = fread(p + n, 1, cap - n - 1, f)) > 0) if ((n += k) == cap - 1 && !(p = realloc(p, cap *= 2))) return NULL;
    p[n] = 0;
    *size = n;
    if (f != stdin) fclose(f);
    return p;
}

int main(int argc, char **argv) {
    const char *in = NULL, *out = NULL, *name = NULL, *src;
    char *text, *res = NULL, *log = NULL, *opts = calloc(1, 1);
    int i, mode = 'c', sm = 70, lanes = 16, part = 0, radv = 0, status = 1;
    rh_Options o;
    rh_Spirv spv;
    size_t n = 0, size;
    FILE *f;
    if (host_wanted(argc, argv)) return host_main(argc, argv);
    memset(&o, 0, sizeof o);
    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "-h") || !strcmp(a, "--help")) { fputs(usage, stdout); return 0; }
        if (!strcmp(a, "--version")) { puts("rhea 0.1.0"); return 0; }
        if (!strcmp(a, "-E")) mode = 'E';
        else if (!strcmp(a, "-emit-c")) mode = 'c';
        else if (!strcmp(a, "-emit-cl")) mode = 'l';
        else if (!strcmp(a, "-emit-ptx")) mode = 'p';
        else if (!strcmp(a, "-emit-x64")) { mode = 'x'; o.simd = o.soft_math = 1; }
        else if (!strncmp(a, "-lanes=", 7)) lanes = atoi(a + 7);
        else if (!strcmp(a, "-part")) part = 1;
        else if (!strcmp(a, "-emit-spirv")) mode = 's';
        else if (!strcmp(a, "-radv")) radv = 1;
        else if (!strcmp(a, "-kernel") && i + 1 < argc) name = argv[++i];
        else if (!strcmp(a, "-fsoft-math")) o.soft_math = 1;
        else if (!strncmp(a, "-march=sm", 9)) sm = atoi(a + 9 + (a[9] == '_'));
        else if (!strcmp(a, "-o") && i + 1 < argc) out = argv[++i];
        else if (a[0] == '-' && a[1]) {
            opts = realloc(opts, strlen(opts) + strlen(a) + 4);
            strcat(strcat(strcat(opts, " '"), a), "'");
            if ((!strcmp(a, "-D") || !strcmp(a, "-I")) && i + 1 < argc) { opts = realloc(opts, strlen(opts) + strlen(argv[i + 1]) + 4); strcat(strcat(strcat(opts, " '"), argv[++i]), "'"); }
        } else if (in) { fputs("rhea: only one input file\n", stderr); return 1; }
        else in = a;
    }
    if (!in) { fputs(usage, stderr); return 1; }
    if (!(text = readfile(in, &size))) { fprintf(stderr, "rhea: cannot read '%s'\n", in); return 1; }
    if (rh_spirv_specs(text, size, NULL, 0) >= 0) {
        char *cl = rh_read_spirv(text, size, NULL, 0, &log);
        if (!cl) { if (log) fputs(log, stderr); return 1; }
        free(log); log = NULL;
        free(text); text = cl;
    }
    src = text;
    o.target = mode == 'p' || mode == 's' ? RH_GPU : RH_CPU;
    o.waves = o.target == RH_GPU;
    o.options = opts;
    if (mode == 'l') res = strdup(src);
    else if (mode == 'E') res = rh_preprocess(&o, src, &log);
    else {
        rh_Module *m = rh_compile(&o, &src, 1, &log);
        if (m && mode == 's') {
            rh_SpvTarget t = {1, 1, 1, 1, 1, 1, 256, 0};
            t.radv = radv;
            for (i = 0; i < m->nkernel && name && strcmp(name, m->kernel[i].name); i++) {}
            if (i == m->nkernel) fputs("rhea: there is no such kernel\n", stderr);
            else if (!rh_emit_spirv(m, i, &t, &spv)) { res = (char *)spv.code; n = spv.n * 4; }
            rh_free(m);
        } else if (m && mode == 'x') { /* only the bytes: objdump -D -b binary -m i386:x86-64 */
            rh_X64 x;
            rh_globals(m, NULL, 0);
            for (i = 0; i < m->nkernel; i++) if (!name || !strcmp(name, m->kernel[i].name)) {
                if (rh_emit_x64(m, i, lanes, lanes > 1 && !part, lanes == 8, 0, &x)) fprintf(stderr, "rhea: %s: %s\n", m->kernel[i].name, x.why); else { free(res); res = x.code; n = x.n; }
            }
            rh_free(m);
        } else if (m) { res = mode == 'p' ? rh_emit_ptx(m, sm) : rh_emit_c(m); rh_free(m); }
    }
    if (log) fputs(log, stderr);
    if (res && !n) n = strlen(res);
    if (res) {
        f = out ? fopen(out, "wb") : stdout;
        if (!f) fprintf(stderr, "rhea: cannot write '%s'\n", out);
        else { status = fwrite(res, 1, n, f) != n; if (out && fclose(f)) status = 1; }
    }
    free(res); free(log); free(text); free(opts);
    return status;
}
