if(NOT DEFINED CLI)
    message(FATAL_ERROR "CLI path was not provided")
endif()

execute_process(
    COMMAND "${CLI}" --help
    RESULT_VARIABLE result
    OUTPUT_VARIABLE stdout
    ERROR_VARIABLE stderr
)

if(NOT result EQUAL 0)
    message(FATAL_ERROR "Expected exit code 0 for --help, got '${result}'\nstdout:\n${stdout}\nstderr:\n${stderr}")
endif()
string(FIND "${stdout}" "Usage: libuasset-cli" position)
if(position EQUAL -1)
    message(FATAL_ERROR "Expected help text 'Usage: libuasset-cli', got:\n${stdout}")
endif()
