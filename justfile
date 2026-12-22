# Project tasks for libuasset.

default: build

_lock := justfile_directory() / ".just.lock"

# Configure with the Ninja preset and build (pass -r for Release).
build *args:
    flock -x "{{_lock}}" "{{just_executable()}}" _build {{args}}

_build *args:
    cmake --preset {{ if args == '-r' { 'release' } else { 'default' } }}
    cmake --build --preset {{ if args == '-r' { 'release' } else { 'default' } }}

# Run the normal (fast, deterministic) test suite.
test:
    flock -x "{{_lock}}" "{{just_executable()}}" _test

_test:
    "{{just_executable()}}" _build
    ctest --preset normal

# Format all C++ sources and headers with clang-format.
format:
    flock -x "{{_lock}}" "{{just_executable()}}" _format

_format:
    find include src tools tests -type f \( -name '*.h' -o -name '*.cpp' -o -name '*.c' \) -exec clang-format -i {} +
