# A C++-only project that uses an installed MRTKLIB with find_package().
#
# Built by the consumer_package_* tests (tests/consumer/consumer_tests.cmake)
# against a package that run_consumer.cmake installed and then moved, found
# through mrtklib_DIR or CMAKE_PREFIX_PATH. Before it looks for MRTKLIB it
# has a LAPACK of its own, BLA_* settings that ask for an ILP64 BLAS, and
# LAPACK::LAPACK and BLAS::BLAS targets; afterwards it checks that the
# package changed none of them and took nothing from them. Inputs:
#   CONSUMER_FIND_VERSION     the version to ask for (EXACT)
#   CONSUMER_EXPECT_BACKEND   internal or lapack
#   CONSUMER_EXPECT_PROVIDER  Accelerate, OpenBLAS, LAPACK+BLAS or empty
#   CONSUMER_FORBIDDEN        ","-separated paths the imported targets must
#                             not refer to (MRTKLIB sources, its build tree)
cmake_minimum_required(VERSION 3.15)
project(consumer LANGUAGES CXX)

# The parent's own LAPACK, then stand-ins for whatever was not found: their
# link item does not exist, so linking one would fail the build.
find_package(LAPACK QUIET)
foreach(_t LAPACK BLAS)
    if(NOT TARGET ${_t}::${_t})
        add_library(${_t}::${_t} INTERFACE IMPORTED)
        set_target_properties(${_t}::${_t} PROPERTIES
            INTERFACE_LINK_LIBRARIES consumer_no_such_${_t})
        set(${_t}_FOUND TRUE)
        set(${_t}_LIBRARIES consumer_no_such_${_t})
    endif()
endforeach()
set(BLA_VENDOR Intel10_64ilp)
set(BLA_SIZEOF_INTEGER 8)
set(BLA_STATIC ON)
set(BLA_VENDOR Intel10_64ilp CACHE STRING "parent's choice")

set(_watch_vars
    BLA_VENDOR BLA_SIZEOF_INTEGER BLA_STATIC LAPACK_FOUND LAPACK_LIBRARIES BLAS_FOUND
    BLAS_LIBRARIES CMAKE_CXX_FLAGS CMAKE_EXE_LINKER_FLAGS CMAKE_BUILD_TYPE)
foreach(_v IN LISTS _watch_vars)
    set(_before_${_v} "${${_v}}")
    set(_cache_before_${_v} "$CACHE{${_v}}")
endforeach()
foreach(_t LAPACK BLAS)
    get_target_property(_before_${_t}_link ${_t}::${_t} INTERFACE_LINK_LIBRARIES)
endforeach()
get_cmake_property(_cache_before CACHE_VARIABLES)

# Twice, as two parts of one project may do: the second call must find the
# targets of the first and define nothing again.
find_package(mrtklib ${CONSUMER_FIND_VERSION} EXACT CONFIG REQUIRED)
find_package(mrtklib ${CONSUMER_FIND_VERSION} EXACT CONFIG REQUIRED)
message(STATUS "mrtklib ${mrtklib_VERSION} from ${mrtklib_DIR}: backend "
    "${mrtklib_MATRIX_BACKEND} ${mrtklib_LAPACK_PROVIDER} (deterministic "
    "${mrtklib_DETERMINISTIC_BLAS}) ${mrtklib_LAPACK_LIBRARIES}")

set(_errors "")
foreach(_v IN LISTS _watch_vars)
    if(NOT "${${_v}}" STREQUAL "${_before_${_v}}")
        list(APPEND _errors "variable ${_v} changed: '${_before_${_v}}' -> '${${_v}}'")
    endif()
    if(NOT "$CACHE{${_v}}" STREQUAL "${_cache_before_${_v}}")
        list(APPEND _errors "cache entry ${_v} changed")
    endif()
endforeach()
foreach(_t LAPACK BLAS)
    get_target_property(_now ${_t}::${_t} INTERFACE_LINK_LIBRARIES)
    if(NOT "${_now}" STREQUAL "${_before_${_t}_link}")
        list(APPEND _errors "${_t}::${_t} changed: '${_before_${_t}_link}' -> '${_now}'")
    endif()
endforeach()
# New cache entries: the package's own (MRTKLIB_<name>_LIBRARY, the record of
# a passed BLAS check) and those of Threads and ZLIB, nothing of FindBLAS or
# FindLAPACK.
get_cmake_property(_cache_after CACHE_VARIABLES)
foreach(_c IN LISTS _cache_after)
    # What find_package(mrtklib) may add: its own entries and those of
    # find_dependency(Threads) and find_dependency(ZLIB).
    if(NOT _c IN_LIST _cache_before AND NOT _c MATCHES
       "^(mrtklib_DIR|MRTKLIB_[A-Za-z0-9_]+_LIBRARY|MRTKLIB_BLAS_CHECKED_[0-9a-f]+|CMAKE_HAVE_LIBC_PTHREAD|CMAKE_HAVE_PTHREADS?_CREATE|CMAKE_HAVE_PTHREAD_H|THREADS_HAVE_PTHREAD_ARG|ZLIB_INCLUDE_DIR|ZLIB_LIBRARY(_RELEASE|_DEBUG)?|FIND_PACKAGE_MESSAGE_DETAILS_(Threads|ZLIB))$")
        list(APPEND _errors "the package added the cache entry ${_c}")
    endif()
