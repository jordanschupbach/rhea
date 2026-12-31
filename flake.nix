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
      in
      {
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
