# MrtkPackage.cmake — install rules of the MRTKLIB library package.
#
# Included by CMakeLists.txt when it generates the install rules, and by the
# install script (cmake --install), which runs mrtk_install_check() before it
# writes a file of the library package (docs/guide/library.md).

include_guard(GLOBAL)

# Whether <path> is <dir> or below it. Paths are compared as they are spelt,
# without case on macOS and Windows.
function(_mrtk_path_within out path dir)
    set(_p "${path}")
    set(_d "${dir}")
    if(CMAKE_HOST_APPLE OR CMAKE_HOST_WIN32)
        string(TOLOWER "${_p}" _p)
        string(TOLOWER "${_d}" _d)
    endif()
    string(REGEX REPLACE "/+$" "" _d "${_d}")
    string(LENGTH "${_d}/" _n)
    string(LENGTH "${_p}" _np)
    set(${out} FALSE PARENT_SCOPE)
    if(_p STREQUAL _d)
        set(${out} TRUE PARENT_SCOPE)
    elseif(_np GREATER _n OR _np EQUAL _n)
        string(SUBSTRING "${_p}" 0 ${_n} _head)
        if(_head STREQUAL "${_d}/")
            set(${out} TRUE PARENT_SCOPE)
        endif()
    endif()
endfunction()

# <path> made absolute, with ".." folded and the symbolic links of its
# existing part resolved; the part that does not exist yet is appended as it
# is.
function(_mrtk_real_path out path)
    get_filename_component(_path "${path}" ABSOLUTE)
    set(_head "${_path}")
    set(_tail "")
    while(NOT EXISTS "${_head}")
        get_filename_component(_parent "${_head}" DIRECTORY)
        get_filename_component(_name "${_head}" NAME)
        if(_parent STREQUAL _head OR _parent STREQUAL "")
            break()
        endif()
        set(_tail "/${_name}${_tail}")
        set(_head "${_parent}")
    endwhile()
    if(EXISTS "${_head}")
        get_filename_component(_head "${_head}" REALPATH)
    endif()
    set(${out} "${_head}${_tail}" PARENT_SCOPE)
endfunction()

# The first of the destinations <ARGN> (relative to <prefix>, or absolute)
# that lands where the library package must not go, or "". In the source
# tree a destination is accepted only below a build directory: the one of
# this build, or another one (with a CMakeCache.txt) directly in the source
# tree, such as build/ of the default preset. Never accepted: the include
# directories the builds use (<source>/include, <build directory>/include),
# whose headers would be found before the ones a build generates.
# <destdir> is prepended as DESTDIR is.
function(mrtk_install_refused out prefix destdir source binary)
    set(${out} "" PARENT_SCOPE)
    _mrtk_real_path(_src "${source}")
    _mrtk_real_path(_bin "${binary}")
    foreach(_dest IN LISTS ARGN)
        if(NOT IS_ABSOLUTE "${_dest}")
            set(_dest "${prefix}/${_dest}")
        endif()
        if(destdir)
            set(_dest "${destdir}/${_dest}")
        endif()
        _mrtk_real_path(_dest "${_dest}")
        _mrtk_path_within(_in_bin "${_dest}" "${_bin}")
        _mrtk_path_within(_in_bin_include "${_dest}" "${_bin}/include")
        _mrtk_path_within(_in_src "${_dest}" "${_src}")
        set(_refused FALSE)
        if(_in_bin_include)
            set(_refused TRUE)
        elseif(_in_src)
            # The directory directly in the source tree that holds <dest>.
            file(RELATIVE_PATH _rel "${_src}" "${_dest}")
            string(REGEX REPLACE "/.*" "" _top "${_rel}")
            set(_build_dir FALSE)
            if(_top)
                _mrtk_path_within(_bin_in_top "${_bin}" "${_src}/${_top}")
                _mrtk_path_within(_src_in_bin "${_src}" "${_bin}")
                if((_bin_in_top AND NOT _src_in_bin) OR EXISTS "${_src}/${_top}/CMakeCache.txt")
                    set(_build_dir TRUE)
                endif()
            endif()
            _mrtk_path_within(_in_top_include "${_dest}" "${_src}/${_top}/include")
            if(NOT _build_dir OR _in_top_include)
                set(_refused TRUE)
            endif()
        endif()
        if(_refused)
            set(${out} "${_dest}" PARENT_SCOPE)
            return()
        endif()
    endforeach()
endfunction()

# Run by cmake --install before the first file of the library package: stops
# the installation when the prefix it got (--prefix, DESTDIR) points into the
# MRTKLIB source tree.
function(mrtk_install_check prefix destdir source binary)
    mrtk_install_refused(_refused "${prefix}" "${destdir}" "${source}" "${binary}" ${ARGN})
    if(_refused)
        set(_given "prefix '${prefix}'")
        if(destdir)
            string(APPEND _given ", DESTDIR '${destdir}'")
        endif()
        message(FATAL_ERROR
            "MRTKLIB: not installing the library into its own source tree "
            "(${_refused}, ${_given}). Installed headers there would be found "
            "before the ones the build generates. Install to a prefix outside the "
            "source tree, or below the build directory: the library preset installs "
            "to build-library/install (cmake --install build-library). Nothing was "
            "installed.")
    endif()
