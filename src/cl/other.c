/* Pipes, which rhea does not have, sub-groups, and the table for ICD loaders. */

#define NOCREATE(T, name, params) API(T, name, params) { if (!ISOBJ(c, MAGIC_CTX)) FAIL(CL_INVALID_CONTEXT); FAIL(CL_INVALID_OPERATION); }
NOCREATE(cl_mem, clCreatePipe, (cl_context c, cl_mem_flags f, cl_uint size, cl_uint n, const cl_pipe_properties *pr, cl_int *err))

API(cl_int, clGetPipeInfo, (cl_mem m, cl_pipe_info what, size_t cap, void *out, size_t *ret)) { return CL_INVALID_MEM_OBJECT; }

API(cl_int, clGetKernelSubGroupInfo, (cl_kernel k, cl_device_id d, cl_kernel_sub_group_info what, size_t nin, const void *in, size_t cap, void *out, size_t *ret)) { /* on the CPU a sub-group is a whole work-group */
    size_t v[3] = {1, 1, 1}, n = nin / sizeof *v, i, most;
    int x;
    if (!ISOBJ(k, MAGIC_KERNEL)) return CL_INVALID_KERNEL;
    if (!d && k->prog->ndev == 1) d = k->prog->dev[0];
    if (!d || (x = prog_dev(k->prog, d)) < 0 || k->index[x] < 0) return CL_INVALID_DEVICE;
    most = d->subgroups ? d->wave : RH_SUBGROUP;
    switch (what) {
    case CL_KERNEL_MAX_SUB_GROUP_SIZE_FOR_NDRANGE: case CL_KERNEL_SUB_GROUP_COUNT_FOR_NDRANGE:
        if (!in || nin % sizeof *v || n < 1 || n > 3) return CL_INVALID_VALUE;
        memcpy(v, in, nin);
        for (i = 1; i < 3; i++) v[0] *= v[i];
        INFO(size_t, what == CL_KERNEL_SUB_GROUP_COUNT_FOR_NDRANGE ? (v[0] + most - 1) / most : v[0] < most ? v[0] : most);
    case CL_KERNEL_LOCAL_SIZE_FOR_SUB_GROUP_COUNT:
        if (!in || nin != sizeof n || (out && (cap % sizeof *v || cap < sizeof *v || cap > sizeof v))) return CL_INVALID_VALUE;
        memcpy(&n, in, sizeof n);
        v[0] = kern_maxgroup(k, d, x);
        if (d->subgroups ? !n || n > v[0] / most : n != 1) v[0] = v[1] = v[2] = 0; else if (d->subgroups) v[0] = n * most;
        return info(v, out ? cap : sizeof v, cap, out, ret);
    case CL_KERNEL_MAX_NUM_SUB_GROUPS: INFO(size_t, d->subgroups ? (kern_maxgroup(k, d, x) + most - 1) / most : 1);
    case CL_KERNEL_COMPILE_NUM_SUB_GROUPS: INFO(size_t, 0);
    }
    return CL_INVALID_VALUE;
}

API(void *, clGetExtensionFunctionAddress, (const char *name)) {
    union { void *p; cl_int (*sub)(cl_kernel, cl_device_id, cl_kernel_sub_group_info, size_t, const void *, size_t, void *, size_t *); cl_int (*ids)(cl_uint, cl_platform_id *, cl_uint *); cl_int (*local)(cl_command_queue, cl_kernel, cl_uint, const size_t *, const size_t *, size_t *); cl_program (*il)(cl_context, const void *, size_t, cl_int *); } u;
    u.p = NULL;
    if (!name) return NULL;
    if (!strcmp(name, "clIcdGetPlatformIDsKHR")) u.ids = rhea_clIcdGetPlatformIDsKHR;
    else if (!strcmp(name, "clGetKernelSuggestedLocalWorkSizeKHR")) u.local = rhea_clGetKernelSuggestedLocalWorkSizeKHR;
    else if (!strcmp(name, "clGetKernelSubGroupInfoKHR")) u.sub = rhea_clGetKernelSubGroupInfo;
    else if (!strcmp(name, "clCreateProgramWithILKHR")) u.il = rhea_clCreateProgramWithIL;
    return u.p;
}
API(void *, clGetExtensionFunctionAddressForPlatform, (cl_platform_id p, const char *name)) { return p == &platform ? rhea_clGetExtensionFunctionAddress(name) : NULL; }

