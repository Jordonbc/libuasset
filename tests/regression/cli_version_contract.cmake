if(NOT DEFINED CLI)
    message(FATAL_ERROR "CLI path was not provided")
endif()

execute_process(
    COMMAND "${CLI}" --version
    RESULT_VARIABLE result
    OUTPUT_VARIABLE stdout
    ERROR_VARIABLE stderr
)

if(NOT result EQUAL 0)
    message(FATAL_ERROR "Expected exit code 0 for --version, got '${result}'\nstdout:\n${stdout}\nstderr:\n${stderr}")
endif()
string(STRIP "${stdout}" stdout)
if(NOT stdout MATCHES "^libuasset [0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "Expected exact version line, got:\n${stdout}")
endif()
