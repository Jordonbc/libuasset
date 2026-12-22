if(NOT DEFINED CLI OR CLI STREQUAL "")
    message(FATAL_ERROR "CLI path was not provided (pass -DCLI=<path>)")
endif()
if(NOT EXISTS "${CLI}")
    message(FATAL_ERROR "CLI executable does not exist: ${CLI}")
endif()
if(NOT DEFINED INPUT_PACKAGE OR INPUT_PACKAGE STREQUAL "")
    if(DEFINED PACKAGE_INPUT AND NOT PACKAGE_INPUT STREQUAL "")
        set(INPUT_PACKAGE "${PACKAGE_INPUT}")
    endif()
endif()
if(NOT DEFINED INPUT_PACKAGE OR INPUT_PACKAGE STREQUAL "")
    message(FATAL_ERROR
        "INPUT_PACKAGE path was not provided (pass -DINPUT_PACKAGE=<path> or "
        "-DPACKAGE_INPUT=<path>)"
    )
endif()
if(NOT EXISTS "${INPUT_PACKAGE}")
    message(FATAL_ERROR "INPUT_PACKAGE does not exist: ${INPUT_PACKAGE}")
endif()

get_filename_component(INPUT_PACKAGE "${INPUT_PACKAGE}" ABSOLUTE)
if(DEFINED BINARY_DIR AND NOT BINARY_DIR STREQUAL "")
    set(work_dir "${BINARY_DIR}")
elseif(DEFINED OUTPUT_PACKAGE AND NOT OUTPUT_PACKAGE STREQUAL "")
    get_filename_component(work_dir "${OUTPUT_PACKAGE}" DIRECTORY)
else()
    get_filename_component(work_dir "${INPUT_PACKAGE}" DIRECTORY)
endif()
get_filename_component(work_dir "${work_dir}" ABSOLUTE)
file(MAKE_DIRECTORY "${work_dir}")

set(missing_package "${work_dir}/cli_command_matrix_check.missing.uasset")
set(malformed_package "${work_dir}/cli_command_matrix_check.malformed.uasset")
set(required_failure_output
    "${work_dir}/cli_command_matrix_check.required_fail.uasset")

file(REMOVE "${missing_package}" "${malformed_package}" "${required_failure_output}")

function(require_contains variable_name needle label)
    string(FIND "${${variable_name}}" "${needle}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR
            "Expected ${label} to contain '${needle}'\n"
            "Actual output:\n${${variable_name}}"
        )
    endif()
endfunction()

function(run_cli expected_result out_stdout out_stderr description)
    execute_process(
        COMMAND "${CLI}" ${ARGN}
        RESULT_VARIABLE result
        OUTPUT_VARIABLE stdout
        ERROR_VARIABLE stderr
    )
    if(NOT result EQUAL expected_result)
        message(FATAL_ERROR
            "Expected exit code ${expected_result} for ${description}, got '${result}'\n"
            "stdout:\n${stdout}\nstderr:\n${stderr}"
        )
    endif()
    set(${out_stdout} "${stdout}" PARENT_SCOPE)
    set(${out_stderr} "${stderr}" PARENT_SCOPE)
endfunction()

function(require_json_value json_string expected label)
    string(JSON actual ERROR_VARIABLE json_error GET "${json_string}" ${ARGN})
    if(json_error)
        message(FATAL_ERROR
            "Invalid JSON for ${label}: ${json_error}\nOutput:\n${json_string}"
        )
    endif()
    if(NOT actual STREQUAL expected)
        message(FATAL_ERROR
            "Expected ${label} to be '${expected}', got '${actual}'\n"
            "Output:\n${json_string}"
        )
    endif()
endfunction()

function(require_json_length json_string expected label)
    string(JSON actual ERROR_VARIABLE json_error LENGTH "${json_string}" ${ARGN})
    if(json_error)
        message(FATAL_ERROR
            "Invalid JSON for ${label}: ${json_error}\nOutput:\n${json_string}"
        )
    endif()
    if(NOT actual EQUAL expected)
        message(FATAL_ERROR
            "Expected ${label} length ${expected}, got ${actual}\n"
            "Output:\n${json_string}"
        )
    endif()
endfunction()

function(require_json_false json_string label)
    string(JSON actual ERROR_VARIABLE json_error GET "${json_string}" ${ARGN})
    if(json_error)
        message(FATAL_ERROR
            "Invalid JSON for ${label}: ${json_error}\nOutput:\n${json_string}"
        )
    endif()
    if(actual)
        message(FATAL_ERROR
            "Expected ${label} to be false, got '${actual}'\n"
            "Output:\n${json_string}"
        )
    endif()
endfunction()

