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
#   -DMODE=package-install  build MRTKLIB on its own (BACKEND internal or
#                           lapack, more -D in MRTK_ARGS), install the
#                           package twice (standard and non-standard layout),
#                           check the files, and move both prefixes to
#                           WORK/moved/std and WORK/moved/alt
#   -DMODE=blas-check       the LP64 check of mrtklibBlas.cmake on stand-in
#                           BLAS libraries, directly and through copies of
#                           the installed package in PACKAGE_PREFIX
#   -DMODE=guard            on a copy of the MRTKLIB sources under WORK: an
#                           install into that source tree must be refused
#
# MODE=build with PACKAGE set (a consumer of an installed package): no
# archive in BINARY to check; instead the consumer's build files must not
# name any of the "|"-separated FORBIDDEN paths, and mrtklib_DIR must start
# with EXPECT_DIR.
#
# Common inputs: SOURCE (consumer project), BINARY (its build directory),
# MRTKLIB (MRTKLIB source tree), GENERATOR, MAKE_PROGRAM, C_COMPILER,
# CXX_COMPILER, BUILD_TYPE, C_FLAGS, CXX_FLAGS, LINKER_FLAGS, and ARGS: more
# -D arguments for the configure step, separated by "|"; PREFIX_PATH:
# CMAKE_PREFIX_PATH for the configure step, separated by ",". CONFIG, the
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

# Undefined BLAS/LAPACK symbols of a static library.
function(blas_symbols out archive nm)
    execute_process(COMMAND ${nm} -u ${archive}
        RESULT_VARIABLE _rc OUTPUT_VARIABLE _undef ERROR_QUIET)
    if(NOT _rc EQUAL 0)
        fail("${nm} -u ${archive} failed")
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
    endif()
    set(${out} "${_hits}" PARENT_SCOPE)
endfunction()

# The value of a cache entry of a build directory.
function(cache_value out binary name)
    file(STRINGS ${binary}/CMakeCache.txt _line REGEX "^${name}:")
    string(REGEX REPLACE "^${name}:[A-Z]+=" "" _line "${_line}")
    set(${out} "${_line}" PARENT_SCOPE)
endfunction()

# Fails when one of the files under <dir> matching <globs> contains one of
# <forbidden> (paths, searched as plain text) or an absolute path.
function(check_no_paths dir globs forbidden absolute)
    set(_files "")
    foreach(_g IN LISTS globs)
        file(GLOB_RECURSE _f ${dir}/${_g})
        list(APPEND _files ${_f})
    endforeach()
    if(NOT _files)
        fail("no files to check under ${dir} (${globs})")
    endif()
    foreach(_file IN LISTS _files)
        file(READ ${_file} _text)
        foreach(_p IN LISTS forbidden)
            string(FIND "${_text}" "${_p}" _pos)
            if(NOT _pos EQUAL -1)
                fail("${_file} refers to ${_p}")
            endif()
        endforeach()
        if(absolute AND _text MATCHES "(^|[ \"';(=])/(opt|usr|Library|System|Users|home|private|tmp|nix)/")
            fail("${_file} holds an absolute path: ${CMAKE_MATCH_0}")
        endif()
    endforeach()
endfunction()

