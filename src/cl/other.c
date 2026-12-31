/* Optional features that rhea does not have (images, samplers, pipes, shared
   virtual memory, sub-groups), and the table for ICD loaders. */

API(cl_int, clGetSupportedImageFormats, (cl_context c, cl_mem_flags f, cl_mem_object_type t, cl_uint n, cl_image_format *out, cl_uint *num)) {
    (void)f; (void)t; (void)n; (void)out;
    if (!ISOBJ(c, MAGIC_CTX)) return CL_INVALID_CONTEXT;
    if (num) *num = 0;
    return CL_SUCCESS;
}
#define NOCREATE(T, name, params) API(T, name, params) { if (!ISOBJ(c, MAGIC_CTX)) FAIL(CL_INVALID_CONTEXT); FAIL(CL_INVALID_OPERATION); }
NOCREATE(cl_mem, clCreateImage, (cl_context c, cl_mem_flags f, const cl_image_format *fmt, const cl_image_desc *desc, void *p, cl_int *err))
NOCREATE(cl_mem, clCreateImageWithProperties, (cl_context c, const cl_mem_properties *pr, cl_mem_flags f, const cl_image_format *fmt, const cl_image_desc *desc, void *p, cl_int *err))
NOCREATE(cl_mem, clCreateImage2D, (cl_context c, cl_mem_flags f, const cl_image_format *fmt, size_t w, size_t h, size_t row, void *p, cl_int *err))
NOCREATE(cl_mem, clCreateImage3D, (cl_context c, cl_mem_flags f, const cl_image_format *fmt, size_t w, size_t h, size_t d, size_t row, size_t slice, void *p, cl_int *err))
NOCREATE(cl_mem, clCreatePipe, (cl_context c, cl_mem_flags f, cl_uint size, cl_uint n, const cl_pipe_properties *pr, cl_int *err))
NOCREATE(cl_sampler, clCreateSampler, (cl_context c, cl_bool norm, cl_addressing_mode a, cl_filter_mode f, cl_int *err))
NOCREATE(cl_sampler, clCreateSamplerWithProperties, (cl_context c, const cl_sampler_properties *pr, cl_int *err))

API(cl_int, clGetImageInfo, (cl_mem m, cl_image_info what, size_t cap, void *out, size_t *ret)) { return CL_INVALID_MEM_OBJECT; }
API(cl_int, clGetPipeInfo, (cl_mem m, cl_pipe_info what, size_t cap, void *out, size_t *ret)) { return CL_INVALID_MEM_OBJECT; }
API(cl_int, clRetainSampler, (cl_sampler s)) { return CL_INVALID_SAMPLER; }
API(cl_int, clReleaseSampler, (cl_sampler s)) { return CL_INVALID_SAMPLER; }
API(cl_int, clGetSamplerInfo, (cl_sampler s, cl_sampler_info what, size_t cap, void *out, size_t *ret)) { return CL_INVALID_SAMPLER; }

#define NOQUEUE(name, params) API(cl_int, name, params) { return ISOBJ(q, MAGIC_QUEUE) ? CL_INVALID_OPERATION : CL_INVALID_COMMAND_QUEUE; }
#define WAIT cl_uint n, const cl_event *wait, cl_event *out
NOQUEUE(clEnqueueReadImage, (cl_command_queue q, cl_mem m, cl_bool b, const size_t *org, const size_t *reg, size_t row, size_t slice, void *p, WAIT))
NOQUEUE(clEnqueueWriteImage, (cl_command_queue q, cl_mem m, cl_bool b, const size_t *org, const size_t *reg, size_t row, size_t slice, const void *p, WAIT))
NOQUEUE(clEnqueueFillImage, (cl_command_queue q, cl_mem m, const void *col, const size_t *org, const size_t *reg, WAIT))
NOQUEUE(clEnqueueCopyImage, (cl_command_queue q, cl_mem s, cl_mem d, const size_t *so, const size_t *to, const size_t *reg, WAIT))
NOQUEUE(clEnqueueCopyImageToBuffer, (cl_command_queue q, cl_mem s, cl_mem d, const size_t *so, const size_t *reg, size_t to, WAIT))
NOQUEUE(clEnqueueCopyBufferToImage, (cl_command_queue q, cl_mem s, cl_mem d, size_t so, const size_t *to, const size_t *reg, WAIT))
API(void *, clEnqueueMapImage, (cl_command_queue q, cl_mem m, cl_bool b, cl_map_flags f, const size_t *org, const size_t *reg, size_t *row, size_t *slice, WAIT, cl_int *err)) { FAIL(ISOBJ(q, MAGIC_QUEUE) ? CL_INVALID_OPERATION : CL_INVALID_COMMAND_QUEUE); }
NOQUEUE(clEnqueueSVMFree, (cl_command_queue q, cl_uint np, void **p, void (CL_CALLBACK *fn)(cl_command_queue, cl_uint, void **, void *), void *user, WAIT))
NOQUEUE(clEnqueueSVMMemcpy, (cl_command_queue q, cl_bool b, void *d, const void *s, size_t size, WAIT))
NOQUEUE(clEnqueueSVMMemFill, (cl_command_queue q, void *p, const void *pat, size_t ps, size_t size, WAIT))
NOQUEUE(clEnqueueSVMMap, (cl_command_queue q, cl_bool b, cl_map_flags f, void *p, size_t size, WAIT))
NOQUEUE(clEnqueueSVMUnmap, (cl_command_queue q, void *p, WAIT))
NOQUEUE(clEnqueueSVMMigrateMem, (cl_command_queue q, cl_uint np, const void **p, const size_t *sizes, cl_mem_migration_flags f, WAIT))
API(void *, clSVMAlloc, (cl_context c, cl_svm_mem_flags f, size_t size, cl_uint align)) { return NULL; }
API(void, clSVMFree, (cl_context c, void *p)) { }
API(cl_int, clSetKernelArgSVMPointer, (cl_kernel k, cl_uint i, const void *p)) { return ISOBJ(k, MAGIC_KERNEL) ? CL_INVALID_OPERATION : CL_INVALID_KERNEL; }
API(cl_int, clSetKernelExecInfo, (cl_kernel k, cl_kernel_exec_info what, size_t size, const void *p)) { return ISOBJ(k, MAGIC_KERNEL) ? CL_INVALID_OPERATION : CL_INVALID_KERNEL; }
API(cl_int, clGetKernelSubGroupInfo, (cl_kernel k, cl_device_id d, cl_kernel_sub_group_info what, size_t nin, const void *in, size_t cap, void *out, size_t *ret)) { return ISOBJ(k, MAGIC_KERNEL) ? CL_INVALID_OPERATION : CL_INVALID_KERNEL; }

API(void *, clGetExtensionFunctionAddress, (const char *name)) {
    union { void *p; cl_int (*ids)(cl_uint, cl_platform_id *, cl_uint *); cl_int (*local)(cl_command_queue, cl_kernel, cl_uint, const size_t *, const size_t *, size_t *); } u;
    u.p = NULL;
    if (!name) return NULL;
    if (!strcmp(name, "clIcdGetPlatformIDsKHR")) u.ids = rhea_clIcdGetPlatformIDsKHR;
    else if (!strcmp(name, "clGetKernelSuggestedLocalWorkSizeKHR")) u.local = rhea_clGetKernelSuggestedLocalWorkSizeKHR;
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
