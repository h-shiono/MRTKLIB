# package_rules.cmake — the rules of the library package, one case each
# (cmake -DMRTKLIB=<source tree> -DWORK=<scratch dir> -P package_rules.cmake).
#
# The link items of mrtklib::lapack for what FindLAPACK found, what the
# package records for them, which names are known ILP64 builds, and which
# install destinations are refused. The consumer_package_* tests run the same
# rules end to end; these cases cover the backends this machine does not have
# (Linux LAPACK + BLAS, static OpenBLAS, MKL, ILP64 builds, a LAPACK the
# compiler links, pkg-config).

cmake_minimum_required(VERSION 3.15)
include(${MRTKLIB}/cmake/MrtkPackage.cmake)
include(${MRTKLIB}/cmake/mrtklibBlas.cmake)

set(_fails 0)
function(expect what got want)
    if(NOT "${got}" STREQUAL "${want}")
        message("FAIL: ${what}: '${got}', want '${want}'")
        math(EXPR _n "${_fails} + 1")
        set(_fails ${_n} PARENT_SCOPE)
    else()
        message("ok: ${what}")
    endif()
endfunction()

# ── Link items → package items ──────────────────────────────────────────────
# <input> | <items> | <provider> | <unsupported>
set(_sdk /Library/Developer/CommandLineTools/SDKs/MacOSX.sdk/System/Library/Frameworks)
set(_cases
    "${_sdk}/Accelerate.framework,${_sdk}/Accelerate.framework,-lm,-ldl|framework=Accelerate,flag=-lm,flag=-ldl|Accelerate|"
    "-framework Accelerate|framework=Accelerate|Accelerate|"
    "/opt/homebrew/opt/openblas/lib/libopenblas.dylib,/opt/homebrew/opt/openblas/lib/libopenblas.dylib|lib=openblas|OpenBLAS|"
    "/usr/lib/x86_64-linux-gnu/libopenblas.so.0|lib=openblas|OpenBLAS|"
    "/usr/lib/x86_64-linux-gnu/liblapack.so,/usr/lib/x86_64-linux-gnu/libblas.so|lib=lapack,lib=blas|LAPACK+BLAS|"
    "/usr/lib64/liblapack.so.3,/usr/lib64/libblas.so.3,m,Threads::Threads|lib=lapack,lib=blas,flag=-lm,flag=Threads::Threads|LAPACK+BLAS|"
    "/opt/openblas/lib/libopenblas.a,m,Threads::Threads|||the static library /opt/openblas/lib/libopenblas.a"
    "/opt/intel/mkl/lib/libmkl_intel_lp64.so,/opt/intel/mkl/lib/libmkl_sequential.so|||the library /opt/intel/mkl/lib/libmkl_intel_lp64.so, the library /opt/intel/mkl/lib/libmkl_sequential.so"
    "/usr/lib64/libflexiblas.so|||the library /usr/lib64/libflexiblas.so"
    "/System/Library/Frameworks/vecLib.framework|||the framework /System/Library/Frameworks/vecLib.framework"
    "/usr/lib/liblapack.so|||a LAPACK without its BLAS"
    "-fopenmp,/usr/lib/libopenblas.so|||the link item -fopenmp")
foreach(_case IN LISTS _cases)
    string(REPLACE "|" ";" _case "${_case}")
    list(APPEND _case "" "" "")
    list(GET _case 0 _in)
    list(GET _case 1 _want_items)
    list(GET _case 2 _want_provider)
    list(GET _case 3 _want_reason)
    string(REPLACE "," ";" _in "${_in}")
    string(REPLACE "," ";" _want_items "${_want_items}")
    mrtk_lapack_package_items(_items _provider _reason ${_in})
    if(_want_reason)
        set(_want_items "")
    endif()
    list(GET _in 0 _first)
    get_filename_component(_first "${_first}" NAME)
    expect("items of ${_first}" "${_items}" "${_want_items}")
    expect("provider of ${_first}" "${_provider}" "${_want_provider}")
    expect("unsupported in ${_first}" "${_reason}" "${_want_reason}")
endforeach()

