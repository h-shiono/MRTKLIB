# consumer_tests.cmake — MRTKLIB used as a library by other CMake projects.
#
# Included from the test section of the top-level CMakeLists.txt, so that the
# timeout scaling at its end covers these tests too. Each test builds a
# small C++17 project of tests/consumer/ under ${PROJECT_BINARY_DIR}/consumer/
# with the compilers, generator and build type of this build
# (run_consumer.cmake); nothing is downloaded and nothing is written to the
# source tree. docs/guide/library.md describes what is being tested.
#
# Not registered when there is no C++ compiler (the library itself needs
# none), when cross-compiling (Emscripten included: the programs run on the
# host) or with the libFuzzer build.

include(CheckLanguage)
check_language(CXX)
if(NOT CMAKE_CXX_COMPILER)
    message(STATUS "Consumer tests: no C++ compiler found, not registered")
    return()
endif()
if(CMAKE_CROSSCOMPILING OR MRTK_FUZZ_ENGINE)
    message(STATUS "Consumer tests: not registered (cross-compiling or fuzz engine)")
    return()
endif()

set(_CONSUMER_SRC ${PROJECT_SOURCE_DIR}/tests/consumer)
set(_CONSUMER_WORK ${PROJECT_BINARY_DIR}/consumer)
set(_CONSUMER_RINEX ${PROJECT_SOURCE_DIR}/tests/data/rtklib/rinex)

# Sanitizer flags go to the consumer builds, so that the library and the
# programs are instrumented alike. Coverage flags do not: the coverage report
# is about this build, and its tool reads every .gcda file under the tree.
set(_consumer_c_flags "")
set(_consumer_cxx_flags "")
set(_consumer_linker_flags "")
if(CMAKE_C_FLAGS MATCHES "-fsanitize=")
    set(_consumer_c_flags "${CMAKE_C_FLAGS}")
    set(_consumer_cxx_flags "${CMAKE_CXX_FLAGS}")
    set(_consumer_linker_flags "${CMAKE_EXE_LINKER_FLAGS}")
endif()
if(CMAKE_BUILD_TYPE)
    set(_consumer_build_type ${CMAKE_BUILD_TYPE})
else()
    set(_consumer_build_type RelWithDebInfo)
endif()

set(_CONSUMER_DRIVER
    ${CMAKE_COMMAND}
    -DMRTKLIB=${PROJECT_SOURCE_DIR}
    -DGENERATOR=${CMAKE_GENERATOR}
    -DMAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}
    -DC_COMPILER=${CMAKE_C_COMPILER}
    -DCXX_COMPILER=${CMAKE_CXX_COMPILER}
    -DBUILD_TYPE=${_consumer_build_type}
    -DCONFIG=$<CONFIG>
    "-DC_FLAGS=${_consumer_c_flags}"
    "-DCXX_FLAGS=${_consumer_cxx_flags}"
    "-DLINKER_FLAGS=${_consumer_linker_flags}")
set(_CONSUMER_RUN ${_CONSUMER_SRC}/run_consumer.cmake)

# ── add_subdirectory() ───────────────────────────────────────────────────────
# Configure and build once (fixture); the parent's checks run at configure
# time (subdir/CMakeLists.txt), the BLAS/LAPACK symbol and install checks
# after the build. A nested build of the library compiles it again, so each
# such test reserves four of the -j slots.
set(_sub ${_CONSUMER_WORK}/subdir)
add_test(NAME consumer_subdir_build
    COMMAND ${_CONSUMER_DRIVER} -DMODE=build
        -DSOURCE=${_CONSUMER_SRC}/subdir -DBINARY=${_sub}
        -P ${_CONSUMER_RUN})
set_tests_properties(consumer_subdir_build PROPERTIES
    FIXTURES_SETUP consumer_subdir PROCESSORS 4 TIMEOUT 600 LABELS "consumer")

add_test(NAME consumer_subdir_satpos
    COMMAND ${_sub}/bin/consumer_satpos ${_CONSUMER_RINEX}/brdc1820.10n)
add_test(NAME consumer_subdir_matrix COMMAND ${_sub}/bin/consumer_matrix)
add_test(NAME consumer_subdir_link COMMAND ${_sub}/bin/consumer_link)
foreach(_cb none partial all)
    file(MAKE_DIRECTORY ${_CONSUMER_WORK}/run_cb_${_cb})
    add_test(NAME consumer_subdir_callbacks_${_cb}
        COMMAND ${_sub}/bin/consumer_cb_${_cb} ${_CONSUMER_RINEX} cb_${_cb}.pos
        WORKING_DIRECTORY ${_CONSUMER_WORK}/run_cb_${_cb})
