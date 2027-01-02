# rhea

An OpenCL implementation and a C and C++ compiler, written in C. One `libOpenCL.so` runs
kernels on the CPU (x86-64) and on GPUs, through Vulkan. The compiler in it also works alone,
for C and C++17 programs. `plans/roadmap.md` says what is done and what is next.

## Use

    nix develop            # or direnv: the tools and the OpenCL headers
    just build             # build/rcc/libOpenCL.so and build/rcc/rhea, built with revise's rcc
    just test              # test-san: gcc with sanitizers; test-self: built by rhea itself; test-all: all three
    just bench             # examples/bench.c on every device
    just with PROGRAM      # run any OpenCL program with rhea

Install with `cmake --install build/rcc --prefix DIR`, and link programs with
`-LDIR/lib -lOpenCL`. Where an ICD loader is used instead, it finds rhea through
`DIR/etc/OpenCL/vendors/rhea.icd` (for ocl-icd: `OCL_ICD_VENDORS`).

`rhea main.c -lOpenCL -o main` compiles and links C programs for x86-64 Linux with the
usual options of `cc`. It has its own code generator, assembler and linker, but uses the
system's C library and headers. `-g` tells debuggers about lines and functions, and without `-O` about variables too. Missing: `-S`, `-static`, nested functions, `asm goto`; the linker leaves out compressed debug information of other compilers.
`just fuzz` compares it with gcc on random programs.

`rhea++ main.cpp -o main` does the same for C++17, with the system's C++ library (libstdc++).
`rhea` knows C++ files by their names too; use `rhea++` to link objects made from C++.
Objects can be mixed with those of g++. Not supported: C++20 and later, and what
`plans/cpp.md` lists.

`rhea` also shows what the compiler makes of a kernel: `rhea -emit-c a.cl`,
`rhea -emit-ptx a.cl` and `rhea -emit-spirv a.cl | spirv-dis`; `rhea -emit-cl a.spv` prints
a SPIR-V module as OpenCL C.

## What is supported

- OpenCL 3.0, with OpenCL C 1.2 and 3.0. Of the optional parts: images (also written and read
  by the same kernel), C11 atomics, work-group functions, sub-groups (those of the GPU;
  on the CPU a sub-group is the work-group), arithmetic with `half` (`cl_khr_fp16`),
  global variables in programs, coarse-grained shared virtual memory (not on AMD GPUs),
  sub-devices of the CPU, and programs in SPIR-V 1.0 to 1.4.
- Not supported, and reported so: pipes, the generic address space, queues on the device,
  work-groups of unequal sizes, fine-grained shared virtual memory.
- GPUs without `double` work, without `cl_khr_fp64`.
- An extension of its own, `cl_rhea_derivatives`: `rhea_dual(x, dx, k)` gives a `float` or `double`, scalar or vector, the derivative `dx` in
  direction `k` (a constant from 0 to 63), and `rhea_part(y, k)` is the derivative of a result. Derivatives follow private variables through loops,
  branches, functions and arrays; what is read from other memory has none. With many directions and few results, code without loops is done
  backwards, for about twice the cost of the code alone. See `src/cc/dual.c`, and `src/cc/rules.cl` for the math functions.

## How it works

- `src/cc` has one front end for OpenCL C and C (`pp.c`, `parse.c`, `builtin.c`), which makes a
  small intermediate code (`gen.c`). `read_spirv.c` turns SPIR-V into OpenCL C first.
- The back ends: `emit_x64.c` runs up to 16 work-items at once with AVX-512 or AVX2,
  `emit_spirv.c` and `emit_ptx.c` are for GPUs, and `gen_host.c`, `emit_host.c` and `object.c`
  make object files, which `src/driver/link.c` links.
- `src/cc/cxx` reads C++ and makes the same syntax tree as the C parser, so that everything
  after it is shared.
- `src/cl` is the OpenCL API. `cpu.c` runs kernels on a pool of threads. `vulkan.c` gives
  SPIR-V to the driver of any GPU with Vulkan 1.3, 64 bit integers, buffer device addresses
  and `VK_KHR_workgroup_memory_explicit_layout`, with or without the Vulkan loader. Tried with
  NVIDIA's driver and with Mesa's for AMD (radv); Intel's should work, but was not tried.
- `cuda.c` is another way to NVIDIA GPUs: it gives PTX to `libcuda`, which comes with the
  driver. It is used if Vulkan finds no NVIDIA GPU, or on request. Unlike NVIDIA's Vulkan, it
  keeps denormal numbers of type `float`.
- `third_party/revise` is only used to build rhea; gcc and rhea itself can do that too.

## Environment variables

| Variable | Effect |
| --- | --- |
| `RHEA_DEVICES` | `cpu` or `gpu`: only offer these devices |
| `RHEA_GPU` | `vulkan`, `cuda`, or part of a GPU's name, such as `amd`: only use this |
| `RHEA_CPU_THREADS` | number of threads |
| `RHEA_SIMD` | `avx2`: no AVX-512; `1`: one work-item after the other; `0`: as on CPUs without AVX2, where kernels go through the C compiler |
| `RHEA_SOFT_MATH=1` | rhea's own math functions on the CPU, as on GPUs |
| `RHEA_NO_DOUBLE=1` | treat every device as one without `double` |
| `RHEA_CACHE=0` | do not keep finished kernels on the disk, nor look for them there |
| `RHEA_CACHE_DIR=DIR` | where they are kept; otherwise `$XDG_CACHE_HOME/rhea` or `~/.cache/rhea` |
| `RHEA_CACHE_MB=N` | how much of them, 512 without this; those that were not used for the longest time go first |
| `RHEA_PART_MS=N` | on GPUs through Vulkan, divide launches that may take longer than this into parts, 1000 without it: drivers give up after some seconds |
| `RHEA_DUAL` | `forward` or `back`: always take derivatives this way, if possible; for tests |
| `RHEA_DEBUG=1` | print errors of the GPU drivers, and why a GPU cannot be used; also which programs come from the cache |
| `RHEA_DUMP=DIR` | write the SPIR-V of every kernel to this directory |

For the C and C++ compiler: `RHEA_INCLUDE_PATH`, `RHEA_CXX_INCLUDE_PATH`, `RHEA_LIBRARY_PATH`
and `RHEA_DYNAMIC_LINKER`.

## License

Public domain (Unlicense), see `LICENSE`.
