# run_consumer.cmake — driver of the consumer tests (cmake -P).
#
# Configures and builds a consumer project under the build tree of MRTKLIB,
# with the compilers, generator and build type of that build, and runs the
# checks that need the result. Registered by consumer_tests.cmake.
#
#   -DMODE=build            configure + build all; then the static library
#                           must have no BLAS/LAPACK symbol, and the parent's
#                           install must hold only the parent's program
#   -DMODE=configure        configure only, which must succeed
#   -DMODE=configure-fail   configure only, which must fail with EXPECT
#   -DMODE=build-fail       build each of TARGETS, which must fail with EXPECT
#                           (a "|"-separated list, one per target)
#   -DMODE=compare          run PROBE and DUMP, whose outputs must be equal
#
# Common inputs: SOURCE (consumer project), BINARY (its build directory),
# MRTKLIB (MRTKLIB source tree), GENERATOR, MAKE_PROGRAM, C_COMPILER,
# CXX_COMPILER, BUILD_TYPE, C_FLAGS, CXX_FLAGS, LINKER_FLAGS, and ARGS: more
# -D arguments for the configure step, separated by "|". CONFIG, the
# configuration ctest runs ($<CONFIG>), replaces BUILD_TYPE when it is set: a
# multi-config build has no CMAKE_BUILD_TYPE, and the consumer is built and
# installed in the configuration under test.

cmake_minimum_required(VERSION 3.15)

if(CONFIG)
    set(BUILD_TYPE ${CONFIG})
endif()

function(fail)
    string(REPLACE ";" " " _msg "${ARGN}")
    message(FATAL_ERROR "${_msg}")
endfunction()