# ── find_package(LAPACK) result → link items of mrtklib::lapack ─────────────
# What FindLAPACK 3.18+ links through LAPACK::LAPACK, with BLAS::BLAS spelled
# out: the BLAS items leave the LAPACK lists and come last whenever BLAS was
# found. The first five are the presets' cases (Linux, Accelerate,
# deterministic OpenBLAS, static OpenBLAS forced through LAPACK_LIBRARIES
# with and without a BLAS found beside it); then a compiler that links LAPACK
# by itself (empty LAPACK_LIBRARIES), the pkg-config search (no
# LAPACK_LINKER_FLAGS), flags on both sides, a BLAS the compiler links, and
# no BLAS (FindBLAS then sets BLAS_LIBRARIES to FALSE).
# <LAPACK_LIBRARIES> | <LAPACK_LINKER_FLAGS> | <BLAS_FOUND> | <BLAS_LIBRARIES>
#   | <BLAS_LINKER_FLAGS> | <libraries> | <link options>
set(_acc ${_sdk}/Accelerate.framework)
set(_lp /usr/lib/x86_64-linux-gnu/liblapack.so)
set(_bl /usr/lib/x86_64-linux-gnu/libblas.so)
set(_ob /opt/homebrew/opt/openblas/lib/libopenblas.dylib)
set(_st /opt/openblas/lib/libopenblas.a)
set(_cases
    "${_lp},${_bl}||TRUE|${_bl}||${_lp},${_bl}|"
    "${_acc},-lm,-ldl||TRUE|${_acc}||-lm,-ldl,${_acc}|"
    "${_ob},${_ob}||TRUE|${_ob}||${_ob}|"
    "${_st},m,Threads::Threads||FALSE|FALSE||${_st},m,Threads::Threads|"
    "${_st},m,Threads::Threads||TRUE|${_acc}||${_st},m,Threads::Threads,${_acc}|"
    "||TRUE|${_bl}||${_bl}|"
    "${_lp},${_bl}||TRUE|${_bl}|-fopenmp|${_lp},${_bl}|-fopenmp"
    "${_lp},${_bl}|-pthread,-fopenmp|TRUE|${_bl}|-fopenmp|${_lp},${_bl}|-pthread,-fopenmp"
    "${_lp}||TRUE|||${_lp}|"
    "${_lp}|-pthread|FALSE|FALSE||${_lp}|-pthread")
set(_n 0)
foreach(_case IN LISTS _cases)
    math(EXPR _n "${_n} + 1")
    string(REPLACE "|" ";" _case "${_case}")
    foreach(_i RANGE 0 6)
        list(GET _case ${_i} _f)
        string(REPLACE "," ";" _f${_i} "${_f}")
    endforeach()
    set(LAPACK_LIBRARIES "${_f0}")
    set(LAPACK_LINKER_FLAGS "${_f1}")
    set(BLAS_FOUND ${_f2})
    set(BLAS_LIBRARIES "${_f3}")
    set(BLAS_LINKER_FLAGS "${_f4}")
    mrtk_lapack_link_items(_libs _flags)
    expect("link libraries, case ${_n}" "${_libs}" "${_f5}")
    expect("link options, case ${_n}" "${_flags}" "${_f6}")
endforeach()
# What the package records is what is linked, in the same order.
set(LAPACK_LIBRARIES ${_acc} -lm -ldl)
set(LAPACK_LINKER_FLAGS "")
set(BLAS_FOUND TRUE)
set(BLAS_LIBRARIES ${_acc})
set(BLAS_LINKER_FLAGS "")
mrtk_lapack_link_items(_libs _flags)
mrtk_lapack_package_items(_items _provider _reason ${_libs} ${_flags})
expect("Accelerate as linked, recorded" "${_items}" "flag=-lm;flag=-ldl;framework=Accelerate")
unset(LAPACK_LIBRARIES)
unset(LAPACK_LINKER_FLAGS)
unset(BLAS_FOUND)
unset(BLAS_LIBRARIES)
unset(BLAS_LINKER_FLAGS)

# ── Known ILP64 names ───────────────────────────────────────────────────────
foreach(_name libopenblas64.so libopenblas64_.so.0 libopenblas_64.dylib libopenblasp64.so
        libblas64.so.3 liblapack64.so libmkl_intel_ilp64.so)
    _mrtklib_blas_ilp64_name(_hit "/usr/lib/${_name}")
    expect("${_name} is ILP64 by its name" "${_hit}" "/usr/lib/${_name}")
endforeach()
foreach(_name libopenblas.so libopenblas.0.dylib libblas.so.3 liblapack.so libopenblasp.so
        Accelerate.framework libmkl_intel_lp64.so)
    _mrtklib_blas_ilp64_name(_hit "/usr/lib/x86_64-linux-gnu/${_name}")
    expect("${_name} is not ILP64 by its name" "${_hit}" "")
endforeach()

