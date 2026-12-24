# Official simdutf implementation integration.
#
# simdutf is pinned to an immutable upstream commit (v9.6.0) so Base64
# decoding/encoding uses the audited SIMD implementation without relying on
# floating system package revisions. The upstream CMake project is not added:
# only src/simdutf.cpp is compiled as a private object library whose objects
# are embedded into libuasset. Include directories and the library remain
# private to libuasset and are not part of the public C ABI.

set(LIBUASSET_SIMDUTF_REPOSITORY "https://github.com/simdutf/simdutf.git"
    CACHE INTERNAL "Official simdutf repository URL")
set(LIBUASSET_SIMDUTF_TAG "63c6779587cefaf043442fb248c594b71557336c"
    CACHE INTERNAL "Pinned official simdutf revision (tag v9.6.0)")

include(FetchContent)
# Point SOURCE_SUBDIR at a non-existent directory so FetchContent only
# populates the sources and does not add the upstream CMake project. This
# avoids upstream install rules, options, warnings and target exports.
FetchContent_Declare(
    simdutf_src
    GIT_REPOSITORY ${LIBUASSET_SIMDUTF_REPOSITORY}
    GIT_TAG ${LIBUASSET_SIMDUTF_TAG}
    GIT_SUBMODULES ""
    SOURCE_SUBDIR "no-cmake-subdirectory"
)
FetchContent_MakeAvailable(simdutf_src)

set(_simdutf_include_dir "${simdutf_src_SOURCE_DIR}/include")
set(_simdutf_private_include_dir "${simdutf_src_SOURCE_DIR}/src")

add_library(libuasset_simdutf_official OBJECT
    "${simdutf_src_SOURCE_DIR}/src/simdutf.cpp"
)
target_include_directories(libuasset_simdutf_official SYSTEM PRIVATE
    "${_simdutf_include_dir}"
    "${_simdutf_private_include_dir}"
)
set_target_properties(libuasset_simdutf_official PROPERTIES
    POSITION_INDEPENDENT_CODE ON
)
set(LIBUASSET_SIMDUTF_INCLUDE_DIR "${_simdutf_include_dir}" CACHE INTERNAL
    "Private simdutf public include directory")
set(LIBUASSET_SIMDUTF_OBJECT_TARGET libuasset_simdutf_official CACHE INTERNAL
    "Embedded simdutf object target")
message(STATUS "Fetching official simdutf implementation at ${LIBUASSET_SIMDUTF_TAG}")

function(libuasset_link_simdutf target)
    target_sources(${target} PRIVATE $<TARGET_OBJECTS:${LIBUASSET_SIMDUTF_OBJECT_TARGET}>)
    target_include_directories(${target} SYSTEM PRIVATE "${LIBUASSET_SIMDUTF_INCLUDE_DIR}")
endfunction()
