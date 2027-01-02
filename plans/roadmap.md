# Plan: rhea, an OpenCL implementation and a C and C++ compiler

Goal: link one `libOpenCL.so`, and run kernels on the Ryzen CPU and the RTX 5080. The same compiler also works alone, for C and C++.

## Design
- **One front end.** OpenCL C is C99 plus extensions, so one preprocessor, parser and type checker serves kernels and plain C. C++ has its own parser, which makes the same syntax tree.
- **One small IR.** Three-address code on scalar registers. Vectors are split into scalars; address spaces are kept.
- **Back ends turn IR into:** x86-64 machine code (kernels with SIMD, and host C), SPIR-V (GPUs, through Vulkan) and PTX (NVIDIA, through CUDA).
- **GPUs:** Vulkan by default, which the drivers of all makers include. `libcuda.so.1` is the other way (`RHEA_GPU=cuda`), used by itself only if Vulkan finds no NVIDIA GPU. Both are loaded at run time; no toolkit.
- **revise** is only used to build rhea: its `rcc` is one of three compilers that can, next to gcc and rhea itself. Nothing of it is in `libOpenCL`.
- **Version reported:** OpenCL 3.0, with OpenCL C 1.2 and 3.0. Optional features that are missing are reported as such.

## Phases
- [x] **0. Foundations.** CMake, justfile, flake, tests; builds with `rcc` and with gcc plus sanitizers.
- [x] **1. Front end.** Preprocessor, parser, types, vectors, address spaces, built-in functions, IR.
- [x] **2. CPU device.** The OpenCL API, a thread pool over 32 threads, barriers by switching stacks, events and profiling.
- [x] **3. NVIDIA device.** PTX back end, `libcuda` device, our own math functions (PTX has only a few).
- [x] **4. Same answers everywhere.** One test suite run on both devices, math accuracy checks, use through an ICD loader. Also cross-checked with NVIDIA's own OpenCL.
- [x] **4b. GPUs without CUDA.** SPIR-V back end and Vulkan device; same tests on the RTX 5080 and the Ryzen's Radeon, random control-flow tests, Khronos validation layer.
- [x] **5. Standalone C compiler.** `rhea file.c -o prog`: C ABI, system headers, own x86-64 code generator, assembler for inline assembly, and linker. It builds all of rhea, whose tests then pass, and Lua, zlib, SQLite and TinyCC. Left out: debug information (`-g`), `-S`, `-static`, nested functions, `asm goto`.
- [x] **6. Speed.** SIMD across work-items on the CPU (AVX-512 or AVX2), an IR optimizer for C programs and CPU kernels (`src/cc/opt.c`), jump tables, inlining of small functions, benchmarks. Kernel launches that wait in a queue go to a Vulkan GPU up to 64 at a time; with profiling on, and with CUDA, one at a time.
- [x] **7. Wider.** Images, C11 atomics, work-group functions, sub-groups, coarse-grained shared virtual memory, SPIR-V 1.0 to 1.4 as input, GPUs without `double`, and the Khronos conformance tests (below). Left out: pipes, the generic address space, queues on the device, work-groups of unequal sizes, arithmetic with `half`, fine-grained shared virtual memory. Intel GPUs should work through Vulkan, but there was none to try.
- [x] **8. C++.** C++17 with the system's libstdc++; objects mix with those of g++. Results and limits: `plans/cpp.md`.

## Khronos conformance tests
37 test programs were run on the CPU, the RTX 5080 (Vulkan and CUDA) and the Radeon. This is not an official submission. On each device all pass but three:
- `computeinfo`: 1 of 3 fails, by design.
- `spirv_new`: 4 of 213 fail, all of them saturated conversions (`decorate_saturated_conversion_*`: float to char and short, double to int and uint), where the test itself is wrong.
- `image_streams`: 666 of 10,170 fail on the GPUs, and the same kind on the CPU: images of type `CL_Rx`, `CL_RGx` and `CL_RGBx` with `CL_ADDRESS_CLAMP`. rhea's border colour is (0, 0, 0, 0), as we read the specification; the test expects alpha 1.

The Radeon has no shared virtual memory, so those tests do not apply to it.

## Done means
- Phases 2 and 3: an ordinary OpenCL program, linked with `-lOpenCL`, gives checked results on both devices.
- Every phase: tests pass when rhea is built by `rcc` and by gcc with sanitizers.

## Compile speed

- **Built-in functions on demand (done).** `cmake/prelude.c` runs during the build and turns `prelude.cl`, `image.cl`, `group.cl` and
  `rules.cl` into a table with the text of each function, macros expanded, for each kind of device. `bi_lazy` in `src/cc/builtin.c` parses a
  function when a program first needs it. Before, each program paid about 4 ms for all of them.
- **Measured on real programs (done).** `just bench-compile t` builds 60 OpenCL programs of thea and the C files of its library.
- **Open:** `fft` for the CPU still takes 17 ms, about 40% of it in `x_shapes` (`src/cc/x64_plan.c`); the C compiler is 5 to 8 times slower than tcc, and
  `-O0` hardly saves time over `-O2`; the driver's share on the GPU, which is nearly all of it now, depends on how small our PTX and SPIR-V are.
