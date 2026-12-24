# Official Google CityHash implementation integration.
#
# CityHash output changed between upstream releases (e.g. v1.0.3 vs v1.1), and
# Unreal Engine uses the v1.1 algorithm. A system CityHash package cannot be
# assumed compatible, so this dependency is always fetched at the verified
# immutable upstream commit (master after v1.1, which only contains warning
# and portability/build fixes to the v1.1 algorithm). Only src/city.cc is
# compiled as a private object library whose objects are embedded into
# libuasset. Include directories and the library remain private to libuasset.

set(LIBUASSET_CITYHASH_REPOSITORY "https://github.com/google/cityhash.git"
    CACHE INTERNAL "Official Google CityHash repository URL")
set(LIBUASSET_CITYHASH_TAG "f5dc54147fcce12cefd16548c8e760d68ac04226"
    CACHE INTERNAL "Pinned official CityHash revision (v1.1-compatible algorithm)")

include(FetchContent)
# Point SOURCE_SUBDIR at a non-existent directory so FetchContent only
# populates the sources and does not add the upstream autotools project.
FetchContent_Declare(
    cityhash_src
    GIT_REPOSITORY ${LIBUASSET_CITYHASH_REPOSITORY}
    GIT_TAG ${LIBUASSET_CITYHASH_TAG}
    GIT_SUBMODULES ""
    SOURCE_SUBDIR "no-cmake-subdirectory"
)
FetchContent_MakeAvailable(cityhash_src)

# city.cc includes "config.h". Generate the minimal upstream configuration in
# the build directory instead of running autotools or vendoring files.
set(_cityhash_config_dir "${CMAKE_CURRENT_BINARY_DIR}/cityhash-config")
file(MAKE_DIRECTORY "${_cityhash_config_dir}")
if(MSVC)
    set(_cityhash_builtin_expect 0)
else()
    set(_cityhash_builtin_expect 1)
endif()
set(_cityhash_big_endian_define "")
if(CMAKE_CXX_BYTE_ORDER STREQUAL "BIG_ENDIAN")
    set(_cityhash_big_endian_define "#define WORDS_BIGENDIAN 1\n")
endif()
string(CONCAT _cityhash_config_content
    "/* Generated minimal configuration for the pinned CityHash source. */\n"
    "#define HAVE_BUILTIN_EXPECT ${_cityhash_builtin_expect}\n"
    "${_cityhash_big_endian_define}")
# Only rewrite config.h when its content changes so unchanged reconfigures do
# not bump its timestamp and force dependent object recompilation.
set(_cityhash_existing_config "")
if(EXISTS "${_cityhash_config_dir}/config.h")
    file(READ "${_cityhash_config_dir}/config.h" _cityhash_existing_config)
endif()
if(NOT "${_cityhash_existing_config}" STREQUAL "${_cityhash_config_content}")
    file(WRITE "${_cityhash_config_dir}/config.h" "${_cityhash_config_content}")
endif()

add_library(libuasset_cityhash_official OBJECT
    "${cityhash_src_SOURCE_DIR}/src/city.cc"
)
target_include_directories(libuasset_cityhash_official SYSTEM PRIVATE
    "${cityhash_src_SOURCE_DIR}/src"
)
target_include_directories(libuasset_cityhash_official PRIVATE "${_cityhash_config_dir}")
set_target_properties(libuasset_cityhash_official PROPERTIES
    POSITION_INDEPENDENT_CODE ON
)
set(LIBUASSET_CITYHASH_INCLUDE_DIR "${cityhash_src_SOURCE_DIR}/src" CACHE INTERNAL
    "Private CityHash include directory")
set(LIBUASSET_CITYHASH_OBJECT_TARGET libuasset_cityhash_official CACHE INTERNAL
    "Embedded CityHash object target")
message(STATUS "Fetching official Google CityHash implementation at ${LIBUASSET_CITYHASH_TAG}")

function(libuasset_link_cityhash target)
    target_sources(${target} PRIVATE $<TARGET_OBJECTS:${LIBUASSET_CITYHASH_OBJECT_TARGET}>)
    target_include_directories(${target} SYSTEM PRIVATE "${LIBUASSET_CITYHASH_INCLUDE_DIR}")
endfunction()