endforeach()
set_tests_properties(consumer_subdir_satpos consumer_subdir_matrix consumer_subdir_link consumer_subdir_callbacks_none
    consumer_subdir_callbacks_partial consumer_subdir_callbacks_all PROPERTIES
    FIXTURES_REQUIRED consumer_subdir TIMEOUT 60 LABELS "consumer")

# Struct layouts: the library's view (a C program compiled with every
# compile definition and option of mrtklib) against the C++17 program's.
add_executable(consumer_abi_probe ${_CONSUMER_SRC}/src/abi_probe.c)
target_link_libraries(consumer_abi_probe PRIVATE mrtklib)
target_compile_definitions(consumer_abi_probe PRIVATE $<TARGET_PROPERTY:mrtklib,COMPILE_DEFINITIONS>)
target_compile_options(consumer_abi_probe PRIVATE $<TARGET_PROPERTY:mrtklib,COMPILE_OPTIONS>)
add_test(NAME consumer_subdir_abi
    COMMAND ${CMAKE_COMMAND} -DMODE=compare
        -DPROBE=$<TARGET_FILE:consumer_abi_probe> -DDUMP=${_sub}/bin/consumer_abi_dump
        -P ${_CONSUMER_RUN})

# The layout check: five macros changed in the program, and the generated
# header missing while MRTK_USE_BUILD_CONFIG is defined. Each must stop the
# compilation with its own message.
add_test(NAME consumer_subdir_abi_mismatch
    COMMAND ${_CONSUMER_DRIVER} -DMODE=build-fail -DBINARY=${_sub}
        -DSOURCE=${_CONSUMER_SRC}/subdir
        "-DTARGETS=consumer_mismatch_nfreq|consumer_mismatch_nexobs|consumer_mismatch_maxobs|consumer_mismatch_enaleo|consumer_mismatch_noglo|consumer_config_missing"
        "-DEXPECT=NFREQ differs|NEXOBS differs|MAXOBS differs|ENALEO differ|ENALEO differ|mrtk_build_config.h"
        -P ${_CONSUMER_RUN})
set_tests_properties(consumer_subdir_abi consumer_subdir_abi_mismatch PROPERTIES
    FIXTURES_REQUIRED consumer_subdir TIMEOUT 120 LABELS "consumer")

# Options that do not go together when embedded. Configure only.
add_test(NAME consumer_option_tests_embedded
    COMMAND ${_CONSUMER_DRIVER} -DMODE=configure-fail
        -DSOURCE=${_CONSUMER_SRC}/subdir -DBINARY=${_CONSUMER_WORK}/option_tests
        -DARGS=-DMRTK_BUILD_TESTS=ON "-DEXPECT=supported only when MRTKLIB is the top-level"
        -P ${_CONSUMER_RUN})
add_test(NAME consumer_option_deterministic_internal
    COMMAND ${_CONSUMER_DRIVER} -DMODE=configure-fail
        -DSOURCE=${_CONSUMER_SRC}/subdir -DBINARY=${_CONSUMER_WORK}/option_deterministic
        -DARGS=-DMRTK_DETERMINISTIC_BLAS=ON "-DEXPECT=MRTK_USE_LAPACK=OFF"
        -P ${_CONSUMER_RUN})
# A parent that uses an ILP64 BLAS of its own: MRTKLIB, on its internal
# matrix operations, neither objects nor changes the setting.
add_test(NAME consumer_option_parent_ilp64
    COMMAND ${_CONSUMER_DRIVER} -DMODE=configure
        -DSOURCE=${_CONSUMER_SRC}/subdir -DBINARY=${_CONSUMER_WORK}/option_ilp64
        -DARGS=-DBLA_SIZEOF_INTEGER=8
        -P ${_CONSUMER_RUN})
set_tests_properties(consumer_option_tests_embedded consumer_option_deterministic_internal
    consumer_option_parent_ilp64 PROPERTIES TIMEOUT 120 LABELS "consumer")

# ── FetchContent ─────────────────────────────────────────────────────────────
add_test(NAME consumer_fetchcontent
    COMMAND ${_CONSUMER_DRIVER} -DMODE=build
        -DSOURCE=${_CONSUMER_SRC}/fetchcontent -DBINARY=${_CONSUMER_WORK}/fetchcontent
        -P ${_CONSUMER_RUN})
set_tests_properties(consumer_fetchcontent PROPERTIES
    FIXTURES_SETUP consumer_fetchcontent PROCESSORS 4 TIMEOUT 600 LABELS "consumer")
add_test(NAME consumer_fetchcontent_satpos
    COMMAND ${_CONSUMER_WORK}/fetchcontent/bin/consumer_satpos ${_CONSUMER_RINEX}/brdc1820.10n)
