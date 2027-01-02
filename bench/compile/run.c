/* How long do compilers take? See README.md in this directory; `just bench-compile` runs it.
   Each file in kernels/ is OpenCL C, CUDA or C, after the lines of opencl.h, cuda.h or c.h. */
#define _GNU_SOURCE
#define CL_TARGET_OPENCL_VERSION 120
#include <CL/cl.h>
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <math.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;
enum { N = 1024, GROUP = 64, MAXRUN = 21, NK = 9 };
static const char *const kernels[NK] = {"empty", "axpy", "mandel", "nbody", "stencil", "scan", "fft", "sha256", "many"};
static double budget = 0.25; /* seconds for each cell of a table, but at least 3 runs */
static const char *dir, *work;

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + 1e-9 * (double)t.tv_nsec; }
static int cmp(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }
static double median(double *v, int n) { qsort(v, (size_t)n, sizeof *v, cmp); return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2; }
static void die(const char *what, const char *of) { fprintf(stderr, "bench: %s %s\n", what, of); exit(1); }
static const char *env(const char *name) { const char *s = getenv(name); return s && *s ? s : NULL; }

static char *slurp(const char *path) {
    FILE *f = fopen(path, "rb");
    char *p;
    long n;
    if (!f) die("cannot read", path);
    fseek(f, 0, SEEK_END); n = ftell(f); rewind(f);
    p = calloc(1, (size_t)n + 1);
    if (!p || fread(p, 1, (size_t)n, f) != (size_t)n) die("cannot read", path);
    fclose(f);
    return p;
}
static char *text_of(const char *kernel, const char *prelude) {
    char a[600], b[600], *p, *q, *r;
    snprintf(a, sizeof a, "%s/%s", dir, prelude); snprintf(b, sizeof b, "%s/kernels/%s.k", dir, kernel);
    p = slurp(a); q = slurp(b);
    r = malloc(strlen(p) + strlen(q) + 1);
    strcat(strcpy(r, p), q);
    free(p); free(q);
    return r;
}

/* How many processor cores were busy with other programs since the last call. */
static double others(void) {
    static double lastbusy, lastown, lasttime;
    double busy, own = 0, t = now(), r;
    unsigned long long v[8] = {0};
    struct rusage u[2];
    FILE *f = fopen("/proc/stat", "r");
    int i;
    if (!f) return 0;
    if (fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu %llu", v, v + 1, v + 2, v + 3, v + 4, v + 5, v + 6, v + 7) != 8) v[0] = 0;
    fclose(f);
    busy = (double)(v[0] + v[1] + v[2] + v[5] + v[6]) / (double)sysconf(_SC_CLK_TCK);
    getrusage(RUSAGE_SELF, &u[0]); getrusage(RUSAGE_CHILDREN, &u[1]);
    for (i = 0; i < 2; i++) own += (double)(u[i].ru_utime.tv_sec + u[i].ru_stime.tv_sec) + 1e-6 * (double)(u[i].ru_utime.tv_usec + u[i].ru_stime.tv_usec);
    r = ((busy - lastbusy) - (own - lastown)) / (t - lasttime);
    lastbusy = busy; lastown = own; lasttime = t;
    return r;
}
static void quiet(void) { double o = others(); if (o > 1) printf("NOT RELIABLE: other programs kept %.1f processor cores busy meanwhile.\n", o); fflush(stdout); }

/* ---- commands ---- */

static int run(const char *cmd) { /* words separated by spaces; "then" between two commands; returns 0 if all went well */
    char buf[4096], *arg[128], *w;
    int n = 0, st;
    posix_spawn_file_actions_t fa;
    snprintf(buf, sizeof buf, "%s", cmd);
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0);
    if (!env("BENCH_VERBOSE")) posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    for (w = strtok(buf, " ");; w = strtok(NULL, " ")) {
        if (w && strcmp(w, "then")) { arg[n++] = w; continue; }
        arg[n] = NULL;
        { pid_t pid; if (posix_spawn(&pid, arg[0], &fa, NULL, arg, environ)) return 1; waitpid(pid, &st, 0); }
        if (!WIFEXITED(st) || WEXITSTATUS(st)) return 1;
        n = 0;
        if (!w) break;
    }
    posix_spawn_file_actions_destroy(&fa);
    return 0;
}

typedef struct { const char *name, *cmd, *ext; } Tool; /* in cmd, IN is the file without its ending */
typedef struct { double t[MAXRUN + 1], sum; int n, bad, skip; } Cell;
static FILE *csv;

