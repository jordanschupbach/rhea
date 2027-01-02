cmake_minimum_required(VERSION 3.20)
project(rhea VERSION 0.1.0 LANGUAGES C)

option(RHEA_SANITIZE "Build with the address and undefined behaviour sanitizers" OFF)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_path(OPENCL_HEADERS CL/cl_icd.h HINTS $ENV{RHEA_OPENCL_HEADERS} REQUIRED
          DOC "The directory with the Khronos headers in CL/")

find_path(VULKAN_HEADERS vulkan/vulkan_core.h HINTS $ENV{RHEA_VULKAN_HEADERS} REQUIRED
          DOC "The directory with the Khronos headers in vulkan/")

# revise's rcc is a small compiler: it has no SSE intrinsics, which the Khronos
# headers would use.
execute_process(COMMAND ${CMAKE_C_COMPILER} --version OUTPUT_VARIABLE version ERROR_QUIET)
if(version MATCHES "^rcc ")
  set(RHEA_WITH_RCC ON)
  add_compile_options(-U__SSE__ -U__SSE2__)
else()
  add_compile_options(-Wall -Wextra -Wno-unknown-pragmas -Wno-unused-parameter -Wno-missing-field-initializers)
endif()
if(RHEA_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

# The built-in functions, as text in a header.
set(gen ${CMAKE_BINARY_DIR}/gen)
set(cc_dir ${CMAKE_SOURCE_DIR}/src/cc)
function(rhea_embed out)
  add_custom_command(OUTPUT ${out} COMMAND ${CMAKE_COMMAND} -DOUT=${out} "-DFILES=${ARGN}" -P ${CMAKE_SOURCE_DIR}/cmake/embed.cmake DEPENDS ${ARGN} cmake/embed.cmake VERBATIM)
endfunction()
rhea_embed(${gen}/cl_text.h ${cc_dir}/macros.cl ${cc_dir}/host_lib.c)
rhea_embed(${gen}/prelude_text.h ${cc_dir}/prelude.cl ${cc_dir}/image.cl ${cc_dir}/group.cl ${cc_dir}/rules.cl)

# The compiler, for OpenCL C.
file(GLOB cc_parts CONFIGURE_DEPENDS src/cc/*.c src/cc/*.h src/cc/cxx/*)
# The functions written in OpenCL C go through our own preprocessor first, one by one.
add_executable(make_prelude cmake/prelude.c)
target_include_directories(make_prelude PRIVATE ${gen} src/cc)
target_link_libraries(make_prelude PRIVATE m)
set_property(SOURCE cmake/prelude.c APPEND PROPERTY OBJECT_DEPENDS "${cc_parts};${gen}/cl_text.h;${gen}/prelude_text.h")
set_property(SOURCE cmake/prelude.c PROPERTY COMPILE_OPTIONS "-O0;-w") # it only runs once
add_custom_command(OUTPUT ${gen}/cl_prelude.h COMMAND make_prelude ${gen}/cl_prelude.h DEPENDS make_prelude VERBATIM)
add_library(rhcc OBJECT src/cc/cc.c)
target_include_directories(rhcc PRIVATE ${gen})
set_property(SOURCE src/cc/cc.c APPEND PROPERTY OBJECT_DEPENDS "${cc_parts};${gen}/cl_text.h;${gen}/cl_prelude.h")

add_executable(rhea src/driver/main.c src/driver/host.c src/driver/link.c $<TARGET_OBJECTS:rhcc>)
target_include_directories(rhea PRIVATE src/cc)
# Where the C library is, for `rhea file.c`. Systems like NixOS have none in /usr.
foreach(what INCLUDE LIBRARY LINKER)
  set(from ${what}_PATH)
  if(what STREQUAL LINKER)
    set(from DYNAMIC_LINKER)
  endif()
  set(RHEA_DEFAULT_${what} "$ENV{RCC_${from}}" CACHE STRING "The default of RHEA_${from}")
  set_property(SOURCE src/driver/host.c APPEND PROPERTY COMPILE_DEFINITIONS "RHEA_DEFAULT_${what}=\"${RHEA_DEFAULT_${what}}\"")
endforeach()
# The helper functions of GCC, which object files and libraries made by it may call.
find_program(RHEA_GCC NAMES gcc cc)
if(RHEA_GCC)
  execute_process(COMMAND ${RHEA_GCC} -print-libgcc-file-name OUTPUT_VARIABLE libgcc OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  get_filename_component(libgcc "${libgcc}" DIRECTORY)
  if(IS_DIRECTORY "${libgcc}")
    set_property(SOURCE src/driver/host.c APPEND PROPERTY COMPILE_DEFINITIONS "RHEA_LIBGCC=\"${libgcc}\"")
  endif()
endif()
# And the headers and the library of C++.
find_program(RHEA_GXX NAMES g++ c++)
set(cxx_dirs "")
set(cxx_libs "")
if(RHEA_GXX)
  file(WRITE ${CMAKE_BINARY_DIR}/empty.cc "")
  execute_process(COMMAND ${RHEA_GXX} -E -v ${CMAKE_BINARY_DIR}/empty.cc OUTPUT_QUIET ERROR_VARIABLE said)
  string(REGEX MATCHALL "\n [^\n]*c\\+\\+[^\n]*" found "${said}")
  foreach(d IN LISTS found)
    string(STRIP "${d}" d)
    if(IS_DIRECTORY "${d}")
      get_filename_component(d "${d}" REALPATH)
      string(APPEND cxx_dirs "${d}:")
    endif()
  endforeach()
  execute_process(COMMAND ${RHEA_GXX} -print-file-name=libstdc++.so OUTPUT_VARIABLE cxx_libs OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  get_filename_component(cxx_libs "${cxx_libs}" DIRECTORY)
endif()
set(RHEA_DEFAULT_CXX_INCLUDE "${cxx_dirs}" CACHE STRING "The default of RHEA_CXX_INCLUDE_PATH")
set_property(SOURCE src/driver/host.c APPEND PROPERTY COMPILE_DEFINITIONS "RHEA_DEFAULT_CXX_INCLUDE=\"${RHEA_DEFAULT_CXX_INCLUDE}\"" "RHEA_CXXLIB=\"${cxx_libs}\"")
target_link_libraries(rhea PRIVATE m)
# rhea++ is the same command, for C++: it also links the C++ library.
add_custom_command(TARGET rhea POST_BUILD COMMAND ${CMAKE_COMMAND} -E create_symlink rhea rhea++ WORKING_DIRECTORY ${CMAKE_BINARY_DIR})

# The OpenCL library, for direct linking or behind an ICD loader.
file(GLOB cl_parts CONFIGURE_DEPENDS src/cl/*.c src/cl/*.h)
add_library(OpenCL SHARED src/cl/opencl.c $<TARGET_OBJECTS:rhcc>)
set_target_properties(OpenCL PROPERTIES VERSION 1.0.0 SOVERSION 1)
target_include_directories(OpenCL PRIVATE src/cc ${OPENCL_HEADERS} ${VULKAN_HEADERS})
target_link_libraries(OpenCL PRIVATE m dl pthread)
# Its functions have versions. rcc cannot write those, but our own linker can: it links the library again.
if(NOT RHEA_WITH_RCC)
  target_link_options(OpenCL PRIVATE -Wl,--version-script=${CMAKE_SOURCE_DIR}/src/cl/opencl.map)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64" AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_dependencies(OpenCL rhea)
  add_custom_command(TARGET OpenCL POST_BUILD
    COMMAND rhea -shared -o $<TARGET_FILE:OpenCL> $<TARGET_OBJECTS:OpenCL> $<TARGET_OBJECTS:rhcc> -lm -ldl -lpthread
            -Wl,-soname,$<TARGET_SONAME_FILE_NAME:OpenCL> -Wl,--version-script=${CMAKE_SOURCE_DIR}/src/cl/opencl.map
    COMMAND_EXPAND_LISTS VERBATIM)
endif()
set_property(TARGET OpenCL APPEND PROPERTY LINK_DEPENDS ${CMAKE_SOURCE_DIR}/src/cl/opencl.map)
set_property(SOURCE src/cl/opencl.c APPEND PROPERTY OBJECT_DEPENDS "${cl_parts};${CMAKE_SOURCE_DIR}/src/cc/rhcc.h")
set_property(SOURCE src/cl/opencl.c PROPERTY COMPILE_OPTIONS -Wno-unused-parameter)

enable_testing()
include(tests/tests.cmake)

# `cmake --install build/rcc --prefix DIR`: the library, the command, and the
# file by which ICD loaders find the library.
set(CMAKE_INSTALL_LIBDIR lib CACHE PATH "Where libraries go") # CMake cannot guess it with rcc
include(GNUInstallDirs)
install(TARGETS OpenCL rhea)
install(PROGRAMS ${CMAKE_BINARY_DIR}/rhea++ DESTINATION ${CMAKE_INSTALL_BINDIR})
install(CODE "file(WRITE \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/etc/OpenCL/vendors/rhea.icd\" \"\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_LIBDIR}/libOpenCL.so.1\\n\")")
