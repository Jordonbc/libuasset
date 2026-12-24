# Lightweight portable MD5 implementation integration (mackron/md5).
#
# MD5 is required for Unreal Engine format compatibility, not cryptographic
# security. This pinned, allocation-free, C89-compatible implementation is
# compiled as a private object library whose objects are embedded into
# libuasset. Include directories and the library remain private to libuasset.

set(LIBUASSET_MD5_REPOSITORY "https://github.com/mackron/md5.git"
    CACHE INTERNAL "Pinned MD5 repository URL")
set(LIBUASSET_MD5_TAG "ad235f907f1c3e6d29e98c6051778432e4da9b2d"
    CACHE INTERNAL "Pinned MD5 revision (mackron/md5)")

include(FetchContent)
# Point SOURCE_SUBDIR at a non-existent directory so FetchContent only
# populates the sources and does not add any upstream CMake project.
FetchContent_Declare(
    md5_src
    GIT_REPOSITORY ${LIBUASSET_MD5_REPOSITORY}
    GIT_TAG ${LIBUASSET_MD5_TAG}
    GIT_SUBMODULES ""
    SOURCE_SUBDIR "no-cmake-subdirectory"
)
FetchContent_MakeAvailable(md5_src)

add_library(libuasset_md5_official OBJECT
    "${md5_src_SOURCE_DIR}/md5.c"
)
target_include_directories(libuasset_md5_official SYSTEM PRIVATE "${md5_src_SOURCE_DIR}")
set_target_properties(libuasset_md5_official PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF
    POSITION_INDEPENDENT_CODE ON
)
set(LIBUASSET_MD5_INCLUDE_DIR "${md5_src_SOURCE_DIR}" CACHE INTERNAL
    "Private MD5 include directory")
set(LIBUASSET_MD5_OBJECT_TARGET libuasset_md5_official CACHE INTERNAL
    "Embedded MD5 object target")
message(STATUS "Fetching pinned MD5 implementation at ${LIBUASSET_MD5_TAG}")

function(libuasset_link_md5 target)
    target_sources(${target} PRIVATE $<TARGET_OBJECTS:${LIBUASSET_MD5_OBJECT_TARGET}>)
    target_include_directories(${target} SYSTEM PRIVATE "${LIBUASSET_MD5_INCLUDE_DIR}")
endfunction()
