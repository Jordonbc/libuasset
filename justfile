# Project tasks for libuasset.
#
# Development, intermediate and verification artefacts live under build/:
# build/debug, build/release, build/shared, build/clang, build/extended
# build/sanitizers/{asan,ubsan,combined,gcc,clang}
# build/sanitizers/{asan-gcc,asan-clang,ubsan-gcc,ubsan-clang}
# Final Debug/Release products are emitted directly into bin/debug/ and bin/release/.

default: build

workflow_script := justfile_directory() / "scripts" / "build_workflows.sh"

# Configure with the Ninja preset and build the library and CLI only
# (tests are excluded from ALL; pass -r for Release).
build *args:
    bash "{{workflow_script}}" build {{args}}

# Configure and build the library, CLI and all test executables (pass -r for Release).
build-all *args:
    bash "{{workflow_script}}" build-all {{args}}

# Build all standalone examples against a locally staged library install
# under build/examples/ (no system-wide install; examples stay out of build/test).
build-examples:
    bash "{{workflow_script}}" build-examples

# Build all targets and run the normal (fast, deterministic) test suite
# (pass -r to use the Release preset). Works from a fresh checkout.
test *args:
    bash "{{workflow_script}}" test {{args}}

# Configure, build and test with sanitizers (kind: asan|ubsan|both; compiler: default|gcc|clang).
sanitize kind="both" compiler="default":
    bash "{{workflow_script}}" sanitize "{{kind}}" "{{compiler}}"

# Build and test an isolated Debug configuration under the normal build lock.
verify configuration:
    bash "{{workflow_script}}" verify "{{configuration}}"

# Format all C++ sources and headers with clang-format.
format:
    bash "{{workflow_script}}" format

# Remove only recognized generated build configurations and recognized final
# products from bin/.
clean:
    bash "{{workflow_script}}" clean all

# Remove generated verification and sanitizer configuration directories
# (shared, clang, extended and build/sanitizers/*), retaining debug, release
# and all final products in bin/debug/ and bin/release/.
clean-verify:
    bash "{{workflow_script}}" clean verify

# Remove only generated sanitizer configuration directories under build/sanitizers/.
clean-sanitize:
    bash "{{workflow_script}}" clean sanitize

# Report storage for development build configurations, final Debug/Release
# products in bin/ and their combined total.
build-size:
    bash "{{workflow_script}}" build-size