static void expand(char *out, size_t cap, const char *cmd, const char *in) {
    size_t n = 0;
    while (*cmd && n + 1 < cap) if (!strncmp(cmd, "IN", 2)) { n += (size_t)snprintf(out + n, cap - n, "%s", in); cmd += 2; } else out[n++] = *cmd++;
    out[n < cap ? n : cap - 1] = 0;
}
static void header(const char *title, const char *const *name, int n) {
    int i;
    printf("\n%s\n\n%-10s", title, "");
    for (i = 0; i < n; i++) printf("%*s", (int)strlen(name[i]) > 9 ? (int)strlen(name[i]) + 2 : 11, name[i]);
    putchar('\n');
}
static void cell(const char *name, const char *table, const char *row, double *t, int n, int runs, int bad) {
    int w = (int)strlen(name) > 9 ? (int)strlen(name) + 2 : 11;
    double m;
    if (bad) { printf("%*s", w, "fails"); return; }
    if (!n) { printf("%*s", w, "-"); return; }
    m = median(t, n) * 1e3;
    printf("%*.*f", w, m < 100 ? 1 : 0, m);
    if (csv) fprintf(csv, "%s,%s,%s,%.3f,%.3f,%d\n", table, row, name, m, t[0] * 1e3, runs);
}
/* All tools on all files, in turns, so that a busy moment does not hit only one of them. */
static void commands(const char *title, const char *table, const Tool *tool, int nt, const char *const *file, int nf) {
    Cell *c = calloc((size_t)(nt * nf), sizeof *c);
    const char *names[32];
    int r, i, j, left = 1;
    for (r = 0; left && r <= MAXRUN; r++) for (left = 0, i = 0; i < nf; i++) for (j = 0; j < nt; j++) {
        Cell *k = &c[i * nt + j];
        char in[600], cmd[4096];
        double t;
        if (k->bad || (k->n >= 3 && k->sum > budget) || k->sum > 1e8) continue;
        if (!strcmp(file[i], "scan") && !strcmp(tool[j].ext, "c")) continue; /* no barriers in C */
        if (!strcmp(file[i], "empty") && strstr(tool[j].name, "simd")) continue; /* rhea wants a kernel there */
        if (strchr(file[i], '/')) snprintf(in, sizeof in, "%s", file[i]); else snprintf(in, sizeof in, "%s/%s", work, file[i]);
        expand(cmd, sizeof cmd, tool[j].cmd, in);
        t = now();
        if (run(cmd)) { k->bad = 1; continue; }
        t = now() - t;
        if (!r) { left = 1; if (t > 2) { k->t[k->n++] = t; k->sum = 1e9; } continue; } /* not counted, as files have to come from the disk, unless it takes long */
        k->t[k->n++] = t; k->sum += t; left = 1;
    }
    for (j = 0; j < nt; j++) names[j] = tool[j].name;
    header(title, names, nt);
    for (i = 0; i < nf; i++) {
        const char *s = strrchr(file[i], '/');
        printf("%-10s", s ? s + 1 : file[i]);
        for (j = 0; j < nt; j++) cell(names[j], table, s ? s + 1 : file[i], c[i * nt + j].t, c[i * nt + j].n, c[i * nt + j].n, c[i * nt + j].bad);
        putchar('\n');
    }
    quiet();
    free(c);
}

/* ---- within one process: from the source to results ---- */

typedef struct { double build, all; } Took;
static float input[N], output[N];
static int knames(const char *kernel, char name[64][16]) {
    int i;
    if (strcmp(kernel, "many")) { strcpy(name[0], kernel); return 1; }
    for (i = 0; i < 64; i++) snprintf(name[i], 16, "k%d%c%d", i / 16, 'a' + i / 4 % 4, i % 4);
    return 64;
}

static cl_context ctx; static cl_command_queue queue; static cl_device_id dev; static cl_mem bin, bout;
#define CL(x) do { cl_int e_ = (x); if (e_) { fprintf(stderr, "bench: %s: %d\n", #x, e_); exit(1); } } while (0)
static void cl_start(const char *want) {
    cl_platform_id p[8];
    cl_uint np, nd, i, j;
    cl_int e;
    CL(clGetPlatformIDs(8, p, &np));
    for (i = 0; i < np && !dev; i++) {
        cl_device_id d[8];
        if (clGetDeviceIDs(p[i], CL_DEVICE_TYPE_ALL, 8, d, &nd)) continue;
        for (j = 0; j < nd && !dev; j++) { char s[256]; clGetDeviceInfo(d[j], CL_DEVICE_NAME, sizeof s, s, NULL); if (!*want || strstr(s, want)) dev = d[j]; }
    }
    if (!dev) die("no device", want);
    ctx = clCreateContext(NULL, 1, &dev, NULL, NULL, &e); CL(e);
    queue = clCreateCommandQueue(ctx, dev, 0, &e); CL(e);
    bin = clCreateBuffer(ctx, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, sizeof input, input, &e); CL(e);
    bout = clCreateBuffer(ctx, CL_MEM_READ_WRITE, sizeof output, NULL, &e); CL(e);
}
static Took cl_once(const char *src, const char *kernel) {
    Took r;
    double t = now();
    char name[64][16];
    int i, n = knames(kernel, name), len = N;
    size_t g = N, l = GROUP;
    cl_int e;
    cl_kernel k[64];
    cl_program p = clCreateProgramWithSource(ctx, 1, &src, NULL, &e); CL(e);
    CL(clBuildProgram(p, 1, &dev, "", NULL, NULL));
    r.build = now() - t;
    for (i = 0; i < n; i++) {
        k[i] = clCreateKernel(p, name[i], &e); CL(e);
        CL(clSetKernelArg(k[i], 0, sizeof bout, &bout)); CL(clSetKernelArg(k[i], 1, sizeof bin, &bin)); CL(clSetKernelArg(k[i], 2, sizeof len, &len));
        CL(clEnqueueNDRangeKernel(queue, k[i], 1, NULL, &g, &l, 0, NULL, NULL));
    }
    CL(clFinish(queue));
    r.all = now() - t;
    CL(clEnqueueReadBuffer(queue, bout, CL_TRUE, 0, sizeof output, output, 0, NULL, NULL));
    for (i = 0; i < n; i++) clReleaseKernel(k[i]);
    clReleaseProgram(p);
    return r;
}