function(consumer_configure out_rc out_log)
    set(_args -S ${SOURCE} -B ${BINARY} -G "${GENERATOR}")
    # A consumer of the installed package gets no path into the MRTKLIB
    # source tree.
    if(NOT PACKAGE)
        list(APPEND _args
            -DCONSUMER_MRTKLIB_DIR=${MRTKLIB}
            -DFETCHCONTENT_SOURCE_DIR_MRTKLIB=${MRTKLIB}
            -DFETCHCONTENT_FULLY_DISCONNECTED=ON)
    endif()
    list(APPEND _args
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
    string(REPLACE "," ";" _pp "${PREFIX_PATH}")
    execute_process(COMMAND ${CMAKE_COMMAND} ${_args} "-DCMAKE_PREFIX_PATH=${_pp}"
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

# Configure MRTKLIB itself (not a consumer) in <binary> with <args>.
function(mrtklib_configure out_rc out_log source binary)
    set(_args -S ${source} -B ${binary} -G "${GENERATOR}"
        -DCMAKE_C_COMPILER=${C_COMPILER}
        -DCMAKE_BUILD_TYPE=${BUILD_TYPE}
        "-DCMAKE_C_FLAGS=${C_FLAGS}"
        "-DCMAKE_EXE_LINKER_FLAGS=${LINKER_FLAGS}"
        -DMRTK_BUILD_APPS=OFF -DMRTK_BUILD_TESTS=OFF -DMRTK_BUILD_DOCS=OFF
        -DMRTK_INSTALL=ON ${ARGN})
    if(MAKE_PROGRAM)
        list(APPEND _args -DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM})
    endif()
    string(REPLACE "," ";" _pp "${PREFIX_PATH}")
    execute_process(COMMAND ${CMAKE_COMMAND} ${_args} "-DCMAKE_PREFIX_PATH=${_pp}"
        RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
    set(${out_rc} ${_rc} PARENT_SCOPE)
    set(${out_log} "${_out}" PARENT_SCOPE)
endfunction()

function(run_checked)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
    if(NOT _rc EQUAL 0)
        string(REPLACE ";" " " _cmd "${ARGN}")
        fail("${_cmd} failed:\n${_out}")
    endif()
endfunction()

# The files an installed package must hold, exactly: <prefix> with the
# library and include directories <libdir> and <incdir>.
function(check_package prefix libdir incdir)
    string(TOLOWER "${BUILD_TYPE}" _cfg)
    if(NOT _cfg)
        set(_cfg noconfig)
    endif()
    set(_want
        ${libdir}/libmrtklib.a
        ${libdir}/cmake/mrtklib/mrtklibBlas.cmake
        ${libdir}/cmake/mrtklib/mrtklibConfig.cmake
        ${libdir}/cmake/mrtklib/mrtklibConfigVersion.cmake
        ${libdir}/cmake/mrtklib/mrtklibTargets.cmake
        ${libdir}/cmake/mrtklib/mrtklibTargets-${_cfg}.cmake
        ${incdir}/mrtklib/mrtk_build_config.h
        ${incdir}/mrtklib/mrtk_version.h)
    file(GLOB _headers RELATIVE ${MRTKLIB}/include/mrtklib ${MRTKLIB}/include/mrtklib/*.h)
    foreach(_h IN LISTS _headers)
        list(APPEND _want ${incdir}/mrtklib/${_h})
    endforeach()
    file(GLOB_RECURSE _have RELATIVE ${prefix} ${prefix}/*)
    list(SORT _want)
    list(SORT _have)
    if(NOT _have STREQUAL _want)
        set(_extra ${_have})
        set(_missing ${_want})
        if(_want)
            list(REMOVE_ITEM _extra ${_want})
        endif()
        if(_have)
            list(REMOVE_ITEM _missing ${_have})
        endif()
        fail("${prefix}: unexpected files ${_extra}, missing ${_missing}")
    endif()
    list(LENGTH _have _n)
    message("${prefix}: the ${_n} files of the package")
endfunction()

if(MODE STREQUAL "package-install")
    foreach(_v WORK MRTKLIB GENERATOR C_COMPILER BACKEND)
        if(NOT ${_v})
            fail("run_consumer.cmake: ${_v} is not set")
        endif()
    endforeach()
    set(_build ${WORK}/build)
    file(REMOVE_RECURSE ${WORK})
    set(_lapack OFF)
    if(BACKEND STREQUAL "lapack")
        set(_lapack ON)
    endif()
    set(_extra "")
    if(MRTK_ARGS)
        string(REPLACE "|" ";" _extra "${MRTK_ARGS}")
    endif()
    mrtklib_configure(_rc _log ${MRTKLIB} ${_build} -DMRTK_USE_LAPACK=${_lapack}
        -DCMAKE_INSTALL_PREFIX=${WORK}/stage-std ${_extra})
    if(NOT _rc EQUAL 0)
        fail("configure of MRTKLIB failed:\n${_log}")
    endif()
    # The backend asked for, not a fallback to the internal one, and a package.
    if(_lapack)
        if(NOT _log MATCHES "Matrix backend: LAPACK/BLAS" OR NOT _log MATCHES "has the LP64 interface")
            fail("MRTKLIB did not configure with an external BLAS/LAPACK:\n${_log}")
        endif()
    elseif(NOT _log MATCHES "Matrix backend: internal LU")
        fail("MRTKLIB did not configure with the internal matrix operations:\n${_log}")
    endif()
    if(_log MATCHES "library package not installed")
        fail("MRTKLIB generated no library package:\n${_log}")
    endif()
    run_checked(${CMAKE_COMMAND} --build ${_build} --config ${BUILD_TYPE} --parallel 4)

    # Runtime holds the application only, which this build does not have.
    run_checked(${CMAKE_COMMAND} --install ${_build} --config ${BUILD_TYPE} --component Runtime)
    file(GLOB_RECURSE _runtime ${WORK}/stage-std/*)
    if(_runtime)
        fail("the Runtime component installed ${_runtime}")
    endif()
    run_checked(${CMAKE_COMMAND} --install ${_build} --config ${BUILD_TYPE} --component Development)
    cache_value(_libdir ${_build} CMAKE_INSTALL_LIBDIR)
    cache_value(_incdir ${_build} CMAKE_INSTALL_INCLUDEDIR)
    check_package(${WORK}/stage-std ${_libdir} ${_incdir})

    # The same build installed with other GNUInstallDirs directories: only
    # the install rules change, nothing is compiled again.
    mrtklib_configure(_rc _log ${MRTKLIB} ${_build} -DCMAKE_INSTALL_PREFIX=${WORK}/stage-alt
        -DCMAKE_INSTALL_LIBDIR=lib64 -DCMAKE_INSTALL_INCLUDEDIR=include/mrtk)
    if(NOT _rc EQUAL 0)
        fail("second configure of MRTKLIB failed:\n${_log}")
    endif()
    run_checked(${CMAKE_COMMAND} --build ${_build} --config ${BUILD_TYPE})
    run_checked(${CMAKE_COMMAND} --install ${_build} --config ${BUILD_TYPE})
    check_package(${WORK}/stage-alt lib64 include/mrtk)

    # The library calls the BLAS/LAPACK it was built for, and only then.
    cache_value(_nm ${_build} CMAKE_NM)
    if(_nm)
        blas_symbols(_hits ${WORK}/stage-std/${_libdir}/libmrtklib.a ${_nm})
        if(_lapack AND NOT _hits MATCHES "dgemm_")
            fail("an external-BLAS package whose library does not call dgemm_: ${_hits}")
        elseif(NOT _lapack AND _hits)
            fail("an internal package whose library calls ${_hits}")
        endif()
        message("libmrtklib.a: BLAS/LAPACK symbols '${_hits}'")
    endif()

    # No path of this machine in the package: not the sources, the build, the
    # prefix it was installed to, nor where its BLAS/LAPACK was found.
    foreach(_stage std alt)
        set(_libd ${_libdir})
        if(_stage STREQUAL "alt")
            set(_libd lib64)
        endif()
        check_no_paths(${WORK}/stage-${_stage}/${_libd}/cmake "*"
            "${MRTKLIB};${_build};${WORK}/stage-std;${WORK}/stage-alt" TRUE)
    endforeach()

    # Moved elsewhere, with the build tree gone: the consumers find the
    # package only where it is now.
    file(MAKE_DIRECTORY ${WORK}/moved)
    file(RENAME ${WORK}/stage-std ${WORK}/moved/std)
    file(RENAME ${WORK}/stage-alt ${WORK}/moved/alt)
    file(REMOVE_RECURSE ${_build})
    message("package installed, checked and moved to ${WORK}/moved")
    return()
endif()

if(MODE STREQUAL "blas-check")
    foreach(_v WORK MRTKLIB GENERATOR C_COMPILER PACKAGE_PREFIX)
        if(NOT ${_v})
            fail("run_consumer.cmake: ${_v} is not set")
        endif()
    endforeach()
    file(REMOVE_RECURSE ${WORK})
    set(SOURCE ${MRTKLIB}/tests/consumer/blas_check/shims)
    set(BINARY ${WORK}/shims)
    consumer_configure(_rc _log)
    if(NOT _rc EQUAL 0)
        fail("configure of the stand-in libraries failed:\n${_log}")
    endif()
    run_checked(${CMAKE_COMMAND} --build ${BINARY} --config ${BUILD_TYPE})
    # Copies of the installed internal package that name a stand-in library
    # as their BLAS, as a package built with LAPACK+BLAS would.
    foreach(_case missing wide lapwide good)
        set(_items "lib=mrtklib_no_such_blas")
        if(_case STREQUAL "wide")
            set(_items "lib=mrtkshimwide")
        elseif(_case STREQUAL "lapwide")
            set(_items "lib=mrtkshimlapackwide lib=mrtkshimblas")
        elseif(_case STREQUAL "good")
            set(_items "lib=mrtkshimgood")
        endif()
        file(COPY ${PACKAGE_PREFIX}/ DESTINATION ${WORK}/pkg-${_case})
        file(GLOB_RECURSE _config ${WORK}/pkg-${_case}/*/mrtklibConfig.cmake)
        get_filename_component(_dir_${_case} ${_config} DIRECTORY)
        file(READ ${_config} _text)
        foreach(_pair
                "set(mrtklib_MATRIX_BACKEND \"internal\")|set(mrtklib_MATRIX_BACKEND \"lapack\")"
                "set(mrtklib_LAPACK_PROVIDER \"\")|set(mrtklib_LAPACK_PROVIDER \"LAPACK+BLAS\")"
                "_mrtklib_blas_resolve(_mrtklib_link _mrtklib_error )|_mrtklib_blas_resolve(_mrtklib_link _mrtklib_error ${_items})")
            string(REPLACE "|" ";" _pair "${_pair}")
            list(GET _pair 0 _from)
            list(GET _pair 1 _to)
            string(FIND "${_text}" "${_from}" _pos)
            if(_pos LESS 0)
                fail("${_config} has no '${_from}' to patch")
            endif()
            string(REPLACE "${_from}" "${_to}" _text "${_text}")
        endforeach()
        file(WRITE ${_config} "${_text}")
    endforeach()
    set(SOURCE ${MRTKLIB}/tests/consumer/blas_check)
    set(BINARY ${WORK}/checker)
    set(ARGS "-DSHIM_DIR=${WORK}/shims/lib|-DPKG_MISSING=${_dir_missing}|-DPKG_WIDE=${_dir_wide}|-DPKG_LAPWIDE=${_dir_lapwide}|-DPKG_GOOD=${_dir_good}")
    consumer_configure(_rc _log)
    if(NOT _rc EQUAL 0)
        fail("the LP64 check did not give the expected results:\n${_log}")
    endif()
    string(REGEX MATCHALL "blas_check: [^\n]*" _lines "${_log}")
    string(REPLACE ";" "\n" _lines "${_lines}")
    message("${_lines}")
    return()
endif()

if(MODE STREQUAL "guard")
    foreach(_v WORK MRTKLIB GENERATOR C_COMPILER)
        if(NOT ${_v})
            fail("run_consumer.cmake: ${_v} is not set")
        endif()
    endforeach()
    # A copy of what configuring the library needs; the real source tree is
    # never offered as an install prefix.
    set(_src ${WORK}/src)
    file(REMOVE_RECURSE ${WORK})
    file(MAKE_DIRECTORY ${_src})
    file(COPY ${MRTKLIB}/CMakeLists.txt ${MRTKLIB}/cmake ${MRTKLIB}/include ${MRTKLIB}/src
        DESTINATION ${_src})
    file(GLOB_RECURSE _before RELATIVE ${_src} ${_src}/*)

    # As the library preset: configure only, the guard runs before the first
    # file is installed.
    set(_bin ${_src}/build-library)
    mrtklib_configure(_rc _log ${_src} ${_bin} -DMRTK_USE_LAPACK=OFF
        -DCMAKE_INSTALL_PREFIX=${_bin}/install)
    if(NOT _rc EQUAL 0)
        fail("configure of the copy failed:\n${_log}")
    endif()
    set(_bin_inc ${_src}/build-inc)
    mrtklib_configure(_rc _log ${_src} ${_bin_inc} -DMRTK_USE_LAPACK=OFF
        -DCMAKE_INSTALL_PREFIX=${WORK}/outside -DCMAKE_INSTALL_INCLUDEDIR=inc)
    if(NOT _rc EQUAL 0)
        fail("configure of the copy with CMAKE_INSTALL_INCLUDEDIR=inc failed:\n${_log}")
    endif()
    file(CREATE_LINK ${_src} ${WORK}/link SYMBOLIC)

    set(_cases
        "${_src}|${_bin}|"
        "/|${_bin}|${_src}"
        "${WORK}/link|${_bin}|"
        "${_bin}|${_bin}|"
        "${_src}|${_bin_inc}|"
        # A relative prefix, run from the source tree.
        ".|${_bin}||${_src}")
    foreach(_case IN LISTS _cases)
        string(REPLACE "|" ";" _case "${_case}")
        list(GET _case 0 _prefix_arg)
        list(GET _case 1 _b)
        list(LENGTH _case _n)
        set(_destdir "")
        set(_cwd ${WORK})
        if(_n GREATER 2)
            list(GET _case 2 _destdir)
        endif()
        if(_n GREATER 3)
            list(GET _case 3 _cwd)
        endif()
        execute_process(COMMAND ${CMAKE_COMMAND} -E env DESTDIR=${_destdir}
            ${CMAKE_COMMAND} --install ${_b} --config ${BUILD_TYPE} --prefix ${_prefix_arg}
            WORKING_DIRECTORY ${_cwd}
            RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
        if(_rc EQUAL 0 OR NOT _out MATCHES "not installing the library into its own source tree")
            fail("install --prefix ${_prefix_arg} DESTDIR='${_destdir}' of ${_b} from ${_cwd} was not refused:\n${_out}")
        endif()
        message("refused: install --prefix ${_prefix_arg} DESTDIR='${_destdir}' (${_b}, from ${_cwd})")
    endforeach()

    # As the default preset (prefix = the source tree): no library rules at
    # all, said when configuring and when installing.
    set(_bin_def ${_src}/build-default)
    mrtklib_configure(_rc _log ${_src} ${_bin_def} -DMRTK_USE_LAPACK=OFF
        -DCMAKE_INSTALL_PREFIX=${_src})
    if(NOT _rc EQUAL 0 OR NOT _log MATCHES "library package not installed")
        fail("configure with the source tree as prefix did not skip the library:\n${_log}")
    endif()
    execute_process(COMMAND ${CMAKE_COMMAND} --install ${_bin_def} --config ${BUILD_TYPE}
        RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
    if(NOT _rc EQUAL 0 OR NOT _out MATCHES "library package not installed")
        fail("install with the source tree as prefix:\n${_out}")
    endif()
    message("source tree as CMAKE_INSTALL_PREFIX: library not installed, as said")

    # Nothing written to the copy outside its build directories.
    file(GLOB_RECURSE _after RELATIVE ${_src} ${_src}/*)
    list(FILTER _after EXCLUDE REGEX "^build-")
    if(NOT _after STREQUAL _before)
        set(_new ${_after})
        list(REMOVE_ITEM _new ${_before})
        fail("files written to the source tree: ${_new}")
    endif()
    message("the source tree is as it was")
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

if(PACKAGE)
    # Nothing of the MRTKLIB sources or of the tree it was built and
    # installed in: only the moved package.
    string(REPLACE "|" ";" _forbidden "${FORBIDDEN}")
    check_no_paths(${BINARY} "*.ninja;*.make;link.txt;*.rsp" "${_forbidden}" FALSE)
    cache_value(_dir ${BINARY} mrtklib_DIR)
    string(FIND "${_dir}" "${EXPECT_DIR}" _pos)
    if(NOT _pos EQUAL 0)
        fail("mrtklib_DIR is ${_dir}, not under ${EXPECT_DIR}")
    endif()
    message("found the package in ${_dir}; no build file names ${FORBIDDEN}")
else()
    # The library must not depend on a BLAS/LAPACK: no undefined BLAS/LAPACK
    # symbol in any of its members.
    file(GLOB_RECURSE _libs ${BINARY}/*mrtklib.a)
    list(LENGTH _libs _nlibs)
    if(NOT _nlibs EQUAL 1)
        fail("expected one libmrtklib.a under ${BINARY}, found: ${_libs}")
    endif()
    cache_value(_nm ${BINARY} CMAKE_NM)
    if(_nm)
        blas_symbols(_hits ${_libs} ${_nm})
        if(_hits)
            fail("libmrtklib.a refers to BLAS/LAPACK symbols: ${_hits}")
        endif()
        message("libmrtklib.a: no BLAS/LAPACK symbol")
    else()
        message("CMAKE_NM not found; BLAS/LAPACK symbol check skipped")
    endif()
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
