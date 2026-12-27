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

# Representative pure-C11 consumer; the remaining examples are C++23.
add_executable(validate_package validate_package.c)
target_link_libraries(validate_package PRIVATE libuasset::libuasset)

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
endforeach()
