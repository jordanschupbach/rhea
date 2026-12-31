# Every test program runs on each kind of device; it is skipped (77) when the
# machine has none: the CPU, the first GPU, those of AMD and Intel, and NVIDIA's
# through CUDA. "checked" is the first GPU again, while the Khronos validation
# layer looks for wrong uses of Vulkan and wrong code.
# With sanitizers: the NVIDIA driver maps memory where the address sanitizer
# wants to have none, and keeps some until exit.
set(san_env "ASAN_OPTIONS=protect_shadow_gap=0;LSAN_OPTIONS=suppressions=${CMAKE_SOURCE_DIR}/tests/lsan.txt:print_suppressions=0")
if(RHEA_SANITIZE AND EXISTS /run/opengl-driver/lib) # its dlopen does not find the driver's other libraries on NixOS
  set(driver_dir ":/run/opengl-driver/lib")
  list(APPEND san_env "LD_LIBRARY_PATH=/run/opengl-driver/lib")
endif()

function(rhea_test name)
  add_executable(test_${name} tests/${name}.c)
  target_include_directories(test_${name} PRIVATE ${OPENCL_HEADERS})
  target_link_libraries(test_${name} PRIVATE OpenCL m)
  set_property(SOURCE tests/${name}.c APPEND PROPERTY OBJECT_DEPENDS ${CMAKE_SOURCE_DIR}/tests/test.h)
  foreach(dev cpu gpu amd intel cuda)
    if(dev MATCHES "cpu|gpu")
      set(pick "RHEA_DEVICES=${dev}")
    else()
      set(pick "RHEA_DEVICES=gpu;RHEA_GPU=${dev}")
    endif()
    add_test(NAME ${name}-${dev} COMMAND test_${name})
    set_property(TEST ${name}-${dev} PROPERTY ENVIRONMENT "${pick};${san_env}")
    set_property(TEST ${name}-${dev} PROPERTY SKIP_RETURN_CODE 77)
  endforeach()
  if(DEFINED ENV{RHEA_TEST_VULKAN_LAYERS} AND NOT RHEA_SANITIZE)
    add_test(NAME ${name}-checked COMMAND test_${name})
    set_property(TEST ${name}-checked PROPERTY ENVIRONMENT "RHEA_DEVICES=gpu;RHEA_GPU=vulkan;VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation;VK_LAYER_PATH=$ENV{RHEA_TEST_VULKAN_LAYERS};LD_LIBRARY_PATH=$ENV{RHEA_TEST_VULKAN_LOADER};XDG_DATA_DIRS=/run/opengl-driver/share:/usr/local/share:/usr/share")
    set_property(TEST ${name}-checked PROPERTY SKIP_RETURN_CODE 77)
    set_property(TEST ${name}-checked PROPERTY FAIL_REGULAR_EXPRESSION "VUID-|Validation Error")
  endif()
endfunction()

rhea_test(lang)
rhea_test(ints)
rhea_test(flow)
rhea_test(api)
rhea_test(math)
target_link_libraries(test_api PRIVATE pthread)
# our own math functions, which GPUs always use, on the CPU too
add_test(NAME math-soft COMMAND test_math)
set_property(TEST math-soft PROPERTY ENVIRONMENT "RHEA_DEVICES=cpu;RHEA_SOFT_MATH=1")

# The same library behind an ICD loader, as installed systems use it.
if(DEFINED ENV{RHEA_TEST_ICD_LOADER})
  get_filename_component(loader_dir $ENV{RHEA_TEST_ICD_LOADER} DIRECTORY)
  file(GENERATE OUTPUT ${CMAKE_BINARY_DIR}/vendors/rhea.icd CONTENT "$<TARGET_FILE:OpenCL>\n")
  foreach(dev cpu gpu)
    add_test(NAME api-icd-${dev} COMMAND test_api)
    set_property(TEST api-icd-${dev} PROPERTY ENVIRONMENT "RHEA_DEVICES=${dev};${san_env};LD_LIBRARY_PATH=${loader_dir}${driver_dir};OCL_ICD_VENDORS=${CMAKE_BINARY_DIR}/vendors")
    set_property(TEST api-icd-${dev} PROPERTY SKIP_RETURN_CODE 77)
  endforeach()
endif()

# All devices in one context.
add_test(NAME api-all COMMAND test_api)
set_property(TEST api-all PROPERTY ENVIRONMENT "${san_env}")

# The example checks its results too.
add_executable(bench examples/bench.c)
target_include_directories(bench PRIVATE ${OPENCL_HEADERS})
target_link_libraries(bench PRIVATE OpenCL m)
add_test(NAME example COMMAND bench)
set_property(TEST example PROPERTY ENVIRONMENT "${san_env}")
