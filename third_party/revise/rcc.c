/* The library, or with RHEA_RCC_MAIN the rcc command. */
#include "rcc.h"
#ifndef RHEA_RCC_MAIN
/* A program that uses libOpenCL may contain its own copy of rcc. */
#define HIDE(f) extern __typeof__(f) f __attribute__((visibility("hidden")));
HIDE(RCC_new) HIDE(RCC_delete) HIDE(RCC_set_diag) HIDE(RCC_option) HIDE(RCC_add_file) HIDE(RCC_compile_string) HIDE(RCC_write_object)
HIDE(RCC_write_exe) HIDE(RCC_define_symbol) HIDE(RCC_relocate) HIDE(RCC_symbol) HIDE(RCC_run) HIDE(RCC_main)
#endif
#define RCC_IMPLEMENTATION
#include "rcc.h"
#ifdef RHEA_RCC_MAIN
int main(int argc, char **argv) { return RCC_main(argc, argv); }
#endif
