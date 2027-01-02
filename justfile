# Development tasks. `just` lists them; run them inside `nix develop` (or direnv).

revise := env("REVISE_DIR", home_directory() / "projects/revise")
rcc := justfile_directory() / "build/tools/rcc"

default:
    @just --list

# the C compiler that builds rhea, from the copy of revise in third_party/
rcc:
    @mkdir -p build/tools
    @if [ ! -x {{rcc}} ] || [ third_party/revise/rcc.h -nt {{rcc}} ]; then \
        echo "building rcc"; cc -O2 -w -DRHEA_RCC_MAIN third_party/revise/rcc.c -o {{rcc}} -ldl -lm; fi

# build with rcc into build/rcc
build: rcc
    @[ -f build/rcc/build.ninja ] || cmake -S . -B build/rcc -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER={{rcc}}
    @cmake --build build/rcc

# build with gcc or clang and sanitizers into build/san
build-san:
    @[ -f build/san/build.ninja ] || cmake -S . -B build/san -G Ninja -DCMAKE_BUILD_TYPE=Debug -DRHEA_SANITIZE=ON
    @cmake --build build/san

# run the tests; arguments go to ctest, e.g. `just test -R cpu`
test *args: build
    @ctest --test-dir build/rcc -j8 --output-on-failure {{args}}

test-san *args: build-san
    @ctest --test-dir build/san -j8 --output-on-failure {{args}}

# build rhea with rhea into build/self, and test that
build-self: build
    @[ -f build/self/build.ninja ] || cmake -S . -B build/self -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER={{justfile_directory()}}/build/rcc/rhea
    @cmake --build build/self --clean-first

test-self *args: build-self
    @ctest --test-dir build/self -j8 --output-on-failure {{args}}

test-all: test test-san test-self

# run a program against rhea's libOpenCL, e.g. `just with clinfo`
with *cmd: build
    @LD_LIBRARY_PATH={{justfile_directory()}}/build/rcc {{cmd}}

# run three kernels on every device, check the results and print times
bench: build
    @build/rcc/bench

# how long compilers take: rhea, nvcc, gcc, clang, tcc, other OpenCLs. Parts: g (GPU code), c (CPU code), j (JIT), t (the project thea)
bench-compile parts="gcjt": build
    @if [ -z "${BENCH_NVCC:-}" ]; then exec nix develop .#bench -c just bench-compile {{parts}}; fi; \
    gcc -O2 bench/compile/run.c -o build/bench-compile -I$RHEA_OPENCL_HEADERS -L$(dirname $RHEA_TEST_ICD_LOADER) -Wl,-rpath,$(dirname $RHEA_TEST_ICD_LOADER) -lOpenCL -ldl -lm && \
    d={{justfile_directory()}} && t=${THEA_DIR:-$HOME/projects/thea} && \
    if echo {{parts}} | grep -q t && [ -x $t/build/rcc/test_core ]; then bash bench/compile/capture.sh $t $d/build/bench; export BENCH_THEA=$t; fi && PATH=$BENCH_AS:$PATH BENCH_PARTS={{parts}} BENCH_DIR=$d/bench/compile BENCH_WORK=$d/build/bench \
    BENCH_RHEA=${BENCH_RHEA:-$d/build/rcc/rhea} BENCH_RHEA_VENDORS=${BENCH_RHEA_VENDORS:-$d/build/rcc/vendors} BENCH_RCC={{rcc}} BENCH_GCC_WRAPPED=gcc \
    BENCH_SM=${BENCH_SM:-sm_120} BENCH_NVIDIA_OPENCL=/run/opengl-driver/etc/OpenCL/vendors \
    BENCH_CL_HEADERS=$RHEA_OPENCL_HEADERS BENCH_BIG=$d/src/cc/cc.c BENCH_BIG_FLAGS=-I$d/build/rcc/gen build/bench-compile

# regenerate third_party/revise/rcc.h from a revise checkout (REVISE_DIR)
update-revise:
    make -C {{revise}} CC=cc build/rcc.h
    cp {{revise}}/build/rcc.h third_party/revise/rcc.h

clean:
    rm -rf build

# compare rhea with gcc on random C programs, e.g. `just fuzz 1000 3000`
fuzz from="1" to="2000": build
    @JOBS=$(nproc) bash tests/host/random.sh build/rcc/rhea build/fuzz {{from}} {{to}}
