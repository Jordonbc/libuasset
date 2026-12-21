cmake_minimum_required(VERSION 3.25)

project(libuasset
    VERSION 0.1.0
    DESCRIPTION "C++23 library for working with Unreal Engine assets"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(CTest)

option(LIBUASSET_ENABLE_SANITIZERS "Enable address and undefined-behavior sanitizers where supported" OFF)
option(LIBUASSET_ENABLE_EXTENDED_TESTS "Register extended anomaly tests with CTest" OFF)

function(libuasset_enable_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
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

file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/include/libuasset")
configure_file(cmake/version.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/include/libuasset/version.hpp" @ONLY)

add_library(libuasset STATIC
    src/version.cpp
)
add_library(libuasset::libuasset ALIAS libuasset)
target_compile_features(libuasset PUBLIC cxx_std_23)
target_include_directories(libuasset PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
libuasset_enable_warnings(libuasset)

add_executable(libuasset_cli
    tools/cli/main.cpp
)
target_link_libraries(libuasset_cli PRIVATE libuasset)
set_target_properties(libuasset_cli PROPERTIES OUTPUT_NAME libuasset-cli)
libuasset_enable_warnings(libuasset_cli)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
