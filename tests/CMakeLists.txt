# RapidCheck is configured centrally by third_party/rapidcheck when
# BUILD_TESTING is enabled (see third_party/CMakeLists.txt).

find_package(Threads REQUIRED)

set(LIBUASSET_TEST_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/test-output")
file(MAKE_DIRECTORY "${LIBUASSET_TEST_OUTPUT_DIR}")

# --- Automatic test support library discovery -------------------------------
file(GLOB_RECURSE LIBUASSET_TEST_SUPPORT_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/support/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/support/*.c"
)
file(GLOB_RECURSE LIBUASSET_TEST_SUPPORT_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/support/*.h"
)
if(LIBUASSET_TEST_SUPPORT_SOURCES)
    # Test support is needed only by test executables, which are excluded from
    # the default build.
    add_library(libuasset_test_support STATIC EXCLUDE_FROM_ALL
        ${LIBUASSET_TEST_SUPPORT_SOURCES}
        ${LIBUASSET_TEST_SUPPORT_HEADERS}
    )
    target_include_directories(libuasset_test_support PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/src
    )
    libuasset_enable_warnings(libuasset_test_support)
else()
    add_library(libuasset_test_support INTERFACE)
    target_include_directories(libuasset_test_support INTERFACE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/src
    )
    if(LIBUASSET_TEST_SUPPORT_HEADERS)
        target_sources(libuasset_test_support PRIVATE ${LIBUASSET_TEST_SUPPORT_HEADERS})
    endif()
endif()

# --- Automatic test executable discovery and registration -------------------
# Aggregate target for test executables and the dependencies they require.
# Test executables are excluded from the default build so that a plain build
# produces only the library and CLI; build-tests builds every test target.
add_custom_target(build-tests)

# Convention:
#   tests/<label>/<test_name>_tests.cpp   (or .c, nested directories allowed)
# produces:
#   executable libuasset_<label>[_<subdir>]_<test_name>_tests
#   CTest test <label>.[<subdir>.]<test_name> labelled <label>
# Directories tests/c, tests/cpp and tests/integration register under the
# integration label. Property/model/extended tests link RapidCheck and must
# contain one rc::check property. Every test executable receives one argument:
# a unique output path under tests build test-output/.
function(libuasset_discover_test_directory directory label link_rapidcheck)
    if(NOT IS_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/${directory}")
        return()
    endif()
    file(GLOB_RECURSE discovered_sources CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/${directory}/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/${directory}/*.c"
    )
    get_filename_component(directory_name "${directory}" NAME)
    set(effective_label "${label}")
    if(directory_name STREQUAL "c" OR directory_name STREQUAL "cpp" OR
       directory_name STREQUAL "integration")
        set(effective_label "integration")
    endif()
    foreach(source_file IN LISTS discovered_sources)
        file(RELATIVE_PATH source_relative
            "${CMAKE_CURRENT_SOURCE_DIR}/${directory}" "${source_file}")
        get_filename_component(relative_dir "${source_relative}" DIRECTORY)
        get_filename_component(file_name "${source_relative}" NAME_WE)
        get_filename_component(source_ext "${source_file}" EXT)

        set(target_prefix "libuasset_${effective_label}")
        set(test_prefix "${effective_label}")
        if(directory_name STREQUAL "c" OR directory_name STREQUAL "cpp")
            string(APPEND target_prefix "_${directory_name}")
            string(APPEND test_prefix ".${directory_name}")
        endif()
        if(NOT relative_dir STREQUAL "")
            string(REPLACE "/" "_" flat_dir "${relative_dir}")
            string(REPLACE "/" "." dotted_dir "${relative_dir}")
            string(APPEND target_prefix "_${flat_dir}")
            string(APPEND test_prefix ".${dotted_dir}")
        endif()
        set(target_name "${target_prefix}_${file_name}")
        set(test_stem "${file_name}")
        if(test_stem MATCHES "_tests$")
            string(REGEX REPLACE "_tests$" "" test_stem "${test_stem}")
        elseif(test_stem MATCHES "_test$")
            string(REGEX REPLACE "_test$" "" test_stem "${test_stem}")
        endif()
        set(test_name "${test_prefix}.${test_stem}")
        if(TARGET ${target_name})
            message(FATAL_ERROR
                "Duplicate test target name ${target_name} from ${source_file}")
        endif()

        add_executable(${target_name} EXCLUDE_FROM_ALL "${source_file}")
        add_dependencies(build-tests ${target_name})
        target_include_directories(${target_name} PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
            ${CMAKE_SOURCE_DIR}/src
        )
        target_link_libraries(${target_name} PRIVATE libuasset libuasset_test_support Threads::Threads)
        if(link_rapidcheck)
            target_link_libraries(${target_name} PRIVATE rapidcheck)
        endif()
        if(source_ext STREQUAL ".c")
            set_target_properties(${target_name} PROPERTIES LINKER_LANGUAGE CXX)
        endif()
        target_compile_definitions(${target_name} PRIVATE
            LIBUASSET_EXPECTED_VERSION="${PROJECT_VERSION}"
        )
        if(file_name STREQUAL "public_export_allocation_coverage_tests")
            target_compile_definitions(${target_name} PRIVATE
                LIBUASSET_PUBLIC_HEADER_DIR="${CMAKE_SOURCE_DIR}/include/libuasset"
            )
        endif()
        libuasset_enable_warnings(${target_name})

        set(output_path "${LIBUASSET_TEST_OUTPUT_DIR}/${test_name}.out")
        add_test(NAME ${test_name} COMMAND $<TARGET_FILE:${target_name}> "${output_path}")
        set_tests_properties(${test_name} PROPERTIES LABELS "${effective_label}")
        if(TARGET libuasset_cli)
            set_tests_properties(${test_name} PROPERTIES ENVIRONMENT
                "LIBUASSET_CLI_PATH=$<TARGET_FILE:libuasset_cli>;LIBUASSET_TEST_OUTPUT_DIR=${LIBUASSET_TEST_OUTPUT_DIR}")
        else()
            set_tests_properties(${test_name} PROPERTIES ENVIRONMENT
                "LIBUASSET_TEST_OUTPUT_DIR=${LIBUASSET_TEST_OUTPUT_DIR}")
        endif()
        if(file_name STREQUAL "golden_packages_tests")
            set_tests_properties(${test_name} PROPERTIES FIXTURES_SETUP golden_package_fixture)
        elseif(file_name STREQUAL "thumbnail_payload_tests")
            set_tests_properties(${test_name} PROPERTIES
                FIXTURES_REQUIRED golden_package_fixture
                ENVIRONMENT_MODIFICATION
                    "LIBUASSET_THUMBNAIL_FIXTURE=set:${LIBUASSET_TEST_OUTPUT_DIR}/unit.golden_packages.out/metadata_rich.uasset")
        endif()
    endforeach()
endfunction()

libuasset_discover_test_directory("unit" "unit" FALSE)
libuasset_discover_test_directory("property" "property" TRUE)
libuasset_discover_test_directory("model" "model" TRUE)
libuasset_discover_test_directory("c" "integration" FALSE)
libuasset_discover_test_directory("cpp" "integration" FALSE)
libuasset_discover_test_directory("integration" "integration" FALSE)
if(LIBUASSET_ENABLE_EXTENDED_TESTS)
    libuasset_discover_test_directory("extended" "extended" TRUE)
endif()

# --- Automatic regression/integration CMake script discovery ----------------
# Convention: tests/regression/*.cmake and tests/integration/*.cmake scripts
# receive -DCLI, -DBINARY_DIR, -DINPUT_PACKAGE, -DPACKAGE_INPUT and
# -DOUTPUT_PACKAGE. CLI-dependent scripts are registered only when the CLI is
# built.
if(TARGET libuasset_cli)
    add_dependencies(build-tests libuasset_cli)
    file(GLOB_RECURSE LIBUASSET_REGRESSION_SCRIPTS CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/regression/*.cmake"
        "${CMAKE_CURRENT_SOURCE_DIR}/integration/*.cmake"
    )
    foreach(script_file IN LISTS LIBUASSET_REGRESSION_SCRIPTS)
        file(RELATIVE_PATH script_relative
            "${CMAKE_CURRENT_SOURCE_DIR}" "${script_file}")
        get_filename_component(script_dir "${script_relative}" DIRECTORY)
        get_filename_component(script_stem "${script_relative}" NAME_WE)
        set(script_label "regression")
        set(script_prefix "regression")
        if(script_dir MATCHES "^integration")
            set(script_label "integration")
            set(script_prefix "integration")
            if(NOT script_dir STREQUAL "integration")
                string(REPLACE "/" "." dotted_dir "${script_dir}")
                string(APPEND script_prefix ".${dotted_dir}")
            endif()
        endif()
        set(script_test_name "${script_prefix}.${script_stem}")
        add_test(NAME ${script_test_name}
            COMMAND ${CMAKE_COMMAND}
                -DCLI=$<TARGET_FILE:libuasset_cli>
                -DBINARY_DIR=${LIBUASSET_TEST_OUTPUT_DIR}
                -DINPUT_PACKAGE=${LIBUASSET_TEST_OUTPUT_DIR}/unit.golden_packages.out/f1.uasset
                -DPACKAGE_INPUT=${LIBUASSET_TEST_OUTPUT_DIR}/unit.golden_packages.out/f1.uasset
                -DOUTPUT_PACKAGE=${LIBUASSET_TEST_OUTPUT_DIR}/${script_test_name}.uasset
                -P "${script_file}"
        )
        set_tests_properties(${script_test_name} PROPERTIES LABELS "${script_label}")
        if(TEST unit.golden_packages)
            set_tests_properties(${script_test_name} PROPERTIES
                FIXTURES_REQUIRED golden_package_fixture)
        endif()
    endforeach()
endif()
