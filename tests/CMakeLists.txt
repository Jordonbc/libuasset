# RapidCheck is configured centrally by third_party/rapidcheck when
# BUILD_TESTING is enabled (see third_party/CMakeLists.txt).

find_package(Threads REQUIRED)

set(LIBUASSET_TEST_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/test-output")
file(MAKE_DIRECTORY "${LIBUASSET_TEST_OUTPUT_DIR}")

# --- Automatic test support discovery ---------------------------------------
file(GLOB_RECURSE LIBUASSET_TEST_SUPPORT_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/support/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/support/*.c"
)
file(GLOB_RECURSE LIBUASSET_TEST_SUPPORT_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/support/*.h"
)
list(SORT LIBUASSET_TEST_SUPPORT_SOURCES)
list(SORT LIBUASSET_TEST_SUPPORT_HEADERS)

# Escapes one value for use inside a generated C++ string literal.
function(libuasset_escape_c_string output_variable input_value)
    string(REPLACE "\\" "\\\\" escaped "${input_value}")
    string(REPLACE "\"" "\\\"" escaped "${escaped}")
    set(${output_variable} "${escaped}" PARENT_SCOPE)
endfunction()

# Appends one raw line to the generated registry content in the caller scope.
macro(libuasset_registry_line line)
    string(APPEND _registry_content "${line}\n")
endmacro()

# Parallel metadata arrays form the single authoritative test inventory used
# for both CTest registrations and the generated dispatcher registry.
set(LIBUASSET_TEST_NAMES "")
set(LIBUASSET_TEST_LABELS "")
set(LIBUASSET_TEST_KINDS "")
set(LIBUASSET_TEST_IDENTIFIERS "")
set(LIBUASSET_TEST_SYMBOLS "")
set(LIBUASSET_TEST_SOURCE_PATHS "")
set(LIBUASSET_TEST_HAS_ARGC "")
set(LIBUASSET_TEST_SCRIPT_PATHS "")
set(LIBUASSET_TEST_FIXTURE_SETUP "")
set(LIBUASSET_TEST_FIXTURE_REQUIRED "")
set(LIBUASSET_TEST_ENVIRONMENT_NAMES "")
set(LIBUASSET_TEST_ENVIRONMENT_PATHS "")
set(LIBUASSET_TEST_TRANSLATION_UNITS "")

# Convention:
#   tests/<label>/<test_name>_tests.cpp   (or .c, nested directories allowed)
# produces CTest test <label>[.<subdir>.]<test_name> labelled <label>.
# Directories tests/c, tests/cpp and tests/integration register under the
# integration label; c/cpp add .c/.cpp to the test name. Every test receives
# one argument: a unique output path under tests build test-output/.
set(_test_directories unit property model c cpp integration)
if(LIBUASSET_ENABLE_EXTENDED_TESTS)
    list(APPEND _test_directories extended)
endif()

foreach(_directory IN LISTS _test_directories)
    if(NOT IS_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/${_directory}")
        continue()
    endif()
    file(GLOB_RECURSE _discovered_sources CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/${_directory}/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/${_directory}/*.c"
    )
    list(SORT _discovered_sources)
    get_filename_component(_directory_name "${_directory}" NAME)
    set(_effective_label "${_directory}")
    if(_directory_name STREQUAL "c" OR _directory_name STREQUAL "cpp" OR
       _directory_name STREQUAL "integration")
        set(_effective_label "integration")
    endif()

    foreach(_source_file IN LISTS _discovered_sources)
        set_property(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" APPEND PROPERTY
            CMAKE_CONFIGURE_DEPENDS "${_source_file}")
        file(RELATIVE_PATH _source_relative
            "${CMAKE_CURRENT_SOURCE_DIR}/${_directory}" "${_source_file}")
        get_filename_component(_relative_dir "${_source_relative}" DIRECTORY)
        get_filename_component(_file_name "${_source_relative}" NAME_WE)
        get_filename_component(_source_ext "${_source_file}" EXT)

        set(_test_prefix "${_effective_label}")
        if(_directory_name STREQUAL "c" OR _directory_name STREQUAL "cpp")
            string(APPEND _test_prefix ".${_directory_name}")
        endif()
        if(NOT _relative_dir STREQUAL "")
            string(REPLACE "/" "." _dotted_dir "${_relative_dir}")
            string(APPEND _test_prefix ".${_dotted_dir}")
        endif()
        set(_test_stem "${_file_name}")
        if(_test_stem MATCHES "_tests$")
            string(REGEX REPLACE "_tests$" "" _test_stem "${_test_stem}")
        elseif(_test_stem MATCHES "_test$")
            string(REGEX REPLACE "_test$" "" _test_stem "${_test_stem}")
        endif()
        set(_test_name "${_test_prefix}.${_test_stem}")

        list(FIND LIBUASSET_TEST_NAMES "${_test_name}" _duplicate_name)
        if(NOT _duplicate_name EQUAL -1)
            message(FATAL_ERROR "Duplicate test name ${_test_name} from ${_source_file}")
        endif()

        string(REGEX REPLACE "[^A-Za-z0-9]" "_" _identifier "${_test_name}")
        set(_entry_symbol "libuasset_test_entry_${_identifier}")
        list(FIND LIBUASSET_TEST_SYMBOLS "${_entry_symbol}" _duplicate_symbol)
        if(NOT _duplicate_symbol EQUAL -1)
            message(FATAL_ERROR
                "Duplicate test entry identifier ${_entry_symbol} from ${_source_file}")
        endif()

        file(READ "${_source_file}" _source_content)
        set(_main_matches "")
        string(REGEX REPLACE "/\\*[^*]*\\*+([^/*][^*]*\\*+)*/" ""
            _source_without_block_comments "${_source_content}")
        string(REGEX REPLACE "//[^\n]*" "" _source_without_comments
            "${_source_without_block_comments}")
        string(REGEX MATCHALL "int[ \t\r\n]+main[ \t\r\n]*\\([^)]*\\)"
            _main_matches "${_source_without_comments}")
        list(LENGTH _main_matches _main_match_count)
        if(_main_match_count EQUAL 0)
            message(FATAL_ERROR "No test main signature found in ${_source_file}")
        endif()
        if(_main_match_count GREATER 1)
            message(FATAL_ERROR
                "Ambiguous test main signatures in ${_source_file}: ${_main_match_count} matches")
        endif()
        set(_main_parameters "${_main_matches}")
        string(REGEX REPLACE "^.*\\(([^)]*)\\)$" "\\1" _main_parameters "${_main_parameters}")
        string(STRIP "${_main_parameters}" _main_parameters)
        if(_main_parameters STREQUAL "" OR _main_parameters STREQUAL "void")
            set(_has_argc FALSE)
        else()
            string(REPLACE " " "" _compact_parameters "${_main_parameters}")
            string(REPLACE "\t" "" _compact_parameters "${_compact_parameters}")
            string(REPLACE "\r" "" _compact_parameters "${_compact_parameters}")
            string(REPLACE "\n" "" _compact_parameters "${_compact_parameters}")
            set(_has_argc FALSE)
            if(_compact_parameters MATCHES
               "^int[A-Za-z_][A-Za-z0-9_]*,char\\*\\*[A-Za-z_][A-Za-z0-9_]*$")
                set(_has_argc TRUE)
            elseif(_compact_parameters MATCHES
                   "^int[A-Za-z_][A-Za-z0-9_]*,char\\*[A-Za-z_][A-Za-z0-9_]*\\[\\]$")
                set(_has_argc TRUE)
            else()
                message(FATAL_ERROR
                    "Unsupported test main signature in ${_source_file}: ${_main_parameters}")
            endif()
        endif()


        set(_source_definitions
            "main=${_entry_symbol}"
            "LIBUASSET_EXPECTED_VERSION=\"${PROJECT_VERSION}\""
        )
        if(_file_name STREQUAL "public_export_allocation_coverage_tests")
            list(APPEND _source_definitions
                "LIBUASSET_PUBLIC_HEADER_DIR=\"${CMAKE_SOURCE_DIR}/include/libuasset\"")
elseif(_file_name STREQUAL "world_partition_private_boundary_tests")
list(APPEND _source_definitions
"LIBUASSET_SOURCE_DIR=\"${CMAKE_SOURCE_DIR}\"")
        endif()
        set_source_files_properties("${_source_file}" PROPERTIES
            COMPILE_DEFINITIONS "${_source_definitions}"
        )

        set(_fixture_setup FALSE)
        set(_fixture_required "")
        set(_environment_name "")
        set(_environment_relative_path "")
        if(_file_name STREQUAL "golden_packages_tests")
            set(_fixture_setup TRUE)
        elseif(_file_name STREQUAL "thumbnail_payload_tests")
            set(_fixture_required "golden_package_fixture")
            set(_environment_name "LIBUASSET_THUMBNAIL_FIXTURE")
            set(_environment_relative_path "unit.package.golden_packages.out/metadata_rich.uasset")
        endif()

        list(APPEND LIBUASSET_TEST_NAMES "${_test_name}")
        list(APPEND LIBUASSET_TEST_LABELS "${_effective_label}")
        list(APPEND LIBUASSET_TEST_KINDS "Source")
        list(APPEND LIBUASSET_TEST_IDENTIFIERS "${_identifier}")
        list(APPEND LIBUASSET_TEST_SYMBOLS "${_entry_symbol}")
        list(APPEND LIBUASSET_TEST_SOURCE_PATHS "${_source_file}")
        list(APPEND LIBUASSET_TEST_HAS_ARGC "${_has_argc}")
        list(APPEND LIBUASSET_TEST_SCRIPT_PATHS "NONE")
        list(APPEND LIBUASSET_TEST_FIXTURE_SETUP "${_fixture_setup}")
        if(_fixture_required STREQUAL "")
            list(APPEND LIBUASSET_TEST_FIXTURE_REQUIRED "NONE")
        else()
            list(APPEND LIBUASSET_TEST_FIXTURE_REQUIRED "${_fixture_required}")
        endif()
        if(_environment_name STREQUAL "")
            list(APPEND LIBUASSET_TEST_ENVIRONMENT_NAMES "NONE")
        else()
            list(APPEND LIBUASSET_TEST_ENVIRONMENT_NAMES "${_environment_name}")
        endif()
        if(_environment_relative_path STREQUAL "")
            list(APPEND LIBUASSET_TEST_ENVIRONMENT_PATHS "NONE")
        else()
            list(APPEND LIBUASSET_TEST_ENVIRONMENT_PATHS "${_environment_relative_path}")
        endif()
        list(APPEND LIBUASSET_TEST_TRANSLATION_UNITS "${_source_file}")
    endforeach()
endforeach()

# --- Automatic regression/integration CMake script discovery ----------------
# Convention: tests/regression/**.cmake and tests/integration/**.cmake scripts
# receive -DCLI, -DBINARY_DIR, -DINPUT_PACKAGE, -DPACKAGE_INPUT and
# -DOUTPUT_PACKAGE. CLI-dependent scripts are registered only when the CLI is
# built.
if(TARGET libuasset_cli)
    file(GLOB_RECURSE LIBUASSET_REGRESSION_SCRIPTS CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/regression/*.cmake"
        "${CMAKE_CURRENT_SOURCE_DIR}/integration/*.cmake"
    )
    list(SORT LIBUASSET_REGRESSION_SCRIPTS)
    foreach(_script_file IN LISTS LIBUASSET_REGRESSION_SCRIPTS)
        set_property(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" APPEND PROPERTY
            CMAKE_CONFIGURE_DEPENDS "${_script_file}")
        file(RELATIVE_PATH _script_relative
            "${CMAKE_CURRENT_SOURCE_DIR}" "${_script_file}")
        get_filename_component(_script_dir "${_script_relative}" DIRECTORY)
        get_filename_component(_script_stem "${_script_relative}" NAME_WE)
        set(_script_label "regression")
        set(_script_prefix "regression")
        if(_script_dir MATCHES "^integration")
            set(_script_label "integration")
            set(_script_prefix "integration")
            if(NOT _script_dir STREQUAL "integration")
                string(REGEX REPLACE "^integration/" "" _nested_dir "${_script_dir}")
                string(REPLACE "/" "." _dotted_dir "${_nested_dir}")
                string(APPEND _script_prefix ".${_dotted_dir}")
            endif()
        elseif(_script_dir MATCHES "^regression/")
            string(REPLACE "/" "." _dotted_dir "${_script_dir}")
            set(_script_prefix "${_dotted_dir}")
        endif()
        set(_test_name "${_script_prefix}.${_script_stem}")
        list(FIND LIBUASSET_TEST_NAMES "${_test_name}" _duplicate_name)
        if(NOT _duplicate_name EQUAL -1)
            message(FATAL_ERROR "Duplicate test name ${_test_name} from ${_script_file}")
        endif()

        string(REGEX REPLACE "[^A-Za-z0-9]" "_" _script_identifier "${_test_name}")
        list(FIND LIBUASSET_TEST_IDENTIFIERS "${_script_identifier}" _duplicate_identifier)
        if(NOT _duplicate_identifier EQUAL -1)
            message(FATAL_ERROR
                "Duplicate test identifier ${_script_identifier} from ${_script_file}")
        endif()

        set(_fixture_required "")
        if("unit.package.golden_packages" IN_LIST LIBUASSET_TEST_NAMES)
            set(_fixture_required "golden_package_fixture")
        endif()

        list(APPEND LIBUASSET_TEST_NAMES "${_test_name}")
        list(APPEND LIBUASSET_TEST_LABELS "${_script_label}")
        list(APPEND LIBUASSET_TEST_KINDS "Script")
        list(APPEND LIBUASSET_TEST_IDENTIFIERS "${_script_identifier}")
        list(APPEND LIBUASSET_TEST_SYMBOLS "NONE")
        list(APPEND LIBUASSET_TEST_SOURCE_PATHS "NONE")
        list(APPEND LIBUASSET_TEST_HAS_ARGC FALSE)
        list(APPEND LIBUASSET_TEST_SCRIPT_PATHS "${_script_file}")
        list(APPEND LIBUASSET_TEST_FIXTURE_SETUP FALSE)
        if(_fixture_required STREQUAL "")
            list(APPEND LIBUASSET_TEST_FIXTURE_REQUIRED "NONE")
        else()
            list(APPEND LIBUASSET_TEST_FIXTURE_REQUIRED "${_fixture_required}")
        endif()
        list(APPEND LIBUASSET_TEST_ENVIRONMENT_NAMES "NONE")
        list(APPEND LIBUASSET_TEST_ENVIRONMENT_PATHS "NONE")
    endforeach()
endif()

# --- Generated authoritative registry ---------------------------------------
set(_registry_content "")
libuasset_registry_line("#ifndef LIBUASSET_TESTS_GENERATED_TEST_REGISTRY_CPP")
libuasset_registry_line("#define LIBUASSET_TESTS_GENERATED_TEST_REGISTRY_CPP")
libuasset_registry_line("")
libuasset_registry_line("#include \"test_registry.h\"")
libuasset_registry_line("")

list(LENGTH LIBUASSET_TEST_NAMES _test_count)
if(_test_count GREATER 0)
    math(EXPR _last_test_index "${_test_count} - 1")
    foreach(_index RANGE 0 ${_last_test_index})
        list(GET LIBUASSET_TEST_KINDS ${_index} _kind)
        if(NOT _kind STREQUAL "Source")
            continue()
        endif()
        list(GET LIBUASSET_TEST_SOURCE_PATHS ${_index} _source_file)
        if(_source_file STREQUAL "NONE")
            set(_source_file "")
        endif()
        list(GET LIBUASSET_TEST_SYMBOLS ${_index} _entry_symbol)
        if(_entry_symbol STREQUAL "NONE")
            set(_entry_symbol "")
        endif()
        list(GET LIBUASSET_TEST_HAS_ARGC ${_index} _has_argc)
        get_filename_component(_source_ext "${_source_file}" EXT)
        if(_source_ext STREQUAL ".c")
            if(_has_argc)
                libuasset_registry_line("extern \"C\" int ${_entry_symbol}(int argc, char** argv);")
            else()
                libuasset_registry_line("extern \"C\" int ${_entry_symbol}(void);")
            endif()
        elseif(_has_argc)
            libuasset_registry_line("int ${_entry_symbol}(int argc, char** argv);")
        else()
            libuasset_registry_line("int ${_entry_symbol}(void);")
        endif()
    endforeach()
    libuasset_registry_line("")

    foreach(_index RANGE 0 ${_last_test_index})
        list(GET LIBUASSET_TEST_KINDS ${_index} _kind)
        if(NOT _kind STREQUAL "Source")
            continue()
        endif()
        list(GET LIBUASSET_TEST_IDENTIFIERS ${_index} _identifier)
        list(GET LIBUASSET_TEST_SYMBOLS ${_index} _entry_symbol)
        if(_entry_symbol STREQUAL "NONE")
            set(_entry_symbol "")
        endif()
        list(GET LIBUASSET_TEST_HAS_ARGC ${_index} _has_argc)
        set(_adapter "libuasset_test_invoke_${_identifier}")
        libuasset_registry_line("static int ${_adapter}(int argc, char** argv) {")
        if(_has_argc)
            libuasset_registry_line("    return ${_entry_symbol}(argc, argv);")
        else()
            libuasset_registry_line("    (void)argc;")
            libuasset_registry_line("    (void)argv;")
            libuasset_registry_line("    return ${_entry_symbol}();")
        endif()
        libuasset_registry_line("}")
        libuasset_registry_line("")
    endforeach()
endif()

libuasset_registry_line("namespace libuasset_tests {")
libuasset_registry_line("")
if(_test_count GREATER 0)
    libuasset_registry_line("const TestEntry GLibuassetTestEntries[] = {")
    foreach(_index RANGE 0 ${_last_test_index})
        list(GET LIBUASSET_TEST_NAMES ${_index} _name)
        list(GET LIBUASSET_TEST_LABELS ${_index} _label)
        list(GET LIBUASSET_TEST_KINDS ${_index} _kind)
        list(GET LIBUASSET_TEST_IDENTIFIERS ${_index} _identifier)
        list(GET LIBUASSET_TEST_SCRIPT_PATHS ${_index} _script_path)
        if(_script_path STREQUAL "NONE")
            set(_script_path "")
        endif()
        list(GET LIBUASSET_TEST_FIXTURE_SETUP ${_index} _fixture_setup)
        list(GET LIBUASSET_TEST_FIXTURE_REQUIRED ${_index} _fixture_required)
        if(_fixture_required STREQUAL "NONE")
            set(_fixture_required "")
        endif()
        list(GET LIBUASSET_TEST_ENVIRONMENT_NAMES ${_index} _environment_name)
        if(_environment_name STREQUAL "NONE")
            set(_environment_name "")
        endif()
        list(GET LIBUASSET_TEST_ENVIRONMENT_PATHS ${_index} _environment_path)
        if(_environment_path STREQUAL "NONE")
            set(_environment_path "")
        endif()

        if(_fixture_setup)
            set(_fixture_setup_literal "true")
        else()
            set(_fixture_setup_literal "false")
        endif()

        libuasset_escape_c_string(_escaped_name "${_name}")
        libuasset_escape_c_string(_escaped_label "${_label}")
        if(_fixture_required STREQUAL "")
            set(_fixture_required_literal "nullptr")
        else()
            libuasset_escape_c_string(_escaped_fixture "${_fixture_required}")
            set(_fixture_required_literal "\"${_escaped_fixture}\"")
        endif()
        if(_environment_name STREQUAL "")
            set(_environment_name_literal "nullptr")
        else()
            libuasset_escape_c_string(_escaped_environment_name "${_environment_name}")
            set(_environment_name_literal "\"${_escaped_environment_name}\"")
        endif()
        if(_environment_path STREQUAL "")
            set(_environment_path_literal "nullptr")
        else()
            libuasset_escape_c_string(_escaped_environment_path "${_environment_path}")
            set(_environment_path_literal "\"${_escaped_environment_path}\"")
        endif()

        if(_kind STREQUAL "Source")
            set(_entry_line "    {\"${_escaped_name}\", \"${_escaped_label}\", TestKind::Source, ::libuasset_test_invoke_${_identifier}, nullptr, ${_fixture_setup_literal}, ${_fixture_required_literal}, ${_environment_name_literal}, ${_environment_path_literal}},")
            libuasset_registry_line("${_entry_line}")
        else()
            libuasset_escape_c_string(_escaped_script_path "${_script_path}")
            set(_entry_line "    {\"${_escaped_name}\", \"${_escaped_label}\", TestKind::Script, nullptr, \"${_escaped_script_path}\", ${_fixture_setup_literal}, ${_fixture_required_literal}, ${_environment_name_literal}, ${_environment_path_literal}},")
            libuasset_registry_line("${_entry_line}")
        endif()
    endforeach()
    libuasset_registry_line("};")
    libuasset_registry_line("")
    libuasset_registry_line(
        "const std::size_t GLibuassetTestEntryCount = sizeof(GLibuassetTestEntries) / sizeof(GLibuassetTestEntries[0]);")
else()
    libuasset_registry_line("const TestEntry GLibuassetTestEntries[1] = {")
    libuasset_registry_line(
        "    {nullptr, nullptr, TestKind::Script, nullptr, nullptr, false, nullptr, nullptr, nullptr}")
    libuasset_registry_line("};")
    libuasset_registry_line("")
    libuasset_registry_line("const std::size_t GLibuassetTestEntryCount = 0U;")
endif()
libuasset_registry_line("")
libuasset_registry_line("} // namespace libuasset_tests")
libuasset_registry_line("")
libuasset_registry_line("#endif // LIBUASSET_TESTS_GENERATED_TEST_REGISTRY_CPP")

set(_generated_registry_path "${CMAKE_CURRENT_BINARY_DIR}/generated_test_registry.cpp")
set(_existing_registry_content "")
if(EXISTS "${_generated_registry_path}")
    file(READ "${_generated_registry_path}" _existing_registry_content)
endif()
if(NOT _existing_registry_content STREQUAL _registry_content)
    file(WRITE "${_generated_registry_path}" "${_registry_content}")
endif()

# --- Single test executable -------------------------------------------------
file(TO_CMAKE_PATH "${CMAKE_COMMAND}" _cmake_command)

add_executable(libuasset_tests EXCLUDE_FROM_ALL
    ${LIBUASSET_TEST_TRANSLATION_UNITS}
    ${LIBUASSET_TEST_SUPPORT_SOURCES}
    ${LIBUASSET_TEST_SUPPORT_HEADERS}
    "${_generated_registry_path}"
    "${CMAKE_CURRENT_SOURCE_DIR}/test_dispatcher.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/test_registry.h"
)
set_target_properties(libuasset_tests PROPERTIES
    OUTPUT_NAME libuasset-tests
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
target_include_directories(libuasset_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/api
)
target_link_libraries(libuasset_tests PRIVATE
    ${LIBUASSET_TEST_LIBRARY_TARGET}
    Threads::Threads
    rapidcheck
)
set(_libuasset_tests_use_windows_shared_path FALSE)
if((WIN32 OR CYGWIN) AND TARGET ${LIBUASSET_TEST_LIBRARY_TARGET})
    get_target_property(_libuasset_test_library_type
        ${LIBUASSET_TEST_LIBRARY_TARGET} TYPE)
    if(_libuasset_test_library_type STREQUAL "SHARED_LIBRARY")
        set(_libuasset_tests_use_windows_shared_path TRUE)
        set(_libuasset_tests_windows_path_modification
            "PATH=path_list_prepend:$<TARGET_FILE_DIR:${LIBUASSET_TEST_LIBRARY_TARGET}>")
    endif()
endif()
target_compile_definitions(libuasset_tests PRIVATE
    "LIBUASSET_TEST_OUTPUT_DIR=\"${LIBUASSET_TEST_OUTPUT_DIR}\""
    "LIBUASSET_CMAKE_COMMAND=\"${_cmake_command}\""
)
if(TARGET libuasset_cli)
    target_compile_definitions(libuasset_tests PRIVATE
        "LIBUASSET_CLI_PATH=\"$<TARGET_FILE:libuasset_cli>\"")
endif()
libuasset_enable_warnings(libuasset_tests)

add_custom_target(build-tests)
add_dependencies(build-tests libuasset_tests)
if(TARGET libuasset_cli)
    add_dependencies(build-tests libuasset_cli)
endif()

# --- CTest registrations ----------------------------------------------------
if(_test_count GREATER 0)
    foreach(_index RANGE 0 ${_last_test_index})
        list(GET LIBUASSET_TEST_NAMES ${_index} _test_name)
        list(GET LIBUASSET_TEST_LABELS ${_index} _label)
        list(GET LIBUASSET_TEST_KINDS ${_index} _kind)
        list(GET LIBUASSET_TEST_FIXTURE_SETUP ${_index} _fixture_setup)
        list(GET LIBUASSET_TEST_FIXTURE_REQUIRED ${_index} _fixture_required)
        if(_fixture_required STREQUAL "NONE")
            set(_fixture_required "")
        endif()
        list(GET LIBUASSET_TEST_ENVIRONMENT_NAMES ${_index} _environment_name)
        if(_environment_name STREQUAL "NONE")
            set(_environment_name "")
        endif()
        list(GET LIBUASSET_TEST_ENVIRONMENT_PATHS ${_index} _environment_path)
        if(_environment_path STREQUAL "NONE")
            set(_environment_path "")
        endif()

        add_test(NAME "${_test_name}"
            COMMAND $<TARGET_FILE:libuasset_tests> "${_test_name}")
        set_tests_properties("${_test_name}" PROPERTIES LABELS "${_label}")
        if(TARGET libuasset_cli)
            set_tests_properties("${_test_name}" PROPERTIES ENVIRONMENT
                "LIBUASSET_CLI_PATH=$<TARGET_FILE:libuasset_cli>;LIBUASSET_TEST_OUTPUT_DIR=${LIBUASSET_TEST_OUTPUT_DIR}")
        else()
            set_tests_properties("${_test_name}" PROPERTIES ENVIRONMENT
                "LIBUASSET_TEST_OUTPUT_DIR=${LIBUASSET_TEST_OUTPUT_DIR}")
        endif()
        if(_fixture_setup)
            set_tests_properties("${_test_name}" PROPERTIES
                FIXTURES_SETUP golden_package_fixture)
        endif()
        if(NOT _fixture_required STREQUAL "")
            set_tests_properties("${_test_name}" PROPERTIES
                FIXTURES_REQUIRED "${_fixture_required}")
        endif()
        if(NOT _environment_name STREQUAL "")
            set_tests_properties("${_test_name}" PROPERTIES ENVIRONMENT_MODIFICATION
                "${_environment_name}=set:${LIBUASSET_TEST_OUTPUT_DIR}/${_environment_path}")
        endif()
        if(_libuasset_tests_use_windows_shared_path)
            set_property(TEST "${_test_name}" APPEND PROPERTY
                ENVIRONMENT_MODIFICATION
                "${_libuasset_tests_windows_path_modification}")
        endif()
    endforeach()
endif()
