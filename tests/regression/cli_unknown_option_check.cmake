if(NOT DEFINED CLI)
    message(FATAL_ERROR "CLI path was not provided")
endif()

execute_process(
    COMMAND "${CLI}" --unknown-option
    RESULT_VARIABLE result
    OUTPUT_VARIABLE stdout
    ERROR_VARIABLE stderr
)

if(NOT result EQUAL 2)
    message(FATAL_ERROR
        "Expected exit code 2 for an unknown option, got '${result}'\n"
        "stdout:\n${stdout}\nstderr:\n${stderr}"
    )
endif()

set(combined "${stdout}\n${stderr}")
string(FIND "${combined}" "Unknown option: --unknown-option" position)
if(position EQUAL -1)
    message(FATAL_ERROR
        "Expected unknown-option diagnostic was not printed\n"
        "stdout:\n${stdout}\nstderr:\n${stderr}"
    )
endif()
