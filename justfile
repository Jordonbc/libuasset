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

# Configure, build and test with sanitizers (kind: asan|ubsan|both; compiler: default|gcc|clang).
sanitize kind="both" compiler="default":
    flock -x "{{_lock}}" "{{just_executable()}}" _sanitize "{{kind}}" "{{compiler}}"

_sanitize kind compiler:
    cmake -S . -B "build-sanitize-{{kind}}-{{compiler}}" -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON "-DLIBUASSET_SANITIZERS={{ if kind == 'asan' { 'address' } else if kind == 'ubsan' { 'undefined' } else if kind == 'both' { 'address,undefined' } else { error('unsupported sanitizer kind (expected asan, ubsan or both)') } }}" {{ if compiler == 'gcc' { '-DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++' } else if compiler == 'clang' { '-DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++' } else if compiler == 'default' { '' } else { error('unsupported sanitizer compiler (expected default, gcc or clang)') } }}
    cmake --build "build-sanitize-{{kind}}-{{compiler}}"
    cmake -E env RC_PARAMS="seed=123456789 max_success=100" ASAN_OPTIONS="detect_leaks=1" UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1" ctest --test-dir "build-sanitize-{{kind}}-{{compiler}}" --output-on-failure

# Format all C++ sources and headers with clang-format.
format:
    flock -x "{{_lock}}" "{{just_executable()}}" _format

_format:
    find include src tools tests -type f \( -name '*.h' -o -name '*.cpp' -o -name '*.c' \) -exec clang-format -i {} +
