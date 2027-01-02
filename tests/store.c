/* Compiled kernels are kept on the disk and found again: the program runs itself several times with the same
   directory, and each time has to get the same answers, also when somebody spoiled the files in between. */
#include "test.h"
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>

static const char *const source =
    "constant int table[4] = {3, 1, 4, 1}; constant float halves[3] = {0.5f, 1.5f, 2.5f};\n"
    "typedef struct { int a; float b; } Pair;\n"
    "kernel __attribute__((work_group_size_hint(8, 1, 1))) void plain(global int *x, const int k) { size_t i = get_global_id(0); x[i] = table[i & 3] * k + (int)i; }\n"
    "kernel void turn(global float *y, local float *t, Pair p) {\n"
    "    size_t i = get_local_id(0), n = get_local_size(0); t[i] = (float)get_global_id(0) * halves[get_global_id(0) % 3]; barrier(CLK_LOCAL_MEM_FENCE);\n"
    "    y[get_global_id(0)] = t[n - 1 - i] + p.b * (float)p.a + ADD; }\n"
    "kernel void say(global int *x) { if (get_global_id(0) == 2) printf(\"said %d %s\\n\", x[2], \"here\"); x[get_global_id(0)]++; }\n"
    "kernel void halving(global int *x) { uint n = (uint)x[get_global_id(0)], c = 0; while (n) { c += n & 1; n >>= 1; } x[get_global_id(0)] = (int)c; }\n";
static const char *const kept =
    "global int total = 5; global int *global place = &total;\n"
    "kernel void more(global int *x) { *place += 2; x[0] = total; }\n";

static void run_all(float add, int odd) { /* odd: also group sizes that leave a rest, which need more code on the CPU */
    static const size_t locals[] = {16, 7, 1};
    char options[64];
    cl_program p;
    cl_kernel k;
    cl_mem x, y;
    int ix[112], c = 7, r, i, bad = 0;
    float fy[112];
    struct { int a; float b; } pair = {3, 0.25f};
    char text[200];
    size_t n = 112, got = 0;
    cl_uint args;
    sprintf(options, "-DADD=%.1ff -cl-kernel-arg-info", add);
    p = build(source, options);
    OK(clGetProgramInfo(p, CL_PROGRAM_KERNEL_NAMES, sizeof text, text, &got)); CHECK(!strcmp(text, "plain;turn;say;halving"));
    for (r = 0; r < (odd ? 3 : 1); r++) {
        k = kernel(p, "plain");
        OK(clGetKernelInfo(k, CL_KERNEL_NUM_ARGS, sizeof args, &args, NULL)); IS(args, 2);
        OK(clGetKernelInfo(k, CL_KERNEL_ATTRIBUTES, sizeof text, text, NULL)); CHECK(strstr(text, "work_group_size_hint(8") != NULL);
        OK(clGetKernelArgInfo(k, 1, CL_KERNEL_ARG_NAME, sizeof text, text, NULL)); CHECK(!strcmp(text, "k"));
        OK(clGetKernelArgInfo(k, 0, CL_KERNEL_ARG_TYPE_NAME, sizeof text, text, NULL)); CHECK(!strcmp(text, "int*"));
        x = buffer(sizeof ix, NULL); y = buffer(sizeof fy, NULL);
        OK(clSetKernelArg(k, 0, sizeof x, &x)); OK(clSetKernelArg(k, 1, 4, &c));
        OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, &locals[r], 0, NULL, NULL));
        OK(clEnqueueReadBuffer(Q, x, CL_TRUE, 0, sizeof ix, ix, 0, NULL, NULL));
        for (i = 0; i < 112; i++) bad += ix[i] != "\3\1\4\1"[i & 3] * c + i;
        IS(bad, 0);
        OK(clReleaseKernel(k));
        k = kernel(p, "halving");
        OK(clSetKernelArg(k, 0, sizeof x, &x));
        OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, &locals[r], 0, NULL, NULL));
        OK(clEnqueueReadBuffer(Q, x, CL_TRUE, 0, sizeof ix, ix, 0, NULL, NULL));
        for (i = 0; i < 112; i++) bad += ix[i] != __builtin_popcount("\3\1\4\1"[i & 3] * c + i);
        IS(bad, 0);
        OK(clReleaseKernel(k));
        k = kernel(p, "turn");
        OK(clSetKernelArg(k, 0, sizeof y, &y)); OK(clSetKernelArg(k, 1, locals[r] * 4, NULL)); OK(clSetKernelArg(k, 2, sizeof pair, &pair));
        OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, &locals[r], 0, NULL, NULL));
        OK(clEnqueueReadBuffer(Q, y, CL_TRUE, 0, sizeof fy, fy, 0, NULL, NULL));
        for (i = 0; i < 112; i++) { int L = (int)locals[r], g = i / L * L, from = g + L - 1 - (i - g); bad += fy[i] != (float)from * ((float)(from % 3) + 0.5f) + 0.75f + add; }
        IS(bad, 0);
        OK(clReleaseKernel(k));
        k = kernel(p, "say");
        fflush(stdout);
        OK(clSetKernelArg(k, 0, sizeof x, &x));
        OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, &locals[r], 0, NULL, NULL));
        OK(clFinish(Q));
        OK(clReleaseKernel(k)); OK(clReleaseMemObject(x)); OK(clReleaseMemObject(y));
    }
    OK(clReleaseProgram(p));
    for (r = 0; r < 2; r++) { /* variables begin anew with every program */
        p = build(kept, "-cl-std=CL3.0"); k = kernel(p, "more"); x = buffer(4, NULL); n = 1;
        OK(clSetKernelArg(k, 0, sizeof x, &x));
        OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, NULL, 0, NULL, NULL)); OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, NULL, 0, NULL, NULL));
        OK(clEnqueueReadBuffer(Q, x, CL_TRUE, 0, 4, ix, 0, NULL, NULL)); IS(ix[0], 9);
        OK(clReleaseKernel(k)); OK(clReleaseMemObject(x)); OK(clReleaseProgram(p));
    }
}