set_tests_properties(consumer_fetchcontent_satpos PROPERTIES
    FIXTURES_REQUIRED consumer_fetchcontent TIMEOUT 60 LABELS "consumer")

# ── Installed package (find_package) ────────────────────────────────────────
# The rules on their own (no build), the refusal to install into the source
# tree (on a copy of it), then end to end: MRTKLIB configured on its own,
# built, installed in two layouts and moved (MODE=package-install), and C++17
# consumers that find it through mrtklib_DIR (non-standard layout) and
# through CMAKE_PREFIX_PATH (standard layout).
add_test(NAME consumer_package_rules
    COMMAND ${CMAKE_COMMAND} -DMRTKLIB=${PROJECT_SOURCE_DIR}
        -DWORK=${_CONSUMER_WORK}/package_rules -P ${_CONSUMER_SRC}/package_rules.cmake)
add_test(NAME consumer_package_guard
    COMMAND ${_CONSUMER_DRIVER} -DMODE=guard -DWORK=${_CONSUMER_WORK}/package_guard
        -P ${_CONSUMER_RUN})
set_tests_properties(consumer_package_rules consumer_package_guard PROPERTIES
    TIMEOUT 300 LABELS "consumer")

# CMAKE_PREFIX_PATH of this build, for a package whose BLAS/LAPACK is found
# through it (OpenBLAS from Homebrew).
string(REPLACE ";" "," _consumer_prefix_path "${CMAKE_PREFIX_PATH}")

# consumer_package(<name> <backend> <provider> <MRTKLIB -D args, "|"-separated>)
function(consumer_package name backend provider mrtk_args)
    set(_w ${_CONSUMER_WORK}/package_${name})
    set(_t consumer_package_${name})
    add_test(NAME ${_t}_install
        COMMAND ${_CONSUMER_DRIVER} -DMODE=package-install -DWORK=${_w} -DBACKEND=${backend}
            "-DMRTK_ARGS=${mrtk_args}" "-DPREFIX_PATH=${_consumer_prefix_path}"
            -P ${_CONSUMER_RUN})
    set_tests_properties(${_t}_install PROPERTIES
        FIXTURES_SETUP ${_t} PROCESSORS 4 TIMEOUT 600 LABELS "consumer")

    set(_forbidden "${PROJECT_SOURCE_DIR}/include|${PROJECT_SOURCE_DIR}/src|${_w}/build|${_w}/stage-std|${_w}/stage-alt")
    string(REPLACE "|" "," _forbidden_comma "${_forbidden}")
    set(_consumer_args
        "-DCONSUMER_FIND_VERSION=${PROJECT_VERSION}|-DCONSUMER_EXPECT_BACKEND=${backend}|-DCONSUMER_EXPECT_PROVIDER=${provider}|-DCONSUMER_FORBIDDEN=${_forbidden_comma}|-DCMAKE_FIND_PACKAGE_NO_PACKAGE_REGISTRY=ON")
    set(_alt_dir ${_w}/moved/alt/lib64/cmake/mrtklib)
    add_test(NAME ${_t}_dir
        COMMAND ${_CONSUMER_DRIVER} -DMODE=build -DPACKAGE=ON
            -DSOURCE=${_CONSUMER_SRC}/package -DBINARY=${_w}/consumer_dir
            "-DARGS=-Dmrtklib_DIR=${_alt_dir}|${_consumer_args}"
            "-DPREFIX_PATH=${_consumer_prefix_path}"
            "-DFORBIDDEN=${_forbidden}" -DEXPECT_DIR=${_w}/moved/alt
            -P ${_CONSUMER_RUN})
    add_test(NAME ${_t}_prefix
        COMMAND ${_CONSUMER_DRIVER} -DMODE=build -DPACKAGE=ON
            -DSOURCE=${_CONSUMER_SRC}/package -DBINARY=${_w}/consumer_prefix
            "-DARGS=${_consumer_args}"
            "-DPREFIX_PATH=${_w}/moved/std,${_consumer_prefix_path}"
            "-DFORBIDDEN=${_forbidden}" -DEXPECT_DIR=${_w}/moved/std
            -P ${_CONSUMER_RUN})
    set_tests_properties(${_t}_dir ${_t}_prefix PROPERTIES
        FIXTURES_REQUIRED ${_t} PROCESSORS 4 TIMEOUT 300 LABELS "consumer")
    set_tests_properties(${_t}_dir PROPERTIES FIXTURES_SETUP ${_t}_dir)
    set_tests_properties(${_t}_prefix PROPERTIES FIXTURES_SETUP ${_t}_prefix)

    # A version other than the installed one is not accepted (ExactVersion).
    add_test(NAME ${_t}_version
        COMMAND ${_CONSUMER_DRIVER} -DMODE=configure-fail -DPACKAGE=ON
            -DSOURCE=${_CONSUMER_SRC}/package -DBINARY=${_w}/consumer_version
            "-DARGS=-Dmrtklib_DIR=${_alt_dir}|-DCONSUMER_FIND_VERSION=0.0.1"
            "-DPREFIX_PATH=${_consumer_prefix_path}"
            "-DEXPECT=requested version"
            -P ${_CONSUMER_RUN})
    set_tests_properties(${_t}_version PROPERTIES
        FIXTURES_REQUIRED ${_t} TIMEOUT 120 LABELS "consumer")

    set(_bin ${_w}/consumer_prefix/bin)
    add_test(NAME ${_t}_satpos COMMAND ${_bin}/consumer_satpos ${_CONSUMER_RINEX}/brdc1820.10n)
    add_test(NAME ${_t}_matrix COMMAND ${_bin}/consumer_matrix)
    add_test(NAME ${_t}_link COMMAND ${_bin}/consumer_link)
    # Outside ${_w}, which the install test empties first.
    file(MAKE_DIRECTORY ${_CONSUMER_WORK}/run_package_${name}_cb)
    add_test(NAME ${_t}_callbacks
        COMMAND ${_bin}/consumer_cb_all ${_CONSUMER_RINEX} cb_all.pos
        WORKING_DIRECTORY ${_CONSUMER_WORK}/run_package_${name}_cb)
    set_tests_properties(${_t}_satpos ${_t}_matrix ${_t}_link ${_t}_callbacks PROPERTIES
        FIXTURES_REQUIRED "${_t};${_t}_prefix" TIMEOUT 60 LABELS "consumer")

    set(_dbin ${_w}/consumer_dir/bin)
    add_test(NAME ${_t}_dir_matrix COMMAND ${_dbin}/consumer_matrix)
    add_test(NAME ${_t}_abi
        COMMAND ${CMAKE_COMMAND} -DMODE=compare
            -DPROBE=$<TARGET_FILE:consumer_abi_probe> -DDUMP=${_dbin}/consumer_abi_dump
            -P ${_CONSUMER_RUN})
    add_test(NAME ${_t}_abi_mismatch
        COMMAND ${_CONSUMER_DRIVER} -DMODE=build-fail -DBINARY=${_w}/consumer_dir
            -DSOURCE=${_CONSUMER_SRC}/package
            "-DTARGETS=consumer_mismatch_nfreq|consumer_mismatch_nexobs|consumer_mismatch_maxobs|consumer_mismatch_enaleo|consumer_mismatch_noglo"
            "-DEXPECT=NFREQ differs|NEXOBS differs|MAXOBS differs|ENALEO differ|ENALEO differ"
            -P ${_CONSUMER_RUN})
    set_tests_properties(${_t}_dir_matrix ${_t}_abi ${_t}_abi_mismatch PROPERTIES
        FIXTURES_REQUIRED "${_t};${_t}_dir" TIMEOUT 120 LABELS "consumer")