function(consumer_configure out_rc out_log)
    set(_args -S ${SOURCE} -B ${BINARY} -G "${GENERATOR}"
        -DCONSUMER_MRTKLIB_DIR=${MRTKLIB}
        -DFETCHCONTENT_SOURCE_DIR_MRTKLIB=${MRTKLIB}
        -DFETCHCONTENT_FULLY_DISCONNECTED=ON
        -DCMAKE_C_COMPILER=${C_COMPILER}
        -DCMAKE_CXX_COMPILER=${CXX_COMPILER}
        -DCMAKE_BUILD_TYPE=${BUILD_TYPE}
        "-DCMAKE_C_FLAGS=${C_FLAGS}"
        "-DCMAKE_CXX_FLAGS=${CXX_FLAGS}"
        "-DCMAKE_EXE_LINKER_FLAGS=${LINKER_FLAGS}")
    if(MAKE_PROGRAM)
        list(APPEND _args -DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM})
    endif()
    if(ARGS)
        string(REPLACE "|" ";" _extra "${ARGS}")
        list(APPEND _args ${_extra})
    endif()
    execute_process(COMMAND ${CMAKE_COMMAND} ${_args}
        RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
    set(${out_rc} ${_rc} PARENT_SCOPE)
    set(${out_log} "${_out}" PARENT_SCOPE)
endfunction()

if(MODE STREQUAL "compare")
    execute_process(COMMAND ${PROBE} RESULT_VARIABLE _rc1 OUTPUT_VARIABLE _probe)
    execute_process(COMMAND ${DUMP} RESULT_VARIABLE _rc2 OUTPUT_VARIABLE _dump)
    if(NOT _rc1 EQUAL 0 OR NOT _rc2 EQUAL 0)
        fail("probe exited ${_rc1}, dump exited ${_rc2}")
    endif()
    message("${_dump}")
    if(NOT _probe STREQUAL _dump)
        fail("layouts differ between the library (C) and the program (C++17):\n"
             "library:\n${_probe}\nprogram:\n${_dump}")
    endif()
    string(REGEX MATCHALL "\n" _lines "${_dump}")
    list(LENGTH _lines _n)
    message("${_n} sizes and offsets identical in C and C++17")
    return()
endif()

foreach(_v SOURCE BINARY MRTKLIB GENERATOR C_COMPILER CXX_COMPILER)
    if(NOT ${_v})
        fail("run_consumer.cmake: ${_v} is not set")
    endif()
endforeach()

if(MODE STREQUAL "configure-fail" OR MODE STREQUAL "configure")
    # A fresh directory each time: the result must not depend on a cache
    # left by an earlier run.
    file(REMOVE_RECURSE ${BINARY})
    consumer_configure(_rc _log)
    if(MODE STREQUAL "configure")
        if(NOT _rc EQUAL 0)
            fail("configure failed:\n${_log}")
        endif()
        message("configure succeeded")
        return()
    endif()
    if(_rc EQUAL 0)
        fail("configure succeeded, expected an error matching '${EXPECT}':\n${_log}")
    endif()
    if(NOT _log MATCHES "${EXPECT}")
        fail("configure failed without the expected message '${EXPECT}':\n${_log}")
    endif()
    message("configure failed as expected ('${EXPECT}')")
    return()
endif()

if(MODE STREQUAL "build-fail")
    string(REPLACE "|" ";" _targets "${TARGETS}")
    string(REPLACE "|" ";" _expects "${EXPECT}")
    list(LENGTH _targets _n)
    math(EXPR _last "${_n} - 1")
    foreach(_i RANGE ${_last})
        list(GET _targets ${_i} _t)
        list(GET _expects ${_i} _e)
        execute_process(COMMAND ${CMAKE_COMMAND} --build ${BINARY} --config ${BUILD_TYPE} --target ${_t}
            RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
        if(_rc EQUAL 0)
            fail("${_t} compiled; expected an error matching '${_e}'")
        endif()
        if(NOT _out MATCHES "${_e}")
            fail("${_t} failed without the expected message '${_e}':\n${_out}")
        endif()
        message("${_t}: failed as expected ('${_e}')")
    endforeach()
    return()
endif()

if(NOT MODE STREQUAL "build")
    fail("run_consumer.cmake: unknown MODE '${MODE}'")
endif()

# From scratch, so that the parent's checks see what MRTKLIB adds to an
# empty cache, not what an earlier run left there.
file(REMOVE_RECURSE ${BINARY})
consumer_configure(_rc _log)
if(NOT _rc EQUAL 0)
    fail("configure failed:\n${_log}")
endif()
message("${_log}")
execute_process(COMMAND ${CMAKE_COMMAND} --build ${BINARY} --config ${BUILD_TYPE} --parallel 4
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
if(NOT _rc EQUAL 0)
    fail("build failed:\n${_out}")
endif()

# The library must not depend on a BLAS/LAPACK: no undefined BLAS/LAPACK
# symbol in any of its members.
file(GLOB_RECURSE _libs ${BINARY}/*mrtklib.a)
list(LENGTH _libs _nlibs)
if(NOT _nlibs EQUAL 1)
    fail("expected one libmrtklib.a under ${BINARY}, found: ${_libs}")
endif()
file(STRINGS ${BINARY}/CMakeCache.txt _nm REGEX "^CMAKE_NM:")
string(REGEX REPLACE "^CMAKE_NM:[A-Z]+=" "" _nm "${_nm}")
if(_nm)
    execute_process(COMMAND ${_nm} -u ${_libs}
        RESULT_VARIABLE _rc OUTPUT_VARIABLE _undef ERROR_QUIET)
    if(NOT _rc EQUAL 0)
        fail("${_nm} -u ${_libs} failed")
    endif()
    string(REPLACE "\n" ";" _undef "${_undef}")
    set(_hits "")
    foreach(_sym IN LISTS _undef)
        string(STRIP "${_sym}" _sym)
        # GNU nm prints "U name", Apple nm the bare name: keep the last field.
        string(REGEX REPLACE "^.*[ \t]" "" _sym "${_sym}")
        # Fortran LAPACK/BLAS names (dgetrf_, dgemm_, ...), CBLAS, OpenBLAS.
        if(_sym MATCHES "^_?d[a-z][a-z][a-z]+_$" OR _sym MATCHES "^_?(cblas_|openblas_)")
            list(APPEND _hits ${_sym})
        endif()
    endforeach()
    if(_hits)
        list(REMOVE_DUPLICATES _hits)
        fail("libmrtklib.a refers to BLAS/LAPACK symbols: ${_hits}")
    endif()
    message("libmrtklib.a: no BLAS/LAPACK symbol")
else()
    message("CMAKE_NM not found; BLAS/LAPACK symbol check skipped")
endif()

# The parent's install: only what the parent installs, nothing of MRTKLIB.
set(_prefix ${BINARY}/parent-install)
file(REMOVE_RECURSE ${_prefix})
execute_process(COMMAND ${CMAKE_COMMAND} --install ${BINARY} --config ${BUILD_TYPE} --prefix ${_prefix}
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
if(NOT _rc EQUAL 0)
    fail("install failed:\n${_out}")
endif()
file(GLOB_RECURSE _installed RELATIVE ${_prefix} ${_prefix}/*)
if(NOT _installed STREQUAL "bin/consumer_satpos")
    fail("the parent's install holds more than its own program: ${_installed}")
endif()
message("parent install: ${_installed}")
