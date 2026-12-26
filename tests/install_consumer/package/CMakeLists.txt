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
# LIBUASSET_REPO_ROOT is used here for the fixture and below for README.md. The
# installed package remains the only libuasset include path and library link.
# Compile the shared synthetic C ABI fixture from repository test support as a
# separate object library, so the consumer stays strict C11 while only the
# fixture is C++ and no second executable or fixture copy is introduced. No
# libuasset include directory or library is needed to build the fixture.
set(_support_root "${LIBUASSET_REPO_ROOT}/tests/support")
set(_fixture_source "${_support_root}/api/c_abi_acceptance_fixture.cpp")
if(NOT EXISTS "${_fixture_source}")
message(FATAL_ERROR
"Synthetic fixture source not found under ${_support_root}: ${_fixture_source}")
endif()
add_library(libuasset_install_consumer_fixture OBJECT "${_fixture_source}")
target_include_directories(libuasset_install_consumer_fixture PRIVATE
"${_support_root}/api")
set_target_properties(libuasset_install_consumer_fixture PROPERTIES
POSITION_INDEPENDENT_CODE ON
CXX_STANDARD 23 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
add_executable(libuasset_install_consumer
"${LIBUASSET_CONSUMER_SOURCE}"
$<TARGET_OBJECTS:libuasset_install_consumer_fixture>)
target_include_directories(libuasset_install_consumer PRIVATE
"${LIBUASSET_REPO_ROOT}/tests")

# Compile and link the README C11 example verbatim against the installed
# package. Its placeholder export/property values are not runnable, so only
# strict C11 compilation and linking are checked here.
set(_readme "${LIBUASSET_REPO_ROOT}/README.md")
if(NOT LIBUASSET_REPO_ROOT OR NOT EXISTS "${_readme}")
message(FATAL_ERROR "README.md not found: ${_readme}")
endif()
file(READ "${_readme}" _readme_content)
string(FIND "${_readme_content}" "#### C11 example: discover, lookup, resolve, edit, save and reopen\n"
_readme_heading)
if(_readme_heading EQUAL -1)
message(FATAL_ERROR "README C11 example heading not found")
endif()
string(SUBSTRING "${_readme_content}" ${_readme_heading} -1 _readme_tail)
string(FIND "${_readme_tail}" "```c\n" _readme_open)
if(_readme_open EQUAL -1)
message(FATAL_ERROR "README C11 example code block not found")
endif()
math(EXPR _readme_start "${_readme_open} + 5")
string(SUBSTRING "${_readme_tail}" ${_readme_start} -1 _readme_code_tail)
string(FIND "${_readme_code_tail}" "\n```" _readme_close)
if(_readme_close EQUAL -1)
message(FATAL_ERROR "README C11 example code block is not closed")
endif()
string(SUBSTRING "${_readme_code_tail}" 0 ${_readme_close} _readme_example)
set(_readme_source "${CMAKE_CURRENT_BINARY_DIR}/readme_example.c")
file(WRITE "${_readme_source}" "${_readme_example}\n")
add_executable(libuasset_readme_example "${_readme_source}")
target_link_libraries(libuasset_readme_example PRIVATE ${_library_target})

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
set(_header_cpp_sources "")
set(_index 0)
foreach(_header IN LISTS _public_headers)
math(EXPR _index "${_index} + 1")
file(RELATIVE_PATH _relative "${LIBUASSET_INSTALL_PREFIX}/include" "${_header}")
foreach(_language IN ITEMS C CXX)
if(_language STREQUAL "C")
set(_extension c)
set(_symbol "libuasset_header_check_${_index}(void)")
set(_language_sources _header_sources)
else()
set(_extension cpp)
set(_symbol "libuasset_header_cpp_check_${_index}()")
set(_language_sources _header_cpp_sources)
endif()
set(_source "${CMAKE_CURRENT_BINARY_DIR}/header_${_index}.${_extension}")
file(WRITE "${_source}" "#include <${_relative}>\nint ${_symbol} { return 0; }\n")
list(APPEND ${_language_sources} "${_source}")
endforeach()
endforeach()
# Each generated translation unit includes exactly one installed header, so all
# installed headers are compiled independently as strict C11 and C++.
# Keep the consumer source strict C11 while enabling CXX in this project so the
# imported target's language metadata selects the correct C++ linker/runtime.
add_library(libuasset_header_checks OBJECT ${_header_sources})
target_link_libraries(libuasset_header_checks PRIVATE ${_library_target})
add_library(libuasset_header_cpp_checks OBJECT ${_header_cpp_sources})
target_link_libraries(libuasset_header_cpp_checks PRIVATE ${_library_target})

target_link_libraries(libuasset_install_consumer PRIVATE ${_library_target})
foreach(_target IN ITEMS libuasset_install_consumer libuasset_readme_example
libuasset_header_checks)
set_target_properties(${_target} PROPERTIES
C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
endforeach()
set_target_properties(libuasset_header_cpp_checks PROPERTIES
CXX_STANDARD 23 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
enable_testing()
add_test(NAME consumer.run COMMAND libuasset_install_consumer)
if(WIN32)
set_tests_properties(consumer.run PROPERTIES
ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_library_dir}")
endif()
