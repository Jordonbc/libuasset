cmake_minimum_required(VERSION 3.25)

project(libuasset
    VERSION 0.1.0
    DESCRIPTION "C++23 library for working with Unreal Engine assets"
    LANGUAGES C CXX
)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(CTest)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(LIBUASSET_SANITIZERS "" CACHE STRING
    "Sanitizers to enable: address, undefined, or address,undefined (empty disables)")
option(LIBUASSET_ENABLE_EXTENDED_TESTS "Register extended tests with CTest" OFF)
option(LIBUASSET_BUILD_CLI "Build the development libuasset-cli executable" ON)
option(LIBUASSET_BUILD_PRODUCTS
    "Build final static/shared libraries and CLI in repository-root bin/<config>" OFF)
set(LIBUASSET_PRODUCT_OUTPUT_DIR "" CACHE STRING
    "Directory for final product outputs when LIBUASSET_BUILD_PRODUCTS is enabled (defaults to bin/<config> under the source root)")

# Final products are emitted only for an explicitly enabled, top-level,
# single-configuration Debug or Release build. Embedded consumers retain their
# normal binary-directory outputs; verification configurations stay isolated.
set(_libuasset_build_products OFF)
if(LIBUASSET_BUILD_PRODUCTS)
    if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
        if(NOT CMAKE_BUILD_TYPE STREQUAL "Debug" AND
           NOT CMAKE_BUILD_TYPE STREQUAL "Release")
            message(FATAL_ERROR
                "LIBUASSET_BUILD_PRODUCTS requires a Debug or Release configuration")
        endif()
        if(NOT "${CMAKE_CONFIGURATION_TYPES}" STREQUAL "")
            message(FATAL_ERROR
                "LIBUASSET_BUILD_PRODUCTS requires a single-configuration generator")
        endif()
        if(NOT LIBUASSET_SANITIZERS STREQUAL "")
            message(FATAL_ERROR
                "LIBUASSET_BUILD_PRODUCTS cannot be combined with sanitizers")
        endif()
        set(_libuasset_build_products ON)
        string(TOLOWER "${CMAKE_BUILD_TYPE}" _libuasset_product_configuration)
        set(_libuasset_distributable_dir
            "${CMAKE_CURRENT_SOURCE_DIR}/bin/${_libuasset_product_configuration}")
        if(NOT "${LIBUASSET_PRODUCT_OUTPUT_DIR}" STREQUAL "")
            if(NOT IS_ABSOLUTE "${LIBUASSET_PRODUCT_OUTPUT_DIR}")
                message(FATAL_ERROR "LIBUASSET_PRODUCT_OUTPUT_DIR must be an absolute path")
            endif()
            set(_libuasset_distributable_dir "${LIBUASSET_PRODUCT_OUTPUT_DIR}")
        endif()
        file(MAKE_DIRECTORY "${_libuasset_distributable_dir}")
    else()
        message(WARNING
            "Ignoring LIBUASSET_BUILD_PRODUCTS in an embedded project")
    endif()
endif()

function(libuasset_enable_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE
            $<$<COMPILE_LANGUAGE:CXX>:/W4 /permissive- /WX>
            $<$<COMPILE_LANGUAGE:C>:/W4 /WX>)
    else()
        target_compile_options(${target} PRIVATE
            $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra -Wpedantic -Werror>
            $<$<COMPILE_LANGUAGE:C>:-Wall -Wextra -Wpedantic -Werror>)
    endif()
endfunction()

