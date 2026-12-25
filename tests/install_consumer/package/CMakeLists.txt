# Downstream consumer project for the installed libuasset package.
# Configured only against a fresh prefix with system/environment prefixes
# disabled, so a missing or stale package cannot fall back to system search.
cmake_minimum_required(VERSION 3.25)
project(libuasset_install_consumer LANGUAGES C CXX)

find_package(libuasset CONFIG REQUIRED
PATHS "${LIBUASSET_INSTALL_PREFIX}" NO_DEFAULT_PATH)
file(REAL_PATH "${LIBUASSET_INSTALL_PREFIX}" _prefix_real)
file(REAL_PATH "${libuasset_DIR}" _config_dir_real)
cmake_path(IS_PREFIX _prefix_real "${_config_dir_real}" _config_inside)
if(NOT _config_inside)
message(FATAL_ERROR
"libuasset resolved outside the fresh prefix: ${libuasset_DIR}")
endif()
message(STATUS "Resolved package: ${libuasset_DIR}")

if(NOT TARGET libuasset::libuasset)
message(FATAL_ERROR "Installed package does not export libuasset::libuasset")
endif()
get_target_property(_target_type libuasset::libuasset TYPE)
if(NOT _target_type STREQUAL "${LIBUASSET_EXPECTED_TYPE}")
message(FATAL_ERROR
"Expected libuasset::libuasset to be ${LIBUASSET_EXPECTED_TYPE}, got ${_target_type}")
endif()
if(NOT "${LIBUASSET_EXPECTED_VARIANT}" STREQUAL "")
if(NOT TARGET libuasset::${LIBUASSET_EXPECTED_VARIANT})
message(FATAL_ERROR
"Installed package does not export libuasset::${LIBUASSET_EXPECTED_VARIANT}")
endif()
set(_library_target libuasset::${LIBUASSET_EXPECTED_VARIANT})
get_target_property(_variant_type ${_library_target} TYPE)
if(NOT _variant_type STREQUAL "SHARED_LIBRARY")
message(FATAL_ERROR
"Expected variant target ${_library_target} to be SHARED_LIBRARY, got ${_variant_type}")
endif()
else()
set(_library_target libuasset::libuasset)
endif()
message(STATUS "Consumer links ${_library_target}")
set(_library_location "")
foreach(_property IN ITEMS IMPORTED_LOCATION_DEBUG IMPORTED_LOCATION)
get_target_property(_value ${_library_target} ${_property})
if(_value)
set(_library_location "${_value}")
break()
endif()
endforeach()
if(NOT _library_location)
message(FATAL_ERROR "No imported library location on ${_library_target}")
endif()
file(REAL_PATH "${_library_location}" _library_real)
cmake_path(IS_PREFIX _prefix_real "${_library_real}" _library_inside)
if(NOT _library_inside)
message(FATAL_ERROR
"${_library_target} resolves outside the fresh prefix: ${_library_location}")
endif()
message(STATUS "Resolved library: ${_library_real}")
get_filename_component(_library_dir "${_library_real}" DIRECTORY)
get_target_property(_include_dirs ${_library_target} INTERFACE_INCLUDE_DIRECTORIES)
foreach(_include_dir IN LISTS _include_dirs)
file(REAL_PATH "${_include_dir}" _include_real)
cmake_path(IS_PREFIX _prefix_real "${_include_real}" _include_inside)
if(NOT _include_inside)
message(FATAL_ERROR
"${_library_target} includes outside the fresh prefix: ${_include_dir}")
endif()
endforeach()

set(LIBUASSET_CONSUMER_SOURCE "${CMAKE_CURRENT_LIST_DIR}/consumer.c")
add_executable(libuasset_install_consumer "${LIBUASSET_CONSUMER_SOURCE}")

# Discover every installed public header, including generated version.h.
file(GLOB_RECURSE _public_headers
LIST_DIRECTORIES false
"${LIBUASSET_INSTALL_PREFIX}/include/libuasset/*.h"
)
list(SORT _public_headers)
list(LENGTH _public_headers _header_count)
if(_header_count EQUAL 0)
message(FATAL_ERROR
"No installed public headers found under ${LIBUASSET_INSTALL_PREFIX}/include")
endif()
if(NOT EXISTS "${LIBUASSET_INSTALL_PREFIX}/include/libuasset/version.h")
message(FATAL_ERROR "Generated version.h was not installed")
endif()
message(STATUS "Installed public headers: ${_header_count}")

set(_header_sources "")
set(_index 0)
foreach(_header IN LISTS _public_headers)
math(EXPR _index "${_index} + 1")
file(RELATIVE_PATH _relative "${LIBUASSET_INSTALL_PREFIX}/include" "${_header}")
set(_source "${CMAKE_CURRENT_BINARY_DIR}/header_${_index}.c")
file(WRITE "${_source}"
"#include <${_relative}>\nint libuasset_header_check_${_index}(void) { return 0; }\n")
list(APPEND _header_sources "${_source}")
endforeach()
# Each generated translation unit includes exactly one installed header, so all
# installed headers are compiled independently.
# Keep the consumer source strict C11 while enabling CXX in this project so the
# imported target's language metadata selects the correct C++ linker/runtime.
add_library(libuasset_header_checks OBJECT ${_header_sources})
target_link_libraries(libuasset_header_checks PRIVATE ${_library_target})

target_link_libraries(libuasset_install_consumer PRIVATE ${_library_target})
foreach(_target IN ITEMS libuasset_install_consumer libuasset_header_checks)
set_target_properties(${_target} PROPERTIES
C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
endforeach()
enable_testing()
add_test(NAME consumer.run COMMAND libuasset_install_consumer)
if(WIN32)
set_tests_properties(consumer.run PROPERTIES
ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_library_dir}")
endif()