/* CUDA's compiler as a library, and the driver. Declared here, so that no toolkit is needed to build this. */
#define CUDA_FUNCTIONS(X) X(cuInit, (unsigned)) X(cuDeviceGet, (int *, int)) X(cuDevicePrimaryCtxRetain, (void **, int)) X(cuCtxSetCurrent, (void *)) \
    X(cuDeviceGetAttribute, (int *, int, int)) X(cuMemAlloc_v2, (unsigned long long *, size_t)) X(cuMemcpyHtoD_v2, (unsigned long long, const void *, size_t)) \
    X(cuMemcpyDtoH_v2, (void *, unsigned long long, size_t)) X(cuModuleLoadData, (void **, const void *)) X(cuModuleUnload, (void *)) \
    X(cuModuleGetFunction, (void **, void *, const char *)) X(cuCtxSynchronize, (void)) \
    X(cuLaunchKernel, (void *, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, void *, void **, void **))
#define NVRTC_FUNCTIONS(X) X(nvrtcCreateProgram, (void **, const char *, const char *, int, const char *const *, const char *const *)) \
    X(nvrtcCompileProgram, (void *, int, const char *const *)) X(nvrtcGetCUBINSize, (void *, size_t *)) X(nvrtcGetCUBIN, (void *, char *)) \
    X(nvrtcGetProgramLog, (void *, char *)) X(nvrtcDestroyProgram, (void **))
#define DECLARE(f, args) static int (*f) args;
CUDA_FUNCTIONS(DECLARE) NVRTC_FUNCTIONS(DECLARE)
static char arch[32];
static unsigned long long cin, cout;
#define CU(x) do { int e_ = (x); if (e_) { fprintf(stderr, "bench: %s: %d\n", #x, e_); exit(1); } } while (0)
static void cu_start(const char *nvrtc) {
    void *a = dlopen("libcuda.so.1", RTLD_NOW), *b = dlopen(nvrtc, RTLD_NOW), *c;
    int d, major, minor;
    if (!a) a = dlopen("/run/opengl-driver/lib/libcuda.so.1", RTLD_NOW);
    if (!a || !b) die("cannot load CUDA:", dlerror());
#define LOAD(f, args) if (!(f = (int (*) args)dlsym(a, #f))) die("no", #f);
    CUDA_FUNCTIONS(LOAD)
#undef LOAD
#define LOAD(f, args) if (!(f = (int (*) args)dlsym(b, #f))) die("no", #f);
    NVRTC_FUNCTIONS(LOAD)
    CU(cuInit(0)); CU(cuDeviceGet(&d, 0)); CU(cuDevicePrimaryCtxRetain(&c, d)); CU(cuCtxSetCurrent(c));
    CU(cuDeviceGetAttribute(&major, 75, d)); CU(cuDeviceGetAttribute(&minor, 76, d)); /* the version of the processor */
    snprintf(arch, sizeof arch, "-arch=sm_%d%d", major, minor);
    CU(cuMemAlloc_v2(&cin, sizeof input)); CU(cuMemAlloc_v2(&cout, sizeof output)); CU(cuMemcpyHtoD_v2(cin, input, sizeof input));
}
static Took cu_once(const char *src, const char *kernel) {
    Took r;
    double t = now();
    char name[64][16], *code;
    const char *opt[1];
    int i, n = knames(kernel, name), len = N;
    size_t size;
    void *p, *m, *f, *arg[3];
    opt[0] = arch; arg[0] = &cout; arg[1] = &cin; arg[2] = &len;
    CU(nvrtcCreateProgram(&p, src, "kernel.cu", 0, NULL, NULL));
    if (nvrtcCompileProgram(p, 1, opt)) { char *log = calloc(1, 1 << 20); nvrtcGetProgramLog(p, log); die("nvrtc:", log); }
    CU(nvrtcGetCUBINSize(p, &size));
    code = malloc(size);
    CU(nvrtcGetCUBIN(p, code));
    CU(cuModuleLoadData(&m, code));
    r.build = now() - t;
    for (i = 0; i < n; i++) { CU(cuModuleGetFunction(&f, m, name[i])); CU(cuLaunchKernel(f, N / GROUP, 1, 1, GROUP, 1, 1, 0, NULL, arg, NULL)); }
    CU(cuCtxSynchronize());
    r.all = now() - t;
    CU(cuMemcpyDtoH_v2(output, cout, sizeof output));
    nvrtcDestroyProgram(&p); cuModuleUnload(m); free(code);
    return r;
}

