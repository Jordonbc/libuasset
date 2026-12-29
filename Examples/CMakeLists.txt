# Standalone consumer project for the standalone libuasset examples.
# Configure against an installed prefix, e.g.:
#   cmake -S Examples -B build/examples/build \
#     -DCMAKE_PREFIX_PATH=<install-prefix>
cmake_minimum_required(VERSION 3.25)
project(libuasset_examples LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(libuasset CONFIG REQUIRED)

function(libuasset_examples_enable_warnings target)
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

# Representative pure-C11 consumer; the remaining examples are C++23.
add_executable(validate_package validate_package.c)
target_link_libraries(validate_package PRIVATE libuasset::libuasset)
libuasset_examples_enable_warnings(validate_package)

foreach(_example IN ITEMS
        open_metadata
        inspect_references
        inspect_properties
        edit_property
        create_package
        inspect_blueprint_graph
        inspect_world)
    add_executable(${_example} "${_example}.cpp")
    target_link_libraries(${_example} PRIVATE libuasset::libuasset)
    libuasset_examples_enable_warnings(${_example})
endforeach()
