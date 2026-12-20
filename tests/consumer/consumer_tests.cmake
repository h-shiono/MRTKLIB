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
add_test(NAME consumer_subdir_link COMMAND ${_sub}/bin/consumer_link)
foreach(_cb none partial all)
    file(MAKE_DIRECTORY ${_CONSUMER_WORK}/run_cb_${_cb})
    add_test(NAME consumer_subdir_callbacks_${_cb}
        COMMAND ${_sub}/bin/consumer_cb_${_cb} ${_CONSUMER_RINEX} cb_${_cb}.pos
        WORKING_DIRECTORY ${_CONSUMER_WORK}/run_cb_${_cb})
endforeach()
set_tests_properties(consumer_subdir_satpos consumer_subdir_link consumer_subdir_callbacks_none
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
