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
# not drown out warnings in our own test code.
get_target_property(LIBUASSET_RAPIDCHECK_INCLUDE_DIRS rapidcheck INTERFACE_INCLUDE_DIRECTORIES)
if(LIBUASSET_RAPIDCHECK_INCLUDE_DIRS)
    set_property(TARGET rapidcheck APPEND PROPERTY
        INTERFACE_SYSTEM_INCLUDE_DIRECTORIES ${LIBUASSET_RAPIDCHECK_INCLUDE_DIRS}
    )
endif()

# --- Unit tests -------------------------------------------------------------

add_executable(libuasset_unit_tests
    unit/version_tests.cpp
)
target_link_libraries(libuasset_unit_tests PRIVATE libuasset)
target_compile_definitions(libuasset_unit_tests PRIVATE
    LIBUASSET_EXPECTED_VERSION="${PROJECT_VERSION}"
)
libuasset_enable_warnings(libuasset_unit_tests)

add_test(NAME unit.version COMMAND $<TARGET_FILE:libuasset_unit_tests>)
set_tests_properties(unit.version PROPERTIES LABELS "unit")

# --- Integration and regression tests for the CLI ---------------------------

add_test(NAME integration.cli_version COMMAND $<TARGET_FILE:libuasset_cli> --version)
set_tests_properties(integration.cli_version PROPERTIES
    LABELS "integration"
    PASS_REGULAR_EXPRESSION "libuasset [0-9]+\\.[0-9]+\\.[0-9]+"
)

add_test(NAME integration.cli_help COMMAND $<TARGET_FILE:libuasset_cli> --help)
set_tests_properties(integration.cli_help PROPERTIES
    LABELS "integration"
    PASS_REGULAR_EXPRESSION "Usage: libuasset-cli"
)

string(REPLACE "." "\\." LIBUASSET_VERSION_REGEX "${PROJECT_VERSION}")

add_test(NAME regression.cli_version_contract COMMAND $<TARGET_FILE:libuasset_cli> --version)
set_tests_properties(regression.cli_version_contract PROPERTIES
    LABELS "regression"
    PASS_REGULAR_EXPRESSION "libuasset ${LIBUASSET_VERSION_REGEX}"
)

add_test(NAME regression.cli_unknown_option_contract
    COMMAND ${CMAKE_COMMAND}
        -DCLI=$<TARGET_FILE:libuasset_cli>
        -P ${CMAKE_CURRENT_SOURCE_DIR}/regression/cli_unknown_option_check.cmake
)
set_tests_properties(regression.cli_unknown_option_contract PROPERTIES LABELS "regression")

# --- RapidCheck property tests ----------------------------------------------

add_executable(libuasset_property_roundtrip_tests
    property/roundtrip_tests.cpp
)
target_link_libraries(libuasset_property_roundtrip_tests PRIVATE rapidcheck)
target_include_directories(libuasset_property_roundtrip_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
libuasset_enable_warnings(libuasset_property_roundtrip_tests)

add_test(NAME property.synthetic_roundtrip
    COMMAND $<TARGET_FILE:libuasset_property_roundtrip_tests>
)
set_tests_properties(property.synthetic_roundtrip PROPERTIES LABELS "property")

add_executable(libuasset_property_arbitrary_input_tests
    property/arbitrary_input_tests.cpp
)
target_link_libraries(libuasset_property_arbitrary_input_tests PRIVATE rapidcheck)
target_include_directories(libuasset_property_arbitrary_input_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
libuasset_enable_warnings(libuasset_property_arbitrary_input_tests)

add_test(NAME property.synthetic_arbitrary_inputs
    COMMAND $<TARGET_FILE:libuasset_property_arbitrary_input_tests>
)
set_tests_properties(property.synthetic_arbitrary_inputs PROPERTIES LABELS "property")

add_executable(libuasset_property_mutation_tests
    property/mutation_tests.cpp
)
target_link_libraries(libuasset_property_mutation_tests PRIVATE rapidcheck)
target_include_directories(libuasset_property_mutation_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
libuasset_enable_warnings(libuasset_property_mutation_tests)

add_test(NAME property.synthetic_mutations
    COMMAND $<TARGET_FILE:libuasset_property_mutation_tests>
)
set_tests_properties(property.synthetic_mutations PROPERTIES LABELS "property")

# --- RapidCheck model-based tests -------------------------------------------

add_executable(libuasset_model_buffer_tests
    model/buffer_state_tests.cpp
)
target_link_libraries(libuasset_model_buffer_tests PRIVATE rapidcheck)
target_include_directories(libuasset_model_buffer_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
libuasset_enable_warnings(libuasset_model_buffer_tests)

add_test(NAME model.synthetic_buffer
    COMMAND $<TARGET_FILE:libuasset_model_buffer_tests>
)
set_tests_properties(model.synthetic_buffer PROPERTIES LABELS "model")

# --- Extended tests (opt-in) ------------------------------------------------

if(LIBUASSET_ENABLE_EXTENDED_TESTS)
    add_executable(libuasset_extended_property_tests
        extended/property_tests.cpp
    )
    target_link_libraries(libuasset_extended_property_tests PRIVATE rapidcheck)
    target_include_directories(libuasset_extended_property_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    libuasset_enable_warnings(libuasset_extended_property_tests)

    add_test(NAME extended.property_soak
        COMMAND $<TARGET_FILE:libuasset_extended_property_tests>
    )
    set_tests_properties(extended.property_soak PROPERTIES LABELS "extended")

    add_executable(libuasset_extended_model_tests
        extended/model_tests.cpp
    )
    target_link_libraries(libuasset_extended_model_tests PRIVATE rapidcheck)
    target_include_directories(libuasset_extended_model_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    libuasset_enable_warnings(libuasset_extended_model_tests)

    add_test(NAME extended.model_soak
        COMMAND $<TARGET_FILE:libuasset_extended_model_tests>
    )
    set_tests_properties(extended.model_soak PROPERTIES LABELS "extended")
endif()
