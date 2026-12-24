# Project tasks for libuasset.

default: build

_lock := justfile_directory() / ".just.lock"

# Configure with the Ninja preset and build the library and CLI only
# (tests are excluded from ALL; pass -r for Release).
build *args:
    flock -x "{{_lock}}" "{{just_executable()}}" _build {{args}}

_build *args:
    cmake --preset {{ if args == '-r' { 'release' } else { 'default' } }}
    cmake --build --preset {{ if args == '-r' { 'release' } else { 'default' } }}

# Configure and build the library, CLI and all test executables (pass -r for Release).
build-all *args:
    flock -x "{{_lock}}" "{{just_executable()}}" _build_all {{args}}

_build_all *args:
    cmake --preset {{ if args == '-r' { 'release' } else { 'default' } }}
    cmake --build --preset {{ if args == '-r' { 'release' } else { 'default' } }} --target all build-tests

# Build all targets and run the normal (fast, deterministic) test suite
# (pass -r to use the Release preset). Works from a fresh checkout.
test *args:
    flock -x "{{_lock}}" "{{just_executable()}}" _test {{args}}

_test *args:
    cmake --preset {{ if args == '-r' { 'release' } else { 'default' } }}
    cmake --build --preset {{ if args == '-r' { 'release' } else { 'default' } }} --target all build-tests
    ctest --preset {{ if args == '-r' { 'release' } else { 'normal' } }}

# Configure, build and test with sanitizers (kind: asan|ubsan|both; compiler: default|gcc|clang).
sanitize kind="both" compiler="default":
    flock -x "{{_lock}}" "{{just_executable()}}" _sanitize "{{kind}}" "{{compiler}}"

_sanitize kind compiler:
    cmake -S . -B "build-sanitize-{{kind}}-{{compiler}}" -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON "-DLIBUASSET_SANITIZERS={{ if kind == 'asan' { 'address' } else if kind == 'ubsan' { 'undefined' } else if kind == 'both' { 'address,undefined' } else { error('unsupported sanitizer kind (expected asan, ubsan or both)') } }}" {{ if compiler == 'gcc' { '-DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++' } else if compiler == 'clang' { '-DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++' } else if compiler == 'default' { '' } else { error('unsupported sanitizer compiler (expected default, gcc or clang)') } }}
    cmake --build "build-sanitize-{{kind}}-{{compiler}}" --target all build-tests
    cmake -E env RC_PARAMS="seed=123456789 max_success=100" ASAN_OPTIONS="detect_leaks=1" UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1" ctest --test-dir "build-sanitize-{{kind}}-{{compiler}}" --output-on-failure

# Build and test an isolated Debug configuration under the normal build lock.
verify configuration:
    flock -x "{{_lock}}" "{{just_executable()}}" _verify "{{configuration}}"

_verify configuration:
    cmake -S . -B "build-{{configuration}}" -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON {{ if configuration == 'shared' { '-DBUILD_SHARED_LIBS=ON' } else if configuration == 'clang' { '-DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DBUILD_SHARED_LIBS=OFF' } else if configuration == 'extended' { '-DLIBUASSET_ENABLE_EXTENDED_TESTS=ON' } else { error('expected shared, clang or extended') } }}
    cmake --build "build-{{configuration}}" --target all build-tests
    {{ if configuration == 'extended' { 'ctest --preset extended' } else { 'cmake -E env RC_PARAMS="seed=123456789 max_success=100" ctest --test-dir build-' + configuration + ' --output-on-failure -LE extended' } }}

# Format all C++ sources and headers with clang-format.
format:
    flock -x "{{_lock}}" "{{just_executable()}}" _format

_format:
    find include src tools tests -type f \( -name '*.h' -o -name '*.cpp' -o -name '*.c' \) -exec clang-format -i {} +
