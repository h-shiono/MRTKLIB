# Stand-in BLAS/LAPACK libraries for the consumer_package_blas_check test.
cmake_minimum_required(VERSION 3.15)
project(blas_shims LANGUAGES C)

set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
foreach(_cfg IN LISTS CMAKE_CONFIGURATION_TYPES ITEMS ${CMAKE_BUILD_TYPE})
    string(TOUPPER "${_cfg}" _cfg)
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY_${_cfg} ${CMAKE_BINARY_DIR}/lib)
endforeach()

function(shim name)
    add_library(${name} SHARED shim.c)
    target_compile_definitions(${name} PRIVATE ${ARGN})
endfunction()

# Names that say nothing about the integer width, as an ILP64 build
# installed under the LP64 name would have (P-02).
shim(mrtkshimgood)
shim(mrtkshimwide SHIM_ILP64)
shim(mrtkshimnone SHIM_NO_IDAMAX)
shim(mrtkshimobgood "SHIM_OPENBLAS=\"OpenBLAS 0.3 NO_AFFINITY shim MAX_THREADS=4\"")
shim(mrtkshimobwide "SHIM_OPENBLAS=\"OpenBLAS 0.3 USE64BITINT NO_AFFINITY shim MAX_THREADS=4\"")
shim(mrtkshimobnothreads "SHIM_OPENBLAS=\"OpenBLAS 0.3 NO_AFFINITY shim MAX_THREADS=4\"" SHIM_NO_THREADS)
# A LAPACK and a BLAS as separate libraries, as a Linux distribution ships
# them: the BLAS alone (no dgetrf_), and a LAPACK alone, LP64 or ILP64.
shim(mrtkshimblas SHIM_NO_DGETRF)
shim(mrtkshimlapackgood SHIM_NO_IDAMAX)
shim(mrtkshimlapackwide SHIM_NO_IDAMAX SHIM_LAPACK_ILP64)