if(NOT LIBUASSET_SANITIZERS STREQUAL "")
    string(REPLACE "," ";" _libuasset_sanitizers "${LIBUASSET_SANITIZERS}")
    set(_libuasset_enabled_sanitizers "")
    foreach(_libuasset_sanitizer IN LISTS _libuasset_sanitizers)
        string(STRIP "${_libuasset_sanitizer}" _libuasset_sanitizer)
        if(_libuasset_sanitizer STREQUAL "")
            continue()
        endif()
        if(NOT _libuasset_sanitizer MATCHES "^(address|undefined)$")
            message(FATAL_ERROR
                "Unsupported sanitizer '${_libuasset_sanitizer}' in LIBUASSET_SANITIZERS. "
                "Supported values are address and undefined, individually or combined as "
                "address,undefined.")
        endif()
        list(APPEND _libuasset_enabled_sanitizers "${_libuasset_sanitizer}")
    endforeach()
    list(REMOVE_DUPLICATES _libuasset_enabled_sanitizers)

    if(NOT _libuasset_enabled_sanitizers)
        message(FATAL_ERROR
            "LIBUASSET_SANITIZERS is set but names no supported sanitizer. "
            "Use address, undefined, or address,undefined.")
    endif()

    set(_libuasset_sanitize_compile_options "")
    set(_libuasset_sanitize_link_options "")
    if(MSVC)
        list(FIND _libuasset_enabled_sanitizers "undefined" _libuasset_ubsan_index)
        if(NOT _libuasset_ubsan_index EQUAL -1)
            message(FATAL_ERROR
                "UndefinedBehaviorSanitizer is not supported by MSVC. "
                "Use LIBUASSET_SANITIZERS=address for AddressSanitizer on MSVC.")
        endif()
        set(_libuasset_sanitize_compile_options /fsanitize=address)
        set(_libuasset_sanitize_link_options /fsanitize=address)
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT WIN32)
        list(JOIN _libuasset_enabled_sanitizers "," _libuasset_sanitizer_list)
        set(_libuasset_sanitize_flag "-fsanitize=${_libuasset_sanitizer_list}")
        set(_libuasset_sanitize_compile_options
            "${_libuasset_sanitize_flag}" -fno-omit-frame-pointer -fno-sanitize-recover=all)
        set(_libuasset_sanitize_link_options "${_libuasset_sanitize_flag}")
    else()
        list(JOIN _libuasset_enabled_sanitizers "," _libuasset_sanitizer_list)
        message(FATAL_ERROR
            "Sanitizers (${_libuasset_sanitizer_list}) are not supported for "
            "${CMAKE_CXX_COMPILER_ID} on this platform. Use GCC or Clang on a "
            "supported Unix platform, or MSVC with address only on Windows.")
    endif()

    include(CheckCXXSourceCompiles)
    list(JOIN _libuasset_sanitize_compile_options " "
         _libuasset_sanitize_compile_flags)
    set(CMAKE_REQUIRED_FLAGS "${_libuasset_sanitize_compile_flags}")
    set(CMAKE_REQUIRED_LINK_OPTIONS "${_libuasset_sanitize_link_options}")
    set(CMAKE_REQUIRED_QUIET ON)
    unset(LIBUASSET_SANITIZER_RUNTIME_AVAILABLE CACHE)
    check_cxx_source_compiles("int main() { return 0; }"
                              LIBUASSET_SANITIZER_RUNTIME_AVAILABLE)
    unset(CMAKE_REQUIRED_FLAGS)
    unset(CMAKE_REQUIRED_LINK_OPTIONS)
    unset(CMAKE_REQUIRED_QUIET)
    if(NOT LIBUASSET_SANITIZER_RUNTIME_AVAILABLE)
        message(FATAL_ERROR
            "The sanitizer runtime for LIBUASSET_SANITIZERS=${LIBUASSET_SANITIZERS} "
            "is unavailable or unsupported by ${CMAKE_CXX_COMPILER_ID}. Install the "
            "matching sanitizer runtime (for example libasan/libubsan for GCC or "
            "compiler-rt for Clang) and reconfigure.")
    endif()

    add_compile_options(${_libuasset_sanitize_compile_options})
    add_link_options(${_libuasset_sanitize_link_options})
endif()

# Centralised third-party dependencies (production always; testing only when
# BUILD_TESTING is enabled).
add_subdirectory(third_party)

file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/include/libuasset")
configure_file(cmake/version.h.in "${CMAKE_CURRENT_BINARY_DIR}/include/libuasset/version.h" @ONLY)

