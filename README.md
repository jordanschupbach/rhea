# rhea

An OpenCL implementation, written in C. One `libOpenCL.so` runs kernels on the
CPU (x86-64) and on GPUs, through Vulkan. The compiler in it is meant to become a C and
C++ compiler of its own; `plans/roadmap.md` says what is done and what is next.

## Use

    nix develop            # or direnv: the tools and the OpenCL headers
    just build             # build/rcc/libOpenCL.so, built with revise's rcc
    just test              # or test-san: gcc with sanitizers; test-all: both
    just bench             # examples/bench.c on every device
    just with PROGRAM      # run any OpenCL program with rhea

Install with `cmake --install build/rcc --prefix DIR`, and link programs with
`-LDIR/lib -lOpenCL`. Where an ICD loader is used instead, it finds rhea through
`DIR/etc/OpenCL/vendors/rhea.icd` (for ocl-icd: `OCL_ICD_VENDORS`).

The `rhea` command shows what the compiler makes of a kernel: `rhea -emit-c a.cl`
`rhea -emit-ptx a.cl`, and `rhea -emit-spirv a.cl | spirv-dis`.

`rhea` is also a C compiler and linker for x86-64 Linux: `rhea main.c -lOpenCL -o main` takes
the usual options of `cc`. `src/cc/gen_host.c`, `emit_host.c` and `object.c` make object files,
`src/driver/link.c` links them. `just fuzz` compares it with gcc on random programs.

## How it works

- `src/cc` compiles OpenCL C 1.2 to a small intermediate code, and that to C, SPIR-V or PTX.
- `src/cl` is the OpenCL 3.0 API. `cpu.c` compiles the C in memory with
  revise (`third_party/revise`) and runs it on a pool of threads. `vulkan.c`
  gives SPIR-V to the driver of any GPU with Vulkan 1.3, 64 bit integers, `double`, buffer
  device addresses and `VK_KHR_workgroup_memory_explicit_layout`. It works with or without
  the Vulkan loader. Tried with NVIDIA's driver and with Mesa's for AMD (radv).
- `cuda.c` is another way to NVIDIA GPUs: it gives PTX to `libcuda`, which comes with the
  driver. It is used if Vulkan finds no NVIDIA GPU, or on request. Unlike NVIDIA's Vulkan, it
  keeps denormal numbers of type `float`.
- Not supported, and reported so: images, shared virtual memory, pipes, sub-groups,
  sub-devices, SPIR-V, work-groups of unequal sizes. The Khronos conformance tests
  have not been run.

## Environment variables

| Variable | Effect |
| --- | --- |
| `RHEA_DEVICES` | `cpu` or `gpu`: only offer these devices |
| `RHEA_GPU` | `vulkan`, `cuda`, or part of a GPU's name, such as `amd`: only use this |
| `RHEA_CPU_THREADS` | number of threads |
| `RHEA_SOFT_MATH=1` | rhea's own math functions on the CPU, as on GPUs |
| `RHEA_DEBUG=1` | print errors of the GPU drivers, and why a GPU cannot be used |
| `RHEA_DUMP=DIR` | write the SPIR-V of every kernel to this directory |

## License

Public domain (Unlicense), see `LICENSE`.