static void binaries(void) { /* a binary still has all that it takes to build it anywhere */
    cl_program p = build(source, "-DADD=1.0f"), q;
    size_t n, one = 4;
    unsigned char *code;
    cl_int st, e;
    cl_kernel k;
    cl_mem x = buffer(16, NULL);
    int c = 2, v[4];
    OK(clGetProgramInfo(p, CL_PROGRAM_BINARY_SIZES, sizeof n, &n, NULL)); CHECK(n > strlen(source) / 2);
    code = malloc(n); OK(clGetProgramInfo(p, CL_PROGRAM_BINARIES, sizeof code, &code, NULL));
    q = clCreateProgramWithBinary(C, 1, &D, &n, (const unsigned char **)&code, &st, &e); OK(e); OK(st); OK(clBuildProgram(q, 1, &D, NULL, NULL, NULL));
    k = kernel(q, "plain");
    OK(clSetKernelArg(k, 0, sizeof x, &x)); OK(clSetKernelArg(k, 1, 4, &c)); OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &one, NULL, 0, NULL, NULL));
    OK(clEnqueueReadBuffer(Q, x, CL_TRUE, 0, 16, v, 0, NULL, NULL)); IS(v[2], 10);
    free(code); OK(clReleaseKernel(k)); OK(clReleaseMemObject(x)); OK(clReleaseProgram(p)); OK(clReleaseProgram(q));
}

static void many(int from) {
    char s[200];
    int i;
    for (i = from; i < from + 80; i++) { sprintf(s, "kernel void f(global int *x) { x[0] = %d; }", i); OK(clReleaseProgram(build(s, ""))); }
}

