`rcc.h` is the single-file build of [revise](https://github.com/jordanschupbach/revise)'s C compiler,
in the public domain (Unlicense). It is generated: do not edit it. `just update-revise` refreshes it.

It is used twice: `just` builds `rcc` from it, which compiles rhea, and the CPU
device uses it in memory to turn kernels into machine code.
