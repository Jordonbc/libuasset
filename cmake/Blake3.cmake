# BLAKE3 dependency integration (official C implementation).
#
# Preference order:
# 1. An existing blake3 CMake package (BLAKE3::blake3 or blake3 target).
# 2. Pinned FetchContent of the official BLAKE3 repository, compiling only the
#    portable C sources privately into libuasset as an object library. Keeping
#    the objects inside libuasset means static consumers do not need a separate
#    BLAKE3 link dependency.
#
# The pinned revision is BLAKE3 tag 1.8.2 (commit below).

set(LIBUASSET_BLAKE3_TAG "df610ddc3b93841ffc59a87e3da659a15910eb46")
set(LIBUASSET_BLAKE3_REPOSITORY "https://github.com/BLAKE3-team/BLAKE3.git")

function(libuasset_configure_blake3 target)
    find_package(blake3 CONFIG QUIET)
    if(TARGET BLAKE3::blake3)
        target_link_libraries(${target} PRIVATE BLAKE3::blake3)
        set(LIBUASSET_BLAKE3_USES_SYSTEM_PACKAGE TRUE PARENT_SCOPE)
        message(STATUS "Using existing BLAKE3 package (BLAKE3::blake3)")
        return()
    endif()
    if(TARGET blake3)
        target_link_libraries(${target} PRIVATE blake3)
        set(LIBUASSET_BLAKE3_USES_SYSTEM_PACKAGE TRUE PARENT_SCOPE)
        message(STATUS "Using existing BLAKE3 package (blake3 target)")
        return()
    endif()

    include(FetchContent)
    # SOURCE_SUBDIR points at a non-existent directory so FetchContent only
    # populates the sources and does not add the upstream CMake project. This
    # keeps dependency build options, install rules and targets private.
    FetchContent_Declare(
        blake3_src
        GIT_REPOSITORY ${LIBUASSET_BLAKE3_REPOSITORY}
        GIT_TAG ${LIBUASSET_BLAKE3_TAG}
        GIT_SUBMODULES ""
        SOURCE_SUBDIR "no-cmake-subdirectory"
    )
    FetchContent_MakeAvailable(blake3_src)

    set(blake3_dir "${blake3_src_SOURCE_DIR}/c")
    add_library(libuasset_blake3 OBJECT
        "${blake3_dir}/blake3.c"
        "${blake3_dir}/blake3_dispatch.c"
        "${blake3_dir}/blake3_portable.c"
    )
    target_include_directories(libuasset_blake3 PUBLIC "${blake3_dir}")
    target_compile_features(libuasset_blake3 PUBLIC c_std_99)
    set_target_properties(libuasset_blake3 PROPERTIES
        C_STANDARD 99
        C_STANDARD_REQUIRED ON
        C_EXTENSIONS OFF
        POSITION_INDEPENDENT_CODE ON
    )
    target_compile_definitions(libuasset_blake3 PRIVATE
        BLAKE3_USE_NEON=0
        BLAKE3_NO_SSE2
        BLAKE3_NO_SSE41
        BLAKE3_NO_AVX2
        BLAKE3_NO_AVX512
    )
    target_sources(${target} PRIVATE $<TARGET_OBJECTS:libuasset_blake3>)
    target_include_directories(${target} PRIVATE "${blake3_dir}")
    set(LIBUASSET_BLAKE3_USES_SYSTEM_PACKAGE FALSE PARENT_SCOPE)
    message(STATUS "Fetching official BLAKE3 C implementation at ${LIBUASSET_BLAKE3_TAG}")
endfunction()
