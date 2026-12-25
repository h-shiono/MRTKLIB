# mrtklibBlas.cmake — the external BLAS/LAPACK of an MRTKLIB package.
#
# An MRTKLIB built with MRTK_USE_LAPACK=ON calls dgemm_, dgetrf_, dgetri_ and
# dgetrs_ (mrtk_mat.c) with 32-bit integer arguments: it needs a BLAS/LAPACK
# with the LP64 interface (#108, docs/dev/pitfalls-public.md P-02). The
# installed package records the libraries by name (framework=Accelerate,
# lib=openblas, lib=lapack, lib=blas, flag=-lm), never by the path they had on
# the machine that built MRTKLIB; mrtklibConfig.cmake looks them up again on
# the machine that uses the package and checks them with a test program.
#
# Installed with the package (lib/cmake/mrtklib/) and used by the MRTKLIB
# build too, which checks the library it links before it generates a
# package for it. The functions are internal to MRTKLIB.

include_guard(GLOBAL)

# Known names of ILP64 (64-bit integer) builds: openblas64, openblas64_,
# openblas_64, openblasp64, blas64, lapack64, mkl_intel_ilp64, ... A name is
# no proof either way: an ILP64 build can also be installed as libopenblas or
# libblas (P-02), which only the test program below finds out.
function(_mrtklib_blas_ilp64_name out path)
    set(${out} "" PARENT_SCOPE)
    set(_names "")
    get_filename_component(_name "${path}" NAME)
    list(APPEND _names "${_name}")
    if(IS_ABSOLUTE "${path}" AND EXISTS "${path}")
        get_filename_component(_real "${path}" REALPATH)
        get_filename_component(_name "${_real}" NAME)
        list(APPEND _names "${_name}")
    endif()
    foreach(_n IN LISTS _names)
        string(TOLOWER "${_n}" _n)
        string(REGEX REPLACE "^lib" "" _n "${_n}")
        string(REGEX REPLACE "\\.(so|dylib|a|tbd|framework|lib|dll)(\\..*)?$" "" _n "${_n}")
        string(REGEX REPLACE "(\\.[0-9]+)+$" "" _n "${_n}")
        # "lp64" is MKL's LP64 interface (mkl_intel_lp64), not ILP64.
        if(_n MATCHES "ilp64" OR (_n MATCHES "(64_?|_64)$" AND NOT _n MATCHES "lp64$"))
            set(${out} "${path}" PARENT_SCOPE)
            return()
        endif()
    endforeach()
endfunction()

# Link items for the recorded items, found on this machine. On failure
# <out_error> holds what to do.
function(_mrtklib_blas_resolve out_link out_error)
    set(${out_error} "" PARENT_SCOPE)
    set(_link "")
    foreach(_item IN LISTS ARGN)
        string(REGEX MATCH "^[a-z]+" _kind "${_item}")
        string(REGEX REPLACE "^[a-z]+=" "" _value "${_item}")
        if(_kind STREQUAL "flag")
            list(APPEND _link "${_value}")
        elseif(_kind STREQUAL "framework")
            list(APPEND _link "-framework ${_value}")
        elseif(_kind STREQUAL "lib")
            find_library(MRTKLIB_${_value}_LIBRARY NAMES ${_value} NAMES_PER_DIR
                DOC "The ${_value} library that mrtklib links (LP64: 32-bit integers)")
            if(NOT MRTKLIB_${_value}_LIBRARY)
                string(CONCAT _msg
                    "MRTKLIB was built with the ${_value} library, which was not found "
                    "here. Add the prefix it is installed in to CMAKE_PREFIX_PATH, or "
                    "set MRTKLIB_${_value}_LIBRARY to the library file (an LP64 build, "
                    "with 32-bit integers).")
                set(${out_error} "${_msg}" PARENT_SCOPE)
                return()
            endif()
            _mrtklib_blas_ilp64_name(_ilp64 "${MRTKLIB_${_value}_LIBRARY}")
            if(_ilp64)
                string(CONCAT _msg
                    "MRTKLIB_${_value}_LIBRARY is ${MRTKLIB_${_value}_LIBRARY}, an ILP64 "
                    "(64-bit integer) build by its name, and MRTKLIB needs the LP64 one.")
                set(${out_error} "${_msg}" PARENT_SCOPE)
                return()
            endif()
            list(APPEND _link "${MRTKLIB_${_value}_LIBRARY}")
        else()
            set(${out_error} "unknown BLAS/LAPACK item '${_item}' in the mrtklib package"
                PARENT_SCOPE)
            return()
        endif()
    endforeach()
    set(${out_link} "${_link}" PARENT_SCOPE)
