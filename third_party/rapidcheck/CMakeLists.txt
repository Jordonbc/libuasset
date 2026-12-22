# RapidCheck integration (testing-only dependency).
#
# RapidCheck is acquired only when BUILD_TESTING is enabled. It is used in
# standalone mode by the test targets; production targets never link it.

if(NOT BUILD_TESTING)
    return()
endif()

include(FetchContent)

if(NOT TARGET rapidcheck)
    find_package(rapidcheck CONFIG QUIET)
endif()

if(TARGET rapidcheck)
    message(STATUS "Using existing RapidCheck installation")
else()
    set(RC_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
    set(RC_ENABLE_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(RC_ENABLE_CATCH OFF CACHE BOOL "" FORCE)
    set(RC_ENABLE_DOCTEST OFF CACHE BOOL "" FORCE)
    set(RC_ENABLE_GMOCK OFF CACHE BOOL "" FORCE)
    set(RC_ENABLE_GTEST OFF CACHE BOOL "" FORCE)
    set(RC_ENABLE_BOOST OFF CACHE BOOL "" FORCE)
    set(RC_ENABLE_BOOST_TEST OFF CACHE BOOL "" FORCE)

    FetchContent_Declare(
        rapidcheck
        GIT_REPOSITORY https://github.com/emil-e/rapidcheck.git
        GIT_TAG 2c3c4365aca21ef4e612768fdc95b1ce8b39a651
        GIT_PROGRESS TRUE
    )
    FetchContent_MakeAvailable(rapidcheck)
    message(STATUS "Using RapidCheck fetched at commit 2c3c4365aca21ef4e612768fdc95b1ce8b39a651")
endif()

# Treat RapidCheck headers as system headers so warnings in the dependency do
# not drown out warnings in our own test code. This modifies only the
# dependency target; no global include directories are added.
if(TARGET rapidcheck)
    get_target_property(_rapidcheck_include_dirs rapidcheck INTERFACE_INCLUDE_DIRECTORIES)
    if(_rapidcheck_include_dirs)
        set_property(TARGET rapidcheck APPEND PROPERTY
            INTERFACE_SYSTEM_INCLUDE_DIRECTORIES ${_rapidcheck_include_dirs}
        )
    endif()
endif()