static int check(const char *kernel, const float *want) { /* a few results may differ, where rounding decides about a branch */
    int i, bad = 0;
    for (i = 0; i < N; i++) if (!(fabsf(output[i] - want[i]) <= 1e-3f * fabsf(want[i]) + 1e-2f)) bad++;
    if (bad > N / 50) fprintf(stderr, "bench: %s: %d of %d results are wrong\n", kernel, bad, N);
    return bad > N / 50;
}
/* The child process for one implementation. Prints "kernel build all runs bad" for each kernel. */
static int jit(const char *kind, const char *what) {
    int i, j, cuda = !strcmp(kind, "nvrtc");
    char path[600];
    for (i = 0; i < N; i++) input[i] = (float)((i * 7919) % 1000) * 0.001f;
    if (cuda) cu_start(what); else cl_start(what);
    for (i = 1; i < NK; i++) {
        char *text = text_of(kernels[i], cuda ? "cuda.h" : "opencl.h"), *src = malloc(strlen(text) + 64);
        double b[MAXRUN], a[MAXRUN], sum = 0;
        float want[N];
        FILE *f;
        snprintf(path, sizeof path, "%s/%s.want", work, kernels[i]);
        if (!(f = fopen(path, "rb")) || fread(want, sizeof want, 1, f) != 1) die("cannot read", path);
        fclose(f);
        for (j = -1; j < MAXRUN && (j < 3 || sum < budget); j++) { /* the first one is not counted: drivers still load parts of themselves */
            Took t;
            sprintf(src, "#define SALT %d.%06de-30f\n", 1 + (int)(getpid() % 9), (int)((unsigned long long)(now() * 1e6) % 1000000));
            strcat(src, text);
            t = cuda ? cu_once(src, kernels[i]) : cl_once(src, kernels[i]);
            if (j >= 0) { b[j] = t.build; a[j] = t.all; sum += t.all; }
        }
        printf("%s %.9f %.9f %d %d\n", kernels[i], median(b, j), median(a, j), j, check(kernels[i], want));
        fflush(stdout);
        free(text); free(src);
    }
    return 0;
}

static void reference(const char *gcc) { /* the results, from the C version and gcc; plain C has no scan */
    int i, j;
    for (i = 0; i < N; i++) input[i] = (float)((i * 7919) % 1000) * 0.001f;
    for (i = 1; i < NK; i++) {
        char cmd[2000], path[600], name[64][16];
        FILE *f;
        int n = knames(kernels[i], name);
        if (!strcmp(kernels[i], "scan")) for (j = 0; j < N; j++) output[j] = input[j] + (j % GROUP ? output[j - 1] : 0);
        else {
            void *h;
            void (*fn)(float *, const float *, int);
            snprintf(path, sizeof path, "%s/%s.so", work, kernels[i]);
            snprintf(cmd, sizeof cmd, "%s -O2 -w -shared -fPIC %s/%s.c -o %s -lm", gcc, work, kernels[i], path);
            if (system(cmd) || !(h = dlopen(path, RTLD_NOW)) || !(fn = (void (*)(float *, const float *, int))dlsym(h, name[n - 1]))) die("cannot build", path);
            fn(output, input, N);
        }
        snprintf(path, sizeof path, "%s/%s.want", work, kernels[i]);
        if (!(f = fopen(path, "wb")) || fwrite(output, sizeof output, 1, f) != 1) die("cannot write", path);
        fclose(f);
    }
}