static cl_icd_dispatch dispatch = {
    .clGetPlatformIDs = rhea_clGetPlatformIDs,
    .clGetPlatformInfo = rhea_clGetPlatformInfo,
    .clGetDeviceIDs = rhea_clGetDeviceIDs,
    .clGetDeviceInfo = rhea_clGetDeviceInfo,
    .clCreateContext = rhea_clCreateContext,
    .clCreateContextFromType = rhea_clCreateContextFromType,
    .clRetainContext = rhea_clRetainContext,
    .clReleaseContext = rhea_clReleaseContext,
    .clGetContextInfo = rhea_clGetContextInfo,
    .clCreateCommandQueue = rhea_clCreateCommandQueue,
    .clRetainCommandQueue = rhea_clRetainCommandQueue,
    .clReleaseCommandQueue = rhea_clReleaseCommandQueue,
    .clGetCommandQueueInfo = rhea_clGetCommandQueueInfo,
    .clSetCommandQueueProperty = rhea_clSetCommandQueueProperty,
    .clCreateBuffer = rhea_clCreateBuffer,
    .clCreateImage2D = rhea_clCreateImage2D,
    .clCreateImage3D = rhea_clCreateImage3D,
    .clRetainMemObject = rhea_clRetainMemObject,
    .clReleaseMemObject = rhea_clReleaseMemObject,
    .clGetSupportedImageFormats = rhea_clGetSupportedImageFormats,
    .clGetMemObjectInfo = rhea_clGetMemObjectInfo,
    .clGetImageInfo = rhea_clGetImageInfo,
    .clCreateSampler = rhea_clCreateSampler,
    .clRetainSampler = rhea_clRetainSampler,
    .clReleaseSampler = rhea_clReleaseSampler,
    .clGetSamplerInfo = rhea_clGetSamplerInfo,
    .clCreateProgramWithSource = rhea_clCreateProgramWithSource,
    .clCreateProgramWithBinary = rhea_clCreateProgramWithBinary,
    .clRetainProgram = rhea_clRetainProgram,
    .clReleaseProgram = rhea_clReleaseProgram,
    .clBuildProgram = rhea_clBuildProgram,
    .clUnloadCompiler = rhea_clUnloadCompiler,
    .clGetProgramInfo = rhea_clGetProgramInfo,
    .clGetProgramBuildInfo = rhea_clGetProgramBuildInfo,
    .clCreateKernel = rhea_clCreateKernel,
    .clCreateKernelsInProgram = rhea_clCreateKernelsInProgram,
    .clRetainKernel = rhea_clRetainKernel,
    .clReleaseKernel = rhea_clReleaseKernel,
    .clSetKernelArg = rhea_clSetKernelArg,
    .clGetKernelInfo = rhea_clGetKernelInfo,
    .clGetKernelWorkGroupInfo = rhea_clGetKernelWorkGroupInfo,
    .clWaitForEvents = rhea_clWaitForEvents,
    .clGetEventInfo = rhea_clGetEventInfo,
    .clRetainEvent = rhea_clRetainEvent,
    .clReleaseEvent = rhea_clReleaseEvent,
    .clGetEventProfilingInfo = rhea_clGetEventProfilingInfo,
    .clFlush = rhea_clFlush,
    .clFinish = rhea_clFinish,
    .clEnqueueReadBuffer = rhea_clEnqueueReadBuffer,
    .clEnqueueWriteBuffer = rhea_clEnqueueWriteBuffer,
    .clEnqueueCopyBuffer = rhea_clEnqueueCopyBuffer,
    .clEnqueueReadImage = rhea_clEnqueueReadImage,
    .clEnqueueWriteImage = rhea_clEnqueueWriteImage,
    .clEnqueueCopyImage = rhea_clEnqueueCopyImage,
    .clEnqueueCopyImageToBuffer = rhea_clEnqueueCopyImageToBuffer,
    .clEnqueueCopyBufferToImage = rhea_clEnqueueCopyBufferToImage,
    .clEnqueueMapBuffer = rhea_clEnqueueMapBuffer,
    .clEnqueueMapImage = rhea_clEnqueueMapImage,
    .clEnqueueUnmapMemObject = rhea_clEnqueueUnmapMemObject,
    .clEnqueueNDRangeKernel = rhea_clEnqueueNDRangeKernel,
    .clEnqueueTask = rhea_clEnqueueTask,
    .clEnqueueNativeKernel = rhea_clEnqueueNativeKernel,
    .clEnqueueMarker = rhea_clEnqueueMarker,
    .clEnqueueWaitForEvents = rhea_clEnqueueWaitForEvents,
    .clEnqueueBarrier = rhea_clEnqueueBarrier,
    .clGetExtensionFunctionAddress = rhea_clGetExtensionFunctionAddress,
    .clSetEventCallback = rhea_clSetEventCallback,
    .clCreateSubBuffer = rhea_clCreateSubBuffer,
    .clSetMemObjectDestructorCallback = rhea_clSetMemObjectDestructorCallback,
    .clCreateUserEvent = rhea_clCreateUserEvent,
    .clSetUserEventStatus = rhea_clSetUserEventStatus,
    .clEnqueueReadBufferRect = rhea_clEnqueueReadBufferRect,
    .clEnqueueWriteBufferRect = rhea_clEnqueueWriteBufferRect,
    .clEnqueueCopyBufferRect = rhea_clEnqueueCopyBufferRect,
    .clCreateSubDevices = rhea_clCreateSubDevices,
    .clRetainDevice = rhea_clRetainDevice,
    .clReleaseDevice = rhea_clReleaseDevice,
    .clCreateImage = rhea_clCreateImage,
    .clCreateProgramWithBuiltInKernels = rhea_clCreateProgramWithBuiltInKernels,
    .clCompileProgram = rhea_clCompileProgram,
    .clLinkProgram = rhea_clLinkProgram,
    .clUnloadPlatformCompiler = rhea_clUnloadPlatformCompiler,
    .clGetKernelArgInfo = rhea_clGetKernelArgInfo,
    .clEnqueueFillBuffer = rhea_clEnqueueFillBuffer,
    .clEnqueueFillImage = rhea_clEnqueueFillImage,
    .clEnqueueMigrateMemObjects = rhea_clEnqueueMigrateMemObjects,
    .clEnqueueMarkerWithWaitList = rhea_clEnqueueMarkerWithWaitList,
    .clEnqueueBarrierWithWaitList = rhea_clEnqueueBarrierWithWaitList,
    .clCreateCommandQueueWithProperties = rhea_clCreateCommandQueueWithProperties,
    .clCreatePipe = rhea_clCreatePipe,
    .clGetPipeInfo = rhea_clGetPipeInfo,
    .clSVMAlloc = rhea_clSVMAlloc,
    .clSVMFree = rhea_clSVMFree,
    .clEnqueueSVMFree = rhea_clEnqueueSVMFree,
    .clEnqueueSVMMemcpy = rhea_clEnqueueSVMMemcpy,
    .clEnqueueSVMMemFill = rhea_clEnqueueSVMMemFill,
    .clEnqueueSVMMap = rhea_clEnqueueSVMMap,
    .clEnqueueSVMUnmap = rhea_clEnqueueSVMUnmap,
    .clCreateSamplerWithProperties = rhea_clCreateSamplerWithProperties,
    .clSetKernelArgSVMPointer = rhea_clSetKernelArgSVMPointer,
    .clSetKernelExecInfo = rhea_clSetKernelExecInfo,
    .clCloneKernel = rhea_clCloneKernel,
    .clCreateProgramWithIL = rhea_clCreateProgramWithIL,
    .clEnqueueSVMMigrateMem = rhea_clEnqueueSVMMigrateMem,
    .clGetDeviceAndHostTimer = rhea_clGetDeviceAndHostTimer,
    .clGetHostTimer = rhea_clGetHostTimer,
    .clGetKernelSubGroupInfo = rhea_clGetKernelSubGroupInfo,
    .clSetDefaultDeviceCommandQueue = rhea_clSetDefaultDeviceCommandQueue,
    .clSetProgramReleaseCallback = rhea_clSetProgramReleaseCallback,
    .clSetProgramSpecializationConstant = rhea_clSetProgramSpecializationConstant,
    .clCreateBufferWithProperties = rhea_clCreateBufferWithProperties,
    .clCreateImageWithProperties = rhea_clCreateImageWithProperties,
    .clSetContextDestructorCallback = rhea_clSetContextDestructorCallback,
    .clGetExtensionFunctionAddressForPlatform = rhea_clGetExtensionFunctionAddressForPlatform,
    .clGetKernelSuggestedLocalWorkSize = (void *)rhea_clGetKernelSuggestedLocalWorkSizeKHR,
    /* those for sharing with OpenGL, EGL and Direct3D stay NULL */
};
