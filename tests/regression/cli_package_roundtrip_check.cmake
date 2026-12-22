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

function(require_contains variable_name needle label)
    string(FIND "${${variable_name}}" "${needle}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR
            "Expected ${label} to contain '${needle}'\n"
            "Actual output:\n${${variable_name}}"
        )
    endif()
endfunction()

if(DEFINED OUTPUT_PACKAGE AND NOT OUTPUT_PACKAGE STREQUAL "")
    set(output_json "${OUTPUT_PACKAGE}")
else()
    set(output_json "${INPUT_PACKAGE}.roundtrip.json.uasset")
endif()
set(output_text "${output_json}.text.uasset")
set(output_required "${output_json}.required.uasset")
set(invalid_package "${output_json}.invalid.uasset")
set(missing_package "${output_json}.missing.uasset")

# --- JSON roundtrip from the supplied package -------------------------------

execute_process(
    COMMAND "${CLI}" roundtrip --json "${INPUT_PACKAGE}" "${output_json}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE stdout
    ERROR_VARIABLE stderr
)
if(NOT result EQUAL 0)
    message(FATAL_ERROR
        "Expected exit code 0 for JSON roundtrip, got '${result}'\n"
        "stdout:\n${stdout}\nstderr:\n${stderr}"
    )
endif()
require_contains(stdout "\"read\":true" "roundtrip --json stdout")
require_contains(stdout "\"write\":true" "roundtrip --json stdout")
require_contains(stdout "\"reopen\":true" "roundtrip --json stdout")
require_contains(stdout "\"byte_identical\":" "roundtrip --json stdout")

# --- Human-readable roundtrip -----------------------------------------------

execute_process(
    COMMAND "${CLI}" roundtrip "${INPUT_PACKAGE}" "${output_text}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE stdout
    ERROR_VARIABLE stderr
)
if(NOT result EQUAL 0)
    message(FATAL_ERROR
        "Expected exit code 0 for text roundtrip, got '${result}'\n"
        "stdout:\n${stdout}\nstderr:\n${stderr}"
    )
endif()
require_contains(stdout "read: ok" "roundtrip stdout")
require_contains(stdout "write: ok" "roundtrip stdout")
require_contains(stdout "reopen: ok" "roundtrip stdout")
require_contains(stdout "byte_identical:" "roundtrip stdout")

# --- JSON info fields -------------------------------------------------------

execute_process(
    COMMAND "${CLI}" info --json "${output_json}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE stdout
    ERROR_VARIABLE stderr
)
if(NOT result EQUAL 0)
    message(FATAL_ERROR
        "Expected exit code 0 for info --json, got '${result}'\n"
        "stdout:\n${stdout}\nstderr:\n${stderr}"
    )
endif()
require_contains(stdout "\"name_count\":" "info --json stdout")
require_contains(stdout "\"import_count\":" "info --json stdout")
require_contains(stdout "\"export_count\":" "info --json stdout")
require_contains(stdout "\"has_saved_hash\":" "info --json stdout")

# --- Verified, byte-identical roundtrip of the generated package ------------

execute_process(
    COMMAND "${CLI}" roundtrip --json --verify-hash --require-identical
            "${output_json}" "${output_required}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE stdout
    ERROR_VARIABLE stderr
)
if(NOT result EQUAL 0)
    message(FATAL_ERROR
        "Expected exit code 0 for verified identical roundtrip, got '${result}'\n"
        "stdout:\n${stdout}\nstderr:\n${stderr}"
    )
endif()
require_contains(stdout "\"read\":true" "verified roundtrip stdout")
require_contains(stdout "\"write\":true" "verified roundtrip stdout")
require_contains(stdout "\"reopen\":true" "verified roundtrip stdout")
require_contains(stdout "\"byte_identical\":true" "verified roundtrip stdout")
require_contains(stdout "\"verify_hash\":true" "verified roundtrip stdout")

# --- Usage-error contracts --------------------------------------------------

execute_process(
    COMMAND "${CLI}" roundtrip "${INPUT_PACKAGE}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE stdout
    ERROR_VARIABLE stderr
)
if(NOT result EQUAL 2)
    message(FATAL_ERROR
        "Expected exit code 2 for roundtrip with a missing output path, got '${result}'\n"
        "stdout:\n${stdout}\nstderr:\n${stderr}"
    )
endif()
set(combined "${stdout}\n${stderr}")
require_contains(combined "roundtrip requires" "missing-output stderr")

execute_process(
    COMMAND "${CLI}" roundtrip "${INPUT_PACKAGE}" "${INPUT_PACKAGE}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE stdout
    ERROR_VARIABLE stderr
)
if(NOT result EQUAL 2)
    message(FATAL_ERROR
        "Expected exit code 2 for aliased roundtrip paths, got '${result}'\n"
        "stdout:\n${stdout}\nstderr:\n${stderr}"
    )
endif()
set(combined "${stdout}\n${stderr}")
require_contains(combined "alias" "aliased roundtrip stderr")

execute_process(
    COMMAND "${CLI}" frobnicate
    RESULT_VARIABLE result
    OUTPUT_VARIABLE stdout
    ERROR_VARIABLE stderr
)
if(NOT result EQUAL 2)
    message(FATAL_ERROR
        "Expected exit code 2 for an unknown command, got '${result}'\n"
        "stdout:\n${stdout}\nstderr:\n${stderr}"
    )
endif()
set(combined "${stdout}\n${stderr}")
require_contains(combined "Unknown command: frobnicate" "unknown-command stderr")

# --- Error exit codes for unreadable inputs ---------------------------------

if(EXISTS "${missing_package}")
    file(REMOVE "${missing_package}")
endif()
execute_process(
    COMMAND "${CLI}" info "${missing_package}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE stdout
    ERROR_VARIABLE stderr
)
if(NOT result EQUAL 1)
    message(FATAL_ERROR
        "Expected exit code 1 for a missing package path, got '${result}'\n"
        "stdout:\n${stdout}\nstderr:\n${stderr}"
    )
endif()
set(combined "${stdout}\n${stderr}")
require_contains(combined "error [" "missing-package stderr")

file(WRITE "${invalid_package}" "not a package")
execute_process(
    COMMAND "${CLI}" info "${invalid_package}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE stdout
    ERROR_VARIABLE stderr
)
if(NOT result EQUAL 1)
    message(FATAL_ERROR
        "Expected exit code 1 for an invalid package file, got '${result}'\n"
        "stdout:\n${stdout}\nstderr:\n${stderr}"
    )
endif()
set(combined "${stdout}\n${stderr}")
require_contains(combined "error [" "invalid-package stderr")
require_contains(combined "malformed-structure" "invalid-package stderr")

file(REMOVE "${output_json}" "${output_text}" "${output_required}" "${invalid_package}")
