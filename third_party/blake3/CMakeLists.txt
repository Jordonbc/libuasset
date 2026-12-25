# Official BLAKE3 C implementation integration.
#
# Preference order:
# 1. A system-installed/CMake-package BLAKE3 target (BLAKE3::blake3 or blake3).
# 2. Pinned FetchContent of the official BLAKE3 repository. Only the portable C
#    sources are compiled, as a private object library whose objects are
#    embedded into libuasset. This keeps downstream static installs free of an
#    extra link dependency and keeps all dependency configuration out of the
#    public interface.

set(LIBUASSET_BLAKE3_REPOSITORY "https://github.com/BLAKE3-team/BLAKE3.git"
    CACHE INTERNAL "Official BLAKE3 repository URL")
set(LIBUASSET_BLAKE3_TAG "df610ddc3b93841ffc59a87e3da659a15910eb46"
    CACHE INTERNAL "Pinned official BLAKE3 revision (tag 1.8.2)")

# GLOBAL keeps a package-provided BLAKE3 target visible from the root targets.
find_package(blake3 CONFIG QUIET GLOBAL)

set(_libuasset_blake3_system_target "")
if(TARGET BLAKE3::blake3)
    set(_libuasset_blake3_system_target BLAKE3::blake3)
elseif(TARGET blake3)
    set(_libuasset_blake3_system_target blake3)
endif()

if(NOT _libuasset_blake3_system_target STREQUAL "")
    set(LIBUASSET_BLAKE3_USES_SYSTEM_PACKAGE ON CACHE INTERNAL
        "Whether libuasset links to a system/package BLAKE3 target")
    set(LIBUASSET_BLAKE3_SYSTEM_TARGET "${_libuasset_blake3_system_target}" CACHE INTERNAL
        "Normalized BLAKE3 link target")
    message(STATUS "Using existing BLAKE3 package target ${_libuasset_blake3_system_target}")
else()
    set(LIBUASSET_BLAKE3_USES_SYSTEM_PACKAGE OFF CACHE INTERNAL
        "Whether libuasset links to a system/package BLAKE3 target")
    set(LIBUASSET_BLAKE3_SYSTEM_TARGET "" CACHE INTERNAL
        "Normalized BLAKE3 link target")

    include(FetchContent)
    # Point SOURCE_SUBDIR at a non-existent directory so FetchContent only
    # populates the sources and does not add the upstream CMake project. This
    # avoids upstream install rules, global options and exported targets.
    FetchContent_Declare(
        blake3_src
        GIT_REPOSITORY ${LIBUASSET_BLAKE3_REPOSITORY}
        GIT_TAG ${LIBUASSET_BLAKE3_TAG}
        GIT_SUBMODULES ""
        SOURCE_SUBDIR "no-cmake-subdirectory"
    )
    FetchContent_MakeAvailable(blake3_src)

    set(_blake3_c_dir "${blake3_src_SOURCE_DIR}/c")
    add_library(libuasset_blake3_official OBJECT
        "${_blake3_c_dir}/blake3.c"
        "${_blake3_c_dir}/blake3_dispatch.c"
        "${_blake3_c_dir}/blake3_portable.c"
    )
    target_include_directories(libuasset_blake3_official SYSTEM PUBLIC "${_blake3_c_dir}")
    target_compile_features(libuasset_blake3_official PUBLIC c_std_99)
    set_target_properties(libuasset_blake3_official PROPERTIES
        C_STANDARD 99
        C_STANDARD_REQUIRED ON
        C_EXTENSIONS OFF
        POSITION_INDEPENDENT_CODE ON
    )
    target_compile_definitions(libuasset_blake3_official PRIVATE
        BLAKE3_USE_NEON=0
        BLAKE3_NO_SSE2
        BLAKE3_NO_SSE41
        BLAKE3_NO_AVX2
        BLAKE3_NO_AVX512
    )
    set(LIBUASSET_BLAKE3_OBJECT_TARGET libuasset_blake3_official CACHE INTERNAL
        "Embedded BLAKE3 object target")
    message(STATUS "Fetching official BLAKE3 C implementation at ${LIBUASSET_BLAKE3_TAG}")
endif()

# Link the BLAKE3 implementation privately into a libuasset target. This keeps
# include directories, object files and any system link dependency off the
# public interface.
function(libuasset_link_blake3 target)
    if(DEFINED LIBUASSET_BLAKE3_OBJECT_TARGET AND TARGET ${LIBUASSET_BLAKE3_OBJECT_TARGET})
        target_sources(${target} PRIVATE $<TARGET_OBJECTS:${LIBUASSET_BLAKE3_OBJECT_TARGET}>)
        get_target_property(_blake3_includes ${LIBUASSET_BLAKE3_OBJECT_TARGET}
            INTERFACE_INCLUDE_DIRECTORIES)
        if(_blake3_includes)
            target_include_directories(${target} SYSTEM PRIVATE ${_blake3_includes})
        endif()
    elseif(NOT "${LIBUASSET_BLAKE3_SYSTEM_TARGET}" STREQUAL "")
        target_link_libraries(${target} PRIVATE ${LIBUASSET_BLAKE3_SYSTEM_TARGET})
    else()
        message(FATAL_ERROR "BLAKE3 target was not configured")
    endif()
endfunction()
