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

# regenerate third_party/revise/rcc.h from a revise checkout (REVISE_DIR)
update-revise:
    make -C {{revise}} CC=cc build/rcc.h
    cp {{revise}}/build/rcc.h third_party/revise/rcc.h

clean:
    rm -rf build

# compare rhea with gcc on random C programs, e.g. `just fuzz 1000 3000`
fuzz from="1" to="2000": build
    @JOBS=$(nproc) bash tests/host/random.sh build/rcc/rhea build/fuzz {{from}} {{to}}