endfunction()

# Every build: a package with the internal matrix operations.
consumer_package(internal internal "" "")
# The LP64 check on stand-in BLAS libraries (LP64, ILP64 under a neutral
# name, OpenBLAS-like with and without USE64BITINT), directly and through
# copies of the internal package patched to name them.
add_test(NAME consumer_package_blas_check
    COMMAND ${_CONSUMER_DRIVER} -DMODE=blas-check -DWORK=${_CONSUMER_WORK}/package_blas_check
        -DPACKAGE_PREFIX=${_CONSUMER_WORK}/package_internal/moved/std
        -P ${_CONSUMER_RUN})
set_tests_properties(consumer_package_blas_check PROPERTIES
    FIXTURES_REQUIRED consumer_package_internal TIMEOUT 300 LABELS "consumer")
# And one with the external BLAS/LAPACK of this build, when it has one the
# package supports. Its install test fails if MRTKLIB falls back to the
# internal operations instead.
if(MRTK_PACKAGE_BACKEND STREQUAL "lapack" AND NOT MRTK_PACKAGE_LAPACK_UNSUPPORTED)
    set(_consumer_lapack_args "-DMRTK_USE_LAPACK=ON")
    if(MRTK_DETERMINISTIC_BLAS)
        string(APPEND _consumer_lapack_args "|-DMRTK_DETERMINISTIC_BLAS=ON")
    endif()
    # The same vendor this build was asked for, so that the nested build
    # resolves the same BLAS/LAPACK.
    if(BLA_VENDOR)
        string(APPEND _consumer_lapack_args "|-DBLA_VENDOR=${BLA_VENDOR}")
    endif()
    consumer_package(lapack lapack "${MRTK_PACKAGE_LAPACK_PROVIDER}" "${_consumer_lapack_args}")
endif()
