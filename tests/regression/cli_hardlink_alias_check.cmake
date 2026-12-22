# Verifies that the CLI rejects an output path that is a hard link to the input.

if(NOT DEFINED CLI OR NOT DEFINED BINARY_DIR OR NOT DEFINED INPUT_PACKAGE)
    message(FATAL_ERROR "Missing CLI/BINARY_DIR/INPUT_PACKAGE")
endif()

set(alias_path "${BINARY_DIR}/cli_hardlink_alias_input.uasset")
file(REMOVE "${alias_path}")
file(CREATE_LINK "${INPUT_PACKAGE}" "${alias_path}" RESULT link_error)
if(NOT (link_error STREQUAL "" OR link_error STREQUAL "0"))
    message(FATAL_ERROR "Unable to create hard-link fixture: ${link_error}")
endif()

execute_process(
    COMMAND "${CLI}" roundtrip "${INPUT_PACKAGE}" "${alias_path}"
    RESULT_VARIABLE exit_code
    OUTPUT_VARIABLE stdout_text
    ERROR_VARIABLE stderr_text
)
file(REMOVE "${alias_path}")
if(NOT exit_code EQUAL 2)
    message(FATAL_ERROR
        "Expected exit code 2 for hard-link alias, got ${exit_code}\nstdout: ${stdout_text}\nstderr: ${stderr_text}")
endif()
string(FIND "${stderr_text}" "alias" alias_position)
if(alias_position EQUAL -1)
    message(FATAL_ERROR "Expected alias diagnostic, got: ${stderr_text}")
endif()