# --- names ---------------------------------------------------------------

run_cli(0 stdout stderr "names --json" names --json "${INPUT_PACKAGE}")
require_json_length("${stdout}" 6 "names --json entry count")
require_json_value("${stdout}" 0 "names --json entry 0 index" "0" "index")
require_json_value("${stdout}" "None" "names --json entry 0 name" "0" "name")
require_json_value("${stdout}" 5 "names --json entry 5 index" "5" "index")
require_json_value("${stdout}" "TV01" "names --json entry 5 name" "5" "name")

run_cli(0 stdout stderr "names" names "${INPUT_PACKAGE}")
require_contains(stdout "0: None" "names stdout")
require_contains(stdout "5: TV01" "names stdout")

# --- imports -------------------------------------------------------------

run_cli(0 stdout stderr "imports --json" imports --json "${INPUT_PACKAGE}")
require_json_length("${stdout}" 2 "imports --json entry count")
require_json_value("${stdout}" "/Script/CoreUObject"
    "imports --json entry 0 class_package" "0" "class_package")
require_json_value("${stdout}" "Package"
    "imports --json entry 0 class_name" "0" "class_name")
require_json_value("${stdout}" "Object"
    "imports --json entry 1 object_name" "1" "object_name")
require_json_value("${stdout}" -1
    "imports --json entry 1 outer_index" "1" "outer_index")

run_cli(0 stdout stderr "imports" imports "${INPUT_PACKAGE}")
require_contains(stdout "/Script/CoreUObject.Package" "imports stdout")
require_contains(stdout "Object outer=-1" "imports stdout")

# --- exports -------------------------------------------------------------

run_cli(0 stdout stderr "exports --json" exports --json "${INPUT_PACKAGE}")
require_json_length("${stdout}" 1 "exports --json entry count")
require_json_value("${stdout}" "TV01"
    "exports --json entry 0 object_name" "0" "object_name")
require_json_value("${stdout}" -2
    "exports --json entry 0 class_index" "0" "class_index")
require_json_value("${stdout}" 0 "exports --json entry 0 super_index" "0" "super_index")
require_json_value("${stdout}" 0 "exports --json entry 0 template_index" "0" "template_index")
require_json_value("${stdout}" 0 "exports --json entry 0 outer_index" "0" "outer_index")
require_json_value("${stdout}" 647 "exports --json entry 0 serial_offset" "0" "serial_offset")
require_json_value("${stdout}" 13 "exports --json entry 0 serial_size" "0" "serial_size")
require_json_value("${stdout}" 0 "exports --json entry 0 script_start" "0" "script_start")
require_json_value("${stdout}" 9 "exports --json entry 0 script_end" "0" "script_end")

run_cli(0 stdout stderr "exports" exports "${INPUT_PACKAGE}")
require_contains(stdout "0: TV01 class=-2" "exports stdout")
require_contains(stdout "offset=647 size=13" "exports stdout")
require_contains(stdout "script=[0,9)" "exports stdout")

# --- dependencies --------------------------------------------------------

run_cli(0 stdout stderr "dependencies --json" dependencies --json "${INPUT_PACKAGE}")
require_json_length("${stdout}" 1 "dependencies --json exports length" "exports")
require_json_value("${stdout}" 0
    "dependencies --json export 0 index" "exports" "0" "export")
require_json_length("${stdout}" 0
    "dependencies --json export 0 depends length" "exports" "0" "depends")
require_json_length("${stdout}" 0
    "dependencies --json soft_package_references length" "soft_package_references")
require_json_length("${stdout}" 0
    "dependencies --json soft_object_paths length" "soft_object_paths")

run_cli(0 stdout stderr "dependencies" dependencies "${INPUT_PACKAGE}")
require_contains(stdout "export 0:" "dependencies stdout")

# --- validate ------------------------------------------------------------

run_cli(0 stdout stderr "validate --json" validate --json "${INPUT_PACKAGE}")
require_json_value("${stdout}" "ok" "validate --json status" "status")
require_json_false("${stdout}" "validate --json verify_hash" "verify_hash")
string(JSON validation_diagnostic_count ERROR_VARIABLE json_error
    LENGTH "${stdout}" "diagnostics")
if(json_error)
    message(FATAL_ERROR
        "validate --json emitted invalid diagnostics JSON: ${json_error}\n${stdout}"
    )
endif()

run_cli(0 stdout stderr "validate" validate "${INPUT_PACKAGE}")
require_contains(stdout "validation: ok" "validate stdout")

# --- info ----------------------------------------------------------------