# ── Install destinations ────────────────────────────────────────────────────
# A source tree with a build directory inside, one beside it, and a link.
file(REMOVE_RECURSE ${WORK})
file(MAKE_DIRECTORY ${WORK}/src/include/mrtklib ${WORK}/src/build ${WORK}/src/other ${WORK}/beside)
file(WRITE ${WORK}/src/other/CMakeCache.txt "")
file(CREATE_LINK ${WORK}/src ${WORK}/link SYMBOLIC)
set(_dirs include/mrtklib lib lib/cmake/mrtklib)
# <prefix> | <destdir> | <binary> | <refused destination, or empty>
set(_cases
    "${WORK}/src|||${WORK}/src/build|${WORK}/src/include/mrtklib"
    "${WORK}/src/build/install|||${WORK}/src/build|"
    "${WORK}/src/build|||${WORK}/src/build|${WORK}/src/build/include/mrtklib"
    "${WORK}/src/install|||${WORK}/src/build|${WORK}/src/install/include/mrtklib"
    "${WORK}/src/other/install|||${WORK}/src/build|"
    "${WORK}/src/other/consumer/stage|||${WORK}/src/other/consumer/build|"
    "${WORK}/src/other|||${WORK}/src/build|${WORK}/src/other/include/mrtklib"
    "${WORK}/src/cmake|||${WORK}/src/build|${WORK}/src/cmake/include/mrtklib"
    "${WORK}/link|||${WORK}/src/build|${WORK}/src/include/mrtklib"
    "${WORK}/src/build/../..|||${WORK}/src/build|"
    "${WORK}/src/build/..|||${WORK}/src/build|${WORK}/src/include/mrtklib"
    "/|${WORK}/src||${WORK}/src/build|${WORK}/src/include/mrtklib"
    "/usr|${WORK}/beside||${WORK}/src/build|"
    "${WORK}/beside/install|||${WORK}/beside|"
    "${WORK}/beside|||${WORK}/beside|${WORK}/beside/include/mrtklib"
    "${WORK}/src|||${WORK}/src|${WORK}/src/include/mrtklib"
    "${WORK}/src/build|||${WORK}/src|${WORK}/src/build/include/mrtklib")
foreach(_case IN LISTS _cases)
    string(REPLACE "|" ";" _case "${_case}")
    list(GET _case 0 _prefix)
    list(GET _case 1 _destdir)
    list(GET _case 3 _binary)
    list(LENGTH _case _n)
    set(_want "")
    if(_n GREATER 4)
        list(GET _case 4 _want)
    endif()
    if(_want)
        _mrtk_real_path(_want "${_want}")
    endif()
    mrtk_install_refused(_got "${_prefix}" "${_destdir}" "${WORK}/src" "${_binary}" ${_dirs})
    expect("prefix ${_prefix} DESTDIR '${_destdir}' binary ${_binary}" "${_got}" "${_want}")
endforeach()
# A non-default include directory inside the source tree.
mrtk_install_refused(_got "${WORK}/src" "" "${WORK}/src" "${WORK}/src/build" inc/mrtklib lib)
get_filename_component(_w "${WORK}/src" REALPATH)
expect("CMAKE_INSTALL_INCLUDEDIR=inc in the source tree" "${_got}" "${_w}/inc/mrtklib")
file(REMOVE_RECURSE ${WORK})

# ── Re-resolution where the package is used ─────────────────────────────────
# Script mode has no platform files; CMake 3.15 find_library needs these.
set(CMAKE_FIND_LIBRARY_PREFIXES lib)
set(CMAKE_FIND_LIBRARY_SUFFIXES .so .dylib .a)
_mrtklib_blas_resolve(_link _error lib=mrtklib_no_such_blas)
expect("a library not found here is reported"
    "${_error}" "MRTKLIB was built with the mrtklib_no_such_blas library, which was not found here. Add the prefix it is installed in to CMAKE_PREFIX_PATH, or set MRTKLIB_mrtklib_no_such_blas_LIBRARY to the library file (an LP64 build, with 32-bit integers).")
set(MRTKLIB_openblas_LIBRARY /opt/x/lib/libopenblas64_.so)
_mrtklib_blas_resolve(_link _error lib=openblas)
set(_hit FALSE)
if(_error MATCHES "an ILP64" AND NOT _link)
    set(_hit TRUE)
endif()
expect("an ILP64 name given for openblas is refused" "${_hit}" "TRUE")
set(MRTKLIB_openblas_LIBRARY /opt/x/lib/libopenblas.so)
_mrtklib_blas_resolve(_link _error framework=Accelerate flag=-lm lib=openblas)
expect("items resolved in order" "${_link}" "-framework Accelerate;-lm;/opt/x/lib/libopenblas.so")

if(_fails)
    message(FATAL_ERROR "${_fails} package rule(s) failed")
endif()
message("all package rules hold")
