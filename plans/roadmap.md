# Plan: rhea, an OpenCL implementation and a C compiler

Goal: link one `libOpenCL.so`, and run kernels on the Ryzen CPU and the RTX 5080. The same compiler also works alone, for C and later C++.

## Design
- **One front end.** OpenCL C is C99 plus extensions, so one preprocessor, parser and type checker serves kernels and plain C.
- **One small IR.** Three-address code on scalar registers. Vectors are split into scalars; address spaces are kept.
- **Back ends turn IR into:** C for revise (CPU, to start), SPIR-V (GPUs, through Vulkan), PTX (NVIDIA, through CUDA), and later x86-64 machine code.
- **GPUs:** Vulkan by default, which the drivers of all makers include. `libcuda.so.1` is the other way (`RHEA_GPU=cuda`), used by itself only if Vulkan finds no NVIDIA GPU. Both are loaded at run time; no toolkit.
- **revise has two jobs:** its `rcc` builds rhea, and a copy of `rcc.h` in `third_party/` compiles kernels in memory. Phase 5 removes the second.
- **Version reported:** OpenCL 3.0 with OpenCL C 1.2. Optional features (images, SVM, pipes, sub-devices) say "unsupported" at first.

## Phases
- [x] **0. Foundations.** CMake, justfile, flake, tests; builds with `rcc` and with gcc plus sanitizers.
- [x] **1. Front end.** Preprocessor, parser, types, vectors, address spaces, built-in functions, IR.
- [x] **2. CPU device.** The OpenCL API, a thread pool over 32 threads, barriers by switching stacks, events and profiling.
- [x] **3. NVIDIA device.** PTX back end, `libcuda` device, our own math functions (PTX has only a few).
- [x] **4. Same answers everywhere.** One test suite run on both devices, math accuracy checks, use through an ICD loader. Also cross-checked with NVIDIA's own OpenCL.
- [x] **4b. GPUs without CUDA.** SPIR-V back end and Vulkan device; same tests on the RTX 5080 and the Ryzen's Radeon, random control-flow tests, Khronos validation layer.
- [ ] **5. Standalone C compiler.** `rhea file.c -o prog`: C ABI, system headers, own x86-64 code generator and ELF output; drop revise.
- [ ] **6. Speed.** SIMD across work-items (AVX-512) on the CPU, IR optimizer, benchmarks. Now: kernels run without SIMD on the CPU, and each GPU command waits for the one before.
- [ ] **7. Wider.** Images, OpenCL 2.x/3.0 options, SPIR-V as input, the Khronos conformance tests, Intel GPUs (should work through Vulkan if they have `double`; not tried).
- [ ] **8. C++.** Starts after C is solid and rhea builds itself; gets its own plan.

## Done means
- Phases 2 and 3: an ordinary OpenCL program, linked with `-lOpenCL`, gives checked results on both devices.
- Every phase: tests pass when rhea is built by `rcc` and by gcc with sanitizers.