run_cli(0 stdout stderr "info" info "${INPUT_PACKAGE}")
require_contains(stdout "Filename: f1.uasset" "info stdout")
require_contains(stdout "Package type:" "info stdout")
require_contains(stdout "UE4 version: 522" "info stdout")
require_contains(stdout "Saved engine version:" "info stdout")
require_contains(stdout "Names: 6" "info stdout")
require_contains(stdout "Imports: 2" "info stdout")
require_contains(stdout "Exports: 1" "info stdout")
require_contains(stdout "Structural validation: OK" "info stdout")

run_cli(0 stdout stderr "info --json" info --json "${INPUT_PACKAGE}")
require_json_value("${stdout}" 6 "info --json name_count" "name_count")
require_json_value("${stdout}" 2 "info --json import_count" "import_count")
require_json_value("${stdout}" 1 "info --json export_count" "export_count")

# --- missing and malformed inputs for info/validate ----------------------

run_cli(1 stdout stderr "info missing package" info "${missing_package}")
set(combined "${stdout}\n${stderr}")
require_contains(combined "error [" "info missing package stderr")

run_cli(1 stdout stderr "validate missing package" validate "${missing_package}")
set(combined "${stdout}\n${stderr}")
require_contains(combined "error [" "validate missing package stderr")

file(WRITE "${malformed_package}" "not a package")
run_cli(1 stdout stderr "info malformed package" info "${malformed_package}")
set(combined "${stdout}\n${stderr}")
require_contains(combined "error [" "info malformed package stderr")
require_contains(combined "malformed-structure" "info malformed package stderr")

run_cli(1 stdout stderr "validate malformed package" validate "${malformed_package}")
set(combined "${stdout}\n${stderr}")
require_contains(combined "error [" "validate malformed package stderr")
require_contains(combined "malformed-structure" "validate malformed package stderr")

# --- short flags ---------------------------------------------------------

run_cli(0 stdout stderr "-h" -h)
require_contains(stdout "Usage: libuasset-cli" "-h stdout")

run_cli(0 stdout stderr "-V" -V)
string(STRIP "${stdout}" version_line)
if(NOT version_line MATCHES "^libuasset [0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "Expected exact version line for -V, got:\n${version_line}")
endif()

run_cli(0 stdout stderr "names -j" names -j "${INPUT_PACKAGE}")
require_json_length("${stdout}" 6 "names -j entry count")
require_json_value("${stdout}" "TV01" "names -j entry 5 name" "5" "name")

run_cli(0 stdout stderr "info -j" info -j "${INPUT_PACKAGE}")
require_json_value("${stdout}" 6 "info -j name_count" "name_count")

# --- per-command argument-count usage errors -----------------------------

foreach(command info names imports exports dependencies validate)
    run_cli(2 stdout stderr "${command} with no path" "${command}")
    set(combined "${stdout}\n${stderr}")
    require_contains(combined "${command} requires"
        "${command} missing-argument stderr")

    run_cli(2 stdout stderr "${command} with extra argument"
        "${command}" "${INPUT_PACKAGE}" "extra")
    set(combined "${stdout}\n${stderr}")
    require_contains(combined "${command} requires"
        "${command} extra-argument stderr")
endforeach()

run_cli(2 stdout stderr "roundtrip with no paths" roundtrip)
set(combined "${stdout}\n${stderr}")
require_contains(combined "roundtrip requires" "roundtrip no-args stderr")

run_cli(2 stdout stderr "roundtrip with missing output" roundtrip "${INPUT_PACKAGE}")
set(combined "${stdout}\n${stderr}")
require_contains(combined "roundtrip requires" "roundtrip missing-output stderr")

run_cli(2 stdout stderr "roundtrip with extra path"
    roundtrip "${INPUT_PACKAGE}" "${required_failure_output}" "extra")
set(combined "${stdout}\n${stderr}")
require_contains(combined "roundtrip requires" "roundtrip extra-argument stderr")

# --- roundtrip --require-identical failure path --------------------------
# The golden fixture has an all-zero SavedHash placeholder; serialization
# recomputes the digest, so output bytes differ from input bytes and the CLI
# must report a non-identical roundtrip with exit code 3.

run_cli(3 stdout stderr "roundtrip --require-identical differing bytes"
    roundtrip --json --require-identical "${INPUT_PACKAGE}" "${required_failure_output}")
require_contains(stdout "\"read\":true" "require-identical failure stdout")
require_contains(stdout "\"write\":true" "require-identical failure stdout")
require_contains(stdout "\"reopen\":true" "require-identical failure stdout")
require_contains(stdout "\"byte_identical\":false" "require-identical failure stdout")
require_contains(stderr "differ" "require-identical failure stderr")

file(REMOVE "${missing_package}" "${malformed_package}" "${required_failure_output}")