endfunction()

# The link items of mrtklib::lapack, from the result of find_package(LAPACK):
# what FindLAPACK (3.18 and later) puts into LAPACK::LAPACK, with the BLAS it
# found itself in place of BLAS::BLAS. When BLAS was found, the BLAS libraries
# and linker flags are taken out of the LAPACK ones and added last, also when
# there are no LAPACK ones: a compiler that links LAPACK by itself leaves
# LAPACK_LIBRARIES empty, and the pkg-config search sets no
# LAPACK_LINKER_FLAGS. Everything else that looks at the external BLAS/LAPACK
# (the ILP64 name check, the OpenBLAS check of MRTK_DETERMINISTIC_BLAS, the
# package and its LP64 check) takes these lists, so that it sees what is
# linked.
function(mrtk_lapack_link_items out_libs out_flags)
    set(_libs ${LAPACK_LIBRARIES})
    set(_flags ${LAPACK_LINKER_FLAGS})
    if(BLAS_FOUND)
        if(_libs AND BLAS_LIBRARIES)
            list(REMOVE_ITEM _libs ${BLAS_LIBRARIES})
        endif()
        if(_flags AND BLAS_LINKER_FLAGS)
            list(REMOVE_ITEM _flags ${BLAS_LINKER_FLAGS})
        endif()
        list(APPEND _libs ${BLAS_LIBRARIES})
        list(APPEND _flags ${BLAS_LINKER_FLAGS})
    endif()
    set(${out_libs} "${_libs}" PARENT_SCOPE)
    set(${out_flags} "${_flags}" PARENT_SCOPE)
endfunction()

# The external BLAS/LAPACK as the package records it (mrtklibBlas.cmake), from
# the link items of mrtklib::lapack (mrtk_lapack_link_items).
# Supported: Apple Accelerate, a shared OpenBLAS, the shared LAPACK and BLAS
# of a Linux distribution, plus -lm, -ldl, -lpthread, -lrt, -pthread and
# Threads::Threads. For anything else <out_reason> says what is not
# supported, and no package is generated.
function(mrtk_lapack_package_items out_items out_provider out_reason)
    set(_items "")
    set(_reason "")
    foreach(_x IN LISTS ARGN)
        if(_x MATCHES "^-l(m|dl|pthread|rt)$" OR _x STREQUAL "-pthread"
           OR _x STREQUAL "Threads::Threads")
            list(APPEND _items "flag=${_x}")
        elseif(_x MATCHES "^(m|dl|pthread|rt)$")
            list(APPEND _items "flag=-l${_x}")
        elseif(_x MATCHES "\\.framework/?$" OR _x MATCHES "^-framework ")
            string(REGEX REPLACE "^-framework +" "" _fw "${_x}")
            string(REGEX REPLACE "\\.framework/?$" "" _fw "${_fw}")
            get_filename_component(_fw "${_fw}" NAME)
            if(_fw STREQUAL "Accelerate")
                list(APPEND _items "framework=Accelerate")
            else()
                list(APPEND _reason "the framework ${_x}")
            endif()
        elseif(IS_ABSOLUTE "${_x}")
            get_filename_component(_file "${_x}" NAME)
            if(_file MATCHES "\\.a$")
                list(APPEND _reason "the static library ${_x}")
            elseif(_file MATCHES "^lib([^.]+)(\\.[0-9]+)*\\.(so|dylib|tbd)(\\.[0-9]+)*$")
                set(_lib "${CMAKE_MATCH_1}")
                if(_lib MATCHES "^(openblas|lapack|blas)$")
                    list(APPEND _items "lib=${_lib}")
                else()
                    list(APPEND _reason "the library ${_x}")
                endif()
            else()
                list(APPEND _reason "the library ${_x}")
            endif()
        else()
            list(APPEND _reason "the link item ${_x}")
        endif()
    endforeach()
    list(REMOVE_DUPLICATES _items)
    set(_provider "")
    if(NOT _reason)
        if("framework=Accelerate" IN_LIST _items)
            set(_provider "Accelerate")
        elseif("lib=openblas" IN_LIST _items)
            set(_provider "OpenBLAS")
        elseif("lib=lapack" IN_LIST _items AND "lib=blas" IN_LIST _items)
            set(_provider "LAPACK+BLAS")
        else()
            list(APPEND _reason "a LAPACK without its BLAS")
        endif()
    endif()
    if(_reason)
        set(_items "")
    endif()
    string(REPLACE ";" ", " _reason "${_reason}")
    set(${out_items} "${_items}" PARENT_SCOPE)
    set(${out_provider} "${_provider}" PARENT_SCOPE)
    set(${out_reason} "${_reason}" PARENT_SCOPE)
endfunction()