typedef struct { const char *name, *vendors, *kind, *what, *env, *val; } Impl; /* vendors: for the ICD loader; what: part of the device's name */
static void in_process(const char *self, const Impl *im, int n) {
    static Took r[16][NK];
    static int runs[16][NK], bad[16][NK];
    const char *names[16];
    int i, j, k;
    for (i = 0; i < n; i++) {
        char cmd[2000], line[200], name[32];
        double b, a;
        FILE *p;
        names[i] = im[i].name;
        snprintf(cmd, sizeof cmd, "OCL_ICD_VENDORS='%s' %s=%s RHEA_CACHE=0 CUDA_CACHE_DISABLE=1 __GL_SHADER_DISK_CACHE=0 MESA_SHADER_CACHE_DISABLE=true POCL_KERNEL_CACHE=0 '%s' -jit %s '%s'",
                 im[i].vendors, im[i].env, im[i].val, self, im[i].kind, im[i].what);
        if (!(p = popen(cmd, "r"))) continue;
        while (fgets(line, sizeof line, p)) if (sscanf(line, "%31s %lf %lf %d %d", name, &b, &a, &j, &k) == 5)
            { int q; for (q = 0; q < NK; q++) if (!strcmp(name, kernels[q])) { r[i][q].build = b; r[i][q].all = a; runs[i][q] = j; bad[i][q] = k; } }
        if (pclose(p)) for (j = 0; j < NK; j++) if (!runs[i][j]) bad[i][j] = 1;
    }
    header("In one process, as a JIT: from the source until every kernel in it has run once (ms)", names, n);
    for (j = 1; j < NK; j++) { printf("%-10s", kernels[j]); for (i = 0; i < n; i++) cell(names[i], "jit", kernels[j], &r[i][j].all, runs[i][j] ? 1 : 0, runs[i][j], bad[i][j]); putchar('\n'); }
    header("  .. of this clBuildProgram alone; some implementations do most of the work later (ms)", names, n);
    for (j = 1; j < NK; j++) { printf("%-10s", kernels[j]); for (i = 0; i < n; i++) cell(names[i], "jit-build", kernels[j], &r[i][j].build, runs[i][j] ? 1 : 0, runs[i][j], bad[i][j]); putchar('\n'); }
    quiet();
}

/* ---- thea: programs and C files of a real project ---- */

