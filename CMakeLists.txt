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

option(LIBUASSET_ENABLE_SANITIZERS "Enable address and undefined-behavior sanitizers where supported" OFF)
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

if(LIBUASSET_ENABLE_SANITIZERS)
    if(MSVC)
        add_compile_options(/fsanitize=address)
        add_link_options(/fsanitize=address)
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT WIN32)
        add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
        add_link_options(-fsanitize=address,undefined)
    else()
        message(WARNING "Sanitizers are not supported for ${CMAKE_CXX_COMPILER_ID} on this platform; ignoring LIBUASSET_ENABLE_SANITIZERS")
    endif()
endif()

# Centralised third-party dependencies (production always; testing only when
# BUILD_TESTING is enabled).
add_subdirectory(third_party)

file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/include/libuasset")
configure_file(cmake/version.h.in "${CMAKE_CURRENT_BINARY_DIR}/include/libuasset/version.h" @ONLY)

set(LIBUASSET_SOURCES
    src/blake3.cpp
    src/binary_io.cpp
    src/binary_types.cpp
    src/c_api.cpp
    src/error.cpp
    src/package.cpp
    src/package_sections.cpp
    src/package_sections_layout.cpp
    src/package_sections_registry.cpp
    src/package_references.cpp
    src/package_table_util.cpp
    src/section_parse_util.cpp
    src/package_summary.cpp
    src/package_summary_validate.cpp
    src/package_summary_write.cpp
    src/package_tables.cpp
    src/package_writer.cpp
    src/properties.cpp
    src/version.cpp
    src/versioning.cpp
)

add_library(libuasset ${LIBUASSET_SOURCES})
add_library(libuasset::libuasset ALIAS libuasset)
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
libuasset_enable_warnings(libuasset)

if(LIBUASSET_BUILD_CLI)
    add_executable(libuasset_cli
        tools/cli/main.cpp
    )
    target_link_libraries(libuasset_cli PRIVATE libuasset)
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