endfunction()

# Builds and runs a program against <link> that tells LP64 from ILP64 by
# calling idamax_ (BLAS) and dgetrf_ (LAPACK): a LAPACK and a BLAS found as
# two libraries are checked one by one. With <openblas> true it also links openblas_get_config and
# openblas_set_num_threads (the deterministic build calls the latter) and
# rejects a configuration string with USE64BITINT. <out_error> is empty when
# the check passed or could not run (cross-compiling, big-endian target, no
# C or C++ compiler enabled); the reason for not running is printed.
# <out_ilp64> is TRUE when the program ran and found the 64-bit interface,
# FALSE for any other failure (did not build, did not run).
function(_mrtklib_blas_check out_error out_ilp64 link openblas)
    set(${out_error} "" PARENT_SCOPE)
    set(${out_ilp64} FALSE PARENT_SCOPE)
    if(CMAKE_CROSSCOMPILING)
        message(STATUS "mrtklib: BLAS/LAPACK integer interface not checked (cross-compiling)")
        return()
    endif()
    get_property(_languages GLOBAL PROPERTY ENABLED_LANGUAGES)
    if("C" IN_LIST _languages)
        set(_lang C)
        set(_ext c)
    elseif("CXX" IN_LIST _languages)
        set(_lang CXX)
        set(_ext cpp)
    else()
        message(STATUS "mrtklib: BLAS/LAPACK integer interface not checked (no C or C++ enabled)")
        return()
    endif()
    # The test reads two ints as one 64-bit integer, which is only safe on a
    # little-endian machine. CMAKE_<LANG>_BYTE_ORDER needs CMake 3.20.
    if(CMAKE_${_lang}_BYTE_ORDER STREQUAL "BIG_ENDIAN")
        message(STATUS "mrtklib: BLAS/LAPACK integer interface not checked (big-endian)")
        return()
    endif()
    # A passed check is remembered for these libraries, in the cache of the
    # project that runs it.
    # The version of the test program is part of the key: a check passed by
    # an earlier program does not count for this one.
    string(MD5 _key "2|${link}|${openblas}")
    if(MRTKLIB_BLAS_CHECKED_${_key})
        return()
    endif()

    set(_dir "${CMAKE_BINARY_DIR}${CMAKE_FILES_DIRECTORY}/mrtklib_blas_check")
    file(WRITE "${_dir}/check.${_ext}" [=[
/* Written by mrtklibBlas.cmake (MRTKLIB). */
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif
int idamax_(const int* n, const double* x, const int* incx);
void dgetrf_(const int* m, const int* n, double* a, const int* lda, int* ipiv, int* info);
/* An ILP64 LAPACK reports the negative row count it reads through xerbla_,
 * whose reference version prints and stops the program. Where the program's
 * own definition takes its place (ELF), dgetrf_ returns instead. */
void xerbla_(const char* name, const int* info, int len) {
    (void)name;
    (void)info;
    (void)len;
    printf("xerbla\n");
}
#ifdef MRTKLIB_CHECK_OPENBLAS
char* openblas_get_config(void);
void openblas_set_num_threads(int num_threads);
#endif
#ifdef __cplusplus
}
#endif
/* Two ints, aligned for a 64-bit integer read. */
union mrtklib_check_pair { double align; int v[2]; };
int main(void) {
    /* An LP64 library reads n = 2 and returns 2, the index of 5.0. An ILP64
     * one reads both ints of n as one 64-bit integer, which is negative,
     * and returns 0 without reading x. */
    union mrtklib_check_pair n, incx, m, n2, lda, info;
    union { double align; int v[4]; } ipiv;
    double x[2] = {1.0, 5.0};
    double a[4] = {4.0, 1.0, 1.0, 3.0};
    int i;
    n.v[0] = 2;
    n.v[1] = -1;
    incx.v[0] = 1;
    incx.v[1] = 0;
    i = idamax_(n.v, x, incx.v);
    printf("idamax=%d\n", i);
    /* The same for LAPACK: an LP64 dgetrf_ reads m = 2 and factors the 2x2
     * matrix (info 0); an ILP64 one reads a negative m and returns info -1,
     * of which the low int is read here. */
    m.v[0] = 2;
    m.v[1] = -1;
    n2.v[0] = 2;
    n2.v[1] = 0;
    lda.v[0] = 2;
    lda.v[1] = 0;
    info.v[0] = 99;
    info.v[1] = 0;
    dgetrf_(m.v, n2.v, a, lda.v, ipiv.v, info.v);
    printf("dgetrf=%d\n", info.v[0]);
#ifdef MRTKLIB_CHECK_OPENBLAS
    openblas_set_num_threads(1);
    printf("openblas_get_config=%s\n", openblas_get_config());
#endif
    return i == 2 && info.v[0] == 0 ? 0 : 1;
}
]=])
    set(_defs "")
    if(openblas)
        set(_defs -DMRTKLIB_CHECK_OPENBLAS)
    endif()
    # try_run caches its two result variables: they are read and removed, so
    # that the project using the package keeps a clean cache.
    try_run(MRTKLIB_BLAS_CHECK_RUN MRTKLIB_BLAS_CHECK_BUILT "${_dir}" "${_dir}/check.${_ext}"
        COMPILE_DEFINITIONS ${_defs}
        LINK_LIBRARIES ${link}
        COMPILE_OUTPUT_VARIABLE _compile_out
        RUN_OUTPUT_VARIABLE _run_out)
    set(_built "${MRTKLIB_BLAS_CHECK_BUILT}")
    set(_run "${MRTKLIB_BLAS_CHECK_RUN}")
    unset(MRTKLIB_BLAS_CHECK_BUILT CACHE)
    unset(MRTKLIB_BLAS_CHECK_RUN CACHE)
    string(REPLACE ";" " " _link_text "${link}")
    string(STRIP "${_run_out}" _run_out)
    string(REPLACE "\n" ", " _run_out "${_run_out}")
    if(NOT _built)
        string(LENGTH "${_compile_out}" _len)
        if(_len GREATER 2000)
            math(EXPR _from "${_len} - 2000")
            string(SUBSTRING "${_compile_out}" ${_from} -1 _compile_out)
        endif()
        set(_what "idamax_ and dgetrf_")
        if(openblas)
            set(_what "idamax_, dgetrf_, openblas_get_config and openblas_set_num_threads")
        endif()
        string(CONCAT _msg "a test program calling ${_what} did not build with "
            "${_link_text}:\n${_compile_out}")
        set(${out_error} "${_msg}" PARENT_SCOPE)
        return()
    endif()
    if(NOT _run MATCHES "^[0-9]+$")
        string(CONCAT _msg "a test program built with ${_link_text} did not run "
            "(${_run}): ${_run_out}")
        set(${out_error} "${_msg}" PARENT_SCOPE)
        return()
    endif()
    if(_run_out MATCHES "idamax=0")
        string(CONCAT _msg
            "${_link_text} does not have the LP64 (32-bit integer) interface MRTKLIB "
            "was built for: idamax_ (BLAS) read the integer arguments as 64-bit (ILP64). "
            "Output: ${_run_out}")
        set(${out_error} "${_msg}" PARENT_SCOPE)
        set(${out_ilp64} TRUE PARENT_SCOPE)
        return()
    endif()
    if(_run_out MATCHES "dgetrf=-1")
        string(CONCAT _msg
            "${_link_text} does not have the LP64 (32-bit integer) interface MRTKLIB "
            "was built for: dgetrf_ (LAPACK) read the integer arguments as 64-bit "
            "(ILP64). Output: ${_run_out}")
        set(${out_error} "${_msg}" PARENT_SCOPE)
        set(${out_ilp64} TRUE PARENT_SCOPE)
        return()
    endif()
    if(openblas AND _run_out MATCHES "USE64BITINT")
        string(CONCAT _msg
            "${_link_text} is an OpenBLAS built with 64-bit integers (USE64BITINT), "
            "and MRTKLIB needs the LP64 build. Output: ${_run_out}")
        set(${out_error} "${_msg}" PARENT_SCOPE)
        set(${out_ilp64} TRUE PARENT_SCOPE)
        return()
    endif()
    if(NOT _run EQUAL 0 OR NOT _run_out MATCHES "idamax=2" OR NOT _run_out MATCHES "dgetrf=0")
        string(CONCAT _msg "a test program built with ${_link_text} gave an unexpected "
            "result (exit ${_run}): ${_run_out}")
        set(${out_error} "${_msg}" PARENT_SCOPE)
        return()
    endif()
    message(STATUS "mrtklib: ${_link_text} has the LP64 interface (${_run_out})")
    set(MRTKLIB_BLAS_CHECKED_${_key} TRUE CACHE INTERNAL "mrtklib: BLAS/LAPACK checked for LP64")
endfunction()
