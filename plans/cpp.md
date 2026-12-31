# Plan: C++ in rhea

Phase 8 of `plans/roadmap.md`. Goal: `rhea main.cpp -o main` compiles C++17 programs for x86-64 Linux that use the system's C++ library (libstdc++), and its objects link with those of g++ and clang++.

## Design
- **A second parser, the same back end.** `src/cc/cxx/` reads C++ and makes the syntax tree that C already has, so the intermediate code, the optimizer, the code generator and the linker are shared. A reference becomes a pointer, a member function a function with one more parameter, a destructor a call at the end of its block.
- **C and OpenCL C do not change.** Nothing of the C++ parser runs for them; what the shared code needs for C++ goes in as small additions, and speed and tests are checked each time.
- **Templates stay tokens.** An instantiation reads the tokens of the template again with the parameters bound, and is made once. "Does this overload fit" is the same: read the declaration again and see whether there is an error.
- **The usual ABI:** Itanium name mangling, layout, virtual tables and exceptions, with the runtime of the system (libstdc++, libgcc_s).

## Stages
- [x] **1. Core.** Namespaces, references, overloads, default arguments, name mangling, `auto`, range `for`, casts, `new`/`delete`, `nullptr`, `enum class`, `constexpr` variables.
- [x] **2. Classes.** Constructors and destructors, temporaries, copy and move, operators, conversions, inheritance, virtual functions, RTTI, member pointers, lambdas, friends and access.
- [x] **3. Templates.** Functions, classes, variables and aliases; deduction, specialization, SFINAE, packs, fold expressions, `if constexpr`, deduction guides, `constexpr` functions.
- [x] **4. Exceptions.** `try`, `throw`, `noexcept`; clean-up while the stack is unwound; unwind tables, also from the linker.
- [x] **5. The standard library.** `<type_traits>`, `<utility>`, `<vector>`, `<string>`, `<map>`, `<memory>`, `<algorithm>`, `<functional>`, `<iostream>`, `<thread>`.
- [x] **6. Real programs.** Larger open-source programs, objects mixed with g++'s in both directions, random programs, build speed.

## Checks
- Small programs in `tests/cxx`, whose output is compared with g++'s, in all three builds of rhea.
- The 104 C++ programs of revise's test suite, run from its checkout.
- What is not supported gives an error message, never a wrong program.

## Results
- Real programs that print the same as with g++: nlohmann json, doctest, Catch2, cxxopts, rapidjson, Eigen, fmt, pugixml, tinyxml2, jsoncpp, leveldb (with a test program of our own) and re2.
- Of revise's 104 programs, g++ takes 80 with `-std=c++17`, and 75 of these agree. The other five give an error: two use vector types (`__attribute__((vector_size))`), and three use C++20 or later features that g++ allows as extensions.
- Random class hierarchies (1,200) and class layouts (6,000) agree with g++; the hierarchies also with objects mixed in both directions.

## Limits
These give an error message:
- a virtual function whose result is another base class than that of the function it overrides, at another place in the object;
- `[[no_unique_address]]` for a class with virtual bases;
- a `static` reference bound to one of two temporary objects (`c ? T().a : T().b`);
- `! && ||` on vector types, and vector types in constant expressions;
- objects of other compilers that are not position-independent and use 32 bit addresses.

Names that differ from g++'s, so that such a function cannot be shared with its objects: templates with `decltype(expression)` in their signature, and parameter packs given to a template template parameter.

## Not planned
C++20 and later (concepts, coroutines, modules), `-g`, other systems than x86-64 Linux, C++ in kernels.
