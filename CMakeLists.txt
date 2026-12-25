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

function(libuasset_enable_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/W4 /permissive->)
    else()
        target_compile_options(${target} PRIVATE
            $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra -Wpedantic>)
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

add_library(libuasset
    ${LIBUASSET_SOURCES}
    ${LIBUASSET_INTERNAL_HEADERS}
    ${LIBUASSET_PUBLIC_HEADERS}
)
add_library(libuasset::libuasset ALIAS libuasset)
# Keep archive/shared library names as libuasset.a / libuasset.so.
set_target_properties(libuasset PROPERTIES PREFIX "")
target_compile_features(libuasset PUBLIC cxx_std_23)
target_include_directories(libuasset PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
if(BUILD_SHARED_LIBS)
    target_compile_definitions(libuasset
        PUBLIC LIBUASSET_BUILD_SHARED
        PRIVATE LIBUASSET_EXPORTS
    )
endif()
libuasset_link_blake3(libuasset)
libuasset_link_simdutf(libuasset)
libuasset_link_cityhash(libuasset)
libuasset_link_md5(libuasset)
libuasset_enable_warnings(libuasset)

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
    target_link_libraries(libuasset_cli PRIVATE libuasset)
    if(MINGW)
        # This CLI defines wmain on Windows to preserve Unicode arguments.
        target_link_options(libuasset_cli PRIVATE -municode)
    endif()
    set_target_properties(libuasset_cli PROPERTIES OUTPUT_NAME libuasset-cli)
    libuasset_enable_warnings(libuasset_cli)
endif()

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

install(TARGETS libuasset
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
