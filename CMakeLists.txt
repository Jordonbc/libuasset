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