enum { NSAMPLE = 60, NFILE = 200 };
static int byname(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }
static int list(const char *from, const char *end, char **out, int max) { /* the files whose names end so, sorted */
    DIR *d = opendir(from);
    struct dirent *e;
    int n = 0;
    if (!d) return 0;
    while ((e = readdir(d)) && n < max) { size_t l = strlen(e->d_name), m = strlen(end); if (l > m && !strcmp(e->d_name + l - m, end)) { out[n] = malloc(strlen(from) + l + 3); sprintf(out[n++], "%s/%s", from, e->d_name); } }
    closedir(d);
    qsort(out, (size_t)n, sizeof *out, byname);
    return n;
}
/* Some of the captured programs: at the same distances in the order of their names, without those that are there twice. */
static int sample(const char *from, char **text, char **opt) {
    static char *all[20000], *src[20000];
    int n = list(from, ".cl", all, 20000), m = 0, i, j, k;
    for (i = 0; i < n; i++) {
        char *s = slurp(all[i]), *o, *t;
        strcpy(all[i] + strlen(all[i]) - 3, ".opt"); o = slurp(all[i]);
        t = malloc(strlen(s) + strlen(o) + 2); sprintf(t, "%s\n%s", o, s); /* the options are the first line */
        free(s); free(o);
        for (j = 0; j < m && strcmp(src[j], t); j++) {}
        if (j < m) free(t); else src[m++] = t;
    }
    k = m < NSAMPLE ? m : NSAMPLE;
    for (i = 0; i < k; i++) { char *s = src[(long)i * m / k], *e = strchr(s, '\n'); *e = 0; opt[i] = s; text[i] = e + 1; }
    return k;
}
/* The child process for one implementation: builds each program three times. Prints "number ms ms_create bad"; with kernels, as some compile only then. */
static int builds(const char *what, const char *from) {
    char *text[NSAMPLE], *opt[NSAMPLE];
    int n = sample(from, text, opt), i, j;
    cl_start(what);
    for (i = -1; i < n; i++) { /* the first one is not counted */
        int q = i < 0 ? 0 : i, bad = 0;
        double t[3];
        char *src = malloc(strlen(text[q]) + 64);
        for (j = 0; j < 3; j++) {
            cl_int e;
            const char *s = src;
            cl_program p;
            cl_kernel k[64];
            cl_uint nk = 0;
            sprintf(src, "#define SALT %d.%06de-30f\n%s", 1 + (int)(getpid() % 9), (int)((unsigned long long)(now() * 1e6) % 1000000), text[q]);
            t[j] = now();
            p = clCreateProgramWithSource(ctx, 1, &s, NULL, &e); CL(e);
            if ((e = clBuildProgram(p, 1, &dev, opt[q], NULL, NULL)) != 0) {
                char log[3000] = "";
                bad = 1;
                if (env("BENCH_VERBOSE")) { clGetProgramBuildInfo(p, dev, CL_PROGRAM_BUILD_LOG, sizeof log, log, NULL); fprintf(stderr, "program %d: %s\n", q, log); }
            } else if (!clCreateKernelsInProgram(p, 64, k, &nk)) while (nk) clReleaseKernel(k[--nk]);
            t[j] = now() - t[j];
            clReleaseProgram(p);
            if (bad) break;
        }
        if (i >= 0) { printf("%d %.9f %d\n", i, bad ? 0 : median(t, 3), bad); fflush(stdout); }
        free(src);
    }
    return 0;
}
static void real_programs(const char *self, const Impl *im, int n, const char *const *from) {
    int i, j, k, some = 0;
    printf("\nOpenCL programs of thea, built in one process (ms). Each row: %d different programs that its tests build\n\n%-18s%10s%10s%10s%10s%10s\n", NSAMPLE, "", "median", "least", "most", "together", "failed");
    for (i = 0; i < n; i++) {
        char cmd[2400], line[200];
        double t[NSAMPLE], v, sum = 0;
        int m = 0, bad = 0;
        FILE *p;
        snprintf(cmd, sizeof cmd, "OCL_ICD_VENDORS='%s' %s=%s RHEA_CACHE=0 CUDA_CACHE_DISABLE=1 __GL_SHADER_DISK_CACHE=0 MESA_SHADER_CACHE_DISABLE=true POCL_KERNEL_CACHE=0 '%s' -build '%s' '%s'",
                 im[i].vendors, im[i].env, im[i].val, self, im[i].what, from[i]);
        if (!(p = popen(cmd, "r"))) continue;
        while (fgets(line, sizeof line, p)) if (sscanf(line, "%d %lf %d", &j, &v, &k) == 3) { if (k) bad++; else { t[m++] = v * 1e3; sum += v * 1e3; } }
        pclose(p);
        if (!m) { printf("%-18s%10s\n", im[i].name, "-"); continue; }
        some = 1;
        v = median(t, m);
        printf("%-18s%10.1f%10.1f%10.1f%10.0f%10d\n", im[i].name, v, t[0], t[m - 1], sum, bad);
        if (csv) fprintf(csv, "thea-opencl,%d programs,%s,%.3f,%.3f,3\n", m, im[i].name, v, t[0]);
        fflush(stdout);
    }
    if (some) quiet();
}
static void real_files(const Tool *t, int nt, const char *from) { /* all C files, one after the other, each a new process */
    char *file[NFILE];
    int n = list(from, ".c", file, NFILE), i, j, r;
    Cell *c = calloc((size_t)nt, sizeof *c);
    const char *names[16];
    if (!n) return;
    for (r = 0; r < 4; r++) for (j = 0; j < nt; j++) {
        double s = now();
        if (c[j].bad || (c[j].n && c[j].sum > 3)) continue;
        for (i = 0; i < n && !c[j].bad; i++) { char cmd[4096]; expand(cmd, sizeof cmd, t[j].cmd, file[i]); if (run(cmd)) { c[j].bad = 1; if (env("BENCH_VERBOSE")) fprintf(stderr, "%s fails: %s\n", t[j].name, file[i]); } }
        s = now() - s;
        if (r || s > 2) { c[j].t[c[j].n++] = s; c[j].sum += s; }
    }
    for (j = 0; j < nt; j++) names[j] = t[j].name;
    { char title[200]; snprintf(title, sizeof title, "The C files of thea's library (%d files), one after the other (ms)", n); header(title, names, nt); }
    printf("%-10s", "thea");
    for (j = 0; j < nt; j++) cell(names[j], "thea-c", "thea", c[j].t, c[j].n, c[j].n, c[j].bad);
    putchar('\n');
    quiet();
    free(c);
}

static char *fmt(const char *f, const char *a, const char *b, const char *c) { char *p = malloc(4000); snprintf(p, 4000, f, a, b ? b : "", c ? c : ""); return p; }

