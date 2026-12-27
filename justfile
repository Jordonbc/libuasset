# Project tasks for libuasset.
#
# Development, intermediate and verification artefacts live under build/:
# build/debug, build/release, build/shared, build/clang, build/extended
# build/sanitizers/{asan,ubsan,combined,gcc,clang}
# build/sanitizers/{asan-gcc,asan-clang,ubsan-gcc,ubsan-clang}
# Final Debug/Release products are emitted directly into bin/debug/ and bin/release/.

default: build

_lock := justfile_directory() / ".just.lock"
_workflows := justfile_directory() / "scripts" / "build_workflows.sh"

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

# Build all standalone examples against a locally staged library install
# under build/examples/ (no system-wide install; examples stay out of build/test).
build-examples:
    flock -x "{{_lock}}" "{{just_executable()}}" _build_examples

_build_examples:
    bash "{{_workflows}}" build-examples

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
    bash "{{_workflows}}" sanitize "{{kind}}" "{{compiler}}"

# Build and test an isolated Debug configuration under the normal build lock.
verify configuration:
    flock -x "{{_lock}}" "{{just_executable()}}" _verify "{{configuration}}"

_verify configuration:
    bash "{{_workflows}}" verify "{{configuration}}"

# Format all C++ sources and headers with clang-format.
format:
    flock -x "{{_lock}}" "{{just_executable()}}" _format

_format:
    find include src tools tests -type f \( -name '*.h' -o -name '*.cpp' -o -name '*.c' \) -exec clang-format -i {} +

# Remove only recognized generated build configurations and recognized final
# products from bin/.
clean:
    flock -x "{{_lock}}" "{{just_executable()}}" _clean all

# Remove generated verification and sanitizer configuration directories
# (shared, clang, extended and build/sanitizers/*), retaining debug, release
# and all final products in bin/debug/ and bin/release/.
clean-verify:
    flock -x "{{_lock}}" "{{just_executable()}}" _clean verify

# Remove only generated sanitizer configuration directories under build/sanitizers/.
clean-sanitize:
    flock -x "{{_lock}}" "{{just_executable()}}" _clean sanitize

_clean scope:
    bash "{{_workflows}}" clean "{{scope}}"

# Report storage for development build configurations, final Debug/Release
# products in bin/ and their combined total.
build-size:
    flock -x "{{_lock}}" "{{just_executable()}}" _build_size

_build_size:
    bash "{{_workflows}}" build-size
