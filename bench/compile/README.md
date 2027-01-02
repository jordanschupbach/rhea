# How fast are compilers?

`just bench-compile` compares rhea with NVIDIA's nvcc and NVRTC, other OpenCLs (NVIDIA's, pocl) and
C compilers (gcc, clang, tcc, rcc). It takes about two and a half minutes; `just bench-compile g` only
does code for the GPU (from the command line), `c` code for the CPU, `j` the JIT,
`t` the project thea. The other compilers
come from the shell `bench` of `flake.nix`, which is used by itself; the first time it downloads them.

- **The same work for all.** Each file in `kernels/` is written once. `opencl.h`, `cuda.h` or `c.h` in
  front of it makes it OpenCL C, CUDA or plain C. `empty` shows what a compiler needs just to start,
  `many` has 64 kernels.
- **Command line:** a new process each time, without the scripts that nixpkgs puts around gcc and clang.
  The compilers take turns, and the median counts.
- **JIT:** one process, from the source text until every kernel in it has run once. All caches of the
  drivers are off, and a constant in the source is new each time. The results are checked against those
  of gcc's code.
- **thea:** if it is built in `~/projects/thea` (or `THEA_DIR`), some of its tests run first, and `capture.c` keeps
  the OpenCL programs that they build. 60 of them, evenly spread, are built by each OpenCL: with `clBuildProgram`
  and `clCreateKernelsInProgram`, not launched. Then each C compiler gets the C files of thea's library.
- **A busy computer** makes the numbers useless, so each part says if other programs were running.

What the columns do is not the same: nvcc always reads CUDA's headers, `rhea:ptx` stops at NVIDIA's
assembly (`rhea+ptxas` goes on to machine code, like `nvcc:code`), and tcc and rcc optimize little.

Settings: `BENCH_SM` (GPU for the command line, `sm_120`), `BENCH_RHEA` and `BENCH_RHEA_VENDORS` (another build
of rhea), `BENCH_BUDGET` (seconds per number, 0.25), `BENCH_VERBOSE=1` (show errors of the compilers).
