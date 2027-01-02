{
  description = "rhea: an OpenCL implementation and C compiler";
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixpkgs-unstable";
  inputs.systems.url = "github:nix-systems/default";
  inputs.flake-utils = {
    url = "github:numtide/flake-utils";
    inputs.systems.follows = "systems";
  };

  outputs =
    { nixpkgs, flake-utils, ... }:
    flake-utils.lib.eachDefaultSystem (
      system:
      let
        pkgs = nixpkgs.legacyPackages.${system};
        inherit (pkgs) lib stdenv;
        # NVIDIA's compilers, which are not free software: only for the shell "bench".
        cuda =
          (import nixpkgs {
            inherit system;
            config.allowUnfreePredicate = p: lib.any (l: l.shortName or "" == "CUDA EULA" || lib.hasPrefix "NVidia" (l.shortName or "")) (lib.toList p.meta.license);
          }).cudaPackages;
      in
      rec {
        # `just bench-compile`: other compilers to compare with. Without the scripts that nixpkgs
        # puts around gcc and clang, which take time themselves.
        devShells.bench = devShells.default.overrideAttrs (old: {
          BENCH_GCC = "${stdenv.cc.cc}/bin/gcc";
          BENCH_AS = "${stdenv.cc.bintools.bintools}/bin";
          BENCH_CLANG = "${pkgs.llvmPackages.clang-unwrapped}/bin/clang";
          BENCH_TCC = "${pkgs.tinycc.out}/bin/tcc";
          BENCH_LIBC_INCLUDE = "${lib.getDev stdenv.cc.libc}/include";
          BENCH_POCL = "${pkgs.pocl}/etc/OpenCL/vendors";
          BENCH_NVCC = "${cuda.cuda_nvcc}/bin/nvcc -I${lib.getInclude cuda.cuda_cudart}/include -I${lib.getInclude cuda.cuda_crt}/include";
          BENCH_PTXAS = "${cuda.cuda_nvcc}/bin/ptxas";
          BENCH_NVRTC = "${lib.getLib cuda.cuda_nvrtc}/lib/libnvrtc.so";
        });
        devShells.default = pkgs.mkShell (
          {
            packages = [
              pkgs.cmake
              pkgs.ninja
              pkgs.just
              pkgs.opencl-headers
              pkgs.ocl-icd # an ICD loader, to test rhea behind one
              pkgs.clinfo
              pkgs.vulkan-headers
              pkgs.spirv-tools # to check the code for Vulkan
            ]
            ++ lib.optionals stdenv.hostPlatform.isLinux [ pkgs.gdb ];
            hardeningDisable = [ "all" ];
            RHEA_VULKAN_HEADERS = "${pkgs.vulkan-headers}/include";
            RHEA_OPENCL_HEADERS = "${pkgs.opencl-headers}/include";
          }
          // lib.optionalAttrs stdenv.hostPlatform.isLinux {
            # Where rcc finds the C library, since NixOS has no /usr/include.
            RCC_INCLUDE_PATH = "${lib.getDev stdenv.cc.libc}/include";
            RCC_LIBRARY_PATH = "${lib.getLib stdenv.cc.libc}/lib";
            RCC_DYNAMIC_LINKER = stdenv.cc.bintools.dynamicLinker;
            # To run tests through the Vulkan loader, with its checks of how the API is used.
            RHEA_TEST_VULKAN_LOADER = "${lib.getLib pkgs.vulkan-loader}/lib";
            RHEA_TEST_VULKAN_LAYERS = "${pkgs.vulkan-validation-layers}/share/vulkan/explicit_layer.d";
            RHEA_TEST_ICD_LOADER = "${lib.getLib pkgs.ocl-icd}/lib/libOpenCL.so.1";
          }
        );
      }
    );
}
