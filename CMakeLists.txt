cmake_minimum_required(VERSION 3.15)
project(MRTKLIB VERSION 0.7.20 LANGUAGES C)

# ── Standalone or embedded (docs/guide/library.md) ───────────────────────────
# MRTKLIB is the top-level project when it is configured on its own, and
# embedded when another project brings it in with add_subdirectory() or
# FetchContent. PROJECT_IS_TOP_LEVEL needs CMake 3.21; this is the 3.15 form.
# Embedded, only the library is built by default: no applications, tests,
# documentation or install rules, and no external BLAS/LAPACK.
if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
    set(MRTK_IS_TOP_LEVEL ON)
else()
    set(MRTK_IS_TOP_LEVEL OFF)
endif()
option(MRTK_BUILD_APPS "Build the mrtk command-line application" ${MRTK_IS_TOP_LEVEL})
if(MRTK_IS_TOP_LEVEL AND MRTK_BUILD_APPS)
    set(_mrtk_tests_default ON)
else()
    set(_mrtk_tests_default OFF)
endif()
option(MRTK_BUILD_TESTS "Build and register the MRTKLIB test suite (needs MRTK_BUILD_APPS)"
    ${_mrtk_tests_default})
unset(_mrtk_tests_default)
option(MRTK_BUILD_DOCS "Define the mrtk_doc (Doxygen) target when Doxygen is found"
    ${MRTK_IS_TOP_LEVEL})
option(MRTK_BUILD_UTILS "Build the utility tools under util/" OFF)
option(MRTK_INSTALL "Generate the MRTKLIB install rules" ${MRTK_IS_TOP_LEVEL})
option(MRTK_USE_LAPACK "Use an external BLAS/LAPACK for the matrix operations (OFF: internal)"
    ${MRTK_IS_TOP_LEVEL})
option(MRTK_DETERMINISTIC_BLAS
    "Pin BLAS to single-threaded OpenBLAS for bit-reproducible results" OFF)
# The test suite runs $<TARGET_FILE:mrtk> and its paths assume the source and
# build trees of a standalone configuration.
if(MRTK_BUILD_TESTS AND NOT MRTK_IS_TOP_LEVEL)
    message(FATAL_ERROR
        "MRTK_BUILD_TESTS=ON is supported only when MRTKLIB is the top-level "
        "project. To run the MRTKLIB tests, configure MRTKLIB on its own:\n"
        "  cmake --preset default   (in the MRTKLIB source tree)\n"
        "  cmake --build build\n"
        "  ctest --test-dir build --output-on-failure")
endif()
if(MRTK_BUILD_TESTS AND NOT MRTK_BUILD_APPS)
    message(FATAL_ERROR
        "MRTK_BUILD_TESTS=ON needs MRTK_BUILD_APPS=ON: the tests run the mrtk application.")
endif()
if(MRTK_DETERMINISTIC_BLAS AND NOT MRTK_USE_LAPACK)
    message(FATAL_ERROR
        "MRTK_DETERMINISTIC_BLAS=ON pins the external OpenBLAS, but MRTK_USE_LAPACK=OFF "
        "selects the internal matrix operations. Set MRTK_USE_LAPACK=ON, or leave "
        "MRTK_DETERMINISTIC_BLAS OFF.")
endif()

# ── Version header generation ─────────────────────────────────────────────────
set(MRTKLIB_VERSION_MAJOR ${PROJECT_VERSION_MAJOR})
set(MRTKLIB_VERSION_MINOR ${PROJECT_VERSION_MINOR})
set(MRTKLIB_VERSION_PATCH ${PROJECT_VERSION_PATCH})
set(MRTKLIB_VERSION_STRING ${PROJECT_VERSION})
configure_file(
    ${PROJECT_SOURCE_DIR}/include/mrtklib/mrtk_version.h.in
    ${PROJECT_BINARY_DIR}/include/mrtklib/mrtk_version.h
    @ONLY
)

# ── Build-time git hash for `mrtk --version` (#120) ──────────────────────────
# Regenerates ${PROJECT_BINARY_DIR}/generated/mrtk_git_version.c on every build.
# The script only rewrites the file when the resolved hash changes, so a
# no-op build does not recompile unrelated translation units. It reads the
# git checkout of MRTKLIB itself: an embedded copy without its own .git
# reports "unknown", never the hash of the enclosing project.
set(MRTK_GIT_VERSION_C ${PROJECT_BINARY_DIR}/generated/mrtk_git_version.c)
add_custom_target(mrtk_git_version_gen ALL
    COMMAND ${CMAKE_COMMAND}
        -DSOURCE_DIR=${PROJECT_SOURCE_DIR}
        -DBINARY_DIR=${PROJECT_BINARY_DIR}
        -P ${PROJECT_SOURCE_DIR}/cmake/GenerateGitVersion.cmake
    BYPRODUCTS ${MRTK_GIT_VERSION_C}
    COMMENT "Refreshing mrtk git version metadata"
    VERBATIM
)
# Materialise the file at configure time so the first build has something to
# compile; subsequent builds get refreshed by the custom target above.
execute_process(
    COMMAND ${CMAKE_COMMAND}
        -DSOURCE_DIR=${PROJECT_SOURCE_DIR}
        -DBINARY_DIR=${PROJECT_BINARY_DIR}
        -P ${PROJECT_SOURCE_DIR}/cmake/GenerateGitVersion.cmake
)

# Expose POSIX/BSD APIs hidden by -ansi (matches makefile platform detection)
if(APPLE)
    add_compile_definitions(_DARWIN_C_SOURCE)
elseif(UNIX)
    add_compile_definitions(_GNU_SOURCE)
endif()

# Compile options matching existing makefiles
add_compile_options(-Wall -O3 -ansi -pedantic -g)
if(CMAKE_C_COMPILER_ID STREQUAL "GNU" OR CMAKE_C_COMPILER_ID MATCHES "Clang")
    add_compile_options(-Wno-unused-but-set-variable)
endif()

# ── MRTKLIB modular library (new, C11) ───────────────────────────────────────
# New modular implementation that will gradually replace rtklib.
# Uses C11 (ISO/IEC 9899:2011) and the include/mrtklib/ public headers.
add_library(mrtklib STATIC
    # ── core/ (基盤・数学・ユーティリティ) ─────────────────────────────────────
    src/core/tomlc99/toml.c
    src/core/mrtk_toml.c
    src/core/mrtk_context.c
    src/core/mrtk_core.c
    src/core/mrtk_time.c
    src/core/mrtk_mat.c
    src/core/mrtk_coords.c
    src/core/mrtk_bits.c
    src/core/mrtk_sys.c
    src/core/mrtk_trace.c
    src/core/mrtk_cli.c
    # Defaults of the progress callbacks, one per object file so that a
    # program can replace any of them alone (mrtk_const.h).
    src/core/mrtk_cb_showmsg.c
    src/core/mrtk_cb_settspan.c
    src/core/mrtk_cb_settime.c
    # ── models/ (物理・環境モデル) ─────────────────────────────────────────────
    src/models/mrtk_atmos.c
    src/models/mrtk_astro.c
    src/models/mrtk_antenna.c
    src/models/mrtk_geoid.c
    src/models/mrtk_tides.c
    src/models/mrtk_station.c
    # ── data/ (データ構造・I/Oパース) ──────────────────────────────────────────
    src/data/mrtk_eph.c
    src/data/mrtk_peph.c
    src/data/mrtk_obs.c
    src/data/mrtk_nav.c
    src/data/mrtk_rinex.c
    src/data/mrtk_convrnx.c
    src/data/mrtk_ionex.c
    src/data/mrtk_bias_sinex.c
    src/data/mrtk_fcb.c
    src/data/mrtk_sbas.c
    src/data/mrtk_rcvraw.c
    src/data/mrtk_l6.c
    src/data/rcv/mrtk_rcv_binex.c
    src/data/rcv/mrtk_rcv_crescent.c
    src/data/rcv/mrtk_rcv_dgs.c
    src/data/rcv/mrtk_rcv_javad.c
    src/data/rcv/mrtk_rcv_novatel.c
    src/data/rcv/mrtk_rcv_nvs.c
    src/data/rcv/mrtk_rcv_rt17.c
    src/data/rcv/mrtk_rcv_septentrio.c
    src/data/rcv/mrtk_rcv_qgc.c
    src/data/rcv/mrtk_rcv_skytraq.c
    src/data/rcv/mrtk_rcv_ss2.c
    src/data/rcv/mrtk_rcv_ublox.c
    # ── rtcm/ (RTCM関連) ──────────────────────────────────────────────────────
    src/rtcm/mrtk_rtcm.c
    src/rtcm/mrtk_rtcm2.c
    src/rtcm/mrtk_rtcm3.c
    src/rtcm/mrtk_rtcm3e.c
    src/rtcm/mrtk_rtcm3_local_corr.c
    # ── madoca/ (MADOCA-PPP固有処理) ───────────────────────────────────────────
    src/madoca/mrtk_madoca.c
    src/madoca/mrtk_madoca_iono.c
    src/madoca/mrtk_madoca_local_corr.c
    src/madoca/mrtk_madoca_local_comb.c
    # ── has/ (Galileo HAS処理) ─────────────────────────────────────────────────
    src/has/mrtk_has.c
    src/has/mrtk_has_bnc.c
    src/has/mrtk_has_rs.c
    # ── b2b/ (BeiDou PPP-B2b処理) ──────────────────────────────────────────────
    src/b2b/mrtk_b2b.c
    # ── clas/ (CLAS CSSR処理) ──────────────────────────────────────────────────
    src/clas/mrtk_clas.c
    src/clas/mrtk_clas_grid.c
    src/clas/mrtk_clas_osr.c
    src/clas/mrtk_clas_isb.c
    src/clas/mrtk_clas_l6seq.c

    # ── pos/ (測位アルゴリズム・オプション) ────────────────────────────────────
    src/pos/mrtk_spp.c
    src/pos/mrtk_rtkpos.c
    src/pos/mrtk_ppp_ar.c
    src/pos/mrtk_ppp.c
    src/pos/mrtk_ppp_rtk.c
    src/pos/mrtk_vrs.c
    src/pos/mrtk_ppp_iono.c
    src/pos/mrtk_lambda.c
    src/pos/mrtk_postpos.c
    src/pos/mrtk_sol.c
    src/pos/mrtk_opt.c
    src/pos/mrtk_options.c
    # ── stream/ (リアルタイム基盤) ─────────────────────────────────────────────
    src/stream/mrtk_stream.c
    src/stream/mrtk_rtksvr.c
    src/stream/mrtk_streamsvr.c
    # Generated at every build by mrtk_git_version_gen (see top of file).
    ${MRTK_GIT_VERSION_C}
)
add_library(mrtklib::mrtklib ALIAS mrtklib)
add_dependencies(mrtklib mrtk_git_version_gen)
set_source_files_properties(${MRTK_GIT_VERSION_C} PROPERTIES GENERATED TRUE)
# The installed include directory comes from install(TARGETS ... INCLUDES).
target_include_directories(mrtklib PUBLIC
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${PROJECT_BINARY_DIR}/include>)
set_target_properties(mrtklib PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
# Override the global -ansi (= -std=c90) for this target: -std=c11 wins when placed after.
target_compile_options(mrtklib PRIVATE -std=c11)
# Coverage builds: atomic gcov counters for the code that tests run on several
# threads. utest_geoid_threads calls geoidh() from four threads,
# utest_trace_sink traces from several threads, and the server and stream code
# runs on the server and console threads of the rtkrcv_console* and
# rtkrcv_status_rtcm tests; with plain counters concurrent increments are lost
# and gcovr fails on the negative counts GCC derives from them. Atomic counters
# for every file made the test run 6.5 times slower (466 s to over 3000 s, CLAS
# VRS-RTK timeouts), so they are limited to these files. Add a file here when a
# test runs it on threads.
# The files of `mrtk run` have their own list after the mrtk target: an entry
# here would be lost when that section sets their COMPILE_OPTIONS.
if(CMAKE_C_FLAGS MATCHES "--coverage")
    set_source_files_properties(src/models/mrtk_geoid.c src/core/mrtk_trace.c
        src/stream/mrtk_rtksvr.c src/stream/mrtk_stream.c
        PROPERTIES COMPILE_OPTIONS -fprofile-update=atomic)
endif()
# Macros that change the layout of the public structs. They are PUBLIC, so a
# program linking mrtklib compiles with the same values. MRTK_USE_BUILD_CONFIG
# makes mrtk_foundation.h include the generated mrtk_build_config.h and stop
# the compilation with #error when a program has defined one of them to a
# value the library was not built with. A compiler run outside CMake does not
# define it and is not checked, as before. The library compiles with the
# check on too, so these values and the definitions below cannot drift apart.
set(MRTK_NFREQ 5)
set(MRTK_NEXOBS 5)
# The header default (mrtk_foundation.h); MRTKLIB does not define MAXOBS.
set(MRTK_MAXOBS 96)
# 1: the system is enabled (ENA* defined below), 0: not.
set(MRTK_ENAGLO 1)
set(MRTK_ENAGAL 1)
set(MRTK_ENAQZS 1)
set(MRTK_ENACMP 1)
set(MRTK_ENAIRN 1)
set(MRTK_ENALEO 0)
configure_file(
    ${PROJECT_SOURCE_DIR}/include/mrtklib/mrtk_build_config.h.in
    ${PROJECT_BINARY_DIR}/include/mrtklib/mrtk_build_config.h
    @ONLY
)
target_compile_definitions(mrtklib PUBLIC
    ENAGLO ENAGAL ENAQZS ENACMP ENAIRN NFREQ=${MRTK_NFREQ} NEXOBS=${MRTK_NEXOBS} MRTK_USE_BUILD_CONFIG=1
)
# Trace output to a file (mrtk_trace.c). Only the library tests it, so it is
# not passed on to the programs that link the library.
target_compile_definitions(mrtklib PRIVATE TRACE)
# Server sockets (tcpsvr/udpsvr in mrtk_stream.c) set SO_REUSEADDR so a
# restarted relay/run can rebind while an old connection is in FIN-WAIT-2
# (#367). The #ifdef is in the library, so the define must be on mrtklib.
target_compile_definitions(mrtklib PRIVATE SVR_REUSEADDR)
target_link_libraries(mrtklib PUBLIC m)
if(UNIX AND NOT APPLE)
    target_link_libraries(mrtklib PUBLIC rt)
endif()
# The stream / server code creates threads; glibc < 2.34 keeps pthread_create
# in libpthread, so every executable linking the static library needs it
# (utests including mrtk_stream.c too, #385).
find_package(Threads REQUIRED)
target_link_libraries(mrtklib PUBLIC Threads::Threads)

# gzopen is called from the library, so zlib is linked here.
if(EMSCRIPTEN)
    target_compile_options(mrtklib PUBLIC -sUSE_ZLIB=1)
    target_link_options(mrtklib INTERFACE -sUSE_ZLIB=1)
else()
    find_package(ZLIB REQUIRED)
    target_link_libraries(mrtklib PUBLIC ZLIB::ZLIB)
endif()

# ── System LAPACK/BLAS integration for fast matrix operations ────────────────
# MRTK_USE_LAPACK=OFF (the default when embedded) uses the internal matrix
# operations and skips this block whole: no BLAS/LAPACK search, no BLA_*
# variable set, and nothing taken from a LAPACK the enclosing project found.
# The backend is fixed when the library is built.
set(MRTK_PACKAGE_BACKEND internal)
set(MRTK_PACKAGE_LAPACK_ITEMS "")
set(MRTK_PACKAGE_LAPACK_PROVIDER "")
set(MRTK_PACKAGE_LAPACK_UNSUPPORTED "")
set(MRTK_LAPACK_LINK_LIBRARIES "")
set(MRTK_LAPACK_LINK_OPTIONS "")
if(MRTK_USE_LAPACK)
    # Request LP64 BLAS/LAPACK integer ABI; ILP64 silently breaks our int* wrappers (#108).
    if(CMAKE_VERSION VERSION_GREATER_EQUAL "3.22")
        if(DEFINED BLA_SIZEOF_INTEGER AND NOT "${BLA_SIZEOF_INTEGER}" STREQUAL "4")
            message(FATAL_ERROR
                "MRTKLIB requires LP64 BLAS/LAPACK (32-bit integer interface). "
                "Set -DBLA_SIZEOF_INTEGER=4 or unset it.")
        endif()
        if(MRTK_IS_TOP_LEVEL)
            set(BLA_SIZEOF_INTEGER 4 CACHE STRING
                "BLAS/LAPACK integer size (MRTKLIB requires 4)")
        else()
            # A normal variable: the request holds in this directory and
            # leaves the cache of the enclosing project as it was.
            set(BLA_SIZEOF_INTEGER 4)
        endif()
    endif()

    # Opt-in reproducible-numerics build: pin the BLAS provider to single-threaded
    # OpenBLAS so every run is bit-identical. The default (this option OFF) uses
    # whatever LAPACK CMake finds (Accelerate on macOS, system LAPACK on Linux),
    # which is faster but whose threaded reductions are not run-to-run reproducible.
    # Needed for stable benchmarking/regression of AR-margin (storm-day) cases.
    if(MRTK_DETERMINISTIC_BLAS)
        set(BLA_VENDOR OpenBLAS)
        message(STATUS "MRTK_DETERMINISTIC_BLAS=ON: pinning BLAS provider to OpenBLAS (single-threaded).")
    endif()

    find_package(LAPACK)
    if(LAPACK_FOUND)
        include(${PROJECT_SOURCE_DIR}/cmake/mrtklibBlas.cmake)
        include(${PROJECT_SOURCE_DIR}/cmake/MrtkPackage.cmake)
        # Linked through a target of MRTKLIB's own rather than LAPACK::LAPACK,
        # which FindLAPACK defines only from CMake 3.18. The installed package
        # refers to this name and finds the libraries again where it is used
        # (mrtklibBlas.cmake), instead of carrying the paths of this machine.
        # Same link items, in the same order, as LAPACK::LAPACK, with the BLAS
        # of this search in place of BLAS::BLAS (mrtk_lapack_link_items); a
        # LAPACK::LAPACK of the enclosing project is not used. The checks
        # below and the package look at these lists only.
        mrtk_lapack_link_items(MRTK_LAPACK_LINK_LIBRARIES MRTK_LAPACK_LINK_OPTIONS)
        foreach(_mrtk_lib IN LISTS MRTK_LAPACK_LINK_LIBRARIES)
            _mrtklib_blas_ilp64_name(_mrtk_ilp64 "${_mrtk_lib}")
            if(_mrtk_ilp64)
                message(FATAL_ERROR
                    "MRTKLIB requires LP64 BLAS/LAPACK (32-bit integer interface), but "
                    "${_mrtk_ilp64} is named as an ILP64 build (#108). Point "
                    "CMAKE_PREFIX_PATH or LAPACK_LIBRARIES at an LP64 build, or "
                    "configure with -DMRTK_USE_LAPACK=OFF.")
            endif()
        endforeach()
        add_library(mrtklib::lapack INTERFACE IMPORTED)
        set_target_properties(mrtklib::lapack PROPERTIES
            INTERFACE_LINK_LIBRARIES "${MRTK_LAPACK_LINK_LIBRARIES}")
        if(MRTK_LAPACK_LINK_OPTIONS)
            set_target_properties(mrtklib::lapack PROPERTIES
                INTERFACE_LINK_OPTIONS "${MRTK_LAPACK_LINK_OPTIONS}")
        endif()
        target_compile_definitions(mrtklib PRIVATE LAPACK)
        target_link_libraries(mrtklib PRIVATE mrtklib::lapack)
        set(MRTK_PACKAGE_BACKEND lapack)
        mrtk_lapack_package_items(MRTK_PACKAGE_LAPACK_ITEMS MRTK_PACKAGE_LAPACK_PROVIDER
            MRTK_PACKAGE_LAPACK_UNSUPPORTED
            ${MRTK_LAPACK_LINK_LIBRARIES} ${MRTK_LAPACK_LINK_OPTIONS})
        if(MRTK_DETERMINISTIC_BLAS)
            # BLA_VENDOR is only a hint to FindLAPACK: an explicit LAPACK_LIBRARIES/
            # BLAS_LIBRARIES override can still resolve a non-OpenBLAS provider, and
            # mrtk_mat.c references openblas_set_num_threads(), which would then
            # fail at link time with a confusing error. Verify the resolved
            # libraries actually are OpenBLAS before enabling the pin.
            string(TOLOWER "${MRTK_LAPACK_LINK_LIBRARIES}" _mrtk_lapack_lower)
            if(NOT _mrtk_lapack_lower MATCHES "openblas")
                message(FATAL_ERROR
                    "MRTK_DETERMINISTIC_BLAS=ON requires OpenBLAS, but the resolved "
                    "LAPACK is: ${MRTK_LAPACK_LINK_LIBRARIES}. Remove LAPACK_LIBRARIES/"
                    "BLAS_LIBRARIES overrides or point CMAKE_PREFIX_PATH at an "
                    "OpenBLAS install.")
            endif()
            unset(_mrtk_lapack_lower)
            # Force a single thread at load time (mrtk_mat.c constructor) so the
            # reduction order is deterministic; OpenBLAS otherwise threads by default.
            target_compile_definitions(mrtklib PRIVATE MRTK_DETERMINISTIC_BLAS)
            message(STATUS "Reproducible numerics: OpenBLAS forced to a single thread at startup.")
        endif()
        message(STATUS "Matrix backend: LAPACK/BLAS (${LAPACK_LIBRARIES})")
    elseif(MRTK_DETERMINISTIC_BLAS)
        message(FATAL_ERROR
            "MRTK_DETERMINISTIC_BLAS=ON but OpenBLAS LAPACK was not found. "
            "Install OpenBLAS (e.g. 'brew install openblas') and/or pass "
            "-DCMAKE_PREFIX_PATH=<openblas-prefix>.")
    else()
        message(WARNING "LAPACK not found. Falling back to internal (slower) matrix math.")
        message(STATUS "Matrix backend: internal LU")
    endif()
else()
    message(STATUS "Matrix backend: internal LU (MRTK_USE_LAPACK=OFF)")
endif()

# ── WebAssembly (Emscripten, #709) ────────────────────────────────────────────
# `emcmake cmake --preset wasm` builds the same sources twice over:
# - every executable (mrtk, the unit tests) as a Node program reading the host
#   file system directly, so the test suite runs unchanged under ctest; the #!
#   line makes mrtk.js executable, which the regression tests need because
#   they start $<TARGET_FILE:mrtk> themselves and CMake prefixes the
#   cross-compiling emulator only to a bare target name;
# - mrtk_web (web/mrtk.js + web/mrtk.wasm): the browser build, a module
#   factory for a Web Worker with WORKERFS to mount the user's files.
# Only the JavaScript glue differs: the .wasm of the two is the same file,
# which the release workflow checks, so the tests cover what is shipped.
# 128 MB initial memory: the static data alone needs 63 MB plus the 8 MB
# stack, which the main thread of a native build also has.
# These link settings are for the executables of this directory (mrtk,
# mrtk_web, the tests) and not for a program that links the library: they
# are directory options, set before the first executable is created, and
# not interface options of mrtklib. Only -sUSE_ZLIB=1 is passed on.
if(EMSCRIPTEN)
    set(_MRTK_WASM_COMMON
        -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=128MB -sMAXIMUM_MEMORY=4GB
        -sSTACK_SIZE=8MB -sEXIT_RUNTIME=1)
    add_link_options(
        ${_MRTK_WASM_COMMON}
        "$<$<NOT:$<BOOL:$<TARGET_PROPERTY:MRTK_WASM_WEB>>>:-sNODERAWFS=1;-sEXECUTABLE=1>")
endif()

# ── mrtk (unified CLI) ────────────────────────────────────────────────────────
if(MRTK_BUILD_APPS)
    set(_MRTK_APP_SOURCES
        apps/mrtk/mrtk_main.c
        apps/rnx2rtkp/rnx2rtkp.c
        apps/rtkrcv/rtkrcv.c
        apps/rtkrcv/rcvcmd.c
        apps/rtkrcv/rcvevent.c
        apps/rtkrcv/vt.c
        apps/str2str/str2str.c
        apps/convbin/convbin.c
        apps/ssr2obs/ssr2obs.c
        apps/ssr2osr/ssr2osr.c
        apps/recvbias/recvbias.c
        apps/dumpcssr/dumpcssr.c
        apps/dumpcssr/cssr_parse.c
        apps/cssr2rtcm3/cssr2rtcm3.c
        apps/l6extract/l6extract.c
        apps/sim/sim.c
        apps/sim/sim_config.c
        apps/sim/sim_events.c
        apps/sim/sim_gen.c
        apps/sim/sim_gmf.c
        apps/sim/sim_model.c
        apps/sim/sim_rng.c
        apps/sim/sim_series.c
        apps/sim/sim_sha256.c
        apps/sim/sim_truth.c
    )
    add_executable(mrtk ${_MRTK_APP_SOURCES})
    # src/core/tomlc99: mrtk sim walks its configuration file with the TOML parser
    # itself, to reject the keys the option loader of the library only warns about.
    target_include_directories(mrtk PRIVATE apps/rtkrcv src/core/tomlc99)
    target_link_libraries(mrtk PRIVATE mrtklib pthread)
    # rtkrcv.c and vt.c use C11 atomics for the console state and stop request
    # their threads share, and the command layer uses C11 as the core does;
    # override the global -ansi (P-01).
    set_source_files_properties(apps/rtkrcv/rtkrcv.c apps/rtkrcv/vt.c apps/rtkrcv/rcvcmd.c apps/rtkrcv/rcvevent.c PROPERTIES
        COMPILE_OPTIONS "$<$<COMPILE_LANG_AND_ID:C,GNU,Clang,AppleClang>:-std=c11>"
    )
    # Coverage builds: atomic gcov counters, as for the library files above. The
    # console tests (rtkrcv_console*, rtkrcv_status_rtcm, utest_vt,
    # utest_rcvcmd_events) run these files on the console, collector and main
    # threads (#822). APPEND keeps the -std=c11 just set.
    if(CMAKE_C_FLAGS MATCHES "--coverage")
        set_property(SOURCE apps/rtkrcv/rtkrcv.c apps/rtkrcv/vt.c apps/rtkrcv/rcvcmd.c apps/rtkrcv/rcvevent.c
            APPEND PROPERTY COMPILE_OPTIONS -fprofile-update=atomic)
    endif()
    # mrtk sim is new code and written in C11 (designated initializers, snprintf).
    set_source_files_properties(apps/sim/sim.c apps/sim/sim_config.c apps/sim/sim_events.c apps/sim/sim_gen.c
        apps/sim/sim_gmf.c apps/sim/sim_model.c apps/sim/sim_rng.c apps/sim/sim_series.c apps/sim/sim_sha256.c
        apps/sim/sim_truth.c PROPERTIES
        COMPILE_OPTIONS "$<$<COMPILE_LANG_AND_ID:C,GNU,Clang,AppleClang>:-std=c11>"
    )

    # Browser build (see the WebAssembly section above).
    if(EMSCRIPTEN)
        add_executable(mrtk_web ${_MRTK_APP_SOURCES})
        target_include_directories(mrtk_web PRIVATE apps/rtkrcv src/core/tomlc99)
        target_link_libraries(mrtk_web PRIVATE mrtklib)
        set_target_properties(mrtk_web PROPERTIES
            MRTK_WASM_WEB ON
            OUTPUT_NAME mrtk
            RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/web)
        target_link_options(mrtk_web PRIVATE
            -sENVIRONMENT=worker -sMODULARIZE=1 -sEXPORT_NAME=createMrtk
            -sINVOKE_RUN=0 -lworkerfs.js
            -sEXPORTED_RUNTIME_METHODS=callMain,FS,WORKERFS)
    endif()

    target_link_options(mrtk PRIVATE $<$<OR:$<PLATFORM_ID:Linux>,$<PLATFORM_ID:FreeBSD>>:-rdynamic>)
endif()

# Warning classes at zero in the library and the application (#671 S3). The
# "Warning gate" step of build.yaml turns them into errors.
set(_mrtk_warn_targets mrtklib)
if(MRTK_BUILD_APPS)
    list(APPEND _mrtk_warn_targets mrtk)
endif()
foreach(_target IN LISTS _mrtk_warn_targets)
    target_compile_options(${_target} PRIVATE
        -Wshadow
        $<$<C_COMPILER_ID:Clang,AppleClang>:-Wconditional-uninitialized>)
endforeach()
unset(_mrtk_warn_targets)

# ── Install ───────────────────────────────────────────────────────────────────
# Two components (docs/guide/library.md):
#   Runtime      the mrtk application, to bin/ (cmake --install build, as before)
#   Development  the static library, the public headers and the CMake package
#                read by find_package(mrtklib CONFIG)
# The Development files never go into the MRTKLIB source tree: headers there
# would be found before the ones the build generates. The default preset
# installs to the source tree, so it installs the application only; the
# library preset installs the library to build-library/install. The prefix is
# checked here and again by cmake --install, where --prefix and DESTDIR can
# change it.
if(MRTK_INSTALL)
    include(GNUInstallDirs)
    include(${PROJECT_SOURCE_DIR}/cmake/MrtkPackage.cmake)
    set(_mrtk_cmakedir ${CMAKE_INSTALL_LIBDIR}/cmake/mrtklib)
    set(_mrtk_dev_dirs ${CMAKE_INSTALL_INCLUDEDIR}/mrtklib ${CMAKE_INSTALL_LIBDIR} ${_mrtk_cmakedir})
    set(_mrtk_no_package "")
    set(_mrtk_no_package_level STATUS)
    if(EMSCRIPTEN)
        set(_mrtk_no_package "it is not generated for WebAssembly")
    else()
        mrtk_install_refused(_mrtk_refused "${CMAKE_INSTALL_PREFIX}" "" "${PROJECT_SOURCE_DIR}"
            "${PROJECT_BINARY_DIR}" ${_mrtk_dev_dirs})
        if(_mrtk_refused)
            string(CONCAT _mrtk_no_package
                "CMAKE_INSTALL_PREFIX (${CMAKE_INSTALL_PREFIX}) puts it into the MRTKLIB "
                "source tree (${_mrtk_refused}). The library preset installs it to "
                "build-library/install, and any prefix outside the source tree will do.")
        elseif(MRTK_PACKAGE_LAPACK_UNSUPPORTED)
            string(CONCAT _mrtk_no_package
                "the package supports the internal matrix operations, Apple Accelerate, "
                "a shared OpenBLAS and the shared LAPACK and BLAS of a Linux "
                "distribution, and this build links ${MRTK_PACKAGE_LAPACK_UNSUPPORTED}. "
                "Configure with -DMRTK_USE_LAPACK=OFF, or with a supported "
                "BLAS/LAPACK, to install the library.")
            set(_mrtk_no_package_level WARNING)
        endif()
    endif()
    if(NOT _mrtk_no_package AND MRTK_PACKAGE_BACKEND STREQUAL "lapack")
        # The package is generated only for a library whose BLAS/LAPACK passes
        # the LP64 test, the one mrtklibConfig.cmake runs where it is used. A
        # library found to be ILP64 would fail in MRTKLIB itself (#108); one
        # that could not be tested only gets no package.
        set(_mrtk_openblas FALSE)
        if(MRTK_PACKAGE_LAPACK_PROVIDER STREQUAL "OpenBLAS")
            set(_mrtk_openblas TRUE)
        endif()
        # The link items of mrtklib::lapack: shared libraries only (a static
        # one gets no package), where a repeated entry adds nothing.
        set(_mrtk_blas_link ${MRTK_LAPACK_LINK_LIBRARIES} ${MRTK_LAPACK_LINK_OPTIONS})
        list(REMOVE_DUPLICATES _mrtk_blas_link)
        _mrtklib_blas_check(_mrtk_blas_error _mrtk_blas_ilp64 "${_mrtk_blas_link}" ${_mrtk_openblas})
        if(_mrtk_blas_ilp64)
            message(FATAL_ERROR "MRTKLIB: ${_mrtk_blas_error}\n"
                "Point CMAKE_PREFIX_PATH or LAPACK_LIBRARIES at an LP64 build, or "
                "configure with -DMRTK_USE_LAPACK=OFF.")
        elseif(_mrtk_blas_error)
            string(CONCAT _mrtk_no_package
                "its BLAS/LAPACK could not be checked for the LP64 interface: "
                "${_mrtk_blas_error}")
            set(_mrtk_no_package_level WARNING)
        endif()
    endif()

    # First of the rules of the Development component: refuse a prefix in
    # the source tree before anything is written.
    if(NOT _mrtk_no_package)
        set(_mrtk_check "include(\"${PROJECT_SOURCE_DIR}/cmake/MrtkPackage.cmake\")\n")
        string(APPEND _mrtk_check "mrtk_install_check(\"\${CMAKE_INSTALL_PREFIX}\" \"\$ENV{DESTDIR}\"")
        foreach(_mrtk_arg "${PROJECT_SOURCE_DIR}" "${PROJECT_BINARY_DIR}" ${_mrtk_dev_dirs})
            string(APPEND _mrtk_check " \"${_mrtk_arg}\"")
        endforeach()
        string(APPEND _mrtk_check ")")
        install(CODE "${_mrtk_check}" COMPONENT Development)
    endif()

    if(MRTK_BUILD_APPS)
        install(TARGETS mrtk RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT Runtime)
    endif()

    if(_mrtk_no_package)
        message(${_mrtk_no_package_level} "MRTKLIB library package not installed: ${_mrtk_no_package}")
        # The reason as a quoted argument of the install script.
        set(_mrtk_text "${_mrtk_no_package}")
        string(REPLACE "\\" "\\\\" _mrtk_text "${_mrtk_text}")
        string(REPLACE "\"" "\\\"" _mrtk_text "${_mrtk_text}")
        string(REPLACE "$" "\\$" _mrtk_text "${_mrtk_text}")
        string(REPLACE "\n" "\\n" _mrtk_text "${_mrtk_text}")
        install(CODE "message(${_mrtk_no_package_level} \"MRTKLIB library package not installed: ${_mrtk_text}\")"
            COMPONENT Development)
    else()
        include(CMakePackageConfigHelpers)
        install(TARGETS mrtklib EXPORT mrtklibTargets
            ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT Development
            INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
        # The public headers (not the .h.in templates) and the two generated
        # ones. include/rtklib.h, the wrapper for builds inside this tree,
        # stays here: it would clash with RTKLIB's own rtklib.h.
        install(DIRECTORY ${PROJECT_SOURCE_DIR}/include/mrtklib/
            DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/mrtklib COMPONENT Development
            FILES_MATCHING PATTERN "*.h")
        install(FILES
            ${PROJECT_BINARY_DIR}/include/mrtklib/mrtk_version.h
            ${PROJECT_BINARY_DIR}/include/mrtklib/mrtk_build_config.h
            DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/mrtklib COMPONENT Development)
        install(EXPORT mrtklibTargets NAMESPACE mrtklib::
            DESTINATION ${_mrtk_cmakedir} COMPONENT Development)
        # Read by mrtklibConfig.cmake.in.
        if(MRTK_DETERMINISTIC_BLAS)
            set(MRTK_PACKAGE_DETERMINISTIC ON)
        else()
            set(MRTK_PACKAGE_DETERMINISTIC OFF)
        endif()
        configure_package_config_file(
            ${PROJECT_SOURCE_DIR}/cmake/mrtklibConfig.cmake.in
            ${PROJECT_BINARY_DIR}/package/mrtklibConfig.cmake
            INSTALL_DESTINATION ${_mrtk_cmakedir})
        # v0.x: the public structs change between versions, so a program is
        # built against the version it asks for and no other (ExactVersion:
        # major.minor.patch).
        write_basic_package_version_file(
            ${PROJECT_BINARY_DIR}/package/mrtklibConfigVersion.cmake
            COMPATIBILITY ExactVersion)
        install(FILES
            ${PROJECT_BINARY_DIR}/package/mrtklibConfig.cmake
            ${PROJECT_BINARY_DIR}/package/mrtklibConfigVersion.cmake
            ${PROJECT_SOURCE_DIR}/cmake/mrtklibBlas.cmake
            DESTINATION ${_mrtk_cmakedir} COMPONENT Development)
    endif()
endif()

# ── Utility tools (optional) ─────────────────────────────────────────────────
# Build with: cmake --preset default -DMRTK_BUILD_UTILS=ON. The earlier
# -DBUILD_UTILS=ON still works in a standalone build; it is not an option of
# its own, so an embedded MRTKLIB leaves that generic name to its parent.
if(MRTK_BUILD_UTILS OR (MRTK_IS_TOP_LEVEL AND BUILD_UTILS))
    # Tools that depend on mrtklib
    add_executable(mrtk_rnx2rtcm  util/rnx2rtcm/rnx2rtcm.c)
    # Excluded (depend on removed/changed internal types):
    #   diffeph, dumplex, convlex, dumpssr, outlexion — lex_t removed
    #   geniono, genstec, estiono, gengrid, rcvdcb    — sstat_t/lam changed
    #   simobs — lam/nav_t.ion/satpos signature changed
    #   margelog — unfinished draft code with many bugs

    set(_UTIL_TARGETS
        mrtk_rnx2rtcm
    )
    foreach(tgt IN LISTS _UTIL_TARGETS)
        target_link_libraries(${tgt} PRIVATE mrtklib)
    endforeach()

    # Standalone tools excluded: gencrc, genmsk, genxor
    #   — need stdint.h but global -ansi flag prevents it
endif()

# ── Doxygen documentation ────────────────────────────────────────────────────
# Build with: cmake --build build --target mrtk_doc (or doc, standalone)
if(MRTK_BUILD_DOCS)
    find_package(Doxygen)
    if(DOXYGEN_FOUND)
        configure_file(
            ${PROJECT_SOURCE_DIR}/Doxyfile.in
            ${PROJECT_BINARY_DIR}/Doxyfile
            @ONLY
        )
        add_custom_target(mrtk_doc
            COMMAND ${DOXYGEN_EXECUTABLE} ${PROJECT_BINARY_DIR}/Doxyfile
            WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
            COMMENT "Generating API documentation with Doxygen"
            VERBATIM
        )
        # The earlier name; target names are global, so only standalone.
        if(MRTK_IS_TOP_LEVEL)
            add_custom_target(doc DEPENDS mrtk_doc)
        endif()
    endif()
endif()

# ── Tests (MRTK_BUILD_TESTS) ─────────────────────────────────────────────────
# Everything from here to the end of the file is the test suite. It stays at
# the top indentation level; the matching endif() is the last line.
if(MRTK_BUILD_TESTS)

# ── Regression tests ──────────────────────────────────────────────────────────
# Run with: ctest --test-dir build --output-on-failure -j16
# Skip the slow rtkrcv replays: ctest --test-dir build -LE realtime
# The realtime tests replay files at x10 against the wall clock and mostly
# sleep, so they run concurrently: each has its own console port and working
# directory (tests/cmake/run_rtkrcv_test.sh).  Each still holds a -j slot, so
# -j16 on 8 cores leaves room for the CPU-bound tests.  Oversubscribing (-j24
# on 8 cores) makes rtkrcv_rt drop epochs and fail its line-count gate.
enable_testing()

# Large test datasets: release assets of h-shiono/mrtklib-data, fetched and
# SHA256-verified by the ctest fixtures that need them (#386).
include(${CMAKE_SOURCE_DIR}/cmake/MrtkTestData.cmake)
include(${CMAKE_SOURCE_DIR}/tests/data/datasets.cmake)
add_test(NAME dataset_fetch_selftest
    COMMAND ${CMAKE_COMMAND} -DFETCH=${CMAKE_SOURCE_DIR}/cmake/fetch_dataset.cmake
        -DWORK=${CMAKE_BINARY_DIR}/dataset_fetch_selftest
        -P ${CMAKE_SOURCE_DIR}/cmake/test_fetch_dataset.cmake)
set_tests_properties(dataset_fetch_selftest PROPERTIES TIMEOUT 60 LABELS "utest")

# ── Unit tests ───────────────────────────────────────────────────────────────
set(_UTEST_DIR ${CMAKE_SOURCE_DIR}/tests/utest)
set(_UTEST_SOURCES
    t_antenna t_atmos t_clas_route t_coord t_freqidx t_geoid t_gloeph t_ionex
    t_lambda t_matrix t_misc t_obsdef t_obsdef_clas t_peph_status t_ppp t_preceph
    t_rinex t_rinex2_qzs t_rinex4 t_rinex_glo305 t_rinex_lli t_rinex_facility t_ppp_varerr t_ppp_gfslip t_satantpco t_seleph_ssr t_sigcfg_decode t_sigplan t_snrmask t_time t_toml
)
# These write plot data files that no test reads: into the build tree, not
# into their working directory, which is the source tree (#723).
set(_UTEST_PLOT_WRITERS t_gloeph t_ionex t_preceph)
set(_UTEST_PLOT_DIR ${CMAKE_BINARY_DIR}/utest_plot)
file(MAKE_DIRECTORY ${_UTEST_PLOT_DIR})
foreach(test IN LISTS _UTEST_SOURCES)
    add_executable(${test} ${_UTEST_DIR}/${test}.c)
    target_link_libraries(${test} PRIVATE mrtklib)
    # These tests check with assert(): keep it active in builds that define
    # NDEBUG (RelWithDebInfo, Release); -U comes after -D on the command line.
    target_compile_options(${test} PRIVATE -UNDEBUG)
    set(_utest_args "")
    if(test IN_LIST _UTEST_PLOT_WRITERS)
        set(_utest_args ${_UTEST_PLOT_DIR})
    endif()
    add_test(NAME utest_${test} COMMAND ${test} ${_utest_args}
             WORKING_DIRECTORY ${_UTEST_DIR})
    set_tests_properties(utest_${test} PROPERTIES LABELS "utest")
endforeach()
# t_sigplan includes an internal header with inline functions (src/data/).
target_compile_options(t_sigplan PRIVATE -std=c11)

# Random streams and hash of mrtk sim (apps/sim): the two sources have no
# dependency on the rest of the application.
add_executable(t_sim_rng ${_UTEST_DIR}/t_sim_rng.c apps/sim/sim_rng.c apps/sim/sim_sha256.c)
target_include_directories(t_sim_rng PRIVATE apps/sim)
target_link_libraries(t_sim_rng PRIVATE mrtklib)
target_compile_options(t_sim_rng PRIVATE -UNDEBUG -std=c11)
add_test(NAME utest_t_sim_rng COMMAND t_sim_rng)
set_tests_properties(utest_t_sim_rng PROPERTIES LABELS "utest")

# Global Mapping Function of mrtk sim against the IERS routine it derives from.
add_executable(t_sim_gmf ${_UTEST_DIR}/t_sim_gmf.c apps/sim/sim_gmf.c)
target_include_directories(t_sim_gmf PRIVATE apps/sim)
target_link_libraries(t_sim_gmf PRIVATE mrtklib)
target_compile_options(t_sim_gmf PRIVATE -UNDEBUG -std=c11)
add_test(NAME utest_t_sim_gmf COMMAND t_sim_gmf)
set_tests_properties(utest_t_sim_gmf PROPERTIES LABELS "utest")

# postpos() with the SNR mask on and RINEX without C/N0 (#477): solutions
# kept, warning once per call and per receiver. Writes .pos/.err files, so it
# runs in its own directory under the build tree.
add_executable(t_snrmask_post ${_UTEST_DIR}/t_snrmask_post.c)
target_link_libraries(t_snrmask_post PRIVATE mrtklib)
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/utest_snrmask_post)
add_test(NAME utest_t_snrmask_post
         COMMAND t_snrmask_post ${CMAKE_SOURCE_DIR}/tests/data/rtklib/rinex
         WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/utest_snrmask_post)
set_tests_properties(utest_t_snrmask_post PROPERTIES LABELS "utest")

# resolve_correction(): every (mode, correction, satellite_ephemeris) triple,
# and every bundled configuration must pass it (#172).
file(GLOB_RECURSE _CONF_TOML CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/conf/*.toml)
add_executable(t_correction ${_UTEST_DIR}/t_correction.c)
target_compile_options(t_correction PRIVATE -std=c11)
target_link_libraries(t_correction PRIVATE mrtklib)
add_test(NAME utest_t_correction COMMAND t_correction ${_CONF_TOML})
set_tests_properties(utest_t_correction PROPERTIES LABELS "utest")

# Status of postpos() over several sessions (#646): a session without data is
# an error at the end, whichever session it is, and the others still write
# their solutions. Writes .pos files, so it runs in its own directory.
add_executable(t_postpos_status ${_UTEST_DIR}/t_postpos_status.c)
target_link_libraries(t_postpos_status PRIVATE mrtklib)
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/utest_postpos_status)
add_test(NAME utest_t_postpos_status
         COMMAND t_postpos_status ${CMAKE_SOURCE_DIR}/tests/data/rtklib/rinex
         WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/utest_postpos_status)
set_tests_properties(utest_t_postpos_status PROPERTIES LABELS "utest")

# Galileo HAS RS(255,32,224) erasure decoder test. The source is named
# utest_has_rs.c (not t_*.c) and the test name must be utest_has_rs, so it is
# registered explicitly rather than via the t_* loop above (which prepends
# utest_). Self-contained, but linking the full library is fine.
add_executable(utest_has_rs ${_UTEST_DIR}/utest_has_rs.c)
# mrtk_has_rs.h is an internal (non-public) header under src/has/.
target_include_directories(utest_has_rs PRIVATE ${CMAKE_SOURCE_DIR}/src/has)
# Override global -ansi (=C90): this test uses C99 for-loop declarations (P-01).
target_compile_options(utest_has_rs PRIVATE -std=c11)
target_link_libraries(utest_has_rs PRIVATE mrtklib)
add_test(NAME utest_has_rs COMMAND utest_has_rs
         WORKING_DIRECTORY ${_UTEST_DIR})
set_tests_properties(utest_has_rs PROPERTIES LABELS "utest")

# Galileo HAS MT1 decoder hardening test. Drives the public has_input_page()
# API with synthetic recovered messages (no real signal data); same explicit
# registration as utest_has_rs (source name is utest_has_mt1.c, not t_*.c).
add_executable(utest_has_mt1 ${_UTEST_DIR}/utest_has_mt1.c)
# Override global -ansi (=C90): this test uses C99 for-loop declarations (P-01).
target_compile_options(utest_has_mt1 PRIVATE -std=c11)
target_link_libraries(utest_has_mt1 PRIVATE mrtklib)
add_test(NAME utest_has_mt1 COMMAND utest_has_mt1
         WORKING_DIRECTORY ${_UTEST_DIR})
set_tests_properties(utest_has_mt1 PROPERTIES LABELS "utest")

# Galileo HAS corrections as BNC broadcast-correction text (#763): golden text
# from synthetic MT1 messages, repeats, IODref of clock-only messages, record
# against ssr_t. The has-v2 run of the same binary is utest_has_bnc_data.
add_executable(utest_has_bnc ${_UTEST_DIR}/utest_has_bnc.c)
target_compile_options(utest_has_bnc PRIVATE -std=c11)
target_link_libraries(utest_has_bnc PRIVATE mrtklib)
add_test(NAME utest_has_bnc COMMAND utest_has_bnc
         WORKING_DIRECTORY ${_UTEST_DIR})
set_tests_properties(utest_has_bnc PROPERTIES LABELS "utest")

# RTCM local-correction lazy-allocation test (issue #295). Drives the public
# rtcm_lclblk()/encode/decode path for RTCM3 types 2001-2016 (no regression
# test feeds these messages); same explicit registration as utest_has_rs
# (source name is utest_lclblk.c, not t_*.c).
add_executable(utest_lclblk ${_UTEST_DIR}/utest_lclblk.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_lclblk PRIVATE -std=c11)
target_link_libraries(utest_lclblk PRIVATE mrtklib)
add_test(NAME utest_lclblk COMMAND utest_lclblk
         WORKING_DIRECTORY ${_UTEST_DIR})
set_tests_properties(utest_lclblk PROPERTIES LABELS "utest")

# cssr2rtcm3 output epoch scheduling after input gaps, duplicate / backward
# PVT times, week rollover and non-default -t (issue #442).
add_executable(utest_cssr2rtcm3_sched ${_UTEST_DIR}/utest_cssr2rtcm3_sched.c)
# Override global -ansi (=C90): this test uses C11 (P-01). The header it
# tests stays C90-compatible because the cssr2rtcm3 app still builds with -ansi.
target_compile_options(utest_cssr2rtcm3_sched PRIVATE -std=c11)
target_link_libraries(utest_cssr2rtcm3_sched PRIVATE mrtklib)
add_test(NAME utest_cssr2rtcm3_sched COMMAND utest_cssr2rtcm3_sched)
set_tests_properties(utest_cssr2rtcm3_sched PROPERTIES LABELS "utest")

# CLAS correction-set assembly after a lost subframe 1 (issue #406 / #242).
add_executable(utest_clas_bank ${_UTEST_DIR}/utest_clas_bank.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_clas_bank PRIVATE -std=c11)
target_link_libraries(utest_clas_bank PRIVATE mrtklib)
add_test(NAME utest_clas_bank COMMAND utest_clas_bank
         WORKING_DIRECTORY ${_UTEST_DIR})
set_tests_properties(utest_clas_bank PROPERTIES LABELS "utest")

# CLAS L6 source as the NMEA GGA station id.
add_executable(utest_clas_refid ${_UTEST_DIR}/utest_clas_refid.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_clas_refid PRIVATE -std=c11)
target_link_libraries(utest_clas_refid PRIVATE mrtklib)
add_test(NAME utest_clas_refid COMMAND utest_clas_refid
         WORKING_DIRECTORY ${_UTEST_DIR})
set_tests_properties(utest_clas_refid PROPERTIES LABELS "utest")

# CLAS L6 subframe continuity and hourly epoch wrap (issue #363 / #392).
add_executable(utest_clas_l6 ${_UTEST_DIR}/utest_clas_l6.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_clas_l6 PRIVATE -std=c11)
target_link_libraries(utest_clas_l6 PRIVATE mrtklib)
add_test(NAME utest_clas_l6 COMMAND utest_clas_l6
         WORKING_DIRECTORY ${_UTEST_DIR})
set_tests_properties(utest_clas_l6 PROPERTIES LABELS "utest")

# CLAS CSSR ST1 mask bounds: masks with >64 satellites, unnumbered satellites
# or a repeated GNSS ID are dropped (#276).
add_executable(utest_clas_mask ${_UTEST_DIR}/utest_clas_mask.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_clas_mask PRIVATE -std=c11)
target_link_libraries(utest_clas_mask PRIVATE mrtklib)
add_test(NAME utest_clas_mask COMMAND utest_clas_mask
         WORKING_DIRECTORY ${_UTEST_DIR})
set_tests_properties(utest_clas_mask PROPERTIES LABELS "utest")

# CLAS network 14 (deleted in IS-QZSS-L6-004, no bank row) leaves the rows of the
# other networks and the ring indices intact, ST9 and ST12 (#298).
add_executable(utest_clas_net14 ${_UTEST_DIR}/utest_clas_net14.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_clas_net14 PRIVATE -std=c11)
target_link_libraries(utest_clas_net14 PRIVATE mrtklib)
add_test(NAME utest_clas_net14 COMMAND utest_clas_net14
         WORKING_DIRECTORY ${_UTEST_DIR})
set_tests_properties(utest_clas_net14 PROPERTIES LABELS "utest")

# CLAS ST10 service information: Data Size + 1 blocks are read, so the message
# after an ST10 decodes.
add_executable(utest_clas_si ${_UTEST_DIR}/utest_clas_si.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_clas_si PRIVATE -std=c11)
target_link_libraries(utest_clas_si PRIVATE mrtklib)
add_test(NAME utest_clas_si COMMAND utest_clas_si
         WORKING_DIRECTORY ${_UTEST_DIR})
set_tests_properties(utest_clas_si PROPERTIES LABELS "utest")

# CLAS troposphere/STEC bank (#329): the satellite list of a grid point is sized
# by the decoder's list capacity (32), a new bank is not cleared again, a
# facility change clears it.
add_executable(utest_clas_trop_list ${_UTEST_DIR}/utest_clas_trop_list.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_clas_trop_list PRIVATE -std=c11)
target_link_libraries(utest_clas_trop_list PRIVATE mrtklib)
add_test(NAME utest_clas_trop_list COMMAND utest_clas_trop_list
         WORKING_DIRECTORY ${_UTEST_DIR})
set_tests_properties(utest_clas_trop_list PROPERTIES LABELS "utest")

# CLAS channels from several L6 files (#373): pattern grouping and block-wise
# time order on synthetic files; mrtk post equivalence in post_handover_*_prn.
add_executable(utest_clas_l6seq ${_UTEST_DIR}/utest_clas_l6seq.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_clas_l6seq PRIVATE -std=c11)
target_link_libraries(utest_clas_l6seq PRIVATE mrtklib)
add_test(NAME utest_clas_l6seq COMMAND utest_clas_l6seq
         WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
set_tests_properties(utest_clas_l6seq PROPERTIES LABELS "utest")

# CLAS OSR satellite / QZS signal health gate (#285). Includes
# mrtk_clas_osr.c to reach the private clas_osr_healthexclude().
add_executable(utest_clas_health ${_UTEST_DIR}/utest_clas_health.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_clas_health PRIVATE -std=c11)
target_link_libraries(utest_clas_health PRIVATE mrtklib)
add_test(NAME utest_clas_health COMMAND utest_clas_health)
set_tests_properties(utest_clas_health PROPERTIES LABELS "utest")

# satexclude() QZS LNAV health: non-broadcast L1C/A or L1C/B bit (#512).
add_executable(utest_qzs_health ${_UTEST_DIR}/utest_qzs_health.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_qzs_health PRIVATE -std=c11)
target_link_libraries(utest_qzs_health PRIVATE mrtklib)
add_test(NAME utest_qzs_health COMMAND utest_qzs_health)
set_tests_properties(utest_qzs_health PROPERTIES LABELS "utest")

# RTK cycle-slip state under LLI bits above LLI_HALFC (#160). Includes
# mrtk_rtkpos.c to reach the private detslp_ll().
add_executable(utest_rtk_lli ${_UTEST_DIR}/utest_rtk_lli.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_rtk_lli PRIVATE -std=c11)
target_link_libraries(utest_rtk_lli PRIVATE mrtklib)
add_test(NAME utest_rtk_lli COMMAND utest_rtk_lli)
set_tests_properties(utest_rtk_lli PROPERTIES LABELS "utest")

# Frequency count outside 1..NFREQ: rejected by postpos(), rtksvrstart() and
# `mrtk post -f` / `--freq` (the arrays those values used to overrun).
add_executable(utest_nf_reject ${_UTEST_DIR}/utest_nf_reject.c)
target_compile_options(utest_nf_reject PRIVATE -std=c11)
target_link_libraries(utest_nf_reject PRIVATE mrtklib)
add_test(NAME utest_nf_reject COMMAND utest_nf_reject $<TARGET_FILE:mrtk>)
set_tests_properties(utest_nf_reject PROPERTIES LABELS "utest")

# Full station table: a message, and the stored biases stay the same.
add_executable(utest_sta_limit ${_UTEST_DIR}/utest_sta_limit.c)
target_compile_options(utest_sta_limit PRIVATE -std=c11)
target_link_libraries(utest_sta_limit PRIVATE mrtklib)
add_test(NAME utest_sta_limit COMMAND utest_sta_limit)
set_tests_properties(utest_sta_limit PROPERTIES LABELS "utest")

# A damaged Bias-SINEX must make readbsnx report it and skip or reject it, while
# mrtk post keeps processing.
# A healthy file keeps the same bias fingerprint.
add_executable(utest_bias_incoherent ${_UTEST_DIR}/utest_bias_incoherent.c)
target_compile_options(utest_bias_incoherent PRIVATE -std=c11)
target_link_libraries(utest_bias_incoherent PRIVATE mrtklib)
add_test(NAME utest_bias_incoherent
    COMMAND utest_bias_incoherent $<TARGET_FILE:mrtk>
            ${CMAKE_SOURCE_DIR}/tests/data/igs/COD0MGXFIN_2026021_01D_OSB_recvbias.BIA
            ${CMAKE_SOURCE_DIR}/tests/data/rtklib/rinex/07590920.05o
            ${CMAKE_SOURCE_DIR}/tests/data/rtklib/rinex/07590920.05n)
set_tests_properties(utest_bias_incoherent PROPERTIES LABELS "utest")

# fork() and execl() are unavailable under Emscripten. The wasm job skips this
# test the same way as utest_nf_reject (MRTK_WASM_SKIP).
# A .gz RINEX must be processed with no gzip command on PATH.
add_executable(utest_gzip_zlib ${_UTEST_DIR}/utest_gzip_zlib.c)
target_compile_options(utest_gzip_zlib PRIVATE -std=c11)
target_link_libraries(utest_gzip_zlib PRIVATE mrtklib)
add_test(NAME utest_gzip_zlib
    COMMAND utest_gzip_zlib $<TARGET_FILE:mrtk>
            ${CMAKE_SOURCE_DIR}/tests/data/rtklib/rinex/07590920.05o
            ${CMAKE_SOURCE_DIR}/tests/data/rtklib/rinex/07590920.05n)
set_tests_properties(utest_gzip_zlib PROPERTIES LABELS "utest")

# RTK measurement error variance under unset error ratios (#556). Includes
# mrtk_rtkpos.c to reach the private varerr().
add_executable(utest_rtk_varerr ${_UTEST_DIR}/utest_rtk_varerr.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_rtk_varerr PRIVATE -std=c11)
target_link_libraries(utest_rtk_varerr PRIVATE mrtklib)
add_test(NAME utest_rtk_varerr COMMAND utest_rtk_varerr)
set_tests_properties(utest_rtk_varerr PROPERTIES LABELS "utest")

# RTK iono-free residuals use the frequency slot of each system (#676). Includes
# mrtk_rtkpos.c to reach the private zdres_sat().
add_executable(utest_rtk_iflc ${_UTEST_DIR}/utest_rtk_iflc.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_rtk_iflc PRIVATE -std=c11)
target_link_libraries(utest_rtk_iflc PRIVATE mrtklib)
add_test(NAME utest_rtk_iflc COMMAND utest_rtk_iflc)
set_tests_properties(utest_rtk_iflc PROPERTIES LABELS "utest")

# RTK integer-search candidates under glonass_ar = "off" / "on" (#561). Includes
# mrtk_rtkpos.c to reach the private ddidx() / resamb_LAMBDA().
add_executable(utest_rtk_glo_ar ${_UTEST_DIR}/utest_rtk_glo_ar.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_rtk_glo_ar PRIVATE -std=c11)
target_link_libraries(utest_rtk_glo_ar PRIVATE mrtklib)
add_test(NAME utest_rtk_glo_ar COMMAND utest_rtk_glo_ar)
set_tests_properties(utest_rtk_glo_ar PROPERTIES LABELS "utest")

# RTK pre-fit innovation gate for newly initialized phase biases (#562).
# Includes mrtk_rtkpos.c to reach the private ddres().
add_executable(utest_rtk_prefit_gate ${_UTEST_DIR}/utest_rtk_prefit_gate.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_rtk_prefit_gate PRIVATE -std=c11)
target_link_libraries(utest_rtk_prefit_gate PRIVATE mrtklib)
add_test(NAME utest_rtk_prefit_gate COMMAND utest_rtk_prefit_gate)
set_tests_properties(utest_rtk_prefit_gate PROPERTIES LABELS "utest")

# Two-epoch prediction with zero velocity components and active phase biases
add_executable(utest_rtk_dynamic_state ${_UTEST_DIR}/utest_rtk_dynamic_state.c)
target_compile_options(utest_rtk_dynamic_state PRIVATE -std=c11)
target_link_libraries(utest_rtk_dynamic_state PRIVATE mrtklib)
add_test(NAME utest_rtk_dynamic_state COMMAND utest_rtk_dynamic_state)
set_tests_properties(utest_rtk_dynamic_state PROPERTIES LABELS "utest")

# RTK innovation thresholds for carrier phase and pseudorange (#563). Includes
# mrtk_rtkpos.c to reach the private ddres().
add_executable(utest_rtk_innovation ${_UTEST_DIR}/utest_rtk_innovation.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_rtk_innovation PRIVATE -std=c11)
target_link_libraries(utest_rtk_innovation PRIVATE mrtklib)
add_test(NAME utest_rtk_innovation COMMAND utest_rtk_innovation)
set_tests_properties(utest_rtk_innovation PROPERTIES LABELS "utest")

# RTK fix-and-hold constraint variance (#564). Includes mrtk_rtkpos.c to reach
# the private holdamb().
add_executable(utest_rtk_holdamb ${_UTEST_DIR}/utest_rtk_holdamb.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_rtk_holdamb PRIVATE -std=c11)
target_link_libraries(utest_rtk_holdamb PRIVATE mrtklib)
add_test(NAME utest_rtk_holdamb COMMAND utest_rtk_holdamb)
set_tests_properties(utest_rtk_holdamb PROPERTIES LABELS "utest")

# PPP-AR partial AR exclusion after a lambda() failure (#611). Includes
# mrtk_ppp_ar.c to reach the private search_amb_lambda() and exc_sat_par().
add_executable(utest_ppp_ar_exc_sat ${_UTEST_DIR}/utest_ppp_ar_exc_sat.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_ppp_ar_exc_sat PRIVATE -std=c11)
target_link_libraries(utest_ppp_ar_exc_sat PRIVATE mrtklib)
add_test(NAME utest_ppp_ar_exc_sat COMMAND utest_ppp_ar_exc_sat)
set_tests_properties(utest_ppp_ar_exc_sat PROPERTIES LABELS "utest")

# PPP-AR wavelengths from the observed signals (#496). Includes mrtk_ppp_ar.c to
# reach the private get_wavelength().
add_executable(utest_ppp_ar_wavelength ${_UTEST_DIR}/utest_ppp_ar_wavelength.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_ppp_ar_wavelength PRIVATE -std=c11)
target_link_libraries(utest_ppp_ar_wavelength PRIVATE mrtklib)
add_test(NAME utest_ppp_ar_wavelength COMMAND utest_ppp_ar_wavelength)
set_tests_properties(utest_ppp_ar_wavelength PROPERTIES LABELS "utest")

# NavIC L5-only SPP group delay with the nominal S/L5 ratio (#384). Includes
# mrtk_spp.c to reach the private prange().
add_executable(utest_navic_l5_tgd ${_UTEST_DIR}/utest_navic_l5_tgd.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_navic_l5_tgd PRIVATE -std=c11)
target_link_libraries(utest_navic_l5_tgd PRIVATE mrtklib)
add_test(NAME utest_navic_l5_tgd COMMAND utest_navic_l5_tgd)
set_tests_properties(utest_navic_l5_tgd PROPERTIES LABELS "utest")

# RTCM3 MSM BDS B2b round-trip test (issue #333 / #296)
add_executable(utest_msm_bds_b2b ${_UTEST_DIR}/utest_msm_bds_b2b.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_msm_bds_b2b PRIVATE -std=c11)
target_link_libraries(utest_msm_bds_b2b PRIVATE mrtklib)
add_test(NAME utest_msm_bds_b2b COMMAND utest_msm_bds_b2b
         WORKING_DIRECTORY ${_UTEST_DIR})
set_tests_properties(utest_msm_bds_b2b PROPERTIES LABELS "utest")

# RTCM3 MSM half-cycle ambiguity indicator to LLI, MSM4 to MSM7 round trip (#531).
add_executable(utest_msm_half_lli ${_UTEST_DIR}/utest_msm_half_lli.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_msm_half_lli PRIVATE -std=c11)
target_link_libraries(utest_msm_half_lli PRIVATE mrtklib)
add_test(NAME utest_msm_half_lli COMMAND utest_msm_half_lli)
set_tests_properties(utest_msm_half_lli PROPERTIES LABELS "utest")

# RTCM3 MSM decode of a signal whose band the signal selection removed from obsdef (#548).
add_executable(utest_msm_unselected_band ${_UTEST_DIR}/utest_msm_unselected_band.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_msm_unselected_band PRIVATE -std=c11)
target_link_libraries(utest_msm_unselected_band PRIVATE mrtklib)
add_test(NAME utest_msm_unselected_band COMMAND utest_msm_unselected_band)
set_tests_properties(utest_msm_unselected_band PROPERTIES LABELS "utest")

# RTCM3 1004 / 1012 place L2 at the slot of its band in the signal plan (#649).
add_executable(utest_legacy_l2_slot ${_UTEST_DIR}/utest_legacy_l2_slot.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_legacy_l2_slot PRIVATE -std=c11)
target_link_libraries(utest_legacy_l2_slot PRIVATE mrtklib)
add_test(NAME utest_legacy_l2_slot COMMAND utest_legacy_l2_slot)
set_tests_properties(utest_legacy_l2_slot PROPERTIES LABELS "utest")

# MADOCA-PPP L6E CSSR BeiDou GNSS ID 3 signal decode (issue #401, MDC-005).
add_executable(utest_mcssr_bd3 ${_UTEST_DIR}/utest_mcssr_bd3.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_mcssr_bd3 PRIVATE -std=c11)
target_link_libraries(utest_mcssr_bd3 PRIVATE mrtklib)
add_test(NAME utest_mcssr_bd3 COMMAND utest_mcssr_bd3
         WORKING_DIRECTORY ${_UTEST_DIR})
set_tests_properties(utest_mcssr_bd3 PROPERTIES LABELS "utest")

# Quectel LG290P stream (QGC + RTCM3, #571). Fixture tests/utest/qgc_lg290p.bin
# (QGC frames of a real capture, scripts/tests/make_qgc_fixture.py); RTCM3 from
# tests/data/rtklib/rcvraw/GMSD7_20121014.rtcm3.
add_executable(utest_qgc ${_UTEST_DIR}/utest_qgc.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_qgc PRIVATE -std=c11)
target_link_libraries(utest_qgc PRIVATE mrtklib)
add_test(NAME utest_qgc COMMAND utest_qgc
         WORKING_DIRECTORY ${_UTEST_DIR})
set_tests_properties(utest_qgc PROPERTIES LABELS "utest")

# QZSS L6 frame header parsing / service classification (issue #351).
# l6_frames.bin: one real 218-byte frame per service (CLAS, MADOCA, MADOCA
# iono, QZNMA) from mosaic-G5 SBF captures (scripts/tests/extract_l6_frames.py).
add_executable(utest_l6_header ${_UTEST_DIR}/utest_l6_header.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_l6_header PRIVATE -std=c11)
target_link_libraries(utest_l6_header PRIVATE mrtklib)
add_test(NAME utest_l6_header COMMAND utest_l6_header
         WORKING_DIRECTORY ${_UTEST_DIR})
set_tests_properties(utest_l6_header PROPERTIES LABELS "utest")

# DGS QZSS L6 frame container of DATAGNSS QZS-6C / MA-10P. Fixtures
# tests/utest/l6route_ma10p.dgs (real slice) and l6route_dgs_l6e.dgs
# (re-wrapped L6E frames), scripts/tests/make_dgs_fixtures.py.
add_executable(utest_dgs ${_UTEST_DIR}/utest_dgs.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_dgs PRIVATE -std=c11)
target_link_libraries(utest_dgs PRIVATE mrtklib)
add_test(NAME utest_dgs COMMAND utest_dgs
         WORKING_DIRECTORY ${_UTEST_DIR})
set_tests_properties(utest_dgs PROPERTIES LABELS "utest")

# QZSS L6 frame routing in the UBX/SBF decoders (issue #351 PR-B). Fixtures
# tests/utest/l6route_*: short real SBF/UBX slices plus re-wrapped real frames
# (scripts/tests/make_l6_route_fixtures.py).
add_executable(utest_l6_route ${_UTEST_DIR}/utest_l6_route.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_l6_route PRIVATE -std=c11)
target_link_libraries(utest_l6_route PRIVATE mrtklib)
add_test(NAME utest_l6_route COMMAND utest_l6_route
         WORKING_DIRECTORY ${_UTEST_DIR})
set_tests_properties(utest_l6_route PROPERTIES LABELS "utest")

# RTK server initialization (#698): rtksvrnew() (fresh calloc block, left
# unwritten) and rtksvrinit() on a block of any content give the same server.
add_executable(utest_rtksvr_init ${_UTEST_DIR}/utest_rtksvr_init.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_rtksvr_init PRIVATE -std=c11)
target_link_libraries(utest_rtksvr_init PRIVATE mrtklib)
add_test(NAME utest_rtksvr_init COMMAND utest_rtksvr_init
         WORKING_DIRECTORY ${_UTEST_DIR})
set_tests_properties(utest_rtksvr_init PROPERTIES LABELS "utest")

# MADOCA-PPP L6E / L6D iono message assembly across a lost frame (#363), on
# the utest_l6_route SBF fixtures.
add_executable(utest_madoca_l6gap ${_UTEST_DIR}/utest_madoca_l6gap.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_madoca_l6gap PRIVATE -std=c11)
target_link_libraries(utest_madoca_l6gap PRIVATE mrtklib)
add_test(NAME utest_madoca_l6gap COMMAND utest_madoca_l6gap
         WORKING_DIRECTORY ${_UTEST_DIR})
set_tests_properties(utest_madoca_l6gap PROPERTIES LABELS "utest")

# MADOCA-PPP L6D regions of pppiono_t allocated when decoded (#331).
add_executable(utest_pppiono_region ${_UTEST_DIR}/utest_pppiono_region.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_pppiono_region PRIVATE -std=c11)
target_link_libraries(utest_pppiono_region PRIVATE mrtklib)
add_test(NAME utest_pppiono_region COMMAND utest_pppiono_region)
set_tests_properties(utest_pppiono_region PROPERTIES LABELS "utest")

# Serial stream write byte count over a pseudo-terminal pair (#343).
add_executable(utest_stream_serial ${_UTEST_DIR}/utest_stream_serial.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_stream_serial PRIVATE -std=c11)
target_link_libraries(utest_stream_serial PRIVATE mrtklib)
add_test(NAME utest_stream_serial COMMAND utest_stream_serial)
set_tests_properties(utest_stream_serial PROPERTIES TIMEOUT 30 LABELS "utest;stream")

# 64-bit stream byte counters through strsum() (#368).
add_executable(utest_stream_bytes ${_UTEST_DIR}/utest_stream_bytes.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_stream_bytes PRIVATE -std=c11)
target_link_libraries(utest_stream_bytes PRIVATE mrtklib)
add_test(NAME utest_stream_bytes COMMAND utest_stream_bytes)
set_tests_properties(utest_stream_bytes PROPERTIES LABELS "utest;stream")

# FTP/HTTP path decoding without a password in decodeftppath() / stropen().
add_executable(utest_stream_ftp_path ${_UTEST_DIR}/utest_stream_ftp_path.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_stream_ftp_path PRIVATE -std=c11)
target_link_libraries(utest_stream_ftp_path PRIVATE mrtklib)
add_test(NAME utest_stream_ftp_path COMMAND utest_stream_ftp_path)
set_tests_properties(utest_stream_ftp_path PROPERTIES LABELS "utest;stream")

# BeiDou PPP-B2b decoder test. Drives the public b2b_input_msg() API with
# synthetic 61-byte messages (no real signal data); same explicit registration
# as utest_has_mt1 (source name is utest_b2b.c, not t_*.c).
add_executable(utest_b2b ${_UTEST_DIR}/utest_b2b.c)
# Override global -ansi (=C90): this test uses C99 for-loop declarations (P-01).
target_compile_options(utest_b2b PRIVATE -std=c11)
target_link_libraries(utest_b2b PRIVATE mrtklib)
add_test(NAME utest_b2b COMMAND utest_b2b
         WORKING_DIRECTORY ${_UTEST_DIR})
set_tests_properties(utest_b2b PROPERTIES LABELS "utest")

# SouthPAN PVS test: synthetic DFMC L5 MT32 messages through sbsupdatepvs(),
# the .sbs band round trip and satpos(EPHOPT_SSRAPC) with a synthetic GPS
# ephemeris (no real signal data).
add_executable(utest_pvs ${_UTEST_DIR}/utest_pvs.c)
# Override global -ansi (=C90): this test uses C99 declarations (P-01).
target_compile_options(utest_pvs PRIVATE -std=c11)
target_link_libraries(utest_pvs PRIVATE mrtklib)
add_test(NAME utest_pvs COMMAND utest_pvs
         WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
set_tests_properties(utest_pvs PROPERTIES LABELS "utest")

# NTRIP v2 chunked codec test (header-only, no library dependency)
add_executable(t_ntrip ${_UTEST_DIR}/t_ntrip.c)
# Override global -ansi (=C90) for this target, same as mrtklib target.
# Note: set_property(C_STANDARD 11) and target_compile_features(c_std_11) do NOT
# override -ansi from add_compile_options(); explicit -std=c11 is required.
target_compile_options(t_ntrip PRIVATE -std=c11)
add_test(NAME utest_t_ntrip COMMAND t_ntrip
         WORKING_DIRECTORY ${_UTEST_DIR})
set_tests_properties(utest_t_ntrip PROPERTIES LABELS "utest")

# NTRIP server handshake: v1/v2 decision from the request sent and the
# response (#385). Includes mrtk_stream.c to reach the private rspntrip_s().
add_executable(utest_ntrip_server_response ${_UTEST_DIR}/utest_ntrip_server_response.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_ntrip_server_response PRIVATE -std=c11)
target_link_libraries(utest_ntrip_server_response PRIVATE mrtklib)
add_test(NAME utest_ntrip_server_response COMMAND utest_ntrip_server_response)
set_tests_properties(utest_ntrip_server_response PROPERTIES LABELS "utest")

# NTRIP caster: rejected requests trace fixed text at level 2 with no request
# text. Includes mrtk_stream.c to reach the private rsp_ntripc().
add_executable(utest_ntripc_request ${_UTEST_DIR}/utest_ntripc_request.c)
target_compile_options(utest_ntripc_request PRIVATE -std=c11)
target_link_libraries(utest_ntripc_request PRIVATE mrtklib)
add_test(NAME utest_ntripc_request COMMAND utest_ntripc_request)
set_tests_properties(utest_ntripc_request PROPERTIES LABELS "utest")

# SBF QZSS SVID 181-190 -> J01-J10 (#471) in MeasEpoch, QZSRawL1CA and QZSNav.
# Fixtures tests/utest/sbfqzs_*: real SBF blocks
# (scripts/tests/make_sbf_qzss_svid_fixtures.py).
add_executable(utest_sbf_qzss_svid ${_UTEST_DIR}/utest_sbf_qzss_svid.c)
# Override global -ansi (=C90): this test uses C11 (P-01).
target_compile_options(utest_sbf_qzss_svid PRIVATE -std=c11)
target_link_libraries(utest_sbf_qzss_svid PRIVATE mrtklib)
add_test(NAME utest_sbf_qzss_svid COMMAND utest_sbf_qzss_svid
         WORKING_DIRECTORY ${_UTEST_DIR})
set_tests_properties(utest_sbf_qzss_svid PROPERTIES LABELS "utest")

# SBF MeasEpoch Type-2 Doppler with the Type-1 band left out of the signal
# plan (#600); reuses the MeasEpoch of tests/utest/sbfqzs_g5.sbf.
add_executable(utest_sbf_type2_doppler ${_UTEST_DIR}/utest_sbf_type2_doppler.c)
target_compile_options(utest_sbf_type2_doppler PRIVATE -std=c11)
target_link_libraries(utest_sbf_type2_doppler PRIVATE mrtklib)
add_test(NAME utest_sbf_type2_doppler COMMAND utest_sbf_type2_doppler
         WORKING_DIRECTORY ${_UTEST_DIR})
set_tests_properties(utest_sbf_type2_doppler PROPERTIES LABELS "utest")

# GLONASS L2 code in slot 1 follows the code priority (L2C/A, else L2P) in the
# SBF / NovAtel / Javad decoders (#665); reuses tests/utest/sbfqzs_g5.sbf (mosaic-G5,
# L2C/A + L2P) and adds sbfglo_mcla.sbf (one mosaic-CLAS MeasEpoch, L2C/A only).
add_executable(utest_glo_l2_pri ${_UTEST_DIR}/utest_glo_l2_pri.c)
target_compile_options(utest_glo_l2_pri PRIVATE -std=c11)
target_link_libraries(utest_glo_l2_pri PRIVATE mrtklib)
add_test(NAME utest_glo_l2_pri COMMAND utest_glo_l2_pri
         WORKING_DIRECTORY ${_UTEST_DIR})
set_tests_properties(utest_glo_l2_pri PROPERTIES LABELS "utest")

# Concurrent geoidh() queries and opengeoid() / closegeoid() replacement on a
# synthetic EGM96 grid written to a temporary directory. The timeout catches a
# deadlock.
add_executable(utest_geoid_threads ${_UTEST_DIR}/utest_geoid_threads.c)
target_compile_options(utest_geoid_threads PRIVATE -std=c11)
target_link_libraries(utest_geoid_threads PRIVATE mrtklib)
add_test(NAME utest_geoid_threads COMMAND utest_geoid_threads)
set_tests_properties(utest_geoid_threads PROPERTIES LABELS "utest" TIMEOUT 60)

# RTK server lifecycle: isolate crashes and hangs to one case per process.
add_executable(utest_rtksvr_lifecycle ${_UTEST_DIR}/utest_rtksvr_lifecycle.c)
target_compile_options(utest_rtksvr_lifecycle PRIVATE -std=c11)
target_link_libraries(utest_rtksvr_lifecycle PRIVATE mrtklib)
foreach(case start_state stop_after_start start_failure_cleanup stop_without_start double_stop small_buffer)
    add_test(NAME utest_rtksvr_lifecycle_${case}
             COMMAND utest_rtksvr_lifecycle ${case} ${_UTEST_DIR}/l6_frames.bin
             WORKING_DIRECTORY ${_UTEST_DIR})
    set_tests_properties(utest_rtksvr_lifecycle_${case} PROPERTIES LABELS "utest" TIMEOUT 30)
endforeach()
set_tests_properties(utest_rtksvr_lifecycle_small_buffer PROPERTIES SKIP_RETURN_CODE 77)

# Trace sink: one process per case, including stream credential checks.
add_executable(utest_trace_sink ${_UTEST_DIR}/utest_trace_sink.c)
target_compile_options(utest_trace_sink PRIVATE -std=c11)
target_link_libraries(utest_trace_sink PRIVATE mrtklib)
foreach(case levels_without_file levels_with_file level_change register_rules tracet_no_prefix
             truncation long_with_file nul_in_message file_threads dumps_not_delivered threads
             ntripc_secret ftp_secret)
    add_test(NAME utest_trace_sink_${case} COMMAND utest_trace_sink ${case})
    set_tests_properties(utest_trace_sink_${case} PROPERTIES LABELS "utest" TIMEOUT 30)
endforeach()
set_tests_properties(utest_trace_sink_ftp_secret PROPERTIES SKIP_RETURN_CODE 77)

# Command-layer events: sequential cases share its sole process-global instance.
add_executable(utest_rcvcmd_events ${_UTEST_DIR}/utest_rcvcmd_events.c
    apps/rtkrcv/rcvcmd.c apps/rtkrcv/rcvevent.c)
target_compile_options(utest_rcvcmd_events PRIVATE -std=c11)
target_include_directories(utest_rcvcmd_events PRIVATE apps/rtkrcv)
target_link_libraries(utest_rcvcmd_events PRIVATE mrtklib)
add_test(NAME utest_rcvcmd_events COMMAND utest_rcvcmd_events)
set_tests_properties(utest_rcvcmd_events PROPERTIES LABELS "utest" TIMEOUT 30)
add_test(NAME utest_rcvcmd_events_errbuf COMMAND utest_rcvcmd_events errbuf
    ${CMAKE_SOURCE_DIR}/tests/data/malib/MALIB_OSS_data_obsnav_240822-1100.sbf)
set_tests_properties(utest_rcvcmd_events_errbuf PROPERTIES
    LABELS "utest" TIMEOUT 40 FIXTURES_REQUIRED regression_data)
# Displays and option changes while a notice or a confirmation holds a transition.
add_test(NAME utest_rcvcmd_events_holds COMMAND utest_rcvcmd_events holds)
set_tests_properties(utest_rcvcmd_events_holds PROPERTIES LABELS "utest" TIMEOUT 30)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_definitions(utest_rcvcmd_events PRIVATE RCVCMD_TEST_THREADS)
    target_link_options(utest_rcvcmd_events PRIVATE
        -Wl,--wrap=pthread_create -Wl,--wrap=pthread_join -Wl,--wrap=rtksvrstop
        -Wl,--wrap=rtksvrstart -Wl,--wrap=rtksvrlock -Wl,--wrap=rtksvrunlock)
    foreach(case close_without_initialize destroy_without_initialize collector_create_failure collector_bounds
            reader_exclusion)
        add_test(NAME utest_rcvcmd_events_${case} COMMAND utest_rcvcmd_events ${case})
        set_tests_properties(utest_rcvcmd_events_${case} PROPERTIES LABELS "utest" TIMEOUT 5)
    endforeach()
endif()

# Event ring of the rtkrcv command layer: sequence, wraparound and solution reads.
add_executable(utest_rcvevent ${_UTEST_DIR}/utest_rcvevent.c apps/rtkrcv/rcvevent.c)
target_compile_options(utest_rcvevent PRIVATE -std=c11)
target_include_directories(utest_rcvevent PRIVATE apps/rtkrcv)
target_link_libraries(utest_rcvevent PRIVATE mrtklib)
add_test(NAME utest_rcvevent COMMAND utest_rcvevent)
set_tests_properties(utest_rcvevent PROPERTIES LABELS "utest")

# Virtual console output: a line longer than the buffer of vt_printf() is cut (#793).
add_executable(utest_vt ${_UTEST_DIR}/utest_vt.c apps/rtkrcv/vt.c)
target_compile_options(utest_vt PRIVATE -std=c11)
target_include_directories(utest_vt PRIVATE apps/rtkrcv)
target_link_libraries(utest_vt PRIVATE mrtklib)
add_test(NAME utest_vt COMMAND utest_vt)
# A client that does not read: the console waits, a stop request ends the wait (#792).
add_test(NAME utest_vt_stop COMMAND utest_vt stop)
set_tests_properties(utest_vt utest_vt_stop PROPERTIES LABELS "utest" TIMEOUT 30)

# ── RINEX 4 test data fixture (decompress BRD400 NAV) ────────────────────────
set(_RINEX4_DIR ${CMAKE_SOURCE_DIR}/tests/data/rinex4)
set(_BRD400_GZ  ${_RINEX4_DIR}/BRD400DLR_S_20260680000_01D_MN.rnx.gz)
set(_BRD400_RNX ${_RINEX4_DIR}/BRD400DLR_S_20260680000_01D_MN.rnx)
add_test(NAME rinex4_setup
    COMMAND bash -c "gunzip -kf ${_BRD400_GZ}"
)
set_tests_properties(rinex4_setup PROPERTIES
    FIXTURES_SETUP  rinex4_data
    LABELS          "utest"
    TIMEOUT         10
)
add_test(NAME rinex4_cleanup
    COMMAND ${CMAKE_COMMAND} -E rm -f ${_BRD400_RNX}
)
set_tests_properties(rinex4_cleanup PROPERTIES
    FIXTURES_CLEANUP rinex4_data
    LABELS           "utest"
    TIMEOUT          5
)
set_tests_properties(utest_t_rinex4 PROPERTIES
    FIXTURES_REQUIRED rinex4_data
    TIMEOUT           30
)

# ── Python-based comparison tool ─────────────────────────────────────────────
find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME ubx_x20_signals
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_ubx_x20.py
            $<TARGET_FILE:mrtk>)
    set_tests_properties(ubx_x20_signals PROPERTIES LABELS "regression;ubx" TIMEOUT 40)
    add_test(NAME rtkrcv_console
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_rtkrcv_console.py
            $<TARGET_FILE:mrtk> ${CMAKE_SOURCE_DIR}/tests/data/malib/MALIB_OSS_data_obsnav_240822-1100.sbf)
    set_tests_properties(rtkrcv_console PROPERTIES
        LABELS "utest" TIMEOUT 60 FIXTURES_REQUIRED regression_data)
endif()

set(_COMPARE_POS      ${CMAKE_SOURCE_DIR}/scripts/tests/compare_pos.py)
set(_COMPARE_POS_ABS  ${CMAKE_SOURCE_DIR}/scripts/tests/compare_pos_abs.py)
set(_COMPARE_NMEA_ABS ${CMAKE_SOURCE_DIR}/scripts/tests/compare_nmea_abs.py)
set(_CHECK_SCATTER    ${CMAKE_SOURCE_DIR}/scripts/tests/check_pos_scatter.py)

# mrtk l6extract output names {prefix}.{PRN}.l6d|l6e and frame counts on the
# tests/utest/l6route_* fixtures: signal and PRN come from the L6 header, not
# the receiver container (#362).
add_test(NAME l6extract_names
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_l6extract.py
        $<TARGET_FILE:mrtk> ${_UTEST_DIR} ${CMAKE_BINARY_DIR}/l6extract_names)
set_tests_properties(l6extract_names PROPERTIES TIMEOUT 60 LABELS "utest")

# mrtk convert -r qgc / mrtk l6extract -r qgc on a Quectel LG290P-like stream
# built at test time from GMSD7_20121014.rtcm3 + tests/utest/qgc_lg290p.bin,
# with NMEA and synthesized NAV-TIME interleaved: RINEX OBS / NAV equal the
# plain RTCM3 conversion, L6 / B2b equal the QGC-only extraction (#571).
add_test(NAME qgc_tools
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_qgc_tools.py
        $<TARGET_FILE:mrtk> ${_UTEST_DIR}
        ${CMAKE_SOURCE_DIR}/tests/data/rtklib/rcvraw/GMSD7_20121014.rtcm3
        ${CMAKE_BINARY_DIR}/qgc_tools)
set_tests_properties(qgc_tools PROPERTIES TIMEOUT 60 LABELS "utest")

# `status` of mrtk run lists more RTCM 3 message types than fit a line buffer.
add_test(NAME rtkrcv_status_rtcm
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_rtkrcv_status_rtcm.py
        $<TARGET_FILE:mrtk>)
set_tests_properties(rtkrcv_status_rtcm PROPERTIES TIMEOUT 60 LABELS "utest")

# tcpsvr rebind after a restart with a client still connected: SO_REUSEADDR
# must reach the library's server sockets (#367).
add_test(NAME stream_tcpsvr_rebind
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_tcpsvr_rebind.py
        $<TARGET_FILE:mrtk>)
set_tests_properties(stream_tcpsvr_rebind PROPERTIES TIMEOUT 60 LABELS "utest;stream")

# mrtk run reclaims the slot of a remote console dropped without `exit`.
add_test(NAME rtkrcv_console_slots
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_rtkrcv_console_slots.py
        $<TARGET_FILE:mrtk>)
set_tests_properties(rtkrcv_console_slots PROPERTIES TIMEOUT 60 LABELS "utest")

# mrtk run closes a console connection that fails to open (reset by the client).
# Open-file limit 32, 80 resets. Measured on Linux without the fix: 80 of 80
# resets leaked a descriptor (3 runs), and the test failed after 34 resets.
add_test(NAME rtkrcv_console_reset
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_rtkrcv_console_reset.py
        $<TARGET_FILE:mrtk>)
set_tests_properties(rtkrcv_console_reset PROPERTIES TIMEOUT 60 LABELS "utest")

# mrtk run exits on SIGTERM whatever its local or remote console does: input,
# a repeating display, output nobody reads, a !command (#792).
add_test(NAME rtkrcv_console_stop
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_rtkrcv_console_stop.py
        $<TARGET_FILE:mrtk>)
set_tests_properties(rtkrcv_console_stop PROPERTIES TIMEOUT 120 LABELS "utest")

# mrtk run warns at start when signals lists a code that SBF input never has (#653).
add_test(NAME rtkrcv_sbf_signals
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_rtkrcv_sbf_signals.py
        $<TARGET_FILE:mrtk>)
set_tests_properties(rtkrcv_sbf_signals PROPERTIES TIMEOUT 120 LABELS "utest")

# Benchmark fix-reliability metrics (correct fixes, misfix events, recovery)
# on a synthetic grid (#582).
add_test(NAME benchmark_reliability_metrics
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_reliability_metrics.py)
set_tests_properties(benchmark_reliability_metrics PROPERTIES TIMEOUT 30 LABELS "utest")
# GICI reference: lever-arm attitude rotations and header parsing (#583).
add_test(NAME benchmark_gici_reference
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_gici_reference.py)
set_tests_properties(benchmark_gici_reference PROPERTIES TIMEOUT 30 LABELS "utest")

# ── Decoder fuzz harnesses (#671 S2, #297) ───────────────────────────────────
# One harness per wire decoder (tests/fuzz/). By default each links the replay
# driver and runs its committed corpus (seeds and the inputs that crashed a
# decoder) as a test. With MRTK_FUZZ_ENGINE (the "fuzz" preset, clang only)
# each links libFuzzer instead and no test is registered; docs/dev/fuzzing.md.
option(MRTK_FUZZ_ENGINE "Link the fuzz harnesses with libFuzzer instead of the replay driver" OFF)
set(_FUZZ_DIR ${CMAKE_SOURCE_DIR}/tests/fuzz)
function(mrtk_add_fuzzer name source)
    add_executable(fuzz_${name} ${_FUZZ_DIR}/${source})
    target_compile_options(fuzz_${name} PRIVATE -std=c11)
    target_compile_definitions(fuzz_${name} PRIVATE ${ARGN})
    target_link_libraries(fuzz_${name} PRIVATE mrtklib)
    if(MRTK_FUZZ_ENGINE)
        target_link_options(fuzz_${name} PRIVATE -fsanitize=fuzzer)
    else()
        target_sources(fuzz_${name} PRIVATE ${_FUZZ_DIR}/fuzz_driver.c)
        add_test(NAME fuzz_replay_${name} COMMAND fuzz_${name} ${_FUZZ_DIR}/corpus/${name})
        set_tests_properties(fuzz_replay_${name} PROPERTIES TIMEOUT 120 LABELS "utest;fuzz")
    endif()
endfunction()
mrtk_add_fuzzer(rtcm2  fuzz_rtcm.c FUZZ_RTCM=2)
mrtk_add_fuzzer(rtcm3  fuzz_rtcm.c FUZZ_RTCM=3)
mrtk_add_fuzzer(oem4   fuzz_raw.c FUZZ_FORMAT=STRFMT_OEM4)
mrtk_add_fuzzer(oem3   fuzz_raw.c FUZZ_FORMAT=STRFMT_OEM3)
mrtk_add_fuzzer(ubx    fuzz_raw.c FUZZ_FORMAT=STRFMT_UBX)
mrtk_add_fuzzer(ss2    fuzz_raw.c FUZZ_FORMAT=STRFMT_SS2)
mrtk_add_fuzzer(cres   fuzz_raw.c FUZZ_FORMAT=STRFMT_CRES)
mrtk_add_fuzzer(stq    fuzz_raw.c FUZZ_FORMAT=STRFMT_STQ)
mrtk_add_fuzzer(javad  fuzz_raw.c FUZZ_FORMAT=STRFMT_JAVAD)
mrtk_add_fuzzer(nvs    fuzz_raw.c FUZZ_FORMAT=STRFMT_NVS)
mrtk_add_fuzzer(binex  fuzz_raw.c FUZZ_FORMAT=STRFMT_BINEX)
mrtk_add_fuzzer(rt17   fuzz_raw.c FUZZ_FORMAT=STRFMT_RT17)
mrtk_add_fuzzer(sbf    fuzz_raw.c FUZZ_FORMAT=STRFMT_SEPT)
mrtk_add_fuzzer(dgs    fuzz_raw.c FUZZ_FORMAT=STRFMT_DGS)
mrtk_add_fuzzer(qgc    fuzz_raw.c FUZZ_FORMAT=STRFMT_QGC)
mrtk_add_fuzzer(clas   fuzz_clas.c)
mrtk_add_fuzzer(l6e    fuzz_madoca.c FUZZ_L6D=0)
mrtk_add_fuzzer(l6d    fuzz_madoca.c FUZZ_L6D=1)
mrtk_add_fuzzer(has    fuzz_has.c)
mrtk_add_fuzzer(b2b    fuzz_b2b.c)
mrtk_add_fuzzer(sbas   fuzz_sbas.c)
mrtk_add_fuzzer(rinex  fuzz_rinex.c)
mrtk_add_fuzzer(toml   fuzz_toml.c)

# Malformed input to the wire decoders (#297): truncated, damaged, over-long
# and garbage frames built from the fuzz corpus seeds. Writes scratch files,
# so it runs in its own directory under the build tree.
add_executable(utest_decode_negative ${_UTEST_DIR}/utest_decode_negative.c)
target_compile_options(utest_decode_negative PRIVATE -std=c11)
target_link_libraries(utest_decode_negative PRIVATE mrtklib)
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/utest_decode_negative_work)
add_test(NAME utest_decode_negative COMMAND utest_decode_negative ${_FUZZ_DIR}/corpus
         WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/utest_decode_negative_work)
set_tests_properties(utest_decode_negative PROPERTIES TIMEOUT 120 LABELS "utest;fuzz")

# ── Regression test data ─────────────────────────────────────────────────────
set(_TESTDATA  ${CMAKE_SOURCE_DIR}/tests/data/malib)
set(_REFDATA   ${CMAKE_SOURCE_DIR}/tests/data/malib)
set(_TESTCMAKE ${CMAKE_SOURCE_DIR}/tests/cmake)

# ── Fixture: extract / clean test data archive ───────────────────────────────
# Archive has ./data/ prefix internally; --strip-components=2 removes it.
add_test(NAME regression_setup
    COMMAND bash -c "tar xzf ${_TESTDATA}/MALIB_OSS_data.tar.gz --strip-components=2 -C ${_TESTDATA}"
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(regression_setup PROPERTIES
    FIXTURES_SETUP  regression_data
    TIMEOUT         30
)

# ── Fixture: download IONEX TEC file (for recvbias) ──────────────────────────
add_test(NAME regression_download_tec
    COMMAND ${CMAKE_COMMAND}
        -DTESTDATA_DIR=${_TESTDATA}
        -P ${_TESTCMAKE}/download_tec.cmake
)
set_tests_properties(regression_download_tec PROPERTIES
    FIXTURES_SETUP  regression_data
    TIMEOUT         60
)

add_test(NAME regression_cleanup
    COMMAND ${CMAKE_COMMAND}
        -DTESTDATA_DIR=${_TESTDATA}
        -P ${_TESTCMAKE}/cleanup_testdata.cmake
)
set_tests_properties(regression_cleanup PROPERTIES
    FIXTURES_CLEANUP regression_data
)

# ── rnx2rtkp SPP regression ───────────────────────────────────────────────────
add_test(NAME rnx2rtkp_spp
    COMMAND $<TARGET_FILE:mrtk> post
        -p 0 -sys G,R,E,J
        -o ${CMAKE_BINARY_DIR}/out_spp.pos
        ${_TESTDATA}/MALIB_OSS_data_obsnav_240822-1100.obs
        ${_TESTDATA}/MALIB_OSS_data_obsnav_240822-1100.nav
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(rnx2rtkp_spp PROPERTIES
    FIXTURES_REQUIRED regression_data
    TIMEOUT           60
    LABELS            "regression;spp"
)

add_test(NAME rnx2rtkp_spp_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS}
        ${_REFDATA}/MALIB_OSS_data_obsnav_240822-1100.pp.spp.pos
        ${CMAKE_BINARY_DIR}/out_spp.pos
        --tolerance 0.005
)
set_tests_properties(rnx2rtkp_spp_check PROPERTIES
    DEPENDS           rnx2rtkp_spp
    FIXTURES_REQUIRED regression_data
    LABELS            "regression;spp"
)

# ── mrtk post: -sys replaces the systems of the -k file (#522) ───────────────
# conf/benchmark/single.toml sets GPS, Galileo, QZSS and BeiDou. -sys G,J was
# OR-ed into that set and changed nothing; the status file must now name GPS
# and QZSS satellites only, and both.
add_test(NAME post_sys_override
    COMMAND bash -c [=["$0" post -k "$1" -sys G -sys J -y 2 -o "$2" "$3" "$4" || exit 1
        sys=$(grep '^\$SAT' "$2.stat" | cut -d, -f4 | cut -c1 | sort -u | tr -d '\n')
        echo "systems in $2.stat: $sys"; [ "$sys" = GJ ]]=]
        $<TARGET_FILE:mrtk>
        ${CMAKE_SOURCE_DIR}/conf/benchmark/single.toml
        ${CMAKE_BINARY_DIR}/out_post_sys_override.pos
        ${_TESTDATA}/MALIB_OSS_data_obsnav_240822-1100.obs
        ${_TESTDATA}/MALIB_OSS_data_obsnav_240822-1100.nav
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(post_sys_override PROPERTIES
    FIXTURES_REQUIRED regression_data
    TIMEOUT           60
    LABELS            "regression;spp"
)

# ── mrtk post: a session that cannot run is an error (#646) ──────────────────
# Without observation or navigation data mrtk post used to print the error and
# exit 0, so a test whose inputs were missing passed. The exit status must be
# an error of mrtk post itself (254 or 255 natively), not a signal (128 + n),
# and the message must name the cause.
# Arguments: mrtk, the message, the options and files of mrtk post.
set(_POST_REFUSED_SH [=[want=$1; shift; out=$("$0" post "$@" 2>&1); rc=$?; echo "$out"; echo "exit status $rc"; [ $rc -ne 0 ] && { [ $rc -lt 128 ] || [ $rc -ge 254 ]; } && grep -qF "$want" <<<"$out"]=])
add_test(NAME post_no_obs_exit
    COMMAND bash -c "${_POST_REFUSED_SH}" $<TARGET_FILE:mrtk>
        "error : no obs data"
        -p 0 -o ${CMAKE_BINARY_DIR}/out_post_no_obs.pos
        ${CMAKE_BINARY_DIR}/no_such_file.obs
        ${CMAKE_SOURCE_DIR}/tests/data/rtklib/rinex/07590920.05n)
add_test(NAME post_no_nav_exit
    COMMAND bash -c "${_POST_REFUSED_SH}" $<TARGET_FILE:mrtk>
        "error : no nav data"
        -p 0 -o ${CMAKE_BINARY_DIR}/out_post_no_nav.pos
        ${CMAKE_SOURCE_DIR}/tests/data/rtklib/rinex/07590920.05o
        ${CMAKE_BINARY_DIR}/no_such_file.nav)
# A satellite_ephemeris that contradicts the correction is refused before any
# input is read (#172).
set(_CORR_SATEPH_CONF ${CMAKE_BINARY_DIR}/post_correction_sateph.toml)
file(WRITE ${_CORR_SATEPH_CONF}
"[positioning]\nmode = \"ppp-static\"\ncorrection = \"igs\"\nsatellite_ephemeris = \"brdc+ssrapc\"\n")
add_test(NAME post_correction_sateph_exit
    COMMAND bash -c "${_POST_REFUSED_SH}" $<TARGET_FILE:mrtk>
        "invalid satellite_ephemeris=brdc+ssrapc for correction=igs"
        -k ${_CORR_SATEPH_CONF}
        -o ${CMAKE_BINARY_DIR}/out_post_correction_sateph.pos
        ${CMAKE_SOURCE_DIR}/tests/data/rtklib/rinex/07590920.05o
        ${CMAKE_SOURCE_DIR}/tests/data/rtklib/rinex/07590920.05n)
set_tests_properties(post_no_obs_exit post_no_nav_exit post_correction_sateph_exit PROPERTIES
    TIMEOUT 60
    LABELS  "regression;spp"
)

# ── recvbias regression ──────────────────────────────────────────────────────
# Note: recvbias returns exit code 1 on success (non-standard).
# The bash wrapper normalises this so CTest sees exit code 0.
add_test(NAME recvbias_rb
    COMMAND bash -c "\"$@\"; rc=$?; [ $rc -eq 1 ] && exit 0 || exit $rc" _
        $<TARGET_FILE:mrtk> bias
        -td 2024/8/22
        -nav ${_TESTDATA}/MALIB_OSS_data_obsnav_240822-1100.nav
        -tec ${_TESTDATA}/COD0OPSFIN_20242350000_01D_01H_GIM.INX
        -scb ${_TESTDATA}/2024235L.209.l6
        -pos -3961440.433,3308948.812,3734425.963
        -el 30
        -bds2prn C01-C18
        -out ${CMAKE_BINARY_DIR}/out_rb.bia
        ${_TESTDATA}/MALIB_OSS_data_obsnav_240822-1100.obs
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(recvbias_rb PROPERTIES
    FIXTURES_REQUIRED regression_data
    TIMEOUT           120
    LABELS            "regression;recvbias"
)

add_test(NAME recvbias_rb_check
    COMMAND ${CMAKE_COMMAND}
        -DOUTPUT=${CMAKE_BINARY_DIR}/out_rb.bia
        -DREFERENCE=${_REFDATA}/MALIB_OSS_data_obsnav_240822-1100.rb.bia
        -DTHRESHOLD=90
        -P ${_TESTCMAKE}/compare_bia.cmake
)
set_tests_properties(recvbias_rb_check PROPERTIES
    DEPENDS           recvbias_rb
    FIXTURES_REQUIRED regression_data
    LABELS            "regression;recvbias"
)

# ── rtkrcv RT-PPP regression ──────────────────────────────────────────────────
# Slower test (~60-120s): replays SBF files at x10 speed via rtkrcv file stream.
# The run itself gates the count of output lines (≥90% of the upstream MALIB
# rtkrcv reference); fix rate and position are gated by rtkrcv_rt_check.
# Every rtkrcv_* replay is the setup of a fixture <replay>_out, and the checks
# that read its output require that fixture rather than DEPENDS on the replay:
# DEPENDS only orders tests already selected, so `ctest -R <check>` alone
# would read a missing or old file (#659).
add_test(NAME rtkrcv_rt
    COMMAND bash ${_TESTCMAKE}/run_rtkrcv_test.sh
        $<TARGET_FILE:mrtk> run
        ${CMAKE_SOURCE_DIR}
        ${_REFDATA}/MALIB_OSS_data_obsnav_240822-1100.rt.pos
        10
        conf/malib/rtkrcv.toml
        52003
        300
        ${CMAKE_BINARY_DIR}/out_rtkrcv_rt.pos
        ""
        ${CMAKE_BINARY_DIR}/out_rtkrcv_rt.stat
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(rtkrcv_rt PROPERTIES
    FIXTURES_REQUIRED regression_data
    FIXTURES_SETUP    rtkrcv_rt_out
    TIMEOUT           300
    LABELS            "regression;realtime"
)

# ── mrtk post twin of rtkrcv_rt (#642) ────────────────────────────────────────
# Same SBF files and the same conf (conf/malib/rtkrcv.toml, ppp-kine with
# MADOCA L6E): observations and navigation converted by mrtk convert, L6E
# frames extracted by mrtk l6extract (PRN 204 by the L6 header). Its status
# file is the twin of rtkrcv_rt_sat_usage_check. The archived files of the
# MALIB data set are not used: .obs/.nav come from RTKCONV, and the .l6 is
# PRN 209, not the PRN 204 of the SBF.
set(_MALIB_TWIN ${CMAKE_BINARY_DIR}/malib_twin)
add_test(NAME malib_ppp_twin_inputs
    COMMAND bash -c "mkdir -p \"$2\" && rm -f \"$2\"/rover.* \"$2\"/mdc.* && \
        \"$1\" convert -r sbf -o \"$2/rover.obs\" -n \"$2/rover.nav\" \"$3\" >\"$2/convert.log\" 2>&1 || { tail -5 \"$2/convert.log\"; exit 1; } ; \
        \"$1\" l6extract -no-has -no-b2b -o \"$2/mdc\" \"$4\" && \
        test -s \"$2/rover.obs\" && test -s \"$2/rover.nav\" && test -s \"$2/mdc.204.l6e\"" _
        $<TARGET_FILE:mrtk> ${_MALIB_TWIN}
        ${_TESTDATA}/MALIB_OSS_data_obsnav_240822-1100.sbf
        ${_TESTDATA}/MALIB_OSS_data_l6e_240822-1100.sbf
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(malib_ppp_twin_inputs PROPERTIES
    FIXTURES_REQUIRED regression_data
    FIXTURES_SETUP    malib_ppp_twin_inputs
    TIMEOUT           120
    LABELS            "regression;ppp"
)
add_test(NAME malib_ppp_twin
    COMMAND $<TARGET_FILE:mrtk> post -k ${CMAKE_SOURCE_DIR}/conf/malib/rtkrcv.toml
        -y 2
        -o ${CMAKE_BINARY_DIR}/out_malib_ppp_twin.pos
        ${_MALIB_TWIN}/rover.obs
        ${_MALIB_TWIN}/rover.nav
        ${_MALIB_TWIN}/mdc.204.l6e
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(malib_ppp_twin PROPERTIES
    FIXTURES_REQUIRED "regression_data;malib_ppp_twin_inputs"
    FIXTURES_SETUP    malib_ppp_twin_out
    TIMEOUT           120
    LABELS            "regression;ppp"
)

# ── PPP-AR gates of the MALIB data set (#656) ─────────────────────────────────
# Until #656 neither run fixed an ambiguity and nothing looked at it. The
# references are solutions of the upstream MALIB binaries (per-frequency ILS,
# bin/*.conf); MRTKLIB runs the MADOCALIB wide-lane / narrow-lane engine, so
# this is parity between two engines, not accuracy: the data set has no
# surveyed coordinate. The first 600 epochs (convergence) are skipped.
#
# Post twin vs upstream rnx2rtkp (.pp.pos). Measured 2026-12-02: 3D RMS
# 9.8 cm (E 5.0 / N 1.0 / U 8.3), Q=1 84.1 % vs 94.7 % (-10.6 points; first fix
# 11:11:17 vs 11:12:44, then two float spans of ~5 min and ~1 min).
add_test(NAME malib_ppp_twin_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS}
        ${_REFDATA}/MALIB_OSS_data_obsnav_240822-1100.pp.pos
        ${CMAKE_BINARY_DIR}/out_malib_ppp_twin.pos
        --skip-epochs 600 --fix-q 1 --max-fix-drop 15 --tolerance 0.15
)
set_tests_properties(malib_ppp_twin_check PROPERTIES
    FIXTURES_REQUIRED malib_ppp_twin_out
    LABELS            "regression;ppp"
)
# Replay vs post twin (same conf, same SBF files). Measured 2026-12-02 on an
# 8-core Mac, three replays identical: 3D RMS 3.2 cm, Q=1 82.5 % vs 83.7 %
# (-1.2 points). Both checks give the same figures with Accelerate and with
# the embedded LU solver (the CI build). --max-missing 150 (5 % of the 3046
# compared epochs, measured 0): a replay loses epochs on a loaded host, and a
# missing epoch counts as not fixed, so more would fail the fix-rate gate too.
add_test(NAME rtkrcv_rt_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS}
        ${CMAKE_BINARY_DIR}/out_malib_ppp_twin.pos
        ${CMAKE_BINARY_DIR}/out_rtkrcv_rt.pos
        --skip-epochs 600 --fix-q 1 --max-fix-drop 5 --tolerance 0.06 --max-missing 150
)
set_tests_properties(rtkrcv_rt_check PROPERTIES
    FIXTURES_REQUIRED "rtkrcv_rt_out;malib_ppp_twin_out"
    LABELS            "regression;realtime"
)

# ═══════════════════════════════════════════════════════════════════════════════
# MADOCALIB regression tests
# ═══════════════════════════════════════════════════════════════════════════════
# Data: MIZU station, 2025/04/01 Session A (00:00-00:59)
# Source: upstream/madocalib/sample_data
# Test data archive: tests/data/madocalib/madocalib_testdata.tar.gz
#
# Tests:
#   madocalib_ppp         PPP (sample.conf)           L6E mdc-004
#   madocalib_pppar       PPP-AR (sample_pppar.conf)  L6E mdc-004
#   madocalib_pppar_003   PPP-AR (sample_pppar.conf)  L6E mdc-003
#   madocalib_pppar_ion   PPP-AR+iono (sample_pppar_iono.conf) L6E+L6D mdc-004
#   madocalib_cssr2ssr    CSSR→SSR conversion (cssr2ssr, not yet ported)
set(_MDLDATA  ${CMAKE_SOURCE_DIR}/tests/data/madocalib)

# ── Fixture: extract / clean madocalib test data archive ─────────────────────
add_test(NAME madocalib_setup
    COMMAND bash -c "tar xzf ${_MDLDATA}/madocalib_testdata.tar.gz -C ${_MDLDATA}"
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(madocalib_setup PROPERTIES
    FIXTURES_SETUP  madocalib_data
    TIMEOUT         30
    LABELS          "regression;madocalib"
)

add_test(NAME madocalib_cleanup
    COMMAND bash -c "rm -f \
        ${_MDLDATA}/MIZU00JPN_R_20250910000_01D_30S_MO.obs \
        ${_MDLDATA}/BRDM00DLR_S_20250910000_01D_MN.rnx \
        ${_MDLDATA}/2025091A.204.l6 \
        ${_MDLDATA}/2025091A.206.l6 \
        ${_MDLDATA}/2025091A.204.mdc003.l6 \
        ${_MDLDATA}/2025091A.206.mdc003.l6 \
        ${_MDLDATA}/2025091A.200.l6 \
        ${_MDLDATA}/2025091A.201.l6 \
        ${_MDLDATA}/igs20.atx"
)
set_tests_properties(madocalib_cleanup PROPERTIES
    FIXTURES_CLEANUP madocalib_data
    LABELS           "regression;madocalib"
)

# ── rnx2rtkp MADOCA-PPP regression ──────────────────────────────────────────
add_test(NAME madocalib_ppp
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/madocalib/rnx2rtkp.toml
        -ts 2025/04/01 0:00:00 -te 2025/04/01 0:59:30 -ti 30
        -o ${CMAKE_BINARY_DIR}/out_madocalib_ppp.pos
        ${_MDLDATA}/MIZU00JPN_R_20250910000_01D_30S_MO.obs
        ${_MDLDATA}/BRDM00DLR_S_20250910000_01D_MN.rnx
        ${_MDLDATA}/2025091A.204.l6
        ${_MDLDATA}/2025091A.206.l6
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(madocalib_ppp PROPERTIES
    FIXTURES_REQUIRED madocalib_data
    TIMEOUT           180
    LABELS            "regression;madocalib;ppp"
)

add_test(NAME madocalib_ppp_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS}
        ${_MDLDATA}/madocalib_MIZU_20250401-0000.pp.pos
        ${CMAKE_BINARY_DIR}/out_madocalib_ppp.pos
        --tolerance 0.005
)
set_tests_properties(madocalib_ppp_check PROPERTIES
    DEPENDS           madocalib_ppp
    FIXTURES_REQUIRED madocalib_data
    LABELS            "regression;madocalib;ppp"
)

# Slip threshold 0 turns the geometry-free test off (#679). It flagged a slip at
# nearly every epoch instead. 3D RMS against the reference: 0.91 m before, 0.07 m
# after (the test also changes the convergence, so it is not zero).
add_test(NAME madocalib_ppp_slip0
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/madocalib/rnx2rtkp.toml
        -k ${CMAKE_SOURCE_DIR}/tests/data/slip_threshold_zero.toml
        -ts 2025/04/01 0:00:00 -te 2025/04/01 0:59:30 -ti 30
        -o ${CMAKE_BINARY_DIR}/out_madocalib_ppp_slip0.pos
        ${_MDLDATA}/MIZU00JPN_R_20250910000_01D_30S_MO.obs
        ${_MDLDATA}/BRDM00DLR_S_20250910000_01D_MN.rnx
        ${_MDLDATA}/2025091A.204.l6
        ${_MDLDATA}/2025091A.206.l6
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(madocalib_ppp_slip0 PROPERTIES
    FIXTURES_REQUIRED madocalib_data
    FIXTURES_SETUP    madocalib_ppp_slip0_out
    TIMEOUT           180
    LABELS            "regression;madocalib;ppp"
)
add_test(NAME madocalib_ppp_slip0_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS}
        ${_MDLDATA}/madocalib_MIZU_20250401-0000.pp.pos
        ${CMAKE_BINARY_DIR}/out_madocalib_ppp_slip0.pos
        --tolerance 0.20
)
set_tests_properties(madocalib_ppp_slip0_check PROPERTIES
    FIXTURES_REQUIRED madocalib_ppp_slip0_out
    LABELS            "regression;madocalib;ppp"
)

# ── rnx2rtkp MADOCA PPP-AR regression (mdc-004) ─────────────────────────────
add_test(NAME madocalib_pppar
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/madocalib/rnx2rtkp_pppar.toml
        -ts 2025/04/01 0:00:00 -te 2025/04/01 0:59:30 -ti 30
        -o ${CMAKE_BINARY_DIR}/out_madocalib_pppar.pos
        ${_MDLDATA}/MIZU00JPN_R_20250910000_01D_30S_MO.obs
        ${_MDLDATA}/BRDM00DLR_S_20250910000_01D_MN.rnx
        ${_MDLDATA}/2025091A.204.l6
        ${_MDLDATA}/2025091A.206.l6
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(madocalib_pppar PROPERTIES
    FIXTURES_REQUIRED madocalib_data
    TIMEOUT           180
    LABELS            "regression;madocalib;pppar"
)

# Upstream-parity tolerances are the same in every build (#302). The references
# come from upstream's internal-LU build; MRTKLIB's matrix backend (internal LU,
# Accelerate, OpenBLAS) shifts results at ULP level, which flips PPP-AR fix
# decisions at marginal epochs of this dataset (one flip is 17-24 cm). Measured
# worst case across the three backends: pppar 1.56 cm, pppar_ion 3.40 cm;
# tolerance = ~1.3x that, rounded up. Accuracy is gated by the *_abs_check tests.
set(_PPPAR_TOL     0.020)
set(_PPPAR_ION_TOL 0.050)
# PPP-AR integer-fix rate (Q=1 only), one-sided: fixing more often than
# upstream passes. Measured worst drop across backends: -3.39 % (4 of 118
# epochs, pppar_ion); 5 % allows 5 epochs.
set(_PPPAR_FIX_DROP 5.0)

add_test(NAME madocalib_pppar_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS}
        ${_MDLDATA}/madocalib_MIZU_20250401-0000.pppar.pos
        ${CMAKE_BINARY_DIR}/out_madocalib_pppar.pos
        --tolerance ${_PPPAR_TOL}
        --fix-q 1 --max-fix-drop ${_PPPAR_FIX_DROP}
)
set_tests_properties(madocalib_pppar_check PROPERTIES
    DEPENDS           madocalib_pppar
    FIXTURES_REQUIRED madocalib_data
    LABELS            "regression;madocalib;pppar"
)

# ── rnx2rtkp MADOCA PPP-AR regression (mdc-003) ─────────────────────────────
add_test(NAME madocalib_pppar_003
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/madocalib/rnx2rtkp_pppar.toml
        -ts 2025/04/01 0:00:00 -te 2025/04/01 0:59:30 -ti 30
        -o ${CMAKE_BINARY_DIR}/out_madocalib_pppar_003.pos
        ${_MDLDATA}/MIZU00JPN_R_20250910000_01D_30S_MO.obs
        ${_MDLDATA}/BRDM00DLR_S_20250910000_01D_MN.rnx
        ${_MDLDATA}/2025091A.204.mdc003.l6
        ${_MDLDATA}/2025091A.206.mdc003.l6
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(madocalib_pppar_003 PROPERTIES
    FIXTURES_REQUIRED madocalib_data
    TIMEOUT           180
    LABELS            "regression;madocalib;pppar"
)

add_test(NAME madocalib_pppar_003_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS}
        ${_MDLDATA}/madocalib_MIZU_20250401-0000.pppar_003.pos
        ${CMAKE_BINARY_DIR}/out_madocalib_pppar_003.pos
        --tolerance 0.005
        --fix-q 1 --max-fix-drop ${_PPPAR_FIX_DROP}
)
set_tests_properties(madocalib_pppar_003_check PROPERTIES
    DEPENDS           madocalib_pppar_003
    FIXTURES_REQUIRED madocalib_data
    LABELS            "regression;madocalib;pppar"
)

# ── rnx2rtkp MADOCA PPP-AR + ionosphere regression ──────────────────────────
# Uses L6E (.204/.206) + L6D (.200/.201) for ionospheric correction
add_test(NAME madocalib_pppar_ion
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/madocalib/rnx2rtkp_pppar_iono.toml
        -ts 2025/04/01 0:00:00 -te 2025/04/01 0:59:30 -ti 30
        -o ${CMAKE_BINARY_DIR}/out_madocalib_pppar_ion.pos
        ${_MDLDATA}/MIZU00JPN_R_20250910000_01D_30S_MO.obs
        ${_MDLDATA}/BRDM00DLR_S_20250910000_01D_MN.rnx
        ${_MDLDATA}/2025091A.204.l6
        ${_MDLDATA}/2025091A.206.l6
        ${_MDLDATA}/2025091A.200.l6
        ${_MDLDATA}/2025091A.201.l6
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(madocalib_pppar_ion PROPERTIES
    FIXTURES_REQUIRED madocalib_data
    TIMEOUT           180
    LABELS            "regression;madocalib;pppar"
)

# The same run with the ionosphere files as generically named .l6d inputs
# given as time-keyword paths: mrtk post must expand the template at the
# session start to classify them by content (they are MADOCA iono), and the
# solution must match the legacy *.200/201.l6 run (Greptile on PR #397).
# Checked directly (no "L6D file ignored" warning), by epoch set (same solution
# epochs: compare_pos.py only compares shared epochs), and by solution, within
# the pppar_ion tolerance rather than byte for byte: Accelerate varies run to run
# (up to 0.08 cm 3D RMS over 6 runs, #404), while ignoring the iono files moves
# the solution by 33 cm 3D RMS.
add_test(NAME madocalib_pppar_ion_l6d_template
    COMMAND bash -c "d=\"$1/l6d_template\" && rm -rf \"$d\" && mkdir -p \"$d\" && \
        cp \"$2/2025091A.200.l6\" \"$d/ionoA_2025091.l6d\" && \
        cp \"$2/2025091A.201.l6\" \"$d/ionoB_2025091.l6d\" && \
        \"$0\" post -k conf/madocalib/rnx2rtkp_pppar_iono.toml \
            -ts 2025/04/01 0:00:00 -te 2025/04/01 0:59:30 -ti 30 -o \"$d/out.pos\" \
            \"$2/MIZU00JPN_R_20250910000_01D_30S_MO.obs\" \"$2/BRDM00DLR_S_20250910000_01D_MN.rnx\" \
            \"$2/2025091A.204.l6\" \"$2/2025091A.206.l6\" \
            \"$d/ionoA_%Y%n.l6d\" \"$d/ionoB_%Y%n.l6d\" 2>\"$d/stderr.log\" && \
        ! grep -q 'L6D file ignored' \"$d/stderr.log\" && \
        diff <(grep -v '^%' \"$1/out_madocalib_pppar_ion.pos\" | cut -c1-23) \
             <(grep -v '^%' \"$d/out.pos\" | cut -c1-23) >/dev/null && \
        \"$3\" \"$4\" \"$1/out_madocalib_pppar_ion.pos\" \"$d/out.pos\" \
            --tolerance ${_PPPAR_ION_TOL} --fix-q 1 --max-fix-drop ${_PPPAR_FIX_DROP}"
        $<TARGET_FILE:mrtk> ${CMAKE_BINARY_DIR} ${_MDLDATA} ${Python3_EXECUTABLE} ${_COMPARE_POS}
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(madocalib_pppar_ion_l6d_template PROPERTIES
    DEPENDS           madocalib_pppar_ion
    FIXTURES_REQUIRED madocalib_data
    TIMEOUT           180
    LABELS            "regression;madocalib;pppar"
)

add_test(NAME madocalib_pppar_ion_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS}
        ${_MDLDATA}/madocalib_MIZU_20250401-0000.pppar_ion.pos
        ${CMAKE_BINARY_DIR}/out_madocalib_pppar_ion.pos
        --tolerance ${_PPPAR_ION_TOL}
        --fix-q 1 --max-fix-drop ${_PPPAR_FIX_DROP}
)
set_tests_properties(madocalib_pppar_ion_check PROPERTIES
    DEPENDS           madocalib_pppar_ion
    FIXTURES_REQUIRED madocalib_data
    LABELS            "regression;madocalib;pppar"
)

# ── Absolute accuracy checks: MADOCA-PPP vs SINEX MIZU true coordinate ─────────
# Upstream-parity checks above confirm the port; these measure accuracy, which
# stays meaningful when MRTKLIB diverges from (or improves on) upstream (#302).
# Reference: IGS weekly SINEX, GPS week 2360 (2025/03/30-04/05), which contains
#   the 2025/04/01 data epoch, so no velocity propagation is needed. MIZU-only
#   extract of IGS0OPSSNX_20250890000_07D_07D_SOL.SNX.gz.
# Evaluation: 2D horizontal 1σ and 95th percentile after the first 60 epochs
#   (30 min convergence). PPP vertical is troposphere-limited, so 2D is used.
# Tolerance: ~2x the worst 2D 95th percentile measured across internal LU /
#   Accelerate / OpenBLAS builds, rounded up to the cm:
#     ppp 24.4 cm, pppar 2.66 cm, pppar_003 3.65 cm, pppar_ion 2.75 cm.
set(_SINEX_MIZU ${_MDLDATA}/IGS0OPSSNX_20250890000_07D_07D_SOL_MIZU.snx)
add_test(NAME madocalib_ppp_abs_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS_ABS}
        --sinex ${_SINEX_MIZU}
        --station MIZU
        --tolerance 0.50
        --skip-epochs 60
        --use-2d
        ${CMAKE_BINARY_DIR}/out_madocalib_ppp.pos
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(madocalib_ppp_abs_check PROPERTIES
    DEPENDS           madocalib_ppp
    FIXTURES_REQUIRED madocalib_data
    LABELS            "absolute;madocalib;ppp"
)

add_test(NAME madocalib_pppar_abs_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS_ABS}
        --sinex ${_SINEX_MIZU}
        --station MIZU
        --tolerance 0.06
        --skip-epochs 60
        --use-2d
        ${CMAKE_BINARY_DIR}/out_madocalib_pppar.pos
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(madocalib_pppar_abs_check PROPERTIES
    DEPENDS           madocalib_pppar
    FIXTURES_REQUIRED madocalib_data
    LABELS            "absolute;madocalib;pppar"
)

add_test(NAME madocalib_pppar_003_abs_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS_ABS}
        --sinex ${_SINEX_MIZU}
        --station MIZU
        --tolerance 0.08
        --skip-epochs 60
        --use-2d
        ${CMAKE_BINARY_DIR}/out_madocalib_pppar_003.pos
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(madocalib_pppar_003_abs_check PROPERTIES
    DEPENDS           madocalib_pppar_003
    FIXTURES_REQUIRED madocalib_data
    LABELS            "absolute;madocalib;pppar"
)

add_test(NAME madocalib_pppar_ion_abs_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS_ABS}
        --sinex ${_SINEX_MIZU}
        --station MIZU
        --tolerance 0.06
        --skip-epochs 60
        --use-2d
        ${CMAKE_BINARY_DIR}/out_madocalib_pppar_ion.pos
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(madocalib_pppar_ion_abs_check PROPERTIES
    DEPENDS           madocalib_pppar_ion
    FIXTURES_REQUIRED madocalib_data
    LABELS            "absolute;madocalib;pppar"
)

# ── MADOCA-PPP IS-QZSS-MDC-005 (MADOCALIB 2.2 sample, #401) ───────────────────
# Data: MIZU, 2026/03/28 Session A, L6E PRN 207 (MDC-005; GNSS ID 3 carries
#       C09/C10) with upstream's *_BDSTEST RINEX (BeiDou PRN reassignment).
# Dataset: madocalib_mdc005-v1 (release asset of h-shiono/mrtklib-data, #386).
# References: upstream 2.2 rnx2rtkp, internal LU, sample.conf / sample_pppar.conf
#   (tests/data/madocalib_mdc005/generate_reference_mdc005.sh). The internal-LU
#   MRTKLIB build reproduces both bit-identically.
set(_MDC5DATA ${CMAKE_SOURCE_DIR}/tests/data/madocalib_mdc005)
set(_MDC5_IN
    ${_MDC5DATA}/MIZU00JPN_R_20260870000_01H_30S_MO_BDSTEST.rnx
    ${_MDC5DATA}/BRDC00IGS_R_20260870000_01D_MN_BDSTEST.rnx
    ${_MDC5DATA}/2026087A.207.l6)
set(_SINEX_MIZU_2411 ${_MDC5DATA}/IGS0OPSSNX_20260810000_07D_07D_SOL_MIZU.snx)

mrtk_dataset_setup_test(madocalib_mdc005_setup madocalib_mdc005-v1 ${_MDC5DATA})
set_tests_properties(madocalib_mdc005_setup PROPERTIES
    FIXTURES_SETUP  madocalib_mdc005_data
    LABELS          "regression;madocalib"
)
add_test(NAME madocalib_mdc005_cleanup
    COMMAND bash -c "rm -f \
        ${_MDC5DATA}/MIZU00JPN_R_20260870000_01H_30S_MO_BDSTEST.rnx \
        ${_MDC5DATA}/BRDC00IGS_R_20260870000_01D_MN_BDSTEST.rnx \
        ${_MDC5DATA}/2026087A.207.l6 \
        ${_MDC5DATA}/igs20_2290_MIZU.atx"
)
set_tests_properties(madocalib_mdc005_cleanup PROPERTIES
    FIXTURES_CLEANUP madocalib_mdc005_data
    LABELS           "regression;madocalib"
)

# Upstream parity. The references come from upstream 2.2 built on macOS (Apple
# clang). Built on Linux (gcc/glibc), upstream itself differs from them, and
# MRTKLIB on Linux is bit-identical to that Linux upstream: the difference is
# the platform, not the port. PPP float is still converging (sigma 1-3 m), so
# last-bit differences grow to 3D RMS 12.07 cm on Linux (<0.2 mm across macOS
# backends); tolerance ~1.3x. PPP-AR: the internal-LU macOS build matches
# upstream exactly; OpenBLAS / Accelerate flip AR decisions at a few marginal
# epochs (3D RMS 5.74 / 6.54 cm, fix rate +1.7 / +2.5 %, same mechanism as
# #302), Linux 7.35 cm; tolerance ~1.3x the macOS worst. Accuracy is gated by
# the *_abs_check tests below.
set(_MDC5_PPP_TOL 0.16)
set(_MDC5_PPPAR_TOL 0.090)
foreach(_case ppp pppar)
    if(_case STREQUAL "ppp")
        set(_conf rnx2rtkp_mdc005.toml)
        set(_ref  pp)
        set(_tol  ${_MDC5_PPP_TOL})
    else()
        set(_conf rnx2rtkp_pppar_mdc005.toml)
        set(_ref  pppar)
        set(_tol  ${_MDC5_PPPAR_TOL})
    endif()
    add_test(NAME madocalib_mdc005_${_case}
        COMMAND $<TARGET_FILE:mrtk> post
            -k ${CMAKE_SOURCE_DIR}/conf/madocalib/${_conf}
            -ts 2026/03/28 0:00:00 -te 2026/03/28 0:59:30 -ti 30
            -o ${CMAKE_BINARY_DIR}/out_madocalib_mdc005_${_case}.pos
            ${_MDC5_IN}
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    )
    set_tests_properties(madocalib_mdc005_${_case} PROPERTIES
        FIXTURES_REQUIRED madocalib_mdc005_data
        TIMEOUT           180
        LABELS            "regression;madocalib;${_case}"
    )
    add_test(NAME madocalib_mdc005_${_case}_check
        COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS}
            ${_MDC5DATA}/madocalib_MIZU_20260328-0000.${_ref}.pos
            ${CMAKE_BINARY_DIR}/out_madocalib_mdc005_${_case}.pos
            --tolerance ${_tol}
            --fix-q 1 --max-fix-drop ${_PPPAR_FIX_DROP}
            --max-missing 0
    )
    set_tests_properties(madocalib_mdc005_${_case}_check PROPERTIES
        DEPENDS           madocalib_mdc005_${_case}
        FIXTURES_REQUIRED madocalib_mdc005_data
        LABELS            "regression;madocalib;${_case}"
    )
endforeach()

# Absolute accuracy vs IGS weekly SINEX, GPS week 2411 (2026/03/22-03/28,
# contains the data epoch; MIZU-only extract). 2D 95th percentile after 60
# epochs, measured on macOS internal LU / OpenBLAS / Accelerate: ppp 7.10 cm,
# pppar 1.39 cm (Linux internal LU: 6.00 / 1.38 cm); tolerance ~2x, rounded up
# to the cm.
foreach(_case ppp pppar)
    if(_case STREQUAL "ppp")
        set(_tol 0.15)
    else()
        set(_tol 0.03)
    endif()
    add_test(NAME madocalib_mdc005_${_case}_abs_check
        COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS_ABS}
            --sinex ${_SINEX_MIZU_2411}
            --station MIZU
            --tolerance ${_tol}
            --skip-epochs 60
            --use-2d
            ${CMAKE_BINARY_DIR}/out_madocalib_mdc005_${_case}.pos
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    )
    set_tests_properties(madocalib_mdc005_${_case}_abs_check PROPERTIES
        DEPENDS           madocalib_mdc005_${_case}
        FIXTURES_REQUIRED madocalib_mdc005_data
        LABELS            "absolute;madocalib;${_case}"
    )
endforeach()

# ── cssr2ssr regression (not yet ported) ─────────────────────────────────────
# TODO: cssr2ssr binary is not yet integrated into MRTKLIB.
#       When ported, add:
#   add_test(NAME madocalib_cssr2ssr
#       COMMAND $<TARGET_FILE:cssr2ssr>
#           ${_MDLDATA}/2025091A.204.l6
#           -o ${CMAKE_BINARY_DIR}/out_cssr2ssr.rtcm3
#           -td 2025/04/01 -d
#       WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
#   )

# ═══════════════════════════════════════════════════════════════════════════════
# CLASLIB PPP-RTK regression tests
# ═══════════════════════════════════════════════════════════════════════════════
# Data: 0627 station, 2019/08/27 Session Q (16:00-17:00) and 2019/12/15
# Source: upstream/claslib/data
# Test data archive: tests/data/claslib/claslib_testdata.tar.gz
#
# Tests (8/8 upstream claslib coverage):
#   claslib_ppp_rtk         PPP-RTK with L6 (RINEX obs, 2019/239)
#   claslib_ppp_rtk_30s     Same at 30 s, fixed-epoch gate (#617)
#   claslib_ppp_rtk_bnx     PPP-RTK with L6 (BINEX obs, 2019/239)
#   claslib_ppp_rtk_2ch     PPP-RTK with 2-channel L6 (2025/157)
#   claslib_ppp_rtk_2ch_merge_diff_check
#                           Sensitivity guard: 2ch merge output must differ from
#                           ch1-only output (catches a dead/no-op merge, #303 A-4)
#   claslib_ppp_rtk_l6mrg_1file
#                           PPP-RTK with l6_merge but only one L6 file (2025/157)
#   claslib_ppp_rtk_st12    PPP-RTK with SubType 12 (BINEX obs, 2019/349)
#   claslib_ppp_rtk_l1cl5   PPP-RTK with L1C+L5 frequency (2025/022)
#   claslib_ppp_rtk_l1cl5_iono_ssr
#                           Same data with SSR iono compensation: the dual-L1
#                           QZS satellite must stay in the solution (#345)
#   claslib_vrs_rtk         VRS-RTK (2019/239)
#   claslib_vrs_rtk_qzs_l1l5
#                           VRS-RTK with qzs_frequency = "l1+l5" (2019/239, #346)
#   claslib_vrs_rtk_l1l2l5  VRS-RTK with gps/qzs_frequency = "l1+l2+l5" (#534)
#   claslib_vrs_rtk_gps_l1l5
#                           VRS-RTK with gps_frequency = "l1+l5" (#534)
#   claslib_ssr2obs_l1cl5 / _l1ca
#                           ssr2obs on 2025/022: one QZS L1 signal, all signals (#349)
#   claslib_vrs_rtk_l1cl5   VRS-RTK with QZS L1C + L5 on ssr2obs output (#349)
#   claslib_vrs_rtk_st12    VRS-RTK with SubType 12 (2019/349)
#   claslib_vrs_rtk_2ch     VRS-RTK with 2-channel (2025/157)
#   rtkrcv_rt_clas_tag_sync_check
#                           Replay tags release L6 in step with the BINEX obs (#515)
#   rtkrcv_rt_clas          Real-time CLAS PPP-RTK (BINEX+L6, rtkrcv file replay)
#   rtkrcv_rt_clas_2chReal-time CLAS PPP-RTK dual-channel L6, single-channel
#                           engine (l6_merge pinned to 0; rtkrcv file replay)
#   rtkrcv_rt_clas_2ch_merge
#                           Same replay with the shipped l6_merge = 1 default (#309)
#   rtkrcv_rt_clas_2ch_merge_nsat_check
#                           Sensitivity guard: the merged run must track more
#                           satellites per fixed epoch than the single-channel run
#   rtkrcv_rt_clas_sf1gap   Real-time CLAS PPP-RTK with subframe 1 of every 300 s
#                           frame removed: recovery after the loss (#406)
#   rtkrcv_rt_clas_rtcm3    rtkrcv_rt_clas with the rover converted to RTCM3:
#                           CLAS paths on the RTCM3 rover clock (#365)
#   rtkrcv_rt_dgs_clas      Real-time CLAS PPP-RTK with the L6 frames in the DGS
#                           format (DATAGNSS MA-10P): format = "dgs" wiring (#570)
#   claslib_ppp_rtk_ma10p   Post-processing on the same MA-10P data (L1 + L5,
#                           l6extract -r dgs, convert -r rtcm3): one slot layout
#                           for mrtk run and mrtk post (#535, #585)
#   rtkrcv_rt_empty_epoch   Rover epochs with no observations are not positioned
#                           or written under a stale time (#382)
set(_CLSDATA  ${CMAKE_SOURCE_DIR}/tests/data/claslib)
set(_CLSRTREFDATA ${CMAKE_BINARY_DIR}/tests/data/claslib)
set(_COMPARE_NMEA ${CMAKE_SOURCE_DIR}/scripts/tests/compare_nmea.py)
# The comparator itself: synthetic solutions that are off, lose fix or lose
# epochs must fail, in the normal and in the --expect-min-rms mode (#671).
add_test(NAME compare_nmea_selftest COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA} --selftest)
set_tests_properties(compare_nmea_selftest PROPERTIES LABELS "utest")
# GSI F5 daily-coordinate truth for station 0627 (TSUKUBA3), used by the
# *_abs_check tests.  2019 = F3/ITRF2005, 2025 = F5/ITRF2014 (set as _F5_0627
# further down).  All CLAS PPP-RTK/VRS datasets are this station, so each has a
# geodetic-accuracy guard, not only consistency against upstream claslib output.
set(_F5_0627_2019 ${_CLSDATA}/960627.19.pos)

# ── Fixture: extract / clean claslib test data archive ────────────────────────
# The L6 replay tags in the archive time the frames from the file name and
# lag the BINEX observations by 18-20 s (#515); they are rebuilt here from the
# ST1 epochs in the L6 content, on the BINEX tag's timeline.
set(_GEN_L6_TAG "\"${Python3_EXECUTABLE}\" \"${CMAKE_SOURCE_DIR}/scripts/tools/gen_l6_tag.py\"")
add_test(NAME claslib_setup
    COMMAND bash -c "tar xzf \"${_CLSDATA}/claslib_testdata.tar.gz\" \
        --exclude=ref_L6_2CH_RT.nmea --exclude=rtkrcv_clas_ref.nmea -C \"${_CLSDATA}\" && \
        mkdir -p \"${_CLSRTREFDATA}\" && \
        tar xzf \"${_CLSDATA}/claslib_testdata.tar.gz\" -C \"${_CLSRTREFDATA}\" \
        ref_L6_2CH_RT.nmea rtkrcv_clas_ref.nmea && \
        ${_GEN_L6_TAG} \"${_CLSDATA}/2019239Q.l6\" --sync-tag \"${_CLSDATA}/0627239Q.bnx.tag\" && \
        ${_GEN_L6_TAG} \"${_CLSDATA}/2025157U_ch1.l6\" --sync-tag \"${_CLSDATA}/0627157U.bnx.tag\" && \
        ${_GEN_L6_TAG} \"${_CLSDATA}/2025157U_ch2.l6\" --sync-tag \"${_CLSDATA}/0627157U.bnx.tag\""
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_setup PROPERTIES
    FIXTURES_SETUP  claslib_data
    TIMEOUT         60
    LABELS          "regression;claslib"
)

add_test(NAME claslib_cleanup
    COMMAND bash -c "rm -f \
        ${_CLSDATA}/0627239Q.obs \
        ${_CLSDATA}/0627239Q.bnx \
        ${_CLSDATA}/0627349AB.bnx \
        ${_CLSDATA}/0627157U.bnx \
        ${_CLSDATA}/0627022Q.bnx \
        ${_CLSDATA}/sept_2019239.nav \
        ${_CLSDATA}/sept_2019349.nav \
        ${_CLSDATA}/0627157U.nav \
        ${_CLSDATA}/2019239Q.l6 \
        ${_CLSDATA}/2019349B.l6 \
        ${_CLSDATA}/2025157U_ch1.l6 \
        ${_CLSDATA}/2025157U_ch2.l6 \
        ${_CLSDATA}/2025022Q.l6 \
        ${_CLSDATA}/clas_grid.def \
        ${_CLSDATA}/clas_grid.blq \
        ${_CLSDATA}/igu00p01.erp \
        ${_CLSDATA}/igs14_L5copy.atx \
        ${_CLSDATA}/isb.tbl \
        ${_CLSDATA}/l2csft.tbl \
        ${_CLSDATA}/vrs2019239Q.obs \
        ${_CLSDATA}/vrs2019349B.obs \
        ${_CLSDATA}/2025157U_ch1.obs \
        ${_CLSDATA}/2025157U_ch2.obs \
        ${_CLSDATA}/0627239Q.bnx.tag \
        ${_CLSDATA}/2019239Q.l6.tag \
        ${_CLSDATA}/0627157U.bnx.tag \
        ${_CLSDATA}/2025157U_ch1.l6.tag \
        ${_CLSDATA}/2025157U_ch2.l6.tag \
        \"${_CLSRTREFDATA}/rtkrcv_clas_ref.nmea\" \
        \"${_CLSRTREFDATA}/ref_L6_2CH_RT.nmea\""
)
set_tests_properties(claslib_cleanup PROPERTIES
    FIXTURES_CLEANUP claslib_data
    LABELS           "regression;claslib"
)

# ── CLAS L6 null messages are dropped (#344) ─────────────────────────────────
# No capture contains a null message: synthetic null frames are inserted into
# the real 2019 (1 ch) and 2025 (ch1) L6 files at every subframe position, and
# mrtk dump must decode them byte-identically to the clean file. The script
# clears its work directory on every run, so each case gets its own (#524).
foreach(_l6 2019239Q:sept_2019239 2025157U_ch1:0627157U)
    string(REPLACE ":" ";" _l6 ${_l6})
    list(GET _l6 0 _l6file)
    list(GET _l6 1 _l6nav)
    add_test(NAME claslib_l6_null_drop_${_l6file}
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_l6_null_drop.py
            $<TARGET_FILE:mrtk> ${_CLSDATA}/${_l6file}.l6 ${_CLSDATA}/${_l6nav}.nav
            ${CMAKE_BINARY_DIR}/claslib_l6_null_drop/${_l6file}
    )
    set_tests_properties(claslib_l6_null_drop_${_l6file} PROPERTIES
        FIXTURES_REQUIRED claslib_data
        TIMEOUT           60
        LABELS            "regression;claslib"
    )
endforeach()

# ── rnx2rtkp CLAS PPP-RTK regression (L6, RINEX obs) ─────────────────────────
# Data: 2019/08/27 16:00-17:00, 0627239Q.obs + sept_2019239.nav + 2019239Q.l6
# Reference: ref_L6.nmea (upstream claslib output)
add_test(NAME claslib_ppp_rtk
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp.toml
        -ts 2019/08/27 16:00:00 -te 2019/08/27 16:59:59 -ti 1 -y 2
        -o ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk.nmea
        ${_CLSDATA}/0627239Q.obs
        ${_CLSDATA}/sept_2019239.nav
        ${_CLSDATA}/2019239Q.l6
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ppp_rtk PROPERTIES
    FIXTURES_REQUIRED claslib_data
    FIXTURES_SETUP    claslib_ppp_rtk_out
    TIMEOUT           300
    LABELS            "regression;claslib;ppp-rtk"
)

add_test(NAME claslib_ppp_rtk_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA}
        ${_CLSDATA}/ref_L6.nmea
        ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk.nmea
        --tolerance 0.10
)
set_tests_properties(claslib_ppp_rtk_check PROPERTIES
    DEPENDS           claslib_ppp_rtk
    FIXTURES_REQUIRED claslib_data
    LABELS            "regression;claslib;ppp-rtk"
)

# Absolute accuracy vs GSI F5 (TSUKUBA3, 2019/08/27). The check above only
# guards consistency with upstream claslib; this guards geodetic truth.
# Measured 2D 95% = 4.3 cm; tolerance 0.09 m = measured + ~4 cm cross-platform
# (LAPACK-vs-LU) headroom, tight enough to catch a real accuracy regression.
add_test(NAME claslib_ppp_rtk_abs_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA_ABS}
        --f5 ${_F5_0627_2019}
        --date 2019/08/27
        --tolerance 0.090
        ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk.nmea
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ppp_rtk_abs_check PROPERTIES
    DEPENDS           claslib_ppp_rtk
    FIXTURES_REQUIRED claslib_data
    LABELS            "absolute;claslib;ppp-rtk"
)

# Same data at 30 s (#617). With the bundled accel noise (0.2/0.1 m/s^2) the
# prior position variance reaches ~1.8e5 m^2 at 30 s, and the simple
# covariance update (I-K*H')*P in filter2_() lost positive definiteness:
# 2-59 of 119 epochs fixed depending on the BLAS backend. The Joseph form fixes
# 114 of 119 on Accelerate, OpenBLAS and the internal LU alike (gate 100).
add_test(NAME claslib_ppp_rtk_30s
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp.toml
        -ts 2019/08/27 16:00:00 -te 2019/08/27 16:59:59 -ti 30
        -o ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_30s.nmea
        ${_CLSDATA}/0627239Q.obs
        ${_CLSDATA}/sept_2019239.nav
        ${_CLSDATA}/2019239Q.l6
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ppp_rtk_30s PROPERTIES
    FIXTURES_REQUIRED claslib_data
    TIMEOUT           120
    LABELS            "regression;claslib;ppp-rtk"
)

add_test(NAME claslib_ppp_rtk_30s_check
    COMMAND ${Python3_EXECUTABLE} -c "
import sys
q=[line.split(',')[6] for line in open(sys.argv[1]) if line.startswith(('$GNGGA','$GPGGA'))]
nfix=q.count('4')
print(f'fixed epochs: {nfix} of {len(q)} (120 expected)')
assert len(q)>=115, f'{len(q)} epochs output, expected about 120'
assert nfix>=100, f'{nfix} fixed epochs at 30 s, expected >= 100 (filter2_ covariance update?)'
print('OK: PPP-RTK fixes at 30 s')
" ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_30s.nmea
)
set_tests_properties(claslib_ppp_rtk_30s_check PROPERTIES
    DEPENDS           claslib_ppp_rtk_30s
    FIXTURES_REQUIRED claslib_data
    LABELS            "regression;claslib;ppp-rtk"
)

# ── CLAS PPP-RTK 2023 dataset: .l6d input + upstream 0.9.0 parity (#351) ─────
# Data: 2023/02/13 09:00-10:00 (claslib 0.9.0 CMA sample), 0627044J.bnx +
# 2023044J.l6d + 2023044J.l6e from claslib_cma_testdata.tar.gz (#350).
# Exercises mrtk post recognition of .l6d (CLAS by frame header) and .l6e
# (ignored in CLAS mode until CMA, #353/#354). Reference: ref_L6_AUTH_noauth.nmea
# = upstream claslib 0.9.0 rnx2rtkp on the same inputs without .l6e (CMA off).
add_test(NAME claslib_cma_setup
    COMMAND bash -c "tar xzf \"${_CLSDATA}/claslib_cma_testdata.tar.gz\" -C \"${_CLSDATA}\" \
        0627044J.bnx 2023044J.l6d 2023044J.l6e"
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_cma_setup PROPERTIES
    FIXTURES_SETUP  claslib_cma_data
    TIMEOUT         60
    LABELS          "regression;claslib"
)
add_test(NAME claslib_cma_cleanup
    COMMAND bash -c "rm -f ${_CLSDATA}/0627044J.bnx ${_CLSDATA}/2023044J.l6d ${_CLSDATA}/2023044J.l6e"
)
set_tests_properties(claslib_cma_cleanup PROPERTIES
    FIXTURES_CLEANUP claslib_cma_data
    LABELS           "regression;claslib"
)

add_test(NAME claslib_ppp_rtk_2023
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp.toml
        -ts 2023/02/13 09:00:00 -te 2023/02/13 09:59:59 -ti 1
        -o ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_2023.nmea
        ${_CLSDATA}/0627044J.bnx
        ${_CLSDATA}/2023044J.l6d
        ${_CLSDATA}/2023044J.l6e
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ppp_rtk_2023 PROPERTIES
    FIXTURES_REQUIRED "claslib_data;claslib_cma_data"
    TIMEOUT           300
    LABELS            "regression;claslib;ppp-rtk"
)

add_test(NAME claslib_ppp_rtk_2023_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA}
        ${_CLSDATA}/ref_L6_AUTH_noauth.nmea
        ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_2023.nmea
        --tolerance 0.10
)
set_tests_properties(claslib_ppp_rtk_2023_check PROPERTIES
    DEPENDS           claslib_ppp_rtk_2023
    FIXTURES_REQUIRED claslib_data
    LABELS            "regression;claslib;ppp-rtk"
)

# ── CLAS PPP-RTK periodic filter reset (#264) ────────────────────────────────
# reset_interval overlay forces a full reset every 600 s over the 1 h window
# (5 resets). -x 3 writes the trace next to the output; the checker asserts the
# resets fired, each showed as a Single epoch, and the filter re-converged.
add_test(NAME claslib_ppp_rtk_regularly
    COMMAND $<TARGET_FILE:mrtk> post
        -x 3
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp.toml
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp_regularly.toml
        -ts 2019/08/27 16:00:00 -te 2019/08/27 16:59:59 -ti 1
        -o ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_regularly.nmea
        ${_CLSDATA}/0627239Q.obs
        ${_CLSDATA}/sept_2019239.nav
        ${_CLSDATA}/2019239Q.l6
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ppp_rtk_regularly PROPERTIES
    FIXTURES_REQUIRED claslib_data
    TIMEOUT           300
    LABELS            "regression;claslib;ppp-rtk"
)

add_test(NAME claslib_ppp_rtk_regularly_check
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_regularly_reset.py
        ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_regularly.nmea
        ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_regularly.nmea.trace
        --min-resets 4
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ppp_rtk_regularly_check PROPERTIES
    DEPENDS           claslib_ppp_rtk_regularly
    FIXTURES_REQUIRED claslib_data
    LABELS            "regression;claslib;ppp-rtk"
)

# alpha = "0.1%" ran as 5% (#677). The trace shows the threshold of each failed
# ratio test: 14 ambiguities need 5.93 at 0.1%, 2.48 at 5%.
add_test(NAME claslib_ppp_rtk_alpha
    COMMAND $<TARGET_FILE:mrtk> post
        -x 3
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp.toml
        -k ${_CLSDATA}/alpha_0p1.toml
        -ts 2019/08/27 16:38:00 -te 2019/08/27 16:41:59 -ti 1
        -o ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_alpha.nmea
        ${_CLSDATA}/0627239Q.obs
        ${_CLSDATA}/sept_2019239.nav
        ${_CLSDATA}/2019239Q.l6
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ppp_rtk_alpha PROPERTIES
    FIXTURES_REQUIRED claslib_data
    FIXTURES_SETUP    claslib_ppp_rtk_alpha_out
    TIMEOUT           180
    LABELS            "regression;claslib;ppp-rtk"
)
add_test(NAME claslib_ppp_rtk_alpha_check
    COMMAND grep -c "nb=14 thres=5.93"
        ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_alpha.nmea.trace
)
set_tests_properties(claslib_ppp_rtk_alpha_check PROPERTIES
    FIXTURES_REQUIRED claslib_ppp_rtk_alpha_out
    LABELS            "regression;claslib;ppp-rtk"
)

# qzs_ar = off leaves QZSS ambiguities float; the observations stay in the filter
# (#678: they were dropped, 0 valid QZSS records instead of 1348).
add_test(NAME claslib_ppp_rtk_qzs_ar_off
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp.toml
        -k ${_CLSDATA}/qzs_ar_off.toml
        -ts 2019/08/27 16:00:00 -te 2019/08/27 16:09:59 -ti 1 -y 2
        -o ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_qzs_ar_off.nmea
        ${_CLSDATA}/0627239Q.obs
        ${_CLSDATA}/sept_2019239.nav
        ${_CLSDATA}/2019239Q.l6
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ppp_rtk_qzs_ar_off PROPERTIES
    FIXTURES_REQUIRED claslib_data
    FIXTURES_SETUP    claslib_ppp_rtk_qzs_ar_off_out
    TIMEOUT           300
    LABELS            "regression;claslib;ppp-rtk"
)
add_test(NAME claslib_ppp_rtk_qzs_ar_off_check
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_vrs_qzs_freq.py
        ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_qzs_ar_off.nmea.stat --freqs 1,2 --no-fix
)
set_tests_properties(claslib_ppp_rtk_qzs_ar_off_check PROPERTIES
    FIXTURES_REQUIRED claslib_ppp_rtk_qzs_ar_off_out
    LABELS            "regression;claslib;ppp-rtk"
)

# ── rnx2rtkp CLAS PPP-RTK regression (L6, BINEX obs) ─────────────────────────
# Data: 2019/08/27 16:00-17:00, 0627239Q.bnx + sept_2019239.nav + 2019239Q.l6
# Reference: ref_L6_bnx.nmea (upstream claslib output)
add_test(NAME claslib_ppp_rtk_bnx
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp.toml
        -ts 2019/08/27 16:00:00 -te 2019/08/27 16:59:59 -ti 1
        -o ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_bnx.nmea
        ${_CLSDATA}/0627239Q.bnx
        ${_CLSDATA}/sept_2019239.nav
        ${_CLSDATA}/2019239Q.l6
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ppp_rtk_bnx PROPERTIES
    FIXTURES_REQUIRED claslib_data
    TIMEOUT           300
    LABELS            "regression;claslib;ppp-rtk"
)

add_test(NAME claslib_ppp_rtk_bnx_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA}
        ${_CLSDATA}/ref_L6_bnx.nmea
        ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_bnx.nmea
        --tolerance 0.10
)
set_tests_properties(claslib_ppp_rtk_bnx_check PROPERTIES
    DEPENDS           claslib_ppp_rtk_bnx
    FIXTURES_REQUIRED claslib_data
    LABELS            "regression;claslib;ppp-rtk"
)

# Absolute accuracy vs GSI F5 (TSUKUBA3, 2019/08/27). Measured 2D 95% = 4.2 cm;
# tolerance 0.09 m (measured + ~4 cm cross-platform headroom).
add_test(NAME claslib_ppp_rtk_bnx_abs_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA_ABS}
        --f5 ${_F5_0627_2019}
        --date 2019/08/27
        --tolerance 0.090
        ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_bnx.nmea
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ppp_rtk_bnx_abs_check PROPERTIES
    DEPENDS           claslib_ppp_rtk_bnx
    FIXTURES_REQUIRED claslib_data
    LABELS            "absolute;claslib;ppp-rtk"
)

# ── rnx2rtkp CLAS PPP-RTK single-frequency (nf=1) capability regression ───────
# Same 2019/239 dataset processed with an L1-only signal set
# (conf/claslib/rnx2rtkp_sf.toml, signals=["G1C","E1C","J1C"] -> nf=1). Locks in
# that the v0.7.4+ engine handles single-frequency CLAS PPP-RTK without any
# dedicated SF machinery (the per-satellite iono states are bounded by the
# ionosphere Gauss-Markov decay). See docs/design/sf-ppp-rtk.md.
add_test(NAME claslib_ppp_rtk_sf
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp_sf.toml
        -ts 2019/08/27 16:00:00 -te 2019/08/27 16:59:59 -ti 1
        -o ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_sf.nmea
        ${_CLSDATA}/0627239Q.bnx
        ${_CLSDATA}/sept_2019239.nav
        ${_CLSDATA}/2019239Q.l6
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ppp_rtk_sf PROPERTIES
    FIXTURES_REQUIRED claslib_data
    TIMEOUT           300
    LABELS            "regression;claslib;ppp-rtk"
)

add_test(NAME claslib_ppp_rtk_sf_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA}
        ${_CLSDATA}/ref_L6_SF.nmea
        ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_sf.nmea
        --tolerance 0.10
)
set_tests_properties(claslib_ppp_rtk_sf_check PROPERTIES
    DEPENDS           claslib_ppp_rtk_sf
    FIXTURES_REQUIRED claslib_data
    LABELS            "regression;claslib;ppp-rtk"
)

# Absolute accuracy vs GSI F5 (TSUKUBA3, 2019/08/27) — independent truth.
# Measured (v0.7.4 engine): 2D 1σ 2.5 cm / 95% 3.9 cm; tolerance 0.08 m
# (measured + ~4 cm cross-platform headroom).
add_test(NAME claslib_ppp_rtk_sf_abs_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA_ABS}
        --f5 ${_F5_0627_2019}
        --date 2019/08/27
        --tolerance 0.080
        ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_sf.nmea
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ppp_rtk_sf_abs_check PROPERTIES
    DEPENDS           claslib_ppp_rtk_sf
    FIXTURES_REQUIRED claslib_data
    LABELS            "absolute;claslib;ppp-rtk"
)

# ── Fixture: extract / clean F9P band-mismatch test data ──────────────────────
# Separate small archive (rover obs/nav + L6); the CLAS aux files (grid/blq/erp/
# atx/isb/l2csft) are reused from the main claslib_data fixture.
add_test(NAME claslib_f9p_setup
    COMMAND bash -c "tar xzf ${_CLSDATA}/claslib_f9p_testdata.tar.gz -C ${_CLSDATA}"
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_f9p_setup PROPERTIES
    FIXTURES_SETUP  claslib_f9p_data
    TIMEOUT         60
    LABELS          "regression;claslib"
)

add_test(NAME claslib_f9p_cleanup
    COMMAND bash -c "rm -f \
        ${_CLSDATA}/F9P0121a.obs \
        ${_CLSDATA}/F9P0121a.nav \
        ${_CLSDATA}/2026121A.l6"
)
set_tests_properties(claslib_f9p_cleanup PROPERTIES
    FIXTURES_CLEANUP claslib_f9p_data
    LABELS           "regression;claslib"
)

# ── rnx2rtkp CLAS PPP-RTK regression: Galileo E1/E5b band mismatch ────────────
# u-blox ZED-F9P (ECJ02), 2026/05/01, 1 h. The receiver tracks Galileo E1+E5b
# (E7Q) while CLAS corrects only E5a (E5Q): the E5b band has no matching bias,
# is dropped per-frequency in clas_osr_zdres, and the affected Galileo
# satellites run E1-only. Locks in that the v0.7.4+ engine handles this
# mismatch without any dedicated machinery. See docs/design/sf-ppp-rtk.md.
add_test(NAME claslib_ppp_rtk_f9p
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp_f9p.toml
        -o ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_f9p.nmea
        ${_CLSDATA}/F9P0121a.obs
        ${_CLSDATA}/F9P0121a.nav
        ${_CLSDATA}/2026121A.l6
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ppp_rtk_f9p PROPERTIES
    FIXTURES_REQUIRED "claslib_data;claslib_f9p_data"
    TIMEOUT           300
    LABELS            "regression;claslib;ppp-rtk"
)

add_test(NAME claslib_ppp_rtk_f9p_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA}
        ${_CLSDATA}/ref_F9P0121a.nmea
        ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_f9p.nmea
        --tolerance 0.10
)
set_tests_properties(claslib_ppp_rtk_f9p_check PROPERTIES
    DEPENDS           claslib_ppp_rtk_f9p
    FIXTURES_REQUIRED "claslib_data;claslib_f9p_data"
    LABELS            "regression;claslib;ppp-rtk"
)

# Absolute accuracy vs the ECJ02 IGS-products coordinate — independent truth.
# Same fixed LLH as igs_iflc_ppp_check (derived from IGS/MGEX final products,
# #142), cross-checked against a 3-hour MADOCA-PPP float solution (agreement
# within the float scatter). Measured (v0.7.4 engine, after 150-epoch
# convergence skip): 3D 1σ 18.5 cm / 95% 20.6 cm — the offset is E/Up-loaded
# (CLAS-vs-products inter-technique difference on this receiver); tolerance
# 0.30 m (measured + ~9 cm headroom).
add_test(NAME claslib_ppp_rtk_f9p_abs_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA_ABS}
        --llh 35.666334193,139.792201653,59.8539
        --use-3d
        --skip-epochs 150
        --tolerance 0.30
        ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_f9p.nmea
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ppp_rtk_f9p_abs_check PROPERTIES
    DEPENDS           claslib_ppp_rtk_f9p
    FIXTURES_REQUIRED "claslib_data;claslib_f9p_data"
    LABELS            "absolute;claslib;ppp-rtk"
)

# ── rnx2rtkp CLAS PPP-RTK regression (dual-channel L6) ────────────────────────
# Data: 2025/06/06 20:00-21:00, 0627157U.bnx + 2025157U_ch1.l6 + ch2.l6
# Reference: ref_L6_2CH.nmea (upstream claslib output with -l6msg 1)
add_test(NAME claslib_ppp_rtk_2ch
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp.toml
        -ts 2025/06/06 20:00:00 -te 2025/06/06 20:59:59 -ti 1
        -l6msg 1
        -o ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_2ch.nmea
        ${_CLSDATA}/0627157U.bnx
        ${_CLSDATA}/0627157U.nav
        ${_CLSDATA}/2025157U_ch1.l6
        ${_CLSDATA}/2025157U_ch2.l6
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ppp_rtk_2ch PROPERTIES
    FIXTURES_REQUIRED claslib_data
    TIMEOUT           300
    LABELS            "regression;claslib;ppp-rtk"
)

# Tolerance 0.10m: post-#305 dual-channel merge measures 4.543cm 3D RMS / fix
# rate identical to reference (99.86%) -- ~2.2x headroom, matching the
# ch1-only sibling claslib_ppp_rtk_l6mrg_1file_check's 0.10m/4.11cm precedent.
# Fix-rate check is no longer skipped: the merge now reproduces the
# reference's fix rate exactly, so a degradation is a real regression signal.
add_test(NAME claslib_ppp_rtk_2ch_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA}
        ${_CLSDATA}/ref_L6_2CH.nmea
        ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_2ch.nmea
        --tolerance 0.10
)
set_tests_properties(claslib_ppp_rtk_2ch_check PROPERTIES
    DEPENDS           claslib_ppp_rtk_2ch
    FIXTURES_REQUIRED claslib_data
    LABELS            "regression;claslib;ppp-rtk"
)

# ── Absolute accuracy check: CLAS PPP-RTK 2CH vs GSI F5 TSUKUBA3 ─────────────
# Reference: GSI F5 station 960627 (TSUKUBA3/0627), 15-day median centred on
# 2025/06/06 (DOY 157).  Pass/fail on 2D horizontal accuracy (1σ, 95%).
# Measured 2D 95% = 5.4 cm; tolerance 0.10 m = measured + ~4 cm cross-platform
# (LAPACK-vs-LU) headroom.  (Tightened from a stale 0.30 m "plausibility"
# threshold whose ~26 cm / 88%-fix premise no longer holds.)
set(_F5_0627 ${_CLSDATA}/960627.25.pos)
add_test(NAME claslib_ppp_rtk_2ch_abs_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA_ABS}
        --f5 ${_F5_0627}
        --date 2025/06/06
        --tolerance 0.100
        ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_2ch.nmea
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ppp_rtk_2ch_abs_check PROPERTIES
    DEPENDS           claslib_ppp_rtk_2ch
    FIXTURES_REQUIRED claslib_data
    LABELS            "absolute;claslib;ppp-rtk"
)

# ── rnx2rtkp CLAS PPP-RTK with l6_merge but a single L6 source (#303) ─────────
# Same dataset/window as claslib_ppp_rtk_2ch, but only ch1 is supplied while
# -l6msg 1 stays on: the correction fetch must skip the empty channel instead of
# degrading every epoch to Single.  Reference is the upstream 2-channel output,
# which the single-channel solution tracks to ~4 cm 3D RMS.
add_test(NAME claslib_ppp_rtk_l6mrg_1file
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp.toml
        -ts 2025/06/06 20:00:00 -te 2025/06/06 20:59:59 -ti 1
        -l6msg 1
        -o ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_l6mrg_1file.nmea
        ${_CLSDATA}/0627157U.bnx
        ${_CLSDATA}/0627157U.nav
        ${_CLSDATA}/2025157U_ch1.l6
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ppp_rtk_l6mrg_1file PROPERTIES
    FIXTURES_REQUIRED claslib_data
    TIMEOUT           300
    LABELS            "regression;claslib;ppp-rtk"
)

add_test(NAME claslib_ppp_rtk_l6mrg_1file_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA}
        ${_CLSDATA}/ref_L6_2CH.nmea
        ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_l6mrg_1file.nmea
        --tolerance 0.10
)
set_tests_properties(claslib_ppp_rtk_l6mrg_1file_check PROPERTIES
    DEPENDS           claslib_ppp_rtk_l6mrg_1file
    FIXTURES_REQUIRED claslib_data
    LABELS            "regression;claslib;ppp-rtk"
)

# ── Sensitivity guard: the 2ch merge must actually change the solution ───────
# claslib_ppp_rtk_2ch_check / claslib_ppp_rtk_l6mrg_1file_check alone cannot
# tell a working 2-channel merge from a dead one that silently degrades to
# ch1-only: both would still pass their tolerance-vs-reference checks. This
# test instead compares the two engine outputs directly and asserts they
# DIFFER by at least 2mm -- comfortably below the actual 1.77cm 3D RMS
# merge-vs-ch1-only delta (median dH 0.319cm / max 3.156cm), comfortably above
# the ~0.2mm single-epoch Accelerate ULP wobble between otherwise-identical
# runs (#303 A-4). Verified sensitive: the same comparison against a run with
# the merge disabled (l6_merge=0, both .l6 files still supplied) measures
# 0.015cm 3D RMS and correctly FAILs this check.
add_test(NAME claslib_ppp_rtk_2ch_merge_diff_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA}
        ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_l6mrg_1file.nmea
        ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_2ch.nmea
        --expect-min-rms 0.002
)
set_tests_properties(claslib_ppp_rtk_2ch_merge_diff_check PROPERTIES
    DEPENDS           "claslib_ppp_rtk_2ch;claslib_ppp_rtk_l6mrg_1file"
    FIXTURES_REQUIRED  claslib_data
    LABELS             "regression;claslib;ppp-rtk"
)

# ── rnx2rtkp CLAS VRS-RTK regression ──────────────────────────────────────────
# Data: 2019/08/27 16:00-17:00, 0627239Q.obs + sept_2019239.nav + vrs2019239Q.obs
# Reference: ref_VRS.nmea (upstream claslib output)
# SNR mask is applied on the CLAS PPP-RTK and VRS paths (#479): a 45 dBHz
# mask must remove satellites from the 2019/239 solutions. Before the fix the
# C/N0 was scaled by claslib's 0.25 dBHz unit and the mask never rejected
# there. Mean nsat drop over the written epochs: PPP-RTK 0.00 before the
# fix, 3.12 after; VRS 0.00 before, 3.12 after. (PPP-RTK measured 3.11 /
# 5.35 until #717: the 164 epochs whose SPP seed failed under the mask were
# written as Single with 0 satellites and counted.)
foreach(_snrcase IN ITEMS ppp_rtk vrs_rtk)
    if(_snrcase STREQUAL "ppp_rtk")
        set(_snrconf rnx2rtkp.toml)
        set(_snrcorr ${_CLSDATA}/2019239Q.l6)
        set(_snrdrop 2.0)
        set(_snrlabel ppp-rtk)
    else()
        set(_snrconf rnx2rtkp_vrs.toml)
        set(_snrcorr ${_CLSDATA}/vrs2019239Q.obs)
        set(_snrdrop 2.0)
        set(_snrlabel vrs)
    endif()
    add_test(NAME claslib_${_snrcase}_snrmask
        COMMAND $<TARGET_FILE:mrtk> post
            -k ${CMAKE_SOURCE_DIR}/conf/claslib/${_snrconf}
            -k ${_CLSDATA}/snrmask_45.toml
            -ts 2019/08/27 16:00:00 -te 2019/08/27 16:09:59 -ti 1
            -o ${CMAKE_BINARY_DIR}/out_claslib_${_snrcase}_snrmask.nmea
            ${_CLSDATA}/0627239Q.obs
            ${_CLSDATA}/sept_2019239.nav
            ${_snrcorr}
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    )
    set_tests_properties(claslib_${_snrcase}_snrmask PROPERTIES
        FIXTURES_REQUIRED claslib_data
        TIMEOUT           300
        LABELS            "regression;claslib;${_snrlabel}"
    )
    add_test(NAME claslib_${_snrcase}_snrmask_check
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_snrmask_nsat.py
            ${CMAKE_BINARY_DIR}/out_claslib_${_snrcase}_snrmask.nmea
            ${CMAKE_BINARY_DIR}/out_claslib_${_snrcase}.nmea
            --min-drop ${_snrdrop}
    )
    set_tests_properties(claslib_${_snrcase}_snrmask_check PROPERTIES
        DEPENDS "claslib_${_snrcase}_snrmask;claslib_${_snrcase}"
        LABELS  "regression;claslib;${_snrlabel}"
    )
endforeach()

add_test(NAME claslib_vrs_rtk
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp_vrs.toml
        -ts 2019/08/27 16:00:00 -te 2019/08/27 16:59:59 -ti 1
        -o ${CMAKE_BINARY_DIR}/out_claslib_vrs_rtk.nmea
        ${_CLSDATA}/0627239Q.obs
        ${_CLSDATA}/sept_2019239.nav
        ${_CLSDATA}/vrs2019239Q.obs
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_vrs_rtk PROPERTIES
    FIXTURES_REQUIRED claslib_data
    TIMEOUT           300
    LABELS            "regression;claslib;vrs"
)

add_test(NAME claslib_vrs_rtk_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA}
        ${_CLSDATA}/ref_VRS.nmea
        ${CMAKE_BINARY_DIR}/out_claslib_vrs_rtk.nmea
        --tolerance 0.10
)
set_tests_properties(claslib_vrs_rtk_check PROPERTIES
    DEPENDS           claslib_vrs_rtk
    FIXTURES_REQUIRED claslib_data
    LABELS            "regression;claslib;vrs"
)

# Absolute accuracy vs GSI F5 (TSUKUBA3, 2019/08/27). The VRS rover is the 0627
# station, so its truth is the same F5 coordinate. Measured 2D 95% = 3.5 cm;
# tolerance 0.08 m (measured + ~4 cm headroom).
add_test(NAME claslib_vrs_rtk_abs_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA_ABS}
        --f5 ${_F5_0627_2019}
        --date 2019/08/27
        --tolerance 0.080
        ${CMAKE_BINARY_DIR}/out_claslib_vrs_rtk.nmea
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_vrs_rtk_abs_check PROPERTIES
    DEPENDS           claslib_vrs_rtk
    FIXTURES_REQUIRED claslib_data
    LABELS            "absolute;claslib;vrs"
)

# VRS-RTK with five frequencies (#697). residual_test() reads lam_carr[] for
# every slot below nf; the table had three entries, so -f 4 / -f 5 read past it
# at the first epoch ("index 3 out of bounds for type 'const double[3]'" under
# -fsanitize=undefined, which the sanitizer CI uses). The run itself is the
# check there; in other builds it only has to finish (275 Fix / 5 Float of 280).
add_test(NAME claslib_vrs_rtk_nf5
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp_vrs.toml
        -f 5
        -ts 2019/08/27 16:00:00 -te 2019/08/27 16:04:59 -ti 1
        -o ${CMAKE_BINARY_DIR}/out_claslib_vrs_rtk_nf5.nmea
        ${_CLSDATA}/0627239Q.obs
        ${_CLSDATA}/sept_2019239.nav
        ${_CLSDATA}/vrs2019239Q.obs
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_vrs_rtk_nf5 PROPERTIES
    FIXTURES_REQUIRED claslib_data
    TIMEOUT           300
    LABELS            "regression;claslib;vrs"
)

# Slip threshold 0 turns the geometry-free test off (#679): 0 of 3580 epochs were
# fixed in both engines, 3575 with the test off.
foreach(_slipcase IN ITEMS ppp_rtk vrs_rtk)
    if(_slipcase STREQUAL "ppp_rtk")
        set(_slipconf rnx2rtkp.toml)
        set(_slipcorr ${_CLSDATA}/2019239Q.l6)
        set(_slipref ref_L6.nmea)
    else()
        set(_slipconf rnx2rtkp_vrs.toml)
        set(_slipcorr ${_CLSDATA}/vrs2019239Q.obs)
        set(_slipref ref_VRS.nmea)
    endif()
    add_test(NAME claslib_${_slipcase}_slip0
        COMMAND $<TARGET_FILE:mrtk> post
            -k ${CMAKE_SOURCE_DIR}/conf/claslib/${_slipconf}
            -k ${CMAKE_SOURCE_DIR}/tests/data/slip_threshold_zero.toml
            -ts 2019/08/27 16:00:00 -te 2019/08/27 16:59:59 -ti 1
            -o ${CMAKE_BINARY_DIR}/out_claslib_${_slipcase}_slip0.nmea
            ${_CLSDATA}/0627239Q.obs
            ${_CLSDATA}/sept_2019239.nav
            ${_slipcorr}
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    )
    set_tests_properties(claslib_${_slipcase}_slip0 PROPERTIES
        FIXTURES_REQUIRED claslib_data
        FIXTURES_SETUP    claslib_${_slipcase}_slip0_out
        TIMEOUT           300
        LABELS            "regression;claslib"
    )
    add_test(NAME claslib_${_slipcase}_slip0_check
        COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA}
            ${_CLSDATA}/${_slipref}
            ${CMAKE_BINARY_DIR}/out_claslib_${_slipcase}_slip0.nmea
            --tolerance 0.10
    )
    set_tests_properties(claslib_${_slipcase}_slip0_check PROPERTIES
        FIXTURES_REQUIRED claslib_${_slipcase}_slip0_out
        LABELS            "regression;claslib"
    )
endforeach()

# Retry with another reference satellite after a failed residual test (#675).
# No VRS data set triggers it, so the rover file gets a phase outlier on the GPS
# reference satellite once per minute.
set(_VRS_RETRY ${CMAKE_SOURCE_DIR}/scripts/tests/check_vrs_refsat_retry.py)
add_test(NAME claslib_vrs_rtk_refsat_retry_obs
    COMMAND ${Python3_EXECUTABLE} ${_VRS_RETRY} inject
        ${_CLSDATA}/0627239Q.obs ${CMAKE_BINARY_DIR}/vrs_refsat_retry.obs
)
set_tests_properties(claslib_vrs_rtk_refsat_retry_obs PROPERTIES
    FIXTURES_REQUIRED claslib_data
    FIXTURES_SETUP    vrs_refsat_retry_obs
    LABELS            "regression;claslib;vrs"
)
add_test(NAME claslib_vrs_rtk_refsat_retry
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp_vrs.toml
        -ts 2019/08/27 16:18:30 -te 2019/08/27 16:39:30 -ti 1
        -o ${CMAKE_BINARY_DIR}/out_claslib_vrs_rtk_refsat_retry.nmea
        ${CMAKE_BINARY_DIR}/vrs_refsat_retry.obs
        ${_CLSDATA}/sept_2019239.nav
        ${_CLSDATA}/vrs2019239Q.obs
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_vrs_rtk_refsat_retry PROPERTIES
    FIXTURES_REQUIRED "claslib_data;vrs_refsat_retry_obs"
    FIXTURES_SETUP    vrs_refsat_retry_out
    TIMEOUT           300
    LABELS            "regression;claslib;vrs"
)
add_test(NAME claslib_vrs_rtk_refsat_retry_check
    COMMAND ${Python3_EXECUTABLE} ${_VRS_RETRY} check
        ${CMAKE_BINARY_DIR}/out_claslib_vrs_rtk_refsat_retry.nmea --min-epochs 1200
)
set_tests_properties(claslib_vrs_rtk_refsat_retry_check PROPERTIES
    FIXTURES_REQUIRED vrs_refsat_retry_out
    LABELS            "regression;claslib;vrs"
)

# Filter resets of VRS-RTK (#682): a cycle slip flagged by LLI in a backward run,
# a failed update right after a facility change, reset_interval in a backward run.
set(_VRS_RESETS ${CMAKE_SOURCE_DIR}/scripts/tests/check_vrs_resets.py)
add_test(NAME claslib_vrs_rtk_resets_obs_slip
    COMMAND ${Python3_EXECUTABLE} ${_VRS_RESETS} slip
        ${_CLSDATA}/0627239Q.obs ${CMAKE_BINARY_DIR}/vrs_resets_slip.obs
)
add_test(NAME claslib_vrs_rtk_resets_obs_facility
    COMMAND ${Python3_EXECUTABLE} ${_VRS_RESETS} facility
        ${_CLSDATA}/vrs2019239Q.obs ${CMAKE_BINARY_DIR}/vrs_resets_facility.obs
)
set_tests_properties(claslib_vrs_rtk_resets_obs_slip claslib_vrs_rtk_resets_obs_facility PROPERTIES
    FIXTURES_REQUIRED claslib_data
    FIXTURES_SETUP    vrs_resets_obs
    LABELS            "regression;claslib;vrs"
)
foreach(_rstcase slip_backward facility interval_backward)
    set(_rstconf "")
    set(_rstrover ${_CLSDATA}/0627239Q.obs)
    set(_rstbase ${_CLSDATA}/vrs2019239Q.obs)
    set(_rstout ${CMAKE_BINARY_DIR}/out_claslib_vrs_rtk_${_rstcase}.nmea)
    if(_rstcase STREQUAL "slip_backward")
        set(_rstconf -k ${_CLSDATA}/vrs_backward.toml)
        set(_rstrover ${CMAKE_BINARY_DIR}/vrs_resets_slip.obs)
        set(_rstcheck ${_VRS_RESETS} check ${_rstout} --min-fixed 3500 --max-other 12)
    elseif(_rstcase STREQUAL "facility")
        set(_rstbase ${CMAKE_BINARY_DIR}/vrs_resets_facility.obs)
        set(_rstcheck ${_VRS_RESETS} check ${_rstout} --min-fixed 3400 --max-other 100 --dropped)
    else()
        set(_rstconf -x 3 -k ${_CLSDATA}/vrs_backward_reset.toml)
        set(_rstcheck ${CMAKE_SOURCE_DIR}/scripts/tests/check_regularly_reset.py
            ${_rstout} ${_rstout}.trace --min-resets 4)
    endif()
    add_test(NAME claslib_vrs_rtk_${_rstcase}
        COMMAND $<TARGET_FILE:mrtk> post
            -k ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp_vrs.toml ${_rstconf}
            -ts 2019/08/27 16:00:00 -te 2019/08/27 16:59:59 -ti 1
            -o ${_rstout}
            ${_rstrover} ${_CLSDATA}/sept_2019239.nav ${_rstbase}
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    )
    set_tests_properties(claslib_vrs_rtk_${_rstcase} PROPERTIES
        FIXTURES_REQUIRED "claslib_data;vrs_resets_obs"
        FIXTURES_SETUP    vrs_rtk_${_rstcase}_out
        TIMEOUT           300
        LABELS            "regression;claslib;vrs"
    )
    add_test(NAME claslib_vrs_rtk_${_rstcase}_check
        COMMAND ${Python3_EXECUTABLE} ${_rstcheck}
    )
    set_tests_properties(claslib_vrs_rtk_${_rstcase}_check PROPERTIES
        FIXTURES_REQUIRED vrs_rtk_${_rstcase}_out
        LABELS            "regression;claslib;vrs"
    )
endforeach()

# QZS frequency pair in VRS-RTK (#346, claslib 0.9.0 selfreqpair). The VRS
# engine read gps_frequency for every system, so qzs_frequency = "l1+l5" was
# ignored: 1349 valid QZS records on frequency 2 and none on 3 in this window
# before the fix, 1343 on frequency 3 and none on 2 after (check_vrs_qzs_freq.py
# on the solution status file).
add_test(NAME claslib_vrs_rtk_qzs_l1l5
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp_vrs.toml
        -k ${_CLSDATA}/qzs_l1l5.toml
        -ts 2019/08/27 16:00:00 -te 2019/08/27 16:09:59 -ti 1
        -o ${CMAKE_BINARY_DIR}/out_claslib_vrs_rtk_qzs_l1l5.nmea
        ${_CLSDATA}/0627239Q.obs
        ${_CLSDATA}/sept_2019239.nav
        ${_CLSDATA}/vrs2019239Q.obs
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_vrs_rtk_qzs_l1l5 PROPERTIES
    FIXTURES_REQUIRED claslib_data
    TIMEOUT           300
    LABELS            "regression;claslib;vrs"
)
add_test(NAME claslib_vrs_rtk_qzs_l1l5_check
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_vrs_qzs_freq.py
        ${CMAKE_BINARY_DIR}/out_claslib_vrs_rtk_qzs_l1l5.nmea.stat
        --system J --freqs 1,3 --min-records 1000 --min-ratio 0.95
)
set_tests_properties(claslib_vrs_rtk_qzs_l1l5_check PROPERTIES
    DEPENDS claslib_vrs_rtk_qzs_l1l5
    LABELS  "regression;claslib;vrs"
)
# The QZS option must not move GPS: 3368 valid GPS records on frequencies 1
# and 2 each, none on 3.
add_test(NAME claslib_vrs_rtk_qzs_l1l5_gps_check
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_vrs_qzs_freq.py
        ${CMAKE_BINARY_DIR}/out_claslib_vrs_rtk_qzs_l1l5.nmea.stat
        --system G --freqs 1,2 --min-records 3000 --min-ratio 0.95
)
set_tests_properties(claslib_vrs_rtk_qzs_l1l5_gps_check PROPERTIES
    DEPENDS claslib_vrs_rtk_qzs_l1l5
    LABELS  "regression;claslib;vrs"
)

# Frequency options that select slot 2 in VRS-RTK (#534). zdres_sat() had a
# fallback that used the slot bitmask as an index: "l1+l2+l5" (mask 3) always
# fell back to L1+L2, and "l1+l5" moved a satellite without L5 to L2, which
# upstream claslib does not do ("l1+l5(l2)" is the option for that).
#   l1l2l5  : QZS valid records on frequency 3: none before, 1340 after
#   gps_l1l5: GPS valid records on frequency 2: 1712 before, none after
#             (about half of the GPS satellites carry L5: ratio 0.49)
foreach(_frqcase IN ITEMS l1l2l5:J:1,2,3:1000:0.95 gps_l1l5:G:1,3:3000:0.30)
    string(REPLACE ":" ";" _frqcase ${_frqcase})
    list(GET _frqcase 0 _frqname)
    list(GET _frqcase 1 _frqsys)
    list(GET _frqcase 2 _frqset)
    list(GET _frqcase 3 _frqrec)
    list(GET _frqcase 4 _frqratio)
    add_test(NAME claslib_vrs_rtk_${_frqname}
        COMMAND $<TARGET_FILE:mrtk> post
            -k ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp_vrs.toml
            -k ${_CLSDATA}/${_frqname}.toml
            -ts 2019/08/27 16:00:00 -te 2019/08/27 16:09:59 -ti 1
            -o ${CMAKE_BINARY_DIR}/out_claslib_vrs_rtk_${_frqname}.nmea
            ${_CLSDATA}/0627239Q.obs
            ${_CLSDATA}/sept_2019239.nav
            ${_CLSDATA}/vrs2019239Q.obs
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    )
    set_tests_properties(claslib_vrs_rtk_${_frqname} PROPERTIES
        FIXTURES_REQUIRED claslib_data
        TIMEOUT           300
        LABELS            "regression;claslib;vrs"
    )
    add_test(NAME claslib_vrs_rtk_${_frqname}_check
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_vrs_qzs_freq.py
            ${CMAKE_BINARY_DIR}/out_claslib_vrs_rtk_${_frqname}.nmea.stat
            --system ${_frqsys} --freqs ${_frqset} --min-records ${_frqrec} --min-ratio ${_frqratio}
    )
    set_tests_properties(claslib_vrs_rtk_${_frqname}_check PROPERTIES
        DEPENDS claslib_vrs_rtk_${_frqname}
        LABELS  "regression;claslib;vrs"
    )
endforeach()

# ── rnx2rtkp CLAS PPP-RTK regression (SubType 12 BINEX) ─────────────────────
# Data: 2019/12/15 01:00-02:00, 0627349AB.bnx + sept_2019349.nav + 2019349B.l6
# Reference: ref_ST12.nmea (upstream claslib output)
add_test(NAME claslib_ppp_rtk_st12
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp.toml
        -ts 2019/12/15 01:00:00 -te 2019/12/15 01:59:59 -ti 1
        -o ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_st12.nmea
        ${_CLSDATA}/0627349AB.bnx
        ${_CLSDATA}/sept_2019349.nav
        ${_CLSDATA}/2019349B.l6
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ppp_rtk_st12 PROPERTIES
    FIXTURES_REQUIRED claslib_data
    TIMEOUT           300
    LABELS            "regression;claslib;ppp-rtk"
)

add_test(NAME claslib_ppp_rtk_st12_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA}
        ${_CLSDATA}/ref_ST12.nmea
        ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_st12.nmea
        --tolerance 0.15
)
set_tests_properties(claslib_ppp_rtk_st12_check PROPERTIES
    DEPENDS           claslib_ppp_rtk_st12
    FIXTURES_REQUIRED claslib_data
    LABELS            "regression;claslib;ppp-rtk"
)

# Absolute accuracy vs GSI F5 (TSUKUBA3, 2019/12/15). Measured 2D 95% = 7.3 cm
# (97% fix, some float epochs); tolerance 0.12 m (measured + ~4 cm headroom).
add_test(NAME claslib_ppp_rtk_st12_abs_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA_ABS}
        --f5 ${_F5_0627_2019}
        --date 2019/12/15
        --tolerance 0.120
        ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_st12.nmea
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ppp_rtk_st12_abs_check PROPERTIES
    DEPENDS           claslib_ppp_rtk_st12
    FIXTURES_REQUIRED claslib_data
    LABELS            "absolute;claslib;ppp-rtk"
)

# ── rnx2rtkp CLAS PPP-RTK regression (L1C+L5 frequency) ─────────────────────
# Data: 2025/01/22 16:00-17:00, 0627022Q.bnx + 2025022Q.l6 (no separate nav)
# Reference: ref_L6_L1CL5.nmea (upstream claslib output)
add_test(NAME claslib_ppp_rtk_l1cl5
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp_L1CL5.toml
        -ts 2025/01/22 16:00:00 -te 2025/01/22 16:59:59 -ti 1
        -o ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_l1cl5.nmea
        ${_CLSDATA}/0627022Q.bnx
        ${_CLSDATA}/2025022Q.l6
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ppp_rtk_l1cl5 PROPERTIES
    FIXTURES_REQUIRED claslib_data
    TIMEOUT           300
    LABELS            "regression;claslib;ppp-rtk"
)

add_test(NAME claslib_ppp_rtk_l1cl5_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA}
        ${_CLSDATA}/ref_L6_L1CL5.nmea
        ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_l1cl5.nmea
        --tolerance 0.12
)
set_tests_properties(claslib_ppp_rtk_l1cl5_check PROPERTIES
    DEPENDS           claslib_ppp_rtk_l1cl5
    FIXTURES_REQUIRED claslib_data
    LABELS            "regression;claslib;ppp-rtk"
)

# ── Absolute accuracy check: CLAS PPP-RTK L1C+L5 vs GSI F5 TSUKUBA3 ──────────
# Reference: GSI F5 station 960627 (TSUKUBA3/0627), daily coordinate for
# 2025/01/22 (DOY 022).  The consistency check above only compares against
# upstream claslib output; this guards true geodetic accuracy.
# Measured 2D 95% = 4.4 cm (fix 99.3%); tolerance 0.09 m = measured + ~4 cm
# cross-platform (LAPACK-vs-LU) headroom, tight enough to catch a regression.
add_test(NAME claslib_ppp_rtk_l1cl5_abs_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA_ABS}
        --f5 ${_F5_0627}
        --date 2025/01/22
        --tolerance 0.090
        ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_l1cl5.nmea
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ppp_rtk_l1cl5_abs_check PROPERTIES
    DEPENDS           claslib_ppp_rtk_l1cl5
    FIXTURES_REQUIRED claslib_data
    LABELS            "absolute;claslib;ppp-rtk"
)

# SSR ionosphere compensation with QZS L1C/A + L1C in the CSSR mask (#345):
# compensatedisp() must skip the L1-L1 pair (1 - fi^2 = 0). Before the fix the
# 0/0 coefficient made the compensation NaN and J03 dropped out: mean nsat over
# 16:00-16:10 was 1.00 below the "meas" run, 0.00 after. Both runs solve all
# 600 epochs of the window; --min-epochs 590 keeps a run that loses solutions
# from passing on the epochs that remain.
add_test(NAME claslib_ppp_rtk_l1cl5_iono_ssr
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp_L1CL5.toml
        -k ${_CLSDATA}/iono_comp_ssr.toml
        -ts 2025/01/22 16:00:00 -te 2025/01/22 16:09:59 -ti 1
        -o ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_l1cl5_iono_ssr.nmea
        ${_CLSDATA}/0627022Q.bnx
        ${_CLSDATA}/2025022Q.l6
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ppp_rtk_l1cl5_iono_ssr PROPERTIES
    FIXTURES_REQUIRED claslib_data
    TIMEOUT           300
    LABELS            "regression;claslib;ppp-rtk"
)
add_test(NAME claslib_ppp_rtk_l1cl5_iono_ssr_check
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_iono_comp_nsat.py
        ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_l1cl5_iono_ssr.nmea
        ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_l1cl5.nmea
        --max-drop 0.5 --min-epochs 590
)
set_tests_properties(claslib_ppp_rtk_l1cl5_iono_ssr_check PROPERTIES
    DEPENDS "claslib_ppp_rtk_l1cl5_iono_ssr;claslib_ppp_rtk_l1cl5"
    LABELS  "regression;claslib;ppp-rtk"
)

# Satellite / QZS signal health gate of clas_osr_zdres() (#285). The bundled
# data has no unhealthy satellite, so the script injects SV health into a
# copy of sept_2019239.nav (16:00-16:10): a GPS satellite with svh 0x01 must
# leave the solution (and come back when force-included with "+Gnn"), a QZS
# satellite with 0x08 must lose L2 only (PPP-RTK residuals and the ssr2obs
# VRS observations), and the live QZS values must not
# drop QZS: 0x01 byte-identical, 0x10 all QZS signals kept (the SPP seed
# still drops QZS on 0x10, so not byte-identical).
add_test(NAME claslib_ppp_rtk_health_gate
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_clas_health_gate.py
        $<TARGET_FILE:mrtk>
        ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp.toml
        ${CMAKE_SOURCE_DIR}/conf/claslib/ssr2obs.toml
        ${_CLSDATA}/0627239Q.obs
        ${_CLSDATA}/sept_2019239.nav
        ${_CLSDATA}/2019239Q.l6
        ${CMAKE_BINARY_DIR}/claslib_health_gate
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ppp_rtk_health_gate PROPERTIES
    FIXTURES_REQUIRED claslib_data
    TIMEOUT           300
    LABELS            "regression;claslib;ppp-rtk"
)

# ── rnx2rtkp CLAS VRS-RTK regression (SubType 12 BINEX) ─────────────────────
# Data: 2019/12/15 01:00-02:00, 0627349AB.bnx + sept_2019349.nav + vrs2019349B.obs
# Reference: ref_ST12_VRS.nmea (upstream claslib output)
add_test(NAME claslib_vrs_rtk_st12
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp_vrs.toml
        -ts 2019/12/15 01:00:00 -te 2019/12/15 01:59:59 -ti 1
        -o ${CMAKE_BINARY_DIR}/out_claslib_vrs_rtk_st12.nmea
        ${_CLSDATA}/0627349AB.bnx
        ${_CLSDATA}/sept_2019349.nav
        ${_CLSDATA}/vrs2019349B.obs
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_vrs_rtk_st12 PROPERTIES
    FIXTURES_REQUIRED claslib_data
    TIMEOUT           300
    LABELS            "regression;claslib;vrs"
)

add_test(NAME claslib_vrs_rtk_st12_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA}
        ${_CLSDATA}/ref_ST12_VRS.nmea
        ${CMAKE_BINARY_DIR}/out_claslib_vrs_rtk_st12.nmea
        --tolerance 0.10
)
set_tests_properties(claslib_vrs_rtk_st12_check PROPERTIES
    DEPENDS           claslib_vrs_rtk_st12
    FIXTURES_REQUIRED claslib_data
    LABELS            "regression;claslib;vrs"
)

# Absolute accuracy vs GSI F5 (TSUKUBA3, 2019/12/15). Measured 2D 95% = 4.4 cm;
# tolerance 0.09 m (measured + ~4 cm headroom).
add_test(NAME claslib_vrs_rtk_st12_abs_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA_ABS}
        --f5 ${_F5_0627_2019}
        --date 2019/12/15
        --tolerance 0.090
        ${CMAKE_BINARY_DIR}/out_claslib_vrs_rtk_st12.nmea
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_vrs_rtk_st12_abs_check PROPERTIES
    DEPENDS           claslib_vrs_rtk_st12
    FIXTURES_REQUIRED claslib_data
    LABELS            "absolute;claslib;vrs"
)

# ── rnx2rtkp CLAS VRS-RTK regression (dual-channel) ─────────────────────────
# Data: 2025/06/06 20:00-21:00, 0627157U.bnx + ch1.obs + ch2.obs (VRS)
# Reference: ref_L6_2CH_VRS.nmea (upstream claslib output)
# Note: No separate .nav — nav embedded in BINEX; no .l6 — VRS obs replace L6
add_test(NAME claslib_vrs_rtk_2ch
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp_vrs.toml
        -ts 2025/06/06 20:00:00 -te 2025/06/06 20:59:59 -ti 1
        -l6msg 1
        -o ${CMAKE_BINARY_DIR}/out_claslib_vrs_rtk_2ch.nmea
        ${_CLSDATA}/0627157U.bnx
        ${_CLSDATA}/2025157U_ch1.obs
        ${_CLSDATA}/2025157U_ch2.obs
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_vrs_rtk_2ch PROPERTIES
    FIXTURES_REQUIRED claslib_data
    TIMEOUT           300
    LABELS            "regression;claslib;vrs"
)

# Two-channel VRS-RTK while channel 2 has no satellites (here: a VRS file of
# another day). ddres() read obs[-1] to compare the facilities (#671); the
# sanitizer job reports it, a normal build does not.
add_test(NAME claslib_vrs_rtk_2ch_empty
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp_vrs.toml
        -ts 2025/06/06 20:00:00 -te 2025/06/06 20:00:59 -ti 1
        -l6msg 1
        -o ${CMAKE_BINARY_DIR}/out_claslib_vrs_rtk_2ch_empty.nmea
        ${_CLSDATA}/0627157U.bnx
        ${_CLSDATA}/2025157U_ch1.obs
        ${_CLSDATA}/vrs2019239Q.obs
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_vrs_rtk_2ch_empty PROPERTIES
    FIXTURES_REQUIRED claslib_data
    TIMEOUT           300
    LABELS            "regression;claslib;vrs"
)

add_test(NAME claslib_vrs_rtk_2ch_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA}
        ${_CLSDATA}/ref_L6_2CH_VRS.nmea
        ${CMAKE_BINARY_DIR}/out_claslib_vrs_rtk_2ch.nmea
        --tolerance 0.20
)
set_tests_properties(claslib_vrs_rtk_2ch_check PROPERTIES
    DEPENDS           claslib_vrs_rtk_2ch
    FIXTURES_REQUIRED claslib_data
    LABELS            "regression;claslib;vrs"
)

# Both VRS channels must reach the engine (#622): the second VRS observation
# file is receiver 3, which inputobs() dropped, so only the ch1 satellites were
# used (14.6 vs 15.6 satellites per fixed epoch in the upstream reference).
add_test(NAME claslib_vrs_rtk_2ch_nsat_check
    COMMAND ${Python3_EXECUTABLE} -c "
import statistics, sys
def mean_nsat(path):
    ns=[]
    for line in open(path):
        if line.startswith(('$GNGGA','$GPGGA')):
            f=line.split(',')
            if len(f)>=10 and f[6]=='4':
                ns.append(int(f[7]))
    assert len(ns)>=1000, f'{path}: too few fixed epochs ({len(ns)})'
    return statistics.mean(ns)
ref=mean_nsat(sys.argv[1]); out=mean_nsat(sys.argv[2])
print(f'mean satellites per fixed epoch: upstream={ref:.3f} mrtk={out:.3f} delta={out-ref:+.3f}')
assert out-ref>=-0.3, f'{out-ref:+.3f} satellites vs upstream (expected >= -0.3): second VRS channel unused?'
print('OK: both VRS channels used')
" ${_CLSDATA}/ref_L6_2CH_VRS.nmea ${CMAKE_BINARY_DIR}/out_claslib_vrs_rtk_2ch.nmea
)
set_tests_properties(claslib_vrs_rtk_2ch_nsat_check PROPERTIES
    DEPENDS           claslib_vrs_rtk_2ch
    FIXTURES_REQUIRED claslib_data
    LABELS            "regression;claslib;vrs"
)

# ── Absolute accuracy check: CLAS VRS-RTK 2CH vs GSI F5 TSUKUBA3 ─────────────
# Reference: GSI F5 station 960627 (TSUKUBA3/0627), daily coordinate for
# 2025/06/06 (DOY 157).  The consistency check above only compares against
# upstream claslib output; this guards true geodetic accuracy.
# Measured 2D 95% = 7.9 cm (fix 99.9%, VRS carries a ~6 cm bias); tolerance
# 0.12 m = measured + ~4 cm cross-platform headroom.
add_test(NAME claslib_vrs_rtk_2ch_abs_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA_ABS}
        --f5 ${_F5_0627}
        --date 2025/06/06
        --tolerance 0.120
        ${CMAKE_BINARY_DIR}/out_claslib_vrs_rtk_2ch.nmea
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_vrs_rtk_2ch_abs_check PROPERTIES
    DEPENDS           claslib_vrs_rtk_2ch
    FIXTURES_REQUIRED claslib_data
    LABELS            "absolute;claslib;vrs"
)

# ── ssr2obs regression: generate VRS and verify via VRS-RTK pipeline ─────────
# Step 1: Generate VRS observations from SSR corrections using ssr2obs
add_test(NAME claslib_ssr2obs
    COMMAND $<TARGET_FILE:mrtk> ssr2obs
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/ssr2obs.toml
        -ts 2019/08/27 16:00:00 -te 2019/08/27 16:59:59 -ti 1
        -r -o ${CMAKE_BINARY_DIR}/out_ssr2obs_vrs2019239Q.obs
        ${_CLSDATA}/sept_2019239.nav ${_CLSDATA}/2019239Q.l6
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ssr2obs PROPERTIES
    FIXTURES_REQUIRED claslib_data
    TIMEOUT           300
    LABELS            "regression;claslib;vrs"
)

# Step 2: Feed ssr2obs output into VRS-RTK and compare against reference
add_test(NAME claslib_ssr2obs_vrs_rtk
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp_vrs.toml
        -ts 2019/08/27 16:00:00 -te 2019/08/27 16:59:59 -ti 1
        -o ${CMAKE_BINARY_DIR}/out_ssr2obs_vrs_rtk.nmea
        ${_CLSDATA}/0627239Q.obs
        ${_CLSDATA}/sept_2019239.nav
        ${CMAKE_BINARY_DIR}/out_ssr2obs_vrs2019239Q.obs
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ssr2obs_vrs_rtk PROPERTIES
    DEPENDS           claslib_ssr2obs
    FIXTURES_REQUIRED claslib_data
    TIMEOUT           300
    LABELS            "regression;claslib;vrs"
)

add_test(NAME claslib_ssr2obs_vrs_rtk_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA}
        ${_CLSDATA}/ref_VRS.nmea
        ${CMAKE_BINARY_DIR}/out_ssr2obs_vrs_rtk.nmea
        --tolerance 0.20
)
set_tests_properties(claslib_ssr2obs_vrs_rtk_check PROPERTIES
    DEPENDS           claslib_ssr2obs_vrs_rtk
    FIXTURES_REQUIRED claslib_data
    LABELS            "regression;claslib;vrs"
)

# ── QZS L1C + L5 VRS (#349, claslib 0.9.0) ──────────────────────────────────
# Data: 2025/01/22 16:00-17:00, 0627022Q.bnx + 2025022Q.l6; QZS sends L1C/A,
# L1C, L2C and L5 here. brdc_0627022Q.nav is upstream's data/0627022Q.nav
# (ssr2obs reads RINEX NAV only).
# Step 1: VRS observations. ssr2obs took the first three CSSR signals of a
# satellite and kept both L1 signals: QZS came out as L1C/A + L2C without L5,
# with NaN carrier phases in ~400 epochs per satellite. It now outputs every
# signal and one L1: L1C with -JL1X (ssr2obs_L1CL5.toml), L1C/A without
# (ssr2obs.toml; the MRTK default QZS L1 order would pick L1C). The RINEX
# header lists the codes that are output, for every satellite in the
# corrections.
foreach(_l1case IN ITEMS l1cl5:ssr2obs_L1CL5.toml:L1X:L1C l1ca:ssr2obs.toml:L1C:L1X)
    string(REPLACE ":" ";" _l1case ${_l1case})
    list(GET _l1case 0 _l1name)
    list(GET _l1case 1 _l1conf)
    list(GET _l1case 2 _l1used)
    list(GET _l1case 3 _l1unused)
    add_test(NAME claslib_ssr2obs_${_l1name}
        COMMAND $<TARGET_FILE:mrtk> ssr2obs
            -k ${CMAKE_SOURCE_DIR}/conf/claslib/${_l1conf}
            -ts 2025/01/22 16:00:00 -te 2025/01/22 16:59:59 -ti 1
            -r -o ${CMAKE_BINARY_DIR}/out_ssr2obs_2025022Q_${_l1name}.obs
            ${_CLSDATA}/brdc_0627022Q.nav ${_CLSDATA}/2025022Q.l6
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    )
    set_tests_properties(claslib_ssr2obs_${_l1name} PROPERTIES
        FIXTURES_REQUIRED claslib_data
        TIMEOUT           120
        LABELS            "regression;claslib;vrs"
    )
    add_test(NAME claslib_ssr2obs_${_l1name}_check
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_rinex_obs_codes.py
            ${CMAKE_BINARY_DIR}/out_ssr2obs_2025022Q_${_l1name}.obs
            --present J:${_l1used},L2X,L5X --present G:L5X --absent J:${_l1unused}
            --min-records 5000
    )
    set_tests_properties(claslib_ssr2obs_${_l1name}_check PROPERTIES
        DEPENDS claslib_ssr2obs_${_l1name}
        LABELS  "regression;claslib;vrs"
    )
endforeach()

# Both QZS satellites are missing from the output for 16:32:45-16:36:14 (in
# upstream's as well). A run that starts inside that window must still write
# QZS once it is back: with the header taken from the first epoch (upstream
# generate_tobs()) there was no QZS line in the whole file.
add_test(NAME claslib_ssr2obs_l1cl5_latesat
    COMMAND $<TARGET_FILE:mrtk> ssr2obs
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/ssr2obs_L1CL5.toml
        -ts 2025/01/22 16:33:30 -te 2025/01/22 16:45:00 -ti 1
        -r -o ${CMAKE_BINARY_DIR}/out_ssr2obs_2025022Q_l1cl5_latesat.obs
        ${_CLSDATA}/brdc_0627022Q.nav ${_CLSDATA}/2025022Q.l6
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ssr2obs_l1cl5_latesat PROPERTIES
    FIXTURES_REQUIRED claslib_data
    TIMEOUT           120
    LABELS            "regression;claslib;vrs"
)
add_test(NAME claslib_ssr2obs_l1cl5_latesat_check
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_rinex_obs_codes.py
        ${CMAKE_BINARY_DIR}/out_ssr2obs_2025022Q_l1cl5_latesat.obs
        --present J:L1X,L2X,L5X --absent J:L1C --min-records 500
)
set_tests_properties(claslib_ssr2obs_l1cl5_latesat_check PROPERTIES
    DEPENDS claslib_ssr2obs_l1cl5_latesat
    LABELS  "regression;claslib;vrs"
)

# Step 2: VRS-RTK on the L1C observations, QZS on L1C + L5
# (rnx2rtkp_L1CL5_vrs.toml). Reference: ref_L6_L1CL5_VRS.nmea, claslib 0.9.1
# rnx2rtkp on claslib 0.9.1 ssr2obs output (generate_reference_l1cl5_vrs.sh).
add_test(NAME claslib_vrs_rtk_l1cl5
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp_L1CL5_vrs.toml
        -ts 2025/01/22 16:00:00 -te 2025/01/22 16:59:59 -ti 1
        -o ${CMAKE_BINARY_DIR}/out_claslib_vrs_rtk_l1cl5.nmea
        ${_CLSDATA}/0627022Q.bnx
        ${CMAKE_BINARY_DIR}/out_ssr2obs_2025022Q_l1cl5.obs
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_vrs_rtk_l1cl5 PROPERTIES
    DEPENDS           claslib_ssr2obs_l1cl5
    FIXTURES_REQUIRED claslib_data
    TIMEOUT           300
    LABELS            "regression;claslib;vrs"
)
# Measured 3D RMS against the upstream solution: 4.67 cm (the standard VRS
# cases are at 2.3-3.2 cm; the difference is not specific to L1C + L5, see #349).
add_test(NAME claslib_vrs_rtk_l1cl5_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA}
        ${_CLSDATA}/ref_L6_L1CL5_VRS.nmea
        ${CMAKE_BINARY_DIR}/out_claslib_vrs_rtk_l1cl5.nmea
        --tolerance 0.10
)
set_tests_properties(claslib_vrs_rtk_l1cl5_check PROPERTIES
    DEPENDS claslib_vrs_rtk_l1cl5
    LABELS  "regression;claslib;vrs"
)
# Absolute accuracy vs GSI F5 (TSUKUBA3, 2025/01/22). Measured 2D 95% =
# 4.52 cm (upstream 4.97 cm); tolerance = measured + ~4 cm headroom.
add_test(NAME claslib_vrs_rtk_l1cl5_abs_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA_ABS}
        --f5 ${_F5_0627}
        --date 2025/01/22
        --tolerance 0.085
        ${CMAKE_BINARY_DIR}/out_claslib_vrs_rtk_l1cl5.nmea
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_vrs_rtk_l1cl5_abs_check PROPERTIES
    DEPENDS claslib_vrs_rtk_l1cl5
    LABELS  "absolute;claslib;vrs"
)
# QZS valid on frequencies 1 and 3, none on 2. The ssr2obs header lists only
# the codes that are output, so the base needs no RINEX option to find L1C.
# (The frequency numbers do not tell L1C from L1C/A: the VRS side is checked
# by claslib_ssr2obs_l1cl5_check, the rover side by -JL1X in the conf.)
add_test(NAME claslib_vrs_rtk_l1cl5_freq_check
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_vrs_qzs_freq.py
        ${CMAKE_BINARY_DIR}/out_claslib_vrs_rtk_l1cl5.nmea.stat
        --system J --freqs 1,3 --min-records 5000 --min-ratio 0.95
)
set_tests_properties(claslib_vrs_rtk_l1cl5_freq_check PROPERTIES
    DEPENDS claslib_vrs_rtk_l1cl5
    LABELS  "regression;claslib;vrs"
)

# ── ssr2osr regression: apply SSR corrections to real obs and verify output ──
# Step 1: Run ssr2osr with real observations + L6 corrections
add_test(NAME claslib_ssr2osr
    COMMAND $<TARGET_FILE:mrtk> ssr2osr
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/ssr2osr.toml
        -ts 2019/08/27 16:00:00 -te 2019/08/27 16:59:59 -ti 1
        -o ${CMAKE_BINARY_DIR}/out_ssr2osr.nmea
        ${_CLSDATA}/0627239Q.obs ${_CLSDATA}/sept_2019239.nav ${_CLSDATA}/2019239Q.l6
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ssr2osr PROPERTIES
    FIXTURES_REQUIRED claslib_data
    TIMEOUT           300
    LABELS            "regression;claslib"
)

# Step 2: Verify output is non-empty and positions match config
add_test(NAME claslib_ssr2osr_check
    COMMAND ${Python3_EXECUTABLE} -c "
import sys
lines=[l for l in open(sys.argv[1]) if l.startswith('$GPGGA') or l.startswith('$GNGGA')]
assert len(lines)>=100, f'too few GGA sentences: {len(lines)}'
for l in lines[:5]:
    f=l.split(',')
    lat=float(f[2][:2])+float(f[2][2:])/60.0
    lon=float(f[4][:3])+float(f[4][3:])/60.0
    assert abs(lat-36.1036)<0.01, f'lat {lat}'
    assert abs(lon-140.0863)<0.01, f'lon {lon}'
print(f'OK: {len(lines)} GGA sentences, position verified')
"
        ${CMAKE_BINARY_DIR}/out_ssr2osr.nmea
)
set_tests_properties(claslib_ssr2osr_check PROPERTIES
    DEPENDS           claslib_ssr2osr
    FIXTURES_REQUIRED claslib_data
    LABELS            "regression;claslib"
)

# ── rtkrcv RT CLAS replay tag sync (#515) ─────────────────────────────────────
# Offline strsync() / readfile() over the replay tags: when each L6 frame is
# released, the newest complete BINEX epoch must be 0..+2 s after the frame's
# ST1-derived epoch (+1 s on a live receiver).  The archive's original tags
# fail with +18..+19 s (2019/239) and +17 s drifting to -1 s (2025/157).
add_test(NAME rtkrcv_rt_clas_tag_sync_check
    COMMAND bash -c "\
        \"${Python3_EXECUTABLE}\" \"${CMAKE_SOURCE_DIR}/scripts/tests/check_l6_tag_sync.py\" \
            --bnx \"${_CLSDATA}/0627239Q.bnx\" \"${_CLSDATA}/2019239Q.l6\" && \
        \"${Python3_EXECUTABLE}\" \"${CMAKE_SOURCE_DIR}/scripts/tests/check_l6_tag_sync.py\" \
            --bnx \"${_CLSDATA}/0627157U.bnx\" \"${_CLSDATA}/2025157U_ch1.l6\" \"${_CLSDATA}/2025157U_ch2.l6\""
)
set_tests_properties(rtkrcv_rt_clas_tag_sync_check PROPERTIES
    FIXTURES_REQUIRED claslib_data
    TIMEOUT           120
    LABELS            "regression;claslib"
)

# ── rtkrcv RT CLAS PPP-RTK regression ─────────────────────────────────────────
# Replays BINEX obs + CLAS L6 via rtkrcv at x10 speed.
# The replay passes on the epoch count (≥90% of reference); position and fix
# rate are gated by rtkrcv_rt_clas_abs_check.
add_test(NAME rtkrcv_rt_clas
    COMMAND bash ${_TESTCMAKE}/run_rtkrcv_test.sh
        $<TARGET_FILE:mrtk> run
        ${CMAKE_SOURCE_DIR}
        ${_CLSRTREFDATA}/rtkrcv_clas_ref.nmea
        10
        conf/claslib/rtkrcv.toml
        52005
        500
        ${CMAKE_BINARY_DIR}/out_rtkrcv_rt_clas.nmea
        ""
        ${CMAKE_BINARY_DIR}/out_rtkrcv_rt_clas.stat
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(rtkrcv_rt_clas PROPERTIES
    FIXTURES_REQUIRED claslib_data
    FIXTURES_SETUP    rtkrcv_rt_clas_out
    TIMEOUT           600
    LABELS            "regression;claslib;realtime"
)

# Position and fix rate of the replay: until #671 it was gated on its line
# count alone. Against the GSI F5 truth and by percentiles, not against the
# post twin by RMS: in one of 5 replays the L6 file stream ran 85 s ahead of
# the observations for a while (GGA age -82 s), the solution was Single for
# 30 s, and the 3D RMS against the twin went from 2.7 cm to 16.0 cm.
# Measured 2026-12-06 on a 12-core Mac, undisturbed / disturbed replay:
# 1 sigma 3.1 / 3.1 cm, 95 % 4.7 / 5.0 cm, fix rate 98.72 / 97.69 %.
# --max-error bounds every epoch, Single included, which the percentiles do
# not see: Single epochs whose SPP seed had failed were written at the
# Earth's centre (#717, 2D error 37.6 km). Single epochs reach 1.9 m here,
# 5.2 m in the merged replay.
add_test(NAME rtkrcv_rt_clas_abs_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA_ABS}
        --f5 ${_F5_0627_2019}
        --date 2019/08/27
        --tolerance 0.090
        --min-epochs 3240
        --min-fix-rate 90
        --max-error 30
        ${CMAKE_BINARY_DIR}/out_rtkrcv_rt_clas.nmea
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(rtkrcv_rt_clas_abs_check PROPERTIES
    FIXTURES_REQUIRED "rtkrcv_rt_clas_out;claslib_data"
    LABELS  "absolute;claslib;realtime"
)

# ── mrtk run vs mrtk post: per-slot signal usage (#603) ───────────────────────
# The replays above gate liveness and position; this gates which signal each
# engine slot used. check_sat_usage.py keys the valid $SAT records (vsat = 1)
# by (system, slot, observation code) over the (epoch, satellite) pairs both
# files have, and requires the same keys in use and counts within
# --tolerance; per system, the replay must have records for at least
# --min-sys-coverage (0.90) of the satellite-epochs the twin uses. #535 (QZSS on L1 + L5, Galileo on E1 alone in mrtk run) passed
# every position gate. Twin: claslib_ppp_rtk (same data and settings; it reads
# the full navigation file, the replay the broadcast ephemerides of the BINEX
# stream, hence the common satellite-epochs).
# Tolerance 0.05: largest count difference of a key in use, 5 replays on an
# idle 8-core Mac and 1 in the full suite at -j16 (2026-12-01, identical every
# run): rt_clas 0.010, handover d9c_m 0.023, d9c_s 0.023, mcla_a 0.028,
# mcla_e 0.001, mcla_o 0.000. The replay has fewer valid records in its first
# minute (later first corrections) and, in mcla_a, after the handover (#389),
# on every signal alike. Lowest system coverage: rt_clas GPS 0.939 (G16 has no
# broadcast ephemeris in the BINEX stream until the end of the hour).
add_test(NAME sat_usage_checker_selftest
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_sat_usage.py --selftest)
set_tests_properties(sat_usage_checker_selftest PROPERTIES LABELS "utest")
set(_CHECK_SAT_USAGE ${CMAKE_SOURCE_DIR}/scripts/tests/check_sat_usage.py)
add_test(NAME rtkrcv_rt_clas_sat_usage_check
    COMMAND ${Python3_EXECUTABLE} ${_CHECK_SAT_USAGE}
        ${CMAKE_BINARY_DIR}/out_rtkrcv_rt_clas.stat
        ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk.nmea.stat
        --require-code
)
set_tests_properties(rtkrcv_rt_clas_sat_usage_check PROPERTIES
    FIXTURES_REQUIRED "rtkrcv_rt_clas_out;claslib_ppp_rtk_out"
    LABELS  "regression;claslib;realtime"
)
# MADOCA-PPP (#642): rtkrcv_rt vs malib_ppp_twin. Keys G 1C/2W, R 1C/2C,
# E 1C/5Q (since #655; with the earlier E1/E5b the stream carried no E5b bias
# and Galileo had no valid record), J 1C/5Q. Before the conf listed R2C, mrtk run used R 2P and
# mrtk post R 2C. Measured 2026-12-02 on an 8-core Mac: count difference 0.000
# on every key; lowest system coverage R 0.929 (no replay record for
# some GLONASS satellites at start-up, ~130 s, and ~100 s after 11:30). Default tolerance (0.05).
add_test(NAME rtkrcv_rt_sat_usage_check
    COMMAND ${Python3_EXECUTABLE} ${_CHECK_SAT_USAGE}
        ${CMAKE_BINARY_DIR}/out_rtkrcv_rt.stat
        ${CMAKE_BINARY_DIR}/out_malib_ppp_twin.pos.stat
        --require-code
)
set_tests_properties(rtkrcv_rt_sat_usage_check PROPERTIES
    FIXTURES_REQUIRED "rtkrcv_rt_out;malib_ppp_twin_out"
    LABELS  "regression;realtime"
)

# ── rtkrcv RT CLAS PPP-RTK dual-channel regression ────────────────────────────
# Replays BINEX obs + 2-channel CLAS L6 via rtkrcv at x10 speed.
# Stream 2 (base slot) carries L6 ch2; stream 3 carries L6 ch1.
# Uses line-count threshold (≥90% of reference) for pass/fail.
#
# The conf ships with l6_merge = 1 (#309); this run pins it back to 0 so the
# single-channel real-time path (engine on ch0 only) keeps its own regression,
# which is also what ref_L6_2CH_RT.nmea was recorded under.  The merge-enabled
# run is rtkrcv_rt_clas_2ch_merge below.
add_test(NAME rtkrcv_rt_clas_2ch
    COMMAND bash ${_TESTCMAKE}/run_rtkrcv_test.sh
        $<TARGET_FILE:mrtk> run
        ${CMAKE_SOURCE_DIR}
        ${_CLSRTREFDATA}/ref_L6_2CH_RT.nmea
        10
        conf/claslib/rtkrcv_2ch.toml
        52006
        500
        ${CMAKE_BINARY_DIR}/out_rtkrcv_rt_clas_2ch_1ch.nmea
        "l6_merge=0"
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(rtkrcv_rt_clas_2ch PROPERTIES
    FIXTURES_REQUIRED claslib_data
    FIXTURES_SETUP    rtkrcv_rt_clas_2ch_out
    TIMEOUT           600
    LABELS            "regression;claslib;realtime"
)

# ── rtkrcv RT CLAS PPP-RTK dual-channel merge regression (#309) ───────────────
# Same replay with the shipped conf as-is, i.e. l6_merge = 1: both L6 transmit
# patterns feed the engine and are merged per satellite.
add_test(NAME rtkrcv_rt_clas_2ch_merge
    COMMAND bash ${_TESTCMAKE}/run_rtkrcv_test.sh
        $<TARGET_FILE:mrtk> run
        ${CMAKE_SOURCE_DIR}
        ${_CLSRTREFDATA}/ref_L6_2CH_RT.nmea
        10
        conf/claslib/rtkrcv_2ch.toml
        52007
        500
        ${CMAKE_BINARY_DIR}/out_rtkrcv_rt_clas_2ch_merge.nmea
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(rtkrcv_rt_clas_2ch_merge PROPERTIES
    FIXTURES_REQUIRED claslib_data
    FIXTURES_SETUP    rtkrcv_rt_clas_2ch_merge_out
    TIMEOUT           600
    LABELS            "regression;claslib;realtime"
)

# Sensitivity guard: the merged run must use satellites the single-channel run
# cannot see.  Position RMS is useless as the discriminator here — real-time
# replay scatters 3.0 cm 3D RMS between two identical runs, while merge moves
# the solution only 4.5-4.8 cm — so this compares the mean GGA satellite count
# over fixed epochs instead, which is structural rather than timing-dependent:
# measured 14.59 (single-channel) vs 15.56-15.63 (merged), i.e. +0.97, with
# +-0.07 spread across repeats, and it stays valid even in a run that loses
# fix for a while.  Threshold 0.5 keeps ~2x headroom.
add_test(NAME rtkrcv_rt_clas_2ch_merge_nsat_check
    COMMAND ${Python3_EXECUTABLE} -c "
import statistics, sys
def mean_nsat(path):
    ns=[]
    for line in open(path):
        if line.startswith(('$GNGGA','$GPGGA')):
            f=line.split(',')
            if len(f)>=10 and f[6]=='4':
                ns.append(int(f[7]))
    assert len(ns)>=1000, f'{path}: too few fixed epochs ({len(ns)})'
    return statistics.mean(ns)
one=mean_nsat(sys.argv[1]); both=mean_nsat(sys.argv[2])
print(f'mean satellites per fixed epoch: single-channel={one:.3f} merged={both:.3f} delta={both-one:+.3f}')
assert both-one>=0.5, f'merge added only {both-one:+.3f} satellites (expected >= 0.5)'
print('OK: dual-channel merge adds satellites')
"
        ${CMAKE_BINARY_DIR}/out_rtkrcv_rt_clas_2ch_1ch.nmea
        ${CMAKE_BINARY_DIR}/out_rtkrcv_rt_clas_2ch_merge.nmea
)
set_tests_properties(rtkrcv_rt_clas_2ch_merge_nsat_check PROPERTIES
    FIXTURES_REQUIRED "rtkrcv_rt_clas_2ch_out;rtkrcv_rt_clas_2ch_merge_out;claslib_data"
    LABELS            "regression;claslib;realtime"
)

# Position and fix rate of the merged replay, as rtkrcv_rt_clas_abs_check.
# Measured 2026-12-06 on a 12-core Mac, undisturbed / disturbed replay:
# 1 sigma 6.3 / 6.4 cm, 95 % 7.2 / 7.5 cm, fix rate 98.53 / 97.69 %.
add_test(NAME rtkrcv_rt_clas_2ch_merge_abs_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA_ABS}
        --f5 ${_F5_0627}
        --date 2025/06/06
        --tolerance 0.120
        --min-epochs 3240
        --min-fix-rate 90
        --max-error 30
        ${CMAKE_BINARY_DIR}/out_rtkrcv_rt_clas_2ch_merge.nmea
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(rtkrcv_rt_clas_2ch_merge_abs_check PROPERTIES
    FIXTURES_REQUIRED "rtkrcv_rt_clas_2ch_merge_out;claslib_data"
    LABELS            "absolute;claslib;realtime"
)

# ── rtkrcv RT CLAS lost subframe 1 (#406) ─────────────────────────────────────
# Same replay as rtkrcv_rt_clas from 16:40 GPST, with subframe 1 (mask, orbit,
# clock, global code bias) of every 300 s frame zero-filled in the L6 file. The
# check gates Single after each loss and requires Fix again by T+70 s.
# With the L6 tags in step with the observations (#515) a loss costs 0 s of
# Single, and 17 s without the #406 fix (36 s, no re-Fix, under the old tags
# that lagged 20 s); --max-single 8 sits between the two.
set(_SF1GAP_DIR ${CMAKE_BINARY_DIR}/tests/data/clas_sf1gap)
add_test(NAME rtkrcv_rt_clas_sf1gap_setup
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/make_clas_sf1_gap.py
        --l6 ${_CLSDATA}/2019239Q.l6
        --out-dir ${_SF1GAP_DIR}
        --conf ${CMAKE_SOURCE_DIR}/conf/claslib/rtkrcv.toml
        --period 300 --offset 2400
)
set_tests_properties(rtkrcv_rt_clas_sf1gap_setup PROPERTIES
    FIXTURES_REQUIRED claslib_data
    FIXTURES_SETUP    clas_sf1gap
    LABELS            "regression;claslib;realtime"
)
add_test(NAME rtkrcv_rt_clas_sf1gap
    COMMAND bash ${_TESTCMAKE}/run_rtkrcv_test.sh
        $<TARGET_FILE:mrtk> run
        ${CMAKE_SOURCE_DIR}
        3000
        10
        ${_SF1GAP_DIR}/rtkrcv_sf1gap.toml
        52017
        300
        ${CMAKE_BINARY_DIR}/out_rtkrcv_rt_clas_sf1gap.nmea
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(rtkrcv_rt_clas_sf1gap PROPERTIES
    FIXTURES_REQUIRED "claslib_data;clas_sf1gap"
    FIXTURES_SETUP    rtkrcv_rt_clas_sf1gap_out
    TIMEOUT           400
    LABELS            "regression;claslib;realtime"
)
add_test(NAME rtkrcv_rt_clas_sf1gap_check
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_clas_sf1_gap.py
        ${CMAKE_BINARY_DIR}/out_rtkrcv_rt_clas_sf1gap.nmea
        --period 300 --max-single 8 --min-events 2
)
set_tests_properties(rtkrcv_rt_clas_sf1gap_check PROPERTIES
    FIXTURES_REQUIRED "rtkrcv_rt_clas_sf1gap_out;claslib_data"
    LABELS            "regression;claslib;realtime"
)

# ── rtkrcv RT CLAS with an RTCM3 rover (#365) ─────────────────────────────────
# Same replay as rtkrcv_rt_clas with the BINEX rover converted to RTCM3 MSM7 by
# `mrtk relay` at setup. An RTCM3 rover's time advances in rtcm[0]; raw[0]
# stays at the start time. The CLAS L6 rate limit read raw[0], so it held L6
# once L6 ran 60 s ahead of the start and the corrections aged out: Fix 55 (all
# in the first 100 s) / Single 3539 of 3599, 2D 95% 122 cm. With the fix: Fix
# 3553 / Single 41, the same as the BINEX rover, 2D 95% 4.56 cm (BINEX
# 4.55 cm). Gate = the claslib_ppp_rtk_abs_check tolerance.
set(_CLSRTCM3_DIR ${CMAKE_BINARY_DIR}/tests/data/clas_rtcm3)
add_test(NAME rtkrcv_rt_clas_rtcm3_setup
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/make_clas_rtcm3_rover.py
        --mrtk $<TARGET_FILE:mrtk>
        --bnx ${_CLSDATA}/0627239Q.bnx
        --conf ${CMAKE_SOURCE_DIR}/conf/claslib/rtkrcv.toml
        --out-dir ${_CLSRTCM3_DIR}
)
set_tests_properties(rtkrcv_rt_clas_rtcm3_setup PROPERTIES
    FIXTURES_REQUIRED claslib_data
    FIXTURES_SETUP    clas_rtcm3
    TIMEOUT           180
    LABELS            "regression;claslib;realtime"
)
add_test(NAME rtkrcv_rt_clas_rtcm3
    COMMAND bash ${_TESTCMAKE}/run_rtkrcv_test.sh
        $<TARGET_FILE:mrtk> run
        ${CMAKE_SOURCE_DIR}
        ${_CLSRTREFDATA}/rtkrcv_clas_ref.nmea
        10
        ${_CLSRTCM3_DIR}/rtkrcv_clas_rtcm3.toml
        52023
        500
        ${CMAKE_BINARY_DIR}/out_rtkrcv_rt_clas_rtcm3.nmea
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(rtkrcv_rt_clas_rtcm3 PROPERTIES
    FIXTURES_REQUIRED "claslib_data;clas_rtcm3"
    FIXTURES_SETUP    rtkrcv_rt_clas_rtcm3_out
    TIMEOUT           600
    LABELS            "regression;claslib;realtime"
)
add_test(NAME rtkrcv_rt_clas_rtcm3_abs_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA_ABS}
        --f5 ${_F5_0627_2019}
        --date 2019/08/27
        --tolerance 0.090
        --min-epochs 3240
        --min-fix-rate 90
        --max-error 30
        ${CMAKE_BINARY_DIR}/out_rtkrcv_rt_clas_rtcm3.nmea
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(rtkrcv_rt_clas_rtcm3_abs_check PROPERTIES
    FIXTURES_REQUIRED "rtkrcv_rt_clas_rtcm3_out;claslib_data"
    LABELS            "absolute;claslib;realtime"
)

# ── rtkrcv rover epochs with no observations (#382) ───────────────────────────
# Dataset rtksvr_empty-v1 (release asset of h-shiono/mrtklib-data, #386):
# FUET284f_200s.sbf, whose rover epochs at TOW 21399-21448 decode with no
# observations; provenance in tests/data/rtksvr_empty/README.md. PPP-RTK
# settings without corrections (Single). Before the fix each empty epoch
# reached rtkpos() and was written again under the time of TOW 21398
# (05:56:20 UTC, 51 GGA). The gap is 05:56:21-05:57:10 UTC.
set(_EMPTYDATA ${CMAKE_BINARY_DIR}/tests/data/rtksvr_empty)
mrtk_dataset_setup_test(rtksvr_empty_setup rtksvr_empty-v1 ${_EMPTYDATA})
set_tests_properties(rtksvr_empty_setup PROPERTIES
    FIXTURES_SETUP rtksvr_empty_data
    LABELS         "regression;realtime"
)
set(EMPTY_ROVER ${_EMPTYDATA}/FUET284f_200s.sbf)
configure_file(${CMAKE_SOURCE_DIR}/tests/data/rtksvr_empty/rtkrcv_empty_epoch.toml.in
    ${CMAKE_BINARY_DIR}/rtksvr_empty/rtkrcv_empty_epoch.toml @ONLY)
add_test(NAME rtkrcv_rt_empty_epoch
    COMMAND bash ${_TESTCMAKE}/run_rtkrcv_test.sh
        $<TARGET_FILE:mrtk> run
        ${CMAKE_SOURCE_DIR}
        100
        10
        ${CMAKE_BINARY_DIR}/rtksvr_empty/rtkrcv_empty_epoch.toml
        52022
        120
        ${CMAKE_BINARY_DIR}/out_rtkrcv_rt_empty_epoch.nmea
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(rtkrcv_rt_empty_epoch PROPERTIES
    FIXTURES_REQUIRED rtksvr_empty_data
    FIXTURES_SETUP    rtkrcv_rt_empty_epoch_out
    TIMEOUT           200
    LABELS            "regression;realtime"
)
add_test(NAME rtkrcv_rt_empty_epoch_check
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_rtksvr_empty_epoch.py
        ${CMAKE_BINARY_DIR}/out_rtkrcv_rt_empty_epoch.nmea
        --gap-start 21381 --gap-end 21430
)
set_tests_properties(rtkrcv_rt_empty_epoch_check PROPERTIES
    FIXTURES_REQUIRED rtkrcv_rt_empty_epoch_out
    LABELS            "regression;realtime"
)

# ── rtkrcv CLAS through the DGS input (#570) ──────────────────────────────────
# Dataset ma10p_dgs-v1 (release asset of h-shiono/mrtklib-data, #386): DATAGNSS
# MA-10P, D10P RTCM3 rover + QZS-6C DGS L6D, 5 min cut with time tags;
# provenance in tests/data/ma10p_dgs/README.md. Covers format = "dgs" in
# mrtk run (frames reach the CLAS engine); gates on behaviour, not accuracy,
# which the rtkrcv_rt_clas* tests guard. Measured: Fix / Float / Single
# 285 / 5 / 11, first Fix after 16 s; without the L6 path the run stays Single.
set(_DGSDATA ${CMAKE_BINARY_DIR}/tests/data/ma10p_dgs)
mrtk_dataset_setup_test(ma10p_dgs_setup ma10p_dgs-v1 ${_DGSDATA})
set_tests_properties(ma10p_dgs_setup PROPERTIES
    FIXTURES_SETUP ma10p_dgs_data
    LABELS         "regression;claslib"
)
configure_file(${CMAKE_SOURCE_DIR}/tests/data/ma10p_dgs/rtkrcv_dgs_clas.toml.in
    ${CMAKE_BINARY_DIR}/ma10p_dgs/rtkrcv_dgs_clas.toml @ONLY)
add_test(NAME rtkrcv_rt_dgs_clas
    COMMAND bash ${_TESTCMAKE}/run_rtkrcv_test.sh
        $<TARGET_FILE:mrtk> run
        ${CMAKE_SOURCE_DIR}
        300
        10
        ${CMAKE_BINARY_DIR}/ma10p_dgs/rtkrcv_dgs_clas.toml
        52025
        120
        ${CMAKE_BINARY_DIR}/out_rtkrcv_rt_dgs_clas.pos
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(rtkrcv_rt_dgs_clas PROPERTIES
    FIXTURES_REQUIRED "claslib_data;ma10p_dgs_data"
    FIXTURES_SETUP    rtkrcv_rt_dgs_clas_out
    TIMEOUT           200
    LABELS            "regression;claslib;realtime"
)
add_test(NAME rtkrcv_rt_dgs_clas_check
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_dgs_replay.py
        ${CMAKE_BINARY_DIR}/out_rtkrcv_rt_dgs_clas.pos
        --min-epochs 270 --first-fix 60 --min-fix 200
)
set_tests_properties(rtkrcv_rt_dgs_clas_check PROPERTIES
    FIXTURES_REQUIRED rtkrcv_rt_dgs_clas_out
    LABELS            "regression;claslib;realtime"
)

# MA-10P post-processing (#585): the 30 min of D203329g through mrtk l6extract
# (DGS, PRN 194) and mrtk convert (RTCM3), then conf/claslib/rnx2rtkp_ma10p.toml
# with no frequency keys. Before #535 the post-processing slot layout put GPS /
# QZSS L5 in slot 2 while the default frequency pair read slot 1, so GPS and
# QZSS ran on L1 alone and fixed 0.3-2 m off (2D 95 % 36 cm). The window ends
# at 06:30:00: all paths lose the fix in the last 6 min of the capture
# (docs/hardware/clas-ma10p.md). Measured: Fix 99.65 %, 2D 1 sigma / 95 %
# 5.9 / 7.4 cm vs the antenna position given by the vendor; tolerance 2D 15 cm.
set(_MA10P_POST ${CMAKE_BINARY_DIR}/ma10p_dgs/post)
# l6extract does not create the output directory and exits 0 when it cannot
# write, so the directory is made here (convert may run later).
add_test(NAME ma10p_dgs_extract
    COMMAND bash -c "mkdir -p \"$2\" && \"$0\" l6extract -in \"$1\" -o \"$2/d203\""
        $<TARGET_FILE:mrtk> ${_DGSDATA}/D203329g_30m.dgs ${_MA10P_POST}
)
set_tests_properties(ma10p_dgs_extract PROPERTIES
    FIXTURES_REQUIRED ma10p_dgs_data
    FIXTURES_SETUP    ma10p_dgs_post
    TIMEOUT           60
    LABELS            "regression;claslib"
)
add_test(NAME ma10p_dgs_convert
    COMMAND $<TARGET_FILE:mrtk> convert -r rtcm3 -tr 2026/11/25 06:06:00
        -o ${_MA10P_POST}/d203.obs -n ${_MA10P_POST}/d203.nav ${_DGSDATA}/D203329g_30m.rtcm3
)
set_tests_properties(ma10p_dgs_convert PROPERTIES
    FIXTURES_REQUIRED ma10p_dgs_data
    FIXTURES_SETUP    ma10p_dgs_post
    TIMEOUT           60
    LABELS            "regression;claslib"
)
add_test(NAME claslib_ppp_rtk_ma10p
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/claslib/rnx2rtkp_ma10p.toml
        -te 2026/11/25 06:30:00
        -o ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_ma10p.nmea
        ${_MA10P_POST}/d203.obs ${_MA10P_POST}/d203.nav ${_MA10P_POST}/d203.194.l6d
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ppp_rtk_ma10p PROPERTIES
    FIXTURES_REQUIRED "claslib_data;ma10p_dgs_data;ma10p_dgs_post"
    TIMEOUT           120
    LABELS            "regression;claslib;ppp-rtk"
)
add_test(NAME claslib_ppp_rtk_ma10p_abs_check
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/compare_nmea_abs.py
        --llh 34.691885173,135.545748367,50.6173 --tolerance 0.15
        --min-epochs 1370
        ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_ma10p.nmea
)
set_tests_properties(claslib_ppp_rtk_ma10p_abs_check PROPERTIES
    DEPENDS           claslib_ppp_rtk_ma10p
    LABELS            "regression;claslib;ppp-rtk;absolute"
)

# ═══════════════════════════════════════════════════════════════════════════════
# Tier 3 tests — position scatter (precision)
# ═══════════════════════════════════════════════════════════════════════════════
# No external reference is required.  The session centroid is computed from
# the solutions themselves, and 1σ (68th pctile) and 95% horizontal scatter
# must stay within the tolerance.  These catch gross regressions that leave
# the engine producing scattered or single-point solutions.
#
# Scatter checks are applied to the outputs already produced by Tier-1 runs:
#
#   madocalib_ppp_scatter
#       MIZU RINEX obs + MADOCA L6E (DOY 091 / 2025-04-01)  → MADOCA-PPP
#       Actual:  1σ=7.4 cm  95%=11.2 cm  (skip-epochs=30, fix-only)
#       Tolerance: 0.150 m  (≈2× actual)
#
#   claslib_ppp_rtk_2ch_scatter
#       0627 BINEX obs + dual-channel CLAS L6D (DOY 157 / 2025-06-06) → CLAS PPP-RTK
#       Actual:  1σ=2.1 cm  95%=3.8 cm  (skip-epochs=20, fix-only; 2026-12-06)
#       Tolerance: 0.100 m  (≈2.6× actual 95th; was 0.400 m, from the
#       1σ=5.8 cm / 95%=25.2 cm measured at ~88% fix rate)
#
# NOTE: Original cross-engine design (0627 obs → MADOCA-PPP; MIZU obs → CLAS
# PPP-RTK) required correction data from the same date as the observations.
# The prepared L6 files (2025157U.l6, 2025091A.{204,206}.l6) use a newer
# QZSS L6 encoding (MADOCA-PPPv2 / port-indexed format) that MRTKLIB does not
# yet decode.  Providing L6 data in the same format as 2025157U_ch{1,2}.l6
# (satellite-PRN-indexed, type-byte 0xA9/0xA3) would unblock those tests.

# ── madocalib_ppp_scatter ─────────────────────────────────────────────────────
add_test(NAME madocalib_ppp_scatter
    COMMAND ${Python3_EXECUTABLE} ${_CHECK_SCATTER}
        --tolerance 0.150
        --skip-epochs 30
        --fix-only
        ${CMAKE_BINARY_DIR}/out_madocalib_ppp.pos
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(madocalib_ppp_scatter PROPERTIES
    DEPENDS           madocalib_ppp
    FIXTURES_REQUIRED madocalib_data
    LABELS            "tier3;scatter;madocalib"
)

# ── claslib_ppp_rtk_2ch_scatter ───────────────────────────────────────────────
add_test(NAME claslib_ppp_rtk_2ch_scatter
    COMMAND ${Python3_EXECUTABLE} ${_CHECK_SCATTER}
        --tolerance 0.100
        --skip-epochs 20
        --fix-only
        ${CMAKE_BINARY_DIR}/out_claslib_ppp_rtk_2ch.nmea
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(claslib_ppp_rtk_2ch_scatter PROPERTIES
    DEPENDS           claslib_ppp_rtk_2ch
    FIXTURES_REQUIRED claslib_data
    LABELS            "tier3;scatter;claslib"
)

# ─────────────────────────────────────────────────────────────────────────────
# IGS-products conventional float PPP  (correction = igs, #130)
# Source: GSI GEONET station 3034 (FUJISAWA), 2026-01-21, 2 h window, GPS+GAL.
# Validated against the published GSI F5 daily coordinate (RTKLIB-independent).
# Test data archive: tests/data/igs/igs_testdata.tar.gz
# ─────────────────────────────────────────────────────────────────────────────
set(_IGSDATA ${CMAKE_SOURCE_DIR}/tests/data/igs)

add_test(NAME igs_setup
    COMMAND bash -c "tar xzf ${_IGSDATA}/igs_testdata.tar.gz -C ${_IGSDATA}"
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igs_setup PROPERTIES
    FIXTURES_SETUP  igs_data
    TIMEOUT         30
    LABELS          "regression;igs;ppp"
)

add_test(NAME igs_cleanup
    COMMAND bash -c "rm -f \
        ${_IGSDATA}/30340210.26o \
        ${_IGSDATA}/BRDC00IGS_2026021_GE.rnx \
        ${_IGSDATA}/COD0MGXFIN_2026021_05M_ORB.SP3 \
        ${_IGSDATA}/COD0MGXFIN_2026021_30S_CLK.CLK \
        ${_IGSDATA}/COD0MGXFIN_2026021_01D_OSB.BIA \
        ${_IGSDATA}/igs20_trim.atx \
        ${_IGSDATA}/93034.26.pos"
)
set_tests_properties(igs_cleanup PROPERTIES
    FIXTURES_CLEANUP igs_data
    LABELS           "regression;igs;ppp"
)
# utest_t_preceph reads the satellite antenna offsets from igs20_trim.atx.
set_tests_properties(utest_t_preceph PROPERTIES
    FIXTURES_REQUIRED igs_data
)

# The RINEX header of 3034 names the antenna TRM159900.00 GSI6, which has no
# IGS calibration. The shipped configs take the type from the header
# (type = "*"), and searchpcv() then falls back to the first receiver_atx
# entry of the same antenna name. This overlay pins NONE so that the tests do
# not depend on the entry order (#619). igs_ppp runs without it, so that
# igs_ppp_check guards the shipped default: the two give identical outputs.
set(_IGS_3034_ANTENNA ${CMAKE_SOURCE_DIR}/tests/cmake/igs_3034_antenna.toml)

# ── rnx2rtkp conventional IGS float PPP ──────────────────────────────────────
add_test(NAME igs_ppp
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/igs/rnx2rtkp_ppp.toml
        -ts 2026/01/21 0:00:00 -te 2026/01/21 2:00:00
        -o ${CMAKE_BINARY_DIR}/out_igs_ppp.pos
        ${_IGSDATA}/30340210.26o
        ${_IGSDATA}/BRDC00IGS_2026021_GE.rnx
        ${_IGSDATA}/COD0MGXFIN_2026021_05M_ORB.SP3
        ${_IGSDATA}/COD0MGXFIN_2026021_30S_CLK.CLK
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igs_ppp PROPERTIES
    FIXTURES_REQUIRED igs_data
    TIMEOUT           180
    LABELS            "regression;igs;ppp"
)

# ── absolute-accuracy check vs published GSI F5 coordinate ────────────────────
# The float IFLC solution is the one 3034 check that sees the receiver antenna
# model: 3D 95% 0.76 cm with it, 8.25 cm without (#619). Tolerance 0.05 m.
# igs_ppp uses the shipped config alone (type = "*"), so this check fails if
# the receiver antenna type is removed from conf/igs/rnx2rtkp_ppp.toml.
add_test(NAME igs_ppp_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS_ABS}
        --f5 ${_IGSDATA}/93034.26.pos
        --date 2026/01/21
        --tolerance 0.05
        --skip-epochs 30
        --min-epochs 200
        ${CMAKE_BINARY_DIR}/out_igs_ppp.pos
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igs_ppp_check PROPERTIES
    DEPENDS           igs_ppp
    FIXTURES_REQUIRED igs_data
    LABELS            "absolute;igs;ppp"
)

# ── IGS-products integer PPP-AR (#142) ───────────────────────────────────────
# Uncombined measurement model + Bias-SINEX OSB phase biases. Two variants:
#   igs_pppar_gps : GPS-only -- guards the uncombined OSB path and the
#                   dual-frequency AR cascade (no EWL ambiguity); accuracy only,
#                   since 6 satellites are too few for reliable narrow-lane fix.
#   igs_pppar_ge  : GPS+Galileo -- asserts a real integer-fix rate (Q=1).
# The three GPS-only accuracy tests de-weight the semi-codeless C2W code
# (semicodeless_code_factor, #616); with equal C1C/C2W weights the WL-only
# output is ~5 cm off on the sparse Fujisawa geometry. igs_pppar_ge and the
# shipped configs keep the default (1.0, upstream-identical).
# The GPS-only checks skip the first 30 min (60 epochs): with 6 satellites the
# float Up is about -19 cm until the 7th satellite rises at 00:30 and the
# narrow-lane fixes (TTFF 1830 s). Without the receiver antenna model (#619) a
# +9 cm antenna error cancelled half of it and skip 30 passed (95% 11.5 cm);
# with the model skip 30 gives 20 cm and skip 60 gives 10.0-10.2 cm. That is at
# a code/phase ratio of 100; igs_pppar_gps gives 4.3 cm since its config uses 200
# (#621), the two receiver-bias configs keep 100.
set(_IGS_GPS_SEMICODELESS ${CMAKE_SOURCE_DIR}/tests/cmake/igs_pppar_semicodeless.toml)
add_test(NAME igs_pppar_gps
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/igs/rnx2rtkp_igspppar_gps.toml
        -k ${_IGS_GPS_SEMICODELESS}
        -k ${_IGS_3034_ANTENNA}
        -ts 2026/01/21 0:00:00 -te 2026/01/21 2:00:00
        -o ${CMAKE_BINARY_DIR}/out_igs_pppar_gps.pos
        ${_IGSDATA}/30340210.26o
        ${_IGSDATA}/BRDC00IGS_2026021_GE.rnx
        ${_IGSDATA}/COD0MGXFIN_2026021_05M_ORB.SP3
        ${_IGSDATA}/COD0MGXFIN_2026021_30S_CLK.CLK
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igs_pppar_gps PROPERTIES
    FIXTURES_REQUIRED igs_data
    TIMEOUT           180
    LABELS            "regression;igs;ppp;pppar"
)

add_test(NAME igs_pppar_gps_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS_ABS}
        --f5 ${_IGSDATA}/93034.26.pos
        --date 2026/01/21
        --tolerance 0.15
        --skip-epochs 60
        --min-epochs 170
        ${CMAKE_BINARY_DIR}/out_igs_pppar_gps.pos
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igs_pppar_gps_check PROPERTIES
    DEPENDS           igs_pppar_gps
    FIXTURES_REQUIRED igs_data
    LABELS            "absolute;igs;ppp;pppar"
)

add_test(NAME igs_pppar_ge
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/igs/rnx2rtkp_igspppar.toml
        -k ${_IGS_3034_ANTENNA}
        -ts 2026/01/21 0:00:00 -te 2026/01/21 2:00:00
        -o ${CMAKE_BINARY_DIR}/out_igs_pppar_ge.pos
        ${_IGSDATA}/30340210.26o
        ${_IGSDATA}/BRDC00IGS_2026021_GE.rnx
        ${_IGSDATA}/COD0MGXFIN_2026021_05M_ORB.SP3
        ${_IGSDATA}/COD0MGXFIN_2026021_30S_CLK.CLK
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igs_pppar_ge PROPERTIES
    FIXTURES_REQUIRED igs_data
    TIMEOUT           180
    LABELS            "regression;igs;ppp;pppar"
)

# integer-fix assertion: GPS+GAL resolves narrow-lane (Q=1). 100 % of the
# epochs after --skip-epochs since the satellite PCO fix (#613); the floor was
# 10 % until #671, from the ~31 % observed before it.
add_test(NAME igs_pppar_ge_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS_ABS}
        --f5 ${_IGSDATA}/93034.26.pos
        --date 2026/01/21
        --tolerance 0.15
        --skip-epochs 30
        --min-fix-rate 90
        --min-epochs 200
        ${CMAKE_BINARY_DIR}/out_igs_pppar_ge.pos
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igs_pppar_ge_check PROPERTIES
    DEPENDS           igs_pppar_ge
    FIXTURES_REQUIRED igs_data
    LABELS            "absolute;igs;ppp;pppar"
)

# Same case with -ts only (#475): the Bias-SINEX of [files] bias_sinex was
# loaded only when both -ts and -te were given, so this run never fixed (Q=1 0%).
add_test(NAME igs_pppar_ge_tsonly
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/igs/rnx2rtkp_igspppar.toml
        -k ${_IGS_3034_ANTENNA}
        -ts 2026/01/21 0:00:00
        -o ${CMAKE_BINARY_DIR}/out_igs_pppar_ge_tsonly.pos
        ${_IGSDATA}/30340210.26o
        ${_IGSDATA}/BRDC00IGS_2026021_GE.rnx
        ${_IGSDATA}/COD0MGXFIN_2026021_05M_ORB.SP3
        ${_IGSDATA}/COD0MGXFIN_2026021_30S_CLK.CLK
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igs_pppar_ge_tsonly PROPERTIES
    FIXTURES_REQUIRED igs_data
    TIMEOUT           180
    LABELS            "regression;igs;ppp;pppar"
)

add_test(NAME igs_pppar_ge_tsonly_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS_ABS}
        --f5 ${_IGSDATA}/93034.26.pos
        --date 2026/01/21
        --tolerance 0.15
        --skip-epochs 30
        --min-fix-rate 90
        --min-epochs 210
        ${CMAKE_BINARY_DIR}/out_igs_pppar_ge_tsonly.pos
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igs_pppar_ge_tsonly_check PROPERTIES
    DEPENDS           igs_pppar_ge_tsonly
    FIXTURES_REQUIRED igs_data
    LABELS            "absolute;igs;ppp;pppar"
)

# Same case with a Bias-SINEX that gives Galileo only the C / Q codes (C1C,
# C5Q, L1C, L5Q), while 3034 (Trimble) logs C1X / C5X. The OSB was looked up
# by the observed code only, so Galileo had no phase bias and the run fixed on
# GPS alone (Q=1 40.8 % after 30 epochs). The OSB of another code of the same
# signal is now taken (component <-> combined, as the HAS path, #473): 100 %.
# Real products give one tracking mode per signal, e.g. GFZ MGEX: Galileo X only.
add_test(NAME igs_pppar_ge_cqbias
    COMMAND bash -c "awk '!($1==\"OSB\" && $3 ~ /^E/ && $4 ~ /X$/)' \
        ${_IGSDATA}/COD0MGXFIN_2026021_01D_OSB.BIA > ${CMAKE_BINARY_DIR}/igs_pppar_ge_cqbias.BIA && \
        printf '[files]\\nbias_sinex = \"%s\"\\n' ${CMAKE_BINARY_DIR}/igs_pppar_ge_cqbias.BIA \
        > ${CMAKE_BINARY_DIR}/igs_pppar_ge_cqbias.toml && \
        $<TARGET_FILE:mrtk> post \
        -k ${CMAKE_SOURCE_DIR}/conf/igs/rnx2rtkp_igspppar.toml \
        -k ${CMAKE_BINARY_DIR}/igs_pppar_ge_cqbias.toml \
        -ts 2026/01/21 0:00:00 -te 2026/01/21 2:00:00 \
        -o ${CMAKE_BINARY_DIR}/out_igs_pppar_ge_cqbias.pos \
        ${_IGSDATA}/30340210.26o \
        ${_IGSDATA}/BRDC00IGS_2026021_GE.rnx \
        ${_IGSDATA}/COD0MGXFIN_2026021_05M_ORB.SP3 \
        ${_IGSDATA}/COD0MGXFIN_2026021_30S_CLK.CLK \
        2> ${CMAKE_BINARY_DIR}/out_igs_pppar_ge_cqbias.err"
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
# The replay is the setup of igs_pppar_ge_cqbias_out. DEPENDS would only
# order tests already selected, so `ctest -R igs_pppar_ge_cqbias_warning`
# alone would read a missing or old log (#659).
set_tests_properties(igs_pppar_ge_cqbias PROPERTIES
    FIXTURES_REQUIRED igs_data
    FIXTURES_SETUP    igs_pppar_ge_cqbias_out
    TIMEOUT           180
    LABELS            "regression;igs;ppp;pppar"
)

add_test(NAME igs_pppar_ge_cqbias_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS_ABS}
        --f5 ${_IGSDATA}/93034.26.pos
        --date 2026/01/21
        --tolerance 0.15
        --skip-epochs 30
        --min-fix-rate 80
        ${CMAKE_BINARY_DIR}/out_igs_pppar_ge_cqbias.pos
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igs_pppar_ge_cqbias_check PROPERTIES
    FIXTURES_REQUIRED "igs_data;igs_pppar_ge_cqbias_out"
    LABELS            "absolute;igs;ppp;pppar"
)

# the fallback is reported, once per satellite and code (the defect was silent).
# E02 is not in the 3034 window, so a count on that satellite stays 0. No
# warning line may repeat, whichever satellites are actually tracked.
add_test(NAME igs_pppar_ge_cqbias_warning
    COMMAND bash -c "grep -q 'warning : Bias-SINEX has no phase bias L1X for E[0-9]*, the bias of L1C is used' \
        ${CMAKE_BINARY_DIR}/out_igs_pppar_ge_cqbias.err && \
        grep -q 'warning : Bias-SINEX has no code bias C5X for E[0-9]*, the bias of C5Q is used' \
        ${CMAKE_BINARY_DIR}/out_igs_pppar_ge_cqbias.err && \
        test -z \"$(grep -o 'warning : Bias-SINEX has no .* is used' \
        ${CMAKE_BINARY_DIR}/out_igs_pppar_ge_cqbias.err | sort | uniq -d)\""
)
set_tests_properties(igs_pppar_ge_cqbias_warning PROPERTIES
    FIXTURES_REQUIRED "igs_data;igs_pppar_ge_cqbias_out"
    LABELS            "regression;igs;ppp;pppar"
)

add_test(NAME shift_rinex_obs_selftest
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/shift_rinex_obs.py --selftest)
set_tests_properties(shift_rinex_obs_selftest PROPERTIES LABELS "utest")

# Same case with a receiver GPS-Galileo bias of ~53 m: 50 m added to every
# Galileo code and phase of 3034 (its own bias is ~3 m). With precise
# ephemerides the PPP clocks were initialized from the SPP GPS clock alone, so
# every Galileo prefit residual exceeded the 30 m innovation gate and the run
# fixed on GPS alone (Q=1 42 % after 30 epochs, 95 % 3D 28.7 cm). The SPP
# inter-system terms are now added (#521): 100 %, as without the shift.
add_test(NAME igs_pppar_ge_isb
    COMMAND bash -c "${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/shift_rinex_obs.py \
        ${_IGSDATA}/30340210.26o ${CMAKE_BINARY_DIR}/igs_pppar_ge_isb.obs --sys E --offset 50 && \
        $<TARGET_FILE:mrtk> post \
        -k ${CMAKE_SOURCE_DIR}/conf/igs/rnx2rtkp_igspppar.toml \
        -k ${_IGS_3034_ANTENNA} \
        -ts 2026/01/21 0:00:00 -te 2026/01/21 2:00:00 \
        -o ${CMAKE_BINARY_DIR}/out_igs_pppar_ge_isb.pos \
        ${CMAKE_BINARY_DIR}/igs_pppar_ge_isb.obs \
        ${_IGSDATA}/BRDC00IGS_2026021_GE.rnx \
        ${_IGSDATA}/COD0MGXFIN_2026021_05M_ORB.SP3 \
        ${_IGSDATA}/COD0MGXFIN_2026021_30S_CLK.CLK"
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igs_pppar_ge_isb PROPERTIES
    FIXTURES_REQUIRED igs_data
    FIXTURES_SETUP    igs_pppar_ge_isb_out
    TIMEOUT           180
    LABELS            "regression;igs;ppp;pppar"
)

add_test(NAME igs_pppar_ge_isb_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS_ABS}
        --f5 ${_IGSDATA}/93034.26.pos
        --date 2026/01/21
        --tolerance 0.15
        --skip-epochs 30
        --min-fix-rate 90
        --min-epochs 200
        ${CMAKE_BINARY_DIR}/out_igs_pppar_ge_isb.pos
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igs_pppar_ge_isb_check PROPERTIES
    FIXTURES_REQUIRED "igs_data;igs_pppar_ge_isb_out"
    LABELS            "absolute;igs;ppp;pppar"
)

# Observations every 120 s with a steady ionospheric change (#802): the L1
# delay of every GPS and Galileo satellite grows by 1 mm/s from the first
# epoch, so the geometry-free phase changes by 7.8 cm (GPS L1-L2) and 9.5 cm
# (Galileo E1-E5a) between two epochs. The geometry-free slip test compared
# that change with the 0.05 m threshold whatever the interval, reset every
# ambiguity at every epoch and never fixed (Q=1 0 %, 95 % 3D 2.16 m after 8
# epochs). It now removes the rate of the previous interval when both
# intervals are longer than 30 s: 100 %, 7.3 cm. At 30 s the change stays
# below the threshold, and the same input fixes before and after the change
# (100 %, 8.2 cm after 30 epochs).
add_test(NAME igs_pppar_ge_ti120
    COMMAND bash -c "${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/shift_rinex_obs.py \
        ${_IGSDATA}/30340210.26o ${CMAKE_BINARY_DIR}/igs_pppar_ge_ti120.obs --sys GE --iono-rate 0.001 && \
        $<TARGET_FILE:mrtk> post \
        -k ${CMAKE_SOURCE_DIR}/conf/igs/rnx2rtkp_igspppar.toml \
        -k ${_IGS_3034_ANTENNA} \
        -ts 2026/01/21 0:00:00 -te 2026/01/21 2:00:00 -ti 120 \
        -o ${CMAKE_BINARY_DIR}/out_igs_pppar_ge_ti120.pos \
        ${CMAKE_BINARY_DIR}/igs_pppar_ge_ti120.obs \
        ${_IGSDATA}/BRDC00IGS_2026021_GE.rnx \
        ${_IGSDATA}/COD0MGXFIN_2026021_05M_ORB.SP3 \
        ${_IGSDATA}/COD0MGXFIN_2026021_30S_CLK.CLK"
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igs_pppar_ge_ti120 PROPERTIES
    FIXTURES_REQUIRED igs_data
    FIXTURES_SETUP    igs_pppar_ge_ti120_out
    TIMEOUT           180
    LABELS            "regression;igs;ppp;pppar"
)

add_test(NAME igs_pppar_ge_ti120_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS_ABS}
        --f5 ${_IGSDATA}/93034.26.pos
        --date 2026/01/21
        --tolerance 0.15
        --skip-epochs 8
        --min-fix-rate 90
        --min-epochs 40
        ${CMAKE_BINARY_DIR}/out_igs_pppar_ge_ti120.pos
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igs_pppar_ge_ti120_check PROPERTIES
    FIXTURES_REQUIRED "igs_data;igs_pppar_ge_ti120_out"
    LABELS            "absolute;igs;ppp;pppar"
)

# ── receiver code bias coverage (#263) ───────────────────────────────────────
# The COD MGEX bias-sinex product used above has no station-level (receiver)
# OSB records, so nav->osb.rsatcb/rsyscb are never populated by the tests
# above -- the receiver code bias branch in corr_meas() is otherwise dead in
# CI. tests/data/igs/COD0MGXFIN_2026021_01D_OSB_recvbias.BIA is a small,
# permanently-tracked (not tar.gz-extracted) copy of the same product with
# added station-level entries for station "3034" (the RINEX MARKER NAME in
# 30340210.26o, auto-selected as prcopt.staname): a satellite-specific record
# for G03 and a system-wide GPS record covering the rest, exercising both the
# vrsatcb and vrsyscb fallback paths. Receiver OSB is applied, accuracy
# unaffected vs the plain igs_pppar_gps baseline.
add_test(NAME igs_pppar_gps_recvbias
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/igs/rnx2rtkp_igspppar_gps_recvbias.toml
        -k ${_IGS_GPS_SEMICODELESS}
        -k ${_IGS_3034_ANTENNA}
        -ts 2026/01/21 0:00:00 -te 2026/01/21 2:00:00
        -o ${CMAKE_BINARY_DIR}/out_igs_pppar_gps_recvbias.pos
        ${_IGSDATA}/30340210.26o
        ${_IGSDATA}/BRDC00IGS_2026021_GE.rnx
        ${_IGSDATA}/COD0MGXFIN_2026021_05M_ORB.SP3
        ${_IGSDATA}/COD0MGXFIN_2026021_30S_CLK.CLK
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igs_pppar_gps_recvbias PROPERTIES
    FIXTURES_REQUIRED igs_data
    TIMEOUT           180
    LABELS            "regression;igs;ppp;pppar"
)

add_test(NAME igs_pppar_gps_recvbias_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS_ABS}
        --f5 ${_IGSDATA}/93034.26.pos
        --date 2026/01/21
        --tolerance 0.15
        --skip-epochs 60
        --min-epochs 170
        ${CMAKE_BINARY_DIR}/out_igs_pppar_gps_recvbias.pos
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igs_pppar_gps_recvbias_check PROPERTIES
    DEPENDS           igs_pppar_gps_recvbias
    FIXTURES_REQUIRED igs_data
    LABELS            "absolute;igs;ppp;pppar"
)

# drop_uncorrected_code = true against the receiver-OSB fixture. The fixture
# supplies the L1/L2 receiver OSBs used by this regression; third-band C5X
# measurements without a satellite OSB are safely discarded without changing
# the selected L1/L2 solution. This confirms that enabling the gate preserves
# a fully usable L1/L2 PPP-AR solution (#263).
add_test(NAME igs_pppar_gps_recvbias_unbias
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/igs/rnx2rtkp_igspppar_gps_unbias.toml
        -k ${_IGS_GPS_SEMICODELESS}
        -k ${_IGS_3034_ANTENNA}
        -ts 2026/01/21 0:00:00 -te 2026/01/21 2:00:00
        -o ${CMAKE_BINARY_DIR}/out_igs_pppar_gps_unbias.pos
        ${_IGSDATA}/30340210.26o
        ${_IGSDATA}/BRDC00IGS_2026021_GE.rnx
        ${_IGSDATA}/COD0MGXFIN_2026021_05M_ORB.SP3
        ${_IGSDATA}/COD0MGXFIN_2026021_30S_CLK.CLK
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igs_pppar_gps_recvbias_unbias PROPERTIES
    FIXTURES_REQUIRED igs_data
    TIMEOUT           180
    LABELS            "regression;igs;ppp;pppar"
)

add_test(NAME igs_pppar_gps_recvbias_unbias_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS_ABS}
        --f5 ${_IGSDATA}/93034.26.pos
        --date 2026/01/21
        --tolerance 0.15
        --skip-epochs 60
        --min-epochs 170
        ${CMAKE_BINARY_DIR}/out_igs_pppar_gps_unbias.pos
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igs_pppar_gps_recvbias_unbias_check PROPERTIES
    DEPENDS           igs_pppar_gps_recvbias_unbias
    FIXTURES_REQUIRED igs_data
    LABELS            "absolute;igs;ppp;pppar"
)

# The standard COD product has no receiver OSBs. Layering the small unbias
# overlay onto the ordinary GPS-only PPP-AR config must reject every usable
# pseudorange. The checker asserts both satellite- and receiver-bias miss
# paths in the trace, so the gate cannot silently become a no-op.
add_test(NAME igs_pppar_gps_unbias_missing
    COMMAND $<TARGET_FILE:mrtk> post
        -x 4
        -k ${CMAKE_SOURCE_DIR}/conf/igs/rnx2rtkp_igspppar_gps.toml
        -k ${CMAKE_SOURCE_DIR}/conf/igs/rnx2rtkp_igspppar_unbias.toml
        -k ${_IGS_3034_ANTENNA}
        -ts 2026/01/21 0:00:00 -te 2026/01/21 2:00:00
        -o ${CMAKE_BINARY_DIR}/out_igs_pppar_gps_unbias_missing.pos
        ${_IGSDATA}/30340210.26o
        ${_IGSDATA}/BRDC00IGS_2026021_GE.rnx
        ${_IGSDATA}/COD0MGXFIN_2026021_05M_ORB.SP3
        ${_IGSDATA}/COD0MGXFIN_2026021_30S_CLK.CLK
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igs_pppar_gps_unbias_missing PROPERTIES
    FIXTURES_REQUIRED igs_data
    TIMEOUT           180
    LABELS            "regression;igs;ppp;pppar"
)

add_test(NAME igs_pppar_gps_unbias_missing_check
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_unbias_drop.py
        ${CMAKE_BINARY_DIR}/out_igs_pppar_gps_unbias_missing.pos
        ${CMAKE_BINARY_DIR}/out_igs_pppar_gps_unbias_missing.pos.trace
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igs_pppar_gps_unbias_missing_check PROPERTIES
    DEPENDS           igs_pppar_gps_unbias_missing
    FIXTURES_REQUIRED igs_data
    LABELS            "regression;igs;ppp;pppar"
)

# -----------------------------------------------------------------------------
# IGS-products iono-free float PPP on ECJ02 (#135, #476, #141)
# Source: ECJ02 u-blox raw log, 2026-05-01, first 1 h window.
# Reference coordinate: full-day static PPP median from the same raw log.
# Dataset igs_iflc-v1: provenance in tests/data/igs_iflc/README.md. The
# [files] paths of the config point into the dataset directory.
# -----------------------------------------------------------------------------
set(_IFLCDATA ${CMAKE_BINARY_DIR}/tests/data/igs_iflc)
mrtk_dataset_setup_test(igs_iflc_setup igs_iflc-v1 ${_IFLCDATA})
set_tests_properties(igs_iflc_setup PROPERTIES
    FIXTURES_SETUP  igs_iflc_data
    LABELS          "regression;igs;ppp;iflc"
)

set(_IFLC_CONF_IN ${CMAKE_SOURCE_DIR}/conf/igs/rnx2rtkp_iflc_fallback.toml)
set(_IFLC_CONF ${CMAKE_BINARY_DIR}/igs_iflc/rnx2rtkp_iflc_fallback.toml)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_IFLC_CONF_IN})
file(READ ${_IFLC_CONF_IN} _iflc_toml)
string(FIND "${_iflc_toml}" "\"./tests/data/igs/" _pos)
if(_pos EQUAL -1)
    message(FATAL_ERROR "${_IFLC_CONF_IN}: no ./tests/data/igs/ path to point at the dataset")
endif()
string(REPLACE "\"./tests/data/igs/" "\"${_IFLCDATA}/" _iflc_toml "${_iflc_toml}")
file(WRITE ${_IFLC_CONF} "${_iflc_toml}")
set(_IFLC_INPUTS
    ${_IFLCDATA}/ECJ02_26050100_01H.obs
    ${_IFLCDATA}/BRDM00DLR_S_20261210000_01D_MN.rnx
    ${_IFLCDATA}/COD0MGXFIN_20261210000_01D_05M_ORB.SP3
    ${_IFLCDATA}/COD0MGXFIN_20261210000_01D_30S_CLK.CLK)

add_test(NAME igs_iflc_ppp
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${_IFLC_CONF}
        -ts 2026/05/01 0:00:00 -te 2026/05/01 1:00:00
        -o ${CMAKE_BINARY_DIR}/out_igs_iflc_ppp.pos
        ${_IFLC_INPUTS}
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igs_iflc_ppp PROPERTIES
    FIXTURES_REQUIRED igs_iflc_data
    TIMEOUT           180
    LABELS            "regression;igs;ppp;iflc"
)

add_test(NAME igs_iflc_ppp_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS_ABS}
        --llh 35.666334193,139.792201653,59.8539
        --tolerance 0.20
        --min-epochs 113
        ${CMAKE_BINARY_DIR}/out_igs_iflc_ppp.pos
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igs_iflc_ppp_check PROPERTIES
    DEPENDS           igs_iflc_ppp
    FIXTURES_REQUIRED igs_iflc_data
    LABELS            "absolute;igs;ppp;iflc"
)

# Galileo-only on the same data (#476): the PPP clock state was initialized from
# the SPP GPS clock term, which is ~0 when SPP uses no GPS satellite. ECJ02 has
# a ~43 ms receiver clock bias, so every Galileo measurement was rejected and no
# epoch was output (the 3034 data of igs_pppar_* has ~8 ns and cannot catch it).
# Measured: 3D 1σ 8.1 cm / 95% 15.0 cm; tolerance 0.25 m (95% + ~10 cm).
add_test(NAME igs_iflc_ppp_gal
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${_IFLC_CONF}
        -k ${CMAKE_SOURCE_DIR}/conf/igs/rnx2rtkp_iflc_galileo.toml
        -ts 2026/05/01 0:00:00 -te 2026/05/01 1:00:00
        -y 1
        -o ${CMAKE_BINARY_DIR}/out_igs_iflc_ppp_gal.pos
        ${_IFLC_INPUTS}
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igs_iflc_ppp_gal PROPERTIES
    FIXTURES_REQUIRED igs_iflc_data
    FIXTURES_SETUP    igs_iflc_ppp_gal_out
    TIMEOUT           180
    LABELS            "regression;igs;ppp;iflc"
)

add_test(NAME igs_iflc_ppp_gal_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS_ABS}
        --llh 35.666334193,139.792201653,59.8539
        --tolerance 0.25
        --min-epochs 113
        ${CMAKE_BINARY_DIR}/out_igs_iflc_ppp_gal.pos
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igs_iflc_ppp_gal_check PROPERTIES
    DEPENDS           igs_iflc_ppp_gal
    FIXTURES_REQUIRED igs_iflc_data
    LABELS            "absolute;igs;ppp;iflc"
)

add_test(NAME compare_pos_abs_selftest
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS_ABS} --selftest)
set_tests_properties(compare_pos_abs_selftest PROPERTIES LABELS "utest")

add_test(NAME stat_clk_checker_selftest
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_stat_clk.py --selftest)
set_tests_properties(stat_clk_checker_selftest PROPERTIES LABELS "utest")

# $CLK of the status file holds the receiver clock of every system in use
# (#520). The record had the GPS and GLONASS states only: this Galileo-only run
# reported 0 with the initial standard deviation of 200 ns, not the Galileo
# clock. has296_ppp (GPS + Galileo) checks two clocks in one record.
add_test(NAME igs_iflc_ppp_gal_clk_check
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_stat_clk.py
        ${CMAKE_BINARY_DIR}/out_igs_iflc_ppp_gal.pos.stat
        --used E --unused G R C I J C2 --min-records 226
)
set_tests_properties(igs_iflc_ppp_gal_clk_check PROPERTIES
    FIXTURES_REQUIRED igs_iflc_ppp_gal_out
    LABELS            "regression;igs;ppp;iflc"
)

# GLONASS L1/L2 C/A added to the igs_iflc_ppp systems (#141). COD MGX has no
# satellite GLONASS OSB (station-satellite pairs only), and the float
# iono-free model does not read OSB anyway; the receiver code IFB of the F9P
# (iono-free code residuals about +0.8 m per frequency channel) is covered by
# the (0.6 m)^2 of VAR_GLO_IFB only. Measured, identical with Accelerate and the
# internal LU solver: 20.1 satellites (min 17), 3D 1σ 5.5 cm / 95% 7.9 cm
# (igs_iflc_ppp: 14.5 satellites, 7.5 / 11.5 cm). Without the GLONASS satellite
# antenna entries the result is 23.6 / 25.5 cm; tolerance 0.15 m catches that.
# It does not catch lost GLONASS satellites: with one left the run has 15.5
# satellites and 7.5 / 11.5 cm, so a mean of 18 satellites is gated as well.
add_test(NAME igs_iflc_ppp_glo
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${_IFLC_CONF}
        -k ${CMAKE_SOURCE_DIR}/conf/igs/rnx2rtkp_iflc_glonass.toml
        -ts 2026/05/01 0:00:00 -te 2026/05/01 1:00:00
        -y 1
        -o ${CMAKE_BINARY_DIR}/out_igs_iflc_ppp_glo.pos
        ${_IFLC_INPUTS}
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igs_iflc_ppp_glo PROPERTIES
    FIXTURES_REQUIRED igs_iflc_data
    FIXTURES_SETUP    igs_iflc_ppp_glo_out
    TIMEOUT           180
    LABELS            "regression;igs;ppp;iflc"
)

add_test(NAME igs_iflc_ppp_glo_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS_ABS}
        --llh 35.666334193,139.792201653,59.8539
        --tolerance 0.15
        --min-epochs 113
        --min-mean-ns 18
        ${CMAKE_BINARY_DIR}/out_igs_iflc_ppp_glo.pos
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igs_iflc_ppp_glo_check PROPERTIES
    FIXTURES_REQUIRED igs_iflc_ppp_glo_out
    LABELS            "absolute;igs;ppp;iflc"
)

# The GLONASS receiver clock is estimated in every record. BeiDou is in neither
# list: its clock is 0 in every record of this hour, with or without GLONASS.
add_test(NAME igs_iflc_ppp_glo_clk_check
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_stat_clk.py
        ${CMAKE_BINARY_DIR}/out_igs_iflc_ppp_glo.pos.stat
        --used G R E J --unused I --min-records 226
)
set_tests_properties(igs_iflc_ppp_glo_clk_check PROPERTIES
    FIXTURES_REQUIRED igs_iflc_ppp_glo_out
    LABELS            "regression;igs;ppp;iflc"
)

# Satellites used without a satellite antenna entry are named on stderr, once
# each (#797). The antenna file of the dataset holds every satellite in the
# solution, so the three runs above must name none.
set_tests_properties(igs_iflc_ppp igs_iflc_ppp_gal igs_iflc_ppp_glo PROPERTIES
    FAIL_REGULAR_EXPRESSION "no satellite antenna entry")

# With a trimmed copy the satellites named must be those $SAT reports as used.
# no_glo: no GLONASS entry; no_sat: receiver antennas only; no_file: none
# configured, no warning; rtk: relative mode (zero baseline) with the precise
# ephemeris.
set(_SATANT_POST -- $<TARGET_FILE:mrtk> post
    -k ${_IFLC_CONF} -k ${CMAKE_SOURCE_DIR}/conf/igs/rnx2rtkp_iflc_glonass.toml)
set(_SATANT_SPAN -ts 2026/05/01 0:00:00 -te 2026/05/01 1:00:00)
function(_satant_test name case)
    add_test(NAME igs_iflc_satant_${name}
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_satant_warning.py
            ${case} --atx ${_IFLCDATA}/igs20_iflc_trim.atx
            --work ${CMAKE_BINARY_DIR}/igs_iflc/satant_${name}
            ${_SATANT_POST} ${ARGN} ${_SATANT_SPAN} ${_IFLC_INPUTS}
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    )
    set_tests_properties(igs_iflc_satant_${name} PROPERTIES
        FIXTURES_REQUIRED igs_iflc_data
        TIMEOUT           60
        LABELS            "regression;igs;ppp;iflc"
    )
endfunction()
_satant_test(no_glo  --drop=R)
_satant_test(no_sat  --drop=all)
_satant_test(no_file --no-file)
_satant_test(rtk     --drop=R
    -k ${CMAKE_SOURCE_DIR}/tests/cmake/igs_iflc_zero_baseline.toml
    -l 35.666334193 139.792201653 59.8539
    ${_IFLCDATA}/ECJ02_26050100_01H.obs)

add_test(NAME has296_ppp_clk_check
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_stat_clk.py
        ${CMAKE_BINARY_DIR}/out_has296_ppp.pos.stat
        --used G E --unused R C I J C2 --min-records 3300
)
set_tests_properties(has296_ppp_clk_check PROPERTIES
    FIXTURES_REQUIRED has296_ppp_out
    LABELS            "regression;has;ppp"
)

# -----------------------------------------------------------------------------
# IGS-RTS float-PPP regression (#138): correction = "igs-rts"
# Source: AIRA00JPN (Aira, Japan, IGS) GPS+GAL, captured live 2026-05-22 from
# the CDDIS NTRIP caster: rover obs (AIRA MSM7), IGS combined RTCM-SSR
# (SSRA02IGS0, code-bias-only) and BKG broadcast eph (BCEP00BKG0); obs at 30 s.
# Reference coordinate: IGS final weekly SINEX (excerpt igsrts_aira.snx, AIRA
# estimate at 2026-05-06, ~2 weeks from the obs epoch), propagated to 2026-05-22.
# Receiver antenna TRM59800.00 SCIS PCV applied (igs20_aira.atx, the AIRA block
# from igs20.atx) — the real-time MSM RINEX carries no antenna name so it is set
# in the config. Result: 3D 1σ ~0.18 m / 95% ~0.33 m float — the expected
# real-time IGS-RTS float-PPP accuracy. Cross-checked against upstream RTKLIB
# 2.4.3 rnx2rtkp on the identical inputs (agreement to the LAPACK-vs-LU level).
# Test data archive: tests/data/igs/igsrts_testdata.tar.gz
# -----------------------------------------------------------------------------
add_test(NAME igsrts_setup
    COMMAND bash -c "tar xzf ${_IGSDATA}/igsrts_testdata.tar.gz -C ${_IGSDATA}"
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igsrts_setup PROPERTIES
    FIXTURES_SETUP  igsrts_data
    TIMEOUT         30
    LABELS          "regression;igs;ppp;igsrts"
)

add_test(NAME igsrts_cleanup
    COMMAND bash -c "rm -f \
        ${_IGSDATA}/igsrts_aira.obs \
        ${_IGSDATA}/igsrts_brdc.nav \
        ${_IGSDATA}/igsrts_ssr.rtcm3 \
        ${_IGSDATA}/igsrts_aira.snx \
        ${_IGSDATA}/igs20_aira.atx"
)
set_tests_properties(igsrts_cleanup PROPERTIES
    FIXTURES_CLEANUP igsrts_data
    LABELS           "regression;igs;ppp;igsrts"
)

add_test(NAME igsrts_ppp
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/igs/rnx2rtkp_igsrts_test.toml
        -o ${CMAKE_BINARY_DIR}/out_igsrts_ppp.pos
        ${_IGSDATA}/igsrts_aira.obs
        ${_IGSDATA}/igsrts_brdc.nav
        ${_IGSDATA}/igsrts_ssr.rtcm3
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igsrts_ppp PROPERTIES
    FIXTURES_REQUIRED igsrts_data
    TIMEOUT           180
    LABELS            "regression;igs;ppp;igsrts"
)

add_test(NAME igsrts_ppp_check
    COMMAND ${Python3_EXECUTABLE} ${_COMPARE_POS_ABS}
        --sinex ${_IGSDATA}/igsrts_aira.snx --station AIRA --epoch 2026/05/22
        --tolerance 0.5
        --skip-epochs 20
        --min-epochs 57
        ${CMAKE_BINARY_DIR}/out_igsrts_ppp.pos
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(igsrts_ppp_check PROPERTIES
    DEPENDS           igsrts_ppp
    FIXTURES_REQUIRED igsrts_data
    LABELS            "absolute;igs;ppp;igsrts"
)

# ═══════════════════════════════════════════════════════════════════════════════
# Galileo HAS (High Accuracy Service) float-PPP regression tests
# ═══════════════════════════════════════════════════════════════════════════════
# Data: mosaic-G5 capture G5P3162a, 2026/06/10 23:59:31 (15-min window).
# Source: block-filtered + time-trimmed from the full-hour G5P3162a.sbf via
#         scripts/tests/sbf_filter.py (blocks 4027/4017/4023/4024; 15 min @ 1 s).
#         A strict before/after-trim equivalence proof (.has byte-identity,
#         identical obs records, bit-identical PPP solutions over the common
#         window) backs the trim -- see docs/design/gal-has.md §11.
# Dataset: has-v2 (release asset of h-shiono/mrtklib-data, #386): the has-v1
#          member G5P3162a_15m.sbf byte-identical, plus the 2026-10-23 hour
#          G5P3296u_has.sbf + .tag of the tests below (tests/data/has/README.md).
#
# Pipeline: SBF --l6extract--> .has  (HAS pages)
#           SBF --convert----> RINEX obs/nav
#           obs + nav + .has --post (correction=gal-has)--> float PPP
#
# Reference: ITRF current-epoch receiver position from MADOCA-PPP (static +
#            combined PPP-AR) over the full hour, 2026-06-12, ~1-2 cm.
#              XYZ = -3961905.2046 3348992.8024 3698212.4790
#            HAS float (GPS + Galileo) last 5 min: H95 0.27 m / V95 0.65 m
#            (docs/design/gal-has.md §11.2; investigation open, #215).
set(_HASDATA      ${CMAKE_SOURCE_DIR}/tests/data/has)
set(_CHECK_HASPPP ${CMAKE_SOURCE_DIR}/scripts/tests/check_has_ppp.py)
set(_HAS_REF_XYZ  -3961905.2046 3348992.8024 3698212.4790)

# ── Fixture: fetch / extract / clean the HAS dataset ──────────────────────────
mrtk_dataset_setup_test(has_setup has-v2 ${_HASDATA})
set_tests_properties(has_setup PROPERTIES
    FIXTURES_SETUP  has_data
    LABELS          "regression;has"
)

add_test(NAME has_cleanup
    COMMAND bash -c "rm -f \
        ${_HASDATA}/G5P3162a_15m.sbf \
        ${_HASDATA}/G5P3162a_15m.has \
        ${_HASDATA}/has_obs.obs \
        ${_HASDATA}/has_nav.nav \
        ${_HASDATA}/G5P3296u_has.sbf \
        ${_HASDATA}/G5P3296u_has.sbf.tag \
        ${_HASDATA}/G5P3296u_has.has \
        ${_HASDATA}/G5P3296u_has.obs \
        ${_HASDATA}/G5P3296u_has.nav"
)
set_tests_properties(has_cleanup PROPERTIES
    FIXTURES_CLEANUP has_data
    LABELS           "regression;has"
)

# ── l6extract: SBF GALRawCNAV → .has, assert record count ─────────────────────
# The bundled 15-min SBF yields exactly 4834 valid HAS records (8129 GALRawCNAV
# blocks, 3 CRC-failed, 3292 dummy pages). The count is a stable fixture
# constant -- a change signals a regression in the HAS page extractor.
# l6extract writes the .has to <input-basename>.has in the working directory,
# so run it in ${_HASDATA} where has_ppp expects G5P3162a_15m.has.
add_test(NAME has_extract
    COMMAND bash -c "\"$0\" l6extract -in \"$1\" -o \"$2\" 2>&1 | grep -q '4834 valid records'"
        $<TARGET_FILE:mrtk>
        ${_HASDATA}/G5P3162a_15m.sbf
        ${CMAKE_BINARY_DIR}/has_l6
    WORKING_DIRECTORY ${_HASDATA}
)
set_tests_properties(has_extract PROPERTIES
    FIXTURES_REQUIRED has_data
    FIXTURES_SETUP    has_inputs
    TIMEOUT           60
    LABELS            "regression;has"
)

# ── convert: SBF → RINEX obs/nav (test-step, archive stays SBF-only) ──────────
add_test(NAME has_convert
    COMMAND $<TARGET_FILE:mrtk> convert -r sbf
        -o ${_HASDATA}/has_obs.obs -n ${_HASDATA}/has_nav.nav
        ${_HASDATA}/G5P3162a_15m.sbf
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(has_convert PROPERTIES
    FIXTURES_REQUIRED has_data
    FIXTURES_SETUP    has_inputs
    TIMEOUT           120
    LABELS            "regression;has"
)

# ── dump --has-bnc: .has → BNC broadcast-correction text (#763) ───────────────
# utest_has_bnc_data: the record of every decoded message matches the ssr_t the
# decoder wrote. has_bnc: the 15-min file decodes 874 messages, 109 distinct
# (the collector restarts on the next page of a completed message), written as
# 128 blocks (19 ORBIT + 19 CODE_BIAS from orbit messages, 90 CLOCK) with no
# epoch going back and no clock left out; check_has_bnc.py checks the layout.
# The counts are fixture constants like the record count of has_extract.
# They require has_data as well: has_cleanup removes the .has file when the
# last test of has_data has run.
add_test(NAME utest_has_bnc_data
    COMMAND utest_has_bnc ${_HASDATA}/G5P3162a_15m.has
    WORKING_DIRECTORY ${_UTEST_DIR}
)
set_tests_properties(utest_has_bnc_data PROPERTIES
    FIXTURES_REQUIRED "has_data;has_inputs"
    TIMEOUT           60
    LABELS            "regression;has"
)
add_test(NAME has_bnc
    COMMAND bash -c "\"$0\" dump --has-bnc -o \"$1\" \"$2\" 2>&1 | grep -q '^874 messages decoded, 765 repeats skipped, 109 messages written (128 blocks); 0 blocks out of epoch order; clocks left out: 0 without IODref, 0 not to be used$' && \"$3\" \"$4\" \"$1\" --expect ORBIT=19 --expect CLOCK=90 --expect CODE_BIAS=19 --expect PHASE_BIAS=0"
        $<TARGET_FILE:mrtk>
        ${CMAKE_BINARY_DIR}/out_has_bnc.ssr
        ${_HASDATA}/G5P3162a_15m.has
        ${Python3_EXECUTABLE}
        ${CMAKE_SOURCE_DIR}/scripts/tests/check_has_bnc.py
)
set_tests_properties(has_bnc PROPERTIES
    FIXTURES_REQUIRED "has_data;has_inputs"
    TIMEOUT           60
    LABELS            "regression;has"
)
# A write error (here: stdout closed) is an error with a nonzero exit status.
add_test(NAME has_bnc_write_error
    COMMAND bash -c "\"$0\" dump --has-bnc \"$1\" 2>&1 >&-; s=$?; echo status=$s"
        $<TARGET_FILE:mrtk>
        ${_HASDATA}/G5P3162a_15m.has
)
set_tests_properties(has_bnc_write_error PROPERTIES
    FIXTURES_REQUIRED       "has_data;has_inputs"
    PASS_REGULAR_EXPRESSION "Output write error: stdout.*status=255"
    TIMEOUT                 60
    LABELS                  "regression;has"
)

# ── post: Galileo HAS float PPP ───────────────────────────────────────────────
# has_extract and has_convert are the setup of the fixture has_inputs, so that
# `ctest -R '^has_ppp$'` runs them as well (#646).
add_test(NAME has_ppp
    COMMAND $<TARGET_FILE:mrtk> post
        -k ${CMAKE_SOURCE_DIR}/conf/has/ppp_gal_has.toml
        -y 2
        -o ${CMAKE_BINARY_DIR}/out_has_ppp.pos
        ${_HASDATA}/has_obs.obs
        ${_HASDATA}/has_nav.nav
        ${_HASDATA}/G5P3162a_15m.has
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(has_ppp PROPERTIES
    FIXTURES_REQUIRED "has_data;has_inputs"
    TIMEOUT           180
    LABELS            "regression;has;ppp"
)

# ── HAS float-PPP accuracy / quality gate ─────────────────────────────────────
# Thresholds: twice the HAS service targets (95 %: 20 cm horizontal / 40 cm
# vertical) over the last 5 min: H95 <= 0.40 m, V95 <= 0.80 m (measured 0.270 /
# 0.652 m). All epochs must be Q=6 (float PPP) and >= 95% of the 900 expected.
# Satellites used per epoch, from the -y 2 status file: GPS >= 4, Galileo >= 3
# (measured 5.84 / 4.97) -- Galileo was silently 0 before #473.
add_test(NAME has_ppp_check
    COMMAND ${Python3_EXECUTABLE} ${_CHECK_HASPPP}
        ${CMAKE_BINARY_DIR}/out_has_ppp.pos
        --ref-xyz ${_HAS_REF_XYZ}
        --expected-epochs 900
        --min-ratio 0.95
        --interval 1
        --last-min 5
        --max-h95 0.40
        --max-v95 0.80
        --stat ${CMAKE_BINARY_DIR}/out_has_ppp.pos.stat
        --min-sats G=4 E=3
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(has_ppp_check PROPERTIES
    DEPENDS           has_ppp
    FIXTURES_REQUIRED has_data
    LABELS            "regression;has;ppp"
)

# ── 2026-10-23 hour: post and real-time HAS (#473) ────────────────────────────
# G5P3296u_has.sbf: one hour (19:59:30-21:00 GPST, week 2441) of the kubolab
# mosaic-G5 capture rovr_296u.sbf, blocks 4027/4007/4017/5891/4002/4022/4023/
# 4024 (scripts/tests/make_has_v2_fixture.py). Its .has is byte-identical to the
# full capture's over the window and its PPP solution bit-identical over all
# 3549 common epochs. Same CR-G5 antenna and reference as the handover and
# g5p3_296u datasets: the ARP from a full-day static PPP-AR (CODE MGEX final,
# 2026-10-13), LLH 35.666341805 139.792211221 59.7614. The conf applies the
# TPSCR.G5 NONE model (igs14_L5copy.atx from the claslib fixture).
#
# Post:      SBF --l6extract--> .has; SBF --convert--> RINEX obs/nav;
#            obs + nav + .has --post (correction = gal-has)--> float PPP
# Real time: SBF replay x20 --mrtk run--> float PPP (rtkrcv_has)
set(_HAS296_REF_XYZ -3961905.1685 3348992.7560 3698212.4291)
set(HAS_ROVER ${_HASDATA}/G5P3296u_has.sbf)
set(HAS_ATX ${CMAKE_SOURCE_DIR}/tests/data/claslib/igs14_L5copy.atx)
set(_HAS296_CONF ${CMAKE_BINARY_DIR}/has/has_g5p3.toml)
configure_file(${_HASDATA}/has_g5p3.toml.in ${_HAS296_CONF} @ONLY)

# 13838 valid HAS records (26460 GALRawCNAV blocks, 0 CRC-failed, 12622 dummy
# pages); a change signals a regression in the HAS page extractor.
add_test(NAME has296_extract
    COMMAND bash -c "\"$0\" l6extract -in \"$1\" -o \"$2\" 2>&1 | grep -q '13838 valid records'"
        $<TARGET_FILE:mrtk>
        ${HAS_ROVER}
        ${CMAKE_BINARY_DIR}/has/l6
    WORKING_DIRECTORY ${_HASDATA}
)
set_tests_properties(has296_extract PROPERTIES
    FIXTURES_REQUIRED has_data
    FIXTURES_SETUP    has296_inputs
    TIMEOUT           60
    LABELS            "regression;has"
)

add_test(NAME has296_convert
    COMMAND $<TARGET_FILE:mrtk> convert -r sbf
        -o ${_HASDATA}/G5P3296u_has.obs -n ${_HASDATA}/G5P3296u_has.nav
        ${HAS_ROVER}
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(has296_convert PROPERTIES
    FIXTURES_REQUIRED has_data
    FIXTURES_SETUP    has296_inputs
    TIMEOUT           120
    LABELS            "regression;has"
)

add_test(NAME has296_ppp
    COMMAND $<TARGET_FILE:mrtk> post -k ${_HAS296_CONF}
        -y 2
        -o ${CMAKE_BINARY_DIR}/out_has296_ppp.pos
        ${_HASDATA}/G5P3296u_has.obs
        ${_HASDATA}/G5P3296u_has.nav
        ${_HASDATA}/G5P3296u_has.has
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(has296_ppp PROPERTIES
    FIXTURES_REQUIRED "has_data;claslib_data;has296_inputs"
    FIXTURES_SETUP    has296_ppp_out
    TIMEOUT           240
    LABELS            "regression;has;ppp"
)

# Same gates as has_ppp_check (twice the HAS service targets over the last
# 5 min). Measured 2026-11-23: 3549 of 3557 MeasEpochs, H95 0.154 m / V95
# 0.273 m, GPS 6.21 / Galileo 5.65 satellites per epoch. Before #473: H95 0.244
# / V95 0.535 m, Galileo 0.00 (fails the usage gate).
add_test(NAME has296_ppp_check
    COMMAND ${Python3_EXECUTABLE} ${_CHECK_HASPPP}
        ${CMAKE_BINARY_DIR}/out_has296_ppp.pos
        --ref-xyz ${_HAS296_REF_XYZ}
        --expected-epochs 3557
        --min-ratio 0.95
        --interval 1
        --last-min 5
        --max-h95 0.40
        --max-v95 0.80
        --stat ${CMAKE_BINARY_DIR}/out_has296_ppp.pos.stat
        --min-sats G=4 E=3
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(has296_ppp_check PROPERTIES
    DEPENDS           has296_ppp
    FIXTURES_REQUIRED has_data
    LABELS            "regression;has;ppp"
)

# ── mrtk run: SBF replay at x20 ───────────────────────────────────────────────
# The mean satellite count of the solution is gated: measured 11.85 (3538
# epochs, H95 0.153 m / V95 0.273 m), 6.21 before #473 (GPS only). The replay is
# not bit-reproducible, hence the 0.90 epoch ratio. Its status file feeds
# rtkrcv_has_sat_usage_check, which gates the signals per system.
add_test(NAME rtkrcv_has
    COMMAND bash ${_TESTCMAKE}/run_rtkrcv_test.sh
        $<TARGET_FILE:mrtk> run ${CMAKE_SOURCE_DIR} 3400 20 ${_HAS296_CONF} 52024 300
        ${CMAKE_BINARY_DIR}/out_rtkrcv_has.pos "" ${CMAKE_BINARY_DIR}/out_rtkrcv_has.stat
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
set_tests_properties(rtkrcv_has PROPERTIES
    FIXTURES_REQUIRED "has_data;claslib_data"
    FIXTURES_SETUP    rtkrcv_has_out
    TIMEOUT           420
    LABELS            "regression;realtime;has"
)
add_test(NAME rtkrcv_has_check
    COMMAND ${Python3_EXECUTABLE} ${_CHECK_HASPPP}
        ${CMAKE_BINARY_DIR}/out_rtkrcv_has.pos
        --ref-xyz ${_HAS296_REF_XYZ}
        --expected-epochs 3557
        --min-ratio 0.90
        --interval 1
        --last-min 5
        --max-h95 0.40
        --max-v95 0.80
        --min-mean-ns 9
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(rtkrcv_has_check PROPERTIES
    FIXTURES_REQUIRED "rtkrcv_has_out;has_data"
    LABELS            "regression;realtime;has"
)
# mrtk run vs mrtk post per-system signal usage (#603/#640; see
# rtkrcv_rt_clas_sat_usage_check). Iono-free PPP writes one $SAT record per
# satellite naming both codes (1C+5Q). Twin: has296_ppp (same configuration;
# observations and HAS messages converted from the same SBF).
# Measured, 3 replays on an 8-core Mac (2026-12-01, identical every run): keys
# HAS E 1C+5Q / G 1C+2W, B2b C 2I+6I, PVS E 1C+5Q / G 1C+5Q, count difference
# 0.000 on every key; lowest system coverage HAS E 0.997. Default tolerance
# (0.05) as for the CLAS replays.
add_test(NAME rtkrcv_has_sat_usage_check
    COMMAND ${Python3_EXECUTABLE} ${_CHECK_SAT_USAGE}
        ${CMAKE_BINARY_DIR}/out_rtkrcv_has.stat
        ${CMAKE_BINARY_DIR}/out_has296_ppp.pos.stat
        --require-code)
set_tests_properties(rtkrcv_has_sat_usage_check PROPERTIES
    FIXTURES_REQUIRED "rtkrcv_has_out;has296_ppp_out"
    LABELS  "regression;realtime;has")

# ── mrtk run with the Quectel LG290P input (#571) ─────────────────────────────
# Dataset lg290p-v1 (release asset of h-shiono/mrtklib-data, #386): 10 min of one
# LG290P port (NMEA + RTCM3 + QGC), same CR-G5 antenna and reference as above;
# provenance in tests/data/lg290p/README.md. Covers format = "qgc" in mrtk run:
# observations, ephemerides and corrections of one port reach the PPP engine,
# for QGC-RAW-QZSSL6 (MADOCA-PPP) and QGC-RAW-HASE6 (has_input_msg()). Gates on
# behaviour, not accuracy, which the MADOCA and HAS tests guard. The confs are
# the bundled ones with only the rover stream replaced. Measured: MADOCA 584 of
# 600 epochs, HAS 590; with the correction frames blanked out, none.
set(_LG290PDATA ${CMAKE_BINARY_DIR}/tests/data/lg290p)
mrtk_dataset_setup_test(lg290p_setup lg290p-v1 ${_LG290PDATA})
set_tests_properties(lg290p_setup PROPERTIES
    FIXTURES_SETUP lg290p_data
    LABELS         "regression;realtime"
)
# _lg290p_rt(<case> <conf> <rover stream text to replace> <format text> <port> <min mean sats>)
function(_lg290p_rt case conf stream format port min_ns)
    set(_in ${CMAKE_SOURCE_DIR}/${conf})
    set(_out ${CMAKE_BINARY_DIR}/lg290p/${case}.toml)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_in})
    file(READ ${_in} _toml)
    foreach(_text IN ITEMS "${stream}" "${format}")
        string(FIND "${_toml}" "${_text}" _pos)
        if(_pos EQUAL -1)
            message(FATAL_ERROR "${conf}: rover stream text not found: ${_text}")
        endif()
    endforeach()
    string(REPLACE "${format}" "format = \"qgc\"" _toml "${_toml}")
    string(REPLACE "${stream}"
        "type = \"file\"\npath = \"${_LG290PDATA}/LG29338g_10m.qgc::T::x10\"" _toml "${_toml}")
    file(WRITE ${_out} "${_toml}")

    add_test(NAME rtkrcv_lg290p_${case}
        COMMAND bash ${_TESTCMAKE}/run_rtkrcv_test.sh
            $<TARGET_FILE:mrtk> run ${CMAKE_SOURCE_DIR} 600 10 ${_out} ${port} 120
            ${CMAKE_BINARY_DIR}/out_rtkrcv_lg290p_${case}.pos
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    )
    set_tests_properties(rtkrcv_lg290p_${case} PROPERTIES
        FIXTURES_REQUIRED lg290p_data
        FIXTURES_SETUP    rtkrcv_lg290p_${case}_out
        TIMEOUT           200
        LABELS            "regression;realtime"
    )
    add_test(NAME rtkrcv_lg290p_${case}_check
        COMMAND ${Python3_EXECUTABLE} ${_CHECK_HASPPP}
            ${CMAKE_BINARY_DIR}/out_rtkrcv_lg290p_${case}.pos
            --ref-xyz ${_HAS296_REF_XYZ}
            --expected-epochs 600 --min-ratio 0.90
            --interval 1 --last-min 4 --max-h95 2.0 --max-v95 3.0
            --min-mean-ns ${min_ns}
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    )
    set_tests_properties(rtkrcv_lg290p_${case}_check PROPERTIES
        FIXTURES_REQUIRED rtkrcv_lg290p_${case}_out
        LABELS            "regression;realtime"
    )
endfunction()
_lg290p_rt(madoca conf/madocalib/rtkrcv_lg290p_madoca.toml
    "type = \"serial\"\npath = \"cu.usbmodem1101:460800:8:n:1:off\"" "format = \"qgc\"" 52026 20)
_lg290p_rt(has conf/has/run_gal_has.toml
    "type = \"file\"               # (file:replay, serial, tcpcli)\npath = \"/path/to/rover.sbf\"" "format = \"sbf\"" 52027 9)

# ═══════════════════════════════════════════════════════════════════════════════
# BeiDou PPP-B2b regression (#417)
# ═══════════════════════════════════════════════════════════════════════════════
# Dataset: g5p3_296u-v1 (release asset of h-shiono/mrtklib-data, #386), one
# hour of the kubolab mosaic-G5 capture of 2026-10-23 (19:59:30-21:00 GPST):
# G5P3296u.sbf (observations, GPS/Galileo/BeiDou navigation, BDSRawB2b of the
# GEOs C01-C04, BDSCNav1, GEORawL5 PRN 122 for SouthPAN PVS) with a synthetic
# .tag, and BRD4296u.rnx (RINEX 4 broadcast navigation cut from
# BRD400DLR_S_20262960000_01D_MN, for the BeiDou CNV1 records that
# mrtk convert does not write). See tests/data/g5p3_296u/README.md.
#
# Post:      SBF --l6extract--> .b2b; SBF --convert--> RINEX obs;
#            obs + BRD4296u.rnx + .b2b --post (correction = bds-b2b)--> float PPP
# Real time: SBF replay --mrtk run--> float PPP (B-CNAV1 from BDSCNav1)
#
# Reference: the CR-G5 antenna reference point of the handover dataset
# (tests/data/handover/README.md), LLH 35.666341805 139.792211221 59.7614.
set(_B2BDATA ${CMAKE_BINARY_DIR}/tests/data/g5p3_296u)
set(_B2B_REF_XYZ -3961905.1685 3348992.7560 3698212.4291)
set(_B2B_TEMPLATE ${CMAKE_SOURCE_DIR}/tests/data/g5p3_296u/b2b_g5p3.toml.in)

mrtk_dataset_setup_test(b2b_setup g5p3_296u-v1 ${_B2BDATA})
set_tests_properties(b2b_setup PROPERTIES
    FIXTURES_SETUP g5p3_296u_data
    LABELS         "regression;b2b"
)

set(B2B_ROVER ${_B2BDATA}/G5P3296u.sbf)
set(B2B_ATX ${CMAKE_SOURCE_DIR}/tests/data/claslib/igs14_L5copy.atx)
set(_B2B_CONF ${CMAKE_BINARY_DIR}/b2b/b2b_g5p3.toml)
configure_file(${_B2B_TEMPLATE} ${_B2B_CONF} @ONLY)

# ── l6extract: SBF BDSRawB2b -> .b2b (GEO frames only) ────────────────────────
# 13996 GEO records (C01-C04) in the hour; the IGSO/MEO B-CNAV3 frames
# were dropped when the dataset was cut. A change signals a regression in the
# B2b extractor or the GEO list.
add_test(NAME b2b_extract
    COMMAND bash -c "\"$0\" l6extract -in \"$1\" -o \"$2\" 2>&1 | grep -q '13996 GEO correction records'"
        $<TARGET_FILE:mrtk>
        ${_B2BDATA}/G5P3296u.sbf
        ${CMAKE_BINARY_DIR}/b2b/l6
    WORKING_DIRECTORY ${_B2BDATA}
)
set_tests_properties(b2b_extract PROPERTIES
    FIXTURES_REQUIRED g5p3_296u_data
    FIXTURES_SETUP    b2b_l6
    TIMEOUT           60
    LABELS            "regression;b2b"
)

add_test(NAME b2b_convert
    COMMAND $<TARGET_FILE:mrtk> convert -r sbf
        -o ${_B2BDATA}/G5P3296u.obs -n ${_B2BDATA}/G5P3296u.nav
        -s ${_B2BDATA}/G5P3296u.sbs
        ${_B2BDATA}/G5P3296u.sbf
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(b2b_convert PROPERTIES
    FIXTURES_REQUIRED g5p3_296u_data
    FIXTURES_SETUP    b2b_obs
    TIMEOUT           120
    LABELS            "regression;b2b"
)

add_test(NAME b2b_ppp
    COMMAND $<TARGET_FILE:mrtk> post -k ${_B2B_CONF}
        -y 2
        -o ${CMAKE_BINARY_DIR}/out_b2b_ppp.pos
        ${_B2BDATA}/G5P3296u.obs
        ${_B2BDATA}/BRD4296u.rnx
        ${_B2BDATA}/G5P3296u.b2b
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(b2b_ppp PROPERTIES
    FIXTURES_REQUIRED "g5p3_296u_data;claslib_data;b2b_obs;b2b_l6"
    FIXTURES_SETUP    b2b_ppp_out
    TIMEOUT           180
    LABELS            "regression;b2b;ppp"
)

# Thresholds: measured 2026-11-06 (igs14_L5copy.atx), mean of the last 20 min
# vs the reference: post dENU +0.129/-0.050/+0.272 m (horiz 0.139, 3D 0.305),
# replay +0.136/-0.043/+0.148 m (horiz 0.142, 3D 0.205). BeiDou-only float PPP
# is still converging at the end of the hour (U), so the gates (0.30 m horiz,
# 0.60 m 3D, ~2x) catch regressions, not the service accuracy. Post: 3499 of
# 3557 epochs (0.984); the replay starts ~48 s later (first BDSCNav1 at
# 20:00:32) and has 3451 (0.970) and is not bit-reproducible, hence 0.90.
add_test(NAME b2b_ppp_check
    COMMAND ${Python3_EXECUTABLE} ${_CHECK_HASPPP}
        ${CMAKE_BINARY_DIR}/out_b2b_ppp.pos
        --ref-xyz ${_B2B_REF_XYZ}
        --expected-epochs 3557
        --min-ratio 0.95
        --interval 1
        --last-min 20
        --max-horiz 0.30
        --max-3d 0.60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(b2b_ppp_check PROPERTIES
    DEPENDS           b2b_ppp
    FIXTURES_REQUIRED g5p3_296u_data
    LABELS            "regression;b2b;ppp"
)

# ── mrtk run: SBF replay at x20 ───────────────────────────────────────────────
add_test(NAME rtkrcv_b2b
    COMMAND bash ${_TESTCMAKE}/run_rtkrcv_test.sh
        $<TARGET_FILE:mrtk> run ${CMAKE_SOURCE_DIR} 3400 20 ${_B2B_CONF} 52020 300
        ${CMAKE_BINARY_DIR}/out_rtkrcv_b2b.pos "" ${CMAKE_BINARY_DIR}/out_rtkrcv_b2b.stat
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
set_tests_properties(rtkrcv_b2b PROPERTIES
    FIXTURES_REQUIRED "g5p3_296u_data;claslib_data"
    FIXTURES_SETUP    rtkrcv_b2b_out
    TIMEOUT           420
    LABELS            "regression;realtime;b2b"
)
add_test(NAME rtkrcv_b2b_check
    COMMAND ${Python3_EXECUTABLE} ${_CHECK_HASPPP}
        ${CMAKE_BINARY_DIR}/out_rtkrcv_b2b.pos
        --ref-xyz ${_B2B_REF_XYZ}
        --expected-epochs 3557
        --min-ratio 0.90
        --interval 1
        --last-min 20
        --max-horiz 0.30
        --max-3d 0.60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(rtkrcv_b2b_check PROPERTIES
    FIXTURES_REQUIRED "rtkrcv_b2b_out;g5p3_296u_data"
    LABELS            "regression;realtime;b2b"
)
# Per-system signal usage vs b2b_ppp (#640; see rtkrcv_has_sat_usage_check).
add_test(NAME rtkrcv_b2b_sat_usage_check
    COMMAND ${Python3_EXECUTABLE} ${_CHECK_SAT_USAGE}
        ${CMAKE_BINARY_DIR}/out_rtkrcv_b2b.stat
        ${CMAKE_BINARY_DIR}/out_b2b_ppp.pos.stat
        --require-code)
set_tests_properties(rtkrcv_b2b_sat_usage_check PROPERTIES
    FIXTURES_REQUIRED "rtkrcv_b2b_out;b2b_ppp_out"
    LABELS  "regression;realtime;b2b")

# ── SouthPAN PVS on the same dataset (#418) ───────────────────────────────────
# The receiver is in Japan, outside the PVS service area: PRN 122 sends
# corrections for the satellites SouthPAN monitors, so these tests guard the
# L5 input path (SBF GEORawL5 -> .sbs / rtksvr), the MT32 decoder and the
# engine, not the service accuracy. b2b_convert also writes the SBAS message
# file (.sbs) and a navigation file with the Galileo F/NAV ephemeris of the
# SBF GALNav blocks (BRD4296u.rnx has I/NAV only).
set(_PVS_CONF ${CMAKE_BINARY_DIR}/pvs/pvs_g5p3.toml)
set(PVS_ROVER ${_B2BDATA}/G5P3296u.sbf)
set(PVS_ATX ${B2B_ATX})
configure_file(${CMAKE_SOURCE_DIR}/tests/data/g5p3_296u/pvs_g5p3.toml.in ${_PVS_CONF} @ONLY)

# 2599 MT32 frames of PRN 122 in the hour (dataset README)
add_test(NAME pvs_sbs_check
    COMMAND bash -c "test \"$(grep -c ' 122 32 : ' \"$0\")\" = 2599" ${_B2BDATA}/G5P3296u.sbs
)
set_tests_properties(pvs_sbs_check PROPERTIES
    DEPENDS           b2b_convert
    FIXTURES_REQUIRED g5p3_296u_data
    LABELS            "regression;pvs"
)

add_test(NAME pvs_ppp
    COMMAND $<TARGET_FILE:mrtk> post -k ${_PVS_CONF}
        -y 2
        -o ${CMAKE_BINARY_DIR}/out_pvs_ppp.pos
        ${_B2BDATA}/G5P3296u.obs
        ${_B2BDATA}/BRD4296u.rnx
        ${_B2BDATA}/G5P3296u.nav
        ${_B2BDATA}/G5P3296u.sbs
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(pvs_ppp PROPERTIES
    FIXTURES_REQUIRED "g5p3_296u_data;claslib_data;b2b_obs"
    FIXTURES_SETUP    pvs_ppp_out
    TIMEOUT           180
    LABELS            "regression;pvs;ppp"
)

# Thresholds: measured 2026-11-06 (igs14_L5copy.atx), mean of the last 20 min
# vs the reference: post dENU -0.121/-0.017/+0.183 m (horiz 0.122, 3D 0.22),
# replay -0.130/-0.019/+0.179 m (horiz 0.131, 3D 0.22), 10.4 satellites
# (GPS L1/L5 + Galileo E1/E5a). Gates as b2b_ppp_check (0.30 m horiz, 0.60 m
# 3D). Post: 3499 of 3557 epochs (0.984); the replay has 3498 and is not
# bit-reproducible, hence 0.90.
add_test(NAME pvs_ppp_check
    COMMAND ${Python3_EXECUTABLE} ${_CHECK_HASPPP}
        ${CMAKE_BINARY_DIR}/out_pvs_ppp.pos
        --ref-xyz ${_B2B_REF_XYZ}
        --expected-epochs 3557
        --min-ratio 0.95
        --interval 1
        --last-min 20
        --max-horiz 0.30
        --max-3d 0.60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(pvs_ppp_check PROPERTIES
    DEPENDS           pvs_ppp
    FIXTURES_REQUIRED g5p3_296u_data
    LABELS            "regression;pvs;ppp"
)

# ── mrtk run: SBF replay at x20 (GEORawL5 + GALNav F/NAV from the SBF) ────────
add_test(NAME rtkrcv_pvs
    COMMAND bash ${_TESTCMAKE}/run_rtkrcv_test.sh
        $<TARGET_FILE:mrtk> run ${CMAKE_SOURCE_DIR} 3400 20 ${_PVS_CONF} 52021 300
        ${CMAKE_BINARY_DIR}/out_rtkrcv_pvs.pos "" ${CMAKE_BINARY_DIR}/out_rtkrcv_pvs.stat
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
set_tests_properties(rtkrcv_pvs PROPERTIES
    FIXTURES_REQUIRED "g5p3_296u_data;claslib_data"
    FIXTURES_SETUP    rtkrcv_pvs_out
    TIMEOUT           420
    LABELS            "regression;realtime;pvs"
)
add_test(NAME rtkrcv_pvs_check
    COMMAND ${Python3_EXECUTABLE} ${_CHECK_HASPPP}
        ${CMAKE_BINARY_DIR}/out_rtkrcv_pvs.pos
        --ref-xyz ${_B2B_REF_XYZ}
        --expected-epochs 3557
        --min-ratio 0.90
        --interval 1
        --last-min 20
        --max-horiz 0.30
        --max-3d 0.60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(rtkrcv_pvs_check PROPERTIES
    FIXTURES_REQUIRED "rtkrcv_pvs_out;g5p3_296u_data"
    LABELS            "regression;realtime;pvs"
)
# Per-system signal usage vs pvs_ppp (#640; see rtkrcv_has_sat_usage_check).
add_test(NAME rtkrcv_pvs_sat_usage_check
    COMMAND ${Python3_EXECUTABLE} ${_CHECK_SAT_USAGE}
        ${CMAKE_BINARY_DIR}/out_rtkrcv_pvs.stat
        ${CMAKE_BINARY_DIR}/out_pvs_ppp.pos.stat
        --require-code)
set_tests_properties(rtkrcv_pvs_sat_usage_check PROPERTIES
    FIXTURES_REQUIRED "rtkrcv_pvs_out;pvs_ppp_out"
    LABELS  "regression;realtime;pvs")

# ═══════════════════════════════════════════════════════════════════════════════
# SouthPAN PVS in the service area (#418)
# ═══════════════════════════════════════════════════════════════════════════════
# Dataset: southpan-v1 (release asset of h-shiono/mrtklib-data, #386), two
# one-hour cases from cssrlib-data (MIT; SouthPAN data CC BY 4.0) built by
# scripts/tests/make_southpan_fixture.py, see tests/data/southpan/README.md:
#   ALBY 2025-233 h  PolaRx5 at Albany + PRN 122 L5 SIS log (.sbs)
#   ALIC 2025-110 f  Alice Springs + DAS (SISNeT) log, converted by das2sbs.py
# GPS L1/L5 + Galileo E1/E5a float PPP (conf/pvs/ppp_southpan_pvs.toml). One
# hour is shorter than the 80 min IOC convergence target, so the gates catch
# regressions, not the service accuracy. Reference: the RINEX header positions
# (as cssrlib's test_ppppvs.py), within ~1 cm of the IGS weekly SINEX.
set(_PVSDATA ${CMAKE_BINARY_DIR}/tests/data/southpan)
mrtk_dataset_setup_test(southpan_setup southpan-v1 ${_PVSDATA})
set_tests_properties(southpan_setup PROPERTIES
    FIXTURES_SETUP southpan_data
    LABELS         "regression;pvs"
)
set(_PVS_ATX ${CMAKE_SOURCE_DIR}/tests/data/claslib/igs14_L5copy.atx)

function(_pvs_ppp name mode obs nav corr ref_xyz epochs max_horiz max_3d depends)
    set(_conf ${CMAKE_BINARY_DIR}/pvs/${name}.toml)
    file(READ ${CMAKE_SOURCE_DIR}/conf/pvs/ppp_southpan_pvs.toml _t)
    string(REPLACE "mode = \"ppp-kine\"" "mode = \"${mode}\"" _t "${_t}")
    string(REPLACE "receiver_atx = \"\"" "receiver_atx = \"${_PVS_ATX}\"" _t "${_t}")
    file(WRITE ${_conf} "${_t}")
    add_test(NAME ${name}
        COMMAND $<TARGET_FILE:mrtk> post -k ${_conf}
            -o ${CMAKE_BINARY_DIR}/out_${name}.pos
            ${_PVSDATA}/${obs} ${_PVSDATA}/${nav} ${_PVSDATA}/${corr}
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    set_tests_properties(${name} PROPERTIES
        FIXTURES_REQUIRED "southpan_data;claslib_data"
        DEPENDS           "${depends}"
        TIMEOUT           180
        LABELS            "regression;pvs;ppp")
    separate_arguments(_ref UNIX_COMMAND "${ref_xyz}")
    add_test(NAME ${name}_check
        COMMAND ${Python3_EXECUTABLE} ${_CHECK_HASPPP}
            ${CMAKE_BINARY_DIR}/out_${name}.pos
            --ref-xyz ${_ref}
            --expected-epochs ${epochs}
            --min-ratio 0.95
            --interval 1
            --last-min 20
            --max-horiz ${max_horiz}
            --max-3d ${max_3d}
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    set_tests_properties(${name}_check PROPERTIES
        DEPENDS           ${name}
        FIXTURES_REQUIRED southpan_data
        LABELS            "regression;pvs;ppp")
endfunction()

add_test(NAME pvs_alic_das2sbs
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/das2sbs.py
        ${_PVSDATA}/DAS2025110f.txt ${_PVSDATA}/ALIC110f.sbs)
set_tests_properties(pvs_alic_das2sbs PROPERTIES
    FIXTURES_REQUIRED southpan_data
    LABELS            "regression;pvs")

# Thresholds: measured 2026-11-06 (igs14_L5copy.atx), mean of the last 20 min
# vs the reference (11.7 / 11.0 satellites):
#   pvs_alby_kin     dENU -0.008/-0.046/+0.119 m (horiz 0.047, 3D 0.128)
#   pvs_alby_static  dENU +0.058/-0.050/+0.060 m (horiz 0.077, 3D 0.098)
#   pvs_alic_kin     dENU -0.580/-0.196/-0.889 m (horiz 0.612, 3D 1.08)
# ALBY gates ~2x. ALIC: cssrlib (test_ppppvs.py, static) also ends ~1.1 m low
# on this hour. The reference matches IGS SINEX to ~1 cm and CODE-products
# PPP (Galileo E1/E5a) of the same observations ends within 0.17 m, so the
# offset is in the DAS-logged corrections. DAS input is not validated (#462);
# its gate only catches a broken DAS path. See tests/data/southpan/README.md.
_pvs_ppp(pvs_alby_kin ppp-kine ALBY233h.obs BRD4233h.rnx ALBY233h.sbs
    "-2441715.2741 4629128.6896 -3633362.5218" 3600 0.15 0.30 "")
_pvs_ppp(pvs_alby_static ppp-static ALBY233h.obs BRD4233h.rnx ALBY233h.sbs
    "-2441715.2741 4629128.6896 -3633362.5218" 3600 0.15 0.25 "")
_pvs_ppp(pvs_alic_kin ppp-kine ALIC110f.obs BRD4110f.rnx ALIC110f.sbs
    "-4052052.9320 4212835.9496 -2545104.3074" 3660 1.20 2.00 pvs_alic_das2sbs)

# ═══════════════════════════════════════════════════════════════════════════════
# QZSS L6 handover regression (#372)
# ═══════════════════════════════════════════════════════════════════════════════
# Dataset: handover-v1 (release asset of h-shiono/mrtklib-data, #386), five
# 15-min windows around CLAS L6 satellite handovers (DOY 2026-286): NEO-D9C
# UBX L6 (2 ch) + mosaic-G5 SBF observations, and mosaic-CLAS SBF (1 ch).
# Built by scripts/tests/make_handover_fixtures.py; provenance in
# tests/data/handover/README.md. Extracted into the build tree (not the
# source tree), so no cleanup fixture is needed.
set(_HODATA ${CMAKE_BINARY_DIR}/tests/data/handover)

mrtk_dataset_setup_test(handover_setup handover-v1 ${_HODATA})
set_tests_properties(handover_setup PROPERTIES
    FIXTURES_SETUP handover_data
    LABELS         "regression;handover"
)

# Dataset integrity: sizes, time tags, per-channel L6 PRN runs vs the manifest.
add_test(NAME handover_dataset_check
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_handover_dataset.py ${_HODATA})
set_tests_properties(handover_dataset_check PROPERTIES
    FIXTURES_REQUIRED handover_data
    TIMEOUT           60
    LABELS            "regression;handover"
)

# ── RT replay through the handover (mrtk run, x10) ────────────────────────────
# One config per case is generated from tests/data/handover/rtkrcv_handover.toml.in
# with the dataset paths. D9C cases: G5 SBF rover + D9C UBX L6 as the correction
# stream (UBX, so frames go through the pattern-keyed demux, #197; a "clas"
# stream would bypass it), shipped l6_merge = 1. MCLA cases: one SBF stream with
# observations and L6, l6_merge = 0 (single-channel relock path) for all three,
# plus mcla_e with l6_merge = 1 (pattern 1 -> 2 takes the second channel).
# The harness gate is only "solutions were written" (900 expected epochs); the
# _check step gates freeze / recovery / fix rate / satellites (RT replay is not
# bit-reproducible, so no RMS). Thresholds: see the per-test comments.
set(_HO_TEMPLATE ${CMAKE_SOURCE_DIR}/tests/data/handover/rtkrcv_handover.toml.in)
set(_CHECK_HO    ${CMAKE_SOURCE_DIR}/scripts/tests/check_handover.py)
# CR-G5 antenna reference point (tests/data/handover/README.md); check_handover.py
# bounds the horizontal error of every epoch against it (#717), the post
# windows' absolute checks gate the percentiles.
set(_HO_TRUTH_LLH 35.666341805,139.792211221,59.7614)

function(_handover_rt name case port rover corr overrides check_args)
    if(corr)
        set(HO_CORR_TYPE file)
        set(HO_CORR "${_HODATA}/${corr}::T::x10")
        set(HO_CORR_FMT ubx)
    else()
        set(HO_CORR_TYPE off)
        set(HO_CORR "")
        set(HO_CORR_FMT "")
    endif()
    set(HO_ROVER ${_HODATA}/${rover})
    set(_conf ${CMAKE_BINARY_DIR}/handover/rtkrcv_handover_${name}.toml)
    configure_file(${_HO_TEMPLATE} ${_conf} @ONLY)
    set(_out ${CMAKE_BINARY_DIR}/out_rtkrcv_handover_${name}.nmea)
    add_test(NAME rtkrcv_handover_${name}
        COMMAND bash ${_TESTCMAKE}/run_rtkrcv_test.sh
            $<TARGET_FILE:mrtk> run ${CMAKE_SOURCE_DIR} 900 10 ${_conf} ${port} 300 ${_out} "${overrides}"
            ${CMAKE_BINARY_DIR}/out_rtkrcv_handover_${name}.stat
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    set_tests_properties(rtkrcv_handover_${name} PROPERTIES
        FIXTURES_REQUIRED "handover_data;claslib_data"
        FIXTURES_SETUP    rtkrcv_handover_${name}_out
        TIMEOUT           420
        LABELS            "regression;realtime;handover;claslib")
    separate_arguments(_args UNIX_COMMAND "${check_args}")
    add_test(NAME rtkrcv_handover_${name}_check
        COMMAND ${Python3_EXECUTABLE} ${_CHECK_HO} ${_out} ${_HODATA}/handover_manifest.json ${case} ${_args}
            --llh ${_HO_TRUTH_LLH})
    set_tests_properties(rtkrcv_handover_${name}_check PROPERTIES
        FIXTURES_REQUIRED "rtkrcv_handover_${name}_out;handover_data"
        LABELS            "regression;realtime;handover;claslib")
endfunction()

# Thresholds (check_handover.py): from 3 replays per case (measured
# 2026-10-23; recovery = last non-fixed epoch after the handover + 1 s):
#   case          non-fix  recovery  nsat(median)   gate: recover / max-nonfix / min-nsat
#   d9c_m            33     37.5 s      15                 60 s / 50 / 12
#   d9c_s             8     39.5 s      16                 60 s / 20 / 13
#   mcla_a           83    110.0 s      15                165 s /  30 / 12
#   mcla_e            0      0          14                 30 s / 10 / 11
#   mcla_o            0      0          13                 30 s / 10 / 10
#   mcla_e_merge     32     65.0 s      14                 30 s / 10 / 11
# Fix loss is typically delayed ~30 s (the old satellite's corrections age
# out). All cases: no gap > 5 s (freeze), fix rate >= 0.9 over the 120 s
# before the handover. The RT fix losses that post-processing does not show
# (d9c_m, d9c_s, mcla_a; #389) and mcla_e being worse with l6_merge = 1
# (#390) are tracked separately; tighten these gates when they are fixed.
# mcla_a (#389, 2026-11-18): the 3 frames lost at the switch take the TOW
# 176070 orbit, so for 2 epochs no satellite has an orbit within MAXAGESSR. The
# failed epochs reset every state (as upstream) and the outage count then
# dropped every ambiguity: 82 non-fix. With the filter carried across a short
# correction gap: 14 (2 Single + 11 s Float at +110 s, a satellite entering
# AR with its first CLAS corrections); recovery stays at that 122 s.
# mcla_e_merge (#390, 2026-11-19): when the new pattern's channel first had
# corrections, the silent old channel's cleared snapshot read as a facility
# change and every satellite moving channel had its phase bias re-initialized
# (5 Float epochs on develop, 32 at the issue). With the last known facility:
# 0, as mcla_e; gate as mcla_e.
# d9c_m, d9c_s (#544, 2026-12-06): no fix loss since v0.7.18 (0 non-fixed
# epochs, recovery 0 s, in 3 replays: the suite at -j16, 21 replays at once,
# and the sanitizer build); gate as mcla_e, was 60 s / 50 and 60 s / 20.
_handover_rt(d9c_m        d9c_m  52011 G5P3286m_15m.sbf D9C1286m_15m.ubx ""
    "--recover 30 --max-nonfix 10 --min-nsat 12")
_handover_rt(d9c_s        d9c_s  52012 G5P3286s_15m.sbf D9C1286s_15m.ubx ""
    "--recover 30 --max-nonfix 10 --min-nsat 13")
_handover_rt(mcla_a       mcla_a 52013 MCLA286a_15m.sbf "" "l6_merge=0"
    "--recover 165 --max-nonfix 30 --min-nsat 12")
_handover_rt(mcla_e       mcla_e 52014 MCLA286e_15m.sbf "" "l6_merge=0"
    "--recover 30 --max-nonfix 10 --min-nsat 11")
_handover_rt(mcla_o       mcla_o 52015 MCLA286o_15m.sbf "" "l6_merge=0"
    "--recover 30 --max-nonfix 10 --min-nsat 10")
_handover_rt(mcla_e_merge mcla_e 52016 MCLA286e_15m.sbf "" "l6_merge=1"
    "--recover 30 --max-nonfix 10 --min-nsat 11")

# The checker itself: synthetic solutions with a 60 s gap, a long outage and
# too few satellites must fail; a clean one must pass.
add_test(NAME handover_checker_selftest COMMAND ${Python3_EXECUTABLE} ${_CHECK_HO} --selftest)
set_tests_properties(handover_checker_selftest PROPERTIES LABELS "utest;handover")

# ── Post-processing through the handover (mrtk post) ──────────────────────────
# scripts/tests/run_handover_post.py: mrtk convert (obs/nav) + mrtk l6extract
# (per-PRN .l6d, #362) + per-channel concatenation in the time order of
# handover_manifest.json + mrtk post (the reference of the per-PRN runs
# below). D9C: two channels, l6_merge = 1;
# mosaic-CLAS: one channel, l6_merge = 0. Post-processing is deterministic
# per build; the gates are the same behavioural ones as the RT replays.
set(_HO_POST_TEMPLATE ${CMAKE_SOURCE_DIR}/tests/data/handover/rnx2rtkp_handover.toml.in)
set(_RUN_HO_POST      ${CMAKE_SOURCE_DIR}/scripts/tests/run_handover_post.py)

function(_handover_post case l6_merge check_args)
    set(HO_L6_MERGE ${l6_merge})
    set(_conf ${CMAKE_BINARY_DIR}/handover/rnx2rtkp_handover_${case}.toml)
    configure_file(${_HO_POST_TEMPLATE} ${_conf} @ONLY)
    set(_out ${CMAKE_BINARY_DIR}/out_post_handover_${case}.nmea)
    add_test(NAME post_handover_${case}
        COMMAND ${Python3_EXECUTABLE} ${_RUN_HO_POST} $<TARGET_FILE:mrtk> ${_HODATA} ${case} ${_conf}
            ${CMAKE_BINARY_DIR}/handover/post_${case} ${_out}
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    set_tests_properties(post_handover_${case} PROPERTIES
        FIXTURES_REQUIRED "handover_data;claslib_data"
        FIXTURES_SETUP    post_handover_${case}_out
        TIMEOUT           300
        LABELS            "regression;handover;claslib;ppp-rtk")
    separate_arguments(_args UNIX_COMMAND "${check_args}")
    add_test(NAME post_handover_${case}_check
        COMMAND ${Python3_EXECUTABLE} ${_CHECK_HO} ${_out} ${_HODATA}/handover_manifest.json ${case} ${_args}
            --llh ${_HO_TRUTH_LLH})
    set_tests_properties(post_handover_${case}_check PROPERTIES
        DEPENDS           post_handover_${case}
        FIXTURES_REQUIRED handover_data
        LABELS            "regression;handover;claslib;ppp-rtk")
endfunction()

# Thresholds: measured 2026-10-23 (2 runs, identical): non-fixed epochs after
# the handover d9c_m 0, d9c_s 0, mcla_a 5 (float, +106 .. +110 s; recovery
# 111 s), mcla_e 0, mcla_o 0. With the corrected antenna (TPSCR.G5 NONE,
# 2026-10-29) mcla_a has 0 as well; its gate is that of the other cases since
# #671 (was 165 s / 20). Post-processing holds fix where the RT replays
# lose it for ~30-80 s (#389). Margins allow for AR flips on other matrix
# backends (CI uses the internal LU solver).
_handover_post(d9c_m  1 "--recover 30 --max-nonfix 10 --min-nsat 12")
_handover_post(d9c_s  1 "--recover 30 --max-nonfix 10 --min-nsat 13")
_handover_post(mcla_a 0 "--recover 30 --max-nonfix 10 --min-nsat 12")
_handover_post(mcla_e 0 "--recover 30 --max-nonfix 10 --min-nsat 11")
_handover_post(mcla_o 0 "--recover 30 --max-nonfix 10 --min-nsat 10")

# mrtk post on the per-PRN files of l6extract (#373): the channels are built
# from the file contents (transmit pattern, ST1 time order; each channel's
# PRNs are given in reverse time order) and the output must be byte-identical
# to the concatenated-channel run above.
foreach(_case d9c_m d9c_s mcla_a mcla_e mcla_o)
    add_test(NAME post_handover_${_case}_prn
        COMMAND ${Python3_EXECUTABLE} ${_RUN_HO_POST} $<TARGET_FILE:mrtk> ${_HODATA} ${_case}
            ${CMAKE_BINARY_DIR}/handover/rnx2rtkp_handover_${_case}.toml
            ${CMAKE_BINARY_DIR}/handover/post_${_case}_prn ${CMAKE_BINARY_DIR}/out_post_handover_${_case}_prn.nmea
            --per-prn ${CMAKE_BINARY_DIR}/out_post_handover_${_case}.nmea
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    set_tests_properties(post_handover_${_case}_prn PROPERTIES
        DEPENDS           post_handover_${_case}
        FIXTURES_REQUIRED "handover_data;claslib_data"
        TIMEOUT           300
        LABELS            "regression;handover;claslib;ppp-rtk")
endforeach()

# mrtk run vs mrtk post per-slot signal usage (#603; see
# rtkrcv_rt_clas_sat_usage_check). mcla_e_merge has no twin (post mcla_e runs
# l6_merge = 0).
foreach(_case d9c_m d9c_s mcla_a mcla_e mcla_o)
    add_test(NAME rtkrcv_handover_${_case}_sat_usage_check
        COMMAND ${Python3_EXECUTABLE} ${_CHECK_SAT_USAGE}
            ${CMAKE_BINARY_DIR}/out_rtkrcv_handover_${_case}.stat
            ${CMAKE_BINARY_DIR}/out_post_handover_${_case}.nmea.stat
            --require-code)
    set_tests_properties(rtkrcv_handover_${_case}_sat_usage_check PROPERTIES
        FIXTURES_REQUIRED "rtkrcv_handover_${_case}_out;post_handover_${_case}_out"
        LABELS  "regression;realtime;handover;claslib")
endforeach()

# Negative control of the check: mcla_o post-processed with J2L left out of
# the signals list, which selects QZSS L1 + L5 (#535: mrtk run put QZSS on
# L1 + L5 instead of L1 + L2). The capture has no QZSS L5, so QZSS runs on L1
# alone; the check must tell this run apart from the L1 + L2 one.
file(READ ${CMAKE_BINARY_DIR}/handover/rnx2rtkp_handover_mcla_o.toml _ho_conf)
string(REPLACE "\"J1C\", \"J5Q\", \"J2L\"]" "\"J1C\", \"J5Q\"]" _ho_conf_l1l5 "${_ho_conf}")
if(_ho_conf_l1l5 STREQUAL _ho_conf)
    message(FATAL_ERROR "handover negative control: QZSS signals not found in the mcla_o config")
endif()
file(WRITE ${CMAKE_BINARY_DIR}/handover/rnx2rtkp_handover_mcla_o_qzs_l1l5.toml "${_ho_conf_l1l5}")
add_test(NAME post_handover_mcla_o_qzs_l1l5
    COMMAND ${Python3_EXECUTABLE} ${_RUN_HO_POST} $<TARGET_FILE:mrtk> ${_HODATA} mcla_o
        ${CMAKE_BINARY_DIR}/handover/rnx2rtkp_handover_mcla_o_qzs_l1l5.toml
        ${CMAKE_BINARY_DIR}/handover/post_mcla_o_qzs_l1l5 ${CMAKE_BINARY_DIR}/out_post_handover_mcla_o_qzs_l1l5.nmea
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
set_tests_properties(post_handover_mcla_o_qzs_l1l5 PROPERTIES
    FIXTURES_REQUIRED "handover_data;claslib_data"
    FIXTURES_SETUP    post_handover_mcla_o_qzs_l1l5_out
    TIMEOUT           300
    LABELS            "regression;handover;claslib;ppp-rtk")
add_test(NAME post_handover_mcla_o_qzs_l1l5_sat_usage_check
    COMMAND ${Python3_EXECUTABLE} ${_CHECK_SAT_USAGE}
        ${CMAKE_BINARY_DIR}/out_post_handover_mcla_o_qzs_l1l5.nmea.stat
        ${CMAKE_BINARY_DIR}/out_post_handover_mcla_o.nmea.stat
        --require-code)
set_tests_properties(post_handover_mcla_o_qzs_l1l5_sat_usage_check PROPERTIES
    FIXTURES_REQUIRED "post_handover_mcla_o_qzs_l1l5_out;post_handover_mcla_o_out"
    PASS_REGULAR_EXPRESSION "J +2 +2L .*FAIL in use by post only"
    LABELS  "regression;handover;claslib")

# Absolute accuracy of the post-processed windows vs the CR-G5 antenna
# reference point (tests/data/handover/README.md: 24 h static PPP-AR with CODE
# MGEX finals, DOY 2026-286; JAXA finals agree within 1.5 cm). Measured
# (2026-10-29, after the 120-epoch convergence skip), 3D 1 sigma / 95 %:
# d9c_m 4.2 / 4.7 cm, d9c_s 14.3 / 15.7, mcla_a 12.8 / 14.6, mcla_e 11.2 / 12.3,
# mcla_o 5.4 / 7.1 (mostly vertical). Tolerance 0.25 m 3D 1 sigma for all
# (largest measured + ~10 cm), as for the F9P case.
foreach(_case d9c_m d9c_s mcla_a mcla_e mcla_o)
    add_test(NAME post_handover_${_case}_abs_check
        COMMAND ${Python3_EXECUTABLE} ${_COMPARE_NMEA_ABS}
            --llh ${_HO_TRUTH_LLH} --use-3d --skip-epochs 120 --tolerance 0.25
            ${CMAKE_BINARY_DIR}/out_post_handover_${_case}.nmea
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    set_tests_properties(post_handover_${_case}_abs_check PROPERTIES
        DEPENDS post_handover_${_case}
        LABELS  "regression;handover;claslib;ppp-rtk")
endforeach()

# ═══════════════════════════════════════════════════════════════════════════════
# CLAS L6 frame-gap regression (#363)
# ═══════════════════════════════════════════════════════════════════════════════
# Dataset: clas_l6gap-v1 (release asset of h-shiono/mrtklib-data, #386), 20 min
# of a live mosaic-G5 SBF capture (DOY 2026-296) in which the receiver dropped
# whole blocks for 1-2 s every few minutes, QZSRawL6D frames included. Built by
# scripts/tests/make_clas_l6gap_fixture.py; provenance in
# tests/data/clas_l6gap/README.md. A frame lost inside a CLAS subframe shifted
# the bits of the following frames; the subframe is now discarded from the
# SBF frame time (clas_set_l6tag). RT replay (mrtk run, x10) with the handover
# template (same antenna and route: one SBF stream with observations and L6),
# with both l6_merge settings: 0 as in the live run, 1 the RT default.
set(_L6GAPDATA ${CMAKE_BINARY_DIR}/tests/data/clas_l6gap)

mrtk_dataset_setup_test(clas_l6gap_setup clas_l6gap-v1 ${_L6GAPDATA})
set_tests_properties(clas_l6gap_setup PROPERTIES
    FIXTURES_SETUP clas_l6gap_data
    LABELS         "regression;claslib"
)

# Gates (check_clas_l6gap.py), measured 2026-11-02 (Accelerate x3 and OpenBLAS,
# both l6_merge settings, identical): fix rate 0.975, Fix/Float horizontal
# error max 0.09 m, no fix > 0.30 m. Before the fix (#363 and the ST1 width
# check): fix rate 0.83-0.89, Float at 6-27 m in three excursions.
# --end is the last epoch of the window (TOW 505499 = 20:24:41 UTC), so a lost
# tail fails the gap gate (the harness only requires 90 % of the lines).
function(_clas_l6gap_rt name port l6_merge)
    set(HO_ROVER ${_L6GAPDATA}/G5P3296u_20m.sbf)
    set(HO_CORR_TYPE off)
    set(HO_CORR "")
    set(HO_CORR_FMT "")
    set(_conf ${CMAKE_BINARY_DIR}/clas_l6gap/rtkrcv_clas_l6gap_${name}.toml)
    configure_file(${_HO_TEMPLATE} ${_conf} @ONLY)
    set(_out ${CMAKE_BINARY_DIR}/out_rtkrcv_clas_l6gap_${name}.nmea)
    add_test(NAME rtkrcv_clas_l6gap_${name}
        COMMAND bash ${_TESTCMAKE}/run_rtkrcv_test.sh
            $<TARGET_FILE:mrtk> run ${CMAKE_SOURCE_DIR} 1185 10 ${_conf} ${port} 300 ${_out}
            "l6_merge=${l6_merge}"
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    set_tests_properties(rtkrcv_clas_l6gap_${name} PROPERTIES
        FIXTURES_REQUIRED "clas_l6gap_data;claslib_data"
        FIXTURES_SETUP    rtkrcv_clas_l6gap_${name}_out
        TIMEOUT           420
        LABELS            "regression;realtime;claslib")
    add_test(NAME rtkrcv_clas_l6gap_${name}_check
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_clas_l6gap.py ${_out}
            --llh ${_HO_TRUTH_LLH} --end 20:24:41 --min-fix 0.95 --max-herr 1.0 --max-misfix 0
            --max-gap 5)
    set_tests_properties(rtkrcv_clas_l6gap_${name}_check PROPERTIES
        FIXTURES_REQUIRED "rtkrcv_clas_l6gap_${name}_out;clas_l6gap_data"
        LABELS            "regression;realtime;claslib")
endfunction()
_clas_l6gap_rt(nomerge 52018 0)
_clas_l6gap_rt(merge   52019 1)

# cssr2rtcm3 on the same window (check_cssr2rtcm3_gap.py). The OSR path
# bridges a discarded subframe with the last good correction set (BackupCSSR,
# #442): 1067 epochs and outages up to 33 s without it. Each output epoch is
# the latest valid PVT time on the -t grid, and the MSM epoch times in the
# RTCM3 output must match it: stepping one interval per PVT lagged the
# receiver by 2-10 s after input gaps (#442). Measured 2026-11-05: -t 1 1162
# epochs, longest interval 3 s, lag 0; -t 5 236 epochs, longest interval 5 s.
function(_cssr2rtcm3_l6gap name interval min_epochs max_gap)
    add_test(NAME cssr2rtcm3_clas_l6gap${name}
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_cssr2rtcm3_gap.py
            $<TARGET_FILE:mrtk> conf/cssr2rtcm3.toml ${_L6GAPDATA}/G5P3296u_20m.sbf
            ${CMAKE_BINARY_DIR}/out_cssr2rtcm3_clas_l6gap${name}.rtcm3
            --interval ${interval} --min-epochs ${min_epochs} --max-gap ${max_gap}
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    set_tests_properties(cssr2rtcm3_clas_l6gap${name} PROPERTIES
        FIXTURES_REQUIRED "clas_l6gap_data;claslib_data"
        TIMEOUT           120
        LABELS            "regression;claslib;vrs")
endfunction()
_cssr2rtcm3_l6gap(""    1 1150 5)
_cssr2rtcm3_l6gap(_t5   5  230 10)

add_test(NAME clas_l6gap_checker_selftest
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/tests/check_clas_l6gap.py --selftest)
set_tests_properties(clas_l6gap_checker_selftest PROPERTIES LABELS "utest;claslib")

# ── mrtk sim: observation simulator ─────────────────────────────────────────
# Specification: docs/reference/sim-input.md, docs/reference/sim-truth.md.
# Inputs: tests/data/sim/README.md. The orbit, clock and navigation files are
# those of the dataset igs_iflc-v1; the stations are fictional points.
#
# A dataset is a function of its configuration, so every test starts from a
# removed output directory and no reference output is stored. What is checked:
#   <name>_truth   every observation rebuilt from the truth tables with a
#                  geometry computed in Python (scripts/tests/check_sim_truth.py):
#                  undifferenced code and phase, double differences of the
#                  phase against those of n_cyc, the arcs of arcs.csv against
#                  the epochs of the RINEX files, the observed satellites
#                  against the elevation mask, the hashes of the manifest
#                  (the one of the configuration rebuilt from the TOML file)
#   <name>_check   positions of `mrtk post` against the station truth, for the
#                  datasets whose components do not move a position
#   builtin_repeat a second run writes the same bytes
#   long_parts_*   parts generated by station and by span hold what the whole
#                  dataset holds for them
#   all_parts_*    the same with every builtin component, multipath included
#   rows_*         the rows of the tables of parts, with rates shorter than the
#                  observation interval
#   events_*       slips, outages and receiver resets, from schedules and from the
#                  builtin models
#   external_*     external files: analytic series, noise and multipath per
#                  station, a part, and the files that are refused
#   params_same    a parameter file with the builtin values gives the observations
#                  of the builtin source
#   tables_same    the truth tables of a dataset as external files give the
#                  observations of that dataset
#   relocate       the same configuration written another way, in another
#                  directory, with its inputs elsewhere: the same hash of the
#                  configuration and the same files
set(_SIM_SRC ${CMAKE_SOURCE_DIR}/tests/data/sim)
set(_SIM_PY ${CMAKE_SOURCE_DIR}/scripts/tests)
set(_SIM_OUT ${CMAKE_BINARY_DIR}/sim)
set(SIM_STATIONS ${_SIM_SRC}/stations.csv)
set(_SIM_NAV ${_IFLCDATA}/BRDM00DLR_S_20261210000_01D_MN.rnx)
set(_SIM_SP3 ${_IFLCDATA}/COD0MGXFIN_20261210000_01D_05M_ORB.SP3)
set(_SIM_CLK ${_IFLCDATA}/COD0MGXFIN_20261210000_01D_30S_CLK.CLK)
set(_SIM_EDIT ${_SIM_OUT}/inputs)

# [orbit_clock] of a dataset
set(_SIM_FINAL "mode = \"final-product\"\nnav = [\"${_SIM_NAV}\"]\nsp3 = [\"${_SIM_SP3}\"]\nclk = [\"${_SIM_CLK}\"]")
set(_SIM_NONE "mode = \"none\"\nnav = [\"${_SIM_NAV}\"]")
# [components.*] of a dataset: receiver clock, the four biases, noise
set(_SIM_CLOCK "[components.rcv_clock]\nsource = \"builtin\"\n")
set(_SIM_BIAS "")
foreach(_comp sat_code_bias sat_phase_bias rcv_code_bias rcv_phase_bias)
    string(APPEND _SIM_BIAS "[components.${_comp}]\nsource = \"builtin\"\n")
endforeach()
set(_SIM_NOISE "[components.noise]\nsource = \"builtin\"\n")
set(_SIM_IONO "[components.ionosphere]\nsource = \"builtin\"\n")
# gradients that are not zero, so that their terms are checked
set(_SIM_TROPO "[components.troposphere]\nsource = \"builtin\"\ngrad_n_m = 0.0008\ngrad_e_m = -0.0005\n")
# a truth table of the satellites at every second: the truth check interpolates it
set(_SIM_1HZ "table_rates_s = { sat_orbit_clock = 1.0 }")

# sim_<name>_gen: write build/sim/<name>/out from tests/data/sim/dataset.toml.in.
# The period is 10 minutes unless START and END say otherwise, the interval 1 s
# unless INTERVAL does.
set(_SIM_GEN_SH [=[rm -rf "$2" && "$0" sim "$1"]=])
function(_sim_dataset name)
    cmake_parse_arguments(SIM "" "START;END;INTERVAL;ORBIT_CLOCK;COMPONENTS;OUTPUT;FIXTURES" "" ${ARGN})
    if(NOT SIM_INTERVAL)
        set(SIM_INTERVAL 1.0)
    endif()
    if(NOT SIM_START)
        set(SIM_START "2026-05-01T00:30:00")
        set(SIM_END "2026-05-01T00:40:00")
    endif()
    set(_dir ${_SIM_OUT}/${name})
    configure_file(${_SIM_SRC}/dataset.toml.in ${_dir}/sim.toml @ONLY)
    add_test(NAME sim_${name}_gen
        COMMAND bash -c "${_SIM_GEN_SH}" $<TARGET_FILE:mrtk> ${_dir}/sim.toml ${_dir}/out)
    set_tests_properties(sim_${name}_gen PROPERTIES
        FIXTURES_REQUIRED "igs_iflc_data;${SIM_FIXTURES}"
        FIXTURES_SETUP    sim_${name}_out
        TIMEOUT           120
        LABELS            "regression;sim")
endfunction()
# sim_<name>_truth: the dataset against its truth tables; ARGN names what it must hold
function(_sim_truth name)
    add_test(NAME sim_${name}_truth
        COMMAND ${Python3_EXECUTABLE} ${_SIM_PY}/check_sim_truth.py ${_SIM_OUT}/${name}/out
            --config ${_SIM_OUT}/${name}/sim.toml ${ARGN})
    set_tests_properties(sim_${name}_truth PROPERTIES
        FIXTURES_REQUIRED "igs_iflc_data;sim_${name}_out"
        TIMEOUT           120
        LABELS            "absolute;sim")
endfunction()
# sim_<name>_post_<station>, sim_<name>_check_<station>: positions against the
# station truth. conf models the geometric range and the satellite clock and
# nothing else, so the position must be the given one: measured mean offset per
# component at most 0.05 mm and largest 3D offset 1.2 mm (rounding of the code
# to 1 mm, amplified about three times by the ionosphere-free combination). The
# check also requires a solution at every epoch that uses every simulated
# satellite. MAX_3D_MM is the bound of the largest 3D offset (default 3).
function(_sim_position name conf)
    cmake_parse_arguments(POS "" "MAX_3D_MM" "" ${ARGN})
    if(NOT POS_MAX_3D_MM)
        set(POS_MAX_3D_MM 3)
    endif()
    set(_dir ${_SIM_OUT}/${name})
    foreach(_sta ST01 ST02 ST03)
        add_test(NAME sim_${name}_post_${_sta}
            COMMAND $<TARGET_FILE:mrtk> post -k ${_SIM_SRC}/${conf} -o ${_dir}/${_sta}.pos
                ${_dir}/out/obs/${_sta}.rnx ${_SIM_NAV} ${POS_UNPARSED_ARGUMENTS})
        set_tests_properties(sim_${name}_post_${_sta} PROPERTIES
            FIXTURES_REQUIRED "igs_iflc_data;sim_${name}_out"
            FIXTURES_SETUP    sim_${name}_pos_${_sta}
            TIMEOUT           60
            LABELS            "regression;sim")
        add_test(NAME sim_${name}_check_${_sta}
            COMMAND ${Python3_EXECUTABLE} ${_SIM_PY}/check_sim_position.py
                --stations ${SIM_STATIONS} --station ${_sta} --max-3d-mm ${POS_MAX_3D_MM}
                --obs ${_dir}/out/obs/${_sta}.rnx ${_dir}/${_sta}.pos)
        set_tests_properties(sim_${name}_check_${_sta} PROPERTIES
            FIXTURES_REQUIRED "sim_${name}_out;sim_${name}_pos_${_sta}"
            LABELS            "absolute;sim")
    endforeach()
endfunction()

# Every component off, in the two orbit and clock modes: the geometry alone.
_sim_dataset(final ORBIT_CLOCK "${_SIM_FINAL}" OUTPUT "${_SIM_1HZ}")
_sim_position(final spp_precise.toml ${_SIM_SP3} ${_SIM_CLK})
_sim_truth(final)
_sim_dataset(none ORBIT_CLOCK "${_SIM_NONE}" OUTPUT "${_SIM_1HZ}")
_sim_position(none spp_brdc.toml)
_sim_truth(none)

# A receiver clock of 1 ms (a range of 300 km) and nothing else. The epoch tag
# is the receiver clock reading, so the geometry is that of the tag minus the
# clock: with the other sign the satellites are 8 m along their orbits from
# where a user computes them, and both the positions and the truth check fail.
_sim_dataset(clock ORBIT_CLOCK "${_SIM_FINAL}" OUTPUT "${_SIM_1HZ}"
    COMPONENTS "[components.rcv_clock]\nsource = \"builtin\"\nsigma_s = 1.0e-3\n")
_sim_position(clock spp_precise.toml ${_SIM_SP3} ${_SIM_CLK})
_sim_truth(clock)

# Receiver clock, biases and noise with their default parameters: the residuals
# of the truth check are the configured noise, and a second run of the same
# configuration writes the same bytes (on the same host: the normal deviates go
# through the log and cos of the C library).
_sim_dataset(builtin ORBIT_CLOCK "${_SIM_FINAL}" OUTPUT "${_SIM_1HZ}"
    COMPONENTS "${_SIM_CLOCK}${_SIM_BIAS}${_SIM_NOISE}")
_sim_truth(builtin --expect-reason set)
add_test(NAME sim_builtin_repeat
    COMMAND bash -c [=[rm -rf "$2" && "$0" sim "$1" --output "$2" && diff -r "$3" "$2"]=]
        $<TARGET_FILE:mrtk> ${_SIM_OUT}/builtin/sim.toml ${_SIM_OUT}/builtin/repeat ${_SIM_OUT}/builtin/out)
set_tests_properties(sim_builtin_repeat PROPERTIES
    FIXTURES_REQUIRED "igs_iflc_data;sim_builtin_out" TIMEOUT 120 LABELS "regression;sim")

# The same without noise in mode none, where the truth is the broadcast
# ephemeris: the double differences are gated to 0.01 cycles.
_sim_dataset(none_builtin ORBIT_CLOCK "${_SIM_NONE}" OUTPUT "${_SIM_1HZ}" COMPONENTS "${_SIM_CLOCK}${_SIM_BIAS}")
_sim_truth(none_builtin)

# 39 minutes with the default table rates: a satellite rises at ST02 (00:26:16),
# others set, and the broadcast record of G01 changes at 00:52:16, of most
# satellites at 01:00:00. The parts are generated by station, by span (cut at
# the change of G01, inside the arcs of every satellite in view) and by both.
_sim_dataset(long START "2026-05-01T00:26:00" END "2026-05-01T01:05:00" ORBIT_CLOCK "${_SIM_FINAL}"
    COMPONENTS "${_SIM_CLOCK}${_SIM_BIAS}${_SIM_NOISE}")
_sim_truth(long --expect-reason rise --expect-reason set
    --expect-arc "ST02,G17,L1C,1,2026-05-01T00:26:16.000,2026-05-01T01:04:59.000,-565,rise,end"
    --expect-iode "2026-05-01T00:52:16.000,G01,121,122"
    --expect-iode "2026-05-01T01:00:00.000,G02,14,15")
set(_SIM_PARTS_SH [=[
set -e
mrtk=$0; conf=$1; dir=$2
rm -rf "$dir"
for sta in ST01 ST02 ST03; do "$mrtk" sim "$conf" --stations $sta --output "$dir/$sta"; done
"$mrtk" sim "$conf" --span 2026-05-01T00:26:00 2026-05-01T00:52:16 --output "$dir/span1"
"$mrtk" sim "$conf" --span 2026-05-01T00:52:16 2026-05-01T01:05:00 --stations ST03,ST01,ST02 --output "$dir/span2"
"$mrtk" sim "$conf" --span 2026-05-01T00:40:00.500 2026-05-01T00:50:10.250 --stations ST02 --output "$dir/both"
]=])
# sim_<name>_parts_*: the parts of a dataset with the period of `long`
function(_sim_parts name)
    set(_out ${_SIM_OUT}/${name}/out)
    set(_parts ${_SIM_OUT}/${name}/parts)
    add_test(NAME sim_${name}_parts_gen
        COMMAND bash -c "${_SIM_PARTS_SH}" $<TARGET_FILE:mrtk> ${_SIM_OUT}/${name}/sim.toml ${_parts})
    set_tests_properties(sim_${name}_parts_gen PROPERTIES
        FIXTURES_REQUIRED igs_iflc_data FIXTURES_SETUP sim_${name}_parts TIMEOUT 240 LABELS "regression;sim")
    add_test(NAME sim_${name}_parts_stations
        COMMAND ${Python3_EXECUTABLE} ${_SIM_PY}/compare_sim_parts.py --union ${_out}
            ${_parts}/ST01 ${_parts}/ST02 ${_parts}/ST03)
    add_test(NAME sim_${name}_parts_spans
        COMMAND ${Python3_EXECUTABLE} ${_SIM_PY}/compare_sim_parts.py --union ${_out}
            ${_parts}/span1 ${_parts}/span2)
    add_test(NAME sim_${name}_parts_both
        COMMAND ${Python3_EXECUTABLE} ${_SIM_PY}/compare_sim_parts.py ${_out} ${_parts}/both)
    set_tests_properties(sim_${name}_parts_stations sim_${name}_parts_spans sim_${name}_parts_both
        PROPERTIES FIXTURES_REQUIRED "igs_iflc_data;sim_${name}_out;sim_${name}_parts" TIMEOUT 120
            LABELS "absolute;sim")
endfunction()
_sim_parts(long)
# a part is a dataset: its arcs keep the bounds of the whole period
add_test(NAME sim_long_parts_truth
    COMMAND ${Python3_EXECUTABLE} ${_SIM_PY}/check_sim_truth.py ${_SIM_OUT}/long/parts/span2
        --config ${_SIM_OUT}/long/sim.toml
        --expect-arc "ST02,G27,L1C,1,2026-05-01T00:26:00.000,2026-05-01T01:02:19.000,-362,start,set")
set_tests_properties(sim_long_parts_truth PROPERTIES
    FIXTURES_REQUIRED "igs_iflc_data;sim_long_out;sim_long_parts" TIMEOUT 120 LABELS "absolute;sim")

# The ionosphere alone: it cancels in the ionosphere-free combination, so the
# positions are the given ones only when its sign and its frequency factor are
# the same as those of the positioning engines. The largest 3D offset has a
# wider bound than without the ionosphere: there C1C and C2W are the same number
# and are rounded alike, here their rounding errors are independent, which makes
# the ionosphere-free combination three times noisier (3D RMS 1.3 mm instead of
# 0.45 mm, largest offset 3.2 mm). The mean offset keeps its bound.
_sim_dataset(iono ORBIT_CLOCK "${_SIM_FINAL}" OUTPUT "${_SIM_1HZ}" COMPONENTS "${_SIM_IONO}")
_sim_position(iono spp_precise.toml ${_SIM_SP3} ${_SIM_CLK} MAX_3D_MM 5)
_sim_truth(iono)

# Troposphere and ionosphere without noise, with each mapping function: every
# observation is rebuilt to the rounding from tropo.csv, iono.csv and the
# models of scripts/tests/sim_model.py. tropo.csv and iono.csv have their
# default rate of 30 s and are interpolated linearly, as a user does.
_sim_dataset(atmos ORBIT_CLOCK "${_SIM_FINAL}" OUTPUT "${_SIM_1HZ}"
    COMPONENTS "${_SIM_CLOCK}${_SIM_BIAS}${_SIM_IONO}${_SIM_TROPO}")
_sim_truth(atmos)
_sim_dataset(atmos_nmf ORBIT_CLOCK "${_SIM_FINAL}" OUTPUT "${_SIM_1HZ}"
    COMPONENTS "${_SIM_IONO}${_SIM_TROPO}[conventions]\ntropo_mapping = \"NMF\"\n")
_sim_truth(atmos_nmf)

# A process that is larger than the mean wet delay: the dataset is generated,
# with a warning for each station whose wet delay goes below zero.
_sim_dataset(dry ORBIT_CLOCK "${_SIM_FINAL}" OUTPUT "${_SIM_1HZ}"
    COMPONENTS "[components.troposphere]\nsource = \"builtin\"\nsigma_m = 0.2\ntau_s = 600\n")
_sim_truth(dry)
set_tests_properties(sim_dry_gen PROPERTIES PASS_REGULAR_EXPRESSION
    "station ST01: the zenith wet delay is negative at 88 of 600 epochs, smallest value -0.0532 m at 2026-05-01T00:39:30.000 [^\n]*\n[^\n]*station ST02: the zenith wet delay is negative at 162 of 600 epochs, smallest value -0.0902 m at 2026-05-01T00:35:00.000 [^\n]*\n[^\n]*3 stations, 600 epochs")

# Multipath alone, short enough in time to go through many correlation times:
# the check computes the same random process and finds every value of it.
_sim_dataset(multipath ORBIT_CLOCK "${_SIM_FINAL}" OUTPUT "${_SIM_1HZ}"
    COMPONENTS "[components.multipath]\nsource = \"builtin\"\ntau_s = 20\nelevation_dependence = \"cosecant\"\n")
_sim_truth(multipath)

# Every builtin component over the period of `long`, whole and in parts: the
# multipath and the wet delay are processes in time, which a part takes from
# the period start on.
_sim_dataset(all START "2026-05-01T00:26:00" END "2026-05-01T01:05:00" ORBIT_CLOCK "${_SIM_FINAL}"
    COMPONENTS "${_SIM_CLOCK}${_SIM_BIAS}${_SIM_NOISE}${_SIM_IONO}${_SIM_TROPO}[components.multipath]\nsource = \"builtin\"\n")
_sim_truth(all --expect-reason rise --expect-reason set)
_sim_parts(all)

# Rows of the tables with a rate in parts by span (sim-truth.md section 5.2):
# whatever the rates and the cuts, every observation of a part lies between two
# rows of its tables, and the parts together have the rows of the whole dataset
# when no rate is shorter than half the observation interval.
#   rows_short  rates of 1 s at an interval of 5 s: at each cut the rows of three
#               epochs are in no part. iode_changes.csv is complete: the record of
#               G01 changes at the second cut.
#   rows_half   rates of half the interval: complete
#   rows_fast   parts that start 50 ms after a row, less than a light time
#   rows_fine   rates shorter than a light time
function(_sim_rows name start end interval rate cuts absent)
    set(_rates "")
    foreach(_tab sat_orbit_clock sat_bias rcv_bias tropo iono)
        list(APPEND _rates "${_tab} = ${rate}")
    endforeach()
    list(JOIN _rates ", " _rates)
    _sim_dataset(${name} START "${start}" END "${end}" INTERVAL ${interval} ORBIT_CLOCK "${_SIM_FINAL}"
        OUTPUT "table_rates_s = { ${_rates} }" COMPONENTS "${_SIM_CLOCK}${_SIM_BIAS}${_SIM_IONO}${_SIM_TROPO}")
    set(_dir ${_SIM_OUT}/${name})
    set(_sh "set -e\nrm -rf \"$2\"\n")
    set(_parts "")
    set(_from "${start}")
    set(_n 0)
    foreach(_to ${cuts} ${end})
        math(EXPR _n "${_n} + 1")
        string(APPEND _sh "\"$0\" sim \"$1\" --span ${_from} ${_to} --output \"$2/${_n}\"\n")
        list(APPEND _parts ${_dir}/parts/${_n})
        set(_from "${_to}")
    endforeach()
    add_test(NAME sim_${name}_parts_gen COMMAND bash -c "${_sh}" $<TARGET_FILE:mrtk> ${_dir}/sim.toml ${_dir}/parts)
    set_tests_properties(sim_${name}_parts_gen PROPERTIES
        FIXTURES_REQUIRED igs_iflc_data FIXTURES_SETUP sim_${name}_parts TIMEOUT 120 LABELS "regression;sim")
    set(_expect "")
    if(absent)
        foreach(_tab sat_orbit_clock sat_bias rcv_bias tropo iono)
            list(APPEND _expect --expect-absent ${_tab}.csv=${absent})
        endforeach()
    endif()
    add_test(NAME sim_${name}_parts_spans
        COMMAND ${Python3_EXECUTABLE} ${_SIM_PY}/compare_sim_parts.py --union ${_expect} ${_dir}/out ${_parts})
    add_test(NAME sim_${name}_parts_truth
        COMMAND bash -c [=[set -e; for part in "${@:4}"; do "$1" "$2" "$part" --config "$3"; done]=]
            truth ${Python3_EXECUTABLE} ${_SIM_PY}/check_sim_truth.py ${_dir}/sim.toml ${_dir}/out ${_parts})
    set_tests_properties(sim_${name}_parts_spans sim_${name}_parts_truth PROPERTIES
        FIXTURES_REQUIRED "igs_iflc_data;sim_${name}_out;sim_${name}_parts" TIMEOUT 120 LABELS "absolute;sim")
endfunction()
_sim_rows(rows_short 2026-05-01T00:51:30 2026-05-01T00:53:00 5.0 1.0 "2026-05-01T00:51:57;2026-05-01T00:52:20" 6)
_sim_rows(rows_half 2026-05-01T00:51:30 2026-05-01T00:53:00 5.0 2.5 "2026-05-01T00:51:57;2026-05-01T00:52:20" 0)
_sim_rows(rows_fast 2026-05-01T00:30:00 2026-05-01T00:30:04 0.05 1.0 "2026-05-01T00:30:01.050;2026-05-01T00:30:02.500" 0)
_sim_rows(rows_fine 2026-05-01T00:30:00 2026-05-01T00:30:02 0.05 0.05 "2026-05-01T00:30:01.050" 0)

# External inputs (scripts/tests/craft_sim_external.py): analytic series with
# each interpolation, a STEC that is negative in places, and noise and
# multipath per station. The check reads the files and interpolates them itself.
function(_sim_external var dir interp)
    set(_text "")
    foreach(_item ${interp})
        string(REPLACE "=" ";" _pair ${_item})
        list(GET _pair 0 _comp)
        list(GET _pair 1 _method)
        string(APPEND _text "[components.${_comp}]\nsource = \"external\"\n")
        if(_comp STREQUAL "ionosphere")
            set(_file iono.csv)
        elseif(_comp STREQUAL "troposphere")
            set(_file tropo.csv)
        elseif(_method STREQUAL "toml")
            set(_file ${_comp}.toml)
        else()
            set(_file ${_comp}.csv)
        endif()
        string(APPEND _text "file = \"${dir}/${_file}\"\n")
        if(NOT _method MATCHES "^(toml|schedule)$")
            string(APPEND _text "interp = \"${_method}\"\n")
        endif()
    endforeach()
    set(${var} "${_text}" PARENT_SCOPE)
endfunction()
set(_SIM_EXT ${_SIM_OUT}/external_inputs)
add_test(NAME sim_external_inputs
    COMMAND ${Python3_EXECUTABLE} ${_SIM_PY}/craft_sim_external.py --out ${_SIM_EXT}
        --start 2026-05-01T00:30:00 --duration 600)
set_tests_properties(sim_external_inputs PROPERTIES
    FIXTURES_SETUP sim_external_inputs TIMEOUT 60 LABELS "regression;sim")
_sim_external(_components ${_SIM_EXT}
    "sat_code_bias=hold;sat_phase_bias=linear;rcv_clock=cubic;rcv_code_bias=linear;rcv_phase_bias=cubic;ionosphere=cubic;troposphere=linear;multipath=toml")
_sim_dataset(external FIXTURES sim_external_inputs ORBIT_CLOCK "${_SIM_FINAL}" OUTPUT "${_SIM_1HZ}"
    COMPONENTS "${_components}")
_sim_truth(external)
set_property(TEST sim_external_truth APPEND PROPERTY FIXTURES_REQUIRED sim_external_inputs)
add_test(NAME sim_external_part
    COMMAND bash -c [=[rm -rf "$3" && "$0" sim "$1" --stations ST02,ST03 --span 2026-05-01T00:33:10 2026-05-01T00:36:00 --output "$3" && "$4" "$5" "$2" "$3"]=]
        $<TARGET_FILE:mrtk> ${_SIM_OUT}/external/sim.toml ${_SIM_OUT}/external/out ${_SIM_OUT}/external/part
        ${Python3_EXECUTABLE} ${_SIM_PY}/compare_sim_parts.py)
set_tests_properties(sim_external_part PROPERTIES
    FIXTURES_REQUIRED "igs_iflc_data;sim_external_inputs;sim_external_out" TIMEOUT 120 LABELS "absolute;sim")
_sim_external(_components ${_SIM_EXT} "noise=toml;multipath=toml;ionosphere=linear")
_sim_dataset(external_noise FIXTURES sim_external_inputs ORBIT_CLOCK "${_SIM_FINAL}" OUTPUT "${_SIM_1HZ}"
    COMPONENTS "${_components}")
_sim_truth(external_noise)
set_property(TEST sim_external_noise_truth APPEND PROPERTY FIXTURES_REQUIRED sim_external_inputs)

# A parameter file with the values of the builtin model gives the same
# observations as the builtin source: the random numbers are the same.
file(WRITE ${_SIM_OUT}/params/noise.toml
    "[default]\ncode_sigma_m = 0.3\nphase_sigma_m = 0.003\nelevation_dependence = \"cosecant\"\n")
file(WRITE ${_SIM_OUT}/params/multipath.toml
    "[default]\ncode_sigma_m = 0.3\nphase_sigma_m = 0.003\ntau_s = 100\nelevation_dependence = \"none\"\n")
_sim_dataset(params_builtin ORBIT_CLOCK "${_SIM_FINAL}"
    COMPONENTS "${_SIM_NOISE}[components.multipath]\nsource = \"builtin\"\n")
_sim_external(_components ${_SIM_OUT}/params "noise=toml;multipath=toml")
_sim_dataset(params_file ORBIT_CLOCK "${_SIM_FINAL}" COMPONENTS "${_components}")
add_test(NAME sim_params_same
    COMMAND ${Python3_EXECUTABLE} ${_SIM_PY}/compare_sim_obs.py --max-diff 0
        ${_SIM_OUT}/params_builtin/out ${_SIM_OUT}/params_file/out)
set_tests_properties(sim_params_same PROPERTIES
    FIXTURES_REQUIRED "sim_params_builtin_out;sim_params_file_out" TIMEOUT 60 LABELS "absolute;sim")

# The truth tables of `atmos` as external files give the observations of `atmos`.
add_test(NAME sim_tables_inputs
    COMMAND ${Python3_EXECUTABLE} ${_SIM_PY}/craft_sim_external.py --out ${_SIM_OUT}/tables_inputs
        --from-dataset ${_SIM_OUT}/atmos/out)
set_tests_properties(sim_tables_inputs PROPERTIES
    FIXTURES_REQUIRED sim_atmos_out FIXTURES_SETUP sim_tables_inputs TIMEOUT 60 LABELS "regression;sim")
_sim_external(_components ${_SIM_OUT}/tables_inputs
    "sat_code_bias=hold;sat_phase_bias=hold;rcv_clock=linear;rcv_code_bias=hold;rcv_phase_bias=hold;ionosphere=linear;troposphere=linear")
_sim_dataset(tables FIXTURES sim_tables_inputs ORBIT_CLOCK "${_SIM_FINAL}" OUTPUT "${_SIM_1HZ}"
    COMPONENTS "${_components}")
add_test(NAME sim_tables_same
    COMMAND ${Python3_EXECUTABLE} ${_SIM_PY}/compare_sim_obs.py ${_SIM_OUT}/atmos/out ${_SIM_OUT}/tables/out)
set_tests_properties(sim_tables_same PROPERTIES
    FIXTURES_REQUIRED "sim_atmos_out;sim_tables_out" TIMEOUT 60 LABELS "absolute;sim")

# External files that are refused, with the message that names the cause.
add_test(NAME sim_external_errors
    COMMAND ${Python3_EXECUTABLE} ${_SIM_PY}/check_sim_external_errors.py --mrtk $<TARGET_FILE:mrtk>
        --config ${_SIM_OUT}/external/sim.toml --inputs ${_SIM_EXT} --work ${_SIM_OUT}/external_errors)
set_tests_properties(sim_external_errors PROPERTIES
    FIXTURES_REQUIRED "igs_iflc_data;sim_external_inputs" TIMEOUT 120 LABELS "regression;sim")

# Slips and outages over the period of `long`, without noise: every arc, slip,
# outage and loss-of-lock indicator is computed again from the configuration.
#   events          schedules (scripts/tests/craft_sim_events.py says what they
#                   hold), with a receiver phase bias that has a step at each
#                   receiver reset (external, `hold`)
#   events_reverse  the same schedules with their rows in reverse order: the
#                   same dataset
#   events_builtin  the builtin models at rates high enough for every kind of
#                   event, half of the slips with an indicator
#   events_again    the outages.csv of events_builtin as a schedule: the same dataset
#   events_clkgap, events_satgap  (below) slips and outages at the ends of a gap of
#                   the clock product
#   events_edge     two minutes with a slip at a rise, which is not injected, and
#                   builtin outages that last to the end of the period, which is
#                   not a multiple of the interval
# The parts are cut at a slip of ST01, inside an outage of ST02 and at the first
# epoch after an outage of ST03.
foreach(_order forward reverse)
    set(_option "")
    if(_order STREQUAL "reverse")
        set(_option --reverse)
    endif()
    add_test(NAME sim_events_inputs_${_order}
        COMMAND ${Python3_EXECUTABLE} ${_SIM_PY}/craft_sim_events.py --out ${_SIM_OUT}/events_inputs/${_order} ${_option})
    set_tests_properties(sim_events_inputs_${_order} PROPERTIES
        FIXTURES_SETUP sim_events_inputs TIMEOUT 60 LABELS "regression;sim")
    _sim_external(_events_${_order} ${_SIM_OUT}/events_inputs/${_order}
        "rcv_phase_bias=hold;slips=schedule;outages=schedule")
endforeach()
set(_SIM_LONG START "2026-05-01T00:26:00" END "2026-05-01T01:05:00" ORBIT_CLOCK "${_SIM_FINAL}")
set(_components "${_SIM_CLOCK}[components.sat_phase_bias]\nsource = \"builtin\"\n")
_sim_dataset(events ${_SIM_LONG} FIXTURES sim_events_inputs COMPONENTS "${_components}${_events_forward}")
_sim_dataset(events_reverse ${_SIM_LONG} FIXTURES sim_events_inputs COMPONENTS "${_components}${_events_reverse}")
# G17 rises at ST02 at 00:26:16, in an outage: its arc starts with the first
# epoch after it. G10 would set there at 00:43:32, the first epoch of an outage.
# G27 sets at ST03 at the epoch of a reset. A slip can leave the range of a new
# ambiguity, and G07 slips twice in a row. The slip of ST01 at 00:52:16 is the
# first epoch of a part.
_sim_truth(events
    --expect-arc "ST02,G17,L1C,1,2026-05-01T00:26:30.000,2026-05-01T00:33:00.000,-565,outage,slip"
    --expect-arc "ST02,G10,L1C,4,2026-05-01T00:34:00.000,2026-05-01T00:43:31.000,669,slip,outage"
    --expect-arc "ST03,G27,L1C,1,2026-05-01T00:26:05.000,2026-05-01T00:43:42.000,-368,outage,set"
    --expect-arc "ST03,G01,L1C,2,2026-05-01T00:35:00.000,2026-05-01T00:35:59.000,-1000517,slip,slip"
    --expect-arc "ST02,G01,L1C,6,2026-05-01T00:46:11.000,2026-05-01T00:50:59.000,862,receiver_reset,outage"
    --expect-slip "2026-05-01T00:50:01.000,ST02,G07,L2W,6,7,-1,true"
    --expect-slip "2026-05-01T00:52:16.000,ST01,G01,L1C,3,4,-17,false"
    --expect-slip "2026-05-01T01:04:59.000,ST02,G02,L1C,7,8,11,true"
    --expect-outage "ST02,2026-05-01T00:46:10.500,2026-05-01T00:46:10.500,receiver_reset")
set_property(TEST sim_events_truth APPEND PROPERTY FIXTURES_REQUIRED sim_events_inputs)
_sim_parts(events)
set_property(TEST sim_events_parts_gen APPEND PROPERTY FIXTURES_REQUIRED sim_events_inputs)
add_test(NAME sim_events_parts_truth
    COMMAND ${Python3_EXECUTABLE} ${_SIM_PY}/check_sim_truth.py ${_SIM_OUT}/events/parts/span2
        --config ${_SIM_OUT}/events/sim.toml
        --expect-slip "2026-05-01T00:52:16.000,ST01,G01,L1C,3,4,-17,false")
set_tests_properties(sim_events_parts_truth PROPERTIES
    FIXTURES_REQUIRED "igs_iflc_data;sim_events_inputs;sim_events_parts" TIMEOUT 120 LABELS "absolute;sim")
add_test(NAME sim_events_errors
    COMMAND ${Python3_EXECUTABLE} ${_SIM_PY}/check_sim_external_errors.py --events --mrtk $<TARGET_FILE:mrtk>
        --config ${_SIM_OUT}/events/sim.toml --inputs ${_SIM_OUT}/events_inputs/forward
        --work ${_SIM_OUT}/events_errors)
set_tests_properties(sim_events_errors PROPERTIES
    FIXTURES_REQUIRED "igs_iflc_data;sim_events_inputs" TIMEOUT 120 LABELS "regression;sim")
set(_SIM_SLIPS "[components.slips]\nsource = \"builtin\"\nsignal_rate_per_h = 2\nsatellite_rate_per_h = 1.5\nstation_rate_per_h = 6\nmax_delta_cyc = 40\nlli_fraction = 0.5\n")
set(_components "${_components}[components.rcv_phase_bias]\nsource = \"builtin\"\n${_SIM_SLIPS}[components.outages]\n")
_sim_dataset(events_builtin ${_SIM_LONG}
    COMPONENTS "${_components}source = \"builtin\"\nrate_per_day = 100\nmean_length_s = 60\nreset_rate_per_day = 100\n")
_sim_truth(events_builtin --min-slips 100 --expect-reason slip --expect-reason outage --expect-reason receiver_reset)
_sim_parts(events_builtin)
_sim_dataset(events_again ${_SIM_LONG} FIXTURES sim_events_builtin_out
    COMPONENTS "${_components}source = \"external\"\nfile = \"${_SIM_OUT}/events_builtin/out/outages.csv\"\n")
_sim_dataset(events_edge START "2026-05-01T00:26:00" END "2026-05-01T00:27:59.500" ORBIT_CLOCK "${_SIM_FINAL}"
    FIXTURES sim_events_inputs
    COMPONENTS "[components.slips]\nsource = \"external\"\nfile = \"${_SIM_OUT}/events_inputs/forward/rise.csv\"\n[components.outages]\nsource = \"builtin\"\nrate_per_day = 1000\nmean_length_s = 1000000\n")
_sim_truth(events_edge
    --expect-arc "ST02,G17,L1C,1,2026-05-01T00:26:16.000,2026-05-01T00:27:59.000,-565,rise,end"
    --expect-slip "2026-05-01T00:26:17.000,ST02,G17,L2W,1,2,-6,true"
    --expect-outage "ST01,2026-05-01T00:26:18.000,2026-05-01T00:27:59.500,data_gap")
set_property(TEST sim_events_edge_truth APPEND PROPERTY FIXTURES_REQUIRED sim_events_inputs)
foreach(_pair "events;events_reverse" "events_builtin;events_again")
    list(GET _pair 0 _first)
    list(GET _pair 1 _second)
    add_test(NAME sim_${_second}_same
        COMMAND diff -r -x manifest.json ${_SIM_OUT}/${_first}/out ${_SIM_OUT}/${_second}/out)
    set_tests_properties(sim_${_second}_same PROPERTIES
        FIXTURES_REQUIRED "sim_${_first}_out;sim_${_second}_out" TIMEOUT 60 LABELS "regression;sim")
endforeach()

# Cases the test data does not have, made from it (scripts/tests/craft_sim_inputs.py):
#   gap        G02 has no broadcast record and G07 is unhealthy: both are
#              observed, and the user decides what to exclude. G14 has no clock
#              from 00:33:00 to 00:36:00: its arcs end and start again with the
#              reason no_orbit_clock.
#   none_edit  the same navigation file in mode none: G02 has no truth and is
#              not observed, G07 is.
#   multi      the orbit and the clock product in two files each, cut inside
#              the period: the dataset is the one of `builtin`.
#   overlap    three files each that hold the same epochs: one with every
#              value moved, then the two halves of the satellites. The later
#              file is used for a satellite that two files hold, so the
#              dataset is again the one of `builtin`.
add_test(NAME sim_inputs_gen
    COMMAND ${Python3_EXECUTABLE} ${_SIM_PY}/craft_sim_inputs.py --nav ${_SIM_NAV} --sp3 ${_SIM_SP3}
        --clk ${_SIM_CLK} --out ${_SIM_EDIT} --drop-nav G02 --unhealthy G07
        --clk-gap G14 00:33:00 00:36:00 --split 00:35:00
        --clk-epochs 00:33:30 00:37:30 --sp3-epochs 00:35:00 00:35:00
        --far-gap 00:40:00 03:00:00 00:50:00)
set_tests_properties(sim_inputs_gen PROPERTIES
    FIXTURES_REQUIRED igs_iflc_data FIXTURES_SETUP sim_inputs TIMEOUT 60 LABELS "regression;sim")

_sim_dataset(gap FIXTURES sim_inputs OUTPUT "${_SIM_1HZ}" COMPONENTS "${_SIM_CLOCK}${_SIM_BIAS}"
    ORBIT_CLOCK "mode = \"final-product\"\nnav = [\"${_SIM_EDIT}/nav_edit.rnx\"]\nsp3 = [\"${_SIM_SP3}\"]\nclk = [\"${_SIM_EDIT}/clk_gap.clk\"]")
# The observation of G14 at 00:32:30 has its truth a light time earlier, and no
# row follows it: one record per station (3 of 17970) is not between two rows.
_sim_truth(gap --no-brdc G02 --health G07=63 --max-outside 0.0005
    --expect-arc "ST01,G14,L1C,1,2026-05-01T00:30:00.000,2026-05-01T00:32:30.000,-155,start,no_orbit_clock"
    --expect-arc "ST01,G14,L1C,2,2026-05-01T00:36:31.000,2026-05-01T00:39:59.000,-856,no_orbit_clock,end")
# a part that starts after the first arc of G14 ended: its second arc keeps the
# number 2. In the whole dataset sat_bias.csv, with a rate of 30 s, has no row of
# G14 after 00:32:00 either: 30 epochs more at each station without a row after them.
add_test(NAME sim_gap_part
    COMMAND bash -c [=[rm -rf "$3" && "$0" sim "$1" --span 2026-05-01T00:35:00 2026-05-01T00:40:00 --output "$3" && "$4" "${@:5}" "$2" "$3"]=]
        $<TARGET_FILE:mrtk> ${_SIM_OUT}/gap/sim.toml ${_SIM_OUT}/gap/out ${_SIM_OUT}/gap/part
        ${Python3_EXECUTABLE} ${_SIM_PY}/compare_sim_parts.py --expect-open 93)
set_tests_properties(sim_gap_part PROPERTIES
    FIXTURES_REQUIRED "igs_iflc_data;sim_inputs;sim_gap_out" TIMEOUT 120 LABELS "absolute;sim")
# a part inside the second arc of G14: the first arc in its table has the number
# 2 and starts before the part, and not with a slip
add_test(NAME sim_gap_part_truth
    COMMAND bash -c [=[rm -rf "$2" && "$0" sim "$1" --span 2026-05-01T00:37:00 2026-05-01T00:40:00 --output "$2" && "$3" "$4" "$2" --config "$1" "${@:5}"]=]
        $<TARGET_FILE:mrtk> ${_SIM_OUT}/gap/sim.toml ${_SIM_OUT}/gap/part_late
        ${Python3_EXECUTABLE} ${_SIM_PY}/check_sim_truth.py --no-brdc G02 --health G07=63
        --expect-arc "ST01,G14,L1C,2,2026-05-01T00:36:31.000,2026-05-01T00:39:59.000,-856,no_orbit_clock,end")
set_tests_properties(sim_gap_part_truth PROPERTIES
    FIXTURES_REQUIRED "igs_iflc_data;sim_inputs" TIMEOUT 120 LABELS "absolute;sim")

# Epochs that a product misses for all satellites (#818). The interpolation
# has records on both sides and gives a value: it is not a truth. Every
# satellite loses its truth between the records on the two sides of the gap,
# and has it again outside it.
#   clkgap  no clock epoch from 00:33:30 to 00:37:30
#   sp3gap  no orbit epoch 00:35:00; outside the gap the truth is the
#           interpolation over it, so the checks of the dataset hold there too
# The last observation before the gap has its epoch at the last record before
# it, and the first one after it a second after the next record: their truth is
# that of the transmit time, a light time earlier.
_sim_dataset(clkgap FIXTURES sim_inputs OUTPUT "${_SIM_1HZ}" COMPONENTS "${_SIM_CLOCK}${_SIM_BIAS}"
    ORBIT_CLOCK "mode = \"final-product\"\nnav = [\"${_SIM_NAV}\"]\nsp3 = [\"${_SIM_SP3}\"]\nclk = [\"${_SIM_EDIT}/clk_epochs.clk\"]")
_sim_dataset(sp3gap START "2026-05-01T00:27:00" END "2026-05-01T00:43:00" FIXTURES sim_inputs
    OUTPUT "${_SIM_1HZ}" COMPONENTS "${_SIM_CLOCK}${_SIM_BIAS}"
    ORBIT_CLOCK "mode = \"final-product\"\nnav = [\"${_SIM_NAV}\"]\nsp3 = [\"${_SIM_EDIT}/sp3_epochs.sp3\"]\nclk = [\"${_SIM_CLK}\"]")
_sim_truth(clkgap --no-truth 2026-05-01T00:33:00.000 2026-05-01T00:38:00.000
    --expect-arc "ST01,G01,L1C,1,2026-05-01T00:30:00.000,2026-05-01T00:33:00.000,551,start,no_orbit_clock"
    --expect-arc "ST01,G01,L1C,2,2026-05-01T00:38:01.000,2026-05-01T00:39:59.000,-507,no_orbit_clock,end")
_sim_truth(sp3gap --no-truth 2026-05-01T00:30:00.000 2026-05-01T00:40:00.000
    --expect-arc "ST01,G01,L1C,1,2026-05-01T00:27:00.000,2026-05-01T00:30:00.000,551,start,no_orbit_clock"
    --expect-arc "ST01,G01,L1C,2,2026-05-01T00:40:01.000,2026-05-01T00:42:59.000,-507,no_orbit_clock,end")
# Slips, outages and resets at the ends of a clock gap, of all satellites
# (events_clkgap) and of G14 alone (events_satgap): which cause the arcs name
# where the truth and the station come and go together (sim-input.md section 4).
#   ST01  slips: at the last epoch before the gap (an arc of one epoch), at the
#         first epochs without and with a truth (not injected), and one epoch
#         later; in events_satgap an outage that starts before the gap and is
#         over within it
#   ST02  resets at the first epoch without a truth and at the first one with it
#   ST03  outages over the start and over the end of the gap
function(_sim_gap_events name clk schedule)
    set(_in ${_SIM_OUT}/events_inputs/forward/${schedule})
    _sim_dataset(${name} FIXTURES "sim_inputs;sim_events_inputs" OUTPUT "${_SIM_1HZ}"
        ORBIT_CLOCK "mode = \"final-product\"\nnav = [\"${_SIM_NAV}\"]\nsp3 = [\"${_SIM_SP3}\"]\nclk = [\"${_SIM_EDIT}/${clk}\"]"
        COMPONENTS "${_SIM_CLOCK}${_SIM_BIAS}[components.slips]\nsource = \"external\"\nfile = \"${_in}_slips.csv\"\n[components.outages]\nsource = \"external\"\nfile = \"${_in}_outages.csv\"\n")
    _sim_truth(${name} ${ARGN})
    set_property(TEST sim_${name}_truth APPEND PROPERTY FIXTURES_REQUIRED sim_events_inputs)
endfunction()
_sim_gap_events(events_clkgap clk_epochs.clk gap_all --no-truth 2026-05-01T00:33:00.000 2026-05-01T00:38:00.000
    --expect-arc "ST01,G01,L1C,2,2026-05-01T00:33:00.000,2026-05-01T00:33:00.000,556,slip,no_orbit_clock"
    --expect-arc "ST01,G01,L2W,2,2026-05-01T00:38:01.000,2026-05-01T00:38:01.000,935,no_orbit_clock,slip"
    --expect-arc "ST02,G01,L1C,1,2026-05-01T00:30:00.000,2026-05-01T00:33:00.000,-725,start,no_orbit_clock"
    --expect-arc "ST02,G01,L1C,2,2026-05-01T00:38:01.000,2026-05-01T00:39:59.000,-950,receiver_reset,end"
    --expect-arc "ST03,G01,L1C,1,2026-05-01T00:30:00.000,2026-05-01T00:32:49.000,-517,start,outage"
    --expect-arc "ST03,G01,L1C,2,2026-05-01T00:38:10.000,2026-05-01T00:39:59.000,695,outage,end")
set_tests_properties(sim_events_clkgap_gen PROPERTIES PASS_REGULAR_EXPRESSION
    "station ST01: 21 slips of the schedule not injected: 1 where the signal was not tracked, 20 at the first epoch of an arc\n[^\n]*3 stations, 600 epochs")
_sim_gap_events(events_satgap clk_gap.clk gap_one --max-outside 0.0005
    --expect-arc "ST01,G14,L1C,1,2026-05-01T00:30:00.000,2026-05-01T00:31:59.000,-155,start,outage"
    --expect-arc "ST01,G14,L1C,2,2026-05-01T00:36:31.000,2026-05-01T00:36:31.000,-856,no_orbit_clock,slip"
    --expect-arc "ST02,G14,L1C,1,2026-05-01T00:30:00.000,2026-05-01T00:32:30.000,-72,start,no_orbit_clock"
    --expect-arc "ST02,G14,L1C,2,2026-05-01T00:36:31.000,2026-05-01T00:39:59.000,-968,receiver_reset,end"
    --expect-arc "ST02,G01,L1C,2,2026-05-01T00:32:31.000,2026-05-01T00:36:30.000,-950,receiver_reset,receiver_reset"
    --expect-arc "ST03,G14,L1C,2,2026-05-01T00:36:31.000,2026-05-01T00:39:59.000,321,outage,end")
set_tests_properties(sim_events_satgap_gen PROPERTIES PASS_REGULAR_EXPRESSION
    "station ST01: 3 slips of the schedule not injected: 1 where the signal was not tracked, 2 at the first epoch of an arc\n[^\n]*3 stations, 600 epochs")
# neargap ends five minutes before the orbit gap: the interpolation window
# reaches over it, and every satellite keeps its truth. The gap is in the
# warning of all three.
_sim_dataset(neargap START "2026-05-01T00:24:00" END "2026-05-01T00:25:00" FIXTURES sim_inputs
    OUTPUT "${_SIM_1HZ}" COMPONENTS "${_SIM_CLOCK}${_SIM_BIAS}"
    ORBIT_CLOCK "mode = \"final-product\"\nnav = [\"${_SIM_NAV}\"]\nsp3 = [\"${_SIM_EDIT}/sp3_epochs.sp3\"]\nclk = [\"${_SIM_CLK}\"]")
_sim_truth(neargap)
# fargap has a clock gap from 00:40:00 to 03:00:00 and an orbit product that ends
# at 00:50:00: halfway in the gap no satellite has a value, and the command
# warns of it all the same.
_sim_dataset(fargap START "2026-05-01T00:39:00" END "2026-05-01T00:42:00" FIXTURES sim_inputs
    OUTPUT "${_SIM_1HZ}" COMPONENTS "${_SIM_CLOCK}${_SIM_BIAS}"
    ORBIT_CLOCK "mode = \"final-product\"\nnav = [\"${_SIM_NAV}\"]\nsp3 = [\"${_SIM_EDIT}/sp3_far.sp3\"]\nclk = [\"${_SIM_EDIT}/clk_far.clk\"]")
_sim_truth(fargap --no-truth 2026-05-01T00:40:00.000 2026-05-01T03:00:00.000 --expect-reason no_orbit_clock)
set_tests_properties(sim_fargap_gen PROPERTIES PASS_REGULAR_EXPRESSION
    "clock product has no epoch between 2026/05/01 00:40:00 and 2026/05/01 03:00:00: [^\n]*\n[^\n]*3 stations, 180 epochs")
set_tests_properties(sim_clkgap_gen PROPERTIES PASS_REGULAR_EXPRESSION
    "clock product has no epoch between 2026/05/01 00:33:00 and 2026/05/01 00:38:00: [^\n]*\n[^\n]*3 stations, 600 epochs")
set_tests_properties(sim_sp3gap_gen PROPERTIES PASS_REGULAR_EXPRESSION
    "orbit product has no epoch between 2026/05/01 00:30:00 and 2026/05/01 00:40:00: [^\n]*\n[^\n]*3 stations, 960 epochs")
set_tests_properties(sim_neargap_gen PROPERTIES PASS_REGULAR_EXPRESSION
    "orbit product has no epoch between 2026/05/01 00:30:00 and 2026/05/01 00:40:00: [^\n]*\n[^\n]*3 stations, 60 epochs")

# A period that starts at the first record of both products: the first epoch has
# its transmit times before that record, where there is no truth, and so no
# observation, and no table has a row there (sim-truth.md sections 4 and 5.2).
_sim_dataset(first START "2026-05-01T00:00:00" END "2026-05-01T00:01:00" ORBIT_CLOCK "${_SIM_FINAL}"
    OUTPUT "${_SIM_1HZ}" COMPONENTS "${_SIM_CLOCK}${_SIM_BIAS}")
_sim_truth(first --no-truth 2026-04-30T23:59:00.000 2026-05-01T00:00:00.000 --expect-reason no_orbit_clock)
set_tests_properties(sim_first_gen PROPERTIES PASS_REGULAR_EXPRESSION
    "period starts at the first record of a product: [^\n]*\n[^\n]*3 stations, 60 epochs")
_sim_dataset(none_edit FIXTURES sim_inputs OUTPUT "${_SIM_1HZ}" COMPONENTS "${_SIM_CLOCK}${_SIM_BIAS}"
    ORBIT_CLOCK "mode = \"none\"\nnav = [\"${_SIM_EDIT}/nav_edit.rnx\"]")
_sim_truth(none_edit --unobserved G02 --health G07=63)
_sim_dataset(multi FIXTURES sim_inputs OUTPUT "${_SIM_1HZ}" COMPONENTS "${_SIM_CLOCK}${_SIM_BIAS}${_SIM_NOISE}"
    ORBIT_CLOCK "mode = \"final-product\"\nnav = [\"${_SIM_NAV}\"]\nsp3 = [\"${_SIM_EDIT}/sp3_a.sp3\", \"${_SIM_EDIT}/sp3_b.sp3\"]\nclk = [\"${_SIM_EDIT}/clk_a.clk\", \"${_SIM_EDIT}/clk_b.clk\"]")
add_test(NAME sim_multi_same
    COMMAND bash -c [=[diff -r -x manifest.json "$0" "$1" && grep -q '"file": "sp3_b.sp3"' "$1/manifest.json"]=]
        ${_SIM_OUT}/builtin/out ${_SIM_OUT}/multi/out)
set_tests_properties(sim_multi_same PROPERTIES
    FIXTURES_REQUIRED "sim_builtin_out;sim_multi_out" TIMEOUT 60 LABELS "regression;sim")
_sim_dataset(overlap FIXTURES sim_inputs OUTPUT "${_SIM_1HZ}" COMPONENTS "${_SIM_CLOCK}${_SIM_BIAS}${_SIM_NOISE}"
    ORBIT_CLOCK "mode = \"final-product\"\nnav = [\"${_SIM_NAV}\"]\nsp3 = [\"${_SIM_EDIT}/sp3_shift.sp3\", \"${_SIM_EDIT}/sp3_odd.sp3\", \"${_SIM_EDIT}/sp3_even.sp3\"]\nclk = [\"${_SIM_EDIT}/clk_shift.clk\", \"${_SIM_EDIT}/clk_odd.clk\", \"${_SIM_EDIT}/clk_even.clk\"]")
add_test(NAME sim_overlap_same
    COMMAND bash -c [=[diff -r -x manifest.json "$0" "$1" && grep -q '"file": "sp3_even.sp3"' "$1/manifest.json"]=]
        ${_SIM_OUT}/builtin/out ${_SIM_OUT}/overlap/out)
set_tests_properties(sim_overlap_same PROPERTIES
    FIXTURES_REQUIRED "sim_builtin_out;sim_overlap_out" TIMEOUT 60 LABELS "regression;sim")

# Times that are not whole seconds: the period starts at a quarter of a second
# and the tables have rates of 0.5 s, 1.5 s and 0.25 s, so their first rows lie
# before the period start, two of them at a fraction of an earlier second
# (00:29:59.750 and 00:29:58.750).
_sim_dataset(subsec START "2026-05-01T00:30:00.250" END "2026-05-01T00:31:00.250" ORBIT_CLOCK "${_SIM_FINAL}"
    OUTPUT "table_rates_s = { sat_orbit_clock = 0.5, sat_bias = 1.5, rcv_bias = 0.25 }"
    COMPONENTS "${_SIM_CLOCK}${_SIM_BIAS}")
_sim_truth(subsec)

# The hash of the configuration says what is configured, not where it lies or
# how the file spells it (scripts/tests/check_sim_relocate.py). The truth check
# of the second copy rebuilds that hash from a file with integers for real
# numbers and absolute paths.
add_test(NAME sim_relocate
    COMMAND ${Python3_EXECUTABLE} ${_SIM_PY}/check_sim_relocate.py --mrtk $<TARGET_FILE:mrtk>
        --stations ${SIM_STATIONS} --nav ${_SIM_NAV} --sp3 ${_SIM_SP3} --clk ${_SIM_CLK}
        --work ${_SIM_OUT}/relocate)
set_tests_properties(sim_relocate PROPERTIES
    FIXTURES_REQUIRED igs_iflc_data FIXTURES_SETUP sim_relocate_out TIMEOUT 120 LABELS "regression;sim")
add_test(NAME sim_relocate_truth
    COMMAND ${Python3_EXECUTABLE} ${_SIM_PY}/check_sim_truth.py ${_SIM_OUT}/relocate/b/result
        --config ${_SIM_OUT}/relocate/b/conf/site.toml)
set_tests_properties(sim_relocate_truth PROPERTIES
    FIXTURES_REQUIRED "igs_iflc_data;sim_relocate_out" TIMEOUT 120 LABELS "absolute;sim")

# An output directory that is not empty: refused, or with --overwrite replaced
# by the files of its manifest and no other.
add_test(NAME sim_overwrite
    COMMAND bash ${_SIM_PY}/check_sim_overwrite.sh $<TARGET_FILE:mrtk> ${_SIM_OUT}/final/sim.toml
        ${_SIM_OUT}/overwrite)
set_tests_properties(sim_overwrite PROPERTIES FIXTURES_REQUIRED igs_iflc_data TIMEOUT 120 LABELS "regression;sim")

# A NUL character in the configuration or the station file would end the text
# for the parsers: refused, as its escape in the configuration is (reject/nul_*).
add_test(NAME sim_nul
    COMMAND bash ${_SIM_PY}/check_sim_nul.sh $<TARGET_FILE:mrtk> ${_SIM_OUT}/final/sim.toml ${_SIM_OUT}/nul)
set_tests_properties(sim_nul PROPERTIES FIXTURES_REQUIRED igs_iflc_data TIMEOUT 60 LABELS "regression;sim")

# A period within five records of the start of the orbit product: generated,
# with a warning that the orbit interpolation is one-sided there.
_sim_dataset(edge START "2026-05-01T00:10:00" END "2026-05-01T00:10:05" ORBIT_CLOCK "${_SIM_FINAL}")
set_tests_properties(sim_edge_gen PROPERTIES PASS_REGULAR_EXPRESSION
    "period starts within 5 records of the first one of the orbit product[^\n]*\n[^\n]*3 stations, 5 epochs")

# A configuration or an option the specification does not allow is refused with
# a message that names it, and nothing is written: an unknown key is an error,
# not a warning. The files of reject/ name inputs that do not exist; the
# configuration is checked before any of them is opened.
set(_SIM_REJECT_SH [=[out=$("$0" sim "${@:3}" "$1" 2>&1); rc=$?; echo "$out"; echo "exit status $rc"; [ $rc -eq 1 ] && grep -qF "$2" <<<"$out"]=])
function(_sim_reject name message)
    add_test(NAME sim_reject_${name}
        COMMAND bash -c "${_SIM_REJECT_SH}" $<TARGET_FILE:mrtk> ${_SIM_SRC}/reject/${name}.toml "${message}")
    set_tests_properties(sim_reject_${name} PROPERTIES TIMEOUT 60 LABELS "regression;sim")
endfunction()
_sim_reject(unknown_key       "'sead' is not a key of the specification")
_sim_reject(unknown_parameter "'components.noise.code_sigma' is not a key of the specification")
_sim_reject(unused_key        "'orbit_clock.sp3' is not used by this mode")
_sim_reject(missing_key       "'period.end' is required")
_sim_reject(unsupported_value "'output.compress' = true is not supported in this version")
_sim_reject(negative_sigma    "'components.noise.code_sigma_m' must not be negative")
_sim_reject(scenario_control  "'scenario' must not hold a control character")
_sim_reject(nul_value         "the escape of a NUL character")
_sim_reject(nul_element       "the escape of a NUL character")
_sim_reject(nul_key           "the escape of a NUL character")
_sim_reject(mapping           "'conventions.tropo_mapping' must be \"GMF\" or \"NMF\"")
_sim_reject(interp_missing    "'components.ionosphere.interp' is required")
_sim_reject(interp_unused     "'components.noise.interp' is not a key of the specification")
_sim_reject(zero_tau          "'components.multipath.tau_s' must be positive")
_sim_reject(interp_schedule   "'components.slips.interp' is not a key of the specification")
_sim_reject(real_integer      "'components.slips.max_delta_cyc' must be an integer from 1 to 10000")
_sim_reject(fraction          "'components.slips.lli_fraction' must not be larger than 1")
_sim_reject(zero_length       "'components.outages.mean_length_s' must be positive")
# options, with a configuration that is valid
function(_sim_reject_option name message)
    add_test(NAME sim_reject_${name}
        COMMAND bash -c "${_SIM_REJECT_SH}" $<TARGET_FILE:mrtk> ${_SIM_OUT}/final/sim.toml "${message}"
            --output ${_SIM_OUT}/reject_${name} ${ARGN})
    set_tests_properties(sim_reject_${name} PROPERTIES
        FIXTURES_REQUIRED igs_iflc_data TIMEOUT 60 LABELS "regression;sim")
endfunction()
_sim_reject_option(option         "unknown option '--station'" --station ST01)
_sim_reject_option(station        "station 'ST09' is not in" --stations ST01,ST09)
_sim_reject_option(span_outside   "the span is not inside the period" --span 2026-05-01T00:29:59 2026-05-01T00:35:00)
_sim_reject_option(span_empty     "the span has no observation epoch" --span 2026-05-01T00:30:00.100 2026-05-01T00:30:00.900)
_sim_reject_option(span_form      "a time has the form" --span 2026-05-01T-5:30:00 2026-05-01T00:35:00)
_sim_reject_option(span_fraction  "a time has the form" --span 2026-05-01T00:30:00.1.2 2026-05-01T00:35:00)
_sim_reject_option(span_digits    "a time has the form" --span 2026-05-01T00:30:00 2026-05-01T00:35:00.2500)
# a period that the orbit product does not cover
set(SIM_START "2026-05-01T01:55:00")
set(SIM_END "2026-05-01T02:05:00")
set(SIM_INTERVAL 1.0)
set(SIM_ORBIT_CLOCK "${_SIM_FINAL}")
set(SIM_COMPONENTS "")
set(SIM_OUTPUT "")
configure_file(${_SIM_SRC}/dataset.toml.in ${_SIM_OUT}/outside/sim.toml @ONLY)
add_test(NAME sim_reject_outside
    COMMAND bash -c "${_SIM_REJECT_SH}" $<TARGET_FILE:mrtk> ${_SIM_OUT}/outside/sim.toml
        "the period is not inside the orbit product")
set_tests_properties(sim_reject_outside PROPERTIES
    FIXTURES_REQUIRED igs_iflc_data TIMEOUT 60 LABELS "regression;sim")
# a product file without a record, after one that holds every epoch
set(SIM_START "2026-05-01T00:30:00")
set(SIM_END "2026-05-01T00:40:00")
foreach(_kind sp3 clk)
    if(_kind STREQUAL "sp3")
        set(_files "sp3 = [\"${_SIM_SP3}\", \"${_SIM_EDIT}/sp3_empty.sp3\"]\nclk = [\"${_SIM_CLK}\"]")
        set(_message "sp3_empty.sp3: no precise ephemeris")
    else()
        set(_files "sp3 = [\"${_SIM_SP3}\"]\nclk = [\"${_SIM_CLK}\", \"${_SIM_EDIT}/clk_empty.clk\"]")
        set(_message "clk_empty.clk: no precise clock")
    endif()
    set(SIM_ORBIT_CLOCK "mode = \"final-product\"\nnav = [\"${_SIM_NAV}\"]\n${_files}")
    configure_file(${_SIM_SRC}/dataset.toml.in ${_SIM_OUT}/${_kind}_empty/sim.toml @ONLY)
    add_test(NAME sim_reject_${_kind}_empty
        COMMAND bash -c "${_SIM_REJECT_SH}" $<TARGET_FILE:mrtk> ${_SIM_OUT}/${_kind}_empty/sim.toml "${_message}")
    set_tests_properties(sim_reject_${_kind}_empty PROPERTIES
        FIXTURES_REQUIRED "igs_iflc_data;sim_inputs" TIMEOUT 60 LABELS "regression;sim")
endforeach()

# ── MRTKLIB as a library of other CMake projects ────────────────────────────
include(${PROJECT_SOURCE_DIR}/tests/consumer/consumer_tests.cmake)

# ── Test timeouts under instrumentation (#298) ──────────────────────────────
# The sanitizer and coverage presets run every test several times slower; they
# scale each TIMEOUT above instead of raising it for the default build.
set(MRTK_TEST_TIMEOUT_SCALE 1 CACHE STRING "Factor applied to every test TIMEOUT")
if(NOT MRTK_TEST_TIMEOUT_SCALE EQUAL 1)
    get_property(_mrtk_tests DIRECTORY PROPERTY TESTS)
    foreach(_t IN LISTS _mrtk_tests)
        get_test_property(${_t} TIMEOUT _to)
        if(_to)
            math(EXPR _to "${_to} * ${MRTK_TEST_TIMEOUT_SCALE}")
            set_tests_properties(${_t} PROPERTIES TIMEOUT ${_to})
        endif()
    endforeach()
endif()

endif() # MRTK_BUILD_TESTS