# Automatic first-party source discovery: adding, renaming, moving or deleting
# files under src/ must not require editing CMake files.
file(GLOB_RECURSE LIBUASSET_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.c"
)
file(GLOB_RECURSE LIBUASSET_INTERNAL_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h"
)
file(GLOB_RECURSE LIBUASSET_PUBLIC_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/include/libuasset/*.h"
)

# Determine which library variants this configuration must produce. Final
# product builds always produce both static and shared variants in one
# configure; other configurations preserve BUILD_SHARED_LIBS semantics.
set(_libuasset_need_static_target OFF)
set(_libuasset_need_shared_target OFF)
if(_libuasset_build_products)
    set(_libuasset_need_static_target ON)
    set(_libuasset_need_shared_target ON)
elseif(BUILD_SHARED_LIBS)
    set(_libuasset_need_shared_target ON)
    if(LIBUASSET_BUILD_CLI OR (BUILD_TESTING AND (WIN32 OR CYGWIN)))
        set(_libuasset_need_static_target ON)
    endif()
else()
    set(_libuasset_need_static_target ON)
endif()

set(LIBUASSET_STATIC_OBJECTS "")
set(LIBUASSET_SHARED_OBJECTS "")

# Adds private include directories for embedded third-party object libraries
# and system-package fallbacks to a first-party compilation target.
function(libuasset_add_private_dependency_includes target)
    if(DEFINED LIBUASSET_BLAKE3_OBJECT_TARGET AND
       TARGET ${LIBUASSET_BLAKE3_OBJECT_TARGET})
        get_target_property(_libuasset_blake3_includes
            ${LIBUASSET_BLAKE3_OBJECT_TARGET} INTERFACE_INCLUDE_DIRECTORIES)
        if(_libuasset_blake3_includes)
            target_include_directories(${target} SYSTEM PRIVATE
                ${_libuasset_blake3_includes})
        endif()
    elseif(NOT "${LIBUASSET_BLAKE3_SYSTEM_TARGET}" STREQUAL "")
        target_link_libraries(${target} PRIVATE ${LIBUASSET_BLAKE3_SYSTEM_TARGET})
    endif()
    if(DEFINED LIBUASSET_SIMDUTF_INCLUDE_DIR AND
       NOT "${LIBUASSET_SIMDUTF_INCLUDE_DIR}" STREQUAL "")
        target_include_directories(${target} SYSTEM PRIVATE
            "${LIBUASSET_SIMDUTF_INCLUDE_DIR}")
    endif()
    if(DEFINED LIBUASSET_CITYHASH_INCLUDE_DIR AND
       NOT "${LIBUASSET_CITYHASH_INCLUDE_DIR}" STREQUAL "")
        target_include_directories(${target} SYSTEM PRIVATE
            "${LIBUASSET_CITYHASH_INCLUDE_DIR}")
    endif()
    if(DEFINED LIBUASSET_MD5_INCLUDE_DIR AND
       NOT "${LIBUASSET_MD5_INCLUDE_DIR}" STREQUAL "")
        target_include_directories(${target} SYSTEM PRIVATE
            "${LIBUASSET_MD5_INCLUDE_DIR}")
    endif()
endfunction()

# Compiles the common first-party library implementation once into an OBJECT
# library. Shared-compatible objects use PIC and the shared export definitions;
# on platforms whose public export macros differ between static and shared
# (Windows/Cygwin), separate static and shared object libraries are used.
function(libuasset_create_object_library target variant)
    add_library(${target} OBJECT
        ${LIBUASSET_SOURCES}
        ${LIBUASSET_INTERNAL_HEADERS}
        ${LIBUASSET_PUBLIC_HEADERS}
    )
    set_target_properties(${target} PROPERTIES
        POSITION_INDEPENDENT_CODE ON
    )
    target_compile_features(${target} PRIVATE cxx_std_23)
    target_include_directories(${target} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_BINARY_DIR}/include"
    )
    if(variant STREQUAL "shared")
        target_compile_definitions(${target} PRIVATE
            LIBUASSET_BUILD_SHARED
            LIBUASSET_EXPORTS
        )
    endif()
    libuasset_add_private_dependency_includes(${target})
    libuasset_enable_warnings(${target})
endfunction()

# Builds one final library target from a compiled object library.
function(libuasset_create_library target library_type variant object_target)
    add_library(${target} ${library_type} $<TARGET_OBJECTS:${object_target}>)
    # Keep library artefacts named libuasset.a / libuasset.so. On Windows and
    # Cygwin the shared import archive uses a distinct name so it cannot collide
    # with the static archive in the same output directory.
    set_target_properties(${target} PROPERTIES
        PREFIX ""
        OUTPUT_NAME libuasset
    )
    if(_libuasset_build_products AND variant STREQUAL "shared" AND
       (WIN32 OR CYGWIN))
        # Avoid import/static archive collisions in Windows product directories.
        set_target_properties(${target} PROPERTIES
            ARCHIVE_OUTPUT_NAME libuasset_shared
        )
    endif()
    target_compile_features(${target} PUBLIC cxx_std_23)
    target_include_directories(${target} PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/include>
        $<INSTALL_INTERFACE:include>
    )
    if(variant STREQUAL "shared")
        target_compile_definitions(${target}
            PUBLIC LIBUASSET_BUILD_SHARED
            PRIVATE LIBUASSET_EXPORTS
        )
    endif()
    libuasset_link_blake3(${target})
    libuasset_link_simdutf(${target})
    libuasset_link_cityhash(${target})
    libuasset_link_md5(${target})
endfunction()

function(libuasset_set_distributable_output target)
    set_target_properties(${target} PROPERTIES
        ARCHIVE_OUTPUT_DIRECTORY "${_libuasset_distributable_dir}"
        ARCHIVE_OUTPUT_DIRECTORY_DEBUG "${_libuasset_distributable_dir}"
        ARCHIVE_OUTPUT_DIRECTORY_RELEASE "${_libuasset_distributable_dir}"
        LIBRARY_OUTPUT_DIRECTORY "${_libuasset_distributable_dir}"
        LIBRARY_OUTPUT_DIRECTORY_DEBUG "${_libuasset_distributable_dir}"
        LIBRARY_OUTPUT_DIRECTORY_RELEASE "${_libuasset_distributable_dir}"
        RUNTIME_OUTPUT_DIRECTORY "${_libuasset_distributable_dir}"
        RUNTIME_OUTPUT_DIRECTORY_DEBUG "${_libuasset_distributable_dir}"
        RUNTIME_OUTPUT_DIRECTORY_RELEASE "${_libuasset_distributable_dir}"
    )
endfunction()

if(_libuasset_need_shared_target)
    libuasset_create_object_library(libuasset_objects_shared shared)
    set(LIBUASSET_SHARED_OBJECTS libuasset_objects_shared)
endif()
if(_libuasset_need_static_target)
    if(_libuasset_need_shared_target AND NOT (WIN32 OR CYGWIN))
        # On Unix-like targets the shared definitions are inert for the public
        # export macro, so the PIC shared objects are also valid for the archive.
        set(LIBUASSET_STATIC_OBJECTS ${LIBUASSET_SHARED_OBJECTS})
    else()
        if(_libuasset_need_shared_target)
            set(_libuasset_static_object_target libuasset_objects_static)
        else()
            set(_libuasset_static_object_target libuasset_objects)
        endif()
        libuasset_create_object_library(${_libuasset_static_object_target} static)
        set(LIBUASSET_STATIC_OBJECTS ${_libuasset_static_object_target})
    endif()
endif()

set(_libuasset_static_target_name "")
set(_libuasset_shared_target_name "")
if(_libuasset_build_products)
    # Keep BUILD_SHARED_LIBS as the selector for the canonical consumer target;
    # the other release variant receives a distinct explicit target name.
    if(BUILD_SHARED_LIBS)
        set(_libuasset_shared_target_name libuasset)
        set(_libuasset_static_target_name libuasset_static)
    else()
        set(_libuasset_static_target_name libuasset)
        set(_libuasset_shared_target_name libuasset_shared)
    endif()
elseif(BUILD_SHARED_LIBS)
    set(_libuasset_shared_target_name libuasset)
    if(_libuasset_need_static_target)
        set(_libuasset_static_target_name libuasset_static)
    endif()
else()
    set(_libuasset_static_target_name libuasset)
endif()

if(NOT _libuasset_static_target_name STREQUAL "")
    libuasset_create_library(${_libuasset_static_target_name} STATIC static
        ${LIBUASSET_STATIC_OBJECTS})
    if(NOT _libuasset_static_target_name STREQUAL "libuasset")
        add_library(libuasset::${_libuasset_static_target_name} ALIAS
            ${_libuasset_static_target_name})
    endif()
endif()
if(NOT _libuasset_shared_target_name STREQUAL "")
    libuasset_create_library(${_libuasset_shared_target_name} SHARED shared
        ${LIBUASSET_SHARED_OBJECTS})
    if(NOT _libuasset_shared_target_name STREQUAL "libuasset")
        add_library(libuasset::${_libuasset_shared_target_name} ALIAS
            ${_libuasset_shared_target_name})
    endif()
endif()
add_library(libuasset::libuasset ALIAS libuasset)

if(_libuasset_build_products)
    libuasset_set_distributable_output(${_libuasset_static_target_name})
    libuasset_set_distributable_output(${_libuasset_shared_target_name})
endif()

# Select the variant used by the consolidated test executable. The suite calls
# internal C++ symbols that are not DLL exports on Windows/Cygwin, so those
# platforms always use the static target. Unix-like shared/product
# configurations exercise the shared library and retain the corresponding
# RUNPATH behaviour; other configurations use the static library.
if(NOT (WIN32 OR CYGWIN) AND
   (_libuasset_build_products OR BUILD_SHARED_LIBS))
    set(LIBUASSET_TEST_LIBRARY_TARGET ${_libuasset_shared_target_name})
else()
    set(LIBUASSET_TEST_LIBRARY_TARGET ${_libuasset_static_target_name})
endif()

# The CLI always links statically against libuasset.a, including in shared
# verification and final product configurations.
set(LIBUASSET_CLI_LIBRARY_TARGET ${_libuasset_static_target_name})

if(LIBUASSET_BUILD_CLI)
    file(GLOB_RECURSE LIBUASSET_CLI_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/cli/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/cli/*.c"
    )
    file(GLOB_RECURSE LIBUASSET_CLI_HEADERS CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/cli/*.h"
    )
    if(NOT LIBUASSET_CLI_SOURCES)
        message(FATAL_ERROR "No CLI sources found under tools/cli/")
    endif()
    add_executable(libuasset_cli ${LIBUASSET_CLI_SOURCES} ${LIBUASSET_CLI_HEADERS})
    target_link_libraries(libuasset_cli PRIVATE ${LIBUASSET_CLI_LIBRARY_TARGET})
    if(MINGW)
        # This CLI defines wmain on Windows to preserve Unicode arguments.
        target_link_options(libuasset_cli PRIVATE -municode)
    endif()
    set_target_properties(libuasset_cli PROPERTIES OUTPUT_NAME libuasset-cli)
    if(_libuasset_build_products)
        libuasset_set_distributable_output(libuasset_cli)
    endif()
    libuasset_enable_warnings(libuasset_cli)
endif()

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

set(_libuasset_install_targets libuasset)
if(_libuasset_build_products)
    if(NOT _libuasset_static_target_name STREQUAL "libuasset")
        list(APPEND _libuasset_install_targets ${_libuasset_static_target_name})
    endif()
    if(NOT _libuasset_shared_target_name STREQUAL "libuasset")
        list(APPEND _libuasset_install_targets ${_libuasset_shared_target_name})
    endif()
endif()
install(TARGETS ${_libuasset_install_targets}
    EXPORT libuassetTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
if(LIBUASSET_BUILD_CLI)
    install(TARGETS libuasset_cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
install(DIRECTORY include/libuasset
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    FILES_MATCHING PATTERN "*.h"
)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/include/libuasset/version.h"
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/libuasset
)

set(LIBUASSET_INSTALL_CMAKEDIR "${CMAKE_INSTALL_LIBDIR}/cmake/libuasset")
install(EXPORT libuassetTargets
    FILE libuassetTargets.cmake
    NAMESPACE libuasset::
    DESTINATION "${LIBUASSET_INSTALL_CMAKEDIR}"
)
configure_package_config_file(
    cmake/libuassetConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/libuassetConfig.cmake"
    INSTALL_DESTINATION "${LIBUASSET_INSTALL_CMAKEDIR}"
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/libuassetConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/libuassetConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/libuassetConfigVersion.cmake"
    DESTINATION "${LIBUASSET_INSTALL_CMAKEDIR}"
)