static char dir[200];
static int files(off_t *size, int spoil) { /* counts the entries; spoil 1: changes a byte of each, 2: cuts them, 3: removes all */
    DIR *d = opendir(dir);
    struct dirent *e;
    int n = 0;
    *size = 0;
    while (d && (e = readdir(d)) != NULL) {
        char path[500];
        struct stat st;
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        if (e->d_name[0] == '.' || stat(path, &st)) continue;
        if (spoil == 3) { unlink(path); continue; }
        if (strlen(e->d_name) != 32) { CHECK(!strcmp(e->d_name, "cleaned")); continue; }
        n++; *size += st.st_size;
        if (spoil == 1) { int f = open(path, O_RDWR); char c; CHECK(pread(f, &c, 1, st.st_size * (n % 7) / 7 + 3) == 1); c ^= 0x10; CHECK(pwrite(f, &c, 1, st.st_size * (n % 7) / 7 + 3) == 1); close(f); }
        if (spoil == 2) CHECK(!truncate(path, st.st_size * (n % 5) / 5));
    }
    if (d) closedir(d);
    return n;
}

static const char *self;
static int again(const char *mode, int *said) { /* runs this program in another mode; returns how many programs it found */
    static char all[100000];
    char cmd[700], line[1000];
    FILE *f;
    size_t n = 0;
    int found = 0, r;
    *said = 0;
    snprintf(cmd, sizeof cmd, "RHEA_DEBUG=1 RHEA_CACHE_DIR='%s' '%s' %s 2>&1", dir, self, mode);
    if (!(f = popen(cmd, "r"))) { CHECK(0); return 0; }
    while (fgets(line, sizeof line, f)) {
        if (strstr(line, "from the cache")) { found++; continue; }
        if (!strncmp(line, "said ", 5)) *said += !strcmp(line, "said 4 here\n");
        if (n + strlen(line) < sizeof all) { strcpy(all + n, line); n += strlen(line); }
    }
    r = pclose(f);
    if (WEXITSTATUS(r) == 77) { puts("skipped: there is no such device"); exit(77); }
    IS(r, 0);
    if (r) printf("the output of '%s':\n%s\n", mode, all);
    return found;
}

int main(int argc, char **argv) {
    off_t size, full;
    int n, said, i;
    self = argv[0];
    if (argc > 1) {
        setenv("RHEA_CACHE", strcmp(argv[1], "off") ? "1" : "0", 1);
        start();
        if (!strcmp(argv[1], "plain") || !strcmp(argv[1], "off")) run_all(1, 0);
        if (!strcmp(argv[1], "odd")) run_all(1, 1);
        if (!strcmp(argv[1], "other")) run_all(2, 0);
        if (!strcmp(argv[1], "binary")) binaries();
        if (!strcmp(argv[1], "many")) many(0);
        return finish();
    }
    snprintf(dir, sizeof dir, "/tmp/rhea-store-%d", (int)getpid());
    IS(again("off", &said), 0); IS(files(&size, 0), 0); IS(said, 1);
    IS(again("plain", &said), 1); IS(files(&size, 0), 2); IS(said, 1); /* the second of two equal programs is found at once */
    IS(again("plain", &said), 3); IS(files(&size, 0), 2); IS(said, 1);
    IS(again("odd", &said), 3); IS(files(&size, 0), 2); IS(said, 3);
    IS(again("odd", &said), 3); IS(files(&full, 0), 2); IS(said, 3); IS(full, size); /* nothing was missing any more */
    IS(again("other", &said), 2); IS(files(&size, 0), 3);
    n = files(&size, 1); IS(again("odd", &said), 1); IS(files(&size, 0), n); IS(again("odd", &said), 3);
    n = files(&size, 2); IS(again("odd", &said), 1); IS(files(&size, 0), n); IS(again("odd", &said), 3);
    again("binary", &said); IS(again("binary", &said), 2);
    files(&size, 3);
    for (i = 0; i < 6; i++) if (!fork()) { int bad = failures; again("odd", &said); _exit(failures != bad || said != 3); } /* all at once */
    for (i = 0; i < 6; i++) { int r = 1; wait(&r); IS(r, 0); }
    IS(files(&size, 0), 2); IS(again("odd", &said), 3);
    again("many", &said); IS(files(&size, 0), 82); IS(again("many", &said), 80);
    files(&size, 3);
    setenv("RHEA_CACHE_MB", "0.02", 1); again("many", &said); n = files(&size, 0); CHECK(n > 0 && n < 80 && size < 60000);
    files(&size, 3);
    rmdir(dir);
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