int main(int argc, char **argv) {
    const char *rhea = env("BENCH_RHEA"), *gcc = env("BENCH_GCC"), *clang = env("BENCH_CLANG"), *tcc = env("BENCH_TCC"), *rcc = env("BENCH_RCC"), *nvcc = env("BENCH_NVCC"),
        *ptxas = env("BENCH_PTXAS"), *nvrtc = env("BENCH_NVRTC"), *pocl = env("BENCH_POCL"), *nvidia = env("BENCH_NVIDIA_OPENCL"), *inc = env("BENCH_LIBC_INCLUDE"), *vendors = env("BENCH_RHEA_VENDORS"), *sm = env("BENCH_SM"),
        *part = env("BENCH_PARTS"); /* g: GPU code, c: C, j: JIT, t: thea */
    Tool t[16];
    Impl im[16];
    int n = 0, i;
    char path[600];
    if (!(dir = env("BENCH_DIR")) || !(work = env("BENCH_WORK"))) die("run it with", "just bench-compile");
    if (env("BENCH_BUDGET")) budget = atof(env("BENCH_BUDGET"));
    if (argc == 4 && !strcmp(argv[1], "-jit")) return jit(argv[2], argv[3]);
    if (argc == 4 && !strcmp(argv[1], "-build")) return builds(argv[2], argv[3]);
    if (!rhea || !gcc) die("rhea and gcc are needed;", "run it with `just bench-compile`");
    if (!sm) sm = "sm_89";
    if (!part) part = "gcjt";
    mkdir(work, 0777);
    snprintf(path, sizeof path, "%s/times.csv", work);
    if ((csv = fopen(path, "w"))) fputs("table,program,compiler,median_ms,least_ms,runs\n", csv);
    for (i = 0; i < NK; i++) {
        static const char *const as[3][2] = {{"opencl.h", "cl"}, {"cuda.h", "cu"}, {"c.h", "c"}};
        int j;
        for (j = 0; j < 3; j++) { char *s = text_of(kernels[i], as[j][0]); FILE *f; snprintf(path, sizeof path, "%s/%s.%s", work, kernels[i], as[j][1]); if (!(f = fopen(path, "w"))) die("cannot write", path); fputs(s, f); fclose(f); free(s); }
    }
    others();
#define TOOL(nm, ex, ...) (t[n].name = nm, t[n].ext = ex, t[n++].cmd = fmt(__VA_ARGS__))
    if (strchr(part, 'g')) {
        TOOL("rhea:ptx", "cl", "%s -emit-ptx -march=%s IN.cl -o IN.r.ptx", rhea, sm, NULL);
        if (clang) TOOL("clang-O2:ptx", "cl", "%s -x cl -cl-std=CL3.0 --target=nvptx64 -O2 -S IN.cl -o IN.c.ptx", clang, NULL, NULL);
        if (nvcc) TOOL("nvcc:ptx", "cu", "%s -arch=%s -ptx IN.cu -o IN.n.ptx", nvcc, sm, NULL);
        if (ptxas) { char *a = fmt("%s -emit-ptx -march=%s IN.cl -o IN.r.ptx", rhea, sm, NULL); TOOL("rhea+ptxas:code", "cl", "%s then %s -arch=%s IN.r.ptx -o IN.r.cubin", a, ptxas, sm); }
        if (nvcc) { TOOL("nvcc:code", "cu", "%s -arch=%s -cubin IN.cu -o IN.n.cubin", nvcc, sm, NULL); TOOL("nvcc-Ofc:code", "cu", "%s -arch=%s -Ofc max -cubin IN.cu -o IN.o.cubin", nvcc, sm, NULL); }
        commands("From a file to code for the GPU, each time a new process (ms). ptx: NVIDIA's assembly; code: machine code", "gpu", t, n, kernels, NK);
    }
    if (strchr(part, 'c')) {
        n = 0;
        TOOL("rhea:simd", "cl", "%s -emit-x64 IN.cl -o IN.r.bin", rhea, NULL, NULL);
        TOOL("rhea-O0", "c", "%s -O0 -w -c IN.c -o IN.r0.o", rhea, NULL, NULL);
        TOOL("rhea-O2", "c", "%s -O2 -w -c IN.c -o IN.r2.o", rhea, NULL, NULL);
        if (tcc) TOOL("tcc", "c", "%s -w -c IN.c -o IN.t.o", tcc, NULL, NULL);
        if (rcc) TOOL("rcc-O2", "c", "%s -O2 -w -c IN.c -o IN.rcc.o", rcc, NULL, NULL);
        TOOL("gcc-O0", "c", "%s -O0 -w -c IN.c -o IN.g0.o", gcc, NULL, NULL);
        TOOL("gcc-O2", "c", "%s -O2 -w -c IN.c -o IN.g2.o", gcc, NULL, NULL);
        if (clang) { TOOL("clang-O0", "c", "%s -O0 -w -c IN.c -o IN.c0.o", clang, NULL, NULL); TOOL("clang-O2", "c", "%s -O2 -w -c IN.c -o IN.c2.o", clang, NULL, NULL); }
        commands("From a file to code for the CPU, each time a new process (ms). simd: the OpenCL version, for AVX-512; else plain C", "cpu", t, n, kernels, NK);
        if (env("BENCH_BIG")) { /* a large C program that includes system headers */
            const char *big[1];
            char *flags = fmt("-w %s", env("BENCH_BIG_FLAGS") ? env("BENCH_BIG_FLAGS") : "", NULL, NULL), *sys = fmt("%s -isystem %s", flags, inc ? inc : "/usr/include", NULL);
            big[0] = env("BENCH_BIG");
            n = 0;
#define BIG(nm, c, level, fl) (t[n].name = nm, t[n].ext = "-", t[n++].cmd = fmt("%s " level " %s -c IN -o %s/big.o", c, fl, work))
            BIG("rhea-O0", rhea, "-O0", flags); BIG("rhea-O2", rhea, "-O2", flags);
            if (tcc) BIG("tcc", tcc, "", sys);
            if (rcc) BIG("rcc-O2", rcc, "-O2", flags);
            BIG("gcc-O0", gcc, "-O0", sys); BIG("gcc-O2", gcc, "-O2", sys);
            if (clang) { BIG("clang-O0", clang, "-O0", sys); BIG("clang-O2", clang, "-O2", sys); }
            commands("A large C file with system headers: rhea's own compiler (ms)", "big", t, n, big, 1);
        }
    }
    if (strchr(part, 'j')) {
        n = 0;
        reference(env("BENCH_GCC_WRAPPED") ? env("BENCH_GCC_WRAPPED") : gcc);
        others();
#define IMPL(nm, v, k, w, e, x) (im[n].name = nm, im[n].vendors = v, im[n].kind = k, im[n].what = w, im[n].env = e, im[n++].val = x)
        if (vendors) {
            IMPL("rhea:cpu", vendors, "opencl", "", "RHEA_DEVICES", "cpu");
            if (pocl) IMPL("pocl:cpu", pocl, "opencl", "", "POCL_DEVICES", "cpu");
            IMPL("rhea:vulkan", vendors, "opencl", "NVIDIA", "RHEA_GPU", "vulkan");
            IMPL("rhea:cuda", vendors, "opencl", "NVIDIA", "RHEA_GPU", "cuda");
        }
        if (nvidia) IMPL("nvidia:opencl", nvidia, "opencl", "", "BENCH_X", "1");
        if (nvrtc) IMPL("nvidia:nvrtc", "", "nvrtc", nvrtc, "BENCH_X", "1");
        if (vendors) IMPL("rhea:radeon", vendors, "opencl", "RADV", "RHEA_GPU", "vulkan");
        in_process(argv[0], im, n);
    }
    if (strchr(part, 't') && env("BENCH_THEA")) {
        const char *thea = env("BENCH_THEA"), *gpu = fmt("%s/thea-gpu", work, NULL, NULL), *cpu = fmt("%s/thea-cpu", work, NULL, NULL), *from[16];
        char *flags = fmt("-w -fPIC -std=gnu11 -I%s/include -I%s/src -I%s/build/rcc/gen", thea, thea, thea), *sys;
        others();
        n = 0;
        if (vendors) {
            from[n] = gpu; IMPL("rhea:vulkan *", vendors, "", "NVIDIA", "RHEA_GPU", "vulkan");
            from[n] = gpu; IMPL("rhea:cuda", vendors, "", "NVIDIA", "RHEA_GPU", "cuda");
        }
        if (nvidia) { from[n] = gpu; IMPL("nvidia:opencl", nvidia, "", "", "BENCH_X", "1"); }
        if (vendors) { from[n] = cpu; IMPL("rhea:cpu", vendors, "", "", "RHEA_DEVICES", "cpu"); }
        if (pocl) { from[n] = cpu; IMPL("pocl:cpu *", pocl, "", "", "POCL_DEVICES", "cpu"); }
        real_programs(argv[0], im, n, from);
        puts("* The driver, or pocl, makes the machine code only when a kernel is launched, which is not counted here.");
        others();
        flags = fmt("%s -I%s", flags, env("BENCH_CL_HEADERS"), NULL); sys = fmt("%s -isystem %s", flags, inc ? inc : "/usr/include", NULL);
        n = 0;
#define FILES(nm, c, level, fl) (t[n].name = nm, t[n].ext = "c", t[n++].cmd = fmt("%s " level " %s -c IN -o %s/thea.o", c, fl, work))
        FILES("rhea-O0", rhea, "-O0", flags); FILES("rhea-O2", rhea, "-O2", flags);
        if (tcc) FILES("tcc", tcc, "", sys);
        if (rcc) FILES("rcc-O2", rcc, "-O2 -U__SSE__ -U__SSE2__", flags);
        FILES("gcc-O0", gcc, "-O0", sys); FILES("gcc-O2", gcc, "-O2", sys);
        if (clang) { FILES("clang-O0", clang, "-O0", sys); FILES("clang-O2", clang, "-O2", sys); }
        real_files(t, n, fmt("%s/src", thea, NULL, NULL));
    }
    if (csv) { fclose(csv); printf("\nThe medians are of 3 to %d runs, or 1 if that takes more than 2 s. All numbers: %s/times.csv\n", MAXRUN, work); }
    return 0;
}