endforeach()

if(NOT mrtklib_MATRIX_BACKEND STREQUAL CONSUMER_EXPECT_BACKEND
   OR NOT "${mrtklib_LAPACK_PROVIDER}" STREQUAL "${CONSUMER_EXPECT_PROVIDER}")
    list(APPEND _errors "backend '${mrtklib_MATRIX_BACKEND}' '${mrtklib_LAPACK_PROVIDER}', "
        "want '${CONSUMER_EXPECT_BACKEND}' '${CONSUMER_EXPECT_PROVIDER}'")
endif()

# The package's prefix, from mrtklib_DIR (<prefix>/<libdir>/cmake/mrtklib).
get_filename_component(_prefix "${mrtklib_DIR}/../../.." ABSOLUTE)
get_target_property(_imported mrtklib::mrtklib IMPORTED)
if(NOT _imported)
    list(APPEND _errors "mrtklib::mrtklib is not an imported target")
endif()
get_target_property(_defs mrtklib::mrtklib INTERFACE_COMPILE_DEFINITIONS)
string(REPLACE ";" " " _defs "${_defs}")
set(_want_defs "ENAGLO ENAGAL ENAQZS ENACMP ENAIRN NFREQ=5 NEXOBS=5 MRTK_USE_BUILD_CONFIG=1")
if(NOT _defs STREQUAL _want_defs)
    list(APPEND _errors "mrtklib::mrtklib passes on '${_defs}', want '${_want_defs}'")
endif()
get_target_property(_incs mrtklib::mrtklib INTERFACE_INCLUDE_DIRECTORIES)
list(LENGTH _incs _n)
if(NOT _n EQUAL 1)
    list(APPEND _errors "mrtklib::mrtklib has ${_n} include directories: ${_incs}")
endif()
foreach(_d IN LISTS _incs)
    string(FIND "${_d}" "${_prefix}/" _pos)
    if(NOT _pos EQUAL 0 OR NOT EXISTS "${_d}/mrtklib/mrtk_build_config.h")
        list(APPEND _errors "include directory ${_d} is not the package's (${_prefix})")
    endif()
endforeach()
get_target_property(_links mrtklib::mrtklib INTERFACE_LINK_LIBRARIES)
string(REPLACE ";" " " _links "${_links}")
if(CONSUMER_EXPECT_BACKEND STREQUAL "lapack")
    if(NOT _links MATCHES "LINK_ONLY:mrtklib::lapack" OR NOT TARGET mrtklib::lapack)
        list(APPEND _errors "a lapack package without mrtklib::lapack: ${_links}")
    else()
        get_target_property(_lapack mrtklib::lapack INTERFACE_LINK_LIBRARIES)
        if("${_lapack}" MATCHES "LAPACK::|BLAS::|consumer_no_such")
            list(APPEND _errors "mrtklib::lapack uses the parent's LAPACK: ${_lapack}")
        endif()
    endif()
elseif(_links MATCHES "lapack|LAPACK|blas|BLAS|Accelerate" OR TARGET mrtklib::lapack)
    list(APPEND _errors "an internal package links a BLAS/LAPACK: ${_links}")
endif()
string(REPLACE "," ";" _forbidden "${CONSUMER_FORBIDDEN}")
foreach(_p IN ITEMS INTERFACE_INCLUDE_DIRECTORIES INTERFACE_LINK_LIBRARIES
        IMPORTED_LOCATION_${CMAKE_BUILD_TYPE} IMPORTED_LOCATION)
    string(TOUPPER "${_p}" _p)
    get_target_property(_v mrtklib::mrtklib ${_p})
    foreach(_f IN LISTS _forbidden)
        string(FIND "${_v}" "${_f}" _pos)
        if(_v AND NOT _pos EQUAL -1)
            list(APPEND _errors "mrtklib::mrtklib ${_p} refers to ${_f}: ${_v}")
        endif()
    endforeach()
endforeach()

if(_errors)
    string(REPLACE ";" "\n  " _text "${_errors}")
    message(FATAL_ERROR "the installed MRTKLIB package:\n  ${_text}")
endif()
message(STATUS "consumer checks of the installed MRTKLIB passed")

file(GLOB CONSUMER_HEADERS ${_incs}/mrtklib/*.h)
include(${CMAKE_CURRENT_LIST_DIR}/../consumer_targets.cmake)
