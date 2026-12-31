/* Shared virtual memory: the same pointers in the program and in kernels. */
#include "test.h"

typedef struct Node { struct Node *next; cl_int v, seen; } Node;
static const char src[] =
"typedef struct Node { global struct Node *next; int v, seen; } Node;\n"
"kernel void walk(global Node *n, global int *sum) { int s = 0; for (; n; n = n->next) { s += n->v; n->seen = s; } *sum = s; }\n"
"kernel void link(global Node *n, global Node *pool) { int i; for (i = 0; i < 9; i++) { pool[i].v = i * i; pool[i].next = i < 8 ? &pool[i + 1] : 0; } n->next = pool; }\n"
"kernel void inc(global int *a) { a[get_global_id(0)]++; }\n";
enum { N = 1000 };

static void CL_CALLBACK freed(cl_command_queue q, cl_uint n, void **p, void *user) { cl_uint i; (void)q; for (i = 0; i < n; i++) clSVMFree(C, p[i]); *(int *)user += (int)n; }

int main(void) {
    cl_device_svm_capabilities can = 0;
    cl_program p;
    cl_kernel walk, lnk, inc;
    Node *a, *b, *x;
    int *sum, *v, plain[N], i, bad, count = 0, seven = 7;
    size_t one = 1, n = N;
    void *ptrs[2];
    cl_bool yes = 0;
    cl_mem m, sub, up;
    cl_buffer_region r = {1024, 256};
    cl_event e;
    cl_int err;
    start();
    OK(clGetDeviceInfo(D, CL_DEVICE_SVM_CAPABILITIES, sizeof can, &can, NULL));
    p = build(src, "-cl-std=CL3.0");
    walk = kernel(p, "walk"); lnk = kernel(p, "link"); inc = kernel(p, "inc");
    if (!can) { /* it must say so everywhere */
        CHECK(clSVMAlloc(C, CL_MEM_READ_WRITE, 64, 0) == NULL);
        IS(clSetKernelArgSVMPointer(walk, 0, &one), CL_INVALID_OPERATION);
        IS(clEnqueueSVMMemcpy(Q, CL_TRUE, plain, plain + 8, 4, 0, NULL, NULL), CL_INVALID_OPERATION);
        goto end;
    }
    CHECK(can == CL_DEVICE_SVM_COARSE_GRAIN_BUFFER);
    CHECK(clSVMAlloc(C, CL_MEM_READ_WRITE, 0, 0) == NULL); CHECK(clSVMAlloc(C, CL_MEM_READ_WRITE, 64, 3) == NULL); CHECK(clSVMAlloc(C, CL_MEM_SVM_FINE_GRAIN_BUFFER, 64, 0) == NULL);
    a = clSVMAlloc(C, CL_MEM_READ_WRITE, N * sizeof *a, 0); b = clSVMAlloc(C, CL_MEM_READ_WRITE, N * sizeof *b, 64); sum = clSVMAlloc(C, CL_MEM_WRITE_ONLY, 4096, 128); v = clSVMAlloc(C, 0, sizeof plain, 0);
    CHECK(a && b && sum && v && (uintptr_t)b % 64 == 0);
    if (!a || !b || !sum || !v) return 1;

    /* a list through both of them, in turn */
    OK(clEnqueueSVMMap(Q, CL_TRUE, CL_MAP_WRITE, a, N * sizeof *a, 0, NULL, NULL)); OK(clEnqueueSVMMap(Q, CL_TRUE, CL_MAP_WRITE, b, N * sizeof *b, 0, NULL, NULL));
    for (i = 0; i < N; i++) { a[i].v = i; b[i].v = 2; a[i].seen = b[i].seen = 0; a[i].next = &b[N - 1 - i]; b[N - 1 - i].next = i + 1 < N ? &a[i + 1] : NULL; }
    OK(clEnqueueSVMUnmap(Q, a, 0, NULL, NULL)); OK(clEnqueueSVMUnmap(Q, b, 0, NULL, NULL));
    IS(clSetKernelArgSVMPointer(walk, 0, plain), CL_INVALID_ARG_VALUE); IS(clSetKernelArgSVMPointer(walk, 2, a), CL_INVALID_ARG_INDEX);
    OK(clSetKernelArgSVMPointer(walk, 0, a)); OK(clSetKernelArgSVMPointer(walk, 1, sum + 10));
    ptrs[0] = b; ptrs[1] = a;
    OK(clSetKernelExecInfo(walk, CL_KERNEL_EXEC_INFO_SVM_PTRS, sizeof ptrs, ptrs));
    OK(clSetKernelExecInfo(walk, CL_KERNEL_EXEC_INFO_SVM_PTRS, 0, NULL)); OK(clSetKernelExecInfo(walk, CL_KERNEL_EXEC_INFO_SVM_PTRS, sizeof ptrs, ptrs));
    clCreateBuffer(C, CL_MEM_USE_HOST_PTR, sizeof plain + 4, v, &err); IS(err, CL_INVALID_BUFFER_SIZE);
    OK(clEnqueueNDRangeKernel(Q, walk, 1, NULL, &one, NULL, 0, NULL, NULL));
    OK(clEnqueueSVMMap(Q, CL_TRUE, CL_MAP_READ, sum, 64, 0, NULL, NULL)); IS(sum[10], N / 2 * (N - 1) + 2 * N); OK(clEnqueueSVMUnmap(Q, sum, 0, NULL, NULL));
    OK(clEnqueueSVMMap(Q, CL_TRUE, CL_MAP_READ, b, N * sizeof *b, 0, NULL, NULL)); IS(b[0].seen, N / 2 * (N - 1) + 2 * N); IS(b[N - 1].seen, 2); OK(clEnqueueSVMUnmap(Q, b, 0, NULL, NULL));

    /* pointers made by a kernel */
    OK(clSetKernelArgSVMPointer(lnk, 0, a)); OK(clSetKernelArgSVMPointer(lnk, 1, b + 100));
    OK(clEnqueueNDRangeKernel(Q, lnk, 1, NULL, &one, NULL, 0, NULL, NULL));
    OK(clEnqueueSVMMap(Q, CL_TRUE, CL_MAP_READ, a, sizeof *a, 0, NULL, NULL)); OK(clEnqueueSVMMap(Q, CL_TRUE, CL_MAP_READ, b, N * sizeof *b, 0, NULL, NULL));
    CHECK(a->next == b + 100);
    for (i = 0, x = a->next; x && i < 20; x = x->next, i++) CHECK(x->v == i * i);
    IS(i, 9);
    OK(clEnqueueSVMUnmap(Q, a, 0, NULL, NULL)); OK(clEnqueueSVMUnmap(Q, b, 0, NULL, NULL));

    /* commands, with memory that is not shared too */
    for (i = 0; i < N; i++) plain[i] = i;
    OK(clEnqueueSVMMemcpy(Q, CL_FALSE, v, plain, sizeof plain, 0, NULL, NULL));
    OK(clEnqueueSVMMemFill(Q, v + 100, &seven, 4, 40, 0, NULL, NULL));
    OK(clSetKernelArgSVMPointer(inc, 0, v)); OK(clEnqueueNDRangeKernel(Q, inc, 1, NULL, &n, NULL, 0, NULL, NULL));
    OK(clEnqueueSVMMemcpy(Q, CL_FALSE, v + 500, v, 40, 0, NULL, NULL));
    OK(clEnqueueSVMMemcpy(Q, CL_TRUE, plain, v, sizeof plain, 0, NULL, &e));
    { cl_command_type t; OK(clGetEventInfo(e, CL_EVENT_COMMAND_TYPE, sizeof t, &t, NULL)); IS(t, CL_COMMAND_SVM_MEMCPY); OK(clReleaseEvent(e)); }
    for (bad = i = 0; i < N; i++) bad += plain[i] != (i >= 100 && i < 110 ? 8 : i >= 500 && i < 510 ? i - 499 : i + 1);
    CHECK(!bad);
    IS(clEnqueueSVMMemcpy(Q, CL_TRUE, v, v + 1, 40, 0, NULL, NULL), CL_MEM_COPY_OVERLAP); IS(clEnqueueSVMMap(Q, CL_TRUE, CL_MAP_READ, plain, 4, 0, NULL, NULL), CL_INVALID_VALUE);
    { const void *mv = v; OK(clEnqueueSVMMigrateMem(Q, 1, &mv, NULL, CL_MIGRATE_MEM_OBJECT_HOST, 0, NULL, NULL)); }

    /* a buffer in it, and a part of that */
    m = clCreateBuffer(C, CL_MEM_USE_HOST_PTR, sizeof plain, v, &err); OK(err);
    OK(clGetMemObjectInfo(m, CL_MEM_USES_SVM_POINTER, sizeof yes, &yes, NULL)); CHECK(yes == CL_TRUE);
    sub = clCreateSubBuffer(m, 0, CL_BUFFER_CREATE_TYPE_REGION, &r, &err); OK(err);
    OK(clGetMemObjectInfo(sub, CL_MEM_ASSOCIATED_MEMOBJECT, sizeof up, &up, NULL)); CHECK(up == m);
    n = 64; OK(clSetKernelArg(inc, 0, sizeof sub, &sub)); OK(clEnqueueNDRangeKernel(Q, inc, 1, NULL, &n, NULL, 0, NULL, NULL));
    OK(clEnqueueSVMMap(Q, CL_TRUE, CL_MAP_READ, v, sizeof plain, 0, NULL, NULL)); CHECK(v[255] == 256 && v[256] == 258 && v[319] == 321 && v[320] == 321); OK(clEnqueueSVMUnmap(Q, v, 0, NULL, NULL));
    OK(clFinish(Q));
    OK(clReleaseMemObject(sub)); OK(clReleaseMemObject(m));

    ptrs[0] = v; ptrs[1] = sum;
    OK(clEnqueueSVMFree(Q, 2, ptrs, freed, &count, 0, NULL, NULL)); OK(clFinish(Q)); IS(count, 2);
    OK(clEnqueueSVMFree(Q, 1, (void **)&a, NULL, NULL, 0, NULL, NULL)); OK(clFinish(Q));
    clSVMFree(C, b); clSVMFree(C, NULL);
end:
    OK(clReleaseKernel(walk)); OK(clReleaseKernel(lnk)); OK(clReleaseKernel(inc)); OK(clReleaseProgram(p));
    return finish();
}
