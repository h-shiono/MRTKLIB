# consumer_targets.cmake — the programs of the consumer tests.
#
# Included by the consumer projects (subdir/, fetchcontent/) once the target
# mrtklib::mrtklib exists. Every program is C++17 and links only that target:
# no include directory, compile definition or library of MRTKLIB is added by
# hand. Inputs:
#   CONSUMER_HEADERS        public headers to compile one by one as C++17
#   CONSUMER_SOURCE_INCLUDE the include/ directory of the MRTKLIB sources,
#                           for the two targets that imitate a build without
#                           CMake (build_config.cpp); not set for an
#                           installed package, which has no such directory

set(_src ${CMAKE_CURRENT_LIST_DIR}/src)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
# A multi-config generator (Ninja Multi-Config, Xcode) would add a
# configuration directory; the tests look in bin/ for every configuration.
foreach(_cfg IN LISTS CMAKE_CONFIGURATION_TYPES)
    string(TOUPPER ${_cfg} _cfg)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${_cfg} ${CMAKE_BINARY_DIR}/bin)
endforeach()

# Warnings of the consumer's own code, errors on GCC and Clang. The MRTKLIB
# headers are ordinary (not SYSTEM) include directories, so they are checked
# too.
function(consumer_target name)
    target_compile_features(${name} PRIVATE cxx_std_17)
    set_target_properties(${name} PROPERTIES CXX_EXTENSIONS OFF)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${name} PRIVATE -Wall -Wextra -Werror)
    endif()
endfunction()

add_executable(consumer_satpos ${_src}/satpos_check.cpp)
add_executable(consumer_matrix ${_src}/matrix_check.cpp)
add_executable(consumer_link ${_src}/link_check.cpp)
add_executable(consumer_abi_dump ${_src}/abi_dump.cpp)
add_executable(consumer_cb_none ${_src}/callbacks.cpp)
add_executable(consumer_cb_partial ${_src}/callbacks.cpp)
target_compile_definitions(consumer_cb_partial PRIVATE CONSUMER_SHOWMSG)
add_executable(consumer_cb_all ${_src}/callbacks.cpp)
target_compile_definitions(consumer_cb_all PRIVATE CONSUMER_SHOWMSG CONSUMER_SETTSPAN CONSUMER_SETTIME)
foreach(_t consumer_satpos consumer_matrix consumer_link consumer_abi_dump consumer_cb_none consumer_cb_partial consumer_cb_all)
    target_link_libraries(${_t} PRIVATE mrtklib::mrtklib)
    consumer_target(${_t})
endforeach()

# Every public header alone, between C++ standard headers.
set(_hdr_dir ${CMAKE_BINARY_DIR}/consumer_headers)
set(_hdr_sources "")
foreach(_h IN LISTS CONSUMER_HEADERS)
    get_filename_component(_name ${_h} NAME_WE)
    set(_tu ${_hdr_dir}/${_name}.cpp)
    file(WRITE ${_tu}.tmp
        "#include <cmath>\n#include <string>\n#include <mrtklib/${_name}.h>\n"
        "#include <algorithm>\n#include <vector>\n")
    configure_file(${_tu}.tmp ${_tu} COPYONLY)
    list(APPEND _hdr_sources ${_tu})
endforeach()
add_library(consumer_headers OBJECT ${_hdr_sources})
target_link_libraries(consumer_headers PRIVATE mrtklib::mrtklib)
consumer_target(consumer_headers)

if(CONSUMER_SOURCE_INCLUDE)
    # Without CMake and without MRTK_USE_BUILD_CONFIG: the header defaults, as
    # before (built with everything else).
    add_library(consumer_nocheck OBJECT ${_src}/build_config.cpp)
    target_include_directories(consumer_nocheck PRIVATE ${CONSUMER_SOURCE_INCLUDE})
    consumer_target(consumer_nocheck)

    # Expected to fail; built one by one by the tests, never by "all".
    add_library(consumer_config_missing OBJECT ${_src}/build_config.cpp)
    set_target_properties(consumer_config_missing PROPERTIES EXCLUDE_FROM_ALL TRUE)
    target_include_directories(consumer_config_missing PRIVATE ${CONSUMER_SOURCE_INCLUDE})
    target_compile_definitions(consumer_config_missing PRIVATE MRTK_USE_BUILD_CONFIG=1)
    target_compile_features(consumer_config_missing PRIVATE cxx_std_17)
endif()
# Expected to fail as well: a layout macro the library was not built with.
foreach(_m NFREQ NEXOBS MAXOBS ENALEO NOGLO)
    string(TOLOWER ${_m} _l)
    add_executable(consumer_mismatch_${_l} EXCLUDE_FROM_ALL ${_src}/abi_mismatch.cpp)
    target_compile_definitions(consumer_mismatch_${_l} PRIVATE CONSUMER_MISMATCH_${_m})
    target_link_libraries(consumer_mismatch_${_l} PRIVATE mrtklib::mrtklib)
    target_compile_features(consumer_mismatch_${_l} PRIVATE cxx_std_17)
endforeach()

install(TARGETS consumer_satpos RUNTIME DESTINATION bin)
